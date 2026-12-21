/* Session 22: SZDD installer-disc support.
 * Synthetic compressor (literal + match) round-trips through
 * sl_szdd_decompress; malformed inputs fail cleanly; the
 * '_'-name fallback resolves WINGALF.DAT -> _INGALF.DAT in a
 * real directory and sl_read_file decompresses transparently.
 * End-to-end on the real 1997-08-19 installer image is manual
 * (disc not committed): checksum/framebuffer identical to the
 * supplied disc (notes/session22_szdd.md). */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_compat.h"
#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif
#include "c_util.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...)                                                \
    do {                                                                \
        ++g_checks;                                                     \
        if (!(cond)) {                                                  \
            ++g_failures;                                               \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                 \
            printf(__VA_ARGS__);                                        \
            printf("\n");                                               \
        }                                                               \
    } while (0)

/* Literal-only SZDD compressor for synthetic payloads. */
static void szdd_compress_literals(const uint8_t *in, size_t n,
                                   SlBytes *out) {
    static const uint8_t hdr[10] = {'S', 'Z', 'D', 'D', 0x88,
                                    0xF0, 0x27, 0x33, 'A', 0};
    sl_bytes_clear(out);
    sl_bytes_append(out, hdr, 10);
    uint8_t sz[4] = {(uint8_t)n, (uint8_t)(n >> 8),
                     (uint8_t)(n >> 16), (uint8_t)(n >> 24)};
    sl_bytes_append(out, sz, 4);
    for (size_t i = 0; i < n; i += 8) {
        size_t chunk = n - i < 8 ? n - i : 8;
        uint8_t flags = (uint8_t)((1u << chunk) - 1);
        sl_bytes_append(out, &flags, 1);
        sl_bytes_append(out, in + i, chunk);
    }
}

int main(void) {
    SlBytes comp, plain;
    sl_bytes_init(&comp);
    sl_bytes_init(&plain);

    /* Round-trip: empty, small, and a larger patterned payload. */
    static const char msg[] = "SimLife SZDD installer payload!";
    const size_t sizes[3] = {0, sizeof msg - 1, 5000};
    for (int t = 0; t < 3; t++) {
        SlBytes in;
        sl_bytes_init(&in);
        sl_bytes_resize(&in, sizes[t]);
        for (size_t i = 0; i < sizes[t]; i++)
            in.data[i] = t == 1 ? (uint8_t)msg[i]
                                : (uint8_t)(i * 37 + (i >> 3));
        szdd_compress_literals(in.data, in.size, &comp);
        CHECK(sl_szdd_is_compressed(comp.data, comp.size),
              "is_compressed t=%d", t);
        CHECK(sl_szdd_decompress(comp.data, comp.size, &plain),
              "decompress t=%d", t);
        CHECK(plain.size == in.size &&
                  (in.size == 0 ||
                   memcmp(plain.data, in.data, in.size) == 0),
              "round-trip t=%d", t);
        sl_bytes_free(&in);
    }

    /* Match token: 16 spaces from the initial ring (0x20 fill,
     * offset 0), then literals. */
    {
        uint8_t stream[14 + 2 + 1 + 4];
        static const uint8_t hdr[10] = {'S', 'Z', 'D', 'D', 0x88,
                                        0xF0, 0x27, 0x33, 'A', 0};
        memcpy(stream, hdr, 10);
        stream[10] = 20; stream[11] = stream[12] = stream[13] = 0;
        stream[14] = 0x00; /* bit0=0 match, rest unused yet */
        /* flags byte covers 8 tokens; use match len 18 then
         * need 2 literals: rebuild flags = 0b110 */
        stream[14] = 0x06;
        stream[15] = 0x00;            /* offset low */
        stream[16] = 0x0F;            /* offset high 0, len 15+3=18 */
        stream[17] = 'O';
        stream[18] = 'K';
        CHECK(sl_szdd_decompress(stream, 19, &plain),
              "match decompress");
        CHECK(plain.size == 20 && plain.data[0] == ' ' &&
                  plain.data[17] == ' ' && plain.data[18] == 'O' &&
                  plain.data[19] == 'K',
              "match content");
    }

    /* Malformed: bad magic, bad mode, truncated, oversize claim,
     * match overrunning declared size. All clean false. */
    {
        uint8_t bad[32];
        szdd_compress_literals((const uint8_t *)msg, sizeof msg - 1,
                               &comp);
        memcpy(bad, comp.data, comp.size < 32 ? comp.size : 32);
        bad[0] = 'X';
        CHECK(!sl_szdd_is_compressed(bad, comp.size), "bad magic");
        CHECK(!sl_szdd_decompress(bad, comp.size, &plain) &&
                  plain.size == 0,
              "bad magic decompress");
        memcpy(bad, comp.data, comp.size < 32 ? comp.size : 32);
        bad[8] = 'B';
        CHECK(!sl_szdd_decompress(bad, comp.size, &plain),
              "bad mode");
        CHECK(!sl_szdd_decompress(comp.data, comp.size - 3, &plain),
              "truncated stream");
        CHECK(!sl_szdd_decompress(comp.data, 10, &plain),
              "truncated header");
        memcpy(bad, comp.data, 14);
        bad[10] = bad[11] = bad[12] = 0xFF; bad[13] = 0x7F;
        CHECK(!sl_szdd_decompress(bad, 14, &plain), "oversize claim");
        /* match longer than declared size */
        memcpy(bad, comp.data, 14);
        bad[10] = 4; bad[11] = bad[12] = bad[13] = 0;
        bad[14] = 0x00; bad[15] = 0x00; bad[16] = 0x0F;
        CHECK(!sl_szdd_decompress(bad, 17, &plain),
              "match overrun");
        CHECK(!sl_szdd_decompress(NULL, 0, &plain), "null input");
    }

    /* Real-directory fallback + transparent read: write
     * _INGALF.DAT (SZDD) into a temp dir, resolve WINGALF.DAT. */
    {
        char dir[] = "/tmp/simlife-szdd-test-XXXXXX";
#ifdef _WIN32
        (void)dir;
#else
        if (mkdtemp(dir)) {
            SlString path, joined;
            SlBytes back;
            sl_string_init(&path);
            sl_string_init(&joined);
            sl_bytes_init(&back);
            sl_string_assign(&path, dir);
            sl_string_append(&path, "/_INGALF.DAT");
            szdd_compress_literals((const uint8_t *)msg,
                                   sizeof msg - 1, &comp);
            CHECK(sl_write_file(sl_string_cstr(&path), comp.data,
                                comp.size),
                  "write _INGALF.DAT");
            CHECK(sl_join_ci(dir, "WINGALF.DAT", &joined),
                  "join_ci _ fallback");
            CHECK(strstr(sl_string_cstr(&joined), "_INGALF.DAT") !=
                      NULL,
                  "join_ci resolved _ name: %s",
                  sl_string_cstr(&joined));
            CHECK(sl_read_file(sl_string_cstr(&joined), &back),
                  "read decompresses");
            CHECK(back.size == sizeof msg - 1 &&
                      memcmp(back.data, msg, back.size) == 0,
                  "read content");
            sl_remove(sl_string_cstr(&path));
            rmdir(dir);
            sl_string_free(&path);
            sl_string_free(&joined);
            sl_bytes_free(&back);
        }
#endif
    }


    /* Game-root auto-detection: nested lowercase layout. */
#ifndef _WIN32
    {
        char base[] = "/tmp/simlife-root-test-XXXXXX";
        if (mkdtemp(base)) {
            SlString root, path;
            sl_string_init(&root);
            sl_string_init(&path);
            /* base/a/b/simlife/{wingalf.dat,games/bremsbiz.lif} */
            const char *dirs[] = {"/a", "/a/b", "/a/b/simlife",
                                  "/a/b/simlife/games"};
            for (int i = 0; i < 4; i++) {
                sl_string_assign(&path, base);
                sl_string_append(&path, dirs[i]);
                mkdir(sl_string_cstr(&path), 0777);
            }
            sl_string_assign(&path, base);
            sl_string_append(&path, "/a/b/simlife/wingalf.dat");
            sl_write_file(sl_string_cstr(&path), "x", 1);
            sl_string_assign(&path, base);
            sl_string_append(&path,
                             "/a/b/simlife/games/bremsbiz.lif");
            sl_write_file(sl_string_cstr(&path), "x", 1);
            CHECK(sl_find_game_root(base, &root),
                  "find_game_root nested");
            CHECK(strstr(sl_string_cstr(&root), "a/b/simlife") !=
                      NULL,
                  "root is simlife dir: %s",
                  sl_string_cstr(&root));
            CHECK(sl_game_root_score(sl_string_cstr(&root)) > 0,
                  "root score");
            /* cleanup best-effort */
            sl_string_assign(&path, base);
            sl_string_append(&path, "/a/b/simlife/wingalf.dat");
            sl_remove(sl_string_cstr(&path));
            sl_string_assign(&path, base);
            sl_string_append(&path,
                             "/a/b/simlife/games/bremsbiz.lif");
            sl_remove(sl_string_cstr(&path));
            for (int i = 3; i >= 0; i--) {
                sl_string_assign(&path, base);
                sl_string_append(&path, dirs[i]);
                rmdir(sl_string_cstr(&path));
            }
            rmdir(base);
            sl_string_free(&root);
            sl_string_free(&path);
        }
    }
    /* FAT12 floppy mount: synthetic 720K image with
     * GAMES/BREMSBIZ.LIF + WINGALF.DAT (SZDD) at root. */
    {
        enum { BPS = 512, TOTAL = 1440, SPC = 2 };
        static uint8_t img[TOTAL * BPS];
        SlBytes comp2, back;
        SlString error;
        char dir[] = "/tmp/simlife-fat-test-XXXXXX";
        memset(img, 0, sizeof img);
        memcpy(img + 3, "MSWIN4.1", 8);
        img[11] = BPS & 0xFF; img[12] = BPS >> 8;
        img[13] = SPC;
        img[14] = 1;            /* reserved */
        img[16] = 2;            /* nfats */
        img[17] = 112;          /* root entries */
        img[19] = TOTAL & 0xFF; img[20] = TOTAL >> 8;
        img[21] = 0xF9;
        img[22] = 3;            /* fat secs */
        /* FAT at 512, root at 512+2*1536=3584, data 3584+3584=7168 */
        uint8_t *fat = img + 512;
        fat[0] = 0xF9; fat[1] = 0xFF; fat[2] = 0xFF;
        /* cluster2=GAMES dir, 3=BREMSBIZ, 4=WINGALF(SZDD) */
        fat[3] = 0xFF; fat[4] = 0xF0; /* cl2=FFF? pack below */
        /* pack FAT12 properly */
        {
            uint16_t vals[5] = {0xF00 | 0xF9, 0xFFF, 0xFFF, 0xFFF,
                                0xFFF};
            memset(fat, 0, 1536);
            for (int cl = 0; cl < 5; cl++) {
                size_t off = cl + cl / 2;
                uint16_t w = (uint16_t)(fat[off] |
                                        (fat[off + 1] << 8));
                if (cl & 1)
                    w = (uint16_t)((w & 0x000F) | (vals[cl] << 4));
                else
                    w = (uint16_t)((w & 0xF000) | (vals[cl] & 0xFFF));
                fat[off] = w & 0xFF;
                fat[off + 1] = w >> 8;
            }
            memcpy(img + 512 + 1536, fat, 1536);
        }
        uint8_t *root = img + 3584;
        uint8_t *data = img + 7168;
        /* root: GAMES dir cl2, WINGALF.DAT cl4 */
        sl_bytes_init(&comp2);
        szdd_compress_literals((const uint8_t *)msg,
                               sizeof msg - 1, &comp2);
        memcpy(root, "GAMES      ", 11);
        root[11] = 0x10; root[26] = 2;
        memcpy(root + 32, "WINGALF DAT", 11);
        root[32 + 11] = 0x20; root[32 + 26] = 4;
        root[32 + 28] = comp2.size & 0xFF;
        /* GAMES dir at cluster2 */
        memcpy(data, "BREMSBIZLIF", 11);
        data[11] = 0x20; data[26] = 3; data[28] = 5;
        memcpy(data + 2 * BPS, "LIFDA", 5);       /* cluster3 */
        memcpy(data + 4 * BPS, comp2.data, comp2.size); /* cl4 */
        if (mkdtemp(dir)) {
            SlString path;
            sl_string_init(&path);
            sl_string_assign(&path, dir);
            sl_string_append(&path, "/disk1.img");
            CHECK(sl_write_file(sl_string_cstr(&path), img,
                                sizeof img),
                  "write fat image");
            sl_string_init(&error);
            CHECK(sl_fat_mount(dir, &error),
                  "fat mount dir: %s", sl_string_cstr(&error));
            sl_bytes_init(&back);
            CHECK(sl_read_file("sliso:/GAMES/BREMSBIZ.LIF", &back) &&
                      back.size == 5 &&
                      memcmp(back.data, "LIFDA", 5) == 0,
                  "fat read lif");
            CHECK(sl_read_file("sliso:/WINGALF.DAT", &back) &&
                      back.size == sizeof msg - 1 &&
                      memcmp(back.data, msg, back.size) == 0,
                  "fat+szdd read wingalf");
            SlString froot;
            sl_string_init(&froot);
            CHECK(sl_find_game_root("sliso:/", &froot),
                  "find root in floppy");
            sl_string_free(&froot);
            sl_iso_unmount();
            /* malformed fat */
            sl_write_file(sl_string_cstr(&path), "junk", 4);
            CHECK(!sl_fat_mount(sl_string_cstr(&path), &error),
                  "malformed fat rejected");
            sl_remove(sl_string_cstr(&path));
            rmdir(dir);
            sl_string_free(&path);
            sl_string_free(&error);
            sl_bytes_free(&back);
        }
        sl_bytes_free(&comp2);
    }
#endif

    sl_bytes_free(&comp);
    sl_bytes_free(&plain);
    printf("session22_szdd_test: %d checks, %d failures\n", g_checks,
           g_failures);
    return g_failures ? 1 : 0;
}
