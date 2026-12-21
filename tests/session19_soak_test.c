/* Session 19 bughunt 1: long-run soak with periodic invariants.
 *
 * Default (ctest) mode is short: every shipped world (when a disc
 * directory is passed) runs 256 ticks with invariant checks every
 * 64 ticks, plus a same-seed repeat of the first world and a
 * synthetic empty world.  The long soak is gated behind the
 * environment so ctest stays fast:
 *
 *   SIMLIFE_SOAK_TICKS=100000      ticks per world
 *   SIMLIFE_SOAK_CHECK_EVERY=1000  invariant checkpoint interval
 *   SIMLIFE_SOAK_ONLY=SOCIALLE     substring filter on world name
 *   SIMLIFE_SOAK_SEED=42           force seed (default: file seed)
 *   SIMLIFE_SOAK_REPEAT=BREMSBIZ   rerun that world, checksums must match
 *
 * Usage: session19_soak_test [disc-dir]
 * (disc-dir may be the extraction root, its SIMLIFE dir, or GAMES).
 *
 * Hard invariants (a violation fails the test) are structural
 * facts the port's own storage model guarantees: layer/member/
 * proto storage alignment, species-slot bounds, proto index byte,
 * date/time derivation from gTime, ticks_run accounting, alive
 * members pointing at an in-range species and an in-range cell.
 *
 * A second tier of counters (population/proto/grid accounting,
 * occupancy uniqueness, health/size caps, marker consistency,
 * season bounds) was clean at every checkpoint of the 2k-tick
 * probe on all six worlds and is promoted to hard: any increase
 * fails.  Remaining soft observations are quantities where
 * faithful original semantics legitimately diverge from the
 * naive invariant (transient zero health/food/water/weight
 * before death, duplicate plant member IDs already present in
 * the shipped files, dead slots dangling after deleting the
 * last species).  Session-19 notes classify each soft counter
 * that fired during the 100k-tick soak.
 */
#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "sim_one.h"
#include "world.h"

static int g_checks = 0;
static int g_failures = 0;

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

static uint16_t rd16(const uint8_t *p, size_t off) {
    return (uint16_t)(p[off] | ((uint16_t)p[off + 1] << 8));
}
static int32_t rd32(const uint8_t *p, size_t off) {
    return (int32_t)((uint32_t)p[off] | ((uint32_t)p[off + 1] << 8) |
                     ((uint32_t)p[off + 2] << 16) |
                     ((uint32_t)p[off + 3] << 24));
}

typedef struct {
    const char *world;
    uint64_t checkpoints;
    uint64_t hard_violations;
    int printed;
    /* Soft counters (summed over checkpoints unless noted). */
    uint64_t pop_counter_mismatch;   /* state/loop vs alive count */
    uint64_t proto_pop_mismatch;     /* proto+4 vs alive per species */
    uint64_t proto_seed_mismatch;    /* proto+8 vs seed-stage plants */
    uint64_t proto_cap_mismatch;     /* proto+0 vs slots per species */
    uint64_t grid_plant_mismatch;    /* presence cells vs alive plants */
    uint64_t grid_animal_mismatch;   /* presence cells vs alive animals */
    uint64_t grid_species_oob;       /* presence byte species >= count */
    uint64_t member_grid_mismatch;   /* alive member's cell byte disagrees */
    uint64_t duplicate_plant_cell;
    uint64_t duplicate_animal_cell;
    uint64_t dead_species_oob;       /* dead slot species >= count */
    uint64_t health_over_cap;
    uint64_t health_zero_alive;
    uint64_t food_zero_alive;
    uint64_t water_zero_alive;
    uint64_t weight_zero_alive;
    uint64_t plant_size_over_cap;
    uint64_t gestation_cost_negative;
    uint64_t pollen_marker_mismatch;
    uint64_t fathers_marker_mismatch;
    uint64_t duplicate_plant_id;     /* same species, alive, same ID */
    uint64_t duplicate_animal_id;
    uint64_t season_oob;
    uint64_t day_of_season_oob;
    /* Extremes over the whole run. */
    uint32_t max_food, max_water, max_health, max_age, max_weight;
    size_t max_alive_plants, max_alive_animals;
    size_t max_plant_slots, max_animal_slots;
} SoakStats;

static void hard(SoakStats *st, uint64_t tick, const char *what,
                 long long a, long long b) {
    ++st->hard_violations;
    if (st->printed < 20) {
        ++st->printed;
        printf("HARD %s tick=%" PRIu64 " %s (%lld vs %lld)\n",
               st->world, tick, what, a, b);
    }
}

/* Counters promoted to hard invariants (see header). */
static uint64_t promoted_total(const SoakStats *st) {
    return st->pop_counter_mismatch + st->proto_pop_mismatch +
           st->proto_seed_mismatch + st->proto_cap_mismatch +
           st->grid_plant_mismatch + st->grid_animal_mismatch +
           st->grid_species_oob + st->member_grid_mismatch +
           st->duplicate_plant_cell + st->duplicate_animal_cell +
           st->health_over_cap + st->plant_size_over_cap +
           st->gestation_cost_negative + st->pollen_marker_mismatch +
           st->fathers_marker_mismatch +
           /* duplicate_animal_id demoted sweep 2: loaded
            * next-ID = member count (7:0x50b3), so post-load
            * births duplicate sparse file IDs in the
            * original too.  Counted soft, not hard. */
           st->season_oob + st->day_of_season_oob;
}

static int cmp_u64(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

/* One invariant checkpoint.  init_time is gTime at load (before any
 * tick); elapsed is ticks run so far in this soak. */
static void check_invariants(const World *w, SoakStats *st,
                             int32_t init_time, uint64_t elapsed) {
    const int32_t cells = World_num_cells(w);
    const uint64_t promoted_before = promoted_total(st);
    size_t i;
    int layer;
    ++st->checkpoints;

    /* --- geometry / storage alignment (hard) --- */
    if (w->rows <= 0 || w->cols <= 0)
        hard(st, elapsed, "rows/cols positive", w->rows, w->cols);
    for (layer = 0; layer < kLayerCount; ++layer) {
        if (w->layers[layer].size != (size_t)cells)
            hard(st, elapsed, "layer size == rows*cols",
                 (long long)w->layers[layer].size, cells);
    }
    if (w->leaf_protos.size > 32 || w->zoo_protos.size > 32)
        hard(st, elapsed, "species slots <= 32",
             (long long)w->leaf_protos.size,
             (long long)w->zoo_protos.size);
    if (w->state.gNumPlantSpecies != (int16_t)w->leaf_protos.size)
        hard(st, elapsed, "gNumPlantSpecies == leaf protos",
             w->state.gNumPlantSpecies, (long long)w->leaf_protos.size);
    if (w->state.gNumAnimalSpecies != (int16_t)w->zoo_protos.size)
        hard(st, elapsed, "gNumAnimalSpecies == zoo protos",
             w->state.gNumAnimalSpecies, (long long)w->zoo_protos.size);
    if (w->plant_records.size != w->leaf_protos.size ||
        w->animal_records.size != w->zoo_protos.size)
        hard(st, elapsed, "records index-aligned with protos",
             (long long)w->plant_records.size,
             (long long)w->leaf_protos.size);
    if (w->leaf_proto_inner.size != w->leaf_protos.size * 58 ||
        w->zoo_proto_inner.size != w->zoo_protos.size * 58)
        hard(st, elapsed, "proto inner 58B/species",
             (long long)w->leaf_proto_inner.size,
             (long long)(w->leaf_protos.size * 58));

    {
        const size_t pslots = w->plant_member_species.size;
        const size_t aslots = w->animal_member_species.size;
        if (w->plant_member_model.size != pslots * 0x26 ||
            w->plant_member_cell.size != pslots ||
            w->plant_pollen.size != pslots * 10 ||
            w->plant_has_pollen.size != pslots)
            hard(st, elapsed, "plant member storage alignment",
                 (long long)w->plant_member_model.size,
                 (long long)(pslots * 0x26));
        if (w->animal_member_model.size != aslots * 0x26 ||
            w->animal_inner_model.size != aslots * 58 ||
            w->animal_pollen.size != aslots * 10 ||
            w->animal_fathers.size != aslots * 34 ||
            w->animal_has_pollen.size != aslots ||
            w->animal_has_fathers.size != aslots)
            hard(st, elapsed, "animal member storage alignment",
                 (long long)w->animal_member_model.size,
                 (long long)(aslots * 0x26));
        if (pslots > st->max_plant_slots) st->max_plant_slots = pslots;
        if (aslots > st->max_animal_slots) st->max_animal_slots = aslots;
    }

    /* --- date/time derivation (hard) --- */
    {
        const uint32_t expect_time =
            (uint32_t)init_time + (uint32_t)elapsed;
        const uint32_t exp = (uint8_t)w->state.gTicksPerDayExp;
        const uint32_t dpy = (uint16_t)w->state.gDaysPerYear;
        if ((uint32_t)w->state.gTime != expect_time)
            hard(st, elapsed, "gTime == init + ticks",
                 w->state.gTime, (long long)(int32_t)expect_time);
        if (w->ticks_run != elapsed)
            hard(st, elapsed, "ticks_run == elapsed",
                 (long long)w->ticks_run, (long long)elapsed);
        if (exp < 32 && dpy > 0) {
            const uint64_t divisor = (uint64_t)dpy << exp;
            if (divisor > 0 && divisor <= 0xffffffffull) {
                const uint32_t t = (uint32_t)w->state.gTime;
                const uint32_t year = (uint32_t)(t / divisor);
                const uint32_t rem = (uint32_t)(t % divisor);
                const uint32_t day = exp == 0 ? rem : rem >> exp;
                const uint32_t tod = rem - (day << exp);
                if ((uint32_t)w->state.gYear != year ||
                    (uint32_t)w->state.gDay != day ||
                    (uint32_t)w->state.gTimeOfDay != tod)
                    hard(st, elapsed, "year/day/tod derived from gTime",
                         w->state.gDay, day);
            }
        }
        /* Season is stored shifted: 0/0x40/0x80/0xc0
         * (change_season, sim_two.c). */
        if (w->state.gTheSeason & ~0xc0)
            ++st->season_oob;
        if (w->state.gDayOfSeason < 0 ||
            w->state.gDayOfSeason > (int16_t)(dpy + 1))
            ++st->day_of_season_oob;
    }

    /* --- per-kind member/grid accounting --- */
    {
        /* kind 0 = plant, 1 = animal */
        int kind;
        for (kind = 0; kind < 2; ++kind) {
            const bool animal = kind == 1;
            const Proto1012Vec *protos =
                animal ? &w->zoo_protos : &w->leaf_protos;
            const SlBytes *model =
                animal ? &w->animal_member_model : &w->plant_member_model;
            const U16Vec *species_of = animal
                                           ? &w->animal_member_species
                                           : &w->plant_member_species;
            const SlBytes *grid =
                &w->layers[animal ? kAnimalCell : kPlantCell];
            const size_t slots = species_of->size;
            size_t alive = 0;
            size_t alive_per[32] = {0};
            size_t slots_per[32] = {0};
            size_t seeds_per[32] = {0};
            uint8_t *cell_seen = NULL;
            uint64_t *ids = NULL;
            size_t n_ids = 0;
            if (cells > 0)
                cell_seen = (uint8_t *)calloc((size_t)cells, 1);
            if (slots > 0)
                ids = (uint64_t *)malloc(slots * sizeof *ids);
            CHECK(cell_seen != NULL || cells <= 0, "calloc cell_seen");
            CHECK(ids != NULL || slots == 0, "malloc ids");

            for (i = 0; i < slots; ++i) {
                const uint8_t *m = model->data + i * 0x26;
                const unsigned sp = species_of->data[i];
                const bool is_alive = (m[8] & 1) != 0;
                if (sp < 32) ++slots_per[sp];
                if (!is_alive) {
                    if (sp >= protos->size) ++st->dead_species_oob;
                    continue;
                }
                ++alive;
                if (sp >= protos->size) {
                    hard(st, elapsed, "alive member species in range",
                         sp, (long long)protos->size);
                    continue;
                }
                ++alive_per[sp];
                if (ids)
                    ids[n_ids++] =
                        ((uint64_t)sp << 32) | (uint32_t)rd32(m, 4);
                if (!animal && (m[8] & 0x10)) ++seeds_per[sp];

                /* energy/health accounting (soft extremes) */
                {
                    const uint32_t health = rd16(m, 0x0a);
                    const uint32_t cap = (uint32_t)m[0x1e] << 8;
                    const uint32_t food = rd16(m, 0x0c);
                    const uint32_t water = rd16(m, 0x10);
                    const uint32_t weight = rd16(m, 0x0e);
                    const uint32_t age = rd16(m, 0x16);
                    if (health > cap) ++st->health_over_cap;
                    if (health == 0) ++st->health_zero_alive;
                    if (food == 0) ++st->food_zero_alive;
                    if (water == 0) ++st->water_zero_alive;
                    if (weight == 0) ++st->weight_zero_alive;
                    if (food > st->max_food) st->max_food = food;
                    if (water > st->max_water) st->max_water = water;
                    if (health > st->max_health) st->max_health = health;
                    if (age > st->max_age) st->max_age = age;
                    if (weight > st->max_weight) st->max_weight = weight;
                    if (!animal) {
                        const uint32_t size = rd16(m, 0x14);
                        /* plant_metabolism caps growth at
                         * height-gene << 8; exceeding it can
                         * only come from load/mutation/shrink
                         * paths, hence soft. */
                        if (size >
                            ((uint32_t)(uint8_t)get_height_gene_val(m)
                             << 8))
                            ++st->plant_size_over_cap;
                    }
                }

                /* position + grid agreement */
                {
                    int32_t cell = -1;
                    if (animal) {
                        const uint8_t *inner =
                            w->animal_inner_model.data + i * 58;
                        const int32_t x = rd16(inner, 0);
                        const int32_t y = inner[2];
                        if (x >= w->cols || y >= w->rows)
                            hard(st, elapsed, "animal x/y in grid",
                                 x, y);
                        else
                            cell = y * w->cols + x;
                        if (rd32(inner, 0x16) < 0)
                            ++st->gestation_cost_negative;
                        if ((w->animal_has_pollen.data[i] != 0) !=
                            (rd32(m, 0x18) != 0))
                            ++st->pollen_marker_mismatch;
                        if ((w->animal_has_fathers.data[i] != 0) !=
                            (rd32(inner, 0x1a) != 0))
                            ++st->fathers_marker_mismatch;
                    } else {
                        cell = w->plant_member_cell.data[i];
                        if (cell < 0 || cell >= cells)
                            hard(st, elapsed, "plant cell in grid",
                                 cell, cells);
                        if ((w->plant_has_pollen.data[i] != 0) !=
                            (rd32(m, 0x18) != 0))
                            ++st->pollen_marker_mismatch;
                    }
                    if (cell >= 0 && cell < cells) {
                        const uint8_t byte = grid->data[cell];
                        if (!(byte & 0x80) || (byte & 0x1f) != sp)
                            ++st->member_grid_mismatch;
                        if (cell_seen) {
                            if (cell_seen[cell]) {
                                if (animal)
                                    ++st->duplicate_animal_cell;
                                else
                                    ++st->duplicate_plant_cell;
                            }
                            cell_seen[cell] = 1;
                        }
                    }
                }
            }

            /* duplicate alive IDs within a species (soft) */
            if (ids && n_ids > 1) {
                size_t k;
                qsort(ids, n_ids, sizeof *ids, cmp_u64);
                for (k = 1; k < n_ids; ++k)
                    if (ids[k] == ids[k - 1]) {
                        if (animal)
                            ++st->duplicate_animal_id;
                        else
                            ++st->duplicate_plant_id;
                    }
            }
            free(ids);
            free(cell_seen);

            /* grid presence count + species bounds */
            {
                size_t presence = 0;
                int32_t c;
                for (c = 0; c < cells; ++c) {
                    const uint8_t byte = grid->data[c];
                    if (byte & 0x80) {
                        ++presence;
                        if ((byte & 0x1f) >= protos->size)
                            ++st->grid_species_oob;
                    }
                }
                if (presence != alive) {
                    if (animal)
                        ++st->grid_animal_mismatch;
                    else
                        ++st->grid_plant_mismatch;
                }
            }

            /* proto counters vs member accounting (soft) */
            for (i = 0; i < protos->size; ++i) {
                const uint8_t *p = protos->data[i].bytes;
                if (p[0x3e8] != (uint8_t)i)
                    hard(st, elapsed, "proto index byte == slot",
                         p[0x3e8], (long long)i);
                if (rd32(p, 4) != (int32_t)alive_per[i])
                    ++st->proto_pop_mismatch;
                if (!animal && rd32(p, 8) != (int32_t)seeds_per[i])
                    ++st->proto_seed_mismatch;
                if (rd32(p, 0) != (int32_t)slots_per[i])
                    ++st->proto_cap_mismatch;
                if (rd32(p, 4) < 0 || rd32(p, 0) < 0)
                    hard(st, elapsed, "proto pop/capacity >= 0",
                         rd32(p, 4), rd32(p, 0));
            }

            /* population counters vs alive (soft) */
            {
                const int32_t state_pop = animal
                                              ? w->state.gAnimalPopulation
                                              : w->state.gPlantPopulation;
                const int32_t loop_pop = animal
                                             ? w->loop_state.animal_population
                                             : w->loop_state.plant_population;
                if (state_pop != (int32_t)alive ||
                    loop_pop != (int32_t)alive)
                    ++st->pop_counter_mismatch;
                if (state_pop < 0 || loop_pop < 0)
                    hard(st, elapsed, "population counters >= 0",
                         state_pop, loop_pop);
                if (animal) {
                    if (alive > st->max_alive_animals)
                        st->max_alive_animals = alive;
                } else {
                    if (alive > st->max_alive_plants)
                        st->max_alive_plants = alive;
                }
                if (alive > (size_t)(cells > 0 ? cells : 0) &&
                    !animal)
                    hard(st, elapsed, "alive plants <= cells",
                         (long long)alive, cells);
            }
        }
        if (w->state.gWorldPopulation !=
            w->state.gPlantPopulation + w->state.gAnimalPopulation)
            ++st->pop_counter_mismatch;
        if (w->loop_state.world_population !=
            w->loop_state.plant_population +
                w->loop_state.animal_population)
            ++st->pop_counter_mismatch;
    }
    if (promoted_total(st) != promoted_before)
        hard(st, elapsed, "promoted invariant counter increased",
             (long long)promoted_total(st),
             (long long)promoted_before);
}

typedef struct {
    char name[32];
    uint64_t checksum;
    size_t alive_plants, alive_animals;
    size_t plant_species, animal_species;
    int32_t day, year;
    double seconds;
    SoakStats stats;
} SoakResult;

static long env_long(const char *name, long fallback) {
    const char *v = getenv(name);
    char *end = NULL;
    long n;
    if (!v || !*v) return fallback;
    n = strtol(v, &end, 10);
    if (end == v) return fallback;
    return n;
}

/* Run one loaded world for `ticks`, checking invariants at load,
 * every check_every ticks, and at the end. */
static void run_soak(World *w, const char *name, uint64_t ticks,
                     uint64_t check_every, SoakResult *out) {
    const int32_t init_time = w->state.gTime;
    uint64_t done = 0;
    clock_t t0 = clock();
    memset(out, 0, sizeof *out);
    snprintf(out->name, sizeof out->name, "%s", name);
    out->stats.world = out->name;
    check_invariants(w, &out->stats, init_time, 0);
    while (done < ticks) {
        uint64_t step = check_every;
        if (step == 0 || step > ticks - done) step = ticks - done;
        World_run_ticks(w, (int64_t)step);
        done += step;
        check_invariants(w, &out->stats, init_time, done);
    }
    out->seconds = (double)(clock() - t0) / (double)CLOCKS_PER_SEC;
    out->checksum = World_checksum(w);
    out->alive_plants = World_plant_alive(w);
    out->alive_animals = World_animal_alive(w);
    out->plant_species = w->leaf_protos.size;
    out->animal_species = w->zoo_protos.size;
    out->day = w->state.gDay;
    out->year = w->state.gYear;
}

static void print_result(const SoakResult *r, uint64_t ticks) {
    const SoakStats *s = &r->stats;
    printf("SOAK %-9s ticks=%" PRIu64 " cpu=%.2fs checksum=%016" PRIx64
           " alive_plants=%zu alive_animals=%zu species=%zu+%zu"
           " year=%d day=%d checkpoints=%" PRIu64 " hard=%" PRIu64 "\n",
           r->name, ticks, r->seconds, r->checksum, r->alive_plants,
           r->alive_animals, r->plant_species, r->animal_species,
           r->year, r->day, s->checkpoints, s->hard_violations);
    printf("  soft pop_counter=%" PRIu64 " proto_pop=%" PRIu64
           " proto_seed=%" PRIu64 " proto_cap=%" PRIu64
           " grid_plant=%" PRIu64 " grid_animal=%" PRIu64
           " grid_sp_oob=%" PRIu64 " member_grid=%" PRIu64
           " dup_plant_cell=%" PRIu64 " dup_animal_cell=%" PRIu64
           " dead_sp_oob=%" PRIu64 "\n",
           s->pop_counter_mismatch, s->proto_pop_mismatch,
           s->proto_seed_mismatch, s->proto_cap_mismatch,
           s->grid_plant_mismatch, s->grid_animal_mismatch,
           s->grid_species_oob, s->member_grid_mismatch,
           s->duplicate_plant_cell, s->duplicate_animal_cell,
           s->dead_species_oob);
    printf("  soft health_over_cap=%" PRIu64 " health0=%" PRIu64
           " food0=%" PRIu64 " water0=%" PRIu64 " weight0=%" PRIu64
           " size_over=%" PRIu64 " gest_cost_neg=%" PRIu64
           " pollen_marker=%" PRIu64 " fathers_marker=%" PRIu64
           " dup_plant_id=%" PRIu64 " dup_animal_id=%" PRIu64 " season_oob=%" PRIu64
           " day_of_season_oob=%" PRIu64 "\n",
           s->health_over_cap, s->health_zero_alive, s->food_zero_alive,
           s->water_zero_alive, s->weight_zero_alive,
           s->plant_size_over_cap, s->gestation_cost_negative,
           s->pollen_marker_mismatch, s->fathers_marker_mismatch,
           s->duplicate_plant_id, s->duplicate_animal_id,
           s->season_oob, s->day_of_season_oob);
    printf("  max alive_plants=%zu alive_animals=%zu plant_slots=%zu"
           " animal_slots=%zu food=%" PRIu32 " water=%" PRIu32
           " health=%" PRIu32 " age=%" PRIu32 " weight=%" PRIu32 "\n",
           s->max_alive_plants, s->max_alive_animals, s->max_plant_slots,
           s->max_animal_slots, s->max_food, s->max_water, s->max_health,
           s->max_age, s->max_weight);
}

static bool load_named(const char *disc_dir, const char *name,
                       const LoadOptions *options, World *out) {
    static const char *const kLayouts[] = {
        "SIMLIFE/GAMES/%s.LIF", "GAMES/%s.LIF", "%s.LIF"};
    size_t i;
    for (i = 0; i < sizeof kLayouts / sizeof kLayouts[0]; ++i) {
        char rel[128];
        char path[4096];
        SlString error;
        bool ok;
        snprintf(rel, sizeof rel, kLayouts[i], name);
        if (!sl_path_join(path, sizeof path, disc_dir, rel)) continue;
        if (!sl_path_exists(path)) continue;
        sl_string_init(&error);
        ok = load_world(path, out, &error, options);
        if (!ok)
            printf("load %s failed: %s\n", path,
                   error.data ? error.data : "?");
        sl_string_free(&error);
        return ok;
    }
    printf("world %s not found under %s\n", name, disc_dir);
    return false;
}

int main(int argc, char **argv) {
    static const char *const kWorlds[] = {"BREMSBIZ", "ECONOMIC",
                                          "SALMONRU", "SIMCITYE",
                                          "SIMOFFIC", "SOCIALLE"};
    const char *disc_dir = argc > 1 ? argv[1] : NULL;
    const uint64_t ticks =
        (uint64_t)env_long("SIMLIFE_SOAK_TICKS", 256);
    const uint64_t check_every =
        (uint64_t)env_long("SIMLIFE_SOAK_CHECK_EVERY", 64);
    const char *only = getenv("SIMLIFE_SOAK_ONLY");
    const char *repeat = getenv("SIMLIFE_SOAK_REPEAT");
    const long seed = env_long("SIMLIFE_SOAK_SEED", 0);
    const bool seed_set = getenv("SIMLIFE_SOAK_SEED") != NULL;
    LoadOptions options;
    size_t i;
    int ran = 0;

    LoadOptions_init(&options);
    options.load_wingalf = false;
    if (seed_set) {
        options.seed.has = true;
        options.seed.value = (int32_t)seed;
    }

    /* Synthetic empty world: invariants + determinism, no disc. */
    {
        World a, b;
        SoakResult ra, rb;
        SlString error;
        World_init(&a);
        World_init(&b);
        sl_string_init(&error);
        CHECK(make_empty_world(32, 64, &a, &error, &options),
              "make_empty_world a: %s", error.data ? error.data : "?");
        CHECK(make_empty_world(32, 64, &b, &error, &options),
              "make_empty_world b: %s", error.data ? error.data : "?");
        sl_string_free(&error);
        run_soak(&a, "SYNTHETIC", ticks < 512 ? ticks : 512,
                 check_every, &ra);
        run_soak(&b, "SYNTHETIC", ticks < 512 ? ticks : 512,
                 check_every, &rb);
        print_result(&ra, ticks < 512 ? ticks : 512);
        CHECK(ra.stats.hard_violations == 0,
              "synthetic hard violations %" PRIu64,
              ra.stats.hard_violations);
        CHECK(ra.checksum == rb.checksum,
              "synthetic determinism %016" PRIx64 " vs %016" PRIx64,
              ra.checksum, rb.checksum);
        World_free(&a);
        World_free(&b);
    }

    if (!disc_dir) {
        printf("session19_soak_test: %d checks, %d failures"
               " (no disc dir; synthetic only)\n",
               g_checks, g_failures);
        LoadOptions_free(&options);
        return g_failures ? 1 : 0;
    }

    /* Capacity regression (session 19): reusing a species slot
     * via _InitializeSpecies and scrambling extinct species must
     * keep proto capacity == retained slots and every promoted
     * invariant.  Runs on a throwaway BREMSBIZ copy. */
    if (!only) {
        World w;
        SoakStats st;
        World_init(&w);
        if (load_named(disc_dir, "BREMSBIZ", &options, &w)) {
            const int32_t init_time = w.state.gTime;
            memset(&st, 0, sizeof st);
            st.world = "BREMSBIZ-init";
            CHECK(World_initialize_species(&w, false, 0, "TEST") != NULL,
                  "initialize plant species 0");
            check_invariants(&w, &st, init_time, 0);
            CHECK(World_initialize_species(&w, true, 0, "TEST") != NULL,
                  "initialize animal species 0");
            check_invariants(&w, &st, init_time, 0);
            World_scramble_extinct_species(&w);
            check_invariants(&w, &st, init_time, 0);
            World_run_ticks(&w, 256);
            check_invariants(&w, &st, init_time, 256);
            printf("INIT/SCRAMBLE BREMSBIZ hard=%" PRIu64
                   " pop_counter=%" PRIu64 " proto_pop=%" PRIu64
                   " proto_seed=%" PRIu64 " proto_cap=%" PRIu64
                   " grid_plant=%" PRIu64 " grid_animal=%" PRIu64
                   " member_grid=%" PRIu64 " dup_cell=%" PRIu64
                   "+%" PRIu64 " health_over_cap=%" PRIu64
                   " alive=%zu+%zu\n",
                   st.hard_violations, st.pop_counter_mismatch,
                   st.proto_pop_mismatch, st.proto_seed_mismatch,
                   st.proto_cap_mismatch, st.grid_plant_mismatch,
                   st.grid_animal_mismatch, st.member_grid_mismatch,
                   st.duplicate_plant_cell, st.duplicate_animal_cell,
                   st.health_over_cap, World_plant_alive(&w),
                   World_animal_alive(&w));
            CHECK(st.hard_violations == 0,
                  "init/scramble hard violations %" PRIu64,
                  st.hard_violations);
        } else {
            ++g_failures;
        }
        World_free(&w);
    }

    for (i = 0; i < sizeof kWorlds / sizeof kWorlds[0]; ++i) {
        World w;
        SoakResult r;
        if (only && !strstr(kWorlds[i], only)) continue;
        World_init(&w);
        if (!load_named(disc_dir, kWorlds[i], &options, &w)) {
            ++g_failures;
            World_free(&w);
            continue;
        }
        /* Short (ctest) mode still runs the fast worlds 2000
         * ticks: the session-19 capacity bug only appeared at
         * tick 1500 (SIMOFFIC), and 2000 ticks of every world
         * except SOCIALLE costs ~0.1 s total.  SOCIALLE stays
         * at the short count; its long run is env-gated. */
        const uint64_t world_ticks =
            (ticks > 0 && ticks <= 1024 &&
                 strcmp(kWorlds[i], "SOCIALLE") != 0)
                ? 2000
                : ticks;
        run_soak(&w, kWorlds[i], world_ticks, check_every, &r);
        print_result(&r, world_ticks);
        CHECK(r.stats.hard_violations == 0,
              "%s hard violations %" PRIu64, kWorlds[i],
              r.stats.hard_violations);
        ++ran;

        /* Determinism spot-check: same world + same seed again. */
        if ((repeat && strstr(kWorlds[i], repeat)) ||
            (!repeat && !only && ticks <= 1024 && i == 0)) {
            World w2;
            SoakResult r2;
            World_init(&w2);
            if (load_named(disc_dir, kWorlds[i], &options, &w2)) {
                run_soak(&w2, kWorlds[i], world_ticks, check_every, &r2);
                printf("REPEAT %s checksum=%016" PRIx64
                       " alive=%zu+%zu %s\n",
                       kWorlds[i], r2.checksum, r2.alive_plants,
                       r2.alive_animals,
                       r2.checksum == r.checksum ? "MATCH" : "DIFFER");
                CHECK(r2.checksum == r.checksum,
                      "%s repeat checksum differs", kWorlds[i]);
                CHECK(r2.alive_plants == r.alive_plants &&
                          r2.alive_animals == r.alive_animals,
                      "%s repeat populations differ", kWorlds[i]);
            } else {
                ++g_failures;
            }
            World_free(&w2);
        }
        World_free(&w);
    }
    CHECK(ran > 0, "at least one world ran (only=%s)",
          only ? only : "(all)");
    printf("session19_soak_test: %d checks, %d failures, %d worlds,"
           " ticks=%" PRIu64 " check_every=%" PRIu64 " seed=%s\n",
           g_checks, g_failures, ran, ticks, check_every,
           seed_set ? "forced" : "file");
    LoadOptions_free(&options);
    return g_failures ? 1 : 0;
}
