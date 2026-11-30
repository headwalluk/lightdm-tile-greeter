/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#include "tiles.h"

#include "config.h"

#include <glib/gi18n.h>

#define FALLBACK_ID_PREFIX "user:"
#define MAX_AUTOMATIC_COLUMNS 5

/** Frees a Tile and its strings; accepts NULL. */
static void
tile_free(Tile *tile)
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

/** Frees a Tiles and everything it owns; accepts NULL. */
void
tiles_free(Tiles *tiles)
{
    if (tiles == NULL) {
        return;
    }
    g_clear_pointer(&tiles->shown, g_ptr_array_unref);
    g_clear_pointer(&tiles->problems, g_ptr_array_unref);
    g_free(tiles);
}

/** Returns a Tile copied from a configured tile. Caller owns the result. */
static Tile *
tile_new_from_config(const ConfigTile *config_tile)
{
    Tile *tile = g_new0(Tile, 1);
    tile->id = g_strdup(config_tile->id);
    tile->label = g_strdup(config_tile->label);
    tile->user_name = g_strdup(config_tile->user_name);
    tile->session_key = g_strdup(config_tile->session_key);
    tile->icon = g_strdup(config_tile->icon);
    tile->description = g_strdup(config_tile->description);
    return tile;
}

/** Returns a fallback Tile for user, in default_session if theirs isn't installed. Caller owns it.
 */
static Tile *
tile_new_fallback(TgBackend *backend, const TgBackendUser *user, const gchar *default_session)
{
    gboolean has_own_session =
        user->session_key != NULL && tg_backend_has_session(backend, user->session_key);
    gboolean has_display_name = user->display_name != NULL && *user->display_name != '\0';

    Tile *tile = g_new0(Tile, 1);
    tile->id = g_strconcat(FALLBACK_ID_PREFIX, user->user_name, NULL);
    tile->label = g_strdup(has_display_name ? user->display_name : user->user_name);
    tile->user_name = g_strdup(user->user_name);
    tile->session_key = g_strdup(has_own_session ? user->session_key : default_session);
    return tile;
}

/** Adds one fallback tile per user that can log in. */
static void
add_fallback_tiles(Tiles *tiles, TgBackend *backend)
{
    g_autoptr(GPtrArray) users = tg_backend_list_login_users(backend);
    g_autofree gchar *default_session = tg_backend_dup_default_session(backend);
    for (guint user_index = 0; user_index < users->len; user_index++) {
        const TgBackendUser *user = g_ptr_array_index(users, user_index);
        g_ptr_array_add(tiles->shown, tile_new_fallback(backend, user, default_session));
    }
    tiles->is_fallback = TRUE;
}

/** Adds config_tile to tiles if its user and session exist, or a problem saying why not. */
static void
add_configured_tile(Tiles *tiles, TgBackend *backend, const ConfigTile *config_tile)
{
    if (!tg_backend_has_user(backend, config_tile->user_name)) {
        g_ptr_array_add(tiles->problems,
                        g_strdup_printf(_("[tile:%s] user %s doesn't exist; tile not shown."),
                                        config_tile->id, config_tile->user_name));
    } else if (!tg_backend_has_session(backend, config_tile->session_key)) {
        g_ptr_array_add(tiles->problems,
                        g_strdup_printf(_("[tile:%s] session %s isn't installed; tile not shown."),
                                        config_tile->id, config_tile->session_key));
    } else {
        g_ptr_array_add(tiles->shown, tile_new_from_config(config_tile));
    }
}

/** Decides which configured tiles to show, falling back to one per user. Caller owns the result. */
Tiles *
tiles_resolve(GPtrArray *config_tiles, TgBackend *backend)
{
    g_return_val_if_fail(config_tiles != NULL, NULL);
    g_return_val_if_fail(TG_IS_BACKEND(backend), NULL);

    Tiles *tiles = g_new0(Tiles, 1);
    tiles->shown = g_ptr_array_new_with_free_func((GDestroyNotify)tile_free);
    tiles->problems = g_ptr_array_new_with_free_func(g_free);
    for (guint tile_index = 0; tile_index < config_tiles->len; tile_index++) {
        add_configured_tile(tiles, backend, g_ptr_array_index(config_tiles, tile_index));
    }
    if (tiles->shown->len == 0) {
        add_fallback_tiles(tiles, backend);
        g_ptr_array_add(tiles->problems,
                        g_strdup(config_tiles->len == 0
                                     ? _("Showing a tile for each user instead.")
                                     : _("None of the configured tiles can be shown; showing a "
                                         "tile for each user instead.")));
    }
    return tiles;
}

/** Returns the tiles per row: configured_columns, or when 0, rows as even as possible. */
guint
tiles_choose_columns(guint configured_columns, guint tile_count)
{
    guint columns = configured_columns;
    if (columns == 0) {
        guint row_count = MAX((tile_count + MAX_AUTOMATIC_COLUMNS - 1) / MAX_AUTOMATIC_COLUMNS, 1);
        columns = MAX((tile_count + row_count - 1) / row_count, 1);
    }
    return columns;
}
