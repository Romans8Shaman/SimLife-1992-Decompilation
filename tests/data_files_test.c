// Self-contained test for src/data_files.* against a user-supplied
// SimLife disc extraction.  Usage: data_files_test <disc-dir>
// Reads only; no game data is embedded in this file.  Expected counts
// are the shipped 1997 USA rerelease contents (see
// notes/record_layouts.md): 67 ANL + 3 ZAN (163 animal records),
// 33 PNT + 1 ZPL (65 plant records), 6 LIF worlds.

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

#include "../src/data_files.h"
#include "../src/file_io.h"
#include "../src/game_state_io.h"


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

static void read_file(const char *p, SlBytes *out) {
    sl_bytes_init(out);
    sl_read_file(p, out);
}

// First differing offset, or -1 when identical.
static long first_mismatch(const SlBytes *a, const SlBytes *b) {
    const size_t n = sl_min_sz(a->size, b->size);
    for (size_t i = 0; i < n; ++i)
        if (a->data[i] != b->data[i]) return (long)i;
    return a->size == b->size ? -1 : (long)n;
}

static void check_species_record(const SpeciesRecord *r,
                                 const char *where) {
    CHECK(r->raw.size == (r->is_animal ? 384u : 680u),
          "%s: record size %zu", where, r->raw.size);
    CHECK(r->name.size != 0 && r->name.size <= 15, "%s: name length",
          where);
    CHECK(r->category <= 4, "%s: category %u", where, r->category);
    // Tile base: animals (64+slot)*4, plants (192+slot)*4, slot < 32.
    const uint16_t base = r->is_animal ? 256 : 768;
    CHECK(r->tile_base >= base && r->tile_base < base + 128 &&
              (r->tile_base - base) % 4 == 0,
          "%s: tile_base %u", where, r->tile_base);
    CHECK(r->field32 == 1, "%s: field32 %u", where, r->field32);
    CHECK(r->field33 == 127, "%s: field33 %u", where, r->field33);
    CHECK(r->color <= 15, "%s: color %u", where, r->color);
    if (r->is_animal) {
        CHECK(r->genome_genes.size == 24, "%s: genome genes", where);
        CHECK(r->genome_genes.data[23] == 0, "%s: last gene byte %u",
              where, r->genome_genes.data[23]);
    }
    // Mono icons must equal the colour->mono conversion of colour icons.
    const size_t tiles = r->is_animal ? 2 : 4;
    for (size_t t = 0; t < tiles; ++t) {
        uint8_t color[128] = {0};
        uint8_t mono[32] = {0};
        memcpy(color, r->color_icons.data + t * 128, 128);
        cvt_species_color_icon2mono(color, mono);
        CHECK(memcmp(mono, r->mono_icons.data + t * 32, 32) == 0,
              "%s: mono tile %zu != colour->mono", where, t);
    }
}

// BioGameRec converter (notes/biogamerec.md): decode -> encode must
// reproduce the record byte-for-byte, including through SimState
// (apply -> update), and decoded values must match the specimen
// table verified against the converter disassembly.
static void check_bio_game_rec(const LifFile *f,
                               const char *name) {
    struct Expect {
        const char* file;
        int32_t time;
        int32_t ticks_exp;
        int16_t season;
        int16_t day_of_season;
        int32_t year, day, tod;
        int16_t no_disasters;
    };
    static const struct Expect kExpect[] = {
        {"BREMSBIZ.LIF", 20891, 5, 64, 0, 40, 12, 27, 1},
        {"ECONOMIC.LIF", 0, 5, 128, 0, 0, 0, 0, 0},
        {"SALMONRU.LIF", 86, 5, 128, 2, 0, 2, 22, 1},
        {"SIMCITYE.LIF", 30201, 5, 64, 3, 58, 15, 25, 1},
        {"SIMOFFIC.LIF", 47336, 5, 192, 3, 92, 7, 8, 0},
        {"SOCIALLE.LIF", 0, 3, 128, 0, 0, 0, 0, 1},
    };
    const struct Expect *e = NULL;
    for (size_t i = 0; i < sizeof kExpect / sizeof kExpect[0]; ++i)
        if (strcmp(name, kExpect[i].file) == 0) e = &kExpect[i];
    CHECK(e != NULL, "%s: no BioGameRec expectation", name);
    CHECK(f->bio_raw.size == kBioGameRecSize,
          "%s: bio size %zu", name, f->bio_raw.size);
    BioGameState bio; BioGameState_init(&bio);
    CHECK(decode_bio_game_rec(f->bio_raw.data, f->bio_raw.size, &bio),
          "%s: decode failed", name);
    CHECK(!decode_bio_game_rec(f->bio_raw.data, 100, &bio),
          "%s: short decode accepted", name);
    // Re-decode after the rejected call (out must be untouched on
    // failure is not promised; restore known state).
    CHECK(decode_bio_game_rec(f->bio_raw.data, f->bio_raw.size, &bio),
          "%s: re-decode failed", name);
    CHECK(bio.rng_seed == (int32_t)(f->rng_seed),
          "%s: rng_seed %d != %u", name, bio.rng_seed, f->rng_seed);
    CHECK(bio.gDifficultyLevel == 2114 && bio.gLastKnownDifficulty == 2114,
          "%s: difficulty %d", name, bio.gDifficultyLevel);
    CHECK(bio.gDaysPerYearExp == 4, "%s: days/yr exp %d", name,
          bio.gDaysPerYearExp);
    CHECK(bio.gTheSelectedScenario == 6, "%s: scenario %d", name,
          bio.gTheSelectedScenario);
    CHECK(bio.gThingsToCreate == 5 && bio.gMarchingMutantNum == 16,
          "%s: things/marching %d/%d", name, bio.gThingsToCreate,
          bio.gMarchingMutantNum);
    CHECK(bio.gNumCrossOvers == 2, "%s: crossovers %u", name,
          bio.gNumCrossOvers);
    CHECK(bio.gAnimalFoodValueExp == 4 && bio.gSeedsFoodValueExp == 4,
          "%s: food exps", name);
    CHECK(bio.gWorldSize == (f->rows == 64 ? 1 : 0), "%s: world size %d",
          name, bio.gWorldSize);
    for (int i = 0; i < 32; ++i)
        CHECK(bio.gMeatGeneOrder[i] == i + 1, "%s: meat gene %d",
              name, i);
    for (int i = 0; i < 9; ++i)
        CHECK(bio.gLeafGeneOrder[i] == i + 1, "%s: leaf gene %d",
              name, i);
    if (e != NULL) {
        CHECK(bio.gTime == e->time, "%s: gTime %d != %d", name,
              bio.gTime, e->time);
        CHECK(bio.gTicksPerDayExp == e->ticks_exp,
              "%s: ticks exp %d", name, bio.gTicksPerDayExp);
        CHECK(bio.gTheSeason == e->season, "%s: season %d", name,
              bio.gTheSeason);
        CHECK(bio.gDayOfSeason == e->day_of_season,
              "%s: day of season %d", name, bio.gDayOfSeason);
        CHECK(bio.gNoDisasters == e->no_disasters,
              "%s: no-disasters %d", name, bio.gNoDisasters);
        // Derived time fields via _DoDayCalculation arithmetic.
        SimState st; SimState_init(&st);
        apply_bio_game_state(&bio, &st);
        st.gDaysPerYear = 16;  // 2^gDaysPerYearExp, via MakePhysics
        CHECK(do_day_calculation(&st), "%s: day calc",
              name);
        CHECK(st.gYear == e->year && st.gDay == e->day &&
                  st.gTimeOfDay == e->tod,
              "%s: derived y/d/tod %d/%d/%d != %d/%d/%d", name,
              st.gYear, st.gDay, st.gTimeOfDay, e->year, e->day, e->tod);
        CHECK(st.gDifficultyLevel == 2114 && st.gTime == e->time,
              "%s: applied state", name);
    }
    // Byte-identical re-encode (tail preserved from the original).
    SlBytes out; sl_bytes_init(&out); sl_bytes_assign(&out, &f->bio_raw);
    CHECK(encode_bio_game_rec(&bio, out.data, out.size),
          "%s: encode failed", name);
    CHECK(first_mismatch(&f->bio_raw, &out) == -1,
          "%s: bio round-trip mismatch at %ld", name,
          first_mismatch(&f->bio_raw, &out));
    // Same through SimState: apply, update back, encode.
    SimState st; SimState_init(&st);
    apply_bio_game_state(&bio, &st);
    BioGameState bio2; BioGameState_init(&bio2); memcpy(&bio2, &bio, sizeof bio2);
    update_bio_game_state(&bio2, &st);
    SlBytes out2; sl_bytes_init(&out2); sl_bytes_assign(&out2, &f->bio_raw);
    CHECK(encode_bio_game_rec(&bio2, out2.data, out2.size),
          "%s: encode2 failed", name);
    CHECK(first_mismatch(&f->bio_raw, &out2) == -1,
          "%s: bio SimState round-trip mismatch at %ld", name,
          first_mismatch(&f->bio_raw, &out2));
    sl_bytes_free(&out);
    sl_bytes_free(&out2);
    BioGameState_free(&bio);
    BioGameState_free(&bio2);
}

// _Dawdle pacing table + _DoDayCalculation edges (synthetic).
static void check_dawdle(void) {
    CHECK(tick_count_from_ms(55) == 1, "tickcount 55ms");
    CHECK(tick_count_from_ms(1000) == 18, "tickcount 1s");
    CHECK(!dawdle_plan(0, 59).service, "pause gate 59");
    CHECK(dawdle_plan(0, 60).service && dawdle_plan(0, 600).loop_count == 1,
          "pause service loop 1");
    CHECK(!dawdle_plan(1, 19).service, "speed1 gate");
    CHECK(dawdle_plan(1, 20).loop_count == 1, "speed1 min loop");
    CHECK(dawdle_plan(1, 120).loop_count == 2, "speed1 catch-up");
    CHECK(dawdle_plan(1, 100000).loop_count == 4, "speed1 cap");
    CHECK(!dawdle_plan(2, 4).service, "speed2 gate");
    CHECK(dawdle_plan(2, 5).loop_count == 1, "speed2 min loop");
    CHECK(dawdle_plan(2, 40).loop_count == 2, "speed2 catch-up");
    CHECK(dawdle_plan(3, 0).loop_count == 1, "speed3 no gate");
    CHECK(dawdle_plan(3, 15).loop_count == 3, "speed3 catch-up");
    CHECK(dawdle_plan(4, 0).loop_count == 1, "speed4 no gate");
    CHECK(dawdle_plan(4, 6).loop_count == 3, "speed4 catch-up");
    CHECK(dawdle_plan(4, 1000).loop_count == 4, "speed4 cap");
    SimState st; SimState_init(&st);
    st.gTicksPerDayExp = 3;  // 8 ticks/day, as in SOCIALLE
    st.gDaysPerYear = 16;
    st.gTime = 8 * 16 * 2 + 8 * 3 + 5;
    CHECK(do_day_calculation(&st), "day calc exp3");
    CHECK(st.gYear == 2 && st.gDay == 3 && st.gTimeOfDay == 5,
          "day calc exp3 values %d/%d/%d", st.gYear, st.gDay,
          st.gTimeOfDay);
    st.gDaysPerYear = 0;
    CHECK(!do_day_calculation(&st), "day calc zero divisor");
}


static void run_species(const PathVec *files, bool is_animal,
                        uint16_t expect_count, long *animal_records,
                        long *plant_records) {
    for (size_t pi = 0; pi < files->size; ++pi) {
        const char *p = files->data[pi];
        SlBytes data; read_file(p, &data);
        SpeciesFile f; SpeciesFile_init(&f);
        SlString err; sl_string_init(&err);
        const bool ok = parse_species_file(&data, &f, &err);
        CHECK(ok, "%s: parse failed: %s", p, sl_string_cstr(&err));
        if (!ok) {
            sl_bytes_free(&data); SpeciesFile_free(&f); sl_string_free(&err);
            continue;
        }
        CHECK(f.is_animal == is_animal, "%s: is_animal", p);
        CHECK(f.count == expect_count, "%s: count %u", p, f.count);
        CHECK(f.chunk_version <= 1, "%s: chunk version %u", p,
              f.chunk_version);
        CHECK(f.header.color_flag == 0, "%s: colour flag %u", p,
              f.header.color_flag);
        for (size_t ri = 0; ri < f.records.size; ++ri)
            check_species_record(&f.records.data[ri], path_basename(p));
        SlBytes ser; sl_bytes_init(&ser);
        SpeciesFile_serialize(&f, &ser);
        const long mm = first_mismatch(&data, &ser);
        CHECK(mm == -1, "%s: round-trip mismatch at offset %ld", p, mm);
        *(is_animal ? animal_records : plant_records) += f.count;
        sl_bytes_free(&ser);
        sl_bytes_free(&data); SpeciesFile_free(&f); sl_string_free(&err);
    }
}

int main(int argc, char **argv) {
    if (argc < 2) {
        printf("usage: %s <disc-dir>\n", argv[0]);
        return 2;
    }
    PathVec anl = {0}, pnt = {0}, zan = {0}, zpl = {0}, lif = {0};
    PathVec all = {0};
    collect_files_recursive(argv[1], &all);
    for (size_t i = 0; i < all.size; ++i) {
        char ext[16];
        path_upper_ext(all.data[i], ext, sizeof ext);
        if (strcmp(ext, ".ANL") == 0) SL_VEC_PUSH(anl, all.data[i]);
        else if (strcmp(ext, ".PNT") == 0) SL_VEC_PUSH(pnt, all.data[i]);
        else if (strcmp(ext, ".ZAN") == 0) SL_VEC_PUSH(zan, all.data[i]);
        else if (strcmp(ext, ".ZPL") == 0) SL_VEC_PUSH(zpl, all.data[i]);
        else if (strcmp(ext, ".LIF") == 0) SL_VEC_PUSH(lif, all.data[i]);
        else free(all.data[i]);
    }
    SL_VEC_FREE(all);
    sort_paths(&anl); sort_paths(&pnt); sort_paths(&zan);
    sort_paths(&zpl); sort_paths(&lif);
    CHECK(anl.size == 67, "ANL count %zu != 67", anl.size);
    CHECK(pnt.size == 33, "PNT count %zu != 33", pnt.size);
    CHECK(zan.size == 3, "ZAN count %zu != 3", zan.size);
    CHECK(zpl.size == 1, "ZPL count %zu != 1", zpl.size);
    CHECK(lif.size == 6, "LIF count %zu != 6", lif.size);

    long animal_records = 0, plant_records = 0;
    run_species(&anl, true, 1, &animal_records, &plant_records);
    run_species(&zan, true, 32, &animal_records, &plant_records);
    run_species(&pnt, false, 1, &animal_records, &plant_records);
    run_species(&zpl, false, 32, &animal_records, &plant_records);
    CHECK(animal_records == 163, "animal records %ld != 163", animal_records);
    CHECK(plant_records == 65, "plant records %ld != 65", plant_records);

    long lif_animal = 0, lif_plant = 0, small = 0, large = 0;
    for (size_t pi = 0; pi < lif.size; ++pi) {
        const char *p = lif.data[pi];
        SlBytes data; read_file(p, &data);
        LifFile f; LifFile_init(&f);
        SlString err; sl_string_init(&err);
        const bool ok = parse_lif_file(&data, &f, &err);
        CHECK(ok, "%s: parse failed: %s", p, sl_string_cstr(&err));
        if (!ok) {
            sl_bytes_free(&data); LifFile_free(&f); sl_string_free(&err);
            continue;
        }
        const bool is_small = f.rows == 32 && f.cols == 64;
        const bool is_large = f.rows == 64 && f.cols == 128;
        CHECK(is_small || is_large, "%s: dims %ux%u", p,
              f.rows, f.cols);
        small += is_small;
        large += is_large;
        CHECK(f.layer_bytes == 5u * f.rows * f.cols, "%s: layer bytes",
              p);
        for (size_t li = 0; li < sizeof f.layers / sizeof f.layers[0]; ++li)
            CHECK(f.layers[li].size == (size_t)(f.rows) * f.cols,
                  "%s: layer size", p);
        CHECK(f.plant_records.size == f.plant_species, "%s: plant sp",
              p);
        CHECK(f.animal_records.size == f.animal_species, "%s: animal sp",
              p);
        CHECK((long)(f.plant_member_records.size) ==
                  f.plant_members,
              "%s: plant members", p);
        CHECK((long)(f.animal_member_records.size) ==
                  f.animal_members,
              "%s: animal members", p);
        long plant_bytes = 0, animal_bytes = 0;
        long per_plant[32] = {0}, per_animal[32] = {0};
        for (size_t mi = 0; mi < f.plant_member_records.size; ++mi) {
            const MemberRecord *m = &f.plant_member_records.data[mi];
            plant_bytes += (long)(m->raw.size);
            CHECK(m->species_index < 32, "%s: plant member species %u",
                  p, m->species_index);
            if (m->species_index < 32) per_plant[m->species_index]++;
            CHECK(m->raw.size == ((m->flags & 1) ? 48u : 38u),
                  "%s: plant member size %zu", p,
                  m->raw.size);
        }
        for (size_t mi = 0; mi < f.animal_member_records.size; ++mi) {
            const MemberRecord *m = &f.animal_member_records.data[mi];
            animal_bytes += (long)(m->raw.size);
            CHECK(m->species_index < 32, "%s: animal member species %u",
                  p, m->species_index);
            if (m->species_index < 32) per_animal[m->species_index]++;
            const size_t expect =
                88 + ((m->flags & 2) ? 34 : 0) + ((m->flags & 1) ? 10 : 0);
            CHECK(m->raw.size == expect, "%s: animal member size %zu",
                  p, m->raw.size);
        }
        CHECK(plant_bytes == f.plant_member_bytes, "%s: plant member bytes",
              p);
        CHECK(animal_bytes == f.animal_member_bytes,
              "%s: animal member bytes", p);
        for (int i = 0; i < 32; ++i) {
            CHECK(per_plant[i] == f.plant_members_per_species[i],
                  "%s: plant per-species[%d]", p, i);
            CHECK(per_animal[i] == f.animal_members_per_species[i],
                  "%s: animal per-species[%d]", p, i);
        }
        for (size_t ri = 0; ri < f.plant_records.size; ++ri)
            check_species_record(&f.plant_records.data[ri], path_basename(p));
        for (size_t ri = 0; ri < f.animal_records.size; ++ri)
            check_species_record(&f.animal_records.data[ri], path_basename(p));
        check_bio_game_rec(&f, path_basename(p));
        SlBytes ser; sl_bytes_init(&ser);
        LifFile_serialize(&f, &ser);
        const long mm = first_mismatch(&data, &ser);
        sl_bytes_free(&ser);
        CHECK(mm == -1, "%s: round-trip mismatch at offset %ld",
              p, mm);
        lif_plant += f.plant_species;
        lif_animal += f.animal_species;
        printf("%s: %ux%u plant sp %u animal sp %u members %d+%d "
                    "flags 0x%02x\n",
                    path_basename(p), f.rows, f.cols,
                    f.plant_species, f.animal_species, f.plant_members,
                    f.animal_members, f.flags);
        sl_bytes_free(&data); LifFile_free(&f); sl_string_free(&err);
    }
    CHECK(small == 4 && large == 2, "LIF sizes small %ld large %ld", small,
          large);
    CHECK(lif_animal == 17, "LIF animal species %ld != 17", lif_animal);
    CHECK(lif_plant == 53, "LIF plant species %ld != 53", lif_plant);

    free_paths(&anl); free_paths(&pnt); free_paths(&zan);
    free_paths(&zpl); free_paths(&lif);
    check_dawdle();
    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
