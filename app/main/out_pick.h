// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
/* Which external output plays, the Bluetooth headset or the USB DAC (the dongle DAC): the last connected wins (the rule is pc_outpick.h).
 * Both arrive here on the LVGL task and the output changes through vol_out_switch (the safe order, each output its own volume). Pulling the DAC out pauses.
 * The Auracast broadcast (PC_VOUT_CAST, bt_svc_cast_tx.c) is not interrupted: while it holds the output a plug / unplug is only recorded, and when the broadcast
 * ends out_pick_cast_end() switches to what pc_outpick_now says (the DAC if it is still plugged, the jack otherwise). Shared with the simulator. */
#include <stdbool.h>
#include <stdint.h>
#include "audio_svc.h"

void out_pick_usb(bool present);                              /* LVGL task: the USB DAC was attached (true) or went (false) */
void out_pick_usb_post(bool present);                         /* usb_dac_event_fn (any task, the board's USB task): posts out_pick_usb to the LVGL task (ui_async) */
/* fix wave: the DAC refused to stream at any rate until it is unplugged (leaked transfers, the claim failed): APP usbdac refused rate=, then as a pull
 * (pause if it was the output, the next output plays). LVGL task; _post from any task (the dac task) */
void out_pick_usb_refused(uint32_t rate);
void out_pick_usb_refused_post(uint32_t rate);
/* LVGL task: the headset's stream started (on: fn = its sink, bda = its address) or stopped (linked: the headset is still connected, a suspend;
 * !linked: it went or headphones mode ends) (ui_hp_stream; the sim's simbt hp). A headset already in the order whose stream starts again or is
 * suspended while another output plays does not take the output (only a new connection does) */
void out_pick_bt(bool on, bool linked, const uint8_t bda[6], aud_sink_fn fn);
bool out_pick_is_bt(void);                                    /* any task: the headset is the current output (bt_remote.c: only then the absolute-volume hook) */
void out_pick_cast_end(void);                                 /* LVGL task: the broadcast gave the output back (ui_cast_sink(0); the sim's simbt cast 0) */
