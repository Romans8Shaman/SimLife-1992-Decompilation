// Session 4 engine-loops tests.  Self-contained main(); build with
//   g++ -std=c++20 -Wall -Wextra -Isrc tests/engine_loops_test.cpp
//       src/engine_loops.cpp src/engine.cpp src/sim_one.cpp
//       src/sim_two.cpp src/rng.cpp -o /tmp/engine_loops_test
// Expected values hand-computed from notes/engine_loops.md formulas
// (static verification only; no oracle).  MSVC rand from seed 1:
// 41, 18467, 6334, 26500, ... (see src/rng.h).

#include <ctype.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/engine_loops.h"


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

static SimRng rng_seed(int32_t seed) {
    SimRng r; SimRng_init(&r);
    SimRng_set_qrand_seed(&r, seed);
    return r;
}
static void put_word(uint8_t* p, size_t off,
                     uint16_t v) {
    p[off] = (uint8_t)(v);
    p[off + 1] = (uint8_t)(v >> 8);
}

typedef struct { uint8_t *data; size_t size, cap; } ByteVec;
typedef struct { uint8_t **data; size_t size, cap; } PtrVec;
static void bytevec_init(ByteVec *v, size_t n) {
    v->data = NULL; v->size = 0; v->cap = 0;
    SL_VEC_RESIZE(*v, n);
}
static void ptrvec_init(PtrVec *v, size_t n, uint8_t *fill) {
    v->data = NULL; v->size = 0; v->cap = 0;
    SL_VEC_RESIZE(*v, n);
    for (size_t i = 0; i < n; ++i) v->data[i] = fill;
}
typedef struct {
    int *dirty, *deaths, *kills, *sprouts, *drops, *gest_calls;
    int *births, *sounds, *common, *forget, *metabolism, *energy;
    int *songs, *pollinations, *filter, *cause;
    int16_t *last_cause;
    int32_t *found_cell;
    uint8_t *found, *inner;
    EngineLoopState *s;
} LoopCtx;
static void loop_ctx_init(LoopCtx *c) { memset(c, 0, sizeof *c); }
static void cb_frame_dirty(void *ctx, int32_t col, int32_t row) {
    LoopCtx *c = (LoopCtx *)ctx; (void)col; (void)row; ++*c->dirty;
}
static void cb_death_check3(void *ctx, uint8_t *sp, int16_t cause) {
    LoopCtx *c = (LoopCtx *)ctx; (void)sp;
    ++*c->deaths;
    CHECK_EQ(cause, 3);
}
static void cb_kill(void *ctx, uint8_t *sp, uint8_t *m, int32_t cell) {
    LoopCtx *c = (LoopCtx *)ctx; (void)sp; (void)m; (void)cell;
    ++*c->kills;
}
static void cb_sprout(void *ctx, int32_t cell, uint8_t *pl,
                      uint8_t *sp, int32_t col, int32_t row,
                      uint16_t season) {
    LoopCtx *c = (LoopCtx *)ctx;
    (void)cell; (void)pl; (void)sp; (void)col; (void)row;
    ++*c->sprouts;
    CHECK_EQ(season, 0x80);
}
static void cb_drop_leaves(void *ctx, int32_t cell, uint8_t *pl,
                           int32_t col, int32_t row, uint8_t *sp) {
    LoopCtx *c = (LoopCtx *)ctx;
    (void)cell; (void)pl; (void)col; (void)row; (void)sp;
    ++*c->drops;
}
static void cb_death_record(void *ctx, uint8_t *sp, int16_t cause) {
    LoopCtx *c = (LoopCtx *)ctx; (void)sp;
    ++*c->deaths;
    *c->last_cause = cause;
}
static void cb_death_cause(void *ctx, uint8_t *sp, int16_t cause) {
    LoopCtx *c = (LoopCtx *)ctx; (void)sp;
    *c->cause = cause;
}
static void cb_gest(void *ctx, uint8_t *m, uint8_t *inner,
                    int32_t age) {
    LoopCtx *c = (LoopCtx *)ctx; (void)m; (void)inner; (void)age;
    ++*c->gest_calls;
}
static int16_t cb_try_birth(void *ctx, uint8_t *m, int32_t cell,
                            int32_t x, int32_t y, int16_t idx) {
    LoopCtx *c = (LoopCtx *)ctx;
    (void)m; (void)cell; (void)x; (void)y; (void)idx;
    ++*c->births;
    return 1;
}
static int16_t cb_try_birth_err(void *ctx, uint8_t *m, int32_t cell,
                                int32_t x, int32_t y, int16_t idx) {
    LoopCtx *c = (LoopCtx *)ctx;
    (void)m; (void)cell; (void)x; (void)y; (void)idx;
    c->s->last_birth_err = 1;
    return 0;
}
static void cb_play_sound(void *ctx, LoopSound sound) {
    LoopCtx *c = (LoopCtx *)ctx; (void)sound; ++*c->sounds;
}
static void cb_set_common(void *ctx, uint8_t *m, uint8_t *inner,
                          int32_t cell) {
    LoopCtx *c = (LoopCtx *)ctx; (void)m; (void)inner;
    ++*c->common;
    CHECK_EQ(cell, (3 << 4) + 2);
}
static void cb_forget(void *ctx, uint8_t *f) {
    LoopCtx *c = (LoopCtx *)ctx; (void)f; ++*c->forget;
}
static uint8_t *cb_find_animal(void *ctx, int32_t cell) {
    LoopCtx *c = (LoopCtx *)ctx;
    *c->found_cell = cell;
    return c->found;
}
static void cb_metabolism(void *ctx, int32_t cell, uint8_t *pl,
                          uint8_t *sp, int32_t col, int32_t row,
                          int16_t idx) {
    LoopCtx *c = (LoopCtx *)ctx;
    (void)pl; (void)sp; (void)col; (void)row;
    ++*c->metabolism;
    CHECK_EQ(cell, 37);
    CHECK_EQ(idx, 2);
}
static uint8_t *cb_inner_of(void *ctx, uint8_t *m) {
    LoopCtx *c = (LoopCtx *)ctx; (void)m; return c->inner;
}
static void cb_tick_energy(void *ctx, uint8_t *m, uint8_t *sp,
                           int32_t cell, int16_t idx, int32_t x,
                           int32_t y) {
    LoopCtx *c = (LoopCtx *)ctx;
    (void)m; (void)sp; (void)cell; (void)idx; (void)x; (void)y;
    ++*c->energy;
}
static void cb_service_song(void *ctx) {
    LoopCtx *c = (LoopCtx *)ctx; ++*c->songs;
}
static uint8_t *cb_drop_seed(void *ctx, int16_t idx, int32_t x,
                             int32_t y, uint8_t *sp) {
    LoopCtx *c = (LoopCtx *)ctx;
    (void)idx; (void)x; (void)y; (void)sp;
    ++*c->drops;
    return NULL;
}
static void cb_pollinate(void *ctx, uint8_t *mate, uint8_t *pl,
                         uint8_t *sp) {
    LoopCtx *c = (LoopCtx *)ctx; (void)mate; (void)pl; (void)sp;
    ++*c->pollinations;
}
static void cb_filter(void *ctx, uint8_t *m, int32_t cell,
                      int32_t x, int32_t y) {
    LoopCtx *c = (LoopCtx *)ctx;
    (void)m; (void)cell; (void)x; (void)y;
    ++*c->filter;
}

static void test_percent(void) {
    SimRng r = rng_seed(1);
    CHECK_EQ(get_long_percent(&r, 40), 0);   // rand 41 > 40
    CHECK_EQ(get_long_percent(&r, 18467), 1);  // equal: not <
    CHECK_EQ(get_long_percent(&r, 0x10000), 1);
    SimRng r2 = rng_seed(1);
    CHECK_EQ(get_percent(&r2, 0), 0);
    CHECK_EQ(SimRng_random(&r2), 41);  // pct 0 consumed no RNG
    SimRng r3 = rng_seed(1);
    CHECK_EQ(get_percent(&r3, 1), 1);  // 41*100/32767 = 0 <= 1
}

static void test_bone(void) {
    ByteVec pres, lo;
    bytevec_init(&pres, 256);
    bytevec_init(&lo, 256);
    CellLayers layers; CellLayers_init(&layers);
    layers.pres.p = pres.data; layers.pres.n = pres.size;
    layers.cell_lo.p = lo.data; layers.cell_lo.n = lo.size;
    EngineLoopState s; EngineLoopState_init(&s);
    s.sim_tick_cell_temp = 4;
    s.sim_tick_cell_moist = 3;  // odds 0x28+0x14 = 60
    s.cols_exp = 4;
    int dirty = 0;
    EngineLoopHooks h; EngineLoopHooks_init(&h);
    LoopCtx ctx; loop_ctx_init(&ctx); ctx.dirty = &dirty;
    h.frame_dirty.fn = cb_frame_dirty; h.frame_dirty.ctx = &ctx;
    pres.data[37] = 0x2d;
    SimRng r = rng_seed(1);  // rolls 41 (<60 decay), 35 (no erosion)
    do_bone_stuff(&s, 37, 5, 2, &layers, &r, &h);
    CHECK_EQ(pres.data[37], 0x28);
    CHECK_EQ(lo.data[37] & 4, 4);
    CHECK_EQ(dirty, 1);
    CHECK_EQ(SimRng_random(&r), 6334);  // exactly two rolls consumed

    // No decay: one roll only.
    EngineLoopState s2; EngineLoopState_init(&s2);
    s2.sim_tick_cell_temp = 0;
    s2.sim_tick_cell_moist = 0;  // odds 10, roll 41 misses, dry
    SimRng r2 = rng_seed(1);
    do_bone_stuff(&s2, 37, 5, 2, &layers, &r2, &h);
    CHECK_EQ(SimRng_random(&r2), 18467);

    // Water forces decay; erosion raises moisture of row|1 pair.
    memset(lo.data, 0, lo.size);
    lo.data[37] = 0x40;
    lo.data[(3 << 4) + 4] = 0x18;  // target cell (row 2 -> 3, col 5 -> 4)
    EngineLoopState s3; EngineLoopState_init(&s3);
    s3.sim_tick_cell_temp = 4;
    s3.sim_tick_cell_moist = 3;
    s3.cols_exp = 4;
    s3.erosion_factor = 1;
    SimRng r3 = rng_seed(3);  // rolls 48, 7196 (&0x7f = 28 < 32)
    do_bone_stuff(&s3, 37, 5, 2, &layers, &r3, &h);
    CHECK_EQ(lo.data[(3 << 4) + 4] & 0x38, 0x20);
    // Moisture already maxed: no change.
    lo.data[(3 << 4) + 4] = 0x38;
    SimRng r4 = rng_seed(3);
    do_bone_stuff(&s3, 37, 5, 2, &layers, &r4, &h);
    CHECK_EQ(lo.data[(3 << 4) + 4], 0x38);
    SL_VEC_FREE(pres); SL_VEC_FREE(lo);
}

static void test_age_plant(void) {
    ByteVec lo, pc;
    bytevec_init(&lo, 256);
    bytevec_init(&pc, 256);
    CellLayers layers; CellLayers_init(&layers);
    layers.cell_lo.p = lo.data; layers.cell_lo.n = lo.size;
    layers.plant_cell.p = pc.data; layers.plant_cell.n = pc.size;
    uint8_t plant[0x26] = {0};
    EngineLoopHooks h; EngineLoopHooks_init(&h);
    int deaths = 0, kills = 0;
    LoopCtx ctx; loop_ctx_init(&ctx);
    ctx.deaths = &deaths; ctx.kills = &kills;
    h.death_in_species.fn = cb_death_check3;
    h.death_in_species.ctx = &ctx;
    h.kill_off_orgot.fn = cb_kill; h.kill_off_orgot.ctx = &ctx;
    EngineLoopState s; EngineLoopState_init(&s);
    s.the_season = 0x40;
    s.sim_tick_plant_stage = 0x40;
    s.bg_plant_rad_long_val = 0x10000;  // radiation roll succeeds
    plant[0x24] = 0x40;
    plant[0x16] = 10;
    plant[0x17] = 0xab;  // high byte preserved
    plant[0x21] = 20;
    plant[9] = 5;
    plant[8] = 0x05;
    pc.data[10] = 0x40 | 3;
    SimRng r = rng_seed(1);
    age_the_plant(&s, 2, 1, 10, plant, NULL, &layers, &r, &h);
    CHECK_EQ(plant[0x16], 11);
    CHECK_EQ(plant[0x17], 0xab);
    CHECK_EQ(plant[9], 6);
    CHECK_EQ(deaths + kills, 0);
    // Season bits 0x40 != season-0x40 (0): no stage advance.
    CHECK_EQ(s.sim_tick_plant_stage, 0x40);

    // Advance: season 0x80, bits 0x40, stage 0x40 -> 0x60.
    s.the_season = 0x80;
    SimRng r2 = rng_seed(1);
    age_the_plant(&s, 2, 1, 10, plant, NULL, &layers, &r2, &h);
    CHECK_EQ(s.sim_tick_plant_stage, 0x60);
    CHECK_EQ(pc.data[10] & 0x60, 0x60);
    CHECK_EQ(plant[8] & 0x0c, 8);  // bit2 -> bit3, bits1-2 clear
    CHECK_EQ(lo.data[10] & 4, 4);

    // Old-age death: lifespan byte below age, not 0xff.
    plant[0x24] = 0x80;
    plant[0x16] = 30;
    plant[0x21] = 20;
    s.sim_tick_alive = 1;
    SimRng r3 = rng_seed(1);
    age_the_plant(&s, 2, 1, 10, plant, NULL, &layers, &r3, &h);
    CHECK_EQ(deaths, 1);
    CHECK_EQ(kills, 1);
    CHECK_EQ(s.sim_tick_alive, 0);
    // Lifespan 0xff never dies; age 0xff does not increment.
    plant[0x21] = 0xff;
    plant[0x16] = 0xff;
    s.sim_tick_alive = 1;
    SimRng r4 = rng_seed(1);
    age_the_plant(&s, 2, 1, 10, plant, NULL, &layers, &r4, &h);
    CHECK_EQ(kills, 1);
    CHECK_EQ(plant[0x16], 0xff);
    SL_VEC_FREE(lo); SL_VEC_FREE(pc);
}

static void test_plant_seasonal(void) {
    ByteVec lo, pc;
    bytevec_init(&lo, 64);
    bytevec_init(&pc, 64);
    CellLayers layers; CellLayers_init(&layers);
    layers.cell_lo.p = lo.data; layers.cell_lo.n = lo.size;
    layers.plant_cell.p = pc.data; layers.plant_cell.n = pc.size;
    uint8_t plant[0x26] = {0};
    EngineLoopHooks h; EngineLoopHooks_init(&h);
    int sprouts = 0, drops = 0;
    LoopCtx ctx; loop_ctx_init(&ctx);
    ctx.sprouts = &sprouts; ctx.drops = &drops;
    h.sprout_plant.fn = cb_sprout; h.sprout_plant.ctx = &ctx;
    h.drop_leaves.fn = cb_drop_leaves; h.drop_leaves.ctx = &ctx;
    EngineLoopState s; EngineLoopState_init(&s);
    s.the_season = 0x80;
    plant[0x24] = 0x80;
    s.sim_tick_plant_stage = 0x20;
    plant_seasonal(&s, 5, plant, NULL, 1, 1, &layers, &h);
    CHECK_EQ(sprouts, 1);
    plant[0x24] = 0xc0;  // season+0x40
    s.sim_tick_plant_stage = 0x40;
    plant_seasonal(&s, 5, plant, NULL, 1, 1, &layers, &h);
    CHECK_EQ(drops, 1);
    s.sim_tick_plant_stage = 0x60;
    plant_seasonal(&s, 5, plant, NULL, 1, 1, &layers, &h);
    CHECK_EQ(drops, 2);  // stage 0x60 also drops at season+0x40
    plant[0x24] = 0x40;  // season-0x40: back to stage 0x40
    pc.data[5] = 0x60;
    plant_seasonal(&s, 5, plant, NULL, 1, 1, &layers, &h);
    CHECK_EQ(s.sim_tick_plant_stage, 0x40);
    CHECK_EQ(pc.data[5] & 0x60, 0x40);
    // Invalid season / stage: silent.
    s.the_season = 0x20;
    plant_seasonal(&s, 5, plant, NULL, 1, 1, &layers, &h);
    s.the_season = 0x80;
    s.sim_tick_plant_stage = 0x10;
    plant_seasonal(&s, 5, plant, NULL, 1, 1, &layers, &h);
    CHECK_EQ(sprouts + drops, 3);
    SL_VEC_FREE(lo); SL_VEC_FREE(pc);
}

static void test_make_older(void) {
    ByteVec lo, pc, ac;
    bytevec_init(&lo, 64);
    bytevec_init(&pc, 64);
    bytevec_init(&ac, 64);
    CellLayers layers; CellLayers_init(&layers);
    layers.cell_lo.p = lo.data; layers.cell_lo.n = lo.size;
    layers.plant_cell.p = pc.data; layers.plant_cell.n = pc.size;
    layers.animal_cell.p = ac.data; layers.animal_cell.n = ac.size;
    uint8_t m[0x26] = {0};
    EngineLoopHooks h; EngineLoopHooks_init(&h);
    int deaths = 0, kills = 0, gest_calls = 0;
    int16_t last_cause = 0;
    LoopCtx ctx; loop_ctx_init(&ctx);
    ctx.deaths = &deaths; ctx.kills = &kills;
    ctx.last_cause = &last_cause; ctx.gest_calls = &gest_calls;
    h.death_in_species.fn = cb_death_record;
    h.death_in_species.ctx = &ctx;
    h.kill_off_orgot.fn = cb_kill; h.kill_off_orgot.ctx = &ctx;
    h.compute_gest_grow_energy.fn = cb_gest;
    h.compute_gest_grow_energy.ctx = &ctx;
    EngineLoopState s; EngineLoopState_init(&s);
    s.sim_daily_fertile_age = 100;
    s.sim_daily_max_age = 200;
    s.sim_daily_old_age = 150;
    s.bg_rad_long_val = 0;  // radiation roll: 0 < rand -> no inc
    // Dry land, movement bits 4: habitat death cause 5.
    m[0x24] = 4;
    s.sim_tick_alive = 1;
    SimRng r = rng_seed(1);
    make_animal_older(&s, 5, m, NULL, &layers, &r, &h);
    CHECK_EQ(last_cause, 5);
    CHECK_EQ(kills, 1);
    CHECK_EQ(s.sim_tick_alive, 0);
    // Water, no swim bits, no plant: death.  With plant: survives.
    m[0x24] = 0;
    lo.data[5] = 0x40;
    m[0x24] = 2;  // bit1 set but no plant cell
    s.sim_tick_alive = 1;
    SimRng r2 = rng_seed(1);
    make_animal_older(&s, 5, m, NULL, &layers, &r2, &h);
    CHECK_EQ(kills, 2);
    pc.data[5] = 0x80;
    put_word(m, 0x16, 99);  // ages to fertile 100
    m[8] = 0x01;
    ac.data[5] = 0xff;
    s.sim_tick_alive = 1;
    SimRng r3 = rng_seed(1);
    make_animal_older(&s, 5, m, NULL, &layers, &r3, &h);
    CHECK_EQ(kills, 2);
    CHECK_EQ(gest_calls, 1);
    CHECK_EQ(m[8] & 0x0c, 4);
    CHECK_EQ(ac.data[5], 0xbf);
    // Max age: stage to old (8), or 0xc with gene bits 0xc.
    lo.data[5] = 0;
    m[0x24] = 0;
    put_word(m, 0x16, 199);
    m[8] = 0x05;
    m[0x23] = 0x0c;
    SimRng r4 = rng_seed(1);
    make_animal_older(&s, 5, m, NULL, &layers, &r4, &h);
    CHECK_EQ(m[8] & 0x0c, 0x0c);
    // Age word wrap.
    put_word(m, 0x16, 0xffff);
    SimRng r5 = rng_seed(1);
    make_animal_older(&s, 5, m, NULL, &layers, &r5, &h);
    CHECK_EQ(MemberView_age(&(MemberView){m}), 0);
    // Old-age mortality, gene bits 8: 0x7fff6/200 = 2621 > rand.
    s.sim_tick_animal_stage = 8;
    m[0x23] = 8;
    m[9] = 7;
    s.bg_rad_long_val = 0x10000;
    s.sim_tick_alive = 1;
    SimRng r6 = rng_seed(1);
    make_animal_older(&s, 5, m, NULL, &layers, &r6, &h);
    CHECK_EQ(last_cause, 3);
    CHECK_EQ(s.sim_tick_alive, 0);
    CHECK_EQ(m[9], 8);  // radiation still runs after the kill
    (void)deaths;
    SL_VEC_FREE(lo); SL_VEC_FREE(pc); SL_VEC_FREE(ac);
}

static void test_gestation(void) {
    uint8_t m[0x26] = {0};
    uint8_t inner[0x3a] = {0};
    EngineLoopHooks h; EngineLoopHooks_init(&h);
    int births = 0, sounds = 0, common = 0, forget = 0;
    LoopCtx ctx; loop_ctx_init(&ctx);
    ctx.births = &births; ctx.sounds = &sounds;
    ctx.common = &common; ctx.forget = &forget;
    h.try_birth.fn = cb_try_birth; h.try_birth.ctx = &ctx;
    h.play_sound.fn = cb_play_sound; h.play_sound.ctx = &ctx;
    h.set_common_state.fn = cb_set_common;
    h.set_common_state.ctx = &ctx;
    h.forget_fathers.fn = cb_forget; h.forget_fathers.ctx = &ctx;
    EngineLoopState s; EngineLoopState_init(&s);
    ctx.s = &s;
    s.sim_tick_animal_ptr = inner;
    s.cols_exp = 4;
    inner[0x26] = 4;   // gestation time (4+1)*2 = 10
    inner[0x28] = 1;   // female
    m[0x23] = 1;       // 2 children
    // Non-adult stage zeroes the counter.
    s.sim_tick_animal_stage = 0;
    put_word(inner, 4, 7);
    SimRng r = rng_seed(1);
    do_animal_gestation(&s, m, 50, 2, 3, 0, &r, &h);
    CHECK_EQ(InnerView_gestation(&(InnerView){inner}), 0);
    // Counter increments by 16>>life_span_exp.
    s.sim_tick_animal_stage = 4;
    s.life_span_exp = 2;
    put_word(inner, 4, 3);
    SimRng r2 = rng_seed(1);
    do_animal_gestation(&s, m, 50, 2, 3, 0, &r2, &h);
    CHECK_EQ(InnerView_gestation(&(InnerView){inner}), 7);
    // Birth: counter >= time, 2 children, reset, sound, common.
    put_word(inner, 4, 10);
    s.sim_tick_make_move = 1;
    SimRng r3 = rng_seed(1);
    do_animal_gestation(&s, m, 50, 2, 3, 0, &r3, &h);
    CHECK_EQ(births, 2);
    CHECK_EQ(sounds, 1);
    CHECK_EQ(common, 1);
    CHECK_EQ(forget, 1);
    CHECK_EQ(s.sim_tick_make_move, 0);
    CHECK_EQ(InnerView_gestation(&(InnerView){inner}), 0);
    // last_birth_err: early return, counter un-reset.
    h.try_birth.fn = cb_try_birth_err; h.try_birth.ctx = &ctx;
    put_word(inner, 4, 12);
    SimRng r4 = rng_seed(1);
    do_animal_gestation(&s, m, 50, 2, 3, 0, &r4, &h);
    CHECK_EQ(InnerView_gestation(&(InnerView){inner}), 12);
    CHECK_EQ(common, 1);
}

static void test_health(void) {
    uint8_t m[0x26] = {0};
    EngineLoopHooks h; EngineLoopHooks_init(&h);
    EngineLoopState s; EngineLoopState_init(&s);
    s.toxin_health_cost = 10;
    s.old_age_health_cost = 5;
    s.crowding_health_cost = 7;
    put_word(m, 0x0a, 1000);
    m[8] = 0x09;  // alive + old stage
    s.nabes_toxin = 1;
    s.nabes_empty = 0;
    SimRng r = rng_seed(1);
    compute_tick_health(&s, m, 50, &r, &h);
    CHECK_EQ(MemberView_health(&(MemberView){m}), 1000 - 40 - 5 - 7);
    // Underflow clamp to 0.
    put_word(m, 0x0a, 10);
    SimRng r2 = rng_seed(1);
    compute_tick_health(&s, m, 50, &r2, &h);
    CHECK_EQ(MemberView_health(&(MemberView){m}), 0);
    // Plague spread: direction starts QRandom&7 = 41&7 = 1 (N),
    // table allows only dir 2, so it steps to NE (cell-cols_m1).
    EngineLoopState s2; EngineLoopState_init(&s2);
    s2.cols = 16;
    s2.cols_m1 = 15;
    s2.cols_p1 = 17;
    s2.plague_or_std = 1;
    s2.plague_health_cost = 3;
    s2.nabes_not_cliff_alt = 0xff;
    s2.nabes_no_animal = 0;
    s2.nabes_empty = 1;
    { static const uint8_t t[8] = {0, 0, 4, 0, 0, 0, 0, 0};
      memcpy(s2.direction_bit_table, t, sizeof t); }
    uint8_t found[0x26] = {0};
    int32_t found_cell = -1;
    int sounds = 0;
    LoopCtx ctx; loop_ctx_init(&ctx);
    ctx.found_cell = &found_cell; ctx.found = found;
    ctx.sounds = &sounds;
    h.find_animal_at_cell.fn = cb_find_animal;
    h.find_animal_at_cell.ctx = &ctx;
    h.play_sound.fn = cb_play_sound; h.play_sound.ctx = &ctx;
    put_word(m, 0x0a, 500);
    m[8] = 0x03;  // alive + STD bit
    SimRng r3 = rng_seed(1);  // QRandom 41, Random 18467 (&0x7f=35)
    compute_tick_health(&s2, m, 50, &r3, &h);
    CHECK_EQ(found_cell, 50 - 15);
    CHECK_EQ(MemberView_health(&(MemberView){m}), 497);
    CHECK_EQ(found[8] & 2, 0);  // roll 35 >= 10: no spread
    CHECK_EQ(sounds, 0);
    // Mutagen radiation: shift 18-2-2 = 14, roll succeeds.
    s2.plague_or_std = 0;
    s2.nabes_mutagen = 1;
    s2.ticks_per_day_exp = 2;
    s2.life_span_exp = 2;
    m[9] = 0xfe;
    SimRng r4 = rng_seed(1);
    compute_tick_health(&s2, m, 50, &r4, &h);
    CHECK_EQ(m[9], 0xff);
    SimRng r5 = rng_seed(1);
    compute_tick_health(&s2, m, 50, &r5, &h);
    CHECK_EQ(m[9], 0xff);  // capped
}

static void test_weight(void) {
    uint8_t m[0x26] = {0};
    uint8_t inner[0x3a] = {0};
    // Mode != 0, no inner: base 10+20+30=60, height 16 ->
    // (16*60)>>8 = 3, +3>>3 = 3.
    m[0x1c] = 10;
    m[0x1d] = 20;
    m[0x1e] = 30;
    m[0x1f] = 16;
    CHECK_EQ(compute_weight(m, NULL, 1, 0), 3);
    // Zero result becomes 1 in this mode.
    uint8_t z[0x26] = {0};
    CHECK_EQ(compute_weight(z, NULL, 1, 0), 1);
    // Mode 0, no inner: base (2560+2560+2560)>>8 = 30;
    // member[0x15]=16: scaled (16*30)>>8=1; gest word 0x12=32,
    // height 16: term ((16*32)/16)>>1 = 16; result 0+16 = 16.
    // Stage 0x20: 16-4=12.  Stage 0x40: 16+2=18.
    put_word(m, 0x0a, 2560);
    put_word(m, 0x0c, 2560);
    put_word(m, 0x10, 2560);
    put_word(m, 0x12, 32);
    m[0x15] = 16;
    CHECK_EQ(compute_weight(m, NULL, 0, 0), 16);
    CHECK_EQ(compute_weight(m, NULL, 0, 0x20), 12);
    CHECK_EQ(compute_weight(m, NULL, 0, 0x40), 18);
    // With inner, female: adjusted = 30 + (popcount(0xf)=4*30>>3=15)
    // + (inner[0x2a]=0) = 45; scaled (16*45)>>8 = 2;
    // gest 32 - inner[0x12]=8 -> 24; term ((16*24)/16)>>1 = 12;
    // pregnancy (inner[4]=5 * 8) / gest_time((4+1)*2=10) = 4;
    // result (2>>1)+12+4 = 17.
    m[0x24] = 0x0f;
    inner[0x28] = 1;
    inner[0x26] = 4;
    put_word(inner, 0x12, 8);
    put_word(inner, 4, 5);
    CHECK_EQ(compute_weight(m, inner, 0, 0), 17);
    // Mode != 0 with inner female: base 60, adjusted 60+(4*60>>3=30)
    // = 90; result (16*90)>>8 = 5; children 1<<1=2 (m[0x23]=1),
    // gest pct inner[0x27]=16>>2=4: gest ((5*2)*4)>>8 = 0 stored.
    m[0x23] = 1;
    inner[0x27] = 16;
    CHECK_EQ(compute_weight(m, inner, 1, 0), 5);
    CHECK_EQ(InnerView_word_at(&(InnerView){inner}, 0x12), 0);
    // Gender 0 in mode 1: inner[0x12] zeroed, no addition.
    inner[0x28] = 0;
    put_word(inner, 0x12, 99);
    CHECK_EQ(compute_weight(m, inner, 1, 0), 5);
    CHECK_EQ(InnerView_word_at(&(InnerView){inner}, 0x12), 0);
}

static void test_neighborhood(void) {
    // 16x16 map, centre cell 8*16+8 = 136.
    ByteVec pres, lo, pc, ac, trail;
    bytevec_init(&pres, 256); bytevec_init(&lo, 256);
    bytevec_init(&pc, 256); bytevec_init(&ac, 256);
    bytevec_init(&trail, 256);
    CellLayers layers; CellLayers_init(&layers);
    layers.pres.p = pres.data; layers.pres.n = pres.size;
    layers.cell_lo.p = lo.data; layers.cell_lo.n = lo.size;
    layers.plant_cell.p = pc.data; layers.plant_cell.n = pc.size;
    layers.animal_cell.p = ac.data; layers.animal_cell.n = ac.size;
    layers.trail.p = trail.data; layers.trail.n = trail.size;
    EngineLoopState s; EngineLoopState_init(&s);
    s.cols = 16;
    s.cols_m1 = 15;
    s.cols_p1 = 17;
    s.rows_m1 = 15;
    pres.data[136] = 0x10;        // centre altitude bits
    lo.data[136 - 17] = 0x40;     // NW water
    pres.data[136 - 16] = 1;      // N rock (presence 1)
    ac.data[136 - 15] = 0x80 | 3; // NE my species (index 3)
    pc.data[136 + 1] = 0x80;      // E seed (stage bits 0)
    pc.data[136 + 17] = 0xc0;     // SE plant
    pres.data[136 + 16] = 0x18;   // S altitude +8: higher
    pres.data[136 + 15] = 0x08;   // SW altitude -8: lower
    trail.data[136 - 1] = 0x20 | 5;  // W other-species trail
    get_animal_neighborhood(&s, 136, 8, 8, 3, &layers);
    CHECK_EQ(s.nabes_edge, 0);
    CHECK_EQ(s.nabes_water, 1);
    CHECK_EQ(s.nabes_rock, 2);
    CHECK_EQ(s.nabes_my_species, 4);
    CHECK_EQ(s.nabes_seed, 8);
    CHECK_EQ(s.nabes_plant, 0x10);
    CHECK_EQ(s.nabes_higher_alt, 0x20);
    CHECK_EQ(s.nabes_lower_alt, 0x40);
    CHECK_EQ(s.nabes_other_trail, 0x80);
    // Empty: all start 1; rock (2) and animal (4) toggle off.
    CHECK_EQ(s.nabes_empty, 0xff ^ 2 ^ 4);
    CHECK_EQ(s.nabes_no_animal, 0xff ^ 4);
    // Altitude 0 vs centre 0x10 is a cliff (-16) in every direction
    // except S (+8) and SW (-8): not-cliff = 0x20|0x40.
    CHECK_EQ(s.nabes_cliff_alt, 0xff ^ 0x20 ^ 0x40);
    CHECK_EQ(s.nabes_not_cliff_alt, 0x20 | 0x40);
    // Corner (0,0): edge bits NW|N|NE|W|SW = 0xc1|7 = 0xc7, and
    // off-map directions count as empty.
    get_animal_neighborhood(&s, 0, 0, 0, 3, &layers);
    CHECK_EQ(s.nabes_edge, 0xc7);
    CHECK_EQ(s.nabes_empty & 0xc7, 0xc7);
    SL_VEC_FREE(pres); SL_VEC_FREE(lo); SL_VEC_FREE(pc);
    SL_VEC_FREE(ac); SL_VEC_FREE(trail);
}

static void test_drivers(void) {
    // Cell loop: 16x16, ticks_per_day 1, one bone cell, one plant.
    ByteVec pres, lo, pc, ac, trail;
    bytevec_init(&pres, 256); bytevec_init(&lo, 256);
    bytevec_init(&pc, 256); bytevec_init(&ac, 256);
    bytevec_init(&trail, 256);
    CellLayers layers; CellLayers_init(&layers);
    layers.pres.p = pres.data; layers.pres.n = pres.size;
    layers.cell_lo.p = lo.data; layers.cell_lo.n = lo.size;
    layers.plant_cell.p = pc.data; layers.plant_cell.n = pc.size;
    layers.animal_cell.p = ac.data; layers.animal_cell.n = ac.size;
    layers.trail.p = trail.data; layers.trail.n = trail.size;
    uint8_t plant[0x26] = {0};
    PtrVec plant_ptrs; ptrvec_init(&plant_ptrs, 256, NULL);
    SpeciesArray leaf = {0};
    
    uint8_t species[64] = {0};
    leaf[2] = species;
    EngineLoopState s; EngineLoopState_init(&s);
    s.num_cells = 256;
    s.ticks_per_day = 1;
    s.cols = 16;
    s.cols_exp = 4;
    s.day = 0;
    s.day_of_season = 10;  // no ageing
    s.the_season = 0;
    plant[8] = 0;          // gate (0 ^ 0) & 3 == 0
    plant[0x24] = 0;
    pc.data[37] = 0x80 | 0x40 | 2;
    plant_ptrs.data[37] = plant;
    int metabolism = 0;
    EngineLoopHooks h; EngineLoopHooks_init(&h);
    LoopCtx ctx; loop_ctx_init(&ctx); ctx.metabolism = &metabolism;
    h.plant_metabolism.fn = cb_metabolism;
    h.plant_metabolism.ctx = &ctx;
    SimRng r = rng_seed(1);
    CHECK(run_cell_loop(&s, &layers, plant_ptrs.data, plant_ptrs.size, (const SpeciesArray *)&leaf, &r, &h));
    CHECK_EQ(metabolism, 1);
    CHECK_EQ(s.sim_tick_plant_stage, 0x40);

    // Animal tick loop: one species, two members (one dead),
    // population 1 stops after the live one is processed.
    uint8_t zoo_sp[64] = {0};
    put_word(zoo_sp, 4, 1);  // population dword low word
    SpeciesArray zoo = {0};
    
    MemberListNode *heads[32] = {0};
    
    // Species index is QRandom()&31 from seed 1: 41&31 = 9.
    zoo[9] = zoo_sp;
    ByteVec members; bytevec_init(&members, 2 * 0x26);
    uint8_t inner[0x3a] = {0};
    inner[2] = 8;              // y
    put_word(inner, 0, 8);  // x
    members.data[8] = 1;            // alive
    members.data[0x26 + 8] = 1;     // second also alive but unreached
    MemberListNode node; MemberListNode_init(&node);
    node.count = 2;
    node.members = members.data;
    heads[9] = &node;
    EngineLoopState s2; EngineLoopState_init(&s2);
    s2.cols = 16;
    s2.cols_m1 = 15;
    s2.cols_p1 = 17;
    s2.rows_m1 = 15;
    s2.cols_exp = 4;
    EngineLoopHooks h2; EngineLoopHooks_init(&h2);
    int energy = 0, songs = 0;
    LoopCtx ctx2; loop_ctx_init(&ctx2);
    ctx2.inner = inner; ctx2.energy = &energy; ctx2.songs = &songs;
    h2.inner_of.fn = cb_inner_of; h2.inner_of.ctx = &ctx2;
    h2.tick_energy.fn = cb_tick_energy; h2.tick_energy.ctx = &ctx2;
    h2.service_song.fn = cb_service_song;
    h2.service_song.ctx = &ctx2;
    SimRng r2 = rng_seed(1);
    CHECK(run_animal_loop(&s2, &layers, (const SpeciesArray *)&zoo, (MemberListNode *const (*)[32])&heads, false, &r2, &h2));
    CHECK_EQ(energy, 1);
    CHECK_EQ(songs, 1);
    CHECK_EQ(s2.sim_tick_animal_stage, 0);
    SL_VEC_FREE(pres); SL_VEC_FREE(lo); SL_VEC_FREE(pc);
    SL_VEC_FREE(ac); SL_VEC_FREE(trail);
    SL_VEC_FREE(plant_ptrs); SL_VEC_FREE(members);
}


// --- Session 5 lifts -------------------------------------------------
static void make_layers(ByteVec *pres, ByteVec *lo, ByteVec *pc,
                        ByteVec *ac, ByteVec *trail,
                        CellLayers *layers) {
    CellLayers_init(layers);
    layers->pres.p = pres->data; layers->pres.n = pres->size;
    layers->cell_lo.p = lo->data; layers->cell_lo.n = lo->size;
    layers->plant_cell.p = pc->data; layers->plant_cell.n = pc->size;
    layers->animal_cell.p = ac->data; layers->animal_cell.n = ac->size;
    layers->trail.p = trail->data; layers->trail.n = trail->size;
}
static void grid_state(EngineLoopState *s) {
    EngineLoopState_init(s);
    s->cols = 16;
    s->cols_m1 = 15;
    s->cols_p1 = 17;
    s->rows_m1 = 15;
    s->cols_exp = 4;
    s->num_cells = 256;
}
static uint16_t get_word(const uint8_t* p, size_t off) {
    return(uint16_t)(p[off] | (p[off + 1] << 8));
}
static uint32_t get_dword(const uint8_t* p, size_t off) {
    return get_word(p, off) |
           ((uint32_t)(get_word(p, off + 2)) << 16);
}

static void test_plant_neighborhood(void) {
    ByteVec pres, lo, pc, ac, trail;
    bytevec_init(&pres, 256); bytevec_init(&lo, 256);
    bytevec_init(&pc, 256); bytevec_init(&ac, 256);
    bytevec_init(&trail, 256);
    CellLayers layers; make_layers(&pres, &lo, &pc, &ac, &trail, &layers);
    EngineLoopState s; grid_state(&s);
    lo.data[136 - 17] = 0x40;   // NW water
    pres.data[136 - 16] = 3;    // N mutagen
    pres.data[136 + 1] = 4;     // E toxin
    s.nabes_edge = 0x80;   // stale W bit: never zeroed (verified)
    get_plant_neighborhood(&s, 136, 8, 8, &layers);
    CHECK_EQ(s.nabes_water, 1);
    CHECK_EQ(s.nabes_mutagen, 2);
    CHECK_EQ(s.nabes_toxin, 8);
    // Land everywhere except NW (water) and W (stale edge skip).
    CHECK_EQ(s.nabes_land, 0xff ^ 1 ^ 0x80);
    CHECK_EQ(s.nabes_edge, 0x80);
    // Corner accumulates edge bits on top of the stale byte.
    get_plant_neighborhood(&s, 0, 0, 0, &layers);
    CHECK_EQ(s.nabes_edge, 0x80 | 0xc1 | 7);
    CHECK_EQ(plant_size_bucket(0), 0);
    CHECK_EQ(plant_size_bucket(3), 1);
    CHECK_EQ(plant_size_bucket(4), 2);
    CHECK_EQ(plant_size_bucket(15), 2);
    CHECK_EQ(plant_size_bucket(16), 3);
    CHECK_EQ(plant_size_bucket(63), 3);
    CHECK_EQ(plant_size_bucket(64), 3);  // clamped (flagged)
    SL_VEC_FREE(pres); SL_VEC_FREE(lo); SL_VEC_FREE(pc);
    SL_VEC_FREE(ac); SL_VEC_FREE(trail);
}

static void test_death_and_kill(void) {
    uint8_t proto[1012] = {0};
    put_word(proto, 0x146, 2);  // category
    proto[0x3e1] = 3;
    proto[0x3e0] = 1;
    death_in_species(proto, 4, 2);
    CHECK_EQ(get_dword(proto, 0x4e + (2 * 6 + 4) * 4), 1);
    CHECK_EQ(get_word(proto, 0x37c + 3 * 2), 1);
    CHECK_EQ(get_word(proto, 0x250 + 1 * 2), 1);
    CHECK_EQ(get_dword(proto, 0xc6 + 2 * 4), 1);
    death_in_species(NULL, 0, 0);  // guarded

    ByteVec pres, lo, pc, ac, trail;
    bytevec_init(&pres, 256); bytevec_init(&lo, 256);
    bytevec_init(&pc, 256); bytevec_init(&ac, 256);
    bytevec_init(&trail, 256);
    CellLayers layers; make_layers(&pres, &lo, &pc, &ac, &trail, &layers);
    EngineLoopState s; grid_state(&s);
    s.plant_population = 5;
    s.animal_population = 3;
    s.world_population = 8;
    put_word(proto, 4, 5);
    uint8_t plant[0x26] = {0};
    plant[8] = 1;
    EngineLoopHooks h; EngineLoopHooks_init(&h);
    kill_off_orgot(&s, proto, plant, true, &h);
    CHECK_EQ(s.plant_population, 4);
    CHECK_EQ(s.world_population, 7);
    CHECK_EQ(species_population(proto), 4);
    CHECK_EQ(plant[8], 0);
    // Double-kill guard: no further decrement.
    kill_off_orgot(&s, proto, plant, true, &h);
    CHECK_EQ(s.plant_population, 4);

    // Animal kill with cell stuff: bones appear on empty presence.
    uint8_t animal[0x26] = {0};
    animal[8] = 5;
    ac.data[136] = 0x80;
    kill_off_orgot_with_cell_stuff(&s, proto, animal, 136, false,
                                   &layers, NULL, 0, &h, true, true);
    CHECK_EQ(ac.data[136], 0);
    CHECK_EQ(pres.data[136] & 7, 5);
    CHECK_EQ(s.animal_population, 2);
    // Plant seed kill: seed count decrements, cell/ptrs cleared.
    uint8_t seed[0x26] = {0};
    seed[8] = 0x11;
    pc.data[37] = 0x80;
    PtrVec ptrs; ptrvec_init(&ptrs, 256, NULL);
    ptrs.data[37] = seed;
    put_word(proto, 8, 2);
    kill_off_orgot_with_cell_stuff(&s, proto, seed, 37, true,
                                   &layers, ptrs.data, ptrs.size,
                                   &h, true, true);
    CHECK_EQ(pc.data[37], 0);
    CHECK(ptrs.data[37] == NULL);
    CHECK_EQ(get_word(proto, 8), 1);
    SL_VEC_FREE(pres); SL_VEC_FREE(lo); SL_VEC_FREE(pc);
    SL_VEC_FREE(ac); SL_VEC_FREE(trail);
    SL_VEC_FREE(ptrs);
}

static void test_sprout_and_drop(void) {
    ByteVec pres, lo, pc, ac, trail;
    bytevec_init(&pres, 256); bytevec_init(&lo, 256);
    bytevec_init(&pc, 256); bytevec_init(&ac, 256);
    bytevec_init(&trail, 256);
    CellLayers layers; make_layers(&pres, &lo, &pc, &ac, &trail, &layers);
    uint8_t proto[1012] = {0};
    PtrVec ptrs; ptrvec_init(&ptrs, 256, NULL);
    EngineLoopHooks h; EngineLoopHooks_init(&h);
    // Habitat 0 (aquatic) in water, stage 0x20: sprout.
    {
        EngineLoopState s; grid_state(&s);
        s.sim_tick_plant_stage = 0x20;
        uint8_t plant[0x26] = {0};
        plant[8] = 1;
        plant[0x22] = 0;
        plant[0x24] = 0;
        lo.data[136] = 0x40;
        pc.data[136] = 0x80 | 0x20;
        ptrs.data[136] = plant;
        SimRng r = rng_seed(1);
        sprout_plant(&s, 136, plant, proto, 8, 8, &layers, ptrs.data, ptrs.size, &r, &h);
        CHECK_EQ(pc.data[136] & 0x60, 0x60);
        CHECK_EQ(s.sim_tick_plant_stage, 0x60);
        lo.data[136] = 0;
    }
    // Habitat 0 on dry land: immediate death (cause 2).
    {
        EngineLoopState s; grid_state(&s);
        s.sim_tick_plant_stage = 0x20;
        s.plant_population = 1;
        s.world_population = 1;
        uint8_t plant[0x26] = {0};
        plant[8] = 1;
        pc.data[136] = 0x80 | 0x20;
        ptrs.data[136] = plant;
        int cause = -1;
        LoopCtx ctx; loop_ctx_init(&ctx); ctx.cause = &cause;
        h.death_in_species.fn = cb_death_cause;
        h.death_in_species.ctx = &ctx;
        SimRng r = rng_seed(1);
        sprout_plant(&s, 136, plant, proto, 8, 8, &layers, ptrs.data, ptrs.size, &r, &h);
        CHECK_EQ(cause, 2);
        CHECK_EQ(plant[8], 0);
        lo.data[136] = 0;
        h.death_in_species.fn = NULL; h.death_in_species.ctx = NULL;
    }
    // Soil gate: habitat 0x10, depth 1 (lo 0, hi 5), gene23 3 ok,
    // gene23 10 fails into the health-loss roll.
    for (int gene_i = 0; gene_i < 2; ++gene_i) { int gene = gene_i == 0 ? 3 : 10;
        EngineLoopState s; grid_state(&s);
        s.sim_tick_plant_stage = 0x20;
        s.no_sprout_health_loss = 0;  // loss 0: survives failure
        uint8_t plant[0x26] = {0};
        plant[8] = 1;
        plant[0x22] = 0x10;
        plant[0x23] = (uint8_t)(gene);
        put_word(plant, 0x0a, 1000);
        lo.data[152] = 1 << 3;  // depth 1 at even pair below row 8
        pc.data[136] = 0x80 | 0x20;
        ptrs.data[136] = plant;
        SimRng r = rng_seed(1);
        sprout_plant(&s, 136, plant, proto, 8, 8, &layers, ptrs.data, ptrs.size, &r, &h);
        if (gene == 3)
            CHECK_EQ(pc.data[136] & 0x60, 0x60);
        else
            CHECK_EQ(pc.data[136] & 0x60, 0x20);
        CHECK_EQ(plant[8] & 1, 1);
    }
    // Deciduous drop-leaves: stage 0x20, size halved at habitat 0x10.
    {
        EngineLoopState s; grid_state(&s);
        s.sim_tick_plant_stage = 0x40;
        uint8_t plant[0x26] = {0};
        plant[8] = 1 | 8;
        plant[0x22] = 0x11;
        put_word(plant, 0x14, 1000);
        pc.data[136] = 0x80 | 0x40;
        SimRng r = rng_seed(1);
        drop_leaves_check_soil(&s, 136, plant, 8, 8, proto, &layers, ptrs.data, ptrs.size, &r, &h);
        CHECK_EQ(pc.data[136] & 0x60, 0x20);
        CHECK_EQ(get_word(plant, 0x14), 500);
        CHECK_EQ(plant[8] & 8, 0);
    }
    SL_VEC_FREE(pres); SL_VEC_FREE(lo); SL_VEC_FREE(pc);
    SL_VEC_FREE(ac); SL_VEC_FREE(trail);
    SL_VEC_FREE(ptrs);
}

static void test_spread_and_pollinate(void) {
    ByteVec pres, lo, pc, ac, trail;
    bytevec_init(&pres, 256); bytevec_init(&lo, 256);
    bytevec_init(&pc, 256); bytevec_init(&ac, 256);
    bytevec_init(&trail, 256);
    CellLayers layers; make_layers(&pres, &lo, &pc, &ac, &trail, &layers);
    EngineLoopState s; grid_state(&s);
    uint8_t proto[1012] = {0};
    uint8_t plant[0x26] = {0};
    plant[8] = 1;
    EngineLoopHooks h; EngineLoopHooks_init(&h);
    int drops = 0;
    LoopCtx ctx; loop_ctx_init(&ctx); ctx.drops = &drops;
    h.drop_a_seed.fn = cb_drop_seed; h.drop_a_seed.ctx = &ctx;
    SimRng r = rng_seed(7);
    spread_seeds(&s, 8, 8, 4, plant, 0, 0, proto, &layers, &r, &h);
    CHECK_EQ(drops, 0);  // count 0: attempt cap 0, immediate return
    spread_seeds(&s, 8, 8, 4, plant, 1, 0, proto, &layers, &r, &h);
    CHECK_EQ(drops, 1);

    // Pollinate: every cell a valid mate.
    uint8_t mate[0x26] = {0};
    mate[8] = 1;
    mate[0x22] = 0x80;
    PtrVec ptrs; ptrvec_init(&ptrs, 256, mate);
    for (size_t i = 0; i < pc.size; ++i) pc.data[i] = 0x80 | 0x40;
    int pollinations = 0;
    ctx.pollinations = &pollinations;
    h.try_plant_pollination.fn = cb_pollinate;
    h.try_plant_pollination.ctx = &ctx;
    find_pollinate_mate_fast(&s, 8, 8, 4, 1, proto, plant, 0, &layers, ptrs.data, ptrs.size, &r, &h);
    CHECK_EQ(pollinations, 1);
    find_pollinate_mate_fast(&s, 8, 8, 4, 0, proto, plant, 0, &layers, ptrs.data, ptrs.size, &r, &h);
    CHECK_EQ(pollinations, 1);  // count 0: cap 0
    SL_VEC_FREE(pres); SL_VEC_FREE(lo); SL_VEC_FREE(pc);
    SL_VEC_FREE(ac); SL_VEC_FREE(trail);
    SL_VEC_FREE(ptrs);
}

static void test_plant_metabolism(void) {
    ByteVec pres, lo, pc, ac, trail;
    bytevec_init(&pres, 256); bytevec_init(&lo, 256);
    bytevec_init(&pc, 256); bytevec_init(&ac, 256);
    bytevec_init(&trail, 256);
    CellLayers layers; make_layers(&pres, &lo, &pc, &ac, &trail, &layers);
    uint8_t proto[1012] = {0};
    PtrVec ptrs; ptrvec_init(&ptrs, 256, NULL);
    EngineLoopHooks h; EngineLoopHooks_init(&h);
    // Hand-computed case (see notes/engine_wiring.md): health 2048
    // of cap 4096, land sun, healing water-halved, growth large.
    {
        EngineLoopState s; grid_state(&s);
        s.days_per_year_exp = 4;
        s.plant_food_factor = 8;
        s.plant_evap_factor = 2;
        s.sun_factor = 100;
        s.water_sun_factor = 50;
        s.max_plant_health_gain = 16384;
        s.sim_tick_cell_temp = 3;   // temp factor 4
        s.sim_tick_cell_moist = 5;
        s.sim_tick_plant_stage = 0x60;
        uint8_t plant[0x26] = {0};
        plant[8] = 1;
        plant[0x17] = 0x10;
        plant[0x1c] = 0x10;
        plant[0x1d] = 0x10;
        plant[0x1e] = 0x10;
        plant[0x1f] = 0x20;
        plant[0x23] = 0x20;
        put_word(plant, 0x0a, 2048);
        put_word(plant, 0x0c, 0x400);
        put_word(plant, 0x10, 0x400);
        put_word(plant, 0x14, 0x400);
        pc.data[136] = 0x80 | 0x60;
        ptrs.data[136] = plant;
        SimRng r = rng_seed(1);
        plant_metabolism(&s, 136, plant, proto, 8, 8, 0, &layers, ptrs.data, ptrs.size, &r, &h);
        CHECK_EQ(get_word(plant, 0x0a), 3072);
        CHECK_EQ(get_word(plant, 0x10), 1280);
        CHECK_EQ(get_word(plant, 0x14), 1536);
        CHECK_EQ(get_word(plant, 0x0c), 0x1000);
        CHECK_EQ(plant[8] & 1, 1);
    }
    // Toxin clamp to zero health with cap 0: death cause 2.
    {
        EngineLoopState s; grid_state(&s);
        s.plant_toxin_cost = 200;
        s.sim_tick_plant_stage = 0x40;
        s.plant_population = 1;
        s.world_population = 1;
        uint8_t plant[0x26] = {0};
        plant[8] = 1;
        plant[0x1e] = 0;  // cap 0: no healing
        put_word(plant, 0x0a, 100);
        pres.data[136 - 16] = 4;  // toxin north
        pc.data[136] = 0x80 | 0x40;
        ptrs.data[136] = plant;
        int cause = -1;
        LoopCtx ctx; loop_ctx_init(&ctx); ctx.cause = &cause;
        h.death_in_species.fn = cb_death_cause;
        h.death_in_species.ctx = &ctx;
        SimRng r = rng_seed(1);
        plant_metabolism(&s, 136, plant, proto, 8, 8, 0, &layers, ptrs.data, ptrs.size, &r, &h);
        CHECK_EQ(cause, 2);
        CHECK_EQ(plant[8], 0);
        pres.data[136 - 16] = 0;
    }
    SL_VEC_FREE(pres); SL_VEC_FREE(lo); SL_VEC_FREE(pc);
    SL_VEC_FREE(ac); SL_VEC_FREE(trail);
    SL_VEC_FREE(ptrs);
}

static void test_tick_energy(void) {
    ByteVec pres, lo, pc, ac, trail;
    bytevec_init(&pres, 256); bytevec_init(&lo, 256);
    bytevec_init(&pc, 256); bytevec_init(&ac, 256);
    bytevec_init(&trail, 256);
    CellLayers layers; make_layers(&pres, &lo, &pc, &ac, &trail, &layers);
    uint8_t proto[1012] = {0};
    PtrVec ptrs; ptrvec_init(&ptrs, 256, NULL);
    // Direction choice: preferred hit consumes no RNG.
    {
        SimRng r = rng_seed(1);
        CHECK_EQ(choose_nabes_direction(0x08, 3, &r), 3);
        SimRng probe = rng_seed(1);
        CHECK_EQ(SimRng_q_random(&r), SimRng_q_random(&probe));
        CHECK_EQ(choose_nabes_direction(0x01, 3, &r), 0);
        CHECK_EQ(choose_nabes_direction(0, 3, &r), -1);
    }
    // Hand-computed accounting + filter-food dispatch.
    {
        EngineLoopState s; grid_state(&s);
        s.ticks_per_day_exp = 5;
        s.healing_cost_exp = 1;
        s.growth_units_per_tick = 7;
        s.growth_units_no_inc = 200;
        s.sim_tick_animal_stage = 0;
        s.sim_tick_make_move = 1;
        s.nabes_empty = 0xff;
        uint8_t member[0x26] = {0};
        uint8_t inner[58] = {0};
        member[8] = 1;
        member[0x1c] = 4;
        member[0x1d] = 4;
        member[0x1e] = 4;  // cap 1024
        put_word(member, 0x0a, 800);
        put_word(member, 0x0c, 800);
        put_word(member, 0x10, 800);
        put_word(inner, 0x06, 1000);
        put_word(inner, 0x08, 500);
        put_word(inner, 0x0a, 1000);
        put_word(inner, 0x0c, 500);
        put_word(inner, 0x0e, 1000);
        put_word(inner, 0x10, 500);
        put_word(inner, 0x14, 320);  // baseline 11
        put_word(inner, 0x16, 100);  // growth cost low word
        inner[0x28] = 8;                    // filter-food bit
        s.sim_tick_animal_ptr = inner;
        EngineLoopHooks h; EngineLoopHooks_init(&h);
        int filter = 0;
        LoopCtx ctx; loop_ctx_init(&ctx); ctx.filter = &filter;
        h.eat_filter_food.fn = cb_filter;
        h.eat_filter_food.ctx = &ctx;
        SimRng r = rng_seed(1);
        compute_tick_energy(&s, member, proto, 136, 0, 8, 8, &layers, ptrs.data, ptrs.size, &r, &h);
        CHECK_EQ(s.food_ok_not, 1);
        CHECK_EQ(s.food_danger, 0);
        CHECK_EQ(s.water_danger, 0);
        CHECK_EQ(s.water_ok_not, 1);
        CHECK_EQ(s.baseline, 11);
        CHECK_EQ(get_word(member, 0x0a), 805);
        CHECK_EQ(inner[3], 7);
        CHECK_EQ(filter, 1);
        CHECK_EQ(get_word(member, 0x0c), 684);
        CHECK_EQ(get_word(member, 0x10), 684);
        CHECK_EQ(lo.data[136] & 2, 2);
    }
    // Starvation: available <= baseline, food limiting -> cause 0.
    {
        EngineLoopState s; grid_state(&s);
        s.ticks_per_day_exp = 5;
        s.animal_population = 1;
        s.world_population = 1;
        uint8_t member[0x26] = {0};
        uint8_t inner[58] = {0};
        member[8] = 1;
        member[0x1e] = 4;
        put_word(member, 0x0a, 1024);
        put_word(member, 0x0c, 100);
        put_word(member, 0x10, 800);
        put_word(inner, 0x14, 3200);  // baseline 101
        s.sim_tick_animal_ptr = inner;
        EngineLoopHooks h; EngineLoopHooks_init(&h);
        int cause = -1;
        LoopCtx ctx; loop_ctx_init(&ctx); ctx.cause = &cause;
        h.death_in_species.fn = cb_death_cause;
        h.death_in_species.ctx = &ctx;
        SimRng r = rng_seed(1);
        compute_tick_energy(&s, member, proto, 136, 0, 8, 8, &layers, ptrs.data, ptrs.size, &r, &h);
        CHECK_EQ(cause, 0);
        CHECK_EQ(member[8], 0);
        CHECK_EQ(s.animal_population, 0);
    }
    SL_VEC_FREE(pres); SL_VEC_FREE(lo); SL_VEC_FREE(pc);
    SL_VEC_FREE(ac); SL_VEC_FREE(trail);
    SL_VEC_FREE(ptrs);
}

int main(void) {
    test_percent();
    test_bone();
    test_age_plant();
    test_plant_seasonal();
    test_make_older();
    test_gestation();
    test_health();
    test_weight();
    test_neighborhood();
    test_drivers();
    test_plant_neighborhood();
    test_death_and_kill();
    test_sprout_and_drop();
    test_spread_and_pollinate();
    test_plant_metabolism();
    test_tick_energy();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
