/* See genome.h.  Static-verified only (decompilation +
 * loader_view disassembly); nothing oracle-verified. */
#include "genome.h"

#include "engine_loops.h" /* mutate_*, check_animal_mutation,
                             make_species_consistent */
#include "sim_one.h"      /* copy_to_genes_only_struct,
                             touch_up_mutant_genes */

void genome_params_from_sim_state(GenomeParams *out,
                                  const SimState *state) {
    GenomeParams_init(out);
    if (!state) return;
    out->mutation_exp = state->gMutationExp;
    out->replicate_sloppy = state->gReplicateSloppy;
    out->replicate_error_offset = state->gReplicateErrorOffset;
    out->use_alternate_ga = state->gUseAlternateGA;
    out->num_cross_overs = state->gNumCrossOvers;
    out->num_animal_species = state->gNumAnimalSpecies;
    out->num_plant_species = state->gNumPlantSpecies;
    out->selected_scenario = state->gTheSelectedScenario;
    out->create_immortal = state->gCreateImmortalMutants;
    out->create_filter = state->gCreateFilterMutants;
    out->create_carnivore = state->gCreateCarnivoreMutants;
    memcpy(out->meat_gene_order, state->gMeatGeneOrder,
           sizeof out->meat_gene_order);
    memcpy(out->leaf_gene_order, state->gLeafGeneOrder,
           sizeof out->leaf_gene_order);
}

static void loop_state_from_params(EngineLoopState *ls,
                                   const GenomeParams *params) {
    EngineLoopState_init(ls);
    if (!params) return;
    ls->mutation_exp = params->mutation_exp;
    ls->replicate_sloppy = params->replicate_sloppy;
    ls->replicate_error_offset = params->replicate_error_offset;
    ls->use_alternate_ga = params->use_alternate_ga;
    ls->num_cross_overs = params->num_cross_overs;
    ls->num_animal_species = params->num_animal_species;
    ls->num_plant_species = params->num_plant_species;
    ls->selected_scenario = params->selected_scenario;
    memcpy(ls->meat_gene_order, params->meat_gene_order,
           sizeof ls->meat_gene_order);
    memcpy(ls->leaf_gene_order, params->leaf_gene_order,
           sizeof ls->leaf_gene_order);
}

void genome_mutate_plant(const GenomeParams *params,
                         uint8_t genes[10], uint8_t radiation,
                         SimRng *rng) {
    EngineLoopState ls;
    loop_state_from_params(&ls, params);
    mutate_plant_genome(&ls, genes, radiation, rng);
}

void genome_mutate_animal(const GenomeParams *params,
                          uint8_t genes[34], uint8_t radiation,
                          SimRng *rng) {
    EngineLoopState ls;
    loop_state_from_params(&ls, params);
    mutate_animal_genome(&ls, genes, radiation, rng);
}

/* ---- Plant GA -------------------------------------------------- */

static uint8_t ga_pick_byte(const uint8_t *a, const uint8_t *b,
                            uint8_t thresh, SimRng *rng, int i) {
    uint16_t roll = (uint16_t)SimRng_random(rng) & 0x7f;
    return roll < thresh ? b[i] : a[i];
}
static void ga_pick_bits(const uint8_t *a, const uint8_t *b,
                         uint8_t thresh, SimRng *rng, int i,
                         uint8_t mask, uint8_t *dst_byte) {
    uint16_t roll = (uint16_t)SimRng_random(rng) & 0x7f;
    uint8_t src = roll < thresh ? b[i] : a[i];
    *dst_byte = (uint8_t)((*dst_byte & ~mask) | (src & mask));
}

void genome_combine_plant(const GenomeParams *params,
                          const uint8_t a[10], const uint8_t b[10],
                          const uint8_t *species, uint8_t dst[10],
                          SimRng *rng) {
    if (!a || !b || !dst || !rng) return;
    if (params && params->use_alternate_ga != 0) {
        /* _DoPlantRealGA: gene-order crossover. */
        bool from_b = ((uint16_t)SimRng_q_random(rng) & 1) != 0;
        int16_t interval =
            (params->num_cross_overs == 1 ||
             params->num_cross_overs == 2)
                ? 9
                : 4;
        for (int i = 0; i < 9; ++i) {
            uint8_t gene = params->leaf_gene_order[i];
            if (gene >= 1 && gene <= 9)
                dst[gene - 1] =
                    from_b ? b[gene - 1] : a[gene - 1];
            if (SimRng_q_rand(rng, interval) == 1)
                from_b = !from_b;
        }
        return;
    }
    /* _DoPlantDefaultGA: pick order 0,1,2,3,5,4,7, then bit
     * groups of gene 6 (c0,30,02,01,0c) and gene 8
     * (07,38,c0).  dst[9] untouched. */
    uint8_t thresh = species ? (uint8_t)(species[0x3ec] >> 1) : 0;
    static const int kOrder[7] = {0, 1, 2, 3, 5, 4, 7};
    for (int i = 0; i < 7; ++i)
        dst[kOrder[i]] =
            ga_pick_byte(a, b, thresh, rng, kOrder[i]);
    static const uint8_t kMask6[5] = {0xc0, 0x30, 0x02, 0x01,
                                      0x0c};
    for (int i = 0; i < 5; ++i)
        ga_pick_bits(a, b, thresh, rng, 6, kMask6[i], &dst[6]);
    static const uint8_t kMask8[3] = {0x07, 0x38, 0xc0};
    for (int i = 0; i < 3; ++i)
        ga_pick_bits(a, b, thresh, rng, 8, kMask8[i], &dst[8]);
}

/* ---- Animal GA ------------------------------------------------- */

typedef struct {
    const GenomeHistoryFn *history;
} GenomeHistoryCtx;
static void genome_history_cb(void *ctx, uint8_t species,
                              int16_t kind, int16_t code) {
    GenomeHistoryCtx *c = (GenomeHistoryCtx *)ctx;
    if (c->history && c->history->fn)
        c->history->fn(c->history->ctx, species, kind, code);
}

static void genome_touch_up(const GenomeParams *params,
                            uint8_t *child, uint8_t *child_inner,
                            SimRng *rng) {
    DisasterState ds;
    DisasterState_init(&ds);
    if (params) {
        ds.create_immortal = params->create_immortal;
        ds.create_filter = params->create_filter;
        ds.create_carnivore = params->create_carnivore;
        ds.use_alternate_ga = params->use_alternate_ga;
        ds.selected_scenario = params->selected_scenario;
        ds.num_animal_species = params->num_animal_species;
        ds.num_plant_species = params->num_plant_species;
    }
    touch_up_mutant_genes(child, child_inner, &ds, rng);
}

static void genome_check_mutation(uint8_t *child,
                                  uint8_t *child_inner,
                                  uint8_t *species,
                                  const GenomeHistoryFn *history) {
    EngineLoopHooks hooks;
    EngineLoopHooks_init(&hooks);
    GenomeHistoryCtx ctx = {history};
    hooks.record_history.fn = genome_history_cb;
    hooks.record_history.ctx = &ctx;
    check_animal_mutation(child, child_inner, species, &hooks);
}

/* Destination byte for genes-only index g in child record. */
static uint8_t *child_gene_byte(uint8_t *child,
                                uint8_t *child_inner, int g) {
    if (g < 10) return child + 0x1c + g;
    return child_inner ? child_inner + 0x1e + (g - 10) : NULL;
}

void genome_combine_animal(const GenomeParams *params,
                           const uint8_t *mother,
                           const uint8_t *mother_inner,
                           const uint8_t *fathers,
                           uint8_t *child, uint8_t *child_inner,
                           uint8_t *species,
                           const GenomeHistoryFn *history,
                           SimRng *rng) {
    if (!mother || !child || !rng) return;
    GenomeParams local;
    GenomeParams_init(&local);
    if (params) local = *params;
    bool alternate = local.use_alternate_ga != 0;

    /* Both GAs: copy mother genes, mutate with mother[9]. */
    uint8_t genes[34];
    copy_to_genes_only_struct(mother, mother_inner, genes);
    genome_mutate_animal(&local, genes, mother[9], rng);

    if (!fathers && !alternate) {
        /* BUG-PRESERVED (_DoAnimalDefaultGA no-fathers path):
         * copy+mutate again, copy to child, touch-up/check
         * inside the GA, then again in the dispatcher tail
         * below. */
        uint8_t again[34];
        copy_to_genes_only_struct(mother, mother_inner, again);
        genome_mutate_animal(&local, again, mother[9], rng);
        memcpy(child + 0x1c, again, 10);
        if (child_inner)
            memcpy(child_inner + 0x1e, again + 10, 24);
        if (local.selected_scenario == 5)
            genome_touch_up(&local, child, child_inner, rng);
        genome_check_mutation(child, child_inner, species,
                              history);
    } else if (alternate) {
        /* _DoAnimalRealGA: gene-order crossover.  Missing
         * fathers reads as mother genes (deviation; original
         * dereferences null). */
        static const uint8_t kCaseGene[33] = {
            0, 0, 12, 15, 1, 13, 16, 2, 14, 17, 5, 21, 18, 19,
            3, 4, 6, 22, 11, 7, 8, 20, 10, 23, 24, 25, 26, 27,
            28, 29, 30, 31, 32};
        bool from_father =
            ((uint16_t)SimRng_q_random(rng) & 1) != 0;
        int16_t interval;
        switch (local.num_cross_overs) {
            case 1: interval = 0x20; break;
            case 2: interval = 0x10; break;
            case 4: interval = 8; break;
            default: interval = 4; break;
        }
        for (int i = 0; i < 32; ++i) {
            uint8_t gene_case = local.meat_gene_order[i];
            if (gene_case >= 1 && gene_case <= 32) {
                int g = kCaseGene[gene_case];
                uint8_t *dst =
                    child_gene_byte(child, child_inner, g);
                if (dst)
                    *dst = (from_father && fathers) ? fathers[g]
                                                    : genes[g];
            }
            if (SimRng_q_rand(rng, interval) == 1)
                from_father = !from_father;
        }
    } else {
        /* _DoAnimalDefaultGA pick order (decompiled).  Bit
         * picks do not mutate the mother gene byte; only the
         * final pick of each byte assigns it, which is
         * unobservable here. */
        uint8_t thresh =
            species ? (uint8_t)(species[0x3ec] >> 1) : 0;
        static const int kOrder[7] = {0, 1, 2, 3, 6, 4, 5};
        for (int i = 0; i < 7; ++i) {
            int g = kOrder[i];
            *child_gene_byte(child, child_inner, g) =
                ga_pick_byte(genes, fathers, thresh, rng, g);
        }
        static const uint8_t kMask7[3] = {0x03, 0xf0, 0x0c};
        for (int i = 0; i < 3; ++i)
            ga_pick_bits(genes, fathers, thresh, rng, 7,
                         kMask7[i], child + 0x23);
        static const uint8_t kMask8[5] = {0xf0, 0x01, 0x02,
                                          0x04, 0x08};
        for (int i = 0; i < 5; ++i)
            ga_pick_bits(genes, fathers, thresh, rng, 8,
                         kMask8[i], child + 0x24);
        if (child_inner) {
            static const int kInnerOrder[16] = {
                21, 10, 11, 12, 13, 14, 15, 16,
                17, 18, 19, 22, 24, 23, 25, 26};
            for (int i = 0; i < 16; ++i) {
                int g = kInnerOrder[i];
                *child_gene_byte(child, child_inner, g) =
                    ga_pick_byte(genes, fathers, thresh, rng, g);
            }
            for (int g = 27; g <= 32; ++g)
                *child_gene_byte(child, child_inner, g) =
                    ga_pick_byte(genes, fathers, thresh, rng, g);
            static const uint8_t kMask20[7] = {0x10, 0x08, 0x20,
                                               0x40, 0x80, 0x04,
                                               0x03};
            for (int i = 0; i < 7; ++i)
                ga_pick_bits(genes, fathers, thresh, rng, 20,
                             kMask20[i], child_inner + 0x28);
        }
    }

    /* _CombineParentsGenomes tail. */
    if (local.selected_scenario == 5)
        genome_touch_up(&local, child, child_inner, rng);
    genome_check_mutation(child, child_inner, species, history);
}

/* ---- Genome picture getters ------------------------------------ */

void genome_from_head_pict(uint8_t *proto, uint8_t *inner) {
    if (!proto) return;
    /* food, inner+0x1f, inner+0x1e| , proto+0x4c| ,
     * inner+0x2b| ; verified against disassembly
     * 2:0xf45c..0xf661. */
    static const struct {
        uint8_t food, height, sense, move, sense2;
    } kHead[18] = {
        {0x08, 0x00, 0x0, 0x00, 0x8}, {0x08, 0x18, 0x7, 0x00, 0xc},
        {0x08, 0x40, 0xf, 0x00, 0x0}, {0x04, 0x00, 0x1, 0x00, 0x8},
        {0x04, 0x20, 0x3, 0x10, 0xc}, {0x04, 0x40, 0x8, 0x20, 0x0},
        {0x20, 0x20, 0x3, 0x10, 0x8}, {0x20, 0x40, 0x9, 0x50, 0xc},
        {0x20, 0xc8, 0xd, 0x70, 0x0}, {0x40, 0x00, 0x0, 0x00, 0x8},
        {0x40, 0x20, 0x2, 0x00, 0xc}, {0x40, 0x48, 0x4, 0x00, 0x0},
        {0x80, 0x20, 0x4, 0x00, 0x8}, {0x80, 0x80, 0xa, 0x70, 0xc},
        {0x80, 0xff, 0xf, 0xa0, 0x0}, {0x10, 0x10, 0x1, 0x00, 0x8},
        {0x10, 0x20, 0x5, 0x00, 0xc}, {0x10, 0x94, 0x9, 0x00, 0x0},
    };
    if (inner) {
        inner[0x28] &= 0x03;
        inner[0x1e] &= 0xf0;
        inner[0x2b] &= 0xf3;
    }
    proto[0x4c] &= 0x0f;
    uint8_t v = proto[0x3f0];
    if (v >= 18) {
        if (inner) inner[0x28] |= 0x10;
        return;
    }
    if (inner) {
        inner[0x28] |= kHead[v].food;
        inner[0x1f] = kHead[v].height;
        inner[0x1e] |= kHead[v].sense;
        inner[0x2b] |= kHead[v].sense2;
    }
    proto[0x4c] |= kHead[v].move;
}

void genome_from_body_pict(uint8_t *proto) {
    if (!proto) return;
    proto[0x4c] &= 0xf0;
    uint8_t v = proto[0x3f1];
    if (v < 5) {
        proto[0x4c] |= 1;
    } else if (v < 10) {
        proto[0x4c] |= 2;
        v = (uint8_t)(v - 5);
    } else if (v < 15) {
        proto[0x4c] |= 4;
        v = (uint8_t)(v - 10);
    } else {
        proto[0x4c] |= 8;
        v = (uint8_t)(v - 15);
    }
    static const uint8_t kWater[5] = {0x1e, 0x3c, 0x78, 0x8c,
                                      0xf0};
    static const uint8_t kFood[5] = {0x32, 0x64, 0xa0, 0xb4,
                                     0xf0};
    if (v < 5) {
        proto[0x45] = kWater[v];
        proto[0x44] = kFood[v];
    }
}

void genome_from_tail_pict(uint8_t *proto, uint8_t *inner,
                           SimRng *rng) {
    if (!proto || !rng) return;
    proto[0x4b] &= 0xfc;
    uint8_t v = proto[0x3f2];
    uint8_t roll = (uint8_t)SimRng_q_random(rng);
    if (v < 3) {
        if ((roll & 1) != 1) proto[0x4b] |= 1;
        static const uint8_t kGest[3] = {0x14, 0x3c, 0x78};
        static const uint8_t kSize[3] = {0x28, 0x64, 0xa0};
        if (inner) {
            inner[0x26] = kGest[v];
            inner[0x27] = kSize[v];
        }
    } else {
        proto[0x4b] |= (roll & 1) == 1 ? 2 : 3;
        if (v < 6 && inner) {
            static const uint8_t kGest[3] = {0x28, 0x64, 0xa0};
            static const uint8_t kSize[3] = {0x14, 0x3c, 0x78};
            inner[0x26] = kGest[v - 3];
            inner[0x27] = kSize[v - 3];
        }
    }
}

void genome_from_shoot_pict(uint8_t *proto) {
    if (!proto) return;
    proto[0x4a] &= 0xf1;
    uint8_t v = proto[0x3f0];
    if (v >= 2) {
        if (v < 4) {
            proto[0x4a] |= 8;
            v = (uint8_t)(v - 2);
        } else if (v < 6) {
            proto[0x4a] |= 0xc;
            v = (uint8_t)(v - 4);
        } else {
            proto[0x4a] |= 4;
            v = (uint8_t)(v - 6);
        }
    }
    if (v == 1) proto[0x4a] |= 2;
}

void genome_from_stem_pict(uint8_t *proto, SimRng *rng) {
    if (!proto || !rng) return;
    proto[0x4b] &= 0xc0;
    proto[0x4a] &= 0xfe;
    uint8_t saved = proto[0x4a];
    int v = proto[0x3f1];
    uint8_t height;
    /* Group thresholds 6/12 from the subtract constants in
     * the decompilation [hypothesis: string-pointer
     * arithmetic obscures the comparisons]. */
    if (v >= 12) {
        if (saved & 0x30) {
            proto[0x4a] &= 0xcf;
            proto[0x4a] |= 0x30;
        }
        v -= 12;
        height = (uint8_t)(((uint8_t)SimRng_q_random(rng) & 0x7f) +
                           0x80);
    } else if (v >= 6) {
        if (saved & 0x30) {
            proto[0x4a] &= 0xcf;
            proto[0x4a] |= 0x20;
        }
        v -= 6;
        height = (uint8_t)(((uint8_t)SimRng_q_random(rng) & 0x1f) +
                           0x40);
    } else {
        if (saved & 0x30) {
            proto[0x4a] &= 0xcf;
            proto[0x4a] |= 0x10;
        }
        height = (uint8_t)SimRng_q_random(rng) & 0x1f;
    }
    proto[0x47] = height;
    if (v < 3)
        proto[0x4a] |= 1;
    else
        v -= 3;
    uint8_t water;
    if (v == 0) {
        proto[0x4b] |=
            (uint8_t)(((uint8_t)SimRng_q_random(rng) >> 2) & 0xf);
        proto[0x44] =
            (uint8_t)(((uint8_t)SimRng_q_random(rng) & 0x7f) +
                      0x80);
        water = (uint8_t)(((uint8_t)SimRng_q_random(rng) & 0x7f) +
                          0x80);
    } else if (v == 1) {
        proto[0x4b] |= (uint8_t)(
            (((uint8_t)SimRng_q_random(rng) & 0x3c) + 0x40) >> 2);
        proto[0x44] =
            (uint8_t)(((uint8_t)SimRng_q_random(rng) & 0x3f) +
                      0x40);
        water = (uint8_t)(((uint8_t)SimRng_q_random(rng) & 0x3f) +
                          0x40);
    } else if (v == 2) {
        proto[0x4b] |= (uint8_t)(
            ((((uint8_t)SimRng_q_random(rng) & 0x3c) + 0xa0) >> 2) &
            0x3f);
        proto[0x44] = (uint8_t)SimRng_q_random(rng) & 0x1f;
        water = (uint8_t)SimRng_q_random(rng) & 0x1f;
    } else {
        return;
    }
    proto[0x45] = water;
}

void genome_from_root_pict(uint8_t *proto, SimRng *rng) {
    if (!proto || !rng) return;
    uint8_t stem = proto[0x3f1];
    proto[0x4c] &= 0xc0;
    proto[0x4a] &= 0xcf;
    int v = proto[0x3f2];
    if (v >= 4) {
        proto[0x4a] &= 0xcf;
        proto[0x4a] |= stem >= 12 ? 0x30 : stem >= 6 ? 0x20 : 0x10;
        v -= 4;
    }
    uint8_t bits;
    if (v < 2) {
        bits = (uint8_t)(
            (((uint8_t)SimRng_q_random(rng) & 0x60) + 0x80) >> 2);
    } else {
        v -= 2;
        bits = (uint8_t)(((uint8_t)SimRng_q_random(rng) >> 2) & 8);
    }
    proto[0x4c] |= bits;
    if (v == 0)
        bits = (uint8_t)(((uint8_t)SimRng_q_random(rng) >> 5) & 1);
    else
        bits = (uint8_t)(
            (((uint8_t)SimRng_q_random(rng) & 0x60) + 0x80) >> 5);
    proto[0x4c] |= bits;
}

bool genome_apply_picture(uint8_t *proto, uint8_t *inner,
                          bool is_animal, int part, uint8_t value,
                          SimRng *rng) {
    if (!proto || part < 0 || part > 2) return false;
    proto[0x3f0 + part] = value;
    if (is_animal) {
        if (part == 0)
            genome_from_head_pict(proto, inner);
        else if (part == 1)
            genome_from_body_pict(proto);
        else
            genome_from_tail_pict(proto, inner, rng);
    } else {
        if (part == 0)
            genome_from_shoot_pict(proto);
        else if (part == 1)
            genome_from_stem_pict(proto, rng);
        else
            genome_from_root_pict(proto, rng);
    }
    make_species_consistent(proto, is_animal ? inner : NULL);
    return true;
}

GenomeThresholds genome_thresholds_get(const uint8_t *proto) {
    GenomeThresholds t = {0, 0, 0};
    if (!proto) return t;
    t.radiation = proto[0x31];
    t.speciation = proto[0x3ed];
    t.ga = proto[0x3ec];
    return t;
}
void genome_thresholds_set(uint8_t *proto,
                           GenomeThresholds thresholds) {
    if (!proto) return;
    proto[0x31] = thresholds.radiation;
    proto[0x3ed] = thresholds.speciation;
    proto[0x3ec] = thresholds.ga;
}

/* ---- Species icons --------------------------------------------- */

int genome_icon_common_tile_id(bool is_animal, int index) {
    if (index < 0 || index >= 32) return -1;
    return is_animal ? (index + 0x40) * 4 : index * 4 + 0x302;
}

uint8_t genome_tile_common_color(const uint8_t *tile,
                                 uint8_t counts_out[16]) {
    uint8_t counts[16] = {0};
    if (tile) {
        for (int i = 0; i < GENOME_TILE_BYTES; ++i) {
            counts[tile[i] >> 4]++;
            counts[tile[i] & 0xf]++;
        }
    }
    counts[GENOME_TILE_TRANSPARENT] = 0;
    if (counts_out) memcpy(counts_out, counts, sizeof counts);
    /* Signed-byte argmax, as _gr_CountTileColors. */
    uint8_t best = 0;
    int8_t best_count = (int8_t)counts[0];
    for (int i = 1; i < 16; ++i) {
        if ((int8_t)counts[i] > best_count) {
            best_count = (int8_t)counts[i];
            best = (uint8_t)i;
        }
    }
    return best;
}

static const uint8_t *bank_tile(const uint8_t *bank,
                                int bank_tiles, int tile_id) {
    if (!bank || tile_id < 0 || tile_id >= bank_tiles)
        return NULL;
    return bank + (size_t)tile_id * GENOME_TILE_BYTES;
}
static uint8_t *bank_tile_mut(uint8_t *bank, int bank_tiles,
                              int tile_id) {
    if (!bank || tile_id < 0 || tile_id >= bank_tiles)
        return NULL;
    return bank + (size_t)tile_id * GENOME_TILE_BYTES;
}

uint8_t genome_icon_common_color(const uint8_t *bank,
                                 int bank_tiles, bool is_animal,
                                 int index) {
    const uint8_t *tile = bank_tile(
        bank, bank_tiles,
        genome_icon_common_tile_id(is_animal, index));
    return tile ? genome_tile_common_color(tile, NULL) : 0;
}

uint8_t genome_store_icon_common_color(const uint8_t *bank,
                                       int bank_tiles,
                                       bool is_animal, int index,
                                       uint8_t *proto) {
    uint8_t colour =
        genome_icon_common_color(bank, bank_tiles, is_animal,
                                 index);
    if (proto) {
        proto[0x3ea] = colour;
        proto[0x3eb] = (uint8_t)((colour << 4) ^ (colour & 0xf));
    }
    return colour;
}

void genome_flip_tile(uint8_t tile[GENOME_TILE_BYTES]) {
    if (!tile) return;
    for (int row = 0; row < 16; ++row) {
        uint8_t *r = tile + row * 8;
        uint8_t tmp[8];
        for (int i = 0; i < 8; ++i)
            tmp[i] = (uint8_t)((r[7 - i] << 4) | (r[7 - i] >> 4));
        memcpy(r, tmp, sizeof tmp);
    }
}

bool genome_flip_icon_global(uint8_t *bank, int bank_tiles,
                             int base_tile, int part) {
    const uint8_t *src =
        bank_tile(bank, bank_tiles, base_tile + part);
    uint8_t *dst =
        bank_tile_mut(bank, bank_tiles, base_tile + part + 1);
    if (!src || !dst) return false;
    uint8_t tmp[GENOME_TILE_BYTES];
    memcpy(tmp, src, sizeof tmp);
    genome_flip_tile(tmp);
    memcpy(dst, tmp, sizeof tmp);
    return true;
}

void genome_change_tile_color(uint8_t tile[GENOME_TILE_BYTES],
                              uint8_t old_color,
                              uint8_t new_color) {
    /* BUG-PRESERVED: new_color is never read by the original
     * (5:0xb1e2); matching nibbles are rewritten with
     * old_color itself. */
    (void)new_color;
    if (!tile) return;
    /* 5:0xb1e7 compares nibble to full word: old_color>15
     * matches nothing (no mask). */
    for (int i = 0; i < GENOME_TILE_BYTES; ++i) {
        if ((tile[i] & 0xf) == old_color)
            tile[i] = (uint8_t)((tile[i] & 0xf0) | old_color);
        if ((tile[i] >> 4) == old_color)
            tile[i] =
                (uint8_t)((tile[i] & 0x0f) | (old_color << 4));
    }
}

void genome_change_tile_color_fixed(uint8_t tile[GENOME_TILE_BYTES],
                                    uint8_t old_color,
                                    uint8_t new_color) {
    if (!tile) return;
    old_color &= 0xf;
    new_color &= 0xf;
    for (int i = 0; i < GENOME_TILE_BYTES; ++i) {
        if ((tile[i] & 0xf) == old_color)
            tile[i] = (uint8_t)((tile[i] & 0xf0) | new_color);
        if ((tile[i] >> 4) == old_color)
            tile[i] =
                (uint8_t)((tile[i] & 0x0f) | (new_color << 4));
    }
}

uint8_t genome_modify_icons(uint8_t *bank, int bank_tiles,
                            bool is_animal, uint8_t *proto,
                            bool fix_recolour, SimRng *rng) {
    if (!proto || !rng) return 0;
    int index = proto[1000];
    uint8_t common =
        bank ? genome_icon_common_color(bank, bank_tiles,
                                        is_animal, index)
             : proto[0x3ea];
    uint8_t colour;
    do {
        colour = (uint8_t)SimRng_q_random(rng) & 0xf;
    } while (colour == 0 || colour == common);
    if (bank) {
        int base = is_animal ? (index + 0x40) * 4
                             : (index + 0xc0) * 4;
        for (int part = 0; part < 4; ++part) {
            uint8_t *tile =
                bank_tile_mut(bank, bank_tiles, base + part);
            if (!tile) continue;
            if (fix_recolour)
                genome_change_tile_color_fixed(tile, common,
                                               colour);
            else
                genome_change_tile_color(tile, common, colour);
        }
        genome_store_icon_common_color(bank, bank_tiles,
                                       is_animal, index, proto);
    } else if (fix_recolour) {
        /* No bank to recolour; intended semantics would make
         * the picked colour the common colour. */
        proto[0x3ea] = colour;
        proto[0x3eb] =
            (uint8_t)((colour << 4) ^ (colour & 0xf));
    }
    /* Faithful without a bank: common colour unchanged, so
     * proto+0x3ea/0x3eb keep their values. */
    return colour;
}

uint8_t genome_choose_unique_icon(bool is_animal,
                                  uint8_t *const *protos,
                                  int limit, SimRng *rng) {
    uint8_t mask = is_animal ? 0x3f : 0x1f;
    if (!rng) return 0;
    for (int tries = 0; tries < 32; ++tries) {
        uint8_t icon = (uint8_t)SimRng_q_random(rng) & mask;
        bool unique = true;
        for (int i = 0; protos && i < limit; ++i) {
            if (protos[i] && protos[i][0x3f3] == icon) {
                unique = false;
                break;
            }
        }
        if (unique) return icon;
    }
    return (uint8_t)SimRng_q_random(rng) & mask;
}

bool genome_install_library_icon(uint8_t *bank, int bank_tiles,
                                 bool is_animal, int index,
                                 uint8_t *proto) {
    if (!bank || !proto || index < 0 || index >= 32)
        return false;
    uint8_t icon = proto[0x3f3];
    if (is_animal) {
        int src = (icon + 0xc0) * 2; /* tiles 384..511 */
        int dst = (index + 0x40) * 4;
        const uint8_t *s0 = bank_tile(bank, bank_tiles, src);
        const uint8_t *s1 = bank_tile(bank, bank_tiles, src + 1);
        uint8_t *d0 = bank_tile_mut(bank, bank_tiles, dst);
        uint8_t *d2 = bank_tile_mut(bank, bank_tiles, dst + 2);
        if (!s0 || !s1 || !d0 || !d2) return false;
        uint8_t tmp0[GENOME_TILE_BYTES], tmp1[GENOME_TILE_BYTES];
        memcpy(tmp0, s0, sizeof tmp0);
        memcpy(tmp1, s1, sizeof tmp1);
        memcpy(d0, tmp0, sizeof tmp0);
        memcpy(d2, tmp1, sizeof tmp1);
        genome_flip_icon_global(bank, bank_tiles, dst, 0);
        genome_flip_icon_global(bank, bank_tiles, dst, 2);
    } else {
        int src = (icon + 0xe0) * 4; /* tiles 896..1023 */
        int dst = (index + 0xc0) * 4;
        uint8_t tmp[4][GENOME_TILE_BYTES];
        for (int part = 0; part < 4; ++part) {
            const uint8_t *s =
                bank_tile(bank, bank_tiles, src + part);
            if (!s || !bank_tile_mut(bank, bank_tiles,
                                     dst + part))
                return false;
            memcpy(tmp[part], s, GENOME_TILE_BYTES);
        }
        for (int part = 0; part < 4; ++part)
            memcpy(bank_tile_mut(bank, bank_tiles, dst + part),
                   tmp[part], GENOME_TILE_BYTES);
    }
    genome_store_icon_common_color(bank, bank_tiles, is_animal,
                                   index, proto);
    return true;
}
