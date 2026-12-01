// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
typedef struct { char version[32]; } esp_app_desc_t;
static inline const esp_app_desc_t *esp_app_get_description(void) { static const esp_app_desc_t d = { "sim" }; return &d; }
