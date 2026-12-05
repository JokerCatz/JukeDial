// SPDX-License-Identifier: LGPL-2.1-or-later
#include <dirent.h>
#include <fcntl.h>
#include <strings.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include "id3_fixture.h"
#include "pc/pc_chipseq.h"
#include "pc/pc_io.h"
#include "pc/pc_library.h"
#include "pc/pc_paths.h"
#include "pc_test.h"

static char root[64];
static id3b_t T;

static void mk(const char *rel) { char p[256]; snprintf(p, sizeof p, "%s/%s", root, rel); CHECK(mkdir(p, 0777) == 0); }
static void song(const char *rel, const char *title, const char *date4, const char *ddmm)
{
    id3b_begin(&T, 3);
    if (title) id3b_text16(&T, "TIT2", title);
    if (date4) id3b_text0(&T, "TYER", date4);
    if (ddmm) id3b_text0(&T, "TDAT", ddmm);
    if (title && !strcmp(title, "one")) {               /* one tagged file: ReplayGain reaches the index */
        id3b_txxx(&T, "REPLAYGAIN_TRACK_GAIN", "-6.53 dB");
        id3b_txxx(&T, "REPLAYGAIN_TRACK_PEAK", "0.95");
        id3b_txxx(&T, "REPLAYGAIN_ALBUM_GAIN", "-7.00 dB");
    }
    id3b_end(&T, 0, 64);
    char p[256];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    CHECK(id3b_write(&T, p) == 0);
}
static void notag(const char *rel)
{
    char p[256];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    FILE *f = fopen(p, "wb");
    fputs("not an mp3 tag", f);
    fclose(f);
}

static int cb_calls;
static void cb(int done, void *u) { (void)done; (void)u; cb_calls++; }

static void setup(void)
{
    strcpy(root, "/tmp/pc_lib_XXXXXX");
    CHECK(mkdtemp(root) != NULL);
    mk("B");
    mk("A");
    mk("早稻叽");
    song("A/2.mp3", "two", "2024", "0103");
    song("A/1.mp3", "one", "2023", "0501");
    song("B/x.MP3", "ex", "2024", "2010");
    notag("B/readme.txt");
    notag("B/notag.mp3");
    song("早稻叽/歌.mp3", "粤语", "2022", NULL);
}

static void test_scan_two_folders(void)
{
    pc_library_t lib;
    cb_calls = 0;
    CHECK_EQ_INT(pc_library_scan(root, &lib, cb, NULL), 0);
    CHECK_EQ_INT(lib.n, 5);
    CHECK_EQ_INT(lib.nfolders, 3);
    CHECK_STR(pc_str(&lib, lib.folders[0].name), "A");
    CHECK_EQ_INT(lib.folders[0].count, 2);
    CHECK_EQ_INT(lib.folders[1].count, 2);
    CHECK_STR(pc_str(&lib, lib.tracks[0].title), "one");      /* sorted by file name within the folder */
    CHECK_STR(pc_str(&lib, lib.tracks[1].title), "two");
    CHECK_EQ_INT(lib.tracks[0].folder, 0);
    char want[128];
    snprintf(want, sizeof want, "%s/A/1.mp3", root);
    CHECK_STR(pc_str(&lib, lib.tracks[0].path), want);
    pc_library_free(&lib);
}

static void test_scan_fallback_names(void)
{
    pc_library_t lib;
    CHECK_EQ_INT(pc_library_scan(root, &lib, NULL, NULL), 0);
    const pc_track_t *t = &lib.tracks[lib.folders[1].first];   /* B/notag.mp3 sorts before B/x.MP3 */
    CHECK_STR(pc_str(&lib, t->title), "notag");
    CHECK_STR(pc_str(&lib, t->artist), "B");
    CHECK_EQ_INT(t->date, 0);
    pc_library_free(&lib);
}

static void test_scan_flac(void)
{
    char r2[64], p[256], src[256];
    strcpy(r2, "/tmp/pc_libf_XXXXXX");
    CHECK(mkdtemp(r2) != NULL);
    snprintf(p, sizeof p, "%s/F", r2);
    CHECK(mkdir(p, 0755) == 0);
    snprintf(src, sizeof src, "%s/tone44.flac", FIXTURES);
    snprintf(p, sizeof p, "%s/F/a.FLAC", r2);
    FILE *in = fopen(src, "rb"), *o = fopen(p, "wb");
    CHECK(in && o);
    char b[4096];
    size_t n;
    while ((n = fread(b, 1, sizeof b, in)) > 0) fwrite(b, 1, n, o);
    fclose(in);
    fclose(o);
    pc_library_t lib;
    CHECK_EQ_INT(pc_library_scan(r2, &lib, NULL, NULL), 0);
    CHECK_EQ_INT(lib.n, 1);
    CHECK_STR(pc_str(&lib, lib.tracks[0].title), "測試曲 Title");      /* from the FLAC Vorbis comment */
    CHECK_EQ_INT(lib.tracks[0].date, 20240517);
    CHECK(lib.tracks[0].apic_len > 0);
    pc_library_free(&lib);
    unlink(p);
    snprintf(p, sizeof p, "%s/F", r2);
    rmdir(p);
    rmdir(r2);
}

static void test_audio_extensions(void)
{
    CHECK(pc_library_is_audio("a.mp3") && pc_library_is_audio("B.MP3") && pc_library_is_audio("x.flac"));
    CHECK(pc_library_is_audio("x.ogg") && pc_library_is_audio("x.OPUS") && pc_library_is_audio("x.oga"));
    CHECK(pc_library_is_audio("x.m4a") && pc_library_is_audio("x.WAV"));
    CHECK(pc_library_is_audio("a.mod") && pc_library_is_audio("B.XM") && pc_library_is_audio("c.S3m") && pc_library_is_audio("d.it"));
    CHECK(pc_library_is_audio("a.aif") && pc_library_is_audio("b.AIFF") && pc_library_is_audio("c.aifc") && pc_library_is_audio("d.mpc") && pc_library_is_audio("e.TTA"));
    CHECK(!pc_library_is_audio("x.mid") && !pc_library_is_audio("x.mod.bak") && !pc_library_is_audio(".it"));
    CHECK(!pc_library_is_audio("readme.txt") && !pc_library_is_audio(".mp3") && !pc_library_is_audio("cover.jpg"));
    CHECK(!pc_library_is_audio("mp3") && !pc_library_is_audio("song.mp3.part"));
}

static void test_newest_date(void)
{
    pc_library_t lib;
    CHECK_EQ_INT(pc_library_scan(root, &lib, NULL, NULL), 0);
    CHECK_EQ_INT(lib.newest_date, 20241020);
    pc_library_free(&lib);
}

static void test_scan_utf8_names(void)
{
    pc_library_t lib;
    CHECK_EQ_INT(pc_library_scan(root, &lib, NULL, NULL), 0);
    CHECK_STR(pc_str(&lib, lib.folders[2].name), "早稻叽");
    CHECK_STR(pc_str(&lib, lib.tracks[lib.folders[2].first].title), "粤语");
    CHECK_EQ_INT(lib.tracks[lib.folders[2].first].date, 20220101);
    pc_library_free(&lib);
}

static void save_tmp(char *path, pc_library_t *lib)
{
    CHECK_EQ_INT(pc_library_scan(root, lib, NULL, NULL), 0);
    snprintf(path, 128, "%s/library.bin", root);
    CHECK_EQ_INT(pc_library_save(lib, path), 0);
}

static void test_index_roundtrip(void)
{
    pc_library_t a, b;
    char path[128];
    save_tmp(path, &a);
    CHECK_EQ_INT(pc_library_load(&b, path), 0);
    CHECK_EQ_INT(b.n, a.n);
    CHECK_EQ_INT(b.nfolders, a.nfolders);
    CHECK_EQ_INT(b.newest_date, a.newest_date);
    for (int i = 0; i < a.n; i++) {
        CHECK_STR(pc_str(&b, b.tracks[i].path), pc_str(&a, a.tracks[i].path));
        CHECK_STR(pc_str(&b, b.tracks[i].title), pc_str(&a, a.tracks[i].title));
        CHECK_EQ_INT(b.tracks[i].date, a.tracks[i].date);
        CHECK_EQ_INT(b.tracks[i].apic_off, a.tracks[i].apic_off);
        CHECK_EQ_INT(b.tracks[i].rg.track_cdb, a.tracks[i].rg.track_cdb);
        CHECK_EQ_INT(b.tracks[i].rg.track_peak, a.tracks[i].rg.track_peak);
        CHECK_EQ_INT(b.tracks[i].rg.album_cdb, a.tracks[i].rg.album_cdb);
    }
    pc_library_free(&a);
    pc_library_free(&b);
}

static void test_index_bad_magic(void)
{
    pc_library_t a, b;
    char path[128];
    save_tmp(path, &a);
    FILE *f = fopen(path, "r+b");
    fputc('X', f);
    fclose(f);
    CHECK_EQ_INT(pc_library_load(&b, path), -EINVAL);
    pc_library_free(&a);
}

static void test_scan_replaygain(void)
{
    pc_library_t lib;
    CHECK_EQ_INT(pc_library_scan(root, &lib, NULL, NULL), 0);
    CHECK_STR(pc_str(&lib, lib.tracks[0].title), "one");
    CHECK_EQ_INT(lib.tracks[0].rg.track_cdb, -653);
    CHECK_EQ_INT(lib.tracks[0].rg.track_peak, 9500);
    CHECK_EQ_INT(lib.tracks[0].rg.album_cdb, -700);
    CHECK_EQ_INT(lib.tracks[0].rg.album_peak, 0);
    CHECK_EQ_INT(lib.tracks[1].rg.track_cdb, PC_RG_NONE);   /* "two" has no ReplayGain */
    CHECK_EQ_INT(lib.tracks[1].rg.track_peak, 0);
    pc_library_free(&lib);
}

/* an index of an older layout (version 7: export only, 6: flat folders) is not loaded: the library rescans */
static void test_index_old_version(void)
{
    pc_library_t a, b;
    char path[128];
    save_tmp(path, &a);
    FILE *f = fopen(path, "r+b");
    fseek(f, 4, SEEK_SET);
    uint32_t v;
    CHECK(fread(&v, 4, 1, f) == 1);
    CHECK_EQ_INT(v, 8);
    v = 7;
    fseek(f, 4, SEEK_SET);
    fwrite(&v, 4, 1, f);
    fclose(f);
    CHECK_EQ_INT(pc_library_load(&b, path), -EINVAL);
    pc_library_free(&a);
}

static void test_index_truncated(void)
{
    pc_library_t a, b;
    char path[128];
    save_tmp(path, &a);
    struct stat st;
    stat(path, &st);
    CHECK(truncate(path, st.st_size / 2) == 0);
    CHECK_EQ_INT(pc_library_load(&b, path), -EINVAL);
    CHECK_EQ_INT(pc_library_load(&b, "/nonexistent/library.bin"), -ENOENT);
    pc_library_free(&a);
}

static void test_index_save_over_existing(void)
{
    pc_library_t a, b;
    char path[128], bak[140];
    save_tmp(path, &a);
    CHECK_EQ_INT(pc_library_save(&a, path), 0);         /* replaces the file in place */
    snprintf(bak, sizeof bak, "%s.bak", path);
    CHECK(access(bak, F_OK) != 0);                      /* the backup is gone once the new file is in */
    CHECK_EQ_INT(pc_library_load(&b, path), 0);
    CHECK_EQ_INT(b.n, a.n);
    pc_library_free(&a);
    pc_library_free(&b);
}

static void test_scan_missing_root(void)
{
    pc_library_t lib;
    CHECK(pc_library_scan("/nonexistent/export", &lib, NULL, NULL) < 0);
    CHECK_EQ_INT(lib.n, 0);
    pc_library_free(&lib);
}

/* a card with no folders, and a folder with nothing playable: the name lists stay empty (v == NULL), which qsort must not be given */
static void test_scan_empty_dirs(void)
{
    char r2[64], p[256];
    strcpy(r2, "/tmp/pc_libe_XXXXXX");
    CHECK(mkdtemp(r2) != NULL);
    pc_library_t lib;
    CHECK_EQ_INT(pc_library_scan(r2, &lib, NULL, NULL), 0);
    CHECK_EQ_INT(lib.n, 0);
    CHECK_EQ_INT(lib.nfolders, 0);
    pc_library_free(&lib);
    snprintf(p, sizeof p, "%s/Docs", r2);
    CHECK(mkdir(p, 0755) == 0);
    CHECK_EQ_INT(pc_library_scan(r2, &lib, NULL, NULL), 0);
    CHECK_EQ_INT(lib.n, 0);
    pc_library_free(&lib);
    rmdir(p);
    rmdir(r2);
}

/* Files of 2 GiB or more are hidden: sparse files, skipped where the file system refuses them. */
static int sparse(const char *rel, off_t size)
{
    char p[256];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    int fd = open(p, O_CREAT | O_WRONLY | O_TRUNC, 0600);
    int bad = fd < 0 || ftruncate(fd, size) != 0;
    if (fd >= 0) close(fd);
    return bad;
}
static void test_lib_big_skipped(void)
{
    if (sizeof(off_t) < 8) { printf("skip test_lib_big_skipped (32-bit off_t)\n"); return; }
    mk("Big");
    song("Big/ok.mp3", "ok", "2024", NULL);
    if (sparse("Big/big.wav", (off_t)PC_FILE_MAX + 1)) { printf("skip test_lib_big_skipped (cannot make a sparse 2 GiB file here)\n"); return; }
    pc_library_t lib;
    CHECK_EQ_INT(pc_library_scan(root, &lib, NULL, NULL), 0);
    int in_big = 0;
    for (int i = 0; i < lib.n; i++) {
        const char *path = pc_str(&lib, lib.tracks[i].path);
        CHECK(!strstr(path, "big.wav"));
        if (strstr(path, "/Big/ok.mp3")) in_big++;
    }
    CHECK_EQ_INT(in_big, 1);
    CHECK_EQ_INT(lib.n, 6);                      /* the five of setup() plus Big/ok.mp3 */
    CHECK_EQ_INT(lib.skipped_big, 1);
    pc_library_free(&lib);
}
static void test_lib_big_edge(void)
{
    if (sizeof(off_t) < 8) { printf("skip test_lib_big_edge (32-bit off_t)\n"); return; }
    if (sparse("Big/edge.wav", (off_t)PC_FILE_MAX)) { printf("skip test_lib_big_edge (cannot make a sparse 2 GiB file here)\n"); return; }
    pc_library_t lib;
    CHECK_EQ_INT(pc_library_scan(root, &lib, NULL, NULL), 0);
    int edge = 0;
    for (int i = 0; i < lib.n; i++) if (strstr(pc_str(&lib, lib.tracks[i].path), "edge.wav")) edge++;
    CHECK_EQ_INT(edge, 1);                       /* exactly PC_FILE_MAX is listed */
    CHECK_EQ_INT(lib.skipped_big, 1);            /* big.wav still counted, edge.wav not */
    pc_library_free(&lib);
}

/* hires T8e: after a rescan the playing track, the queued one, the history and the folder are found again by path / name in the new library */
static void test_find_path(void)
{
    static char pool[] = "\0/e/a/1.mp3\0/e/a/2.mp3\0/e/b/1.mp3\0a\0b\0/e/a\0/e/b\0";
    pc_track_t t[3] = { { .path = 1 }, { .path = 12 }, { .path = 23 } };
    pc_folder_t f[2] = { { .name = 34, .path = 38, .first = 0, .count = 2 }, { .name = 36, .path = 43, .first = 2, .count = 1 } };
    pc_library_t lib = { .tracks = t, .n = 3, .folders = f, .nfolders = 2, .pool = pool, .pool_len = sizeof pool };
    CHECK_EQ_INT(pc_library_find(&lib, "/e/a/1.mp3"), 0);
    CHECK_EQ_INT(pc_library_find(&lib, "/e/b/1.mp3"), 2);
    CHECK_EQ_INT(pc_library_find(&lib, "/e/a/3.mp3"), -1);
    CHECK_EQ_INT(pc_library_find(&lib, "/E/A/1.MP3"), -1);    /* exact bytes (the card's own spelling) */
    CHECK_EQ_INT(pc_library_find(&lib, ""), -1);
    CHECK_EQ_INT(pc_library_find(&lib, NULL), -1);
    CHECK_EQ_INT(pc_library_find_folder(&lib, "/e/b"), 1);   /* by path: two folders may share a name at different levels */
    CHECK_EQ_INT(pc_library_find_folder(&lib, "b"), -1);
    CHECK_EQ_INT(pc_library_find_folder(&lib, "/e/c"), -1);
    int ix[3];                                               /* fix 1 (review M2): the indexed lookup agrees */
    pc_library_path_order(&lib, ix);
    for (int i = 0; i < 3; i++) CHECK_EQ_INT(pc_library_find_sorted(&lib, ix, pc_str(&lib, t[i].path)), i);
    CHECK_EQ_INT(pc_library_find_sorted(&lib, ix, "/e/a/3.mp3"), -1);
    CHECK_EQ_INT(pc_library_find_sorted(&lib, ix, ""), -1);
    /* a bigger one, out of order: every path found, every miss missed */
    enum { N = 500 };
    static char big[N * 16 + 1];
    static pc_track_t bt[N];
    static int bx[N];
    for (int i = 0; i < N; i++) { bt[i].path = (uint32_t)(i * 16); snprintf(big + i * 16, 16, "/x/%05d.mp3", (i * 7919) % N); }
    pc_library_t bl = { .tracks = bt, .n = N, .pool = big, .pool_len = sizeof big };
    pc_library_path_order(&bl, bx);
    for (int i = 1; i < N; i++) CHECK(strcmp(pc_str(&bl, bt[bx[i - 1]].path), pc_str(&bl, bt[bx[i]].path)) < 0);
    for (int i = 0; i < N; i++) CHECK_EQ_INT(pc_library_find_sorted(&bl, bx, pc_str(&bl, bt[i].path)), i);
    CHECK_EQ_INT(pc_library_find_sorted(&bl, bx, "/x/99999.mp3"), -1);
    pc_library_t none = {0};
    CHECK_EQ_INT(pc_library_find(&none, "/e/a/1.mp3"), -1);
    pc_library_path_order(&none, bx);
    CHECK_EQ_INT(pc_library_find_sorted(&none, bx, "/e/a/1.mp3"), -1);
    CHECK_EQ_INT(pc_library_find_folder(&none, "/e/a"), -1);
}

/* the device's own folder is never music: PC_INT_NAME at the top of the scanned root is skipped (an mp3 inside is not indexed) */
static void test_scan_skips_player_dir(void)
{
    char r2[64], p[256];
    strcpy(r2, "/tmp/pc_libp_XXXXXX");
    CHECK(mkdtemp(r2) != NULL);
    snprintf(p, sizeof p, "%s/%s", r2, PC_INT_NAME); CHECK(mkdir(p, 0777) == 0);
    snprintf(p, sizeof p, "%s/%s/x.mp3", r2, PC_INT_NAME); { FILE *f = fopen(p, "wb"); CHECK(f != NULL); fputs("x", f); fclose(f); }
    snprintf(p, sizeof p, "%s/A", r2); CHECK(mkdir(p, 0777) == 0);
    snprintf(p, sizeof p, "%s/A/1.mp3", r2); { FILE *f = fopen(p, "wb"); CHECK(f != NULL); fputs("x", f); fclose(f); }
    pc_library_t lib;
    CHECK_EQ_INT(pc_library_scan(r2, &lib, NULL, NULL), 0);
    CHECK_EQ_INT(lib.n, 1);
    CHECK_EQ_INT(lib.nfolders, 1);
    pc_library_free(&lib);
    snprintf(p, sizeof p, "rm -rf %s", r2); CHECK(system(p) == 0);
}


/* the folder tree: songs at every level, depth first order, one contiguous range per sub-tree, empty branches left out, the depth limit, save / load */
static void put(const char *r, const char *rel)
{
    char p[256];
    snprintf(p, sizeof p, "%s/%s", r, rel);
    FILE *f = fopen(p, "wb");
    CHECK(f != NULL);
    fputs("x", f);
    fclose(f);
}
static void dir(const char *r, const char *rel) { char p[256]; snprintf(p, sizeof p, "%s/%s", r, rel); CHECK(mkdir(p, 0777) == 0); }
static void test_scan_tree(void)
{
    char r[64], cmd[96];
    strcpy(r, "/tmp/pc_libt_XXXXXX");
    CHECK(mkdtemp(r) != NULL);
    put(r, "r2.mp3"); put(r, "r1.mp3");                       /* songs directly in the music root */
    dir(r, "Rock"); dir(r, "Rock/Live"); dir(r, "Rock/Live/Paris"); dir(r, "Rock/Empty"); dir(r, "Rock/Empty/Deeper");
    put(r, "Rock/a.mp3"); put(r, "Rock/Live/b.mp3"); put(r, "Rock/Live/Paris/c.mp3"); put(r, "Rock/Live/Paris/d.mp3");
    dir(r, "Jazz"); dir(r, "Jazz/Cool"); put(r, "Jazz/Cool/e.mp3");   /* a folder with nothing of its own but one sub-folder */
    dir(r, ".hidden"); put(r, ".hidden/x.mp3");
    pc_library_t lib;
    CHECK_EQ_INT(pc_library_scan(r, &lib, NULL, NULL), 0);
    CHECK_EQ_INT(lib.n, 7);
    CHECK_EQ_INT(lib.root_own, 2);
    CHECK_EQ_INT(lib.root_nchild, 2);
    CHECK_EQ_INT(lib.nfolders, 5);                            /* Jazz, Jazz/Cool, Rock, Rock/Live, Rock/Live/Paris (Rock/Empty is not a folder) */
    CHECK_STR(pc_str(&lib, lib.folders[0].name), "Jazz");     /* pre-order, names sorted */
    CHECK_STR(pc_str(&lib, lib.folders[1].name), "Cool");
    CHECK_STR(pc_str(&lib, lib.folders[2].name), "Rock");
    CHECK_STR(pc_str(&lib, lib.tracks[0].title), "r1");        /* the root's own songs first */
    CHECK_EQ_INT(lib.tracks[0].folder, PC_NO_FOLDER);
    CHECK_EQ_INT(lib.tracks[2].folder, 1);                     /* Jazz/Cool/e comes before Rock's songs; Jazz itself has none */
    CHECK_EQ_INT(lib.folders[0].count, 0);
    CHECK_EQ_INT(lib.folders[0].sub_count, 1);
    CHECK_EQ_INT(lib.folders[0].nsub, 2);
    CHECK_EQ_INT(lib.folders[0].nchild, 1);
    CHECK_EQ_INT(lib.folders[0].parent, -1);
    CHECK_EQ_INT(lib.folders[1].parent, 0);
    CHECK_EQ_INT(lib.folders[2].count, 1);                     /* Rock: a */
    CHECK_EQ_INT(lib.folders[2].sub_count, 4);                 /* + Live/b + Paris/c, d */
    CHECK_EQ_INT(lib.folders[2].nsub, 3);
    CHECK_EQ_INT(lib.folders[2].nchild, 1);
    CHECK_EQ_INT(lib.folders[4].parent, 3);
    CHECK_EQ_INT(lib.folders[2].first, 3);
    for (int f = 0; f < lib.nfolders; f++) {                   /* every song of a sub-tree is in its range, and only those */
        int in = 0;
        for (int t = 0; t < lib.n; t++) {
            const int g = lib.tracks[t].folder == PC_NO_FOLDER ? -1 : lib.tracks[t].folder;
            const bool inside = g >= 0 && pc_library_folder_in(&lib, f, g);
            in += inside;
            CHECK(inside == (t >= lib.folders[f].first && t < lib.folders[f].first + lib.folders[f].sub_count));
        }
        CHECK_EQ_INT(in, lib.folders[f].sub_count);
    }
    int first, count, nchild;
    pc_library_level(&lib, -1, &first, &count, &nchild);
    CHECK_EQ_INT(first, 0); CHECK_EQ_INT(count, 2); CHECK_EQ_INT(nchild, 2);
    CHECK_EQ_INT(pc_library_child(&lib, -1, 0), 0);            /* Jazz */
    CHECK_EQ_INT(pc_library_child(&lib, -1, 1), 2);            /* Rock: Jazz's sub-tree is skipped */
    CHECK_EQ_INT(pc_library_child(&lib, -1, 2), -1);
    CHECK_EQ_INT(pc_library_child(&lib, 2, 0), 3);
    CHECK_EQ_INT(pc_library_child(&lib, 2, 1), -1);
    CHECK_EQ_INT(pc_library_next_sibling(&lib, 0, -1), 2);
    CHECK_EQ_INT(pc_library_next_sibling(&lib, 2, -1), -1);
    pc_library_scope(&lib, 2, &first, &count);
    CHECK_EQ_INT(first, 3); CHECK_EQ_INT(count, 4);
    pc_library_scope(&lib, -1, &first, &count);
    CHECK_EQ_INT(first, 0); CHECK_EQ_INT(count, 7);
    char p[128], want[128];
    snprintf(want, sizeof want, "%s/Rock/Live", r);
    CHECK_EQ_INT(pc_library_find_folder(&lib, want), 3);
    snprintf(p, sizeof p, "%s/lib.bin", r);
    CHECK_EQ_INT(pc_library_save(&lib, p), 0);
    pc_library_t b;
    CHECK_EQ_INT(pc_library_load(&b, p), 0);
    CHECK_EQ_INT(b.n, 7); CHECK_EQ_INT(b.nfolders, 5); CHECK_EQ_INT(b.root_own, 2); CHECK_EQ_INT(b.root_nchild, 2);
    CHECK(!memcmp(b.folders, lib.folders, 5 * sizeof *b.folders));
    pc_library_free(&b);
    pc_library_free(&lib);
    snprintf(cmd, sizeof cmd, "rm -rf %s", r);
    CHECK(system(cmd) == 0);
}

/* the depth limit: PC_LIB_DEPTH sub-folder levels below the root are read, a deeper one is not */
static void test_scan_depth_limit(void)
{
    char r[64], rel[256], cmd[96];
    strcpy(r, "/tmp/pc_libd_XXXXXX");
    CHECK(mkdtemp(r) != NULL);
    rel[0] = 0;
    for (int d = 1; d <= PC_LIB_DEPTH + 2; d++) {
        strcat(rel, d > 1 ? "/d" : "d");
        char n[8]; snprintf(n, sizeof n, "%d", d);
        strcat(rel, n);
        dir(r, rel);
        char f[300]; snprintf(f, sizeof f, "%s/s.mp3", rel);
        put(r, f);
    }
    pc_library_t lib;
    CHECK_EQ_INT(pc_library_scan(r, &lib, NULL, NULL), 0);
    CHECK_EQ_INT(lib.nfolders, PC_LIB_DEPTH);
    CHECK_EQ_INT(lib.n, PC_LIB_DEPTH);
    CHECK_EQ_INT(lib.folders[0].nsub, PC_LIB_DEPTH);
    CHECK_EQ_INT(lib.folders[0].sub_count, PC_LIB_DEPTH);
    pc_library_free(&lib);
    snprintf(cmd, sizeof cmd, "rm -rf %s", r);
    CHECK(system(cmd) == 0);
}

/* a damaged tree index is refused, not followed */
static void test_index_bad_tree(void)
{
    pc_library_t a, b;
    char path[128];
    save_tmp(path, &a);
    FILE *f = fopen(path, "r+b");
    pc_folder_t d;
    const long at = (long)(4 + 7 * 4 + (size_t)a.n * sizeof(pc_track_t));   /* the first folder entry */
    fseek(f, at, SEEK_SET);
    CHECK(fread(&d, sizeof d, 1, f) == 1);
    d.nsub = 99;                                              /* a sub-tree bigger than the folder list */
    fseek(f, at, SEEK_SET);
    fwrite(&d, sizeof d, 1, f);
    fclose(f);
    CHECK_EQ_INT(pc_library_load(&b, path), -EINVAL);
    pc_library_free(&a);
}

/* D1 (wave 5): an index whose folder child counts disagree with the depth-first hop (or whose child does not point back at its parent) is refused -> rescan */
static void test_index_bad_child_counts(void)
{
    char r[64], cmd[96], p[128];
    strcpy(r, "/tmp/pc_libc_XXXXXX");
    CHECK(mkdtemp(r) != NULL);
    dir(r, "Jazz"); dir(r, "Jazz/Cool"); put(r, "Jazz/Cool/e.mp3"); dir(r, "Jazz/Warm"); put(r, "Jazz/Warm/f.mp3");
    dir(r, "Rock"); dir(r, "Rock/Live"); put(r, "Rock/Live/b.mp3"); put(r, "Rock/a.mp3"); put(r, "r1.mp3");
    pc_library_t lib, b;
    CHECK_EQ_INT(pc_library_scan(r, &lib, NULL, NULL), 0);
    CHECK_EQ_INT(lib.nfolders, 5);                            /* Jazz, Cool, Warm, Rock, Live */
    snprintf(p, sizeof p, "%s/lib.bin", r);
    CHECK_EQ_INT(pc_library_save(&lib, p), 0);
    CHECK_EQ_INT(pc_library_load(&b, p), 0);                  /* the untouched index loads */
    pc_library_free(&b);
    enum { NCASE = 7 };
    for (int k = 0; k < NCASE; k++) {
        pc_folder_t *d = lib.folders;
        const int32_t o0 = d[0].nsub, o1 = d[0].nchild, o2 = d[1].parent, o3 = d[3].nsub, o4 = d[3].nchild;
        const int rn = lib.root_nchild;
        switch (k) {
        case 0: d[0].nsub = 2; break;                         /* the reviewer's case: still < nfolders, but the hop finds 1 child, not 2 */
        case 1: d[0].nchild = 1; break;                       /* Jazz has 2 children, says 1 */
        case 2: d[0].nchild = 0; break;                       /* a sub-tree with children that says it has none */
        case 3: lib.root_nchild = 3; break;                   /* the root has 2 */
        case 4: lib.root_nchild = 1; break;
        case 5: d[1].parent = -1; break;                      /* a child that does not point back at its parent */
        case 6: d[3].nchild = 0; break;                       /* Rock has Live */
        }
        CHECK_EQ_INT(pc_library_save(&lib, p), 0);
        CHECK_EQ_INT(pc_library_load(&b, p), -EINVAL);
        d[0].nsub = o0; d[0].nchild = o1; d[1].parent = o2; d[3].nsub = o3; d[3].nchild = o4; lib.root_nchild = rn;
    }
    CHECK_EQ_INT(pc_library_save(&lib, p), 0);
    CHECK_EQ_INT(pc_library_load(&b, p), 0);
    pc_library_free(&b);
    pc_library_free(&lib);
    snprintf(cmd, sizeof cmd, "rm -rf %s", r);
    CHECK(system(cmd) == 0);
}


/* format tiers (2026-11-18): an experimental format with the setting off is listed by its file name only, the scan never opens it; with the setting on it is read like any file */
static bool s_exp;
static bool exp_src(void) { return s_exp; }
static void tagged(const char *dirp, const char *name, const char *title)
{
    id3b_t t;
    id3b_begin(&t, 3);
    id3b_text16(&t, "TIT2", title);
    id3b_end(&t, 0, 64);
    char p[256];
    snprintf(p, sizeof p, "%s/%s", dirp, name);
    CHECK(id3b_write(&t, p) == 0);
}
static const char *title_of(const pc_library_t *lib, const char *base)
{
    for (int i = 0; i < lib->n; i++) {
        const char *path = pc_str(lib, lib->tracks[i].path);
        if (strstr(path, base)) return pc_str(lib, lib->tracks[i].title);
    }
    return "?";
}
static void test_scan_experimental_blind(void)
{
    char r2[64], cmd[96];
    strcpy(r2, "/tmp/pc_libx_XXXXXX");
    CHECK(mkdtemp(r2) != NULL);
    tagged(r2, "slow.a2m", "TaggedA2M");        /* AdPlug, experimental */
    tagged(r2, "calm.rad", "TaggedRAD");        /* AdPlug, stable */
    tagged(r2, "both.dtm", "TaggedDTM");        /* AdPlug experimental, libxmp stable: one reader is gated, so the scan stays blind */
    tagged(r2, "both.imf", "TaggedIMF");        /* both readers stable */
    pc_tier_set_source(exp_src);
    for (int on = 0; on < 2; on++) {
        s_exp = on;
        pc_library_t lib;
        CHECK_EQ_INT(pc_library_scan(r2, &lib, NULL, NULL), 0);
        CHECK_EQ_INT(lib.n, 4);                                    /* every one stays listed */
        CHECK_STR(title_of(&lib, "calm.rad"), "TaggedRAD");        /* a stable format is read either way */
        CHECK_STR(title_of(&lib, "both.imf"), "TaggedIMF");
        CHECK_STR(title_of(&lib, "slow.a2m"), on ? "TaggedA2M" : "slow");   /* off: the file name without its suffix, no tag read */
        CHECK_STR(title_of(&lib, "both.dtm"), on ? "TaggedDTM" : "both");
        pc_library_free(&lib);
    }
    pc_tier_set_source(NULL);
    snprintf(cmd, sizeof cmd, "rm -rf %s", r2);
    CHECK(system(cmd) == 0);
}
/* ---- music roots (2026-12-05): export, music in any ASCII case, 音乐, 音樂 at the top of the card, merged into one library ---- */
static void test_root_names(void)
{
    CHECK(pc_library_is_root_name("export"));
    CHECK(pc_library_is_root_name("Export") && pc_library_is_root_name("EXPORT"));     /* FAT names ignore case: Export is export (as v7 found it on the card) */
    CHECK(pc_library_is_root_name("music") && pc_library_is_root_name("Music") && pc_library_is_root_name("MUSIC") && pc_library_is_root_name("mUsIc"));
    CHECK(pc_library_is_root_name("音乐") && pc_library_is_root_name("音樂"));
    CHECK(!pc_library_is_root_name("musics") && !pc_library_is_root_name("my music") && !pc_library_is_root_name("musi") && !pc_library_is_root_name("music "));
    CHECK(!pc_library_is_root_name("音乐2") && !pc_library_is_root_name("音") && !pc_library_is_root_name(""));
    CHECK(!pc_library_is_root_name("_player") && !pc_library_is_root_name("photos") && !pc_library_is_root_name("Songs") && !pc_library_is_root_name("chiptune"));
}

static void card_new(char *r) { strcpy(r, "/tmp/pc_libc_XXXXXX"); CHECK(mkdtemp(r) != NULL); }
static void card_rm(const char *r) { char cmd[96]; snprintf(cmd, sizeof cmd, "rm -rf %s", r); CHECK(system(cmd) == 0); }
static void check_ranges(const pc_library_t *lib)        /* every sub-tree's songs are exactly its contiguous range; root songs [0, root_own) */
{
    for (int t = 0; t < lib->n; t++) CHECK((lib->tracks[t].folder == PC_NO_FOLDER) == (t < lib->root_own));
    for (int f = 0; f < lib->nfolders; f++) {
        int in = 0;
        for (int t = 0; t < lib->n; t++) {
            const int g = lib->tracks[t].folder == PC_NO_FOLDER ? -1 : lib->tracks[t].folder;
            const bool inside = g >= 0 && pc_library_folder_in(lib, f, g);
            in += inside;
            CHECK(inside == (t >= lib->folders[f].first && t < lib->folders[f].first + lib->folders[f].sub_count));
        }
        CHECK_EQ_INT(in, lib->folders[f].sub_count);
    }
    int k = 0;
    for (int c = pc_library_first_child(lib, -1); c >= 0; c = pc_library_next_sibling(lib, c, -1), k++) CHECK_EQ_INT(lib->folders[c].parent, -1);
    CHECK_EQ_INT(k, lib->root_nchild);
}
static void path_is(const pc_library_t *lib, uint32_t off, const char *r, const char *rel)
{
    char want[256];
    snprintf(want, sizeof want, "%s/%s", r, rel);
    CHECK_STR(pc_str(lib, off), want);
}

static void test_find_roots(void)
{
    char r[64];
    card_new(r);
    dir(r, "music"); dir(r, "音樂"); dir(r, "export"); dir(r, "photos"); dir(r, "Songs"); dir(r, "音乐"); dir(r, "_player"); dir(r, "musics");
    put(r, "Music.mp3");                                      /* a file with a root's name is not a root */
    char roots[PC_LIB_ROOTS][PC_LIB_ROOT_LEN];
    const int n = pc_library_find_roots(r, roots, PC_LIB_ROOTS);
    CHECK_EQ_INT(n, 4);
    char want[256];
    snprintf(want, sizeof want, "%s/export", r); CHECK_STR(roots[0], want);   /* export first, then by strcmp */
    snprintf(want, sizeof want, "%s/music", r);  CHECK_STR(roots[1], want);
    snprintf(want, sizeof want, "%s/音乐", r);   CHECK_STR(roots[2], want);
    snprintf(want, sizeof want, "%s/音樂", r);   CHECK_STR(roots[3], want);
    CHECK_EQ_INT(pc_library_find_roots(r, roots, 2), 2);      /* max respected, still export first */
    snprintf(want, sizeof want, "%s/export", r); CHECK_STR(roots[0], want);
    CHECK_EQ_INT(pc_library_find_roots("/nonexistent/card", roots, PC_LIB_ROOTS), 0);
    card_rm(r);
}

/* one flattened folder of each name alone: its songs and folders are at the top, beside a song directly on the card */
static void test_scan_card_single_root(void)
{
    static const char *const names[] = { "export", "Music", "音乐", "音樂" };
    for (unsigned i = 0; i < sizeof names / sizeof *names; i++) {
        char r[64], rel[128];
        card_new(r);
        dir(r, names[i]);
        snprintf(rel, sizeof rel, "%s/own.mp3", names[i]); put(r, rel);
        snprintf(rel, sizeof rel, "%s/Album", names[i]); dir(r, rel);
        snprintf(rel, sizeof rel, "%s/Album/a.mp3", names[i]); put(r, rel);
        dir(r, "photos"); put(r, "photos/stray.mp3");          /* a content folder: not scanned */
        put(r, "top.mp3");                                     /* a song directly on the card: a root song, the card's come first */
        pc_library_t lib;
        CHECK_EQ_INT(pc_library_scan_card(r, &lib, NULL, NULL), 0);
        CHECK_EQ_INT(lib.n, 3);
        CHECK_EQ_INT(lib.root_own, 2);
        CHECK_EQ_INT(lib.root_nchild, 1);
        CHECK_EQ_INT(lib.nfolders, 1);
        path_is(&lib, lib.tracks[0].path, r, "top.mp3");
        snprintf(rel, sizeof rel, "%s/own.mp3", names[i]); path_is(&lib, lib.tracks[1].path, r, rel);
        snprintf(rel, sizeof rel, "%s/Album", names[i]); path_is(&lib, lib.folders[0].path, r, rel);
        CHECK_STR(pc_str(&lib, lib.folders[0].name), "Album");
        check_ranges(&lib);
        pc_library_free(&lib);
        card_rm(r);
    }
}

/* export + Music: root songs of both first (export's, then Music's), top folders of both sorted by name, a same-named folder stays two folders */
static void test_scan_card_merged(void)
{
    char r[64];
    card_new(r);
    dir(r, "export"); dir(r, "Music"); dir(r, "lists"); put(r, "lists/no.mp3");
    put(r, "export/e2.mp3"); put(r, "export/e1.mp3"); put(r, "Music/m1.mp3");
    dir(r, "export/Rock"); put(r, "export/Rock/er.mp3"); dir(r, "export/Rock/Live"); put(r, "export/Rock/Live/el.mp3");
    dir(r, "export/Zed"); put(r, "export/Zed/z.mp3");
    dir(r, "Music/Rock"); put(r, "Music/Rock/mr.mp3");
    dir(r, "Music/Jazz"); put(r, "Music/Jazz/j.mp3");
    dir(r, "Music/Empty");                                     /* nothing playable: not a folder */
    pc_library_t lib;
    CHECK_EQ_INT(pc_library_scan_card(r, &lib, NULL, NULL), 0);
    CHECK_EQ_INT(lib.n, 8);
    CHECK_EQ_INT(lib.root_own, 3);
    path_is(&lib, lib.tracks[0].path, r, "export/e1.mp3");
    path_is(&lib, lib.tracks[1].path, r, "export/e2.mp3");
    path_is(&lib, lib.tracks[2].path, r, "Music/m1.mp3");
    CHECK_EQ_INT(lib.root_nchild, 4);                          /* Jazz, Rock (export), Rock (Music), Zed */
    CHECK_EQ_INT(lib.nfolders, 5);                             /* + export/Rock/Live */
    CHECK_STR(pc_str(&lib, lib.folders[0].name), "Jazz");
    path_is(&lib, lib.folders[0].path, r, "Music/Jazz");
    CHECK_STR(pc_str(&lib, lib.folders[1].name), "Rock");
    path_is(&lib, lib.folders[1].path, r, "export/Rock");     /* same name: the export one first (root order) */
    CHECK_EQ_INT(lib.folders[1].nsub, 2);
    CHECK_EQ_INT(lib.folders[1].sub_count, 2);
    CHECK_EQ_INT(lib.folders[2].parent, 1);
    path_is(&lib, lib.folders[2].path, r, "export/Rock/Live");
    CHECK_STR(pc_str(&lib, lib.folders[3].name), "Rock");
    path_is(&lib, lib.folders[3].path, r, "Music/Rock");
    CHECK_EQ_INT(lib.folders[3].sub_count, 1);
    path_is(&lib, lib.tracks[lib.folders[3].first].path, r, "Music/Rock/mr.mp3");
    CHECK_STR(pc_str(&lib, lib.folders[4].name), "Zed");
    CHECK_EQ_INT(pc_library_child(&lib, -1, 2), 3);
    check_ranges(&lib);
    char p[128];
    snprintf(p, sizeof p, "%s/lib.bin", r);                    /* the merged view survives save / load */
    CHECK_EQ_INT(pc_library_save(&lib, p), 0);
    pc_library_t b;
    CHECK_EQ_INT(pc_library_load(&b, p), 0);
    CHECK_EQ_INT(b.n, 8); CHECK_EQ_INT(b.nfolders, 5); CHECK_EQ_INT(b.root_own, 3); CHECK_EQ_INT(b.root_nchild, 4);
    CHECK(!memcmp(b.folders, lib.folders, 5 * sizeof *b.folders));
    CHECK(!memcmp(b.tracks, lib.tracks, 8 * sizeof *b.tracks));
    pc_library_free(&b);
    pc_library_free(&lib);
    card_rm(r);
}

/* Chinese folder and file names, Simplified and Traditional, inside a root */
static void test_scan_card_chinese(void)
{
    char r[64];
    card_new(r);
    dir(r, "音樂"); dir(r, "音樂/周杰倫"); put(r, "音樂/周杰倫/晴天.mp3"); dir(r, "音樂/流行音乐"); put(r, "音樂/流行音乐/后来.flac");
    put(r, "音樂/歌.mp3");
    pc_library_t lib;
    CHECK_EQ_INT(pc_library_scan_card(r, &lib, NULL, NULL), 0);
    CHECK_EQ_INT(lib.n, 3);
    CHECK_EQ_INT(lib.root_own, 1);
    CHECK_EQ_INT(lib.nfolders, 2);
    CHECK_STR(pc_str(&lib, lib.tracks[0].title), "歌");
    CHECK_STR(pc_str(&lib, lib.folders[0].name), strcmp("周杰倫", "流行音乐") < 0 ? "周杰倫" : "流行音乐");
    path_is(&lib, lib.tracks[lib.folders[0].first].path, r, strcmp("周杰倫", "流行音乐") < 0 ? "音樂/周杰倫/晴天.mp3" : "音樂/流行音乐/后来.flac");
    CHECK_EQ_INT(pc_library_find(&lib, "x"), -1);
    char p[256]; snprintf(p, sizeof p, "%s/音樂/周杰倫/晴天.mp3", r);
    CHECK(pc_library_find(&lib, p) >= 0);
    check_ranges(&lib);
    pc_library_free(&lib);
    card_rm(r);
}

/* PC_LIB_DEPTH counts below each root, also below a non-export one */
static void test_scan_card_depth(void)
{
    char r[64], rel[256];
    card_new(r);
    dir(r, "MUSIC");
    strcpy(rel, "MUSIC");
    for (int d = 1; d <= PC_LIB_DEPTH + 2; d++) {
        char n[8]; snprintf(n, sizeof n, "/d%d", d);
        strcat(rel, n);
        dir(r, rel);
        char f[300]; snprintf(f, sizeof f, "%s/s.mp3", rel);
        put(r, f);
    }
    pc_library_t lib;
    CHECK_EQ_INT(pc_library_scan_card(r, &lib, NULL, NULL), 0);
    CHECK_EQ_INT(lib.nfolders, PC_LIB_DEPTH);
    CHECK_EQ_INT(lib.n, PC_LIB_DEPTH);
    CHECK_EQ_INT(lib.folders[0].nsub, PC_LIB_DEPTH);
    pc_library_free(&lib);
    card_rm(r);
}

/* nothing to scan: an empty library, no error; a card that cannot be read: the error a missing export gave (the app keeps what it had) */
static void test_scan_card_empty_and_none(void)
{
    char r[64];
    card_new(r);
    pc_library_t lib;
    CHECK(!pc_library_card_has_music(r));
    CHECK_EQ_INT(pc_library_scan_card(r, &lib, NULL, NULL), 0);              /* an empty card */
    CHECK_EQ_INT(lib.n, 0);
    pc_library_free(&lib);
    dir(r, "photos"); put(r, "photos/a.mp3");                                 /* music only in a skipped folder */
    dir(r, "_player"); put(r, "_player/x.mp3"); put(r, ".hidden.mp3"); put(r, "readme.txt");
    CHECK(!pc_library_card_has_music(r));
    CHECK_EQ_INT(pc_library_scan_card(r, &lib, NULL, NULL), 0);
    CHECK_EQ_INT(lib.n, 0);
    pc_library_free(&lib);
    put(r, "a.flac"); CHECK(pc_library_card_has_music(r));                    /* a song at the top */
    char p[128]; snprintf(p, sizeof p, "%s/a.flac", r); remove(p);
    dir(r, "Songs"); CHECK(pc_library_card_has_music(r));                      /* any folder that is not skipped (maybe empty: the scan tells) */
    dir(r, "export"); dir(r, "Music"); dir(r, "Music/Empty");
    CHECK_EQ_INT(pc_library_scan_card(r, &lib, NULL, NULL), 0);
    CHECK_EQ_INT(lib.n, 0);
    CHECK_EQ_INT(lib.nfolders, 0);
    CHECK_EQ_INT(lib.root_own, 0);
    CHECK_EQ_INT(lib.root_nchild, 0);
    pc_library_free(&lib);
    CHECK(pc_library_scan_card("/nonexistent/card", &lib, NULL, NULL) == -ENOENT);
    CHECK(!pc_library_card_has_music("/nonexistent/card"));
    card_rm(r);
}

static void test_skip_top(void)
{
    CHECK(pc_library_skip_top(PC_INT_NAME) && pc_library_skip_top("photos") && pc_library_skip_top("lists") && pc_library_skip_top("vocab"));
    CHECK(pc_library_skip_top("chiptune") && pc_library_skip_top("fortune") && pc_library_skip_top("instrument"));
    CHECK(pc_library_skip_top("System Volume Information") && pc_library_skip_top("LOST.DIR") && pc_library_skip_top("$RECYCLE.BIN") && pc_library_skip_top("$Recycle.Bin"));
    CHECK(pc_library_skip_top("FOUND.000") && pc_library_skip_top("found.123") && !pc_library_skip_top("FOUND.1") && !pc_library_skip_top("FOUND.ABC") && !pc_library_skip_top("FOUND.0001"));
    CHECK(!pc_library_skip_top("export") && !pc_library_skip_top("Music") && !pc_library_skip_top("Songs") && !pc_library_skip_top("我的歌") && !pc_library_skip_top("abc123"));
    CHECK(!pc_library_skip_top("Photos2") && !pc_library_skip_top("my photos") && !pc_library_skip_top(""));
    CHECK(pc_library_skip_top("Photos") && pc_library_skip_top("CHIPTUNE") && pc_library_skip_top("Instrument") && pc_library_skip_top("_PLAYER"));   /* any case */
    CHECK(pc_library_skip_top("Android") && pc_library_skip_top("android") && pc_library_skip_top("RECYCLER") && !pc_library_skip_top("Androids"));
}

/* any folder on the card is music: Songs, 我的歌, abc123 at the top; songs directly on the card; a card folder and an export folder of the same name stay two */
static void test_scan_card_any_folder(void)
{
    char r[64];
    card_new(r);
    put(r, "a.mp3"); put(r, "cover.jpg");
    dir(r, "Songs"); put(r, "Songs/s.mp3");
    dir(r, "我的歌"); dir(r, "我的歌/老歌"); put(r, "我的歌/老歌/月亮代表我的心.mp3");
    dir(r, "abc123"); dir(r, "abc123/x"); dir(r, "abc123/x/y"); put(r, "abc123/x/y/deep.ogg");
    dir(r, "Rock"); put(r, "Rock/card.mp3");
    dir(r, "export"); dir(r, "export/Rock"); put(r, "export/Rock/exp.mp3"); put(r, "export/e.mp3");
    dir(r, "instrument"); dir(r, "instrument/kits"); put(r, "instrument/kits/kick.wav");   /* kit samples are no songs */
    dir(r, "chiptune"); put(r, "chiptune/a.sid");
    dir(r, "Photos"); put(r, "Photos/p.mp3");                                 /* skipped in any case */
    dir(r, "MUSIC"); put(r, "MUSIC/m.mp3");                                   /* flattened in any case */
    pc_library_t lib;
    CHECK_EQ_INT(pc_library_scan_card(r, &lib, NULL, NULL), 0);
    CHECK_EQ_INT(lib.n, 8);
    CHECK_EQ_INT(lib.root_own, 3);
    path_is(&lib, lib.tracks[0].path, r, "a.mp3");                             /* the card's, then export's, then the others' */
    path_is(&lib, lib.tracks[1].path, r, "export/e.mp3");
    path_is(&lib, lib.tracks[2].path, r, "MUSIC/m.mp3");
    CHECK_EQ_INT(lib.root_nchild, 5);                                          /* Rock(card) Rock(export) Songs abc123 我的歌 */
    int c = pc_library_first_child(&lib, -1);
    path_is(&lib, lib.folders[c].path, r, "Rock");
    c = pc_library_next_sibling(&lib, c, -1); path_is(&lib, lib.folders[c].path, r, "export/Rock");
    c = pc_library_next_sibling(&lib, c, -1); path_is(&lib, lib.folders[c].path, r, "Songs");
    c = pc_library_next_sibling(&lib, c, -1); path_is(&lib, lib.folders[c].path, r, "abc123");
    CHECK_EQ_INT(lib.folders[c].nsub, 3);
    c = pc_library_next_sibling(&lib, c, -1); path_is(&lib, lib.folders[c].path, r, "我的歌");
    CHECK_EQ_INT(pc_library_next_sibling(&lib, c, -1), -1);
    check_ranges(&lib);
    pc_library_free(&lib);
    card_rm(r);
}

/* the reported case: a top folder "Music" with songs at depth 1..5 */
static void test_scan_card_music_deep(void)
{
    char r[64], rel[256] = "Music";
    card_new(r);
    dir(r, "Music");
    put(r, "Music/0.mp3");
    for (int d = 1; d <= 5; d++) {
        char n[16]; snprintf(n, sizeof n, "/層%d", d);
        strcat(rel, n);
        dir(r, rel);
        char f[300]; snprintf(f, sizeof f, "%s/%d.flac", rel, d);
        put(r, f);
    }
    pc_library_t lib;
    CHECK_EQ_INT(pc_library_scan_card(r, &lib, NULL, NULL), 0);
    CHECK_EQ_INT(lib.n, 6);
    CHECK_EQ_INT(lib.root_own, 1);
    CHECK_EQ_INT(lib.root_nchild, 1);
    CHECK_EQ_INT(lib.nfolders, 5);
    path_is(&lib, lib.tracks[0].path, r, "Music/0.mp3");
    path_is(&lib, lib.folders[0].path, r, "Music/層1");
    path_is(&lib, lib.tracks[5].path, r, "Music/層1/層2/層3/層4/層5/5.flac");
    check_ranges(&lib);
    pc_library_free(&lib);
    card_rm(r);
}

/* ---- randomized cards against an independent walk (the oracle) ---- */
static uint32_t s_rnd, s_seed;
static bool s_in_random;
static void seed_report(void) { if (s_in_random) fprintf(stderr, "test_scan_card_random: failed at seed %u\n", s_seed); }
static uint32_t rnd(uint32_t n) { s_rnd = s_rnd * 1103515245u + 12345u; return ((s_rnd >> 8) & 0xFFFFFF) % n; }
static const char *const rnd_names[] = { "a", "B", "Rock", "rock", "Live Set", "mIxEd CaSe", "x 1", "流行", "周杰倫", "专辑", "後來", "我的 歌", "日本語", "zz", "Δ", "abc123", "A B C" };
static const char *const rnd_audio[] = { ".mp3", ".MP3", ".flac", ".ogg", ".wav", ".Opus", ".m4a" };
static const char *const rnd_other[] = { ".txt", ".jpg", ".lrc", ".cue", "" };
static const char *const oracle_skip[] = { "_player", "photos", "lists", "vocab", "chiptune", "fortune", "instrument", "System Volume Information", "LOST.DIR", "$RECYCLE.BIN", "RECYCLER", "Android", "FOUND.000" };
static const char *const rnd_skip_made[] = { "_player", "photos", "Photos", "lists", "VOCAB", "chiptune", "Fortune", "instrument", "INSTRUMENT", "System Volume Information", "LOST.DIR", "$RECYCLE.BIN", "RECYCLER", "Android", "FOUND.000" };
/* names below the top: the skipped and flattened names too, which must be ordinary folders there */
static const char *const rnd_deep_names[] = { "a", "B", "Rock", "Live Set", "流行", "周杰倫", "我的 歌", "zz", "photos", "lists", "export", "Export", "music", "Music", "音乐", "音樂", "Instrument", "_player", "Android", "chiptune" };
static void rnd_files(const char *d)
{
    char p[512];
    for (int i = (int)rnd(4); i > 0; i--) { snprintf(p, sizeof p, "%s/%s%u%s", d, rnd(2) ? "歌" : "song ", rnd(1000), rnd_audio[rnd(7)]); FILE *f = fopen(p, "wb"); if (f) { fputs("x", f); fclose(f); } }
    for (int i = (int)rnd(3); i > 0; i--) { snprintf(p, sizeof p, "%s/note%u%s", d, rnd(1000), rnd_other[rnd(5)]); FILE *f = fopen(p, "wb"); if (f) { fputs("x", f); fclose(f); } }
}
static void rnd_tree(const char *d, int depth, int maxd)
{
    rnd_files(d);
    if (depth >= maxd) return;
    for (int i = (int)rnd(4); i > 0; i--) {
        char p[512];
        snprintf(p, sizeof p, "%s/%s", d, rnd_deep_names[rnd(sizeof rnd_deep_names / sizeof *rnd_deep_names)]);   /* rnd_tree's folders are never at the top */
        if (mkdir(p, 0777)) continue;                                          /* the name is taken already */
        rnd_tree(p, depth + 1, maxd);
    }
}
static bool oracle_audio(const char *n)
{
    const size_t l = strlen(n);
    for (unsigned i = 0; i < sizeof rnd_audio / sizeof *rnd_audio; i++) { const size_t e = strlen(rnd_audio[i]); if (l > e && !strcasecmp(n + l - e, rnd_audio[i])) return true; }
    return false;
}
typedef struct { char **v; int n, cap; } strs_t;
static void strs_add(strs_t *s, const char *p) { if (s->n == s->cap) { s->cap = s->cap ? s->cap * 2 : 64; s->v = realloc(s->v, (size_t)s->cap * sizeof *s->v); } s->v[s->n++] = strdup(p); }
static int strs_cmp(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }
/* every audio file of d at depth <= PC_LIB_DEPTH (d itself at `depth`); dot names and _player are never read */
static void oracle_walk(const char *d, int depth, strs_t *out)
{
    DIR *dd = opendir(d);
    CHECK(dd != NULL);
    struct dirent *e;
    while ((e = readdir(dd))) {
        if (e->d_name[0] == '.' || !strcasecmp(e->d_name, "_player")) continue;
        char p[600];
        snprintf(p, sizeof p, "%s/%s", d, e->d_name);
        struct stat st;
        CHECK(stat(p, &st) == 0);
        if (S_ISDIR(st.st_mode)) { if (depth < PC_LIB_DEPTH) oracle_walk(p, depth + 1, out); }
        else if (oracle_audio(e->d_name)) strs_add(out, p);
    }
    closedir(dd);
}
static void oracle_card(const char *card, strs_t *out)
{
    DIR *dd = opendir(card);
    CHECK(dd != NULL);
    struct dirent *e;
    while ((e = readdir(dd))) {
        const char *n = e->d_name;
        if (n[0] == '.') continue;
        char p[600];
        snprintf(p, sizeof p, "%s/%s", card, n);
        struct stat st;
        CHECK(stat(p, &st) == 0);
        if (!S_ISDIR(st.st_mode)) { if (oracle_audio(n)) strs_add(out, p); continue; }
        bool skip = false;
        for (unsigned i = 0; i < sizeof oracle_skip / sizeof *oracle_skip; i++) skip |= !strcasecmp(n, oracle_skip[i]);
        if (skip) continue;
        const bool flat = !strcasecmp(n, "export") || !strcasecmp(n, "music") || !strcmp(n, "音乐") || !strcmp(n, "音樂");
        oracle_walk(p, flat ? 0 : 1, out);
    }
    closedir(dd);
}
static int src_rank_cmp(const char *a, const char *b)                          /* the root songs' places: the card ("") < export (any case) < the others by strcmp */
{
    if (strcmp(a, b) == 0) return 0;
    if (!*a || !*b) return *a ? 1 : -1;
    const bool ea = !strcasecmp(a, "export"), eb = !strcasecmp(b, "export");
    return ea != eb ? (ea ? -1 : 1) : strcmp(a, b);
}
static void check_order(const pc_library_t *lib, const char *card)               /* root songs: place by place, by name in a place; siblings by name */
{
    const size_t cl = strlen(card);
    char pa[256] = "", pb[256];
    const char *fa = NULL;
    for (int t = 0; t < lib->root_own; t++) {
        const char *rel = pc_str(lib, lib->tracks[t].path);
        CHECK(!strncmp(rel, card, cl) && rel[cl] == '/');
        rel += cl + 1;
        const char *sl = strchr(rel, '/');
        snprintf(pb, sizeof pb, "%.*s", sl ? (int)(sl - rel) : 0, rel);
        const char *fb = sl ? sl + 1 : rel;
        CHECK(!strchr(fb, '/'));                                                    /* a root song lies in the card or directly in a flattened folder */
        if (t) { const int c = src_rank_cmp(pa, pb); CHECK(c < 0 || (c == 0 && strcmp(fa, fb) < 0)); }
        strcpy(pa, pb);
        fa = fb;
    }
    for (int f = -1; f < lib->nfolders; f++) {
        int prev = -1;
        for (int c = pc_library_first_child(lib, f); c >= 0; prev = c, c = pc_library_next_sibling(lib, c, f))
            if (prev >= 0) {
                const int k = strcmp(pc_str(lib, lib->folders[prev].name), pc_str(lib, lib->folders[c].name));
                CHECK(k < 0 || (k == 0 && f < 0 && strcmp(pc_str(lib, lib->folders[prev].path), pc_str(lib, lib->folders[c].path)) != 0));   /* same name: only at the top, from two places */
            }
    }
}
static void check_tree(const pc_library_t *lib)                                  /* structure beyond check_ranges */
{
    int own_sum = lib->root_own;
    for (int f = 0; f < lib->nfolders; f++) {
        const pc_folder_t *d = &lib->folders[f];
        CHECK(d->nsub >= 1 && f + d->nsub <= lib->nfolders && d->count <= d->sub_count && d->sub_count > 0);
        CHECK(d->parent < f && (d->parent < 0 || f < d->parent + lib->folders[d->parent].nsub));
        int sum = d->count, k = 0;
        for (int c = pc_library_first_child(lib, f); c >= 0; c = pc_library_next_sibling(lib, c, f), k++) { CHECK_EQ_INT(lib->folders[c].parent, f); sum += lib->folders[c].sub_count; }
        CHECK_EQ_INT(k, d->nchild);
        CHECK_EQ_INT(sum, d->sub_count);
        const char *fp = pc_str(lib, d->path);
        for (int t = d->first; t < d->first + d->sub_count; t++) { const char *tp = pc_str(lib, lib->tracks[t].path); CHECK(!strncmp(tp, fp, strlen(fp)) && tp[strlen(fp)] == '/'); }
        own_sum += d->count;
    }
    CHECK_EQ_INT(own_sum, lib->n);
    int top = lib->root_own;
    for (int c = pc_library_first_child(lib, -1); c >= 0; c = pc_library_next_sibling(lib, c, -1)) { CHECK_EQ_INT(lib->folders[c].first, top); top += lib->folders[c].sub_count; }
    CHECK_EQ_INT(top, lib->n);
}
static void test_scan_card_random(void)
{
    atexit(seed_report);
    for (s_seed = 1; s_seed <= 200; s_seed++) {
        s_in_random = true;
        s_rnd = s_seed;
        char r[64], p[512];
        card_new(r);
        rnd_files(r);                                                           /* songs directly on the card */
        for (int i = (int)rnd(5); i > 0; i--) {                                 /* ordinary top folders */
            snprintf(p, sizeof p, "%s/%s", r, rnd_names[rnd(sizeof rnd_names / sizeof *rnd_names)]);
            if (!mkdir(p, 0777)) rnd_tree(p, 1, 1 + (int)rnd(5));
        }
        static const char *const exp_names[] = { "export", "Export", "EXPORT" }, *const mus_names[] = { "Music", "MUSIC", "music", "mUsIc" };
        const char *flat[4] = { exp_names[rnd(3)], mus_names[rnd(4)], "音乐", "音樂" };   /* one spelling of each: a FAT card holds no more */
        for (unsigned i = 0; i < 4; i++) {
            if (rnd(3)) continue;
            snprintf(p, sizeof p, "%s/%s", r, flat[i]);
            if (!mkdir(p, 0777)) rnd_tree(p, 0, 1 + (int)rnd(5));
        }
        for (int i = (int)rnd(3); i > 0; i--) {                                 /* skipped folders with audio inside */
            snprintf(p, sizeof p, "%s/%s", r, rnd_skip_made[rnd(sizeof rnd_skip_made / sizeof *rnd_skip_made)]);
            if (!mkdir(p, 0777)) rnd_tree(p, 1, 1 + (int)rnd(3));
        }
        strs_t want = { 0 }, got = { 0 };
        oracle_card(r, &want);
        pc_library_t lib;
        CHECK_EQ_INT(pc_library_scan_card(r, &lib, NULL, NULL), 0);
        for (int t = 0; t < lib.n; t++) strs_add(&got, pc_str(&lib, lib.tracks[t].path));
        if (want.n > 1) qsort(want.v, (size_t)want.n, sizeof *want.v, strs_cmp);
        if (got.n > 1) qsort(got.v, (size_t)got.n, sizeof *got.v, strs_cmp);
        for (int i = 1; i < got.n; i++) CHECK(strcmp(got.v[i - 1], got.v[i]) != 0);   /* no duplicates */
        for (int i = 0; i < want.n && i < got.n; i++) CHECK_STR(got.v[i], want.v[i]);
        CHECK_EQ_INT(got.n, want.n);
        check_ranges(&lib);
        check_tree(&lib);
        check_order(&lib, r);
        snprintf(p, sizeof p, "%s.bin", r);                                    /* the index takes it back (load checks the tree) */
        CHECK_EQ_INT(pc_library_save(&lib, p), 0);
        pc_library_t b;
        CHECK_EQ_INT(pc_library_load(&b, p), 0);
        CHECK_EQ_INT(b.n, lib.n);
        pc_library_free(&b);
        remove(p);
        pc_library_free(&lib);
        for (int i = 0; i < want.n; i++) free(want.v[i]);
        for (int i = 0; i < got.n; i++) free(got.v[i]);
        free(want.v); free(got.v);
        card_rm(r);
    }
    s_in_random = false;
}

/* the skip and flatten names mean something only at the top: below it they are ordinary folders */
static void test_scan_card_names_below_top(void)
{
    char r[64];
    card_new(r);
    dir(r, "Songs"); dir(r, "Songs/photos"); put(r, "Songs/photos/x.mp3"); dir(r, "Songs/export"); put(r, "Songs/export/y.mp3");
    dir(r, "export"); dir(r, "export/lists"); put(r, "export/lists/x.mp3"); dir(r, "export/music"); put(r, "export/music/x.mp3");
    pc_library_t lib;
    CHECK_EQ_INT(pc_library_scan_card(r, &lib, NULL, NULL), 0);
    CHECK_EQ_INT(lib.n, 4);
    CHECK_EQ_INT(lib.root_own, 0);
    CHECK_EQ_INT(lib.root_nchild, 3);                                          /* Songs, lists, music (export's children) */
    char p[256];
    static const char *const rel[] = { "Songs/photos/x.mp3", "Songs/export/y.mp3", "export/lists/x.mp3", "export/music/x.mp3" };
    for (int i = 0; i < 4; i++) { snprintf(p, sizeof p, "%s/%s", r, rel[i]); CHECK(pc_library_find(&lib, p) >= 0); }
    snprintf(p, sizeof p, "%s/Songs/photos", r); CHECK(pc_library_find_folder(&lib, p) >= 0);
    snprintf(p, sizeof p, "%s/export/music", r); CHECK(pc_library_find_folder(&lib, p) >= 0);
    check_ranges(&lib);
    check_tree(&lib);
    check_order(&lib, r);
    pc_library_free(&lib);
    card_rm(r);
}

/* an unreadable flattened folder is left out, the rest of the card is still scanned */
static void test_scan_card_unreadable_root(void)
{
    if (geteuid() == 0) { printf("skip test_scan_card_unreadable_root (root reads anything)\n"); return; }
    char r[64], p[128];
    card_new(r);
    dir(r, "export"); put(r, "export/e.mp3");
    dir(r, "Music"); put(r, "Music/m.mp3");
    dir(r, "Songs"); put(r, "Songs/s.mp3");
    snprintf(p, sizeof p, "%s/Music", r);
    CHECK(chmod(p, 0) == 0);
    pc_library_t lib;
    const int rc = pc_library_scan_card(r, &lib, NULL, NULL);
    CHECK(chmod(p, 0755) == 0);
    CHECK_EQ_INT(rc, 0);
    CHECK_EQ_INT(lib.n, 2);
    path_is(&lib, lib.tracks[0].path, r, "export/e.mp3");
    path_is(&lib, lib.tracks[1].path, r, "Songs/s.mp3");
    pc_library_free(&lib);
    card_rm(r);
}

/* PC_LIB_DEPTH below an ordinary top folder: the top folder is level 1 */
static void test_scan_card_depth_ordinary(void)
{
    char r[64], rel[256] = "Songs";
    card_new(r);
    dir(r, "Songs");
    put(r, "Songs/s.mp3");
    for (int d = 2; d <= PC_LIB_DEPTH + 2; d++) {
        char n[8]; snprintf(n, sizeof n, "/d%d", d);
        strcat(rel, n);
        dir(r, rel);
        char f[300]; snprintf(f, sizeof f, "%s/s.mp3", rel);
        put(r, f);
    }
    pc_library_t lib;
    CHECK_EQ_INT(pc_library_scan_card(r, &lib, NULL, NULL), 0);
    CHECK_EQ_INT(lib.nfolders, PC_LIB_DEPTH);
    CHECK_EQ_INT(lib.n, PC_LIB_DEPTH);
    CHECK_EQ_INT(lib.folders[0].nsub, PC_LIB_DEPTH);
    pc_library_free(&lib);
    card_rm(r);
}

/* a path of 512 bytes or more cannot be held: left out and counted */
static void test_scan_card_long_path(void)
{
    char r[64], a[256], b[256], p[1024];
    card_new(r);
    memset(a, 'a', 200); a[200] = 0;
    memset(b, 'b', 200); b[200] = 0;
    dir(r, "Songs"); put(r, "Songs/ok.mp3");
    snprintf(p, sizeof p, "%s/Songs/%s", r, a); CHECK(mkdir(p, 0777) == 0);
    snprintf(p, sizeof p, "%s/Songs/%s/%s", r, a, b); CHECK(mkdir(p, 0777) == 0);
    /* a song whose path is > 512 bytes, a song that fits, a too long file that is no song (not counted) */
    for (int i = 0; i < 3; i++) {
        if (i == 1) snprintf(p, sizeof p, "%s/Songs/%s/%s/x.mp3", r, a, b);
        else snprintf(p, sizeof p, i ? "%s/Songs/%s/%s/%s.txt" : "%s/Songs/%s/%s/%s.mp3", r, a, b, b);
        FILE *f = fopen(p, "wb"); CHECK(f != NULL); fputs("x", f); fclose(f);
    }
    pc_library_t lib;
    CHECK_EQ_INT(pc_library_scan_card(r, &lib, NULL, NULL), 0);
    CHECK_EQ_INT(lib.n, 2);
    CHECK_EQ_INT(lib.skipped_long, 1);
    pc_library_free(&lib);
    card_rm(r);
}

static void test_find_roots_slash(void)
{
    char r[64], rs[80], want[128];
    card_new(r);
    dir(r, "Music");
    snprintf(rs, sizeof rs, "%s/", r);
    char roots[PC_LIB_ROOTS][PC_LIB_ROOT_LEN];
    CHECK_EQ_INT(pc_library_find_roots(rs, roots, PC_LIB_ROOTS), 1);
    snprintf(want, sizeof want, "%s/Music", r);
    CHECK_STR(roots[0], want);
    card_rm(r);
}

int main(void)
{
    RUN(test_root_names);
    RUN(test_find_roots);
    RUN(test_scan_card_single_root);
    RUN(test_scan_card_merged);
    RUN(test_scan_card_chinese);
    RUN(test_scan_card_depth);
    RUN(test_scan_card_empty_and_none);
    RUN(test_skip_top);
    RUN(test_scan_card_any_folder);
    RUN(test_scan_card_music_deep);
    RUN(test_scan_card_random);
    RUN(test_scan_card_names_below_top);
    RUN(test_scan_card_unreadable_root);
    RUN(test_scan_card_depth_ordinary);
    RUN(test_scan_card_long_path);
    RUN(test_find_roots_slash);
    RUN(test_scan_experimental_blind);
    setup();
    RUN(test_scan_skips_player_dir);
    RUN(test_scan_two_folders);
    RUN(test_scan_tree);
    RUN(test_scan_depth_limit);
    RUN(test_index_bad_tree);
    RUN(test_index_bad_child_counts);
    RUN(test_scan_flac);
    RUN(test_audio_extensions);
    RUN(test_scan_fallback_names);
    RUN(test_newest_date);
    RUN(test_scan_utf8_names);
    RUN(test_scan_replaygain);
    RUN(test_index_roundtrip);
    RUN(test_index_old_version);
    RUN(test_index_bad_magic);
    RUN(test_index_truncated);
    RUN(test_index_save_over_existing);
    RUN(test_scan_missing_root);
    RUN(test_scan_empty_dirs);
    RUN(test_lib_big_skipped);
    RUN(test_lib_big_edge);
    char cmd[128];
    snprintf(cmd, sizeof cmd, "rm -rf %s", root);
    CHECK(system(cmd) == 0);
    RUN(test_find_path);
    return 0;
}
