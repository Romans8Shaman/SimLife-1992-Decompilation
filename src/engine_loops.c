// Engine animal/plant loop lifting; see engine_loops.h and
// notes/engine_loops.md for evidence, fidelity notes and the
// pseudocode-only bodies.
#include "engine_loops.h"
#include "sound_main.h" /* session 13 sound adapter + song ids */

#include <limits.h>
#include <string.h>

/* engine_loop_sound_adapter is defined in sound_main.c: this
 * file is in simlife_core, which must not depend on the
 * win16_shim sound layer (library layering).  Only the enum
 * constants from sound_main.h are used here. */

/* Session 15 perf: cache prefetch hint (no semantics; the
 * address is never dereferenced, so a wrong guess is harmless).
 * Guarded so MSVC/other compilers simply skip it. */
#if defined(__GNUC__) || defined(__clang__)
#define SL_PREFETCH(p) __builtin_prefetch(p)
#else
#define SL_PREFETCH(p) ((void)0)
#endif

/* AnimalGrowthIO callback adapters (ctx = member/inner record). */
static uint8_t height_gene_val_cb(void *ctx) {
    return (uint8_t)(get_height_gene_val((const uint8_t *)ctx));
}
static int16_t gest_size_pct_gene_val_cb(void *ctx) {
    return get_gest_size_pct_gene_val((const uint8_t *)ctx);
}
typedef struct ComputeWeightCtx {
    uint8_t *member;
    uint8_t *inner;
} ComputeWeightCtx;
static int16_t compute_weight_cb(void *ctx) {
    ComputeWeightCtx *c = (ComputeWeightCtx *)ctx;
    return (int16_t)(compute_weight(c->member, c->inner, 0, 0));
}



static uint16_t w16(uint32_t v) {
    return (uint16_t)(v);
}
// 32-bit logical shift right by a byte count, as the original's
// shift-pair loops do: counts >= 32 (or negative counts, which loop
// 256-n times as a signed byte) yield 0.
static uint32_t shr32_count(uint32_t v, int count) {
    if (count < 0 || count >= 32) return 0;
    return v >> count;
}
static uint32_t shl32_count(uint32_t v, int count) {
    if (count < 0 || count >= 32) return 0;
    return v << count;
}
// Radiation byte increment shared by Age/Older/Health: only when
// the long-percent roll succeeds and the byte is not 0xff.  The
// roll is consumed first (branch order verified in all three).
static void radiation_step(uint8_t *byte, uint32_t long_val,
                    SimRng *rng, uint8_t step ) {
    if (get_long_percent(rng, long_val) != 0 && *byte != 0xff)
        *byte = (uint8_t)(*byte + step);
}
static void kill(EngineLoopState *s, const EngineLoopHooks *h,
          uint8_t* species, uint8_t* member,
          int32_t cell) {
    if (h->kill_off_orgot.fn) h->kill_off_orgot.fn(h->kill_off_orgot.ctx, species, member, cell);
    s->sim_tick_alive = 0;
}
// Stage advance shared by AgeThePlant (->0x60) and PlantSeasonal
// (->0x40) and PlantMetabolism pseudocode: member[8] bit3 mirrors
// bit2, bits1-2 clear (Age/Metabolism only), plant-cell stage bits
// and the global stage byte set, cell_lo bit2 set, frame dirty.
static void set_plant_stage(EngineLoopState *s, const CellLayers *layers,
                     const EngineLoopHooks *h, int32_t cell,
                     uint8_t* plant, int32_t col,
                     int32_t row, uint8_t stage,
                     bool touch_member) {
    if (touch_member && plant) {
        if (plant[8] & 4) plant[8] |= 8;
        plant[8] &= 0xf9;
    }
    CellLayerView_set(&layers->plant_cell, 
        cell, (uint8_t)(
                  (CellLayerView_get(&layers->plant_cell, cell) & 0x9f) | stage));
    s->sim_tick_plant_stage = stage;
    CellLayerView_or_bits(&layers->cell_lo, cell, 4);
    if (h->frame_dirty.fn) h->frame_dirty.fn(h->frame_dirty.ctx, col, row);
}


int16_t get_long_percent(SimRng *rng, uint32_t value) {
    uint32_t r = (uint16_t)(SimRng_random(rng));
    return value < r ? 0 : 1;
}
int16_t get_percent(SimRng *rng, uint16_t pct) {
    if (pct == 0) return 0;
    uint32_t r = (uint16_t)(SimRng_random(rng));
    return (r * 100u) / 0x7fffu <= pct ? 1 : 0;
}

void do_bone_stuff(EngineLoopState *s, int32_t cell,
                   int32_t col, int32_t row,
                   const CellLayers *layers, SimRng *rng,
                   const EngineLoopHooks *hooks) {
    // Odds are a byte-width accumulator in the original (10/0x28
    // plus 0x14/0x28); comparisons against climate bytes are signed
    // byte compares (climate is clamped 0..7 by the caller).
    uint16_t odds =
        (s->sim_tick_cell_temp < 3 || s->sim_tick_cell_temp > 5) ? 10
                                                               : 0x28;
    if (s->sim_tick_cell_moist < 6) {
        if (s->sim_tick_cell_moist > 2) odds += 0x14;
    } else {
        odds += 0x28;
    }
    uint16_t roll = (uint16_t)(SimRng_random(rng));
    bool water = (CellLayerView_get(&layers->cell_lo, cell) & 0x40) != 0;
    if (!((roll & 0x7f) < odds || water)) return;
    CellLayerView_and_bits(&layers->pres, cell, 0xf8);
    CellLayerView_or_bits(&layers->cell_lo, cell, 4);
    if (hooks->frame_dirty.fn) hooks->frame_dirty.fn(hooks->frame_dirty.ctx, col, row);
    uint16_t roll2 = (uint16_t)(SimRng_random(rng));
    if ((roll2 & 0x7f) < 0x20 && s->erosion_factor != 0) {
        // Target: even cell of row|1 (the pair below an even row,
        // own pair for an odd row), 32-bit cell arithmetic.
        int32_t target = (int32_t)(
            shl32_count((uint32_t)(row | 1),
                        s->cols_exp) +
            (uint32_t)(col & ~1));
        uint8_t moist =
            (uint8_t)(CellLayerView_get(&layers->cell_lo, target) & 0x38);
        if (moist < 0x38) {
            CellLayerView_set(&layers->cell_lo, 
                target,
                (uint8_t)(
                    (CellLayerView_get(&layers->cell_lo, target) & 0xc7) | (moist + 8)));
        }
    }
}

void age_the_plant(EngineLoopState *s, int32_t col,
                   int32_t row, int32_t cell,
                   uint8_t* plant, uint8_t* species,
                   const CellLayers *layers, SimRng *rng,
                   const EngineLoopHooks *hooks) {
    uint8_t season_bits =
        (uint8_t)(plant[0x24] & 0xc0);
    if (season_bits == (uint8_t)(s->the_season)) {
        uint8_t age = plant[0x16];
        if (plant[0x21] < age && plant[0x21] != 0xff) {
            if (s->sim_tick_plant_stage != 0 && hooks->death_in_species.fn)
                hooks->death_in_species.fn(hooks->death_in_species.ctx, species, 3);
            kill(s, hooks, species, plant, cell);
            return;
        }
        if (age < 0xff) {
            // Word store: low byte age+1, high byte preserved.
            plant[0x16] = (uint8_t)(age + 1);
        }
        radiation_step(&plant[9],
                       (uint32_t)(s->bg_plant_rad_long_val), rng, 1);
    }
    if (s->sim_tick_plant_stage == 0x40 &&
        season_bits ==
            (uint8_t)(s->the_season - 0x40) &&
        (s->the_season == 0 || s->the_season == 0x40 ||
         s->the_season == 0x80 || s->the_season == 0xc0)) {
        set_plant_stage(s, layers, hooks, cell, plant, col, row, 0x60,
                        true);
    }
}

void plant_seasonal(EngineLoopState *s, int32_t cell,
                    uint8_t* plant, uint8_t* species,
                    int32_t col, int32_t row,
                    const CellLayers *layers,
                    const EngineLoopHooks *hooks) {
    int16_t season = s->the_season;
    if (season != 0 && season != 0x40 && season != 0x80 &&
        season != 0xc0)
        return;
    uint8_t bits = (uint8_t)(plant[0x24] & 0xc0);
    uint8_t stage = s->sim_tick_plant_stage;
    if (stage == 0 || stage == 0x20) {
        if (bits == (uint8_t)(season) &&
            hooks->sprout_plant.fn)
            hooks->sprout_plant.fn(hooks->sprout_plant.ctx, cell, plant, species, col, row,
                               (uint16_t)(season));
    } else if (stage == 0x40) {
        if (bits == (uint8_t)(season + 0x40) &&
            hooks->drop_leaves.fn)
            hooks->drop_leaves.fn(hooks->drop_leaves.ctx, cell, plant, col, row, species);
    } else if (stage == 0x60) {
        if (bits == (uint8_t)(season + 0x40)) {
            if (hooks->drop_leaves.fn)
                hooks->drop_leaves.fn(hooks->drop_leaves.ctx, cell, plant, col, row, species);
        } else if (bits ==
                   (uint8_t)(season - 0x40)) {
            set_plant_stage(s, layers, hooks, cell, plant, col, row,
                            0x40, false);
        }
    }
    // Other stage values: original returns silently.
}

void make_animal_older(EngineLoopState *s, int32_t cell,
                       uint8_t* member, uint8_t* species,
                       const CellLayers *layers, SimRng *rng,
                       const EngineLoopHooks *hooks) {
    MemberView m;
    MemberView_init(&m);
    m.p = member;
    bool water = (CellLayerView_get(&layers->cell_lo, cell) & 0x40) != 0;
    bool habitat_death = false;
    if (!water) {
        habitat_death = (member[0x24] & 0x0f) == 4;
    } else if ((member[0x24] & 0x0c) == 0 &&
               ((member[0x24] & 2) == 0 ||
                (CellLayerView_get(&layers->plant_cell, cell) & 0x80) == 0)) {
        habitat_death = true;
    }
    if (habitat_death) {
        if (hooks->death_in_species.fn)
            hooks->death_in_species.fn(hooks->death_in_species.ctx, species, 5);
        kill(s, hooks, species, member, cell);
        return;
    }
    uint16_t age = w16(MemberView_age(&m) + 1u);
    MemberView_set_age(&m, age);
    if (age == w16((uint32_t)(
                   s->sim_daily_fertile_age)) &&
        (s->sim_daily_fertile_age >> 16) == 0) {
        if (hooks->compute_gest_grow_energy.fn)
            hooks->compute_gest_grow_energy.fn(hooks->compute_gest_grow_energy.ctx, 
                member, s->sim_tick_animal_ptr,
                s->sim_daily_fertile_age);
        member[8] = (uint8_t)((member[8] & 0xf3) | 4);
        CellLayerView_and_bits(&layers->animal_cell, cell, 0xbf);
    } else if (age == w16((uint32_t)(
                          s->sim_daily_max_age)) &&
               (s->sim_daily_max_age >> 16) == 0) {
        member[8] &= 0xf3;
        member[8] |= ((member[0x23] & 0x0c) == 0x0c) ? 0x0c : 8;
    }
    if (s->sim_tick_animal_stage == 8) {
        bool die = false;
        if ((member[0x23] & 0x0c) == 8) {
            // 0x0007fff6 / max_age, unsigned; max_age 0 faults in
            // the original, guarded to a certain death roll of 0
            // (get_long_percent(0) still consumes rand()).
            uint32_t v =
                s->sim_daily_max_age == 0
                    ? 0
                    : 0x0007fff6u /
                          (uint32_t)(
                              s->sim_daily_max_age);
            die = get_long_percent(rng, v) != 0;
        } else {
            // ((age - old_age) * 500) / max_age, 32-bit wrap
            // multiply, unsigned divide; low word is the percent.
            uint32_t num =
                ((uint32_t)(age) -
                 (uint32_t)(s->sim_daily_old_age)) *
                500u;
            uint16_t pct =
                s->sim_daily_max_age == 0
                    ? 0
                    : w16(num / (uint32_t)(
                                    s->sim_daily_max_age));
            die = get_percent(rng, pct) != 0;
        }
        if (die) {
            if (hooks->death_in_species.fn)
                hooks->death_in_species.fn(hooks->death_in_species.ctx, species, 3);
            kill(s, hooks, species, member, cell);
            // No return: radiation step below still runs (verified).
        }
    }
    radiation_step(&member[9], (uint32_t)(s->bg_rad_long_val), rng, 1);
}

void do_animal_gestation(EngineLoopState *s, uint8_t* member,
                         int32_t cell, int32_t x,
                         int32_t y, int16_t species_index,
                         SimRng *rng, const EngineLoopHooks *hooks) {
    InnerView inner;
    InnerView_init(&inner);
    inner.p = s->sim_tick_animal_ptr;
    if (s->sim_tick_animal_stage != 4 &&
        s->sim_tick_animal_stage != 0x0c) {
        if (inner.p) InnerView_set_gestation(&inner, 0);
        return;
    }
    if (!inner.p) return;  // original dereferences; guarded
    uint16_t gest_time = (uint16_t)(
        get_gestation_time_gene_val(inner.p));
    if (InnerView_gestation(&inner) < gest_time) {
        if (InnerView_gestation(&inner) == 0) {
            if (get_gender_gene_val(inner.p) == 2) {
                uint32_t v = shr32_count(0x0004ffffu,
                                              s->days_per_year_exp);
                // Short-circuit order verified: roll, counter,
                // gdata gate, species lookup.
                if (get_long_percent(rng, v) != 0) {
                    InnerView_set_gestation(&inner, 1);
                    if (s->gdata_790 != 0 && hooks->get_animal_species.fn) {
                        uint8_t* sp =
                            hooks->get_animal_species.fn(hooks->get_animal_species.ctx, species_index);
                        if (sp && hooks->dump_orgot_sex_data.fn)
                            hooks->dump_orgot_sex_data.fn(hooks->dump_orgot_sex_data.ctx, sp, member);
                    }
                }
            }
        } else if (s->life_span_exp <= 4) {
            InnerView_set_gestation(&inner, w16(InnerView_gestation(&inner) +
                                    (16u >> s->life_span_exp)));
        }
        return;
    }
    s->sim_tick_make_move = 0;
    int16_t children = get_num_children_gene_val(member);
    bool any_birth = false;
    for (int32_t i = 0; i < children; ++i) {
        if (hooks->try_birth.fn &&
            hooks->try_birth.fn(hooks->try_birth.ctx, member, cell, x, y, species_index) != 0)
            any_birth = true;
        if (s->last_birth_err != 0) return;  // counter un-reset
    }
    InnerView_set_gestation(&inner, 0);
    if (any_birth) {
        if (member == s->hilite_orgot)
            s->hilite_immediate_status |= 1;
        if (hooks->play_sound.fn) hooks->play_sound.fn(hooks->play_sound.ctx, LoopSound_kBirth);
    }
    if (get_gender_gene_val(inner.p) == 1 && hooks->forget_fathers.fn)
        hooks->forget_fathers.fn(hooks->forget_fathers.ctx, inner.p + 0x1a);
    int32_t birth_cell = (int32_t)(
        shl32_count((uint32_t)(y), s->cols_exp) +
        (uint32_t)(x));
    if (hooks->set_common_state.fn)
        hooks->set_common_state.fn(hooks->set_common_state.ctx, member, inner.p, birth_cell);
}

void compute_tick_health(EngineLoopState *s, uint8_t* member,
                         int32_t cell, SimRng *rng,
                         const EngineLoopHooks *hooks) {
    MemberView m;
    MemberView_init(&m);
    m.p = member;
    uint16_t before = MemberView_health(&m);
    uint16_t health = before;
    if (s->nabes_toxin != 0)
        health = w16(health + (uint16_t)(
                                  s->toxin_health_cost * -4));
    if ((member[8] & 0x0c) == 8)
        health = w16(health - (uint16_t)(
                                  s->old_age_health_cost));
    if (s->nabes_empty == 0)
        health = w16(health - (uint16_t)(
                                  s->crowding_health_cost));
    MemberView_set_health(&m, health);
    if (s->plague_or_std != 0 && (member[8] & 2) != 0) {
        health = w16(health - (uint16_t)(
                                  s->plague_health_cost));
        MemberView_set_health(&m, health);
        uint8_t candidates = (uint8_t)(
            s->nabes_not_cliff_alt &
            (uint8_t)(~s->nabes_no_animal));
        if (s->std_in_progress == 0 && candidates != 0) {
            uint8_t dir = (uint8_t)(
                (uint16_t)(SimRng_q_random(rng)) & 7);
            // Direction offsets in table order NW,N,NE,E,SE,S,SW,W.
            const int32_t off[8] = {-s->cols_p1, -s->cols,
                                         -s->cols_m1, 1,
                                         s->cols_p1,  s->cols,
                                         s->cols_m1,  -1};
            for (;;) {
                uint8_t bit = (uint8_t)(
                    ~s->nabes_no_animal &
                    s->direction_bit_table[dir] &
                    s->nabes_not_cliff_alt);
                if (bit != 0) break;
                dir = (uint8_t)((dir + 1) & 7);
            }
            uint8_t* found = hooks->find_animal_at_cell.fn
                                      ? hooks->find_animal_at_cell.fn(hooks->find_animal_at_cell.ctx, 
                                            cell + off[dir])
                                      : NULL;
            uint16_t roll =
                (uint16_t)(SimRng_random(rng));
            if ((roll & 0x7f) < 10 && found &&
                (found[8] & 2) == 0) {
                found[8] |= 2;
                if (hooks->play_sound.fn)
                    hooks->play_sound.fn(hooks->play_sound.ctx, LoopSound_kPlagueSpread);
            }
        }
    }
    // Unsigned underflow clamp: health only ever decreases here.
    if (before < MemberView_health(&m)) MemberView_set_health(&m, 0);
    if (s->nabes_mutagen != 0) {
        int count = 18 - s->ticks_per_day_exp - s->life_span_exp;
        radiation_step(&member[9], shl32_count(1u, count), rng, 1);
    }
}

uint32_t compute_weight(uint8_t* member,
                             uint8_t* inner, int16_t mode,
                             uint8_t stage_arg) {
    MemberView m;
    MemberView_init(&m);
    m.p = member;
    uint32_t gest_size_pct = 0, num_children = 0, gest_time = 0;
    InnerView iv;
    InnerView_init(&iv);
    iv.p = inner;
    uint32_t inner_2a = 0;
    if (inner) {
        gest_size_pct = (uint16_t)(
            get_gest_size_pct_gene_val(inner));
        num_children = (uint16_t)(
            get_num_children_gene_val(member));
        gest_time = (uint16_t)(
            get_gestation_time_gene_val(inner));
        inner_2a = inner[0x2a];
    }
    uint32_t base;
    if (mode != 0) {
        base = (uint32_t)(member[0x1c]) +
               member[0x1d] + member[0x1e];
    } else {
        base = ((uint32_t)(MemberView_word_at(&m, 0x0a)) +
                MemberView_word_at(&m, 0x0c) + MemberView_word_at(&m, 0x10)) >>
               8;
    }
    uint32_t adjusted = base;
    if (inner) {
        uint32_t factor = 0;  // popcount(member[0x24] & 0xf)
        for (int i = 0; i < 4; ++i)
            if (member[0x24] & (1u << i)) ++factor;
        adjusted += ((factor * base) >> 3) +
                    ((inner_2a * base) >> 9);
    }
    if (mode != 0) {
        uint32_t height = (uint8_t)(
            get_height_gene_val(member));
        uint32_t result = (height * adjusted) >> 8;
        if (inner) {
            uint8_t gender = inner[0x28] & 3;
            if (gender == 1 || gender == 2) {
                uint32_t gest = ((result * num_children) *
                                      gest_size_pct) >>
                                     8;
                InnerView_set_word(&iv, 0x12, w16(gest));
                result += w16(gest);
            } else {
                InnerView_set_word(&iv, 0x12, 0);
            }
        } else {
            result += result >> 3;
        }
        if (result == 0) result = 1;
        return result;
    }
    uint32_t scaled =
        ((uint32_t)(member[0x15]) * adjusted) >> 8;
    uint32_t gest = MemberView_word_at(&m, 0x12);
    if (inner && (inner[0x28] & 3) != 0) {
        // Original tests bits 0 and 1 separately (gender 3 passes
        // here but not in the pregnancy term below).
        gest_size_pct = InnerView_word_at(&iv, 0x12);
        gest -= gest_size_pct;
    }
    uint32_t height = (uint8_t)(
        get_height_gene_val(member));
    if (height == 0) height = 1;  // _ChangeLongZeroToOne 5:0x046a
    uint32_t term =
        (((uint32_t)(member[0x15]) * gest) / height) >>
        1;
    uint32_t result = (scaled >> 1) + term;
    if (inner) {
        uint8_t gender = inner[0x28] & 3;
        if ((gender == 1 || gender == 2) && gest_time != 0) {
            result += ((uint32_t)(
                           InnerView_word_at(&iv, 0x04)) *
                       gest_size_pct) /
                      gest_time;
        }
    } else if (stage_arg == 0x20) {
        result -= result >> 2;
    } else if (stage_arg == 0x40) {
        result += result >> 3;
    }
    return result;
}

static void get_animal_neighborhood_slow(EngineLoopState *s, int32_t cell,
                             int32_t x, int32_t y,
                             int16_t species_index,
                             const CellLayers *layers) {
    s->nabes_empty = 0xff;
    s->nabes_no_animal = 0xff;
    s->nabes_water = s->nabes_edge = s->nabes_land = s->nabes_food = 0;
    s->nabes_my_species = s->nabes_other_species = 0;
    s->nabes_other_trail = s->nabes_my_trail = 0;
    s->nabes_plant = s->nabes_seed = s->nabes_rock = 0;
    s->nabes_mutagen = s->nabes_toxin = s->nabes_same_alt = 0;
    s->nabes_lower_alt = s->nabes_higher_alt = s->nabes_cliff_alt = 0;
    s->nabes_fire = 0;
    if (x == 0) s->nabes_edge = 0xc1;
    if (y == 0) s->nabes_edge |= 7;
    if (x == s->cols_m1) s->nabes_edge |= 0x1c;
    if (y == s->rows_m1) s->nabes_edge |= 0x70;
    s->nabes_empty = (uint8_t)(~s->nabes_edge);
    uint8_t centre_alt =
        (uint8_t)(CellLayerView_get(&layers->pres, cell) & 0x78);
    const int32_t off[8] = {-s->cols_p1, -s->cols, -s->cols_m1, 1,
                                 s->cols_p1,  s->cols,  s->cols_m1,  -1};
    for (int d = 0; d < 8; ++d) {
        uint8_t bit = (uint8_t)(1u << d);
        if (s->nabes_edge & bit) {
            // Off-map directions count as empty (XOR sets the bit
            // that ~edge cleared).
            s->nabes_empty ^= bit;
            continue;
        }
        int32_t n = cell + off[d];
        if (CellLayerView_get(&layers->cell_lo, n) & 0x40)
            s->nabes_water |= bit;
        else
            s->nabes_land |= bit;
        uint8_t presence =
            (uint8_t)(CellLayerView_get(&layers->pres, n) & 7);
        if (presence != 0) {
            s->nabes_empty ^= bit;
            switch (presence) {
                case 1: s->nabes_rock |= bit; break;
                case 2: s->nabes_food |= bit; break;
                case 3: s->nabes_mutagen |= bit; break;
                case 4: s->nabes_toxin |= bit; break;
                case 6: s->nabes_fire |= bit; break;
                default: break;  // 5 bones / 7: empty-toggle only
            }
        }
        uint8_t animal = CellLayerView_get(&layers->animal_cell, n);
        if (animal & 0x80) {
            if ((animal & 0x1f) ==
                (uint8_t)(species_index))
                s->nabes_my_species |= bit;
            else
                s->nabes_other_species |= bit;
            s->nabes_empty ^= bit;
            s->nabes_no_animal ^= bit;
        }
        uint8_t plant = CellLayerView_get(&layers->plant_cell, n);
        if (plant & 0x80) {
            if ((plant & 0x60) == 0)
                s->nabes_seed |= bit;
            else
                s->nabes_plant |= bit;
        }
        int16_t alt_diff = (int16_t)(
            (CellLayerView_get(&layers->pres, n) & 0x78) - centre_alt);
        if (alt_diff == 0)
            s->nabes_same_alt |= bit;
        else if (alt_diff == -8)
            s->nabes_lower_alt |= bit;
        else if (alt_diff == 8)
            s->nabes_higher_alt |= bit;
        else
            s->nabes_cliff_alt |= bit;
        uint8_t trail = CellLayerView_get(&layers->trail, n);
        if (trail & 0x20) {
            if ((trail & 0x1f) ==
                (uint8_t)(species_index)) {
                if ((trail & 0x40) != s->sim_tick_my_trail_type)
                    s->nabes_my_trail |= bit;
            } else {
                s->nabes_other_trail |= bit;
            }
        }
    }
    s->nabes_not_cliff_alt =
        (uint8_t)(~s->nabes_cliff_alt);
}

/* Session 11 perf: interior fast path for _GetAnimalNeighborhood.
 * Semantically identical to the slow path below (which is the
 * original transcription, kept for edge cells and any geometry
 * where a neighbour could fall outside a layer): when the cell is
 * not on an edge, cols_m1/cols_p1 are the usual cols-1/cols+1, and
 * every neighbour index is inside all five layers, the per-read
 * bounds checks in CellLayerView_get can never trigger, pres needs
 * reading only once per neighbour (presence + altitude), and the
 * nabes_* masks can accumulate in locals instead of through the
 * state struct.  No RNG, no writes to layers, same mask bits. */
void get_animal_neighborhood(EngineLoopState *s, int32_t cell,
                             int32_t x, int32_t y,
                             int16_t species_index,
                             const CellLayers *layers) {
    int32_t cols = s->cols;
    if (x == 0 || y == 0 || x == s->cols_m1 || y == s->rows_m1 ||
        cols < 1 || s->cols_m1 != cols - 1 ||
        s->cols_p1 != cols + 1 || cell < cols + 1) {
        get_animal_neighborhood_slow(s, cell, x, y, species_index,
                                     layers);
        return;
    }
    size_t hi = (size_t)(cell + cols + 1);
    if (hi >= layers->pres.n || hi >= layers->cell_lo.n ||
        hi >= layers->plant_cell.n || hi >= layers->animal_cell.n ||
        hi >= layers->trail.n || !layers->pres.p ||
        !layers->cell_lo.p || !layers->plant_cell.p ||
        !layers->animal_cell.p || !layers->trail.p) {
        get_animal_neighborhood_slow(s, cell, x, y, species_index,
                                     layers);
        return;
    }
    const uint8_t *pres = layers->pres.p;
    const uint8_t *cell_lo = layers->cell_lo.p;
    const uint8_t *plant_cell = layers->plant_cell.p;
    const uint8_t *animal_cell = layers->animal_cell.p;
    const uint8_t *trail = layers->trail.p;
    uint8_t centre_alt = (uint8_t)(pres[cell] & 0x78);
    uint8_t sp = (uint8_t)(species_index);
    uint8_t my_trail_type = s->sim_tick_my_trail_type;
    /* Session 15 perf: the 19 nabes_* byte masks are accumulated
     * packed into byte lanes of three uint64_t (lane k = mask <<
     * 8k) instead of 19 uint8_t locals (which the
     * compiler kept as stack byte RMWs).  Lane map:
     *   u0: empty, no_animal, food, rock, mutagen, toxin, fire,
     *       dummy (presence 0/5/7 lands here and is discarded)
     *   u1: water, land, my_species, other_species, plant, seed,
     *       my_trail, other_trail
     *   u2: same_alt, lower_alt, higher_alt, cliff_alt
     * Every lane bit is set/toggled under exactly the conditions
     * of the slow path; empty/no_animal keep their XOR-toggle
     * semantics (presence and animal each toggle empty, animal
     * toggles no_animal).  No RNG, no layer writes. */
    static const uint8_t kPresShift[8] = {56, 24, 16, 32,
                                          40, 56, 48, 56};
    uint64_t u0 = 0xff | (0xffull << 8);
    uint64_t u1 = 0, u2 = 0;
    const int32_t off[8] = {-cols - 1, -cols, -cols + 1, 1,
                            cols + 1,  cols,  cols - 1, -1};
    for (int d = 0; d < 8; ++d) {
        uint64_t bit = 1ull << d;
        int32_t n = cell + off[d];
        u1 |= (cell_lo[n] & 0x40) ? bit : (bit << 8);
        uint8_t pres_b = pres[n];
        uint8_t presence = (uint8_t)(pres_b & 7);
        if (presence != 0) {
            u0 ^= bit;
            u0 |= bit << kPresShift[presence];
        }
        uint8_t animal = animal_cell[n];
        if (animal & 0x80) {
            u0 ^= bit | (bit << 8);
            u1 |= ((animal & 0x1f) == sp) ? (bit << 16)
                                          : (bit << 24);
        }
        uint8_t plant = plant_cell[n];
        if (plant & 0x80)
            u1 |= (plant & 0x60) ? (bit << 32) : (bit << 40);
        int alt_diff = (int)(pres_b & 0x78) - (int)(centre_alt);
        if (alt_diff == 0)
            u2 |= bit;
        else if (alt_diff == -8)
            u2 |= bit << 8;
        else if (alt_diff == 8)
            u2 |= bit << 16;
        else
            u2 |= bit << 24;
        uint8_t tr = trail[n];
        if (tr & 0x20) {
            if ((tr & 0x1f) == sp) {
                if ((tr & 0x40) != my_trail_type)
                    u1 |= bit << 48;
            } else {
                u1 |= bit << 56;
            }
        }
    }
    s->nabes_empty = (uint8_t)(u0);
    s->nabes_no_animal = (uint8_t)(u0 >> 8);
    s->nabes_food = (uint8_t)(u0 >> 16);
    s->nabes_rock = (uint8_t)(u0 >> 24);
    s->nabes_mutagen = (uint8_t)(u0 >> 32);
    s->nabes_toxin = (uint8_t)(u0 >> 40);
    s->nabes_fire = (uint8_t)(u0 >> 48);
    s->nabes_water = (uint8_t)(u1);
    s->nabes_land = (uint8_t)(u1 >> 8);
    s->nabes_my_species = (uint8_t)(u1 >> 16);
    s->nabes_other_species = (uint8_t)(u1 >> 24);
    s->nabes_plant = (uint8_t)(u1 >> 32);
    s->nabes_seed = (uint8_t)(u1 >> 40);
    s->nabes_my_trail = (uint8_t)(u1 >> 48);
    s->nabes_other_trail = (uint8_t)(u1 >> 56);
    s->nabes_same_alt = (uint8_t)(u2);
    s->nabes_lower_alt = (uint8_t)(u2 >> 8);
    s->nabes_higher_alt = (uint8_t)(u2 >> 16);
    s->nabes_cliff_alt = (uint8_t)(u2 >> 24);
    s->nabes_edge = 0;
    s->nabes_not_cliff_alt = (uint8_t)(~s->nabes_cliff_alt);
}

static inline void set_climate(EngineLoopState *s, const CellLayers *layers,
                 int32_t cell, int32_t row) {
    /* Session 11 perf: inline compute_cell_climate (engine.c)
     * when both climate bytes are in range; identical arithmetic
     * (signed-byte factor add, clamp 0..7), slow path otherwise.
     * Called once per animal/plant/bone per tick. */
    int32_t base = (row & 1) ? cell - s->cols : cell;
    const uint8_t *cell_lo = layers->cell_lo.p;
    /* (base|1) in range implies (base&~1) in range for base>=0,
     * so one bounds check covers both climate bytes. */
    if (cell_lo && base >= 0 &&
        (uint64_t)(base | 1) < layers->cell_lo.n) {
        int16_t temp_bits =
            (int16_t)((cell_lo[base | 1] & 0x38) >> 3);
        int16_t moist_bits =
            (int16_t)((cell_lo[base & ~1] & 0x38) >> 3);
        s->sim_tick_cell_temp = (uint8_t)(clamp_cell_climate(
            (int8_t)(temp_bits + (int8_t)(s->shifted_temp))));
        s->sim_tick_cell_moist = (uint8_t)(clamp_cell_climate(
            (int8_t)(moist_bits + (int8_t)(s->shifted_rain))));
        return;
    }
    CellClimate c = compute_cell_climate(
        layers->cell_lo.p, layers->cell_lo.n, cell, row, s->cols,
        s->shifted_temp, s->shifted_rain);
    s->sim_tick_cell_temp = (uint8_t)(c.temp);
    s->sim_tick_cell_moist = (uint8_t)(c.moist);
}

bool run_cell_loop(EngineLoopState *s, const CellLayers *layers,
                   uint8_t* const* plant_ptrs,
                   size_t plant_ptrs_size,
                   const SpeciesArray *leaf, SimRng *rng,
                   const EngineLoopHooks *hooks) {
    uint32_t t = (uint32_t)(s->time_of_day);
    // Zero stride spins forever in the original; guard to 1.
    const uint32_t stride = s->ticks_per_day ? s->ticks_per_day : 1;
    while (t < (uint32_t)(s->num_cells)) {
        ++s->stat_cells_visited;
        int32_t cell =
            (int32_t)(permute_cell_index(t));
        int32_t row = cell >> s->cols_exp;
        int32_t col = cell - (row << s->cols_exp);
        if ((CellLayerView_get(&layers->pres, cell) & 7) == 5) {
            ++s->stat_bone_calls;
            set_climate(s, layers, cell, row);
            do_bone_stuff(s, cell, col, row, layers, rng, hooks);
        }
        if (CellLayerView_get(&layers->plant_cell, cell) & 0x80) {
            uint8_t* plant =
                (cell >= 0 &&
                 (size_t)(cell) < plant_ptrs_size)
                    ? plant_ptrs[cell]
                    : NULL;
            // Gate: (plant[8] ^ gDay) & 3 == 0 (byte xor; the
            // session-3 note saying plant[4] is corrected here).
            if (plant &&
                (((plant[8] ^ (uint8_t)(s->day)) & 3) ==
                 0)) {
                int16_t index = (int16_t)(
                    CellLayerView_get(&layers->plant_cell, cell) & 0x1f);
                uint8_t* species = (*leaf)[index];
                s->sim_tick_plant_stage = (uint8_t)(
                    CellLayerView_get(&layers->plant_cell, cell) & 0x60);
                s->sim_tick_alive = 1;
                ++s->stat_plant_calls;
                if ((uint16_t)(s->day_of_season) < 4 &&
                    s->sim_tick_plant_stage != 0) {
                    age_the_plant(s, col, row, cell, plant, species,
                                  layers, rng, hooks);
                }
                if (s->sim_tick_alive != 0) {
                    set_climate(s, layers, cell, row);
                    s->sim_tick_gender =
                        (uint8_t)(plant[0x22] & 0xc0);
                    plant_seasonal(s, cell, plant, species, col, row,
                                   layers, hooks);
                    if (s->sim_tick_plant_stage & 0x40) {
                        ++s->stat_metabolism_calls;
                        if (hooks->plant_metabolism.fn)
                            hooks->plant_metabolism.fn(hooks->plant_metabolism.ctx, cell, plant,
                                                   species, col, row,
                                                   index);
                        if (s->last_birth_err != 0) return false;
                    }
                }
            }
        }
        if (cell >= 0 &&
            (size_t)(cell) < layers->trail.n &&
            (size_t)(cell) < layers->cell_lo.n) {
            if (trail_decay_step(&layers->trail.p[cell],
                                 &layers->cell_lo.p[cell],
                                 s->trail_redraw, rng))
                ++s->stat_trail_cleared;
        }
        if ((col & 1) && (row & 1)) {
            ++s->stat_krill_gate_draws;
            uint16_t roll =
                (uint16_t)(SimRng_random(rng));
            if ((roll & 0x7f) < s->sun_krill_odds) {
                if (sun_krill_step(layers->cell_lo.p, layers->cell_lo.n,
                                   cell, s->cols, s->year_temp,
                                   s->year_rain))
                    ++s->stat_krill_steps;
            }
        }
        if (s->music_on != 0 && (cell & 0x1ff) == 0 &&
            hooks->service_song.fn)
            hooks->service_song.fn(hooks->service_song.ctx);
        t += stride;  // zero-extended word, 32-bit wrap
    }
    return true;
}

bool run_animal_loop(EngineLoopState *s, const CellLayers *layers,
                     const SpeciesArray *zoo,
                     MemberListNode* const (*heads)[32],
                     bool daily, SimRng *rng,
                     const EngineLoopHooks *hooks) {
    int16_t index = (int16_t)(
        (uint16_t)(SimRng_q_random(rng)) & 31);
    s->last_animal_start_species = index;
    for (int visited = 0; visited < 32; ++visited) {
        uint8_t* species = (*zoo)[index];
        if (species && species_population(species) != 0) {
            uint32_t population = species_population(species);
            uint32_t processed = 0;
            MemberListNode* node = (*heads)[index];
            // Tick loop skips a null head; the daily loop
            // dereferences it in the original (guarded here).
            bool done = (node == NULL);
            while (!done) {
                if (hooks->service_song.fn) hooks->service_song.fn(hooks->service_song.ctx);
                uint16_t count =
                    (uint16_t)(node->count);
                uint8_t* member = node->members;
                for (uint32_t slot = 0; slot < count; ++slot) {
                    if (member && (member[8] & 1)) {
                        uint8_t* inner =
                            hooks->inner_of.fn ? hooks->inner_of.fn(hooks->inner_of.ctx, member)
                                           : NULL;
                        s->sim_tick_animal_ptr = inner;
                        if (inner) {
                            /* Prefetch the next slot's member and
                             * (guessed, stride-58 inner model) inner
                             * lines while this animal is processed;
                             * slots are contiguous 0x26-byte records
                             * in this loop.  Hints only. */
                            if (slot + 1 < count) {
                                SL_PREFETCH(member + 0x26);
                                SL_PREFETCH(inner + 58);
                            }
                            InnerView in;
                            InnerView_init(&in);
                            in.p = inner;
                            s->sim_tick_gender = InnerView_gender(&in);
                            s->sim_tick_make_move = 1;
                            int32_t x = InnerView_x(&in);
                            int32_t y = InnerView_y(&in);
                            int32_t cell =
                                (int32_t)(
                                    shl32_count(
                                        (uint32_t)(y),
                                        s->cols_exp) +
                                    (uint32_t)(x));
                            set_climate(s, layers, cell, y);
                            s->sim_tick_my_trail_type =
                                (uint8_t)(
                                    inner[0x2b] & 0x40);
                            get_animal_neighborhood(s, cell, x, y,
                                                    index, layers);
                            s->sim_tick_alive = 1;
                            s->sim_tick_animal_stage =
                                (uint8_t)(
                                    member[8] & 0x0c);
                            if (daily) {
                                get_animal_age_params(
                                    member, inner, s->life_span_exp,
                                    &s->sim_daily_max_age,
                                    &s->sim_daily_fertile_age,
                                    &s->sim_daily_old_age);
                                // Inlined _MakeAnimalLarger growth
                                // plus the weight store; the lifted
                                // helper does both (pure gene reads,
                                // no RNG, so call count is inert).
                                AnimalGrowthIO io;
                                AnimalGrowthIO_init(&io);
                                ComputeWeightCtx cw_ctx;
                                cw_ctx.member = member;
                                cw_ctx.inner = inner;
                                io.animal = member;
                                io.species = inner;
                                io.stage = s->sim_tick_animal_stage;
                                io.fertile_age =
                                    s->sim_daily_fertile_age;
                                io.height_gene_val.fn = height_gene_val_cb;
                                io.height_gene_val.ctx = member;
                                io.gest_size_pct_gene_val.fn =
                                    gest_size_pct_gene_val_cb;
                                io.gest_size_pct_gene_val.ctx = inner;
                                io.compute_weight.fn = compute_weight_cb;
                                io.compute_weight.ctx = &cw_ctx;
                                make_animal_larger(&io);
                                if (s->sim_tick_gender != 0) {
                                    do_animal_gestation(
                                        s, member, cell, x, y, index,
                                        rng, hooks);
                                }
                                if (s->last_birth_err != 0)
                                    return false;
                                make_animal_older(s, cell, member,
                                                  species, layers, rng,
                                                  hooks);
                                if (s->sim_tick_alive != 0) {
                                    compute_tick_health(s, member,
                                                        cell, rng,
                                                        hooks);
                                    s->sim_tick_move_gene_bits =
                                        (uint8_t)(
                                            member[0x24] & 0x0f);
                                    ++s->stat_energy_calls;
                                    if (hooks->tick_energy.fn)
                                        hooks->tick_energy.fn(hooks->tick_energy.ctx, 
                                            member, species, cell,
                                            index, x, y);
                                }
                            } else {
                                compute_tick_health(s, member, cell,
                                                    rng, hooks);
                                s->sim_tick_move_gene_bits =
                                    (uint8_t)(
                                        member[0x24] & 0x0f);
                                ++s->stat_energy_calls;
                                if (hooks->tick_energy.fn)
                                    hooks->tick_energy.fn(hooks->tick_energy.ctx, member, species,
                                                      cell, index, x,
                                                      y);
                            }
                        }
                        ++processed;  // alive slots only (verified)
                    }
                    if (processed == population) {
                        done = true;
                        break;
                    }
                    if (member) member += 0x26;
                }
                if (!done) {
                    if (node->next == NULL)
                        done = true;
                    else
                        node = node->next;
                }
            }
        }
        index = next_species_index(index);
    }
    return true;
}


// --- Session 5 lifts -------------------------------------------------

// 32-bit shift-pair loops in the original run exactly `count`
// times for a nonzero byte count (dec cl / jne), 0 times for 0.
// Session 11 perf: closed forms, identical for every count
// (shl: count>=32 shifts everything out -> 0; sar: count>=31
// leaves only the sign bit replicated).
static uint32_t shl32_loop(uint32_t v, uint8_t count) {
    return count >= 32 ? 0u : (uint32_t)(v << count);
}
static int32_t sar32_loop(int32_t v, uint8_t count) {
    if (count >= 31) return v < 0 ? -1 : 0;
    return v >> count;
}
static int32_t i32_at(const uint8_t* p, size_t off) {
    return (int32_t)(
        (uint32_t)(p[off]) |
        ((uint32_t)(p[off + 1]) << 8) |
        ((uint32_t)(p[off + 2]) << 16) |
        ((uint32_t)(p[off + 3]) << 24));
}
static void set_i32(uint8_t* p, size_t off, int32_t v) {
    uint32_t u = (uint32_t)(v);
    p[off] = (uint8_t)(u);
    p[off + 1] = (uint8_t)(u >> 8);
    p[off + 2] = (uint8_t)(u >> 16);
    p[off + 3] = (uint8_t)(u >> 24);
}
static uint16_t word_at(const uint8_t* p, size_t off) {
    return (uint16_t)(p[off] | (p[off + 1] << 8));
}
static void set_word_at(uint8_t* p, size_t off, uint16_t v) {
    p[off] = (uint8_t)(v);
    p[off + 1] = (uint8_t)(v >> 8);
}

static void call_death(uint8_t* species, int16_t cause,
                const EngineLoopHooks *hooks) {
    if (hooks->death_in_species.fn)
        hooks->death_in_species.fn(hooks->death_in_species.ctx, species, cause);
    else
        death_in_species(species, cause, 0);
}
static void call_kill(EngineLoopState *s, uint8_t* species,
               uint8_t* member, int32_t cell, bool is_plant,
               const CellLayers *layers, uint8_t** plant_ptrs,
               size_t plant_ptrs_size,
               const EngineLoopHooks *hooks) {
    if (hooks->kill_off_orgot.fn)
        hooks->kill_off_orgot.fn(hooks->kill_off_orgot.ctx, species, member, cell);
    else
        kill_off_orgot_with_cell_stuff(s, species, member, cell,
                                       is_plant, layers, plant_ptrs,
                                       plant_ptrs_size, hooks, true, true);
}

// DGROUP soil-depth tables (0x3f6..0x425, extracted from the file
// and verified against the sprout/drop-leaves index arithmetic):
// [habitat 0x10/0x20/0x30][lo/hi][soil depth 0..7].
static const uint8_t kSoilLo[3][8] = {
    {255, 0, 5, 10, 15, 20, 25, 30},
    {255, 255, 0, 6, 12, 18, 24, 30},
    {255, 255, 255, 0, 8, 16, 24, 32}};
static const uint8_t kSoilHi[3][8] = {
    {255, 5, 17, 26, 35, 44, 53, 63},
    {255, 255, 10, 20, 31, 41, 52, 63},
    {255, 255, 255, 13, 25, 37, 50, 63}};

// Soil depth byte: moisture bits of the even cell of the pair
// selected by row parity (even row: pair below, odd row: own).
static uint8_t soil_depth(const EngineLoopState *s,
                        const CellLayers *layers, int32_t cell,
                        int32_t row) {
    int32_t base = (row & 1) ? cell : cell + s->cols;
    return (uint8_t)(
        (CellLayerView_get(&layers->cell_lo, base & ~1) & 0x38) >> 3);
}
// Habitat/soil gate shared by sprout (inverted sense) and
// drop-leaves: true iff gene23 within [lo,hi] for the habitat
// class plant[0x22]&0x30.  Class 0 is handled by callers.
static bool soil_ok(uint8_t habitat, uint8_t depth,
             uint8_t gene23) {
    int idx = habitat == 0x10 ? 0 : habitat == 0x20 ? 1 : 2;
    return kSoilLo[idx][depth & 7] <= gene23 &&
           gene23 <= kSoilHi[idx][depth & 7];
}


void get_plant_neighborhood(EngineLoopState *s, int32_t cell,
                            int32_t col, int32_t row,
                            const CellLayers *layers) {
    s->nabes_mutagen = 0;
    s->nabes_toxin = 0;
    s->nabes_water = 0;
    s->nabes_land = 0;
    // Edge byte OR-accumulated, never zeroed here (verified).
    if (col == 0) s->nabes_edge |= 0xc1;
    if (row == 0) s->nabes_edge |= 7;
    if (col == s->cols_m1) s->nabes_edge |= 0x1c;
    if (row == s->rows_m1) s->nabes_edge |= 0x70;
    const int32_t off[8] = {-s->cols_p1, -s->cols, -s->cols_m1, 1,
                                 s->cols_p1,  s->cols,  s->cols_m1,  -1};
    for (int d = 0; d < 8; ++d) {
        uint8_t bit = (uint8_t)(1u << d);
        if (s->nabes_edge & bit) continue;
        int32_t n = cell + off[d];
        if (CellLayerView_get(&layers->cell_lo, n) & 0x40)
            s->nabes_water |= bit;
        else
            s->nabes_land |= bit;
        uint8_t presence =
            (uint8_t)(CellLayerView_get(&layers->pres, n) & 7);
        if (presence == 3)
            s->nabes_mutagen |= bit;
        else if (presence == 4)
            s->nabes_toxin |= bit;
    }
}

uint8_t plant_size_bucket(uint16_t index) {
    if (index == 0) return 0;
    if (index < 4) return 1;
    if (index < 16) return 2;
    return 3;  // >=64 clamps (original reads adjacent DGROUP data)
}

void death_in_species(uint8_t* species, int16_t cause,
                      int16_t extra) {
    if (!species) return;  // original dereferences; guarded
    int32_t category = word_at(species, 0x146);
    size_t off = (size_t)(
        0x4e + ((category * 6 + cause) * 4));
    if (off + 4 <= 1012) set_i32(species, off, (int32_t)((uint32_t)i32_at(species, off) + 1u));
    size_t census1 =
        (size_t)(0x37c + species[0x3e1] * 2);
    if (census1 + 2 <= 1012)
        set_word_at(species, census1,
                    w16(word_at(species, census1) + 1u));
    size_t census2 =
        (size_t)(0x250 + species[0x3e0] * 2);
    if (census2 + 2 <= 1012)
        set_word_at(species, census2,
                    w16(word_at(species, census2) + 1u));
    if (cause == 4) {
        size_t off4 =
            (size_t)(0xc6 + extra * 4);
        if (off4 + 4 <= 1012)
            set_i32(species, off4, (int32_t)((uint32_t)i32_at(species, off4) + 1u));
    }
}

void make_species_consistent(uint8_t* species,
                             const uint8_t* proto_inner) {
    if (!species) return;  // original dereferences; guarded
    if (proto_inner) {
        species[0x3ee] =
            (uint8_t)(proto_inner[0x28] & 0xfc);
        species[0x3ef] =
            (uint8_t)(species[0x4c] & 0xf);
        return;
    }
    uint8_t move = 0;
    switch (species[0x4a] & 0x30) {
        case 0x30: move = 1; break;
        case 0x00: move = 8; break;
        case 0x10: move = 4; break;
        case 0x20: move = 2; break;
        default: break;
    }
    switch (species[0x4a] & 0xc) {
        case 0xc: move = (uint8_t)(move | 0x10); break;
        case 0x0: move = (uint8_t)(move | 0x40); break;
        case 0x4: move = (uint8_t)(move | 0x80); break;
        case 0x8: move = (uint8_t)(move | 0x20); break;
        default: break;
    }
    species[0x3ef] = move;
}

void kill_off_orgot(EngineLoopState *s, uint8_t* species,
                    uint8_t* member, bool is_plant,
                    const EngineLoopHooks *hooks) {
    if (!member) {
        if (hooks->show_general_dialog.fn) hooks->show_general_dialog.fn(hooks->show_general_dialog.ctx);
        return;
    }
    if ((member[8] & 1) == 0) {
        if (hooks->show_general_dialog.fn) hooks->show_general_dialog.fn(hooks->show_general_dialog.ctx);
        return;
    }
    if (member == s->hilite_orgot) {
        if (s->smitten == 0) {
            /* _KillOffOrgot 3:0x8ce6: DIE (8) at volume 0x3f. */
            if (hooks->begin_song.fn)
                hooks->begin_song.fn(hooks->begin_song.ctx,
                                     SOUND_SONG_DIE,
                                     SOUND_SZ_VOLUME_EVENT);
            if (hooks->show_disaster_dialog.fn)
                hooks->show_disaster_dialog.fn(hooks->show_disaster_dialog.ctx);
        }
        if (hooks->unhilite_orgot.fn) hooks->unhilite_orgot.fn(hooks->unhilite_orgot.ctx);
    }
    if (is_plant) {
        s->plant_population -= 1;
        if (s->plant_population == 0 && hooks->record_history.fn)
            hooks->record_history.fn(hooks->record_history.ctx, 0xff, 0, 4);
    } else {
        s->animal_population -= 1;
        if (s->animal_population == 0 && hooks->record_history.fn)
            hooks->record_history.fn(hooks->record_history.ctx, 0xff, 0, 3);
    }
    if (species)
        set_i32(species, 4, i32_at(species, 4) - 1);
    s->world_population -= 1;
    member[8] = 0;
    if (hooks->forget_pollen.fn) hooks->forget_pollen.fn(hooks->forget_pollen.ctx, member);
    if (!is_plant) {
        if (hooks->forget_fathers.fn) {
            uint8_t* inner =
                hooks->inner_of.fn ? hooks->inner_of.fn(hooks->inner_of.ctx, member) : NULL;
            if (inner) hooks->forget_fathers.fn(hooks->forget_fathers.ctx, inner + 0x1a);
        }
        if (hooks->forget_animal_stuff.fn)
            hooks->forget_animal_stuff.fn(hooks->forget_animal_stuff.ctx, member);
    }
}

void kill_off_orgot_with_cell_stuff(
    EngineLoopState *s, uint8_t* species, uint8_t* member,
    int32_t cell, bool is_plant, const CellLayers *layers,
    uint8_t** plant_ptrs, size_t plant_ptrs_size,
    const EngineLoopHooks *hooks, bool make_bones, bool sound) {
    if (!member) return;
    bool seed = false;
    if (is_plant) {
        seed = (CellLayerView_get(&layers->plant_cell, cell) & 0x60) == 0;
        if (seed && species)
            set_i32(species, 8, i32_at(species, 8) - 1);
        CellLayerView_set(&layers->plant_cell, cell, 0);
        if (plant_ptrs && cell >= 0 &&
            (size_t)(cell) < plant_ptrs_size)
            plant_ptrs[cell] = NULL;
        s->sim_tick_plant_stage = 0;
        if ((CellLayerView_get(&layers->pres, cell) & 7) == 6)
            CellLayerView_and_bits(&layers->pres, cell, 0xf8);
    } else {
        CellLayerView_set(&layers->animal_cell, cell, 0);
        if (make_bones && (CellLayerView_get(&layers->pres, cell) & 7) == 0)
            CellLayerView_or_bits(&layers->pres, cell, 5);
        /* _KillOffOrgotWithCellStuff 3:0x8e75: kill SFX 10002
         * (was conflated into kPlagueSpread 10006 before s13). */
        if (sound && hooks->play_sound.fn)
            hooks->play_sound.fn(hooks->play_sound.ctx, LoopSound_kKill);
    }
    CellLayerView_or_bits(&layers->cell_lo, cell, 4);
    if (hooks->frame_dirty.fn) {
        /* cols_exp is internal (log2 cols) but guard the shift
         * width anyway: row<<cols_exp overflowed for cols_exp
         * >= 31 even though cell>>cols_exp was guarded. */
        int32_t row = (s->cols_exp < 31)
                          ? cell >> s->cols_exp : 0;
        int32_t col = (s->cols_exp < 31)
                          ? cell - (row << s->cols_exp) : cell;
        hooks->frame_dirty.fn(hooks->frame_dirty.ctx, col, row);
    }
    kill_off_orgot(s, species, member, is_plant, hooks);
    // Extinction path.
    if (species && s->show_extinction != 0) {
        uint8_t index = species[0x3e8];
        if (is_plant) {
            if (i32_at(species, 4) == i32_at(species, 8)) {
                if (i32_at(species, 8) == 0) {
                    if (hooks->record_history.fn)
                        hooks->record_history.fn(hooks->record_history.ctx, index, 1, 1);
                    /* 3:0x905d: ALLDIE/0x3f if plant pop 0, else
                     * DEATH/0x3e; scenario 5 excluded. */
                    if (s->selected_scenario != 5 && hooks->begin_song.fn)
                        hooks->begin_song.fn(
                            hooks->begin_song.ctx,
                            (int16_t)(s->plant_population == 0
                                          ? SOUND_SONG_ALLDIE
                                          : SOUND_SONG_DEATH),
                            (int16_t)(s->plant_population == 0
                                          ? SOUND_SZ_VOLUME_EVENT
                                          : SOUND_SZ_VOLUME_DEATH));
                } else if (!seed && hooks->record_history.fn) {
                    hooks->record_history.fn(hooks->record_history.ctx, index, 1, 2);
                }
            }
        } else if (i32_at(species, 4) == 0) {
            if (hooks->record_history.fn)
                hooks->record_history.fn(hooks->record_history.ctx, index, 0, 1);
            /* 3:0x90d5: ALLDIE/0x3f if animal pop 0, else
             * DEATH/0x3e; scenario 5 excluded. */
            if (s->selected_scenario != 5 && hooks->begin_song.fn)
                hooks->begin_song.fn(
                    hooks->begin_song.ctx,
                    (int16_t)(s->animal_population == 0
                                  ? SOUND_SONG_ALLDIE
                                  : SOUND_SONG_DEATH),
                    (int16_t)(s->animal_population == 0
                                  ? SOUND_SZ_VOLUME_EVENT
                                  : SOUND_SZ_VOLUME_DEATH));
        }
    }
    if (species &&
        ((is_plant && i32_at(species, 8) == 0 &&
          i32_at(species, 4) == i32_at(species, 8)) ||
         (!is_plant && i32_at(species, 4) == 0))) {
        if (hooks->make_species_consistent.fn)
            hooks->make_species_consistent.fn(hooks->make_species_consistent.ctx, species);
    }
    if (hooks->pop_verification.fn) hooks->pop_verification.fn(hooks->pop_verification.ctx);
}

// Health-loss roll shared by sprout/drop-leaves failure paths:
// returns true when the plant survives (health reduced).
static bool no_sprout_health_loss(EngineLoopState *s, uint8_t* plant,
                           SimRng *rng) {
    uint16_t loss = (uint16_t)(
        ((uint16_t)(SimRng_q_random(rng)) | 0xfff) &
        s->no_sprout_health_loss);
    uint16_t health = word_at(plant, 0x0a);
    if (loss <= health) {
        set_word_at(plant, 0x0a, w16(health - loss));
        return true;
    }
    return false;
}

void sprout_plant(EngineLoopState *s, int32_t cell,
                  uint8_t* plant, uint8_t* species,
                  int32_t col, int32_t row,
                  const CellLayers *layers,
                  uint8_t** plant_ptrs,
                  size_t plant_ptrs_size, SimRng *rng,
                  const EngineLoopHooks *hooks) {
    uint8_t habitat =
        (uint8_t)(plant[0x22] & 0x30);
    bool water = (CellLayerView_get(&layers->cell_lo, cell) & 0x40) != 0;
    if ((water && habitat != 0) || (!water && habitat == 0)) {
        if (s->sim_tick_plant_stage != 0)
            call_death(species, 2, hooks);
        call_kill(s, species, plant, cell, true, layers, plant_ptrs,
                  plant_ptrs_size, hooks);
        s->sim_tick_alive = 0;
        return;
    }
    uint8_t depth = soil_depth(s, layers, cell, row);
    uint8_t gene23 =
        (uint8_t)(plant[0x23] & 0x3f);
    bool sprout = false;
    if ((plant[0x24] & 7) <= s->sim_tick_cell_moist &&
        ((plant[0x24] & 0x38) >> 3) <= s->sim_tick_cell_temp) {
        if (habitat == 0) {
            if (s->sim_tick_plant_stage == 0) {
                uint16_t roll =
                    (uint16_t)(SimRng_random(rng)) & 0x7f;
                // Land nabes present: threshold 0x20, else 8;
                // sprout iff roll < threshold (jge to the
                // health-loss path at 3:0x2a59, verified).
                sprout = roll < (s->nabes_land ? 0x20 : 8);
            } else {
                sprout = true;
            }
        } else if (habitat == 0x10 || habitat == 0x20 ||
                   habitat == 0x30) {
            sprout = soil_ok(habitat, depth, gene23);
        }
    }
    if (sprout) {
        if (s->sim_tick_plant_stage == 0) {
            if (species)
                set_i32(species, 8, i32_at(species, 8) - 1);
            plant[8] &= 0xef;
            if (species) {
                size_t c1 =
                    (size_t)(0x318 +
                                             species[0x3e1] * 2);
                size_t c2 =
                    (size_t)(0x1ec +
                                             species[0x3e0] * 2);
                if (c1 + 2 <= 1012)
                    set_word_at(species, c1,
                                w16(word_at(species, c1) + 1u));
                if (c2 + 2 <= 1012)
                    set_word_at(species, c2,
                                w16(word_at(species, c2) + 1u));
                if (i32_at(species, 4) - i32_at(species, 8) == 1 &&
                    hooks->record_history.fn)
                    hooks->record_history.fn(hooks->record_history.ctx, species[0x3e8], 1, 0x30);
            }
            if (hooks->check_plant_mutation.fn)
                hooks->check_plant_mutation.fn(hooks->check_plant_mutation.ctx, plant, species);
        }
        CellLayerView_set(&layers->plant_cell, 
            cell, (uint8_t)(
                      (CellLayerView_get(&layers->plant_cell, cell) & 0x9f) | 0x60));
        s->sim_tick_plant_stage = 0x60;
        CellLayerView_or_bits(&layers->cell_lo, cell, 4);
        if (hooks->frame_dirty.fn) hooks->frame_dirty.fn(hooks->frame_dirty.ctx, col, row);
        return;
    }
    if (no_sprout_health_loss(s, plant, rng)) return;
    if (s->sim_tick_plant_stage != 0) call_death(species, 2, hooks);
    call_kill(s, species, plant, cell, true, layers, plant_ptrs,
              plant_ptrs_size, hooks);
    s->sim_tick_alive = 0;
}

void drop_leaves_check_soil(EngineLoopState *s, int32_t cell,
                            uint8_t* plant, int32_t col,
                            int32_t row, uint8_t* species,
                            const CellLayers *layers,
                            uint8_t** plant_ptrs,
                            size_t plant_ptrs_size, SimRng *rng,
                            const EngineLoopHooks *hooks) {
    plant[8] &= 0xf7;
    if (plant[0x22] & 1) {
        CellLayerView_set(&layers->plant_cell, 
            cell, (uint8_t)(
                      (CellLayerView_get(&layers->plant_cell, cell) & 0x9f) | 0x20));
        s->sim_tick_plant_stage = 0x20;
        if ((plant[0x22] & 0x30) == 0x10)
            set_word_at(plant, 0x14, word_at(plant, 0x14) >> 1);
        set_word_at(plant, 0x0e,
                    w16(compute_weight(plant, NULL, 0, 0x20)));
        CellLayerView_or_bits(&layers->cell_lo, cell, 4);
        if (hooks->frame_dirty.fn) hooks->frame_dirty.fn(hooks->frame_dirty.ctx, col, row);
        return;
    }
    uint8_t habitat =
        (uint8_t)(plant[0x22] & 0x30);
    bool water = (CellLayerView_get(&layers->cell_lo, cell) & 0x40) != 0;
    // Verified branch structure: only water+habitat-0 and
    // dry+habitat-nonzero-with-soil-ok avoid the health-loss path.
    bool ok = false;
    if (water && habitat == 0) {
        ok = true;
    } else if (!water && habitat != 0) {
        // Dry land, non-zero habitat: soil gate.
        uint8_t depth = soil_depth(s, layers, cell, row);
        uint8_t gene23 =
            (uint8_t)(plant[0x23] & 0x3f);
        ok = (habitat == 0x10 || habitat == 0x20 ||
              habitat == 0x30) &&
             soil_ok(habitat, depth, gene23);
    }
    if (ok) return;
    if (no_sprout_health_loss(s, plant, rng)) return;
    if (s->sim_tick_plant_stage != 0) call_death(species, 2, hooks);
    call_kill(s, species, plant, cell, true, layers, plant_ptrs,
              plant_ptrs_size, hooks);
    s->sim_tick_alive = 0;
}

typedef struct MutatePlantCtx {
    EngineLoopState *s;
    SimRng *rng;
} MutatePlantCtx;
static void mutate_plant_cb(void *ctx, uint8_t *genes, uint8_t radiation) {
    MutatePlantCtx *c = (MutatePlantCtx *)ctx;
    mutate_plant_genome(c->s, genes, radiation, c->rng);
}

void spread_seeds(EngineLoopState *s, int32_t col,
                  int32_t row, int16_t radius,
                  uint8_t* plant, int16_t count,
                  int16_t species_index, uint8_t* species,
                  const CellLayers *layers, SimRng *rng,
                  const EngineLoopHooks *hooks) {
    int32_t x_lo = col - radius;
    if (x_lo < 0) x_lo = 0;
    int32_t x_hi = col + radius;
    if (x_hi > s->cols_m1) x_hi = s->cols_m1;
    int32_t y_lo = row - radius;
    if (y_lo < 0) y_lo = 0;
    int32_t y_hi = row + radius;
    if (y_hi > s->rows_m1) y_hi = s->rows_m1;
    uint16_t mask = w16((uint32_t)(radius) * 2u - 1u);
    uint16_t attempts_cap = w16((uint32_t)(count) << 1);
    if (attempts_cap == 0) return;
    uint16_t attempts = 0;
    int16_t remaining = count;
    for (;;) {
        uint16_t rx =
            (uint16_t)(SimRng_q_random(rng));
        int32_t x = (int32_t)(
            (rx & mask) + (uint32_t)(x_lo));
        if (x_hi >= 0 && x > x_hi) {
            uint16_t r2 =
                (uint16_t)(SimRng_q_random(rng));
            x = (int32_t)(
                (0u - ((r2 & mask) -
                       (uint32_t)(x_hi))) &
                (uint32_t)(s->cols_m1));
        }
        uint16_t ry =
            (uint16_t)(SimRng_q_random(rng));
        int32_t y = (int32_t)(
            (ry & mask) + (uint32_t)(y_lo));
        if (y_hi >= 0 && y > y_hi) {
            uint16_t r2 =
                (uint16_t)(SimRng_q_random(rng));
            y = (int32_t)(
                (0u - ((r2 & mask) -
                       (uint32_t)(y_hi))) &
                (uint32_t)(s->rows_m1));
        }
        int32_t cell = (int32_t)(
            shl32_loop((uint32_t)(y), s->cols_exp) +
            (uint32_t)(x));
        if ((CellLayerView_get(&layers->plant_cell, cell) & 0x80) == 0 &&
            (CellLayerView_get(&layers->pres, cell) & 7) == 0) {
            uint8_t* seed = hooks->drop_a_seed.fn
                                     ? hooks->drop_a_seed.fn(hooks->drop_a_seed.ctx, 
                                           species_index, x, y,
                                           species)
                                     : NULL;
            if (seed) {
                if (s->sim_tick_gender == 0) {
                    // _AsexualPlantGenetics(plant, seed); mutate
                    // lifted session 6.
                    {
                        MutatePlantCtx mctx;
                        mctx.s = s;
                        mctx.rng = rng;
                        MutateFn mutate_cb;
                        mutate_cb.fn = mutate_plant_cb;
                        mutate_cb.ctx = &mctx;
                        asexual_plant_genetics(plant, seed, &mutate_cb);
                    }
                } else if (hooks->pollen_of.fn) {
                    uint8_t *pollen =
                        hooks->pollen_of.fn(hooks->pollen_of.ctx, plant);
                    if (pollen) copy_from_pollen(pollen, seed);
                }
                if (hooks->bring_seed_to_life.fn)
                    hooks->bring_seed_to_life.fn(hooks->bring_seed_to_life.ctx, seed, species, x, y,
                                             plant);
            }
            if (s->last_birth_err != 0) return;
            if (--remaining == 0) return;
        }
        // 16-bit attempt counter; wrap to 0 ends the loop in the
        // original (0xfffe < attempts check before increment).
        if (attempts > 0xfffe) return;
        ++attempts;
        if (attempts >= attempts_cap) return;
    }
}

void find_pollinate_mate_fast(
    EngineLoopState *s, int32_t col, int32_t row,
    int16_t radius, int16_t count, uint8_t* species,
    uint8_t* plant, int16_t species_index,
    const CellLayers *layers, uint8_t* const* plant_ptrs,
    size_t plant_ptrs_size, SimRng *rng,
    const EngineLoopHooks *hooks) {
    int32_t x_lo = col - radius;
    if (x_lo < 0) x_lo = 0;
    int32_t x_hi = col + radius;
    if (x_hi > s->cols_m1) x_hi = s->cols_m1;
    int32_t y_lo = row - radius;
    if (y_lo < 0) y_lo = 0;
    int32_t y_hi = row + radius;
    if (y_hi > s->rows_m1) y_hi = s->rows_m1;
    uint16_t mask = w16((uint32_t)(radius) * 2u - 1u);
    // DGROUP:0x45a attempt-cap words for count 0..4 (verified);
    // beyond that the original reads adjacent data (clamped here).
    static const uint16_t kCaps[5] = {0, 3, 6, 9, 12};
    uint16_t cap =
        (count >= 0 && count < 5) ? kCaps[count] : 12;
    if (cap == 0) return;
    uint16_t attempts = 0;
    int16_t remaining = count;
    for (;;) {
        uint16_t rx =
            (uint16_t)(SimRng_q_random(rng));
        int32_t x = (int32_t)(
            (rx & mask) + (uint32_t)(x_lo));
        if (x_hi >= 0 && x > x_hi) x = x_hi;
        uint16_t ry =
            (uint16_t)(SimRng_q_random(rng));
        int32_t y = (int32_t)(
            (ry & mask) + (uint32_t)(y_lo));
        if (y_hi >= 0 && y > y_hi) y = y_lo;  // verified asymmetry
        int32_t cell = (int32_t)(
            shl32_loop((uint32_t)(y), s->cols_exp) +
            (uint32_t)(x));
        uint8_t pc = CellLayerView_get(&layers->plant_cell, cell);
        if ((pc & 0x80) && (pc & 0x1f) ==
                               (uint8_t)(
                                   species_index)) {
            uint8_t* mate =
                (plant_ptrs && cell >= 0 &&
                 (size_t)(cell) < plant_ptrs_size)
                    ? plant_ptrs[cell]
                    : NULL;
            if (mate && (mate[0x22] & 0x80) && !(mate[8] & 4) &&
                mate != plant && (pc & 0x60) == 0x40) {
                if (hooks->try_plant_pollination.fn)
                    hooks->try_plant_pollination.fn(hooks->try_plant_pollination.ctx, mate, plant, species);
                if (--remaining == 0) return;
            }
        }
        if (attempts > 0xfffe) return;
        ++attempts;
        if (attempts >= cap) return;
    }
}

// DGROUP tables for _PlantMetabolism (extracted, verified):
static const uint8_t kTempFactor[8] = {0, 1, 2, 4, 6, 7, 6, 5};
static const uint8_t kPollinateRadius[4] = {4, 8, 8, 16};  // 0x426
static const uint8_t kSeedRadiusA[4] = {2, 4, 4, 8};       // 0x42a
static const uint8_t kSeedRadiusB[4] = {8, 16, 32, 64};    // 0x42e
static const uint16_t kSeedOdds[4] = {2048, 4096, 8192, 16384};
static const uint16_t kPollinateOdds[4] = {2048, 4096, 6144, 8192};

// Odds roll shared by pollination/seed paths: value =
// table[bucket] >> days_exp (16-bit shift, count masked by CPU);
// if value <= 0x40, success iff (Random()&0x7f) < value, else
// result is value>>7 (a count).  RNG consumed only in the first
// branch (verified).
static uint16_t metabolism_odds(uint16_t table_value,
                              uint8_t days_exp, SimRng *rng) {
    uint16_t v = (uint16_t)(
        table_value >> (days_exp & 0x1f));
    if (v > 0x40) return (uint16_t)(v >> 7);
    uint16_t roll =
        (uint16_t)(SimRng_random(rng)) & 0x7f;
    return roll < v ? 1 : 0;
}

void plant_metabolism(EngineLoopState *s, int32_t cell,
                      uint8_t* plant, uint8_t* species,
                      int32_t col, int32_t row,
                      int16_t species_index,
                      const CellLayers *layers,
                      uint8_t** plant_ptrs,
                      size_t plant_ptrs_size, SimRng *rng,
                      const EngineLoopHooks *hooks) {
    get_plant_neighborhood(s, cell, col, row, layers);
    const int32_t gene23 = plant[0x23] & 0x3f;
    int32_t health = word_at(plant, 0x0a);
    if (s->nabes_toxin != 0) {
        if ((int32_t)(s->plant_toxin_cost) < health)
            health -= s->plant_toxin_cost;
        else
            health = 0;
    }
    s->sim_tick_gender =
        (uint8_t)(plant[0x22] & 0xc0);
    const int32_t cap = plant[0x1e] << 8;
    uint8_t scale;
    if (cap == health)
        scale = 8;
    else if (health <= (plant[0x1e] << 7))
        scale = 6;
    else
        scale = 7;
    // Water budget.
    int32_t water;
    if (s->nabes_water != 0) {
        water = 0xffff;
    } else {
        int16_t moist16 = (int16_t)(
            (int8_t)(s->sim_tick_cell_moist) << scale);
        int32_t stored = sar32_loop(
            (int32_t)(shl32_loop(
                word_at(plant, 0x10), s->days_per_year_exp)),
            7);
        water = (int32_t)(moist16) + stored;
    }
    int32_t evap = (int32_t)(
        shl32_loop((uint32_t)(gene23),
                   s->plant_evap_factor));
    /* Session 23: evap can wrap negative (crafted evap factor
     * shift), making water-evap overflow i32; original 32-bit
     * wrap subtraction. */
    water = (evap >= water)
                ? 0
                : (int32_t)((uint32_t)water - (uint32_t)evap);
    // Sun energy.
    uint16_t sun_word =
        s->nabes_land ? s->sun_factor : s->water_sun_factor;
    uint32_t sun_prod =
        (uint32_t)(
            kTempFactor[s->sim_tick_cell_temp & 7]) *
        sun_word;
    int32_t energy = sar32_loop(
        (int32_t)(sun_prod *
                                  (uint32_t)(gene23)),
        (uint8_t)(s->plant_food_factor - scale));
    int32_t maintenance =
        ((plant[0x17] << 8) * gene23) >> 11;
    int32_t stored_food = sar32_loop(
        (int32_t)(shl32_loop(
            word_at(plant, 0x0c), s->days_per_year_exp)),
        7);
    energy += stored_food;
    energy = (energy > maintenance) ? energy - maintenance : 0;
    // Healing toward cap.
    int32_t deficit_half = (cap - health) >> 1;
    if (deficit_half != 0) {
        int32_t gain =
            deficit_half > s->max_plant_health_gain
                ? s->max_plant_health_gain
                : deficit_half + 1;
        int32_t add;
        if (gain < water) {
            water -= gain;
            add = gain;
        } else {
            water >>= 1;
            add = gain >> 1;
        }
        health += add;
        if (gain < energy) {
            energy -= gain;
        } else {
            energy >>= 1;
            add = gain >> 1;
        }
        health += add;
        if (health > cap) health = cap;
        set_word_at(plant, 0x0a, w16((uint32_t)(health)));
    }
    if (health == 0) {
        if (s->sim_tick_plant_stage != 0)
            call_death(species, 2, hooks);
        call_kill(s, species, plant, cell, true, layers, plant_ptrs,
                  plant_ptrs_size, hooks);
        return;
    }
    if (water == 0) {
        if (s->sim_tick_plant_stage != 0)
            call_death(species, 1, hooks);
        call_kill(s, species, plant, cell, true, layers, plant_ptrs,
                  plant_ptrs_size, hooks);
        return;
    }
    // Water store word+0x10.
    {
        int32_t threshold = (int32_t)(
            shl32_loop(plant[0x1d],
                       (uint8_t)(
                           s->days_per_year_exp + 1)));
        uint16_t value;
        if (threshold <= water)
            value = (uint16_t)(plant[0x1d] << 8);
        else
            value = w16((uint32_t)(sar32_loop(
                (int32_t)((uint32_t)water << 7),
                s->days_per_year_exp))); /* water may wrap < 0 */
        set_word_at(plant, 0x10, value);
    }
    // Growth toward height cap.
    const int32_t height_cap =
        (uint8_t)(
            get_height_gene_val(plant)) <<
        8;
    const int32_t gene16 = gene23 << 4;  // bp-0x8 local
    if (energy != 0) {
        int32_t size = word_at(plant, 0x14);
        if (size < height_cap) {
            if (gene16 >= energy) {
                if ((plant[0x1c] >> 3) < energy) {
                    int32_t growth = sar32_loop(
                        energy, (uint8_t)(
                                    s->days_per_year_exp - 1));
                    size += growth;
                    energy >>= 1;
                }
            } else {
                int32_t growth = sar32_loop(
                    gene23 << 8, s->days_per_year_exp);
                size += growth;
                energy -= gene16;
            }
            if (size > height_cap) size = height_cap;
            set_word_at(plant, 0x14,
                        w16((uint32_t)(size)));
        }
    }
    // Flowering at stage 0x40.
    if (s->sim_tick_plant_stage == 0x40) {
        if (plant[0x22] & 2) {
            int32_t cost = gene16 << 1;
            if (cost > energy) {
                set_plant_stage(s, layers, hooks, cell, plant, col,
                                row, 0x60, true);
            } else {
                plant[8] |= 2;
                energy -= cost;
            }
        } else {
            if (gene16 > energy) {
                set_plant_stage(s, layers, hooks, cell, plant, col,
                                row, 0x60, true);
            } else {
                energy -= gene16;
            }
        }
    }
    // Mutagen radiation +4.
    if (s->nabes_mutagen != 0) {
        uint32_t v = shl32_loop(
            1, (uint8_t)(0x12 - s->days_per_year_exp));
        if (get_long_percent(rng, v) != 0 && plant[9] != 0xff)
            plant[9] = (uint8_t)(plant[9] + 4);
    }
    // Pollination at stage 0x40.
    if (s->sim_tick_plant_stage == 0x40) {
        if (s->sim_tick_gender == 0) {
            if (!(plant[8] & 4)) plant[8] |= 4;
        } else if ((s->sim_tick_gender == 0x40 ||
                    s->sim_tick_gender == 0xc0) &&
                   !(plant[0x22] & 2)) {
            uint8_t bucket = plant_size_bucket(
                (uint16_t)(word_at(plant, 0x14) >> 10));
            uint8_t radius = kPollinateRadius[bucket];
            uint8_t wbucket = plant_size_bucket(
                (uint16_t)(word_at(plant, 0x0e) >> 4));
            uint16_t count = metabolism_odds(
                kPollinateOdds[wbucket], s->days_per_year_exp, rng);
            if (count != 0)
                find_pollinate_mate_fast(
                    s, col, row, radius,
                    (int16_t)(count), species, plant,
                    species_index, layers, plant_ptrs,
                    plant_ptrs_size, rng, hooks);
        }
    }
    // Seed spread when member bit3 set.
    if (plant[8] & 8) {
        bool afford;
        int32_t cost;
        if ((plant[0x22] & 0x0c) == 4) {
            cost = gene16 << 1;
            afford = cost <= energy;
        } else {
            cost = gene16;
            afford = gene16 <= energy;
        }
        if (afford) {
            plant[8] |= 8;
            energy -= cost;
        } else {
            plant[8] &= 0xf7;
        }
        if ((plant[8] & 8) && (plant[0x22] & 8)) {
            uint8_t bucket = plant_size_bucket(
                (uint16_t)(word_at(plant, 0x14) >> 10));
            uint8_t radius = (plant[0x22] & 0x0c) == 8
                                      ? kSeedRadiusA[bucket]
                                      : kSeedRadiusB[bucket];
            uint8_t wbucket = plant_size_bucket(
                (uint16_t)(word_at(plant, 0x0e) >> 4));
            uint16_t count = metabolism_odds(
                kSeedOdds[wbucket], s->days_per_year_exp, rng);
            spread_seeds(s, col, row, radius, plant,
                         (int16_t)(count),
                         species_index, species, layers, rng, hooks);
        }
    }
    if (energy == 0) {
        if (s->sim_tick_plant_stage != 0)
            call_death(species, 0, hooks);
        call_kill(s, species, plant, cell, true, layers, plant_ptrs,
                  plant_ptrs_size, hooks);
        return;
    }
    // Food store word+0x0c and weight.
    {
        int32_t threshold = (int32_t)(
            shl32_loop(plant[0x1c],
                       (uint8_t)(
                           s->days_per_year_exp + 1)));
        uint16_t value;
        if (threshold <= energy)
            value = (uint16_t)(plant[0x1c] << 8);
        else
            value = w16((uint32_t)(sar32_loop(
                energy << 7, s->days_per_year_exp)));
        set_word_at(plant, 0x0c, value);
    }
    set_word_at(plant, 0x0e,
                w16(compute_weight(plant, NULL, 0,
                                   s->sim_tick_plant_stage)));
}

int choose_nabes_direction(uint8_t mask, uint8_t preferred,
                           SimRng *rng) {
    if (mask == 0) return -1;  // guarded; original loops forever
    /* (uint8)(1u << (preferred & 0x1f)) is nonzero only for
     * preferred < 8, where it is exactly 1u << preferred. */
    if (preferred < 8 && (mask & (1u << preferred)))
        return preferred;
    uint8_t b =
        (uint8_t)(SimRng_q_random(rng));
    for (;;) {
        int d = b & 7;
        if (mask & (1u << d)) return d;
        b = (uint8_t)(d - 3);
    }
}

int32_t direction_cell_offset(const EngineLoopState *s, int dir) {
    const int32_t off[8] = {-s->cols_p1, -s->cols, -s->cols_m1, 1,
                                 s->cols_p1,  s->cols,  s->cols_m1,  -1};
    return (dir >= 0 && dir < 8) ? off[dir] : 0;
}

// DGROUP trail-direction tables (extracted): order tables
// 0x4a4/0x4aa and direction-cone masks 0x4b0.
static const int8_t kTrailOrderOdd[5] = {0, 1, -1, 2, -2};
static const int8_t kTrailOrderEven[5] = {0, -1, 1, -2, 2};
static const uint8_t kTrailCone[8] = {0xc7, 0x8f, 0x1f, 0x3e,
                                        0x7c, 0xf8, 0xf1, 0xe3};
// DGROUP:0x44a pollen odds words (index clamped, see header).
static const uint16_t kPollenOdds[8] = {16, 24, 32, 48,
                                           64, 96, 128, 128};

// Trail mask filtering + direction pick shared by other/my trail
// blocks.  Returns direction index or -1.  Mutates mask.
static int pick_trail_direction(uint8_t *mask, uint8_t preferred,
                         SimRng *rng) {
    if (*mask == 0) return -1;
    *mask = (uint8_t)(*mask & kTrailCone[preferred & 7]);
    if (*mask == 0) return -1;
    bool odd = ((uint16_t)(SimRng_q_random(rng)) & 1) != 0;
    const int8_t* order =
        odd ? kTrailOrderOdd : kTrailOrderEven;
    for (int i = 0; i < 5; ++i) {
        int dir = (order[i] + preferred) & 7;
        if (*mask & (1u << dir)) return dir;
    }
    return -1;
}

static void energy_die(EngineLoopState *s, uint8_t *species,
                       uint8_t *member, int32_t cell,
                       const CellLayers *layers,
                       const EngineLoopHooks *hooks, int16_t cause) {
    call_death(species, cause, hooks);
    s->sim_tick_alive = 0;
    call_kill(s, species, member, cell, false, layers, NULL, 0, hooks);
}
static void energy_move(const EngineLoopHooks *hooks, int32_t cell,
                        uint8_t *member, int32_t x, int32_t y,
                        int16_t species_index) {
    if (hooks->do_animal_move_nrg.fn)
        hooks->do_animal_move_nrg.fn(hooks->do_animal_move_nrg.ctx, cell,
                                     member, x, y, species_index);
}
static bool energy_turn_chance(const uint8_t *inner, SimRng *rng) {
    int32_t local48 = (inner[0x1e] & 0xf0) - inner[0x39];
    if (local48 < 0) local48 = 5;
    uint16_t roll = (uint16_t)(SimRng_q_random(rng)) & 0xff;
    return (int32_t)(roll) < local48;
}

/* Session 15 perf: lazy mate lookup.  The mate pointer was
 * fetched unconditionally whenever a same-species neighbour
 * existed, but it is only read by the can_mate gate, the
 * share-food branch, and try_for_sex (reachable only when
 * can_mate was set, i.e. after the gate fetched it).  Fetching
 * at first use is equivalent provided find_orgot_xy_species is
 * a pure lookup (the world.c implementation is: cell index ->
 * member, no RNG, no writes) and the mate cell's occupant cannot
 * change between the neighbourhood scan and those points: the
 * intervening code is trail-thinning RNG, the gene scan,
 * self-only energy/health accounting (death returns), seed drop
 * and pollen pickup (plant/self only), and the else-if action
 * chain (reaching share-food means no earlier action ran).
 * mate_cell_valid preserves the fire branch, where no mate cell
 * was ever chosen and mate stayed NULL. */
static uint8_t *fetch_mate(EngineLoopState *s,
                           const EngineLoopHooks *hooks,
                           int32_t mate_cell, uint8_t *species) {
    if (!hooks->find_orgot_xy_species.fn) return NULL;
    int32_t mx = mate_cell -
                 (mate_cell >> s->cols_exp << s->cols_exp);
    int32_t my = mate_cell >> s->cols_exp;
    return hooks->find_orgot_xy_species.fn(
        hooks->find_orgot_xy_species.ctx, mx, my, species);
}

void compute_tick_energy(EngineLoopState *s, uint8_t* member,
                         uint8_t* species, int32_t cell,
                         int16_t species_index, int32_t x,
                         int32_t y, const CellLayers *layers,
                         uint8_t* const* plant_ptrs,
                         size_t plant_ptrs_size, SimRng *rng,
                         const EngineLoopHooks *hooks) {
    uint8_t* inner = s->sim_tick_animal_ptr;
    if (!member || !inner) return;  // original dereferences
    s->sim_tick_species_index = species_index;
    // Danger/OK flags from inner thresholds vs member words
    // (branch structure transcribed; note the food pair assigns
    // ok_not=1 in both non-ok branches, verified).
    if (word_at(inner, 0x0a) < word_at(member, 0x0c)) {
        s->food_ok_not = 0;
        s->food_danger = 0;
    } else if (word_at(member, 0x0c) <= word_at(inner, 0x0c)) {
        s->food_ok_not = 1;
        s->food_danger = 1;
    } else {
        s->food_ok_not = 1;
        s->food_danger = 0;
    }
    if (word_at(inner, 6) < word_at(member, 0x10)) {
        s->water_danger = 0;
        s->water_ok_not = 0;
    } else if (word_at(member, 0x10) <= word_at(inner, 8)) {
        s->water_danger = 1;
        s->water_ok_not = 1;
    } else {
        s->water_danger = 0;
        s->water_ok_not = 1;
    }
    if (word_at(inner, 0x0e) < word_at(member, 0x0a)) {
        s->health_danger = 0;
        s->health_ok_not = 0;
    } else if (word_at(member, 0x0a) <= word_at(inner, 0x10)) {
        s->health_danger = 1;
        s->health_ok_not = 1;
    } else {
        s->health_danger = 0;
        s->health_ok_not = 1;
    }

    bool flee = false, approach = false, sex = false, flee2 = false;
    bool plant_edible = false;
    uint8_t flee_dir = 0, approach_dir = 0, sex_dir = 0;
    uint8_t flee2_dir = 0;
    uint8_t* prey = NULL;
    uint8_t* mate = NULL;
    uint8_t* plant = NULL;
    int32_t prey_cell = cell, mate_cell = cell;
    int32_t plant_cell2 = cell;
    int16_t prey_species = 0, plant_species = 0;
    uint8_t mate_bit = 0;
    bool mate_cell_valid = false;
    bool mate_fetched = false;
    uint8_t prey_dir_outer = 0;
    const uint8_t preferred = inner[0x38];

    if (s->nabes_fire != 0) {
        int dir = choose_nabes_direction(s->nabes_fire, 8, rng);
        // Preferred 8 truncates to bit 0, forcing the QRandom
        // loop exactly as the original fire block (no preferred).
        flee = true;
        flee_dir = (uint8_t)((dir + 4) & 7);
    } else {
        if (s->nabes_other_species != 0) {
            int dir = choose_nabes_direction(s->nabes_other_species,
                                             preferred, rng);
            prey_cell = cell + direction_cell_offset(s, dir);
            prey_species = (int16_t)(
                CellLayerView_get(&layers->animal_cell, prey_cell) & 0x1f);
            if (hooks->find_orgot_xy_species.fn &&
                hooks->get_animal_species.fn) {
                int32_t px = prey_cell -
                                  (prey_cell >> s->cols_exp << s->cols_exp);
                int32_t py = prey_cell >> s->cols_exp;
                prey = hooks->find_orgot_xy_species.fn(hooks->find_orgot_xy_species.ctx, 
                    px, py, hooks->get_animal_species.fn(hooks->get_animal_species.ctx, prey_species));
            }
            flee_dir = (uint8_t)(dir);
            prey_dir_outer = flee_dir;
        }
        uint8_t prey_dir = flee_dir;
        if (s->nabes_my_species != 0) {
            int dir = choose_nabes_direction(s->nabes_my_species,
                                             preferred, rng);
            mate_bit = (uint8_t)(1u << dir);
            mate_cell = cell + direction_cell_offset(s, dir);
            mate_cell_valid = true;  // pointer fetched lazily
            sex_dir = (uint8_t)(dir);
        }
        uint8_t mate_dir = sex_dir;
        // Other-trail thinning rolls.
        {
            uint8_t roll =
                (uint8_t)(SimRng_q_random(rng));
            if (inner[0x1f] < roll) {
                s->nabes_other_trail &=
                    (uint8_t)(SimRng_q_random(rng));
                if (inner[0x1f] < 0x3f) {
                    s->nabes_other_trail &=
                        (uint8_t)(SimRng_q_random(rng));
                    if (inner[0x1f] < 0x0f)
                        s->nabes_other_trail &=
                            (uint8_t)(
                                SimRng_q_random(rng));
                }
            }
        }
        int other_trail_dir = pick_trail_direction(
            &s->nabes_other_trail, preferred, rng);
        int16_t other_trail_species = 0;
        if (other_trail_dir >= 0)
            other_trail_species = (int16_t)(
                CellLayerView_get(&layers->trail, cell + direction_cell_offset(
                                     s, other_trail_dir)) &
                0x1f);
        int my_trail_dir =
            pick_trail_direction(&s->nabes_my_trail, preferred, rng);
        uint8_t plant_dir = 0;
        if (s->nabes_plant != 0) {
            int dir = choose_nabes_direction(s->nabes_plant,
                                             preferred, rng);
            plant_dir = (uint8_t)(dir);
            plant_cell2 = cell + direction_cell_offset(s, dir);
            plant_species = (int16_t)(
                CellLayerView_get(&layers->plant_cell, plant_cell2) & 0x1f);
            if (plant_ptrs && plant_cell2 >= 0 &&
                (size_t)(plant_cell2) <
                    plant_ptrs_size)
                plant = plant_ptrs[plant_cell2];
            if (plant) {
                plant_edible =
                    !((plant[0x22] & 0x30) == 0x30 &&
                      !(s->sim_tick_move_gene_bits & 8) &&
                      !(s->sim_tick_move_gene_bits & 2));
            }
        }
        // Species-gene scan inner+0x2d..0x34.
        for (int i = 0; i < 8; ++i) {
            uint8_t gene = inner[0x2d + i];
            if (!(gene & 0x80)) continue;
            uint8_t g = gene & 0x1f;
            bool animal_gene = (gene & 0x20) != 0;
            bool approach_gene = (gene & 0x40) != 0;
            if (!animal_gene && !approach_gene) {
                if (s->nabes_plant && plant_species == g) {
                    flee2 = true;
                    flee2_dir =
                        (uint8_t)((plant_dir + 4) & 7);
                }
            } else if (!animal_gene && approach_gene) {
                if (s->nabes_plant && plant_species == g) {
                    approach = true;
                    approach_dir = plant_dir;
                }
            } else if (animal_gene && !approach_gene) {
                if (s->nabes_other_species && prey_species == g) {
                    flee = true;
                    flee_dir =
                        (uint8_t)((prey_dir + 4) & 7);
                } else if (s->nabes_my_species &&
                           g == species_index) {
                    flee2 = true;
                    flee2_dir =
                        (uint8_t)((mate_dir + 4) & 7);
                } else if (s->nabes_other_trail &&
                           other_trail_species == g &&
                           other_trail_dir >= 0) {
                    flee2 = true;
                    flee2_dir = (uint8_t)(
                        (other_trail_dir + 4) & 7);
                } else if (s->nabes_my_trail && my_trail_dir >= 0) {
                    flee2 = true;
                    flee2_dir = (uint8_t)(
                        (my_trail_dir + 4) & 7);
                }
            } else {
                if (s->nabes_my_species && g == species_index) {
                    sex = true;
                    sex_dir = mate_dir;
                } else if (s->nabes_other_trail &&
                           other_trail_species == g &&
                           other_trail_dir >= 0) {
                    approach = true;
                    approach_dir =
                        (uint8_t)(other_trail_dir);
                } else if (s->nabes_my_trail && my_trail_dir >= 0) {
                    approach = true;
                    approach_dir =
                        (uint8_t)(my_trail_dir);
                }
            }
        }
    }

    // Available-NRG accounting.
    const uint16_t cap =
        (uint16_t)(member[0x1e] << 8);
    uint16_t health = word_at(member, 0x0a);
    uint8_t scale = 0;
    if (cap != health) {
        if (health < (member[0x1e] << 7) &&
            (member[0x1e] << 6) <= health)
            scale = 1;
        else if (health < (member[0x1e] << 6))
            scale = 2;
    }
    uint16_t food_word = word_at(member, 0x0c);
    uint16_t water_word = word_at(member, 0x10);
    uint16_t min_word =
        food_word < water_word ? food_word : water_word;
    int limiting = food_word < water_word ? 1 : 2;
    s->available_nrg = min_word >> scale;
    s->baseline = w16((uint32_t)(
        (word_at(inner, 0x14) >> (s->ticks_per_day_exp & 0x1f)) + 1));
    if (s->available_nrg <= s->baseline) {
        energy_die(s, species, member, cell, layers, hooks, limiting == 1 ? 0 : 1);
        return;
    }
    s->available_nrg -= s->baseline;
    if (health != cap) {
        int32_t heal;
        if (word_at(inner, 0x0e) < health)
            heal = sar32_loop(
                (int32_t)(shl32_loop(
                    (uint32_t)(s->baseline),
                    s->healing_cost_exp)),
                3);
        else if (word_at(inner, 0x10) < health)
            heal = sar32_loop(
                (int32_t)(shl32_loop(
                    (uint32_t)(s->baseline),
                    s->healing_cost_exp)),
                2);
        else if (health != 0)
            heal = sar32_loop(
                (int32_t)(shl32_loop(
                    (uint32_t)(s->baseline),
                    s->healing_cost_exp)),
                1);
        else {
            energy_die(s, species, member, cell, layers, hooks, 2);
            return;
        }
        if ((int32_t)(health) + heal > cap)
            heal = cap - health;
        if (heal >= s->available_nrg) {
            energy_die(s, species, member, cell, layers, hooks, 2);
            return;
        }
        s->available_nrg -= heal;
        health = w16(health + (uint32_t)(heal));
        set_word_at(member, 0x0a, health);
    }
    if (s->sim_tick_animal_stage == 8) {
        if (health <= s->old_age_health_cost) {
            energy_die(s, species, member, cell, layers, hooks, 3);
            return;
        }
        health = w16(health -
                     (uint16_t)(
                         s->old_age_health_cost));
        set_word_at(member, 0x0a, health);
    }
    // Growth / gestation energy spend.
    {
        int32_t cost = i32_at(inner, 0x16);
        if (cost < 0) cost = 0; /* crafted record; computed
                                 * cost is never negative */
        if (word_at(inner, 4) == 0) {
            if (s->sim_tick_animal_stage == 0 &&
                cost <= s->available_nrg) {
                if (inner[3] < s->growth_units_no_inc)
                    inner[3] = (uint8_t)(
                        inner[3] + s->growth_units_per_tick);
                s->available_nrg -= cost;
            }
        } else {
            if (cost <= s->available_nrg)
                s->available_nrg -= cost;
            else
                set_word_at(inner, 4, 0);
        }
    }
    // Seed drop.
    if ((member[8] & 0x20) &&
        ((uint16_t)(SimRng_random(rng)) & 0x7f) <
            s->drop_seed_tick_odds) {
        if ((CellLayerView_get(&layers->plant_cell, cell) & 0x80) == 0) {
            int16_t idx = inner[0x37];
            uint8_t* seed_species =
                hooks->get_plant_species.fn
                    ? hooks->get_plant_species.fn(hooks->get_plant_species.ctx, idx)
                    : NULL;
            uint8_t* seed =
                hooks->drop_a_seed.fn
                    ? hooks->drop_a_seed.fn(hooks->drop_a_seed.ctx, idx, x, y, seed_species)
                    : NULL;
            if (seed && hooks->bring_seed_to_life.fn)
                hooks->bring_seed_to_life.fn(hooks->bring_seed_to_life.ctx, seed, seed_species, x, y,
                                         NULL);
        }
        member[8] &= 0xdf;
    }
    // Pollen pickup from a mature plant in this cell.
    if ((CellLayerView_get(&layers->plant_cell, cell) & 0x80) &&
        (CellLayerView_get(&layers->plant_cell, cell) & 0x60) == 0x60) {
        uint8_t* here =
            (plant_ptrs && cell >= 0 &&
             (size_t)(cell) < plant_ptrs_size)
                ? plant_ptrs[cell]
                : NULL;
        if (here) {
            uint16_t odds = kPollenOdds[
                ((word_at(here, 0x0e) & 0xffbf) >> 6) & 7];
            if ((member[8] & 0x30) == 0 && (here[8] & 8) &&
                ((uint16_t)(SimRng_random(rng)) & 0x7f) <
                    odds &&
                (here[0x22] & 0x0c) == 0) {
                s->give_pollen_mode = 2;
                if (hooks->give_seed_or_pollen.fn)
                    hooks->give_seed_or_pollen.fn(hooks->give_seed_or_pollen.ctx, member, here);
                inner[0x37] = (uint8_t)(
                    CellLayerView_get(&layers->plant_cell, cell) & 0x1f);
            }
        }
    }
    const uint8_t action = inner[0x36];
    const bool can_move =
        !(s->nabes_empty == 0 && !(s->sim_tick_move_gene_bits & 8));
    bool sex_possible =
        s->nabes_my_species != 0 &&
        (s->sim_tick_animal_stage == 4 ||
         s->sim_tick_animal_stage == 0x0c) &&
        !(s->sim_tick_gender != 0 &&
          (s->sim_tick_gender != 1 || word_at(inner, 4) != 0));
    s->can_mate = 0;
    if (sex_possible && !s->food_danger && !s->water_danger &&
        !s->health_ok_not && (s->nabes_not_cliff_alt & mate_bit) &&
        action != 2 && action != 8 && mate_cell_valid &&
        !mate_fetched) {
        mate = fetch_mate(s, hooks, mate_cell, species);
        mate_fetched = true;
    }
    if (sex_possible && !s->food_danger && !s->water_danger &&
        !s->health_ok_not && (s->nabes_not_cliff_alt & mate_bit) &&
        action != 2 && action != 8 && mate) {
        uint8_t* mate_inner =
            hooks->inner_of.fn ? hooks->inner_of.fn(hooks->inner_of.ctx, mate) : NULL;
        int16_t mate_gender =
            mate_inner ? get_gender_gene_val(mate_inner) : 0;
        bool mismatch =
            (s->sim_tick_gender != 1 || mate_gender != 0) &&
            (s->sim_tick_gender != 0 ||
             (mate_gender != 1 ||
              (mate_inner && word_at(mate_inner, 4) != 0)));
        if (!mismatch &&
            ((mate[8] & 0x0c) == 4 || (mate[8] & 0x0c) == 0x0c))
            s->can_mate = 1;
    }

    bool wander = false, approach_move = false, flee_move = false;
    if (s->sim_tick_make_move != 0) {
        if ((!flee && action != 7) || !can_move) {
            if (s->can_mate == 0) {
                bool eat_tree =
                    s->food_ok_not == 0 || s->nabes_food == 0 ||
                    (s->water_danger && !s->food_danger);
                if (eat_tree) {
                    if (s->water_ok_not && s->nabes_water &&
                        (s->water_danger || !s->food_danger)) {
                        set_word_at(member, 0x10,
                                    (uint16_t)(
                                        member[0x1d] << 8));
                        inner[0x36] = 4;
                        if (!s->water_ok_not) inner[0x39] = 1;
                    } else if (s->nabes_other_species &&
                               s->food_ok_not &&
                               (inner[0x28] & 0x80) && prey) {
                        if (hooks->try_to_eat_animal.fn)
                            hooks->try_to_eat_animal.fn(hooks->try_to_eat_animal.ctx, 
                                member, cell, prey, prey_cell,
                                prey_species,
                                prey_dir_outer);
                    } else if (s->food_ok_not && s->nabes_plant &&
                               plant_edible &&
                               (inner[0x28] & 0x40) && plant &&
                               (CellLayerView_get(&layers->plant_cell, plant_cell2) &
                                0x60) != 0x20) {
                        if (hooks->eat_a_plant.fn)
                            hooks->eat_a_plant.fn(hooks->eat_a_plant.ctx, member, cell, plant,
                                              plant_cell2,
                                              plant_species);
                        inner[0x36] = 5;
                        if (!s->water_ok_not) inner[0x39] = 1;
                    } else if (s->food_ok_not && s->nabes_seed &&
                               (inner[0x28] & 4)) {
                        if (hooks->eat_a_seed.fn)
                            hooks->eat_a_seed.fn(hooks->eat_a_seed.ctx, member, cell);
                        inner[0x36] = 5;
                        if (!s->water_ok_not) inner[0x39] = 1;
                    } else if (s->food_ok_not && s->nabes_plant &&
                               approach && plant_edible &&
                               (inner[0x28] & 0x10) && plant &&
                               (plant[8] & 8) &&
                               (plant[0x22] & 0x0c) == 4) {
                        if (hooks->eat_fruit.fn)
                            hooks->eat_fruit.fn(hooks->eat_fruit.ctx, member, cell, plant,
                                            plant_species);
                        inner[0x36] = 5;
                        if (!s->water_ok_not) inner[0x39] = 1;
                    } else if (s->food_ok_not && action == 8) {
                        approach_move = true;
                    } else if (s->food_ok_not && s->nabes_plant &&
                               approach && plant_edible &&
                               (inner[0x28] & 0x20) && plant &&
                               (CellLayerView_get(&layers->plant_cell, plant_cell2) &
                                0x60) == 0x40) {
                        if (hooks->try_eating_nectar.fn)
                            hooks->try_eating_nectar.fn(hooks->try_eating_nectar.ctx, 
                                member, cell, plant, plant_species);
                    } else if (s->food_ok_not == 0 ||
                               !(inner[0x28] & 8)) {
                        if (s->food_danger &&
                            s->nabes_my_species && action != 6 &&
                            mate_cell_valid && !mate_fetched) {
                            mate = fetch_mate(s, hooks, mate_cell,
                                              species);
                            mate_fetched = true;
                        }
                        if (!s->food_danger || !s->nabes_my_species ||
                            action == 6 || !mate) {
                            if (can_move &&
                                (s->water_ok_not || s->food_ok_not ||
                                 action == 1)) {
                                approach_move = true;
                            } else if ((!can_move ||
                                        s->water_ok_not) ||
                                       (s->food_ok_not ||
                                        word_at(inner, 4) != 0 ||
                                        ((uint16_t)(
                                             SimRng_random(rng)) &
                                         0x7f) >=
                                            ((inner[0x1e] & 0x0f) *
                                             8))) {
                                inner[0x36] = 0;
                            } else {
                                wander = true;
                            }
                        } else {
                            uint16_t roll =
                                (uint16_t)(
                                    SimRng_random(rng)) &
                                0x7f;
                            // Threshold verified in disassembly
                            // (2:0x9575): ((mate[0x24]&0xf0) +
                            // (member[0x24]&0xf0)) >> 2.
                            uint16_t thresh =
                                (uint16_t)(
                                    ((mate[0x24] & 0xf0) +
                                     (member[0x24] & 0xf0)) >>
                                    2);
                            bool shared = false;
                            if (roll < thresh && species) {
                                uint8_t* mate_inner =
                                    hooks->inner_of.fn
                                        ? hooks->inner_of.fn(hooks->inner_of.ctx, mate)
                                        : NULL;
                                if (get_genome_dist2(member, inner,
                                                     mate,
                                                     mate_inner) <
                                    (species[0x3ed] >> 2)) {
                                    if (hooks->share_food.fn)
                                        hooks->share_food.fn(hooks->share_food.ctx, member,
                                                         mate,
                                                         species);
                                    shared = true;
                                }
                            }
                            inner[0x36] = shared ? 6 : 8;
                        }
                    } else {
                        if (hooks->eat_filter_food.fn)
                            hooks->eat_filter_food.fn(hooks->eat_filter_food.ctx, member, cell, x, y);
                        if (!s->water_ok_not) inner[0x39] = 1;
                    }
                } else {
                    set_word_at(member, 0x0c,
                                (uint16_t)(
                                    member[0x1c] << 8));
                    inner[0x36] = 3;
                    if (!s->water_ok_not) inner[0x39] = 1;
                }
            } else {
                if (hooks->try_for_sex.fn)
                    hooks->try_for_sex.fn(hooks->try_for_sex.ctx, member, cell, x, y, species,
                                      mate);
                inner[0x36] = 2;
            }
        } else {
            flee_move = true;
        }
    }
    // Mouse / drive override (headless: hook decides).
    bool override_done = false;
    if (s->life_ops_tool == 6 && s->life_ops_tool_on != 0 &&
        hooks->mouse_override.fn) {
        if (hooks->mouse_override.fn(hooks->mouse_override.ctx, member, inner, species)) {
            wander = approach_move = flee_move = false;
            override_done = true;
        }
    }
    if (!override_done && s->drive_hilite_orgot != 0 &&
        s->hilite_orgot == member) {
        static const uint8_t kDriveDir[5] = {0, 7, 3, 5, 1};
        if (s->drive_hilite_orgot >= 1 && s->drive_hilite_orgot <= 4) {
            inner[0x38] = kDriveDir[s->drive_hilite_orgot];
            inner[0x36] = 0x0c;
            if (hooks->do_animal_move_nrg.fn)
                hooks->do_animal_move_nrg.fn(hooks->do_animal_move_nrg.ctx, cell, member, x, y,
                                         species_index);
            wander = approach_move = flee_move = false;
            override_done = true;
        }
    }
    if (!override_done) {
        if (!wander) {
            if (!approach_move) {
                if (flee_move) {
                    if (flee) inner[0x38] = flee_dir;
                    energy_move(hooks, cell, member, x, y, species_index);
                    inner[0x36] = 1;
                }
            } else {
                if (!s->water_ok_not && !s->water_danger) {
                    if (action == 9 && (approach || flee2))
                        inner[0x39] = 0;
                    if (!approach || inner[0x2c] <= inner[0x39]) {
                        if (!flee2 || s->food_danger) {
                            if (energy_turn_chance(inner, rng)) {
                                if (flee2) {
                                    inner[0x38] = flee2_dir;
                                    inner[0x36] = 10;
                                } else if (approach) {
                                    inner[0x38] = approach_dir;
                                    inner[0x36] = 10;
                                } else {
                                    if (hooks->set_turn_direction.fn)
                                        hooks->set_turn_direction.fn(hooks->set_turn_direction.ctx, 
                                            member, inner);
                                    inner[0x36] = 9;
                                }
                            }
                        } else {
                            inner[0x38] = flee2_dir;
                            inner[0x36] = 10;
                        }
                    } else {
                        inner[0x38] = approach_dir;
                        inner[0x36] = 10;
                    }
                } else if (energy_turn_chance(inner, rng)) {
                    if (hooks->set_turn_direction.fn)
                        hooks->set_turn_direction.fn(hooks->set_turn_direction.ctx, member, inner);
                    inner[0x36] = 9;
                }
                energy_move(hooks, cell, member, x, y, species_index);
                if ((s->food_ok_not || s->water_ok_not) &&
                    inner[0x39] != 0xff)
                    inner[0x39] =
                        (uint8_t)(inner[0x39] + 1);
            }
        } else if (sex) {
            inner[0x38] = sex_dir;
        } else {
            if (energy_turn_chance(inner, rng)) {
                if (!flee2) {
                    if (!approach) {
                        if (hooks->set_turn_direction.fn)
                            hooks->set_turn_direction.fn(hooks->set_turn_direction.ctx, member, inner);
                    } else {
                        inner[0x38] = approach_dir;
                    }
                } else {
                    inner[0x38] = flee2_dir;
                }
            }
            energy_move(hooks, cell, member, x, y, species_index);
            inner[0x36] = 11;
        }
    }
    CellLayerView_or_bits(&layers->cell_lo, cell, 2);
    int32_t spent = (int32_t)((int64_t)(min_word) -
                              ((int64_t)s->available_nrg << scale));
    set_word_at(member, 0x0c,
                w16(word_at(member, 0x0c) -
                    (uint32_t)(spent)));
    set_word_at(member, 0x10,
                w16(word_at(member, 0x10) -
                    (uint32_t)(spent)));
    (void)mate_cell;
}

// --- Session 6 lifts (action bodies) ---------------------------------

// 32-bit helper semantics: __aFuldiv/__aFNauldiv unsigned,
// __aFldiv signed, __aFlmul/__aFNalmul low 32 bits.  Division by
// zero faults in the original; guarded to 0 (flagged deviation,
// unreachable on shipped data: denominators are value/weight+1/
// real-weight with zero replaced by 1 at the call sites).
static uint32_t uldiv32(uint32_t a, uint32_t b) {
    return b == 0 ? 0 : a / b;
}
static int32_t ldiv32(int32_t a, int32_t b) {
    if (b == 0) return 0;
    if (a == INT32_MIN && b == -1) return INT32_MIN;
    return a / b;
}
static uint32_t shl32_byte(uint32_t v, uint8_t count) {
    for (int i = 0; i < count; ++i) v <<= 1;
    return v;
}
static uint32_t shr32_byte(uint32_t v, uint8_t count) {
    for (int i = 0; i < count; ++i) v >>= 1;
    return v;
}

// Food-value scale shared by the eat bodies: 0x50 shifted left
// (exp + extra) times as a 32-bit pair (byte-count loop).
static uint32_t food_value(uint8_t exp, uint8_t extra) {
    return shl32_byte(0x50u, (uint8_t)(exp + extra));
}
// Scaled need: ((cap<<8 - word) << 5) / value * (weight + 1),
// all 32-bit (unsigned divide, low-word multiply).
static uint32_t scaled_need(const uint8_t* member,
                          size_t cap_off, size_t word_off,
                          uint32_t value) {
    uint32_t diff = (uint32_t)(
        ((uint32_t)(member[cap_off]) << 8) -
        word_at(member, word_off));
    uint32_t q = uldiv32(diff << 5, value);
    return q * ((uint32_t)(word_at(member, 0x0e)) + 1);
}
// Gain when the whole source is consumed: (avail >> 5) * value /
// (weight + 1), low word added to the food/water word by callers.
static uint16_t full_gain(const uint8_t* member,
                        uint32_t avail, uint32_t value) {
    uint32_t gain = uldiv32(
        (avail >> 5) * value,
        (uint32_t)(word_at(member, 0x0e)) + 1);
    return w16(gain);
}
static void add_word(uint8_t* p, size_t off, uint16_t v) {
    set_word_at(p, off, w16(word_at(p, off) + v));
}
// Predation statistic: i32 at species+0xc6+eater*4, incremented.
static void pred_stat(uint8_t* species, int16_t eater) {
    if (!species || eater < 0 || eater >= 32) return;
    size_t off = 0xc6 + (size_t)(eater) * 4;
    set_i32(species, off, (int32_t)((uint32_t)i32_at(species, off) + 1u));
}
static void death_extra(EngineLoopState *s, uint8_t* species,
                 int16_t cause, int16_t extra,
                 const EngineLoopHooks *hooks) {
    s->death_extra = extra;
    call_death(species, cause, hooks);
    s->death_extra = 0;
}
static void kill_bones(EngineLoopState *s, uint8_t* species,
                uint8_t* member, int32_t cell, bool is_plant,
                const CellLayers *layers, uint8_t** plant_ptrs,
                size_t plant_ptrs_size, bool make_bones,
                const EngineLoopHooks *hooks) {
    s->kill_make_bones = make_bones;
    s->kill_sound = true;
    call_kill(s, species, member, cell, is_plant, layers, plant_ptrs,
              plant_ptrs_size, hooks);
    s->kill_make_bones = true;
}
// _PlaceOneOrgot 3:0x8a42 inline (lifted in sim_two.cpp; here the
// layers are views): cell byte = index|0x80, proto population +4
// (and seed count +8 for plants) incremented, cell_lo low bits = 4.
static void place_one(EngineLoopState *s, int32_t cell, bool is_plant,
               int16_t index, uint8_t* species,
               const CellLayers *layers) {
    (void)s;
    uint8_t byte = (uint8_t)(index | 0x80);
    if (is_plant)
        CellLayerView_set(&layers->plant_cell, cell, byte);
    else
        CellLayerView_set(&layers->animal_cell, cell, byte);
    if (species) {
        set_i32(species, 4, (int32_t)((uint32_t)i32_at(species, 4) + 1u));
        if (is_plant) set_i32(species, 8, (int32_t)((uint32_t)i32_at(species, 8) + 1u));
    }
    CellLayerView_set(&layers->cell_lo, 
        cell, (uint8_t)(
                  (CellLayerView_get(&layers->cell_lo, cell) & 0xfc) | 4));
}
// _BringOrgotToLife 3:0x850a: alive byte = 1 (+0x10 seed bit for
// plants), ID from proto+0x1c counter (incremented; -1 wraps to
// the 1/0 reset), global populations, census words for animals,
// pollen forgotten, animal inner cleared / fathers forgotten.
// count_pop is the original param_5 (1 at birth/seed call sites).
static void bring_orgot_to_life(EngineLoopState *s, uint8_t* member,
                         uint8_t* species, bool is_animal,
                         const EngineLoopHooks *hooks) {
    member[8] = 1;
    if (species) {
        int32_t id = i32_at(species, 0x1c);
        set_i32(member, 4, id);
        if (id == -1)
            set_i32(species, 0x1c, 1);
        else /* unsigned wrap: id+1 overflowed at INT32_MAX */
            set_i32(species, 0x1c, (int32_t)((uint32_t)id + 1u));
    }
    s->world_population = (int32_t)((uint32_t)s->world_population + 1u);
    if (hooks->forget_pollen.fn) hooks->forget_pollen.fn(hooks->forget_pollen.ctx, member);
    if (is_animal) {
        uint8_t* inner =
            hooks->inner_of.fn ? hooks->inner_of.fn(hooks->inner_of.ctx, member) : NULL;
        if (inner) memset(inner, 0, 58);
        set_i32(member, 0, 1);  // inner marker (port model)
        if (species) {
            size_t c1 = 0x318 +
                (size_t)(species[0x3e1]) * 2;
            size_t c2 = 0x1ec +
                (size_t)(species[0x3e0]) * 2;
            if (c1 + 2 <= 1012)
                set_word_at(species, c1, w16(word_at(species, c1) + 1));
            if (c2 + 2 <= 1012)
                set_word_at(species, c2, w16(word_at(species, c2) + 1));
        }
        s->animal_population = (int32_t)((uint32_t)s->animal_population + 1u);
    } else {
        if (hooks->forget_fathers_member.fn)
            hooks->forget_fathers_member.fn(hooks->forget_fathers_member.ctx, member);
        s->plant_population = (int32_t)((uint32_t)s->plant_population + 1u);
        member[8] = (uint8_t)(member[8] | 0x10);
    }
}
// _ComputeBaselineEnergy 2:0x6f24: inner+0x14 word.
// Session 58: exported for the Animal Genome Energy bar
// (_win_DrawAnimalGenomeWindow 8:0x642e recomputes it on the
// scratch member every draw).
void compute_baseline_energy(uint8_t* member,
                             uint8_t* inner) {
    uint32_t base =
        ((uint32_t)(inner[0x1f]) + inner[0x2a] +
         member[0x22]) *
        4;
    {
        static const uint8_t kBits[6] = {0x20, 0x40, 0x80, 0x10, 0x08, 0x04};
        for (int bi = 0; bi < 6; ++bi)
            if (inner[0x28] & kBits[bi]) base += 300;
    }
    uint32_t v = (base + 600) << 4;
    uint16_t size_diff =
        w16(word_at(member, 0x12) - word_at(inner, 0x12));
    uint32_t divisor;
    if (size_diff < 0xd) divisor = 7;
    else if (size_diff < 0x1a) divisor = 0xd;
    else if (size_diff < 0x33) divisor = 0x18;
    else if (size_diff < 0x65) divisor = 0x28;
    else if (size_diff < 0xc9) divisor = 0x3f;
    else if (size_diff < 0x191) divisor = 0x5d;
    else if (size_diff < 0x321) divisor = 0x78;
    else if (size_diff < 0x641) divisor = 0x84;
    else divisor = 0x91;
    uint32_t result = uldiv32(v, divisor) * 5;
    // Original: -1 when the multiply's high word is nonzero.
    if ((uldiv32(v, divisor) * 5ull) >> 32) result = 0xffffffffu;
    set_word_at(inner, 0x14, w16(result));
}
static uint8_t* inner_of(const EngineLoopHooks *hooks,
                       uint8_t* member) {
    return hooks->inner_of.fn ? hooks->inner_of.fn(hooks->inner_of.ctx, member) : NULL;
}
static void touch_up(EngineLoopState *s, uint8_t* member,
              uint8_t* inner, SimRng *rng) {
    (void)s;
    DisasterState ds;  // create_* flags default 0 in the port model
    DisasterState_init(&ds);
    touch_up_mutant_genes(member, inner, &ds, rng);
}


int16_t get_24_bit_percent(SimRng *rng, uint32_t threshold) {
    uint32_t r1 = (uint16_t)(SimRng_random(rng));
    uint32_t r2 = (uint16_t)(SimRng_random(rng)) & 0xff;
    uint32_t hi = threshold >> 16;
    uint32_t lo = threshold & 0xffff;
    if (hi < r2 || (hi <= r2 && lo < r1)) return 0;
    return 1;
}

void set_turn_direction(EngineLoopState *s, uint8_t* inner,
                        SimRng *rng) {
    (void)s;
    if (!inner) return;
    // DGROUP:0x464 turn-magnitude word tables [gene&3][QRandom&7].
    static const int16_t kTurn[4][8] = {
        {0, 1, 1, 1, 0, 1, 1, 1},
        {1, 1, 2, 1, 1, 2, 0, 2},
        {1, 1, 2, 3, 1, 1, 2, 3},
        {2, 3, 2, 3, 1, 3, 2, 3}};
    if (inner[0x39] == 0xff) {
        uint16_t roll =
            (uint16_t)(SimRng_q_random(rng)) & 0xff;
        if (inner[0x2c] < roll) {
            inner[0x38] = (uint8_t)(
                (uint16_t)(SimRng_q_random(rng)) & 7);
            return;
        }
    }
    int16_t turn = kTurn[inner[0x2b] & 3]
                             [(uint16_t)(
                                  SimRng_q_random(rng)) &
                              7];
    uint8_t sense = inner[0x2b] & 0x0c;
    if (sense == 0x0c) {
        if (inner[0x2b] & 0x80) {
            turn = (int16_t)(-turn);
            inner[0x2b] &= 0x7f;
        } else {
            inner[0x2b] |= 0x80;
        }
    } else if (sense == 0 ||
               (sense == 8 &&
                ((uint16_t)(SimRng_q_random(rng)) & 1))) {
        turn = (int16_t)(-turn);
    }
    inner[0x38] =
        (uint8_t)((turn + inner[0x38]) & 7);
}

void eat_a_plant(EngineLoopState *s, uint8_t* member,
                 uint8_t* plant, int32_t plant_cell,
                 int16_t plant_species_index,
                 const CellLayers *layers, uint8_t** plant_ptrs,
                 size_t plant_ptrs_size, SimRng *rng,
                 const EngineLoopHooks *hooks) {
    (void)rng;
    if (!member || !plant) return;
    uint32_t value = food_value(s->plant_food_value_exp, 5);
    uint32_t need = scaled_need(member, 0x1c, 0x0c, value);
    uint32_t water_need = scaled_need(member, 0x1d, 0x10, value);
    uint32_t avail = (uint32_t)(
        get_the_real_weight(plant, false) << 5);
    if (avail == 0) avail = 1;
    uint8_t* species = hooks->get_plant_species.fn
                                ? hooks->get_plant_species.fn(hooks->get_plant_species.ctx, 
                                      plant_species_index)
                                : NULL;
    uint32_t water_gain;
    if (need < avail) {
        set_word_at(member, 0x0c,
                    (uint16_t)(member[0x1c] << 8));
        // Shrink the plant proportionally (size, then health).
        set_word_at(plant, 0x14,
                    w16(word_at(plant, 0x14) -
                        w16(uldiv32(word_at(plant, 0x14) * need,
                                    avail))));
        set_word_at(plant, 0x0e,
                    w16(word_at(plant, 0x0e) -
                        w16(uldiv32(word_at(plant, 0x0e) * need,
                                    avail))));
        pred_stat(species, s->sim_tick_species_index);
        water_gain = uldiv32((word_at(plant, 0x10) >> 6) * need,
                             avail);
    } else {
        add_word(member, 0x0c, full_gain(member, avail, value));
        water_gain = word_at(plant, 0x10) >> 6;
        death_extra(s, species, 4, s->sim_tick_species_index, hooks);
        kill_bones(s, species, plant, plant_cell, true, layers,
                   plant_ptrs, plant_ptrs_size, false, hooks);
    }
    if (water_need < water_gain) {
        set_word_at(member, 0x10,
                    (uint16_t)(member[0x1d] << 8));
    } else {
        add_word(member, 0x10,
                 full_gain(member, water_gain << 5, value));
    }
}

void eat_fruit(EngineLoopState *s, uint8_t* member,
               uint8_t* plant, int16_t plant_species_index,
               SimRng *rng, const EngineLoopHooks *hooks) {
    if (!member || !plant) return;
    uint32_t value = food_value(s->fruit_food_value_exp, 5);
    uint32_t need = scaled_need(member, 0x1c, 0x0c, value);
    uint32_t avail = (uint32_t)(
        get_the_real_weight(plant, false) << 5);
    bool clear_fruit = true;
    if (need < avail) {
        set_word_at(member, 0x0c,
                    (uint16_t)(member[0x1c] << 8));
        if (avail == 0) avail = 1;
        uint16_t roll =
            (uint16_t)(SimRng_random(rng)) & 0x7f;
        uint32_t ratio = uldiv32(need << 7, avail);
        if (ratio <= 0xffff && ratio <= roll) clear_fruit = false;
    } else {
        add_word(member, 0x0c, full_gain(member, avail, value));
    }
    if (clear_fruit) plant[8] &= 0xf7;
    uint8_t* species = hooks->get_plant_species.fn
                                ? hooks->get_plant_species.fn(hooks->get_plant_species.ctx, 
                                      plant_species_index)
                                : NULL;
    pred_stat(species, s->sim_tick_species_index);
    if ((member[8] & 0x30) == 0) {
        s->give_pollen_mode = 1;
        if (hooks->give_seed_or_pollen.fn)
            hooks->give_seed_or_pollen.fn(hooks->give_seed_or_pollen.ctx, member, plant);
        uint8_t* inner = s->sim_tick_animal_ptr;
        if (inner)
            inner[0x37] =
                (uint8_t)(plant_species_index);
    }
}

void try_eating_nectar(EngineLoopState *s, uint8_t* member,
                       uint8_t* plant,
                       int16_t plant_species_index,
                       const CellLayers *layers, SimRng *rng,
                       const EngineLoopHooks *hooks) {
    (void)layers;
    if (!member || !plant) return;
    uint8_t* inner = s->sim_tick_animal_ptr;
    if ((plant[8] & 2) == 0) {
        if (inner) inner[0x36] = 8;
    } else {
        uint32_t value =
            food_value(s->nectar_food_value_exp, 4);
        uint32_t need = scaled_need(member, 0x1c, 0x0c, value);
        uint32_t avail = (uint32_t)(
            get_the_real_weight(plant, false) << 5);
        bool clear_nectar = false;
        if (need < avail) {
            set_word_at(member, 0x0c,
                        (uint16_t)(member[0x1c]
                                                   << 8));
            if (avail == 0) avail = 1;
            uint16_t roll =
                (uint16_t)(SimRng_random(rng)) & 0x7f;
            uint32_t ratio = uldiv32(need << 7, avail);
            if (ratio > 0xffff || roll < ratio) clear_nectar = true;
        } else {
            add_word(member, 0x0c, full_gain(member, avail, value));
            clear_nectar = true;
        }
        if (clear_nectar) plant[8] &= 0xfd;
        uint8_t* species = hooks->get_plant_species.fn
                                    ? hooks->get_plant_species.fn(hooks->get_plant_species.ctx, 
                                          plant_species_index)
                                    : NULL;
        pred_stat(species, s->sim_tick_species_index);
        if (inner) {
            inner[0x36] = 5;
            if (s->water_ok_not == 0) inner[0x39] = 1;
        }
    }
    // Pollination tail (runs on both paths).
    if ((member[8] & 0x10) && (plant[0x22] & 0x80)) {
        uint8_t* pollen = hooks->pollen_of_any.fn
                                   ? hooks->pollen_of_any.fn(hooks->pollen_of_any.ctx, member)
                                   : NULL;
        uint8_t* species = hooks->get_plant_species.fn
                                    ? hooks->get_plant_species.fn(hooks->get_plant_species.ctx, 
                                          plant_species_index)
                                    : NULL;
        try_animal_pollination(s, pollen, plant, species, rng,
                               hooks);
        member[8] &= 0xef;
    }
    if ((plant[0x22] & 0xc0) == 0x40 ||
        (plant[0x22] & 0xc0) == 0xc0) {
        s->give_pollen_mode = 2;
        if (hooks->give_seed_or_pollen.fn)
            hooks->give_seed_or_pollen.fn(hooks->give_seed_or_pollen.ctx, member, plant);
    }
}

void eat_a_seed(EngineLoopState *s, uint8_t* member,
                int32_t cell, const CellLayers *layers,
                uint8_t** plant_ptrs,
                size_t plant_ptrs_size, SimRng *rng,
                const EngineLoopHooks *hooks) {
    if (!member) return;
    uint8_t* inner = s->sim_tick_animal_ptr;
    uint8_t preferred = inner ? inner[0x38] : 0;
    int dir = choose_nabes_direction(s->nabes_seed, preferred, rng);
    if (dir < 0) return;
    int32_t seed_cell = cell + direction_cell_offset(s, dir);
    uint8_t* seed = NULL;
    if (plant_ptrs && seed_cell >= 0 &&
        (size_t)(seed_cell) < plant_ptrs_size)
        seed = plant_ptrs[seed_cell];
    if (!seed) return;  // original dereferences; guarded
    int16_t plant_index = (int16_t)(
        CellLayerView_get(&layers->plant_cell, seed_cell) & 0x1f);
    uint8_t* species = hooks->get_plant_species.fn
                                ? hooks->get_plant_species.fn(hooks->get_plant_species.ctx, plant_index)
                                : NULL;
    uint32_t value = food_value(s->seeds_food_value_exp, 10);
    uint32_t need = scaled_need(member, 0x1c, 0x0c, value);
    uint32_t avail =
        (uint32_t)(word_at(seed, 0x0e)) << 5;
    if (need < avail) {
        set_word_at(member, 0x0c,
                    (uint16_t)(member[0x1c] << 8));
    } else {
        uint32_t gain = uldiv32(
            (word_at(seed, 0x0e) & 0x7ff) * value,
            (uint32_t)(word_at(member, 0x0e)) + 1);
        add_word(member, 0x0c, w16(gain));
    }
    pred_stat(species, s->sim_tick_species_index);
    kill_bones(s, species, seed, seed_cell, true, layers, plant_ptrs,
               plant_ptrs_size, false, hooks);
}

void eat_filter_food(EngineLoopState *s, uint8_t* member,
                     int32_t x, int32_t y,
                     const CellLayers *layers, SimRng *rng,
                     const EngineLoopHooks *hooks) {
    (void)rng;
    (void)hooks;
    if (!member) return;
    uint32_t value = food_value(s->filter_food_value_exp, 2);
    uint32_t need = scaled_need(member, 0x1c, 0x0c, value);
    int32_t cell = (int32_t)(
        shl32_byte((uint32_t)(y | 1), s->cols_exp) +
        (uint32_t)(x | 1));
    uint8_t old = CellLayerView_get(&layers->cell_lo, cell);
    uint32_t krill = old & 0x38;
    uint32_t avail = krill << 5;
    uint8_t remaining;
    uint8_t* inner = s->sim_tick_animal_ptr;
    if (need < avail) {
        set_word_at(member, 0x0c,
                    (uint16_t)(member[0x1c] << 8));
        uint32_t denom = avail == 0 ? 1 : avail;
        uint8_t consumed =
            (uint8_t)(uldiv32(krill * need, denom));
        remaining = (uint8_t)(krill - consumed);
        if (inner) inner[0x36] = 5;
    } else {
        uint32_t gain = uldiv32(
            krill * value,
            (uint32_t)(word_at(member, 0x0e)) + 1);
        add_word(member, 0x0c, w16(gain));
        remaining = 0;
        if (inner) inner[0x36] = 8;
    }
    if (s->sim_tick_species_index >= 0 &&
        s->sim_tick_species_index < 32)
        s->krill_pred_stats[s->sim_tick_species_index] =
            (int32_t)((uint32_t)
                      s->krill_pred_stats[s->sim_tick_species_index]
                      + 1u); /* 32-bit wrap, as original */
    CellLayerView_set(&layers->cell_lo, cell, (uint8_t)(
                                 (old & 0xc7) | (remaining & 0x38)));
}

static uint32_t animal_strength(uint8_t *m, uint8_t *in) {
    uint32_t v = ((uint32_t)(in[0x2a]) + 0x40) * word_at(m, 0x0e);
    uint32_t health = word_at(m, 0x0a);
    uint32_t factor = m[0x1e] == 0 ? health : health / m[0x1e];
    return v * factor;
}
static void feed_winner(uint8_t *m, uint32_t need, uint32_t avail,
                        uint32_t value) {
    if (need < avail)
        set_word_at(m, 0x0c, (uint16_t)(m[0x1c] << 8));
    else
        add_word(m, 0x0c, full_gain(m, avail, value));
}

void try_to_eat_animal(EngineLoopState *s, uint8_t* member,
                       int32_t cell, uint8_t* prey,
                       int32_t prey_cell,
                       int16_t prey_species_index, uint8_t dir,
                       const CellLayers *layers, SimRng *rng,
                       const EngineLoopHooks *hooks) {
    (void)rng;
    if (!member || !prey) return;
    uint8_t* inner = s->sim_tick_animal_ptr;
    uint8_t* prey_inner = inner_of(hooks, prey);
    if (!inner || !prey_inner) return;
    uint32_t atk = animal_strength(member, inner);
    uint32_t def = animal_strength(prey, prey_inner);
    if ((atk >> 1) < def) return;
    bool attacker_dies = false, prey_dies = false;
    if ((atk >> 3) < def) {
        uint32_t ratio = uldiv32(atk, def == 0 ? 1 : def);
        size_t idx = ratio < 8 ? ratio : 7;  // ratio is 2..7
        int32_t atk_health =
            (int32_t)(word_at(member, 0x0a)) -
            s->a_loss[idx];
        if (atk_health <= 0)
            attacker_dies = true;
        else
            set_word_at(member, 0x0a, w16((uint32_t)atk_health));
        int32_t prey_health =
            (int32_t)(word_at(prey, 0x0a)) -
            s->d_loss[idx];
        if (prey_health > 0) {
            set_word_at(prey, 0x0a, w16((uint32_t)prey_health));
        } else {
            prey_dies = true;
        }
    } else {
        prey_dies = true;
    }
    bool attacker_wins = !attacker_dies && prey_dies;
    bool prey_wins = attacker_dies && !prey_dies;
    if (attacker_wins || prey_wins) {
        uint8_t* winner = attacker_wins ? member : prey;
        uint8_t* loser = attacker_wins ? prey : member;
        uint32_t value =
            food_value(s->animal_food_value_exp, 10);
        uint32_t need = scaled_need(winner, 0x1c, 0x0c, value);
        uint32_t water_need =
            scaled_need(winner, 0x1d, 0x10, value);
        uint32_t avail = (uint32_t)(
            get_the_real_weight(loser, true) << 5);
        if (avail == 0) avail = 1;
        uint32_t water_gain =
            uldiv32((word_at(loser, 0x10) >> 6) * need, avail);
        if (water_need < water_gain) {
            set_word_at(winner, 0x10,
                        (uint16_t)(winner[0x1d]
                                                   << 8));
        } else {
            add_word(winner, 0x10,
                     full_gain(winner, water_gain << 5, value));
        }
        if (attacker_wins) {
            feed_winner(member, need, avail, value);
            inner[0x36] = 5;
            if (s->water_ok_not == 0) inner[0x39] = 1;
        } else if ((prey_inner[0x28] & 0x80) == 0) {
            prey_inner[0x36] = 7;
        } else {
            feed_winner(prey, need, avail, value);
            prey_inner[0x36] = 5;
        }
    } else if (!attacker_dies && !prey_dies) {
        inner[0x36] = 7;
        prey_inner[0x36] = 7;
        prey_inner[0x38] =
            (uint8_t)((dir + 4) & 7);
    }
    if (attacker_dies) {
        uint8_t* species = hooks->get_animal_species.fn
                                    ? hooks->get_animal_species.fn(hooks->get_animal_species.ctx, 
                                          s->sim_tick_species_index)
                                    : NULL;
        int16_t cause = (prey_inner[0x28] & 0x80) ? 4 : 5;
        death_extra(s, species, cause, prey_species_index, hooks);
        kill_bones(s, species, member, cell, false, layers, NULL,
                   0, true, hooks);
    }
    if (prey_dies) {
        uint8_t* species = hooks->get_animal_species.fn
                                    ? hooks->get_animal_species.fn(hooks->get_animal_species.ctx, 
                                          prey_species_index)
                                    : NULL;
        death_extra(s, species, 4, s->sim_tick_species_index, hooks);
        kill_bones(s, species, prey, prey_cell, false, layers,
                   NULL, 0, true, hooks);
    }
}

void share_food_transfer(uint8_t* member, uint8_t* mate,
                         const EngineLoopHooks *hooks) {
    if (!member || !mate) return;
    uint8_t* mate_inner = inner_of(hooks, mate);
    if (!mate_inner) return;
    /* _TryToMoochFood 2:0xae68: surplus and need are 32-bit
     * differences of zero-extended words (sub/sbb at
     * 2:0xae7d/2:0xaea9), not 16-bit truncations. */
    int32_t surplus = (int32_t)(word_at(mate, 0x0c)) -
                      (int32_t)(word_at(mate_inner, 0x0a));
    if (surplus <= 0) return;
    int32_t need = (int32_t)((uint32_t)(member[0x1c]) << 8) -
                   (int32_t)(word_at(member, 0x0c));
    /* Divisor is _ChangeShortZeroToOne(member weight) cwd
     * sign-extended (2:0xaeb5); ratio 0 is clamped to 1
     * (2:0xaef1). */
    int16_t member_weight = (int16_t)(word_at(member, 0x0e));
    if (member_weight == 0) member_weight = 1;
    uint32_t ratio = uldiv32(
        (uint32_t)(word_at(mate, 0x0e)) << 5,
        (uint32_t)((int32_t)(member_weight)));
    if (ratio == 0) ratio = 1;
    /* __aFulmul 32-bit wrap; signed 32-bit comparison against
     * need<<5 (2:0xaf0b/2:0xaf2d). */
    int32_t scaled = (int32_t)(ratio * (uint32_t)(surplus));
    int32_t need_scaled = (int32_t)((uint32_t)(need) << 5);
    if (scaled > need_scaled) {
        set_word_at(member, 0x0c,
                    (uint16_t)(member[0x1c] << 8));
        int32_t take = ldiv32(need_scaled, (int32_t)(ratio));
        set_word_at(mate, 0x0c,
                    w16((uint32_t)(word_at(mate, 0x0c) - w16((uint32_t)take))));
    } else {
        set_word_at(mate, 0x0c, word_at(mate_inner, 0x0a));
        add_word(member, 0x0c, w16((uint32_t)(scaled >> 5)));
    }
}

bool do_animal_move_nrg(EngineLoopState *s, int32_t cell,
                        uint8_t* member, int32_t x,
                        int32_t y, int16_t species_index,
                        const CellLayers *layers, SimRng *rng,
                        const EngineLoopHooks *hooks) {
    uint8_t* inner = s->sim_tick_animal_ptr;
    if (!member || !inner) return false;
    uint8_t start_dir =
        s->nabes_edge == 0
            ? inner[0x38]
            : (uint8_t)(
                  (uint16_t)(SimRng_q_random(rng)) & 7);
    // DGROUP:0xaa retry offsets; DGROUP:0x3ee animal-cell addends.
    static const int8_t kRetry[8] = {1, -1, 2, -2,
                                              3, -3, 4, 4};
    static const uint8_t kCellAdd[8] = {32, 0, 0, 0,
                                                 0, 32, 32, 32};
    /* Session 15 perf: mode is only ever set inside the
     * nabes_no_animal & bit test, so with no animal-free
     * neighbour all 8 attempts fail with no side effects (dir is
     * local; the edge start_dir RNG draw above is preserved).
     * This is the common case on a saturated map. */
    if (s->nabes_no_animal == 0) return false;
    uint8_t dir = start_dir;
    int32_t mode = 0;
    int32_t new_cell = cell;
    uint32_t avail =
        (uint32_t)(s->available_nrg);
    for (int attempt = 0; attempt < 8; ++attempt) {
        mode = 0;
        uint8_t bit =
            s->direction_bit_table[dir & 7];
        if (s->nabes_no_animal & bit) {
            uint8_t genes = s->sim_tick_move_gene_bits;
            bool fly = (genes & 8) &&
                       avail > (uint32_t)(s->fly_cost);
            if (fly) {
                if (s->tall_walls == 0 || (s->nabes_empty & bit))
                    mode = 1;
            } else if (s->nabes_empty & bit) {
                if ((genes & 1) && (bit & s->nabes_higher_alt &
                                    s->nabes_land) &&
                    (uint32_t)(s->walk_up_cost) <=
                        avail) {
                    mode = 5;
                } else if ((genes & 1) &&
                           (bit & s->nabes_not_cliff_alt &
                            s->nabes_land) &&
                           (uint32_t)(s->walk_cost) <=
                               avail) {
                    mode = 2;
                } else if ((genes & 4) && (s->nabes_water & bit) &&
                           (uint32_t)(s->swim_cost) <=
                               avail) {
                    mode = 4;
                } else if ((genes & 2) &&
                           (((s->nabes_plant & bit) &&
                             !(s->nabes_seed & bit)) ||
                            (bit & s->nabes_cliff_alt &
                             s->nabes_land)) &&
                           (uint32_t)(s->climb_cost) <=
                               avail) {
                    mode = 3;
                }
            }
        }
        if (mode != 0) {
            new_cell = cell + direction_cell_offset(s, dir & 7);
            if (s->nabes_edge != 0) {
                int32_t nx = s->cols > 0 ? new_cell % s->cols : 0;
                int32_t ny = s->cols > 0 ? new_cell / s->cols : 0;
                /* _DoAnimalMoveNRG 2:0xb307: gColsM1 > nx and
                 * gRowsM1 > ny, both strict (as in _TryBirth);
                 * nx == cols_m1 (rightmost column) is rejected
                 * when the current cell is on an edge. */
                bool valid = new_cell > 0 &&
                             new_cell < s->num_cells && nx > 0 &&
                             nx < s->cols_m1 && ny > 0 &&
                             ny < s->rows_m1;
                if (!valid) mode = 0;
            }
        }
        if (mode != 0) {
            s->available_nrg -= s->move_mode_nrg[mode];
            break;
        }
        uint8_t sense = inner[0x2b] & 0x0c;
        int32_t offset;
        if (sense == 0x0c || sense == 8)
            offset = kRetry[attempt];
        else if (sense == 0)
            offset = -attempt;
        else  // sense == 4
            offset = attempt;
        dir = (uint8_t)((offset + start_dir) & 7);
    }
    if (mode == 0) return false;
    CellLayerView_or_bits(&layers->cell_lo, cell, 4);
    if (hooks->frame_dirty.fn) hooks->frame_dirty.fn(hooks->frame_dirty.ctx, x, y);
    uint8_t trail_bit = CellLayerView_get(&layers->animal_cell, cell) & 0x40;
    CellLayerView_set(&layers->animal_cell, cell, 0);
    inner[0x38] = (uint8_t)(dir & 7);
    /* cols == 1<<cols_exp on shipped grids: shift instead of
     * div/mod (identical for new_cell >= 0; guarded). */
    int32_t nx, ny;
    if (new_cell >= 0 && s->cols_exp < 31 &&
        s->cols == (1 << s->cols_exp)) {
        ny = new_cell >> s->cols_exp;
        nx = new_cell - (ny << s->cols_exp);
    } else {
        nx = s->cols > 0 ? new_cell % s->cols : 0;
        ny = s->cols > 0 ? new_cell / s->cols : 0;
    }
    set_word_at(inner, 0, w16((uint32_t)nx));
    inner[2] = (uint8_t)(ny);
    CellLayerView_or_bits(&layers->cell_lo, new_cell, 6);
    if (hooks->frame_dirty.fn) hooks->frame_dirty.fn(hooks->frame_dirty.ctx, nx, ny);
    /* One write instead of set+get+set: the intermediate value
     * was (species_index|0x80), and out-of-range writes are
     * dropped either way.  frame_dirty is a no-op in the port
     * and cannot observe the intermediate byte through any
     * hook argument (col/row only). */
    CellLayerView_set(&layers->animal_cell, new_cell,
                      (uint8_t)(((species_index | 0x80) +
                                 kCellAdd[dir & 7]) |
                                trail_bit));
    uint16_t roll =
        (uint16_t)(SimRng_random(rng)) & 0xff;
    if (member[0x22] <= roll) {
        CellLayerView_set(&layers->trail, 
            cell, (uint8_t)(
                      (species_index + 0x20) | (inner[0x2b] & 0x40)));
    }
    return true;
}

void give_orgot_seed_or_pollen(EngineLoopState *s,
                               uint8_t* member,
                               uint8_t* plant, int16_t mode,
                               SimRng *rng,
                               const EngineLoopHooks *hooks) {
    if (!member || !plant) return;
    uint8_t* pollen = hooks->ensure_pollen.fn
                               ? hooks->ensure_pollen.fn(hooks->ensure_pollen.ctx, member)
                               : NULL;
    if (!pollen) return;
    copy_to_pollen(plant, pollen);
    mutate_plant_genome(s, pollen, plant[9], rng);
    member[8] |= (mode == 1 ? 0x20 : 0x10);
}

// Shared pollination core: mother genes (mutated) in `mother`,
// father genes (mutated) in `father`; on acceptance the mother's
// pollen record receives the GA result and member bit2 is set.
static void pollination_core(EngineLoopState *s, uint8_t* mother_member,
                      const uint8_t* mother_genes,
                      const uint8_t* father_genes,
                      uint8_t* species, SimRng *rng,
                      const EngineLoopHooks *hooks);
static void plant_ga_pick(const uint8_t *a, const uint8_t *b, uint8_t *dest,
                          uint8_t thresh, SimRng *rng, int i) {
    uint16_t roll = (uint16_t)(SimRng_random(rng)) & 0x7f;
    dest[i] = roll < thresh ? b[i] : a[i];
}
static void plant_ga_pick_bits(const uint8_t *a, const uint8_t *b,
                               uint8_t *dest, uint8_t thresh, SimRng *rng,
                               int i, uint8_t mask) {
    dest[i] = (uint8_t)(dest[i] & ~mask);
    uint16_t roll = (uint16_t)(SimRng_random(rng)) & 0x7f;
    uint8_t src = roll < thresh ? b[i] : a[i];
    dest[i] = (uint8_t)(dest[i] | (src & mask));
}

static void do_plant_ga(EngineLoopState *s, const uint8_t* a,
                 const uint8_t* b, uint8_t* species,
                 uint8_t* dest, SimRng *rng) {
    if (s->use_alternate_ga != 0) {
        // _DoPlantRealGA 3:0x059a.
        bool from_b =
            ((uint16_t)(SimRng_q_random(rng)) & 1) != 0;
        int16_t interval =
            (s->num_cross_overs == 1 || s->num_cross_overs == 2) ? 9 : 4;
        for (int i = 0; i < 9; ++i) {
            uint8_t gene = s->leaf_gene_order[i];
            if (gene >= 1 && gene <= 9)
                dest[gene - 1] =
                    from_b ? b[gene - 1] : a[gene - 1];
            if (SimRng_q_rand(rng, interval) == 1) from_b = !from_b;
        }
        return;
    }
    // _DoPlantDefaultGA 3:0x0316.
    uint8_t thresh = species ? species[0x3ec] >> 1 : 0;
    plant_ga_pick(a, b, dest, thresh, rng, 0); plant_ga_pick(a, b, dest, thresh, rng, 1); plant_ga_pick(a, b, dest, thresh, rng, 2); plant_ga_pick(a, b, dest, thresh, rng, 3); plant_ga_pick(a, b, dest, thresh, rng, 5); plant_ga_pick(a, b, dest, thresh, rng, 4); plant_ga_pick(a, b, dest, thresh, rng, 7);
    plant_ga_pick_bits(a, b, dest, thresh, rng, 6, 0xc0); plant_ga_pick_bits(a, b, dest, thresh, rng, 6, 0x30); plant_ga_pick_bits(a, b, dest, thresh, rng, 6, 0x02);
    plant_ga_pick_bits(a, b, dest, thresh, rng, 6, 0x01); plant_ga_pick_bits(a, b, dest, thresh, rng, 6, 0x0c);
    plant_ga_pick_bits(a, b, dest, thresh, rng, 8, 0x07); plant_ga_pick_bits(a, b, dest, thresh, rng, 8, 0x38); plant_ga_pick_bits(a, b, dest, thresh, rng, 8, 0xc0);
}
static void pollination_core(EngineLoopState *s, uint8_t* mother_member,
                      const uint8_t* mother_genes,
                      const uint8_t* father_genes,
                      uint8_t* species, SimRng *rng,
                      const EngineLoopHooks *hooks) {
    if (!mother_member || !species) return;
    bool accept = s->auto_speciate_on != 0 ||
                  species[0x3ed] == 0xff ||
                  get_plant_genome_dist(mother_genes, father_genes) <
                      species[0x3ed];
    if (!accept) return;
    uint8_t* pollen = hooks->ensure_pollen.fn
                               ? hooks->ensure_pollen.fn(hooks->ensure_pollen.ctx, mother_member)
                               : NULL;
    if (pollen) {
        mother_member[8] |= 4;
        do_plant_ga(s, mother_genes, father_genes, species, pollen,
                    rng);
    }
    if (s->auto_speciate_on != 0 && hooks->auto_speciate.fn)
        hooks->auto_speciate.fn(hooks->auto_speciate.ctx, mother_member, species);
}

void try_plant_pollination(EngineLoopState *s, uint8_t* mate,
                           uint8_t* plant, uint8_t* species,
                           SimRng *rng, const EngineLoopHooks *hooks) {
    if (!mate || !plant) return;
    uint8_t mother[10], father[10];
    memcpy(mother, mate + 0x1c, 10);
    mutate_plant_genome(s, mother, mate[9], rng);
    memcpy(father, plant + 0x1c, 10);
    mutate_plant_genome(s, father, plant[9], rng);
    pollination_core(s, mate, mother, father, species, rng, hooks);
}

void try_animal_pollination(EngineLoopState *s, uint8_t* pollen,
                            uint8_t* plant, uint8_t* species,
                            SimRng *rng, const EngineLoopHooks *hooks) {
    if (!plant || !pollen) return;
    uint8_t mother[10];
    memcpy(mother, plant + 0x1c, 10);
    mutate_plant_genome(s, mother, plant[9], rng);
    pollination_core(s, plant, mother, pollen, species, rng, hooks);
}

uint8_t* drop_a_seed(EngineLoopState *s,
                          int16_t species_index, int32_t x,
                          int32_t y, uint8_t* species,
                          const CellLayers *layers,
                          uint8_t** plant_ptrs,
                          size_t plant_ptrs_size,
                          const EngineLoopHooks *hooks) {
    if (!species || !hooks->alloc_orgot_slot.fn) return NULL;
    int32_t cell = (int32_t)(
        shl32_byte((uint32_t)(y), s->cols_exp) +
        (uint32_t)(x));
    uint8_t* seed =
        hooks->alloc_orgot_slot.fn(hooks->alloc_orgot_slot.ctx, true, species_index, species, cell);
    if (!seed) {
        // Storage failure path sets _lastBirthErr = 12 (dialog and
        // _DoCommand are UI-side, not modelled headless).
        if (i32_at(species, 0) - i32_at(species, 4) == 0)
            s->last_birth_err = 12;
        return NULL;
    }
    place_one(s, cell, true, species_index, species, layers);
    if (plant_ptrs && cell >= 0 &&
        (size_t)(cell) < plant_ptrs_size)
        plant_ptrs[cell] = seed;
    return seed;
}

void bring_seed_to_life(EngineLoopState *s, uint8_t* seed,
                        uint8_t* species, int32_t x,
                        int32_t y, uint8_t* parent,
                        const CellLayers *layers, SimRng *rng,
                        const EngineLoopHooks *hooks) {
    if (!seed) return;
    uint8_t season = seed[0x22] & 0xc0;
    seed[0x22] &= 0x3f;
    if (season == 0x80) {
        uint16_t roll =
            (uint16_t)(SimRng_random(rng)) & 0x7f;
        seed[0x22] |= (roll < 0x40 ? 0x80 : 0x40);
    } else if (season == 0xc0) {
        seed[0x22] |= 0xc0;
    }
    bring_orgot_to_life(s, seed, species, false, hooks);
    int32_t cell = (int32_t)(
        shl32_byte((uint32_t)(y), s->cols_exp) +
        (uint32_t)(x));
    // _SetBabyState with a null parent, then weight from parent.
    {
        uint8_t* member = seed;
        set_word_at(member, 0x0a,
                    (uint16_t)(member[0x1e] << 8));
        set_word_at(member, 0x0c,
                    (uint16_t)(member[0x1c] << 8));
        set_word_at(member, 0x10,
                    (uint16_t)(member[0x1d] << 8));
        member[9] = 0;
        set_word_at(member, 0x16, 0);
        set_word_at(member, 0x14, 0);
        if ((member[0x22] & 0xc0) == 0x40 ||
            (member[0x22] & 0xc0) == 0x80) {
            member[0x22] &= 0x3f;
            member[0x22] |=
                ((uint16_t)(SimRng_q_random(rng)) & 1)
                    ? 0x40
                    : 0x80;
        }
        set_common_state(s, member, NULL, cell, layers, rng,
                         hooks);
    }
    if (!parent || word_at(parent, 0x0e) < 0x41)
        set_word_at(seed, 0x0e, 1);
    else
        set_word_at(seed, 0x0e, word_at(parent, 0x0e) >> 6);
    if (hooks->frame_dirty.fn) hooks->frame_dirty.fn(hooks->frame_dirty.ctx, x, y);
}

void compute_gest_grow_energy(EngineLoopState *s, uint8_t* member,
                              int16_t mode, uint8_t* inner,
                              int32_t fertile_age) {
    if (!member || !inner) return;
    uint32_t base =
        ((uint32_t)(inner[0x1f]) + inner[0x2a] +
         member[0x22]) *
            4 +
        600;
    {
        static const uint8_t kBits[6] = {0x20, 0x40, 0x80, 0x10, 0x08, 0x04};
        for (int bi = 0; bi < 6; ++bi)
            if (inner[0x28] & kBits[bi]) base += 300;
    }
    uint32_t result;
    if (mode == 1) {
        uint32_t v = base *
            (uint16_t)(
                get_num_children_gene_val(member));
        v *= inner[0x28];
        uint32_t gest_time = (uint16_t)(
            get_gestation_time_gene_val(inner));
        if (gest_time == 0) gest_time = 1;
        v = uldiv32(v, gest_time);
        int16_t exp = s->gestation_cost_exp;
        if (exp < 0) {
            v = shl32_byte(v, (uint8_t)(-exp));
        } else {
            v = shr32_byte(v, (uint8_t)(exp));
        }
        result = shr32_byte(v + 1,
                            (uint8_t)(
                                s->ticks_per_day_exp - 3)) +
                 1;
    } else if (mode == 2) {
        uint32_t v =
            (0x400u - inner[0x28]) * base;
        v *= (uint8_t)(get_height_gene_val(member));
        v = shr32_byte(v, s->growth_cost_exp) + 1;
        uint32_t divisor =
            fertile_age == 0
                ? 1
                : (uint32_t)(fertile_age);
        v = uldiv32(v, divisor);
        result = shr32_byte(v, s->ticks_per_day_exp) + 1;
    } else {
        result = 0;
    }
    set_i32(inner, 0x16, (int32_t)(result));
}

void set_common_state(EngineLoopState *s, uint8_t* member,
                      uint8_t* inner, int32_t cell,
                      const CellLayers *layers, SimRng *rng,
                      const EngineLoopHooks *hooks) {
    (void)hooks;
    if (!member) return;
    if (!inner) {
        uint8_t stage = CellLayerView_get(&layers->plant_cell, cell) & 0x60;
        set_word_at(member, 0x12,
                    w16(compute_weight(member, NULL, 1, stage)));
        set_word_at(member, 0x0e,
                    w16(compute_weight(member, NULL, 0, stage)));
        member[0x17] = 0;
        uint32_t sum = (uint32_t)(member[0x1c]) +
                            member[0x1d] + member[0x1e] + 0xff;
        set_word_at(member, 0x16,
                    w16(word_at(member, 0x16) |
                        w16((sum & 0xfffc) << 6)));
        return;
    }
    set_word_at(member, 0x12,
                w16(compute_weight(member, inner, 1, 0)));
    set_word_at(member, 0x0e,
                w16(compute_weight(member, inner, 0, 0)));
    inner[0x39] = 1;
    compute_baseline_energy(member, inner);
    uint16_t age = word_at(member, 0x16);
    uint32_t base = (uint32_t)(member[0x21])
                         << (s->life_span_exp & 0x1f);
    if (base == 0) base = (1u << (s->life_span_exp & 0x1f)) + 4;
    uint32_t max_age = base * 14 / 10;
    uint32_t fertile = (inner[0x29] * base) >> 8;
    if (fertile == 0) fertile = 4;
    uint32_t old_age =
        (member[0x23] & 0x0c) == 0x0c ? max_age : base;
    member[8] &= 0xf3;
    int16_t mode;
    if (fertile <= age) {
        if (old_age <= age)
            member[8] |= ((member[0x23] & 0x0c) == 0x0c ? 0x0c : 8);
        else
            member[8] |= 4;
        mode = 1;
    } else {
        mode = 2;
    }
    compute_gest_grow_energy(s, member, mode, inner,
                             (int32_t)(fertile));
    inner[0x2b] &= 0xbf;
    if ((uint16_t)(SimRng_q_random(rng)) & 1)
        inner[0x2b] |= 0x40;
}

// _SetBabyState 2:0xe72e with a parent (animal birth).
static uint32_t cap_or_parent_value(uint8_t *member, const uint8_t *parent,
                                    size_t cap_off, size_t word_off) {
    uint16_t cap = (uint16_t)(member[cap_off] << 8);
    uint16_t v = (!parent || cap <= word_at(parent, word_off))
                     ? cap
                     : word_at(parent, word_off);
    set_word_at(member, word_off, v);
    return (uint32_t)(member[cap_off]);
}
static void baby_thresholds(uint8_t *inner, uint32_t cap, uint8_t hi_gene,
                            uint8_t lo_gene, size_t hi_off, size_t lo_off) {
    uint32_t hi = hi_gene * cap;
    set_word_at(inner, hi_off, w16(hi));
    uint32_t lo = (hi >> 8) * lo_gene;
    set_word_at(inner, lo_off, w16(lo));
    if (lo == hi) {
        if (lo == 0)
            set_word_at(inner, hi_off, w16(word_at(inner, hi_off) + 1));
        else
            set_word_at(inner, lo_off, w16(word_at(inner, lo_off) - 1));
    }
}

static void set_baby_state(EngineLoopState *s, uint8_t* member,
                    uint8_t* inner, int32_t cell,
                    uint8_t* parent, const CellLayers *layers,
                    SimRng *rng, const EngineLoopHooks *hooks) {
    uint32_t health_cap = cap_or_parent_value(member, parent, 0x1e, 0x0a);
    uint32_t food_cap = cap_or_parent_value(member, parent, 0x1c, 0x0c);
    uint32_t water_cap = cap_or_parent_value(member, parent, 0x1d, 0x10);
    member[9] = 0;
    set_word_at(member, 0x16, 0);
    set_word_at(member, 0x14, 0);
    if (inner) {
        set_word_at(inner, 4, 0);
        baby_thresholds(inner, health_cap, inner[0x22], inner[0x25], 0x0e, 0x10);
        baby_thresholds(inner, food_cap, inner[0x20], inner[0x23], 0x0a, 0x0c);
        baby_thresholds(inner, water_cap, inner[0x21], inner[0x24], 0x06, 0x08);
        inner[3] = 0xff;
        uint32_t height = member[0x1f] ? member[0x1f] : 1;
        uint32_t gest_pct = inner[0x27] >> 2;
        if (gest_pct == 0) gest_pct = 1;
        set_word_at(member, 0x14,
                    w16((height * gest_pct) & 0xff00));
        if ((inner[0x28] & 2) == 0) {
            inner[0x28] &= 0xfc;
            uint32_t female_pct = member[0x23] >> 4;
            if (female_pct == 0) female_pct = 1;
            uint16_t roll =
                (uint16_t)(SimRng_random(rng)) & 0x7f;
            if (roll < (female_pct << 3)) inner[0x28] |= 1;
        }
    }
    set_common_state(s, member, inner, cell, layers, rng, hooks);
}

static void animal_ga_pick(uint8_t *genes, const uint8_t *fathers,
                           uint8_t thresh, SimRng *rng, int g,
                           uint8_t *dest) {
    uint16_t roll = (uint16_t)(SimRng_random(rng)) & 0x7f;
    if (roll < thresh) genes[g] = fathers[g];
    *dest = genes[g];
}
static void animal_ga_pick_bits(uint8_t *genes, const uint8_t *fathers,
                                uint8_t thresh, SimRng *rng, int g,
                                uint8_t *dest, uint8_t mask) {
    *dest = (uint8_t)(*dest & ~mask);
    uint16_t roll = (uint16_t)(SimRng_random(rng)) & 0x7f;
    uint8_t src = roll < thresh ? fathers[g] : genes[g];
    *dest = (uint8_t)(*dest | (src & mask));
    /* Session 11: decompiled original does not mutate the mother
     * gene byte on bit picks; later picks on the same byte read
     * mother bits (genome.c ga_pick_bits). */
}

static void do_animal_ga(EngineLoopState *s, uint8_t* mother,
                  uint8_t* mother_inner, uint8_t* child,
                  uint8_t* child_inner, uint8_t* species,
                  SimRng *rng, const EngineLoopHooks *hooks) {
    uint8_t genes[34];
    copy_to_genes_only_struct(mother, mother_inner, genes);
    mutate_animal_genome(s, genes, mother[9], rng);
    uint8_t* fathers = hooks->fathers_of.fn
                                ? hooks->fathers_of.fn(hooks->fathers_of.ctx, mother)
                                : NULL;
    if (!fathers) {
        // No fathers-stuff: asexual copy (original prints a debug
        // line, then the same copy/mutate/touch-up/check path).
        memcpy(child + 0x1c, genes, 10);
        if (child_inner) memcpy(child_inner + 0x1e, genes + 10, 24);
        if (s->selected_scenario == 5)
            touch_up(s, child, child_inner, rng);
        check_animal_mutation(child, child_inner, species, hooks);
        return;
    }
    if (s->use_alternate_ga != 0) {
        // _DoAnimalRealGA 2:0xc376: gene-order crossover.
        static const uint8_t kCaseGene[33] = {
            0, 0, 12, 15, 1, 13, 16, 2, 14, 17, 5, 21, 18, 19, 3,
            4, 6, 22, 11, 7, 8, 20, 10, 23, 24, 25, 26, 27, 28,
            29, 30, 31, 32};
        bool from_father =
            ((uint16_t)(SimRng_q_random(rng)) & 1) != 0;
        int16_t interval;
        switch (s->num_cross_overs) {
            case 1: interval = 0x20; break;
            case 2: interval = 0x10; break;
            case 4: interval = 8; break;
            default: interval = 4; break;
        }
        for (int i = 0; i < 32; ++i) {
            uint8_t gene_case = s->meat_gene_order[i];
            if (gene_case >= 1 && gene_case <= 32) {
                int g = kCaseGene[gene_case];
                uint8_t v = from_father ? fathers[g] : genes[g];
                if (g < 10)
                    child[0x1c + g] = v;
                else if (child_inner)
                    child_inner[0x1e + (g - 10)] = v;
            }
            if (SimRng_q_rand(rng, interval) == 1) from_father = !from_father;
        }
        return;
    }
    // _DoAnimalDefaultGA 2:0xbc3e.
    uint8_t thresh = species ? species[0x3ec] >> 1 : 0;
    animal_ga_pick(genes, fathers, thresh, rng, 0, child + 0x1c);
    animal_ga_pick(genes, fathers, thresh, rng, 1, child + 0x1d);
    animal_ga_pick(genes, fathers, thresh, rng, 2, child + 0x1e);
    animal_ga_pick(genes, fathers, thresh, rng, 3, child + 0x1f);
    animal_ga_pick(genes, fathers, thresh, rng, 6, child + 0x22);
    animal_ga_pick(genes, fathers, thresh, rng, 4, child + 0x20);
    animal_ga_pick(genes, fathers, thresh, rng, 5, child + 0x21);
    animal_ga_pick_bits(genes, fathers, thresh, rng, 7, child + 0x23, 0x03);
    animal_ga_pick_bits(genes, fathers, thresh, rng, 7, child + 0x23, 0xf0);
    animal_ga_pick_bits(genes, fathers, thresh, rng, 7, child + 0x23, 0x0c);
    animal_ga_pick_bits(genes, fathers, thresh, rng, 8, child + 0x24, 0xf0);
    animal_ga_pick_bits(genes, fathers, thresh, rng, 8, child + 0x24, 0x01);
    animal_ga_pick_bits(genes, fathers, thresh, rng, 8, child + 0x24, 0x02);
    animal_ga_pick_bits(genes, fathers, thresh, rng, 8, child + 0x24, 0x04);
    animal_ga_pick_bits(genes, fathers, thresh, rng, 8, child + 0x24, 0x08);
    if (child_inner) {
        animal_ga_pick(genes, fathers, thresh, rng, 21, child_inner + 0x29);
        animal_ga_pick(genes, fathers, thresh, rng, 10, child_inner + 0x1e);
        animal_ga_pick(genes, fathers, thresh, rng, 11, child_inner + 0x1f);
        animal_ga_pick(genes, fathers, thresh, rng, 12, child_inner + 0x20);
        animal_ga_pick(genes, fathers, thresh, rng, 13, child_inner + 0x21);
        animal_ga_pick(genes, fathers, thresh, rng, 14, child_inner + 0x22);
        animal_ga_pick(genes, fathers, thresh, rng, 15, child_inner + 0x23);
        animal_ga_pick(genes, fathers, thresh, rng, 16, child_inner + 0x24);
        animal_ga_pick(genes, fathers, thresh, rng, 17, child_inner + 0x25);
        animal_ga_pick(genes, fathers, thresh, rng, 18, child_inner + 0x26);
        animal_ga_pick(genes, fathers, thresh, rng, 19, child_inner + 0x27);
        animal_ga_pick(genes, fathers, thresh, rng, 22, child_inner + 0x2a);
        animal_ga_pick(genes, fathers, thresh, rng, 24, child_inner + 0x2c);
        animal_ga_pick(genes, fathers, thresh, rng, 23, child_inner + 0x2b);
        animal_ga_pick(genes, fathers, thresh, rng, 25, child_inner + 0x2d);
        animal_ga_pick(genes, fathers, thresh, rng, 26, child_inner + 0x2e);
        animal_ga_pick(genes, fathers, thresh, rng, 27, child_inner + 0x2f);
        animal_ga_pick(genes, fathers, thresh, rng, 28, child_inner + 0x30);
        animal_ga_pick(genes, fathers, thresh, rng, 29, child_inner + 0x31);
        animal_ga_pick(genes, fathers, thresh, rng, 30, child_inner + 0x32);
        animal_ga_pick(genes, fathers, thresh, rng, 31, child_inner + 0x33);
        animal_ga_pick(genes, fathers, thresh, rng, 32, child_inner + 0x34);
        animal_ga_pick_bits(genes, fathers, thresh, rng, 20, child_inner + 0x28, 0x10);
        animal_ga_pick_bits(genes, fathers, thresh, rng, 20, child_inner + 0x28, 0x08);
        animal_ga_pick_bits(genes, fathers, thresh, rng, 20, child_inner + 0x28, 0x20);
        animal_ga_pick_bits(genes, fathers, thresh, rng, 20, child_inner + 0x28, 0x40);
        animal_ga_pick_bits(genes, fathers, thresh, rng, 20, child_inner + 0x28, 0x80);
        animal_ga_pick_bits(genes, fathers, thresh, rng, 20, child_inner + 0x28, 0x04);
        animal_ga_pick_bits(genes, fathers, thresh, rng, 20, child_inner + 0x28, 0x03);
    }
}

static void std_spread_pair(EngineLoopState *s, uint8_t *male,
                            uint8_t *female) {
    if (s->std_in_progress == 0) return;
    if (male[8] & 2)
        female[8] |= 2;
    else if (female[8] & 2)
        male[8] |= 2;
}

void try_for_sex(EngineLoopState *s, uint8_t* member,
                 int32_t cell, uint8_t* species,
                 uint8_t* mate, const CellLayers *layers,
                 SimRng *rng, const EngineLoopHooks *hooks) {
    if (!member || !mate || !species) return;
    if (CellLayerView_get(&layers->cell_lo, cell) & 2) return;
    uint8_t* mate_inner = inner_of(hooks, mate);
    int16_t mate_gender =
        mate_inner ? get_gender_gene_val(mate_inner) : 0;
    uint8_t* female = mate_gender == 1 ? mate : member;
    uint8_t* male = mate_gender == 1 ? member : mate;
    // _TryToMateThePair 3:0x4b52.
    uint8_t* female_inner = inner_of(hooks, female);
    uint8_t* male_inner = inner_of(hooks, male);
    if (!female_inner || !male_inner) return;
    uint8_t* fathers = hooks->ensure_fathers.fn
                                ? hooks->ensure_fathers.fn(hooks->ensure_fathers.ctx, female)
                                : NULL;
    if (!fathers) return;
    copy_to_genes_only_struct(male, male_inner, fathers);
    mutate_animal_genome(s, fathers, male[9], rng);
    if (species[0x3ed] == 0xff ||
        get_genome_dist(female, female_inner, fathers) <
            species[0x3ed]) {
        set_word_at(female_inner, 4, 1);  // gestation starts
        if (female == s->hilite_orgot || male == s->hilite_orgot)
            s->hilite_immediate_status |= 2;
        std_spread_pair(s, male, female);
        return;
    }
    if (hooks->forget_fathers_member.fn)
        hooks->forget_fathers_member.fn(hooks->forget_fathers_member.ctx, female);
    if (s->auto_speciate_on == 0) {
        std_spread_pair(s, male, female);
        return;
    }
    uint8_t* proto_inner = hooks->proto_inner_of.fn
                                    ? hooks->proto_inner_of.fn(hooks->proto_inner_of.ctx, species)
                                    : NULL;
    int16_t dist_male = get_genome_dist2(
        species + 0x28, proto_inner, male, male_inner);
    int16_t dist_female = get_genome_dist2(
        species + 0x28, proto_inner, female, female_inner);
    uint8_t* divergent = NULL;
    uint8_t* divergent_inner = NULL;
    if (dist_female < dist_male) {
        if (dist_male > species[0x3ed]) {
            divergent = male;
            divergent_inner = male_inner;
        }
    } else if (dist_female > species[0x3ed]) {
        divergent = female;
        divergent_inner = female_inner;
    }
    if (divergent &&
        get_genome_dist2(species + 0x28, proto_inner, divergent,
                         divergent_inner) > species[0x3ed] &&
        hooks->auto_speciate.fn)
        hooks->auto_speciate.fn(hooks->auto_speciate.ctx, divergent, species);
}

static void birth_search(EngineLoopState *s, int32_t cell, uint8_t *dir,
                         uint8_t rand_byte, bool *found, int32_t *new_cell,
                         uint8_t *bit, bool land_only) {
    for (int attempt = 0; attempt < 9 && !*found; ++attempt) {
        *bit = s->direction_bit_table[*dir & 7];
        bool ok = false;
        if (land_only) {
            ok = (s->nabes_land & *bit & s->nabes_no_animal &
                  s->nabes_empty) != 0;
        } else if (s->nabes_no_animal & *bit) {
            uint8_t genes = s->sim_tick_move_gene_bits;
            ok = (genes & 8) ||
                 ((s->nabes_empty & *bit) &&
                  (((genes & 1) &&
                    (*bit & s->nabes_not_cliff_alt & s->nabes_land)) ||
                   ((genes & 4) && (s->nabes_water & *bit)) ||
                   ((genes & 2) &&
                    ((s->nabes_plant & *bit) ||
                     (*bit & s->nabes_cliff_alt & s->nabes_land)))));
        }
        if (ok) {
            *new_cell = cell + direction_cell_offset(s, *dir & 7);
            if (s->nabes_edge != 0) {
                int32_t nx = s->cols > 0 ? *new_cell % s->cols : 0;
                int32_t ny = s->cols > 0 ? *new_cell / s->cols : 0;
                ok = *new_cell > 0 && *new_cell < s->num_cells && nx > 0 &&
                     nx < s->cols_m1 && ny > 0 && ny < s->rows_m1;
            }
        }
        if (ok)
            *found = true;
        else
            *dir = (uint8_t)((attempt + (rand_byte & 7)) & 7);
    }
}

int16_t try_birth(EngineLoopState *s, uint8_t* member,
                       int32_t cell, int16_t species_index,
                       const CellLayers *layers, SimRng *rng,
                       const EngineLoopHooks *hooks) {
    uint8_t* inner = s->sim_tick_animal_ptr;
    if (!member || !inner) return 0;
    uint8_t rand_byte =
        (uint8_t)(SimRng_q_random(rng));
    uint8_t dir = s->nabes_edge == 0
                           ? inner[0x38]
                           : (uint8_t)(rand_byte & 7);
    bool found = false;
    int32_t new_cell = cell;
    uint8_t bit = 0;
    birth_search(s, cell, &dir, rand_byte, &found, &new_cell, &bit, false);
    if (!found && s->sim_tick_move_gene_bits == 0 &&
        s->nabes_empty != 0) {
        s->sim_tick_move_gene_bits |= 8;
        rand_byte = (uint8_t)(SimRng_q_random(rng));
        dir = inner[0x38];
        birth_search(s, cell, &dir, rand_byte, &found, &new_cell, &bit, true);
        s->sim_tick_move_gene_bits = 0;  // whole byte cleared
    }
    if (!found) return 0;
    uint8_t* species = hooks->get_animal_species.fn
                                ? hooks->get_animal_species.fn(hooks->get_animal_species.ctx, 
                                      species_index)
                                : NULL;
    if (!species || !hooks->alloc_orgot_slot.fn) return 0;
    uint8_t* child = hooks->alloc_orgot_slot.fn(hooks->alloc_orgot_slot.ctx, 
        false, species_index, species, new_cell);
    if (!child) {
        if (i32_at(species, 0) - i32_at(species, 4) == 0)
            s->last_birth_err = 12;
        return 0;
    }
    s->nabes_empty ^= bit;
    s->nabes_my_species |= bit;
    s->nabes_no_animal ^= bit;
    place_one(s, new_cell, false, species_index, species, layers);
    bring_orgot_to_life(s, child, species, true, hooks);
    uint8_t* child_inner = inner_of(hooks, child);
    int32_t nx = s->cols > 0 ? new_cell % s->cols : 0;
    int32_t ny = s->cols > 0 ? new_cell / s->cols : 0;
    if (child_inner) {
        set_word_at(child_inner, 0, w16((uint32_t)nx));
        child_inner[2] = (uint8_t)(ny);
    }
    if (get_gender_gene_val(inner) == 2) {
        // _AsexualAnimalGenetics 2:0xbb2e.
        uint8_t genes[34];
        copy_to_genes_only_struct(member, inner, genes);
        mutate_animal_genome(s, genes, member[9], rng);
        memcpy(child + 0x1c, genes, 10);
        if (child_inner)
            memcpy(child_inner + 0x1e, genes + 10, 24);
        if (s->selected_scenario == 5)
            touch_up(s, child, child_inner, rng);
        check_animal_mutation(child, child_inner, species, hooks);
    } else {
        // _CombineParentsGenomes 2:0xbbce.
        do_animal_ga(s, member, inner, child, child_inner, species,
                     rng, hooks);
        if (s->selected_scenario == 5)
            touch_up(s, child, child_inner, rng);
        check_animal_mutation(child, child_inner, species, hooks);
    }
    set_baby_state(s, child, child_inner, new_cell, member, layers,
                   rng, hooks);
    if (child_inner) child_inner[0x38] = inner[0x38];
    CellLayerView_or_bits(&layers->cell_lo, new_cell, 6);
    if (hooks->frame_dirty.fn) hooks->frame_dirty.fn(hooks->frame_dirty.ctx, nx, ny);
    static const uint8_t kCellAdd[8] = {32, 0, 0, 0,
                                                 0, 32, 32, 32};
    CellLayerView_set(&layers->animal_cell, 
        new_cell,
        (uint8_t)(CellLayerView_get(&layers->animal_cell, new_cell) +
                                  kCellAdd[dir & 7] + 0x40));
    return 1;
}

static uint8_t effective_radiation(EngineLoopState *s,
                                 uint8_t radiation) {
    if (s->replicate_sloppy != 0) {
        /* 16-bit add, unsigned cmp cx,0xff / jae cap
         * (_MutatePlantGenome 3:0x007c): a negative offset sum
         * wraps high and caps to 0xff. */
        uint16_t v = (uint16_t)(radiation +
                                s->replicate_error_offset);
        radiation = v >= 0xff ? 0xff : (uint8_t)(v);
    }
    return radiation;
}
static uint32_t mutation_threshold(EngineLoopState *s,
                                 uint8_t gene4,
                                 uint8_t radiation) {
    uint32_t v = (uint32_t)(gene4) * radiation;
    // Shift-pair loop over the signed byte of _gMutationExp.
    uint8_t count =
        (uint8_t)(s->mutation_exp & 0xff);
    return shl32_byte(v, count);
}
static void mutate_bits(EngineLoopState *s, uint8_t *gene,
                 uint32_t threshold, int first_bit, int count,
                 SimRng *rng) {
    (void)s;
    for (int bit = first_bit; bit < first_bit + count; ++bit) {
        if (get_24_bit_percent(rng, threshold))
            *gene = (uint8_t)(*gene ^ (1u << bit));
    }
}

void mutate_plant_genome(EngineLoopState *s, uint8_t* genes,
                         uint8_t radiation, SimRng *rng) {
    if (!genes || genes[4] == 0 || s->mutation_exp == -1) return;
    radiation = effective_radiation(s, radiation);
    if (radiation == 0) return;
    uint32_t threshold =
        mutation_threshold(s, genes[4], radiation);
    mutate_bits(s, &genes[6], threshold >> 3, 0, 6, rng);
    // _MutateCharGene order: 0,1,2,3,8,7,5,4.
    {
        static const int kOrder[8] = {0, 1, 2, 3, 8, 7, 5, 4};
        for (int oi = 0; oi < 8; ++oi)
            mutate_bits(s, &genes[kOrder[oi]], threshold, 0, 8, rng);
    }
}

void mutate_animal_genome(EngineLoopState *s, uint8_t* genes,
                          uint8_t radiation, SimRng *rng) {
    if (!genes || genes[4] == 0 || s->mutation_exp == -1) return;
    radiation = effective_radiation(s, radiation);
    if (radiation == 0) return;
    uint32_t threshold =
        mutation_threshold(s, genes[4], radiation);
    mutate_bits(s, &genes[0x14], threshold >> 2, 2, 6, rng);
    uint8_t low_nibble = genes[8] & 0x0f;
    mutate_bits(s, &genes[8], threshold, 0, 8, rng);
    genes[8] = (uint8_t)((genes[8] & 0xf0) |
                                         low_nibble);
    mutate_bits(s, &genes[8], threshold >> 2, 0, 4, rng);
    {
        static const int kOrder[21] = {0,    1,    2,    3,    6,    5,   7,
                                       0x15, 0x12, 0x13, 0x0c, 0x0d, 0x0e,
                                       0x0f, 0x10, 0x11, 0x16, 0x18, 0x17,
                                       10,   0x0b};
        for (int oi = 0; oi < 21; ++oi)
            mutate_bits(s, &genes[kOrder[oi]], threshold, 0, 8, rng);
    }
    // _MutateSpeciesGene 2:0xd26a for genes 0x19..0x20.
    for (int i = 0x19; i <= 0x20; ++i) {
        uint8_t *gene = &genes[i];
        if ((*gene & 0x1f) >= ((*gene & 0x20) ? s->num_animal_species : s->num_plant_species)) {
            mutate_bits(s, gene, threshold, 0, 8, rng);
            if ((*gene & 0x1f) >= ((*gene & 0x20) ? s->num_animal_species : s->num_plant_species))
                *gene = (uint8_t)(*gene & 0x7f);
            continue;
        }
        uint8_t original = *gene;
        /* Session 23 item 4: bounded retry.  With a saturating
         * threshold (crafted gMutationExp large: threshold >=
         * 2^24, every bit flips every attempt) an originally
         * valid gene flips to an invalid species index and is
         * restored forever -- a deterministic hang (seed 23007).
         * The original loops likewise; the port guards crafted
         * hangs elsewhere (choose_nabes_direction).  1024
         * attempts is unreachable at shipped thresholds; on
         * exhaustion the original (valid) gene is kept. */
        for (int attempt = 0; attempt < 1024; ++attempt) {
            mutate_bits(s, gene, threshold, 0, 8, rng);
            if (((*gene & 0x20) ? s->num_animal_species : s->num_plant_species) == 0) {
                *gene = 0;
                break;
            }
            if ((*gene & 0x1f) < ((*gene & 0x20) ? s->num_animal_species : s->num_plant_species)) break;
            *gene = original;
        }
    }
    mutate_bits(s, &genes[4], threshold, 0, 8, rng);
}

static void record_mutation(const EngineLoopHooks *hooks, uint8_t *species,
                            uint8_t kind, int16_t code) {
    if (hooks->record_history.fn)
        hooks->record_history.fn(hooks->record_history.ctx, species[1000],
                                 kind, code);
}
typedef struct MutationRow {
    uint8_t value, bit;
    int16_t code;
} MutationRow;
typedef struct MutationBitRow {
    uint8_t bit;
    int16_t code;
} MutationBitRow;

void check_plant_mutation(uint8_t* plant, uint8_t* species,
                          const EngineLoopHooks *hooks) {
    if (!plant || !species) return;
    uint8_t seen = species[0x3ef];
    uint8_t habitat = plant[0x22] & 0x30;
    {
        static const MutationRow kRows[4] = {{0x30, 1, 0x33},
                                             {0, 8, 0x34},
                                             {0x10, 4, 0x31},
                                             {0x20, 2, 0x32}};
        for (int ri = 0; ri < 4; ++ri) {
            MutationRow row = kRows[ri];
            if (habitat == row.value && !(seen & row.bit)) {
                species[0x3ef] |= row.bit;
                record_mutation(hooks, species, 1, row.code);
            }
        }
    }
    uint8_t climb = plant[0x22] & 0x0c;
    {
        static const MutationRow kRows[4] = {{0x0c, 0x10, 0x35},
                                             {0, 0x40, 0x38},
                                             {4, 0x80, 0x37},
                                             {8, 0x20, 0x36}};
        for (int ri = 0; ri < 4; ++ri) {
            MutationRow row = kRows[ri];
            if (climb == row.value && !(seen & row.bit)) {
                species[0x3ef] |= row.bit;
                record_mutation(hooks, species, 1, row.code);
            }
        }
    }
}

void check_animal_mutation(uint8_t* member, uint8_t* inner,
                           uint8_t* species,
                           const EngineLoopHooks *hooks) {
    if (!member || !inner || !species) return;
    uint8_t food = inner[0x28] & 0xfc;
    if (food != species[0x3ee]) {
        static const MutationBitRow kRows[6] = {{4, 0x28},    {8, 0x29},
                                                {0x10, 0x27}, {0x20, 0x26},
                                                {0x40, 0x25}, {0x80, 0x24}};
        for (int ri = 0; ri < 6; ++ri) {
            MutationBitRow row = kRows[ri];
            if ((food & row.bit) && !(species[0x3ee] & row.bit)) {
                species[0x3ee] |= row.bit;
                record_mutation(hooks, species, 0, row.code);
            }
        }
    }
    uint8_t move = member[0x24] & 0x0f;
    if (move != species[0x3ef]) {
        static const MutationBitRow kRows[4] = {{1, 0x20}, {2, 0x22},
                                                {4, 0x23}, {8, 0x21}};
        for (int ri = 0; ri < 4; ++ri) {
            MutationBitRow row = kRows[ri];
            if ((move & row.bit) && !(species[0x3ef] & row.bit)) {
                species[0x3ef] |= row.bit;
                record_mutation(hooks, species, 0, row.code);
            }
        }
    }
}

