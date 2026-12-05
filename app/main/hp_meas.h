// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <stdbool.h>
#include "esp_err.h"
#include "pc/pc_devinfo.h"
/* 裝置資訊頁 / Device info page: the headphone DC load measurement as a service (FakePod CS43131 HPLOAD through bsp_audio_hpload). The result is shown and dropped:
 * nothing is stored, one diag_log line is the only record. The audio task does the measuring (audio_svc_hpload), this service the pause around it. A playing source is paused for it and played on after; the headphone-detect pin is not trusted, so the
 * original polarity is measured first and the inverted one only when both channels came back UNREAD (pc_hpl_want_inverted: both said unplugged; a silent timeout
 * is FAIL and not retried) and that first run took under 3 s.
 * Time: normally 1-2 s, 2-4 s with the retry. Worst case, when the measurement block answers only at the end of its bounded waits: a run holds the audio task 6 s at most
 * (bsp_dac_hpload), the retry follows only a run under 3 s, so 9 s in all (+ the DAC's stop and restart per run, + up to 1 s waiting for the pause); a block that never
 * answers: 2 s, no retry (the trade-off notes). */
typedef struct {
    pc_hpl_ch_t ch[2];     /* left, right */
    bool inverted;         /* the shown values are from the inverted-detect run */
    bool paused_for_it;    /* it was playing: paused for the measurement, played on after */
    esp_err_t err;         /* ESP_OK; AUD_ERR_HPLOAD_SINK: another output carries the sound ("switch to the wired output", nothing measured); AUD_ERR_HPLOAD_BUSY: the audio
                            * task's queue was full or no memory, refused before anything was touched; ESP_ERR_INVALID_STATE: the DAC was not up;
                            * another: the DAC restart failed (muted until the next track starts it again) */
    int ms;                /* the whole measurement, pause and resume included */
} hp_meas_result_t;
bool hp_meas_supported(void);   /* the square panel with its CS43131 present (not the PCM5102 variant) */
/* LVGL task. false while one runs (nothing queued). Otherwise a short-lived task (core 0, low priority) measures and done(r, ctx) is called on the LVGL task; r is valid during
 * the call only. Normally 1-2 s (see the worst case above). */
bool hp_meas_start(void (*done)(const hp_meas_result_t *r, void *ctx), void *ctx);
void hp_meas_cancel(void *ctx);   /* LVGL task, the page leaving: done is not called for this ctx any more (the measurement itself runs to its end) */
bool hp_meas_busy(void);          /* any task */
