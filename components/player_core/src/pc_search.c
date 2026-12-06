// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pc/pc_search.h"
#include <string.h>
#include "pc/pc_search_tbl.h"

#define TMAX 96                      /* characters of a title that are looked at */
#define BUDGET 4096                  /* steps of one match: polyphone branching cannot run away */

static const char *const K_LET[10] = {"01", "", "abc2", "def3", "ghi4", "jkl5", "mno6", "pqrs7", "tuv8", "wxyz9"};
static const uint8_t ZY_KEY[37] = {0,0,0,0, 1,1,1,1, 2,2,2, 3,3,3, 4,4,4,4, 5,5,5, 6,6,6, 7,7,7,7, 8,8,8,8,8,8,8,8,8};
static const char *const ZY_UTF8 = "ㄅㄆㄇㄈㄉㄊㄋㄌㄍㄎㄏㄐㄑㄒㄓㄔㄕㄖㄗㄘㄙㄧㄨㄩㄚㄛㄜㄝㄞㄟㄠㄡㄢㄣㄤㄥㄦ";

static int letter_key(int c)         /* c: 'a'..'z' */
{
    for (int k = 2; k <= 9; k++) if (strchr(K_LET[k], c)) return k;
    return -1;
}
int pc_search_letter_key(char c)
{
    if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    if (c == '0' || c == '1') return 0;
    if (c >= '2' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'z') return letter_key(c);
    return -1;
}
static uint8_t norm(uint8_t s) { return s == 'v' - 'a' ? 'u' - 'a' : s; }   /* ü is spelled v in the table: u and v are the same symbol */

static bool tok_match(pc_srch_tok_t t, uint8_t s)
{
    switch (t.kind) {
    case PC_SK_LETTER:
        if (s < 26) return letter_key('a' + s) == t.val;
        if (t.val == 0) return s == 26 || s == 27;                    /* key 0 stands for the digits 0 and 1 */
        return s < 36 && (s - 26) == t.val;
    case PC_SK_ZHUYIN:
        return s >= PC_SRCH_SYM_ZY0 && ZY_KEY[s - PC_SRCH_SYM_ZY0] == t.val;
    default:
        return norm(t.val) == norm(s);
    }
}
static bool tok_is_zy(pc_srch_tok_t t) { return t.kind == PC_SK_ZHUYIN || (t.kind == PC_SK_EXACT && t.val >= PC_SRCH_SYM_ZY0); }

typedef struct { uint8_t kind; uint8_t sym; uint8_t wstart; const uint16_t *ids; } ch_t;   /* kind 0 separator, 1 letter/digit, 2 CJK */

static uint32_t next_cp(const char **ps)
{
    const uint8_t *s = (const uint8_t *)*ps;
    uint32_t c = s[0]; int n = 1;
    if (c >= 0xF0) { c &= 7; n = 4; } else if (c >= 0xE0) { c &= 15; n = 3; } else if (c >= 0xC0) { c &= 31; n = 2; }
    for (int i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80) { *ps += i; return 0xFFFD; }
        c = (c << 6) | (s[i] & 63);
    }
    *ps += n;
    return c;
}
static int prepare(const char *s, ch_t *c)
{
    int n = 0;
    while (*s && n < TMAX) {
        uint32_t cp = next_cp(&s);
        ch_t *x = &c[n];
        x->ids = NULL; x->sym = 0; x->wstart = 0;
        if (cp >= 'A' && cp <= 'Z') cp += 'a' - 'A';
        if (cp >= 'a' && cp <= 'z') { x->kind = 1; x->sym = (uint8_t)(cp - 'a'); }
        else if (cp >= '0' && cp <= '9') { x->kind = 1; x->sym = (uint8_t)(26 + cp - '0'); }
        else if (cp >= PC_SRCH_LO && cp <= PC_SRCH_HI && pc_srch_off[cp - PC_SRCH_LO]) { x->kind = 2; x->ids = &pc_srch_ids[pc_srch_off[cp - PC_SRCH_LO]]; }
        else x->kind = 0;
        x->wstart = x->kind == 2 || (x->kind == 1 && (n == 0 || c[n - 1].kind != 1));
        n++;
    }
    return n;
}
/* units of one syllable in the representation (zhuyin or letters) */
static int units(uint16_t id, bool zy, uint8_t *u)
{
    const pc_srch_syl_t *y = &pc_srch_syl[id & 0x7FFF];
    int m = 0;
    if (zy) for (int i = 0; i < y->nzy; i++) u[m++] = (uint8_t)(PC_SRCH_SYM_ZY0 + y->zy[i]);
    else for (const char *p = y->py; *p; p++) u[m++] = (uint8_t)(*p - 'a');
    return m;
}

static bool full_from(const ch_t *c, int n, int ci, const pc_srch_query_t *q, int ti, int *budget)
{
    while (ci < n && c[ci].kind == 0) ci++;
    if (ti >= q->n) return true;
    if (ci >= n || --*budget < 0) return false;
    if (c[ci].kind == 1) return tok_match(q->t[ti], c[ci].sym) && full_from(c, n, ci + 1, q, ti + 1, budget);
    bool zy = tok_is_zy(q->t[ti]);
    for (const uint16_t *p = c[ci].ids;; p++) {
        uint8_t u[8];
        int m = units(*p, zy, u);
        bool ok = true;
        for (int j = 0; j < m; j++) {
            if (ti + j >= q->n) return true;                  /* the query stops inside this syllable */
            if (!tok_match(q->t[ti + j], u[j])) { ok = false; break; }
        }
        if (ok && full_from(c, n, ci + 1, q, ti + m, budget)) return true;
        if (*p & 0x8000) break;
    }
    return false;
}
static bool first_unit_match(const ch_t *x, pc_srch_tok_t t)
{
    if (x->kind == 1) return tok_match(t, x->sym);
    bool zy = tok_is_zy(t);
    for (const uint16_t *p = x->ids;; p++) {
        uint8_t u[8];
        if (units(*p, zy, u) > 0 && tok_match(t, u[0])) return true;
        if (*p & 0x8000) break;
    }
    return false;
}

int pc_search_tier(const pc_srch_query_t *q, const char *utf8)
{
    if (!q || q->n == 0 || !utf8) return 0;
    ch_t c[TMAX];
    int n = prepare(utf8, c);
    int first = 0;
    while (first < n && c[first].kind == 0) first++;
    int best = 0, budget = BUDGET;
    for (int i = first; i < n && best < 3; i++) {
        if (c[i].kind == 0) continue;
        int tier = i == first ? 3 : c[i].wstart ? 2 : 1;
        if (tier > best && full_from(c, n, i, q, 0, &budget)) best = tier;
    }
    /* the first sounds of consecutive words */
    int w[TMAX], nw = 0;
    for (int i = 0; i < n; i++) if (c[i].wstart) w[nw++] = i;
    for (int s = 0; s + q->n <= nw && best < 3; s++) {
        int tier = w[s] == first ? 3 : 2;
        if (tier <= best) continue;
        bool ok = true;
        for (int k = 0; k < q->n && ok; k++) ok = first_unit_match(&c[w[s + k]], q->t[k]);
        if (ok) best = tier;
    }
    return best;
}

int pc_search_track(const pc_srch_query_t *q, const char *title, const char *path)
{
    int t = title ? pc_search_tier(q, title) : 0;
    if (t == 3 || !path) return t;
    const char *b = strrchr(path, '/');
    b = b ? b + 1 : path;
    char stem[200];
    size_t len = strlen(b), dot = len;
    for (size_t i = len; i > 0; i--) if (b[i - 1] == '.') { dot = i - 1; break; }
    if (dot >= sizeof stem) dot = sizeof stem - 1;
    memcpy(stem, b, dot); stem[dot] = 0;
    int s = pc_search_tier(q, stem);
    return s > t ? s : t;
}

int pc_search_filter(const pc_library_t *lib, const pc_srch_query_t *q, const int32_t *in, int n_in, int32_t first, int32_t count, int32_t *out, uint8_t *tier)
{
    int n = 0, m = in ? n_in : count;
    for (int i = 0; i < m; i++) {
        int32_t t = in ? in[i] : first + i;
        if (t < 0 || t >= lib->n) continue;
        const pc_track_t *k = &lib->tracks[t];
        int r = pc_search_track(q, pc_str(lib, k->title), pc_str(lib, k->path));
        if (r > 0) { out[n] = t; tier[n] = (uint8_t)r; n++; }
    }
    return n;
}
void pc_search_rank(const int32_t *idx, const uint8_t *tier, int n, int32_t *ranked)
{
    int w = 0;
    for (int t = 3; t >= 1; t--)
        for (int i = 0; i < n; i++) if (tier[i] == t) ranked[w++] = idx[i];
}

int pc_search_cycle(int layout, int key, uint8_t out[10])
{
    int n = 0;
    if (layout == PC_SK_ZHUYIN) {
        for (int i = 0; i < 37; i++) if (ZY_KEY[i] == key) out[n++] = (uint8_t)(PC_SRCH_SYM_ZY0 + i);
        return n;
    }
    if (key < 0 || key > 9) return 0;
    for (const char *p = K_LET[key]; *p; p++) out[n++] = *p >= 'a' ? (uint8_t)(*p - 'a') : (uint8_t)(26 + *p - '0');
    return n;
}
int pc_search_sym_utf8(uint8_t s, char out[4])
{
    if (s < 26) { out[0] = (char)('a' + s); out[1] = 0; return 1; }
    if (s < 36) { out[0] = (char)('0' + s - 26); out[1] = 0; return 1; }
    if (s < 36 + 37) { memcpy(out, ZY_UTF8 + 3 * (s - 36), 3); out[3] = 0; return 3; }
    out[0] = 0; return 0;
}
