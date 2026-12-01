// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pc/pc_diag.h"
#include <stdio.h>
#include <string.h>

bool pc_diag_due(int64_t now_ms, int64_t last_ms, size_t len, size_t cap, bool urgent)
{
    if (!len) return false;
    const int64_t since = now_ms - last_ms;
    if (since >= PC_DIAG_EVERY_MS) return true;
    return since >= PC_DIAG_MIN_GAP_MS && (urgent || len >= cap - cap / 4);
}

void pc_diagbuf_init(pc_diagbuf_t *b, char *mem, size_t cap)
{
    b->mem = mem;
    b->cap = mem ? cap : 0;
    pc_diagbuf_clear(b);
}
void pc_diagbuf_add(pc_diagbuf_t *b, const char *line)
{
    const size_t n = strlen(line);
    if (b->len + n + 1 > b->cap) { b->lost++; return; }
    memcpy(b->mem + b->len, line, n);
    b->mem[b->len + n] = '\n';
    b->len += n + 1;
}
void pc_diagbuf_clear(pc_diagbuf_t *b) { b->len = 0; b->lost = 0; }

#define FLOOR_DB (-90.0f)
void pc_diagspec_reset(pc_diagspec_t *s)
{
    memset(s, 0, sizeof *s);
    for (int i = 0; i < PC_DIAG_BANDS; i++) s->peak_db[i] = FLOOR_DB;
    s->x1 = s->y1 = -1;
}
void pc_diagspec_add(pc_diagspec_t *s, const float raw[64])
{
    for (int i = 0; i < PC_DIAG_BANDS; i++) {
        const float a = raw[i * 64 / PC_DIAG_BANDS], b = raw[i * 64 / PC_DIAG_BANDS + 1];
        const float v = a > b ? a : b;
        const float db = FLOOR_DB - v * FLOOR_DB;
        if (v > 0.0f && db > s->peak_db[i]) s->peak_db[i] = db > 0.0f ? 0.0f : db;
    }
    s->frames++;
}
void pc_diagspec_rect(pc_diagspec_t *s, int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0) return;
    const bool first = s->x1 < s->x0 || s->x1 < 0;
    if (first || x < s->x0) s->x0 = x;
    if (first || y < s->y0) s->y0 = y;
    if (first || x + w - 1 > s->x1) s->x1 = x + w - 1;
    if (first || y + h - 1 > s->y1) s->y1 = y + h - 1;
}
bool pc_diagspec_range(const pc_diagspec_t *s, float above_db, int *lo, int *hi)
{
    int a = -1, b = -1;
    for (int i = 0; i < PC_DIAG_BANDS; i++)
        if (s->peak_db[i] > above_db) { if (a < 0) a = i; b = i; }
    if (a < 0) return false;
    *lo = a;
    *hi = b;
    return true;
}
void pc_diagspec_peaks(const pc_diagspec_t *s, char *out, size_t cap)
{
    size_t n = 0;
    if (cap) out[0] = 0;
    for (int i = 0; i < PC_DIAG_BANDS && n < cap; i++) n += (size_t)snprintf(out + n, cap - n, "%s%d", i ? "," : "", (int)(s->peak_db[i] - 0.5f));
}
