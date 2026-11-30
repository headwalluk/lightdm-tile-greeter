/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#pragma once

#include "power-action.h"

#include <glib.h>

G_BEGIN_DECLS

/* One [tile:<id>] group. icon and description are NULL when not set. */
typedef struct {
    gchar *id;
    gchar *label;
    gchar *user_name;
    gchar *session_key;
    gchar *icon;
    gchar *description;
} ConfigTile;

/* Command-line settings that config_load() validates with the file. */
typedef struct {
    gboolean is_demo;
    const gchar *demo_no_password; /* comma-separated user names, or NULL */
} ConfigCommandLine;

/* Every setting, normalised. Theme strings are NULL for the system's own. */
typedef struct {
    gchar *source_name;
    gchar *theme_name;
    gchar *icon_theme_name;
    gchar *cursor_theme_name;
    gchar *font_name;
    gchar *background; /* an absolute image path or a #rrggbb colour */
    gchar *css_file;   /* NULL for none */
    guint columns;     /* 0 picks automatically */
    guint tile_size_pixels;
    gboolean is_hostname_shown;
    gchar *clock_format;          /* empty hides the clock */
    GArray *power_actions;        /* of PowerAction, in menu order */
    guint prompt_timeout_seconds; /* 0 never times out */
    GPtrArray *tiles;             /* of ConfigTile, in file order */
    gboolean is_demo;
    GStrv demo_no_password_user_names; /* never NULL */
    GPtrArray *problems;               /* of gchar, every problem found; empty when valid */
} Config;

Config *config_load_from_data(const gchar *text, const gchar *source_name,
                              const ConfigCommandLine *command_line) G_GNUC_WARN_UNUSED_RESULT;
Config *config_load(const gchar *path,
                    const ConfigCommandLine *command_line) G_GNUC_WARN_UNUSED_RESULT;
void config_free(Config *config);

G_DEFINE_AUTOPTR_CLEANUP_FUNC(Config, config_free)

G_END_DECLS
