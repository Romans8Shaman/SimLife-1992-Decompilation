#ifndef SIMLIFE_DAILY_H
#define SIMLIFE_DAILY_H

// _Dawdle daily block (session 6, slice B).  See notes/daily_block.md
// for the full call inventory, gates, and per-item lift status.
//
// Original order (verified in _Dawdle 5:0xddee decompilation):
//   gTime++ -> _DoDayCalculation -> [poacher dozer chance]
//   -> daily block iff gTimeOfDay == 0:
//        gDayOfSeason++
//        _ChangeSeason, _GetNewWeather, _Reaper,
//        _MoveFood iff gRovingFoodSources,
//        clear gSoundCount[11],
//        _GetSpeciesDailyStats,
//        yearly iff gDay == 0:
//            _GetSpeciesYearlyStats,
//            _AdjustAllSpeciesProto iff gAutoSpeciateOn && (gYear&3)==3,
//            _ScrambleExtinctSpecies(0) iff gTheSelectedScenario == 5,
//            _CollectGarbage per non-null zoo/leaf proto (zoo,leaf
//            interleaved per index),
//        _DoDrought iff gDroughtInProgress && (Random()&0x7f) < 0x32,
//        _EndDrought iff gEndingDrought,
//        _DoFlood iff gFloodInProgress && (Random()&0x7f) < 0x32,
//        _EndFlood iff gEndingFlood,
//        if gAnimalPopulation == 0:
//            _EndThePlague iff gPlagueInProgress,
//            _EndTheSTD iff gSTDInProgress,
//        _UpdateCensusAndEvalData, _ClearSpeciesDailyStats,
//        _EndAutoDisasters,
//        _GenerateDisaster iff !gNoDisasters,
//        if gErosionFactor (byte) != 0:
//            _SoilSim iff gDay == gAutunmalEquinox,
//            _ClimateSim iff gDay == gVernalEquinox,
//        _ClearSpeciesYearlyStats iff gDay == 0
//   -> _SZ_ServiceSong -> _RunSimLifeEngine -> fire step, etc.
// The dozer/fire/pause/tutor steps around the block belong to the
// _Dawdle caller (World/coordinator); run_daily_block() is exactly
// the gTimeOfDay==0 block.  Unlifted callees are hooks: a null hook
// is a documented no-op (counting is the caller's job), never faked
// behaviour.  RNG draws for the drought/flood gates happen here, in
// order, whether or not the hook is set, so the stream stays aligned
// with the original up to unlifted consumption inside hooks.


#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "c_util.h"
#include "dump.h"        // Data Log tables/writers (session 13)
#include "engine.h"        // WeatherFactors, get_new_weather
#include "game_state_io.h" // BioGameState (history arrays)
#include "rng.h"

struct CellLayers; /* engine_loops.h (set_random_state_member) */
#include "sim_state.h"


// Species proto arrays as in World: 1012-byte protos, NULL for
// absent species.  Index order is the original _gZoo/_gLeaf order.
typedef uint8_t* DailyProtoArray[32];

// _GetSpeciesStatsDay (3:0x581e, unlifted): called by the daily/
// yearly stats lifts when gAllStatsOn and the snapshot is nonzero.
// kind: 0 = animal (zoo), 1 = plant (leaf); daily: 1 daily, 0 yearly.
typedef struct {
    void (*fn)(void *ctx, uint8_t* proto, int16_t kind, int16_t daily, uint8_t index);
    void *ctx;
} SpeciesStatsDayFn;
// Dynamic census buffers: far pointers at proto+0x148..0x184 in the
// original, not modelled in the 1012-byte proto.  Resolve one to a
// host buffer (at least 50 bytes, 200 for the dword array at
// +0x180/+0x184) or return NULL to skip (documented deviation:
// the original dereferences the pointer unconditionally when
// gAllStatsOn is set).
typedef struct {
    uint8_t* (*fn)(void *ctx, uint8_t* proto, size_t offset);
    void *ctx;
} CensusBufferFn;

typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} DailyHooksReaperFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} DailyHooksMoveFoodFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} DailyHooksGetSpeciesDailyStatsFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} DailyHooksGetSpeciesYearlyStatsFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} DailyHooksAdjustAllSpeciesProtoFn;
typedef struct {
    void (*fn)(void *ctx, int16_t);
    void *ctx;
} DailyHooksScrambleExtinctSpeciesFn;
typedef struct {
    void (*fn)(void *ctx, bool is_animal, int16_t index, uint8_t* proto);
    void *ctx;
} DailyHooksCollectGarbageFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} DailyHooksDoDroughtFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} DailyHooksEndDroughtFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} DailyHooksDoFloodFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} DailyHooksEndFloodFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} DailyHooksEndThePlagueFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} DailyHooksEndTheStdFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} DailyHooksUpdateCensusAndEvalFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} DailyHooksClearSpeciesDailyStatsFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} DailyHooksEndAutoDisastersFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} DailyHooksGenerateDisasterFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} DailyHooksSoilSimFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} DailyHooksClimateSimFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} DailyHooksClearSpeciesYearlyStatsFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} DailyHooksServiceSongFn;
typedef struct DailyHooks {
    DailyHooksReaperFn reaper;                    // _Reaper 9:0x1c52
    DailyHooksMoveFoodFn move_food;                 // _MoveFood 5:0xd080
    DailyHooksGetSpeciesDailyStatsFn get_species_daily_stats;   // 5:0xd2f4
    DailyHooksGetSpeciesYearlyStatsFn get_species_yearly_stats;  // 5:0xd4ba
    DailyHooksAdjustAllSpeciesProtoFn adjust_all_species_proto;  // 4:0x8e4a
    DailyHooksScrambleExtinctSpeciesFn scramble_extinct_species;  // 4:0x882a
    // _CollectGarbage 4:0x5a4c, once per non-null proto.
    DailyHooksCollectGarbageFn
        collect_garbage;
    DailyHooksDoDroughtFn do_drought;       // 2:0x2540
    DailyHooksEndDroughtFn end_drought;      // 2:0x2980
    DailyHooksDoFloodFn do_flood;         // 2:0x3140
    DailyHooksEndFloodFn end_flood;        // 2:0x34e6
    DailyHooksEndThePlagueFn end_the_plague;   // 2:0x4a9e
    DailyHooksEndTheStdFn end_the_std;      // 2:0x4cc2
    DailyHooksUpdateCensusAndEvalFn update_census_and_eval;  // 5:0x99f0
    DailyHooksClearSpeciesDailyStatsFn clear_species_daily_stats;   // 5:0xd6ba
    DailyHooksEndAutoDisastersFn end_auto_disasters;          // 2:0x6a4c
    DailyHooksGenerateDisasterFn generate_disaster;           // 2:0x5c4a
    DailyHooksSoilSimFn soil_sim;                    // 3:0x0aea
    DailyHooksClimateSimFn climate_sim;                 // 3:0x1bf8
    DailyHooksClearSpeciesYearlyStatsFn clear_species_yearly_stats;  // 5:0xd8be
    DailyHooksServiceSongFn service_song;  // _SZ_ServiceSong, per food cell
} DailyHooks;
static inline void DailyHooks_init(DailyHooks *self) {
    memset(self, 0, sizeof *self);
}

typedef struct DailyContext {
    SimState *state;
    SimRng *rng;
    WeatherFactors *weather;
    // gSoundCount 14:0xb4ca, 11 words, zeroed daily.  Not in
    // SimState; caller owns it (World integration note).
    int16_t (*sound_count)[11];
    // Proto arrays for the default stats/clear hooks and garbage
    // collection.  Either may be null (hooks then no-op for stats;
    // collect_garbage is only called for non-null protos).
    const DailyProtoArray* zoo;
    const DailyProtoArray* leaf;
    // Krill/predator stats zeroed by _ClearSpeciesYearlyStats
    // (64 words at 14:0xb364 = BioGameState::gKrillPredStats).
    BioGameState* bio;
    SpeciesStatsDayFn species_stats_day;
    CensusBufferFn census_buffer;
} DailyContext;
static inline void DailyContext_init(DailyContext *self) {
    memset(self, 0, sizeof *self);
}

// Run the daily block.  Caller guarantees gTimeOfDay == 0 (the
// function does not check, matching the original inline block).
// _ChangeSeason/_GetNewWeather use the existing lifts; stats/clear
// steps use the lifts below when zoo/leaf are supplied and the
// corresponding hook is null.  _MoveFood uses move_food_lifted()
// only if the caller wires it (it needs layers); see below.
void run_daily_block(DailyContext *ctx, const DailyHooks *hooks);

// ---- Lifted daily callees ------------------------------------------

typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} MoveFoodIOServiceSongFn;
// _MoveFood 5:0xd080 (628 B gap, 626 B body): roving food sources
// (pres byte & 7 == 2) step one cell diagonally-by-axis: dx,dy each
// -1/+1 from QRandom() bit0 (even -> -1, odd -> +1), wrapping at
// map edges, moving only onto a cell whose pres low bits are 0.
// Scan is in cell order and updates pres in place, so food moved
// ahead of the scan can move again the same day.  Sets cellLo bit2
// on source and target.  If no food cell was seen, clears
// *roving_food_sources; otherwise sets both draw flags.  pres is
// _gPresPtr == cellHi1 layer.  cols must be a power of two
// (cols_exp = log2); rows/cols >= 1.
typedef struct MoveFoodIO {
    uint8_t* pres;
    uint8_t* cell_lo;
    int32_t num_cells;
    int32_t cols;
    int32_t rows;
    int16_t* roving_food_sources;  // gRovingFoodSources
    int16_t* draw_all_map_cells;
    int16_t* draw_all_edit_tiles;
    MoveFoodIOServiceSongFn service_song;  // once per food cell seen
} MoveFoodIO;
static inline void MoveFoodIO_init(MoveFoodIO *self) {
    memset(self, 0, sizeof *self);
}
void move_food(MoveFoodIO *io, SimRng *rng);

// _RecordHistory 10:0xd7ec (404 B): append to the 200-entry history
// ring in BioGameState.  species byte stored is param1 | 0x80 when
// kind == 0 (plants), else param1.  No-op when history is disabled
// (DGROUP byte gate, unmodelled -- caller passes enabled) or
// event == 0.  Events 2 and 0x30 are deduplicated: if any entry
// already holds (event, raw species param1) the call returns
// without recording (note the stored species may carry 0x80, so
// plant duplicates are not matched -- preserved).  Year/day are
// the low word/byte of gYear/gDay.  Ribbon/window drawing is the
// caller's hook (show_ribbon, called before the write, as in the
// original).  Returns true iff an entry was written.  Also syncs
// SimState gHistEventNextToWrite/gHistEvent when state is non-null.
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} ShowRibbonFn;
bool record_history(BioGameState *bio, SimState* state, bool enabled,
                    uint8_t species, int16_t kind,
                    int16_t event,
                    const ShowRibbonFn *show_ribbon);

// Species census stats (proto-resident parts; dynamic buffers via
// CensusBufferFn).  Snapshot word: zoo proto+4 low word, leaf
// (proto+4 - proto+8) low word.  Daily index byte proto+0x3e1,
// yearly proto+0x3e0, both wrap at 50.  all_stats_on is
// gAllStatsOn (14:0xb454).
void get_species_daily_stats(const DailyProtoArray *zoo,
                             const DailyProtoArray *leaf,
                             int16_t all_stats_on,
                             const SpeciesStatsDayFn *stats_day,
                             const CensusBufferFn *census_buffer);
void get_species_yearly_stats(const DailyProtoArray *zoo,
                              const DailyProtoArray *leaf,
                              int16_t all_stats_on,
                              const SpeciesStatsDayFn *stats_day,
                              const CensusBufferFn *census_buffer);
void clear_species_daily_stats(const DailyProtoArray *zoo,
                               const DailyProtoArray *leaf,
                               int16_t all_stats_on,
                               const CensusBufferFn *census_buffer);
// Also: proto+0x146 rotating slot (0..4, seeded by species record
// +26) advances and its 6-dword block at proto+0x4e+slot*24 is
// zeroed; krill stats (64 words) zeroed when bio is non-null;
// proto+0xc6/+0xc8 word arrays (32 entries each) zeroed.
void clear_species_yearly_stats(const DailyProtoArray *zoo,
                                const DailyProtoArray *leaf,
                                int16_t all_stats_on,
                                BioGameState* bio,
                                const CensusBufferFn *census_buffer);

typedef struct {
    void (*fn)(void *ctx, int16_t);
    void *ctx;
} CensusHooksDiversityFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} CensusHooksFoodWebFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} CensusHooksGenePoolFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} CensusHooksGraphFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} CensusHooksHistoryFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} CensusHooksMortalityFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} CensusHooksPopulationFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} CensusHooksAttractorFn;
typedef struct {
    void (*fn)(void *ctx, int16_t, int16_t);
    void *ctx;
} CensusHooksEvaluationFn;
// _UpdateCensusAndEvalData 5:0x99f0 (58 B): fixed dispatch order
// Diversity(1), FoodWeb, GenePool, Graph, History, Mortality,
// Population, Attractor, Evaluation(1,0).  Bodies unlifted (CENSUS
// module); null hooks are no-ops.
typedef struct CensusHooks {
    CensusHooksDiversityFn diversity;
    CensusHooksFoodWebFn food_web;
    CensusHooksGenePoolFn gene_pool;
    CensusHooksGraphFn graph;
    CensusHooksHistoryFn history;
    CensusHooksMortalityFn mortality;
    CensusHooksPopulationFn population;
    CensusHooksAttractorFn attractor;
    CensusHooksEvaluationFn evaluation;
} CensusHooks;
static inline void CensusHooks_init(CensusHooks *self) {
    memset(self, 0, sizeof *self);
}
void update_census_and_eval_data(const CensusHooks *hooks);

// _AdjustAllSpeciesProto 4:0x8e4a (218 B): per index, zoo then
// leaf; for each proto with population (proto+4 dword) nonzero,
// do_population2_prototype(proto, is_animal) and, iff
// selected_scenario == 5, touch_up_mutant_genes(proto+0x28).
// Both callees unlifted.
typedef struct {
    void (*fn)(void *ctx, uint8_t *, bool);
    void *ctx;
} DoPopulation2PrototypeFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t *);
    void *ctx;
} TouchUpMutantGenesFn;
void adjust_all_species_proto(
    const DailyProtoArray *zoo, const DailyProtoArray *leaf,
    int16_t selected_scenario,
    const DoPopulation2PrototypeFn *do_population2_prototype,
    const TouchUpMutantGenesFn *touch_up_mutant_genes);

typedef struct {
    void (*fn)(void *ctx, int16_t species, int32_t cell, int32_t x, int32_t y);
    void *ctx;
} ReaperIOKillAnimalFn;
typedef struct {
    void (*fn)(void *ctx, int16_t species, int32_t cell, bool stage_nonzero);
    void *ctx;
} ReaperIOKillPlantFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} ReaperIOServiceSongFn;
// _Reaper 9:0x1c52 (936 B body): cull populations down to
// gMaxNumAnimals/gMaxNumPlants (no cull when max is 0 or population
// <= max).  Animals first, then plants, with _SZ_ServiceSong
// between/after.  Each kill picks a random cell
// (QRandom() & (num_cells-1), plus a second masked draw only when
// num_cells exceeds 16 bits -- shipped grids never take it) and
// retries until it hits an occupied cell (animalCell/plantCell
// bit0x80); species is cell byte & 0x1f.  Death cause 5 is
// recorded by the kill hooks' owner: kill_animal is called with
// (species, cell, x, y) and must do _DeathInSpecies(species,5,0) +
// _KillOffOrgotWithCellStuff; kill_plant with (species, cell,
// stage_bits_nonzero) likewise (death recorded only when the
// plant stage bits 0x60 are nonzero).  A stale population count
// with no occupied cells loops forever, as in the original.
typedef struct ReaperIO {
    const uint8_t* animal_cell;
    const uint8_t* plant_cell;
    int32_t num_cells;
    int32_t cols_exp;
    int32_t animal_population;
    int32_t max_num_animals;
    int32_t plant_population;
    int32_t max_num_plants;
    ReaperIOKillAnimalFn
        kill_animal;
    ReaperIOKillPlantFn
        kill_plant;
    ReaperIOServiceSongFn service_song;
} ReaperIO;
static inline void ReaperIO_init(ReaperIO *self) {
    memset(self, 0, sizeof *self);
}
void reaper(ReaperIO *io, SimRng *rng);

// =====================================================================
// Session 7: daily-block bodies (notes/daily_bodies_session7.md).
// Disaster scheduling/bodies, soil/climate, census dispatch bodies,
// _AutoSpeciate decision logic.  All RNG draws, gates, scan orders
// and in-place update semantics follow the Ghidra decompilation;
// UI/dialog/song/tile effects are hooks (null = no-op, never faked
// simulation).  Original bugs are labelled BUG-PRESERVED.
// =====================================================================

typedef struct {
    uint8_t* (*fn)(void *ctx, int32_t cell);
    void *ctx;
} DailyWorldIOFindAnimalFn;
typedef struct {
    uint8_t* (*fn)(void *ctx, int32_t cell);
    void *ctx;
} DailyWorldIOFindPlantFn;
typedef struct {
    uint8_t* (*fn)(void *ctx, uint8_t* member);
    void *ctx;
} DailyWorldIOInnerOfFn;
typedef struct {
    uint8_t* (*fn)(void *ctx, uint8_t* proto);
    void *ctx;
} DailyWorldIOProtoInnerOfFn;
typedef struct {
    void (*fn)(void *ctx, bool is_animal, int16_t species, int32_t cell);
    void *ctx;
} DailyWorldIOKillOrgotFn;
typedef struct {
    int32_t (*fn)(void *ctx, int32_t cell);
    void *ctx;
} DailyWorldIOPlantWeightFn;
typedef struct {
    void (*fn)(void *ctx, int32_t from, int32_t to);
    void *ctx;
} DailyWorldIOMovePlantCellFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* member, int32_t from, int32_t to);
    void *ctx;
} DailyWorldIOMoveAnimalCellFn;
typedef struct {
    int16_t (*fn)(void *ctx, bool is_animal, int16_t src);
    void *ctx;
} DailyWorldIOCopySpeciesFn;
typedef struct {
    void (*fn)(void *ctx, bool is_animal, int16_t index);
    void *ctx;
} DailyWorldIODeleteSpeciesFn;
typedef struct {
    void (*fn)(void *ctx, bool is_animal, uint8_t* member, int32_t cell, int16_t from, int16_t to);
    void *ctx;
} DailyWorldIOChangeSpeciesFn;
typedef struct {
    uint8_t* (*fn)(void *ctx, bool is_animal, int16_t species, int32_t cell, int32_t x, int32_t y);
    void *ctx;
} DailyWorldIOAddOneFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* member);
    void *ctx;
} ForEachMemberMemberFn;
typedef struct {
    void (*fn)(void *ctx, bool is_animal, int16_t species, ForEachMemberMemberFn member_fn);
    void *ctx;
} DailyWorldIOForEachMemberFn;
typedef struct {
    int32_t (*fn)(void *ctx, uint8_t* member);
    void *ctx;
} DailyWorldIOMemberCellFn;
typedef struct {
    void (*fn)(void *ctx, bool big);
    void *ctx;
} DailyWorldIODrawCraterFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} DailyWorldIOSmoothMountainsFn;
typedef struct {
    void (*fn)(void *ctx, int16_t);
    void *ctx;
} DailyWorldIOShowDisasterDialogFn;
typedef struct {
    void (*fn)(void *ctx, int16_t news_index, int16_t event);
    void *ctx;
} DailyWorldIODisasterOverFn;
typedef struct {
    void (*fn)(void *ctx, int16_t);
    void *ctx;
} DailyWorldIOBeginSongFn;
typedef struct {
    void (*fn)(void *ctx, int16_t);
    void *ctx;
} DailyWorldIOPlaySoundFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} DailyWorldIOServiceSongFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t species, int16_t kind, int16_t event);
    void *ctx;
} DailyWorldIORecordHistoryHookFn;
typedef struct {
    bool (*fn)(void *ctx, int16_t window_id);
    void *ctx;
} DailyWorldIOCensusWindowOpenFn;
typedef struct {
    void (*fn)(void *ctx, int16_t window_id);
    void *ctx;
} DailyWorldIOCensusUpdateWindowFn;
typedef struct {
    uint8_t* (*fn)(void *ctx, bool is_animal, int16_t index,
                   const char *name);
    void *ctx;
} DailyWorldIOInitializeSpeciesFn;
typedef struct {
    void (*fn)(void *ctx, bool is_animal, int16_t index,
               uint8_t* proto);
    void *ctx;
} DailyWorldIOFreeOneSpeciesFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* proto, bool is_animal,
               bool daily, uint8_t index);
    void *ctx;
} DailyWorldIODumpSpeciesDataFn;
typedef struct {
    void (*fn)(void *ctx, bool is_animal, uint8_t* genes,
               uint8_t radiation);
    void *ctx;
} DailyWorldIOMutateGenomeFn;
typedef struct {
    void (*fn)(void *ctx, bool is_animal, uint8_t* parent_a,
               uint8_t* parent_b, uint8_t* dst, uint8_t* dst_inner);
    void *ctx;
} DailyWorldIOCombineGenomesFn;
typedef struct {
    void (*fn)(void *ctx, bool is_animal, int16_t index,
               uint8_t* proto);
    void *ctx;
} DailyWorldIOSpeciesIconFn;
struct CensusBufferRegistry;
/* Presentation default-hook log (session 11): counts and last
 * codes for dialog/news/song/sound/census-window hooks when
 * daily_install_default_owner_hooks() installs them.  Headless
 * presentation is otherwise a faithful no-op (service song is
 * a retf stub in the original). */
typedef struct DailyPresentationLog {
    int32_t disaster_dialogs;
    int16_t last_disaster_dialog;
    int32_t disaster_over_news;
    int16_t last_news_index;
    int16_t last_news_event;
    int32_t songs_begun;
    int16_t last_song;
    int32_t sounds_played;
    int16_t last_sound;
    int32_t service_songs;
    int32_t census_window_updates;
    int16_t last_census_window;
    int32_t general_dialogs; /* census-alloc failure dialog */
    /* Session 27: per-event code rings (index counter % 16) so
     * the consumer fires every event, not only the last. */
    int16_t dialog_queue[16];
    int16_t news_queue[16];
    int16_t news_event_queue[16];
    int16_t song_queue[16];
    int16_t sound_queue[16];
    int16_t census_queue[16];
    bool census_windows_open; /* census_window_open default */
} DailyPresentationLog;
static inline void DailyPresentationLog_init(
    DailyPresentationLog *self) {
    memset(self, 0, sizeof *self);
    self->last_disaster_dialog = -1;
    self->last_news_index = -1;
    self->last_song = -1;
    self->last_sound = -1;
    self->last_census_window = -1;
}

// World-shaped IO for the lifted bodies.  Layers are the .LIF
// layers (pres == cellHi1 == _gPresPtr).  zoo/leaf proto pointers
// may be null past the live species count; the arrays are refreshed
// by the caller when species are created/deleted via callbacks.
typedef struct DailyWorldIO {
    /* state/rng/weather are borrowed; assign after DailyWorldIO_init. */
    SimState *state;
    SimRng *rng;
    WeatherFactors *weather;
    uint8_t* cell_lo;
    uint8_t* pres;
    uint8_t* plant_cell;
    uint8_t* animal_cell;
    int32_t cols;
    int32_t rows;
    int32_t num_cells;
    DailyProtoArray zoo;
    DailyProtoArray leaf;
    BioGameState* bio;
    bool history_enabled;

    // Member lookup (original _FindAnimalOrgotAtCell / plant ptrs).
    DailyWorldIOFindAnimalFn find_animal;
    DailyWorldIOFindPlantFn find_plant;
    DailyWorldIOInnerOfFn inner_of;
    DailyWorldIOProtoInnerOfFn proto_inner_of;
    // Kill with death cause 5 (fire/dozer/reaper): owner does
    // _DeathInSpecies (plants only when stage bits nonzero, as at
    // the original call sites) + _KillOffOrgotWithCellStuff(1,1).
    DailyWorldIOKillOrgotFn
        kill_orgot;
    // _GetTheRealWeight of the plant at cell, 0 when plant_cell
    // has no occupied/staged plant there (soil/climate gate).
    DailyWorldIOPlantWeightFn plant_weight;
    // Teleport moves: owner updates member cell bookkeeping
    // (plant_member_cell / animal inner x,y + cell index).  The
    // cell-layer bytes are moved by teleport_disaster itself.
    DailyWorldIOMovePlantCellFn
        move_plant_cell;
    DailyWorldIOMoveAnimalCellFn
        move_animal_cell;
    // Species management for _AutoSpeciate/_Populate (owner model
    // operations; see notes for what is approximated).
    // copy_species: create proto slot copying src (index byte,
    // generation+1, pop 0), bump species count, return new index
    // or -1.  Must refresh io.zoo/io.leaf entries it creates.
    DailyWorldIOCopySpeciesFn
        copy_species;
    DailyWorldIODeleteSpeciesFn
        delete_species;
    // change_species: move one member to another species
    // (_ChangeTheSpecies observable core: proto pops, cell byte).
    DailyWorldIOChangeSpeciesFn
        change_species;
    // add_one: _AddOneToPopulation core at (x,y); returns member
    // or NULL.  populate() below drives placement/RNG.
    DailyWorldIOAddOneFn
        add_one;
    // Iterate live+dead member slots of one species in original
    // block order; callback may change the member's species.
    DailyWorldIOForEachMemberFn
        for_each_member;
    DailyWorldIOMemberCellFn member_cell;
    // Comet hook: when set, overrides the lifted _DrawCrater
    // body (session 9); null = lifted body runs.
    // smooth_mountains, when set, overrides the lifted
    // _SmoothTheMountains(0x10) body (session 8); null = lifted.
    DailyWorldIODrawCraterFn draw_crater;
    DailyWorldIOSmoothMountainsFn smooth_mountains;
    // UI/sound/history hooks.  Codes are the original arguments:
    // disaster dialog string index, news-flash index + history
    // event, song/sound resource offsets (see .cpp comments).
    DailyWorldIOShowDisasterDialogFn show_disaster_dialog;
    DailyWorldIODisasterOverFn
        disaster_over;
    DailyWorldIOBeginSongFn begin_song;
    DailyWorldIOPlaySoundFn play_sound;
    DailyWorldIOServiceSongFn service_song;
    DailyWorldIORecordHistoryHookFn
        record_history_hook;
    // Census windows: original bodies are _win_IsWinOpen-gated;
    // headless owner returns false and they are faithful no-ops.
    DailyWorldIOCensusWindowOpenFn census_window_open;
    DailyWorldIOCensusUpdateWindowFn census_update_window;
    // Session 10: census dynamic-stat buffers (proto+0x148..
    // 0x184 far pointers in the original; see CensusStatsBuffer
    // below), species (re)initialisation for _ScrambleExtinct-
    // Species/_Randomize*Species, and the remaining precise
    // hooks those bodies need.  All null = documented no-op /
    // skipped sub-step, never faked simulation.
    CensusBufferFn census_buffer;
    // _InitializeSpecies owner core: create or reuse slot
    // `index`, freeing its old members, zeroing the proto,
    // running initialize_species_core(), refreshing
    // io.zoo/io.leaf, and returning the proto (NULL on
    // failure).  Name is the 16-byte sprintf result.
    DailyWorldIOInitializeSpeciesFn initialize_species;
    // _FreeOneSpecies (scenario-5 yearly stats tail).
    DailyWorldIOFreeOneSpeciesFn free_one_species;
    // _gDumpSpeciesData override, called when data_log_on
    // is set; null = daily_data_log_species_data() below
    // (recovered formats when dump_tables is loaded).
    DailyWorldIODumpSpeciesDataFn dump_species_data;
    // _MutatePlantGenome (10-byte pollen genes) /
    // _MutateAnimalGenome (34-byte genes-only struct).
    DailyWorldIOMutateGenomeFn mutate_genome;
    // _CombinePlantGenomes (parent_a/parent_b/dst are 10-byte
    // pollen structs, dst_inner null; dst is then copied into
    // the new proto) / _CombineParentsGenomes (parent_a is the
    // first parent proto, parent_b the mutated 34-byte
    // genes-only struct of the second parent, dst the new
    // proto, dst_inner its inner).  Session 11: null hook =
    // genome.c GA bodies run by default in randomize.
    DailyWorldIOCombineGenomesFn combine_genomes;
    // Tile copy/flip + _GetIconCommonColor after randomize
    // sets proto+0x3e6 (tile base) and proto+0x3f3 (icon id);
    // owner sets proto+0x3ea/0x3eb.  Presentation only.
    // Session 11: null hook + tile_bank = library install.
    DailyWorldIOSpeciesIconFn species_icon;
    // _gAnimalDiversity 14:0xdd94 (4 move rows x 6 food cols),
    // _gPlantDiversity 14:0xddd2 (8x8), _gAnimalMoveDiversity
    // 14:0xd316, _gAnimalFoodDiversity 14:0xb496.  Recomputed
    // by get_animal/plant_diversity_stats(); stored here
    // because SimState has no fields for them (the census
    // diversity window reads them between evaluations).
    int16_t animal_diversity[4][6];
    int16_t plant_diversity[8][8];
    int16_t animal_move_diversity[4];
    int16_t animal_food_diversity[6];
    // _UpdateEvaluation outputs (DGROUP seg15 0x74f2 score,
    // 0x7500 percent change); gLastScore itself is in SimState.
    int32_t evaluation_score;
    int32_t evaluation_pct_change;
    // Evaluation picture group counts ds:0x74aa + 4*i (18
    // dwords) and picture visibility words ds:0x748a + 2*i
    // (16 words, objects 0x1503..0x1512), filled by
    // evaluation_group_counts (10:0xea1e, session 51).
    int32_t eval_values[18];
    int16_t eval_visible[16];
    // Evaluation status-phrase table-1020 ptr index
    // (DGROUP ds:0x74f6), filled by the 10:0xe1be producer
    // inside update_evaluation (session 55).
    int16_t eval_status_ptr;
    // _gLeafMutantNum 14:0xa912 / _gMeatMutantNum 14:0xb338
    // (dwords, not in SimState; wrap at 0x5f5e0ff in randomize).
    int32_t leaf_mutant_num;
    int32_t meat_mutant_num;
    // Data-log enable word DGROUP 0xbdda (_GetSpeciesStatsDay
    // dump gate); owner sets it when a data log is open.
    bool data_log_on;
    // Session 11 owner-hook defaults (notes/session11_biolab.md).
    // Raw tile bank (128 B/tile, e.g. TileSet.tiles.data) for
    // species-icon install/common colour/_ModifyIcons; null =
    // icon presentation skipped, common bytes left unchanged.
    uint8_t *tile_bank;
    int32_t tile_bank_tiles;
    // Opt-in fix for the _ChangeTileColor arg-ignore bug;
    // false (default) is faithful 1:1 (no recolour).
    bool fix_icon_recolour;
    // Census registry for initialize/free alloc/free of dynamic
    // stats; borrowed, owner keeps it alive.  The resolver
    // above should point at the same registry.
    struct CensusBufferRegistry *census_registry;
    // Data-log sink; borrowed FILE* (DumpDataLog owns it).
    // data_log_options is the original 24-bit option word
    // (seg14:0xc978..0xc97a; DUMP_OPT_* in dump.h: DATA
    // 0x800, YEAR 0x1000, DELE 0x2000, CREA 0x4000, ...),
    // default DUMP_OPT_ALL from DailyWorldIO_init.  The
    // value 0 is a legacy sentinel for owners that have not
    // modelled options yet (World's uint16 field defaults
    // to it): it is read as DUMP_OPT_ALL, so an explicit
    // all-off word is not representable here -- use
    // data_log_on=false for that.  dump_tables /
    // dump_history_texts are borrowed (DumpDataLog owns
    // them); with dump_tables set, species/history/populate
    // records use the recovered WINGALF formats, without
    // them only the reconstructed species fallback below
    // runs (documented, labelled in its output).
    // dump_year/day/time_of_day are the record timestamp
    // (_gYear 14:0xb41a, _gDay 14:0xa948, _gTimeOfDay
    // 14:0xa924); when io->state is set they are refreshed
    // from SimState at every record, so owners normally
    // never set them directly.
    FILE *data_log_file;
    uint32_t data_log_options;
    const DumpTables *dump_tables;
    const DumpStringTable *dump_history_texts;
    int32_t dump_year;
    int32_t dump_day;
    int32_t dump_time_of_day;
    DailyPresentationLog presentation;
    // Owned proto/inner storage for the default
    // initialize_species hook ([0]=zoo, [1]=leaf).  Only used
    // after daily_install_default_owner_hooks(); freeing is
    // daily_free_owned_species_storage().  World supplies its
    // own World-backed initialize hook (session 12) and never
    // touches these.
    uint8_t *owned_proto[2][32];
    uint8_t *owned_inner[2][32];
    bool default_owner_storage;
} DailyWorldIO;
static inline void DailyWorldIO_init(DailyWorldIO *self) {
    memset(self, 0, sizeof *self);
    self->data_log_options = DUMP_OPT_ALL;
    DailyPresentationLog_init(&self->presentation);
}

// Disaster bodies (SIMONE_MOD segment 2 unless noted).
void do_drought(DailyWorldIO *io);    // _DoDrought 2:0x2540
void end_drought(DailyWorldIO *io);   // _EndDrought 2:0x2980
void do_flood(DailyWorldIO *io);      // _DoFlood 2:0x3140
void end_flood(DailyWorldIO *io);     // _EndFlood 2:0x34e6
void end_the_plague(DailyWorldIO *io);  // _EndThePlague 2:0x4a9e
void end_the_std(DailyWorldIO *io);     // _EndTheSTD 2:0x4cc2
void start_the_plague(DailyWorldIO *io);  // _StartThePlague 2:0x4962
void start_the_std(DailyWorldIO *io);     // _StartTheSTD 2:0x4ba0
void start_drought(DailyWorldIO *io);   // _StartDrought 2:0x232a
void start_flood(DailyWorldIO *io);     // _StartFlood 2:0x2e9a
void start_a_fire(DailyWorldIO *io, int32_t count);  // 2:0x3a56
void do_fire(DailyWorldIO *io);       // _DoFire 2:0x3bf0 (per Dawdle)
void do_fire_cell(DailyWorldIO *io, int32_t cell);  // 2:0x3df6
void daily_check_if_fire_out(DailyWorldIO *io);  // 2:0x3d2c
void do_dozer(DailyWorldIO *io);      // _DoDozer 2:0x55a8 (per Dawdle)
void do_comet_strike(DailyWorldIO *io);   // 2:0x0000
void teleport_disaster(DailyWorldIO *io); // 2:0x4f2a
// _DrawCrater 2:0x02ec (session 9): one crater disc.  The
// _DoCometStrike argument (0/1) is never read by the original
// (no [bp+6] access in the disassembly), so big is accepted
// and ignored.  Size class from gWorldSize + QRandom; inset/
// interior tables are the seg15 const bytes at 0x10..0xa0
// (loader_view-verified).  Rim cells: pres level 8, cellLo
// water bits set unless (first QRandom & 3) == 0 (disassembly
// cmp/sbb/neg; Ghidra inverts this), Random&0x7f < 2 sets
// pres low bits 3.  Interior cells: pres level
// (QRandom&0x38)+0x38, cellLo water bits cleared.  Both kill
// plant (death recorded only when stage bits 0x60 set, via
// kill_orgot) and animal occupants, cause 5.  Unknown
// gWorldSize leaves the size class uninitialised in the
// original; the port defines class 0 (no extra QRandom draw).
void draw_crater(DailyWorldIO *io, bool big);
// Menu-disaster bodies (session 9, _DoCommandB call sites):
// _EndOfFlood 2:0x3a0a / _EndOfDrought 2:0x2922 are the menu
// "off" bodies, distinct from the daily _EndFlood/_EndDrought
// walks: they arm the ending phase (gEndingFlood/Drought=1),
// clear auto + in-progress, and drought restores rain +8/+1.
// _StartDozer 2:0x53e6 picks a dry cell (QRandom &
// (numCells-1), up to numCells tries; failure = disaster_over
// news 10 event 0 and gPoacherInProgress=0), else song 4,
// dialog 5, history 0x12, gDozerDir = QRandom&7.
// _EndDozer 2:0x5532: disaster_over news 9 event 0x13, clears
// gPoacherInProgress + gAutoPoacherDisaster.
// _ExtinguishFires 2:0x463e: every pres-low-bits==6 cell, in
// cell order: erosion roll (QRandom&3)==0 raises cellLo
// moisture bits 0x38 by 8 (capped), staged plant killed
// cause 5; then disaster_over news 4 event 0x11, clears
// gAutoFireDisaster, sets both draw flags.  (gFireInProgress
// is cleared by the menu toggle, not here.)
void daily_end_of_flood(DailyWorldIO *io);
void daily_end_of_drought(DailyWorldIO *io);
void start_dozer(DailyWorldIO *io);
void end_dozer(DailyWorldIO *io);
void extinguish_fires(DailyWorldIO *io);
void generate_disaster(DailyWorldIO *io); // _GenerateDisaster 2:0x5c4a
void end_auto_disasters(DailyWorldIO *io);  // 2:0x6a4c
// _StartHeatWave/_StartColdWave/_EndHeatWave/_EndColdWave bodies
// (also inlined in _GenerateDisaster/_EndAutoDisasters).
void daily_start_heat_wave(DailyWorldIO *io);
void daily_start_cold_wave(DailyWorldIO *io);
void daily_end_heat_wave(DailyWorldIO *io);
void daily_end_cold_wave(DailyWorldIO *io);

// Soil/climate (SIMTWO_MOD segment 3).
void soil_sim(DailyWorldIO *io);     // _SoilSim 3:0x0aea
void climate_sim(DailyWorldIO *io);  // _ClimateSim 3:0x1bf8
// _SmoothTheMoisture 3:0xd03c: passes over cell_lo bits 0x38 with
// buffer-swap semantics (unvisited cells keep scratch contents;
// scratch starts zeroed -- QAllocMemNamed zeroing is assumed, see
// notes).  draw hook stands in for _DrawWorldBuildGeneration.
void smooth_the_moisture(DailyWorldIO *io, int32_t passes,
                         bool draw);

// Census: _UpdateCensusAndEvalData bodies.  All but Evaluation are
// window-gated UI redraws; Evaluation's score computation is
// lifted (update_evaluation, session 10) and runs by default,
// with evaluation_hook overriding it when set.
void update_census_bodies(DailyWorldIO *io,
                          const CensusHooks *evaluation_hook);

// _CollectGarbage 4:0x5a4c pure core: leading all-dead member
// blocks are freed; proto capacity (proto+0 dword) drops by their
// slot counts.  blocks = (slot_count, any_alive) in list order.
// Returns slots freed.  Stops at the first block with a live
// member, exactly as the original.
typedef struct CollectGarbageBlock {
    int32_t first;   /* slot_count */
    bool second;     /* any_alive */
} CollectGarbageBlock;
typedef struct {
    CollectGarbageBlock *data;
    size_t size, cap;
} CollectGarbageBlocks;
static inline void CollectGarbageBlocks_init(CollectGarbageBlocks *self) {
    SL_VEC_INIT(*self);
}
static inline void CollectGarbageBlocks_free(CollectGarbageBlocks *self) {
    SL_VEC_FREE(*self);
}
int32_t collect_garbage(uint8_t *proto,
                        const CollectGarbageBlocks *blocks);

// _Populate 7:0x1078 placement core (grouping/placement globals
// already set by caller): tries count*25 (min 50) placements.
// Returns number added; also adds to gTotalNumPopulated.
int32_t populate(DailyWorldIO *io, int32_t count,
                      bool is_animal, int16_t species);

// _AutoSpeciate 4:0x72be + _AutoSpeciateAnimal 4:0x734c +
// _AutoSpeciatePlant 4:0x7772 decision logic.  member is the
// divergent orgot, species its proto.  Returns true when a new
// species was created (original return 1), false when the member
// was reassigned to an existing species or creation was refused.
bool auto_speciate(DailyWorldIO *io, uint8_t* member,
                   uint8_t* species);

// _SmoothTheMountains 3:0xa91a (839 B, session 8): 20 double-
// buffered passes over pres.  Only cells whose mountain level
// (pres & 0x78) is exactly 8 are candidates; let m be the max
// level among the cell (8) and its 4 neighbours (out-of-grid
// neighbours skipped, as the original's row/col bound checks do).
// If (char)m <= threshold the cell copies unchanged (no RNG).
// Else QRandom()&0xf: 0 -> level m+8 (unchanged copy if m > 0x77),
// 1..7 -> m-8, 8..13 -> m-0x10 when m > 0x10 else m-8, 14..15 ->
// unchanged copy.  A changed cell writes (pres & 0x87) | level to
// the next buffer and sets cell_lo = (cell_lo | 4) & 0x3f.  All
// other cells copy pres verbatim.  _DrawWorldBuildGeneration /
// _SZ_ServiceSong per pass are UI hooks (service_song).  Callers:
// _DoCometStrike threshold 0x10, _BuildAWorld threshold 8.
void smooth_the_mountains(DailyWorldIO *io, int32_t threshold);

// _DirtyLog64x 5:0x7670 (625 B, session 8): 64*log2(value)
// approximation.  e = floor(log2(value)) (0 for value 0/1);
// q = ((0xffffffffu << (e+5)) + (value << 5)) / (1u << e) in
// 32-bit unsigned arithmetic (the original's shift loops wrap
// identically); result = (kTable[q] >> 1) + e*64, table = 32
// words at seg15:0x2ee.  Used by _GetEcoScoreDay/_UpdateEvaluation
// (both still hooks; this pure core is lifted for them).
int32_t dirty_log64x(uint32_t value);


// =====================================================================
// Session 10: remaining daily hooks (notes/session10_daily.md).
// _ScrambleExtinctSpecies, _DoPopulation2Protoype + gene pools,
// _GetSpeciesStatsDay + census buffers, evaluation score.
// =====================================================================

// ---- Census dynamic-stat buffers ----------------------------------
// _AllocStatStorage 3:0x5214: one 0x44c-byte block per species,
// 14 byte arrays of 50 (yearly proto+0x148..0x160, daily
// +0x164..0x17c) and 2 dword arrays of 50 (yearly +0x180, daily
// +0x184), at the block offsets in census_buffer_offset().
// Allocation failure in the original clears gAllStatsOn.
enum { kCensusStatsBufferSize = 0x44c };
typedef struct CensusStatsBuffer {
    uint8_t bytes[kCensusStatsBufferSize];
} CensusStatsBuffer;
// Block offset for a proto pointer field (0x148..0x184 step 4),
// or -1 when the field is not a census buffer pointer.
int32_t census_buffer_offset(size_t proto_offset);
// Owner-side registry mapping proto pointers to buffers, with a
// CensusBufferFn-compatible resolver (census_buffer_resolve).
// Buffers persist across days, so the World owner must own one
// of these (integration note in notes/session10_daily.md);
// daily.c only borrows it through the resolver.
typedef struct CensusBufferRegistry {
    uint8_t *zoo_proto[32];
    uint8_t *leaf_proto[32];
    CensusStatsBuffer *zoo[32];
    CensusStatsBuffer *leaf[32];
} CensusBufferRegistry;
static inline void CensusBufferRegistry_init(
    CensusBufferRegistry *self) {
    memset(self, 0, sizeof *self);
}
// Free every buffer and re-init (safe on an init'd registry).
void CensusBufferRegistry_free(CensusBufferRegistry *self);
// _AllocStatStorage for one slot (allocates + zeroes; an
// existing buffer is kept).  Returns false on allocation
// failure (original then clears gAllStatsOn and frees all).
bool census_buffer_alloc(CensusBufferRegistry *reg, bool is_animal,
                         int16_t index, uint8_t *proto);
// _AllocAllStatStorage: every non-null proto, zoo then leaf per
// index.  On failure all buffers are freed (_FreeUpDynamicStats
// per species) and false is returned; the caller clears
// gAllStatsOn and shows the dialog (presentation).
bool census_buffer_alloc_all(CensusBufferRegistry *reg,
                             const DailyProtoArray *zoo,
                             const DailyProtoArray *leaf);
// _ClearOutDynamicStats / _ClearOutAllDynamicStats (the latter
// is gated on gAllStatsOn in the original; caller checks).
void census_buffer_clear(CensusBufferRegistry *reg, bool is_animal,
                         int16_t index);
void census_buffer_clear_all(CensusBufferRegistry *reg);
// _FreeUpDynamicStats for one slot.
void census_buffer_free_one(CensusBufferRegistry *reg,
                            bool is_animal, int16_t index);
// CensusBufferFn resolver: ctx is a CensusBufferRegistry*.
uint8_t *census_buffer_resolve(void *ctx, uint8_t *proto,
                               size_t proto_offset);

// ---- Species stats / diversity / evaluation -----------------------
// _GetSpeciesStatsDay 3:0x581e: per-member averages into the
// census buffers at `index` (kind 0 animal / 1 plant, daily
// 1 daily / 0 yearly, matching SpeciesStatsDayFn).  Snapshot
// divisor is the proto word at +0x2b4/+0x188[index] (caller
// guarantees nonzero).  Buffer writes are skipped when the
// resolver returns null (documented deviation: the original
// dereferences the far pointers unconditionally).  Yearly tail
// records history events 0x1a..0x1f and, in scenario 5, calls
// the free_one_species hook.  No RNG draws.
void get_species_stats_day(DailyWorldIO *io, uint8_t *proto,
                           int16_t kind, int16_t daily,
                           uint8_t index);
// SpeciesStatsDayFn adapter: ctx is a DailyWorldIO*.
void daily_species_stats_day_cb(void *ctx, uint8_t *proto,
                                int16_t kind, int16_t daily,
                                uint8_t index);
// _HistoryMessagePresent 10:0xd980 (76 B): scan the first
// min(count,200) history entries for (event, species byte).
bool history_message_present(const BioGameState *bio,
                             uint8_t event, uint8_t species,
                             uint16_t count);
// _GetAnimalDiversityStats 3:0x6e72 (851 B) /
// _GetPlantDiversityStats 3:0x7290 (339 B): recompute the
// diversity tables in io from live members.  Animal rows are
// move bits member+0x24 (4,1,2,8 in row order), columns food
// bits inner+0x28 (0x80,0x10,0x20,0x04,0x40,0x08); plant rows
// are member+0x22 stage/seed classes, columns the
// _CheckPlantDivSeedNect seed/nectar classes.  No RNG draws
// (_SZ_ServiceSong is a retf stub, see notes).
void get_animal_diversity_stats(DailyWorldIO *io);
void get_plant_diversity_stats(DailyWorldIO *io);
// _GetEcoScoreDay 3:0x74d6 (1,408 B) / _GetEcoScoreYear
// 3:0x7a58 (1,404 B): offset selects the snapshot slot
// (index = proto[0x3e1 or 0x3e0] + offset + 1, wrapped at 50;
// _UpdateEvaluation passes 0x31 for today, 0x30 for the
// previous slot).  Reads census buffers only when gAllStatsOn;
// a null resolver then reads zeroes (deviation, as above).
// No RNG draws.  32-bit wrap/divide semantics preserved.
int32_t get_eco_score_day(DailyWorldIO *io, int16_t offset);
int32_t get_eco_score_year(DailyWorldIO *io, int16_t offset);
// _UpdateEvaluation 10:0xd9de (1,011 B) score core: diversity
// stats, nonzero-cell counts, eco score x gScoreFactor x
// (4*animal + plant nonzero) >> 6, x ((dirty_log64x(gYear)
// >> 6) + 1); percent change vs gLastScore (x300 / gLastScore,
// 0 when gLastScore is 0), then gLastScore = score.  redraw
// (param_1) gates only the window redraw; previous (param_2)
// selects the previous snapshot slot.  Window-object state
// updates are presentation (census_update_window hook with
// window id 0x1500 when redraw and the window is open).
void update_evaluation(DailyWorldIO *io, int16_t redraw,
                       int16_t previous);
// 10:0xea1e (called by _UpdateEvaluation after the diversity
// stats): fill eval_values[18] (ds:0x74aa) and eval_visible[16]
// (ds:0x748a) from the plant diversity table (8x8), animal
// move diversity (4) and animal food diversity (6).  A
// picture is visible only when its count exceeds 1; some
// counts gate a second picture.  Original quirks preserved:
// eval_values[1] sums plant row 1 twice, and the gated
// counts (9, 14, 16) stay zero unless their gate count
// exceeds 1.  Returns whether visibility changed vs the
// incoming eval_visible (the original's return value).
bool evaluation_group_counts(int16_t plant[8][8],
                             int16_t move_div[4],
                             int16_t food_div[6],
                             int32_t values[18],
                             int16_t visible[16]);
// 10:0xe1be (called by _UpdateEvaluation at 10:0xdd8b, after
// the score/visibility and before the 10:0xef70 draw helper;
// session 55): Evaluation status-phrase producer.  It sums
// per-species census bytes/words over the live animal protos
// (seg14 0xd638, proto dword+4 != 0) and plant protos (seg14
// 0xd76e, dword+4 != dword+8), only for protos whose census
// buffer pointer dword+0x148 is non-null, indexed by
// proto[0x3e1] (bytes) and proto[0x3e0] (words), then sets
// two 16-bit flag words: "bad" (di) and "good" (si, seeded
// 0x100).  Averages are unsigned dword divisions by the
// species count.  Selection: no bad flags -> pick a good
// phrase; bad flags -> 25% (_Random() & 0x7f < 0x20) pick
// good anyway, unless good == 0x40 exactly, which always
// picks bad.  The pick scans cyclically from _QRandom() & 0xf
// for the first set bit.  Bad bits 0..13 map to table-1020
// ptr45..55,66,74,75; bad bits 14/15 (no animals/plants)
// have NO case and leave ds:0x74f6 unchanged (preserved).
// Good bits 0..15 map to ptr56..64,67..73.  Consumes one
// _Random (only on the bad path with good != 0x40) plus one
// _QRandom per call, from the shared stream, as the original.
typedef struct EvaluationStatusInputs {
    uint32_t animal_species;  // live animal protos counted
    uint32_t plant_species;   // live plant protos counted
    // Byte sums at proto census buffers, index proto[0x3e1].
    uint32_t animal_byte_174, animal_byte_178, animal_byte_17c;
    uint32_t animal_byte_168, animal_byte_164;
    uint32_t plant_byte_174, plant_byte_178, plant_byte_17c;
    uint32_t plant_byte_168, plant_byte_164;
    // Word sums at proto+0x250 / proto+0x1ec, index proto[0x3e0].
    uint32_t animal_word_250, animal_word_1ec;
    uint32_t plant_word_250, plant_word_1ec;
    uint32_t animal_max_pop;   // max proto dword+4 (animals)
    uint32_t plant_max_diff;   // max dword+4 - dword+8 (plants)
    uint32_t animal_population;  // _gAnimalPopulation
    uint32_t plant_population;   // _gPlantPopulation
    uint32_t animal_nz;  // ds:0x74f8 nonzero animal diversity
    uint32_t plant_nz;   // ds:0x74fc nonzero plant diversity
    uint32_t score;      // ds:0x74f2
    uint32_t score_factor;  // _gScoreFactor
} EvaluationStatusInputs;
void evaluation_status_flags(const EvaluationStatusInputs *in,
                             uint16_t *bad, uint16_t *good);
int16_t evaluation_status_pick(uint16_t bad, uint16_t good,
                               SimRng *rng, int16_t previous);
int16_t evaluation_status_ptr(const EvaluationStatusInputs *in,
                              SimRng *rng, int16_t previous);

// ---- Population -> prototype --------------------------------------
// _GetSingleContinueSpeciesGenePool 3:0x678a (563 B) /
// _GetSingleDiscreteSpeciesGenePool 3:0x6a12 (1,075 B): fill a
// 64-entry word pool from the species' live members (plants
// exclude seed-bit members).  kind: 0 animal, 1 plant (the
// original param_2).  gene is the original 1-based gene id.
// Service-song per member block is the retf stub (no-op).
void daily_continue_gene_pool(DailyWorldIO *io, uint8_t *proto,
                              int16_t kind, int16_t gene,
                              uint16_t pool[64]);
void daily_discrete_gene_pool(DailyWorldIO *io, uint8_t *proto,
                              int16_t kind, int16_t gene,
                              uint16_t pool[64]);
// _GetSingleContinue/DiscreteSpeciesGeneMax 3:0x66f2/0x673e
// (76 B each): first index holding the pool maximum, or -1
// when every entry is 0 (strict >).
int16_t daily_continue_gene_max(DailyWorldIO *io, uint8_t *proto,
                                int16_t kind, int16_t gene,
                                uint16_t pool[64]);
int16_t daily_discrete_gene_max(DailyWorldIO *io, uint8_t *proto,
                                int16_t kind, int16_t gene,
                                uint16_t pool[64]);
// _DoPopulation2Protoype 4:0x5e54 (3,298 B): rewrite the proto
// genome (proto+0x28 record + proto inner) from the population
// gene pools.  QRandom draws in original gene order (only for
// genes whose pool maximum exists, plus the discrete-9 and
// preference-list fallbacks).  Original assignment-instead-of-
// OR bugs at proto+0x4b/+0x4c are preserved and labelled.
void do_population2_prototype(DailyWorldIO *io, uint8_t *proto,
                              bool is_animal);
// _AdjustAllSpeciesProto with both callees lifted: pop2proto
// per populated species, then _TouchUpMutantGenes in
// scenario 5.  Suitable for DailyHooks.adjust_all_species_proto
// via make_daily_hooks (ctx is the DailyWorldIO).
void daily_adjust_all_species_proto(DailyWorldIO *io);

// ---- Scramble extinct species -------------------------------------
// _InitializeOrgotGenome 2:0xd954 (1,513 B) + _SetRandomState
// 2:0xe968 (702 B) observable core for a proto genome record
// (proto+0x28) and its inner (null for plants).  QRandom /
// Random draw order preserved.  _SetCommonState tail: plant
// weight words use stage 0 (no cell), animal tail as lifted.
void initialize_orgot_genome(DailyWorldIO *io, uint8_t *proto,
                             uint8_t *proto_inner, bool is_animal);
// _SetRandomState 2:0xe968 member form (_AddOneToPopulation
// 9:0x1927): random age/energy/gender state for a newly
// placed member; inner required for animals, null for
// plants; layers/cell feed the _SetCommonState tail.
void set_random_state_member(DailyWorldIO *io, uint8_t *member,
                             uint8_t *inner, bool is_animal,
                             int32_t cell,
                             const struct CellLayers *layers);
// _InitializeSpecies 4:0x47de (692 B) core on an existing,
// already-zeroed proto (owner frees old members / allocates
// the slot / allocates census buffers): icon tile base (+ plant
// picture QRand draws), generation/index fields, name copy,
// _BringOrgotToLife observable state, genome init, scenario-5
// touch-up, _MakeSpeciesConsistent, threshold bytes.  Icon
// common colour is the species_icon hook's job (presentation).
void initialize_species_core(DailyWorldIO *io, uint8_t *proto,
                             uint8_t *proto_inner, bool is_animal,
                             int16_t index, const char *name);
// _RandomizePlantSpecies 4:0x8fd2 (1,159 B) /
// _RandomizeAnimalSpecies 4:0x945c (1,234 B): name
// "P<year>.<index+1>" / "A<year>.<index+1>", initialize via
// owner hook, 42/101 chance to keep the fresh genome, else
// mix two live parents (mutate/combine hooks; GA bodies
// unlifted), unique icon id search (QRandom & 0x1f / 0x3f, 32
// tries), mutant counters, nonzero threshold bytes.
// is_new (param_2 == 0) bumps gNumPlant/AnimalSpecies.
void randomize_plant_species(DailyWorldIO *io, int16_t index,
                             bool is_new);
void randomize_animal_species(DailyWorldIO *io, int16_t index,
                              bool is_new);
// _ScrambleExtinctSpecies 4:0x882a (1,450 B): scenario-5 yearly
// mutant scramble.  Selected-species name save/restore,
// pop2proto+touch-up for all species when (gYear & 0xf) == 0xf,
// randomize extinct plant/animal slots up to gMarchingMutantNum
// (history 0x45 per slot, even when not randomized), populate
// extinct slots (counts from _gDefs words 42..49 by gWorldSize;
// unknown size leaves gPopulatePlaceNumber stale, as in the
// original), redraw flags.  Without the initialize_species
// owner hook the randomize/populate sections are skipped and
// only the pop2proto section and selection/flag bookkeeping
// run; World wires a World-backed hook (session 12), so both
// sections run in the World tick path.  The daily-block
// argument (0) is never read by the original.
void scramble_extinct_species(DailyWorldIO *io, int16_t arg);

// ---- Session 11: default owner hooks ----------------------------
// Mutate/combine/species-icon/dump/free defaults run inside
// the lifted bodies whenever the corresponding hook is null
// (genome.c bodies; icon needs tile_bank, dump needs
// data_log_file).  initialize_species stays opt-in because it
// owns slot storage: daily_install_default_owner_hooks()
// fills every null owner/presentation hook with the defaults
// below (ctx = io) and returns how many were installed.
// Installing initialize makes scramble randomize/populate run
// on owned storage; World supplies its own initialize/free/
// icon hooks instead (session 12, world.c) and installs only
// the presentation defaults below, leaving mutate/combine/
// dump null so the faithful internal defaults run.
int daily_install_default_owner_hooks(DailyWorldIO *io);
// Presentation defaults only (disaster dialog/over, begin/
// service song, play sound, census window open/update):
// record into io->presentation, no simulation/RNG effect.
// Fills only null hooks; returns how many were installed.
int daily_install_default_presentation_hooks(DailyWorldIO *io);
// Free owned proto/inner allocations and clear io zoo/leaf
// entries pointing at them.  Safe when none were allocated.
void daily_free_owned_species_storage(DailyWorldIO *io);
// _InitializeSpecies owner core on owned/existing slot storage:
// reuse frees members (default free), dynamic stats and zeroes
// the proto; fresh slots allocate 1012 B proto + 58 B inner.
// Then initialize_species_core (icon flip/common colour and
// census alloc included when bank/registry are set).
uint8_t *daily_owner_initialize_species(DailyWorldIO *io,
                                        bool is_animal,
                                        int16_t index,
                                        const char *name);
// _FreeOneSpecies 4:0x58bc: no-op (0) when proto null or
// population dword zero; else kill live members via kill_orgot
// (owner model), zero proto+0x1c..0x1f and +8..0xb, plant
// cell-layer scan clear, census buffer free.  Returns members
// killed.  Without kill_orgot/for_each_member the member
// model is untouched (documented deviation).
int32_t daily_owner_free_one_species(DailyWorldIO *io,
                                     bool is_animal,
                                     int16_t index,
                                     uint8_t *proto);
// Randomize icon install from the tile bank (library copy +
// flips + common colour); no-op without a bank.
void daily_owner_species_icon(DailyWorldIO *io, bool is_animal,
                              int16_t index, uint8_t *proto);
// _gDumpSpeciesData (7:0x7f96) daily/yearly record, session
// 13 wiring: with io->dump_tables loaded this emits the
// recovered DATA (mode 0, gate DUMP_OPT_DATA 0x800) / YEAR
// (mode 1, gate DUMP_OPT_YEAR 0x1000) line via
// dump_species_data(), fields extracted from the proto +
// census buffers; without tables it falls back to the
// session-11 reconstructed text (labelled in the output,
// same field order, correct 24-bit gates).  Returns the
// writer result: 1 written, 0 gated/off, -1 write error
// (io->data_log_on is then cleared, mirroring the
// original's shutdown).  daily_owner_dump_species_data is
// the same entry under its session-11 name (default owner
// hook target).
int daily_data_log_species_data(DailyWorldIO *io,
                                uint8_t *proto, bool is_animal,
                                bool daily, uint8_t index);
void daily_owner_dump_species_data(DailyWorldIO *io,
                                   uint8_t *proto,
                                   bool is_animal, bool daily,
                                   uint8_t index);
// Remaining Data Log call sites reachable from daily hooks
// (all no-ops returning 0 without tables/on/file; -1 on
// write error with data_log_on cleared):
// - species created: CREA (mode 3, gate 0x4000) then the
//   LEGN legend when CREA did not error, exactly the
//   _ProcBiologyLab (8:0x48fe/8:0x4bb4) / speciate-dialog
//   (6:0x7060) sequence.  Autospeciate copy (_CopyASpecies)
//   and randomize/initialize do NOT dump CREA in the
//   original and are deliberately not wired.
// - species deleted: DELE (mode 2, gate 0x2000) only; the
//   caller emits daily_data_log_legend() after the deletion
//   completes, as _DeleteASpecies (4:0x4c98 DELE at entry,
//   4:0x519d legend at exit) does.  auto_speciate() wires
//   both around its delete_species hook.
// - legend: _gDumpSpeciesLegendData (7:0x8b7c) over
//   io->zoo/io->leaf.
// - populate/kill: POPU/KILL (_gDumpPopulateData 7:0x76f4;
//   _Populate 9:0x151e tail, _KillOff 9:0x1c2c tail).
//   populate() below emits POPU itself; the kill-off owner
//   (dialog code, not in daily.c) calls this with kill=true.
// - orgot/sex: DIED/LIVE/BORN/SEED (_gDumpOrgotData
//   7:0x78f2 modes 0..3) and MATE/ASEX (_gDumpOrgotSexData
//   7:0x7d06) for engine/world owners -- birth/seed/mate/
//   death bodies live outside daily.c (_TryBirth 3:0x4a49,
//   _BringSeedToLife 3:0x4103, _KillOffOrgot 3:0x8da7,
//   _TryToMateThePair 3:0x4d9b, _DoAnimalGestation
//   3:0x4367); populate() emits LIVE per added orgot
//   (_AddOneToPopulation 9:0x19a6, mode 1).
// - history: HIST (_gDumpHistoryEventData 7:0x7434) from
//   _RecordHistory (10:0xd832, before the dedup check);
//   daily.c's history() wires it when dump_history_texts
//   is loaded.  species/kind/event are the record_history
//   arguments (kind 0 animal, 1 plant, species 0xff = none).
int daily_data_log_species_created(DailyWorldIO *io,
                                   uint8_t *proto,
                                   bool is_animal);
int daily_data_log_species_deleted(DailyWorldIO *io,
                                   uint8_t *proto,
                                   bool is_animal);
int daily_data_log_legend(DailyWorldIO *io);
int daily_data_log_populate(DailyWorldIO *io, uint8_t *proto,
                            bool is_animal, bool kill);
int daily_data_log_orgot(DailyWorldIO *io, uint8_t *proto,
                         uint8_t *member, uint8_t *inner,
                         uint8_t *partner, int mode);
int daily_data_log_orgot_sex(DailyWorldIO *io, uint8_t *proto,
                             uint8_t *member_a,
                             uint8_t *member_b, bool asexual);
int daily_data_log_history(DailyWorldIO *io, uint8_t species,
                           int16_t kind, int16_t event);

// Wire all lifted bodies into DailyHooks for run_daily_block.
// Session 10: adjust (pop2proto+touch-up), scramble, and the
// census evaluation score are wired here too; move_food still
// needs caller layers, and scramble's randomize/populate
// sections need the initialize_species owner hook (World's
// World-backed hook, or the session-11 default installed
// above for non-World owners).
DailyHooks make_daily_hooks(DailyWorldIO *io);

#endif /* SIMLIFE_DAILY_H */
