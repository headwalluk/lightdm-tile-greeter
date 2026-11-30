/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#pragma once

#include "power-action.h"

#include <gio/gio.h>
#include <glib-object.h>

G_BEGIN_DECLS

#define TG_BACKEND_ERROR (tg_backend_error_quark())

typedef enum {
    TG_BACKEND_ERROR_NO_PROMPT,
    TG_BACKEND_ERROR_NOT_AUTHENTICATED,
    TG_BACKEND_ERROR_FAILED,
} TgBackendError;

/* A user that can log in, for fallback tiles. session_key is NULL when unknown. */
typedef struct {
    gchar *user_name;
    gchar *display_name;
    gchar *session_key;
} TgBackendUser;

#define TG_TYPE_BACKEND (tg_backend_get_type())
G_DECLARE_DERIVABLE_TYPE(TgBackend, tg_backend, TG, BACKEND, GObject)

/*
 * What the UI asks of LightDM. Answers to authenticate() and respond() arrive as the signals
 * show-prompt, show-message and authentication-complete; reset means start again from the grid;
 * user-changed means a user's details (such as whether they are logged in) changed.
 */
struct _TgBackendClass {
    GObjectClass parent_class;

    gboolean (*authenticate)(TgBackend *self, const gchar *user_name, GError **error);
    gboolean (*respond)(TgBackend *self, const gchar *response, GError **error);
    gboolean (*cancel)(TgBackend *self, GError **error);
    void (*start_session)(TgBackend *self, const gchar *session_key, GCancellable *cancellable,
                          GAsyncReadyCallback callback, gpointer user_data);
    gboolean (*start_session_finish)(TgBackend *self, GAsyncResult *result, GError **error);

    gboolean (*has_user)(TgBackend *self, const gchar *user_name);
    gboolean (*is_logged_in)(TgBackend *self, const gchar *user_name);
    gboolean (*has_session)(TgBackend *self, const gchar *session_key);
    gchar *(*dup_default_session)(TgBackend *self);
    GPtrArray *(*list_login_users)(TgBackend *self);
    gboolean (*can_power)(TgBackend *self, PowerAction action);
    gboolean (*power)(TgBackend *self, PowerAction action, GError **error);

    /* Optional: the base class uses GLib's main loop. */
    guint (*add_timeout_seconds)(TgBackend *self, guint interval_seconds, GSourceFunc callback,
                                 gpointer user_data);
    void (*remove_timeout)(TgBackend *self, guint timeout_id);
};

GQuark tg_backend_error_quark(void);

void tg_backend_user_free(TgBackendUser *user);
G_DEFINE_AUTOPTR_CLEANUP_FUNC(TgBackendUser, tg_backend_user_free)

gboolean tg_backend_authenticate(TgBackend *self, const gchar *user_name,
                                 GError **error) G_GNUC_WARN_UNUSED_RESULT;
gboolean tg_backend_respond(TgBackend *self, const gchar *response,
                            GError **error) G_GNUC_WARN_UNUSED_RESULT;
gboolean tg_backend_cancel(TgBackend *self, GError **error) G_GNUC_WARN_UNUSED_RESULT;
void tg_backend_start_session(TgBackend *self, const gchar *session_key, GCancellable *cancellable,
                              GAsyncReadyCallback callback, gpointer user_data);
gboolean tg_backend_start_session_finish(TgBackend *self, GAsyncResult *result,
                                         GError **error) G_GNUC_WARN_UNUSED_RESULT;

gboolean tg_backend_has_user(TgBackend *self, const gchar *user_name);
gboolean tg_backend_is_logged_in(TgBackend *self, const gchar *user_name);
gboolean tg_backend_has_session(TgBackend *self, const gchar *session_key);
gchar *tg_backend_dup_default_session(TgBackend *self) G_GNUC_WARN_UNUSED_RESULT;
GPtrArray *tg_backend_list_login_users(TgBackend *self) G_GNUC_WARN_UNUSED_RESULT;
gboolean tg_backend_can_power(TgBackend *self, PowerAction action);
gboolean tg_backend_power(TgBackend *self, PowerAction action,
                          GError **error) G_GNUC_WARN_UNUSED_RESULT;

guint tg_backend_add_timeout_seconds(TgBackend *self, guint interval_seconds, GSourceFunc callback,
                                     gpointer user_data);
void tg_backend_remove_timeout(TgBackend *self, guint timeout_id);

/* For subclasses: emit the signals. */
void tg_backend_emit_show_prompt(TgBackend *self, const gchar *text, gboolean is_secret);
void tg_backend_emit_show_message(TgBackend *self, const gchar *text, gboolean is_error);
void tg_backend_emit_authentication_complete(TgBackend *self, gboolean is_authenticated);
void tg_backend_emit_reset(TgBackend *self);
void tg_backend_emit_user_changed(TgBackend *self, const gchar *user_name);

G_END_DECLS
