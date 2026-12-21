/* Session 11 slice D: expansion -- SOCIALLE perf fast paths,
 * save proto-stats diff fixes, panel layout.
 * Synthetic checks always run; disc checks when argv[1] is the
 * disc SIMLIFE dir.  See notes/session11_expansion.md.
 * CMake (coordinator): session11_expansion_test linked
 * win16_shim simlife_platform simlife_core, argv = disc dir. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "data_files.h"
#include "engine_loops.h"
#include "main_loop.h"
#include "rng.h"
#include "ui_windows.h"
#include "world.h"

static int g_checks = 0;
static int g_failures = 0;
#define CHECK(cond, ...)                                     \
    do {                                                     \
        ++g_checks;                                          \
        if (!(cond)) {                                       \
            ++g_failures;                                    \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);      \
            printf(__VA_ARGS__);                             \
            printf("\n");                                    \
        }                                                    \
    } while (0)

/* ---- get_animal_neighborhood fast path vs reference -------- */
/* Reference transcription of the pre-session-11 (slow) body. */
static void nabes_ref(EngineLoopState *s, int32_t cell, int32_t x,
                      int32_t y, int16_t species_index,
                      const CellLayers *layers) {
    s->nabes_empty = 0xff;
    s->nabes_no_animal = 0xff;
    s->nabes_water = s->nabes_edge = s->nabes_land = s->nabes_food = 0;
    s->nabes_my_species = s->nabes_other_species = 0;
    s->nabes_other_trail = s->nabes_my_trail = 0;
    s->nabes_plant = s->nabes_seed = s->nabes_rock = 0;
    s->nabes_mutagen = s->nabes_toxin = s->nabes_same_alt = 0;
    s->nabes_lower_alt = s->nabes_higher_alt = s->nabes_cliff_alt = 0;
    s->nabes_fire = 0;
    if (x == 0) s->nabes_edge = 0xc1;
    if (y == 0) s->nabes_edge |= 7;
    if (x == s->cols_m1) s->nabes_edge |= 0x1c;
    if (y == s->rows_m1) s->nabes_edge |= 0x70;
    s->nabes_empty = (uint8_t)(~s->nabes_edge);
    uint8_t centre_alt =
        (uint8_t)(CellLayerView_get(&layers->pres, cell) & 0x78);
    const int32_t off[8] = {-s->cols_p1, -s->cols, -s->cols_m1, 1,
                            s->cols_p1,  s->cols,  s->cols_m1,  -1};
    for (int d = 0; d < 8; ++d) {
        uint8_t bit = (uint8_t)(1u << d);
        if (s->nabes_edge & bit) {
            s->nabes_empty ^= bit;
            continue;
        }
        int32_t n = cell + off[d];
        if (CellLayerView_get(&layers->cell_lo, n) & 0x40)
            s->nabes_water |= bit;
        else
            s->nabes_land |= bit;
        uint8_t presence =
            (uint8_t)(CellLayerView_get(&layers->pres, n) & 7);
        if (presence != 0) {
            s->nabes_empty ^= bit;
            switch (presence) {
                case 1: s->nabes_rock |= bit; break;
                case 2: s->nabes_food |= bit; break;
                case 3: s->nabes_mutagen |= bit; break;
                case 4: s->nabes_toxin |= bit; break;
                case 6: s->nabes_fire |= bit; break;
                default: break;
            }
        }
        uint8_t animal = CellLayerView_get(&layers->animal_cell, n);
        if (animal & 0x80) {
            if ((animal & 0x1f) == (uint8_t)(species_index))
                s->nabes_my_species |= bit;
            else
                s->nabes_other_species |= bit;
            s->nabes_empty ^= bit;
            s->nabes_no_animal ^= bit;
        }
        uint8_t plant = CellLayerView_get(&layers->plant_cell, n);
        if (plant & 0x80) {
            if ((plant & 0x60) == 0)
                s->nabes_seed |= bit;
            else
                s->nabes_plant |= bit;
        }
        int16_t alt_diff = (int16_t)(
            (CellLayerView_get(&layers->pres, n) & 0x78) - centre_alt);
        if (alt_diff == 0)
            s->nabes_same_alt |= bit;
        else if (alt_diff == -8)
            s->nabes_lower_alt |= bit;
        else if (alt_diff == 8)
            s->nabes_higher_alt |= bit;
        else
            s->nabes_cliff_alt |= bit;
        uint8_t trail = CellLayerView_get(&layers->trail, n);
        if (trail & 0x20) {
            if ((trail & 0x1f) == (uint8_t)(species_index)) {
                if ((trail & 0x40) != s->sim_tick_my_trail_type)
                    s->nabes_my_trail |= bit;
            } else {
                s->nabes_other_trail |= bit;
            }
        }
    }
    s->nabes_not_cliff_alt = (uint8_t)(~s->nabes_cliff_alt);
}

static bool nabes_equal(const EngineLoopState *a,
                        const EngineLoopState *b) {
    return a->nabes_empty == b->nabes_empty &&
           a->nabes_no_animal == b->nabes_no_animal &&
           a->nabes_water == b->nabes_water &&
           a->nabes_edge == b->nabes_edge &&
           a->nabes_land == b->nabes_land &&
           a->nabes_food == b->nabes_food &&
           a->nabes_my_species == b->nabes_my_species &&
           a->nabes_other_species == b->nabes_other_species &&
           a->nabes_other_trail == b->nabes_other_trail &&
           a->nabes_my_trail == b->nabes_my_trail &&
           a->nabes_plant == b->nabes_plant &&
           a->nabes_seed == b->nabes_seed &&
           a->nabes_rock == b->nabes_rock &&
           a->nabes_mutagen == b->nabes_mutagen &&
           a->nabes_toxin == b->nabes_toxin &&
           a->nabes_same_alt == b->nabes_same_alt &&
           a->nabes_lower_alt == b->nabes_lower_alt &&
           a->nabes_higher_alt == b->nabes_higher_alt &&
           a->nabes_cliff_alt == b->nabes_cliff_alt &&
           a->nabes_fire == b->nabes_fire &&
           a->nabes_not_cliff_alt == b->nabes_not_cliff_alt;
}

static uint32_t g_lcg = 0x1234567u;
static uint8_t rnd8(void) {
    g_lcg = g_lcg * 1664525u + 1013904223u;
    return (uint8_t)(g_lcg >> 24);
}

static void test_neighborhood(void) {
    /* Geometries: normal, edge-heavy small, cols_m1 mismatch
     * (slow path), truncated layers (slow path). */
    static const struct {
        int cols, rows, cm1_delta, trunc;
    } geos[] = {{64, 32, 0, 0}, {8, 8, 0, 0},  {16, 4, 0, 0},
                {64, 32, 3, 0}, {64, 32, 0, 40}, {3, 3, 0, 0}};
    for (size_t gi = 0; gi < sizeof geos / sizeof geos[0]; ++gi) {
        int cols = geos[gi].cols, rows = geos[gi].rows;
        size_t n = (size_t)(cols * rows);
        uint8_t *buf[5];
        CellLayers layers;
        CellLayers_init(&layers);
        CellLayerView *views[5] = {&layers.pres, &layers.cell_lo,
                                   &layers.plant_cell,
                                   &layers.animal_cell, &layers.trail};
        for (int i = 0; i < 5; ++i) {
            buf[i] = (uint8_t *)malloc(n);
            for (size_t j = 0; j < n; ++j) buf[i][j] = rnd8();
            views[i]->p = buf[i];
            views[i]->n = geos[gi].trunc && i == 4
                              ? n - (size_t)geos[gi].trunc
                              : n;
        }
        for (int trial = 0; trial < 400; ++trial) {
            int x = rnd8() % cols;
            int y = rnd8() % rows;
            if (trial % 5 == 0) x = 0;
            if (trial % 7 == 0) y = rows - 1;
            int32_t cell = y * cols + x;
            EngineLoopState a, b;
            EngineLoopState_init(&a);
            EngineLoopState_init(&b);
            for (int k = 0; k < 2; ++k) {
                EngineLoopState *s = k ? &b : &a;
                s->cols = cols;
                s->cols_m1 = cols - 1 + geos[gi].cm1_delta;
                s->cols_p1 = cols + 1;
                s->rows_m1 = rows - 1;
                s->sim_tick_my_trail_type =
                    (trial & 1) ? 0x40 : 0;
            }
            int16_t sp = (int16_t)(rnd8() & 0x3f);
            get_animal_neighborhood(&a, cell, x, y, sp, &layers);
            nabes_ref(&b, cell, x, y, sp, &layers);
            CHECK(nabes_equal(&a, &b),
                  "nabes geo %zu trial %d cell %d", gi, trial,
                  (int)cell);
            if (g_failures > 5) break;
        }
        for (int i = 0; i < 5; ++i) free(buf[i]);
    }
}

static void test_choose_direction(void) {
    SimRng rng;
    SimRng_init(&rng);
    SimRng_set_qrand_seed(&rng, 42);
    /* Preferred in mask: returned, no RNG consumed. */
    uint32_t before = MsCrtRand_raw_seed(SimRng_crt(&rng));
    CHECK(choose_nabes_direction(0x08, 3, &rng) == 3, "pref hit");
    CHECK(MsCrtRand_raw_seed(SimRng_crt(&rng)) == before,
          "pref hit consumes no RNG");
    /* Preferred >= 8 never hits (uint8 truncation in original). */
    for (int pref = 8; pref < 256; pref += 37) {
        int d = choose_nabes_direction(0xff, (uint8_t)pref, &rng);
        CHECK(d >= 0 && d < 8, "pref %d dir %d", pref, d);
    }
    CHECK(choose_nabes_direction(0, 0, &rng) == -1, "empty mask");
    /* Deterministic sequence for a fixed seed/mask. */
    SimRng_set_qrand_seed(&rng, 7);
    uint32_t seq = 0;
    for (int i = 0; i < 16; ++i)
        seq = seq * 8u +
              (uint32_t)choose_nabes_direction(0x55, 8, &rng);
    SimRng_set_qrand_seed(&rng, 7);
    uint32_t seq2 = 0;
    for (int i = 0; i < 16; ++i)
        seq2 = seq2 * 8u +
               (uint32_t)choose_nabes_direction(0x55, 8, &rng);
    CHECK(seq == seq2, "direction sequence deterministic");
}

/* ---- animal member encode: inner+0x16 BE i32 --------------- */
static void test_encode_animal_i32(void) {
    static const int32_t costs[] = {0, 10, 646, -5, 0x12345678,
                                    -0x1234567};
    for (size_t i = 0; i < sizeof costs / sizeof costs[0]; ++i) {
        uint8_t member[38] = {0};
        uint8_t inner[58] = {0};
        uint32_t v = (uint32_t)costs[i];
        inner[0x16] = (uint8_t)v;
        inner[0x17] = (uint8_t)(v >> 8);
        inner[0x18] = (uint8_t)(v >> 16);
        inner[0x19] = (uint8_t)(v >> 24);
        MemberRecord rec;
        MemberRecord_init(&rec);
        encode_animal_member_record(2, member, inner, NULL, NULL,
                                    false, &rec);
        CHECK(rec.raw.size == 88, "animal record size %zu",
              rec.raw.size);
        uint32_t file_v = ((uint32_t)rec.raw.data[80] << 24) |
                          ((uint32_t)rec.raw.data[81] << 16) |
                          ((uint32_t)rec.raw.data[82] << 8) |
                          (uint32_t)rec.raw.data[83];
        CHECK(file_v == v,
              "inner+0x16 file BE i32: got 0x%08x want 0x%08x",
              file_v, v);
        MemberRecord_free(&rec);
    }
}

/* ---- palette tables near-inverse ---------------------------- */
static void test_palette_tables(void) {
    static const uint8_t load_t[16] = {13, 11, 9, 1, 13, 5, 4, 12,
                                       10, 2, 3, 6, 8, 7, 7, 0};
    static const uint8_t save_t[16] = {15, 3, 9, 10, 6, 5, 11, 13,
                                       12, 2, 8, 1, 7, 0, 7, 12};
    for (int x = 0; x < 16; ++x) {
        int round = save_t[load_t[x]];
        if (x == 4)
            CHECK(round == 0, "palette 4 -> 0 (lossy)");
        else if (x == 14)
            CHECK(round == 13, "palette 14 -> 13 (lossy)");
        else
            CHECK(round == x, "palette %d round-trips", x);
    }
}

/* ---- panel layout (synthetic window) ------------------------ */
static void test_panel_layout(void) {
    WingalfWindows wins;
    WingalfWindows_init(&wins);
    WindowDef def;
    WindowDef_init(&def);
    def.index = 12; /* BioLab */
    /* Two objects: title at y=-18, body below; bbox
     * (0,-18)-(379,171) = 380x190, as disc BioLab. */
    for (int i = 0; i < 2; ++i) {
        ObjectDef o;
        ObjectDef_init(&o);
        o.index = i;
        o.rect_resolved = true;
        if (i == 0) {
            o.client_rect[0] = 0; o.client_rect[1] = -18;
            o.client_rect[2] = 379; o.client_rect[3] = -1;
        } else {
            o.client_rect[0] = 0; o.client_rect[1] = 0;
            o.client_rect[2] = 379; o.client_rect[3] = 171;
        }
        SL_VEC_PUSH(def.objects, o);
    }
    SL_VEC_PUSH(wins.windows, def);

    SimState sim;
    SimState_init(&sim);
    MainLoop loop;
    MainLoop_init(&loop, &sim, NULL, NULL);
    MainLoop_set_panel_windows(&loop, &wins);
    MainLoop_open_panel(&loop, MainPanel_BioLab);
    int ox = -1, oy = -1;
    MainLoop_panel_layout_origin(&loop, 512, 256, &ox, &oy);
    /* (512-380)/2-0 = 66; (256-190)/2-(-18) = 51. */
    CHECK(ox == 66 && oy == 51, "biolab centred origin %d,%d", ox,
          oy);
    MainLoop_panel_layout_origin(&loop, 1024, 768, &ox, &oy);
    CHECK(ox == 322 && oy == 307, "biolab 1024 origin %d,%d", ox,
          oy);
    /* Explicit origin wins. */
    MainLoop_set_panel_origin(&loop, 5, 6);
    MainLoop_panel_layout_origin(&loop, 512, 256, &ox, &oy);
    CHECK(ox == 5 && oy == 6, "explicit origin %d,%d", ox, oy);
    MainLoop_free(&loop);
    WingalfWindows_free(&wins);
}

/* ---- disc: save round-trip + palette + panel origins -------- */
static bool join_path(char *dst, size_t cap, const char *dir,
                      const char *leaf) {
    int n = snprintf(dst, cap, "%s/%s", dir, leaf);
    return n > 0 && (size_t)n < cap;
}

static void test_disc_world(const char *disc, const char *name,
                            int ticks) {
    char path[1024];
    if (!join_path(path, sizeof path, disc, name)) return;
    World w;
    World_init(&w);
    SlString err;
    sl_string_init(&err);
    LoadOptions opts;
    LoadOptions_init(&opts);
    if (!load_world(path, &w, &err, &opts)) {
        CHECK(0, "load %s: %s", name, sl_string_cstr(&err));
        goto done;
    }
    if (ticks > 0) World_run_ticks(&w, ticks);
    {
        SlBytes a, b;
        sl_bytes_init(&a);
        sl_bytes_init(&b);
        LifSaveOptions sopts;
        LifSaveOptions_init(&sopts);
        CHECK(World_save_lif(&w, &a, &sopts, &err),
              "save %s: %s", name, sl_string_cstr(&err));
        World w2;
        World_init(&w2);
        CHECK(load_world_from_lif_bytes(&a, &w2, &err, &opts),
              "reload %s: %s", name, sl_string_cstr(&err));
        CHECK(World_save_lif(&w2, &b, &sopts, &err),
              "re-save %s: %s", name, sl_string_cstr(&err));
        size_t diff = 0;
        size_t n = a.size < b.size ? a.size : b.size;
        for (size_t i = 0; i < n; ++i)
            if (a.data[i] != b.data[i]) ++diff;
        CHECK(a.size == b.size && diff == 0,
              "%s save->reload->save identical (%zu vs %zu, %zu "
              "diff bytes)",
              name, a.size, b.size, diff);
        /* Reloaded world ticks deterministically and matches a
         * second reload tick-for-tick (inner+0x16 no longer
         * half-swapped on reload). */
        World w3;
        World_init(&w3);
        if (load_world_from_lif_bytes(&a, &w3, &err, &opts)) {
            World_run_ticks(&w2, 64);
            World_run_ticks(&w3, 64);
            CHECK(World_checksum(&w2) == World_checksum(&w3),
                  "%s reload tick determinism", name);
            CHECK(World_animal_alive(&w2) ==
                      World_animal_alive(&w3),
                  "%s reload alive determinism", name);
        }
        World_free(&w3);
        World_free(&w2);
        LifSaveOptions_free(&sopts);
        sl_bytes_free(&a);
        sl_bytes_free(&b);
    }
done:
    LoadOptions_free(&opts);
    sl_string_free(&err);
    World_free(&w);
}

static void test_disc(const char *disc_arg) {
    /* Accept either disc root (work/disc) or SIMLIFE subdir,
     * matching the other disc tests. */
    char disc_buf[1024];
    const char *disc = disc_arg;
    {
        char probe_path[1024];
        if (join_path(probe_path, sizeof probe_path, disc_arg,
                      "GAMES/BREMSBIZ.LIF")) {
            FILE *probe = fopen(probe_path, "rb");
            if (probe) {
                fclose(probe);
            } else if (join_path(disc_buf, sizeof disc_buf, disc_arg,
                                 "SIMLIFE")) {
                disc = disc_buf;
            }
        }
    }
    /* BREMSBIZ 64t: checksum changed session 11 (proto colour
     * load-remap); framebuffer/alive unchanged. */
    char path[1024];
    if (join_path(path, sizeof path, disc, "GAMES/BREMSBIZ.LIF")) {
        World w;
        World_init(&w);
        SlString err;
        sl_string_init(&err);
        LoadOptions opts;
        LoadOptions_init(&opts);
        if (load_world(path, &w, &err, &opts)) {
            /* Proto colours are load-remapped record colours. */
            static const uint8_t load_t[16] = {
                13, 11, 9, 1, 13, 5, 4, 12, 10, 2, 3, 6, 8, 7, 7, 0};
            for (size_t i = 0; i < w.plant_records.size; ++i) {
                uint8_t rec_c = w.plant_records.data[i].raw.data[34];
                uint8_t proto_c =
                    w.leaf_protos.data[i].bytes[0x3ea];
                CHECK(proto_c == load_t[rec_c & 0x0f],
                      "plant %zu proto colour remap", i);
            }
            for (size_t i = 0; i < w.animal_records.size; ++i) {
                uint8_t rec_c = w.animal_records.data[i].raw.data[34];
                uint8_t proto_c =
                    w.zoo_protos.data[i].bytes[0x3ea];
                CHECK(proto_c == load_t[rec_c & 0x0f],
                      "animal %zu proto colour remap", i);
            }
            World_run_ticks(&w, 64);
            CHECK(World_plant_alive(&w) == 587 &&
                      World_animal_alive(&w) == 38,
                  "BREMSBIZ alive 587/38 got %zu/%zu",
                  World_plant_alive(&w), World_animal_alive(&w));
            CHECK(World_checksum(&w) == 0x81bc66b03e2a054dull /* sweep 2: loaded next-ID = count */,
                  "BREMSBIZ 64t checksum 0x%016llx",
                  (unsigned long long)World_checksum(&w));
        } else {
            CHECK(0, "load BREMSBIZ: %s", sl_string_cstr(&err));
        }
        LoadOptions_free(&opts);
        sl_string_free(&err);
        World_free(&w);
    }
    test_disc_world(disc, "GAMES/BREMSBIZ.LIF", 64);
    test_disc_world(disc, "GAMES/SOCIALLE.LIF", 64);
    test_disc_world(disc, "GAMES/ECONOMIC.LIF", 0);

    /* Panel origins from real WINGALF geometry at 512x256. */
    char dat[1024], ndx[1024];
    if (join_path(dat, sizeof dat, disc, "WINGALF.DAT") &&
        join_path(ndx, sizeof ndx, disc, "WINGALF.NDX")) {
        SlBytes dat_b, ndx_b;
        sl_bytes_init(&dat_b);
        sl_bytes_init(&ndx_b);
        if (sl_read_file(dat, &dat_b) && sl_read_file(ndx, &ndx_b)) {
            WingalfWindows wins;
            WingalfWindows_init(&wins);
            SlString err;
            sl_string_init(&err);
            SlConstByteSpan ds = {dat_b.data, dat_b.size};
            SlConstByteSpan ns = {ndx_b.data, ndx_b.size};
            CHECK(parse_wingalf_windows(ds, ns, &wins, &err),
                  "parse wingalf: %s", sl_string_cstr(&err));
            recalc_windows(&wins, false);
            CHECK(wins.windows.size == 56 &&
                      WingalfWindows_object_count(&wins) == 1254,
                  "56 windows / 1254 objects got %zu/%zu",
                  wins.windows.size,
                  WingalfWindows_object_count(&wins));
            SimState sim;
            SimState_init(&sim);
            MainLoop loop;
            MainLoop_init(&loop, &sim, NULL, NULL);
            MainLoop_set_panel_windows(&loop, &wins);
            static const struct {
                MainPanel panel;
                int ox, oy;
            } expect[] = {
                {MainPanel_BioLab, 66, 51},
                {MainPanel_SpeciesLab, 17, -19},
                {MainPanel_ClimateLab, 33, 38},
                {MainPanel_CensusGraph, 91, -11},
                {MainPanel_CensusDiversity, 116, 16},
            };
            for (size_t i = 0;
                 i < sizeof expect / sizeof expect[0]; ++i) {
                MainLoop_open_panel(&loop, expect[i].panel);
                int ox, oy;
                MainLoop_panel_layout_origin(&loop, 512, 256, &ox,
                                             &oy);
                printf("panel %s origin %d,%d at 512x256\n",
                       MainPanel_name(expect[i].panel), ox, oy);
                CHECK(ox == expect[i].ox && oy == expect[i].oy,
                      "panel %s origin %d,%d want %d,%d",
                      MainPanel_name(expect[i].panel), ox, oy,
                      expect[i].ox, expect[i].oy);
            }
            MainLoop_free(&loop);
            sl_string_free(&err);
            WingalfWindows_free(&wins);
        }
        sl_bytes_free(&dat_b);
        sl_bytes_free(&ndx_b);
    }
}

int main(int argc, char **argv) {
    test_neighborhood();
    test_choose_direction();
    test_encode_animal_i32();
    test_palette_tables();
    test_panel_layout();
    if (argc > 1) test_disc(argv[1]);
    printf("session11_expansion_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
