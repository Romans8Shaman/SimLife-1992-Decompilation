/* Session 41: Gene Pool continuous-gene slice graphs.
 * Helper 10:0x9ab4 + marker tail 10:0xc0ac + recompute
 * 10:0x98ac lifted (see census_graph.h / world.h).  Checks
 * pin the colour-table thresholds (cross-checked against
 * the panel's own legend percentages), monochrome bar
 * heights, slice/marker pixel geometry on a synthetic
 * window with the real object rects, the visibility
 * override, and the panel producer on a synthetic world. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "test_compat.h"
#include "census_graph.h"
#include "world.h"

static int g_checks, g_failures;
#define CHECK(c, ...) do { ++g_checks; if (!(c)) { ++g_failures; \
    printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); \
    printf("\n"); } } while (0)

static uint8_t px(const Framebuffer *fb, int x, int y) {
    return fb->pixels.data[(size_t)y * (size_t)fb->width +
                           (size_t)x];
}

static void test_color_and_height(void) {
    /* Legend bands: 0-3 black, 4-7 dark grey(7), 7-13
     * light grey(8), 14-20 olive(3), 21-33 white(15),
     * 34-52 yellow(11), 53-69 red(9), 70-81 dark red(1),
     * 82-87 magenta(13), 88-92 purple(5), 93-96 (4),
     * 97-100 blue(12).  total=3200 -> bin = pct*32. */
    CHECK(census_genepool_slice_color(0, 3200) == 0, "0%%");
    CHECK(census_genepool_slice_color(96, 3200) == 0, "3%%");
    CHECK(census_genepool_slice_color(128, 3200) == 7, "4%%");
    CHECK(census_genepool_slice_color(256, 3200) == 8, "8%%");
    CHECK(census_genepool_slice_color(448, 3200) == 3, "14%%");
    CHECK(census_genepool_slice_color(672, 3200) == 15, "21%%");
    CHECK(census_genepool_slice_color(1088, 3200) == 11, "34%%");
    CHECK(census_genepool_slice_color(1696, 3200) == 9, "53%%");
    CHECK(census_genepool_slice_color(2240, 3200) == 1, "70%%");
    CHECK(census_genepool_slice_color(2624, 3200) == 13, "82%%");
    CHECK(census_genepool_slice_color(2816, 3200) == 5, "88%%");
    CHECK(census_genepool_slice_color(3008, 3200) == 4, "94%%");
    CHECK(census_genepool_slice_color(3104, 3200) == 12, "97%%");
    CHECK(census_genepool_slice_color(3200, 3200) == 12,
          "100%% capped");
    CHECK(census_genepool_bar_height(0, 100, 16) == 0, "h0");
    CHECK(census_genepool_bar_height(1, 1000, 16) == 1,
          "h min 1");
    CHECK(census_genepool_bar_height(50, 100, 16) == 8, "h half");
    CHECK(census_genepool_bar_height(100, 100, 16) == 16,
          "h full");
}

static void make_genepool_window(WindowDef *w) {
    WindowDef_init(w);
    w->index = 22;
    for (int i = 0; i < 0x4c; ++i) {
        ObjectDef o;
        ObjectDef_init(&o);
        o.index = i;
        o.type = 1;
        o.flags24 = (uint8_t)(kFlagVisible | kFlagSelectable);
        o.rect_resolved = true;
        SL_VEC_PUSH(w->objects, o);
    }
    /* Real slice rects: 288,111+20*row .. 417,127+20*row. */
    for (int row = 0; row < 9; ++row) {
        ObjectDef *o = &w->objects.data[0x33 + row];
        o->client_rect[0] = 288;
        o->client_rect[1] = (int16_t)(111 + 20 * row);
        o->client_rect[2] = 417;
        o->client_rect[3] = (int16_t)(127 + 20 * row);
    }
}

static void test_draw(void) {
    WindowDef w;
    make_genepool_window(&w);
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 400, 8);
    CensusGenePoolSlices s;
    CensusGenePoolSlices_init(&s);
    s.color = true;
    s.data_valid = true;
    s.total = 100;
    s.bins[0][0] = 100; /* full slice -> blue 12 */
    s.bins[0][1] = 49;  /* 49% -> yellow 11 */
    PanelStats stats;
    PanelStats_init(&stats);
    CHECK(draw_census_genepool_slices(&fb, &w, 0, 0, &s,
                                      &stats) == 9,
          "9 rows");
    /* Inset left 289, slice i at 289+4i, 4px wide, y
     * 112..125. */
    CHECK(px(&fb, 289, 112) == 12, "slice0 colour %d",
          px(&fb, 289, 112));
    CHECK(px(&fb, 292, 125) == 12, "slice0 4px wide");
    CHECK(px(&fb, 293, 112) == 11, "slice1 colour");
    CHECK(px(&fb, 297, 112) == 0, "empty slice black");
    CHECK(px(&fb, 288, 111) == 0, "outline corner");
    CHECK(px(&fb, 289, 126) == 8, "below slices grey");

    /* Monochrome + marker. */
    Framebuffer_fill_rect(&fb, 0, 0, 640, 400, 8);
    s.color = false;
    s.marker_valid = true;
    s.marker_value[0] = 128; /* x = 288+64+2 = 354 */
    draw_census_genepool_slices(&fb, &w, 0, 0, &s, &stats);
    /* Full bin: black bar 289..291, top 126-16=110. */
    CHECK(px(&fb, 289, 110) == 0, "mono full bar top");
    CHECK(px(&fb, 291, 125) == 0, "mono bar 3px");
    /* 49% bin: height 7, top 119; grey above. */
    CHECK(px(&fb, 293, 119) == 0, "mono half bar top");
    CHECK(px(&fb, 293, 118) == 8, "mono grey above bar");
    /* Column outline colour 7 at x-1. */
    CHECK(px(&fb, 288, 115) == 7, "mono outline %d",
          px(&fb, 288, 115));
    /* Marker line colour 0xd, y 111..126. */
    CHECK(px(&fb, 354, 111) == 0xd, "marker top");
    CHECK(px(&fb, 354, 126) == 0xd, "marker bottom");
    CHECK(px(&fb, 354, 127) != 0xd, "marker ends");
    Framebuffer_free(&fb);
    WindowDef_free(&w);
}

static void test_visibility_override(void) {
    WindowDef w;
    WindowDef_init(&w);
    w.index = 22;
    for (int i = 0; i < 4; ++i) {
        ObjectDef o;
        ObjectDef_init(&o);
        o.index = i;
        o.type = 2; /* fill */
        o.flags24 = kFlagVisible;
        o.client_rect[0] = (int16_t)(i * 20);
        o.client_rect[1] = 0;
        o.client_rect[2] = (int16_t)(i * 20 + 19);
        o.client_rect[3] = 19;
        o.rect_resolved = true;
        SL_VEC_PUSH(w.objects, o);
    }
    DrawContext ctx;
    DrawContext_init(&ctx);
    DrawOptions_set_visible_override(&ctx.options, 0x1602,
                                     false);
    Framebuffer fb;
    Framebuffer_init(&fb, 100, 30, 8);
    DrawStats ds;
    DrawStats_init(&ds);
    draw_window(&fb, &ctx, &w, 0, 0, &ds, NULL);
    CHECK(ds.objects_skipped_invisible >= 1,
          "hidden object skipped");
    DrawStats_free(&ds);
    DrawContext_free(&ctx);
    Framebuffer_free(&fb);
    WindowDef_free(&w);
}

static void test_producer(void) {
    World world;
    World_init(&world);
    SlString error;
    sl_string_init(&error);
    LoadOptions opts;
    LoadOptions_init(&opts);
    CHECK(make_empty_world(32, 64, &world, &error, &opts),
          "synthetic world");
    sl_string_free(&error);
    LoadOptions_free(&opts);
    CHECK(World_create_species(&world, true), "species 0");
    CHECK(World_populate_species(&world, true, 0, 20, 0x18,
                                 10) > 0,
          "populate");
    const uint8_t sel[9] = {14, 15, 17, 18, 19, 1, 5, 8, 11};
    uint16_t bins[9][32];
    uint32_t total = 0, allele_total = 0;
    uint8_t marker[9];
    bool marker_valid = false;
    uint32_t counts[6];
    bool present[6];
    CHECK(World_genepool_panel(&world, true, true, -1, sel, 1,
                               bins, &total, marker,
                               &marker_valid, counts,
                               &allele_total, present),
          "panel all");
    CHECK(total > 0, "total %u", total);
    CHECK(!marker_valid, "no marker in all mode");
    for (int row = 0; row < 9; ++row) {
        uint32_t sum = 0;
        for (int b = 0; b < 32; ++b) sum += bins[row][b];
        CHECK(sum == total, "row %d bins sum %u vs total %u",
              row, sum, total);
    }
    CHECK(allele_total == total, "allele denominator");
    CHECK(World_genepool_panel(&world, true, false, 0, sel, 1,
                               bins, &total, marker,
                               &marker_valid, counts,
                               &allele_total, present),
          "panel single");
    CHECK(marker_valid, "marker in single mode");
    CHECK(total > 0, "single total");
    World_free(&world);
}

int main(void) {
    test_color_and_height();
    test_draw();
    test_visibility_override();
    test_producer();
    printf("session41: %d checks, %d failures\n", g_checks,
           g_failures);
    return g_failures ? 1 : 0;
}
