/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#include <glib/gi18n.h>
#include <gtk/gtk.h>
#include <locale.h>
#include <stdlib.h>

#include "backend-demo.h"
#include "backend-lightdm.h"
#include "build-config.h"
#include "config.h"
#include "tiles.h"
#include "ui-style.h"
#include "ui-window.h"

/* Listed in docs/usage.md. */
typedef enum {
    EXIT_CODE_OK = EXIT_SUCCESS,
    EXIT_CODE_USAGE = 1,
    EXIT_CODE_CONFIG = 2,
    EXIT_CODE_DISPLAY = 3,
    EXIT_CODE_BACKEND = 4,
} ExitCode;

#define DEFAULT_CONFIG_FILE_NAME PROJECT_NAME ".conf"

/* What the main loop leaves behind for main() to turn into an exit code. */
typedef struct {
    ExitCode exit_code;
    GtkWidget *window;
} RunOutcome;

/* The command line, as GOptionContext fills it. */
typedef struct {
    gchar *config_path;
    gboolean is_check_config;
    gboolean is_demo;
    gchar *demo_no_password;
    gboolean is_version;
} Options;

/** Frees the strings GOptionContext allocated into options. */
static void
options_clear(Options *options)
{
    g_clear_pointer(&options->config_path, g_free);
    g_clear_pointer(&options->demo_no_password, g_free);
}

G_DEFINE_AUTO_CLEANUP_CLEAR_FUNC(Options, options_clear)

/** Parses the command line into options; on failure error says why. */
static gboolean
parse_options(Options *options, int *argument_count, char ***argument_values, GError **error)
{
    const GOptionEntry OPTION_ENTRIES[] = {
        {"config", 'c', G_OPTION_FLAG_NONE, G_OPTION_ARG_FILENAME, &options->config_path,
         N_("Config file (default: " CONFIG_DIRECTORY "/" DEFAULT_CONFIG_FILE_NAME ")"),
         N_("FILE")},
        {"check-config", 0, G_OPTION_FLAG_NONE, G_OPTION_ARG_NONE, &options->is_check_config,
         N_("Check the config file, list every problem, and exit"), NULL},
        {"demo", 0, G_OPTION_FLAG_NONE, G_OPTION_ARG_NONE, &options->is_demo,
         N_("Run without LightDM, with every configured user and session present"), NULL},
        {"demo-no-password", 0, G_OPTION_FLAG_NONE, G_OPTION_ARG_STRING, &options->demo_no_password,
         N_("Users the demo logs in without a password"), N_("USER,USER")},
        {"version", 0, G_OPTION_FLAG_NONE, G_OPTION_ARG_NONE, &options->is_version,
         N_("Print the version and exit"), NULL},
        G_OPTION_ENTRY_NULL,
    };
    g_autoptr(GOptionContext) option_context = g_option_context_new(NULL);
    g_option_context_add_main_entries(option_context, OPTION_ENTRIES, GETTEXT_PACKAGE);
    g_option_context_add_group(option_context, gtk_get_option_group(FALSE));
    return g_option_context_parse(option_context, argument_count, argument_values, error);
}

/** Logs every problem in source as a warning and copies it into problems. */
static void
collect_problems(GPtrArray *problems, GPtrArray *source)
{
    for (guint problem_index = 0; problem_index < source->len; problem_index++) {
        const gchar *problem = g_ptr_array_index(source, problem_index);
        g_warning("%s", problem);
        g_ptr_array_add(problems, g_strdup(problem));
    }
}

/** Returns a demo backend with every configured user and session, and the current user. */
static TgBackend *
create_demo_backend(const Config *config)
{
    g_autoptr(GStrvBuilder) user_names = g_strv_builder_new();
    g_autoptr(GStrvBuilder) session_keys = g_strv_builder_new();
    /* The current user gives the fallback tiles someone to show when no tile is configured. */
    g_strv_builder_add(user_names, g_get_user_name());
    for (guint tile_index = 0; tile_index < config->tiles->len; tile_index++) {
        const ConfigTile *tile = g_ptr_array_index(config->tiles, tile_index);
        g_strv_builder_add(user_names, tile->user_name);
        g_strv_builder_add(session_keys, tile->session_key);
    }
    g_auto(GStrv) user_name_list = g_strv_builder_end(user_names);
    g_auto(GStrv) session_key_list = g_strv_builder_end(session_keys);
    return tg_demo_backend_new((const gchar *const *)user_name_list,
                               (const gchar *const *)session_key_list,
                               (const gchar *const *)config->demo_no_password_user_names);
}

/** Returns the demo backend for --demo, else LightDM's, not yet connected. Caller owns it. */
static TgBackend *
create_backend(const Config *config)
{
    return config->is_demo ? create_demo_backend(config) : tg_lightdm_backend_new();
}

/** Prints each problem in problems to stderr; returns how many there were. */
static guint
print_problems(GPtrArray *problems)
{
    for (guint problem_index = 0; problem_index < problems->len; problem_index++) {
        g_printerr("%s\n", (const gchar *)g_ptr_array_index(problems, problem_index));
    }
    return problems->len;
}

/** Checks the config and, unless --demo, its users and sessions on this system. */
static ExitCode
check_config(const Config *config)
{
    g_autoptr(TgBackend) backend = create_backend(config);
    g_autoptr(Tiles) tiles = tiles_resolve(config->tiles, backend);
    guint problem_count = print_problems(config->problems) + print_problems(tiles->problems);
    return problem_count == 0 ? EXIT_CODE_OK : EXIT_CODE_CONFIG;
}

/** Makes the grid usable once LightDM answers; without it the greeter can do nothing. */
static void
on_backend_connected(GObject *source, GAsyncResult *result, gpointer user_data)
{
    RunOutcome *outcome = user_data;
    g_autoptr(GError) error = NULL;
    if (tg_lightdm_backend_connect_finish(TG_LIGHTDM_BACKEND(source), result, &error)) {
        g_message("Connected to the LightDM daemon");
        ui_window_set_ready(outcome->window, TRUE);
    } else {
        g_warning("Can't connect to the LightDM daemon: %s", error->message);
        outcome->exit_code = EXIT_CODE_BACKEND;
        gtk_widget_destroy(outcome->window);
    }
}

/** Opens the window and runs the main loop until it closes. Takes ownership of tiles. */
static ExitCode
run_window(const Config *config, TgBackend *backend, Tiles *tiles, GPtrArray *problems)
{
    RunOutcome outcome = {EXIT_CODE_OK, NULL};
    ui_style_apply(config, problems);
    outcome.window = ui_window_new(config, backend, tiles, problems);
    g_signal_connect(outcome.window, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    if (TG_IS_LIGHTDM_BACKEND(backend)) {
        ui_window_set_ready(outcome.window, FALSE);
        tg_lightdm_backend_connect(TG_LIGHTDM_BACKEND(backend), NULL, on_backend_connected,
                                   &outcome);
    }
    gtk_main();
    return outcome.exit_code;
}

/** Runs the greeter with the loaded config; returns the exit code. */
static ExitCode
run_greeter(const Config *config, int *argument_count, char ***argument_values)
{
    ExitCode exit_code = EXIT_CODE_OK;
    g_autoptr(GPtrArray) problems = g_ptr_array_new_with_free_func(g_free);
    g_message("%s %s starting%s", PROJECT_NAME, PROJECT_VERSION,
              config->is_demo ? " in demo mode" : "");
    collect_problems(problems, config->problems);
    if (!gtk_init_check(argument_count, argument_values)) {
        g_printerr(_("Can't open the display.\n"));
        exit_code = EXIT_CODE_DISPLAY;
    } else {
        g_autoptr(TgBackend) backend = create_backend(config);
        g_autoptr(Tiles) tiles = tiles_resolve(config->tiles, backend);
        collect_problems(problems, tiles->problems);
        exit_code = run_window(config, backend, g_steal_pointer(&tiles), problems);
    }
    return exit_code;
}

/** Parses options, loads config, runs the greeter, and maps the outcome to an exit code. */
int
main(int argument_count, char *argument_values[])
{
    ExitCode exit_code = EXIT_CODE_OK;
    g_auto(Options) options = {0};
    g_autoptr(GError) error = NULL;

    /* GLib sends info and debug to stdout by default; LightDM's greeter log is stderr only. */
    g_log_writer_default_set_use_stderr(TRUE);
    if (setlocale(LC_ALL, "") == NULL) {
        g_warning("Can't set the locale from the environment; using the C locale");
    }
    if (!parse_options(&options, &argument_count, &argument_values, &error)) {
        g_printerr("%s\n", error->message);
        exit_code = EXIT_CODE_USAGE;
    } else if (options.is_version) {
        g_print("%s %s\n", PROJECT_NAME, PROJECT_VERSION);
    } else {
        g_autofree gchar *config_path =
            options.config_path != NULL
                ? g_strdup(options.config_path)
                : g_build_filename(CONFIG_DIRECTORY, DEFAULT_CONFIG_FILE_NAME, NULL);
        ConfigCommandLine command_line = {options.is_demo, options.demo_no_password};
        g_autoptr(Config) config = config_load(config_path, &command_line);
        g_info("Config loaded from %s", config_path);
        if (options.is_check_config) {
            exit_code = check_config(config);
        } else {
            exit_code = run_greeter(config, &argument_count, &argument_values);
        }
    }
    return exit_code;
}
