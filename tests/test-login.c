/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#include "login.h"

#include "backend-demo.h"

#include <string.h>

/* A demo backend whose one timer fires only when the test says so. */
#define TEST_TYPE_FAKE_CLOCK_BACKEND (test_fake_clock_backend_get_type())
G_DECLARE_FINAL_TYPE(TestFakeClockBackend, test_fake_clock_backend, TEST, FAKE_CLOCK_BACKEND,
                     TgDemoBackend)

struct _TestFakeClockBackend {
    TgDemoBackend parent_instance;
    GSourceFunc callback;
    gpointer callback_data;
    guint timeout_id;
    guint next_timeout_id;
    guint added_count;
};

G_DEFINE_FINAL_TYPE(TestFakeClockBackend, test_fake_clock_backend, TG_TYPE_DEMO_BACKEND)

/** Records the one pending timer instead of scheduling it. */
static guint
fake_add_timeout_seconds(TgBackend *backend, G_GNUC_UNUSED guint interval_seconds,
                         GSourceFunc callback, gpointer user_data)
{
    TestFakeClockBackend *self = TEST_FAKE_CLOCK_BACKEND(backend);
    g_assert_cmpuint(self->timeout_id, ==, 0);
    self->callback = callback;
    self->callback_data = user_data;
    self->next_timeout_id++;
    self->timeout_id = self->next_timeout_id;
    self->added_count++;
    return self->timeout_id;
}

/** Forgets the pending timer. */
static void
fake_remove_timeout(TgBackend *backend, guint timeout_id)
{
    TestFakeClockBackend *self = TEST_FAKE_CLOCK_BACKEND(backend);
    g_assert_cmpuint(timeout_id, ==, self->timeout_id);
    self->timeout_id = 0;
}

static void
test_fake_clock_backend_class_init(TestFakeClockBackendClass *klass)
{
    TgBackendClass *backend_class = TG_BACKEND_CLASS(klass);
    backend_class->add_timeout_seconds = fake_add_timeout_seconds;
    backend_class->remove_timeout = fake_remove_timeout;
}

static void
test_fake_clock_backend_init(G_GNUC_UNUSED TestFakeClockBackend *self)
{
}

/** Fires the pending timer, as if its interval had passed. */
static void
fire_timeout(TestFakeClockBackend *self)
{
    g_assert_cmpuint(self->timeout_id, !=, 0);
    self->timeout_id = 0;
    gboolean is_repeating = self->callback(self->callback_data);
    g_assert_false(is_repeating);
}

static const gchar *const DEMO_USERS[] = {"alice", "bob", NULL};
static const gchar *const DEMO_SESSIONS[] = {"openbox", "xfce", NULL};
static const gchar *const NO_PASSWORD_USERS[] = {"bob", NULL};
/* Tile owns its strings, so its fields aren't const; login only reads them. */
static const Tile ALICE_TILE = {
    (gchar *)"desktop", (gchar *)"Desktop", (gchar *)"alice", (gchar *)"openbox", NULL, NULL};
static const Tile BOB_TILE = {
    (gchar *)"remote", (gchar *)"Remote", (gchar *)"bob", (gchar *)"xfce", NULL, NULL};

/* One test's world: the backend, the login, and every event the UI was told. */
typedef struct {
    TestFakeClockBackend *backend;
    Login *login;
    GPtrArray *events;
} Fixture;

/** Records a state change. */
static void
record_state_changed(LoginState state, gpointer user_data)
{
    static const gchar *const STATE_NAMES[] = {"idle", "authenticating", "prompting", "starting"};
    Fixture *fixture = user_data;
    g_ptr_array_add(fixture->events, g_strdup_printf("state:%s", STATE_NAMES[state]));
}

/** Records a prompt. */
static void
record_show_prompt(const gchar *text, gboolean is_secret, gpointer user_data)
{
    Fixture *fixture = user_data;
    g_ptr_array_add(fixture->events,
                    g_strdup_printf("prompt:%s:%s", is_secret ? "secret" : "plain", text));
}

/** Records a message. */
static void
record_show_message(const gchar *text, gboolean is_error, gpointer user_data)
{
    Fixture *fixture = user_data;
    g_ptr_array_add(fixture->events,
                    g_strdup_printf("message:%s:%s", is_error ? "error" : "info", text));
}

/** Records a session start. */
static void
record_session_started(const gchar *user_name, const gchar *session_key, gpointer user_data)
{
    Fixture *fixture = user_data;
    g_ptr_array_add(fixture->events, g_strdup_printf("started:%s:%s", user_name, session_key));
}

static const LoginEvents RECORDING_EVENTS = {
    record_state_changed,
    record_show_prompt,
    record_show_message,
    record_session_started,
};

/** Sets up a login with a timeout of prompt_timeout_seconds over a fake-clock backend. */
static void
fixture_set_up(Fixture *fixture, guint prompt_timeout_seconds)
{
    fixture->backend = g_object_new(TEST_TYPE_FAKE_CLOCK_BACKEND, NULL);
    tg_demo_backend_set_world(TG_DEMO_BACKEND(fixture->backend), DEMO_USERS, DEMO_SESSIONS,
                              NO_PASSWORD_USERS);
    fixture->events = g_ptr_array_new_with_free_func(g_free);
    fixture->login =
        login_new(TG_BACKEND(fixture->backend), prompt_timeout_seconds, &RECORDING_EVENTS, fixture);
}

/** Sets up with the default 60-second prompt timeout. */
static void
fixture_set_up_default(Fixture *fixture, G_GNUC_UNUSED gconstpointer test_data)
{
    fixture_set_up(fixture, 60);
}

/** Sets up with no prompt timeout. */
static void
fixture_set_up_no_timeout(Fixture *fixture, G_GNUC_UNUSED gconstpointer test_data)
{
    fixture_set_up(fixture, 0);
}

/** Frees the fixture. */
static void
fixture_tear_down(Fixture *fixture, G_GNUC_UNUSED gconstpointer test_data)
{
    g_clear_pointer(&fixture->login, login_free);
    g_clear_object(&fixture->backend);
    g_clear_pointer(&fixture->events, g_ptr_array_unref);
}

/** Runs the main loop until nothing is left to do, so the backend's events arrive. */
static void
run_until_quiet(void)
{
    while (g_main_context_iteration(NULL, FALSE)) {
        /* Dispatched one source. */
    }
}

/** Asserts the recorded events, joined by spaces, then forgets them. */
static void
assert_events(Fixture *fixture, const gchar *expected)
{
    g_ptr_array_add(fixture->events, NULL);
    g_autofree gchar *actual = g_strjoinv(" ", (gchar **)fixture->events->pdata);
    g_ptr_array_set_size(fixture->events, 0);
    g_assert_cmpstr(actual, ==, expected);
}

/** Chooses tile, which must succeed. */
static void
choose(Fixture *fixture, const Tile *tile)
{
    g_autoptr(GError) error = NULL;
    g_assert_true(login_choose(fixture->login, tile, &error));
    g_assert_no_error(error);
}

/** Answers the prompt, which must be accepted. */
static void
respond(Fixture *fixture, const gchar *response)
{
    g_autoptr(GError) error = NULL;
    g_assert_true(login_respond(fixture->login, response, &error));
    g_assert_no_error(error);
}

/** With no prompt from PAM, the session starts straight away. */
static void
test_no_prompt_goes_straight_to_the_session(Fixture *fixture, G_GNUC_UNUSED gconstpointer data)
{
    choose(fixture, &BOB_TILE);
    g_assert_cmpstr(login_get_tile_id(fixture->login), ==, "remote");
    run_until_quiet();
    assert_events(fixture, "state:authenticating state:starting state:idle started:bob:xfce");
    g_assert_null(login_get_tile_id(fixture->login));
    g_assert_cmpuint(fixture->backend->added_count, ==, 0);
}

/** A secret prompt, then the right password, starts the session. */
static void
test_right_password_starts_the_session(Fixture *fixture, G_GNUC_UNUSED gconstpointer data)
{
    choose(fixture, &ALICE_TILE);
    run_until_quiet();
    assert_events(fixture, "state:authenticating state:prompting prompt:secret:Password:");
    g_assert_cmpint(login_get_state(fixture->login), ==, LOGIN_STATE_PROMPTING);
    g_assert_cmpuint(fixture->backend->timeout_id, !=, 0);

    respond(fixture, TG_DEMO_BACKEND_PASSWORD);
    g_assert_cmpuint(fixture->backend->timeout_id, ==, 0);
    run_until_quiet();
    assert_events(fixture, "state:authenticating state:starting state:idle started:alice:openbox");
}

/** A wrong password says so and asks again, without leaving the tile. */
static void
test_wrong_password_asks_again(Fixture *fixture, G_GNUC_UNUSED gconstpointer data)
{
    choose(fixture, &ALICE_TILE);
    run_until_quiet();
    assert_events(fixture, "state:authenticating state:prompting prompt:secret:Password:");

    respond(fixture, "wrong");
    run_until_quiet();
    assert_events(fixture, "state:authenticating message:error:Wrong password. Try again. "
                           "state:prompting prompt:secret:Password:");
    g_assert_cmpstr(login_get_tile_id(fixture->login), ==, "desktop");
}

/** Cancelling returns to IDLE and nothing more arrives. */
static void
test_cancel_returns_to_idle(Fixture *fixture, G_GNUC_UNUSED gconstpointer data)
{
    choose(fixture, &ALICE_TILE);
    run_until_quiet();
    assert_events(fixture, "state:authenticating state:prompting prompt:secret:Password:");

    login_cancel(fixture->login);
    run_until_quiet();
    assert_events(fixture, "state:idle");
    g_assert_cmpuint(fixture->backend->timeout_id, ==, 0);
    g_assert_null(login_get_tile_id(fixture->login));
}

/** An unanswered prompt times out to IDLE; typing restarts the timer. */
static void
test_unanswered_prompt_times_out(Fixture *fixture, G_GNUC_UNUSED gconstpointer data)
{
    choose(fixture, &ALICE_TILE);
    run_until_quiet();
    assert_events(fixture, "state:authenticating state:prompting prompt:secret:Password:");
    g_assert_cmpuint(fixture->backend->added_count, ==, 1);

    login_note_activity(fixture->login);
    g_assert_cmpuint(fixture->backend->added_count, ==, 2);

    fire_timeout(fixture->backend);
    run_until_quiet();
    assert_events(fixture, "state:idle");
}

/** A timeout of 0 never starts a timer. */
static void
test_zero_timeout_never_times_out(Fixture *fixture, G_GNUC_UNUSED gconstpointer data)
{
    choose(fixture, &ALICE_TILE);
    run_until_quiet();
    login_note_activity(fixture->login);
    g_assert_cmpint(login_get_state(fixture->login), ==, LOGIN_STATE_PROMPTING);
    g_assert_cmpuint(fixture->backend->added_count, ==, 0);
}

/** Choosing a second tile cancels the first, and the second goes ahead. */
static void
test_second_tile_cancels_the_first(Fixture *fixture, G_GNUC_UNUSED gconstpointer data)
{
    choose(fixture, &ALICE_TILE);
    run_until_quiet();
    assert_events(fixture, "state:authenticating state:prompting prompt:secret:Password:");

    choose(fixture, &BOB_TILE);
    run_until_quiet();
    assert_events(fixture, "state:idle state:authenticating state:starting state:idle "
                           "started:bob:xfce");
}

/** LightDM's reset returns to IDLE. */
static void
test_reset_returns_to_idle(Fixture *fixture, G_GNUC_UNUSED gconstpointer data)
{
    choose(fixture, &ALICE_TILE);
    run_until_quiet();
    assert_events(fixture, "state:authenticating state:prompting prompt:secret:Password:");

    tg_backend_emit_reset(TG_BACKEND(fixture->backend));
    assert_events(fixture, "state:idle");
    g_assert_cmpuint(fixture->backend->timeout_id, ==, 0);
}

/** A failure before any prompt ends the attempt rather than retrying forever. */
static void
test_failure_without_a_prompt_ends_the_attempt(Fixture *fixture, G_GNUC_UNUSED gconstpointer data)
{
    choose(fixture, &ALICE_TILE);
    tg_backend_emit_authentication_complete(TG_BACKEND(fixture->backend), FALSE);
    run_until_quiet();
    assert_events(fixture,
                  "state:authenticating state:idle message:error:Couldn't log in as alice.");
}

/** Answering with no prompt waiting is refused. */
static void
test_respond_without_a_prompt_is_refused(Fixture *fixture, G_GNUC_UNUSED gconstpointer data)
{
    g_autoptr(GError) error = NULL;
    g_assert_false(login_respond(fixture->login, "anything", &error));
    g_assert_error(error, LOGIN_ERROR, LOGIN_ERROR_WRONG_STATE);
    assert_events(fixture, "");
}

/** Freeing a login mid-attempt leaves nothing behind to fire. */
static void
test_free_mid_attempt_is_safe(Fixture *fixture, G_GNUC_UNUSED gconstpointer data)
{
    choose(fixture, &BOB_TILE);
    g_clear_pointer(&fixture->login, login_free);
    run_until_quiet();
    assert_events(fixture, "state:authenticating");
}

/** Adds one test with the default fixture. */
static void
add_test(const gchar *path, void (*test_function)(Fixture *, gconstpointer))
{
    g_test_add(path, Fixture, NULL, fixture_set_up_default, test_function, fixture_tear_down);
}

int
main(int argument_count, char *argument_values[])
{
    g_test_init(&argument_count, &argument_values, NULL);
    add_test("/login/no-prompt-goes-straight-to-the-session",
             test_no_prompt_goes_straight_to_the_session);
    add_test("/login/right-password-starts-the-session", test_right_password_starts_the_session);
    add_test("/login/wrong-password-asks-again", test_wrong_password_asks_again);
    add_test("/login/cancel-returns-to-idle", test_cancel_returns_to_idle);
    add_test("/login/unanswered-prompt-times-out", test_unanswered_prompt_times_out);
    g_test_add("/login/zero-timeout-never-times-out", Fixture, NULL, fixture_set_up_no_timeout,
               test_zero_timeout_never_times_out, fixture_tear_down);
    add_test("/login/second-tile-cancels-the-first", test_second_tile_cancels_the_first);
    add_test("/login/reset-returns-to-idle", test_reset_returns_to_idle);
    add_test("/login/failure-without-a-prompt-ends-the-attempt",
             test_failure_without_a_prompt_ends_the_attempt);
    add_test("/login/respond-without-a-prompt-is-refused",
             test_respond_without_a_prompt_is_refused);
    add_test("/login/free-mid-attempt-is-safe", test_free_mid_attempt_is_safe);
    return g_test_run();
}
