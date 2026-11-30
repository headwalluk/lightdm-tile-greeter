/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#include "backend-demo.h"

#include <glib/gi18n.h>

/* What the demo backend will tell the UI next, from an idle callback, as LightDM would. */
typedef enum {
    DEMO_EVENT_PROMPT,
    DEMO_EVENT_AUTHENTICATED,
    DEMO_EVENT_NOT_AUTHENTICATED,
} DemoEvent;

typedef struct {
    GStrv user_names;
    GStrv session_keys;
    GStrv no_password_user_names;

    gchar *authenticating_user_name; /* NULL when no authentication is in progress */
    gboolean is_prompting;
    gboolean is_authenticated;
    DemoEvent pending_event;
    guint pending_source_id;
} TgDemoBackendPrivate;

G_DEFINE_TYPE_WITH_PRIVATE(TgDemoBackend, tg_demo_backend, TG_TYPE_BACKEND)

/** Drops any authentication in progress and any event not yet delivered. */
static void
clear_authentication(TgDemoBackend *self)
{
    TgDemoBackendPrivate *priv = tg_demo_backend_get_instance_private(self);
    g_clear_handle_id(&priv->pending_source_id, g_source_remove);
    g_clear_pointer(&priv->authenticating_user_name, g_free);
    priv->is_prompting = FALSE;
    priv->is_authenticated = FALSE;
}

/** Delivers the pending event as a backend signal. */
static gboolean
deliver_pending_event(gpointer user_data)
{
    TgDemoBackend *self = TG_DEMO_BACKEND(user_data);
    TgDemoBackendPrivate *priv = tg_demo_backend_get_instance_private(self);
    priv->pending_source_id = 0;
    switch (priv->pending_event) {
        case DEMO_EVENT_PROMPT:
            priv->is_prompting = TRUE;
            tg_backend_emit_show_prompt(TG_BACKEND(self), _("Password:"), TRUE);
            break;
        case DEMO_EVENT_AUTHENTICATED:
            priv->is_authenticated = TRUE;
            tg_backend_emit_authentication_complete(TG_BACKEND(self), TRUE);
            break;
        case DEMO_EVENT_NOT_AUTHENTICATED:
            g_clear_pointer(&priv->authenticating_user_name, g_free);
            tg_backend_emit_authentication_complete(TG_BACKEND(self), FALSE);
            break;
    }
    return G_SOURCE_REMOVE;
}

/** Queues event for delivery from the main loop, replacing any not yet delivered. */
static void
schedule_event(TgDemoBackend *self, DemoEvent event)
{
    TgDemoBackendPrivate *priv = tg_demo_backend_get_instance_private(self);
    g_clear_handle_id(&priv->pending_source_id, g_source_remove);
    priv->pending_event = event;
    priv->pending_source_id = g_idle_add(deliver_pending_event, self);
}

/** Starts a fake authentication: a password prompt, unless the user needs none. */
static gboolean
demo_authenticate(TgBackend *backend, const gchar *user_name, G_GNUC_UNUSED GError **error)
{
    TgDemoBackend *self = TG_DEMO_BACKEND(backend);
    TgDemoBackendPrivate *priv = tg_demo_backend_get_instance_private(self);
    clear_authentication(self);
    priv->authenticating_user_name = g_strdup(user_name);
    gboolean is_passwordless =
        g_strv_contains((const gchar *const *)priv->no_password_user_names, user_name);
    schedule_event(self, is_passwordless ? DEMO_EVENT_AUTHENTICATED : DEMO_EVENT_PROMPT);
    return TRUE;
}

/** Checks a response against TG_DEMO_BACKEND_PASSWORD. */
static gboolean
demo_respond(TgBackend *backend, const gchar *response, GError **error)
{
    TgDemoBackend *self = TG_DEMO_BACKEND(backend);
    TgDemoBackendPrivate *priv = tg_demo_backend_get_instance_private(self);
    gboolean is_accepted = FALSE;
    if (!priv->is_prompting) {
        g_set_error(error, TG_BACKEND_ERROR, TG_BACKEND_ERROR_NO_PROMPT,
                    "No prompt is waiting for a response");
    } else {
        priv->is_prompting = FALSE;
        gboolean is_correct = g_strcmp0(response, TG_DEMO_BACKEND_PASSWORD) == 0;
        schedule_event(self, is_correct ? DEMO_EVENT_AUTHENTICATED : DEMO_EVENT_NOT_AUTHENTICATED);
        is_accepted = TRUE;
    }
    return is_accepted;
}

/** Cancels the fake authentication. */
static gboolean
demo_cancel(TgBackend *backend, G_GNUC_UNUSED GError **error)
{
    clear_authentication(TG_DEMO_BACKEND(backend));
    return TRUE;
}

/** Logs the session that would have started, and finishes successfully. */
static void
demo_start_session(TgBackend *backend, const gchar *session_key, GCancellable *cancellable,
                   GAsyncReadyCallback callback, gpointer user_data)
{
    TgDemoBackend *self = TG_DEMO_BACKEND(backend);
    TgDemoBackendPrivate *priv = tg_demo_backend_get_instance_private(self);
    g_autoptr(GTask) task = g_task_new(self, cancellable, callback, user_data);
    g_task_set_source_tag(task, demo_start_session);
    if (!priv->is_authenticated) {
        g_task_return_new_error(task, TG_BACKEND_ERROR, TG_BACKEND_ERROR_NOT_AUTHENTICATED,
                                "No user is authenticated");
    } else {
        g_message("Demo mode: would start session %s for %s",
                  session_key == NULL ? "(default)" : session_key, priv->authenticating_user_name);
        clear_authentication(self);
        g_task_return_boolean(task, TRUE);
    }
}

/** Finishes demo_start_session(). */
static gboolean
demo_start_session_finish(TgBackend *backend, GAsyncResult *result, GError **error)
{
    g_return_val_if_fail(g_task_is_valid(result, backend), FALSE);

    return g_task_propagate_boolean(G_TASK(result), error);
}

/** Says whether user_name is one of the demo's users. */
static gboolean
demo_has_user(TgBackend *backend, const gchar *user_name)
{
    TgDemoBackend *self = TG_DEMO_BACKEND(backend);
    TgDemoBackendPrivate *priv = tg_demo_backend_get_instance_private(self);
    return g_strv_contains((const gchar *const *)priv->user_names, user_name);
}

/** Says no: the demo has no running sessions. */
static gboolean
demo_is_logged_in(G_GNUC_UNUSED TgBackend *backend, G_GNUC_UNUSED const gchar *user_name)
{
    return FALSE;
}

/** Says whether session_key is one of the demo's sessions. */
static gboolean
demo_has_session(TgBackend *backend, const gchar *session_key)
{
    TgDemoBackend *self = TG_DEMO_BACKEND(backend);
    TgDemoBackendPrivate *priv = tg_demo_backend_get_instance_private(self);
    return g_strv_contains((const gchar *const *)priv->session_keys, session_key);
}

/** Returns the first demo session, or NULL. Caller owns the result. */
static gchar *
demo_dup_default_session(TgBackend *backend)
{
    TgDemoBackend *self = TG_DEMO_BACKEND(backend);
    TgDemoBackendPrivate *priv = tg_demo_backend_get_instance_private(self);
    return g_strdup(priv->session_keys[0]);
}

/** Lists the demo's users, each with no last session. Caller owns the result. */
static GPtrArray *
demo_list_login_users(TgBackend *backend)
{
    TgDemoBackend *self = TG_DEMO_BACKEND(backend);
    TgDemoBackendPrivate *priv = tg_demo_backend_get_instance_private(self);
    GPtrArray *users = g_ptr_array_new_with_free_func((GDestroyNotify)tg_backend_user_free);
    for (guint user_index = 0; priv->user_names[user_index] != NULL; user_index++) {
        TgBackendUser *user = g_new0(TgBackendUser, 1);
        user->user_name = g_strdup(priv->user_names[user_index]);
        user->display_name = g_strdup(priv->user_names[user_index]);
        g_ptr_array_add(users, user);
    }
    return users;
}

/** Says yes: every power action is allowed in the demo. */
static gboolean
demo_can_power(G_GNUC_UNUSED TgBackend *backend, G_GNUC_UNUSED PowerAction action)
{
    return TRUE;
}

/** Logs the power action that would have happened. */
static gboolean
demo_power(G_GNUC_UNUSED TgBackend *backend, PowerAction action, G_GNUC_UNUSED GError **error)
{
    g_message("Demo mode: would %s", power_action_to_name(action));
    return TRUE;
}

/** Removes the pending event source, which holds a plain pointer to self. */
static void
tg_demo_backend_dispose(GObject *object)
{
    clear_authentication(TG_DEMO_BACKEND(object));
    G_OBJECT_CLASS(tg_demo_backend_parent_class)->dispose(object);
}

/** Frees the demo's lists. */
static void
tg_demo_backend_finalize(GObject *object)
{
    TgDemoBackend *self = TG_DEMO_BACKEND(object);
    TgDemoBackendPrivate *priv = tg_demo_backend_get_instance_private(self);
    g_clear_pointer(&priv->user_names, g_strfreev);
    g_clear_pointer(&priv->session_keys, g_strfreev);
    g_clear_pointer(&priv->no_password_user_names, g_strfreev);
    G_OBJECT_CLASS(tg_demo_backend_parent_class)->finalize(object);
}

/** Fills in the Backend functions. */
static void
tg_demo_backend_class_init(TgDemoBackendClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS(klass);
    object_class->dispose = tg_demo_backend_dispose;
    object_class->finalize = tg_demo_backend_finalize;

    TgBackendClass *backend_class = TG_BACKEND_CLASS(klass);
    backend_class->authenticate = demo_authenticate;
    backend_class->respond = demo_respond;
    backend_class->cancel = demo_cancel;
    backend_class->start_session = demo_start_session;
    backend_class->start_session_finish = demo_start_session_finish;
    backend_class->has_user = demo_has_user;
    backend_class->is_logged_in = demo_is_logged_in;
    backend_class->has_session = demo_has_session;
    backend_class->dup_default_session = demo_dup_default_session;
    backend_class->list_login_users = demo_list_login_users;
    backend_class->can_power = demo_can_power;
    backend_class->power = demo_power;
}

/** Sets which users and sessions exist, and who needs no password; for subclasses' constructors. */
void
tg_demo_backend_set_world(TgDemoBackend *self, const gchar *const *user_names,
                          const gchar *const *session_keys,
                          const gchar *const *no_password_user_names)
{
    g_return_if_fail(TG_IS_DEMO_BACKEND(self));
    g_return_if_fail(user_names != NULL);
    g_return_if_fail(session_keys != NULL);
    g_return_if_fail(no_password_user_names != NULL);

    TgDemoBackendPrivate *priv = tg_demo_backend_get_instance_private(self);
    g_strfreev(priv->user_names);
    g_strfreev(priv->session_keys);
    g_strfreev(priv->no_password_user_names);
    priv->user_names = g_strdupv((gchar **)user_names);
    priv->session_keys = g_strdupv((gchar **)session_keys);
    priv->no_password_user_names = g_strdupv((gchar **)no_password_user_names);
}

/** Starts with empty lists, so a demo backend is usable before tg_demo_backend_set_world(). */
static void
tg_demo_backend_init(TgDemoBackend *self)
{
    TgDemoBackendPrivate *priv = tg_demo_backend_get_instance_private(self);
    priv->user_names = g_new0(gchar *, 1);
    priv->session_keys = g_new0(gchar *, 1);
    priv->no_password_user_names = g_new0(gchar *, 1);
}

/** Returns a demo backend in which exactly these users and sessions exist. Caller owns it. */
TgBackend *
tg_demo_backend_new(const gchar *const *user_names, const gchar *const *session_keys,
                    const gchar *const *no_password_user_names)
{
    g_return_val_if_fail(user_names != NULL, NULL);
    g_return_val_if_fail(session_keys != NULL, NULL);
    g_return_val_if_fail(no_password_user_names != NULL, NULL);

    TgDemoBackend *self = g_object_new(TG_TYPE_DEMO_BACKEND, NULL);
    tg_demo_backend_set_world(self, user_names, session_keys, no_password_user_names);
    return TG_BACKEND(self);
}
