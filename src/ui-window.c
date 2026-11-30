/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#include "ui-window.h"

#include "login.h"
#include "ui-power.h"
#include "ui-prompt.h"
#include "ui-style.h"
#include "ui-tile.h"

#include <glib/gi18n.h>

#define DEMO_WINDOW_WIDTH_PIXELS 1280
#define DEMO_WINDOW_HEIGHT_PIXELS 800
#define TOP_BAR_SPACING_PIXELS 12
#define CLOCK_UPDATE_INTERVAL_SECONDS 1
#define NOTICE_DISPLAY_SECONDS 6
#define PROBLEM_SEPARATOR "\n"
#define WINDOW_DATA_KEY "ui-window"

/* The window's state, freed when the window is destroyed. */
typedef struct {
    const Config *config; /* borrowed: outlives the window */
    TgBackend *backend;
    Tiles *tiles;
    Login *login;
    UiPrompt *prompt;

    GtkWidget *window;
    GtkWidget *flow_box;
    GPtrArray *tile_widgets; /* of GtkFlowBoxChild, borrowed, in tiles->shown order */
    GtkWidget *last_chosen_widget;
    GtkWidget *clock_label;
    GtkWidget *notice_revealer;
    GtkWidget *notice_label;
    guint clock_source_id;
    guint notice_source_id;
    gulong user_changed_handler_id;
    gulong reset_handler_id;
} UiWindow;

/** Frees the window's state when GTK destroys the window. */
static void
on_window_destroy(G_GNUC_UNUSED GtkWidget *widget, gpointer user_data)
{
    UiWindow *self = user_data;
    g_clear_handle_id(&self->clock_source_id, g_source_remove);
    g_clear_handle_id(&self->notice_source_id, g_source_remove);
    g_clear_signal_handler(&self->user_changed_handler_id, self->backend);
    g_clear_signal_handler(&self->reset_handler_id, self->backend);
    g_clear_pointer(&self->login, login_free);
    g_clear_pointer(&self->prompt, ui_prompt_free);
    g_clear_pointer(&self->tile_widgets, g_ptr_array_unref);
    g_clear_pointer(&self->tiles, tiles_free);
    g_clear_object(&self->backend);
    g_free(self);
}

/** Hides the notice once it has been shown long enough. */
static gboolean
on_notice_timeout(gpointer user_data)
{
    UiWindow *self = user_data;
    self->notice_source_id = 0;
    gtk_revealer_set_reveal_child(GTK_REVEALER(self->notice_revealer), FALSE);
    return G_SOURCE_REMOVE;
}

/** Shows text in the notice at the foot of the screen for a few seconds. */
static void
show_notice(UiWindow *self, const gchar *text, gboolean is_error)
{
    GtkStyleContext *context = gtk_widget_get_style_context(self->notice_label);
    if (is_error) {
        gtk_style_context_add_class(context, GTK_STYLE_CLASS_ERROR);
    } else {
        gtk_style_context_remove_class(context, GTK_STYLE_CLASS_ERROR);
    }
    gtk_label_set_text(GTK_LABEL(self->notice_label), text);
    gtk_revealer_set_reveal_child(GTK_REVEALER(self->notice_revealer), TRUE);
    g_clear_handle_id(&self->notice_source_id, g_source_remove);
    self->notice_source_id = g_timeout_add_seconds(NOTICE_DISPLAY_SECONDS, on_notice_timeout, self);
}

/** Returns the widget of the tile being logged in to, or NULL. Owned by the grid. */
static GtkWidget *
find_chosen_widget(UiWindow *self)
{
    const gchar *tile_id = login_get_tile_id(self->login);
    GtkWidget *chosen = NULL;
    for (guint widget_index = 0; tile_id != NULL && widget_index < self->tile_widgets->len;
         widget_index++) {
        GtkWidget *candidate = g_ptr_array_index(self->tile_widgets, widget_index);
        if (g_strcmp0(ui_tile_get_tile(candidate)->id, tile_id) == 0) {
            chosen = candidate;
            break;
        }
    }
    return chosen;
}

/** Brings every tile's classes, spinner and sensitivity into line with the login state. */
static void
update_tiles(UiWindow *self)
{
    LoginState state = login_get_state(self->login);
    GtkWidget *chosen = find_chosen_widget(self);
    gboolean is_waiting = state == LOGIN_STATE_AUTHENTICATING || state == LOGIN_STATE_STARTING;
    for (guint widget_index = 0; widget_index < self->tile_widgets->len; widget_index++) {
        GtkWidget *tile_widget = g_ptr_array_index(self->tile_widgets, widget_index);
        gboolean is_chosen = tile_widget == chosen;
        ui_tile_set_class(tile_widget, UI_TILE_CLASS_CHOSEN, is_chosen);
        ui_tile_set_class(tile_widget, UI_TILE_CLASS_DIMMED, chosen != NULL && !is_chosen);
        ui_tile_set_busy(tile_widget, is_chosen && is_waiting && !ui_prompt_is_open(self->prompt));
        gtk_widget_set_sensitive(tile_widget, is_chosen || state != LOGIN_STATE_STARTING);
    }
}

/** Follows the login state: waiting, starting, or back to the grid. */
static void
on_login_state_changed(LoginState state, gpointer user_data)
{
    UiWindow *self = user_data;
    switch (state) {
        case LOGIN_STATE_IDLE:
            ui_prompt_close(self->prompt);
            if (self->last_chosen_widget != NULL) {
                gtk_widget_grab_focus(self->last_chosen_widget);
            }
            break;
        case LOGIN_STATE_AUTHENTICATING:
            ui_prompt_set_waiting(self->prompt, TRUE);
            break;
        case LOGIN_STATE_PROMPTING:
            /* on_login_show_prompt() shows the question. */
            break;
        case LOGIN_STATE_STARTING:
            ui_prompt_set_waiting(self->prompt, TRUE);
            if (self->last_chosen_widget != NULL) {
                ui_tile_set_class(self->last_chosen_widget, UI_TILE_CLASS_ERROR, FALSE);
            }
            break;
    }
    update_tiles(self);
}

/** Opens the prompt on the chosen tile if it isn't already open. */
static void
ensure_prompt_open(UiWindow *self)
{
    GtkWidget *chosen = find_chosen_widget(self);
    if (chosen != NULL && !ui_prompt_is_open(self->prompt)) {
        ui_prompt_open(self->prompt, chosen, ui_tile_get_tile(chosen)->label);
        update_tiles(self);
    }
}

/** Shows PAM's question on the chosen tile. */
static void
on_login_show_prompt(const gchar *text, gboolean is_secret, gpointer user_data)
{
    UiWindow *self = user_data;
    ensure_prompt_open(self);
    ui_prompt_ask(self->prompt, text, is_secret);
}

/** Shows a message on the chosen tile, or in the notice once back at the grid. */
static void
on_login_show_message(const gchar *text, gboolean is_error, gpointer user_data)
{
    UiWindow *self = user_data;
    if (is_error && self->last_chosen_widget != NULL) {
        ui_tile_set_class(self->last_chosen_widget, UI_TILE_CLASS_ERROR, TRUE);
    }
    if (login_get_state(self->login) == LOGIN_STATE_IDLE) {
        show_notice(self, text, is_error);
    } else {
        ensure_prompt_open(self);
        ui_prompt_show_message(self->prompt, text, is_error);
    }
}

/** In demo mode, says what would have started; LightDM ends the greeter otherwise. */
static void
on_login_session_started(const gchar *user_name, const gchar *session_key, gpointer user_data)
{
    UiWindow *self = user_data;
    if (self->config->is_demo) {
        g_autofree gchar *text =
            g_strdup_printf(_("Demo mode: this would start the %s session for %s."),
                            session_key == NULL ? _("default") : session_key, user_name);
        show_notice(self, text, FALSE);
    }
}

static const LoginEvents WINDOW_LOGIN_EVENTS = {
    on_login_state_changed,
    on_login_show_prompt,
    on_login_show_message,
    on_login_session_started,
};

/** Passes the prompt's answer to the login; the text is not kept. */
static void
on_prompt_submit(const gchar *response, gpointer user_data)
{
    UiWindow *self = user_data;
    g_autoptr(GError) error = NULL;
    if (!login_respond(self->login, response, &error)) {
        g_warning("Can't send the answer: %s", error->message);
        show_notice(self, _("Couldn't send that. Try again."), TRUE);
    }
}

/** Cancels the login from the prompt's Cancel button. */
static void
on_prompt_cancel(gpointer user_data)
{
    UiWindow *self = user_data;
    login_cancel(self->login);
}

/** Keeps the prompt from timing out while the person types. */
static void
on_prompt_typing(gpointer user_data)
{
    UiWindow *self = user_data;
    login_note_activity(self->login);
}

static const UiPromptEvents WINDOW_PROMPT_EVENTS = {
    on_prompt_submit,
    on_prompt_cancel,
    on_prompt_typing,
};

/** Starts logging in for the activated tile, or returns to its open prompt. */
static void
on_tile_activated(G_GNUC_UNUSED GtkFlowBox *flow_box, GtkFlowBoxChild *child, gpointer user_data)
{
    UiWindow *self = user_data;
    GtkWidget *tile_widget = GTK_WIDGET(child);
    const Tile *tile = ui_tile_get_tile(tile_widget);
    g_autoptr(GError) error = NULL;
    if (tile_widget == find_chosen_widget(self)) {
        /* Already logging in here. */
        ensure_prompt_open(self);
    } else {
        if (self->last_chosen_widget != NULL) {
            ui_tile_set_class(self->last_chosen_widget, UI_TILE_CLASS_ERROR, FALSE);
        }
        ui_prompt_close(self->prompt);
        self->last_chosen_widget = tile_widget;
        if (!login_choose(self->login, tile, &error)) {
            g_warning("Can't log in for tile %s: %s", tile->id, error->message);
            show_notice(self, _("Couldn't start logging in. Try again."), TRUE);
        }
    }
}

/** Returns the index of widget in tile_widgets, or -1. */
static gint
tile_widget_index(UiWindow *self, GtkWidget *widget)
{
    gint found_index = -1;
    for (guint widget_index = 0; widget_index < self->tile_widgets->len; widget_index++) {
        if (g_ptr_array_index(self->tile_widgets, widget_index) == widget) {
            found_index = (gint)widget_index;
            break;
        }
    }
    return found_index;
}

/** Moves focus to the next or previous tile; FALSE at either end so GTK moves on. */
static gboolean
focus_adjacent_tile(UiWindow *self, gint focused_index, gboolean is_forward)
{
    gint target_index = is_forward ? focused_index + 1 : focused_index - 1;
    gboolean is_moved = FALSE;
    if (target_index >= 0 && target_index < (gint)self->tile_widgets->len) {
        gtk_widget_grab_focus(g_ptr_array_index(self->tile_widgets, (guint)target_index));
        is_moved = TRUE;
    }
    return is_moved;
}

/** Focuses the next tile, after focused_index and wrapping, whose label starts with letter. */
static gboolean
focus_tile_by_letter(UiWindow *self, gint focused_index, gunichar letter)
{
    guint tile_count = self->tile_widgets->len;
    gunichar wanted = g_unichar_tolower(letter);
    gboolean is_found = FALSE;
    for (guint step = 1; step <= tile_count && !is_found; step++) {
        guint candidate_index = ((guint)(focused_index + 1) + step - 1) % tile_count;
        GtkWidget *candidate = g_ptr_array_index(self->tile_widgets, candidate_index);
        const gchar *label = ui_tile_get_tile(candidate)->label;
        if (g_unichar_tolower(g_utf8_get_char(label)) == wanted) {
            gtk_widget_grab_focus(candidate);
            is_found = TRUE;
        }
    }
    return is_found;
}

/** Handles Escape, Tab between tiles, and type-to-find on the grid. */
static gboolean
on_window_key_press(GtkWidget *widget, GdkEventKey *event, gpointer user_data)
{
    UiWindow *self = user_data;
    gint focused_index = tile_widget_index(self, gtk_window_get_focus(GTK_WINDOW(widget)));
    gunichar letter = gdk_keyval_to_unicode(event->keyval);
    gboolean is_modified = (event->state & (GDK_CONTROL_MASK | GDK_MOD1_MASK)) != 0;
    gboolean is_on_grid = focused_index >= 0 && !is_modified;
    gboolean is_tab = event->keyval == GDK_KEY_Tab || event->keyval == GDK_KEY_ISO_Left_Tab;
    gboolean is_handled = FALSE;
    if (event->keyval == GDK_KEY_Escape && login_get_state(self->login) != LOGIN_STATE_IDLE) {
        login_cancel(self->login);
        is_handled = TRUE;
    } else if (is_on_grid && is_tab) {
        is_handled = focus_adjacent_tile(self, focused_index, event->keyval == GDK_KEY_Tab);
    } else if (is_on_grid && g_unichar_isalnum(letter)) {
        is_handled = focus_tile_by_letter(self, focused_index, letter);
    } else {
        /* The prompt and top bar handle their own keys; GtkFlowBox handles arrows and Enter. */
    }
    return is_handled ? GDK_EVENT_STOP : GDK_EVENT_PROPAGATE;
}

/** Updates the running badge of each tile for user_name, or of every tile when it is NULL. */
static void
refresh_running_badges(UiWindow *self, const gchar *user_name)
{
    for (guint widget_index = 0; widget_index < self->tile_widgets->len; widget_index++) {
        GtkWidget *tile_widget = g_ptr_array_index(self->tile_widgets, widget_index);
        const Tile *tile = ui_tile_get_tile(tile_widget);
        if (user_name == NULL || g_strcmp0(tile->user_name, user_name) == 0) {
            ui_tile_set_running(tile_widget,
                                tg_backend_is_logged_in(self->backend, tile->user_name));
        }
    }
}

/** Refreshes the badges of a user who logged in or out. */
static void
on_backend_user_changed(G_GNUC_UNUSED TgBackend *backend, const gchar *user_name,
                        gpointer user_data)
{
    refresh_running_badges(user_data, user_name);
}

/** Refreshes every badge when LightDM brings the greeter back after a session. */
static void
on_backend_reset(G_GNUC_UNUSED TgBackend *backend, gpointer user_data)
{
    refresh_running_badges(user_data, NULL);
}

/** Logs where keyboard focus goes, for debugging keyboard navigation. */
static void
on_window_set_focus(G_GNUC_UNUSED GtkWindow *window, GtkWidget *widget,
                    G_GNUC_UNUSED gpointer user_data)
{
    g_debug("Focus: %s", widget == NULL ? "(none)" : G_OBJECT_TYPE_NAME(widget));
}

/** Shows the time in the configured format. */
static gboolean
update_clock(gpointer user_data)
{
    UiWindow *self = user_data;
    g_autoptr(GDateTime) now = g_date_time_new_now_local();
    g_autofree gchar *text = g_date_time_format(now, self->config->clock_format);
    if (text != NULL) {
        gtk_label_set_text(GTK_LABEL(self->clock_label), text);
    }
    return G_SOURCE_CONTINUE;
}

/** Shows a failed power action in the notice. */
static void
on_power_failed(const gchar *message, gpointer user_data)
{
    show_notice(user_data, message, TRUE);
}

/** Builds the top bar: hostname, clock and power menu. GTK owns the result. */
static GtkWidget *
build_top_bar(UiWindow *self)
{
    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, TOP_BAR_SPACING_PIXELS);
    gtk_style_context_add_class(gtk_widget_get_style_context(bar), "greeter-top-bar");
    const gchar *host_name = g_get_host_name();
    if (self->config->is_hostname_shown) {
        gtk_box_pack_start(GTK_BOX(bar), gtk_label_new(host_name), FALSE, FALSE, 0);
    }
    if (self->config->is_demo) {
        GtkWidget *badge = gtk_label_new(_("Demo mode"));
        gtk_style_context_add_class(gtk_widget_get_style_context(badge), "greeter-demo-badge");
        gtk_box_pack_start(GTK_BOX(bar), badge, FALSE, FALSE, 0);
    }
    if (*self->config->clock_format != '\0') {
        self->clock_label = gtk_label_new(NULL);
        gtk_style_context_add_class(gtk_widget_get_style_context(self->clock_label),
                                    "greeter-clock");
        gtk_box_set_center_widget(GTK_BOX(bar), self->clock_label);
        update_clock(self);
        self->clock_source_id =
            g_timeout_add_seconds(CLOCK_UPDATE_INTERVAL_SECONDS, update_clock, self);
    }
    GtkWidget *power_button = ui_power_button_new(self->backend, self->config->power_actions,
                                                  host_name, on_power_failed, self);
    if (power_button != NULL) {
        gtk_box_pack_end(GTK_BOX(bar), power_button, FALSE, FALSE, 0);
    }
    return bar;
}

/** Builds the collapsed list of problems, or NULL when there are none. GTK owns the result. */
static GtkWidget *
build_banner(GPtrArray *problems)
{
    GtkWidget *banner = NULL;
    if (problems->len > 0) {
        g_autofree gchar *title =
            g_strdup_printf(ngettext("⚠ %u problem with the configuration",
                                     "⚠ %u problems with the configuration", problems->len),
                            problems->len);
        banner = gtk_expander_new(title);
        gtk_style_context_add_class(gtk_widget_get_style_context(banner), "greeter-banner");
        g_ptr_array_add(problems, NULL);
        g_autofree gchar *details = g_strjoinv(PROBLEM_SEPARATOR, (gchar **)problems->pdata);
        g_ptr_array_remove_index(problems, problems->len - 1);
        GtkWidget *details_label = gtk_label_new(details);
        gtk_label_set_xalign(GTK_LABEL(details_label), 0.0F);
        gtk_label_set_line_wrap(GTK_LABEL(details_label), TRUE);
        gtk_label_set_selectable(GTK_LABEL(details_label), TRUE);
        /* Selectable labels take focus even while the expander is collapsed. */
        gtk_widget_set_can_focus(details_label, FALSE);
        gtk_container_add(GTK_CONTAINER(banner), details_label);
    }
    return banner;
}

/** Builds the grid of tiles, or a message when there are none. GTK owns the result. */
static GtkWidget *
build_grid(UiWindow *self)
{
    GPtrArray *shown = self->tiles->shown;
    GtkWidget *result = NULL;
    if (shown->len == 0) {
        result = gtk_label_new(_("There is nothing to log in to: no tiles could be shown and "
                                 "no users were found."));
        gtk_style_context_add_class(gtk_widget_get_style_context(result), "greeter-empty");
    } else {
        guint columns = tiles_choose_columns(self->config->columns, shown->len);
        self->flow_box = gtk_flow_box_new();
        GtkFlowBox *flow_box = GTK_FLOW_BOX(self->flow_box);
        gtk_flow_box_set_selection_mode(flow_box, GTK_SELECTION_NONE);
        gtk_flow_box_set_homogeneous(flow_box, TRUE);
        gtk_flow_box_set_activate_on_single_click(flow_box, TRUE);
        /* columns is the most per row; a narrow screen gets fewer rather than overflowing. */
        gtk_flow_box_set_min_children_per_line(flow_box, 1);
        gtk_flow_box_set_max_children_per_line(flow_box, columns);
        gtk_style_context_add_class(gtk_widget_get_style_context(self->flow_box), "greeter-grid");
        for (guint tile_index = 0; tile_index < shown->len; tile_index++) {
            const Tile *tile = g_ptr_array_index(shown, tile_index);
            gboolean is_running = tg_backend_is_logged_in(self->backend, tile->user_name);
            GtkWidget *tile_widget = ui_tile_new(tile, self->config->tile_size_pixels, is_running);
            gtk_container_add(GTK_CONTAINER(self->flow_box), tile_widget);
            g_ptr_array_add(self->tile_widgets, tile_widget);
        }
        g_signal_connect(self->flow_box, "child-activated", G_CALLBACK(on_tile_activated), self);
        result = self->flow_box;
    }
    gtk_widget_set_halign(result, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(result, GTK_ALIGN_CENTER);
    gtk_widget_set_vexpand(result, TRUE);
    return result;
}

/** Wraps grid so a screen too short for it scrolls rather than overflowing. GTK owns it. */
static GtkWidget *
build_scroller(GtkWidget *grid)
{
    GtkWidget *scroller = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroller), GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(scroller), grid);
    return scroller;
}

/** Builds the notice that appears at the foot of the screen. GTK owns the result. */
static GtkWidget *
build_notice(UiWindow *self)
{
    self->notice_label = gtk_label_new(NULL);
    gtk_label_set_line_wrap(GTK_LABEL(self->notice_label), TRUE);
    gtk_style_context_add_class(gtk_widget_get_style_context(self->notice_label), "greeter-notice");
    self->notice_revealer = gtk_revealer_new();
    gtk_revealer_set_transition_type(GTK_REVEALER(self->notice_revealer),
                                     GTK_REVEALER_TRANSITION_TYPE_SLIDE_UP);
    gtk_container_add(GTK_CONTAINER(self->notice_revealer), self->notice_label);
    gtk_widget_set_halign(self->notice_revealer, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(self->notice_revealer, GTK_ALIGN_END);
    return self->notice_revealer;
}

/** Sizes the window: a normal window in demo mode, else the whole primary monitor. */
static void
place_window(GtkWindow *window, gboolean is_demo)
{
    if (is_demo) {
        gtk_window_set_title(window, _("Tile Greeter (demo)"));
        gtk_window_set_default_size(window, DEMO_WINDOW_WIDTH_PIXELS, DEMO_WINDOW_HEIGHT_PIXELS);
    } else {
        GdkDisplay *display = gdk_display_get_default();
        GdkMonitor *monitor = gdk_display_get_primary_monitor(display);
        if (monitor == NULL) {
            monitor = gdk_display_get_monitor(display, 0);
        }
        GdkRectangle geometry = {0};
        gdk_monitor_get_geometry(monitor, &geometry);
        /* No window manager under LightDM: place and size the window directly. */
        gtk_window_set_decorated(window, FALSE);
        gtk_window_move(window, geometry.x, geometry.y);
        gtk_window_set_default_size(window, geometry.width, geometry.height);
        gtk_window_fullscreen(window);
    }
}

/** Sets the ordinary pointer on the root window, which is otherwise X's bare cross. */
static void
set_root_cursor(GdkDisplay *display)
{
    g_autoptr(GdkCursor) cursor = gdk_cursor_new_from_name(display, "default");
    if (cursor == NULL) {
        g_warning("The cursor theme has no default pointer");
    } else {
        gdk_window_set_cursor(gdk_get_default_root_window(), cursor);
    }
}

/** Builds and shows the greeter window. Takes ownership of tiles. GTK owns the result. */
GtkWidget *
ui_window_new(const Config *config, TgBackend *backend, Tiles *tiles, GPtrArray *problems)
{
    g_return_val_if_fail(config != NULL, NULL);
    g_return_val_if_fail(TG_IS_BACKEND(backend), NULL);
    g_return_val_if_fail(tiles != NULL, NULL);
    g_return_val_if_fail(problems != NULL, NULL);

    UiWindow *self = g_new0(UiWindow, 1);
    self->config = config;
    self->backend = g_object_ref(backend);
    self->tiles = tiles;
    self->tile_widgets = g_ptr_array_new();
    self->login = login_new(backend, config->prompt_timeout_seconds, &WINDOW_LOGIN_EVENTS, self);
    self->prompt = ui_prompt_new(&WINDOW_PROMPT_EVENTS, self);

    self->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_style_context_add_class(gtk_widget_get_style_context(self->window), UI_STYLE_WINDOW_CLASS);
    place_window(GTK_WINDOW(self->window), config->is_demo);
    g_signal_connect(self->window, "destroy", G_CALLBACK(on_window_destroy), self);
    g_signal_connect(self->window, "key-press-event", G_CALLBACK(on_window_key_press), self);
    g_signal_connect(self->window, "set-focus", G_CALLBACK(on_window_set_focus), NULL);

    GtkWidget *main_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_pack_start(GTK_BOX(main_box), build_top_bar(self), FALSE, FALSE, 0);
    GtkWidget *banner = build_banner(problems);
    if (banner != NULL) {
        gtk_box_pack_start(GTK_BOX(main_box), banner, FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(main_box), build_scroller(build_grid(self)), TRUE, TRUE, 0);

    GtkWidget *overlay = gtk_overlay_new();
    gtk_container_add(GTK_CONTAINER(overlay), main_box);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), build_notice(self));
    gtk_container_add(GTK_CONTAINER(self->window), overlay);
    self->user_changed_handler_id =
        g_signal_connect(backend, "user-changed", G_CALLBACK(on_backend_user_changed), self);
    self->reset_handler_id = g_signal_connect(backend, "reset", G_CALLBACK(on_backend_reset), self);
    g_object_set_data(G_OBJECT(self->window), WINDOW_DATA_KEY, self);

    gtk_widget_show_all(self->window);
    if (!config->is_demo) {
        set_root_cursor(gtk_widget_get_display(self->window));
    }
    gtk_window_present(GTK_WINDOW(self->window));
    if (self->tile_widgets->len > 0) {
        gtk_widget_grab_focus(g_ptr_array_index(self->tile_widgets, 0));
    }
    return self->window;
}

/** Makes the tiles usable, or not while the backend is still connecting. */
void
ui_window_set_ready(GtkWidget *window, gboolean is_ready)
{
    g_return_if_fail(GTK_IS_WINDOW(window));

    UiWindow *self = g_object_get_data(G_OBJECT(window), WINDOW_DATA_KEY);
    if (self->flow_box != NULL) {
        gtk_widget_set_sensitive(self->flow_box, is_ready);
    }
    /* Making the grid insensitive took focus off its tiles; give it back. */
    if (is_ready && gtk_window_get_focus(GTK_WINDOW(window)) == NULL &&
        self->tile_widgets->len > 0) {
        gtk_widget_grab_focus(g_ptr_array_index(self->tile_widgets, 0));
    }
}
