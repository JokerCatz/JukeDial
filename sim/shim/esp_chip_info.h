// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
/* esp_chip_info for the host (devinfo.c): a fixed ESP32-S31 v0.1, two cores (stable screenshots). */
#include <stdint.h>
typedef enum { CHIP_ESP32S31 = 32 } esp_chip_model_t;
typedef struct { esp_chip_model_t model; uint32_t features; uint16_t revision; uint8_t cores; } esp_chip_info_t;
static inline void esp_chip_info(esp_chip_info_t *o) { o->model = CHIP_ESP32S31; o->features = 0; o->revision = 1; o->cores = 2; }
