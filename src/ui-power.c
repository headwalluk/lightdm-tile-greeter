/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#include "ui-power.h"

#include <glib/gi18n.h>

#define POWER_DATA_KEY "ui-power"
#define ACTION_DATA_KEY "power-action"
#define POWER_ICON_NAME "system-shutdown-symbolic"
#define MENU_SPACING_PIXELS 4
#define MENU_BORDER_PIXELS 8
#define CONFIRM_SPACING_PIXELS 12
#define MENU_PAGE_NAME "menu"
#define CONFIRM_PAGE_NAME "confirm"

/* The menu and its confirmation page, in one popover; freed with the button. */
typedef struct {
    TgBackend *backend;
    gchar *host_name;
    UiPowerFailedFunc failed;
    gpointer user_data;
    GtkWidget *menu_button;
    GtkWidget *popover;
    GtkWidget *stack;
    GtkWidget *question_label;
    GtkWidget *cancel_button;
    GtkWidget *accept_button;
    PowerAction pending_action;
} UiPower;

/** Frees a UiPower. */
static void
ui_power_free(gpointer data)
{
    UiPower *power = data;
    g_clear_object(&power->backend);
    g_free(power->host_name);
    g_free(power);
}

/** Returns the menu label, with a mnemonic, for action. The string is static. */
static const gchar *
action_label(PowerAction action)
{
    const gchar *label = NULL;
    switch (action) {
        case POWER_ACTION_SHUTDOWN:
            label = _("_Shut down");
            break;
        case POWER_ACTION_RESTART:
            label = _("_Restart");
            break;
        case POWER_ACTION_SUSPEND:
            label = _("S_uspend");
            break;
        case POWER_ACTION_HIBERNATE:
            label = _("_Hibernate");
            break;
    }
    return label;
}

/** Returns the confirmation question for action on host_name. Caller owns the result. */
static gchar *
dup_question(PowerAction action, const gchar *host_name)
{
    gchar *question = NULL;
    switch (action) {
        case POWER_ACTION_SHUTDOWN:
            question = g_strdup_printf(_("Shut down %s?"), host_name);
            break;
        case POWER_ACTION_RESTART:
            question = g_strdup_printf(_("Restart %s?"), host_name);
            break;
        case POWER_ACTION_SUSPEND:
            question = g_strdup_printf(_("Suspend %s?"), host_name);
            break;
        case POWER_ACTION_HIBERNATE:
            question = g_strdup_printf(_("Hibernate %s?"), host_name);
            break;
    }
    return question;
}

/** Returns the popover to its menu page, ready for next time. */
static void
show_menu_page(UiPower *power)
{
    gtk_stack_set_visible_child_name(GTK_STACK(power->stack), MENU_PAGE_NAME);
}

/** Closes the popover without doing anything. */
static void
on_confirm_cancel_clicked(G_GNUC_UNUSED GtkButton *button, gpointer user_data)
{
    UiPower *power = user_data;
    gtk_popover_popdown(GTK_POPOVER(power->popover));
}

/** Carries out the confirmed action, then closes the popover. */
static void
on_confirm_accept_clicked(G_GNUC_UNUSED GtkButton *button, gpointer user_data)
{
    UiPower *power = user_data;
    g_autoptr(GError) error = NULL;
    gtk_popover_popdown(GTK_POPOVER(power->popover));
    if (!tg_backend_power(power->backend, power->pending_action, &error)) {
        g_warning("Can't %s: %s", power_action_to_name(power->pending_action), error->message);
        g_autofree gchar *message = g_strdup_printf(_("That didn't work: %s"), error->message);
        power->failed(message, power->user_data);
    } else {
        g_message("Power: %s requested", power_action_to_name(power->pending_action));
    }
}

/** Swaps the menu for the confirmation of the clicked action, with Cancel focused. */
static void
on_action_button_clicked(GtkButton *button, gpointer user_data)
{
    UiPower *power = user_data;
    power->pending_action = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), ACTION_DATA_KEY));
    g_autofree gchar *question = dup_question(power->pending_action, power->host_name);
    gtk_label_set_text(GTK_LABEL(power->question_label), question);
    gtk_button_set_label(GTK_BUTTON(power->accept_button), action_label(power->pending_action));
    gtk_stack_set_visible_child_name(GTK_STACK(power->stack), CONFIRM_PAGE_NAME);
    gtk_widget_grab_focus(power->cancel_button);
}

/** Resets the popover to the menu whenever it closes. */
static void
on_popover_closed(G_GNUC_UNUSED GtkPopover *popover, gpointer user_data)
{
    show_menu_page(user_data);
}

/** Builds the confirmation page: the question, Cancel and the action. GTK owns the result. */
static GtkWidget *
build_confirm_page(UiPower *power)
{
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, CONFIRM_SPACING_PIXELS);
    gtk_container_set_border_width(GTK_CONTAINER(page), MENU_BORDER_PIXELS);
    power->question_label = gtk_label_new(NULL);
    gtk_style_context_add_class(gtk_widget_get_style_context(power->question_label),
                                "power-question");
    gtk_box_pack_start(GTK_BOX(page), power->question_label, FALSE, FALSE, 0);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, MENU_SPACING_PIXELS);
    gtk_box_set_homogeneous(GTK_BOX(buttons), TRUE);
    power->cancel_button = gtk_button_new_with_mnemonic(_("_Cancel"));
    g_signal_connect(power->cancel_button, "clicked", G_CALLBACK(on_confirm_cancel_clicked), power);
    gtk_box_pack_start(GTK_BOX(buttons), power->cancel_button, TRUE, TRUE, 0);
    power->accept_button = gtk_button_new_with_mnemonic("");
    gtk_style_context_add_class(gtk_widget_get_style_context(power->accept_button),
                                GTK_STYLE_CLASS_DESTRUCTIVE_ACTION);
    g_signal_connect(power->accept_button, "clicked", G_CALLBACK(on_confirm_accept_clicked), power);
    gtk_box_pack_start(GTK_BOX(buttons), power->accept_button, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(page), buttons, FALSE, FALSE, 0);
    return page;
}

/** Builds the menu: one button per allowed action. Sets has_actions. GTK owns the result. */
static GtkWidget *
build_menu(UiPower *power, GArray *power_actions, gboolean *has_actions)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, MENU_SPACING_PIXELS);
    gtk_container_set_border_width(GTK_CONTAINER(box), MENU_BORDER_PIXELS);
    *has_actions = FALSE;
    for (guint action_index = 0; action_index < power_actions->len; action_index++) {
        PowerAction action = g_array_index(power_actions, PowerAction, action_index);
        if (!tg_backend_can_power(power->backend, action)) {
            g_info("Power: %s isn't allowed, so it isn't in the menu",
                   power_action_to_name(action));
            continue;
        }
        GtkWidget *button = gtk_button_new_with_mnemonic(action_label(action));
        gtk_button_set_relief(GTK_BUTTON(button), GTK_RELIEF_NONE);
        g_object_set_data(G_OBJECT(button), ACTION_DATA_KEY, GINT_TO_POINTER(action));
        g_signal_connect(button, "clicked", G_CALLBACK(on_action_button_clicked), power);
        gtk_box_pack_start(GTK_BOX(box), button, FALSE, FALSE, 0);
        *has_actions = TRUE;
    }
    gtk_widget_show_all(box);
    return box;
}

/** Returns the power menu button, or NULL when no action is allowed. GTK owns the result. */
GtkWidget *
ui_power_button_new(TgBackend *backend, GArray *power_actions, const gchar *host_name,
                    UiPowerFailedFunc failed, gpointer user_data)
{
    g_return_val_if_fail(TG_IS_BACKEND(backend), NULL);
    g_return_val_if_fail(power_actions != NULL, NULL);
    g_return_val_if_fail(host_name != NULL, NULL);
    g_return_val_if_fail(failed != NULL, NULL);

    UiPower *power = g_new0(UiPower, 1);
    power->backend = g_object_ref(backend);
    power->host_name = g_strdup(host_name);
    power->failed = failed;
    power->user_data = user_data;
    power->menu_button = gtk_menu_button_new();

    gboolean has_actions = FALSE;
    GtkWidget *menu = build_menu(power, power_actions, &has_actions);
    GtkWidget *result = NULL;
    if (has_actions) {
        power->stack = gtk_stack_new();
        gtk_stack_set_transition_type(GTK_STACK(power->stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
        gtk_stack_add_named(GTK_STACK(power->stack), menu, MENU_PAGE_NAME);
        gtk_stack_add_named(GTK_STACK(power->stack), build_confirm_page(power), CONFIRM_PAGE_NAME);
        gtk_widget_show_all(power->stack);
        power->popover = gtk_popover_new(power->menu_button);
        gtk_container_add(GTK_CONTAINER(power->popover), power->stack);
        g_signal_connect(power->popover, "closed", G_CALLBACK(on_popover_closed), power);
        gtk_menu_button_set_popover(GTK_MENU_BUTTON(power->menu_button), power->popover);
        gtk_button_set_image(
            GTK_BUTTON(power->menu_button),
            gtk_image_new_from_icon_name(POWER_ICON_NAME, GTK_ICON_SIZE_LARGE_TOOLBAR));
        gtk_button_set_relief(GTK_BUTTON(power->menu_button), GTK_RELIEF_NONE);
        gtk_widget_set_tooltip_text(power->menu_button, _("Power"));
        atk_object_set_name(gtk_widget_get_accessible(power->menu_button), _("Power"));
        g_object_set_data_full(G_OBJECT(power->menu_button), POWER_DATA_KEY, power, ui_power_free);
        result = power->menu_button;
    } else {
        g_object_ref_sink(menu);
        g_object_unref(menu);
        g_object_ref_sink(power->menu_button);
        g_object_unref(power->menu_button);
        ui_power_free(power);
    }
    return result;
}
