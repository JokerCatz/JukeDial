// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <stdbool.h>
#include <stdint.h>
/* The diagnostics record (setting 診斷記錄, cfg diag, off by default): for problems that only show on a user's own device, who then sends
 * /sdcard/_player/logs/diag.txt (the old half: diag.old.txt). Every line also goes to the serial port as "APP diag ...".
 * What goes in: the player's and the output's state, the FakePod's power chip registers (READ only), the headset's codec negotiation, a
 * summary of what the spectrum page was given and drew, the file name (never the path) of a local song. Never: Bluetooth addresses or device
 * names, a phone's titles or lyrics, Wi-Fi names or passwords. The card is written rarely (pc_diag_due); off: nothing is written at all. */
#define DIAG_FILE_MAX (256 * 1024)
void diag_start(int reset_reason);       /* boot, LVGL context, after the card and the fonts */
bool diag_on(void);                      /* any task */
void diag_set(bool on);                  /* LVGL task: the setting and the console */
void diag_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));   /* ANY task (handed to the LVGL task); nothing when off */
void diag_flush_now(void);               /* LVGL task: a deliberate restart or power-off: what is held goes to the card now */
void diag_print(void);                   /* console "diag": the state as it is now, then a write */

/* the spectrum page (LVGL task): every analysed frame, and the end of a stretch */
typedef struct {
    const char *kind;
    int var, zoom, w, h, floor_db;
} diag_view_t;
void diag_viz_frame(const diag_view_t *v, const float raw[64], const float *level, int x0, int y0, int x1, int y1);   /* raw: against -90 dB; level: the 64 bar heights drawn; x0..y1: the screen area asked to redraw (x1 < x0: none) */
void diag_viz_flush(const char *why);
