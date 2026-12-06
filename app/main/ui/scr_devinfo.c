// SPDX-License-Identifier: LGPL-2.1-or-later
/* 裝置資訊頁 / Device info (plan 2026-12-06-device-info, Task 3): one read-only scrolling list of what the hardware is and does now, in the spec's
 * groups (this device, battery and power, screen, sound output, headphones (FakePod), Bluetooth, Wi-Fi, memory card, memory, storage, system, sensors).
 * Raw values only: no verdict words, only unit conversion, and the one formatter of each kind (pc_fmt_size, pc_fmt_ohm_x8).
 * Every note exists from the start and its text changes in place (a line the state does not have now is hidden, not removed); the reader is devinfo.h:
 * the static part once, the cheap part every 2 s, the expensive part (card free space, RTC) off the LVGL task at the open and every 10 s.
 * The headphone row takes two taps (ui_arm_tap) and measures through hp_meas; its result stays on this page only. Leaving the page: the timer goes
 * with the page, the background read and the measurement are cancelled for this page (their results are dropped, no object is touched).
 * Rows of things that can be set are notes here (read-only); the card group has the one row that opens Card diagnostics. Composed of shared pieces only. */
#include <stdio.h>
#include <string.h>
#include "esp_attr.h"
#include "audio_svc.h"
#include "devinfo.h"
#include "font.h"
#include "hp_meas.h"
#include "i18n.h"
#include "pc/pc_devinfo.h"
#include "pc/pc_outstat.h"
#include "pc/pc_size.h"
#include "screens.h"
#include "ui.h"
#include "ui_help.h"
#include "ui_kit.h"
#include "ui_theme.h"
#include "usb_dac.h"

enum {
    L_BOARD, L_FW, L_PACK, L_CHIP,
    L_BATT, L_VOLT, L_SRC, L_PMU,
    L_RES, L_BRIGHT, L_ROT,
    L_OUT, L_VOL, L_PLAY, L_DRIVE, L_DAC,
    L_USB, L_HP,
    L_BT_MODE, L_BT_STATUS, L_BT_CODEC, L_BT_LIVE, L_BT_BEST, L_BT_ACT, L_CAST,
    L_WIFI, L_RSSI, L_IP,
    L_CAP, L_FREE, L_FS, L_CLK, L_LIB,
    L_INT, L_PSRAM,
    L_FLASH, L_APP, L_FONTS, L_NVS,
    L_UP, L_CPU, L_RTC,
    L_IMU, L_TOUCH, L_HAPTIC, L_MIC,
    L_N
};
#define EXP_EVERY 5                                  /* the expensive read every 5th 2 s tick: 10 s */
enum { HP_IDLE, HP_RUN, HP_OTHER, HP_DONE };         /* OTHER: a measurement this page did not start (an earlier visit's) is still running */

/* PSRAM (no internal RAM): the page's objects and its copy of the readers' values, cleared when the page goes (nothing is kept) */
EXT_RAM_BSS_ATTR static lv_obj_t *s_list, *s_l[L_N], *s_hp_row, *s_card_row, *s_usb_row;
EXT_RAM_BSS_ATTR static devinfo_static_t s_st;
EXT_RAM_BSS_ATTR static devinfo_cheap_t s_ch;
EXT_RAM_BSS_ATTR static devinfo_exp_t s_ex;
EXT_RAM_BSS_ATTR static bool s_ex_have, s_ex_due;
EXT_RAM_BSS_ATTR static uint8_t s_ticks, s_hp;
EXT_RAM_BSS_ATTR static char s_hp_text[192];
EXT_RAM_BSS_ATTR static char s_ctx;                                 /* this page's ctx for the two background services (its address only) */

static void set_line(int k, const char *text)        /* only a changed text is set; an empty text hides the line (the state has no such value now) */
{
    lv_obj_t *l = s_l[k];
    if (!l) return;
    const bool hide = !text || !*text;
    if (hide != lv_obj_has_flag(l, LV_OBJ_FLAG_HIDDEN)) { if (hide) lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(l, LV_OBJ_FLAG_HIDDEN); }
    if (!hide && strcmp(lv_label_get_text(l), text)) lv_label_set_text(l, text);
}

static void line_f(int k, const char *fmt, const char *v)   /* "label: value" from a one-%s format */
{
    char b[DI_LINE + 64];
    snprintf(b, sizeof b, fmt, v);
    set_line(k, b);
}

static const char *hw_text(devinfo_hw_t h)
{
    return h == DI_HW_OK ? T(S_DI_HW_OK) /* 有回應 */ : h == DI_HW_UNPROBED ? T(S_DI_HW_UNPROBED) /* 還沒啟動過 */ : T(S_DI_HW_FAIL) /* 沒有回應 */;
}

static void mhz_of_khz(char *b, size_t n, uint32_t khz)   /* kHz -> MHz, one decimal only when it is not whole */
{
    if (khz % 1000) snprintf(b, n, "%u.%u MHz", (unsigned)(khz / 1000), (unsigned)(khz % 1000 / 100));
    else snprintf(b, n, "%u MHz", (unsigned)(khz / 1000));
}

/* ---- once per open ---- */
static void fill_static(void)
{
    char b[96], x[24], y[24];
    line_f(L_BOARD, T(S_DI_BOARD) /* 型號：%s */, s_st.board);
    line_f(L_FW, T(S_DI_FW) /* 韌體：%s */, s_st.fw);
    line_f(L_PACK, T(S_DI_PACK) /* 內容包：%s */, s_st.pack[0] ? s_st.pack : T(S_DI_NONE) /* 沒有 */);
    snprintf(b, sizeof b, T(S_DI_CHIP) /* 晶片：%s v%u.%u，%u 核 */, s_st.chip, (unsigned)(s_st.chip_rev / 100), (unsigned)(s_st.chip_rev % 100), (unsigned)s_st.cores);
    set_line(L_CHIP, b);
    if (s_st.pmu != DI_HW_NONE) {
        if (s_st.pmu == DI_HW_OK) snprintf(x, sizeof x, "AXP2101"); else snprintf(x, sizeof x, "AXP2101 · %s", hw_text(s_st.pmu));
        line_f(L_PMU, T(S_DI_PMU) /* 電源晶片：%s */, x);
    }
    snprintf(b, sizeof b, T(S_DI_RES) /* 解析度：%u × %u */, (unsigned)s_st.lcd_w, (unsigned)s_st.lcd_h);
    set_line(L_RES, b);
    if (s_st.dac) line_f(L_DAC, T(S_DI_DAC) /* DAC 晶片：%s */, s_st.dac);
    else { snprintf(x, sizeof x, "CS43131 · %s", T(S_DI_HW_FAIL) /* 沒有回應 */); line_f(L_DAC, T(S_DI_DAC) /* DAC 晶片：%s */, x); }
    pc_fmt_size(x, sizeof x, s_st.flash_bytes, PC_BIN, PC_SIZE_MB);
    line_f(L_FLASH, T(S_CT_CAPACITY) /* 容量：%s */, s_st.flash_bytes ? x : T(S_DI_UNREAD) /* 讀不到 */);
    if (s_st.app_part && s_st.app_image) {
        pc_fmt_size(x, sizeof x, s_st.app_image, PC_BIN, PC_SIZE_KB);
        pc_fmt_size(y, sizeof y, s_st.app_part, PC_BIN, PC_SIZE_KB);
        snprintf(b, sizeof b, T(S_DI_APP) /* 程式：%s／分割區 %s */, x, y);
        set_line(L_APP, b);
    } else line_f(L_APP, "%s", "");
    if (s_st.fonts_part) { pc_fmt_size(x, sizeof x, s_st.fonts_part, PC_BIN, PC_SIZE_KB); line_f(L_FONTS, T(S_DI_FONTS) /* 字型分割區：%s */, x); }
    if (s_st.nvs_part) { pc_fmt_size(x, sizeof x, s_st.nvs_part, PC_BIN, PC_SIZE_KB); line_f(L_NVS, T(S_DI_NVS) /* 設定區：%s */, x); }
    if (s_st.imu != DI_HW_NONE) line_f(L_IMU, T(S_DI_IMU) /* 動作感測器：%s */, hw_text(s_st.imu));
    if (s_st.touch != DI_HW_NONE) line_f(L_TOUCH, T(S_DI_TOUCH) /* 觸控：%s */, hw_text(s_st.touch));
    if (s_st.haptic != DI_HW_NONE) line_f(L_HAPTIC, T(S_DI_HAPTIC) /* 震動馬達：%s */, hw_text(s_st.haptic));
    if (s_st.mic != DI_HW_NONE) line_f(L_MIC, T(S_DI_MIC) /* 麥克風：%s */, hw_text(s_st.mic));
}

/* ---- every 2 s ---- */
static const char *out_name(pc_vout_t o)
{
    switch (o) {
    case PC_VOUT_BT: return T(S_DI_OUT_BT) /* 藍牙耳機 */;
    case PC_VOUT_CAST: return T(S_DI_OUT_CAST) /* Auracast 廣播 */;
    case PC_VOUT_SPEAKER: return T(S_DI_OUT_SPK) /* 藍牙接收（喇叭模式） */;
    case PC_VOUT_USB: return "USB DAC";
    default: return T(S_DI_OUT_WIRED) /* 有線 */;
    }
}

static void khz_text(char *b, size_t n, uint32_t hz)   /* Hz -> kHz, one decimal only when it is not whole */
{
    if (hz % 1000) snprintf(b, n, "%u.%u", (unsigned)(hz / 1000), (unsigned)(hz % 1000 / 100));
    else snprintf(b, n, "%u", (unsigned)(hz / 1000));
}

/* what the OTG port holds now: a working DAC (name, bit depth, rates), a device that is no DAC and why, or nothing */
static void fill_usb(void)
{
    usb_dac_status_t u;
    usb_dac_status(&u);
    char v[160], lo[16], hi[16];
    if (u.state == USB_DAC_OK) {
        snprintf(v, sizeof v, "%s", u.product[0] ? u.product : "USB DAC");
        if (u.bits) { size_t l = strlen(v); snprintf(v + l, sizeof v - l, " · %u bit", (unsigned)u.bits); }
        if (u.rate_max) { khz_text(lo, sizeof lo, u.rate_min); khz_text(hi, sizeof hi, u.rate_max); size_t l = strlen(v); snprintf(v + l, sizeof v - l, " · %s–%s kHz", lo, hi); }
    } else if (u.state == USB_DAC_NONE) snprintf(v, sizeof v, "%s", T(S_DI_USB_NONE) /* 沒偵測到 */);
    else {
        const char *why = u.state == USB_DAC_SPEED ? T(S_DI_USB_SPEED) /* 已接上，但不是 High Speed */ : u.state == USB_DAC_NOALT ? T(S_DI_USB_NOALT) /* 已接上，但沒有可播放的設定 */ : T(S_DI_USB_NOAUDIO) /* 已接上，但沒有音訊功能 */;
        snprintf(v, sizeof v, "%s%s%04x:%04x", why, "\n", u.vid, u.pid);
    }
    line_f(L_USB, T(S_DI_USB) /* USB 小尾巴：%s */, v);
}

static void usb_cb(lv_event_t *e)
{
    (void)e;
    ui_arm_cancel();
    usb_dac_rescan();
    line_f(L_USB, T(S_DI_USB) /* USB 小尾巴：%s */, T(S_DI_USB_SCAN) /* 偵測中… */);   /* the next 2 s tick shows what was found */
}

static const char *bt_mode_name(bt_mode_t m)
{
    switch (m) {
    case BT_MODE_HEADPHONES: return T(S_DI_BT_HP) /* 耳機 */;
    case BT_MODE_SPEAKER: return T(S_DI_BT_RX) /* 接收 */;
    case BT_MODE_BROADCAST: return T(S_DI_BT_CAST) /* 廣播 */;
    case BT_MODE_LISTEN: return T(S_DI_BT_LISTEN) /* 收聽廣播 */;
    default: return T(S_DI_OFF) /* 關閉 */;
    }
}

static void fill_cheap(void)
{
    devinfo_cheap(&s_ch);
    char b[DI_LINE + 64], x[32], y[32];
    if (s_st.pmu != DI_HW_NONE) {                                      /* the gauge is the FakePod's AXP2101: the round board has no battery lines */
        if (s_ch.batt_pct >= 0) snprintf(x, sizeof x, "%d %%", s_ch.batt_pct); else snprintf(x, sizeof x, "%s", T(S_DI_UNREAD) /* 讀不到 */);
        line_f(L_BATT, T(S_DI_BATT) /* 電量：%s */, x);
        if (s_ch.batt_mv >= 0) snprintf(x, sizeof x, "%d.%02d V", s_ch.batt_mv / 1000, s_ch.batt_mv % 1000 / 10); else snprintf(x, sizeof x, "%s", T(S_DI_UNREAD) /* 讀不到 */);
        line_f(L_VOLT, T(S_DI_VOLT) /* 電池電壓：%s */, x);
    }
    const char *src = s_ch.pwr == PC_PWR_BATT ? T(S_DI_SRC_BATT) /* 電池 */
                    : s_ch.pwr != PC_PWR_USB ? T(S_DI_UNREAD) /* 讀不到 */
                    : s_st.pmu == DI_HW_NONE ? "USB"                  /* no charger to ask on the round board */
                    : s_ch.charging ? T(S_DI_SRC_CHG) /* USB，充電中 */ : T(S_DI_SRC_NOCHG) /* USB，沒在充電 */;
    line_f(L_SRC, T(S_DI_SRC) /* 電源：%s */, src);
    snprintf(b, sizeof b, T(S_DI_BRIGHT) /* 亮度：%d %% */, s_ch.brightness);
    set_line(L_BRIGHT, b);
    snprintf(b, sizeof b, T(S_DI_ROT) /* 方向：%s */, s_ch.rotation ? "180°" : "0°");
    set_line(L_ROT, b);
    line_f(L_OUT, T(S_DI_OUT) /* 目前輸出：%s */, out_name(s_ch.out));
    fill_usb();
    snprintf(b, sizeof b, T(S_DI_VOL) /* 音量：%d */, s_ch.volume);
    set_line(L_VOL, b);
    {                                                                  /* what plays on the output that carries it now (out_status_get), in the outstat formatters' words */
        char pb[DI_LINE];
        const pc_lang_t lg = i18n_lang();
        const bool cjk = font_has_cjk();
        pb[0] = 0;
        if (s_ch.os.kind == PC_OS_CAST) pc_os_block(pb, sizeof pb, &s_ch.os, lg, cjk);                    /* the broadcast: the details page's block */
        else if (s_ch.os.kind == PC_OS_WIRED && s_ch.out != PC_VOUT_USB) pc_os_live_wired(pb, sizeof pb, &s_ch.os, lg, cjk);   /* the 3.5 mm chain */
        else if (s_ch.os.kind == PC_OS_NONE) snprintf(pb, sizeof pb, "%s", s_ch.wired);                         /* nothing plays: the wired chain's own "nothing playing" */
        line_f(L_PLAY, pb[0] ? T(S_DI_PLAY) /* 播放：%s */ : "", pb);     /* Bluetooth headphones (A2DP: the Bluetooth group has the same live line) and the USB DAC (out_status has no chain of its own; 目前輸出 names it): no line */
    }
    if (!s_st.round) {
        static const char *const DRIVE[3] = { "1.0 V", "1.41 V", "1.73 V" };
        line_f(L_DRIVE, T(S_DI_DRIVE) /* 輸出電壓檔位：%s */, s_ch.dac_drive >= 0 && s_ch.dac_drive < 3 ? DRIVE[s_ch.dac_drive]
                                                           : s_ch.dac_drive == 3 ? T(S_DI_DRIVE_OTHER) /* 不是開機寫入的值 */ : T(S_DI_UNREAD) /* 讀不到 */);
    }
    const bt_mode_t m = s_ch.bt.mode;
    line_f(L_BT_MODE, T(S_DI_BT_MODE) /* 模式：%s */, bt_mode_name(m));
    line_f(L_BT_STATUS, m != BT_MODE_OFF && s_ch.bt_status && *s_ch.bt_status ? T(S_DI_BT_STATUS) /* 狀態：%s */ : "", s_ch.bt_status ? s_ch.bt_status : "");
    line_f(L_BT_CODEC, m != BT_MODE_OFF ? T(S_DI_BT_CODEC) /* 編碼：%s */ : "", *s_ch.bt.codec ? s_ch.bt.codec : T(S_DI_NOT_STREAMING) /* 沒在傳送 */);
    set_line(L_BT_LIVE, m == BT_MODE_HEADPHONES ? s_ch.bt_live : "");   /* the headphones link, the same texts as the Bluetooth audio page */
    set_line(L_BT_BEST, m == BT_MODE_HEADPHONES ? s_ch.bt_best : "");
    set_line(L_BT_ACT, m == BT_MODE_HEADPHONES ? s_ch.bt_actual : "");
    line_f(L_CAST, m == BT_MODE_BROADCAST && s_ch.cast_name && *s_ch.cast_name ? T(S_DI_CAST_NAME) /* 廣播名稱：%s */ : "", s_ch.cast_name ? s_ch.cast_name : "");
    line_f(L_WIFI, T(S_DI_WIFI) /* Wi-Fi：%s */, !s_ch.wifi.on ? T(S_DI_OFF) /* 關閉 */ : s_ch.wifi.up ? T(S_CONNECTED_3) /* 已連線 */ : T(S_DI_WIFI_NOCONN) /* 開著，沒連線 */);
    if (s_ch.wifi.up) { snprintf(b, sizeof b, T(S_DI_RSSI) /* 訊號：%d dBm */, s_ch.wifi.rssi); set_line(L_RSSI, b); } else set_line(L_RSSI, "");
    line_f(L_IP, s_ch.wifi.up && s_ch.wifi.ip[0] ? T(S_DI_IP) /* IP：%s */ : "", s_ch.wifi.ip);
    snprintf(b, sizeof b, T(S_DI_LIB) /* 曲庫：%d 首，%d 個資料夾 */, s_ch.songs, s_ch.folders);
    set_line(L_LIB, b);
    pc_fmt_size(x, sizeof x, s_ch.mem.int_free, PC_BIN, PC_SIZE_KB);
    pc_fmt_size(y, sizeof y, s_ch.mem.int_min, PC_BIN, PC_SIZE_KB);
    snprintf(b, sizeof b, T(S_DI_INT) /* 內部 RAM：可用 %s，最低 %s */, x, y);
    set_line(L_INT, b);
    if (s_ch.mem.psram_total) {
        pc_fmt_size(x, sizeof x, s_ch.mem.psram_free, PC_BIN, PC_SIZE_KB);
        pc_fmt_size(y, sizeof y, s_ch.mem.psram_total, PC_BIN, PC_SIZE_KB);
        snprintf(b, sizeof b, T(S_DI_PSRAM) /* PSRAM：可用 %s／共 %s */, x, y);
        set_line(L_PSRAM, b);
    } else set_line(L_PSRAM, "");
    const long long s = s_ch.uptime_s;
    if (s >= 3600) snprintf(x, sizeof x, T(S_DI_HM) /* %d 小時 %d 分 */, (int)(s / 3600), (int)(s / 60 % 60));
    else snprintf(x, sizeof x, T(S_DI_MS) /* %d 分 %d 秒 */, (int)(s / 60), (int)(s % 60));
    line_f(L_UP, T(S_DI_UPTIME) /* 開機：%s */, x);
    snprintf(b, sizeof b, T(S_DI_CPU) /* CPU：%d MHz */, s_ch.cpu_mhz);
    set_line(L_CPU, b);
}

/* ---- in the background: on the open, then every 10 s ---- */
static void fill_exp(void)
{
    char b[64], x[32];
    if (!s_ex_have) {                                                  /* the first read has not come back yet */
        set_line(L_CAP, T(S_DI_READING) /* 讀取中… */);
        set_line(L_FREE, ""); set_line(L_FS, ""); set_line(L_CLK, "");
        if (s_st.rtc != DI_HW_NONE) line_f(L_RTC, T(S_DI_RTC) /* 時鐘晶片：%s */, T(S_DI_READING) /* 讀取中… */);
        return;
    }
    if (!s_ex.card) {
        set_line(L_CAP, T(S_NO_CARD_2) /* 沒有記憶卡 */);
        set_line(L_FREE, ""); set_line(L_FS, ""); set_line(L_CLK, "");
    } else {
        pc_fmt_size(x, sizeof x, s_ex.card_bytes, PC_SI, PC_SIZE_MB);
        line_f(L_CAP, T(S_CT_CAPACITY) /* 容量：%s */, x);
        pc_fmt_size(x, sizeof x, s_ex.card_free, PC_SI, PC_SIZE_MB);
        line_f(L_FREE, T(S_CT_FREE) /* 剩餘：%s */, s_ex.card_free_ok ? x : T(S_DI_UNREAD) /* 讀不到 */);
        line_f(L_FS, T(S_CT_FS) /* 檔案系統：%s */, s_ex.card_fs ? s_ex.card_fs : T(S_DI_UNREAD) /* 讀不到 */);
        mhz_of_khz(x, sizeof x, s_ex.card_khz);
        line_f(L_CLK, s_ex.card_khz ? T(S_DI_CLOCK) /* 匯流排時脈：%s */ : "", x);
    }
    if (s_st.rtc != DI_HW_NONE) {
        if (!s_ex.rtc) snprintf(b, sizeof b, "%s", T(S_DI_HW_FAIL) /* 沒有回應 */);
        else if (!s_ex.rtc_read) snprintf(b, sizeof b, "%s", T(S_DI_UNREAD) /* 讀不到 */);
        else if (!s_ex.rtc_valid) snprintf(b, sizeof b, "%s", T(S_DI_RTC_BAD) /* 時間無效 */);
        else snprintf(b, sizeof b, "%04d-%02d-%02d %02d:%02d:%02d UTC", s_ex.rtc_utc.tm_year + 1900, s_ex.rtc_utc.tm_mon + 1, s_ex.rtc_utc.tm_mday,
                      s_ex.rtc_utc.tm_hour, s_ex.rtc_utc.tm_min, s_ex.rtc_utc.tm_sec);
        line_f(L_RTC, T(S_DI_RTC) /* 時鐘晶片：%s */, b);
    }
}

static void exp_done(const devinfo_exp_t *e, void *ctx)
{
    if (ctx != &s_ctx || !s_list) return;                             /* not this page's (the page cancels its ctx when it goes) */
    s_ex = *e;
    s_ex_have = true;
    fill_exp();
}

static void exp_ask(void)                                              /* busy (an earlier visit's read is still out): asked again at the next tick */
{
    if (s_ex_due && devinfo_expensive_start(exp_done, &s_ctx)) s_ex_due = false;
}

/* ---- the headphone measurement ---- */
static const char *hp_ch(pc_hpl_ch_t c, char *b, size_t n)
{
    if (c.kind == PC_HPL_OHM) { pc_fmt_ohm_x8(b, n, c.ohm_x8); return b; }
    return c.kind == PC_HPL_OPEN ? T(S_DI_HP_OPEN) /* 超出量測範圍（8–1200 Ω） */ : c.kind == PC_HPL_UNREAD ? T(S_DI_UNREAD) /* 讀不到 */ : T(S_DI_HP_FAIL) /* 量測失敗 */;
}

static void fill_hp(void)
{
    if (!s_l[L_HP]) return;
    if (s_hp == HP_RUN || s_hp == HP_OTHER) set_line(L_HP, T(S_DI_HP_RUN) /* 量測中… */);
    else if (s_hp == HP_DONE) set_line(L_HP, s_hp_text);
    else set_line(L_HP, T(S_DI_HP_NONE) /* 還沒量 */);
}

static void hp_done(const hp_meas_result_t *r, void *ctx)
{
    if (ctx != &s_ctx || !s_list) return;
    char l[24], rr[24], lr[160];
    if (r->err == AUD_ERR_HPLOAD_SINK) snprintf(s_hp_text, sizeof s_hp_text, "%s", T(S_DI_HP_SINK) /* 切到有線輸出才能量 */);   /* Bluetooth / USB carries the sound: nothing was measured */
    else if (r->err == AUD_ERR_HPLOAD_BUSY) snprintf(s_hp_text, sizeof s_hp_text, "%s", T(S_DI_HP_BUSY) /* 沒量：系統忙，再試一次 */);   /* refused before anything was touched */
    else if (r->err == ESP_ERR_INVALID_STATE) snprintf(s_hp_text, sizeof s_hp_text, "%s", T(S_DI_HP_FAIL) /* 量測失敗 */);   /* the DAC was not up */
    else {
        snprintf(lr, sizeof lr, T(S_DI_HP_LR) /* 左：%s\n右：%s */, hp_ch(r->ch[0], l, sizeof l), hp_ch(r->ch[1], rr, sizeof rr));
        if (r->err == ESP_OK) snprintf(s_hp_text, sizeof s_hp_text, "%s", lr);
        else snprintf(s_hp_text, sizeof s_hp_text, T(S_DI_HP_RESTART) /* %s\n輸出沒恢復，下一首會重啟 */, lr);   /* the DAC restart failed: muted until the next track starts it */
    }
    s_hp = HP_DONE;
    fill_hp();
}

static void hp_cb(lv_event_t *e)
{
    (void)e;
    if (s_hp == HP_RUN || s_hp == HP_OTHER) return;                    /* one at a time: the note says it is measuring */
    if (!ui_arm_tap(s_hp_row, T(S_DI_HP_ARM) /* 會暫停播放約 2 秒，建議先拿下耳機\n再點一次開始 */)) return;
    if (hp_meas_start(hp_done, &s_ctx)) s_hp = HP_RUN;
    else if (hp_meas_busy()) s_hp = HP_OTHER;                          /* an earlier visit's measurement: nothing queued, this page waits for it to end */
    else { snprintf(s_hp_text, sizeof s_hp_text, "%s", T(S_DI_HP_BUSY) /* 沒量：系統忙，再試一次 */); s_hp = HP_DONE; }   /* no task could start: nothing touched */
    fill_hp();
}

static void card_cb(lv_event_t *e)
{
    (void)e;
    ui_arm_cancel();
    ui_push(&scr_cardtest, NULL);
}

static void tick(lv_timer_t *t)
{
    (void)t;
    if (ui_top() != &scr_devinfo || !ui_screen_on()) return;          /* a page over it, or the screen dark: nothing to show */
    if (++s_ticks >= EXP_EVERY) { s_ticks = 0; s_ex_due = true; }
    exp_ask();
    if ((s_hp == HP_RUN || s_hp == HP_OTHER) && !hp_meas_busy()) { s_hp = HP_IDLE; fill_hp(); }   /* no result came (an earlier visit's went to nobody, or the hand-over failed): the row can measure again */
    fill_cheap();
}

static lv_obj_t *note(int k) { return s_l[k] = ui_list_note(s_list, ""); }

static void create(lv_obj_t *p, void *arg)
{
    (void)arg;
    memset(s_l, 0, sizeof s_l);
    s_hp_row = s_card_row = s_usb_row = NULL;
    s_ex_have = false;
    s_ex_due = true;
    s_ticks = 0;
    s_hp = hp_meas_busy() ? HP_OTHER : HP_IDLE;
    s_hp_text[0] = 0;
    devinfo_static(&s_st);
    ui_obj_guard(ui_list_titled(p, T(S_DI_TITLE) /* 裝置資訊 */), &s_list);
    ui_list_header(s_list, T(S_DI_G_DEVICE) /* 本機 */);
    for (int k = L_BOARD; k <= L_CHIP; k++) note(k);
    ui_list_header(s_list, T(S_DI_G_POWER) /* 電池與電源 */);
    if (s_st.pmu != DI_HW_NONE) { note(L_BATT); note(L_VOLT); }
    note(L_SRC);
    if (s_st.pmu != DI_HW_NONE) note(L_PMU);
    ui_list_header(s_list, T(S_DI_G_SCREEN) /* 螢幕 */);
    for (int k = L_RES; k <= L_ROT; k++) note(k);
    ui_list_header(s_list, T(S_DI_G_AUDIO) /* 聲音輸出 */);
    note(L_OUT); note(L_VOL); note(L_PLAY);
    if (!s_st.round) note(L_DRIVE);
    note(L_DAC);
    note(L_USB);
    s_usb_row = ui_list_row_wrap(s_list, T(S_DI_USB_ROW) /* 重新偵測 USB 小尾巴 */, UI_SYS, usb_cb, NULL);
    if (hp_meas_supported()) {                                         /* the FakePod's CS43131 (answering): the round board has no headphone group */
        ui_list_header(s_list, T(S_DI_G_HP) /* 耳機 */);
        s_hp_row = ui_list_row_wrap(s_list, T(S_DI_HP_ROW) /* 量測耳機阻抗 */, UI_SYS, hp_cb, NULL);
        note(L_HP);
    }
    ui_list_header(s_list, T(S_BLUETOOTH_2) /* 藍牙 */);
    for (int k = L_BT_MODE; k <= L_CAST; k++) note(k);
    ui_list_header(s_list, T(S_QS_WIFI) /* Wi-Fi */);
    for (int k = L_WIFI; k <= L_IP; k++) note(k);
    ui_list_header(s_list, T(S_DI_G_CARD) /* 記憶卡 */);
    for (int k = L_CAP; k <= L_LIB; k++) note(k);
    s_card_row = ui_list_row(s_list, T(S_CT_TITLE) /* 記憶卡診斷 */, UI_SYS, card_cb, NULL);
    ui_list_header(s_list, T(S_DI_G_MEM) /* 記憶體 */);
    note(L_INT); note(L_PSRAM);
    ui_list_header(s_list, T(S_DI_G_FLASH) /* 儲存（Flash） */);
    for (int k = L_FLASH; k <= L_NVS; k++) note(k);
    ui_list_header(s_list, T(S_SETG_SYSTEM) /* 系統 */);
    note(L_UP); note(L_CPU);   /* no chip temperature row: not in this version (a todo; devinfo.c DEVINFO_TEMP) */
    if (s_st.rtc != DI_HW_NONE) note(L_RTC);
    ui_list_header(s_list, T(S_DI_G_HW) /* 感測器與周邊 */);
    for (int k = L_IMU; k <= L_MIC; k++) if ((k == L_IMU ? s_st.imu : k == L_TOUCH ? s_st.touch : k == L_HAPTIC ? s_st.haptic : s_st.mic) != DI_HW_NONE) note(k);
    ui_list_help_row(s_list, &HELP_DEVINFO);
    ui_back_button(p);
    fill_static();
    fill_cheap();
    fill_exp();
    fill_hp();
    exp_ask();
    ui_timer_bind(p, tick, 2000, NULL);
}

static void destroy(void)
{
    devinfo_expensive_cancel(&s_ctx);                                  /* a read or a measurement still out: its result is dropped */
    hp_meas_cancel(&s_ctx);
    s_list = s_hp_row = s_card_row = s_usb_row = NULL;
    memset(s_l, 0, sizeof s_l);
    s_ex_have = false;
    s_hp = HP_IDLE;
    s_hp_text[0] = 0;
}
static void resume(void) { if (s_list) { fill_cheap(); exp_ask(); } }   /* back from Card diagnostics or 說明 */
static bool on_knob(int d) { ui_arm_cancel(); return ui_list_knob(s_list, d); }

const ui_screen_t scr_devinfo = { .name = "devinfo", .create = create, .destroy = destroy, .on_knob = on_knob, .on_resume = resume };

/* console "devinfo page" (every shown text of the page, in order; a two-line note joined by " | "), "devinfo tap meas|card" (a click on that row) */
void scr_devinfo_cmd(const char *a)
{
    if (!strcmp(a, "meta")) { scr_meta_tap_devinfo(); return; }      /* the playing details page's row (that page on top) */
    if (ui_top() != &scr_devinfo || !s_list) { printf("APP devinfo no page\n"); return; }
    if (!strcmp(a, "page")) {
        const uint32_t n = lv_obj_get_child_count(s_list);
        for (uint32_t i = 0; i < n; i++) {
            lv_obj_t *o = lv_obj_get_child(s_list, (int32_t)i);
            if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) continue;
            lv_obj_t *l = lv_obj_check_type(o, &lv_label_class) ? o : lv_obj_get_child_count(o) && lv_obj_check_type(lv_obj_get_child(o, 0), &lv_label_class) ? lv_obj_get_child(o, 0) : NULL;
            if (!l) continue;
            char b[DI_LINE + 64];
            snprintf(b, sizeof b, "%s", lv_label_get_text(l));
            for (char *c = b; *c; c++) if (*c == '\n') *c = '|';
            printf("APP devinfo page %s\n", b);
        }
        printf("APP devinfo page end\n");
        return;
    }
    lv_obj_t *row = !strcmp(a, "meas") ? s_hp_row : !strcmp(a, "card") ? s_card_row : !strcmp(a, "usb") ? s_usb_row : NULL;
    if (row) lv_obj_send_event(row, LV_EVENT_CLICKED, NULL); else printf("APP devinfo no row\n");
}
