/* Session 47: regression tests for the session-46 static
 * analysis true positives (notes/session46_static_analysis.md).
 *
 * Covered here:
 *  - item 1: checked container size arithmetic (sl_size_add /
 *    sl_size_mul abort via sl_oom on overflow instead of
 *    wrapping; normal and boundary values unchanged);
 *  - item 2: sl_atoi_clamped (atoi overflow was UB on crafted
 *    WinHelp .cnt / help-macro values);
 *  - item 3: shim lstrcpy/lstrcat/wvsprintf bounded at the
 *    Win16 segment limit (65535 chars + NUL, truncating);
 *  - cert-err33 spot-fix: Win16_WriteProfileString reports a
 *    profile-save write failure instead of silently succeeding;
 *  - optional tile_set NULL guards.
 * Item 4 (genome gauge index guard) is a static function with
 * no out-of-range caller path to drive; it is covered by code
 * inspection plus the existing genome/lab tests, not here.
 */
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_compat.h"
#include "c_util.h"
#include "shim/win16_shim.h"
#include "tile_set.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...) do { ++g_checks; if (!(cond)) { \
    ++g_failures; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

/* --- item 1: overflow aborts, boundary values do not --- */
static jmp_buf g_abort_jmp;
static void on_abort(int sig) {
    (void)sig;
    longjmp(g_abort_jmp, 1);
}
/* Returns true iff fn(a, b) aborted via sl_oom. */
static bool aborts(size_t (*fn)(size_t, size_t), size_t a, size_t b) {
    void (*old)(int) = signal(SIGABRT, on_abort);
    if (setjmp(g_abort_jmp) == 0) {
        volatile size_t sink = fn(a, b);
        (void)sink;
        signal(SIGABRT, old);
        return false;
    }
    signal(SIGABRT, old);
    return true;
}

static int call_wvsprintf(char *buf, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    const int n = wvsprintf(buf, fmt, args);
    va_end(args);
    return n;
}

int main(void) {
    /* Item 1: checked arithmetic. */
    CHECK(sl_size_add(2, 3) == 5, "add normal");
    CHECK(sl_size_add(SIZE_MAX, 0) == SIZE_MAX, "add boundary");
    CHECK(sl_size_mul(6, 7) == 42, "mul normal");
    CHECK(sl_size_mul(0, SIZE_MAX) == 0, "mul zero");
    CHECK(sl_size_mul(SIZE_MAX / 2, 2) == SIZE_MAX - 1,
          "mul boundary");
    CHECK(aborts(sl_size_add, SIZE_MAX, 1), "add overflow aborts");
    CHECK(aborts(sl_size_add, SIZE_MAX - 4, 5),
          "add near-overflow aborts");
    CHECK(aborts(sl_size_mul, SIZE_MAX / 2 + 1, 2),
          "mul overflow aborts");
    CHECK(aborts(sl_size_mul, SIZE_MAX, SIZE_MAX),
          "mul huge aborts");
    /* Containers still grow normally through the checked path. */
    {
        SlBytes b;
        sl_bytes_init(&b);
        const char chunk[100] = {0};
        for (int i = 0; i < 50; ++i)
            sl_bytes_append(&b, chunk, sizeof chunk);
        CHECK(b.size == 5000 && b.cap >= b.size,
              "bytes append growth %zu/%zu", b.size, b.cap);
        sl_bytes_resize(&b, 9000);
        CHECK(b.size == 9000 && b.data[8999] == 0,
              "bytes resize zero-fill");
        sl_bytes_free(&b);
        SlString s;
        sl_string_init(&s);
        for (int i = 0; i < 200; ++i) sl_string_append(&s, "abcd");
        CHECK(s.size == 800 && strlen(sl_string_cstr(&s)) == 800,
              "string append growth %zu", s.size);
        sl_string_free(&s);
    }

    /* Item 2: clamped atoi. */
    CHECK(sl_atoi_clamped("42") == 42, "atoi normal");
    CHECK(sl_atoi_clamped("  -17xyz") == -17, "atoi space/sign/junk");
    CHECK(sl_atoi_clamped("+8") == 8, "atoi plus");
    CHECK(sl_atoi_clamped("") == 0, "atoi empty");
    CHECK(sl_atoi_clamped("abc") == 0, "atoi no digits");
    CHECK(sl_atoi_clamped(NULL) == 0, "atoi NULL");
    CHECK(sl_atoi_clamped("2147483647") == 2147483647, "atoi INT_MAX");
    CHECK(sl_atoi_clamped("2147483648") == 2147483647,
          "atoi clamp above INT_MAX");
    CHECK(sl_atoi_clamped("99999999999999999999999999") == 2147483647,
          "atoi clamp huge");
    CHECK(sl_atoi_clamped("-2147483648") == -2147483647 - 1,
          "atoi INT_MIN");
    CHECK(sl_atoi_clamped("-99999999999999999999999999") ==
              -2147483647 - 1,
          "atoi clamp huge negative");

    /* Item 3: shim string bounds at 65535 + NUL. */
    {
        const size_t big = 70000;
        char *src = (char *)malloc(big + 1);
        char *dst = (char *)malloc(big + 1);
        CHECK(src && dst, "alloc shim test buffers");
        if (src && dst) {
            memset(src, 'a', big);
            src[big] = '\0';
            lstrcpy(dst, src);
            CHECK(strlen(dst) == 65535 && dst[65535] == '\0',
                  "lstrcpy truncates at segment limit (%zu)",
                  strlen(dst));
            /* Fill to 65530, then cat: only 5 chars fit. */
            memset(dst, 'b', 65530);
            dst[65530] = '\0';
            lstrcat(dst, "0123456789");
            CHECK(strlen(dst) == 65535 &&
                      strcmp(dst + 65530, "01234") == 0,
                  "lstrcat truncates at segment limit (%zu)",
                  strlen(dst));
            /* Short strings are untouched. */
            lstrcpy(dst, "xy");
            lstrcat(dst, "z");
            CHECK(strcmp(dst, "xyz") == 0, "shim short strings");
            /* wvsprintf truncates, returns would-be length. */
            const int n = call_wvsprintf(dst, "%s", src);
            CHECK(strlen(dst) == 65535 && n == (int)big,
                  "wvsprintf truncates (%zu, ret %d)",
                  strlen(dst), n);
            const int m = call_wvsprintf(dst, "n=%d", 7);
            CHECK(strcmp(dst, "n=7") == 0 && m == 3,
                  "wvsprintf short");
        }
        free(src);
        free(dst);
    }

    /* cert-err33 spot-fix: profile save failure is reported. */
    {
        shim_set_profile_path(
            "session47_no_such_dir/profile.ini");
        CHECK(!Win16_WriteProfileString("SimLife", "Speed", "3"),
              "profile save to missing dir fails");
        shim_set_profile_path("session47_profile_test.ini");
        CHECK(Win16_WriteProfileString("SimLife", "Speed", "3"),
              "profile save to writable path succeeds");
        CHECK(Win16_GetProfileInt("SimLife", "Speed", 7) == 3,
              "profile value round-trips");
        remove("session47_profile_test.ini");
        shim_set_profile_path("");
        CHECK(Win16_WriteProfileString("SimLife", "Speed", "4"),
              "in-memory profile (no path) succeeds");
    }

    /* Tile NULL guards: no crash, no write. */
    {
        TileImage img;
        uint8_t packed[TILE_SET_TILE_BYTES];
        memset(&img, 0x5a, sizeof img);
        memset(packed, 0xa5, sizeof packed);
        tile_image_unpack(NULL, &img);
        tile_image_unpack(packed, NULL);
        tile_image_pack(NULL, packed);
        tile_image_pack(&img, NULL);
        CHECK(img.pixels[0] == 0x5a && packed[0] == 0xa5,
              "tile NULL guards write nothing");
    }

    printf("session47_static_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
