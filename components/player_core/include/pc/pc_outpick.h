// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
/* Which external output plays: the last one connected wins. Pure: no I/O.
 * The external outputs are Bluetooth headphones and the USB DAC; with neither, the device's own output plays (the jack, or the jack in
 * speaker mode). When the playing one goes, the one still connected takes over. */
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef enum { PC_EXT_NONE, PC_EXT_BT, PC_EXT_USB } pc_ext_t;          /* NONE: the device's own output */
typedef struct { uint8_t order[2]; uint8_t n; } pc_outpick_t;          /* the external outputs still connected, the last connected at order[n-1]; zero-initialised = none */

/* `who` connected (present) or went (!present); returns the output to use now. A repeated arrival moves it to the end; a leave of one
 * not in the list changes nothing */
pc_ext_t pc_outpick_event(pc_outpick_t *s, pc_ext_t who, bool present);
pc_ext_t pc_outpick_now(const pc_outpick_t *s);
/* true: this event pauses playback (the USB DAC pulled out while it was the output: current; an idle DAC pulled out pauses nothing, USB DAC fix wave) */
bool pc_outpick_pause(pc_ext_t who, bool present, bool current);

#ifdef __cplusplus
}
#endif
