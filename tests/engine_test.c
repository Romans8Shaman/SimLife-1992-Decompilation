// Session 3 slice C tests: engine seasonal/climate helpers and the
// SIMONE/SIMTWO lifts.  Self-contained main(); build with
//   g++ -std=c++20 -Wall -Wextra tests/engine_test.cpp src/engine.cpp
//       src/sim_one.cpp src/sim_two.cpp src/rng.cpp -o /tmp/engine_test
// Expected values are hand-computed from the disassembly formulas
// documented in the headers (static verification only; no oracle).

#include <ctype.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/engine.h"
#include "../src/lifemap.h"
#include "../src/sim_one.h"
#include "../src/sim_two.h"


static int checks = 0;
static int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        ++checks;                                                       \
        if (!(cond)) {                                                  \
            ++failures;                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                               \
    } while (0)
#define CHECK_EQ(a, b)                                                  \
    do {                                                                \
        ++checks;                                                       \
        long long va_ = (long long)(a);                      \
        long long vb_ = (long long)(b);                      \
        if (va_ != vb_) {                                               \
            ++failures;                                                 \
            printf("FAIL %s:%d: %s=%lld != %s=%lld\n", __FILE__,   \
                        __LINE__, #a, va_, #b, vb_);                    \
        }                                                               \
    } while (0)


typedef struct { int *calls; } MutateCtx;
static bool mutate_percent_cb(void *ctx, int32_t t) {
    int *calls = ((MutateCtx *)ctx)->calls;
    ++*calls;
    CHECK_EQ(t, 12);
    return *calls % 2 == 0;
}
typedef struct { int16_t *data; size_t size, cap; } TestI16Vec;
typedef struct { int *data; size_t size, cap; } TestIntVec;
typedef struct {
    TestI16Vec *songs;
    TestI16Vec *dialogs;
    TestI16Vec *codes;
    TestIntVec *news;
} DisasterCtx;
static void disaster_song_cb(void *ctx, int16_t x, int16_t y) {
    DisasterCtx *c = (DisasterCtx *)ctx;
    SL_VEC_PUSH(*c->songs, x); SL_VEC_PUSH(*c->songs, y);
}
static void disaster_dialog_cb(void *ctx, int16_t x) {
    SL_VEC_PUSH(*((DisasterCtx *)ctx)->dialogs, x);
}
static void disaster_history_cb(void *ctx, int16_t x, int16_t y, int16_t z) {
    DisasterCtx *c = (DisasterCtx *)ctx;
    SL_VEC_PUSH(*c->codes, x); SL_VEC_PUSH(*c->codes, y);
    SL_VEC_PUSH(*c->codes, z);
}
static void disaster_over_cb(void *ctx, int n, int16_t code) {
    DisasterCtx *c = (DisasterCtx *)ctx;
    SL_VEC_PUSH(*c->news, n); SL_VEC_PUSH(*c->news, code);
}
typedef struct { int *frame_calls; bool check_first; } FrameCtx;
static void frame_dirty_cb(void *ctx, const int16_t (*w)[4]) {
    FrameCtx *c = (FrameCtx *)ctx;
    ++*c->frame_calls;
    if (c->check_first) CHECK_EQ((*w)[0], 1);
}
typedef struct { const uint8_t *match; const uint8_t *inner; } InnerOfCtx;
static const uint8_t *inner_of_cb(void *ctx, const uint8_t *m) {
    InnerOfCtx *c = (InnerOfCtx *)ctx;
    return m == c->match ? c->inner : NULL;
}

static void test_sine_and_seasonal(void) {
    CHECK_EQ(lookup_sine(0), 0);
    CHECK_EQ(lookup_sine(0x6487f), 65536);    // pi/2
    CHECK_EQ(lookup_sine(0xc90fe), 0);        // pi
    CHECK_EQ(lookup_sine(0x12d17d), -65504);  // 3pi/2 (index 149)
    CHECK_EQ(lookup_sine(0x1921fb), -2059);   // 2pi -> index 199
    CHECK_EQ(lookup_sine(-0x6487f), -65504);  // wraps once
    CHECK_EQ(lookup_sine(0x1921fb + 0x6487f), 65536);
    CHECK_EQ(lookup_sine(3 * 0x1921fb), 0);   // still out of range
    // Table spot values via quadrant mapping.
    CHECK_EQ(lookup_sine(0x6487f / 2), 44862);  // ~pi/4, index 24

    CHECK_EQ(seasonal_angle(0x40, 0, 15), 0);
    CHECK_EQ(seasonal_angle(0x00, 0, 15), 0x6487f);
    CHECK_EQ(seasonal_angle(0x80, 0, 15), -0x6487f);
    CHECK_EQ(seasonal_angle(0xc0, 0, 15), 0xc90fe);
    CHECK_EQ(seasonal_angle(0x40, 15, 15), 0x1921fb);
    CHECK_EQ(seasonal_angle(0x40, 5, 0), 0);  // guarded divide-by-zero

    CHECK_EQ(get_percent_daylight(0x00, 0, 0, 15), 64);   // var 0
    CHECK_EQ(get_percent_daylight(0x00, 32, 0, 15), 56);
    CHECK_EQ(get_percent_daylight(0x40, 32, 0, 15), 64);
    CHECK_EQ(get_percent_daylight(0x40, 32, 8, 15), 65);
    CHECK_EQ(get_percent_daylight(0x80, 64, 4, 15), 63);
    CHECK_EQ(get_percent_daylight(0x00, 255, 7, 31), 54);

    CHECK_EQ(get_rain_temp_factor(0, 0x00, 0, 15), 0);
    CHECK_EQ(get_rain_temp_factor(255, 0x00, 0, 15), -32);
    CHECK_EQ(get_rain_temp_factor(32, 0x40, 8, 15), 0);

    SimState s; SimState_init(&s);
    s.gYearDayLenPeak = 0;
    s.gYearDayLenVar = 32;
    s.gDay = 0;
    s.gDaysPerYearM1 = 15;
    CHECK_EQ(get_percent_daylight_state(&s), 56);
    CHECK_EQ(get_rain_temp_factor_state(&s, 255, 0), -32);
}

static void test_climate_trail_krill_clear(void) {
    // 4 cols; row 0 even reads own pair, row 1 odd reads row 0 pair.
    uint8_t cell_lo[16] = {0};
    cell_lo[0] = 0x10;  // moist bits 2
    cell_lo[1] = 0x38;  // temp bits 7
    cell_lo[4] = 0x00;
    cell_lo[5] = 0x08;  // temp bits 1
    CellClimate c = compute_cell_climate(cell_lo, 16, 0, 0, 4, 0, 0);
    CHECK_EQ(c.temp, 7);
    CHECK_EQ(c.moist, 2);
    c = compute_cell_climate(cell_lo, 16, 4, 1, 4, -3, 1);
    CHECK_EQ(c.temp, 4);   // row-0 pair, 7-3
    CHECK_EQ(c.moist, 3);  // 2+1
    c = compute_cell_climate(cell_lo, 16, 5, 1, 4, 10, -10);
    CHECK_EQ(c.temp, 7);   // clamped
    CHECK_EQ(c.moist, 0);  // clamped

    SimRng rng; SimRng_init(&rng);
    SimRng_set_qrand_seed(&rng, 1);
    uint8_t trail = 0, lo = 0x10;
    CHECK(!trail_decay_step(&trail, &lo, 0x04, &rng));  // no RNG consumed
    trail = 9;
    // QRandom seed 1 first value: rand 41, bit2 set -> negative, &3 = 1.
    CHECK(!trail_decay_step(&trail, &lo, 0x04, &rng));
    CHECK_EQ(trail, 9);
    bool cleared = false;
    for (int i = 0; i < 64 && !cleared; ++i)
        cleared = trail_decay_step(&trail, &lo, 0x04, &rng);
    CHECK(cleared);
    CHECK_EQ(trail, 0);
    CHECK(lo & 0x04);

    // Krill: cell 5 (cols 4), above = 1, above-left = 0.
    uint8_t k[16] = {0};
    k[0] = 0x38;        // moisture bits source
    k[1] = 0x00;        // temp bits 0
    k[5] = 0x40;        // water bit, moisture 0
    // target = 0x38 + 0 - 0x20 (water, temp 0) = 0x18; step up by 8.
    CHECK(sun_krill_step(k, 16, 5, 4, 0, 0));
    CHECK_EQ(k[5] & 0x38, 0x08);
    CHECK(sun_krill_step(k, 16, 5, 4, 0, 0));
    CHECK_EQ(k[5] & 0x38, 0x10);
    CHECK(sun_krill_step(k, 16, 5, 4, 0, 0));
    CHECK_EQ(k[5] & 0x38, 0x18);
    CHECK(!sun_krill_step(k, 16, 5, 4, 0, 0));  // at target
    // Dry cell, temp bits 0x10: adjust 0x10, target 0x38-0x10=0x28.
    k[1] = 0x10;
    k[5] = 0x38;
    CHECK(sun_krill_step(k, 16, 5, 4, 0, 0));
    CHECK_EQ(k[5] & 0x38, 0x28);  // drops straight to target

    uint8_t bits[16];
    memset(bits, 0xff, sizeof bits);
    clear_cell_lo_bits(bits, 16, 14);  // only first 12 bytes
    CHECK_EQ(bits[0], 0xfc);
    CHECK_EQ(bits[11], 0xfc);
    CHECK_EQ(bits[12], 0xff);
    CHECK_EQ(next_species_index(31), 0);
    CHECK_EQ(next_species_index(5), 6);
}

static void test_sim_one(void) {
    uint8_t rec[0x40] = {0};
    rec[0x26] = 4;
    CHECK_EQ(get_gestation_time_gene_val(rec), 10);
    CHECK_EQ(get_height_gene_val(rec), 1);
    rec[0x1f] = 9;
    CHECK_EQ(get_height_gene_val(rec), 9);
    rec[0x23] = 0x32;
    CHECK_EQ(get_female_pct_gene_val(rec), 3);
    CHECK_EQ(get_num_children_gene_val(rec), 4);
    CHECK_EQ(get_num_children_gene_val(NULL), 0);
    rec[0x27] = 0x21;
    CHECK_EQ(get_gest_size_pct_gene_val(rec), 8);
    uint8_t inner[0x40] = {0};
    inner[0x28] = 0xfe;
    CHECK_EQ(get_gender_gene_val(inner), 2);
    CHECK_EQ(get_gender_gene_val(NULL), 0);

    rec[0x16] = 7;
    rec[0x21] = 0xff;
    int32_t a = 0, b = 0, c = 0;
    get_plant_age_params(rec, &a, &b);
    CHECK_EQ(a, 7);
    CHECK_EQ(b, 0xff);  // no +1 at 0xff
    rec[0x21] = 10;
    inner[0x29] = 128;
    get_animal_age_params(rec, inner, 2, &a, &b, &c);
    CHECK_EQ(a, 56);   // base 40, *14/10
    CHECK_EQ(b, 20);   // 128*40>>8
    CHECK_EQ(c, 40);
    rec[0x23] = 0x0c;
    get_animal_age_params(rec, inner, 2, &a, &b, &c);
    CHECK_EQ(c, 56);  // immortal bits: old age = out_a
    rec[0x21] = 0;
    rec[0x23] = 0;
    get_animal_age_params(rec, inner, 2, &a, &b, &c);
    CHECK_EQ(c, 8);  // base (1<<2)+4

    // Real height/weight shift table.
    memset(rec, 0, sizeof rec);
    rec[0x14] = 0x00; rec[0x15] = 0x40;  // size 0x4000
    rec[0x0e] = 0x10; rec[0x0f] = 0x00;  // weight 16
    CHECK_EQ(get_the_real_height(rec, true), 0x80);
    CHECK_EQ(get_the_real_weight(rec, true), 8);
    rec[0x22] = 0x00;
    CHECK_EQ(get_the_real_height(rec, false), 0x400);
    CHECK_EQ(get_the_real_weight(rec, false), 16 << 6);
    rec[0x22] = 0x10;
    CHECK_EQ(get_the_real_height(rec, false), 0x100);
    CHECK_EQ(get_the_real_weight(rec, false), 16 << 2);
    rec[0x22] = 0x20;
    CHECK_EQ(get_the_real_height(rec, false), 0x200);
    CHECK_EQ(get_the_real_weight(rec, false), 16 << 4);
    rec[0x08] = 0x10;
    CHECK_EQ(get_the_real_weight(rec, false), 16);

    memset(inner, 0, sizeof inner);
    inner[0x1f] = 10; inner[0x2a] = 5; inner[0x28] = 0x84;
    rec[0x22] = 3;
    CHECK_EQ(get_baseline_root(rec, inner), (18 << 2) + 600 + 600);

    int16_t lo = 0, hi = 0;
    set_action_danger_limits(16, 16, 16, &lo, &hi);
    CHECK_EQ(hi, 256);
    CHECK_EQ(lo, 16);
    set_action_danger_limits(0, 5, 5, &lo, &hi);
    CHECK_EQ(hi, 1);  // equal zeros nudge hi up
    CHECK_EQ(lo, 0);

    // Genome copy/dist.
    uint8_t src[0x40] = {0}, dst[0x40] = {0};
    uint8_t src_in[0x40] = {0}, dst_in[0x40] = {0};
    for (int i = 0; i < 10; ++i) src[0x1c + i] = (uint8_t)(i);
    for (int i = 0; i < 24; ++i) src_in[0x1e + i] = (uint8_t)(0x80 + i);
    copy_orgot_genome(dst, src, dst_in, src_in);
    CHECK_EQ(dst[0x1c], 1);  // 0 raised to 1
    CHECK_EQ(dst[0x1d], 1);
    CHECK_EQ(dst_in[0x1e], 0x80);
    uint8_t genes[40] = {0};
    copy_to_genes_only_struct(src, src_in, genes);
    CHECK_EQ(genes[0], 0);
    CHECK_EQ(genes[10], 0x80);
    CHECK_EQ(get_genome_dist(src, src_in, genes), 0);
    genes[0] ^= 0x07;
    genes[20] ^= 0x01;  // inner 0x28 pair
    CHECK_EQ(get_genome_dist(src, src_in, genes), 4);
    CHECK_EQ(get_genome_dist(src, NULL, genes), 3);
    CHECK_EQ(get_genome_dist2(src, src_in, dst, dst_in), 1);  // dst[0x1c]
    CHECK_EQ(get_genome_dist2(src, NULL, dst, dst_in), 1);

    // Mutate char gene with a deterministic hook.
    uint8_t gene = 0;
    int calls = 0;
    MutateCtx mutate_ctx; mutate_ctx.calls = &calls;
    Get24BitPercentFn mutate_fn;
    mutate_fn.fn = mutate_percent_cb; mutate_fn.ctx = &mutate_ctx;
    mutate_char_gene(&gene, 2, 3, 1, &mutate_fn);
    CHECK_EQ(gene, 0xaa);
    CHECK_EQ(calls, 8);

    // Disaster start/end + hooks.
    DisasterState ds; DisasterState_init(&ds);
    DisasterHooks hooks; DisasterHooks_init(&hooks);
    TestI16Vec songs = {0};
    TestI16Vec dialogs = {0};
    TestI16Vec codes = {0};
    TestIntVec news = {0};
    DisasterCtx disaster_ctx;
    disaster_ctx.songs = &songs; disaster_ctx.dialogs = &dialogs;
    disaster_ctx.codes = &codes; disaster_ctx.news = &news;
    hooks.begin_song.fn = disaster_song_cb;
    hooks.begin_song.ctx = &disaster_ctx;
    hooks.show_disaster_dialog.fn = disaster_dialog_cb;
    hooks.show_disaster_dialog.ctx = &disaster_ctx;
    hooks.record_history.fn = disaster_history_cb;
    hooks.record_history.ctx = &disaster_ctx;
    hooks.disaster_over.fn = disaster_over_cb;
    hooks.disaster_over.ctx = &disaster_ctx;
    start_heat_wave(&ds, &hooks);
    CHECK_EQ(ds.year_temp_factor, 8);
    CHECK_EQ(ds.shifted_temp_factor, 1);
    CHECK_EQ(dialogs.data[0], 0x1f44);
    CHECK_EQ(codes.data[2], 7);
    ds.auto_heat = 1; ds.heat_in_progress = 1;
    end_heat_wave(&ds, &hooks);
    CHECK_EQ(ds.year_temp_factor, 0);
    CHECK_EQ(ds.auto_heat, 0);
    CHECK_EQ(news.data[0], 5);
    CHECK_EQ(news.data[1], 8);
    start_cold_wave(&ds, &hooks);
    CHECK_EQ(ds.year_temp_factor, -8);
    end_cold_wave(&ds, &hooks);
    CHECK_EQ(ds.year_temp_factor, 0);
    end_of_flood(&ds, &hooks);
    CHECK_EQ(ds.ending_flood, 1);
    end_of_drought(&ds, &hooks);
    CHECK_EQ(ds.year_rain_factor, 8);
    CHECK_EQ(ds.shifted_rain_factor, 1);

    uint8_t pres[8] = {1, 2, 3, 4, 5, 0, 0, 0};
    ds.fire_in_progress = 1;
    check_if_fire_out(&ds, &hooks, pres, 8, 8);
    CHECK_EQ(ds.fire_in_progress, 0);
    pres[3] = 6;
    ds.fire_in_progress = 1;
    check_if_fire_out(&ds, &hooks, pres, 8, 8);
    CHECK_EQ(ds.fire_in_progress, 1);

    uint8_t cell_lo[8] = {0x80, 0x40, 0xc0, 0, 0x80, 0, 0, 0x40};
    CHECK_EQ(get_num_river_bed_cells(cell_lo, 8, 8), 3);
    CHECK_EQ(get_num_water_cells(cell_lo, 8, 8), 3);
    CHECK_EQ(get_num_water_cells(cell_lo, 8, 2), 1);

    // Random species G: deterministic with fixed seed, range check.
    SimRng rng; SimRng_init(&rng);
    SimRng_set_qrand_seed(&rng, 42);
    ds.num_animal_species = 5;
    ds.num_plant_species = 7;
    for (int i = 0; i < 200; ++i) {
        int16_t g = get_random_species_g(&ds, &rng);
        CHECK(g >= 0 && g <= 0x7f);
        int16_t idx = g & 0x1f;
        if (g & 0x20) CHECK(idx <= 5); else CHECK(idx <= 7);
    }

    // Touch-up: no inner.
    memset(rec, 0, sizeof rec);
    rec[0x22] = 0xff;
    SimRng_set_qrand_seed(&rng, 1);
    touch_up_mutant_genes(rec, NULL, &ds, &rng);
    CHECK_EQ(rec[0x22] & 0xcf, 0xcf);
    // With inner, filter/carnivore off clears bits 3 and 7.
    memset(inner, 0, sizeof inner);
    inner[0x28] = 0xff;
    ds.create_filter = 0; ds.create_carnivore = 0; ds.create_immortal = 1;
    touch_up_mutant_genes(rec, inner, &ds, &rng);
    CHECK_EQ(inner[0x28], 0x77);
    SL_VEC_FREE(songs); SL_VEC_FREE(dialogs);
    SL_VEC_FREE(codes); SL_VEC_FREE(news);
}

static void test_sim_two(void) {
    uint8_t rec[0x400] = {0}, pollen[16] = {0};
    for (int i = 0; i < 10; ++i) rec[0x1c + i] = (uint8_t)(i + 1);
    copy_to_pollen(rec, pollen);
    CHECK_EQ(pollen[9], 10);
    memset(rec, 0, sizeof rec);
    copy_from_pollen(pollen, rec);
    CHECK_EQ(rec[0x25], 10);

    memset(rec, 0xff, sizeof rec);
    clear_pred_data(rec);
    CHECK_EQ(rec[0x146], 0);
    CHECK_EQ(rec[0xc6], 0);
    CHECK_EQ(rec[0x148], 0xff);
    clear_pop_data(rec);
    CHECK_EQ(rec[0x3e0], 0);
    CHECK_EQ(rec[0x188 + 99], 0);
    CHECK_EQ(rec[0x37c + 99], 0);

    SimTwoState st; SimTwoState_init(&st);
    uint8_t a[16] = {0}, b[16] = {0};
    a[8] = 2;
    spread_std(&st, a, b);
    CHECK_EQ(b[8], 0);  // not in progress
    st.std_in_progress = 1;
    spread_std(&st, a, b);
    CHECK_EQ(b[8], 2);

    SpeciesArray zoo = {0}, leaf = {0};
    uint8_t z0[8] = {0}, l0[8] = {0};
    zoo[3] = z0; leaf[3] = l0;
    CHECK(get_species(1, 3, (const SpeciesArray *)&zoo, (const SpeciesArray *)&leaf) == z0);
    CHECK(get_species(2, 3, (const SpeciesArray *)&zoo, (const SpeciesArray *)&leaf) == l0);
    CHECK(get_species(2, -1, (const SpeciesArray *)&zoo, (const SpeciesArray *)&leaf) == NULL);
    set_global_species(&st, 3, 2, (const SpeciesArray *)&zoo, (const SpeciesArray *)&leaf);
    CHECK_EQ(st.meat_leaf_select, 2);
    CHECK(st.dashboard_species == l0);

    uint8_t cell_lo[32] = {0};
    cell_lo[10] = 0x28;  // soil bits 5
    CHECK_EQ(get_soil_depth(cell_lo, 32, 11, 1, 4), 5);  // forced even
    CHECK_EQ(get_soil_depth(cell_lo, 32, 6, 0, 4), 5);   // +cols

    int16_t x = 5, y = 5;
    get_water_xy(1, &x, &y, 0);
    CHECK_EQ(x, 4); CHECK_EQ(y, 4);
    get_water_xy(16, &x, &y, 0);
    CHECK_EQ(x, 5); CHECK_EQ(y, 5);
    get_water_xy(8, &x, &y, 8);  // blocked
    CHECK_EQ(x, 5);
    get_water_xy(3, &x, &y, 0);  // not a direction bit
    CHECK_EQ(x, 5); CHECK_EQ(y, 5);

    int32_t ox = 0, oy = 0;
    int16_t sx = 0, sy = 0;
    get_line_lengths(10, 10, 4, 13, &ox, &sx, &oy, &sy);
    CHECK_EQ(ox, 6); CHECK_EQ(sx, -1);
    CHECK_EQ(oy, 3); CHECK_EQ(sy, 1);
    get_line_lengths(1, 1, 1, 1, &ox, &sx, &oy, &sy);
    CHECK_EQ(sx, 1); CHECK_EQ(sy, 1);

    st.has_water = 0;
    cell_lo[7] = 0x80;
    set_alt_vectors(&st, cell_lo, 32, 1, 2, 3, 0x10, 7);
    CHECK_EQ(st.has_water, 0x10);
    set_alt_vectors(&st, cell_lo, 32, 5, 3, 3, 0x20, 8);
    CHECK_EQ(st.lower_any, 0x20);  // 3 < 5
    CHECK_EQ(st.lower_one, 0x20);  // 3 == v2
    CHECK_EQ(st.same_hi, 0);

    st.day_of_season = 9;
    change_season(&st, 0, 4, 8, 12);
    CHECK_EQ(st.the_season, 0x80);
    CHECK_EQ(st.day_of_season, 0);
    change_season(&st, 4, 4, 8, 12);
    CHECK_EQ(st.the_season, 0xc0);
    change_season(&st, 8, 4, 8, 12);
    CHECK_EQ(st.the_season, 0);
    change_season(&st, 12, 4, 8, 12);
    CHECK_EQ(st.the_season, 0x40);
    st.day_of_season = 3;
    change_season(&st, 5, 4, 8, 12);
    CHECK_EQ(st.day_of_season, 3);  // no match, untouched

    uint8_t trail[8];
    memset(trail, 7, sizeof trail);
    st.map_trail_on = 1;
    erase_all_trails(&st, trail, 8, 5);
    CHECK_EQ(trail[4], 0);
    CHECK_EQ(trail[5], 7);
    CHECK_EQ(st.draw_all_map_cells, 1);

    // Flower / dont-flower.
    uint8_t plant_cell[16] = {0}, lo[16] = {0};
    plant_cell[3] = 0x85;
    int frame_calls = 0;
    {
        static const int16_t frame_words[4] = {1, 2, 3, 4};
        FrameCtx frame_ctx; frame_ctx.frame_calls = &frame_calls;
        frame_ctx.check_first = true;
        FrameDirtyFn frame_fn;
        frame_fn.fn = frame_dirty_cb; frame_fn.ctx = &frame_ctx;
        flower_plant(&st, 3, plant_cell, 16, lo, 16, &frame_words,
                     &frame_fn);
    }
    CHECK_EQ(plant_cell[3], 0xc5);
    CHECK_EQ(st.sim_tick_plant_stage, 0x40);
    CHECK_EQ(lo[3], 4);
    uint8_t plant[16] = {0};
    plant[8] = 0x04;
    {
        static const int16_t frame_words[4] = {0, 0, 0, 0};
        FrameCtx frame_ctx; frame_ctx.frame_calls = &frame_calls;
        frame_ctx.check_first = false;
        FrameDirtyFn frame_fn;
        frame_fn.fn = frame_dirty_cb; frame_fn.ctx = &frame_ctx;
        dont_flower_plant(&st, 3, plant, plant_cell, 16, lo, 16,
                          &frame_words, &frame_fn);
    }
    CHECK_EQ(plant[8], 0x08);  // bit2 -> bit3, bits1-2 cleared
    CHECK_EQ(plant_cell[3], 0xe5);
    CHECK_EQ(frame_calls, 2);

    // Member lookup.
    struct { uint8_t *data; size_t size, cap; } members = {0}; SL_VEC_RESIZE(members, 3 * 0x26);
    members.data[0 * 0x26 + 8] = 0;
    members.data[1 * 0x26 + 8] = 1;
    members.data[2 * 0x26 + 8] = 1;
    int32_t id = 12345;
    memcpy(&members.data[2 * 0x26 + 4], &id, 4);
    MemberListNode node; MemberListNode_init(&node);
    node.count = 3;
    node.members = members.data;
    CHECK(find_the_orgot(&node, 0, 1) == members.data + 0x26);
    CHECK(find_the_orgot(&node, 2, 1) == members.data + 2 * 0x26);
    CHECK(find_the_orgot(&node, 0, 0) == members.data);
    SpeciesListArray zoo_lists = {0}, leaf_lists = {0};
    zoo_lists[1] = &node;
    st.meat_leaf_select = 1;
    CHECK(find_orgot_num_species(1, 12345, &st, (const SpeciesListArray *)&zoo_lists, (const SpeciesListArray *)&leaf_lists) ==
          members.data + 2 * 0x26);
    CHECK(find_orgot_num_species(1, 999, &st, (const SpeciesListArray *)&zoo_lists, (const SpeciesListArray *)&leaf_lists) ==
          NULL);
    uint8_t inner_rec[8] = {0};
    inner_rec[0] = 7; inner_rec[2] = 9;  // x=7, y=9
    InnerOfCtx inner_ctx;
    inner_ctx.match = members.data + 0x26;
    inner_ctx.inner = inner_rec;
    InnerOfFn inner_of;
    inner_of.fn = inner_of_cb; inner_of.ctx = &inner_ctx;
    CHECK(find_orgot_xy_species(7, 9, &node, &inner_of) ==
          members.data + 0x26);
    CHECK(find_orgot_xy_species(7, 10, &node, &inner_of) == NULL);

    // Place one orgot.
    uint8_t species_rec[16] = {0};
    SpeciesArray zoo2 = {0}, leaf2 = {0};
    leaf2[2] = species_rec;
    uint8_t pc[16] = {0}, ac[16] = {0}, lo2[16] = {0};
    lo2[5] = 0xff;
    place_one_orgot(5, 2, 2, pc, 16, ac, 16, lo2, 16, (const SpeciesArray *)&zoo2, (const SpeciesArray *)&leaf2);
    CHECK_EQ(pc[5], 0x82);
    CHECK_EQ(lo2[5], 0xfc | 4);
    int32_t pop = 0, cnt = 0;
    memcpy(&pop, species_rec + 4, 4);
    memcpy(&cnt, species_rec + 8, 4);
    CHECK_EQ(pop, 1);
    CHECK_EQ(cnt, 1);
    zoo2[1] = species_rec;
    place_one_orgot(6, 1, 1, pc, 16, ac, 16, lo2, 16, (const SpeciesArray *)&zoo2, (const SpeciesArray *)&leaf2);
    CHECK_EQ(ac[6], 0x81);
    memcpy(&pop, species_rec + 4, 4);
    memcpy(&cnt, species_rec + 8, 4);
    CHECK_EQ(pop, 2);
    CHECK_EQ(cnt, 1);  // animal path does not bump +8

    uint8_t ga[9] = {0xff, 0, 0, 0, 0, 0, 0, 0, 1};
    uint8_t gb[9] = {0};
    CHECK_EQ(get_plant_genome_dist(ga, gb), 18);

    // Point list cap/overwrite.
    struct { PointListPoint *data; size_t size, cap; } points = {0};
    SL_VEC_RESIZE(points, 0x321);
    PointList list; PointList_init(&list);
    list.points = points.data;
    list.next_free = 0;
    SimRng rng; SimRng_init(&rng);
    SimRng_set_qrand_seed(&rng, 7);
    add_branch_point(&list, 10, 20, &rng);
    CHECK_EQ(list.next_free, 1);
    CHECK_EQ(points.data[0].first, 10);
    list.next_free = 0x31f;
    add_river_point(&list, 30, 40, &rng);
    CHECK_EQ(list.next_free, 0x31f);  // overwrite, no growth
    bool found = false;
    for (size_t i = 0; i < points.size; ++i)
        if (points.data[i].first == 30 && points.data[i].second == 40)
            found = true;
    CHECK(found);
    SL_VEC_FREE(points);
    SL_VEC_FREE(members);

    FractPoint p3; FractPoint_init(&p3);
    FractPoint p2; FractPoint_init(&p2);
    FractPoint p1; FractPoint_init(&p1);
    p1.next = &p2; p2.next = &p3;
    CHECK(get_point_num(&p1, 1) == &p1);
    CHECK(get_point_num(&p1, 3) == &p3);
    CHECK(get_point_num(&p1, 4) == NULL);
    CHECK(get_point_num(NULL, 2) == NULL);
}

static void test_lifemap(void) {
    LifemapState s; LifemapState_init(&s);
    s.edit_width = 20; s.edit_height = 10;
    s.edit_origin_x = 3; s.edit_origin_y = 4;
    CHECK_EQ(get_edit_box_center(&s, 1), 13);
    CHECK_EQ(get_edit_box_center(&s, 0), 9);
    uint8_t dirty[200] = {0};
    frame_array_dirty(&s, dirty, 200, 3, 4);
    CHECK_EQ(dirty[0], 1);
    CHECK_EQ(s.map_needs_redraw, 1);
    s.map_needs_redraw = 0;
    frame_array_dirty(&s, dirty, 200, 2, 4);   // left of frame
    frame_array_dirty(&s, dirty, 200, 23, 4);  // right of frame
    CHECK_EQ(s.map_needs_redraw, 0);
    frame_array_dirty(&s, dirty, 200, 22, 13);
    CHECK_EQ(dirty[9 * 20 + 19], 1);
    // Water neighbours: 4 cols, centre cell 5, all neighbours water.
    uint8_t lo[16] = {0};
    lo[1] = lo[9] = lo[6] = lo[4] = 0x40;
    count_water_neighbors(&s, lo, 16, 5, 1, 1, 4, 3, 3);
    CHECK_EQ(s.wet_nabe, 15);
    count_water_neighbors(&s, lo, 16, 0, 0, 0, 4, 3, 3);
    CHECK_EQ(s.wet_nabe, 6);  // south+east water, north/west gated
}


// _GetNewWeather 5:0xdc12 (session 5).
static void test_new_weather(void) {
    SimState st; SimState_init(&st);
    st.gKrillOdds = 64;
    st.gDaysPerYearM1 = 15;
    WeatherFactors w; WeatherFactors_init(&w);
    SimRng r; SimRng_init(&r);
    SimRng_set_qrand_seed(&r, 1234);
    get_new_weather(&st, &r, &w);
    CHECK_EQ(w.sun_factor, 64);        // day-length var 0
    CHECK_EQ(w.water_sun_factor, 42);  // (64<<1)/3
    CHECK_EQ(w.sun_krill_odds, 64);    // 64*64>>6
    CHECK_EQ(w.year_rain_factor, 0);
    CHECK_EQ(w.shifted_rain, 0);
    CHECK_EQ(w.year_temp_factor, 0);
    CHECK_EQ(w.shifted_temp, 0);
    CHECK_EQ(st.gSunFactor, 64);
    // No disaster: no QRandom consumed.
    SimRng probe; SimRng_init(&probe);
    SimRng_set_qrand_seed(&probe, 1234);
    CHECK_EQ(SimRng_q_random(&r), SimRng_q_random(&probe));
    // Drought consumes one QRandom and lowers rain by 8/16/24.
    st.gDroughtInProgress = 1;
    SimRng r2; SimRng_init(&r2);
    SimRng_set_qrand_seed(&r2, 99);
    SimRng probe2; SimRng_init(&probe2);
    SimRng_set_qrand_seed(&probe2, 99);
    uint16_t roll =
        (uint16_t)(SimRng_q_random(&probe2)) & 3;
    get_new_weather(&st, &r2, &w);
    int expect = roll < 2 ? -8 : (roll == 2 ? -16 : -24);
    CHECK_EQ(w.year_rain_factor, expect);
    CHECK_EQ(w.shifted_rain, expect >> 3);
    CHECK_EQ(SimRng_q_random(&r2), SimRng_q_random(&probe2));
}


// --- Session 6 action-body tests -----------------------------------
// Hand-computed from the formulas in notes/engine_actions.md.
#include "../src/engine_loops.h"

static void put16(uint8_t *p, size_t off, uint16_t v) {
    p[off] = (uint8_t)v;
    p[off + 1] = (uint8_t)(v >> 8);
}
static uint16_t get16(const uint8_t *p, size_t off) {
    return (uint16_t)(p[off] | (p[off + 1] << 8));
}
static void put32(uint8_t *p, size_t off, uint32_t v) {
    put16(p, off, (uint16_t)v);
    put16(p, off + 2, (uint16_t)(v >> 16));
}
static int32_t get32(const uint8_t *p, size_t off) {
    return (int32_t)(p[off] | (p[off + 1] << 8) | (p[off + 2] << 16) |
                     ((uint32_t)p[off + 3] << 24));
}
static void action_state(EngineLoopState *s) {
    EngineLoopState_init(s);
    s->cols = 8;
    s->cols_m1 = 7;
    s->cols_p1 = 9;
    s->rows_m1 = 7;
    s->cols_exp = 3;
    s->num_cells = 64;
    s->life_span_exp = 4;
    s->ticks_per_day_exp = 5;
    s->animal_food_value_exp = 4;
    s->plant_food_value_exp = 4;
    s->seeds_food_value_exp = 4;
    s->filter_food_value_exp = 4;
    s->nectar_food_value_exp = 4;
    s->fruit_food_value_exp = 4;
    s->mutation_exp = -1;  // no mutation RNG unless a test opts in
    {
        static const uint8_t table[8] = {1, 2, 4, 8, 16, 32, 64, 128};
        memcpy(s->direction_bit_table, table, sizeof table);
    }
}
typedef struct {
    uint8_t pres[64], lo[64], plant[64], animal[64], trail[64];
} TestLayers;
static void test_layers_init(TestLayers *layers) {
    memset(layers, 0, sizeof *layers);
}
static void test_layers_view(TestLayers *layers, CellLayers *out) {
    CellLayers_init(out);
    out->pres.p = layers->pres; out->pres.n = 64;
    out->cell_lo.p = layers->lo; out->cell_lo.n = 64;
    out->plant_cell.p = layers->plant; out->plant_cell.n = 64;
    out->animal_cell.p = layers->animal; out->animal_cell.n = 64;
    out->trail.p = layers->trail; out->trail.n = 64;
}

/* Shared hook context for the action-body tests: each test fills
 * the fields its lambdas captured. */
typedef struct {
    EngineLoopState *s;
    uint8_t *proto;           // get_plant/animal_species return
    uint8_t *inner_a_member;  // inner_of: this member -> inner_a
    uint8_t *inner_a;
    uint8_t *inner_b;         // inner_of: any other member
    uint8_t *alloc_result;    // alloc_orgot_slot return
    uint8_t *ensure_result;   // ensure_fathers/pollen return
    bool *forgot;
    int *death_cause;
    int *death_extra;
    bool *kill_bones;
    bool *killed;
    uint8_t *kill_member;     // if set, killed/bones only for it
    int32_t kill_cell;
} ActionCtx;
static uint8_t *action_get_species_cb(void *ctx, int16_t index) {
    (void)index;
    return ((ActionCtx *)ctx)->proto;
}
static uint8_t *action_inner_of_cb(void *ctx, uint8_t *member) {
    ActionCtx *c = (ActionCtx *)ctx;
    return (c->inner_a_member && member == c->inner_a_member)
               ? c->inner_a
               : c->inner_b;
}
static uint8_t *action_alloc_cb(void *ctx, bool is_plant,
                                int16_t species_index, uint8_t *species,
                                int32_t cell) {
    (void)is_plant; (void)species_index; (void)species; (void)cell;
    return ((ActionCtx *)ctx)->alloc_result;
}
static uint8_t *action_ensure_cb(void *ctx, uint8_t *member) {
    (void)member;
    return ((ActionCtx *)ctx)->ensure_result;
}
static void action_forget_member_cb(void *ctx, uint8_t *member) {
    (void)member;
    ActionCtx *c = (ActionCtx *)ctx;
    if (c->forgot) *c->forgot = true;
}
static void action_forget_noop_cb(void *ctx, uint8_t *member) {
    (void)ctx; (void)member;
}
static void action_death_cb(void *ctx, uint8_t *species, int16_t cause) {
    (void)species;
    ActionCtx *c = (ActionCtx *)ctx;
    if (c->death_cause) *c->death_cause = cause;
    if (c->death_extra) *c->death_extra = c->s->death_extra;
}
static void action_kill_cb(void *ctx, uint8_t *species, uint8_t *member,
                           int32_t cell) {
    (void)species;
    ActionCtx *c = (ActionCtx *)ctx;
    if (c->killed)
        *c->killed = (member == c->kill_member && cell == c->kill_cell);
    if (c->kill_bones &&
        (!c->kill_member || member == c->kill_member))
        *c->kill_bones = c->s->kill_make_bones;
}
static void action_ctx_init(ActionCtx *c, EngineLoopState *s) {
    memset(c, 0, sizeof *c);
    c->s = s;
}

static void test_get24_and_turn(void) {
    SimRng rng; SimRng_init(&rng);
    SimRng_set_srand_seed(&rng, 42);
    CHECK_EQ(get_24_bit_percent(&rng, 0xffffffffu), 1);
    SimRng probe; SimRng_init(&probe);
    SimRng_set_srand_seed(&probe, 42);
    SimRng_random(&probe);
    SimRng_random(&probe);
    CHECK_EQ(SimRng_random(&rng), SimRng_random(&probe));  // exactly two draws

    // _SetTurnDirection: sense bits 4 = keep table turn.
    EngineLoopState s; action_state(&s);
    uint8_t inner[58] = {0};
    inner[0x39] = 1;     // not the random-direction path
    inner[0x2b] = 4;     // table 0, sense 4
    inner[0x38] = 3;
    SimRng r2; SimRng_init(&r2);
    SimRng_set_qrand_seed(&r2, 7);
    SimRng p2; SimRng_init(&p2);
    SimRng_set_qrand_seed(&p2, 7);
    uint16_t idx =
        (uint16_t)(SimRng_q_random(&p2)) & 7;
    static const int kTable0[8] = {0, 1, 1, 1, 0, 1, 1, 1};
    set_turn_direction(&s, inner, &r2);
    CHECK_EQ(inner[0x38], (3 + kTable0[idx]) & 7);
    CHECK_EQ(SimRng_q_random(&r2), SimRng_q_random(&p2));
}

static void test_eat_filter_and_plant(void) {
    EngineLoopState s; action_state(&s);
    s.sim_tick_species_index = 2;
    TestLayers layers; test_layers_init(&layers);
    CellLayers view; test_layers_view(&layers, &view);
    uint8_t member[0x26] = {0};
    uint8_t inner[58] = {0};
    s.sim_tick_animal_ptr = inner;
    member[0x1c] = 255;          // food cap
    put16(member, 0x0e, 100);  // weight
    // Krill cell for (2,2) is (3,3) = cell 27; krill bits 0x08.
    layers.lo[27] = 0x08;
    SimRng rng; SimRng_init(&rng);
    EngineLoopHooks hooks; EngineLoopHooks_init(&hooks);
    eat_filter_food(&s, member, 2, 2, &view, &rng, &hooks);
    // value 0x50<<6=5120; gain 8*5120/101 = 405; action 8.
    CHECK_EQ(get16(member, 0x0c), 405);
    CHECK_EQ(inner[0x36], 8);
    CHECK_EQ(layers.lo[27] & 0x38, 0);
    CHECK_EQ(s.krill_pred_stats[2], 1);

    // _EatAPlant partial: need 2 << avail 3200, food fills to cap.
    uint8_t proto[1012] = {0};
    ActionCtx ctx; action_ctx_init(&ctx, &s);
    ctx.proto = proto;
    hooks.get_plant_species.fn = action_get_species_cb;
    hooks.get_plant_species.ctx = &ctx;
    uint8_t eater[0x26] = {0};
    eater[0x1c] = 10;
    eater[0x1d] = 10;
    uint8_t plant[0x26] = {0};
    plant[8] = 0x11;  // alive seed: real weight = weight word
    put16(plant, 0x0e, 100);
    put16(plant, 0x14, 200);
    put16(plant, 0x10, 640);
    uint8_t* plant_ptrs[64] = {0};
    eat_a_plant(&s, eater, plant, 10, 0, &view, plant_ptrs, 64, &rng, &hooks);
    CHECK_EQ(get16(eater, 0x0c), 10 << 8);
    CHECK_EQ(get32(proto, 0xc6 + 2 * 4), 1);  // pred stat

    // Full eat: plant weight 1, need 51 > avail 32; death cause 4
    // with extra = eater species, kill with make_bones = false.
    uint8_t eater2[0x26] = {0};
    eater2[0x1c] = 255;
    eater2[0x1d] = 255;
    uint8_t plant2[0x26] = {0};
    plant2[8] = 0x11;
    put16(plant2, 0x0e, 1);
    put16(plant2, 0x10, 6400);
    int death_cause = -1, death_extra = -1;
    bool kill_bones = true;
    ctx.death_cause = &death_cause;
    ctx.death_extra = &death_extra;
    ctx.kill_bones = &kill_bones;
    hooks.death_in_species.fn = action_death_cb;
    hooks.death_in_species.ctx = &ctx;
    hooks.kill_off_orgot.fn = action_kill_cb;
    hooks.kill_off_orgot.ctx = &ctx;
    eat_a_plant(&s, eater2, plant2, 10, 0, &view, plant_ptrs, 64, &rng, &hooks);
    // gain = 1 * (0x50<<9) / 1 = 40960; water fills (need 51 < 100).
    CHECK_EQ(get16(eater2, 0x0c), 40960);
    CHECK_EQ(get16(eater2, 0x10), 255 << 8);
    CHECK_EQ(death_cause, 4);
    CHECK_EQ(death_extra, 2);
    CHECK(!kill_bones);
}

static void test_eat_seed_and_battle(void) {
    EngineLoopState s; action_state(&s);
    s.sim_tick_species_index = 1;
    s.nabes_seed = 8;  // east
    TestLayers layers; test_layers_init(&layers);
    CellLayers view; test_layers_view(&layers, &view);
    uint8_t inner[58] = {0};
    inner[0x38] = 3;  // east
    s.sim_tick_animal_ptr = inner;
    uint8_t member[0x26] = {0};
    member[0x1c] = 255;
    put16(member, 0x0e, 1000);
    uint8_t seed[0x26] = {0};
    seed[8] = 0x11;
    put16(seed, 0x0e, 2);
    uint8_t* plant_ptrs[64] = {0};
    plant_ptrs[28] = seed;
    layers.plant[28] = 0x80;
    bool killed = false;
    EngineLoopHooks hooks; EngineLoopHooks_init(&hooks);
    uint8_t proto[1012] = {0};
    ActionCtx ctx; action_ctx_init(&ctx, &s);
    ctx.proto = proto;
    ctx.killed = &killed;
    ctx.kill_member = seed;
    ctx.kill_cell = 28;
    hooks.get_plant_species.fn = action_get_species_cb;
    hooks.get_plant_species.ctx = &ctx;
    hooks.kill_off_orgot.fn = action_kill_cb;
    hooks.kill_off_orgot.ctx = &ctx;
    SimRng rng; SimRng_init(&rng);
    eat_a_seed(&s, member, 27, &view, plant_ptrs, 64, &rng, &hooks);
    // gain = (2 & 0x7ff) * (0x50<<14) / 1001 = 2618.
    CHECK_EQ(get16(member, 0x0c), 2618);
    CHECK(killed);
    CHECK_EQ(get32(proto, 0xc6 + 4), 1);

    // Battle: overwhelming attacker kills prey outright, eats to cap.
    uint8_t atk[0x26] = {0}, prey[0x26] = {0};
    uint8_t prey_inner[58] = {0};
    atk[0x1c] = 10;
    put16(atk, 0x0a, 1000);
    put16(atk, 0x0e, 100);
    put16(prey, 0x0a, 1000);
    put16(prey, 0x0e, 10);
    prey_inner[0x28] = 0x80;
    ctx.inner_a_member = prey;
    ctx.inner_a = prey_inner;
    ctx.inner_b = inner;
    hooks.inner_of.fn = action_inner_of_cb;
    hooks.inner_of.ctx = &ctx;
    uint8_t zoo[1012] = {0};
    ctx.proto = zoo;
    hooks.get_animal_species.fn = action_get_species_cb;
    hooks.get_animal_species.ctx = &ctx;
    int cause = -1;
    bool bones = false;
    ctx.death_cause = &cause;
    ctx.death_extra = NULL;
    ctx.killed = NULL;
    ctx.kill_bones = &bones;
    ctx.kill_member = prey;
    hooks.death_in_species.fn = action_death_cb;
    hooks.death_in_species.ctx = &ctx;
    hooks.kill_off_orgot.fn = action_kill_cb;
    hooks.kill_off_orgot.ctx = &ctx;
    try_to_eat_animal(&s, atk, 27, prey, 28, 3, 3, &view, &rng, &hooks);
    CHECK_EQ(get16(atk, 0x0c), 10 << 8);
    CHECK_EQ(inner[0x36], 5);
    CHECK_EQ(cause, 4);
    CHECK(bones);

    // Weak attacker: strength>>1 < prey strength, nothing happens.
    put16(atk, 0x0e, 1);
    put16(atk, 0x0c, 0);
    inner[0x36] = 0;
    try_to_eat_animal(&s, atk, 27, prey, 28, 3, 3, &view, &rng, &hooks);
    CHECK_EQ(get16(atk, 0x0c), 0);
    CHECK_EQ(inner[0x36], 0);
}

static void test_move_and_share(void) {
    EngineLoopState s; action_state(&s);
    s.nabes_no_animal = 0xff;
    s.nabes_empty = 0xff;
    s.nabes_land = 0xff;
    s.nabes_not_cliff_alt = 0xff;
    s.sim_tick_move_gene_bits = 1;  // walk
    s.walk_cost = 22;
    {
        static const int32_t nrg[6] = {0, 22, 22, 22, 22, 43};
        memcpy(s.move_mode_nrg, nrg, sizeof nrg);
    }
    s.available_nrg = 100;
    TestLayers layers; test_layers_init(&layers);
    CellLayers view; test_layers_view(&layers, &view);
    uint8_t member[0x26] = {0};
    uint8_t inner[58] = {0};
    inner[0x38] = 3;  // east
    put16(inner, 0, 3);
    inner[2] = 3;
    s.sim_tick_animal_ptr = inner;
    layers.animal[27] = 0x82;
    SimRng rng; SimRng_init(&rng);
    EngineLoopHooks hooks; EngineLoopHooks_init(&hooks);
    CHECK(do_animal_move_nrg(&s, 27, member, 3, 3, 2, &view, &rng, &hooks));
    CHECK_EQ(s.available_nrg, 78);
    CHECK_EQ(layers.animal[27], 0);
    CHECK_EQ(layers.animal[28], 0x82);
    CHECK_EQ(get16(inner, 0), 4);
    CHECK_EQ(inner[2], 3);
    // Blocked everywhere: no move, no energy spent.
    s.nabes_no_animal = 0;
    CHECK(!do_animal_move_nrg(&s, 28, member, 4, 3, 2, &view, &rng, &hooks));
    CHECK_EQ(s.available_nrg, 78);

    // Share-food transfer, both branches (hand-computed).
    uint8_t me[0x26] = {0}, mate[0x26] = {0};
    uint8_t mate_inner[58] = {0};
    me[0x1c] = 10;
    put16(me, 0x0c, 2000);
    put16(me, 0x0e, 50);
    put16(mate, 0x0e, 50);
    put16(mate_inner, 0x0a, 400);
    ActionCtx ctx; action_ctx_init(&ctx, &s);
    ctx.inner_b = mate_inner;
    hooks.inner_of.fn = action_inner_of_cb;
    hooks.inner_of.ctx = &ctx;
    put16(mate, 0x0c, 1000);  // surplus 600, ratio 32
    share_food_transfer(me, mate, &hooks);
    CHECK_EQ(get16(me, 0x0c), 10 << 8);
    CHECK_EQ(get16(mate, 0x0c), 440);
    put16(me, 0x0c, 2000);
    put16(mate, 0x0c, 500);  // surplus 100
    share_food_transfer(me, mate, &hooks);
    CHECK_EQ(get16(me, 0x0c), 2100);
    CHECK_EQ(get16(mate, 0x0c), 400);
}

static void test_sex_birth_seed(void) {
    EngineLoopState s; action_state(&s);
    TestLayers layers; test_layers_init(&layers);
    CellLayers view; test_layers_view(&layers, &view);
    uint8_t proto[1012] = {0};
    proto[0x3ed] = 31;
    proto[0x3ec] = 127;
    put32(proto, 0, 10);    // capacity
    put32(proto, 4, 2);     // population
    put32(proto, 0x1c, 7);  // next ID
    uint8_t female[0x26] = {0}, male[0x26] = {0};
    uint8_t female_inner[58] = {0}, male_inner[58] = {0};
    female_inner[0x28] = 1;  // female
    male_inner[0x28] = 0;
    for (int i = 0; i < 10; ++i) {
        female[0x1c + i] = (uint8_t)(i);
        male[0x1c + i] = (uint8_t)(i);
    }
    uint8_t fathers[34] = {0};
    bool forgot = false;
    EngineLoopHooks hooks; EngineLoopHooks_init(&hooks);
    ActionCtx ctx; action_ctx_init(&ctx, &s);
    ctx.inner_a_member = female;
    ctx.inner_a = female_inner;
    ctx.inner_b = male_inner;
    ctx.ensure_result = fathers;
    ctx.forgot = &forgot;
    hooks.inner_of.fn = action_inner_of_cb;
    hooks.inner_of.ctx = &ctx;
    hooks.ensure_fathers.fn = action_ensure_cb;
    hooks.ensure_fathers.ctx = &ctx;
    hooks.forget_fathers_member.fn = action_forget_member_cb;
    hooks.forget_fathers_member.ctx = &ctx;
    SimRng rng; SimRng_init(&rng);
    try_for_sex(&s, female, 27, proto, male, &view, &rng, &hooks);
    CHECK_EQ(get16(female_inner, 4), 1);  // gestation starts
    CHECK(!forgot);
    CHECK_EQ(fathers[3], 3);  // male genes copied
    // Genomically distant male: rejected, fathers forgotten.
    for (int i = 0; i < 10; ++i) male[0x1c + i] = 0xff;
    for (int i = 0; i < 24; ++i) male_inner[0x1e + i] = 0xff;
    put16(female_inner, 4, 0);
    try_for_sex(&s, female, 27, proto, male, &view, &rng, &hooks);
    CHECK_EQ(get16(female_inner, 4), 0);
    CHECK(forgot);

    // Asexual birth east of the mother.
    uint8_t mother[0x26] = {0}, child[0x26] = {0};
    uint8_t mother_inner[58] = {0}, child_inner[58] = {0};
    mother[8] = 0x05;
    mother[0x1c] = 20;
    mother[0x1d] = 20;
    mother[0x1e] = 20;
    mother[0x1f] = 10;
    mother[0x21] = 10;
    put16(mother, 0x0a, 1000);
    put16(mother, 0x0c, 1000);
    put16(mother, 0x10, 1000);
    mother_inner[0x28] = 2;  // asexual
    mother_inner[0x38] = 3;
    put16(mother_inner, 0, 3);
    mother_inner[2] = 3;
    s.sim_tick_animal_ptr = mother_inner;
    s.nabes_no_animal = 0xff;
    s.nabes_empty = 0xff;
    s.nabes_land = 0xff;
    s.nabes_not_cliff_alt = 0xff;
    s.sim_tick_move_gene_bits = 1;
    ctx.inner_a_member = mother;
    ctx.inner_a = mother_inner;
    ctx.inner_b = child_inner;
    ctx.proto = proto;
    ctx.alloc_result = child;
    hooks.inner_of.fn = action_inner_of_cb;
    hooks.inner_of.ctx = &ctx;
    hooks.get_animal_species.fn = action_get_species_cb;
    hooks.get_animal_species.ctx = &ctx;
    hooks.alloc_orgot_slot.fn = action_alloc_cb;
    hooks.alloc_orgot_slot.ctx = &ctx;
    hooks.forget_pollen.fn = action_forget_noop_cb;
    hooks.forget_pollen.ctx = NULL;
    CHECK_EQ(try_birth(&s, mother, 27, 2, &view, &rng, &hooks), 1);
    CHECK(child[8] & 1);
    CHECK_EQ(get16(child_inner, 0), 4);
    CHECK_EQ(child_inner[2], 3);
    CHECK_EQ(get32(child, 4), 7);       // ID from proto counter
    CHECK_EQ(get32(proto, 0x1c), 8);
    CHECK_EQ(get32(proto, 4), 3);       // population++
    CHECK_EQ(layers.animal[28] & 0x9f, 0x82);  // species|alive bits

    // Seed drop + bring to life.
    uint8_t seed[0x26] = {0}, parent[0x26] = {0};
    seed[0x1c] = 20;
    seed[0x1d] = 20;
    seed[0x1e] = 20;
    put16(parent, 0x0e, 640);
    ctx.alloc_result = seed;
    hooks.alloc_orgot_slot.fn = action_alloc_cb;
    hooks.alloc_orgot_slot.ctx = &ctx;
    uint8_t* plant_ptrs[64] = {0};
    uint8_t* dropped = drop_a_seed(&s, 1, 5, 5, proto, &view, plant_ptrs, 64, &hooks);
    CHECK(dropped == seed);
    CHECK_EQ(layers.plant[45], 0x81);
    CHECK(plant_ptrs[45] == seed);
    CHECK_EQ(get32(proto, 8), 1);  // seed count
    bring_seed_to_life(&s, seed, proto, 5, 5, parent, &view, &rng, &hooks);
    CHECK_EQ(seed[8], 0x11);               // alive + seed bit
    CHECK_EQ(get16(seed, 0x0e), 10);  // parent weight >> 6
    CHECK_EQ(get16(seed, 0x0c), 20 << 8);
}

static void test_pollination_and_mutation(void) {
    EngineLoopState s; action_state(&s);
    uint8_t proto[1012] = {0};
    proto[0x3ed] = 31;
    proto[0x3ec] = 127;
    uint8_t mother[0x26] = {0}, father[0x26] = {0};
    for (int i = 0; i < 10; ++i) {
        mother[0x1c + i] = (uint8_t)(0x10 + i);
        father[0x1c + i] = (uint8_t)(0x10 + i);
    }
    uint8_t pollen[10] = {0};
    EngineLoopHooks hooks; EngineLoopHooks_init(&hooks);
    ActionCtx ctx; action_ctx_init(&ctx, &s);
    ctx.ensure_result = pollen;
    hooks.ensure_pollen.fn = action_ensure_cb;
    hooks.ensure_pollen.ctx = &ctx;
    SimRng rng; SimRng_init(&rng);
    SimRng_set_srand_seed(&rng, 3);
    try_plant_pollination(&s, mother, father, proto, &rng, &hooks);
    CHECK(mother[8] & 4);
    for (int i = 0; i < 9; ++i) CHECK_EQ(pollen[i], 0x10 + i);
    CHECK_EQ(pollen[9], 0);  // GA leaves byte 9 untouched

    // Mutation gates: gene4 == 0 consumes no RNG.
    uint8_t genes[10] = {0};
    s.mutation_exp = 4;
    SimRng r2; SimRng_init(&r2);
    SimRng_set_srand_seed(&r2, 9);
    mutate_plant_genome(&s, genes, 255, &r2);
    SimRng probe; SimRng_init(&probe);
    SimRng_set_srand_seed(&probe, 9);
    CHECK_EQ(SimRng_random(&r2), SimRng_random(&probe));
    // _ComputeGestGrowEnergy mode 1, hand-computed:
    // base 600, children 1 (gene 0x23 low bits 0), inner[0x28]=1,
    // gest time (0+1)<<1=2, exp 3: 600/2=300, >>3 = 37,
    // (37+1) >> (5-3) = 9, +1 = 10.
    s.gestation_cost_exp = 3;
    uint8_t member[0x26] = {0};
    uint8_t inner[58] = {0};
    inner[0x28] = 1;
    compute_gest_grow_energy(&s, member, 1, inner, 100);
    CHECK_EQ(get32(inner, 0x16), 10);
}

int main(void) {
    test_sine_and_seasonal();
    test_climate_trail_krill_clear();
    test_sim_one();
    test_sim_two();
    test_lifemap();
    test_new_weather();
    test_get24_and_turn();
    test_eat_filter_and_plant();
    test_eat_seed_and_battle();
    test_move_and_share();
    test_sex_birth_seed();
    test_pollination_and_mutation();
    printf("engine_test: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
