/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#pragma once

#include "backend.h"

G_BEGIN_DECLS

#define TG_TYPE_DEMO_BACKEND (tg_demo_backend_get_type())
G_DECLARE_DERIVABLE_TYPE(TgDemoBackend, tg_demo_backend, TG, DEMO_BACKEND, TgBackend)

/* Derivable so tests can replace the timers (docs/development.md). */
struct _TgDemoBackendClass {
    TgBackendClass parent_class;
};

/* The password the demo backend accepts. */
#define TG_DEMO_BACKEND_PASSWORD "demo"

TgBackend *tg_demo_backend_new(const gchar *const *user_names, const gchar *const *session_keys,
                               const gchar *const *no_password_user_names);
void tg_demo_backend_set_world(TgDemoBackend *self, const gchar *const *user_names,
                               const gchar *const *session_keys,
                               const gchar *const *no_password_user_names);

G_END_DECLS
