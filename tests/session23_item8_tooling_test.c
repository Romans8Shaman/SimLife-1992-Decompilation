/* Session 23 item 8: tooling sweep regressions.
 *  - Locale: the SDL window backend calls setlocale(LC_ALL, ""),
 *    and under tr_TR.UTF-8 glibc toupper('i') == 'i' /
 *    tolower('I') == 'I', so ctype-based case folding broke
 *    ".lif" vs ".LIF", INI section/key matching and menu
 *    mnemonics.  All src case folding is ASCII-only now
 *    (sl_ascii_* in c_util.h); this test pins the helpers for
 *    every byte and the mnemonic under a Turkish locale when
 *    one is installed (skipped, not failed, when it is not).
 *  - Valgrind: GameInputHandler_init never initialised
 *    active_origin_x/y or cursor_surface_w/h, so arrow-key
 *    clamping / hit-test translation read stack garbage when
 *    the setters had not run.  Poison-then-init pins it.
 * Synthetic only; no disc data.  The campaigns themselves
 * (valgrind subset + headless, cppcheck, CodeQL, clang
 * --analyze, 32-bit builds, locale/timezone matrix) are
 * recorded in notes/session23_item8_tooling.md.
 */
#include <locale.h>
#include <stdio.h>
#include <string.h>

#include "c_util.h"
#include "input_handlers.h"
#include "menu_ui.h"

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

static void test_ascii_helpers(void) {
    int c;
    for (c = 0; c < 256; ++c) {
        unsigned char u = (unsigned char)c;
        unsigned char lo = (c >= 'A' && c <= 'Z')
                               ? (unsigned char)(c + 32) : u;
        unsigned char up = (c >= 'a' && c <= 'z')
                               ? (unsigned char)(c - 32) : u;
        CHECK(sl_ascii_tolower(u) == lo, "tolower %d", c);
        CHECK(sl_ascii_toupper(u) == up, "toupper %d", c);
        CHECK(sl_ascii_isalpha(u) ==
                  ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')),
              "isalpha %d", c);
        CHECK(sl_ascii_isdigit(u) == (c >= '0' && c <= '9'),
              "isdigit %d", c);
    }
    CHECK(sl_ascii_ieq("SIMLIFE", "simlife"), "ieq SIMLIFE");
    CHECK(sl_ascii_ieq("BREMSBIZ.LIF", "bremsbiz.lif"), "ieq lif");
    CHECK(!sl_ascii_ieq("SIMLIFE", "SIMLIF"), "ieq length");
    CHECK(!sl_ascii_ieq("I", "\xfd"), "ieq dotless-i byte differs");
}

static void test_mnemonic_under_locale(void) {
    static const char *const turkish[] = {
        "tr_TR.UTF-8", "tr_TR.utf8", "tr_TR", NULL
    };
    const char *got = NULL;
    size_t i;
    /* Whatever the ambient locale, ASCII mnemonics fold ASCII. */
    CHECK(menu_label_mnemonic("&info") == 'I', "mnemonic &info");
    CHECK(menu_label_mnemonic("&File") == 'F', "mnemonic &File");
    for (i = 0; turkish[i]; ++i) {
        got = setlocale(LC_ALL, turkish[i]);
        if (got) break;
    }
    if (!got) {
        printf("note: no Turkish locale installed; "
               "locale-specific checks skipped\n");
        return;
    }
    printf("note: testing under locale %s\n", got);
    CHECK(menu_label_mnemonic("&info") == 'I',
          "mnemonic &info under %s", got);
    CHECK(menu_label_mnemonic("&Info") == 'I',
          "mnemonic &Info under %s", got);
    CHECK(sl_ascii_ieq("SIMLIFE", "simlife"),
          "ieq under %s", got);
    setlocale(LC_ALL, "C");
}

static void test_handler_init_poisoned(void) {
    GameInputHandler handler;
    memset(&handler, 0xa5, sizeof handler);
    GameInputHandler_init(&handler, NULL, NULL);
    CHECK(handler.active_origin_x == 0, "active_origin_x init");
    CHECK(handler.active_origin_y == 0, "active_origin_y init");
    CHECK(handler.cursor_surface_w == 0, "cursor_surface_w init");
    CHECK(handler.cursor_surface_h == 0, "cursor_surface_h init");
    GameInputHandler_set_active_origin(&handler, 7, 9);
    GameInputHandler_set_cursor_surface(&handler, 640, 480);
    GameInputHandler_free(&handler);
    CHECK(handler.active_origin_x == 0, "active_origin_x free");
    CHECK(handler.active_origin_y == 0, "active_origin_y free");
    CHECK(handler.cursor_surface_w == 0, "cursor_surface_w free");
    CHECK(handler.cursor_surface_h == 0, "cursor_surface_h free");
}

int main(void) {
    test_ascii_helpers();
    test_mnemonic_under_locale();
    test_handler_init_poisoned();
    printf("session23_item8_tooling_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
