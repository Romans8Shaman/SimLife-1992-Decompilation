// See world.h and notes/world_loading.md (evidence vs hypothesis).
#include "world.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

#include "daily.h"
#include "genome.h"  // genome_store_icon_common_color (sweep 2)
#include "engine.h"
#include "engine_loops.h"
#include "sim_init.h"
#include "sim_one.h"  // get_the_real_weight (soil/climate)
#include "sim_two.h"  // change_season (_ChangeSeason 3:0x2338)

/* ---- lifecycle ---- */
void WingalfSummary_init(WingalfSummary *self) {
    memset(self, 0, sizeof *self);
}
void WingalfSummary_free(WingalfSummary *self) {
    WingalfSummary_init(self);
}
void WorldSummary_init(WorldSummary *self) {
    memset(self, 0, sizeof *self);
    sl_string_init(&self->world_name);
    sl_string_init(&self->source_path);
}
void WorldSummary_free(WorldSummary *self) {
    sl_string_free(&self->world_name);
    sl_string_free(&self->source_path);
    WorldSummary_init(self);
}
void WorldSummary_copy(WorldSummary *dst, const WorldSummary *src) {
    WorldSummary tmp;
    WorldSummary_init(&tmp);
    tmp = *src;
    sl_string_init(&tmp.world_name);
    sl_string_assign_n(&tmp.world_name, sl_string_cstr(&src->world_name),
                       src->world_name.size);
    sl_string_init(&tmp.source_path);
    sl_string_assign_n(&tmp.source_path, sl_string_cstr(&src->source_path),
                       src->source_path.size);
    WorldSummary_free(dst);
    *dst = tmp;
}
void LoadOptions_init(LoadOptions *self) {
    memset(self, 0, sizeof *self);
    self->load_wingalf = true;
}
void LoadOptions_free(LoadOptions *self) { LoadOptions_init(self); }

static void species_vec_clear_free(SpeciesRecordVec *v) {
    size_t i;
    for (i = 0; i < v->size; ++i) SpeciesRecord_free(&v->data[i]);
    free(v->data);
    SL_VEC_INIT(*v);
}
static void member_vec_clear_free(MemberRecordVec *v) {
    size_t i;
    for (i = 0; i < v->size; ++i) MemberRecord_free(&v->data[i]);
    free(v->data);
    SL_VEC_INIT(*v);
}
static void species_vec_copy(SpeciesRecordVec *dst,
                             const SpeciesRecordVec *src) {
    size_t i;
    species_vec_clear_free(dst);
    SL_VEC_RESERVE(*dst, src->size);
    for (i = 0; i < src->size; ++i) {
        SpeciesRecord tmp;
        SpeciesRecord_init(&tmp);
        SpeciesRecord_copy(&tmp, &src->data[i]);
        SL_VEC_PUSH(*dst, tmp);
    }
}
static void member_vec_copy(MemberRecordVec *dst,
                            const MemberRecordVec *src) {
    size_t i;
    member_vec_clear_free(dst);
    SL_VEC_RESERVE(*dst, src->size);
    for (i = 0; i < src->size; ++i) {
        MemberRecord tmp;
        MemberRecord_init(&tmp);
        MemberRecord_copy(&tmp, &src->data[i]);
        SL_VEC_PUSH(*dst, tmp);
    }
}

void World_init(World *self) {
    int i;
    memset(self, 0, sizeof *self);
    SimState_init(&self->state);
    SimRng_init(&self->rng);
    for (i = 0; i < kLayerCount; ++i) sl_bytes_init(&self->layers[i]);
    sl_string_init(&self->world_name);
    sl_string_init(&self->source_path);
    sl_bytes_init(&self->bio_raw);
    BioGameState_init(&self->bio);
    LifFile_init(&self->lif_base);
    WingalfSummary_init(&self->wingalf.value);
    WeatherFactors_init(&self->weather);
    EngineLoopState_init(&self->loop_state);
    sl_bytes_init(&self->leaf_proto_inner);
    sl_bytes_init(&self->zoo_proto_inner);
    sl_bytes_init(&self->plant_member_model);
    sl_bytes_init(&self->animal_member_model);
    sl_bytes_init(&self->animal_inner_model);
    sl_bytes_init(&self->plant_pollen);
    sl_bytes_init(&self->animal_pollen);
    sl_bytes_init(&self->animal_fathers);
    sl_bytes_init(&self->species_tile_bank);
    DailyPresentationLog_init(&self->presentation);
    self->last_animal_start_species = -1;
}
void World_free(World *self) {
    int i;
    for (i = 0; i < kLayerCount; ++i) sl_bytes_free(&self->layers[i]);
    species_vec_clear_free(&self->plant_records);
    species_vec_clear_free(&self->animal_records);
    member_vec_clear_free(&self->plant_members);
    member_vec_clear_free(&self->animal_members);
    sl_string_free(&self->world_name);
    sl_string_free(&self->source_path);
    sl_bytes_free(&self->bio_raw);
    LifFile_free(&self->lif_base);
    SL_VEC_FREE(self->leaf_protos);
    SL_VEC_FREE(self->zoo_protos);
    sl_bytes_free(&self->leaf_proto_inner);
    sl_bytes_free(&self->zoo_proto_inner);
    sl_bytes_free(&self->plant_member_model);
    sl_bytes_free(&self->animal_member_model);
    sl_bytes_free(&self->animal_inner_model);
    SL_VEC_FREE(self->plant_member_species);
    SL_VEC_FREE(self->plant_member_cell);
    SL_VEC_FREE(self->animal_member_species);
    sl_bytes_free(&self->plant_pollen);
    sl_bytes_free(&self->animal_pollen);
    sl_bytes_free(&self->animal_fathers);
    SL_VEC_FREE(self->plant_has_pollen);
    SL_VEC_FREE(self->animal_has_pollen);
    SL_VEC_FREE(self->animal_has_fathers);
    SL_VEC_FREE(self->animal_cell_index);
    CensusBufferRegistry_free(&self->census_buffers);
    sl_bytes_free(&self->species_tile_bank);
    /* data_log_file is borrowed: never closed here; the
     * World_init below clears the pointer. */
    /* state/rng/bio/weather/loop_state/wingalf are plain structs
     * with init only in the converted headers; re-init below. */
    World_init(self);
}
void World_copy(World *dst, const World *src) {
    World tmp;
    int i;
    World_init(&tmp);
    tmp = *src;
    for (i = 0; i < kLayerCount; ++i) {
        sl_bytes_init(&tmp.layers[i]);
        sl_bytes_assign(&tmp.layers[i], &src->layers[i]);
    }
    SL_VEC_INIT(tmp.plant_records);
    species_vec_copy(&tmp.plant_records, &src->plant_records);
    SL_VEC_INIT(tmp.animal_records);
    species_vec_copy(&tmp.animal_records, &src->animal_records);
    SL_VEC_INIT(tmp.plant_members);
    member_vec_copy(&tmp.plant_members, &src->plant_members);
    SL_VEC_INIT(tmp.animal_members);
    member_vec_copy(&tmp.animal_members, &src->animal_members);
    sl_string_init(&tmp.world_name);
    sl_string_assign_n(&tmp.world_name, sl_string_cstr(&src->world_name),
                       src->world_name.size);
    sl_string_init(&tmp.source_path);
    sl_string_assign_n(&tmp.source_path, sl_string_cstr(&src->source_path),
                       src->source_path.size);
    sl_bytes_init(&tmp.bio_raw);
    sl_bytes_assign(&tmp.bio_raw, &src->bio_raw);
    LifFile_init(&tmp.lif_base);
    LifFile_copy(&tmp.lif_base, &src->lif_base);
    SL_VEC_INIT(tmp.leaf_protos);
    SL_VEC_ASSIGN(tmp.leaf_protos, src->leaf_protos);
    SL_VEC_INIT(tmp.zoo_protos);
    SL_VEC_ASSIGN(tmp.zoo_protos, src->zoo_protos);
    sl_bytes_init(&tmp.leaf_proto_inner);
    sl_bytes_assign(&tmp.leaf_proto_inner, &src->leaf_proto_inner);
    sl_bytes_init(&tmp.zoo_proto_inner);
    sl_bytes_assign(&tmp.zoo_proto_inner, &src->zoo_proto_inner);
    sl_bytes_init(&tmp.plant_member_model);
    sl_bytes_assign(&tmp.plant_member_model, &src->plant_member_model);
    sl_bytes_init(&tmp.animal_member_model);
    sl_bytes_assign(&tmp.animal_member_model, &src->animal_member_model);
    sl_bytes_init(&tmp.animal_inner_model);
    sl_bytes_assign(&tmp.animal_inner_model, &src->animal_inner_model);
    SL_VEC_INIT(tmp.plant_member_species);
    SL_VEC_ASSIGN(tmp.plant_member_species, src->plant_member_species);
    SL_VEC_INIT(tmp.plant_member_cell);
    SL_VEC_ASSIGN(tmp.plant_member_cell, src->plant_member_cell);
    SL_VEC_INIT(tmp.animal_member_species);
    SL_VEC_ASSIGN(tmp.animal_member_species, src->animal_member_species);
    sl_bytes_init(&tmp.plant_pollen);
    sl_bytes_assign(&tmp.plant_pollen, &src->plant_pollen);
    sl_bytes_init(&tmp.animal_pollen);
    sl_bytes_assign(&tmp.animal_pollen, &src->animal_pollen);
    sl_bytes_init(&tmp.animal_fathers);
    sl_bytes_assign(&tmp.animal_fathers, &src->animal_fathers);
    SL_VEC_INIT(tmp.plant_has_pollen);
    SL_VEC_ASSIGN(tmp.plant_has_pollen, src->plant_has_pollen);
    SL_VEC_INIT(tmp.animal_has_pollen);
    SL_VEC_ASSIGN(tmp.animal_has_pollen, src->animal_has_pollen);
    SL_VEC_INIT(tmp.animal_has_fathers);
    SL_VEC_ASSIGN(tmp.animal_has_fathers, src->animal_has_fathers);
    SL_VEC_INIT(tmp.animal_cell_index);
    SL_VEC_ASSIGN(tmp.animal_cell_index, src->animal_cell_index);
    sl_bytes_init(&tmp.species_tile_bank);
    sl_bytes_assign(&tmp.species_tile_bank, &src->species_tile_bank);
    /* presentation/counters/diversity/evaluation/data-log fields
     * are plain values (data_log_file borrowed, shared) and rode
     * along in tmp = *src above. */
    CensusBufferRegistry_init(&tmp.census_buffers);
    for (i = 0; i < 32; ++i) {
        if (src->census_buffers.zoo[i]) {
            tmp.census_buffers.zoo[i] =
                (CensusStatsBuffer *)sl_calloc(
                    1, sizeof(CensusStatsBuffer));
            *tmp.census_buffers.zoo[i] = *src->census_buffers.zoo[i];
            tmp.census_buffers.zoo_proto[i] =
                i < (int)tmp.zoo_protos.size
                    ? tmp.zoo_protos.data[i].bytes : NULL;
        }
        if (src->census_buffers.leaf[i]) {
            tmp.census_buffers.leaf[i] =
                (CensusStatsBuffer *)sl_calloc(
                    1, sizeof(CensusStatsBuffer));
            *tmp.census_buffers.leaf[i] =
                *src->census_buffers.leaf[i];
            tmp.census_buffers.leaf_proto[i] =
                i < (int)tmp.leaf_protos.size
                    ? tmp.leaf_protos.data[i].bytes : NULL;
        }
    }
    World_free(dst);
    *dst = tmp;
}
void World_move(World *dst, World *src) {
    World_free(dst);
    *dst = *src;
    World_init(src);
}
SlBytes *World_layer(World *self, Layer l) {
    return &self->layers[(size_t)l];
}
const SlBytes *World_layer_const(const World *self, Layer l) {
    return &self->layers[(size_t)l];
}
int32_t World_num_cells(const World *self) {
    const int64_t n = (int64_t)self->rows * self->cols;
    return n > 2147483647LL ? 2147483647 : (int32_t)n;
}

/* ---- small helpers ---- */
static bool fail(SlString *error, const char *msg) {
    if (error) sl_string_assign(error, msg);
    return false;
}
static bool fail_cat(SlString *error, const char *a, const char *b,
                     const char *c) {
    if (error) {
        sl_string_assign(error, a);
        if (b) sl_string_append(error, b);
        if (c) sl_string_append(error, c);
    }
    return false;
}
static void bytes_assign_fill(SlBytes *b, size_t n, uint8_t v) {
    sl_bytes_clear(b);
    sl_bytes_resize(b, n);
    if (n) memset(b->data, v, n);
}

static bool path_is_regular_file(const char *path);
static bool read_file_bytes(const char *path, SlBytes *out,
                            SlString *error) {
    /* Hunt 5: shipped data is regular files only (a directory
     * or special file must not become a giant resize);
     * sl_read_file caps the read and routes virtual disc-image
     * paths (sliso:) to the ISO9660 reader. */
    if (!path_is_regular_file(path))
        return fail_cat(error, "not a regular file: ", path, NULL);
    if (!sl_read_file(path, out))
        return fail_cat(error, "cannot read file: ", path, NULL);
    return true;
}

static uint16_t le16(const uint8_t *p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}
static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint16_t be16_at(const SlBytes *raw, size_t off) {
    if (off + 1 >= raw->size) return 0;
    return (uint16_t)((raw->data[off] << 8) | raw->data[off + 1]);
}
static uint8_t byte_at(const SlBytes *raw, size_t off) {
    return off < raw->size ? raw->data[off] : 0;
}
static void put_word(uint8_t *p, size_t off, uint16_t v) {
    p[off] = (uint8_t)v;
    p[off + 1] = (uint8_t)(v >> 8);
}
static void put_dword(uint8_t *p, size_t off, uint32_t v) {
    put_word(p, off, (uint16_t)v);
    put_word(p, off + 2, (uint16_t)(v >> 16));
}
static long world_animal_index(const World *w, const uint8_t *member) {
    const uint8_t *base = w->animal_member_model.data;
    if (!member || w->animal_member_model.size == 0 || member < base ||
        member >= base + w->animal_member_model.size)
        return -1;
    return (long)((size_t)(member - base) / 0x26u);
}
static long world_plant_index(const World *w, const uint8_t *member) {
    const uint8_t *base = w->plant_member_model.data;
    if (!member || w->plant_member_model.size == 0 || member < base ||
        member >= base + w->plant_member_model.size)
        return -1;
    return (long)((size_t)(member - base) / 0x26u);
}
static void noop_void(void *ctx) { (void)ctx; }
static void noop_member(void *ctx, uint8_t *m) { (void)ctx; (void)m; }
static void noop_frame_dirty(void *ctx, int32_t col, int32_t row) {
    (void)ctx; (void)col; (void)row;
}
/* Session 13 presentation adoption: engine song/SFX/dialog
 * hooks record into World.presentation in the daily code
 * spaces (song index+1, SFX id-10006 -- birth -5, kill -4,
 * plague-spread 0) for main's consumer; no sim/RNG effect.
 * ctx is the World.  Hilite-death dialog has no code in the
 * hook signature: last_disaster_dialog -2 sentinel. */
static void pres_engine_begin_song(void *ctx, int16_t song_index,
                                   int16_t volume) {
    World *w = (World *)ctx;
    (void)volume; /* dead arg in the original */
    if (!w) return;
    w->presentation.songs_begun++;
    w->presentation.last_song = (int16_t)(song_index + 1);
}
static void pres_engine_play_sound(void *ctx, LoopSound sound) {
    World *w = (World *)ctx;
    if (!w) return;
    w->presentation.sounds_played++;
    w->presentation.last_sound = (int16_t)((int)sound - 10006);
}
static void pres_engine_dialog(void *ctx) {
    World *w = (World *)ctx;
    if (!w) return;
    w->presentation.disaster_dialogs++;
    w->presentation.last_disaster_dialog = -2;
}
static void pres_engine_service_song(void *ctx) {
    World *w = (World *)ctx;
    if (w) w->presentation.service_songs++;
}
static void noop_dump(void *ctx, uint8_t *species, uint8_t *member) {
    (void)ctx; (void)species; (void)member;
}

// SIMINIT order (evidence in notes/world_loading.md):
//   1. zeroed SimState (seg-14 BSS semantics),
//   2. _InitGlobals (which internally runs the table builders,
//      _InitSomeCommonStuff, inlined _InitSim/laws-of-physics,
//      _SetDifficulty, _MakePhysicsConsistent with no seasonal hooks),
//   3. deterministic re-seed (the original seeds from time in
//      _InitGlobals, then _gLoadGameFile re-seeds from the .LIF),
//   4. overlay grid/species/population counts from the loaded data,
//   5. _MakePhysicsConsistent again, now with gNumCells set and the
//      seasonal hooks wired to the lifted helpers (step 2 ran with
//      gNumCells == 0 and no hooks, so derived maxima/factors were 0).
// The BioGameRec physics/time fields are NOT decoded yet
// (_gCvtBioGameRecToGameState is not lifted), so step 4 does not
// restore saved physics exponents, day, or season: SIMINIT defaults
// stand.  That is the main fidelity gap of this backbone.
// --- Engine model construction (session 5) ---------------------------
// Member file-record decoding verified against _gLoadOnePlant /
// _gLoadOneAnimal and validated on all six shipped worlds (every
// plant/animal member matches its cell-layer presence and species at
// the decoded x/y).  Animal y is file byte +7 (the low byte of the
// byte-swapped BE u16 at +6), correcting the earlier record_layouts
// wording; see notes/engine_wiring.md.

// Common member body: file +4..+27 -> member words, +28..37 gene
// head -> member +0x1c.  Returns the alive/stage byte.
static uint8_t decode_member_common(const MemberRecord *m,
                                    uint8_t *member) {
    int i;
    put_word(member, 0x0a, be16_at(&m->raw, 14));
    put_word(member, 0x0c, be16_at(&m->raw, 16));
    put_word(member, 0x0e, be16_at(&m->raw, 18));
    put_word(member, 0x10, be16_at(&m->raw, 20));
    put_word(member, 0x12, be16_at(&m->raw, 22));
    put_word(member, 0x14, be16_at(&m->raw, 24));
    put_word(member, 0x16, be16_at(&m->raw, 26));
    put_dword(member, 4,
              ((uint32_t)be16_at(&m->raw, 8) << 16) |
                  be16_at(&m->raw, 10));
    member[8] = byte_at(&m->raw, 12);
    member[9] = byte_at(&m->raw, 13);
    for (i = 0; i < 10; ++i)
        member[0x1c + i] = byte_at(&m->raw, 28 + (size_t)i);
    return member[8];
}

static void build_proto(const SpeciesRecord *rec, size_t index,
                        Proto1012 *proto, uint8_t color_flag) {
    uint8_t *p = proto->bytes;
    size_t name_len, i;
    memset(p, 0, 1012);
    for (i = 0; i < 10; ++i) p[0x44 + i] = byte_at(&rec->raw, i);
    p[0x3f3] = byte_at(&rec->raw, 9);
    // Pascal name at +10 -> C string at proto+0x0c.
    name_len = byte_at(&rec->raw, 10);
    if (name_len > 15) name_len = 15;  /* 7:0x202c: no 14 cap */
    for (i = 0; i < name_len; ++i)
        p[0x0c + i] = byte_at(&rec->raw, 11 + i);
    put_word(p, 0x146, be16_at(&rec->raw, 26));
    put_word(p, 0x3e6, be16_at(&rec->raw, 28));
    put_word(p, 0x3e4, be16_at(&rec->raw, 30));
    // Derived bytes (notes/record_layouts.md): record +32..39 do
    // NOT map linearly; +33 (127) is the GA threshold at +0x3ec and
    // +35 (mode 31) the genome-distance threshold at +0x3ed.
    p[0x3e9] = byte_at(&rec->raw, 32);
    p[0x3ec] = byte_at(&rec->raw, 33);
    /* Colour bytes: _gCopySpeciesFileRec2Species (7:0x20d2)
     * remaps record +34/+36 through the seg14:0x200 table when
     * the MacBinary colour flag (header +74, copied to a global
     * by the loader) is 0, copies verbatim otherwise.  The port
     * copied verbatim unconditionally until session 11, so each
     * save (which applies the inverse-ish seg14:0x1f0 save table
     * in update_species_record_from_proto) shifted species
     * colours one step per save->reload cycle.  Table bytes read
     * from seg14 initial data (notes/record_layouts.md,
     * session10_tiles.md); save[load[x]] == x except x=4 -> 0
     * and x=14 -> 13 (lossy duplicates in both tables, original
     * behaviour).  Note session10_tiles.md associates record
     * colours with _convertColorTable 14:0x302 (index 0 = 15);
     * the 7:0x2103 disassembly reads offset 0x200, whose index 0
     * is 13, and 13 is what makes the pair near-inverse. */
    if (color_flag == 0) {
        static const uint8_t kLoadPalette[16] = {
            13, 11, 9, 1, 13, 5, 4, 12, 10, 2, 3, 6, 8, 7, 7, 0};
        uint8_t pair = byte_at(&rec->raw, 36);
        p[0x3ea] = kLoadPalette[byte_at(&rec->raw, 34) & 0x0f];
        p[0x3eb] = (uint8_t)(
            (kLoadPalette[(pair >> 4) & 0x0f] << 4) |
            kLoadPalette[pair & 0x0f]);
    } else {
        p[0x3ea] = byte_at(&rec->raw, 34);
        p[0x3eb] = byte_at(&rec->raw, 36);
    }
    p[0x3ed] = byte_at(&rec->raw, 35);
    p[0x3f0] = byte_at(&rec->raw, 37);
    p[0x3f1] = byte_at(&rec->raw, 38);
    p[0x3f2] = byte_at(&rec->raw, 39);
    p[0x3e8] = (uint8_t)index;
}

static void note_member(I32Vec *slots, I32Vec *next_id, size_t sp,
                        const uint8_t *member) {
    (void)member;
    if (sp >= slots->size) return;
    slots->data[sp] += 1;
    /* Sweep 2 (trajectory-changing): loaded next-ID is the
     * loaded member count, not max-ID+1.  _gCopySpeciesFileRec
     * 2Species zeroes proto+0x1c (7:0x206b), then _gLoadOnePlant
     * (7:0x4d82) / _gLoadOneAnimal (7:0x50b3) increment it once
     * per loaded member (wrap 0xffffffff -> 1, unreachable from
     * a count).  Member IDs in the file are preserved as-is, so
     * the first post-load birth can duplicate an existing ID --
     * original behaviour, preserved.  ID is not used for
     * identity anywhere in the port (hash/save/dump only), so
     * no uniqueness invariant is load-bearing. */
    next_id->data[sp] = slots->data[sp];
}

/* Stable merge sort of animal order by species_index (was
 * std::stable_sort with a capturing comparator). */
static void stable_sort_order(size_t *order, size_t *tmp, size_t lo,
                              size_t hi, const MemberRecordVec *members) {
    size_t mid, i, j, k;
    if (hi - lo < 2) return;
    mid = lo + (hi - lo) / 2;
    stable_sort_order(order, tmp, lo, mid, members);
    stable_sort_order(order, tmp, mid, hi, members);
    i = lo; j = mid; k = lo;
    while (i < mid && j < hi) {
        if (members->data[order[j]].species_index <
            members->data[order[i]].species_index)
            tmp[k++] = order[j++];
        else
            tmp[k++] = order[i++];
    }
    while (i < mid) tmp[k++] = order[i++];
    while (j < hi) tmp[k++] = order[j++];
    for (i = lo; i < hi; ++i) order[i] = tmp[i];
}

static void build_engine_model(World *w) {
    const size_t np = w->plant_members.size;
    const size_t na = w->animal_members.size;
    I32Vec plant_slots, plant_next_id, animal_slots, animal_next_id;
    size_t i, slot;
    int g;
    SL_VEC_RESIZE(w->leaf_protos, w->plant_records.size);
    SL_VEC_RESIZE(w->zoo_protos, w->animal_records.size);
    /* No .LIF base (synthetic world): no Mac file, so no remap. */
    const uint8_t color_flag =
        w->has_lif_base ? w->lif_base.header.color_flag : 1;
    for (i = 0; i < w->plant_records.size; ++i)
        build_proto(&w->plant_records.data[i], i,
                    &w->leaf_protos.data[i], color_flag);
    for (i = 0; i < w->animal_records.size; ++i)
        build_proto(&w->animal_records.data[i], i,
                    &w->zoo_protos.data[i], color_flag);

    bytes_assign_fill(&w->leaf_proto_inner, w->plant_records.size * 58, 0);
    bytes_assign_fill(&w->zoo_proto_inner, w->animal_records.size * 58, 0);
    for (i = 0; i < w->animal_records.size; ++i)
        for (g = 0; g < 24; ++g)
            w->zoo_proto_inner.data[i * 58 + 0x1e + (size_t)g] =
                byte_at(&w->animal_records.data[i].raw, 40 + (size_t)g);
    // Proto capacity (+0) and next-ID counter (+0x1c) are not in
    // the file records; capacity = slot count per species,
    // next-ID = loaded member count (sweep 2, see note_member).
    SL_VEC_INIT(plant_slots);
    SL_VEC_RESIZE(plant_slots, w->plant_records.size);
    SL_VEC_INIT(plant_next_id);
    SL_VEC_RESIZE(plant_next_id, w->plant_records.size);
    /* next-ID starts 0 (7:0x206b); note_member counts up. */
    SL_VEC_INIT(animal_slots);
    SL_VEC_RESIZE(animal_slots, w->animal_records.size);
    SL_VEC_INIT(animal_next_id);
    SL_VEC_RESIZE(animal_next_id, w->animal_records.size);
    

    bytes_assign_fill(&w->plant_member_model, np * 0x26, 0);
    SL_VEC_RESIZE(w->plant_member_species, np);
    SL_VEC_RESIZE(w->plant_member_cell, np);
    bytes_assign_fill(&w->plant_pollen, np * 10, 0);
    SL_VEC_CLEAR(w->plant_has_pollen);
    SL_VEC_RESIZE(w->plant_has_pollen, np);
    for (i = 0; i < np; ++i) {
        const MemberRecord *m = &w->plant_members.data[i];
        uint8_t *member = w->plant_member_model.data + i * 0x26;
        uint8_t alive = decode_member_common(m, member);
        int32_t x = be16_at(&m->raw, 4);
        int32_t y = be16_at(&m->raw, 6);
        note_member(&plant_slots, &plant_next_id, m->species_index, member);
        w->plant_member_species.data[i] = m->species_index;
        w->plant_member_cell.data[i] = y * w->cols + x;
        if ((m->flags & 1) && m->pollen_offset + 10 <= m->raw.size) {
            memcpy(w->plant_pollen.data + i * 10,
                   m->raw.data + m->pollen_offset, 10);
            w->plant_has_pollen.data[i] = 1;
            put_dword(member, 0x18, 1);  // pollen marker
        }
        if (m->species_index < w->leaf_protos.size) {
            uint8_t *proto = w->leaf_protos.data[m->species_index].bytes;
            put_dword(proto, 4, species_population(proto) + 1);
            if (alive & 0x10) {
                uint32_t seeds = (uint32_t)proto[8] |
                                 ((uint32_t)proto[9] << 8) |
                                 ((uint32_t)proto[10] << 16) |
                                 ((uint32_t)proto[11] << 24);
                put_dword(proto, 8, seeds + 1);
            }
        }
    }

    // Animals grouped by species, stable within species (one
    // MemberListNode per species in the original load).
    {
        size_t *order = (size_t *)sl_malloc(na * sizeof *order);
        size_t *tmp = (size_t *)sl_malloc(na * sizeof *tmp);
        for (i = 0; i < na; ++i) order[i] = i;
        stable_sort_order(order, tmp, 0, na, &w->animal_members);
        free(tmp);
        bytes_assign_fill(&w->animal_member_model, na * 0x26, 0);
        bytes_assign_fill(&w->animal_inner_model, na * 58, 0);
        SL_VEC_RESIZE(w->animal_member_species, na);
        bytes_assign_fill(&w->animal_pollen, na * 10, 0);
        bytes_assign_fill(&w->animal_fathers, na * 34, 0);
        SL_VEC_CLEAR(w->animal_has_pollen);
        SL_VEC_RESIZE(w->animal_has_pollen, na);
        SL_VEC_CLEAR(w->animal_has_fathers);
        SL_VEC_RESIZE(w->animal_has_fathers, na);
        for (slot = 0; slot < na; ++slot) {
            const MemberRecord *m = &w->animal_members.data[order[slot]];
            uint8_t *member = w->animal_member_model.data + slot * 0x26;
            uint8_t *inner = w->animal_inner_model.data + slot * 58;
            decode_member_common(m, member);
            put_dword(member, 0, 1);  // inner-record marker
            put_word(inner, 0, be16_at(&m->raw, 4));   // x
            inner[2] = byte_at(&m->raw, 7);            // y (verified)
            inner[3] = byte_at(&m->raw, 3);
            for (g = 0; g < 24; ++g)
                inner[0x1e + g] = byte_at(&m->raw, 38 + (size_t)g);
            for (g = 0; g < 11; ++g)
                put_word(inner, 4 + 2 * (size_t)g,
                         be16_at(&m->raw, 62 + 2 * (size_t)g));
            // inner+0x16 is one i32 (_ComputeGestGrowEnergy store), so
            // in the file it is a BE i32 at +80, not two BE words:
            // word-decoding swaps its halves (adult cost 646 became
            // 646<<16, aborting every gestation).  Re-decode as i32.
            put_dword(inner, 0x16,
                      ((uint32_t)be16_at(&m->raw, 80) << 16) |
                          be16_at(&m->raw, 82));
            inner[0x36] = byte_at(&m->raw, 84);
            inner[0x37] = byte_at(&m->raw, 85);
            inner[0x38] = byte_at(&m->raw, 86);
            inner[0x39] = byte_at(&m->raw, 87);
            note_member(&animal_slots, &animal_next_id, m->species_index,
                        member);
            w->animal_member_species.data[slot] = m->species_index;
            if ((m->flags & 2) && m->fathers_offset + 34 <= m->raw.size) {
                memcpy(w->animal_fathers.data + slot * 34,
                       m->raw.data + m->fathers_offset, 34);
                w->animal_has_fathers.data[slot] = 1;
                put_dword(inner, 0x1a, 1);  // fathers marker
            }
            if ((m->flags & 1) && m->pollen_offset + 10 <= m->raw.size) {
                memcpy(w->animal_pollen.data + slot * 10,
                       m->raw.data + m->pollen_offset, 10);
                w->animal_has_pollen.data[slot] = 1;
                put_dword(member, 0x18, 1);  // pollen marker
            }
            if (m->species_index < w->zoo_protos.size) {
                uint8_t *proto = w->zoo_protos.data[m->species_index].bytes;
                put_dword(proto, 4, species_population(proto) + 1);
            }
        }
        free(order);
    }
    for (i = 0; i < w->leaf_protos.size; ++i) {
        put_dword(w->leaf_protos.data[i].bytes, 0,
                  (uint32_t)plant_slots.data[i]);
        put_dword(w->leaf_protos.data[i].bytes, 0x1c,
                  (uint32_t)plant_next_id.data[i]);
    }
    for (i = 0; i < w->zoo_protos.size; ++i) {
        put_dword(w->zoo_protos.data[i].bytes, 0,
                  (uint32_t)animal_slots.data[i]);
        put_dword(w->zoo_protos.data[i].bytes, 0x1c,
                  (uint32_t)animal_next_id.data[i]);
    }
    SL_VEC_FREE(plant_slots);
    SL_VEC_FREE(plant_next_id);
    SL_VEC_FREE(animal_slots);
    SL_VEC_FREE(animal_next_id);
    EngineLoopState_init(&w->loop_state);
    w->loop_state.plant_population = (int32_t)np;
    w->loop_state.animal_population = (int32_t)na;
    w->loop_state.world_population = (int32_t)(np + na);
}

/* PhysicsHooks lambdas captured SimState by reference; ctx is the
 * SimState pointer, alive for the make_physics_consistent call. */
static int16_t physics_daylight(void *ctx) {
    return get_percent_daylight_state((const SimState *)ctx);
}
static int16_t physics_rain_temp(void *ctx, int16_t var, int16_t peak) {
    return get_rain_temp_factor_state((const SimState *)ctx, var, peak);
}

static void initialise(World *w, int32_t seed, const BioGameState *bio) {
    SimState *s;
    PhysicsHooks hooks;
    SimState_init(&w->state);
    init_globals(&w->state, &w->rng, NULL, NULL, NULL);
    if (bio) apply_bio_game_state(bio, &w->state);

    s = &w->state;
    s->gNumCells = World_num_cells(w);
    s->gNumPlantSpecies = (int16_t)w->plant_records.size;
    s->gNumAnimalSpecies = (int16_t)w->animal_records.size;
    // Population globals: member counts from the file (hypothesis --
    // the original sums proto+4 live populations during load).
    s->gPlantPopulation = (int32_t)w->plant_members.size;
    s->gAnimalPopulation = (int32_t)w->animal_members.size;
    s->gWorldPopulation = s->gPlantPopulation + s->gAnimalPopulation;

    PhysicsHooks_init(&hooks);
    hooks.get_percent_daylight.fn = physics_daylight;
    hooks.get_percent_daylight.ctx = s;
    hooks.get_rain_temp_factor.fn = physics_rain_temp;
    hooks.get_rain_temp_factor.ctx = s;
    if (bio) {
        /* Session 31: crafted/corrupt exponents froze the
         * clock (daily block every tick).  Clamp to the
         * Physics popup ranges. */
        if (s->gDaysPerYearExp < 0) s->gDaysPerYearExp = 0;
        if (s->gDaysPerYearExp > 8) s->gDaysPerYearExp = 8;
        if (s->gTicksPerDayExp < 0) s->gTicksPerDayExp = 0;
        if (s->gTicksPerDayExp > 8) s->gTicksPerDayExp = 8;
        /* Disaster odds are not in BioGameRec; derive from
         * in-progress flags so save/reload mid-disaster does
         * not zero them (in-process original retains global). */
        if (s->gDroughtInProgress)
            s->gFloodDroughtOdds = s->gOptionKey == 1 ? 0x28 : 0xe;
        else if (s->gFloodInProgress)
            s->gFloodDroughtOdds = s->gOptionKey == 1 ? 0x48 : 0x20;
        if (s->gPlagueInProgress)
            s->gPlaguePct = s->gOptionKey == 1 ? 0x1e : 8;
    }
    make_physics_consistent(s, &hooks);
    if (bio) do_day_calculation(s);
    // Original seeds last (_SetQRandSeed after _gPostLoadRefresh).
    SimRng_set_qrand_seed(&w->rng, seed);
    SimRng_set_srand_seed(&w->rng, SimRng_get_qrand_seed(&w->rng));
    build_engine_model(w);
    // Weather factors at load; daily refresh in the Dawdle daily
    // block.  No RNG is consumed unless a disaster is in progress.
    get_new_weather(s, &w->rng, &w->weather);
}

/* ---- path helpers (was std::filesystem) ---- */
/* UTF-8-safe via c_util wrappers (RC1: ANSI Win32/CRT calls
 * mangled non-ASCII paths). */
static bool path_is_regular_file(const char *path) {
    return sl_path_is_regular_file(path);
}
static bool path_is_directory(const char *path) {
    return sl_path_is_dir(path);
}
static void path_join_str(SlString *out, const char *dir, const char *name) {
    size_t dl = strlen(dir);
    sl_string_assign(out, dir);
    if (dl > 0 && dir[dl - 1] != '/' && dir[dl - 1] != '\\')
        sl_string_push(out, '/');
    sl_string_append(out, name);
}
/* Extension (including dot) of the final component, or "" -- the
 * std::filesystem::path::extension rules for our inputs. */
static const char *path_extension(const char *path) {
    const char *base = path;
    const char *p;
    const char *dot = NULL;
    for (p = path; *p; ++p)
        if (*p == '/' || *p == '\\') base = p + 1;
    for (p = base; *p; ++p)
        if (*p == '.') dot = p;
    if (!dot || dot == base) return "";
    return dot;
}
static bool has_lif_extension(const char *name) {
    const char *e = path_extension(name);
    const char *want = ".LIF";
    size_t i;
    if (strlen(e) != 4) return false;
    for (i = 0; i < 4; ++i)
        if (sl_ascii_toupper((unsigned char)e[i]) != (unsigned char)want[i])
            return false;
    return true;
}
typedef struct {
    SlString *data;
    size_t size, cap;
} SlStringVec;
static int cmp_slstring(const void *a, const void *b) {
    return strcmp(sl_string_cstr((const SlString *)a),
                  sl_string_cstr((const SlString *)b));
}
typedef struct {
    SlStringVec *found;
} LifListCtx;
static void lif_list_cb(const char *name, bool is_dir, void *ctx_) {
    LifListCtx *ctx = (LifListCtx *)ctx_;
    SlString entry;
    if (is_dir || !has_lif_extension(name)) return;
    sl_string_init(&entry);
    sl_string_assign(&entry, name);
    SL_VEC_PUSH(*ctx->found, entry);
}
/* First .LIF filename (sorted by filename) in dir, appended to
 * out_path; false if none / dir unreadable. */
static bool find_first_lif(const char *dir, SlString *out_path) {
    SlStringVec found;
    size_t i;
    bool ok = false;
    SL_VEC_INIT(found);
    if (sl_iso_is_virtual(dir)) {
        LifListCtx ctx;
        ctx.found = &found;
        sl_iso_list(dir, lif_list_cb, &ctx);
    } else
#ifdef _WIN32
    {
        SlString pattern;
        WIN32_FIND_DATAW fd = {0};
        HANDLE h;
        wchar_t *wpattern;
        sl_string_init(&pattern);
        path_join_str(&pattern, dir, "*");
        wpattern = sl_utf8_to_wide(sl_string_cstr(&pattern));
        sl_string_free(&pattern);
        h = wpattern ? FindFirstFileW(wpattern, &fd)
                     : INVALID_HANDLE_VALUE;
        free(wpattern);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                SlString name;
                sl_string_init(&name);
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
                    sl_wide_to_utf8(fd.cFileName, &name) &&
                    has_lif_extension(sl_string_cstr(&name))) {
                    SL_VEC_PUSH(found, name);
                } else {
                    sl_string_free(&name);
                }
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
    }
#else
    {
        DIR *d = opendir(dir);
        if (d) {
            struct dirent *entry;
            while ((entry = readdir(d)) != NULL) {
                SlString full;
                if (!has_lif_extension(entry->d_name)) continue;
                sl_string_init(&full);
                path_join_str(&full, dir, entry->d_name);
                if (path_is_regular_file(sl_string_cstr(&full))) {
                    SlString name;
                    sl_string_init(&name);
                    sl_string_assign(&name, entry->d_name);
                    SL_VEC_PUSH(found, name);
                }
                sl_string_free(&full);
            }
            closedir(d);
        }
    }
#endif
    if (found.size > 0) {
        /* Prefer BREMSBIZ (the shipped default world; on the
         * SZDD installer disc it is _REMSBIZ.LIF and plain
         * sorting would pick _ALMONRU instead). */
        size_t pick = 0;
        bool have_pick = false;
        qsort(found.data, found.size, sizeof *found.data, cmp_slstring);
        for (i = 0; i < found.size; ++i) {
            const char *n = sl_string_cstr(&found.data[i]);
            if (sl_ascii_ieq(n, "BREMSBIZ.LIF") ||
                (n[0] == '_' && sl_ascii_ieq(n + 1, "REMSBIZ.LIF"))) {
                pick = i;
                have_pick = true;
                break;
            }
        }
        (void)have_pick;
        path_join_str(out_path, dir, sl_string_cstr(&found.data[pick]));
        ok = true;
    }
    for (i = 0; i < found.size; ++i) sl_string_free(&found.data[i]);
    SL_VEC_FREE(found);
    return ok;
}
/* Parent directory of path into out ("" if none), mirroring
 * std::filesystem::path::parent_path for our inputs. */
static void path_parent(SlString *out, const char *path) {
    size_t len = strlen(path);
    size_t i;
    while (len > 1 && (path[len - 1] == '/' || path[len - 1] == '\\'))
        --len;
    for (i = len; i > 0; --i) {
        if (path[i - 1] == '/' || path[i - 1] == '\\') {
            sl_string_assign_n(out, path, i - 1);
            return;
        }
    }
    sl_string_clear(out);
}

bool make_empty_world(int32_t rows, int32_t cols, World *out,
                      SlString *error, const LoadOptions *options) {
    World w;
    int i;
    if (rows <= 0 || cols <= 0)
        return fail(error, "world dimensions must be positive");
    if ((int64_t)rows * cols > (1 << 20))
        return fail(error, "world dimensions unreasonably large");
    World_init(&w);
    w.rows = rows;
    w.cols = cols;
    for (i = 0; i < kLayerCount; ++i)
        bytes_assign_fill(&w.layers[i], (size_t)rows * (size_t)cols, 0);
    initialise(&w, (options && options->seed.has) ? options->seed.value : 1,
               NULL);
    World_move(out, &w);
    World_free(&w);
    return true;
}

bool load_world_from_lif_bytes(const SlBytes *data, World *out,
                               SlString *error,
                               const LoadOptions *options) {
    LifFile lif;
    SlString parse_error;
    World w;
    size_t i;
    bool has_bio;
    LifFile_init(&lif);
    sl_string_init(&parse_error);
    if (!parse_lif_file(data, &lif, &parse_error)) {
        bool r = fail_cat(error, "invalid .LIF file: ",
                          sl_string_cstr(&parse_error), NULL);
        sl_string_free(&parse_error);
        LifFile_free(&lif);
        return r;
    }
    sl_string_free(&parse_error);
    if (lif.rows == 0 || lif.cols == 0) {
        LifFile_free(&lif);
        return fail(error, "invalid .LIF file: zero grid dimensions");
    }
    if ((int64_t)lif.rows * lif.cols > (1 << 20)) {
        LifFile_free(&lif);
        return fail(error, "invalid .LIF file: grid too large");
    }
    if (lif.plant_species > 32 || lif.animal_species > 32) {
        LifFile_free(&lif);
        return fail(error, "invalid .LIF file: species count > 32");
    }
    /* Session 19 hunt 2: member species must name a loaded
     * species record, not merely be < 32, and member coordinates
     * must lie inside the grid (plant x/y BE16 at +4/+6, animal
     * x BE16 at +4 and y byte at +7, as decode_member_common /
     * build_engine_model read them).  Corrupt saves violating
     * either loaded and ticked with members attached to no proto
     * / outside every layer; no valid save can contain them
     * (the saver writes alive members grouped by live proto
     * index at their grid cell). */
    for (i = 0; i < lif.plant_member_records.size; ++i) {
        const MemberRecord *m = &lif.plant_member_records.data[i];
        if (m->species_index >= lif.plant_species) {
            LifFile_free(&lif);
            return fail(error,
                        "invalid .LIF file: plant member species "
                        ">= plant species count");
        }
        if (be16_at(&m->raw, 4) >= lif.cols ||
            be16_at(&m->raw, 6) >= lif.rows) {
            LifFile_free(&lif);
            return fail(error,
                        "invalid .LIF file: plant member outside grid");
        }
    }
    for (i = 0; i < lif.animal_member_records.size; ++i) {
        const MemberRecord *m = &lif.animal_member_records.data[i];
        if (m->species_index >= lif.animal_species) {
            LifFile_free(&lif);
            return fail(error,
                        "invalid .LIF file: animal member species "
                        ">= animal species count");
        }
        if (be16_at(&m->raw, 4) >= lif.cols ||
            byte_at(&m->raw, 7) >= lif.rows) {
            LifFile_free(&lif);
            return fail(error,
                        "invalid .LIF file: animal member outside grid");
        }
    }

    World_init(&w);
    w.rows = lif.rows;
    w.cols = lif.cols;
    LifFile_copy(&w.lif_base, &lif);  // save base, before the moves below
    w.has_lif_base = true;
    for (i = 0; i < 5; ++i) {
        sl_bytes_free(&w.layers[i]);
        w.layers[i] = lif.layers[i];
        sl_bytes_init(&lif.layers[i]);
    }
    species_vec_clear_free(&w.plant_records);
    w.plant_records = lif.plant_records;
    SL_VEC_INIT(lif.plant_records);
    species_vec_clear_free(&w.animal_records);
    w.animal_records = lif.animal_records;
    SL_VEC_INIT(lif.animal_records);
    member_vec_clear_free(&w.plant_members);
    w.plant_members = lif.plant_member_records;
    SL_VEC_INIT(lif.plant_member_records);
    member_vec_clear_free(&w.animal_members);
    w.animal_members = lif.animal_member_records;
    SL_VEC_INIT(lif.animal_member_records);
    sl_string_assign_n(&w.world_name, sl_string_cstr(&lif.world_name),
                       lif.world_name.size);
    w.lif_flags = lif.flags;
    sl_bytes_free(&w.bio_raw);
    w.bio_raw = lif.bio_raw;
    sl_bytes_init(&lif.bio_raw);
    has_bio = decode_bio_game_rec(w.bio_raw.data, w.bio_raw.size, &w.bio);
    w.has_bio = has_bio;
    initialise(&w,
               (options && options->seed.has) ? options->seed.value
                                              : (int32_t)lif.rng_seed,
               has_bio ? &w.bio : NULL);
    /* Session 19 hunt 2: mutant counters live in World fields,
     * not SimState, so the bio converters never moved them and
     * they reset to 0 across save/load.  The BioGameRec carries
     * them (0x120/0x124); restore here, write back in
     * World_save_lif. */
    if (has_bio) {
        w.leaf_mutant_num = w.bio.gLeafMutantNum;
        w.meat_mutant_num = w.bio.gMeatMutantNum;
    }
    LifFile_free(&lif);
    World_move(out, &w);
    World_free(&w);
    return true;
}

bool load_species_file(const char *path, SpeciesFile *out,
                       SlString *error) {
    SlBytes data;
    SlString parse_error;
    bool ok;
    sl_bytes_init(&data);
    if (!read_file_bytes(path, &data, error)) {
        sl_bytes_free(&data);
        return false;
    }
    sl_string_init(&parse_error);
    ok = parse_species_file(&data, out, &parse_error);
    if (!ok)
        fail_cat(error, "invalid species file ", path, ": ");
    if (!ok && error) sl_string_append(error, sl_string_cstr(&parse_error));
    sl_string_free(&parse_error);
    sl_bytes_free(&data);
    return ok;
}

bool load_wingalf_summary(const char *dat_path, const char *ndx_path,
                          WingalfSummary *out, SlString *error) {
    SlBytes dat, ndx;
    WingalfSummary sum;
    uint32_t prev_key = 0;
    uint32_t i;
    static const uint32_t kMagic = 0x12345678u;
    sl_bytes_init(&dat);
    sl_bytes_init(&ndx);
    if (!read_file_bytes(dat_path, &dat, error)) goto fail_out;
    if (!read_file_bytes(ndx_path, &ndx, error)) goto fail_out;
    if (dat.size < 14) {
        fail_cat(error, "WINGALF.DAT shorter than 14-byte header: ",
                 dat_path, NULL);
        goto fail_out;
    }
    if (le32(dat.data) != kMagic) {
        fail_cat(error, "WINGALF.DAT bad magic: ", dat_path, NULL);
        goto fail_out;
    }
    WingalfSummary_init(&sum);
    sum.record_count = le16(dat.data + 4);
    sum.payload_bytes = le32(dat.data + 6);
    if (le32(dat.data + 10) != 0) {
        fail_cat(error, "WINGALF.DAT header tail nonzero: ", dat_path, NULL);
        goto fail_out;
    }
    if (sum.payload_bytes != dat.size - 14) {
        fail_cat(error, "WINGALF.DAT payload size != file size - 14: ",
                 dat_path, NULL);
        goto fail_out;
    }
    if (ndx.size < 20) {
        fail_cat(error, "WINGALF.NDX shorter than 20-byte header: ",
                 ndx_path, NULL);
        goto fail_out;
    }
    if (le32(ndx.data) != sum.record_count) {
        fail_cat(error, "WINGALF.NDX count != DAT count: ", ndx_path, NULL);
        goto fail_out;
    }
    if (ndx.size != 20 + 8ull * sum.record_count) {
        fail_cat(error, "WINGALF.NDX size != 20 + 8*count: ", ndx_path,
                 NULL);
        goto fail_out;
    }

    for (i = 0; i < sum.record_count; ++i) {
        const uint8_t *e = ndx.data + 20 + 8ull * i;
        const uint32_t offset = le32(e);
        const uint16_t index = le16(e + 4);
        const uint8_t type = e[6];
        const uint8_t flags = e[7];
        const uint32_t key = ((uint32_t)type << 16) | index;
        const size_t pos = 14ull + offset;
        uint16_t size;
        char numbuf[32];
        if (i > 0 && key < prev_key) {
            snprintf(numbuf, sizeof numbuf, "%u", i);
            fail_cat(error,
                     "WINGALF.NDX not sorted by (type,index) at entry ",
                     numbuf, NULL);
            goto fail_out;
        }
        prev_key = key;
        if (pos + 10 > dat.size || le32(dat.data + pos) != kMagic ||
            le16(dat.data + pos + 4) != 0 ||
            le16(dat.data + pos + 8) != 0) {
            snprintf(numbuf, sizeof numbuf, "%u", i);
            fail_cat(error, "WINGALF.DAT bad record header at entry ",
                     numbuf, NULL);
            goto fail_out;
        }
        size = le16(dat.data + pos + 6);
        if (pos + 10 + size > dat.size) {
            snprintf(numbuf, sizeof numbuf, "%u", i);
            fail_cat(error, "WINGALF.DAT record overruns file at entry ",
                     numbuf, NULL);
            goto fail_out;
        }
        sum.by_type[type]++;
        if (flags & 1) sum.packed_records++;
    }
    *out = sum;
    sl_bytes_free(&dat);
    sl_bytes_free(&ndx);
    return true;
fail_out:
    sl_bytes_free(&dat);
    sl_bytes_free(&ndx);
    return false;
}

bool load_world(const char *path, World *out, SlString *error,
                const LoadOptions *options) {
    SlBytes data;
    SlString lif_path;
    bool load_wingalf = !options || options->load_wingalf;
    if (path_is_regular_file(path) &&
        (sl_name_has_ext_ci(path, ".EXE") ||
         strstr(path, "_IMLIFEW") != NULL)) {
        /* --data SIMLIFEW.EXE (or drag-dropped exe): the game
         * root is its directory. */
        SlString parent;
        bool ok;
        sl_string_init(&parent);
        sl_parent_dir(path, &parent);
        if (sl_string_empty(&parent)) sl_string_assign(&parent, ".");
        ok = load_world(sl_string_cstr(&parent), out, error, options);
        sl_string_free(&parent);
        return ok;
    }
    if (path_is_regular_file(path)) {
        sl_bytes_init(&data);
        if (!read_file_bytes(path, &data, error)) {
            sl_bytes_free(&data);
            return false;
        }
        if (!load_world_from_lif_bytes(&data, out, error, options)) {
            sl_bytes_free(&data);
            return false;
        }
        sl_bytes_free(&data);
        sl_string_assign(&out->source_path, path);
        return true;
    }
    if (!path_is_directory(path))
        return fail_cat(
            error, "path is neither a .LIF file nor a data directory: ",
            path, NULL);

    /* Auto-detect the game root downward (any Windows pressing
     * layout: nested SIMLIFE/, flat installer root, extracted
     * folders).  Falls back to the given path. */
    SlString root;
    sl_string_init(&root);
    if (!sl_find_game_root(path, &root))
        sl_string_assign(&root, path);
    // Find the first .LIF (sorted by filename) in the documented spots.
    sl_string_init(&lif_path);
    {
        SlString dir;
        int di;
        sl_string_init(&dir);
        for (di = 0; di < 4 && lif_path.size == 0; ++di) {
            if (di == 0) {
                sl_join_ci(sl_string_cstr(&root), "GAMES", &dir);
            } else if (di == 1) {
                sl_string_assign(&dir, sl_string_cstr(&root));
            } else if (di == 2) {
                sl_join_ci(path, "GAMES", &dir);
            } else {
                SlString simlife_dir;
                sl_string_init(&simlife_dir);
                sl_join_ci(path, "SIMLIFE", &simlife_dir);
                sl_join_ci(sl_string_cstr(&simlife_dir), "GAMES",
                           &dir);
                sl_string_free(&simlife_dir);
            }
            if (!path_is_directory(sl_string_cstr(&dir))) continue;
            find_first_lif(sl_string_cstr(&dir), &lif_path);
        }
        sl_string_free(&dir);
    }
    if (lif_path.size == 0) {
        sl_string_free(&lif_path);
        sl_string_free(&root);
        return fail_cat(
            error,
            "no SimLife data found: searched downward from '", path,
            "' for WINGALF.DAT/SIMLIFEW.EXE/GAMES/*.LIF; point "
            "--data at the disc image, installed folder, "
            "SIMLIFEW.EXE, or a .LIF world");
    }

    sl_bytes_init(&data);
    if (!read_file_bytes(sl_string_cstr(&lif_path), &data, error)) {
        sl_bytes_free(&data);
        sl_string_free(&lif_path);
        return false;
    }
    if (!load_world_from_lif_bytes(&data, out, error, options)) {
        sl_bytes_free(&data);
        sl_string_free(&lif_path);
        return false;
    }
    sl_bytes_free(&data);
    sl_string_assign(&out->source_path, sl_string_cstr(&lif_path));

    if (load_wingalf) {
        SlString dir, dat, ndx, parent, grandparent;
        int di;
        sl_string_init(&dir);
        sl_string_init(&dat);
        sl_string_init(&ndx);
        sl_string_init(&parent);
        sl_string_init(&grandparent);
        path_parent(&parent, sl_string_cstr(&lif_path));
        path_parent(&grandparent, sl_string_cstr(&parent));
        for (di = 0; di < 4; ++di) {
            WingalfSummary sum;
            bool dat_found, ndx_found;
            if (di == 0) {
                sl_string_assign(&dir, sl_string_cstr(&root));
            } else if (di == 1) {
                sl_string_assign(&dir, path);
            } else if (di == 2) {
                sl_join_ci(path, "SIMLIFE", &dir);
            } else {
                sl_string_assign(&dir, sl_string_cstr(&grandparent));
            }
            dat_found = sl_join_ci(sl_string_cstr(&dir),
                                   "WINGALF.DAT", &dat) &&
                        path_is_regular_file(
                            sl_string_cstr(&dat));
            ndx_found = sl_join_ci(sl_string_cstr(&dir),
                                   "WINGALF.NDX", &ndx) &&
                        path_is_regular_file(
                            sl_string_cstr(&ndx));
            if (!dat_found && !ndx_found) continue;
            if (!dat_found || !ndx_found) {
                fail_cat(error, "incomplete WINGALF pair in ",
                         sl_string_cstr(&dir), " (need both .DAT and .NDX)");
                sl_string_free(&dir);
                sl_string_free(&dat);
                sl_string_free(&ndx);
                sl_string_free(&parent);
                sl_string_free(&grandparent);
                sl_string_free(&lif_path);
                sl_string_free(&root);
                return false;
            }
            WingalfSummary_init(&sum);
            if (!load_wingalf_summary(sl_string_cstr(&dat),
                                      sl_string_cstr(&ndx), &sum, error)) {
                sl_string_free(&dir);
                sl_string_free(&dat);
                sl_string_free(&ndx);
                sl_string_free(&parent);
                sl_string_free(&grandparent);
                sl_string_free(&lif_path);
                sl_string_free(&root);
                return false;
            }
            out->wingalf.has = true;
            out->wingalf.value = sum;
            break;
        }
        sl_string_free(&dir);
        sl_string_free(&dat);
        sl_string_free(&ndx);
        sl_string_free(&parent);
        sl_string_free(&grandparent);
    }
    sl_string_free(&lif_path);
    sl_string_free(&root);
    return true;
}

size_t World_plant_alive(const World *self) {
    size_t n = 0;
    size_t i;
    for (i = 0; i + 8 < self->plant_member_model.size; i += 0x26)
        if (self->plant_member_model.data[i + 8] & 1) ++n;
    return n;
}
size_t World_animal_alive(const World *self) {
    size_t n = 0;
    size_t i;
    for (i = 0; i + 8 < self->animal_member_model.size; i += 0x26)
        if (self->animal_member_model.data[i + 8] & 1) ++n;
    return n;
}

// Session 8: _RecordHistory + _MakeSpeciesConsistent wiring,
// shared by the daily kill hooks and the engine hooks.  History
// gate byte DGROUP 0xb88 is set by _LoadGame after a successful
// load (cleared during load), so recording is on iff has_bio.
// Lambda captures become ctx = World* (alive for every call).
static void history_record(void *ctx, uint8_t species, int16_t kind,
                           int16_t event) {
    World *w = (World *)ctx;
    if (w->has_bio)
        record_history(&w->bio, &w->state, true, species, kind, event,
                       NULL);
}
static void history_make_consistent(void *ctx, uint8_t *species) {
    World *w = (World *)ctx;
    size_t i;
    for (i = 0; i < w->zoo_protos.size; ++i)
        if (w->zoo_protos.data[i].bytes == species) {
            make_species_consistent(species,
                                    w->zoo_proto_inner.data + i * 58);
            return;
        }
    make_species_consistent(species, NULL);  // plant
}
static void wire_history_and_consistency(World *w, EngineLoopHooks *hooks) {
    hooks->record_history.fn = history_record;
    hooks->record_history.ctx = w;
    hooks->make_species_consistent.fn = history_make_consistent;
    hooks->make_species_consistent.ctx = w;
}

// Session 7: DailyWorldIO owner wiring the lifted daily/disaster/
// soil/climate/autospeciate bodies (src/daily.c) to the World
// model.  Non-movable: io callbacks take this owner as ctx; the
// owner lives on the caller's stack for the whole daily/engine
// call and callbacks are never retained past it.
typedef struct {
    World *w;
    uint8_t **plant_ptrs;
    size_t plant_ptrs_size;
    DailyWorldIO io;
} DailyIoOwner;

static void DailyIoOwner_refresh_protos(DailyIoOwner *owner) {
    World *w = owner->w;
    size_t i;
    memset(owner->io.zoo, 0, sizeof owner->io.zoo);
    memset(owner->io.leaf, 0, sizeof owner->io.leaf);
    for (i = 0; i < w->zoo_protos.size && i < 32; ++i)
        owner->io.zoo[i] = w->zoo_protos.data[i].bytes;
    for (i = 0; i < w->leaf_protos.size && i < 32; ++i)
        owner->io.leaf[i] = w->leaf_protos.data[i].bytes;
}
static void DailyIoOwner_layers(DailyIoOwner *owner, CellLayers *out) {
    World *w = owner->w;
    int32_t n = World_num_cells(w);
    CellLayers_init(out);
    out->pres.p = World_layer(w, kCellHi1)->data;
    out->pres.n = sl_min_sz(World_layer(w, kCellHi1)->size, (size_t)n);
    out->cell_lo.p = World_layer(w, kCellLo)->data;
    out->cell_lo.n = sl_min_sz(World_layer(w, kCellLo)->size, (size_t)n);
    out->plant_cell.p = World_layer(w, kPlantCell)->data;
    out->plant_cell.n =
        sl_min_sz(World_layer(w, kPlantCell)->size, (size_t)n);
    out->animal_cell.p = World_layer(w, kAnimalCell)->data;
    out->animal_cell.n =
        sl_min_sz(World_layer(w, kAnimalCell)->size, (size_t)n);
    out->trail.p = World_layer(w, kTrailCell)->data;
    out->trail.n = sl_min_sz(World_layer(w, kTrailCell)->size, (size_t)n);
}
static void DailyIoOwner_sync_populations(DailyIoOwner *owner) {
    World *w = owner->w;
    w->state.gPlantPopulation = w->loop_state.plant_population;
    w->state.gAnimalPopulation = w->loop_state.animal_population;
    w->state.gWorldPopulation = w->loop_state.world_population;
}

/* kill_hooks callbacks: ctx = DailyIoOwner*. */
static void owner_forget_pollen(void *ctx, uint8_t *member) {
    DailyIoOwner *owner = (DailyIoOwner *)ctx;
    World *w = owner->w;
    long pi = world_plant_index(w, member);
    long ai;
    if (pi >= 0) {
        w->plant_has_pollen.data[(size_t)pi] = 0;
        memset(member + 0x18, 0, 4);
        return;
    }
    ai = world_animal_index(w, member);
    if (ai >= 0) {
        w->animal_has_pollen.data[(size_t)ai] = 0;
        memset(member + 0x18, 0, 4);
    }
}
static void owner_forget_fathers_member(void *ctx, uint8_t *member) {
    DailyIoOwner *owner = (DailyIoOwner *)ctx;
    World *w = owner->w;
    long ai = world_animal_index(w, member);
    if (ai < 0) return;
    w->animal_has_fathers.data[(size_t)ai] = 0;
    memset(w->animal_inner_model.data + (size_t)ai * 58 + 0x1a, 0, 4);
}
static uint8_t *owner_inner_of(void *ctx, uint8_t *member) {
    DailyIoOwner *owner = (DailyIoOwner *)ctx;
    World *w = owner->w;
    long ai = world_animal_index(w, member);
    return ai < 0 ? NULL : w->animal_inner_model.data + (size_t)ai * 58;
}
static void DailyIoOwner_kill_hooks(DailyIoOwner *owner,
                                    EngineLoopHooks *hooks) {
    EngineLoopHooks_init(hooks);
    hooks->forget_pollen.fn = owner_forget_pollen;
    hooks->forget_pollen.ctx = owner;
    hooks->forget_fathers_member.fn = owner_forget_fathers_member;
    hooks->forget_fathers_member.ctx = owner;
    hooks->inner_of.fn = owner_inner_of;
    hooks->inner_of.ctx = owner;
    hooks->frame_dirty.fn = noop_frame_dirty;
    hooks->frame_dirty.ctx = NULL;
    wire_history_and_consistency(owner->w, hooks);
    hooks->begin_song.fn = pres_engine_begin_song;
    hooks->begin_song.ctx = owner->w;
    hooks->pop_verification.fn = noop_void;
    hooks->pop_verification.ctx = NULL;
    hooks->forget_animal_stuff.fn = noop_member;
    hooks->forget_animal_stuff.ctx = NULL;
    hooks->unhilite_orgot.fn = noop_void;
    hooks->unhilite_orgot.ctx = NULL;
    hooks->play_sound.fn = pres_engine_play_sound;
    hooks->play_sound.ctx = owner->w;
}

/* DailyWorldIO callbacks: ctx = DailyIoOwner*. */
static uint8_t *owner_find_animal(void *ctx, int32_t cell) {
    DailyIoOwner *owner = (DailyIoOwner *)ctx;
    World *w = owner->w;
    int32_t i;
    uint8_t *m;
    if (cell < 0 || (size_t)cell >= w->animal_cell_index.size) return NULL;
    i = w->animal_cell_index.data[(size_t)cell];
    if (i < 0) return NULL;
    m = w->animal_member_model.data + (size_t)i * 0x26;
    return (m[8] & 1) ? m : NULL;
}
static uint8_t *owner_find_plant(void *ctx, int32_t cell) {
    DailyIoOwner *owner = (DailyIoOwner *)ctx;
    if (cell < 0 || (size_t)cell >= owner->plant_ptrs_size) return NULL;
    return owner->plant_ptrs[(size_t)cell];
}
static uint8_t *owner_proto_inner_of(void *ctx, uint8_t *proto) {
    DailyIoOwner *owner = (DailyIoOwner *)ctx;
    World *w = owner->w;
    size_t i;
    for (i = 0; i < w->zoo_protos.size; ++i)
        if (w->zoo_protos.data[i].bytes == proto)
            return w->zoo_proto_inner.data + i * 58;
    for (i = 0; i < w->leaf_protos.size; ++i)
        if (w->leaf_protos.data[i].bytes == proto)
            return w->leaf_proto_inner.data + i * 58;
    return NULL;
}
static void owner_kill_orgot(void *ctx, bool is_animal, int16_t species,
                             int32_t cell) {
    DailyIoOwner *owner = (DailyIoOwner *)ctx;
    World *w = owner->w;
    uint8_t *proto =
        is_animal ? (species >= 0 && (size_t)species < w->zoo_protos.size
                         ? w->zoo_protos.data[species].bytes
                         : NULL)
                  : (species >= 0 && (size_t)species < w->leaf_protos.size
                         ? w->leaf_protos.data[species].bytes
                         : NULL);
    uint8_t *member = is_animal ? owner_find_animal(owner, cell)
                                : owner_find_plant(owner, cell);
    CellLayers lay;
    EngineLoopHooks hooks;
    if (!member) return;
    ++w->kills;
    if (is_animal || (World_layer(w, kPlantCell)->data[cell] & 0x60)) {
        ++w->deaths_by_cause[5];
        death_in_species(proto, 5, 0);
    }
    DailyIoOwner_layers(owner, &lay);
    DailyIoOwner_kill_hooks(owner, &hooks);
    kill_off_orgot_with_cell_stuff(&w->loop_state, proto, member, cell,
                                   !is_animal, &lay, owner->plant_ptrs,
                                   owner->plant_ptrs_size, &hooks, true,
                                   true);
    if (is_animal && cell >= 0 && (size_t)cell < w->animal_cell_index.size)
        w->animal_cell_index.data[(size_t)cell] = -1;
    DailyIoOwner_sync_populations(owner);
}
static int32_t owner_plant_weight(void *ctx, int32_t cell) {
    DailyIoOwner *owner = (DailyIoOwner *)ctx;
    World *w = owner->w;
    uint8_t byte = World_layer(w, kPlantCell)->data[cell];
    uint8_t *member;
    if (!(byte & 0x80) || !(byte & 0x60)) return 0;
    member = owner_find_plant(owner, cell);
    return member ? get_the_real_weight(member, false) : 0;
}
static void owner_move_plant_cell(void *ctx, int32_t from, int32_t to) {
    DailyIoOwner *owner = (DailyIoOwner *)ctx;
    World *w = owner->w;
    uint8_t *member = owner->plant_ptrs[(size_t)from];
    long pi;
    owner->plant_ptrs[(size_t)to] = member;
    owner->plant_ptrs[(size_t)from] = NULL;
    pi = world_plant_index(w, member);
    if (pi >= 0) w->plant_member_cell.data[(size_t)pi] = to;
}
static void owner_move_animal_cell(void *ctx, uint8_t *member,
                                   int32_t from, int32_t to) {
    DailyIoOwner *owner = (DailyIoOwner *)ctx;
    World *w = owner->w;
    long ai = world_animal_index(w, member);
    uint8_t *inner;
    if (ai < 0) return;
    inner = w->animal_inner_model.data + (size_t)ai * 58;
    inner[0] = (uint8_t)(to % w->cols);
    inner[1] = (uint8_t)((to % w->cols) >> 8);
    inner[2] = (uint8_t)(to / w->cols);
    if (from >= 0 && (size_t)from < w->animal_cell_index.size &&
        w->animal_cell_index.data[(size_t)from] == ai)
        w->animal_cell_index.data[(size_t)from] = -1;
    w->animal_cell_index.data[(size_t)to] = (int32_t)ai;
}
static int32_t owner_member_cell(void *ctx, uint8_t *member) {
    DailyIoOwner *owner = (DailyIoOwner *)ctx;
    World *w = owner->w;
    long ai = world_animal_index(w, member);
    long pi;
    if (ai >= 0) {
        const uint8_t *inner = w->animal_inner_model.data + (size_t)ai * 58;
        return inner[2] * w->cols + (inner[0] | (inner[1] << 8));
    }
    pi = world_plant_index(w, member);
    if (pi >= 0) return w->plant_member_cell.data[(size_t)pi];
    return -1;
}
static void owner_for_each_member(void *ctx, bool is_animal,
                                  int16_t species,
                                  ForEachMemberMemberFn member_fn) {
    DailyIoOwner *owner = (DailyIoOwner *)ctx;
    World *w = owner->w;
    U16Vec *species_of =
        is_animal ? &w->animal_member_species : &w->plant_member_species;
    SlBytes *model =
        is_animal ? &w->animal_member_model : &w->plant_member_model;
    size_t *slots;
    size_t count = 0, i;
    slots = (size_t *)sl_malloc(species_of->size * sizeof *slots);
    for (i = 0; i < species_of->size; ++i)
        if (species_of->data[i] == (uint16_t)species) slots[count++] = i;
    for (i = 0; i < count; ++i)
        if (member_fn.fn)
            member_fn.fn(member_fn.ctx, model->data + slots[i] * 0x26);
    free(slots);
}
static int16_t owner_copy_species(void *ctx, bool is_animal, int16_t src) {
    DailyIoOwner *owner = (DailyIoOwner *)ctx;
    World *w = owner->w;
    Proto1012Vec *protos = is_animal ? &w->zoo_protos : &w->leaf_protos;
    SlBytes *inners =
        is_animal ? &w->zoo_proto_inner : &w->leaf_proto_inner;
    SpeciesRecordVec *records =
        is_animal ? &w->animal_records : &w->plant_records;
    size_t dst;
    uint8_t *proto;
    uint8_t *inner;
    Proto1012 src_proto;
    uint8_t src_inner[58];
    char src_name[32];
    if (src < 0 || (size_t)src >= protos->size || protos->size >= 32)
        return -1;
    /* Sweep 2 (trajectory-changing): _CopyASpecies 4:0x54c6
     * does NOT clone the proto.  It _InitializeSpecies-es the
     * new slot (4:0x5515/0x56bc: plant picture QRand draws,
     * _InitializeOrgotGenome QRandom draws, next-ID = 1 at
     * 4:0x4958, generation = 1, threshold bytes), copies
     * proto+0x3ec/0x3ed/0x31 from the source, _CopyOrgotGenome
     * (2:0xe062) the genome, _MakeSpeciesConsistent, sets
     * generation = source + 1, copies icon tiles, bumps the
     * species count, and stores the icon common colour.
     * Name remainder: the original name is a blab-string
     * template + index (4:0x54f4, string not extracted); the
     * port keeps the source name (autospeciate overwrites it
     * with the source name anyway, daily.c). */
    src_proto = protos->data[(size_t)src];
    memset(src_inner, 0, sizeof src_inner);
    if (inners->size >= ((size_t)src + 1) * 58)
        memcpy(src_inner, inners->data + (size_t)src * 58, 58);
    memset(src_name, 0, sizeof src_name);
    memcpy(src_name, src_proto.bytes + 0xc, 31);
    {
        Proto1012 blank;
        memset(&blank, 0, sizeof blank);
        SL_VEC_PUSH(*protos, blank);
    }
    dst = protos->size - 1;
    proto = protos->data[dst].bytes;
    sl_bytes_resize(inners, (dst + 1) * 58);
    inner = inners->data + dst * 58;
    memset(inner, 0, 58);
    DailyIoOwner_refresh_protos(owner);
    initialize_species_core(&owner->io, proto, inner, is_animal,
                            (int16_t)dst, src_name);
    proto[0x3ec] = src_proto.bytes[0x3ec];
    proto[0x3ed] = src_proto.bytes[0x3ed];
    proto[0x31] = src_proto.bytes[0x31];
    copy_orgot_genome(proto + 0x28, src_proto.bytes + 0x28,
                      is_animal ? inner : NULL,
                      is_animal ? src_inner : NULL);
    make_species_consistent(proto, is_animal ? inner : NULL);
    put_word(proto, 0x3e4,
             (uint16_t)((src_proto.bytes[0x3e4] |
                         (src_proto.bytes[0x3e5] << 8)) +
                        1));
    // Append the raw species record too (session 8): the new
    // species' save record starts as a copy of the source
    // record (icons included) and is then updated from the
    // proto + proto inner at save time.  Guarded: synthetic
    // worlds may have protos without records.
    if ((size_t)src < records->size && records->size == dst) {
        SpeciesRecord tmp;
        SpeciesRecord_init(&tmp);
        SpeciesRecord_copy(&tmp, &records->data[(size_t)src]);
        SL_VEC_PUSH(*records, tmp);
    }
    if (is_animal)
        ++w->state.gNumAnimalSpecies;
    else
        ++w->state.gNumPlantSpecies;
    /* Tile-bank slot copy (_CopyASpecies copies the icon
     * tiles), then icon common colour from the copied tiles
     * (4:0x563a/0x57de), and a fresh census buffer for the
     * new slot when stats are on. */
    if (w->species_tile_bank.data) {
        int src_base = ((int)src + (is_animal ? 0x40 : 0xc0)) * 4;
        int dst_base = ((int)dst + (is_animal ? 0x40 : 0xc0)) * 4;
        if (dst_base + 4 <= w->species_tile_bank_tiles &&
            src_base + 4 <= w->species_tile_bank_tiles) {
            memcpy(w->species_tile_bank.data + (size_t)dst_base * 128,
                   w->species_tile_bank.data + (size_t)src_base * 128,
                   4 * 128);
            genome_store_icon_common_color(
                w->species_tile_bank.data,
                w->species_tile_bank_tiles, is_animal, (int)dst,
                proto);
        }
    }
    census_buffer_free_one(&w->census_buffers, is_animal,
                           (int16_t)dst);
    if (w->state.gAllStatsOn != 0 &&
        !census_buffer_alloc(&w->census_buffers, is_animal,
                             (int16_t)dst, proto)) {
        w->state.gAllStatsOn = 0;
        census_buffer_clear_all(&w->census_buffers);
    }
    DailyIoOwner_refresh_protos(owner);
    return (int16_t)dst;
}
static void owner_delete_species(void *ctx, bool is_animal, int16_t index) {
    DailyIoOwner *owner = (DailyIoOwner *)ctx;
    World *w = owner->w;
    Proto1012Vec *protos = is_animal ? &w->zoo_protos : &w->leaf_protos;
    SlBytes *inners =
        is_animal ? &w->zoo_proto_inner : &w->leaf_proto_inner;
    SpeciesRecordVec *records =
        is_animal ? &w->animal_records : &w->plant_records;
    U16Vec *species_of =
        is_animal ? &w->animal_member_species : &w->plant_member_species;
    SlBytes *cell_layer =
        World_layer(w, is_animal ? kAnimalCell : kPlantCell);
    size_t i;
    size_t old_size;
    if (index < 0 || (size_t)index >= protos->size) return;
    old_size = protos->size;
    /* Capacity (proto+0) counts retained flat member slots in
     * this model.  The deleted species' slots keep index
     * `index`, i.e. they are reattributed to the successor
     * species, so their capacity moves with them (session 19
     * soak: capacity must equal slots per species).  Deleting
     * the last species leaves its dead slots dangling past the
     * end; they are never reused or counted again. */
    {
        int32_t orphan_slots = 0;
        for (i = 0; i < species_of->size; ++i)
            if (species_of->data[i] == (uint16_t)index)
                ++orphan_slots;
        if (orphan_slots > 0 && (size_t)index + 1 < protos->size) {
            uint8_t *successor = protos->data[index + 1].bytes;
            put_dword(successor, 0,
                      (uint32_t)(le32(successor) + (uint32_t)orphan_slots));
        }
    }
    SL_VEC_ERASE(*protos, (size_t)index);
    if (inners->size >= (size_t)(index + 1) * 58) {
        memmove(inners->data + (size_t)index * 58,
                inners->data + (size_t)(index + 1) * 58,
                inners->size - (size_t)(index + 1) * 58);
        inners->size -= 58;
    }
    if ((size_t)index < records->size &&
        records->size == protos->size + 1) {
        SpeciesRecord_free(&records->data[(size_t)index]);
        SL_VEC_ERASE(*records, (size_t)index);
    }
    for (i = 0; i < species_of->size; ++i)
        if (species_of->data[i] > index) --species_of->data[i];
    for (i = 0; i < cell_layer->size; ++i) {
        uint8_t byte = cell_layer->data[i];
        if ((byte & 0x80) && (byte & 0x1f) > index)
            cell_layer->data[i] = (uint8_t)(byte - 1);
    }
    for (i = 0; i < protos->size; ++i) {
        protos->data[i].bytes[0x3e8] = (uint8_t)i;
        /* Icon tile slot follows the shifted index. */
        put_word(protos->data[i].bytes, 0x3e6,
                 (uint16_t)((i + (is_animal ? 0x40 : 0xc0)) * 4));
    }
    /* Session 12: census buffers and tile-bank slots shift with
     * the species slots; the deleted slot's buffer is freed and
     * the vacated last tile slot cleared to magenta (0xdd). */
    {
        CensusStatsBuffer **buffers =
            is_animal ? w->census_buffers.zoo : w->census_buffers.leaf;
        uint8_t **buffer_protos = is_animal
                                      ? w->census_buffers.zoo_proto
                                      : w->census_buffers.leaf_proto;
        census_buffer_free_one(&w->census_buffers, is_animal, index);
        for (i = (size_t)index; i + 1 < old_size && i + 1 < 32; ++i) {
            buffers[i] = buffers[i + 1];
            buffer_protos[i] =
                i < protos->size ? protos->data[i].bytes : NULL;
        }
        if (old_size > 0 && old_size - 1 < 32) {
            buffers[old_size - 1] = NULL;
            buffer_protos[old_size - 1] = NULL;
        }
        if (w->species_tile_bank.data && old_size > 0) {
            int first = ((int)index + (is_animal ? 0x40 : 0xc0)) * 4;
            int last =
                ((int)old_size - 1 + (is_animal ? 0x40 : 0xc0)) * 4;
            if (last + 4 <= w->species_tile_bank_tiles) {
                if (last > first)
                    memmove(w->species_tile_bank.data +
                                (size_t)first * 128,
                            w->species_tile_bank.data +
                                (size_t)(first + 4) * 128,
                            (size_t)(last - first) * 128);
                memset(w->species_tile_bank.data + (size_t)last * 128,
                       0xdd, 4 * 128);
            }
        }
    }
    if (is_animal)
        --w->state.gNumAnimalSpecies;
    else
        --w->state.gNumPlantSpecies;
    DailyIoOwner_refresh_protos(owner);
}
static void adjust_proto_dword(uint8_t *proto, size_t off, int32_t d) {
    int32_t v = (int32_t)(proto[off] | (proto[off + 1] << 8) |
                          (proto[off + 2] << 16) |
                          ((uint32_t)proto[off + 3] << 24)) +
                d;
    put_dword(proto, off, (uint32_t)v);
}
static void owner_change_species(void *ctx, bool is_animal,
                                 uint8_t *member, int32_t cell,
                                 int16_t from, int16_t to) {
    DailyIoOwner *owner = (DailyIoOwner *)ctx;
    World *w = owner->w;
    Proto1012Vec *protos = is_animal ? &w->zoo_protos : &w->leaf_protos;
    uint8_t *to_proto;
    if (from < 0 || to < 0 || (size_t)from >= protos->size ||
        (size_t)to >= protos->size || !member)
        return;
    to_proto = protos->data[to].bytes;
    /* Sweep 2: _ChangeTheSpecies 4:0x6fe2 is kill-old +
     * _AddOrgotWithStorage-new + genome/state copy-back, not
     * pure reattribution.  Modelled here: population/capacity
     * move (net of kill+add), a fresh member ID from the
     * destination proto+0x1c (_BringOrgotToLife 3:0x850a),
     * animal census increments (3:0x85e4), and the plant
     * sprouted-stage fixups (census, history 0x30,
     * _CheckPlantMutation).  Remainder documented in
     * notes/session21_sweep2.md: member slot identity,
     * pollen/fathers clearing, and kill-side extinction
     * history/song for the source species. */
    adjust_proto_dword(protos->data[from].bytes, 4, -1);
    adjust_proto_dword(to_proto, 4, 1);
    adjust_proto_dword(protos->data[from].bytes, 0, -1);
    adjust_proto_dword(to_proto, 0, 1);
    {
        int32_t id = (int32_t)(to_proto[0x1c] |
                               (to_proto[0x1d] << 8) |
                               (to_proto[0x1e] << 16) |
                               ((uint32_t)to_proto[0x1f] << 24));
        put_dword(member, 4, (uint32_t)id);
        put_dword(to_proto, 0x1c,
                  id == -1 ? 1u : (uint32_t)id + 1u);
    }
    if (is_animal) {
        long ai = world_animal_index(w, member);
        uint8_t *byte;
        size_t c1 = 0x318 + (size_t)to_proto[0x3e1] * 2;
        size_t c2 = 0x1ec + (size_t)to_proto[0x3e0] * 2;
        if (c1 + 2 <= 1012)
            put_word(to_proto, c1,
                     (uint16_t)((to_proto[c1] |
                                 (to_proto[c1 + 1] << 8)) + 1));
        if (c2 + 2 <= 1012)
            put_word(to_proto, c2,
                     (uint16_t)((to_proto[c2] |
                                 (to_proto[c2 + 1] << 8)) + 1));
        if (ai >= 0) w->animal_member_species.data[(size_t)ai] = (uint16_t)to;
        byte = &World_layer(w, kAnimalCell)->data[cell];
        *byte = (uint8_t)((*byte & 0xe0) | (to & 0x1f));
    } else {
        long pi = world_plant_index(w, member);
        uint8_t *byte = &World_layer(w, kPlantCell)->data[cell];
        uint8_t stage = (uint8_t)(*byte & 0x60);
        if (pi >= 0) w->plant_member_species.data[(size_t)pi] = (uint16_t)to;
        if (stage == 0) {
            // Seed counts move with the member.
            adjust_proto_dword(protos->data[from].bytes, 8, -1);
            adjust_proto_dword(to_proto, 8, 1);
        }
        *byte = (uint8_t)((*byte & 0xe0) | (to & 0x1f));
        if (stage != 0) {
            /* Sprouted-plant fixups: seed net-zero (above),
             * member seed bit cleared, census increments,
             * first-sprout history, mutation check. */
            EngineLoopHooks hooks;
            size_t c1 = 0x318 + (size_t)to_proto[0x3e1] * 2;
            size_t c2 = 0x1ec + (size_t)to_proto[0x3e0] * 2;
            member[8] = (uint8_t)(member[8] & 0xef);
            if (c1 + 2 <= 1012)
                put_word(to_proto, c1,
                         (uint16_t)((to_proto[c1] |
                                     (to_proto[c1 + 1] << 8)) +
                                    1));
            if (c2 + 2 <= 1012)
                put_word(to_proto, c2,
                         (uint16_t)((to_proto[c2] |
                                     (to_proto[c2 + 1] << 8)) +
                                    1));
            DailyIoOwner_kill_hooks(owner, &hooks);
            if (le32(to_proto + 4) - le32(to_proto + 8) == 1 &&
                hooks.record_history.fn)
                hooks.record_history.fn(hooks.record_history.ctx,
                                        to_proto[0x3e8], 1, 0x30);
            check_plant_mutation(member, to_proto, &hooks);
        }
    }
}
static void bump_proto_dword(uint8_t *p, size_t off) {
    int32_t v = p[off] | (p[off + 1] << 8) | (p[off + 2] << 16) |
                ((int32_t)p[off + 3] << 24);
    put_dword(p, off, (uint32_t)(v + 1));
}
static uint8_t *owner_add_one(void *ctx, bool is_animal, int16_t species,
                              int32_t cell, int32_t x, int32_t y) {
    DailyIoOwner *owner = (DailyIoOwner *)ctx;
    World *w = owner->w;
    Proto1012Vec *protos = is_animal ? &w->zoo_protos : &w->leaf_protos;
    uint8_t *proto;
    uint8_t *member = NULL;
    size_t slot = 0;
    size_t i;
    EngineLoopState *ls;
    int16_t saved_mutation;
    SlBytes *cell_layer;
    CellLayers lay;
    EngineLoopHooks hooks;
    int32_t id;
    uint8_t *lo;
    if (species < 0 || (size_t)species >= protos->size) return NULL;
    proto = protos->data[species].bytes;
    // Alloc slot (reuse dead of same species, else append;
    // capacity in proto+0 grows on append).
    if (is_animal) {
        for (i = 0; i < w->animal_member_species.size; ++i) {
            uint8_t *m = w->animal_member_model.data + i * 0x26;
            if (w->animal_member_species.data[i] == (uint16_t)species &&
                !(m[8] & 1)) {
                slot = i;
                member = m;
                break;
            }
        }
        if (!member) {
            slot = w->animal_member_species.size;
            sl_bytes_resize(&w->animal_member_model, (slot + 1) * 0x26);
            sl_bytes_resize(&w->animal_inner_model, (slot + 1) * 58);
            sl_bytes_resize(&w->animal_pollen, (slot + 1) * 10);
            sl_bytes_resize(&w->animal_fathers, (slot + 1) * 34);
            SL_VEC_PUSH(w->animal_has_pollen, 0);
            SL_VEC_PUSH(w->animal_has_fathers, 0);
            SL_VEC_PUSH(w->animal_member_species, (uint16_t)species);
            bump_proto_dword(proto, 0);
            member = w->animal_member_model.data + slot * 0x26;
        }
        memset(member, 0, 0x26);
        {
            uint8_t *inner = w->animal_inner_model.data + slot * 58;
            memset(inner, 0, 58);
            memcpy(inner, w->zoo_proto_inner.data + (size_t)species * 58,
                   58);
            put_dword(member, 0, 1);
            inner[0] = (uint8_t)x;
            inner[1] = (uint8_t)(x >> 8);
            inner[2] = (uint8_t)y;
        }
        w->animal_cell_index.data[(size_t)cell] = (int32_t)slot;
    } else {
        for (i = 0; i < w->plant_member_species.size; ++i) {
            uint8_t *m = w->plant_member_model.data + i * 0x26;
            if (w->plant_member_species.data[i] == (uint16_t)species &&
                !(m[8] & 1)) {
                slot = i;
                member = m;
                break;
            }
        }
        if (!member) {
            slot = w->plant_member_species.size;
            sl_bytes_resize(&w->plant_member_model, (slot + 1) * 0x26);
            sl_bytes_resize(&w->plant_pollen, (slot + 1) * 10);
            SL_VEC_PUSH(w->plant_has_pollen, 0);
            SL_VEC_PUSH(w->plant_member_species, (uint16_t)species);
            SL_VEC_PUSH(w->plant_member_cell, cell);
            bump_proto_dword(proto, 0);
            member = w->plant_member_model.data + slot * 0x26;
        }
        memset(member, 0, 0x26);
        w->plant_member_cell.data[slot] = cell;
        owner->plant_ptrs[(size_t)cell] = member;
    }
    // Genome from proto with asexual mutation at
    // gMutationExp=6 (_AddOneToPopulation), then state.
    memcpy(member + 0x1c, proto + 0x44, 10);
    ls = &w->loop_state;
    saved_mutation = ls->mutation_exp;
    ls->mutation_exp = 6;
    /* Species may have been appended (scramble/autospeciate)
     * since the owner synced loop state. */
    ls->num_plant_species = w->state.gNumPlantSpecies;
    ls->num_animal_species = w->state.gNumAnimalSpecies;
    {
        /* Animal mutation takes the 34-byte genes-only struct
         * (10-byte head + 24 inner genes); session 12 ASan
         * caught the previous 10-byte buffer overflowing in
         * _MutateAnimalGenome on the scramble populate path
         * (autospeciate populate had the same latent bug). */
        uint8_t genes[34];
        memset(genes, 0, sizeof genes);
        memcpy(genes, member + 0x1c, 10);
        if (is_animal) {
            uint8_t *inner =
                w->animal_inner_model.data + slot * 58;
            memcpy(genes + 10, inner + 0x1e, 24);
            mutate_animal_genome(ls, genes, member[9], &w->rng);
            memcpy(inner + 0x1e, genes + 10, 24);
        } else {
            mutate_plant_genome(ls, genes, member[9], &w->rng);
        }
        memcpy(member + 0x1c, genes, 10);
    }
    ls->mutation_exp = saved_mutation;
    if (is_animal) {
        /* _AsexualAnimalGenetics 2:0xbb2e tail: scenario-5
         * touch-up + _CheckAnimalMutation (sweep 2; was
         * omitted).  Plant asexual genetics (3:0x0a92) has
         * neither. */
        uint8_t *inner = w->animal_inner_model.data + slot * 58;
        if (w->state.gTheSelectedScenario == 5) {
            DisasterState ds;
            DisasterState_init(&ds);
            ds.create_immortal = w->state.gCreateImmortalMutants;
            ds.create_filter = w->state.gCreateFilterMutants;
            ds.create_carnivore =
                w->state.gCreateCarnivoreMutants;
            ds.use_alternate_ga = w->state.gUseAlternateGA;
            ds.selected_scenario = w->state.gTheSelectedScenario;
            ds.num_animal_species = w->state.gNumAnimalSpecies;
            ds.num_plant_species = w->state.gNumPlantSpecies;
            touch_up_mutant_genes(member, inner, &ds, &w->rng);
        }
        DailyIoOwner_kill_hooks(owner, &hooks);
        check_animal_mutation(member, inner, proto, &hooks);
    }
    member[8] = is_animal ? 1 : 0x11;
    id = proto[0x1c] | (proto[0x1d] << 8) | (proto[0x1e] << 16) |
         ((int32_t)proto[0x1f] << 24);
    put_dword(member, 4, (uint32_t)id);
    put_dword(proto, 0x1c,
              id == -1 ? 1u : (uint32_t)id + 1u);
    // _PlaceOneOrgot: cell byte, proto pop (+seed), cellLo.
    cell_layer = World_layer(w, is_animal ? kAnimalCell : kPlantCell);
    cell_layer->data[cell] = (uint8_t)(species | 0x80);
    bump_proto_dword(proto, 4);
    if (!is_animal) bump_proto_dword(proto, 8);
    lo = &World_layer(w, kCellLo)->data[cell];
    *lo = (uint8_t)((*lo & 0xfc) | 4);
    if (is_animal) {
        ++ls->animal_population;
        /* _BringOrgotToLife census increments (3:0x85e4):
         * proto+0x318[proto[0x3e1]] and proto+0x1ec[proto
         * [0x3e0]] (sweep 2; was omitted).  Animal only. */
        {
            size_t c1 = 0x318 + (size_t)proto[0x3e1] * 2;
            size_t c2 = 0x1ec + (size_t)proto[0x3e0] * 2;
            if (c1 + 2 <= 1012)
                put_word(proto, c1,
                         (uint16_t)((proto[c1] |
                                     (proto[c1 + 1] << 8)) +
                                    1));
            if (c2 + 2 <= 1012)
                put_word(proto, c2,
                         (uint16_t)((proto[c2] |
                                     (proto[c2 + 1] << 8)) +
                                    1));
        }
    } else {
        ++ls->plant_population;
    }
    ++ls->world_population;
    DailyIoOwner_layers(owner, &lay);
    /* _SetRandomState (9:0x1927), not _SetCommonState alone
     * (sweep 2, trajectory-changing on populate/scramble/
     * autospeciate paths): random age/energy/gender draws
     * from the shared stream, in original order after the
     * asexual genetics above. */
    set_random_state_member(
        &owner->io, member,
        is_animal ? owner_inner_of(owner, member) : NULL,
        is_animal, cell, &lay);
    if (!is_animal) {
        put_word(member, 0xe, 1); /* 9:0x1934, after SRS */
    } else if (!(member[8] & 0x0c)) {
        /* 9:0x195a: juvenile animals get the 0x40 stage bit
         * on the animal cell (add, not or; cell byte was
         * species|0x80 from _PlaceOneOrgot). */
        cell_layer->data[cell] =
            (uint8_t)(cell_layer->data[cell] + 0x40);
    }
    DailyIoOwner_sync_populations(owner);
    return member;
}

/* ---- Session 12: World-backed species storage ------------------
 * Default initialize/free/icon hooks on World arrays (see
 * world.h).  Invariants maintained here and by copy/delete:
 * protos, proto inners (58 B each) and SpeciesRecords are
 * index-aligned; census registry slots follow the same index;
 * member flat slots are never erased (dead slots are reused),
 * so member pointers held by the tick/daily paths stay valid
 * across initialize/free (capacities are reserved up front). */
static void world_reserve_species_storage(World *w) {
    const size_t extra = 16384;  /* as in World_run_tick */
    SL_VEC_RESERVE(w->zoo_protos, 32);
    SL_VEC_RESERVE(w->leaf_protos, 32);
    SL_VEC_RESERVE(w->animal_records, 32);
    SL_VEC_RESERVE(w->plant_records, 32);
    SL_VEC_RESERVE(w->zoo_proto_inner, 32 * 58);
    SL_VEC_RESERVE(w->leaf_proto_inner, 32 * 58);
    /* Member-model headroom so populate/birth appends during a
     * scramble cannot reallocate under plant_ptrs/member
     * pointers (capacity only; not hashed, no state change). */
    if (w->plant_member_model.cap <
        w->plant_member_model.size + extra * 0x26) {
        SL_VEC_RESERVE(w->plant_member_model,
                       (w->plant_member_species.size + extra) * 0x26);
        SL_VEC_RESERVE(w->plant_pollen,
                       (w->plant_member_species.size + extra) * 10);
        SL_VEC_RESERVE(w->plant_member_species,
                       w->plant_member_species.size + extra);
        SL_VEC_RESERVE(w->plant_member_cell,
                       w->plant_member_cell.size + extra);
        SL_VEC_RESERVE(w->plant_has_pollen,
                       w->plant_has_pollen.size + extra);
    }
    if (w->animal_member_model.cap <
        w->animal_member_model.size + extra * 0x26) {
        SL_VEC_RESERVE(w->animal_member_model,
                       (w->animal_member_species.size + extra) * 0x26);
        SL_VEC_RESERVE(w->animal_inner_model,
                       (w->animal_member_species.size + extra) * 58);
        SL_VEC_RESERVE(w->animal_pollen,
                       (w->animal_member_species.size + extra) * 10);
        SL_VEC_RESERVE(w->animal_fathers,
                       (w->animal_member_species.size + extra) * 34);
        SL_VEC_RESERVE(w->animal_member_species,
                       w->animal_member_species.size + extra);
        SL_VEC_RESERVE(w->animal_has_pollen,
                       w->animal_has_pollen.size + extra);
        SL_VEC_RESERVE(w->animal_has_fathers,
                       w->animal_has_fathers.size + extra);
    }
}
static uint8_t world_color_flag(const World *w) {
    return w->has_lif_base ? w->lif_base.header.color_flag : 1;
}
static void world_blank_species_record(SpeciesRecord *r,
                                       bool is_animal) {
    SpeciesRecord_free(r);  /* re-inits */
    r->is_animal = is_animal;
    sl_bytes_resize(&r->raw, is_animal ? 384 : 680);
    memset(r->raw.data, 0, r->raw.size);
    refresh_species_record(r);
}
/* Encode the species' tile-bank slot icons into its save record
 * (animal parts 0,2; plant parts 0..3), with the file row
 * reversal + save palette remap of tile_set.c's
 * tile_icon_encode_file (core cannot link tile_set; tables are
 * DGROUP 0x1e0, duplicated here as in build_proto) and the
 * colour->mono derivation.  No bank / short bank: record icons
 * are left as they are (blank for a fresh slot).  This is the
 * World-side half of the unlifted _gCvtTileIcon2FileIconData. */
static void world_sync_record_icons(World *w, bool is_animal,
                                    int16_t index) {
    static const uint8_t kSaveRemap[16] = {
        15, 3, 9, 10, 6, 5, 11, 13, 12, 2, 8, 1, 7, 0, 7, 12};
    SpeciesRecordVec *records =
        is_animal ? &w->animal_records : &w->plant_records;
    SpeciesRecord *r;
    const int base = (index + (is_animal ? 0x40 : 0xc0)) * 4;
    const int icons = is_animal ? 2 : 4;
    const size_t mono_off = is_animal ? 64 : 40;
    const size_t color_off = is_animal ? 128 : 168;
    int icon, row, i;
    if (!w->species_tile_bank.data || index < 0 ||
        (size_t)index >= records->size)
        return;
    r = &records->data[index];
    if (r->raw.size != (is_animal ? 384u : 680u)) return;
    for (icon = 0; icon < icons; ++icon) {
        const int tile = base + (is_animal ? icon * 2 : icon);
        const uint8_t *src;
        uint8_t *dst;
        uint8_t *mono;
        if (tile < 0 || tile >= w->species_tile_bank_tiles)
            continue;
        src = w->species_tile_bank.data + (size_t)tile * 128;
        dst = r->raw.data + color_off + (size_t)icon * 128;
        for (row = 0; row < 16; ++row) {
            const uint8_t *src_row = src + row * 8;
            uint8_t *dst_row = dst + (15 - row) * 8;
            for (i = 0; i < 8; ++i) {
                uint8_t hi = (uint8_t)(src_row[i] >> 4);
                uint8_t lo = (uint8_t)(src_row[i] & 0x0f);
                if (world_color_flag(w) == 0) {
                    hi = kSaveRemap[hi];
                    lo = kSaveRemap[lo];
                }
                dst_row[i] = (uint8_t)((hi << 4) | lo);
            }
        }
        mono = r->raw.data + mono_off + (size_t)icon * 32;
        memset(mono, 0, 32);
        for (i = 0; i < 128; ++i) {
            if (dst[i] & 0xf0)
                mono[i / 4] =
                    (uint8_t)(mono[i / 4] | (0x80 >> (2 * (i % 4))));
            if (dst[i] & 0x0f)
                mono[i / 4] =
                    (uint8_t)(mono[i / 4] | (0x40 >> (2 * (i % 4))));
        }
    }
    refresh_species_record(r);
}
/* Decode a species record's colour icons into its tile-bank
 * slot (inverse of world_sync_record_icons: row reversal +
 * load palette remap when the file colour flag is 0; animal
 * flip parts regenerated).  Session 28 item 5: loaded species
 * must install their icons, or a stale bank slot overwrites
 * the loaded record at the next save.  The flag-0 palette
 * pair is lossy at nibbles 4/14 (original behaviour, see
 * build_proto). */
static void world_install_record_icons(World *w, bool is_animal,
                                       int16_t index,
                                       uint8_t color_flag) {
    static const uint8_t kLoadRemap[16] = {
        13, 11, 9, 1, 13, 5, 4, 12, 10, 2, 3, 6, 8, 7, 7, 0};
    SpeciesRecordVec *records =
        is_animal ? &w->animal_records : &w->plant_records;
    const int base = (index + (is_animal ? 0x40 : 0xc0)) * 4;
    const int icons = is_animal ? 2 : 4;
    const size_t color_off = is_animal ? 128 : 168;
    int icon, row, i;
    if (!w->species_tile_bank.data || index < 0 ||
        (size_t)index >= records->size)
        return;
    const SpeciesRecord *r = &records->data[index];
    if (r->raw.size != (is_animal ? 384u : 680u)) return;
    for (icon = 0; icon < icons; ++icon) {
        const int tile = base + (is_animal ? icon * 2 : icon);
        const uint8_t *src;
        uint8_t *dst;
        if (tile < 0 || tile >= w->species_tile_bank_tiles)
            continue;
        src = r->raw.data + color_off + (size_t)icon * 128;
        dst = w->species_tile_bank.data + (size_t)tile * 128;
        for (row = 0; row < 16; ++row) {
            const uint8_t *src_row = src + (15 - row) * 8;
            uint8_t *dst_row = dst + row * 8;
            for (i = 0; i < 8; ++i) {
                uint8_t hi = (uint8_t)(src_row[i] >> 4);
                uint8_t lo = (uint8_t)(src_row[i] & 0x0f);
                if (color_flag == 0) {
                    hi = kLoadRemap[hi];
                    lo = kLoadRemap[lo];
                }
                dst_row[i] = (uint8_t)((hi << 4) | lo);
            }
        }
        if (is_animal && tile + 1 < w->species_tile_bank_tiles) {
            uint8_t *flip =
                w->species_tile_bank.data + (size_t)(tile + 1) * 128;
            uint8_t tmp[128];
            for (row = 0; row < 16; ++row)
                for (i = 0; i < 8; ++i) {
                    const uint8_t b = dst[row * 8 + (7 - i)];
                    tmp[row * 8 + i] =
                        (uint8_t)(((b & 0x0f) << 4) | (b >> 4));
                }
            memcpy(flip, tmp, sizeof tmp);
        }
    }
}
/* Rewrite the save record's non-icon fields from the live proto
 * (+ animal inner genome), then sync icons from the tile bank. */
static void world_sync_species_record(World *w, bool is_animal,
                                      int16_t index) {
    Proto1012Vec *protos = is_animal ? &w->zoo_protos : &w->leaf_protos;
    SpeciesRecordVec *records =
        is_animal ? &w->animal_records : &w->plant_records;
    if (index < 0 || (size_t)index >= protos->size ||
        (size_t)index >= records->size)
        return;
    update_species_record_from_proto(
        &records->data[index], protos->data[index].bytes,
        is_animal ? w->zoo_proto_inner.data + (size_t)index * 58
                  : NULL,
        world_color_flag(w));
    world_sync_record_icons(w, is_animal, index);
}
/* Clear side records (pollen/fathers) and cell indexes for every
 * member slot of one species; dead slots stay for reuse. */
static void world_clear_species_member_side_records(
    DailyIoOwner *owner, bool is_animal, int16_t index) {
    World *w = owner->w;
    size_t i;
    if (is_animal) {
        for (i = 0; i < w->animal_member_species.size; ++i) {
            uint8_t *member;
            if (w->animal_member_species.data[i] != (uint16_t)index)
                continue;
            member = w->animal_member_model.data + i * 0x26;
            w->animal_has_pollen.data[i] = 0;
            w->animal_has_fathers.data[i] = 0;
            memset(w->animal_pollen.data + i * 10, 0, 10);
            memset(w->animal_fathers.data + i * 34, 0, 34);
            memset(member + 0x18, 0, 4);
            memset(w->animal_inner_model.data + i * 58 + 0x1a, 0, 4);
        }
        for (i = 0; i < w->animal_cell_index.size; ++i) {
            int32_t slot = w->animal_cell_index.data[i];
            if (slot >= 0 &&
                (size_t)slot < w->animal_member_species.size &&
                w->animal_member_species.data[slot] == (uint16_t)index &&
                !(w->animal_member_model.data[(size_t)slot * 0x26 + 8] &
                  1))
                w->animal_cell_index.data[i] = -1;
        }
    } else {
        for (i = 0; i < w->plant_member_species.size; ++i) {
            uint8_t *member;
            int32_t cell;
            if (w->plant_member_species.data[i] != (uint16_t)index)
                continue;
            member = w->plant_member_model.data + i * 0x26;
            w->plant_has_pollen.data[i] = 0;
            memset(w->plant_pollen.data + i * 10, 0, 10);
            memset(member + 0x18, 0, 4);
            cell = w->plant_member_cell.data[i];
            if (!(member[8] & 1) && cell >= 0 &&
                (size_t)cell < owner->plant_ptrs_size &&
                owner->plant_ptrs[cell] == member)
                owner->plant_ptrs[cell] = NULL;
        }
    }
}
/* Kill every live member of a species through the owner kill
 * path (death recording, cell stuff, population counters).
 * Cells are collected first; kills do not append members. */
static int32_t world_kill_species_members(DailyIoOwner *owner,
                                          bool is_animal,
                                          int16_t index) {
    World *w = owner->w;
    U16Vec *species_of =
        is_animal ? &w->animal_member_species : &w->plant_member_species;
    SlBytes *model =
        is_animal ? &w->animal_member_model : &w->plant_member_model;
    int32_t *cells;
    size_t count = 0, i;
    int32_t killed = 0;
    cells = (int32_t *)sl_malloc(
        (species_of->size ? species_of->size : 1) * sizeof *cells);
    for (i = 0; i < species_of->size; ++i) {
        uint8_t *member = model->data + i * 0x26;
        if (species_of->data[i] != (uint16_t)index ||
            !(member[8] & 1))
            continue;
        cells[count++] = owner_member_cell(owner, member);
    }
    for (i = 0; i < count; ++i) {
        if (cells[i] < 0) continue;
        owner_kill_orgot(owner, is_animal, index, cells[i]);
        ++killed;
    }
    free(cells);
    return killed;
}
static uint8_t *owner_initialize_species(void *ctx, bool is_animal,
                                         int16_t index,
                                         const char *name) {
    DailyIoOwner *owner = (DailyIoOwner *)ctx;
    World *w = owner->w;
    Proto1012Vec *protos = is_animal ? &w->zoo_protos : &w->leaf_protos;
    SlBytes *inners =
        is_animal ? &w->zoo_proto_inner : &w->leaf_proto_inner;
    SpeciesRecordVec *records =
        is_animal ? &w->animal_records : &w->plant_records;
    uint8_t *proto;
    uint8_t *inner;
    SlBytes *cell_layer;
    size_t i;
    if (index < 0 || index >= 32 || (size_t)index > protos->size)
        return NULL;  /* gap index: see world.h */
    world_reserve_species_storage(w);
    if ((size_t)index < protos->size) {
        /* Reuse: _FreeOneSpecies member kill + dynamic-stats
         * free, then zero.  Unlike the daily owned-storage
         * default, live members are killed even when the
         * population dword is already 0 (storage consistency;
         * only reachable on an inconsistent/extinct-with-seeds
         * slot, where the original member blocks are freed
         * regardless). */
        world_kill_species_members(owner, is_animal, index);
        world_clear_species_member_side_records(owner, is_animal,
                                                index);
        cell_layer =
            World_layer(w, is_animal ? kAnimalCell : kPlantCell);
        for (i = 0; i < cell_layer->size; ++i) {
            uint8_t byte = cell_layer->data[i];
            /* _FreeOneSpecies plant scan (4:0x58bc) tests
             * only (byte & 0x1f) == index, no 0x80 presence
             * bit (sweep 2).  Animal clear is port storage
             * consistency (original has no animal scan). */
            if (is_animal ? ((byte & 0x80) &&
                             (byte & 0x1f) == index)
                          : ((byte & 0x1f) == index))
                cell_layer->data[i] = 0;
        }
    } else {
        Proto1012 blank;
        memset(&blank, 0, sizeof blank);
        SL_VEC_PUSH(*protos, blank);
        sl_bytes_resize(inners, protos->size * 58);
    }
    /* Records stay index-aligned (pad blanks if a caller left
     * them short; reset the reused slot's record). */
    while (records->size <= (size_t)index) {
        SpeciesRecord blank;
        SpeciesRecord_init(&blank);
        SL_VEC_PUSH(*records, blank);
    }
    world_blank_species_record(&records->data[index], is_animal);
    if (inners->size < protos->size * 58)
        sl_bytes_resize(inners, protos->size * 58);
    census_buffer_free_one(&w->census_buffers, is_animal, index);
    proto = protos->data[index].bytes;
    inner = inners->data + (size_t)index * 58;
    memset(proto, 0, 1012);  /* _QClearMem(proto, 0x3f4) */
    memset(inner, 0, 58);
    DailyIoOwner_refresh_protos(owner);
    initialize_species_core(&owner->io, proto, inner, is_animal,
                            index, name);
    /* Capacity (proto+0) = retained flat slots for this index:
     * a reused slot keeps its dead member slots for populate/
     * birth reuse, so the memset above must not zero the count
     * (session 19 soak invariant).  A fresh slot has none. */
    {
        const U16Vec *species_of = is_animal
                                       ? &w->animal_member_species
                                       : &w->plant_member_species;
        int32_t slots = 0;
        for (i = 0; i < species_of->size; ++i)
            if (species_of->data[i] == (uint16_t)index) ++slots;
        put_dword(proto, 0, (uint32_t)slots);
    }
    /* Core may have allocated the census buffer (gAllStatsOn);
     * its registry proto pointer is the World proto.  Refresh
     * again in case a caller reads io.zoo/io.leaf immediately. */
    DailyIoOwner_refresh_protos(owner);
    world_sync_species_record(w, is_animal, index);
    DailyIoOwner_sync_populations(owner);
    return proto;
}
static int32_t owner_free_one_species_impl(DailyIoOwner *owner,
                                           bool is_animal,
                                           int16_t index,
                                           uint8_t *proto) {
    World *w = owner->w;
    Proto1012Vec *protos = is_animal ? &w->zoo_protos : &w->leaf_protos;
    int32_t killed;
    size_t i;
    if (index < 0 || index >= 32 || (size_t)index >= protos->size ||
        !proto || proto != protos->data[index].bytes)
        return -1;
    if (le32(proto + 4) == 0)
        return daily_owner_free_one_species(&owner->io, is_animal,
                                            index, proto);
    killed = daily_owner_free_one_species(&owner->io, is_animal,
                                          index, proto);
    /* World cleanup the owned-storage default cannot do: animal
     * cell bytes (its plant scan already ran), cell indexes and
     * member side records.  Slot/record/count retained. */
    if (is_animal) {
        SlBytes *cell_layer = World_layer(w, kAnimalCell);
        for (i = 0; i < cell_layer->size; ++i) {
            uint8_t byte = cell_layer->data[i];
            if ((byte & 0x80) && (byte & 0x1f) == index)
                cell_layer->data[i] = 0;
        }
    }
    world_clear_species_member_side_records(owner, is_animal, index);
    DailyIoOwner_sync_populations(owner);
    return killed;
}
static void owner_free_one_species(void *ctx, bool is_animal,
                                   int16_t index, uint8_t *proto) {
    (void)owner_free_one_species_impl((DailyIoOwner *)ctx, is_animal,
                                      index, proto);
}
static void owner_species_icon(void *ctx, bool is_animal,
                               int16_t index, uint8_t *proto) {
    DailyIoOwner *owner = (DailyIoOwner *)ctx;
    /* Library install into the World tile bank + common colour
     * (daily default), then encode the slot icons into the save
     * record so a later save carries the new icon. */
    daily_owner_species_icon(&owner->io, is_animal, index, proto);
    world_sync_species_record(owner->w, is_animal, index);
}

static void DailyIoOwner_wire_callbacks(DailyIoOwner *owner) {
    DailyWorldIO *io = &owner->io;
    io->find_animal.fn = owner_find_animal;
    io->find_animal.ctx = owner;
    io->find_plant.fn = owner_find_plant;
    io->find_plant.ctx = owner;
    io->inner_of.fn = owner_inner_of;
    io->inner_of.ctx = owner;
    io->proto_inner_of.fn = owner_proto_inner_of;
    io->proto_inner_of.ctx = owner;
    io->kill_orgot.fn = owner_kill_orgot;
    io->kill_orgot.ctx = owner;
    io->plant_weight.fn = owner_plant_weight;
    io->plant_weight.ctx = owner;
    io->move_plant_cell.fn = owner_move_plant_cell;
    io->move_plant_cell.ctx = owner;
    io->move_animal_cell.fn = owner_move_animal_cell;
    io->move_animal_cell.ctx = owner;
    io->member_cell.fn = owner_member_cell;
    io->member_cell.ctx = owner;
    io->for_each_member.fn = owner_for_each_member;
    io->for_each_member.ctx = owner;
    io->copy_species.fn = owner_copy_species;
    io->copy_species.ctx = owner;
    io->delete_species.fn = owner_delete_species;
    io->delete_species.ctx = owner;
    io->change_species.fn = owner_change_species;
    io->change_species.ctx = owner;
    io->add_one.fn = owner_add_one;
    io->add_one.ctx = owner;
    /* Session 12: World-backed owner hooks.  Mutate/combine/
     * dump stay null so daily.c's faithful internal defaults
     * run (the combine hook cannot see the species proto);
     * presentation defaults record into io.presentation, which
     * the owner syncs back to World on free. */
    io->initialize_species.fn = owner_initialize_species;
    io->initialize_species.ctx = owner;
    io->free_one_species.fn = owner_free_one_species;
    io->free_one_species.ctx = owner;
    io->species_icon.fn = owner_species_icon;
    io->species_icon.ctx = owner;
    daily_install_default_presentation_hooks(io);
}

static void DailyIoOwner_init(DailyIoOwner *owner, World *world) {
    World *w = world;
    const int32_t n = World_num_cells(w);
    EngineLoopState *ls;
    size_t i;
    /* Reserve species/member storage BEFORE taking any pointers
     * into it (plant_ptrs below, io.zoo/io.leaf, census proto
     * pointers).  owner_initialize_species also reserves, but by
     * then the owner's plant_ptrs already point into the member
     * model: the reserve realloc moved it and the initialize
     * kill path wrote member[8]=0 into freed heap, leaving the
     * live plant members alive with cleared grid bytes and
     * decremented counters (session 19 soak init/scramble
     * probe, BREMSBIZ plant species 0).  World_run_tick already
     * reserves before its plant_ptrs for the same reason. */
    world_reserve_species_storage(w);
    for (i = 0; i < 32; ++i) {
        if (w->census_buffers.zoo[i])
            w->census_buffers.zoo_proto[i] =
                i < w->zoo_protos.size ? w->zoo_protos.data[i].bytes
                                       : NULL;
        if (w->census_buffers.leaf[i])
            w->census_buffers.leaf_proto[i] =
                i < w->leaf_protos.size
                    ? w->leaf_protos.data[i].bytes
                    : NULL;
    }
    owner->w = w;
    owner->plant_ptrs_size = (size_t)n;
    owner->plant_ptrs =
        (uint8_t **)sl_calloc((size_t)n, sizeof *owner->plant_ptrs);
    DailyWorldIO_init(&owner->io);
    owner->io.state = &w->state;
    owner->io.rng = &w->rng;
    owner->io.weather = &w->weather;
    owner->io.cell_lo = World_layer(w, kCellLo)->data;
    owner->io.pres = World_layer(w, kCellHi1)->data;
    owner->io.plant_cell = World_layer(w, kPlantCell)->data;
    owner->io.animal_cell = World_layer(w, kAnimalCell)->data;
    owner->io.cols = w->cols;
    owner->io.rows = w->rows;
    owner->io.num_cells = n;
    DailyIoOwner_refresh_protos(owner);
    owner->io.bio = w->has_bio ? &w->bio : NULL;
    // History gate byte DGROUP 0xb88 (session 8): _LoadGame
    // clears it during _gLoadGameFile and sets it to 1 on
    // success, so history recording is on in normal play.
    owner->io.history_enabled = w->has_bio;
    for (i = 0; i < w->plant_member_species.size; ++i) {
        int32_t cell = w->plant_member_cell.data[i];
        uint8_t *member = w->plant_member_model.data + i * 0x26;
        if ((member[8] & 1) && cell >= 0 && cell < n)
            owner->plant_ptrs[(size_t)cell] = member;
    }
    SL_VEC_CLEAR(w->animal_cell_index);
    SL_VEC_RESIZE(w->animal_cell_index, (size_t)n);
    for (i = 0; i < w->animal_cell_index.size; ++i)
        w->animal_cell_index.data[i] = -1;
    for (i = 0; i < w->animal_member_species.size; ++i) {
        uint8_t *member = w->animal_member_model.data + i * 0x26;
        const uint8_t *inner;
        int32_t cell;
        if (!(member[8] & 1)) continue;
        inner = w->animal_inner_model.data + i * 58;
        cell = inner[2] * w->cols + (inner[0] | (inner[1] << 8));
        if (cell >= 0 && cell < n)
            w->animal_cell_index.data[(size_t)cell] = (int32_t)i;
    }
    // Minimal loop-state sync for kill/add paths.
    ls = &w->loop_state;
    ls->cols = w->cols;
    ls->cols_m1 = w->cols - 1;
    ls->cols_p1 = w->cols + 1;
    ls->rows_m1 = w->rows - 1;
    ls->num_cells = n;
    ls->cols_exp = 0;
    while ((1 << (ls->cols_exp + 1)) <= w->cols) ++ls->cols_exp;
    ls->show_extinction = w->state.gShowExtinction;
    ls->selected_scenario = w->state.gTheSelectedScenario;
    ls->life_span_exp = (uint8_t)w->state.gLifeSpanExp;
    ls->mutation_exp = w->state.gMutationExp;
    ls->replicate_sloppy = w->state.gReplicateSloppy;
    ls->replicate_error_offset = w->state.gReplicateErrorOffset;
    ls->use_alternate_ga = w->state.gUseAlternateGA;
    ls->num_cross_overs = w->state.gNumCrossOvers;
    ls->num_plant_species = w->state.gNumPlantSpecies;
    ls->num_animal_species = w->state.gNumAnimalSpecies;
    memcpy(ls->meat_gene_order, w->state.gMeatGeneOrder,
           sizeof ls->meat_gene_order);
    memcpy(ls->leaf_gene_order, w->state.gLeafGeneOrder,
           sizeof ls->leaf_gene_order);
    DailyIoOwner_wire_callbacks(owner);
    owner->io.census_buffer.fn = census_buffer_resolve;
    owner->io.census_buffer.ctx = &w->census_buffers;
    /* Session 12: persistent DailyWorldIO state lives in World
     * (the owner is stack-lived per call); sync in here and
     * back out in DailyIoOwner_free.  census_registry is the
     * same registry the resolver reads, so initialize/free
     * alloc/free dynamic stats in World storage; tile_bank is
     * the World-owned bank (NULL when none was set). */
    owner->io.census_registry = &w->census_buffers;
    owner->io.tile_bank =
        w->species_tile_bank.size ? w->species_tile_bank.data : NULL;
    owner->io.tile_bank_tiles = w->species_tile_bank_tiles;
    owner->io.fix_icon_recolour = w->fix_icon_recolour;
    owner->io.data_log_on = w->data_log_on;
    owner->io.data_log_file = w->data_log_file;
    owner->io.data_log_options = w->data_log_options;
    owner->io.dump_tables = w->dump_tables;
    owner->io.dump_history_texts = w->dump_history_texts;
    owner->io.presentation = w->presentation;
    owner->io.leaf_mutant_num = w->leaf_mutant_num;
    owner->io.meat_mutant_num = w->meat_mutant_num;
    memcpy(owner->io.animal_diversity, w->animal_diversity,
           sizeof owner->io.animal_diversity);
    memcpy(owner->io.plant_diversity, w->plant_diversity,
           sizeof owner->io.plant_diversity);
    memcpy(owner->io.animal_move_diversity,
           w->animal_move_diversity,
           sizeof owner->io.animal_move_diversity);
    memcpy(owner->io.animal_food_diversity,
           w->animal_food_diversity,
           sizeof owner->io.animal_food_diversity);
    owner->io.evaluation_score = w->evaluation_score;
    owner->io.evaluation_pct_change = w->evaluation_pct_change;
    memcpy(owner->io.eval_values, w->eval_values,
           sizeof owner->io.eval_values);
    memcpy(owner->io.eval_visible, w->eval_visible,
           sizeof owner->io.eval_visible);
    owner->io.eval_status_ptr = w->eval_status_ptr;
    if (w->state.gAllStatsOn != 0 &&
        !census_buffer_alloc_all(
            &w->census_buffers,
            (const DailyProtoArray *)&owner->io.zoo,
            (const DailyProtoArray *)&owner->io.leaf))
        w->state.gAllStatsOn = 0;
}
static void DailyIoOwner_free(DailyIoOwner *owner) {
    World *w = owner->w;
    if (w) {
        w->presentation = owner->io.presentation;
        w->leaf_mutant_num = owner->io.leaf_mutant_num;
        w->meat_mutant_num = owner->io.meat_mutant_num;
        memcpy(w->animal_diversity, owner->io.animal_diversity,
               sizeof w->animal_diversity);
        memcpy(w->plant_diversity, owner->io.plant_diversity,
               sizeof w->plant_diversity);
        memcpy(w->animal_move_diversity,
               owner->io.animal_move_diversity,
               sizeof w->animal_move_diversity);
        memcpy(w->animal_food_diversity,
               owner->io.animal_food_diversity,
               sizeof w->animal_food_diversity);
        w->evaluation_score = owner->io.evaluation_score;
        w->evaluation_pct_change = owner->io.evaluation_pct_change;
        memcpy(w->eval_values, owner->io.eval_values,
               sizeof w->eval_values);
        memcpy(w->eval_visible, owner->io.eval_visible,
               sizeof w->eval_visible);
        w->eval_status_ptr = owner->io.eval_status_ptr;
    }
    free(owner->plant_ptrs);
    owner->plant_ptrs = NULL;
    owner->plant_ptrs_size = 0;
}

/* Tick hook captures (was lambdas capturing this/layers/
 * plant_ptrs/hooks/leaf/zoo/heads by reference).  TickCtx lives
 * on World_run_tick's stack; hooks point back at the hooks struct
 * being built, exactly as the reference captures did.  Nothing
 * retains these pointers past the tick. */
typedef struct {
    World *w;
    CellLayers *layers;
    uint8_t **plant_ptrs;
    size_t plant_ptrs_size;
    EngineLoopHooks *hooks;
    SpeciesArray *leaf;
    SpeciesArray *zoo;
    MemberListNode *(*heads)[32];
    int32_t n;
    /* Hunt 6 perf: first-free-slot scan hint per (is_plant,
     * species), zeroed each tick.  Invariant: no slot below
     * alloc_hint[p][sp] is a dead slot of species sp, so
     * tick_alloc_orgot_slot may start its (otherwise O(slots),
     * stride-0x26) scan there and still return exactly the
     * first free slot the full scan would.  Maintained by:
     * alloc sets the hint to the slot it returned (the caller
     * may leave it dead, so resume AT it, not past it);
     * tick_forget_pollen lowers the hint to any member it is
     * called on -- kill_off_orgot calls it on every death
     * (the only alive-bit clear in the tick path) and
     * bring_orgot_to_life on every birth; tick_auto_speciate
     * resets all hints (it reassigns member species).  The
     * daily block and editor/scramble paths run outside this
     * TickCtx's lifetime, so their mutations cannot stale it. */
    size_t alloc_hint[2][32];
} TickCtx;

static void tick_death_in_species(void *ctx, uint8_t *species,
                                  int16_t cause) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    if (cause >= 0 && cause < 8) ++w->deaths_by_cause[(size_t)cause];
    death_in_species(species, cause, w->loop_state.death_extra);
}
static void tick_kill_off_orgot(void *ctx, uint8_t *species,
                                uint8_t *member, int32_t cell) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    bool is_plant;
    ++w->kills;
    is_plant = world_plant_index(w, member) >= 0;
    if (!is_plant && cell >= 0 &&
        (size_t)cell < w->animal_cell_index.size) {
        long ai = world_animal_index(w, member);
        if (w->animal_cell_index.data[(size_t)cell] == ai)
            w->animal_cell_index.data[(size_t)cell] = -1;
    }
    kill_off_orgot_with_cell_stuff(
        &w->loop_state, species, member, cell, is_plant, tc->layers,
        tc->plant_ptrs, tc->plant_ptrs_size, tc->hooks,
        w->loop_state.kill_make_bones, w->loop_state.kill_sound);
}
static void tick_sprout_plant(void *ctx, int32_t cell, uint8_t *plant,
                              uint8_t *species, int32_t col, int32_t row,
                              uint16_t season) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    (void)season;
    ++w->sprout_calls;
    sprout_plant(&w->loop_state, cell, plant, species, col, row,
                 tc->layers, tc->plant_ptrs, tc->plant_ptrs_size,
                 &w->rng, tc->hooks);
}
static void tick_drop_leaves(void *ctx, int32_t cell, uint8_t *plant,
                             int32_t col, int32_t row, uint8_t *species) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    drop_leaves_check_soil(&w->loop_state, cell, plant, col, row, species,
                           tc->layers, tc->plant_ptrs,
                           tc->plant_ptrs_size, &w->rng, tc->hooks);
}
static void tick_plant_metabolism(void *ctx, int32_t cell, uint8_t *plant,
                                  uint8_t *species, int32_t col,
                                  int32_t row, int16_t index) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    plant_metabolism(&w->loop_state, cell, plant, species, col, row, index,
                     tc->layers, tc->plant_ptrs, tc->plant_ptrs_size,
                     &w->rng, tc->hooks);
}
static void tick_tick_energy(void *ctx, uint8_t *member, uint8_t *species,
                             int32_t cell, int16_t index, int32_t x,
                             int32_t y) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    compute_tick_energy(&w->loop_state, member, species, cell, index, x, y,
                        tc->layers, tc->plant_ptrs, tc->plant_ptrs_size,
                        &w->rng, tc->hooks);
}
static uint8_t *tick_inner_of(void *ctx, uint8_t *member) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    long i = world_animal_index(w, member);
    return i < 0 ? NULL : w->animal_inner_model.data + (size_t)i * 58;
}
static uint8_t *tick_pollen_of(void *ctx, uint8_t *plant) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    long i = world_plant_index(w, plant);
    if (i < 0 || !w->plant_has_pollen.data[(size_t)i]) return NULL;
    return w->plant_pollen.data + (size_t)i * 10;
}
static uint8_t *tick_get_animal_species(void *ctx, int16_t index) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    return (index >= 0 && (size_t)index < w->zoo_protos.size)
               ? w->zoo_protos.data[(size_t)index].bytes
               : NULL;
}
static uint8_t *tick_get_plant_species(void *ctx, int16_t index) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    return (index >= 0 && (size_t)index < w->leaf_protos.size)
               ? w->leaf_protos.data[(size_t)index].bytes
               : NULL;
}
static uint8_t *tick_find_orgot_xy_species(void *ctx, int32_t x, int32_t y,
                                           uint8_t *species) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    int32_t cell = y * w->cols + x;
    int32_t i;
    uint16_t sp;
    uint8_t *member;
    if (cell < 0 || (size_t)cell >= w->animal_cell_index.size) return NULL;
    i = w->animal_cell_index.data[(size_t)cell];
    if (i < 0) return NULL;
    sp = w->animal_member_species.data[(size_t)i];
    if (sp >= w->zoo_protos.size ||
        w->zoo_protos.data[sp].bytes != species)
        return NULL;
    member = w->animal_member_model.data + (size_t)i * 0x26;
    return (member[8] & 1) ? member : NULL;
}
static uint8_t *tick_find_animal_at_cell(void *ctx, int32_t cell) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    int32_t i;
    uint8_t *member;
    if (cell < 0 || (size_t)cell >= w->animal_cell_index.size) return NULL;
    i = w->animal_cell_index.data[(size_t)cell];
    if (i < 0) return NULL;
    member = w->animal_member_model.data + (size_t)i * 0x26;
    return (member[8] & 1) ? member : NULL;
}
static void tick_forget_pollen(void *ctx, uint8_t *member) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    long pi = world_plant_index(w, member);
    long ai;
    if (pi >= 0) {
        uint16_t sp = w->plant_member_species.data[(size_t)pi];
        w->plant_has_pollen.data[(size_t)pi] = 0;
        memset(member + 0x18, 0, 4);
        /* Hunt 6: death (or birth) at this slot -- the alloc
         * scan hint for its species must not skip it. */
        if (sp < 32 && (size_t)pi < tc->alloc_hint[1][sp])
            tc->alloc_hint[1][sp] = (size_t)pi;
        return;
    }
    ai = world_animal_index(w, member);
    if (ai >= 0) {
        uint16_t sp = w->animal_member_species.data[(size_t)ai];
        w->animal_has_pollen.data[(size_t)ai] = 0;
        memset(member + 0x18, 0, 4);
        if (sp < 32 && (size_t)ai < tc->alloc_hint[0][sp])
            tc->alloc_hint[0][sp] = (size_t)ai;
    }
}
static void tick_forget_fathers(void *ctx, uint8_t *fathers_stuff) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    const uint8_t *base;
    const uint8_t *inner;
    // Argument is inner+0x1a; clear marker + side-record flag.
    if (!fathers_stuff) return;
    memset(fathers_stuff, 0, 4);
    base = w->animal_inner_model.data;
    inner = fathers_stuff - 0x1a;
    if (w->animal_inner_model.size != 0 && inner >= base &&
        inner < base + w->animal_inner_model.size) {
        size_t i = (size_t)(inner - base) / 58;
        if (i < w->animal_has_fathers.size)
            w->animal_has_fathers.data[i] = 0;
    }
}
// Session 6: lifted action bodies wired into the hooks.
// stub_* counters now count calls to the lifted bodies.
static uint8_t *tick_alloc_orgot_slot(void *ctx, bool is_plant,
                                      int16_t species_index,
                                      uint8_t *species, int32_t cell) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    size_t i;
    if (species_index < 0 || species_index >= 32 || !species) return NULL;
    if (is_plant) {
        /* Hunt 6: resume at the hint (see TickCtx); the slot
         * returned is still the first dead slot of this species. */
        i = tc->alloc_hint[1][species_index];
        if (i > w->plant_member_species.size) i = 0;
        for (; i < w->plant_member_species.size; ++i) {
            uint8_t *member = w->plant_member_model.data + i * 0x26;
            if (w->plant_member_species.data[i] ==
                    (uint16_t)species_index &&
                (member[8] & 1) == 0) {
                memset(member, 0, 0x26);
                memset(w->plant_pollen.data + i * 10, 0, 10);
                w->plant_has_pollen.data[i] = 0;
                w->plant_member_cell.data[i] = cell;
                tc->alloc_hint[1][species_index] = i;
                return member;
            }
        }
        i = w->plant_member_species.size;
        tc->alloc_hint[1][species_index] = i;
        sl_bytes_resize(&w->plant_member_model, (i + 1) * 0x26);
        sl_bytes_resize(&w->plant_pollen, (i + 1) * 10);
        SL_VEC_PUSH(w->plant_has_pollen, 0);
        SL_VEC_PUSH(w->plant_member_species, (uint16_t)species_index);
        SL_VEC_PUSH(w->plant_member_cell, cell);
        put_dword(species, 0, le32(species) + 1);
        return w->plant_member_model.data + i * 0x26;
    }
    i = tc->alloc_hint[0][species_index];
    if (i > w->animal_member_species.size) i = 0;
    for (; i < w->animal_member_species.size; ++i) {
        uint8_t *member = w->animal_member_model.data + i * 0x26;
        if (w->animal_member_species.data[i] == (uint16_t)species_index &&
            (member[8] & 1) == 0) {
            memset(member, 0, 0x26);
            memset(w->animal_inner_model.data + i * 58, 0, 58);
            memset(w->animal_pollen.data + i * 10, 0, 10);
            memset(w->animal_fathers.data + i * 34, 0, 34);
            w->animal_has_pollen.data[i] = 0;
            w->animal_has_fathers.data[i] = 0;
            if (cell >= 0 && (size_t)cell < w->animal_cell_index.size)
                w->animal_cell_index.data[(size_t)cell] = (int32_t)i;
            tc->alloc_hint[0][species_index] = i;
            return member;
        }
    }
    i = w->animal_member_species.size;
    tc->alloc_hint[0][species_index] = i;
    sl_bytes_resize(&w->animal_member_model, (i + 1) * 0x26);
    sl_bytes_resize(&w->animal_inner_model, (i + 1) * 58);
    sl_bytes_resize(&w->animal_pollen, (i + 1) * 10);
    sl_bytes_resize(&w->animal_fathers, (i + 1) * 34);
    SL_VEC_PUSH(w->animal_has_pollen, 0);
    SL_VEC_PUSH(w->animal_has_fathers, 0);
    SL_VEC_PUSH(w->animal_member_species, (uint16_t)species_index);
    put_dword(species, 0, le32(species) + 1);
    if (cell >= 0 && (size_t)cell < w->animal_cell_index.size)
        w->animal_cell_index.data[(size_t)cell] = (int32_t)i;
    return w->animal_member_model.data + i * 0x26;
}
static uint8_t *tick_pollen_of_any(void *ctx, uint8_t *member) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    long pi = world_plant_index(w, member);
    long ai;
    if (pi >= 0)
        return w->plant_has_pollen.data[(size_t)pi]
                   ? w->plant_pollen.data + (size_t)pi * 10
                   : NULL;
    ai = world_animal_index(w, member);
    if (ai >= 0)
        return w->animal_has_pollen.data[(size_t)ai]
                   ? w->animal_pollen.data + (size_t)ai * 10
                   : NULL;
    return NULL;
}
static uint8_t *tick_ensure_pollen(void *ctx, uint8_t *member) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    long pi = world_plant_index(w, member);
    long ai;
    if (pi >= 0) {
        size_t i = (size_t)pi;
        if (!w->plant_has_pollen.data[i]) {
            w->plant_has_pollen.data[i] = 1;
            memset(w->plant_pollen.data + i * 10, 0, 10);
            put_dword(member, 0x18, 1);
        }
        return w->plant_pollen.data + i * 10;
    }
    ai = world_animal_index(w, member);
    if (ai >= 0) {
        size_t i = (size_t)ai;
        if (!w->animal_has_pollen.data[i]) {
            w->animal_has_pollen.data[i] = 1;
            memset(w->animal_pollen.data + i * 10, 0, 10);
            put_dword(member, 0x18, 1);
        }
        return w->animal_pollen.data + i * 10;
    }
    return NULL;
}
static uint8_t *tick_fathers_of(void *ctx, uint8_t *member) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    long ai = world_animal_index(w, member);
    if (ai < 0 || !w->animal_has_fathers.data[(size_t)ai]) return NULL;
    return w->animal_fathers.data + (size_t)ai * 34;
}
static uint8_t *tick_ensure_fathers(void *ctx, uint8_t *member) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    long ai = world_animal_index(w, member);
    size_t i;
    if (ai < 0) return NULL;
    i = (size_t)ai;
    if (!w->animal_has_fathers.data[i]) {
        w->animal_has_fathers.data[i] = 1;
        memset(w->animal_fathers.data + i * 34, 0, 34);
        put_dword(w->animal_inner_model.data + i * 58, 0x1a, 1);
    }
    return w->animal_fathers.data + i * 34;
}
static void tick_forget_fathers_member(void *ctx, uint8_t *member) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    long ai = world_animal_index(w, member);
    size_t i;
    if (ai < 0) return;
    i = (size_t)ai;
    w->animal_has_fathers.data[i] = 0;
    memset(w->animal_inner_model.data + i * 58 + 0x1a, 0, 4);
}
static void tick_auto_speciate(void *ctx, uint8_t *member,
                               uint8_t *species) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    DailyIoOwner owner;
    ++w->stub_auto_speciate;
    // Session 7: _AutoSpeciate lifted (src/daily.c).  The
    // owner rebuilds cell indexes from the model; species
    // creation appends within reserved proto capacity.
    DailyIoOwner_init(&owner, w);
    auto_speciate(&owner.io, member, species);
    /* Hunt 6: member species were reassigned; alloc hints may
     * now skip a dead slot of its new species. */
    memset(tc->alloc_hint, 0, sizeof tc->alloc_hint);
    DailyIoOwner_sync_populations(&owner);
    DailyIoOwner_free(&owner);
    w->state.gNumAnimalSpecies = (int16_t)w->zoo_protos.size;
    w->state.gNumPlantSpecies = (int16_t)w->leaf_protos.size;
}
static uint8_t *tick_proto_inner_of(void *ctx, uint8_t *species) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    size_t i;
    for (i = 0; i < w->zoo_protos.size; ++i)
        if (w->zoo_protos.data[i].bytes == species)
            return w->zoo_proto_inner.data + i * 58;
    for (i = 0; i < w->leaf_protos.size; ++i)
        if (w->leaf_protos.data[i].bytes == species)
            return w->leaf_proto_inner.data + i * 58;
    return NULL;
}
static int16_t tick_try_birth(void *ctx, uint8_t *member, int32_t cell,
                              int32_t x, int32_t y,
                              int16_t species_index) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    (void)x;
    (void)y;
    ++w->stub_try_birth;
    return try_birth(&w->loop_state, member, cell, species_index,
                     tc->layers, &w->rng, tc->hooks);
}
static void tick_compute_gest_grow_energy(void *ctx, uint8_t *member,
                                          uint8_t *inner,
                                          int32_t fertile_age) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    compute_gest_grow_energy(&w->loop_state, member, 1, inner, fertile_age);
}
static void tick_set_common_state(void *ctx, uint8_t *member,
                                  uint8_t *inner, int32_t cell) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    set_common_state(&w->loop_state, member, inner, cell, tc->layers,
                     &w->rng, tc->hooks);
}
static void tick_check_plant_mutation(void *ctx, uint8_t *plant,
                                      uint8_t *species) {
    TickCtx *tc = (TickCtx *)ctx;
    check_plant_mutation(plant, species, tc->hooks);
}
static uint8_t *tick_drop_a_seed(void *ctx, int16_t species_index,
                                 int32_t x, int32_t y, uint8_t *species) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    ++w->stub_drop_seed;
    return drop_a_seed(&w->loop_state, species_index, x, y, species,
                       tc->layers, tc->plant_ptrs, tc->plant_ptrs_size,
                       tc->hooks);
}
static void tick_bring_seed_to_life(void *ctx, uint8_t *seed,
                                    uint8_t *species, int32_t x, int32_t y,
                                    uint8_t *parent) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    ++w->stub_bring_seed;
    bring_seed_to_life(&w->loop_state, seed, species, x, y, parent,
                       tc->layers, &w->rng, tc->hooks);
}
static void tick_try_plant_pollination(void *ctx, uint8_t *mate,
                                       uint8_t *plant, uint8_t *species) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    ++w->stub_pollinate;
    try_plant_pollination(&w->loop_state, mate, plant, species, &w->rng,
                          tc->hooks);
}
static void tick_give_seed_or_pollen(void *ctx, uint8_t *member,
                                     uint8_t *plant) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    ++w->stub_give_pollen;
    give_orgot_seed_or_pollen(&w->loop_state, member, plant,
                              w->loop_state.give_pollen_mode, &w->rng,
                              tc->hooks);
}
static void tick_try_to_eat_animal(void *ctx, uint8_t *member,
                                   int32_t cell, uint8_t *prey,
                                   int32_t prey_cell,
                                   int16_t prey_species, uint8_t dir) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    ++w->stub_eat;
    try_to_eat_animal(&w->loop_state, member, cell, prey, prey_cell,
                      prey_species, dir, tc->layers, &w->rng, tc->hooks);
}
static void tick_eat_a_plant(void *ctx, uint8_t *member, int32_t cell,
                             uint8_t *plant, int32_t plant_cell,
                             int16_t plant_species) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    (void)cell;
    ++w->stub_eat;
    eat_a_plant(&w->loop_state, member, plant, plant_cell, plant_species,
                tc->layers, tc->plant_ptrs, tc->plant_ptrs_size, &w->rng,
                tc->hooks);
}
static void tick_eat_a_seed(void *ctx, uint8_t *member, int32_t cell) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    ++w->stub_eat;
    eat_a_seed(&w->loop_state, member, cell, tc->layers, tc->plant_ptrs,
               tc->plant_ptrs_size, &w->rng, tc->hooks);
}
static void tick_eat_fruit(void *ctx, uint8_t *member, int32_t cell,
                           uint8_t *plant, int16_t plant_species) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    (void)cell;
    ++w->stub_eat;
    eat_fruit(&w->loop_state, member, plant, plant_species, &w->rng,
              tc->hooks);
}
static void tick_try_eating_nectar(void *ctx, uint8_t *member,
                                   int32_t cell, uint8_t *plant,
                                   int16_t plant_species) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    (void)cell;
    ++w->stub_eat;
    try_eating_nectar(&w->loop_state, member, plant, plant_species,
                      tc->layers, &w->rng, tc->hooks);
}
static void tick_eat_filter_food(void *ctx, uint8_t *member, int32_t cell,
                                 int32_t x, int32_t y) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    (void)cell;
    ++w->stub_eat;
    eat_filter_food(&w->loop_state, member, x, y, tc->layers, &w->rng,
                    tc->hooks);
}
static void tick_try_for_sex(void *ctx, uint8_t *member, int32_t cell,
                             int32_t x, int32_t y, uint8_t *species,
                             uint8_t *mate) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    (void)x;
    (void)y;
    ++w->stub_sex;
    try_for_sex(&w->loop_state, member, cell, species, mate, tc->layers,
                &w->rng, tc->hooks);
}
static void tick_share_food(void *ctx, uint8_t *member, uint8_t *mate,
                            uint8_t *species) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    (void)species;
    ++w->stub_share;
    share_food_transfer(member, mate, tc->hooks);
}

void World_set_carrot_input(World *self, bool still_down,
                            bool option_key, int mouse_x,
                            int mouse_y, int edit_origin_x,
                            int edit_origin_y, int tile_left,
                            int tile_top, bool dashboard_plant,
                            int dashboard_species,
                            bool hilite_valid, bool hilite_plant,
                            int hilite_species,
                            int32_t hilite_number) {
    if (!self) return;
    self->carrot.still_down = still_down;
    self->carrot.option_key = option_key;
    self->carrot.mouse_x = mouse_x;
    self->carrot.mouse_y = mouse_y;
    self->carrot.edit_origin_x = edit_origin_x;
    self->carrot.edit_origin_y = edit_origin_y;
    self->carrot.tile_left = tile_left;
    self->carrot.tile_top = tile_top;
    self->carrot.dashboard_plant = dashboard_plant;
    self->carrot.dashboard_species = dashboard_species;
    self->carrot.hilite_valid = hilite_valid;
    self->carrot.hilite_plant = hilite_plant;
    self->carrot.hilite_species = hilite_species;
    self->carrot.hilite_number = hilite_number;
}
/* Session 61: _ComputeTickEnergy carrot block 2:0x97ba.
 * While a button (or Insert/Space/Delete) is held, eligible
 * animals step toward the mouse instead of wander/approach/
 * flee.  Default target = dashboard-selected species (whole
 * species); Option/Ctrl = highlighted individual only.
 * Geometry: sign of mouse minus animal tile origin, with
 * only the positive in-tile range zeroed (asymmetry exact).
 * Returns true whenever the branch is entered (incl.
 * stand-still same-tile), so engine clears move flags. */
static bool tick_mouse_override(void *ctx, uint8_t *member,
                                uint8_t *inner, uint8_t *species);
static void tick_do_animal_move_nrg(void *ctx, int32_t cell,
                                    uint8_t *member, int32_t x, int32_t y,
                                    int16_t species_index) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    long ai;
    ++w->stub_move;
    do_animal_move_nrg(&w->loop_state, cell, member, x, y, species_index,
                       tc->layers, &w->rng, tc->hooks);
    ai = world_animal_index(w, member);
    if (ai >= 0) {
        const uint8_t *inner = w->animal_inner_model.data + (size_t)ai * 58;
        int32_t nx = inner[0] | (inner[1] << 8);
        int32_t new_cell = inner[2] * w->cols + nx;
        if (new_cell != cell) {
            if (cell >= 0 && (size_t)cell < w->animal_cell_index.size &&
                w->animal_cell_index.data[(size_t)cell] == ai)
                w->animal_cell_index.data[(size_t)cell] = -1;
            if (new_cell >= 0 &&
                (size_t)new_cell < w->animal_cell_index.size)
                w->animal_cell_index.data[(size_t)new_cell] = (int32_t)ai;
        }
    }
}

static bool tick_mouse_override(void *ctx, uint8_t *member,
                                uint8_t *inner, uint8_t *species) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    if (!w->carrot.still_down || !member || !inner) return false;
    int species_index = -1;
    for (size_t i = 0; i < w->zoo_protos.size; ++i)
        if (w->zoo_protos.data[i].bytes == species)
            species_index = (int)i;
    if (species_index < 0) return false;
    if (w->carrot.option_key) {
        if (!w->carrot.hilite_valid || w->carrot.hilite_plant ||
            w->carrot.hilite_species != species_index)
            return false;
        const int32_t number =
            (int32_t)((uint32_t)member[4] |
                      ((uint32_t)member[5] << 8) |
                      ((uint32_t)member[6] << 16) |
                      ((uint32_t)member[7] << 24));
        if (number != w->carrot.hilite_number) return false;
    } else {
        if (w->carrot.dashboard_plant ||
            w->carrot.dashboard_species != species_index)
            return false;
    }
    const int ax = inner[0] | (inner[1] << 8);
    const int ay = inner[2];
    int dx = w->carrot.mouse_x -
             ((ax - w->carrot.edit_origin_x) * 16 +
              w->carrot.tile_left);
    int dy = w->carrot.mouse_y -
             ((ay - w->carrot.edit_origin_y) * 16 +
              w->carrot.tile_top);
    if (dx >= 0 && dx < 16) dx = 0;
    if (dy >= 0 && dy < 16) dy = 0;
    if (dx == 0 && dy == 0) {
        inner[0x36] = 0;
        return true;
    }
    static const uint8_t kDir[3][3] = {
        {0, 7, 6}, {1, 0, 5}, {2, 3, 4}};
    const int sx = (dx > 0) - (dx < 0);
    const int sy = (dy > 0) - (dy < 0);
    inner[0x38] = kDir[sx + 1][sy + 1];
    inner[0x36] = 0x0c;
    tick_do_animal_move_nrg(tc, ay * w->cols + ax, member, ax, ay,
                            (int16_t)species_index);
    return true;
}

static void tick_set_turn_direction(void *ctx, uint8_t *member,
                                    uint8_t *inner) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    (void)member;
    ++w->stub_turn;
    set_turn_direction(&w->loop_state, inner, &w->rng);
}
static bool tick_cell_loop(void *ctx) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    return run_cell_loop(&w->loop_state, tc->layers, tc->plant_ptrs,
                         tc->plant_ptrs_size, (const SpeciesArray *)tc->leaf, &w->rng, tc->hooks);
}
static void tick_clear_cell_bits(void *ctx) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    SlBytes *cell_lo = World_layer(w, kCellLo);
    clear_cell_lo_bits(cell_lo->data, cell_lo->size, w->state.gNumCells);
}
static bool tick_animal_tick_loop(void *ctx) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    return run_animal_loop(&w->loop_state, tc->layers, (const SpeciesArray *)tc->zoo,
                           (MemberListNode *const (*)[32])tc->heads,
                           false, &w->rng, tc->hooks);
}
static bool tick_animal_daily_loop(void *ctx) {
    TickCtx *tc = (TickCtx *)ctx;
    World *w = tc->w;
    return run_animal_loop(&w->loop_state, tc->layers, (const SpeciesArray *)tc->zoo,
                           (MemberListNode *const (*)[32])tc->heads,
                           true, &w->rng, tc->hooks);
}

/* Daily-block hook captures (was lambdas capturing this/owner/n).
 * Lives on World_run_tick's stack for the daily block only. */
typedef struct {
    World *w;
    DailyIoOwner *owner;
    int32_t n;
} DailyTickCtx;

static void daily_move_food(void *ctx) {
    DailyTickCtx *dc = (DailyTickCtx *)ctx;
    World *w = dc->w;
    MoveFoodIO io;
    MoveFoodIO_init(&io);
    io.pres = World_layer(w, kCellHi1)->data;
    io.cell_lo = World_layer(w, kCellLo)->data;
    io.num_cells = dc->n;
    io.cols = w->cols;
    io.rows = w->rows;
    io.roving_food_sources = &w->state.gRovingFoodSources;
    io.draw_all_map_cells = &w->state.gDrawAllMapCells;
    io.draw_all_edit_tiles = &w->state.gDrawAllEditTiles;
    move_food(&io, &w->rng);
}
static void daily_collect_garbage(void *ctx, bool is_animal, int16_t index,
                                  uint8_t *proto) {
    /* _CollectGarbage (4:0x5a4c) frees leading all-dead member
     * blocks in the original and drops proto capacity (proto+0)
     * by their slot counts; the freed blocks are unlinked, so
     * each is subtracted exactly once.  The World model retains
     * flat member slots for birth/populate reuse and frees
     * nothing here, so capacity -- defined in this model as the
     * retained-slot count per species -- must not move either.
     * The previous wiring rebuilt the block list from the
     * retained slots and subtracted it again every year,
     * driving capacity negative for extinct species (session 19
     * soak: SIMOFFIC capacity -1 by tick 1500, -2 by 2000).
     * collect_garbage() itself (daily.c) is the faithful pure
     * core and stays for callers that really free blocks. */
    (void)ctx;
    (void)is_animal;
    (void)index;
    (void)proto;
}
void World_run_tick(World *self) {
    World *w = self;
    const int32_t n = World_num_cells(w);
    EngineLoopState *ls;
    CellLayers layers;
    SpeciesArray leaf;
    SpeciesArray zoo;
    uint8_t **plant_ptrs;
    MemberListNode *nodes;
    size_t nodes_size = 0, nodes_cap = 0;
    MemberListNode *heads[32];
    EngineLoopHooks hooks;
    EngineHooks engine_hooks;
    TickCtx tc;
    size_t i;
    if (n <= 0) return;
    // _Dawdle iteration order (notes/biogamerec.md): gTime++ first,
    // _DoDayCalculation, daily block iff gTimeOfDay==0, then engine.
    ++w->ticks_run;
    w->state.gTime = w->state.gTime == 2147483647
                         ? -2147483647 - 1
                         : w->state.gTime + 1;
    do_day_calculation(&w->state);
    // Reserve proto capacity so _AutoSpeciate species creation
    // during the engine cannot reallocate protos under live
    // species pointers.
    SL_VEC_RESERVE(w->zoo_protos, 32);
    SL_VEC_RESERVE(w->leaf_protos, 32);
    SL_VEC_RESERVE(w->zoo_proto_inner, 32 * 58);
    SL_VEC_RESERVE(w->leaf_proto_inner, 32 * 58);
    // _Dawdle poacher dozer chance, before the daily block.
    if (w->state.gPoacherInProgress != 0 &&
        ((uint16_t)SimRng_random(&w->rng) & 0x7f) < 0x32) {
        DailyIoOwner owner;
        DailyIoOwner_init(&owner, w);
        do_dozer(&owner.io);
        DailyIoOwner_sync_populations(&owner);
        DailyIoOwner_free(&owner);
    }
    if (w->state.gTimeOfDay == 0) {
        // Session 7: daily-block bodies wired (disasters,
        // soil/climate, census dispatch, reaper kills).
        // Session 10/12: adjust/scramble/evaluation wired via
        // make_daily_hooks, scramble randomize/populate on
        // World-backed initialize storage.
        DailyIoOwner owner;
        DailyContext ctx;
        DailyHooks hooks_daily;
        DailyTickCtx dc;
        DailyIoOwner_init(&owner, w);
        DailyContext_init(&ctx);
        ctx.state = &w->state;
        ctx.rng = &w->rng;
        ctx.weather = &w->weather;
        ctx.sound_count = &w->sound_count;
        ctx.zoo = (const DailyProtoArray *)&owner.io.zoo;
        ctx.leaf = (const DailyProtoArray *)&owner.io.leaf;
        ctx.bio = w->has_bio ? &w->bio : NULL;
        ctx.species_stats_day.fn = daily_species_stats_day_cb;
        ctx.species_stats_day.ctx = &owner.io;
        hooks_daily = make_daily_hooks(&owner.io);
        dc.w = w;
        dc.owner = &owner;
        dc.n = n;
        hooks_daily.move_food.fn = daily_move_food;
        hooks_daily.move_food.ctx = &dc;
        hooks_daily.collect_garbage.fn = daily_collect_garbage;
        hooks_daily.collect_garbage.ctx = &dc;
        run_daily_block(&ctx, &hooks_daily);
        DailyIoOwner_sync_populations(&owner);
        DailyIoOwner_free(&owner);
    }
    ls = &w->loop_state;
    // Sync segment-14 globals from SimState/weather.  Neighbourhood
    // scratch (notably the plant edge byte, which the original never
    // zeroes in _GetPlantNeighborhood) and backbone stats persist
    // across ticks; host pointers are cleared (World may have been
    // copied/moved since the last tick).
    ls->time_of_day = w->state.gTimeOfDay;
    ls->day = w->state.gDay;
    ls->day_of_season = w->state.gDayOfSeason;
    ls->the_season = w->state.gTheSeason;
    ls->num_cells = n;
    ls->ticks_per_day = (uint16_t)w->state.gTicksPerDay;
    ls->cols = w->cols;
    ls->cols_m1 = w->cols - 1;
    ls->cols_p1 = w->cols + 1;
    ls->rows_m1 = w->rows - 1;
    ls->cols_exp = 0;
    while ((1 << (ls->cols_exp + 1)) <= w->cols) ++ls->cols_exp;
    ls->life_span_exp = (uint8_t)w->state.gLifeSpanExp;
    ls->days_per_year_exp = (uint8_t)w->state.gDaysPerYearExp;
    ls->ticks_per_day_exp = (uint8_t)w->state.gTicksPerDayExp;
    ls->shifted_temp = w->weather.shifted_temp;
    ls->shifted_rain = w->weather.shifted_rain;
    ls->year_temp = w->weather.year_temp_factor;
    ls->year_rain = w->weather.year_rain_factor;
    ls->sun_krill_odds = (uint16_t)w->weather.sun_krill_odds;
    ls->trail_redraw = (uint8_t)w->state.gTrailRedraw;
    ls->music_on = w->state.gMusicOn;
    ls->erosion_factor = w->state.gErosionFactor;
    ls->last_birth_err = 0;
    ls->bg_rad_long_val = w->state.gBgRadLongVal;
    ls->bg_plant_rad_long_val = w->state.gBgPlantRadLongVal;
    ls->hilite_orgot = NULL;
    ls->sim_tick_animal_ptr = NULL;
    ls->toxin_health_cost = w->state.gToxinHealthCost;
    ls->old_age_health_cost = w->state.gOldAgeHealthCost;
    ls->crowding_health_cost = w->state.gCrowdingHealthCost;
    ls->plague_health_cost = w->state.gPlagueHealthCost;
    ls->plague_or_std = w->state.gPlagueOrSTDInProgress;
    ls->std_in_progress = w->state.gSTDInProgress;
    memcpy(ls->direction_bit_table, w->state.gDirectionBitTable,
           sizeof ls->direction_bit_table);
    ls->plant_toxin_cost = (uint16_t)w->state.gPlantToxinHealthCost;
    ls->plant_food_factor = (uint8_t)w->state.gPlantFoodFactor;
    ls->plant_evap_factor = (uint8_t)w->state.gPlantEvapFactor;
    ls->sun_factor = (uint16_t)w->weather.sun_factor;
    ls->water_sun_factor = (uint16_t)w->weather.water_sun_factor;
    ls->max_plant_health_gain = w->state.gMaxPlantHealthGain;
    ls->no_sprout_health_loss = (uint16_t)w->state.gNoSproutHealthLoss;
    ls->show_extinction = w->state.gShowExtinction;
    ls->smitten = w->state.gSmitten;
    ls->healing_cost_exp = (uint8_t)w->state.gHealingCostExp;
    ls->growth_units_per_tick = (uint8_t)w->state.gGrowthUnitsPerTick;
    ls->growth_units_no_inc = (uint16_t)w->state.gGrowthUnitsNoInc;
    ls->drop_seed_tick_odds = (uint16_t)w->state.gDropSeedTickOdds;
    ls->life_ops_tool = w->state.gLifeOpsTool;
    ls->life_ops_tool_on = w->state.gLifeOpsToolOn;
    ls->drive_hilite_orgot = w->state.gDriveHiliteOrgot;
    ls->option_key = w->state.gOptionKey;
    // Session 6 action-body globals.
    ls->animal_food_value_exp = (uint8_t)w->state.gAnimalFoodValueExp;
    ls->plant_food_value_exp = (uint8_t)w->state.gPlantFoodValueExp;
    ls->seeds_food_value_exp = (uint8_t)w->state.gSeedsFoodValueExp;
    ls->filter_food_value_exp = (uint8_t)w->state.gFilterFoodValueExp;
    ls->nectar_food_value_exp = (uint8_t)w->state.gNectarFoodValueExp;
    ls->fruit_food_value_exp = (uint8_t)w->state.gFruitFoodValueExp;
    ls->fly_cost = w->state.gFlyCost;
    ls->walk_cost = w->state.gWalkCost;
    ls->climb_cost = w->state.gClimbCost;
    ls->swim_cost = w->state.gSwimCost;
    ls->walk_up_cost = w->state.gWalkUpCost;
    memcpy(ls->move_mode_nrg, w->state.gMoveModeNRG,
           sizeof ls->move_mode_nrg);
    memcpy(ls->d_loss, w->state.gDLoss, sizeof ls->d_loss);
    memcpy(ls->a_loss, w->state.gALoss, sizeof ls->a_loss);
    ls->tall_walls = w->state.gTallWalls;
    ls->gestation_cost_exp = w->state.gGestationCostExp;
    ls->growth_cost_exp = (uint8_t)w->state.gGrowthCostExp;
    ls->mutation_exp = w->state.gMutationExp;
    ls->replicate_sloppy = w->state.gReplicateSloppy;
    ls->replicate_error_offset = w->state.gReplicateErrorOffset;
    ls->auto_speciate_on = w->state.gAutoSpeciateOn;
    ls->use_alternate_ga = w->state.gUseAlternateGA;
    ls->num_cross_overs = w->state.gNumCrossOvers;
    ls->num_plant_species = w->state.gNumPlantSpecies;
    ls->num_animal_species = w->state.gNumAnimalSpecies;
    memcpy(ls->meat_gene_order, w->state.gMeatGeneOrder,
           sizeof ls->meat_gene_order);
    memcpy(ls->leaf_gene_order, w->state.gLeafGeneOrder,
           sizeof ls->leaf_gene_order);
    ls->selected_scenario = w->state.gTheSelectedScenario;
    for (i = 0; i < 32; ++i)
        ls->krill_pred_stats[i] =
            (int32_t)((uint16_t)w->state.gKrillPredStats[2 * i] |
                      ((uint32_t)(uint16_t)
                           w->state.gKrillPredStats[2 * i + 1]
                       << 16));
    ls->death_extra = 0;
    ls->kill_make_bones = true;
    ls->kill_sound = true;
    // Reserve slot capacity so birth/seed appends during the tick
    // cannot reallocate the flat model and invalidate the member
    // pointers taken below (plant_ptrs, member-list nodes).
    {
        const size_t extra = 16384;
        if (w->plant_member_model.cap <
            w->plant_member_model.size + extra * 0x26)
            SL_VEC_RESERVE(w->plant_member_model,
                           (w->plant_member_species.size + extra) * 0x26);
        if (w->animal_member_model.cap <
            w->animal_member_model.size + extra * 0x26)
            SL_VEC_RESERVE(w->animal_member_model,
                           (w->animal_member_species.size + extra) * 0x26);
        if (w->animal_inner_model.cap <
            w->animal_inner_model.size + extra * 58)
            SL_VEC_RESERVE(w->animal_inner_model,
                           (w->animal_member_species.size + extra) * 58);
        if (w->plant_pollen.cap < w->plant_pollen.size + extra * 10)
            SL_VEC_RESERVE(w->plant_pollen,
                           (w->plant_member_species.size + extra) * 10);
        if (w->animal_pollen.cap < w->animal_pollen.size + extra * 10)
            SL_VEC_RESERVE(w->animal_pollen,
                           (w->animal_member_species.size + extra) * 10);
        if (w->animal_fathers.cap < w->animal_fathers.size + extra * 34)
            SL_VEC_RESERVE(w->animal_fathers,
                           (w->animal_member_species.size + extra) * 34);
        if (w->plant_member_species.cap <
            w->plant_member_species.size + extra)
            SL_VEC_RESERVE(w->plant_member_species,
                           w->plant_member_species.size + extra);
        if (w->plant_member_cell.cap < w->plant_member_cell.size + extra)
            SL_VEC_RESERVE(w->plant_member_cell,
                           w->plant_member_cell.size + extra);
        if (w->animal_member_species.cap <
            w->animal_member_species.size + extra)
            SL_VEC_RESERVE(w->animal_member_species,
                           w->animal_member_species.size + extra);
        if (w->plant_has_pollen.cap < w->plant_has_pollen.size + extra)
            SL_VEC_RESERVE(w->plant_has_pollen,
                           w->plant_has_pollen.size + extra);
        if (w->animal_has_pollen.cap < w->animal_has_pollen.size + extra)
            SL_VEC_RESERVE(w->animal_has_pollen,
                           w->animal_has_pollen.size + extra);
        if (w->animal_has_fathers.cap < w->animal_has_fathers.size + extra)
            SL_VEC_RESERVE(w->animal_has_fathers,
                           w->animal_has_fathers.size + extra);
    }

    CellLayers_init(&layers);
    layers.pres.p = World_layer(w, kCellHi1)->data;  // _gPresPtr alias
    layers.pres.n =
        sl_min_sz(World_layer(w, kCellHi1)->size, (size_t)n);
    layers.cell_lo.p = World_layer(w, kCellLo)->data;
    layers.cell_lo.n = sl_min_sz(World_layer(w, kCellLo)->size, (size_t)n);
    layers.plant_cell.p = World_layer(w, kPlantCell)->data;
    layers.plant_cell.n =
        sl_min_sz(World_layer(w, kPlantCell)->size, (size_t)n);
    layers.animal_cell.p = World_layer(w, kAnimalCell)->data;
    layers.animal_cell.n =
        sl_min_sz(World_layer(w, kAnimalCell)->size, (size_t)n);
    layers.trail.p = World_layer(w, kTrailCell)->data;
    layers.trail.n = sl_min_sz(World_layer(w, kTrailCell)->size, (size_t)n);

    memset(leaf, 0, sizeof leaf);
    memset(zoo, 0, sizeof zoo);
    for (i = 0; i < w->leaf_protos.size && i < 32; ++i)
        leaf[i] = w->leaf_protos.data[i].bytes;
    for (i = 0; i < w->zoo_protos.size && i < 32; ++i)
        zoo[i] = w->zoo_protos.data[i].bytes;

    plant_ptrs = (uint8_t **)sl_calloc((size_t)n, sizeof *plant_ptrs);
    for (i = 0; i < w->plant_member_species.size; ++i) {
        int32_t cell = w->plant_member_cell.data[i];
        uint8_t *member = w->plant_member_model.data + i * 0x26;
        if ((member[8] & 1) && cell >= 0 && cell < n)
            plant_ptrs[(size_t)cell] = member;
    }

    SL_VEC_CLEAR(w->animal_cell_index);
    SL_VEC_RESIZE(w->animal_cell_index, (size_t)n);
    for (i = 0; i < w->animal_cell_index.size; ++i)
        w->animal_cell_index.data[i] = -1;
    for (i = 0; i < w->animal_member_species.size; ++i) {
        uint8_t *member = w->animal_member_model.data + i * 0x26;
        const uint8_t *inner;
        int32_t ix, cell;
        if (!(member[8] & 1)) continue;
        inner = w->animal_inner_model.data + i * 58;
        ix = inner[0] | (inner[1] << 8);
        cell = inner[2] * w->cols + ix;
        if (cell >= 0 && cell < n)
            w->animal_cell_index.data[(size_t)cell] = (int32_t)i;
    }

    // One MemberListNode per contiguous run of a species: loaded
    // animals form one run per species; newborns appended during
    // earlier ticks form later runs of their species.
    nodes = NULL;
    memset(heads, 0, sizeof heads);
    {
        MemberListNode *tails[32];
        size_t run;
        memset(tails, 0, sizeof tails);
        i = 0;
        while (i < w->animal_member_species.size) {
            size_t begin = i;
            uint16_t sp = w->animal_member_species.data[i];
            MemberListNode node;
            while (i < w->animal_member_species.size &&
                   w->animal_member_species.data[i] == sp)
                ++i;
            if (sp >= 32) continue;
            MemberListNode_init(&node);
            node.next = NULL;
            node.count = (int16_t)(i - begin);
            node.members = w->animal_member_model.data + begin * 0x26;
            if (nodes_size == nodes_cap) {
                nodes_cap = nodes_cap ? nodes_cap * 2 : 16;
                nodes = (MemberListNode *)sl_realloc(
                    nodes, nodes_cap * sizeof *nodes);
            }
            nodes[nodes_size++] = node;
        }
        // Link after the vector is complete (stable addresses).
        run = 0;
        i = 0;
        while (i < w->animal_member_species.size) {
            uint16_t sp = w->animal_member_species.data[i];
            MemberListNode *node;
            while (i < w->animal_member_species.size &&
                   w->animal_member_species.data[i] == sp)
                ++i;
            if (sp >= 32) continue;
            node = &nodes[run++];
            if (tails[sp])
                tails[sp]->next = node;
            else
                heads[sp] = node;
            tails[sp] = node;
        }
    }

    EngineLoopHooks_init(&hooks);
    memset(tc.alloc_hint, 0, sizeof tc.alloc_hint);
    tc.w = w;
    tc.layers = &layers;
    tc.plant_ptrs = plant_ptrs;
    tc.plant_ptrs_size = (size_t)n;
    tc.hooks = &hooks;
    tc.leaf = &leaf;
    tc.zoo = &zoo;
    tc.heads = &heads;
    tc.n = n;
#define TICK_HOOK(field, fnname)        \
    do {                                \
        hooks.field.fn = fnname;        \
        hooks.field.ctx = &tc;          \
    } while (0)
    TICK_HOOK(death_in_species, tick_death_in_species);
    TICK_HOOK(kill_off_orgot, tick_kill_off_orgot);
    hooks.frame_dirty.fn = noop_frame_dirty;
    hooks.frame_dirty.ctx = NULL;
    TICK_HOOK(sprout_plant, tick_sprout_plant);
    TICK_HOOK(drop_leaves, tick_drop_leaves);
    TICK_HOOK(plant_metabolism, tick_plant_metabolism);
    TICK_HOOK(tick_energy, tick_tick_energy);
    TICK_HOOK(inner_of, tick_inner_of);
    TICK_HOOK(pollen_of, tick_pollen_of);
    TICK_HOOK(get_animal_species, tick_get_animal_species);
    TICK_HOOK(get_plant_species, tick_get_plant_species);
    TICK_HOOK(find_orgot_xy_species, tick_find_orgot_xy_species);
    TICK_HOOK(find_animal_at_cell, tick_find_animal_at_cell);
    TICK_HOOK(forget_pollen, tick_forget_pollen);
    TICK_HOOK(forget_fathers, tick_forget_fathers);
    TICK_HOOK(alloc_orgot_slot, tick_alloc_orgot_slot);
    TICK_HOOK(pollen_of_any, tick_pollen_of_any);
    TICK_HOOK(ensure_pollen, tick_ensure_pollen);
    TICK_HOOK(fathers_of, tick_fathers_of);
    TICK_HOOK(ensure_fathers, tick_ensure_fathers);
    TICK_HOOK(forget_fathers_member, tick_forget_fathers_member);
    TICK_HOOK(auto_speciate, tick_auto_speciate);
    TICK_HOOK(proto_inner_of, tick_proto_inner_of);
    TICK_HOOK(try_birth, tick_try_birth);
    TICK_HOOK(compute_gest_grow_energy, tick_compute_gest_grow_energy);
    TICK_HOOK(set_common_state, tick_set_common_state);
    TICK_HOOK(check_plant_mutation, tick_check_plant_mutation);
    wire_history_and_consistency(w, &hooks);
    hooks.begin_song.fn = pres_engine_begin_song;
    hooks.begin_song.ctx = w;
    hooks.pop_verification.fn = noop_void;
    hooks.pop_verification.ctx = NULL;
    hooks.forget_animal_stuff.fn = noop_member;
    hooks.forget_animal_stuff.ctx = NULL;
    hooks.unhilite_orgot.fn = noop_void;
    hooks.unhilite_orgot.ctx = NULL;
    hooks.show_disaster_dialog.fn = pres_engine_dialog;
    hooks.show_disaster_dialog.ctx = w;
    hooks.show_general_dialog.fn = noop_void;
    hooks.show_general_dialog.ctx = NULL;
    hooks.play_sound.fn = pres_engine_play_sound;
    hooks.play_sound.ctx = w;
    hooks.service_song.fn = pres_engine_service_song;
    hooks.service_song.ctx = w;
    hooks.dump_orgot_sex_data.fn = noop_dump;
    hooks.dump_orgot_sex_data.ctx = NULL;
    TICK_HOOK(drop_a_seed, tick_drop_a_seed);
    TICK_HOOK(bring_seed_to_life, tick_bring_seed_to_life);
    TICK_HOOK(try_plant_pollination, tick_try_plant_pollination);
    TICK_HOOK(give_seed_or_pollen, tick_give_seed_or_pollen);
    TICK_HOOK(try_to_eat_animal, tick_try_to_eat_animal);
    TICK_HOOK(eat_a_plant, tick_eat_a_plant);
    TICK_HOOK(eat_a_seed, tick_eat_a_seed);
    TICK_HOOK(eat_fruit, tick_eat_fruit);
    TICK_HOOK(try_eating_nectar, tick_try_eating_nectar);
    TICK_HOOK(eat_filter_food, tick_eat_filter_food);
    TICK_HOOK(try_for_sex, tick_try_for_sex);
    TICK_HOOK(share_food, tick_share_food);
    TICK_HOOK(do_animal_move_nrg, tick_do_animal_move_nrg);
    TICK_HOOK(set_turn_direction, tick_set_turn_direction);
#undef TICK_HOOK
    hooks.mouse_override.fn = tick_mouse_override;
    hooks.mouse_override.ctx = &tc;

    EngineHooks_init(&engine_hooks);
    engine_hooks.cell_loop.fn = tick_cell_loop;
    engine_hooks.cell_loop.ctx = &tc;
    engine_hooks.clear_cell_bits.fn = tick_clear_cell_bits;
    engine_hooks.clear_cell_bits.ctx = &tc;
    engine_hooks.animal_tick_loop.fn = tick_animal_tick_loop;
    engine_hooks.animal_tick_loop.ctx = &tc;
    engine_hooks.animal_daily_loop.fn = tick_animal_daily_loop;
    engine_hooks.animal_daily_loop.ctx = &tc;
    run_sim_life_engine(&w->state, &engine_hooks);

    free(plant_ptrs);
    free(nodes);

    // _Dawdle fire step, after the engine: every
    // ((gTicksPerDay+1)>>2) ticks while a fire is in progress;
    // _CheckIfFireOut on the daily tick.
    if (w->state.gFireInProgress != 0) {
        const int32_t period = (w->state.gTicksPerDay + 1) >> 2;
        if (period > 0 && w->state.gTimeOfDay % period == 0) {
            DailyIoOwner owner;
            DailyIoOwner_init(&owner, w);
            do_fire(&owner.io);
            if (w->state.gTimeOfDay == 0)
                daily_check_if_fire_out(&owner.io);
            DailyIoOwner_sync_populations(&owner);
            DailyIoOwner_free(&owner);
        }
    }

    for (i = 0; i < 32; ++i) {
        w->state.gKrillPredStats[2 * i] =
            (int16_t)(ls->krill_pred_stats[i] & 0xffff);
        w->state.gKrillPredStats[2 * i + 1] =
            (int16_t)(((uint32_t)ls->krill_pred_stats[i] >> 16) & 0xffff);
    }
    w->state.gPlantPopulation = ls->plant_population;
    w->state.gAnimalPopulation = ls->animal_population;
    w->state.gWorldPopulation = ls->world_population;
    w->cells_visited = ls->stat_cells_visited;
    w->trail_cleared = ls->stat_trail_cleared;
    w->krill_gate_draws = ls->stat_krill_gate_draws;
    w->krill_steps = ls->stat_krill_steps;
    w->last_animal_start_species = ls->last_animal_start_species;
}

void World_run_ticks(World *self, int64_t n) {
    int64_t i;
    for (i = 0; i < n; ++i) World_run_tick(self);
}

bool World_apply_disaster_command(World *self, int id,
                                  bool turning_on) {
    DailyIoOwner owner;
    DailyWorldIO *io;
    if (World_num_cells(self) <= 0) return false;
    DailyIoOwner_init(&owner, self);
    io = &owner.io;
    switch (id) {
        case 0x888:
            if (turning_on) start_the_plague(io);
            else end_the_plague(io);
            break;
        case 0x7f4:
            if (turning_on) start_the_std(io);
            else end_the_std(io);
            break;
        case 0x884:
            if (turning_on) daily_start_heat_wave(io);
            else daily_end_heat_wave(io);
            break;
        case 0x88c:
            if (turning_on) daily_start_cold_wave(io);
            else daily_end_cold_wave(io);
            break;
        case 0x885:
            if (turning_on) start_flood(io);
            else daily_end_of_flood(io);
            break;
        case 0x886:
            if (turning_on) start_drought(io);
            else daily_end_of_drought(io);
            break;
        case 0x882:
            if (turning_on) {
                /* _DoCommandB fire count: option key held ->
                 * (QRandom & 0xff) + 0x1f, else (QRandom & 7)
                 * + 1. */
                const uint16_t roll =
                    (uint16_t)SimRng_q_random(&self->rng);
                start_a_fire(io, self->state.gOptionKey == 1
                                     ? (roll & 0xff) + 0x1f
                                     : (roll & 7) + 1);
            } else {
                extinguish_fires(io);
            }
            break;
        case 0x866:
            if (turning_on) start_dozer(io);
            else end_dozer(io);
            break;
        case 0x841:
            do_comet_strike(io);
            break;
        case 0x843:
            teleport_disaster(io);
            break;
        default:
            DailyIoOwner_free(&owner);
            return false;
    }
    DailyIoOwner_sync_populations(&owner);
    DailyIoOwner_free(&owner);
    return true;
}

/* ---- Species storage public entry points (session 12) ------- */
bool World_set_species_tile_bank(World *self, const uint8_t *bank,
                                 int32_t tiles) {
    if (!self || tiles < 0 || tiles > 65536 ||
        (tiles > 0 && !bank))
        return false;
    sl_bytes_clear(&self->species_tile_bank);
    if (tiles > 0)
        sl_bytes_append(&self->species_tile_bank, bank,
                        (size_t)tiles * 128);
    self->species_tile_bank_tiles = tiles;
    return true;
}
bool World_read_species_tile_bank(const World *self, uint8_t *dst,
                                  int32_t tiles) {
    if (!self || !dst || tiles <= 0 ||
        self->species_tile_bank_tiles < tiles ||
        self->species_tile_bank.size < (size_t)tiles * 128)
        return false;
    memcpy(dst, self->species_tile_bank.data, (size_t)tiles * 128);
    return true;
}
uint8_t *World_initialize_species(World *self, bool is_animal,
                                  int16_t index, const char *name) {
    DailyIoOwner owner;
    Proto1012Vec *protos;
    bool append;
    uint8_t *proto;
    if (!self || World_num_cells(self) <= 0) return NULL;
    protos = is_animal ? &self->zoo_protos : &self->leaf_protos;
    append = index >= 0 && (size_t)index == protos->size;
    DailyIoOwner_init(&owner, self);
    proto = owner_initialize_species(&owner, is_animal, index, name);
    if (proto && append) {
        /* is_new caller duty (randomize_tail does the same). */
        int16_t *count = is_animal ? &self->state.gNumAnimalSpecies
                                   : &self->state.gNumPlantSpecies;
        if (*count < index + 1) *count = (int16_t)(index + 1);
    }
    DailyIoOwner_sync_populations(&owner);
    DailyIoOwner_free(&owner);
    return proto;
}
int32_t World_free_one_species(World *self, bool is_animal,
                               int16_t index) {
    DailyIoOwner owner;
    Proto1012Vec *protos;
    int32_t killed;
    if (!self || World_num_cells(self) <= 0) return -1;
    protos = is_animal ? &self->zoo_protos : &self->leaf_protos;
    if (index < 0 || (size_t)index >= protos->size) return -1;
    DailyIoOwner_init(&owner, self);
    killed = owner_free_one_species_impl(
        &owner, is_animal, index, protos->data[index].bytes);
    DailyIoOwner_sync_populations(&owner);
    DailyIoOwner_free(&owner);
    return killed;
}
void World_scramble_extinct_species(World *self) {
    DailyIoOwner owner;
    if (!self || World_num_cells(self) <= 0) return;
    world_reserve_species_storage(self);
    DailyIoOwner_init(&owner, self);
    scramble_extinct_species(&owner.io, 0);
    DailyIoOwner_sync_populations(&owner);
    DailyIoOwner_free(&owner);
    /* Species counts are bumped by randomize_tail's is_new
     * path, exactly as in the daily-block call. */
}


void World_fill_up_random_species(World *self, int count) {
    if (!self || World_num_cells(self) <= 0) return;
    if (count > 0x20) count = 0x20;
    if (count < 0) count = 0;
    SimState *s = &self->state;
    world_reserve_species_storage(self);
    DailyIoOwner owner;
    DailyIoOwner_init(&owner, self);
    DailyWorldIO *io = &owner.io;
    if (s->gDoPlantMutants != 0) {
        for (int i = 0; i < count; ++i)
            if (!io->leaf[i])
                randomize_plant_species(io, (int16_t)i, true);
    }
    if (s->gDoAnimalMutants != 0) {
        for (int i = 0; i < count; ++i) {
            if (s->gLastError != 0) break;
            if (!io->zoo[i])
                randomize_animal_species(io, (int16_t)i, true);
        }
    }
    static const int8_t kSizeIndex[17] = {
        0, 1, -1, -1, 2, -1, -1, -1, -1,
        -1, -1, -1, -1, -1, -1, -1, 3,
    };
    for (int i = 0; i < count; ++i) {
        if (s->gLastError != 0) break;
        for (int kind = 0; kind < 2; ++kind) {
            const bool is_animal = kind == 1;
            if (is_animal ? s->gDoAnimalMutants == 0
                          : s->gDoPlantMutants == 0)
                continue;
            uint8_t *proto = is_animal ? io->zoo[i] : io->leaf[i];
            if (!proto) continue;
            const int32_t pop = (int32_t)(
                proto[4] | (proto[5] << 8) | (proto[6] << 16) |
                ((uint32_t)proto[7] << 24));
            if (pop != 0) continue;
            if (s->gWorldSize >= 0 && s->gWorldSize <= 0x10 &&
                kSizeIndex[s->gWorldSize] >= 0)
                s->gPopulatePlaceNumber = s->gDefsWords
                    [(is_animal ? 46 : 42) +
                     kSizeIndex[s->gWorldSize]];
            s->gPopulateGrouping =
                (SimRng_q_random(&self->rng) & 1) == 0 ? 10 : 9;
            s->gPopulatePlacement =
                is_animal
                    ? ((proto[0x4c] & 0xf) == 4 ? 0x13 : 0x12)
                    : ((proto[0x4a] & 0x30) == 0 ? 0x13 : 0x12);
            s->gSelectedOrgot = proto[1000];
            s->gTotalNumPopulated = 0;
            s->gTotalNumRequested = s->gPopulatePlaceNumber;
            populate(io, s->gPopulatePlaceNumber, is_animal,
                     (int16_t)proto[1000]);
        }
    }
    s->gLastError = 0;
    DailyIoOwner_sync_populations(&owner);
    DailyIoOwner_free(&owner);
    s->gRedrawCensus = 1;
    s->gRedrawDashboard = 1;
    s->gDrawAllMapCells = 1;
    s->gDrawAllEditTiles = 1;
}

/* Session 27: Populate dialog through the proper member model
 * (owner_add_one: slot alloc/reuse, genome, cell layers, proto
 * counts, IDs).  placement 0x12 land / 0x13 water / 0x18 any;
 * grouping 9 = clustered around first placed cell, 10 scattered.
 * Returns members placed. */
int World_populate_species(World *self, bool is_animal, int species,
                           int count, int placement, int grouping) {
    if (!self || count <= 0 || World_num_cells(self) <= 0) return 0;
    Proto1012Vec *protos = is_animal ? &self->zoo_protos
                                     : &self->leaf_protos;
    if (species < 0 || (size_t)species >= protos->size) return 0;
    if (count > 400) count = 400;
    world_reserve_species_storage(self);
    DailyIoOwner owner;
    DailyIoOwner_init(&owner, self);
    const int cols = self->cols, rows = self->rows;
    const uint8_t *lo = World_layer(self, kCellLo)->data;
    const uint8_t *occ = World_layer(
        self, is_animal ? kAnimalCell : kPlantCell)->data;
    int placed = 0, center = -1;
    for (int tries = 0; placed < count && tries < count * 64 + 256;
         ++tries) {
        int cell;
        if (grouping == 9 && center >= 0) {
            const int cx = center % cols, cy = center / cols;
            int x = cx + (int)(SimRng_random(&self->rng) % 11) - 5;
            int y = cy + (int)(SimRng_random(&self->rng) % 11) - 5;
            if (x < 0) x = 0;
            if (x >= cols) x = cols - 1;
            if (y < 0) y = 0;
            if (y >= rows) y = rows - 1;
            cell = y * cols + x;
        } else {
            cell = (int)((uint32_t)SimRng_random(&self->rng) %
                         (uint32_t)World_num_cells(self));
        }
        const bool water = (lo[cell] & 0x40) != 0;
        if (placement == 0x12 && water) continue;
        if (placement == 0x13 && !water) continue;
        if (occ[cell] & 0x80) continue; /* occupied: no stacking */
        if (owner_add_one(&owner, is_animal, (int16_t)species, cell,
                          cell % cols, cell / cols)) {
            if (center < 0) center = cell;
            ++placed;
        }
    }
    DailyIoOwner_sync_populations(&owner);
    DailyIoOwner_free(&owner);
    return placed;
}
/* Kill up to count live members of a species through
 * kill_off_orgot_with_cell_stuff.  Returns members killed. */
int World_kill_species(World *self, bool is_animal, int species,
                       int count) {
    if (!self || count <= 0) return 0;
    Proto1012Vec *protos = is_animal ? &self->zoo_protos
                                     : &self->leaf_protos;
    if (species < 0 || (size_t)species >= protos->size) return 0;
    world_reserve_species_storage(self);
    DailyIoOwner owner;
    DailyIoOwner_init(&owner, self);
    uint8_t *proto = protos->data[species].bytes;
    CellLayers lay;
    EngineLoopHooks hooks;
    DailyIoOwner_layers(&owner, &lay);
    DailyIoOwner_kill_hooks(&owner, &hooks);
    int killed = 0;
    size_t n = is_animal ? self->animal_member_species.size
                         : self->plant_member_species.size;
    for (size_t i = 0; i < n && killed < count; ++i) {
        uint16_t sp = is_animal
            ? self->animal_member_species.data[i]
            : self->plant_member_species.data[i];
        if (sp != (uint16_t)species) continue;
        uint8_t *member = (is_animal ? self->animal_member_model.data
                                     : self->plant_member_model.data) +
                          i * 0x26;
        if (!(member[8] & 1)) continue;
        int32_t cell = -1;
        if (is_animal) {
            uint8_t *inner = self->animal_inner_model.data + i * 58;
            cell = (inner[0] | (inner[1] << 8)) +
                   inner[2] * self->cols;
        } else if (i < self->plant_member_cell.size) {
            cell = self->plant_member_cell.data[i];
        }
        if (cell < 0 || cell >= World_num_cells(self)) continue;
        kill_off_orgot_with_cell_stuff(
            &self->loop_state, proto, member, cell, !is_animal,
            &lay, owner.plant_ptrs, owner.plant_ptrs_size, &hooks,
            true, true);
        if (is_animal && (size_t)cell < self->animal_cell_index.size)
            self->animal_cell_index.data[(size_t)cell] = -1;
        ++killed;
    }
    DailyIoOwner_sync_populations(&owner);
    DailyIoOwner_free(&owner);
    return killed;
}
/* Session 60: LifeOps exact-cell placement/removal/move.
 * Placement gate is the caller's (artifact-free, same-kind
 * empty, species selected -- _ProcEditEvent Populate/Clone
 * gate); this is _AddOrgotWithStorage's observable core via
 * owner_add_one.  Capacity growth differs from the original
 * (port appends one slot, original grows storage by
 * _gMinOrgotStoreAlloc 30/40/80 when full) -- documented
 * remainder, proto+0 can differ after placement into a full
 * species.  Returns member slot or -1. */
int World_add_orgot_at_cell(World *self, bool is_animal,
                            int species, int cell) {
    if (!self || cell < 0 || cell >= World_num_cells(self) ||
        self->cols <= 0)
        return -1;
    Proto1012Vec *protos = is_animal ? &self->zoo_protos
                                     : &self->leaf_protos;
    if (species < 0 || (size_t)species >= protos->size) return -1;
    world_reserve_species_storage(self);
    DailyIoOwner owner;
    DailyIoOwner_init(&owner, self);
    uint8_t *member = owner_add_one(&owner, is_animal,
                                    (int16_t)species, cell,
                                    cell % self->cols,
                                    cell / self->cols);
    int slot = -1;
    if (member) {
        const SlBytes *model = is_animal
                                   ? &self->animal_member_model
                                   : &self->plant_member_model;
        slot = (int)((member - model->data) / 0x26);
        SlBytes *lo = World_layer(self, kCellLo);
        if ((size_t)cell < lo->size) lo->data[cell] |= 4;
    }
    DailyIoOwner_sync_populations(&owner);
    DailyIoOwner_free(&owner);
    return slot;
}
/* Smite core: _KillOffOrgotWithCellStuff(make_bones=1,
 * sound=1) with death-cause-5 statistics, via
 * owner_kill_orgot (seed-stage plants skip the death
 * increment there).  Species is read from the cell layer. */
bool World_kill_orgot_at_cell(World *self, bool is_animal,
                              int cell) {
    if (!self || cell < 0 || cell >= World_num_cells(self))
        return false;
    const SlBytes *layer = World_layer(
        self, is_animal ? kAnimalCell : kPlantCell);
    if ((size_t)cell >= layer->size ||
        !(layer->data[cell] & 0x80))
        return false;
    const int species = layer->data[cell] & 0x1f;
    world_reserve_species_storage(self);
    DailyIoOwner owner;
    DailyIoOwner_init(&owner, self);
    owner_kill_orgot(&owner, is_animal, (int16_t)species, cell);
    DailyIoOwner_sync_populations(&owner);
    DailyIoOwner_free(&owner);
    const SlBytes *after = World_layer(
        self, is_animal ? kAnimalCell : kPlantCell);
    return (size_t)cell < after->size &&
           !(after->data[cell] & 0x80);
}
/* Move tool bookkeeping: cell layers, animal index/inner
 * x/y, plant member cell, cellLo dirty bits.  Occupancy
 * gate is the caller's. */
bool World_move_orgot_cell(World *self, bool is_animal, int src,
                           int dst) {
    if (!self || src < 0 || dst < 0 ||
        src >= World_num_cells(self) ||
        dst >= World_num_cells(self) || self->cols <= 0)
        return false;
    SlBytes *layer = World_layer(self, is_animal ? kAnimalCell
                                                 : kPlantCell);
    if ((size_t)src >= layer->size || (size_t)dst >= layer->size ||
        !(layer->data[src] & 0x80) || (layer->data[dst] & 0x80))
        return false;
    layer->data[dst] = layer->data[src];
    layer->data[src] = 0;
    if (is_animal) {
        if ((size_t)src < self->animal_cell_index.size &&
            (size_t)dst < self->animal_cell_index.size) {
            const int32_t slot =
                self->animal_cell_index.data[src];
            self->animal_cell_index.data[dst] = slot;
            self->animal_cell_index.data[src] = -1;
            if (slot >= 0 &&
                (size_t)(slot + 1) * 58 <=
                    self->animal_inner_model.size) {
                uint8_t *inner =
                    self->animal_inner_model.data +
                    (size_t)slot * 58;
                const int dx = dst % self->cols;
                const int dy = dst / self->cols;
                inner[0] = (uint8_t)dx;
                inner[1] = (uint8_t)(dx >> 8);
                inner[2] = (uint8_t)dy;
            }
        }
    } else {
        for (size_t i = 0; i < self->plant_member_cell.size; ++i)
            if (self->plant_member_cell.data[i] == src) {
                self->plant_member_cell.data[i] = dst;
                break;
            }
    }
    SlBytes *lo = World_layer(self, kCellLo);
    if ((size_t)src < lo->size) lo->data[src] |= 4;
    if ((size_t)dst < lo->size) lo->data[dst] |= 4;
    return true;
}
/* ---- Session 29 item 4: Build World (_BuildAWorld chain) ----
 * Lifted from the decompilation/disassembly (Ghidra work/ local,
 * SYM names); see notes/session29_item4_build_world.md for the
 * evidence map, formula table and documented deviations.
 *
 * World_build_world is the user-visible Build World OK path:
 * _ShowWorldDesignDLOG's tail (wipe population when
 * gThingsToCreate == 5, alloc/resize on size change) followed by
 * _BuildAWorld (3:0xacf6).  The original _BuildAWorld alone
 * wipes only when gDataWordBe == 2; the dialog wipes
 * unconditionally for things == 5 before calling it, so the net
 * user-visible behaviour is the wipe implemented here.  The old
 * scramble-on-build reconstruction is removed (_ScrambleExtinct-
 * Species is a _Dawdle call, not a Build call).
 *
 * Buffer model mirrors the original globals: pres (gPresPtr),
 * next (gNextPtr scratch, cellHi2) and lo (cellLo) are pointers
 * into {pres layer, scratch, lo layer} and are swapped exactly
 * where the original swaps them (mountain/water/climate
 * smoothing), because stale-buffer contents and final buffer
 * identity are observable in the result.  At the end the pres
 * and lo contents are copied back into their layers (the
 * original renormalises cellHi1/cellHi2 identities instead).
 */
typedef struct BuildCtx {
    World *w;
    SimState *s;
    int cols, rows, cols_exp, n;
    uint8_t *pres, *next, *lo;
    SlBytes scratch; /* cellHi2 */
    int16_t branch[800][2];
    int next_branch;
    int remember;
    int16_t river[800][2];
    int next_river;
    struct { int next; int32_t x, y; } pool[512];
    int next_free_point;
} BuildCtx;

static int16_t build_qrandom(BuildCtx *c) {
    return SimRng_q_random(&c->w->rng);
}
static int32_t build_qrand(BuildCtx *c, int16_t n) {
    return SimRng_q_rand(&c->w->rng, n);
}
static void build_swap(uint8_t **a, uint8_t **b) {
    uint8_t *t = *a; *a = *b; *b = t;
}
static bool build_size_dims(int code, int *cols, int *rows,
                            int *exp) {
    switch (code) {
        case 0:    *cols = 64;  *rows = 32;  *exp = 6; return true;
        case 1:    *cols = 128; *rows = 64;  *exp = 7; return true;
        case 4:    *cols = 256; *rows = 128; *exp = 8; return true;
        case 0x10: *cols = 512; *rows = 256; *exp = 9; return true;
        default: return false;
    }
}

/* _ClearMostAllStats (3:0x4ee6): krill stats, per-proto stat
 * blocks, census buffers when gAllStatsOn. */
static void build_clear_most_all_stats(World *w) {
    static const struct { int off, len; } kBlocks[] = {
        {0x188, 100}, {0x1ec, 100}, {0x250, 100}, {0x2b4, 100},
        {0x318, 100}, {0x37c, 100}, {0xc6, 0x80}, {0x4e, 0x78}};
    memset(w->state.gKrillPredStats, 0,
           sizeof w->state.gKrillPredStats);
    if (w->has_bio)
        memset(w->bio.gKrillPredStats, 0,
               sizeof w->bio.gKrillPredStats);
    for (int kind = 0; kind < 2; ++kind) {
        Proto1012Vec *protos = kind ? &w->leaf_protos
                                    : &w->zoo_protos;
        size_t i, b;
        for (i = 0; i < protos->size && i < 32; ++i) {
            uint8_t *proto = protos->data[i].bytes;
            proto[0x3e0] = 0;
            proto[0x3e1] = 0;
            proto[0x146] = 0;
            proto[0x147] = 0;
            for (b = 0; b < sizeof kBlocks / sizeof kBlocks[0]; ++b)
                memset(proto + kBlocks[b].off, 0,
                       (size_t)kBlocks[b].len);
            if (w->state.gAllStatsOn != 0) {
                CensusStatsBuffer *buf = kind
                    ? w->census_buffers.leaf[i]
                    : w->census_buffers.zoo[i];
                if (buf) memset(buf, 0, sizeof *buf);
            }
        }
    }
}

/* _WipeOutPop/_FreeAllSpecies: kill every member, retain
 * species protos/records/counts. */
static void build_wipe_population(World *w) {
    if (w->state.gWorldPopulation == 0 &&
        w->state.gPlantPopulation == 0 &&
        w->state.gAnimalPopulation == 0)
        return;
    const int16_t saved_extinction = w->state.gShowExtinction;
    w->state.gShowExtinction = 0;
    DailyIoOwner owner;
    DailyIoOwner_init(&owner, w);
    for (int kind = 0; kind < 2; ++kind) {
        const bool is_animal = kind == 0;
        Proto1012Vec *protos = is_animal ? &w->zoo_protos
                                         : &w->leaf_protos;
        size_t i;
        for (i = 0; i < protos->size && i < 32; ++i)
            (void)owner_free_one_species_impl(
                &owner, is_animal, (int16_t)i,
                protos->data[i].bytes);
    }
    DailyIoOwner_sync_populations(&owner);
    DailyIoOwner_free(&owner);
    w->state.gShowExtinction = saved_extinction;
    w->state.gHiliteOrgot = 0;
}

/* _gInitAllAMapCells (3:0x2300) on the live layers. */
static void build_init_all_cells(World *w) {
    const int32_t n = World_num_cells(w);
    if (n <= 0) return;
    memset(World_layer(w, kCellHi1)->data, 8, (size_t)n);
    memset(World_layer(w, kCellLo)->data, 4, (size_t)n);
    memset(World_layer(w, kPlantCell)->data, 0, (size_t)n);
    memset(World_layer(w, kAnimalCell)->data, 0, (size_t)n);
    memset(World_layer(w, kTrailCell)->data, 0, (size_t)n);
}

/* _DrawALine (3:0xa480), mode 1 = mountain altitude walk on
 * pres, mode 2 = water bits on cellLo.  Endpoint not drawn.
 * The original has no bounds checks; out-of-bounds writes are
 * skipped here (mode-1 RNG still consumed) -- unreachable for
 * fractal endpoints inside the map, documented deviation. */
static void build_draw_a_line(BuildCtx *c, int32_t x1, int32_t y1,
                              int32_t x2, int32_t y2, int mode) {
    if (x2 < x1) {
        int32_t t = x1; x1 = x2; x2 = t;
        t = y1; y1 = y2; y2 = t;
    }
    const int32_t dx = x2 - x1; /* >= 0 after swap */
    const int32_t dy_signed = y2 - y1;
    const int32_t dy = dy_signed < 0 ? -dy_signed : dy_signed;
    const int32_t sign_y = dy_signed < 0 ? -1 : 1;
    if (dx < dy) {
        const int32_t step = (int32_t)(((int64_t)dx << 16) / dy);
        int32_t x_fixed = x1 << 16;
        int32_t y = y1;
        int32_t i;
        for (i = 0; i < (dy & 0xffff); ++i) {
            const int32_t x = x_fixed >> 16;
            if (mode == 1) {
                const int roll = build_qrandom(c) & 0xf;
                if (roll < c->s->gMountLowBound) {
                    if (c->s->gLastAlt != 8) c->s->gLastAlt -= 8;
                } else if (roll > c->s->gMountHighBound &&
                           c->s->gLastAlt != 0x78) {
                    c->s->gLastAlt += 8;
                }
                if (x >= 0 && x < c->cols && y >= 0 && y < c->rows) {
                    uint8_t *cell = &c->pres[y * c->cols + x];
                    *cell = (uint8_t)((*cell & 0x87) |
                                      (c->s->gLastAlt & 0x78));
                }
            } else if (mode == 2) {
                if (x >= 0 && x < c->cols && y >= 0 && y < c->rows)
                    c->lo[y * c->cols + x] |= 0xc0;
            }
            y += sign_y;
            x_fixed += step; /* sign_x is +1 after the swap */
        }
    } else {
        const int32_t denom = dx == 0 ? 1 : dx;
        const int32_t step = (int32_t)(((int64_t)dy << 16) / denom);
        int32_t y_fixed = y1 << 16;
        int32_t x = x1;
        int32_t i;
        for (i = 0; i < (denom & 0xffff); ++i) {
            const int32_t y = y_fixed >> 16;
            if (mode == 1) {
                const int roll = build_qrandom(c) & 0xf;
                if (roll < c->s->gMountLowBound) {
                    if (c->s->gLastAlt != 8) c->s->gLastAlt -= 8;
                } else if (roll > c->s->gMountHighBound &&
                           c->s->gLastAlt != 0x78) {
                    c->s->gLastAlt += 8;
                }
                if (x >= 0 && x < c->cols && y >= 0 && y < c->rows) {
                    uint8_t *cell = &c->pres[y * c->cols + x];
                    *cell = (uint8_t)((*cell & 0x87) |
                                      (c->s->gLastAlt & 0x78));
                }
            } else if (mode == 2) {
                if (x >= 0 && x < c->cols && y >= 0 && y < c->rows)
                    c->lo[y * c->cols + x] |= 0xc0;
            }
            x += 1;
            y_fixed += sign_y * step;
        }
    }
}

/* _FractALine (3:0x9c70): insert a perturbed midpoint node
 * after pool[node].  Endpoint swap/clamp logic is the
 * original's, not a plain clamp. */
static void build_fract_a_line(BuildCtx *c, int node,
                               int mask_exp_x, int mask_exp_y) {
    const int32_t sx = c->pool[node].x, sy = c->pool[node].y;
    const int nxt = c->pool[node].next;
    int32_t ex = c->pool[nxt].x, ey = c->pool[nxt].y;
    int32_t dx = ex - sx, dy = ey - sy;
    const int sign_x = dx < 0 ? -1 : 1;
    const int sign_y = dy < 0 ? -1 : 1;
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    int32_t mx, my;
    if (dx < 2) {
        mx = sx; my = sy;
    } else {
        int32_t along;
        int guard = 0;
        do {
            const int r = build_qrandom(c) & 0xff;
            along = (dx * r) / 256;
            if (++guard > 100000) break; /* safety, unreachable */
            if (along >= dx / 4 && along <= (dx * 3) / 4) {
                mx = sx + sign_x * along;
                my = sy + sign_y * ((dy * r) / 256);
                goto have_mid;
            }
        } while (1);
        mx = sx + sign_x * along;
        my = sy;
    have_mid:
        /* Perturb x: the sign draw is consumed but ignored by
         * the original (dead zero branch); offset is added
         * unless that would reach cols-1, else subtracted. */
        if (mx >= 2 && mx < c->cols - 1) (void)build_qrandom(c);
        {
            const int32_t off = build_qrandom(c) &
                                ((1 << mask_exp_x) - 1);
            if (mx + off < c->cols - 1) mx += off; else mx -= off;
        }
        if (my >= 2 && my < c->rows - 1) (void)build_qrandom(c);
        {
            const int32_t off = build_qrandom(c) &
                                ((1 << mask_exp_y) - 1);
            if (my + off < c->rows - 1) my += off; else my -= off;
        }
        /* Clamp into the segment, swapping overshoot into the
         * endpoint node exactly as the original does. */
        int32_t new_sx = sx, new_sy = sy;
        if (sign_x == 1) {
            if (mx > ex) { int32_t t = ex; ex = mx; mx = t; }
            if (mx < sx) { new_sx = mx; mx = sx; }
        } else {
            if (mx < ex) { int32_t t = ex; ex = mx; mx = t; }
            if (mx > sx) { new_sx = mx; mx = sx; }
        }
        if (sign_y == 1) {
            if (my > ey) { int32_t t = ey; ey = my; my = t; }
            if (my < sy) { new_sy = my; my = sy; }
        } else {
            if (my < ey) { int32_t t = ey; ey = my; my = t; }
            if (my > sy) { new_sy = my; my = sy; }
        }
        c->pool[node].x = new_sx;
        c->pool[node].y = new_sy;
        c->pool[nxt].x = ex;
        c->pool[nxt].y = ey;
    }
    if (c->next_free_point < 512) {
        const int slot = c->next_free_point++;
        c->pool[slot].x = mx;
        c->pool[slot].y = my;
        c->pool[slot].next = nxt;
        c->pool[node].next = slot;
    }
}

static void build_record_point(BuildCtx *c, bool river,
                               int32_t x, int32_t y) {
    int16_t (*list)[2] = river ? c->river : c->branch;
    int *count = river ? &c->next_river : &c->next_branch;
    if (*count < 799) {
        list[*count][0] = (int16_t)x;
        list[*count][1] = (int16_t)y;
        ++*count;
    } else {
        /* _QRand(800) can return 800 in the original (writes
         * past the list); clamped to the last slot here. */
        int32_t idx = build_qrand(c, 800);
        if (idx > 799) idx = 799;
        list[idx][0] = (int16_t)x;
        list[idx][1] = (int16_t)y;
    }
}

/* _DrawRidge (3:0x970c): fractal ridge from (*x,*y), length
 * len, mode 1 records branch (when gRemember) and river
 * points at segment ends. */
static void build_draw_ridge(BuildCtx *c, int32_t *x, int32_t *y,
                             int32_t len, int mode) {
    if (len < 20) return;
    int32_t end_x = 0, end_y = 0;
    for (int axis = 0; axis < 2; ++axis) {
        const int32_t start = axis ? *y : *x;
        const int32_t bound = axis ? c->rows : c->cols;
        int sign = build_qrandom(c) < 0 ? -1 : 1;
        bool accepted = false;
        int guard = 0;
        while (!accepted) {
            const int r = build_qrandom(c) & 0xff;
            const int32_t mag = len / 4 +
                (int32_t)(((int64_t)(len * 3 / 4) * r) >> 8);
            int32_t end = start + sign * mag;
            if (end >= 11 && end < bound - 10) {
                accepted = true;
            } else {
                sign = -sign;
                end = start + sign * mag;
                if (end > 10 && end < bound - 10)
                    accepted = true;
            }
            if (axis) end_y = end; else end_x = end;
            if (++guard > 100000) { /* safety, unreachable */
                int32_t clamped = axis ? end_y : end_x;
                if (clamped < 11) clamped = 11;
                if (clamped > bound - 11) clamped = bound - 11;
                if (axis) end_y = clamped; else end_x = clamped;
                break;
            }
        }
    }
    c->pool[0].x = *x; c->pool[0].y = *y; c->pool[0].next = 1;
    c->pool[1].x = end_x; c->pool[1].y = end_y;
    c->pool[1].next = -1;
    c->next_free_point = 2;
    int depth, mask_exp;
    switch (c->s->gWorldSize) {
        case 0x10: depth = mode == 1 ? 5 : 6; mask_exp = 3; break;
        case 0:    depth = mode == 1 ? 2 : 4; mask_exp = 2; break;
        case 4:    depth = mode == 1 ? 4 : 6; mask_exp = 2; break;
        case 1:
        default:   depth = mode == 1 ? 3 : 5; mask_exp = 2; break;
    }
    for (int level = 1; level <= depth; ++level) {
        for (int i = 1; i < (1 << level); i += 2) {
            int node = 0;
            for (int k = 1; k < i && c->pool[node].next >= 0; ++k)
                node = c->pool[node].next;
            build_fract_a_line(c, node, mask_exp, mask_exp);
        }
    }
    for (int node = 0; c->pool[node].next >= 0;
         node = c->pool[node].next) {
        const int nxt = c->pool[node].next;
        build_draw_a_line(c, c->pool[node].x, c->pool[node].y,
                          c->pool[nxt].x, c->pool[nxt].y, mode);
        if (c->remember == 1)
            build_record_point(c, false, c->pool[nxt].x,
                               c->pool[nxt].y);
        if (mode == 1)
            build_record_point(c, true, c->pool[nxt].x,
                               c->pool[nxt].y);
    }
    c->next_free_point = 0;
}

/* _BuildRange (3:0x9614). */
static void build_range(BuildCtx *c, int32_t x, int32_t y,
                        int32_t len1, int32_t len2,
                        int count1, int count2) {
    c->branch[0][0] = (int16_t)x;
    c->branch[0][1] = (int16_t)y;
    c->next_branch = 1;
    c->remember = 1;
    for (int i = 0; i < count1; ++i) {
        build_draw_ridge(c, &x, &y, len1, 1);
        /* _QRand(count) can return count: reads the next
         * (zeroed) slot, as in the original. */
        int32_t idx = build_qrand(c, (int16_t)c->next_branch);
        if (idx > 799) idx = 799;
        x = c->branch[idx][0];
        y = c->branch[idx][1];
    }
    c->remember = 0;
    for (int i = 0; i < count2; ++i) {
        build_draw_ridge(c, &x, &y, len2, 1);
        int32_t idx = build_qrand(c, (int16_t)c->next_branch);
        if (idx > 799) idx = 799;
        x = c->branch[idx][0];
        y = c->branch[idx][1];
    }
}

/* _SmoothTheMountains(8) (3:0xa91a): 20 double-buffered
 * passes; same logic as daily.c smooth_the_mountains but on
 * the build pres/next pointers so buffer identity is exact. */
static void build_smooth_mountains(BuildCtx *c) {
    for (int pass = 0; pass < 20; ++pass) {
        for (int cell = 0; cell < c->n; ++cell) {
            const uint8_t pres = c->pres[cell];
            if ((pres & 0x78) != 8) {
                c->next[cell] = pres;
                continue;
            }
            const int x = cell % c->cols, y = cell / c->cols;
            int level = 8;
            static const int kDx[4] = {0, 0, -1, 1};
            static const int kDy[4] = {-1, 1, 0, 0};
            for (int k = 0; k < 4; ++k) {
                const int nx = x + kDx[k], ny = y + kDy[k];
                if (nx < 0 || nx >= c->cols || ny < 0 ||
                    ny >= c->rows)
                    continue;
                const int n = c->pres[ny * c->cols + nx] & 0x78;
                if (n > level) level = n;
            }
            if (level <= 8) {
                c->next[cell] = pres;
                continue;
            }
            const int roll = build_qrandom(c) & 0xf;
            int new_level;
            if (roll == 0) {
                if (level > 0x77) {
                    c->next[cell] = pres;
                    continue;
                }
                new_level = level + 8;
            } else if (roll > 0xd) {
                c->next[cell] = pres;
                continue;
            } else if (roll > 7 && level > 0x10) {
                new_level = level - 0x10;
            } else {
                new_level = level - 8;
            }
            c->next[cell] =
                (uint8_t)((pres & 0x87) | new_level);
            c->lo[cell] = (uint8_t)((c->lo[cell] | 4) & 0x3f);
        }
        build_swap(&c->pres, &c->next);
    }
}

static void build_dir_delta(int dir, int *dx, int *dy) {
    switch (dir) {
        case 1:    *dx = -1; *dy = -1; break;
        case 2:    *dx = 0;  *dy = -1; break;
        case 4:    *dx = 1;  *dy = -1; break;
        case 8:    *dx = 1;  *dy = 0;  break;
        case 0x10: *dx = 1;  *dy = 1;  break;
        case 0x20: *dx = 0;  *dy = 1;  break;
        case 0x40: *dx = -1; *dy = 1;  break;
        case 0x80: *dx = -1; *dy = 0;  break;
        default:   *dx = 0;  *dy = 0;  break;
    }
}
static int build_random_dir(BuildCtx *c) {
    return 1 << (build_qrandom(c) & 7);
}
static int build_pick_dir(BuildCtx *c, int mask) {
    int guard = 0;
    for (;;) {
        const int dir = build_random_dir(c);
        if (mask & dir) return dir;
        if (++guard > 100000) return dir; /* safety */
    }
}

/* _DrawRiver (3:0xbb9e).  forbidden is the direction bit the
 * river may not take (cleared after leaving the map on flat
 * ground).  bVar1 (left-map flag) persists across steps. */
static void build_draw_river(BuildCtx *c, int32_t x, int32_t y,
                             int32_t length, int forbidden) {
    int local_dir = build_random_dir(c);
    bool left_map = false;
    int32_t count = 0;
    if (length <= 0) return;
    while (x >= 0 && x < c->cols && y >= 0 && y < c->rows) {
        const int cell = (int)(y * c->cols + x);
        c->lo[cell] |= 0xc0;
        const int alt = c->pres[cell] & 0x78;
        if (alt != 8) {
            static const struct { int bit, dx, dy; } kNb[8] = {
                {2, 0, -1}, {1, -1, -1}, {4, 1, -1},
                {0x20, 0, 1}, {0x40, -1, 1}, {0x10, 1, 1},
                {0x80, -1, 0}, {8, 1, 0}};
            int lower_one = 0, lower_any = 0, same_hi = 0;
            for (int k = 0; k < 8; ++k) {
                const int nx = (int)x + kNb[k].dx;
                const int ny = (int)y + kNb[k].dy;
                if (nx < 0 || nx >= c->cols || ny < 0 ||
                    ny >= c->rows)
                    continue;
                const int ncell = ny * c->cols + nx;
                if (c->lo[ncell] & 0x80) continue; /* hasWater */
                const int nalt = c->pres[ncell] & 0x78;
                /* West bit sign-extends to 0xff80 in the
                 * original masks; only low bits are tested. */
                const int bit = kNb[k].bit == 0x80 ? 0xff80
                                                   : kNb[k].bit;
                if (nalt < alt) lower_any |= bit;
                if (nalt == alt) same_hi |= bit;
                if (nalt == alt - 8) lower_one |= bit;
            }
            const int roll = build_qrandom(c) & 0xf;
            int dir;
            if (roll < c->s->gRiverDownHillThresh && lower_one)
                dir = build_pick_dir(c, lower_one);
            else if (roll < c->s->gRiverDownHillThresh &&
                     lower_any)
                dir = build_pick_dir(c, lower_any);
            else if (same_hi == 0)
                dir = build_random_dir(c);
            else
                dir = build_pick_dir(c, same_hi);
            if (dir != forbidden) {
                int dx, dy;
                build_dir_delta(dir, &dx, &dy);
                x += dx; y += dy;
            }
            if (x < 0) x = 1;
            else if (y < 0) y = 1;
            else if (x > c->cols - 1) x = c->cols - 2;
            else if (y > c->rows - 1) y = c->rows - 2;
            if (x >= 0 && x < c->cols && y >= 0 && y < c->rows &&
                (c->lo[y * c->cols + x] & 0x80)) {
                dir = build_random_dir(c);
                if (dir != forbidden) {
                    int dx, dy;
                    build_dir_delta(dir, &dx, &dy);
                    x += dx; y += dy;
                }
            }
        } else {
            bool found = false;
            int inner = 0;
            do {
                if (inner == 20) found = true;
                if (local_dir != forbidden) {
                    int dx, dy;
                    build_dir_delta(local_dir, &dx, &dy);
                    x += dx; y += dy;
                }
                if (x < 0 || y < 0 || x >= c->cols ||
                    y >= c->rows) {
                    forbidden = 0;
                    left_map = true;
                    local_dir = build_random_dir(c);
                } else if ((c->pres[y * c->cols + x] & 0x78) ==
                               8 &&
                           !(c->lo[y * c->cols + x] & 0x80)) {
                    found = true;
                }
                if (left_map ||
                    (build_qrandom(c) & 0xf) < 13)
                    local_dir = build_random_dir(c);
                ++inner;
            } while (!found);
        }
        if (++count >= length) return;
    }
}

/* _SmoothTheWater (3:0xc66c): in-place cellLo passes, pres/
 * next swapped each pass (altitude test alternates buffers). */
static void build_smooth_water(BuildCtx *c) {
    int passes;
    if (c->s->gMakeLakes == 0) {
        passes = 2;
    } else if (c->s->gWaterPct == 0x40) {
        for (int cell = 0; cell < c->n; ++cell)
            if ((c->pres[cell] & 0x78) == 8)
                c->lo[cell] |= 0xc0;
        passes = 1;
    } else {
        passes = (((uint16_t)c->s->gWaterPct & 0x1ff8) >> 3) + 2;
    }
    for (int pass = 0; pass < passes; ++pass) {
        for (int y = 0; y < c->rows; ++y) {
            for (int x = 0; x < c->cols; ++x) {
                const int cell = y * c->cols + x;
                int total = 0, cardinal = 0;
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        if (dx == 0 && dy == 0) continue;
                        const int nx = x + dx, ny = y + dy;
                        if (nx < 0 || nx >= c->cols || ny < 0 ||
                            ny >= c->rows)
                            continue;
                        if (c->lo[ny * c->cols + nx] & 0x80) {
                            ++total;
                            if (dx == 0 || dy == 0) ++cardinal;
                        }
                    }
                }
                if (total < 2) {
                    c->lo[cell] &= 0xbf;
                } else if (total > 6 || cardinal == 4) {
                    c->lo[cell] |= 0xc0;
                } else if ((c->pres[cell] & 0x78) == 8 &&
                           total >= 3 && total <= 6) {
                    if ((build_qrandom(c) & 0xf) < 11 &&
                        pass < passes - 1)
                        c->lo[cell] |= 0xc0;
                }
            }
        }
        build_swap(&c->pres, &c->next);
    }
}

/* _PlaceRandomArtifacts (3:0xcb12): four QRandom draws per
 * unoccupied cell, later successes overwrite earlier ones. */
static void build_place_artifacts(BuildCtx *c) {
    const uint8_t *plant =
        World_layer(c->w, kPlantCell)->data;
    const uint8_t *animal =
        World_layer(c->w, kAnimalCell)->data;
    for (int cell = 0; cell < c->n; ++cell) {
        if ((animal[cell] & 0x80) || (plant[cell] & 0x80))
            continue;
        if ((build_qrandom(c) & 0xfff) <
            (uint16_t)c->s->gToxinsPct)
            c->pres[cell] =
                (uint8_t)((c->pres[cell] & 0xf8) | 4);
        if ((build_qrandom(c) & 0xfff) <
            (uint16_t)c->s->gMutagensPct)
            c->pres[cell] =
                (uint8_t)((c->pres[cell] & 0xf8) | 3);
        if ((build_qrandom(c) & 0xfff) <
            (uint16_t)c->s->gFoodPct)
            c->pres[cell] =
                (uint8_t)((c->pres[cell] & 0xf8) | 2);
        if ((build_qrandom(c) & 0x3ff) <
                (uint16_t)c->s->gWallsPct &&
            !(c->lo[cell] & 0x80))
            c->pres[cell] =
                (uint8_t)((c->pres[cell] & 0xf8) | 1);
    }
}

/* Climate smoothing shared by _SmoothTheMoisture (even/even)
 * and the inlined temperature (odd/even) / soil (even/odd)
 * variants: same-parity neighbours at +-2, bias 16/8, window
 * shrinks by 2 per pass, lo/next swapped each pass. */
static void build_smooth_climate(BuildCtx *c, int x_parity,
                                 int y_parity) {
    const int passes = c->s->gClimateSmoothSteps;
    for (int pass = 0; pass < passes; ++pass) {
        const int offset = pass * 2;
        const int bias = (pass & 1) == 0 ? 16 : 8;
        for (int y = offset + 2 + y_parity;
             y < c->rows - 1 - offset; y += 2) {
            for (int x = offset + 2 + x_parity;
                 x < c->cols - 1 - offset; x += 2) {
                const int cell = y * c->cols + x;
                int sum = (c->lo[cell - 2 * c->cols] & 0x38) +
                          (c->lo[cell - 2] & 0x38);
                if (cell + 2 < c->n)
                    sum += c->lo[cell + 2] & 0x38;
                if (cell + 2 * c->cols < c->n)
                    sum += c->lo[cell + 2 * c->cols] & 0x38;
                int value = (sum + bias) >> 2;
                if (value > 0x38) value = 0x38;
                c->next[cell] = (uint8_t)(
                    (c->lo[cell] & 0xc7) | (value & 0x38));
            }
        }
        build_swap(&c->lo, &c->next);
    }
}

static int32_t build_clamp_value(int32_t v, int32_t maxv) {
    if (v > maxv) return maxv;
    if (v < 0) return 0;
    return v;
}

/* _CreateMoistureZones (3:0xccc0): row random walk, altitude
 * delta and water terms, moisture bits on even/even cells.
 * The row-start value is NOT updated from the row's end. */
static void build_create_moisture(BuildCtx *c) {
    const int32_t maxv = 15 * c->cols;
    const int32_t step = c->cols / 4;
    const int humid = c->s->gHumidPct;
    const int32_t base = (8 - (humid * 16) / 64) * c->cols;
    const int factor = 15 - (build_qrandom(c) & 2);
    int32_t value = factor * c->cols - base;
    const int32_t decay = (humid * -48) / 64 + 0x30;
    int prev_alt = 8, prev_delta = 0;
    for (int y = 0; y < c->rows; y += 2) {
        const int roll = build_qrandom(c) & 3;
        if (roll == 0) value -= step;
        else if (roll == 3) value += step;
        value = build_clamp_value(value, maxv);
        int32_t cur = value;
        for (int x = 0; x < c->cols; x += 2) {
            const int cell = y * c->cols + x;
            const int alt = c->pres[cell] & 0x78;
            const int delta = alt - prev_alt;
            if (prev_delta <= 0 && delta > 0)
                cur += c->cols;
            else if (prev_delta >= 0 && delta < 0)
                cur += (c->cols * 12) / -10;
            if (c->lo[cell] & 0x40) cur += c->cols;
            cur -= decay;
            cur = build_clamp_value(cur, maxv);
            c->lo[cell] = (uint8_t)(
                (c->lo[cell] & 0xc7) |
                (((cur >> c->cols_exp) & 0xe) << 2));
            prev_alt = alt;
            prev_delta = delta;
        }
    }
    build_smooth_climate(c, 0, 0);
}

/* _CreateTemperatureZones: temperature bits on odd/even. */
static void build_create_temperature(BuildCtx *c) {
    const int32_t maxv = 15 * c->cols;
    const int32_t step = c->cols / 4;
    const int temp = c->s->gTempPct;
    const int base_level = 8 - (temp * 16) / 64;
    int factor;
    if ((build_qrandom(c) & 1) == 0)
        factor = (build_qrandom(c) & 2) + 8;
    else
        factor = 8 - (build_qrandom(c) & 2);
    int32_t value = (factor - base_level) * c->cols;
    const int32_t add = (temp * 32) / 64 + 0x10;
    int prev_alt = 8;
    for (int y = 0; y < c->rows; y += 2) {
        const int roll = build_qrandom(c) & 3;
        if (roll == 0) value -= step;
        else if (roll == 3) value += step;
        value = build_clamp_value(value, maxv);
        int32_t cur = value;
        for (int x = 1; x < c->cols; x += 2) {
            const int cell = y * c->cols + x;
            const int alt = c->pres[cell] & 0x78;
            const int delta = alt - prev_alt;
            if (delta < 0) {
                cur += c->cols;
            } else if (delta == 0) {
                if ((c->lo[cell] & 0x40) &&
                    cur >= 7 * c->cols)
                    cur -= c->cols / 2;
                else
                    cur += add;
            } else {
                cur -= c->cols;
            }
            cur = build_clamp_value(cur, maxv);
            c->lo[cell] = (uint8_t)(
                (c->lo[cell] & 0xc7) |
                (((cur >> c->cols_exp) & 0xe) << 2));
            prev_alt = alt;
        }
    }
    build_smooth_climate(c, 1, 0);
}

static int build_temp_penalty(int bits) {
    switch ((bits & 0x38) >> 2) {
        case 0: case 0xe: return 3;
        case 2: case 0xc: return 2;
        case 4: case 10: return 1;
        default: return 0;
    }
}

/* _CreateSoilDepth: soil bits on even/odd, ORed (not
 * cleared first), then smoothed. */
static void build_create_soil(BuildCtx *c) {
    for (int x = 0; x < c->cols; x += 2) {
        for (int y = 1; y < c->rows; y += 2) {
            const int cell = y * c->cols + x;
            const bool dry =
                !(c->lo[cell] & 0x40) &&
                (x + 1 >= c->cols ||
                 !(c->lo[cell + 1] & 0x40)) &&
                !(c->lo[cell - c->cols] & 0x40) &&
                (x + 1 >= c->cols ||
                 !(c->lo[cell - c->cols + 1] & 0x40));
            if (dry) {
                int v = ((c->lo[cell - c->cols] & 0x38) >> 3) -
                        build_temp_penalty(
                            x + 1 < c->cols
                                ? c->lo[cell - c->cols + 1]
                                : 0);
                if (v < 1) v = 0;
                const int alt_pen = (c->pres[cell] & 0x60) >> 5;
                v = v - alt_pen < 1 ? 0 : v - alt_pen;
                c->lo[cell] |= (uint8_t)(v << 3);
            } else {
                c->lo[cell] |= 0x38;
            }
        }
    }
    build_smooth_climate(c, 0, 1);
}

/* _CreateFilterFood: filter-food bits on odd/odd, ORed. */
static void build_create_filter_food(BuildCtx *c) {
    for (int x = 1; x < c->cols; x += 2) {
        for (int y = 1; y < c->rows; y += 2) {
            const int cell = y * c->cols + x;
            int v = ((c->lo[cell - c->cols - 1] & 0x38) >> 3) -
                    ((c->lo[cell] & 0x40) ? 1 : 2);
            v -= build_temp_penalty(c->lo[cell - c->cols]);
            if (v < 1) v = 0;
            if (v > 7) v = 7;
            c->lo[cell] |= (uint8_t)(v << 3);
        }
    }
}

void World_pre_populate(World *self, int animal_groups,
                        int plant_groups) {
    if (!self || World_num_cells(self) <= 0) return;
    SimState *s = &self->state;
    s->gWorldBuildPhase = 8;
    s->gPopulateGrouping = 9;
    record_history(&self->bio, s, self->has_bio, 0xff, 0xff,
                   0x2d, NULL);
    int size_index;
    switch (s->gWorldSize) {
        case 0: size_index = 0; break;
        case 4: size_index = 2; break;
        case 0x10: size_index = 3; break;
        case 1:
        default: size_index = 1; break;
    }
    DailyIoOwner owner;
    DailyIoOwner_init(&owner, self);
    bool aborted = false;
    if (plant_groups != 0) {
        const int count = s->gDefsWords[30 + size_index];
        s->gPopulatePlaceNumber = (int16_t)count;
        size_t i;
        for (i = 0; i < self->leaf_protos.size && i < 32 &&
                    !aborted; ++i) {
            const uint8_t *proto = self->leaf_protos.data[i].bytes;
            s->gPopulatePlacement =
                (proto[0x4a] & 0x30) == 0 ? 0x13 : 0x12;
            s->gSelectedOrgot = (int16_t)i;
            for (int g = 0; g < plant_groups; ++g) {
                s->gTotalNumPopulated = 0;
                s->gTotalNumRequested = count;
                const int32_t placed =
                    populate(&owner.io, count, false,
                             (int16_t)i);
                if (placed < count) { aborted = true; break; }
            }
        }
    }
    if (!aborted && animal_groups != 0) {
        const int count = s->gDefsWords[34 + size_index];
        s->gPopulatePlaceNumber = (int16_t)count;
        s->gTotalNumRequested =
            (int32_t)self->zoo_protos.size * count *
            animal_groups;
        size_t i;
        for (i = 0; i < self->zoo_protos.size && i < 32 &&
                    !aborted; ++i) {
            const uint8_t *proto = self->zoo_protos.data[i].bytes;
            s->gPopulatePlacement =
                (proto[0x4c] & 0xf) == 4 ? 0x13 : 0x12;
            s->gSelectedOrgot = (int16_t)i;
            for (int g = 0; g < animal_groups; ++g) {
                s->gTotalNumPopulated = 0;
                s->gTotalNumRequested = count;
                const int32_t placed =
                    populate(&owner.io, count, true,
                             (int16_t)i);
                if (placed < count) { aborted = true; break; }
            }
        }
    }
    DailyIoOwner_sync_populations(&owner);
    DailyIoOwner_free(&owner);
    s->gSelectedOrgot = -1;
    s->gDrawAllEditTiles = 1;
    s->gDrawAllMapCells = 1;
    s->gWorldBuildPhase = 0;
}

void World_build_world(World *self, int size_code) {
    if (!self || World_num_cells(self) <= 0) return;
    SimState *s = &self->state;
    /* Session 29 item 7 hunt: the dialog gauges only ever
     * hold 0..0x40, but a corrupt/edited save can load any
     * int16 into these fields; the derived range/river
     * counts and river lengths then explode (a negative
     * gWaterPct read as uint16 gave ~4092 rivers of ~65k
     * steps: an effective hang).  Clamp to the gauge range
     * at build entry; in-range behaviour is unchanged. */
    {
        int16_t *gauges[9] = {&s->gTempPct, &s->gRegionalPct,
                              &s->gHumidPct, &s->gWaterPct,
                              &s->gMountainsPct, &s->gToxinsPct,
                              &s->gMutagensPct, &s->gFoodPct,
                              &s->gWallsPct};
        for (int i = 0; i < 9; ++i) {
            if (*gauges[i] < 0) *gauges[i] = 0;
            if (*gauges[i] > 0x40) *gauges[i] = 0x40;
        }
    }
    s->gWorldSize = (int16_t)size_code;
    int cols, rows, cols_exp;
    const bool valid_size =
        build_size_dims(size_code, &cols, &rows, &cols_exp);
    if (!valid_size) {
        /* Original leaves cols/rows globals unchanged and the
         * parameter locals uninitialised; keep the live dims
         * and use the size-1 parameter formulas below. */
        cols = self->cols;
        rows = self->rows;
        cols_exp = 0;
        while ((1 << (cols_exp + 1)) <= cols) ++cols_exp;
    }
    const bool resize = valid_size &&
                        (cols != self->cols || rows != self->rows);
    if (resize && s->gThingsToCreate != 5) {
        /* Dialog: size change with things 1..4 converts to 5
         * after a confirm (confirm UI not in the port; the
         * conversion is applied).  Other values are
         * unreachable via the options dialog; forcing 5 keeps
         * member/cell state consistent after a resize. */
        s->gThingsToCreate = 5;
    }
    const int things = s->gThingsToCreate;

    /* Dialog tail: wipe before erase/clear (see header). */
    if (things == 5) build_wipe_population(self);
    erase_history(s);
    if (self->has_bio) {
        memset(self->bio.gHistEvent, 0,
               sizeof self->bio.gHistEvent);
        memset(self->bio.gHistSpecies, 0,
               sizeof self->bio.gHistSpecies);
        memset(self->bio.gHistYear, 0,
               sizeof self->bio.gHistYear);
        memset(self->bio.gHistDay, 0, sizeof self->bio.gHistDay);
        self->bio.gHistEventNextToWrite = 0;
    }
    build_clear_most_all_stats(self);
    const int16_t saved_show_steps =
        (int16_t)(s->gShowWorldSteps & 0xff);
    if (s->gControlKey != 0) s->gShowWorldSteps = 0;
    turn_off_disasters(s);

    if (resize) {
        self->cols = cols;
        self->rows = rows;
        const int32_t n = (int32_t)cols * rows;
        for (int i = 0; i < kLayerCount; ++i)
            sl_bytes_resize(&self->layers[i], (size_t)n);
        s->gNumCells = n;
        s->gLastWorldSizeAllocated = (int16_t)size_code;
        build_init_all_cells(self);
        SL_VEC_CLEAR(self->animal_cell_index);
        SL_VEC_RESIZE(self->animal_cell_index, (size_t)n);
        for (size_t i = 0; i < self->animal_cell_index.size; ++i)
            self->animal_cell_index.data[i] = -1;
    } else if (things == 5) {
        build_init_all_cells(self);
        if (valid_size)
            s->gLastWorldSizeAllocated = (int16_t)size_code;
    } else if (valid_size &&
               s->gLastWorldSizeAllocated != size_code) {
        /* Dims already match (e.g. first partial build after a
         * load): the original _AllocAMap would have run at
         * load time, so record allocation without clearing. */
        s->gLastWorldSizeAllocated = (int16_t)size_code;
    }
    self->loop_state.cols = self->cols;
    self->loop_state.cols_m1 = self->cols - 1;
    self->loop_state.cols_p1 = self->cols + 1;
    self->loop_state.rows_m1 = self->rows - 1;
    self->loop_state.num_cells = World_num_cells(self);
    self->loop_state.cols_exp = (uint8_t)cols_exp;
    s->gNumCells = World_num_cells(self);
    s->gRovingFoodSources = 0;
    s->gYearRainFactor = 0;
    s->gYearTempFactor = 0;

    BuildCtx ctx;
    memset(&ctx, 0, sizeof ctx);
    ctx.w = self;
    ctx.s = s;
    ctx.cols = self->cols;
    ctx.rows = self->rows;
    ctx.cols_exp = cols_exp;
    ctx.n = World_num_cells(self);
    sl_bytes_init(&ctx.scratch);
    sl_bytes_resize(&ctx.scratch, (size_t)ctx.n);
    ctx.pres = World_layer(self, kCellHi1)->data;
    ctx.lo = World_layer(self, kCellLo)->data;
    ctx.next = ctx.scratch.data;
    BuildCtx *c = &ctx;

    /* Derived parameters (16-bit gauge arithmetic preserved). */
    const uint16_t mountains = (uint16_t)s->gMountainsPct;
    const uint16_t water = (uint16_t)s->gWaterPct;
    int count1, count2, ranges, river_count;
    int32_t len2;
    switch (size_code) {
        case 0x10:
            count1 = (uint16_t)(mountains * 6) >> 6;
            count2 = (uint16_t)(mountains * 20) >> 6;
            s->gMountHighBound =
                (int16_t)(-(((mountains & 0x7fe0) >> 5) - 11));
            s->gMountLowBound = (int16_t)(
                (((uint16_t)(-(mountains - 64)) & 0x7fe0) >> 5) +
                5);
            ranges = 12;
            len2 = rows / 6;
            river_count = ((uint16_t)(water * 18) >> 6) + 10;
            break;
        case 0:
            count2 = (mountains & 0x3ff0) >> 4;
            count1 = (mountains & 0x7fe0) >> 5;
            s->gMountHighBound = (int16_t)(11 - count1);
            s->gMountLowBound = (int16_t)(
                (((uint16_t)(-(mountains - 64)) & 0x7fe0) >> 5) +
                6);
            ranges = count1 + 2;
            len2 = rows / 8;
            river_count = ((water & 0x3ff0) >> 4) + 4;
            break;
        case 4:
            count1 = (mountains & 0x3ff0) >> 4;
            count2 = (uint16_t)(mountains * 12) >> 6;
            s->gMountHighBound =
                (int16_t)(-(((mountains & 0x7fe0) >> 5) - 11));
            s->gMountLowBound = (int16_t)(
                (((uint16_t)(-(mountains - 64)) & 0x7fe0) >> 5) +
                5);
            ranges = 10;
            len2 = rows / 8;
            river_count = ((uint16_t)(water * 12) >> 6) + 6;
            break;
        case 1:
        default:
            count1 = (mountains & 0x7fe0) >> 5;
            s->gMountHighBound = (int16_t)(11 - count1);
            s->gMountLowBound = (int16_t)(
                (((uint16_t)(-(mountains - 64)) & 0x7fe0) >> 5) +
                6);
            ranges = ((mountains & 0x3ff0) >> 4) + 4;
            len2 = rows / 8;
            count2 = (uint16_t)(mountains * 6) >> 6;
            river_count = ((uint16_t)(water * 6) >> 6) + 6;
            break;
    }
    if (count1 < 1) count1 = 1;
    if (count2 < 2) count2 = 2;
    int32_t len1 = (int32_t)mountains * rows / 128 + rows / 8;
    if (len1 < 20) len1 = 20;
    if (len2 < 20) len2 = 20;
    if (mountains == 0) ranges = 0;
    if (water == 0) river_count = 0;
    s->gRiverDownHillThresh = 11;
    c->next_river = 0;
    s->gMapHillOn = -1;
    s->gMapH20On = 0;
    s->gMapMoistOn = 0;
    s->gMapTempOn = 0;
    s->gMapSoilOn = 0;
    s->gMapKrillOn = 0;

    if (things == 5) {
        s->gWorldBuildPhase = 1;
        for (int i = 0; i < ranges; ++i) {
            const int32_t x =
                (uint16_t)build_qrandom(c) & (c->cols - 1);
            const int32_t y =
                (uint16_t)build_qrandom(c) & (c->rows - 1);
            s->gLastAlt = (int16_t)(
                (((uint16_t)(mountains * 0x38) >> 6) + 0x38) &
                0x78);
            build_range(c, x, y, len1, len2, count1, count2);
        }
        if (ranges == 0) {
            for (int cell = 0; cell < c->n; ++cell)
                c->pres[cell] =
                    (uint8_t)((c->pres[cell] & 0x87) | 8);
        } else {
            build_smooth_mountains(c);
        }
    }

    if (things == 3) {
        s->gWorldBuildPhase = 2;
        c->next_river = 0;
        for (int y = 0; y < c->rows; ++y) {
            for (int x = 0; x < c->cols; ++x) {
                const int cell = y * c->cols + x;
                c->lo[cell] &= 0x3f;
                if (y & 1) c->lo[cell] &= 0xc7;
                c->next[cell] = c->pres[cell];
            }
        }
        int best = 8;
        for (int i = 0; i < 8; ++i) {
            const int32_t x =
                (uint16_t)build_qrandom(c) & (c->cols - 1);
            const int32_t y =
                (uint16_t)build_qrandom(c) & (c->rows - 1);
            const int alt =
                c->pres[y * c->cols + x] & 0x78;
            if (alt >= best) {
                build_record_point(c, true, x, y);
                best = alt;
            }
        }
    }

    if (things == 5 || things == 3) {
        s->gWorldBuildPhase = 2;
        s->gMapH20On = -1;
        for (int i = 0; i < river_count; ++i) {
            int32_t x, y;
            if (ranges == 0) {
                x = (uint16_t)build_qrandom(c) & (c->cols - 1);
                y = (uint16_t)build_qrandom(c) & (c->rows - 1);
            } else {
                int32_t idx =
                    build_qrand(c, (int16_t)c->next_river);
                if (idx > 799) idx = 799;
                x = c->river[idx][0];
                y = c->river[idx][1];
            }
            const int32_t length =
                ((int32_t)water * c->cols / 64) *
                ((build_qrandom(c) & 0xf0) + 15) / 16;
            const int forbidden = build_random_dir(c);
            build_draw_river(c, x, y, length, forbidden);
        }
        build_smooth_water(c);
    }

    if (things == 4) {
        for (int cell = 0; cell < c->n; ++cell)
            c->pres[cell] &= 0xf8;
    }
    if (s->gOptionKey != 0) s->gFoodPct = 0x40;
    if ((things == 5 || things == 4) &&
        (s->gToxinsPct != 0 || s->gMutagensPct != 0 ||
         s->gFoodPct != 0 || s->gWallsPct != 0))
        build_place_artifacts(c);

    s->gClimateSmoothSteps = (int16_t)(
        -((((uint16_t)s->gRegionalPct & 0x1ff8) >> 3) - 10) &
        0xfffe);
    if (things == 5 || things == 2) {
        s->gWorldBuildPhase = 3;
        s->gMapH20On = -1;
        s->gMapMoistOn = -1;
        s->gMapHillOn = 0;
        s->gMapTempOn = 0;
        s->gMapSoilOn = 0;
        s->gMapKrillOn = 0;
        build_create_moisture(c);
    }
    if (things == 5 || things == 1) {
        s->gWorldBuildPhase = 4;
        s->gMapH20On = -1;
        s->gMapTempOn = -1;
        s->gMapHillOn = 0;
        s->gMapMoistOn = 0;
        s->gMapSoilOn = 0;
        s->gMapKrillOn = 0;
        build_create_temperature(c);
    }
    if (things == 5 || things == 3) {
        s->gWorldBuildPhase = 5;
        s->gMapSoilOn = -1;
        s->gMapH20On = 0;
        s->gMapHillOn = 0;
        s->gMapMoistOn = 0;
        s->gMapTempOn = 0;
        s->gMapKrillOn = 0;
        build_create_soil(c);
    }
    if (things == 5 || things == 3) {
        s->gWorldBuildPhase = 6;
        s->gMapKrillOn = -1;
        s->gMapH20On = 0;
        s->gMapHillOn = 0;
        s->gMapMoistOn = 0;
        s->gMapTempOn = 0;
        s->gMapSoilOn = 0;
        build_create_filter_food(c);
    }
    init_map_layer_sels(s);

    /* Renormalise buffers into their layers. */
    uint8_t *pres_layer = World_layer(self, kCellHi1)->data;
    uint8_t *lo_layer = World_layer(self, kCellLo)->data;
    if (c->lo != lo_layer)
        memcpy(lo_layer, c->lo, (size_t)c->n);
    if (c->pres != pres_layer)
        memcpy(pres_layer, c->pres, (size_t)c->n);
    sl_bytes_free(&ctx.scratch);

    if (s->gOptionKey != 0) {
        /* gDefs words 38..41 (DGROUP 0xd704..0xd70a); the
         * call is PrePopulate(animal, plant). */
        if (s->gCommandKey == 0)
            World_pre_populate(self, s->gDefsWords[39],
                               s->gDefsWords[38]);
        else
            World_pre_populate(self, s->gDefsWords[41],
                               s->gDefsWords[40]);
    }
    s->gYearRainFactor = get_rain_temp_factor_state(
        s, s->gYearRainfallVar, s->gYearRainfallPeak);
    s->gYearTempFactor = get_rain_temp_factor_state(
        s, s->gYearTempVar, s->gYearTempPeak);
    s->gShowWorldSteps = saved_show_steps;
    s->gDrawAllEditTiles = 1;
    s->gDrawAllMapCells = 1;
    s->gWorldBuildPhase = 0;
}
size_t World_species_alive(const World *self, bool is_animal,
                           int species) {
    size_t n = 0;
    const U16Vec *sp = is_animal ? &self->animal_member_species
                                 : &self->plant_member_species;
    const SlBytes *model = is_animal ? &self->animal_member_model
                                     : &self->plant_member_model;
    for (size_t i = 0; i < sp->size; ++i)
        if (sp->data[i] == (uint16_t)species &&
            (i + 1) * 0x26 <= model->size &&
            (model->data[i * 0x26 + 8] & 1))
            ++n;
    return n;
}


/* ---- Session 23 item 5: SpeciesLab/BiologyLab operations ---- */
static uint16_t lab_word(const uint8_t *p, size_t off) {
    return (uint16_t)(p[off] | (p[off + 1] << 8));
}
/* _SetConsistentState 2:0xe4ba: threshold recompute, age and
 * energy clamps, fathers-stuff/gestation clearing, then
 * _SetCommonState (set_common_state).  inner NULL for plants
 * (member genome pointer null in the original). */
static void lab_set_consistent_state(DailyIoOwner *owner,
                                     uint8_t *member,
                                     uint8_t *inner, int32_t cell,
                                     const CellLayers *layers,
                                     const EngineLoopHooks *hooks) {
    World *w = owner->w;
    EngineLoopState *ls = &w->loop_state;
    if (inner) {
        static const struct {
            uint8_t cap_off, hi_gene, lo_gene, hi_off, lo_off;
        } kThresh[3] = {
            {0x1e, 0x22, 0x25, 0x0e, 0x10}, /* health */
            {0x1c, 0x20, 0x23, 0x0a, 0x0c}, /* food */
            {0x1d, 0x21, 0x24, 0x06, 0x08}, /* water */
        };
        for (int i = 0; i < 3; ++i) {
            const uint32_t hi =
                (uint32_t)member[kThresh[i].cap_off] *
                inner[kThresh[i].hi_gene];
            uint32_t lo = (hi >> 8) * inner[kThresh[i].lo_gene];
            put_word(inner, kThresh[i].hi_off, (uint16_t)hi);
            put_word(inner, kThresh[i].lo_off, (uint16_t)lo);
            if (lo == hi) {
                if (lo == 0)
                    put_word(inner, kThresh[i].hi_off,
                             (uint16_t)(lab_word(
                                            inner,
                                            kThresh[i].hi_off) +
                                        1));
                else
                    put_word(inner, kThresh[i].lo_off,
                             (uint16_t)(lab_word(
                                            inner,
                                            kThresh[i].lo_off) -
                                        1));
            }
        }
        const uint32_t gest_cap =
            ((uint32_t)inner[0x26] + 1) * 2;
        if (gest_cap < lab_word(inner, 4))
            put_word(inner, 4, (uint16_t)gest_cap);
        /* Session 60: exact 16-bit-shift age base via
         * _GetAnimalAgeParams (the old 32-bit shift diverged
         * when bit 15 set or exp >= 16). */
        int32_t age_a = 0, age_b = 0, age_c = 0;
        get_animal_age_params(member, inner, ls->life_span_exp,
                              &age_a, &age_b, &age_c);
        const uint32_t max_age = (uint32_t)age_a;
        if (max_age < lab_word(member, 0x16))
            put_word(member, 0x16, (uint16_t)max_age);
        const int gender = inner[0x28] & 3;
        if ((lab_word(inner, 0x1a) != 0 ||
             lab_word(inner, 0x1c) != 0) &&
            (gender != 1 || lab_word(inner, 4) == 0))
            owner_forget_fathers_member(owner, member);
        if (gender != 1 && gender != 2)
            put_word(inner, 4, 0);
    }
    if (((uint32_t)member[0x1c] << 8) < lab_word(member, 0xc))
        put_word(member, 0xc, (uint16_t)(member[0x1c] << 8));
    if (((uint32_t)member[0x1d] << 8) < lab_word(member, 0x10))
        put_word(member, 0x10, (uint16_t)(member[0x1d] << 8));
    if (((uint32_t)member[0x1e] << 8) < lab_word(member, 0xa))
        put_word(member, 0xa, (uint16_t)(member[0x1e] << 8));
    if (member[0x1f] < member[0x15])
        put_word(member, 0x14, (uint16_t)(member[0x1f] << 8));
    set_common_state(ls, member, inner, cell, layers, &w->rng,
                     hooks);
}
/* Session 60: _UpdateAllSpeciesTimeStuff 4:0x5c30, called on
 * Physics accept when ticks/pre-gestation/pre-growth/
 * lifespan changed.  Cells ascending; presence bit 0x80;
 * member resolved by cell index with species check (port
 * equivalent of _FindOrgotXYSpecies; NULL member guarded --
 * the original dereferences it, labelled deviation).
 * _SetConsistentState per animal (thresholds, clamps,
 * _SetCommonState with its QRand draw, in cell order), then
 * age rescale iff lifespan exponent changed.  Entry
 * _SZ_ServiceSong has no port counterpart here (presentation
 * no-op).  Returns animals processed. */
int World_update_all_species_time_stuff(World *w, int old_exp,
                                        int new_exp) {
    if (!w) return 0;
    const int32_t n = World_num_cells(w);
    if (n <= 0) return 0;
    DailyIoOwner owner;
    DailyIoOwner_init(&owner, w);
    CellLayers layers;
    DailyIoOwner_layers(&owner, &layers);
    EngineLoopHooks hooks;
    DailyIoOwner_kill_hooks(&owner, &hooks);
    const SlBytes *animal_layer = World_layer(w, kAnimalCell);
    int processed = 0;
    for (int32_t cell = 0; cell < n; ++cell) {
        if ((size_t)cell >= animal_layer->size) break;
        const uint8_t b = animal_layer->data[cell];
        if (!(b & 0x80)) continue;
        if ((size_t)cell >= w->animal_cell_index.size) continue;
        const int32_t slot = w->animal_cell_index.data[cell];
        if (slot < 0 ||
            (size_t)slot >= w->animal_member_species.size ||
            w->animal_member_species.data[slot] != (b & 0x1f) ||
            (size_t)(slot + 1) * 0x26 >
                w->animal_member_model.size)
            continue;
        uint8_t *member =
            w->animal_member_model.data + (size_t)slot * 0x26;
        uint8_t *inner =
            (size_t)(slot + 1) * 58 <= w->animal_inner_model.size
                ? w->animal_inner_model.data + (size_t)slot * 58
                : NULL;
        lab_set_consistent_state(&owner, member, inner, cell,
                                 &layers, &hooks);
        if (new_exp != old_exp) {
            unsigned nn = (unsigned)new_exp & 0xffu;
            unsigned oo = (unsigned)old_exp & 0xffu;
            uint32_t age = lab_word(member, 0x16);
            uint32_t v = nn >= 32 ? 0u : (age << nn);
            v = oo >= 32 ? 0u : (v >> oo);
            put_word(member, 0x16, (uint16_t)(v + 1));
        }
        ++processed;
    }
    DailyIoOwner_free(&owner);
    return processed;
}
/* _ModifyOneInPopulation 4:0x6b4c: _gMutationExp saved, set
 * to 6, restored; asexual genetics from the proto genome;
 * stage/gender fixups; _SetConsistentState. */
static void lab_modify_one(DailyIoOwner *owner, int32_t cell,
                           bool is_animal, uint8_t *proto,
                           uint8_t *proto_inner, uint8_t *member,
                           uint8_t *inner,
                           const CellLayers *layers,
                           const EngineLoopHooks *hooks) {
    World *w = owner->w;
    EngineLoopState *ls = &w->loop_state;
    const int16_t saved_mutation = ls->mutation_exp;
    ls->mutation_exp = 6;
    if (!is_animal) {
        uint8_t genes[10];
        memcpy(genes, proto + 0x44, sizeof genes);
        mutate_plant_genome(ls, genes, proto[0x31], &w->rng);
        memcpy(member + 0x1c, genes, sizeof genes);
        const uint8_t stage = proto[0x4a] & 0xc0;
        if (stage == 0x40 || stage == 0x80) {
            member[0x22] &= 0x3f;
            member[0x22] |=
                (SimRng_q_random(&w->rng) & 1) == 0 ? 0x80 : 0x40;
        }
    } else {
        uint8_t genes[34];
        memcpy(genes, proto + 0x44, 10);
        memcpy(genes + 10, proto_inner + 0x1e, 24);
        mutate_animal_genome(ls, genes, proto[0x31], &w->rng);
        memcpy(member + 0x1c, genes, 10);
        memcpy(inner + 0x1e, genes + 10, 24);
        if (w->state.gTheSelectedScenario == 5) {
            DisasterState ds;
            DisasterState_init(&ds);
            ds.create_immortal = w->state.gCreateImmortalMutants;
            ds.create_filter = w->state.gCreateFilterMutants;
            ds.create_carnivore =
                w->state.gCreateCarnivoreMutants;
            ds.use_alternate_ga = w->state.gUseAlternateGA;
            ds.selected_scenario = w->state.gTheSelectedScenario;
            ds.num_animal_species = w->state.gNumAnimalSpecies;
            ds.num_plant_species = w->state.gNumPlantSpecies;
            touch_up_mutant_genes(member, inner, &ds, &w->rng);
        }
        check_animal_mutation(member, inner, proto, hooks);
        if ((get_gender_gene_val(proto_inner) & 2) == 0) {
            inner[0x28] &= 0xfc;
            const int female_pct =
                get_female_pct_gene_val(proto + 0x28);
            if ((SimRng_random(&w->rng) & 0x7f) <
                (female_pct << 3))
                inner[0x28] |= 1;
        }
    }
    lab_set_consistent_state(owner, member, inner, cell, layers,
                             hooks);
    ls->mutation_exp = saved_mutation;
}
bool World_population_to_prototype(World *self, bool is_animal,
                                   int16_t index) {
    Proto1012Vec *protos;
    if (!self || World_num_cells(self) <= 0) return false;
    protos = is_animal ? &self->zoo_protos : &self->leaf_protos;
    if (index < 0 || (size_t)index >= protos->size) return false;
    DailyIoOwner owner;
    DailyIoOwner_init(&owner, self);
    /* Original argument at 8:0x2edb is (_gBlabAnimals == 0);
     * the lifted callee takes is_animal. */
    do_population2_prototype(&owner.io,
                             protos->data[index].bytes, is_animal);
    DailyIoOwner_sync_populations(&owner);
    DailyIoOwner_free(&owner);
    return true;
}
bool World_prototype_to_population(World *self, bool is_animal,
                                   int16_t index) {
    Proto1012Vec *protos;
    uint8_t *proto, *proto_inner = NULL;
    if (!self || World_num_cells(self) <= 0) return false;
    protos = is_animal ? &self->zoo_protos : &self->leaf_protos;
    if (index < 0 || (size_t)index >= protos->size) return false;
    if (is_animal &&
        self->zoo_proto_inner.size < ((size_t)index + 1) * 58)
        return false;
    DailyIoOwner owner;
    DailyIoOwner_init(&owner, self);
    /* Session 28 item 3 (metamorphic, ASan): resolve proto
     * pointers AFTER DailyIoOwner_init -- its
     * world_reserve_species_storage can realloc the proto
     * vector (e.g. a World_copy whose capacity == size), so
     * pointers taken before it dangle (heap-use-after-free
     * in lab_modify_one). */
    proto = protos->data[index].bytes;
    if (is_animal)
        proto_inner = self->zoo_proto_inner.data + (size_t)index * 58;
    CellLayers layers;
    DailyIoOwner_layers(&owner, &layers);
    EngineLoopHooks hooks;
    DailyIoOwner_kill_hooks(&owner, &hooks);
    if (is_animal) {
        /* _ModifyAnimalPopulationGenome 4:0x6c52: member
         * blocks of the selected species, alive bit only;
         * cell reconstructed from inner x/y and _gColsExp. */
        for (size_t i = 0; i < self->animal_member_species.size;
             ++i) {
            uint8_t *member =
                self->animal_member_model.data + i * 0x26;
            uint8_t *inner =
                self->animal_inner_model.data + i * 58;
            if (self->animal_member_species.data[i] !=
                    (uint16_t)index ||
                !(member[8] & 1))
                continue;
            const int32_t cell =
                (int32_t)(inner[2] << self->loop_state.cols_exp) +
                (inner[0] | (inner[1] << 8));
            lab_modify_one(&owner, cell, true, proto, proto_inner,
                           member, inner, &layers, &hooks);
        }
    } else {
        /* _ModifyPlantPopulationGenome 4:0x6d44: every cell's
         * plant pointer, in cell order, with no species
         * check in the original -- preserved quirk: all
         * plant species are rewritten from the selected
         * proto. */
        const int32_t n = World_num_cells(self);
        for (int32_t cell = 0; cell < n; ++cell) {
            uint8_t *member = owner.plant_ptrs[cell];
            if (!member) continue;
            lab_modify_one(&owner, cell, false, proto, NULL,
                           member, NULL, &layers, &hooks);
        }
    }
    DailyIoOwner_sync_populations(&owner);
    DailyIoOwner_free(&owner);
    return true;
}
bool World_create_species(World *self, bool is_animal) {
    Proto1012Vec *protos;
    SpeciesRecordVec *records;
    if (!self || World_num_cells(self) <= 0) return false;
    protos = is_animal ? &self->zoo_protos : &self->leaf_protos;
    records =
        is_animal ? &self->animal_records : &self->plant_records;
    if (protos->size >= 32) return false;
    const int16_t index = (int16_t)protos->size;
    /* _CreateNewSpecies 4:0x6e30: initialize at the next slot
     * (blab-string name not extracted; left empty), blank
     * icon tile into all four species tiles, count++ (in
     * World_initialize_species append duty), icon common
     * colour. */
    uint8_t *proto =
        World_initialize_species(self, is_animal, index, NULL);
    if (!proto) return false;
    if (records->size == (size_t)index) {
        SpeciesRecord blank;
        SpeciesRecord_init(&blank);
        SL_VEC_PUSH(*records, blank);
    }
    if (self->species_tile_bank.data) {
        const int blank_tile = is_animal ? 0x218 : 0x219;
        const int dst_base =
            ((int)index + (is_animal ? 0x40 : 0xc0)) * 4;
        if (blank_tile < self->species_tile_bank_tiles &&
            dst_base + 4 <= self->species_tile_bank_tiles) {
            uint8_t blank[128];
            memcpy(blank,
                   self->species_tile_bank.data +
                       (size_t)blank_tile * 128,
                   sizeof blank);
            for (int part = 0; part < 4; ++part)
                memcpy(self->species_tile_bank.data +
                           (size_t)(dst_base + part) * 128,
                       blank, sizeof blank);
            genome_store_icon_common_color(
                self->species_tile_bank.data,
                self->species_tile_bank_tiles, is_animal, index,
                proto);
        }
    }
    /* _ProcBiologyLab case 0xc06 tail: history 0x17 (kind
     * 0 animal / 1 plant) and data-log species-created. */
    if (self->has_bio)
        record_history(&self->bio, &self->state, true,
                       (uint8_t)index, is_animal ? 0 : 1, 0x17,
                       NULL);
    DailyIoOwner owner;
    DailyIoOwner_init(&owner, self);
    /* Re-resolve after owner init (reserve may realloc). */
    proto = protos->data[index].bytes;
    (void)daily_data_log_species_created(&owner.io, proto,
                                         is_animal);
    DailyIoOwner_free(&owner);
    return true;
}

bool World_speciate_action(World *self, int action, bool plant,
                           int source, int target,
                           int32_t member_number,
                           int *out_target,
                           int32_t *out_number) {
    if (!self || source < 0 || source >= 32) return false;
    const bool is_animal = !plant;
    Proto1012Vec *protos =
        is_animal ? &self->zoo_protos : &self->leaf_protos;
    if ((size_t)source >= protos->size) return false;
    /* Resolve member by species + number (hilite identity). */
    SlBytes *model = is_animal ? &self->animal_member_model
                               : &self->plant_member_model;
    const U16Vec *mspec = is_animal ? &self->animal_member_species
                                    : &self->plant_member_species;
    uint8_t *member = NULL;
    size_t slot = 0;
    for (size_t i = 0; i < mspec->size; ++i) {
        if (mspec->data[i] != (uint16_t)source) continue;
        if ((i + 1) * 0x26 > model->size) break;
        uint8_t *m = model->data + i * 0x26;
        if (!(m[8] & 1)) continue;
        const int32_t num =
            (int32_t)((uint32_t)m[4] | ((uint32_t)m[5] << 8) |
                      ((uint32_t)m[6] << 16) |
                      ((uint32_t)m[7] << 24));
        if (num == member_number) { member = m; slot = i; break; }
    }
    if (!member) return false;
    int cell = -1;
    if (is_animal) {
        if ((slot + 1) * 58 <= self->animal_inner_model.size) {
            const uint8_t *in =
                self->animal_inner_model.data + slot * 58;
            cell = in[2] * self->cols + (in[0] | (in[1] << 8));
        }
    } else if (slot < self->plant_member_cell.size) {
        cell = self->plant_member_cell.data[slot];
    }
    if (action == 0) {
        uint8_t *proto = protos->data[source].bytes;
        SlBytes *inners = is_animal ? &self->zoo_proto_inner
                                    : &self->leaf_proto_inner;
        uint8_t *pinner =
            is_animal && (size_t)(source + 1) * 58 <= inners->size
                ? inners->data + (size_t)source * 58 : NULL;
        uint8_t *minner =
            is_animal && (slot + 1) * 58 <=
                             self->animal_inner_model.size
                ? self->animal_inner_model.data + slot * 58
                : NULL;
        copy_orgot_genome(proto + 0x28, member, pinner, minner);
        if (out_target) *out_target = source;
        if (out_number) *out_number = member_number;
        return true;
    }
    if (action == 2) {
        if (target < 0 || target >= 32 || target == source ||
            (size_t)target >= protos->size || cell < 0)
            return false;
        DailyIoOwner owner;
        DailyIoOwner_init(&owner, self);
        owner_change_species(&owner, is_animal, member, cell,
                             (int16_t)source, (int16_t)target);
        DailyIoOwner_free(&owner);
        if (out_target) *out_target = target;
        if (out_number)
            *out_number =
                (int32_t)((uint32_t)member[4] |
                          ((uint32_t)member[5] << 8) |
                          ((uint32_t)member[6] << 16) |
                          ((uint32_t)member[7] << 24));
        return true;
    }
    if (action != 1 || cell < 0 || protos->size >= 32)
        return false;
    /* New species: _CreateNewSpecies (name from blab table
     * in original; port fallback label here, renamed by
     * user in SpeciesLab), history, change, genome, icons. */
    const int index = (int)protos->size;
    uint8_t *proto = World_initialize_species(
        self, is_animal, (int16_t)index,
        is_animal ? "New Animal" : "New Plant");
    if (!proto) return false;
    SpeciesRecordVec *records =
        is_animal ? &self->animal_records : &self->plant_records;
    if (records->size == (size_t)index) {
        SpeciesRecord blank;
        SpeciesRecord_init(&blank);
        SL_VEC_PUSH(*records, blank);
    }
    if (self->has_bio) {
        record_history(&self->bio, &self->state, true,
                       (uint8_t)source, plant ? 1 : 0, 0x3c,
                       NULL);
        record_history(&self->bio, &self->state, true,
                       (uint8_t)index, plant ? 1 : 0, 0x19,
                       NULL);
    }
    /* Member pointer may have moved if initialize reserved
     * model capacity: re-resolve by slot (slot identity is
     * stable; models only grow). */
    member = model->data + slot * 0x26;
    {
        DailyIoOwner owner;
        DailyIoOwner_init(&owner, self);
        owner_change_species(&owner, is_animal, member, cell,
                             (int16_t)source, (int16_t)index);
        proto = protos->data[index].bytes;
        SlBytes *inners = is_animal ? &self->zoo_proto_inner
                                    : &self->leaf_proto_inner;
        uint8_t *pinner =
            is_animal && (size_t)(index + 1) * 58 <= inners->size
                ? inners->data + (size_t)index * 58 : NULL;
        uint8_t *minner =
            is_animal && (slot + 1) * 58 <=
                             self->animal_inner_model.size
                ? self->animal_inner_model.data + slot * 58
                : NULL;
        copy_orgot_genome(proto + 0x28, member, pinner, minner);
        (void)daily_data_log_species_created(&owner.io, proto,
                                             is_animal);
        DailyIoOwner_free(&owner);
    }
    if (self->species_tile_bank.data) {
        const int src_base =
            (source + (is_animal ? 0x40 : 0xc0)) * 4;
        const int dst_base =
            (index + (is_animal ? 0x40 : 0xc0)) * 4;
        if (src_base + 4 <= self->species_tile_bank_tiles &&
            dst_base + 4 <= self->species_tile_bank_tiles) {
            memcpy(self->species_tile_bank.data +
                       (size_t)dst_base * 128,
                   self->species_tile_bank.data +
                       (size_t)src_base * 128,
                   512);
            genome_modify_icons(self->species_tile_bank.data,
                                self->species_tile_bank_tiles,
                                is_animal,
                                protos->data[index].bytes,
                                self->fix_icon_recolour,
                                &self->rng);
        }
    }
    self->state.gSelectedOrgot = (int16_t)index;
    self->state.gMeatLeafSelect = plant ? 2 : 1;
    self->state.gRedrawDashboard = 1;
    if (out_target) *out_target = index;
    if (out_number)
        *out_number =
            (int32_t)((uint32_t)member[4] |
                      ((uint32_t)member[5] << 8) |
                      ((uint32_t)member[6] << 16) |
                      ((uint32_t)member[7] << 24));
    return true;
}
bool World_copy_species(World *self, bool is_animal,
                        int16_t index) {
    Proto1012Vec *protos;
    if (!self || World_num_cells(self) <= 0) return false;
    protos = is_animal ? &self->zoo_protos : &self->leaf_protos;
    if (index < 0 || (size_t)index >= protos->size ||
        protos->size >= 32)
        return false;
    DailyIoOwner owner;
    DailyIoOwner_init(&owner, self);
    const int16_t dst = owner_copy_species(&owner, is_animal, index);
    DailyIoOwner_sync_populations(&owner);
    DailyIoOwner_free(&owner);
    if (dst < 0) return false;
    /* _ProcBiologyLab case 0xc0a: history 0x17 for the source
     * selection. */
    if (self->has_bio)
        record_history(&self->bio, &self->state, true,
                       (uint8_t)index, is_animal ? 0 : 1, 0x17,
                       NULL);
    return true;
}

/* ---- Session 28 item 2: BioLab delete/load/save, GenePool -- */
int32_t World_delete_species(World *self, bool is_animal,
                             int16_t index) {
    Proto1012Vec *protos;
    SpeciesRecordVec *records;
    SlBytes *inner;
    U16Vec *member_species;
    SlBytes *cell_layer;
    int32_t killed;
    size_t i;
    if (!self || World_num_cells(self) <= 0) return -1;
    protos = is_animal ? &self->zoo_protos : &self->leaf_protos;
    records =
        is_animal ? &self->animal_records : &self->plant_records;
    inner = is_animal ? &self->zoo_proto_inner
                      : &self->leaf_proto_inner;
    member_species = is_animal ? &self->animal_member_species
                               : &self->plant_member_species;
    if (index < 0 || (size_t)index >= protos->size) return -1;
    /* _DeleteASpecies head: data-log DELE for the proto
     * (daily_data_log_species_deleted, gate DUMP_OPT_DELE),
     * then free members/storage. */
    {
        DailyIoOwner owner;
        DailyIoOwner_init(&owner, self);
        (void)daily_data_log_species_deleted(
            &owner.io, protos->data[index].bytes, is_animal);
        DailyIoOwner_free(&owner);
    }
    killed = World_free_one_species(self, is_animal, index);
    if (killed < 0) return -1;
    /* Session 28 item 5: sync records from live protos + tile
     * bank before shifting, so edited icons survive a caller
     * resyncing tiles from records (main.c picker_species_
     * resync) instead of reverting to the last-saved icons. */
    for (i = 0; i < protos->size; ++i)
        world_sync_species_record(self, is_animal, (int16_t)i);
    {
        const size_t old_size = protos->size;
        /* Remove proto/record/inner, shift later species down. */
        for (i = (size_t)index + 1; i < protos->size; ++i) {
            protos->data[i - 1] = protos->data[i];
            protos->data[i - 1].bytes[0x3e8] = (uint8_t)(i - 1);
            put_word(protos->data[i - 1].bytes, 0x3e6,
                     (uint16_t)(((i - 1) +
                                 (is_animal ? 0x40 : 0xc0)) * 4));
        }
        /* Tile-bank slots and census buffers shift with the
         * species (owner_delete_species has done this since
         * session 12; this BioLab path did not, so shifted
         * species inherited the deleted species' icons and
         * census stats at the next save -- item 5 regression). */
        {
            CensusStatsBuffer **buffers = is_animal
                ? self->census_buffers.zoo
                : self->census_buffers.leaf;
            uint8_t **buffer_protos = is_animal
                ? self->census_buffers.zoo_proto
                : self->census_buffers.leaf_proto;
            census_buffer_free_one(&self->census_buffers, is_animal,
                                   index);
            for (i = (size_t)index; i + 1 < old_size && i + 1 < 32;
                 ++i) {
                buffers[i] = buffers[i + 1];
                buffer_protos[i] =
                    i + 1 < old_size ? protos->data[i].bytes : NULL;
            }
            if (old_size > 0 && old_size - 1 < 32) {
                buffers[old_size - 1] = NULL;
                buffer_protos[old_size - 1] = NULL;
            }
            if (self->species_tile_bank.data && old_size > 0) {
                const int first =
                    ((int)index + (is_animal ? 0x40 : 0xc0)) * 4;
                const int last = ((int)old_size - 1 +
                                  (is_animal ? 0x40 : 0xc0)) * 4;
                if (last + 4 <= self->species_tile_bank_tiles) {
                    if (last > first)
                        memmove(self->species_tile_bank.data +
                                    (size_t)first * 128,
                                self->species_tile_bank.data +
                                    (size_t)(first + 4) * 128,
                                (size_t)(last - first) * 128);
                    memset(self->species_tile_bank.data +
                               (size_t)last * 128,
                           0xdd, 4 * 128);
                }
            }
        }
    }
    if (protos->size > 0) protos->size--;
    if ((size_t)index < records->size) {
        SpeciesRecord_free(&records->data[index]);
        for (i = (size_t)index + 1; i < records->size; ++i)
            records->data[i - 1] = records->data[i];
        records->size--;
        /* Moved-from tail slot: re-init so a later push/free
         * of the vector does not double-free. */
        SpeciesRecord_init(&records->data[records->size]);
    }
    if (inner->size >= (size_t)(index + 1) * 58) {
        memmove(inner->data + (size_t)index * 58,
                inner->data + (size_t)(index + 1) * 58,
                inner->size - (size_t)(index + 1) * 58);
        inner->size -= 58;
    }
    /* Renumber member species tags above the deleted index. */
    for (i = 0; i < member_species->size; ++i)
        if (member_species->data[i] > (uint16_t)index)
            member_species->data[i]--;
    /* Cell layer species field [V _DeleteASpecies tail]:
     * (byte & 0x1f) > index decrements, high bits kept. */
    cell_layer = World_layer(self,
                             is_animal ? kAnimalCell : kPlantCell);
    if (cell_layer)
        for (i = 0; i < cell_layer->size; ++i) {
            const uint8_t sp = cell_layer->data[i] & 0x1f;
            if (sp > (uint8_t)index)
                cell_layer->data[i] =
                    (uint8_t)((cell_layer->data[i] & 0xe0) |
                              (sp - 1));
        }
    {
        int16_t *count = is_animal
                             ? &self->state.gNumAnimalSpecies
                             : &self->state.gNumPlantSpecies;
        if (*count > (int16_t)protos->size)
            *count = (int16_t)protos->size;
    }
    return killed;
}
int World_delete_all_species(World *self, bool is_animal) {
    Proto1012Vec *protos;
    int deleted = 0;
    if (!self) return 0;
    protos = is_animal ? &self->zoo_protos : &self->leaf_protos;
    while (protos->size > 0) {
        if (World_delete_species(
                self, is_animal,
                (int16_t)(protos->size - 1)) < 0)
            break;
        ++deleted;
    }
    return deleted;
}
static void put_be16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}
static void put_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}
bool World_save_species_bytes(World *self, bool is_animal,
                              int16_t index, SlBytes *out) {
    Proto1012Vec *protos;
    SpeciesRecordVec *records;
    const char *tag;
    size_t first, count, i;
    uint8_t header[128];
    uint8_t chunk[22];
    if (!self || !out) return false;
    protos = is_animal ? &self->zoo_protos : &self->leaf_protos;
    records =
        is_animal ? &self->animal_records : &self->plant_records;
    if (index >= 0) {
        if ((size_t)index >= protos->size ||
            (size_t)index >= records->size)
            return false;
        first = (size_t)index;
        count = 1;
        tag = is_animal ? "SPAL" : "SPPL";
    } else {
        first = 0;
        count = records->size < protos->size ? records->size
                                              : protos->size;
        tag = is_animal ? "SLAS" : "SLPS";
    }
    /* Session 28 item 5: an empty set would write a count-0
     * file the loader rejects; fail instead.  Validate record
     * sizes before touching *out, so a failed save leaves the
     * caller's buffer (and any retry) intact. */
    if (count == 0) return false;
    for (i = 0; i < count; ++i)
        if (records->data[first + i].raw.size !=
            (is_animal ? 384u : 680u))
            return false;
    /* Records synced from live protos first (gauges/genome/
     * icons), exactly as the .LIF save does. */
    for (i = 0; i < count; ++i)
        world_sync_species_record(self, is_animal,
                                  (int16_t)(first + i));
    sl_bytes_clear(out);
    memset(header, 0, sizeof header);
    {   /* MacBinary name: first species name, Pascal at +0
         * (session 31; was blank, strict interchange rejects). */
        const char *nm =
            sl_string_cstr(&records->data[first].name);
        size_t nl = strlen(nm);
        if (nl > 63) nl = 63;
        header[1] = (uint8_t)nl; /* length at +1, name at +2 */
        memcpy(header + 2, nm, nl);
    }
    memcpy(header + 65, tag, 4);      /* MacBinary type */
    memcpy(header + 69, "SMLS", 4);   /* creator */
    header[74] = world_color_flag(self);
    put_be32(header + 83,
             (uint32_t)(22 + count * (is_animal ? 384 : 680)));
    sl_bytes_append(out, header, sizeof header);
    memset(chunk, 0, sizeof chunk);
    memcpy(chunk, tag, 4);
    put_be32(chunk + 4,
             (uint32_t)(count * (is_animal ? 384 : 680)));
    /* field8 + timestamp: 0 (see world.h). */
    put_be16(chunk + 16, 1); /* chunk version */
    put_be16(chunk + 18, is_animal ? 1 : 0);
    put_be16(chunk + 20, (uint16_t)count);
    sl_bytes_append(out, chunk, sizeof chunk);
    for (i = 0; i < count; ++i) {
        const SpeciesRecord *r = &records->data[first + i];
        sl_bytes_append(out, r->raw.data, r->raw.size);
    }
    {   /* Pad data fork to 128-byte boundary (MacBinary). */
        size_t fork = 22 + count * (is_animal ? 384 : 680);
        static const uint8_t zeros[128] = {0};
        if (fork % 128)
            sl_bytes_append(out, zeros, 128 - fork % 128);
    }
    return true;
}
int World_load_species_bytes(World *self, bool is_animal,
                             bool replace_set,
                             const SlBytes *data) {
    SpeciesFile file;
    SlString error;
    Proto1012Vec *protos;
    SpeciesRecordVec *records;
    SlBytes *inner;
    size_t want, i;
    int loaded = 0;
    if (!self || !data || World_num_cells(self) <= 0) return -1;
    SpeciesFile_init(&file);
    sl_string_init(&error);
    if (!parse_species_file(data, &file, &error) ||
        file.is_animal != is_animal || file.records.size == 0 ||
        /* Load One/Set must match single/set chunk tag. */
        ((memcmp(file.chunk_tag, "SLAS", 4) == 0 ||
          memcmp(file.chunk_tag, "SLPS", 4) == 0) != replace_set)) {
        SpeciesFile_free(&file);
        sl_string_free(&error);
        return -1;
    }
    sl_string_free(&error);
    protos = is_animal ? &self->zoo_protos : &self->leaf_protos;
    records =
        is_animal ? &self->animal_records : &self->plant_records;
    inner = is_animal ? &self->zoo_proto_inner
                      : &self->leaf_proto_inner;
    /* Session 28 item 5: load-one at the 32-species cap used
     * to return 0, which the picker reported as success.
     * Fail before mutating anything. */
    if (!replace_set && protos->size >= 32) {
        SpeciesFile_free(&file);
        return -1;
    }
    /* Sync existing records from protos/bank first (edited
     * icons survive the caller's tile resync), as delete. */
    for (i = 0; i < protos->size; ++i)
        world_sync_species_record(self, is_animal, (int16_t)i);
    if (replace_set)
        World_delete_all_species(self, is_animal);
    want = replace_set ? file.records.size : 1;
    if (want > 32) want = 32; /* _gLoadSpeciesSet loop bound */
    for (i = 0; i < want && protos->size < 32; ++i) {
        const size_t index = protos->size;
        SpeciesRecord rec;
        Proto1012 proto;
        SpeciesRecord_init(&rec);
        SpeciesRecord_copy(&rec, &file.records.data[i]);
        /* Keep records/protos index-aligned even if a prior
         * create left a blank tail record. */
        while (records->size < index) {
            SpeciesRecord blank;
            SpeciesRecord_init(&blank);
            world_blank_species_record(&blank, is_animal);
            SL_VEC_PUSH(*records, blank);
        }
        if (records->size == index) {
            SL_VEC_PUSH(*records, rec);
        } else {
            SpeciesRecord_free(&records->data[index]);
            records->data[index] = rec;
        }
        build_proto(&records->data[index], index, &proto,
                    file.header.color_flag);
        put_word(proto.bytes, 0x3e6,
                 (uint16_t)((index + (is_animal ? 0x40 : 0xc0)) * 4));
        SL_VEC_PUSH(*protos, proto);
        /* Install the loaded icons into the bank slot (a stale
         * slot would overwrite them at the next save) and drop
         * any census buffer a previous occupant left behind. */
        world_install_record_icons(self, is_animal, (int16_t)index,
                                   file.header.color_flag);
        census_buffer_free_one(&self->census_buffers, is_animal,
                               (int16_t)index);
        while (inner->size < (index + 1) * 58)
            sl_bytes_append(inner, "\0", 1);
        memset(inner->data + index * 58, 0, 58);
        if (is_animal)
            for (int g = 0; g < 24; ++g)
                inner->data[index * 58 + 0x1e + (size_t)g] =
                    byte_at(&records->data[index].raw,
                            40 + (size_t)g);
        {
            int16_t *count =
                is_animal ? &self->state.gNumAnimalSpecies
                          : &self->state.gNumPlantSpecies;
            if (*count < (int16_t)(index + 1))
                *count = (int16_t)(index + 1);
        }
        ++loaded;
    }
    SpeciesFile_free(&file);
    return loaded > 0 ? loaded : -1;
}
bool World_genepool_alleles(World *self, bool is_animal,
                            int16_t index, int dgene_sel,
                            uint32_t counts[6], uint32_t *total,
                            bool present[6]) {
    Proto1012Vec *protos;
    uint16_t pool[64];
    int i;
    if (counts) memset(counts, 0, 6 * sizeof counts[0]);
    if (present) memset(present, 0, 6 * sizeof present[0]);
    if (total) *total = 0;
    if (!self || !counts || !total || !present) return false;
    protos = is_animal ? &self->zoo_protos : &self->leaf_protos;
    if (index < 0 || (size_t)index >= protos->size) return false;
    if (dgene_sel < 1 || dgene_sel > (is_animal ? 9 : 6))
        return false;
    {
        DailyIoOwner owner;
        DailyIoOwner_init(&owner, self);
        daily_discrete_gene_pool(&owner.io,
                                 protos->data[index].bytes,
                                 is_animal ? 0 : 1,
                                 (int16_t)dgene_sel, pool);
        DailyIoOwner_free(&owner);
    }
    for (i = 0; i < 64; ++i) *total += pool[i];
    for (i = 0; i < 6; ++i) counts[i] = pool[i];
    /* Present alleles: _DrawAlleleGraph local_30 -- the same
     * discrete bucket mapping applied to the proto (animal
     * inner at zoo_proto_inner).  Multi-allele genes (season
     * bits, diet bits, pred/prey tags) can mark several. */
    {
        /* Session 41 correction: _DrawAlleleGraph receives
         * proto+0x28 (the orgot genome base, caller
         * 10:0xa5f0 di = proto+0x28) and reads head bytes at
         * +0x22/+0x23/+0x24 from there; the port previously
         * read them from the proto base (always zero). */
        const uint8_t *m = protos->data[index].bytes + 0x28;
        const uint8_t *in =
            is_animal && self->zoo_proto_inner.size >=
                             (size_t)(index + 1) * 58
                ? self->zoo_proto_inner.data + (size_t)index * 58
                : NULL;
        if (!is_animal) {
            switch (dgene_sel) {
                case 1: present[(m[0x22] & 0xc0) >> 6] = true;
                    if (((m[0x22] & 0xc0) >> 6) == 1 ||
                        ((m[0x22] & 0xc0) >> 6) == 2)
                        present[1] = present[2] = true;
                    break;
                case 2: present[(m[0x22] & 0x30) >> 4] = true;
                    break;
                case 3: {
                    static const int8_t kMap[4] = {0, 3, 1, 2};
                    present[kMap[(m[0x22] & 0xc) >> 2]] = true;
                    break;
                }
                case 4: present[m[0x24] >> 6] = true; break;
                case 5: present[(m[0x22] & 2) ? 1 : 0] = true;
                    break;
                case 6: present[(m[0x22] & 1) ? 0 : 1] = true;
                    break;
                default: break;
            }
        } else if (in) {
            switch (dgene_sel) {
                case 1: {
                    const int g = get_gender_gene_val(in);
                    if (g >= 0 && g < 6) present[g] = true;
                    if (g == 0 || g == 1)
                        present[0] = present[1] = true;
                    break;
                }
                case 2:
                    for (i = 0; i < 4; ++i)
                        if (m[0x24] & (1 << i)) present[i] = true;
                    break;
                case 3: {
                    static const uint8_t kBit[6] = {
                        0x20, 0x10, 0x08, 0x40, 0x80, 0x04};
                    for (i = 0; i < 6; ++i)
                        if (in[0x28] & kBit[i]) present[i] = true;
                    break;
                }
                case 4: {
                    static const int8_t kMap[4] = {2, 2, 1, 0};
                    present[kMap[(m[0x23] & 0xc) >> 2]] = true;
                    break;
                }
                case 5: present[m[0x23] & 3] = true; break;
                case 6:
                case 7: {
                    const uint8_t tag =
                        dgene_sel == 6 ? 0xc0 : 0x80;
                    for (i = 0; i < 8; ++i) {
                        const uint8_t b = in[0x2d + i];
                        if ((b & 0xc0) == tag && (b & 0x3f) < 6)
                            present[b & 0x3f] = true;
                    }
                    break;
                }
                case 8: present[in[0x2b] & 3] = true; break;
                case 9: {
                    static const int8_t kMap[4] = {0, 0, 1, 2};
                    present[kMap[(in[0x2b] & 0xc) >> 2]] = true;
                    break;
                }
                default: break;
            }
        }
    }
    return true;
}

/* Session 41: prototypical gene byte for the 10:0xc0ac marker
 * line.  head is proto+0x28 (member-head offsets), inner the
 * animal proto inner (NULL for plants).  Byte sources match
 * the daily continuous-pool bucketing; scaled forms are the
 * marker helper's own (animal nibble genes +0xf, plant genes
 * 1/2/3 shifted then +3/+0x1f, all in a byte).  False when
 * sel is outside the original switch or inner is missing. */
static bool genepool_marker_byte(bool is_animal, int sel,
                                 const uint8_t *head,
                                 const uint8_t *inner,
                                 uint8_t *out) {
    uint8_t v;
    if (!is_animal) {
        switch (sel) {
            case 1:
                v = (uint8_t)(head[0x23] << 2);
                if (v != 0) v = (uint8_t)(v + 3);
                break;
            case 2:
                v = (uint8_t)(head[0x24] << 5);
                if (v != 0) v = (uint8_t)(v + 0x1f);
                break;
            case 3:
                v = (uint8_t)((head[0x24] & 0xf8) << 2);
                if (v != 0) v = (uint8_t)(v + 0x1f);
                break;
            case 4: v = head[0x1c]; break;
            case 5: v = head[0x1d]; break;
            case 6: v = head[0x1e]; break;
            case 7: v = head[0x20]; break;
            case 8: v = head[0x1f]; break;
            case 9: v = head[0x21]; break;
            default: return false;
        }
        *out = v;
        return true;
    }
    if (!inner) return false;
    switch (sel) {
        case 1: v = head[0x1f]; break;
        case 2: v = head[0x22]; break;
        case 3: v = inner[0x2a]; break;
        case 4: v = inner[0x1f]; break;
        case 5: v = head[0x1c]; break;
        case 6: v = inner[0x20]; break;
        case 7: v = inner[0x23]; break;
        case 8: v = head[0x1d]; break;
        case 9: v = inner[0x21]; break;
        case 10: v = inner[0x24]; break;
        case 11: v = head[0x1e]; break;
        case 12: v = inner[0x22]; break;
        case 13: v = inner[0x25]; break;
        case 14: v = head[0x21]; break;
        case 15: v = inner[0x29]; break;
        case 16: v = inner[0x27]; break;
        case 17: v = inner[0x26]; break;
        case 18: v = (uint8_t)(head[0x23] & 0xf0); goto nibble;
        case 19: v = head[0x20]; break;
        case 20: v = (uint8_t)(inner[0x1e] << 4); goto nibble;
        case 21: v = (uint8_t)(inner[0x1e] & 0xf0); goto nibble;
        case 22: v = inner[0x2c]; break;
        case 23: v = (uint8_t)(head[0x24] & 0xf0); goto nibble;
        default: return false;
    }
    *out = v;
    return true;
nibble:
    if (v != 0) v = (uint8_t)(v + 0xf);
    *out = v;
    return true;
}

bool World_genepool_panel(World *self, bool is_animal,
                          bool all_down, int species_num,
                          const uint8_t sel[9], int dgene_sel,
                          uint16_t bins[9][32], uint32_t *total,
                          uint8_t marker[9], bool *marker_valid,
                          uint32_t allele_counts[6],
                          uint32_t *allele_total,
                          bool allele_present[6]) {
    if (bins) memset(bins, 0, 9 * 32 * sizeof bins[0][0]);
    if (total) *total = 0;
    if (marker) memset(marker, 0, 9);
    if (marker_valid) *marker_valid = false;
    if (allele_counts)
        memset(allele_counts, 0, 6 * sizeof allele_counts[0]);
    if (allele_total) *allele_total = 0;
    if (allele_present)
        memset(allele_present, 0, 6 * sizeof allele_present[0]);
    if (!self || !sel || !bins || !total || !marker ||
        !marker_valid || !allele_counts || !allele_total ||
        !allele_present)
        return false;
    Proto1012Vec *protos =
        is_animal ? &self->zoo_protos : &self->leaf_protos;
    DailyIoOwner owner;
    DailyIoOwner_init(&owner, self);
    uint32_t discrete_sum = 0;
    const size_t count = protos->size < 32 ? protos->size : 32;
    for (size_t i = 0; i < count; ++i) {
        if (!all_down && (int)i != species_num) continue;
        uint8_t *proto = protos->data[i].bytes;
        /* Recompute helper 10:0x98ac skips species whose
         * proto+4 and proto+8 counters are equal. */
        if (le32(proto + 4) == le32(proto + 8)) continue;
        *total += le32(proto + 4) - le32(proto + 8);
        for (int row = 0; row < 9; ++row) {
            uint16_t pool[64];
            daily_continue_gene_pool(&owner.io, proto,
                                     is_animal ? 0 : 1,
                                     (int16_t)sel[row], pool);
            for (int b = 0; b < 32; ++b) {
                const uint32_t v =
                    (uint32_t)bins[row][b] + pool[b];
                bins[row][b] =
                    (uint16_t)(v > 0xffff ? 0xffff : v);
            }
        }
        if (dgene_sel >= 1 &&
            dgene_sel <= (is_animal ? 9 : 6)) {
            uint16_t pool[64];
            daily_discrete_gene_pool(&owner.io, proto,
                                     is_animal ? 0 : 1,
                                     (int16_t)dgene_sel, pool);
            for (int b = 0; b < 64; ++b) discrete_sum += pool[b];
            for (int b = 0; b < 6; ++b)
                allele_counts[b] += pool[b];
        }
    }
    DailyIoOwner_free(&owner);
    /* _DrawAlleleGraph denominator: population total, except
     * animal discrete genes 6/7 (pred/prey tags) use the
     * pred/prey-bin sum. */
    *allele_total =
        is_animal && (dgene_sel == 6 || dgene_sel == 7)
            ? discrete_sum
            : *total;
    if (!all_down && species_num >= 0 &&
        (size_t)species_num < protos->size) {
        const uint8_t *head =
            protos->data[species_num].bytes + 0x28;
        const uint8_t *inner =
            is_animal && self->zoo_proto_inner.size >=
                             (size_t)(species_num + 1) * 58
                ? self->zoo_proto_inner.data +
                      (size_t)species_num * 58
                : NULL;
        /* Out-of-switch sel leaves the marker byte 0 and the
         * line is still drawn (10:0xc0ac default path). */
        for (int row = 0; row < 9; ++row)
            (void)genepool_marker_byte(is_animal, sel[row], head,
                                       inner, &marker[row]);
        *marker_valid = true;
        /* Present alleles from the single shown proto. */
        uint32_t counts[6], tot;
        bool present[6];
        if (World_genepool_alleles(self, is_animal,
                                   (int16_t)species_num,
                                   dgene_sel, counts, &tot,
                                   present))
            memcpy(allele_present, present, sizeof present);
    }
    return true;
}

/* FNV-1a (was a local struct with methods). */
typedef struct {
    uint64_t h;
} Fnv1a;
static void fnv_init(Fnv1a *f) { f->h = 14695981039346656037ull; }
static void fnv_bytes(Fnv1a *f, const uint8_t *data, size_t size) {
    size_t i;
    for (i = 0; i < size; ++i) {
        f->h ^= data[i];
        f->h *= 1099511628211ull;
    }
}
static void fnv_slbytes(Fnv1a *f, const SlBytes *b) {
    fnv_bytes(f, b->data, b->size);
}
static void fnv_u32(Fnv1a *f, uint32_t v) {
    uint8_t b[4];
    b[0] = (uint8_t)v;
    b[1] = (uint8_t)(v >> 8);
    b[2] = (uint8_t)(v >> 16);
    b[3] = (uint8_t)(v >> 24);
    fnv_bytes(f, b, sizeof b);
}
static void fnv_u64(Fnv1a *f, uint64_t v) {
    fnv_u32(f, (uint32_t)v);
    fnv_u32(f, (uint32_t)(v >> 32));
}
static void fnv_i32(Fnv1a *f, int32_t v) { fnv_u32(f, (uint32_t)v); }
static void fnv_i16(Fnv1a *f, int16_t v) {
    uint8_t b[2];
    b[0] = (uint8_t)v;
    b[1] = (uint8_t)((uint16_t)v >> 8);
    fnv_bytes(f, b, sizeof b);
}

void World_plague_cells(const World *self, uint8_t *out, size_t n) {
    size_t i, count;
    if (!out) return;
    memset(out, 0, n);
    if (!self || self->cols <= 0) return;
    count = self->animal_member_model.size / 0x26;
    for (i = 0; i < count; ++i) {
        const uint8_t *member =
            self->animal_member_model.data + i * 0x26;
        const uint8_t *inner;
        int32_t x, y, cell;
        if (!(member[8] & 1) || !(member[8] & 2)) continue;
        if (self->animal_inner_model.size < (i + 1) * 58)
            continue;
        inner = self->animal_inner_model.data + i * 58;
        x = inner[0] | (inner[1] << 8);
        y = inner[2];
        cell = y * self->cols + x;
        if (cell >= 0 && (size_t)cell < n) out[cell] = 1;
    }
}
uint64_t World_grid_checksum(const World *self) {
    Fnv1a f;
    int i;
    fnv_init(&f);
    fnv_i32(&f, self->rows);
    fnv_i32(&f, self->cols);
    for (i = 0; i < kLayerCount; ++i) fnv_slbytes(&f, &self->layers[i]);
    return f.h;
}

uint64_t World_checksum(const World *self) {
    Fnv1a f;
    size_t i;
    int j;
    fnv_init(&f);
    // Defined state fields (little-endian, fixed width).  WINGALF
    // summary and backbone stats are deliberately excluded: they are
    // not simulation state.
    fnv_i32(&f, self->rows);
    fnv_i32(&f, self->cols);
    fnv_u32(&f, self->lif_flags);
    fnv_bytes(&f, (const uint8_t *)self->world_name.data,
              self->world_name.size);
    fnv_u64(&f, self->ticks_run);
    fnv_i32(&f, self->state.gTime);
    fnv_i32(&f, self->state.gDay);
    fnv_i32(&f, self->state.gYear);
    fnv_i32(&f, self->state.gTimeOfDay);
    fnv_i16(&f, self->state.gDayOfSeason);
    fnv_i16(&f, self->state.gTheSeason);
    fnv_i32(&f, self->state.gNumCells);
    fnv_i16(&f, self->state.gNumPlantSpecies);
    fnv_i16(&f, self->state.gNumAnimalSpecies);
    fnv_i32(&f, self->state.gPlantPopulation);
    fnv_i32(&f, self->state.gAnimalPopulation);
    fnv_i32(&f, self->state.gWorldPopulation);
    fnv_i16(&f, self->state.gDaysPerYear);
    fnv_i16(&f, self->state.gTicksPerDay);
    fnv_i16(&f, self->state.gSunFactor);
    fnv_i16(&f, self->state.gYearRainFactor);
    fnv_i16(&f, self->state.gYearTempFactor);
    fnv_i16(&f, self->state.gSunKrillOdds);
    fnv_i16(&f, self->state.gTrailRedraw);
    fnv_i32(&f, SimRng_get_qrand_seed(&self->rng));
    // SimRng_crt has no const overload; raw_seed is read-only.
    fnv_u32(&f, MsCrtRand_raw_seed(SimRng_crt((SimRng *)&self->rng)));
    // Session 5: weather factors, persistent neighbourhood edge
    // byte, and the decoded engine model are simulation state now.
    fnv_i16(&f, self->weather.sun_factor);
    fnv_i16(&f, self->weather.water_sun_factor);
    fnv_i16(&f, self->weather.sun_krill_odds);
    fnv_i16(&f, self->weather.year_rain_factor);
    fnv_i16(&f, self->weather.shifted_rain);
    fnv_i16(&f, self->weather.year_temp_factor);
    fnv_i16(&f, self->weather.shifted_temp);
    fnv_u32(&f, self->loop_state.nabes_edge);
    for (i = 0; i < self->leaf_protos.size; ++i)
        fnv_bytes(&f, self->leaf_protos.data[i].bytes,
                  sizeof self->leaf_protos.data[i].bytes);
    for (i = 0; i < self->zoo_protos.size; ++i)
        fnv_bytes(&f, self->zoo_protos.data[i].bytes,
                  sizeof self->zoo_protos.data[i].bytes);
    fnv_slbytes(&f, &self->plant_member_model);
    fnv_slbytes(&f, &self->animal_member_model);
    fnv_slbytes(&f, &self->animal_inner_model);
    fnv_slbytes(&f, &self->plant_pollen);
    fnv_slbytes(&f, &self->animal_pollen);
    fnv_slbytes(&f, &self->animal_fathers);
    for (j = 0; j < kLayerCount; ++j) fnv_slbytes(&f, &self->layers[j]);
    for (i = 0; i < self->plant_records.size; ++i)
        fnv_slbytes(&f, &self->plant_records.data[i].raw);
    for (i = 0; i < self->animal_records.size; ++i)
        fnv_slbytes(&f, &self->animal_records.data[i].raw);
    for (i = 0; i < self->plant_members.size; ++i)
        fnv_slbytes(&f, &self->plant_members.data[i].raw);
    for (i = 0; i < self->animal_members.size; ++i)
        fnv_slbytes(&f, &self->animal_members.data[i].raw);
    return f.h;
}

bool World_save_lif(const World *self, SlBytes *out,
                    const LifSaveOptions *options, SlString *error) {
    LifFile base;
    EditedWorldView view;
    LifSaveOptions opts;
    bool ok;
    size_t i;
    if (!self->has_lif_base)
        return fail(error,
                    "save_lif: no loaded .LIF base (synthetic world)");
    // Container/name/icon preservation from the loaded file, but
    // species records from the live model: autospeciated species
    // were appended there (copy of the source record, icons
    // included) and deleted species erased, so indices align
    // with the live protos.
    LifFile_init(&base);
    LifFile_copy(&base, &self->lif_base);
    species_vec_copy(&base.plant_records, &self->plant_records);
    species_vec_copy(&base.animal_records, &self->animal_records);
    /* Session 27: sync record fields (name/genes/thresholds/
     * picture) and icons from live protos + tile bank into the
     * copies being saved; previously icon/rename edits never
     * reached the file.  proto+0x31 (radiation gauge) has no
     * file slot in the 40-byte record header (all bytes
     * assigned), so it remains session-only (documented). */
    {
        World *w = (World *)self;
        for (i = 0; i < base.animal_records.size &&
                    i < self->zoo_protos.size; ++i) {
            update_species_record_from_proto(
                &base.animal_records.data[i],
                self->zoo_protos.data[i].bytes,
                self->zoo_proto_inner.size >= (i + 1) * 58
                    ? self->zoo_proto_inner.data + i * 58 : NULL,
                world_color_flag(w));
        }
        for (i = 0; i < base.plant_records.size &&
                    i < self->leaf_protos.size; ++i) {
            update_species_record_from_proto(
                &base.plant_records.data[i],
                self->leaf_protos.data[i].bytes, NULL,
                world_color_flag(w));
        }
        /* Icons: sync into live records then re-copy icon bytes
         * (world_sync_record_icons writes the live record). */
        for (i = 0; i < base.animal_records.size; ++i) {
            world_sync_record_icons(w, true, (int16_t)i);
            if (i < self->animal_records.size &&
                base.animal_records.data[i].raw.size ==
                    self->animal_records.data[i].raw.size)
                memcpy(base.animal_records.data[i].raw.data + 64,
                       self->animal_records.data[i].raw.data + 64,
                       base.animal_records.data[i].raw.size - 64);
            refresh_species_record(&base.animal_records.data[i]);
        }
        for (i = 0; i < base.plant_records.size; ++i) {
            world_sync_record_icons(w, false, (int16_t)i);
            if (i < self->plant_records.size &&
                base.plant_records.data[i].raw.size ==
                    self->plant_records.data[i].raw.size)
                memcpy(base.plant_records.data[i].raw.data + 40,
                       self->plant_records.data[i].raw.data + 40,
                       base.plant_records.data[i].raw.size - 40);
            refresh_species_record(&base.plant_records.data[i]);
        }
    }
    EditedWorldView_init(&view);
    view.rows = self->rows;
    view.cols = self->cols;
    for (i = 0; i < (size_t)kLayerCount; ++i) {
        view.layers[i].data = self->layers[i].data;
        view.layers[i].size = self->layers[i].size;
    }
    view.leaf_protos.data = self->leaf_protos.data;
    view.leaf_protos.size = self->leaf_protos.size;
    view.zoo_protos.data = self->zoo_protos.data;
    view.zoo_protos.size = self->zoo_protos.size;
    view.leaf_proto_inner.data = self->leaf_proto_inner.data;
    view.leaf_proto_inner.size = self->leaf_proto_inner.size;
    view.zoo_proto_inner.data = self->zoo_proto_inner.data;
    view.zoo_proto_inner.size = self->zoo_proto_inner.size;
    view.plant_member_model.data = self->plant_member_model.data;
    view.plant_member_model.size = self->plant_member_model.size;
    view.plant_member_species.data = self->plant_member_species.data;
    view.plant_member_species.size = self->plant_member_species.size;
    view.plant_member_cell.data = self->plant_member_cell.data;
    view.plant_member_cell.size = self->plant_member_cell.size;
    view.plant_pollen.data = self->plant_pollen.data;
    view.plant_pollen.size = self->plant_pollen.size;
    view.plant_has_pollen.data = self->plant_has_pollen.data;
    view.plant_has_pollen.size = self->plant_has_pollen.size;
    view.animal_member_model.data = self->animal_member_model.data;
    view.animal_member_model.size = self->animal_member_model.size;
    view.animal_member_species.data = self->animal_member_species.data;
    view.animal_member_species.size = self->animal_member_species.size;
    view.animal_inner_model.data = self->animal_inner_model.data;
    view.animal_inner_model.size = self->animal_inner_model.size;
    view.animal_pollen.data = self->animal_pollen.data;
    view.animal_pollen.size = self->animal_pollen.size;
    view.animal_has_pollen.data = self->animal_has_pollen.data;
    view.animal_has_pollen.size = self->animal_has_pollen.size;
    view.animal_fathers.data = self->animal_fathers.data;
    view.animal_fathers.size = self->animal_fathers.size;
    view.animal_has_fathers.data = self->animal_has_fathers.data;
    view.animal_has_fathers.size = self->animal_has_fathers.size;
    LifSaveOptions_init(&opts);
    if (options) LifSaveOptions_copy(&opts, options);
    if (!opts.world_name.has && self->world_name.size != 0) {
        opts.world_name.has = true;
        sl_string_assign_n(&opts.world_name.value, self->world_name.data,
                           self->world_name.size);
    }
    {
        /* Mutant counters: sync live World fields into the bio
         * copy (session 19 hunt 2; see load side). */
        BioGameState bio = self->bio;
        bio.gLeafMutantNum = self->leaf_mutant_num;
        bio.gMeatMutantNum = self->meat_mutant_num;
        ok = save_edited_world(&base, &view, &bio, &self->state,
                               SimRng_get_qrand_seed(&self->rng), &opts,
                               out, error);
    }
    LifSaveOptions_free(&opts);
    EditedWorldView_free(&view);
    LifFile_free(&base);
    return ok;
}

void World_summary(const World *self, WorldSummary *out) {
    WorldSummary_free(out);
    sl_string_assign_n(&out->world_name, self->world_name.data,
                       self->world_name.size);
    sl_string_assign_n(&out->source_path, self->source_path.data,
                       self->source_path.size);
    out->rows = self->rows;
    out->cols = self->cols;
    out->plant_species = self->plant_records.size;
    out->animal_species = self->animal_records.size;
    out->plant_members = self->plant_members.size;
    out->animal_members = self->animal_members.size;
    out->day = self->state.gDay;
    out->year = self->state.gYear;
    out->time_of_day = self->state.gTimeOfDay;
    out->season = self->state.gTheSeason;
    out->day_of_season = self->state.gDayOfSeason;
    out->ticks_run = self->ticks_run;
    out->has_wingalf = self->wingalf.has;
    out->wingalf_records =
        self->wingalf.has ? self->wingalf.value.record_count : 0;
    out->checksum = World_checksum(self);
}

void WorldSummary_to_string(const WorldSummary *self, SlString *out) {
    char wingalf_buf[32];
    char buf[1024];
    if (self->has_wingalf)
        snprintf(wingalf_buf, sizeof wingalf_buf, "%u",
                 (unsigned)self->wingalf_records);
    else
        snprintf(wingalf_buf, sizeof wingalf_buf, "none");
    snprintf(buf, sizeof buf,
             "world '%s' source=%s grid=%dx%d plant_species=%zu "
             "animal_species=%zu plant_members=%zu animal_members=%zu "
             "day=%d year=%d time_of_day=%d season=%d day_of_season=%d "
             "ticks=%llu wingalf_records=%s checksum=0x%016llx",
             self->world_name.data ? self->world_name.data : "",
             self->source_path.size ? self->source_path.data : "synthetic",
             (int)self->rows, (int)self->cols, self->plant_species,
             self->animal_species, self->plant_members,
             self->animal_members, (int)self->day, (int)self->year,
             (int)self->time_of_day, (int)self->season,
             (int)self->day_of_season,
             (unsigned long long)self->ticks_run, wingalf_buf,
             (unsigned long long)self->checksum);
    sl_string_assign(out, buf);
}

/* ---- Session 28 item 4: gDefs + scenario resources ---------- */
bool World_load_gdefs(World *self, SlConstByteSpan payload) {
    if (!self || payload.size < 112) return false;
    /* Identifier at +0 is "SMLSDEFS" on the supplied disc;
     * _LoadGDefs copies from +4 regardless, so only the size
     * is enforced (other pressings may differ). */
    uint8_t buf[128];
    memset(buf, 0, sizeof buf);
    memcpy(buf, payload.data + 4, 108);
    /* _ConvertByteOrder(_gDefs+26, format at DGROUP 0x612):
     * five BE u32, thirty-two BE u16, two bytes. */
    for (int i = 0; i < 5; ++i) {
        uint8_t *p = buf + 26 + i * 4;
        uint8_t t0 = p[0], t1 = p[1];
        p[0] = p[3]; p[1] = p[2]; p[2] = t1; p[3] = t0;
    }
    for (int i = 0; i < 32; ++i) {
        uint8_t *p = buf + 46 + i * 2;
        uint8_t t = p[0];
        p[0] = p[1]; p[1] = t;
    }
    memcpy(self->state.gDefsWords, buf,
           sizeof self->state.gDefsWords);
    return true;
}

static int16_t scenario_be16(SlConstByteSpan p, size_t at) {
    return (int16_t)(((uint16_t)p.data[at] << 8) | p.data[at + 1]);
}

bool World_load_scenario(World *self, int scenario,
                         WorldWingalfProvider provider,
                         void *provider_ctx) {
    if (!self || !provider || scenario < 0 || scenario > 7 ||
        World_num_cells(self) <= 0)
        return false;
    const int base = (scenario + 100) * 100;
    SlConstByteSpan params, list;
    if (!provider(provider_ctx, 30, base, &params) ||
        params.size < 84 ||
        !provider(provider_ctx, 31, base, &list) ||
        list.size < 4)
        return false;
    /* Type-31: BE animal count, animal ids, BE plant count,
     * plant ids (_loadResourceToSpecies; scenario 5 is the
     * empty list: counts 0/0 in 4 bytes). */
    const int n_animal = scenario_be16(list, 0);
    if (n_animal < 0 || n_animal > 32 ||
        list.size < 4 + (size_t)n_animal * 2)
        return false;
    const int n_plant =
        scenario_be16(list, 2 + (size_t)n_animal * 2);
    if (n_plant < 0 || n_plant > 32 ||
        list.size < 4 + (size_t)(n_animal + n_plant) * 2)
        return false;
    /* Validate every species record + name before mutating. */
    for (int kind = 0; kind < 2; ++kind) {
        const bool animal = kind == 0;
        const int n = animal ? n_animal : n_plant;
        for (int i = 0; i < n; ++i) {
            const size_t at = animal
                ? 2 + (size_t)i * 2
                : 4 + (size_t)(n_animal + i) * 2;
            const int id = scenario_be16(list, at);
            SlConstByteSpan rec, name;
            if (!provider(provider_ctx, animal ? 32 : 33, id,
                          &rec) ||
                rec.size < (size_t)(animal ? 36 : 12) ||
                !provider(provider_ctx, animal ? 160 : 161, id,
                          &name) ||
                name.size < 1)
                return false;
        }
    }
    World_delete_all_species(self, true);
    World_delete_all_species(self, false);
    /* Type-30 -> globals, _gLoadScenarioResource store order
     * (DGROUP offsets mapped in notes/dgroup_layout.tsv).
     * Words are big-endian (_ConvertByteOrder); the six food
     * value exps are single bytes at +0x26..+0x2b. */
    SimState *s = &self->state;
    s->gToxinHealthCostExp = scenario_be16(params, 0);
    s->gPlagueHealthCostExp = scenario_be16(params, 2);
    s->gOldAgeHealthCostExp = scenario_be16(params, 4);
    s->gCrowdingHealthCostExp = scenario_be16(params, 6);
    s->gBattleHealthCostExp = scenario_be16(params, 8);
    s->gSwimCostExp = scenario_be16(params, 10);
    s->gWalkCostExp = scenario_be16(params, 12);
    s->gWalkUpCostExp = scenario_be16(params, 14);
    s->gClimbCostExp = scenario_be16(params, 16);
    s->gFlyCostExp = scenario_be16(params, 18);
    s->gPlantEvapFactor = scenario_be16(params, 20);
    s->gPlantFoodFactor = scenario_be16(params, 22);
    s->gGestationCostExp = scenario_be16(params, 24);
    s->gGrowthCostExp = scenario_be16(params, 26);
    s->gPreGestationCostExp = scenario_be16(params, 28);
    s->gPreGrowthCostExp = scenario_be16(params, 30);
    s->gHealingCostExp = scenario_be16(params, 32);
    s->gLifeSpanExp = scenario_be16(params, 34);
    s->gMutationExp = scenario_be16(params, 36);
    s->gAnimalFoodValueExp = params.data[38];
    s->gPlantFoodValueExp = params.data[39];
    s->gFilterFoodValueExp = params.data[40];
    s->gFruitFoodValueExp = params.data[41];
    s->gNectarFoodValueExp = params.data[42];
    s->gSeedsFoodValueExp = params.data[43];
    s->gTicksPerDayExp =
        ((int32_t)scenario_be16(params, 44) << 16) |
        (uint16_t)scenario_be16(params, 46);
    s->gDaysPerYearExp =
        ((int32_t)scenario_be16(params, 48) << 16) |
        (uint16_t)scenario_be16(params, 50);
    s->gWorldSize = scenario_be16(params, 52);
    s->gSeasonalPct = scenario_be16(params, 54);
    s->gRegionalPct = scenario_be16(params, 56);
    s->gMountainsPct = scenario_be16(params, 58);
    s->gWaterPct = scenario_be16(params, 60);
    s->gTempPct = scenario_be16(params, 62);
    s->gHumidPct = scenario_be16(params, 64);
    s->gToxinsPct = scenario_be16(params, 66);
    s->gMutagensPct = scenario_be16(params, 68);
    s->gFoodPct = scenario_be16(params, 70);
    s->gWallsPct = scenario_be16(params, 72);
    /* Remaining type-30 words (+74..+83) have no DGROUP store
     * in _gLoadScenarioResource; ignored as in the original. */
    for (int kind = 0; kind < 2; ++kind) {
        const bool animal = kind == 0;
        const int n = animal ? n_animal : n_plant;
        for (int i = 0; i < n; ++i) {
            const size_t at = animal
                ? 2 + (size_t)i * 2
                : 4 + (size_t)(n_animal + i) * 2;
            const int id = scenario_be16(list, at);
            SlConstByteSpan rec, name;
            provider(provider_ctx, animal ? 32 : 33, id, &rec);
            provider(provider_ctx, animal ? 160 : 161, id, &name);
            char nm[16];
            size_t nn = 0;
            while (nn < sizeof nm - 1 && nn < name.size &&
                   name.data[nn] != 0) {
                nm[nn] = name.data[nn] == '_'
                             ? ' '
                             : (char)name.data[nn];
                ++nn;
            }
            nm[nn] = '\0';
            uint8_t *proto = World_initialize_species(
                self, animal, (int16_t)i, nm);
            if (!proto) return false;
            /* _loadSpeciesResource: name at proto+0xc (15 B),
             * genome head 10 B at proto+0x44, animal inner
             * genes 24 B at inner+0x1e, radiation byte,
             * speciation byte, icon id = proto[0x4d]. */
            memset(proto + 0xc, 0, 16);
            memcpy(proto + 0xc, nm, nn < 15 ? nn : 15);
            memcpy(proto + 0x44, rec.data, 10);
            if (animal &&
                self->zoo_proto_inner.size >= (size_t)(i + 1) * 58)
                memcpy(self->zoo_proto_inner.data +
                           (size_t)i * 58 + 0x1e,
                       rec.data + 10, 24);
            proto[0x31] = rec.data[animal ? 34 : 10];
            proto[0x3ed] = rec.data[animal ? 35 : 11];
            make_species_consistent(
                proto,
                animal && self->zoo_proto_inner.size >=
                                  (size_t)(i + 1) * 58
                    ? self->zoo_proto_inner.data + (size_t)i * 58
                    : NULL);
            proto[0x3f3] = proto[0x4d];
            if (self->species_tile_bank.data)
                genome_install_library_icon(
                    self->species_tile_bank.data,
                    self->species_tile_bank_tiles, animal, i,
                    proto);
            /* Keep the save record aligned with the proto. */
            SpeciesRecordVec *records =
                animal ? &self->animal_records
                       : &self->plant_records;
            while (records->size <= (size_t)i) {
                SpeciesRecord blank;
                SpeciesRecord_init(&blank);
                world_blank_species_record(&blank, animal);
                SL_VEC_PUSH(*records, blank);
            }
            world_sync_species_record(self, animal, (int16_t)i);
        }
    }
    make_physics_consistent(s, NULL);
    return true;
}
