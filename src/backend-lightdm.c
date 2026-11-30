/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#include "backend-lightdm.h"

#include <lightdm.h>
#include <pwd.h>
#include <unistd.h>

#define PASSWD_BUFFER_FALLBACK_BYTES 16384

struct _TgLightdmBackend {
    TgBackend parent_instance;
    LightDMGreeter *greeter;
    LightDMUserList *user_list; /* liblightdm's shared instance, borrowed */
};

G_DEFINE_FINAL_TYPE(TgLightdmBackend, tg_lightdm_backend, TG_TYPE_BACKEND)

/** Passes LightDM's prompt on; a secret prompt is a password. */
static void
on_greeter_show_prompt(G_GNUC_UNUSED LightDMGreeter *greeter, const gchar *text,
                       LightDMPromptType type, gpointer user_data)
{
    tg_backend_emit_show_prompt(TG_BACKEND(user_data), text, type == LIGHTDM_PROMPT_TYPE_SECRET);
}

/** Passes LightDM's message on. */
static void
on_greeter_show_message(G_GNUC_UNUSED LightDMGreeter *greeter, const gchar *text,
                        LightDMMessageType type, gpointer user_data)
{
    tg_backend_emit_show_message(TG_BACKEND(user_data), text, type == LIGHTDM_MESSAGE_TYPE_ERROR);
}

/** Passes the outcome on; LightDM's signal carries none, so it is asked for. */
static void
on_greeter_authentication_complete(LightDMGreeter *greeter, gpointer user_data)
{
    tg_backend_emit_authentication_complete(TG_BACKEND(user_data),
                                            lightdm_greeter_get_is_authenticated(greeter));
}

/** Passes LightDM's reset on: the greeter is being reused after a session ended. */
static void
on_greeter_reset(G_GNUC_UNUSED LightDMGreeter *greeter, gpointer user_data)
{
    tg_backend_emit_reset(TG_BACKEND(user_data));
}

/** Passes on a change to a user, such as logging in or out. */
static void
on_user_changed(G_GNUC_UNUSED LightDMUserList *user_list, LightDMUser *user, gpointer user_data)
{
    tg_backend_emit_user_changed(TG_BACKEND(user_data), lightdm_user_get_name(user));
}

/** Says whether the system's account database has user_name. */
static gboolean
system_has_user(const gchar *user_name)
{
    long configured_size = sysconf(_SC_GETPW_R_SIZE_MAX);
    gsize buffer_size =
        configured_size > 0 ? (gsize)configured_size : (gsize)PASSWD_BUFFER_FALLBACK_BYTES;
    g_autofree gchar *buffer = g_malloc(buffer_size);
    struct passwd entry;
    struct passwd *found = NULL;
    int status = getpwnam_r(user_name, &entry, buffer, buffer_size, &found);
    if (status != 0) {
        g_warning("Can't look up the user %s: %s", user_name, g_strerror(status));
    }
    return found != NULL;
}

/** Completes tg_lightdm_backend_connect(). */
static void
on_greeter_connected(GObject *source, GAsyncResult *result, gpointer user_data)
{
    g_autoptr(GTask) task = user_data;
    g_autoptr(GError) error = NULL;
    if (lightdm_greeter_connect_to_daemon_finish(LIGHTDM_GREETER(source), result, &error)) {
        g_task_return_boolean(task, TRUE);
    } else {
        g_task_return_error(task, g_steal_pointer(&error));
    }
}

/** Completes lightdm_start_session(). */
static void
on_greeter_session_started(GObject *source, GAsyncResult *result, gpointer user_data)
{
    g_autoptr(GTask) task = user_data;
    g_autoptr(GError) error = NULL;
    if (lightdm_greeter_start_session_finish(LIGHTDM_GREETER(source), result, &error)) {
        g_task_return_boolean(task, TRUE);
    } else {
        g_task_return_error(task, g_steal_pointer(&error));
    }
}

/** Asks LightDM to authenticate user_name. */
static gboolean
lightdm_authenticate(TgBackend *backend, const gchar *user_name, GError **error)
{
    return lightdm_greeter_authenticate(TG_LIGHTDM_BACKEND(backend)->greeter, user_name, error);
}

/** Answers LightDM's current prompt. */
static gboolean
lightdm_respond(TgBackend *backend, const gchar *response, GError **error)
{
    return lightdm_greeter_respond(TG_LIGHTDM_BACKEND(backend)->greeter, response, error);
}

/** Cancels LightDM's authentication. */
static gboolean
lightdm_cancel(TgBackend *backend, GError **error)
{
    return lightdm_greeter_cancel_authentication(TG_LIGHTDM_BACKEND(backend)->greeter, error);
}

/** Asks LightDM to start session_key (NULL for its default) for the authenticated user. */
static void
lightdm_start_session(TgBackend *backend, const gchar *session_key, GCancellable *cancellable,
                      GAsyncReadyCallback callback, gpointer user_data)
{
    TgLightdmBackend *self = TG_LIGHTDM_BACKEND(backend);
    GTask *task = g_task_new(self, cancellable, callback, user_data);
    g_task_set_source_tag(task, lightdm_start_session);
    lightdm_greeter_start_session(self->greeter, session_key, cancellable,
                                  on_greeter_session_started, task);
}

/** Finishes lightdm_start_session(). */
static gboolean
lightdm_start_session_finish(TgBackend *backend, GAsyncResult *result, GError **error)
{
    g_return_val_if_fail(g_task_is_valid(result, backend), FALSE);

    return g_task_propagate_boolean(G_TASK(result), error);
}

/** Says whether user_name exists, in LightDM's user list or the system's accounts. */
static gboolean
lightdm_has_user(TgBackend *backend, const gchar *user_name)
{
    TgLightdmBackend *self = TG_LIGHTDM_BACKEND(backend);
    return lightdm_user_list_get_user_by_name(self->user_list, user_name) != NULL ||
           system_has_user(user_name);
}

/** Says whether LightDM reports a running session for user_name. */
static gboolean
lightdm_is_logged_in(TgBackend *backend, const gchar *user_name)
{
    TgLightdmBackend *self = TG_LIGHTDM_BACKEND(backend);
    LightDMUser *user = lightdm_user_list_get_user_by_name(self->user_list, user_name);
    return user != NULL && lightdm_user_get_logged_in(user);
}

/** Says whether session_key is one of LightDM's installed sessions. */
static gboolean
lightdm_has_session(G_GNUC_UNUSED TgBackend *backend, const gchar *session_key)
{
    gboolean is_found = FALSE;
    for (GList *item = lightdm_get_sessions(); item != NULL && !is_found; item = item->next) {
        is_found = g_strcmp0(lightdm_session_get_key(item->data), session_key) == 0;
    }
    return is_found;
}

/** Returns LightDM's default session hint, or NULL. Caller owns the result. */
static gchar *
lightdm_dup_default_session(TgBackend *backend)
{
    TgLightdmBackend *self = TG_LIGHTDM_BACKEND(backend);
    return g_strdup(lightdm_greeter_get_default_session_hint(self->greeter));
}

/** Lists LightDM's users, which leaves out system accounts. Caller owns the result. */
static GPtrArray *
lightdm_list_login_users(TgBackend *backend)
{
    TgLightdmBackend *self = TG_LIGHTDM_BACKEND(backend);
    GPtrArray *users = g_ptr_array_new_with_free_func((GDestroyNotify)tg_backend_user_free);
    for (GList *item = lightdm_user_list_get_users(self->user_list); item != NULL;
         item = item->next) {
        LightDMUser *lightdm_user = item->data;
        TgBackendUser *user = g_new0(TgBackendUser, 1);
        user->user_name = g_strdup(lightdm_user_get_name(lightdm_user));
        user->display_name = g_strdup(lightdm_user_get_display_name(lightdm_user));
        user->session_key = g_strdup(lightdm_user_get_session(lightdm_user));
        g_ptr_array_add(users, user);
    }
    return users;
}

/** Says whether LightDM allows action now. */
static gboolean
lightdm_can_power(G_GNUC_UNUSED TgBackend *backend, PowerAction action)
{
    gboolean is_allowed = FALSE;
    switch (action) {
        case POWER_ACTION_SHUTDOWN:
            is_allowed = lightdm_get_can_shutdown();
            break;
        case POWER_ACTION_RESTART:
            is_allowed = lightdm_get_can_restart();
            break;
        case POWER_ACTION_SUSPEND:
            is_allowed = lightdm_get_can_suspend();
            break;
        case POWER_ACTION_HIBERNATE:
            is_allowed = lightdm_get_can_hibernate();
            break;
    }
    return is_allowed;
}

/** Asks LightDM (and through it logind) for action. */
static gboolean
lightdm_power(G_GNUC_UNUSED TgBackend *backend, PowerAction action, GError **error)
{
    gboolean is_done = FALSE;
    switch (action) {
        case POWER_ACTION_SHUTDOWN:
            is_done = lightdm_shutdown(error);
            break;
        case POWER_ACTION_RESTART:
            is_done = lightdm_restart(error);
            break;
        case POWER_ACTION_SUSPEND:
            is_done = lightdm_suspend(error);
            break;
        case POWER_ACTION_HIBERNATE:
            is_done = lightdm_hibernate(error);
            break;
    }
    return is_done;
}

/** Releases the greeter, which disconnects its signals. */
static void
tg_lightdm_backend_dispose(GObject *object)
{
    TgLightdmBackend *self = TG_LIGHTDM_BACKEND(object);
    g_clear_object(&self->greeter);
    G_OBJECT_CLASS(tg_lightdm_backend_parent_class)->dispose(object);
}

/** Fills in the Backend functions. */
static void
tg_lightdm_backend_class_init(TgLightdmBackendClass *klass)
{
    G_OBJECT_CLASS(klass)->dispose = tg_lightdm_backend_dispose;

    TgBackendClass *backend_class = TG_BACKEND_CLASS(klass);
    backend_class->authenticate = lightdm_authenticate;
    backend_class->respond = lightdm_respond;
    backend_class->cancel = lightdm_cancel;
    backend_class->start_session = lightdm_start_session;
    backend_class->start_session_finish = lightdm_start_session_finish;
    backend_class->has_user = lightdm_has_user;
    backend_class->is_logged_in = lightdm_is_logged_in;
    backend_class->has_session = lightdm_has_session;
    backend_class->dup_default_session = lightdm_dup_default_session;
    backend_class->list_login_users = lightdm_list_login_users;
    backend_class->can_power = lightdm_can_power;
    backend_class->power = lightdm_power;
}

/** Creates the LightDM greeter object and forwards its signals. */
static void
tg_lightdm_backend_init(TgLightdmBackend *self)
{
    /* Not resettable: LightDM stops the greeter at each session start and starts a fresh one at
     * logout, so config changes and new builds apply then. docs/development.md */
    self->greeter = lightdm_greeter_new();
    g_signal_connect(self->greeter, LIGHTDM_GREETER_SIGNAL_SHOW_PROMPT,
                     G_CALLBACK(on_greeter_show_prompt), self);
    g_signal_connect(self->greeter, LIGHTDM_GREETER_SIGNAL_SHOW_MESSAGE,
                     G_CALLBACK(on_greeter_show_message), self);
    g_signal_connect(self->greeter, LIGHTDM_GREETER_SIGNAL_AUTHENTICATION_COMPLETE,
                     G_CALLBACK(on_greeter_authentication_complete), self);
    g_signal_connect(self->greeter, LIGHTDM_GREETER_SIGNAL_RESET, G_CALLBACK(on_greeter_reset),
                     self);
    self->user_list = lightdm_user_list_get_instance();
    /* The user list outlives self, so the connection must go when self does. */
    g_signal_connect_object(self->user_list, LIGHTDM_USER_LIST_SIGNAL_USER_CHANGED,
                            G_CALLBACK(on_user_changed), self, G_CONNECT_DEFAULT);
}

/** Returns a backend over liblightdm, not yet connected to the daemon. Caller owns it. */
TgBackend *
tg_lightdm_backend_new(void)
{
    return g_object_new(TG_TYPE_LIGHTDM_BACKEND, NULL);
}

/** Connects to the LightDM daemon without blocking the main loop. */
void
tg_lightdm_backend_connect(TgLightdmBackend *self, GCancellable *cancellable,
                           GAsyncReadyCallback callback, gpointer user_data)
{
    g_return_if_fail(TG_IS_LIGHTDM_BACKEND(self));

    GTask *task = g_task_new(self, cancellable, callback, user_data);
    g_task_set_source_tag(task, tg_lightdm_backend_connect);
    lightdm_greeter_connect_to_daemon(self->greeter, cancellable, on_greeter_connected, task);
}

/** Finishes tg_lightdm_backend_connect(). */
gboolean
tg_lightdm_backend_connect_finish(TgLightdmBackend *self, GAsyncResult *result, GError **error)
{
    g_return_val_if_fail(TG_IS_LIGHTDM_BACKEND(self), FALSE);
    g_return_val_if_fail(g_task_is_valid(result, self), FALSE);

    return g_task_propagate_boolean(G_TASK(result), error);
}
