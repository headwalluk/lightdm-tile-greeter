/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#pragma once

#include "backend.h"
#include "tiles.h"

#include <glib.h>

G_BEGIN_DECLS

#define LOGIN_ERROR (login_error_quark())

typedef enum {
    LOGIN_ERROR_WRONG_STATE,
} LoginError;

/* docs/development.md has the transitions. */
typedef enum {
    LOGIN_STATE_IDLE,
    LOGIN_STATE_AUTHENTICATING,
    LOGIN_STATE_PROMPTING,
    LOGIN_STATE_STARTING,
} LoginState;

/* What the UI is told. A message while IDLE belongs on the grid, otherwise on the chosen tile. */
typedef struct {
    void (*state_changed)(LoginState state, gpointer user_data);
    void (*show_prompt)(const gchar *text, gboolean is_secret, gpointer user_data);
    void (*show_message)(const gchar *text, gboolean is_error, gpointer user_data);
    void (*session_started)(const gchar *user_name, const gchar *session_key, gpointer user_data);
} LoginEvents;

typedef struct _Login Login;

GQuark login_error_quark(void);

Login *login_new(TgBackend *backend, guint prompt_timeout_seconds, const LoginEvents *events,
                 gpointer user_data) G_GNUC_WARN_UNUSED_RESULT;
void login_free(Login *login);

gboolean login_choose(Login *login, const Tile *tile, GError **error) G_GNUC_WARN_UNUSED_RESULT;
gboolean login_respond(Login *login, const gchar *response,
                       GError **error) G_GNUC_WARN_UNUSED_RESULT;
void login_cancel(Login *login);
void login_note_activity(Login *login);

LoginState login_get_state(const Login *login);
const gchar *login_get_tile_id(const Login *login);

G_DEFINE_AUTOPTR_CLEANUP_FUNC(Login, login_free)

G_END_DECLS
