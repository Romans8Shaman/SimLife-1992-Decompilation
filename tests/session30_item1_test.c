/* Session 30 item 1: World Building Options panel, Build
 * World confirm dialogs, scenario 5 fill-up.
 *
 * Options (_DoWorldBuildingOptionDLOG): pending locals,
 * toggles (incl. the Make Lakes fallthrough to things=5),
 * things radio, Make It So commits / Never Mind, Esc and
 * fa1b discard, stop-depth held while open, menu command
 * 0x8ab with tutor gate, 0x883 opens World Design.
 * Build confirms (_ShowWorldDesignDLOG): save prompt
 * Cancel stays / Yes saves, partial same-size info,
 * size-change verify No cancels untouched, population-wipe
 * confirm No/Yes, no confirm at population 0 or invalid
 * things, tutor active skips save prompt and wipe confirm.
 * No-data fallback draw + geometry for both dialogs.
 * _FillUpRandomSpecies determinism.  Disc arm: BREMSBIZ
 * checksum regression, options+partial build through the
 * dialogs, save/reload/resave byte-identical.
 * argv[1] = disc dir (optional). */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_compat.h"
#include "input_handlers.h"
#include "main_loop.h"
#include "sound.h"
#include "world.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...) do { ++g_checks; if (!(cond)) { \
    ++g_failures; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint64_t layer_digest(const World *w) {
    uint64_t h = 1469598103934665603ULL;
    for (int i = 0; i < kLayerCount; ++i) {
        const SlBytes *b = &w->layers[i];
        for (size_t j = 0; j < b->size; ++j) {
            h ^= b->data[j];
            h *= 1099511628211ULL;
        }
        h ^= b->size;
        h *= 1099511628211ULL;
    }
    return h;
}

static bool make_world(World *w, int32_t seed) {
    SlString err; sl_string_init(&err);
    LoadOptions opt; LoadOptions_init(&opt);
    opt.seed.has = true; opt.seed.value = seed;
    World_init(w);
    bool ok = make_empty_world(64, 128, w, &err, &opt);
    sl_string_free(&err);
    LoadOptions_free(&opt);
    if (!ok) return false;
    SimState *s = &w->state;
    s->gWorldSize = 1;
    s->gThingsToCreate = 5;
    s->gShowWorldSteps = 1;
    s->gMakeLakes = 1;
    s->gTempPct = 32; s->gRegionalPct = 32; s->gHumidPct = 32;
    s->gWaterPct = 32; s->gMountainsPct = 32; s->gToxinsPct = 32;
    s->gMutagensPct = 32; s->gFoodPct = 32; s->gWallsPct = 32;
    World_initialize_species(w, true, 0, "Animal0");
    World_initialize_species(w, false, 0, "Plant0");
    World_populate_species(w, true, 0, 20, 0x18, 10);
    World_populate_species(w, false, 0, 20, 0x18, 9);
    SimRng_set_qrand_seed(&w->rng, seed);
    return true;
}

typedef struct {
    World world;
    MemorySink sink;
    MainLoop loop;
    int build_actions;
    int saves;
} Fx;
static void fx_dialog(void *ctx, int action, int a, int b) {
    Fx *f = ctx;
    (void)b;
    if (action == 3) {
        ++f->build_actions;
        World_build_world(&f->world, a);
    }
}
static bool fx_save(void *ctx, bool save_as) {
    Fx *f = ctx;
    (void)save_as;
    ++f->saves;
    return true;
}
static void fx_init(Fx *f, int32_t seed) {
    memset(f, 0, sizeof *f);
    CHECK(make_world(&f->world, seed), "make world %d", seed);
    MemorySink_init(&f->sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    hooks.dialog_action.fn = fx_dialog;
    hooks.dialog_action.ctx = f;
    hooks.save_game.fn = fx_save;
    hooks.save_game.ctx = f;
    MainLoop_init(&f->loop, &f->world.state,
                  MemorySink_as_sink(&f->sink), &hooks);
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
static bool panel_click_xy(Fx *f, int object_id, int x, int y) {
    UiEvent ev;
    UiEvent_init(&ev);
    ev.kind = MainPanel_window_kind(MainLoop_active_panel(&f->loop));
    ev.object_id = object_id;
    ev.event_word = kEventLeftDown;
    ev.x = x;
    ev.y = y;
    return MainLoop_on_panel_event(&f->loop, &ev);
}

static void test_options(void) {
    Fx f;
    fx_init(&f, 4242);
    SimState *s = &f.world.state;

    /* Command 0x8ab opens; pending seeded; sim stopped. */
    CHECK(MainLoop_do_command(&f.loop, 0x8ab), "0x8ab handled");
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_WorldOptions,
          "options panel active");
    CHECK(f.loop.panel.opt_things == 5 &&
              f.loop.panel.opt_show_steps == 1 &&
              f.loop.panel.opt_make_lakes == 1,
          "pending seeded %d/%d/%d", f.loop.panel.opt_things,
          f.loop.panel.opt_show_steps, f.loop.panel.opt_make_lakes);
    CHECK(MainLoop_simulation_stopped(&f.loop),
          "options stops simulation");

    /* Things radio + toggles touch pending only. */
    panel_click(&f, 0x2006); /* things 3 */
    CHECK(f.loop.panel.opt_things == 3, "things radio 3");
    panel_click(&f, 0x2002); /* show steps off */
    CHECK(f.loop.panel.opt_show_steps == 0, "show steps pending 0");
    panel_click(&f, 0x2002);
    CHECK(f.loop.panel.opt_show_steps == -1,
          "show steps pending -1 (original toggle)");
    CHECK(s->gThingsToCreate == 5 && s->gShowWorldSteps == 1,
          "live state untouched before Make It So");

    /* Make Lakes toggle falls through to things=5. */
    panel_click(&f, 0x2006);
    panel_click(&f, 0x2003);
    CHECK(f.loop.panel.opt_make_lakes == 0 &&
              f.loop.panel.opt_things == 5,
          "lakes toggle fallthrough things=5 (%d/%d)",
          f.loop.panel.opt_make_lakes, f.loop.panel.opt_things);
    panel_click(&f, 0x2003);
    CHECK(f.loop.panel.opt_make_lakes == 1, "lakes back on");

    /* Never Mind discards everything. */
    panel_click(&f, 0x2004);
    panel_click(&f, 0x2002);
    panel_click(&f, 0x200a);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_None,
          "never mind closes");
    CHECK(!MainLoop_simulation_stopped(&f.loop),
          "never mind restarts simulation");
    CHECK(s->gThingsToCreate == 5 && s->gShowWorldSteps == 1 &&
              s->gMakeLakes == 1,
          "never mind discards pending");

    /* Make It So commits. */
    MainLoop_open_panel(&f.loop, MainPanel_WorldOptions);
    panel_click(&f, 0x2007); /* things 4 */
    panel_click(&f, 0x2003); /* lakes off (+things 5 quirk) */
    panel_click(&f, 0x2007); /* things 4 again */
    panel_click(&f, 0x2002); /* show off */
    panel_click(&f, 0x2009);
    CHECK(s->gThingsToCreate == 4 && s->gMakeLakes == 0 &&
              s->gShowWorldSteps == 0,
          "make it so commits %d/%d/%d", s->gThingsToCreate,
          s->gMakeLakes, s->gShowWorldSteps);
    CHECK(!MainLoop_simulation_stopped(&f.loop),
          "make it so restarts simulation");

    /* fa1b and Esc discard; fa0d commits. */
    MainLoop_open_panel(&f.loop, MainPanel_WorldOptions);
    panel_click(&f, 0x2004);
    panel_click(&f, 0xfa1b);
    CHECK(s->gThingsToCreate == 4, "fa1b discards");
    MainLoop_open_panel(&f.loop, MainPanel_WorldOptions);
    panel_click(&f, 0x2005);
    CHECK(MainLoop_on_panel_key(&f.loop, 0x1b), "esc consumed");
    CHECK(s->gThingsToCreate == 4 &&
              !MainLoop_simulation_stopped(&f.loop),
          "esc discards and restarts");
    MainLoop_open_panel(&f.loop, MainPanel_WorldOptions);
    panel_click(&f, 0x2005);
    panel_click(&f, 0xfa0d);
    CHECK(s->gThingsToCreate == 2, "fa0d commits");

    /* Invalid things normalised to 5 on open. */
    s->gThingsToCreate = 9;
    MainLoop_open_panel(&f.loop, MainPanel_WorldOptions);
    CHECK(f.loop.panel.opt_things == 5, "invalid things -> 5");
    panel_click(&f, 0x200a);
    CHECK(s->gThingsToCreate == 9, "discard keeps invalid live");

    /* Tutor gate on 0x8ab; 0x883 opens design. */
    f.loop.tutor.state.curr_msg = 0x4f3;
    CHECK(!MainLoop_do_command(&f.loop, 0x8ab),
          "0x8ab gated during tutorial");
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_None,
          "gated 0x8ab opens nothing");
    f.loop.tutor.state.curr_msg = 0;
    CHECK(MainLoop_do_command(&f.loop, 0x883), "0x883 handled");
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_WorldDesign,
          "0x883 opens world design");
    panel_click(&f, 0x211);
    fx_free(&f);
}

static void test_build_confirms(void) {
    Fx f;
    fx_init(&f, 777);
    SimState *s = &f.world.state;
    World_build_world(&f.world, 1); /* terrain + wipe */
    World_populate_species(&f.world, true, 0, 10, 0x18, 10);
    CHECK(s->gWorldPopulation > 0, "population present %d",
          s->gWorldPopulation);

    /* Wipe confirm: save prompt Cancel stays in dialog. */
    s->gThingsToCreate = 5;
    MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
    panel_click(&f, 0x212);
    CHECK(MainLoop_modal_open(&f.loop) &&
              f.loop.modal.kind == MainModal_SavePrompt &&
              f.loop.modal.code == 0x7d9,
          "save prompt first (code 0x%x)", f.loop.modal.code);
    MainLoop_dismiss_modal(&f.loop, 2 /* Cancel */);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_WorldDesign &&
              f.build_actions == 0,
          "save cancel stays, no build");

    /* Yes saves, then wipe confirm; No cancels untouched. */
    const uint64_t digest0 = layer_digest(&f.world);
    const uint32_t rng0 =
        MsCrtRand_raw_seed(SimRng_crt(&f.world.rng));
    panel_click(&f, 0x212);
    MainLoop_dismiss_modal(&f.loop, 6 /* Yes, save */);
    CHECK(f.saves == 1, "save hook ran");
    CHECK(MainLoop_modal_open(&f.loop) &&
              f.loop.modal.pending ==
                  MainModalPending_BuildWipeConfirm,
          "wipe confirm second");
    MainLoop_dismiss_modal(&f.loop, 7 /* No */);
    CHECK(f.build_actions == 0 &&
              MainLoop_active_panel(&f.loop) == MainPanel_None,
          "wipe No cancels build");
    CHECK(layer_digest(&f.world) == digest0 &&
              MsCrtRand_raw_seed(SimRng_crt(&f.world.rng)) == rng0 &&
              s->gWorldPopulation > 0,
          "wipe No leaves terrain/RNG/population untouched");

    /* Wipe Yes builds and wipes. */
    MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
    panel_click(&f, 0x212);
    MainLoop_dismiss_modal(&f.loop, 7 /* No save */);
    MainLoop_dismiss_modal(&f.loop, 6 /* Yes wipe */);
    CHECK(f.build_actions == 1 && s->gWorldPopulation == 0,
          "wipe Yes builds (%d actions)", f.build_actions);

    /* Population 0: no wipe confirm, straight to build. */
    MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
    panel_click(&f, 0x212);
    MainLoop_dismiss_modal(&f.loop, 7);
    CHECK(!MainLoop_modal_open(&f.loop) && f.build_actions == 2,
          "pop 0 builds without wipe confirm");

    /* Partial same-size: info message, OK builds, pop kept. */
    World_populate_species(&f.world, false, 0, 10, 0x18, 9);
    const int32_t pop0 = s->gWorldPopulation;
    s->gThingsToCreate = 1;
    MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
    panel_click(&f, 0x212);
    MainLoop_dismiss_modal(&f.loop, 7);
    CHECK(MainLoop_modal_open(&f.loop) &&
              f.loop.modal.pending == MainModalPending_BuildInfo &&
              f.loop.modal.style == 0x40,
          "partial same-size info");
    MainLoop_dismiss_modal(&f.loop, 1 /* OK */);
    CHECK(f.build_actions == 3 && s->gWorldPopulation == pop0 &&
              s->gThingsToCreate == 1,
          "info OK partial build keeps population");

    /* Partial size-change verify No: nothing changes. */
    const uint64_t digest1 = layer_digest(&f.world);
    MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
    panel_click(&f, 0x20f); /* medium pending */
    panel_click(&f, 0x212);
    MainLoop_dismiss_modal(&f.loop, 7);
    CHECK(MainLoop_modal_open(&f.loop) &&
              f.loop.modal.pending == MainModalPending_BuildVerify &&
              f.loop.modal.style == 0x24,
          "partial size-change verify");
    MainLoop_dismiss_modal(&f.loop, 7 /* No */);
    CHECK(f.build_actions == 3 && s->gWorldSize == 1 &&
              s->gThingsToCreate == 1 &&
              layer_digest(&f.world) == digest1,
          "verify No cancels size/things/terrain");

    /* Invalid things: no confirm, build proceeds, no wipe. */
    s->gThingsToCreate = 9;
    MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
    panel_click(&f, 0x212);
    MainLoop_dismiss_modal(&f.loop, 7);
    CHECK(!MainLoop_modal_open(&f.loop) && f.build_actions == 4 &&
              s->gWorldPopulation == pop0,
          "invalid things builds without confirm/wipe");

    /* Tutor active: no save prompt, no wipe confirm. */
    s->gThingsToCreate = 5;
    f.loop.tutor.state.curr_msg = 0x500; /* outside bag range */
    MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
    panel_click(&f, 0x212);
    CHECK(!MainLoop_modal_open(&f.loop) && f.build_actions == 5,
          "tutor active skips save+wipe confirms");
    f.loop.tutor.state.curr_msg = 0;
    fx_free(&f);
}

static void test_fallback(void) {
    Fx f;
    fx_init(&f, 31337);
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 498, 8);
    DrawContext ctx;
    DrawContext_init(&ctx);
    const MainPanel panels[2] = {MainPanel_WorldOptions,
                                 MainPanel_WorldDesign};
    for (int i = 0; i < 2; ++i) {
        Framebuffer_fill_rect(&fb, 0, 0, 640, 498, 0);
        MainLoop_open_panel(&f.loop, panels[i]);
        const uint64_t failures0 = f.loop.panel.draw_failures;
        CHECK(MainLoop_draw_active_panel(&f.loop, &fb, &ctx,
                                         NULL, NULL),
              "fallback draws %s", MainPanel_name(panels[i]));
        CHECK(f.loop.panel.draw_failures == failures0,
              "fallback is not a draw failure");
        long nonzero = 0;
        for (size_t j = 0; j < fb.pixels.size; ++j)
            if (fb.pixels.data[j] != 0) ++nonzero;
        CHECK(nonzero > 10000, "fallback visible (%ld px)",
              nonzero);
        MainLoop_close_panel(&f.loop);
    }
    /* Fallback geometry: gauge click lands on drawn rect. */
    MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
    MainLoop_draw_active_panel(&f.loop, &fb, &ctx, NULL, NULL);
    RectI r;
    int found = -1;
    for (int i = 0;; ++i) {
        const int id =
            MainLoop_fallback_object(MainPanel_WorldDesign, i, &r);
        if (id < 0) break;
        if (id == 0x220) found = i;
    }
    CHECK(found >= 0, "fallback gauge rect exists");
    MainLoop_fallback_object(MainPanel_WorldDesign, found, &r);
    panel_click_xy(&f, 0x220, r.right - 2, (r.top + r.bottom) / 2);
    CHECK(f.loop.panel.build_gauges[0x220 - 0x21c] >= 60,
          "fallback gauge click sets pending (%d)",
          f.loop.panel.build_gauges[0x220 - 0x21c]);
    MainLoop_close_panel(&f.loop);
    DrawContext_free(&ctx);
    Framebuffer_free(&fb);
    fx_free(&f);
}

static void test_fill_up(void) {
    World a, b;
    CHECK(make_world(&a, 2024), "fill make a");
    CHECK(make_world(&b, 2024), "fill make b");
    World *ws[2] = {&a, &b};
    for (int i = 0; i < 2; ++i) {
        World *w = ws[i];
        World_delete_all_species(w, true);
        World_delete_all_species(w, false);
        World_build_world(w, 1);
        w->state.gDoPlantMutants = 1;
        w->state.gDoAnimalMutants = 1;
        for (int k = 0; k < 8; ++k)
            w->state.gDefsWords[42 + k] = 12;
        SimRng_set_qrand_seed(&w->rng, 999);
        World_fill_up_random_species(w, 4);
    }
    CHECK(a.zoo_protos.size == 4 && a.leaf_protos.size == 4,
          "fill creates 4+4 species (%zu/%zu)",
          a.zoo_protos.size, a.leaf_protos.size);
    CHECK(a.state.gWorldPopulation > 0,
          "fill populates (%d)", a.state.gWorldPopulation);
    CHECK(layer_digest(&a) == layer_digest(&b) &&
              a.state.gWorldPopulation ==
                  b.state.gWorldPopulation,
          "fill deterministic");
    /* Gates off: nothing created. */
    World c;
    CHECK(make_world(&c, 2024), "fill make c");
    World_delete_all_species(&c, true);
    World_delete_all_species(&c, false);
    c.state.gDoPlantMutants = 0;
    c.state.gDoAnimalMutants = 0;
    World_fill_up_random_species(&c, 4);
    CHECK(c.zoo_protos.size == 0 && c.leaf_protos.size == 0,
          "fill gates honoured");
    World_free(&a);
    World_free(&b);
    World_free(&c);
}

static void test_disc(const char *disc) {
    char path[1200];
    snprintf(path, sizeof path, "%s/SIMLIFE/GAMES/BREMSBIZ.LIF",
             disc);
    Fx f;
    memset(&f, 0, sizeof f);
    World_init(&f.world);
    SlString err; sl_string_init(&err);
    bool ok = load_world(path, &f.world, &err, NULL);
    if (!ok) {
        snprintf(path, sizeof path, "%s/GAMES/BREMSBIZ.LIF", disc);
        ok = load_world(path, &f.world, &err, NULL);
    }
    sl_string_free(&err);
    CHECK(ok, "load BREMSBIZ");
    if (!ok) { World_free(&f.world); return; }
    World_run_ticks(&f.world, 64);
    CHECK(World_checksum(&f.world) == 0x81bc66b03e2a054dULL,
          "BREMSBIZ checksum 0x%016llx",
          (unsigned long long)World_checksum(&f.world));
    MemorySink_init(&f.sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    hooks.dialog_action.fn = fx_dialog;
    hooks.dialog_action.ctx = &f;
    hooks.save_game.fn = fx_save;
    hooks.save_game.ctx = &f;
    MainLoop_init(&f.loop, &f.world.state,
                  MemorySink_as_sink(&f.sink), &hooks);
    /* Options commit things=3, then design partial build. */
    MainLoop_open_panel(&f.loop, MainPanel_WorldOptions);
    panel_click(&f, 0x2006);
    panel_click(&f, 0x2009);
    CHECK(f.world.state.gThingsToCreate == 3,
          "disc options commit");
    const int32_t pop0 = f.world.state.gWorldPopulation;
    MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
    panel_click(&f, 0x212);
    MainLoop_dismiss_modal(&f.loop, 7); /* no save */
    if (MainLoop_modal_open(&f.loop))
        MainLoop_dismiss_modal(&f.loop, 1); /* info OK */
    CHECK(f.build_actions == 1, "disc partial build ran");
    CHECK(f.world.state.gWorldPopulation == pop0,
          "disc partial build keeps population");
    /* Save/reload/resave byte-identical after build. */
    SlBytes saved; sl_bytes_init(&saved);
    SlString serr; sl_string_init(&serr);
    CHECK(World_save_lif(&f.world, &saved, NULL, &serr),
          "save after build: %s", serr.data ? serr.data : "?");
    sl_string_free(&serr);
    World r;
    World_init(&r);
    SlString lerr; sl_string_init(&lerr);
    CHECK(load_world_from_lif_bytes(&saved, &r, &lerr, NULL),
          "reload after build");
    sl_string_free(&lerr);
    CHECK(r.state.gThingsToCreate == 3,
          "reloaded things persists (%d)",
          r.state.gThingsToCreate);
    SlBytes saved2; sl_bytes_init(&saved2);
    SlString serr2; sl_string_init(&serr2);
    CHECK(World_save_lif(&r, &saved2, NULL, &serr2), "resave");
    sl_string_free(&serr2);
    CHECK(saved.size == saved2.size &&
              memcmp(saved.data, saved2.data, saved.size) == 0,
          "save-load-save byte-identical");
    sl_bytes_free(&saved);
    sl_bytes_free(&saved2);
    World_free(&r);
    fx_free(&f);
}

int main(int argc, char **argv) {
    test_options();
    test_build_confirms();
    test_fallback();
    test_fill_up();
    if (argc > 1) test_disc(argv[1]);
    printf("session30_item1_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
