// SPDX-License-Identifier: LGPL-2.1-or-later
/* pc_lyrics_embedded: every file is built in memory */
#include "id3_fixture.h"
#include "pc/pc_lrc.h"
#include "pc/pc_lyrics.h"
#include "pc/pc_id3.h"
#include "pc/pc_io.h"
#include "pc_test.h"

static id3b_t T;
static uint8_t F[200000];
static char OUT[PC_LRC_MAX_FILE];

static size_t get(const void *b, size_t n, size_t cap)
{
    pc_reader_t r;
    pc_reader_mem(&r, b, (uint32_t)n);
    return pc_lyrics_embedded(&r, OUT, cap);
}

/* USLT: enc, "eng", descriptor, text (raw bytes already encoded) */
static void uslt(id3b_t *t, uint8_t enc, const void *desc, size_t dl, const void *text, size_t tl)
{
    uint8_t b[4096];
    size_t n = 0;
    b[n++] = enc;
    memcpy(b + n, "eng", 3); n += 3;
    memcpy(b + n, desc, dl); n += dl;
    memcpy(b + n, text, tl); n += tl;
    id3b_frame(t, "USLT", b, n);
}

static void test_uslt_encodings(void)
{
    const char *lrc = "[00:01.00]Hello\n[00:02.00]Caf\xC3\xA9";
    id3b_begin(&T, 3);                                    /* Latin-1, with a descriptor */
    id3b_text0(&T, "TIT2", "x");
    uslt(&T, 0, "desc\0", 5, "[00:01.00]Caf\xE9", 14);
    id3b_end(&T, 10, 100);
    CHECK_EQ_INT(get(T.b, T.n, sizeof OUT), 15);
    CHECK_STR(OUT, "[00:01.00]Caf\xC3\xA9");
    uint8_t b[512];                                       /* UTF-16 with a BOM (LE), the descriptor with its own BOM */
    size_t n = 0;
    b[n++] = 0xFF; b[n++] = 0xFE; n += u8_to_u16le("d", b + n); b[n++] = 0; b[n++] = 0;
    size_t dl = n;
    b[n++] = 0xFF; b[n++] = 0xFE; n += u8_to_u16le(lrc, b + n);
    id3b_begin(&T, 3);
    uslt(&T, 1, b, dl, b + dl, n - dl);
    id3b_end(&T, 0, 0);
    get(T.b, T.n, sizeof OUT);
    CHECK_STR(OUT, lrc);
    uint8_t be[512];                                      /* UTF-16 with a big-endian BOM; and encoding 2 (UTF-16BE, no BOM) with a surrogate pair */
    size_t m = 0;
    be[m++] = 0; be[m++] = 0;                             /* empty descriptor */
    be[m++] = 0xFE; be[m++] = 0xFF;
    size_t k = u8_to_u16le("[00:03.00]\xF0\x9F\x8E\xB5 \xE6\xAD\x8C", be + m);
    for (size_t i = 0; i < k; i += 2) { uint8_t x = be[m + i]; be[m + i] = be[m + i + 1]; be[m + i + 1] = x; }
    m += k;
    id3b_begin(&T, 4);
    uslt(&T, 1, be, 2, be + 2, m - 2);
    id3b_end(&T, 0, 0);
    get(T.b, T.n, sizeof OUT);
    CHECK_STR(OUT, "[00:03.00]\xF0\x9F\x8E\xB5 \xE6\xAD\x8C");
    id3b_begin(&T, 3);
    uslt(&T, 2, be, 2, be + 4, m - 4);
    id3b_end(&T, 0, 0);
    get(T.b, T.n, sizeof OUT);
    CHECK_STR(OUT, "[00:03.00]\xF0\x9F\x8E\xB5 \xE6\xAD\x8C");
    id3b_begin(&T, 4);                                    /* UTF-8, plain lyrics: pc_lrc_parse finds no time tag */
    uslt(&T, 3, "\0", 1, "line one\nline two", 17);
    id3b_end(&T, 0, 0);
    CHECK_EQ_INT(get(T.b, T.n, sizeof OUT), 17);
    static pc_lrc_t l;
    CHECK_EQ_INT(pc_lrc_parse(&l, OUT, 17), PC_LRC_E_EMPTY);
    id3b_begin(&T, 3);                                    /* an empty USLT first, then a real one; v2.2 is not read past (no ULT here) */
    uslt(&T, 0, "\0", 1, "", 0);
    uslt(&T, 0, "\0", 1, "[00:01]x", 8);
    id3b_end(&T, 0, 0);
    get(T.b, T.n, sizeof OUT);
    CHECK_STR(OUT, "[00:01]x");
}

static void test_uslt_unsync_and_v22(void)
{
    id3b_begin(&T, 4);                                    /* v2.4 frame flag 0x02: FF 00 -> FF; text Latin-1 "\xFF" = y-umlaut */
    uint8_t b[] = { 0, 'e', 'n', 'g', 0, 'a', 0xFF, 0x00, 'b' };
    id3b_frame(&T, "USLT", b, sizeof b);
    T.b[10 + 9] = 0x02;
    id3b_end(&T, 0, 0);
    get(T.b, T.n, sizeof OUT);
    CHECK_STR(OUT, "a\xC3\xBF" "b");
    id3b_begin(&T, 2);                                    /* v2.2 ULT */
    uint8_t f[] = { 'U', 'L', 'T', 0, 0, 9, 0, 'e', 'n', 'g', 0, 'o', 'l', 'd', '!' };
    id3b_raw(&T, f, sizeof f);
    id3b_end(&T, 0, 0);
    get(T.b, T.n, sizeof OUT);
    CHECK_STR(OUT, "old!");
}

static void test_cap(void)
{
    id3b_begin(&T, 3);                                    /* cut on a character boundary; UTF-8 source and Latin-1 source */
    uslt(&T, 3, "\0", 1, "ab\xE6\xAD\x8C\xE6\xAD\x8C", 8);
    id3b_end(&T, 0, 0);
    CHECK_EQ_INT(get(T.b, T.n, 7), 5);
    CHECK_STR(OUT, "ab\xE6\xAD\x8C");
    CHECK_EQ_INT(get(T.b, T.n, 5), 2);
    CHECK_STR(OUT, "ab");
    CHECK_EQ_INT(get(T.b, T.n, 1), 0);
    id3b_begin(&T, 3);
    uslt(&T, 0, "\0", 1, "a\xE9\xE9", 3);
    id3b_end(&T, 0, 0);
    CHECK_EQ_INT(get(T.b, T.n, 5), 3);
    CHECK_STR(OUT, "a\xC3\xA9");
    static char big[8000];                                /* longer than cap: bounded */
    memset(big, 'z', sizeof big);
    id3b_begin(&T, 3);
    uslt(&T, 3, "\0", 1, big, 4000);
    id3b_end(&T, 0, 0);
    CHECK_EQ_INT(get(T.b, T.n, 1000), 999);
}

static size_t le_put(uint8_t *d, uint32_t v) { d[0] = (uint8_t)v; d[1] = (uint8_t)(v >> 8); d[2] = (uint8_t)(v >> 16); d[3] = (uint8_t)(v >> 24); return 4; }
static size_t vc(uint8_t *b, const char *const *items, int n, size_t pad_item)   /* a Vorbis comment header; pad_item: a big METADATA_BLOCK_PICTURE first */
{
    size_t p = 0;
    p += le_put(b + p, 3); memcpy(b + p, "lib", 3); p += 3;
    p += le_put(b + p, (uint32_t)n + (pad_item ? 1 : 0));
    if (pad_item) {
        p += le_put(b + p, (uint32_t)(23 + pad_item));
        memcpy(b + p, "METADATA_BLOCK_PICTURE=", 23); p += 23;
        memset(b + p, 'Q', pad_item); p += pad_item;
    }
    for (int i = 0; i < n; i++) {
        size_t l = strlen(items[i]);
        p += le_put(b + p, (uint32_t)l);
        memcpy(b + p, items[i], l); p += l;
    }
    return p;
}

static void test_flac(void)
{
    const char *items[] = { "TITLE=t", "Lyrics=[00:01.00]flac line" };
    uint8_t c[2048];
    size_t cl = vc(c, items, 2, 0);
    size_t n = 0;
    memcpy(F, "fLaC", 4); n = 4;
    F[n++] = 0; F[n++] = 0; F[n++] = 0; F[n++] = 34; memset(F + n, 0, 34); n += 34;   /* STREAMINFO */
    F[n++] = 6; F[n++] = 0; F[n++] = 0x01; F[n++] = 0x00; memset(F + n, 0, 256); n += 256;   /* a PICTURE block */
    F[n++] = 0x84; F[n++] = 0; F[n++] = (uint8_t)(cl >> 8); F[n++] = (uint8_t)cl;
    memcpy(F + n, c, cl); n += cl;
    get(F, n, sizeof OUT);
    CHECK_STR(OUT, "[00:01.00]flac line");
    const char *u[] = { "UNSYNCEDLYRICS=plain", "LYRICSX=no" };
    n = 42;                                              /* UNSYNCEDLYRICS; LYRICSX is another key */
    cl = vc(c, u, 2, 0);
    F[n++] = 0x84; F[n++] = 0; F[n++] = (uint8_t)(cl >> 8); F[n++] = (uint8_t)cl;
    memcpy(F + n, c, cl); n += cl;
    get(F, n, sizeof OUT);
    CHECK_STR(OUT, "plain");
    n = 42;                                              /* none, and a comment count far beyond the block */
    cl = vc(c, u + 1, 1, 0);
    le_put(c + 7, 0x7FFFFFFF);
    F[n++] = 0x84; F[n++] = 0; F[n++] = (uint8_t)(cl >> 8); F[n++] = (uint8_t)cl;
    memcpy(F + n, c, cl); n += cl;
    CHECK_EQ_INT(get(F, n, sizeof OUT), 0);
    CHECK_STR(OUT, "");
}

static int g_ogg_extra;
/* an Ogg stream: packets laced into pages of at most `per` segments */
static size_t ogg_pages(uint8_t *o, const uint8_t *const *pk, const size_t *pl, int np, int per, uint32_t serial)
{
    size_t n = 0;
    uint8_t lace[4096];
    size_t nl = 0;
    for (int i = 0; i < np; i++) {
        size_t l = pl[i];
        while (l >= 255) { lace[nl++] = 255; l -= 255; }
        lace[nl++] = (uint8_t)l;
    }
    size_t li = 0, data = 0;
    const uint8_t *flat[8];
    (void)flat;
    static uint8_t all[150000];
    size_t al = 0;
    for (int i = 0; i < np; i++) { memcpy(all + al, pk[i], pl[i]); al += pl[i]; }
    while (li < nl) {
        int segs = (int)(nl - li) < per ? (int)(nl - li) : per;
        memset(o + n, 0, 27);
        memcpy(o + n, "OggS", 4);
        le_put(o + n + 14, serial);
        o[n + 26] = (uint8_t)segs;
        size_t body = 0;
        for (int s = 0; s < segs; s++) { o[n + 27 + s] = lace[li + (size_t)s]; body += lace[li + (size_t)s]; }
        n += 27 + (size_t)segs;
        memcpy(o + n, all + data, body);
        n += body;
        data += body;
        li += (size_t)segs;
        if (g_ogg_extra) {                               /* 1: a page of another stream after each page; 2: an empty page of this stream */
            memset(o + n, 0, 27);
            memcpy(o + n, "OggS", 4);
            le_put(o + n + 14, g_ogg_extra == 1 ? serial + 1 : serial);
            if (g_ogg_extra == 1) { o[n + 26] = 1; o[n + 27] = 40; memset(o + n + 28, 'J', 40); n += 28 + 40; }
            else n += 27;
        }
    }
    return n;
}

static void test_ogg(void)
{
    static uint8_t c[100000];
    const char *items[] = { "ARTIST=a", "LYRICS=[00:05.00]ogg \xE6\xAD\x8C" };
    memcpy(c, "\x03vorbis", 7);
    size_t cl = 7 + vc(c + 7, items, 2, 60000);          /* a 60 KB picture first: the comment packet runs over many pages */
    uint8_t id[30] = { 1, 'v', 'o', 'r', 'b', 'i', 's' };
    const uint8_t *pk[] = { id, c };
    size_t pl[] = { 30, cl };
    size_t n = ogg_pages(F, pk, pl, 2, 17, 0x1234);
    get(F, n, sizeof OUT);
    CHECK_STR(OUT, "[00:05.00]ogg \xE6\xAD\x8C");
    memcpy(c, "OpusTags", 8);                            /* Opus */
    cl = 8 + vc(c + 8, items, 2, 0);
    uint8_t oh[19] = { 'O', 'p', 'u', 's', 'H', 'e', 'a', 'd' };
    const uint8_t *pk2[] = { oh, c };
    size_t pl2[] = { 19, cl };
    n = ogg_pages(F, pk2, pl2, 2, 1, 0);
    get(F, n, sizeof OUT);
    CHECK_STR(OUT, "[00:05.00]ogg \xE6\xAD\x8C");
    CHECK_EQ_INT(get(F, n - 10, sizeof OUT), 0);         /* cut inside the lyrics' page: no crash; a partial page is not read */
}

static size_t box(uint8_t *b, const char *type, const void *body, size_t bl)
{
    b[0] = (uint8_t)((bl + 8) >> 24); b[1] = (uint8_t)((bl + 8) >> 16); b[2] = (uint8_t)((bl + 8) >> 8); b[3] = (uint8_t)(bl + 8);
    memcpy(b + 4, type, 4);
    memmove(b + 8, body, bl);
    return bl + 8;
}
static void test_mp4(void)
{
    const char *txt = "[00:07.00]m4a";
    size_t n;
    size_t il;
    {                                                    /* moov/udta/meta(full box)/ilst/\251lyr/data */
        uint8_t d[512], lyr[512], ils[512], meta[1024], ud[1024], mv[1024];
        memset(d, 0, 8); d[3] = 1; memcpy(d + 8, txt, strlen(txt));
        size_t dl = box(lyr, "data", d, 8 + strlen(txt));
        uint8_t tmp[512]; memcpy(tmp, lyr, dl);
        size_t ll = box(lyr, "\251lyr", tmp, dl);
        il = box(ils, "ilst", lyr, ll);
        memset(meta, 0, 4); memcpy(meta + 4, ils, il);
        size_t ml = box(ud, "meta", meta, 4 + il);
        memcpy(tmp, ud, ml);
        size_t ul = box(ud, "udta", tmp, ml);
        size_t vl = box(mv, "moov", ud, ul);
        size_t p = box(F, "ftyp", "M4A \0\0\0\0", 8);
        memcpy(F + p, mv, vl);
        n = p + vl;
    }
    get(F, n, sizeof OUT);
    CHECK_STR(OUT, txt);
    F[n - (strlen(txt) + 16) + 3] = 0;                   /* data box size 0: refused */
    CHECK_EQ_INT(get(F, n, sizeof OUT), 0);
}

static size_t rchunk(uint8_t *d, const char *id, const void *body, uint32_t n)
{
    memcpy(d, id, 4);
    le_put(d + 4, n);
    memcpy(d + 8, body, n);
    size_t t = 8 + n;
    if (n & 1) d[t++] = 0;
    return t;
}
static void test_wav_aiff(void)
{
    id3b_begin(&T, 3);
    id3b_apic(&T, 300);
    uslt(&T, 0, "\0", 1, "[00:09.00]wav", 13);
    id3b_end(&T, 0, 0);
    memcpy(F, "RIFF", 4);
    memcpy(F + 8, "WAVE", 4);
    size_t n = 12;
    n += rchunk(F + n, "fmt ", "0123456789abcdef", 16);
    n += rchunk(F + n, "data", "\1\2\3", 3);
    n += rchunk(F + n, "id3 ", T.b, (uint32_t)T.n);
    le_put(F + 4, (uint32_t)n - 8);
    get(F, n, sizeof OUT);
    CHECK_STR(OUT, "[00:09.00]wav");
    CHECK_EQ_INT(get(F, n - 6, sizeof OUT), 0);         /* the chunk cut short: the frame runs past the end */
    memcpy(F, "FORM", 4);                               /* AIFF: big-endian chunk sizes */
    memcpy(F + 8, "AIFF", 4);
    n = 12;
    memcpy(F + n, "ID3 ", 4);
    F[n + 4] = (uint8_t)(T.n >> 24); F[n + 5] = (uint8_t)(T.n >> 16); F[n + 6] = (uint8_t)(T.n >> 8); F[n + 7] = (uint8_t)T.n;
    memcpy(F + n + 8, T.b, T.n);
    n += 8 + T.n;
    get(F, n, sizeof OUT);
    CHECK_STR(OUT, "[00:09.00]wav");
}

static void test_none_and_garbage(void)
{
    id3b_begin(&T, 3);
    id3b_text0(&T, "TIT2", "no lyrics");
    id3b_end(&T, 0, 50);
    CHECK_EQ_INT(get(T.b, T.n, sizeof OUT), 0);
    CHECK_STR(OUT, "");
    CHECK_EQ_INT(get("abc", 3, sizeof OUT), 0);
    uint8_t g[600];
    for (uint32_t seed = 1; seed < 2000; seed++) {
        uint32_t x = seed * 2654435761u;
        for (size_t i = 0; i < sizeof g; i++) { x = x * 1103515245u + 12345u; g[i] = (uint8_t)(x >> 16); }
        static const char *const heads[] = { "ID3\3\0\0\0\0\4\0USLT", "fLaC", "OggS", "RIFF\0\1\0\0WAVEid3 ", "FORM\0\0\1\0AIFFID3 ", "\0\0\0\x10" "ftyp" };
        const char *h = heads[seed % 6];
        memcpy(g, h, strlen(h) + (seed % 6 == 5 ? 8 : 0));
        if (seed % 6 == 0) g[6] = g[7] = g[8] = 0, g[9] = (uint8_t)(x & 0x7f);
        size_t len = get(g, sizeof g - (seed % 50), sizeof OUT);
        CHECK(len < sizeof OUT);
        CHECK_EQ_INT(strlen(OUT), len);
    }
}

/* ---- review round: bounded walks (a counting reader), edge cases, mutations ---- */
static unsigned long g_reads;
typedef struct { const uint8_t *p; uint32_t n; } cr_t;
static int cread(void *u, uint32_t off, void *buf, uint32_t n)
{
    const cr_t *c = u;
    g_reads++;
    if (off >= c->n) return 0;
    if (n > c->n - off) n = c->n - off;
    memcpy(buf, c->p + off, n);
    return (int)n;
}
static size_t get_counted(const uint8_t *b, uint32_t n, size_t cap)
{
    cr_t c = { b, n };
    pc_reader_t r;
    memset(&r, 0, sizeof r);
    r.read = cread;
    r.size = n;
    r.u = &c;
    g_reads = 0;
    return pc_lyrics_embedded(&r, OUT, cap);
}
static void test_bounded_walks(void)
{
    const uint32_t N = 1u << 20;
    uint8_t *b = calloc(1, N);
    CHECK(b != NULL);
    for (uint32_t p = 0; p + 27 <= N; p += 27) memcpy(b + p, "OggS", 4);     /* 38836 pages with no segments */
    CHECK_EQ_INT(get_counted(b, N, sizeof OUT), 0);
    CHECK(g_reads < 2 * (256 + 4096) + 16);
    memset(b, 0, N);                                    /* ftyp and then 131071 8-byte 'free' boxes */
    for (uint32_t p = 0; p + 8 <= N; p += 8) { b[p + 3] = 8; memcpy(b + p + 4, "free", 4); }
    memcpy(b + 4, "ftyp", 4);
    CHECK_EQ_INT(get_counted(b, N, sizeof OUT), 0);
    CHECK(g_reads <= 4096 + 4);
    memset(b, 0, N);                                    /* one identification packet of all-255 lacing that never ends */
    for (uint32_t p = 0; p + 27 + 255 * 2 <= N; p += 27 + 2 + 510) { memcpy(b + p, "OggS", 4); b[p + 26] = 2; b[p + 27] = b[p + 28] = 255; }
    CHECK_EQ_INT(get_counted(b, N, sizeof OUT), 0);
    CHECK(g_reads < 2 * (256 + 4096) + 16);
    free(b);
}

static void uslt16(const uint8_t *text, size_t tl, const char *want)   /* encoding 1, empty descriptor, text raw (with its BOM) */
{
    uint8_t b[256];
    b[0] = 0; b[1] = 0;
    memcpy(b + 2, text, tl);
    id3b_begin(&T, 3);
    uslt(&T, 1, b, 2, b + 2, tl);
    id3b_end(&T, 0, 0);
    get(T.b, T.n, sizeof OUT);
    CHECK_STR(OUT, want);
}
static void test_utf16_edges(void)
{
    uslt16((const uint8_t *)"\xFF\xFE" "a\0b\0c", 7, "ab");                  /* odd byte length: the half unit is dropped */
    uslt16((const uint8_t *)"\xFF\xFE" "\x3D\xD8" "A\0", 6, "A");           /* lone high surrogate: the unit after it is kept (M1) */
    uslt16((const uint8_t *)"\xFF\xFE" "\x00\xDC" "B\0", 6, "B");           /* lone low surrogate */
    uslt16((const uint8_t *)"\xFF\xFE" "x\0" "\x3D\xD8", 6, "x");           /* high surrogate at the end */
    uslt16((const uint8_t *)"\xFF\xFE" "\x3D\xD8\x3D\xD8\x35\xDF", 8, "\xF0\x9F\x9C\xB5");   /* high, then a real pair (U+1F735) */
}

static void test_id3_header_forms(void)
{
    id3b_begin(&T, 3);                                  /* tag-level unsynchronisation (v2.3): FF 00 -> FF */
    uint8_t b[] = { 0, 'e', 'n', 'g', 0, 'q', 0xFF, 0x00, 'r' };
    id3b_frame(&T, "USLT", b, sizeof b);
    id3b_end(&T, 0, 0);
    T.b[5] = 0x80;
    get(T.b, T.n, sizeof OUT);
    CHECK_STR(OUT, "q\xC3\xBFr");
    id3b_begin(&T, 4);                                  /* v2.4 data length indicator: 4 bytes before the body */
    uint8_t d[] = { 0, 0, 0, 9, 0, 'e', 'n', 'g', 0, 'd', 'l', 'i', '!' };
    id3b_frame(&T, "USLT", d, sizeof d);
    T.b[10 + 9] = 0x01;
    id3b_end(&T, 0, 0);
    get(T.b, T.n, sizeof OUT);
    CHECK_STR(OUT, "dli!");
    id3b_begin(&T, 3);                                  /* v2.3 extended header: size 6 (not counting itself) + 6 bytes */
    id3b_raw(&T, "\0\0\0\6\0\0\0\0\0\0", 10);
    uslt(&T, 0, "\0", 1, "ext", 3);
    id3b_end(&T, 0, 0);
    T.b[5] = 0x40;
    get(T.b, T.n, sizeof OUT);
    CHECK_STR(OUT, "ext");
    T.b[10] = T.b[11] = T.b[12] = T.b[13] = 0xFF;       /* 4 + 0xFFFFFFFF must not wrap to 3 (M2) */
    CHECK_EQ_INT(get(T.b, T.n, sizeof OUT), 0);
    id3b_begin(&T, 4);                                  /* v2.4 extended header: syncsafe size counting itself */
    id3b_raw(&T, "\0\0\0\6\1\0", 6);
    uslt(&T, 0, "\0", 1, "ext4", 4);
    id3b_end(&T, 0, 0);
    T.b[5] = 0x40;
    get(T.b, T.n, sizeof OUT);
    CHECK_STR(OUT, "ext4");
    pc_reader_t r;                                      /* pc_id3_parse too (the same wrap in parse_main) */
    pc_reader_mem(&r, T.b, (uint32_t)T.n);
    pc_id3_t t;
    id3b_begin(&T, 3);
    id3b_raw(&T, "\xFF\xFF\xFF\xFF\0\0\0\0\0\0", 10);
    id3b_text0(&T, "TIT2", "t");
    id3b_end(&T, 0, 0);
    T.b[5] = 0x40;
    pc_reader_mem(&r, T.b, (uint32_t)T.n);
    CHECK_EQ_INT(pc_id3_parse(&r, &t), 0);
    pc_id3_free(&t);
}

static size_t g_ogg_cl;
static size_t ogg_fixture(uint8_t *o, size_t pad, int per, int extra)
{
    static uint8_t c[100000];
    const char *items[] = { "ARTIST=a", "LYRICS=[00:05.00]ogg" };
    memcpy(c, "\x03vorbis", 7);
    size_t cl = 7 + vc(c + 7, items, 2, pad);
    g_ogg_cl = cl;
    uint8_t id[30] = { 1, 'v', 'o', 'r', 'b', 'i', 's' };
    const uint8_t *pk[] = { id, c };
    size_t pl[] = { 30, cl };
    g_ogg_extra = extra;
    size_t n = ogg_pages(o, pk, pl, 2, per, 77);
    g_ogg_extra = 0;
    return n;
}
static void test_ogg_edges(void)
{
    size_t n = ogg_fixture(F, 3000, 3, 1);              /* pages of another stream between ours */
    get(F, n, sizeof OUT);
    CHECK_STR(OUT, "[00:05.00]ogg");
    n = ogg_fixture(F, 3000, 3, 2);                     /* empty pages of our stream between */
    get(F, n, sizeof OUT);
    CHECK_STR(OUT, "[00:05.00]ogg");
    size_t base = 7 + 4 + 3 + 4 + 4 + 8 + 4 + 20 + 4 + 23;   /* the comment packet without the picture bytes */
    size_t pad = 1000 + (255 - (base + 1000) % 255) % 255;  /* a packet of exactly k * 255 bytes: its lacing ends with a 0 */
    n = ogg_fixture(F, pad, 2, 0);
    CHECK_EQ_INT(g_ogg_cl % 255, 0);
    get(F, n, sizeof OUT);
    CHECK_STR(OUT, "[00:05.00]ogg");
}

static void test_vorbis_edges(void)
{
    uint8_t c[512];
    size_t p = 0;                                       /* a key of 19 characters, then LYRICS */
    p += le_put(c + p, 0);
    p += le_put(c + p, 3);
    const char *it[] = { "ABCDEFGHIJKLMNOPQRS=v", "UNSYNCEDLYRICSXY=no", "LYRICS=yes" };
    for (int i = 0; i < 3; i++) { size_t l = strlen(it[i]); p += le_put(c + p, (uint32_t)l); memcpy(c + p, it[i], l); p += l; }
    size_t n = 42;
    memcpy(F, "fLaC", 4);
    memset(F + 4, 0, 38); F[7] = 34;
    F[n++] = 0x84; F[n++] = 0; F[n++] = (uint8_t)(p >> 8); F[n++] = (uint8_t)p;
    memcpy(F + n, c, p);
    get(F, n + p, sizeof OUT);
    CHECK_STR(OUT, "yes");
    p = 8;                                              /* LYRICS with a length of 0xFFFFFFFF: read to the end of the block, bounded */
    le_put(c + 4, 1);
    p += le_put(c + p, 0xFFFFFFFFu);
    memcpy(c + p, "LYRICS=[00:01]z", 15); p += 15;
    n = 42;
    F[n++] = 0x84; F[n++] = 0; F[n++] = (uint8_t)(p >> 8); F[n++] = (uint8_t)p;
    memcpy(F + n, c, p);
    memset(F + n + p, 'w', 100);                        /* audio after the block is not read */
    size_t l = get(F, n + p + 100, sizeof OUT);
    CHECK_STR(OUT, "[00:01]z");
    CHECK_EQ_INT(l, 8);
}

static size_t mp4_fixture(uint8_t *o)
{
    const char *txt = "[00:07.00]m4a";
    uint8_t d[64], a[256], b[256];
    memset(d, 0, 8); d[3] = 1; memcpy(d + 8, txt, strlen(txt));
    size_t n = box(a, "data", d, 8 + strlen(txt));
    n = box(b, "\251lyr", a, n);
    n = box(a, "ilst", b, n);
    memset(b, 0, 4); memcpy(b + 4, a, n);
    n = box(a, "meta", b, n + 4);
    n = box(b, "udta", a, n);
    n = box(a, "moov", b, n);
    size_t p = box(o, "ftyp", "M4A \0\0\0\0", 8);
    memcpy(o + p, a, n);
    return p + n;
}
static void test_mp4_sizes(void)
{
    static const uint32_t at[] = { 16, 24, 32, 44, 52, 60 };   /* moov udta meta ilst \251lyr data */
    uint8_t m[256];
    size_t n = mp4_fixture(m);
    get(m, n, sizeof OUT);
    CHECK_STR(OUT, "[00:07.00]m4a");
    static const char *const names[] = { "moov", "udta", "meta", "ilst", "\251lyr", "data" };
    for (int i = 0; i < 6; i++) {
        CHECK(!memcmp(m + at[i] + 4, names[i], 4));
        uint8_t f[256];
        memcpy(f, m, n);
        f[at[i] + 3] = (uint8_t)(f[at[i] + 3] + 8);      /* 8 bytes past its parent (or the file) */
        CHECK_EQ_INT(get(f, n, sizeof OUT), 0);
        memset(f + at[i], 0xFF, 4);
        CHECK_EQ_INT(get(f, n, sizeof OUT), 0);
    }
}

static size_t wav_fixture(uint8_t *o)
{
    id3b_begin(&T, 3);
    uslt(&T, 1, "\xFF\xFE\0\0", 4, "\xFF\xFEw\0a\0v\0", 8);
    id3b_end(&T, 0, 0);
    memcpy(o, "RIFF", 4);
    memcpy(o + 8, "WAVE", 4);
    size_t n = 12;
    n += rchunk(o + n, "data", "\1\2\3", 3);
    n += rchunk(o + n, "id3 ", T.b, (uint32_t)T.n);
    le_put(o + 4, (uint32_t)n - 8);
    return n;
}
static void test_mutations(void)
{
    static uint8_t fx[5][70000];
    size_t fn[5];
    id3b_begin(&T, 4);
    uslt(&T, 3, "d\0", 2, "[00:01.00]one\n[00:02.00]two", 27);
    id3b_end(&T, 4, 20);
    memcpy(fx[0], T.b, T.n); fn[0] = T.n;
    {
        const char *items[] = { "TITLE=t", "LYRICS=[00:01.00]flac" };
        uint8_t c[256];
        size_t cl = vc(c, items, 2, 0), n = 42;
        memcpy(fx[1], "fLaC", 4); memset(fx[1] + 4, 0, 38); fx[1][7] = 34;
        fx[1][n++] = 0x84; fx[1][n++] = 0; fx[1][n++] = (uint8_t)(cl >> 8); fx[1][n++] = (uint8_t)cl;
        memcpy(fx[1] + n, c, cl); fn[1] = n + cl;
    }
    fn[2] = ogg_fixture(fx[2], 600, 2, 0);
    fn[3] = mp4_fixture(fx[3]);
    fn[4] = wav_fixture(fx[4]);
    get(fx[4], fn[4], sizeof OUT);
    CHECK_STR(OUT, "wav");
    static uint8_t f[70000];
    uint32_t x = 12345;
#define RND() (x = x * 1103515245u + 12345u, x >> 8)
    for (int k = 0; k < 5; k++) {
        CHECK(get(fx[k], fn[k], sizeof OUT) > 0);       /* each fixture is valid */
        for (int it = 0; it < 3000; it++) {
            size_t n = fn[k];
            memcpy(f, fx[k], n);
            int muts = 1 + (int)(RND() % 3);
            for (int m = 0; m < muts; m++) {
                uint32_t pos = RND() % (uint32_t)n, kind = RND() % 4;
                if (kind == 0) f[pos] = (uint8_t)RND();
                else if (kind == 1 && pos + 4 <= n) { static const uint32_t v[] = { 0, 0xFFFFFFFFu, 0x7FFFFFFFu, 1, 255, 256 }; uint32_t w = v[RND() % 6]; memcpy(f + pos, &w, 4); }
                else if (kind == 2 && pos + 4 <= n) { uint32_t w = RND(); memcpy(f + pos, &w, 4); }
                else n = pos ? pos : 1;                 /* truncation */
            }
            size_t cap = RND() % 4 ? sizeof OUT : 1 + RND() % 24;
            size_t l = get(f, n, cap);
            CHECK(l < cap);
            CHECK_EQ_INT(strlen(OUT), l);
        }
    }
#undef RND
}

int main(void)
{
    RUN(test_bounded_walks);
    RUN(test_utf16_edges);
    RUN(test_id3_header_forms);
    RUN(test_ogg_edges);
    RUN(test_vorbis_edges);
    RUN(test_mp4_sizes);
    RUN(test_mutations);
    RUN(test_uslt_encodings);
    RUN(test_uslt_unsync_and_v22);
    RUN(test_cap);
    RUN(test_flac);
    RUN(test_ogg);
    RUN(test_mp4);
    RUN(test_wav_aiff);
    RUN(test_none_and_garbage);
    return 0;
}
