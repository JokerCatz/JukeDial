// SPDX-License-Identifier: LGPL-2.1-or-later
/* Lyrics embedded in the audio file (pc_lyrics.h). Everything is streamed from the reader through a 256-byte buffer: a byte source over a file
 * range or over one Ogg packet (its segments across pages), a field reader on it (byte limit, ID3 unsynchronisation), and a UTF-8 writer. */
#include "pc/pc_lyrics.h"
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include "pc/pc_id3.h"

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t syncsafe(const uint8_t *p) { return (uint32_t)(p[0] & 0x7f) << 21 | (uint32_t)(p[1] & 0x7f) << 14 | (uint32_t)(p[2] & 0x7f) << 7 | (p[3] & 0x7f); }

/* ---- byte source ---- */
typedef struct {
    const pc_reader_t *r;
    uint32_t pos, end;                 /* range: the next byte and the end; Ogg: the next data byte of the page */
    bool ogg, last, ser_set;           /* Ogg: the segment being read ends the packet; the stream is chosen */
    uint32_t page, serial, seg_left;   /* Ogg: the next page, the stream, bytes left in the segment */
    uint32_t pages, page_max;          /* Ogg: pages looked at (any stream, empty ones too) and the ceiling: a file of empty pages ends here */
    int nseg, si;
    uint8_t seg[255];
    uint8_t buf[256];
    uint16_t bp, bl;
} src_t;

static void src_range(src_t *s, const pc_reader_t *r, uint32_t at, uint32_t n)
{
    memset(s, 0, sizeof *s);
    s->r = r;
    s->pos = at < r->size ? at : r->size;
    s->end = n > r->size - s->pos ? r->size : s->pos + n;
}
#define OGG_IDENT_PAGES 256    /* pages to the end of the identification packet */
#define OGG_TAG_PAGES 4096     /* and then to the end of the comment packet (a big picture in it: about 4 KB a page from most encoders) */
/* Ogg: the next page of the stream (the first page picks it) */
static bool ogg_page(src_t *s)
{
    while (s->pages < s->page_max) {
        s->pages++;
        uint8_t h[27];
        if (s->r->read(s->r->u, s->page, h, 27) != 27 || memcmp(h, "OggS", 4)) return false;
        int n = h[26];
        if (s->r->read(s->r->u, s->page + 27, s->seg, (uint32_t)n) != n) return false;
        uint32_t body = 0, ser = le32(h + 14);
        for (int i = 0; i < n; i++) body += s->seg[i];
        uint32_t data = s->page + 27 + (uint32_t)n;
        s->page = data + body;
        if (!s->ser_set) s->serial = ser, s->ser_set = true;
        if (ser != s->serial) continue;
        s->pos = data;
        s->nseg = n;
        s->si = 0;
        return true;
    }
    return false;
}
/* Ogg: makes seg_left > 0, or false at the end of the packet */
static bool ogg_seg(src_t *s)
{
    while (!s->seg_left) {
        if (s->last) return false;
        if (s->si >= s->nseg && !ogg_page(s)) return false;
        if (s->si >= s->nseg) continue;               /* a page without segments */
        uint8_t v = s->seg[s->si++];
        s->seg_left = v;
        s->last = v < 255;
    }
    return true;
}
static void ogg_next_packet(src_t *s) { s->last = false; s->seg_left = 0; s->bp = s->bl = 0; }

static bool fill(src_t *s)
{
    uint32_t n;
    if (s->ogg) {
        if (!ogg_seg(s)) return false;
        n = s->seg_left < sizeof s->buf ? s->seg_left : (uint32_t)sizeof s->buf;
        s->seg_left -= n;
    } else {
        n = s->end - s->pos < sizeof s->buf ? s->end - s->pos : (uint32_t)sizeof s->buf;
        if (!n) return false;
    }
    if (s->r->read(s->r->u, s->pos, s->buf, n) != (int)n) { s->end = s->pos; s->seg_left = 0; s->last = true; return false; }
    s->pos += n;
    s->bp = 0;
    s->bl = (uint16_t)n;
    return true;
}
static int src_byte(src_t *s)
{
    if (s->bp == s->bl && !fill(s)) return -1;
    return s->buf[s->bp++];
}
/* skips n bytes without reading them (a cover before the lyrics); false when the source ends first */
static bool src_skip(src_t *s, uint32_t n)
{
    uint32_t have = (uint32_t)(s->bl - s->bp), k = have < n ? have : n;
    s->bp = (uint16_t)(s->bp + k);
    n -= k;
    while (n) {
        if (s->ogg) {
            if (!ogg_seg(s)) return false;
            k = s->seg_left < n ? s->seg_left : n;
            s->seg_left -= k;
        } else {
            if (s->pos == s->end) return false;
            k = s->end - s->pos < n ? s->end - s->pos : n;
        }
        s->pos += k;
        n -= k;
    }
    return true;
}
static bool src_read(src_t *s, uint8_t *d, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) {
        int b = src_byte(s);
        if (b < 0) return false;
        d[i] = (uint8_t)b;
    }
    return true;
}

/* ---- a field: at most lim bytes of the source, ID3 unsynchronisation (FF 00 -> FF) undone ---- */
typedef struct { src_t *s; uint32_t lim; bool unsync, ff; } fld_t;
static int fbyte(fld_t *f)
{
    if (!f->lim) return -1;
    int b = src_byte(f->s);
    if (b < 0) { f->lim = 0; return -1; }
    f->lim--;
    if (f->unsync && f->ff && b == 0) {
        f->ff = false;
        return fbyte(f);
    }
    f->ff = b == 0xFF;
    return b;
}

/* ---- the UTF-8 output ---- */
typedef struct { char *p; size_t cap, n, lead; bool full; } out_t;
static void put_raw(out_t *o, uint8_t b)          /* a byte of UTF-8 text as it is; full: back to the last character start */
{
    if (o->full) return;
    if (o->n + 1 >= o->cap) {
        o->full = true;
        if ((b & 0xC0) == 0x80) o->n = o->lead;
        return;
    }
    if ((b & 0xC0) != 0x80) o->lead = o->n;
    o->p[o->n++] = (char)b;
}
static void put_cp(out_t *o, uint32_t c)
{
    uint8_t t[4];
    size_t k;
    if (c < 0x80) t[0] = (uint8_t)c, k = 1;
    else if (c < 0x800) t[0] = (uint8_t)(0xC0 | c >> 6), t[1] = (uint8_t)(0x80 | (c & 0x3F)), k = 2;
    else if (c < 0x10000) t[0] = (uint8_t)(0xE0 | c >> 12), t[1] = (uint8_t)(0x80 | (c >> 6 & 0x3F)), t[2] = (uint8_t)(0x80 | (c & 0x3F)), k = 3;
    else t[0] = (uint8_t)(0xF0 | c >> 18), t[1] = (uint8_t)(0x80 | (c >> 12 & 0x3F)), t[2] = (uint8_t)(0x80 | (c >> 6 & 0x3F)), t[3] = (uint8_t)(0x80 | (c & 0x3F)), k = 4;
    if (o->full || o->n + k >= o->cap) { o->full = true; return; }
    memcpy(o->p + o->n, t, k);
    o->n += k;
    o->lead = o->n;
}

/* one UTF-16 code unit, -1 at the end */
static int unit(fld_t *f, bool be)
{
    int a = fbyte(f), b = fbyte(f);
    if (a < 0 || b < 0) return -1;
    return be ? a << 8 | b : b << 8 | a;
}
/* ID3 text in encoding enc (0 Latin-1, 1 UTF-16 with BOM, 2 UTF-16BE, 3 UTF-8) up to its terminator; out NULL: skipped */
static void id3_text(fld_t *f, uint8_t enc, out_t *o)
{
    if (enc == 1 || enc == 2) {
        bool be = enc == 2, first = true;
        int u = unit(f, be);
        while (u > 0 && !(o && o->full)) {
            if (first && enc == 1 && (u == 0xFEFF || u == 0xFFFE)) { if (u == 0xFFFE) be = !be; first = false; u = unit(f, be); continue; }
            first = false;
            uint32_t c = (uint32_t)u;
            u = unit(f, be);
            if (!o) continue;
            if (c >= 0xD800 && c < 0xDC00) {           /* a surrogate pair; a lone half is dropped and the unit after it read on its own */
                if (u < 0xDC00 || u > 0xDFFF) continue;
                c = 0x10000 + ((c - 0xD800) << 10) + ((uint32_t)u - 0xDC00);
                u = unit(f, be);
            } else if (c >= 0xDC00 && c < 0xE000) continue;
            put_cp(o, c);
        }
        return;
    }
    for (int b; (b = fbyte(f)) > 0 && !(o && o->full);) {
        if (!o) continue;
        if (enc == 3) put_raw(o, (uint8_t)b);
        else put_cp(o, (uint32_t)b);
    }
}

/* ---- ID3v2 USLT ---- */
static void id3_lyrics(const pc_reader_t *r, uint32_t at, uint32_t avail, out_t *o)
{
    uint8_t h[10];
    if (avail < 10 || r->read(r->u, at, h, 10) != 10 || memcmp(h, "ID3", 3) || h[3] < 2 || h[3] > 4 || (h[6] | h[7] | h[8] | h[9]) & 0x80) return;
    const int ver = h[3];
    const bool tag_unsync = h[5] & 0x80;
    uint32_t len = syncsafe(h + 6);
    if (len > avail - 10) len = avail - 10;
    const uint32_t end = at + 10 + len;
    uint32_t pos = at + 10;
    if (ver > 2 && (h[5] & 0x40)) {                   /* extended header */
        uint8_t e[4];
        if (r->read(r->u, pos, e, 4) != 4) return;
        uint64_t x = ver == 4 ? syncsafe(e) : 4 + (uint64_t)be32(e);
        if (x > end - pos) return;
        pos += x;
    }
    const uint32_t fh_len = ver == 2 ? 6 : 10;
    for (int guard = 0; guard < 4096 && pos + fh_len <= end; guard++) {
        uint8_t fh[10];
        if (r->read(r->u, pos, fh, fh_len) != (int)fh_len) return;
        const uint32_t idl = ver == 2 ? 3 : 4;
        for (uint32_t i = 0; i < idl; i++)
            if (!((fh[i] >= 'A' && fh[i] <= 'Z') || (fh[i] >= '0' && fh[i] <= '9'))) return;   /* padding or garbage */
        uint32_t size = ver == 2 ? (uint32_t)fh[3] << 16 | (uint32_t)fh[4] << 8 | fh[5] : ver == 4 ? syncsafe(fh + 4) : be32(fh + 4);
        if (size > end - pos - fh_len) return;
        uint32_t body = pos + fh_len;
        pos = body + size;
        if (ver == 2 ? memcmp(fh, "ULT", 3) : memcmp(fh, "USLT", 4)) continue;
        const uint8_t fmt = ver == 2 ? 0 : fh[9];
        if (ver == 4 ? (fmt & 0x0C) : (fmt & 0xC0)) continue;          /* compressed / encrypted */
        if (ver == 4 && (fmt & 0x01)) {                                 /* data length indicator */
            if (size < 4) continue;
            body += 4;
            size -= 4;
        }
        src_t s;
        src_range(&s, r, body, size);
        fld_t f = { &s, size, tag_unsync || (ver == 4 && (fmt & 0x02)), false };
        int enc = fbyte(&f);
        if (enc < 0 || enc > 3) continue;
        for (int i = 0; i < 3; i++) fbyte(&f);                         /* language */
        id3_text(&f, (uint8_t)enc, NULL);                              /* content descriptor */
        id3_text(&f, (uint8_t)enc, o);
        if (o->n) return;
        o->full = false;
    }
}

/* ---- Vorbis comments (the source is at the comment header's vendor length) ---- */
static void vorbis_lyrics(src_t *s, out_t *o)
{
    uint8_t b[4];
    if (!src_read(s, b, 4) || !src_skip(s, le32(b)) || !src_read(s, b, 4)) return;
    const uint32_t cnt = le32(b);
    for (uint32_t i = 0; i < cnt && i < 10000; i++) {
        if (!src_read(s, b, 4)) return;
        uint32_t l = le32(b), k = 0;
        char key[16];
        int c = 0;
        while (k < l && k < sizeof key && c != '=') {
            if ((c = src_byte(s)) < 0) return;
            if (c != '=') key[k++] = (char)c;
        }
        if (c == '=' && ((k == 6 && !strncasecmp(key, "LYRICS", 6)) || (k == 14 && !strncasecmp(key, "UNSYNCEDLYRICS", 14)))) {
            fld_t f = { s, l - k - 1, false, false };
            for (int v; (v = fbyte(&f)) > 0 && !o->full;) put_raw(o, (uint8_t)v);
            if (o->n) return;
            o->full = false;
            if (!src_skip(s, f.lim)) return;
            continue;
        }
        if (!src_skip(s, l - k - (c == '=' ? 1 : 0))) return;
    }
}
static void flac_lyrics(const pc_reader_t *r, out_t *o)
{
    uint32_t pos = 4;
    for (int guard = 0; guard < 64; guard++) {
        uint8_t bh[4];
        if (r->read(r->u, pos, bh, 4) != 4) return;
        uint32_t len = (uint32_t)bh[1] << 16 | (uint32_t)bh[2] << 8 | bh[3];
        pos += 4;
        if (len > r->size - pos) return;
        if ((bh[0] & 0x7f) == 4) {
            src_t s;
            src_range(&s, r, pos, len);
            vorbis_lyrics(&s, o);
            return;
        }
        pos += len;
        if (bh[0] & 0x80) return;
    }
}
static void ogg_lyrics(const pc_reader_t *r, out_t *o)
{
    src_t s;
    src_range(&s, r, 0, 0);
    s.ogg = true;
    s.page_max = OGG_IDENT_PAGES;
    while (src_byte(&s) >= 0) src_skip(&s, 0xFFFFFFFFu);             /* the identification packet */
    ogg_next_packet(&s);
    s.page_max = s.pages + OGG_TAG_PAGES;
    uint8_t h[8];
    if (!src_read(&s, h, 7)) return;
    if (!memcmp(h, "\x03vorbis", 7)) vorbis_lyrics(&s, o);
    else if (!memcmp(h, "OpusTag", 7) && src_byte(&s) == 's') vorbis_lyrics(&s, o);
}

/* ---- MP4 ilst '\251lyr' ---- */
#define MP4_BOXES 4096   /* boxes looked at per level: a file of tiny boxes ends here */
static int mp4_find(const pc_reader_t *r, uint32_t from, uint32_t to, const char *type, uint32_t *body, uint32_t *blen)
{
    uint8_t h[8];
    int k = 0;
    for (uint32_t p = from; p + 8 <= to && k < MP4_BOXES; k++) {
        if (r->read(r->u, p, h, 8) != 8) return -1;
        uint32_t sz = be32(h);
        if (sz < 8 || sz > to - p) return -1;
        if (!memcmp(h + 4, type, 4)) { *body = p + 8; *blen = sz - 8; return 0; }
        p += sz;
    }
    return -1;
}
static void mp4_lyrics(const pc_reader_t *r, out_t *o)
{
    uint32_t mv, mvl, ud, udl, me, mel, il, ill, ly, lyl, d, dl;
    if (mp4_find(r, 0, r->size, "moov", &mv, &mvl) || mp4_find(r, mv, mv + mvl, "udta", &ud, &udl) ||
        mp4_find(r, ud, ud + udl, "meta", &me, &mel) || mel < 4 || mp4_find(r, me + 4, me + mel, "ilst", &il, &ill) ||
        mp4_find(r, il, il + ill, "\251lyr", &ly, &lyl) || mp4_find(r, ly, ly + lyl, "data", &d, &dl) || dl < 8) return;
    uint8_t hd[4];
    if (r->read(r->u, d, hd, 4) != 4 || (be32(hd) & 0xffffff) != 1) return;   /* 1 = UTF-8 */
    src_t s;
    src_range(&s, r, d + 8, dl - 8);
    fld_t f = { &s, dl - 8, false, false };
    for (int v; (v = fbyte(&f)) > 0 && !o->full;) put_raw(o, (uint8_t)v);
}

size_t pc_lyrics_embedded(const pc_reader_t *r, char *out, size_t cap)
{
    if (!cap) return 0;
    out[0] = 0;
    if (cap < 2) return 0;
    out_t o = { out, cap, 0, 0, false };
    uint8_t h[8];
    if (r->read(r->u, 0, h, 8) != 8) return 0;
    uint32_t off, len;
    if (!memcmp(h, "ID3", 3)) id3_lyrics(r, 0, r->size, &o);
    else if (!memcmp(h, "fLaC", 4)) flac_lyrics(r, &o);
    else if (!memcmp(h, "OggS", 4)) ogg_lyrics(r, &o);
    else if (!memcmp(h + 4, "ftyp", 4)) mp4_lyrics(r, &o);
    else if (pc_id3_chunk(r, &off, &len)) id3_lyrics(r, off, len < r->size - off ? len : r->size - off, &o);
    out[o.n] = 0;
    return o.n;
}
