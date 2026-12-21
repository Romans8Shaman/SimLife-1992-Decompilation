/* Session 19 bughunt 2: save/load torture -- trajectory identity.
 *
 * Byte-identity of unedited/edited saves is already covered by
 * save_test; this hunt asks what save -> reload -> continue does
 * to the trajectory, and decomposes the divergence:
 *
 *   A  uninterrupted N+M ticks
 *   B  N ticks, save .LIF, reload, M ticks   (the player path)
 *   C  B but with the live CRT RNG state restored after reload
 *   E  A-at-N copied and compacted exactly as the saver writes
 *      it (alive members only; plants in cell order behind the
 *      plantCell gate, animals grouped by species; proto
 *      capacity/population/seed/next-ID recomputed as the loader
 *      recomputes them), then M ticks with A's RNG state
 *
 * Original semantics (notes/save_writer.md, rng.h): the saver
 * stores _GetQRandSeed -- the seed last SET, not the live CRT
 * state -- and _gLoadGameFile re-seeds from it.  B therefore
 * restarts the RNG sequence and cannot match A; that is the
 * original's behaviour, not a port bug, and this test quantifies
 * it instead of forcing identity.  The port-faithfulness claim
 * is C == E on canonical state (layers + alive-member multisets
 * + raw RNG): everything the file format drops (dead slots,
 * proto census arrays, diversity/evaluation, loop scratch) is
 * accounted for by compaction, and nothing else trajectory-
 * relevant is lost or mangled.  A vs C equality is reported:
 * where it fails, dead-slot compaction alone explains it
 * (SOCIALLE: births reuse dead slots in A, append in C).
 *
 * Default (ctest) mode is short.  SIMLIFE_SAVELOAD_LONG=1 runs
 * the full hunt: seeded-random save points, mid-day, year
 * boundary -1/+0, long-run states, edited worlds (terrain,
 * plantCell gate, species initialize/scramble, autospeciation
 * on, poacher dozer in progress), save->reload->save byte
 * identity at every save point, and corrupted/truncated/
 * bit-flipped saves (structural corruption must error; payload
 * flips the format cannot detect must load, tick, re-save and
 * reload safely).
 *
 * Usage: session19_saveload_test [disc-dir]
 */
#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "data_files.h"
#include "world.h"

static int g_checks = 0;
static int g_failures = 0;
#define CHECK(cond, ...)                                                \
    do {                                                                \
        ++g_checks;                                                    \
        if (!(cond)) {                                                 \
            ++g_failures;                                              \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                 \
            printf(__VA_ARGS__);                                        \
            printf("\n");                                               \
        }                                                               \
    } while (0)

/* ---- canonical state hash ------------------------------------ */
static uint64_t fnv(const void *p, size_t n, uint64_t h) {
    const uint8_t *b = (const uint8_t *)p;
    size_t i;
    for (i = 0; i < n; ++i) {
        h ^= b[i];
        h *= 1099511628211ull;
    }
    return h;
}
#define H0 14695981039346656037ull
typedef struct { uint8_t buf[0x26 + 58 + 34 + 10 + 8]; } Rec;
static int cmp_rec(const void *a, const void *b) {
    return memcmp(a, b, sizeof(Rec));
}
typedef struct {
    uint64_t layers, plants, animals;
    size_t alive_p, alive_a;
    uint32_t raw_rng;
} Canon;
static Canon canon(const World *w) {
    Canon c;
    size_t n, m, i;
    Rec *r;
    int li;
    c.layers = H0;
    for (li = 0; li < kLayerCount; ++li)
        c.layers = fnv(w->layers[li].data, w->layers[li].size, c.layers);
    n = w->plant_member_species.size;
    r = (Rec *)calloc(n ? n : 1, sizeof(Rec));
    m = 0;
    for (i = 0; i < n; ++i) {
        const uint8_t *mem = w->plant_member_model.data + i * 0x26;
        Rec *d;
        if (!(mem[8] & 1)) continue;
        d = &r[m++];
        memcpy(d->buf, mem, 0x26);
        memcpy(d->buf + 0x26, &w->plant_member_species.data[i], 2);
        memcpy(d->buf + 0x28, &w->plant_member_cell.data[i], 4);
        if (w->plant_has_pollen.data[i])
            memcpy(d->buf + 0x2c, w->plant_pollen.data + i * 10, 10);
        d->buf[0x36] = (uint8_t)w->plant_has_pollen.data[i];
    }
    qsort(r, m, sizeof(Rec), cmp_rec);
    c.plants = fnv(r, m * sizeof(Rec), H0);
    c.alive_p = m;
    free(r);
    n = w->animal_member_species.size;
    r = (Rec *)calloc(n ? n : 1, sizeof(Rec));
    m = 0;
    for (i = 0; i < n; ++i) {
        const uint8_t *mem = w->animal_member_model.data + i * 0x26;
        Rec *d;
        if (!(mem[8] & 1)) continue;
        d = &r[m++];
        memcpy(d->buf, mem, 0x26);
        memcpy(d->buf + 0x26, w->animal_inner_model.data + i * 58, 58);
        memcpy(d->buf + 0x26 + 58, &w->animal_member_species.data[i], 2);
        if (w->animal_has_pollen.data[i])
            memcpy(d->buf + 0x26 + 60, w->animal_pollen.data + i * 10, 10);
        if (w->animal_has_fathers.data[i])
            memcpy(d->buf + 0x26 + 70, w->animal_fathers.data + i * 34, 34);
        d->buf[0x26 + 104] = (uint8_t)w->animal_has_pollen.data[i];
        d->buf[0x26 + 105] = (uint8_t)w->animal_has_fathers.data[i];
    }
    qsort(r, m, sizeof(Rec), cmp_rec);
    c.animals = fnv(r, m * sizeof(Rec), H0);
    c.alive_a = m;
    free(r);
    c.raw_rng = MsCrtRand_raw_seed(SimRng_crt((SimRng *)&w->rng));
    return c;
}
static bool canon_eq(const Canon *a, const Canon *b) {
    return a->layers == b->layers && a->plants == b->plants &&
           a->animals == b->animals && a->alive_p == b->alive_p &&
           a->alive_a == b->alive_a && a->raw_rng == b->raw_rng;
}

/* ---- E: compact a copy of A exactly as save+load would ------- */
static void put32(uint8_t *p, size_t off, uint32_t v) {
    memcpy(p + off, &v, 4);
}
static void compact_like_save(World *e) {
    size_t cells = (size_t)e->rows * (size_t)e->cols;
    size_t n, i, cell, s;
    long *at_cell;
    /* Plants: first alive slot per cell, emitted in cell order
     * behind the plantCell 0x80 gate, species from the cell byte
     * (_gSaveAllLeafLife / build_edited_lif_file). */
    n = e->plant_member_species.size;
    at_cell = (long *)malloc(cells * sizeof(long));
    for (cell = 0; cell < cells; ++cell) at_cell[cell] = -1;
    for (i = 0; i < n; ++i) {
        int32_t ci = e->plant_member_cell.data[i];
        if ((e->plant_member_model.data[i * 0x26 + 8] & 1) && ci >= 0 &&
            (size_t)ci < cells && at_cell[ci] < 0)
            at_cell[ci] = (long)i;
    }
    {
        /* Stage through temporaries: emission order != slot order. */
        SlBytes model, pollen;
        U16Vec species;
        I32Vec cellv;
        CharVec has;
        sl_bytes_init(&model); sl_bytes_init(&pollen);
        SL_VEC_INIT(species); SL_VEC_INIT(cellv); SL_VEC_INIT(has);
        for (cell = 0; cell < cells; ++cell) {
            uint8_t byte = e->layers[kPlantCell].size == cells
                               ? e->layers[kPlantCell].data[cell] : 0x80;
            long idx;
            if (!(byte & 0x80)) continue;
            idx = at_cell[cell];
            if (idx < 0) continue;
            i = (size_t)idx;
            sl_bytes_append(&model, e->plant_member_model.data + i * 0x26,
                            0x26);
            sl_bytes_append(&pollen, e->plant_pollen.data + i * 10, 10);
            SL_VEC_PUSH(species, (uint16_t)(byte & 0x1f));
            SL_VEC_PUSH(cellv, (int32_t)cell);
            SL_VEC_PUSH(has, e->plant_has_pollen.data[i]);
        }
        sl_bytes_free(&e->plant_member_model);
        e->plant_member_model = model;
        sl_bytes_free(&e->plant_pollen);
        e->plant_pollen = pollen;
        SL_VEC_FREE(e->plant_member_species);
        e->plant_member_species = species;
        SL_VEC_FREE(e->plant_member_cell);
        e->plant_member_cell = cellv;
        SL_VEC_FREE(e->plant_has_pollen);
        e->plant_has_pollen = has;
    }
    free(at_cell);
    /* Animals: alive only, grouped by species, stable in slot
     * order (_gSaveAllMeatLife). */
    n = e->animal_member_species.size;
    {
        SlBytes model, inner, pollen, fathers;
        U16Vec species;
        CharVec has_p, has_f;
        sl_bytes_init(&model); sl_bytes_init(&inner);
        sl_bytes_init(&pollen); sl_bytes_init(&fathers);
        SL_VEC_INIT(species); SL_VEC_INIT(has_p); SL_VEC_INIT(has_f);
        for (s = 0; s < e->zoo_protos.size; ++s)
            for (i = 0; i < n; ++i) {
                if (e->animal_member_species.data[i] != s) continue;
                if (!(e->animal_member_model.data[i * 0x26 + 8] & 1))
                    continue;
                sl_bytes_append(&model,
                                e->animal_member_model.data + i * 0x26,
                                0x26);
                sl_bytes_append(&inner,
                                e->animal_inner_model.data + i * 58, 58);
                sl_bytes_append(&pollen, e->animal_pollen.data + i * 10,
                                10);
                sl_bytes_append(&fathers,
                                e->animal_fathers.data + i * 34, 34);
                SL_VEC_PUSH(species, (uint16_t)s);
                SL_VEC_PUSH(has_p, e->animal_has_pollen.data[i]);
                SL_VEC_PUSH(has_f, e->animal_has_fathers.data[i]);
            }
        sl_bytes_free(&e->animal_member_model);
        e->animal_member_model = model;
        sl_bytes_free(&e->animal_inner_model);
        e->animal_inner_model = inner;
        sl_bytes_free(&e->animal_pollen);
        e->animal_pollen = pollen;
        sl_bytes_free(&e->animal_fathers);
        e->animal_fathers = fathers;
        SL_VEC_FREE(e->animal_member_species);
        e->animal_member_species = species;
        SL_VEC_FREE(e->animal_has_pollen);
        e->animal_has_pollen = has_p;
        SL_VEC_FREE(e->animal_has_fathers);
        e->animal_has_fathers = has_f;
    }
    /* Proto capacity/population/seeds/next-ID as build_engine_model
     * recomputes them from the loaded records.  Sweep 2:
     * loaded next-ID is the loaded member COUNT
     * (_gLoadOnePlant 7:0x4d82 / _gLoadOneAnimal 7:0x50b3
     * increment proto+0x1c from zero per member), not
     * max-ID+1; duplicate IDs after load are the original's
     * bug, preserved. */
    for (s = 0; s < e->leaf_protos.size; ++s) {
        uint32_t pop = 0, seeds = 0;
        for (i = 0; i < e->plant_member_species.size; ++i) {
            const uint8_t *mem = e->plant_member_model.data + i * 0x26;
            if (e->plant_member_species.data[i] != s) continue;
            ++pop;
            if (mem[8] & 0x10) ++seeds;
        }
        int32_t next_id = (int32_t)pop;
        put32(e->leaf_protos.data[s].bytes, 0, pop);
        put32(e->leaf_protos.data[s].bytes, 4, pop);
        put32(e->leaf_protos.data[s].bytes, 8, seeds);
        put32(e->leaf_protos.data[s].bytes, 0x1c, (uint32_t)next_id);
    }
    for (s = 0; s < e->zoo_protos.size; ++s) {
        uint32_t pop = 0;
        for (i = 0; i < e->animal_member_species.size; ++i) {
            if (e->animal_member_species.data[i] != s) continue;
            ++pop;
        }
        int32_t next_id = (int32_t)pop;
        put32(e->zoo_protos.data[s].bytes, 0, pop);
        put32(e->zoo_protos.data[s].bytes, 4, pop);
        put32(e->zoo_protos.data[s].bytes, 0x1c, (uint32_t)next_id);
    }
}

/* ---- case runner ---------------------------------------------- */
typedef enum {
    EDIT_NONE, EDIT_TERRAIN, EDIT_PLANTCELL_GATE, EDIT_SPECIES,
    EDIT_SCRAMBLE, EDIT_AUTOSPECIATE, EDIT_POACHER
} Edit;

static bool load_named(const char *disc, const char *name, World *w) {
    static const char *const pats[] = {"%s/SIMLIFE/GAMES/%s.LIF",
                                       "%s/GAMES/%s.LIF", "%s/%s.LIF"};
    char path[1024];
    size_t i;
    SlString err;
    sl_string_init(&err);
    for (i = 0; i < 3; ++i) {
        snprintf(path, sizeof path, pats[i], disc, name);
        World_init(w);
        if (load_world(path, w, &err, NULL)) {
            sl_string_free(&err);
            return true;
        }
        World_free(w);
    }
    printf("cannot load %s under %s: %s\n", name, disc, err.data);
    sl_string_free(&err);
    return false;
}

static int g_cases = 0;
static void run_case(const char *disc, const char *name, const char *tag,
                     long n_ticks, long m_ticks, Edit edit) {
    World a, b, c, e;
    SlString err;
    SlBytes saved, resaved;
    Canon ca_save, cb_save, ce_save, ca, cb, cc, ce;
    uint32_t raw_at_save;
    int32_t qseed;
    int tod_at_save;
    ++g_cases;
    sl_string_init(&err);
    if (!load_named(disc, name, &a)) {
        CHECK(false, "%s %s load", name, tag);
        sl_string_free(&err);
        return;
    }
    if (edit == EDIT_AUTOSPECIATE) a.state.gAutoSpeciateOn = 1;
    World_run_ticks(&a, n_ticks);
    switch (edit) {
    case EDIT_TERRAIN: {
        /* Raise a hill block and wet it via the layer bytes the
         * editor tools write (cellLo altitude / cellHi1). */
        int r, col;
        for (r = 4; r < 10 && r < a.rows; ++r)
            for (col = 4; col < 14 && col < a.cols; ++col) {
                size_t cell = (size_t)r * (size_t)a.cols + (size_t)col;
                a.layers[kCellLo].data[cell] =
                    (uint8_t)(a.layers[kCellLo].data[cell] + 0x30);
                a.layers[kTrailCell].data[cell] = 0x40;
            }
        break;
    }
    case EDIT_PLANTCELL_GATE: {
        /* Clear presence on some occupied plant cells: the saver
         * omits those alive plants (original gate). */
        size_t i, cleared = 0;
        for (i = 0; i < a.layers[kPlantCell].size && cleared < 25; ++i)
            if (a.layers[kPlantCell].data[i] & 0x80) {
                a.layers[kPlantCell].data[i] = 0;
                ++cleared;
            }
        break;
    }
    case EDIT_SPECIES:
        if (a.zoo_protos.size < 32)
            World_initialize_species(&a, true,
                                     (int16_t)a.zoo_protos.size,
                                     "HUNTBEAST");
        if (a.leaf_protos.size < 32)
            World_initialize_species(&a, false,
                                     (int16_t)a.leaf_protos.size,
                                     "HUNTPLANT");
        World_scramble_extinct_species(&a);
        World_run_ticks(&a, 64);
        break;
    case EDIT_SCRAMBLE:
        if (a.zoo_protos.size > 0) World_free_one_species(&a, true, 0);
        World_scramble_extinct_species(&a);
        World_run_ticks(&a, 64);
        break;
    case EDIT_POACHER:
        /* MainLoop toggles the in-progress flag, then the body
         * places the dozer; both must survive save/load. */
        a.state.gPoacherInProgress = 1;
        World_apply_disaster_command(&a, 0x866, true);
        a.leaf_mutant_num = 12345;
        a.meat_mutant_num = 6789;
        break;
    default:
        break;
    }
    ca_save = canon(&a);
    tod_at_save = a.state.gTimeOfDay;
    raw_at_save = ca_save.raw_rng;
    qseed = SimRng_get_qrand_seed(&a.rng);

    sl_bytes_init(&saved);
    CHECK(World_save_lif(&a, &saved, NULL, &err), "%s %s save: %s",
          name, tag, err.data);
    {
        LifFile lf;
        LifFile_init(&lf);
        CHECK(parse_lif_file(&saved, &lf, &err), "%s %s parse save",
              name, tag);
        /* Stored seed is _GetQRandSeed (last set), not live state. */
        CHECK((int32_t)lf.rng_seed == qseed,
              "%s %s stored seed %u != qrand seed %d", name, tag,
              lf.rng_seed, qseed);
        LifFile_free(&lf);
    }
    World_init(&b);
    CHECK(load_world_from_lif_bytes(&saved, &b, &err, NULL),
          "%s %s reload: %s", name, tag, err.data);
    cb_save = canon(&b);
    CHECK(b.state.gTime == a.state.gTime &&
              b.state.gTimeOfDay == a.state.gTimeOfDay,
          "%s %s gTime/tod %d/%d != %d/%d", name, tag, b.state.gTime,
          b.state.gTimeOfDay, a.state.gTime, a.state.gTimeOfDay);
    CHECK(SimRng_get_qrand_seed(&b.rng) == qseed &&
              cb_save.raw_rng == (uint32_t)(uint16_t)qseed,
          "%s %s reload RNG not reseeded from stored seed", name, tag);
    CHECK(b.leaf_protos.size == a.leaf_protos.size &&
              b.zoo_protos.size == a.zoo_protos.size,
          "%s %s species counts %zu/%zu != %zu/%zu", name, tag,
          b.leaf_protos.size, b.zoo_protos.size, a.leaf_protos.size,
          a.zoo_protos.size);
    if (edit == EDIT_POACHER) {
        CHECK(b.state.gPoacherInProgress == 1 &&
                  b.state.gDozerCellnum == a.state.gDozerCellnum &&
                  b.state.gDozerDir == a.state.gDozerDir,
              "%s %s dozer lost: flag %d cell %d->%d dir %d->%d",
              name, tag, b.state.gPoacherInProgress,
              a.state.gDozerCellnum, b.state.gDozerCellnum,
              a.state.gDozerDir, b.state.gDozerDir);
        CHECK(b.leaf_mutant_num == 12345 && b.meat_mutant_num == 6789,
              "%s %s mutant counters lost: %d/%d", name, tag,
              b.leaf_mutant_num, b.meat_mutant_num);
    }
    /* save -> reload -> save byte identity at this state. */
    sl_bytes_init(&resaved);
    CHECK(World_save_lif(&b, &resaved, NULL, &err),
          "%s %s resave: %s", name, tag, err.data);
    CHECK(resaved.size == saved.size &&
              memcmp(resaved.data, saved.data, saved.size) == 0,
          "%s %s resave not byte-identical (%zu vs %zu)", name, tag,
          resaved.size, saved.size);
    sl_bytes_free(&resaved);

    World_init(&e);
    World_copy(&e, &a);
    compact_like_save(&e);
    ce_save = canon(&e);
    /* Reloaded canonical state == compacted A (RNG aside). */
    {
        Canon x = cb_save, y = ce_save;
        x.raw_rng = y.raw_rng = 0;
        CHECK(canon_eq(&x, &y),
              "%s %s reload canonical != compacted A "
              "(alive %zu/%zu vs %zu/%zu)", name, tag, cb_save.alive_p,
              cb_save.alive_a, ce_save.alive_p, ce_save.alive_a);
    }
    World_init(&c);
    CHECK(load_world_from_lif_bytes(&saved, &c, &err, NULL),
          "%s %s reload C", name, tag);
    c.rng.crt_.seed_ = raw_at_save;

    World_run_ticks(&a, m_ticks);
    World_run_ticks(&b, m_ticks);
    World_run_ticks(&c, m_ticks);
    World_run_ticks(&e, m_ticks);
    ca = canon(&a); cb = canon(&b); cc = canon(&c); ce = canon(&e);
    CHECK(canon_eq(&cc, &ce),
          "%s %s C != E after %ld ticks (alive C %zu/%zu E %zu/%zu)",
          name, tag, m_ticks, cc.alive_p, cc.alive_a, ce.alive_p,
          ce.alive_a);
    printf("%-9s %-22s N=%-6ld M=%-5ld tod=%-3d alive@save %zu/%zu "
           "A %zu/%zu B %zu/%zu C %zu/%zu  A==C %s  B==A %s\n",
           name, tag, n_ticks, m_ticks, tod_at_save,
           ca_save.alive_p, ca_save.alive_a, ca.alive_p, ca.alive_a,
           cb.alive_p, cb.alive_a, cc.alive_p, cc.alive_a,
           canon_eq(&ca, &cc) ? "yes" : "no(compaction)",
           canon_eq(&ca, &cb) ? "yes" : "no(reseed)");
    World_free(&a); World_free(&b); World_free(&c); World_free(&e);
    sl_bytes_free(&saved);
    sl_string_free(&err);
}

/* Year-boundary save points: ticks from load until gYear first
 * increments (boundary), and one tick before it. */
static long ticks_to_year_boundary(const char *disc, const char *name) {
    World w;
    long t = 0;
    int32_t year;
    if (!load_named(disc, name, &w)) return -1;
    year = w.state.gYear;
    while (w.state.gYear == year && t < 100000) {
        World_run_ticks(&w, 1);
        ++t;
    }
    World_free(&w);
    return t;
}

/* ---- corrupted saves ------------------------------------------ */
static int g_corrupt_cases = 0;
static bool try_corrupt(const uint8_t *data, size_t n, bool must_fail,
                        const char *tag) {
    SlBytes b;
    World w;
    SlString err;
    bool ok;
    ++g_corrupt_cases;
    sl_bytes_init(&b);
    sl_bytes_append(&b, data, n);
    World_init(&w);
    sl_string_init(&err);
    ok = load_world_from_lif_bytes(&b, &w, &err, NULL);
    if (must_fail) {
        CHECK(!ok && err.size > 0, "corrupt %s loaded (must fail)", tag);
    } else if (ok) {
        /* Payload corruption the format cannot detect: must tick,
         * re-save and reload safely. */
        SlBytes out;
        World w2;
        World_run_ticks(&w, 64);
        sl_bytes_init(&out);
        if (World_save_lif(&w, &out, NULL, &err)) {
            World_init(&w2);
            if (load_world_from_lif_bytes(&out, &w2, &err, NULL))
                World_run_ticks(&w2, 64);
            World_free(&w2);
        }
        sl_bytes_free(&out);
    }
    World_free(&w);
    sl_string_free(&err);
    sl_bytes_free(&b);
    return ok;
}

static void corrupt_suite(const char *disc, bool long_mode) {
    World w;
    SlString err;
    SlBytes saved;
    size_t i, plant_mem, animal_mem;
    uint8_t *buf;
    /* Offsets in a BREMSBIZ save (32x64, 3+6 species): header 128,
     * chunk 20, bio 1702, layers 5*2048, species 3*680+6*384,
     * then member records.  Verified against the parsed file
     * below rather than trusted blindly. */
    sl_string_init(&err);
    if (!load_named(disc, "BREMSBIZ", &w)) return;
    World_run_ticks(&w, 100);
    sl_bytes_init(&saved);
    CHECK(World_save_lif(&w, &saved, NULL, &err), "corrupt base save");
    {
        LifFile lf;
        LifFile_init(&lf);
        CHECK(parse_lif_file(&saved, &lf, &err), "corrupt base parse");
        CHECK(lf.rows == 32 && lf.cols == 64 &&
                  lf.plant_records.size == 3 &&
                  lf.animal_records.size == 6,
              "corrupt base shape changed; offsets stale");
        plant_mem = 128 + 20 + 1702 + 5 * 2048 + 3 * 680 + 6 * 384;
        animal_mem = plant_mem + (size_t)lf.plant_member_bytes;
        LifFile_free(&lf);
    }
    World_free(&w);
    buf = (uint8_t *)malloc(saved.size + 1000);

    /* Truncations: everything before the final padding byte must
     * fail; the last byte is MacBinary padding. */
    {
        static const size_t fixed[] = {0, 1, 10, 127, 128, 129, 147,
                                       148, 500, 1000, 1849, 1850,
                                       2000};
        for (i = 0; i < sizeof fixed / sizeof fixed[0]; ++i) {
            char tag[64];
            snprintf(tag, sizeof tag, "truncate %zu", fixed[i]);
            try_corrupt(saved.data, fixed[i], true, tag);
        }
        try_corrupt(saved.data, saved.size / 2, true, "truncate half");
        try_corrupt(saved.data, saved.size - 129, true,
                    "truncate size-129");
        try_corrupt(saved.data, saved.size - 1, false,
                    "truncate padding byte");
        if (long_mode) {
            size_t off;
            for (off = 0; off + 128 < saved.size; off += 997) {
                char tag[64];
                snprintf(tag, sizeof tag, "truncate sweep %zu", off);
                try_corrupt(saved.data, off, true, tag);
            }
        }
    }
    /* Structural stomps must fail cleanly. */
    {
        struct { const char *tag; size_t off; uint8_t v[4]; size_t n; }
        stomps[] = {
            {"chunk tag", 128, {'X', 0, 0, 0}, 1},
            {"creator", 69, {'X', 'X', 0, 0}, 2},
            {"data fork len huge", 83, {0xff, 0xff, 0xff, 0xff}, 4},
            {"flags=00", 148 + 0x584, {0, 0, 0, 0}, 1},
            {"layer_bytes=ffff", 148 + 0x586, {0xff, 0xff, 0xff, 0xff}, 4},
            {"rows=ffff", 148 + 0x58a, {0xff, 0xff, 0, 0}, 2},
            {"rows=0000", 148 + 0x58a, {0, 0, 0, 0}, 2},
            {"cols=0001", 148 + 0x58c, {0, 1, 0, 0}, 2},
            {"plant species=33", 148 + 0x58e, {0, 33, 0, 0}, 2},
            {"animal species=255", 148 + 0x590, {0, 255, 0, 0}, 2},
            {"plant members total=-1", 148 + 0x592,
             {0xff, 0xff, 0xff, 0xff}, 4},
            {"plant per-species[0]=INT32_MAX", 148 + 0x5a2,
             {0x7f, 0xff, 0xff, 0xff}, 4},
            {"plant member species=255", 0, {0, 255, 0, 0}, 2},
            {"plant member species=10>count", 0, {0, 10, 0, 0}, 2},
            {"plant member x=ffff", 4, {0xff, 0xff, 0, 0}, 2},
            {"plant member y=ffff", 6, {0xff, 0xff, 0, 0}, 2},
        };
        size_t k;
        for (k = 0; k < sizeof stomps / sizeof stomps[0]; ++k) {
            size_t off = stomps[k].off;
            if (off < 8) off += plant_mem;  /* member-relative */
            memcpy(buf, saved.data, saved.size);
            memcpy(buf + off, stomps[k].v, stomps[k].n);
            try_corrupt(buf, saved.size, true, stomps[k].tag);
        }
        /* Animal member stomps. */
        memcpy(buf, saved.data, saved.size);
        buf[animal_mem] = 0; buf[animal_mem + 1] = 31;
        try_corrupt(buf, saved.size, true,
                    "animal member species=31>count");
        memcpy(buf, saved.data, saved.size);
        buf[animal_mem + 4] = 0xff; buf[animal_mem + 5] = 0xff;
        try_corrupt(buf, saved.size, true, "animal member x=ffff");
        memcpy(buf, saved.data, saved.size);
        buf[animal_mem + 7] = 0xff;
        try_corrupt(buf, saved.size, true, "animal member y=255");
    }
    /* Undetectable payload corruption: load-or-error, never crash. */
    memcpy(buf, saved.data, saved.size);
    buf[148] ^= 0xff;  /* rng seed byte: a different valid world */
    try_corrupt(buf, saved.size, false, "flip rng seed byte");
    memcpy(buf, saved.data, saved.size);
    memset(buf + saved.size, 0xaa, 1000);
    try_corrupt(buf, saved.size + 1000, false, "append garbage");
    if (long_mode) {
        size_t off;
        int loads = 0, fails = 0;
        for (off = 0; off < saved.size; off += 613) {
            char tag[64];
            memcpy(buf, saved.data, saved.size);
            buf[off] ^= 0xff;
            snprintf(tag, sizeof tag, "bitflip @%zu", off);
            if (try_corrupt(buf, saved.size, false, tag)) ++loads;
            else ++fails;
        }
        printf("bitflip sweep step 613: %d loaded safely, %d rejected\n",
               loads, fails);
    }
    free(buf);
    sl_bytes_free(&saved);
    sl_string_free(&err);
}

int main(int argc, char **argv) {
    static const char *const kWorlds[] = {"BREMSBIZ", "ECONOMIC",
                                          "SALMONRU", "SIMCITYE",
                                          "SIMOFFIC", "SOCIALLE"};
    const char *disc = argc > 1 ? argv[1] : NULL;
    bool long_mode = getenv("SIMLIFE_SAVELOAD_LONG") != NULL;
    size_t i;
    if (!disc) {
        printf("no disc dir; saveload hunt skipped "
               "(synthetic coverage is in save_test)\n");
        return 0;
    }
    for (i = 0; i < 6; ++i) {
        bool social = strcmp(kWorlds[i], "SOCIALLE") == 0;
        if (!long_mode) {
            run_case(disc, kWorlds[i], "short", social ? 128 : 200,
                     social ? 128 : 200, EDIT_NONE);
            continue;
        }
        /* Seeded-random save points (fixed LCG, reproducible). */
        {
            uint32_t rng = 0x5eed1234u + (uint32_t)i * 7919u;
            int k;
            for (k = 0; k < 3; ++k) {
                char tag[64];
                long n;
                rng = rng * 1664525u + 1013904223u;
                n = 1 + (long)((rng >> 8) % (social ? 512u : 5000u));
                snprintf(tag, sizeof tag, "random%d", k);
                run_case(disc, kWorlds[i], tag, n, social ? 256 : 1000,
                         EDIT_NONE);
            }
        }
        run_case(disc, kWorlds[i], "mid-day", 37, social ? 256 : 1000,
                 EDIT_NONE);
        {
            long boundary = ticks_to_year_boundary(disc, kWorlds[i]);
            CHECK(boundary > 1, "%s year boundary found (%ld)",
                  kWorlds[i], boundary);
            if (boundary > 1) {
                run_case(disc, kWorlds[i], "year-boundary-1",
                         boundary - 1, social ? 256 : 1000, EDIT_NONE);
                run_case(disc, kWorlds[i], "year-boundary", boundary,
                         social ? 256 : 1000, EDIT_NONE);
            }
        }
        run_case(disc, kWorlds[i], "long-run", social ? 2000 : 20000,
                 social ? 256 : 2000, EDIT_NONE);
    }
    /* Edited worlds. */
    run_case(disc, "BREMSBIZ", "terrain-edit", 500, 1000, EDIT_TERRAIN);
    run_case(disc, "BREMSBIZ", "plantcell-gate", 500, 1000,
             EDIT_PLANTCELL_GATE);
    run_case(disc, "BREMSBIZ", "species-init+scramble", 500, 1000,
             EDIT_SPECIES);
    run_case(disc, "BREMSBIZ", "free+scramble", 500, 1000,
             EDIT_SCRAMBLE);
    run_case(disc, "BREMSBIZ", "autospeciate-on", 3000, 1000,
             EDIT_AUTOSPECIATE);
    run_case(disc, "BREMSBIZ", "poacher-in-progress", 500, 1000,
             EDIT_POACHER);
    if (long_mode) {
        run_case(disc, "SIMOFFIC", "terrain-edit", 500, 1000,
                 EDIT_TERRAIN);
        run_case(disc, "SALMONRU", "species-init+scramble", 500, 1000,
                 EDIT_SPECIES);
        run_case(disc, "ECONOMIC", "autospeciate-on", 3000, 1000,
                 EDIT_AUTOSPECIATE);
    }
    corrupt_suite(disc, long_mode);
    printf("session19_saveload: %d cases, %d corrupt cases, "
           "%d checks, %d failures\n",
           g_cases, g_corrupt_cases, g_checks, g_failures);
    return g_failures ? 1 : 0;
}
