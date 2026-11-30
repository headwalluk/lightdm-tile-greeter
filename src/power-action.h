/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#pragma once

#include <glib.h>

G_BEGIN_DECLS

typedef enum {
    POWER_ACTION_SHUTDOWN,
    POWER_ACTION_RESTART,
    POWER_ACTION_SUSPEND,
    POWER_ACTION_HIBERNATE,
} PowerAction;

gboolean power_action_from_name(const gchar *name, PowerAction *action) G_GNUC_WARN_UNUSED_RESULT;
const gchar *power_action_to_name(PowerAction action);

G_END_DECLS
