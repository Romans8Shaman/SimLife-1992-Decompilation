/* Session 54: Evaluation draw helper 10:0xef70 lifted, and
 * the Census Graphs numeric axis label order.
 *
 * 10:0xef70 [V]: text block = object 0x1513 rect, font 2,
 * fore colour 4, four 12px lines (score value + trend arrow
 * picture 0x1cc2/0x1cc1 right-aligned, rating title, status
 * text, hint in colour 13 or blanked).  Rating helper
 * 10:0xf2c6 [V]: thresholds 500/2000/20000/80000/200000/
 * 400000; change >= 1 -> ptr15-21, <= -3 -> ptr1-7,
 * -2..0 -> ptr8-14.  _DrawLabels 10:0x0d42 [V]: numeric
 * axis objects 142c=0, 142e..1431 = max*{2,4,6,8}/10,
 * 142d=max (main.c previously fed a scrambled order). */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "test_compat.h"
#include "census_graph.h"
#include "ui_draw.h"

static int g_checks, g_failures;
#define CHECK(c, ...) do { ++g_checks; if (!(c)) { ++g_failures; \
    printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); \
    printf("\n"); } } while (0)

static void test_rating_boundaries(void) {
    static const uint32_t th[6] = {500, 2000, 20000,
                                   80000, 200000, 400000};
    for (int band = 0; band < 7; ++band) {
        const uint32_t score =
            band == 0 ? 0 : th[band - 1];
        CHECK(census_evaluation_rating_ptr(score, 1) == 15 + band,
              "rising band %d", band);
        CHECK(census_evaluation_rating_ptr(score, -3) == 1 + band,
              "falling band %d", band);
        CHECK(census_evaluation_rating_ptr(score, -2) == 8 + band,
              "flat band %d", band);
        CHECK(census_evaluation_rating_ptr(score, 0) == 8 + band,
              "zero band %d", band);
        if (band < 6)
            CHECK(census_evaluation_rating_ptr(th[band] - 1, 1) ==
                      15 + band,
                  "below threshold %d", band);
    }
    /* The two session-30 errors, pinned explicitly. */
    CHECK(census_evaluation_rating_ptr(79999, 0) == 11,
          "80000 threshold, below");
    CHECK(census_evaluation_rating_ptr(80000, 0) == 12,
          "80000 threshold, at");
    CHECK(census_evaluation_rating_ptr(0, -3) == 1,
          "falling starts at -3");
    CHECK(census_evaluation_rating_ptr(0, -2) == 8,
          "flat includes -2");
}

static void test_arrow(void) {
    CHECK(census_evaluation_arrow_pic(100) == 0x1cc2, "arrow up");
    CHECK(census_evaluation_arrow_pic(1) == 0x1cc2, "arrow up at 1");
    CHECK(census_evaluation_arrow_pic(0) == 0, "arrow none at 0");
    CHECK(census_evaluation_arrow_pic(-2) == 0, "arrow none at -2");
    CHECK(census_evaluation_arrow_pic(-3) == 0x1cc1,
          "arrow down at -3");
    CHECK(census_evaluation_arrow_pic(-100) == 0x1cc1, "arrow down");
}

static void test_axis_order(void) {
    static const int want[6] = {0x142c, 0x142e, 0x142f,
                                0x1430, 0x1431, 0x142d};
    for (int i = 0; i < 6; ++i)
        CHECK(census_graph_numeric_label_object(i) == want[i],
              "axis object %d", i);
}

static uint8_t px(const Framebuffer *fb, int x, int y) {
    uint8_t v = 0xff;
    Framebuffer_get_pixel(fb, x, y, &v);
    return v;
}

static int count_color(const Framebuffer *fb, int l, int t, int r,
                       int b, uint8_t color) {
    int n = 0;
    for (int y = t; y <= b; ++y)
        for (int x = l; x <= r; ++x)
            if (px(fb, x, y) == color) ++n;
    return n;
}

static void test_overlay_geometry(void) {
    WindowDef w;
    WindowDef_init(&w);
    w.index = 21; /* Evaluation */
    for (int i = 0; i < 0x14; ++i) {
        ObjectDef o;
        ObjectDef_init(&o);
        o.index = i;
        o.type = 1;
        o.flags24 = kFlagVisible;
        o.client_rect[0] = 0;
        o.client_rect[1] = 0;
        o.client_rect[2] = 1;
        o.client_rect[3] = 1;
        o.rect_resolved = true;
        SL_VEC_PUSH(w.objects, o);
    }
    int16_t *r = w.objects.data[0x13].client_rect;
    r[0] = 10; r[1] = 10; r[2] = 210; r[3] = 58;
    DrawContext ctx;
    DrawContext_init(&ctx);
    CensusEvaluationData data;
    CensusEvaluationData_init(&data);
    data.score = 1758;
    data.percent_change = 1;
    data.score_label = "Score:";
    data.rating_label = "Rating:";
    data.status_label = "Status:";
    data.rating_title = "Title";
    data.status_text = "Phrase";
    data.hint = "Hint text";
    Framebuffer fb;
    Framebuffer_init(&fb, 300, 120, 9);
    draw_census_evaluation_overlay(&fb, &ctx, &w, 0, 0, &data,
                                   NULL);
    /* Whole 0x1513 rect cleared to colour 8 (no stale 9). */
    CHECK(count_color(&fb, 10, 10, 210, 58, 9) == 0,
          "text rect fully cleared");
    /* No invented diversity bars (colours 1/2) anywhere. */
    CHECK(count_color(&fb, 10, 10, 210, 58, 1) == 0, "no bar 1");
    CHECK(count_color(&fb, 10, 10, 210, 58, 2) == 0, "no bar 2");
    /* Fore-colour-4 text on each of the first three lines. */
    for (int line = 0; line < 3; ++line)
        CHECK(count_color(&fb, 10, 10 + line * 12, 210,
                          21 + line * 12, 4) > 0,
              "line %d has colour-4 text", line);
    /* Hint line in colour 13. */
    CHECK(count_color(&fb, 10, 46, 210, 57, 13) > 0,
          "hint drawn in colour 13");
    Framebuffer_free(&fb);

    /* No life: hint NULL blanks the fourth line. */
    data.hint = NULL;
    data.status_text = "No life";
    Framebuffer_init(&fb, 300, 120, 9);
    draw_census_evaluation_overlay(&fb, &ctx, &w, 0, 0, &data,
                                   NULL);
    CHECK(count_color(&fb, 10, 46, 210, 57, 13) == 0,
          "hint line blanked without life");
    CHECK(count_color(&fb, 10, 46, 210, 57, 9) == 0,
          "hint line cleared without life");
    Framebuffer_free(&fb);
    DrawContext_free(&ctx);
    WindowDef_free(&w);
}

int main(void) {
    test_rating_boundaries();
    test_arrow();
    test_axis_order();
    test_overlay_geometry();
    printf("session54: %d checks, %d failures\n", g_checks,
           g_failures);
    return g_failures ? 1 : 0;
}
