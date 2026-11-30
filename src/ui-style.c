/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#include "ui-style.h"

#include <glib/gi18n.h>

#define BUILT_IN_STYLESHEET_RESOURCE "/io/github/headwalluk/lightdm-tile-greeter/style.css"
#define FALLBACK_BACKGROUND_COLOUR "#1c1c1c"
#define ICON_SHARE_OF_TILE_PERCENT 55
#define PERCENT 100

/** Logs a CSS parse error with where it is; the provider carries on past it. */
static void
on_css_parsing_error(G_GNUC_UNUSED GtkCssProvider *provider, GtkCssSection *section,
                     const GError *error, G_GNUC_UNUSED gpointer user_data)
{
    GFile *file = gtk_css_section_get_file(section);
    g_autofree gchar *location =
        file == NULL ? g_strdup("generated CSS") : g_file_get_parse_name(file);
    g_warning("CSS error in %s at line %u: %s", location,
              gtk_css_section_get_start_line(section) + 1, error->message);
}

/** Returns a provider that logs its parse errors. Caller owns the result. */
static GtkCssProvider *
new_logging_provider(void)
{
    GtkCssProvider *provider = gtk_css_provider_new();
    g_signal_connect(provider, "parsing-error", G_CALLBACK(on_css_parsing_error), NULL);
    return provider;
}

/** Adds provider to the default screen at priority. */
static void
add_provider(GtkCssProvider *provider, guint priority)
{
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(),
                                              GTK_STYLE_PROVIDER(provider), priority);
}

/** Sets each theme setting the config names, before any window exists. */
static void
apply_theme_settings(const Config *config)
{
    GtkSettings *settings = gtk_settings_get_default();
    if (config->theme_name != NULL) {
        g_object_set(settings, "gtk-theme-name", config->theme_name, NULL);
    }
    if (config->icon_theme_name != NULL) {
        g_object_set(settings, "gtk-icon-theme-name", config->icon_theme_name, NULL);
    }
    if (config->cursor_theme_name != NULL) {
        g_object_set(settings, "gtk-cursor-theme-name", config->cursor_theme_name, NULL);
    }
    if (config->font_name != NULL) {
        g_object_set(settings, "gtk-font-name", config->font_name, NULL);
    }
}

/** Appends the window background rule: the configured image, else a colour. */
static void
append_background_css(GString *css, const Config *config, GPtrArray *problems)
{
    g_autofree gchar *image_uri = NULL;
    g_autoptr(GError) error = NULL;
    if (g_path_is_absolute(config->background) &&
        g_file_test(config->background, G_FILE_TEST_IS_REGULAR)) {
        image_uri = g_filename_to_uri(config->background, NULL, &error);
        if (image_uri == NULL) {
            g_ptr_array_add(problems, g_strdup_printf(_("background: %s."), error->message));
        }
    }
    if (image_uri != NULL) {
        g_string_append_printf(css,
                               "window." UI_STYLE_WINDOW_CLASS " { background-color: %s; "
                               "background-image: url(\"%s\"); background-size: cover; "
                               "background-position: center; }\n",
                               FALLBACK_BACKGROUND_COLOUR, image_uri);
    } else {
        /* A colour, or an image already reported as unreadable by the config check. */
        const gchar *colour = g_path_is_absolute(config->background) ? FALLBACK_BACKGROUND_COLOUR
                                                                     : config->background;
        g_string_append_printf(css,
                               "window." UI_STYLE_WINDOW_CLASS
                               " { background-color: %s; background-image: none; }\n",
                               colour);
    }
}

/** Loads the CSS generated from config settings; a failure joins problems. */
static void
load_generated_css(const Config *config, GPtrArray *problems)
{
    g_autoptr(GString) css = g_string_new(NULL);
    append_background_css(css, config, problems);
    g_string_append_printf(css, ".tile-box { min-width: %upx; min-height: %upx; }\n",
                           config->tile_size_pixels, config->tile_size_pixels);
    g_autoptr(GtkCssProvider) provider = new_logging_provider();
    g_autoptr(GError) error = NULL;
    if (gtk_css_provider_load_from_data(provider, css->str, -1, &error)) {
        add_provider(provider, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    } else {
        g_warning("Can't load the generated CSS: %s", error->message);
        g_ptr_array_add(problems, g_strdup_printf(_("Generated CSS: %s."), error->message));
    }
}

/* Where a css-file's errors go while it loads. */
typedef struct {
    const gchar *path;
    GPtrArray *problems;
} CssFileErrors;

/** Logs one css-file error and adds it to the problems shown in the banner. */
static void
on_css_file_parsing_error(G_GNUC_UNUSED GtkCssProvider *provider, GtkCssSection *section,
                          const GError *error, gpointer user_data)
{
    CssFileErrors *errors = user_data;
    guint line_number = section == NULL ? 0 : gtk_css_section_get_start_line(section) + 1;
    g_warning("CSS error in %s at line %u: %s", errors->path, line_number, error->message);
    g_ptr_array_add(errors->problems, g_strdup_printf(_("[greeter] css-file %s, line %u: %s."),
                                                      errors->path, line_number, error->message));
}

/** Loads the config's css-file above the built-in rules; each error joins problems. */
static void
load_css_file(const gchar *path, GPtrArray *problems)
{
    g_autoptr(GtkCssProvider) provider = gtk_css_provider_new();
    CssFileErrors errors = {path, problems};
    gulong handler_id =
        g_signal_connect(provider, "parsing-error", G_CALLBACK(on_css_file_parsing_error), &errors);
    /* With a GError, GTK 3 drops every rule at the first error: docs/development.md. */
    /* house-allow: null_gerror -- each error arrives through parsing-error instead */
    gboolean is_loaded = gtk_css_provider_load_from_path(provider, path, NULL);
    g_clear_signal_handler(&handler_id, provider);
    if (!is_loaded) {
        g_warning("GTK didn't load %s; its errors are listed above", path);
    }
    add_provider(provider, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
}

/** Applies the config's theme settings and every stylesheet. Problems join problems. */
void
ui_style_apply(const Config *config, GPtrArray *problems)
{
    g_return_if_fail(config != NULL);
    g_return_if_fail(problems != NULL);

    apply_theme_settings(config);
    g_autoptr(GtkCssProvider) built_in_provider = new_logging_provider();
    gtk_css_provider_load_from_resource(built_in_provider, BUILT_IN_STYLESHEET_RESOURCE);
    add_provider(built_in_provider, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    load_generated_css(config, problems);
    if (config->css_file != NULL) {
        load_css_file(config->css_file, problems);
    }
}

/** Returns the icon size for a tile of tile_size_pixels. */
gint
ui_style_icon_size_pixels(guint tile_size_pixels)
{
    return (gint)(tile_size_pixels * ICON_SHARE_OF_TILE_PERCENT / PERCENT);
}
