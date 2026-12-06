// SPDX-License-Identifier: LGPL-2.1-or-later
/* Song search (2026-12-06, an internal note): a T9 keypad over the song tree's current level (the folder with its sub-folders,
 * or the whole library from the music root). Two views in one page: the KEYPAD (the query line and a 3 x 4 ui_keypad: the letter pad or the zhuyin pad) and the RESULTS
 * (a titled, paged list). The matching is pc_search (player_core): the first scan covers the scope, each new key narrows the previous result, a backspace scans again;
 * a scope of more than SYNC_MAX songs is scanned SLICE songs a timer tick so the page never stalls. The candidates live in PSRAM and go with the page.
 * A key pressed again within MT_MS cycles its exact symbols (multi-tap); another key or MT_MS of quiet keeps the symbol. No count of matches is shown anywhere.
 * A result plays with the whole library as the pool (shuffle stays library-wide, sequential goes on after it) and the playing page opens as from the song tree. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "esp_attr.h"
#include "ui_theme.h"
#include "cfg.h"
#include "font.h"
#include "i18n.h"
#include "library_svc.h"
#include "mp3_ctl.h"
#include "psram_alloc.h"
#include "pc/pc_search.h"
#include "screens.h"
#include "ui_help.h"
#include "ui_kit.h"

#define PAGE_ROWS 10     /* results a page (about 8-10) */
#define SYNC_MAX  2000   /* a scan over at most this many songs runs at once; more: SLICE songs a timer tick */
#define SLICE     500
#define MT_MS     1000   /* multi-tap: the same key again within this long cycles the symbol */
#define NKEYS     12     /* 3 x 4 */
enum { K_BACKSPACE = 9, K_RESULTS = 11 };                       /* key indexes the two pads share; the letter pad: 0 = key 0 (the digits 0 and 1), 1..8 = keys 2..9, 10 = the pad switch; the zhuyin pad: 0..8 = its keys, 10 = the pad switch */
enum { CH_APPEND, CH_REPLACE, CH_FULL };

typedef struct {
    lv_obj_t *query, *pad, *keys[NKEYS], *list, *title;
    int folder, first, count;               /* the scope: tracks [first, first + count) */
    unsigned lib_gen;
    pc_srch_query_t q;
    int layout;                             /* PC_SK_LETTER / PC_SK_ZHUYIN */
    bool results;                           /* the results view is shown */
    int32_t *pre, *cur, *rank;              /* pre: the matches of the query without its last key (n_pre, valid while pre_ok); cur: of the whole query (n_cur), library order; rank: cur in display order */
    uint8_t *tier;
    int n_pre, n_cur;
    bool pre_ok;
    bool busy, from_pre;                    /* a scan in slices: from the scope or from pre, done up to pos */
    int pos;
    lv_timer_t *job, *mt;
    int mt_key, mt_step;                    /* multi-tap: the key being cycled (-1 none) and its step (0 = the key's class, k = its k-th symbol) */
    lv_obj_t *rows[PAGE_ROWS];              /* the song rows of the results page shown (console taps) */
    int nrows;
} srch_t;
EXT_RAM_BSS_ATTR static srch_t S;
EXT_RAM_BSS_ATTR static lv_obj_t *s_root;  /* the page (guarded): the console's commands act only while it lives */

static void free_arrays(void)
{
    psram_free(S.pre); psram_free(S.cur); psram_free(S.rank); psram_free(S.tier);
    S.pre = S.cur = S.rank = NULL; S.tier = NULL;
    S.n_pre = S.n_cur = 0; S.pre_ok = false; S.busy = false;
}

/* the scope of `folder` (-1: the whole library) and the arrays for it */
static void set_scope(int folder)
{
    free_arrays();
    S.folder = folder >= 0 && folder < g_lib.nfolders ? folder : -1;
    pc_library_scope(&g_lib, S.folder, &S.first, &S.count);
    S.lib_gen = library_gen();
    if (S.count <= 0) { S.count = 0; return; }
    S.pre = psram_malloc((size_t)S.count * sizeof *S.pre);
    S.cur = psram_malloc((size_t)S.count * sizeof *S.cur);
    S.rank = psram_malloc((size_t)S.count * sizeof *S.rank);
    S.tier = psram_malloc((size_t)S.count);
    if (!S.pre || !S.cur || !S.rank || !S.tier) { printf("APP search nomem count=%d\n", S.count); free_arrays(); S.count = 0; }
}

static void show_query(void);
static void fill(int page, void *u);
static int pages(void) { return S.busy || S.n_cur <= PAGE_ROWS ? 1 : (S.n_cur + PAGE_ROWS - 1) / PAGE_ROWS; }
static void results_rebuild(void)
{
    if (!S.list) return;
    lv_obj_clean(S.list);
    fill(0, NULL);
    ui_list_pager(S.list, 0, S.results ? pages() : 1, fill, NULL);   /* the keypad view: one page, no bubble */
}

/* one slice of the scan: SLICE songs of the scope or of pre, into cur */
static bool job_step(int max)
{
    const int total = S.from_pre ? S.n_pre : S.count;
    int n = total - S.pos < max ? total - S.pos : max;
    if (n > 0) {
        if (S.from_pre) S.n_cur += pc_search_filter(&g_lib, &S.q, S.pre + S.pos, n, 0, 0, S.cur + S.n_cur, S.tier + S.n_cur);
        else S.n_cur += pc_search_filter(&g_lib, &S.q, NULL, 0, S.first + S.pos, n, S.cur + S.n_cur, S.tier + S.n_cur);
        S.pos += n;
    }
    if (S.pos < total) return false;
    S.busy = false;
    if (S.job) lv_timer_pause(S.job);
    pc_search_rank(S.cur, S.tier, S.n_cur, S.rank);
    printf("APP search done n=%d keys=%d\n", S.n_cur, S.q.n);   /* the console's record (tests); never on the screen */
    show_query();
    if (S.results) results_rebuild();
    return true;
}
static void job_tick(lv_timer_t *t) { (void)t; if (S.busy) job_step(SLICE); }
static void job_start(bool from_pre)
{
    S.from_pre = from_pre;
    S.pos = 0;
    S.n_cur = 0;
    S.busy = true;
    const int total = from_pre ? S.n_pre : S.count;
    if (total <= SYNC_MAX) { job_step(total); return; }
    if (S.job) { lv_timer_reset(S.job); lv_timer_resume(S.job); }
    show_query();
    if (S.results) results_rebuild();                              /* the results view says it is searching */
}

/* the query changed: narrow (a key added), re-narrow (the last key replaced by multi-tap) or scan the scope again (a backspace, a clear) */
static void changed(int how)
{
    if (!S.cur) { show_query(); return; }
    if (S.q.n == 0) { S.busy = false; if (S.job) lv_timer_pause(S.job); S.n_cur = 0; S.pre_ok = false; show_query(); if (S.results) results_rebuild(); return; }
    if (how == CH_APPEND && S.q.n == 1) { S.pre_ok = false; job_start(false); return; }
    if (how == CH_APPEND && !S.busy) {                               /* the previous result is complete: it is the candidates now */
        memcpy(S.pre, S.cur, (size_t)S.n_cur * sizeof *S.pre);
        S.n_pre = S.n_cur;
        S.pre_ok = true;
        job_start(true);
        return;
    }
    if (how == CH_REPLACE && S.pre_ok && (!S.busy || S.from_pre)) { job_start(true); return; }
    if (how == CH_REPLACE && S.q.n == 1) { job_start(false); return; }
    S.pre_ok = false;
    job_start(false);
}

/* ---- the query line ---- */
static int sym_text(uint8_t sym, char *out) { return pc_search_sym_utf8(sym, out); }
/* the text of one key press: a class shows the key's own mark (the digit, or the zhuyin key's first symbol) in the accent colour, an exact symbol plain */
static size_t tok_text(pc_srch_tok_t t, char *b, size_t n, bool colour)
{
    char s[4];
    if (t.kind == PC_SK_EXACT) { sym_text(t.val, s); return (size_t)snprintf(b, n, "%s", s); }
    if (t.kind == PC_SK_ZHUYIN) { uint8_t c[10]; if (pc_search_cycle(PC_SK_ZHUYIN, t.val, c) > 0) sym_text(c[0], s); else s[0] = 0; }
    else snprintf(s, sizeof s, "%d", t.val);
    if (!colour) return (size_t)snprintf(b, n, "%s", s);
    const lv_color_t a = UI_A1;                                      /* the label's recolour command: "#rrggbb text#" */
    return (size_t)snprintf(b, n, "#%02x%02x%02x %s#", a.red, a.green, a.blue, s);
}
static void query_text(char *b, size_t n, bool colour, int from)
{
    size_t k = 0;
    b[0] = 0;
    if (from > 0 && k + 4 < n) k += (size_t)snprintf(b + k, n - k, "…");
    for (int i = from; i < S.q.n && k + 16 < n; i++) k += tok_text(S.q.t[i], b + k, n - k, colour);
}
static void show_query(void)
{
    if (!S.query) return;
    if (!S.q.n) {
        lv_label_set_text(S.query, T(S_SRCH_HINT) /* 打歌名的音 */);
        lv_obj_set_style_text_color(S.query, UI_DIM, 0);
        return;
    }
    const int fit = ui_slot_w(UI_SLOT_TITLE, 0) / (font_has_cjk() ? 22 : 13);   /* about this many marks fit the line: the newest ones are shown */
    char b[PC_SRCH_MAX * 16 + 8];
    query_text(b, sizeof b, true, S.q.n > fit ? S.q.n - fit + 1 : 0);
    lv_label_set_text(S.query, b);
    lv_obj_set_style_text_color(S.query, !S.busy && S.n_cur == 0 ? UI_WARN : UI_FG, 0);   /* nothing matches: the line says so by its colour, never by a number */
}

/* ---- the keypad ---- */
static void key_label(int idx, char *b, size_t n)
{
    uint8_t c[10];
    char s[4];
    b[0] = 0;
    if (idx == K_BACKSPACE) { if (font_has_icons()) snprintf(b, n, "%s", UI_ICON_L_BACKSPACE); else snprintf(b, n, "%s", T(S_SRCH_DEL) /* 刪除 */); return; }
    if (idx == K_RESULTS) { if (font_has_icons()) snprintf(b, n, "%s", UI_ICON_L_SEARCH); else snprintf(b, n, "%s", T(S_SRCH_TITLE) /* 搜尋 */); return; }
    if (S.layout == PC_SK_LETTER) {
        if (idx == 10) {                                             /* the switch to the zhuyin pad (bottom middle, where the zhuyin pad has "ABC"): its first two marks */
            if (!font_has_cjk()) { snprintf(b, n, "1"); return; }
            size_t k = 0;
            for (int i = 0; i < 2; i++) { sym_text((uint8_t)(PC_SRCH_SYM_ZY0 + i), s); k += (size_t)snprintf(b + k, n - k, "%s", s); }
            return;
        }
        const int key = idx == 0 ? 0 : idx + 1, m = pc_search_cycle(PC_SK_LETTER, key, c);
        size_t k = (size_t)snprintf(b, n, key ? "%d\n" : "", key);
        for (int i = 0; i < m && k + 4 < n; i++) {
            if (key && c[i] >= 26) continue;                         /* the letter keys: the digit is the first line */
            sym_text(c[i], s);
            k += (size_t)snprintf(b + k, n - k, key ? "%s" : (i ? " %s" : "%s"), s);
        }
        return;
    }
    if (idx == 10) { snprintf(b, n, "ABC"); return; }               /* the switch to the letter pad */
    const int m = pc_search_cycle(PC_SK_ZHUYIN, idx, c);
    size_t k = 0;
    for (int i = 0; i < m && k + 8 < n; i++) {                       /* two lines: up to 2 + 2 marks, a longer key: 3 + the 4th, "…", the last */
        if (m > 4 && i > 3 && i < m - 1) { if (i == 4) k += (size_t)snprintf(b + k, n - k, "…"); continue; }
        if (i == (m > 4 ? 3 : 2)) k += (size_t)snprintf(b + k, n - k, "\n");
        sym_text(c[i], s);
        k += (size_t)snprintf(b + k, n - k, "%s", s);
    }
}
static void label_keys(void)
{
    char b[48];
    for (int i = 0; i < NKEYS; i++) if (S.keys[i]) { key_label(i, b, sizeof b); ui_choice_set(S.keys[i], b, i == K_BACKSPACE || i == K_RESULTS || i == 10 ? UI_LOOK_SYS : UI_LOOK_NORMAL); }
}

static void mt_tick(lv_timer_t *t) { (void)t; S.mt_key = -1; if (S.mt) lv_timer_pause(S.mt); }   /* quiet for MT_MS: the symbol stays */
static void press(int key)
{
    uint8_t c[10];
    const int m = pc_search_cycle(S.layout, key, c);
    if (m <= 0) return;
    if (S.mt_key == key && S.q.n > 0) {                              /* the same key again: the next symbol (class -> each symbol -> the class again) */
        S.mt_step = (S.mt_step + 1) % (m + 1);
        S.q.t[S.q.n - 1] = S.mt_step ? (pc_srch_tok_t){ PC_SK_EXACT, c[S.mt_step - 1] } : (pc_srch_tok_t){ (uint8_t)S.layout, (uint8_t)key };
        changed(CH_REPLACE);
    } else {
        if (S.q.n >= PC_SRCH_MAX) { ui_haptic_strong(); return; }
        S.q.t[S.q.n++] = (pc_srch_tok_t){ (uint8_t)S.layout, (uint8_t)key };
        S.mt_step = 0;
        changed(CH_APPEND);
    }
    S.mt_key = key;
    if (S.mt) { lv_timer_reset(S.mt); lv_timer_resume(S.mt); }
}
static void backspace(void)
{
    S.mt_key = -1;
    if (!S.q.n) return;
    S.q.n--;
    changed(CH_FULL);
}
static void clear_all(void)                                         /* the backspace key held */
{
    S.mt_key = -1;
    if (!S.q.n) return;
    S.q.n = 0;
    ui_haptic_tick();
    changed(CH_FULL);
}
static void set_view(bool results);
static void switch_pad(void)
{
    S.layout = S.layout == PC_SK_LETTER ? PC_SK_ZHUYIN : PC_SK_LETTER;   /* this visit only (the setting keeps its value) */
    S.mt_key = -1;
    label_keys();
}
static void key_cb(lv_event_t *e)
{
    const int idx = (int)(intptr_t)lv_event_get_user_data(e);
    printf("APP search key %d\n", idx);
    if (idx == K_BACKSPACE) { backspace(); return; }
    if (idx == K_RESULTS) { S.mt_key = -1; set_view(true); return; }
    if (S.layout == PC_SK_LETTER) {
        if (idx == 10) switch_pad();
        else press(idx == 0 ? 0 : idx + 1);
    } else {
        if (idx == 10) switch_pad();
        else press(idx);
    }
}

/* ---- the results ---- */
static void play_cb(lv_event_t *e)
{
    const int t = (int)(intptr_t)lv_event_get_user_data(e);
    ui_arm_cancel();
    printf("APP search play %d\n", t);
    mp3_ctl_play_folder_track(-1, t);                               /* the whole library is the pool: shuffle stays library-wide, sequential goes on after this song */
    ui_pop();                                                        /* this page */
    if (ui_top() == &scr_tracks) ui_pop();                          /* the song list it was opened from, as a song tap there does (the menu's music page stays) */
    now_open();
}
static void edit_cb(lv_event_t *e) { (void)e; set_view(false); }
static void skip_cb(lv_event_t *e) { ui_list_pager_goto(S.list, (int)(intptr_t)lv_event_get_user_data(e)); }
static void fill(int page, void *u)
{
    (void)u;
    char b[200], qt[PC_SRCH_MAX * 4 + 8];
    query_text(qt, sizeof qt, false, 0);
    S.nrows = 0;
    ui_list_row(S.list, ui_icon_text(b, sizeof b, UI_ICON_L_SEARCH, S.q.n ? qt : T(S_SRCH_TYPE_FIRST) /* 先用鍵盤打字 */), UI_SYS, edit_cb, NULL);   /* back to the keypad */
    if (!S.results) return;
    if (S.busy) ui_list_note(S.list, T(S_SRCH_SEARCHING) /* 搜尋中… */);
    else if (S.q.n && !S.n_cur) ui_list_note(S.list, T(S_SRCH_NO_MATCH) /* 沒有符合的歌 */);
    else if (S.q.n) {
        const int cur = mp3_ctl_current(), from = page * PAGE_ROWS, to = from + PAGE_ROWS < S.n_cur ? from + PAGE_ROWS : S.n_cur;
        for (int i = from; i < to; i++) {
            const int t = S.rank[i];
            S.rows[S.nrows++] = ui_list_row(S.list, ui_icon_text(b, sizeof b, UI_ICON_L_MUSIC, pc_str(&g_lib, g_lib.tracks[t].title)), t == cur ? UI_SEL : UI_PANEL, play_cb, (void *)(intptr_t)t);
        }
        if (page + 10 < pages()) ui_list_row(S.list, T(S_SRCH_SKIP10) /* 往後跳 10 頁 */, UI_SYS, skip_cb, (void *)(intptr_t)(page + 10));   /* fast skipping */
    }
    ui_list_help_row(S.list, &HELP_SEARCH);
}

static void set_view(bool results)
{
    S.results = results;
    lv_obj_set_flag(S.query, LV_OBJ_FLAG_HIDDEN, results);
    lv_obj_set_flag(S.pad, LV_OBJ_FLAG_HIDDEN, results);
    lv_obj_set_flag(S.list, LV_OBJ_FLAG_HIDDEN, !results);
    if (S.title) lv_obj_set_flag(S.title, LV_OBJ_FLAG_HIDDEN, !results);
    results_rebuild();
}

static void back(void)                                              /* Back (the up flick on the square panel): the results go back to the keypad, the keypad leaves */
{
    if (S.results) { set_view(false); return; }
    ui_pop();
}

static int initial_layout(void)
{
    if (!font_has_cjk()) return PC_SK_LETTER;                        /* no CJK font: the zhuyin marks cannot be drawn */
    const int v = cfg_int("search_pad", 0);                          /* 0 auto, 1 zhuyin, 2 pinyin letters (Settings > Display) */
    if (v == 1) return PC_SK_ZHUYIN;
    if (v == 2) return PC_SK_LETTER;
    return i18n_lang() == PC_LANG_TW ? PC_SK_ZHUYIN : PC_SK_LETTER;
}

static void create(lv_obj_t *p, void *arg)
{
    memset(&S, 0, sizeof S);
    S.mt_key = -1;
    ui_obj_guard(p, &s_root);
    set_scope((int)(intptr_t)arg);
    S.layout = initial_layout();
    S.list = ui_list_titled(p, T(S_SRCH_TITLE) /* 搜尋 */);
    S.title = ui_list_title(S.list);
    S.query = ui_text(p, UI_SLOT_TITLE, NULL);
    lv_label_set_recolor(S.query, true);
    S.pad = ui_keypad(p, 3, 4, key_cb, S.keys);
    ui_keypad_hold(S.keys[K_BACKSPACE], clear_all);
    S.job = ui_timer_bind(p, job_tick, 5, NULL);
    S.mt = ui_timer_bind(p, mt_tick, MT_MS, NULL);
    if (S.job) lv_timer_pause(S.job);
    if (S.mt) lv_timer_pause(S.mt);
    ui_back_button_do(p, back);
    label_keys();
    show_query();
    set_view(false);
    printf("APP search open folder=%d pad=%s\n", S.folder, S.layout == PC_SK_ZHUYIN ? "zhuyin" : "letter");
}
static void destroy(void)
{
    free_arrays();
    S.query = S.pad = S.list = S.title = NULL;
    S.job = S.mt = NULL;
    memset(S.keys, 0, sizeof S.keys);
    S.nrows = 0;
}
static bool on_knob(int d) { return S.results ? ui_list_knob(S.list, d) : false; }   /* the keypad view: the knob is the volume */
static void on_resume(void)
{
    if (S.lib_gen != library_gen()) {                                /* a rescan under this page: the numbers mean nothing now; the whole library, an empty query */
        S.q.n = 0;
        S.mt_key = -1;
        set_scope(-1);
        show_query();
        set_view(false);
    }
    if (S.results) ui_list_pager_resume(S.list);
}

const ui_screen_t scr_search = { .name = "search", .create = create, .destroy = destroy, .on_knob = on_knob, .on_resume = on_resume };

/* console "search ...": open [folder] | key <0..11> | hold (the backspace held) | back | tap <n> (the n-th result row of the page shown) | show */
void scr_search_cmd(const char *a)
{
    if (!strncmp(a, "open", 4)) { ui_push(&scr_search, (void *)(intptr_t)(a[4] ? atoi(a + 5) : -1)); return; }
    if (!s_root || ui_top() != &scr_search) { printf("APP search none\n"); return; }
    if (!strncmp(a, "key ", 4)) { const int i = atoi(a + 4); if (i >= 0 && i < NKEYS && S.keys[i] && !S.results) lv_obj_send_event(S.keys[i], LV_EVENT_CLICKED, NULL); return; }
    if (!strcmp(a, "hold")) { if (!S.results) clear_all(); return; }
    if (!strcmp(a, "back")) { back(); return; }
    if (!strncmp(a, "tap ", 4)) {                                    /* the n-th song row (0-based) of the results page shown */
        const int n = atoi(a + 4);
        if (S.results && n >= 0 && n < S.nrows) { lv_obj_send_event(S.rows[n], LV_EVENT_CLICKED, NULL); return; }
        printf("APP search tap none\n");
        return;
    }
    if (!strcmp(a, "show")) {
        char b[PC_SRCH_MAX * 4 + 8];
        query_text(b, sizeof b, false, 0);
        printf("APP search view=%s pad=%s query=%s busy=%d n=%d\n", S.results ? "results" : "keypad", S.layout == PC_SK_ZHUYIN ? "zhuyin" : "letter", b, S.busy, S.n_cur);
        if (!S.results) {
            for (int i = 0; i < NKEYS; i++) {
                char l[48];
                key_label(i, l, sizeof l);
                for (char *c = l; *c; c++) if (*c == '\n') *c = '/';
                printf("APP search keylabel %d %s\n", i, l);
            }
        }
        for (uint32_t i = 0; S.results && i < lv_obj_get_child_count(S.list); i++) {
            lv_obj_t *r = lv_obj_get_child(S.list, (int32_t)i), *l = lv_obj_get_child_count(r) ? lv_obj_get_child(r, 0) : NULL;
            if (lv_obj_check_type(r, &lv_label_class)) printf("APP search note %s\n", lv_label_get_text(r));
            else if (l && lv_obj_check_type(l, &lv_label_class)) printf("APP search row %s\n", lv_label_get_text(l));
        }
        printf("APP search show end\n");
        return;
    }
    printf("APP search ? %s\n", a);
}
