/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#include "tiles.h"

#include "backend-demo.h"
#include "config.h"

#include <string.h>

static const gchar *const DEMO_USERS[] = {"alice", "bob", NULL};
static const gchar *const DEMO_SESSIONS[] = {"openbox", "xfce", NULL};
static const gchar *const NO_USERS[] = {NULL};

/** Returns a demo backend with alice and bob, and the openbox and xfce sessions. */
static TgBackend *
new_demo_backend(void)
{
    return tg_demo_backend_new(DEMO_USERS, DEMO_SESSIONS, NO_USERS);
}

/** Says whether any problem in tiles contains fragment. */
static gboolean
has_problem(const Tiles *tiles, const gchar *fragment)
{
    gboolean is_found = FALSE;
    for (guint problem_index = 0; problem_index < tiles->problems->len && !is_found;
         problem_index++) {
        is_found = strstr(g_ptr_array_index(tiles->problems, problem_index), fragment) != NULL;
    }
    return is_found;
}

/** Returns the tile at tile_index. The tile is owned by tiles. */
static const Tile *
shown_tile(const Tiles *tiles, guint tile_index)
{
    return g_ptr_array_index(tiles->shown, tile_index);
}

/** Tiles whose user and session exist are shown, in config order, with their details. */
static void
test_present_tiles_are_shown_in_order(void)
{
    g_autoptr(Config) config = config_load_from_data(
        "[tile:second]\nlabel=Second\nuser=bob\nsession=xfce\nicon=xfce-icon\ndescription=Desc\n"
        "[tile:first]\nlabel=First\nuser=alice\nsession=openbox\n",
        "test", NULL);
    g_assert_cmpuint(config->problems->len, ==, 0);
    g_autoptr(TgBackend) backend = new_demo_backend();

    g_autoptr(Tiles) tiles = tiles_resolve(config->tiles, backend);
    g_assert_false(tiles->is_fallback);
    g_assert_cmpuint(tiles->problems->len, ==, 0);
    g_assert_cmpuint(tiles->shown->len, ==, 2);
    g_assert_cmpstr(shown_tile(tiles, 0)->id, ==, "second");
    g_assert_cmpstr(shown_tile(tiles, 0)->label, ==, "Second");
    g_assert_cmpstr(shown_tile(tiles, 0)->user_name, ==, "bob");
    g_assert_cmpstr(shown_tile(tiles, 0)->session_key, ==, "xfce");
    g_assert_cmpstr(shown_tile(tiles, 0)->icon, ==, "xfce-icon");
    g_assert_cmpstr(shown_tile(tiles, 0)->description, ==, "Desc");
    g_assert_cmpstr(shown_tile(tiles, 1)->id, ==, "first");
}

/** A tile whose user or session is missing is skipped with the reason; the others stay. */
static void
test_missing_user_or_session_skips_the_tile(void)
{
    g_autoptr(Config) config =
        config_load_from_data("[tile:good]\nlabel=Good\nuser=alice\nsession=openbox\n"
                              "[tile:no-user]\nlabel=No user\nuser=carol\nsession=openbox\n"
                              "[tile:no-session]\nlabel=No session\nuser=bob\nsession=gnome\n",
                              "test", NULL);
    g_autoptr(TgBackend) backend = new_demo_backend();

    g_autoptr(Tiles) tiles = tiles_resolve(config->tiles, backend);
    g_assert_false(tiles->is_fallback);
    g_assert_cmpuint(tiles->shown->len, ==, 1);
    g_assert_cmpstr(shown_tile(tiles, 0)->id, ==, "good");
    g_assert_true(has_problem(tiles, "[tile:no-user] user carol doesn't exist; tile not shown."));
    g_assert_true(
        has_problem(tiles, "[tile:no-session] session gnome isn't installed; tile not shown."));
    g_assert_cmpuint(tiles->problems->len, ==, 2);
}

/** When no configured tile can be shown, there is one fallback tile per user. */
static void
test_fallback_tiles_when_none_resolve(void)
{
    g_autoptr(Config) config = config_load_from_data(
        "[tile:gone]\nlabel=Gone\nuser=carol\nsession=openbox\n", "test", NULL);
    g_autoptr(TgBackend) backend = new_demo_backend();

    g_autoptr(Tiles) tiles = tiles_resolve(config->tiles, backend);
    g_assert_true(tiles->is_fallback);
    g_assert_true(has_problem(tiles, "user carol doesn't exist"));
    g_assert_true(has_problem(tiles, "None of the configured tiles can be shown"));
    g_assert_cmpuint(tiles->shown->len, ==, 2);
    g_assert_cmpstr(shown_tile(tiles, 0)->id, ==, "user:alice");
    g_assert_cmpstr(shown_tile(tiles, 0)->label, ==, "alice");
    g_assert_cmpstr(shown_tile(tiles, 0)->user_name, ==, "alice");
    g_assert_cmpstr(shown_tile(tiles, 1)->id, ==, "user:bob");
}

/** A fallback tile uses the default session when the user has none of their own. */
static void
test_fallback_tiles_use_the_default_session(void)
{
    g_autoptr(GPtrArray) no_config_tiles = g_ptr_array_new();
    g_autoptr(TgBackend) backend = new_demo_backend();

    g_autoptr(Tiles) tiles = tiles_resolve(no_config_tiles, backend);
    g_assert_true(tiles->is_fallback);
    g_assert_true(has_problem(tiles, "Showing a tile for each user instead."));
    g_assert_cmpuint(tiles->problems->len, ==, 1);
    g_assert_cmpuint(tiles->shown->len, ==, 2);
    g_assert_cmpstr(shown_tile(tiles, 0)->session_key, ==, "openbox");
    g_assert_null(shown_tile(tiles, 0)->icon);
}

/** With no users and no tiles, the set is empty but still says why. */
static void
test_no_users_gives_no_tiles(void)
{
    g_autoptr(GPtrArray) no_config_tiles = g_ptr_array_new();
    g_autoptr(TgBackend) backend = tg_demo_backend_new(NO_USERS, NO_USERS, NO_USERS);

    g_autoptr(Tiles) tiles = tiles_resolve(no_config_tiles, backend);
    g_assert_true(tiles->is_fallback);
    g_assert_cmpuint(tiles->shown->len, ==, 0);
    g_assert_null(tg_backend_dup_default_session(backend));
    g_assert_cmpuint(tiles->problems->len, ==, 1);
}

/** Automatic columns keep rows even and at most five wide; a configured count wins. */
static void
test_columns_are_chosen_evenly(void)
{
    g_assert_cmpuint(tiles_choose_columns(0, 0), ==, 1);
    g_assert_cmpuint(tiles_choose_columns(0, 1), ==, 1);
    g_assert_cmpuint(tiles_choose_columns(0, 5), ==, 5);
    g_assert_cmpuint(tiles_choose_columns(0, 6), ==, 3);
    g_assert_cmpuint(tiles_choose_columns(0, 7), ==, 4);
    g_assert_cmpuint(tiles_choose_columns(0, 10), ==, 5);
    g_assert_cmpuint(tiles_choose_columns(0, 12), ==, 4);
    g_assert_cmpuint(tiles_choose_columns(3, 7), ==, 3);
}

int
main(int argument_count, char *argument_values[])
{
    g_test_init(&argument_count, &argument_values, NULL);
    g_test_add_func("/tiles/present-tiles-are-shown-in-order",
                    test_present_tiles_are_shown_in_order);
    g_test_add_func("/tiles/missing-user-or-session-skips-the-tile",
                    test_missing_user_or_session_skips_the_tile);
    g_test_add_func("/tiles/fallback-tiles-when-none-resolve",
                    test_fallback_tiles_when_none_resolve);
    g_test_add_func("/tiles/fallback-tiles-use-the-default-session",
                    test_fallback_tiles_use_the_default_session);
    g_test_add_func("/tiles/no-users-gives-no-tiles", test_no_users_gives_no_tiles);
    g_test_add_func("/tiles/columns-are-chosen-evenly", test_columns_are_chosen_evenly);
    return g_test_run();
}
