/* Session 42: Attractor (Population Interaction) lift.
 * Fill 10:0xc590, scale 10:0xc3e8, polyline 10:0xcd56,
 * draw 10:0xc6f4 (see census_graph.h).  Pins ring order
 * (oldest first, pre-increment wrap), daily/yearly ring
 * choice, axis-label bands, colour sequence, tile choice,
 * absent-species zeroing, and polyline pixel geometry. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "test_compat.h"
#include "census_graph.h"

static int g_checks, g_failures;
#define CHECK(c, ...) do { ++g_checks; if (!(c)) { ++g_failures; \
    printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); \
    printf("\n"); } } while (0)

static uint8_t px(const Framebuffer *fb, int x, int y) {
    return fb->pixels.data[(size_t)y * (size_t)fb->width +
                           (size_t)x];
}

static void put16(uint8_t *p, size_t off, uint16_t v) {
    p[off] = (uint8_t)v;
    p[off + 1] = (uint8_t)(v >> 8);
}

static void test_labels_and_colors(void) {
    CHECK(census_attractor_axis_label(0) == 0, "label 0");
    CHECK(census_attractor_axis_label(1) == 2, "label 1");
    CHECK(census_attractor_axis_label(14) == 15, "label 14");
    CHECK(census_attractor_axis_label(15) == 16, "label 15");
    CHECK(census_attractor_axis_label(100) == 110, "label 100");
    CHECK(census_attractor_axis_label(101) == 111, "label 101");
    static const int kWant[10] = {3, 7, 0, 2, 10,
                                  11, 9, 1, 13, 5};
    for (int i = 0; i < 10; ++i)
        CHECK(census_attractor_point_color(i * 5) == kWant[i],
              "color %d", i * 5);
    CHECK(census_attractor_point_color(1) == -1, "color 1 none");
    CHECK(census_attractor_point_color(50) == -1, "color 50");
    CHECK(census_attractor_point_color(-5) == -1, "color -5");
}

static void test_producer(void) {
    static uint8_t zoo0[0x400], zoo1[0x400], leaf0[0x400];
    memset(zoo0, 0, sizeof zoo0);
    memset(zoo1, 0, sizeof zoo1);
    memset(leaf0, 0, sizeof leaf0);
    /* Species bytes + animal marker word. */
    zoo0[0x3e8] = 0;
    zoo1[0x3e8] = 1;
    leaf0[0x3e8] = 2;
    put16(zoo0, 0x28, 1);
    put16(zoo1, 0x28, 1);
    /* Daily rings: value = slot index; counters at 49 / 0. */
    for (int i = 0; i < 50; ++i) {
        put16(zoo0, 0x2b4 + (size_t)i * 2, (uint16_t)i);
        put16(zoo1, 0x2b4 + (size_t)i * 2, (uint16_t)(100 - i));
        put16(leaf0, 0x2b4 + (size_t)i * 2, (uint16_t)(i * 2));
        put16(zoo0, 0x188 + (size_t)i * 2, (uint16_t)(i + 7));
        put16(zoo1, 0x188 + (size_t)i * 2, (uint16_t)(i + 9));
    }
    zoo0[0x3e1] = 49; /* daily counter: oldest is slot 0 */
    zoo1[0x3e1] = 0;  /* oldest is slot 1 */
    leaf0[0x3e1] = 49;
    zoo0[0x3e0] = 10; /* yearly counter */
    zoo1[0x3e0] = 10;

    SimState st;
    SimState_init(&st);
    st.gAttractDaysDown = 1;
    CensusLiveInput in;
    CensusLiveInput_init(&in);
    in.state = &st;
    in.zoo[0] = zoo0;
    in.zoo[1] = zoo1;
    in.leaf[0] = leaf0;

    CensusAttractorData d;
    int tx = -1, ty = -1;
    CHECK(census_live_attractor(&in, false, 0, 1, &d, &tx, &ty),
          "producer ok");
    CHECK(d.valid, "valid");
    CHECK(d.x[0] == 0 && d.x[1] == 1 && d.x[49] == 49,
          "x oldest-first %lu %lu %lu", (unsigned long)d.x[0],
          (unsigned long)d.x[1], (unsigned long)d.x[49]);
    CHECK(d.y[0] == 99 && d.y[49] == 100, "y wrap %lu %lu",
          (unsigned long)d.y[0], (unsigned long)d.y[49]);
    CHECK(d.x_label == 53, "x label 49*11/10=53, got %lu",
          (unsigned long)d.x_label);
    CHECK(d.y_label == 110, "y label %lu",
          (unsigned long)d.y_label);
    CHECK(tx == census_species_tile_id(true, 0), "tile x animal");
    CHECK(ty == census_species_tile_id(true, 1), "tile y animal");

    /* Yearly rings when Days is up. */
    st.gAttractDaysDown = 0;
    census_live_attractor(&in, false, 0, 1, &d, NULL, NULL);
    CHECK(d.x[0] == 18 && d.x[49] == 17, "yearly x %lu %lu",
          (unsigned long)d.x[0], (unsigned long)d.x[49]);
    CHECK(d.y[0] == 20, "yearly y %lu", (unsigned long)d.y[0]);

    /* Plant X: leaf proto, plant tile (proto+0x28 zero). */
    st.gAttractDaysDown = 1;
    census_live_attractor(&in, true, 0, 1, &d, &tx, &ty);
    CHECK(tx == census_species_tile_id(false, 2), "tile x plant");
    CHECK(d.x[49] == 98, "plant x newest %lu",
          (unsigned long)d.x[49]);

    /* Absent species: zeroed, invalid, empty tiles. */
    census_live_attractor(&in, true, 5, 1, &d, &tx, &ty);
    CHECK(!d.valid && d.x_label == 0 && d.y_label == 0,
          "absent x zeroed");
    CHECK(tx == 6 && ty == census_species_tile_id(true, 1),
          "absent plant x empty tile");
    census_live_attractor(&in, false, -1, -1, &d, &tx, &ty);
    CHECK(!d.valid && tx == 5 && ty == 5, "absent both tiles");
    CHECK(!census_live_attractor(NULL, false, 0, 1, &d, NULL,
                                 NULL),
          "null input");
}

static void test_draw(void) {
    WindowDef w;
    WindowDef_init(&w);
    w.index = 23;
    for (int i = 0; i < 0x15; ++i) {
        ObjectDef o;
        ObjectDef_init(&o);
        o.index = i;
        o.type = 1;
        o.flags24 = (uint8_t)(kFlagVisible | kFlagSelectable);
        o.rect_resolved = true;
        SL_VEC_PUSH(w.objects, o);
    }
    /* Graph object 0x1703: 102x102 at (10,10); tiles clear of
     * it.  Extent 100 each axis. */
    ObjectDef *g = &w.objects.data[0x03];
    g->client_rect[0] = 10;
    g->client_rect[1] = 10;
    g->client_rect[2] = 111;
    g->client_rect[3] = 111;
    ObjectDef *tx = &w.objects.data[0x09];
    tx->client_rect[0] = 200;
    tx->client_rect[1] = 10;
    tx->client_rect[2] = 215;
    tx->client_rect[3] = 25;
    ObjectDef *ty = &w.objects.data[0x0a];
    ty->client_rect[0] = 200;
    ty->client_rect[1] = 40;
    ty->client_rect[2] = 215;
    ty->client_rect[3] = 55;

    Framebuffer fb;
    Framebuffer_init(&fb, 320, 200, 8);
    CensusAttractorData d;
    CensusAttractorData_init(&d);
    d.valid = true;
    d.x_label = 100;
    d.y_label = 100;
    /* Horizontal line at y=50 value: py = 50*100/100 = 50,
     * screen y = 111-1-50 = 60.  x values 0..49 step 2:
     * px = value, screen x = 11 + 2i. */
    for (int i = 0; i < 50; ++i) {
        d.x[i] = (uint32_t)(i * 2);
        d.y[i] = 50;
    }
    PanelStats stats;
    PanelStats_init(&stats);
    CHECK(draw_census_attractor_overlay(&fb, &w, 0, 0, 5, 5, &d,
                                        NULL, &stats) == 50,
          "50 points");
    /* Segment colours: i=1..4 colour 3 (set at 0), segment
     * ending at i=5 colour 7, ending at i=45 colour 5. */
    CHECK(px(&fb, 12, 60) == 3, "seg0 colour %d", px(&fb, 12, 60));
    CHECK(px(&fb, 20, 60) == 7, "seg5 colour %d", px(&fb, 20, 60));
    CHECK(px(&fb, 100, 60) == 5, "seg45 colour %d",
          px(&fb, 100, 60));
    CHECK(px(&fb, 10, 10) == 0, "outline corner");
    CHECK(px(&fb, 11, 11) == 8, "graph background");
    /* Zero data: degenerate line at bottom-left interior. */
    CensusAttractorData_init(&d);
    draw_census_attractor_overlay(&fb, &w, 0, 0, 5, 5, &d, NULL,
                                  &stats);
    CHECK(px(&fb, 11, 110) == 5, "zero point last colour %d",
          px(&fb, 11, 110));
    Framebuffer_free(&fb);
    WindowDef_free(&w);
}

int main(void) {
    test_labels_and_colors();
    test_producer();
    test_draw();
    printf("session42_attractor_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
