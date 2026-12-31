// SIMINIT_MOD (segment 1) lift.  Assignment values were extracted from
// the relocation-resolved disassembly and spot-checked by hand; the
// trailing @0x.... comment is the instruction offset in segment 1.
// See notes/lifting.md for per-function status and caveats.
#include "sim_init.h"



// _InitSomeCommonStuff 1:0x0000 (1414 B): UI/disaster/mutant defaults.
void init_some_common_stuff(SimState *s) {
    s->gMusicOn = 0;  // @0x8
    s->gFollowSelectedOn = 0;  // @0x11
    s->gSingleStep = 0;  // @0x1a
    s->gColorButtonUp = 0;  // @0x23
    s->gAutoHeatDisaster = 0;  // @0x2c
    s->gAutoColdDisaster = 0;  // @0x35
    s->gAutoFloodDisaster = 0;  // @0x3e
    s->gAutoDroughtDisaster = 0;  // @0x47
    s->gAutoPlagueDisaster = 0;  // @0x50
    s->gAutoSTDDisaster = 0;  // @0x59
    s->gAutoPoacherDisaster = 0;  // @0x62
    s->gAutoFireDisaster = 0;  // @0x6b
    s->gRovingFoodSources = 0;  // @0x74
    s->gMortAllDeathsUp = 0;  // @0x7d
    s->gSmitten = 0;  // @0x86
    s->gSoundOn = 1;  // @0x92
    s->gAutoscrollOn = 1;  // @0x9b
    s->gMessagesOn = 1;  // @0xa4
    s->gMortAllDown = 1;  // @0xad
    s->gMortAnimalDown = 1;  // @0xb6
    s->gCensusPopAnimalsDown = 1;  // @0xbf
    s->gWorldBuildPhase = 0;  // @0xc8
    s->gPopSelectedSpecies = -1;  // @0xd7
    s->gMortSelectedSpecies = -1;  /* session 43 */
    s->gMapHillOn = -1;  // @0xe0
    s->gMapH20On = -1;  // @0xe9
    s->gMapRockOn = -1;  // @0xf2
    s->gMapPoisonOn = -1;  // @0xfb
    s->gMapMutagenOn = -1;  // @0x104
    s->gMapBioOn = -1;  // @0x10d
    s->gMapFoodOn = -1;  // @0x116
    s->gMapTempOn = 0;  // @0x121
    s->gMapMoistOn = 0;  // @0x12a
    s->gMapKrillOn = 0;  // @0x133
    s->gMapSoilOn = 0;  // @0x13c
    s->gMapTrailOn = 0;  // @0x145
    s->gTrailRedraw = 0;  // @0x14e
    s->gPauseSimCount = 50;  // @0x15d
    s->gPauseSimOrig = 50;  // @0x16b
    s->gCGeneSelAnimal[0] = 14;  // @0x179
    s->gCGeneSelAnimal[1] = 15;  // @0x17e
    s->gCGeneSelAnimal[2] = 17;  // @0x183
    s->gCGeneSelAnimal[3] = 18;  // @0x188
    s->gCGeneSelAnimal[4] = 19;  // @0x18d
    s->gCGeneSelAnimal[8] = 11;  // @0x192
    s->gCGeneSelAnimal[5] = 1;  // @0x199
    s->gDgeneSelAnimal = 1;  // @0x1a1
    s->gCGeneSelPlant[0] = 1;  // @0x1aa
    s->gCGeneSelAnimal[6] = 5;  // @0x1b0
    s->gCGeneSelPlant[4] = 5;  // @0x1b3
    s->gCGeneSelPlant[5] = 6;  // @0x1b7
    s->gCGeneSelPlant[6] = 7;  // @0x1bd
    s->gCGeneSelAnimal[7] = 8;  // @0x1c5
    s->gCGeneSelPlant[7] = 8;  // @0x1c8
    s->gCGeneSelPlant[8] = 9;  // @0x1cc
    s->gCGeneSelPlant[1] = 2;  // @0x1d4
    s->gDgeneSelPlant = 2;  // @0x1dd
    s->gCGeneSelPlant[2] = 3;  // @0x1e2
    s->gRedGraphSel = 3;  // @0x1ec
    s->gBlueGraphSel = 3;  // @0x1f5
    s->gCGeneSelPlant[3] = 4;  // @0x1fb
    s->gGreenGraphSel = 4;  // @0x205
    s->gYellowGraphSel = 4;  // @0x20f
    s->gWebSpecies = -1;  // @0x219
    s->gGeneAllDown = 1;  // @0x228
    s->gGeneAnimalDown = 1;  // @0x232
    s->gGeneSpeciesNum = 1;  // @0x23c
    s->gGraphAllDownRed = 1;  // @0x246
    s->gGraphAllDownBlue = 1;  // @0x250
    s->gGraphAnimalDownBlue = 1;  // @0x25a
    s->gGraphAllDownGreen = 1;  // @0x264
    s->gGraphAllDownYellow = 1;  // @0x26e
    s->gGraphAnimalDownYellow = 1;  // @0x278
    s->gGraphScalesDayDown = 1;  // @0x282
    s->gGraphMySelectedSpeciesRed = 1;  // @0x28c
    s->gGraphMySelectedSpeciesBlue = 1;  // @0x296
    s->gGraphMySelectedSpeciesGreen = 1;  // @0x2a0
    s->gGraphMySelectedSpeciesYellow = 1;  // @0x2aa
    s->gAllStatsOn = 1;  // @0x2b4
    s->gDiversityAnimalDown = 1;  // @0x2be
    s->gWebAnimalsDown = 1;  // @0x2c8
    s->gWebDietAllDown = 1;  // @0x2d2
    s->gPauseSimDays = 0;  // @0x2de
    s->gPauseSimYears = 0;  // @0x2e8
    s->gGraphAnimalDownRed = 0;  // @0x2f2
    s->gGraphAnimalDownGreen = 0;  // @0x2fc
    s->gWebShowOneDown = 0;  // @0x306
    s->gWebDietLeafDown = 0;  // @0x310
    s->gWebDietMeatDown = 0;  // @0x31a
    s->gRegionalPct = 42;  // @0x324
    s->gMountainsPct = 16;  // @0x330
    s->gSeasonalPct = 32;  // @0x33f
    s->gWaterPct = 32;  // @0x349
    s->gTempPct = 32;  // @0x353
    s->gHumidPct = 32;  // @0x35d
    s->gThingsToCreate = 5;  // @0x367
    s->gMeatLeafSelect = 1;  // @0x373
    s->gSelectedOrgot = -1;  // @0x37d
    s->gDashboardSpeciesPtr = 0;  // @0x390
    s->gPopulatePlaceNumber = s->gDefsWords[0x66 / 2];  // word at _gDefs+0x66 @0x3a4
    s->gPopulateGrouping = 9;  // @0x3ad
    s->gPopulatePlacement = 18;  // @0x3b8
    s->gMarchingMutantNum = s->gDefsWords[0x64 / 2];  // word at _gDefs+0x64 @0x3c8
    s->gShowWorldSteps = 1;  // @0x3d2
    s->gMakeLakes = 1;  // @0x3dc
    s->gSeasonalChanges = 1;  // @0x3e6
    s->gLifeChangesClimate = 1;  // @0x3f0
    s->gAllAnimalsOn = 1;  // @0x3fa
    s->gAllPlantsOn = 1;  // @0x404
    s->gDoAnimalMutants = 1;  // @0x40e
    s->gDoPlantMutants = 1;  // @0x418
    s->gPlagueInProgress = 0;  // @0x422
    s->gSTDInProgress = 0;  // @0x42c
    s->gDisplayPlague = 0;  // @0x436
    s->gFireInProgress = 0;  // @0x440
    s->gHeatWaveInProgress = 0;  // @0x44a
    s->gColdWaveInProgress = 0;  // @0x454
    s->gFloodInProgress = 0;  // @0x45e
    s->gDroughtInProgress = 0;  // @0x468
    s->gPoacherInProgress = 0;  // @0x472
    s->gPlagueOrSTDInProgress = 0;  // @0x47c
    s->gEndingDrought = 0;  // @0x486
    s->gEndingFlood = 0;  // @0x490
    s->gCreateCarnivoreMutants = 0;  // @0x49a
    s->gCreateFilterMutants = 0;  // @0x4a4
    s->gCreateImmortalMutants = 0;  // @0x4ae
    s->gDoRandomMutants = 0;  // @0x4b8
    s->gDoVerification = 0;  // @0x4c2
    s->gShowMutantMenu = 0;  // @0x4cc
    s->gMutantMenuInstalled = 0;  // @0x4d6
    s->gUseAlternateGA = 0;  // @0x4e0
    s->gNumCrossOvers = 2;  // @0x4ea
    s->gEndDroughtCount = 0;  // @0x4f5
    s->gEndFloodCount = 0;  // @0x4ff
    s->gToxinsPct = 0;  // @0x509
    s->gMutagensPct = 0;  // @0x513
    s->gFoodPct = 0;  // @0x51d
    s->gWallsPct = 0;  // @0x527
    s->gAutoSpeciateOn = 0;  // @0x531
    for (int i = 0; i < 32; ++i)  // @0x53b: gMeatGeneOrder[i] = i+1
        s->gMeatGeneOrder[i] = (uint8_t)(i + 1);
    for (int i = 0; i < 9; ++i)   // @0x54f: gLeafGeneOrder[i] = i+1
        s->gLeafGeneOrder[i] = (uint8_t)(i + 1);
    s->gReplicateSloppy = 1;  // @0x565
    s->gFirstPassMap = 1;  // @0x56d
    s->gCanEditSoil = 0;  // @0x577
    s->gTallWalls = 0;  // @0x57f
}

// _InitMapLayerSels 1:0x0586 (102 B): map layer on/off defaults.
void init_map_layer_sels(SimState *s) {
    s->gMapHillOn = -1;  // @0x58d
    s->gMapH20On = -1;  // @0x595
    s->gMapRockOn = -1;  // @0x59d
    s->gMapPoisonOn = -1;  // @0x5a5
    s->gMapMutagenOn = -1;  // @0x5ad
    s->gMapBioOn = -1;  // @0x5b5
    s->gMapFoodOn = -1;  // @0x5bd
    s->gMapTempOn = 0;  // @0x5c7
    s->gMapMoistOn = 0;  // @0x5cf
    s->gMapKrillOn = 0;  // @0x5d7
    s->gMapSoilOn = 0;  // @0x5df
    s->gMapTrailOn = 0;  // @0x5e7
}

// _InitSim 1:0x05ec (206 B): edit tools on, clock zeroed, season=0x80.
void init_sim(SimState *s) {
    s->gHillEditOnBool = -1;  // @0x5f3
    s->gWaterEditOnBool = -1;  // @0x5fb
    s->gRocksEditOnBool = -1;  // @0x603
    s->gPoisonEditOnBool = -1;  // @0x60b
    s->gMutagenEditOnBool = -1;  // @0x613
    s->gBioSelectEditOnBool = -1;  // @0x61b
    s->gFoodEditOnBool = -1;  // @0x623
    s->gBioEditTool = 9999;  // @0x62b
    s->gLifeOpsTool = 1;  // @0x636
    s->gLifeOpsToolOn = 1;  // @0x641
    s->gTime = 0;  // @0x652
    s->gTheSeason = 128;  // @0x65a
    s->gYear = 0;  // @0x669
    s->gDay = 0;  // @0x675
    s->gTimeOfDay = 0;  // @0x681
    s->gTempEditOnBool = 0;  // @0x689
    s->gMoistEditOnBool = 0;  // @0x691
    s->gDayOfSeason = 0;  // @0x699
    s->gHiliteOrgot = 0;  // @0x6a5
    s->gDriveHiliteOrgot = 0;  // @0x6ad
    s->gMakeClones = 0;  // @0x6b5
}

// _InitializeDitherMaps 1:0x06ba (140 B): two 16-byte dither tables.
// Index 0 of each table is NOT written by the original (left as-is).
void initialize_dither_maps(SimState *s) {
    s->gMapAltDitherLo[1] = 102;  // @0x6c6
    s->gMapAltDitherHi[1] = 102;  // @0x6c9
    s->gMapAltDitherLo[2] = 102;  // @0x6cd
    s->gMapAltDitherHi[2] = 54;  // @0x6d2
    s->gMapAltDitherLo[3] = 54;  // @0x6d6
    s->gMapAltDitherLo[4] = 54;  // @0x6d9
    s->gMapAltDitherHi[4] = 51;  // @0x6de
    s->gMapAltDitherLo[5] = 51;  // @0x6e2
    s->gMapAltDitherHi[5] = 51;  // @0x6e5
    s->gMapAltDitherLo[6] = 51;  // @0x6e9
    s->gMapAltDitherHi[3] = 99;  // @0x6ee
    s->gMapAltDitherHi[7] = 99;  // @0x6f2
    s->gMapAltDitherHi[6] = 115;  // @0x6f8
    s->gMapAltDitherLo[7] = 115;  // @0x6fc
    s->gMapAltDitherLo[8] = 115;  // @0x6ff
    s->gMapAltDitherLo[9] = 115;  // @0x702
    s->gMapAltDitherHi[9] = 119;  // @0x707
    s->gMapAltDitherLo[10] = 119;  // @0x70b
    s->gMapAltDitherHi[10] = 119;  // @0x70e
    s->gMapAltDitherLo[11] = 119;  // @0x712
    s->gMapAltDitherHi[8] = 55;  // @0x717
    s->gMapAltDitherHi[12] = 55;  // @0x71b
    s->gMapAltDitherHi[13] = 120;  // @0x71f
    s->gMapAltDitherHi[11] = 135;  // @0x727
    s->gMapAltDitherLo[12] = 135;  // @0x72b
    s->gMapAltDitherLo[13] = 135;  // @0x72e
    s->gMapAltDitherLo[14] = 135;  // @0x731
    s->gMapAltDitherHi[14] = 248;  // @0x736
    s->gMapAltDitherLo[15] = 248;  // @0x73a
    s->gMapAltDitherHi[15] = 143;  // @0x73d
}

// _InitializeMoveWeightArray 1:0x0746 (56 B).
void initialize_move_weight_array(SimState *s) {
    for (int i = 0; i < 16; ++i)  // @0x74d: popcount of the nibble
        s->gMovementWeightFactor[i] =
            (uint8_t)(sl_popcount_u32((unsigned)(i)));
}

// _InitializeDirectionBitTable 1:0x077e (48 B): 1,2,4,...,128.
void initialize_direction_bit_table(SimState *s) {
    s->gDirectionBitTable[0] = 1;  // @0x783
    s->gDirectionBitTable[1] = 2;  // @0x788
    s->gDirectionBitTable[2] = 4;  // @0x78d
    s->gDirectionBitTable[3] = 8;  // @0x792
    s->gDirectionBitTable[4] = 16;  // @0x797
    s->gDirectionBitTable[5] = 32;  // @0x79c
    s->gDirectionBitTable[6] = 64;  // @0x7a1
    s->gDirectionBitTable[7] = 128;  // @0x7a6
}

// _InitializeLawsOfPhysics 1:0x07ae (318 B): physics exponent defaults.
void initialize_laws_of_physics(SimState *s) {
    s->gTicksPerDayExp = 5;  // @0x7b2
    s->gDaysPerYearExp = 4;  // @0x7c4
    s->gToxinHealthCostExp = 8;  // @0x7d9
    s->gPlagueHealthCostExp = 8;  // @0x7e1
    s->gOldAgeHealthCostExp = 8;  // @0x7e9
    s->gCrowdingHealthCostExp = 8;  // @0x7f1
    s->gBattleHealthCostExp = 8;  // @0x7f9
    s->gSwimCostExp = 0;  // @0x801
    s->gPlantEvapFactor = 6;  // @0x80c
    s->gPlantFoodFactor = 10;  // @0x817
    s->gFlyCostExp = 2;  // @0x825
    s->gLifeSpanExp = 2;  // @0x82d
    s->gYearDayLenVar = 127;  // @0x835
    s->gYearRainfallVar = 63;  // @0x841
    s->gYearTempVar = 63;  // @0x849
    s->gYearRainfallPeak = 192;  // @0x851
    s->gYearDayLenPeak = 0;  // @0x85d
    s->gYearTempPeak = 0;  // @0x865
    s->gKrillOdds = 64;  // @0x870
    s->gSunKrillOdds = 64;  // @0x878
    s->gPreGestationCostExp = 5;  // @0x880
    s->gPreGrowthCostExp = 11;  // @0x88b
    s->gWalkCostExp = 1;  // @0x899
    s->gClimbCostExp = 1;  // @0x8a1
    s->gHealingCostExp = 1;  // @0x8a9
    s->gMutationExp = 4;  // @0x8b1
    s->gAnimalFoodValueExp = 2;  // @0x8be
    s->gPlantFoodValueExp = 2;  // @0x8c6
    s->gFilterFoodValueExp = 2;  // @0x8ce
    s->gFruitFoodValueExp = 2;  // @0x8d6
    s->gNectarFoodValueExp = 2;  // @0x8de
    s->gSeedsFoodValueExp = 2;  // @0x8e6
}

// _MakePhysicsConsistent 1:0x08ec (2114 B): derive working physics
// values from the *Exp globals.  Shift counts are the original's byte
// exponents; values below assume the in-game ranges (the original's
// 16-bit shifts would wrap/mask outside them -- see notes/lifting.md).
/* Exponents are file-controlled bytes; mask shift counts and
 * compute unsigned so crafted values cannot cause UB (invalid
 * shift / signed overflow).  In-game ranges are unchanged. */
static int clamp_shift(int n, int hi) {
    return n < 0 ? 0 : (n > hi ? hi : n);
}
static int32_t move_cost_value(int16_t base, int16_t exp) {
    const uint32_t v =
        (uint32_t)(uint16_t)base << clamp_shift(exp & 0xff, 31);
    return (int32_t)((int16_t)((uint16_t)v + 1u));
}
static int16_t health_cost_value(int ticks_exp, int16_t exp) {
    /* 1:0x0b5b: 16-bit ax=1; shl ax,cl(exp); sar ax,cl(ticks);
     * inc ax (s19 hunt6).  exp>=16 -> 0 before the sar. */
    const int e = exp & 0xff;
    int16_t ax = e >= 16 ? 0 : (int16_t)(1u << e);
    const int t = ticks_exp & 0x1f;
    ax = t >= 16 ? (ax < 0 ? -1 : 0) : (int16_t)(ax >> t);
    return (int16_t)(ax + 1);
}

void make_physics_consistent(SimState *s, const PhysicsHooks *hooks) {
    const int days_exp = s->gDaysPerYearExp & 0xff;
    const int ticks_exp = s->gTicksPerDayExp & 0xff;
    s->gDaysPerYear =
        (int16_t)(uint16_t)(1u << clamp_shift(days_exp, 31)); // @0x8f6
    s->gDaysPerYearM1 = (int16_t)(s->gDaysPerYear - 1);
    s->gDaysPerYearM1Div4 = (int16_t)(s->gDaysPerYearM1 & 0xfc);
    uint32_t ticks_per_year =
        (uint32_t)(uint16_t)(s->gDaysPerYear) <<
        clamp_shift(ticks_exp, 31);
    s->gYear = ticks_per_year
                  ? (int32_t)(
                        (uint32_t)(s->gTime) / ticks_per_year)
                  : 0;                                               // @0x950
    s->gVernalEquinox = (int16_t)((s->gDaysPerYear & ~4) >> 2);
    s->gSummerSolstice = (int16_t)((s->gDaysPerYear & ~2) >> 1);
    s->gAutunmalEquinox =
        (int16_t)(s->gVernalEquinox + s->gSummerSolstice);
    /* 1:0x0990: byte-count loop; days_exp=0 -> 255 shifts -> 0. */
    s->gPlantDeathOdds = days_exp == 0 ? 0 : (days_exp - 1 >= 31 ? 0 : 0x7fff8 >> (days_exp - 1));  // @0x98a
    if (s->gPlantDeathOdds == 0) s->gPlantDeathOdds = 1;
    /* 1:0x09c2: sar 0x7fff by (days_exp-4)&0x1f. */
    s->gNoSproutHealthLoss =
        (int16_t)(0x7fff >> ((days_exp - 4) & 0x1f));  // @0x9c2
    s->gTicksPerDay = (int16_t)((uint16_t)(
        (1u << clamp_shift(ticks_exp, 31)) - 1u));
    s->gGestationCostExp =
        (int16_t)(s->gPreGestationCostExp - s->gLifeSpanExp);
    s->gGrowthCostExp =
        (int16_t)(s->gPreGrowthCostExp - s->gLifeSpanExp);
    s->gMaxPlantHealthGain = days_exp > 18 ? 0 : 1 << (18 - days_exp);  // @0xa21
    s->gWalkUpCostExp = (int16_t)(s->gWalkCostExp + 1);

    const int16_t base =
        (int16_t)(0x2bc >> clamp_shift(ticks_exp, 31));
    s->gSwimCost = move_cost_value(base, s->gSwimCostExp);
    s->gWalkCost = move_cost_value(base, s->gWalkCostExp);
    s->gWalkUpCost = move_cost_value(base, s->gWalkUpCostExp);
    s->gClimbCost = move_cost_value(base, s->gClimbCostExp);
    s->gFlyCost = move_cost_value(base, s->gFlyCostExp);
    s->gMoveModeNRG[0] = 0;              // @0xb07
    s->gMoveModeNRG[1] = s->gFlyCost;
    s->gMoveModeNRG[2] = s->gWalkCost;
    s->gMoveModeNRG[3] = s->gClimbCost;
    s->gMoveModeNRG[4] = s->gSwimCost;
    s->gMoveModeNRG[5] = s->gWalkUpCost;

    s->gToxinHealthCost = health_cost_value(ticks_exp, s->gToxinHealthCostExp);
    // Plant toxin uses a different exponent combination (@0xb75):
    s->gPlantToxinHealthCost = (int16_t)((uint16_t)(
        (1u << clamp_shift(
             (s->gToxinHealthCostExp - days_exp + 4) & 0xff, 31)) +
        1u));
    s->gPlagueHealthCost = health_cost_value(ticks_exp, s->gPlagueHealthCostExp);
    s->gOldAgeHealthCost = health_cost_value(ticks_exp, s->gOldAgeHealthCostExp);
    s->gCrowdingHealthCost = health_cost_value(ticks_exp, s->gCrowdingHealthCostExp);

    const int32_t dloss_base[] = {0x200, 0x400, 0x800, 0xc00,
                                       0x1000, 0x1400, 0x1800, 0x1c00};
    for (int i = 0; i < 8; ++i)  // @0xbde
        /* 1:0x0bde: 32-bit wrap shift by full exp byte. */
        s->gDLoss[i] = (s->gBattleHealthCostExp & 0xff) >= 32
                           ? 0
                           : (int32_t)((uint32_t)dloss_base[i] <<
                                       (s->gBattleHealthCostExp & 0xff));
    {
        static const int32_t kALoss[8] = {0x1000, 0x800, 0x600, 0x400,
                                          0x320, 0x258, 0x190, 0xc8};
        memcpy(s->gALoss, kALoss, sizeof s->gALoss);
    }

    s->gGrowthUnitsPerTick =
        (int16_t)(0xff >> clamp_shift(ticks_exp, 31));
    if (s->gGrowthUnitsPerTick < 0xff) ++s->gGrowthUnitsPerTick;       // @0xd47
    s->gGrowthUnitsNoInc =
        (int16_t)(0xff - s->gGrowthUnitsPerTick);
    /* Session 23: negative crafted gLifeSpanExp made the shift
     * count huge (UBSan); clamp like the other physics shifts.
     * In-game exp 0..8 unchanged. */
    s->gBgRadLongVal =
        s->gLifeSpanExp > 8
            ? 0
            : (int32_t)(0xffu << clamp_shift(8 - s->gLifeSpanExp,
                                             31));  // @0xd61
    s->gBgPlantRadLongVal = (int32_t)((int64_t)s->gBgRadLongVal *
                                      s->gDaysPerYear);
    s->gMaxNumPlants = (int32_t)(
        ((uint32_t)(s->gNumCells) *
         (uint32_t)(s->gPlantNumFactor + 1)) >> 8);   // @0xda0
    /* 1:0x0dfa: 16-bit ax=0x32; shl ax,cl(factor-1); cwd. */
    s->gMaxNumAnimals =
        (s->gAnimalNumFactor == 0)
            ? s->gNumCells
            : (int32_t)(int16_t)(uint16_t)(
                  ((s->gAnimalNumFactor - 1) & 0xff) >= 16
                      ? 0
                      : 50u << ((s->gAnimalNumFactor - 1) & 0xff)); // @0xde2
    s->gDropSeedTickOdds =
        (int16_t)(0x40 >> clamp_shift(ticks_exp, 31));
    s->gRedrawWeather = 1;
    if (hooks && hooks->get_percent_daylight.fn) s->gSunFactor = hooks->get_percent_daylight.fn(hooks->get_percent_daylight.ctx);
    if (hooks && hooks->get_rain_temp_factor.fn) {
        s->gYearRainFactor =
            hooks->get_rain_temp_factor.fn(hooks->get_rain_temp_factor.ctx, s->gYearRainfallVar, s->gYearRainfallPeak);
        s->gYearTempFactor =
            hooks->get_rain_temp_factor.fn(hooks->get_rain_temp_factor.ctx, s->gYearTempVar, s->gYearTempPeak);
    }

    const uint32_t erosion = (uint8_t)(s->gErosionFactor);
    s->gSoilBioMassFactors[0] = 0;
    s->gSoilBioMassFactors[1] = (int32_t)((erosion >> 3) + 6);
    const uint32_t mult[] = {0xa0, 0x320, 0xfa0, 0x4e20, 0x186a0};
    const int32_t add[] = {0x10, 0x50, 0x190, 0x3e8, 0x7d0};
    for (int i = 0; i < 5; ++i)
        s->gSoilBioMassFactors[2 + i] =
            (int32_t)(((erosion * mult[i]) >> 8) + (uint32_t)add[i]);
    const int shifts[] = {4, 4, 5, 6, 7, 6, 5, 4};                   // @0xf73
    for (int i = 0; i < 8; ++i)
        s->gSoilClimateExt[i] = (uint8_t)(erosion >> shifts[i]);

    int32_t score = s->gHealingCostExp - s->gSeedsFoodValueExp -
                         s->gNectarFoodValueExp - s->gFruitFoodValueExp -
                         s->gFilterFoodValueExp - s->gPlantFoodValueExp -
                         s->gAnimalFoodValueExp + s->gPreGrowthCostExp +
                         s->gPreGestationCostExp + s->gPlantFoodFactor +
                         s->gPlantEvapFactor + s->gFlyCostExp + s->gClimbCostExp +
                         s->gWalkCostExp + s->gSwimCostExp +
                         s->gBattleHealthCostExp + s->gCrowdingHealthCostExp +
                         s->gOldAgeHealthCostExp + s->gPlagueHealthCostExp +
                         s->gToxinHealthCostExp - 0x2b;               // @0xfb4
    if ((uint16_t)(score) > 0x40) {
        s->gScoreFactor = 0x21b;                                      // @0x1087
    } else {
        // Lookup table in DGROUP at 0xcc (65 words, read from the file;
        // SS-relative in the original because SS = DGROUP).
        static const int16_t kScoreTable[65] = {
            1, 1, 1, 1, 2, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 5, 5, 6, 6, 7,
            7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 26, 28, 31,
            34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 117,
            129, 142, 156, 172, 189, 208, 229, 252, 277, 304, 335, 368,
            405, 446, 490};
        s->gScoreFactor = kScoreTable[(uint16_t)(score)];
    }

    switch (s->gMutationExp + 1) {  // jump table @0x10c4; others unchanged
        case 0: s->gReplicateErrorOffset = 0; break;
        case 1: s->gReplicateErrorOffset = 4; break;
        case 3: s->gReplicateErrorOffset = 8; break;
        case 5: s->gReplicateErrorOffset = 12; break;
        case 7: s->gReplicateErrorOffset = 16; break;
        case 9: s->gReplicateErrorOffset = 20; break;
        default: break;
    }
}

// _TurnOffDisasters 1:0x112e (116 B): clear every disaster-in-progress flag.
void turn_off_disasters(SimState *s) {
    s->gEndDroughtCount = 0;  // @0x1134
    s->gEndFloodCount = 0;  // @0x113c
    s->gPlagueInProgress = 0;  // @0x1144
    s->gSTDInProgress = 0;  // @0x114c
    s->gDisplayPlague = 0;  // @0x1154
    s->gFireInProgress = 0;  // @0x115c
    s->gHeatWaveInProgress = 0;  // @0x1164
    s->gColdWaveInProgress = 0;  // @0x116c
    s->gFloodInProgress = 0;  // @0x1174
    s->gDroughtInProgress = 0;  // @0x117c
    s->gPoacherInProgress = 0;  // @0x1184
    s->gPlagueOrSTDInProgress = 0;  // @0x118c
    s->gEndingDrought = 0;  // @0x1194
    s->gEndingFlood = 0;  // @0x119c
}

// _GetNumOnesChar 5:0x04fc: population count of a byte (Kernighan loop).
uint8_t get_num_ones_char(uint8_t v) {
    uint8_t n = 0;
    while (v) { ++n; v = (uint8_t)(v & (v - 1)); }
    return n;
}

// _BuildNumOnesTable 1:0x11a2 (32 B).
void build_num_ones_table(SimState *s) {
    for (int i = 0; i < 256; ++i)
        s->gNumOnesTable[i] = get_num_ones_char((uint8_t)(i));
}

// _SetDifficulty 1:0x11c2 (974 B): switch on gDifficultyLevel
// (0x7fc..0x7ff, 0x842; the 0x7fd case duplicates _InitializeLawsOfPhysics
// plus ticks/days exponents).  Common tail sets food-value exponents to 4
// (note: laws-of-physics alone sets 2).  Then, if _gData+0xbe == 2,
// _RecordHistory(0xff, 0xff, 0x2c) (10:0xd7ec).
void set_difficulty(SimState *s, const RecordHistoryFn *record_history) {
    switch (s->gDifficultyLevel) {
    case 0x7fc:
        s->gToxinHealthCostExp = 8;  // @0x11f3
        s->gPlagueHealthCostExp = 8;  // @0x11fb
        s->gOldAgeHealthCostExp = 8;  // @0x1203
        s->gCrowdingHealthCostExp = 8;  // @0x120b
        s->gBattleHealthCostExp = 8;  // @0x1213
        s->gSwimCostExp = 0;  // @0x121b
        s->gPlantEvapFactor = 5;  // @0x1226
        s->gPlantFoodFactor = 9;  // @0x1231
        s->gLifeSpanExp = 3;  // @0x123c
        s->gPreGestationCostExp = 6;  // @0x1247
        s->gPreGrowthCostExp = 12;  // @0x1252
        s->gWalkCostExp = 1;  // @0x1260
        s->gClimbCostExp = 1;  // @0x1268
        s->gFlyCostExp = 1;  // @0x1270
        s->gHealingCostExp = 1;  // @0x1278
        break;
    case 0x7fd:
        s->gTicksPerDayExp = 5;  // @0x1286
        s->gDaysPerYearExp = 4;  // @0x1298
        s->gToxinHealthCostExp = 8;  // @0x12ad
        s->gPlagueHealthCostExp = 8;  // @0x12b5
        s->gOldAgeHealthCostExp = 8;  // @0x12bd
        s->gCrowdingHealthCostExp = 8;  // @0x12c5
        s->gBattleHealthCostExp = 8;  // @0x12cd
        s->gSwimCostExp = 0;  // @0x12d5
        s->gPlantEvapFactor = 6;  // @0x12e0
        s->gPlantFoodFactor = 10;  // @0x12eb
        s->gFlyCostExp = 2;  // @0x12f9
        s->gLifeSpanExp = 2;  // @0x1301
        s->gYearDayLenVar = 127;  // @0x1309
        s->gYearRainfallVar = 63;  // @0x1315
        s->gYearTempVar = 63;  // @0x131d
        s->gYearRainfallPeak = 192;  // @0x1325
        s->gYearDayLenPeak = 0;  // @0x1331
        s->gYearTempPeak = 0;  // @0x1339
        s->gKrillOdds = 64;  // @0x1344
        s->gSunKrillOdds = 64;  // @0x134c
        s->gPreGestationCostExp = 5;  // @0x1354
        s->gPreGrowthCostExp = 11;  // @0x135f
        s->gWalkCostExp = 1;  // @0x136d
        s->gClimbCostExp = 1;  // @0x1375
        s->gHealingCostExp = 1;  // @0x137d
        s->gMutationExp = 4;  // @0x1385
        break;
    case 0x7fe:
        s->gToxinHealthCostExp = 9;  // @0x1399
        s->gPlagueHealthCostExp = 9;  // @0x13a1
        s->gOldAgeHealthCostExp = 9;  // @0x13a9
        s->gCrowdingHealthCostExp = 9;  // @0x13b1
        s->gBattleHealthCostExp = 9;  // @0x13b9
        s->gFlyCostExp = 3;  // @0x13c1
        s->gPlantEvapFactor = 7;  // @0x13cc
        s->gPlantFoodFactor = 11;  // @0x13d7
        s->gLifeSpanExp = 1;  // @0x13e2
        s->gPreGestationCostExp = 4;  // @0x13ed
        s->gPreGrowthCostExp = 10;  // @0x13f8
        s->gSwimCostExp = 2;  // @0x1406
        s->gWalkCostExp = 2;  // @0x140e
        s->gClimbCostExp = 2;  // @0x1416
        s->gHealingCostExp = 2;  // @0x141e
        break;
    case 0x7ff:
        s->gToxinHealthCostExp = 10;  // @0x142f
        s->gPlagueHealthCostExp = 10;  // @0x1437
        s->gOldAgeHealthCostExp = 10;  // @0x143f
        s->gCrowdingHealthCostExp = 10;  // @0x1447
        s->gBattleHealthCostExp = 10;  // @0x144f
        s->gFlyCostExp = 4;  // @0x1457
        s->gPlantEvapFactor = 8;  // @0x1462
        s->gPlantFoodFactor = 12;  // @0x146d
        s->gLifeSpanExp = 1;  // @0x1478
        s->gPreGrowthCostExp = 9;  // @0x1483
        s->gSwimCostExp = 3;  // @0x1491
        s->gWalkCostExp = 3;  // @0x1499
        s->gClimbCostExp = 3;  // @0x14a1
        s->gPreGestationCostExp = 3;  // @0x14a9
        s->gHealingCostExp = 3;  // @0x14b1
        break;
    case 0x842:
        s->gPlantFoodFactor = 8;  // @0x14be
        s->gPlantEvapFactor = 4;  // @0x14cc
        s->gLifeSpanExp = 4;  // @0x14d4
        s->gToxinHealthCostExp = 7;  // @0x14df
        s->gPlagueHealthCostExp = 7;  // @0x14e7
        s->gOldAgeHealthCostExp = 7;  // @0x14ef
        s->gCrowdingHealthCostExp = 7;  // @0x14f7
        s->gBattleHealthCostExp = 7;  // @0x14ff
        s->gPreGestationCostExp = 7;  // @0x1507
        s->gPreGrowthCostExp = 13;  // @0x150f
        s->gSwimCostExp = 0;  // @0x151c
        s->gWalkCostExp = 0;  // @0x1524
        s->gClimbCostExp = 0;  // @0x152c
        s->gFlyCostExp = 0;  // @0x1534
        s->gHealingCostExp = 0;  // @0x153c
        break;
    default: break;  // @0x11e9: no physics writes
    }
    if (s->gDifficultyLevel == 0x7fc || s->gDifficultyLevel == 0x7fd ||
        s->gDifficultyLevel == 0x7fe || s->gDifficultyLevel == 0x7ff ||
        s->gDifficultyLevel == 0x842) {  // common tail @0x1540
        s->gAnimalFoodValueExp = 4;  // @0x1546
        s->gPlantFoodValueExp = 4;  // @0x154e
        s->gFilterFoodValueExp = 4;  // @0x1556
        s->gFruitFoodValueExp = 4;  // @0x155e
        s->gNectarFoodValueExp = 4;  // @0x1566
        s->gSeedsFoodValueExp = 4;  // @0x156e
    }
    if (s->gDataWordBe == 2 && record_history && record_history->fn)  // @0x1576
        record_history->fn(record_history->ctx, 0xff, 0xff, 0x2c);
}

// _EraseHistory 1:0x1590 (36 B).
void erase_history(SimState *s) {
    memset(s->gHistEvent, 0, sizeof s->gHistEvent);  // rep stos 100 words @0x159d
    s->gHistEventNextToWrite = 0;  // @0x15a3
    s->gRedrawCensus = 1;  // @0x15ab
}

// _InitGlobals 1:0x15b4 (1486 B): startup defaults.  Several SIMINIT
// helpers are inlined here by the compiler; we call the lifted versions
// (write-for-write identical, verified in notes/lifting.md).  The
// _InitSim/_InitializeLawsOfPhysics bodies are also inlined; their
// assignments are kept inline below because extra fields interleave.
void init_globals(SimState *s, SimRng *rng,
                  const RecordHistoryFn *record_history,
                  const ShowSplashWindowFn *show_splash_window,
                  const AllocAMapFn *alloc_a_map) {
    // Seed first (@0x15b6): time-based, then re-apply via both setters.
    int16_t seed = make_rand_seed_now();
    SimRng_set_qrand_seed(rng, seed);              // cwd sign-extension in original
    SimRng_set_srand_seed(rng, SimRng_get_qrand_seed(rng));
    s->cellLo = 0;  // @0x15df
    s->cellHi1 = 0;  // @0x15eb
    s->gAnimalCell = 0;  // @0x15f7
    s->gPlantCell = 0;  // @0x1603
    s->gPlantPtrs = 0;  // @0x160f
    s->gTrailCell = 0;  // @0x161b
    memset(s->dgroupHandleWords, 0, sizeof s->dgroupHandleWords);  // six unnamed DGROUP words @0x161f..0x162e
    s->gLastDawdleTime = 0;  // @0x1639
    s->gSunMoonRadius7 = s->gSunMoonRadius * 7 / 10;   // @0x1640..0x1670
    s->gSunMoonRadius11 = s->gSunMoonRadius * 11 / 10; // @0x1679..0x16a0
    build_num_ones_table(s);          // inlined @0x16a9
    initialize_dither_maps(s);        // call @0x16c8
    initialize_direction_bit_table(s);// inlined @0x16cf
    initialize_move_weight_array(s);  // inlined @0x16ff
    s->gMapPixelsH = 512;  // @0x1739
    s->gMapPixelsV = 256;  // @0x1744
    s->gLastScore = 0;  // @0x1755
    init_some_common_stuff(s);        // call @0x175b
    s->gHillEditOnBool = -1;  // @0x1765
    s->gWaterEditOnBool = -1;  // @0x176d
    s->gRocksEditOnBool = -1;  // @0x1775
    s->gPoisonEditOnBool = -1;  // @0x177d
    s->gMutagenEditOnBool = -1;  // @0x1785
    s->gBioSelectEditOnBool = -1;  // @0x178d
    s->gFoodEditOnBool = -1;  // @0x1795
    s->gBioEditTool = 9999;  // @0x179d
    s->gLifeOpsTool = 1;  // @0x17a8
    s->gTime = 0;  // @0x17b9
    s->gTheSeason = 128;  // @0x17c1
    s->gYear = 0;  // @0x17d0
    s->gDay = 0;  // @0x17dc
    s->gTimeOfDay = 0;  // @0x17e8
    s->gHiliteOrgot = 0;  // @0x17f4
    s->gDriveHiliteOrgot = 0;  // @0x17fc
    s->gLastWorldSizeAllocated = -1;  // @0x1804
    s->gTheSelectedScenario = 6;  // @0x180f
    s->gPlantNumFactor = 63;  // @0x181a
    s->gAnimalNumFactor = 4;  // @0x1824
    s->gErosionFactor = 127;  // @0x182e
    s->gTempEditOnBool = 0;  // @0x1838
    s->gMoistEditOnBool = 0;  // @0x1840
    s->gDayOfSeason = 0;  // @0x1848
    s->gTutorCurrMsg = 0;  // @0x1850
    s->gCensusWindowOpen = 0;  // @0x185c
    s->gLastCensusWindowOpen = 2024;  // @0x1864
    s->gLifeOpsToolOn = 1;  // @0x1876
    s->gShowExtinction = 1;  // @0x187e
    s->gAttractDaysDown = 1;  // @0x1886
    s->gAttractSpeciesX = 0;  // @0x1894
    s->gAttractSpeciesY = 0;  // @0x18a0
    s->gEasterEgg = 0;  // @0x18ac
    s->gWorldPopulation = 0;  // @0x18b8
    s->gAnimalPopulation = 0;  // @0x18c4
    s->gPlantPopulation = 0;  // @0x18d0
    s->gMakeClones = 0;  // @0x18d8
    s->gNoDisasters = 0;  // @0x18e0
    s->gAllPopulate = 0;  // @0x18e8
    s->gWorldSize = 0;  // @0x18f0
    s->gShowTutorMsgNums = 0;  // @0x18f8
    s->gAnimalGenomeEdOpen = 0;  // @0x1900
    s->gPopulateDialogOpen = 0;  // @0x1908
    s->gPhysicsDialogOpen = 0;  // @0x1910
    s->gBuildWorldDialogOpen = 0;  // @0x1918
    s->gEditingSpeciesProto = 0;  // @0x1920
    s->gDelayCensusWindChange = 0;  // @0x1928
    s->gMapNeedsRedraw = 0;  // @0x1930
    s->gCensusWindID = 0;  // @0x1938
    s->gBackToWebWindow = 0;  // @0x1940
    s->gShowAttractWindow = 0;  // @0x1948
    s->gNumAnimalSpecies = 0;  // @0x1950
    s->gNumPlantSpecies = 0;  // @0x1958
    memset(s->gZoo, 0, sizeof s->gZoo);            // rep stos 64 words @0x1966
    memset(s->gLeaf, 0, sizeof s->gLeaf);           // rep stos 64 words @0x1972
    memset(s->gHistEvent, 0, sizeof s->gHistEvent);      // rep stos 100 words @0x197e
    s->gHistEventNextToWrite = 0;  // @0x1984
    memset(s->gKrillPredStats, 0, sizeof s->gKrillPredStats); // rep stos 64 words @0x1992
    s->gTicksPerDayExp = 5;  // @0x1998
    s->gDaysPerYearExp = 4;  // @0x19a7
    s->gToxinHealthCostExp = 8;  // @0x19b9
    s->gPlagueHealthCostExp = 8;  // @0x19c1
    s->gOldAgeHealthCostExp = 8;  // @0x19c9
    s->gCrowdingHealthCostExp = 8;  // @0x19d1
    s->gBattleHealthCostExp = 8;  // @0x19d9
    s->gSwimCostExp = 0;  // @0x19e1
    s->gPlantEvapFactor = 6;  // @0x19ec
    s->gPlantFoodFactor = 10;  // @0x19f7
    s->gFlyCostExp = 2;  // @0x1a05
    s->gLifeSpanExp = 2;  // @0x1a0d
    s->gYearDayLenVar = 127;  // @0x1a15
    s->gYearRainfallVar = 63;  // @0x1a21
    s->gYearTempVar = 63;  // @0x1a29
    s->gYearRainfallPeak = 192;  // @0x1a31
    s->gYearDayLenPeak = 0;  // @0x1a3d
    s->gYearTempPeak = 0;  // @0x1a45
    s->gKrillOdds = 64;  // @0x1a50
    s->gSunKrillOdds = 64;  // @0x1a58
    s->gPreGestationCostExp = 5;  // @0x1a60
    s->gPreGrowthCostExp = 11;  // @0x1a6b
    s->gWalkCostExp = 1;  // @0x1a79
    s->gClimbCostExp = 1;  // @0x1a81
    s->gHealingCostExp = 1;  // @0x1a89
    s->gMutationExp = 4;  // @0x1a91
    s->gAnimalFoodValueExp = 2;  // @0x1a9e
    s->gPlantFoodValueExp = 2;  // @0x1aa6
    s->gFilterFoodValueExp = 2;  // @0x1aae
    s->gFruitFoodValueExp = 2;  // @0x1ab6
    s->gNectarFoodValueExp = 2;  // @0x1abe
    s->gSeedsFoodValueExp = 2;  // @0x1ac6
    s->gDifficultyLevel = 2114;  // @0x1ad1
    s->gLastKnownDifficulty = 2114;  // @0x1ad9
    set_difficulty(s, record_history);  // call @0x1adf
    make_physics_consistent(s, NULL);         // call @0x1ae4
    s->gRedrawBioLab = 0;  // @0x1aed
    s->gRedrawCensus = 0;  // @0x1af5
    s->gRedrawWeather = 0;  // @0x1afd
    s->gRedrawPhenotype = 0;  // @0x1b05
    s->gRedrawDashboard = 0;  // @0x1b0d
    s->gDrawHelp = 0;  // @0x1b15
    s->gEditRectDrawn = 0;  // @0x1b1d
    if (s->gControlKey == 0) {  // @0x1b25
        int mode = 1;
        if (s->gOptionKey != 0) mode = 3;
        if (s->gCommandKey != 0) mode |= 4;
        if (show_splash_window && show_splash_window->fn) show_splash_window->fn(show_splash_window->ctx, mode);  // 5:0x82 (stub there)
    }
    s->gMapAllocFailedOnce = 0;  // @0x1b58
    if (alloc_a_map && alloc_a_map->fn) alloc_a_map->fn(alloc_a_map->ctx);  // _AllocAMap 5:0x25e0
    s->gClipCopy = 0;  // @0x1b6a
    s->gTutorDontRecurse = 0;  // @0x1b72
    s->gTutorMenuInstalled = 0;  // @0x1b7a
}

