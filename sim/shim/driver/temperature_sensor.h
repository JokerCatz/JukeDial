// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
/* The chip temperature sensor for the host (devinfo.c, used when DEVINFO_TEMP is 1): always 41.5 °C (stable screenshots). */
#include "esp_err.h"
typedef struct { int range_min, range_max; } temperature_sensor_config_t;
typedef struct sim_tsens *temperature_sensor_handle_t;
#define TEMPERATURE_SENSOR_CONFIG_DEFAULT(min, max) { .range_min = (min), .range_max = (max) }
static inline esp_err_t temperature_sensor_install(const temperature_sensor_config_t *c, temperature_sensor_handle_t *h) { (void)c; static int one; *h = (temperature_sensor_handle_t)(void *)&one; return ESP_OK; }
static inline esp_err_t temperature_sensor_enable(temperature_sensor_handle_t h) { (void)h; return ESP_OK; }
static inline esp_err_t temperature_sensor_disable(temperature_sensor_handle_t h) { (void)h; return ESP_OK; }
static inline esp_err_t temperature_sensor_get_celsius(temperature_sensor_handle_t h, float *c) { (void)h; *c = 41.5f; return ESP_OK; }
