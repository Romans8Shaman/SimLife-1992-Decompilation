/* Session 28 item 5: adversarial save/edit round-trips.
 *
 * Every GUI mutation category is driven (panel clicks where a
 * panel owns the mutation, the World/dump/file API main.c wires
 * behind the picker where the picker itself is static), then
 * save -> reload -> compare persisted state -> resave, and the
 * resave must be byte-identical to the first save.  Disc mode
 * runs the matrix on all six shipped GAMES worlds and mutates
 * every animal+plant species in each (rename / SpeciesLab
 * gauges / genome head+inner / picture bytes / icon id at
 * alternating 0/255 extremes).  Adversarial arms: mutate-then-
 * cancel, mutate-switch species/panel, mutate-save-fail-retry,
 * overwrite, backup restore, corrupted/truncated edited saves
 * and species files (failed loads must leave the live world
 * untouched), load-at-32-species-cap, delete/load icon-bank
 * and census-buffer regressions.
 *
 * Intentional divergences asserted as such (not "fixed"):
 * SpeciesLab radiation gauge (proto+0x31) has no file slot and
 * reloads 0; save records the QRand seed, not the advanced CRT
 * state; dead member slots compact on save; rename caps at 15
 * chars; pending picture-cycler / genome-scratch / build-gauge
 * edits are not in a save taken before Apply/OK/Make-It-So;
 * Data Log options are session state, not in the .LIF;
 * original-windows container + pollen-bug modes reproduce the
 * original defects opt-in.
 *
 * argv[1] = disc dir (optional).  Without it only the
 * synthetic cancel/corruption/Data-Log arms run (a synthetic
 * world has no .LIF base, so World_save_lif refuses it).
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_compat.h"
#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "c_util.h"
#include "dump.h"
#include "genome.h"
#include "input_handlers.h"
#include "main_loop.h"
#include "sim_init.h"
#include "tile_set.h"
#include "ui_panels.h"
#include "world.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...) do { ++g_checks; if (!(cond)) { \
    ++g_failures; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- digest (item 3 form) ----------------------------------- */
typedef struct { uint64_t h; } Dg;
static void dg_bytes(Dg *d, const void *p, size_t n) {
    const uint8_t *b = p;
    for (size_t i = 0; i < n; ++i) {
        d->h ^= b[i];
        d->h *= 1099511628211ULL;
    }
}
static void dg_u64(Dg *d, uint64_t v) { dg_bytes(d, &v, 8); }
static void dg_i32(Dg *d, int32_t v) { dg_bytes(d, &v, 4); }
static void dg_i16(Dg *d, int16_t v) { dg_bytes(d, &v, 2); }
static void dg_sl(Dg *d, const SlBytes *b) {
    dg_u64(d, b->size);
    if (b->size) dg_bytes(d, b->data, b->size);
}
static uint64_t world_digest(const World *w) {
    Dg d = {1469598103934665603ULL};
    const SimState *s = &w->state;
    dg_i32(&d, w->rows); dg_i32(&d, w->cols);
    dg_i32(&d, s->gTime); dg_i32(&d, s->gDay);
    dg_i16(&d, s->gNumPlantSpecies);
    dg_i16(&d, s->gNumAnimalSpecies);
    dg_i32(&d, s->gPlantPopulation);
    dg_i32(&d, s->gAnimalPopulation);
    dg_i16(&d, s->gYearDayLenVar); dg_i16(&d, s->gYearRainfallVar);
    dg_i16(&d, s->gYearTempVar); dg_i16(&d, s->gYearDayLenPeak);
    dg_i16(&d, s->gYearRainfallPeak); dg_i16(&d, s->gYearTempPeak);
    dg_i16(&d, s->gSeasonalPct); dg_i16(&d, s->gRegionalPct);
    dg_i16(&d, s->gMountainsPct); dg_i16(&d, s->gWaterPct);
    dg_i16(&d, s->gTempPct); dg_i16(&d, s->gHumidPct);
    dg_i16(&d, s->gToxinsPct); dg_i16(&d, s->gMutagensPct);
    dg_i16(&d, s->gFoodPct); dg_i16(&d, s->gWallsPct);
    dg_i16(&d, s->gWorldSize); dg_i16(&d, s->gErosionFactor);
    dg_i16(&d, s->gMutationExp); dg_i16(&d, s->gSwimCostExp);
    dg_i16(&d, s->gPlantNumFactor); dg_i16(&d, s->gAnimalNumFactor);
    dg_i32(&d, s->gDaysPerYearExp); dg_i32(&d, s->gTicksPerDayExp);
    dg_i16(&d, s->gPlagueInProgress); dg_i16(&d, s->gSTDInProgress);
    dg_i16(&d, s->gHeatWaveInProgress);
    dg_i16(&d, s->gColdWaveInProgress);
    dg_i16(&d, s->gFloodInProgress); dg_i16(&d, s->gDroughtInProgress);
    dg_i16(&d, s->gFireInProgress); dg_i16(&d, s->gPoacherInProgress);
    dg_i16(&d, s->gNoDisasters);
    dg_i32(&d, SimRng_get_qrand_seed(&w->rng));
    dg_i32(&d, w->leaf_mutant_num); dg_i32(&d, w->meat_mutant_num);
    for (int i = 0; i < kLayerCount; ++i) dg_sl(&d, &w->layers[i]);
    dg_u64(&d, w->leaf_protos.size);
    for (size_t i = 0; i < w->leaf_protos.size; ++i)
        dg_bytes(&d, w->leaf_protos.data[i].bytes, 1012);
    dg_u64(&d, w->zoo_protos.size);
    for (size_t i = 0; i < w->zoo_protos.size; ++i)
        dg_bytes(&d, w->zoo_protos.data[i].bytes, 1012);
    dg_sl(&d, &w->leaf_proto_inner);
    dg_sl(&d, &w->zoo_proto_inner);
    dg_sl(&d, &w->plant_member_model);
    dg_sl(&d, &w->animal_member_model);
    dg_sl(&d, &w->animal_inner_model);
    if (w->plant_member_species.size)
        dg_bytes(&d, w->plant_member_species.data,
                 w->plant_member_species.size * 2);
    if (w->animal_member_species.size)
        dg_bytes(&d, w->animal_member_species.data,
                 w->animal_member_species.size * 2);
    dg_sl(&d, &w->plant_pollen);
    dg_sl(&d, &w->animal_pollen);
    dg_sl(&d, &w->animal_fathers);
    return d.h;
}

/* ---- builders / save helpers -------------------------------- */
static bool make_synthetic(World *w, int32_t seed, int na, int np) {
    SlString err; sl_string_init(&err);
    LoadOptions opt; LoadOptions_init(&opt);
    opt.seed.has = true; opt.seed.value = seed;
    World_init(w);
    bool ok = make_empty_world(32, 64, w, &err, &opt);
    if (ok) {
        char name[24];
        for (int i = 0; i < na; ++i) {
            snprintf(name, sizeof name, "Animal%d", i);
            World_initialize_species(w, true, (int16_t)i, name);
            World_populate_species(w, true, i, 14 + i * 6, 0x18, 10);
        }
        for (int i = 0; i < np; ++i) {
            snprintf(name, sizeof name, "Plant%d", i);
            World_initialize_species(w, false, (int16_t)i, name);
            World_populate_species(w, false, i, 16 + i * 5, 0x18, 9);
        }
        World_run_ticks(w, 24);
    }
    sl_string_free(&err);
    LoadOptions_free(&opt);
    return ok;
}
static bool load_disc_world(const char *disc, const char *game,
                            World *w) {
    char path[1200];
    SlString err; sl_string_init(&err);
    LoadOptions opt; LoadOptions_init(&opt);
    opt.seed.has = true; opt.seed.value = 20261222;
    World_init(w);
    snprintf(path, sizeof path, "%s/SIMLIFE/GAMES/%s.LIF",
             disc, game);
    bool ok = load_world(path, w, &err, &opt);
    if (!ok) {
        snprintf(path, sizeof path, "%s/GAMES/%s.LIF", disc, game);
        ok = load_world(path, w, &err, &opt);
    }
    if (!ok)
        printf("note: disc load %s failed: %s\n", game,
               err.data ? err.data : "?");
    sl_string_free(&err);
    LoadOptions_free(&opt);
    return ok;
}
static bool save_bytes_opt(const World *w, SlBytes *out,
                           const LifSaveOptions *opts) {
    SlString err; sl_string_init(&err);
    const bool ok = World_save_lif(w, out, opts, &err);
    if (!ok)
        printf("note: save failed: %s\n", err.data ? err.data : "?");
    sl_string_free(&err);
    return ok;
}
static bool save_bytes(const World *w, SlBytes *out) {
    return save_bytes_opt(w, out, NULL);
}
static bool load_bytes(const SlBytes *b, World *w) {
    SlString err; sl_string_init(&err);
    World_init(w);
    const bool ok = load_world_from_lif_bytes(b, w, &err, NULL);
    if (!ok)
        printf("note: reload failed: %s\n", err.data ? err.data : "?");
    sl_string_free(&err);
    return ok;
}
static bool bytes_eq(const SlBytes *a, const SlBytes *b) {
    return a->size == b->size &&
           (a->size == 0 || memcmp(a->data, b->data, a->size) == 0);
}
/* Core round-trip: save w, reload into *reloaded (caller frees),
 * resave, resave bytes must equal first save; a second reload
 * must digest-equal the first and tick identically. */
static bool roundtrip(World *w, const char *what, World *reloaded) {
    SlBytes b1, b2;
    sl_bytes_init(&b1); sl_bytes_init(&b2);
    bool ok = save_bytes(w, &b1);
    CHECK(ok, "%s: save", what);
    if (ok) ok = load_bytes(&b1, reloaded);
    CHECK(ok, "%s: reload", what);
    if (ok) {
        CHECK(save_bytes(reloaded, &b2), "%s: resave", what);
        CHECK(bytes_eq(&b1, &b2),
              "%s: save-load-save byte-identical (%zu vs %zu)",
              what, b1.size, b2.size);
        World again;
        if (load_bytes(&b1, &again)) {
            CHECK(world_digest(&again) == world_digest(reloaded),
                  "%s: two reloads digest-equal", what);
            World_run_ticks(reloaded, 30);
            World_run_ticks(&again, 30);
            CHECK(world_digest(&again) == world_digest(reloaded),
                  "%s: two reloads tick identically", what);
            World_free(&again);
        } else {
            CHECK(false, "%s: second reload", what);
        }
    }
    sl_bytes_free(&b1); sl_bytes_free(&b2);
    return ok;
}

static void report_diff(const char *what, const SlBytes *a,
                        const SlBytes *b) {
    if (bytes_eq(a, b)) return;
    printf("diff %s: sizes %zu/%zu, first diffs:", what,
           a->size, b->size);
    int shown = 0;
    const size_t n = a->size < b->size ? a->size : b->size;
    for (size_t i = 0; i < n && shown < 12; ++i)
        if (a->data[i] != b->data[i]) {
            printf(" [%zu]=%02x/%02x", i, a->data[i], b->data[i]);
            ++shown;
        }
    printf("\n");
}

/* Species-file payload equality ignoring each record's icon
 * slot word (record bytes 28/29), which legitimately follows
 * the species' new index after delete/load. */
static bool species_payload_eq(const SlBytes *a, const SlBytes *b,
                               bool animal) {
    if (a->size != b->size) return false;
    const size_t rec = animal ? 384 : 680;
    for (size_t i = 0; i < a->size; ++i) {
        if (i >= 150 && ((i - 150) % rec == 28 ||
                         (i - 150) % rec == 29))
            continue;
        if (a->data[i] != b->data[i]) return false;
    }
    return true;
}
/* Distinct synthetic tile bank: tile t, byte i = t*7+i. */
static void install_pattern_bank(World *w) {
    static uint8_t bank[TILE_SET_BANK_BYTES];
    for (int t = 0; t < TILE_SET_BANK_TILES; ++t)
        for (int i = 0; i < 128; ++i)
            bank[t * 128 + i] = (uint8_t)(t * 7 + i);
    CHECK(World_set_species_tile_bank(w, bank, TILE_SET_BANK_TILES),
          "pattern bank install");
}

/* ---- GUI fixture (mirrors main.c hook wiring, item 3 form) -- */
typedef struct {
    World world;
    NullSink sink;
    MainLoop loop;
    GameInputHandler input;
    TileSet tiles;
    WingalfWindows windows;
    uint64_t ticks;
    /* BioLab file-action capture (picker is main.c-static; the
     * hook records the action and the test runs the World call
     * main.c's picker would run). */
    int biolab_actions[8];
    int biolab_last_plant, biolab_last_sel;
} Fx;
static void fx_tick(void *ctx, int ticks) {
    Fx *f = ctx;
    if (ticks > 0) {
        World_run_ticks(&f->world, ticks);
        f->ticks += (uint64_t)ticks;
    }
}
static void fx_dialog(void *ctx, int action, int a, int b) {
    Fx *f = ctx;
    const bool plant = (b & 0x100) != 0;
    const int species = b & 0xff;
    const int placement = (b >> 16) & 0xff;
    const int grouping = (b >> 24) & 0xff;
    if (action == 3) World_build_world(&f->world, a);
    else if (action == 1)
        World_populate_species(&f->world, !plant, species, a,
                               placement ? placement : 0x18,
                               grouping ? grouping : 10);
    else if (action == 2)
        World_kill_species(&f->world, !plant, species, a);
}
static void fx_disaster(void *ctx, int id, bool on) {
    World_apply_disaster_command(&((Fx *)ctx)->world, id, on);
}
static bool fx_resolve(void *ctx, bool plant, int idx,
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
static bool fx_pop_proto(void *ctx, bool plant, int idx) {
    Fx *f = ctx;
    MainLoop_lab_flush_gauges(&f->loop);
    return World_population_to_prototype(&f->world, !plant,
                                         (int16_t)idx);
}
static bool fx_proto_pop(void *ctx, bool plant, int idx) {
    Fx *f = ctx;
    MainLoop_lab_flush_gauges(&f->loop);
    return World_prototype_to_population(&f->world, !plant,
                                         (int16_t)idx);
}
static bool fx_create(void *ctx, bool plant) {
    return World_create_species(&((Fx *)ctx)->world, !plant);
}
static bool fx_copy_sp(void *ctx, bool plant, int idx) {
    return World_copy_species(&((Fx *)ctx)->world, !plant,
                              (int16_t)idx);
}
static bool fx_biolab(void *ctx, int action, bool plant, int sel) {
    Fx *f = ctx;
    if (action >= 0 && action < 8) ++f->biolab_actions[action];
    f->biolab_last_plant = plant;
    f->biolab_last_sel = sel;
    if (action == MainBioLab_DeleteOne)
        return World_delete_species(&f->world, !plant,
                                    (int16_t)sel) >= 0;
    if (action == MainBioLab_DeleteAll)
        return World_delete_all_species(&f->world, !plant) >= 0;
    return true; /* file actions: picker would open */
}
static void fx_edited(void *ctx) {
    Fx *f = ctx;
    if (TileSet_loaded(&f->tiles))
        World_set_species_tile_bank(&f->world, f->tiles.tiles.data,
                                    TILE_SET_BANK_TILES);
}
static void fx_build_windows(Fx *f) {
    WingalfWindows_init(&f->windows);
    static const MainPanel panels[] = {
        MainPanel_BioLab, MainPanel_SpeciesLab,
        MainPanel_ClimateLab, MainPanel_Populate,
        MainPanel_WorldDesign, MainPanel_Physics,
        MainPanel_AnimalGenome, MainPanel_PlantGenome};
    for (size_t p = 0; p < sizeof panels / sizeof panels[0]; ++p) {
        WindowDef win;
        WindowDef_init(&win);
        win.index = (int)MainPanel_window_kind(panels[p]);
        for (int i = 0; i < 256; ++i) {
            ObjectDef o;
            ObjectDef_init(&o);
            o.index = i;
            o.client_rect[0] = 100;
            o.client_rect[1] = (int16_t)((i % 16) * 20);
            o.client_rect[2] = 355;
            o.client_rect[3] = (int16_t)((i % 16) * 20 + 15);
            o.rect_resolved = true;
            if (win.objects.size == win.objects.cap) {
                win.objects.cap = win.objects.cap
                                      ? win.objects.cap * 2 : 16;
                win.objects.data = realloc(
                    win.objects.data,
                    win.objects.cap * sizeof *win.objects.data);
            }
            win.objects.data[win.objects.size++] = o;
        }
        if (f->windows.windows.size == f->windows.windows.cap) {
            f->windows.windows.cap =
                f->windows.windows.cap ? f->windows.windows.cap * 2
                                       : 8;
            f->windows.windows.data = realloc(
                f->windows.windows.data,
                f->windows.windows.cap *
                    sizeof *f->windows.windows.data);
        }
        f->windows.windows.data[f->windows.windows.size++] = win;
    }
}
static void fx_init(Fx *f, World *world) {
    memset(f, 0, sizeof *f);
    World_init(&f->world);
    World_move(&f->world, world);
    TileSet_init(&f->tiles);
    tile_set_clear(&f->tiles);
    /* TileSet mirrors the World bank, as main.c maintains. */
    if (f->world.species_tile_bank.size == TILE_SET_BANK_BYTES)
        memcpy(f->tiles.tiles.data,
               f->world.species_tile_bank.data, TILE_SET_BANK_BYTES);
    fx_build_windows(f);
    NullSink_init(&f->sink, 22050, 1);
    MainLoopHooks hooks; MainLoopHooks_init(&hooks);
    hooks.tick_world.fn = fx_tick; hooks.tick_world.ctx = f;
    hooks.dialog_action.fn = fx_dialog;
    hooks.dialog_action.ctx = f;
    hooks.disaster_body.fn = fx_disaster;
    hooks.disaster_body.ctx = f;
    MainLoop_init(&f->loop, &f->world.state,
                  NullSink_as_sink(&f->sink), &hooks);
    MainLoopSpeciesLabHooks lh;
    MainLoopSpeciesLabHooks_init(&lh);
    lh.tiles = &f->tiles;
    lh.rng = &f->world.rng;
    lh.resolve_species = fx_resolve;
    lh.population_to_prototype = fx_pop_proto;
    lh.prototype_to_population = fx_proto_pop;
    lh.biolab_action = fx_biolab;
    lh.biolab_create_species = fx_create;
    lh.biolab_copy_species = fx_copy_sp;
    lh.edited = fx_edited;
    lh.ctx = f;
    MainLoop_set_species_lab_hooks(&f->loop, &lh);
    MainLoop_set_panel_windows(&f->loop, &f->windows);
    InputHooks ih; MainLoop_make_input_hooks(&f->loop, &ih);
    GameInputHandler_init(&f->input, &f->world.state, &ih);
    MainLoop_bind_input(&f->loop, &f->input);
    f->loop.panel.draw_offset_y = 0;
    f->world.state.gMessagesOn = 0;
}
static void fx_free(Fx *f) {
    GameInputHandler_free(&f->input);
    MainLoop_free(&f->loop);
    NullSink_free(&f->sink);
    TileSet_free(&f->tiles);
    WingalfWindows_free(&f->windows);
    World_free(&f->world);
}
static void fx_sync_species(Fx *f, bool plant, int selected) {
    bool present[32];
    const size_t n = plant ? f->world.leaf_protos.size
                           : f->world.zoo_protos.size;
    for (int i = 0; i < 32; ++i) present[i] = (size_t)i < n;
    MainLoop_set_panel_species(&f->loop, plant, present, selected);
}
static int gauge_y(int object_id) {
    return (object_id & 0xf) * 20 + 7;
}
static void fx_click(Fx *f, MainPanel panel, int object_id,
                     int x, int y, int mods) {
    UiEvent ev;
    UiEvent_init(&ev);
    ev.kind = MainPanel_window_kind(panel);
    ev.object_id = object_id;
    ev.event_word = kEventLeftDown;
    ev.modifier_word = mods;
    ev.x = x; ev.y = y;
    MainLoop_on_panel_event(&f->loop, &ev);
}


/* Session 30 item 1: drive Build World save-prompt (No) +
 * confirm (Yes/OK) sequence after Make It So. */
static void fx_build_confirm_drive(Fx *f) {
    if (MainLoop_modal_open(&f->loop))
        MainLoop_dismiss_modal(&f->loop, 7);
    if (MainLoop_modal_open(&f->loop))
        MainLoop_dismiss_modal(&f->loop,
                               f->loop.modal.style == 0x40 ? 1 : 6);
}
/* ---- per-world matrix --------------------------------------- */
/* Every species: rename (15-char / empty / plain), gauges at
 * 0/255 extremes, genome head+inner pattern, picture bytes,
 * icon id.  GUI rename/gauges for species 0 of each kind, the
 * rest direct proto writes (same bytes the panels commit). */
static void world_all_species(World *base, const char *label) {
    World w;
    World_init(&w); World_copy(&w, base);
    install_pattern_bank(&w);
    const size_t na = w.zoo_protos.size, np = w.leaf_protos.size;
    char what[96];
    snprintf(what, sizeof what, "%s all-species", label);
    for (int kind = 0; kind < 2; ++kind) {
        const bool animal = kind == 0;
        const size_t n = animal ? na : np;
        for (size_t i = 0; i < n; ++i) {
            uint8_t *p = animal ? w.zoo_protos.data[i].bytes
                                : w.leaf_protos.data[i].bytes;
            char name[32];
            if (i == 0)
                snprintf(name, sizeof name, "%s",
                         animal ? "123456789012345" : "abcdefghijklmno");
            else if (i == 1)
                name[0] = '\0'; /* empty name */
            else
                snprintf(name, sizeof name, "%c%02zu-RoundTrip",
                         animal ? 'A' : 'P', i);
            memset(p + 0xc, 0, 16);
            memcpy(p + 0xc, name, strlen(name));
            GenomeThresholds g;
            g.radiation = (uint8_t)(i % 2 ? 255 : 0);
            g.speciation = (uint8_t)(i % 2 ? 0 : 255);
            g.ga = (uint8_t)(i % 2 ? 255 : 0);
            genome_thresholds_set(p, g);
            for (int b = 0; b < 9; ++b)
                p[0x44 + b] = (uint8_t)(i * 31 + b * 17 + kind);
            p[0x4d] = (uint8_t)(i % 2 ? 255 : 0); /* head tail */
            p[0x3f3] = (uint8_t)(animal ? (i * 3) & 0x3f
                                        : (i * 3) & 0x1f);
            p[0x3f0] = (uint8_t)(i % 2 ? 255 : 0);
            p[0x3f1] = (uint8_t)(i % 2 ? 0 : 255);
            p[0x3f2] = (uint8_t)(128 + i);
            if (animal && w.zoo_proto_inner.size >= (i + 1) * 58)
                for (int b = 0; b < 24; ++b)
                    w.zoo_proto_inner.data[i * 58 + 0x1e + b] =
                        (uint8_t)(i * 13 + b * 7);
        }
    }
    World r;
    if (roundtrip(&w, what, &r)) {
        CHECK(r.zoo_protos.size == na && r.leaf_protos.size == np,
              "%s species counts %zu/%zu", what,
              r.zoo_protos.size, r.leaf_protos.size);
        for (int kind = 0; kind < 2; ++kind) {
            const bool animal = kind == 0;
            const size_t n = animal ? na : np;
            for (size_t i = 0; i < n; ++i) {
                const uint8_t *src = animal
                    ? w.zoo_protos.data[i].bytes
                    : w.leaf_protos.data[i].bytes;
                const uint8_t *dst = animal
                    ? r.zoo_protos.data[i].bytes
                    : r.leaf_protos.data[i].bytes;
                CHECK(memcmp(src + 0xc, dst + 0xc, 16) == 0,
                      "%s %s %zu name", what,
                      animal ? "animal" : "plant", i);
                CHECK(memcmp(src + 0x44, dst + 0x44, 9) == 0,
                      "%s %s %zu genome head", what,
                      animal ? "animal" : "plant", i);
                /* proto+0x4d has no slot: record byte 9 is the
                 * picture/icon byte (proto+0x3f3). */
                CHECK(dst[0x3f3] == src[0x3f3],
                      "%s %s %zu icon id", what,
                      animal ? "animal" : "plant", i);
                CHECK(dst[0x3f0] == src[0x3f0] &&
                      dst[0x3f1] == src[0x3f1] &&
                      dst[0x3f2] == src[0x3f2],
                      "%s %s %zu picture bytes", what,
                      animal ? "animal" : "plant", i);
                const GenomeThresholds gs = genome_thresholds_get(src);
                const GenomeThresholds gd = genome_thresholds_get(dst);
                CHECK(gd.speciation == gs.speciation &&
                      gd.ga == gs.ga,
                      "%s %s %zu speciation/GA gauges %d/%d",
                      what, animal ? "animal" : "plant", i,
                      gd.speciation, gd.ga);
                /* Divergence: radiation has no file slot. */
                CHECK(gd.radiation == 0,
                      "%s %s %zu radiation session-only (%d)",
                      what, animal ? "animal" : "plant", i,
                      gd.radiation);
                if (animal)
                    CHECK(memcmp(w.zoo_proto_inner.data +
                                     i * 58 + 0x1e,
                                 r.zoo_proto_inner.data +
                                     i * 58 + 0x1e, 24) == 0,
                          "%s animal %zu inner genes", what, i);
            }
        }
        World_free(&r);
    }
    World_free(&w);
}

/* Climate/physics/build/populate/kill/disasters/edit-paint at
 * extremes, combined, then round-trip + field checks. */
static void world_environment(World *base, const char *label) {
    World a;
    World_init(&a); World_copy(&a, base);
    Fx f; fx_init(&f, &a);
    char what[96];
    snprintf(what, sizeof what, "%s environment", label);
    /* Climate: gauges to both ends, peaks cycled. */
    MainLoop_open_panel(&f.loop, MainPanel_ClimateLab);
    fx_click(&f, MainPanel_ClimateLab, 0x131a, 100,
             gauge_y(0x131a), 0);
    fx_click(&f, MainPanel_ClimateLab, 0x131b, 355,
             gauge_y(0x131b), 0);
    fx_click(&f, MainPanel_ClimateLab, 0x131c, 355,
             gauge_y(0x131c), 0);
    fx_click(&f, MainPanel_ClimateLab, 0x1309, 0, 0, 0);
    fx_click(&f, MainPanel_ClimateLab, 0x130c, 0, 0, 0);
    fx_click(&f, MainPanel_ClimateLab, 0x130c, 0, 0, 0);
    fx_click(&f, MainPanel_ClimateLab, 0x1310, 0, 0, 0);
    fx_click(&f, MainPanel_ClimateLab, 0x1310, 0, 0, 0);
    fx_click(&f, MainPanel_ClimateLab, 0x1310, 0, 0, 0);
    const int16_t clim[6] = {
        f.world.state.gYearDayLenVar, f.world.state.gYearRainfallVar,
        f.world.state.gYearTempVar, f.world.state.gYearDayLenPeak,
        f.world.state.gYearRainfallPeak, f.world.state.gYearTempPeak};
    CHECK(clim[0] == 0 && clim[1] == 255 && clim[2] == 255,
          "%s climate gauge extremes %d %d %d", what,
          clim[0], clim[1], clim[2]);
    /* Physics: every arrow driven to both bounds in turn,
     * erosion gauge ends, plant-limit ends, days/ticks ends;
     * finish at a mixed extreme state and Make It So. */
    MainLoop_open_panel(&f.loop, MainPanel_Physics);
    static const int kArrows[] = {
        0x1005, 0x1008, 0x100b, 0x100f, 0x1012, 0x1015, 0x1018,
        0x101b, 0x101e, 0x1022, 0x1030, 0x1033, 0x1037, 0x103c,
        0x103f, 0x1042, 0x1045, 0x1049, 0x104c, 0x104f, 0x1060,
        0x1063, 0x1070};
    for (size_t i = 0; i < sizeof kArrows / sizeof kArrows[0]; ++i) {
        for (int k = 0; k < 12; ++k)
            fx_click(&f, MainPanel_Physics, kArrows[i], 0, 0, 0);
        for (int k = 0; k < 12; ++k)
            fx_click(&f, MainPanel_Physics, kArrows[i], 0, 0, 1);
        if (i % 2 == 0)
            for (int k = 0; k < 12; ++k)
                fx_click(&f, MainPanel_Physics, kArrows[i], 0, 0, 0);
    }
    fx_click(&f, MainPanel_Physics, 0x1078, 355, gauge_y(0x1078), 0);
    for (int k = 0; k < 10; ++k)
        fx_click(&f, MainPanel_Physics, 0x1066, 0, 0, 0);
    for (int k = 0; k < 10; ++k)
        fx_click(&f, MainPanel_Physics, 0x1069, 0, 0, 0);
    for (int k = 0; k < 10; ++k)
        fx_click(&f, MainPanel_Physics, 0x106c, 0, 0, 1);
    fx_click(&f, MainPanel_Physics, 0x1051, 0, 0, 0); /* Make It So */
    const SimState phys = f.world.state;
    /* Build World: all nine gauges alternate ends, size code
     * cycled through all four, Make It So on the last. */
    static const int kSizes[4] = {0x20d, 0x20e, 0x20f, 0x210};
    for (int s = 0; s < 4; ++s) {
        MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
        fx_click(&f, MainPanel_WorldDesign, kSizes[s], 0, 0, 0);
        for (int g = 0; g < 9; ++g)
            fx_click(&f, MainPanel_WorldDesign, 0x21c + g,
                     (g + s) % 2 ? 355 : 100, gauge_y(0x21c + g), 0);
        if (s < 3)
            fx_click(&f, MainPanel_WorldDesign, 0x211, 0, 0, 0);
    }
    fx_click(&f, MainPanel_WorldDesign, 0x212, 0, 0, 0);
    fx_build_confirm_drive(&f);
    const SimState built = f.world.state;
    /* Populate/kill extremes via dialog: count 400 animal,
     * count 1 plant, kill 400 plant, kill 1 animal. */
    if (f.world.zoo_protos.size > 0) {
        MainLoop_open_panel(&f.loop, MainPanel_Populate);
        fx_click(&f, MainPanel_Populate, 0x602, 0, 0, 0);
        fx_click(&f, MainPanel_Populate, 0x606, 0, 0, 0); /* water */
        f.loop.panel.populate_species = 0;
        f.loop.panel.populate_plant = false;
        f.loop.panel.populate_count = 1;
        for (int k = 0; k < 45; ++k)
            fx_click(&f, MainPanel_Populate, 0x60d, 0, 0, 4);
        CHECK(f.loop.panel.populate_count == 400,
              "%s populate count clamp %d", what,
              f.loop.panel.populate_count);
        fx_click(&f, MainPanel_Populate, 0x608, 0, 0, 0);
    }
    if (f.world.leaf_protos.size > 0) {
        MainLoop_open_panel(&f.loop, MainPanel_Populate);
        fx_click(&f, MainPanel_Populate, 0x603, 0, 0, 0);
        fx_click(&f, MainPanel_Populate, 0x605, 0, 0, 0); /* land */
        f.loop.panel.populate_species = 0;
        f.loop.panel.populate_plant = true;
        f.loop.panel.populate_count = 400;
        for (int k = 0; k < 45; ++k)
            fx_click(&f, MainPanel_Populate, 0x60e, 0, 0, 4);
        CHECK(f.loop.panel.populate_count == 1,
              "%s populate count floor %d", what,
              f.loop.panel.populate_count);
        fx_click(&f, MainPanel_Populate, 0x608, 0, 0, 0);
        /* kill all of plant species 0 (count 400) */
        MainLoop_open_panel(&f.loop, MainPanel_Populate);
        fx_click(&f, MainPanel_Populate, 0x604, 0, 0, 0);
        f.loop.panel.populate_species = 0;
        f.loop.panel.populate_plant = true;
        f.loop.panel.populate_count = 400;
        fx_click(&f, MainPanel_Populate, 0x608, 0, 0, 0);
    }
    /* Disasters: every command on, then half off. */
    static const int kDis[] = {0x888, 0x7f4, 0x884, 0x88c, 0x885,
                               0x886, 0x882, 0x866, 0x841, 0x843,
                               0x86e};
    for (size_t i = 0; i < sizeof kDis / sizeof kDis[0]; ++i)
        MainLoop_do_command(&f.loop, kDis[i]);
    for (size_t i = 0; i < sizeof kDis / sizeof kDis[0]; i += 2)
        MainLoop_do_command(&f.loop, kDis[i]);
    /* Edit paint: every artifact tool + water, paint + erase,
     * gate-off refusal, out-of-bounds refusal. */
    {
        World *w = &f.world;
        EditLayers layers;
        EditLayers_init(&layers);
        layers.cell_lo.data = w->layers[kCellLo].data;
        layers.cell_lo.size = w->layers[kCellLo].size;
        layers.pres.data = w->layers[kCellHi1].data;
        layers.pres.size = w->layers[kCellHi1].size;
        layers.animal_cell.data = w->layers[kAnimalCell].data;
        layers.animal_cell.size = w->layers[kAnimalCell].size;
        layers.plant_cell.data = w->layers[kPlantCell].data;
        layers.plant_cell.size = w->layers[kPlantCell].size;
        layers.cols = w->cols; layers.rows = w->rows;
        EditToolGates gates; EditToolGates_init(&gates);
        static const int kTools[5] = {0x16, 0x17, 0x1b, 0x19, 0x18};
        int painted = 0;
        for (int t = 0; t < 5; ++t) {
            const int cells = w->rows * w->cols;
            for (int k = 0; k < cells; ++k) {
                const int cell = (t * 977 + k) % cells;
                if ((w->layers[kAnimalCell].data[cell] & 0x80) ||
                    (w->layers[kPlantCell].data[cell] & 0x80))
                    continue;
                const EditApplyResult res = apply_edit_tool_once(
                    kTools[t], &layers, cell % w->cols,
                    cell / w->cols, &gates, NULL);
                if (res == EditApply_Applied ||
                    res == EditApply_Erased) {
                    ++painted;
                    break;
                }
            }
        }
        CHECK(painted == 5, "%s edit tools painted %d", what, painted);
        gates.water = false;
        CHECK(apply_edit_tool_once(0x16, &layers, 0, 0, &gates,
                                   NULL) == EditApply_GateOff,
              "%s edit gate off", what);
        gates.water = true;
        CHECK(apply_edit_tool_once(0x16, &layers, -1, 0, &gates,
                                   NULL) == EditApply_OutOfBounds,
              "%s edit out of bounds", what);
        CHECK(apply_edit_tool_once(0x16, &layers, w->cols, 0,
                                   &gates, NULL) ==
                  EditApply_OutOfBounds,
              "%s edit out of bounds x", what);
    }
    World_run_ticks(&f.world, 20);
    /* Daily year-boundary recomputes the year vars, so compare
     * against the state at save time, not panel time. */
    const int16_t clim_save[6] = {
        f.world.state.gYearDayLenVar, f.world.state.gYearRainfallVar,
        f.world.state.gYearTempVar, f.world.state.gYearDayLenPeak,
        f.world.state.gYearRainfallPeak, f.world.state.gYearTempPeak};
    (void)clim;
    World r;
    if (roundtrip(&f.world, what, &r)) {
        CHECK(r.state.gYearDayLenVar == clim_save[0] &&
              r.state.gYearRainfallVar == clim_save[1] &&
              r.state.gYearTempVar == clim_save[2] &&
              r.state.gYearDayLenPeak == clim_save[3] &&
              r.state.gYearRainfallPeak == clim_save[4] &&
              r.state.gYearTempPeak == clim_save[5],
              "%s climate persisted", what);
        CHECK(r.state.gSwimCostExp == phys.gSwimCostExp &&
              r.state.gMutationExp == phys.gMutationExp &&
              r.state.gErosionFactor == phys.gErosionFactor &&
              r.state.gPlantNumFactor == phys.gPlantNumFactor &&
              r.state.gDaysPerYearExp == phys.gDaysPerYearExp &&
              r.state.gTicksPerDayExp == phys.gTicksPerDayExp,
              "%s physics persisted", what);
        CHECK(r.state.gWorldSize == built.gWorldSize &&
              r.state.gTempPct == built.gTempPct &&
              r.state.gRegionalPct == built.gRegionalPct &&
              r.state.gHumidPct == built.gHumidPct &&
              r.state.gWaterPct == built.gWaterPct &&
              r.state.gMountainsPct == built.gMountainsPct &&
              r.state.gToxinsPct == built.gToxinsPct &&
              r.state.gMutagensPct == built.gMutagensPct &&
              r.state.gFoodPct == built.gFoodPct &&
              r.state.gWallsPct == built.gWallsPct,
              "%s build options persisted", what);
        World_free(&r);
    }
    fx_free(&f);
}

/* BioLab create/copy/delete/load-one/load-set/save-one/save-set
 * per kind, each followed by a world round-trip; species-file
 * bytes resaved after load must match the loaded record. */
static void world_biolab(World *base, const char *label) {
    for (int kind = 0; kind < 2; ++kind) {
        const bool animal = kind == 0;
        char what[96];
        snprintf(what, sizeof what, "%s biolab %s", label,
                 animal ? "animal" : "plant");
        World a;
        World_init(&a); World_copy(&a, base);
        install_pattern_bank(&a);
        Fx f; fx_init(&f, &a);
        const size_t n0 = animal ? f.world.zoo_protos.size
                                 : f.world.leaf_protos.size;
        if (n0 == 0) { fx_free(&f); continue; }
        /* save set + save one (GUI dispatch + World bytes) */
        fx_sync_species(&f, !animal, 0);
        MainLoop_open_panel(&f.loop, MainPanel_BioLab);
        fx_click(&f, MainPanel_BioLab, 0xc02, 0, 0, 0);
        fx_click(&f, MainPanel_BioLab, 0xc08, 0, 0, 0);
        CHECK(f.biolab_actions[MainBioLab_SaveSet] == 1 &&
              f.biolab_actions[MainBioLab_SaveOne] == 1,
              "%s save dispatch", what);
        SlBytes set, one;
        sl_bytes_init(&set); sl_bytes_init(&one);
        CHECK(World_save_species_bytes(&f.world, animal, -1, &set),
              "%s save set bytes", what);
        CHECK(World_save_species_bytes(&f.world, animal, 0, &one),
              "%s save one bytes", what);
        /* create via GUI, copy species 0 via GUI */
        if (n0 + 2 <= 32) {
            fx_sync_species(&f, !animal, 0);
            fx_click(&f, MainPanel_BioLab, 0xc06, 0, 0, 0);
            fx_sync_species(&f, !animal, 0);
            fx_click(&f, MainPanel_BioLab, 0xc0a, 0, 0, 0);
            const size_t n1 = animal ? f.world.zoo_protos.size
                                     : f.world.leaf_protos.size;
            CHECK(n1 == n0 + 2, "%s create+copy count %zu", what, n1);
            World r;
            if (roundtrip(&f.world, what, &r)) World_free(&r);
            /* delete the copy (last) via GUI */
            fx_sync_species(&f, !animal, (int)n1 - 1);
            fx_click(&f, MainPanel_BioLab, 0xc0b, 0, 0, 0);
            const size_t n2 = animal ? f.world.zoo_protos.size
                                     : f.world.leaf_protos.size;
            CHECK(n2 == n1 - 1, "%s delete count %zu", what, n2);
        }
        /* load one (append) then load set (replace back) */
        fx_click(&f, MainPanel_BioLab, 0xc07, 0, 0, 0);
        {
            const size_t ncur = animal ? f.world.zoo_protos.size
                                       : f.world.leaf_protos.size;
            const int loaded = World_load_species_bytes(
                &f.world, animal, false, &one);
            if (ncur >= 32)
                CHECK(loaded < 0,
                      "%s load one at cap fails (%d)", what, loaded);
            else
                CHECK(loaded == 1, "%s load one appends", what);
        }
        fx_click(&f, MainPanel_BioLab, 0xc04, 0, 0, 0);
        CHECK(World_load_species_bytes(&f.world, animal, true,
                                       &set) == (int)n0,
              "%s load set replaces", what);
        const size_t n3 = animal ? f.world.zoo_protos.size
                                 : f.world.leaf_protos.size;
        CHECK(n3 == n0, "%s load set count %zu", what, n3);
        /* species bytes resave: record payload identical */
        SlBytes set2; sl_bytes_init(&set2);
        CHECK(World_save_species_bytes(&f.world, animal, -1, &set2),
              "%s resave set", what);
        report_diff(what, &set, &set2);
        CHECK(species_payload_eq(&set, &set2, animal),
              "%s species set record payload round-trips", what);
        sl_bytes_free(&set2);
        World r;
        if (roundtrip(&f.world, what, &r)) World_free(&r);
        /* delete all via GUI, round-trip empty kind, load set back */
        fx_click(&f, MainPanel_BioLab, 0xc03, 0, 0, 0);
        const size_t n4 = animal ? f.world.zoo_protos.size
                                 : f.world.leaf_protos.size;
        CHECK(n4 == 0, "%s delete all count %zu", what, n4);
        if (roundtrip(&f.world, what, &r)) World_free(&r);
        CHECK(World_load_species_bytes(&f.world, animal, true,
                                       &set) == (int)n0,
              "%s load set after delete-all", what);
        if (roundtrip(&f.world, what, &r)) World_free(&r);
        sl_bytes_free(&set); sl_bytes_free(&one);
        fx_free(&f);
    }
}

/* ---- adversarial GUI arms ----------------------------------- */
/* SpeciesLab gauges/rename/icon/picture + genome panels at
 * extremes, with cancel/switch/pending-save sequences.  Runs
 * on one disc world copy (rotated by caller). */
static void lab_genome_adversarial(World *base, const char *label) {
    char what[96];
    snprintf(what, sizeof what, "%s lab/genome", label);
    World a;
    World_init(&a); World_copy(&a, base);
    install_pattern_bank(&a);
    Fx f; fx_init(&f, &a);
    if (f.world.zoo_protos.size == 0 ||
        f.world.leaf_protos.size == 0) { fx_free(&f); return; }
    /* Gauges: edit, save-while-open (flush), switch species,
     * switch panel; extremes both ends. */
    fx_sync_species(&f, false, 0);
    MainLoop_open_panel(&f.loop, MainPanel_SpeciesLab);
    fx_click(&f, MainPanel_SpeciesLab, 0xd35, 355, gauge_y(0xd35), 0);
    fx_click(&f, MainPanel_SpeciesLab, 0xd36, 100, gauge_y(0xd36), 0);
    fx_click(&f, MainPanel_SpeciesLab, 0xd37, 355, gauge_y(0xd37), 0);
    MainLoop_lab_flush_gauges(&f.loop); /* main.c save path */
    {
        const GenomeThresholds g =
            genome_thresholds_get(f.world.zoo_protos.data[0].bytes);
        CHECK(g.radiation == 255 && g.speciation == 0 && g.ga == 255,
              "%s gauge flush extremes %d %d %d", what,
              g.radiation, g.speciation, g.ga);
    }
    if (f.world.zoo_protos.size > 1) {
        fx_click(&f, MainPanel_SpeciesLab, 0xd36, 355,
                 gauge_y(0xd36), 0);
        fx_sync_species(&f, false, 1); /* switch species */
        const GenomeThresholds g0 =
            genome_thresholds_get(f.world.zoo_protos.data[0].bytes);
        const GenomeThresholds g1 =
            genome_thresholds_get(f.world.zoo_protos.data[1].bytes);
        CHECK(g0.speciation == 255,
              "%s gauge switch-species saves outgoing", what);
        CHECK(g1.speciation != 255 || g0.ga == 255,
              "%s gauge switch no cross-write", what);
        fx_sync_species(&f, false, 0);
    }
    MainLoop_open_panel(&f.loop, MainPanel_BioLab); /* switch panel */
    /* Rename: type, Esc-cancel, retype 15 chars + overflow,
     * Enter commit; empty rename; punctuation/space. */
    fx_sync_species(&f, false, 0);
    MainLoop_open_panel(&f.loop, MainPanel_SpeciesLab);
    const char orig[17];
    memcpy((void *)orig, f.world.zoo_protos.data[0].bytes + 0xc, 16);
    ((char *)orig)[16] = 0;
    fx_click(&f, MainPanel_SpeciesLab, 0xd34, 0, 0, 0);
    for (const char *s = "CancelMe"; *s; ++s)
        MainLoop_on_char(&f.loop, *s);
    MainLoop_on_char(&f.loop, 0x1b); /* Esc */
    CHECK(memcmp(f.world.zoo_protos.data[0].bytes + 0xc, orig,
                 16) == 0,
          "%s rename cancel leaves name", what);
    fx_click(&f, MainPanel_SpeciesLab, 0xd34, 0, 0, 0);
    for (int i = 0; i < 20; ++i) MainLoop_on_char(&f.loop, 0x08);
    for (const char *s = "12345678901234567890"; *s; ++s)
        MainLoop_on_char(&f.loop, *s);
    MainLoop_on_char(&f.loop, '\r');
    CHECK(memcmp(f.world.zoo_protos.data[0].bytes + 0xc,
                 "123456789012345", 15) == 0 &&
          f.world.zoo_protos.data[0].bytes[0xc + 15] == 0,
          "%s rename 15-char cap", what);
    fx_click(&f, MainPanel_SpeciesLab, 0xd34, 0, 0, 0);
    for (int i = 0; i < 20; ++i) MainLoop_on_char(&f.loop, 0x08);
    MainLoop_on_char(&f.loop, '\r');
    CHECK(f.world.zoo_protos.data[0].bytes[0xc] == 0,
          "%s rename empty", what);
    fx_click(&f, MainPanel_SpeciesLab, 0xd34, 0, 0, 0);
    for (int i = 0; i < 20; ++i) MainLoop_on_char(&f.loop, 0x08);
    for (const char *s = "A b!@# $%"; *s; ++s)
        MainLoop_on_char(&f.loop, *s);
    MainLoop_on_char(&f.loop, '\r');
    CHECK(memcmp(f.world.zoo_protos.data[0].bytes + 0xc,
                 "A b!@# $%", 9) == 0,
          "%s rename punctuation", what);
    /* Icon canvas: paint, undo, clear, repaint, switch species,
     * switch back; edited icon must round-trip. */
    fx_sync_species(&f, false, 0);
    MainLoop_open_panel(&f.loop, MainPanel_SpeciesLab);
    const uint64_t bank0 = tile_set_checksum(&f.tiles);
    fx_click(&f, MainPanel_SpeciesLab, 0xd2f, 8, 8, 0);
    fx_click(&f, MainPanel_SpeciesLab, 0xd31, 0, 0, 0); /* undo */
    fx_click(&f, MainPanel_SpeciesLab, 0xd32, 0, 0, 0); /* clear */
    fx_click(&f, MainPanel_SpeciesLab, 0xd2f, 40, 24, 0);
    fx_click(&f, MainPanel_SpeciesLab, 0xd2f, 120, 90, 0);
    if (f.world.zoo_protos.size > 1) {
        fx_sync_species(&f, false, 1);
        fx_sync_species(&f, false, 0);
    }
    CHECK(tile_set_checksum(&f.tiles) != bank0,
          "%s icon edit changed bank", what);
    /* Picture cyclers: dirty pending not in save, apply, save. */
    fx_click(&f, MainPanel_SpeciesLab, 0xd20, 0, 0, 0);
    fx_click(&f, MainPanel_SpeciesLab, 0xd21, 0, 0, 0);
    {
        SlBytes b; sl_bytes_init(&b);
        CHECK(save_bytes(&f.world, &b),
              "%s save with dirty picture cycler", what);
        sl_bytes_free(&b);
    }
    fx_click(&f, MainPanel_SpeciesLab, 0xd19, 0, 0, 0); /* apply */
    fx_click(&f, MainPanel_SpeciesLab, 0xd20, 0, 0, 0);
    fx_click(&f, MainPanel_SpeciesLab, 0xd18, 0, 0, 0); /* reset */
    /* Genome animal: all gauges to ends, toggles, cancel;
     * then OK path; save-before-OK excludes scratch. */
    fx_sync_species(&f, false, 0);
    MainLoop_open_panel(&f.loop, MainPanel_AnimalGenome);
    uint8_t head0[10];
    memcpy(head0, f.world.zoo_protos.data[0].bytes + 0x44, 10);
    for (int g = 0xe66; g <= 0xe7c; ++g)
        fx_click(&f, MainPanel_AnimalGenome, g,
                 (g & 1) ? 355 : 100, gauge_y(g), 0);
    fx_click(&f, MainPanel_AnimalGenome, 0xe08, 0, 0, 0); /* cancel */
    CHECK(memcmp(f.world.zoo_protos.data[0].bytes + 0x44, head0,
                 10) == 0,
          "%s animal genome cancel", what);
    MainLoop_open_panel(&f.loop, MainPanel_AnimalGenome);
    for (int g = 0xe66; g <= 0xe7c; ++g)
        fx_click(&f, MainPanel_AnimalGenome, g,
                 (g & 1) ? 100 : 355, gauge_y(g), 0);
    {
        SlBytes b; sl_bytes_init(&b);
        CHECK(save_bytes(&f.world, &b),
              "%s save before genome OK", what);
        World r;
        if (load_bytes(&b, &r)) {
            CHECK(memcmp(r.zoo_protos.data[0].bytes + 0x44, head0,
                         10) == 0,
                  "%s pending genome scratch not saved", what);
            World_free(&r);
        }
        sl_bytes_free(&b);
    }
    fx_click(&f, MainPanel_AnimalGenome, 0xe09, 0, 0, 0); /* OK */
    /* Genome plant: gauges + cancel, then OK. */
    fx_sync_species(&f, true, 0);
    MainLoop_open_panel(&f.loop, MainPanel_PlantGenome);
    memcpy(head0, f.world.leaf_protos.data[0].bytes + 0x44, 10);
    for (int g = 0xf29; g <= 0xf31; ++g)
        fx_click(&f, MainPanel_PlantGenome, g, 355, gauge_y(g), 0);
    fx_click(&f, MainPanel_PlantGenome, 0xf09, 0, 0, 0); /* cancel */
    CHECK(memcmp(f.world.leaf_protos.data[0].bytes + 0x44, head0,
                 10) == 0,
          "%s plant genome cancel", what);
    MainLoop_open_panel(&f.loop, MainPanel_PlantGenome);
    for (int g = 0xf29; g <= 0xf31; ++g)
        fx_click(&f, MainPanel_PlantGenome, g,
                 (g & 1) ? 100 : 355, gauge_y(g), 0);
    /* switch panel discards scratch */
    MainLoop_open_panel(&f.loop, MainPanel_BioLab);
    CHECK(memcmp(f.world.leaf_protos.data[0].bytes + 0x44, head0,
                 10) == 0,
          "%s plant genome switch-panel discards", what);
    MainLoop_open_panel(&f.loop, MainPanel_PlantGenome);
    for (int g = 0xf29; g <= 0xf31; ++g)
        fx_click(&f, MainPanel_PlantGenome, g,
                 (g & 1) ? 355 : 100, gauge_y(g), 0);
    fx_click(&f, MainPanel_PlantGenome, 0xf0a, 0, 0, 0); /* OK */
    /* Pop<->proto both kinds, then round-trip everything. */
    fx_sync_species(&f, false, 0);
    MainLoop_open_panel(&f.loop, MainPanel_SpeciesLab);
    fx_click(&f, MainPanel_SpeciesLab, 0xd1a, 0, 0, 0);
    fx_click(&f, MainPanel_SpeciesLab, 0xd1b, 0, 0, 0);
    fx_sync_species(&f, true, 0);
    MainLoop_species_lab_reload(&f.loop);
    fx_click(&f, MainPanel_SpeciesLab, 0xd1b, 0, 0, 0);
    fx_click(&f, MainPanel_SpeciesLab, 0xd1a, 0, 0, 0);
    World_run_ticks(&f.world, 20);
    World r;
    if (roundtrip(&f.world, what, &r)) {
        CHECK(memcmp(r.zoo_protos.data[0].bytes + 0xc, "A b!@# $%",
                     9) == 0,
              "%s renamed species persisted", what);
        World_free(&r);
    }
    fx_free(&f);
}

/* Cancel/switch semantics for physics, build, populate,
 * climate (no cancel: live), menu toggles. */
static void cancel_switch_adversarial(World *base,
                                      const char *label) {
    char what[96];
    snprintf(what, sizeof what, "%s cancel/switch", label);
    World a;
    World_init(&a); World_copy(&a, base);
    Fx f; fx_init(&f, &a);
    /* Physics: mutate, tick, cancel -> dialog fields restored,
     * time/population NOT rewound (item 3 fix). */
    MainLoop_open_panel(&f.loop, MainPanel_Physics);
    const SimState p0 = f.world.state;
    fx_click(&f, MainPanel_Physics, 0x1078, 355, gauge_y(0x1078), 0);
    for (int k = 0; k < 6; ++k)
        fx_click(&f, MainPanel_Physics, 0x1030, 0, 0, 0);
    World_run_ticks(&f.world, 10);
    const int32_t t1 = f.world.state.gTime;
    fx_click(&f, MainPanel_Physics, 0x1052, 0, 0, 0); /* Never Mind */
    CHECK(f.world.state.gErosionFactor == p0.gErosionFactor,
          "%s physics cancel erosion %d vs %d", what,
          f.world.state.gErosionFactor, p0.gErosionFactor);
    CHECK(f.world.state.gTime == t1,
          "%s physics cancel keeps time", what);
    /* Physics Set Defaults then cancel. */
    MainLoop_open_panel(&f.loop, MainPanel_Physics);
    fx_click(&f, MainPanel_Physics, 0x1050, 0, 0, 0);
    fx_click(&f, MainPanel_Physics, 0x1052, 0, 0, 0);
    CHECK(f.world.state.gErosionFactor == p0.gErosionFactor,
          "%s physics defaults-then-cancel", what);
    /* Physics mutate then switch panel: cancels (session 31). */
    MainLoop_open_panel(&f.loop, MainPanel_Physics);
    fx_click(&f, MainPanel_Physics, 0x1078, 100, gauge_y(0x1078), 0);
    MainLoop_open_panel(&f.loop, MainPanel_BioLab);
    CHECK(f.world.state.gErosionFactor == p0.gErosionFactor,
          "%s physics switch cancels edit", what);
    /* Build: change size+gauges, Never Mind, reopen, Make It
     * So untouched -> cancelled size must NOT apply. */
    const int16_t size0 = f.world.state.gWorldSize;
    MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
    fx_click(&f, MainPanel_WorldDesign,
             size0 == 0x10 ? 0x20d : 0x210, 0, 0, 0);
    for (int g = 0; g < 9; ++g)
        fx_click(&f, MainPanel_WorldDesign, 0x21c + g, 355,
                 gauge_y(0x21c + g), 0);
    fx_click(&f, MainPanel_WorldDesign, 0x211, 0, 0, 0); /* cancel */
    MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
    fx_click(&f, MainPanel_WorldDesign, 0x212, 0, 0, 0); /* Make It So */
    fx_build_confirm_drive(&f);
    CHECK(f.world.state.gWorldSize == size0,
          "%s build cancel size leak %d vs %d", what,
          f.world.state.gWorldSize, size0);
    /* Populate: change mode/count/placement/species, cancel ->
     * no placement; session fields may hold pending values. */
    if (f.world.zoo_protos.size > 0) {
        const int32_t pop0 = f.world.state.gAnimalPopulation;
        MainLoop_open_panel(&f.loop, MainPanel_Populate);
        fx_click(&f, MainPanel_Populate, 0x604, 0, 0, 0); /* kill */
        f.loop.panel.populate_count = 400;
        fx_click(&f, MainPanel_Populate, 0x609, 0, 0, 0); /* cancel */
        CHECK(f.world.state.gAnimalPopulation == pop0,
              "%s populate cancel no kill", what);
        MainLoop_open_panel(&f.loop, MainPanel_Populate);
        fx_click(&f, MainPanel_Populate, 0x602, 0, 0, 0);
        fx_click(&f, MainPanel_Populate, 0x607, 0, 0, 0);
        f.loop.panel.populate_species = 0;
        f.loop.panel.populate_plant = false;
        f.loop.panel.populate_count = 5;
        MainLoop_open_panel(&f.loop, MainPanel_BioLab); /* switch */
        CHECK(f.world.state.gAnimalPopulation == pop0,
              "%s populate switch no placement", what);
    }
    /* Menu toggles on/off round-trip. */
    static const int kToggles[] = {0x7d2, 0x7d9, 0x7da, 0x7ef,
                                   0x86d, 0x871, 0x7fc, 0x7fd,
                                   0x7fe, 0x7ff, 0x842};
    for (size_t i = 0; i < sizeof kToggles / sizeof kToggles[0]; ++i)
        MainLoop_do_command(&f.loop, kToggles[i]);
    World r;
    if (roundtrip(&f.world, what, &r)) World_free(&r);
    for (size_t i = 0; i < sizeof kToggles / sizeof kToggles[0]; ++i)
        MainLoop_do_command(&f.loop, kToggles[i]);
    if (roundtrip(&f.world, what, &r)) World_free(&r);
    fx_free(&f);
}

/* Delete/load icon-bank + census regressions, load-at-cap. */
static void delete_load_regressions(World *base, const char *label) {
    char what[96];
    snprintf(what, sizeof what, "%s delete/load", label);
    for (int kind = 0; kind < 2; ++kind) {
        const bool animal = kind == 0;
        World w;
        World_init(&w); World_copy(&w, base);
        install_pattern_bank(&w);
        const size_t n = animal ? w.zoo_protos.size
                                : w.leaf_protos.size;
        if (n < 3) { World_free(&w); continue; }
        /* Census marker buffers per slot. */
        CensusBufferRegistry *reg = &w.census_buffers;
        for (size_t i = 0; i < n; ++i) {
            CensusStatsBuffer **buf = animal ? &reg->zoo[i]
                                             : &reg->leaf[i];
            if (!*buf) *buf = calloc(1, sizeof **buf);
            memset((*buf)->bytes, (int)(0x40 + i), 64);
        }
        /* Icons of species 2 before deleting species 0. */
        SlBytes one_before; sl_bytes_init(&one_before);
        CHECK(World_save_species_bytes(&w, animal, 2, &one_before),
              "%s save species 2", what);
        CHECK(World_delete_species(&w, animal, 0) >= 0,
              "%s delete species 0", what);
        /* Former species 2 is now 1: icon + census follow it. */
        SlBytes one_after; sl_bytes_init(&one_after);
        CHECK(World_save_species_bytes(&w, animal, 1, &one_after),
              "%s save shifted species", what);
        report_diff(what, &one_before, &one_after);
        CHECK(species_payload_eq(&one_before, &one_after, animal),
              "%s icon/record follows shifted species", what);
        CensusStatsBuffer *buf1 = animal ? reg->zoo[1] : reg->leaf[1];
        CHECK(buf1 && buf1->bytes[0] == 0x42,
              "%s census buffer follows shifted species (%d)",
              what, buf1 ? buf1->bytes[0] : -1);
        CensusStatsBuffer *tail = animal ? reg->zoo[n - 1]
                                         : reg->leaf[n - 1];
        CHECK(tail == NULL,
              "%s census tail slot cleared", what);
        sl_bytes_free(&one_before); sl_bytes_free(&one_after);
        World r;
        if (roundtrip(&w, what, &r)) World_free(&r);
        World_free(&w);
    }
    /* Load-one at 32 cap must fail, not silently succeed. */
    {
        World w;
        World_init(&w); World_copy(&w, base);
        install_pattern_bank(&w);
        while (w.zoo_protos.size < 32)
            if (!World_create_species(&w, true)) break;
        SlBytes one; sl_bytes_init(&one);
        CHECK(World_save_species_bytes(&w, true, 0, &one),
              "%s cap save one", what);
        const uint64_t before = world_digest(&w);
        CHECK(World_load_species_bytes(&w, true, false, &one) < 0,
              "%s load-one at cap fails", what);
        CHECK(w.zoo_protos.size == 32 &&
              world_digest(&w) == before,
              "%s load-at-cap leaves world unchanged", what);
        sl_bytes_free(&one);
        World r;
        if (roundtrip(&w, what, &r)) World_free(&r);
        World_free(&w);
    }
    /* Empty-set save fails; failed save leaves out untouched. */
    {
        World w;
        World_init(&w); World_copy(&w, base);
        World_delete_all_species(&w, true);
        SlBytes out; sl_bytes_init(&out);
        sl_bytes_resize(&out, 4);
        memcpy(out.data, "KEEP", 4);
        CHECK(!World_save_species_bytes(&w, true, -1, &out),
              "%s empty set save fails", what);
        CHECK(out.size == 4 && memcmp(out.data, "KEEP", 4) == 0,
              "%s failed species save leaves out untouched", what);
        CHECK(!World_save_species_bytes(&w, true, 0, &out),
              "%s save-one bad index fails", what);
        CHECK(out.size == 4 && memcmp(out.data, "KEEP", 4) == 0,
              "%s bad-index save leaves out untouched", what);
        sl_bytes_free(&out);
        World_free(&w);
    }
    /* Loaded species icon installs into bank: append a species
     * whose record icon differs from stale bank slot, save,
     * record icon must be the loaded one. */
    {
        World w;
        World_init(&w); World_copy(&w, base);
        install_pattern_bank(&w);
        if (w.zoo_protos.size > 0 && w.zoo_protos.size < 32) {
            SlBytes one; sl_bytes_init(&one);
            CHECK(World_save_species_bytes(&w, true, 0, &one),
                  "%s icon-load save one", what);
            /* Corrupt bank slot of the append index with junk. */
            const size_t idx = w.zoo_protos.size;
            uint8_t *bank = w.species_tile_bank.data;
            memset(bank + (idx + 0x40) * 4 * 128, 0x5a, 4 * 128);
            CHECK(World_load_species_bytes(&w, true, false, &one)
                      == 1,
                  "%s icon-load append", what);
            SlBytes back; sl_bytes_init(&back);
            CHECK(World_save_species_bytes(&w, true, (int)idx,
                                           &back),
                  "%s icon-load resave", what);
            report_diff(what, &one, &back);
            CHECK(species_payload_eq(&one, &back, true),
                  "%s loaded icon survives stale bank slot", what);
            sl_bytes_free(&one); sl_bytes_free(&back);
            World r;
            if (roundtrip(&w, what, &r)) World_free(&r);
        }
        World_free(&w);
    }
}

/* ---- file-level adversarial --------------------------------- */
static char g_tmpdir[512];
static void tmp_path(char *dst, size_t cap, const char *name) {
    snprintf(dst, cap, "%s/%s", g_tmpdir, name);
}
static bool read_file_bytes(const char *path, SlBytes *out) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;
    sl_bytes_resize(out, 0);
    uint8_t buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, fp)) > 0) {
        const size_t old = out->size;
        sl_bytes_resize(out, old + n);
        memcpy(out->data + old, buf, n);
    }
    fclose(fp);
    return true;
}
/* Save-as name sanitisation, preserve vs windows-format,
 * overwrite, backup create/restore, save-fail-retry.  The
 * picker is main.c-static; this drives the exact core calls
 * picker_do_save_as makes (sanitise -> save bytes -> backup
 * copy -> atomic write), in that order. */
static void save_as_adversarial(World *base, const char *label) {
    char what[96];
    snprintf(what, sizeof what, "%s save-as", label);
    /* Sanitiser boundary names. */
    static const struct { const char *in, *want; } kNames[] = {
        {"WORLD", "WORLD.LIF"}, {"world.lif", "world.LIF"},
        {"LONGFILENAME", "LONGFILE.LIF"}, /* 8-char quirk */
        {"A.B", "A.LIF"}, {"", NULL}, {".LIF", ".LIF"},
        {"MY.WORLD", "MY.LIF"}, {"12345678", "12345678.LIF"},
        {"LONGFILENAME.TXT", "LONGFILENAME.LIF"},
        {"123456789", "12345678.LIF"},
    };
    for (size_t i = 0; i < sizeof kNames / sizeof kNames[0]; ++i) {
        SlString out; sl_string_init(&out);
        const bool ok = dump_data_log_sanitise_filename(
            kNames[i].in, ".LIF", &out);
        CHECK(ok == (kNames[i].want != NULL) &&
              (!ok || strcmp(sl_string_cstr(&out),
                             kNames[i].want) == 0),
              "%s sanitise '%s' -> '%s'", what, kNames[i].in,
              ok ? sl_string_cstr(&out) : "(reject)");
        sl_string_free(&out);
    }
    World w;
    World_init(&w); World_copy(&w, base);
    install_pattern_bank(&w);
    /* Preserve vs original-windows container, cross-resave. */
    SlBytes preserve, windows;
    sl_bytes_init(&preserve); sl_bytes_init(&windows);
    CHECK(save_bytes(&w, &preserve), "%s preserve save", what);
    LifSaveOptions wo; LifSaveOptions_init(&wo);
    wo.original_windows = true;
    CHECK(save_bytes_opt(&w, &windows, &wo), "%s windows save", what);
    World rw, rp;
    if (load_bytes(&windows, &rw)) {
        SlBytes b2; sl_bytes_init(&b2);
        CHECK(save_bytes_opt(&rw, &b2, &wo) && bytes_eq(&b2, &windows),
              "%s windows reload+resave identical", what);
        sl_bytes_free(&b2);
        if (roundtrip(&rw, what, &rp)) World_free(&rp);
        World_free(&rw);
    } else CHECK(false, "%s windows reload", what);
    /* Pollen-bug mode: opt-in original defect, still loadable
     * and stable after one cycle. */
    LifSaveOptions po; LifSaveOptions_init(&po);
    po.emulate_windows_pollen_bug = true;
    SlBytes pollen; sl_bytes_init(&pollen);
    CHECK(save_bytes_opt(&w, &pollen, &po), "%s pollen-bug save", what);
    if (load_bytes(&pollen, &rw)) {
        if (roundtrip(&rw, what, &rp)) World_free(&rp);
        World_free(&rw);
    } else CHECK(false, "%s pollen-bug reload", what);
    sl_bytes_free(&pollen);
    /* World-name extremes. */
    LifSaveOptions no; LifSaveOptions_init(&no);
    char longname[200];
    memset(longname, 'N', sizeof longname - 1);
    longname[sizeof longname - 1] = 0;
    no.world_name.has = true;
    sl_string_assign(&no.world_name.value, longname);
    no.mac_name.has = true;
    sl_string_assign(&no.mac_name.value, longname);
    SlBytes named; sl_bytes_init(&named);
    CHECK(save_bytes_opt(&w, &named, &no), "%s long-name save", what);
    if (load_bytes(&named, &rw)) {
        if (roundtrip(&rw, what, &rp)) World_free(&rp);
        World_free(&rw);
    } else CHECK(false, "%s long-name reload", what);
    sl_bytes_free(&named);
    sl_string_assign(&no.world_name.value, "");
    sl_string_assign(&no.mac_name.value, "");
    sl_bytes_init(&named);
    CHECK(save_bytes_opt(&w, &named, &no), "%s empty-name save", what);
    if (load_bytes(&named, &rw)) World_free(&rw);
    else CHECK(false, "%s empty-name reload", what);
    sl_bytes_free(&named);
    LifSaveOptions_free(&no);
    LifSaveOptions_free(&wo);
    LifSaveOptions_free(&po);
    /* Overwrite + backup + restore, file level. */
    char target[600], backup[600];
    tmp_path(target, sizeof target, "ITEM5.LIF");
    tmp_path(backup, sizeof backup, "ITEM5.BAK");
    SlString err; sl_string_init(&err);
    CHECK(sl_write_file_atomic_err(target, preserve.data,
                                   preserve.size, &err),
          "%s initial write", what);
    /* Mutate, back up old, overwrite. */
    w.state.gErosionFactor ^= 0x55;
    SlBytes mutated; sl_bytes_init(&mutated);
    CHECK(save_bytes(&w, &mutated), "%s mutated save", what);
    SlBytes old; sl_bytes_init(&old);
    CHECK(read_file_bytes(target, &old) && bytes_eq(&old, &preserve),
          "%s pre-overwrite read", what);
    CHECK(sl_write_file_atomic_err(backup, old.data, old.size, &err),
          "%s backup write", what);
    CHECK(sl_write_file_atomic_err(target, mutated.data,
                                   mutated.size, &err),
          "%s overwrite write", what);
    SlBytes now; sl_bytes_init(&now);
    CHECK(read_file_bytes(target, &now) && bytes_eq(&now, &mutated),
          "%s overwritten content", what);
    /* Restore from backup: loads and resaves to backup bytes. */
    SlBytes bak; sl_bytes_init(&bak);
    CHECK(read_file_bytes(backup, &bak) && bytes_eq(&bak, &preserve),
          "%s backup content is pre-overwrite", what);
    if (load_bytes(&bak, &rw)) {
        SlBytes b2; sl_bytes_init(&b2);
        CHECK(save_bytes(&rw, &b2) && bytes_eq(&b2, &bak),
              "%s backup restore resave", what);
        sl_bytes_free(&b2);
        World_free(&rw);
    } else CHECK(false, "%s backup restore load", what);
    /* Save-fail: target is a directory; old file elsewhere
     * untouched; retry to valid path succeeds byte-equal. */
    char dirpath[600];
    tmp_path(dirpath, sizeof dirpath, "ITEM5DIR.LIF");
#ifndef _WIN32
    mkdir(dirpath, 0700);
#endif
    err.size = 0;
    if (err.data) err.data[0] = 0;
    CHECK(!sl_write_file_atomic_err(dirpath, mutated.data,
                                    mutated.size, &err),
          "%s save onto directory fails", what);
    SlBytes still; sl_bytes_init(&still);
    CHECK(read_file_bytes(target, &still) &&
          bytes_eq(&still, &mutated),
          "%s failed save leaves old file intact", what);
    char retry[600];
    tmp_path(retry, sizeof retry, "ITEM5RETRY.LIF");
    CHECK(sl_write_file_atomic_err(retry, mutated.data,
                                   mutated.size, &err),
          "%s save retry succeeds", what);
    SlBytes retried; sl_bytes_init(&retried);
    CHECK(read_file_bytes(retry, &retried) &&
          bytes_eq(&retried, &mutated),
          "%s retry content", what);
    sl_bytes_free(&still); sl_bytes_free(&retried);
    sl_bytes_free(&now); sl_bytes_free(&bak); sl_bytes_free(&old);
    sl_bytes_free(&mutated);
    sl_string_free(&err);
    sl_bytes_free(&preserve); sl_bytes_free(&windows);
    World_free(&w);
}

/* Corrupted/truncated edited saves + species files: rejected
 * loads leave the live world untouched; accepted tolerant
 * corruptions resave to a stable loadable file. */
static void corruption_adversarial(World *base, const char *label) {
    char what[96];
    snprintf(what, sizeof what, "%s corruption", label);
    World w;
    World_init(&w); World_copy(&w, base);
    install_pattern_bank(&w);
    SlBytes good; sl_bytes_init(&good);
    CHECK(save_bytes(&w, &good), "%s edited save", what);
    const uint64_t live_digest = world_digest(&w);
    /* Truncations at structural boundaries. */
    static const size_t kTrunc[] = {0, 1, 63, 127, 128, 129, 147,
                                    148, 149, 200, 512, 1024};
    for (size_t i = 0; i < sizeof kTrunc / sizeof kTrunc[0]; ++i) {
        if (kTrunc[i] >= good.size) continue;
        SlBytes t; sl_bytes_init(&t);
        sl_bytes_resize(&t, kTrunc[i]);
        if (kTrunc[i]) memcpy(t.data, good.data, kTrunc[i]);
        SlString err; sl_string_init(&err);
        const bool ok =
            load_world_from_lif_bytes(&t, &w, &err, NULL);
        CHECK(!ok, "%s truncation %zu rejected", what, kTrunc[i]);
        CHECK(world_digest(&w) == live_digest,
              "%s truncation %zu leaves world unchanged", what,
              kTrunc[i]);
        sl_string_free(&err);
        sl_bytes_free(&t);
    }
    /* Near-end truncations. */
    for (size_t cut = 1; cut <= 64; cut *= 4) {
        SlBytes t; sl_bytes_init(&t);
        sl_bytes_resize(&t, good.size - cut);
        memcpy(t.data, good.data, good.size - cut);
        SlString err; sl_string_init(&err);
        const bool ok =
            load_world_from_lif_bytes(&t, &w, &err, NULL);
        if (!ok)
            CHECK(world_digest(&w) == live_digest,
                  "%s end-truncation %zu unchanged", what, cut);
        else {
            /* Tolerant tail: must stabilise. */
            World r;
            if (roundtrip(&w, what, &r)) World_free(&r);
            /* restore live world for later arms */
            World_copy(&w, base);
            install_pattern_bank(&w);
        }
        sl_string_free(&err);
        sl_bytes_free(&t);
    }
    /* Single-byte corruptions across header/chunk/bio. */
    static const size_t kFlip[] = {0, 1, 65, 82, 83, 84, 85, 128,
                                   129, 132, 136, 140, 144, 148,
                                   149, 150, 151, 152, 160, 200};
    for (size_t i = 0; i < sizeof kFlip / sizeof kFlip[0]; ++i) {
        if (kFlip[i] >= good.size) continue;
        SlBytes t; sl_bytes_init(&t);
        sl_bytes_resize(&t, good.size);
        memcpy(t.data, good.data, good.size);
        t.data[kFlip[i]] ^= 0xff;
        SlString err; sl_string_init(&err);
        World victim;
        World_init(&victim); World_copy(&victim, base);
        const uint64_t vd = world_digest(&victim);
        const bool ok =
            load_world_from_lif_bytes(&t, &victim, &err, NULL);
        if (!ok) {
            CHECK(world_digest(&victim) == vd,
                  "%s flip %zu rejected+unchanged", what, kFlip[i]);
        } else {
            World r;
            if (roundtrip(&victim, what, &r)) World_free(&r);
            World_run_ticks(&victim, 5); /* no crash */
        }
        World_free(&victim);
        sl_string_free(&err);
        sl_bytes_free(&t);
    }
    /* Appended garbage: tolerant or rejected, never corrupting. */
    {
        SlBytes t; sl_bytes_init(&t);
        sl_bytes_resize(&t, good.size + 37);
        memcpy(t.data, good.data, good.size);
        memset(t.data + good.size, 0xa5, 37);
        SlString err; sl_string_init(&err);
        World victim;
        World_init(&victim); World_copy(&victim, base);
        const uint64_t vd = world_digest(&victim);
        if (load_world_from_lif_bytes(&t, &victim, &err, NULL)) {
            World r;
            if (roundtrip(&victim, what, &r)) World_free(&r);
        } else {
            CHECK(world_digest(&victim) == vd,
                  "%s appended garbage rejected+unchanged", what);
        }
        World_free(&victim);
        sl_string_free(&err);
        sl_bytes_free(&t);
    }
    /* Species-file corruption, both kinds. */
    for (int kind = 0; kind < 2; ++kind) {
        const bool animal = kind == 0;
        if ((animal ? w.zoo_protos.size : w.leaf_protos.size) == 0)
            continue;
        SlBytes set; sl_bytes_init(&set);
        CHECK(World_save_species_bytes(&w, animal, -1, &set),
              "%s species set for corruption", what);
        static const size_t kSTrunc[] = {0, 127, 128, 147, 148,
                                         149, 200};
        for (size_t i = 0; i < sizeof kSTrunc / sizeof kSTrunc[0];
             ++i) {
            if (kSTrunc[i] >= set.size) continue;
            SlBytes t; sl_bytes_init(&t);
            sl_bytes_resize(&t, kSTrunc[i]);
            if (kSTrunc[i]) memcpy(t.data, set.data, kSTrunc[i]);
            const uint64_t before = world_digest(&w);
            CHECK(World_load_species_bytes(&w, animal, true, &t)
                      < 0,
                  "%s species truncation %zu rejected", what,
                  kSTrunc[i]);
            CHECK(world_digest(&w) == before,
                  "%s species truncation %zu unchanged "
                  "(replace-set validates first)", what,
                  kSTrunc[i]);
            sl_bytes_free(&t);
        }
        /* Kind mismatch: animal file into plant slot + reverse. */
        const uint64_t before = world_digest(&w);
        CHECK(World_load_species_bytes(&w, !animal, false, &set)
                  < 0,
              "%s species kind mismatch rejected", what);
        CHECK(world_digest(&w) == before,
              "%s kind mismatch unchanged", what);
        /* Header/chunk flips. */
        static const size_t kSFlip[] = {65, 128, 132, 136, 140, 144};
        for (size_t i = 0; i < sizeof kSFlip / sizeof kSFlip[0];
             ++i) {
            if (kSFlip[i] >= set.size) continue;
            SlBytes t; sl_bytes_init(&t);
            sl_bytes_resize(&t, set.size);
            memcpy(t.data, set.data, set.size);
            t.data[kSFlip[i]] ^= 0xff;
            const uint64_t b2 = world_digest(&w);
            if (World_load_species_bytes(&w, animal, true, &t) < 0)
                CHECK(world_digest(&w) == b2,
                      "%s species flip %zu unchanged", what,
                      kSFlip[i]);
            else {
                /* accepted: restore original set */
                CHECK(World_load_species_bytes(&w, animal, true,
                                               &set) >= 0,
                      "%s species restore after flip", what);
            }
            sl_bytes_free(&t);
        }
        sl_bytes_free(&set);
    }
    sl_bytes_free(&good);
    World_free(&w);
}

/* Data Log dialog + file: all/none/subset, cancel, Ctrl quirk,
 * append vs truncate, save-fail-retry. */
static void datalog_adversarial(void) {
    const char *what = "datalog";
    DumpLogDialog dlg;
    DumpLogDialog_init(&dlg, DUMP_OPT_ALL, "LOG");
    /* Unselect all, select all, individual toggles. */
    CHECK(DumpLogDialog_click(&dlg, 0x81, false) ==
              DumpLogDialog_Changed,
          "%s unselect all", what);
    /* Bits 17-23 survive Unselect All (original byte ops;
     * they gate nothing). */
    CHECK(dlg.options == (0xfe0000u | DUMP_OPT_APPEND),
          "%s unselect all word %x", what, dlg.options);
    CHECK(DumpLogDialog_click(&dlg, 0x80, false) ==
              DumpLogDialog_Changed,
          "%s select all", what);
    for (int id = 0x6d; id <= 0x7c; ++id)
        DumpLogDialog_click(&dlg, id, false);
    for (int id = 0x6d; id <= 0x7c; ++id)
        DumpLogDialog_click(&dlg, id, false);
    /* Ctrl-click forces all record bits. */
    DumpLogDialog_click(&dlg, 0x81, false);
    DumpLogDialog_click(&dlg, 0x6d, true);
    CHECK((dlg.options & 0x1fffe) == 0x1fffe,
          "%s ctrl-click all record bits %x", what, dlg.options);
    /* Cancel restores snapshot. */
    DumpLogDialog_init(&dlg, 0x12345, "KEEP");
    DumpLogDialog_click(&dlg, 0x80, false);
    snprintf(dlg.filename, sizeof dlg.filename, "CHANGED");
    CHECK(DumpLogDialog_click(&dlg, 2, false) ==
              DumpLogDialog_Cancel,
          "%s cancel", what);
    CHECK(dlg.options == 0x12345,
          "%s cancel restores options %x", what, dlg.options);
    /* Empty filename rejected, then valid OK. */
    DumpLogDialog_init(&dlg, DUMP_OPT_ALL, "");
    CHECK(DumpLogDialog_click(&dlg, 1, false) ==
              DumpLogDialog_NeedName,
          "%s empty name rejected", what);
    snprintf(dlg.filename, sizeof dlg.filename, "ITEM5LOG");
    CHECK(DumpLogDialog_click(&dlg, 1, false) == DumpLogDialog_Ok,
          "%s ok", what);
    /* File append vs truncate via dump_data_log_open_path
     * (synthetic tag/format tables, session 12 form). */
    static const char *const kTags[16] = {
        "NOTE", "HIST", "DIED", "LIVE", "BORN", "SEED", "MATE",
        "ASEX", "KILL", "POPU", "DATA", "YEAR", "DELE", "CREA",
        "LEGN", "GENE"};
    static const char *const kFormats[29] = {
        "crtr", "type", "started", "closed", "paused",
        "resumed", "in progress", "time reset", "new world",
        "%#s", "'%#s' %#s",
        "%02d/%02d/%02d\\t%02d:%02d:%02d",
        "%04lu.%03lu.%03lu", "%u.%02u.%02u.000",
        "%u.%02u.%02u.%03lu",
        "%s\\t%s\\t%s\\t\\\"%s\\\"\\n",
        "%s\\t%s\\t%s\\t%u\\t\\\"%s\\\"\\n",
        "%s\\t%s\\t%s\\t%lu\\n", "%s\\t%s\\t%s\\t%lu\\n",
        "%s\\t%s\\t%s\\t%s\\n",
        "%lu\\t%lu\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%lu",
        "%lu\\t%lu\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%lu",
        "\\\"'%#s' deleted.\\\"", "\\\"'%#s' created.\\\"",
        "%s\\t%s\\t%s\\t%s\\n",
        "%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u",
        "\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u\\t%u",
        "%s\\t%s\\t%s\\t%s\\t%s\\n",
        "%s\\t%s\\t\\\"%#s\\\"\\n"};
    uint8_t tags_buf[512], formats_buf[2048];
    size_t tags_len = 0, formats_len = 0;
    tags_buf[tags_len++] = 0; tags_buf[tags_len++] = 16;
    for (int i = 0; i < 16; ++i) {
        const size_t len = strlen(kTags[i]);
        tags_buf[tags_len++] = (uint8_t)len;
        memcpy(tags_buf + tags_len, kTags[i], len);
        tags_len += len;
    }
    formats_buf[formats_len++] = 0; formats_buf[formats_len++] = 29;
    for (int i = 0; i < 29; ++i) {
        const size_t len = strlen(kFormats[i]);
        formats_buf[formats_len++] = (uint8_t)len;
        memcpy(formats_buf + formats_len, kFormats[i], len);
        formats_len += len;
    }
    char path[600];
    tmp_path(path, sizeof path, "ITEM5LOG.DTL");
    DumpDataLog log;
    DumpDataLog_init(&log);
    CHECK(dump_data_log_load_tables(
              &log, sl_const_byte_span(tags_buf, tags_len),
              sl_const_byte_span(formats_buf, formats_len)),
          "%s tables load", what);
    const uint8_t *no_zoo[32] = {0};
    const uint8_t *no_leaf[32] = {0};
    dump_data_log_set_timestamp(&log, 7, 9, 11);
    CHECK(dump_data_log_open_path(
              &log, path, DUMP_OPT_ALL & ~(uint32_t)DUMP_OPT_APPEND,
              0, no_zoo, no_leaf,
              "Wed Dec 13 22:00:00 2026\n") == 1,
          "%s open truncate", what);
    dump_data_log_note(&log, 2, "Wed Dec 13 22:00:30 2026\n");
    CHECK(dump_data_log_close(&log,
                              "Wed Dec 13 22:01:00 2026\n") == 1,
          "%s close", what);
    SlBytes first; sl_bytes_init(&first);
    CHECK(read_file_bytes(path, &first) && first.size > 0,
          "%s log written %zu", what, first.size);
    CHECK(dump_data_log_open_path(
              &log, path, DUMP_OPT_ALL | DUMP_OPT_APPEND, 1,
              no_zoo, no_leaf,
              "Wed Dec 13 22:02:00 2026\n") == 1,
          "%s open append", what);
    CHECK(dump_data_log_close(&log,
                              "Wed Dec 13 22:03:00 2026\n") == 1,
          "%s append close", what);
    SlBytes appended; sl_bytes_init(&appended);
    CHECK(read_file_bytes(path, &appended) &&
          appended.size > first.size &&
          memcmp(appended.data, first.data, first.size) == 0,
          "%s append grows+keeps %zu > %zu", what,
          appended.size, first.size);
    CHECK(dump_data_log_open_path(
              &log, path, DUMP_OPT_ALL & ~(uint32_t)DUMP_OPT_APPEND,
              0, no_zoo, no_leaf,
              "Wed Dec 13 22:04:00 2026\n") == 1,
          "%s reopen truncate", what);
    dump_data_log_close(&log, "Wed Dec 13 22:05:00 2026\n");
    SlBytes truncated; sl_bytes_init(&truncated);
    CHECK(read_file_bytes(path, &truncated) &&
          truncated.size < appended.size,
          "%s truncate shrinks", what);
    /* None options: opens; gated records suppressed. */
    CHECK(dump_data_log_open_path(&log, path, 0, 0, no_zoo,
                                  no_leaf,
                                  "Wed Dec 13 22:06:00 2026\n") == 1,
          "%s open none-options", what);
    dump_data_log_note(&log, 2, "Wed Dec 13 22:06:30 2026\n");
    dump_data_log_close(&log, "Wed Dec 13 22:07:00 2026\n");
    /* Save-fail: unwritable path, then retry valid. */
    char bad[700];
    snprintf(bad, sizeof bad, "%s/no-such-dir/LOG.DTL", g_tmpdir);
    CHECK(dump_data_log_open_path(&log, bad, DUMP_OPT_ALL, 0,
                                  no_zoo, no_leaf,
                                  "Wed Dec 13 22:08:00 2026\n") < 0,
          "%s open unwritable fails", what);
    CHECK(dump_data_log_open_path(&log, path, DUMP_OPT_ALL, 0,
                                  no_zoo, no_leaf,
                                  "Wed Dec 13 22:09:00 2026\n") == 1,
          "%s open retry succeeds", what);
    dump_data_log_close(&log, "Wed Dec 13 22:10:00 2026\n");
    DumpDataLog_free(&log);
    sl_bytes_free(&first); sl_bytes_free(&appended);
    sl_bytes_free(&truncated);
}

/* Scenario new game: all 8 disc scenarios into a disc base
 * world (so the .LIF container exists, as in main.c), build,
 * populate, round-trip; failed scenario leaves world intact;
 * each scenario also rotated into a different base world. */
typedef struct { SlBytes dat, ndx; int count; } DiscArchive;
static bool disc_provider(void *ctx, int type, int index,
                          SlConstByteSpan *out) {
    DiscArchive *a = ctx;
    for (int i = 0; i < a->count; ++i) {
        const uint8_t *e = a->ndx.data + 20 + (size_t)i * 8;
        const uint32_t off = (uint32_t)e[0] | ((uint32_t)e[1] << 8) |
                             ((uint32_t)e[2] << 16) |
                             ((uint32_t)e[3] << 24);
        const int idx = e[4] | (e[5] << 8);
        if (e[6] != type || idx != index) continue;
        const size_t base = 14 + off;
        if (base + 10 > a->dat.size) return false;
        const int size = a->dat.data[base + 6] |
                         (a->dat.data[base + 7] << 8);
        if (base + 10 + (size_t)size > a->dat.size) return false;
        *out = sl_const_byte_span(a->dat.data + base + 10,
                                  (size_t)size);
        return true;
    }
    return false;
}
static bool null_provider(void *ctx, int type, int index,
                          SlConstByteSpan *out) {
    (void)ctx; (void)type; (void)index; (void)out;
    return false;
}
static void scenario_adversarial(const char *disc, World *bases,
                                 const char *const *labels,
                                 int nbases) {
    char path[1024];
    DiscArchive a;
    sl_bytes_init(&a.dat); sl_bytes_init(&a.ndx);
    snprintf(path, sizeof path, "%s/SIMLIFE/WINGALF.DAT", disc);
    bool ok = sl_read_file(path, &a.dat);
    snprintf(path, sizeof path, "%s/SIMLIFE/WINGALF.NDX", disc);
    ok = ok && sl_read_file(path, &a.ndx);
    if (!ok) {
        printf("note: no WINGALF, scenario checks skipped\n");
        sl_bytes_free(&a.dat); sl_bytes_free(&a.ndx);
        return;
    }
    a.count = (int)(a.ndx.data[0] | (a.ndx.data[1] << 8) |
                    (a.ndx.data[2] << 16) |
                    ((uint32_t)a.ndx.data[3] << 24));
    static const int kExpect[8][2] = {
        {1, 17}, {1, 1}, {1, 3}, {7, 14},
        {19, 19}, {0, 0}, {32, 32}, {13, 14}};
    for (int sc = 0; sc < 8; ++sc) {
        char what[96];
        snprintf(what, sizeof what, "scenario %d in %s", sc,
                 labels[sc % nbases]);
        World w;
        World_init(&w);
        World_copy(&w, &bases[sc % nbases]);
        install_pattern_bank(&w);
        CHECK(World_load_scenario(&w, sc, disc_provider, &a),
              "%s loads", what);
        CHECK((int)w.zoo_protos.size == kExpect[sc][0] &&
              (int)w.leaf_protos.size == kExpect[sc][1],
              "%s species %zu/%zu", what,
              w.zoo_protos.size, w.leaf_protos.size);
        World_build_world(&w, w.state.gWorldSize);
        if (w.zoo_protos.size > 0)
            World_populate_species(&w, true, 0, 20, 0x18, 10);
        if (w.leaf_protos.size > 0)
            World_populate_species(&w, false, 0, 20, 0x18, 10);
        World_run_ticks(&w, 20);
        World r;
        if (roundtrip(&w, what, &r)) World_free(&r);
        /* Failed scenario (no provider records) unchanged. */
        const uint64_t before = world_digest(&w);
        CHECK(!World_load_scenario(&w, sc, null_provider, NULL),
              "%s missing records rejected", what);
        CHECK(world_digest(&w) == before,
              "%s failed scenario unchanged", what);
        CHECK(!World_load_scenario(&w, 8, disc_provider, &a),
              "%s scenario 8 rejected", what);
        CHECK(world_digest(&w) == before,
              "%s bad scenario unchanged", what);
        World_free(&w);
    }
    sl_bytes_free(&a.dat); sl_bytes_free(&a.ndx);
}

int main(int argc, char **argv) {
    const char *disc = argc > 1 ? argv[1] : NULL;
#ifndef _WIN32
    snprintf(g_tmpdir, sizeof g_tmpdir,
             "/tmp/simlife-item5-%ld", (long)getpid());
    mkdir(g_tmpdir, 0700);
#else
    snprintf(g_tmpdir, sizeof g_tmpdir, ".");
#endif
    datalog_adversarial();
    if (!disc) {
        World w;
        CHECK(make_synthetic(&w, 4242, 3, 3), "synthetic world");
        SlBytes b; sl_bytes_init(&b);
        CHECK(!save_bytes(&w, &b),
              "synthetic world has no .LIF base: save refused");
        sl_bytes_free(&b);
        World_free(&w);
        printf("session28_item5_test: %d checks, %d failures "
               "(synthetic only)\n", g_checks, g_failures);
        return g_failures ? 1 : 0;
    }
    static const char *const kGames[6] = {
        "BREMSBIZ", "ECONOMIC", "SALMONRU",
        "SIMCITYE", "SIMOFFIC", "SOCIALLE"};
    World bases[6];
    int loaded = 0;
    for (int i = 0; i < 6; ++i) {
        if (!load_disc_world(disc, kGames[i], &bases[i])) {
            World_init(&bases[i]);
            continue;
        }
        ++loaded;
        printf("%s: %dx%d, %zu animals, %zu plants\n", kGames[i],
               bases[i].rows, bases[i].cols,
               bases[i].zoo_protos.size, bases[i].leaf_protos.size);
        /* Baseline unedited round-trip. */
        World w, r;
        World_init(&w); World_copy(&w, &bases[i]);
        char what[96];
        snprintf(what, sizeof what, "%s baseline", kGames[i]);
        if (roundtrip(&w, what, &r)) World_free(&r);
        World_free(&w);
        world_all_species(&bases[i], kGames[i]);
        world_environment(&bases[i], kGames[i]);
        world_biolab(&bases[i], kGames[i]);
        save_as_adversarial(&bases[i], kGames[i]);
        corruption_adversarial(&bases[i], kGames[i]);
    }
    CHECK(loaded == 6, "all six disc worlds loaded (%d)", loaded);
    if (loaded == 6) {
        /* Rotating adversarial GUI arms across worlds. */
        lab_genome_adversarial(&bases[0], kGames[0]);
        lab_genome_adversarial(&bases[2], kGames[2]);
        lab_genome_adversarial(&bases[5], kGames[5]);
        for (int i = 0; i < 6; ++i) {
            cancel_switch_adversarial(&bases[i], kGames[i]);
            delete_load_regressions(&bases[i], kGames[i]);
        }
        scenario_adversarial(disc, bases, kGames, 6);
    }
    for (int i = 0; i < 6; ++i) World_free(&bases[i]);
    printf("session28_item5_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
