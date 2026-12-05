// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pc/pc_library.h"
#include "pc/pc_paths.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "pc/pc_chipseq.h"
#include "pc/pc_id3.h"
#include "pc/pc_io.h"
#include "pc/pc_utf.h"

#define MAGIC "JCLB"
#define TAIL "BLCJ"
#define VERSION 8u   /* 2: FLAC, 3: Ogg Vorbis / Opus, 4: M4A / WAV, 5: MOD / XM / S3M / IT, 6: ReplayGain, 7: folder tree,
                     * 8: the whole card is the library (export / music / 音乐 / 音樂 flattened; a v7 index knows only export -> rescan);
                     *    the same rescan also gives WAV files the LIST/INFO and id3-chunk tags of branch wavlyr */

static bool ends_with(const char *n, const char *ext)
{
    size_t l = strlen(n), e = strlen(ext);
    return l > e && !strcasecmp(n + l - e, ext);
}
bool pc_library_is_audio(const char *name)
{
    return ends_with(name, ".mp3") || ends_with(name, ".flac") || ends_with(name, ".ogg") || ends_with(name, ".oga") || ends_with(name, ".opus") ||
           ends_with(name, ".m4a") || ends_with(name, ".wav") ||
           ends_with(name, ".aif") || ends_with(name, ".aiff") || ends_with(name, ".aifc") || ends_with(name, ".mpc") || ends_with(name, ".tta") || ends_with(name, ".ahx") || ends_with(name, ".hvl") || ends_with(name, ".p8") || ends_with(name, ".p8.png") || ends_with(name, ".ym") || ends_with(name, ".sid") || pc_opl_ext(strrchr(name, '.')) || ends_with(name, ".adx") || ends_with(name, ".vag") || ends_with(name, ".brstm") ||
           (strrchr(name, '.') > name && pc_xmp_ext(strrchr(name, '.')));
}

/* ---- memory for the big blocks (name lists, weights): PSRAM on the board, set by the app; realloc / free elsewhere ---- */
static void *(*s_big_realloc)(void *, size_t);
static void (*s_big_free)(void *);
void pc_bigmem_set(void *(*realloc_fn)(void *, size_t), void (*free_fn)(void *)) { s_big_realloc = realloc_fn; s_big_free = free_fn; }
void *pc_bigmem_realloc(void *p, size_t n) { return s_big_realloc ? s_big_realloc(p, n) : realloc(p, n); }
void pc_bigmem_free(void *p) { if (s_big_free) s_big_free(p); else free(p); }

/* the names of one directory: ONE growing text block and an offset table, not one allocation per name (5,000 files in a folder must not
 * put 5,000 small blocks into internal RAM). Both start at or above the 1 KiB where the target's allocator leaves internal RAM. */
typedef struct { char *blob; uint32_t *off; int n, cap; size_t len, bcap; } names_t;
typedef struct { names_t dirs, files; uint32_t big, longp; } listing_t;   /* big: files left out for their size; longp: entries whose path is too long */

static int names_add(names_t *s, const char *name)
{
    const size_t l = strlen(name) + 1;
    if (s->n == s->cap) {
        int cap = s->cap ? s->cap * 2 : 256;
        uint32_t *o = pc_bigmem_realloc(s->off, (size_t)cap * sizeof *o);
        if (!o) return -ENOMEM;
        s->off = o;
        s->cap = cap;
    }
    if (s->len + l > s->bcap) {
        size_t c = s->bcap ? s->bcap : 4096;
        while (s->len + l > c) c *= 2;
        char *b = pc_bigmem_realloc(s->blob, c);
        if (!b) return -ENOMEM;
        s->blob = b;
        s->bcap = c;
    }
    memcpy(s->blob + s->len, name, l);
    s->off[s->n++] = (uint32_t)s->len;
    s->len += l;
    return 0;
}
static const char *names_at(const names_t *s, int i) { return s->blob + s->off[i]; }
static void names_free(names_t *s) { pc_bigmem_free(s->blob); pc_bigmem_free(s->off); memset(s, 0, sizeof *s); }
/* heap sort of the offsets by strcmp of what they point at (qsort has no context argument; no recursion, no allocation) */
static void names_sift(const names_t *s, uint32_t *v, int root, int n)
{
    for (int c; (c = 2 * root + 1) < n; root = c) {
        if (c + 1 < n && strcmp(s->blob + v[c], s->blob + v[c + 1]) < 0) c++;
        if (strcmp(s->blob + v[root], s->blob + v[c]) >= 0) return;
        uint32_t t = v[root]; v[root] = v[c]; v[c] = t;
    }
}
static void names_sort(names_t *s)
{
    uint32_t *v = s->off;
    for (int i = s->n / 2 - 1; i >= 0; i--) names_sift(s, v, i, s->n);
    for (int e = s->n - 1; e > 0; e--) { uint32_t t = v[0]; v[0] = v[e]; v[e] = t; names_sift(s, v, 0, e); }
}

/* the entries of dir, one readdir pass: sub-directories into ls->dirs, audio regular files into ls->files (both sorted). A file bigger than PC_FILE_MAX is not listed and
 * counts in ls->big; an entry whose path does not fit the 512-byte buffers counts in ls->longp. d_type decides first (the ESP-IDF FAT VFS fills DT_DIR / DT_REG):
 * only audio files are stat'ed (for the size), so a big folder of photos costs no f_stat per file (2026-12-05: the whole card is scanned now);
 * DT_UNKNOWN (and a host symlink) falls back to stat. The size is read as unsigned 64-bit: on the target off_t is 32-bit signed, so 2 GiB up to 4 GiB
 * arrive negative and the sign extension makes them huge, and the patched FatFs VFS (tools/fatfs_exfat) saturates anything bigger to -1; on the host
 * off_t is 64-bit and the value is exact. */
static int list(const char *dir, listing_t *ls)
{
    DIR *d = opendir(dir);
    if (!d) return -errno;
    struct dirent *e;
    int rc = 0;
    char p[512];
    const size_t dl = strlen(dir);
    while (!rc && (e = readdir(d))) {
        const char *n = e->d_name;
        if (n[0] == '.') continue;
        if (!strcasecmp(n, PC_INT_NAME)) continue;       /* the device's own folder is never music (FAT names: any case) */
        const bool audio = pc_library_is_audio(n);
        bool isdir = e->d_type == DT_DIR;
        if (!isdir && e->d_type != DT_UNKNOWN && e->d_type != DT_LNK && !(e->d_type == DT_REG && audio)) continue;   /* a non-audio file: not even stat'ed */
        if (dl + 1 + strlen(n) >= (isdir ? sizeof p - 2 : sizeof p)) { if (isdir || audio) ls->longp++; continue; }
        snprintf(p, sizeof p, "%s/%s", dir, n);
        struct stat st;
        if (!isdir || e->d_type != DT_DIR) {
            if (stat(p, &st)) continue;
            isdir = S_ISDIR(st.st_mode);
            if (isdir && dl + 1 + strlen(n) >= sizeof p - 2) { ls->longp++; continue; }
        }
        if (isdir) rc = names_add(&ls->dirs, n);
        else if (S_ISREG(st.st_mode) && audio) {
            if ((uint64_t)st.st_size > PC_FILE_MAX) ls->big++;
            else rc = names_add(&ls->files, n);
        }
    }
    closedir(d);
    if (!rc) { names_sort(&ls->dirs); names_sort(&ls->files); }
    return rc;
}

static int pool_add(pc_library_t *l, uint32_t *cap, const char *s, uint32_t *off)
{
    size_t n = strlen(s) + 1;
    if (l->pool_len + n > *cap) {
        uint32_t c = *cap ? *cap : 4096;
        while (l->pool_len + n > c) c *= 2;
        char *p = realloc(l->pool, c);
        if (!p) return -ENOMEM;
        l->pool = p;
        *cap = c;
    }
    memcpy(l->pool + l->pool_len, s, n);
    *off = l->pool_len;
    l->pool_len += (uint32_t)n;
    return 0;
}

void pc_library_free(pc_library_t *lib)
{
    free(lib->tracks);
    free(lib->folders);
    free(lib->pool);
    memset(lib, 0, sizeof *lib);
}

typedef struct {
    pc_library_t *lib;
    uint32_t pool_cap;
    int tcap, fcap, done, dirs;            /* dirs: directories read, the callback also runs every 8 of them (a card of folders without songs yields too) */
    pc_scan_cb cb;
    void *u;
    char path[512];                        /* the directory being read; a file's path is made in place (then cut back) */
} scan_t;

/* one song: s->path is the file's path. folder: its folder number or PC_NO_FOLDER; fname: the folder's name, the artist of a song without a tag */
static int add_song(scan_t *s, const char *file, unsigned folder, const char *fname)
{
    pc_library_t *lib = s->lib;
    if (lib->n == s->tcap) {
        int c = s->tcap ? s->tcap * 2 : 256;
        pc_track_t *t = realloc(lib->tracks, (size_t)c * sizeof *t);
        if (!t) return -ENOMEM;
        lib->tracks = t;
        s->tcap = c;
    }
    pc_id3_t tag;
    memset(&tag, 0, sizeof tag);
    pc_rg_clear(&tag.rg);                   /* also when the file cannot be opened */
    const char *dot = strrchr(file, '.');
    FILE *fp = dot && pc_ext_scan_blind(dot) ? NULL : fopen(s->path, "rb");   /* an experimental format with the setting off: the name only, the file is not opened (tier 2026-11-18) */
    pc_reader_t r;
    if (fp && !pc_reader_file(&r, fp)) pc_id3_parse(&r, &tag);
    if (fp) fclose(fp);
    if (!tag.title[0]) {                    /* file name without extension */
        char name[256];
        snprintf(name, sizeof name, "%s", file);
        char *dot = strrchr(name, '.');
        if (dot) *dot = 0;
        pc_utf8_copy(tag.title, sizeof tag.title, name);
    }
    if (!tag.artist[0]) pc_utf8_copy(tag.artist, sizeof tag.artist, fname);
    pc_track_t *t = &lib->tracks[lib->n];
    memset(t, 0, sizeof *t);
    int rc = pool_add(lib, &s->pool_cap, s->path, &t->path);
    if (!rc) rc = pool_add(lib, &s->pool_cap, tag.title, &t->title);
    if (!rc) rc = pool_add(lib, &s->pool_cap, tag.artist, &t->artist);
    if (!rc) rc = pool_add(lib, &s->pool_cap, tag.album, &t->album);
    t->date = tag.date;
    t->track = tag.track;
    t->folder = (uint16_t)folder;
    t->apic_off = tag.apic_off;
    t->apic_len = tag.apic_len;
    t->rg = tag.rg;
    pc_id3_free(&tag);
    if (rc) return rc;
    if (t->date > lib->newest_date) lib->newest_date = t->date;
    lib->n++;
    if (s->cb && ++s->done % 16 == 0) s->cb(s->done, s->u);
    return 0;
}

static void listing_free(listing_t *ls) { names_free(&ls->dirs); names_free(&ls->files); }

/* The directory in s->path[0..dirlen) at depth >= 1 (a sub-folder of a music root). Its folder entry is made BEFORE its songs (pre-order) and taken back
 * when nothing playable lives under it (*kept false). An unreadable sub-folder is left out (only running out of memory fails the scan). */
static int scan_dir(scan_t *s, size_t dirlen, int depth, int parent, const char *name, bool *kept)
{
    pc_library_t *lib = s->lib;
    int rc, fidx;
    const uint32_t pool0 = lib->pool_len;
    *kept = true;
    listing_t ls;
    memset(&ls, 0, sizeof ls);
    if (s->cb && ++s->dirs % 8 == 0) s->cb(s->done, s->u);
    rc = list(s->path, &ls);
    lib->skipped_big += ls.big;
    lib->skipped_long += ls.longp;
    if (rc) { listing_free(&ls); *kept = false; return rc == -ENOMEM ? rc : 0; }
    const int first = lib->n;
    if (lib->nfolders >= (int)PC_NO_FOLDER) { listing_free(&ls); *kept = false; return 0; }
    if (lib->nfolders == s->fcap) {
        int c = s->fcap ? s->fcap * 2 : 64;
        pc_folder_t *f = realloc(lib->folders, (size_t)c * sizeof *f);
        if (!f) { listing_free(&ls); return -ENOMEM; }
        lib->folders = f;
        s->fcap = c;
    }
    fidx = lib->nfolders++;
    pc_folder_t *f = &lib->folders[fidx];
    memset(f, 0, sizeof *f);
    f->parent = parent;
    f->first = first;
    if ((rc = pool_add(lib, &s->pool_cap, name, &f->name)) || (rc = pool_add(lib, &s->pool_cap, s->path, &f->path))) { listing_free(&ls); return rc; }
    for (int i = 0; !rc && i < ls.files.n; i++) {                     /* own songs first */
        const char *fn = names_at(&ls.files, i);
        const size_t l = strlen(fn);
        if (dirlen + 1 + l >= sizeof s->path) { lib->skipped_long++; continue; }   /* a path the buffer cannot hold (list() drops these already) */
        s->path[dirlen] = '/';
        memcpy(s->path + dirlen + 1, fn, l + 1);
        rc = add_song(s, fn, (unsigned)fidx, name);
        s->path[dirlen] = 0;
    }
    names_free(&ls.files);                                            /* before the children: the file list is not needed below */
    const int own = lib->n - first;
    int nchild = 0;
    if (depth < PC_LIB_DEPTH) {
        for (int i = 0; !rc && i < ls.dirs.n; i++) {
            const char *dn = names_at(&ls.dirs, i);
            const size_t l = strlen(dn);
            if (dirlen + 1 + l >= sizeof s->path - 2) { lib->skipped_long++; continue; }
            s->path[dirlen] = '/';
            memcpy(s->path + dirlen + 1, dn, l + 1);
            bool k;
            rc = scan_dir(s, dirlen + 1 + l, depth + 1, fidx, dn, &k);
            s->path[dirlen] = 0;
            if (k) nchild++;
        }
    }
    names_free(&ls.dirs);
    if (rc) return rc;
    f = &lib->folders[fidx];
    f->count = own;
    f->sub_count = lib->n - first;
    f->nsub = lib->nfolders - fidx;
    f->nchild = nchild;
    if (!f->sub_count) { lib->nfolders = fidx; lib->pool_len = pool0; *kept = false; }   /* nothing playable below: not a folder (as before) */
    return 0;
}

/* ---- the card as the library (2026-12-05): every folder at any depth; export / music / 音乐 / 音樂 flattened into the top; content folders skipped ---- */
bool pc_library_is_root_name(const char *name)
{
    return !strcasecmp(name, PC_EXPORT_NAME) || !strcasecmp(name, "music") || !strcmp(name, "音乐") || !strcmp(name, "音樂");   /* Simplified, Traditional */
}

bool pc_library_skip_top(const char *name)
{
    static const char *const own[] = { PC_INT_NAME, PC_PHOTOS_NAME, PC_LISTS_NAME, PC_VOCAB_NAME, PC_CHIP_NAME, PC_FORTUNE_NAME, PC_INST_NAME };   /* the device's and the other content */
    static const char *const sys[] = { "System Volume Information", "LOST.DIR", "$RECYCLE.BIN", "RECYCLER", "Android" };                       /* what Windows / Android leave */
    for (unsigned i = 0; i < sizeof own / sizeof *own; i++) if (!strcasecmp(name, own[i])) return true;   /* FAT names: any case */
    for (unsigned i = 0; i < sizeof sys / sizeof *sys; i++) if (!strcasecmp(name, sys[i])) return true;
    return !strncasecmp(name, "FOUND.", 6) && strlen(name) == 9 && name[6] >= '0' && name[6] <= '9' && name[7] >= '0' && name[7] <= '9' && name[8] >= '0' && name[8] <= '9';   /* chkdsk */
}

static int root_cmp(const char *a, const char *b)                    /* export (any case) first, then strcmp (on the base names) */
{
    const bool ea = !strcasecmp(a, PC_EXPORT_NAME), eb = !strcasecmp(b, PC_EXPORT_NAME);
    return ea != eb ? (ea ? -1 : 1) : strcmp(a, b);
}

bool pc_library_card_has_music(const char *card)
{
    DIR *d = opendir(card);
    if (!d) return false;
    struct dirent *e;
    bool any = false;
    while (!any && (e = readdir(d))) {
        if (e->d_name[0] == '.' || pc_library_skip_top(e->d_name)) continue;
        char p[PC_LIB_ROOT_LEN];
        struct stat st;
        if (snprintf(p, sizeof p, "%s/%s", card, e->d_name) >= (int)sizeof p || stat(p, &st)) continue;
        any = S_ISDIR(st.st_mode) || (S_ISREG(st.st_mode) && pc_library_is_audio(e->d_name));
    }
    closedir(d);
    return any;
}

int pc_library_find_roots(const char *card, char roots[][PC_LIB_ROOT_LEN], int max)
{
    size_t cl = strlen(card);
    while (cl > 1 && card[cl - 1] == '/') cl--;                       /* "card/" is "card" */
    int n = 0;
    DIR *d = opendir(card);
    if (!d) return 0;
    struct dirent *e;
    while (max > 0 && (e = readdir(d))) {
        if (!pc_library_is_root_name(e->d_name)) continue;
        char p[PC_LIB_ROOT_LEN];
        struct stat st;
        if (snprintf(p, sizeof p, "%.*s/%s", (int)cl, card, e->d_name) >= (int)sizeof p || stat(p, &st) || !S_ISDIR(st.st_mode)) continue;
        int i = n;                                                    /* insert in order (a handful of names); past max the last one drops out */
        while (i > 0 && root_cmp(roots[i - 1] + cl + 1, e->d_name) > 0) i--;
        if (i >= max) continue;
        for (int j = n < max ? n : max - 1; j > i; j--) memcpy(roots[j], roots[j - 1], PC_LIB_ROOT_LEN);
        memcpy(roots[i], p, sizeof p);
        if (n < max) n++;
    }
    closedir(d);
    return n;
}

/* a top folder of the merged root: which source it is in and its name (an offset into that source's dir names) */
typedef struct { int src; uint32_t off; } topdir_t;
static int top_cmp(const listing_t *ls, topdir_t a, topdir_t b)
{
    const int c = strcmp(ls[a.src].dirs.blob + a.off, ls[b.src].dirs.blob + b.off);
    return c ? c : a.src - b.src;                                     /* the same name in two sources: source order */
}
static void top_sift(const listing_t *ls, topdir_t *v, int root, int n)
{
    for (int c; (c = 2 * root + 1) < n; root = c) {
        if (c + 1 < n && top_cmp(ls, v[c], v[c + 1]) < 0) c++;
        if (top_cmp(ls, v[root], v[c]) >= 0) return;
        topdir_t t = v[root]; v[root] = v[c]; v[c] = t;
    }
}

#define SRC_MAX (1 + PC_LIB_ROOTS)
/* several source folders merged into one music root: their own songs are the root's (source by source), their sub-folders its children (by name).
 * card: src[0] is the card, whose sub-folders named like a root (flattened as src[1..]) or skipped by pc_library_skip_top are left out.
 * src[0] that cannot be read fails the scan; a later source that cannot be read is left out (only running out of memory is fatal). */
static int scan_merged(const char *const *src, int nsrc, bool card, pc_library_t *lib, pc_scan_cb cb, void *u)
{
    memset(lib, 0, sizeof *lib);
    if (nsrc <= 0) return -ENOENT;
    if (nsrc > SRC_MAX) nsrc = SRC_MAX;
    scan_t s;
    memset(&s, 0, sizeof s);
    s.lib = lib;
    s.cb = cb;
    s.u = u;
    listing_t ls[SRC_MAX];
    size_t rl[SRC_MAX];
    memset(ls, 0, sizeof ls);
    topdir_t *top = NULL;
    int rc = 0, ntop = 0;
    for (int r = 0; !rc && r < nsrc; r++) {                           /* every source listed up front; only the first (the card) failing fails the scan */
        rl[r] = strlen(src[r]);
        while (rl[r] > 1 && src[r][rl[r] - 1] == '/') rl[r]--;
        if (rl[r] >= sizeof s.path - 2) { rc = -ENAMETOOLONG; break; }
        memcpy(s.path, src[r], rl[r]);
        s.path[rl[r]] = 0;
        rc = list(s.path, &ls[r]);
        if (rc && r && rc != -ENOMEM) { listing_free(&ls[r]); memset(&ls[r], 0, sizeof ls[r]); rc = 0; continue; }   /* an unreadable flattened folder: left out */
        lib->skipped_big += ls[r].big;
        lib->skipped_long += ls[r].longp;
        ntop += ls[r].dirs.n;
    }
    for (int r = 0; !rc && r < nsrc; r++) {                           /* the root's own songs: source by source, each in name order */
        memcpy(s.path, src[r], rl[r]);
        s.path[rl[r]] = 0;
        for (int i = 0; !rc && i < ls[r].files.n; i++) {
            const char *fn = names_at(&ls[r].files, i);
            const size_t l = strlen(fn);
            if (rl[r] + 1 + l >= sizeof s.path) { lib->skipped_long++; continue; }
            s.path[rl[r]] = '/';
            memcpy(s.path + rl[r] + 1, fn, l + 1);
            rc = add_song(&s, fn, PC_NO_FOLDER, "");
            s.path[rl[r]] = 0;
        }
        names_free(&ls[r].files);
    }
    if (!rc) lib->root_own = lib->n;
    if (!rc && ntop && !(top = pc_bigmem_realloc(NULL, (size_t)ntop * sizeof *top))) rc = -ENOMEM;
    if (!rc && ntop) {                                                /* the top folders of all sources, merged in name order */
        int k = 0;
        for (int r = 0; r < nsrc; r++)
            for (int i = 0; i < ls[r].dirs.n; i++) {
                const char *dn = names_at(&ls[r].dirs, i);
                if (card && !r && (pc_library_is_root_name(dn) || pc_library_skip_top(dn))) continue;
                top[k++] = (topdir_t){ r, ls[r].dirs.off[i] };
            }
        ntop = k;
        for (int i = ntop / 2 - 1; i >= 0; i--) top_sift(ls, top, i, ntop);
        for (int e = ntop - 1; e > 0; e--) { topdir_t t = top[0]; top[0] = top[e]; top[e] = t; top_sift(ls, top, 0, e); }
    }
    for (int i = 0; !rc && i < ntop; i++) {
        const int r = top[i].src;
        const char *dn = ls[r].dirs.blob + top[i].off;
        const size_t l = strlen(dn);
        if (rl[r] + 1 + l >= sizeof s.path - 2) { lib->skipped_long++; continue; }
        memcpy(s.path, src[r], rl[r]);
        s.path[rl[r]] = '/';
        memcpy(s.path + rl[r] + 1, dn, l + 1);
        bool k;
        rc = scan_dir(&s, rl[r] + 1 + l, 1, -1, dn, &k);
        if (k) lib->root_nchild++;
    }
    pc_bigmem_free(top);
    for (int r = 0; r < nsrc; r++) listing_free(&ls[r]);
    if (rc) pc_library_free(lib);
    else if (cb) cb(s.done, u);
    return rc;
}

int pc_library_scan(const char *root, pc_library_t *lib, pc_scan_cb cb, void *u) { return scan_merged(&root, 1, false, lib, cb, u); }

int pc_library_scan_card(const char *card, pc_library_t *lib, pc_scan_cb cb, void *u)
{
    char (*roots)[PC_LIB_ROOT_LEN] = pc_bigmem_realloc(NULL, PC_LIB_ROOTS * PC_LIB_ROOT_LEN);   /* not on the scan task's stack, not in internal RAM */
    if (!roots) { memset(lib, 0, sizeof *lib); return -ENOMEM; }
    const char *src[SRC_MAX] = { card };
    const int n = pc_library_find_roots(card, roots, PC_LIB_ROOTS);
    for (int i = 0; i < n && i < PC_LIB_ROOTS; i++) src[1 + i] = roots[i];
    const int rc = scan_merged(src, 1 + n, true, lib, cb, u);
    pc_bigmem_free(roots);
    return rc;
}

typedef struct { char magic[4]; uint32_t version, n, nfolders, pool_len, newest, root_own, root_nchild; } hdr_t;

int pc_library_save(const pc_library_t *lib, const char *path)
{
    char tmp[300];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return -errno;
    hdr_t h = { .version = VERSION, .n = (uint32_t)lib->n, .nfolders = (uint32_t)lib->nfolders, .pool_len = lib->pool_len, .newest = lib->newest_date,
                .root_own = (uint32_t)lib->root_own, .root_nchild = (uint32_t)lib->root_nchild };
    memcpy(h.magic, MAGIC, 4);
    int ok = fwrite(&h, sizeof h, 1, f) == 1;
    if (lib->n) ok &= fwrite(lib->tracks, sizeof *lib->tracks, (size_t)lib->n, f) == (size_t)lib->n;
    if (lib->nfolders) ok &= fwrite(lib->folders, sizeof *lib->folders, (size_t)lib->nfolders, f) == (size_t)lib->nfolders;
    if (lib->pool_len) ok &= fwrite(lib->pool, 1, lib->pool_len, f) == lib->pool_len;
    ok &= fwrite(TAIL, 1, 4, f) == 4;
    ok &= fclose(f) == 0;
    if (!ok) { remove(tmp); return -EIO; }
    /* FATFS rename does not replace: move the old index aside first so a power cut leaves one of them */
    char bak[310];
    snprintf(bak, sizeof bak, "%s.bak", path);
    remove(bak);
    bool had = rename(path, bak) == 0;
    if (rename(tmp, path)) { int e = errno; if (had) rename(bak, path); return -e; }
    remove(bak);
    return 0;
}

int pc_library_load(pc_library_t *lib, const char *path)
{
    memset(lib, 0, sizeof *lib);
    FILE *f = fopen(path, "rb");
    if (!f) {                                      /* interrupted save: the previous index is still there */
        char bak[310];
        snprintf(bak, sizeof bak, "%s.bak", path);
        if (!(f = fopen(bak, "rb"))) return -ENOENT;
    }
    hdr_t h;
    int rc = -EINVAL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fread(&h, sizeof h, 1, f) != 1 || memcmp(h.magic, MAGIC, 4) || h.version != VERSION || h.n > 1000000 || h.nfolders > 65535 ||
        h.pool_len > 64u << 20)
        goto out;
    long want = (long)(sizeof h + h.n * sizeof(pc_track_t) + h.nfolders * sizeof(pc_folder_t) + h.pool_len + 4);
    if (size != want) goto out;
    lib->tracks = malloc(h.n * sizeof(pc_track_t) + 1);
    lib->folders = malloc(h.nfolders * sizeof(pc_folder_t) + 1);
    lib->pool = malloc(h.pool_len + 1);
    if (!lib->tracks || !lib->folders || !lib->pool) { rc = -ENOMEM; goto out; }
    char tail[4];
    if (fread(lib->tracks, sizeof(pc_track_t), h.n, f) != h.n || fread(lib->folders, sizeof(pc_folder_t), h.nfolders, f) != h.nfolders ||
        fread(lib->pool, 1, h.pool_len, f) != h.pool_len || fread(tail, 1, 4, f) != 4 || memcmp(tail, TAIL, 4))
        goto out;
    lib->pool[h.pool_len] = 0;
    for (uint32_t i = 0; i < h.n; i++) {            /* every offset must land inside the pool */
        const pc_track_t *t = &lib->tracks[i];
        if (t->path >= h.pool_len || t->title >= h.pool_len || t->artist >= h.pool_len || t->album >= h.pool_len || (t->folder >= h.nfolders && t->folder != PC_NO_FOLDER)) goto out;
    }
    for (uint32_t i = 0; i < h.nfolders; i++) {
        const pc_folder_t *d = &lib->folders[i];
        if (d->name >= h.pool_len || d->path >= h.pool_len || d->first < 0 || d->count < 0 || d->sub_count < d->count || (uint64_t)d->first + (uint64_t)d->sub_count > h.n ||
            d->nsub < 1 || (uint32_t)d->nsub > h.nfolders - i || d->nchild < 0 || d->nchild >= d->nsub || d->parent < -1 || d->parent >= (int32_t)i) goto out;
    }
    if (h.root_own > h.n || h.root_nchild > h.nfolders) goto out;
    /* the child counts must be what the depth-first hop finds, each child pointing back at its parent (the tree page walks by nchild) */
    for (int64_t f = -1; f < (int64_t)h.nfolders; f++) {
        const int64_t end = f < 0 ? (int64_t)h.nfolders : f + lib->folders[f].nsub;
        const int64_t want = f < 0 ? (int64_t)h.root_nchild : lib->folders[f].nchild;
        int64_t k = 0, c = f + 1;
        for (; c < end; c += lib->folders[c].nsub, k++) if (lib->folders[c].parent != (int32_t)f) goto out;
        if (c != end || k != want) goto out;
    }
    lib->n = (int)h.n;
    lib->nfolders = (int)h.nfolders;
    lib->pool_len = h.pool_len;
    lib->newest_date = h.newest;
    lib->root_own = (int)h.root_own;
    lib->root_nchild = (int)h.root_nchild;
    rc = 0;
out:
    fclose(f);
    if (rc) pc_library_free(lib);
    return rc;
}

int pc_library_find(const pc_library_t *lib, const char *path)
{
    if (!path || !*path) return -1;
    for (int i = 0; i < lib->n; i++) if (!strcmp(pc_str(lib, lib->tracks[i].path), path)) return i;
    return -1;
}

int pc_library_find_folder(const pc_library_t *lib, const char *path)
{
    if (!path) return -1;
    for (int i = 0; i < lib->nfolders; i++) if (!strcmp(pc_str(lib, lib->folders[i].path), path)) return i;
    return -1;
}

void pc_library_scope(const pc_library_t *lib, int f, int *first, int *count)
{
    if (f < 0 || f >= lib->nfolders) { *first = 0; *count = lib->n; return; }
    *first = lib->folders[f].first;
    *count = lib->folders[f].sub_count;
}

void pc_library_level(const pc_library_t *lib, int f, int *first, int *count, int *nchild)
{
    if (f < 0 || f >= lib->nfolders) { *first = 0; *count = lib->root_own; *nchild = lib->root_nchild; return; }
    *first = lib->folders[f].first;
    *count = lib->folders[f].count;
    *nchild = lib->folders[f].nchild;
}

int pc_library_first_child(const pc_library_t *lib, int f)
{
    if (f < 0 || f >= lib->nfolders) return lib->root_nchild > 0 && lib->nfolders > 0 ? 0 : -1;
    return lib->folders[f].nchild > 0 && f + 1 < lib->nfolders ? f + 1 : -1;
}

int pc_library_next_sibling(const pc_library_t *lib, int c, int parent)
{
    if (c < 0 || c >= lib->nfolders) return -1;
    const int next = c + lib->folders[c].nsub, end = parent < 0 || parent >= lib->nfolders ? lib->nfolders : parent + lib->folders[parent].nsub;
    return next < end ? next : -1;
}

int pc_library_child(const pc_library_t *lib, int f, int k)
{
    int c = pc_library_first_child(lib, f);
    for (; c >= 0 && k > 0; k--) c = pc_library_next_sibling(lib, c, f);
    return k > 0 ? -1 : c;
}

static int path_cmp(const pc_library_t *l, int a, int b) { return strcmp(pc_str(l, l->tracks[a].path), pc_str(l, l->tracks[b].path)); }
static void sift(const pc_library_t *l, int *v, int root, int n)
{
    for (int c; (c = 2 * root + 1) < n; root = c) {
        if (c + 1 < n && path_cmp(l, v[c], v[c + 1]) < 0) c++;
        if (path_cmp(l, v[root], v[c]) >= 0) return;
        int t = v[root]; v[root] = v[c]; v[c] = t;
    }
}
void pc_library_path_order(const pc_library_t *lib, int *idx)
{
    int n = lib->n;
    for (int i = 0; i < n; i++) idx[i] = i;
    for (int i = n / 2 - 1; i >= 0; i--) sift(lib, idx, i, n);
    for (int e = n - 1; e > 0; e--) { int t = idx[0]; idx[0] = idx[e]; idx[e] = t; sift(lib, idx, 0, e); }
}

int pc_library_find_sorted(const pc_library_t *lib, const int *idx, const char *path)
{
    if (!path || !*path) return -1;
    int lo = 0, hi = lib->n - 1;
    while (lo <= hi) {
        int m = lo + (hi - lo) / 2, c = strcmp(pc_str(lib, lib->tracks[idx[m]].path), path);
        if (!c) return idx[m];
        if (c < 0) lo = m + 1; else hi = m - 1;
    }
    return -1;
}
