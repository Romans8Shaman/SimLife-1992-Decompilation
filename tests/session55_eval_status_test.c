/* Session 55: Evaluation status-phrase producer 10:0xe1be,
 * click-count message ptrs (10:0xde92 cases + 10:0xe197
 * _ShowMessage tail), score format literal ds:0x2b52="%lu"
 * (recovered from DGROUP initial data; the port already
 * printed %lu, pinned here via the overlay test in
 * session54).
 *
 * Producer [V]: bad/good 16-bit flag words from per-species
 * census byte/word averages (low < 74, high > 190, byte_164
 * low < 55), diversity nonzero counts, largest species,
 * population/word_250, score/score_factor > 1600, word_1ec
 * presence; good seeded 0x100 (0x500 when animal byte_174
 * average is high).  Pick: bad==0 -> good phrase; else 25%
 * _Random()&0x7f<0x20 -> good, unless good==0x40 exactly;
 * cyclic scan from _QRandom()&0xf.  Bad bits 14/15 have no
 * case and leave the previous ptr unchanged. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "test_compat.h"
#include "census_graph.h"
#include "daily.h"
#include "rng.h"

static int g_checks, g_failures;
#define CHECK(c, ...) do { ++g_checks; if (!(c)) { ++g_failures; \
    printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); \
    printf("\n"); } } while (0)

/* Neutral inputs: no bad flags, good = seed only. */
static EvaluationStatusInputs neutral(void) {
    EvaluationStatusInputs in;
    memset(&in, 0, sizeof in);
    in.animal_species = 1;
    in.plant_species = 1;
    in.animal_byte_174 = in.animal_byte_178 = 100;
    in.animal_byte_17c = 100;
    in.animal_byte_164 = 100;
    in.plant_byte_174 = in.plant_byte_178 = 100;
    in.plant_byte_17c = 100;
    in.plant_byte_164 = 100;
    in.animal_nz = 10;
    in.plant_nz = 10;
    in.animal_population = 100;
    in.plant_population = 100;
    in.animal_max_pop = 20;
    in.plant_max_diff = 50;
    return in;
}
static void flags(const EvaluationStatusInputs *in, uint16_t *b,
                  uint16_t *g) {
    evaluation_status_flags(in, b, g);
}

static void test_neutral_and_averages(void) {
    uint16_t bad, good;
    EvaluationStatusInputs in = neutral();
    flags(&in, &bad, &good);
    CHECK(bad == 0 && good == 0x100, "neutral %x %x", bad, good);
    /* Average boundaries: 73 low, 74 neither, 190 neither,
     * 191 high (species=1 so sum == average). */
    in.animal_byte_174 = 73; flags(&in, &bad, &good);
    CHECK(bad == 1 && good == 0x100, "a174 low %x %x", bad, good);
    in.animal_byte_174 = 74; flags(&in, &bad, &good);
    CHECK(bad == 0 && good == 0x100, "a174 74 %x %x", bad, good);
    in.animal_byte_174 = 190; flags(&in, &bad, &good);
    CHECK(bad == 0 && good == 0x100, "a174 190 %x %x", bad, good);
    in.animal_byte_174 = 191; flags(&in, &bad, &good);
    CHECK(bad == 0 && good == 0x500, "a174 high seeds 0x500 %x",
          good);
    in = neutral();
    in.animal_byte_178 = 10; in.animal_byte_17c = 10;
    flags(&in, &bad, &good);
    CHECK(bad == (2 | 4), "a178/a17c low %x", bad);
    in.animal_byte_178 = 200; in.animal_byte_17c = 200;
    flags(&in, &bad, &good);
    CHECK(good == (0x100 | 0x1000 | 0x4000), "a178/a17c high %x",
          good);
    in = neutral();
    in.animal_byte_168 = 191; flags(&in, &bad, &good);
    CHECK(good == (0x100 | 0x10), "a168 high %x", good);
    in.animal_byte_168 = 190; flags(&in, &bad, &good);
    CHECK(good == 0x100, "a168 190 %x", good);
    in.animal_byte_164 = 54; flags(&in, &bad, &good);
    CHECK(bad == 0x1000, "a164 low %x", bad);
    in.animal_byte_164 = 55; flags(&in, &bad, &good);
    CHECK(bad == 0, "a164 55 %x", bad);
    /* Division by species count, truncating. */
    in = neutral(); in.animal_species = 3;
    in.animal_byte_174 = 221; /* 73.67 -> 73 low */
    in.animal_byte_178 = 300; in.animal_byte_17c = 300;
    in.animal_byte_164 = 300;
    flags(&in, &bad, &good);
    CHECK(bad == 1, "truncating average %x", bad);
}

static void test_plant_and_diversity(void) {
    uint16_t bad, good;
    EvaluationStatusInputs in = neutral();
    in.plant_byte_174 = 10; in.plant_byte_178 = 10;
    in.plant_byte_17c = 10;
    flags(&in, &bad, &good);
    CHECK(bad == (8 | 0x10 | 0x20), "plant lows %x", bad);
    in.plant_byte_174 = 200; in.plant_byte_178 = 200;
    in.plant_byte_17c = 200; in.plant_byte_168 = 200;
    flags(&in, &bad, &good);
    CHECK(good == (0x100 | 0x800 | 0x2000 | 0x8000 | 0x20),
          "plant highs %x", good);
    in = neutral(); in.plant_byte_164 = 54;
    flags(&in, &bad, &good);
    CHECK(bad == 0x2000, "p164 low %x", bad);
    /* Diversity nonzero counts. */
    in = neutral(); in.animal_nz = 3; flags(&in, &bad, &good);
    CHECK(bad == 0x100, "animal_nz 3 %x", bad);
    in.animal_nz = 4; flags(&in, &bad, &good);
    CHECK(bad == 0 && good == 0x100, "animal_nz 4 %x %x", bad,
          good);
    in.animal_nz = 16; flags(&in, &bad, &good);
    CHECK(good == 0x100, "animal_nz 16 %x", good);
    in.animal_nz = 17; flags(&in, &bad, &good);
    CHECK(good == (0x100 | 1), "animal_nz 17 %x", good);
    in = neutral(); in.plant_nz = 3; flags(&in, &bad, &good);
    CHECK(bad == 0x800, "plant_nz 3 %x", bad);
    in.plant_nz = 24; flags(&in, &bad, &good);
    CHECK(bad == 0 && good == 0x100, "plant_nz 24 %x %x", bad,
          good);
    in.plant_nz = 25; flags(&in, &bad, &good);
    CHECK(good == (0x100 | 0x200), "plant_nz 25 %x", good);
    /* Blocks gated on species count and population. */
    in = neutral(); in.animal_species = 0;
    in.animal_byte_174 = 0; in.animal_nz = 0;
    flags(&in, &bad, &good);
    CHECK(bad == 0, "animal block gated by species %x", bad);
    in = neutral(); in.plant_population = 0;
    in.plant_byte_174 = 0; in.plant_nz = 0;
    flags(&in, &bad, &good);
    CHECK(bad == 0x4000, "plant block gated, no-plants bit %x",
          bad);
}

static void test_population_checks(void) {
    uint16_t bad, good;
    EvaluationStatusInputs in = neutral();
    in.animal_population = 0; flags(&in, &bad, &good);
    CHECK(bad == 0x8000, "no animals %x", bad);
    in = neutral(); in.animal_max_pop = 4;
    flags(&in, &bad, &good);
    CHECK(bad == 0x40, "max animal 4 %x", bad);
    in.animal_max_pop = 5; flags(&in, &bad, &good);
    CHECK(bad == 0 && good == 0x100, "max animal 5 %x %x", bad,
          good);
    in.animal_max_pop = 50; flags(&in, &bad, &good);
    CHECK(good == 0x100, "max animal 50 %x", good);
    in.animal_max_pop = 51; flags(&in, &bad, &good);
    CHECK(good == (0x100 | 4), "max animal 51 %x", good);
    in = neutral(); in.plant_max_diff = 7;
    flags(&in, &bad, &good);
    CHECK(bad == 0x80, "max plant diff 7 %x", bad);
    in.plant_max_diff = 8; flags(&in, &bad, &good);
    CHECK(bad == 0, "max plant diff 8 %x", bad);
    in.plant_max_diff = 100; flags(&in, &bad, &good);
    CHECK(good == 0x100, "max plant diff 100 %x", good);
    in.plant_max_diff = 101; flags(&in, &bad, &good);
    CHECK(good == (0x100 | 2), "max plant diff 101 %x", good);
    /* population / word_250 < 6 */
    in = neutral(); in.animal_word_250 = 17; /* 100/17=5 */
    flags(&in, &bad, &good);
    CHECK(bad == 0x200, "animal pop/word250 %x", bad);
    in.animal_word_250 = 16; /* 6 */
    flags(&in, &bad, &good);
    CHECK(bad == 0, "animal pop/word250 6 %x", bad);
    in = neutral(); in.plant_word_250 = 17;
    flags(&in, &bad, &good);
    CHECK(bad == 0x400, "plant pop/word250 %x", bad);
    /* score / score_factor > 1600 */
    in = neutral(); in.score_factor = 2; in.score = 3200;
    flags(&in, &bad, &good);
    CHECK(good == 0x100, "score ratio 1600 %x", good);
    in.score = 3202; flags(&in, &bad, &good);
    CHECK(good == (0x100 | 8), "score ratio 1601 %x", good);
    in.score_factor = 0; in.score = 999999;
    flags(&in, &bad, &good);
    CHECK(good == 0x100, "score factor 0 gated %x", good);
    /* word_1ec presence */
    in = neutral(); in.animal_word_1ec = 1;
    in.plant_word_1ec = 1;
    flags(&in, &bad, &good);
    CHECK(good == (0x100 | 0x40 | 0x80), "word_1ec %x", good);
    /* NULL safety */
    flags(NULL, &bad, &good);
    CHECK(bad == 0 && good == 0x100, "NULL inputs");
    evaluation_status_flags(&in, NULL, NULL);
    CHECK(1, "NULL outputs no crash");
}

static void test_pick_mapping(void) {
    static const int16_t kBad[16] = {45, 46, 47, 48, 49, 50, 51,
                                     52, 53, 54, 55, 66, 74, 75,
                                     0, 0};
    static const int16_t kGood[16] = {56, 57, 58, 59, 60, 61, 62,
                                      63, 64, 67, 68, 69, 70, 71,
                                      72, 73};
    /* Single-bit flags: cyclic scan always lands on the bit.
     * good==0x40 forces the bad path without a _Random draw. */
    for (int bit = 0; bit < 16; ++bit) {
        SimRng rng;
        SimRng_init(&rng);
        SimRng_set_qrand_seed(&rng, 12345);
        const int16_t ptr = evaluation_status_pick(
            (uint16_t)(1u << bit), 0x40, &rng, 99);
        CHECK(ptr == (kBad[bit] ? kBad[bit] : 99),
              "bad bit %d -> %d", bit, ptr);
    }
    for (int bit = 0; bit < 16; ++bit) {
        SimRng rng;
        SimRng_init(&rng);
        SimRng_set_qrand_seed(&rng, 6789);
        const int16_t ptr = evaluation_status_pick(
            0, (uint16_t)(1u << bit), &rng, 99);
        CHECK(ptr == kGood[bit], "good bit %d -> %d", bit, ptr);
    }
    /* No rng: previous preserved, no draw. */
    CHECK(evaluation_status_pick(1, 0x100, NULL, 77) == 77,
          "NULL rng preserves");
    /* Bad path with good != 0x40: both outcomes over seeds
     * (25% good), never anything else. */
    int saw_bad = 0, saw_good = 0;
    for (int seed = 1; seed <= 200; ++seed) {
        SimRng rng;
        SimRng_init(&rng);
        SimRng_set_qrand_seed(&rng, seed);
        const int16_t ptr =
            evaluation_status_pick(1, 0x100, &rng, 99);
        if (ptr == 45) ++saw_bad;
        else if (ptr == 64) ++saw_good;
        else CHECK(0, "unexpected ptr %d seed %d", ptr, seed);
    }
    CHECK(saw_bad > 0 && saw_good > 0,
          "random gate both ways bad=%d good=%d", saw_bad,
          saw_good);
    /* Whole-producer: neutral inputs -> ptr64 (seed bit). */
    EvaluationStatusInputs in = neutral();
    SimRng rng;
    SimRng_init(&rng);
    SimRng_set_qrand_seed(&rng, 42);
    CHECK(evaluation_status_ptr(&in, &rng, 99) == 64,
          "neutral producer ptr64");
}

static void test_click_ptrs(void) {
    SimState sim;
    SimState_init(&sim);
    CensusProcState st;
    CensusProcState_init(&st, &sim);
    for (int i = 0; i < 16; ++i) {
        st.eval_visible[i] = true;
        st.eval_values[i] = 100 + i;
    }
    st.eval_values[17] = 117;
    st.eval_flag_74b0 = 1;
    for (int i = 0; i < 16; ++i) {
        CensusProcEvent ev;
        CensusProcEvent_init(&ev);
        ev.object_id = 0x1503 + i;
        CensusProcResult r = census_proc_handle(
            CensusWindow_Evaluation, &st, &ev, NULL);
        CHECK(r.has_message && r.message_ptr == 25 + i,
              "object %d ptr %d", i, r.message_ptr);
    }
    /* Alternate: object 0x1504, values[1] < 2, high word 0
     * -> values[14], ptr43. */
    st.eval_flag_74b0 = 0;
    st.eval_values[1] = 1;
    st.eval_values[14] = 55;
    CensusProcEvent ev;
    CensusProcEvent_init(&ev);
    ev.object_id = 0x1504;
    CensusProcResult r = census_proc_handle(
        CensusWindow_Evaluation, &st, &ev, NULL);
    CHECK(r.message_value == 55 && r.message_ptr == 43,
          "alternate value/ptr %d %d", r.message_value,
          r.message_ptr);
}

int main(void) {
    test_neutral_and_averages();
    test_plant_and_diversity();
    test_population_checks();
    test_pick_mapping();
    test_click_ptrs();
    printf("session55_eval_status_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
