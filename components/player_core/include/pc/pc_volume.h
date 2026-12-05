// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#ifdef __cplusplus
extern "C" {
#endif

/* Software volume 0..100, -60 dB..0 dB curve (spec 5.5). The change per knob detent is the setting vol_step
 * (1..5, default 1; 2 per detent was a coarse jump on Bluetooth headphones). */
#define PC_VOL_DEFAULT 40
#define PC_VOL_STEP_DEFAULT 1
#define PC_VOL_STEP_MIN 1
#define PC_VOL_STEP_MAX 5

int   pc_volume_step_size(int setting);                        /* vol_step as read: anything outside 1..5 comes to the nearest end */
int   pc_volume_step(int vol, int detents, int max, int step); /* vol + step * detents within [0, max]; step through pc_volume_step_size */
float pc_volume_gain(int vol);   /* 0 -> silence */

#ifdef __cplusplus
}
#endif
