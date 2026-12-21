/* Session 23 item 4: structure-aware / stateful fuzzing.
 *
 * Synthetic only (no disc data, nothing committed but this test):
 *  A. Valid-but-extreme worlds/species generated through the port
 *     writers/mutators with field-level boundary/maximum values
 *     (tools/fuzz/s23_gen.h): BioGameState every field, species
 *     records 0..32 per kingdom, member counts 0..cap with all
 *     pollen/fathers combinations, layer patterns, then
 *     serialize/parse/load, port mutators (initialize/free/scramble/
 *     disasters/layer+state extremes) interleaved with ticks, and
 *     save->load->save byte identity + twin-reload trajectory
 *     identity.  Species/zoo files likewise; BioGameRec
 *     encode/decode/encode byte identity; proto->record writer with
 *     extreme protos.
 *  B. Stateful MainLoop long event sequences (thousands of events
 *     per session in ctest, env-scalable to millions): panel /
 *     dialog-modal / menu / help / tutorial / rename / drag /
 *     census / draw / sound events over an extreme synthetic world,
 *     invariants after every event, save/load round-trip probes
 *     inside the sequence and at the end.
 *
 * Env (ctest stays short):
 *   SIMLIFE_S23_WORLDS=N     extreme worlds (default 16)
 *   SIMLIFE_S23_SEEDS=N      stateful sessions (default 3)
 *   SIMLIFE_S23_EVENTS=N     events per session (default 4000)
 *   SIMLIFE_S23_SEED0=N      first seed (default 23001)
 *   SIMLIFE_S23_MEMBER_CAP=N member cap per kingdom (default 512)
 *   SIMLIFE_S23_TICKS=N      ticks per extreme world (default 32)
 * A failure prints seed (+ event index for stateful), so rerunning
 * with SEED0=seed and WORLDS/SEEDS=1 reproduces it.
 */
#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../tools/fuzz/s23_gen.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...)                                                \
    do {                                                                \
        ++g_checks;                                                     \
        if (!(cond)) {                                                  \
            ++g_failures;                                               \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                 \
            printf(__VA_ARGS__);                                        \
            printf("\n");                                               \
        }                                                               \
    } while (0)

static long env_long(const char *name, long dflt) {
    const char *v = getenv(name);
    if (!v || !*v) return dflt;
    return strtol(v, NULL, 10);
}

int main(void) {
    long worlds = env_long("SIMLIFE_S23_WORLDS", 16);
    long seeds = env_long("SIMLIFE_S23_SEEDS", 3);
    long events = env_long("SIMLIFE_S23_EVENTS", 4000);
    long seed0 = env_long("SIMLIFE_S23_SEED0", 23001);
    long member_cap = env_long("SIMLIFE_S23_MEMBER_CAP", 512);
    long ticks = env_long("SIMLIFE_S23_TICKS", 32);
    long i;
    /* Coverage counters over the generated shapes. */
    long max_ps = 0, max_as = 0, max_pm = 0, max_am = 0;
    long zero_species = 0, full_species = 0, big_grid = 0;
    long pollen_only = 0, fathers_only = 0, both = 0, neither = 0;
    uint64_t total_events = 0, total_probes = 0;

    /* A1: BioGameRec encode/decode/encode identity at extremes. */
    for (i = 0; i < 200; ++i) {
        S23Rng r = {(uint64_t)(seed0 + 900000 + i)};
        BioGameState b, back;
        uint8_t enc1[kBioGameRecSize], enc2[kBioGameRecSize];
        s23_bio_extreme(&r, &b, 2048);
        memset(enc1, 0, sizeof enc1);
        memset(enc2, 0, sizeof enc2);
        CHECK(encode_bio_game_rec(&b, enc1, sizeof enc1),
              "bio encode seed %ld", seed0 + 900000 + i);
        BioGameState_init(&back);
        CHECK(decode_bio_game_rec(enc1, sizeof enc1, &back),
              "bio decode seed %ld", seed0 + 900000 + i);
        CHECK(encode_bio_game_rec(&back, enc2, sizeof enc2),
              "bio re-encode seed %ld", seed0 + 900000 + i);
        CHECK(memcmp(enc1, enc2, kBioGameRecConvertedSize) == 0,
              "bio roundtrip bytes seed %ld", seed0 + 900000 + i);
        BioGameState_free(&b);
        BioGameState_free(&back);
    }

    /* A2: proto -> species record writer with extreme protos. */
    for (i = 0; i < 200; ++i) {
        S23Rng r = {(uint64_t)(seed0 + 910000 + i)};
        SpeciesRecord rec;
        uint8_t proto[1012], genome[58];
        bool animal = (i & 1) != 0;
        s23_species_record(&r, animal, (int)(i % 32), &rec);
        s23_fill(&r, proto, sizeof proto);
        s23_fill(&r, genome, sizeof genome);
        /* Name in proto at +0xc, NUL-terminated within cap. */
        memcpy(proto + 0xc, "S23PROTO", 9);
        CHECK(update_species_record_from_proto(
                  &rec, proto, animal ? genome : NULL,
                  (uint8_t)(i & 1)),
              "proto->record seed %ld", seed0 + 910000 + i);
        CHECK(refresh_species_record(&rec),
              "record refresh seed %ld", seed0 + 910000 + i);
        SpeciesRecord_free(&rec);
    }

    /* A3: extreme worlds + species files. */
    for (i = 0; i < worlds; ++i) {
        uint64_t seed = (uint64_t)(seed0 + i);
        S23Rng r = {seed};
        S23WorldShape shape;
        char err[256] = "";
        int rc = s23_extreme_world(&r, (int)member_cap, (int)ticks,
                                   NULL, &shape, err, sizeof err);
        CHECK(rc == 0, "extreme world seed %" PRIu64 " rc %d: %s",
              seed, rc, err);
        if (shape.plant_species > max_ps) max_ps = shape.plant_species;
        if (shape.animal_species > max_as)
            max_as = shape.animal_species;
        if (shape.plant_members > max_pm) max_pm = shape.plant_members;
        if (shape.animal_members > max_am)
            max_am = shape.animal_members;
        if (shape.plant_species == 0 || shape.animal_species == 0)
            zero_species++;
        if (shape.plant_species == 32 || shape.animal_species == 32)
            full_species++;
        if (shape.rows == 64) big_grid++;
        pollen_only += shape.pollen_only;
        fathers_only += shape.fathers_only;
        both += shape.both;
        neither += shape.neither;
        {
            S23Rng r2 = {seed ^ 0x5eed5eedULL};
            char err2[256] = "";
            CHECK(s23_species_file_roundtrip(&r2, err2, sizeof err2),
                  "species file seed %" PRIu64 ": %s", seed, err2);
        }
    }
    printf("extreme worlds: %ld (max species %ld/%ld, max members "
           "%ld/%ld, zero-species %ld, full-32 %ld, 64x128 %ld; "
           "animal pollen-only %ld fathers-only %ld both %ld "
           "neither %ld)\n",
           worlds, max_ps, max_as, max_pm, max_am, zero_species,
           full_species, big_grid, pollen_only, fathers_only, both,
           neither);
    if (worlds >= 24) {
        CHECK(pollen_only > 0 && fathers_only > 0 && both > 0 &&
                  neither > 0,
              "pollen/fathers combination coverage");
        CHECK(max_ps >= 15 && max_as >= 15, "species count coverage");
    }

    /* B: stateful MainLoop sessions over extreme worlds. */
    for (i = 0; i < seeds; ++i) {
        uint64_t seed = (uint64_t)(seed0 + 500000 + i);
        S23Rng r = {seed};
        S23WorldShape shape;
        World w;
        char err[256] = "";
        int rc;
        World_init(&w);
        rc = s23_extreme_world(&r, (int)member_cap, 8, &w, &shape,
                               err, sizeof err);
        CHECK(rc == 0, "stateful fixture seed %" PRIu64 " rc %d: %s",
              seed, rc, err);
        if (rc != 0) { World_free(&w); continue; }
        {
            S23MlStats stats;
            long fail_event = -1;
            long save_every = events >= 5000 ? 2500 : 0;
            rc = s23_stateful_session(&r, &w, events, save_every,
                                      &stats, &fail_event,
                                      err, sizeof err);
            CHECK(rc == 0,
                  "stateful seed %" PRIu64 " event %ld rc %d: %s",
                  seed, fail_event, rc, err);
            total_events += stats.events;
            total_probes += stats.save_probes;
            printf("stateful seed %" PRIu64 ": %" PRIu64 " events "
                   "(panel %" PRIu64 ", modal %" PRIu64 ", menu %"
                   PRIu64 ", help %" PRIu64 ", tutor %" PRIu64
                   ", timer %" PRIu64 ", draws %" PRIu64
                   ", save probes %" PRIu64 ")\n",
                   seed, stats.events, stats.panel_opens,
                   stats.modal_shows, stats.menu_events,
                   stats.help_events, stats.tutor_events,
                   stats.timer_frames, stats.draws,
                   stats.save_probes);
        }
        World_free(&w);
    }
    printf("session23_item4: %d checks, %d failures; %ld worlds, "
           "%" PRIu64 " stateful events, %" PRIu64 " save probes\n",
           g_checks, g_failures, worlds, total_events, total_probes);
    return g_failures ? 1 : 0;
}
