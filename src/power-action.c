/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#include "power-action.h"

typedef struct {
    PowerAction action;
    const gchar *name;
} PowerActionName;

static const PowerActionName POWER_ACTION_NAMES[] = {
    {POWER_ACTION_SHUTDOWN, "shutdown"},
    {POWER_ACTION_RESTART, "restart"},
    {POWER_ACTION_SUSPEND, "suspend"},
    {POWER_ACTION_HIBERNATE, "hibernate"},
};

/** Looks up the action called name, as written in the config; FALSE if there is none. */
gboolean
power_action_from_name(const gchar *name, PowerAction *action)
{
    g_return_val_if_fail(name != NULL, FALSE);
    g_return_val_if_fail(action != NULL, FALSE);

    gboolean is_found = FALSE;
    for (gsize name_index = 0; name_index < G_N_ELEMENTS(POWER_ACTION_NAMES); name_index++) {
        if (g_strcmp0(POWER_ACTION_NAMES[name_index].name, name) == 0) {
            *action = POWER_ACTION_NAMES[name_index].action;
            is_found = TRUE;
            break;
        }
    }
    return is_found;
}

/** Returns the config name of action. The string is static. */
const gchar *
power_action_to_name(PowerAction action)
{
    const gchar *name = NULL;
    for (gsize name_index = 0; name_index < G_N_ELEMENTS(POWER_ACTION_NAMES); name_index++) {
        if (POWER_ACTION_NAMES[name_index].action == action) {
            name = POWER_ACTION_NAMES[name_index].name;
            break;
        }
    }
    return name;
}
