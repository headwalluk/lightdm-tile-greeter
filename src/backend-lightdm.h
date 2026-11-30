/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 Paul Faulkner */

#pragma once

#include "backend.h"

G_BEGIN_DECLS

#define TG_TYPE_LIGHTDM_BACKEND (tg_lightdm_backend_get_type())
G_DECLARE_FINAL_TYPE(TgLightdmBackend, tg_lightdm_backend, TG, LIGHTDM_BACKEND, TgBackend)

TgBackend *tg_lightdm_backend_new(void);
void tg_lightdm_backend_connect(TgLightdmBackend *self, GCancellable *cancellable,
                                GAsyncReadyCallback callback, gpointer user_data);
gboolean tg_lightdm_backend_connect_finish(TgLightdmBackend *self, GAsyncResult *result,
                                           GError **error) G_GNUC_WARN_UNUSED_RESULT;

G_END_DECLS
