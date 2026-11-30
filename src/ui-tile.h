/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#pragma once

#include "tiles.h"

#include <gtk/gtk.h>

G_BEGIN_DECLS

/* CSS classes for a tile's states, beyond GTK's own :hover, :focus and :disabled. */
#define UI_TILE_CLASS_CHOSEN "chosen"
#define UI_TILE_CLASS_DIMMED "dimmed"
#define UI_TILE_CLASS_ERROR "error"
#define UI_TILE_CLASS_RUNNING "running"

GtkWidget *ui_tile_new(const Tile *tile, guint tile_size_pixels, gboolean is_running);
const Tile *ui_tile_get_tile(GtkWidget *tile_widget);
void ui_tile_set_class(GtkWidget *tile_widget, const gchar *class_name, gboolean is_set);
void ui_tile_set_busy(GtkWidget *tile_widget, gboolean is_busy);
void ui_tile_set_running(GtkWidget *tile_widget, gboolean is_running);

G_END_DECLS
