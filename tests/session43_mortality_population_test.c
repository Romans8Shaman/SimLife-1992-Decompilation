/* Session 43: Mortality/Population lift.  Population helper
 * 10:0x6ba4, mortality grid 10:0x5f74, All Deaths chart
 * 10:0x61e4, recompute 10:0x535a (see census_graph.h).  Pins
 * bar-height minima (population vs mortality differ), cause
 * length minimum, producer selection/rotation/denominator,
 * absent-selected reset, and draw pixel geometry. */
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
    return fb->pixels.data[(size_t)y * (size_t)fb->width + (size_t)x];
}
static void put16(uint8_t *p, size_t off, uint16_t v) {
    p[off] = (uint8_t)v;
    p[off + 1] = (uint8_t)(v >> 8);
}
static void put32(uint8_t *p, size_t off, uint32_t v) {
    put16(p, off, (uint16_t)v);
    put16(p, off + 2, (uint16_t)(v >> 16));
}
static bool fill_tile9(void *ctx, int tile_id, Framebuffer *fb, int x,
                       int y) {
    (void)ctx;
    (void)tile_id;
    Framebuffer_fill_rect(fb, x, y, 16, 16, 9);
    return true;
}

static void test_heights(void) {
    CHECK(census_species_bar_height(0, 100, false) == 0, "pop 0");
    CHECK(census_species_bar_height(1, 1000, false) == 3,
          "pop tiny min3");
    CHECK(census_species_bar_height(1, 1000, true) == 0,
          "mort tiny no bar");
    CHECK(census_species_bar_height(50, 1000, true) == 3,
          "mort 1 raised");
    CHECK(census_species_bar_height(100, 100, false) == 33, "full");
    CHECK(census_species_bar_height(50, 100, true) == 16, "half");
    CHECK(census_species_bar_height(5, 0, false) == 0, "no total");
    CHECK(census_mortality_cause_length(0, 100, 149) == 3,
          "cause zero min3");
    CHECK(census_mortality_cause_length(0, 0, 149) == 3,
          "cause no total min3");
    CHECK(census_mortality_cause_length(50, 100, 149) == 74,
          "cause half");
    CHECK(census_mortality_cause_length(100, 100, 149) == 149,
          "cause full");
}

static uint8_t zoo0[0x400], zoo1[0x400], leaf0[0x400];
static void setup_protos(void) {
    memset(zoo0, 0, sizeof zoo0);
    memset(zoo1, 0, sizeof zoo1);
    memset(leaf0, 0, sizeof leaf0);
    put32(zoo0, 4, 100);
    put32(zoo0, 8, 30);
    put32(zoo1, 4, 10);
    put32(zoo1, 8, 10);
    put32(leaf0, 4, 50);
    put32(leaf0, 8, 20);
    for (int k = 0; k < 32; ++k) {
        put32(zoo0, 0xc6 + (size_t)k * 4, (uint32_t)(k + 1));
        put32(zoo1, 0xc6 + (size_t)k * 4, 100);
        put32(leaf0, 0xc6 + (size_t)k * 4, (uint32_t)(1000 + k));
    }
    /* Cause rows: value row*10+cause (+1000 for leaf). */
    for (int r = 0; r < 5; ++r)
        for (int c = 0; c < 6; ++c) {
            put32(zoo0, 0x4e + ((size_t)r * 6 + c) * 4,
                  (uint32_t)(r * 10 + c));
            put32(leaf0, 0x4e + ((size_t)r * 6 + c) * 4,
                  (uint32_t)(1000 + r * 10 + c));
        }
    put16(zoo0, 0x146, 4); /* start row 0 */
    put16(leaf0, 0x146, 0); /* start row 1 */
}

static void test_producers(void) {
    setup_protos();
    SimState st;
    SimState_init(&st);
    CensusLiveInput in;
    CensusLiveInput_init(&in);
    in.state = &st;
    in.zoo[0] = zoo0;
    in.zoo[1] = zoo1;
    in.leaf[0] = leaf0;

    CensusSpeciesGridData d;
    census_live_population_grid(&in, true, 0, &d);
    CHECK(d.value[0] == 70 && d.value[1] == 0 && d.total[0] == 70,
          "pop animal subtracts seeds %lu %lu",
          (unsigned long)d.value[0], (unsigned long)d.total[0]);
    census_live_population_grid(&in, false, -1, &d);
    CHECK(d.value[0] == 30 && d.total[0] == 30, "pop plant");
    CHECK(census_live_population_label(&in, true, 0) == 70,
          "label selected");
    CHECK(census_live_population_label(&in, true, 1) == 0,
          "label selected zero");
    CHECK(census_live_population_label(&in, true, -1) == 70,
          "label total");
    CHECK(census_live_population_label(&in, true, 9) == 70,
          "label absent total");
    CHECK(census_live_population_label(&in, false, 0) == 30,
          "label plant");

    /* All animals, All Deaths default. */
    st.gMortAllDown = 1;
    st.gMortAnimalDown = 1;
    st.gMortAllDeathsUp = 0;
    census_live_mortality(&in, &d);
    CHECK(d.mortality_chart, "chart default");
    CHECK(d.value[0] == 101 && d.value[31] == 132,
          "eater sums %lu %lu", (unsigned long)d.value[0],
          (unsigned long)d.value[31]);
    /* Denominator: present zoo slots 0,1 only. */
    CHECK(d.total[0] == 101 + 102, "denominator present only %lu",
          (unsigned long)d.total[0]);
    CHECK(d.cause[0][0] == 0 && d.cause[0][5] == 5 &&
              d.cause[4][0] == 40 && d.cause[4][5] == 45,
          "cause rotation word4");
    CHECK(d.selected_species == -1, "all no skip");

    /* Single plant: leaf sums, denominator over present zoo. */
    st.gMortAllDown = 0;
    st.gMortAnimalDown = 0;
    st.gMortSelectedSpecies = 0;
    st.gMortAllDeathsUp = 1;
    census_live_mortality(&in, &d);
    CHECK(!d.mortality_chart, "grid mode");
    CHECK(d.value[0] == 1000 && d.value[1] == 1001, "leaf eater");
    CHECK(d.total[0] == 2001, "leaf denominator %lu",
          (unsigned long)d.total[0]);
    CHECK(d.cause[0][0] == 1010 && d.cause[4][0] == 1000,
          "cause rotation word0 wraps %lu %lu",
          (unsigned long)d.cause[0][0],
          (unsigned long)d.cause[4][0]);
    CHECK(d.selected_species == -1, "plant no skip");

    /* Single animal: skip-bar slot set. */
    st.gMortAnimalDown = 1;
    census_live_mortality(&in, &d);
    CHECK(d.selected_species == 0, "animal skip slot");

    /* Absent selected: reset + zeroed. */
    st.gMortSelectedSpecies = 7;
    census_live_mortality(&in, &d);
    CHECK(st.gMortSelectedSpecies == -1, "absent resets");
    CHECK(d.value[0] == 0 && d.cause[4][0] == 0, "absent zeroed");

    /* Crafted rotation word > 4 starts at row 0. */
    put16(zoo0, 0x146, 9);
    st.gMortAllDown = 1;
    census_live_mortality(&in, &d);
    CHECK(d.cause[0][0] == 0, "word9 start row0 got %lu",
          (unsigned long)d.cause[0][0]);
}

static void make_window(WindowDef *w, int index) {
    WindowDef_init(w);
    w->index = index;
    for (int i = 0; i < 0x21; ++i) {
        ObjectDef o;
        ObjectDef_init(&o);
        o.index = i;
        o.type = 1;
        o.flags24 = (uint8_t)(kFlagVisible | kFlagSelectable);
        o.rect_resolved = true;
        SL_VEC_PUSH(w->objects, o);
    }
}
static void set_rect(WindowDef *w, int i, int l, int t, int r, int b) {
    ObjectDef *o = &w->objects.data[i];
    o->client_rect[0] = (int16_t)l;
    o->client_rect[1] = (int16_t)t;
    o->client_rect[2] = (int16_t)r;
    o->client_rect[3] = (int16_t)b;
}

static void test_draw_population(void) {
    WindowDef w;
    make_window(&w, 25);
    set_rect(&w, 0x06, 18, 37, 312, 281);
    Framebuffer fb;
    Framebuffer_init(&fb, 400, 340, 8);
    PanelTileHook hook;
    PanelTileHook_init(&hook);
    hook.fn = fill_tile9;
    CensusSpeciesGridData d;
    CensusSpeciesGridData_init(&d);
    d.animal_mode = true;
    d.selected_species = 0;
    d.present[0] = true;
    d.value[0] = 100;
    d.total[0] = 100;
    PanelStats stats;
    PanelStats_init(&stats);
    CHECK(draw_census_species_grid_overlay(
              &fb, &w, 0, 0, CensusWindow_Population, &d, &hook,
              &stats) == 32,
          "32 cells");
    /* Tile0 at (42,80), full bar colour 4 rows 48..79. */
    CHECK(px(&fb, 42, 48) == 4, "bar top %d", px(&fb, 42, 48));
    CHECK(px(&fb, 58, 78) == 4, "bar bottom right");
    CHECK(px(&fb, 58, 79) == 0xd, "tile outline over bar bottom");
    CHECK(px(&fb, 41, 47) == 0, "bar outline corner");
    CHECK(px(&fb, 42, 80) == 0xd, "selected inner outline");
    CHECK(px(&fb, 41, 79) == 0xd, "selected outer outline");
    /* Absent species1 tile at (74,80) painted grey. */
    CHECK(px(&fb, 80, 88) == 8, "absent grey %d", px(&fb, 80, 88));
    CHECK(px(&fb, 73, 79) == 0, "absent outline");
    Framebuffer_free(&fb);
    WindowDef_free(&w);
}

static void test_draw_mortality_grid(void) {
    WindowDef w;
    make_window(&w, 24);
    set_rect(&w, 0x0c, 15, 58, 284, 317);
    Framebuffer fb;
    Framebuffer_init(&fb, 400, 340, 8);
    PanelTileHook hook;
    PanelTileHook_init(&hook);
    hook.fn = fill_tile9;
    CensusSpeciesGridData d;
    CensusSpeciesGridData_init(&d);
    d.animal_mode = true;
    d.selected_species = 1;
    d.present[0] = d.present[1] = true;
    d.value[0] = 50;
    d.total[0] = 100;
    d.value[1] = 50;
    d.total[1] = 100;
    PanelStats stats;
    PanelStats_init(&stats);
    CHECK(draw_census_species_grid_overlay(
              &fb, &w, 0, 0, CensusWindow_Mortality, &d, &hook,
              &stats) == 32,
          "32 cells");
    /* Tile0 (36,107), half bar colour 0xb rows 91..106. */
    CHECK(px(&fb, 36, 91) == 0xb, "mort bar top %d", px(&fb, 36, 91));
    CHECK(px(&fb, 36, 80) == 8, "mort bar grey above");
    CHECK(px(&fb, 35, 74) == 0, "mort bar outline");
    /* Selected species1 (65,107): bar skipped entirely. */
    CHECK(px(&fb, 64, 74) == 8, "skip bar %d", px(&fb, 64, 74));
    /* Absent species2 (94,107): empty tile left visible. */
    CHECK(px(&fb, 100, 113) == 9, "absent tile visible %d",
          px(&fb, 100, 113));
    CHECK(px(&fb, 93, 106) == 0, "absent tile outline");
    Framebuffer_free(&fb);
    WindowDef_free(&w);
}

static void test_draw_chart(void) {
    WindowDef w;
    make_window(&w, 24);
    set_rect(&w, 0x0a, 81, 81, 230, 273);
    set_rect(&w, 0x0b, 115, 64, 264, 256);
    set_rect(&w, 0x0c, 15, 58, 284, 317);
    Framebuffer fb;
    Framebuffer_init(&fb, 400, 340, 8);
    CensusSpeciesGridData d;
    CensusSpeciesGridData_init(&d);
    d.mortality_chart = true;
    d.cause[4][0] = 100; /* latest group, cause 0: full length */
    PanelStats stats;
    PanelStats_init(&stats);
    CHECK(draw_census_species_grid_overlay(
              &fb, &w, 0, 0, CensusWindow_Mortality, &d, NULL,
              &stats) == 30,
          "30 cause bars");
    /* Group4 cause0: left81 bottom274 top260 colour1. */
    CHECK(px(&fb, 82, 261) == 1, "latest bar %d", px(&fb, 82, 261));
    CHECK(px(&fb, 229, 267) == 1, "latest bar right fill");
    CHECK(px(&fb, 230, 267) == 0, "latest bar outline right");
    /* Group1 cause5 zero: len3, left105, bottom102, colour7. */
    CHECK(px(&fb, 106, 95) == 7, "zero bar min len %d",
          px(&fb, 106, 95));
    CHECK(px(&fb, 108, 95) == 0, "zero bar outline");
    CHECK(px(&fb, 81, 82) == 0, "front axis");
    Framebuffer_free(&fb);
    WindowDef_free(&w);
}

int main(void) {
    test_heights();
    test_producers();
    test_draw_population();
    test_draw_mortality_grid();
    test_draw_chart();
    printf("session43_mortality_population_test: %d checks, %d "
           "failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
