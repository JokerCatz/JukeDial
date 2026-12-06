// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <stdbool.h>
#include "bsp/bsp_geom.h"
#include "cfg.h"
#include "pc/pc_pwrpol.h"
/* The round board's deep sleep. It has no PMU to cut the power (BSP_HAS_PMU = 0), so "off" is a deep sleep: the chip sleeps, the knob (GPIO6 / GPIO7, RTC pins,
 * EXT1 wake, any low) wakes it, and the wake is a normal boot (the place was saved before). The same setting and the same decision as the FakePod's auto power-off (pc_apo_tick,
 * cfg "autooff": off / 10 / 30 / 60 min); it runs only on battery with nothing plugged in (no USB serial, no OTG device, no external power), so the USB serial is not there to lose.
 * FakePod: BSP_HAS_DEEPSLEEP is 0 (it powers off through the PMU, power_pol.c). */
#ifndef BSP_HAS_DEEPSLEEP
#define BSP_HAS_DEEPSLEEP 0
#endif
static inline bool deep_sleep_available(void) { return BSP_HAS_DEEPSLEEP != 0; }
void deep_sleep_policy_start(void);          /* LVGL lock held, after ui_start: the once-a-second idle check (nothing on a board without it) */
void deep_sleep_now(const char *msg);        /* LVGL task or console: the place saved, playback stopped, the card unmounted, the screen off, then the sleep; msg may be NULL (no page) */
