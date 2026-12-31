/* Session 45: lab/dialog controls driven end-to-end.
 *
 * Regression tests for the defects live-driving found:
 *  - value popup (Physics/Genome/Climate) completion routed
 *    only through panel-object hit-tests, so a pick over a
 *    non-object area fell through to the map tool and a
 *    cancel click outside the panel left the popup stuck
 *    open.  MainLoop_on_value_popup_click completes it from
 *    surface coords wherever the press lands.
 *  - SpeciesLab icon-select popup drew raw choice indices as
 *    tile ids; library tiles are (choice+0xc0)*2 animal /
 *    (choice+0xe0)*4 plant.
 * Synthetic type-6 payload provider, as session 29 item 5.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_compat.h"
#include "main_loop.h"
#include "sound.h"
#include "world.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...) do { ++g_checks; if (!(cond)) { \
    ++g_failures; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint8_t g_popup_buf[8192];
static size_t g_popup_len;
static bool synth_menu_items(void *ctx, int resource,
                             const uint8_t **payload,
                             size_t *size) {
    (void)ctx;
    (void)resource;
    *payload = g_popup_buf;
    *size = g_popup_len;
    return true;
}
static void make_popup_payload(int items) {
    size_t at = 0;
    char tmp[32];
    for (int i = 0; i <= items; ++i) {
        int len = snprintf(tmp, sizeof tmp, "item%d", i);
        g_popup_buf[at++] = (uint8_t)len;
        memcpy(g_popup_buf + at, tmp, (size_t)len);
        at += (size_t)len;
    }
    g_popup_len = at;
}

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
    CensusProcHooks ch;
    CensusProcHooks_init(&ch);
    ch.menu_items.fn = synth_menu_items;
    MainLoop_set_census_hooks(&f->loop, &ch);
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
    ev.kind = MainPanel_window_kind(
        MainLoop_active_panel(&f->loop));
    ev.object_id = object_id;
    ev.event_word = kEventLeftDown;
    return MainLoop_on_panel_event(&f->loop, &ev);
}

static void test_value_popup_surface_completion(void) {
    Fx f;
    CHECK(fx_init(&f), "fx init");
    make_popup_payload(40);
    MainLoop_open_panel(&f.loop, MainPanel_ClimateLab);

    /* No popup: surface click is not consumed. */
    CHECK(!MainLoop_on_value_popup_click(&f.loop, 300, 300),
          "no popup -> not consumed");

    /* Climate Day Length Peak arrow 0x1309 opens popup 38. */
    panel_click(&f, 0x1309);
    CHECK(f.loop.panel.value_popup.open, "climate peak popup opens");
    const CensusPopupState *p = &f.loop.panel.value_popup;
    const int item3_x = p->rect.left + 4;
    const int item3_y = p->rect.top + 2 + 14 * 2 + 4;
    const int peak_before = f.world.state.gYearDayLenPeak;
    /* Pick item 3 by surface coords (the live defect: this
     * press used to fall through to the map tool). */
    CHECK(MainLoop_on_value_popup_click(&f.loop, item3_x, item3_y),
          "surface pick consumed");
    CHECK(!f.loop.panel.value_popup.open, "popup closed on pick");
    CHECK(f.loop.panel.value_popup_choices == 1,
          "choice counted");
    CHECK(f.world.state.gYearDayLenPeak != peak_before ||
              peak_before == ((3 - 1) << 6),
          "peak applied (%d -> %d)", peak_before,
          f.world.state.gYearDayLenPeak);

    /* Cancel: press far outside the panel closes, no change. */
    const int peak_now = f.world.state.gYearDayLenPeak;
    panel_click(&f, 0x1309);
    CHECK(f.loop.panel.value_popup.open, "reopen for cancel");
    CHECK(MainLoop_on_value_popup_click(&f.loop, 2000, 2000),
          "surface cancel consumed");
    CHECK(!f.loop.panel.value_popup.open, "cancel closes");
    CHECK(f.world.state.gYearDayLenPeak == peak_now,
          "cancel leaves peak");
    CHECK(f.loop.panel.value_popup_choices == 1,
          "cancel is not a choice");

    /* Physics cost popup completes the same way. */
    MainLoop_open_panel(&f.loop, MainPanel_Physics);
    panel_click(&f, 0x1005);
    CHECK(f.loop.panel.value_popup.open, "physics popup opens");
    CHECK(MainLoop_on_value_popup_click(&f.loop, -50, -50),
          "physics cancel consumed");
    CHECK(!f.loop.panel.value_popup.open, "physics popup closed");
    fx_free(&f);
}

static void test_library_icon_tiles(void) {
    CHECK(MainLoop_library_icon_tile(false, 0) == 0xc0 * 2,
          "animal choice 0 tile");
    CHECK(MainLoop_library_icon_tile(false, 63) == (63 + 0xc0) * 2,
          "animal choice 63 tile");
    CHECK(MainLoop_library_icon_tile(true, 0) == 0xe0 * 4,
          "plant choice 0 tile");
    CHECK(MainLoop_library_icon_tile(true, 31) == (31 + 0xe0) * 4,
          "plant choice 31 tile");
}

int main(void) {
    test_value_popup_surface_completion();
    test_library_icon_tiles();
    printf("session45_lab_controls_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
