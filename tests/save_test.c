// Session 6 slice B: daily block + full edited-world .LIF save.
// Synthetic checks always run; disc checks run when argv[1] is a
// disc extraction dir (reads only, no game data embedded).
// CMake: coordinator adds save_test executable (link simlife_core,
// which must also gain src/daily.cpp) -- see notes/save_writer.md.
// Standalone:
//   g++ -std=c++20 -Wall -Wextra -Isrc tests/save_test.cpp
//     src/data_files.cpp src/file_io.cpp src/game_state_io.cpp
//     src/daily.cpp src/engine.cpp src/sim_one.cpp src/sim_two.cpp
//     src/rng.cpp -o /tmp/save_test

#include <ctype.h>
#include "test_compat.h" /* dirent.h + rmdir, MSVC-safe */
#include <sys/stat.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/daily.h"
#include "../src/data_files.h"
#include "../src/game_state_io.h"


static int g_checks = 0;
static int g_failures = 0;
#define CHECK(cond, ...)                                     \
    do {                                                     \
        ++g_checks;                                          \
        if (!(cond)) {                                       \
            ++g_failures;                                    \
            printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                        \
            printf("\n");                               \
        }                                                    \
    } while (0)

typedef struct { SlString *data; size_t size, cap; } StrVec;
static void strvec_push(StrVec *v, const char *str) {
    SlString item; sl_string_init(&item);
    sl_string_assign(&item, str);
    SL_VEC_PUSH(*v, item);
}
static void strvec_clear(StrVec *v) {
    for (size_t i = 0; i < v->size; ++i) sl_string_free(&v->data[i]);
    v->size = 0;
}
static void strvec_free(StrVec *v) {
    strvec_clear(v);
    SL_VEC_FREE(*v);
}
static bool strvec_contains(const StrVec *v, const char *str) {
    for (size_t i = 0; i < v->size; ++i)
        if (sl_string_eq(&v->data[i], str)) return true;
    return false;
}
static bool strvec_eq(const StrVec *v, const char *const *expect,
                      size_t n) {
    if (v->size != n) return false;
    for (size_t i = 0; i < n; ++i)
        if (!sl_string_eq(&v->data[i], expect[i])) return false;
    return true;
}
typedef struct { StrVec *seq; const char *name; } SeqCtx;
static void seq_rec(void *ctx) {
    SeqCtx *c = (SeqCtx *)ctx;
    strvec_push(c->seq, c->name);
}
static void seq_scramble(void *ctx, int16_t a) {
    SeqCtx *c = (SeqCtx *)ctx;
    char buf[32];
    snprintf(buf, sizeof buf, "scramble%d", (int)a);
    strvec_push(c->seq, buf);
}
static void seq_diversity(void *ctx, int16_t a) {
    SeqCtx *c = (SeqCtx *)ctx;
    char buf[32];
    snprintf(buf, sizeof buf, "div%d", (int)a);
    strvec_push(c->seq, buf);
}
static void seq_evaluation(void *ctx, int16_t a, int16_t b) {
    SeqCtx *c = (SeqCtx *)ctx;
    char buf[32];
    snprintf(buf, sizeof buf, "eval%d,%d", (int)a, (int)b);
    strvec_push(c->seq, buf);
}
static bool bytes_equal(const SlBytes *a, const SlBytes *b) {
    return a->size == b->size &&
           (a->size == 0 || memcmp(a->data, b->data, a->size) == 0);
}
static void bytes_init_fill(SlBytes *b, size_t n, uint8_t v) {
    sl_bytes_init(b);
    sl_bytes_resize(b, n);
    if (v) memset(b->data, v, n);
}
static bool read_file(const char *path, SlBytes *out) {
    sl_bytes_init(out);
    return sl_read_file(path, out);
}
static long first_mismatch(const SlBytes *a, const SlBytes *b) {
    const size_t n = sl_min_sz(a->size, b->size);
    for (size_t i = 0; i < n; ++i)
        if (a->data[i] != b->data[i]) return (long)i;
    return a->size == b->size ? -1 : (long)n;
}
static uint64_t fnv(const SlBytes *b) {
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < b->size; ++i) {
        h ^= b->data[i];
        h *= 1099511628211ull;
    }
    return h;
}
typedef struct { char **data; size_t size, cap; } PathVec;
static const char *path_basename(const char *p) {
    const char *slash = strrchr(p, '/');
    return slash ? slash + 1 : p;
}
static int cmp_path_str(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}
static void collect_lif_recursive(const char *dir, PathVec *out) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 ||
            strcmp(e->d_name, "..") == 0)
            continue;
        char joined[4096];
        if (!sl_path_join(joined, sizeof joined, dir, e->d_name))
            continue;
        struct stat st;
        if (stat(joined, &st) == 0) {
            if (S_ISDIR(st.st_mode)) {
                collect_lif_recursive(joined, out);
            } else if (S_ISREG(st.st_mode)) {
                const char *name = e->d_name;
                size_t len = strlen(name);
                if (len >= 4) {
                    char ext[5];
                    for (int i = 0; i < 4; ++i)
                        ext[i] = (char)toupper(
                            (unsigned char)name[len - 4 + (size_t)i]);
                    ext[4] = '\0';
                    if (strcmp(ext, ".LIF") == 0)
                        SL_VEC_PUSH(*out,
                                    sl_strdup(joined));
                }
            }
        }
    }
    closedir(d);
}

typedef struct {
    StrVec *kills;
    SlBytes *animal_cell, *plant_cell;
} ReaperCtx;
static void reaper_kill_animal(void *ctx, int16_t sp, int32_t cell,
                               int32_t x, int32_t y) {
    ReaperCtx *c = (ReaperCtx *)ctx;
    char buf[32];
    snprintf(buf, sizeof buf, "a%d@%d", (int)sp, (int)cell);
    strvec_push(c->kills, buf);
    CHECK(x == cell % 4 && y == cell / 4, "reaper xy");
    c->animal_cell->data[cell] = 0;
}
static void reaper_kill_plant(void *ctx, int16_t sp, int32_t cell,
                              bool stage) {
    ReaperCtx *c = (ReaperCtx *)ctx;
    char buf[32];
    snprintf(buf, sizeof buf, "p%d@%d", (int)sp, (int)cell);
    strvec_push(c->kills, buf);
    CHECK(stage, "plant stage nonzero");
    c->plant_cell->data[cell] = 0;
}

// ---- daily block order / gates --------------------------------------
static void check_daily_order(void) {
    SimState s; SimState_init(&s);
    s.gDay = 0;
    s.gYear = 3;  // (year&3)==3
    s.gDayOfSeason = 5;
    s.gTheSeason = 0x40;
    s.gVernalEquinox = 4;
    s.gSummerSolstice = 8;
    s.gAutunmalEquinox = 12;
    s.gRovingFoodSources = 1;
    s.gAutoSpeciateOn = 1;
    s.gTheSelectedScenario = 5;
    s.gDroughtInProgress = 1;
    s.gEndingDrought = 1;
    s.gFloodInProgress = 1;
    s.gEndingFlood = 1;
    s.gAnimalPopulation = 0;
    s.gPlagueInProgress = 1;
    s.gSTDInProgress = 1;
    s.gNoDisasters = 0;
    s.gErosionFactor = 1;
    SimRng rng; SimRng_init(&rng);
    SimRng_set_qrand_seed(&rng, 12345);
    WeatherFactors weather; WeatherFactors_init(&weather);
    int16_t sound[11];
    for (int i = 0; i < 11; ++i) sound[i] = 7;
    DailyContext ctx; DailyContext_init(&ctx);
    ctx.state = &s; ctx.rng = &rng; ctx.weather = &weather;
    ctx.sound_count = &sound;
    StrVec seq = {0};
    DailyHooks h; DailyHooks_init(&h);
    SeqCtx rec_ctx[19];
    const char *rec_names[19] = {
        "reaper", "move_food", "daily_stats", "yearly_stats",
        "adjust", NULL, "do_drought", "end_drought", "do_flood",
        "end_flood", "end_plague", "end_std", "census",
        "clear_daily", "end_auto", "generate", "soil", "climate",
        "clear_yearly"};
    for (int i = 0; i < 19; ++i) {
        rec_ctx[i].seq = &seq;
        rec_ctx[i].name = rec_names[i];
    }
#define REC_HOOK(field, idx)                                            \
    do {                                                                \
        h.field.fn = seq_rec;                                           \
        h.field.ctx = &rec_ctx[idx];                                    \
    } while (0)
    REC_HOOK(reaper, 0);
    REC_HOOK(move_food, 1);
    REC_HOOK(get_species_daily_stats, 2);
    REC_HOOK(get_species_yearly_stats, 3);
    REC_HOOK(adjust_all_species_proto, 4);
    h.scramble_extinct_species.fn = seq_scramble;
    h.scramble_extinct_species.ctx = &rec_ctx[5];
    REC_HOOK(do_drought, 6);
    REC_HOOK(end_drought, 7);
    REC_HOOK(do_flood, 8);
    REC_HOOK(end_flood, 9);
    REC_HOOK(end_the_plague, 10);
    REC_HOOK(end_the_std, 11);
    REC_HOOK(update_census_and_eval, 12);
    REC_HOOK(clear_species_daily_stats, 13);
    REC_HOOK(end_auto_disasters, 14);
    REC_HOOK(generate_disaster, 15);
    REC_HOOK(soil_sim, 16);
    REC_HOOK(climate_sim, 17);
    REC_HOOK(clear_species_yearly_stats, 18);
#undef REC_HOOK
    run_daily_block(&ctx, &h);
    // gDay==0: season resets to 0x80, day_of_season 5+1 then reset 0.
    CHECK(s.gTheSeason == 0x80 && s.gDayOfSeason == 0,
          "season/day_of_season %d/%d", s.gTheSeason, s.gDayOfSeason);
    CHECK(sound[0] == 0 && sound[10] == 0, "sound count cleared");
    // Drought/flood gates are RNG-dependent; everything else fixed.
    StrVec fixed = {0};
    for (size_t i = 0; i < seq.size; ++i)
        if (!sl_string_eq(&seq.data[i], "do_drought") &&
            !sl_string_eq(&seq.data[i], "do_flood"))
            strvec_push(&fixed, sl_string_cstr(&seq.data[i]));
    const char *expect[] = {
        "reaper", "move_food", "daily_stats", "yearly_stats", "adjust",
        "scramble0", "end_drought", "end_flood", "end_plague", "end_std",
        "census", "clear_daily", "end_auto", "generate", "clear_yearly"};
    CHECK(strvec_eq(&fixed, expect, sizeof expect / sizeof expect[0]),
          "daily order (%zu entries)", fixed.size);
    if (!strvec_eq(&fixed, expect, sizeof expect / sizeof expect[0]))
        for (size_t i = 0; i < fixed.size; ++i)
            printf("  seq %s\n", sl_string_cstr(&fixed.data[i]));
    strvec_free(&fixed);

    // Non-yearly day at autumnal equinox: soil only, no yearly block,
    // day_of_season increments without reset.
    s.gDay = 12;
    s.gDayOfSeason = 2;
    s.gAnimalPopulation = 5;  // plague/std must not end
    s.gNoDisasters = 1;       // generate must not run
    strvec_clear(&seq);
    run_daily_block(&ctx, &h);
    CHECK(s.gDayOfSeason == 0 && s.gTheSeason == 0x40,
          "autumn season reset %d/%d", s.gDayOfSeason, s.gTheSeason);
    CHECK(strvec_contains(&seq, "soil"),
          "soil sim on autumnal equinox");
    CHECK(!strvec_contains(&seq, "climate"),
          "no climate sim on autumnal equinox");
    CHECK(!strvec_contains(&seq, "yearly_stats"),
          "no yearly stats mid-year");
    CHECK(!strvec_contains(&seq, "end_plague"),
          "plague not ended with animals present");
    CHECK(!strvec_contains(&seq, "generate"),
          "no disaster generation when gNoDisasters");

    // Vernal equinox: climate only.  Erosion 0: neither.
    s.gDay = 4;
    strvec_clear(&seq);
    run_daily_block(&ctx, &h);
    CHECK(strvec_contains(&seq, "climate") &&
              !strvec_contains(&seq, "soil"),
          "climate sim on vernal equinox");
    s.gErosionFactor = 0;
    strvec_clear(&seq);
    run_daily_block(&ctx, &h);
    CHECK(!strvec_contains(&seq, "climate"),
          "no climate sim with erosion factor 0");
    strvec_free(&seq);
}

static void check_move_food(void) {
    // 4x4, food at cell 5 (x1,y1) and cell 0; deterministic seed.
    SlBytes pres, cell_lo;
    bytes_init_fill(&pres, 16, 0);
    bytes_init_fill(&cell_lo, 16, 0);
    pres.data[5] = 0x82;  // food bits + high bit preserved on move-away? no:
    pres.data[0] = 2;     // low bits cleared, high bit stays
    int16_t roving = 1, draw_map = 0, draw_edit = 0;
    MoveFoodIO io; MoveFoodIO_init(&io);
    io.pres = pres.data;
    io.cell_lo = cell_lo.data;
    io.num_cells = 16;
    io.cols = 4;
    io.rows = 4;
    io.roving_food_sources = &roving;
    io.draw_all_map_cells = &draw_map;
    io.draw_all_edit_tiles = &draw_edit;
    SimRng rng; SimRng_init(&rng);
    SimRng_set_qrand_seed(&rng, 99);
    move_food(&io, &rng);
    int food = 0;
    for (size_t i = 0; i < pres.size; ++i)
        if ((pres.data[i] & 7) == 2) ++food;
    CHECK(food == 2, "food count preserved %d", food);
    CHECK(roving == 1 && draw_map == 1 && draw_edit == 1,
          "roving/draw flags %d/%d/%d", roving, draw_map, draw_edit);
    // No food: roving clears.
    memset(pres.data, 0, pres.size);
    move_food(&io, &rng);
    CHECK(roving == 0, "roving cleared when no food");
    sl_bytes_free(&pres);
    sl_bytes_free(&cell_lo);
}

static void check_record_history(void) {
    BioGameState bio; BioGameState_init(&bio);
    SimState s; SimState_init(&s);
    s.gYear = 40;
    s.gDay = 12;
    CHECK(record_history(&bio, &s, true, 3, 0, 7, NULL),
          "record plant event");
    CHECK(bio.gHistSpecies[0] == 0x83 && bio.gHistEvent[0] == 7 &&
              bio.gHistYear[0] == 40 && bio.gHistDay[0] == 12 &&
              bio.gHistEventNextToWrite == 1,
          "history entry fields");
    CHECK(!record_history(&bio, &s, true, 3, 1, 0, NULL),
          "event 0 not recorded");
    CHECK(!record_history(&bio, &s, false, 3, 1, 9, NULL),
          "disabled history not recorded");
    CHECK(record_history(&bio, &s, true, 5, 1, 2, NULL),
          "record dedup event");
    CHECK(!record_history(&bio, &s, true, 5, 1, 2, NULL),
          "dedup event 2 same species");
    CHECK(record_history(&bio, &s, true, 6, 1, 2, NULL),
          "dedup event other species");
    // Wrap at 200.
    bio.gHistEventNextToWrite = 199;
    CHECK(record_history(&bio, &s, true, 1, 1, 9, NULL), "wrap write");
    CHECK(bio.gHistEventNextToWrite == 0, "history ring wraps");
}

static void check_species_stats(void) {
    uint8_t zoo_proto[1012] = {0};
    uint8_t leaf_proto[1012] = {0};
    zoo_proto[4] = 38;   // population
    leaf_proto[4] = 100; // population
    leaf_proto[8] = 30;  // seeds
    leaf_proto[0x146] = 4;
    DailyProtoArray zoo = {0}, leaf = {0};
    zoo[0] = zoo_proto;
    leaf[0] = leaf_proto;
    get_species_daily_stats((const DailyProtoArray *)&zoo,
                            (const DailyProtoArray *)&leaf, 0, NULL,
                            NULL);
    CHECK(zoo_proto[0x2b4] == 38 && leaf_proto[0x2b4] == 70,
          "daily snapshot zoo/leaf %d/%d", zoo_proto[0x2b4],
          leaf_proto[0x2b4]);
    clear_species_daily_stats((const DailyProtoArray *)&zoo,
                              (const DailyProtoArray *)&leaf, 0, NULL);
    CHECK(zoo_proto[0x3e1] == 1 && leaf_proto[0x3e1] == 1,
          "daily index advances");
    zoo_proto[0x3e1] = 49;
    clear_species_daily_stats((const DailyProtoArray *)&zoo,
                              (const DailyProtoArray *)&leaf, 0, NULL);
    CHECK(zoo_proto[0x3e1] == 0, "daily index wraps at 50");
    BioGameState bio; BioGameState_init(&bio);
    bio.gKrillPredStats[0] = 123;
    leaf_proto[0x4e] = 9;  // slot 0 block; slot advances 4 -> 0
    clear_species_yearly_stats((const DailyProtoArray *)&zoo,
                               (const DailyProtoArray *)&leaf, 0, &bio, NULL);
    CHECK(leaf_proto[0x146] == 0 && leaf_proto[0x4e] == 0,
          "yearly slot wraps and clears");
    CHECK(bio.gKrillPredStats[0] == 0, "krill stats zeroed yearly");
    CHECK(zoo_proto[0x3e0] == 1, "yearly index advances");
}

static void check_reaper_and_census(void) {
    SlBytes animal_cell, plant_cell;
    bytes_init_fill(&animal_cell, 16, 0);
    bytes_init_fill(&plant_cell, 16, 0);
    animal_cell.data[3] = 0x80 | 2;
    animal_cell.data[7] = 0x80 | 2;
    plant_cell.data[9] = 0x80 | 0x40 | 1;
    StrVec kills = {0};
    ReaperIO io; ReaperIO_init(&io);
    io.animal_cell = animal_cell.data;
    io.plant_cell = plant_cell.data;
    io.num_cells = 16;
    io.cols_exp = 2;
    io.animal_population = 5;
    io.max_num_animals = 4;  // cull 1
    io.plant_population = 3;
    io.max_num_plants = 2;   // cull 1
    ReaperCtx reaper_ctx;
    reaper_ctx.kills = &kills;
    reaper_ctx.animal_cell = &animal_cell;
    reaper_ctx.plant_cell = &plant_cell;
    io.kill_animal.fn = reaper_kill_animal;
    io.kill_animal.ctx = &reaper_ctx;
    io.kill_plant.fn = reaper_kill_plant;
    io.kill_plant.ctx = &reaper_ctx;
    SimRng rng; SimRng_init(&rng);
    SimRng_set_qrand_seed(&rng, 7);
    reaper(&io, &rng);
    CHECK(kills.size == 2, "reaper kills %zu", kills.size);
    // At/under max: no kills, no RNG consumed for animals/plants.
    io.animal_population = 4;
    io.plant_population = 2;
    strvec_clear(&kills);
    reaper(&io, &rng);
    CHECK(kills.size == 0, "reaper idle at max");
    strvec_free(&kills);
    sl_bytes_free(&animal_cell);
    sl_bytes_free(&plant_cell);

    StrVec seq = {0};
    CensusHooks ch; CensusHooks_init(&ch);
    SeqCtx census_ctx[9];
    const char *census_names[9] = {NULL, "web", "gene", "graph",
                                   "hist", "mort", "pop", "attr",
                                   NULL};
    for (int i = 0; i < 9; ++i) {
        census_ctx[i].seq = &seq;
        census_ctx[i].name = census_names[i];
    }
    ch.diversity.fn = seq_diversity; ch.diversity.ctx = &census_ctx[0];
    ch.food_web.fn = seq_rec; ch.food_web.ctx = &census_ctx[1];
    ch.gene_pool.fn = seq_rec; ch.gene_pool.ctx = &census_ctx[2];
    ch.graph.fn = seq_rec; ch.graph.ctx = &census_ctx[3];
    ch.history.fn = seq_rec; ch.history.ctx = &census_ctx[4];
    ch.mortality.fn = seq_rec; ch.mortality.ctx = &census_ctx[5];
    ch.population.fn = seq_rec; ch.population.ctx = &census_ctx[6];
    ch.attractor.fn = seq_rec; ch.attractor.ctx = &census_ctx[7];
    ch.evaluation.fn = seq_evaluation;
    ch.evaluation.ctx = &census_ctx[8];
    update_census_and_eval_data(&ch);
    const char *expect[] = {"div1", "web",  "gene",
                            "graph", "hist", "mort",
                            "pop",   "attr", "eval1,0"};
    CHECK(strvec_eq(&seq, expect, sizeof expect / sizeof expect[0]),
          "census dispatch order");
    strvec_free(&seq);
}

// ---- save writer, synthetic edited world -----------------------------
static void synthetic_base(LifFile *f) {
    LifFile_init(f);
    memset(f->header.raw, 0, sizeof f->header.raw);
    f->header.raw[1] = 4;
    memcpy(f->header.raw + 2, "TEST", 4);
    memcpy(f->header.raw + 65, "SLZO", 4);
    memcpy(f->header.raw + 69, "SMLS", 4);
    memcpy(f->header.type, "SLZO", 4);
    memcpy(f->header.creator, "SMLS", 4);
    sl_bytes_resize(&f->chunk_raw, 20);
    sl_bytes_resize(&f->bio_raw, 1702);
    f->rows = 4;
    f->cols = 4;
}

static void check_save_synthetic(void) {
    // Member encoders.
    uint8_t member[38] = {0};
    member[4] = 0x78; member[5] = 0x56; member[6] = 0x34; member[7] = 0x12;
    member[8] = 0x61;
    uint8_t pollen[10];
    memset(pollen, 0xab, sizeof pollen);
    MemberRecord pm; MemberRecord_init(&pm);
    encode_plant_member_record(2, 3, 1, member, pollen, &pm);
    CHECK(pm.raw.size == 48 && pm.species_index == 2 &&
              pm.flags == 1 && pm.pollen_offset == 38,
          "plant member encode");
    CHECK(pm.raw.data[4] == 0 && pm.raw.data[5] == 3 && pm.raw.data[6] == 0 &&
              pm.raw.data[7] == 1,
          "plant member xy BE");
    CHECK(pm.raw.data[8] == 0x12 && pm.raw.data[11] == 0x78, "member id BE");
    uint8_t inner[58] = {0};
    inner[0] = 5; inner[2] = 9; inner[3] = 0x77;
    MemberRecord am; MemberRecord_init(&am);
    encode_animal_member_record(1, member, inner, NULL, pollen,
                                false, &am);
    CHECK(am.raw.size == 98 && am.pollen_offset == 88 &&
              am.raw.data[88] == 0xab,
          "animal pollen-only correct offset");
    CHECK(am.raw.data[3] == 0x77 && am.raw.data[5] == 5 && am.raw.data[6] == 0 &&
              am.raw.data[7] == 9,
          "animal inner fields");
    MemberRecord am_bug; MemberRecord_init(&am_bug);
    encode_animal_member_record(1, member, inner, NULL, pollen,
                                true, &am_bug);
    CHECK(am_bug.raw.size == 98 && am_bug.raw.data[88] == 0,
          "windows pollen bug reproduced on request");
    MemberRecord_free(&pm);
    MemberRecord_free(&am);
    MemberRecord_free(&am_bug);

    // Edited world via EditedWorldView: 4x4, 1 plant + 1 animal
    // species, 2 plants (one dead), 2 animals (one dead).
    LifFile base; synthetic_base(&base);
    SlBytes layers[5];
    for (int i = 0; i < 5; ++i) bytes_init_fill(&layers[i], 16, 0);
    layers[2].data[5] = 0x80;  // plant species 0 at cell 5
    layers[2].data[6] = 0x80;  // dead plant's cell (must be skipped)
    Proto1012 leaf_protos[1] = {{{0}}}, zoo_protos[1] = {{{0}}};
    memcpy(leaf_protos[0].bytes + 0xc, "Fern", 5);
    memcpy(zoo_protos[0].bytes + 0xc, "Bug", 4);
    zoo_protos[0].bytes[0x3ea] = 3;  // colour, remapped (flag 0)
    SlBytes plant_model, animal_model;
    bytes_init_fill(&plant_model, 2 * 0x26, 0);
    bytes_init_fill(&animal_model, 2 * 0x26, 0);
    plant_model.data[8] = 1;
    plant_model.data[0x26 + 8] = 0;  // dead
    animal_model.data[8] = 1;
    animal_model.data[0x26 + 8] = 0;
    uint16_t plant_sp[2] = {0, 0}, animal_sp[2] = {0, 0};
    int32_t plant_cell[2] = {5, 6};
    SlBytes plant_pollen, animal_pollen, animal_fathers, animal_inner;
    bytes_init_fill(&plant_pollen, 20, 0x11);
    bytes_init_fill(&animal_pollen, 20, 0x22);
    bytes_init_fill(&animal_fathers, 68, 0x33);
    bytes_init_fill(&animal_inner, 2 * 58, 0);
    animal_inner.data[0] = 2; animal_inner.data[2] = 3;
    char plant_has[2] = {1, 0}, animal_has_p[2] = {1, 0},
        animal_has_f[2] = {0, 0};
    EditedWorldView view; EditedWorldView_init(&view);
    view.rows = 4;
    view.cols = 4;
    for (int i = 0; i < 5; ++i) {
        view.layers[i].data = layers[i].data;
        view.layers[i].size = layers[i].size;
    }
    view.leaf_protos.data = leaf_protos; view.leaf_protos.size = 1;
    view.zoo_protos.data = zoo_protos; view.zoo_protos.size = 1;
    view.plant_member_model.data = plant_model.data;
    view.plant_member_model.size = plant_model.size;
    view.plant_member_species.data = plant_sp;
    view.plant_member_species.size = 2;
    view.plant_member_cell.data = plant_cell;
    view.plant_member_cell.size = 2;
    view.plant_pollen.data = plant_pollen.data;
    view.plant_pollen.size = plant_pollen.size;
    view.plant_has_pollen.data = plant_has;
    view.plant_has_pollen.size = 2;
    view.animal_member_model.data = animal_model.data;
    view.animal_member_model.size = animal_model.size;
    view.animal_member_species.data = animal_sp;
    view.animal_member_species.size = 2;
    view.animal_inner_model.data = animal_inner.data;
    view.animal_inner_model.size = animal_inner.size;
    view.animal_pollen.data = animal_pollen.data;
    view.animal_pollen.size = animal_pollen.size;
    view.animal_has_pollen.data = animal_has_p;
    view.animal_has_pollen.size = 2;
    view.animal_fathers.data = animal_fathers.data;
    view.animal_fathers.size = animal_fathers.size;
    view.animal_has_fathers.data = animal_has_f;
    view.animal_has_fathers.size = 2;

    BioGameState bio; BioGameState_init(&bio);
    bio.gTime = 1000;
    bio.gTicksPerDayExp = 5;
    bio.gDaysPerYearExp = 4;
    SimState state; SimState_init(&state);
    apply_bio_game_state(&bio, &state);
    state.gDaysPerYear = 16;
    // Tick one day: gTime += 32, daily block runs.
    state.gTime += 32;
    do_day_calculation(&state);
    CHECK(state.gTimeOfDay == (1032 % 32), "tick tod");
    LifSaveOptions opts; LifSaveOptions_init(&opts);
    opts.world_name.has = true;
    sl_string_assign(&opts.world_name.value, "Edited World");
    SlBytes out; sl_bytes_init(&out);
    SlString err; sl_string_init(&err);
    CHECK(save_edited_world(&base, &view, &bio, &state, 4242, &opts, &out, &err),
          "save edited world: %s", sl_string_cstr(&err));
    LifFile back; LifFile_init(&back);
    CHECK(parse_lif_file(&out, &back, &err),
          "reparse edited: %s", sl_string_cstr(&err));
    CHECK(sl_string_eq(&back.world_name, "Edited World"),
          "world name %s",
          sl_string_cstr(&back.world_name));
    CHECK(back.plant_members == 1 && back.animal_members == 1,
          "alive-only members %d/%d", back.plant_members,
          back.animal_members);
    CHECK(back.flags == 0x7f, "flags 0x%02x", back.flags);
    CHECK(back.plant_member_records.data[0].raw.data[5] == 1 &&
              back.plant_member_records.data[0].raw.data[7] == 1,
          "plant xy from cell 5");
    CHECK(sl_string_eq(&back.animal_records.data[0].name, "Bug") &&
              sl_string_eq(&back.plant_records.data[0].name, "Fern"),
          "species names from protos");
    // Colour 3 -> save palette[3] = 10.
    CHECK(back.animal_records.data[0].color == 10,
          "colour remap %d", back.animal_records.data[0].color);
    BioGameState bio2; BioGameState_init(&bio2);
    CHECK(decode_bio_game_rec(back.bio_raw.data, back.bio_raw.size, &bio2),
          "decode saved bio");
    CHECK(bio2.gTime == 1032 && bio2.rng_seed == 4242,
          "saved time/seed %d/%d", bio2.gTime, bio2.rng_seed);
    // Round-trip checksum: save the reparsed file unedited, identical.
    SlBytes out2; sl_bytes_init(&out2);
    LifSaveOptions preserve; LifSaveOptions_init(&preserve);
    CHECK(save_lif_file(&back, &bio2, &preserve, &out2, &err),
          "resave reparsed: %s", sl_string_cstr(&err));
    CHECK(first_mismatch(&out, &out2) == -1 && fnv(&out) == fnv(&out2),
          "load->save->load byte/checksum equality (mismatch %ld)",
          first_mismatch(&out, &out2));

    // Original-Windows container mode: documented diffs.
    LifSaveOptions win; LifSaveOptions_init(&win);
    win.original_windows = true;
    win.world_name.has = true;
    sl_string_assign(&win.world_name.value, "Edited World");
    win.timestamp.has = true;
    win.timestamp.value = 2800000000u;
    SlBytes outw; sl_bytes_init(&outw);
    CHECK(save_edited_world(&base, &view, &bio, &state, 4242, &win, &outw, &err),
          "save windows mode: %s", sl_string_cstr(&err));
    LifFile backw; LifFile_init(&backw);
    CHECK(parse_lif_file(&outw, &backw, &err),
          "reparse windows mode: %s", sl_string_cstr(&err));
    CHECK(backw.chunk_inner_len == backw.header.data_fork_len,
          "windows chunk inner == fork");
    CHECK(backw.bio_raw.data[0x564] == 0 && backw.bio_raw.data[0x565] == 1,
          "windows has-name word");
    CHECK(outw.size == 128u + backw.header.data_fork_len,
          "windows mode no padding");

    // Removing all life/layers recomputes flags.
    LifFile empty; LifFile_init(&empty);
    LifFile_copy(&empty, &back);
    for (size_t i = 0; i < empty.plant_member_records.size; ++i)
        MemberRecord_free(&empty.plant_member_records.data[i]);
    empty.plant_member_records.size = 0;
    for (size_t i = 0; i < empty.animal_member_records.size; ++i)
        MemberRecord_free(&empty.animal_member_records.data[i]);
    empty.animal_member_records.size = 0;
    sl_bytes_clear(&empty.layers[4]);
    SlBytes out3; sl_bytes_init(&out3);
    CHECK(save_lif_file(&empty, &bio2, &preserve, &out3, &err),
          "save emptied: %s", sl_string_cstr(&err));
    LifFile back3; LifFile_init(&back3);
    CHECK(parse_lif_file(&out3, &back3, &err),
          "reparse emptied: %s", sl_string_cstr(&err));
    CHECK(back3.flags == 0x3c, "emptied flags 0x%02x", back3.flags);
    CHECK(back3.layers[4].size == 0 && back3.layer_bytes == 4 * 16,
          "absent layer handling");
    LifFile_free(&base);
    for (int i = 0; i < 5; ++i) sl_bytes_free(&layers[i]);
    sl_bytes_free(&plant_model); sl_bytes_free(&animal_model);
    sl_bytes_free(&plant_pollen); sl_bytes_free(&animal_pollen);
    sl_bytes_free(&animal_fathers); sl_bytes_free(&animal_inner);
    EditedWorldView_free(&view);
    LifSaveOptions_free(&opts);
    LifSaveOptions_free(&preserve);
    LifSaveOptions_free(&win);
    sl_bytes_free(&out); sl_bytes_free(&out2);
    sl_bytes_free(&outw); sl_bytes_free(&out3);
    sl_string_free(&err);
    LifFile_free(&back); LifFile_free(&backw);
    LifFile_free(&empty); LifFile_free(&back3);
}

// ---- disc checks ------------------------------------------------------
static void check_disc(const char *dir) {
    PathVec lif = {0};
    collect_lif_recursive(dir, &lif);
    if (lif.size > 1)
        qsort(lif.data, lif.size, sizeof(char *), cmp_path_str);
    CHECK(lif.size == 6, "disc LIF count %zu", lif.size);
    for (size_t pi = 0; pi < lif.size; ++pi) {
        const char *p = lif.data[pi];
        const char *filename = path_basename(p);
        SlBytes data;
        read_file(p, &data);
        LifFile f; LifFile_init(&f);
        SlString err; sl_string_init(&err);
        CHECK(parse_lif_file(&data, &f, &err), "%s parse: %s",
              filename, sl_string_cstr(&err));
        BioGameState bio; BioGameState_init(&bio);
        CHECK(decode_bio_game_rec(f.bio_raw.data, f.bio_raw.size, &bio),
              "%s decode", filename);
        // Unedited save: byte-identical.
        SlBytes out; sl_bytes_init(&out);
        LifSaveOptions preserve; LifSaveOptions_init(&preserve);
        CHECK(save_lif_file(&f, &bio, &preserve, &out, &err),
              "%s save unedited: %s", filename,
              sl_string_cstr(&err));
        CHECK(first_mismatch(&data, &out) == -1,
              "%s unedited save mismatch at %ld",
              filename, first_mismatch(&data, &out));
        // Edited: tick one day in state, drop one member if any,
        // flip a layer byte, rename.  Reload and verify state.
        SimState state; SimState_init(&state);
        apply_bio_game_state(&bio, &state);
        state.gDaysPerYear = 16;
        const int32_t ticks_per_day =
            1 << (int)(bio.gTicksPerDayExp);
        state.gTime += ticks_per_day;
        do_day_calculation(&state);
        LifFile edited; LifFile_init(&edited);
        LifFile_copy(&edited, &f);
        size_t dropped = 0;
        if (edited.plant_member_records.size != 0) {
            MemberRecord_free(&edited.plant_member_records
                                   .data[edited.plant_member_records
                                             .size - 1]);
            edited.plant_member_records.size--;
            dropped = 1;
        } else if (edited.animal_member_records.size != 0) {
            MemberRecord_free(&edited.animal_member_records
                                   .data[edited.animal_member_records
                                             .size - 1]);
            edited.animal_member_records.size--;
            dropped = 1;
        }
        if (edited.layers[0].size != 0)
            edited.layers[0].data[0] ^= 0x01;
        LifSaveOptions opts; LifSaveOptions_init(&opts);
        opts.world_name.has = true;
        {
            char stem[256];
            snprintf(stem, sizeof stem, "%s", filename);
            char *dot = strrchr(stem, '.');
            if (dot) *dot = '\0';
            sl_string_assign(&opts.world_name.value, "Edited ");
            sl_string_append(&opts.world_name.value, stem);
        }
        SlBytes eout; sl_bytes_init(&eout);
        CHECK(save_lif_file_with_state(&edited, &bio, &state,
                                       bio.rng_seed, &opts, &eout,
                                       &err),
              "%s save edited: %s", filename,
              sl_string_cstr(&err));
        LifFile back; LifFile_init(&back);
        CHECK(parse_lif_file(&eout, &back, &err),
              "%s reparse edited: %s", filename,
              sl_string_cstr(&err));
        CHECK(sl_string_eq(&back.world_name,
                           sl_string_cstr(&opts.world_name.value)),
              "%s edited name", filename);
        CHECK((size_t)(back.plant_members +
                       back.animal_members) ==
                  f.plant_member_records.size +
                      f.animal_member_records.size - dropped,
              "%s edited member count", filename);
        BioGameState bio2; BioGameState_init(&bio2);
        CHECK(decode_bio_game_rec(back.bio_raw.data,
                                  back.bio_raw.size, &bio2),
              "%s decode edited", filename);
        CHECK(bio2.gTime == bio.gTime + ticks_per_day,
              "%s edited gTime %d", filename, bio2.gTime);
        // Save the reloaded edited world again: stable bytes.
        SlBytes eout2; sl_bytes_init(&eout2);
        CHECK(save_lif_file(&back, &bio2, &preserve, &eout2, &err),
              "%s resave edited: %s", filename,
              sl_string_cstr(&err));
        CHECK(first_mismatch(&eout, &eout2) == -1 &&
                  fnv(&eout) == fnv(&eout2),
              "%s edited round-trip stable (mismatch %ld)",
              filename, first_mismatch(&eout, &eout2));
        printf("%s: unedited byte-identical, edited round-trip "
               "ok (fnv %016llx)\n",
               filename, (unsigned long long)fnv(&eout));
        sl_bytes_free(&data);
        LifFile_free(&f);
        sl_string_free(&err);
        sl_bytes_free(&out);
        LifSaveOptions_free(&preserve);
        LifFile_free(&edited);
        LifSaveOptions_free(&opts);
        sl_bytes_free(&eout);
        LifFile_free(&back);
        sl_bytes_free(&eout2);
    }
    for (size_t i = 0; i < lif.size; ++i) free(lif.data[i]);
    SL_VEC_FREE(lif);
}


// ---- session 7 daily bodies -----------------------------------------
typedef struct {
    SimState state;
    SimRng rng;
    WeatherFactors weather;
    SlBytes cell_lo, pres, plant_cell, animal_cell;
    DailyWorldIO io;
} DailyFixture;
static void DailyFixture_init(DailyFixture *f) {
    SimState_init(&f->state);
    SimRng_init(&f->rng);
    WeatherFactors_init(&f->weather);
    bytes_init_fill(&f->cell_lo, 256, 0);
    bytes_init_fill(&f->pres, 256, 0);
    bytes_init_fill(&f->plant_cell, 256, 0);
    bytes_init_fill(&f->animal_cell, 256, 0);
    DailyWorldIO_init(&f->io);
    f->io.state = &f->state;
    f->io.rng = &f->rng;
    f->io.weather = &f->weather;
    f->io.cell_lo = f->cell_lo.data;
    f->io.pres = f->pres.data;
    f->io.plant_cell = f->plant_cell.data;
    f->io.animal_cell = f->animal_cell.data;
    f->io.cols = 16;
    f->io.rows = 16;
    f->io.num_cells = 256;
    f->state.gLastKnownDifficulty = 0x842;
    f->state.gNumCells = 256;
    SimRng_set_qrand_seed(&f->rng, 12345);
}
static void DailyFixture_free(DailyFixture *f) {
    sl_bytes_free(&f->cell_lo);
    sl_bytes_free(&f->pres);
    sl_bytes_free(&f->plant_cell);
    sl_bytes_free(&f->animal_cell);
}
typedef struct {
    uint8_t *member, *member_a, *member_b, *proto1;
    DailyFixture *fixture;
    int *counter;
} FixtureCtx;
static uint8_t *fixture_find_animal(void *ctx, int32_t cell) {
    FixtureCtx *c = (FixtureCtx *)ctx; (void)cell;
    return c->member;
}
static int32_t fixture_plant_weight_lt2(void *ctx, int32_t cell) {
    (void)ctx;
    return cell < 2 ? 100 : 0;
}
static int32_t fixture_plant_weight_100(void *ctx, int32_t cell) {
    (void)ctx; (void)cell;
    return 100;
}
static bool fixture_census_closed(void *ctx, int16_t id) {
    (void)ctx; (void)id;
    return false;
}
static void fixture_census_update(void *ctx, int16_t id) {
    FixtureCtx *c = (FixtureCtx *)ctx; (void)id;
    ++*c->counter;
}
static uint8_t *fixture_add_one_count(void *ctx, bool is_animal,
                                      int16_t species, int32_t cell,
                                      int32_t x, int32_t y) {
    FixtureCtx *c = (FixtureCtx *)ctx;
    (void)is_animal; (void)species; (void)cell; (void)x; (void)y;
    ++*c->counter;
    static uint8_t dummy[0x26];
    return dummy;
}
static uint8_t *fixture_add_one(void *ctx, bool is_animal,
                                int16_t species, int32_t cell,
                                int32_t x, int32_t y) {
    (void)ctx; (void)is_animal; (void)species; (void)cell;
    (void)x; (void)y;
    static uint8_t dummy[0x26];
    return dummy;
}
static uint8_t *fixture_inner_null(void *ctx, uint8_t *member) {
    (void)ctx; (void)member;
    return NULL;  // plant
}
static int16_t fixture_copy_species(void *ctx, bool is_animal,
                                    int16_t src) {
    FixtureCtx *c = (FixtureCtx *)ctx;
    (void)is_animal; (void)src;
    c->proto1[0x3e8] = 1;
    c->fixture->io.leaf[1] = c->proto1;
    ++c->fixture->state.gNumPlantSpecies;
    return 1;
}
static void fixture_change_species(void *ctx, bool is_animal,
                                   uint8_t *member, int32_t cell,
                                   int16_t from, int16_t to) {
    FixtureCtx *c = (FixtureCtx *)ctx;
    (void)is_animal; (void)member; (void)cell; (void)from; (void)to;
    ++*c->counter;
}
static void fixture_for_each_member(void *ctx, bool is_animal,
                                    int16_t species,
                                    ForEachMemberMemberFn member_fn) {
    FixtureCtx *c = (FixtureCtx *)ctx;
    (void)is_animal; (void)species;
    member_fn.fn(member_fn.ctx, c->member_a);
    member_fn.fn(member_fn.ctx, c->member_b);
}
static int32_t fixture_member_cell(void *ctx, uint8_t *m) {
    FixtureCtx *c = (FixtureCtx *)ctx;
    return m == c->member_a ? 10 : 20;
}

static void check_disaster_bodies(void) {
    // Drought: isolated water cell (0 neighbours) always dries;
    // water surrounded by water stays.
    {
        DailyFixture f;
        DailyFixture_init(&f);
        f.state.gFloodDroughtOdds = 0;
        f.cell_lo.data[5 * 16 + 5] = 0x40;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
                f.cell_lo.data[(10 + dy) * 16 + 10 + dx] = 0x40;
        do_drought(&f.io);
        CHECK(!(f.cell_lo.data[5 * 16 + 5] & 0x40) &&
                  (f.cell_lo.data[5 * 16 + 5] & 4),
              "drought isolated water dries");
        CHECK(f.cell_lo.data[10 * 16 + 10] & 0x40,
              "drought surrounded water stays");
        CHECK(f.state.gEndDroughtCount == 1, "drought count");
        // End drought at count 1: riverbeds refill.
        f.cell_lo.data[3] = 0x80;
        end_drought(&f.io);
        CHECK((f.cell_lo.data[3] & 0x44) == 0x44, "end drought refill");
        CHECK(f.state.gEndingDrought == 0, "ending drought cleared");
        DailyFixture_free(&f);
    }
    // Flood: dry pres-8 cell surrounded by water floods even at
    // odds 0; isolated dry cell does not.
    {
        DailyFixture f;
        DailyFixture_init(&f);
        f.state.gFloodDroughtOdds = 0;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
                if (dx || dy)
                    f.cell_lo.data[(8 + dy) * 16 + 8 + dx] = 0x40;
        f.pres.data[8 * 16 + 8] = 8;
        f.pres.data[2 * 16 + 2] = 8;
        do_flood(&f.io);
        CHECK((f.cell_lo.data[8 * 16 + 8] & 0x44) == 0x44,
              "flood surrounded cell");
        CHECK(!(f.cell_lo.data[2 * 16 + 2] & 0x40), "flood isolated dry");
        CHECK(f.state.gEndFloodCount == 1, "flood count");
        DailyFixture_free(&f);
    }
    // Plague end clears member bit1 and flags.
    {
        DailyFixture f;
        DailyFixture_init(&f);
        uint8_t member[0x26] = {0};
        member[8] = 3;
        f.animal_cell.data[10] = 0x80;
        f.state.gWorldPopulation = 1;
        f.state.gPlagueInProgress = 1;
        f.state.gAutoPlagueDisaster = 1;
        FixtureCtx fctx = {0}; fctx.member = member;
        f.io.find_animal.fn = fixture_find_animal;
        f.io.find_animal.ctx = &fctx;
        end_the_plague(&f.io);
        CHECK(member[8] == 1, "plague bit cleared");
        CHECK(f.state.gPlagueInProgress == 0 &&
                  f.state.gAutoPlagueDisaster == 0,
              "plague flags cleared");
        DailyFixture_free(&f);
    }
    // Heat/cold wave factor adjustments round-trip.
    {
        DailyFixture f;
        DailyFixture_init(&f);
        daily_start_heat_wave(&f.io);
        CHECK(f.weather.year_temp_factor == 8 &&
                  f.weather.shifted_temp == 1,
              "heat wave factors");
        daily_end_heat_wave(&f.io);
        CHECK(f.weather.year_temp_factor == 0 &&
                  f.weather.shifted_temp == 0,
              "heat wave end factors");
        DailyFixture_free(&f);
    }
    // Fire: start lights dry staged plants; check_if_fire_out
    // ends when none lit.
    {
        DailyFixture f;
        DailyFixture_init(&f);
        for (int i = 0; i < 256; i += 3) f.plant_cell.data[i] = 0xa0;
        f.state.gFireInProgress = 1;
        f.state.gAutoFireDisaster = 1;
        start_a_fire(&f.io, 3);
        int lit = 0;
        for (size_t i = 0; i < f.pres.size; ++i)
            if ((f.pres.data[i] & 7) == 6) ++lit;
        CHECK(lit == 3, "start fire lit %d", lit);
        daily_check_if_fire_out(&f.io);
        CHECK(f.state.gFireInProgress == 1, "fire still in progress");
        for (size_t i = 0; i < f.pres.size; ++i) f.pres.data[i] &= 0xf8;
        daily_check_if_fire_out(&f.io);
        CHECK(f.state.gFireInProgress == 0 &&
                  f.state.gAutoFireDisaster == 0,
              "fire out clears flags");
        DailyFixture_free(&f);
    }
    // Dozer moves and clears cellLo water/river bits at target.
    {
        DailyFixture f;
        DailyFixture_init(&f);
        f.state.gDozerCellnum = 8 * 16 + 8;
        f.state.gDozerDir = 2;  // right
        f.cell_lo.data[8 * 16 + 9] = 0xc0;
        do_dozer(&f.io);
        CHECK(f.state.gDozerCellnum == 8 * 16 + 9 ||
                  f.state.gDozerDir != 2,
              "dozer moved/turned");
        if (f.state.gDozerCellnum == 8 * 16 + 9)
            CHECK(!(f.cell_lo.data[8 * 16 + 9] & 0xc0),
                  "dozer cleared water bits");

        DailyFixture_free(&f);
    }
    // Generate/end-auto determinism + unknown difficulty no-op.
    {
        DailyFixture a, b;
        DailyFixture_init(&a); DailyFixture_init(&b);
        a.state.gAnimalPopulation = 10;
        a.state.gPlantPopulation = 10;
        a.state.gWorldPopulation = 20;
        memcpy(&b.state, &a.state, sizeof b.state);
        for (int i = 0; i < 200; ++i) {
            generate_disaster(&a.io);
            end_auto_disasters(&a.io);
            generate_disaster(&b.io);
            end_auto_disasters(&b.io);
        }
        CHECK(bytes_equal(&a.cell_lo, &b.cell_lo) &&
                  bytes_equal(&a.pres, &b.pres),
              "disaster determinism");
        DailyFixture c;
        DailyFixture_init(&c);
        c.state.gLastKnownDifficulty = 0;
        const uint32_t seed_before = MsCrtRand_raw_seed(SimRng_crt(&c.rng));
        generate_disaster(&c.io);
        end_auto_disasters(&c.io);
        CHECK(MsCrtRand_raw_seed(SimRng_crt(&c.rng)) == seed_before,
              "unknown difficulty draws no RNG");
        DailyFixture_free(&a);
        DailyFixture_free(&b);
        DailyFixture_free(&c);
    }
    // Comet: climate scramble consumes RNG, cold wave starts.
    {
        DailyFixture f;
        DailyFixture_init(&f);
        do_comet_strike(&f.io);
        CHECK(f.state.gColdWaveInProgress == 1, "comet cold wave");
        CHECK(f.weather.year_temp_factor == -8, "comet temp factor");
        CHECK(f.state.gRedrawWeather == 1, "comet redraw weather");

        DailyFixture_free(&f);
    }
    // Teleport: plants move to empty cells, count preserved.
    {
        DailyFixture f;
        DailyFixture_init(&f);
        f.state.gPlantPopulation = 4;
        for (int i = 0; i < 4; ++i) f.plant_cell.data[i * 17] = 0xa0;
        teleport_disaster(&f.io);
        int plants = 0;
        for (size_t i = 0; i < f.plant_cell.size; ++i)
            if (f.plant_cell.data[i] & 0x80) ++plants;
        CHECK(plants == 4, "teleport plant count %d", plants);

        DailyFixture_free(&f);
    }
}

static void check_soil_climate(void) {
    // Climate: biomass above factor raises level; zero biomass
    // with zero ext odds never decays.
    {
        DailyFixture f;
        DailyFixture_init(&f);
        {
            static const int32_t factors[7] = {0, 10, 20, 30, 40, 50, 60};
            memcpy(f.state.gSoilBioMassFactors, factors,
                   sizeof factors);
        }
        memset(f.state.gSoilClimateExt, 0,
               sizeof f.state.gSoilClimateExt);
        f.cell_lo.data[0] = 0;         // level 0, biomass 100 -> level 1
        f.cell_lo.data[2] = 0x38;      // level 7 stays
        f.io.plant_weight.fn = fixture_plant_weight_lt2;
        f.io.plant_weight.ctx = NULL;
        climate_sim(&f.io);
        CHECK((f.cell_lo.data[0] & 0x38) == 8, "climate level up %02x",
              f.cell_lo.data[0]);
        CHECK((f.cell_lo.data[2] & 0x38) == 0x38, "climate level cap");

        DailyFixture_free(&f);
    }
    // Soil: only the year's quadrant blocks are processed.
    {
        DailyFixture f;
        DailyFixture_init(&f);
        f.state.gYear = 1;  // quadrant: x&2==0, y&2==0 (y odd here)
        {
            static const int32_t factors[7] = {0, 10, 20, 30, 40, 50, 60};
            memcpy(f.state.gSoilBioMassFactors, factors,
                   sizeof factors);
        }
        memset(f.state.gSoilClimateExt, 0,
               sizeof f.state.gSoilClimateExt);
        f.io.plant_weight.fn = fixture_plant_weight_100;
        f.io.plant_weight.ctx = NULL;
        soil_sim(&f.io);
        CHECK((f.cell_lo.data[1 * 16 + 0] & 0x38) == 8,
              "soil quadrant cell raised");
        CHECK((f.cell_lo.data[1 * 16 + 2] & 0x38) == 0,
              "soil other quadrant untouched");

        DailyFixture_free(&f);
    }
    // Smooth moisture: uniform level stays uniform at visited
    // cells; buffer-swap leaves unvisited cells from scratch.
    {
        DailyFixture f;
        DailyFixture_init(&f);
        memset(f.cell_lo.data, 0x18, f.cell_lo.size);  // level 3
        smooth_the_moisture(&f.io, 2, false);
        CHECK((f.cell_lo.data[4 * 16 + 4] & 0x38) == 0x18,
              "smooth uniform visited");

        DailyFixture_free(&f);
    }
    // Collect garbage: leading all-dead blocks freed only.
    {
        uint8_t proto[1012] = {0};
        proto[0] = 100;
        CollectGarbageBlock block_data[4] = {
            {10, false}, {5, false}, {7, true}, {3, false}};
        CollectGarbageBlocks blocks;
        CollectGarbageBlocks_init(&blocks);
        for (int i = 0; i < 4; ++i) SL_VEC_PUSH(blocks, block_data[i]);
        int32_t freed = collect_garbage(proto, &blocks);
        CollectGarbageBlocks_free(&blocks);
        CHECK(freed == 15 && proto[0] == 85,
              "collect garbage freed %d cap %d", freed, proto[0]);
    }
    // Census bodies: closed windows are no-ops.
    {
        DailyFixture f;
        DailyFixture_init(&f);
        int updates = 0;
        FixtureCtx fctx = {0}; fctx.counter = &updates;
        f.io.census_window_open.fn = fixture_census_closed;
        f.io.census_window_open.ctx = NULL;
        f.io.census_update_window.fn = fixture_census_update;
        f.io.census_update_window.ctx = &fctx;
        CensusHooks no_hooks; CensusHooks_init(&no_hooks);
        update_census_bodies(&f.io, &no_hooks);
        CHECK(updates == 0, "census closed-window no-op");

        DailyFixture_free(&f);
    }
}

static void check_populate_autospeciate(void) {
    // Populate: grouped placement adds requested count on dry land.
    {
        DailyFixture f;
        DailyFixture_init(&f);
        f.state.gPopulateGrouping = 10;   // random placement
        f.state.gPopulatePlacement = 0x12;  // dry only
        int added = 0;
        FixtureCtx fctx = {0}; fctx.counter = &added;
        f.io.add_one.fn = fixture_add_one_count;
        f.io.add_one.ctx = &fctx;
        // add_one does not mark cells; populate would retry the
        // same cell -- count attempts via added and cap check.
        int32_t n = populate(&f.io, 5, true, 0);
        CHECK(n == 5 && added == 5, "populate added %d", n);
        CHECK(f.state.gTotalNumPopulated == 5, "populate total");

        DailyFixture_free(&f);
    }
    // AutoSpeciate plant: divergent member creates new species,
    // close members move, populate tail runs.
    {
        DailyFixture f;
        DailyFixture_init(&f);
        static uint8_t proto0[1012];
        static uint8_t proto1[1012];
        memset(proto0, 0, sizeof(proto0));
        memset(proto1, 0, sizeof(proto1));
        proto0[0x3e8] = 0;
        proto0[0x3ed] = 10;  // threshold
        proto0[4] = 2;       // population
        memcpy(proto0 + 0xc, "Fern", 5);
        f.io.leaf[0] = proto0;
        f.state.gNumPlantSpecies = 1;
        f.state.gPlantPopulation = 2;
        f.state.gWorldPopulation = 2;
        static uint8_t member_a[0x26];
        static uint8_t member_b[0x26];
        memset(member_a, 0, sizeof(member_a));
        memset(member_b, 0, sizeof(member_b));
        member_a[8] = 1;
        member_b[8] = 1;
        for (int i = 0; i < 10; ++i) {
            member_a[0x1c + i] = 0xff;
            member_b[0x1c + i] = 0xff;
        }
        int changed = 0;
        FixtureCtx fctx = {0};
        fctx.fixture = &f;
        fctx.proto1 = proto1;
        fctx.member_a = member_a;
        fctx.member_b = member_b;
        fctx.counter = &changed;
        f.io.inner_of.fn = fixture_inner_null;
        f.io.inner_of.ctx = NULL;
        f.io.copy_species.fn = fixture_copy_species;
        f.io.copy_species.ctx = &fctx;
        f.io.change_species.fn = fixture_change_species;
        f.io.change_species.ctx = &fctx;
        f.io.for_each_member.fn = fixture_for_each_member;
        f.io.for_each_member.ctx = &fctx;
        f.io.member_cell.fn = fixture_member_cell;
        f.io.member_cell.ctx = &fctx;
        f.io.add_one.fn = fixture_add_one;
        f.io.add_one.ctx = NULL;
        bool created = auto_speciate(&f.io, member_a, proto0);
        CHECK(created, "autospeciate created species");
        CHECK(changed == 2, "autospeciate moved %d members", changed);
        CHECK(memcmp(proto1 + 0xc, "Fern", 5) == 0,
              "autospeciate name copied");
        CHECK(f.state.gSelectedOrgot == -1, "autospeciate deselect");

        DailyFixture_free(&f);
    }
}

int main(int argc, char** argv) {
    check_daily_order();
    check_move_food();
    check_record_history();
    check_species_stats();
    check_reaper_and_census();
    check_disaster_bodies();
    check_soil_climate();
    check_populate_autospeciate();
    check_save_synthetic();
    if (argc >= 2) check_disc(argv[1]);
    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
