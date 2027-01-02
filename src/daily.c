// See daily.h and notes/daily_block.md.
#include "daily.h"

#include <string.h>

#include "sim_one.h"  // get_the_real_weight, copy_orgot_genome,
                      // get_genome_dist2, touch_up_mutant_genes
#include "engine_loops.h"  // make_species_consistent,
                      // set_common_state (session 10)
#include "sim_two.h"  // change_season, get_plant_genome_dist, diversity
#include "genome.h"   // session 11 mutate/combine/icon defaults

/* Session 11 default owner hooks (defined below). */
static uint8_t *inner_of_proto(DailyWorldIO *io, uint8_t *proto);


static uint16_t proto_word(const uint8_t* p, size_t off) {
    return (uint16_t)(p[off] | (p[off + 1] << 8));
}
static void put_proto_word(uint8_t* p, size_t off, uint16_t v) {
    p[off] = (uint8_t)(v);
    p[off + 1] = (uint8_t)(v >> 8);
}
static int32_t proto_dword(const uint8_t* p, size_t off) {
    return (int32_t)(
        (uint32_t)(p[off]) |
        ((uint32_t)(p[off + 1]) << 8) |
        ((uint32_t)(p[off + 2]) << 16) |
        ((uint32_t)(p[off + 3]) << 24));
}

// Clear dynamic census slots: byte arrays at the given proto
// offsets, plus a dword array at dword_offset.  Skipped entirely
// when no resolver / null buffer (see daily.h).
static void clear_census_slots(uint8_t* proto, uint8_t index,
                        const size_t* byte_offsets,
                        size_t byte_count, size_t dword_offset,
                        const CensusBufferFn *census_buffer) {
    if (!census_buffer || !census_buffer->fn) return;
    for (size_t i = 0; i < byte_count; ++i) {
        uint8_t *buf =
            census_buffer->fn(census_buffer->ctx, proto, byte_offsets[i]);
        if (buf) buf[index] = 0;
    }
    {
        uint8_t *buf =
            census_buffer->fn(census_buffer->ctx, proto, dword_offset);
        if (buf) memset(buf + (size_t)(index) * 4, 0, 4);
    }
}

static void get_stats_one(uint8_t* proto, bool is_animal, bool daily,
                   int16_t all_stats_on,
                   const SpeciesStatsDayFn *stats_day,
                   const CensusBufferFn *census_buffer) {
    const size_t index_off = daily ? 0x3e1 : 0x3e0;
    const size_t snap_off = daily ? 0x2b4 : 0x188;
    const uint8_t index = proto[index_off];
    uint16_t snapshot = proto_word(proto, 4);
    if (!is_animal) {
        // Leaf snapshot excludes seeds: (pop - seed count) low word.
        snapshot = (uint16_t)(
            proto_dword(proto, 4) - proto_dword(proto, 8));
    }
    put_proto_word(proto, snap_off + (size_t)(index) * 2,
                   snapshot);
    if (all_stats_on == 0) return;
    static const size_t kDailyBytes[] = {0x16c, 0x170, 0x174,
                                                  0x178, 0x17c};
    static const size_t kYearlyBytes[] = {0x150, 0x154, 0x158,
                                                   0x15c, 0x160};
    clear_census_slots(proto, index,
                       daily ? kDailyBytes : kYearlyBytes, 5,
                       daily ? 0x184 : 0x180, census_buffer);
    if (snapshot != 0 && stats_day && stats_day->fn) {
        stats_day->fn(stats_day->ctx, proto, is_animal ? 0 : 1, daily ? 1 : 0, index);
    }
}

static void clear_stats_one(uint8_t* proto, bool daily,
                     int16_t all_stats_on,
                     const CensusBufferFn *census_buffer) {
    const size_t index_off = daily ? 0x3e1 : 0x3e0;
    uint8_t index = (uint8_t)(proto[index_off] + 1);
    if (index == 50) index = 0;
    proto[index_off] = index;
    if (daily) {
        put_proto_word(proto, 0x2b4 + (size_t)(index) * 2,
                       0);
        put_proto_word(proto, 0x318 + (size_t)(index) * 2,
                       0);
        put_proto_word(proto, 0x37c + (size_t)(index) * 2,
                       0);
    } else {
        put_proto_word(proto, 0x188 + (size_t)(index) * 2,
                       0);
        put_proto_word(proto, 0x1ec + (size_t)(index) * 2,
                       0);
        put_proto_word(proto, 0x250 + (size_t)(index) * 2,
                       0);
    }
    if (all_stats_on == 0) return;
    static const size_t kDailyBytes[] = {0x164, 0x168, 0x16c,
                                                  0x170, 0x174, 0x178,
                                                  0x17c};
    static const size_t kYearlyBytes[] = {0x148, 0x14c, 0x150,
                                                   0x154, 0x158, 0x15c,
                                                   0x160};
    clear_census_slots(proto, index,
                       daily ? kDailyBytes : kYearlyBytes, 7,
                       daily ? 0x184 : 0x180, census_buffer);
}


void get_species_daily_stats(const DailyProtoArray *zoo,
                             const DailyProtoArray *leaf,
                             int16_t all_stats_on,
                             const SpeciesStatsDayFn *stats_day,
                             const CensusBufferFn *census_buffer) {
    for (int i = 0; i < 32; ++i) {
        if ((*zoo)[i])
            get_stats_one((*zoo)[i], true, true, all_stats_on, stats_day,
                          census_buffer);
        if ((*leaf)[i])
            get_stats_one((*leaf)[i], false, true, all_stats_on, stats_day,
                          census_buffer);
    }
}

void get_species_yearly_stats(const DailyProtoArray *zoo,
                              const DailyProtoArray *leaf,
                              int16_t all_stats_on,
                              const SpeciesStatsDayFn *stats_day,
                              const CensusBufferFn *census_buffer) {
    for (int i = 0; i < 32; ++i) {
        if ((*zoo)[i])
            get_stats_one((*zoo)[i], true, false, all_stats_on, stats_day,
                          census_buffer);
        if ((*leaf)[i])
            get_stats_one((*leaf)[i], false, false, all_stats_on, stats_day,
                          census_buffer);
    }
}

void clear_species_daily_stats(const DailyProtoArray *zoo,
                               const DailyProtoArray *leaf,
                               int16_t all_stats_on,
                               const CensusBufferFn *census_buffer) {
    for (int i = 0; i < 32; ++i) {
        if ((*zoo)[i])
            clear_stats_one((*zoo)[i], true, all_stats_on, census_buffer);
        if ((*leaf)[i])
            clear_stats_one((*leaf)[i], true, all_stats_on, census_buffer);
    }
}

void clear_species_yearly_stats(const DailyProtoArray *zoo,
                                const DailyProtoArray *leaf,
                                int16_t all_stats_on, BioGameState* bio,
                                const CensusBufferFn *census_buffer) {
    // First loop: leaf, then zoo -- rotating slot advance.
    for (int i = 0; i < 32; ++i) {
        for (int pk = 0; pk < 2; ++pk) {
            uint8_t *proto = pk == 0 ? (*leaf)[i] : (*zoo)[i];
            if (!proto) continue;
            uint16_t slot = proto_word(proto, 0x146);
            slot = slot < 4 ? (uint16_t)(slot + 1) : 0;
            put_proto_word(proto, 0x146, slot);
            for (int j = 0; j < 6; ++j) {
                const size_t off =
                    0x4e + ((size_t)(slot) * 6 + (size_t)j) * 4;
                memset(proto + off, 0, 4);
            }
        }
    }
    if (bio) memset(bio->gKrillPredStats, 0, sizeof bio->gKrillPredStats);
    // Second loop: leaf, then zoo -- word arrays at +0xc6/+0xc8.
    for (int i = 0; i < 32; ++i) {
        for (int pk = 0; pk < 2; ++pk) {
            uint8_t *proto = pk == 0 ? (*leaf)[i] : (*zoo)[i];
            if (!proto) continue;
            for (size_t off = 0; off < 0x80; off += 4) {
                put_proto_word(proto, 0xc6 + off, 0);
                put_proto_word(proto, 0xc8 + off, 0);
            }
        }
    }
    // Third loop: zoo, then leaf -- yearly index advance/clear.
    for (int i = 0; i < 32; ++i) {
        if ((*zoo)[i])
            clear_stats_one((*zoo)[i], false, all_stats_on, census_buffer);
        if ((*leaf)[i])
            clear_stats_one((*leaf)[i], false, all_stats_on, census_buffer);
    }
}

void update_census_and_eval_data(const CensusHooks *hooks) {
    if (hooks->diversity.fn) hooks->diversity.fn(hooks->diversity.ctx, 1);
    if (hooks->food_web.fn) hooks->food_web.fn(hooks->food_web.ctx);
    if (hooks->gene_pool.fn) hooks->gene_pool.fn(hooks->gene_pool.ctx);
    if (hooks->graph.fn) hooks->graph.fn(hooks->graph.ctx);
    if (hooks->history.fn) hooks->history.fn(hooks->history.ctx);
    if (hooks->mortality.fn) hooks->mortality.fn(hooks->mortality.ctx);
    if (hooks->population.fn) hooks->population.fn(hooks->population.ctx);
    if (hooks->attractor.fn) hooks->attractor.fn(hooks->attractor.ctx);
    if (hooks->evaluation.fn) hooks->evaluation.fn(hooks->evaluation.ctx, 1, 0);
}

void adjust_all_species_proto(
    const DailyProtoArray *zoo, const DailyProtoArray *leaf,
    int16_t selected_scenario,
    const DoPopulation2PrototypeFn *do_population2_prototype,
    const TouchUpMutantGenesFn *touch_up_mutant_genes) {
    for (int i = 0; i < 32; ++i) {
        for (int kind = 0; kind < 2; ++kind) {
            uint8_t* proto = kind == 0 ? (*zoo)[i] : (*leaf)[i];
            if (!proto || proto_dword(proto, 4) == 0) continue;
            if (do_population2_prototype && do_population2_prototype->fn)
                do_population2_prototype->fn(do_population2_prototype->ctx, proto, kind == 0);
            if (selected_scenario == 5 && touch_up_mutant_genes &&
                touch_up_mutant_genes->fn)
                touch_up_mutant_genes->fn(touch_up_mutant_genes->ctx,
                                          proto + 0x28);
        }
    }
}

void move_food(MoveFoodIO *io, SimRng *rng) {
    int64_t food_seen = 0;
    if (io->pres && io->cell_lo && io->num_cells > 0 && io->cols > 0 &&
        io->rows > 0) {
        for (int32_t cell = 0; cell < io->num_cells; ++cell) {
            if ((io->pres[cell] & 7) != 2) continue;
            if (io->service_song.fn) io->service_song.fn(io->service_song.ctx);
            ++food_seen;
            const int32_t x = cell % io->cols;
            const int32_t y = cell / io->cols;
            const int32_t dx =
                ((uint16_t)(SimRng_q_random(rng)) & 1) ? 1 : -1;
            int32_t nx = x + dx;
            if (nx < 0) nx = io->cols - 1;
            if (nx > io->cols - 1) nx = 0;
            const int32_t dy =
                ((uint16_t)(SimRng_q_random(rng)) & 1) ? 1 : -1;
            int32_t ny = y + dy;
            if (ny < 0) ny = io->rows - 1;
            if (ny > io->rows - 1) ny = 0;
            const int32_t target = ny * io->cols + nx;
            if (target < io->num_cells && (io->pres[target] & 7) == 0) {
                io->pres[cell] =
                    (uint8_t)(io->pres[cell] & 0xf8);
                io->cell_lo[cell] =
                    (uint8_t)(io->cell_lo[cell] | 4);
                io->pres[target] =
                    (uint8_t)(io->pres[target] | 2);
                io->cell_lo[target] =
                    (uint8_t)(io->cell_lo[target] | 4);
            }
        }
    }
    if (food_seen == 0) {
        if (io->roving_food_sources) *io->roving_food_sources = 0;
        return;
    }
    if (io->draw_all_map_cells) *io->draw_all_map_cells = 1;
    if (io->draw_all_edit_tiles) *io->draw_all_edit_tiles = 1;
}

bool record_history(BioGameState *bio, SimState* state, bool enabled,
                    uint8_t species, int16_t kind,
                    int16_t event,
                    const ShowRibbonFn *show_ribbon) {
    if (!enabled || event == 0) return false;
    const uint8_t stored = kind == 0
                                    ? (uint8_t)(species | 0x80)
                                    : species;
    if (event == 2 || event == 0x30) {
        for (int i = 0; i < 200; ++i) {
            if (bio->gHistEvent[i] == (uint8_t)(event) &&
                bio->gHistSpecies[i] == species)
                return false;
        }
    }
    if (show_ribbon && show_ribbon->fn) show_ribbon->fn(show_ribbon->ctx);
    /* Byte is file-controlled; >=200 would write past the
     * 200-entry history arrays (wrap test below never fires). */
    const uint8_t at =
        (uint8_t)(bio->gHistEventNextToWrite % 200);
    bio->gHistYear[at] =
        state ? (int16_t)(state->gYear) : 0;
    bio->gHistDay[at] =
        state ? (uint8_t)(state->gDay) : 0;
    bio->gHistEvent[at] = (uint8_t)(event);
    bio->gHistSpecies[at] = stored;
    uint8_t next = (uint8_t)(at + 1);
    if (next == 200) next = 0;
    bio->gHistEventNextToWrite = next;
    if (state) {
        state->gHistEventNextToWrite = next;
        memcpy(state->gHistEvent, bio->gHistEvent,
               sizeof bio->gHistEvent);
    }
    return true;
}

static int32_t reaper_random_cell(ReaperIO *io, SimRng *rng) {
    uint32_t cell = (uint16_t)(SimRng_q_random(rng)) &
                    (uint32_t)((uint16_t)(io->num_cells) - 1);
    const uint32_t hi = (uint32_t)(io->num_cells) >> 16;
    const uint32_t hi_mask =
        hi - ((uint16_t)(io->num_cells) == 0 ? 1 : 0);
    if (hi_mask != 0) {
        cell |= ((uint32_t)((uint16_t)(SimRng_q_random(rng))) & hi_mask)
                << 16;
    }
    return (int32_t)(cell);
}

void reaper(ReaperIO *io, SimRng *rng) {
    if (io->max_num_animals != 0 &&
        io->animal_population > io->max_num_animals && io->animal_cell &&
        io->kill_animal.fn) {
        int64_t excess =
            (int64_t)(io->animal_population) -
            io->max_num_animals;
        /* Session 23 item 4: a crafted save whose population
         * globals exceed the occupied cells (e.g. extreme proto
         * population dwords, no members) otherwise retries
         * forever for a cell that does not exist.  Cap excess at
         * the occupied count (exact when population and
         * occupancy agree, so shipped trajectories unchanged),
         * with an attempts backstop for a kill hook that does
         * not clear the cell. */
        int64_t occupied = 0;
        for (int32_t c = 0; c < io->num_cells; ++c)
            if (io->animal_cell[c] & 0x80) ++occupied;
        if (excess > occupied) excess = occupied;
        int64_t attempts = 0;
        while (excess > 0 && ++attempts <= (1 << 18)) {
            const int32_t cell = reaper_random_cell(io, rng);
            if (cell >= io->num_cells ||
                !(io->animal_cell[cell] & 0x80))
                continue;
            const int16_t species =
                (int16_t)(io->animal_cell[cell] & 0x1f);
            const int32_t y = io->cols_exp > 0
                                       ? cell >> io->cols_exp
                                       : cell;
            const int32_t x = cell - (y << io->cols_exp);
            io->kill_animal.fn(io->kill_animal.ctx, species, cell, x, y);
            --excess;
        }
    }
    if (io->service_song.fn) io->service_song.fn(io->service_song.ctx);
    if (io->max_num_plants != 0 && io->plant_population > io->max_num_plants &&
        io->plant_cell && io->kill_plant.fn) {
        int64_t excess =
            (int64_t)(io->plant_population) -
            io->max_num_plants;
        int64_t occupied = 0; /* cap: see animal loop above */
        for (int32_t c = 0; c < io->num_cells; ++c)
            if (io->plant_cell[c] & 0x80) ++occupied;
        if (excess > occupied) excess = occupied;
        int64_t attempts = 0;
        while (excess > 0 && ++attempts <= (1 << 18)) {
            const int32_t cell = reaper_random_cell(io, rng);
            if (cell >= io->num_cells || !(io->plant_cell[cell] & 0x80))
                continue;
            const uint8_t byte = io->plant_cell[cell];
            io->kill_plant.fn(io->kill_plant.ctx, (int16_t)(byte & 0x1f), cell,
                          (byte & 0x60) != 0);
            --excess;
        }
    }
    if (io->service_song.fn) io->service_song.fn(io->service_song.ctx);
}

void run_daily_block(DailyContext *ctx, const DailyHooks *hooks) {
    SimState *s = ctx->state;
    s->gDayOfSeason = (int16_t)(s->gDayOfSeason + 1);
    {
        SimTwoState season;
        SimTwoState_init(&season);
        season.the_season = s->gTheSeason;
        season.day_of_season = s->gDayOfSeason;
        change_season(&season, s->gDay, s->gVernalEquinox,
                      s->gSummerSolstice, s->gAutunmalEquinox);
        s->gTheSeason = season.the_season;
        s->gDayOfSeason = season.day_of_season;
    }
    get_new_weather(s, ctx->rng, ctx->weather);
    if (hooks->reaper.fn) hooks->reaper.fn(hooks->reaper.ctx);
    if (s->gRovingFoodSources != 0 && hooks->move_food.fn) hooks->move_food.fn(hooks->move_food.ctx);
    if (ctx->sound_count)
        memset(*ctx->sound_count, 0, sizeof *ctx->sound_count);
    if (hooks->get_species_daily_stats.fn) {
        hooks->get_species_daily_stats.fn(hooks->get_species_daily_stats.ctx);
    } else if (ctx->zoo && ctx->leaf) {
        get_species_daily_stats(ctx->zoo, ctx->leaf, s->gAllStatsOn,
                                &ctx->species_stats_day,
                                &ctx->census_buffer);
    }
    if (s->gDay == 0) {
        if (hooks->get_species_yearly_stats.fn) {
            hooks->get_species_yearly_stats.fn(hooks->get_species_yearly_stats.ctx);
        } else if (ctx->zoo && ctx->leaf) {
            get_species_yearly_stats(ctx->zoo, ctx->leaf, s->gAllStatsOn,
                                     &ctx->species_stats_day,
                                     &ctx->census_buffer);
        }
        if (s->gAutoSpeciateOn != 0 && (s->gYear & 3) == 3 &&
            hooks->adjust_all_species_proto.fn)
            hooks->adjust_all_species_proto.fn(hooks->adjust_all_species_proto.ctx);
        if (s->gTheSelectedScenario == 5 &&
            hooks->scramble_extinct_species.fn)
            hooks->scramble_extinct_species.fn(hooks->scramble_extinct_species.ctx, 0);
        if (hooks->collect_garbage.fn && ctx->zoo && ctx->leaf) {
            for (int i = 0; i < 32; ++i) {
                if ((*ctx->zoo)[i])
                    hooks->collect_garbage.fn(hooks->collect_garbage.ctx, true,
                                          (int16_t)(i),
                                          (*ctx->zoo)[i]);
                if ((*ctx->leaf)[i])
                    hooks->collect_garbage.fn(hooks->collect_garbage.ctx, false,
                                          (int16_t)(i),
                                          (*ctx->leaf)[i]);
            }
        }
    }
    if (s->gDroughtInProgress != 0 &&
        ((uint16_t)(SimRng_random(ctx->rng)) & 0x7f) < 0x32 &&
        hooks->do_drought.fn)
        hooks->do_drought.fn(hooks->do_drought.ctx);
    if (s->gEndingDrought != 0 && hooks->end_drought.fn) hooks->end_drought.fn(hooks->end_drought.ctx);
    if (s->gFloodInProgress != 0 &&
        ((uint16_t)(SimRng_random(ctx->rng)) & 0x7f) < 0x32 &&
        hooks->do_flood.fn)
        hooks->do_flood.fn(hooks->do_flood.ctx);
    if (s->gEndingFlood != 0 && hooks->end_flood.fn) hooks->end_flood.fn(hooks->end_flood.ctx);
    if (s->gAnimalPopulation == 0) {
        if (s->gPlagueInProgress != 0 && hooks->end_the_plague.fn)
            hooks->end_the_plague.fn(hooks->end_the_plague.ctx);
        if (s->gSTDInProgress != 0 && hooks->end_the_std.fn)
            hooks->end_the_std.fn(hooks->end_the_std.ctx);
    }
    if (hooks->update_census_and_eval.fn) hooks->update_census_and_eval.fn(hooks->update_census_and_eval.ctx);
    if (hooks->clear_species_daily_stats.fn) {
        hooks->clear_species_daily_stats.fn(hooks->clear_species_daily_stats.ctx);
    } else if (ctx->zoo && ctx->leaf) {
        clear_species_daily_stats(ctx->zoo, ctx->leaf, s->gAllStatsOn,
                                  &ctx->census_buffer);
    }
    if (hooks->end_auto_disasters.fn) hooks->end_auto_disasters.fn(hooks->end_auto_disasters.ctx);
    if (s->gNoDisasters == 0 && hooks->generate_disaster.fn)
        hooks->generate_disaster.fn(hooks->generate_disaster.ctx);
    if ((uint8_t)(s->gErosionFactor) != 0) {
        if (s->gDay == s->gAutunmalEquinox && hooks->soil_sim.fn)
            hooks->soil_sim.fn(hooks->soil_sim.ctx);
        if (s->gDay == s->gVernalEquinox && hooks->climate_sim.fn)
            hooks->climate_sim.fn(hooks->climate_sim.ctx);
    }
    if (s->gDay == 0) {
        if (hooks->clear_species_yearly_stats.fn) {
            hooks->clear_species_yearly_stats.fn(hooks->clear_species_yearly_stats.ctx);
        } else if (ctx->zoo && ctx->leaf) {
            clear_species_yearly_stats(ctx->zoo, ctx->leaf, s->gAllStatsOn,
                                       ctx->bio, &ctx->census_buffer);
        }
    }
}


// =====================================================================
// Session 7 daily-block bodies.  See notes/daily_bodies_session7.md.
// =====================================================================

// 16-bit wrap for int16 globals (original stores are word writes).
static int16_t w16(int32_t v) {
    return (int16_t)((uint16_t)(v));
}
static void add16(int16_t *f, int32_t d) { *f = w16(*f + d); }

static bool layers_ok(const DailyWorldIO *io) {
    return io->cell_lo && io->pres && io->plant_cell && io->animal_cell &&
           io->cols > 0 && io->rows > 0 && io->num_cells > 0;
}
static uint8_t cell_at(const uint8_t* layer, int32_t cell,
                     int32_t num_cells) {
    return (cell >= 0 && cell < num_cells) ? layer[cell] : 0;
}

// Sum of cellLo water bits (0x40 each) over the 8 neighbours.
// oob_as_water: _DoDrought counts out-of-bounds neighbours as
// water; the flood/end variants count them as dry.  Reads are
// in-place (earlier conversions this scan are visible), matching
// the original single-buffer walks.
static int32_t neighbour_water_sum(const DailyWorldIO *io,
                                 int32_t cell, bool oob_as_water) {
    const int32_t x = cell % io->cols;
    const int32_t y = cell / io->cols;
    int32_t sum = 0;
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dy == 0) continue;
            const int32_t nx = x + dx;
            const int32_t ny = y + dy;
            if (nx < 0 || nx >= io->cols || ny < 0 || ny >= io->rows) {
                if (oob_as_water) sum += 0x40;
            } else if (io->cell_lo[ny * io->cols + nx] & 0x40) {
                sum += 0x40;
            }
        }
    }
    return sum;
}


/* ---- Data Log wiring (session 13) ------------------------------
 * Recovered formats via dump.c when io->dump_tables is loaded
 * (caller-supplied WINGALF 2501/2502 payloads); see daily.h.
 * Timestamp refreshes from SimState (gYear/gDay/gTimeOfDay)
 * at every record.  Options 0 is the legacy unmodelled
 * sentinel and reads as DUMP_OPT_ALL (see daily.h). */
static DumpLog daily_dump_log(DailyWorldIO *io) {
    if (io->state) {
        io->dump_year = io->state->gYear;
        io->dump_day = io->state->gDay;
        io->dump_time_of_day = io->state->gTimeOfDay;
    }
    DumpLog log;
    DumpLog_init(&log);
    log.out = io->data_log_file;
    log.on = io->data_log_on;
    log.options = io->data_log_options != 0
                      ? (io->data_log_options & 0xffffffu)
                      : (uint32_t)DUMP_OPT_ALL;
    log.tables = io->dump_tables;
    log.year = io->dump_year;
    log.day = io->dump_day;
    log.time_of_day = io->dump_time_of_day;
    return log;
}
static int daily_dump_finish(DailyWorldIO *io, int result) {
    /* Original write error shuts the log down
     * (_gShutDataLogFile); warning/pause are the owner's. */
    if (result < 0) io->data_log_on = false;
    return result;
}
static bool daily_dump_ready(const DailyWorldIO *io) {
    return io && io->data_log_on && io->data_log_file &&
           io->dump_tables;
}
int daily_data_log_legend(DailyWorldIO *io) {
    if (!daily_dump_ready(io)) return 0;
    DumpLog log = daily_dump_log(io);
    const uint8_t *zoo[32];
    const uint8_t *leaf[32];
    for (int i = 0; i < 32; ++i) {
        zoo[i] = io->zoo[i];
        leaf[i] = io->leaf[i];
    }
    return daily_dump_finish(
        io, dump_species_legend(&log, zoo, leaf));
}
int daily_data_log_species_created(DailyWorldIO *io,
                                   uint8_t *proto,
                                   bool is_animal) {
    if (!daily_dump_ready(io) || !proto) return 0;
    DumpLog log = daily_dump_log(io);
    /* _ProcBiologyLab 8:0x48fe/8:0x4bb4: CREA (mode 3),
     * legend iff the dump did not error (original NULL). */
    int result = dump_species_data(
        &log, proto, is_animal ? DUMP_KIND_ANIMAL
                               : DUMP_KIND_PLANT,
        3, NULL);
    if (result < 0) return daily_dump_finish(io, result);
    int legend = daily_data_log_legend(io);
    return legend < 0 ? legend : result;
}
int daily_data_log_species_deleted(DailyWorldIO *io,
                                   uint8_t *proto,
                                   bool is_animal) {
    if (!daily_dump_ready(io) || !proto) return 0;
    DumpLog log = daily_dump_log(io);
    /* _DeleteASpecies 4:0x4c98: DELE (mode 2) at entry;
     * legend at exit is the caller's (see daily.h). */
    return daily_dump_finish(
        io, dump_species_data(
                &log, proto,
                is_animal ? DUMP_KIND_ANIMAL : DUMP_KIND_PLANT,
                2, NULL));
}
int daily_data_log_populate(DailyWorldIO *io, uint8_t *proto,
                            bool is_animal, bool kill) {
    if (!daily_dump_ready(io) || !proto) return 0;
    DumpLog log = daily_dump_log(io);
    return daily_dump_finish(
        io, dump_populate(&log, proto,
                          is_animal ? DUMP_KIND_ANIMAL
                                    : DUMP_KIND_PLANT,
                          kill));
}
int daily_data_log_orgot(DailyWorldIO *io, uint8_t *proto,
                         uint8_t *member, uint8_t *inner,
                         uint8_t *partner, int mode) {
    if (!daily_dump_ready(io)) return 0;
    DumpLog log = daily_dump_log(io);
    return daily_dump_finish(
        io, dump_orgot(&log, proto, member, inner, partner,
                       NULL, mode));
}
int daily_data_log_orgot_sex(DailyWorldIO *io, uint8_t *proto,
                             uint8_t *member_a,
                             uint8_t *member_b, bool asexual) {
    if (!daily_dump_ready(io)) return 0;
    DumpLog log = daily_dump_log(io);
    return daily_dump_finish(
        io, dump_orgot_sex(&log, proto, member_a, member_b,
                           asexual));
}
int daily_data_log_history(DailyWorldIO *io, uint8_t species,
                           int16_t kind, int16_t event) {
    if (!daily_dump_ready(io) || !io->dump_history_texts ||
        event <= 0)
        return 0;
    /* _RecordHistory 10:0xd7ec stored code: kind 0 (animal)
     * sets bit 7; species 0xff = no species.  History text
     * is parsed string event-1 (arena+event*4, shifted
     * _db_LoadStrings indexing; id 1000 at seg14:0xaf6e). */
    const char *text = dump_string_table_get(
        io->dump_history_texts, (size_t)(event - 1));
    if (!text) return 0;
    uint8_t code = species == 0xff
                       ? 0xff
                       : (uint8_t)(species |
                                   (kind == 0 ? 0x80 : 0));
    uint8_t *proto = NULL;
    if (species != 0xff && (species & 0x7f) < 32)
        proto = kind == 0 ? io->zoo[species & 0x7f]
                          : io->leaf[species & 0x7f];
    DumpLog log = daily_dump_log(io);
    return daily_dump_finish(
        io, dump_history_event(&log, code, proto,
                               (uint32_t)event, text));
}

static void history(DailyWorldIO *io, uint8_t species, int16_t kind,
             int16_t event) {
    /* _RecordHistory (10:0xd832) dumps HIST before its
     * dedup check, gated on history enabled + event != 0.
     * Without loaded history texts this is a no-op. */
    if (io->history_enabled && event != 0)
        (void)daily_data_log_history(io, species, kind, event);
    if (io->record_history_hook.fn) {
        io->record_history_hook.fn(io->record_history_hook.ctx, species, kind, event);
    } else if (io->bio) {
        record_history(io->bio, io->state, io->history_enabled, species,
                       kind, event, NULL);
    }
}
static void dialog(DailyWorldIO *io, int16_t code) {
    if (io->show_disaster_dialog.fn) io->show_disaster_dialog.fn(io->show_disaster_dialog.ctx, code);
}
static void song(DailyWorldIO *io, int16_t code) {
    if (io->begin_song.fn) io->begin_song.fn(io->begin_song.ctx, code);
}
static void disaster_over(DailyWorldIO *io, int16_t news,
                   int16_t event) {
    // _DisasterOver(newsFlash[news], ..., 0xff, 0xff, event): the
    // original also records history event (verified in the
    // _DisasterOver decompilation tail usage at call sites: event
    // is its last argument).  Owner hook decides presentation;
    // history is recorded here when no hook consumes it.
    if (io->disaster_over.fn)
        io->disaster_over.fn(io->disaster_over.ctx, news, event);
    else
        history(io, 0xff, 0xff, event);
}

// Infect/clear member[8] bit1 over all animal cells (plague/STD
// start/end share this scan; start rolls Random per occupied
// cell, end clears unconditionally).  Gated on world population
// nonzero in the originals (caller checks).
static void plague_scan(DailyWorldIO *io, bool infect) {
    if (!layers_ok(io) || !io->find_animal.fn) return;
    for (int32_t cell = 0; cell < io->num_cells; ++cell) {
        if (!(io->animal_cell[cell] & 0x80)) continue;
        if (infect) {
            const uint16_t roll =
                (uint16_t)(SimRng_random(io->rng)) & 0x7f;
            if (roll >= (uint16_t)(io->state->gPlaguePct))
                continue;
        }
        {
            uint8_t *m = io->find_animal.fn(io->find_animal.ctx, cell);
            if (m)
                m[8] = infect ? (uint8_t)(m[8] | 2)
                              : (uint8_t)(m[8] & 0xfd);
        }
    }
}

static int32_t count_cell_lo_bit(const DailyWorldIO *io, uint8_t bit) {
    int32_t n = 0;
    if (!io->cell_lo) return 0;
    for (int32_t i = 0; i < io->num_cells; ++i)
        if (io->cell_lo[i] & bit) ++n;
    return n;
}

// Flood/drought start/end cell conversions shared by
// _StartFlood/_StartDrought/_GenerateDisaster cases 7/8.
static void convert_riverbeds_to_water(DailyWorldIO *io) {
    for (int32_t i = 0; i < io->num_cells; ++i)
        if (!(io->cell_lo[i] & 0x40) && (io->cell_lo[i] & 0x80))
            io->cell_lo[i] = (uint8_t)(io->cell_lo[i] | 0x44);
}
static void convert_water_to_dry(DailyWorldIO *io) {
    for (int32_t i = 0; i < io->num_cells; ++i)
        if ((io->cell_lo[i] & 0x40) && !(io->cell_lo[i] & 0x80))
            io->cell_lo[i] =
                (uint8_t)((io->cell_lo[i] & 0xbf) | 4);
}

static void adjust_temp(DailyWorldIO *io, int32_t d) {
    add16(&io->weather->year_temp_factor, d);
    add16(&io->weather->shifted_temp, d / 8);
    io->state->gYearTempFactor = io->weather->year_temp_factor;
}
static void adjust_rain(DailyWorldIO *io, int32_t d) {
    add16(&io->weather->year_rain_factor, d);
    add16(&io->weather->shifted_rain, d / 8);
    io->state->gYearRainFactor = io->weather->year_rain_factor;
}


void do_drought(DailyWorldIO *io) {
    if (!layers_ok(io)) return;
    for (int32_t cell = 0; cell < io->num_cells; ++cell) {
        if (!(io->cell_lo[cell] & 0x40)) continue;
        const int32_t sum = neighbour_water_sum(io, cell, true);
        // Convert when <=6 water neighbours and the odds roll
        // passes, or unconditionally at 0 (roll still drawn when
        // sum < 0x1c0 -- short-circuit order preserved).
        bool convert = false;
        if (sum < 0x1c0) {
            const uint16_t roll =
                (uint16_t)(SimRng_random(io->rng)) & 0x7f;
            convert = roll < (uint16_t)(
                                 io->state->gFloodDroughtOdds);
        }
        if (sum == 0) convert = true;
        if (convert)
            io->cell_lo[cell] =
                (uint8_t)((io->cell_lo[cell] & 0xbf) | 4);
    }
    io->state->gDrawAllMapCells = 1;
    io->state->gEndDroughtCount = w16(io->state->gEndDroughtCount + 1);
}

void end_drought(DailyWorldIO *io) {
    if (!layers_ok(io)) return;
    if (io->state->gEndDroughtCount == 1) {
        convert_riverbeds_to_water(io);
        io->state->gDrawAllMapCells = 1;
        io->state->gEndingDrought = 0;
        return;
    }
    for (int32_t cell = 0; cell < io->num_cells; ++cell) {
        // Random is drawn for every cell, before the cell test.
        const uint16_t roll =
            (uint16_t)(SimRng_random(io->rng)) & 0x7f;
        if (roll >= (uint16_t)(io->state->gFloodDroughtOdds))
            continue;
        if ((io->cell_lo[cell] & 0x40) || !(io->cell_lo[cell] & 0x80))
            continue;
        if (neighbour_water_sum(io, cell, false) != 0)
            io->cell_lo[cell] =
                (uint8_t)(io->cell_lo[cell] | 0x44);
    }
    io->state->gDrawAllMapCells = 1;
    io->state->gEndDroughtCount = w16(io->state->gEndDroughtCount - 1);
}

void do_flood(DailyWorldIO *io) {
    if (!layers_ok(io)) return;
    for (int32_t cell = 0; cell < io->num_cells; ++cell) {
        if ((io->cell_lo[cell] & 0x40) ||
            (io->pres[cell] & 0x78) != 8)
            continue;
        const int32_t sum = neighbour_water_sum(io, cell, false);
        bool convert = false;
        if (sum > 0x40) {
            const uint16_t roll =
                (uint16_t)(SimRng_random(io->rng)) & 0x7f;
            convert = roll < (uint16_t)(
                                 io->state->gFloodDroughtOdds);
        }
        if (sum == 0x200) convert = true;  // all 8 neighbours water
        if (convert)
            io->cell_lo[cell] =
                (uint8_t)(io->cell_lo[cell] | 0x44);
    }
    io->state->gDrawAllMapCells = 1;
    io->state->gEndFloodCount = w16(io->state->gEndFloodCount + 1);
}

void end_flood(DailyWorldIO *io) {
    if (!layers_ok(io)) return;
    if (io->state->gEndFloodCount == 1) {
        convert_water_to_dry(io);
        io->state->gEndingFlood = 0;
        return;
    }
    for (int32_t cell = 0; cell < io->num_cells; ++cell) {
        const uint16_t roll =
            (uint16_t)(SimRng_random(io->rng)) & 0x7f;
        if (roll >= (uint16_t)(io->state->gFloodDroughtOdds))
            continue;
        if (!(io->cell_lo[cell] & 0x40) || (io->cell_lo[cell] & 0x80))
            continue;
        if (neighbour_water_sum(io, cell, false) < 0x200)
            io->cell_lo[cell] =
                (uint8_t)((io->cell_lo[cell] & 0xbf) | 4);
    }
    io->state->gDrawAllMapCells = 1;
    io->state->gEndFloodCount = w16(io->state->gEndFloodCount - 1);
}

void end_the_plague(DailyWorldIO *io) {
    if (io->state->gWorldPopulation != 0) plague_scan(io, false);
    disaster_over(io, 2, 0xc);  // newsFlash[2], event 12
    io->state->gAutoPlagueDisaster = 0;
    io->state->gPlagueInProgress = 0;
    io->state->gPlagueOrSTDInProgress = io->state->gSTDInProgress;
    io->state->gDrawAllMapCells = 1;
}

void end_the_std(DailyWorldIO *io) {
    if (io->state->gWorldPopulation != 0) plague_scan(io, false);
    disaster_over(io, 3, 0xe);
    io->state->gAutoSTDDisaster = 0;
    io->state->gSTDInProgress = 0;
    io->state->gDrawAllMapCells = 1;
    io->state->gPlagueOrSTDInProgress = io->state->gPlagueInProgress;
}

static void start_plague_common(DailyWorldIO *io, bool is_std) {
    io->state->gPlaguePct = io->state->gOptionKey == 1 ? 0x1e : 8;
    if (io->state->gWorldPopulation == 0) {
        io->state->gPlagueInProgress = 0;
        io->state->gSTDInProgress = 0;
    } else {
        plague_scan(io, true);
    }
    if (!is_std && io->state->gMusicOn == 0) {
        if (io->play_sound.fn) io->play_sound.fn(io->play_sound.ctx, 0);
    } else {
        song(io, 5);
    }
    dialog(io, is_std ? 2 : 1);
    history(io, 0xff, 0xff, is_std ? 0xd : 0xb);
}

void start_the_plague(DailyWorldIO *io) { start_plague_common(io, false); }
void start_the_std(DailyWorldIO *io) { start_plague_common(io, true); }

void daily_start_heat_wave(DailyWorldIO *io) {
    song(io, 8);
    dialog(io, 0);
    history(io, 0xff, 0xff, 7);
    adjust_temp(io, 8);
}
void daily_start_cold_wave(DailyWorldIO *io) {
    song(io, 8);
    dialog(io, 8000);
    history(io, 0xff, 0xff, 5);
    adjust_temp(io, -8);
}
void daily_end_heat_wave(DailyWorldIO *io) {
    disaster_over(io, 5, 8);
    adjust_temp(io, -8);
    io->state->gAutoHeatDisaster = 0;
    io->state->gHeatWaveInProgress = 0;
}
void daily_end_cold_wave(DailyWorldIO *io) {
    disaster_over(io, 6, 6);
    adjust_temp(io, 8);
    io->state->gAutoColdDisaster = 0;
    io->state->gColdWaveInProgress = 0;
}

void start_drought(DailyWorldIO *io) {
    if (!layers_ok(io)) return;
    if (count_cell_lo_bit(io, 0x40) == 0) {
        dialog(io, 0x3eb);  // _ShowGeneralDialog misc string
        io->state->gDroughtInProgress = 0;
        return;
    }
    io->state->gFloodDroughtOdds = io->state->gOptionKey == 1 ? 0x28 : 0xe;
    song(io, 8);
    dialog(io, 0x1f41);
    history(io, 0xff, 0xff, 0x2a);
    if (io->state->gEndFloodCount != 0) {
        convert_water_to_dry(io);
        io->state->gEndingFlood = 0;
        io->state->gEndFloodCount = 0;
    }
    do_drought(io);
    io->state->gEndingDrought = 0;
    io->state->gEndDroughtCount = 0;
    adjust_rain(io, -8);
}

void start_flood(DailyWorldIO *io) {
    if (!layers_ok(io)) return;
    if (count_cell_lo_bit(io, 0x80) == 0 ||
        count_cell_lo_bit(io, 0x40) == io->num_cells) {
        dialog(io, 0x3eb);
        io->state->gFloodInProgress = 0;
        return;
    }
    io->state->gFloodDroughtOdds = io->state->gOptionKey == 1 ? 0x48 : 0x20;
    song(io, 8);
    dialog(io, 0x1f43);
    history(io, 0xff, 0xff, 9);
    if (io->state->gEndDroughtCount != 0) {
        convert_riverbeds_to_water(io);
        io->state->gDrawAllMapCells = 1;
        io->state->gEndingDrought = 0;
        io->state->gEndDroughtCount = 0;
    }
    do_flood(io);
    io->state->gEndingFlood = 0;
    io->state->gEndFloodCount = 0;
}

void start_a_fire(DailyWorldIO *io, int32_t count) {
    if (!layers_ok(io)) return;
    int32_t started = 0;
    const int32_t attempts = io->num_cells / 4;
    const uint32_t mask =
        (uint32_t)(io->num_cells - 1);
    for (int32_t i = 0; i < attempts; ++i) {
        const uint32_t cell =
            (uint16_t)(SimRng_q_random(io->rng)) & mask;
        if (cell >= (uint32_t)(io->num_cells)) continue;
        if ((io->plant_cell[cell] & 0x80) &&
            !(io->cell_lo[cell] & 0x40) &&
            (io->plant_cell[cell] & 0x60)) {
            io->pres[cell] =
                (uint8_t)((io->pres[cell] & 0xf8) | 6);
            io->cell_lo[cell] =
                (uint8_t)(io->cell_lo[cell] | 4);
            if (++started == count) break;
        }
    }
    if (started != 0) {
        if (io->play_sound.fn) io->play_sound.fn(io->play_sound.ctx, 2);
        io->state->gDrawAllMapCells = 1;
        io->state->gDrawAllEditTiles = 1;
        dialog(io, 0x1f42);
        history(io, 0xff, 0xff, 0x10);
        return;
    }
    if (io->state->gAutoFireDisaster == 0) disaster_over(io, 1, 0);
    io->state->gFireInProgress = 0;
    io->state->gAutoFireDisaster = 0;
}

void do_fire_cell(DailyWorldIO *io, int32_t cell) {
    if (!layers_ok(io) || cell < 0 || cell >= io->num_cells) return;
    static const int kDx[8] = {-1, 0, 1, 1, 1, 0, -1, -1};
    static const int kDy[8] = {-1, -1, -1, 0, 1, 1, 1, 0};
    const int dir =
        (uint16_t)(SimRng_q_random(io->rng)) & 7;
    const int32_t x = cell % io->cols;
    const int32_t y = cell / io->cols;
    const int32_t nx = x + kDx[dir];
    const int32_t ny = y + kDy[dir];
    if (nx >= 0 && nx < io->cols && ny >= 0 && ny < io->rows) {
        const int32_t n = ny * io->cols + nx;
        if ((io->pres[n] & 7) != 6 && (io->plant_cell[n] & 0x80) &&
            !(io->cell_lo[n] & 0x40) && (io->plant_cell[n] & 0x60)) {
            io->pres[n] =
                (uint8_t)((io->pres[n] & 0xf8) | 6);
            io->cell_lo[n] =
                (uint8_t)(io->cell_lo[n] | 4);
            if ((io->animal_cell[n] & 0x80) && io->kill_orgot.fn)
                io->kill_orgot.fn(io->kill_orgot.ctx, true,
                              (int16_t)(
                                  io->animal_cell[n] & 0x1f),
                              n);
        }
    }
    if ((io->animal_cell[cell] & 0x80) && io->kill_orgot.fn)
        io->kill_orgot.fn(io->kill_orgot.ctx, 
            true, (int16_t)(io->animal_cell[cell] & 0x1f),
            cell);
    // Plant death roll: QRandom&7 == 0 (1/8 per fire step).
    if (((uint16_t)(SimRng_q_random(io->rng)) & 7) == 0) {
        if ((uint8_t)(io->state->gErosionFactor) != 0) {
            const uint8_t bits = io->cell_lo[cell] & 0x38;
            if (((uint16_t)(SimRng_q_random(io->rng)) & 3) ==
                    0 &&
                bits < 0x38) {
                io->cell_lo[cell] = (uint8_t)(
                    (io->cell_lo[cell] & 0xc7) | (bits + 8));
            }
        }
        if ((io->plant_cell[cell] & 0x60) && io->kill_orgot.fn)
            io->kill_orgot.fn(io->kill_orgot.ctx, false,
                          (int16_t)(
                              io->plant_cell[cell] & 0x1f),
                          cell);
    }
}

void do_fire(DailyWorldIO *io) {
    if (!layers_ok(io)) return;
    if (((uint16_t)(SimRng_random(io->rng)) & 0x7f) < 2 &&
        io->play_sound.fn)
        io->play_sound.fn(io->play_sound.ctx, 2);
    // Original visits cells in permute_cell_index order (bit swaps
    // 1<->10, 4<->8 on the low word; high word & 0xf passes
    // through).  In-place: newly lit cells ahead in the order can
    // burn again the same step.
    for (int32_t i = 0; i < io->num_cells; ++i) {
        const uint32_t lo = (uint16_t)(i);
        uint32_t p = lo & ~0x0512u;
        p |= ((lo >> 1) & 1u) << 10;
        p |= ((lo >> 10) & 1u) << 1;
        p |= ((lo >> 4) & 1u) << 8;
        p |= ((lo >> 8) & 1u) << 4;
        const int32_t cell =
            (int32_t)(p | (uint32_t)(i & ~0xffff));
        if (cell < io->num_cells && (io->pres[cell] & 7) == 6)
            do_fire_cell(io, cell);
    }
    io->state->gDrawAllEditTiles = 1;
}

void daily_check_if_fire_out(DailyWorldIO *io) {
    if (!layers_ok(io)) return;
    for (int32_t i = 0; i < io->num_cells; ++i)
        if ((io->pres[i] & 7) == 6) return;
    disaster_over(io, 4, 0x11);
    io->state->gFireInProgress = 0;
    io->state->gAutoFireDisaster = 0;
}

void do_dozer(DailyWorldIO *io) {
    if (!layers_ok(io)) return;
    SimState *s = io->state;
    if (((uint16_t)(SimRng_random(io->rng)) & 0x7f) == 0 &&
        io->play_sound.fn)
        io->play_sound.fn(io->play_sound.ctx, 4);
    if (((uint16_t)(SimRng_random(io->rng)) & 0x7f) < 0x1c)
        s->gDozerDir =
            (int16_t)(SimRng_q_random(io->rng)) & 7;
    int32_t cell = s->gDozerCellnum;
    if (cell < 0 || cell >= io->num_cells) cell = 0;
    int32_t x = cell % io->cols;
    int32_t y = cell / io->cols;
    // Bounce off edges (dir pairs: 0/1 up, 2/3 right, 4/5 down,
    // 6/7 left).
    switch (s->gDozerDir & 7) {
        case 0: case 1: if (y == 0) s->gDozerDir = 5; break;
        case 2: case 3: if (x == io->cols - 1) s->gDozerDir = 7; break;
        case 4: case 5: if (y == io->rows - 1) s->gDozerDir = 1; break;
        default: if (x == 0) s->gDozerDir = 3; break;
    }
    if (((uint16_t)(SimRng_random(io->rng)) & 0x7f) < 0x14) {
        io->pres[cell] = (uint8_t)(io->pres[cell] | 7);
    } else if (((uint16_t)(SimRng_random(io->rng)) & 0x7f) <
               8) {
        io->pres[cell] = (uint8_t)(io->pres[cell] | 4);
    }
    io->cell_lo[cell] = (uint8_t)(io->cell_lo[cell] | 4);
    switch (s->gDozerDir & 7) {
        case 0: case 1: --y; break;
        case 2: case 3: ++x; break;
        case 4: case 5: ++y; break;
        default: --x; break;
    }
    // Original does not clamp after the bounce check: at a corner
    // the new cell can leave the grid (heap write in the
    // original).  Guarded here (documented deviation).
    if (x < 0 || x >= io->cols || y < 0 || y >= io->rows) return;
    cell = y * io->cols + x;
    s->gDozerCellnum = cell;
    io->cell_lo[cell] = (uint8_t)(io->cell_lo[cell] & 0x3f);
    io->pres[cell] = (uint8_t)(
        ((io->pres[cell] & 0x87) | 8) & 0xf8);
    io->cell_lo[cell] = (uint8_t)(io->cell_lo[cell] | 4);
    if ((io->plant_cell[cell] & 0x80) && io->kill_orgot.fn)
        io->kill_orgot.fn(io->kill_orgot.ctx, false,
                      (int16_t)(io->plant_cell[cell] & 0x1f),
                      cell);
    if ((io->animal_cell[cell] & 0x80) && io->kill_orgot.fn)
        io->kill_orgot.fn(io->kill_orgot.ctx, true,
                      (int16_t)(io->animal_cell[cell] & 0x1f),
                      cell);
    io->pres[cell] = (uint8_t)(io->pres[cell] & 0xf8);
}

static void mountain_neighbour(const DailyWorldIO *io, const uint8_t *cur,
                               int32_t nx, int32_t ny, int32_t *level) {
    if (nx < 0 || nx >= io->cols || ny < 0 || ny >= io->rows) return;
    const int32_t n = cur[ny * io->cols + nx] & 0x78;
    if (n > *level) *level = n;
}

void smooth_the_mountains(DailyWorldIO *io, int32_t threshold) {
    if (!layers_ok(io)) return;
    // _SwapCellHi double buffer: pres <-> scratch (gNextPtr).
    // Every cell is written each pass, so scratch contents never
    // leak; after 20 (even) passes the result is back in pres.
    SlBytes scratch;
    sl_bytes_init(&scratch);
    sl_bytes_resize(&scratch, (size_t)(io->num_cells));
    uint8_t *cur = io->pres;
    uint8_t *next = scratch.data;
    for (int pass = 0; pass < 20; ++pass) {
        for (int32_t cell = 0; cell < io->num_cells; ++cell) {
            const uint8_t pres = cur[cell];
            if ((pres & 0x78) != 8) {
                next[cell] = pres;
                continue;
            }
            const int32_t x = cell % io->cols;
            const int32_t y = cell / io->cols;
            int32_t level = 8;
            mountain_neighbour(io, cur, x, y - 1, &level);
            mountain_neighbour(io, cur, x, y + 1, &level);
            mountain_neighbour(io, cur, x - 1, y, &level);
            mountain_neighbour(io, cur, x + 1, y, &level);
            if (level <= threshold) {
                next[cell] = pres;
                continue;
            }
            const uint16_t roll =
                (uint16_t)(SimRng_q_random(io->rng)) & 0xf;
            int32_t new_level;
            if (roll == 0) {
                if (level > 0x77) {
                    next[cell] = pres;
                    continue;
                }
                new_level = level + 8;
            } else if (roll > 0xd) {
                next[cell] = pres;
                continue;
            } else if (roll > 7 && level > 0x10) {
                new_level = level - 0x10;
            } else {
                new_level = level - 8;
            }
            next[cell] = (uint8_t)(
                (pres & 0x87) | new_level);
            io->cell_lo[cell] = (uint8_t)(
                (io->cell_lo[cell] | 4) & 0x3f);
        }
        {
            uint8_t *tmp = cur;
            cur = next;
            next = tmp;
        }
        if (io->service_song.fn) io->service_song.fn(io->service_song.ctx);
    }
    if (cur != io->pres)
        memcpy(io->pres, cur, (size_t)(io->num_cells));
    sl_bytes_free(&scratch);
}

int32_t dirty_log64x(uint32_t value) {
    if (value < 2) return 0;  // original: 0 -> 0, 1 -> table[0]
    // 32 words at seg15:0x2ee (const data, loader_view-verified).
    static const int16_t kTable[32] = {
        0,   3,   24,  34,  41,  48,  54,  60,  65,  70,  74,
        78,  82,  85,  88,  91,  94,  97,  100, 102, 105, 107,
        109, 111, 113, 115, 117, 119, 121, 123, 124, 126};
    int32_t e = 0;
    /* Session 23: value >= 2^31 reached e=31 and shifted by 32
     * (UBSan); floor(log2) for u32 caps at 31. */
    while (e < 31 && (value >> (e + 1)) != 0) ++e;
    // Original 32-bit shift loops wrap identically: shifting
    // 0xffffffff left by e+5 (>= 32 when e >= 27) yields the
    // truncated result below, and value<<5 truncates too.
    const uint32_t shifted =
        e + 5 >= 32 ? 0u : (0xffffffffu << (e + 5));
    const uint32_t dividend = shifted + (value << 5);
    const uint32_t q = dividend / (1u << e);
    // q is provably < 32 (dividend wraps to < 32*(1<<e)); clamp
    // defensively rather than reading past the table.
    const uint32_t index = q < 32 ? q : 31;
    return (kTable[index] >> 1) + e * 64;
}


// ---- Session 9: menu-disaster bodies + _DrawCrater -------------

void daily_end_of_flood(DailyWorldIO *io) {
    disaster_over(io, 7, 10);  // newsFlash[7], event 10
    io->state->gEndingFlood = 1;
    io->state->gAutoFloodDisaster = 0;
    io->state->gFloodInProgress = 0;
}

void daily_end_of_drought(DailyWorldIO *io) {
    disaster_over(io, 8, 0x2b);  // newsFlash[8], event 43
    io->state->gEndingDrought = 1;
    adjust_rain(io, 8);  // gYearRainFactor += 8, shifted += 1
    io->state->gAutoDroughtDisaster = 0;
    io->state->gDroughtInProgress = 0;
}

void start_dozer(DailyWorldIO *io) {
    if (!layers_ok(io)) return;
    // Up to numCells tries for a dry (cellLo bit 0x40 clear)
    // cell; the draw is QRandom & (gNumCells-1) as a 32-bit
    // value, so shipped power-of-two grids stay in range.
    const uint32_t mask = (uint32_t)(io->num_cells - 1);
    int32_t cell = 0;
    bool found = false;
    for (int32_t tries = 0; tries < io->num_cells; ++tries) {
        cell = (int32_t)((uint16_t)SimRng_q_random(io->rng) & mask);
        if (cell < io->num_cells && !(io->cell_lo[cell] & 0x40)) {
            found = true;
            break;
        }
    }
    if (!found) {
        disaster_over(io, 10, 0);  // newsFlash[10], event 0
        io->state->gPoacherInProgress = 0;
        return;
    }
    io->state->gDozerCellnum = cell;
    song(io, 4);
    dialog(io, 5);
    history(io, 0xff, 0xff, 0x12);
    io->state->gDozerDir =
        (int16_t)((uint16_t)SimRng_q_random(io->rng) & 7);
}

void end_dozer(DailyWorldIO *io) {
    disaster_over(io, 9, 0x13);  // newsFlash[9], event 19
    io->state->gPoacherInProgress = 0;
    io->state->gAutoPoacherDisaster = 0;
}

void extinguish_fires(DailyWorldIO *io) {
    if (!layers_ok(io)) return;
    for (int32_t cell = 0; cell < io->num_cells; ++cell) {
        if ((io->pres[cell] & 7) != 6) continue;
        if ((uint8_t)io->state->gErosionFactor != 0) {
            const uint8_t bits = io->cell_lo[cell] & 0x38;
            if (((uint16_t)SimRng_q_random(io->rng) & 3) == 0 &&
                bits < 0x38)
                io->cell_lo[cell] = (uint8_t)(
                    (io->cell_lo[cell] & 0xc7) | (bits + 8));
        }
        if ((io->plant_cell[cell] & 0x60) && io->kill_orgot.fn)
            io->kill_orgot.fn(io->kill_orgot.ctx, false,
                              (int16_t)(io->plant_cell[cell] & 0x1f),
                              cell);
    }
    disaster_over(io, 4, 0x11);  // newsFlash[4], event 17
    io->state->gAutoFireDisaster = 0;
    io->state->gDrawAllMapCells = 1;
    io->state->gDrawAllEditTiles = 1;
}

// _DrawCrater const tables (seg15): per size class, radius R,
// inset A[dy] and interior width B[dy] for dy in [0,R).
static const struct {
    int32_t radius;
    uint8_t inset[32];
    uint8_t interior[32];
} kCraterTables[4] = {
    {8,
     {6, 4, 3, 2, 1, 1, 0, 0},
     {2, 3, 2, 2, 2, 1, 2, 1}},
    {12,
     {10, 7, 5, 4, 3, 2, 2, 1, 1, 1, 0, 0},
     {2, 4, 3, 2, 2, 2, 1, 2, 1, 1, 2, 1}},
    {20,
     {17, 13, 10, 9, 8, 7, 6, 5, 4, 3, 2, 2, 2, 1, 1, 1, 1, 0, 0, 0},
     {3, 5, 4, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 2, 1, 1, 1, 2, 1, 1}},
    {32,
     {29, 24, 20, 18, 16, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 5,
      4, 4, 3, 3, 2, 2, 2, 2, 1, 1, 1, 1, 1, 0, 0, 0},
     {3, 8, 10, 9, 6, 5, 4, 4, 3, 3, 3, 3, 3, 3, 3, 2,
      3, 2, 3, 2, 3, 3, 3, 2, 3, 3, 3, 2, 2, 3, 2, 2}},
};

// One crater cell.  interior=false is the rim segment (level 8,
// water bits per clear_water, Random sparkle roll after the
// kills); interior=true draws QRandom first (only called for
// in-bounds cells, as in the original) for the mountain level.
// Segment order per row is rim, interior, rim, interior, so
// interior cells are written twice; RNG order follows that.
static void crater_cell(DailyWorldIO *io, int32_t x, int32_t y,
                        bool interior, bool clear_water) {
    if (x < 0 || x >= io->cols || y < 0 || y >= io->rows) return;
    const int32_t cell = y * io->cols + x;
    if (interior) {
        const uint16_t roll = (uint16_t)SimRng_q_random(io->rng);
        io->pres[cell] = (uint8_t)((io->pres[cell] & 0x87) |
                                   ((roll & 0x38) + 0x38));
        io->cell_lo[cell] = (uint8_t)((io->cell_lo[cell] | 4) & 0x3f);
    } else {
        io->pres[cell] = (uint8_t)((io->pres[cell] & 0x87) | 8);
        io->cell_lo[cell] = (uint8_t)(io->cell_lo[cell] | 4);
        io->cell_lo[cell] = clear_water
            ? (uint8_t)(io->cell_lo[cell] & 0x3f)
            : (uint8_t)(io->cell_lo[cell] | 0xc0);
    }
    if ((io->plant_cell[cell] & 0x80) && io->kill_orgot.fn)
        io->kill_orgot.fn(io->kill_orgot.ctx, false,
                          (int16_t)(io->plant_cell[cell] & 0x1f), cell);
    if ((io->animal_cell[cell] & 0x80) && io->kill_orgot.fn)
        io->kill_orgot.fn(io->kill_orgot.ctx, true,
                          (int16_t)(io->animal_cell[cell] & 0x1f), cell);
    io->pres[cell] = (uint8_t)(io->pres[cell] & 0xf8);
    if (!interior &&
        ((uint16_t)SimRng_random(io->rng) & 0x7f) < 2)
        io->pres[cell] = (uint8_t)(io->pres[cell] | 3);
}

void draw_crater(DailyWorldIO *io, bool big) {
    (void)big;  // original never reads the argument
    if (!layers_ok(io)) return;
    if (io->play_sound.fn) io->play_sound.fn(io->play_sound.ctx, 1);
    // cmp ax,1 / sbb / neg: flag set iff (QRandom & 3) == 0.
    const bool clear_water =
        ((uint16_t)SimRng_q_random(io->rng) & 3) == 0;
    int32_t size_class = 0;
    switch (io->state->gWorldSize) {
        case 0:
            size_class =
                (int32_t)((uint16_t)SimRng_q_random(io->rng) & 1);
            break;
        case 1:
            size_class =
                (int32_t)((uint16_t)SimRng_q_random(io->rng) & 3);
            if (size_class == 3) size_class = 2;
            break;
        case 4:
        case 0x10:
            size_class =
                (int32_t)((uint16_t)SimRng_q_random(io->rng) & 3);
            break;
        default:
            // Uninitialised size class in the original; defined
            // as class 0 with no QRandom draw (see daily.h).
            size_class = 0;
            break;
    }
    const int32_t radius = kCraterTables[size_class].radius;
    const int32_t x0 =
        (int32_t)((uint16_t)SimRng_q_random(io->rng) &
                  (uint32_t)(io->cols - 1)) -
        radius;
    const int32_t y0 =
        (int32_t)((uint16_t)SimRng_q_random(io->rng) &
                  (uint32_t)(io->rows - 1)) -
        radius;
    for (int32_t dy = 0; dy < radius; ++dy) {
        const int32_t inset = kCraterTables[size_class].inset[dy];
        const int32_t interior =
            kCraterTables[size_class].interior[dy];
        // Top row y0+dy, then mirrored row y0+2R-dy-1; the
        // original duplicates the segment code for both.
        for (int mirror = 0; mirror < 2; ++mirror) {
            const int32_t y = mirror == 0
                                  ? y0 + dy
                                  : y0 + 2 * radius - dy - 1;
            int32_t x;
            for (x = inset; x < radius; ++x)
                crater_cell(io, x0 + x, y, false, clear_water);
            for (x = inset; x < inset + interior; ++x)
                crater_cell(io, x0 + x, y, true, clear_water);
            if (inset != radius)
                for (x = radius; x < 2 * radius - inset; ++x)
                    crater_cell(io, x0 + x, y, false, clear_water);
            for (x = 2 * radius - inset - interior;
                 x < 2 * radius - inset; ++x)
                crater_cell(io, x0 + x, y, true, clear_water);
        }
    }
}

void do_comet_strike(DailyWorldIO *io) {
    SimState *s = io->state;
    const int16_t music = s->gMusicOn;
    const int16_t animal_sound = s->gAnimalSoundOn;
    s->gMusicOn = 0;
    s->gAnimalSoundOn = 0;
    if (s->gOptionKey == 1) {
        // BUG-PRESERVED: world sizes other than 0/1/4/0x10 leave
        // the crater count uninitialised in the original; defined
        // as 0 here (no craters, no QRandom draw).
        int32_t craters = -1;
        switch (s->gWorldSize) {
            case 0x10: craters = (uint16_t)(SimRng_q_random(io->rng)) & 0x1f; break;
            case 0: craters = (uint16_t)(SimRng_q_random(io->rng)) & 3; break;
            case 1: craters = (uint16_t)(SimRng_q_random(io->rng)) & 7; break;
            case 4: craters = (uint16_t)(SimRng_q_random(io->rng)) & 0xf; break;
            default: craters = 0; break;
        }
        for (int32_t i = 0; i < craters; ++i) {
            if (io->draw_crater.fn)
                io->draw_crater.fn(io->draw_crater.ctx, true);
            else
                draw_crater(io, true);
        }
    } else if (io->draw_crater.fn) {
        io->draw_crater.fn(io->draw_crater.ctx, false);
    } else {
        draw_crater(io, false);
    }
    if (io->smooth_mountains.fn)
        io->smooth_mountains.fn(io->smooth_mountains.ctx);
    else
        smooth_the_mountains(io, 0x10);  // _SmoothTheMountains(0x10)
    s->gMusicOn = music;
    s->gAnimalSoundOn = animal_sound;
    dialog(io, 3);
    history(io, 0xff, 0xff, 0xf);
    if (s->gColdWaveInProgress == 0) {
        if (s->gHeatWaveInProgress != 0) daily_end_heat_wave(io);
        daily_start_cold_wave(io);
        s->gColdWaveInProgress = 1;
    }
    // Climate scramble: full-byte QRandom vars, peak quadrant bits.
    s->gYearDayLenVar =
        (int16_t)((uint8_t)(SimRng_q_random(io->rng)));
    s->gYearRainfallVar =
        (int16_t)((uint8_t)(SimRng_q_random(io->rng)));
    s->gYearTempVar =
        (int16_t)((uint8_t)(SimRng_q_random(io->rng)));
    s->gYearDayLenPeak = (int16_t)(
        (uint16_t)(SimRng_q_random(io->rng)) & 0xc0);
    s->gYearRainfallPeak = (int16_t)(
        (uint16_t)(SimRng_q_random(io->rng)) & 0xc0);
    s->gYearTempPeak = (int16_t)(
        (uint16_t)(SimRng_q_random(io->rng)) & 0xc0);
    s->gRedrawWeather = 1;
}

typedef struct TeleportCtx {
    DailyWorldIO *io;
    int32_t pop;
    int32_t seen;
    uint32_t mask;
} TeleportCtx;
static void teleport_member_cb(void *ctx, uint8_t *member) {
    TeleportCtx *c = (TeleportCtx *)ctx;
    DailyWorldIO *io = c->io;
    if (c->seen >= c->pop || !(member[8] & 1)) return;
    ++c->seen;
    const int32_t cell =
        io->member_cell.fn ? io->member_cell.fn(io->member_cell.ctx, member)
                           : -1;
    if (cell < 0 || cell >= io->num_cells) return;
    for (int attempt = 0; attempt < 10; ++attempt) {
        const uint32_t dest =
            (uint16_t)(SimRng_q_random(io->rng)) & c->mask;
        if (dest >= (uint32_t)(io->num_cells)) continue;
        if (io->animal_cell[dest] & 0x80) continue;
        io->animal_cell[dest] = io->animal_cell[cell];
        io->animal_cell[cell] = 0;
        if (io->move_animal_cell.fn)
            io->move_animal_cell.fn(io->move_animal_cell.ctx, member, cell,
                                    (int32_t)(dest));
        break;
    }
}

void teleport_disaster(DailyWorldIO *io) {
    if (!layers_ok(io)) return;
    if (io->state->gPlantPopulation + io->state->gAnimalPopulation == 0)
        return;
    if (io->play_sound.fn) io->play_sound.fn(io->play_sound.ctx, 3);
    dialog(io, 4);
    const uint32_t mask =
        (uint32_t)(io->num_cells - 1);
    // Plants: scan cells in order; each occupied plant tries up
    // to 10 random destinations (QRandom & (numCells-1)).
    for (int32_t cell = 0; cell < io->num_cells; ++cell) {
        if (!(io->plant_cell[cell] & 0x80)) continue;
        for (int attempt = 0; attempt < 10; ++attempt) {
            const uint32_t dest =
                (uint16_t)(SimRng_q_random(io->rng)) & mask;
            if (dest >= (uint32_t)(io->num_cells))
                continue;
            if (io->plant_cell[dest] & 0x80) continue;
            io->plant_cell[dest] = io->plant_cell[cell];
            io->plant_cell[cell] = 0;
            io->pres[cell] =
                (uint8_t)(io->pres[cell] & 0xf8);
            io->pres[dest] =
                (uint8_t)(io->pres[dest] & 0xf8);
            if (io->move_plant_cell.fn)
                io->move_plant_cell.fn(io->move_plant_cell.ctx, cell, (int32_t)(dest));
            break;
        }
    }
    // Animals: species/block/slot order via owner iteration; the
    // original stops a species after proto+4 live members moved
    // or attempted.  Owner iteration visits all slots; the count
    // gate is applied here per species.
    if (io->for_each_member.fn) {
        for (int16_t sp = 0; sp < 32; ++sp) {
            if (!io->zoo[sp]) continue;
            const int32_t pop = proto_dword(io->zoo[sp], 4);
            if (pop == 0) continue;
            if (io->service_song.fn) io->service_song.fn(io->service_song.ctx);
            TeleportCtx tctx;
            tctx.io = io;
            tctx.pop = pop;
            tctx.seen = 0;
            tctx.mask = mask;
            {
                ForEachMemberMemberFn member_cb;
                member_cb.fn = teleport_member_cb;
                member_cb.ctx = &tctx;
                io->for_each_member.fn(io->for_each_member.ctx, true, sp,
                                       member_cb);
            }
        }
    }
    io->state->gDrawAllMapCells = 1;
    io->state->gDrawAllEditTiles = 1;
    history(io, 0xff, 0xff, 0x14);
}

// Difficulty-masked QRandom gate shared by _GenerateDisaster and
// _EndAutoDisasters (different masks).  Unknown difficulty leaves
// the roll uninitialised in the original (BUG-PRESERVED as
// "never fires", no draw -- shipped difficulties are exactly the
// five values).
static bool difficulty_roll(DailyWorldIO *io, const uint16_t masks[5]) {
    uint16_t mask;
    switch (io->state->gLastKnownDifficulty) {
        case 0x7fc: mask = masks[0]; break;
        case 0x7fd: mask = masks[1]; break;
        case 0x7fe: mask = masks[2]; break;
        case 0x7ff: mask = masks[3]; break;
        case 0x842: mask = masks[4]; break;
        default: return false;
    }
    return ((uint16_t)(SimRng_q_random(io->rng)) & mask) == 1;
}

void generate_disaster(DailyWorldIO *io) {
    if (!layers_ok(io)) return;
    SimState *s = io->state;
    static const uint16_t kMasks[5] = {0x3ff, 0x1ff, 0xff,
                                                0x7f, 0x7ff};
    if (!difficulty_roll(io, kMasks)) return;
    const int32_t which = SimRng_q_rand(io->rng, 10);  // QRand(10): 0..10
    switch (which) {
        case 0:  // plague
        case 1: {  // STD
            const bool is_std = which == 1;
            if (s->gPlagueInProgress != 0 || s->gSTDInProgress != 0)
                return;
            if (s->gAnimalPopulation == 0) return;
            if (is_std)
                s->gAutoSTDDisaster = 1;
            else
                s->gAutoPlagueDisaster = 1;
            start_plague_common(io, is_std);
            if (is_std)
                s->gSTDInProgress = 1;
            else
                s->gPlagueInProgress = 1;
            // BUG-PRESERVED: _GenerateDisaster never sets
            // gPlagueOrSTDInProgress (only the menu path in
            // _DoCommandB does), so auto plague/STD does not
            // enable the _ComputeTickHealth plague cost.
            return;
        }
        case 2: {  // fire
            if (s->gFireInProgress != 0 || s->gPlantPopulation == 0)
                return;
            s->gAutoFireDisaster = 1;
            s->gFireInProgress = 1;
            int32_t count;
            if (((uint16_t)(SimRng_q_random(io->rng)) & 0xf) ==
                1)
                count = ((uint16_t)(SimRng_q_random(io->rng)) &
                         0xff) +
                        0x1f;
            else
                count = ((uint16_t)(SimRng_q_random(io->rng)) &
                         7) +
                        1;
            start_a_fire(io, count);
            return;
        }
        case 3:
            do_comet_strike(io);
            return;
        case 4:
            if (s->gPlantPopulation != 0 || s->gAnimalPopulation != 0)
                teleport_disaster(io);
            return;
        case 5:
            if (s->gHeatWaveInProgress == 0 &&
                s->gColdWaveInProgress == 0) {
                s->gAutoHeatDisaster = 1;
                daily_start_heat_wave(io);
                s->gHeatWaveInProgress = 1;
            }
            return;
        case 6:
            if (s->gHeatWaveInProgress == 0 &&
                s->gColdWaveInProgress == 0) {
                s->gAutoColdDisaster = 1;
                daily_start_cold_wave(io);
                s->gColdWaveInProgress = 1;
            }
            return;
        case 7: {  // flood (inlined _StartFlood variant)
            if (s->gFloodInProgress != 0 || s->gDroughtInProgress != 0)
                return;
            if (count_cell_lo_bit(io, 0x80) == 0) return;
            if (count_cell_lo_bit(io, 0x40) == io->num_cells) return;
            s->gAutoFloodDisaster = 1;
            // Original re-counts and takes the dialog branch when
            // counts changed between counts (impossible without
            // concurrent mutation); the live branch is:
            s->gFloodDroughtOdds = s->gOptionKey == 1 ? 0x48 : 0x20;
            song(io, 8);
            dialog(io, 0x1f43);
            history(io, 0xff, 0xff, 9);
            if (s->gEndDroughtCount != 0) {
                convert_riverbeds_to_water(io);
                s->gDrawAllMapCells = 1;
                s->gEndingDrought = 0;
                s->gEndDroughtCount = 0;
            }
            do_flood(io);
            s->gEndingFlood = 0;
            s->gEndFloodCount = 0;
            s->gFloodInProgress = 1;
            return;
        }
        case 8: {  // drought (inlined _StartDrought variant)
            if (s->gFloodInProgress != 0 || s->gDroughtInProgress != 0)
                return;
            if (count_cell_lo_bit(io, 0x40) == 0) return;
            s->gAutoDroughtDisaster = 1;
            s->gFloodDroughtOdds = s->gOptionKey == 1 ? 0x28 : 0xe;
            song(io, 8);
            dialog(io, 0x1f41);
            history(io, 0xff, 0xff, 0x2a);
            if (s->gEndFloodCount != 0) {
                convert_water_to_dry(io);
                s->gEndingFlood = 0;
                s->gEndFloodCount = 0;
            }
            do_drought(io);
            s->gEndingDrought = 0;
            s->gEndDroughtCount = 0;
            adjust_rain(io, -8);
            s->gDroughtInProgress = 1;
            return;
        }
        case 9: {  // poacher dozer
            if (s->gPoacherInProgress != 0) return;
            s->gAutoPoacherDisaster = 1;
            const uint32_t mask =
                (uint32_t)(io->num_cells - 1);
            int32_t cell = -1;
            for (int32_t i = 0; i < io->num_cells; ++i) {
                const uint32_t cand =
                    (uint16_t)(SimRng_q_random(io->rng)) & mask;
                if (cand < (uint32_t)(io->num_cells) &&
                    !(io->cell_lo[cand] & 0x40)) {
                    cell = (int32_t)(cand);
                    break;
                }
            }
            if (cell < 0) {
                disaster_over(io, 10, 0);
            } else {
                s->gDozerCellnum = cell;
                song(io, 4);
                dialog(io, 5);
                history(io, 0xff, 0xff, 0x12);
                s->gDozerDir =
                    (int16_t)(SimRng_q_random(io->rng)) & 7;
            }
            s->gPoacherInProgress = 1;
            return;
        }
        default:
            return;  // QRand(10) can return 10: no disaster
    }
}

void end_auto_disasters(DailyWorldIO *io) {
    SimState *s = io->state;
    static const uint16_t kMasks[5] = {0x1f, 0x3f, 0x7f,
                                                0x7f, 0xf};
    if (!difficulty_roll(io, kMasks)) return;
    // Priority order is the original's: plague, STD, heat, cold,
    // flood, drought, poacher.  Only auto disasters end here.
    if (s->gPlagueInProgress != 0 && s->gAutoPlagueDisaster != 0) {
        if (s->gWorldPopulation != 0) plague_scan(io, false);
        disaster_over(io, 2, 0xc);
        s->gAutoPlagueDisaster = 0;
        s->gPlagueInProgress = 0;
        s->gPlagueOrSTDInProgress = s->gSTDInProgress;
        s->gDrawAllMapCells = 1;
        return;
    }
    if (s->gSTDInProgress != 0 && s->gAutoSTDDisaster != 0) {
        if (s->gWorldPopulation != 0) plague_scan(io, false);
        disaster_over(io, 3, 0xe);
        s->gAutoSTDDisaster = 0;
        s->gSTDInProgress = 0;
        s->gDrawAllMapCells = 1;
        s->gPlagueOrSTDInProgress = s->gPlagueInProgress;
        return;
    }
    if (s->gHeatWaveInProgress != 0 && s->gAutoHeatDisaster != 0) {
        daily_end_heat_wave(io);
        return;
    }
    if (s->gColdWaveInProgress != 0 && s->gAutoColdDisaster != 0) {
        daily_end_cold_wave(io);
        return;
    }
    if (s->gFloodInProgress != 0 && s->gAutoFloodDisaster != 0) {
        disaster_over(io, 7, 10);
        s->gEndingFlood = 1;
        s->gAutoFloodDisaster = 0;
        s->gFloodInProgress = 0;
        return;
    }
    if (s->gDroughtInProgress != 0 && s->gAutoDroughtDisaster != 0) {
        disaster_over(io, 8, 0x2b);
        s->gEndingDrought = 1;
        adjust_rain(io, 8);
        s->gAutoDroughtDisaster = 0;
        s->gDroughtInProgress = 0;
        return;
    }
    if (s->gPoacherInProgress != 0 && s->gAutoPoacherDisaster != 0) {
        disaster_over(io, 9, 0x13);
        s->gPoacherInProgress = 0;
        s->gAutoPoacherDisaster = 0;
    }
}

// Shared soil/climate cell update: bits = cellLo & 0x38 (level
// 0..7).  Biomass above gSoilBioMassFactors[level] raises the
// level by one (level 7 has no switch case and stays); zero
// biomass may lower it with probability from gSoilClimateExt
// indexed by neighbour levels (caller supplies the odds sum and
// whether the Random draw happens at all).
static void soil_climate_cell(DailyWorldIO *io, int32_t cell,
                       int32_t biomass, int32_t decay_odds) {
    uint8_t bits = io->cell_lo[cell] & 0x38;
    if (biomass == 0) {
        if (bits != 0) {
            const uint16_t roll =
                (uint16_t)(SimRng_random(io->rng)) & 0x7f;
            if (roll < decay_odds) bits = (uint8_t)(bits - 8);
        }
    } else {
        const int level = bits >> 3;
        if (level < 7 && biomass > io->state->gSoilBioMassFactors[level])
            bits = (uint8_t)(bits + 8);
    }
    io->cell_lo[cell] =
        (uint8_t)((io->cell_lo[cell] & 0xc7) | bits);
}
static int32_t plant_weight_at(DailyWorldIO *io, int32_t x,
                             int32_t y) {
    if (x < 0 || x >= io->cols || y < 0 || y >= io->rows ||
        !io->plant_weight.fn)
        return 0;
    return io->plant_weight.fn(io->plant_weight.ctx, y * io->cols + x);
}

void climate_sim(DailyWorldIO *io) {
    if (!layers_ok(io)) return;
    for (int32_t x = 0; x < io->cols; x += 2) {
        for (int32_t y = 0; y < io->rows; y += 2) {
            const int32_t cell = y * io->cols + x;
            // 2x2 biomass; x+1/y+1 past the edge read the next
            // row / past the layer in the original -- guarded to
            // 0 here (documented deviation, shipped grids are
            // even-sized so only the last row is affected).
            const int32_t biomass =
                plant_weight_at(io, x, y) + plant_weight_at(io, x + 1, y) +
                plant_weight_at(io, x, y + 1) +
                plant_weight_at(io, x + 1, y + 1);
            const int east_level =
                (cell_at(io->cell_lo, cell + 1, io->num_cells) & 0x38) >> 3;
            soil_climate_cell(io, cell, biomass,
                              io->state->gSoilClimateExt[east_level] << 1);
        }
    }
    if ((io->state->gYear & 7) == 7)
        smooth_the_moisture(io, 2, false);
    if (io->state->gMapMoistOn != 0) io->state->gDrawAllMapCells = 1;
    if (io->state->gMoistEditOnBool != 0) io->state->gDrawAllEditTiles = 1;
}

void soil_sim(DailyWorldIO *io) {
    if (!layers_ok(io)) return;
    const int year_quad = (uint8_t)(io->state->gYear) & 3;
    for (int32_t x = 0; x < io->cols; x += 2) {
        for (int32_t y = 1; y < io->rows; y += 2) {
            // One quadrant of 2x2 blocks per year (rotating).
            const bool xq = (x & 2) != 0;
            const bool yq = (y & 2) != 0;
            const bool process =
                (year_quad == 0 && xq && yq) ||
                (year_quad == 1 && !xq && !yq) ||
                (year_quad == 2 && xq && !yq) ||
                (year_quad == 3 && !xq && yq);
            if (!process) continue;
            const int32_t cell = y * io->cols + x;
            const int quadrant =
                (uint16_t)(SimRng_q_random(io->rng)) & 3;
            // 2x2 block corners per quadrant: A anchor, B x-side,
            // C diagonal, D y-side.  Out-of-interior B/C/D are
            // replaced by A's weight (edge substitution, with the
            // original's strict-interior thresholds: x<=1, y<=2,
            // x+2>=cols, y+1>=rows count as edge).
            int32_t ax, ay, bx, by, cx, cy, dx, dy;
            bool x_edge, y_edge;
            switch (quadrant) {
                case 0:
                    ax = x; ay = y; bx = x - 1; by = y;
                    cx = x - 1; cy = y + 1; dx = x; dy = y + 1;
                    x_edge = x <= 1; y_edge = y + 1 >= io->rows;
                    break;
                case 1:
                    ax = x; ay = y - 1; bx = x - 1; by = y - 1;
                    cx = x - 1; cy = y - 2; dx = x; dy = y - 2;
                    x_edge = x <= 1; y_edge = y <= 2;
                    break;
                case 2:
                    ax = x + 1; ay = y - 1; bx = x + 2; by = y - 1;
                    cx = x + 2; cy = y - 2; dx = x + 1; dy = y - 2;
                    x_edge = x + 2 >= io->cols; y_edge = y <= 2;
                    break;
                default:
                    ax = x + 1; ay = y; bx = x + 2; by = y;
                    cx = x + 2; cy = y + 1; dx = x + 1; dy = y + 1;
                    x_edge = x + 2 >= io->cols;
                    y_edge = y + 1 >= io->rows;
                    break;
            }
            const int32_t wa = plant_weight_at(io, ax, ay);
            const int32_t biomass =
                wa + (x_edge ? wa : plant_weight_at(io, bx, by)) +
                (x_edge || y_edge ? wa : plant_weight_at(io, cx, cy)) +
                (y_edge ? wa : plant_weight_at(io, dx, dy));
            const int above_level =
                (cell_at(io->cell_lo, cell - io->cols, io->num_cells) &
                 0x38) >>
                3;
            const int above_east_level =
                (cell_at(io->cell_lo, cell - io->cols + 1, io->num_cells) &
                 0x38) >>
                3;
            soil_climate_cell(
                io, cell, biomass,
                io->state->gSoilClimateExt[above_level] +
                    io->state->gSoilClimateExt[above_east_level]);
        }
    }
    if (io->state->gMapSoilOn != 0) io->state->gDrawAllMapCells = 1;
    if (io->state->gCanEditSoil != 0 && io->state->gHillEditOnBool != 0)
        io->state->gDrawAllEditTiles = 1;
}

void smooth_the_moisture(DailyWorldIO *io, int32_t passes,
                         bool draw) {
    if (!layers_ok(io) || passes <= 0) return;
    SlBytes scratch;
    sl_bytes_init(&scratch);
    sl_bytes_resize(&scratch, (size_t)(io->num_cells));
    uint8_t *cur = io->cell_lo;
    uint8_t *next = scratch.data;
    for (int32_t pass = 0; pass < passes; ++pass) {
        const int32_t offset = pass * 2;
        const int32_t bias = (pass & 1) == 0 ? 16 : 8;
        for (int32_t y = offset + 2; y < io->rows - 1 - offset;
             y += 2) {
            for (int32_t x = offset + 2; x < io->cols - 1 - offset;
                 x += 2) {
                const int32_t cell = y * io->cols + x;
                int32_t sum =
                    (cur[cell - 2 * io->cols] & 0x38) +
                    (cur[cell - 2] & 0x38);
                if (cell + 2 < io->num_cells)
                    sum += cur[cell + 2] & 0x38;
                if (cell + 2 * io->cols < io->num_cells)
                    sum += cur[cell + 2 * io->cols] & 0x38;
                int32_t value = (sum + bias) >> 2;
                if (value > 0x38) value = 0x38;
                next[cell] = (uint8_t)(
                    (cur[cell] & 0xc7) | (value & 0x38));
            }
        }
        {
            uint8_t *tmp = cur;
            cur = next;
            next = tmp;
        }
        if (draw && (pass & 1) && io->census_update_window.fn)
            io->census_update_window.fn(io->census_update_window.ctx, -1);
    }
    // After an even number of passes cur is io->cell_lo again but
    // the contents live in scratch; after odd, cur is scratch.
    // Either way the final layer is `cur`'s contents.
    if (cur != io->cell_lo)
        memcpy(io->cell_lo, cur, (size_t)(io->num_cells));
    sl_bytes_free(&scratch);
}

typedef struct CensusGateCtx {
    DailyWorldIO *io;
    int16_t id;
} CensusGateCtx;
static void census_gate_cb(void *ctx) {
    CensusGateCtx *c = (CensusGateCtx *)ctx;
    DailyWorldIO *io = c->io;
    if (io->census_window_open.fn &&
        io->census_window_open.fn(io->census_window_open.ctx, c->id) &&
        io->census_update_window.fn)
        io->census_update_window.fn(io->census_update_window.ctx, c->id);
}
static void census_diversity_cb(void *ctx, int16_t arg) {
    (void)arg;
    census_gate_cb(ctx);
}

static void daily_evaluation_cb(void *ctx, int16_t redraw,
                                int16_t previous) {
    update_evaluation((DailyWorldIO *)ctx, redraw, previous);
}

void update_census_bodies(DailyWorldIO *io,
                          const CensusHooks *evaluation_hook) {
    /* Window ids from the decompilations (win_IsWinOpen args are
     * resource ids; several are string-pointer arithmetic in
     * Ghidra output, normalised here to the census window order).
     * Headless: census_window_open is null/false, so every
     * window body is the original's closed-window no-op.
     * Evaluation is not window-gated for its score computation;
     * session 10 lifted it (update_evaluation) and it runs by
     * default unless the caller overrides the hook. */
    CensusHooks hooks;
    CensusHooks_init(&hooks);
    CensusGateCtx gates[8];
    static const int16_t kGateIds[8] = {0x1100, 0x1200, 0x1300, 0x1400,
                                        0x1c00, 0x1800, 0x1900, 0x1a00};
    for (int gi = 0; gi < 8; ++gi) {
        gates[gi].io = io;
        gates[gi].id = kGateIds[gi];
    }
    hooks.diversity.fn = census_diversity_cb;
    hooks.diversity.ctx = &gates[0];
    hooks.food_web.fn = census_gate_cb;
    hooks.food_web.ctx = &gates[1];
    hooks.gene_pool.fn = census_gate_cb;
    hooks.gene_pool.ctx = &gates[2];
    hooks.graph.fn = census_gate_cb;
    hooks.graph.ctx = &gates[3];
    hooks.history.fn = census_gate_cb;
    hooks.history.ctx = &gates[4];
    hooks.mortality.fn = census_gate_cb;
    hooks.mortality.ctx = &gates[5];
    hooks.population.fn = census_gate_cb;
    hooks.population.ctx = &gates[6];
    hooks.attractor.fn = census_gate_cb;
    hooks.attractor.ctx = &gates[7];
    if (evaluation_hook && evaluation_hook->evaluation.fn) {
        hooks.evaluation = evaluation_hook->evaluation;
    } else {
        hooks.evaluation.fn = daily_evaluation_cb;
        hooks.evaluation.ctx = io;
    }
    update_census_and_eval_data(&hooks);
}

int32_t collect_garbage(uint8_t *proto,
                        const CollectGarbageBlocks *blocks) {
    if (!proto) return 0;
    int32_t freed = 0;
    if (blocks) {
        for (size_t bi = 0; bi < blocks->size; ++bi) {
            if (blocks->data[bi].second) break;
            freed += blocks->data[bi].first;
        }
    }
    if (freed != 0) {
        const int32_t capacity = proto_dword(proto, 0);
        const int32_t next = capacity - freed;
        proto[0] = (uint8_t)(next);
        proto[1] = (uint8_t)(next >> 8);
        proto[2] = (uint8_t)(next >> 16);
        proto[3] = (uint8_t)(next >> 24);
    }
    return freed;
}

int32_t populate(DailyWorldIO *io, int32_t count,
                      bool is_animal, int16_t species) {
    if (!layers_ok(io) || !io->add_one.fn || count <= 0) return 0;
    SimState *s = io->state;
    // _Populate: storage check via proto capacity-population is
    // the owner's add_one returning NULL; placement attempts
    // cap at count*25 (min 50).
    int32_t attempts_cap = count * 25;
    if (attempts_cap < 50) attempts_cap = 50;
    // Centre: param_4 (auto) != 0 at autospeciate call sites, so
    // random centre (QRandom *colsM1 / rowsM1).
    int32_t cx = (uint16_t)(SimRng_q_random(io->rng)) &
                      (io->cols - 1);
    int32_t cy = (uint16_t)(SimRng_q_random(io->rng)) &
                      (io->rows - 1);
    int32_t radius_x = 1;
    int32_t radius_y = 1;
    int32_t spread_counter = 0;
    int32_t added = 0;
    int32_t failures = 0;
    while (added < count && failures < attempts_cap) {
        if (io->service_song.fn) io->service_song.fn(io->service_song.ctx);
        int32_t x, y;
        if (s->gPopulateGrouping == 10) {
            x = (uint16_t)(SimRng_q_random(io->rng)) &
                (io->cols - 1);
            y = (uint16_t)(SimRng_q_random(io->rng)) &
                (io->rows - 1);
        } else {
            // Grouped: expanding radius box around the last
            // placement; out-of-bounds retries consume RNG.
            for (;;) {
                if (spread_counter == 8) {
                    spread_counter = 0;
                    radius_x = radius_x * 2 + 1;
                    if (radius_x > io->cols - 1) radius_x = io->cols - 1;
                    radius_y = radius_y * 2 + 1;
                    if (radius_y > io->rows - 1) radius_y = io->rows - 1;
                } else {
                    ++spread_counter;
                }
                const uint16_t sign_x =
                    (uint16_t)(SimRng_q_random(io->rng));
                const uint16_t sign_y =
                    (uint16_t)(SimRng_q_random(io->rng));
                const int32_t off_x =
                    (uint16_t)(SimRng_q_random(io->rng)) &
                    radius_x;
                x = (sign_x & 1) ? cx + off_x : cx - off_x;
                const int32_t off_y =
                    (uint16_t)(SimRng_q_random(io->rng)) &
                    radius_y;
                y = (sign_y & 1) ? cy + off_y : cy - off_y;
                if (x >= 0 && x < io->cols && y >= 0 && y < io->rows)
                    break;
            }
        }
        const int32_t cell = y * io->cols + x;
        const bool placement_ok =
            s->gPopulatePlacement == 0x18 ||
            (s->gPopulatePlacement == 0x13 &&
             (io->cell_lo[cell] & 0x40)) ||
            (s->gPopulatePlacement == 0x12 &&
             !(io->cell_lo[cell] & 0x40));
        const bool cell_ok =
            (io->pres[cell] & 7) == 0 &&
            (is_animal ? !(io->animal_cell[cell] & 0x80)
                       : !(io->plant_cell[cell] & 0x80));
        if (!placement_ok || !cell_ok) {
            ++failures;
            continue;
        }
        uint8_t *added_member = io->add_one.fn(
            io->add_one.ctx, is_animal, species, cell, x, y);
        if (!added_member) break;
        ++added;
        /* _AddOneToPopulation (9:0x19a6) dumps LIVE
         * (mode 1) per added orgot, partner null here
         * (the original partner arg was not recovered). */
        if (daily_dump_ready(io)) {
            uint8_t *proto = (species >= 0 && species < 32)
                                 ? (is_animal ? io->zoo[species]
                                              : io->leaf[species])
                                 : NULL;
            uint8_t *inner =
                is_animal && io->inner_of.fn
                    ? io->inner_of.fn(io->inner_of.ctx,
                                      added_member)
                    : NULL;
            (void)daily_data_log_orgot(io, proto, added_member,
                                       inner, NULL, 1);
        }
        cx = x;
        cy = y;
        radius_x = 1;
        radius_y = 1;
        spread_counter = 0;
    }
    s->gTotalNumPopulated += added;
    /* _Populate (9:0x151e) tail: POPU record when the log
     * is on, after the populated total updates. */
    if (daily_dump_ready(io) && species >= 0 && species < 32) {
        uint8_t *proto =
            is_animal ? io->zoo[species] : io->leaf[species];
        if (proto)
            (void)daily_data_log_populate(io, proto, is_animal,
                                          false);
    }
    return added;
}

// _ModifyIcons 4:0x7cf4 via genome_modify_icons.  Faithful
// default: _ChangeTileColor ignores the new colour, so tiles
// and proto+0x3ea/0x3eb are unchanged; only the QRandom pick
// loop is simulation-visible.  io->fix_icon_recolour opts into
// the intended recolour.  Animal/plant is the proto inner
// pointer test in the original; here the proto is looked up
// in io.zoo/io.leaf, defaulting to animal.
static void modify_icons(DailyWorldIO *io, uint8_t* proto) {
    if (!proto) return;
    bool is_animal = true;
    for (int i = 0; i < 32; ++i)
        if (io->leaf[i] == proto) is_animal = false;
    genome_modify_icons(io->tile_bank, io->tile_bank_tiles,
                        is_animal, proto, io->fix_icon_recolour,
                        io->rng);
}

// Populate count by difficulty (autospeciate tail): 0x7fc/0x842
// mask 0xf, 0x7fd 7, 0x7fe 3, 0x7ff 1; unknown difficulty leaves
// the count uninitialised (defined 0, no draw).
static int32_t autospeciate_populate_count(DailyWorldIO *io) {
    uint16_t mask;
    switch (io->state->gLastKnownDifficulty) {
        case 0x7fc: case 0x842: mask = 0xf; break;
        case 0x7fd: mask = 7; break;
        case 0x7fe: mask = 3; break;
        case 0x7ff: mask = 1; break;
        default: return 0;
    }
    return (uint16_t)(SimRng_q_random(io->rng)) & mask;
}

static void autospeciate_tail(DailyWorldIO *io, bool is_animal,
                       int16_t src, int16_t dst,
                       int32_t last_cell) {
    SimState *s = io->state;
    s->gPopulateGrouping =
        (int16_t)(
            (((uint16_t)(SimRng_q_random(io->rng)) & 1) == 0
                 ? 1
                 : 0) +
            9);
    const bool dry =
        last_cell >= 0 && last_cell < io->num_cells &&
        !(io->cell_lo[last_cell] & 0x40);
    s->gPopulatePlacement =
        (int16_t)(0x13 - (dry ? 1 : 0));
    const int32_t count = autospeciate_populate_count(io);
    s->gTotalNumPopulated = 0;
    s->gTotalNumRequested = count;
    populate(io, count, is_animal, dst);
    s->gLastError = 0;
    song(io, 2);
    history(io, (uint8_t)(src), is_animal ? 0 : 1, 0x3c);
    history(io, (uint8_t)(dst), is_animal ? 0 : 1, 0x42);
    modify_icons(io, is_animal ? io->zoo[dst] : io->leaf[dst]);
}

static int32_t genome_dist_to_proto(DailyWorldIO *io, bool is_animal,
                                    uint8_t *member, uint8_t *proto) {
    if (is_animal) {
        uint8_t *inner = io->proto_inner_of.fn
                             ? io->proto_inner_of.fn(io->proto_inner_of.ctx,
                                                     proto)
                             : NULL;
        uint8_t *m_inner = io->inner_of.fn(io->inner_of.ctx, member);
        return get_genome_dist2(proto + 0x28, inner, member, m_inner);
    }
    /* Plant: _CopyToPollen both sides, _GetPlantGenomeDist. */
    uint8_t a[10], b[10];
    memcpy(a, proto + 0x28 + 0x1c, 10);
    memcpy(b, member + 0x1c, 10);
    return get_plant_genome_dist(a, b);
}
typedef struct AutoSpeciateCtx {
    DailyWorldIO *io;
    bool is_animal;
    int16_t src;
    int16_t dst;
    uint8_t threshold;
    uint8_t *member;
    int32_t *last_cell;
} AutoSpeciateCtx;
static void auto_speciate_member_cb(void *ctx, uint8_t *m) {
    AutoSpeciateCtx *c = (AutoSpeciateCtx *)ctx;
    DailyWorldIO *io = c->io;
    if (!(m[8] & 1)) return;
    int32_t dist;
    if (c->is_animal) {
        dist = get_genome_dist2(
            m,
            io->inner_of.fn ? io->inner_of.fn(io->inner_of.ctx, m) : NULL,
            c->member,
            io->inner_of.fn ? io->inner_of.fn(io->inner_of.ctx, c->member)
                            : NULL);
    } else {
        uint8_t a[10], b[10];
        memcpy(a, m + 0x1c, 10);
        memcpy(b, c->member + 0x1c, 10);
        dist = get_plant_genome_dist(a, b);
    }
    if (dist > c->threshold) return;
    const int32_t cell =
        io->member_cell.fn ? io->member_cell.fn(io->member_cell.ctx, m) : -1;
    if (cell < 0) return;
    *c->last_cell = cell;
    if (io->change_species.fn)
        io->change_species.fn(io->change_species.ctx, c->is_animal, m, cell,
                              c->src, c->dst);
}

bool auto_speciate(DailyWorldIO *io, uint8_t* member,
                   uint8_t* species) {
    if (!member || !species || !layers_ok(io)) return false;
    SimState *s = io->state;
    // _AutoSpeciate dispatch: member+0 inner pointer null = plant.
    const bool is_animal =
        io->inner_of.fn && io->inner_of.fn(io->inner_of.ctx, member) != NULL;
    const int16_t src = species[0x3e8];
    const uint8_t threshold = species[0x3ed];
    uint8_t *const *protos = is_animal ? io->zoo : io->leaf;
    int16_t *num_species =
        is_animal ? &s->gNumAnimalSpecies : &s->gNumPlantSpecies;
    /* _AutoSpeciate wrapper 4:0x72be saves selection state and
     * restores it on failure (4:0x733c); success restores kind. */
    const int16_t saved_selected = s->gSelectedOrgot;
    const int16_t saved_kind = s->gMeatLeafSelect;


    // Existing species close enough?  Reassign the member.
    for (int16_t i = 0; i < 32; ++i) {
        if (!protos[i] || i == src) continue;
        if (genome_dist_to_proto(io, is_animal, member, protos[i]) < threshold) {
            const int32_t cell =
                io->member_cell.fn ? io->member_cell.fn(io->member_cell.ctx, member) : -1;
            if (io->change_species.fn && cell >= 0)
                io->change_species.fn(io->change_species.ctx, is_animal, member, cell, src, i);
            history(io, (uint8_t)(i),
                    is_animal ? 0 : 1, 0x47);
            history(io, (uint8_t)(src),
                    is_animal ? 0 : 1, 0x46);
            return false;
        }
    }
    // Full table: delete first extinct species to make room.
    if (*num_species > 0x1f) {
        for (int16_t i = 0; i < 32; ++i) {
            if (protos[i] && proto_dword(protos[i], 4) == 0) {
                /* _DeleteASpecies: DELE at entry, legend
                 * at exit; the hook is storage-only and
                 * must refresh io->zoo/io->leaf. */
                (void)daily_data_log_species_deleted(
                    io, protos[i], is_animal);
                if (io->delete_species.fn) io->delete_species.fn(io->delete_species.ctx, is_animal, i);
                (void)daily_data_log_legend(io);
                break;
            }
        }
    }
    s->gSelectedOrgot = src;
    s->gMeatLeafSelect = is_animal ? 1 : 2;
    if (*num_species > 0x1f || !io->copy_species.fn) {
        s->gSelectedOrgot = saved_selected;
        s->gMeatLeafSelect = saved_kind;
        return false;
    }
    const int16_t dst = io->copy_species.fn(io->copy_species.ctx, is_animal, src);
    if (dst < 0 || dst >= 32) {
        s->gSelectedOrgot = saved_selected;
        s->gMeatLeafSelect = saved_kind;
        return false;
    }
    uint8_t* new_proto =
        is_animal ? io->zoo[dst] : io->leaf[dst];
    if (!new_proto) {
        s->gSelectedOrgot = saved_selected;
        s->gMeatLeafSelect = saved_kind;
        return false;
    }
    // Name copy (proto+0xc, NUL-terminated within the record).
    {
        size_t len = 0;
        while (len < 32 && species[0xc + len] != 0) ++len;
        memcpy(new_proto + 0xc, species + 0xc, len + 1);
    }
    // New species genome = divergent member's genome.
    {
        uint8_t* dst_inner =
            io->proto_inner_of.fn ? io->proto_inner_of.fn(io->proto_inner_of.ctx, new_proto) : NULL;
        uint8_t* m_inner =
            is_animal && io->inner_of.fn ? io->inner_of.fn(io->inner_of.ctx, member) : NULL;
        copy_orgot_genome(new_proto + 0x28, member, dst_inner, m_inner);
    }
    // Move every member of the source species within threshold
    // of the divergent member (<=, note the existing-species
    // scan above uses <).
    int32_t last_cell = -1;
    if (io->for_each_member.fn) {
        AutoSpeciateCtx actx;
        actx.io = io;
        actx.is_animal = is_animal;
        actx.src = src;
        actx.dst = dst;
        actx.threshold = threshold;
        actx.member = member;
        actx.last_cell = &last_cell;
        {
            ForEachMemberMemberFn member_cb;
            member_cb.fn = auto_speciate_member_cb;
            member_cb.ctx = &actx;
            io->for_each_member.fn(io->for_each_member.ctx, is_animal, src,
                                   member_cb);
        }
    }
    autospeciate_tail(io, is_animal, src, dst, last_cell);
    // _AutoSpeciate wrapper tail (4:0x730a: selected=-1, kind
    // restored to entry value; _UpdateBiologySpeciesLab hook
    // has no port equivalent yet, redraw flags below cover it).
    s->gSelectedOrgot = -1;
    s->gMeatLeafSelect = saved_kind;
    s->gRedrawPhenotype = 1;
    s->gRedrawCensus = 1;
    s->gRedrawDashboard = 1;
    return true;
}

// =====================================================================
// Session 10: remaining daily hooks.  See notes/session10_daily.md.
// =====================================================================


static void put_proto_dword(uint8_t *p, size_t off, uint32_t v) {
    p[off] = (uint8_t)v;
    p[off + 1] = (uint8_t)(v >> 8);
    p[off + 2] = (uint8_t)(v >> 16);
    p[off + 3] = (uint8_t)(v >> 24);
}
static uint8_t qr_byte(DailyWorldIO *io) {
    return (uint8_t)(uint16_t)SimRng_q_random(io->rng);
}

// Iterate one species' members through the owner callback.
// Species index is proto+0x3e8, as in the original block lists.
typedef struct MemberIterCtx {
    void (*fn)(void *ctx, uint8_t *member);
    void *ctx;
} MemberIterCtx;
static void member_iter_cb(void *ctx, uint8_t *member) {
    MemberIterCtx *c = (MemberIterCtx *)ctx;
    c->fn(c->ctx, member);
}
static void for_each_species_member(DailyWorldIO *io, bool is_animal,
                                    int16_t index,
                                    void (*fn)(void *, uint8_t *),
                                    void *ctx) {
    if (!io->for_each_member.fn || index < 0 || index >= 32) return;
    MemberIterCtx c;
    c.fn = fn;
    c.ctx = ctx;
    ForEachMemberMemberFn cb;
    cb.fn = member_iter_cb;
    cb.ctx = &c;
    io->for_each_member.fn(io->for_each_member.ctx, is_animal, index,
                           cb);
}
static uint8_t *inner_of_member(DailyWorldIO *io, uint8_t *member) {
    return io->inner_of.fn ? io->inner_of.fn(io->inner_of.ctx, member)
                           : NULL;
}
static uint8_t *inner_of_proto(DailyWorldIO *io, uint8_t *proto) {
    return io->proto_inner_of.fn
               ? io->proto_inner_of.fn(io->proto_inner_of.ctx, proto)
               : NULL;
}

// ---- Census dynamic-stat buffers ----------------------------------

int32_t census_buffer_offset(size_t proto_offset) {
    // _AllocStatStorage block layout (see daily.h).
    static const struct {
        size_t proto_off;
        int32_t block_off;
    } kMap[] = {
        {0x148, 0},   {0x14c, 50},  {0x150, 100}, {0x154, 150},
        {0x158, 200}, {0x15c, 250}, {0x160, 300}, {0x180, 350},
        {0x164, 550}, {0x168, 600}, {0x16c, 650}, {0x170, 700},
        {0x174, 750}, {0x178, 800}, {0x17c, 850}, {0x184, 900},
    };
    for (size_t i = 0; i < sizeof kMap / sizeof kMap[0]; ++i)
        if (kMap[i].proto_off == proto_offset) return kMap[i].block_off;
    return -1;
}

static CensusStatsBuffer **registry_slot(CensusBufferRegistry *reg,
                                         bool is_animal,
                                         int16_t index) {
    if (!reg || index < 0 || index >= 32) return NULL;
    return is_animal ? &reg->zoo[index] : &reg->leaf[index];
}

void CensusBufferRegistry_free(CensusBufferRegistry *self) {
    if (!self) return;
    for (int i = 0; i < 32; ++i) {
        free(self->zoo[i]);
        free(self->leaf[i]);
    }
    CensusBufferRegistry_init(self);
}

bool census_buffer_alloc(CensusBufferRegistry *reg, bool is_animal,
                         int16_t index, uint8_t *proto) {
    CensusStatsBuffer **slot = registry_slot(reg, is_animal, index);
    if (!slot) return false;
    if (is_animal)
        reg->zoo_proto[index] = proto;
    else
        reg->leaf_proto[index] = proto;
    if (*slot) return true;
    *slot = (CensusStatsBuffer *)calloc(1, sizeof **slot);
    return *slot != NULL;
}

bool census_buffer_alloc_all(CensusBufferRegistry *reg,
                             const DailyProtoArray *zoo,
                             const DailyProtoArray *leaf) {
    for (int i = 0; i < 32; ++i) {
        if ((*zoo)[i] &&
            !census_buffer_alloc(reg, true, (int16_t)i, (*zoo)[i]))
            goto fail;
        if ((*leaf)[i] &&
            !census_buffer_alloc(reg, false, (int16_t)i, (*leaf)[i]))
            goto fail;
    }
    return true;
fail:
    // _AllocAllStatStorage failure path frees every buffer.
    CensusBufferRegistry_free(reg);
    return false;
}

void census_buffer_clear(CensusBufferRegistry *reg, bool is_animal,
                         int16_t index) {
    CensusStatsBuffer **slot = registry_slot(reg, is_animal, index);
    if (slot && *slot) memset((*slot)->bytes, 0, sizeof (*slot)->bytes);
}

void census_buffer_clear_all(CensusBufferRegistry *reg) {
    for (int i = 0; i < 32; ++i) {
        census_buffer_clear(reg, true, (int16_t)i);
        census_buffer_clear(reg, false, (int16_t)i);
    }
}

void census_buffer_free_one(CensusBufferRegistry *reg, bool is_animal,
                            int16_t index) {
    CensusStatsBuffer **slot = registry_slot(reg, is_animal, index);
    if (!slot) return;
    free(*slot);
    *slot = NULL;
    if (is_animal)
        reg->zoo_proto[index] = NULL;
    else
        reg->leaf_proto[index] = NULL;
}

uint8_t *census_buffer_resolve(void *ctx, uint8_t *proto,
                               size_t proto_offset) {
    CensusBufferRegistry *reg = (CensusBufferRegistry *)ctx;
    int32_t off = census_buffer_offset(proto_offset);
    if (!reg || !proto || off < 0) return NULL;
    for (int i = 0; i < 32; ++i) {
        if (reg->zoo_proto[i] == proto && reg->zoo[i])
            return reg->zoo[i]->bytes + off;
        if (reg->leaf_proto[i] == proto && reg->leaf[i])
            return reg->leaf[i]->bytes + off;
    }
    return NULL;
}

static uint8_t *stats_buffer(DailyWorldIO *io, uint8_t *proto,
                             size_t proto_offset) {
    if (!io->census_buffer.fn) return NULL;
    return io->census_buffer.fn(io->census_buffer.ctx, proto,
                                proto_offset);
}
static uint8_t stats_byte(DailyWorldIO *io, uint8_t *proto,
                          size_t proto_offset, uint8_t index) {
    uint8_t *buf = stats_buffer(io, proto, proto_offset);
    return buf ? buf[index] : 0;
}

// ---- _GetSpeciesStatsDay ------------------------------------------

bool history_message_present(const BioGameState *bio, uint8_t event,
                             uint8_t species, uint16_t count) {
    if (!bio) return false;
    if (count > 200) count = 200;
    for (uint16_t i = 0; i < count; ++i)
        if (bio->gHistEvent[i] == event &&
            bio->gHistSpecies[i] == species)
            return true;
    return false;
}

typedef struct StatsDayCtx {
    DailyWorldIO *io;
    bool is_animal;
    uint32_t sex_count;    // <<8 in the original accumulator
    uint32_t health_sum;
    uint64_t age_sum;
    uint64_t ratio_sum[4];  // word12, word16, word10, word20
    uint32_t weight_sum;
} StatsDayCtx;

static uint32_t change_short_zero_to_one(int16_t v) {
    return v == 0 ? 1u : (uint32_t)(uint16_t)v;
}

static void stats_day_member_cb(void *ctx, uint8_t *m) {
    StatsDayCtx *c = (StatsDayCtx *)ctx;
    DailyWorldIO *io = c->io;
    if (!(m[8] & 1)) return;
    if (!c->is_animal && (m[8] & 0x10)) return;  // seeds excluded
    uint8_t *inner = inner_of_member(io, m);
    if (c->is_animal) {
        if (inner && (inner[0x28] & 3) == 1) ++c->sex_count;
        int32_t max_age = 0, fertile = 0, old_age = 0;
        if (inner)
            get_animal_age_params(
                m, inner, (uint8_t)io->state->gLifeSpanExp, &max_age,
                &fertile, &old_age);
        uint32_t divisor =
            change_short_zero_to_one((int16_t)max_age);
        c->age_sum += ((uint32_t)proto_word(m, 0x16) << 8) / divisor;
    } else {
        if (m[0x22] & 0x80) ++c->sex_count;
        uint32_t divisor = change_short_zero_to_one(m[0x21]);
        c->age_sum += ((uint32_t)m[0x16] << 8) / divisor;
    }
    c->health_sum += m[9];
    static const uint8_t kWordOff[4] = {12, 16, 10, 20};
    static const uint8_t kCapOff[4] = {0x1c, 0x1d, 0x1e, 0x1f};
    for (int i = 0; i < 4; ++i) {
        uint32_t divisor = change_short_zero_to_one(m[kCapOff[i]]);
        c->ratio_sum[i] += proto_word(m, kWordOff[i]) / divisor;
    }
    int32_t weight = get_the_real_weight(m, c->is_animal);
    // Plants store weight >> 4 (logical, 32-bit).
    c->weight_sum += c->is_animal ? (uint32_t)weight
                                  : ((uint32_t)weight >> 4);
}

static uint8_t capped_average(uint64_t sum, uint32_t divisor) {
    uint64_t avg = divisor ? sum / divisor : 0;
    return avg > 0xff ? 0xff : (uint8_t)avg;
}

void get_species_stats_day(DailyWorldIO *io, uint8_t *proto,
                           int16_t kind, int16_t daily,
                           uint8_t index) {
    if (!io || !proto) return;
    const bool is_animal = kind == 0;
    StatsDayCtx c;
    memset(&c, 0, sizeof c);
    c.io = io;
    c.is_animal = is_animal;
    for_each_species_member(io, is_animal, proto[0x3e8],
                            stats_day_member_cb, &c);
    const uint32_t snapshot =
        proto_word(proto, (daily ? 0x2b4 : 0x188) +
                              (size_t)index * 2);
    // Buffer field offsets: yearly base, daily = yearly + 0x1c.
    const size_t base = daily ? 0x1c : 0;
    struct {
        size_t field;
        uint8_t value;
    } writes[7] = {
        {0x154 + base, capped_average(c.health_sum, snapshot)},
        {0x158 + base, capped_average(c.ratio_sum[0], snapshot)},
        {0x15c + base, capped_average(c.ratio_sum[1], snapshot)},
        {0x160 + base, capped_average(c.ratio_sum[2], snapshot)},
        {0x150 + base,
         capped_average((uint64_t)c.sex_count << 8, snapshot)},
        {0x148 + base, capped_average(c.age_sum, snapshot)},
        {0x14c + base, capped_average(c.ratio_sum[3], snapshot)},
    };
    for (int i = 0; i < 7; ++i) {
        uint8_t *buf = stats_buffer(io, proto, writes[i].field);
        if (buf) buf[index] = writes[i].value;
    }
    {
        uint8_t *buf =
            stats_buffer(io, proto, daily ? 0x184 : 0x180);
        if (buf) {
            buf[index * 4] = (uint8_t)c.weight_sum;
            buf[index * 4 + 1] = (uint8_t)(c.weight_sum >> 8);
            buf[index * 4 + 2] = (uint8_t)(c.weight_sum >> 16);
            buf[index * 4 + 3] = (uint8_t)(c.weight_sum >> 24);
        }
    }
    if (io->data_log_on && io->dump_species_data.fn)
        io->dump_species_data.fn(io->dump_species_data.ctx, proto,
                                 is_animal, daily != 0, index);
    else if (io->data_log_on && io->data_log_file)
        daily_owner_dump_species_data(io, proto, is_animal,
                                      daily != 0, index);
    if (daily) return;
    // Yearly tail: decline/extinction history + scenario-5 free.
    if (proto_dword(proto, 4) == proto_dword(proto, 8)) return;
    const uint8_t species_index = proto[1000];
    const uint8_t present_species =
        (uint8_t)(species_index | (is_animal ? 0x80 : 0));
    /* Category byte is file-controlled; valid slots are 0..3
     * (clear_species_yearly_stats normalises the same way). */
    const size_t slot = proto[0x146] < 4 ? proto[0x146] : 0;
    const size_t block = 0x4e + slot * 0x18;
    static const struct {
        size_t dword_off;
        size_t buffer_field;
        int16_t event;
    } kDecline[3] = {
        {0x00, 0x158, 0x1a},
        {0x04, 0x15c, 0x1b},
        {0x08, 0x160, 0x1c},
    };
    for (int i = 0; i < 3; ++i) {
        if (proto_dword(proto, block + kDecline[i].dword_off) != 0 &&
            stats_byte(io, proto, kDecline[i].buffer_field, index) <
                0x66 &&
            !history_message_present(io->bio,
                                     (uint8_t)kDecline[i].event,
                                     present_species, 200))
            history(io, species_index, kind, kDecline[i].event);
    }
    if (proto_word(proto, 0x1ec + (size_t)index * 2) == 0) {
        int8_t sex_pct =
            (int8_t)stats_byte(io, proto, 0x150, index);
        int16_t event = sex_pct == -1 ? 0x1d : sex_pct == 0 ? 0x1e : 0;
        if (event != 0) {
            if (!history_message_present(io->bio, (uint8_t)event,
                                         present_species, 200))
                history(io, species_index, kind, event);
            if (io->state->gTheSelectedScenario == 5) {
                if (io->free_one_species.fn)
                    io->free_one_species.fn(
                        io->free_one_species.ctx, is_animal,
                        species_index, proto);
                else
                    daily_owner_free_one_species(
                        io, is_animal, species_index, proto);
            }
        }
    }
    uint32_t death_sum = 0;
    for (int i = 0; i < 6; ++i)
        death_sum +=
            (uint32_t)proto_dword(proto, block + (size_t)(i * 4));
    uint32_t divisor = (uint32_t)proto_dword(proto, block + 0x10);
    if (divisor > 1 && death_sum / divisor < 4 &&
        !history_message_present(io->bio, 0x1f, present_species,
                                 200))
        history(io, species_index, kind, 0x1f);
}

void daily_species_stats_day_cb(void *ctx, uint8_t *proto,
                                int16_t kind, int16_t daily,
                                uint8_t index) {
    get_species_stats_day((DailyWorldIO *)ctx, proto, kind, daily,
                          index);
}

// ---- Diversity stats ----------------------------------------------

typedef struct DiversityCtx {
    DailyWorldIO *io;
} DiversityCtx;

static void animal_diversity_member_cb(void *ctx, uint8_t *m) {
    DiversityCtx *c = (DiversityCtx *)ctx;
    DailyWorldIO *io = c->io;
    if (!(m[8] & 1)) return;
    uint8_t *inner = inner_of_member(io, m);
    if (!inner) return;
    static const uint8_t kMoveBit[4] = {4, 1, 2, 8};
    for (int row = 0; row < 4; ++row) {
        if (!(m[0x24] & kMoveBit[row])) continue;
        check_animal_diversity_food(
            (int16_t)row, inner,
            (AnimalDiversityRow *)io->animal_diversity, 4);
        io->animal_move_diversity[row] =
            w16(io->animal_move_diversity[row] + 1);
    }
    static const uint8_t kFoodBit[6] = {0x80, 0x10, 0x20,
                                        0x04, 0x40, 0x08};
    for (int col = 0; col < 6; ++col)
        if (inner[0x28] & kFoodBit[col])
            io->animal_food_diversity[col] =
                w16(io->animal_food_diversity[col] + 1);
}

void get_animal_diversity_stats(DailyWorldIO *io) {
    if (!io) return;
    memset(io->animal_diversity, 0, sizeof io->animal_diversity);
    memset(io->animal_move_diversity, 0,
           sizeof io->animal_move_diversity);
    memset(io->animal_food_diversity, 0,
           sizeof io->animal_food_diversity);
    DiversityCtx c;
    c.io = io;
    for (int i = 0; i < 32; ++i) {
        uint8_t *proto = io->zoo[i];
        if (!proto || proto_dword(proto, 4) == 0) continue;
        for_each_species_member(io, true, (int16_t)i,
                                animal_diversity_member_cb, &c);
    }
}

static void plant_diversity_member_cb(void *ctx, uint8_t *m) {
    DiversityCtx *c = (DiversityCtx *)ctx;
    if (!(m[8] & 1) || (m[8] & 0x10)) return;
    int row;
    switch (m[0x22] & 0x30) {
        case 0x30: row = (m[0x22] & 1) ? 0 : 4; break;
        case 0x00: row = (m[0x22] & 1) ? 3 : 7; break;
        case 0x10: row = (m[0x22] & 1) ? 2 : 6; break;
        default:   row = (m[0x22] & 1) ? 1 : 5; break;  // 0x20
    }
    check_plant_div_seed_nect(
        (int16_t)row, m,
        (PlantDiversityRow *)c->io->plant_diversity, 8);
}

void get_plant_diversity_stats(DailyWorldIO *io) {
    if (!io) return;
    memset(io->plant_diversity, 0, sizeof io->plant_diversity);
    DiversityCtx c;
    c.io = io;
    for (int i = 0; i < 32; ++i) {
        uint8_t *proto = io->leaf[i];
        if (!proto || proto_dword(proto, 4) == 0) continue;
        for_each_species_member(io, false, (int16_t)i,
                                plant_diversity_member_cb, &c);
    }
}

// ---- Eco score / evaluation ---------------------------------------

static int32_t eco_score_kind(DailyWorldIO *io, bool is_animal,
                              bool yearly, int16_t offset) {
    uint8_t *const *protos = is_animal ? io->zoo : io->leaf;
    const size_t index_off = yearly ? 0x3e0 : 0x3e1;
    const size_t snap_off = yearly ? 0x188 : 0x2b4;
    const size_t base = yearly ? 0 : 0x1c;
    const bool all_stats = io->state->gAllStatsOn != 0;
    uint32_t sum_a = 0, sum_b = 0, total_snapshot = 0;
    uint32_t count = 0;
    for (int i = 0; i < 32; ++i) {
        uint8_t *proto = protos[i];
        if (!proto) continue;
        uint32_t idx = (uint32_t)proto[index_off] +
                       (uint16_t)offset + 1;
        if (idx >= 0x32) idx -= 0x32;
        uint16_t snapshot =
            proto_word(proto, snap_off + idx * 2);
        total_snapshot += snapshot;
        if (snapshot == 0) continue;
        ++count;
        if (all_stats) {
            sum_a += ((uint32_t)stats_byte(io, proto, 0x148 + base,
                                           (uint8_t)idx) *
                      stats_byte(io, proto, 0x14c + base,
                                 (uint8_t)idx) *
                      stats_byte(io, proto, 0x158 + base,
                                 (uint8_t)idx)) >>
                     6;
            sum_b += ((uint32_t)stats_byte(io, proto, 0x15c + base,
                                           (uint8_t)idx) *
                      stats_byte(io, proto, 0x160 + base,
                                 (uint8_t)idx)) >>
                     6;
        } else {
            sum_a += 0x18273u;
            sum_b += 0x217u;
        }
    }
    uint32_t avg_a = sum_a / (count ? count : 1);
    int32_t term_a = dirty_log64x(avg_a);
    uint32_t factor = (is_animal && !yearly) ? 4u : 1u;
    int32_t term_b = dirty_log64x(factor * count * sum_b);
    int32_t divisor = io->state->gNumCells >> 4;  // sar, signed
    uint32_t ratio = divisor > 0
                         ? (total_snapshot << 12) / (uint32_t)divisor
                         : 0;
    int32_t term_c = dirty_log64x(ratio);
    uint32_t product =
        (uint32_t)term_c * (uint32_t)(term_a + term_b);
    // Zoo >> 11, leaf >> 14 (logical shifts in the original).
    return (int32_t)(product >> (is_animal ? 11 : 14));
}

int32_t get_eco_score_day(DailyWorldIO *io, int16_t offset) {
    if (!io) return 0;
    return (int32_t)((uint32_t)eco_score_kind(io, true, false,
                                              offset) +
                     (uint32_t)eco_score_kind(io, false, false,
                                              offset));
}

int32_t get_eco_score_year(DailyWorldIO *io, int16_t offset) {
    if (!io) return 0;
    return (int32_t)((uint32_t)eco_score_kind(io, true, true,
                                              offset) +
                     (uint32_t)eco_score_kind(io, false, true,
                                              offset));
}

/* 10:0xea1e: evaluation picture group counts.  Plant rows are
 * _gPlantDiversity 14:0xddd2 (8 rows x 8 words), move counts
 * _gAnimalMoveDiversity 14:0xd316, food counts
 * _gAnimalFoodDiversity 14:0xb496.  All sums are unsigned
 * 16-bit words accumulated into 32-bit dwords (dx zeroed). */
static int32_t eval_plant_row(int16_t plant[8][8], int row) {
    uint32_t sum = 0;
    for (int col = 0; col < 8; ++col)
        sum += (uint16_t)plant[row][col];
    return (int32_t)sum;
}
static int32_t eval_plant_col(int16_t plant[8][8], int col) {
    uint32_t sum = 0;
    for (int row = 0; row < 8; ++row)
        sum += (uint16_t)plant[row][col];
    return (int32_t)sum;
}
bool evaluation_group_counts(int16_t plant[8][8],
                             int16_t move_div[4],
                             int16_t food_div[6],
                             int32_t values[18],
                             int16_t visible[16]) {
    if (!plant || !move_div || !food_div || !values || !visible)
        return false;
    int16_t prev[16];
    memcpy(prev, visible, sizeof prev);
    for (int i = 0; i < 18; ++i) values[i] = 0;
    for (int i = 0; i < 16; ++i) visible[i] = 0;
    /* Plant-row groups; visible[i] follows values[i] > 1 for
     * i in 0..4 (ds:0x748a..0x7492).  values[1] counts plant
     * row 1 twice in the original (two identical loops at
     * 10:0xeb31 and 10:0xeb48); preserved. */
    values[0] = eval_plant_row(plant, 2) + eval_plant_row(plant, 6);
    values[1] = 2 * eval_plant_row(plant, 1);
    values[2] = eval_plant_row(plant, 0);
    values[3] = eval_plant_row(plant, 4);
    values[4] = eval_plant_row(plant, 3) + eval_plant_row(plant, 7);
    for (int i = 0; i < 5; ++i)
        if ((uint32_t)values[i] > 1) visible[i] = 1;
    /* Move groups: values[5]=move[1], [7]=move[0],
     * [6]=move[2], [8]=move[3] (object order swaps 6/7). */
    values[5] = (uint16_t)move_div[1];
    if ((uint32_t)values[5] > 1) visible[5] = 1;
    values[7] = (uint16_t)move_div[0];
    if ((uint32_t)values[7] > 1) visible[6] = 1;
    values[6] = (uint16_t)move_div[2];
    if ((uint32_t)values[6] > 1) {
        /* Gated count: plant rows 0 + 4; lights pictures 2
         * and 7 (ds:0x748e and ds:0x7498). */
        values[9] = eval_plant_row(plant, 0) +
                    eval_plant_row(plant, 4);
        if ((uint32_t)values[9] > 1) {
            visible[2] = 1;
            visible[7] = 1;
        }
    }
    values[8] = (uint16_t)move_div[3];
    if ((uint32_t)values[8] > 1) visible[8] = 1;
    /* Food groups: [10]=food[5], [11]=food[4], [12]=food[0],
     * [13]=food[1], [15]=food[2], [17]=food[3]. */
    values[10] = (uint16_t)food_div[5];
    if ((uint32_t)values[10] > 1) visible[9] = 1;
    values[11] = (uint16_t)food_div[4];
    if ((uint32_t)values[11] > 1) visible[10] = 1;
    values[12] = (uint16_t)food_div[0];
    if ((uint32_t)values[12] > 1) visible[11] = 1;
    values[13] = (uint16_t)food_div[1];
    if ((uint32_t)values[13] > 1) {
        /* Gated count: plant columns 3 + 7; lights pictures
         * 1 and 12 (ds:0x748c and ds:0x74a2).  This is the
         * alternate value _ProcEvaluation shows for object
         * 0x1504 when values[1] < 2. */
        values[14] = eval_plant_col(plant, 3) +
                     eval_plant_col(plant, 7);
        if ((uint32_t)values[14] > 1) {
            visible[1] = 1;
            visible[12] = 1;
        }
    }
    values[15] = (uint16_t)food_div[2];
    if ((uint32_t)values[15] > 1) {
        /* Gated count: plant columns 0..3; lights pictures
         * 13 and 14 (ds:0x74a4 and ds:0x74a6). */
        values[16] = eval_plant_col(plant, 0) +
                     eval_plant_col(plant, 1) +
                     eval_plant_col(plant, 2) +
                     eval_plant_col(plant, 3);
        if ((uint32_t)values[16] > 1) {
            visible[13] = 1;
            visible[14] = 1;
        }
    }
    values[17] = (uint16_t)food_div[3];
    if ((uint32_t)values[17] > 1) visible[15] = 1;
    for (int i = 0; i < 16; ++i)
        if (visible[i] != prev[i]) return true;
    return false;
}

/* ---- Evaluation status producer 10:0xe1be (session 55) ---- */

void evaluation_status_flags(const EvaluationStatusInputs *in,
                             uint16_t *bad, uint16_t *good) {
    uint16_t di = 0;       /* bad flags */
    uint16_t si = 0x100;   /* good flags, seeded [bp-0x50] */
    if (!in) {
        if (bad) *bad = 0;
        if (good) *good = si;
        return;
    }
    /* Animal block (10:0xe464): only with counted species and
     * a nonzero animal population.  Averages below are the
     * __aFNauldiv/__aFuldiv quotients (sum / species count);
     * low is quotient < 0x4a, high is quotient > 0xbe. */
    if (in->animal_species != 0 && in->animal_population != 0) {
        const uint32_t n = in->animal_species;
        uint32_t q = in->animal_byte_174 / n;
        if (q < 0x4a) di = 1;            /* mov di,1 */
        else if (q > 0xbe) si = 0x500;   /* mov si,0x500 */
        q = in->animal_byte_178 / n;
        if (q < 0x4a) di |= 2;
        else if (q > 0xbe) si |= 0x1000;
        q = in->animal_byte_17c / n;
        if (q < 0x4a) di |= 4;
        else if (q > 0xbe) si |= 0x4000;
        if (in->animal_byte_168 / n > 0xbe) si |= 0x10;
        if (in->animal_byte_164 / n < 0x37) di |= 0x1000;
        if (in->animal_nz < 4) di |= 0x100;
        else if (in->animal_nz > 16) si |= 1;
    }
    /* Plant block (10:0xe571), same shape. */
    if (in->plant_species != 0 && in->plant_population != 0) {
        const uint32_t n = in->plant_species;
        uint32_t q = in->plant_byte_174 / n;
        if (q < 0x4a) di |= 8;
        else if (q > 0xbe) si |= 0x800;
        q = in->plant_byte_178 / n;
        if (q < 0x4a) di |= 0x10;
        else if (q > 0xbe) si |= 0x2000;
        q = in->plant_byte_17c / n;
        if (q < 0x4a) di |= 0x20;
        else if (q > 0xbe) si |= 0x8000;
        if (in->plant_byte_168 / n > 0xbe) si |= 0x20;
        if (in->plant_byte_164 / n < 0x37) di |= 0x2000;
        if (in->plant_nz < 4) di |= 0x800;
        else if (in->plant_nz > 24) si |= 0x200;
    }
    /* Population / largest-species checks (10:0xe67e). */
    if (in->animal_population == 0) di |= 0x8000;
    else if (in->animal_max_pop < 5) di |= 0x40;
    else if (in->animal_max_pop > 50) si |= 4;
    if (in->plant_population == 0) di |= 0x4000;
    else if (in->plant_max_diff < 8) di |= 0x80;
    else if (in->plant_max_diff > 100) si |= 2;
    /* Population per word-sum unit (10:0xe6fb). */
    if (in->animal_word_250 != 0 &&
        in->animal_population / in->animal_word_250 < 6)
        di |= 0x200;
    if (in->plant_word_250 != 0 &&
        in->plant_population / in->plant_word_250 < 6)
        di |= 0x400;
    if (in->score_factor != 0 &&
        in->score / in->score_factor > 1600)
        si |= 8;
    if (in->animal_word_1ec != 0) si |= 0x40;
    if (in->plant_word_1ec != 0) si |= 0x80;
    if (bad) *bad = di;
    if (good) *good = si;
}

int16_t evaluation_status_pick(uint16_t bad, uint16_t good,
                               SimRng *rng, int16_t previous) {
    /* Bad-bit -> ptr (bits 14/15 have no case: unchanged);
     * good-bit -> ptr.  Tables read off the switch bodies at
     * 10:0xe852..0xe8d4 (bad) and 10:0xe990..0xea14 (good). */
    static const int16_t kBadPtr[16] = {
        45, 46, 47, 48, 49, 50, 51, 52,
        53, 54, 55, 66, 74, 75, 0, 0};
    static const int16_t kGoodPtr[16] = {
        56, 57, 58, 59, 60, 61, 62, 63,
        64, 67, 68, 69, 70, 71, 72, 73};
    if (!rng) return previous;
    uint16_t flags = good;
    const int16_t *table = kGoodPtr;
    if (bad != 0) {
        /* 10:0xe79a: good == 0x40 exactly always picks bad;
         * otherwise _Random() & 0x7f < 0x20 (25%) picks good
         * despite the bad flags. */
        bool pick_bad = good == 0x40;
        if (!pick_bad)
            pick_bad =
                ((uint16_t)SimRng_random(rng) & 0x7f) >= 0x20;
        if (pick_bad) {
            flags = bad;
            table = kBadPtr;
        }
    }
    if (flags == 0) return previous;  /* unreachable: good
                                       * is seeded 0x100 */
    int start = (uint16_t)SimRng_q_random(rng) & 0xf;
    for (int i = 0; i < 16; ++i) {
        const int bit = (start + i) & 0xf;
        if (flags & (uint16_t)(1u << bit)) {
            const int16_t ptr = table[bit];
            return ptr != 0 ? ptr : previous;
        }
    }
    return previous;
}

int16_t evaluation_status_ptr(const EvaluationStatusInputs *in,
                              SimRng *rng, int16_t previous) {
    uint16_t bad = 0, good = 0;
    evaluation_status_flags(in, &bad, &good);
    return evaluation_status_pick(bad, good, rng, previous);
}

/* Gather the producer inputs from the live protos exactly as
 * 10:0xe234..0xe45c does, then run it.  A proto contributes
 * census sums only when its buffer pointer dword+0x148 is
 * non-null; in the port that is a resolvable census buffer
 * (stats_buffer).  Unresolvable buffers read as zero, the
 * established null-resolver deviation. */
static void evaluation_status_producer(DailyWorldIO *io,
                                       uint32_t animal_nz,
                                       uint32_t plant_nz) {
    if (!io->rng) return;  /* no stream, no draw (labelled) */
    EvaluationStatusInputs in;
    memset(&in, 0, sizeof in);
    for (int i = 0; i < 32; ++i) {
        uint8_t *proto = io->zoo[i];
        if (!proto || proto_dword(proto, 4) == 0) continue;
        const uint8_t cl = proto[0x3e1];
        const uint8_t al = proto[0x3e0];
        if (stats_buffer(io, proto, 0x148)) {
            in.animal_byte_174 += stats_byte(io, proto, 0x174, cl);
            in.animal_byte_178 += stats_byte(io, proto, 0x178, cl);
            in.animal_byte_17c += stats_byte(io, proto, 0x17c, cl);
            in.animal_byte_168 += stats_byte(io, proto, 0x168, cl);
            in.animal_byte_164 += stats_byte(io, proto, 0x164, cl);
            in.animal_word_250 +=
                proto_word(proto, 0x250 + (size_t)al * 2);
            in.animal_word_1ec +=
                proto_word(proto, 0x1ec + (size_t)al * 2);
        }
        const uint32_t pop = (uint32_t)proto_dword(proto, 4);
        if (pop > in.animal_max_pop) in.animal_max_pop = pop;
        ++in.animal_species;
    }
    for (int i = 0; i < 32; ++i) {
        uint8_t *proto = io->leaf[i];
        if (!proto) continue;
        const uint32_t pop = (uint32_t)proto_dword(proto, 4);
        const uint32_t base = (uint32_t)proto_dword(proto, 8);
        if (pop == base) continue;
        const uint8_t cl = proto[0x3e1];
        const uint8_t al = proto[0x3e0];
        if (stats_buffer(io, proto, 0x148)) {
            in.plant_byte_174 += stats_byte(io, proto, 0x174, cl);
            in.plant_byte_178 += stats_byte(io, proto, 0x178, cl);
            in.plant_byte_17c += stats_byte(io, proto, 0x17c, cl);
            in.plant_byte_164 += stats_byte(io, proto, 0x164, cl);
            in.plant_word_250 +=
                proto_word(proto, 0x250 + (size_t)al * 2);
            in.plant_word_1ec +=
                proto_word(proto, 0x1ec + (size_t)al * 2);
            in.plant_byte_168 += stats_byte(io, proto, 0x168, cl);
        }
        const uint32_t diff = pop - base;
        if (diff > in.plant_max_diff) in.plant_max_diff = diff;
        ++in.plant_species;
    }
    in.animal_population =
        (uint32_t)io->state->gAnimalPopulation;
    in.plant_population = (uint32_t)io->state->gPlantPopulation;
    in.animal_nz = animal_nz;
    in.plant_nz = plant_nz;
    in.score = (uint32_t)io->evaluation_score;
    in.score_factor = (uint32_t)io->state->gScoreFactor;
    /* RNG stream: the original draws _Random/_QRandom from
     * the shared stream here (daily _Dawdle -> census ->
     * evaluation), which would shift every later simulation
     * draw and change the BREMSBIZ checksum trajectory.
     * Like the QRand pitch jitter, whether to plumb a
     * presentation draw into the sim stream is the maintainer's
     * call, so the pick runs on a cloned stream state: the
     * phrase is the one the original's draws would select
     * at this moment, but the sim stream does not advance.
     * Labelled deviation; flip to io->rng if he rules
     * faithful-stream. */
    SimRng peek = *io->rng;
    io->eval_status_ptr = evaluation_status_ptr(
        &in, &peek, io->eval_status_ptr);
}

void update_evaluation(DailyWorldIO *io, int16_t redraw,
                       int16_t previous) {
    if (!io) return;
    get_animal_diversity_stats(io);
    get_plant_diversity_stats(io);
    /* 10:0xea1e group counts, after the diversity stats and
     * before the score (original call order at 10:0xd9f0). */
    evaluation_group_counts(io->plant_diversity,
                            io->animal_move_diversity,
                            io->animal_food_diversity,
                            io->eval_values, io->eval_visible);
    uint32_t animal_nz = 0, plant_nz = 0;
    for (int r = 0; r < 4; ++r)
        for (int col = 0; col < 6; ++col)
            if (io->animal_diversity[r][col] != 0) ++animal_nz;
    for (int r = 0; r < 8; ++r)
        for (int col = 0; col < 8; ++col)
            if (io->plant_diversity[r][col] != 0) ++plant_nz;
    int32_t eco = get_eco_score_day(io, previous ? 0x30 : 0x31);
    uint32_t score =
        (uint32_t)eco * (uint32_t)io->state->gScoreFactor;
    score = (score * (animal_nz * 4 + plant_nz)) >> 6;
    uint32_t year_factor =
        (uint32_t)(dirty_log64x((uint32_t)io->state->gYear) >> 6) +
        1;
    score *= year_factor;
    int32_t new_score = (int32_t)score;
    int32_t pct = 0;
    if (io->state->gLastScore != 0) {
        int32_t diff =
            (int32_t)((uint32_t)new_score -
                      (uint32_t)io->state->gLastScore);
        int32_t scaled = (int32_t)((uint32_t)diff * 300u);
        pct = (scaled == INT32_MIN && io->state->gLastScore == -1)
                  ? INT32_MIN
                  : scaled / io->state->gLastScore;
    }
    io->evaluation_score = new_score;
    io->evaluation_pct_change = pct;
    io->state->gLastScore = new_score;
    /* 10:0xe1be status-phrase producer (session 55), called
     * by _UpdateEvaluation at 10:0xdd8b after the score and
     * picture visibility, before the draw helper. */
    evaluation_status_producer(io, animal_nz, plant_nz);
    if (redraw && io->census_window_open.fn &&
        io->census_window_open.fn(io->census_window_open.ctx,
                                  0x1500) &&
        io->census_update_window.fn)
        io->census_update_window.fn(io->census_update_window.ctx,
                                    0x1500);
}

// ---- Gene pools / population -> prototype -------------------------

typedef struct GenePoolCtx {
    DailyWorldIO *io;
    bool is_animal;
    int16_t gene;
    bool discrete;
    uint16_t *pool;
} GenePoolCtx;

static void pool_bump(GenePoolCtx *c, int bucket) {
    if (bucket >= 0 && bucket < 64) c->pool[bucket]++;
}

// Continuous bucket for a plain genome byte: byte >> 3.
static int continue_bucket_byte(uint8_t b) { return b >> 3; }
// Continuous bucket for the nibble genes: value already masked
// to a multiple of 0x10 (or the plant scaled forms); the
// original adds 0xf when nonzero, clears bit 2, shifts >> 3.
static int continue_bucket_scaled(uint32_t v) {
    if (v != 0) v += 0xf;
    return (int)((v & ~4u) >> 3);
}

static void continue_pool_member_cb(void *ctx, uint8_t *m) {
    GenePoolCtx *c = (GenePoolCtx *)ctx;
    if (!(m[8] & 1)) return;
    if (!c->is_animal && (m[8] & 0x10)) return;
    uint8_t *inner = inner_of_member(c->io, m);
    int bucket = -1;
    if (!c->is_animal) {
        switch (c->gene) {
            case 1: {
                uint32_t v = (uint32_t)(m[0x23] & 0x3f) * 4;
                if (v != 0) v += 3;
                bucket = (int)((v & ~4u) >> 3);
                break;
            }
            case 2:
                bucket = continue_bucket_scaled(
                    (uint32_t)(m[0x24] & 7) << 5);
                break;
            case 3:
                bucket = continue_bucket_scaled(
                    (uint32_t)(m[0x24] & 0x38) << 2);
                break;
            case 4: bucket = continue_bucket_byte(m[0x1c]); break;
            case 5: bucket = continue_bucket_byte(m[0x1d]); break;
            case 6: bucket = continue_bucket_byte(m[0x1e]); break;
            case 7: bucket = continue_bucket_byte(m[0x20]); break;
            case 8: bucket = continue_bucket_byte(m[0x1f]); break;
            case 9: bucket = continue_bucket_byte(m[0x21]); break;
            default: break;
        }
        pool_bump(c, bucket);
        return;
    }
    if (!inner) return;
    switch (c->gene) {
        case 1: bucket = continue_bucket_byte(m[0x1f]); break;
        case 2: bucket = continue_bucket_byte(m[0x22]); break;
        case 3: bucket = continue_bucket_byte(inner[0x2a]); break;
        case 4: bucket = continue_bucket_byte(inner[0x1f]); break;
        case 5: bucket = continue_bucket_byte(m[0x1c]); break;
        case 6: bucket = continue_bucket_byte(inner[0x20]); break;
        case 7: bucket = continue_bucket_byte(inner[0x23]); break;
        case 8: bucket = continue_bucket_byte(m[0x1d]); break;
        case 9: bucket = continue_bucket_byte(inner[0x21]); break;
        case 10: bucket = continue_bucket_byte(inner[0x24]); break;
        case 11: bucket = continue_bucket_byte(m[0x1e]); break;
        case 12: bucket = continue_bucket_byte(inner[0x22]); break;
        case 13: bucket = continue_bucket_byte(inner[0x25]); break;
        case 14: bucket = continue_bucket_byte(m[0x21]); break;
        case 15: bucket = continue_bucket_byte(inner[0x29]); break;
        case 16: bucket = continue_bucket_byte(inner[0x27]); break;
        case 17: bucket = continue_bucket_byte(inner[0x26]); break;
        case 18:
            bucket = continue_bucket_scaled(m[0x23] & 0xf0);
            break;
        case 19: bucket = continue_bucket_byte(m[0x20]); break;
        case 20:
            bucket = continue_bucket_scaled(
                (uint32_t)(inner[0x1e] & 0xf) << 4);
            break;
        case 21:
            bucket = continue_bucket_scaled(inner[0x1e] & 0xf0);
            break;
        case 22: bucket = continue_bucket_byte(inner[0x2c]); break;
        case 23:
            bucket = continue_bucket_scaled(m[0x24] & 0xf0);
            break;
        default: break;
    }
    pool_bump(c, bucket);
}

static void discrete_pool_member_cb(void *ctx, uint8_t *m) {
    GenePoolCtx *c = (GenePoolCtx *)ctx;
    if (!(m[8] & 1)) return;
    if (!c->is_animal && (m[8] & 0x10)) return;
    uint8_t *inner = inner_of_member(c->io, m);
    if (!c->is_animal) {
        switch (c->gene) {
            case 1: pool_bump(c, m[0x22] >> 6); break;
            case 2: pool_bump(c, (m[0x22] & 0x30) >> 4); break;
            case 3: {
                // 0->0, 4->3, 8->1, 0xc->2 (original mapping).
                static const int8_t kMap[4] = {0, 3, 1, 2};
                pool_bump(c, kMap[(m[0x22] & 0xc) >> 2]);
                break;
            }
            case 4: pool_bump(c, m[0x24] >> 6); break;
            case 5: pool_bump(c, (m[0x22] & 2) ? 1 : 0); break;
            case 6: pool_bump(c, (m[0x22] & 1) ? 0 : 1); break;
            default: break;
        }
        return;
    }
    if (!inner) return;
    switch (c->gene) {
        case 1: pool_bump(c, get_gender_gene_val(inner)); break;
        case 2:
            for (int i = 0; i < 4; ++i)
                if (m[0x24] & (1 << i)) pool_bump(c, i);
            break;
        case 3: {
            static const uint8_t kBit[6] = {0x20, 0x10, 0x08,
                                            0x40, 0x80, 0x04};
            for (int i = 0; i < 6; ++i)
                if (inner[0x28] & kBit[i]) pool_bump(c, i);
            break;
        }
        case 4: {
            // member+0x23 & 0xc: 0xc->0, 0/4->2, 8->1.
            static const int8_t kMap[4] = {2, 2, 1, 0};
            pool_bump(c, kMap[(m[0x23] & 0xc) >> 2]);
            break;
        }
        case 5: pool_bump(c, m[0x23] & 3); break;
        case 6:
        case 7: {
            uint8_t tag = c->gene == 6 ? 0xc0 : 0x80;
            for (int i = 0; i < 8; ++i) {
                uint8_t b = inner[0x2d + i];
                if ((b & 0xc0) == tag) pool_bump(c, b & 0x3f);
            }
            break;
        }
        case 8: pool_bump(c, inner[0x2b] & 3); break;
        case 9: {
            // inner+0x2b & 0xc: 0/4->0, 8->1, 0xc->2.
            static const int8_t kMap[4] = {0, 0, 1, 2};
            pool_bump(c, kMap[(inner[0x2b] & 0xc) >> 2]);
            break;
        }
        default: break;
    }
}

static void fill_gene_pool(DailyWorldIO *io, uint8_t *proto,
                           int16_t kind, int16_t gene,
                           uint16_t pool[64], bool discrete) {
    memset(pool, 0, 64 * sizeof pool[0]);
    if (!io || !proto) return;
    GenePoolCtx c;
    c.io = io;
    c.is_animal = kind == 0;
    c.gene = gene;
    c.discrete = discrete;
    c.pool = pool;
    for_each_species_member(
        io, c.is_animal, proto[0x3e8],
        discrete ? discrete_pool_member_cb
                 : continue_pool_member_cb,
        &c);
}

void daily_continue_gene_pool(DailyWorldIO *io, uint8_t *proto,
                              int16_t kind, int16_t gene,
                              uint16_t pool[64]) {
    fill_gene_pool(io, proto, kind, gene, pool, false);
}

void daily_discrete_gene_pool(DailyWorldIO *io, uint8_t *proto,
                              int16_t kind, int16_t gene,
                              uint16_t pool[64]) {
    fill_gene_pool(io, proto, kind, gene, pool, true);
}

static int16_t pool_argmax(const uint16_t pool[64]) {
    int16_t best = -1;
    uint16_t best_value = 0;
    for (int i = 0; i < 64; ++i)
        if (pool[i] > best_value) {
            best_value = pool[i];
            best = (int16_t)i;
        }
    return best;
}

int16_t daily_continue_gene_max(DailyWorldIO *io, uint8_t *proto,
                                int16_t kind, int16_t gene,
                                uint16_t pool[64]) {
    daily_continue_gene_pool(io, proto, kind, gene, pool);
    return pool_argmax(pool);
}

int16_t daily_discrete_gene_max(DailyWorldIO *io, uint8_t *proto,
                                int16_t kind, int16_t gene,
                                uint16_t pool[64]) {
    daily_discrete_gene_pool(io, proto, kind, gene, pool);
    return pool_argmax(pool);
}

// Normal continuous gene: proto/inner byte = max*8 + QRandom&7.
static void pop2_continue_byte(DailyWorldIO *io, uint8_t *proto,
                               int16_t kind, int16_t gene,
                               uint8_t *target, uint16_t pool[64]) {
    int16_t max = daily_continue_gene_max(io, proto, kind, gene,
                                          pool);
    if (max != -1)
        *target = (uint8_t)((qr_byte(io) & 7) + max * 8);
}

void do_population2_prototype(DailyWorldIO *io, uint8_t *proto,
                              bool is_animal) {
    if (!io || !proto) return;
    uint16_t pool[64];
    uint8_t *inner = inner_of_proto(io, proto);
    if (is_animal && !inner) return;
    if (is_animal) {
        // Gene order is the original call order (RNG-critical).
        static const struct {
            int16_t gene;
            int8_t target;  // proto offset, or -(inner offset)
        } kGenes[] = {
            {1, 0x47},  {2, 0x4a},  {3, -0x2a}, {4, -0x1f},
            {5, 0x44},  {6, -0x20}, {7, -0x23}, {8, 0x45},
            {9, -0x21}, {10, -0x24}, {11, 0x46}, {12, -0x22},
            {13, -0x25}, {14, 0x49}, {15, -0x29}, {16, -0x27},
            {17, -0x26},
        };
        for (size_t i = 0; i < sizeof kGenes / sizeof kGenes[0];
             ++i) {
            uint8_t *target = kGenes[i].target >= 0
                                  ? proto + kGenes[i].target
                                  : inner - kGenes[i].target;
            pop2_continue_byte(io, proto, 0, kGenes[i].gene,
                               target, pool);
        }
        int16_t max;
        max = daily_continue_gene_max(io, proto, 0, 18, pool);
        if (max != -1) {
            proto[0x4b] &= 0xf;
            // BUG-PRESERVED: assignment, not OR (low nibble lost).
            proto[0x4b] = (uint8_t)(((uint8_t)max & 0xfe) << 3);
        }
        max = daily_continue_gene_max(io, proto, 0, 23, pool);
        if (max != -1) {
            proto[0x4c] &= 0xf;
            // BUG-PRESERVED: assignment, not OR.
            proto[0x4c] = (uint8_t)(((uint8_t)max & 0xfe) << 3);
        }
        pop2_continue_byte(io, proto, 0, 19, proto + 0x48, pool);
        max = daily_continue_gene_max(io, proto, 0, 20, pool);
        if (max != -1) {
            inner[0x1e] &= 0xf0;
            inner[0x1e] |= (uint8_t)((max >> 1) & 0xf);
        }
        max = daily_continue_gene_max(io, proto, 0, 21, pool);
        if (max != -1) {
            inner[0x1e] &= 0xf;
            inner[0x1e] |= (uint8_t)(((uint8_t)max & 0xfe) << 3);
        }
        pop2_continue_byte(io, proto, 0, 22, inner + 0x2c, pool);

        // Discrete genes 1..3 only when population >> 3 != 0.
        uint32_t threshold =
            (uint32_t)proto_dword(proto, 4) >> 3;
        if (threshold != 0) {
            max = daily_discrete_gene_max(io, proto, 0, 1, pool);
            inner[0x28] &= 0xfc;
            if (max >= 1 && max <= 3) inner[0x28] |= (uint8_t)max;
            daily_discrete_gene_pool(io, proto, 0, 2, pool);
            proto[0x4c] &= 0xf0;
            if (threshold <= 0xffff)
                for (int i = 0; i < 4; ++i)
                    if (threshold <= pool[i])
                        proto[0x4c] |= (uint8_t)(1 << i);
            daily_discrete_gene_pool(io, proto, 0, 3, pool);
            inner[0x28] &= 3;
            if (threshold <= 0xffff) {
                static const uint8_t kBit[6] = {0x20, 0x10, 0x08,
                                                0x40, 0x80, 0x04};
                for (int i = 0; i < 6; ++i)
                    if (threshold <= pool[i])
                        inner[0x28] |= kBit[i];
            }
        }
        max = daily_discrete_gene_max(io, proto, 0, 4, pool);
        proto[0x4b] &= 0xf3;
        if (max == 0)
            proto[0x4b] |= 0xc;
        else if (max == 1)
            proto[0x4b] |= 8;
        else if (max == 2 || max == 3)
            proto[0x4b] |= 4;
        max = daily_discrete_gene_max(io, proto, 0, 8, pool);
        inner[0x2b] &= 0xfc;
        if (max >= 1 && max <= 3) inner[0x2b] |= (uint8_t)max;
        max = daily_discrete_gene_max(io, proto, 0, 9, pool);
        inner[0x2b] &= 0xf3;
        if (max == 0) {
            if ((qr_byte(io) & 1) == 0) inner[0x2b] |= 4;
        } else if (max == 1)
            inner[0x2b] |= 8;
        else if (max == 2)
            inner[0x2b] |= 0xc;
        max = daily_discrete_gene_max(io, proto, 0, 5, pool);
        proto[0x4b] &= 0xfc;
        if (max >= 1 && max <= 3) proto[0x4b] |= (uint8_t)max;
        // Preference lists: top-8 indices of pools 6 and 7.
        int32_t rank[2][8];
        for (int g = 0; g < 2; ++g) {
            daily_discrete_gene_pool(io, proto, 0,
                                     (int16_t)(6 + g), pool);
            for (int r = 0; r < 8; ++r) {
                int16_t best = pool_argmax(pool);
                rank[g][r] = best;  // -1 == 0xffff in the original
                if (best != -1) pool[best] = 0;
            }
        }
        // inner+0x2d..0x34: rank7[0..3] pair with rank6[4..7]
        // (tags 0x80 primary / 0xc0 fallback), rank6[0..3] pair
        // with rank7[4..7] (tags swapped); QRandom fallback.
        for (int i = 0; i < 4; ++i) {
            int32_t primary = rank[1][i];
            int32_t fallback = rank[0][4 + i];
            inner[0x34 - i] =
                primary != -1
                    ? (uint8_t)(primary | 0x80)
                    : fallback != -1
                          ? (uint8_t)(fallback | 0xc0)
                          : (uint8_t)(qr_byte(io) & 0x3f);
        }
        for (int i = 0; i < 4; ++i) {
            int32_t primary = rank[0][i];
            int32_t fallback = rank[1][4 + i];
            inner[0x30 - i] =
                primary != -1
                    ? (uint8_t)(primary | 0xc0)
                    : fallback != -1
                          ? (uint8_t)(fallback | 0x80)
                          : (uint8_t)(qr_byte(io) & 0x3f);
        }
        return;
    }
    // Plant continuous genes.
    int16_t max;
    max = daily_continue_gene_max(io, proto, 1, 1, pool);
    if (max != -1) {
        proto[0x4b] &= 0xc0;
        proto[0x4b] |= (uint8_t)((qr_byte(io) & 1) + max * 2);
    }
    max = daily_continue_gene_max(io, proto, 1, 2, pool);
    if (max != -1) {
        proto[0x4c] &= 0xf8;
        proto[0x4c] |= (uint8_t)(max >> 2);
    }
    max = daily_continue_gene_max(io, proto, 1, 3, pool);
    if (max != -1) {
        proto[0x4c] &= 0xc7;
        proto[0x4c] |= (uint8_t)(((uint8_t)max & 0x1c) << 1);
    }
    static const struct {
        int16_t gene;
        uint8_t target;
    } kPlantGenes[] = {{4, 0x44}, {5, 0x45}, {6, 0x46},
                       {7, 0x48}, {8, 0x47}, {9, 0x49}};
    for (size_t i = 0; i < sizeof kPlantGenes / sizeof kPlantGenes[0];
         ++i)
        pop2_continue_byte(io, proto, 1, kPlantGenes[i].gene,
                           proto + kPlantGenes[i].target, pool);
    // Plant discrete genes.
    max = daily_discrete_gene_max(io, proto, 1, 1, pool);
    proto[0x4a] &= 0x3f;
    if (max >= 1 && max <= 3)
        proto[0x4a] |= (uint8_t)(max << 6);
    max = daily_discrete_gene_max(io, proto, 1, 2, pool);
    proto[0x4a] &= 0xcf;
    if (max >= 1 && max <= 3)
        proto[0x4a] |= (uint8_t)(max << 4);
    max = daily_discrete_gene_max(io, proto, 1, 3, pool);
    proto[0x4a] &= 0xf3;
    if (max == 1)
        proto[0x4a] |= 8;
    else if (max == 2)
        proto[0x4a] |= 0xc;
    else if (max == 3)
        proto[0x4a] |= 4;
    max = daily_discrete_gene_max(io, proto, 1, 4, pool);
    proto[0x4c] &= 0x3f;
    if (max >= 1 && max <= 3)
        proto[0x4c] |= (uint8_t)(max << 6);
    max = daily_discrete_gene_max(io, proto, 1, 5, pool);
    proto[0x4a] &= 0xfd;
    if (max == 1) proto[0x4a] |= 2;
    max = daily_discrete_gene_max(io, proto, 1, 6, pool);
    proto[0x4a] &= 0xfe;
    if (max == 0) proto[0x4a] |= 1;
}

static void touch_up_proto(DailyWorldIO *io, uint8_t *proto) {
    DisasterState ds;
    DisasterState_init(&ds);
    ds.create_immortal = io->state->gCreateImmortalMutants;
    ds.create_filter = io->state->gCreateFilterMutants;
    ds.create_carnivore = io->state->gCreateCarnivoreMutants;
    ds.use_alternate_ga = io->state->gUseAlternateGA;
    ds.selected_scenario = io->state->gTheSelectedScenario;
    ds.num_animal_species = io->state->gNumAnimalSpecies;
    ds.num_plant_species = io->state->gNumPlantSpecies;
    touch_up_mutant_genes(proto + 0x28, inner_of_proto(io, proto),
                          &ds, io->rng);
}

void daily_adjust_all_species_proto(DailyWorldIO *io) {
    if (!io) return;
    for (int i = 0; i < 32; ++i) {
        for (int kind = 0; kind < 2; ++kind) {
            bool is_animal = kind == 0;
            uint8_t *proto = is_animal ? io->zoo[i] : io->leaf[i];
            if (!proto || proto_dword(proto, 4) == 0) continue;
            do_population2_prototype(io, proto, is_animal);
            if (io->state->gTheSelectedScenario == 5)
                touch_up_proto(io, proto);
        }
    }
}

// ---- Initialize genome / species ----------------------------------

// _SetRandomState 2:0xe968 observable core (see daily.h).
// rec is a member record (0x26 B) or the proto genome record
// (proto+0x28, same layout: genes at rec+0x1c).  Sweep 2
// generalised the proto-only form to the member form used by
// _AddOneToPopulation (9:0x1927): gene offsets below are
// rec-relative (proto+0x44 == rec+0x1c etc.), draw order and
// counts unchanged.  layers/cell feed the _SetCommonState
// tail (plant stage bits); NULL layers = cell-less proto
// record, stage read as 0.
static void set_random_state_rec(DailyWorldIO *io, uint8_t *rec,
                                 uint8_t *inner, bool is_animal,
                                 int32_t cell,
                                 const struct CellLayers *layers) {
    put_proto_word(rec, 10, (uint16_t)(rec[0x1e] << 8));
    put_proto_word(rec, 12, (uint16_t)(rec[0x1c] << 8));
    put_proto_word(rec, 16, (uint16_t)(rec[0x1d] << 8));
    rec[9] = 0;
    if (!is_animal) {
        put_proto_word(rec, 22, 0);
        put_proto_word(rec, 20, 0);
        uint8_t top = rec[0x22] & 0xc0;
        if (top == 0x40 || top == 0x80) {
            rec[0x22] &= 0x3f;
            rec[0x22] |= (qr_byte(io) & 1) == 0 ? 0x80 : 0x40;
        }
    } else {
        int32_t max_age = 0, fertile = 0, old_age = 0;
        get_animal_age_params(rec, inner,
                              (uint8_t)io->state->gLifeSpanExp,
                              &max_age, &fertile, &old_age);
        uint32_t age = ((uint32_t)qr_byte(io) *
                        (uint32_t)old_age) >>
                       8;
        put_proto_word(rec, 22, (uint16_t)age);
        put_proto_word(inner, 4, 0);
        inner[0x38] = qr_byte(io) & 7;
        inner[0x39] = 1;
        static const struct {
            uint8_t gene_off;    // rec byte
            uint8_t cap_hi_off;  // inner byte
            uint8_t cap_lo_off;
            uint8_t word_off;
            uint8_t word2_off;
        } kCaps[3] = {
            {0x1e, 0x22, 0x25, 0x0e, 0x10},
            {0x1c, 0x20, 0x23, 0x0a, 0x0c},
            {0x1d, 0x21, 0x24, 0x06, 0x08},
        };
        for (int i = 0; i < 3; ++i) {
            uint32_t hi = (uint32_t)rec[kCaps[i].gene_off] *
                          inner[kCaps[i].cap_hi_off];
            uint32_t lo = (hi >> 8) * inner[kCaps[i].cap_lo_off];
            put_proto_word(inner, kCaps[i].word_off, (uint16_t)hi);
            put_proto_word(inner, kCaps[i].word2_off, (uint16_t)lo);
            if (lo == hi) {
                if (lo == 0)
                    put_proto_word(
                        inner, kCaps[i].word_off,
                        (uint16_t)(proto_word(inner,
                                              kCaps[i].word_off) +
                                   1));
                else
                    put_proto_word(
                        inner, kCaps[i].word2_off,
                        (uint16_t)(proto_word(inner,
                                              kCaps[i].word2_off) -
                                   1));
            }
        }
        inner[3] = 0xff;
        if ((inner[0x28] & 3) != 2) {
            inner[0x28] &= 0xfc;
            uint32_t pct = rec[0x23] >> 4;
            if (pct == 0) pct = 1;
            if ((uint32_t)((uint16_t)SimRng_random(io->rng) & 0x7f) <
                (pct << 3))
                inner[0x28] |= 1;
        }
        if ((inner[0x2b] & 0xc) == 0 || (inner[0x2b] & 0xc) == 4) {
            inner[0x2b] &= 0xf3;
            if ((qr_byte(io) & 1) == 0) inner[0x2b] |= 4;
        }
        uint32_t divisor = change_short_zero_to_one(
            (int16_t)(qr_byte(io) & 7));
        uint32_t height = rec[0x1f] ? rec[0x1f] : 1;
        put_proto_word(rec, 20,
                       (uint16_t)((height << 8) / divisor));
    }
    EngineLoopState ls;
    EngineLoopState_init(&ls);
    ls.life_span_exp = (uint8_t)io->state->gLifeSpanExp;
    if (layers) {
        set_common_state(&ls, rec, inner, cell, layers, io->rng,
                         NULL);
    } else {
        uint8_t zero_cell = 0;
        CellLayers zero_layers;
        CellLayers_init(&zero_layers);
        zero_layers.plant_cell.p = &zero_cell;
        zero_layers.plant_cell.n = 1;
        set_common_state(&ls, rec, inner, 0, &zero_layers,
                         io->rng, NULL);
    }
}
static void set_random_state(DailyWorldIO *io, uint8_t *proto,
                             uint8_t *inner, bool is_animal) {
    set_random_state_rec(io, proto + 0x28, inner, is_animal, 0,
                         NULL);
}
void set_random_state_member(DailyWorldIO *io, uint8_t *member,
                             uint8_t *inner, bool is_animal,
                             int32_t cell,
                             const struct CellLayers *layers) {
    if (!io || !member || (is_animal && !inner)) return;
    set_random_state_rec(io, member, inner, is_animal, cell,
                         layers);
}

void initialize_orgot_genome(DailyWorldIO *io, uint8_t *proto,
                             uint8_t *inner, bool is_animal) {
    if (!io || !proto) return;
    proto[0x47] = qr_byte(io);
    proto[0x46] = qr_byte(io);
    proto[0x44] = qr_byte(io);
    proto[0x45] = qr_byte(io);
    proto[0x48] = qr_byte(io);
    if (!is_animal) {
        proto[0x49] = qr_byte(io);
        proto[0x4a] = (qr_byte(io) & 1) == 0 ? 0x40 : 0x80;
        proto[0x4a] |= qr_byte(io) & 0x30;
        proto[0x4a] |= qr_byte(io) & 0xc;
        proto[0x4a] |= qr_byte(io) & 2;
        proto[0x4a] |= qr_byte(io) & 1;
        proto[0x4b] = qr_byte(io) & 0x3f;
        proto[0x4c] = qr_byte(io) & 0xc0;
    } else if (inner) {
        proto[0x49] = (uint8_t)((qr_byte(io) & 0xfe) + 1);
        proto[0x4b] = qr_byte(io) & 3;
        proto[0x4b] |= qr_byte(io) & 0xf0;
        proto[0x4b] |= qr_byte(io) & 0xc;
        inner[0x29] = qr_byte(io) & 0x7f;
        inner[0x28] = qr_byte(io) & 1;
        inner[0x28] |= qr_byte(io) & 0xfc;
        inner[0x27] = (uint8_t)((qr_byte(io) & 0x3f) - 0x40);
        put_proto_word(inner, 4, 0);
        inner[0x26] = qr_byte(io) & 0x3f;
        inner[0x22] = 0xbf;
        inner[0x25] = 0x1f;
        inner[0x20] = 0xdf;
        inner[0x23] = 0x3f;
        inner[0x21] = 0x9f;
        inner[0x24] = 0x2f;
        // Cap words are recomputed in set_random_state below;
        // the original computes them here too (no RNG), with
        // the same result.
        proto[0x4c] = qr_byte(io) & 0xf0;
        uint8_t low;
        do {
            low = qr_byte(io);
        } while ((low & 0xf) == 0);
        proto[0x4c] |= low & 0xf;
        inner[0x2b] = qr_byte(io) & 0xf;
        inner[0x1e] = qr_byte(io);
        inner[0x1f] = qr_byte(io);
        inner[0x2c] = qr_byte(io);
        proto[0x4a] = qr_byte(io);
        for (int i = 0; i < 8; ++i) {
            uint8_t pref;
            if ((qr_byte(io) & 1) == 0 ||
                io->state->gNumAnimalSpecies < 1) {
                pref = io->state->gNumPlantSpecies < 1
                           ? 0
                           : (uint8_t)(SimRng_q_rand(
                                           io->rng,
                                           io->state
                                               ->gNumPlantSpecies) &
                                       0xdf);
            } else {
                pref = (uint8_t)(SimRng_q_rand(
                                     io->rng,
                                     io->state->gNumAnimalSpecies) |
                                 0x20);
            }
            if (qr_byte(io) & 1) pref |= 0x40;
            inner[0x2d + i] = pref & 0x7f;
        }
    }
    set_random_state(io, proto, inner, is_animal);
}

void initialize_species_core(DailyWorldIO *io, uint8_t *proto,
                             uint8_t *inner, bool is_animal,
                             int16_t index, const char *name) {
    if (!io || !proto) return;
    if (is_animal) {
        put_proto_word(proto, 0x3e6,
                       (uint16_t)((index + 0x40) * 4));
        /* _FlipIconGlobal(0/2, base): regenerate flip parts
         * from the slot's existing tiles. */
        if (io->tile_bank) {
            int base = (index + 0x40) * 4;
            genome_flip_icon_global(io->tile_bank,
                                    io->tile_bank_tiles, base, 0);
            genome_flip_icon_global(io->tile_bank,
                                    io->tile_bank_tiles, base, 2);
        }
    } else {
        put_proto_word(proto, 0x3e6,
                       (uint16_t)((index + 0xc0) * 4));
        proto[0x3f0] =
            (uint8_t)SimRng_q_rand(io->rng, 8);
        proto[0x3f1] =
            (uint8_t)SimRng_q_rand(io->rng, 0x12);
        proto[0x3f2] =
            (uint8_t)SimRng_q_rand(io->rng, 8);
    }
    put_proto_word(proto, 0x1c, 1);
    put_proto_word(proto, 0x1e, 0);
    proto[0x3e9] = 1;
    proto[1000] = (uint8_t)index;
    put_proto_word(proto, 0x3e4, 1);
    if (name) {
        size_t len = strlen(name);
        if (len > 31) len = 31;
        memcpy(proto + 0xc, name, len);
        proto[0xc + len] = 0;
    }
    proto[0x3f3] = 0xff;
    proto[0x30] = 0;
    // _BringOrgotToLife observable state on the proto record.
    proto[0x28 + 8] = is_animal ? 1 : 0x11;
    put_proto_dword(proto, 0x28 + 4, 0);
    if (is_animal && inner) memset(inner, 0, 58);
    initialize_orgot_genome(io, proto, inner, is_animal);
    if (io->state->gTheSelectedScenario == 5)
        touch_up_proto(io, proto);
    make_species_consistent(proto, is_animal ? inner : NULL);
    proto[0x31] = 0x3f;
    proto[0x3ed] = 0x1f;
    proto[0x3ec] = 0x7f;
    /* _GetIconCommonColor store + _AllocStatStorage tail. */
    if (io->tile_bank)
        genome_store_icon_common_color(
            io->tile_bank, io->tile_bank_tiles, is_animal, index,
            proto);
    if (io->state->gAllStatsOn != 0 && io->census_registry &&
        !census_buffer_alloc(io->census_registry, is_animal,
                             index, proto)) {
        io->state->gAllStatsOn = 0;
        io->presentation.general_dialogs++;
        census_buffer_clear_all(io->census_registry);
    }
}

// ---- Randomize species --------------------------------------------

static bool species_live_for_mix(DailyWorldIO *io, bool is_animal,
                                 int16_t index) {
    uint8_t *proto = is_animal ? io->zoo[index] : io->leaf[index];
    if (!proto) return false;
    if (is_animal) return proto_dword(proto, 4) != 0;
    return proto_dword(proto, 4) != proto_dword(proto, 8);
}

// Pick two distinct live parents by QRand(gMarchingMutantNum),
// up to 1001 tries each (original loop bound).  Returns false
// when fewer than 2 live species or random mutants are on.
static bool pick_mix_parents(DailyWorldIO *io, bool is_animal,
                             int16_t *parent_a, int16_t *parent_b) {
    int32_t limit = io->state->gMarchingMutantNum;
    if (limit > 32) limit = 32;
    int live = 0;
    for (int i = 0; i < limit; ++i)
        if (species_live_for_mix(io, is_animal, (int16_t)i)) ++live;
    if (live <= 1 || io->state->gDoRandomMutants != 0) return false;
    int16_t a = -1, b = -1;
    for (int tries = 0; tries <= 1000; ++tries) {
        a = (int16_t)SimRng_q_rand(
            io->rng, io->state->gMarchingMutantNum);
        if (a >= 0 && a < 32 &&
            species_live_for_mix(io, is_animal, a))
            break;
    }
    for (int tries = 0; tries <= 1000; ++tries) {
        b = (int16_t)SimRng_q_rand(
            io->rng, io->state->gMarchingMutantNum);
        if (b >= 0 && b < 32 && b != a &&
            species_live_for_mix(io, is_animal, b))
            break;
    }
    // Original checks only != -1 (always true) and then
    // dereferences both protos; guard the null case instead.
    if (a < 0 || a >= 32 || b < 0 || b >= 32 ||
        !(is_animal ? io->zoo[a] : io->leaf[a]) ||
        !(is_animal ? io->zoo[b] : io->leaf[b]))
        return false;
    *parent_a = a;
    *parent_b = b;
    return true;
}

/* Session 11: genome defaults for randomize when the
 * mutate/combine hooks are null. */
static void daily_genome_params(DailyWorldIO *io,
                                GenomeParams *params) {
    genome_params_from_sim_state(params, io->state);
}
static void daily_genome_history_cb(void *ctx, uint8_t species,
                                    int16_t kind, int16_t code) {
    history((DailyWorldIO *)ctx, species, kind, code);
}

static void randomize_tail(DailyWorldIO *io, uint8_t *proto,
                           bool is_animal, int16_t index,
                           bool is_new) {
    // Unique icon id: QRandom & 0x1f (plant) / 0x3f (animal),
    // 32 tries against the first gMarchingMutantNum slots,
    // then one unchecked draw.
    uint8_t mask = is_animal ? 0x3f : 0x1f;
    uint8_t icon = 0;
    bool unique = false;
    for (int tries = 0; tries < 32 && !unique; ++tries) {
        icon = qr_byte(io) & mask;
        unique = true;
        int32_t limit = io->state->gMarchingMutantNum;
        if (limit > 32) limit = 32;
        for (int i = 0; i < limit; ++i) {
            uint8_t *other =
                is_animal ? io->zoo[i] : io->leaf[i];
            if (other && other[0x3f3] == icon) {
                unique = false;
                break;
            }
        }
    }
    if (!unique) icon = qr_byte(io) & mask;
    proto[0x3f3] = icon;
    put_proto_word(proto, 0x3e6,
                   (uint16_t)((index + (is_animal ? 0x40 : 0xc0)) *
                              4));
    if (io->species_icon.fn)
        io->species_icon.fn(io->species_icon.ctx, is_animal, index,
                            proto);
    else
        daily_owner_species_icon(io, is_animal, index, proto);
    int32_t *counter =
        is_animal ? &io->meat_mutant_num : &io->leaf_mutant_num;
    if ((uint32_t)*counter < 0x5f5e0ffu)
        *counter += 1;
    else
        *counter = 0;
    if (is_new) {
        if (is_animal)
            io->state->gNumAnimalSpecies =
                w16(io->state->gNumAnimalSpecies + 1);
        else
            io->state->gNumPlantSpecies =
                w16(io->state->gNumPlantSpecies + 1);
    }
    uint8_t v;
    do { v = qr_byte(io); } while (v == 0);
    proto[0x31] = v;
    do { v = qr_byte(io); } while (v == 0);
    proto[0x3ed] = v;
    do { v = qr_byte(io); } while (v == 0);
    proto[0x3ec] = v;
}

void randomize_plant_species(DailyWorldIO *io, int16_t index,
                             bool is_new) {
    if (!io || !io->initialize_species.fn) return;
    char name[16];
    snprintf(name, sizeof name, "P%lu.%u",
             (unsigned long)(uint32_t)io->state->gYear,
             (unsigned)(index + 1));
    uint8_t *proto = io->initialize_species.fn(
        io->initialize_species.ctx, false, index, name);
    if (!proto) return;
    if (SimRng_q_rand(io->rng, 100) != 0x2a) {
        int16_t a, b;
        if (pick_mix_parents(io, false, &a, &b)) {
            uint8_t pollen_a[10], pollen_b[10], pollen_dst[10];
            copy_to_pollen(io->leaf[a] + 0x28, pollen_a);
            copy_to_pollen(io->leaf[b] + 0x28, pollen_b);
            GenomeParams params;
            daily_genome_params(io, &params);
            if (io->mutate_genome.fn) {
                io->mutate_genome.fn(io->mutate_genome.ctx, false,
                                     pollen_a, io->leaf[a][0x31]);
                io->mutate_genome.fn(io->mutate_genome.ctx, false,
                                     pollen_b, io->leaf[b][0x31]);
            } else {
                genome_mutate_plant(&params, pollen_a,
                                    io->leaf[a][0x31], io->rng);
                genome_mutate_plant(&params, pollen_b,
                                    io->leaf[b][0x31], io->rng);
            }
            memset(pollen_dst, 0, sizeof pollen_dst);
            if (io->combine_genomes.fn)
                io->combine_genomes.fn(io->combine_genomes.ctx,
                                       false, pollen_a, pollen_b,
                                       pollen_dst, NULL);
            else
                /* Species arg is the new proto (threshold
                 * byte +0x3ec), per disassembly pushes. */
                genome_combine_plant(&params, pollen_a, pollen_b,
                                     proto, pollen_dst, io->rng);
            copy_from_pollen(pollen_dst, proto + 0x28);
            touch_up_proto(io, proto);
        }
    }
    randomize_tail(io, proto, false, index, is_new);
}

void randomize_animal_species(DailyWorldIO *io, int16_t index,
                              bool is_new) {
    if (!io || !io->initialize_species.fn) return;
    char name[16];
    snprintf(name, sizeof name, "A%lu.%u",
             (unsigned long)(uint32_t)io->state->gYear,
             (unsigned)(index + 1));
    uint8_t *proto = io->initialize_species.fn(
        io->initialize_species.ctx, true, index, name);
    if (!proto) return;
    if (SimRng_q_rand(io->rng, 100) != 0x2a) {
        int16_t a, b;
        if (pick_mix_parents(io, true, &a, &b)) {
            uint8_t genes[34];
            memset(genes, 0, sizeof genes);
            copy_to_genes_only_struct(
                io->zoo[b] + 0x28,
                inner_of_proto(io, io->zoo[b]), genes);
            GenomeParams params;
            daily_genome_params(io, &params);
            if (io->mutate_genome.fn)
                io->mutate_genome.fn(io->mutate_genome.ctx, true,
                                     genes, io->zoo[b][0x31]);
            else
                genome_mutate_animal(&params, genes,
                                     io->zoo[b][0x31], io->rng);
            if (io->combine_genomes.fn) {
                io->combine_genomes.fn(
                    io->combine_genomes.ctx, true, io->zoo[a],
                    genes, proto, inner_of_proto(io, proto));
            } else {
                /* Mother is a temp orgot copied from parent
                 * A's proto genome (_CopyOrgotGenome); child
                 * is the new proto record, species the new
                 * proto. */
                uint8_t mother[0x26];
                uint8_t mother_inner[58];
                memset(mother, 0, sizeof mother);
                memset(mother_inner, 0, sizeof mother_inner);
                copy_orgot_genome(
                    mother, io->zoo[a] + 0x28, mother_inner,
                    inner_of_proto(io, io->zoo[a]));
                GenomeHistoryFn hist;
                hist.fn = daily_genome_history_cb;
                hist.ctx = io;
                genome_combine_animal(
                    &params, mother, mother_inner, genes,
                    proto + 0x28, inner_of_proto(io, proto),
                    proto, &hist, io->rng);
            }
        }
    }
    randomize_tail(io, proto, true, index, is_new);
}

// ---- Scramble extinct species -------------------------------------

void scramble_extinct_species(DailyWorldIO *io, int16_t arg) {
    (void)arg;  // never read by the original
    if (!io) return;
    SimState *s = io->state;
    // Save selected species name (16-byte buffer in original).
    char saved_name[16] = {0};
    int16_t saved_selected = s->gSelectedOrgot;
    int16_t saved_kind = s->gMeatLeafSelect;
    bool have_saved = saved_selected != -1;
    if (have_saved && saved_selected >= 0 && saved_selected < 32) {
        uint8_t *proto = saved_kind == 1
                             ? io->zoo[saved_selected]
                             : io->leaf[saved_selected];
        if (proto) {
            memcpy(saved_name, proto + 0xc, 15);
            saved_name[15] = 0;
        }
    }
    if ((s->gYear & 0xf) == 0xf)
        daily_adjust_all_species_proto(io);
    int32_t limit = s->gMarchingMutantNum;
    if (limit > 0x20) limit = 0x20;
    if (limit < 0) limit = 0;
    const bool can_randomize = io->initialize_species.fn != NULL;
    if (can_randomize && s->gDoPlantMutants != 0) {
        for (int i = 0; i < limit; ++i) {
            if (s->gLastError != 0) break;
            uint8_t *proto = io->leaf[i];
            if (!proto)
                randomize_plant_species(io, (int16_t)i, true);
            else if (proto_dword(proto, 4) ==
                     proto_dword(proto, 8))
                randomize_plant_species(io, (int16_t)i, false);
            history(io, (uint8_t)i, 1, 0x45);
        }
    }
    if (can_randomize && s->gDoAnimalMutants != 0) {
        for (int i = 0; i < limit; ++i) {
            if (s->gLastError != 0) break;
            uint8_t *proto = io->zoo[i];
            if (!proto)
                randomize_animal_species(io, (int16_t)i, true);
            else if (proto_dword(proto, 4) == 0)
                randomize_animal_species(io, (int16_t)i, false);
            history(io, (uint8_t)i, 0, 0x45);
        }
    }
    if (can_randomize) {
        // Populate extinct slots; counts from _gDefs words
        // 42..45 (plant) / 46..49 (animal) by gWorldSize.
        static const int8_t kSizeIndex[17] = {
            0, 1, -1, -1, 2, -1, -1, -1, -1,
            -1, -1, -1, -1, -1, -1, -1, 3,
        };
        for (int i = 0; i < limit; ++i) {
            if (s->gLastError != 0) break;
            for (int kind = 0; kind < 2; ++kind) {
                bool is_animal = kind == 1;
                if (is_animal ? s->gDoAnimalMutants == 0
                              : s->gDoPlantMutants == 0)
                    continue;
                uint8_t *proto =
                    is_animal ? io->zoo[i] : io->leaf[i];
                if (!proto || proto_dword(proto, 4) != 0) continue;
                if (s->gWorldSize >= 0 && s->gWorldSize <= 0x10 &&
                    kSizeIndex[s->gWorldSize] >= 0)
                    s->gPopulatePlaceNumber = s->gDefsWords
                        [(is_animal ? 46 : 42) +
                         kSizeIndex[s->gWorldSize]];
                s->gPopulateGrouping =
                    (qr_byte(io) & 1) == 0 ? 10 : 9;
                s->gPopulatePlacement =
                    is_animal
                        ? ((proto[0x4c] & 0xf) == 4 ? 0x13 : 0x12)
                        : ((proto[0x4a] & 0x30) == 0 ? 0x13
                                                     : 0x12);
                s->gSelectedOrgot = proto[1000];
                s->gTotalNumPopulated = 0;
                s->gTotalNumRequested = s->gPopulatePlaceNumber;
                populate(io, s->gPopulatePlaceNumber, is_animal,
                         (int16_t)proto[1000]);
            }
        }
    }
    // Restore selection only when the name still matches.
    bool restored = false;
    if (have_saved && saved_selected >= 0 && saved_selected < 32) {
        uint8_t *proto = saved_kind == 1
                             ? io->zoo[saved_selected]
                             : io->leaf[saved_selected];
        if (proto && strncmp(saved_name, (const char *)proto + 0xc,
                             15) == 0) {
            s->gMeatLeafSelect = saved_kind;
            s->gSelectedOrgot = saved_selected;
            restored = true;
        }
    }
    if (!restored) s->gSelectedOrgot = -1;
    s->gRedrawDashboard = 1;
    s->gDrawAllMapCells = 1;
    s->gDrawAllEditTiles = 1;
}

/* ---- Session 11: default owner hooks --------------------------
 * See daily.h.  Static-verified only. */

void daily_owner_species_icon(DailyWorldIO *io, bool is_animal,
                              int16_t index, uint8_t *proto) {
    if (!io || !proto || !io->tile_bank) return;
    genome_install_library_icon(io->tile_bank,
                                io->tile_bank_tiles, is_animal,
                                index, proto);
}

typedef struct FreeSpeciesCtx {
    DailyWorldIO *io;
    bool is_animal;
    int16_t index;
    int32_t killed;
} FreeSpeciesCtx;
static void free_species_member_cb(void *ctx, uint8_t *member) {
    FreeSpeciesCtx *c = (FreeSpeciesCtx *)ctx;
    DailyWorldIO *io = c->io;
    if (!member || !(member[8] & 1)) return;
    int32_t cell = io->member_cell.fn
                       ? io->member_cell.fn(io->member_cell.ctx,
                                            member)
                       : -1;
    if (io->kill_orgot.fn && cell >= 0) {
        io->kill_orgot.fn(io->kill_orgot.ctx, c->is_animal,
                          c->index, cell);
        c->killed++;
    }
}

int32_t daily_owner_free_one_species(DailyWorldIO *io,
                                     bool is_animal,
                                     int16_t index,
                                     uint8_t *proto) {
    if (!io || !proto) return 0;
    /* _FreeOneSpecies: null proto or population dword zero
     * is a no-op returning 0. */
    if (proto_dword(proto, 4) == 0) return 0;
    FreeSpeciesCtx c = {io, is_animal, index, 0};
    for_each_species_member(io, is_animal, index,
                            free_species_member_cb, &c);
    put_proto_word(proto, 0x1e, 0);
    put_proto_word(proto, 0x1c, 0);
    put_proto_word(proto, 10, 0);
    put_proto_word(proto, 8, 0);
    if (io->service_song.fn)
        io->service_song.fn(io->service_song.ctx);
    if (!is_animal && io->plant_cell && io->num_cells > 0) {
        /* Plant scan: clear cells of this species (the
         * original also clears the plant-ptr array, which
         * the owner model rebuilds from member cells). */
        for (int32_t cell = 0; cell < io->num_cells; ++cell)
            if ((io->plant_cell[cell] & 0x1f) == index)
                io->plant_cell[cell] = 0;
    }
    if (io->census_registry)
        census_buffer_free_one(io->census_registry, is_animal,
                               index);
    return c.killed;
}

uint8_t *daily_owner_initialize_species(DailyWorldIO *io,
                                        bool is_animal,
                                        int16_t index,
                                        const char *name) {
    if (!io || index < 0 || index >= 32) return NULL;
    int kind = is_animal ? 0 : 1;
    uint8_t **slot = is_animal ? &io->zoo[index] : &io->leaf[index];
    uint8_t *proto = *slot;
    uint8_t *inner = NULL;
    if (proto) {
        /* Reuse: _FreeOneSpecies + _FreeUpDynamicStats +
         * _FreeOrgotAnimalStorage + _CollectGarbage +
         * _QClearMem(proto, 0x3f4).  Member storage itself
         * is the owner's model (kill_orgot path above). */
        daily_owner_free_one_species(io, is_animal, index, proto);
        if (io->census_registry)
            census_buffer_free_one(io->census_registry, is_animal,
                                   index);
        memset(proto, 0, 0x3f4);
        inner = io->owned_inner[kind][index]
                    ? io->owned_inner[kind][index]
                    : inner_of_proto(io, proto);
        if (!inner) {
            inner = (uint8_t *)sl_calloc(1, 58);
            io->owned_inner[kind][index] = inner;
        } else {
            memset(inner, 0, 58);
        }
    } else {
        proto = (uint8_t *)sl_calloc(1, 1012);
        inner = (uint8_t *)sl_calloc(1, 58);
        io->owned_proto[kind][index] = proto;
        io->owned_inner[kind][index] = inner;
        *slot = proto;
    }
    io->default_owner_storage = true;
    initialize_species_core(io, proto, inner, is_animal, index,
                            name);
    return proto;
}

void daily_free_owned_species_storage(DailyWorldIO *io) {
    if (!io) return;
    for (int kind = 0; kind < 2; ++kind) {
        for (int i = 0; i < 32; ++i) {
            if (io->owned_proto[kind][i]) {
                uint8_t **slot =
                    kind == 0 ? &io->zoo[i] : &io->leaf[i];
                if (*slot == io->owned_proto[kind][i])
                    *slot = NULL;
                free(io->owned_proto[kind][i]);
                io->owned_proto[kind][i] = NULL;
            }
            free(io->owned_inner[kind][i]);
            io->owned_inner[kind][i] = NULL;
        }
    }
    io->default_owner_storage = false;
}

static int daily_dump_species_data_fallback(DailyWorldIO *io,
                                   uint8_t *proto,
                                   bool is_animal, bool daily,
                                   uint8_t index) {
    if (!io || !proto || !io->data_log_on || !io->data_log_file)
        return 0;
    /* No-tables fallback only (session 13): reconstructed
     * text, labelled in the output, but the correct 24-bit
     * gates DATA 0x800 / YEAR 0x1000.  Options 0 is the
     * legacy unmodelled sentinel (all pass). */
    uint32_t gate = daily ? (uint32_t)DUMP_OPT_DATA
                          : (uint32_t)DUMP_OPT_YEAR;
    if (io->data_log_options != 0 &&
        !(io->data_log_options & gate))
        return 0;
    /* Field order from _gDumpSpeciesData sprintf args:
     * population, seed count, snapshot, biomass, selected
     * biomass, then census bytes (health, ratios, sex, age)
     * and weight dword.  Format text is reconstructed: the
     * original strings live in the loaded _gData arena. */
    const size_t snap_off = daily ? 0x2b4 : 0x188;
    const size_t base = daily ? 0x1c : 0;
    uint8_t bytes[7];
    static const size_t kFields[7] = {0x154, 0x158, 0x15c, 0x160,
                                      0x150, 0x148, 0x14c};
    for (int i = 0; i < 7; ++i) {
        uint8_t *buf = NULL;
        if (io->census_buffer.fn)
            buf = io->census_buffer.fn(io->census_buffer.ctx,
                                       proto,
                                       kFields[i] + base);
        bytes[i] = buf ? buf[index] : 0;
    }
    uint32_t weight = 0;
    if (io->census_buffer.fn) {
        uint8_t *buf = io->census_buffer.fn(
            io->census_buffer.ctx, proto, daily ? 0x184 : 0x180);
        if (buf)
            memcpy(&weight, buf + (size_t)index * 4, 4);
    }
    char name[32];
    memcpy(name, proto + 0xc, 31);
    name[31] = 0;
    if (fprintf(io->data_log_file,
            "# simlife species dump (reconstructed format)\n"
            "%s %s %s index=%u generation=%u year=%ld day=%ld "
            "pop=%ld seeds=%ld snapshot=%u biomass=%u "
            "selected=%u health=%u ratio0=%u ratio1=%u "
            "ratio2=%u sex=%u age=%u ratio3=%u weight=%lu\n",
            daily ? "daily" : "yearly",
            is_animal ? "animal" : "plant", name,
            (unsigned)proto[1000],
            (unsigned)proto_word(proto, 0x3e4),
            (long)(io->state ? io->state->gYear : io->dump_year),
            (long)(io->state ? io->state->gDay : io->dump_day),
            (long)proto_dword(proto, 4),
            (long)proto_dword(proto, 8),
            (unsigned)proto_word(proto,
                                 snap_off + (size_t)index * 2),
            (unsigned)proto_word(
                proto, (daily ? 0x318 : 0x1ec) +
                           (size_t)index * 2),
            (unsigned)proto_word(
                proto, (daily ? 0x37c : 0x250) +
                           (size_t)index * 2),
            bytes[0], bytes[1], bytes[2], bytes[3], bytes[4],
            bytes[5], bytes[6], (unsigned long)weight) < 0 ||
        fflush(io->data_log_file) != 0) {
        /* Item 7: fflush on the unbuffered log stream returns
         * success even when the write itself failed; the
         * fprintf result must be checked too. */
        io->data_log_on = false;
        return -1;
    }
    return 1;
}


int daily_data_log_species_data(DailyWorldIO *io,
                                uint8_t *proto, bool is_animal,
                                bool daily, uint8_t index) {
    if (!io || !proto || !io->data_log_on ||
        !io->data_log_file)
        return 0;
    if (!io->dump_tables)
        return daily_dump_species_data_fallback(
            io, proto, is_animal, daily, index);
    /* Recovered format: _gDumpSpeciesData 7:0x7f96 modes
     * 0/1, gates DATA 0x800 / YEAR 0x1000, fields from the
     * proto word arrays + census buffers in printed order
     * (health, ratio0..2, sex, age, ratio3, weight). */
    static const size_t kFields[7] = {0x154, 0x158, 0x15c,
                                      0x160, 0x150, 0x148,
                                      0x14c};
    const size_t base = daily ? 0x1c : 0;
    const uint8_t *byte_buffers[7] = {0};
    const uint8_t *weight_buffer = NULL;
    if (io->census_buffer.fn) {
        for (int i = 0; i < 7; ++i)
            byte_buffers[i] = io->census_buffer.fn(
                io->census_buffer.ctx, proto,
                kFields[i] + base);
        weight_buffer = io->census_buffer.fn(
            io->census_buffer.ctx, proto,
            daily ? 0x184 : 0x180);
    }
    DumpSpeciesFields fields;
    dump_species_fields_from_proto(proto, daily, index,
                                   byte_buffers,
                                   weight_buffer, &fields);
    DumpLog log = daily_dump_log(io);
    return daily_dump_finish(
        io, dump_species_data(
                &log, proto,
                is_animal ? DUMP_KIND_ANIMAL : DUMP_KIND_PLANT,
                daily ? 0 : 1, &fields));
}
void daily_owner_dump_species_data(DailyWorldIO *io,
                                   uint8_t *proto,
                                   bool is_animal, bool daily,
                                   uint8_t index) {
    (void)daily_data_log_species_data(io, proto, is_animal,
                                      daily, index);
}

/* Hook adapters (ctx = DailyWorldIO). */
static uint8_t *owner_initialize_cb(void *ctx, bool is_animal,
                                    int16_t index,
                                    const char *name) {
    return daily_owner_initialize_species((DailyWorldIO *)ctx,
                                          is_animal, index, name);
}
static void owner_free_cb(void *ctx, bool is_animal,
                          int16_t index, uint8_t *proto) {
    daily_owner_free_one_species((DailyWorldIO *)ctx, is_animal,
                                 index, proto);
}
static void owner_dump_cb(void *ctx, uint8_t *proto,
                          bool is_animal, bool daily,
                          uint8_t index) {
    daily_owner_dump_species_data((DailyWorldIO *)ctx, proto,
                                  is_animal, daily, index);
}
static void owner_mutate_cb(void *ctx, bool is_animal,
                            uint8_t *genes, uint8_t radiation) {
    DailyWorldIO *io = (DailyWorldIO *)ctx;
    GenomeParams params;
    daily_genome_params(io, &params);
    if (is_animal)
        genome_mutate_animal(&params, genes, radiation, io->rng);
    else
        genome_mutate_plant(&params, genes, radiation, io->rng);
}
static void owner_combine_cb(void *ctx, bool is_animal,
                             uint8_t *parent_a, uint8_t *parent_b,
                             uint8_t *dst, uint8_t *dst_inner) {
    DailyWorldIO *io = (DailyWorldIO *)ctx;
    GenomeParams params;
    daily_genome_params(io, &params);
    if (!is_animal) {
        /* Hook signature carries no species proto; threshold
         * byte is unavailable, so default-GA threshold is 0.
         * Randomize's internal default passes the new proto
         * and is the faithful path. */
        genome_combine_plant(&params, parent_a, parent_b, NULL,
                             dst, io->rng);
        return;
    }
    uint8_t mother[0x26];
    uint8_t mother_inner[58];
    memset(mother, 0, sizeof mother);
    memset(mother_inner, 0, sizeof mother_inner);
    copy_orgot_genome(mother, parent_a + 0x28, mother_inner,
                      inner_of_proto(io, parent_a));
    GenomeHistoryFn hist;
    hist.fn = daily_genome_history_cb;
    hist.ctx = io;
    genome_combine_animal(&params, mother, mother_inner,
                          parent_b, dst + 0x28, dst_inner, dst,
                          &hist, io->rng);
}
static void owner_icon_cb(void *ctx, bool is_animal,
                          int16_t index, uint8_t *proto) {
    daily_owner_species_icon((DailyWorldIO *)ctx, is_animal,
                             index, proto);
}
/* Presentation defaults: record, no simulation effect.
 * disaster_over also records history, matching the null-hook
 * path (the original _DisasterOver records the event). */
static void pres_dialog_cb(void *ctx, int16_t code) {
    DailyWorldIO *io = (DailyWorldIO *)ctx;
    io->presentation.dialog_queue[io->presentation.disaster_dialogs & 15] = code;
    io->presentation.disaster_dialogs++;
    io->presentation.last_disaster_dialog = code;
}
static void pres_disaster_over_cb(void *ctx, int16_t news,
                                  int16_t event) {
    DailyWorldIO *io = (DailyWorldIO *)ctx;
    io->presentation.news_queue[io->presentation.disaster_over_news & 15] = news;
    io->presentation.news_event_queue[io->presentation.disaster_over_news & 15] = event;
    io->presentation.disaster_over_news++;
    io->presentation.last_news_index = news;
    io->presentation.last_news_event = event;
    history(io, 0xff, 0xff, event);
}
static void pres_begin_song_cb(void *ctx, int16_t code) {
    DailyWorldIO *io = (DailyWorldIO *)ctx;
    io->presentation.song_queue[io->presentation.songs_begun & 15] = code;
    io->presentation.songs_begun++;
    io->presentation.last_song = code;
}
static void pres_play_sound_cb(void *ctx, int16_t code) {
    DailyWorldIO *io = (DailyWorldIO *)ctx;
    io->presentation.sound_queue[io->presentation.sounds_played & 15] = code;
    io->presentation.sounds_played++;
    io->presentation.last_sound = code;
}
static void pres_service_song_cb(void *ctx) {
    DailyWorldIO *io = (DailyWorldIO *)ctx;
    io->presentation.service_songs++;
}
static bool pres_census_open_cb(void *ctx, int16_t window_id) {
    DailyWorldIO *io = (DailyWorldIO *)ctx;
    (void)window_id;
    return io->presentation.census_windows_open;
}
static void pres_census_update_cb(void *ctx, int16_t window_id) {
    DailyWorldIO *io = (DailyWorldIO *)ctx;
    io->presentation.census_queue[io->presentation.census_window_updates & 15] = window_id;
    io->presentation.census_window_updates++;
    io->presentation.last_census_window = window_id;
}

/* Session 12: presentation defaults alone, for owners (World)
 * that supply their own initialize/free/icon hooks and leave
 * mutate/combine/dump null so the faithful internal defaults
 * run (the combine hook signature carries no species proto, so
 * its plant threshold byte is unavailable -- see
 * owner_combine_cb).  Fills only null hooks; returns count. */
int daily_install_default_presentation_hooks(DailyWorldIO *io) {
    if (!io) return 0;
    int installed = 0;
#define INSTALL(field, cb_)                                       \
    do {                                                         \
        if (!io->field.fn) {                                     \
            io->field.fn = cb_;                                   \
            io->field.ctx = io;                                  \
            installed++;                                         \
        }                                                        \
    } while (0)
    INSTALL(show_disaster_dialog, pres_dialog_cb);
    INSTALL(disaster_over, pres_disaster_over_cb);
    INSTALL(begin_song, pres_begin_song_cb);
    INSTALL(play_sound, pres_play_sound_cb);
    INSTALL(service_song, pres_service_song_cb);
    INSTALL(census_window_open, pres_census_open_cb);
    INSTALL(census_update_window, pres_census_update_cb);
#undef INSTALL
    return installed;
}

int daily_install_default_owner_hooks(DailyWorldIO *io) {
    if (!io) return 0;
    int installed = 0;
#define INSTALL(field, cb_)                                       \
    do {                                                         \
        if (!io->field.fn) {                                     \
            io->field.fn = cb_;                                   \
            io->field.ctx = io;                                  \
            installed++;                                         \
        }                                                        \
    } while (0)
    INSTALL(initialize_species, owner_initialize_cb);
    INSTALL(free_one_species, owner_free_cb);
    INSTALL(dump_species_data, owner_dump_cb);
    INSTALL(mutate_genome, owner_mutate_cb);
    INSTALL(combine_genomes, owner_combine_cb);
    INSTALL(species_icon, owner_icon_cb);
#undef INSTALL
    installed += daily_install_default_presentation_hooks(io);
    return installed;
}

static void daily_kill_animal_cb(void *ctx, int16_t sp, int32_t cell,
                                 int32_t x, int32_t y) {
    DailyWorldIO *io = (DailyWorldIO *)ctx;
    (void)x;
    (void)y;
    if (io->kill_orgot.fn)
        io->kill_orgot.fn(io->kill_orgot.ctx, true, sp, cell);
}
static void daily_kill_plant_cb(void *ctx, int16_t sp, int32_t cell,
                                bool stage_nonzero) {
    DailyWorldIO *io = (DailyWorldIO *)ctx;
    (void)stage_nonzero;
    if (io->kill_orgot.fn)
        io->kill_orgot.fn(io->kill_orgot.ctx, false, sp, cell);
}
static void daily_reaper_cb(void *ctx) {
    DailyWorldIO *io = (DailyWorldIO *)ctx;
    ReaperIO rio;
    ReaperIO_init(&rio);
    rio.animal_cell = io->animal_cell;
    rio.plant_cell = io->plant_cell;
    rio.num_cells = io->num_cells;
    rio.cols_exp = 0;
    while ((1 << (rio.cols_exp + 1)) <= io->cols) ++rio.cols_exp;
    rio.animal_population = io->state->gAnimalPopulation;
    rio.max_num_animals = io->state->gMaxNumAnimals;
    rio.plant_population = io->state->gPlantPopulation;
    rio.max_num_plants = io->state->gMaxNumPlants;
    rio.kill_animal.fn = daily_kill_animal_cb;
    rio.kill_animal.ctx = io;
    rio.kill_plant.fn = daily_kill_plant_cb;
    rio.kill_plant.ctx = io;
    rio.service_song.fn = io->service_song.fn;
    rio.service_song.ctx = io->service_song.ctx;
    reaper(&rio, io->rng);
}
static void daily_do_drought_cb(void *ctx) { do_drought((DailyWorldIO *)ctx); }
static void daily_end_drought_cb(void *ctx) {
    end_drought((DailyWorldIO *)ctx);
}
static void daily_do_flood_cb(void *ctx) { do_flood((DailyWorldIO *)ctx); }
static void daily_end_flood_cb(void *ctx) { end_flood((DailyWorldIO *)ctx); }
static void daily_end_the_plague_cb(void *ctx) {
    end_the_plague((DailyWorldIO *)ctx);
}
static void daily_end_the_std_cb(void *ctx) {
    end_the_std((DailyWorldIO *)ctx);
}
static void daily_adjust_cb(void *ctx) {
    daily_adjust_all_species_proto((DailyWorldIO *)ctx);
}
static void daily_scramble_cb(void *ctx, int16_t arg) {
    scramble_extinct_species((DailyWorldIO *)ctx, arg);
}
static void daily_update_census_cb(void *ctx) {
    CensusHooks empty;
    CensusHooks_init(&empty);
    update_census_bodies((DailyWorldIO *)ctx, &empty);
}
static void daily_end_auto_disasters_cb(void *ctx) {
    end_auto_disasters((DailyWorldIO *)ctx);
}
static void daily_generate_disaster_cb(void *ctx) {
    generate_disaster((DailyWorldIO *)ctx);
}
static void daily_soil_sim_cb(void *ctx) { soil_sim((DailyWorldIO *)ctx); }
static void daily_climate_sim_cb(void *ctx) {
    climate_sim((DailyWorldIO *)ctx);
}

DailyHooks make_daily_hooks(DailyWorldIO *io) {
    DailyHooks hooks;
    DailyHooks_init(&hooks);
    hooks.reaper.fn = daily_reaper_cb;
    hooks.reaper.ctx = io;
    hooks.do_drought.fn = daily_do_drought_cb;
    hooks.do_drought.ctx = io;
    hooks.end_drought.fn = daily_end_drought_cb;
    hooks.end_drought.ctx = io;
    hooks.do_flood.fn = daily_do_flood_cb;
    hooks.do_flood.ctx = io;
    hooks.end_flood.fn = daily_end_flood_cb;
    hooks.end_flood.ctx = io;
    hooks.end_the_plague.fn = daily_end_the_plague_cb;
    hooks.end_the_plague.ctx = io;
    hooks.end_the_std.fn = daily_end_the_std_cb;
    hooks.end_the_std.ctx = io;
    hooks.adjust_all_species_proto.fn = daily_adjust_cb;
    hooks.adjust_all_species_proto.ctx = io;
    hooks.scramble_extinct_species.fn = daily_scramble_cb;
    hooks.scramble_extinct_species.ctx = io;
    hooks.update_census_and_eval.fn = daily_update_census_cb;
    hooks.update_census_and_eval.ctx = io;
    hooks.end_auto_disasters.fn = daily_end_auto_disasters_cb;
    hooks.end_auto_disasters.ctx = io;
    hooks.generate_disaster.fn = daily_generate_disaster_cb;
    hooks.generate_disaster.ctx = io;
    hooks.soil_sim.fn = daily_soil_sim_cb;
    hooks.soil_sim.ctx = io;
    hooks.climate_sim.fn = daily_climate_sim_cb;
    hooks.climate_sim.ctx = io;
    return hooks;
}
