/* Session-10 slice C tests: remaining daily hooks
 * (_ScrambleExtinctSpecies/_Randomize*Species,
 * _DoPopulation2Protoype + gene pools, _GetSpeciesStatsDay +
 * census buffers, evaluation score).  Synthetic checks always
 * run; argv[1] = user-supplied SIMLIFE dir enables the disc
 * BREMSBIZ 64-tick checksum-identity check.  NOT in
 * CMakeLists (coordinator wires it like session9c_test:
 * linked simlife_core, argv = disc SIMLIFE dir). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "daily.h"
#include "sim_init.h"
#include "world.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...)                                       \
    do {                                                       \
        ++g_checks;                                            \
        if (!(cond)) {                                         \
            ++g_failures;                                      \
            printf("FAIL %s:%d ", __FILE__, __LINE__);         \
            printf(__VA_ARGS__);                               \
            printf("\n");                                      \
        }                                                      \
    } while (0)

/* ---- synthetic DailyWorldIO fixture -------------------------- */
#define MAX_MEMBERS 64
typedef struct {
    SimState state;
    SimRng rng;
    WeatherFactors weather;
    BioGameState bio;
    uint8_t cell_lo[64 * 64];
    uint8_t pres[64 * 64];
    uint8_t plant_cell[64 * 64];
    uint8_t animal_cell[64 * 64];
    uint8_t zoo_proto[32][1012];
    uint8_t leaf_proto[32][1012];
    uint8_t zoo_inner[32][58];
    uint8_t leaf_inner[32][58];
    uint8_t members[MAX_MEMBERS][0x26];
    uint8_t member_inner[MAX_MEMBERS][58];
    int member_species[MAX_MEMBERS];
    bool member_is_animal[MAX_MEMBERS];
    int member_count;
    DailyWorldIO io;
    CensusBufferRegistry registry;
    int initialize_calls, mutate_calls, combine_calls;
    int free_one_calls, dump_calls, icon_calls, add_one_calls;
    char last_name[16];
} Fixture;

static void put32(uint8_t *p, size_t off, uint32_t v) {
    p[off] = (uint8_t)v;
    p[off + 1] = (uint8_t)(v >> 8);
    p[off + 2] = (uint8_t)(v >> 16);
    p[off + 3] = (uint8_t)(v >> 24);
}
static void put16(uint8_t *p, size_t off, uint16_t v) {
    p[off] = (uint8_t)v;
    p[off + 1] = (uint8_t)(v >> 8);
}

static void fx_for_each(void *ctx, bool is_animal, int16_t species,
                        ForEachMemberMemberFn member_fn) {
    Fixture *f = (Fixture *)ctx;
    for (int i = 0; i < f->member_count; ++i)
        if (f->member_is_animal[i] == is_animal &&
            f->member_species[i] == species)
            member_fn.fn(member_fn.ctx, f->members[i]);
}
static uint8_t *fx_inner_of(void *ctx, uint8_t *member) {
    Fixture *f = (Fixture *)ctx;
    for (int i = 0; i < f->member_count; ++i)
        if (f->members[i] == member)
            return f->member_is_animal[i] ? f->member_inner[i]
                                           : NULL;
    return NULL;
}
static uint8_t *fx_proto_inner_of(void *ctx, uint8_t *proto) {
    Fixture *f = (Fixture *)ctx;
    for (int i = 0; i < 32; ++i) {
        if (f->zoo_proto[i] == proto) return f->zoo_inner[i];
        if (f->leaf_proto[i] == proto) return f->leaf_inner[i];
    }
    return NULL;
}
static uint8_t *fx_initialize(void *ctx, bool is_animal,
                              int16_t index, const char *name) {
    Fixture *f = (Fixture *)ctx;
    ++f->initialize_calls;
    snprintf(f->last_name, sizeof f->last_name, "%s", name);
    uint8_t *proto =
        is_animal ? f->zoo_proto[index] : f->leaf_proto[index];
    uint8_t *inner =
        is_animal ? f->zoo_inner[index] : f->leaf_inner[index];
    memset(proto, 0, 1012);
    memset(inner, 0, 58);
    /* Drop old members of the slot. */
    for (int i = 0; i < f->member_count; ++i)
        if (f->member_is_animal[i] == is_animal &&
            f->member_species[i] == index)
            f->members[i][8] = 0;
    if (is_animal)
        f->io.zoo[index] = proto;
    else
        f->io.leaf[index] = proto;
    initialize_species_core(&f->io, proto, inner, is_animal, index,
                            name);
    return proto;
}
static void fx_free_one(void *ctx, bool is_animal, int16_t index,
                        uint8_t *proto) {
    (void)is_animal;
    (void)index;
    (void)proto;
    ++((Fixture *)ctx)->free_one_calls;
}
static void fx_dump(void *ctx, uint8_t *proto, bool is_animal,
                    bool daily, uint8_t index) {
    (void)proto;
    (void)is_animal;
    (void)daily;
    (void)index;
    ++((Fixture *)ctx)->dump_calls;
}
static void fx_mutate(void *ctx, bool is_animal, uint8_t *genes,
                      uint8_t radiation) {
    (void)is_animal;
    (void)radiation;
    ++((Fixture *)ctx)->mutate_calls;
    genes[0] ^= 0x01;
}
static void fx_combine(void *ctx, bool is_animal, uint8_t *a,
                       uint8_t *b, uint8_t *dst,
                       uint8_t *dst_inner) {
    (void)dst_inner;
    ++((Fixture *)ctx)->combine_calls;
    if (!is_animal) {
        for (int i = 0; i < 10; ++i) dst[i] = (uint8_t)(a[i] & b[i]);
    } else {
        /* dst is the new proto; take parent B genes. */
        memcpy(dst + 0x44, b, 10);
    }
}
static void fx_icon(void *ctx, bool is_animal, int16_t index,
                    uint8_t *proto) {
    (void)is_animal;
    (void)index;
    ++((Fixture *)ctx)->icon_calls;
    proto[0x3ea] = 7;
    proto[0x3eb] = 0x77;
}
static uint8_t *fx_add_one(void *ctx, bool is_animal,
                           int16_t species, int32_t cell, int32_t x,
                           int32_t y) {
    Fixture *f = (Fixture *)ctx;
    (void)cell;
    (void)x;
    (void)y;
    ++f->add_one_calls;
    uint8_t *proto =
        is_animal ? f->io.zoo[species] : f->io.leaf[species];
    if (!proto) return NULL;
    put32(proto, 4,
          (uint32_t)(proto[4] | (proto[5] << 8)) + 1);
    if (!is_animal)
        put32(proto, 8,
              (uint32_t)(proto[8] | (proto[9] << 8)) + 1);
    static uint8_t dummy[0x26];
    return dummy;
}

static void fixture_init(Fixture *f, int32_t seed) {
    memset(f, 0, sizeof *f);
    SimState_init(&f->state);
    init_globals(&f->state, &f->rng, NULL, NULL, NULL);
    SimRng_set_qrand_seed(&f->rng, seed);
    WeatherFactors_init(&f->weather);
    DailyWorldIO_init(&f->io);
    f->io.state = &f->state;
    f->io.rng = &f->rng;
    f->io.weather = &f->weather;
    f->io.cell_lo = f->cell_lo;
    f->io.pres = f->pres;
    f->io.plant_cell = f->plant_cell;
    f->io.animal_cell = f->animal_cell;
    f->io.cols = 64;
    f->io.rows = 64;
    f->io.num_cells = 64 * 64;
    f->io.bio = &f->bio;
    f->io.history_enabled = true;
    f->io.for_each_member.fn = fx_for_each;
    f->io.for_each_member.ctx = f;
    f->io.inner_of.fn = fx_inner_of;
    f->io.inner_of.ctx = f;
    f->io.proto_inner_of.fn = fx_proto_inner_of;
    f->io.proto_inner_of.ctx = f;
    f->io.initialize_species.fn = fx_initialize;
    f->io.initialize_species.ctx = f;
    f->io.free_one_species.fn = fx_free_one;
    f->io.free_one_species.ctx = f;
    f->io.dump_species_data.fn = fx_dump;
    f->io.dump_species_data.ctx = f;
    f->io.mutate_genome.fn = fx_mutate;
    f->io.mutate_genome.ctx = f;
    f->io.combine_genomes.fn = fx_combine;
    f->io.combine_genomes.ctx = f;
    f->io.species_icon.fn = fx_icon;
    f->io.species_icon.ctx = f;
    f->io.add_one.fn = fx_add_one;
    f->io.add_one.ctx = f;
    CensusBufferRegistry_init(&f->registry);
    f->io.census_buffer.fn = census_buffer_resolve;
    f->io.census_buffer.ctx = &f->registry;
}

static uint8_t *add_proto(Fixture *f, bool is_animal, int index,
                          uint32_t pop, uint32_t seeds) {
    uint8_t *proto =
        is_animal ? f->zoo_proto[index] : f->leaf_proto[index];
    memset(proto, 0, 1012);
    memset(is_animal ? f->zoo_inner[index] : f->leaf_inner[index],
           0, 58);
    put32(proto, 4, pop);
    put32(proto, 8, seeds);
    proto[1000] = (uint8_t)index;
    if (is_animal)
        f->io.zoo[index] = proto;
    else
        f->io.leaf[index] = proto;
    return proto;
}

static uint8_t *add_member(Fixture *f, bool is_animal, int species) {
    int i = f->member_count++;
    memset(f->members[i], 0, 0x26);
    memset(f->member_inner[i], 0, 58);
    f->members[i][8] = 1;
    f->member_species[i] = species;
    f->member_is_animal[i] = is_animal;
    return f->members[i];
}

/* ---- census buffers ------------------------------------------- */
static void check_buffers(void) {
    Fixture f;
    fixture_init(&f, 1);
    CHECK(census_buffer_offset(0x148) == 0, "offset 148");
    CHECK(census_buffer_offset(0x180) == 350, "offset 180");
    CHECK(census_buffer_offset(0x164) == 550, "offset 164");
    CHECK(census_buffer_offset(0x184) == 900, "offset 184");
    CHECK(census_buffer_offset(0x17c) == 850, "offset 17c");
    CHECK(census_buffer_offset(0x100) == -1, "offset bogus");
    uint8_t *proto = add_proto(&f, true, 0, 2, 0);
    CHECK(census_buffer_alloc_all(&f.registry,
                                  (const DailyProtoArray *)&f.io.zoo,
                                  (const DailyProtoArray *)&f.io.leaf),
          "alloc all");
    uint8_t *buf = census_buffer_resolve(&f.registry, proto, 0x164);
    CHECK(buf != NULL, "resolve daily age buffer");
    if (buf) buf[3] = 42;
    census_buffer_clear(&f.registry, true, 0);
    CHECK(buf && buf[3] == 0, "clear zeroes buffer");
    census_buffer_free_one(&f.registry, true, 0);
    CHECK(census_buffer_resolve(&f.registry, proto, 0x164) == NULL,
          "free one drops resolver");
    CensusBufferRegistry_free(&f.registry);
}

/* ---- species stats day ---------------------------------------- */
static void check_stats_day(void) {
    Fixture f;
    fixture_init(&f, 2);
    f.state.gLifeSpanExp = 2;
    uint8_t *proto = add_proto(&f, true, 0, 2, 0);
    proto[0x3e1] = 5;
    put16(proto, 0x2b4 + 5 * 2, 2); /* snapshot */
    census_buffer_alloc_all(&f.registry,
                            (const DailyProtoArray *)&f.io.zoo,
                            (const DailyProtoArray *)&f.io.leaf);
    for (int i = 0; i < 2; ++i) {
        uint8_t *m = add_member(&f, true, 0);
        m[9] = 100;                 /* health */
        put16(m, 0x16, 10);         /* age word */
        m[0x21] = 10;               /* lifespan gene */
        put16(m, 12, 50);
        m[0x1c] = 10;               /* ratio 5 */
        put16(m, 16, 40);
        m[0x1d] = 10;               /* ratio 4 */
        put16(m, 10, 30);
        m[0x1e] = 10;               /* ratio 3 */
        put16(m, 20, 20);
        m[0x1f] = 10;               /* ratio 2 */
        put16(m, 0x0e, 200);        /* weight word */
        uint8_t *inner = f.member_inner[f.member_count - 1];
        inner[0x28] = i == 0 ? 1 : 2; /* one female */
        inner[0x29] = 128;
    }
    f.io.data_log_on = true;
    get_species_stats_day(&f.io, proto, 0, 1, 5);
    uint8_t *age = census_buffer_resolve(&f.registry, proto, 0x164);
    uint8_t *health =
        census_buffer_resolve(&f.registry, proto, 0x170);
    uint8_t *sex = census_buffer_resolve(&f.registry, proto, 0x16c);
    uint8_t *weight =
        census_buffer_resolve(&f.registry, proto, 0x184);
    CHECK(health && health[5] == 100, "health avg %d",
          health ? health[5] : -1);
    CHECK(sex && sex[5] == 128, "sex pct %d", sex ? sex[5] : -1);
    /* max_age = (10<<2)*14/10 = 56; age term = (10<<8)/56 = 45 */
    CHECK(age && age[5] == 45, "age avg %d", age ? age[5] : -1);
    CHECK(weight && weight[20] == 200 && weight[21] == 0,
          "weight sum 2 members x 100");
    CHECK(f.dump_calls == 1, "data log dump called");
    /* Yearly tail: decline history + scenario-5 free. */
    f.state.gTheSelectedScenario = 5;
    proto[0x3e0] = 0;
    put16(proto, 0x188, 2);
    put32(proto, 8, 1); /* pop != seeds */
    put32(proto, 0x4e, 3);
    get_species_stats_day(&f.io, proto, 0, 0, 0);
    bool saw_decline = false;
    for (int i = 0; i < 200; ++i)
        if (f.bio.gHistEvent[i] == 0x1a) saw_decline = true;
    CHECK(saw_decline, "yearly decline history 0x1a recorded");
    CensusBufferRegistry_free(&f.registry);
}

/* ---- diversity + eco + evaluation ----------------------------- */
static void check_evaluation(void) {
    Fixture f;
    fixture_init(&f, 3);
    f.state.gNumCells = 4096;
    f.state.gScoreFactor = 10;
    f.state.gYear = 40;
    f.state.gAllStatsOn = 0;
    uint8_t *zoo = add_proto(&f, true, 0, 1, 0);
    uint8_t *leaf = add_proto(&f, false, 0, 1, 0);
    zoo[0x3e1] = 0;
    leaf[0x3e1] = 0;
    put16(zoo, 0x2b4, 10);
    put16(leaf, 0x2b4, 20);
    uint8_t *m = add_member(&f, true, 0);
    m[0x24] = 4 | 1; /* move rows 0 and 1 */
    f.member_inner[0][0x28] = 0x80 | 0x10;
    uint8_t *p = add_member(&f, false, 0);
    p[0x22] = 0x30 | 1 | 0xc | 2;
    get_animal_diversity_stats(&f.io);
    CHECK(f.io.animal_diversity[0][0] == 1 &&
              f.io.animal_diversity[0][1] == 1 &&
              f.io.animal_diversity[1][0] == 1,
          "animal diversity cells");
    CHECK(f.io.animal_move_diversity[0] == 1 &&
              f.io.animal_food_diversity[0] == 1,
          "move/food diversity");
    get_plant_diversity_stats(&f.io);
    CHECK(f.io.plant_diversity[0][0] == 1, "plant diversity cell");
    int32_t eco = get_eco_score_day(&f.io, 0x31);
    CHECK(eco > 0, "eco score positive %d", (int)eco);
    CHECK(get_eco_score_day(&f.io, 0x30) == 0,
          "previous slot empty -> eco 0");
    update_evaluation(&f.io, 1, 0);
    CHECK(f.io.evaluation_score > 0, "evaluation score %d",
          (int)f.io.evaluation_score);
    CHECK(f.state.gLastScore == f.io.evaluation_score,
          "gLastScore updated");
    CHECK(f.io.evaluation_pct_change == 0,
          "first evaluation pct 0");
    int32_t first = f.io.evaluation_score;
    update_evaluation(&f.io, 1, 0);
    CHECK(f.io.evaluation_score == first &&
              f.io.evaluation_pct_change == 0,
          "steady evaluation pct 0");
    /* Census dispatch runs evaluation by default. */
    f.state.gLastScore = 0;
    update_census_bodies(&f.io, NULL);
    CHECK(f.state.gLastScore == first,
          "census bodies run evaluation score");
}

/* ---- gene pools + pop2proto ----------------------------------- */
static void check_pop2(void) {
    Fixture f;
    fixture_init(&f, 4);
    uint8_t *leaf = add_proto(&f, false, 0, 4, 0);
    for (int i = 0; i < 4; ++i) {
        uint8_t *m = add_member(&f, false, 0);
        m[0x1c] = 0x40; /* continue gene 4 bucket 8 */
        m[0x22] = 0xc0 | 0x30 | 0xc | 2 | 1;
        m[0x23] = 0x20;
        m[0x24] = 0xc0 | 5;
    }
    uint16_t pool[64];
    daily_continue_gene_pool(&f.io, leaf, 1, 4, pool);
    CHECK(pool[8] == 4, "plant continue pool bucket");
    daily_discrete_gene_pool(&f.io, leaf, 1, 1, pool);
    CHECK(pool[3] == 4, "plant discrete pool bucket");
    leaf[0x4b] = 0x55;
    do_population2_prototype(&f.io, leaf, false);
    CHECK((leaf[0x44] & 0xf8) == 0x40,
          "plant proto gene4 from pool %02x", leaf[0x44]);
    CHECK((leaf[0x4a] & 0xc0) == 0xc0, "plant discrete gene1");
    CHECK((leaf[0x4a] & 1) == 1,
          "plant discrete gene6 inverted (bit set -> bucket0 -> 1)");

    Fixture g;
    fixture_init(&g, 5);
    uint8_t *zoo = add_proto(&g, true, 0, 16, 0);
    zoo[0x4b] = 0x0f; /* low nibble must be lost (bug) */
    for (int i = 0; i < 4; ++i) {
        uint8_t *m = add_member(&g, true, 0);
        m[0x23] = 0x80; /* continue gene 18 bucket ~16 */
        m[0x24] = 0x0f;
        uint8_t *inner = g.member_inner[g.member_count - 1];
        inner[0x28] = 0xfc | 1;
        inner[0x2d] = 0xc0 | 7;
        inner[0x30] = 0x80 | 9;
    }
    do_population2_prototype(&g.io, zoo, true);
    CHECK((zoo[0x4b] & 0xb) == 0,
          "BUG-PRESERVED proto+0x4b assignment loses low nibble "
          "(only gene4 bit2 may be set afterwards)");
    CHECK(g.zoo_inner[0][0x34] == (0x80 | 9) &&
              g.zoo_inner[0][0x30] == (0xc0 | 7),
          "preference lists carry pool winners with tags");
    DailyHooks hooks = make_daily_hooks(&g.io);
    CHECK(hooks.adjust_all_species_proto.fn != NULL &&
              hooks.scramble_extinct_species.fn != NULL,
          "make_daily_hooks wires adjust+scramble");
    daily_adjust_all_species_proto(&g.io);
    CHECK(1, "adjust all runs");
}

/* ---- initialize / randomize / scramble ------------------------ */
static void check_scramble(void) {
    Fixture f;
    fixture_init(&f, 6);
    f.state.gTheSelectedScenario = 5;
    f.state.gYear = 40;
    f.state.gMarchingMutantNum = 4;
    f.state.gDoPlantMutants = 1;
    f.state.gDoAnimalMutants = 1;
    f.state.gWorldSize = 1;
    f.state.gDefsWords[43] = 3; /* plant populate count */
    f.state.gDefsWords[47] = 2; /* animal populate count */
    f.state.gNumPlantSpecies = 2;
    f.state.gNumAnimalSpecies = 2;
    /* Two live parents per kind + one extinct slot each. */
    for (int i = 0; i < 2; ++i) {
        add_proto(&f, false, i, 5, 1);
        add_proto(&f, true, i, 5, 0);
    }
    add_proto(&f, false, 2, 0, 0); /* extinct plant */
    add_proto(&f, true, 2, 0, 0);  /* extinct animal */
    /* Slot 3 stays null (new species). */
    f.state.gSelectedOrgot = 0;
    f.state.gMeatLeafSelect = 2;
    memcpy(f.leaf_proto[0] + 0xc, "Keeper", 7);
    scramble_extinct_species(&f.io, 0);
    CHECK(f.initialize_calls >= 4,
          "scramble randomizes extinct+null slots (%d)",
          f.initialize_calls);
    CHECK(f.state.gNumPlantSpecies == 3 &&
              f.state.gNumAnimalSpecies == 3,
          "new slots bump species counts %d/%d",
          f.state.gNumPlantSpecies, f.state.gNumAnimalSpecies);
    CHECK(f.add_one_calls > 0, "scramble populates extinct slots");
    bool saw_history = false;
    for (int i = 0; i < 200; ++i)
        if (f.bio.gHistEvent[i] == 0x45) saw_history = true;
    CHECK(saw_history, "scramble history 0x45 recorded");
    CHECK(f.state.gSelectedOrgot == 0 &&
              f.state.gMeatLeafSelect == 2,
          "selection restored by name");
    CHECK(f.leaf_proto[2][0x31] != 0 &&
              f.zoo_proto[2][0x3ed] != 0,
          "randomized thresholds nonzero");
    CHECK(f.icon_calls >= 4, "species icon hook called");
    /* Mix path over several seeds. */
    int mixes = 0;
    for (int seed = 10; seed < 40 && mixes == 0; ++seed) {
        Fixture h;
        fixture_init(&h, seed);
        h.state.gYear = 40;
        h.state.gMarchingMutantNum = 4;
        h.state.gNumPlantSpecies = 2;
        add_proto(&h, false, 0, 5, 1);
        add_proto(&h, false, 1, 5, 1);
        add_proto(&h, false, 2, 0, 0);
        randomize_plant_species(&h.io, 2, false);
        mixes = h.combine_calls;
        if (mixes) {
            CHECK(h.mutate_calls == 2, "both parents mutated");
            CHECK(strncmp(h.last_name, "P40.3", 6) == 0,
                  "plant name format %s", h.last_name);
        }
    }
    CHECK(mixes > 0, "randomize mix path reached");
    /* Initialize core determinism. */
    Fixture a, b;
    fixture_init(&a, 99);
    fixture_init(&b, 99);
    uint8_t *pa = add_proto(&a, true, 0, 0, 0);
    uint8_t *pb = add_proto(&b, true, 0, 0, 0);
    initialize_species_core(&a.io, pa, a.zoo_inner[0], true, 0,
                            "Test");
    initialize_species_core(&b.io, pb, b.zoo_inner[0], true, 0,
                            "Test");
    CHECK(memcmp(pa, pb, 1012) == 0 &&
              memcmp(a.zoo_inner[0], b.zoo_inner[0], 58) == 0,
          "initialize_species_core deterministic");
    CHECK(pa[1000] == 0 && pa[0x31] == 0x3f, "initialize fields");
}

/* ---- disc checksum identity ----------------------------------- */
static void check_disc(const char *dir) {
    char path[1024];
    snprintf(path, sizeof path, "%s/GAMES/BREMSBIZ.LIF", dir);
    FILE *probe = fopen(path, "rb");
    if (!probe)
        snprintf(path, sizeof path, "%s/SIMLIFE/GAMES/BREMSBIZ.LIF",
                 dir);
    else
        fclose(probe);
    World w;
    World_init(&w);
    LoadOptions options;
    LoadOptions_init(&options);
    SlString error;
    sl_string_init(&error);
    if (!load_world(path, &w, &error, &options)) {
        CHECK(0, "load BREMSBIZ: %s", sl_string_cstr(&error));
    } else {
        World_run_ticks(&w, 64);
        CHECK(World_checksum(&w) == 0x81bc66b03e2a054dull /* sweep 2: loaded next-ID = count */ /* session 11: proto colour load-remap fix, notes/session11_expansion.md */,
              "BREMSBIZ 64t checksum identity 0x%016llx",
              (unsigned long long)World_checksum(&w));
    }
    sl_string_free(&error);
    World_free(&w);
}

int main(int argc, char **argv) {
    check_buffers();
    check_stats_day();
    check_evaluation();
    check_pop2();
    check_scramble();
    if (argc >= 2) check_disc(argv[1]);
    printf("session10_daily_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
