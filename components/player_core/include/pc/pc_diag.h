// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* The diagnostics record (setting 診斷記錄, for problems only a user's device shows): the pure parts - when the card may be written, the line
 * buffer that holds the lines until then, and the summary of what the spectrum page was given and drew. */

/* The card is written rarely: ordinary lines once in PC_DIAG_EVERY_MS; sooner for a pause / stop (urgent) or a buffer 3/4 full, never within
 * PC_DIAG_MIN_GAP_MS of the last write; with nothing to say, never. */
#define PC_DIAG_EVERY_MS 60000
#define PC_DIAG_MIN_GAP_MS 10000
bool pc_diag_due(int64_t now_ms, int64_t last_ms, size_t len, size_t cap, bool urgent);

typedef struct { char *mem; size_t cap, len; uint32_t lost; } pc_diagbuf_t;
void pc_diagbuf_init(pc_diagbuf_t *b, char *mem, size_t cap);
void pc_diagbuf_add(pc_diagbuf_t *b, const char *line);   /* line + '\n', whole or not at all (lost counts the rest) */
void pc_diagbuf_clear(pc_diagbuf_t *b);

/* The spectrum page, summed over the time it was shown: per display band (two of the 64 analysis bands each, as 32 bars show them) the
 * highest level in dBFS BEFORE the page's sensitivity floor, and the box around everything the page asked the screen to redraw. */
#define PC_DIAG_BANDS 32
typedef struct {
    float peak_db[PC_DIAG_BANDS];
    uint32_t frames;
    int x0, y0, x1, y1;                  /* x1 < x0: nothing redrawn */
} pc_diagspec_t;
void pc_diagspec_reset(pc_diagspec_t *s);
void pc_diagspec_add(pc_diagspec_t *s, const float raw[64]);   /* raw: pc_spectrum_bars_db(.., -90 dB, ..): 0..1 = -90..0 dB */
void pc_diagspec_rect(pc_diagspec_t *s, int x, int y, int w, int h);
bool pc_diagspec_range(const pc_diagspec_t *s, float above_db, int *lo, int *hi);   /* the lowest and highest band louder than above_db; false: none */
void pc_diagspec_peaks(const pc_diagspec_t *s, char *out, size_t cap);   /* "dB,dB,..." PC_DIAG_BANDS whole numbers */

#ifdef __cplusplus
}
#endif
