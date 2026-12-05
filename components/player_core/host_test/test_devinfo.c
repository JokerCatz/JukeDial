// SPDX-License-Identifier: LGPL-2.1-or-later
/* 裝置資訊頁 / Device info page: the headphone-load classification (board facts 2026-12-06: IE200 raw 143 = 17.875 ohm, an open output reads out of range),
 * the inverted-detect retry rule and the raw-value formatting (no verdicts). */
#include "pc/pc_devinfo.h"
#include "pc/pc_size.h"
#include "pc_test.h"

static void test_classify(void)
{
    pc_hpl_ch_t c = pc_hpl_classify(0, 143, 0);
    CHECK_EQ_INT(c.kind, PC_HPL_OHM); CHECK_EQ_INT(c.ohm_x8, 143);
    c = pc_hpl_classify(-10, 0, 0x10);
    CHECK_EQ_INT(c.kind, PC_HPL_OPEN); CHECK_EQ_INT(c.ohm_x8, 0);
    c = pc_hpl_classify(-10, 0, 0x40);
    CHECK_EQ_INT(c.kind, PC_HPL_UNREAD);
    c = pc_hpl_classify(-10, 0, 0);   /* no answer at all (a timeout): a failure, not a polarity matter (no inverted retry) */
    CHECK_EQ_INT(c.kind, PC_HPL_FAIL);
    c = pc_hpl_classify(-1, 0, 0);
    CHECK_EQ_INT(c.kind, PC_HPL_FAIL);
    c = pc_hpl_classify(-5, 0, 0);   /* ESTATE (the amp was up): a failure, not a reading */
    CHECK_EQ_INT(c.kind, PC_HPL_FAIL);
    c = pc_hpl_classify(-10, 77, 0x80);   /* no DC result: not a value, whatever the out-param holds */
    CHECK_EQ_INT(c.kind, PC_HPL_FAIL); CHECK_EQ_INT(c.ohm_x8, 0);
}
static void test_want_inverted(void)
{
    const pc_hpl_ch_t un = { PC_HPL_UNREAD, 0 }, ohm = { PC_HPL_OHM, 143 }, open = { PC_HPL_OPEN, 0 };
    CHECK(pc_hpl_want_inverted(un, un));
    CHECK(!pc_hpl_want_inverted(un, ohm));
    CHECK(!pc_hpl_want_inverted(ohm, un));
    CHECK(!pc_hpl_want_inverted(open, open));
    const pc_hpl_ch_t silent = pc_hpl_classify(-10, 0, 0);
    CHECK(!pc_hpl_want_inverted(silent, silent));   /* a silent timeout is not retried inverted (it would only wait again) */
}
static void test_fmt_ohm(void)
{
    char b[24];
    pc_fmt_ohm_x8(b, sizeof b, 143); CHECK_STR(b, "17.875 Ω");
    pc_fmt_ohm_x8(b, sizeof b, 132); CHECK_STR(b, "16.5 Ω");
    pc_fmt_ohm_x8(b, sizeof b, 136); CHECK_STR(b, "17 Ω");
    pc_fmt_ohm_x8(b, sizeof b, 9601); CHECK_STR(b, "1200.125 Ω");
    pc_fmt_ohm_x8(b, sizeof b, 130); CHECK_STR(b, "16.25 Ω");
    char s[6];
    pc_fmt_ohm_x8(s, sizeof s, 143); CHECK(strlen(s) < sizeof s);   /* truncated, still terminated */
}
static void sz(uint64_t bytes, pc_size_base_t base, int min_unit, const char *want)
{
    char b[16];
    pc_fmt_size(b, sizeof b, bytes, base, min_unit);
    CHECK_STR(b, want);
}
static void test_size_binary(void)   /* RAM: 1024-based */
{
    sz(512, PC_BIN, PC_SIZE_B, "512 B");
    sz(0, PC_BIN, PC_SIZE_B, "0 B");
    sz(240000, PC_BIN, PC_SIZE_B, "234 KB");
    sz(12897485, PC_BIN, PC_SIZE_B, "12.3 MB");   /* 12.3 * 2^20 */
    sz(125ull << 30, PC_BIN, PC_SIZE_B, "125 GB");
    sz(1536, PC_BIN, PC_SIZE_B, "1.5 KB");
    sz(2ull << 40, PC_BIN, PC_SIZE_B, "2.0 TB");
}
static void test_size_decimal(void)   /* storage (card capacity / free, flash): 1000-based, as the makers label it */
{
    sz(512, PC_SI, PC_SIZE_B, "512 B");
    sz(234000, PC_SI, PC_SIZE_B, "234 KB");
    sz(12300000, PC_SI, PC_SIZE_B, "12.3 MB");
    sz(125000000000ull, PC_SI, PC_SIZE_B, "125 GB");
    sz(16777216, PC_SI, PC_SIZE_B, "16.8 MB");    /* a 16 MiB flash */
    sz(99960000000ull, PC_SI, PC_SIZE_B, "100 GB");   /* 99.96 rounds up: no decimal from 100 */
    sz(962000000ull, PC_SI, PC_SIZE_MB, "962 MB");   /* the card label's form (pc_fmt_size_label): whole MB at the least */
    sz(0, PC_SI, PC_SIZE_MB, "0 MB");
    sz(3965190144ull, PC_SI, PC_SIZE_MB, "4.0 GB");
    char t[4];
    pc_fmt_size(t, sizeof t, 125000000000ull, PC_SI, PC_SIZE_B); CHECK(strlen(t) < sizeof t);   /* truncated, terminated */
}

int main(void)
{
    RUN(test_classify);
    RUN(test_want_inverted);
    RUN(test_fmt_ohm);
    RUN(test_size_binary);
    RUN(test_size_decimal);
    return 0;
}
