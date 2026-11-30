/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#pragma once

#include "backend.h"

#include <glib.h>

G_BEGIN_DECLS

/* A tile to show. session_key NULL starts LightDM's default session; icon and description may be
 * NULL. */
typedef struct {
    gchar *id; /* the config's tile id, or "user:<name>" for a fallback tile */
    gchar *label;
    gchar *user_name;
    gchar *session_key;
    gchar *icon;
    gchar *description;
} Tile;

/* The tiles to show, and why any configured tile isn't among them. */
typedef struct {
    GPtrArray *shown;    /* of Tile, in display order */
    GPtrArray *problems; /* of gchar */
    gboolean is_fallback;
} Tiles;

Tiles *tiles_resolve(GPtrArray *config_tiles, TgBackend *backend) G_GNUC_WARN_UNUSED_RESULT;
void tiles_free(Tiles *tiles);
guint tiles_choose_columns(guint configured_columns, guint tile_count);

G_DEFINE_AUTOPTR_CLEANUP_FUNC(Tiles, tiles_free)

G_END_DECLS
