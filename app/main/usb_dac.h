// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
/* USB DAC (the dongle DAC; app/main sources keep to characters the fonts already have, tools/gen/web_fontsets_gen.py) on the OTG port: our own USB Audio Class 2 host, playback only (IDF has no UAC host class driver).
 * Ported 2026-12-03 from uac_host.c of the sibling project NightStandNano (same owner, LGPL-2.1-or-later; its HID headset-key part left out).
 * The audio task hands it float blocks through usb_dac_sink (an aud_sink_fn) at the rate planned from usb_dac_rates (the source's own rate when the DAC takes it);
 * they go as S24 (a 24-bit alt, preferred) or S16 through a PSRAM ring to the ISO OUT stream.
 * Normal player boot only (app_main.c, before bt_svc_start); the USB drive / external modes are other boots and never start it.
 * The simulator's fake (sim/fake_usb_dac.c) implements this same header. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "pc/pc_lowrate.h"

typedef void (*usb_dac_event_fn)(bool present);      /* called on a USB task: only post (ui_async). true again while attached: its rates changed (usb_dac_rates: a rate it could not stream) */
esp_err_t usb_dac_start(usb_dac_event_fn on_change);  /* installs the USB host and its tasks; plug / unplug are handled inside */
bool usb_dac_present(void);                           /* a UAC2 device with a playback alt setting is attached */
void usb_dac_info_line(char *buf, size_t n);          /* "vid:pid product rates bits" for the console / diagnostics record ("-" when none) */
uint32_t usb_dac_max_rate(void);                      /* the highest rate of GET_RANGE that the endpoint carries; 48000 when the clock answered nothing */
/* The rates the attached DAC takes (GET_RANGE as a pc_dac_caps_t, ceiling usb_dac_max_rate) for audio_svc_set_sink: the audio task plans the USB DAC's pipeline with it.
 * The set stays valid after an unplug and one more attach (two sets used in turn). No answer from the clock: any rate up to 48k (today's sink). */
const pc_dac_caps_t *usb_dac_rates(void);
/* aud_sink_fn: float stereo (+-1.0 full scale, already volume-scaled) -> S24 (a 24-bit alt) or S16 with clipping into the PSRAM ring; when the ring is full it waits,
 * at most 30 ms, then drops the rest and counts it. Returns at once when no DAC is present. A new rate stops the stream, sets the clock, restarts. */
void usb_dac_sink(const float *lr, int frames, uint32_t rate);
void usb_dac_print(void);                             /* console "usbdac": APP usbdac present= rate= playing= xfers= bad= drops= hot= <info> | APP usbdac none reason=noaudio|noalt */
