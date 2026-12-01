// SPDX-License-Identifier: LGPL-2.1-or-later
#include <stdio.h>
#include <string.h>
#include "pc/pc_diag.h"
#include "pc_test.h"

static void test_write_rate(void)
{
    /* nothing to say: never, however long it has been */
    CHECK(!pc_diag_due(10000000, 0, 0, 4096, true));
    /* ordinary lines wait a full minute */
    CHECK(!pc_diag_due(59999, 0, 100, 4096, false));
    CHECK(pc_diag_due(60000, 0, 100, 4096, false));
    /* a pause or a stop may write sooner, never within 10 s of the last write */
    CHECK(!pc_diag_due(9999, 0, 100, 4096, true));
    CHECK(pc_diag_due(10000, 0, 100, 4096, true));
    /* a filling buffer may too, with the same floor */
    CHECK(!pc_diag_due(9999, 0, 4000, 4096, false));
    CHECK(pc_diag_due(10000, 0, 4000, 4096, false));
    CHECK(!pc_diag_due(30000, 0, 3000, 4096, false));
}

static void test_buffer(void)
{
    char mem[32];
    pc_diagbuf_t b;
    pc_diagbuf_init(&b, mem, sizeof mem);
    pc_diagbuf_add(&b, "one");
    pc_diagbuf_add(&b, "two");
    CHECK(b.len == 8);
    CHECK(!memcmp(mem, "one\ntwo\n", 8));
    pc_diagbuf_add(&b, "a line that cannot fit into what is left of it");
    CHECK(b.len == 8);                                     /* whole lines only */
    CHECK(b.lost == 1);
    pc_diagbuf_clear(&b);
    CHECK(b.len == 0);
    CHECK(b.lost == 0);
}

static void test_spectrum_summary(void)
{
    static pc_diagspec_t s;
    pc_diagspec_reset(&s);
    float raw[64] = { 0 };                                  /* 0 = at or below -90 dB */
    raw[0] = (-20.0f + 90.0f) / 90.0f;                      /* display band 0 */
    raw[21] = (-70.0f + 90.0f) / 90.0f;                     /* display band 10: there, but under a -48 dB floor */
    pc_diagspec_add(&s, raw);
    raw[0] = 0;
    raw[41] = (-40.0f + 90.0f) / 90.0f;                     /* display band 20 */
    pc_diagspec_add(&s, raw);
    pc_diagspec_rect(&s, 10, 20, 30, 40);
    pc_diagspec_rect(&s, 5, 50, 10, 10);
    pc_diagspec_rect(&s, 0, 0, 0, 0);                       /* nothing drawn: not counted */
    CHECK(s.frames == 2);
    CHECK((int)(s.peak_db[0]) == -20);                      /* the highest of the whole time */
    int lo, hi;
    CHECK(pc_diagspec_range(&s, -89.0f, &lo, &hi));
    CHECK(lo == 0);
    CHECK(hi == 20);
    CHECK(pc_diagspec_range(&s, -48.0f, &lo, &hi));
    CHECK(lo == 0);
    CHECK(hi == 20);
    CHECK(pc_diagspec_range(&s, -30.0f, &lo, &hi));
    CHECK(hi == 0);
    CHECK(!pc_diagspec_range(&s, -10.0f, &lo, &hi));        /* nothing that loud */
    CHECK(s.x0 == 5 && s.y0 == 20 && s.x1 == 39 && s.y1 == 59);
    char line[256];
    pc_diagspec_peaks(&s, line, sizeof line);
    CHECK(!strncmp(line, "-20,-90,", 8));
    int commas = 0;
    for (const char *p = line; *p; p++) commas += *p == ',';
    CHECK(commas == PC_DIAG_BANDS - 1);
}

int main(void)
{
    RUN(test_write_rate);
    RUN(test_buffer);
    RUN(test_spectrum_summary);
    return 0;
}
