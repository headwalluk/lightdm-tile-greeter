/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#include "config.h"

#include <glib/gstdio.h>
#include <string.h>

#define MINIMAL_TILE "[tile:desktop]\nlabel=Desktop\nuser=alice\nsession=openbox\n"

/** Says whether any problem in config contains fragment. */
static gboolean
has_problem(const Config *config, const gchar *fragment)
{
    gboolean is_found = FALSE;
    for (guint problem_index = 0; problem_index < config->problems->len && !is_found;
         problem_index++) {
        is_found = strstr(g_ptr_array_index(config->problems, problem_index), fragment) != NULL;
    }
    return is_found;
}

/** Prints every problem, so a failing test shows what was reported. */
static void
dump_problems(const Config *config)
{
    for (guint problem_index = 0; problem_index < config->problems->len; problem_index++) {
        g_test_message("problem: %s",
                       (const gchar *)g_ptr_array_index(config->problems, problem_index));
    }
}

/** A single tile and no [greeter] group loads with every default. */
static void
test_minimal_config_loads_with_defaults(void)
{
    g_autoptr(Config) config = config_load_from_data(MINIMAL_TILE, "test", NULL);
    dump_problems(config);
    g_assert_cmpuint(config->problems->len, ==, 0);
    g_assert_null(config->theme_name);
    g_assert_null(config->icon_theme_name);
    g_assert_null(config->cursor_theme_name);
    g_assert_null(config->font_name);
    g_assert_cmpstr(config->background, ==, "#1c1c1c");
    g_assert_null(config->css_file);
    g_assert_cmpuint(config->columns, ==, 0);
    g_assert_cmpuint(config->tile_size_pixels, ==, 200);
    g_assert_true(config->is_hostname_shown);
    g_assert_cmpstr(config->clock_format, ==, "%a %d %b  %H:%M");
    g_assert_cmpuint(config->power_actions->len, ==, 2);
    g_assert_cmpint(g_array_index(config->power_actions, PowerAction, 0), ==,
                    POWER_ACTION_SHUTDOWN);
    g_assert_cmpint(g_array_index(config->power_actions, PowerAction, 1), ==, POWER_ACTION_RESTART);
    g_assert_cmpuint(config->prompt_timeout_seconds, ==, 60);
    g_assert_false(config->is_demo);
    g_assert_cmpuint(g_strv_length(config->demo_no_password_user_names), ==, 0);

    g_assert_cmpuint(config->tiles->len, ==, 1);
    const ConfigTile *tile = g_ptr_array_index(config->tiles, 0);
    g_assert_cmpstr(tile->id, ==, "desktop");
    g_assert_cmpstr(tile->label, ==, "Desktop");
    g_assert_cmpstr(tile->user_name, ==, "alice");
    g_assert_cmpstr(tile->session_key, ==, "openbox");
    g_assert_null(tile->icon);
    g_assert_null(tile->description);
}

/** Every [greeter] key is read when set. */
static void
test_greeter_keys_are_read(void)
{
    g_autoptr(Config) config = config_load_from_data(
        "[greeter]\ntheme-name=Adwaita-dark\nicon-theme-name=Papirus\ncursor-theme-name=DMZ\n"
        "font-name=Sans 14\nbackground=#AbCdEf\ncss-file=/etc/example.css\ncolumns=4\n"
        "tile-size=256\nshow-hostname=false\nclock-format=\nprompt-timeout=0\n"
        "power-actions=suspend;shutdown\n" MINIMAL_TILE,
        "test", NULL);
    dump_problems(config);
    g_assert_cmpuint(config->problems->len, ==, 0);
    g_assert_cmpstr(config->theme_name, ==, "Adwaita-dark");
    g_assert_cmpstr(config->icon_theme_name, ==, "Papirus");
    g_assert_cmpstr(config->cursor_theme_name, ==, "DMZ");
    g_assert_cmpstr(config->font_name, ==, "Sans 14");
    g_assert_cmpstr(config->background, ==, "#AbCdEf");
    g_assert_cmpstr(config->css_file, ==, "/etc/example.css");
    g_assert_cmpuint(config->columns, ==, 4);
    g_assert_cmpuint(config->tile_size_pixels, ==, 256);
    g_assert_false(config->is_hostname_shown);
    g_assert_cmpstr(config->clock_format, ==, "");
    g_assert_cmpuint(config->prompt_timeout_seconds, ==, 0);
    g_assert_cmpuint(config->power_actions->len, ==, 2);
    g_assert_cmpint(g_array_index(config->power_actions, PowerAction, 0), ==, POWER_ACTION_SUSPEND);
    g_assert_cmpint(g_array_index(config->power_actions, PowerAction, 1), ==,
                    POWER_ACTION_SHUTDOWN);
}

/** An empty power-actions hides the menu. */
static void
test_empty_power_actions_hides_the_menu(void)
{
    g_autoptr(Config) config =
        config_load_from_data("[greeter]\npower-actions=\n" MINIMAL_TILE, "test", NULL);
    dump_problems(config);
    g_assert_cmpuint(config->problems->len, ==, 0);
    g_assert_cmpuint(config->power_actions->len, ==, 0);
}

/** Bad values in several keys are all reported, each with its source, and defaults kept. */
static void
test_every_problem_is_reported_at_once(void)
{
    g_autoptr(Config) config = config_load_from_data(
        "[greeter]\ncolumns=13\ntile-size=50\nprompt-timeout=-1\nshow-hostname=maybe\n"
        "background=blue\ncss-file=extra.css\nclock-format=%Q\n"
        "power-actions=shutdown;reboot;shutdown\ncolums=3\n"
        "[tile:desktop]\nlabel=\nuser=alice\nsession=open/box\nicon=desktop.svg\n"
        "[tile:Games]\nlabel=Games\nuser=games\nsession=games\n"
        "[tile:remote]\nuser=rdp\nsession=rdp\ncolour=red\n"
        "[tiles:typo]\n",
        "example.conf", NULL);
    dump_problems(config);
    g_assert_true(has_problem(config, "example.conf: [greeter] columns must be a whole number "
                                      "from 0 to 12; got \"13\""));
    g_assert_true(has_problem(config, "tile-size must be a whole number from 96 to 512"));
    g_assert_true(has_problem(config, "prompt-timeout must be a whole number from 0 to 3600"));
    g_assert_true(has_problem(config, "show-hostname must be true or false"));
    g_assert_true(has_problem(config, "background must be an absolute image path or a #rrggbb"));
    g_assert_true(has_problem(config, "css-file must be an absolute path"));
    g_assert_true(has_problem(config, "clock-format \"%Q\" isn't a valid"));
    g_assert_true(has_problem(config, "unknown action \"reboot\""));
    g_assert_true(has_problem(config, "power-actions lists \"shutdown\" more than once"));
    g_assert_true(has_problem(config, "Unknown key [greeter] colums"));
    g_assert_true(has_problem(config, "[tile:desktop] label must not be empty"));
    g_assert_true(has_problem(config, "[tile:desktop] session must be a session name"));
    g_assert_true(has_problem(config, "[tile:desktop] icon must be an absolute path or an icon"));
    g_assert_true(has_problem(config, "[tile:Games] a tile id must be lower-case"));
    g_assert_true(has_problem(config, "[tile:remote] label is required"));
    g_assert_true(has_problem(config, "Unknown key [tile:remote] colour"));
    g_assert_true(has_problem(config, "Unknown group [tiles:typo]"));
    g_assert_cmpuint(config->problems->len, ==, 17);

    g_assert_cmpuint(config->columns, ==, 0);
    g_assert_cmpuint(config->tile_size_pixels, ==, 200);
    g_assert_cmpuint(config->prompt_timeout_seconds, ==, 60);
    g_assert_true(config->is_hostname_shown);
    g_assert_cmpstr(config->background, ==, "#1c1c1c");
    g_assert_null(config->css_file);
    g_assert_cmpstr(config->clock_format, ==, "%a %d %b  %H:%M");
    g_assert_cmpuint(config->power_actions->len, ==, 1);
    g_assert_cmpuint(config->tiles->len, ==, 0);
}

/** Each required tile key is required. */
static void
test_each_required_tile_key_is_required(void)
{
    g_autoptr(Config) config = config_load_from_data("[tile:empty]\n", "test", NULL);
    dump_problems(config);
    g_assert_true(has_problem(config, "[tile:empty] label is required"));
    g_assert_true(has_problem(config, "[tile:empty] user is required"));
    g_assert_true(has_problem(config, "[tile:empty] session is required"));
    g_assert_cmpuint(config->problems->len, ==, 3);
    g_assert_cmpuint(config->tiles->len, ==, 0);
}

/** Tiles keep their file order, with their optional keys. */
static void
test_tiles_keep_file_order(void)
{
    g_autoptr(Config) config = config_load_from_data(
        "[tile:zebra]\nlabel=Zebra\nuser=zed\nsession=xfce\nicon=/usr/share/zebra.svg\n"
        "description=Stripes\n"
        "[tile:apple]\nlabel=Apple\nuser=ann\nsession=openbox\nicon=apple-icon\n",
        "test", NULL);
    dump_problems(config);
    g_assert_cmpuint(config->problems->len, ==, 0);
    g_assert_cmpuint(config->tiles->len, ==, 2);
    const ConfigTile *first = g_ptr_array_index(config->tiles, 0);
    const ConfigTile *second = g_ptr_array_index(config->tiles, 1);
    g_assert_cmpstr(first->id, ==, "zebra");
    g_assert_cmpstr(first->icon, ==, "/usr/share/zebra.svg");
    g_assert_cmpstr(first->description, ==, "Stripes");
    g_assert_cmpstr(second->id, ==, "apple");
    g_assert_cmpstr(second->icon, ==, "apple-icon");
}

/** Two tiles with the same user and session are reported; both are kept. */
static void
test_same_user_and_session_is_reported(void)
{
    g_autoptr(Config) config = config_load_from_data(
        MINIMAL_TILE "[tile:copy]\nlabel=Copy\nuser=alice\nsession=openbox\n", "test", NULL);
    dump_problems(config);
    g_assert_true(
        has_problem(config, "[tile:copy] has the same user and session as [tile:desktop]"));
    g_assert_cmpuint(config->problems->len, ==, 1);
    g_assert_cmpuint(config->tiles->len, ==, 2);
}

/** A config with no tile groups says so. */
static void
test_no_tiles_is_a_problem(void)
{
    g_autoptr(Config) config = config_load_from_data("[greeter]\ncolumns=3\n", "test", NULL);
    g_assert_true(has_problem(config, "test: No tiles are configured."));
    g_assert_cmpuint(config->problems->len, ==, 1);
    g_assert_cmpuint(config->columns, ==, 3);
}

/** A file that doesn't parse is one problem, and every default stands. */
static void
test_syntax_error_is_one_problem(void)
{
    g_autoptr(Config) config =
        config_load_from_data("[greeter]\nthis is not a key file line\n", "test", NULL);
    dump_problems(config);
    g_assert_cmpuint(config->problems->len, ==, 1);
    g_assert_true(has_problem(config, "no tiles are configured"));
    g_assert_cmpuint(config->tile_size_pixels, ==, 200);
    g_assert_cmpuint(config->tiles->len, ==, 0);
}

/** --demo-no-password is split into user names, and needs --demo. */
static void
test_demo_no_password_is_validated(void)
{
    ConfigCommandLine demo_command_line = {TRUE, " alice, bob "};
    g_autoptr(Config) demo_config = config_load_from_data(MINIMAL_TILE, "test", &demo_command_line);
    dump_problems(demo_config);
    g_assert_cmpuint(demo_config->problems->len, ==, 0);
    g_assert_true(demo_config->is_demo);
    g_assert_cmpuint(g_strv_length(demo_config->demo_no_password_user_names), ==, 2);
    g_assert_cmpstr(demo_config->demo_no_password_user_names[0], ==, "alice");
    g_assert_cmpstr(demo_config->demo_no_password_user_names[1], ==, "bob");

    ConfigCommandLine no_demo_command_line = {FALSE, "alice"};
    g_autoptr(Config) no_demo_config =
        config_load_from_data(MINIMAL_TILE, "test", &no_demo_command_line);
    g_assert_true(has_problem(no_demo_config, "command line: --demo-no-password needs --demo"));

    ConfigCommandLine empty_name_command_line = {TRUE, "alice,,bob"};
    g_autoptr(Config) empty_name_config =
        config_load_from_data(MINIMAL_TILE, "test", &empty_name_command_line);
    g_assert_true(has_problem(empty_name_config, "--demo-no-password has an empty user name"));
    g_assert_cmpuint(g_strv_length(empty_name_config->demo_no_password_user_names), ==, 2);
}

/** A missing config file is one problem; the command line still applies. */
static void
test_missing_file_is_one_problem(void)
{
    g_autoptr(GError) directory_error = NULL;
    g_autofree gchar *directory_path = g_dir_make_tmp("test-config-XXXXXX", &directory_error);
    g_assert_no_error(directory_error);
    g_autofree gchar *config_path = g_build_filename(directory_path, "absent.conf", NULL);
    ConfigCommandLine command_line = {TRUE, NULL};

    g_autoptr(Config) config = config_load(config_path, &command_line);
    dump_problems(config);
    g_assert_cmpuint(config->problems->len, ==, 1);
    g_assert_true(has_problem(config, "absent.conf: The file doesn't exist, so no tiles are"));
    g_assert_true(config->is_demo);
    g_assert_cmpint(g_rmdir(directory_path), ==, 0);
}

/** Files the config names are checked when it is loaded from disk. */
static void
test_named_files_must_be_readable(void)
{
    g_autoptr(GError) directory_error = NULL;
    g_autofree gchar *directory_path = g_dir_make_tmp("test-config-XXXXXX", &directory_error);
    g_assert_no_error(directory_error);
    g_autofree gchar *css_path = g_build_filename(directory_path, "extra.css", NULL);
    g_autofree gchar *config_path = g_build_filename(directory_path, "test.conf", NULL);
    g_autofree gchar *config_text =
        g_strdup_printf("[greeter]\ncss-file=%s\nbackground=%s/missing.jpg\n"
                        "[tile:desktop]\nlabel=Desktop\nuser=alice\nsession=openbox\nicon=%s\n",
                        css_path, directory_path, directory_path);
    g_autoptr(GError) error = NULL;
    g_assert_true(g_file_set_contents(css_path, "", -1, &error));
    g_assert_no_error(error);
    g_assert_true(g_file_set_contents(config_path, config_text, -1, &error));
    g_assert_no_error(error);

    g_autoptr(Config) config = config_load(config_path, NULL);
    dump_problems(config);
    g_assert_true(has_problem(config, "[greeter] background: can't read"));
    g_assert_true(has_problem(config, "[tile:desktop] icon: "));
    g_assert_true(has_problem(config, "isn't a file"));
    g_assert_cmpuint(config->problems->len, ==, 2);

    g_assert_cmpint(g_unlink(css_path), ==, 0);
    g_assert_cmpint(g_unlink(config_path), ==, 0);
    g_assert_cmpint(g_rmdir(directory_path), ==, 0);
}

/** The sample config in the source tree loads with no problems. */
static void
test_sample_config_loads(void)
{
    g_autofree gchar *sample_path =
        g_test_build_filename(G_TEST_DIST, "..", "data", "lightdm-tile-greeter.conf.sample", NULL);
    g_autoptr(Config) config = config_load(sample_path, NULL);
    dump_problems(config);
    g_assert_cmpuint(config->problems->len, ==, 0);
    g_assert_cmpuint(config->tiles->len, ==, 3);
}

int
main(int argument_count, char *argument_values[])
{
    g_test_init(&argument_count, &argument_values, NULL);
    g_test_add_func("/config/minimal-config-loads-with-defaults",
                    test_minimal_config_loads_with_defaults);
    g_test_add_func("/config/greeter-keys-are-read", test_greeter_keys_are_read);
    g_test_add_func("/config/empty-power-actions-hides-the-menu",
                    test_empty_power_actions_hides_the_menu);
    g_test_add_func("/config/every-problem-is-reported-at-once",
                    test_every_problem_is_reported_at_once);
    g_test_add_func("/config/each-required-tile-key-is-required",
                    test_each_required_tile_key_is_required);
    g_test_add_func("/config/tiles-keep-file-order", test_tiles_keep_file_order);
    g_test_add_func("/config/same-user-and-session-is-reported",
                    test_same_user_and_session_is_reported);
    g_test_add_func("/config/no-tiles-is-a-problem", test_no_tiles_is_a_problem);
    g_test_add_func("/config/syntax-error-is-one-problem", test_syntax_error_is_one_problem);
    g_test_add_func("/config/demo-no-password-is-validated", test_demo_no_password_is_validated);
    g_test_add_func("/config/missing-file-is-one-problem", test_missing_file_is_one_problem);
    g_test_add_func("/config/named-files-must-be-readable", test_named_files_must_be_readable);
    g_test_add_func("/config/sample-config-loads", test_sample_config_loads);
    return g_test_run();
}
