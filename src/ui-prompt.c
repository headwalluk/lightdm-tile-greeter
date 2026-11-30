/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#include "ui-prompt.h"

#include <glib/gi18n.h>

#define PROMPT_SPACING_PIXELS 10
#define BUTTON_SPACING_PIXELS 8
#define MESSAGE_WIDTH_CHARS 36

struct _UiPrompt {
    UiPromptEvents events;
    gpointer user_data;

    GtkWidget *popover; /* held with our own reference, so it survives changing tiles */
    GtkWidget *title_label;
    GtkWidget *prompt_label;
    GtkWidget *entry;
    GtkWidget *message_label;
    GtkWidget *spinner;
    GtkWidget *login_button;
    gboolean is_open;
};

/** Hands the entry's text to the owner, then clears the entry at once. */
static void
submit(UiPrompt *prompt)
{
    if (gtk_widget_get_sensitive(prompt->entry)) {
        /* GTK keeps its own copy of the text until it is cleared: docs/development.md. */
        prompt->events.submit(gtk_entry_get_text(GTK_ENTRY(prompt->entry)), prompt->user_data);
        gtk_entry_set_text(GTK_ENTRY(prompt->entry), "");
    }
}

/** Submits when Enter is pressed in the entry. */
static void
on_entry_activate(G_GNUC_UNUSED GtkEntry *entry, gpointer user_data)
{
    submit(user_data);
}

/** Tells the owner the person is typing. */
static void
on_entry_changed(G_GNUC_UNUSED GtkEditable *editable, gpointer user_data)
{
    UiPrompt *prompt = user_data;
    prompt->events.typing(prompt->user_data);
}

/** Submits when Log in is clicked. */
static void
on_login_button_clicked(G_GNUC_UNUSED GtkButton *button, gpointer user_data)
{
    submit(user_data);
}

/** Asks the owner to cancel when Cancel is clicked. */
static void
on_cancel_button_clicked(G_GNUC_UNUSED GtkButton *button, gpointer user_data)
{
    UiPrompt *prompt = user_data;
    prompt->events.cancel(prompt->user_data);
}

/** Returns a label with style class_name. GTK owns it. */
static GtkWidget *
new_prompt_label(const gchar *class_name)
{
    GtkWidget *label = gtk_label_new(NULL);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0F);
    gtk_style_context_add_class(gtk_widget_get_style_context(label), class_name);
    return label;
}

/** Builds the row with the spinner, Cancel and Log in. GTK owns the result. */
static GtkWidget *
build_button_row(UiPrompt *prompt)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, BUTTON_SPACING_PIXELS);
    prompt->spinner = gtk_spinner_new();
    gtk_box_pack_start(GTK_BOX(row), prompt->spinner, FALSE, FALSE, 0);

    prompt->login_button = gtk_button_new_with_mnemonic(_("_Log in"));
    gtk_style_context_add_class(gtk_widget_get_style_context(prompt->login_button),
                                GTK_STYLE_CLASS_SUGGESTED_ACTION);
    g_signal_connect(prompt->login_button, "clicked", G_CALLBACK(on_login_button_clicked), prompt);
    gtk_box_pack_end(GTK_BOX(row), prompt->login_button, FALSE, FALSE, 0);

    GtkWidget *cancel_button = gtk_button_new_with_mnemonic(_("_Cancel"));
    g_signal_connect(cancel_button, "clicked", G_CALLBACK(on_cancel_button_clicked), prompt);
    gtk_box_pack_end(GTK_BOX(row), cancel_button, FALSE, FALSE, 0);
    return row;
}

/** Builds the popover's contents. GTK owns the result. */
static GtkWidget *
build_contents(UiPrompt *prompt)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, PROMPT_SPACING_PIXELS);
    gtk_style_context_add_class(gtk_widget_get_style_context(box), "prompt");

    prompt->title_label = new_prompt_label("prompt-title");
    gtk_box_pack_start(GTK_BOX(box), prompt->title_label, FALSE, FALSE, 0);

    prompt->prompt_label = new_prompt_label("prompt-text");
    gtk_box_pack_start(GTK_BOX(box), prompt->prompt_label, FALSE, FALSE, 0);

    prompt->entry = gtk_entry_new();
    gtk_style_context_add_class(gtk_widget_get_style_context(prompt->entry), "prompt-entry");
    g_signal_connect(prompt->entry, "activate", G_CALLBACK(on_entry_activate), prompt);
    g_signal_connect(prompt->entry, "changed", G_CALLBACK(on_entry_changed), prompt);
    gtk_box_pack_start(GTK_BOX(box), prompt->entry, FALSE, FALSE, 0);

    prompt->message_label = new_prompt_label("prompt-message");
    gtk_label_set_line_wrap(GTK_LABEL(prompt->message_label), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(prompt->message_label), MESSAGE_WIDTH_CHARS);
    gtk_box_pack_start(GTK_BOX(box), prompt->message_label, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(box), build_button_row(prompt), FALSE, FALSE, 0);
    gtk_widget_show_all(box);
    return box;
}

/** Returns a prompt, not yet shown. Caller owns the result. */
UiPrompt *
ui_prompt_new(const UiPromptEvents *events, gpointer user_data)
{
    g_return_val_if_fail(events != NULL, NULL);
    g_return_val_if_fail(events->submit != NULL && events->cancel != NULL && events->typing != NULL,
                         NULL);

    UiPrompt *prompt = g_new0(UiPrompt, 1);
    prompt->events = *events;
    prompt->user_data = user_data;
    prompt->popover = g_object_ref_sink(gtk_popover_new(NULL));
    gtk_popover_set_modal(GTK_POPOVER(prompt->popover), FALSE);
    gtk_popover_set_position(GTK_POPOVER(prompt->popover), GTK_POS_BOTTOM);
    gtk_container_add(GTK_CONTAINER(prompt->popover), build_contents(prompt));
    return prompt;
}

/** Destroys the popover and frees prompt; accepts NULL. */
void
ui_prompt_free(UiPrompt *prompt)
{
    if (prompt == NULL) {
        return;
    }
    gtk_widget_destroy(prompt->popover);
    g_clear_object(&prompt->popover);
    g_free(prompt);
}

/** Opens the prompt on tile_widget, titled title, waiting for PAM's first question. */
void
ui_prompt_open(UiPrompt *prompt, GtkWidget *tile_widget, const gchar *title)
{
    g_return_if_fail(prompt != NULL);
    g_return_if_fail(GTK_IS_WIDGET(tile_widget));

    gtk_popover_set_relative_to(GTK_POPOVER(prompt->popover), tile_widget);
    gtk_label_set_text(GTK_LABEL(prompt->title_label), title);
    gtk_widget_set_visible(prompt->prompt_label, FALSE);
    gtk_widget_set_visible(prompt->entry, FALSE);
    gtk_widget_set_visible(prompt->message_label, FALSE);
    gtk_widget_set_visible(prompt->login_button, FALSE);
    ui_prompt_set_waiting(prompt, TRUE);
    gtk_popover_popup(GTK_POPOVER(prompt->popover));
    prompt->is_open = TRUE;
}

/** Shows PAM's question: a password field when is_secret, else a text field. */
void
ui_prompt_ask(UiPrompt *prompt, const gchar *text, gboolean is_secret)
{
    g_return_if_fail(prompt != NULL);
    g_return_if_fail(text != NULL);

    GtkEntry *entry = GTK_ENTRY(prompt->entry);
    gtk_label_set_text(GTK_LABEL(prompt->prompt_label), text);
    gtk_widget_set_visible(prompt->prompt_label, TRUE);
    gtk_entry_set_text(entry, "");
    gtk_entry_set_visibility(entry, !is_secret);
    gtk_entry_set_input_purpose(entry, is_secret ? GTK_INPUT_PURPOSE_PASSWORD
                                                 : GTK_INPUT_PURPOSE_FREE_FORM);
    gtk_widget_set_visible(prompt->entry, TRUE);
    gtk_widget_set_visible(prompt->login_button, TRUE);
    ui_prompt_set_waiting(prompt, FALSE);
    gtk_widget_grab_focus(prompt->entry);
}

/** Shows a message from PAM or about the last attempt, in the error style when is_error. */
void
ui_prompt_show_message(UiPrompt *prompt, const gchar *text, gboolean is_error)
{
    g_return_if_fail(prompt != NULL);
    g_return_if_fail(text != NULL);

    GtkStyleContext *context = gtk_widget_get_style_context(prompt->message_label);
    if (is_error) {
        gtk_style_context_add_class(context, GTK_STYLE_CLASS_ERROR);
    } else {
        gtk_style_context_remove_class(context, GTK_STYLE_CLASS_ERROR);
    }
    gtk_label_set_text(GTK_LABEL(prompt->message_label), text);
    gtk_widget_set_visible(prompt->message_label, TRUE);
}

/** Shows the spinner and locks the entry while waiting for PAM, or undoes that. */
void
ui_prompt_set_waiting(UiPrompt *prompt, gboolean is_waiting)
{
    g_return_if_fail(prompt != NULL);

    gtk_widget_set_sensitive(prompt->entry, !is_waiting);
    gtk_widget_set_sensitive(prompt->login_button, !is_waiting);
    if (is_waiting) {
        gtk_spinner_start(GTK_SPINNER(prompt->spinner));
    } else {
        gtk_spinner_stop(GTK_SPINNER(prompt->spinner));
    }
}

/** Closes the prompt and clears anything typed. */
void
ui_prompt_close(UiPrompt *prompt)
{
    g_return_if_fail(prompt != NULL);

    gtk_entry_set_text(GTK_ENTRY(prompt->entry), "");
    gtk_popover_popdown(GTK_POPOVER(prompt->popover));
    prompt->is_open = FALSE;
}

/** Says whether the prompt is showing. */
gboolean
ui_prompt_is_open(const UiPrompt *prompt)
{
    g_return_val_if_fail(prompt != NULL, FALSE);

    return prompt->is_open;
}
