/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#include "login.h"

#include <glib/gi18n.h>

/* GLib names the macro's own variable q. */
G_DEFINE_QUARK(login-error-quark, login_error) // NOLINT(readability-identifier-length)

struct _Login {
    TgBackend *backend;
    guint prompt_timeout_seconds;
    LoginEvents events;
    gpointer user_data;

    LoginState state;
    gchar *tile_id; /* the chosen tile, NULL while IDLE */
    gchar *user_name;
    gchar *session_key;
    gboolean has_answered_prompt; /* in this attempt */
    gboolean is_last_prompt_secret;
    guint timeout_id;
    GCancellable *start_cancellable;

    gulong show_prompt_handler_id;
    gulong show_message_handler_id;
    gulong authentication_complete_handler_id;
    gulong reset_handler_id;
};

static gboolean start_authentication(Login *login, GError **error);

/** Returns the state's name, for debug logging. The string is static. */
static const gchar *
state_name(LoginState state)
{
    const gchar *name = NULL;
    switch (state) {
        case LOGIN_STATE_IDLE:
            name = "idle";
            break;
        case LOGIN_STATE_AUTHENTICATING:
            name = "authenticating";
            break;
        case LOGIN_STATE_PROMPTING:
            name = "prompting";
            break;
        case LOGIN_STATE_STARTING:
            name = "starting";
            break;
    }
    return name;
}

/** Moves to state, telling the UI when it changes. */
static void
set_state(Login *login, LoginState state)
{
    if (login->state != state) {
        g_debug("Login: %s -> %s", state_name(login->state), state_name(state));
        login->state = state;
        login->events.state_changed(state, login->user_data);
    }
}

/** Stops the prompt timeout, if it is running. */
static void
stop_timeout(Login *login)
{
    if (login->timeout_id != 0) {
        tg_backend_remove_timeout(login->backend, login->timeout_id);
        login->timeout_id = 0;
    }
}

/** Gives up on a prompt left unanswered for prompt_timeout_seconds. */
static gboolean
on_prompt_timeout(gpointer user_data)
{
    Login *login = user_data;
    login->timeout_id = 0;
    g_message("The prompt for %s timed out", login->user_name);
    login_cancel(login);
    return G_SOURCE_REMOVE;
}

/** Starts or restarts the prompt timeout; a timeout of 0 never fires. */
static void
restart_timeout(Login *login)
{
    stop_timeout(login);
    if (login->prompt_timeout_seconds > 0) {
        login->timeout_id = tg_backend_add_timeout_seconds(
            login->backend, login->prompt_timeout_seconds, on_prompt_timeout, login);
    }
}

/** Forgets the chosen tile and everything about the attempt. */
static void
clear_attempt(Login *login)
{
    stop_timeout(login);
    g_cancellable_cancel(login->start_cancellable);
    g_clear_object(&login->start_cancellable);
    g_clear_pointer(&login->tile_id, g_free);
    g_clear_pointer(&login->user_name, g_free);
    g_clear_pointer(&login->session_key, g_free);
    login->has_answered_prompt = FALSE;
    login->is_last_prompt_secret = FALSE;
}

/** Ends the attempt and returns to IDLE, then shows error_text (when set) on the grid. */
static void
fail_attempt(Login *login, const gchar *error_text)
{
    clear_attempt(login);
    set_state(login, LOGIN_STATE_IDLE);
    if (error_text != NULL) {
        login->events.show_message(error_text, TRUE, login->user_data);
    }
}

/** Shows PAM's prompt, if an authentication is waiting for one. */
static void
on_show_prompt(G_GNUC_UNUSED TgBackend *backend, const gchar *text, gboolean is_secret,
               gpointer user_data)
{
    Login *login = user_data;
    if (login->state != LOGIN_STATE_AUTHENTICATING) {
        g_debug("Login: ignoring a prompt while %s", state_name(login->state));
    } else {
        login->is_last_prompt_secret = is_secret;
        set_state(login, LOGIN_STATE_PROMPTING);
        restart_timeout(login);
        login->events.show_prompt(text, is_secret, login->user_data);
    }
}

/** Passes PAM's message on, if an attempt is in progress. */
static void
on_show_message(G_GNUC_UNUSED TgBackend *backend, const gchar *text, gboolean is_error,
                gpointer user_data)
{
    Login *login = user_data;
    if (login->state == LOGIN_STATE_IDLE) {
        g_debug("Login: ignoring a message while idle");
    } else {
        login->events.show_message(text, is_error, login->user_data);
    }
}

/** Finishes starting the session; on success the greeter is about to end. */
static void
on_start_session_finished(GObject *source, GAsyncResult *result, gpointer user_data)
{
    g_autoptr(GError) error = NULL;
    gboolean is_started = tg_backend_start_session_finish(TG_BACKEND(source), result, &error);
    if (!is_started && g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
        /* Cancelled by clear_attempt(), possibly from login_free(): user_data may be gone. */
        g_debug("Login: session start cancelled");
    } else if (!is_started) {
        Login *login = user_data;
        g_warning("Can't start session %s for %s: %s",
                  login->session_key == NULL ? "(default)" : login->session_key, login->user_name,
                  error->message);
        g_autofree gchar *error_text =
            g_strdup_printf(_("The session couldn't be started: %s"), error->message);
        fail_attempt(login, error_text);
    } else {
        Login *login = user_data;
        g_autofree gchar *user_name = g_steal_pointer(&login->user_name);
        g_autofree gchar *session_key = g_steal_pointer(&login->session_key);
        g_message("Started session %s for %s", session_key == NULL ? "(default)" : session_key,
                  user_name);
        clear_attempt(login);
        set_state(login, LOGIN_STATE_IDLE);
        login->events.session_started(user_name, session_key, login->user_data);
    }
}

/** Starts the session after success, or asks again after a failed answer. */
static void
on_authentication_complete(G_GNUC_UNUSED TgBackend *backend, gboolean is_authenticated,
                           gpointer user_data)
{
    Login *login = user_data;
    g_autoptr(GError) error = NULL;
    if (login->state != LOGIN_STATE_AUTHENTICATING && login->state != LOGIN_STATE_PROMPTING) {
        g_debug("Login: ignoring authentication-complete while %s", state_name(login->state));
    } else if (is_authenticated) {
        g_message("Authenticated %s", login->user_name);
        stop_timeout(login);
        set_state(login, LOGIN_STATE_STARTING);
        login->start_cancellable = g_cancellable_new();
        tg_backend_start_session(login->backend, login->session_key, login->start_cancellable,
                                 on_start_session_finished, login);
    } else if (!login->has_answered_prompt) {
        g_message("Authentication failed for %s without a prompt", login->user_name);
        g_autofree gchar *error_text =
            g_strdup_printf(_("Couldn't log in as %s."), login->user_name);
        fail_attempt(login, error_text);
    } else {
        g_message("Authentication failed for %s", login->user_name);
        login->events.show_message(login->is_last_prompt_secret ? _("Wrong password. Try again.")
                                                                : _("That didn't work. Try again."),
                                   TRUE, login->user_data);
        if (!start_authentication(login, &error)) {
            g_warning("Can't authenticate %s again: %s", login->user_name, error->message);
            fail_attempt(login, _("Couldn't start logging in again."));
        }
    }
}

/** Abandons any attempt when LightDM resets the greeter. */
static void
on_reset(G_GNUC_UNUSED TgBackend *backend, gpointer user_data)
{
    Login *login = user_data;
    g_message("LightDM reset the greeter");
    clear_attempt(login);
    set_state(login, LOGIN_STATE_IDLE);
}

/** Asks the backend to authenticate the chosen user; on failure, back to IDLE. */
static gboolean
start_authentication(Login *login, GError **error)
{
    login->has_answered_prompt = FALSE;
    set_state(login, LOGIN_STATE_AUTHENTICATING);
    gboolean is_started = tg_backend_authenticate(login->backend, login->user_name, error);
    if (!is_started) {
        clear_attempt(login);
        set_state(login, LOGIN_STATE_IDLE);
    }
    return is_started;
}

/** Returns a login state machine driving backend. Caller owns the result. */
Login *
login_new(TgBackend *backend, guint prompt_timeout_seconds, const LoginEvents *events,
          gpointer user_data)
{
    g_return_val_if_fail(TG_IS_BACKEND(backend), NULL);
    g_return_val_if_fail(events != NULL, NULL);
    g_return_val_if_fail(events->state_changed != NULL && events->show_prompt != NULL &&
                             events->show_message != NULL && events->session_started != NULL,
                         NULL);

    Login *login = g_new0(Login, 1);
    login->backend = g_object_ref(backend);
    login->prompt_timeout_seconds = prompt_timeout_seconds;
    login->events = *events;
    login->user_data = user_data;
    login->state = LOGIN_STATE_IDLE;
    login->show_prompt_handler_id =
        g_signal_connect(backend, "show-prompt", G_CALLBACK(on_show_prompt), login);
    login->show_message_handler_id =
        g_signal_connect(backend, "show-message", G_CALLBACK(on_show_message), login);
    login->authentication_complete_handler_id = g_signal_connect(
        backend, "authentication-complete", G_CALLBACK(on_authentication_complete), login);
    login->reset_handler_id = g_signal_connect(backend, "reset", G_CALLBACK(on_reset), login);
    return login;
}

/** Cancels any attempt, disconnects from the backend and frees login; accepts NULL. */
void
login_free(Login *login)
{
    if (login == NULL) {
        return;
    }
    g_clear_signal_handler(&login->show_prompt_handler_id, login->backend);
    g_clear_signal_handler(&login->show_message_handler_id, login->backend);
    g_clear_signal_handler(&login->authentication_complete_handler_id, login->backend);
    g_clear_signal_handler(&login->reset_handler_id, login->backend);
    if (login->state != LOGIN_STATE_IDLE) {
        g_autoptr(GError) error = NULL;
        if (!tg_backend_cancel(login->backend, &error)) {
            g_warning("Can't cancel the authentication of %s: %s", login->user_name,
                      error->message);
        }
    }
    clear_attempt(login);
    g_clear_object(&login->backend);
    g_free(login);
}

/** Starts logging in as tile's user, cancelling any other attempt first. */
gboolean
login_choose(Login *login, const Tile *tile, GError **error)
{
    g_return_val_if_fail(login != NULL, FALSE);
    g_return_val_if_fail(tile != NULL, FALSE);
    g_return_val_if_fail(error == NULL || *error == NULL, FALSE);

    gboolean is_started = FALSE;
    if (login->state == LOGIN_STATE_STARTING) {
        g_set_error(error, LOGIN_ERROR, LOGIN_ERROR_WRONG_STATE,
                    "A session is already starting for %s", login->user_name);
    } else {
        login_cancel(login);
        login->tile_id = g_strdup(tile->id);
        login->user_name = g_strdup(tile->user_name);
        login->session_key = g_strdup(tile->session_key);
        g_message("Logging in as %s for tile %s", login->user_name, login->tile_id);
        is_started = start_authentication(login, error);
    }
    return is_started;
}

/** Answers the current prompt. response is passed straight on, never kept. */
gboolean
login_respond(Login *login, const gchar *response, GError **error)
{
    g_return_val_if_fail(login != NULL, FALSE);
    g_return_val_if_fail(response != NULL, FALSE);
    g_return_val_if_fail(error == NULL || *error == NULL, FALSE);

    gboolean is_sent = FALSE;
    if (login->state != LOGIN_STATE_PROMPTING) {
        g_set_error(error, LOGIN_ERROR, LOGIN_ERROR_WRONG_STATE,
                    "No prompt is waiting for an answer");
    } else {
        stop_timeout(login);
        login->has_answered_prompt = TRUE;
        set_state(login, LOGIN_STATE_AUTHENTICATING);
        is_sent = tg_backend_respond(login->backend, response, error);
        if (!is_sent) {
            login_cancel(login);
        }
    }
    return is_sent;
}

/** Abandons the attempt in progress, if any, and returns to IDLE. */
void
login_cancel(Login *login)
{
    g_return_if_fail(login != NULL);

    if (login->state != LOGIN_STATE_IDLE) {
        g_autoptr(GError) error = NULL;
        g_message("Cancelled logging in as %s", login->user_name);
        if (!tg_backend_cancel(login->backend, &error)) {
            g_warning("Can't cancel the authentication of %s: %s", login->user_name,
                      error->message);
        }
        clear_attempt(login);
        set_state(login, LOGIN_STATE_IDLE);
    }
}

/** Restarts the prompt timeout because the person is typing. */
void
login_note_activity(Login *login)
{
    g_return_if_fail(login != NULL);

    if (login->state == LOGIN_STATE_PROMPTING) {
        restart_timeout(login);
    }
}

/** Returns the current state. */
LoginState
login_get_state(const Login *login)
{
    g_return_val_if_fail(login != NULL, LOGIN_STATE_IDLE);

    return login->state;
}

/** Returns the chosen tile's id, or NULL while IDLE. Owned by login. */
const gchar *
login_get_tile_id(const Login *login)
{
    g_return_val_if_fail(login != NULL, NULL);

    return login->tile_id;
}
