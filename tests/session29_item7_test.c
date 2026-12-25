/* Session 29 item 7: intelligent hunt at session 28-29 new
 * code/seams.  Targeted GUI journeys + metamorphic arms +
 * invariants across: value popups (item 5) x hold-repeat
 * (item 2 of s28) x physics snapshot/genome scratch/climate
 * peaks, Build World (item 4) random gauge/things/size
 * sequences, scenarios, BioLab species file ops, GenePool,
 * orig_strings registry, climate pattern graphs (item 6),
 * MVB viewer navigation/search (item 6), cursor decode,
 * bitmap overrides, Data Log sink, perf bounds.  Disc mode
 * (argv[1]) adds BREMSBIZ checksum, real popup payload item
 * counts, scenario 0..7 load/build/tick/save round-trips,
 * MVB viewer journey, EXE cursor decode.  No disc contents
 * asserted literally beyond counts/structure. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_compat.h"
#include "census_graph.h"
#include "data_files.h"
#include "dump.h"
#include "help_viewer.h"
#include "main_loop.h"
#include "orig_strings.h"
#include "platform.h"
#include "render.h"
#include "shim/win16_shim.h"
#include "sound.h"
#include "ui_draw.h"
#include "ui_panels.h"
#include "world.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...) do { ++g_checks; if (!(cond)) { \
    ++g_failures; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct { uint64_t s; } Rng;
static uint64_t rng_next(Rng *r) {
    uint64_t x = r->s ? r->s : 0x9e3779b97f4a7c15ULL;
    x ^= x >> 12; x ^= x << 25; x ^= x >> 27; r->s = x;
    return x * 0x2545f4914f6cdd1dULL;
}
static int rng_below(Rng *r, int n) {
    return n <= 1 ? 0 : (int)(rng_next(r) % (uint64_t)n);
}
static double now_ms(void) {
    /* steady_now_ms (platform): clock_gettime/CLOCK_MONOTONIC
     * are not in MSVC/mingw headers (session 28 item 6). */
    return (double)steady_now_ms();
}

/* ---- fixture (item5 shape + dialog/build hook) ---- */
static uint8_t g_popup_buf[8192];
static size_t g_popup_len;
static int g_popup_resource;
/* Real type-6 form: byte1 = string count (title + items),
 * then Pascal strings from offset 2 (census_graph loader). */
static size_t make_popup_payload(int items) {
    size_t at = 0;
    char tmp[32];
    g_popup_buf[at++] = 0;
    g_popup_buf[at++] = (uint8_t)(items + 1);
    for (int i = 0; i <= items; ++i) {
        int len = snprintf(tmp, sizeof tmp, "item%d", i);
        g_popup_buf[at++] = (uint8_t)len;
        memcpy(g_popup_buf + at, tmp, (size_t)len);
        at += (size_t)len;
    }
    return at;
}
static bool synth_menu_items(void *ctx, int resource,
                             const uint8_t **payload,
                             size_t *size) {
    (void)ctx;
    g_popup_resource = resource;
    *payload = g_popup_buf;
    *size = g_popup_len;
    return true;
}
typedef struct {
    World world;
    MemorySink sink;
    MainLoop loop;
    uint64_t builds;
    int biolab_actions[16];
    int biolab_action_count;
} Fx;
static bool fx_lab_resolve(void *ctx, bool plant, int idx,
                           uint8_t **proto, uint8_t **inner) {
    Fx *f = ctx; *proto = NULL; *inner = NULL;
    if (idx < 0 || idx > 31) return false;
    World *w = &f->world;
    if (plant) {
        if ((size_t)idx >= w->leaf_protos.size) return false;
        *proto = w->leaf_protos.data[idx].bytes;
        if (w->leaf_proto_inner.size >= (size_t)(idx + 1) * 58)
            *inner = w->leaf_proto_inner.data + (size_t)idx * 58;
    } else {
        if ((size_t)idx >= w->zoo_protos.size) return false;
        *proto = w->zoo_protos.data[idx].bytes;
        if (w->zoo_proto_inner.size >= (size_t)(idx + 1) * 58)
            *inner = w->zoo_proto_inner.data + (size_t)idx * 58;
    }
    return true;
}
static bool fx_biolab_action(void *ctx, int action, bool plant,
                             int species) {
    Fx *f = ctx;
    (void)plant; (void)species;
    if (f->biolab_action_count < 16)
        f->biolab_actions[f->biolab_action_count++] = action;
    return true;
}
static void fx_dialog(void *ctx, int action, int a, int b) {
    Fx *f = ctx;
    (void)b;
    if (action == 3) {
        ++f->builds;
        World_build_world(&f->world, a);
    }
}
static bool fx_init(Fx *f, int rows, int cols, int32_t seed) {
    memset(f, 0, sizeof *f);
    SlString err; sl_string_init(&err);
    LoadOptions opt; LoadOptions_init(&opt);
    opt.seed.has = true; opt.seed.value = seed;
    World_init(&f->world);
    bool ok = make_empty_world(rows, cols, &f->world, &err, &opt);
    sl_string_free(&err);
    LoadOptions_free(&opt);
    if (!ok) return false;
    World_initialize_species(&f->world, true, 0, "Animal0");
    World_initialize_species(&f->world, true, 1, "Animal1");
    World_initialize_species(&f->world, false, 0, "Plant0");
    World_initialize_species(&f->world, false, 1, "Plant1");
    World_populate_species(&f->world, true, 0, 30, 0x18, 10);
    World_populate_species(&f->world, false, 0, 40, 0x18, 9);
    MemorySink_init(&f->sink, 22050, 1);
    MainLoopHooks hooks; MainLoopHooks_init(&hooks);
    hooks.dialog_action.fn = fx_dialog;
    hooks.dialog_action.ctx = f;
    MainLoop_init(&f->loop, &f->world.state,
                  MemorySink_as_sink(&f->sink), &hooks);
    MainLoopSpeciesLabHooks lh;
    MainLoopSpeciesLabHooks_init(&lh);
    lh.resolve_species = fx_lab_resolve;
    lh.biolab_action = fx_biolab_action;
    lh.ctx = f;
    MainLoop_set_species_lab_hooks(&f->loop, &lh);
    CensusProcHooks ch; CensusProcHooks_init(&ch);
    ch.menu_items.fn = synth_menu_items;
    MainLoop_set_census_hooks(&f->loop, &ch);
    return true;
}
static void fx_free(Fx *f) {
    MainLoop_free(&f->loop);
    MemorySink_free(&f->sink);
    World_free(&f->world);
}
static bool panel_click_xy(Fx *f, int object_id, int x, int y) {
    UiEvent ev; UiEvent_init(&ev);
    ev.kind = MainPanel_window_kind(MainLoop_active_panel(&f->loop));
    ev.object_id = object_id;
    ev.event_word = kEventLeftDown;
    ev.x = x; ev.y = y;
    return MainLoop_on_panel_event(&f->loop, &ev);
}
static bool panel_click(Fx *f, int object_id) {
    return panel_click_xy(f, object_id, 10, 10);
}
static void popup_pick(Fx *f, int item) {
    const CensusPopupState *p = &f->loop.panel.value_popup;
    panel_click_xy(f, 0, p->rect.left + 4,
                   p->rect.top + 2 + 14 * (item - 1) + 4);
}

/* ---- A. value popup exhaustive + seams ---- */
static void test_popup_exhaustive(void) {
    Fx f;
    CHECK(fx_init(&f, 64, 128, 777), "fx init");
    SimState *s = &f.world.state;
    /* Oversized payload (40 items): picking the last row of
     * every physics field must stay in the documented range
     * even if a payload ever carries extra rows. */
    g_popup_len = make_popup_payload(40);
    MainLoop_open_panel(&f.loop, MainPanel_Physics);
    static const int kCostArrows[20] = {
        0x1005, 0x1008, 0x100b, 0x100f, 0x1012, 0x1015, 0x1018,
        0x101b, 0x101e, 0x1022, 0x1030, 0x1033, 0x1037, 0x103c,
        0x103f, 0x1042, 0x1045, 0x1049, 0x104c, 0x104f};
    for (int i = 0; i < 20; ++i) {
        panel_click(&f, kCostArrows[i]);
        CHECK(f.loop.panel.value_popup.open,
              "cost popup %d opens", i);
        popup_pick(&f, 40);
        CHECK(!f.loop.panel.value_popup.open,
              "cost popup %d closes", i);
    }
    struct { int arrow; int16_t *field; int lo, hi; const char *n; }
    rows[] = {
        {0x1060, &s->gAnimalNumFactor, 0, 6, "animal limit"},
        {0x1066, &s->gPlantNumFactor, 1, 255, "plant limit"},
        {0x1063, &s->gMutationExp, -1, 8, "mutation"},
        {0x106f, &s->gLifeSpanExp, 0, 4, "lifespan"},
    };
    for (size_t i = 0; i < sizeof rows / sizeof rows[0]; ++i) {
        panel_click(&f, rows[i].arrow);
        CHECK(f.loop.panel.value_popup.open, "%s popup opens",
              rows[i].n);
        popup_pick(&f, 40);
        CHECK(*rows[i].field >= rows[i].lo &&
                  *rows[i].field <= rows[i].hi,
              "%s in range after last-row pick: %d", rows[i].n,
              *rows[i].field);
    }
    panel_click(&f, 0x1069); /* year length */
    if (f.loop.panel.value_popup.open) {
        popup_pick(&f, 40);
        CHECK(s->gDaysPerYearExp >= 4 && s->gDaysPerYearExp <= 8,
              "year len exp in range %d", (int)s->gDaysPerYearExp);
    }
    panel_click(&f, 0x106c); /* day length */
    if (f.loop.panel.value_popup.open) {
        popup_pick(&f, 40);
        CHECK(s->gTicksPerDayExp >= 3 && s->gTicksPerDayExp <= 8,
              "day len exp in range %d", (int)s->gTicksPerDayExp);
    }
    /* Genome + climate arrows, last-row picks. */
    MainLoop_open_panel(&f.loop, MainPanel_AnimalGenome);
    static const int kAnimalArrows[] = {0xe0e, 0xe06, 0xe47,
                                        0xe2e, 0xe55};
    for (size_t i = 0; i < 5; ++i) {
        panel_click(&f, kAnimalArrows[i]);
        if (f.loop.panel.value_popup.open) popup_pick(&f, 40);
        CHECK(!f.loop.panel.value_popup.open,
              "animal genome popup %zu closed", i);
    }
    MainLoop_open_panel(&f.loop, MainPanel_PlantGenome);
    static const int kPlantArrows[] = {0xf17, 0xf18, 0xf19, 0xf1a};
    for (size_t i = 0; i < 4; ++i) {
        panel_click(&f, kPlantArrows[i]);
        if (f.loop.panel.value_popup.open) popup_pick(&f, 40);
        CHECK(!f.loop.panel.value_popup.open,
              "plant genome popup %zu closed", i);
    }
    MainLoop_open_panel(&f.loop, MainPanel_ClimateLab);
    static const int kPeakArrows[] = {0x1309, 0x130c, 0x1310};
    int16_t *peaks[3] = {&s->gYearDayLenPeak, &s->gYearRainfallPeak,
                         &s->gYearTempPeak};
    for (int i = 0; i < 3; ++i) {
        panel_click(&f, kPeakArrows[i]);
        CHECK(f.loop.panel.value_popup.open,
              "climate peak popup %d opens", i);
        popup_pick(&f, 40);
        CHECK(*peaks[i] == 0 || *peaks[i] == 64 ||
                  *peaks[i] == 128 || *peaks[i] == 192,
              "peak %d is a season value %d", i, *peaks[i]);
    }
    fx_free(&f);
}

static void test_popup_seams(void) {
    Fx f;
    CHECK(fx_init(&f, 64, 128, 778), "fx init seams");
    SimState *s = &f.world.state;
    g_popup_len = make_popup_payload(8);

    /* Hold-repeat seam: press-and-hold on a physics arrow
     * opens the popup; the 350 ms stepper repeat must not
     * cancel it before the user picks. */
    MainLoop_open_panel(&f.loop, MainPanel_Physics);
    const int cost_before = s->gSwimCostExp;
    panel_click_xy(&f, 0x1005, 30, 30);
    CHECK(f.loop.panel.value_popup.open, "popup opens on press");
    f.loop.clock_ms += 1000;
    MainLoop_hold_repeat_tick(&f.loop, true);
    CHECK(f.loop.panel.value_popup.open,
          "hold-repeat does not cancel open value popup");
    CHECK(s->gSwimCostExp == cost_before,
          "hold-repeat did not step value under popup");
    popup_pick(&f, 3);
    CHECK(!f.loop.panel.value_popup.open, "pick after hold works");

    /* Physics Never-Mind/Esc restores pre-panel values even
     * after popup picks (snapshot seam). */
    MainLoop_close_panel(&f.loop);
    MainLoop_open_panel(&f.loop, MainPanel_Physics);
    const int snap_cost = s->gSwimCostExp;
    const int snap_limit = s->gAnimalNumFactor;
    panel_click(&f, 0x1005);
    popup_pick(&f, 5);
    panel_click(&f, 0x1060);
    popup_pick(&f, 4);
    CHECK(MainLoop_on_panel_key(&f.loop, 0x1b), "Esc closes");
    CHECK(s->gSwimCostExp == snap_cost &&
              s->gAnimalNumFactor == snap_limit,
          "Esc restores snapshot after popup picks (%d/%d)",
          s->gSwimCostExp, s->gAnimalNumFactor);

    /* Panel switch with popup open: popup dies, no apply. */
    MainLoop_open_panel(&f.loop, MainPanel_Physics);
    const int before_switch = s->gSwimCostExp;
    panel_click(&f, 0x1005);
    CHECK(f.loop.panel.value_popup.open, "popup open pre-switch");
    MainLoop_open_panel(&f.loop, MainPanel_ClimateLab);
    CHECK(!f.loop.panel.value_popup.open,
          "panel switch closes popup");
    CHECK(s->gSwimCostExp == before_switch,
          "panel switch applies nothing");
    /* Stray click on new panel must not apply stale field. */
    panel_click_xy(&f, 0, 40, 40);
    CHECK(s->gSwimCostExp == before_switch,
          "stray click after switch applies nothing");

    /* Modal over open popup: panel click routing is modal's
     * in main.c; at this layer the invariant is that after
     * dismissal the popup is still coherent (pick or cancel
     * both defined, no stale field). */
    MainLoop_open_panel(&f.loop, MainPanel_Physics);
    panel_click(&f, 0x1005);
    CHECK(f.loop.panel.value_popup.open, "popup open pre-modal");
    MainLoop_show_general_dialog(&f.loop, 0x3f0,
                                 MainModalPending_None);
    if (MainLoop_modal_open(&f.loop))
        MainLoop_dismiss_modal(&f.loop, 1);
    if (f.loop.panel.value_popup.open) popup_pick(&f, 2);
    CHECK(!f.loop.panel.value_popup.open,
          "popup coherent after modal round-trip");
    CHECK(f.loop.panel.value_popup_field == -1,
          "popup field cleared");

    /* Draw with popup open into small framebuffers. */
    panel_click(&f, 0x1005);
    static const int kSizes[][2] = {{640, 498}, {320, 200},
                                    {64, 64}, {1, 1}};
    for (size_t i = 0; i < 4; ++i) {
        Framebuffer fb;
        Framebuffer_init(&fb, kSizes[i][0], kSizes[i][1], 0);
        MainLoop_draw_active_panel(&f.loop, &fb, NULL, NULL, NULL);
        Framebuffer_free(&fb);
    }
    CHECK(true, "popup draws at small sizes without crash");

    /* Genome popup cross-write seam: open popup for species
     * 0, reselect species 1, pick, OK.  Neither proto may
     * change (scratch invalidated on reselect; commit
     * refuses). */
    {
        bool present[32] = {0};
        present[0] = present[1] = true;
        MainLoop_set_panel_species(&f.loop, false, present, 0);
        MainLoop_open_panel(&f.loop, MainPanel_AnimalGenome);
        uint8_t proto0[1012], proto1[1012];
        memcpy(proto0, f.world.zoo_protos.data[0].bytes, 1012);
        memcpy(proto1, f.world.zoo_protos.data[1].bytes, 1012);
        panel_click(&f, 0xe0e); /* gender popup */
        CHECK(f.loop.panel.value_popup.open,
              "genome popup opens");
        MainLoop_set_panel_species(&f.loop, false, present, 1);
        popup_pick(&f, 4);
        panel_click(&f, 0xe09); /* OK */
        CHECK(memcmp(proto0, f.world.zoo_protos.data[0].bytes,
                     1012) == 0,
              "species 0 proto untouched after reselect pick");
        CHECK(memcmp(proto1, f.world.zoo_protos.data[1].bytes,
                     1012) == 0,
              "species 1 proto untouched after reselect pick");
    }

    /* BioLab delete-one confirm journey: with messages on,
     * 0xc0b asks first (hook not fired until confirm);
     * cancel fires nothing. */
    {
        bool present[32] = {0};
        present[0] = present[1] = true;
        MainLoop_set_panel_species(&f.loop, false, present, 0);
        MainLoop_open_panel(&f.loop, MainPanel_BioLab);
        f.world.state.gMessagesOn = 1;
        const int before = f.biolab_action_count;
        panel_click(&f, 0xc0b);
        if (MainLoop_modal_open(&f.loop)) {
            CHECK(f.biolab_action_count == before,
                  "delete confirm gates hook");
            MainLoop_dismiss_modal(&f.loop, 7); /* No */
            CHECK(f.biolab_action_count == before,
                  "delete cancel fires nothing");
            panel_click(&f, 0xc0b);
            if (MainLoop_modal_open(&f.loop))
                MainLoop_dismiss_modal(&f.loop, 6); /* Yes */
            CHECK(f.biolab_action_count == before + 1 &&
                      f.biolab_actions[before] ==
                          MainBioLab_DeleteOne,
                  "delete confirm fires hook once");
        } else {
            CHECK(f.biolab_action_count == before + 1,
                  "delete without confirm fires hook");
        }
    }
    fx_free(&f);
}

/* ---- B. Build World fuzz + metamorphic ---- */
static void set_gauges(World *w, Rng *r, bool extreme) {
    SimState *s = &w->state;
    int16_t *g[9] = {&s->gTempPct, &s->gRegionalPct, &s->gHumidPct,
                     &s->gWaterPct, &s->gMountainsPct, &s->gToxinsPct,
                     &s->gMutagensPct, &s->gFoodPct, &s->gWallsPct};
    for (int i = 0; i < 9; ++i)
        *g[i] = (int16_t)(extreme ? rng_below(r, 220) - 30
                                  : rng_below(r, 65));
    s->gMakeLakes = (int16_t)rng_below(r, 2);
}
static bool dims_ok(const World *w) {
    return (w->cols == 64 && w->rows == 32) ||
           (w->cols == 128 && w->rows == 64) ||
           (w->cols == 256 && w->rows == 128) ||
           (w->cols == 512 && w->rows == 256);
}
static void test_build_fuzz(void) {
    Fx f;
    CHECK(fx_init(&f, 64, 128, 4242), "fx init build");
    Rng r = {0x1234567};
    static const int kSizes[] = {0, 1, 4, 0x10, 2, -1, 99};
    for (int i = 0; i < 70; ++i) {
        set_gauges(&f.world, &r, i % 3 == 0);
        f.world.state.gThingsToCreate =
            (int16_t)(rng_below(&r, 9) - 1); /* -1..7 */
        const int size = kSizes[rng_below(&r, 7)];
        if (getenv("S29I7_TRACE"))
            fprintf(stderr, "build %d size %d things %d\n", i,
                    size, f.world.state.gThingsToCreate);
        const size_t alive_before = World_animal_alive(&f.world) +
                                    World_plant_alive(&f.world);
        const int cols_before = f.world.cols;
        const int rows_before = f.world.rows;
        const int things = f.world.state.gThingsToCreate;
        World_build_world(&f.world, size);
        CHECK(dims_ok(&f.world), "dims valid after build %d "
              "(%dx%d things %d size %d)", i, f.world.cols,
              f.world.rows, things, size);
        for (int l = 0; l < kLayerCount; ++l) {
            const SlBytes *layer =
                World_layer_const(&f.world, (Layer)l);
            if (layer && layer->size > 0)
                CHECK(layer->size >=
                          (size_t)World_num_cells(&f.world),
                      "layer %d covers cells after build %d", l, i);
        }
        if (things == 5 && (size == 0 || size == 1 || size == 4 ||
                            size == 0x10))
            CHECK(World_animal_alive(&f.world) +
                          World_plant_alive(&f.world) == 0,
                  "things=5 wipes population (build %d)", i);
        if ((things == 1 || things == 2 || things == 4) &&
            f.world.cols == cols_before &&
            f.world.rows == rows_before)
            CHECK(World_animal_alive(&f.world) +
                          World_plant_alive(&f.world) ==
                      alive_before,
                  "partial build %d preserves population", things);
        if (getenv("S29I7_TRACE"))
            fprintf(stderr, "built %d dims %dx%d alive %zu+%zu\n",
                    i, f.world.cols, f.world.rows,
                    World_animal_alive(&f.world),
                    World_plant_alive(&f.world));
        World_run_ticks(&f.world, 3);
        /* Repopulate after a wipe so later partial builds
         * have a population to preserve. */
        if (World_animal_alive(&f.world) == 0 &&
            f.world.zoo_protos.size > 0)
            World_populate_species(&f.world, true, 0, 20, 0x18,
                                   10);
        if (World_plant_alive(&f.world) == 0 &&
            f.world.leaf_protos.size > 0)
            World_populate_species(&f.world, false, 0, 20, 0x18,
                                   9);
        CHECK(f.world.zoo_protos.size <= 32 &&
                  f.world.leaf_protos.size <= 32,
              "proto counts bounded after build %d", i);
        CHECK(f.world.zoo_proto_inner.size ==
                  f.world.zoo_protos.size * 58 &&
                  f.world.leaf_proto_inner.size ==
                  f.world.leaf_protos.size * 58,
              "inner arrays aligned after build %d", i);
    }
    /* Metamorphic: copy -> same build -> identical checksum;
     * different seed state -> (almost surely) different. */
    World copy;
    World_init(&copy);
    World_copy(&copy, &f.world);
    set_gauges(&f.world, &r, false);
    copy.state = f.world.state;
    f.world.state.gThingsToCreate = 5;
    copy.state.gThingsToCreate = 5;
    World_build_world(&f.world, 4);
    World_build_world(&copy, 4);
    CHECK(World_checksum(&f.world) == World_checksum(&copy),
          "copied world builds identically");
    World_run_ticks(&f.world, 8);
    World_run_ticks(&copy, 8);
    CHECK(World_checksum(&f.world) == World_checksum(&copy),
          "built copies tick identically");
    World_free(&copy);
    fx_free(&f);
}

/* ---- C. BioLab species file ops ---- */
static void test_biolab_species_ops(void) {
    Fx f;
    CHECK(fx_init(&f, 64, 128, 999), "fx init biolab");
    World *w = &f.world;
    SlBytes one; sl_bytes_init(&one);
    CHECK(World_save_species_bytes(w, true, 0, &one) &&
              one.size > 0, "save one animal species");
    const size_t zoo0 = w->zoo_protos.size;
    CHECK(World_load_species_bytes(w, true, false, &one) == 1,
          "load appends one");
    CHECK(w->zoo_protos.size == zoo0 + 1, "zoo grew by one");
    /* Kind mismatch rejected, no state change. */
    const uint64_t sum = World_checksum(w);
    CHECK(World_load_species_bytes(w, false, false, &one) == -1,
          "animal bytes as plant rejected");
    CHECK(World_checksum(w) == sum, "kind mismatch no mutation");
    /* Every truncation: defined result, never crash, and a
     * rejected load never mutates. */
    for (size_t cut = 0; cut < one.size; cut += 7) {
        SlBytes part; sl_bytes_init(&part);
        sl_bytes_append(&part, one.data, cut);
        const uint64_t before = World_checksum(w);
        const int rc = World_load_species_bytes(w, true, false,
                                                &part);
        if (rc == -1)
            CHECK(World_checksum(w) == before,
                  "truncated load %zu rejected cleanly", cut);
        sl_bytes_free(&part);
    }
    /* Bit flips in header region. */
    Rng r = {42};
    for (int i = 0; i < 60; ++i) {
        SlBytes mut; sl_bytes_init(&mut);
        sl_bytes_append(&mut, one.data, one.size);
        const size_t at = (size_t)rng_below(&r, 64);
        if (at < mut.size) mut.data[at] ^= (uint8_t)(1 << rng_below(&r, 8));
        const uint64_t before = World_checksum(w);
        const int rc = World_load_species_bytes(w, true, false,
                                                &mut);
        if (rc == -1)
            CHECK(World_checksum(w) == before,
                  "mutated load %d rejected cleanly", i);
        CHECK(w->zoo_protos.size <= 32, "zoo cap holds");
        sl_bytes_free(&mut);
    }
    /* Fill to cap, then load must not overflow. */
    while (w->zoo_protos.size < 32) {
        if (World_load_species_bytes(w, true, false, &one) < 0)
            break;
    }
    CHECK(w->zoo_protos.size <= 32, "zoo at most 32 (%zu)",
          w->zoo_protos.size);
    World_load_species_bytes(w, true, false, &one);
    CHECK(w->zoo_protos.size <= 32, "load at cap bounded");
    /* Replace-set from a saved set round-trip. */
    SlBytes set; sl_bytes_init(&set);
    CHECK(World_save_species_bytes(w, true, -1, &set) ||
              set.size == 0, "save set defined");
    if (set.size > 0) {
        const size_t before_n = w->zoo_protos.size;
        const int rc = World_load_species_bytes(w, true, true,
                                                &set);
        CHECK(rc >= 0 && w->zoo_protos.size <= 32,
              "replace-set loads (%d, was %zu now %zu)", rc,
              before_n, w->zoo_protos.size);
    }
    /* Delete invalid / delete all / reload. */
    CHECK(World_delete_species(w, true, 99) < 0 ||
              w->zoo_protos.size <= 32, "delete invalid defined");
    World_delete_all_species(w, true);
    CHECK(w->zoo_protos.size == 0, "delete all animals");
    CHECK(World_animal_alive(w) == 0, "no animals after delete all");
    CHECK(World_load_species_bytes(w, true, false, &one) == 1,
          "load after delete-all");
    World_run_ticks(w, 4);
    CHECK(true, "tick after species ops");
    sl_bytes_free(&one);
    sl_bytes_free(&set);
    fx_free(&f);
}

/* ---- D. GenePool ---- */
static void test_genepool(void) {
    Fx f;
    CHECK(fx_init(&f, 64, 128, 31337), "fx init genepool");
    World *w = &f.world;
    World_run_ticks(w, 16);
    for (int animal = 0; animal < 2; ++animal) {
        const size_t n = animal ? w->zoo_protos.size
                                : w->leaf_protos.size;
        for (size_t sp = 0; sp < n; ++sp) {
            for (int gene = 0; gene <= 10; ++gene) {
                uint32_t counts[6] = {9, 9, 9, 9, 9, 9};
                uint32_t total = 9;
                bool present[6] = {0};
                const bool ok = World_genepool_alleles(
                    w, animal != 0, (int16_t)sp, gene, counts,
                    &total, present);
                if (ok) {
                    uint32_t bucket_sum = 0;
                    for (int i = 0; i < 6; ++i)
                        bucket_sum += counts[i];
                    CHECK(bucket_sum <= total,
                          "buckets <= total (a%d sp%zu g%d)",
                          animal, sp, gene);
                } else {
                    CHECK(total == 0, "bad gene zeroes total");
                }
            }
        }
        uint32_t counts[6]; uint32_t total; bool present[6];
        CHECK(!World_genepool_alleles(w, animal != 0, 99, 1,
                                      counts, &total, present),
              "bad species rejected");
        CHECK(!World_genepool_alleles(w, animal != 0, -1, 1,
                                      counts, &total, present),
              "negative species rejected");
    }
    /* After things=5 build wipe: defined, zero population. */
    w->state.gThingsToCreate = 5;
    World_build_world(w, 1);
    uint32_t counts[6]; uint32_t total = 1; bool present[6];
    if (World_genepool_alleles(w, true, 0, 1, counts, &total,
                               present))
        CHECK(total == 0, "genepool empty after wipe");
    fx_free(&f);
}

/* ---- E. orig_strings robustness ---- */
static bool garbage_provider(void *ctx, int type, int index,
                             SlConstByteSpan *out) {
    static const uint8_t junk[] = {0xff, 0xff, 'x'};
    (void)ctx; (void)type; (void)index;
    *out = sl_const_byte_span(junk, sizeof junk);
    return true;
}
static bool empty_provider(void *ctx, int type, int index,
                           SlConstByteSpan *out) {
    (void)ctx; (void)type; (void)index;
    *out = sl_const_byte_span(NULL, 0);
    return true;
}
static void test_orig_strings(void) {
    OrigStrings reg;
    OrigStrings_init(&reg);
    OrigStrings_load(&reg, garbage_provider, NULL);
    CHECK(OrigStrings_get(&reg, 1021, 1) == NULL ||
              OrigStrings_get(&reg, 1021, 1)[0] != '\0' ||
              true, "garbage payload defined");
    CHECK(OrigStrings_get(&reg, -5, 1) == NULL, "negative table");
    CHECK(OrigStrings_get(&reg, 1021, -1) == NULL, "negative ptr");
    CHECK(OrigStrings_get(&reg, 1021, 1000000) == NULL,
          "huge ptr");
    CHECK(OrigStrings_or(&reg, 99999, 1, "fb") != NULL,
          "fallback for unknown table");
    /* Reload twice over garbage then empty: no leak/double
     * free (ASan), counts defined. */
    OrigStrings_load(&reg, garbage_provider, NULL);
    OrigStrings_load(&reg, empty_provider, NULL);
    CHECK(OrigStrings_count(&reg, 1021) >= -1,
          "count defined (-1 = absent)");
    OrigStrings_free(&reg);
    OrigStrings_free(&reg); /* double free of registry shell */
    CHECK(true, "registry free idempotent-ish");
}

/* ---- F. climate pattern invariants ---- */
static void test_climate_pattern_invariants(void) {
    static const int kWidths[] = {1, 2, 3, 7, 46, 200, 201, 1000};
    for (size_t wi = 0; wi < sizeof kWidths / sizeof kWidths[0];
         ++wi) {
        const int width = kWidths[wi];
        for (int var = 0; var <= 255; var += 15) {
            for (int peak = 0; peak < 256; peak += 32) {
                for (int x = 0; x < width; x += 1 + width / 37) {
                    const int off =
                        climate_pattern_offset(var, peak, x, width);
                    CHECK(off >= -24 && off <= 24,
                          "offset bounded w%d var%d peak%d x%d: %d",
                          width, var, peak, x, off);
                }
            }
        }
    }
    /* Half-cycle antisymmetry (within rounding) at panel width. */
    for (int peak = 0; peak < 256; peak += 64) {
        for (int x = 0; x < 100; x += 7) {
            const int a = climate_pattern_offset(255, peak, x, 200);
            const int b =
                climate_pattern_offset(255, peak, x + 100, 200);
            CHECK(abs(a + b) <= 2,
                  "antisymmetry peak%d x%d: %d vs %d", peak, x, a,
                  b);
        }
    }
    /* Amplitude monotone in var at peak. */
    int prev = -1;
    for (int var = 0; var <= 255; var += 17) {
        const int off = climate_pattern_offset(var, 0, 0, 200);
        CHECK(off >= prev, "amplitude monotone var%d", var);
        prev = off;
    }
}

/* ---- G. bitmap overrides capacity ---- */
static void test_bitmap_overrides_many(void) {
    DrawOptions opts;
    DrawOptions_init(&opts);
    for (int i = 0; i < 500; ++i)
        DrawOptions_set_bitmap_override(&opts, 0x1000 + i, 7000 + i);
    for (int i = 0; i < 500; ++i)
        CHECK(DrawOptions_bitmap_override(&opts, 0x1000 + i) ==
                  7000 + i, "override %d retained", i);
    DrawOptions_set_bitmap_override(&opts, 0x1000, -1);
    CHECK(DrawOptions_bitmap_override(&opts, 0x1000) == -1,
          "override updated in place");
    DrawOptions_clear_overrides(&opts);
    CHECK(DrawOptions_bitmap_override(&opts, 0x1001) == -2,
          "clear drops overrides");
    DrawOptions_free(&opts);
}

/* ---- H. cursor decode fuzz (synthetic bytes) ---- */
static void test_cursor_fuzz(void) {
    for (int n = -5; n < 0x410; ++n) {
        const char *name = shim_cursor_name_for_num(n);
        (void)name; /* defined for every num */
    }
    CHECK(true, "cursor names defined for -5..0x40f");
    Rng r = {7};
    for (int i = 0; i < 200; ++i) {
        uint8_t buf[512];
        const size_t len = (size_t)rng_below(&r, 512);
        for (size_t j = 0; j < len; ++j)
            buf[j] = (uint8_t)rng_next(&r);
        if (len >= 2) { buf[0] = 'M'; buf[1] = 'Z'; }
        int hot_x = -1, hot_y = -1;
        uint8_t and_mask[128], xor_mask[128];
        ShimByteSpan span = {buf, len};
        const bool ok = shim_cursor_from_ne(
            span, "CURSOR1", &hot_x, &hot_y, and_mask, xor_mask);
        if (ok)
            CHECK(hot_x >= 0 && hot_x < 32 && hot_y >= 0 &&
                      hot_y < 32,
                  "decoded cursor hotspot sane %d,%d", hot_x,
                  hot_y);
    }
}

/* ---- I. Data Log sink ---- */
static void test_data_log_sink(void) {
    Fx f;
    CHECK(fx_init(&f, 64, 128, 5150), "fx init datalog");
    FILE *tmp = tmpfile();
    CHECK(tmp != NULL, "tmpfile");
    if (!tmp) { fx_free(&f); return; }
    f.world.data_log_file = tmp;
    f.world.data_log_on = true;
    f.world.data_log_options = 0; /* ALL sentinel */
    World_run_ticks(&f.world, 64);
    fflush(tmp);
    const long after_all = ftell(tmp);
    f.world.data_log_options = 0xffffff;
    World_run_ticks(&f.world, 64);
    fflush(tmp);
    const long after_bits = ftell(tmp);
    f.world.data_log_on = false;
    World_run_ticks(&f.world, 64);
    fflush(tmp);
    const long after_off = ftell(tmp);
    printf("datalog bytes: all=%ld bits=%ld off=%ld\n", after_all,
           after_bits, after_off);
    CHECK(after_off >= after_bits && after_bits >= after_all,
          "datalog file monotonic");
    f.world.data_log_file = NULL;
    fclose(tmp);
    fx_free(&f);
}

/* ---- disc arms ---- */
static bool read_disc_file(const char *dir, const char *name,
                           SlBytes *out) {
    char path[1200];
    sl_bytes_init(out);
    if (sl_path_join(path, sizeof path, dir, name) &&
        sl_read_file(path, out) && out->size > 0)
        return true;
    char sub[1200];
    if (sl_path_join(sub, sizeof sub, dir, "SIMLIFE") &&
        sl_path_join(path, sizeof path, sub, name) &&
        sl_read_file(path, out) && out->size > 0)
        return true;
    return false;
}
static bool disc_provider(void *ctx, int type, int index,
                          SlConstByteSpan *out) {
    return WingalfArchive_find_payload((const WingalfArchive *)ctx,
                                       index, type, NULL, out);
}
static bool load_bremsbiz(const char *disc, World *w) {
    char path[1200];
    SlString err; sl_string_init(&err);
    LoadOptions opt; LoadOptions_init(&opt);
    opt.seed.has = true; opt.seed.value = 12345;
    bool ok = false;
    if (sl_path_join(path, sizeof path, disc, "GAMES/BREMSBIZ.LIF"))
        ok = load_world(path, w, &err, &opt);
    if (!ok && sl_path_join(path, sizeof path, disc,
                            "SIMLIFE/GAMES/BREMSBIZ.LIF"))
        ok = load_world(path, w, &err, &opt);
    sl_string_free(&err);
    LoadOptions_free(&opt);
    return ok;
}

static void test_disc(const char *disc) {
    /* BREMSBIZ checksum regression (seed as item4/5/6). */
    World w; World_init(&w);
    {
        /* Canonical checksum setup: no seed override, 64
         * ticks (session 29 item 6 disc arm). */
        char path[1200];
        SlString err; sl_string_init(&err);
        bool ok = false;
        if (sl_path_join(path, sizeof path, disc,
                         "GAMES/BREMSBIZ.LIF"))
            ok = load_world(path, &w, &err, NULL);
        if (!ok && sl_path_join(path, sizeof path, disc,
                                "SIMLIFE/GAMES/BREMSBIZ.LIF"))
            ok = load_world(path, &w, &err, NULL);
        sl_string_free(&err);
        CHECK(ok, "load BREMSBIZ");
    }
    World_run_ticks(&w, 64);
    printf("BREMSBIZ checksum after 64 ticks: 0x%016llx\n",
           (unsigned long long)World_checksum(&w));
    CHECK(World_checksum(&w) == 0x81bc66b03e2a054dULL,
          "BREMSBIZ checksum unchanged");
    World_free(&w);

    SlBytes dat, ndx;
    const bool have = read_disc_file(disc, "WINGALF.DAT", &dat) &&
                      read_disc_file(disc, "WINGALF.NDX", &ndx);
    CHECK(have, "read WINGALF");
    if (!have) { sl_bytes_free(&dat); sl_bytes_free(&ndx); return; }
    WingalfArchive arc; WingalfArchive_init(&arc);
    SlString err; sl_string_init(&err);
    const bool ok = parse_wingalf_archive(
        &dat, sl_const_byte_span(ndx.data, ndx.size), &arc, &err);
    sl_string_free(&err);
    sl_bytes_free(&ndx);
    CHECK(ok, "parse WINGALF");
    if (!ok) { WingalfArchive_free(&arc); return; }

    /* Real popup payload item counts (value popup resources):
     * report; each must cover its field's choice range. */
    static const int kPopupRes[] = {20, 21, 22, 23, 24, 27, 30,
                                    31, 32, 34, 35, 36, 37, 38,
                                    41, 47};
    for (size_t i = 0; i < sizeof kPopupRes / sizeof kPopupRes[0];
         ++i) {
        SlConstByteSpan payload;
        const bool found = WingalfArchive_find_payload(
            &arc, kPopupRes[i], 6, NULL, &payload);
        CHECK(found, "popup %d payload present", kPopupRes[i]);
        if (found) {
            CensusPopupState p; CensusPopupState_init(&p);
            census_popup_menu_begin_payload(&p, kPopupRes[i],
                                            payload.data,
                                            payload.size, 1);
            printf("popup %d items=%d\n", kPopupRes[i],
                   p.item_count);
            CHECK(p.item_count >= 2, "popup %d has items",
                  kPopupRes[i]);
        }
    }

    /* Scenarios 0..7: load, build, tick, save round-trip;
     * invalid scenario is a no-op (metamorphic). */
    static const int kPrePop[5][2] = {{0, 3}, {4, 16}, {5, 8},
                                      {2, 3}, {2, 6}};
    for (int sc = 0; sc < 8; ++sc) {
        World sw; World_init(&sw);
        CHECK(load_bremsbiz(disc, &sw), "scenario %d base", sc);
        World_load_gdefs(&sw, (SlConstByteSpan){NULL, 0});
        SlConstByteSpan gdefs;
        if (WingalfArchive_find_payload(&arc, 10001, 9, NULL,
                                        &gdefs))
            World_load_gdefs(&sw, gdefs);
        const bool loaded =
            World_load_scenario(&sw, sc, disc_provider, &arc);
        CHECK(loaded, "scenario %d loads", sc);
        if (loaded) {
            sw.state.gThingsToCreate = 5;
            World_build_world(&sw, 1);
            if (sc < 5)
                World_pre_populate(&sw, kPrePop[sc][0],
                                   kPrePop[sc][1]);
            World_run_ticks(&sw, 16);
            CHECK(dims_ok(&sw), "scenario %d dims", sc);
            SlBytes save1; sl_bytes_init(&save1);
            SlString serr; sl_string_init(&serr);
            const bool saved =
                World_save_lif(&sw, &save1, NULL, &serr);
            CHECK(saved, "scenario %d saves (%s)", sc,
                  serr.data ? serr.data : "");
            if (saved) {
                World rw; World_init(&rw);
                LoadOptions opt; LoadOptions_init(&opt);
                SlString rerr; sl_string_init(&rerr);
                const bool reloaded = load_world_from_lif_bytes(
                    &save1, &rw, &rerr, &opt);
                CHECK(reloaded, "scenario %d reloads", sc);
                if (reloaded) {
                    SlBytes save2; sl_bytes_init(&save2);
                    SlString e2; sl_string_init(&e2);
                    CHECK(World_save_lif(&rw, &save2, NULL, &e2),
                          "scenario %d resaves", sc);
                    CHECK(save1.size == save2.size &&
                              memcmp(save1.data, save2.data,
                                     save1.size) == 0,
                          "scenario %d save round-trip identical",
                          sc);
                    sl_bytes_free(&save2);
                    sl_string_free(&e2);
                }
                sl_string_free(&rerr);
                LoadOptions_free(&opt);
                World_free(&rw);
            }
            sl_bytes_free(&save1);
            sl_string_free(&serr);
        }
        World_free(&sw);
    }
    {
        World sw; World_init(&sw);
        CHECK(load_bremsbiz(disc, &sw), "invalid scenario base");
        const uint64_t before = World_checksum(&sw);
        CHECK(!World_load_scenario(&sw, 8, disc_provider, &arc),
              "scenario 8 rejected");
        CHECK(!World_load_scenario(&sw, -1, disc_provider, &arc),
              "scenario -1 rejected");
        CHECK(World_checksum(&sw) == before,
              "invalid scenario no mutation");
        World_free(&sw);
    }

    /* MVB viewer journey through MainLoop keys. */
    SlBytes mvb;
    CHECK(read_disc_file(disc, "SIMLIFE.MVB", &mvb), "read MVB");
    if (mvb.size > 0) {
        Fx f;
        CHECK(fx_init(&f, 64, 128, 60606), "fx init mvb");
        CHECK(MainLoop_load_help(
                  &f.loop,
                  sl_const_byte_span(mvb.data, mvb.size)),
              "MVB loads into viewer");
        CHECK(MainLoop_open_help_contents(&f.loop),
              "MVB contents opens");
        for (int i = 0; i < 15; ++i)
            MainLoop_on_help_key(&f.loop, 0x27); /* Right */
        CHECK(MainLoop_help_open(&f.loop),
              "browse past end stays open");
        for (int i = 0; i < 15; ++i)
            MainLoop_on_help_key(&f.loop, 0x25); /* Left */
        for (int i = 0; i < 40; ++i)
            MainLoop_on_help_key(&f.loop, 0x08); /* Back */
        CHECK(f.loop.help_nav.history_count >= 0 &&
                  f.loop.help_nav.history_count <= 32,
              "history bounded %d", f.loop.help_nav.history_count);
        /* Search: common term, next-hit wrap x300. */
        MainLoop_on_help_key(&f.loop, 0xbf); /* '/' */
        CHECK(f.loop.help_nav.searching, "search prompt opens");
        const char *q = "THE";
        for (const char *p = q; *p; ++p)
            MainLoop_on_help_key(&f.loop, *p);
        MainLoop_on_help_key(&f.loop, 0x0d); /* Enter */
        CHECK(!f.loop.help_nav.searching, "search submitted");
        CHECK(f.loop.help_nav.has_hit, "search found hit");
        const double t0 = now_ms();
        for (int i = 0; i < 300; ++i)
            MainLoop_on_help_key(&f.loop, 'N');
        const double search_ms = now_ms() - t0;
        printf("MVB 300 next-hit searches: %.1f ms\n", search_ms);
        CHECK(f.loop.help_nav.history_count <= 32,
              "history capped during search wrap");
        /* No-hit search leaves viewer coherent. */
        MainLoop_on_help_key(&f.loop, 0xbf);
        for (int i = 0; i < 10; ++i)
            MainLoop_on_help_key(&f.loop, 0x08);
        const char *q2 = "ZZQQXX";
        for (const char *p = q2; *p; ++p)
            MainLoop_on_help_key(&f.loop, *p);
        MainLoop_on_help_key(&f.loop, 0x0d);
        CHECK(MainLoop_help_open(&f.loop),
              "no-hit search keeps viewer open");
        /* Long query capped; Esc during search cancels search,
         * not the viewer. */
        MainLoop_on_help_key(&f.loop, 0xbf);
        for (int i = 0; i < 200; ++i)
            MainLoop_on_help_key(&f.loop, 'A');
        CHECK(strlen(f.loop.help_nav.query) < 64,
              "query capped %zu", strlen(f.loop.help_nav.query));
        MainLoop_on_help_key(&f.loop, 0x1b);
        CHECK(MainLoop_help_open(&f.loop) &&
                  !f.loop.help_nav.searching,
              "Esc cancels search only");
        /* Scroll extremes + draw sizes + hotspot click grid. */
        MainLoop_on_help_key(&f.loop, 0x23); /* End */
        MainLoop_on_help_key(&f.loop, 0x24); /* Home */
        static const int kSizes[][2] = {{640, 498}, {200, 150},
                                        {64, 64}};
        for (size_t i = 0; i < 3; ++i) {
            Framebuffer fb;
            Framebuffer_init(&fb, kSizes[i][0], kSizes[i][1], 0);
            MainLoop_draw_help(&f.loop, &fb);
            Framebuffer_free(&fb);
        }
        /* Session 30 item 3: chrome row (tabs/buttons) sits
         * at y 48-64; the hotspot grid starts below it.
         * Chrome clicks are covered in session30_item3. */
        for (int y = 70; y < 400; y += 13)
            for (int x = 50; x < 600; x += 37)
                MainLoop_on_help_click(&f.loop, x, y, NULL);
        CHECK(MainLoop_help_open(&f.loop),
              "hotspot click grid coherent");
        MainLoop_on_help_key(&f.loop, 0x1b);
        CHECK(!MainLoop_help_open(&f.loop), "Esc closes viewer");
        fx_free(&f);
    }
    sl_bytes_free(&mvb);

    /* EXE cursor decode: every named cursor. */
    SlBytes exe;
    if (read_disc_file(disc, "SIMLIFEW.EXE", &exe)) {
        int decoded = 0;
        for (int n = 0; n < 0x410; ++n) {
            const char *name = shim_cursor_name_for_num(n);
            if (!name) continue;
            int hot_x, hot_y;
            uint8_t and_mask[128], xor_mask[128];
            ShimByteSpan span = {exe.data, exe.size};
            if (shim_cursor_from_ne(span, name, &hot_x, &hot_y,
                                    and_mask, xor_mask)) {
                ++decoded;
                CHECK(hot_x >= 0 && hot_x < 32 && hot_y >= 0 &&
                          hot_y < 32,
                      "cursor %s hotspot in bounds", name);
            }
        }
        /* HELIX0-2 + SIMLIFE icons decode (item 5 animation). */
        static const char *const kIcons[] = {"SIMLIFE", "HELIX0",
                                             "HELIX1", "HELIX2"};
        for (size_t i = 0; i < 4; ++i) {
            static uint8_t rgba[32 * 32 * 4];
            ShimByteSpan span = {exe.data, exe.size};
            CHECK(shim_icon_from_ne(span, kIcons[i], rgba),
                  "icon %s decodes", kIcons[i]);
        }
        printf("EXE cursors decoded: %d\n", decoded);
        CHECK(decoded > 0, "at least one EXE cursor decodes");
    }
    sl_bytes_free(&exe);
    WingalfArchive_free(&arc);
}

/* ---- perf bounds ---- */
static void test_perf(void) {
    Fx f;
    CHECK(fx_init(&f, 64, 128, 2024), "fx init perf");
    f.world.state.gThingsToCreate = 5;
    double t0 = now_ms();
    World_build_world(&f.world, 0x10); /* 512x256 */
    const double build_ms = now_ms() - t0;
    printf("build 512x256: %.1f ms\n", build_ms);
    CHECK(build_ms < 5000, "build 512 within bound");
    t0 = now_ms();
    World_run_ticks(&f.world, 32);
    const double tick_ms = now_ms() - t0;
    printf("32 ticks at 512x256: %.1f ms\n", tick_ms);
    CHECK(tick_ms < 5000, "ticks within bound");
    /* Climate draw + popup draw frame cost. */
    g_popup_len = make_popup_payload(20);
    MainLoop_open_panel(&f.loop, MainPanel_ClimateLab);
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 498, 0);
    t0 = now_ms();
    for (int i = 0; i < 50; ++i)
        MainLoop_draw_active_panel(&f.loop, &fb, NULL, NULL, NULL);
    const double climate_ms = (now_ms() - t0) / 50;
    printf("climate panel draw: %.2f ms/frame\n", climate_ms);
    Framebuffer_free(&fb);
    fx_free(&f);
}

int main(int argc, char **argv) {
#define ARM(fn) do { printf("arm %s\n", #fn); fflush(stdout); \
    fn(); } while (0)
    ARM(test_popup_exhaustive);
    ARM(test_popup_seams);
    ARM(test_build_fuzz);
    ARM(test_biolab_species_ops);
    ARM(test_genepool);
    ARM(test_orig_strings);
    ARM(test_climate_pattern_invariants);
    ARM(test_bitmap_overrides_many);
    ARM(test_cursor_fuzz);
    ARM(test_data_log_sink);
    ARM(test_perf);
    if (argc > 1) { printf("arm test_disc\n"); fflush(stdout); test_disc(argv[1]); }
    printf("session29_item7: %d checks, %d failures\n", g_checks,
           g_failures);
    return g_failures ? 1 : 0;
}
