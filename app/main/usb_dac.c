// SPDX-License-Identifier: LGPL-2.1-or-later
/* USB DAC (the dongle DAC): USB Audio Class 2 host, playback only. Ported 2026-12-03 from uac_host.c of the sibling project NightStandNano
 * (the owner's own project, LGPL-2.1-or-later; renamed usb_dac_, the HID headset-key reader and the rate-test hook left out).
 * Changes from there: the PCM comes in through usb_dac_sink (the audio task's aud_sink_fn, float) into a PSRAM ring instead of a pull
 * callback; one "dac" task owns every device operation (attach, gone, start / stop streaming, SET_CUR), the sink only posts to it;
 * task stacks in PSRAM (no flash writes on them; console.c / audio_svc.c do the same).
 * Descriptor walk, GET_RANGE, SET_CUR and the ISO OUT stream (6 transfers x 16 microframes, ~12 ms in flight) are NightStandNano's.
 * USB DAC plan Task 4: the DAC's GET_RANGE becomes a pc_dac_caps_t (usb_dac_rates) the audio task plans with (the native rate when the DAC takes it);
 * a stereo 24-bit alt (3- or 4-byte slots) is preferred and the sink then writes S24 (16-bit-only DACs keep S16); the ring holds left-justified 32-bit samples. */
#include "usb_dac.h"
#include "audio_svc.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "usb/usb_host.h"
#include "pc/pc_mix.h"
#include "pc/pc_pipe_rules.h"
#include "out_pick.h"

static const char *TAG = "usbdac";

#define ISO_PKTS      16            /* packets per transfer: 16 microframes = 2 ms at high speed */
#define ISO_XFERS     6             /* transfers in flight: ~12 ms of audio queued in the host */
#define PKT_MAX_FR    64            /* frames of one microframe at most (384 kHz = 48) */
#define RING_FR       16384u        /* stereo frames in the PSRAM ring (left-justified int32: 128 KB); power of two */
#define RING_MS       60            /* the sink fills the ring up to this much audio (the latency it adds), at most RING_FR - 1 frames */
#define SINK_WAIT_MS  30            /* ring full: wait this long at most, then drop the rest of the block */
#define UAC_SET_CUR   0x01
#define UAC_RANGE     0x02
#define CS_SAM_FREQ   0x01
/* tasks: NightStandNano's priorities (USB lib 10, client 9, dac 5), core 0; JukeDial's audio is on core 1 (audio_svc.c), Bluedroid above (19 / 20) */
#define PRIO_LIB      10
#define PRIO_CLIENT   9
#define PRIO_DAC      5

typedef struct { uint8_t ifn, alt, ep; uint16_t mps; uint8_t channels, subslot, bits, interval; } as_alt_t;   /* interval: the OUT endpoint's bInterval */
typedef struct { uint32_t mn, mx, step; } rate_range_t;
typedef struct { uint8_t kind, addr; uint32_t rate; } dac_msg_t;
enum { MSG_ATTACH, MSG_GONE, MSG_PLAY, MSG_RESCAN };
enum { WHY_NONE, WHY_NOAUDIO, WHY_NOALT, WHY_SPEED };   /* WHY_SPEED (fix wave): not high speed, or a bInterval other than 1 (the stream sends every microframe) */

static usb_dac_event_fn s_on_change;
static usb_host_client_handle_t s_cli;
static usb_device_handle_t s_dev;
static QueueHandle_t s_q;                       /* dac_msg_t: from the client callback (attach / gone) and the sink (play at a rate) */
static SemaphoreHandle_t s_ctl_done, s_space;   /* a control transfer finished; the stream took frames out of the ring */
static as_alt_t s_alt;
static uint8_t s_ac_if, s_as_if, s_clock;            /* zero-initialised: .bss goes to PSRAM (linker.lf), .data would not */
static uint16_t s_vid, s_pid;
static char s_product[48];
static uint8_t s_why;                           /* an attached device that is not a DAC: no audio class / no playback alt */
static rate_range_t s_rng[16];                  /* the clock's advertised sample rates (GET_RANGE) */
static int s_nrng;
static uint32_t s_rate_min, s_rate_max;
/* Task 4: the rates for the audio task's plan (usb_dac_rates), two sets used in turn: an attach fills the one the audio task was NOT handed last, so the
 * set it may still read (until the LVGL task switches the output away) never changes under it */
#define RATES_N 24
static EXT_RAM_BSS_ATTR pc_dac_caps_t s_caps[2];
static EXT_RAM_BSS_ATTR uint32_t s_caps_list[2][RATES_N];
static EXT_RAM_BSS_ATTR uint8_t s_caps_cur;
static volatile bool s_live;                    /* a DAC is attached and parsed: the sink may write */
static volatile bool s_streaming, s_stop;
static usb_transfer_t *s_xfer[ISO_XFERS];
static int s_inflight;                          /* transfers handed to the host and not yet back: __atomic only (dac task and client task) */
static uint32_t s_rate, s_acc;                  /* the streaming rate; the microframe accumulator */
static volatile uint32_t s_done, s_bad, s_drops;   /* ISO transfers completed / failed; frames the sink dropped */
static volatile uint32_t s_hot;                    /* blocks written as silence: computed at unity or the first after a unity one (audio_svc_block_hot) */
/* the ring: written by the sink (audio task) only, read by the stream (client task) only; the dac task moves s_rd while the stream is stopped */
static int32_t *s_ring;                          /* left-justified: S16 << 16 or S24 << 8 (s_alt.bits decides at the sink) */
static volatile uint32_t s_wr, s_rd;            /* frame counters, wrapping */
static volatile uint32_t s_want;                /* the rate the sink asked the dac task for (0 = not yet: start lazily on the first block) */
static volatile uint32_t s_flush_at;            /* s_wr when the rate changed: frames before it are at the old rate */
static volatile uint32_t s_bad_rate;            /* the dac refused this rate: the sink drops it without asking again */
/* USB DAC fix wave. State: PSRAM (EXT_RAM_BSS_ATTR, zero-initialised), 0 B internal */
#define EXCL_N 8
static EXT_RAM_BSS_ATTR uint32_t s_excl[EXCL_N];        /* rates the DAC refused at SET_CUR / read-back (until the next attach): left out of usb_dac_rates, so the plan converts */
static EXT_RAM_BSS_ATTR uint8_t s_nexcl;
static EXT_RAM_BSS_ATTR uint32_t s_ceil;                /* the ceiling build_rates was last given (Task 4 fix 1; 0 = the endpoint's) */
static EXT_RAM_BSS_ATTR volatile bool s_stuck;          /* the stream cannot start on this device at any rate (transfers leaked at a stop, or the claim failed): until it is unplugged */
static EXT_RAM_BSS_ATTR usb_transfer_t *s_leak[ISO_XFERS];   /* the leaked ISO transfers: freed at the unplug once the host gave them all back */
static EXT_RAM_BSS_ATTR usb_transfer_t *volatile s_ctl_cur;  /* the control transfer ctl() waits for (ctl_cb gives the semaphore only for it) */
static EXT_RAM_BSS_ATTR bool s_ctl_leak_told;

/* ---- control transfers (synchronous, from the dac task, never from the client task) ---- */
static void ctl_cb(usb_transfer_t *t) { if (__atomic_load_n(&s_ctl_cur, __ATOMIC_ACQUIRE) == t) xSemaphoreGive(s_ctl_done); }   /* a late completion of a leaked one gives nothing */

static esp_err_t ctl(uint8_t reqtype, uint8_t req, uint16_t val, uint16_t idx, void *data, uint16_t len)
{
    usb_transfer_t *t;
    esp_err_t e = usb_host_transfer_alloc(sizeof(usb_setup_packet_t) + len, 0, &t);
    if (e != ESP_OK) return e;
    usb_setup_packet_t *sp = (usb_setup_packet_t *)t->data_buffer;
    *sp = (usb_setup_packet_t){ .bmRequestType = reqtype, .bRequest = req, .wValue = val, .wIndex = idx, .wLength = len };
    if (!(reqtype & 0x80) && len) memcpy(t->data_buffer + sizeof *sp, data, len);
    t->num_bytes = sizeof *sp + len;
    t->device_handle = s_dev; t->bEndpointAddress = 0; t->callback = ctl_cb; t->context = NULL; t->timeout_ms = 1000;
    xSemaphoreTake(s_ctl_done, 0);
    __atomic_store_n(&s_ctl_cur, t, __ATOMIC_RELEASE);
    e = usb_host_transfer_submit_control(s_cli, t);
    if (e == ESP_OK) {
        if (xSemaphoreTake(s_ctl_done, pdMS_TO_TICKS(1500)) != pdTRUE) {
            /* fix wave: it may still be queued in the host (urb_free has no in-flight check): leaked, never freed (the ISO stop's rule) */
            __atomic_store_n(&s_ctl_cur, NULL, __ATOMIC_RELEASE);
            if (!s_ctl_leak_told) { s_ctl_leak_told = true; ESP_LOGE(TAG, "control transfer timed out: leaked"); printf("APP usbdac ctl leaked req=0x%02x\n", req); }
            return ESP_ERR_TIMEOUT;
        }
        else if (t->status != USB_TRANSFER_STATUS_COMPLETED) e = ESP_FAIL;
        else if ((reqtype & 0x80) && len) {
            size_t got = t->actual_num_bytes > (int)sizeof *sp ? (size_t)t->actual_num_bytes - sizeof *sp : 0;
            memcpy(data, t->data_buffer + sizeof *sp, got < len ? got : len);
        }
    }
    __atomic_store_n(&s_ctl_cur, NULL, __ATOMIC_RELEASE);
    usb_host_transfer_free(t);
    return e;
}

/* ---- descriptor walk ---- */
/* the alt to play on: stereo 24-bit (3- or 4-byte slots) first (Task 4), then stereo 16-bit, then any other OUT alt (converted from the ring's 32-bit samples) */
static int alt_rank(const as_alt_t *a)
{
    if (a->channels != 2) return 0;
    if (a->bits == 24 && (a->subslot == 3 || a->subslot == 4)) return 3;
    if (a->bits == 32 && a->subslot == 4) return 2;      /* we have 24 bits to give: the low byte is zero */
    return a->subslot == 2 && a->bits == 16 ? 1 : 0;
}
static void alt_close(const as_alt_t *cand, as_alt_t *best, bool *best_ok)
{
    if (!cand->ep || !cand->channels) return;
    if (!*best_ok || alt_rank(cand) > alt_rank(best)) { *best = *cand; *best_ok = true; }
}
static bool parse_config(const uint8_t *p, size_t total)
{
    uint8_t cur_cls = 0, cur_sub = 0, usb_in_clock = 0;
    as_alt_t cand = { 0 }, best = { 0 };
    bool have_cand = false, best_ok = false, audio = false;
    for (size_t o = 0; o + 2 <= total && p[o] >= 2; o += p[o]) {
        const uint8_t *d = p + o; uint8_t len = d[0], type = d[1];
        if (type == 0x04 && len >= 9) {                          /* interface */
            if (have_cand) alt_close(&cand, &best, &best_ok);
            cur_cls = d[5]; cur_sub = d[6];
            have_cand = false;
            if (cur_cls == 1) audio = true;
            if (cur_cls == 1 && cur_sub == 2 && d[4] >= 1) {   /* 2 endpoints = asynchronous: data OUT + feedback IN (the IN one is skipped below) */
                cand = (as_alt_t){ .ifn = d[2], .alt = d[3] }; have_cand = true; }
            if (cur_cls == 1 && cur_sub == 1) s_ac_if = d[2];
        } else if (type == 0x24 && cur_cls == 1 && len >= 4) {   /* class-specific */
            uint8_t sub = d[2];
            if (cur_sub == 1 && sub == 0x02 && len >= 8 && (d[4] | d[5] << 8) == 0x0101) usb_in_clock = d[7];   /* input terminal, USB streaming */
            else if (cur_sub == 1 && sub == 0x0a && !s_clock) s_clock = d[3];                                      /* clock source */
            else if (cur_sub == 2 && have_cand && sub == 0x01 && len >= 11) cand.channels = d[10];                 /* AS_GENERAL */
            else if (cur_sub == 2 && have_cand && sub == 0x02 && len >= 6) { cand.subslot = d[4]; cand.bits = d[5]; }  /* FORMAT_TYPE I */
        } else if (type == 0x05 && have_cand && len >= 7 && !(d[2] & 0x80)) {   /* OUT endpoint of the candidate alt */
            cand.ep = d[2]; cand.mps = d[4] | (d[5] & 0x07) << 8; cand.interval = d[6];
        }
    }
    if (have_cand) alt_close(&cand, &best, &best_ok);
    if (usb_in_clock) s_clock = usb_in_clock;
    s_why = !audio ? WHY_NOAUDIO : !best_ok ? WHY_NOALT : WHY_NONE;
    if (best_ok) { s_alt = best; s_as_if = best.ifn; }
    ESP_LOGI(TAG, "playback alt=%d ep=0x%02x mps=%d %dch %d-bit in %d-byte slots, clock id %d, AC if %d AS if %d",
             s_alt.alt, s_alt.ep, s_alt.mps, s_alt.channels, s_alt.bits, s_alt.subslot, s_clock, s_ac_if, s_as_if);
    return best_ok;
}

static void read_rate_range(void)
{
    uint8_t buf[2 + 12 * 16] = { 0 };
    s_nrng = 0; s_rate_min = s_rate_max = 0;
    esp_err_t e = ctl(0xA1, UAC_RANGE, CS_SAM_FREQ << 8, (s_clock << 8) | s_ac_if, buf, sizeof buf);
    if (e != ESP_OK) { ESP_LOGW(TAG, "clock GET_RANGE failed: %s", esp_err_to_name(e)); return; }
    int n = buf[0] | buf[1] << 8; if (n > 16) n = 16;
    uint32_t lo = 0xffffffff, hi = 0;
    for (int i = 0; i < n; i++) {
        const uint8_t *r = buf + 2 + i * 12;
        rate_range_t *g = &s_rng[s_nrng++];
        g->mn = r[0] | r[1] << 8 | r[2] << 16 | (uint32_t)r[3] << 24;
        g->mx = r[4] | r[5] << 8 | r[6] << 16 | (uint32_t)r[7] << 24;
        g->step = r[8] | r[9] << 8 | r[10] << 16 | (uint32_t)r[11] << 24;
        ESP_LOGI(TAG, "  rate range %lu..%lu step %lu", (unsigned long)g->mn, (unsigned long)g->mx, (unsigned long)g->step);
        if (g->mn < lo) lo = g->mn;
        if (g->mx > hi) hi = g->mx;
    }
    s_rate_min = n ? lo : 0; s_rate_max = hi;
}

static const uint32_t STD_RATES[] = { 8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000, 88200, 96000, 176400, 192000, 352800, 384000 };
static uint32_t ep_max_rate(void);
/* Task 4: the advertised ranges as the plan's rate set (pc_dac_caps_t): a single rate (min == max) goes in the list; a range with a step of 0 / 1 is
 * the set's one continuous range (the first one; a later one adds its standard rates to the list); a stepped range adds the standard rates on its steps.
 * The ceiling is usb_dac_max_rate (what the endpoint carries). No answer from the clock: today's sink (any rate up to 48k). Called on the dac task at attach. */
static bool excluded(uint32_t r) { for (int i = 0; i < s_nexcl; i++) if (s_excl[i] == r) return true; return false; }
static void add_rate(uint32_t *l, int *n, uint32_t r) { if (*n < RATES_N && !excluded(r)) l[(*n)++] = r; }
static void build_rates(uint32_t ceiling)   /* ceiling 0: what the endpoint carries; else at most that (fix 1: below a rate that could not stream) */
{
    const uint8_t k = s_caps_cur ^ 1;
    pc_dac_caps_t *c = &s_caps[k];
    uint32_t *l = s_caps_list[k];
    int n = 0;
    s_ceil = ceiling;
    memset(c, 0, sizeof *c);
    c->max = ep_max_rate();
    if (ceiling && c->max > ceiling) c->max = ceiling;
    if (!s_nrng) { c->any_lo = 1; c->any_hi = 48000; c->max = 48000; }
    for (int i = 0; i < s_nrng; i++) {
        const rate_range_t *g = &s_rng[i];
        if (g->mn == g->mx) { add_rate(l, &n, g->mn); continue; }
        if (g->step <= 1 && !c->any_hi) { c->any_lo = g->mn; c->any_hi = g->mx; continue; }
        for (unsigned j = 0; j < sizeof STD_RATES / sizeof *STD_RATES; j++) {   /* the standard rates within it */
            const uint32_t r = STD_RATES[j];
            if (r >= g->mn && r <= g->mx && (g->step <= 1 || (r - g->mn) % g->step == 0)) add_rate(l, &n, r);
        }
    }
    if (s_nexcl && c->any_hi) {                     /* fix wave: a refused rate inside the continuous range: the range becomes its standard rates without it */
        for (unsigned j = 0; j < sizeof STD_RATES / sizeof *STD_RATES; j++) if (STD_RATES[j] >= c->any_lo && STD_RATES[j] <= c->any_hi) add_rate(l, &n, STD_RATES[j]);
        c->any_lo = c->any_hi = 0;
    }
    c->list = l;
    c->n = (uint8_t)n;
    __atomic_store_n(&s_caps_cur, k, __ATOMIC_RELEASE);
}

/* ---- the ring ---- */
static uint32_t ring_fill(void) { return __atomic_load_n(&s_wr, __ATOMIC_ACQUIRE) - __atomic_load_n(&s_rd, __ATOMIC_ACQUIRE); }
static uint32_t ring_limit(uint32_t rate)
{
    uint32_t l = rate * RING_MS / 1000;
    return l < RING_FR - 1 ? l : RING_FR - 1;
}
static int ring_get(int32_t *dst, int frames)   /* the stream's side */
{
    uint32_t rd = __atomic_load_n(&s_rd, __ATOMIC_RELAXED), have = __atomic_load_n(&s_wr, __ATOMIC_ACQUIRE) - rd;
    int n = (uint32_t)frames < have ? frames : (int)have;
    for (int i = 0; i < n; i++) { uint32_t k = ((rd + i) & (RING_FR - 1)) * 2; dst[i * 2] = s_ring[k]; dst[i * 2 + 1] = s_ring[k + 1]; }
    __atomic_store_n(&s_rd, rd + n, __ATOMIC_RELEASE);
    return n;
}

/* ---- ISO streaming ---- */
static int inflight(void) { return __atomic_load_n(&s_inflight, __ATOMIC_ACQUIRE); }
static void inflight_sub(void) { __atomic_sub_fetch(&s_inflight, 1, __ATOMIC_ACQ_REL); }

/* left-justified int32 -> int16, rounded. A sample whose low 16 bits are zero (every 16-bit source, silence) is exact; any other gets TPDF dither
 * (two uniform 16-bit values) so the truncation error is noise, not distortion. Same as NightStandNano's nsn_s32_to_s16. */
static int16_t s32_to_s16(int32_t v, uint32_t *rng)
{
    int64_t x = v;
    if (v & 0xFFFF) {
        uint32_t r = *rng; r ^= r << 13; r ^= r >> 17; r ^= r << 5; *rng = r;
        x += (int64_t)(r & 0xFFFF) + (int64_t)(r >> 16) - 65536;
    }
    x = (x + 0x8000) >> 16;
    return x > 32767 ? 32767 : x < -32768 ? -32768 : (int16_t)x;
}

/* the next 2 ms of the ring into t (the stream's reader side: only stream_start before any submit, then only iso_cb) */
static void fill(usb_transfer_t *t)
{
    const int ch = s_alt.channels, slot = s_alt.subslot;
    int total = 0, total_frames = 0;
    int32_t src[PKT_MAX_FR * 2];
    static uint32_t rng = 0x9E3779B9u;               /* dither state of a 16-bit alt (the one reader's) */
    uint8_t *out = t->data_buffer;
    for (int i = 0; i < ISO_PKTS; i++) {
        s_acc += s_rate;
        int frames = s_acc / 8000; s_acc %= 8000;
        if (frames > PKT_MAX_FR) frames = PKT_MAX_FR;
        int got = ring_get(src, frames);
        if (got < frames) memset(src + got * 2, 0, (size_t)(frames - got) * 2 * sizeof(int32_t));   /* under-run: silence */
        int bytes = frames * ch * slot;
        for (int f = 0; f < frames; f++) {            /* stereo left-justified 32-bit in -> the DAC's slot format (little-endian, the top bytes) */
            for (int c = 0; c < ch; c++) {
                uint32_t v = (uint32_t)src[f * 2 + (c & 1)];
                if (slot == 2) { int16_t h = s32_to_s16((int32_t)v, &rng); out[0] = (uint8_t)h; out[1] = (uint8_t)(h >> 8); out += 2; }
                else if (slot == 3) { out[0] = v >> 8; out[1] = v >> 16; out[2] = v >> 24; out += 3; }
                else { out[0] = v; out[1] = v >> 8; out[2] = v >> 16; out[3] = v >> 24; out += 4; }
            }
        }
        t->isoc_packet_desc[i].num_bytes = bytes;
        total += bytes; total_frames += frames;
    }
    t->num_bytes = total;
    if (total_frames) xSemaphoreGive(s_space);
}

/* a resubmitted transfer stays counted: s_inflight only drops when one comes back for good, so stream_stop never sees 0 while one is queued */
static void iso_cb(usb_transfer_t *t)
{
    s_done++;
    if (t->status != USB_TRANSFER_STATUS_COMPLETED) s_bad++;
    if (s_stop || t->status == USB_TRANSFER_STATUS_NO_DEVICE || t->status == USB_TRANSFER_STATUS_CANCELED) { inflight_sub(); return; }
    if (t->status != USB_TRANSFER_STATUS_COMPLETED) ESP_LOGW(TAG, "iso status %d", t->status);
    fill(t);
    if (usb_host_transfer_submit(t) != ESP_OK) inflight_sub();
}

static void stream_stop(void)
{
    s_stop = true;
    if (s_dev) { usb_host_endpoint_halt(s_dev, s_alt.ep); usb_host_endpoint_flush(s_dev, s_alt.ep); }
    for (int i = 0; i < 100 && inflight() > 0; i++) vTaskDelay(pdMS_TO_TICKS(5));
    int left = inflight();
    if (left > 0) {   /* a transfer the host still holds must not be freed (urb_free has no in-flight check): leak them all, keep the interface */
        ESP_LOGE(TAG, "stop: %d transfer(s) still queued after 500 ms: leaked, interface kept", left);
        printf("APP usbdac stop leaked=%d\n", left);
        for (int i = 0; i < ISO_XFERS; i++) { s_leak[i] = s_xfer[i]; s_xfer[i] = NULL; }   /* not freed here: a later stream_start / stop cannot free them either; on_gone frees them once the host gave them back */
        s_streaming = false;
        s_stuck = true;                             /* fix wave: the interface stays claimed, no rate can start on this device until it is unplugged */
        return;
    }
    for (int i = 0; i < ISO_XFERS; i++) if (s_xfer[i]) { usb_host_transfer_free(s_xfer[i]); s_xfer[i] = NULL; }
    if (s_dev && s_streaming) {
        usb_host_endpoint_clear(s_dev, s_alt.ep);
        if (s_live && ctl(0x01, 0x0B, 0, s_as_if, NULL, 0) != ESP_OK) ESP_LOGW(TAG, "SET_INTERFACE alt 0 failed");   /* back to the idle alt (not when the device is gone: it would only time out) */
        usb_host_interface_release(s_cli, s_dev, s_as_if);
    }
    s_streaming = false;
}

static esp_err_t stream_start(uint32_t rate)
{
    if (!s_live || !s_dev || s_streaming) return ESP_ERR_INVALID_STATE;
    uint32_t need = (rate + 7999) / 8000 * s_alt.channels * s_alt.subslot;
    if (need > s_alt.mps || (rate + 7999) / 8000 > PKT_MAX_FR) {   /* a microframe's worth of this rate does not fit the endpoint */
        ESP_LOGE(TAG, "%lu Hz needs %lu bytes per microframe, the endpoint takes %d", (unsigned long)rate, (unsigned long)need, s_alt.mps);
        return ESP_ERR_NOT_SUPPORTED;
    }
    uint8_t r[4] = { rate, rate >> 8, rate >> 16, rate >> 24 };
    esp_err_t e = ctl(0x21, UAC_SET_CUR, CS_SAM_FREQ << 8, (s_clock << 8) | s_ac_if, r, 4);
    if (e != ESP_OK) { ESP_LOGE(TAG, "set rate %lu failed: %s", (unsigned long)rate, esp_err_to_name(e)); return e; }
    uint8_t chk[4] = { 0 };
    if (ctl(0xA1, UAC_SET_CUR, CS_SAM_FREQ << 8, (s_clock << 8) | s_ac_if, chk, 4) == ESP_OK) {   /* GET_CUR (no answer: trusted, as before) */
        const uint32_t now = chk[0] | chk[1] << 8 | chk[2] << 16 | (uint32_t)chk[3] << 24;
        ESP_LOGI(TAG, "clock now %lu Hz", (unsigned long)now);
        if (now != rate) { ESP_LOGE(TAG, "clock reads %lu Hz after a set to %lu: refused", (unsigned long)now, (unsigned long)rate); return ESP_ERR_INVALID_RESPONSE; }   /* fix wave: a read-back that differs is a refusal */
    }
    e = usb_host_interface_claim(s_cli, s_dev, s_as_if, s_alt.alt);
    if (e != ESP_OK) { ESP_LOGE(TAG, "claim AS interface failed: %s", esp_err_to_name(e)); s_stuck = true; return e; }   /* fix wave: no rate can stream on this device */
    /* usb_host_interface_claim only allocates the pipes: the DAC is told to switch to the streaming alt by SET_INTERFACE. Without it the isochronous
     * data goes to an endpoint the DAC has not enabled, and (seen on a DAWN PRO2 in NightStandNano) the DAC then stops answering on EP0 until a power cycle. */
    e = ctl(0x01, 0x0B, s_alt.alt, s_as_if, NULL, 0);
    if (e != ESP_OK) { ESP_LOGE(TAG, "SET_INTERFACE alt %d failed: %s", s_alt.alt, esp_err_to_name(e)); usb_host_interface_release(s_cli, s_dev, s_as_if); return e; }
    s_rate = rate; s_acc = 0; s_stop = false; __atomic_store_n(&s_inflight, 0, __ATOMIC_RELEASE);
    s_streaming = true;   /* stream_stop releases the interface from here on */
    for (int i = 0; i < ISO_XFERS; i++) {
        if (usb_host_transfer_alloc(ISO_PKTS * ((rate / 8000 + 1) * s_alt.channels * s_alt.subslot), ISO_PKTS, &s_xfer[i]) != ESP_OK) { e = ESP_ERR_NO_MEM; break; }
        usb_transfer_t *t = s_xfer[i];
        t->device_handle = s_dev; t->bEndpointAddress = s_alt.ep; t->callback = iso_cb; t->context = NULL; t->timeout_ms = 0;
    }
    if (e != ESP_OK) { stream_stop(); return e; }
    /* fill every buffer first, count them all, then submit: iso_cb (client task, higher priority) only ever sees a fully set-up stream,
     * and from the first submit on it is the ring's only reader */
    for (int i = 0; i < ISO_XFERS; i++) fill(s_xfer[i]);
    __atomic_store_n(&s_inflight, ISO_XFERS, __ATOMIC_RELEASE);
    for (int i = 0; i < ISO_XFERS; i++) if (usb_host_transfer_submit(s_xfer[i]) != ESP_OK) inflight_sub();
    ESP_LOGI(TAG, "streaming %lu Hz, %d transfers in flight", (unsigned long)rate, inflight());
    return ESP_OK;
}

static void do_play(uint32_t rate)
{
    if (!s_live) return;
    if (s_streaming && s_rate == rate) return;
    if (s_streaming) stream_stop();
    uint32_t f = s_flush_at;                       /* what was queued at the old rate is not played at the new one */
    if ((int32_t)(f - s_rd) > 0) __atomic_store_n(&s_rd, f, __ATOMIC_RELEASE);
    esp_err_t e = s_stuck ? ESP_ERR_INVALID_STATE : stream_start(rate);
    s_bad_rate = e == ESP_OK ? 0 : rate;
    printf("APP usbdac play rate=%lu rc=%s\n", (unsigned long)rate, esp_err_to_name(e));
    if (e == ESP_OK) return;
    if (s_stuck) {                                 /* fix wave: permanent until it is unplugged: the player is told (out_pick: as a pull, pause and the next output) */
        out_pick_usb_refused_post(rate);
        return;
    }
    /* Task 4 fix 1: a hi-res rate the set offered but the stream cannot carry (no internal DMA heap for its ISO buffers: ~19 KB at 192k, ~38 KB at 384k
     * with 4-byte slots; or the endpoint): the other set gets a ceiling below it and the output is handed it again (on_change(true) while the DAC is
     * already in out_pick's list = "its rates changed"), so the audio task re-plans to the next halving instead of a silent track. Until the next attach. */
    if ((e == ESP_ERR_NO_MEM || e == ESP_ERR_NOT_SUPPORTED) && rate > 48000 && rate <= usb_dac_rates()->max) {
        build_rates(rate - 1);
        printf("APP usbdac ceiling=%lu after rate=%lu rc=%s\n", (unsigned long)usb_dac_rates()->max, (unsigned long)rate, esp_err_to_name(e));
        if (s_on_change) s_on_change(true);
    } else if (!excluded(rate) && s_nexcl < EXCL_N) {   /* fix wave: any other refusal (SET_CUR failed, the read-back differs, no buffers at <= 48k): the set without it, so the plan
                                                         * converts to a rate the DAC takes (the LOWRATE stage); nothing left that fits: the source is refused with its reason */
        s_excl[s_nexcl++] = rate;
        build_rates(s_ceil);
        printf("APP usbdac without rate=%lu rc=%s\n", (unsigned long)rate, esp_err_to_name(e));
        if (s_on_change) s_on_change(true);
    }
}

/* ---- the sink (audio task) ---- */
static bool post(uint8_t kind, uint8_t addr, uint32_t rate)
{
    dac_msg_t m = { .kind = kind, .addr = addr, .rate = rate };
    return xQueueSend(s_q, &m, 0) == pdTRUE;
}

static inline int32_t s16(float x)               /* S16 with clipping, left-justified */
{
    float v = x * 32768.0f;
    if (v >= 32767.0f) return (int32_t)32767 << 16;
    if (v <= -32768.0f) return INT32_MIN;
    return (int32_t)((uint32_t)(int32_t)lrintf(v) << 16);
}

/* fix wave: a dropped block still takes its own time (the DROP_WAIT rule): the audio task keeps real time instead of decoding the track away in silence */
static void drop_wait(int frames, uint32_t rate)
{
    const TickType_t t = pdMS_TO_TICKS(pc_sink_drop_ms(frames, rate));
    vTaskDelay(t ? t : 1);
}

void usb_dac_sink(const float *lr, int frames, uint32_t rate)
{
    if (frames <= 0) return;
    if (!s_live || !s_ring || !rate) { drop_wait(frames, rate); return; }
    if (rate != s_want) {                           /* the first block, or a new rate: the dac task (re)starts the stream */
        s_flush_at = __atomic_load_n(&s_wr, __ATOMIC_RELAXED);
        if (post(MSG_PLAY, 0, rate)) s_want = rate;
    }
    if (rate == s_bad_rate || s_stuck) { s_drops += frames; drop_wait(frames, rate); return; }
    const bool hot = audio_svc_block_hot();         /* never the headset's unity (or the ramp down from it) on the DAC: silence instead */
    if (hot) s_hot++;
    const uint32_t limit = ring_limit(rate);
    const bool deep = s_alt.bits >= 24;              /* a 24-bit alt: S24 with clipping, the wired path's pc_f32_to_s32 (Task 4); otherwise S16 as before */
    TickType_t t0 = xTaskGetTickCount(), wait = pdMS_TO_TICKS(SINK_WAIT_MS);
    int i = 0;
    while (i < frames && s_live) {
        uint32_t fill = ring_fill(), room = fill < limit ? limit - fill : 0;
        if (!room) {
            TickType_t el = xTaskGetTickCount() - t0;
            if (el >= wait || xSemaphoreTake(s_space, wait - el) != pdTRUE) break;
            continue;
        }
        uint32_t wr = __atomic_load_n(&s_wr, __ATOMIC_RELAXED);
        int n = (uint32_t)(frames - i) < room ? frames - i : (int)room;
        for (int k = 0; k < n; k++, i++) {
            uint32_t j = ((wr + k) & (RING_FR - 1)) * 2;
            if (hot) s_ring[j] = s_ring[j + 1] = 0;
            else if (deep) pc_f32_to_s32(lr + i * 2, s_ring + j, 2);
            else { s_ring[j] = s16(lr[i * 2]); s_ring[j + 1] = s16(lr[i * 2 + 1]); }
        }
        __atomic_store_n(&s_wr, wr + n, __ATOMIC_RELEASE);
    }
    if (i < frames) s_drops += frames - i;
}

/* ---- host plumbing ---- */
static void lib_task(void *arg)
{
    (void)arg;
    for (;;) {
        uint32_t flags;
        usb_host_lib_handle_events(portMAX_DELAY, &flags);
        if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) usb_host_device_free_all();
    }
}

static void client_cb(const usb_host_client_event_msg_t *m, void *arg)
{
    (void)arg;
    if (m->event == USB_HOST_CLIENT_EVENT_NEW_DEV) post(MSG_ATTACH, m->new_dev.address, 0);
    else post(MSG_GONE, 0, 0);
}

static void client_task(void *arg)
{
    (void)arg;
    for (;;) usb_host_client_handle_events(s_cli, portMAX_DELAY);
}

static void on_gone(void)
{
    bool was = s_live;
    s_live = false;
    xSemaphoreGive(s_space);                        /* a sink waiting for room returns */
    if (s_streaming) stream_stop();
    if (s_leak[0] || s_leak[1] || s_leak[2] || s_leak[3] || s_leak[4] || s_leak[5]) {   /* fix wave (T2 deferred): the device is gone, the host hands the leaked transfers back (NO_DEVICE) */
        for (int i = 0; i < 100 && inflight() > 0; i++) vTaskDelay(pdMS_TO_TICKS(5));
        if (inflight() == 0) {
            for (int i = 0; i < ISO_XFERS; i++) if (s_leak[i]) { usb_host_transfer_free(s_leak[i]); s_leak[i] = NULL; }
            if (s_dev) usb_host_interface_release(s_cli, s_dev, s_as_if);   /* then the close below works and a replug opens a fresh device */
            printf("APP usbdac leak freed\n");
        } else printf("APP usbdac leak kept=%d\n", inflight());   /* still held: kept forever (never freed while queued); the handle may stay open */
    }
    if (s_dev) { esp_err_t ce = usb_host_device_close(s_cli, s_dev); if (ce != ESP_OK) ESP_LOGW(TAG, "close: %s", esp_err_to_name(ce)); s_dev = NULL; }
    s_why = WHY_NONE; s_nrng = 0; s_rate_min = s_rate_max = 0; s_vid = s_pid = 0; s_product[0] = 0;
    s_stuck = false;
    printf("APP usbdac gone\n");
    if (was && s_on_change) s_on_change(false);
}

static void on_attach(uint8_t addr)
{
    if (usb_host_device_open(s_cli, addr, &s_dev) != ESP_OK) { ESP_LOGE(TAG, "open dev %d failed", addr); s_dev = NULL; return; }
    memset(&s_alt, 0, sizeof s_alt); s_clock = 0; s_ac_if = 0; s_as_if = 1; s_product[0] = 0; s_why = WHY_NOAUDIO;   /* until the walk says otherwise */
    const usb_device_desc_t *dd; usb_device_info_t di; const usb_config_desc_t *cd;
    usb_host_get_device_descriptor(s_dev, &dd); usb_host_device_info(s_dev, &di);
    s_vid = dd->idVendor; s_pid = dd->idProduct;
    if (di.str_desc_product) {
        int n = (di.str_desc_product->bLength - 2) / 2, i;
        for (i = 0; i < (int)sizeof s_product - 1 && i < n; i++) s_product[i] = di.str_desc_product->wData[i] < 128 ? (char)di.str_desc_product->wData[i] : '?';
        s_product[i] = 0;
    }
    bool ok = usb_host_get_active_config_descriptor(s_dev, &cd) == ESP_OK && parse_config((const uint8_t *)cd, cd->wTotalLength);
    if (ok && (di.speed != USB_SPEED_HIGH || s_alt.interval != 1)) {   /* fix wave: the stream sends one packet every high-speed microframe (8000 / s): a full-speed DAC or another interval is not played */
        ok = false; s_why = WHY_SPEED;
        printf("APP usbdac none reason=speed speed=%d interval=%d\n", (int)di.speed, s_alt.interval);
    }
    s_nexcl = 0; s_stuck = false;                   /* fix wave: a new device: nothing refused yet */
    if (ok) { read_rate_range(); build_rates(0); }
    s_want = 0; s_bad_rate = 0;                     /* the first sink block starts the stream */
    __atomic_store_n(&s_rd, __atomic_load_n(&s_wr, __ATOMIC_ACQUIRE), __ATOMIC_RELEASE);   /* nothing queued for an earlier device */
    s_live = ok;
    char info[96];
    usb_dac_info_line(info, sizeof info);
    printf("APP usbdac attach dac=%d %s\n", ok, info);
    if (ok && s_on_change) s_on_change(true);
}

/* a working DAC is left alone; otherwise the device the host holds is opened and read again (a device that was not ready, or whose attach event was missed) */
static void do_rescan(void)
{
    if (s_live) return;
    if (s_dev) on_gone();
    uint8_t addr[4]; int n = 0;
    if (usb_host_device_addr_list_fill(sizeof addr, addr, &n) != ESP_OK) n = 0;
    printf("APP usbdac rescan devices=%d\n", n);
    if (n > 0) on_attach(addr[0]);
}

static void dac_task(void *arg)
{
    (void)arg;
    dac_msg_t m;
    for (;;) {
        if (xQueueReceive(s_q, &m, portMAX_DELAY) != pdTRUE) continue;
        if (m.kind == MSG_ATTACH) { if (s_dev) on_gone(); on_attach(m.addr); }
        else if (m.kind == MSG_GONE) { if (s_dev) on_gone(); }
        else if (m.kind == MSG_PLAY) do_play(m.rate);
        else if (m.kind == MSG_RESCAN) do_rescan();
    }
}

esp_err_t usb_dac_start(usb_dac_event_fn on_change)
{
    if (s_q) return ESP_ERR_INVALID_STATE;
    s_on_change = on_change;
    s_ring = heap_caps_calloc(RING_FR * 2, sizeof(int32_t), MALLOC_CAP_SPIRAM);
    s_q = xQueueCreate(8, sizeof(dac_msg_t)); s_ctl_done = xSemaphoreCreateBinary(); s_space = xSemaphoreCreateBinary();
    if (!s_ring || !s_q || !s_ctl_done || !s_space) return ESP_ERR_NO_MEM;
    /* FIFO lines (4 bytes each): a DAC whose stream endpoint takes 776 bytes per microframe (DAWN PRO2) does not fit the default periodic FIFO (512 bytes) */
    const usb_host_config_t hc = { .intr_flags = ESP_INTR_FLAG_LEVEL1, .fifo_settings_custom = { .nptx_fifo_lines = 128, .ptx_fifo_lines = 256, .rx_fifo_lines = 130 } };
    esp_err_t e = usb_host_install(&hc);
    if (e != ESP_OK) return e;
    const usb_host_client_config_t cc = { .is_synchronous = false, .max_num_event_msg = 5, .async = { .client_event_callback = client_cb } };
    e = usb_host_client_register(&cc, &s_cli);
    if (e != ESP_OK) return e;
    /* PSRAM stacks: none of these writes flash (the project rules core_park / flash rules) */
    if (xTaskCreatePinnedToCoreWithCaps(lib_task, "usb_lib", 4096, NULL, PRIO_LIB, NULL, 0, MALLOC_CAP_SPIRAM) != pdPASS ||
        xTaskCreatePinnedToCoreWithCaps(client_task, "usb_cli", 4096, NULL, PRIO_CLIENT, NULL, 0, MALLOC_CAP_SPIRAM) != pdPASS ||
        xTaskCreatePinnedToCoreWithCaps(dac_task, "usb_dac", 6144, NULL, PRIO_DAC, NULL, 0, MALLOC_CAP_SPIRAM) != pdPASS) return ESP_ERR_NO_MEM;
    return ESP_OK;
}

bool usb_dac_present(void) { return s_live && s_dev != NULL; }

const pc_dac_caps_t *usb_dac_rates(void) { return &s_caps[__atomic_load_n(&s_caps_cur, __ATOMIC_ACQUIRE)]; }

uint32_t usb_dac_max_rate(void) { return usb_dac_present() ? ep_max_rate() : 48000; }

static uint32_t ep_max_rate(void)   /* the attached device's: also before s_live is set (build_rates) */
{
    uint32_t r = s_rate_max ? s_rate_max : 48000;
    uint32_t per = (uint32_t)s_alt.channels * s_alt.subslot, cap = per ? s_alt.mps / per : 0;   /* frames one microframe carries */
    if (cap > PKT_MAX_FR) cap = PKT_MAX_FR;
    if (cap && r > cap * 8000) r = cap * 8000;
    return r;
}

void usb_dac_info_line(char *buf, size_t n)
{
    if (!s_dev) { snprintf(buf, n, "-"); return; }
    char rates[32];
    if (s_nrng) snprintf(rates, sizeof rates, "%lu-%lu", (unsigned long)s_rate_min, (unsigned long)s_rate_max);
    else snprintf(rates, sizeof rates, "?");
    snprintf(buf, n, "%04x:%04x %s %s %dbit", s_vid, s_pid, s_product[0] ? s_product : "?", rates, s_alt.bits);
}

void usb_dac_status(usb_dac_status_t *o)
{
    memset(o, 0, sizeof *o);
    o->state = !s_dev ? USB_DAC_NONE : s_live ? USB_DAC_OK : s_why == WHY_SPEED ? USB_DAC_SPEED : s_why == WHY_NOALT ? USB_DAC_NOALT : USB_DAC_NOAUDIO;
    if (!s_dev) return;
    snprintf(o->product, sizeof o->product, "%s", s_product);
    o->vid = s_vid; o->pid = s_pid; o->bits = s_alt.bits; o->rate_min = s_rate_min; o->rate_max = s_rate_max;
}

void usb_dac_rescan(void)
{
    if (s_q) post(MSG_RESCAN, 0, 0);
}

void usb_dac_print(void)
{
    if (s_dev && !s_live) { printf("APP usbdac none reason=%s\n", s_why == WHY_SPEED ? "speed" : s_why == WHY_NOALT ? "noalt" : "noaudio"); return; }
    char info[96];
    usb_dac_info_line(info, sizeof info);
    printf("APP usbdac present=%d rate=%lu playing=%d xfers=%lu bad=%lu drops=%lu hot=%lu %s\n", usb_dac_present(), (unsigned long)(s_streaming ? s_rate : 0),
           s_streaming, (unsigned long)s_done, (unsigned long)s_bad, (unsigned long)s_drops, (unsigned long)s_hot, info);
}
