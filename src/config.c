/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#include "config.h"

#include <errno.h>
#include <glib/gi18n.h>
#include <glib/gstdio.h>
#include <string.h>
#include <unistd.h>

#define GREETER_GROUP "greeter"
#define TILE_GROUP_PREFIX "tile:"
#define DEFAULT_BACKGROUND "#1c1c1c"
#define DEFAULT_COLUMNS 0
#define MAX_COLUMNS 12
#define DEFAULT_TILE_SIZE_PIXELS 200
#define MIN_TILE_SIZE_PIXELS 96
#define MAX_TILE_SIZE_PIXELS 512
#define DEFAULT_CLOCK_FORMAT "%a %d %b  %H:%M"
#define DEFAULT_PROMPT_TIMEOUT_SECONDS 60
#define MAX_PROMPT_TIMEOUT_SECONDS 3600
#define DECIMAL_BASE 10
#define HEX_COLOUR_LENGTH 7
#define DEMO_USER_SEPARATOR ","

static const gchar *const GREETER_KEYS[] = {
    "theme-name",   "icon-theme-name", "cursor-theme-name",
    "font-name",    "background",      "css-file",
    "columns",      "tile-size",       "show-hostname",
    "clock-format", "power-actions",   "prompt-timeout",
    NULL,
};

static const gchar *const TILE_KEYS[] = {"label", "user", "session", "icon", "description", NULL};

static const gchar *const IMAGE_FILE_SUFFIXES[] = {".png", ".svg", ".jpg", ".jpeg", ".xpm", NULL};

static const PowerAction DEFAULT_POWER_ACTIONS[] = {POWER_ACTION_SHUTDOWN, POWER_ACTION_RESTART};

/* What every reader needs: the parsed file and where problems go. */
typedef struct {
    GKeyFile *key_file;
    const gchar *source_name;
    GPtrArray *problems;
} Reader;

/** Frees a ConfigTile and everything it owns; accepts NULL. */
static void
config_tile_free(ConfigTile *tile)
{
    if (tile == NULL) {
        return;
    }
    g_free(tile->id);
    g_free(tile->label);
    g_free(tile->user_name);
    g_free(tile->session_key);
    g_free(tile->icon);
    g_free(tile->description);
    g_free(tile);
}

G_DEFINE_AUTOPTR_CLEANUP_FUNC(ConfigTile, config_tile_free)

/** Frees a Config and everything it owns; accepts NULL. */
void
config_free(Config *config)
{
    if (config == NULL) {
        return;
    }
    g_free(config->source_name);
    g_free(config->theme_name);
    g_free(config->icon_theme_name);
    g_free(config->cursor_theme_name);
    g_free(config->font_name);
    g_free(config->background);
    g_free(config->css_file);
    g_free(config->clock_format);
    g_clear_pointer(&config->power_actions, g_array_unref);
    g_clear_pointer(&config->tiles, g_ptr_array_unref);
    g_strfreev(config->demo_no_password_user_names);
    g_clear_pointer(&config->problems, g_ptr_array_unref);
    g_free(config);
}

/** Appends one problem, prefixed with source_name, to problems. */
G_GNUC_PRINTF(3, 4)
static void
add_problem(GPtrArray *problems, const gchar *source_name, const gchar *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    g_autofree gchar *message = g_strdup_vprintf(format, arguments);
    va_end(arguments);
    g_ptr_array_add(problems, g_strdup_printf("%s: %s", source_name, message));
}

/** Returns the power actions used when the config names none. Caller owns the result. */
static GArray *
new_default_power_actions(void)
{
    GArray *actions = g_array_new(FALSE, FALSE, sizeof(PowerAction));
    g_array_append_vals(actions, DEFAULT_POWER_ACTIONS, G_N_ELEMENTS(DEFAULT_POWER_ACTIONS));
    return actions;
}

/** Returns a Config holding every default and no tiles. Caller owns the result. */
static Config *
config_new_with_defaults(const gchar *source_name)
{
    Config *config = g_new0(Config, 1);
    config->source_name = g_strdup(source_name);
    config->background = g_strdup(DEFAULT_BACKGROUND);
    config->columns = DEFAULT_COLUMNS;
    config->tile_size_pixels = DEFAULT_TILE_SIZE_PIXELS;
    config->is_hostname_shown = TRUE;
    config->clock_format = g_strdup(DEFAULT_CLOCK_FORMAT);
    config->power_actions = new_default_power_actions();
    config->prompt_timeout_seconds = DEFAULT_PROMPT_TIMEOUT_SECONDS;
    config->tiles = g_ptr_array_new_with_free_func((GDestroyNotify)config_tile_free);
    config->demo_no_password_user_names = g_new0(gchar *, 1);
    config->problems = g_ptr_array_new_with_free_func(g_free);
    return config;
}

/** Says whether a GKeyFile error only means the group or key isn't there. */
static gboolean
is_missing_error(const GError *error)
{
    return g_error_matches(error, G_KEY_FILE_ERROR, G_KEY_FILE_ERROR_KEY_NOT_FOUND) ||
           g_error_matches(error, G_KEY_FILE_ERROR, G_KEY_FILE_ERROR_GROUP_NOT_FOUND);
}

/** Says whether text is a #rrggbb colour. */
static gboolean
is_hex_colour(const gchar *text)
{
    gboolean is_colour = strlen(text) == HEX_COLOUR_LENGTH && text[0] == '#';
    for (gsize char_index = 1; is_colour && text[char_index] != '\0'; char_index++) {
        is_colour = g_ascii_isxdigit(text[char_index]);
    }
    return is_colour;
}

/** Says whether id is a valid tile id: lower-case ASCII letters, digits and '-'. */
static gboolean
is_valid_tile_id(const gchar *id)
{
    gboolean is_valid = id[0] != '\0';
    for (gsize char_index = 0; is_valid && id[char_index] != '\0'; char_index++) {
        gchar character = id[char_index];
        is_valid = g_ascii_islower(character) || g_ascii_isdigit(character) || character == '-';
    }
    return is_valid;
}

/** Says whether a relative icon value looks like a file rather than an icon name. */
static gboolean
looks_like_relative_file(const gchar *icon)
{
    gboolean is_file = strchr(icon, '/') != NULL;
    for (guint suffix_index = 0; !is_file && IMAGE_FILE_SUFFIXES[suffix_index] != NULL;
         suffix_index++) {
        is_file = g_str_has_suffix(icon, IMAGE_FILE_SUFFIXES[suffix_index]);
    }
    return is_file;
}

/** Reads an optional string; missing or empty gives NULL. Caller owns the result. */
static gchar *
read_optional_string(Reader *reader, const gchar *group, const gchar *key)
{
    g_autoptr(GError) local_error = NULL;
    g_autofree gchar *value = g_key_file_get_string(reader->key_file, group, key, &local_error);
    if (value == NULL) {
        if (!is_missing_error(local_error)) {
            add_problem(reader->problems, reader->source_name, _("[%s] %s: %s."), group, key,
                        local_error->message);
        }
    } else if (*g_strstrip(value) == '\0') {
        g_clear_pointer(&value, g_free);
    } else {
        /* Set. */
    }
    return g_steal_pointer(&value);
}

/** Reads a required, non-empty tile string; NULL after a problem. Caller owns the result. */
static gchar *
read_required_tile_string(Reader *reader, const gchar *group, const gchar *key)
{
    g_autoptr(GError) local_error = NULL;
    g_autofree gchar *value = g_key_file_get_string(reader->key_file, group, key, &local_error);
    if (value == NULL) {
        if (is_missing_error(local_error)) {
            add_problem(reader->problems, reader->source_name,
                        _("[%s] %s is required; tile not shown."), group, key);
        } else {
            add_problem(reader->problems, reader->source_name, _("[%s] %s: %s; tile not shown."),
                        group, key, local_error->message);
        }
    } else if (*g_strstrip(value) == '\0') {
        add_problem(reader->problems, reader->source_name,
                    _("[%s] %s must not be empty; tile not shown."), group, key);
        g_clear_pointer(&value, g_free);
    } else {
        /* Valid as read. */
    }
    return g_steal_pointer(&value);
}

/** Reads an optional [greeter] whole number within bounds; a bad value is a problem. */
static guint
read_bounded_unsigned(Reader *reader, const gchar *key, guint default_value, guint minimum,
                      guint maximum)
{
    guint result = default_value;
    g_autoptr(GError) local_error = NULL;
    g_autofree gchar *text =
        g_key_file_get_value(reader->key_file, GREETER_GROUP, key, &local_error);
    guint64 parsed = 0;
    if (text == NULL) {
        if (!is_missing_error(local_error)) {
            add_problem(reader->problems, reader->source_name, _("[%s] %s: %s."), GREETER_GROUP,
                        key, local_error->message);
        }
    } else if (g_ascii_string_to_unsigned(g_strstrip(text), DECIMAL_BASE, minimum, maximum, &parsed,
                                          &local_error)) {
        result = (guint)parsed;
    } else {
        add_problem(reader->problems, reader->source_name,
                    _("[%s] %s must be a whole number from %u to %u; got \"%s\"."), GREETER_GROUP,
                    key, minimum, maximum, text);
    }
    return result;
}

/** Reads an optional [greeter] boolean; a bad value is a problem. */
static gboolean
read_boolean(Reader *reader, const gchar *key, gboolean default_value)
{
    g_autoptr(GError) local_error = NULL;
    gboolean result = g_key_file_get_boolean(reader->key_file, GREETER_GROUP, key, &local_error);
    if (local_error == NULL) {
        /* Read as set. */
    } else if (is_missing_error(local_error)) {
        result = default_value;
    } else {
        add_problem(reader->problems, reader->source_name, _("[%s] %s must be true or false."),
                    GREETER_GROUP, key);
        result = default_value;
    }
    return result;
}

/** Reads background: an absolute image path or a #rrggbb colour. Caller owns the result. */
static gchar *
read_background(Reader *reader)
{
    g_autofree gchar *value = read_optional_string(reader, GREETER_GROUP, "background");
    gchar *result = NULL;
    if (value == NULL) {
        result = g_strdup(DEFAULT_BACKGROUND);
    } else if (is_hex_colour(value) || g_path_is_absolute(value)) {
        result = g_steal_pointer(&value);
    } else {
        add_problem(reader->problems, reader->source_name,
                    _("[%s] background must be an absolute image path or a #rrggbb colour; got "
                      "\"%s\"."),
                    GREETER_GROUP, value);
        result = g_strdup(DEFAULT_BACKGROUND);
    }
    return result;
}

/** Reads css-file, which must be absolute; NULL when unset or bad. Caller owns the result. */
static gchar *
read_css_file(Reader *reader)
{
    g_autofree gchar *value = read_optional_string(reader, GREETER_GROUP, "css-file");
    if (value != NULL && !g_path_is_absolute(value)) {
        add_problem(reader->problems, reader->source_name,
                    _("[%s] css-file must be an absolute path; got \"%s\"."), GREETER_GROUP, value);
        g_clear_pointer(&value, g_free);
    }
    return g_steal_pointer(&value);
}

/** Reads clock-format, checked by formatting the current time. Caller owns the result. */
static gchar *
read_clock_format(Reader *reader)
{
    g_autoptr(GError) local_error = NULL;
    g_autofree gchar *value =
        g_key_file_get_string(reader->key_file, GREETER_GROUP, "clock-format", &local_error);
    gchar *result = NULL;
    if (value == NULL) {
        if (!is_missing_error(local_error)) {
            add_problem(reader->problems, reader->source_name, _("[%s] clock-format: %s."),
                        GREETER_GROUP, local_error->message);
        }
        result = g_strdup(DEFAULT_CLOCK_FORMAT);
    } else {
        g_autoptr(GDateTime) now = g_date_time_new_now_local();
        g_autofree gchar *sample = g_date_time_format(now, value);
        if (sample == NULL) {
            add_problem(reader->problems, reader->source_name,
                        _("[%s] clock-format \"%s\" isn't a valid date and time format."),
                        GREETER_GROUP, value);
            result = g_strdup(DEFAULT_CLOCK_FORMAT);
        } else {
            result = g_steal_pointer(&value);
        }
    }
    return result;
}

/** Says whether actions already holds action. */
static gboolean
has_power_action(GArray *actions, PowerAction action)
{
    gboolean is_present = FALSE;
    for (guint action_index = 0; action_index < actions->len && !is_present; action_index++) {
        is_present = g_array_index(actions, PowerAction, action_index) == action;
    }
    return is_present;
}

/** Converts power-actions names, reporting unknown and repeated ones. Caller owns the result. */
static GArray *
parse_power_action_names(Reader *reader, gchar **names)
{
    GArray *actions = g_array_new(FALSE, FALSE, sizeof(PowerAction));
    for (guint name_index = 0; names[name_index] != NULL; name_index++) {
        const gchar *name = g_strstrip(names[name_index]);
        PowerAction action = POWER_ACTION_SHUTDOWN;
        if (*name == '\0') {
            /* An empty entry, as in "shutdown;;restart". */
        } else if (!power_action_from_name(name, &action)) {
            add_problem(reader->problems, reader->source_name,
                        _("[%s] power-actions: unknown action \"%s\"; use shutdown, restart, "
                          "suspend or hibernate."),
                        GREETER_GROUP, name);
        } else if (has_power_action(actions, action)) {
            add_problem(reader->problems, reader->source_name,
                        _("[%s] power-actions lists \"%s\" more than once."), GREETER_GROUP, name);
        } else {
            g_array_append_val(actions, action);
        }
    }
    return actions;
}

/** Reads power-actions in menu order; an empty value hides the menu. Caller owns the result. */
static GArray *
read_power_actions(Reader *reader)
{
    g_autoptr(GError) local_error = NULL;
    g_autofree gchar *value =
        g_key_file_get_value(reader->key_file, GREETER_GROUP, "power-actions", &local_error);
    GArray *actions = NULL;
    if (value == NULL) {
        if (!is_missing_error(local_error)) {
            add_problem(reader->problems, reader->source_name, _("[%s] power-actions: %s."),
                        GREETER_GROUP, local_error->message);
        }
        actions = new_default_power_actions();
    } else {
        g_auto(GStrv) names = g_strsplit(value, ";", -1);
        actions = parse_power_action_names(reader, names);
    }
    return actions;
}

/** Reads the [greeter] group into config. */
static void
read_greeter_group(Reader *reader, Config *config)
{
    config->theme_name = read_optional_string(reader, GREETER_GROUP, "theme-name");
    config->icon_theme_name = read_optional_string(reader, GREETER_GROUP, "icon-theme-name");
    config->cursor_theme_name = read_optional_string(reader, GREETER_GROUP, "cursor-theme-name");
    config->font_name = read_optional_string(reader, GREETER_GROUP, "font-name");
    g_free(config->background);
    config->background = read_background(reader);
    config->css_file = read_css_file(reader);
    config->columns = read_bounded_unsigned(reader, "columns", DEFAULT_COLUMNS, 0, MAX_COLUMNS);
    config->tile_size_pixels = read_bounded_unsigned(reader, "tile-size", DEFAULT_TILE_SIZE_PIXELS,
                                                     MIN_TILE_SIZE_PIXELS, MAX_TILE_SIZE_PIXELS);
    config->is_hostname_shown = read_boolean(reader, "show-hostname", TRUE);
    g_free(config->clock_format);
    config->clock_format = read_clock_format(reader);
    g_clear_pointer(&config->power_actions, g_array_unref);
    config->power_actions = read_power_actions(reader);
    config->prompt_timeout_seconds = read_bounded_unsigned(
        reader, "prompt-timeout", DEFAULT_PROMPT_TIMEOUT_SECONDS, 0, MAX_PROMPT_TIMEOUT_SECONDS);
}

/** Reads a tile's optional icon: an absolute path or an icon name. Caller owns the result. */
static gchar *
read_tile_icon(Reader *reader, const gchar *group)
{
    g_autofree gchar *icon = read_optional_string(reader, group, "icon");
    if (icon != NULL && !g_path_is_absolute(icon) && looks_like_relative_file(icon)) {
        add_problem(reader->problems, reader->source_name,
                    _("[%s] icon must be an absolute path or an icon name; got \"%s\"."), group,
                    icon);
        g_clear_pointer(&icon, g_free);
    }
    return g_steal_pointer(&icon);
}

/** Reads a tile's session key, which names a file and so has no '/'. Caller owns the result. */
static gchar *
read_tile_session(Reader *reader, const gchar *group)
{
    g_autofree gchar *session_key = read_required_tile_string(reader, group, "session");
    if (session_key != NULL && strchr(session_key, '/') != NULL) {
        add_problem(reader->problems, reader->source_name,
                    _("[%s] session must be a session name without \".desktop\" or a directory; "
                      "got \"%s\"; tile not shown."),
                    group, session_key);
        g_clear_pointer(&session_key, g_free);
    }
    return g_steal_pointer(&session_key);
}

/** Reads one [tile:<id>] group; NULL when a problem stops it being shown. Caller owns it. */
static ConfigTile *
read_tile_group(Reader *reader, const gchar *group)
{
    const gchar *id = group + strlen(TILE_GROUP_PREFIX);
    ConfigTile *result = NULL;
    if (!is_valid_tile_id(id)) {
        add_problem(reader->problems, reader->source_name,
                    _("[%s] a tile id must be lower-case letters, digits and \"-\"; tile not "
                      "shown."),
                    group);
    } else {
        g_autoptr(ConfigTile) tile = g_new0(ConfigTile, 1);
        tile->id = g_strdup(id);
        tile->label = read_required_tile_string(reader, group, "label");
        tile->user_name = read_required_tile_string(reader, group, "user");
        tile->session_key = read_tile_session(reader, group);
        tile->icon = read_tile_icon(reader, group);
        tile->description = read_optional_string(reader, group, "description");
        if (tile->label != NULL && tile->user_name != NULL && tile->session_key != NULL) {
            result = g_steal_pointer(&tile);
        }
    }
    return result;
}

/** Returns the earlier tile with the same user and session as tile, or NULL. Owned by tiles. */
static const ConfigTile *
find_same_login(GPtrArray *tiles, const ConfigTile *tile)
{
    const ConfigTile *match = NULL;
    for (guint tile_index = 0; tile_index < tiles->len; tile_index++) {
        const ConfigTile *candidate = g_ptr_array_index(tiles, tile_index);
        if (g_strcmp0(candidate->user_name, tile->user_name) == 0 &&
            g_strcmp0(candidate->session_key, tile->session_key) == 0) {
            match = candidate;
            break;
        }
    }
    return match;
}

/** Reads every [tile:<id>] group, in file order, into config->tiles. */
static void
read_tile_groups(Reader *reader, gchar **groups, Config *config)
{
    guint tile_group_count = 0;
    for (guint group_index = 0; groups[group_index] != NULL; group_index++) {
        const gchar *group = groups[group_index];
        if (g_str_has_prefix(group, TILE_GROUP_PREFIX)) {
            tile_group_count++;
            g_autoptr(ConfigTile) tile = read_tile_group(reader, group);
            const ConfigTile *same_login =
                tile == NULL ? NULL : find_same_login(config->tiles, tile);
            if (same_login != NULL) {
                add_problem(reader->problems, reader->source_name,
                            _("[%s] has the same user and session as [%s%s]. Check for a "
                              "copy-and-paste slip."),
                            group, TILE_GROUP_PREFIX, same_login->id);
            }
            if (tile != NULL) {
                g_ptr_array_add(config->tiles, g_steal_pointer(&tile));
            }
        }
    }
    if (tile_group_count == 0) {
        add_problem(reader->problems, reader->source_name, _("No tiles are configured."));
    }
}

/** Reports every key in group that known_keys doesn't list. */
static void
check_unknown_keys_in_group(Reader *reader, const gchar *group, const gchar *const *known_keys)
{
    g_autoptr(GError) local_error = NULL;
    g_auto(GStrv) keys = g_key_file_get_keys(reader->key_file, group, NULL, &local_error);
    if (keys == NULL) {
        add_problem(reader->problems, reader->source_name, _("[%s]: %s."), group,
                    local_error->message);
    } else {
        for (guint key_index = 0; keys[key_index] != NULL; key_index++) {
            if (!g_strv_contains(known_keys, keys[key_index])) {
                add_problem(reader->problems, reader->source_name,
                            _("Unknown key [%s] %s. Check for a typo."), group, keys[key_index]);
            }
        }
    }
}

/** Reports every group and key that isn't part of the config format. */
static void
check_unknown_groups_and_keys(Reader *reader, gchar **groups)
{
    for (guint group_index = 0; groups[group_index] != NULL; group_index++) {
        const gchar *group = groups[group_index];
        if (g_strcmp0(group, GREETER_GROUP) == 0) {
            check_unknown_keys_in_group(reader, group, GREETER_KEYS);
        } else if (g_str_has_prefix(group, TILE_GROUP_PREFIX)) {
            check_unknown_keys_in_group(reader, group, TILE_KEYS);
        } else {
            add_problem(reader->problems, reader->source_name,
                        _("Unknown group [%s]. Check for a typo."), group);
        }
    }
}

/** Parses config text into config, adding every problem to config->problems. */
static void
read_config_text(Config *config, const gchar *text)
{
    g_autoptr(GKeyFile) key_file = g_key_file_new();
    g_autoptr(GError) parse_error = NULL;
    Reader reader = {key_file, config->source_name, config->problems};
    if (!g_key_file_load_from_data(key_file, text, -1, G_KEY_FILE_NONE, &parse_error)) {
        add_problem(config->problems, config->source_name, _("%s; no tiles are configured."),
                    parse_error->message);
    } else {
        g_auto(GStrv) groups = g_key_file_get_groups(key_file, NULL);
        check_unknown_groups_and_keys(&reader, groups);
        read_greeter_group(&reader, config);
        read_tile_groups(&reader, groups, config);
    }
}

/** Validates the command-line settings into config. */
static void
read_command_line(Config *config, const ConfigCommandLine *command_line)
{
    const gchar *source_name = _("command line");
    config->is_demo = command_line->is_demo;
    if (command_line->demo_no_password != NULL && !command_line->is_demo) {
        add_problem(config->problems, source_name, _("--demo-no-password needs --demo."));
    } else if (command_line->demo_no_password != NULL) {
        g_autoptr(GStrvBuilder) builder = g_strv_builder_new();
        g_auto(GStrv) names = g_strsplit(command_line->demo_no_password, DEMO_USER_SEPARATOR, -1);
        for (guint name_index = 0; names[name_index] != NULL; name_index++) {
            const gchar *name = g_strstrip(names[name_index]);
            if (*name == '\0') {
                add_problem(config->problems, source_name,
                            _("--demo-no-password has an empty user name; got \"%s\"."),
                            command_line->demo_no_password);
            } else {
                g_strv_builder_add(builder, name);
            }
        }
        g_strfreev(config->demo_no_password_user_names);
        config->demo_no_password_user_names = g_strv_builder_end(builder);
    } else {
        /* Not given. */
    }
}

/** Reports path as a problem unless it is a regular file the greeter can read. */
static void
check_readable_file(Config *config, const gchar *group, const gchar *key, const gchar *path)
{
    if (g_access(path, R_OK) != 0) {
        int saved_errno = errno;
        add_problem(config->problems, config->source_name, _("[%s] %s: can't read %s: %s."), group,
                    key, path, g_strerror(saved_errno));
    } else if (!g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
        add_problem(config->problems, config->source_name, _("[%s] %s: %s isn't a file."), group,
                    key, path);
    } else {
        /* Readable. */
    }
}

/** Checks every file the config names can be read now. */
static void
check_files(Config *config)
{
    if (g_path_is_absolute(config->background)) {
        check_readable_file(config, GREETER_GROUP, "background", config->background);
    }
    if (config->css_file != NULL) {
        check_readable_file(config, GREETER_GROUP, "css-file", config->css_file);
    }
    for (guint tile_index = 0; tile_index < config->tiles->len; tile_index++) {
        const ConfigTile *tile = g_ptr_array_index(config->tiles, tile_index);
        if (tile->icon != NULL && g_path_is_absolute(tile->icon)) {
            g_autofree gchar *group = g_strconcat(TILE_GROUP_PREFIX, tile->id, NULL);
            check_readable_file(config, group, "icon", tile->icon);
        }
    }
}

/** Parses config text without touching the disk. Never NULL; caller owns the result. */
Config *
config_load_from_data(const gchar *text, const gchar *source_name,
                      const ConfigCommandLine *command_line)
{
    g_return_val_if_fail(text != NULL, NULL);
    g_return_val_if_fail(source_name != NULL, NULL);

    g_autoptr(Config) config = config_new_with_defaults(source_name);
    read_config_text(config, text);
    if (command_line != NULL) {
        read_command_line(config, command_line);
    }
    return g_steal_pointer(&config);
}

/** Reads the config file at path and checks the files it names. Never NULL; caller owns it. */
Config *
config_load(const gchar *path, const ConfigCommandLine *command_line)
{
    g_return_val_if_fail(path != NULL, NULL);

    g_autoptr(Config) config = config_new_with_defaults(path);
    g_autofree gchar *text = NULL;
    g_autoptr(GError) read_error = NULL;
    if (g_file_get_contents(path, &text, NULL, &read_error)) {
        read_config_text(config, text);
        check_files(config);
    } else if (g_error_matches(read_error, G_FILE_ERROR, G_FILE_ERROR_NOENT)) {
        add_problem(config->problems, path,
                    _("The file doesn't exist, so no tiles are configured."));
    } else {
        add_problem(config->problems, path, _("%s; no tiles are configured."), read_error->message);
    }
    if (command_line != NULL) {
        read_command_line(config, command_line);
    }
    return g_steal_pointer(&config);
}
