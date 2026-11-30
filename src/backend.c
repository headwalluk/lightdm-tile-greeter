/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#include "backend.h"

/* GLib names the macro's own variable q. */
G_DEFINE_QUARK(tg-backend-error-quark, tg_backend_error) // NOLINT(readability-identifier-length)

G_DEFINE_ABSTRACT_TYPE(TgBackend, tg_backend, G_TYPE_OBJECT)

typedef enum {
    SIGNAL_SHOW_PROMPT,
    SIGNAL_SHOW_MESSAGE,
    SIGNAL_AUTHENTICATION_COMPLETE,
    SIGNAL_RESET,
    SIGNAL_USER_CHANGED,
    SIGNAL_COUNT,
} BackendSignal;

static guint backend_signals[SIGNAL_COUNT];

/** Frees a TgBackendUser and its strings; accepts NULL. */
void
tg_backend_user_free(TgBackendUser *user)
{
    if (user == NULL) {
        return;
    }
    g_free(user->user_name);
    g_free(user->display_name);
    g_free(user->session_key);
    g_free(user);
}

/** Adds a GLib main-loop timeout; the default add_timeout_seconds. */
static guint
default_add_timeout_seconds(G_GNUC_UNUSED TgBackend *self, guint interval_seconds,
                            GSourceFunc callback, gpointer user_data)
{
    return g_timeout_add_seconds(interval_seconds, callback, user_data);
}

/** Removes a GLib main-loop timeout; the default remove_timeout. */
static void
default_remove_timeout(G_GNUC_UNUSED TgBackend *self, guint timeout_id)
{
    g_source_remove(timeout_id);
}

/** Registers the signals and the default timer functions. */
static void
tg_backend_class_init(TgBackendClass *klass)
{
    klass->add_timeout_seconds = default_add_timeout_seconds;
    klass->remove_timeout = default_remove_timeout;

    backend_signals[SIGNAL_SHOW_PROMPT] =
        g_signal_new("show-prompt", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0, NULL, NULL,
                     NULL, G_TYPE_NONE, 2, G_TYPE_STRING, G_TYPE_BOOLEAN);
    backend_signals[SIGNAL_SHOW_MESSAGE] =
        g_signal_new("show-message", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0, NULL, NULL,
                     NULL, G_TYPE_NONE, 2, G_TYPE_STRING, G_TYPE_BOOLEAN);
    backend_signals[SIGNAL_AUTHENTICATION_COMPLETE] =
        g_signal_new("authentication-complete", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0,
                     NULL, NULL, NULL, G_TYPE_NONE, 1, G_TYPE_BOOLEAN);
    backend_signals[SIGNAL_RESET] = g_signal_new(
        "reset", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0, NULL, NULL, NULL, G_TYPE_NONE, 0);
    backend_signals[SIGNAL_USER_CHANGED] =
        g_signal_new("user-changed", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0, NULL, NULL,
                     NULL, G_TYPE_NONE, 1, G_TYPE_STRING);
}

/** Nothing to set up: the base class has no instance state. */
static void
tg_backend_init(G_GNUC_UNUSED TgBackend *self)
{
}

/** Starts authenticating user_name; PAM's questions follow as signals. */
gboolean
tg_backend_authenticate(TgBackend *self, const gchar *user_name, GError **error)
{
    g_return_val_if_fail(TG_IS_BACKEND(self), FALSE);
    g_return_val_if_fail(user_name != NULL, FALSE);
    g_return_val_if_fail(error == NULL || *error == NULL, FALSE);

    return TG_BACKEND_GET_CLASS(self)->authenticate(self, user_name, error);
}

/** Answers the current prompt. The caller wipes response afterwards. */
gboolean
tg_backend_respond(TgBackend *self, const gchar *response, GError **error)
{
    g_return_val_if_fail(TG_IS_BACKEND(self), FALSE);
    g_return_val_if_fail(response != NULL, FALSE);
    g_return_val_if_fail(error == NULL || *error == NULL, FALSE);

    return TG_BACKEND_GET_CLASS(self)->respond(self, response, error);
}

/** Cancels any authentication in progress. */
gboolean
tg_backend_cancel(TgBackend *self, GError **error)
{
    g_return_val_if_fail(TG_IS_BACKEND(self), FALSE);
    g_return_val_if_fail(error == NULL || *error == NULL, FALSE);

    return TG_BACKEND_GET_CLASS(self)->cancel(self, error);
}

/** Starts session_key (NULL for the default) for the authenticated user. */
void
tg_backend_start_session(TgBackend *self, const gchar *session_key, GCancellable *cancellable,
                         GAsyncReadyCallback callback, gpointer user_data)
{
    g_return_if_fail(TG_IS_BACKEND(self));

    TG_BACKEND_GET_CLASS(self)->start_session(self, session_key, cancellable, callback, user_data);
}

/** Finishes tg_backend_start_session(). */
gboolean
tg_backend_start_session_finish(TgBackend *self, GAsyncResult *result, GError **error)
{
    g_return_val_if_fail(TG_IS_BACKEND(self), FALSE);
    g_return_val_if_fail(error == NULL || *error == NULL, FALSE);

    return TG_BACKEND_GET_CLASS(self)->start_session_finish(self, result, error);
}

/** Says whether user_name is an account that can log in. */
gboolean
tg_backend_has_user(TgBackend *self, const gchar *user_name)
{
    g_return_val_if_fail(TG_IS_BACKEND(self), FALSE);
    g_return_val_if_fail(user_name != NULL, FALSE);

    return TG_BACKEND_GET_CLASS(self)->has_user(self, user_name);
}

/** Says whether user_name already has a running session. */
gboolean
tg_backend_is_logged_in(TgBackend *self, const gchar *user_name)
{
    g_return_val_if_fail(TG_IS_BACKEND(self), FALSE);
    g_return_val_if_fail(user_name != NULL, FALSE);

    return TG_BACKEND_GET_CLASS(self)->is_logged_in(self, user_name);
}

/** Says whether session_key is an installed session. */
gboolean
tg_backend_has_session(TgBackend *self, const gchar *session_key)
{
    g_return_val_if_fail(TG_IS_BACKEND(self), FALSE);
    g_return_val_if_fail(session_key != NULL, FALSE);

    return TG_BACKEND_GET_CLASS(self)->has_session(self, session_key);
}

/** Returns LightDM's default session, or NULL if it has none. Caller owns the result. */
gchar *
tg_backend_dup_default_session(TgBackend *self)
{
    g_return_val_if_fail(TG_IS_BACKEND(self), NULL);

    return TG_BACKEND_GET_CLASS(self)->dup_default_session(self);
}

/** Lists the users that may log in, as TgBackendUser. Caller owns the result. */
GPtrArray *
tg_backend_list_login_users(TgBackend *self)
{
    g_return_val_if_fail(TG_IS_BACKEND(self), NULL);

    return TG_BACKEND_GET_CLASS(self)->list_login_users(self);
}

/** Says whether action is allowed now. */
gboolean
tg_backend_can_power(TgBackend *self, PowerAction action)
{
    g_return_val_if_fail(TG_IS_BACKEND(self), FALSE);

    return TG_BACKEND_GET_CLASS(self)->can_power(self, action);
}

/** Asks for action (shut down, restart, ...). */
gboolean
tg_backend_power(TgBackend *self, PowerAction action, GError **error)
{
    g_return_val_if_fail(TG_IS_BACKEND(self), FALSE);
    g_return_val_if_fail(error == NULL || *error == NULL, FALSE);

    return TG_BACKEND_GET_CLASS(self)->power(self, action, error);
}

/** Calls callback after interval_seconds; returns an id for tg_backend_remove_timeout(). */
guint
tg_backend_add_timeout_seconds(TgBackend *self, guint interval_seconds, GSourceFunc callback,
                               gpointer user_data)
{
    g_return_val_if_fail(TG_IS_BACKEND(self), 0);
    g_return_val_if_fail(callback != NULL, 0);

    return TG_BACKEND_GET_CLASS(self)->add_timeout_seconds(self, interval_seconds, callback,
                                                           user_data);
}

/** Cancels a timeout from tg_backend_add_timeout_seconds() that hasn't fired. */
void
tg_backend_remove_timeout(TgBackend *self, guint timeout_id)
{
    g_return_if_fail(TG_IS_BACKEND(self));
    g_return_if_fail(timeout_id != 0);

    TG_BACKEND_GET_CLASS(self)->remove_timeout(self, timeout_id);
}

/** Emits show-prompt. */
void
tg_backend_emit_show_prompt(TgBackend *self, const gchar *text, gboolean is_secret)
{
    g_return_if_fail(TG_IS_BACKEND(self));

    g_signal_emit(self, backend_signals[SIGNAL_SHOW_PROMPT], 0, text, is_secret);
}

/** Emits show-message. */
void
tg_backend_emit_show_message(TgBackend *self, const gchar *text, gboolean is_error)
{
    g_return_if_fail(TG_IS_BACKEND(self));

    g_signal_emit(self, backend_signals[SIGNAL_SHOW_MESSAGE], 0, text, is_error);
}

/** Emits authentication-complete. */
void
tg_backend_emit_authentication_complete(TgBackend *self, gboolean is_authenticated)
{
    g_return_if_fail(TG_IS_BACKEND(self));

    g_signal_emit(self, backend_signals[SIGNAL_AUTHENTICATION_COMPLETE], 0, is_authenticated);
}

/** Emits reset. */
void
tg_backend_emit_reset(TgBackend *self)
{
    g_return_if_fail(TG_IS_BACKEND(self));

    g_signal_emit(self, backend_signals[SIGNAL_RESET], 0);
}

/** Emits user-changed. */
void
tg_backend_emit_user_changed(TgBackend *self, const gchar *user_name)
{
    g_return_if_fail(TG_IS_BACKEND(self));
    g_return_if_fail(user_name != NULL);

    g_signal_emit(self, backend_signals[SIGNAL_USER_CHANGED], 0, user_name);
}
