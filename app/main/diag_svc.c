// SPDX-License-Identifier: LGPL-2.1-or-later
/* header: diag_svc.h. All state is on the LVGL task (diag_log hands its line over), in one PSRAM block: no internal RAM, no lock. */
#include "diag_svc.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "audio_svc.h"
#include "bsp/bsp_audio.h"
#include "bsp/bsp_display.h"
#include "bsp/bsp_geom.h"
#include "bt_svc.h"
#include "cfg.h"
#include "devinfo.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "font.h"
#include "lvgl.h"
#include "pc/pc_diag.h"
#include "pc/pc_paths.h"
#include "pc/pc_spectrum.h"
#include "player_ctl.h"
#include "ui.h"
#include "wifi_svc.h"
#if BSP_HAS_PMU
#include "bsp/bsp_pmu.h"
#endif

#define PATH PC_LOGS_DIR "/diag.txt"
#define OLD PC_LOGS_DIR "/diag.old.txt"
#define BUF 8192
#define LINE 256
#define STAT_EVERY_MS 300000             /* an unchanged state is said again this often */
#define STAT_LOOK_S 5                    /* the state is looked at this often (the power chip is read over the touch panel's I2C bus), and at once on a pause / stop / start */
#define BT_SUM_MS 30000                  /* a phone may change the title with every lyric line: its stretches end by the clock */

EXT_RAM_BSS_ATTR static struct {
    volatile bool on;
    lv_timer_t *t;
    pc_diagbuf_t buf;
    bool urgent;
    int64_t last_write, last_stat, sum_from, last_pmu;
    int state, vbus;
    char stat[LINE], song[128];
    uint32_t songs, ticks;
    pc_diagspec_t spec;
    diag_view_t view;
    int lit_lo, lit_hi;
    float in_l, in_r, in_m;
} s;

bool diag_on(void) { return s.on; }
static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

static void line(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void line(const char *fmt, ...)       /* LVGL task */
{
    if (!s.on) return;
    char b[LINE];
    int n = snprintf(b, sizeof b, "%lld ", (long long)(now_ms() / 1000));
    va_list a;
    va_start(a, fmt);
    vsnprintf(b + n, sizeof b - (size_t)n, fmt, a);
    va_end(a);
    printf("APP diag %s\n", b);
    pc_diagbuf_add(&s.buf, b);
}

static void async_line(void *p)
{
    line("%s", (const char *)p);
    heap_caps_free(p);
}
void diag_log(const char *fmt, ...)
{
    if (!s.on) return;
    char *b = heap_caps_malloc(LINE, MALLOC_CAP_SPIRAM);
    if (!b) return;
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, LINE - 24, fmt, a);
    va_end(a);
    ui_async(async_line, b);
}

static void write_card(void)
{
    s.last_write = now_ms();                 /* also when it fails: a bad card is not hammered */
    if (!g_sd_ok || !s.buf.len) return;
    pc_int_mkdir(PC_LOGS_DIR);
    struct stat st;
    if (stat(PATH, &st) == 0 && st.st_size + (long)s.buf.len > DIAG_FILE_MAX) { remove(OLD); rename(PATH, OLD); }
    FILE *f = fopen(PATH, "a");
    if (!f) return;
    if (s.buf.lost) fprintf(f, "(%lu lines lost: the buffer was full)\n", (unsigned long)s.buf.lost);
    const size_t w = fwrite(s.buf.mem, 1, s.buf.len, f);
    fclose(f);
    printf("APP diag write bytes=%u ok=%d\n", (unsigned)s.buf.len, w == s.buf.len);
    pc_diagbuf_clear(&s.buf);
    s.urgent = false;
}

/* ---- what the device is like now ---- */
#if BSP_HAS_PMU
static void pmu_regs(const char *why)        /* every register block, read only: what differs between two states, or from another firmware */
{
    line("pmu dump why=%s", why);
    for (int base = 0; base < 0xA8; base += 8) {
        char h[3 * 8 + 1];
        int n = 0;
        for (int i = 0; i < 8; i++) {
            uint8_t v = 0;
            if (bsp_pmu_read((uint8_t)(base + i), &v) != ESP_OK) n += snprintf(h + n, sizeof h - (size_t)n, " --");
            else n += snprintf(h + n, sizeof h - (size_t)n, " %02x", v);
        }
        line("pmu %02x:%s", base, h);
    }
}
#endif

static void state_line(bool always)
{
    aud_status_t st;
    audio_svc_status(&st);
    aud_info_t a;
    audio_svc_info(&a);
    const now_ops_t *o = player_ctl_now();
    char key[LINE];
    int usb = -1;
    char pwr[80] = "";
#if BSP_HAS_PMU
    pc_axp_t x;
    if (bsp_pmu_battery(&x) == ESP_OK) { usb = x.vbus; snprintf(pwr, sizeof pwr, " chg=%s", pc_axp_chg_name(x.chg_state)); }
#endif
    snprintf(key, sizeof key, "stat usb=%d%s state=%d src=%d vol=%d src_rate=%lu out_rate=%lu bits=%u fmt=%s sink=%d drive=%d/%d bt=%d wifi=%d screen=%d",
             usb, pwr, st.state, o && o->playing() ? o->src : 0, audio_svc_volume_last(), (unsigned long)a.src_rate, (unsigned long)a.out_rate, (unsigned)a.out_bits,
             a.fmt ? a.fmt : "-", (int)a.sink, cfg_int("dac_fs", 0), bsp_audio_dac_drive(), (int)bt_svc_mode(), (int)wifi_svc_on(), (int)ui_screen_on());
    const bool changed = strcmp(key, s.stat) != 0;
    if (!always && !changed && now_ms() - s.last_stat < STAT_EVERY_MS) return;
    snprintf(s.stat, sizeof s.stat, "%s", key);
    s.last_stat = now_ms();
    devinfo_mem_t mem;   /* the device info reader's snapshot (devinfo.h) */
    devinfo_mem(&mem);
    line("%s underruns=%lu int_free=%u", key, (unsigned long)a.underruns_src, (unsigned)mem.int_free);
#if BSP_HAS_PMU
    if (usb >= 0 && s.vbus >= 0 && usb != s.vbus) pmu_regs(usb ? "usb-in" : "usb-out");
    if (usb >= 0) s.vbus = usb;
#endif
}

static void header(const char *why, int reset)
{
    line("== diag %s fw=%s board=%s reset=%d", why, devinfo_fw(), BSP_HAS_PMU ? "fakepod" : "round", reset);
    char f[LINE - 40];
    font_src_text(f, sizeof f);
    line("fonts %s", f);
#if BSP_HAS_PMU
    pmu_regs(why);
#endif
    state_line(true);
}

/* ---- the spectrum page ---- */
void diag_viz_frame(const diag_view_t *v, const float raw[64], const float *level, int x0, int y0, int x1, int y1)
{
    if (!s.on) return;
    if (s.spec.frames && (s.view.kind != v->kind || s.view.var != v->var || s.view.zoom != v->zoom || s.view.floor_db != v->floor_db)) diag_viz_flush("style");
    if (!s.spec.frames) { s.sum_from = now_ms(); s.lit_lo = s.lit_hi = -1; s.in_l = s.in_r = s.in_m = 0; audio_svc_diag_take(NULL, NULL, NULL); }
    s.view = *v;
    pc_diagspec_add(&s.spec, raw);
    if (x1 >= x0) pc_diagspec_rect(&s.spec, x0, y0, x1 - x0 + 1, y1 - y0 + 1);
    for (int i = 0; level && i < 64; i++)
        if (level[i] > 0.01f) {
            const int b = i * PC_DIAG_BANDS / 64;
            if (s.lit_lo < 0 || b < s.lit_lo) s.lit_lo = b;
            if (b > s.lit_hi) s.lit_hi = b;
        }
    float l, r, m;
    audio_svc_diag_take(&l, &r, &m);
    if (l > s.in_l) s.in_l = l;
    if (r > s.in_r) s.in_r = r;
    if (m > s.in_m) s.in_m = m;
}

static int dbfs(float v)                     /* a linear peak as whole dBFS, -99 for silence (no libm: halve and count) */
{
    if (v <= 0.0000158f) return -99;
    int d = 0;
    while (v < 0.891f && d > -99) { v *= 1.122f; d--; }
    return d;
}

void diag_viz_flush(const char *why)
{
    if (!s.on || !s.spec.frames) return;
    const pc_diagspec_t *p = &s.spec;
    line("viz why=%s kind=%s var=%d zoom=%d pic=%dx%d floor=%d frames=%lu secs=%lld song=%lu", why, s.view.kind, s.view.var, s.view.zoom, s.view.w, s.view.h,
         s.view.floor_db, (unsigned long)p->frames, (long long)((now_ms() - s.sum_from) / 1000), (unsigned long)s.songs);
    char pk[LINE - 60];
    pc_diagspec_peaks(p, pk, sizeof pk);
    line("viz peak_db(band0..31,40Hz..16kHz) %s", pk);
    int a = -1, b = -1, c = -1, d = -1;
    pc_diagspec_range(p, -89.0f, &a, &b);
    pc_diagspec_range(p, (float)s.view.floor_db, &c, &d);
    line("viz bands signal=%d..%d above_floor=%d..%d bars_lit=%d..%d redraw_x=%d..%d redraw_y=%d..%d lcd_err=%lu", a, b, c, d, s.lit_lo, s.lit_hi,
         p->x0, p->x1, p->y0, p->y1, (unsigned long)bsp_display_flush_errors());
    line("viz in peak L=%d R=%d (L+R)/2=%d dBFS", dbfs(s.in_l), dbfs(s.in_r), dbfs(s.in_m));
    pc_diagspec_reset(&s.spec);
}

/* ---- the clock: once a second ---- */
static void song_check(void)
{
    const now_ops_t *o = player_ctl_now();
    if (!o || !o->playing() || o->src != NOW_SRC_MP3 || !o->cover) return;   /* local songs only: a phone's titles are never recorded */
    char path[300] = "";
    uint32_t off = 0, len = 0;
    if (!o->cover(path, sizeof path, &off, &len) || !path[0]) return;
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    if (!strncmp(base, s.song, sizeof s.song - 1)) return;
    aud_info_t a;
    audio_svc_info(&a);
    if (!a.src_rate || !a.fmt) return;       /* not open yet: next second */
    diag_viz_flush("song");
    snprintf(s.song, sizeof s.song, "%s", base);
    aud_status_t st;
    audio_svc_status(&st);
    line("song=%lu file=%s fmt=%s bits=%u rate=%lu secs=%ld", (unsigned long)++s.songs, s.song, a.fmt, (unsigned)a.src_bits, (unsigned long)a.src_rate,
         (long)(st.len_ms > 0 ? st.len_ms / 1000 : -1));
}

static void tick(lv_timer_t *t)
{
    (void)t;
    if (!s.on) return;
    song_check();
    aud_status_t st;
    audio_svc_status(&st);
    bool look = ++s.ticks % STAT_LOOK_S == 0;
    if ((int)st.state != s.state) {
        look = true;
        if (s.state == AUD_PLAYING) { diag_viz_flush(st.state == AUD_PAUSED ? "pause" : "stop"); s.urgent = true; }
        s.state = (int)st.state;
    }
    const now_ops_t *o = player_ctl_now();
    if (s.spec.frames && o && o->src == NOW_SRC_BT && now_ms() - s.sum_from >= BT_SUM_MS) diag_viz_flush("30s");
    if (look) state_line(false);
    if (pc_diag_due(now_ms(), s.last_write, s.buf.len, s.buf.cap, s.urgent)) write_card();
}

static bool prepare(void)
{
    if (!s.buf.mem) {
        char *m = heap_caps_malloc(BUF, MALLOC_CAP_SPIRAM);
        if (!m) return false;
        pc_diagbuf_init(&s.buf, m, BUF);
    }
    return s.t != NULL;
}

static void begin(const char *why, int reset)
{
    if (!prepare()) return;
    lv_timer_resume(s.t);
    pc_diagspec_reset(&s.spec);
    s.state = -1;
    s.vbus = -1;
    s.stat[0] = s.song[0] = 0;
    s.songs = 0;
    s.urgent = false;
    s.last_write = now_ms();
    s.on = true;
    audio_svc_diag_levels(true);
    header(why, reset);
}

void diag_set(bool on)
{
    if (on == s.on) return;
    cfg_set_int("diag", on);
    if (on) { begin("on", -1); return; }
    diag_viz_flush("off");
    line("== diag off");
    write_card();
    s.on = false;
    audio_svc_diag_levels(false);
    if (s.t) lv_timer_pause(s.t);
}

void diag_start(int reset_reason)
{
    s.t = lv_timer_create(tick, 1000, NULL);       /* made at boot, as long as the app (a timer made from the settings page would count as that page's leak); paused while off */
    if (s.t) lv_timer_pause(s.t);
    if (cfg_int("diag", 0)) begin("boot", reset_reason);
}

void diag_flush_now(void)
{
    if (!s.on) return;
    diag_viz_flush("restart");
    line("restart or power-off");
    write_card();
}

void diag_print(void)
{
    if (!s.on) { printf("APP diag off\n"); return; }
    diag_viz_flush("asked");
    header("asked", -1);
    write_card();
}
