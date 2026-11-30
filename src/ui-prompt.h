/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#pragma once

#include <gtk/gtk.h>

G_BEGIN_DECLS

/* What the prompt asks of its owner. submit's response must not be kept. */
typedef struct {
    void (*submit)(const gchar *response, gpointer user_data);
    void (*cancel)(gpointer user_data);
    void (*typing)(gpointer user_data);
} UiPromptEvents;

typedef struct _UiPrompt UiPrompt;

UiPrompt *ui_prompt_new(const UiPromptEvents *events, gpointer user_data) G_GNUC_WARN_UNUSED_RESULT;
void ui_prompt_free(UiPrompt *prompt);

void ui_prompt_open(UiPrompt *prompt, GtkWidget *tile_widget, const gchar *title);
void ui_prompt_ask(UiPrompt *prompt, const gchar *text, gboolean is_secret);
void ui_prompt_show_message(UiPrompt *prompt, const gchar *text, gboolean is_error);
void ui_prompt_set_waiting(UiPrompt *prompt, gboolean is_waiting);
void ui_prompt_close(UiPrompt *prompt);
gboolean ui_prompt_is_open(const UiPrompt *prompt);

G_DEFINE_AUTOPTR_CLEANUP_FUNC(UiPrompt, ui_prompt_free)

G_END_DECLS
