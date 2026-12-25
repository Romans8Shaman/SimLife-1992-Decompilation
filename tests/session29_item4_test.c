/* Session 29 item 4: Build World terrain generation.
 *
 * Determinism (same seed/params -> identical layers + RNG
 * state), parameter sensitivity (seed, mountains, water,
 * artifacts, climate gauges), thingsToCreate phases 1..5
 * (partial phases preserve population and untouched layers),
 * dialog Cancel discards / Make It So converts things on size
 * change, all four size codes, edge gauges, option-key
 * PrePopulate, tick-after-build, and (disc mode) save/reload
 * of a built + resized world with the BREMSBIZ checksum
 * regression.  argv[1] = disc dir (optional).
 */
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
    h ^= (uint64_t)(uint32_t)w->cols << 32 | (uint32_t)w->rows;
    return h;
}
static bool layers_equal(const World *a, const World *b) {
    if (a->cols != b->cols || a->rows != b->rows) return false;
    for (int i = 0; i < kLayerCount; ++i) {
        if (a->layers[i].size != b->layers[i].size) return false;
        if (a->layers[i].size &&
            memcmp(a->layers[i].data, b->layers[i].data,
                   a->layers[i].size) != 0)
            return false;
    }
    return true;
}
static long count_alt_above8(const World *w) {
    const SlBytes *pres = &w->layers[kCellHi1];
    long n = 0;
    for (size_t i = 0; i < pres->size; ++i)
        if ((pres->data[i] & 0x78) > 8) ++n;
    return n;
}
static long count_water(const World *w) {
    const SlBytes *lo = &w->layers[kCellLo];
    long n = 0;
    for (size_t i = 0; i < lo->size; ++i)
        if (lo->data[i] & 0xc0) ++n;
    return n;
}
static long count_artifact(const World *w, int kind) {
    const SlBytes *pres = &w->layers[kCellHi1];
    long n = 0;
    for (size_t i = 0; i < pres->size; ++i)
        if ((pres->data[i] & 7) == kind) ++n;
    return n;
}

/* Synthetic 128x64 (size 1) world, 2 animal + 2 plant species
 * populated, mid gauges.  Caller frees. */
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
    s->gTempPct = 32; s->gRegionalPct = 32; s->gHumidPct = 32;
    s->gWaterPct = 32; s->gMountainsPct = 32; s->gToxinsPct = 32;
    s->gMutagensPct = 32; s->gFoodPct = 32; s->gWallsPct = 32;
    World_initialize_species(w, true, 0, "Animal0");
    World_initialize_species(w, true, 1, "Animal1");
    World_initialize_species(w, false, 0, "Plant0");
    World_initialize_species(w, false, 1, "Plant1");
    World_populate_species(w, true, 0, 20, 0x18, 10);
    World_populate_species(w, false, 0, 20, 0x18, 9);
    SimRng_set_qrand_seed(&w->rng, seed);
    return true;
}
static void build_seeded(World *w, int32_t seed, int size) {
    SimRng_set_qrand_seed(&w->rng, seed);
    World_build_world(w, size);
}

static void test_determinism_and_params(void) {
    World a, b;
    CHECK(make_world(&a, 12345), "make a");
    CHECK(make_world(&b, 12345), "make b");
    build_seeded(&a, 777, 1);
    build_seeded(&b, 777, 1);
    CHECK(layers_equal(&a, &b),
          "same seed/params -> identical layers");
    CHECK(MsCrtRand_raw_seed(SimRng_crt(&a.rng)) ==
              MsCrtRand_raw_seed(SimRng_crt(&b.rng)),
          "same seed/params -> identical RNG state");
    CHECK(a.state.gWorldPopulation == 0,
          "things=5 wipes population (%d)",
          a.state.gWorldPopulation);
    CHECK(a.zoo_protos.size == 2 && a.leaf_protos.size == 2,
          "species protos retained after wipe");
    CHECK(count_alt_above8(&a) > 0, "mountains raised terrain");
    CHECK(count_water(&a) > 0, "rivers/lakes placed water");
    const uint64_t base = layer_digest(&a);

    /* Different seed -> different terrain. */
    build_seeded(&b, 778, 1);
    CHECK(layer_digest(&b) != base, "seed affects terrain");

    /* Mountains 0: flat altitude 8 everywhere; 64: raised. */
    a.state.gMountainsPct = 0;
    build_seeded(&a, 777, 1);
    CHECK(count_alt_above8(&a) == 0,
          "mountains=0 flat (%ld)", count_alt_above8(&a));
    a.state.gMountainsPct = 64;
    build_seeded(&a, 777, 1);
    const long raised64 = count_alt_above8(&a);
    CHECK(raised64 > 0, "mountains=64 raised (%ld)", raised64);

    /* Water 0: no water bits; 64: water present. */
    a.state.gMountainsPct = 32;
    a.state.gWaterPct = 0;
    build_seeded(&a, 777, 1);
    CHECK(count_water(&a) == 0, "water=0 dry (%ld)",
          count_water(&a));
    a.state.gWaterPct = 64;
    build_seeded(&a, 777, 1);
    CHECK(count_water(&a) > 0, "water=64 wet (%ld)",
          count_water(&a));

    /* Artifacts: all zero -> none; all 64 -> some of the
     * overwriting kinds appear (walls/food/mutagen/toxin). */
    a.state.gWaterPct = 32;
    a.state.gToxinsPct = a.state.gMutagensPct = 0;
    a.state.gFoodPct = a.state.gWallsPct = 0;
    build_seeded(&a, 777, 1);
    CHECK(count_artifact(&a, 1) + count_artifact(&a, 2) +
                  count_artifact(&a, 3) +
                  count_artifact(&a, 4) ==
              0,
          "artifact gauges 0 -> no artifacts");
    a.state.gToxinsPct = a.state.gMutagensPct = 64;
    a.state.gFoodPct = a.state.gWallsPct = 64;
    build_seeded(&a, 777, 1);
    CHECK(count_artifact(&a, 1) + count_artifact(&a, 2) +
                  count_artifact(&a, 3) +
                  count_artifact(&a, 4) >
              0,
          "artifact gauges 64 -> artifacts placed");

    /* Climate gauges affect cellLo climate bits. */
    a.state.gToxinsPct = a.state.gMutagensPct = 32;
    a.state.gFoodPct = a.state.gWallsPct = 32;
    a.state.gHumidPct = 0;
    build_seeded(&a, 777, 1);
    const uint64_t dry = layer_digest(&a);
    a.state.gHumidPct = 64;
    build_seeded(&a, 777, 1);
    CHECK(layer_digest(&a) != dry, "humid gauge affects terrain");
    a.state.gHumidPct = 32;
    a.state.gRegionalPct = 0;
    build_seeded(&a, 777, 1);
    CHECK(a.state.gClimateSmoothSteps == 10,
          "regional 0 -> smooth steps 10 (%d)",
          a.state.gClimateSmoothSteps);
    a.state.gRegionalPct = 64;
    build_seeded(&a, 777, 1);
    CHECK(a.state.gClimateSmoothSteps == 2,
          "regional 64 -> smooth steps 2 (%d)",
          a.state.gClimateSmoothSteps);

    /* Tick after build is deterministic. */
    a.state.gRegionalPct = 32;
    build_seeded(&a, 777, 1);
    b.state = a.state;
    build_seeded(&b, 777, 1);
    World_run_ticks(&a, 30);
    World_run_ticks(&b, 30);
    CHECK(layer_digest(&a) == layer_digest(&b),
          "tick after identical build deterministic");
    World_free(&a);
    World_free(&b);
}

static void test_sizes_and_edges(void) {
    static const struct { int code, cols, rows; } kSizes[4] = {
        {0, 64, 32}, {1, 128, 64}, {4, 256, 128}, {0x10, 512, 256}};
    World w;
    CHECK(make_world(&w, 4242), "make sizes");
    for (int i = 0; i < 4; ++i) {
        build_seeded(&w, 99 + i, kSizes[i].code);
        CHECK(w.cols == kSizes[i].cols && w.rows == kSizes[i].rows,
              "size %d dims %dx%d", kSizes[i].code, w.cols, w.rows);
        CHECK(w.state.gNumCells == kSizes[i].cols * kSizes[i].rows,
              "size %d numCells", kSizes[i].code);
        CHECK(w.state.gLastWorldSizeAllocated == kSizes[i].code,
              "size %d lastAllocated", kSizes[i].code);
        CHECK(count_alt_above8(&w) > 0,
              "size %d terrain raised", kSizes[i].code);
    }
    /* Edge gauges all 0 / all 64 at smallest size. */
    SimState *s = &w.state;
    s->gTempPct = s->gRegionalPct = s->gHumidPct = s->gWaterPct =
        s->gMountainsPct = s->gToxinsPct = s->gMutagensPct =
            s->gFoodPct = s->gWallsPct = 0;
    build_seeded(&w, 5, 0);
    CHECK(count_alt_above8(&w) == 0 && count_water(&w) == 0,
          "all gauges 0 flat/dry");
    s->gTempPct = s->gRegionalPct = s->gHumidPct = s->gWaterPct =
        s->gMountainsPct = s->gToxinsPct = s->gMutagensPct =
            s->gFoodPct = s->gWallsPct = 64;
    build_seeded(&w, 5, 0);
    CHECK(count_alt_above8(&w) > 0 && count_water(&w) > 0,
          "all gauges 64 raised/wet");
    /* Invalid size code: dims kept, no crash, terrain built. */
    const int cols0 = w.cols, rows0 = w.rows;
    build_seeded(&w, 5, 7);
    CHECK(w.cols == cols0 && w.rows == rows0,
          "invalid size keeps dims");
    /* Invalid things: no phases, no crash. */
    s->gThingsToCreate = 9;
    build_seeded(&w, 5, 0);
    CHECK(w.cols == 64 && w.rows == 32, "invalid things safe");
    World_free(&w);
}

static void test_partial_phases(void) {
    World w;
    CHECK(make_world(&w, 31337), "make partial");
    build_seeded(&w, 2024, 1);
    World_populate_species(&w, true, 0, 15, 0x18, 10);
    World_populate_species(&w, false, 0, 15, 0x18, 9);
    const int32_t pop0 = w.state.gWorldPopulation;
    CHECK(pop0 > 0, "populated before partial (%d)", pop0);
    SlBytes pres0, lo0;
    sl_bytes_init(&pres0); sl_bytes_init(&lo0);
    sl_bytes_assign(&pres0, &w.layers[kCellHi1]);
    sl_bytes_assign(&lo0, &w.layers[kCellLo]);

    for (int things = 1; things <= 4; ++things) {
        /* Restore terrain, keep population. */
        memcpy(w.layers[kCellHi1].data, pres0.data, pres0.size);
        memcpy(w.layers[kCellLo].data, lo0.data, lo0.size);
        w.state.gThingsToCreate = (int16_t)things;
        build_seeded(&w, 555, 1);
        CHECK(w.state.gWorldPopulation == pop0,
              "things=%d preserves population (%d vs %d)", things,
              w.state.gWorldPopulation, pop0);
        if (things == 1 || things == 2 || things == 3) {
            CHECK(memcmp(w.layers[kCellHi1].data, pres0.data,
                         pres0.size) == 0,
                  "things=%d leaves pres untouched", things);
        }
        if (things == 4) {
            bool alt_same = true;
            for (size_t i = 0; i < pres0.size; ++i)
                if ((w.layers[kCellHi1].data[i] & 0xf8) !=
                    (pres0.data[i] & 0xf8))
                    alt_same = false;
            CHECK(alt_same, "things=4 altitude untouched");
            CHECK(memcmp(w.layers[kCellLo].data, lo0.data,
                         lo0.size) == 0,
                  "things=4 leaves cellLo untouched");
        }
    }
    /* Size change with partial things converts to full build. */
    w.state.gThingsToCreate = 2;
    build_seeded(&w, 555, 4);
    CHECK(w.state.gThingsToCreate == 5,
          "size change converts things to 5 (%d)",
          w.state.gThingsToCreate);
    CHECK(w.cols == 256 && w.state.gWorldPopulation == 0,
          "converted build resized + wiped");
    sl_bytes_free(&pres0);
    sl_bytes_free(&lo0);
    World_free(&w);
}

static void test_option_prepopulate(void) {
    World w;
    CHECK(make_world(&w, 60606), "make option");
    /* gDefs place counts: plant size1 word31, animal word35;
     * option groups plant word38, animal word39. */
    w.state.gDefsWords[31] = 10;
    w.state.gDefsWords[35] = 8;
    w.state.gDefsWords[38] = 2;
    w.state.gDefsWords[39] = 1;
    w.state.gOptionKey = 1;
    w.state.gCommandKey = 0;
    build_seeded(&w, 8080, 1);
    CHECK(w.state.gFoodPct == 0x40,
          "option key forces food pct 64 (%d)", w.state.gFoodPct);
    CHECK(w.state.gWorldPopulation > 0,
          "option key prepopulates (%d)",
          w.state.gWorldPopulation);
    CHECK(w.state.gSelectedOrgot == -1,
          "prepopulate clears selection");
    World_free(&w);
}

/* ---- dialog Cancel / Make It So through MainLoop ---- */
typedef struct {
    World world;
    MemorySink sink;
    MainLoop loop;
    int build_actions;
} Fx;
static void fx_dialog(void *ctx, int action, int a, int b) {
    Fx *f = ctx;
    (void)b;
    if (action == 3) {
        ++f->build_actions;
        World_build_world(&f->world, a);
    }
}
static bool panel_click(Fx *f, int object_id) {
    UiEvent ev;
    UiEvent_init(&ev);
    ev.kind = MainPanel_window_kind(MainLoop_active_panel(&f->loop));
    ev.object_id = object_id;
    ev.event_word = kEventLeftDown;
    return MainLoop_on_panel_event(&f->loop, &ev);
}
static void test_dialog_cancel_ok(void) {
    Fx f;
    memset(&f, 0, sizeof f);
    CHECK(make_world(&f.world, 111), "make dialog world");
    build_seeded(&f.world, 222, 1);
    MemorySink_init(&f.sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    hooks.dialog_action.fn = fx_dialog;
    hooks.dialog_action.ctx = &f;
    MainLoop_init(&f.loop, &f.world.state,
                  MemorySink_as_sink(&f.sink), &hooks);
    const uint64_t digest0 = layer_digest(&f.world);
    const SimState state0 = f.world.state;
    const uint32_t rng0 =
        MsCrtRand_raw_seed(SimRng_crt(&f.world.rng));

    MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
    panel_click(&f, 0x210); /* size 512x256 pending */
    for (int g = 0; g < 9; ++g) panel_click(&f, 0x21c + g);
    panel_click(&f, 0x211); /* Never Mind */
    CHECK(f.build_actions == 0, "cancel does not build");
    CHECK(layer_digest(&f.world) == digest0,
          "cancel leaves terrain untouched");
    CHECK(f.world.state.gWorldSize == state0.gWorldSize &&
              f.world.state.gMountainsPct ==
                  state0.gMountainsPct &&
              f.world.state.gWaterPct == state0.gWaterPct &&
              f.world.state.gThingsToCreate ==
                  state0.gThingsToCreate,
          "cancel discards size/gauges/things");
    CHECK(MsCrtRand_raw_seed(SimRng_crt(&f.world.rng)) == rng0,
          "cancel leaves RNG untouched");

    /* Make It So with size change converts things 2 -> 5. */
    f.world.state.gThingsToCreate = 2;
    MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
    panel_click(&f, 0x20f); /* 256x128 */
    panel_click(&f, 0x212); /* Make It So */
    /* Session 30 item 1: save prompt (No) then size-change
     * verify (Yes) before the build fires. */
    CHECK(MainLoop_modal_open(&f.loop), "OK save prompt first");
    MainLoop_dismiss_modal(&f.loop, 7);
    CHECK(MainLoop_modal_open(&f.loop), "OK verify second");
    MainLoop_dismiss_modal(&f.loop, 6);
    CHECK(f.build_actions == 1, "OK builds once");
    CHECK(f.world.state.gThingsToCreate == 5,
          "OK size change converts things (%d)",
          f.world.state.gThingsToCreate);
    CHECK(f.world.cols == 256 && f.world.rows == 128,
          "OK resized world %dx%d", f.world.cols, f.world.rows);
    CHECK(layer_digest(&f.world) != digest0,
          "OK regenerated terrain");
    MainLoop_free(&f.loop);
    MemorySink_free(&f.sink);
    World_free(&f.world);
}

static void test_disc_save_reload(const char *disc) {
    char path[1200];
    snprintf(path, sizeof path, "%s/SIMLIFE/GAMES/BREMSBIZ.LIF",
             disc);
    World w;
    World_init(&w);
    SlString err; sl_string_init(&err);
    bool ok = load_world(path, &w, &err, NULL);
    if (!ok) {
        snprintf(path, sizeof path, "%s/GAMES/BREMSBIZ.LIF", disc);
        ok = load_world(path, &w, &err, NULL);
    }
    sl_string_free(&err);
    CHECK(ok, "load BREMSBIZ");
    if (!ok) { World_free(&w); return; }
    /* Checksum regression: load path unchanged by item 4. */
    World_run_ticks(&w, 64);
    CHECK(World_checksum(&w) == 0x81bc66b03e2a054dULL,
          "BREMSBIZ checksum 0x%016llx",
          (unsigned long long)World_checksum(&w));

    /* Build at a new size, save, reload, compare. */
    w.state.gThingsToCreate = 5;
    w.state.gMountainsPct = 48;
    w.state.gWaterPct = 40;
    build_seeded(&w, 13579, 4);
    CHECK(w.cols == 256 && w.rows == 128, "built 256x128");
    CHECK(w.state.gWorldPopulation == 0, "built world wiped");
    const uint64_t digest = layer_digest(&w);
    SlBytes saved; sl_bytes_init(&saved);
    SlString serr; sl_string_init(&serr);
    CHECK(World_save_lif(&w, &saved, NULL, &serr),
          "save built world: %s", serr.data ? serr.data : "?");
    sl_string_free(&serr);
    World r;
    World_init(&r);
    SlString lerr; sl_string_init(&lerr);
    CHECK(load_world_from_lif_bytes(&saved, &r, &lerr, NULL),
          "reload built world: %s", lerr.data ? lerr.data : "?");
    sl_string_free(&lerr);
    CHECK(r.cols == 256 && r.rows == 128,
          "reloaded dims %dx%d", r.cols, r.rows);
    CHECK(r.state.gWorldSize == 4 &&
              r.state.gMountainsPct == 48 &&
              r.state.gWaterPct == 40,
          "reloaded size/gauges %d/%d/%d", r.state.gWorldSize,
          r.state.gMountainsPct, r.state.gWaterPct);
    CHECK(layer_digest(&r) == digest,
          "reloaded terrain identical");
    /* Resave byte-identical. */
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
    World_free(&w);
}

int main(int argc, char **argv) {
    test_determinism_and_params();
    test_sizes_and_edges();
    test_partial_phases();
    test_option_prepopulate();
    test_dialog_cancel_ok();
    if (argc > 1) test_disc_save_reload(argv[1]);
    printf("session29_item4_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
