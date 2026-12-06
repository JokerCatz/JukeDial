// SPDX-License-Identifier: LGPL-2.1-or-later
#include <time.h>
#include "pc/pc_search.h"
#include "pc_test.h"

/* kq: digits 2..9 are letter keys, 0/1 are the digits; xq: exact letters/digits; zk: zhuyin keys '0'..'8'; zx: exact zhuyin symbols from UTF-8 */
static pc_srch_query_t kq(const char *s)
{
    pc_srch_query_t q = {0};
    for (; *s; s++) {
        if (*s == '1') q.t[q.n++] = (pc_srch_tok_t){PC_SK_EXACT, 27};
        else q.t[q.n++] = (pc_srch_tok_t){PC_SK_LETTER, (uint8_t)(*s - '0')};
    }
    return q;
}
static pc_srch_query_t xq(const char *s)
{
    pc_srch_query_t q = {0};
    for (; *s && q.n < PC_SRCH_MAX; s++) {
        uint8_t v = *s >= 'a' ? (uint8_t)(*s - 'a') : (uint8_t)(26 + *s - '0');
        q.t[q.n++] = (pc_srch_tok_t){PC_SK_EXACT, v};
    }
    return q;
}
static pc_srch_query_t zk(const char *s)
{
    pc_srch_query_t q = {0};
    for (; *s; s++) q.t[q.n++] = (pc_srch_tok_t){PC_SK_ZHUYIN, (uint8_t)(*s - '0')};
    return q;
}
static pc_srch_query_t zx(const char *utf8)
{
    pc_srch_query_t q = {0};
    for (; *utf8; utf8 += 3)
        for (int s = 0; s < 37; s++) {
            char t[4];
            pc_search_sym_utf8((uint8_t)(36 + s), t);
            if (!strncmp(t, utf8, 3)) { q.t[q.n++] = (pc_srch_tok_t){PC_SK_EXACT, (uint8_t)(36 + s)}; break; }
        }
    return q;
}

static void test_full_pinyin(void)
{
    pc_srch_query_t a = xq("zhongguo");
    CHECK_EQ_INT(pc_search_tier(&a, "中國"), 3);
    CHECK_EQ_INT(pc_search_tier(&a, "中国人"), 3);
    pc_srch_query_t p = xq("zhonggu");                 /* stops inside the last syllable */
    CHECK_EQ_INT(pc_search_tier(&p, "中國"), 3);
    pc_srch_query_t k = kq("94664486");                /* z h o n g g u o: 9 4 6 6 4 4 8 6 */
    CHECK_EQ_INT(pc_search_tier(&k, "中國"), 3);
    pc_srch_query_t no = xq("zhonggua");
    CHECK_EQ_INT(pc_search_tier(&no, "中國"), 0);
    pc_srch_query_t mid = xq("guo");                   /* starts at the second character */
    CHECK_EQ_INT(pc_search_tier(&mid, "中國"), 2);
    pc_srch_query_t ins = xq("ong");                   /* inside a syllable */
    CHECK_EQ_INT(pc_search_tier(&ins, "中國"), 0);     /* a CJK match must start at a syllable start */
}
static void test_polyphone(void)
{
    pc_srch_query_t a = xq("chong"), b = xq("zhong");
    CHECK_EQ_INT(pc_search_tier(&a, "重慶"), 3);
    CHECK_EQ_INT(pc_search_tier(&b, "重慶"), 3);
    pc_srch_query_t c = xq("yue"), d = xq("le");
    CHECK_EQ_INT(pc_search_tier(&c, "音樂"), 2);
    CHECK_EQ_INT(pc_search_tier(&d, "音樂"), 2);
}
static void test_initials(void)
{
    pc_srch_query_t a = xq("zg");
    CHECK_EQ_INT(pc_search_tier(&a, "中國"), 3);
    pc_srch_query_t b = xq("lq");
    CHECK_EQ_INT(pc_search_tier(&b, "戀曲1990"), 3);
    pc_srch_query_t c = kq("571");                      /* the keys of the photo: l/j/k, p/q/r/s, digit 1 */
    CHECK_EQ_INT(pc_search_tier(&c, "戀曲1990"), 3);
    pc_srch_query_t d = xq("rt");
    CHECK_EQ_INT(pc_search_tier(&d, "Real Time"), 3);
    pc_srch_query_t e = xq("qt");                       /* second and third word */
    CHECK_EQ_INT(pc_search_tier(&e, "戀曲 Time"), 2);
}
static void test_english(void)
{
    pc_srch_query_t a = xq("time");
    CHECK_EQ_INT(pc_search_tier(&a, "Real Time"), 2);
    CHECK_EQ_INT(pc_search_tier(&a, "time after time"), 3);
    pc_srch_query_t b = xq("ime");
    CHECK_EQ_INT(pc_search_tier(&b, "Real Time"), 1);
    pc_srch_query_t k = kq("8463");                     /* t i m e on the keys: 8 4 6 3 */
    CHECK_EQ_INT(pc_search_tier(&k, "Time"), 3);
    pc_srch_query_t mix = xq("maplezhong");              /* English then pinyin, spaces skipped */
    CHECK_EQ_INT(pc_search_tier(&mix, "中國"), 3);
}
static void test_zhuyin(void)
{
    pc_srch_query_t a = zx("ㄓㄨㄥㄍㄨㄛ");
    CHECK_EQ_INT(pc_search_tier(&a, "中國"), 3);
    pc_srch_query_t k = zk("468");                       /* ㄓ in key 4, ㄨ in key 6, ㄥ in key 8 */
    CHECK_EQ_INT(pc_search_tier(&k, "中"), 3);
    pc_srch_query_t miss = zk("467");                    /* 7 = ㄚㄛㄜㄝ, not ㄥ */
    CHECK_EQ_INT(pc_search_tier(&miss, "中"), 0);
    pc_srch_query_t ini = zk("42");                      /* first sounds ㄓ(4) ㄍ(2) of 中國 */
    CHECK_EQ_INT(pc_search_tier(&ini, "中國"), 3);
    pc_srch_query_t yu = zx("ㄋㄩ");
    CHECK_EQ_INT(pc_search_tier(&yu, "女"), 3);
    pc_srch_query_t ji = zx("ㄐㄧㄢ");
    CHECK_EQ_INT(pc_search_tier(&ji, "堅"), 3);
    pc_srch_query_t mixed = zx("ㄓ");                    /* a zhuyin token never matches an English letter */
    CHECK_EQ_INT(pc_search_tier(&mixed, "zhong"), 0);
}
static void test_umlaut(void)
{
    pc_srch_query_t a = xq("nu"), b = xq("nv");
    CHECK_EQ_INT(pc_search_tier(&a, "女"), 3);
    CHECK_EQ_INT(pc_search_tier(&b, "女"), 3);
    pc_srch_query_t c = xq("lv");
    CHECK_EQ_INT(pc_search_tier(&c, "綠"), 3);
}
static void test_simplified_and_traditional(void)
{
    pc_srch_query_t a = xq("aiqing");
    CHECK_EQ_INT(pc_search_tier(&a, "愛情"), 3);
    CHECK_EQ_INT(pc_search_tier(&a, "爱情"), 3);
    pc_srch_query_t b = xq("yinyue");
    CHECK_EQ_INT(pc_search_tier(&b, "音乐"), 3);
}
static void test_track_and_edges(void)
{
    pc_srch_query_t a = xq("zhongguo");
    CHECK_EQ_INT(pc_search_track(&a, "Track 01", "/sdcard/music/中國.mp3"), 3);
    CHECK_EQ_INT(pc_search_track(&a, NULL, NULL), 0);
    pc_srch_query_t e = {0};
    CHECK_EQ_INT(pc_search_tier(&e, "abc"), 0);
    CHECK_EQ_INT(pc_search_tier(&a, ""), 0);
    CHECK_EQ_INT(pc_search_tier(&a, "\xE4\xB8"), 0);     /* a cut multi-byte character */
    CHECK_EQ_INT(pc_search_tier(&a, "!!! ??? ...中國"), 3);
    pc_srch_query_t long_q = xq("zhongzhongzhongzhongzhong");
    CHECK_EQ_INT(pc_search_tier(&long_q, "重重重重重重重重重重重重重重重重重重重重重重重重重重重重重重"), 3);
}
static void test_keypad_helpers(void)
{
    uint8_t s[10];
    CHECK_EQ_INT(pc_search_cycle(PC_SK_LETTER, 2, s), 4);   /* a b c 2 */
    CHECK_EQ_INT(s[0], 0); CHECK_EQ_INT(s[3], 26 + 2);
    CHECK_EQ_INT(pc_search_cycle(PC_SK_LETTER, 7, s), 5);
    CHECK_EQ_INT(pc_search_cycle(PC_SK_LETTER, 0, s), 2);   /* 0 1 */
    CHECK_EQ_INT(pc_search_cycle(PC_SK_LETTER, 1, s), 0);
    pc_srch_query_t k0 = kq("0");
    CHECK_EQ_INT(pc_search_tier(&k0, "1990"), 3);          /* the 0 key stands for 0 and 1 */
    CHECK_EQ_INT(pc_search_tier(&k0, "0abc"), 3);
    CHECK_EQ_INT(pc_search_cycle(PC_SK_ZHUYIN, 8, s), 9);
}
static void test_filter_rank(void)
{
    const char *names[] = {"Real Time", "Time", "中國", "Overtime", "戀曲1990"};
    static pc_track_t tr[5];
    static char pool[512];
    uint32_t off = 0;
    pc_library_t lib = {0};
    for (int i = 0; i < 5; i++) {
        tr[i].title = off;
        strcpy(pool + off, names[i]); off += (uint32_t)strlen(names[i]) + 1;
        tr[i].path = off;
        strcpy(pool + off, "/x/a.mp3"); off += 9;
    }
    lib.tracks = tr; lib.n = 5; lib.pool = pool; lib.pool_len = off;
    pc_srch_query_t q = xq("time");
    int32_t out[5], ranked[5]; uint8_t tier[5];
    int n = pc_search_filter(&lib, &q, NULL, 0, 0, 5, out, tier);
    CHECK_EQ_INT(n, 3);
    CHECK_EQ_INT(out[0], 0); CHECK_EQ_INT(out[1], 1); CHECK_EQ_INT(out[2], 3);
    pc_search_rank(out, tier, n, ranked);
    CHECK_EQ_INT(ranked[0], 1); CHECK_EQ_INT(ranked[1], 0); CHECK_EQ_INT(ranked[2], 3);   /* Time (3), Real Time (2), Overtime (1) */
    pc_srch_query_t q2 = xq("timex");                   /* narrowing from the previous result */
    int32_t out2[5]; uint8_t tier2[5];
    CHECK_EQ_INT(pc_search_filter(&lib, &q2, out, n, 0, 0, out2, tier2), 0);
    pc_srch_query_t q3 = xq("ove");
    CHECK_EQ_INT(pc_search_filter(&lib, &q3, out, n, 0, 0, out2, tier2), 1);
    CHECK_EQ_INT(out2[0], 3);
}
static void test_speed(void)
{
    enum { N = 10000 };
    static char titles[N][48];
    const char *w[] = {"蘋果", "檸檬", "星河", "Quartz", "Maple", "瀑布", "琥珀", "Delta", "蒲公英", "螢火蟲", "珊瑚", "1990", "重慶", "Piano"};
    unsigned r = 12345;
    for (int i = 0; i < N; i++) {
        titles[i][0] = 0;
        for (int k = 0; k < 4; k++) { r = r * 1103515245u + 12345u; strcat(titles[i], w[(r >> 16) % 14]); strcat(titles[i], k % 2 ? " " : ""); }
    }
    pc_srch_query_t q = kq("946443");                  /* x i n g h e */
    clock_t t0 = clock();
    int hit = 0;
    for (int i = 0; i < N; i++) hit += pc_search_tier(&q, titles[i]) > 0;
    double ms = (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC;
    printf("search: 10000 titles, %d hits, %.1f ms\n", hit, ms);
    CHECK(hit > 0);
    CHECK(ms < 1000.0);
}

int main(void)
{
    RUN(test_full_pinyin);
    RUN(test_polyphone);
    RUN(test_initials);
    RUN(test_english);
    RUN(test_zhuyin);
    RUN(test_umlaut);
    RUN(test_simplified_and_traditional);
    RUN(test_track_and_edges);
    RUN(test_keypad_helpers);
    RUN(test_filter_rank);
    RUN(test_speed);
    return 0;
}
