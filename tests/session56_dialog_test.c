/* Session 56: Populate / World Design / World Options
 * graphical rotation defects.
 *  - Populate placement was 0 until a Where button was
 *    clicked (no button drawn selected; Make placed
 *    anywhere).  _InitSim seeds gPopulatePlacement=18
 *    (0x12 land); panel init/open now seed from it.
 *  - World Design "New World Name" field (0x226) was a
 *    dead click: original overlays an edit control seeded
 *    from _gWorldNameStr, kept on OK, restored on cancel.
 *    Click-to-focus text entry now, Esc cancels editing.
 *  - No-data fallback: button labels drew on a grey (7)
 *    highlight box over white/cyan faces; the Regional
 *    Weather Variation label was overpainted by its bar;
 *    the name field was missing entirely. */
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
    int last_action, last_a, last_b, actions;
} Fx;
static void fx_dialog(void *ctx, int action, int a, int b) {
    Fx *f = ctx;
    f->last_action = action; f->last_a = a; f->last_b = b;
    ++f->actions;
}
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
    hooks.dialog_action.fn = fx_dialog;
    hooks.dialog_action.ctx = f;
    MainLoop_init(&f->loop, &f->world.state,
                  MemorySink_as_sink(&f->sink), &hooks);
    return true;
}
static void fx_free(Fx *f) {
    MainLoop_free(&f->loop);
    MemorySink_free(&f->sink);
    World_free(&f->world);
}
static bool panel_click(Fx *f, int object_id) {
    UiEvent ev;
    UiEvent_init(&ev);
    ev.kind = MainPanel_window_kind(MainLoop_active_panel(&f->loop));
    ev.object_id = object_id;
    ev.event_word = kEventLeftDown;
    return MainLoop_on_panel_event(&f->loop, &ev);
}
static void type_text(Fx *f, const char *text) {
    for (const char *p = text; *p; ++p)
        MainLoop_on_char(&f->loop, (unsigned char)*p);
}

static void test_populate_placement(void) {
    Fx f;
    CHECK(fx_init(&f), "fx init");
    CHECK(f.loop.panel.populate_placement == 0x12,
          "placement defaults to land (%#x)",
          f.loop.panel.populate_placement);
    /* Open seeds Where from the live global. */
    f.world.state.gPopulatePlacement = 0x13;
    MainLoop_open_panel(&f.loop, MainPanel_Populate);
    CHECK(f.loop.panel.populate_placement == 0x13,
          "open seeds water from global (%#x)",
          f.loop.panel.populate_placement);
    MainLoop_close_panel(&f.loop);
    f.world.state.gPopulatePlacement = 0x12;
    MainLoop_open_panel(&f.loop, MainPanel_Populate);
    /* Make without touching Where places on land. */
    panel_click(&f, 0x608);
    CHECK(f.actions == 1 && f.last_action == 1 &&
              ((f.last_b >> 16) & 0xff) == 0x12,
          "make placement land (action %d b %#x)",
          f.last_action, f.last_b);
    fx_free(&f);
}

static void test_world_name_edit(void) {
    Fx f;
    CHECK(fx_init(&f), "fx init");
    MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
    CHECK(!f.loop.panel.world_name_editing &&
              !f.loop.panel.world_name_seeded &&
              strcmp(f.loop.panel.world_name_text, "New World") == 0,
          "name pending unseeded default");
    /* Typing without focus does nothing. */
    type_text(&f, "Z");
    CHECK(strcmp(f.loop.panel.world_name_text, "New World") == 0,
          "unfocused typing ignored");
    /* Click field, clear, type, backspace, Enter. */
    CHECK(panel_click(&f, 0x226), "name field click handled");
    CHECK(f.loop.panel.world_name_editing, "editing after click");
    for (int i = 0; i < 9; ++i) MainLoop_on_char(&f.loop, 0x08);
    type_text(&f, "Testworldx");
    MainLoop_on_char(&f.loop, 0x08);
    CHECK(strcmp(f.loop.panel.world_name_text, "Testworld") == 0,
          "typed name (%s)", f.loop.panel.world_name_text);
    MainLoop_on_char(&f.loop, '\r');
    CHECK(!f.loop.panel.world_name_editing, "Enter ends editing");
    CHECK(strcmp(f.loop.panel.world_name_text, "Testworld") == 0,
          "name kept after Enter");
    /* Esc while editing cancels the edit (reseed), panel stays. */
    panel_click(&f, 0x226);
    type_text(&f, "QQ");
    CHECK(MainLoop_on_panel_key(&f.loop, 0x1b), "Esc handled");
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_WorldDesign &&
              !f.loop.panel.world_name_editing &&
              !f.loop.panel.world_name_seeded,
          "Esc cancels editing only");
    /* Another control click ends editing. */
    panel_click(&f, 0x226);
    panel_click(&f, 0x20e); /* Small */
    CHECK(!f.loop.panel.world_name_editing &&
              f.loop.panel.world_size_code == 1,
          "size click ends editing");
    /* Never Mind closes and clears editing. */
    panel_click(&f, 0x226);
    panel_click(&f, 0x211);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_None &&
              !f.loop.panel.world_name_editing,
          "Never Mind closes, editing cleared");
    fx_free(&f);
}

static void test_fallback(void) {
    Fx f;
    CHECK(fx_init(&f), "fx init");
    /* Geometry: gauge bars clear the longest label; the
     * name field object exists between gauges and sizes. */
    RectI gauge = {0, 0, 0, 0}, name = {0, 0, 0, 0},
          size = {0, 0, 0, 0};
    bool have_gauge = false, have_name = false, have_size = false;
    for (int i = 0;; ++i) {
        RectI r;
        const int id =
            MainLoop_fallback_object(MainPanel_WorldDesign, i, &r);
        if (id < 0) break;
        if (id == 0x21d) { gauge = r; have_gauge = true; }
        if (id == 0x226) { name = r; have_name = true; }
        if (id == 0x20d) { size = r; have_size = true; }
    }
    CHECK(have_gauge && gauge.left >= 205,
          "regional bar clears label (left %d)", gauge.left);
    CHECK(have_name && have_size && name.bottom < size.top,
          "fallback name field above sizes");
    /* Draw: button label background matches the face.
     * Fallback origin at 640x498: ox=60, oy=(498-384)/2=57
     * (draw_offset 0 in tests).  Never Mind rect is
     * (90,399)-(289,428); scan its label row for grey-7
     * pixels (the old highlight box). */
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 498, 8);
    DrawContext ctx;
    DrawContext_init(&ctx);
    MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
    CHECK(MainLoop_draw_active_panel(&f.loop, &fb, &ctx,
                                     NULL, NULL),
          "fallback draws");
    long grey = 0, face = 0;
    for (int y = 402; y < 416; ++y)
        for (int x = 96; x < 180; ++x) {
            const uint8_t px =
                fb.pixels.data[(size_t)y * 640 + (size_t)x];
            if (px == 7) ++grey;
            if (px == 15) ++face;
        }
    CHECK(face > 200 && grey == 0,
          "never-mind label on face colour (face %ld grey %ld)",
          face, grey);
    /* Name field drawn white with pending text. */
    const int nx = 60 + name.left + 4;
    const int ny = 57 + name.top + 4;
    CHECK(fb.pixels.data[(size_t)ny * 640 + (size_t)nx] == 15,
          "fallback name field white");
    DrawContext_free(&ctx);
    Framebuffer_free(&fb);
    fx_free(&f);
}

int main(void) {
    test_populate_placement();
    test_world_name_edit();
    test_fallback();
    printf("session56_dialog_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
