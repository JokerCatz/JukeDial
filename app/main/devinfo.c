// SPDX-License-Identifier: LGPL-2.1-or-later
/* The device info reader (devinfo.h). Every value comes from the service that owns it (power_svc, wifi_svc, bt_svc, out_status, vol_out, cfg, the library) or, for what
 * no service keeps, straight from IDF / the BSP; the simulator's fakes for the IDF calls are in sim/shim (fixed values, stable screenshots). */
#include "devinfo.h"
#include <stdio.h>
#include <string.h>
#include "bsp/bsp_audio.h"
#include "bsp/bsp_geom.h"
#include "bsp/bsp_rtc.h"
#include "card_test.h"
#include "cfg.h"
#include "cpu_clock.h"
#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_app_format.h"   /* the image header types only (the length is read below, not with esp_image_get_metadata: that pulls esp_flash_read_encrypted into IRAM) */
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "font.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "i18n.h"
#include "imu_svc.h"
#include "library_svc.h"
#include "out_status.h"
#include "pack_stamp.h"
#include "power_svc.h"
#include "ui.h"
#include "vol_out.h"
#include "wifi_svc.h"
#if !SIM
#include "esp_flash_chips/esp_flash_types.h"   /* struct esp_flash_t (its size field) */
#include "freertos/idf_additions.h"
#endif
#ifndef BSP_HAS_PMU
#define BSP_HAS_PMU 0
#endif
/* The chip temperature (temperature_sensor driver) costs 292 B of internal RAM: the driver pulls regi2c_ctrl_read_reg_mask / _regi2c_impl_read_mask into IRAM
 * (CONFIG_ESP_REGI2C_CTRL_FUNC_IN_IRAM, needed by sleep / PHY), and the DIRAM ceiling (tools/check/diram_budget.txt) has no room for it. Not in this version (owner
 * 2026-12-06, choice C; a todo): temp_ok stays false, the page has no temperature row, the console prints temp_c=none. DEVINFO_TEMP=1 turns the reading on (board and
 * simulator alike) once internal RAM is freed; no gate compiles that path now, so build it with DEVINFO_TEMP=1 and put the page row back when it returns. */
#ifndef DEVINFO_TEMP
#define DEVINFO_TEMP 0
#endif
#if DEVINFO_TEMP
#include "driver/temperature_sensor.h"
#endif
#ifndef BSP_HAS_IMU
#define BSP_HAS_IMU 0
#endif
#if BSP_HAS_PMU
#include "bsp/bsp_pmu.h"
#if !SIM
#include "bsp/bsp_keys.h"   /* bsp_pmu_present */
#endif
#endif

/* ---- the small readers ---- */
void devinfo_mem(devinfo_mem_t *m)
{
    m->int_free = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    m->int_min = (uint32_t)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
    m->psram_free = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    m->psram_total = (uint32_t)heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
}

uint32_t devinfo_mem_largest(void) { return (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL); }

void devinfo_wifi(devinfo_wifi_t *w)
{
    w->on = wifi_svc_on();
    w->up = wifi_svc_connected();
    w->rssi = wifi_svc_rssi();
    snprintf(w->ip, sizeof w->ip, "%s", wifi_svc_ip());
}

void devinfo_bt(devinfo_bt_t *b)
{
    b->mode = bt_svc_mode();
    b->mode_label = bt_svc_mode_label(b->mode);
    b->codec = bt_svc_codec();
}

const char *devinfo_fw(void) { return esp_app_get_description()->version; }
int64_t devinfo_uptime_s(void) { return esp_timer_get_time() / 1000000; }

/* ---- once per page open ---- */
#if SIM
static bool s_touch_ok = true, s_haptic_ok = true;   /* the simulator's boot has no bus: its parts answer */
#else
static bool s_touch_ok, s_haptic_ok;                 /* until app_main notes what its init calls answered (zero-initialised: .bss, PSRAM) */
#endif

void devinfo_boot_note(devinfo_boot_t what, esp_err_t rc)
{
    if (what == DI_BOOT_TOUCH) s_touch_ok = rc == ESP_OK;
    else if (what == DI_BOOT_HAPTIC) s_haptic_ok = rc == ESP_OK;
}

static uint32_t s_img;   /* the running image's length (devinfo_boot_read; 0: not read / unreadable); .bss, PSRAM */

/* The running image's length, as esp_image_get_metadata counts it: the header, every segment (its header and data), the checksum byte padded to 16, the appended SHA-256.
 * BOARD BUG 2026-12-06: esp_partition_read is a direct flash read: it disables the caches, and a task whose stack is in PSRAM (the LVGL task, the console) then asserts
 * (cache_utils.c esp_task_stack_is_sane_cache_disabled). A memory map is no way out either: mapping a new region stops the cache too (esp_mmu_map s_do_mapping). So the read
 * runs once, here, on the main task at boot (internal stack, like fontpak_init); the page only reads s_img. tools/check/check_flash_writes.py allows these reads in this
 * function only. The other core is stalled through the IPC call that core_park.c wraps, as for every flash operation. */
void devinfo_boot_read(void)
{
    const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_ANY, NULL);   /* the table has one app partition (factory): the running one */
    esp_image_header_t h;
    if (!p || esp_partition_read(p, 0, &h, sizeof h) != ESP_OK || h.magic != ESP_IMAGE_HEADER_MAGIC || h.segment_count > ESP_IMAGE_MAX_SEGMENTS) return;
    uint32_t pos = sizeof h;
    for (int i = 0; i < h.segment_count; i++) {
        esp_image_segment_header_t sh;
        if (esp_partition_read(p, pos, &sh, sizeof sh) != ESP_OK || sh.data_len > p->size) return;
        pos += sizeof sh + sh.data_len;
        if (pos > p->size) return;
    }
    pos = (pos + 1 + 15) & ~15u;
    s_img = h.hash_appended ? pos + 32 : pos;
}

static uint32_t part_size(esp_partition_type_t t, esp_partition_subtype_t st, const char *label)
{
    const esp_partition_t *p = esp_partition_find_first(t, st, label);
    return p ? (uint32_t)p->size : 0;
}

void devinfo_static(devinfo_static_t *s)
{
    memset(s, 0, sizeof *s);
    s->board = BSP_BOARD_ID;
    s->fw = devinfo_fw();
    const char *pk = pack_stamp_version();
    s->pack = pk ? pk : "";
    esp_chip_info_t ci;
    esp_chip_info(&ci);
    s->chip = ci.model == CHIP_ESP32S31 ? "ESP32-S31" : "?";
    s->chip_rev = ci.revision;
    s->cores = ci.cores;
    s->flash_bytes = esp_flash_default_chip ? esp_flash_default_chip->size : 0;   /* what esp_flash_get_size answers, without its IRAM code */
    const esp_partition_t *app = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_ANY, NULL);   /* the table has one app partition (factory): the running one */
    if (app) {
        s->app_part = (uint32_t)app->size;
        s->app_image = s_img;        /* read once at boot (devinfo_boot_read): no flash read here, this runs on PSRAM-stack tasks */
    }
    s->fonts_part = part_size(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "fonts");
    s->nvs_part = part_size(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, NULL);
    s->lcd_w = BSP_LCD_H_RES;
    s->lcd_h = BSP_LCD_V_RES;
    s->round = BSP_LCD_ROUND;
    s->dac = BSP_LCD_ROUND ? "PCM5102A" : bsp_audio_dac_absent() ? NULL : "CS43131";
    s->touch = s_touch_ok ? DI_HW_OK : DI_HW_FAIL;
    s->haptic = !BSP_LCD_ROUND ? DI_HW_NONE : s_haptic_ok ? DI_HW_OK : DI_HW_FAIL;          /* the DRV2605L is the round board's */
    s->mic = BSP_LCD_ROUND ? DI_HW_UNPROBED : DI_HW_NONE;       /* the round board's PDM microphone */
    s->imu = BSP_HAS_IMU ? (imu_svc_present() ? DI_HW_OK : DI_HW_FAIL) : DI_HW_NONE;   /* the round board's QMI8658 is not populated */
#if BSP_HAS_PMU
    s->pmu = bsp_pmu_present() ? DI_HW_OK : DI_HW_FAIL;
#else
    s->pmu = DI_HW_NONE;
#endif
    s->rtc = BSP_LCD_ROUND ? DI_HW_NONE : bsp_rtc_present() ? DI_HW_OK : DI_HW_FAIL;   /* the FakePod's PCF85063; the round board has none */
}

/* ---- every 2 s ---- */
void devinfo_cheap(devinfo_cheap_t *c)
{
    memset(c, 0, sizeof *c);
    c->batt_pct = power_svc_batt_pct();
    c->batt_mv = power_svc_batt_mv();
    c->pwr = power_svc_state();
    c->charging = power_svc_charging();
    c->brightness = cfg_brightness();
    c->rotation = cfg_rotation();
    c->volume = app_volume();
    c->out = vol_out_current();
    out_status_get(&c->os);
    const pc_lang_t l = i18n_lang();
    const bool cjk = font_has_cjk();
    pc_outstat_t os;
    out_status_get_wired(&os);
    pc_os_live_wired(c->wired, sizeof c->wired, &os, l, cjk);
    c->dac_drive = bsp_audio_dac_drive();
    devinfo_bt(&c->bt);
    c->bt_status = bt_svc_status();
    out_status_get_bt(&os);
    pc_os_live_bt(c->bt_live, sizeof c->bt_live, &os, l, cjk);
    pc_os_info_best(c->bt_best, sizeof c->bt_best, &os, l, cjk);
    pc_os_info_actual(c->bt_actual, sizeof c->bt_actual, &os, l, cjk);
    c->cast_name = bt_svc_cast_name();
    devinfo_wifi(&c->wifi);
    devinfo_mem(&c->mem);
    c->uptime_s = devinfo_uptime_s();
    c->cpu_mhz = cpu_clock_mhz();
    c->songs = g_lib.n;
    c->folders = g_lib.nfolders;
}

/* ---- in the background ---- */
static volatile bool s_busy;                                   /* set by start (LVGL task), cleared when the result is delivered (LVGL task): one result slot */
static void (*s_done)(const devinfo_exp_t *e, void *ctx);      /* LVGL task only */
static void *s_ctx;
static devinfo_exp_t s_exp;                                    /* written by the task before ui_async, read by deliver after */
#if DEVINFO_TEMP
static temperature_sensor_handle_t s_tsens;                    /* installed at the first read and kept (the background task only) */
#endif

static bool temp_read(float *c)
{
#if !DEVINFO_TEMP
    (void)c;
    return false;
#else
    if (!s_tsens) {
        temperature_sensor_config_t cfg = TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10, 80);
        if (temperature_sensor_install(&cfg, &s_tsens) != ESP_OK) { s_tsens = NULL; return false; }
    }
    if (temperature_sensor_enable(s_tsens) != ESP_OK) return false;
    const bool ok = temperature_sensor_get_celsius(s_tsens, c) == ESP_OK;
    temperature_sensor_disable(s_tsens);   /* on only for the read */
    return ok;
#endif
}

static void deliver(void *arg)
{
    (void)arg;
    const devinfo_exp_t e = s_exp;
    void (*fn)(const devinfo_exp_t *, void *) = s_done;
    void *ctx = s_ctx;
    s_done = NULL;
    s_ctx = NULL;
    s_busy = false;
    if (fn) fn(&e, ctx);   /* a page that left cancelled its ctx: nothing touches its objects */
}

static void exp_task(void *arg)
{
    (void)arg;
    devinfo_exp_t e;
    memset(&e, 0, sizeof e);
    ct_info_t ci;
    if (card_hw_info(&ci)) {
        e.card = true;
        e.card_bytes = ci.capacity;
        e.card_free = ci.free_bytes;
        e.card_free_ok = ci.fs != NULL;   /* card_hw_info names the filesystem only when f_getfree answered */
        e.card_fs = ci.fs;
        e.card_khz = ci.freq_khz;
    }
    e.temp_ok = temp_read(&e.temp_c);
    e.rtc = !BSP_LCD_ROUND && bsp_rtc_present();   /* the FakePod's PCF85063; the round board has none */
    if (e.rtc) e.rtc_read = bsp_rtc_get(&e.rtc_utc, &e.rtc_valid) == ESP_OK;
    if (!e.rtc_read) { e.rtc_valid = false; memset(&e.rtc_utc, 0, sizeof e.rtc_utc); }
    s_exp = e;
    if (!ui_async(deliver, NULL)) { printf("APP devinfo exp dropped (LVGL memory)\n"); s_busy = false; }   /* the page keeps its old values; the next refresh asks again */
#if SIM
    vTaskDelete(NULL);
#else
    vTaskDeleteWithCaps(NULL);
#endif
}

bool devinfo_expensive_start(void (*done)(const devinfo_exp_t *e, void *ctx), void *ctx)
{
    if (s_busy) return false;
    s_busy = true;
    s_done = done;
    s_ctx = ctx;
#if SIM
    const bool ok = xTaskCreatePinnedToCore(exp_task, "devinfo", 4096, NULL, 2, NULL, 0) == pdPASS;
#else
    const bool ok = xTaskCreatePinnedToCoreWithCaps(exp_task, "devinfo", 4096, NULL, 2, NULL, 0, MALLOC_CAP_SPIRAM) == pdPASS;   /* PSRAM stack: FATFS free count, I2C, the sensor; no flash write */
#endif
    if (!ok) { s_busy = false; s_done = NULL; s_ctx = NULL; printf("APP devinfo exp no task\n"); }
    return ok;
}

void devinfo_expensive_cancel(void *ctx)
{
    if (ctx != s_ctx) return;
    s_done = NULL;
    s_ctx = NULL;
}

/* ---- console ---- */
static const char *hw_name(devinfo_hw_t h) { return h == DI_HW_OK ? "ok" : h == DI_HW_FAIL ? "fail" : h == DI_HW_UNPROBED ? "unprobed" : "none"; }

static void con_exp_done(const devinfo_exp_t *e, void *ctx)
{
    (void)ctx;
    char fr[24] = "unknown";
    if (e->card_free_ok) snprintf(fr, sizeof fr, "%llu", (unsigned long long)e->card_free);
    printf("APP devinfo card=%d bytes=%llu free=%s fs=%s khz=%lu\n", e->card, (unsigned long long)e->card_bytes, e->card ? fr : "0",
           e->card_fs ? e->card_fs : "-", (unsigned long)e->card_khz);
    if (e->temp_ok) printf("APP devinfo temp_c=%.1f\n", (double)e->temp_c);
    else printf("APP devinfo temp_c=none\n");
    char t[32] = "-";
    if (e->rtc_valid) strftime(t, sizeof t, "%Y-%m-%dT%H:%M:%SZ", &e->rtc_utc);
    printf("APP devinfo rtc=%d read=%d valid=%d utc=%s\n", e->rtc, e->rtc_read, e->rtc_valid, t);
    printf("APP devinfo exp end\n");
}

void devinfo_console(const char *arg)
{
    static char s_con_ctx;   /* the console's ctx: a page's ctx is its own */
    if (!strcmp(arg, "exp")) {
        if (!devinfo_expensive_start(con_exp_done, &s_con_ctx)) printf("APP devinfo exp busy\n");
        return;
    }
    devinfo_static_t s;
    devinfo_static(&s);
    printf("APP devinfo board=%s fw=%s pack=%s\n", s.board, s.fw, s.pack[0] ? s.pack : "-");
    printf("APP devinfo chip=%s rev=v%u.%u cores=%u\n", s.chip, (unsigned)(s.chip_rev / 100), (unsigned)(s.chip_rev % 100), (unsigned)s.cores);
    printf("APP devinfo flash=%lu app_part=%lu app_image=%lu fonts_part=%lu nvs_part=%lu\n", (unsigned long)s.flash_bytes, (unsigned long)s.app_part,
           (unsigned long)s.app_image, (unsigned long)s.fonts_part, (unsigned long)s.nvs_part);
    printf("APP devinfo lcd=%ux%u round=%d dac=%s\n", (unsigned)s.lcd_w, (unsigned)s.lcd_h, s.round, s.dac ? s.dac : s.round ? "none" : "absent");   /* the FakePod's CS43131 did not answer */
    printf("APP devinfo imu=%s touch=%s haptic=%s mic=%s pmu=%s rtc=%s\n", hw_name(s.imu), hw_name(s.touch), hw_name(s.haptic), hw_name(s.mic), hw_name(s.pmu), hw_name(s.rtc));
    static devinfo_cheap_t c;   /* about 1.1 KB: not on the console task's stack */
    devinfo_cheap(&c);
    printf("APP devinfo batt_pct=%d batt_mv=%d pwr=%d charging=%d\n", c.batt_pct, c.batt_mv, (int)c.pwr, c.charging);
    printf("APP devinfo brightness=%d rotation=%d volume=%d out=%d os_kind=%d dac_drive=%d\n", c.brightness, c.rotation, c.volume, (int)c.out, c.os.kind, c.dac_drive);
    printf("APP devinfo wired=%s\n", c.wired);
    printf("APP devinfo bt_mode=%d bt=%s codec=%s status=%s cast_name=%s\n", (int)c.bt.mode, c.bt.mode_label, c.bt.codec, c.bt_status ? c.bt_status : "", c.cast_name ? c.cast_name : "");
    printf("APP devinfo bt_live=%s\n", c.bt_live);
    printf("APP devinfo bt_best=%s\n", c.bt_best);
    printf("APP devinfo bt_actual=%s\n", c.bt_actual);
    printf("APP devinfo wifi_on=%d up=%d rssi=%d ip=%s\n", c.wifi.on, c.wifi.up, c.wifi.rssi, c.wifi.ip);
    printf("APP devinfo int_free=%lu int_min=%lu psram_free=%lu psram_total=%lu\n", (unsigned long)c.mem.int_free, (unsigned long)c.mem.int_min,
           (unsigned long)c.mem.psram_free, (unsigned long)c.mem.psram_total);
    printf("APP devinfo uptime_s=%lld cpu_mhz=%d songs=%d folders=%d\n", (long long)c.uptime_s, c.cpu_mhz, c.songs, c.folders);
    printf("APP devinfo end\n");
}
