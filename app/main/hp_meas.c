// SPDX-License-Identifier: LGPL-2.1-or-later
/* The headphone DC load measurement for the device info page (hp_meas.h). The measurement itself runs on the audio task (audio_svc_hpload: between two blocks, so a play /
 * next / stop / rate switch / sink change is never inside it, and the sound comes back through the audio task's own unmute); this task only pauses, asks, resumes and
 * reports. The block path (pc_rv_block, the sink snapshot, the toy-sfx mix point) is not involved. */
#include "hp_meas.h"
#include <stdio.h>
#include "audio_svc.h"
#include "bsp/bsp_audio.h"   /* bsp_audio_dac_absent */
#include "bsp/bsp_geom.h"
#include "diag_svc.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ui.h"
#if !SIM
#include "esp_heap_caps.h"
#include "freertos/idf_additions.h"
#endif

#define RETRY_UNDER_MS 3000   /* the inverted retry only after a first run that took less (normally about 1 s): bounds the audio task's hold to 3 + 6 s (hp_meas.h) */
#define PAUSE_WAIT_MS 1000   /* the audio task takes a pause within one 10 ms block; a second is the most this waits before asking anyway (the audio task measures between blocks either way) */

static volatile bool s_busy;                                        /* set by hp_meas_start (LVGL task), cleared when the result is delivered (LVGL task): one result slot */
static void (*s_done)(const hp_meas_result_t *r, void *ctx);        /* LVGL task only (start, cancel, deliver) */
static void *s_ctx;
static hp_meas_result_t s_res;                                      /* written by the task before ui_async, read by deliver after: no overlap (busy until delivered, or ui_async failed) */

bool hp_meas_supported(void) { return !BSP_LCD_ROUND && !bsp_audio_dac_absent(); }
bool hp_meas_busy(void) { return s_busy; }

void hp_meas_cancel(void *ctx)
{
    if (ctx != s_ctx) return;
    s_done = NULL;
    s_ctx = NULL;
}

static void deliver(void *arg)
{
    (void)arg;
    const hp_meas_result_t r = s_res;
    void (*fn)(const hp_meas_result_t *, void *) = s_done;
    void *ctx = s_ctx;
    s_done = NULL;
    s_ctx = NULL;
    s_busy = false;
    if (fn) fn(&r, ctx);   /* a page that left cancelled its ctx: nothing touches its objects */
}

static void measure(bool inv, pc_hpl_ch_t ch[2], esp_err_t *err)
{
    aud_hpload_t h;
    const esp_err_t e = audio_svc_hpload(inv, &h);   /* on the audio task; this task waits */
    if (e != ESP_OK && *err == ESP_OK) *err = e;      /* the first error is the one to show (a failed restart leaves the DAC muted for the next track) */
    for (int i = 0; i < 2; i++) ch[i] = pc_hpl_classify(h.rc[i], h.ohm[i], h.flags[i]);
}

static void ch_text(pc_hpl_ch_t c, char *b, size_t n)   /* the serial / diagnostics line only: the raw value or the kind, no verdict */
{
    if (c.kind == PC_HPL_OHM) pc_fmt_ohm_x8(b, n, c.ohm_x8);
    else snprintf(b, n, "%s", c.kind == PC_HPL_OPEN ? "out_of_range" : c.kind == PC_HPL_UNREAD ? "unread" : "fail");
}

static void task(void *arg)
{
    (void)arg;
    const int64_t t0 = esp_timer_get_time();
    hp_meas_result_t r = { .err = ESP_OK };
    aud_status_t st;
    audio_svc_status(&st);
    if (audio_svc_sink_on()) {   /* Bluetooth / USB DAC / the broadcast carries the sound: the 3.5 mm output is not in use, nothing is paused or measured (the audio task checks again) */
        r.err = AUD_ERR_HPLOAD_SINK;
        for (int i = 0; i < 2; i++) r.ch[i] = (pc_hpl_ch_t){ PC_HPL_FAIL, 0 };
    } else {
        if (st.state == AUD_PLAYING && !audio_svc_paused()) {
            r.paused_for_it = true;
            audio_svc_pause(true);
            for (int w = 0; w < PAUSE_WAIT_MS / 10; w++) {   /* audio_svc_paused() is the command; the status says the audio task has taken it */
                audio_svc_status(&st);
                if (!audio_svc_paused() || st.state != AUD_PLAYING) break;   /* paused, or something else (a play, a stop) took over: measure now either way */
                vTaskDelay(pdMS_TO_TICKS(10));
            }
        }
        const int64_t m0 = esp_timer_get_time();
        measure(false, r.ch, &r.err);
        if (r.err == ESP_OK && pc_hpl_want_inverted(r.ch[0], r.ch[1]) && esp_timer_get_time() - m0 < RETRY_UNDER_MS * 1000LL) {
            r.inverted = true;
            measure(true, r.ch, &r.err);
        }
        if (r.paused_for_it && audio_svc_paused()) audio_svc_pause(false);   /* played on, unless a play / stop meanwhile already ended the pause */
    }
    r.ms = (int)((esp_timer_get_time() - t0) / 1000);
    char l[16], rr[16];
    ch_text(r.ch[0], l, sizeof l);
    ch_text(r.ch[1], rr, sizeof rr);
    printf("APP hpload L=%s R=%s inv=%d paused=%d err=%s ms=%d\n", l, rr, r.inverted, r.paused_for_it, esp_err_to_name(r.err), r.ms);
    diag_log("hpload L=%s R=%s inv=%d paused=%d err=%s ms=%d", l, rr, r.inverted, r.paused_for_it, esp_err_to_name(r.err), r.ms);
    s_res = r;
    if (!ui_async(deliver, NULL)) { printf("APP hpload result dropped (LVGL memory)\n"); s_busy = false; }   /* the page keeps waiting, but the next press can measure again */
#if SIM
    vTaskDelete(NULL);
#else
    vTaskDeleteWithCaps(NULL);
#endif
}

bool hp_meas_start(void (*done)(const hp_meas_result_t *r, void *ctx), void *ctx)
{
    if (s_busy || !hp_meas_supported()) return false;
    s_busy = true;
    s_done = done;
    s_ctx = ctx;
#if SIM
    const bool ok = xTaskCreatePinnedToCore(task, "hp_meas", 4096, NULL, 2, NULL, 0) == pdPASS;
#else
    const bool ok = xTaskCreatePinnedToCoreWithCaps(task, "hp_meas", 4096, NULL, 2, NULL, 0, MALLOC_CAP_SPIRAM) == pdPASS;   /* PSRAM stack (PSR): I2C to the DAC, printf, no flash write */
#endif
    if (!ok) { s_busy = false; s_done = NULL; s_ctx = NULL; printf("APP hpload no task\n"); }
    return ok;
}
