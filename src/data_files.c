// Parsers for SimLife species / zoo / .LIF files.  See data_files.h
// and notes/record_layouts.md.  All multi-byte file fields are
// big-endian (Mac origin); the original byte-swaps them in place with
// _ConvertByteOrder 12:0x9f09 driven by DGROUP format tables.
#include "data_files.h"

#include <string.h>


static uint16_t be16(const uint8_t * p) {
    return (uint16_t)((p[0] << 8) | p[1]);
}
static uint32_t be32(const uint8_t * p) {
    return ((uint32_t)(p[0]) << 24) |
           ((uint32_t)(p[1]) << 16) |
           ((uint32_t)(p[2]) << 8) |
           (uint32_t)(p[3]);
}

static void put_be16(uint8_t * p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)(v);
}
static void put_be32(uint8_t * p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)(v);
}

static bool fail(SlString *error, const char * msg) {
    if (error) sl_string_assign(error, msg);
    return false;
}

static void bytes_assign_n(SlBytes *b, const uint8_t *p, size_t n) {
    sl_bytes_clear(b);
    sl_bytes_append(b, p, n);
}
static void bytes_assign_fill(SlBytes *b, size_t n, uint8_t v) {
    sl_bytes_clear(b);
    sl_bytes_resize(b, n);
    if (n) memset(b->data, v, n);
}
static void append_bytes(SlBytes *out, const uint8_t *p, size_t n) {
    sl_bytes_append(out, p, n);
}
static void append_slbytes(SlBytes *out, const SlBytes *b) {
    sl_bytes_append(out, b->data, b->size);
}

/* ---- lifecycle (init/free/copy/move) ---- */
void MacBinaryHeader_init(MacBinaryHeader *self) {
    memset(self, 0, sizeof *self);
    sl_string_init(&self->name);
}
void MacBinaryHeader_free(MacBinaryHeader *self) {
    sl_string_free(&self->name);
    MacBinaryHeader_init(self);
}
void MacBinaryHeader_copy(MacBinaryHeader *dst, const MacBinaryHeader *src) {
    SlString name;
    sl_string_init(&name);
    sl_string_assign_n(&name, sl_string_cstr(&src->name), src->name.size);
    MacBinaryHeader_free(dst);
    *dst = *src;
    dst->name = name;
}
void SpeciesRecord_init(SpeciesRecord *self) {
    memset(self, 0, sizeof *self);
    sl_bytes_init(&self->raw);
    sl_string_init(&self->name);
    sl_bytes_init(&self->genome_genes);
    sl_bytes_init(&self->mono_icons);
    sl_bytes_init(&self->color_icons);
}
void SpeciesRecord_free(SpeciesRecord *self) {
    sl_bytes_free(&self->raw);
    sl_string_free(&self->name);
    sl_bytes_free(&self->genome_genes);
    sl_bytes_free(&self->mono_icons);
    sl_bytes_free(&self->color_icons);
    SpeciesRecord_init(self);
}
void SpeciesRecord_copy(SpeciesRecord *dst, const SpeciesRecord *src) {
    SpeciesRecord tmp;
    SpeciesRecord_init(&tmp);
    tmp = *src;
    sl_bytes_init(&tmp.raw); sl_bytes_assign(&tmp.raw, &src->raw);
    sl_string_init(&tmp.name);
    sl_string_assign_n(&tmp.name, sl_string_cstr(&src->name), src->name.size);
    sl_bytes_init(&tmp.genome_genes);
    sl_bytes_assign(&tmp.genome_genes, &src->genome_genes);
    sl_bytes_init(&tmp.mono_icons);
    sl_bytes_assign(&tmp.mono_icons, &src->mono_icons);
    sl_bytes_init(&tmp.color_icons);
    sl_bytes_assign(&tmp.color_icons, &src->color_icons);
    SpeciesRecord_free(dst);
    *dst = tmp;
}
void SpeciesRecord_move(SpeciesRecord *dst, SpeciesRecord *src) {
    SpeciesRecord_free(dst);
    *dst = *src;
    SpeciesRecord_init(src);
}
void MemberRecord_init(MemberRecord *self) {
    memset(self, 0, sizeof *self);
    sl_bytes_init(&self->raw);
}
void MemberRecord_free(MemberRecord *self) {
    sl_bytes_free(&self->raw);
    MemberRecord_init(self);
}
void MemberRecord_copy(MemberRecord *dst, const MemberRecord *src) {
    MemberRecord tmp;
    MemberRecord_init(&tmp);
    tmp = *src;
    sl_bytes_init(&tmp.raw);
    sl_bytes_assign(&tmp.raw, &src->raw);
    MemberRecord_free(dst);
    *dst = tmp;
}
void MemberRecord_move(MemberRecord *dst, MemberRecord *src) {
    MemberRecord_free(dst);
    *dst = *src;
    MemberRecord_init(src);
}
static void species_vec_free(SpeciesRecordVec *v) {
    size_t i;
    for (i = 0; i < v->size; ++i) SpeciesRecord_free(&v->data[i]);
    free(v->data);
    v->data = NULL; v->size = 0; v->cap = 0;
}
static void member_vec_free(MemberRecordVec *v) {
    size_t i;
    for (i = 0; i < v->size; ++i) MemberRecord_free(&v->data[i]);
    free(v->data);
    v->data = NULL; v->size = 0; v->cap = 0;
}
static void species_vec_copy(SpeciesRecordVec *dst,
                             const SpeciesRecordVec *src) {
    size_t i;
    species_vec_free(dst);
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
    member_vec_free(dst);
    SL_VEC_RESERVE(*dst, src->size);
    for (i = 0; i < src->size; ++i) {
        MemberRecord tmp;
        MemberRecord_init(&tmp);
        MemberRecord_copy(&tmp, &src->data[i]);
        SL_VEC_PUSH(*dst, tmp);
    }
}
void SpeciesFile_init(SpeciesFile *self) {
    memset(self, 0, sizeof *self);
    MacBinaryHeader_init(&self->header);
    sl_bytes_init(&self->chunk_raw);
    sl_bytes_init(&self->tail_raw);
}
void SpeciesFile_free(SpeciesFile *self) {
    MacBinaryHeader_free(&self->header);
    species_vec_free(&self->records);
    sl_bytes_free(&self->chunk_raw);
    sl_bytes_free(&self->tail_raw);
    SpeciesFile_init(self);
}
void SpeciesFile_copy(SpeciesFile *dst, const SpeciesFile *src) {
    SpeciesFile tmp;
    SpeciesFile_init(&tmp);
    tmp = *src;
    MacBinaryHeader_init(&tmp.header);
    MacBinaryHeader_copy(&tmp.header, &src->header);
    SL_VEC_INIT(tmp.records);
    species_vec_copy(&tmp.records, &src->records);
    sl_bytes_init(&tmp.chunk_raw);
    sl_bytes_assign(&tmp.chunk_raw, &src->chunk_raw);
    sl_bytes_init(&tmp.tail_raw);
    sl_bytes_assign(&tmp.tail_raw, &src->tail_raw);
    SpeciesFile_free(dst);
    *dst = tmp;
}
void SpeciesFile_move(SpeciesFile *dst, SpeciesFile *src) {
    SpeciesFile_free(dst);
    *dst = *src;
    SpeciesFile_init(src);
}
void LifFile_init(LifFile *self) {
    int i;
    memset(self, 0, sizeof *self);
    MacBinaryHeader_init(&self->header);
    sl_bytes_init(&self->chunk_raw);
    sl_bytes_init(&self->bio_raw);
    sl_string_init(&self->world_name);
    for (i = 0; i < 5; ++i) sl_bytes_init(&self->layers[i]);
    sl_bytes_init(&self->tail_raw);
}
void LifFile_free(LifFile *self) {
    int i;
    MacBinaryHeader_free(&self->header);
    sl_bytes_free(&self->chunk_raw);
    sl_bytes_free(&self->bio_raw);
    sl_string_free(&self->world_name);
    for (i = 0; i < 5; ++i) sl_bytes_free(&self->layers[i]);
    species_vec_free(&self->plant_records);
    species_vec_free(&self->animal_records);
    member_vec_free(&self->plant_member_records);
    member_vec_free(&self->animal_member_records);
    sl_bytes_free(&self->tail_raw);
    LifFile_init(self);
}
void LifFile_copy(LifFile *dst, const LifFile *src) {
    LifFile tmp;
    int i;
    LifFile_init(&tmp);
    tmp = *src;
    MacBinaryHeader_init(&tmp.header);
    MacBinaryHeader_copy(&tmp.header, &src->header);
    sl_bytes_init(&tmp.chunk_raw);
    sl_bytes_assign(&tmp.chunk_raw, &src->chunk_raw);
    sl_bytes_init(&tmp.bio_raw);
    sl_bytes_assign(&tmp.bio_raw, &src->bio_raw);
    sl_string_init(&tmp.world_name);
    sl_string_assign_n(&tmp.world_name, sl_string_cstr(&src->world_name),
                       src->world_name.size);
    for (i = 0; i < 5; ++i) {
        sl_bytes_init(&tmp.layers[i]);
        sl_bytes_assign(&tmp.layers[i], &src->layers[i]);
    }
    SL_VEC_INIT(tmp.plant_records);
    species_vec_copy(&tmp.plant_records, &src->plant_records);
    SL_VEC_INIT(tmp.animal_records);
    species_vec_copy(&tmp.animal_records, &src->animal_records);
    SL_VEC_INIT(tmp.plant_member_records);
    member_vec_copy(&tmp.plant_member_records, &src->plant_member_records);
    SL_VEC_INIT(tmp.animal_member_records);
    member_vec_copy(&tmp.animal_member_records, &src->animal_member_records);
    sl_bytes_init(&tmp.tail_raw);
    sl_bytes_assign(&tmp.tail_raw, &src->tail_raw);
    LifFile_free(dst);
    *dst = tmp;
}
void LifFile_move(LifFile *dst, LifFile *src) {
    LifFile_free(dst);
    *dst = *src;
    LifFile_init(src);
}
void LifSaveOptions_init(LifSaveOptions *self) {
    memset(self, 0, sizeof *self);
    sl_string_init(&self->world_name.value);
    sl_string_init(&self->mac_name.value);
}
void LifSaveOptions_free(LifSaveOptions *self) {
    sl_string_free(&self->world_name.value);
    sl_string_free(&self->mac_name.value);
    LifSaveOptions_init(self);
}
void LifSaveOptions_copy(LifSaveOptions *dst, const LifSaveOptions *src) {
    LifSaveOptions tmp;
    LifSaveOptions_init(&tmp);
    tmp = *src;
    sl_string_init(&tmp.world_name.value);
    sl_string_assign_n(&tmp.world_name.value,
                       sl_string_cstr(&src->world_name.value),
                       src->world_name.value.size);
    sl_string_init(&tmp.mac_name.value);
    sl_string_assign_n(&tmp.mac_name.value,
                       sl_string_cstr(&src->mac_name.value),
                       src->mac_name.value.size);
    LifSaveOptions_free(dst);
    *dst = tmp;
}

static bool parse_macbinary(const SlBytes *data, MacBinaryHeader *h,
                            SlString *error) {
    if (data->size < 128) return fail(error, "file shorter than MacBinary header");
    memcpy(h->raw, data->data, 128);
    const uint8_t name_len = data->data[1];
    if (name_len > 63) return fail(error, "MacBinary name length > 63");
    sl_string_assign_n(&h->name, (const char *)(data->data + 2), name_len);
    memcpy(h->type, data->data + 65, 4);
    memcpy(h->creator, data->data + 69, 4);
    h->color_flag = data->data[74];
    h->data_fork_len = be32(data->data + 83);
    h->resource_fork_len = be32(data->data + 87);
    h->created = be32(data->data + 91);
    h->modified = be32(data->data + 95);
    if (128ull + h->data_fork_len > data->size)
        return fail(error, "data fork extends past end of file");
    return true;
}

static bool tag_eq(const char tag[4], const char *s) {
    return memcmp(tag, s, 4) == 0;
}

/* out must be initialised; it is reset first. */
static void decode_record(const uint8_t *p, bool is_animal,
                          SpeciesRecord *out) {
    SpeciesRecord *r = out;
    SpeciesRecord_free(r);
    r->is_animal = is_animal;
    const size_t size = is_animal ? 384 : 680;
    bytes_assign_n(&r->raw, p, size);
    memcpy(r->gene_head, p, 10);
    const uint8_t name_len = p[10] <= 15 ? p[10] : 15;
    sl_string_assign_n(&r->name, (const char *)(p + 11), name_len);
    r->category = be16(p + 26);
    r->tile_base = be16(p + 28);
    r->field30 = be16(p + 30);
    r->field32 = p[32];
    r->field33 = p[33];
    r->color = p[34];
    r->field35 = p[35];
    r->color_pair = p[36];
    r->field37 = p[37];
    r->field38 = p[38];
    r->field39 = p[39];
    if (is_animal) {
        bytes_assign_n(&r->genome_genes, p + 40, 24);
        bytes_assign_n(&r->mono_icons, p + 64, 64);
        bytes_assign_n(&r->color_icons, p + 128, 256);
    } else {
        bytes_assign_n(&r->mono_icons, p + 40, 128);
        bytes_assign_n(&r->color_icons, p + 168, 512);
    }
}


bool parse_species_file(const SlBytes *data, SpeciesFile *out,
                        SlString *error) {
    SpeciesFile f;
    SpeciesFile_init(&f);
    if (!parse_macbinary(data, &f.header, error)) {
        SpeciesFile_free(&f);
        return false;
    }
    if (!tag_eq(f.header.creator, "SMLS"))
        { SpeciesFile_free(&f); return fail(error, "creator is not SMLS"); }
    const uint8_t *fork = data->data + 128;
    const size_t fork_len = f.header.data_fork_len;
    if (fork_len < 22) { SpeciesFile_free(&f); return fail(error, "data fork shorter than chunk header"); }
    memcpy(f.chunk_tag, fork, 4);
    f.chunk_inner_len = be32(fork + 4);
    f.chunk_field8 = be32(fork + 8);
    f.chunk_timestamp = be32(fork + 12);
    f.chunk_version = be16(fork + 16);
    f.is_animal = (be16(fork + 18) & 1) != 0;
    f.count = be16(fork + 20);
    /* Original loaders (_gLoadSpeciesFile/_gLoadSpeciesSet)
     * require chunk version < 2; species slots cap at 32 and a
     * zero count has no record to load.  Sweep 4. */
    if (f.chunk_version > 1)
        { SpeciesFile_free(&f); return fail(error, "chunk version > 1"); }
    if (f.count == 0 || f.count > 32)
        { SpeciesFile_free(&f); return fail(error, "species count not in 1..32"); }
    bytes_assign_n(&f.chunk_raw, fork, 22);

    // Chunk tag must agree with the Mac type and the isAnimal flag.
    const bool tag_animal = tag_eq(f.chunk_tag, "SPAL") ||
                            tag_eq(f.chunk_tag, "SLAS");
    const bool tag_plant = tag_eq(f.chunk_tag, "SPPL") ||
                           tag_eq(f.chunk_tag, "SLPS");
    if (!tag_animal && !tag_plant) { SpeciesFile_free(&f); return fail(error, "unknown species chunk tag"); }
    if (tag_animal != f.is_animal)
        { SpeciesFile_free(&f); return fail(error, "chunk tag / isAnimal flag mismatch"); }
    if (memcmp(f.header.type, f.chunk_tag, 4) != 0)
        { SpeciesFile_free(&f); return fail(error, "Mac type / chunk tag mismatch"); }

    const size_t rec_size = f.is_animal ? 384 : 680;
    if (f.chunk_inner_len != f.count * rec_size)
        { SpeciesFile_free(&f); return fail(error, "chunk inner length != count * record size"); }
    if (22 + f.chunk_inner_len > fork_len)
        { SpeciesFile_free(&f); return fail(error, "species records extend past data fork"); }
    for (uint16_t i = 0; i < f.count; ++i) {
        SpeciesRecord rec;
        SpeciesRecord_init(&rec);
        decode_record(fork + 22 + i * rec_size, f.is_animal, &rec);
        SL_VEC_PUSH(f.records, rec); /* ownership moves into vector */
    }
    bytes_assign_n(&f.tail_raw,
                   data->data + 128 + 22 + f.chunk_inner_len,
                   data->size - (128 + 22 + f.chunk_inner_len));
    SpeciesFile_move(out, &f);
    SpeciesFile_free(&f);
    return true;
}

void SpeciesFile_serialize(const SpeciesFile *self, SlBytes *out) {
    size_t i;
    sl_bytes_clear(out);
    append_bytes(out, self->header.raw, sizeof self->header.raw);
    append_slbytes(out, &self->chunk_raw);
    for (i = 0; i < self->records.size; ++i)
        append_slbytes(out, &self->records.data[i].raw);
    append_slbytes(out, &self->tail_raw);
}

/* Lambda captures from the C++ version become this explicit ctx:
 * fork/fork_len are borrowed from the input data, pos advances. */
typedef struct {
    const uint8_t *fork;
    size_t fork_len;
    size_t pos;
} LifParseCtx;
static bool lif_take_records(LifParseCtx *ctx, uint16_t count,
                             bool is_animal, SpeciesRecordVec *dst) {
    const size_t rec_size = is_animal ? 384 : 680;
    uint16_t i;
    for (i = 0; i < count; ++i) {
        SpeciesRecord rec;
        if (ctx->pos + rec_size > ctx->fork_len) return false;
        SpeciesRecord_init(&rec);
        decode_record(ctx->fork + ctx->pos, is_animal, &rec);
        SL_VEC_PUSH(*dst, rec);
        ctx->pos += rec_size;
    }
    return true;
}
static bool lif_take_members(LifParseCtx *ctx, int32_t count,
                             bool is_animal, MemberRecordVec *dst) {
    int32_t i;
    for (i = 0; i < count; ++i) {
        MemberRecord m;
        size_t size;
        if (ctx->pos + 4 > ctx->fork_len) return false;
        MemberRecord_init(&m);
        m.species_index = be16(ctx->fork + ctx->pos);
        m.flags = ctx->fork[ctx->pos + 2];
        size = is_animal ? 88 : 38;
        if (is_animal && (m.flags & 2)) {
            m.fathers_offset = size;
            size += 34;
        }
        if (m.flags & 1) {
            m.pollen_offset = size;
            size += 10;
        }
        if (ctx->pos + size > ctx->fork_len) {
            MemberRecord_free(&m);
            return false;
        }
        bytes_assign_n(&m.raw, ctx->fork + ctx->pos, size);
        ctx->pos += size;
        SL_VEC_PUSH(*dst, m);
    }
    return true;
}
static bool lif_member_count(const int32_t per[32], uint16_t species,
                             bool gate, int64_t *out) {
    uint16_t i;
    *out = 0;
    if (!gate) return true;
    for (i = 0; i < species; ++i) {
        if (per[i] < 0) return false;
        *out += per[i];
        /* Caller casts to int32_t; a sum past INT32_MAX would
         * truncate (possibly negative) and bypass the member
         * byte-count invariant. */
        if (*out > 2147483647LL) return false;
    }
    return true;
}

bool parse_lif_file(const SlBytes *data, LifFile *out, SlString *error) {
    LifFile f;
    LifFile_init(&f);
    if (!parse_macbinary(data, &f.header, error)) {
        LifFile_free(&f);
        return false;
    }
    if (!tag_eq(f.header.creator, "SMLS"))
        { LifFile_free(&f); return fail(error, "creator is not SMLS"); }
    const uint8_t *fork = data->data + 128;
    const size_t fork_len = f.header.data_fork_len;
    if (fork_len < 20 + 1702) { LifFile_free(&f); return fail(error, "data fork too short for .LIF"); }
    memcpy(f.chunk_tag, fork, 4);
    if (!tag_eq(f.chunk_tag, "SLZO")) { LifFile_free(&f); return fail(error, "chunk tag is not SLZO"); }
    f.chunk_inner_len = be32(fork + 4);
    f.chunk_field8 = be32(fork + 8);
    f.chunk_timestamp = be32(fork + 12);
    f.chunk_version = be16(fork + 16);
    /* _gLoadGameFile requires chunk version < 2.  Sweep 4. */
    if (f.chunk_version > 1)
        { LifFile_free(&f); return fail(error, "chunk version > 1"); }
    bytes_assign_n(&f.chunk_raw, fork, 20);
    // Shipped (Mac-written) files hold fork-20; the Windows saver
    // writes the full fork length (it adds the chunk size to its
    // own length field, notes/save_writer.md).  The original loader
    // ignores the field entirely; accept both, reject the rest.
    if (f.chunk_inner_len != fork_len - 20 &&
        f.chunk_inner_len != fork_len)
        { LifFile_free(&f); return fail(error, "chunk inner length != data fork[-20]"); }

    const uint8_t *bio = fork + 20;
    bytes_assign_n(&f.bio_raw, bio, 1702);
    f.rng_seed = be32(bio + 0x000);
    const uint8_t name_len = bio[0x544] <= 63 ? bio[0x544] : 63;
    sl_string_assign_n(&f.world_name, (const char *)(bio + 0x545), name_len);
    f.flags = bio[0x584];
    f.layer_bytes = be32(bio + 0x586);
    f.rows = be16(bio + 0x58a);
    f.cols = be16(bio + 0x58c);
    f.plant_species = be16(bio + 0x58e);
    f.animal_species = be16(bio + 0x590);
    f.plant_members = (int32_t)(be32(bio + 0x592));
    f.animal_members = (int32_t)(be32(bio + 0x596));
    f.plant_member_bytes = (int32_t)(be32(bio + 0x59a));
    f.animal_member_bytes = (int32_t)(be32(bio + 0x59e));
    for (int i = 0; i < 32; ++i) {
        f.plant_members_per_species[i] =
            (int32_t)(be32(bio + 0x5a2 + 4 * i));
        f.animal_members_per_species[i] =
            (int32_t)(be32(bio + 0x622 + 4 * i));
    }
    if (f.plant_species > 32 || f.animal_species > 32)
        { LifFile_free(&f); return fail(error, "species count > 32"); }
    // Layers are present only where flag bits 2..6 are set
    // (_gLoadMapLayers reads conditionally and requires layer_bytes
    // to equal the bytes actually read).  Absent layers stay empty.
    const size_t layer_size = (size_t)(f.rows) * f.cols;
    uint32_t present_layers = 0;
    for (int i = 0; i < 5; ++i)
        if (f.flags & (4u << i)) ++present_layers;
    if (f.layer_bytes != present_layers * layer_size)
        { LifFile_free(&f); return fail(error, "layer bytes != present layers * rows*cols"); }

    size_t pos = 20 + 1702;
    for (int i = 0; i < 5; ++i) {
        if (!(f.flags & (4u << i))) continue;
        if (pos + layer_size > fork_len)
            { LifFile_free(&f); return fail(error, "map layer extends past data fork"); }
        bytes_assign_n(&f.layers[i], fork + pos, layer_size);
        pos += layer_size;
    }
    LifParseCtx ctx;
    ctx.fork = fork;
    ctx.fork_len = fork_len;
    ctx.pos = pos;
    if (!lif_take_records(&ctx, f.plant_species, false, &f.plant_records))
        { LifFile_free(&f); return fail(error, "plant species records extend past data fork"); }
    if (!lif_take_records(&ctx, f.animal_species, true, &f.animal_records))
        { LifFile_free(&f); return fail(error, "animal species records extend past data fork"); }
    pos = ctx.pos;
    // Life loading (_gLoadAllLeafLife/_gLoadAllMeatLife) is gated by
    // flag bit0/1 and a positive total, reads the per-species counts
    // (not the total), and requires the member byte total to match
    // the bytes read (0 when the gate is closed).  Mirror that.
    int64_t plant_read = 0, animal_read = 0;
    if (!lif_member_count(f.plant_members_per_species, f.plant_species,
                      (f.flags & 1) && f.plant_members > 0, &plant_read) ||
        !lif_member_count(f.animal_members_per_species, f.animal_species,
                      (f.flags & 2) && f.animal_members > 0, &animal_read))
        { LifFile_free(&f); return fail(error, "negative per-species member count"); }
    const size_t plant_pos = pos;
    ctx.pos = pos;
    if (!lif_take_members(&ctx, (int32_t)(plant_read), false,
                          &f.plant_member_records))
        { LifFile_free(&f); return fail(error, "plant member records extend past data fork"); }
    pos = ctx.pos;
    if ((int64_t)(pos - plant_pos) != f.plant_member_bytes)
        { LifFile_free(&f); return fail(error, "plant member bytes != bytes read"); }
    const size_t animal_pos = pos;
    if (!lif_take_members(&ctx, (int32_t)(animal_read), true,
                          &f.animal_member_records))
        { LifFile_free(&f); return fail(error, "animal member records extend past data fork"); }
    pos = ctx.pos;
    if ((int64_t)(pos - animal_pos) != f.animal_member_bytes)
        { LifFile_free(&f); return fail(error, "animal member bytes != bytes read"); }
    if (pos != fork_len)
        { LifFile_free(&f); return fail(error, "member records do not end at data-fork end"); }
    bytes_assign_n(&f.tail_raw, data->data + 128 + fork_len,
                   data->size - (128 + fork_len));
    LifFile_move(out, &f);
    LifFile_free(&f);
    return true;
}

void LifFile_serialize(const LifFile *self, SlBytes *out) {
    size_t i;
    sl_bytes_clear(out);
    append_bytes(out, self->header.raw, sizeof self->header.raw);
    append_slbytes(out, &self->chunk_raw);
    append_slbytes(out, &self->bio_raw);
    for (i = 0; i < 5; ++i) append_slbytes(out, &self->layers[i]);
    for (i = 0; i < self->plant_records.size; ++i)
        append_slbytes(out, &self->plant_records.data[i].raw);
    for (i = 0; i < self->animal_records.size; ++i)
        append_slbytes(out, &self->animal_records.data[i].raw);
    for (i = 0; i < self->plant_member_records.size; ++i)
        append_slbytes(out, &self->plant_member_records.data[i].raw);
    for (i = 0; i < self->animal_member_records.size; ++i)
        append_slbytes(out, &self->animal_member_records.data[i].raw);
    append_slbytes(out, &self->tail_raw);
}


// ---- Edited-world save (session 6) -----------------------------------

bool refresh_species_record(SpeciesRecord *r) {
    SpeciesRecord tmp;
    if (r == NULL) return false;
    const size_t size = r->is_animal ? 384 : 680;
    if (r->raw.size != size) return false;
    SpeciesRecord_init(&tmp);
    decode_record(r->raw.data, r->is_animal, &tmp);
    SpeciesRecord_move(r, &tmp);
    SpeciesRecord_free(&tmp);
    return true;
}

bool refresh_member_record(MemberRecord *m, bool is_animal) {
    MemberRecord out;
    if (m == NULL || m->raw.size < 4) return false;
    MemberRecord_init(&out);
    out.species_index = be16(m->raw.data);
    out.flags = m->raw.data[2];
    size_t size = is_animal ? 88 : 38;
    if (is_animal && (out.flags & 2)) {
        out.fathers_offset = size;
        size += 34;
    }
    if (out.flags & 1) {
        out.pollen_offset = size;
        size += 10;
    }
    if (m->raw.size != size) {
        MemberRecord_free(&out);
        return false;
    }
    sl_bytes_assign(&out.raw, &m->raw);
    MemberRecord_move(m, &out);
    MemberRecord_free(&out);
    return true;
}


/* Takes ownership of *raw (re-inits it); out initialised, reset. */
static void finish_member(SlBytes *raw, bool is_animal, MemberRecord *out) {
    MemberRecord_free(out);
    out->raw = *raw;
    sl_bytes_init(raw);
    refresh_member_record(out, is_animal);
}

// Member body shared by plant/animal records: file +8..27 from
// member+4..0x16 (ID dword, alive/radiation bytes, seven words),
// gene head at +28..37 from member+0x1c.
static void put_member_body(uint8_t *rec, const uint8_t *member) {
    const uint32_t id =
        (uint32_t)(member[4]) |
        ((uint32_t)(member[5]) << 8) |
        ((uint32_t)(member[6]) << 16) |
        ((uint32_t)(member[7]) << 24);
    put_be32(rec + 8, id);
    rec[12] = member[8];
    rec[13] = member[9];
    for (int i = 0; i < 7; ++i) {
        const uint16_t w = (uint16_t)(
            member[0x0a + 2 * i] | (member[0x0b + 2 * i] << 8));
        put_be16(rec + 14 + 2 * i, w);
    }
    memcpy(rec + 28, member + 0x1c, 10);
}


void encode_plant_member_record(uint16_t species_index,
                                uint16_t x, uint16_t y,
                                const uint8_t *member38,
                                const uint8_t *pollen_or_null,
                                MemberRecord *out) {
    SlBytes raw;
    sl_bytes_init(&raw);
    bytes_assign_fill(&raw, pollen_or_null ? 48 : 38, 0);
    put_be16(raw.data, species_index);
    raw.data[2] = pollen_or_null ? 1 : 0;
    // raw[3] zero, as _gSaveOnePlant's cleared buffer.
    put_be16(raw.data + 4, x);
    put_be16(raw.data + 6, y);
    put_member_body(raw.data, member38);
    if (pollen_or_null) memcpy(raw.data + 38, pollen_or_null, 10);
    finish_member(&raw, false, out);
    sl_bytes_free(&raw);
}

void encode_animal_member_record(
    uint16_t species_index, const uint8_t *member38,
    const uint8_t *inner58, const uint8_t *fathers_or_null,
    const uint8_t *pollen_or_null, bool emulate_windows_pollen_bug,
    MemberRecord *out) {
    const bool bug = emulate_windows_pollen_bug && !fathers_or_null &&
                     pollen_or_null;
    const size_t size = (size_t)(88 + (fathers_or_null ? 34 : 0) +
                                 (pollen_or_null ? 10 : 0));
    SlBytes raw;
    sl_bytes_init(&raw);
    bytes_assign_fill(&raw, size, 0);
    put_be16(raw.data, species_index);
    raw.data[2] = (uint8_t)((pollen_or_null ? 1 : 0) |
                            (fathers_or_null ? 2 : 0));
    raw.data[3] = inner58[3];
    const uint16_t x = (uint16_t)(
        inner58[0] | (inner58[1] << 8));
    put_be16(raw.data + 4, x);
    // +6 is the zero-extended y byte (inner[2]); BE puts y at +7.
    put_be16(raw.data + 6, inner58[2]);
    put_member_body(raw.data, member38);
    memcpy(raw.data + 38, inner58 + 0x1e, 24);
    for (int i = 0; i < 9; ++i) {
        const uint16_t w = (uint16_t)(
            inner58[4 + 2 * i] | (inner58[5 + 2 * i] << 8));
        put_be16(raw.data + 62 + 2 * i, w);
    }
    /* inner+0x16 is one i32 (gestation/growth cost), a BE i32 at
     * file +80 -- not two BE words (session 6 decode fix in
     * world.c; the encoder kept the word form until session 11,
     * swapping the halves on every save->reload cycle: cost 10
     * reloaded as 10<<16).  Format 0x105e converts the whole
     * genome+4..0x19 block, so the i32 is byte-swapped as a unit
     * exactly as the loader's format conversion reads it. */
    put_be32(raw.data + 80,
             (uint32_t)(inner58[0x16]) |
                 ((uint32_t)(inner58[0x17]) << 8) |
                 ((uint32_t)(inner58[0x18]) << 16) |
                 ((uint32_t)(inner58[0x19]) << 24));
    memcpy(raw.data + 84, inner58 + 0x36, 4);
    size_t pos = 88;
    if (fathers_or_null) {
        memcpy(raw.data + pos, fathers_or_null, 34);
        pos += 34;
    }
    if (pollen_or_null && !bug)
        memcpy(raw.data + pos, pollen_or_null, 10);
    // Bug mode: pollen bytes fall beyond the written length; the
    // 10 bytes at +88 stay zero, exactly as the original writes.
    finish_member(&raw, true, out);
    sl_bytes_free(&raw);
}

bool update_species_record_from_proto(SpeciesRecord *r,
                                      const uint8_t *proto1012,
                                      const uint8_t *animal_genome58,
                                      uint8_t color_flag) {
    if (r == NULL || proto1012 == NULL) return false;
    if (r->raw.size != (r->is_animal ? 384u : 680u)) return false;
    if (r->is_animal && animal_genome58 == NULL) return false;
    uint8_t * rec = r->raw.data;
    memcpy(rec, proto1012 + 0x44, 10);
    rec[9] = proto1012[0x3f3];
    // Name: proto+0xc C string -> Pascal at +10, capped at 15.
    size_t name_len = 0;
    while (name_len < 15 && proto1012[0xc + name_len] != 0) ++name_len;
    rec[10] = (uint8_t)(name_len);
    memset(rec + 11, 0, 15);
    memcpy(rec + 11, proto1012 + 0xc, name_len);
    const uint16_t category = (uint16_t)(
        proto1012[0x146] | (proto1012[0x147] << 8));
    const uint16_t tile_base = (uint16_t)(
        proto1012[0x3e6] | (proto1012[0x3e7] << 8));
    const uint16_t field30 = (uint16_t)(
        proto1012[0x3e4] | (proto1012[0x3e5] << 8));
    put_be16(rec + 26, category);
    put_be16(rec + 28, tile_base);
    put_be16(rec + 30, field30);
    rec[32] = proto1012[0x3e9];
    rec[33] = proto1012[0x3ec];
    // Colour bytes: save palette remap when colour flag is 0
    // (seg14:0x1f0 table, lossy -- duplicates in the table).
    static const uint8_t kSavePalette[16] = {
        15, 3, 9, 10, 6, 5, 11, 13, 12, 2, 8, 1, 7, 0, 7, 12};
    if (color_flag == 0) {
        rec[34] = kSavePalette[proto1012[0x3ea] & 0x0f];
        rec[36] = (uint8_t)(
            (kSavePalette[(proto1012[0x3eb] >> 4) & 0x0f] << 4) |
            kSavePalette[proto1012[0x3eb] & 0x0f]);
    } else {
        rec[34] = proto1012[0x3ea];
        rec[36] = proto1012[0x3eb];
    }
    rec[35] = proto1012[0x3ed];
    rec[37] = proto1012[0x3f0];
    rec[38] = proto1012[0x3f1];
    rec[39] = proto1012[0x3f2];
    if (r->is_animal)
        memcpy(rec + 40, animal_genome58 + 0x1e, 24);
    return refresh_species_record(r);
}

static bool tally_members(const MemberRecordVec *members, bool animal,
                          size_t species_count,
                          int32_t per[32], int64_t *bytes, SlString *err) {
    size_t i;
    memset(per, 0, 32 * sizeof *per);
    *bytes = 0;
    for (i = 0; i < members->size; ++i) {
        const MemberRecord *m = &members->data[i];
        MemberRecord copy;
        MemberRecord_init(&copy);
        MemberRecord_copy(&copy, m);
        if (!refresh_member_record(&copy, animal)) {
            MemberRecord_free(&copy);
            return fail(err, "member record size/flags mismatch");
        }
        if (copy.species_index >= 32) {
            MemberRecord_free(&copy);
            return fail(err, "member species_index >= 32");
        }
        /* Session 23 item 4: a member naming a species past the
         * record count tallies into a per-species slot the loader
         * never reads (it reads only plant/animal_species slots),
         * so the written member_bytes disagreed with the bytes
         * read back and the save was unloadable.  Reject here;
         * build_edited_lif_file omits such plants instead. */
        if (copy.species_index >= species_count) {
            MemberRecord_free(&copy);
            return fail(err, "member species_index >= species count");
        }
        per[copy.species_index] += 1;
        *bytes += (int64_t)m->raw.size;
        MemberRecord_free(&copy);
    }
    return true;
}

static bool recompute_lif_tail_inner(LifFile *f,
                                     const LifSaveOptions *options,
                        SlString *error) {
    size_t ri;
    if (f == NULL) return fail(error, "null LifFile");
    if (f->bio_raw.size != 1702)
        return fail(error, "bio_raw is not 1702 bytes");
    if (f->plant_records.size > 32 || f->animal_records.size > 32)
        return fail(error, "species count > 32");
    for (ri = 0; ri < f->plant_records.size; ++ri) {
        const SpeciesRecord *r = &f->plant_records.data[ri];
        if (r->is_animal || r->raw.size != 680)
            return fail(error, "plant species record size != 680");
    }
    for (ri = 0; ri < f->animal_records.size; ++ri) {
        const SpeciesRecord *r = &f->animal_records.data[ri];
        if (!r->is_animal || r->raw.size != 384)
            return fail(error, "animal species record size != 384");
    }
    const size_t layer_size =
        (size_t)(f->rows) * f->cols;
    /* layer_bytes/fork_len are u32 on disk; a crafted rows*cols
     * past that truncated silently (sweep 4). */
    if (layer_size > 0xffffffffu / 5u)
        return fail(error, "grid too large for .LIF layer_bytes");
    uint8_t flags = 0;
    uint32_t layer_bytes = 0;
    for (int i = 0; i < 5; ++i) {
        if (f->layers[i].size == 0) continue;
        if (f->layers[i].size != layer_size)
            return fail(error, "layer size != rows*cols (or empty)");
        flags = (uint8_t)(flags | (4u << i));
        layer_bytes += (uint32_t)(layer_size);
    }
    int64_t plant_bytes = 0, animal_bytes = 0;
    if (!tally_members(&f->plant_member_records, false,
                       f->plant_records.size,
                       f->plant_members_per_species, &plant_bytes, error) ||
        !tally_members(&f->animal_member_records, true,
                       f->animal_records.size,
                       f->animal_members_per_species, &animal_bytes, error))
        return false;
    if (plant_bytes > 2147483647LL || animal_bytes > 2147483647LL ||
        f->plant_member_records.size > 2147483647u ||
        f->animal_member_records.size > 2147483647u)
        return fail(error, "member totals too large for .LIF");
    if (f->plant_member_records.size != 0) flags |= 1;
    if (f->animal_member_records.size != 0) flags |= 2;

    f->flags = flags;
    f->layer_bytes = layer_bytes;
    f->plant_species = (uint16_t)(f->plant_records.size);
    f->animal_species = (uint16_t)(f->animal_records.size);
    f->plant_members =
        (int32_t)(f->plant_member_records.size);
    f->animal_members =
        (int32_t)(f->animal_member_records.size);
    f->plant_member_bytes = (int32_t)(plant_bytes);
    f->animal_member_bytes = (int32_t)(animal_bytes);

    uint8_t *bio = f->bio_raw.data;
    if (options->world_name.has || options->original_windows) {
        const char *name = options->world_name.has
                               ? sl_string_cstr(&options->world_name.value)
                               : "";
        const size_t name_size =
            options->world_name.has ? options->world_name.value.size : 0;
        const size_t len = name_size < 63 ? name_size : 63;
        memset(bio + 0x544, 0, 64);
        bio[0x544] = (uint8_t)len;
        memcpy(bio + 0x545, name, len);
        sl_string_assign_n(&f->world_name, name, len);
        // Has-name word at +0x564: 1 in memory, BE bytes 00 01.
        bio[0x564] = 0;
        bio[0x565] = 1;
    }
    bio[0x584] = flags;
    bio[0x585] = 0;
    put_be32(bio + 0x586, layer_bytes);
    put_be16(bio + 0x58a, f->rows);
    put_be16(bio + 0x58c, f->cols);
    put_be16(bio + 0x58e, f->plant_species);
    put_be16(bio + 0x590, f->animal_species);
    put_be32(bio + 0x592, (uint32_t)(f->plant_members));
    put_be32(bio + 0x596, (uint32_t)(f->animal_members));
    put_be32(bio + 0x59a, (uint32_t)(plant_bytes));
    put_be32(bio + 0x59e, (uint32_t)(animal_bytes));
    for (int i = 0; i < 32; ++i) {
        put_be32(bio + 0x5a2 + 4 * i,
                 (uint32_t)(
                     f->plant_members_per_species[i]));
        put_be32(bio + 0x622 + 4 * i,
                 (uint32_t)(
                     f->animal_members_per_species[i]));
    }
    memcpy(bio + 0x6a2, "SLZO", 4);

    const uint64_t fork_len =
        20ull + 1702 + layer_bytes +
        f->plant_records.size * 680ull +
        f->animal_records.size * 384ull +
        (uint64_t)(plant_bytes + animal_bytes);

    // Chunk header.
    if (f->chunk_raw.size != 20) bytes_assign_fill(&f->chunk_raw, 20, 0);
    memcpy(f->chunk_tag, "SLZO", 4);
    memcpy(f->chunk_raw.data, "SLZO", 4);
    f->chunk_inner_len = (uint32_t)(
        options->original_windows ? fork_len : fork_len - 20);
    put_be32(f->chunk_raw.data + 4, f->chunk_inner_len);
    if (options->original_windows) {
        f->chunk_field8 = 0;
        f->chunk_version = 1;
        put_be32(f->chunk_raw.data + 8, 0);
        put_be16(f->chunk_raw.data + 16, 1);
        put_be16(f->chunk_raw.data + 18, 0);
    }
    if (options->timestamp.has || options->original_windows) {
        f->chunk_timestamp =
            options->timestamp.has ? options->timestamp.value : 0;
        put_be32(f->chunk_raw.data + 12, f->chunk_timestamp);
    }

    // MacBinary header + padding.
    if (options->original_windows) {
        /* Session 22 interchange audit: species colours were
         * remapped with the base header's colour flag
         * (build_species), so the emitted header must carry that
         * same flag or the original loader applies the wrong
         * palette interpretation. Default to the base flag, not 0. */
        const uint8_t base_color_flag = f->header.color_flag;
        memset(f->header.raw, 0, sizeof f->header.raw);
        const SlString *name_src = options->mac_name.has
                                       ? &options->mac_name.value
                                       : (options->world_name.has
                                              ? &options->world_name.value
                                              : NULL);
        const char *name = name_src ? sl_string_cstr(name_src) : "";
        const size_t name_size = name_src ? name_src->size : 0;
        const size_t len = name_size < 63 ? name_size : 63;
        f->header.raw[1] = (uint8_t)len;
        memcpy(f->header.raw + 2, name, len);
        memcpy(f->header.raw + 65, "SLZO", 4);
        memcpy(f->header.raw + 69, "SMLS", 4);
        f->header.raw[74] = options->color_flag.has
                                ? options->color_flag.value
                                : base_color_flag;
        put_be32(f->header.raw + 83,
                 (uint32_t)(fork_len));
        put_be32(f->header.raw + 87, 0);
        const uint32_t ts =
            options->timestamp.has ? options->timestamp.value : 0;
        put_be32(f->header.raw + 91, ts);
        put_be32(f->header.raw + 95, ts);
        sl_string_assign_n(&f->header.name, name, len);
        memcpy(f->header.type, "SLZO", 4);
        memcpy(f->header.creator, "SMLS", 4);
        f->header.color_flag = f->header.raw[74];
        f->header.data_fork_len = (uint32_t)(fork_len);
        f->header.resource_fork_len = 0;
        f->header.created = ts;
        f->header.modified = ts;
        sl_bytes_clear(&f->tail_raw);
    } else {
        put_be32(f->header.raw + 83,
                 (uint32_t)(fork_len));
        f->header.data_fork_len = (uint32_t)(fork_len);
        /* Session 22: original loader prefers MacBinary name over
         * Bio name (7:0x5adc) and original saver writes title to
         * both; a preserve-mode rename must sync both or the
         * original shows (and re-saves) the old name. */
        if (options->mac_name.has || options->world_name.has) {
            const SlString *name = options->mac_name.has
                                       ? &options->mac_name.value
                                       : &options->world_name.value;
            const size_t len = name->size < 63 ? name->size : 63;
            memset(f->header.raw + 1, 0, 64);
            f->header.raw[1] = (uint8_t)len;
            memcpy(f->header.raw + 2, sl_string_cstr(name), len);
            sl_string_assign_n(&f->header.name, sl_string_cstr(name), len);
        }
        if (options->color_flag.has) {
            f->header.raw[74] = options->color_flag.value;
            f->header.color_flag = options->color_flag.value;
        }
        if (options->timestamp.has) {
            put_be32(f->header.raw + 95, options->timestamp.value);
            f->header.modified = options->timestamp.value;
        }
        if (f->header.resource_fork_len == 0) {
            const size_t pad =
                (size_t)((128 - (fork_len % 128)) % 128);
            bytes_assign_fill(&f->tail_raw, pad, 0);
        }
        // With a resource fork, tail_raw (padding + resource) is
        // preserved as parsed; re-padding an edited data fork in
        // front of a resource fork is not modelled (no shipped
        // file has one).
    }
    return true;
}


bool recompute_lif_tail(LifFile *f, const LifSaveOptions *options,
                        SlString *error) {
    /* NULL options means defaults (World_save_lif passes its
     * caller's options through); dereferencing it was a segfault
     * found in sweep 4. */
    if (options != NULL)
        return recompute_lif_tail_inner(f, options, error);
    LifSaveOptions defaults;
    LifSaveOptions_init(&defaults);
    bool ok = recompute_lif_tail_inner(f, &defaults, error);
    LifSaveOptions_free(&defaults);
    return ok;
}
