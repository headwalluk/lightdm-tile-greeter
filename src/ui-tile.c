/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#include "ui-tile.h"

#include "ui-style.h"

#include <glib/gi18n.h>

#define TILE_DATA_KEY "tile"
#define SPINNER_DATA_KEY "tile-spinner"
#define RUNNING_DATA_KEY "tile-running"
#define GENERIC_ICON_NAME "avatar-default"
#define TILE_SPACING_PIXELS 6

/** Returns an image of icon (an absolute path or an icon name) at size_pixels. GTK owns it. */
static GtkWidget *
new_icon_image(const gchar *icon, gint size_pixels)
{
    GtkWidget *image = NULL;
    g_autoptr(GError) error = NULL;
    if (icon != NULL && g_path_is_absolute(icon)) {
        g_autoptr(GdkPixbuf) pixbuf =
            gdk_pixbuf_new_from_file_at_scale(icon, size_pixels, size_pixels, TRUE, &error);
        if (pixbuf == NULL) {
            g_warning("Can't load the icon %s: %s", icon, error->message);
        } else {
            image = gtk_image_new_from_pixbuf(pixbuf);
        }
    } else if (icon != NULL) {
        image = gtk_image_new_from_icon_name(icon, GTK_ICON_SIZE_DIALOG);
    } else {
        /* No icon configured: the generic one, below. */
    }
    if (image == NULL) {
        image = gtk_image_new_from_icon_name(GENERIC_ICON_NAME, GTK_ICON_SIZE_DIALOG);
    }
    gtk_image_set_pixel_size(GTK_IMAGE(image), size_pixels);
    return image;
}

/** Returns a centred, ellipsized label with style class_name. GTK owns it. */
static GtkWidget *
new_tile_label(const gchar *text, const gchar *class_name)
{
    GtkWidget *label = gtk_label_new(text);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    gtk_label_set_justify(GTK_LABEL(label), GTK_JUSTIFY_CENTER);
    gtk_style_context_add_class(gtk_widget_get_style_context(label), class_name);
    return label;
}

/** Returns a GtkFlowBoxChild showing tile. The child borrows tile, which must outlive it. */
GtkWidget *
ui_tile_new(const Tile *tile, guint tile_size_pixels, gboolean is_running)
{
    g_return_val_if_fail(tile != NULL, NULL);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, TILE_SPACING_PIXELS);
    gtk_style_context_add_class(gtk_widget_get_style_context(box), "tile-box");
    gtk_widget_set_valign(box, GTK_ALIGN_CENTER);
    gtk_box_pack_start(GTK_BOX(box),
                       new_icon_image(tile->icon, ui_style_icon_size_pixels(tile_size_pixels)),
                       FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), new_tile_label(tile->label, "tile-label"), FALSE, FALSE, 0);
    if (tile->description != NULL) {
        gtk_box_pack_start(GTK_BOX(box), new_tile_label(tile->description, "tile-description"),
                           FALSE, FALSE, 0);
    }
    /* The badge and spinner are always laid out and faded in, so the grid doesn't shift. */
    GtkWidget *running_label = new_tile_label(_("● Running"), "tile-running");
    gtk_box_pack_start(GTK_BOX(box), running_label, FALSE, FALSE, 0);
    GtkWidget *spinner = gtk_spinner_new();
    gtk_widget_set_opacity(spinner, 0.0);
    gtk_box_pack_start(GTK_BOX(box), spinner, FALSE, FALSE, 0);

    GtkWidget *child = gtk_flow_box_child_new();
    gtk_container_add(GTK_CONTAINER(child), box);
    GtkStyleContext *context = gtk_widget_get_style_context(child);
    gtk_style_context_add_class(context, "tile");
    atk_object_set_name(gtk_widget_get_accessible(child), tile->label);
    g_object_set_data(G_OBJECT(child), TILE_DATA_KEY, (gpointer)tile);
    g_object_set_data(G_OBJECT(child), SPINNER_DATA_KEY, spinner);
    g_object_set_data(G_OBJECT(child), RUNNING_DATA_KEY, running_label);
    ui_tile_set_running(child, is_running);
    return child;
}

/** Returns the tile a tile widget shows. Owned by the caller of ui_tile_new(). */
const Tile *
ui_tile_get_tile(GtkWidget *tile_widget)
{
    g_return_val_if_fail(GTK_IS_FLOW_BOX_CHILD(tile_widget), NULL);

    return g_object_get_data(G_OBJECT(tile_widget), TILE_DATA_KEY);
}

/** Adds or removes the style class class_name. */
void
ui_tile_set_class(GtkWidget *tile_widget, const gchar *class_name, gboolean is_set)
{
    g_return_if_fail(GTK_IS_FLOW_BOX_CHILD(tile_widget));

    GtkStyleContext *context = gtk_widget_get_style_context(tile_widget);
    if (is_set) {
        gtk_style_context_add_class(context, class_name);
    } else {
        gtk_style_context_remove_class(context, class_name);
    }
}

/** Shows or hides the tile's spinner. */
void
ui_tile_set_busy(GtkWidget *tile_widget, gboolean is_busy)
{
    g_return_if_fail(GTK_IS_FLOW_BOX_CHILD(tile_widget));

    GtkWidget *spinner = g_object_get_data(G_OBJECT(tile_widget), SPINNER_DATA_KEY);
    gtk_widget_set_opacity(spinner, is_busy ? 1.0 : 0.0);
    if (is_busy) {
        gtk_spinner_start(GTK_SPINNER(spinner));
    } else {
        gtk_spinner_stop(GTK_SPINNER(spinner));
    }
}

/** Shows or hides the badge saying the tile's user has a running session. */
void
ui_tile_set_running(GtkWidget *tile_widget, gboolean is_running)
{
    g_return_if_fail(GTK_IS_FLOW_BOX_CHILD(tile_widget));

    GtkWidget *running_label = g_object_get_data(G_OBJECT(tile_widget), RUNNING_DATA_KEY);
    gtk_widget_set_opacity(running_label, is_running ? 1.0 : 0.0);
    ui_tile_set_class(tile_widget, UI_TILE_CLASS_RUNNING, is_running);
}
