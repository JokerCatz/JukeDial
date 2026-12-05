// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
/* The default flash chip for the host (devinfo.c reads its size): the boards' 16 MB, fixed. */
#include <stdint.h>
typedef struct esp_flash_t { uint32_t size; } esp_flash_t;
static esp_flash_t sim_flash_chip = { 16u << 20 };
static esp_flash_t *const esp_flash_default_chip = &sim_flash_chip;
