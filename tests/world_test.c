// Tests for src/world.* (deterministic world loading + headless run).
//
// Synthetic tests always run and embed no game data (the .LIF and
// WINGALF fixtures below are built byte-by-byte in this file).  With a
// path argument -- a user-supplied disc extraction directory, data
// directory, or .LIF file -- additional checks run against the real
// shipped data, including a recorded checksum regression value for
// BREMSBIZ.LIF after 64 ticks.  Usage: world_test [disc-dir-or-lif]

#include <ctype.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "test_compat.h" /* dirent.h + rmdir, MSVC-safe */
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define sl_test_mkdir(p) _mkdir(p)
#else
#define sl_test_mkdir(p) mkdir((p), 0777)
#endif

#include "../src/world.h"


static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond, ...)                                   \
    do {                                                   \
        ++g_checks;                                        \
        if (!(cond)) {                                     \
            ++g_failures;                                  \
            printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                      \
            printf("\n");                             \
        }                                                  \
    } while (0)

/* ---- C replacements for std::filesystem path handling ---- */
typedef struct { char **data; size_t size, cap; } PathVec;
static const char *path_basename(const char *p) {
    const char *s = strrchr(p, '/');
    const char *b = strrchr(p, '\\');
    if (b && (!s || b > s)) s = b;
    return s ? s + 1 : p;
}
static void path_upper_ext(const char *p, char *buf, size_t cap) {
    const char *base = path_basename(p);
    const char *dot = strrchr(base, '.');
    size_t i = 0;
    if (dot) {
        for (; dot[i] && i + 1 < cap; ++i)
            buf[i] = (char)toupper((unsigned char)dot[i]);
    }
    buf[i] = '\0';
}
static int cmp_path_str(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}
static void sort_paths(PathVec *v) {
    if (v->size > 1) qsort(v->data, v->size, sizeof *v->data, cmp_path_str);
}
static void free_paths(PathVec *v) {
    for (size_t i = 0; i < v->size; ++i) free(v->data[i]);
    SL_VEC_FREE(*v);
}
static void collect_files_recursive(const char *dir, PathVec *out) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
            continue;
        char path[4096];
        if (!sl_path_join(path, sizeof path, dir, e->d_name)) continue;
        struct stat st;
        if (stat(path, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) collect_files_recursive(path, out);
        else if (S_ISREG(st.st_mode)) {
            char *copy = sl_strdup(path);
            SL_VEC_PUSH(*out, copy);
        }
    }
    closedir(d);
}

static bool path_is_dir(const char *p) {
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}
static const char *summary_str(World *w, SlString *out) {
    WorldSummary sum; WorldSummary_init(&sum);
    World_summary(w, &sum);
    sl_string_init(out);
    WorldSummary_to_string(&sum, out);
    WorldSummary_free(&sum);
    return sl_string_cstr(out);
}

// ---- synthetic .LIF fixture (no shipped data) -----------------------------
static void put_be16(uint8_t *b, size_t off, uint16_t v) {
    b[off] = (uint8_t)(v >> 8);
    b[off + 1] = (uint8_t)(v);
}
static void put_be32(uint8_t *b, size_t off, uint32_t v) {
    b[off] = (uint8_t)(v >> 24);
    b[off + 1] = (uint8_t)(v >> 16);
    b[off + 2] = (uint8_t)(v >> 8);
    b[off + 3] = (uint8_t)(v);
}

// 4x8 world, 1 plant + 1 animal species, 2 plant + 1 animal members.
static void make_synthetic_lif(SlBytes *out) {
    const uint16_t rows = 4, cols = 8;
    const size_t cells = rows * cols;
    SlBytes fork; sl_bytes_init(&fork);
    sl_bytes_resize(&fork, 20 + 1702 + 5 * cells + 680 + 384 + 2 * 38 + 88);
    memcpy(fork.data, "SLZO", 4);
    put_be32(fork.data, 4, (uint32_t)(fork.size - 20));
    put_be16(fork.data, 16, 1);  // chunk version
    uint8_t *bio = fork.data + 20;
    put_be32(bio, 0x000, 0x12345678u);  // rng seed
    const char* name = "Synthetic";
    bio[0x544] = 9;
    memcpy(bio + 0x545, name, 9);
    bio[0x584] = 0x7f;  // flags
    put_be32(bio, 0x586, (uint32_t)(5 * cells));
    put_be16(bio, 0x58a, rows);
    put_be16(bio, 0x58c, cols);
    put_be16(bio, 0x58e, 1);  // plant species
    put_be16(bio, 0x590, 1);  // animal species
    put_be32(bio, 0x592, 2);  // plant members
    put_be32(bio, 0x596, 1);  // animal members
    put_be32(bio, 0x59a, 2 * 38);
    put_be32(bio, 0x59e, 88);
    put_be32(bio, 0x5a2, 2);  // plant members of species 0
    put_be32(bio, 0x622, 1);  // animal members of species 0
    // Layers: cellLo climate-ish pattern, trail bytes to decay.
    uint8_t* layers = fork.data + 20 + 1702;
    for (size_t i = 0; i < cells; ++i) {
        layers[i] = (uint8_t)((i % 8) << 3);       // cellLo
        layers[4 * cells + i] = (i % 3 == 0) ? 0x40 : 0;           // trail
    }
    // Species record names (Pascal at record+10).
    uint8_t* plant_rec = layers + 5 * cells;
    plant_rec[10] = 4;
    memcpy(plant_rec + 11, "Fern", 4);
    uint8_t* animal_rec = plant_rec + 680;
    animal_rec[10] = 3;
    memcpy(animal_rec + 11, "Fox", 3);

    SlBytes file; sl_bytes_init(&file); sl_bytes_resize(&file, 128);
    file.data[1] = 4;
    memcpy(file.data + 2, "TEST", 4);
    memcpy(file.data + 65, "SLZO", 4);
    memcpy(file.data + 69, "SMLS", 4);
    put_be32(file.data, 83, (uint32_t)(fork.size));
    sl_bytes_append(&file, fork.data, fork.size);
    sl_bytes_free(&fork);
    *out = file;
}

static void test_empty_world(void) {
    World w; World_init(&w);
    SlString err; sl_string_init(&err);
    LoadOptions opt; LoadOptions_init(&opt);
    opt.seed.has = true; opt.seed.value = 42;
    CHECK(make_empty_world(32, 64, &w, &err, &opt),
          "empty world: %s", sl_string_cstr(&err));
    CHECK(w.rows == 32 && w.cols == 64 && World_num_cells(&w) == 2048,
          "empty world dims");
    CHECK(w.state.gNumCells == 2048, "gNumCells %d", w.state.gNumCells);
    CHECK(w.state.gTicksPerDay == 31, "gTicksPerDay %d",
          w.state.gTicksPerDay);
    CHECK(w.state.gDaysPerYear == 16, "gDaysPerYear %d",
          w.state.gDaysPerYear);
    CHECK(SimRng_get_qrand_seed(&w.rng) == 42, "seed %d", SimRng_get_qrand_seed(&w.rng));
    for (size_t li = 0; li < sizeof w.layers / sizeof w.layers[0]; ++li)
        CHECK(w.layers[li].size == 2048, "layer size %zu", w.layers[li].size);

    // 32 ticks = 1 day at the default 2^5 ticks/day.
    World_run_ticks(&w, 32);
    CHECK(w.ticks_run == 32 && w.state.gDay == 1 &&
              w.state.gTimeOfDay == 0,
          "after 32 ticks day=%d tod=%d", w.state.gDay,
          w.state.gTimeOfDay);
    // Vernal equinox at day 4 of 16 (gVernalEquinox=(16&~4)>>2),
    // season -> 0xc0.
    World_run_ticks(&w, 96);
    CHECK(w.state.gDay == 4 && w.state.gTheSeason == 0xc0 &&
              w.state.gDayOfSeason == 0,
          "equinox day=%d season=%d dos=%d", w.state.gDay,
          w.state.gTheSeason, w.state.gDayOfSeason);
    // Full year: gDay is day-of-year (_DoDayCalculation), so day
    // wraps to 0, year 1, season back to 0x80.
    World_run_ticks(&w, 12 * 32);
    CHECK(w.state.gDay == 0 && w.state.gYear == 1 &&
              w.state.gTheSeason == 0x80,
          "year day=%d year=%d season=%d", w.state.gDay, w.state.gYear,
          w.state.gTheSeason);
    { SlString ss; printf("empty: %s\n", summary_str(&w, &ss)); sl_string_free(&ss); }

    World bad; World_init(&bad);
    CHECK(!make_empty_world(0, 64, &bad, &err, NULL),
          "zero rows accepted");
    CHECK(err.size != 0, "zero rows: no error message");
    World_free(&w); World_free(&bad);
    sl_string_free(&err); LoadOptions_free(&opt);
}

static void make_patterned_world(int32_t seed, World *out) {
    World w; World_init(&w);
    SlString err; sl_string_init(&err);
    LoadOptions opt; LoadOptions_init(&opt);
    opt.seed.has = true; opt.seed.value = seed;
    make_empty_world(32, 64, &w, &err, &opt);
    SlBytes *cell_lo = World_layer(&w, kCellLo);
    SlBytes *trail = World_layer(&w, kTrailCell);
    for (size_t i = 0; i < cell_lo->size; ++i) {
        cell_lo->data[i] = (uint8_t)(((i * 7) % 8) << 3 |
                                               (i % 5 == 0 ? 0x40 : 0));
        trail->data[i] = (i % 3 == 0) ? 0x40 : 0;
    }
    sl_string_free(&err); LoadOptions_free(&opt);
    World_move(out, &w);
}

static void test_determinism(void) {
    World a; World_init(&a); make_patterned_world(12345, &a);
    World b; World_init(&b); make_patterned_world(12345, &b);
    World_run_ticks(&a, 64);
    World_run_ticks(&b, 64);
    CHECK(World_checksum(&a) == World_checksum(&b),
          "same seed checksum %llx != %llx",
          (unsigned long long)World_checksum(&a),
          (unsigned long long)World_checksum(&b));
    CHECK(World_grid_checksum(&a) == World_grid_checksum(&b), "same seed grid");
    CHECK(a.cells_visited > 0 && a.krill_gate_draws > 0,
          "cell loop visited=%llu krill draws=%llu",
          (unsigned long long)a.cells_visited,
          (unsigned long long)a.krill_gate_draws);
    SlString ss;
    printf("patterned seed=12345 64 ticks: %s trail_cleared=%llu "
                "krill_steps=%llu grid=0x%016llx\n",
                summary_str(&a, &ss),
                (unsigned long long)a.trail_cleared,
                (unsigned long long)a.krill_steps,
                (unsigned long long)World_grid_checksum(&a));

    World c; World_init(&c); make_patterned_world(999, &c);
    World_run_ticks(&c, 64);
    CHECK(World_checksum(&c) != World_checksum(&a), "different seed, same checksum");
    // The wired phases consume RNG (trail decay + krill gate), so the
    // grid itself is expected to diverge across seeds too.
    CHECK(World_grid_checksum(&c) != World_grid_checksum(&a),
          "different seed, same grid (RNG not consumed?)");

    sl_string_free(&ss);
    World_free(&a); World_free(&b); World_free(&c);
    // RNG stream determinism, independent of the engine wiring.
    SimRng r1; SimRng_init(&r1);
    SimRng r2; SimRng_init(&r2);
    SimRng r3; SimRng_init(&r3);
    SimRng_set_qrand_seed(&r1, 777);
    SimRng_set_qrand_seed(&r2, 777);
    SimRng_set_qrand_seed(&r3, 778);
    bool same = true, differs = false;
    for (int i = 0; i < 1000; ++i) {
        const int16_t v = SimRng_q_random(&r1);
        same = same && (v == SimRng_q_random(&r2));
        differs = differs || (v != SimRng_q_random(&r3));
    }
    CHECK(same, "RNG stream not deterministic for same seed");
    CHECK(differs, "RNG stream identical for different seeds");
}

static void test_synthetic_lif(void) {
    SlBytes data; sl_bytes_init(&data); make_synthetic_lif(&data);
    World w; World_init(&w);
    SlString err; sl_string_init(&err);
    CHECK(load_world_from_lif_bytes(&data, &w, &err, NULL),
          "synthetic LIF: %s", sl_string_cstr(&err));
    CHECK(w.rows == 4 && w.cols == 8, "synthetic dims %dx%d", w.rows,
          w.cols);
    CHECK(sl_string_eq(&w.world_name, "Synthetic"), "world name '%s'",
          sl_string_cstr(&w.world_name));
    CHECK(w.plant_records.size == 1 && w.animal_records.size == 1,
          "species counts");
    CHECK(sl_string_eq(&w.plant_records.data[0].name, "Fern") &&
              sl_string_eq(&w.animal_records.data[0].name, "Fox"),
          "species names '%s'/'%s'", sl_string_cstr(&w.plant_records.data[0].name),
          sl_string_cstr(&w.animal_records.data[0].name));
    CHECK(w.plant_members.size == 2 && w.animal_members.size == 1,
          "member counts");
    CHECK(w.state.gPlantPopulation == 2 &&
              w.state.gAnimalPopulation == 1 &&
              w.state.gWorldPopulation == 3,
          "populations %d/%d/%d", w.state.gPlantPopulation,
          w.state.gAnimalPopulation, w.state.gWorldPopulation);
    // Seed comes from the file when no override is given.
    CHECK(SimRng_get_qrand_seed(&w.rng) == 0x12345678, "file seed %d",
          SimRng_get_qrand_seed(&w.rng));

    LoadOptions opt; LoadOptions_init(&opt);
    opt.seed.has = true; opt.seed.value = 5;
    World w2; World_init(&w2);
    CHECK(load_world_from_lif_bytes(&data, &w2, &err, &opt),
          "synthetic LIF override: %s", sl_string_cstr(&err));
    CHECK(SimRng_get_qrand_seed(&w2.rng) == 5, "override seed %d",
          SimRng_get_qrand_seed(&w2.rng));

    World_run_ticks(&w, 64);
    World w3; World_init(&w3);
    load_world_from_lif_bytes(&data, &w3, &err, NULL);
    World_run_ticks(&w3, 64);
    CHECK(World_checksum(&w) == World_checksum(&w3), "synthetic LIF determinism");
    { SlString ss; printf("synthetic LIF 64 ticks: %s\n", summary_str(&w, &ss)); sl_string_free(&ss); }
    // Recorded regression value (synthetic fixture, file seed).
    // Session 5: engine wiring, then BioGameRec decode (zeroed
    // record => zero exps) + _Dawdle tick order moved it again
    // (was 0x0f0d6567a6b1e02c after wiring alone).  Session 6:
    // action bodies + daily block wiring moved it again
    // (was 0x6a17bef44312e827).  Session 7: daily-block bodies
    // wired -- _EndAutoDisasters/_GenerateDisaster difficulty
    // QRandom draws each day, disaster/soil/climate bodies --
    // moved it again (was 0xed7577af8124acf0).  Session 11:
    // proto colour load-remap (_gCopySpeciesFileRec2Species
    // seg14:0x200 table when MacBinary colour flag is 0) moved
    // it again (was 0xcb2f7ef0ab898c80); see
    // notes/session11_expansion.md.  Session 19 soak: proto
    // capacity (proto+0) is the retained flat-slot count; the
    // yearly _CollectGarbage wiring subtracted the retained
    // slots again every year (this fixture's zeroed members are
    // extinct from load, so 64 ticks = 64 years drove capacity
    // to -126/-63).  Grid/population/RNG state is unchanged;
    // only the capacity dwords differ (was 0x5e39be8dd04b75e4);
    // see notes/session19_bughunt1.md.
    CHECK(World_checksum(&w) == 0xdaac0521ec7a11a7ull /* sweep 2 next-ID */,
          "synthetic LIF checksum regression: got 0x%016llx",
          (unsigned long long)World_checksum(&w));

    // Error reporting: garbage and truncated inputs fail with a message.
    World bad; World_init(&bad);
    SlBytes garbage; sl_bytes_init(&garbage); sl_bytes_resize(&garbage, 64);
    CHECK(!load_world_from_lif_bytes(&garbage, &bad, &err, NULL) &&
              err.size != 0,
          "garbage LIF accepted / no error");
    SlBytes truncated; sl_bytes_init(&truncated);
    sl_bytes_append(&truncated, data.data, 200);
    CHECK(!load_world_from_lif_bytes(&truncated, &bad, &err, NULL) &&
              err.size != 0,
          "truncated LIF accepted / no error");
    CHECK(!load_world("/nonexistent/path/xyz", &bad, &err, NULL) &&
              err.size != 0,
          "nonexistent path accepted / no error");
    sl_bytes_free(&data); sl_bytes_free(&garbage); sl_bytes_free(&truncated);
    World_free(&w); World_free(&w2); World_free(&w3); World_free(&bad);
    sl_string_free(&err); LoadOptions_free(&opt);
}

static void put_le16(uint8_t *b, size_t off, uint16_t v) {
    b[off] = (uint8_t)(v);
    b[off + 1] = (uint8_t)(v >> 8);
}
static void put_le32(uint8_t *b, size_t off, uint32_t v) {
    b[off] = (uint8_t)(v);
    b[off + 1] = (uint8_t)(v >> 8);
    b[off + 2] = (uint8_t)(v >> 16);
    b[off + 3] = (uint8_t)(v >> 24);
}

static uint32_t add_record(SlBytes *dat, const uint8_t *payload, size_t n) {
    const size_t pos = dat->size;
    sl_bytes_resize(dat, pos + 10 + n);
    put_le32(dat->data, pos, 0x12345678u);
    put_le16(dat->data, pos + 6, (uint16_t)n);
    memcpy(dat->data + pos + 10, payload, n);
    return (uint32_t)(pos - 14);
}

static void test_wingalf_synthetic(void) {
    // Two records: (type 2, index 1, flags 5, 4 payload bytes),
    // (type 5, index 0, flags 8, 3 payload bytes).
    SlBytes dat; sl_bytes_init(&dat); sl_bytes_resize(&dat, 14);
    SlBytes ndx; sl_bytes_init(&ndx); sl_bytes_resize(&ndx, 20);
    const uint8_t pay1[] = {1, 2, 3, 4};
    const uint8_t pay2[] = {5, 6, 7};
    const uint32_t off1 = add_record(&dat, pay1, sizeof pay1);
    const uint32_t off2 = add_record(&dat, pay2, sizeof pay2);
    put_le32(dat.data, 0, 0x12345678u);
    put_le16(dat.data, 4, 2);
    put_le32(dat.data, 6, (uint32_t)(dat.size - 14));
    put_le32(ndx.data, 0, 2);
    sl_bytes_resize(&ndx, 20 + 16);
    put_le32(ndx.data, 20, off1); put_le16(ndx.data, 24, 1);
    ndx.data[26] = 2; ndx.data[27] = 5;
    put_le32(ndx.data, 28, off2); put_le16(ndx.data, 32, 0);
    ndx.data[34] = 5; ndx.data[35] = 8;

    const char *dir = "/tmp/simlife_world_test";
    sl_test_mkdir(dir);
    char dat_path[4096], ndx_path[4096];
    sl_path_join(dat_path, sizeof dat_path, dir, "WINGALF.DAT");
    sl_path_join(ndx_path, sizeof ndx_path, dir, "WINGALF.NDX");
    sl_write_file(dat_path, dat.data, dat.size);
    sl_write_file(ndx_path, ndx.data, ndx.size);

    WingalfSummary sum; WingalfSummary_init(&sum);
    SlString err; sl_string_init(&err);
    CHECK(load_wingalf_summary(dat_path, ndx_path, &sum, &err),
          "synthetic WINGALF: %s", sl_string_cstr(&err));
    CHECK(sum.record_count == 2 && sum.packed_records == 1 &&
              sum.by_type[2] == 1 && sum.by_type[5] == 1,
          "WINGALF summary count=%u packed=%u", sum.record_count,
          sum.packed_records);

    SlBytes corrupt; sl_bytes_init(&corrupt); sl_bytes_assign(&corrupt, &dat);
    corrupt.data[0] ^= 0xff;
    sl_write_file(dat_path, corrupt.data, corrupt.size);
    CHECK(!load_wingalf_summary(dat_path, ndx_path, &sum, &err) &&
              err.size != 0,
          "corrupt WINGALF accepted / no error");
    remove(dat_path);
    remove(ndx_path);
    rmdir(dir);
    sl_bytes_free(&dat); sl_bytes_free(&ndx); sl_bytes_free(&corrupt);
    WingalfSummary_free(&sum); sl_string_free(&err);
}

static void test_disc_data(const char *path) {
    World w; World_init(&w);
    SlString err; sl_string_init(&err);
    CHECK(load_world(path, &w, &err, NULL), "disc load %s: %s",
          path, sl_string_cstr(&err));
    if (g_failures) { World_free(&w); sl_string_free(&err); return; }
    { SlString ss; printf("disc load: %s\n", summary_str(&w, &ss)); sl_string_free(&ss); }
    CHECK(w.rows > 0 && w.cols > 0, "disc dims");
    if (w.wingalf.has)
        CHECK(w.wingalf.value.record_count == 1336, "WINGALF records %u",
              w.wingalf.value.record_count);

    const bool is_bremsbiz =
        strstr(sl_string_cstr(&w.source_path), "BREMSBIZ") != NULL;
    if (is_bremsbiz) {
        // Shipped-scenario counts: notes/record_layouts.md table.
        CHECK(w.rows == 32 && w.cols == 64, "BREMSBIZ dims %dx%d",
              w.rows, w.cols);
        CHECK(w.plant_records.size == 3 && w.animal_records.size == 6,
              "BREMSBIZ species %zu/%zu", w.plant_records.size,
              w.animal_records.size);
        CHECK(w.plant_members.size == 596 &&
                  w.animal_members.size == 38,
              "BREMSBIZ members %zu/%zu", w.plant_members.size,
              w.animal_members.size);
    }

    World_run_ticks(&w, 64);
    World w2; World_init(&w2);
    CHECK(load_world(path, &w2, &err, NULL), "disc reload: %s",
          sl_string_cstr(&err));
    World_run_ticks(&w2, 64);
    CHECK(World_checksum(&w) == World_checksum(&w2),
          "disc determinism %llx != %llx",
          (unsigned long long)World_checksum(&w),
          (unsigned long long)World_checksum(&w2));
    SlString ss;
    printf("disc 64 ticks: %s trail_cleared=%llu krill_steps=%llu "
                "grid=0x%016llx\n",
                summary_str(&w, &ss),
                (unsigned long long)w.trail_cleared,
                (unsigned long long)w.krill_steps,
                (unsigned long long)World_grid_checksum(&w));
    if (is_bremsbiz) {
        // Session 5: engine wiring, then BioGameRec restore +
        // _Dawdle order (world starts year40/day12/tod27, not day
        // 0) moved checksum 0x42ca5b9c995ae08e -> 0xa2d329cd6c97707a
        // -> value below.  Session 6: action bodies lifted/wired
        // (0xad55864b5417c675 -> 0xb321099dc427566b), then daily
        // block wiring (gDayOfSeason++, move-food, stats, gate
        // RNG) -> 0x7a1d45f436277a1f.  Session 7: daily-block
        // bodies wired (_EndAutoDisasters difficulty QRandom
        // draw daily even with gNoDisasters=1, disaster/soil/
        // climate/reaper/census bodies) -> value below; alive
        // counts unchanged.  Population sanity only, not a
        // 1:1 population claim (no oracle).
        CHECK(w.loop_state.stat_bone_calls > 0, "bone phase ran");
        CHECK(w.loop_state.stat_metabolism_calls > 0,
              "metabolism ran");
        CHECK(w.loop_state.stat_energy_calls > 0, "energy ran");
        CHECK(World_plant_alive(&w) == 587 && World_animal_alive(&w) == 38,
              "BREMSBIZ alive after 64 ticks %zu/%zu",
              World_plant_alive(&w), World_animal_alive(&w));
        CHECK(World_checksum(&w) == 0x81bc66b03e2a054dull /* sweep 2: loaded next-ID = count */ /* session 11: proto colour load-remap fix, notes/session11_expansion.md */,
              "BREMSBIZ checksum regression: got 0x%016llx",
              (unsigned long long)World_checksum(&w));
    }

    // Species/zoo file via the same loader helper, if the disc tree
    // has one (first .ZAN in sorted order, 32 animal records).
    if (path_is_dir(path)) {
        PathVec all = {0}, zan = {0};
        collect_files_recursive(path, &all);
        for (size_t i = 0; i < all.size; ++i) {
            char ext[16];
            path_upper_ext(all.data[i], ext, sizeof ext);
            if (strcmp(ext, ".ZAN") == 0) SL_VEC_PUSH(zan, all.data[i]);
            else free(all.data[i]);
        }
        SL_VEC_FREE(all);
        sort_paths(&zan);
        if (zan.size != 0) {
            SpeciesFile f; SpeciesFile_init(&f);
            CHECK(load_species_file(zan.data[0], &f, &err),
                  "zoo load %s: %s", zan.data[0],
                  sl_string_cstr(&err));
            CHECK(f.is_animal && f.count == 32 && f.records.size == 32,
                  "zoo count %u", f.count);
            printf("zoo %s: %u animal records, first '%s'\n",
                        path_basename(zan.data[0]), f.count,
                        f.records.size == 0 ? "" : sl_string_cstr(&f.records.data[0].name));
            SpeciesFile_free(&f);
        }
        free_paths(&zan);
    }
    sl_string_free(&ss);
    World_free(&w); World_free(&w2); sl_string_free(&err);
}


// Session 7: 1000-tick trajectories on every shipped world with
// daily/disaster/soil/climate bodies wired (10k-tick runs are in
// notes/daily_bodies_session7.md; kept at 1000 here for ctest
// time).  Populations must not collapse to zero where they
// started nonzero, and a reload must reproduce the checksum.
static void test_disc_trajectories(const char *path) {
    if (!path_is_dir(path)) return;
    PathVec all = {0}, lifs = {0};
    collect_files_recursive(path, &all);
    for (size_t i = 0; i < all.size; ++i) {
        char ext[16];
        path_upper_ext(all.data[i], ext, sizeof ext);
        if (strcmp(ext, ".LIF") == 0) SL_VEC_PUSH(lifs, all.data[i]);
        else free(all.data[i]);
    }
    SL_VEC_FREE(all);
    sort_paths(&lifs);
    for (size_t li = 0; li < lifs.size; ++li) {
        const char *lif = lifs.data[li];
        World w; World_init(&w);
        SlString err; sl_string_init(&err);
        CHECK(load_world(lif, &w, &err, NULL),
              "trajectory load %s: %s", path_basename(lif),
              sl_string_cstr(&err));
        if (err.size != 0 && World_num_cells(&w) <= 0) {
            World_free(&w); sl_string_free(&err);
            continue;
        }
        const size_t plants0 = World_plant_alive(&w);
        const size_t animals0 = World_animal_alive(&w);
        World_run_ticks(&w, 1000);
        printf("trajectory %s 1000 ticks: plants %zu->%zu "
                    "animals %zu->%zu checksum=0x%016llx\n",
                    path_basename(lif), plants0,
                    World_plant_alive(&w), animals0, World_animal_alive(&w),
                    (unsigned long long)World_checksum(&w));
        if (plants0 > 0)
            CHECK(World_plant_alive(&w) > 0, "%s plants collapsed",
                  path_basename(lif));
        if (animals0 > 0)
            CHECK(World_animal_alive(&w) > 0, "%s animals collapsed",
                  path_basename(lif));
        World w2; World_init(&w2);
        CHECK(load_world(lif, &w2, &err, NULL),
              "trajectory reload %s", path_basename(lif));
        World_run_ticks(&w2, 1000);
        CHECK(World_checksum(&w) == World_checksum(&w2),
              "%s trajectory determinism",
              path_basename(lif));
        World_free(&w); World_free(&w2); sl_string_free(&err);
    }
    free_paths(&lifs);
}

int main(int argc, char** argv) {
    test_empty_world();
    test_determinism();
    test_synthetic_lif();
    test_wingalf_synthetic();
    if (argc >= 2) {
        test_disc_data(argv[1]);
        test_disc_trajectories(argv[1]);
    }
    else
        printf("no disc path given; synthetic tests only\n");
    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
