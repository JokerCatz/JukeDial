// SPDX-License-Identifier: LGPL-2.1-or-later
/* The ask of the normal mode when a computer is plugged in on the drive side (usb_mode.c's watch pushes it): a ring of three cells.
 * 進入 USB 模式: the first tap shows what the mix can do (the centre text, by the function mix kept in NVS), the second tap restarts into the mode;
 * 說明: the help page (HELP_USBMODE: what each function is, where the mix is changed); 關閉: leave. Kept out of usb_mode.c so the simulator builds it too. */
#include "screens.h"
#include "ui_help.h"
#include "ui_ring.h"
#include "usb_mode.h"
#include "pc/pc_extdesc.h"
#include "font.h"

static void pick(int idx)
{
    if (idx == 0) { usb_mode_request(); return; }
    if (idx == 1) { ui_help_open(&HELP_USBMODE); return; }
    ui_pop();
}
static void back(void) { ui_pop(); }

static void create(lv_obj_t *p, void *arg)
{
    (void)arg;
    const int c = usb_mode_combo();
    const char *labels[3] = { T(S_ENTER_USB_MODE) /* 進入 USB 模式 */, ui_help_label(), T(S_CLOSE) /* 關閉 */ };
    lv_obj_t *r = ui_ring_create(p, labels, 3, pick, back);
    ui_ring_set_system(r, 0);
    ui_ring_set_dialog(r);
    ui_ring_set_item_hint(r, 0, c == PC_EXTCOMBO_DRIVE ? T(S_USB_ASK_DRIVE) /* drive + keys */ : c == PC_EXTCOMBO_SOUND ? T(S_USB_ASK_SOUND) /* sound card + keys */ : T(S_USB_ASK_ALL) /* all three */);
    ui_ring_set_center_text(r, T(S_PLUGGED_IN_ON_THE_DRIVE_SIDE_SETTINGS) /* 電腦接在翻面那一面 （改設定請插另一面） */);
}

const ui_screen_t scr_usbask = { .name = "usb_ask", .create = create };
