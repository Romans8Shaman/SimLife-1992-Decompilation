#include "sim_one.h"
#include "sound_main.h" /* session 13: song code constants */

#include <string.h>


static int16_t wrap16(int32_t v) {
    return (int16_t)((uint16_t)(v));
}
static uint16_t read_word(const uint8_t* p) {
    uint16_t v;
    memcpy(&v, p, 2);
    return v;
}

static void disaster_over(const DisasterHooks *h, int news, int16_t code) {
    if (h->disaster_over.fn) h->disaster_over.fn(h->disaster_over.ctx, news, code);
}

static int32_t count_bit(const uint8_t* p, size_t size,
                       int32_t num_cells, uint8_t bit) {
    int64_t n = num_cells;
    if (n < 0) n = 0;
    if ((uint64_t)(n) > size) n = (int64_t)(size);
    int32_t count = 0;
    for (int64_t i = 0; i < n; ++i)
        if (p[i] & bit) ++count;
    return count;
}


void start_heat_wave(DisasterState *s, const DisasterHooks *h) {
    /* _StartHeatWave 2:0x5b2f: _SZ_BeginSong(WARN code 0x2b00,
     * 0x3f).  Install SoundMain_begin_song_sz_cb (ctx=SoundMain*)
     * or a MainLoop_begin_song_sz wrapper as this hook. */
    if (h->begin_song.fn)
        h->begin_song.fn(h->begin_song.ctx,
                         SOUND_SZ_CODE_BASE + SOUND_SONG_WARN,
                         SOUND_SZ_VOLUME_EVENT);
    if (h->show_disaster_dialog.fn) h->show_disaster_dialog.fn(h->show_disaster_dialog.ctx, 0x1f44);
    if (h->record_history.fn) h->record_history.fn(h->record_history.ctx, 0xff, 0xff, 7);
    s->year_temp_factor = wrap16(s->year_temp_factor + 8);
    s->shifted_temp_factor = wrap16(s->shifted_temp_factor + 1);
}

void start_cold_wave(DisasterState *s, const DisasterHooks *h) {
    /* _StartColdWave 2:0x5b6b: _SZ_BeginSong(WARN 0x2b00, 0x3f),
     * same adapter as start_heat_wave. */
    if (h->begin_song.fn)
        h->begin_song.fn(h->begin_song.ctx,
                         SOUND_SZ_CODE_BASE + SOUND_SONG_WARN,
                         SOUND_SZ_VOLUME_EVENT);
    if (h->show_disaster_dialog.fn) h->show_disaster_dialog.fn(h->show_disaster_dialog.ctx, 0x1f40);
    if (h->record_history.fn) h->record_history.fn(h->record_history.ctx, 0xff, 0xff, 5);
    s->year_temp_factor = wrap16(s->year_temp_factor - 8);
    s->shifted_temp_factor = wrap16(s->shifted_temp_factor - 1);
}

void end_heat_wave(DisasterState *s, const DisasterHooks *h) {
    disaster_over(h, 5, 8);
    s->year_temp_factor = wrap16(s->year_temp_factor - 8);
    s->shifted_temp_factor = wrap16(s->shifted_temp_factor - 1);
    s->auto_heat = 0;
    s->heat_in_progress = 0;
}

void end_cold_wave(DisasterState *s, const DisasterHooks *h) {
    disaster_over(h, 6, 6);
    s->year_temp_factor = wrap16(s->year_temp_factor + 8);
    s->shifted_temp_factor = wrap16(s->shifted_temp_factor + 1);
    s->auto_cold = 0;
    s->cold_in_progress = 0;
}

void end_of_flood(DisasterState *s, const DisasterHooks *h) {
    disaster_over(h, 7, 0xa);
    s->ending_flood = 1;
    s->auto_flood = 0;
    s->flood_in_progress = 0;
}

void end_of_drought(DisasterState *s, const DisasterHooks *h) {
    disaster_over(h, 8, 0x2b);
    s->ending_drought = 1;
    s->year_rain_factor = wrap16(s->year_rain_factor + 8);
    s->shifted_rain_factor = wrap16(s->shifted_rain_factor + 1);
    s->auto_drought = 0;
    s->drought_in_progress = 0;
}

void check_if_fire_out(DisasterState *s, const DisasterHooks *h,
                       const uint8_t* pres, size_t pres_size,
                       int32_t num_cells) {
    int64_t n = num_cells;
    if (n < 0) n = 0;
    if ((uint64_t)(n) > pres_size)
        n = (int64_t)(pres_size);
    for (int64_t i = 0; i < n; ++i)
        if ((pres[i] & 7) == 6) return;  // still burning
    disaster_over(h, 4, 0x11);
    s->fire_in_progress = 0;
    s->auto_fire = 0;
}

int32_t get_num_river_bed_cells(const uint8_t* cell_lo,
                                     size_t size,
                                     int32_t num_cells) {
    return count_bit(cell_lo, size, num_cells, 0x80);
}
int32_t get_num_water_cells(const uint8_t* cell_lo,
                                 size_t size, int32_t num_cells) {
    return count_bit(cell_lo, size, num_cells, 0x40);
}

int16_t get_gestation_time_gene_val(const uint8_t* rec) {
    return (int16_t)((rec[0x26] + 1) << 1);
}
int16_t get_height_gene_val(const uint8_t* rec) {
    return rec[0x1f] ? rec[0x1f] : 1;
}
int16_t get_female_pct_gene_val(const uint8_t* rec) {
    int16_t v = (int16_t)(rec[0x23] >> 4);
    return v ? v : 1;
}
int16_t get_gest_size_pct_gene_val(const uint8_t* rec) {
    int16_t v = (int16_t)(rec[0x27] >> 2);
    return v ? v : 1;
}
int16_t get_num_children_gene_val(const uint8_t* rec) {
    if (!rec) return 0;
    return (int16_t)(1 << (rec[0x23] & 3));
}
int16_t get_gender_gene_val(const uint8_t* inner) {
    if (!inner) return 0;
    return (int16_t)(inner[0x28] & 3);
}

void get_plant_age_params(const uint8_t* rec, int32_t *out_a,
                          int32_t *out_b) {
    *out_b = rec[0x21] + (rec[0x21] < 0xff ? 1 : 0);
    *out_a = rec[0x16];
}

void get_animal_age_params(const uint8_t* rec,
                           const uint8_t* inner,
                           uint8_t life_span_exp, int32_t *out_a,
                           int32_t *out_b, int32_t *out_c) {
    // 16-bit shift then cwd: shift count is the raw byte (x86 masks
    // to 5 bits); in-game exponents are small.
    uint16_t shifted = (uint16_t)(
        (uint32_t)rec[0x21] << (life_span_exp & 31));
    int32_t base = (int16_t)(shifted);
    if (base == 0)
        base = (int16_t)(
            (uint16_t)(1u << (life_span_exp & 31)) + 4);
    /* _GetAnimalAgeParams 2:0xe2dd: base*14 divided by 10 with
     * __aFuldiv (unsigned), so a negative sign-extended base
     * (shifted bit 15 set) yields a huge positive dword, not a
     * negative quotient. */
    *out_a = (int32_t)(((uint32_t)(base) * 14u) / 10u);
    uint32_t product =
        (uint32_t)(inner[0x29]) *
        (uint32_t)(base);
    *out_b = (int32_t)(product >> 8);
    if (*out_b == 0) *out_b = 4;
    *out_c = ((rec[0x23] & 0xc) == 0xc) ? *out_a : base;
}

int32_t get_the_real_height(const uint8_t* rec, bool has_inner) {
    uint16_t size = read_word(rec + 0x14);
    if (has_inner) return size >> 7;
    switch (rec[0x22] & 0x30) {
        case 0x10: return size >> 6;
        case 0x20: return size >> 5;
        default: return size >> 4;  // 0x00 and 0x30
    }
}

int32_t get_the_real_weight(const uint8_t* rec, bool has_inner) {
    uint16_t weight = read_word(rec + 0x0e);
    if (has_inner) return weight >> 1;
    if (rec[0x08] & 0x10) return weight;
    switch (rec[0x22] & 0x30) {
        case 0x10: return (int32_t)(weight) << 2;
        case 0x20: return (int32_t)(weight) << 4;
        default: return (int32_t)(weight) << 6;
    }
}

int32_t get_baseline_root(const uint8_t* rec,
                               const uint8_t* inner) {
    int32_t v = (inner[0x1f] + inner[0x2a] + rec[0x22]) << 2;
    v += 300 * sl_popcount_u32(
                   (unsigned)(inner[0x28] & 0xfc));
    return v + 600;
}

void set_action_danger_limits(uint8_t a, uint8_t b,
                              uint8_t c, int16_t *out_lo,
                              int16_t *out_hi) {
    // mul byte: ax = a * b (a at bp+0xc, b at bp+0xa in the
    // original; parameter naming here follows that order).
    uint16_t hi = (uint16_t)(a * b);
    uint16_t lo =
        (uint16_t)((hi >> 8) * c);
    *out_hi = (int16_t)(hi);
    *out_lo = (int16_t)(lo);
    if (lo == hi) {
        if (lo != 0)
            *out_lo = wrap16((int32_t)(*out_lo - 1));
        else
            *out_hi = wrap16((int32_t)(*out_hi + 1));
    }
}

int16_t get_random_species_g(const DisasterState *s, SimRng *rng) {
    int16_t result = 0;
    if ((SimRng_q_random(rng) & 1) && s->num_animal_species > 0) {
        result = wrap16(SimRng_q_rand(rng, s->num_animal_species) | 0x20);
    } else if (s->num_plant_species > 0) {
        result = wrap16(SimRng_q_rand(rng, s->num_plant_species) & 0xdf);
    }
    if (SimRng_q_random(rng) & 1) result = wrap16(result | 0x40);
    return wrap16(result & 0x7f);
}

void touch_up_mutant_genes(uint8_t* rec, uint8_t* inner,
                           const DisasterState *s, SimRng *rng) {
    if (!inner) {
        rec[0x22] = (uint8_t)(
            (rec[0x22] & 0xcf) | (SimRng_q_random(rng) & 0x30));
        return;
    }
    if (s->create_immortal == 0) {
        rec[0x23] = (uint8_t)(rec[0x23] & 0xf3);
        rec[0x23] = (uint8_t)(
            rec[0x23] | ((SimRng_q_random(rng) & 1) ? 0x08 : 0x04));
    }
    uint8_t v = (uint8_t)(inner[0x28] & 0xfc);
    for (;;) {
        if (s->create_filter == 0) v = (uint8_t)(v & ~0x08);
        if (s->create_carnivore == 0)
            v = (uint8_t)(v & ~0x80);
        if (v != 0) break;
        v = (uint8_t)(SimRng_q_random(rng) & 0xfc);
    }
    inner[0x28] = (uint8_t)((inner[0x28] & 0x03) | v);
}

static void combine_bit(uint8_t *dst_byte, uint8_t a_byte,
                 uint8_t b_byte, uint16_t mask,
                 int16_t threshold, SimRng *rng) {
    *dst_byte = (uint8_t)(*dst_byte & ~(uint8_t)(mask));
    uint8_t src = ((SimRng_random(rng) & 0x7f) < threshold) ? b_byte : a_byte;
    *dst_byte = (uint8_t)(*dst_byte | (src & (uint8_t)(mask)));
}

void combine_genome_move_bit(uint8_t* dst, const uint8_t* parent_a,
                             const uint8_t* parent_b,
                             uint16_t mask, int16_t threshold,
                             SimRng *rng) {
    combine_bit(&dst[0x24], parent_a[0x08], parent_b[0x08], mask, threshold,
                rng);
}
void combine_genome_food_bit(uint8_t* dst_inner,
                             const uint8_t* parent_a,
                             const uint8_t* parent_b,
                             uint16_t mask, int16_t threshold,
                             SimRng *rng) {
    combine_bit(&dst_inner[0x28], parent_a[0x14], parent_b[0x14], mask,
                threshold, rng);
}

void copy_to_genes_only_struct(const uint8_t* rec,
                               const uint8_t* inner, uint8_t* dst) {
    memcpy(dst, rec + 0x1c, 10);
    if (inner) memcpy(dst + 10, inner + 0x1e, 0x18);
}

void copy_orgot_genome(uint8_t* dst, const uint8_t* src,
                       uint8_t* dst_inner,
                       const uint8_t* src_inner) {
    memcpy(dst + 0x1c, src + 0x1c, 10);
    if (dst_inner && src_inner)
        memcpy(dst_inner + 0x1e, src_inner + 0x1e, 0x18);
    for (int i = 0x1c; i <= 0x1e; ++i)
        if (dst[i] == 0) dst[i] = 1;
}

// Inner-genome byte offsets compared by both distance functions.
static const int kInnerOffsets[] = {0x28, 0x29, 0x1e, 0x1f, 0x20, 0x21,
                                 0x22, 0x23, 0x24, 0x25, 0x26, 0x27,
                                 0x2a, 0x2b, 0x2c};
static int pop_xor(uint8_t a, uint8_t b) {
    return sl_popcount_u32((unsigned)(a ^ b));
}

int16_t get_genome_dist(const uint8_t* rec,
                             const uint8_t* inner,
                             const uint8_t* genes_only) {
    int dist = 0;
    for (int i = 0; i < 9; ++i)
        dist += pop_xor(rec[0x1c + i], genes_only[i]);
    if (!inner) return (int16_t)(dist);
    for (size_t oi = 0; oi < sizeof kInnerOffsets / sizeof kInnerOffsets[0];
         ++oi) {
        int off = kInnerOffsets[oi];
        dist += pop_xor(inner[off], genes_only[off - 0x14]);
    }
    return (int16_t)(dist);
}

int16_t get_genome_dist2(const uint8_t* a,
                              const uint8_t* a_inner,
                              const uint8_t* b,
                              const uint8_t* b_inner) {
    int dist = 0;
    for (int i = 0; i < 9; ++i)
        dist += pop_xor(a[0x1c + i], b[0x1c + i]);
    if (!a_inner || !b_inner) return (int16_t)(dist);
    for (size_t oi = 0; oi < sizeof kInnerOffsets / sizeof kInnerOffsets[0];
         ++oi) {
        int off = kInnerOffsets[oi];
        dist += pop_xor(a_inner[off], b_inner[off]);
    }
    return (int16_t)(dist);
}

void mutate_char_gene(uint8_t *gene, uint8_t a, uint8_t b,
                      uint8_t mutation_exp,
                      const Get24BitPercentFn *get_24_bit_percent) {
    uint32_t threshold = (uint32_t)(a) * b;
    if (mutation_exp >= 32)
        threshold = 0;
    else
        threshold <<= mutation_exp;
    for (int bit = 0; bit < 8; ++bit) {
        if (get_24_bit_percent && get_24_bit_percent->fn &&
            get_24_bit_percent->fn(get_24_bit_percent->ctx, (int32_t)(threshold)))
            *gene = (uint8_t)(*gene ^ (1u << bit));
    }
}

void combine_parents_genomes(const DisasterState *s,
                             uint8_t* const (*args)[3],
                             const CombineParentsHooks *hooks) {
    if (s->use_alternate_ga != 0) {
        if (hooks->do_real_ga.fn) hooks->do_real_ga.fn(hooks->do_real_ga.ctx, args);
    } else {
        if (hooks->do_default_ga.fn) hooks->do_default_ga.fn(hooks->do_default_ga.ctx, args);
    }
    if (s->selected_scenario == 5 && hooks->touch_up_mutant_genes.fn)
        hooks->touch_up_mutant_genes.fn(hooks->touch_up_mutant_genes.ctx, (*args)[1]);
    if (hooks->check_animal_mutation.fn)
        hooks->check_animal_mutation.fn(hooks->check_animal_mutation.ctx, (*args)[1], (*args)[2]);
}

void get_plant_genome_from_shoot_pict(uint8_t* rec) {
    rec[0x4a] = (uint8_t)(rec[0x4a] & 0xf1);
    int v = rec[0x3f0];
    int remainder;
    if (v < 2) {
        remainder = v;
    } else if (v < 4) {
        rec[0x4a] = (uint8_t)(rec[0x4a] | 0x08);
        remainder = v - 2;
    } else if (v < 6) {
        rec[0x4a] = (uint8_t)(rec[0x4a] | 0x0c);
        remainder = v - 4;
    } else {
        rec[0x4a] = (uint8_t)(rec[0x4a] | 0x04);
        remainder = v - 6;
    }
    if (remainder == 1)
        rec[0x4a] = (uint8_t)(rec[0x4a] | 0x02);
}

void redraw_cells(void) {}
void seg_code_stub8(void) {}
void draw_the_picture_strings(void) {}

