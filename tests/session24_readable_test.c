/* Session 24: readable-text regressions.
 * the maintainer's real-run screenshot showed the save prompt as grey
 * placeholder bars and black tick boxes.  These checks pin the
 * fix: embedded glyphs are distinct and non-solid, unresolved
 * fonts draw real text, and the modal dialog carries readable
 * title/body/button labels (ink present, no long solid bars). */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "font.h"
#include "main_loop.h"
#include "shim/win16_shim.h"
#include "sim_state.h"
#include "sound.h"
#include "ui_draw.h"
#include "ui_panels.h"

static int checks = 0, failures = 0;
#define CHECK(cond, ...) do { ++checks; if (!(cond)) { ++failures; \
    printf("FAIL %s:%d ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

static int count_color(const Framebuffer *fb, RectI r, uint8_t color) {
    int n = 0;
    for (int y = r.top; y <= r.bottom; ++y)
        for (int x = r.left; x <= r.right; ++x) {
            uint8_t px = 0;
            if (Framebuffer_get_pixel(fb, x, y, &px) && px == color)
                ++n;
        }
    return n;
}
static int max_run(const Framebuffer *fb, RectI r, uint8_t color) {
    int best = 0;
    for (int y = r.top; y <= r.bottom; ++y) {
        int run = 0;
        for (int x = r.left; x <= r.right; ++x) {
            uint8_t px = 0;
            if (Framebuffer_get_pixel(fb, x, y, &px) && px == color) {
                if (++run > best) best = run;
            } else {
                run = 0;
            }
        }
    }
    return best;
}

static void test_glyphs(void) {
    for (int a = 32; a <= 126; ++a) {
        const uint8_t *ga = embedded_glyph_rows((uint8_t)a);
        int ink = 0;
        for (int row = 0; row < 7; ++row)
            for (int col = 0; col < 5; ++col)
                if (ga[row] & (1u << (4 - col))) ++ink;
        if (a == 32) {
            CHECK(ink == 0, "space glyph empty");
        } else {
            CHECK(ink >= 1 && ink <= 25,
                  "glyph %d ink %d not solid/empty", a, ink);
        }
        for (int b = a + 1; b <= 126; ++b) {
            const uint8_t *gb = embedded_glyph_rows((uint8_t)b);
            CHECK(memcmp(ga, gb, 7) != 0, "glyphs %d/%d distinct", a, b);
        }
    }
    /* Mixed case is genuinely distinct (not folded uppercase). */
    CHECK(memcmp(embedded_glyph_rows('A'), embedded_glyph_rows('a'), 7),
          "A/a distinct");
    CHECK(memcmp(embedded_glyph_rows('E'), embedded_glyph_rows('e'), 7),
          "E/e distinct");
}

static void test_fallback_text(void) {
    UiFonts fonts;
    UiFonts_init(&fonts);
    const ResolvedFont f = resolve_font(&fonts, 0);
    CHECK(ResolvedFont_ok(&f) && f.embedded, "empty fonts -> embedded");
    CHECK(f.height == EMBEDDED_FONT_CHAR_HEIGHT, "embedded height");
    UiFonts_free(&fonts);

    Framebuffer fb;
    Framebuffer_init(&fb, 200, 40, 15);
    const int adv = draw_text_clipped(
        &fb, RectI_make(0, 0, 199, 39), 0, 0,
        sl_string_view("Yes No Cancel"), NULL, 0,
        sl_optional_u8_some(15));
    CHECK(adv == 13 * EMBEDDED_FONT_CHAR_WIDTH, "advance %d", adv);
    const int ink = count_color(&fb, RectI_make(0, 0, 199, 39), 0);
    CHECK(ink > 100, "fallback ink %d", ink);
    CHECK(max_run(&fb, RectI_make(0, 0, 199, 39), 0) < 12,
          "no solid bars in fallback text");
    Framebuffer_free(&fb);

    /* Button words render distinctly. */
    static const char *words[] = {"OK", "Yes", "No", "Cancel",
                                  "Abort", "Retry", "Ignore"};
    uint64_t sums[7];
    for (int i = 0; i < 7; ++i) {
        Framebuffer w;
        Framebuffer_init(&w, 80, 16, 7);
        draw_embedded_text(&w, 0, 0, sl_string_view(words[i]), 0,
                           sl_optional_u8_some(7));
        sums[i] = Framebuffer_checksum(&w);
        CHECK(count_color(&w, RectI_make(0, 0, 79, 15), 0) > 10,
              "word %s ink", words[i]);
        Framebuffer_free(&w);
    }
    for (int i = 0; i < 7; ++i)
        for (int j = i + 1; j < 7; ++j)
            CHECK(sums[i] != sums[j], "words %d/%d distinct", i, j);
}

static void check_modal_frame(Framebuffer *fb, const char *what) {
    RectI box, buttons[3];
    const int results[3] = {6, 7, 2};
    const int count =
        modal_dialog_geometry(640, 480, results, 3, &box, buttons);
    CHECK(count == 3, "%s geometry", what);
    /* Caption title ink (white on colour 1). */
    const RectI caption = RectI_make(box.left + 4, box.top + 2,
                                     box.right - 4, box.top + 19);
    CHECK(count_color(fb, caption, 15) > 30, "%s title ink", what);
    /* Body ink, and no placeholder bar (long solid run). */
    const RectI body = RectI_make(box.left + 8, box.top + 30,
                                  box.right - 8, buttons[0].top - 8);
    const int body_ink = count_color(fb, body, 0);
    CHECK(body_ink > 150, "%s body ink %d", what, body_ink);
    CHECK(max_run(fb, body, 0) < 40, "%s body has no bars", what);
    /* Each button label inked and distinct. */
    uint64_t sums[3];
    for (int i = 0; i < 3; ++i) {
        CHECK(count_color(fb, buttons[i], 0) > 25,
              "%s button %d label ink", what, i);
        uint64_t h = 14695981039346656037ull;
        for (int y = buttons[i].top; y <= buttons[i].bottom; ++y)
            for (int x = buttons[i].left; x <= buttons[i].right; ++x) {
                uint8_t px = 0;
                Framebuffer_get_pixel(fb, x, y, &px);
                h = (h ^ px) * 1099511628211ull;
            }
        sums[i] = h;
    }
    CHECK(sums[0] != sums[1] && sums[0] != sums[2] &&
              sums[1] != sums[2],
          "%s button labels distinct", what);
}

static void test_modal(void) {
    const int results[3] = {6, 7, 2};
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 480, 8);
    draw_modal_dialog_ex(&fb, 0x7d7, results, 3, "QUIT",
                         "Do you want to save your game before "
                         "quitting?",
                         NULL, 0, NULL);
    check_modal_frame(&fb, "modal_ex");
    Framebuffer_free(&fb);

    /* Through MainLoop with no draw context (embedded font +
     * authored fallback body): the exact screenshot scenario. */
    SimState sim;
    SimState_init(&sim);
    sim.gMessagesOn = 1;
    NullSink sink;
    NullSink_init(&sink, 22050, 1);
    MainLoop loop;
    MainLoop_init(&loop, &sim, NullSink_as_sink(&sink), NULL);
    CHECK(MainLoop_show_save_prompt(&loop,
                                    MainModalPending_SavePromptQuit),
          "save prompt opens");
    Framebuffer_init(&fb, 640, 480, 8);
    CHECK(MainLoop_draw_modal(&loop, &fb), "save prompt draws");
    check_modal_frame(&fb, "save prompt");
    Framebuffer_free(&fb);
    MainLoop_dismiss_modal(&loop, 2);

    CHECK(MainLoop_show_disaster_dialog(&loop, 0x1f42),
          "disaster opens");
    Framebuffer_init(&fb, 640, 480, 8);
    CHECK(MainLoop_draw_modal(&loop, &fb), "disaster draws");
    {
        RectI box, buttons[3];
        const int ok[3] = {1, 0, 0};
        /* Session 50: disaster boxes are 248px tall so the
         * 180x148 WINGALF picture fits. */
        modal_dialog_geometry_h(640, 480, ok, 1, 248, &box,
                                buttons);
        const RectI body = RectI_make(box.left + 8, box.top + 30,
                                      box.right - 8,
                                      buttons[0].top - 8);
        CHECK(count_color(&fb, body, 0) == 0, "disaster: no body (original)");
        CHECK(count_color(&fb, buttons[0], 0) > 15, "OK label ink");
    }
    Framebuffer_free(&fb);
    MainLoop_dismiss_modal(&loop, 1);
    MainLoop_free(&loop);
    NullSink_free(&sink);
}

static void test_shim_text(void) {
    Win16Surface a, b;
    Win16Surface_init(&a);
    Win16Surface_init(&b);
    /* Surfaces need size; use the dialog-render defaults path:
     * shim_surface_draw_text clips to the surface, so give the
     * surfaces pixels through a resize via TextOut-free means:
     * direct struct fields are public in the shim header. */
    a.width = 120; a.height = 20;
    b.width = 120; b.height = 20;
    for (int i = 0; i < 120 * 20; ++i) {
        SL_VEC_PUSH(a.pixels, 0xffffffffu);
        SL_VEC_PUSH(b.pixels, 0xffffffffu);
    }
    shim_surface_draw_text(&a, 0, 0, "Yes", 3, 0xff000000u, 7, 13);
    shim_surface_draw_text(&b, 0, 0, "yes", 3, 0xff000000u, 7, 13);
    int ink_a = 0, ink_b = 0, diff = 0;
    for (size_t i = 0; i < a.pixels.size && i < b.pixels.size; ++i) {
        const uint32_t pa = a.pixels.data[i];
        const uint32_t pb = b.pixels.data[i];
        if (pa == 0xff000000u) ++ink_a;
        if (pb == 0xff000000u) ++ink_b;
        if (pa != pb) ++diff;
    }
    CHECK(ink_a > 30 && ink_b > 30, "shim ink %d/%d", ink_a, ink_b);
    CHECK(diff > 10, "shim mixed case distinct");
    Win16Surface_free(&a);
    Win16Surface_free(&b);
}

int main(void) {
    test_glyphs();
    test_fallback_text();
    test_modal();
    test_shim_text();
    printf("session24_readable: %d checks, %d failures\n", checks,
           failures);
    return failures ? 1 : 0;
}
