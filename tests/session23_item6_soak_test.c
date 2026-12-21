/* Session 23 item 6: cross-version + edited/created-species soaks.
 *
 * Synthetic by default (no disc data, nothing committed): a
 * scramble-created species world and a writer-built .LIF world are
 * edited (create/copy species, rename species + world, pollen-only
 * injection, pop<->proto), saved, reloaded and soaked with the
 * session-19 promoted invariant set checked at checkpoints.
 *
 * Optional arguments:
 *   argv[1]  shipped disc extraction (SIMLIFE_DISC_DIR in ctest):
 *            BREMSBIZ edited/renamed/pollen soak + checksum pin.
 *   argv[2]  cross-version data root with GAMES LIF worlds and
 *            ORGOTS species/zoo files (e.g. a DOS pressing
 *            extracted locally, verification only): every world is
 *            soaked, every species/zoo file parse->serialize
 *            byte-identical.  This is how PRELUDE.LIF (DOS-only
 *            world, absent from the Windows disc) was soaked.
 *
 * Long mode (the item-6 campaign):
 *   SIMLIFE_S23I6_TICKS=100000 SIMLIFE_S23I6_CHECK_EVERY=1000 \
 *     session23_item6_soak_test <disc-dir> <dos-data-root>
 *
 * Pollen policy is asserted, not changed: default save preserves
 * pollen-only animal pollen; the opt-in Windows pollen bug zeroes
 * it on reload, exactly as session 22 proved for the original.
 */
#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "test_compat.h"
#include "c_util.h"
#include "data_files.h"
#include "game_state_io.h"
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
static void wr32(uint8_t *p, size_t off, int32_t v) {
    uint32_t u = (uint32_t)v;
    p[off] = (uint8_t)u;
    p[off + 1] = (uint8_t)(u >> 8);
    p[off + 2] = (uint8_t)(u >> 16);
    p[off + 3] = (uint8_t)(u >> 24);
}

/* ---- invariant checkpoint (session-19 promoted set) ------------- */
typedef struct {
    const char *name;
    uint64_t checkpoints;
    uint64_t violations;
    int printed;
    size_t max_alive_plants, max_alive_animals;
    size_t max_plant_slots, max_animal_slots;
} SoakStats;

static void viol(SoakStats *st, uint64_t tick, const char *what,
                 long long a, long long b) {
    ++st->violations;
    if (st->printed < 20) {
        ++st->printed;
        printf("VIOL %s tick=%" PRIu64 " %s (%lld vs %lld)\n", st->name,
               tick, what, a, b);
    }
}

static void check_invariants(const World *w, SoakStats *st,
                             int32_t init_time, uint64_t start_run,
                             uint64_t elapsed) {
    const int32_t cells = World_num_cells(w);
    int kind, layer;
    ++st->checkpoints;
    if (w->rows <= 0 || w->cols <= 0)
        viol(st, elapsed, "rows/cols positive", w->rows, w->cols);
    for (layer = 0; layer < kLayerCount; ++layer)
        if (w->layers[layer].size != (size_t)cells)
            viol(st, elapsed, "layer size", (long long)w->layers[layer].size,
                 cells);
    if (w->leaf_protos.size > 32 || w->zoo_protos.size > 32)
        viol(st, elapsed, "species <= 32", (long long)w->leaf_protos.size,
             (long long)w->zoo_protos.size);
    if (w->state.gNumPlantSpecies != (int16_t)w->leaf_protos.size ||
        w->state.gNumAnimalSpecies != (int16_t)w->zoo_protos.size)
        viol(st, elapsed, "species globals == protos",
             w->state.gNumPlantSpecies, (long long)w->leaf_protos.size);
    if (w->plant_records.size != w->leaf_protos.size ||
        w->animal_records.size != w->zoo_protos.size)
        viol(st, elapsed, "records aligned with protos",
             (long long)w->plant_records.size,
             (long long)w->leaf_protos.size);
    if (w->leaf_proto_inner.size != w->leaf_protos.size * 58 ||
        w->zoo_proto_inner.size != w->zoo_protos.size * 58)
        viol(st, elapsed, "proto inner stride",
             (long long)w->leaf_proto_inner.size,
             (long long)(w->leaf_protos.size * 58));
    {
        const size_t pslots = w->plant_member_species.size;
        const size_t aslots = w->animal_member_species.size;
        if (w->plant_member_model.size != pslots * 0x26 ||
            w->plant_member_cell.size != pslots ||
            w->plant_pollen.size != pslots * 10 ||
            w->plant_has_pollen.size != pslots)
            viol(st, elapsed, "plant member storage", (long long)pslots, 0);
        if (w->animal_member_model.size != aslots * 0x26 ||
            w->animal_inner_model.size != aslots * 58 ||
            w->animal_pollen.size != aslots * 10 ||
            w->animal_fathers.size != aslots * 34 ||
            w->animal_has_pollen.size != aslots ||
            w->animal_has_fathers.size != aslots)
            viol(st, elapsed, "animal member storage", (long long)aslots, 0);
        if (pslots > st->max_plant_slots) st->max_plant_slots = pslots;
        if (aslots > st->max_animal_slots) st->max_animal_slots = aslots;
    }
    if ((uint32_t)w->state.gTime != (uint32_t)init_time + (uint32_t)elapsed)
        viol(st, elapsed, "gTime == init + ticks", w->state.gTime,
             (long long)(int32_t)((uint32_t)init_time + (uint32_t)elapsed));
    if (w->ticks_run != start_run + elapsed)
        viol(st, elapsed, "ticks_run accounting", (long long)w->ticks_run,
             (long long)(start_run + elapsed));
    if (w->state.gTheSeason & ~0xc0)
        viol(st, elapsed, "season shifted range", w->state.gTheSeason, 0);
    if (w->state.gDayOfSeason < 0 ||
        w->state.gDayOfSeason > (int16_t)((uint16_t)w->state.gDaysPerYear + 1))
        viol(st, elapsed, "day of season range", w->state.gDayOfSeason,
             w->state.gDaysPerYear);

    for (kind = 0; kind < 2; ++kind) {
        const bool animal = kind == 1;
        const Proto1012Vec *protos = animal ? &w->zoo_protos : &w->leaf_protos;
        const SlBytes *model =
            animal ? &w->animal_member_model : &w->plant_member_model;
        const U16Vec *species_of =
            animal ? &w->animal_member_species : &w->plant_member_species;
        const SlBytes *grid = &w->layers[animal ? kAnimalCell : kPlantCell];
        const size_t slots = species_of->size;
        size_t alive = 0, alive_per[32] = {0}, slots_per[32] = {0};
        size_t seeds_per[32] = {0}, presence = 0, i;
        uint8_t *cell_seen = cells > 0 ? (uint8_t *)calloc((size_t)cells, 1)
                                       : NULL;
        int32_t c;
        for (i = 0; i < slots; ++i) {
            const uint8_t *m = model->data + i * 0x26;
            const unsigned sp = species_of->data[i];
            int32_t cell = -1;
            if (sp < 32) ++slots_per[sp];
            if (!(m[8] & 1)) continue;
            ++alive;
            if (sp >= protos->size) {
                viol(st, elapsed, "alive species in range", sp,
                     (long long)protos->size);
                continue;
            }
            ++alive_per[sp];
            if (!animal && (m[8] & 0x10)) ++seeds_per[sp];
            if (rd16(m, 0x0a) > ((uint32_t)m[0x1e] << 8))
                viol(st, elapsed, "health over cap", rd16(m, 0x0a),
                     (long long)m[0x1e] << 8);
            if (!animal &&
                rd16(m, 0x14) > ((uint32_t)(uint8_t)get_height_gene_val(m) << 8))
                viol(st, elapsed, "plant size over cap", rd16(m, 0x14), 0);
            if (animal) {
                const uint8_t *inner = w->animal_inner_model.data + i * 58;
                const int32_t x = rd16(inner, 0);
                const int32_t y = inner[2];
                if (x >= w->cols || y >= w->rows)
                    viol(st, elapsed, "animal x/y in grid", x, y);
                else
                    cell = y * w->cols + x;
                if (rd32(inner, 0x16) < 0)
                    viol(st, elapsed, "gestation cost negative",
                         rd32(inner, 0x16), 0);
                if ((w->animal_has_pollen.data[i] != 0) != (rd32(m, 0x18) != 0))
                    viol(st, elapsed, "animal pollen marker", (long long)i, 0);
                if ((w->animal_has_fathers.data[i] != 0) !=
                    (rd32(inner, 0x1a) != 0))
                    viol(st, elapsed, "fathers marker", (long long)i, 0);
            } else {
                cell = w->plant_member_cell.data[i];
                if (cell < 0 || cell >= cells)
                    viol(st, elapsed, "plant cell in grid", cell, cells);
                if ((w->plant_has_pollen.data[i] != 0) != (rd32(m, 0x18) != 0))
                    viol(st, elapsed, "plant pollen marker", (long long)i, 0);
            }
            if (cell >= 0 && cell < cells) {
                const uint8_t byte = grid->data[cell];
                if (!(byte & 0x80) || (byte & 0x1f) != sp)
                    viol(st, elapsed, "member/grid agreement", byte, sp);
                if (cell_seen) {
                    if (cell_seen[cell])
                        viol(st, elapsed, "duplicate occupied cell", cell,
                             animal);
                    cell_seen[cell] = 1;
                }
            }
        }
        free(cell_seen);
        for (c = 0; c < cells; ++c) {
            const uint8_t byte = grid->data[c];
            if (byte & 0x80) {
                ++presence;
                if ((byte & 0x1f) >= protos->size)
                    viol(st, elapsed, "grid species in range", byte & 0x1f,
                         (long long)protos->size);
            }
        }
        if (presence != alive)
            viol(st, elapsed, animal ? "animal grid presence == alive"
                                     : "plant grid presence == alive",
                 (long long)presence, (long long)alive);
        for (i = 0; i < protos->size; ++i) {
            const uint8_t *p = protos->data[i].bytes;
            if (p[0x3e8] != (uint8_t)i)
                viol(st, elapsed, "proto index byte", p[0x3e8], (long long)i);
            if (rd32(p, 4) != (int32_t)alive_per[i])
                viol(st, elapsed, "proto population", rd32(p, 4),
                     (long long)alive_per[i]);
            if (!animal && rd32(p, 8) != (int32_t)seeds_per[i])
                viol(st, elapsed, "proto seed count", rd32(p, 8),
                     (long long)seeds_per[i]);
            if (rd32(p, 0) != (int32_t)slots_per[i])
                viol(st, elapsed, "proto capacity", rd32(p, 0),
                     (long long)slots_per[i]);
        }
        {
            const int32_t state_pop = animal ? w->state.gAnimalPopulation
                                             : w->state.gPlantPopulation;
            const int32_t loop_pop = animal ? w->loop_state.animal_population
                                            : w->loop_state.plant_population;
            if (state_pop != (int32_t)alive || loop_pop != (int32_t)alive)
                viol(st, elapsed, "population counters", state_pop,
                     (long long)alive);
            if (animal) {
                if (alive > st->max_alive_animals) st->max_alive_animals = alive;
            } else if (alive > st->max_alive_plants) {
                st->max_alive_plants = alive;
            }
        }
    }
    if (w->state.gWorldPopulation !=
        w->state.gPlantPopulation + w->state.gAnimalPopulation)
        viol(st, elapsed, "world population sum", w->state.gWorldPopulation, 0);
}

/* Soak `ticks` with invariant checkpoints; returns final checksum. */
static uint64_t soak(World *w, const char *name, uint64_t ticks,
                     uint64_t check_every) {
    SoakStats st;
    const int32_t init_time = w->state.gTime;
    const uint64_t start_run = w->ticks_run;
    uint64_t done = 0;
    clock_t t0 = clock();
    memset(&st, 0, sizeof st);
    st.name = name;
    check_invariants(w, &st, init_time, start_run, 0);
    while (done < ticks) {
        uint64_t step = check_every;
        if (step == 0 || step > ticks - done) step = ticks - done;
        World_run_ticks(w, (int64_t)step);
        done += step;
        check_invariants(w, &st, init_time, start_run, done);
    }
    printf("SOAK %-28s ticks=%" PRIu64 " cpu=%.2fs checksum=%016" PRIx64
           " alive=%zu+%zu max_alive=%zu+%zu slots=%zu+%zu species=%zu+%zu"
           " year=%d day=%d checkpoints=%" PRIu64 " violations=%" PRIu64 "\n",
           name, ticks, (double)(clock() - t0) / (double)CLOCKS_PER_SEC,
           World_checksum(w), World_plant_alive(w), World_animal_alive(w),
           st.max_alive_plants, st.max_alive_animals, st.max_plant_slots,
           st.max_animal_slots, w->leaf_protos.size, w->zoo_protos.size,
           w->state.gYear, w->state.gDay, st.checkpoints, st.violations);
    CHECK(st.violations == 0, "%s invariant violations %" PRIu64, name,
          st.violations);
    return World_checksum(w);
}

/* ---- edit helpers ------------------------------------------------- */
/* Rename a species the way SpeciesLab rename write-back does:
 * proto+0xc C string (cap 15) + species record Pascal name. */
static void rename_species(World *w, bool animal, size_t index,
                           const char *name) {
    Proto1012Vec *protos = animal ? &w->zoo_protos : &w->leaf_protos;
    SpeciesRecordVec *records =
        animal ? &w->animal_records : &w->plant_records;
    size_t len = strlen(name);
    if (len > 15) len = 15;
    CHECK(index < protos->size, "rename species index %zu", index);
    if (index >= protos->size) return;
    memset(protos->data[index].bytes + 0xc, 0, 16);
    memcpy(protos->data[index].bytes + 0xc, name, len);
    if (index < records->size) {
        SpeciesRecord *rec = &records->data[index];
        rec->raw.data[10] = (uint8_t)len;
        memset(rec->raw.data + 11, 0, 15);
        memcpy(rec->raw.data + 11, name, len);
        CHECK(refresh_species_record(rec), "refresh renamed record");
        CHECK(rec->name.size == len &&
                  memcmp(rec->name.data, name, len) == 0,
              "renamed record name view");
    }
}

typedef struct {
    int32_t id;
    uint8_t pollen[10];
} PollenMark;

/* Give the first `want` alive animals pollen-only pollen with a
 * recognisable pattern (fathers cleared); record member IDs. */
static size_t inject_animal_pollen_only(World *w, PollenMark *marks,
                                        size_t want) {
    size_t i, n = 0;
    for (i = 0; i < w->animal_member_species.size && n < want; ++i) {
        uint8_t *m = w->animal_member_model.data + i * 0x26;
        uint8_t *inner = w->animal_inner_model.data + i * 58;
        int k;
        if (!(m[8] & 1)) continue;
        for (k = 0; k < 10; ++k)
            marks[n].pollen[k] = (uint8_t)(0xa0 + n * 10 + k);
        marks[n].id = rd32(m, 4);
        memcpy(w->animal_pollen.data + i * 10, marks[n].pollen, 10);
        w->animal_has_pollen.data[i] = 1;
        wr32(m, 0x18, 1);
        w->animal_has_fathers.data[i] = 0;
        wr32(inner, 0x1a, 0);
        memset(w->animal_fathers.data + i * 34, 0, 34);
        ++n;
    }
    return n;
}

static size_t inject_plant_pollen(World *w, PollenMark *marks, size_t want) {
    size_t i, n = 0;
    for (i = 0; i < w->plant_member_species.size && n < want; ++i) {
        uint8_t *m = w->plant_member_model.data + i * 0x26;
        int k;
        if (!(m[8] & 1)) continue;
        for (k = 0; k < 10; ++k)
            marks[n].pollen[k] = (uint8_t)(0x50 + n * 10 + k);
        marks[n].id = rd32(m, 4);
        memcpy(w->plant_pollen.data + i * 10, marks[n].pollen, 10);
        w->plant_has_pollen.data[i] = 1;
        wr32(m, 0x18, 1);
        ++n;
    }
    return n;
}

/* After reload, every marked member must still carry its pollen
 * (want_present) or have it zeroed (Windows pollen bug mode).
 * Members are matched by ID; duplicate IDs are a preserved original
 * quirk, so a mark counts as found if any same-ID alive member
 * matches the expectation. */
static void check_pollen_marks(const World *w, bool animal,
                               const PollenMark *marks, size_t n,
                               bool want_present, const char *label) {
    size_t i, j;
    const SlBytes *model =
        animal ? &w->animal_member_model : &w->plant_member_model;
    const SlBytes *pollen = animal ? &w->animal_pollen : &w->plant_pollen;
    const CharVec *has =
        animal ? &w->animal_has_pollen : &w->plant_has_pollen;
    const size_t slots = has->size;
    for (i = 0; i < n; ++i) {
        bool found = false, matched = false;
        for (j = 0; j < slots; ++j) {
            const uint8_t *m = model->data + j * 0x26;
            if (!(m[8] & 1) || rd32(m, 4) != marks[i].id) continue;
            found = true;
            if (want_present) {
                if (has->data[j] &&
                    memcmp(pollen->data + j * 10, marks[i].pollen, 10) == 0)
                    matched = true;
            } else {
                static const uint8_t zero[10] = {0};
                if (!has->data[j] ||
                    memcmp(pollen->data + j * 10, zero, 10) == 0)
                    matched = true;
            }
        }
        CHECK(found, "%s pollen mark %zu id %d present after reload", label, i,
              marks[i].id);
        CHECK(matched, "%s pollen mark %zu %s after reload", label, i,
              want_present ? "preserved" : "zeroed (bug mode)");
    }
}

/* Save with a renamed world, reload, verify name + MacBinary sync. */
static bool save_reload_renamed(const World *w, const char *new_name,
                                bool pollen_bug, World *out) {
    LifSaveOptions opts;
    SlBytes bytes;
    SlString err;
    LifFile parsed;
    bool ok;
    LifSaveOptions_init(&opts);
    opts.world_name.has = true;
    sl_string_assign(&opts.world_name.value, new_name);
    opts.emulate_windows_pollen_bug = pollen_bug;
    sl_bytes_init(&bytes);
    sl_string_init(&err);
    ok = World_save_lif(w, &bytes, &opts, &err);
    CHECK(ok, "save renamed world: %s", err.data ? err.data : "?");
    if (ok) {
        LifFile_init(&parsed);
        CHECK(parse_lif_file(&bytes, &parsed, &err),
              "parse renamed save: %s", err.data ? err.data : "?");
        CHECK(parsed.world_name.size == strlen(new_name) &&
                  memcmp(parsed.world_name.data, new_name,
                         strlen(new_name)) == 0,
              "BioGameRec world name renamed");
        CHECK(parsed.header.name.size == strlen(new_name) &&
                  memcmp(parsed.header.name.data, new_name,
                         strlen(new_name)) == 0,
              "MacBinary name synced with rename (session 22)");
        LifFile_free(&parsed);
        {
            LoadOptions lo;
            LoadOptions_init(&lo);
            lo.load_wingalf = false;
            ok = load_world_from_lif_bytes(&bytes, out, &err, &lo);
            LoadOptions_free(&lo);
        }
        CHECK(ok, "reload renamed save: %s", err.data ? err.data : "?");
        if (ok)
            CHECK(out->world_name.size == strlen(new_name) &&
                      memcmp(out->world_name.data, new_name,
                             strlen(new_name)) == 0,
                  "reloaded world_name is the rename");
    }
    sl_string_free(&err);
    sl_bytes_free(&bytes);
    LifSaveOptions_free(&opts);
    return ok;
}

/* Full edit sequence on a loaded world, then soak the reloaded
 * edited world.  Used for shipped BREMSBIZ, DOS PRELUDE and the
 * synthetic writer-built world. */
static void edited_soak(World *w, const char *label, uint64_t ticks,
                        uint64_t check_every) {
    PollenMark amarks[4], pmarks[4];
    size_t na, np;
    World reloaded, bug_reloaded;
    char name[64];
    World_run_ticks(w, 64);
    CHECK(World_create_species(w, true), "%s create animal species", label);
    CHECK(World_create_species(w, false), "%s create plant species", label);
    if (w->zoo_protos.size > 1)
        CHECK(World_copy_species(w, true, 0), "%s copy animal species",
              label);
    if (w->leaf_protos.size > 1)
        CHECK(World_copy_species(w, false, 0), "%s copy plant species",
              label);
    rename_species(w, true, w->zoo_protos.size - 1, "Edited Animal");
    rename_species(w, false, w->leaf_protos.size - 1, "Edited Plant");
    /* pop<->proto execution paths (session 23 item 5). */
    if (w->zoo_protos.size > 0) {
        (void)World_population_to_prototype(w, true, 0);
        (void)World_prototype_to_population(w, true, 0);
    }
    if (w->leaf_protos.size > 0) {
        (void)World_population_to_prototype(w, false, 0);
        (void)World_prototype_to_population(w, false, 0);
    }
    na = inject_animal_pollen_only(w, amarks, 4);
    np = inject_plant_pollen(w, pmarks, 4);
    CHECK(na > 0, "%s alive animals for pollen injection", label);
    CHECK(np > 0, "%s alive plants for pollen injection", label);
    snprintf(name, sizeof name, "Edited %s", label);
    World_init(&reloaded);
    if (save_reload_renamed(w, name, false, &reloaded)) {
        CHECK(reloaded.leaf_protos.size == w->leaf_protos.size &&
                  reloaded.zoo_protos.size == w->zoo_protos.size,
              "%s species counts survive save/reload", label);
        check_pollen_marks(&reloaded, true, amarks, na, true, label);
        check_pollen_marks(&reloaded, false, pmarks, np, true, label);
        /* Save->load->save byte stability of the edited world. */
        {
            LifSaveOptions opts;
            SlBytes b1, b2;
            SlString err;
            World again;
            LifSaveOptions_init(&opts);
            sl_bytes_init(&b1);
            sl_bytes_init(&b2);
            sl_string_init(&err);
            World_init(&again);
            CHECK(World_save_lif(&reloaded, &b1, &opts, &err),
                  "%s resave edited: %s", label, err.data ? err.data : "?");
            {
                LoadOptions lo;
                LoadOptions_init(&lo);
                lo.load_wingalf = false;
                CHECK(load_world_from_lif_bytes(&b1, &again, &err, &lo),
                      "%s reload edited resave", label);
                LoadOptions_free(&lo);
            }
            CHECK(World_save_lif(&again, &b2, &opts, &err),
                  "%s second resave edited", label);
            CHECK(b1.size == b2.size &&
                      (b1.size == 0 || memcmp(b1.data, b2.data, b1.size) == 0),
                  "%s edited save->load->save byte-identical (%zu vs %zu)",
                  label, b1.size, b2.size);
            World_free(&again);
            sl_string_free(&err);
            sl_bytes_free(&b1);
            sl_bytes_free(&b2);
            LifSaveOptions_free(&opts);
        }
        soak(&reloaded, name, ticks, check_every);
        /* Post-soak save/reload still loads and ticks deterministically. */
        {
            World post, post2;
            uint64_t c1, c2;
            World_init(&post);
            World_init(&post2);
            if (save_reload_renamed(&reloaded, name, false, &post) &&
                save_reload_renamed(&reloaded, name, false, &post2)) {
                World_run_ticks(&post, 256);
                World_run_ticks(&post2, 256);
                c1 = World_checksum(&post);
                c2 = World_checksum(&post2);
                CHECK(c1 == c2, "%s post-soak twin determinism", label);
            }
            World_free(&post);
            World_free(&post2);
        }
    }
    World_free(&reloaded);
    /* Opt-in Windows pollen bug: pollen-only pollen zeroed. */
    World_init(&bug_reloaded);
    if (save_reload_renamed(w, name, true, &bug_reloaded))
        check_pollen_marks(&bug_reloaded, true, amarks, na, false, label);
    World_free(&bug_reloaded);
}

/* ---- synthetic scenarios ------------------------------------------ */
/* Scramble-created species on an empty world (session-12 pattern),
 * then create/copy/rename/pollen edits and soak.  No lif_base, so
 * no save here; save paths are covered by the writer-built world. */
static void synthetic_created_soak(uint64_t ticks, uint64_t check_every) {
    World w;
    SlString err;
    LoadOptions opts;
    PollenMark amarks[4];
    size_t na;
    int32_t cell;
    World_init(&w);
    sl_string_init(&err);
    LoadOptions_init(&opts);
    opts.seed.has = true;
    opts.seed.value = 23006;
    opts.load_wingalf = false;
    CHECK(make_empty_world(32, 64, &w, &err, &opts),
          "make_empty_world: %s", err.data ? err.data : "?");
    LoadOptions_free(&opts);
    sl_string_free(&err);
    /* Generic terrain: soil gradient + uniform climate byte, the
     * shape shipped worlds use (cellLo low bits, cellHi1 ~8). */
    for (cell = 0; cell < World_num_cells(&w); ++cell) {
        w.layers[kCellLo].data[cell] =
            (uint8_t)(((cell % 64) / 8) << 3);
        w.layers[kCellHi1].data[cell] = 8;
    }
    w.state.gMarchingMutantNum = 4;
    w.state.gDoPlantMutants = 1;
    w.state.gDoAnimalMutants = 1;
    w.state.gWorldSize = 2;
    w.state.gPopulatePlaceNumber = 3;
    w.state.gSelectedOrgot = -1;
    World_scramble_extinct_species(&w);
    CHECK(w.leaf_protos.size == 4 && w.zoo_protos.size == 4,
          "scramble created 4+4 species (%zu+%zu)", w.leaf_protos.size,
          w.zoo_protos.size);
    CHECK(World_plant_alive(&w) > 0 && World_animal_alive(&w) > 0,
          "scramble populated (%zu+%zu)", World_plant_alive(&w),
          World_animal_alive(&w));
    CHECK(World_create_species(&w, true), "synthetic create animal");
    CHECK(World_create_species(&w, false), "synthetic create plant");
    CHECK(World_copy_species(&w, true, 0), "synthetic copy animal");
    CHECK(World_copy_species(&w, false, 0), "synthetic copy plant");
    rename_species(&w, true, w.zoo_protos.size - 1, "Created Animal");
    rename_species(&w, false, w.leaf_protos.size - 1, "Created Plant");
    /* Fill both kingdoms to the 32-species cap by alternating
     * create/copy, rename the last slots (over-long names cap at
     * 15), and verify create/copy refuse past the cap. */
    while (w.leaf_protos.size < 32 || w.zoo_protos.size < 32) {
        if (w.zoo_protos.size < 32) {
            bool ok = (w.zoo_protos.size & 1)
                          ? World_copy_species(&w, true, 0)
                          : World_create_species(&w, true);
            CHECK(ok, "fill animal species to cap (%zu)",
                  w.zoo_protos.size);
            if (!ok) break;
        }
        if (w.leaf_protos.size < 32) {
            bool ok = (w.leaf_protos.size & 1)
                          ? World_copy_species(&w, false, 0)
                          : World_create_species(&w, false);
            CHECK(ok, "fill plant species to cap (%zu)",
                  w.leaf_protos.size);
            if (!ok) break;
        }
    }
    CHECK(w.leaf_protos.size == 32 && w.zoo_protos.size == 32,
          "species cap reached (%zu+%zu)", w.leaf_protos.size,
          w.zoo_protos.size);
    CHECK(!World_create_species(&w, true), "create animal past cap refused");
    CHECK(!World_create_species(&w, false), "create plant past cap refused");
    CHECK(!World_copy_species(&w, true, 0), "copy animal past cap refused");
    CHECK(!World_copy_species(&w, false, 0), "copy plant past cap refused");
    rename_species(&w, true, 31, "Cap Animal Species");
    rename_species(&w, false, 31, "Cap Plant Species");
    na = inject_animal_pollen_only(&w, amarks, 4);
    CHECK(na > 0, "synthetic pollen injection");
    soak(&w, "synthetic-created", ticks, check_every);
    World_free(&w);
}

/* Writer-built synthetic .LIF: sane species records + members with
 * every pollen/fathers combination, loaded through the real loader
 * so save/rename/pollen paths run without disc data. */
static void synthetic_record(SpeciesRecord *rec, bool animal, int slot,
                             const char *name) {
    size_t size = animal ? 384 : 680;
    size_t len = strlen(name);
    int i;
    SpeciesRecord_init(rec);
    rec->is_animal = animal;
    sl_bytes_resize(&rec->raw, size);
    memset(rec->raw.data, 0, size);
    for (i = 0; i < 10; ++i)
        rec->raw.data[i] = (uint8_t)(0x40 + slot * 7 + i * 13);
    if (len > 15) len = 15;
    rec->raw.data[10] = (uint8_t)len;
    memcpy(rec->raw.data + 11, name, len);
    rec->raw.data[28] = (uint8_t)(((animal ? 192 : 64) + slot) >> 6);
    rec->raw.data[29] = (uint8_t)(((animal ? 192 : 64) + slot) << 2);
    rec->raw.data[31] = 1;
    rec->raw.data[32] = 1;
    rec->raw.data[33] = 127;
    rec->raw.data[34] = (uint8_t)(slot % 16);
    rec->raw.data[35] = 31;
    if (animal)
        for (i = 0; i < 24; ++i)
            rec->raw.data[40 + i] = (uint8_t)(0x30 + slot * 11 + i * 7);
    CHECK(refresh_species_record(rec), "synthetic record refresh");
}

static bool build_synthetic_world(World *out) {
    LifFile f;
    BioGameState bio;
    LifSaveOptions opts;
    SlBytes bytes;
    SlString err;
    LoadOptions lo;
    bool ok;
    int i, cell;
    LifFile_init(&f);
    memset(f.header.raw, 0, sizeof f.header.raw);
    f.header.raw[1] = 9;
    memcpy(f.header.raw + 2, "Synthetic Nine", 9);
    memcpy(f.header.raw + 65, "SLZO", 4);
    memcpy(f.header.raw + 69, "SMLS", 4);
    memcpy(f.header.type, "SLZO", 4);
    memcpy(f.header.creator, "SMLS", 4);
    sl_bytes_resize(&f.chunk_raw, 20);
    sl_bytes_resize(&f.bio_raw, 1702);
    f.rows = 32;
    f.cols = 64;
    for (i = 0; i < 5; ++i)
        sl_bytes_resize(&f.layers[i], 32 * 64);
    for (cell = 0; cell < 32 * 64; ++cell) {
        f.layers[0].data[cell] = (uint8_t)(((cell % 64) / 8) << 3);
        f.layers[1].data[cell] = 8;
    }
    {
        static const char *const pnames[2] = {"Synth Plant A", "Synth Plant B"};
        static const char *const anames[2] = {"Synth Animal A",
                                              "Synth Animal B"};
        for (i = 0; i < 2; ++i) {
            SpeciesRecord rec;
            synthetic_record(&rec, false, i, pnames[i]);
            SL_VEC_PUSH(f.plant_records, rec);
            synthetic_record(&rec, true, i, anames[i]);
            SL_VEC_PUSH(f.animal_records, rec);
        }
    }
    /* 120 plants / 80 animals, distinct cells per kingdom, member
     * fields in shipped ranges, pollen/fathers cycling all four
     * combinations for animals. */
    for (i = 0; i < 120; ++i) {
        uint8_t member[38], pollen[10];
        MemberRecord mr;
        int sp = i % 2;
        cell = (i * 17 + 3) % (32 * 64);
        while (f.layers[2].data[cell] & 0x80) cell = (cell + 1) % (32 * 64);
        memset(member, 0, sizeof member);
        wr32(member, 4, i + 1);          /* ID */
        member[8] = 0x01; /* alive, adult stage in cell layer */
        member[0x0a] = 0x00; member[0x0b] = 0x40;  /* health 0x4000 */
        member[0x0c] = 0x00; member[0x0d] = 0x20;  /* food */
        member[0x0e] = 0x00; member[0x0f] = 0x10;  /* weight */
        member[0x10] = 0x00; member[0x11] = 0x20;  /* water */
        member[0x14] = 0x00; member[0x15] = 0x08;  /* size */
        member[0x1e] = 0x40;             /* health cap byte */
        memset(pollen, 0x5a, sizeof pollen);
        MemberRecord_init(&mr);
        encode_plant_member_record((uint16_t)sp, (uint16_t)(cell % 64),
                                   (uint16_t)(cell / 64), member,
                                   (i & 1) ? pollen : NULL, &mr);
        SL_VEC_PUSH(f.plant_member_records, mr);
        f.layers[2].data[cell] = (uint8_t)(0xe0 | sp); /* alive+stage */
    }
    for (i = 0; i < 80; ++i) {
        uint8_t member[38], inner[58], pollen[10], fathers[34];
        MemberRecord mr;
        int sp = (i * 2) / 80;
        cell = (i * 23 + 11) % (32 * 64);
        while (f.layers[3].data[cell] & 0x80) cell = (cell + 1) % (32 * 64);
        memset(member, 0, sizeof member);
        memset(inner, 0, sizeof inner);
        wr32(member, 4, i + 1);
        member[8] = 0x01;
        member[0x0a] = 0x00; member[0x0b] = 0x40;
        member[0x0c] = 0x00; member[0x0d] = 0x20;
        member[0x0e] = 0x00; member[0x0f] = 0x10;
        member[0x10] = 0x00; member[0x11] = 0x20;
        member[0x1e] = 0x40;
        inner[0] = (uint8_t)(cell % 64);
        inner[2] = (uint8_t)(cell / 64);
        inner[0x28] = (uint8_t)((i & 1) ? 1 : 2);
        memset(pollen, 0xa5, sizeof pollen);
        memset(fathers, 0x3c, sizeof fathers);
        MemberRecord_init(&mr);
        encode_animal_member_record(
            (uint16_t)sp, member, inner, (i & 2) ? fathers : NULL,
            (i & 1) ? pollen : NULL, false, &mr);
        SL_VEC_PUSH(f.animal_member_records, mr);
        f.layers[3].data[cell] = (uint8_t)(0x80 | sp);
    }
    BioGameState_init(&bio);
    bio.rng_seed = 23006;
    bio.gTicksPerDayExp = 5;
    bio.gDaysPerYearExp = 4;
    /* SIMINIT _InitializeLawsOfPhysics defaults (1:0x07ae), so the
     * synthetic ecology runs under shipped physics, not zeros. */
    bio.gToxinHealthCostExp = 8;
    bio.gPlagueHealthCostExp = 8;
    bio.gOldAgeHealthCostExp = 8;
    bio.gCrowdingHealthCostExp = 8;
    bio.gBattleHealthCostExp = 8;
    bio.gPlantEvapFactor = 6;
    bio.gPlantFoodFactor = 10;
    bio.gFlyCostExp = 2;
    bio.gLifeSpanExp = 2;
    bio.gYearDayLenVar = 127;
    bio.gYearRainfallVar = 63;
    bio.gYearTempVar = 63;
    bio.gYearRainfallPeak = 192;
    bio.gPreGestationCostExp = 5;
    bio.gPreGrowthCostExp = 11;
    bio.gWalkCostExp = 1;
    bio.gClimbCostExp = 1;
    bio.gHealingCostExp = 1;
    bio.gMutationExp = 4;
    bio.gAnimalFoodValueExp = 2;
    bio.gPlantFoodValueExp = 2;
    bio.gFilterFoodValueExp = 2;
    bio.gFruitFoodValueExp = 2;
    bio.gNectarFoodValueExp = 2;
    bio.gSeedsFoodValueExp = 2;
    bio.gWorldSize = 2;
    bio.gSeasonalChanges = 1;
    bio.gAutoSpeciateOn = 1;
    {
        static const uint8_t meat_order[32] = {
            0, 12, 15, 1, 13, 16, 2, 14, 17, 5, 21, 18, 19, 3, 4, 6,
            22, 11, 7, 8, 20, 10, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32};
        int k;
        for (k = 0; k < 32; ++k) bio.gMeatGeneOrder[k] = meat_order[k];
        for (k = 0; k < 9; ++k) bio.gLeafGeneOrder[k] = (uint8_t)k;
    }
    encode_bio_game_rec(&bio, f.bio_raw.data, f.bio_raw.size);
    BioGameState_free(&bio);
    LifSaveOptions_init(&opts);
    opts.world_name.has = true;
    sl_string_assign(&opts.world_name.value, "Synthetic Nine");
    sl_string_init(&err);
    ok = recompute_lif_tail(&f, &opts, &err);
    CHECK(ok, "synthetic recompute_lif_tail: %s", err.data ? err.data : "?");
    LifSaveOptions_free(&opts);
    sl_bytes_init(&bytes);
    if (ok) {
        LifFile_serialize(&f, &bytes);
        LoadOptions_init(&lo);
        lo.load_wingalf = false;
        ok = load_world_from_lif_bytes(&bytes, out, &err, &lo);
        LoadOptions_free(&lo);
        CHECK(ok, "load synthetic writer world: %s",
              err.data ? err.data : "?");
    }
    sl_bytes_free(&bytes);
    sl_string_free(&err);
    LifFile_free(&f);
    return ok;
}

/* ---- directory scenarios ------------------------------------------ */
static bool has_ext(const char *name, const char *ext) {
    size_t n = strlen(name), e = strlen(ext);
    size_t i;
    if (n < e) return false;
    for (i = 0; i < e; ++i) {
        char a = name[n - e + i], b = ext[i];
        if (a >= 'a' && a <= 'z') a = (char)(a - 'a' + 'A');
        if (b >= 'a' && b <= 'z') b = (char)(b - 'a' + 'A');
        if (a != b) return false;
    }
    return true;
}

typedef struct {
    char (*names)[512];
    size_t size, cap;
} NameVec;

static void collect_files(const char *dir, const char *prefix, NameVec *out) {
    DIR *d = opendir(dir);
    struct dirent *e;
    if (!d) return;
    while ((e = readdir(d)) != NULL) {
        char path[1024], rel[512];
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
            continue;
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        snprintf(rel, sizeof rel, "%s%s", prefix, e->d_name);
        if (sl_path_is_dir(path)) {
            char sub[513];
            snprintf(sub, sizeof sub, "%s/", rel);
            collect_files(path, sub, out);
        } else {
            if (out->size == out->cap) {
                out->cap = out->cap ? out->cap * 2 : 64;
                out->names = (char (*)[512])realloc(
                    out->names, out->cap * sizeof *out->names);
            }
            snprintf(out->names[out->size], 512, "%s", rel);
            ++out->size;
        }
    }
    closedir(d);
}

static int cmp_names(const void *a, const void *b) {
    return strcmp((const char *)a, (const char *)b);
}

/* Cross-version root: soak every GAMES LIF world, byte-round-trip every
 * species/zoo file.  Returns world count. */
static int cross_version_soak(const char *root, uint64_t ticks,
                              uint64_t check_every) {
    NameVec files;
    size_t i;
    int worlds = 0, species_files = 0;
    memset(&files, 0, sizeof files);
    collect_files(root, "", &files);
    qsort(files.names, files.size, sizeof *files.names, cmp_names);
    for (i = 0; i < files.size; ++i) {
        const char *rel = files.names[i];
        char path[1024];
        snprintf(path, sizeof path, "%s/%s", root, rel);
        if (has_ext(rel, ".LIF")) {
            World w;
            SlString err;
            LoadOptions lo;
            World_init(&w);
            sl_string_init(&err);
            LoadOptions_init(&lo);
            lo.load_wingalf = false;
            if (load_world(path, &w, &err, &lo)) {
                char label[128];
                snprintf(label, sizeof label, "xver:%s", rel);
                soak(&w, label, ticks, check_every);
                ++worlds;
            } else {
                CHECK(false, "load cross-version world %s: %s", rel,
                      err.data ? err.data : "?");
            }
            LoadOptions_free(&lo);
            sl_string_free(&err);
            World_free(&w);
        } else if (has_ext(rel, ".ANL") || has_ext(rel, ".PNT") ||
                   has_ext(rel, ".ZAN") || has_ext(rel, ".ZPL")) {
            SpeciesFile sf;
            SlBytes orig, reser;
            SlString err;
            SpeciesFile_init(&sf);
            sl_bytes_init(&orig);
            sl_bytes_init(&reser);
            sl_string_init(&err);
            CHECK(sl_read_file(path, &orig), "read species file %s", rel);
            CHECK(parse_species_file(&orig, &sf, &err),
                  "parse species file %s: %s", rel, err.data ? err.data : "?");
            SpeciesFile_serialize(&sf, &reser);
            CHECK(orig.size == reser.size &&
                      (orig.size == 0 ||
                       memcmp(orig.data, reser.data, orig.size) == 0),
                  "species file byte round-trip %s", rel);
            ++species_files;
            sl_string_free(&err);
            sl_bytes_free(&reser);
            sl_bytes_free(&orig);
            SpeciesFile_free(&sf);
        }
    }
    printf("XVER root=%s worlds=%d species_zoo_files=%d\n", root, worlds,
           species_files);
    free(files.names);
    return worlds;
}

static long env_long(const char *name, long fallback) {
    const char *v = getenv(name);
    char *end = NULL;
    long n;
    if (!v || !*v) return fallback;
    n = strtol(v, &end, 10);
    return end == v ? fallback : n;
}

int main(int argc, char **argv) {
    const char *disc_dir = argc > 1 ? argv[1] : NULL;
    const char *xver_root = argc > 2 ? argv[2] : NULL;
    const uint64_t ticks = (uint64_t)env_long("SIMLIFE_S23I6_TICKS", 512);
    const uint64_t check_every =
        (uint64_t)env_long("SIMLIFE_S23I6_CHECK_EVERY", 64);
    World w;

    synthetic_created_soak(ticks, check_every);

    World_init(&w);
    if (build_synthetic_world(&w))
        edited_soak(&w, "synthetic", ticks, check_every);
    World_free(&w);

    if (disc_dir) {
        /* Shipped BREMSBIZ: checksum pin, then edited soak. */
        static const char *const layouts[] = {
            "SIMLIFE/GAMES/BREMSBIZ.LIF", "GAMES/BREMSBIZ.LIF",
            "BREMSBIZ.LIF"};
        size_t i;
        bool loaded = false;
        for (i = 0; i < sizeof layouts / sizeof layouts[0] && !loaded; ++i) {
            char path[1024];
            SlString err;
            LoadOptions lo;
            snprintf(path, sizeof path, "%s/%s", disc_dir, layouts[i]);
            if (!sl_path_exists(path)) continue;
            World_init(&w);
            sl_string_init(&err);
            LoadOptions_init(&lo);
            lo.load_wingalf = false;
            loaded = load_world(path, &w, &err, &lo);
            CHECK(loaded, "load BREMSBIZ: %s", err.data ? err.data : "?");
            LoadOptions_free(&lo);
            sl_string_free(&err);
        }
        CHECK(loaded, "BREMSBIZ found under disc dir");
        if (loaded) {
            World probe;
            World_copy(&probe, &w);
            World_run_ticks(&probe, 64);
            CHECK(World_checksum(&probe) == 0x81bc66b03e2a054dULL,
                  "BREMSBIZ 64t checksum pin %016" PRIx64,
                  World_checksum(&probe));
            World_free(&probe);
            edited_soak(&w, "BREMSBIZ", ticks, check_every);
        }
        World_free(&w);
    }

    if (xver_root) {
        int worlds = cross_version_soak(xver_root, ticks, check_every);
        CHECK(worlds > 0, "cross-version worlds soaked");
        /* Edited soak on a DOS-only world when present. */
        char path[1024];
        snprintf(path, sizeof path, "%s/GAMES/PRELUDE.LIF", xver_root);
        if (sl_path_exists(path)) {
            SlString err;
            LoadOptions lo;
            World_init(&w);
            sl_string_init(&err);
            LoadOptions_init(&lo);
            lo.load_wingalf = false;
            if (load_world(path, &w, &err, &lo))
                edited_soak(&w, "PRELUDE", ticks, check_every);
            else
                CHECK(false, "load PRELUDE: %s", err.data ? err.data : "?");
            LoadOptions_free(&lo);
            sl_string_free(&err);
            World_free(&w);
        }
    }

    printf("session23_item6_soak_test: %d checks, %d failures, ticks=%" PRIu64
           " check_every=%" PRIu64 "\n",
           g_checks, g_failures, ticks, check_every);
    return g_failures ? 1 : 0;
}
