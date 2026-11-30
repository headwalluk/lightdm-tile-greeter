/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#pragma once

#include "config.h"

#include <gtk/gtk.h>

G_BEGIN_DECLS

/* The class on the top-level window, which carries the background. */
#define UI_STYLE_WINDOW_CLASS "greeter"

void ui_style_apply(const Config *config, GPtrArray *problems);
gint ui_style_icon_size_pixels(guint tile_size_pixels);

G_END_DECLS
