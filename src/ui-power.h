/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#pragma once

#include "backend.h"

#include <gtk/gtk.h>

G_BEGIN_DECLS

/* Called with a message to show when a power action fails. */
typedef void (*UiPowerFailedFunc)(const gchar *message, gpointer user_data);

GtkWidget *ui_power_button_new(TgBackend *backend, GArray *power_actions, const gchar *host_name,
                               UiPowerFailedFunc failed, gpointer user_data);

G_END_DECLS
