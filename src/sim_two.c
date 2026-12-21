#include "sim_two.h"

#include <string.h>


static bool in_range(int32_t i, size_t size) {
    return i >= 0 && (size_t)(i) < size;
}
static int32_t read_dword(const uint8_t* p) {
    int32_t v;
    memcpy(&v, p, 4);
    return v;
}
static void write_dword(uint8_t* p, int32_t v) { memcpy(p, &v, 4); }
static const size_t kMemberStride = 0x26;


void copy_to_pollen(const uint8_t* rec, uint8_t* pollen) {
    memcpy(pollen, rec + 0x1c, 10);
}
void copy_from_pollen(const uint8_t* pollen, uint8_t* rec) {
    memcpy(rec + 0x1c, pollen, 10);
}

void clear_pred_data(uint8_t* rec) {
    rec[0x146] = 0;
    rec[0x147] = 0;
    memset(rec + 0xc6, 0, 0x80);
}

void clear_pop_data(uint8_t* rec) {
    rec[0x3e0] = 0;
    memset(rec + 0x188, 0, 100);
    memset(rec + 0x1ec, 0, 100);
    memset(rec + 0x250, 0, 100);
    rec[0x3e1] = 0;
    memset(rec + 0x2b4, 0, 100);
    memset(rec + 0x318, 0, 100);
    memset(rec + 0x37c, 0, 100);
}

void clear_out_dynamic_stats(uint8_t* dyn_buffer) {
    if (dyn_buffer) memset(dyn_buffer, 0, 0x44c);
}

void clear_out_all_dynamic_stats(
    const SimTwoState *s, uint8_t* const (*zoo_dyn)[32],
    uint8_t* const (*leaf_dyn)[32]) {
    if (s->all_stats_on == 0) return;
    for (int i = 0; i < 32; ++i) {
        clear_out_dynamic_stats((*zoo_dyn)[i]);
        clear_out_dynamic_stats((*leaf_dyn)[i]);
    }
}

void spread_std(const SimTwoState *s, uint8_t* a, uint8_t* b) {
    if (s->std_in_progress == 0) return;
    if (a[8] & 2)
        b[8] = (uint8_t)(b[8] | 2);
    else if (b[8] & 2)
        a[8] = (uint8_t)(a[8] | 2);
}

void swap_cell_hi(void **next_ptr, void **pres_ptr) {
    void *tmp = *next_ptr;
    *next_ptr = *pres_ptr;
    *pres_ptr = tmp;
}

uint8_t* get_species(int16_t kind, int16_t index,
                          const SpeciesArray *zoo,
                          const SpeciesArray *leaf) {
    if (index == -1) return NULL;
    // Original indexes unchecked; guard only against host UB.
    if (index < 0 || index >= 32) return NULL;
    return kind == 2 ? (*leaf)[index] : (*zoo)[index];
}

void set_global_species(SimTwoState *s, int16_t index,
                        int16_t kind, const SpeciesArray *zoo,
                        const SpeciesArray *leaf) {
    s->meat_leaf_select = kind;
    s->selected_orgot = index;
    s->dashboard_species = get_species(kind, index, zoo, leaf);
}

int16_t get_soil_depth(const uint8_t* cell_lo, size_t size,
                            int32_t cell, uint8_t flag,
                            int32_t cols) {
    int64_t idx = (flag & 1) ? cell : (int64_t)(cell) + cols;
    idx &= ~(int64_t)1;
    if (idx < 0 || (uint64_t)(idx) >= size) return 0;
    return (int16_t)((cell_lo[idx] & 0x38) >> 3);
}

static void dec_i16(int16_t *v) {
    *v = (int16_t)((uint16_t)(*v) - 1);
}
static void inc_i16(int16_t *v) {
    *v = (int16_t)((uint16_t)(*v) + 1);
}

void get_water_xy(int16_t dir, int16_t *x, int16_t *y,
                  int16_t blocked) {
    if (dir == blocked) return;
    switch (dir) {
        case 1: dec_i16(x); dec_i16(y); break;
        case 2: dec_i16(y); break;
        case 4: inc_i16(x); dec_i16(y); break;
        case 8: inc_i16(x); break;
        case 16: inc_i16(x); inc_i16(y); break;
        case 32: inc_i16(y); break;
        case 64: dec_i16(x); inc_i16(y); break;
        case 128: dec_i16(x); break;
        default: break;
    }
}

static void line_axis(int32_t diff, int32_t *out, int16_t *sign) {
    if (diff < 0) {
        *out = (int32_t)(0u - (uint32_t)(diff));
        *sign = -1;
    } else {
        *out = diff;
        *sign = 1;
    }
}

void get_line_lengths(int32_t a, int32_t b, int32_t c,
                      int32_t d, int32_t *out_x,
                      int16_t *sign_x, int32_t *out_y,
                      int16_t *sign_y) {
    line_axis((int32_t)((uint32_t)(c) -
                                   (uint32_t)(a)),
         out_x, sign_x);
    line_axis((int32_t)((uint32_t)(d) -
                                   (uint32_t)(b)),
         out_y, sign_y);
}

void set_alt_vectors(SimTwoState *s, const uint8_t* cell_lo,
                     size_t size, int8_t v1, int8_t v2,
                     int8_t v3, int8_t bit, int32_t cell) {
    if (in_range(cell, size) && (cell_lo[cell] & 0x80)) {
        s->has_water = (int16_t)(s->has_water | bit);
        return;
    }
    if (v3 < v1)
        s->lower_any = (int16_t)(s->lower_any | bit);
    if (v3 == v1)
        s->same_hi = (int16_t)(s->same_hi | bit);
    if (v3 == v2)
        s->lower_one = (int16_t)(s->lower_one | bit);
}

void change_season(SimTwoState *s, int32_t day,
                   int16_t vernal_equinox,
                   int16_t summer_solstice,
                   int16_t autumnal_equinox) {
    if (day == 0)
        s->the_season = 0x80;
    else if (day == (uint16_t)(vernal_equinox))
        s->the_season = 0xc0;
    else if (day == (uint16_t)(summer_solstice))
        s->the_season = 0;
    else if (day == (uint16_t)(autumnal_equinox))
        s->the_season = 0x40;
    else
        return;
    s->day_of_season = 0;
}

void erase_all_trails(SimTwoState *s, uint8_t* trail, size_t size,
                      int32_t num_cells) {
    int64_t n = num_cells;
    if (n < 0) n = 0;
    if ((uint64_t)(n) > size)
        n = (int64_t)(size);
    memset(trail, 0, (size_t)(n));
    if (s->map_trail_on != 0) s->draw_all_map_cells = 1;
}

static void set_plant_stage(SimTwoState *s, int32_t cell,
                     uint8_t* plant_cell, size_t plant_cell_size,
                     uint8_t* cell_lo, size_t cell_lo_size,
                     uint8_t stage) {
    if (in_range(cell, plant_cell_size))
        plant_cell[cell] = (uint8_t)(
            (plant_cell[cell] & 0x9f) | stage);
    s->sim_tick_plant_stage = stage;
    if (in_range(cell, cell_lo_size))
        cell_lo[cell] = (uint8_t)(cell_lo[cell] | 4);
}

void flower_plant(SimTwoState *s, int32_t cell,
                  uint8_t* plant_cell, size_t plant_cell_size,
                  uint8_t* cell_lo, size_t cell_lo_size,
                  const int16_t (*frame_words)[4],
                  const FrameDirtyFn *frame_dirty) {
    set_plant_stage(s, cell, plant_cell, plant_cell_size, cell_lo,
                    cell_lo_size, 0x40);
    if (frame_dirty && frame_dirty->fn) frame_dirty->fn(frame_dirty->ctx, frame_words);
}

void dont_flower_plant(SimTwoState *s, int32_t cell,
                       uint8_t* plant_rec, uint8_t* plant_cell,
                       size_t plant_cell_size, uint8_t* cell_lo,
                       size_t cell_lo_size,
                       const int16_t (*frame_words)[4],
                       const FrameDirtyFn *frame_dirty) {
    if (plant_rec[8] & 4)
        plant_rec[8] = (uint8_t)(plant_rec[8] | 8);
    plant_rec[8] = (uint8_t)(plant_rec[8] & 0xf9);
    set_plant_stage(s, cell, plant_cell, plant_cell_size, cell_lo,
                    cell_lo_size, 0x60);
    if (frame_dirty && frame_dirty->fn) frame_dirty->fn(frame_dirty->ctx, frame_words);
}

uint8_t* find_the_orgot(MemberListNode* head,
                             int16_t start_index,
                             uint8_t alive_byte) {
    for (MemberListNode* node = head; node; node = node->next) {
        int16_t start =
            node->count > start_index ? start_index : 0;
        if (!node->members) continue;
        for (int16_t i = start; i < node->count; ++i) {
            uint8_t* member =
                node->members + (size_t)(i) * kMemberStride;
            if ((member[8] & 1) == alive_byte) return member;
        }
    }
    return NULL;
}

uint8_t* find_orgot_xy_species(
    int32_t x, int32_t y, MemberListNode* head,
    const InnerOfFn *inner_of) {
    for (MemberListNode* node = head; node; node = node->next) {
        if (!node->members || node->count <= 0) continue;
        for (int16_t i = 0; i < node->count; ++i) {
            uint8_t* member =
                node->members + (size_t)(i) * kMemberStride;
            if (member[8] == 0) continue;
            const uint8_t *inner = (inner_of && inner_of->fn)
                                ? inner_of->fn(inner_of->ctx, member)
                                : NULL;
            if (!inner) continue;
            uint16_t inner_x;
            memcpy(&inner_x, inner, 2);
            if (y >= 0 && y <= 255 && inner[2] == y && inner_x == (uint16_t)(x) &&
                (x >> 16) == 0)
                return member;
        }
    }
    return NULL;
}

uint8_t* find_orgot_num_species(int16_t index, int32_t id,
                                     const SimTwoState *s,
                                     const SpeciesListArray *zoo_lists,
                                     const SpeciesListArray *leaf_lists) {
    if (index < 0 || index >= 32) return NULL;
    MemberListNode* head =
        s->meat_leaf_select == 2 ? (*leaf_lists)[index] : (*zoo_lists)[index];
    for (MemberListNode* node = head; node; node = node->next) {
        if (!node->members || node->count <= 0) continue;
        for (int16_t i = 0; i < node->count; ++i) {
            uint8_t* member =
                node->members + (size_t)(i) * kMemberStride;
            if ((member[8] & 1) && read_dword(member + 4) == id)
                return member;
        }
    }
    return NULL;
}

void place_one_orgot(int32_t cell, int16_t kind,
                     int16_t index, uint8_t* plant_cell,
                     size_t plant_cell_size,
                     uint8_t* animal_cell,
                     size_t animal_cell_size, uint8_t* cell_lo,
                     size_t cell_lo_size, const SpeciesArray *zoo,
                     const SpeciesArray *leaf) {
    uint8_t byte = (uint8_t)(index | 0x80);
    uint8_t* species = NULL;
    if (kind == 2) {
        if (in_range(cell, plant_cell_size)) plant_cell[cell] = byte;
        if (index >= 0 && index < 32) species = (*leaf)[index];
        if (species) {
            write_dword(species + 4, read_dword(species + 4) + 1);
            write_dword(species + 8, read_dword(species + 8) + 1);
        }
    } else {
        if (in_range(cell, animal_cell_size)) animal_cell[cell] = byte;
        if (index >= 0 && index < 32) species = (*zoo)[index];
        if (species) write_dword(species + 4, read_dword(species + 4) + 1);
    }
    if (in_range(cell, cell_lo_size))
        cell_lo[cell] =
            (uint8_t)((cell_lo[cell] & 0xfc) | 4);
}

int16_t get_plant_genome_dist(const uint8_t* a,
                                   const uint8_t* b) {
    int dist = 0;
    for (int i = 0; i < 9; ++i)
        dist += sl_popcount_u32((unsigned)(a[i] ^ b[i]));
    return (int16_t)(dist << 1);
}

void combine_plant_genomes(
    const SimTwoState *s, const uint8_t* const (*args)[4],
    const DoRealGaFn *do_real_ga,
    const DoDefaultGaFn *do_default_ga) {
    if (s->use_alternate_ga != 0) {
        if (do_real_ga && do_real_ga->fn) do_real_ga->fn(do_real_ga->ctx, args);
    } else {
        if (do_default_ga && do_default_ga->fn) do_default_ga->fn(do_default_ga->ctx, args);
    }
}

void asexual_plant_genetics(
    const uint8_t* src, uint8_t* dst,
    const MutateFn *mutate) {
    uint8_t temp[10];
    memcpy(temp, src + 0x1c, 10);
    if (mutate && mutate->fn) mutate->fn(mutate->ctx, temp, src[9]);
    memcpy(dst + 0x1c, temp, 10);
}

const FractPoint* get_point_num(const FractPoint* head, int16_t n) {
    const FractPoint* node = head;
    int16_t count = 0;
    while (node) {
        ++count;
        if (count == n) return node;
        node = node->next;
    }
    return NULL;
}

static void add_point(PointList *list, int32_t x, int32_t y,
               SimRng *rng) {
    int16_t slot;
    if (list->next_free < 0x31f) {
        slot = list->next_free;
        list->next_free = (int16_t)(list->next_free + 1);
    } else {
        slot = (int16_t)(SimRng_q_rand(rng, 0x320));
    }
    list->points[slot].first = (int16_t)(x);
    list->points[slot].second = (int16_t)(y);
}

void add_branch_point(PointList *list, int32_t x, int32_t y,
                      SimRng *rng) {
    add_point(list, x, y, rng);
}
void add_river_point(PointList *list, int32_t x, int32_t y,
                     SimRng *rng) {
    add_point(list, x, y, rng);
}

void check_animal_diversity_food(int16_t index,
                                 const uint8_t* inner,
                                 AnimalDiversityRow* rows,
                                 size_t row_count) {
    if (!inner || !rows || index < 0 ||
        (size_t)index >= row_count)
        return;
    static const struct { uint8_t bit; int slot; } kMap[] = {
        {0x80, 0}, {0x10, 1}, {0x20, 2},
        {0x04, 3}, {0x40, 4}, {0x08, 5}};
    for (size_t ei = 0; ei < sizeof kMap / sizeof kMap[0]; ++ei)
        if (inner[0x28] & kMap[ei].bit) rows[index][kMap[ei].slot]++;
}

void check_plant_div_seed_nect(int16_t index,
                               const uint8_t* rec,
                               PlantDiversityRow* rows,
                               size_t row_count) {
    if (!rec || !rows || index < 0 || (size_t)index >= row_count)
        return;
    int stage = rec[0x22] & 0x0c;
    bool bit2 = (rec[0x22] & 0x02) != 0;
    int slot;
    switch (stage) {
        case 0x0c: slot = bit2 ? 0 : 4; break;
        case 0x00: slot = bit2 ? 2 : 6; break;
        case 0x04: slot = bit2 ? 3 : 7; break;
        default:   slot = bit2 ? 1 : 5; break;  // 0x08
    }
    rows[index][slot]++;
}

static int16_t gene_pool_argmax(
    const FillPoolFn *fill_pool) {
    GenePool pool;
    memset(pool, 0, sizeof pool);
    if (fill_pool && fill_pool->fn) fill_pool->fn(fill_pool->ctx, &pool);
    int16_t best = -1;
    uint16_t best_value = 0;
    for (int i = 0; i < 64; ++i) {
        if (pool[i] > best_value) {
            best_value = pool[i];
            best = (int16_t)i;
        }
    }
    return best;
}

int16_t get_single_continue_species_gene_max(
    const FillPoolFn *fill_pool) {
    return gene_pool_argmax(fill_pool);
}
int16_t get_single_discrete_species_gene_max(
    const FillPoolFn *fill_pool) {
    return gene_pool_argmax(fill_pool);
}

int16_t wipe_out_pop(SimTwoState *s, const WipeOutHooks *hooks) {
    if (s->world_population == 0) return 0;
    if (hooks->free_the_hilite_orgot.fn)
        hooks->free_the_hilite_orgot.fn(hooks->free_the_hilite_orgot.ctx);
    if (hooks->close_all_but_map_and_edit.fn)
        hooks->close_all_but_map_and_edit.fn(
            hooks->close_all_but_map_and_edit.ctx);
    int16_t saved = s->show_extinction;
    s->show_extinction = 0;
    if (hooks->free_all_species.fn)
        hooks->free_all_species.fn(hooks->free_all_species.ctx);
    s->show_extinction = saved;
    return 1;
}

void get_one_orgot_storage(
    uint8_t* a, uint8_t* b,
    const GetOrgotStorageFn *get_orgot_storage) {
    if (get_orgot_storage && get_orgot_storage->fn) get_orgot_storage->fn(get_orgot_storage->ctx, 1, a, b);
}

void redraw_map_layer_buttons(void) {}

