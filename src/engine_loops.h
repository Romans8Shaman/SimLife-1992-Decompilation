#ifndef SIMLIFE_ENGINE_LOOPS_H
#define SIMLIFE_ENGINE_LOOPS_H

// Engine animal/plant loop lifting (session 4 slice).
//
// Original code written from understanding of the binary; every
// function cites its segment:offset and symbol.  Records are raw
// byte buffers viewed at the original offsets through endian-safe
// little-endian accessors (the in-memory records are little-endian;
// only the files are big-endian -- see notes/record_layouts.md).
// Unlifted callees are callbacks (EngineLoopHooks), following the
// AnimalGrowthIO pattern in engine.h.  Pseudocode-only bodies
// (_PlantMetabolism, _ComputeTickEnergy) and the full survey are in
// notes/engine_loops.md.  No copyrighted assets or code text here.


#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "c_util.h"
#include "engine.h"    // permute/climate/trail/krill/make_animal_larger
#include "rng.h"
#include "sim_one.h"   // gene-value accessors, get_animal_age_params
#include "sim_two.h"   // MemberListNode, SpeciesArray


// --- Record views ----------------------------------------------------
// Member (orgot) record, stride 0x26 in member blocks.  Offsets
// verified across engine_phases.md, record_layouts.md and the lifts
// below.  +0x00 far pointer to the inner (genome) record for
// animals; modelled by passing the resolved inner pointer separately.
typedef struct MemberView {
    uint8_t *p;
} MemberView;
static inline void MemberView_init(MemberView *self) {
    memset(self, 0, sizeof *self);
}
static inline uint8_t *MemberView_byte_at(const MemberView *self, size_t off) {
    return &self->p[off];
}
static inline uint16_t MemberView_word_at(const MemberView *self, size_t off) {
    return (uint16_t)(self->p[off] | (self->p[off + 1] << 8));
}
static inline void MemberView_set_word(const MemberView *self, size_t off,
                                       uint16_t v) {
    self->p[off] = (uint8_t)(v);
    self->p[off + 1] = (uint8_t)(v >> 8);
}
static inline uint8_t *MemberView_alive_stage(const MemberView *self) {
    return &self->p[0x08];  /* bit0 alive, bits1 STD, bits2-3 stage
                               (0 young,4 adult,8 old,0xc), bit5 seed */
}
static inline uint8_t *MemberView_radiation(const MemberView *self) {
    return &self->p[0x09];  /* stops at 0xff */
}
static inline uint16_t MemberView_health(const MemberView *self) {
    return MemberView_word_at(self, 0x0a);
}
static inline void MemberView_set_health(const MemberView *self, uint16_t v) {
    MemberView_set_word(self, 0x0a, v);
}
static inline uint16_t MemberView_weight(const MemberView *self) {
    return MemberView_word_at(self, 0x0e);
}
static inline void MemberView_set_weight(const MemberView *self, uint16_t v) {
    MemberView_set_word(self, 0x0e, v);
}
static inline uint16_t MemberView_size(const MemberView *self) {
    return MemberView_word_at(self, 0x14);  /* +0x15 high byte */
}
static inline uint16_t MemberView_age(const MemberView *self) {
    return MemberView_word_at(self, 0x16);  /* word only */
}
static inline void MemberView_set_age(const MemberView *self, uint16_t v) {
    MemberView_set_word(self, 0x16, v);
}
/* Inner (genome) record, 58 B animal allocation (record_layouts.md). */
typedef struct InnerView {
    uint8_t *p;
} InnerView;
static inline void InnerView_init(InnerView *self) {
    memset(self, 0, sizeof *self);
}
static inline uint16_t InnerView_word_at(const InnerView *self, size_t off) {
    return (uint16_t)(self->p[off] | (self->p[off + 1] << 8));
}
static inline void InnerView_set_word(const InnerView *self, size_t off,
                                      uint16_t v) {
    self->p[off] = (uint8_t)(v);
    self->p[off + 1] = (uint8_t)(v >> 8);
}
static inline uint16_t InnerView_x(const InnerView *self) {
    return InnerView_word_at(self, 0x00);
}
static inline uint8_t InnerView_y(const InnerView *self) {
    return self->p[0x02];
}
static inline uint8_t *InnerView_growth(const InnerView *self) {
    return &self->p[0x03];  /* cleared daily */
}
static inline uint16_t InnerView_gestation(const InnerView *self) {
    return InnerView_word_at(self, 0x04);
}
static inline void InnerView_set_gestation(const InnerView *self, uint16_t v) {
    InnerView_set_word(self, 0x04, v);
}
static inline uint8_t InnerView_gender(const InnerView *self) {
    return self->p[0x28] & 3;  /* 1 F, 2 M?, 3 both */
}
// Species (proto) record, 1012 B.  Only the loop-touched fields.
static inline uint32_t species_population(const uint8_t* sp) {
    // +0x04 i32 live population (record_layouts.md).
    return (uint32_t)(sp[4]) |
           ((uint32_t)(sp[5]) << 8) |
           ((uint32_t)(sp[6]) << 16) |
           ((uint32_t)(sp[7]) << 24);
}

// A cell layer (rows*cols bytes).  Out-of-span reads return 0 and
// writes are dropped; the original reads/writes heap memory, so
// callers must keep indices in range for 1:1 behaviour (deviation
// flagged wherever it can matter).
typedef struct CellLayerView {
    uint8_t *p;
    size_t n;
} CellLayerView;
static inline void CellLayerView_init(CellLayerView *self) {
    memset(self, 0, sizeof *self);
}
static inline uint8_t CellLayerView_get(const CellLayerView *self, int64_t i) {
    return (i < 0 || (uint64_t)(i) >= self->n)
               ? 0
               : self->p[(size_t)(i)];
}
static inline void CellLayerView_set(const CellLayerView *self, int64_t i,
                                     uint8_t v) {
    if (i >= 0 && (uint64_t)(i) < self->n)
        self->p[(size_t)(i)] = v;
}
static inline void CellLayerView_or_bits(const CellLayerView *self, int64_t i,
                                         uint8_t v) {
    CellLayerView_set(self, i, (uint8_t)(CellLayerView_get(self, i) | v));
}
static inline void CellLayerView_and_bits(const CellLayerView *self, int64_t i,
                                          uint8_t v) {
    CellLayerView_set(self, i, (uint8_t)(CellLayerView_get(self, i) & v));
}
typedef struct CellLayers {
    CellLayerView pres;        // _gPresPtr 14:0xa8c0 (presence/altitude)
    CellLayerView cell_lo;     // _cellLo 14:0xacb6
    CellLayerView plant_cell;  // _gPlantCell 14:0xdc12
    CellLayerView animal_cell; // _gAnimalCell 14:0xaf5a
    CellLayerView trail;       // _gTrailCell 14:0xd628 (lock caller-side)
} CellLayers;
static inline void CellLayers_init(CellLayers *self) {
    memset(self, 0, sizeof *self);
    CellLayerView_init(&self->pres);
    CellLayerView_init(&self->cell_lo);
    CellLayerView_init(&self->plant_cell);
    CellLayerView_init(&self->animal_cell);
    CellLayerView_init(&self->trail);
}

// Segment-14 globals touched by the lifted loop code.  Byte globals
// keep byte width: several comparisons in the original are byte
// compares against sign-extended-looking constants.
typedef struct EngineLoopState {
    int32_t time_of_day;      // 14:0xa924 _gTimeOfDay
    int32_t day;              // 14:0xa948 _gDay
    int16_t day_of_season;    // 14:0xd322 _gDayOfSeason
    int16_t the_season;       // 14:0xdbbe _gTheSeason (0/40/80/c0)
    int32_t num_cells;        // 14:0xacba _gNumCells
    uint16_t ticks_per_day;   // 14:0xace8 _gTicksPerDay (word)
    int32_t cols;             // 14:0xd900 _gCols
    int32_t cols_m1;          // 14:0xb4c2 _gColsM1
    int32_t cols_p1;          // 14:0xb960 _gColsP1
    int32_t rows_m1;          // 14:0xdca8 _gRowsM1
    uint8_t cols_exp;         // 14:0xb35c _gColsExp (byte)
    uint8_t life_span_exp;    // 14:0xdb76 _gLifeSpanExp (byte)
    uint8_t days_per_year_exp;// 14:0xd8ea _gDaysPerYearExp (byte)
    uint8_t ticks_per_day_exp;// 14:0xdcb2 _gTicksPerDayExp (byte)
    int16_t shifted_temp;     // 14:0xb48c _gShiftedTempFactor
    int16_t shifted_rain;     // 14:0xad02 _gShiftedRainFactor
    int16_t year_temp;        // 14:0xa942 _gYearTempFactor
    int16_t year_rain;        // 14:0xdc6a _gYearRainFactor
    uint16_t sun_krill_odds;  // 14:0xace6 _gSunKrillOdds
    uint8_t trail_redraw;     // 14:0xacc6 _gTrailRedraw (byte)
    int16_t music_on;         // 14:0xb4f6 _gMusicOn
    int16_t erosion_factor;   // 14:0xd484 _gErosionFactor
    int16_t last_birth_err;   // 14:0xb4c0 _lastBirthErr
    // Per-tick scratch (written by drivers/helpers, read by hooks):
    uint8_t sim_tick_cell_temp;  // 14:0xa958
    uint8_t sim_tick_cell_moist; // 14:0xaa86
    uint8_t sim_tick_plant_stage;// 14:0xd2bf (0/20/40/60)
    uint8_t sim_tick_animal_stage;// 14:0xb534 (0/4/8/c)
    uint8_t sim_tick_gender;     // 14:0xdc9e
    uint8_t sim_tick_my_trail_type; // 14:0xd2be (0 or 0x40)
    int16_t sim_tick_alive;      // 14:0xd2f6 _gSimTickAlive
    int16_t sim_tick_make_move;  // 14:0xaf20
    uint8_t sim_tick_move_gene_bits; // 14:0xb4f4 (byte)
    uint8_t* sim_tick_animal_ptr; // 14:0xa950 (inner)
    int32_t sim_daily_max_age;     // 14:0xaa8c
    int32_t sim_daily_fertile_age; // 14:0xace2
    int32_t sim_daily_old_age;     // 14:0xa928
    int32_t bg_rad_long_val;       // 14:0xd8f4 _gBgRadLongVal
    int32_t bg_plant_rad_long_val; // 14:0xb98a
    int16_t hilite_immediate_status; // 14:0xa8aa (byte used)
    uint8_t* hilite_orgot;     // 14:0xa8ce
    int16_t gdata_790;  // 14:0xbdda _gData+790 (unnamed word;
                                 // gates _gDumpOrgotSexData)
    // _ComputeTickHealth inputs:
    int16_t toxin_health_cost;    // 14:0xb618
    int16_t old_age_health_cost;  // 14:0xaa62 (also word cmp)
    int16_t crowding_health_cost; // 14:0xd2ee
    int16_t plague_health_cost;   // 14:0xd2f0
    int16_t plague_or_std;        // 14:0xb964
    int16_t std_in_progress;      // 14:0xb82c
    uint8_t direction_bit_table[8]; // 14:0xdb9e
    // Neighbourhood outputs (all bytes, direction bits 1,2,4,...,0x80
    // = NW,N,NE,E,SE,S,SW,W).  Also read by _ComputeTickHealth.
    uint8_t nabes_empty;       // 14:0xdb78
    uint8_t nabes_no_animal;   // 14:0xaf93
    uint8_t nabes_water;       // 14:0xba9e
    uint8_t nabes_edge;        // 14:0xb606
    uint8_t nabes_land;        // 14:0xb95e
    uint8_t nabes_food;        // 14:0xdb98
    uint8_t nabes_my_species;  // 14:0xaa7c
    uint8_t nabes_other_species; // 14:0xdbc2
    uint8_t nabes_other_trail; // 14:0xb484
    uint8_t nabes_my_trail;    // 14:0xd2f8
    uint8_t nabes_plant;       // 14:0xd8f0
    uint8_t nabes_seed;        // 14:0xd35a
    uint8_t nabes_rock;        // 14:0xa8ec
    uint8_t nabes_mutagen;     // 14:0xb46c
    uint8_t nabes_toxin;       // 14:0xdbec
    uint8_t nabes_same_alt;    // 14:0xdd8c
    uint8_t nabes_lower_alt;   // 14:0xaab2
    uint8_t nabes_higher_alt;  // 14:0xdc20
    uint8_t nabes_cliff_alt;   // 14:0xd31e
    uint8_t nabes_fire;        // 14:0xd33e
    uint8_t nabes_not_cliff_alt; // 14:0xbaa8 (= ~cliff)
    // Session 5 additions (plant metabolism / tick energy / kill):
    uint16_t plant_toxin_cost;  // 14:0xaf40 _gPlantToxinHealthCost
    uint8_t plant_food_factor;  // 14:0xb61e (byte)
    uint8_t plant_evap_factor;  // 14:0xd34c (byte)
    uint16_t sun_factor;        // 14:0xd8de _gSunFactor (word)
    uint16_t water_sun_factor;  // 14:0xdcac _gWaterSunFactor
    int32_t max_plant_health_gain;  // 14:0xd630
    uint16_t no_sprout_health_loss; // 14:0xd324 (word mask)
    int32_t plant_population;   // 14:0xdd88
    int32_t animal_population;  // 14:0xd30a
    int32_t world_population;   // 14:0xd90c
    int16_t show_extinction;    // 14:0xdb82
    int16_t selected_scenario;  // 14:0xba9c
    int16_t smitten;            // 14:0xacce _gSmitten
    // _ComputeTickEnergy scratch/globals:
    int16_t food_ok_not;     // 14:0xb362 _gSimTickFoodOKNot
    int16_t food_danger;     // 14:0xaa7a _gSimTickFoodDanger
    int16_t water_danger;    // 14:0xb420 _gSimTickWaterDanger
    int16_t water_ok_not;    // 14:0xdbc0 _gSimTickWaterOKNot
    int16_t health_ok_not;   // 14:0xdb80 _gSimTickHealthOKNot
    int16_t health_danger;   // 14:0xb32e _gSimTickHealthDanger
    int32_t available_nrg;   // 14:0xb620 _gSimTickAvailableNRG
    int32_t baseline;        // 14:0xdb7c _gSimTickBaseLine
    uint8_t healing_cost_exp;  // 14:0xb4e6 (byte)
    uint8_t growth_units_per_tick;  // 14:0xd8ee (byte used)
    uint16_t growth_units_no_inc;   // 14:0xb47a (word cmp)
    uint16_t drop_seed_tick_odds;   // 14:0xaaa2 (word)
    int16_t can_mate;        // 14:0xaf46 _gSimTickCanMate
    int16_t life_ops_tool;   // 14:0xacd6
    int16_t life_ops_tool_on;  // 14:0xb472
    int16_t drive_hilite_orgot;  // 14:0xdbe0 (byte used)
    int16_t option_key;      // 14:0xae08
    // Session 6 additions (action bodies):
    uint8_t animal_food_value_exp;  // 14:0xb408 (byte)
    uint8_t plant_food_value_exp;   // 14:0xdc92 (byte)
    uint8_t seeds_food_value_exp;   // 14:0xdbb0 (byte)
    uint8_t filter_food_value_exp;  // 14:0xd7ee (byte)
    uint8_t nectar_food_value_exp;  // 14:0xd8fc (byte)
    uint8_t fruit_food_value_exp;   // 14:0xd636 (byte)
    int32_t fly_cost;        // 14:0xd2a0 _gFlyCost
    int32_t walk_cost;       // 14:0xb95a _gWalkCost
    int32_t climb_cost;      // 14:0xb4f0 _gClimbCost
    int32_t swim_cost;       // 14:0xb614 _gSwimCost
    int32_t walk_up_cost;    // 14:0xdc18 _gWalkUpCost
    int32_t move_mode_nrg[6];  // 14:0xdbc8
    int32_t d_loss[8];  // 14:0xb50a _gDLoss
    int32_t a_loss[8];  // 14:0xb422 _gALoss
    int32_t krill_pred_stats[32];  // 14:0xb364
    int16_t tall_walls;      // 14:0xb4c8 _gTallWalls
    int16_t gestation_cost_exp;  // 14:0xaf44 (word, byte used)
    uint8_t growth_cost_exp;     // 14:0xd90a (byte)
    int16_t mutation_exp;    // 14:0xa92c _gMutationExp (word)
    int16_t replicate_sloppy;    // 14:0xb958
    int16_t replicate_error_offset;  // 14:0xb316
    int16_t auto_speciate_on;    // 14:0xaf1e
    int16_t use_alternate_ga;    // 14:0xb482
    int16_t num_cross_overs;     // 14:0xd764 (byte)
    int16_t num_plant_species;   // 14:0xbaaa
    int16_t num_animal_species;  // 14:0xba9a
    uint8_t meat_gene_order[32];  // 14:0xdc24
    uint8_t leaf_gene_order[9];   // 14:0xd330
    // Scratch set by compute_tick_energy / action lifts before hook
    // calls that need values the hook signatures do not carry:
    int16_t sim_tick_species_index;
    int16_t death_extra;     // _DeathInSpecies extra arg
    bool kill_make_bones;      // _KillOffOrgotWithCellStuff arg
    bool kill_sound;           // _KillOffOrgotWithCellStuff arg
    int16_t give_pollen_mode;  // _GiveOrgotSeedOrPollen mode
    // Backbone counters (not original globals; driver statistics).
    uint64_t stat_cells_visited;
    uint64_t stat_bone_calls;
    uint64_t stat_plant_calls;
    uint64_t stat_metabolism_calls;
    uint64_t stat_trail_cleared;
    uint64_t stat_krill_gate_draws;
    uint64_t stat_krill_steps;
    uint64_t stat_energy_calls;
    int16_t last_animal_start_species;
} EngineLoopState;
static inline void EngineLoopState_init(EngineLoopState *self) {
    memset(self, 0, sizeof *self);
    self->kill_make_bones = true;
    self->kill_sound = true;
    self->give_pollen_mode = 2;
    self->last_animal_start_species = -1;
}

/* _PlayResourceSound ids, exactly (session 13): the enum values
 * ARE the SFX ids, so an adapter can forward them unchanged.
 * kBirth _DoAnimalGestation 3:0x4218; kKill
 * _KillOffOrgotWithCellStuff 3:0x8e75 / _KillOff 9:0x1c48
 * (previously conflated into kPlagueSpread); kPlagueSpread
 * _ComputeTickHealth 2:0xb7e0. */
typedef enum LoopSound {
    LoopSound_kBirth = 10001,
    LoopSound_kKill = 10002,
    LoopSound_kPlagueSpread = 10006
} LoopSound;
typedef struct {
    void (*fn)(void *ctx, uint8_t* species, int16_t cause);
    void *ctx;
} EngineLoopHooksDeathInSpeciesFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* species, uint8_t* member, int32_t cell);
    void *ctx;
} EngineLoopHooksKillOffOrgotFn;
typedef struct {
    void (*fn)(void *ctx, int32_t col, int32_t row);
    void *ctx;
} EngineLoopHooksFrameDirtyFn;
typedef struct {
    void (*fn)(void *ctx, int32_t cell, uint8_t* plant, uint8_t* species, int32_t col, int32_t row, uint16_t season);
    void *ctx;
} EngineLoopHooksSproutPlantFn;
typedef struct {
    void (*fn)(void *ctx, int32_t cell, uint8_t* plant, int32_t col, int32_t row, uint8_t* species);
    void *ctx;
} EngineLoopHooksDropLeavesFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* member, uint8_t* inner, int32_t fertile_age);
    void *ctx;
} EngineLoopHooksComputeGestGrowEnergyFn;
typedef struct {
    int16_t (*fn)(void *ctx, uint8_t* member, int32_t cell, int32_t x, int32_t y, int16_t species_index);
    void *ctx;
} EngineLoopHooksTryBirthFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* member, uint8_t* inner, int32_t cell);
    void *ctx;
} EngineLoopHooksSetCommonStateFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* fathers_stuff);
    void *ctx;
} EngineLoopHooksForgetFathersFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* species, uint8_t* member);
    void *ctx;
} EngineLoopHooksDumpOrgotSexDataFn;
typedef struct {
    uint8_t* (*fn)(void *ctx, int16_t index);
    void *ctx;
} EngineLoopHooksGetAnimalSpeciesFn;
typedef struct {
    uint8_t* (*fn)(void *ctx, int32_t cell);
    void *ctx;
} EngineLoopHooksFindAnimalAtCellFn;
typedef struct {
    void (*fn)(void *ctx, LoopSound);
    void *ctx;
} EngineLoopHooksPlaySoundFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} EngineLoopHooksShowGeneralDialogFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} EngineLoopHooksServiceSongFn;
typedef struct {
    void (*fn)(void *ctx, int32_t cell, uint8_t* plant, uint8_t* species, int32_t col, int32_t row, int16_t species_index);
    void *ctx;
} EngineLoopHooksPlantMetabolismFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* member, uint8_t* species, int32_t cell, int16_t species_index, int32_t x, int32_t y);
    void *ctx;
} EngineLoopHooksTickEnergyFn;
typedef struct {
    uint8_t* (*fn)(void *ctx, uint8_t* member);
    void *ctx;
} EngineLoopHooksInnerOfFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* plant, uint8_t* species);
    void *ctx;
} EngineLoopHooksCheckPlantMutationFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t index, int16_t kind, int16_t code);
    void *ctx;
} EngineLoopHooksRecordHistoryFn;
/* _SZ_BeginSong by song INDEX + volume (session 13; previously
 * only the volume 0x3e/0x3f was passed and the song was lost).
 * DIE 8/0x3f _KillOffOrgot 3:0x8ce6; extinction ALLDIE 2/0x3f
 * (whole population zero) else DEATH 0/0x3e,
 * _KillOffOrgotWithCellStuff 3:0x905d (plant) / 3:0x90d5
 * (animal), scenario 5 excluded.  Install
 * SoundMain_begin_song_index_cb (sound_main.h) with
 * ctx = SoundMain*, or MainLoop_begin_song_index via a wrapper. */
typedef struct {
    void (*fn)(void *ctx, int16_t song_index, int16_t volume);
    void *ctx;
} EngineLoopHooksBeginSongFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* species);
    void *ctx;
} EngineLoopHooksMakeSpeciesConsistentFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} EngineLoopHooksPopVerificationFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* member);
    void *ctx;
} EngineLoopHooksForgetPollenFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* member);
    void *ctx;
} EngineLoopHooksForgetAnimalStuffFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} EngineLoopHooksUnhiliteOrgotFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} EngineLoopHooksShowDisasterDialogFn;
typedef struct {
    uint8_t* (*fn)(void *ctx, int16_t species_index, int32_t x, int32_t y, uint8_t* species);
    void *ctx;
} EngineLoopHooksDropASeedFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* seed, uint8_t* species, int32_t x, int32_t y, uint8_t* parent);
    void *ctx;
} EngineLoopHooksBringSeedToLifeFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* mate, uint8_t* plant, uint8_t* species);
    void *ctx;
} EngineLoopHooksTryPlantPollinationFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* member, uint8_t* plant);
    void *ctx;
} EngineLoopHooksGiveSeedOrPollenFn;
typedef struct {
    uint8_t* (*fn)(void *ctx, int32_t x, int32_t y, uint8_t* species);
    void *ctx;
} EngineLoopHooksFindOrgotXySpeciesFn;
typedef struct {
    uint8_t* (*fn)(void *ctx, int16_t index);
    void *ctx;
} EngineLoopHooksGetPlantSpeciesFn;
typedef struct {
    uint8_t* (*fn)(void *ctx, uint8_t* plant);
    void *ctx;
} EngineLoopHooksPollenOfFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* member, int32_t cell, uint8_t* prey, int32_t prey_cell, int16_t prey_species, uint8_t dir);
    void *ctx;
} EngineLoopHooksTryToEatAnimalFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* member, int32_t cell, uint8_t* plant, int32_t plant_cell, int16_t plant_species);
    void *ctx;
} EngineLoopHooksEatAPlantFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* member, int32_t cell);
    void *ctx;
} EngineLoopHooksEatASeedFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* member, int32_t cell, uint8_t* plant, int16_t plant_species);
    void *ctx;
} EngineLoopHooksEatFruitFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* member, int32_t cell, uint8_t* plant, int16_t plant_species);
    void *ctx;
} EngineLoopHooksTryEatingNectarFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* member, int32_t cell, int32_t x, int32_t y);
    void *ctx;
} EngineLoopHooksEatFilterFoodFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* member, int32_t cell, int32_t x, int32_t y, uint8_t* species, uint8_t* mate);
    void *ctx;
} EngineLoopHooksTryForSexFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* member, uint8_t* mate, uint8_t* species);
    void *ctx;
} EngineLoopHooksShareFoodFn;
typedef struct {
    void (*fn)(void *ctx, int32_t cell, uint8_t* member, int32_t x, int32_t y, int16_t species_index);
    void *ctx;
} EngineLoopHooksDoAnimalMoveNrgFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* member, uint8_t* inner);
    void *ctx;
} EngineLoopHooksSetTurnDirectionFn;
typedef struct {
    bool (*fn)(void *ctx, uint8_t* member, uint8_t* inner, uint8_t* species);
    void *ctx;
} EngineLoopHooksMouseOverrideFn;
typedef struct {
    uint8_t* (*fn)(void *ctx, bool is_plant, int16_t species_index, uint8_t* species, int32_t cell);
    void *ctx;
} EngineLoopHooksAllocOrgotSlotFn;
typedef struct {
    uint8_t* (*fn)(void *ctx, uint8_t* member);
    void *ctx;
} EngineLoopHooksPollenOfAnyFn;
typedef struct {
    uint8_t* (*fn)(void *ctx, uint8_t* member);
    void *ctx;
} EngineLoopHooksEnsurePollenFn;
typedef struct {
    uint8_t* (*fn)(void *ctx, uint8_t* member);
    void *ctx;
} EngineLoopHooksFathersOfFn;
typedef struct {
    uint8_t* (*fn)(void *ctx, uint8_t* member);
    void *ctx;
} EngineLoopHooksEnsureFathersFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* member);
    void *ctx;
} EngineLoopHooksForgetFathersMemberFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* member, uint8_t* species);
    void *ctx;
} EngineLoopHooksAutoSpeciateFn;
typedef struct {
    uint8_t* (*fn)(void *ctx, uint8_t* species);
    void *ctx;
} EngineLoopHooksProtoInnerOfFn;
typedef struct EngineLoopHooks {
    // _DeathInSpecies 4:0x5d62 (species, cause, 0).
    EngineLoopHooksDeathInSpeciesFn
        death_in_species;
    // _KillOffOrgotWithCellStuff 3:0x8df2 (species, member, cell, 1, 1).
    EngineLoopHooksKillOffOrgotFn
        kill_off_orgot;
    // _FrameArrayDirty 6:0x549e (col, row) as 32-bit words.
    EngineLoopHooksFrameDirtyFn frame_dirty;
    // _SproutPlant 3:0x28e2 (cell, plant, species, col, row, season).
    EngineLoopHooksSproutPlantFn
        sprout_plant;
    // _DropLeavesCheckSoil 3:0x2672 (cell, plant, col, row, species).
    EngineLoopHooksDropLeavesFn
        drop_leaves;
    // _ComputeGestGrowEnergy 2:0x7168 (member, 1, inner, fertile_age, 0).
    EngineLoopHooksComputeGestGrowEnergyFn
        compute_gest_grow_energy;
    // _TryBirth 3:0x4374 (member, cell, x, y, species_index) -> nonzero
    // on a birth.  May set state.last_birth_err.
    EngineLoopHooksTryBirthFn
        try_birth;
    // _SetCommonState 2:0xec28 (member, inner, cell).
    EngineLoopHooksSetCommonStateFn
        set_common_state;
    // _ForgetFathersStuff 5:0x0de0 (inner+0x1a).
    EngineLoopHooksForgetFathersFn forget_fathers;
    // _gDumpOrgotSexData (species, member, member, 1); exact far-arg
    // roles unverified, see notes.
    EngineLoopHooksDumpOrgotSexDataFn
        dump_orgot_sex_data;
    // _GetSpecies 3:0x8402 with kind 1 (animals).
    EngineLoopHooksGetAnimalSpeciesFn get_animal_species;
    // _FindAnimalOrgotAtCell 3:0x94d6; NULL if none (original
    // dereferences the result unconditionally -- guarded here).
    EngineLoopHooksFindAnimalAtCellFn find_animal_at_cell;
    EngineLoopHooksPlaySoundFn play_sound;  // _PlayResourceSound
    EngineLoopHooksShowGeneralDialogFn show_general_dialog;  // unreachable dir case
    EngineLoopHooksServiceSongFn service_song;         // _SZ_ServiceSong
    // _PlantMetabolism 3:0x2d2c (lifted session 5, below).
    EngineLoopHooksPlantMetabolismFn
        plant_metabolism;
    // _ComputeTickEnergy 2:0x739e (decision tree lifted session 5).
    EngineLoopHooksTickEnergyFn
        tick_energy;
    // Resolve member+0x00 far pointer to the inner record.
    EngineLoopHooksInnerOfFn inner_of;
    // --- Session 5 hooks (unlifted callees of the new lifts) ---
    // _CheckPlantMutation 2:0xfca0 (plant, species).
    EngineLoopHooksCheckPlantMutationFn
        check_plant_mutation;
    // _RecordHistory 10:0xd7ec (species index byte, kind, code).
    EngineLoopHooksRecordHistoryFn
        record_history;
    // _SZ_BeginSong (song_index, volume) in kill paths; see
    // EngineLoopHooksBeginSongFn.
    EngineLoopHooksBeginSongFn begin_song;
    // _MakeSpeciesConsistent 4:0x4a94 (extinction path).
    EngineLoopHooksMakeSpeciesConsistentFn make_species_consistent;
    // _DoIndependentPopVerification 5:0xe4ca.
    EngineLoopHooksPopVerificationFn pop_verification;
    // _ForgetPollenPtr 5:0x0e18 (member+0x18), _ForgetAnimalStuff
    // 5:0x0da8 (member), _UnHiliteTheHiliteOrgot, disaster dialog.
    EngineLoopHooksForgetPollenFn forget_pollen;
    EngineLoopHooksForgetAnimalStuffFn forget_animal_stuff;
    EngineLoopHooksUnhiliteOrgotFn unhilite_orgot;
    EngineLoopHooksShowDisasterDialogFn show_disaster_dialog;
    // _DropASeed 3:0x3e9e (species_index, x, y, species) -> seed
    // member or NULL.  _BringSeedToLife 3:0x400a (seed, species,
    // x, y, parent-or-NULL).
    EngineLoopHooksDropASeedFn
        drop_a_seed;
    EngineLoopHooksBringSeedToLifeFn
        bring_seed_to_life;
    // _TryPlantPollination 3:0x0846 (mate, plant, species).
    EngineLoopHooksTryPlantPollinationFn
        try_plant_pollination;
    // _GiveOrgotSeedOrPollen (member, plant, 1) from tick energy.
    EngineLoopHooksGiveSeedOrPollenFn
        give_seed_or_pollen;
    // _FindOrgotXYSpecies 3:0x8b0a resolved against a species proto
    // (the caller in tick energy passes _gZoo[species] / own proto).
    EngineLoopHooksFindOrgotXySpeciesFn
        find_orgot_xy_species;
    // _GetSpecies kind 2 (plants), for seed-drop species lookup.
    EngineLoopHooksGetPlantSpeciesFn get_plant_species;
    // Pollen record of a plant member (member+0x18 resolved), or
    // NULL.  Used by _SpreadSeeds _CopyFromPollen path.
    EngineLoopHooksPollenOfFn pollen_of;
    // Tick-energy action callees (all unlifted; decision logic in
    // compute_tick_energy is lifted, bodies are hooks).
    EngineLoopHooksTryToEatAnimalFn
        try_to_eat_animal;  // _TryToEatAnimal 2:0x9d48
    EngineLoopHooksEatAPlantFn
        eat_a_plant;  // _EatAPlant 2:0xa2e6
    EngineLoopHooksEatASeedFn
        eat_a_seed;  // _EatASeed
    EngineLoopHooksEatFruitFn
        eat_fruit;  // _EatFruit
    EngineLoopHooksTryEatingNectarFn
        try_eating_nectar;  // _TryEatingNectar
    EngineLoopHooksEatFilterFoodFn
        eat_filter_food;  // _EatFilterFood
    EngineLoopHooksTryForSexFn
        try_for_sex;  // _TryForSex
    // Inline food-sharing block in _ComputeTickEnergy (genome-dist
    // gated transfer member+0xc <- mate+0xc); arithmetic not yet
    // lifted, see notes/engine_wiring.md.
    EngineLoopHooksShareFoodFn
        share_food;
    EngineLoopHooksDoAnimalMoveNrgFn
        do_animal_move_nrg;  // _DoAnimalMoveNRG
    EngineLoopHooksSetTurnDirectionFn
        set_turn_direction;  // _SetTurnDirection
    // Mouse/life-ops override in tick energy: returns true when the
    // override consumed the move (original _GetMousePos/_StillDown
    // path).  Headless callers leave this unset.
    EngineLoopHooksMouseOverrideFn
        mouse_override;
    // --- Session 6 hooks (storage / side records) ---
    // _FindTheOrgot dead-slot reuse + _GetOneOrgotStorage growth,
    // modelled by the owner of the member arrays: return a dead
    // slot of this species or a newly appended slot (capacity in
    // proto+0 maintained owner-side), NULL on failure.  cell is
    // recorded owner-side for plants.  The returned pointer must
    // stay valid for the rest of the tick.
    EngineLoopHooksAllocOrgotSlotFn
        alloc_orgot_slot;
    // Pollen record of any member (member+0x18 resolved), or
    // NULL; ensure_* allocates (zeroed) if absent, mirroring
    // _AllocatePollenPtr/_AllocateFathersStuff + marker dword.
    EngineLoopHooksPollenOfAnyFn
        pollen_of_any;
    EngineLoopHooksEnsurePollenFn ensure_pollen;
    EngineLoopHooksFathersOfFn fathers_of;
    EngineLoopHooksEnsureFathersFn ensure_fathers;
    EngineLoopHooksForgetFathersMemberFn forget_fathers_member;
    // _AutoSpeciate 4:0x72be (unlifted; creates a species).
    EngineLoopHooksAutoSpeciateFn
        auto_speciate;
    // Inner-genome record of a species proto (proto+0x28's inner),
    // for genome-distance checks against the proto.
    EngineLoopHooksProtoInnerOfFn
        proto_inner_of;
} EngineLoopHooks;
static inline void EngineLoopHooks_init(EngineLoopHooks *self) {
    memset(self, 0, sizeof *self);
}

/* Session 13 adapter: EngineLoopHooks.play_sound callback with
 * ctx = SoundMain* (sound_main.h); forwards the LoopSound value
 * (== SFX id) to SoundMain_play_sfx_id with qrand 0 (QRand jitter
 * not plumbed: it would move the sim RNG stream).  Declared here
 * because the hook parameter is the LoopSound enum type. */
void engine_loop_sound_adapter(void *ctx, LoopSound sound);

// _GetLongPercent 5:0x04ac: consumes one rand() always; returns 0
// iff value < rand() (value is the full 32-bit argument, rand() is
// 0..0x7fff), else 1.  Note: CRT rand, not QRandom.
int16_t get_long_percent(SimRng *rng, uint32_t value);
// _GetPercent 5:0x051c: 0 (no RNG consumed) if pct == 0, else
// 1 iff (rand()*100)/0x7fff <= pct, truncating unsigned divide.
int16_t get_percent(SimRng *rng, uint16_t pct);

// _DoBoneStuff 4:0x15c8 (358 B).  Decay odds from the already-
// computed cell climate; on decay pres low bits clear, cell_lo
// bit2 set, frame dirty; then an erosion roll may raise the
// moisture bits of the even cell of the row below (row|1).
// RNG: Random() always once; a second Random() only on decay.
void do_bone_stuff(EngineLoopState *s, int32_t cell,
                   int32_t col, int32_t row,
                   const CellLayers *layers, SimRng *rng,
                   const EngineLoopHooks *hooks);

// _AgeThePlant 3:0x371e (420 B).  Season-matched plants age one
// year (byte at +0x16, high byte preserved) or die of old age
// (cause 3, only if the stage byte is nonzero -- the death call is
// skipped when _gSimTickPlantStage == 0 but the kill still runs);
// radiation byte may increment.  Then, at stage 0x40 in the season
// after the plant's season bits, advance to stage 0x60.
void age_the_plant(EngineLoopState *s, int32_t col,
                   int32_t row, int32_t cell,
                   uint8_t* plant, uint8_t* species,
                   const CellLayers *layers, SimRng *rng,
                   const EngineLoopHooks *hooks);

// _PlantSeasonal 3:0x23de (660 B).  Pure dispatch on
// (season, stage, plant[0x24]&0xc0); see notes for the table.
// Invalid season/stage values return silently (original switch
// fall-throughs).
void plant_seasonal(EngineLoopState *s, int32_t cell,
                    uint8_t* plant, uint8_t* species,
                    int32_t col, int32_t row,
                    const CellLayers *layers,
                    const EngineLoopHooks *hooks);

// _MakeAnimalOlder 4:0x124c (668 B).  Habitat death (cause 5),
// age word increment, fertile/max-age stage transitions, old-age
// mortality roll (cause 3; note the radiation increment still runs
// after that kill -- no return on that path), radiation increment.
void make_animal_older(EngineLoopState *s, int32_t cell,
                       uint8_t* member, uint8_t* species,
                       const CellLayers *layers, SimRng *rng,
                       const EngineLoopHooks *hooks);

// _DoAnimalGestation 3:0x411e (598 B).  Only stages 4/0xc gestate;
// other stages zero the inner gestation counter.  Early return on
// last_birth_err leaves the counter un-reset (preserved).
void do_animal_gestation(EngineLoopState *s, uint8_t* member,
                         int32_t cell, int32_t x,
                         int32_t y, int16_t species_index,
                         SimRng *rng, const EngineLoopHooks *hooks);

// _ComputeTickHealth 2:0xb5e6 (634 B).  Health word at member+0x0a;
// plague spread picks a direction starting at QRandom()&7 and
// stepping +1 mod 8 until the direction-bit table allows it.
void compute_tick_health(EngineLoopState *s, uint8_t* member,
                         int32_t cell, SimRng *rng,
                         const EngineLoopHooks *hooks);

// _ComputeWeight 3:0x9124 (892 B).  Returns the full 32-bit result;
// callers store the low word.  mode != 0: gene-byte base
// (member[0x1c..0x1e]); mode == 0: word base
// ((word0xa+word0xc+word0x10)>>8) with height/gestation terms and,
// for inner-less records, the stage adjustment (arg3 0x20: -1/4,
// 0x40: +1/8).  inner may be NULL (plant/prototype records).
// Movement factor is popcount(member[0x24]&0xf) (_gMovementWeight-
// Factor 14:0xaf76, initialised by _InitializeMoveWeightArray).
uint32_t compute_weight(uint8_t* member, uint8_t* inner,
                             int16_t mode, uint8_t stage_arg);
// _ComputeBaselineEnergy 2:0x6f24: writes the inner+0x14 word.
void compute_baseline_energy(uint8_t* member, uint8_t* inner);

// _GetAnimalNeighborhood 4:0x172e (10312 B, unrolled x2 in the
// original: interior fast path + edge path; collapsed here to one
// 8-direction loop -- the per-direction bodies are identical, and
// the edge path's first-direction empty-byte overwrite equals the
// XOR given the initial value, see notes).  Fills the nabes_*
// fields.  Trail layer is read directly (mem_Lock caller-side).
void get_animal_neighborhood(EngineLoopState *s, int32_t cell,
                             int32_t x, int32_t y,
                             int16_t species_index,
                             const CellLayers *layers);

// Cell loop of _RunSimLifeEngine 4:0x009f..0x0853 (bone/plant/
// trail/krill/music).  plant_ptrs[cell] is the locked plant-pointer
// array (mem_Lock caller-side); leaf is _gLeaf.  Returns false on
// the last_birth_err early exit (skips redraw flags in the caller).
bool run_cell_loop(EngineLoopState *s, const CellLayers *layers,
                   uint8_t* const* plant_ptrs,
                   size_t plant_ptrs_size,
                   const SpeciesArray *leaf, SimRng *rng,
                   const EngineLoopHooks *hooks);

// Animal loops of _RunSimLifeEngine: daily 4:0x0d34..0x1235
// (time_of_day == 0) and tick 4:0x0985..0x0d30 (time_of_day != 0;
// clear-bits phase stays with the caller / engine.cpp).  zoo is
// _gZoo; heads[i] is species+0x20 resolved.  Returns false on the
// daily last_birth_err early exit.
bool run_animal_loop(EngineLoopState *s, const CellLayers *layers,
                     const SpeciesArray *zoo,
                     MemberListNode* const (*heads)[32],
                     bool daily, SimRng *rng,
                     const EngineLoopHooks *hooks);

// --- Session 5 lifts -------------------------------------------------
// _GetPlantNeighborhood 4:0x3f76 (2152 B symbol gap, 2141 B body).
// Fills only mutagen/toxin/water/land nabes; the edge byte is
// OR-accumulated and NOT zeroed here (verified asymmetry vs the
// animal version, which zeroes it: plant edge bits persist across
// plants until an animal neighbourhood call clears them).
void get_plant_neighborhood(EngineLoopState *s, int32_t cell,
                            int32_t col, int32_t row,
                            const CellLayers *layers);

// DGROUP:0x2ae bucket table (first 64 entries verified from the
// file: 0, then 1 for 1..3, 2 for 4..15, 3 for 16..63).  Indices
// >= 64 read adjacent DGROUP data in the original; this port
// clamps to 3 (flagged deviation, notes/engine_wiring.md).
uint8_t plant_size_bucket(uint16_t index);

// _DeathInSpecies 4:0x5d62 (128 B): pure proto statistics.
// category = word proto+0x146; i32 counter at
// proto+0x4e+((category*6+cause)*4)++; census words at
// proto+0x37c+proto[0x3e1]*2 and proto+0x250+proto[0x3e0]*2++;
// cause 4 also i32 at proto+0xc6+extra*4++.  Proto must be the
// full 1012-byte record; NULL is a guarded no-op.
void death_in_species(uint8_t* species, int16_t cause,
                      int16_t extra);

// _MakeSpeciesConsistent 4:0x4a94 (181 B, session 8): recompute
// proto+0x3ee/+0x3ef (food/move summary bytes) on extinction.
// Animal (proto+0x28 genome pointer non-null in the original;
// here proto_inner non-null, 58-byte inner): 0x3ee = inner[0x28]
// & 0xfc, 0x3ef = proto[0x4c] & 0xf.  Plant (proto_inner null):
// 0x3ef derived from proto[0x4a] bits 0x30 (0x30->1, 0->8,
// 0x10->4, 0x20->2) OR-ed with bits 0xc (0xc->0x10, 0->0x40,
// 4->0x80, 8->0x20); 0x3ee untouched.
void make_species_consistent(uint8_t* species,
                             const uint8_t* proto_inner);

// _KillOffOrgot 3:0x8c76 (380 B): population decrements (global
// plant/animal + world + species+4), member[8], forget
// pollen/fathers/animal stuff via hooks.  A member whose alive
// bit is already clear returns after the dialog hook with no
// decrement (double-kill guard, verified).  is_plant is
// member+0 far pointer == null in the original; callers pass it
// explicitly because the port resolves that pointer separately.
void kill_off_orgot(EngineLoopState *s, uint8_t* species,
                    uint8_t* member, bool is_plant,
                    const EngineLoopHooks *hooks);

// _KillOffOrgotWithCellStuff 3:0x8df2 (818 B): cell cleanup
// (plant: seed-count/proto+8, plant_cell and plant_ptrs cleared,
// stage byte zeroed, fire presence cleared; animal: animal_cell
// cleared, bones presence set when make_bones and cell empty,
// death sound when sound), cell_lo bit2, frame dirty, then
// kill_off_orgot and the extinction history/song/consistency
// path.  plant_ptrs may be NULL (then the pointer clear is
// skipped; the original locks the handle itself).
void kill_off_orgot_with_cell_stuff(
    EngineLoopState *s, uint8_t* species, uint8_t* member,
    int32_t cell, bool is_plant, const CellLayers *layers,
    uint8_t** plant_ptrs, size_t plant_ptrs_size,
    const EngineLoopHooks *hooks, bool make_bones,
    bool sound);

// _SproutPlant 3:0x28e2 (862 B): habitat/soil/climate gates
// (DGROUP soil tables 0x3f6..0x425), sprout to stage 0x60 or
// health-loss roll ((QRandom()|0xfff) & _gNoSproutHealthLoss)
// and possible death cause 2.  season arg is unused in the body.
void sprout_plant(EngineLoopState *s, int32_t cell,
                  uint8_t* plant, uint8_t* species,
                  int32_t col, int32_t row,
                  const CellLayers *layers,
                  uint8_t** plant_ptrs,
                  size_t plant_ptrs_size, SimRng *rng,
                  const EngineLoopHooks *hooks);

// _DropLeavesCheckSoil 3:0x2672 (624 B): clears member bit3;
// deciduous gene bit -> stage 0x20 (+size halving/weight);
// otherwise soil check, health-loss roll, possible death 2.
void drop_leaves_check_soil(EngineLoopState *s, int32_t cell,
                            uint8_t* plant, int32_t col,
                            int32_t row, uint8_t* species,
                            const CellLayers *layers,
                            uint8_t** plant_ptrs,
                            size_t plant_ptrs_size, SimRng *rng,
                            const EngineLoopHooks *hooks);

// _SpreadSeeds 3:0x38c2 (576 B): up to count seeds at QRandom
// offsets in the radius box (mask radius*2-1), empty-cell and
// presence checks, drop/bring hooks, genetics via lifted
// asexual_plant_genetics / copy_from_pollen.  Attempt cap is
// count*2 iterations (16-bit counter wrap preserved).
void spread_seeds(EngineLoopState *s, int32_t col,
                  int32_t row, int16_t radius,
                  uint8_t* plant, int16_t count,
                  int16_t species_index, uint8_t* species,
                  const CellLayers *layers, SimRng *rng,
                  const EngineLoopHooks *hooks);

// _FindPollinateMateFast 3:0x3b02 (634 B): QRandom probes in the
// radius box; attempt cap from DGROUP word table 0x45a indexed
// by count (0,3,6,9,12 for count 0..4; clamped beyond, flagged);
// mate must be same species, stage 0x40, gender bit 0x80 set,
// member bit2 clear, not self.
void find_pollinate_mate_fast(
    EngineLoopState *s, int32_t col, int32_t row,
    int16_t radius, int16_t count, uint8_t* species,
    uint8_t* plant, int16_t species_index,
    const CellLayers *layers, uint8_t* const* plant_ptrs,
    size_t plant_ptrs_size, SimRng *rng,
    const EngineLoopHooks *hooks);

// _PlantMetabolism 3:0x2d2c (2468 B), disassembly-led lift.
// Water/energy accounting, healing, growth, flowering, mutagen
// radiation (+4), pollination and seed-spread dispatch (lifted
// drivers above), final food/weight store, death causes 0/1/2.
// DGROUP tables: temp factor 0x432 = {0,1,2,4,6,7,6,5}, bucket
// 0x2ae, radius bytes 0x426/0x42a/0x42e, odds words 0x43a/0x442
// (base register resolved to DGROUP via selector-copy relocs).
void plant_metabolism(EngineLoopState *s, int32_t cell,
                      uint8_t* plant, uint8_t* species,
                      int32_t col, int32_t row,
                      int16_t species_index,
                      const CellLayers *layers,
                      uint8_t** plant_ptrs,
                      size_t plant_ptrs_size, SimRng *rng,
                      const EngineLoopHooks *hooks);

// Direction choice shared by _ComputeTickEnergy nabes blocks:
// preferred bit 1<<(inner[0x38]&0x1f) truncated to a byte; on a
// miss, QRandom low byte stepped by -3 (mod 8 in effect) until
// the mask allows it.  Returns direction index 0..7, or -1 with
// no RNG consumed when mask == 0 (original loops forever; every
// call site guards mask !, so this is a flagged guard only).
int choose_nabes_direction(uint8_t mask, uint8_t preferred,
                           SimRng *rng);
// Cell offset for direction index 0..7 (NW,N,NE,E,SE,S,SW,W).
int32_t direction_cell_offset(const EngineLoopState *s, int dir);

// _ComputeTickEnergy 2:0x739e (10666 B): flags, direction/gene
// scan, available-NRG/healing/growth/gestation accounting, seed
// drop and pollen pickup rolls, and the action/movement
// decision tree are lifted; action bodies are hooks (eat/move/
// sex/filter/share-food), as is the mouse override.  See
// notes/engine_wiring.md for the exact lifted/TODO boundary.
void compute_tick_energy(EngineLoopState *s, uint8_t* member,
                         uint8_t* species, int32_t cell,
                         int16_t species_index, int32_t x,
                         int32_t y, const CellLayers *layers,
                         uint8_t* const* plant_ptrs,
                         size_t plant_ptrs_size, SimRng *rng,
                         const EngineLoopHooks *hooks);


// --- Session 6 lifts (action bodies) --------------------------------
// _Get24BitPercent 5:0x04cc: two rand() draws; 1 iff the 24-bit
// threshold (hi byte, lo word) is >= (rand2&0xff, rand1).
int16_t get_24_bit_percent(SimRng *rng, uint32_t threshold);
// _SetTurnDirection 2:0xba1c.  inner is _gSimTickAnimalPtr.
void set_turn_direction(EngineLoopState *s, uint8_t* inner,
                        SimRng *rng);
// _EatAPlant 2:0xa2e6 / _EatFruit 2:0xacb0 / _TryEatingNectar
// 2:0xaa70 / _EatASeed 2:0xa5a4 / _EatFilterFood 2:0xa898 /
// _TryToEatAnimal 2:0x9d48.  Eater species index is
// s.sim_tick_species_index (set by compute_tick_energy).
void eat_a_plant(EngineLoopState *s, uint8_t* member,
                 uint8_t* plant, int32_t plant_cell,
                 int16_t plant_species_index,
                 const CellLayers *layers, uint8_t** plant_ptrs,
                 size_t plant_ptrs_size, SimRng *rng,
                 const EngineLoopHooks *hooks);
void eat_fruit(EngineLoopState *s, uint8_t* member,
               uint8_t* plant, int16_t plant_species_index,
               SimRng *rng, const EngineLoopHooks *hooks);
void try_eating_nectar(EngineLoopState *s, uint8_t* member,
                       uint8_t* plant,
                       int16_t plant_species_index,
                       const CellLayers *layers, SimRng *rng,
                       const EngineLoopHooks *hooks);
void eat_a_seed(EngineLoopState *s, uint8_t* member,
                int32_t cell, const CellLayers *layers,
                uint8_t** plant_ptrs,
                size_t plant_ptrs_size, SimRng *rng,
                const EngineLoopHooks *hooks);
void eat_filter_food(EngineLoopState *s, uint8_t* member,
                     int32_t x, int32_t y,
                     const CellLayers *layers, SimRng *rng,
                     const EngineLoopHooks *hooks);
void try_to_eat_animal(EngineLoopState *s, uint8_t* member,
                       int32_t cell, uint8_t* prey,
                       int32_t prey_cell,
                       int16_t prey_species_index, uint8_t dir,
                       const CellLayers *layers, SimRng *rng,
                       const EngineLoopHooks *hooks);
// Inline food-sharing transfer in _ComputeTickEnergy (roll and
// genome-distance gate stay in compute_tick_energy).
void share_food_transfer(uint8_t* member, uint8_t* mate,
                         const EngineLoopHooks *hooks);
// _DoAnimalMoveNRG 2:0xafaa.  Returns true iff the animal moved.
bool do_animal_move_nrg(EngineLoopState *s, int32_t cell,
                        uint8_t* member, int32_t x,
                        int32_t y, int16_t species_index,
                        const CellLayers *layers, SimRng *rng,
                        const EngineLoopHooks *hooks);
// _GiveOrgotSeedOrPollen 3:0x3e00 (mode 1 seed / 2 pollen).
void give_orgot_seed_or_pollen(EngineLoopState *s,
                               uint8_t* member,
                               uint8_t* plant, int16_t mode,
                               SimRng *rng,
                               const EngineLoopHooks *hooks);
// _TryPlantPollination 3:0x0846 / _TryAnimalPollination 3:0x0724.
// pollen is the animal's pollen record (animal version).
void try_plant_pollination(EngineLoopState *s, uint8_t* mate,
                           uint8_t* plant, uint8_t* species,
                           SimRng *rng, const EngineLoopHooks *hooks);
void try_animal_pollination(EngineLoopState *s, uint8_t* pollen,
                            uint8_t* plant, uint8_t* species,
                            SimRng *rng, const EngineLoopHooks *hooks);
// _DropASeed 3:0x3e9e / _BringSeedToLife 3:0x400a.
uint8_t* drop_a_seed(EngineLoopState *s,
                          int16_t species_index, int32_t x,
                          int32_t y, uint8_t* species,
                          const CellLayers *layers,
                          uint8_t** plant_ptrs,
                          size_t plant_ptrs_size,
                          const EngineLoopHooks *hooks);
void bring_seed_to_life(EngineLoopState *s, uint8_t* seed,
                        uint8_t* species, int32_t x,
                        int32_t y, uint8_t* parent,
                        const CellLayers *layers, SimRng *rng,
                        const EngineLoopHooks *hooks);
// _TryForSex 3:0x4ace + _TryToMateThePair 3:0x4b52.
void try_for_sex(EngineLoopState *s, uint8_t* member,
                 int32_t cell, uint8_t* species,
                 uint8_t* mate, const CellLayers *layers,
                 SimRng *rng, const EngineLoopHooks *hooks);
// _TryBirth 3:0x4374.  Returns 1 on a birth, else 0 (may set
// s.last_birth_err = 12 on storage failure).
int16_t try_birth(EngineLoopState *s, uint8_t* member,
                       int32_t cell, int16_t species_index,
                       const CellLayers *layers, SimRng *rng,
                       const EngineLoopHooks *hooks);
// _ComputeGestGrowEnergy 2:0x7168 (mode 1 gestation / 2 growth;
// fertile_age is the mode-2 divisor, _gSimDailyFertileAge).
void compute_gest_grow_energy(EngineLoopState *s, uint8_t* member,
                              int16_t mode, uint8_t* inner,
                              int32_t fertile_age);
// _SetCommonState 2:0xec28 (inner NULL for plants).
void set_common_state(EngineLoopState *s, uint8_t* member,
                      uint8_t* inner, int32_t cell,
                      const CellLayers *layers, SimRng *rng,
                      const EngineLoopHooks *hooks);
// _MutatePlantGenome 3:0x0040 / _MutateAnimalGenome 2:0xc888 on a
// genes-only struct (10 B plant / 34 B animal), radiation byte arg.
void mutate_plant_genome(EngineLoopState *s, uint8_t* genes,
                         uint8_t radiation, SimRng *rng);
void mutate_animal_genome(EngineLoopState *s, uint8_t* genes,
                          uint8_t radiation, SimRng *rng);
// _CheckPlantMutation 2:0xfca0 / _CheckAnimalMutation 2:0xfac8.
void check_plant_mutation(uint8_t* plant, uint8_t* species,
                          const EngineLoopHooks *hooks);
void check_animal_mutation(uint8_t* member, uint8_t* inner,
                           uint8_t* species,
                           const EngineLoopHooks *hooks);

#endif /* SIMLIFE_ENGINE_LOOPS_H */
