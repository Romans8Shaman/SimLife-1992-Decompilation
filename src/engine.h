#ifndef SIMLIFE_ENGINE_H
#define SIMLIFE_ENGINE_H

// SIMENG_MOD (segment 4) skeleton + small lifted helpers.
// _RunSimLifeEngine (4:0x0000, 4684 B) is NOT fake-lifted: its phase
// structure is documented in notes/lifting.md and mirrored here as
// declared phase functions.  The pure helpers below ARE lifted.


#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "c_util.h"
#include "rng.h"
#include "sim_state.h"


// Cell-visitation permutation inlined at 4:0x009f: swaps bit 1 <-> bit 10
// and bit 4 <-> bit 8 of the tick counter; all other bits unchanged.
// (Verified by tracing the mask/shift sequence; see notes/lifting.md.)
static inline uint32_t permute_cell_index(uint32_t t) {
    uint32_t r = t & ~0x0512u;                    // clear bits 1,4,8,10
    r |= ((t >> 1) & 1u) << 10;
    r |= ((t >> 10) & 1u) << 1;
    r |= ((t >> 4) & 1u) << 8;
    r |= ((t >> 8) & 1u) << 4;
    return r;
}

// Temperature/moisture clamp inlined repeatedly in the engine
// (e.g. 4:0x01fc): signed byte clamped to [0,7].
static inline int16_t clamp_cell_climate(int16_t v) {
    if (v < 0) return 0;
    if (v > 7) return 7;
    return v;
}

// _AdjustAnimalSpeciesG 4:0x51b6 / _AdjustPlantSpeciesG 4:0x5216.
// Eight gene bytes; low 5 bits are a species index.  After species
// `deleted` is removed, references to it are zeroed and higher indices
// are decremented (zeroed if then out of range).  Animal version only
// touches bytes with bit 0x20 set; plant version only bytes with it
// clear (verified asymmetry, not a transcription error).
void adjust_animal_species_g(uint8_t (*genes)[8],
                             int16_t deleted, int16_t num_animal_species);
void adjust_plant_species_g(uint8_t (*genes)[8],
                            int16_t deleted, int16_t num_plant_species);

// _DeleteAllSpecies 4:0x4bac: delete species count-1 .. 0.
// kind: 1 = animals (arg != 0), 2 = plants (arg == 0), passed through
// to _DeleteASpecies (4:0x4be8) as its second argument.
typedef struct {
    void (*fn)(void *ctx, int16_t, int16_t);
    void *ctx;
} DeleteASpeciesFn;
void delete_all_species(const SimState *s, bool animals,
                        const DeleteASpeciesFn *delete_a_species);

typedef struct {
    uint8_t (*fn)(void *ctx);
    void *ctx;
} AnimalGrowthIOHeightGeneValFn;
typedef struct {
    int16_t (*fn)(void *ctx);
    void *ctx;
} AnimalGrowthIOGestSizePctGeneValFn;
typedef struct {
    int16_t (*fn)(void *ctx);
    void *ctx;
} AnimalGrowthIOComputeWeightFn;
// _MakeAnimalLarger 4:0x14e8 (224 B), also inlined in the engine's
// daily animal loop at 4:0x1068.  Record offsets are the original's:
// animal+0x0e weight (word), animal+0x14 size (word), animal+0x15 size
// high byte; species+3 growth byte (cleared).  Gene/weight lookups are
// callbacks (_GetHeightGeneVal 2:0xe3fc, _GetGestSizePctGeneVal
// 2:0xe3e2, _ComputeWeight 3:0x9124).
typedef struct AnimalGrowthIO {
    uint8_t* animal;       // member record
    uint8_t* species;      // _gSimTickAnimalPtr target
    int16_t stage;         // _gSimTickAnimalStage
    int32_t fertile_age;   // _gSimDailyFertileAge
    AnimalGrowthIOHeightGeneValFn height_gene_val;
    AnimalGrowthIOGestSizePctGeneValFn gest_size_pct_gene_val;
    AnimalGrowthIOComputeWeightFn compute_weight;
} AnimalGrowthIO;
static inline void AnimalGrowthIO_init(AnimalGrowthIO *self) {
    memset(self, 0, sizeof *self);
}
void make_animal_larger(const AnimalGrowthIO *io);

typedef struct {
    bool (*fn)(void *ctx);
    void *ctx;
} EngineHooksCellLoopFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} EngineHooksClearCellBitsFn;
typedef struct {
    bool (*fn)(void *ctx);
    void *ctx;
} EngineHooksAnimalTickLoopFn;
typedef struct {
    bool (*fn)(void *ctx);
    void *ctx;
} EngineHooksAnimalDailyLoopFn;
// --- _RunSimLifeEngine phase skeleton (4:0x0000) ---------------------
// Order verified from call sites; bodies lifted in engine_loops/daily (see notes).  Full phase
// decomposition with seg:off evidence: notes/engine_phases.md.
// Remaining blockers per phase (session 3):
//  cell_loop: cell arrays (gPresPtr/gPlantCell/trail/cellLo heap
//    layout), plant/member record layout, _DoBoneStuff (4:0x15c8),
//    _AgeThePlant/_PlantSeasonal/_PlantMetabolism bodies, mem_Lock
//    handle semantics (DGROUP:0x771c plant-ptrs handle).
//  animal_tick/daily_loop: species/member record layout (stride
//    0x26 members, species+0x20 list head), _GetAnimalNeighborhood
//    (4:0x172e, 10312 B), _ComputeTickHealth/Energy, _MakeAnimalOlder
//    (4:0x124c), _DoAnimalGestation, _ComputeWeight.
// Lifted inlines below cover climate, trail decay, krill and the
// clear-bits phase, so those parts no longer block the cell loop.
typedef struct EngineHooks {
    // Each returns false to request the original's early exit
    // (lastBirthErr != 0 jumps to 4:0x1248, skipping redraw flags).
    EngineHooksCellLoopFn cell_loop;        // 4:0x009f..0x0853 plant/trail/krill
    EngineHooksClearCellBitsFn clear_cell_bits;  // 4:0x0865..0x0983 (timeOfDay !)
    EngineHooksAnimalTickLoopFn animal_tick_loop; // 4:0x0985..0x0d30 (timeOfDay !)
    EngineHooksAnimalDailyLoopFn animal_daily_loop;// 4:0x0d34..0x1235 (timeOfDay == 0)
} EngineHooks;
static inline void EngineHooks_init(EngineHooks *self) {
    memset(self, 0, sizeof *self);
}
void run_sim_life_engine(SimState *s, const EngineHooks *hooks);



// --- Seasonal factors (SIMLIFE_MOD seg 5, lifted session 3) ----------
// _LookupSine 5:0x79ae: fixed-point sine.  Angle is radians * 2^18
// (2*pi = 0x1921fb, pi = 0xc90fe, pi/2 = 0x6487f in the original's
// rounding); result is sin(angle) * 65536 from a 51-entry table at
// DGROUP:0x1e2 (T[j] = round(65536*cos(pi*j/100)), verified entry by
// entry against the file).  Wrap is a single conditional add/subtract
// of 2*pi, so angles more than one turn out of range fall through
// to the index check and return 0; exactly 2*pi gives index 199
// (2*pi constant is 1 less than twice the pi constant).
int32_t lookup_sine(int32_t angle);

// Shared phase computation of _GetPercentDaylight/_GetRainTempFactor:
// offset(peak) + (uint32)(gDay * 0x1921fb) / (uint16)gDaysPerYearM1,
// where peak byte 0/0x40/0x80/0xc0 selects +pi/2, 0, -pi/2, pi.
// Any other peak value leaves the original's local uninitialised
// (verified: the switch falls through with no store); this port
// defines it as 0 and flags the deviation.  gDaysPerYearM1 == 0
// faults (unsigned divide by zero) in the original; guarded here.
int32_t seasonal_angle(uint8_t peak, int32_t day,
                            int16_t days_per_year_m1);

// _GetPercentDaylight 5:0x0582: 64 if gYearDayLenVar == 0, else
// 64 + (lookup_sine(angle) * gYearDayLenVar) / -261120, truncating
// division, 16-bit result wrap.  (The -261120 divisor is pre-pushed
// before the _LookupSine call and consumed by the final __aFldiv;
// verified from stack accounting, add sp,4 after the sine call.)
int16_t get_percent_daylight(uint8_t peak, uint8_t var,
                                  int32_t day,
                                  int16_t days_per_year_m1);
int16_t get_percent_daylight_state(const SimState *s);

// _GetRainTempFactor 5:0x064e: 0 if var == 0, else
// ((lookup_sine(angle) * var) / -4000000) << 3, 16-bit wrap.
int16_t get_rain_temp_factor(uint8_t var, uint8_t peak,
                                  int32_t day,
                                  int16_t days_per_year_m1);
int16_t get_rain_temp_factor_state(const SimState *s, int16_t var,
                                    int16_t peak);

// --- Engine phase helpers lifted from _RunSimLifeEngine inlines ------
// Cell climate (inlined at 4:0x016b/0x0426/0x0acf/0x0e98 and twins):
// temperature bits come from the odd cell of the pair, moisture bits
// from the even cell; odd rows read the pair one row up
// (cell - gCols), even rows read the cell's own pair.  Each value is
// ((cellLo[i] & 0x38) >> 3) + shifted factor byte, clamped to [0,7]
// as a signed byte.  Out-of-span indices read as 0 (the original
// reads heap memory; callers must keep cell/row in range).
typedef struct CellClimate {
    int16_t temp;   // _gSimTickCellTemp 14:0xa958 (byte)
    int16_t moist;  // _gSimTickCellMoist 14:0xaa86 (byte)
} CellClimate;
static inline void CellClimate_init(CellClimate *self) {
    memset(self, 0, sizeof *self);
}
CellClimate compute_cell_climate(const uint8_t* cell_lo,
                                 size_t cell_lo_size,
                                 int32_t cell, int32_t row,
                                 int32_t cols,
                                 int16_t shifted_temp_factor,
                                 int16_t shifted_rain_factor);

// Trail decay (4:0x05fe..0x06a5): if the trail byte is nonzero and
// (QRandom() & 3) == 3, clear it and OR gTrailRedraw into cellLo.
// Returns true iff the trail was cleared.  RNG is consumed only when
// the trail byte is nonzero (verified branch order).
bool trail_decay_step(uint8_t *trail_byte, uint8_t *cell_lo_byte,
                      uint8_t trail_redraw, SimRng *rng);

// Sun/krill moisture nudge (4:0x06a5..0x080e), called only when col
// and row are both odd and (Random() & 0x7f) < gSunKrillOdds (gate
// stays with the caller).  Target moisture bits derive from the
// cell above-left pair and the year rain/temp factors; the cell's
// 0x38 bits step up by 8 toward the target or drop straight to it.
// The original switch jumps through table words for index 8..14
// (temperature byte 32..56 in steps of 8), which are not code
// addresses; this port treats those as the default adjustment and
// flags the deviation.  Returns true iff cell_lo[cell] changed.
bool sun_krill_step(uint8_t* cell_lo, size_t cell_lo_size,
                    int32_t cell, int32_t cols,
                    int16_t year_temp_factor,
                    int16_t year_rain_factor);

// Clear-bits phase (4:0x0865..0x0983, timeOfDay !): AND 0xfc into
// cellLo bytes, but only the first ((uint16)gNumCells & ~3) bytes --
// the unrolled loop bound is the 16-bit cell count rounded down to a
// multiple of 4, so a tail of up to 3 cells keeps its bits (verified;
// corrects the session-2 "every cellLo byte" summary).
void clear_cell_lo_bits(uint8_t* cell_lo, size_t cell_lo_size,
                        int32_t num_cells);

// Animal-loop species order (4:0x0985/0x0d34): start at
// QRandom() & 31, visit all 32 species wrapping 31 -> 0.
static inline int16_t next_species_index(int16_t i) {
    return (int16_t)(i == 31 ? 0 : i + 1);
}

// --- _GetNewWeather 5:0xdc12 (476 B gap, 466 B body, lifted session 5) ------------
// Derived weather factors not yet fields of SimState.  Caller
// cadence in the original is not yet verified (presumed daily, from
// _Dawdle); World calls it at load and at day rollover and flags
// the hypothesis in notes/engine_wiring.md.
typedef struct WeatherFactors {
    int16_t sun_factor;       // _gSunFactor 14:0xd8de
    int16_t water_sun_factor; // _gWaterSunFactor 14:0xdcac
    int16_t sun_krill_odds;   // _gSunKrillOdds 14:0xdb90
    int16_t year_rain_factor; // _gYearRainFactor
    int16_t shifted_rain;     // _gShiftedRainFactor 14:0xb3c2
    int16_t year_temp_factor; // _gYearTempFactor
    int16_t shifted_temp;     // _gShiftedTempFactor 14:0xaf14
    int16_t draw_all_map_cells;
    int16_t draw_all_edit_tiles;
} WeatherFactors;
static inline void WeatherFactors_init(WeatherFactors *self) {
    memset(self, 0, sizeof *self);
}
// Disaster adjustments consume QRandom() only while the matching
// disaster is in progress (verified branch order).
void get_new_weather(SimState *s, SimRng *rng, WeatherFactors *out);

#endif /* SIMLIFE_ENGINE_H */
