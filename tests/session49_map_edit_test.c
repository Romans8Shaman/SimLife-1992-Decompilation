/* Session 49: edit-window / map tools + ribbon layers driven
 * end to end.  Regression tests for the defects driving found:
 *  - ribbon/map/edit objects were hit-tested at client_rect
 *    but drawn at window rect + client_rect, so drawn controls
 *    missed by a window origin (20px up on both ribbons);
 *  - both ribbon pairs and both main windows were hit-testable
 *    at once: the hidden edit ribbon shadowed every map layer
 *    column and the Edit/Map window object shadowed the
 *    ribbon;
 *  - the map area (0x102) and species strips (0x324/0x428) are
 *    selectable without a visible bit and were dead clicks;
 *  - re-clicking the selected edit tool did not deselect it,
 *    and the terrain caption columns (0x42e-0x430) were dead;
 *  - readable climate layers tinted through the species
 *    palette with no low-to-high order.
 * Plus: a painted edit survives save + reload. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_compat.h"
#include "input_handlers.h"
#include "lifemap.h"
#include "ui_panels.h"
#include "ui_windows.h"
#include "world.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...) do { ++g_checks; if (!(cond)) { \
    ++g_failures; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

static int g_ui_events = 0, g_last_object = 0;
static int g_apply_tools = 0, g_last_tool = 0, g_last_cx = 0,
           g_last_cy = 0;
static int g_inspects = 0, g_centers = 0;
static void count_ui_event(void *ctx, const UiEvent *ev) {
    (void)ctx;
    ++g_ui_events;
    g_last_object = ev->object_id;
}
static void count_apply_tool(void *ctx, int tool, int cx, int cy,
                             int num) {
    (void)ctx; (void)num;
    ++g_apply_tools;
    g_last_tool = tool; g_last_cx = cx; g_last_cy = cy;
}
static void count_inspect(void *ctx, int cx, int cy, int num) {
    (void)ctx; (void)cx; (void)cy; (void)num;
    ++g_inspects;
}
static void count_center(void *ctx, int cx, int cy) {
    (void)ctx; (void)cx; (void)cy;
    ++g_centers;
}

static void add_obj(GameInputHandler *h, int id, UiWindowKind kind,
                    int l, int t, int r, int b, int group) {
    UiObject u;
    UiObject_init(&u);
    u.id = id;
    u.kind = kind;
    u.rect.left = (int16_t)l;
    u.rect.top = (int16_t)t;
    u.rect.right = (int16_t)r;
    u.rect.bottom = (int16_t)b;
    u.visible = true;
    u.flags24 = kObjVisible | kObjSelectable;
    u.group = group;
    GameInputHandler_add_object(h, &u);
}
static void press(GameInputHandler *h, int x, int y) {
    Win16Msg msg;
    Win16Msg_init(&msg);
    msg.message = kWmLButtonDown;
    Win16InputAction a;
    Win16InputAction_init(&a);
    a.kind = Win16InputActionKind_MouseButton;
    a.message = kWmLButtonDown;
    a.x = x; a.y = y; a.button = 1; a.down = true;
    GameInputHandler_handle(h, &msg, &a);
}

/* Real WINGALF geometry (session-26 ribbon map): map ribbon
 * window rect (0,20), edit ribbon (7,20), edit window (16,123),
 * map window (120,149).  Objects at client rects; clicks at
 * drawn (authoring) coords = window rect + client. */
static void test_drawn_equals_hit(void) {
    SimState sim;
    SimState_init(&sim);
    sim.gBioEditTool = 9999;
    sim.gHillEditOnBool = -1;
    sim.gWaterEditOnBool = -1;
    sim.gBioSelectEditOnBool = -1;
    InputHooks hooks;
    InputHooks_init(&hooks);
    hooks.ui_event.fn = count_ui_event;
    hooks.apply_tool.fn = count_apply_tool;
    hooks.inspect_cell.fn = count_inspect;
    hooks.center_edit.fn = count_center;
    GameInputHandler h;
    GameInputHandler_init(&h, &sim, &hooks);
    GameInputHandler_set_kind_origin(&h, UiWindowKind_Edit, 16, 123);
    GameInputHandler_set_kind_origin(&h, UiWindowKind_Map, 120, 149);
    GameInputHandler_set_kind_origin(&h, UiWindowKind_MapRibbon, 0, 20);
    GameInputHandler_set_kind_origin(&h, UiWindowKind_EditRibbon, 7, 20);
    /* Edit + map window areas (client rects). */
    add_obj(&h, 0x002, UiWindowKind_Edit, 0, -2, 368, 286, 0);
    add_obj(&h, 0x102, UiWindowKind_Map, 0, -1, 512, 255, 0);
    /* Map ribbon: soil layer column + Populate. */
    add_obj(&h, 0x32b, UiWindowKind_MapRibbon, 192, 52, 218, 87, 0);
    add_obj(&h, 0x302, UiWindowKind_MapRibbon, 465, 31, 515, 48, 0);
    /* Edit ribbon: hill+ tool, hill caption column, water tool
     * + its toggle caption, bio tool.  Registered after the map
     * ribbon, as in the real load order. */
    add_obj(&h, 0x413, UiWindowKind_EditRibbon, 360, 52, 375, 87, 4);
    add_obj(&h, 0x430, UiWindowKind_EditRibbon, 335, 52, 361, 87, 0);
    add_obj(&h, 0x416, UiWindowKind_EditRibbon, 448, 52, 474, 78, 4);
    add_obj(&h, 0x409, UiWindowKind_EditRibbon, 448, 78, 474, 88, 0);
    add_obj(&h, 0x415, UiWindowKind_EditRibbon, 419, 52, 445, 78, 4);
    h.edit_view.cols = 64;
    h.edit_view.rows = 32;
    h.edit_view.tile_origin_x = 0;
    h.edit_view.tile_origin_y = -2;

    /* Map mode: drawn soil column centre (205, 20+69) hits the
     * layer, not the hidden edit ribbon / edit window. */
    GameInputHandler_set_edit_mode(&h, false);
    g_ui_events = 0; g_apply_tools = 0;
    press(&h, 205, 89);
    CHECK(g_last_object == 0x32b,
          "drawn soil column hits layer (%04x)", g_last_object);
    CHECK(g_apply_tools == 0, "layer click applies no tool");
    /* Drawn Populate centre (490, 20+39). */
    press(&h, 490, 59);
    CHECK(g_last_object == 0x302,
          "drawn Populate hits (%04x)", g_last_object);
    /* Drawn map centre (376, 149+127) centres the edit view. */
    g_centers = 0;
    press(&h, 376, 276);
    CHECK(g_centers == 1 && g_last_object == 0x102,
          "drawn map click centres (%d, %04x)", g_centers,
          g_last_object);

    /* Edit mode: drawn hill+ centre (7+367, 20+69) selects the
     * tool; the edit window object behind it must not apply. */
    GameInputHandler_set_edit_mode(&h, true);
    g_apply_tools = 0;
    press(&h, 374, 89);
    CHECK(sim.gBioEditTool == 0x7db,
          "drawn hill+ selects tool (%d)", sim.gBioEditTool);
    CHECK(g_apply_tools == 0, "ribbon click applies no tool");
    /* Drawn tile cell (11,6): surface-authoring (16+11*16+8,
     * 123-2+6*16+8) applies at exactly that cell. */
    press(&h, 200, 225);
    CHECK(g_apply_tools == 1 && g_last_tool == 0x7db &&
              g_last_cx == 11 && g_last_cy == 6,
          "drawn tile applies at its cell (%d,%d)", g_last_cx,
          g_last_cy);
    /* Re-clicking the selected tool deselects it. */
    press(&h, 374, 89);
    CHECK(sim.gBioEditTool == 9999 &&
              h.state.edit_tool_str_index == 0x16,
          "re-click deselects tool (%d)", sim.gBioEditTool);
    /* Caption column: select hill+, then column click turns
     * the hill bool off and deselects. */
    press(&h, 374, 89);
    CHECK(sim.gBioEditTool == 0x7db && sim.gHillEditOnBool == -1,
          "hill+ reselects");
    press(&h, 7 + 348, 89); /* column centre, between halves */
    CHECK(sim.gHillEditOnBool == 0 && sim.gBioEditTool == 9999,
          "caption column toggles bool + deselects (%d,%d)",
          sim.gHillEditOnBool, sim.gBioEditTool);
    /* Water tool, then its ON/OFF caption toggles it off. */
    press(&h, 7 + 461, 20 + 65);
    CHECK(sim.gBioEditTool == 0x16, "water tool selects");
    press(&h, 7 + 461, 20 + 83);
    CHECK(sim.gWaterEditOnBool == 0 && sim.gBioEditTool == 9999,
          "water caption off deselects");
    /* Bio tool inspects drawn tiles. */
    press(&h, 7 + 432, 20 + 65);
    CHECK(sim.gBioEditTool == 1, "bio tool selects");
    g_inspects = 0;
    press(&h, 200, 225);
    CHECK(g_inspects == 1, "bio click inspects (%d)", g_inspects);
    GameInputHandler_free(&h);
}

static void test_custom_drawn_registration(void) {
    /* 0x102/0x324/0x428: selectable, no visible bit, must be
     * hit-testable; a frame object (type 0x0f) must not. */
    SimState sim;
    SimState_init(&sim);
    GameInputHandler h;
    GameInputHandler_init(&h, &sim, NULL);
    WindowDef win;
    WindowDef_init(&win);
    win.index = 1;
    const struct { int index, type, flags; } objs[] = {
        {0x02, 0x01, 0x02}, /* map area */
        {0x00, 0x0f, 0x02}, /* frame */
    };
    for (size_t i = 0; i < sizeof objs / sizeof objs[0]; ++i) {
        ObjectDef o;
        ObjectDef_init(&o);
        o.index = objs[i].index;
        o.type = (uint8_t)objs[i].type;
        o.flags24 = (uint8_t)objs[i].flags;
        o.client_rect[0] = 0; o.client_rect[1] = 0;
        o.client_rect[2] = 99; o.client_rect[3] = 99;
        o.rect_resolved = true;
        SL_VEC_PUSH(win.objects, o);
    }
    register_window_objects(&h, &win, false);
    CHECK(h.objects.size == 2, "both registered");
    CHECK(h.objects.data[0].visible,
          "map area hit-testable despite no visible bit");
    CHECK(!h.objects.data[1].visible,
          "frame object stays non-hit-testable");
    WindowDef_free(&win);
    GameInputHandler_free(&h);
}

static void test_readable_climate_ramp(void) {
    /* 16x2 cells, temp quadrant bytes ramp 0,8,...56 across
     * column pairs; readable base must be 8 distinct indices
     * in ramp order (cold -> hot), not species-palette noise. */
    enum { COLS = 16, ROWS = 2, ZOOM = 8 };
    static uint8_t cell_lo[COLS * ROWS], pres[COLS * ROWS];
    static uint8_t animal[COLS * ROWS], plant[COLS * ROWS];
    static uint8_t trail[COLS * ROWS];
    memset(cell_lo, 0, sizeof cell_lo);
    memset(pres, 0, sizeof pres);
    memset(animal, 0, sizeof animal);
    memset(plant, 0, sizeof plant);
    memset(trail, 0, sizeof trail);
    for (int c = 0; c < COLS; ++c) {
        /* temp lives in the (even row, odd col) quadrant byte */
        cell_lo[c] = (uint8_t)((c / 2) * 8);
        cell_lo[COLS + c] = (uint8_t)((c / 2) * 8);
    }
    MapLayersView layers;
    MapLayersView_init(&layers);
    layers.cell_lo = cell_lo; layers.cell_lo_size = sizeof cell_lo;
    layers.pres = pres; layers.pres_size = sizeof pres;
    layers.animal_cell = animal;
    layers.animal_cell_size = sizeof animal;
    layers.plant_cell = plant; layers.plant_cell_size = sizeof plant;
    layers.trail_cell = trail; layers.trail_cell_size = sizeof trail;
    MapModes modes;
    MapModes_init(&modes);
    modes.temp_on = -1;
    modes.cols_exp = 4;
    static uint8_t pixels[COLS * ZOOM * ROWS * ZOOM];
    const int drawn = draw_the_map_readable(
        &layers, &modes, COLS, ROWS, ZOOM, pixels, COLS * ZOOM,
        ROWS * ZOOM, COLS * ZOOM);
    CHECK(drawn == COLS * ROWS, "readable map drawn (%d)", drawn);
    uint8_t seen[8];
    for (int i = 0; i < 8; ++i)
        seen[i] = pixels[(i * 2) * ZOOM + 1];
    for (int i = 0; i < 8; ++i)
        for (int j = i + 1; j < 8; ++j)
            CHECK(seen[i] != seen[j],
                  "temp ramp levels %d/%d distinct (%d)", i, j,
                  seen[i]);
    CHECK(seen[0] == kReadableSpeciesBase + 12 &&
              seen[7] == kReadableSpeciesBase + 1,
          "temp ramp cold blue -> hot maroon (%d..%d)", seen[0],
          seen[7]);
}

static void test_painted_edit_save_reload(const char *disc_dir) {
    World world;
    World_init(&world);
    SlString err;
    sl_string_init(&err);
    LoadOptions opt;
    LoadOptions_init(&opt);
    opt.seed.has = true;
    opt.seed.value = 12345;
    char path[1024];
    bool loaded = false;
    if (disc_dir) {
        snprintf(path, sizeof path, "%s/SIMLIFE/GAMES/BREMSBIZ.LIF",
                 disc_dir);
        loaded = load_world(path, &world, &err, &opt);
        if (!loaded) {
            snprintf(path, sizeof path, "%s/GAMES/BREMSBIZ.LIF",
                     disc_dir);
            loaded = load_world(path, &world, &err, &opt);
        }
    }
    if (!loaded)
        CHECK(make_empty_world(32, 64, &world, &err, &opt),
              "empty world (%s)", sl_string_cstr(&err));
    /* Paint water at (11,6) through the edit-tool body. */
    EditLayers layers;
    EditLayers_init(&layers);
    SlBytes *cell_lo = World_layer(&world, kCellLo);
    SlBytes *pres = World_layer(&world, kCellHi1);
    layers.cell_lo.data = cell_lo->data;
    layers.cell_lo.size = cell_lo->size;
    layers.pres.data = pres->data;
    layers.pres.size = pres->size;
    layers.animal_cell.data = World_layer(&world, kAnimalCell)->data;
    layers.animal_cell.size = World_layer(&world, kAnimalCell)->size;
    layers.plant_cell.data = World_layer(&world, kPlantCell)->data;
    layers.plant_cell.size = World_layer(&world, kPlantCell)->size;
    layers.cols = world.cols;
    layers.rows = world.rows;
    EditToolGates gates;
    EditToolGates_init(&gates);
    gates.water = true;
    RectI dirty;
    RectI_init(&dirty);
    CHECK(apply_edit_tool_once(0x16, &layers, 11, 6, &gates,
                               &dirty) == EditApply_Applied,
          "water paint applies");
    if (!loaded) {
        /* Save needs a .LIF base; without disc data the paint
         * check above is the coverage. */
        World_free(&world);
        LoadOptions_free(&opt);
        sl_string_free(&err);
        return;
    }
    SlBytes out;
    sl_bytes_init(&out);
    CHECK(World_save_lif(&world, &out, NULL, &err), "save (%s)",
          sl_string_cstr(&err));
    World reloaded;
    World_init(&reloaded);
    CHECK(load_world_from_lif_bytes(&out, &reloaded, &err, &opt),
          "reload (%s)", sl_string_cstr(&err));
    SlBytes *rlo = World_layer(&reloaded, kCellLo);
    const size_t idx = (size_t)(6 * reloaded.cols + 11);
    CHECK(idx < rlo->size && (rlo->data[idx] & 0x40) != 0,
          "painted water persists through save/reload");
    sl_bytes_free(&out);
    World_free(&reloaded);
    World_free(&world);
    LoadOptions_free(&opt);
    sl_string_free(&err);
}

int main(int argc, char **argv) {
    test_drawn_equals_hit();
    test_custom_drawn_registration();
    test_readable_climate_ramp();
    test_painted_edit_save_reload(argc >= 2 ? argv[1] : NULL);
    printf("session49_map_edit_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
