/* Session 44: census controls driven end-to-end (live clicks
 * via --click/--press/--release/--move) found three popup /
 * chart defects, pinned here:
 *  1. Menu popups anchored near the right/bottom edge drew
 *     clipped off-surface; hit rects were unclamped.
 *  2. Menu hover overwrote popup->sel, so hovering outside
 *     then releasing outside stored sel 0 verbatim (gene
 *     byte) instead of cancelling with sel preserved.
 *  3. All Deaths chart bars painted over group-5 labels;
 *     the original redraws group 5 after the chart.
 * Species-popup rect alignment (window-18/46 rects, surface
 * coords) is covered live; the rect math is pinned via the
 * begin/clamp behaviour below. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "test_compat.h"
#include "census_graph.h"
#include "main_loop.h"

static int g_checks, g_failures;
#define CHECK(c, ...) do { ++g_checks; if (!(c)) { ++g_failures; \
    printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); \
    printf("\n"); } } while (0)

static uint8_t px(const Framebuffer *fb, int x, int y) {
    return fb->pixels.data[(size_t)y * (size_t)fb->width + (size_t)x];
}

static void test_menu_clamp(void) {
    CensusPopupState pop;
    CensusPopupState_init(&pop);
    census_popup_menu_begin(&pop, 0x2b, 27, 14);
    pop.anchor_rect = RectI_make(466, 246, 484, 258);
    pop.has_anchor_rect = true;
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 498, 8);
    PanelStats stats;
    PanelStats_init(&stats);
    CHECK(draw_census_menu_popup(&fb, NULL, &pop, 0, &stats) == 26,
          "26 items drawn");
    CHECK(pop.rect.left >= 0 && pop.rect.right < 640,
          "menu inside horizontally %d..%d", pop.rect.left,
          pop.rect.right);
    CHECK(pop.rect.top >= 0 && pop.rect.bottom < 498,
          "menu inside vertically %d..%d", pop.rect.top,
          pop.rect.bottom);
    /* Drawn item = clicked item at both ends of the list. */
    RectI first = census_popup_menu_item_rect(&pop, 1);
    RectI last = census_popup_menu_item_rect(&pop, 26);
    CHECK(census_popup_menu_hit(&pop, first.left + 5,
                                first.top + 5) == 1,
          "first item hit");
    CHECK(census_popup_menu_hit(&pop, last.left + 5,
                                last.top + 5) == 26,
          "last item hit");
    CHECK(census_popup_menu_hit(&pop, first.left + 5,
                                first.top - 5) == 0,
          "above menu cancels");
    Framebuffer_free(&fb);
}

static void test_hover_preserves_sel(void) {
    SimState sim;
    SimState_init(&sim);
    MainLoop loop;
    MainLoop_init(&loop, &sim, NULL, NULL);
    CensusPopupState *pop = &loop.panel.census_state.popup;
    census_popup_menu_begin(pop, 0x2b, 27, 14);
    pop->rect = RectI_make(466, 172, 609, 497);
    /* Hover inside: highlight only, sel untouched. */
    CHECK(MainLoop_on_mouse_move(&loop, 520, 180), "hover handled");
    CHECK(pop->hover_choice == 1, "hover item1 got %d",
          pop->hover_choice);
    CHECK(pop->sel == 14, "sel preserved on hover got %d", pop->sel);
    /* Hover outside, then release outside: cancel, sel kept
     * (pre-fix hover wrote sel=0 and resume stored it). */
    CHECK(MainLoop_on_mouse_move(&loop, 520, 150), "hover out");
    CHECK(pop->hover_choice == 0 && pop->sel == 14,
          "sel preserved hover-out sel=%d", pop->sel);
    census_popup_choose(pop, census_popup_menu_hit(pop, 520, 150));
    CHECK(pop->cancelled && pop->sel == 14,
          "cancel keeps sel got %d", pop->sel);
    MainLoop_free(&loop);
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

static void test_group5_redraw(void) {
    WindowDef w;
    make_window(&w, 24);
    set_rect(&w, 0x00, 0, 0, 399, 339);
    w.objects.data[0].type = 0;
    set_rect(&w, 0x0a, 80, 80, 230, 273);   /* front axis */
    set_rect(&w, 0x0b, 114, 63, 264, 256);  /* back axis */
    /* Group-5 label object (0x1813-like) sitting where the
     * back-group (g=0, colour 0) bottom bar will paint:
     * bar left=80+4*8=112, bottom=273-15=258, len=150. */
    ObjectDef *label = &w.objects.data[0x13];
    label->group = 5;
    label->type = 2; /* rect fill */
    set_rect(&w, 0x13, 200, 245, 249, 260);
    uint8_t tail[3] = {9, 9, 0}; /* colour index 9 */
    sl_bytes_append(&label->tail, tail, sizeof tail);
    CensusOverlayData data;
    CensusOverlayData_init(&data);
    data.mortality_grid.mortality_chart = true;
    data.mortality_grid.cause[0][0] = 10; /* full-length bar */
    Framebuffer fb;
    Framebuffer_init(&fb, 400, 340, 8);
    DrawContext ctx;
    DrawContext_init(&ctx);
    DrawStats ds;
    DrawStats_init(&ds);
    PanelStats stats;
    PanelStats_init(&stats);
    draw_census_overlay_window(&fb, &ctx, &w, 0, 0,
                               CensusWindow_Mortality, &data, &ds,
                               &stats, NULL);
    /* WinColors default: colour index 9 bg is palette 9-ish;
     * the bar fill is colour 0.  Label area must not be the
     * bar colour after the group-5 redraw. */
    const ColorEntry c9 = WinColors_get(&ctx.colors, 9);
    CHECK(px(&fb, 220, 252) == c9.bg,
          "group5 label restored over bar got %d want %d",
          px(&fb, 220, 252), c9.bg);
    /* Invisible group-5 objects are not redrawn. */
    DrawOptions_set_visible_override(&ctx.options, 0x1813, false);
    Framebuffer_fill_rect(&fb, 0, 0, 400, 340, 8);
    draw_census_overlay_window(&fb, &ctx, &w, 0, 0,
                               CensusWindow_Mortality, &data, &ds,
                               &stats, NULL);
    CHECK(px(&fb, 220, 252) != c9.bg,
          "invisible group5 not redrawn got %d", px(&fb, 220, 252));
    DrawStats_free(&ds);
    DrawContext_free(&ctx);
    Framebuffer_free(&fb);
    WindowDef_free(&w);
}

static void test_species_popup_clamp(void) {
    /* Authored window-18 rects at a bottom-right anchor:
     * begin clamps the whole grid assembly on screen and
     * keeps All buttons below the grids. */
    CensusPopupState pop;
    RectI animal = RectI_make(502, 366, 574, 511);
    RectI plant = RectI_make(575, 366, 647, 511);
    RectI all_a = RectI_make(502, 512, 576, 527);
    RectI all_p = RectI_make(576, 512, 648, 527);
    census_popup_species_begin(&pop, true, 500, 364, &animal,
                               &plant, &all_a, &all_p, 640, 480,
                               1, true, true);
    CHECK(pop.plant_rect.right < 640, "plant grid clamped %d",
          pop.plant_rect.right);
    CHECK(pop.all_animal_rect.bottom < 480, "all row clamped %d",
          pop.all_animal_rect.bottom);
    CHECK(pop.all_animal_rect.top > pop.animal_rect.bottom,
          "all buttons below grids");
    CHECK(pop.animal_rect.right - pop.animal_rect.left == 72,
          "grid width preserved");
}

int main(void) {
    test_menu_clamp();
    test_hover_preserves_sel();
    test_group5_redraw();
    test_species_popup_clamp();
    printf("session44: %d checks, %d failures\n", g_checks,
           g_failures);
    return g_failures ? 1 : 0;
}
