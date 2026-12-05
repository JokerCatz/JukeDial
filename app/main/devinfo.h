// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include "esp_err.h"
#include "bt_svc.h"
#include "pc/pc_outstat.h"
#include "pc/pc_power.h"
#include "pc/pc_volsel.h"
/* 裝置資訊頁 / Device info page (plan 2026-12-06-device-info, Task 2): THE reader of the values that are shown or reported (one value, one reader).
 * Raw values only, no verdicts; the page converts units (pc_fmt_size, pc_fmt_ohm_x8). Three ways to read, by cost:
 *   devinfo_static    once per page open: what does not change while running
 *   devinfo_cheap     every 2 s, LVGL task (or the console under the display lock): memory, battery, outputs, links, ...
 *   devinfo_expensive in a background task (core 0, low priority), the result through ui_async: the card's free space (a first f_getfree may scan the table), the RTC (I2C)
 *                     (the chip temperature too, but only with DEVINFO_TEMP=1: off in this version, devinfo.c)
 * The small readers below (mem / wifi / bt / fw / uptime) are what devinfo_cheap is made of; the console status / mem / wifi st lines, the ctl status op, the MEM lines,
 * the diagnostics record, the soak log and the crash line take their values from them too (byte-identical output). Readers with a threshold of their own (lowmem, the album /
 * thumbnail / JPEG / effects / instrument / tuner / USB / broadcast gates, the crash snapshot) read the hardware themselves: those are protections, not displays. */

/* ---- the small readers (any task) ---- */
typedef struct {
    uint32_t int_free, int_min;     /* internal RAM free now / the lowest since boot (bytes) */
    uint32_t psram_free, psram_total;
} devinfo_mem_t;
void devinfo_mem(devinfo_mem_t *m);
uint32_t devinfo_mem_largest(void);  /* the largest free internal block: walks the heap, so only the MEM lines ask for it (not the 2 s refresh) */

typedef struct {
    bool on, up;                    /* the radio is on / the link is up (no network name, no MAC: the project rules) */
    int rssi;                       /* dBm, 0 when not connected */
    char ip[16];                    /* "" when not connected */
} devinfo_wifi_t;
void devinfo_wifi(devinfo_wifi_t *w);

typedef struct {
    bt_mode_t mode;
    const char *mode_label;         /* bt_svc_mode_label (English, the ctl protocol's word) */
    const char *codec;              /* bt_svc_codec: "" when not streaming */
} devinfo_bt_t;
void devinfo_bt(devinfo_bt_t *b);

const char *devinfo_fw(void);       /* esp_app_get_description()->version */
int64_t devinfo_uptime_s(void);     /* seconds since boot */

/* ---- once per page open ---- */
typedef enum {
    DI_HW_NONE,       /* not on this board: the page shows no row */
    DI_HW_OK,         /* answered (at boot, or now) */
    DI_HW_FAIL,       /* on this board but did not answer */
    DI_HW_UNPROBED,   /* on this board, nothing probes it at boot (the microphone: only the tuner starts it) */
} devinfo_hw_t;
typedef struct {
    const char *board;              /* BSP_BOARD_ID: "jc3636f118" / "fakepod" */
    const char *fw;                 /* devinfo_fw() */
    const char *pack;               /* pack_stamp_version(): "" without a card pack */
    const char *chip;               /* "ESP32-S31" (else "?") */
    uint16_t chip_rev;              /* esp_chip_info revision, MXX: 1 = v0.1 */
    uint8_t cores;
    uint32_t flash_bytes;           /* esp_flash_get_size (0: unread) */
    uint32_t app_part, app_image;   /* the app partition's size, the running image's length (0: unread) */
    uint32_t fonts_part, nvs_part;  /* the font and settings partitions' sizes (0: none) */
    uint16_t lcd_w, lcd_h;
    bool round;                     /* BSP_LCD_ROUND */
    const char *dac;                /* "PCM5102A" (round), "CS43131" (FakePod, the chip answered); NULL: the FakePod's CS43131 did not answer */
    devinfo_hw_t imu, touch, haptic, mic, pmu, rtc;   /* no LED-ring row: the round board's ring is drawn on the screen (ui/ledrim.c), not a part */
} devinfo_static_t;
void devinfo_static(devinfo_static_t *s);
/* app_main: what the boot's own init calls answered (bsp_touch_start, bsp_haptic_init), so the page does not probe the bus again */
typedef enum { DI_BOOT_TOUCH, DI_BOOT_HAPTIC } devinfo_boot_t;
void devinfo_boot_note(devinfo_boot_t what, esp_err_t rc);
/* app_main (the main task: an internal-RAM stack) once at boot: the running image's length from its headers in flash. A direct flash read disables the caches, which a
 * PSRAM-stack task (LVGL, console) must never do; devinfo_static only returns the kept value (app_image 0 when this did not run, e.g. the other boot modes). */
void devinfo_boot_read(void);

/* ---- every 2 s (LVGL task: the library, the output record and the Bluetooth service are the LVGL task's) ---- */
#define DI_LINE 192
typedef struct {
    int batt_pct;                   /* -1: no gauge (round board) / no cell / not read yet */
    int batt_mv;                    /* -1: no gauge */
    pc_power_t pwr;                 /* power_svc_state: USB / battery / unknown */
    bool charging;
    int brightness;                 /* cfg_brightness, percent */
    int rotation;                   /* cfg_rotation: 0 upright, 1 turned 180 */
    int volume;                     /* app_volume: the current output's */
    pc_vout_t out;                  /* vol_out_current: wired / Bluetooth / broadcast / speaker / USB DAC */
    pc_outstat_t os;                /* out_status_get: what plays (kind NONE: nothing) */
    char wired[DI_LINE];            /* pc_os_live_wired of the wired chain, the screen's language (the same text as the wired-output page) */
    int dac_drive;                  /* bsp_audio_dac_drive: 0 = 1.0 V, 1 = 1.41 V, 2 = 1.73 V, 3 = not what boot wrote; -1 unknown / round board */
    devinfo_bt_t bt;
    const char *bt_status;          /* bt_svc_status */
    char bt_live[DI_LINE], bt_best[DI_LINE], bt_actual[DI_LINE];   /* pc_os_live_bt / pc_os_info_best / pc_os_info_actual of the headphones link (as console outstat) */
    const char *cast_name;          /* bt_svc_cast_name: "" without Auracast */
    devinfo_wifi_t wifi;
    devinfo_mem_t mem;
    int64_t uptime_s;
    int cpu_mhz;                    /* cpu_clock_mhz: the real clock */
    int songs, folders;             /* the library index (g_lib) */
} devinfo_cheap_t;                  /* about 1.1 KB: a caller keeps it static (PSRAM), not on a task stack */
void devinfo_cheap(devinfo_cheap_t *c);

/* ---- in the background ---- */
typedef struct {
    bool card;                      /* a card is mounted (else the card fields are 0 / NULL) */
    uint64_t card_bytes, card_free; /* card_hw_info; card_free is meaningful only when card_free_ok */
    bool card_free_ok;              /* the free count was read (f_getfree answered); false: show "unknown", not 0 */
    const char *card_fs;            /* "exFAT" / "FAT32" / ...; NULL: unknown */
    uint32_t card_khz;              /* the bus clock */
    bool temp_ok;                   /* the chip's temperature sensor answered (always false while DEVINFO_TEMP is 0, see devinfo.c; the page shows no row) */
    float temp_c;
    bool rtc;                       /* bsp_rtc_present */
    bool rtc_read;                  /* the read answered (else rtc_valid false and rtc_utc empty) */
    bool rtc_valid;                 /* the oscillator ran through and every field is in range */
    struct tm rtc_utc;              /* the chip's time (UTC), meaningful when rtc_valid */
} devinfo_exp_t;
/* LVGL task. false while a read runs (nothing queued) or no task could start. Otherwise done(e, ctx) is called on the LVGL task with e valid during the call only. */
bool devinfo_expensive_start(void (*done)(const devinfo_exp_t *e, void *ctx), void *ctx);
void devinfo_expensive_cancel(void *ctx);   /* LVGL task, the page leaving: done is not called for this ctx any more (the read itself runs to its end) */

void devinfo_console(const char *arg);      /* console `devinfo` (static and cheap, one APP devinfo line per field) and `devinfo exp` (the background read, printed when it lands) */
