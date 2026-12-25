/* Session 30 item 4: intelligent hunt at session 29/30 seams.
 *
 * Build World matrix: things {-1,0,1..5,6,9} x size
 * same/changed x population 0/>0 x tutor none/bag-range/other
 * x iconic on/off x answer script (Yes-path / No-path /
 * save-Cancel / save-Yes-fails), cancel at every confirm
 * stage asserting terrain digest, RNG, population, size,
 * things, gauge fields and stop depth untouched; Esc on
 * Yes/No modals ignored; Never Mind matrix; options panel
 * combos + panel-switch discard + reopen seeding.
 * Modal queue: queued informational modals keep FIFO order
 * across a build confirm sequence, and a pending-action
 * modal is never dropped behind a full queue.
 * Climate graph: climate_pattern_offset vs state (var/peak
 * extremes, corrupt values bounded, phase separation).
 * MVB (disc): navigation loops (browse ends, back history,
 * search next-hit wrap, index/goto Esc, macro rejection,
 * tab cycling) with topic/scroll invariants; malformed
 * macro exec without a document.
 * Journey fuzz (SIMLIFE_JOURNEY_EVENTS, default 20000):
 * random panel opens/clicks/keys/modal answers across the
 * new surfaces with per-event invariants and periodic
 * save/reload byte-identity probes.
 * Disc arm: BREMSBIZ checksum, real partial/full builds,
 * save/reload/resave.  argv[1] = disc dir (optional). */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_compat.h"
#include "help_viewer.h"
#include "input_handlers.h"
#include "main_loop.h"
#include "render.h"
#include "sound.h"
#include "ui_panels.h"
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

typedef struct {
    World world;
    MemorySink sink;
    MainLoop loop;
    int build_actions;
    int last_build_size;
    int saves;
    bool save_ok;
    int quits;
    bool real_build;
} Fx;
static void fx_dialog(void *ctx, int action, int a, int b) {
    Fx *f = ctx;
    (void)b;
    if (action == 3) {
        ++f->build_actions;
        f->last_build_size = a;
        if (f->real_build)
            World_build_world(&f->world, a);
        else if (f->world.state.gThingsToCreate == 5)
            f->world.state.gWorldPopulation = 0; /* wipe */
    }
}
static bool fx_save(void *ctx, bool save_as) {
    Fx *f = ctx;
    (void)save_as;
    ++f->saves;
    return f->save_ok;
}
static void fx_quit(void *ctx) { ++((Fx *)ctx)->quits; }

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
    s->gMessagesOn = 1;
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
static void fx_init(Fx *f, int32_t seed) {
    memset(f, 0, sizeof *f);
    f->save_ok = true;
    CHECK(make_world(&f->world, seed), "make world %d", seed);
    MemorySink_init(&f->sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    hooks.dialog_action.fn = fx_dialog;
    hooks.dialog_action.ctx = f;
    hooks.save_game.fn = fx_save;
    hooks.save_game.ctx = f;
    hooks.quit.fn = fx_quit;
    hooks.quit.ctx = f;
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

/* ---- Build matrix ---- */
/* Answer scripts: 0 Yes-path (save No), 1 No at every Yes/No,
 * 2 save Cancel, 3 save Yes but save fails. */
static void test_build_matrix(void) {
    static const int kThings[] = {-1, 0, 1, 2, 3, 4, 5, 6, 9};
    static const int kTutor[] = {0, 0x4f5, 0x500};
    int combos = 0;
    for (size_t ti = 0; ti < sizeof kThings / sizeof kThings[0];
         ++ti)
    for (int size_change = 0; size_change < 2; ++size_change)
    for (int pop = 0; pop < 2; ++pop)
    for (int tutor = 0; tutor < 3; ++tutor)
    for (int iconic = 0; iconic < 2; ++iconic)
    for (int script = 0; script < 4; ++script) {
        ++combos;
        Fx f;
        fx_init(&f, 1000 + combos);
        SimState *s = &f.world.state;
        const int things = kThings[ti];
        s->gThingsToCreate = (int16_t)things;
        if (!pop) s->gWorldPopulation = 0;
        const int32_t pop0 = s->gWorldPopulation;
        f.loop.tutor.state.curr_msg = kTutor[tutor];
        f.loop.tutor.state.menu_installed = tutor == 1;
        f.loop.modal.iconic = iconic != 0;
        if (script == 3) f.save_ok = false;
        const uint64_t digest0 = layer_digest(&f.world);
        const uint32_t rng0 =
            MsCrtRand_raw_seed(SimRng_crt(&f.world.rng));
        const int depth0 = f.loop.sim_stop_depth;

        MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
        if (size_change) panel_click(&f, 0x20f); /* medium = 4 */
        /* Pending gauge edit that must only land on build. */
        f.loop.panel.build_gauges[0] = 63;
        panel_click(&f, 0x212); /* Make It So */

        /* Drive modals with the script; bounded. */
        bool stayed = false;
        for (int step = 0; step < 8 && MainLoop_modal_open(&f.loop);
             ++step) {
            const int kind = f.loop.modal.kind;
            const int pending = f.loop.modal.pending;
            /* Esc must not dismiss a Yes/No box. */
            if (kind == MainModal_General &&
                (f.loop.modal.style & 0xf) == 4) {
                MainLoop_on_modal_key(&f.loop, 0x1b);
                CHECK(MainLoop_modal_open(&f.loop),
                      "esc ignored on yes/no t%d sc%d", things,
                      script);
            }
            int answer;
            if (kind == MainModal_SavePrompt)
                answer = script == 2 ? 2
                         : script == 3 ? 6
                                       : 7; /* No save */
            else if ((f.loop.modal.style & 0xf) == 4)
                answer = script == 1 ? 7 : 6; /* No / Yes */
            else
                answer = 1; /* OK info */
            MainLoop_dismiss_modal(&f.loop, answer);
            if (pending == MainModalPending_BuildBagTutorial &&
                answer == 7)
                stayed = true;
        }
        CHECK(!MainLoop_modal_open(&f.loop),
              "matrix terminates t%d sz%d pop%d tu%d ic%d sc%d",
              things, size_change, pop, tutor, iconic, script);
        CHECK(f.build_actions <= 1, "at most one build");
        CHECK(f.loop.sim_stop_depth == depth0,
              "stop depth balanced %d!=%d t%d tu%d sc%d",
              f.loop.sim_stop_depth, depth0, things, tutor,
              script);
        const bool save_stay =
            (script == 2 || script == 3) && tutor != 2 &&
            !(tutor == 1 && script == 1);
        if (f.build_actions == 1) {
            CHECK(MainLoop_active_panel(&f.loop) ==
                      MainPanel_None,
                  "build closes panel");
            CHECK(s->gWorldSize == (size_change ? 4 : 1),
                  "build applies size %d", s->gWorldSize);
            CHECK(f.last_build_size == s->gWorldSize,
                  "build hook size = state size");
            CHECK(s->gTempPct == 63, "build applies gauge");
            if (size_change && things >= 1 && things <= 4)
                CHECK(s->gThingsToCreate == 5,
                      "size change converts things to 5 (%d)",
                      s->gThingsToCreate);
            if (things == 5)
                CHECK(s->gWorldPopulation == 0,
                      "things5 build wipes");
            else if (things >= 1 && things <= 4 && !size_change)
                CHECK(s->gWorldPopulation == pop0,
                      "partial same-size keeps population");
        } else {
            /* Cancelled / stayed: nothing may have moved. */
            CHECK(layer_digest(&f.world) == digest0,
                  "cancel terrain untouched t%d sc%d", things,
                  script);
            CHECK(MsCrtRand_raw_seed(SimRng_crt(&f.world.rng)) ==
                      rng0,
                  "cancel RNG untouched");
            CHECK(s->gWorldPopulation == pop0 &&
                      s->gWorldSize == 1 &&
                      s->gThingsToCreate == things &&
                      s->gTempPct == 32,
                  "cancel state untouched t%d sz%d pop%d tu%d "
                  "ic%d sc%d (pop %d size %d things %d temp %d)",
                  things, size_change, pop, tutor, iconic,
                  script, s->gWorldPopulation, s->gWorldSize,
                  s->gThingsToCreate, s->gTempPct);
            if (stayed || save_stay)
                CHECK(MainLoop_active_panel(&f.loop) ==
                          MainPanel_WorldDesign,
                      "bag-No/save-cancel stays in dialog");
            else
                CHECK(MainLoop_active_panel(&f.loop) ==
                          MainPanel_None,
                      "verify/wipe No closes dialog");
        }
        /* Reopen after any outcome: pending reseeded from
         * live state (displayed = actual), gauges cleared. */
        if (MainLoop_active_panel(&f.loop) != MainPanel_None)
            MainLoop_close_panel(&f.loop);
        MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
        CHECK(f.loop.panel.world_size_code == s->gWorldSize ||
                  (s->gWorldSize != 0 && s->gWorldSize != 1 &&
                   s->gWorldSize != 4 && s->gWorldSize != 0x10 &&
                   f.loop.panel.world_size_code == 1),
              "reopen size seeded from live");
        CHECK(f.loop.panel.build_gauges[0] == -1,
              "reopen gauges cleared");
        MainLoop_close_panel(&f.loop);
        fx_free(&f);
    }
    printf("build matrix: %d combos\n", combos);
}

/* Never Mind + Esc at every tutor state; pending discarded. */
static void test_never_mind_matrix(void) {
    static const int kTutor[] = {0, 0x4f3, 0x4fa, 0x4fb, 0x500};
    for (int tutor = 0; tutor < 5; ++tutor)
    for (int answer = 0; answer < 2; ++answer) {
        Fx f;
        fx_init(&f, 555 + tutor);
        SimState *s = &f.world.state;
        f.loop.tutor.state.curr_msg = kTutor[tutor];
        f.loop.tutor.state.menu_installed = true;
        const uint64_t digest0 = layer_digest(&f.world);
        MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
        panel_click(&f, 0x210); /* large pending */
        f.loop.panel.build_gauges[1] = 7;
        panel_click(&f, 0x211); /* Never Mind */
        for (int step = 0; step < 4 && MainLoop_modal_open(&f.loop);
             ++step)
            MainLoop_dismiss_modal(&f.loop, answer ? 6 : 7);
        CHECK(f.build_actions == 0, "never mind never builds");
        CHECK(s->gWorldSize == 1 && s->gRegionalPct == 32 &&
                  layer_digest(&f.world) == digest0,
              "never mind discards pending tu%d a%d", tutor,
              answer);
        CHECK(f.loop.sim_stop_depth == 0,
              "never mind stop depth %d", f.loop.sim_stop_depth);
        if (MainLoop_active_panel(&f.loop) != MainPanel_None) {
            /* Bag-No stays; Esc then closes, still discarded. */
            CHECK(MainLoop_on_panel_key(&f.loop, 0x1b),
                  "esc closes design");
            CHECK(MainLoop_active_panel(&f.loop) ==
                      MainPanel_None,
                  "esc closed");
            MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
            CHECK(f.loop.panel.world_size_code == 1 &&
                      f.loop.panel.build_gauges[1] == -1,
                  "esc-cancelled size/gauge not resurrected");
            MainLoop_close_panel(&f.loop);
        }
        fx_free(&f);
    }
}

/* Options combos: every things value x toggle sequences,
 * commit vs discard vs panel-switch vs Esc. */
static void test_options_matrix(void) {
    for (int things = 1; things <= 5; ++things)
    for (int ending = 0; ending < 4; ++ending) {
        Fx f;
        fx_init(&f, 900 + things);
        SimState *s = &f.world.state;
        s->gThingsToCreate = 5;
        s->gShowWorldSteps = 1;
        s->gMakeLakes = 1;
        MainLoop_open_panel(&f.loop, MainPanel_WorldOptions);
        CHECK(f.loop.sim_stop_depth == 1, "options holds stop");
        panel_click(&f, 0x2003 + things); /* radio 1..5 */
        CHECK(f.loop.panel.opt_things == things, "radio %d",
              things);
        panel_click(&f, 0x2002); /* steps off */
        panel_click(&f, 0x2002); /* steps -1 */
        CHECK(s->gThingsToCreate == 5 && s->gShowWorldSteps == 1,
              "pending only before ending");
        if (ending == 0) panel_click(&f, 0x2009); /* commit */
        else if (ending == 1) panel_click(&f, 0x200a);
        else if (ending == 2)
            MainLoop_open_panel(&f.loop, MainPanel_ClimateLab);
        else
            MainLoop_on_panel_key(&f.loop, 0x1b);
        if (MainLoop_active_panel(&f.loop) != MainPanel_None)
            MainLoop_close_panel(&f.loop);
        CHECK(f.loop.sim_stop_depth == 0,
              "options ending %d releases stop (%d)", ending,
              f.loop.sim_stop_depth);
        if (ending == 0)
            CHECK(s->gThingsToCreate == things &&
                      s->gShowWorldSteps == -1,
                  "commit things %d steps %d", s->gThingsToCreate,
                  s->gShowWorldSteps);
        else
            CHECK(s->gThingsToCreate == 5 &&
                      s->gShowWorldSteps == 1,
                  "discard ending %d", ending);
        /* Reopen: displayed pending = live state. */
        MainLoop_open_panel(&f.loop, MainPanel_WorldOptions);
        CHECK(f.loop.panel.opt_things == s->gThingsToCreate &&
                  f.loop.panel.opt_show_steps ==
                      s->gShowWorldSteps &&
                  f.loop.panel.opt_make_lakes == s->gMakeLakes,
              "reopen seeded from live");
        MainLoop_close_panel(&f.loop);
        fx_free(&f);
    }
    /* Corrupt live values normalised on open, discard keeps
     * them, commit writes normalised pending. */
    static const int kBad[] = {-32768, -2, 0, 6, 100, 32767};
    for (size_t i = 0; i < sizeof kBad / sizeof kBad[0]; ++i) {
        Fx f;
        fx_init(&f, 424);
        SimState *s = &f.world.state;
        s->gThingsToCreate = (int16_t)kBad[i];
        s->gShowWorldSteps = (int16_t)kBad[i];
        s->gMakeLakes = (int16_t)kBad[i];
        MainLoop_open_panel(&f.loop, MainPanel_WorldOptions);
        CHECK(f.loop.panel.opt_things == 5,
              "corrupt things %d normalised", kBad[i]);
        panel_click(&f, 0x2002);
        panel_click(&f, 0x2003);
        CHECK(f.loop.panel.opt_show_steps == 0 ||
                  f.loop.panel.opt_show_steps == -1,
              "steps toggle lands in {0,-1}");
        CHECK(f.loop.panel.opt_make_lakes == 0 ||
                  f.loop.panel.opt_make_lakes == 1,
              "lakes toggle lands in {0,1}");
        panel_click(&f, 0x2009);
        CHECK(s->gThingsToCreate == 5 &&
                  (s->gShowWorldSteps == 0 ||
                   s->gShowWorldSteps == -1) &&
                  (s->gMakeLakes == 0 || s->gMakeLakes == 1),
              "commit sanitises corrupt options");
        fx_free(&f);
    }
}

/* Corrupt gauge fields + gauge clicks at/beyond the edges. */
static void test_corrupt_gauges(void) {
    Fx f;
    fx_init(&f, 777);
    SimState *s = &f.world.state;
    s->gTempPct = 32767;
    s->gRegionalPct = -32768;
    s->gWorldSize = 7; /* non-code */
    MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
    CHECK(f.loop.panel.world_size_code == 1,
          "corrupt size normalised to 1");
    /* Fallback draw with corrupt live gauges: clamped, no
     * draw failure, visible. */
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 498, 8);
    DrawContext ctx;
    DrawContext_init(&ctx);
    const uint64_t fail0 = f.loop.panel.draw_failures;
    CHECK(MainLoop_draw_active_panel(&f.loop, &fb, &ctx, NULL,
                                     NULL),
          "corrupt gauges draw");
    CHECK(f.loop.panel.draw_failures == fail0, "no draw failure");
    /* Gauge clicks far outside the rect stay in 0..64. */
    static const int kXY[][2] = {{-10000, -10000}, {10000, 10000},
                                 {0, 0}, {639, 497}, {-1, 250}};
    for (int id = 0x21c; id <= 0x224; ++id)
        for (size_t i = 0; i < sizeof kXY / sizeof kXY[0]; ++i) {
            panel_click_xy(&f, id, kXY[i][0], kXY[i][1]);
            const int v = f.loop.panel.build_gauges[id - 0x21c];
            CHECK(v >= 0 && v <= 64,
                  "gauge click clamped id %x xy %d,%d -> %d", id,
                  kXY[i][0], kXY[i][1], v);
        }
    /* Build with those pending gauges: fields land in range. */
    s->gThingsToCreate = 5;
    s->gWorldPopulation = 0;
    panel_click(&f, 0x212);
    for (int step = 0; step < 4 && MainLoop_modal_open(&f.loop);
         ++step)
        MainLoop_dismiss_modal(&f.loop, 7);
    CHECK(f.build_actions == 1, "corrupt-gauge build ran");
    const int fields[9] = {s->gTempPct, s->gRegionalPct,
                           s->gHumidPct, s->gWaterPct,
                           s->gMountainsPct, s->gToxinsPct,
                           s->gMutagensPct, s->gFoodPct,
                           s->gWallsPct};
    for (int i = 0; i < 9; ++i)
        CHECK(fields[i] >= 0 && fields[i] <= 64,
              "built field %d in range (%d)", i, fields[i]);
    DrawContext_free(&ctx);
    Framebuffer_free(&fb);
    fx_free(&f);
}

/* ---- Modal queue seams ---- */
static void test_modal_queue(void) {
    /* Queued disasters keep FIFO order across the build
     * confirm sequence (no rotation), build runs once. */
    {
        Fx f;
        fx_init(&f, 3131);
        SimState *s = &f.world.state;
        s->gThingsToCreate = 5; /* pop > 0: wipe confirm */
        MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
        panel_click(&f, 0x212);
        CHECK(f.loop.modal.pending ==
                  MainModalPending_BuildSavePrompt,
              "save prompt current");
        for (int i = 0; i < 3; ++i)
            CHECK(MainLoop_show_disaster_dialog(&f.loop, i),
                  "disaster %d queued", i);
        CHECK(f.loop.modal.queue_count == 3, "3 queued");
        MainLoop_dismiss_modal(&f.loop, 7); /* no save */
        CHECK(f.loop.modal.pending ==
                  MainModalPending_BuildWipeConfirm,
              "wipe confirm next, not queued disaster");
        CHECK(f.loop.modal.queue_count == 3 &&
                  f.loop.modal.queue[0].code == 0 &&
                  f.loop.modal.queue[1].code == 1 &&
                  f.loop.modal.queue[2].code == 2,
              "queue FIFO preserved across build stage");
        MainLoop_dismiss_modal(&f.loop, 6); /* yes wipe */
        CHECK(f.build_actions == 1, "build ran once");
        for (int i = 0; i < 3; ++i) {
            CHECK(MainLoop_modal_open(&f.loop) &&
                      f.loop.modal.kind == MainModal_Disaster &&
                      f.loop.modal.code == i,
                  "disaster %d shown in order (code %d)", i,
                  f.loop.modal.code);
            MainLoop_dismiss_modal(&f.loop, 1);
        }
        CHECK(!MainLoop_modal_open(&f.loop) &&
                  f.loop.modal.queue_count == 0 &&
                  f.loop.sim_stop_depth == 0,
              "queue drained, depth balanced (%d)",
              f.loop.sim_stop_depth);
        fx_free(&f);
    }
    /* Full queue: a pending-action modal (save-prompt quit)
     * must not be dropped behind 8 informational modals. */
    {
        Fx f;
        fx_init(&f, 3232);
        CHECK(MainLoop_show_disaster_dialog(&f.loop, 0),
              "first disaster current");
        for (int i = 1; i <= 8; ++i)
            MainLoop_show_disaster_dialog(&f.loop, i % 6);
        CHECK(f.loop.modal.queue_count == 8, "queue full");
        const uint64_t dropped0 = f.loop.modal.queue_dropped;
        CHECK(MainLoop_show_save_prompt(
                  &f.loop, MainModalPending_SavePromptQuit),
              "pending modal accepted behind full queue");
        CHECK(f.loop.modal.queue_count == 8 &&
                  f.loop.modal.queue_dropped == dropped0 + 1,
              "pending modal kept, oldest informational evicted");
        for (int step = 0; step < 16 && MainLoop_modal_open(&f.loop);
             ++step) {
            if (f.loop.modal.kind == MainModal_SavePrompt)
                MainLoop_dismiss_modal(&f.loop, 7); /* No save */
            else
                MainLoop_dismiss_modal(&f.loop, 1);
        }
        CHECK(f.quits == 1, "quit hook fired once (%d)", f.quits);
        CHECK(!MainLoop_modal_open(&f.loop) &&
                  f.loop.sim_stop_depth == 0,
              "full-queue drain balanced (%d)",
              f.loop.sim_stop_depth);
        fx_free(&f);
    }
    /* Panel input blocked while modal open; double Make It
     * So cannot double-build. */
    {
        Fx f;
        fx_init(&f, 3333);
        f.world.state.gThingsToCreate = 5;
        MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
        panel_click(&f, 0x212);
        CHECK(!panel_click(&f, 0x212),
              "panel click blocked behind modal");
        CHECK(!MainLoop_do_command(&f.loop, 0x8ab) ||
                  MainLoop_active_panel(&f.loop) ==
                      MainPanel_WorldDesign,
              "command does not switch panel behind modal");
        MainLoop_dismiss_modal(&f.loop, 7);
        MainLoop_dismiss_modal(&f.loop, 6);
        CHECK(f.build_actions == 1, "single build");
        fx_free(&f);
    }
}

/* ---- Climate graph vs state ---- */
static void test_climate_graph(void) {
    /* var 0: flat.  Larger var: larger amplitude.  Peaks are
     * four distinct phases.  Corrupt var/peak bounded. */
    for (int peak = 0; peak < 4; ++peak) {
        int maxabs = 0;
        for (int x = 0; x < 200; ++x) {
            const int o =
                climate_pattern_offset(0, peak << 6, x, 200);
            if (o < 0 ? -o > maxabs : o > maxabs)
                maxabs = o < 0 ? -o : o;
        }
        CHECK(maxabs <= 1, "var0 flat peak %d amp %d", peak,
              maxabs);
    }
    static const int kVar[] = {1, 16, 64, 128, 255};
    int prev_amp = -1;
    for (size_t i = 0; i < sizeof kVar / sizeof kVar[0]; ++i) {
        int amp = 0;
        for (int x = 0; x < 200; ++x) {
            const int o =
                climate_pattern_offset(kVar[i], 0x40, x, 200);
            const int a = o < 0 ? -o : o;
            if (a > amp) amp = a;
        }
        CHECK(amp >= prev_amp, "amp monotonic var %d amp %d",
              kVar[i], amp);
        prev_amp = amp;
    }
    CHECK(prev_amp > 10, "var255 visible amplitude %d", prev_amp);
    /* Phase: offset vectors differ between peaks. */
    for (int a = 0; a < 4; ++a)
        for (int b = a + 1; b < 4; ++b) {
            bool differ = false;
            for (int x = 0; x < 200 && !differ; ++x)
                differ = climate_pattern_offset(200, a << 6, x,
                                                200) !=
                         climate_pattern_offset(200, b << 6, x,
                                                200);
            CHECK(differ, "peaks %d/%d distinct phases", a, b);
        }
    /* Corrupt inputs bounded, degenerate widths safe. */
    static const int kBadVar[] = {-32768, -1, 256, 10000, 32767};
    static const int kBadPeak[] = {-1, 1, 0x3f, 0x41, 0x1234,
                                   32767};
    for (size_t i = 0; i < sizeof kBadVar / sizeof kBadVar[0]; ++i)
        for (size_t j = 0;
             j < sizeof kBadPeak / sizeof kBadPeak[0]; ++j)
            for (int x = 0; x < 64; ++x) {
                const int o = climate_pattern_offset(
                    kBadVar[i], kBadPeak[j], x, 64);
                CHECK(o >= -512 && o <= 512,
                      "corrupt offset bounded var %d peak %d "
                      "-> %d",
                      kBadVar[i], kBadPeak[j], o);
            }
    CHECK(climate_pattern_offset(200, 0x40, 0, 0) == 0,
          "width 0 safe");
    CHECK(climate_pattern_offset(200, 0x40, -5, 200) == 0,
          "negative x safe");
    /* One full cycle returns near the start value. */
    const int start = climate_pattern_offset(200, 0x40, 0, 200);
    const int end = climate_pattern_offset(200, 0x40, 199, 200);
    CHECK(start - end >= -3 && start - end <= 3,
          "cycle closes %d vs %d", start, end);
}

/* ---- MVB navigation loops (disc) + malformed macros ---- */
static bool read_disc(const char *disc, const char *rel,
                      SlBytes *out) {
    char path[1024];
    snprintf(path, sizeof path, "%s/SIMLIFE/%s", disc, rel);
    if (sl_read_file(path, out)) return true;
    snprintf(path, sizeof path, "%s/%s", disc, rel);
    return sl_read_file(path, out);
}
static void help_invariants(MainLoop *loop, const char *where) {
    if (!MainLoop_help_open(loop)) return;
    CHECK(loop->help_view.topic >= loop->help_doc.topics.data &&
              loop->help_view.topic <
                  loop->help_doc.topics.data +
                      loop->help_doc.topics.size,
          "topic in range at %s", where);
    CHECK(loop->help_nav.history_count >= 0 &&
              loop->help_nav.history_count <= 32,
          "history bounded at %s (%d)", where,
          loop->help_nav.history_count);
    CHECK(loop->help_nav.surface >= 0 &&
              loop->help_nav.surface <= 2,
          "surface valid at %s", where);
    CHECK(loop->help_nav.macro_depth == 0,
          "macro depth unwound at %s", where);
}
static void test_mvb_loops(const char *disc) {
    /* Malformed macro exec with no document: clean rejects. */
    {
        Fx f;
        fx_init(&f, 606);
        static const char *kBad[] = {
            "", "JumpID(", "JumpID(`x'", "SetTab(999)",
            "SetTab(-1)", "SetFooter(", "Evil(`x')",
            "JumpID(`a',`b',`c',`d')", "IfThen(IsMark(`x'))",
            "SaveMark()", "InsertItem(`a')",
        };
        for (size_t i = 0; i < sizeof kBad / sizeof kBad[0]; ++i) {
            MainLoop_help_exec_macro(&f.loop, kBad[i]);
            CHECK(f.loop.help_nav.macro_depth == 0,
                  "bad macro %zu depth unwound", i);
            CHECK(!MainLoop_help_open(&f.loop),
                  "bad macro %zu opens nothing", i);
        }
        fx_free(&f);
    }
    if (!disc) return;
    SlBytes bytes;
    sl_bytes_init(&bytes);
    if (!read_disc(disc, "SIMLIFE.MVB", &bytes)) {
        printf("MVB not found under %s, skipping loops\n", disc);
        sl_bytes_free(&bytes);
        return;
    }
    Fx f;
    fx_init(&f, 707);
    MainLoop *loop = &f.loop;
    CHECK(MainLoop_load_help(
              loop, sl_const_byte_span(bytes.data, bytes.size)),
          "load MVB");
    const size_t ntopics = loop->help_doc.topics.size;
    CHECK(ntopics > 2, "topics %zu", ntopics);

    /* Browse next/prev: authored chain must reach a fixed
     * point (no cycle) within ntopics steps and stay there. */
    MainLoop_open_help_contents(loop);
    {
        const WinHelpTopic *prev = NULL;
        int steps = 0;
        while (loop->help_view.topic != prev &&
               steps < (int)ntopics + 5) {
            prev = loop->help_view.topic;
            MainLoop_on_help_key(loop, 0x27); /* Right */
            help_invariants(loop, "browse next");
            ++steps;
        }
        CHECK(loop->help_view.topic == prev,
              "browse next reaches fixed point in %d steps",
              steps);
        printf("browse next fixed point topic %td after %d\n",
               loop->help_view.topic - loop->help_doc.topics.data,
               steps);
    }
    {
        const WinHelpTopic *prev = NULL;
        int steps = 0;
        while (loop->help_view.topic != prev &&
               steps < (int)ntopics + 5) {
            prev = loop->help_view.topic;
            MainLoop_on_help_key(loop, 0x25); /* Left */
            help_invariants(loop, "browse prev");
            ++steps;
        }
        CHECK(loop->help_view.topic == prev,
              "browse prev reaches fixed point in %d steps",
              steps);
        printf("browse prev fixed point topic %td after %d\n",
               loop->help_view.topic - loop->help_doc.topics.data,
               steps);
    }

    /* Back history: jump around, drain Back, extra Backs. */
    for (int i = 0; i < 40; ++i) {
        MainLoop_on_help_key(loop, 0x27);
        help_invariants(loop, "history fill");
    }
    for (int i = 0; i < 60; ++i) {
        MainLoop_on_help_click(loop, 580, 56, NULL); /* Back */
        help_invariants(loop, "back drain");
        if (!MainLoop_help_open(loop)) break;
    }
    CHECK(MainLoop_help_open(loop), "back drain keeps viewer");

    /* Search next-hit wraps without losing the hit. */
    MainLoop_open_help_contents(loop);
    MainLoop_on_help_click(loop, 500, 56, NULL); /* Search */
    const char *word = "CLIMATE";
    for (const char *p = word; *p; ++p)
        MainLoop_on_help_key(loop, *p);
    MainLoop_on_help_key(loop, 0x0d);
    CHECK(loop->help_nav.has_hit, "search hit");
    size_t seen_topics[64];
    int seen = 0;
    bool wrapped = false;
    size_t first_topic = loop->help_nav.hit_topic;
    for (int i = 0; i < 300; ++i) {
        MainLoop_on_help_key(loop, 'N');
        help_invariants(loop, "search next");
        CHECK(loop->help_nav.has_hit, "hit kept %d", i);
        if (seen < 64) seen_topics[seen++] = loop->help_nav.hit_topic;
        if (i > 0 && loop->help_nav.hit_topic == first_topic)
            wrapped = true;
        if (wrapped && i > 4) break;
    }
    CHECK(wrapped, "search next-hit wraps to first hit");
    (void)seen_topics;

    /* Esc from index/goto/search surfaces; reopen clean. */
    MainLoop_on_help_key(loop, 'I');
    CHECK(loop->help_nav.surface == 1, "index surface");
    for (int i = 0; i < 80; ++i) {
        MainLoop_on_help_key(loop, 0x28); /* Down past end */
        CHECK(loop->help_nav.index_sel < 100000,
              "index sel bounded");
    }
    MainLoop_on_help_key(loop, 0x1b);
    CHECK(!MainLoop_help_open(loop), "esc from index closes");
    CHECK(MainLoop_open_help_contents(loop), "reopen contents");
    MainLoop_on_help_key(loop, 'G');
    CHECK(loop->help_nav.surface == 2, "goto surface");
    MainLoop_on_help_key(loop, '9'); /* out-of-range digit */
    help_invariants(loop, "goto bad digit");
    MainLoop_on_help_key(loop, 0x1b);
    CHECK(!MainLoop_help_open(loop), "esc from goto closes");
    CHECK(MainLoop_open_help_contents(loop), "reopen again");

    /* Tab cycling + every goto item + bad macros interleaved. */
    for (size_t t = 0; t < loop->help_doc.tabs.size; ++t) {
        MainLoop_help_exec_macro(
            loop, sl_string_cstr(&loop->help_doc.tabs.data[t].macro));
        help_invariants(loop, "tab cycle");
    }
    for (int g = 0; g < loop->help_nav.goto_count; ++g) {
        MainLoop_help_exec_macro(loop,
                                 loop->help_nav.goto_items[g].macro);
        help_invariants(loop, "goto item");
    }
    const int rejected0 = loop->help_nav.macro_rejected;
    static const char *kBad[] = {"JumpID(`NOPE')",
                                 "PopupID(`NOPE')",
                                 "KeyJump(`NOPE')",
                                 "SetTab(99)", "DoSearch(`')",
                                 "IfThen(Not(IsMark(`x')),"
                                 "JumpID(`NOPE'))"};
    for (size_t i = 0; i < sizeof kBad / sizeof kBad[0]; ++i) {
        MainLoop_help_exec_macro(loop, kBad[i]);
        help_invariants(loop, "bad macro disc");
    }
    CHECK(loop->help_nav.macro_rejected > rejected0,
          "bad macros counted");
    /* Render final surface and view-check via pixel census. */
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 498, 8);
    CHECK(MainLoop_draw_help(loop, &fb), "final help draw");
    long nonzero = 0;
    for (size_t i = 0; i < fb.pixels.size; ++i)
        if (fb.pixels.data[i] != 0) ++nonzero;
    CHECK(nonzero > 5000, "help surface visible (%ld px)",
          nonzero);
    if (getenv("SIMLIFE_MVB_RENDER_DIR")) {
        char path[1024];
        snprintf(path, sizeof path, "%s/s30i4_mvb_final.ppm",
                 getenv("SIMLIFE_MVB_RENDER_DIR"));
        FILE *out = fopen(path, "wb");
        if (out) {
            fprintf(out, "P6\n640 498\n255\n");
            for (size_t i = 0; i < fb.pixels.size; ++i) {
                const uint8_t v = fb.pixels.data[i];
                const uint8_t rgb[3] = {
                    (uint8_t)((v & 7) * 36),
                    (uint8_t)(((v >> 3) & 7) * 36),
                    (uint8_t)(((v >> 6) & 3) * 85)};
                fwrite(rgb, 1, 3, out);
            }
            fclose(out);
        }
    }
    Framebuffer_free(&fb);
    fx_free(&f);
    sl_bytes_free(&bytes);
}

/* ---- Journey fuzz over the new surfaces ---- */
static uint32_t g_rng = 0x30f00d;
static uint32_t rnd(void) {
    g_rng = g_rng * 1664525u + 1013904223u;
    return g_rng >> 8;
}
static void save_reload_probe(Fx *f) {
    SlBytes saved;
    sl_bytes_init(&saved);
    SlString err;
    sl_string_init(&err);
    if (!World_save_lif(&f->world, &saved, NULL, &err)) {
        CHECK(false, "journey save: %s",
              err.data ? err.data : "?");
        sl_string_free(&err);
        sl_bytes_free(&saved);
        return;
    }
    sl_string_free(&err);
    World r;
    World_init(&r);
    SlString lerr;
    sl_string_init(&lerr);
    CHECK(load_world_from_lif_bytes(&saved, &r, &lerr, NULL),
          "journey reload");
    sl_string_free(&lerr);
    SlBytes saved2;
    sl_bytes_init(&saved2);
    SlString serr;
    sl_string_init(&serr);
    CHECK(World_save_lif(&r, &saved2, NULL, &serr),
          "journey resave");
    sl_string_free(&serr);
    CHECK(saved.size == saved2.size &&
              memcmp(saved.data, saved2.data, saved.size) == 0,
          "journey save-load-save byte-identical");
    sl_bytes_free(&saved);
    sl_bytes_free(&saved2);
    World_free(&r);
}
static void test_journey(const char *disc) {
    const char *env = getenv("SIMLIFE_JOURNEY_EVENTS");
    const long events = env ? atol(env) : 20000;
    Fx f;
    bool have_disc_world = false;
    if (disc) {
        char path[1200];
        snprintf(path, sizeof path,
                 "%s/SIMLIFE/GAMES/BREMSBIZ.LIF", disc);
        memset(&f, 0, sizeof f);
        f.save_ok = true;
        f.real_build = true;
        World_init(&f.world);
        SlString err; sl_string_init(&err);
        have_disc_world = load_world(path, &f.world, &err, NULL);
        if (!have_disc_world) {
            snprintf(path, sizeof path, "%s/GAMES/BREMSBIZ.LIF",
                     disc);
            have_disc_world =
                load_world(path, &f.world, &err, NULL);
        }
        sl_string_free(&err);
        if (have_disc_world) {
            MemorySink_init(&f.sink, 22050, 1);
            MainLoopHooks hooks;
            MainLoopHooks_init(&hooks);
            hooks.dialog_action.fn = fx_dialog;
            hooks.dialog_action.ctx = &f;
            hooks.save_game.fn = fx_save;
            hooks.save_game.ctx = &f;
            hooks.quit.fn = fx_quit;
            hooks.quit.ctx = &f;
            MainLoop_init(&f.loop, &f.world.state,
                          MemorySink_as_sink(&f.sink), &hooks);
        } else {
            World_free(&f.world);
        }
    }
    if (!have_disc_world) fx_init(&f, 20261225);
    SimState *s = &f.world.state;
    static const MainPanel kPanels[] = {
        MainPanel_WorldDesign, MainPanel_WorldOptions,
        MainPanel_ClimateLab, MainPanel_Physics,
        MainPanel_Populate, MainPanel_BioLab,
        MainPanel_CensusGraph, MainPanel_None};
    static const int kObjects[] = {
        0x20d, 0x20e, 0x20f, 0x210, 0x211, 0x212, 0x21c, 0x220,
        0x224, 0x2002, 0x2003, 0x2004, 0x2006, 0x2008, 0x2009,
        0x200a, 0xfa0d, 0xfa1b, 0x131a, 0x131b, 0x131c, 0x225};
    long probes = 0;
    for (long i = 0; i < events; ++i) {
        const uint32_t r = rnd();
        switch (r % 10) {
            case 0:
            case 1:
                if (!MainLoop_modal_open(&f.loop))
                    MainLoop_open_panel(
                        &f.loop,
                        kPanels[rnd() % (sizeof kPanels /
                                         sizeof kPanels[0])]);
                break;
            case 2:
            case 3:
            case 4:
            case 5: {
                if (MainLoop_active_panel(&f.loop) ==
                    MainPanel_None)
                    break;
                const int id =
                    kObjects[rnd() % (sizeof kObjects /
                                      sizeof kObjects[0])];
                if ((rnd() % 10) < 7)
                    panel_click(&f, id);
                else
                    panel_click_xy(&f, id,
                                   (int)(rnd() % 700) - 30,
                                   (int)(rnd() % 560) - 30);
                break;
            }
            case 6:
                if (MainLoop_modal_open(&f.loop)) {
                    /* Valid answers only, by kind/style. */
                    int answer = 1;
                    if (f.loop.modal.kind == MainModal_SavePrompt)
                        answer = (rnd() % 2) ? 7 : 2;
                    else if ((f.loop.modal.style & 0xf) == 4)
                        answer = (rnd() % 2) ? 6 : 7;
                    MainLoop_dismiss_modal(&f.loop, answer);
                }
                break;
            case 7:
                MainLoop_on_panel_key(&f.loop, 0x1b);
                break;
            case 8:
                if (!MainLoop_modal_open(&f.loop) &&
                    (rnd() % 4) == 0)
                    MainLoop_show_disaster_dialog(
                        &f.loop, (int)(rnd() % 6));
                break;
            default:
                if ((rnd() % 50) == 0) {
                    s->gThingsToCreate =
                        (int16_t)((int)(rnd() % 9) - 2);
                    f.loop.tutor.state.curr_msg =
                        (rnd() % 3) == 0 ? 0x4f5 : 0;
                    f.loop.tutor.state.menu_installed = true;
                    f.loop.modal.iconic = (rnd() % 4) == 0;
                }
                break;
        }
        /* Per-event invariants. */
        CHECK(f.loop.sim_stop_depth >= 0 &&
                  f.loop.sim_stop_depth <= 4,
              "journey depth sane %d at %ld",
              f.loop.sim_stop_depth, i);
        CHECK(f.loop.modal.queue_count >= 0 &&
                  f.loop.modal.queue_count <= 8,
              "journey queue bounded");
        if (MainLoop_active_panel(&f.loop) ==
            MainPanel_WorldOptions)
            CHECK(f.loop.panel.opt_things >= 1 &&
                      f.loop.panel.opt_things <= 5,
                  "journey opt things sane");
        for (int g = 0; g < 9; ++g)
            CHECK(f.loop.panel.build_gauges[g] == -1 ||
                      (f.loop.panel.build_gauges[g] >= 0 &&
                       f.loop.panel.build_gauges[g] <= 64),
                  "journey gauge sane");
        if (g_failures > 20) break;
        if (have_disc_world && i > 0 && i % 5000 == 0) {
            save_reload_probe(&f);
            ++probes;
        }
    }
    /* Drain: dismiss modals with valid answers, close panel,
     * depth must return to zero (no stuck dialog/stop). */
    for (int step = 0; step < 64 && MainLoop_modal_open(&f.loop);
         ++step) {
        int answer = 1;
        if (f.loop.modal.kind == MainModal_SavePrompt)
            answer = 7;
        else if ((f.loop.modal.style & 0xf) == 4)
            answer = 7;
        MainLoop_dismiss_modal(&f.loop, answer);
    }
    CHECK(!MainLoop_modal_open(&f.loop), "journey drains modals");
    MainLoop_close_panel(&f.loop);
    CHECK(f.loop.sim_stop_depth == 0,
          "journey depth returns to 0 (%d)",
          f.loop.sim_stop_depth);
    if (have_disc_world) {
        save_reload_probe(&f);
        ++probes;
    }
    printf("journey: %ld events, %d builds, %ld save probes\n",
           events, f.build_actions, probes);
    fx_free(&f);
}

/* ---- Disc arm ---- */
static void test_disc(const char *disc) {
    char path[1200];
    snprintf(path, sizeof path, "%s/SIMLIFE/GAMES/BREMSBIZ.LIF",
             disc);
    Fx f;
    memset(&f, 0, sizeof f);
    f.save_ok = true;
    f.real_build = true;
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
    /* Cancel at wipe confirm on the real world: untouched. */
    SimState *s = &f.world.state;
    s->gThingsToCreate = 5;
    const uint64_t digest0 = layer_digest(&f.world);
    const int32_t pop0 = s->gWorldPopulation;
    CHECK(pop0 > 0, "disc population present");
    MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
    panel_click(&f, 0x212);
    MainLoop_dismiss_modal(&f.loop, 7); /* no save */
    CHECK(f.loop.modal.pending ==
              MainModalPending_BuildWipeConfirm,
          "disc wipe confirm");
    MainLoop_dismiss_modal(&f.loop, 7); /* No */
    CHECK(f.build_actions == 0 &&
              layer_digest(&f.world) == digest0 &&
              s->gWorldPopulation == pop0,
          "disc wipe No untouched");
    /* Real partial build + save/reload probe. */
    s->gThingsToCreate = 2;
    MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
    panel_click(&f, 0x212);
    MainLoop_dismiss_modal(&f.loop, 7);
    if (MainLoop_modal_open(&f.loop))
        MainLoop_dismiss_modal(&f.loop, 1);
    CHECK(f.build_actions == 1, "disc partial build");
    CHECK(s->gWorldPopulation == pop0,
          "disc partial keeps population");
    save_reload_probe(&f);
    fx_free(&f);
}

int main(int argc, char **argv) {
    test_build_matrix();
    test_never_mind_matrix();
    test_options_matrix();
    test_corrupt_gauges();
    test_modal_queue();
    test_climate_graph();
    test_mvb_loops(argc > 1 && argv[1][0] ? argv[1] : NULL);
    test_journey(argc > 1 && argv[1][0] ? argv[1] : NULL);
    if (argc > 1 && argv[1][0]) test_disc(argv[1]);
    printf("session30_item4_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
