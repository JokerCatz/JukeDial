// SPDX-License-Identifier: LGPL-2.1-or-later
/* Fakes the USB DAC (小尾巴, app/main/usb_dac.h) in the player boot: no USB, no audio. Console (sim_cmd.c, player boot only; the drive mode keeps its own simusb):
 * "simusb plug" = a CX31993-like DAC (06cb:1594) that takes the CX31993's rates up to 48k, 16 bit (the plan as before Task 4); "simusb plug rate=<hz>" = the same DAC
 * with its rates up to <hz> (8/16/32/44.1/48/96/192/384 kHz, the CX31993's list, capped) and a 24-bit alt (USB DAC plan Task 4: usb_dac_rates, the native rate plays);
 * "simusb plug nodac" = a device with no audio class; "simusb failrate <hz>" = the board's dac task could not stream that rate (Task 4 fix 1: no internal heap for the
 * ISO buffers): the same reaction as usb_dac.c do_play, the other set with a ceiling below it and on_change(true) (out_pick re-hands the rates, the audio task re-plans);
 * "simusb plug only=<hz>" (fix wave) = a DAC that takes that one rate only (a 48k-only dongle: the plan converts through the LOWRATE stage);
 * "simusb plug fs" (fix wave) = a full-speed DAC: not played (APP usbdac none reason=speed, no switch);
 * "simusb unplug" = it goes. SIM_STATE usb=dac: a DAC is plugged before boot (its attach reported from usb_dac_start, as early as the board can see it). The event callback is called as the board's dac task does (attach of a DAC: true, unplug of a DAC: false).
 * usb_dac_sink only counts the frames it was handed (shown as xfers=, one per block) while a DAC is present. */
#include <stdio.h>
#include <string.h>
#include "usb_dac.h"
#include "sim.h"

static usb_dac_event_fn s_on_change;
static bool s_dev, s_dac, s_fs;
static uint32_t s_only[1];
static uint32_t s_rate, s_blocks, s_frames;
static const uint32_t CX_RATES[] = { 8000, 16000, 32000, 44100, 48000, 96000, 192000, 384000 };   /* the CX31993's GET_RANGE (single rates) */
static pc_dac_caps_t s_caps2[2] = { { 0, 0, CX_RATES, sizeof CX_RATES / sizeof *CX_RATES, 48000, 0, 0 }, { 0, 0, CX_RATES, sizeof CX_RATES / sizeof *CX_RATES, 48000, 0, 0 } };
static int s_cur, s_bits = 16;
#define s_caps (s_caps2[s_cur])
static void set_cap(uint32_t cap) { s_cur ^= 1; s_caps.list = CX_RATES; s_caps.n = sizeof CX_RATES / sizeof *CX_RATES; s_caps.max = cap; s_bits = cap > 48000 ? 24 : 16; }   /* as the board: each attach fills the other set */

esp_err_t usb_dac_start(usb_dac_event_fn on_change)
{
    s_on_change = on_change;
    if (!strcmp(sim_state_str("usb", ""), "dac")) {
        s_dev = s_dac = true;
        set_cap(48000);
        char info[96];
        usb_dac_info_line(info, sizeof info);
        printf("APP usbdac attach dac=1 %s\n", info);
        if (s_on_change) s_on_change(true);
    }
    return ESP_OK;
}
bool usb_dac_present(void) { return s_dev && s_dac && !s_fs; }
uint32_t usb_dac_max_rate(void) { return usb_dac_present() ? s_caps.max : 48000; }
const pc_dac_caps_t *usb_dac_rates(void) { return &s_caps; }
void usb_dac_info_line(char *buf, size_t n)
{
    if (!s_dev) snprintf(buf, n, "-");
    else if (s_fs) snprintf(buf, n, "1234:5678 fs audio 8000-48000 16bit");
    else if (s_dac) snprintf(buf, n, "06cb:1594 hifi audio 8000-%lu %dbit", (unsigned long)s_caps.max, s_bits);
    else snprintf(buf, n, "046d:c52b USB Receiver ? 0bit");
}
void usb_dac_sink(const float *lr, int frames, uint32_t rate)
{
    (void)lr;
    if (!usb_dac_present() || frames <= 0) return;
    s_rate = rate; s_blocks++; s_frames += (uint32_t)frames;
}
void usb_dac_status(usb_dac_status_t *o)
{
    memset(o, 0, sizeof *o);
    o->state = !s_dev ? USB_DAC_NONE : s_fs ? USB_DAC_SPEED : s_dac ? USB_DAC_OK : USB_DAC_NOAUDIO;
    if (!s_dev) return;
    snprintf(o->product, sizeof o->product, "%s", s_fs ? "fs audio" : s_dac ? "hifi audio" : "USB Receiver");
    o->vid = s_fs ? 0x1234 : s_dac ? 0x06cb : 0x046d; o->pid = s_fs ? 0x5678 : s_dac ? 0x1594 : 0xc52b;
    if (s_dac && !s_fs) { o->bits = (uint8_t)s_bits; o->rate_min = 8000; o->rate_max = s_caps.max; }
}
static int s_rescans;
void usb_dac_rescan(void) { s_rescans++; printf("APP usbdac rescan devices=%d\n", s_dev ? 1 : 0); }
void usb_dac_print(void)
{
    if (s_dev && !s_dac) { printf("APP usbdac none reason=noaudio\n"); return; }
    if (s_dev && s_fs) { printf("APP usbdac none reason=speed\n"); return; }
    char info[96];
    usb_dac_info_line(info, sizeof info);
    printf("APP usbdac present=%d rate=%lu playing=%d xfers=%lu bad=0 drops=0 hot=0 %s\n", usb_dac_present(), (unsigned long)(usb_dac_present() ? s_rate : 0),
           usb_dac_present() && s_blocks > 0, (unsigned long)s_blocks, info);
}

bool fake_usb_dac_cmd(const char *a)
{
    bool was = usb_dac_present();
    unsigned long cap = 48000, failed = 0;
    if (sscanf(a, "failrate %lu", &failed) == 1) {   /* the board's do_play reaction (usb_dac.c): only a hi-res rate the set offers */
        if (!usb_dac_present() || failed <= 48000 || failed > s_caps.max) return false;
        const int bits = s_bits;
        set_cap((uint32_t)failed - 1);
        s_bits = bits;
        printf("APP usbdac play rate=%lu rc=ESP_ERR_NO_MEM\nAPP usbdac ceiling=%lu after rate=%lu rc=ESP_ERR_NO_MEM\n", failed, (unsigned long)s_caps.max, failed);
        if (s_on_change) s_on_change(true);
        return true;
    }
    unsigned long only = 0;
    const bool with_rate = sscanf(a, "plug rate=%lu", &cap) == 1, with_only = sscanf(a, "plug only=%lu", &only) == 1;
    if (with_rate && (cap < 8000 || cap > 384000)) return false;
    if (with_only && (only < 8000 || only > 384000)) return false;
    if (!strcmp(a, "plug") || !strcmp(a, "plug nodac") || !strcmp(a, "plug fs") || with_rate || with_only) {
        s_dev = true; s_dac = strcmp(a, "plug nodac") != 0; s_fs = !strcmp(a, "plug fs");
        set_cap(with_only ? (uint32_t)only : (uint32_t)cap); s_rate = 0; s_blocks = s_frames = 0;
        if (with_only) { s_only[0] = (uint32_t)only; s_caps.list = s_only; s_caps.n = 1; }
    }
    else if (!strcmp(a, "unplug")) { s_dev = s_dac = s_fs = false; s_rate = 0; }
    else return false;
    char info[96];
    usb_dac_info_line(info, sizeof info);
    if (s_fs) printf("APP usbdac attach dac=0 %s\nAPP usbdac none reason=speed speed=1 interval=1\n", info);
    else if (s_dev) printf("APP usbdac attach dac=%d %s\n", s_dac, info); else printf("APP usbdac gone\n");
    if (was != usb_dac_present() && s_on_change) s_on_change(usb_dac_present());
    return true;
}
