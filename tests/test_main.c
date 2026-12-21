// Tests for lifted RNG / SIMINIT / SIMENG helpers.
// Expected values are hand-computed from the disassembly (see
// notes/lifting.md), not copied from the implementation.

#include <ctype.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/engine.h"
#include "../src/file_io.h"
#include "../src/rng.h"
#include "../src/sim_init.h"


static int failures = 0;
static int checks = 0;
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


typedef struct { int first; int second; } IntPair;
static void rec_history(void *ctx, int16_t a, int16_t b, int16_t c) {
    int *history_calls = (int *)ctx;
    ++*history_calls;
    CHECK_EQ(a, 0xff); CHECK_EQ(b, 0xff); CHECK_EQ(c, 0x2c);
}
static void alloc_map_cb(void *ctx) { *(bool *)ctx = true; }
static void delete_species_cb(void *ctx, int16_t i, int16_t k) {
    struct { IntPair *data; size_t size, cap; } *calls = ctx;
    IntPair p; p.first = i; p.second = k;
    SL_VEC_PUSH(*calls, p);
}
static void put16(uint8_t *animal, int off, int16_t v) { memcpy(&animal[off], &v, 2); }
static int16_t get16(const uint8_t *animal, int off) { int16_t v; memcpy(&v, &animal[off], 2); return v; }
static uint8_t height_gene_cb(void *ctx) { (void)ctx; return (uint8_t)20; }
static int16_t gest_size_cb(void *ctx) { (void)ctx; return (int16_t)56; }
static int16_t weight777_cb(void *ctx) { (void)ctx; return (int16_t)777; }
static int16_t weight555_cb(void *ctx) { (void)ctx; return (int16_t)555; }
static int16_t daylight_cb(void *ctx) { (void)ctx; return (int16_t)42; }
static int16_t rain_temp_cb(void *ctx, int16_t var, int16_t peak) {
    (void)ctx; return (int16_t)(var + peak);
}

static void test_crt_rand(void) {
    // Independent recomputation of seed = seed*214013 + 2531011,
    // return(seed>>16)&0x7fff, plus hard-coded sequences.
    const int16_t expect1[] = {41, 18467, 6334, 26500,
                                    19169, 15724, 11478, 29358};
    MsCrtRand r; MsCrtRand_init(&r);
    MsCrtRand_srand(&r, 1);
    for (size_t i = 0; i < sizeof expect1 / sizeof expect1[0]; ++i) CHECK_EQ(MsCrtRand_rand(&r), expect1[i]);

    const int16_t expect0[] = {38, 7719, 21238, 2437};
    MsCrtRand_srand(&r, 0);
    for (size_t i = 0; i < sizeof expect0 / sizeof expect0[0]; ++i) CHECK_EQ(MsCrtRand_rand(&r), expect0[i]);

    const int16_t expect42[] = {175, 400, 17869, 30056};
    MsCrtRand_srand(&r, 42);
    for (size_t i = 0; i < sizeof expect42 / sizeof expect42[0]; ++i) CHECK_EQ(MsCrtRand_rand(&r), expect42[i]);

    // Default seed is 1 (DGROUP:0x3944 file value).
    MsCrtRand fresh; MsCrtRand_init(&fresh);
    CHECK_EQ(MsCrtRand_rand(&fresh), 41);

    // srand takes only 16 bits: 0x10001 seeds identically to 1 via SimRng.
    SimRng a; SimRng_init(&a);
    SimRng b; SimRng_init(&b);
    SimRng_set_qrand_seed(&a, 1);
    SimRng_set_qrand_seed(&b, 0x10001);
    CHECK_EQ(SimRng_random(&a), SimRng_random(&b));
    CHECK_EQ(SimRng_get_qrand_seed(&b), 0x10001);  // full 32 bits recorded
}

static void test_qrandom(void) {
    // Hand-computed: r | ((r&4)<<13) as int16, r = seed-1 sequence.
    const int16_t expect[] = {41, 18467, -26434, -6268,
                                   19169, -17044, -21290, -3410};
    SimRng rng; SimRng_init(&rng);
    SimRng_set_qrand_seed(&rng, 1);
    for (size_t i = 0; i < sizeof expect / sizeof expect[0]; ++i) CHECK_EQ(SimRng_q_random(&rng), expect[i]);

    // Sign bit set iff bit 2 of raw result set; magnitude preserved.
    SimRng rng2; SimRng_init(&rng2);
    SimRng_set_qrand_seed(&rng2, 12345);
    MsCrtRand raw; MsCrtRand_init(&raw);
    MsCrtRand_srand(&raw, 12345);
    for (int i = 0; i < 1000; ++i) {
        int16_t raw_v = MsCrtRand_rand(&raw);
        int16_t q = SimRng_q_random(&rng2);
        CHECK_EQ(q & 0x7fff, raw_v);
        CHECK_EQ(q < 0, (raw_v & 4) != 0);
    }
}

static void test_qrand_and_srand8(void) {
    SimRng rng; SimRng_init(&rng);
    SimRng_set_qrand_seed(&rng, 1);
    // 100 * 41 / 32767 = 0; next 1000 * 18467 / 32767 = 563.
    CHECK_EQ(SimRng_q_rand(&rng, 100), 0);
    SimRng_set_qrand_seed(&rng, 1);
    CHECK_EQ(SimRng_q_rand(&rng, 1000), 41 * 1000 / 32767);
    SimRng_set_qrand_seed(&rng, 1);
    CHECK_EQ(SimRng_q_rand(&rng, 32767), 41);  // identity at n = RAND_MAX
    SimRng_set_qrand_seed(&rng, 1);
    CHECK_EQ(SimRng_s_rand8(&rng), 41 & 7);
    // Range: q_rand(n) in [0,n] for n>=0.
    SimRng_set_qrand_seed(&rng, 999);
    for (int i = 0; i < 1000; ++i) {
        int32_t v = SimRng_q_rand(&rng, 500);
        CHECK(v >= 0 && v <= 500);
    }
    // set_srand_seed does not update recorded seed.
    SimRng_set_qrand_seed(&rng, 77);
    SimRng_set_srand_seed(&rng, 5);
    CHECK_EQ(SimRng_get_qrand_seed(&rng), 77);
    MsCrtRand raw; MsCrtRand_init(&raw);
    MsCrtRand_srand(&raw, 5);
    CHECK_EQ(SimRng_random(&rng), MsCrtRand_rand(&raw));
    // make_rand_seed_from_time: low 16 bits.
    CHECK_EQ(make_rand_seed_from_time(0x12345678), 0x5678);
    CHECK_EQ(make_rand_seed_from_time(-1), -1);
}

static void test_tables(void) {
    SimState s; SimState_init(&s);
    build_num_ones_table(&s);
    CHECK_EQ(s.gNumOnesTable[0], 0);
    CHECK_EQ(s.gNumOnesTable[1], 1);
    CHECK_EQ(s.gNumOnesTable[0x55], 4);
    CHECK_EQ(s.gNumOnesTable[0xff], 8);
    for (int i = 0; i < 256; ++i)
        CHECK_EQ(s.gNumOnesTable[i], sl_popcount_u32((unsigned)(i)));

    initialize_move_weight_array(&s);
    const uint8_t expect_w[] = {0,1,1,2,1,2,2,3,1,2,2,3,2,3,3,4};
    for (int i = 0; i < 16; ++i) CHECK_EQ(s.gMovementWeightFactor[i], expect_w[i]);

    initialize_direction_bit_table(&s);
    for (int i = 0; i < 8; ++i) CHECK_EQ(s.gDirectionBitTable[i], 1 << i);

    s.gMapAltDitherHi[0] = 0xaa;
    s.gMapAltDitherLo[0] = 0xbb;
    initialize_dither_maps(&s);
    // Index 0 untouched by the original.
    CHECK_EQ(s.gMapAltDitherHi[0], 0xaa);
    CHECK_EQ(s.gMapAltDitherLo[0], 0xbb);
    const uint8_t hi[] = {0,0x66,0x36,0x63,0x33,0x33,0x73,0x63,
                               0x37,0x77,0x77,0x87,0x37,0x78,0xf8,0x8f};
    const uint8_t lo[] = {0,0x66,0x66,0x36,0x36,0x33,0x33,0x73,
                               0x73,0x73,0x77,0x77,0x87,0x87,0x87,0xf8};
    for (int i = 1; i < 16; ++i) {
        CHECK_EQ(s.gMapAltDitherHi[i], hi[i]);
        CHECK_EQ(s.gMapAltDitherLo[i], lo[i]);
    }
}

static void test_init_functions(void) {
    SimState s; SimState_init(&s);
    init_map_layer_sels(&s);
    CHECK_EQ(s.gMapHillOn, -1);
    CHECK_EQ(s.gMapFoodOn, -1);
    CHECK_EQ(s.gMapTempOn, 0);
    CHECK_EQ(s.gMapTrailOn, 0);

    init_sim(&s);
    CHECK_EQ(s.gHillEditOnBool, -1);
    CHECK_EQ(s.gBioEditTool, 0x270f);
    CHECK_EQ(s.gLifeOpsTool, 1);
    CHECK_EQ(s.gTime, 0);
    CHECK_EQ(s.gTheSeason, 0x80);
    CHECK_EQ(s.gYear, 0);
    CHECK_EQ(s.gDriveHiliteOrgot, 0);

    turn_off_disasters(&s);
    CHECK_EQ(s.gPlagueInProgress, 0);
    CHECK_EQ(s.gEndingFlood, 0);

    initialize_laws_of_physics(&s);
    CHECK_EQ(s.gTicksPerDayExp, 5);
    CHECK_EQ(s.gDaysPerYearExp, 4);
    CHECK_EQ(s.gToxinHealthCostExp, 8);
    CHECK_EQ(s.gSwimCostExp, 0);
    CHECK_EQ(s.gPlantFoodFactor, 10);
    CHECK_EQ(s.gAnimalFoodValueExp, 2);
    CHECK_EQ(s.gYearRainfallPeak, 0xc0);

    s.gDefsWords[0x66 / 2] = 1234;
    s.gDefsWords[0x64 / 2] = 567;
    init_some_common_stuff(&s);
    CHECK_EQ(s.gMusicOn, 0);
    CHECK_EQ(s.gSoundOn, 1);
    CHECK_EQ(s.gPauseSimCount, 50);
    CHECK_EQ(s.gPopulatePlaceNumber, 1234);
    CHECK_EQ(s.gMarchingMutantNum, 567);
    CHECK_EQ(s.gCGeneSelAnimal[0], 0x0e);
    CHECK_EQ(s.gCGeneSelAnimal[8], 0x0b);
    CHECK_EQ(s.gCGeneSelPlant[2], 3);
    CHECK_EQ(s.gRedGraphSel, 3);
    CHECK_EQ(s.gGreenGraphSel, 4);
    for (int i = 0; i < 32; ++i) CHECK_EQ(s.gMeatGeneOrder[i], i + 1);
    for (int i = 0; i < 9; ++i) CHECK_EQ(s.gLeafGeneOrder[i], i + 1);

    for (size_t i = 0; i < sizeof s.gHistEvent / sizeof s.gHistEvent[0]; ++i) s.gHistEvent[i] = 9;
    s.gHistEventNextToWrite = 7;
    erase_history(&s);
    for (size_t i = 0; i < sizeof s.gHistEvent / sizeof s.gHistEvent[0]; ++i) CHECK_EQ(s.gHistEvent[i], 0);
    CHECK_EQ(s.gHistEventNextToWrite, 0);
    CHECK_EQ(s.gRedrawCensus, 1);
}

static void test_set_difficulty(void) {
    SimState s; SimState_init(&s);
    int history_calls = 0;
    RecordHistoryFn rec; rec.fn = rec_history; rec.ctx = &history_calls;
    s.gDifficultyLevel = 0x842;  // easiest: zero move costs, food exp 4
    set_difficulty(&s, &rec);
    CHECK_EQ(s.gPlantFoodFactor, 8);
    CHECK_EQ(s.gPlantEvapFactor, 4);
    CHECK_EQ(s.gToxinHealthCostExp, 7);
    CHECK_EQ(s.gWalkCostExp, 0);
    CHECK_EQ(s.gAnimalFoodValueExp, 4);
    CHECK_EQ(history_calls, 0);  // gDataWordBe != 2

    s.gDifficultyLevel = 0x7ff;  // hardest listed
    set_difficulty(&s, &rec);
    CHECK_EQ(s.gToxinHealthCostExp, 10);
    CHECK_EQ(s.gFlyCostExp, 4);
    CHECK_EQ(s.gSwimCostExp, 3);
    CHECK_EQ(s.gPreGrowthCostExp, 9);

    s.gDifficultyLevel = 0x7fd;  // laws-of-physics case
    set_difficulty(&s, &rec);
    CHECK_EQ(s.gTicksPerDayExp, 5);
    CHECK_EQ(s.gPlantFoodFactor, 10);
    CHECK_EQ(s.gMutationExp, 4);
    CHECK_EQ(s.gAnimalFoodValueExp, 4);  // common tail overrides laws' 2

    // Unknown difficulty: no physics writes, but history check still runs.
    s.gDifficultyLevel = 0x1234;
    s.gPlantFoodFactor = 99;
    s.gDataWordBe = 2;
    set_difficulty(&s, &rec);
    CHECK_EQ(s.gPlantFoodFactor, 99);
    CHECK_EQ(history_calls, 1);
}

static void test_init_globals(void) {
    SimState s; SimState_init(&s);
    s.gSunMoonRadius = 100;
    SimRng rng; SimRng_init(&rng);
    bool alloc = false;
    AllocAMapFn alloc_fn; alloc_fn.fn = alloc_map_cb; alloc_fn.ctx = &alloc;
    init_globals(&s, &rng, NULL, NULL, &alloc_fn);
    CHECK(alloc);
    CHECK_EQ(s.gSunMoonRadius7, 70);
    CHECK_EQ(s.gSunMoonRadius11, 110);
    CHECK_EQ(s.gMapPixelsH, 512);
    CHECK_EQ(s.gMapPixelsV, 256);
    CHECK_EQ(s.gDifficultyLevel, 0x842);
    CHECK_EQ(s.gLastKnownDifficulty, 0x842);
    CHECK_EQ(s.gWalkCostExp, 0);        // via set_difficulty(0x842)
    CHECK_EQ(s.gAnimalFoodValueExp, 4);
    CHECK_EQ(s.gNumOnesTable[0xff], 8);
    CHECK_EQ(s.gDirectionBitTable[7], 0x80);
    CHECK_EQ(s.gMovementWeightFactor[15], 4);
    CHECK_EQ(s.gTheSelectedScenario, 6);
    CHECK_EQ(s.gLastCensusWindowOpen, 0x7e8);
    CHECK_EQ(s.cellLo, 0);
    // Seed was set from time: recorded seed is a sign-extended int16.
    CHECK(SimRng_get_qrand_seed(&rng) >= -32768 && SimRng_get_qrand_seed(&rng) <= 32767);
}

static void test_engine_helpers(void) {
    // Permutation is an involution and fixes bits outside {1,4,8,10}.
    for (uint32_t t = 0; t < 100000; ++t) {
        uint32_t p = permute_cell_index(t);
        CHECK_EQ(permute_cell_index(p), t);
        CHECK_EQ(p & ~0x0512u, t & ~0x0512u);
    }
    CHECK_EQ(permute_cell_index(0x2), 0x400);
    CHECK_EQ(permute_cell_index(0x400), 0x2);
    CHECK_EQ(permute_cell_index(0x10), 0x100);
    CHECK_EQ(permute_cell_index(0x100), 0x10);
    CHECK_EQ(clamp_cell_climate(-3), 0);
    CHECK_EQ(clamp_cell_climate(9), 7);
    CHECK_EQ(clamp_cell_climate(5), 5);

    // Adjust species genes: delete index 2 of 5 animal species.
    uint8_t g[8] = {0x20|0, 0x20|2, 0x20|3, 0x20|4,
                                     0x00|3, 0xe0|3, 0x20|1, 0x20|5};
    adjust_animal_species_g(&g, 2, 5);
    CHECK_EQ(g[0], 0x20|0);
    CHECK_EQ(g[1], 0);          // deleted reference zeroed
    CHECK_EQ(g[2], 0x20|2);     // decremented
    CHECK_EQ(g[3], 0x20|3);
    CHECK_EQ(g[4], 0x00|3);     // bit 0x20 clear: untouched (animal)
    CHECK_EQ(g[5], 0xe0|2);     // high bits preserved
    CHECK_EQ(g[6], 0x20|1);
    CHECK_EQ(g[7], 0x20|4);     // 5 decremented to 4, still in range

    uint8_t p[8] = {0x00|3, 0x20|3, 0x00|2, 0,0,0,0,0};
    adjust_plant_species_g(&p, 2, 5);
    CHECK_EQ(p[0], 0x00|2);
    CHECK_EQ(p[1], 0x20|3);     // bit set: untouched (plant)
    CHECK_EQ(p[2], 0);

    // DeleteAllSpecies order: count-1 .. 0, kind 1/2.
    SimState s; SimState_init(&s);
    s.gNumAnimalSpecies = 3;
    s.gNumPlantSpecies = 2;
    struct { IntPair *data; size_t size, cap; } calls = {0};
    DeleteASpeciesFn del_fn; del_fn.fn = delete_species_cb; del_fn.ctx = &calls;
    delete_all_species(&s, true, &del_fn);
    CHECK_EQ(calls.size, 3u);
    CHECK_EQ(calls.data[0].first, 2); CHECK_EQ(calls.data[2].first, 0);
    CHECK_EQ(calls.data[0].second, 1);
    SL_VEC_CLEAR(calls);
    delete_all_species(&s, false, &del_fn);
    CHECK_EQ(calls.size, 2u);
    CHECK_EQ(calls.data[0].second, 2);
    SL_VEC_FREE(calls);
}

static void test_make_animal_larger(void) {
    uint8_t animal[0x26] = {0};
    uint8_t species[8] = {0};
    species[3] = 10;
    put16(animal, 0x14, 100);
    AnimalGrowthIO io; AnimalGrowthIO_init(&io);
    io.animal = animal;
    io.species = species;
    io.stage = 0;
    io.fertile_age = 100;
    io.height_gene_val.fn = height_gene_cb; io.height_gene_val.ctx = NULL;
    io.gest_size_pct_gene_val.fn = gest_size_cb; io.gest_size_pct_gene_val.ctx = NULL;
    io.compute_weight.fn = weight777_cb; io.compute_weight.ctx = NULL;
    make_animal_larger(&io);
    // product=20*10=200; factor=200; scaled=200*200/100=400;
    // growth=(400>>8)+1=2; size=102; species[3] cleared; weight stored.
    CHECK_EQ(get16(animal, 0x14), 102);
    CHECK_EQ(species[3], 0);
    CHECK_EQ(get16(animal, 0x0e), 777);

    // Stage != 0: no growth, weight still recomputed.
    species[3] = 10;
    io.stage = 4;
    io.compute_weight.fn = weight555_cb; io.compute_weight.ctx = NULL;
    make_animal_larger(&io);
    CHECK_EQ(get16(animal, 0x14), 102);
    CHECK_EQ(species[3], 10);
    CHECK_EQ(get16(animal, 0x0e), 555);

    // Size cap: animal[0x15] > height gene -> size = height<<8.
    io.stage = 0;
    animal[0x15] = 30;
    make_animal_larger(&io);
    CHECK_EQ(get16(animal, 0x14), 20 << 8);
}

static void test_make_physics_consistent(void) {
    SimState s; SimState_init(&s);
    initialize_laws_of_physics(&s);
    s.gDifficultyLevel = 0x842;
    set_difficulty(&s, NULL);
    s.gNumCells = 10000;
    s.gPlantNumFactor = 0x3f;
    s.gAnimalNumFactor = 4;
    s.gErosionFactor = 0x7f;
    PhysicsHooks hooks; PhysicsHooks_init(&hooks);
    hooks.get_percent_daylight.fn = daylight_cb; hooks.get_percent_daylight.ctx = NULL;
    hooks.get_rain_temp_factor.fn = rain_temp_cb; hooks.get_rain_temp_factor.ctx = NULL;
    make_physics_consistent(&s, &hooks);
    CHECK_EQ(s.gDaysPerYear, 16);
    CHECK_EQ(s.gDaysPerYearM1, 15);
    CHECK_EQ(s.gDaysPerYearM1Div4, 12);
    CHECK_EQ(s.gTicksPerDay, 31);
    CHECK_EQ(s.gVernalEquinox, 4);
    CHECK_EQ(s.gSummerSolstice, 8);
    CHECK_EQ(s.gAutunmalEquinox, 12);
    CHECK_EQ(s.gPlantDeathOdds, 65535);
    CHECK_EQ(s.gNoSproutHealthLoss, 32767);
    CHECK_EQ(s.gGestationCostExp, 3);
    CHECK_EQ(s.gGrowthCostExp, 9);
    CHECK_EQ(s.gMaxPlantHealthGain, 16384);
    CHECK_EQ(s.gSwimCost, 22);
    CHECK_EQ(s.gWalkCost, 22);
    CHECK_EQ(s.gWalkUpCost, 43);
    CHECK_EQ(s.gMoveModeNRG[0], 0);
    CHECK_EQ(s.gMoveModeNRG[1], s.gFlyCost);
    CHECK_EQ(s.gMoveModeNRG[4], s.gSwimCost);
    CHECK_EQ(s.gToxinHealthCost, 5);
    CHECK_EQ(s.gPlantToxinHealthCost, 129);
    CHECK_EQ(s.gDLoss[0], 0x200 << 7);
    CHECK_EQ(s.gDLoss[7], 0x1c00 << 7);
    CHECK_EQ(s.gALoss[0], 0x1000);
    CHECK_EQ(s.gALoss[7], 0xc8);
    CHECK_EQ(s.gGrowthUnitsPerTick, 8);
    CHECK_EQ(s.gGrowthUnitsNoInc, 247);
    CHECK_EQ(s.gBgRadLongVal, 4080);
    CHECK_EQ(s.gBgPlantRadLongVal, 65280);
    CHECK_EQ(s.gMaxNumPlants, 2500);
    CHECK_EQ(s.gMaxNumAnimals, 400);
    CHECK_EQ(s.gDropSeedTickOdds, 2);
    CHECK_EQ(s.gSunFactor, 42);
    CHECK_EQ(s.gYearRainFactor, 0x3f + 0xc0);
    CHECK_EQ(s.gSoilBioMassFactors[0], 0);
    CHECK_EQ(s.gSoilBioMassFactors[1], 21);
    CHECK_EQ(s.gSoilBioMassFactors[2], 95);
    CHECK_EQ(s.gSoilClimateExt[0], 7);
    CHECK_EQ(s.gSoilClimateExt[4], 0);
    CHECK_EQ(s.gScoreFactor, 1);
    CHECK_EQ(s.gReplicateErrorOffset, 12);
    // Year derivation: time / (days * 2^ticks_exp).
    s.gTime = 16 * 32 * 3 + 5;
    make_physics_consistent(&s, &hooks);
    CHECK_EQ(s.gYear, 3);
}

static void test_file_io(void) {
    char buf1[] = "a\\nb\\tc\\\\d\\xe\\";
    // C++ literal above = a\nb\tc\\d\xe\  (single backslashes in memory)
    cvt_pascal_to_c_str(buf1);
    CHECK(strcmp(buf1, "a\nb\tc\\dxe\\") == 0); /* \x -> x (7:0x71ba) */
    CHECK(cvt_pascal_to_c_str(NULL) == NULL);
    char buf2[] = "plain";
    cvt_pascal_to_c_str(buf2);
    CHECK(strcmp(buf2, "plain") == 0);

    uint8_t color[128] = {0};
    color[0] = 0xf0; color[1] = 0x0f; color[2] = 0xff; color[3] = 0x00;
    color[4] = 0x10;
    uint8_t mono[32] = {0};
    cvt_species_color_icon2mono(color, mono);
    CHECK_EQ(mono[0], 0x9c);
    CHECK_EQ(mono[1], 0x80);
    uint8_t back[128] = {0};
    cvt_species_mono_icon2color(mono, back);
    CHECK_EQ(back[0], 0xf0);
    CHECK_EQ(back[1], 0x0f);
    CHECK_EQ(back[2], 0xff);
    CHECK_EQ(back[3], 0x00);
    CHECK_EQ(back[4], 0xf0);  // nibble value not preserved, only nonzero

    uint8_t hdr[128] = {0};
    CHECK(!is_simlife_file_header(hdr, sizeof hdr));
    memcpy(&hdr[69], "SMLS", 4);
    CHECK(is_simlife_file_header(hdr, sizeof hdr));
    CHECK(!is_simlife_file_header(hdr, 0x48));
    CHECK(!is_simlife_file_header(NULL, 128));
}

int main(void) {
    test_crt_rand();
    test_qrandom();
    test_qrand_and_srand8();
    test_tables();
    test_init_functions();
    test_set_difficulty();
    test_init_globals();
    test_engine_helpers();
    test_make_animal_larger();
    test_make_physics_consistent();
    test_file_io();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
