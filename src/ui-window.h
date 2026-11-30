/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#pragma once

#include "backend.h"
#include "config.h"
#include "tiles.h"

#include <gtk/gtk.h>

G_BEGIN_DECLS

GtkWidget *ui_window_new(const Config *config, TgBackend *backend, Tiles *tiles,
                         GPtrArray *problems);
void ui_window_set_ready(GtkWidget *window, gboolean is_ready);

G_END_DECLS
