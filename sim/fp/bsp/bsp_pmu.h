// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
/* the square simulator has no power chip: every read fails (the diagnostics record then says usb=-1 and "--" for the registers) */
#include "esp_err.h"
#include "pc/pc_axp2101.h"
static inline esp_err_t bsp_pmu_read(uint8_t reg, uint8_t *v) { (void)reg; (void)v; return ESP_FAIL; }
static inline esp_err_t bsp_pmu_battery(pc_axp_t *out) { (void)out; return ESP_FAIL; }
#include <stdbool.h>
static inline bool bsp_pmu_present(void) { return true; }   /* the device info page's 電源晶片 row: the fake power service stands in for the chip (bsp_keys.h on the board) */
