/* Session 48: Populate / World Design / Plant Genome dialog
 * surfaces live-driven end to end.  Regression tests for the
 * defects driving found:
 *  - genome discrete-field display objects were never fed
 *    (blank dropdowns); MainLoop_value_popup_sel now exposes
 *    the selection the feed in main.c renders.
 *  - a press on an active panel's background fell through to
 *    the Edit window and applied the map tool through the
 *    dialog.
 *  - an expanded horizontal gauge painted over the label
 *    authored just above it (Plant Genome right column);
 *    draw_window redraws intersecting plain-text labels.
 * Help-text measured wrap is verified live (disc renders);
 * here the no-data help box must at least draw in bounds. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_compat.h"
#include "input_handlers.h"
#include "main_loop.h"
#include "sound.h"
#include "ui_draw.h"
#include "world.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...) do { ++g_checks; if (!(cond)) { \
    ++g_failures; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct {
    World world;
    MemorySink sink;
    MainLoop loop;
} Fx;

static bool fx_init(Fx *f) {
    memset(f, 0, sizeof *f);
    SlString err; sl_string_init(&err);
    LoadOptions opt; LoadOptions_init(&opt);
    opt.seed.has = true; opt.seed.value = 12345;
    World_init(&f->world);
    bool ok = make_empty_world(64, 128, &f->world, &err, &opt);
    sl_string_free(&err);
    LoadOptions_free(&opt);
    if (!ok) return false;
    World_initialize_species(&f->world, true, 0, "Animal0");
    World_initialize_species(&f->world, false, 0, "Plant0");
    MemorySink_init(&f->sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    MainLoop_init(&f->loop, &f->world.state,
                  MemorySink_as_sink(&f->sink), &hooks);
    return true;
}
static void fx_free(Fx *f) {
    MainLoop_free(&f->loop);
    MemorySink_free(&f->sink);
    World_free(&f->world);
}

static void test_genome_field_sel(void) {
    Fx f;
    CHECK(fx_init(&f), "fx init");
    int resource = 0;
    /* Plant: gender Both (0xc0), structure Tree (0x30),
     * seeds Dropping (0x04) -- the live Money Tree values. */
    MainLoop_open_panel(&f.loop, MainPanel_PlantGenome);
    f.loop.panel.genome_scratch_proto[0x4a] = 0xc0 | 0x30 | 0x04;
    CHECK(MainLoop_value_popup_sel(&f.loop, MainPanel_PlantGenome,
                                   0xf17, &resource) == 4 &&
              resource == 35,
          "plant gender sel/resource");
    CHECK(MainLoop_value_popup_sel(&f.loop, MainPanel_PlantGenome,
                                   0xf18, &resource) == 4 &&
              resource == 36,
          "plant structure sel/resource");
    CHECK(MainLoop_value_popup_sel(&f.loop, MainPanel_PlantGenome,
                                   0xf19, &resource) == 2 &&
              resource == 37,
          "plant seeds sel/resource");
    CHECK(MainLoop_value_popup_sel(&f.loop, MainPanel_PlantGenome,
                                   0xf26, &resource) == -1,
          "non-arrow object has no sel");
    /* Animal: turn Random (bits 8), turn angle Medium-Low
     * (1), die-off Immortal (0x0c), children 8 (3). */
    MainLoop_open_panel(&f.loop, MainPanel_AnimalGenome);
    f.loop.panel.genome_scratch_inner[0x2b] = 8 | 1;
    f.loop.panel.genome_scratch_proto[0x4b] = 0x0c | 3;
    CHECK(MainLoop_value_popup_sel(&f.loop, MainPanel_AnimalGenome,
                                   0xe06, &resource) == 2 &&
              resource == 27,
          "animal turn type sel/resource");
    CHECK(MainLoop_value_popup_sel(&f.loop, MainPanel_AnimalGenome,
                                   0xe47, &resource) == 2 &&
              resource == 47,
          "animal turn angle sel/resource");
    CHECK(MainLoop_value_popup_sel(&f.loop, MainPanel_AnimalGenome,
                                   0xe2e, &resource) == 1 &&
              resource == 22,
          "animal die-off sel/resource");
    CHECK(MainLoop_value_popup_sel(&f.loop, MainPanel_AnimalGenome,
                                   0xe55, &resource) == 4 &&
              resource == 23,
          "animal children sel/resource");
    fx_free(&f);
}

static int g_apply_tools = 0;
static void count_apply_tool(void *ctx, int tool, int cx, int cy,
                             int cell) {
    (void)ctx; (void)tool; (void)cx; (void)cy; (void)cell;
    ++g_apply_tools;
}
static void add_obj(GameInputHandler *h, int id, UiWindowKind kind,
                    int l, int t, int r, int b, bool visible) {
    UiObject u;
    UiObject_init(&u);
    u.id = id;
    u.kind = kind;
    u.rect.left = (int16_t)l;
    u.rect.top = (int16_t)t;
    u.rect.right = (int16_t)r;
    u.rect.bottom = (int16_t)b;
    u.visible = visible;
    u.flags24 = visible ? (kObjVisible | kObjSelectable) : 0;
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

static void test_panel_background_no_fallthrough(void) {
    SimState sim;
    SimState_init(&sim);
    InputHooks hooks;
    InputHooks_init(&hooks);
    hooks.apply_tool.fn = count_apply_tool;
    GameInputHandler h;
    GameInputHandler_init(&h, &sim, &hooks);
    /* Edit window covering the whole surface (map tool area),
     * Populate frame (invisible, as registered) + one button. */
    add_obj(&h, 0x001, UiWindowKind_Edit, 0, 0, 640, 480, true);
    add_obj(&h, 0x600, UiWindowKind_Populate, 0, 0, 430, 224,
            false);
    add_obj(&h, 0x608, UiWindowKind_Populate, 225, 182, 319, 208,
            true);
    GameInputHandler_set_active_kind(&h, UiWindowKind_Populate,
                                     true);
    GameInputHandler_set_active_origin(&h, 123, 88);
    GameInputHandler_set_edit_mode(&h, true); /* session 49: panel over edit */
    g_apply_tools = 0;
    /* Blank panel background (surface 320,150): no map tool. */
    press(&h, 320, 150);
    CHECK(g_apply_tools == 0,
          "panel background press applied map tool (%d)",
          g_apply_tools);
    /* Outside the panel: Edit window still reachable. */
    press(&h, 600, 450);
    CHECK(g_apply_tools == 1,
          "outside-panel press should reach Edit (%d)",
          g_apply_tools);
    GameInputHandler_free(&h);
}

static void test_gauge_label_redraw(void) {
    /* Synthetic Plant-Genome-like window: label above a
     * horizontal gauge whose expanded rect overlaps it. */
    WindowDef win;
    WindowDef_init(&win);
    win.index = 15;
    win.rect[0] = 0; win.rect[1] = 0;
    win.rect[2] = 200; win.rect[3] = 80;
    ObjectDef label;
    ObjectDef_init(&label);
    label.index = 0x20;
    label.type = 9;
    label.flags24 = kFlagVisible;
    label.client_rect[0] = 10; label.client_rect[1] = 5;
    label.client_rect[2] = 109; label.client_rect[3] = 16;
    label.rect_resolved = true;
    {
        const uint8_t tail[] = {0, 0, 0, 0, 'H', 'e', 'a', 'l',
                                't', 'h', 0};
        sl_bytes_append(&label.tail, tail, sizeof tail);
    }
    SL_VEC_PUSH(win.objects, label);
    ObjectDef gauge;
    ObjectDef_init(&gauge);
    gauge.index = 0x2c;
    gauge.type = 0x17;
    gauge.flags24 = kFlagVisible | kFlagSelectable;
    gauge.client_rect[0] = 15; gauge.client_rect[1] = 20;
    gauge.client_rect[2] = 114; gauge.client_rect[3] = 25;
    gauge.rect_resolved = true;
    {
        uint8_t tail[10] = {0};
        tail[6] = 0x00; tail[7] = 0x04; /* value 0x400 = full */
        sl_bytes_append(&gauge.tail, tail, sizeof tail);
    }
    SL_VEC_PUSH(win.objects, gauge);

    DrawContext ctx;
    DrawContext_init(&ctx);
    Framebuffer fb;
    Framebuffer_init(&fb, 220, 100, 8);
    Framebuffer_fill_rect(&fb, 0, 0, 220, 100, 8);
    draw_window(&fb, &ctx, &win, 0, 0, NULL, NULL);
    /* The label's glyph pixels (fg 0) must survive in the
     * overlap rows 14..16; pre-fix the gauge fill (colour 9
     * at full value) painted over them. */
    int dark = 0;
    for (int y = 5; y <= 16; ++y)
        for (int x = 10; x <= 109; ++x) {
            uint8_t px = 0;
            if (Framebuffer_get_pixel(&fb, x, y, &px) && px == 0)
                ++dark;
        }
    CHECK(dark > 20, "label glyphs visible over gauge (%d)", dark);
    Framebuffer_free(&fb);
    DrawContext_free(&ctx);
    WindowDef_free(&win);
}

static void test_help_text_draws(void) {
    Fx f;
    CHECK(fx_init(&f), "fx init");
    MainLoop_show_help_text(&f.loop, 0x46f);
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 498, 8);
    CHECK(MainLoop_draw_help_text(&f.loop, &fb, NULL),
          "help text draws without data");
    Framebuffer_free(&fb);
    fx_free(&f);
}

int main(void) {
    test_genome_field_sel();
    test_panel_background_no_fallthrough();
    test_gauge_label_redraw();
    test_help_text_draws();
    printf("session48_dialog_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
