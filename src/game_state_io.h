// BioGameRec <-> game state conversion + _Dawdle cadence (session 5B).
//
// Lifted from FILE_MOD _gCvtBioGameRecToGameState (7:0x306a) and its
// exact inverse _gCvtGameStateToBioGameRec (7:0x3bae), cross-checked
// field-for-field: 144 scalar globals + 7 arrays, identical sets in
// both directions.  Full layout/evidence: notes/biogamerec.md.
//
// The original pipeline is: read 1702-byte record, _ConvertByteOrder
// with the DGROUP:0x107a format (field sizes 4,2,1,...; see notes),
// then copy fields into segment-14 globals.  decode_bio_game_rec()
// reads the on-disk big-endian bytes directly and produces the same
// values; encode_bio_game_rec() is the save-side inverse (the
// original builds a little-endian record, byte-swaps it with the
// same format, and writes it -- byte-identical result).
//
// Only offsets 0x000..0x542 are covered by the converters.  The tail
// (0x543..0x6a5: world name, flags, dims, species/member counts) is
// written/read by _gSaveGameFile/_gLoadGameFile + _gLoadMapLayers and
// already decoded by data_files (LifFile); encode leaves any existing
// tail bytes in the output buffer untouched.

#ifndef SIMLIFE_GAME_STATE_IO_H
#define SIMLIFE_GAME_STATE_IO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "c_util.h"
#include "data_files.h"
#include "sim_state.h"

/* C17 ownership: BioGameState/DawdlePlan/EditedWorldView are plain
 * (EditedWorldView spans are borrowed, never freed); each has
 * TypeName_init/TypeName_free.  Output params initialised, reset
 * before use; error may be NULL.  The two save_lif_file overloads
 * become save_lif_file / save_lif_file_with_state; the LifFile is
 * borrowed (const) and deep-copied internally, preserving the
 * C++ by-value semantics without taking ownership. */

enum { kBioGameRecSize = 1702 };
// Last offset written by the converters is 0x542 (leaf gene order end).
enum { kBioGameRecConvertedSize = 0x543 };

// Every global the converters touch, named after its segment-14 SYM
// symbol (leading underscore dropped).  Bitfield flags are word
// globals in the original, written 0/1 by the load converter.
// Byte globals keep their byte width here even where SimState
// provisionally widens them to int16_t.
typedef struct {
    // +0x000: QRand seed.  Not a global: _gLoadGameFile passes it to
    // _SetQRandSeed after load; the save converter fills it from
    // _GetQRandSeed.  Stored here so encode can round-trip it.
    int32_t rng_seed;
    int16_t gToxinHealthCostExp;  // 0x004
    int16_t gPlagueHealthCostExp;  // 0x006
    int16_t gOldAgeHealthCostExp;  // 0x008
    int16_t gCrowdingHealthCostExp;  // 0x00a
    int16_t gBattleHealthCostExp;  // 0x00c
    int16_t gSwimCostExp;  // 0x00e
    int16_t gWalkCostExp;  // 0x010
    int16_t gWalkUpCostExp;  // 0x012
    int16_t gClimbCostExp;  // 0x014
    int16_t gFlyCostExp;  // 0x016
    int16_t gPlantEvapFactor;  // 0x018
    int16_t gPlantFoodFactor;  // 0x01a
    int16_t gGestationCostExp;  // 0x01c
    int16_t gGrowthCostExp;  // 0x01e
    int16_t gPreGestationCostExp;  // 0x020
    int16_t gPreGrowthCostExp;  // 0x022
    int16_t gHealingCostExp;  // 0x024
    int16_t gLifeSpanExp;  // 0x026
    int16_t gMutationExp;  // 0x028
    uint8_t gAnimalFoodValueExp;  // 0x02a (byte global)
    uint8_t gPlantFoodValueExp;  // 0x02b (byte global)
    uint8_t gFilterFoodValueExp;  // 0x02c (byte global)
    uint8_t gFruitFoodValueExp;  // 0x02d (byte global)
    uint8_t gNectarFoodValueExp;  // 0x02e (byte global)
    uint8_t gSeedsFoodValueExp;  // 0x02f (byte global)
    int16_t gNoDisasters;  // 0x0b0 bit 0x0001
    int16_t gPlagueInProgress;  // 0x0b0 bit 0x0002
    int16_t gSTDInProgress;  // 0x0b0 bit 0x0004
    int16_t gPlagueOrSTDInProgress;  // 0x0b0 bit 0x0008
    int16_t gDisplayPlague;  // 0x0b0 bit 0x0010
    int16_t gFireInProgress;  // 0x0b0 bit 0x0020
    int16_t gHeatWaveInProgress;  // 0x0b0 bit 0x0040
    int16_t gColdWaveInProgress;  // 0x0b0 bit 0x0080
    int16_t gFloodInProgress;  // 0x0b0 bit 0x0100
    int16_t gPoacherInProgress;  // 0x0b0 bit 0x0200
    int16_t gDroughtInProgress;  // 0x0b0 bit 0x0400
    int16_t gAutoHeatDisaster;  // 0x0b0 bit 0x0800
    int16_t gAutoColdDisaster;  // 0x0b0 bit 0x1000
    int16_t gAutoFloodDisaster;  // 0x0b0 bit 0x2000
    int16_t gAutoDroughtDisaster;  // 0x0b0 bit 0x4000
    int16_t gAutoPlagueDisaster;  // 0x0b0 bit 0x8000
    int16_t gAutoSTDDisaster;  // 0x0b2 bit 0x0001
    int16_t gAutoPoacherDisaster;  // 0x0b2 bit 0x0002
    int16_t gAutoFireDisaster;  // 0x0b2 bit 0x0004
    int16_t gEndingDrought;  // 0x0b2 bit 0x0008
    int16_t gEndingFlood;  // 0x0b2 bit 0x0010
    int16_t gEndDroughtCount;  // 0x0b4
    int16_t gEndFloodCount;  // 0x0b6
    int32_t gDozerCellnum;  // 0x0b8
    uint8_t gDozerDir;  // 0x0bc (byte global)
    uint8_t gPlantNumFactor;  // 0x0bd (byte global)
    uint8_t gAnimalNumFactor;  // 0x0be (byte global)
    uint8_t gErosionFactor;  // 0x0bf (byte global)
    uint8_t gYearDayLenVar;  // 0x0c0 (byte global)
    uint8_t gYearRainfallVar;  // 0x0c1 (byte global)
    uint8_t gYearTempVar;  // 0x0c2 (byte global)
    uint8_t gYearDayLenPeak;  // 0x0c3 (byte global)
    uint8_t gYearRainfallPeak;  // 0x0c4 (byte global)
    uint8_t gYearTempPeak;  // 0x0c5 (byte global)
    int16_t gDifficultyLevel;  // 0x0c6
    int16_t gLastKnownDifficulty;  // 0x0c8
    int16_t gTutorCurrMsg;  // 0x0ca
    uint8_t gRedGraphSel;  // 0x0cc (byte global)
    uint8_t gBlueGraphSel;  // 0x0cd (byte global)
    uint8_t gGreenGraphSel;  // 0x0ce (byte global)
    uint8_t gYellowGraphSel;  // 0x0cf (byte global)
    int16_t gGraphAllDownRed;  // 0x0d0 bit 0x0001
    int16_t gGraphAnimalDownRed;  // 0x0d0 bit 0x0002
    int16_t gGraphAllDownBlue;  // 0x0d0 bit 0x0004
    int16_t gGraphAnimalDownBlue;  // 0x0d0 bit 0x0008
    int16_t gGraphAllDownGreen;  // 0x0d0 bit 0x0010
    int16_t gGraphAnimalDownGreen;  // 0x0d0 bit 0x0020
    int16_t gGraphAllDownYellow;  // 0x0d0 bit 0x0040
    int16_t gGraphAnimalDownYellow;  // 0x0d0 bit 0x0080
    int16_t gGraphScalesDayDown;  // 0x0d0 bit 0x0100
    int16_t gAllStatsOn;  // 0x0d0 bit 0x0200
    int16_t gGraphMySelectedSpeciesRed;  // 0x0d2
    int16_t gGraphMySelectedSpeciesBlue;  // 0x0d4
    int16_t gGraphMySelectedSpeciesGreen;  // 0x0d6
    int16_t gGraphMySelectedSpeciesYellow;  // 0x0d8
    int32_t gTime;  // 0x0da
    int32_t gTicksPerDayExp;  // 0x0de
    int32_t gDaysPerYearExp;  // 0x0e2
    int16_t gTheSeason;  // 0x0e6
    int16_t gDayOfSeason;  // 0x0e8
    int16_t gTheSelectedScenario;  // 0x0ea
    int16_t gWorldSize;  // 0x0ec
    int16_t gSeasonalPct;  // 0x0ee
    int16_t gRegionalPct;  // 0x0f0
    int16_t gMountainsPct;  // 0x0f2
    int16_t gWaterPct;  // 0x0f4
    int16_t gTempPct;  // 0x0f6
    int16_t gHumidPct;  // 0x0f8
    int16_t gToxinsPct;  // 0x0fa
    int16_t gMutagensPct;  // 0x0fc
    int16_t gFoodPct;  // 0x0fe
    int16_t gWallsPct;  // 0x100
    int16_t gMapTempOn;  // 0x102
    int16_t gMapMoistOn;  // 0x104
    int16_t gMapHillOn;  // 0x106
    int16_t gMapH20On;  // 0x108
    int16_t gMapRockOn;  // 0x10a
    int16_t gMapSoilOn;  // 0x10c
    int16_t gMapPoisonOn;  // 0x10e
    int16_t gMapMutagenOn;  // 0x110
    int16_t gMapBioOn;  // 0x112
    int16_t gMapFoodOn;  // 0x114
    int16_t gMapTrailOn;  // 0x116
    int16_t gThingsToCreate;  // 0x118
    int16_t gShowWorldSteps;  // 0x11a bit 0x0001
    int16_t gMakeLakes;  // 0x11a bit 0x0002
    int16_t gSeasonalChanges;  // 0x11a bit 0x0004
    int16_t gLifeChangesClimate;  // 0x11a bit 0x0008
    int16_t gAutoSpeciateOn;  // 0x11a bit 0x0010
    int16_t gMortAllDown;  // 0x11a bit 0x0020
    int16_t gMortAnimalDown;  // 0x11a bit 0x0040
    int16_t gMortAllDeathsUp;  // 0x11a bit 0x0080
    int16_t gGeneAllDown;  // 0x11a bit 0x0100
    int16_t gGeneAnimalDown;  // 0x11a bit 0x0200
    int16_t gColorButtonUp;  // 0x11a bit 0x0400
    int16_t gCensusPopAnimalsDown;  // 0x11a bit 0x0800
    int16_t gWebAnimalsDown;  // 0x11a bit 0x1000
    int16_t gWebShowOneDown;  // 0x11a bit 0x2000
    int16_t gUseAlternateGA;  // 0x11a bit 0x4000
    int16_t gCreateCarnivoreMutants;  // 0x11a bit 0x8000
    int16_t gCreateFilterMutants;  // 0x11c bit 0x0001
    int16_t gCreateImmortalMutants;  // 0x11c bit 0x0002
    int16_t gDoRandomMutants;  // 0x11c bit 0x0004
    int16_t gDoAnimalMutants;  // 0x11c bit 0x0008
    int16_t gDoPlantMutants;  // 0x11c bit 0x0010
    int16_t gShowMutantMenu;  // 0x11c bit 0x0020
    int16_t gMutantMenuInstalled;  // 0x11c bit 0x0040
    int16_t gDoVerification;  // 0x11c bit 0x0080
    int16_t gTallWalls;  // 0x11c bit 0x0100
    int16_t gRovingFoodSources;  // 0x11c bit 0x0200
    int16_t gMarchingMutantNum;  // 0x11e
    int32_t gLeafMutantNum;  // 0x120
    int32_t gMeatMutantNum;  // 0x124
    int16_t gMortSelectedSpecies;  // 0x128
    int16_t gGeneSpeciesNum;  // 0x12a
    int16_t gPopSelectedSpecies;  // 0x12c
    int16_t gWebSpecies;  // 0x12e
    uint8_t gHistEventNextToWrite;  // 0x518 (byte global)
    uint8_t gNumCrossOvers;  // 0x519 (byte global)
    // Derived on load, not stored: _gTrailRedraw (14:0xacc6, byte) =
    // gMapTrailOn != 0 ? 4 : 0.
    uint8_t gTrailRedraw;

    // Arrays (file offset -> segment-14 destination):
    int32_t gKrillPredStats[32];  // +0x030 -> 14:0xb364, 128 B
    int16_t gHistYear[200];       // +0x130 -> 14:0xd492, 400 B
    uint8_t gHistDay[200];        // +0x2c0 -> 14:0xb538
    uint8_t gHistEvent[200];      // +0x388 -> 14:0xd80a
    uint8_t gHistSpecies[200];    // +0x450 -> 14:0xdcb8
    uint8_t gMeatGeneOrder[32];   // +0x51a -> 14:0xdc24
    uint8_t gLeafGeneOrder[9];    // +0x53a -> 14:0xd330
} BioGameState;
void BioGameState_init(BioGameState *self);
void BioGameState_free(BioGameState *self);

// Decode a 1702-byte BioGameRec (big-endian, as in the .LIF file;
// LifFile.bio_raw).  Returns false if size != kBioGameRecSize.
// Does NOT set gDay/gYear/gTimeOfDay: those are not in the record.
// They are derived from gTime by _DoDayCalculation (see
// do_day_calculation below) after _MakePhysicsConsistent.
bool decode_bio_game_rec(const uint8_t *data, size_t size,
                         BioGameState *out);

// Save-side inverse.  Writes offsets 0x000..0x542 of `out` (which
// must hold kBioGameRecSize bytes); tail bytes 0x543.. are left
// untouched so a caller can preserve/replace name/flags/dims/counts
// separately, exactly as _gSaveGameFile does.  Unmapped bitfield
// bits are written 0, as the original save converter does.
bool encode_bio_game_rec(const BioGameState *in, uint8_t *out,
                         size_t size);

// Copy every field SimState currently models into it (139 of 144
// scalars + krill/history-event/gene-order arrays; gDozerCellnum/
// gDozerDir synced since session 19 hunt 2).  Not modelled in
// SimState, retained only in BioGameState: gLeafMutantNum,
// gMeatMutantNum (live copies are World fields, synced by
// World_save_lif / load_world_from_lif_bytes), gMortSelectedSpecies,
// gHistYear, gHistDay, gHistSpecies.  Call BEFORE
// make_physics_consistent (original order: converter ->
// layers/species/members -> _gPostLoadRefresh, which calls
// _MakePhysicsConsistent then _DoDayCalculation -> _SetQRandSeed).
void apply_bio_game_state(const BioGameState *in, SimState *s);

// Reverse of apply_*: refresh the SimState-modelled fields of `io`
// from `s` before encode_bio_game_rec, preserving the unmodelled
// fields decoded earlier.  rng_seed is not touched (caller sets it
// from the live RNG, mirroring _GetQRandSeed).
void update_bio_game_state(BioGameState *io, const SimState *s);

// _DoDayCalculation (5:0x78fc): derive gYear/gDay/gTimeOfDay from
// gTime.  ticks/day = 2^gTicksPerDayExp (low byte), days/year =
// gDaysPerYear (set by _MakePhysicsConsistent to 2^gDaysPerYearExp).
//   gYear      = gTime / (gDaysPerYear << ticks_exp)   (unsigned)
//   gDay       = (gTime % (gDaysPerYear << ticks_exp)) >> ticks_exp
//   gTimeOfDay = gTime & (2^ticks_exp - 1)  [via remainder arithmetic]
// Returns false (state untouched) if the divisor would be 0, where
// the original would fault in __aFuldiv.
bool do_day_calculation(SimState *s);

// ---- _Dawdle cadence (5:0xddee) -----------------------------------
// _TickCount (11:0x2aa0) = Win16_GetTickCount() milliseconds / 55.
// MYTIMERFUNC calls _Dawdle from a Windows timer: 34 ms while the
// app is active, 340 ms while inactive (WINMAIN/Win16_MAINWNDPROC).
enum { kTickCountDivisorMs = 55 };
enum { kDawdleTimerMsActive = 0x22 };    // 34
enum { kDawdleTimerMsInactive = 0x154 }; // 340
static inline int64_t tick_count_from_ms(uint32_t ms) {
    return (int64_t)(ms / kTickCountDivisorMs);
}

typedef struct {
    // false: _Dawdle returns before servicing anything (gate not
    // reached).  true: it runs its service block; loop_count is the
    // number of engine iterations it will attempt (each still subject
    // to the original's Win16_PeekMessage early-break, and to gSimSpeed
    // being nonzero -- speed 0 is pause: service runs, engine does
    // not, loop_count is 1 but no tick executes).
    bool service;
    int64_t loop_count;
} DawdlePlan;
void DawdlePlan_init(DawdlePlan *self);
void DawdlePlan_free(DawdlePlan *self);

// Pure pacing core of _Dawdle: gSimSpeed (14:0xbaae) 0=pause,
// 1..4 = speed menu items 0x33..0x36; elapsed = _TickCount() -
// _gLastDawdleTime in 55 ms ticks.  Verified gates/divisors:
//   speed 0: gate 60, loop 1 (paused; UI service only)
//   speed 1: gate 20, loop max(1, elapsed/60)
//   speed 2: gate  5, loop max(1, elapsed/20)  (resume default)
//   speed 3: no gate, loop max(1, elapsed/5)
//   speed 4: no gate, loop max(1, elapsed/2)
// Loop count is then capped at 4.  Other speed values read an
// uninitialised loop count in the original; here they service with
// loop_count 0 (documented divergence, unreachable via the UI).
// Note gLastDawdleTime is reset to now at the top of every loop
// iteration that runs, so elapsed is measured from the last serviced
// iteration, not accumulated across gated returns.
DawdlePlan dawdle_plan(int16_t sim_speed, int64_t elapsed_ticks);


// ---- Full edited-world .LIF save (session 6) ----------------------
// _gSaveGameFile (7:0x6a56) equivalent for an edited LifFile:
// encode the BioGameRec body from `bio`, recompute the tail /
// chunk / MacBinary container from the edited layers and records
// (recompute_lif_tail), and serialize.  Unedited shipped files
// round-trip byte-identically in default preserve mode; see
// LifSaveOptions for the original-Windows container mode and
// notes/save_writer.md for documented diffs.  `lif` is taken by
// value (edited copy); its bio_raw tail bytes are the starting
// point for name preservation.
bool save_lif_file(const LifFile *lif, const BioGameState *bio,
                   const LifSaveOptions *options, SlBytes *out,
                   SlString *error);

// Convenience: refresh `bio` from live SimState (update_bio_game_
// state), set the saved RNG seed explicitly (the original reads
// _GetQRandSeed -- note that is the seed last set, not the live
// CRT state; pass rng.get_qrand_seed() to mirror it, or the live
// seed value the caller wants restored on load), then save.
bool save_lif_file_with_state(const LifFile *lif, const BioGameState *bio,
                              const SimState *state, int32_t rng_seed,
                              const LifSaveOptions *options, SlBytes *out,
                              SlString *error);


// ---- Live-model -> edited LifFile (session 6) ---------------------
// Plain view over the World's decoded engine model (world.h field
// names in comments), so the save writer does not depend on World
// and the coordinator can wire it without this slice editing
// world.cpp.  Member model stride is 0x26; pollen 10 B/member,
// fathers 34 B/member, animal inner 58 B/member.
/* Named span types (was std::span<const T>; named so helpers can
 * take them).  Borrowed views: data may be NULL when size is 0. */
typedef struct { const uint8_t *data; size_t size; } ConstByteSpan;
typedef struct { const Proto1012 *data; size_t size; } ConstProto1012Span;
typedef struct { const uint16_t *data; size_t size; } ConstU16Span;
typedef struct { const int32_t *data; size_t size; } ConstI32Span;
typedef struct { const char *data; size_t size; } ConstCharSpan;

typedef struct {
    int32_t rows;
    int32_t cols;
    // cellLo, cellHi1, gPlantCell, gAnimalCell, gTrailCell.
    // Empty span = layer absent (flag bit clear, not written).
    ConstByteSpan layers[5];
    ConstProto1012Span leaf_protos;
    ConstProto1012Span zoo_protos;
    // Proto inner records, stride 58, aligned with the protos
    // (World.leaf_proto_inner / zoo_proto_inner).  The animal
    // genome genes (record +40..63) are read from zoo_proto_inner
    // +0x1e when present -- required for autospeciated species,
    // whose genome exists only there (session 8).  Empty span =
    // fall back to the base record's genome (pre-session-8 views).
    ConstByteSpan leaf_proto_inner;
    ConstByteSpan zoo_proto_inner;
    ConstByteSpan plant_member_model;
    ConstU16Span plant_member_species;
    ConstI32Span plant_member_cell;
    ConstByteSpan plant_pollen;
    ConstCharSpan plant_has_pollen;
    ConstByteSpan animal_member_model;
    ConstU16Span animal_member_species;
    ConstByteSpan animal_inner_model;
    ConstByteSpan animal_pollen;
    ConstCharSpan animal_has_pollen;
    ConstByteSpan animal_fathers;
    ConstCharSpan animal_has_fathers;
    // Reproduce the Windows pollen-only animal defect (see
    // encode_animal_member_record).  Default off.
    bool emulate_windows_pollen_bug;
} EditedWorldView;
void EditedWorldView_init(EditedWorldView *self);
void EditedWorldView_free(EditedWorldView *self);

// Build an edited LifFile from the live model, starting from `base`
// (for MacBinary/chunk/name preservation and species icon bytes):
//  - layers copied from the view;
//  - species records = base records updated from protos (extra
//    protos -- e.g. autospeciated species appended after load --
//    get zero-icon records unless the caller also appended a
//    base record for them, as World.copy_species now does;
//    surplus base records dropped); animal genome genes come
//    from zoo_proto_inner when supplied, else the base record;
//  - plant members in cell order, only where plantCell bit0x80 is
//    set and the member at that cell is alive (member[8]&1),
//    species from plantCell & 0x1f -- exactly _gSaveAllLeafLife.
//    Without a plantCell layer, alive members in model order.
//  - animal members grouped by species index, model order within
//    species, alive only -- exactly _gSaveAllMeatLife.
// Tail counts are NOT recomputed here; save_lif_file does that.
bool build_edited_lif_file(const LifFile *base,
                           const EditedWorldView *view, LifFile *out,
                           SlString *error);

// build_edited_lif_file + save_lif_file(state) in one call.
bool save_edited_world(const LifFile *base, const EditedWorldView *view,
                       const BioGameState *bio, const SimState *state,
                       int32_t rng_seed,
                       const LifSaveOptions *options, SlBytes *out,
                       SlString *error);

#endif /* SIMLIFE_GAME_STATE_IO_H */
