// SPDX-License-Identifier: LGPL-2.1-or-later
/* The output arbitration between the Bluetooth headset and the USB DAC (out_pick.h). State: PSRAM only (EXT_RAM_BSS_ATTR, -msmall-data-limit=0), 0 B internal.
 * LVGL task, except out_pick_usb_post (it only posts).
 * Plugged at boot: the board's USB task reports the attach whenever enumeration ends; its ui_async waits for the display lock, which app_main holds until the
 * boot is done, then lv_async_call queues it on the running LVGL timer list, so an early attach is applied once the UI runs and is never lost. */
#include "out_pick.h"
#include <stdio.h>
#include <string.h>
#include "esp_attr.h"
#include "bt_remote.h"
#include "pc/pc_outpick.h"
#include "player_ctl.h"
#include "ui/ui.h"
#include "usb_dac.h"
#include "vol_out.h"

static EXT_RAM_BSS_ATTR pc_outpick_t s_pick;       /* the external outputs still connected, last connected last */
static EXT_RAM_BSS_ATTR uint8_t s_bda[6];          /* the headset's address and sink, while it is connected */
static EXT_RAM_BSS_ATTR aud_sink_fn s_bt_fn;
static EXT_RAM_BSS_ATTR bool s_bt_on;             /* fix wave: the headset's stream runs (a suspended headset stays in the order but has no stream) */

static const char *ext_name(pc_ext_t e) { return e == PC_EXT_USB ? "usb" : e == PC_EXT_BT ? "bt" : "own"; }

static bool has(pc_ext_t w) { for (int i = 0; i < s_pick.n; i++) if (s_pick.order[i] == w) return true; return false; }
bool out_pick_is_bt(void) { return vol_out_current() == PC_VOUT_BT; }

/* The headset's AVRCP absolute volume (bt_remote.c) makes every block that goes to a sink unity (pc_rv_block): the hook is cleared BEFORE the DAC
 * becomes the output, bt_remote sets it only while the headset is the output (out_pick_is_bt), and it is re-applied after the headset's sink is
 * stored again (bt_remote_output_back). The DAC's own last line: usb_dac_sink writes silence for a block audio_svc_block_hot reports (ruling 4b). */
static void apply(pc_ext_t e)
{
    if (e == PC_EXT_USB) {
        audio_svc_set_remote_volume(NULL);
        vol_out_switch(PC_VOUT_USB, NULL, usb_dac_sink, usb_dac_rates());   /* Task 4: its own rates (the native rate when the DAC takes it) */
    } else if (e == PC_EXT_BT && s_bt_on) {
        vol_out_switch(PC_VOUT_BT, s_bda, s_bt_fn, &pc_dac_caps_sink48);
        bt_remote_output_back();
    } else if (e == PC_EXT_BT) {                       /* fix wave (T3 deferred): a suspended headset has no stream: the jack until it starts again (out_pick_bt takes it then) */
        printf("APP outpick bt not streaming: own\n");
        vol_out_switch(PC_VOUT_WIRED, NULL, NULL, NULL);
    } else vol_out_switch(PC_VOUT_WIRED, NULL, NULL, NULL);  /* the jack (vol_out: its wired or speaker-mode value) */
}

void out_pick_usb(bool present)
{
    if (present && has(PC_EXT_USB)) {                  /* Task 4 fix 1: still attached (a new attach always follows its gone): its rates changed. Playing: hand the new set (re-plan); otherwise the next apply hands it */
        printf("APP outpick usb rates max=%lu now=%s\n", (unsigned long)usb_dac_rates()->max, ext_name(pc_outpick_now(&s_pick)));
        if (vol_out_current() == PC_VOUT_USB) apply(PC_EXT_USB);
        return;
    }
    const bool cast = vol_out_current() == PC_VOUT_CAST;
    const pc_ext_t e = pc_outpick_event(&s_pick, PC_EXT_USB, present);
    printf("APP outpick usb=%d now=%s%s\n", present, ext_name(e), cast ? " kept=cast" : "");
    if (cast) return;                                  /* the broadcast keeps the output; out_pick_cast_end applies what is recorded */
    if (pc_outpick_pause(PC_EXT_USB, present, vol_out_current() == PC_VOUT_USB)) audio_svc_pause(true);   /* pulled out while it played: pause first, then the next output (even the headset); an idle DAC pauses nothing */
    apply(e);
    player_ctl_changed();                              /* as ui_hp_stream / ui_cast_sink do after their switch */
}

static void usb_async(void *arg) { out_pick_usb(arg != NULL); }
void out_pick_usb_post(bool present) { ui_async(usb_async, present ? (void *)1 : NULL); }

/* fix wave: the DAC cannot stream at all until it is unplugged (usb_dac.c s_stuck): handled as a pull (pause if it played, the next output); a replug brings it back */
void out_pick_usb_refused(uint32_t rate)
{
    printf("APP usbdac refused rate=%lu\n", (unsigned long)rate);
    if (has(PC_EXT_USB)) out_pick_usb(false);
}
static void refused_async(void *arg) { out_pick_usb_refused((uint32_t)(uintptr_t)arg); }
void out_pick_usb_refused_post(uint32_t rate) { ui_async(refused_async, (void *)(uintptr_t)rate); }

void out_pick_bt(bool on, bool linked, const uint8_t bda[6], aud_sink_fn fn)
{
    if (on) { memcpy(s_bda, bda, 6); s_bt_fn = fn; }
    s_bt_on = on;
    /* ruling 5: only a new connection takes over. The stream of a headset already in the list that stops while still linked (a suspend), or starts
     * again, while another output plays, changes nothing: it keeps its place in the order. Fix wave: a restart while the headset is first in the order
     * (the jack stood in for it while it was suspended) takes the output */
    if (has(PC_EXT_BT) && !out_pick_is_bt() && (on || linked) && !(on && pc_outpick_now(&s_pick) == PC_EXT_BT)) {
        printf("APP outpick bt=%d now=%s kept=%s\n", on, ext_name(pc_outpick_now(&s_pick)), on ? "restart" : "suspend");
        return;
    }
    const pc_ext_t e = pc_outpick_event(&s_pick, PC_EXT_BT, on);
    const bool cast = vol_out_current() == PC_VOUT_CAST;
    printf("APP outpick bt=%d now=%s%s\n", on, ext_name(e), cast ? " kept=cast" : "");
    if (!cast) apply(e);                               /* (the headset and the broadcast are different modes; a late stop of the headset never takes the broadcast's output) */
}

void out_pick_cast_end(void)
{
    const pc_ext_t e = pc_outpick_now(&s_pick);
    printf("APP outpick cast end now=%s\n", ext_name(e));
    apply(e);
}
