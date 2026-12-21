/* ISO9660/BIN-CUE reader tests (RC1 follow-up; session 19
 * bughunt 4): synthetic images generated in-test, no disc
 * data.  Covers plain .iso (2048), MODE1/MODE2 2048/2336/2352
 * .bin+.cue and sniffing, pregap INDEX offsets, mixed-mode
 * (audio-first) and BOM cue sheets, virtual-path routing
 * through c_util, and malformed images (truncations at every
 * structural boundary, lying extents/sizes, aliased/cyclic
 * directory extents, duplicate records, sector-crossing
 * records, huge cue INDEX times, byte mutations) failing
 * cleanly within the mount budgets.  Long fuzz:
 *   SIMLIFE_ISO_FUZZ_CASES=200000 ./iso9660_test */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c_util.h"

static int checks = 0;
static int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        ++checks;                                                       \
        if (!(cond)) {                                                  \
            ++failures;                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
        }                                                               \
    } while (0)

#define SECTOR 2048
#define NSECTORS 24

static void put_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* One directory record at dst; returns record length. */
static size_t dir_record(uint8_t *dst, uint32_t extent, uint32_t size,
                         bool is_dir, const char *name) {
    size_t name_len = strlen(name);
    size_t rec_len = 33 + name_len + ((name_len % 2) == 0 ? 1 : 0);
    memset(dst, 0, rec_len);
    dst[0] = (uint8_t)rec_len;
    put_le32(dst + 2, extent);
    put_le32(dst + 10, size);
    dst[25] = is_dir ? 0x02 : 0x00;
    dst[32] = (uint8_t)name_len;
    memcpy(dst + 33, name, name_len);
    return rec_len;
}
/* Build the synthetic filesystem as 2048-byte sectors:
 * 16 PVD, 17 terminator, 18 root, 19 SIMLIFE, 20 GAMES,
 * 21 BREMSBIZ.LIF, 22 WINGALF.DAT, 23 README.TXT. */
static void build_sectors(uint8_t img[NSECTORS][SECTOR]) {
    uint8_t *pvd;
    size_t pos;
    memset(img, 0, (size_t)NSECTORS * SECTOR);
    pvd = img[16];
    pvd[0] = 1;
    memcpy(pvd + 1, "CD001", 5);
    pvd[6] = 1;
    memcpy(pvd + 40, "SYNTHETIC", 9);
    dir_record(pvd + 156, 18, SECTOR, true, "\0");
    pvd[156 + 32] = 1;
    pvd[156 + 33] = 0;
    img[17][0] = (uint8_t)255;
    memcpy(img[17] + 1, "CD001", 5);
    img[17][6] = 1;

    pos = 0;
    img[18][pos] = 34; /* "." */
    put_le32(img[18] + pos + 2, 18);
    put_le32(img[18] + pos + 10, SECTOR);
    img[18][pos + 25] = 0x02;
    img[18][pos + 32] = 1;
    img[18][pos + 33] = 0;
    pos += 34;
    img[18][pos] = 34; /* ".." */
    put_le32(img[18] + pos + 2, 18);
    put_le32(img[18] + pos + 10, SECTOR);
    img[18][pos + 25] = 0x02;
    img[18][pos + 32] = 1;
    img[18][pos + 33] = 1;
    pos += 34;
    pos += dir_record(img[18] + pos, 19, SECTOR, true, "SIMLIFE");
    pos += dir_record(img[18] + pos, 23, 11, false, "README.TXT;1");

    pos = 0;
    pos += dir_record(img[19] + pos, 20, SECTOR, true, "GAMES");
    pos += dir_record(img[19] + pos, 22, 8, false, "WINGALF.DAT;1");

    pos = 0;
    pos += dir_record(img[20] + pos, 21, 13, false,
                      "BREMSBIZ.LIF;1");
    memcpy(img[21], "LIF-CONTENTS!", 13);
    memcpy(img[22], "WINGALF!", 8);
    memcpy(img[23], "hello disc\n", 11);
}

static bool write_bytes(const char *path, const void *data,
                        size_t n) {
    FILE *f = fopen(path, "wb");
    bool ok;
    if (!f) return false;
    ok = fwrite(data, 1, n, f) == n;
    if (fclose(f) != 0) ok = false;
    return ok;
}

/* Wrap 2048-byte sectors into raw 2352-byte sectors.
 * mode2: sync+header+subheader, data at 24; else data at 16. */
static void wrap_raw(uint8_t img[NSECTORS][SECTOR], bool mode2,
                     SlBytes *out) {
    static const uint8_t sync[12] = {0, 255, 255, 255, 255, 255,
                                     255, 255, 255, 255, 255, 0};
    sl_bytes_clear(out);
    for (int s = 0; s < NSECTORS; ++s) {
        uint8_t sector[2352];
        memset(sector, 0, sizeof sector);
        memcpy(sector, sync, 12);
        sector[15] = mode2 ? 2 : 1;
        memcpy(sector + (mode2 ? 24 : 16), img[s], SECTOR);
        sl_bytes_append(out, sector, sizeof sector);
    }
}

/* Wrap sectors into an arbitrary raw layout (2336 etc.). */
static void wrap_layout(uint8_t img[NSECTORS][SECTOR],
                        size_t sector_size, size_t data_offset,
                        SlBytes *out) {
    sl_bytes_clear(out);
    for (int s = 0; s < NSECTORS; ++s) {
        uint8_t sector[2352];
        memset(sector, 0, sizeof sector);
        memcpy(sector + data_offset, img[s], SECTOR);
        sl_bytes_append(out, sector, sector_size);
    }
}

static bool write_text(const char *path, const char *text) {
    return write_bytes(path, text, strlen(text));
}

/* dir_record with explicit flags/interleave bytes. */
static size_t dir_record_flags(uint8_t *dst, uint32_t extent,
                               uint32_t size, uint8_t flags,
                               uint8_t unit, uint8_t gap,
                               const char *name) {
    size_t n = dir_record(dst, extent, size, (flags & 0x02) != 0,
                          name);
    dst[25] = flags;
    dst[26] = unit;
    dst[27] = gap;
    return n;
}

typedef struct {
    char names[16][64];
    int count;
} ListCtx;
static void list_cb(const char *name, bool is_dir, void *ctx_) {
    ListCtx *ctx = (ListCtx *)ctx_;
    (void)is_dir;
    if (ctx->count < 16)
        snprintf(ctx->names[ctx->count], 64, "%s", name);
    ctx->count++;
}
static bool list_has(const ListCtx *ctx, const char *name) {
    for (int i = 0; i < ctx->count && i < 16; ++i)
        if (strcmp(ctx->names[i], name) == 0) return true;
    return false;
}

static void check_mounted_fs(const char *label) {
    SlBytes bytes;
    SlString joined;
    ListCtx ctx;
    bool is_dir = false;
    uint32_t size = 0;
    (void)label;
    sl_bytes_init(&bytes);
    sl_string_init(&joined);
    memset(&ctx, 0, sizeof ctx);

    CHECK(sl_iso_mounted());
    CHECK(sl_iso_stat("sliso:/", &is_dir, NULL) && is_dir);
    CHECK(sl_iso_stat("sliso:/simlife/games/bremsbiz.lif", &is_dir,
                      &size) &&
          !is_dir && size == 13);
    CHECK(sl_iso_read("sliso:/SIMLIFE/GAMES/BREMSBIZ.LIF",
                      &bytes) &&
          bytes.size == 13 &&
          memcmp(bytes.data, "LIF-CONTENTS!", 13) == 0);
    CHECK(sl_read_file("sliso:/SIMLIFE/WINGALF.DAT", &bytes) &&
          bytes.size == 8 &&
          memcmp(bytes.data, "WINGALF!", 8) == 0);
    CHECK(sl_path_is_dir("sliso:/SIMLIFE/GAMES"));
    CHECK(sl_path_is_regular_file("sliso:/README.TXT"));
    CHECK(!sl_path_exists("sliso:/SIMLIFE/NOPE.DAT"));
    CHECK(!sl_iso_read("sliso:/SIMLIFE", &bytes)); /* dir */
    CHECK(!sl_iso_stat("sliso:/../etc", NULL, NULL));

    CHECK(sl_iso_list("sliso:/", list_cb, &ctx));
    CHECK(list_has(&ctx, "SIMLIFE"));
    CHECK(list_has(&ctx, "README.TXT"));
    memset(&ctx, 0, sizeof ctx);
    CHECK(sl_iso_list("sliso:/SIMLIFE", list_cb, &ctx));
    CHECK(list_has(&ctx, "GAMES"));
    CHECK(list_has(&ctx, "WINGALF.DAT"));
    CHECK(!sl_iso_list("sliso:/NOPE", list_cb, &ctx));

    CHECK(sl_join_ci("sliso:/", "simlife", &joined) &&
          strcmp(sl_string_cstr(&joined), "sliso:/SIMLIFE") == 0);
    CHECK(sl_join_ci("sliso:/SIMLIFE", "wingalf.dat", &joined) &&
          strcmp(sl_string_cstr(&joined),
                 "sliso:/SIMLIFE/WINGALF.DAT") == 0);
    CHECK(!sl_join_ci("sliso:/SIMLIFE", "NOPE.DAT", &joined));

    /* Virtual paths are read-only. */
    CHECK(sl_fopen("sliso:/README.TXT", "rb") == NULL);
    CHECK(!sl_write_file("sliso:/X.TXT", "x", 1));
    CHECK(!sl_write_file_atomic("sliso:/X.TXT", "x", 1));
    CHECK(sl_remove("sliso:/README.TXT") == -1);

    sl_bytes_free(&bytes);
    sl_string_free(&joined);
}

int main(void) {
    static uint8_t img[NSECTORS][SECTOR];
    SlBytes raw;
    SlString error;
    build_sectors(img);
    sl_bytes_init(&raw);
    sl_string_init(&error);

    /* Plain .iso */
    CHECK(write_bytes("iso_test_tmp.iso", img, sizeof img));
    CHECK(sl_iso_mount("iso_test_tmp.iso", &error));
    check_mounted_fs("iso");
    sl_iso_unmount();
    CHECK(!sl_iso_mounted());
    CHECK(!sl_path_exists("sliso:/README.TXT"));

    /* MODE2/2352 .bin + .cue, mount via .bin and via .cue */
    wrap_raw(img, true, &raw);
    CHECK(write_bytes("iso_test_tmp.bin", raw.data, raw.size));
    CHECK(write_bytes("iso_test_tmp.cue",
                      "FILE \"iso_test_tmp.bin\" BINARY\n"
                      "  TRACK 01 MODE2/2352\n"
                      "    INDEX 01 00:00:00\n",
                      strlen("FILE \"iso_test_tmp.bin\" BINARY\n"
                             "  TRACK 01 MODE2/2352\n"
                             "    INDEX 01 00:00:00\n")));
    CHECK(sl_iso_mount("iso_test_tmp.bin", &error));
    check_mounted_fs("bin+cue");
    sl_iso_unmount();
    CHECK(sl_iso_mount("iso_test_tmp.cue", &error));
    check_mounted_fs("cue");
    sl_iso_unmount();

    /* MODE1/2352 .bin with no cue: sniffed. */
    wrap_raw(img, false, &raw);
    CHECK(write_bytes("iso_test_tmp1.bin", raw.data, raw.size));
    remove("iso_test_tmp1.cue");
    CHECK(sl_iso_mount("iso_test_tmp1.bin", &error));
    check_mounted_fs("mode1 sniff");
    sl_iso_unmount();

    /* Malformed: garbage, truncated, bad cue mode. */
    CHECK(write_bytes("iso_test_bad.iso", "not an iso at all", 17));
    CHECK(!sl_iso_mount("iso_test_bad.iso", &error));
    CHECK(!sl_string_empty(&error));
    CHECK(write_bytes("iso_test_bad.iso", img, 16 * SECTOR));
    CHECK(!sl_iso_mount("iso_test_bad.iso", &error));
    CHECK(write_bytes("iso_test_bad.cue",
                      "FILE \"iso_test_tmp.bin\" BINARY\n"
                      "  TRACK 01 AUDIO\n"
                      "    INDEX 01 00:00:00\n",
                      strlen("FILE \"iso_test_tmp.bin\" BINARY\n"
                             "  TRACK 01 AUDIO\n"
                             "    INDEX 01 00:00:00\n")));
    CHECK(!sl_iso_mount("iso_test_bad.cue", &error));
    CHECK(!sl_iso_mount("iso_test_missing.iso", &error));

    /* ---- Session 19 bughunt 4 regressions ---- */

    /* Every cue mode / raw layout, via cue and via sniffing. */
    {
        static const struct {
            const char *mode;
            size_t sector_size, data_offset;
        } layouts[] = {{"MODE1/2048", 2048, 0},
                       {"MODE2/2048", 2048, 0},
                       {"MODE1/2352", 2352, 16},
                       {"MODE2/2352", 2352, 24},
                       {"MODE2/2336", 2336, 8}};
        for (size_t i = 0; i < sizeof layouts / sizeof layouts[0];
             ++i) {
            char cue[256];
            wrap_layout(img, layouts[i].sector_size,
                        layouts[i].data_offset, &raw);
            CHECK(write_bytes("iso_test_tmp.bin", raw.data,
                              raw.size));
            snprintf(cue, sizeof cue,
                     "FILE \"iso_test_tmp.bin\" BINARY\n"
                     "  TRACK 01 %s\n"
                     "    INDEX 01 00:00:00\n",
                     layouts[i].mode);
            CHECK(write_text("iso_test_tmp.cue", cue));
            CHECK(sl_iso_mount("iso_test_tmp.cue", &error));
            check_mounted_fs(layouts[i].mode);
            sl_iso_unmount();
            remove("iso_test_tmp.cue");
            CHECK(sl_iso_mount("iso_test_tmp.bin", &error));
            check_mounted_fs("sniff");
            sl_iso_unmount();
        }
        /* Truncated final sector / trailing garbage: sniffing
         * must not require a sector-size multiple. */
        wrap_layout(img, 2352, 24, &raw);
        CHECK(write_bytes("iso_test_tmp.bin", raw.data,
                          raw.size - 100));
        CHECK(sl_iso_mount("iso_test_tmp.bin", &error));
        check_mounted_fs("truncated tail");
        sl_iso_unmount();
        sl_bytes_append(&raw, "GARBAGE", 7);
        CHECK(write_bytes("iso_test_tmp.bin", raw.data, raw.size));
        CHECK(sl_iso_mount("iso_test_tmp.bin", &error));
        check_mounted_fs("garbage tail");
        sl_iso_unmount();
    }

    /* Pregap INDEX offset, mixed-mode (audio first), BOM cue,
     * case-insensitive sibling .Cue, lying cue mode. */
    {
        SlBytes pregap;
        sl_bytes_init(&pregap);
        wrap_layout(img, 2352, 24, &raw);
        sl_bytes_resize(&pregap, 150 * 2352);
        sl_bytes_append(&pregap, raw.data, raw.size);
        CHECK(write_bytes("iso_test_pre.bin", pregap.data,
                          pregap.size));
        CHECK(write_text("iso_test_pre.cue",
                         "FILE \"iso_test_pre.bin\" BINARY\n"
                         "  TRACK 01 MODE2/2352\n"
                         "    INDEX 00 00:00:00\n"
                         "    INDEX 01 00:02:00\n"));
        CHECK(sl_iso_mount("iso_test_pre.cue", &error));
        check_mounted_fs("pregap");
        sl_iso_unmount();
        /* Audio track first, data second (mixed mode). */
        CHECK(write_text("iso_test_pre.cue",
                         "FILE \"iso_test_pre.bin\" BINARY\n"
                         "  TRACK 01 AUDIO\n"
                         "    INDEX 01 00:00:00\n"
                         "  TRACK 02 MODE2/2352\n"
                         "    INDEX 01 00:02:00\n"));
        CHECK(sl_iso_mount("iso_test_pre.cue", &error));
        check_mounted_fs("mixed mode");
        sl_iso_unmount();
        /* A data track with no INDEX must not steal the next
         * track's INDEX (here that would be the pregap offset;
         * defaulting to 0 then fails the PVD check cleanly). */
        CHECK(write_text("iso_test_pre.cue",
                         "FILE \"iso_test_pre.bin\" BINARY\n"
                         "  TRACK 01 MODE2/2352\n"
                         "  TRACK 02 AUDIO\n"
                         "    INDEX 01 00:02:00\n"));
        CHECK(!sl_iso_mount("iso_test_pre.cue", &error));
        /* Sibling cue with mixed-case extension, via the .bin. */
        remove("iso_test_pre.cue");
        CHECK(write_text("iso_test_pre.Cue",
                         "FILE \"iso_test_pre.bin\" BINARY\n"
                         "  TRACK 01 MODE2/2352\n"
                         "    INDEX 01 00:02:00\n"));
        CHECK(sl_iso_mount("iso_test_pre.bin", &error));
        check_mounted_fs("sibling .Cue");
        sl_iso_unmount();
        remove("iso_test_pre.Cue");
        remove("iso_test_pre.bin");
        sl_bytes_free(&pregap);

        wrap_layout(img, 2352, 24, &raw);
        CHECK(write_bytes("iso_test_tmp.bin", raw.data, raw.size));
        /* UTF-8 BOM before FILE. */
        CHECK(write_bytes("iso_test_tmp.cue",
                          "\xef\xbb\xbf"
                          "FILE \"iso_test_tmp.bin\" BINARY\n"
                          "  TRACK 01 MODE2/2352\n"
                          "    INDEX 01 00:00:00\n",
                          3 + strlen("FILE \"iso_test_tmp.bin\" "
                                     "BINARY\n"
                                     "  TRACK 01 MODE2/2352\n"
                                     "    INDEX 01 00:00:00\n")));
        CHECK(sl_iso_mount("iso_test_tmp.cue", &error));
        check_mounted_fs("bom cue");
        sl_iso_unmount();
        /* Lying mode: both the .cue and .bin mounts sniff
         * past it.  Session 23 item 9: the real CD-ROM
         * Classics (USA, Australia) cue says MODE2/2352
         * over a MODE1/2352-layout .bin; that exact
         * combination is checked first. */
        wrap_layout(img, 2352, 16, &raw);
        CHECK(write_bytes("iso_test_tmp.bin", raw.data,
                          raw.size));
        CHECK(write_text("iso_test_tmp.cue",
                         "FILE \"iso_test_tmp.bin\" BINARY\n"
                         "  TRACK 01 MODE2/2352\n"
                         "    INDEX 01 00:00:00\n"));
        CHECK(sl_iso_mount("iso_test_tmp.cue", &error));
        check_mounted_fs("classics lying cue");
        sl_iso_unmount();
        wrap_layout(img, 2352, 24, &raw);
        CHECK(write_bytes("iso_test_tmp.bin", raw.data,
                          raw.size));
        CHECK(write_text("iso_test_tmp.cue",
                         "FILE \"iso_test_tmp.bin\" BINARY\n"
                         "  TRACK 01 MODE1/2048\n"
                         "    INDEX 01 00:00:00\n"));
        CHECK(sl_iso_mount("iso_test_tmp.cue", &error));
        check_mounted_fs("lying cue sniff fallback");
        sl_iso_unmount();
        CHECK(sl_iso_mount("iso_test_tmp.bin", &error));
        check_mounted_fs("lying cue bin sniff fallback");
        sl_iso_unmount();
        /* Huge INDEX times: signed-overflow regression. */
        CHECK(write_text("iso_test_tmp.cue",
                         "FILE \"iso_test_tmp.bin\" BINARY\n"
                         "  TRACK 01 MODE2/2352\n"
                         "    INDEX 01 99999999:00:00\n"));
        CHECK(!sl_iso_mount("iso_test_tmp.cue", &error));
        CHECK(write_text("iso_test_tmp.cue",
                         "FILE \"iso_test_tmp.bin\" BINARY\n"
                         "  TRACK 01 MODE2/2352\n"
                         "    INDEX 01 "
                         "99999999999999999999:00:00\n"));
        CHECK(!sl_iso_mount("iso_test_tmp.cue", &error));
        CHECK(write_text("iso_test_tmp.cue",
                         "FILE \"iso_test_tmp.bin\" BINARY\n"
                         "  TRACK 01 MODE2/2352\n"
                         "    INDEX 01 00:60:00\n"));
        CHECK(!sl_iso_mount("iso_test_tmp.cue", &error));
        remove("iso_test_tmp.cue");
    }

    /* Name edge cases: no-extension "FILE.;1", lowercase,
     * no version suffix, long names, embedded-NUL name
     * skipped without colliding with the real "A". */
    {
        static uint8_t nimg[NSECTORS][SECTOR];
        size_t pos = 0;
        char long_name[128];
        SlBytes bytes;
        build_sectors(nimg);
        memset(nimg[18], 0, SECTOR);
        pos += dir_record(nimg[18] + pos, 21, 4, false, "FILE.;1");
        pos += dir_record(nimg[18] + pos, 22, 4, false,
                          "lower.txt;1");
        pos += dir_record(nimg[18] + pos, 23, 4, false,
                          "NOVERSION");
        {
            /* Embedded-NUL name, built by hand (dir_record
             * would strlen-truncate it to "A"). */
            uint8_t *recp = nimg[18] + pos;
            memset(recp, 0, 38);
            recp[0] = 38;
            put_le32(recp + 2, 22);
            put_le32(recp + 10, 4);
            recp[32] = 5;
            memcpy(recp + 33, "A\0X;1", 5);
            pos += 38;
        }
        pos += dir_record(nimg[18] + pos, 21, 4, false, "A;1");
        memset(long_name, 'L', 100);
        memcpy(long_name + 100, ".TXT;1", 7);
        pos += dir_record(nimg[18] + pos, 23, 4, false, long_name);
        memcpy(nimg[21], "data", 4);
        memcpy(nimg[22], "low!", 4);
        memcpy(nimg[23], "nov!", 4);
        CHECK(write_bytes("iso_test_tmp.iso", nimg, sizeof nimg));
        CHECK(sl_iso_mount("iso_test_tmp.iso", &error));
        sl_bytes_init(&bytes);
        CHECK(sl_iso_read("sliso:/FILE", &bytes) &&
              bytes.size == 4 &&
              memcmp(bytes.data, "data", 4) == 0);
        CHECK(sl_iso_read("sliso:/LOWER.TXT", &bytes) &&
              memcmp(bytes.data, "low!", 4) == 0);
        CHECK(sl_iso_read("sliso:/noversion", &bytes));
        /* "A" is the real A;1 (sector 21), not the NUL name. */
        CHECK(sl_iso_read("sliso:/A", &bytes) &&
              memcmp(bytes.data, "data", 4) == 0);
        long_name[104] = '\0'; /* strip ";1" for lookup */
        {
            char vpath[160];
            snprintf(vpath, sizeof vpath, "sliso:/%s", long_name);
            CHECK(sl_iso_read(vpath, &bytes));
        }
        sl_bytes_free(&bytes);
        sl_iso_unmount();
    }

    /* PVD lies that must not matter (volume size, block size,
     * path table are never trusted) and root-record lies
     * that must fail cleanly. */
    {
        static uint8_t pimg[NSECTORS][SECTOR];
        build_sectors(pimg);
        put_le32(pimg[16] + 80, 0xffffffffu);  /* volume size */
        pimg[16][128] = 0;                     /* block size */
        pimg[16][129] = 2;
        put_le32(pimg[16] + 132, 0xffffffffu); /* path table */
        put_le32(pimg[16] + 140, 0xffffffffu);
        CHECK(write_bytes("iso_test_tmp.iso", pimg, sizeof pimg));
        CHECK(sl_iso_mount("iso_test_tmp.iso", &error));
        check_mounted_fs("pvd lies");
        sl_iso_unmount();

        build_sectors(pimg);
        put_le32(pimg[16] + 156 + 10, 0); /* root size 0 */
        CHECK(write_bytes("iso_test_tmp.iso", pimg, sizeof pimg));
        CHECK(!sl_iso_mount("iso_test_tmp.iso", &error));
        build_sectors(pimg);
        pimg[16][156 + 33] = 1; /* root name not "." */
        CHECK(write_bytes("iso_test_tmp.iso", pimg, sizeof pimg));
        CHECK(!sl_iso_mount("iso_test_tmp.iso", &error));
        build_sectors(pimg);
        pimg[16][156 + 25] = 0; /* root not a directory */
        CHECK(write_bytes("iso_test_tmp.iso", pimg, sizeof pimg));
        CHECK(!sl_iso_mount("iso_test_tmp.iso", &error));
    }

    /* Overlapping/lying extents: file beyond the image and
     * oversize file mount but do not read; multi-extent
     * directory is listed but not walked; duplicate directory
     * record is not re-walked into its second extent. */
    {
        static uint8_t oimg[NSECTORS][SECTOR];
        size_t pos = 0;
        SlBytes bytes;
        uint32_t size = 0;
        build_sectors(oimg);
        memset(oimg[18], 0, SECTOR);
        pos += dir_record(oimg[18] + pos, 1000, 11, false,
                          "BEYOND.TXT;1");
        pos += dir_record(oimg[18] + pos, 23, 0xffffffffu, false,
                          "HUGE.BIN;1");
        pos += dir_record_flags(oimg[18] + pos, 19, SECTOR, 0x82,
                                0, 0, "SIMLIFE");
        pos += dir_record(oimg[18] + pos, 23, 11, false,
                          "README.TXT;1");
        CHECK(write_bytes("iso_test_tmp.iso", oimg, sizeof oimg));
        CHECK(sl_iso_mount("iso_test_tmp.iso", &error));
        sl_bytes_init(&bytes);
        CHECK(sl_iso_stat("sliso:/HUGE.BIN", NULL, &size) &&
              size == 0xffffffffu);
        CHECK(!sl_iso_read("sliso:/HUGE.BIN", &bytes));
        CHECK(!sl_iso_read("sliso:/BEYOND.TXT", &bytes));
        CHECK(sl_iso_read("sliso:/README.TXT", &bytes));
        CHECK(sl_path_is_dir("sliso:/SIMLIFE"));
        CHECK(!sl_path_exists("sliso:/SIMLIFE/GAMES"));
        sl_bytes_free(&bytes);
        sl_iso_unmount();

        build_sectors(oimg);
        memset(oimg[18], 0, SECTOR);
        pos = 0;
        pos += dir_record(oimg[18] + pos, 19, SECTOR, true,
                          "SIMLIFE");
        /* Duplicate: sector 20 (GAMES) as "SIMLIFE" again.
         * Its child GAMES must not appear under /SIMLIFE
         * (the first SIMLIFE already provides it, so use a
         * marker: point the duplicate at sector 18, whose
         * children would create /SIMLIFE/SIMLIFE if walked). */
        pos += dir_record(oimg[18] + pos, 18, SECTOR, true,
                          "SIMLIFE");
        CHECK(write_bytes("iso_test_tmp.iso", oimg, sizeof oimg));
        CHECK(sl_iso_mount("iso_test_tmp.iso", &error));
        CHECK(sl_path_exists("sliso:/SIMLIFE/GAMES/BREMSBIZ.LIF"));
        CHECK(!sl_path_exists("sliso:/SIMLIFE/SIMLIFE"));
        sl_iso_unmount();
    }

    /* Directory record crossing a sector boundary is
     * malformed (records are sector-contained). */
    {
        static uint8_t cimg[NSECTORS][SECTOR];
        size_t pos = 0;
        build_sectors(cimg);
        put_le32(cimg[16] + 156 + 10, 2 * SECTOR);
        memset(cimg[18], 0, SECTOR);
        memset(cimg[19], 0, SECTOR);
        while (pos < 2030) {
            size_t rec_len = 2030 - pos;
            uint8_t *recp;
            if (rec_len > 255) rec_len = 255;
            recp = (pos < SECTOR ? cimg[18] : cimg[19]) +
                   (pos % SECTOR);
            memset(recp, 'F', rec_len);
            recp[0] = (uint8_t)rec_len;
            put_le32(recp + 2, 23);
            put_le32(recp + 10, 11);
            recp[25] = 0;
            recp[32] = (uint8_t)(rec_len - 34);
            pos += rec_len;
        }
        /* SIMLIFE record at 2030, length 40: crosses 2048. */
        dir_record(cimg[18] + 2030, 20, SECTOR, true, "SIMLIFE");
        CHECK(write_bytes("iso_test_tmp.iso", cimg, sizeof cimg));
        CHECK(!sl_iso_mount("iso_test_tmp.iso", &error));
    }

    /* Aliased directory extents: branching A/B directories
     * over 1 MiB directory extents must hit the whole-mount
     * directory-data budget and fail cleanly, not walk
     * exponentially (pre-fix this class took >10 s on a
     * 13 MB sparse image; scaled here to fail by budget). */
    {
        enum { LEVELS = 8, DIR_SECTORS = 512 };
        size_t total_sectors = 18 + LEVELS * DIR_SECTORS + 2;
        uint8_t *bimg = (uint8_t *)calloc(total_sectors, SECTOR);
        uint8_t *pvd;
        CHECK(bimg != NULL);
        pvd = bimg + 16 * SECTOR;
        pvd[0] = 1;
        memcpy(pvd + 1, "CD001", 5);
        pvd[6] = 1;
        dir_record(pvd + 156, 18, DIR_SECTORS * SECTOR, true,
                   "\0");
        pvd[156 + 32] = 1;
        pvd[156 + 33] = 0;
        for (int i = 0; i < LEVELS; ++i) {
            uint32_t ext = 18 + (uint32_t)i * DIR_SECTORS;
            uint8_t *dirp = bimg + (size_t)ext * SECTOR;
            size_t pos = 0;
            if (i + 1 < LEVELS) {
                pos += dir_record(dirp + pos, ext + DIR_SECTORS,
                                  DIR_SECTORS * SECTOR, true, "A");
                pos += dir_record(dirp + pos, ext + DIR_SECTORS,
                                  DIR_SECTORS * SECTOR, true, "B");
            } else {
                pos += dir_record(dirp + pos, ext + 1, 4, false,
                                  "LEAF.TXT;1");
            }
            (void)pos;
        }
        CHECK(write_bytes("iso_test_tmp.iso", bimg,
                          total_sectors * SECTOR));
        free(bimg);
        CHECK(!sl_iso_mount("iso_test_tmp.iso", &error));
        CHECK(!sl_string_empty(&error));
    }

    /* Many entries: hashed de-duplication/lookup (was O(n^2):
     * 20k entries took ~1 s pre-fix). */
    {
        SlBytes mimg;
        size_t dir_bytes = 0, pos = 0;
        int nfiles = 20000;
        ListCtx ctx;
        sl_bytes_init(&mimg);
        /* Directory data first (records sector-contained). */
        {
            SlBytes dir;
            sl_bytes_init(&dir);
            for (int i = 0; i < nfiles; ++i) {
                char name[32];
                uint8_t recbuf[64];
                size_t rl;
                snprintf(name, sizeof name, "F%06d.TXT;1", i);
                rl = dir_record(recbuf, 23, 1, false, name);
                if ((pos % SECTOR) + rl > SECTOR) {
                    size_t pad = SECTOR - (pos % SECTOR);
                    sl_bytes_resize(&dir, dir.size + pad);
                    pos += pad;
                }
                sl_bytes_append(&dir, recbuf, rl);
                pos += rl;
            }
            dir_bytes = (pos + SECTOR - 1) / SECTOR * SECTOR;
            sl_bytes_resize(&dir, dir_bytes);
            sl_bytes_resize(&mimg, 18 * SECTOR);
            mimg.data[16 * SECTOR] = 1;
            memcpy(mimg.data + 16 * SECTOR + 1, "CD001", 5);
            mimg.data[16 * SECTOR + 6] = 1;
            dir_record(mimg.data + 16 * SECTOR + 156, 18,
                       (uint32_t)dir_bytes, true, "\0");
            mimg.data[16 * SECTOR + 156 + 32] = 1;
            mimg.data[16 * SECTOR + 156 + 33] = 0;
            sl_bytes_append(&mimg, dir.data, dir.size);
            sl_bytes_resize(&mimg, mimg.size + 8 * SECTOR);
            sl_bytes_free(&dir);
        }
        CHECK(write_bytes("iso_test_tmp.iso", mimg.data,
                          mimg.size));
        sl_bytes_free(&mimg);
        CHECK(sl_iso_mount("iso_test_tmp.iso", &error));
        CHECK(sl_path_exists("sliso:/F000000.TXT"));
        CHECK(sl_path_exists("sliso:/F019999.TXT"));
        CHECK(!sl_path_exists("sliso:/F020000.TXT"));
        memset(&ctx, 0, sizeof ctx);
        CHECK(sl_iso_list("sliso:/", list_cb, &ctx));
        CHECK(ctx.count == nfiles);
        sl_iso_unmount();
    }

#ifndef _WIN32
    /* Non-regular image path must fail, not block in fopen. */
    remove("iso_test_fifo.iso");
    if (mkfifo("iso_test_fifo.iso", 0600) == 0) {
        CHECK(!sl_iso_mount("iso_test_fifo.iso", &error));
        remove("iso_test_fifo.iso");
    }
#endif
    CHECK(!sl_iso_mount(NULL, &error));

    /* Truncations at every structural boundary. */
    {
        wrap_layout(img, 2352, 24, &raw);
        for (int s = 0; s <= NSECTORS; ++s) {
            static const int deltas[] = {-2, -1, 0, 1, 2, 100};
            for (size_t d = 0;
                 d < sizeof deltas / sizeof deltas[0]; ++d) {
                long n = (long)s * SECTOR + deltas[d];
                if (n < 0 || n > (long)sizeof img) continue;
                if (!write_bytes("iso_test_trunc.iso", img,
                                 (size_t)n))
                    continue;
                if (sl_iso_mount("iso_test_trunc.iso", &error))
                    sl_iso_unmount();
                ++checks; /* reaching here = clean return */
            }
            for (size_t d = 0;
                 d < sizeof deltas / sizeof deltas[0]; ++d) {
                long n = (long)s * 2352 + deltas[d];
                if (n < 0 || n > (long)raw.size) continue;
                if (!write_bytes("iso_test_trunc.bin", raw.data,
                                 (size_t)n))
                    continue;
                remove("iso_test_trunc.cue");
                if (sl_iso_mount("iso_test_trunc.bin", &error))
                    sl_iso_unmount();
                ++checks;
            }
        }
        remove("iso_test_trunc.iso");
        remove("iso_test_trunc.bin");
    }

    /* Mutation fuzz: mount/read must never crash.  Short by
     * default; SIMLIFE_ISO_FUZZ_CASES scales both loops. */
    {
        uint32_t rng = 0x12345678u;
        int mounted = 0;
        int fuzz_cases = 1000;
        int structured_cases = 250;
        const char *env = getenv("SIMLIFE_ISO_FUZZ_CASES");
        if (env && atoi(env) > 0)
            fuzz_cases = structured_cases = atoi(env);
        for (int i = 0; i < fuzz_cases; ++i) {
            static uint8_t mutated[NSECTORS][SECTOR];
            SlBytes bytes;
            memcpy(mutated, img, sizeof mutated);
            for (int m = 0; m < 8; ++m) {
                rng = rng * 1664525u + 1013904223u;
                mutated[(rng >> 8) % NSECTORS][rng % SECTOR] =
                    (uint8_t)(rng >> 24);
            }
            if (!write_bytes("iso_test_fuzz.iso", mutated,
                             sizeof mutated))
                break;
            sl_bytes_init(&bytes);
            if (sl_iso_mount("iso_test_fuzz.iso", &error)) {
                ++mounted;
                sl_iso_read("sliso:/SIMLIFE/GAMES/BREMSBIZ.LIF",
                            &bytes);
                sl_iso_list("sliso:/SIMLIFE", list_cb,
                            &(ListCtx){0});
                sl_iso_unmount();
            }
            sl_bytes_free(&bytes);
        }
        printf("iso fuzz: %d/%d mutated images mounted\n",
               mounted, fuzz_cases);
        CHECK(mounted > 0);

        /* Structure-aware mutation: stomp fields in the PVD
         * and directory sectors only (extent/size/flags/
         * name-length bytes), plus cue-sheet text mutations
         * against a pregap .bin. */
        {
            static const int sectors[] = {16, 18, 19, 20};
            int smounted = 0, cmounted = 0;
            for (int i = 0; i < structured_cases; ++i) {
                static uint8_t mutated[NSECTORS][SECTOR];
                SlBytes bytes;
                memcpy(mutated, img, sizeof mutated);
                for (int m = 0; m < 4; ++m) {
                    rng = rng * 1664525u + 1013904223u;
                    mutated[sectors[(rng >> 8) % 4]]
                           [(rng >> 16) % 220] =
                        (uint8_t)(rng >> 24);
                }
                if (!write_bytes("iso_test_fuzz.iso", mutated,
                                 sizeof mutated))
                    break;
                sl_bytes_init(&bytes);
                if (sl_iso_mount("iso_test_fuzz.iso", &error)) {
                    ++smounted;
                    sl_iso_read(
                        "sliso:/SIMLIFE/GAMES/BREMSBIZ.LIF",
                        &bytes);
                    sl_iso_list("sliso:/", list_cb,
                                &(ListCtx){0});
                    sl_iso_unmount();
                }
                sl_bytes_free(&bytes);
            }
            printf("iso structured fuzz: %d/%d mounted\n",
                   smounted, structured_cases);

            wrap_layout(img, 2352, 24, &raw);
            {
                SlBytes pregap;
                static const char cue_template[] =
                    "FILE \"iso_test_fuzz.bin\" BINARY\r\n"
                    "  TRACK 01 AUDIO\r\n"
                    "    INDEX 01 00:00:00\r\n"
                    "  TRACK 02 MODE2/2352\r\n"
                    "    INDEX 00 00:01:00\r\n"
                    "    INDEX 01 00:02:00\r\n";
                sl_bytes_init(&pregap);
                sl_bytes_resize(&pregap, 150 * 2352);
                sl_bytes_append(&pregap, raw.data, raw.size);
                write_bytes("iso_test_fuzz.bin", pregap.data,
                            pregap.size);
                sl_bytes_free(&pregap);
                for (int i = 0; i < structured_cases; ++i) {
                    char cue[sizeof cue_template];
                    memcpy(cue, cue_template, sizeof cue);
                    for (int m = 0; m < 4; ++m) {
                        rng = rng * 1664525u + 1013904223u;
                        cue[(rng >> 8) % (sizeof cue - 1)] =
                            (char)(rng >> 24);
                    }
                    if (!write_bytes("iso_test_fuzz.cue", cue,
                                     sizeof cue - 1))
                        break;
                    if (sl_iso_mount("iso_test_fuzz.cue",
                                     &error)) {
                        ++cmounted;
                        sl_iso_unmount();
                    }
                }
                printf("iso cue fuzz: %d/%d mounted\n", cmounted,
                       structured_cases);
                remove("iso_test_fuzz.bin");
                remove("iso_test_fuzz.cue");
            }
        }
    }

    remove("iso_test_tmp.iso");
    remove("iso_test_tmp.bin");
    remove("iso_test_tmp.cue");
    remove("iso_test_tmp1.bin");
    remove("iso_test_bad.iso");
    remove("iso_test_bad.cue");
    remove("iso_test_fuzz.iso");
    sl_bytes_free(&raw);
    sl_string_free(&error);
    printf("iso9660_test: %d checks, %d failures\n", checks,
           failures);
    return failures ? 1 : 0;
}
