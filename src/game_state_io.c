// See game_state_io.h and notes/biogamerec.md.  Field tables were
// generated from the Ghidra decompilation of both converters and
// cross-checked for exact symmetry; do not hand-edit single rows
// without re-checking both directions.
#include "game_state_io.h"

#include <string.h>


static uint16_t be16u(const uint8_t * p) {
    return (uint16_t)((p[0] << 8) | p[1]);
}
static int16_t be16(const uint8_t * p) {
    return (int16_t)(be16u(p));
}
static uint32_t be32u(const uint8_t * p) {
    return ((uint32_t)(p[0]) << 24) |
           ((uint32_t)(p[1]) << 16) |
           ((uint32_t)(p[2]) << 8) |
           (uint32_t)(p[3]);
}
static int32_t be32(const uint8_t * p) {
    return (int32_t)(be32u(p));
}
static void put_be16u(uint8_t * p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)(v);
}
static void put_be16(uint8_t * p, int16_t v) {
    put_be16u(p, (uint16_t)(v));
}
static void put_be32u(uint8_t * p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)(v);
}
static void put_be32(uint8_t * p, int32_t v) {
    put_be32u(p, (uint32_t)(v));
}


static bool gs_fail(SlString *error, const char *msg) {
    if (error) sl_string_assign(error, msg);
    return false;
}
void BioGameState_init(BioGameState *self) { memset(self, 0, sizeof *self); }
void BioGameState_free(BioGameState *self) { BioGameState_init(self); }
void DawdlePlan_init(DawdlePlan *self) { memset(self, 0, sizeof *self); }
void DawdlePlan_free(DawdlePlan *self) { DawdlePlan_init(self); }
void EditedWorldView_init(EditedWorldView *self) {
    memset(self, 0, sizeof *self);
}
void EditedWorldView_free(EditedWorldView *self) {
    EditedWorldView_init(self);
}
static void clear_member_vec(MemberRecordVec *v) {
    size_t i;
    for (i = 0; i < v->size; ++i) MemberRecord_free(&v->data[i]);
    v->size = 0;
}

bool decode_bio_game_rec(const uint8_t * data, size_t size,
                         BioGameState * out) {
    if (data == NULL || out == NULL || size != kBioGameRecSize)
        return false;
    BioGameState_init(out);
    out->rng_seed = be32(data + 0x000);
    out->gToxinHealthCostExp = be16(data + 0x004);
    out->gPlagueHealthCostExp = be16(data + 0x006);
    out->gOldAgeHealthCostExp = be16(data + 0x008);
    out->gCrowdingHealthCostExp = be16(data + 0x00a);
    out->gBattleHealthCostExp = be16(data + 0x00c);
    out->gSwimCostExp = be16(data + 0x00e);
    out->gWalkCostExp = be16(data + 0x010);
    out->gWalkUpCostExp = be16(data + 0x012);
    out->gClimbCostExp = be16(data + 0x014);
    out->gFlyCostExp = be16(data + 0x016);
    out->gPlantEvapFactor = be16(data + 0x018);
    out->gPlantFoodFactor = be16(data + 0x01a);
    out->gGestationCostExp = be16(data + 0x01c);
    out->gGrowthCostExp = be16(data + 0x01e);
    out->gPreGestationCostExp = be16(data + 0x020);
    out->gPreGrowthCostExp = be16(data + 0x022);
    out->gHealingCostExp = be16(data + 0x024);
    out->gLifeSpanExp = be16(data + 0x026);
    out->gMutationExp = be16(data + 0x028);
    out->gAnimalFoodValueExp = data[0x02a];
    out->gPlantFoodValueExp = data[0x02b];
    out->gFilterFoodValueExp = data[0x02c];
    out->gFruitFoodValueExp = data[0x02d];
    out->gNectarFoodValueExp = data[0x02e];
    out->gSeedsFoodValueExp = data[0x02f];
    out->gEndDroughtCount = be16(data + 0x0b4);
    out->gEndFloodCount = be16(data + 0x0b6);
    out->gDozerCellnum = be32(data + 0x0b8);
    out->gDozerDir = data[0x0bc];
    out->gPlantNumFactor = data[0x0bd];
    out->gAnimalNumFactor = data[0x0be];
    out->gErosionFactor = data[0x0bf];
    out->gYearDayLenVar = data[0x0c0];
    out->gYearRainfallVar = data[0x0c1];
    out->gYearTempVar = data[0x0c2];
    out->gYearDayLenPeak = data[0x0c3];
    out->gYearRainfallPeak = data[0x0c4];
    out->gYearTempPeak = data[0x0c5];
    out->gDifficultyLevel = be16(data + 0x0c6);
    out->gLastKnownDifficulty = be16(data + 0x0c8);
    out->gTutorCurrMsg = be16(data + 0x0ca);
    out->gRedGraphSel = data[0x0cc];
    out->gBlueGraphSel = data[0x0cd];
    out->gGreenGraphSel = data[0x0ce];
    out->gYellowGraphSel = data[0x0cf];
    out->gGraphMySelectedSpeciesRed = be16(data + 0x0d2);
    out->gGraphMySelectedSpeciesBlue = be16(data + 0x0d4);
    out->gGraphMySelectedSpeciesGreen = be16(data + 0x0d6);
    out->gGraphMySelectedSpeciesYellow = be16(data + 0x0d8);
    out->gTime = be32(data + 0x0da);
    out->gTicksPerDayExp = be32(data + 0x0de);
    out->gDaysPerYearExp = be32(data + 0x0e2);
    out->gTheSeason = be16(data + 0x0e6);
    out->gDayOfSeason = be16(data + 0x0e8);
    out->gTheSelectedScenario = be16(data + 0x0ea);
    out->gWorldSize = be16(data + 0x0ec);
    out->gSeasonalPct = be16(data + 0x0ee);
    out->gRegionalPct = be16(data + 0x0f0);
    out->gMountainsPct = be16(data + 0x0f2);
    out->gWaterPct = be16(data + 0x0f4);
    out->gTempPct = be16(data + 0x0f6);
    out->gHumidPct = be16(data + 0x0f8);
    out->gToxinsPct = be16(data + 0x0fa);
    out->gMutagensPct = be16(data + 0x0fc);
    out->gFoodPct = be16(data + 0x0fe);
    out->gWallsPct = be16(data + 0x100);
    out->gMapTempOn = be16(data + 0x102);
    out->gMapMoistOn = be16(data + 0x104);
    out->gMapHillOn = be16(data + 0x106);
    out->gMapH20On = be16(data + 0x108);
    out->gMapRockOn = be16(data + 0x10a);
    out->gMapSoilOn = be16(data + 0x10c);
    out->gMapPoisonOn = be16(data + 0x10e);
    out->gMapMutagenOn = be16(data + 0x110);
    out->gMapBioOn = be16(data + 0x112);
    out->gMapFoodOn = be16(data + 0x114);
    out->gMapTrailOn = be16(data + 0x116);
    out->gThingsToCreate = be16(data + 0x118);
    out->gMarchingMutantNum = be16(data + 0x11e);
    out->gLeafMutantNum = be32(data + 0x120);
    out->gMeatMutantNum = be32(data + 0x124);
    out->gMortSelectedSpecies = be16(data + 0x128);
    out->gGeneSpeciesNum = be16(data + 0x12a);
    out->gPopSelectedSpecies = be16(data + 0x12c);
    out->gWebSpecies = be16(data + 0x12e);
    out->gHistEventNextToWrite = data[0x518];
    out->gNumCrossOvers = data[0x519];
    { const uint32_t w = be32u(data + 0x0b0);
      out->gNoDisasters = (w & 0x1u) ? 1 : 0;
      out->gPlagueInProgress = (w & 0x2u) ? 1 : 0;
      out->gSTDInProgress = (w & 0x4u) ? 1 : 0;
      out->gPlagueOrSTDInProgress = (w & 0x8u) ? 1 : 0;
      out->gDisplayPlague = (w & 0x10u) ? 1 : 0;
      out->gFireInProgress = (w & 0x20u) ? 1 : 0;
      out->gHeatWaveInProgress = (w & 0x40u) ? 1 : 0;
      out->gColdWaveInProgress = (w & 0x80u) ? 1 : 0;
      out->gFloodInProgress = (w & 0x100u) ? 1 : 0;
      out->gPoacherInProgress = (w & 0x200u) ? 1 : 0;
      out->gDroughtInProgress = (w & 0x400u) ? 1 : 0;
      out->gAutoHeatDisaster = (w & 0x800u) ? 1 : 0;
      out->gAutoColdDisaster = (w & 0x1000u) ? 1 : 0;
      out->gAutoFloodDisaster = (w & 0x2000u) ? 1 : 0;
      out->gAutoDroughtDisaster = (w & 0x4000u) ? 1 : 0;
      out->gAutoPlagueDisaster = (w & 0x8000u) ? 1 : 0;
    }
    { const uint32_t w = be32u(data + 0x0b0) >> 16;
      out->gAutoSTDDisaster = (w & 0x1u) ? 1 : 0;
      out->gAutoPoacherDisaster = (w & 0x2u) ? 1 : 0;
      out->gAutoFireDisaster = (w & 0x4u) ? 1 : 0;
      out->gEndingDrought = (w & 0x8u) ? 1 : 0;
      out->gEndingFlood = (w & 0x10u) ? 1 : 0;
    }
    { const uint16_t w = be16u(data + 0x0d0);
      out->gGraphAllDownRed = (w & 0x1u) ? 1 : 0;
      out->gGraphAnimalDownRed = (w & 0x2u) ? 1 : 0;
      out->gGraphAllDownBlue = (w & 0x4u) ? 1 : 0;
      out->gGraphAnimalDownBlue = (w & 0x8u) ? 1 : 0;
      out->gGraphAllDownGreen = (w & 0x10u) ? 1 : 0;
      out->gGraphAnimalDownGreen = (w & 0x20u) ? 1 : 0;
      out->gGraphAllDownYellow = (w & 0x40u) ? 1 : 0;
      out->gGraphAnimalDownYellow = (w & 0x80u) ? 1 : 0;
      out->gGraphScalesDayDown = (w & 0x100u) ? 1 : 0;
      out->gAllStatsOn = (w & 0x200u) ? 1 : 0;
    }
    { const uint32_t w = be32u(data + 0x11a);
      out->gShowWorldSteps = (w & 0x1u) ? 1 : 0;
      out->gMakeLakes = (w & 0x2u) ? 1 : 0;
      out->gSeasonalChanges = (w & 0x4u) ? 1 : 0;
      out->gLifeChangesClimate = (w & 0x8u) ? 1 : 0;
      out->gAutoSpeciateOn = (w & 0x10u) ? 1 : 0;
      out->gMortAllDown = (w & 0x20u) ? 1 : 0;
      out->gMortAnimalDown = (w & 0x40u) ? 1 : 0;
      out->gMortAllDeathsUp = (w & 0x80u) ? 1 : 0;
      out->gGeneAllDown = (w & 0x100u) ? 1 : 0;
      out->gGeneAnimalDown = (w & 0x200u) ? 1 : 0;
      out->gColorButtonUp = (w & 0x400u) ? 1 : 0;
      out->gCensusPopAnimalsDown = (w & 0x800u) ? 1 : 0;
      out->gWebAnimalsDown = (w & 0x1000u) ? 1 : 0;
      out->gWebShowOneDown = (w & 0x2000u) ? 1 : 0;
      out->gUseAlternateGA = (w & 0x4000u) ? 1 : 0;
      out->gCreateCarnivoreMutants = (w & 0x8000u) ? 1 : 0;
    }
    { const uint32_t w = be32u(data + 0x11a) >> 16;
      out->gCreateFilterMutants = (w & 0x1u) ? 1 : 0;
      out->gCreateImmortalMutants = (w & 0x2u) ? 1 : 0;
      out->gDoRandomMutants = (w & 0x4u) ? 1 : 0;
      out->gDoAnimalMutants = (w & 0x8u) ? 1 : 0;
      out->gDoPlantMutants = (w & 0x10u) ? 1 : 0;
      out->gShowMutantMenu = (w & 0x20u) ? 1 : 0;
      out->gMutantMenuInstalled = (w & 0x40u) ? 1 : 0;
      out->gDoVerification = (w & 0x80u) ? 1 : 0;
      out->gTallWalls = (w & 0x100u) ? 1 : 0;
      out->gRovingFoodSources = (w & 0x200u) ? 1 : 0;
    }
    out->gTrailRedraw = out->gMapTrailOn != 0 ? 4 : 0;
    for (size_t i = 0; i < sizeof out->gKrillPredStats / sizeof out->gKrillPredStats[0]; ++i)
        out->gKrillPredStats[i] = be32(data + 0x030 + 4 * i);
    for (size_t i = 0; i < sizeof out->gHistYear / sizeof out->gHistYear[0]; ++i)
        out->gHistYear[i] = be16(data + 0x130 + 2 * i);
    memcpy(out->gHistDay, data + 0x2c0, sizeof out->gHistDay);
    memcpy(out->gHistEvent, data + 0x388, sizeof out->gHistEvent);
    memcpy(out->gHistSpecies, data + 0x450,
                sizeof out->gHistSpecies);
    memcpy(out->gMeatGeneOrder, data + 0x51a,
                sizeof out->gMeatGeneOrder);
    memcpy(out->gLeafGeneOrder, data + 0x53a,
                sizeof out->gLeafGeneOrder);
    return true;
}

bool encode_bio_game_rec(const BioGameState *in, uint8_t *out,
                         size_t size) {
    if (out == NULL || size != kBioGameRecSize) return false;
    put_be32(out + 0x000, in->rng_seed);
    put_be16(out + 0x004, in->gToxinHealthCostExp);
    put_be16(out + 0x006, in->gPlagueHealthCostExp);
    put_be16(out + 0x008, in->gOldAgeHealthCostExp);
    put_be16(out + 0x00a, in->gCrowdingHealthCostExp);
    put_be16(out + 0x00c, in->gBattleHealthCostExp);
    put_be16(out + 0x00e, in->gSwimCostExp);
    put_be16(out + 0x010, in->gWalkCostExp);
    put_be16(out + 0x012, in->gWalkUpCostExp);
    put_be16(out + 0x014, in->gClimbCostExp);
    put_be16(out + 0x016, in->gFlyCostExp);
    put_be16(out + 0x018, in->gPlantEvapFactor);
    put_be16(out + 0x01a, in->gPlantFoodFactor);
    put_be16(out + 0x01c, in->gGestationCostExp);
    put_be16(out + 0x01e, in->gGrowthCostExp);
    put_be16(out + 0x020, in->gPreGestationCostExp);
    put_be16(out + 0x022, in->gPreGrowthCostExp);
    put_be16(out + 0x024, in->gHealingCostExp);
    put_be16(out + 0x026, in->gLifeSpanExp);
    put_be16(out + 0x028, in->gMutationExp);
    out[0x02a] = in->gAnimalFoodValueExp;
    out[0x02b] = in->gPlantFoodValueExp;
    out[0x02c] = in->gFilterFoodValueExp;
    out[0x02d] = in->gFruitFoodValueExp;
    out[0x02e] = in->gNectarFoodValueExp;
    out[0x02f] = in->gSeedsFoodValueExp;
    put_be16(out + 0x0b4, in->gEndDroughtCount);
    put_be16(out + 0x0b6, in->gEndFloodCount);
    put_be32(out + 0x0b8, in->gDozerCellnum);
    out[0x0bc] = in->gDozerDir;
    out[0x0bd] = in->gPlantNumFactor;
    out[0x0be] = in->gAnimalNumFactor;
    out[0x0bf] = in->gErosionFactor;
    out[0x0c0] = in->gYearDayLenVar;
    out[0x0c1] = in->gYearRainfallVar;
    out[0x0c2] = in->gYearTempVar;
    out[0x0c3] = in->gYearDayLenPeak;
    out[0x0c4] = in->gYearRainfallPeak;
    out[0x0c5] = in->gYearTempPeak;
    put_be16(out + 0x0c6, in->gDifficultyLevel);
    put_be16(out + 0x0c8, in->gLastKnownDifficulty);
    put_be16(out + 0x0ca, in->gTutorCurrMsg);
    out[0x0cc] = in->gRedGraphSel;
    out[0x0cd] = in->gBlueGraphSel;
    out[0x0ce] = in->gGreenGraphSel;
    out[0x0cf] = in->gYellowGraphSel;
    put_be16(out + 0x0d2, in->gGraphMySelectedSpeciesRed);
    put_be16(out + 0x0d4, in->gGraphMySelectedSpeciesBlue);
    put_be16(out + 0x0d6, in->gGraphMySelectedSpeciesGreen);
    put_be16(out + 0x0d8, in->gGraphMySelectedSpeciesYellow);
    put_be32(out + 0x0da, in->gTime);
    put_be32(out + 0x0de, in->gTicksPerDayExp);
    put_be32(out + 0x0e2, in->gDaysPerYearExp);
    put_be16(out + 0x0e6, in->gTheSeason);
    put_be16(out + 0x0e8, in->gDayOfSeason);
    put_be16(out + 0x0ea, in->gTheSelectedScenario);
    put_be16(out + 0x0ec, in->gWorldSize);
    put_be16(out + 0x0ee, in->gSeasonalPct);
    put_be16(out + 0x0f0, in->gRegionalPct);
    put_be16(out + 0x0f2, in->gMountainsPct);
    put_be16(out + 0x0f4, in->gWaterPct);
    put_be16(out + 0x0f6, in->gTempPct);
    put_be16(out + 0x0f8, in->gHumidPct);
    put_be16(out + 0x0fa, in->gToxinsPct);
    put_be16(out + 0x0fc, in->gMutagensPct);
    put_be16(out + 0x0fe, in->gFoodPct);
    put_be16(out + 0x100, in->gWallsPct);
    put_be16(out + 0x102, in->gMapTempOn);
    put_be16(out + 0x104, in->gMapMoistOn);
    put_be16(out + 0x106, in->gMapHillOn);
    put_be16(out + 0x108, in->gMapH20On);
    put_be16(out + 0x10a, in->gMapRockOn);
    put_be16(out + 0x10c, in->gMapSoilOn);
    put_be16(out + 0x10e, in->gMapPoisonOn);
    put_be16(out + 0x110, in->gMapMutagenOn);
    put_be16(out + 0x112, in->gMapBioOn);
    put_be16(out + 0x114, in->gMapFoodOn);
    put_be16(out + 0x116, in->gMapTrailOn);
    put_be16(out + 0x118, in->gThingsToCreate);
    put_be16(out + 0x11e, in->gMarchingMutantNum);
    put_be32(out + 0x120, in->gLeafMutantNum);
    put_be32(out + 0x124, in->gMeatMutantNum);
    put_be16(out + 0x128, in->gMortSelectedSpecies);
    put_be16(out + 0x12a, in->gGeneSpeciesNum);
    put_be16(out + 0x12c, in->gPopSelectedSpecies);
    put_be16(out + 0x12e, in->gWebSpecies);
    out[0x518] = in->gHistEventNextToWrite;
    out[0x519] = in->gNumCrossOvers;
    { uint32_t w = 0;
      if (in->gNoDisasters != 0) w |= 0x1u;
      if (in->gPlagueInProgress != 0) w |= 0x2u;
      if (in->gSTDInProgress != 0) w |= 0x4u;
      if (in->gPlagueOrSTDInProgress != 0) w |= 0x8u;
      if (in->gDisplayPlague != 0) w |= 0x10u;
      if (in->gFireInProgress != 0) w |= 0x20u;
      if (in->gHeatWaveInProgress != 0) w |= 0x40u;
      if (in->gColdWaveInProgress != 0) w |= 0x80u;
      if (in->gFloodInProgress != 0) w |= 0x100u;
      if (in->gPoacherInProgress != 0) w |= 0x200u;
      if (in->gDroughtInProgress != 0) w |= 0x400u;
      if (in->gAutoHeatDisaster != 0) w |= 0x800u;
      if (in->gAutoColdDisaster != 0) w |= 0x1000u;
      if (in->gAutoFloodDisaster != 0) w |= 0x2000u;
      if (in->gAutoDroughtDisaster != 0) w |= 0x4000u;
      if (in->gAutoPlagueDisaster != 0) w |= 0x8000u;
      if (in->gAutoSTDDisaster != 0) w |= 0x1u << 16;
      if (in->gAutoPoacherDisaster != 0) w |= 0x2u << 16;
      if (in->gAutoFireDisaster != 0) w |= 0x4u << 16;
      if (in->gEndingDrought != 0) w |= 0x8u << 16;
      if (in->gEndingFlood != 0) w |= 0x10u << 16;
      put_be32u(out + 0x0b0, w); }
    { uint16_t w = 0;
      if (in->gGraphAllDownRed != 0) w |= 0x1u;
      if (in->gGraphAnimalDownRed != 0) w |= 0x2u;
      if (in->gGraphAllDownBlue != 0) w |= 0x4u;
      if (in->gGraphAnimalDownBlue != 0) w |= 0x8u;
      if (in->gGraphAllDownGreen != 0) w |= 0x10u;
      if (in->gGraphAnimalDownGreen != 0) w |= 0x20u;
      if (in->gGraphAllDownYellow != 0) w |= 0x40u;
      if (in->gGraphAnimalDownYellow != 0) w |= 0x80u;
      if (in->gGraphScalesDayDown != 0) w |= 0x100u;
      if (in->gAllStatsOn != 0) w |= 0x200u;
      put_be16u(out + 0x0d0, w); }
    { uint32_t w = 0;
      if (in->gShowWorldSteps != 0) w |= 0x1u;
      if (in->gMakeLakes != 0) w |= 0x2u;
      if (in->gSeasonalChanges != 0) w |= 0x4u;
      if (in->gLifeChangesClimate != 0) w |= 0x8u;
      if (in->gAutoSpeciateOn != 0) w |= 0x10u;
      if (in->gMortAllDown != 0) w |= 0x20u;
      if (in->gMortAnimalDown != 0) w |= 0x40u;
      if (in->gMortAllDeathsUp != 0) w |= 0x80u;
      if (in->gGeneAllDown != 0) w |= 0x100u;
      if (in->gGeneAnimalDown != 0) w |= 0x200u;
      if (in->gColorButtonUp != 0) w |= 0x400u;
      if (in->gCensusPopAnimalsDown != 0) w |= 0x800u;
      if (in->gWebAnimalsDown != 0) w |= 0x1000u;
      if (in->gWebShowOneDown != 0) w |= 0x2000u;
      if (in->gUseAlternateGA != 0) w |= 0x4000u;
      if (in->gCreateCarnivoreMutants != 0) w |= 0x8000u;
      if (in->gCreateFilterMutants != 0) w |= 0x1u << 16;
      if (in->gCreateImmortalMutants != 0) w |= 0x2u << 16;
      if (in->gDoRandomMutants != 0) w |= 0x4u << 16;
      if (in->gDoAnimalMutants != 0) w |= 0x8u << 16;
      if (in->gDoPlantMutants != 0) w |= 0x10u << 16;
      if (in->gShowMutantMenu != 0) w |= 0x20u << 16;
      if (in->gMutantMenuInstalled != 0) w |= 0x40u << 16;
      if (in->gDoVerification != 0) w |= 0x80u << 16;
      if (in->gTallWalls != 0) w |= 0x100u << 16;
      if (in->gRovingFoodSources != 0) w |= 0x200u << 16;
      put_be32u(out + 0x11a, w); }
    for (size_t i = 0; i < sizeof in->gKrillPredStats / sizeof in->gKrillPredStats[0]; ++i)
        put_be32(out + 0x030 + 4 * i, in->gKrillPredStats[i]);
    for (size_t i = 0; i < sizeof in->gHistYear / sizeof in->gHistYear[0]; ++i)
        put_be16(out + 0x130 + 2 * i, in->gHistYear[i]);
    memcpy(out + 0x2c0, in->gHistDay, sizeof in->gHistDay);
    memcpy(out + 0x388, in->gHistEvent, sizeof in->gHistEvent);
    memcpy(out + 0x450, in->gHistSpecies, sizeof in->gHistSpecies);
    memcpy(out + 0x51a, in->gMeatGeneOrder,
                sizeof in->gMeatGeneOrder);
    memcpy(out + 0x53a, in->gLeafGeneOrder,
                sizeof in->gLeafGeneOrder);
    return true;
}

void apply_bio_game_state(const BioGameState *in, SimState *s) {
    s->gToxinHealthCostExp = in->gToxinHealthCostExp;
    s->gPlagueHealthCostExp = in->gPlagueHealthCostExp;
    s->gOldAgeHealthCostExp = in->gOldAgeHealthCostExp;
    s->gCrowdingHealthCostExp = in->gCrowdingHealthCostExp;
    s->gBattleHealthCostExp = in->gBattleHealthCostExp;
    s->gSwimCostExp = in->gSwimCostExp;
    s->gWalkCostExp = in->gWalkCostExp;
    s->gWalkUpCostExp = in->gWalkUpCostExp;
    s->gClimbCostExp = in->gClimbCostExp;
    s->gFlyCostExp = in->gFlyCostExp;
    s->gPlantEvapFactor = in->gPlantEvapFactor;
    s->gPlantFoodFactor = in->gPlantFoodFactor;
    s->gGestationCostExp = in->gGestationCostExp;
    s->gGrowthCostExp = in->gGrowthCostExp;
    s->gPreGestationCostExp = in->gPreGestationCostExp;
    s->gPreGrowthCostExp = in->gPreGrowthCostExp;
    s->gHealingCostExp = in->gHealingCostExp;
    s->gLifeSpanExp = in->gLifeSpanExp;
    s->gMutationExp = in->gMutationExp;
    s->gAnimalFoodValueExp = in->gAnimalFoodValueExp;
    s->gPlantFoodValueExp = in->gPlantFoodValueExp;
    s->gFilterFoodValueExp = in->gFilterFoodValueExp;
    s->gFruitFoodValueExp = in->gFruitFoodValueExp;
    s->gNectarFoodValueExp = in->gNectarFoodValueExp;
    s->gSeedsFoodValueExp = in->gSeedsFoodValueExp;
    s->gNoDisasters = in->gNoDisasters;
    s->gPlagueInProgress = in->gPlagueInProgress;
    s->gSTDInProgress = in->gSTDInProgress;
    s->gPlagueOrSTDInProgress = in->gPlagueOrSTDInProgress;
    s->gDisplayPlague = in->gDisplayPlague;
    s->gFireInProgress = in->gFireInProgress;
    s->gHeatWaveInProgress = in->gHeatWaveInProgress;
    s->gColdWaveInProgress = in->gColdWaveInProgress;
    s->gFloodInProgress = in->gFloodInProgress;
    s->gPoacherInProgress = in->gPoacherInProgress;
    s->gDroughtInProgress = in->gDroughtInProgress;
    s->gAutoHeatDisaster = in->gAutoHeatDisaster;
    s->gAutoColdDisaster = in->gAutoColdDisaster;
    s->gAutoFloodDisaster = in->gAutoFloodDisaster;
    s->gAutoDroughtDisaster = in->gAutoDroughtDisaster;
    s->gAutoPlagueDisaster = in->gAutoPlagueDisaster;
    s->gAutoSTDDisaster = in->gAutoSTDDisaster;
    s->gAutoPoacherDisaster = in->gAutoPoacherDisaster;
    s->gAutoFireDisaster = in->gAutoFireDisaster;
    s->gEndingDrought = in->gEndingDrought;
    s->gEndingFlood = in->gEndingFlood;
    s->gEndDroughtCount = in->gEndDroughtCount;
    s->gEndFloodCount = in->gEndFloodCount;
    /* Session 19 hunt 2: gDozerCellnum/gDozerDir gained SimState
     * fields after the converters were written and were never
     * synced, so a poacher dozer in progress teleported to cell 0
     * across save/load.  The BioGameRec carries both (0x0b8/0x0bc),
     * so the original converters move them like every other
     * field here. */
    s->gDozerCellnum = in->gDozerCellnum;
    s->gDozerDir = in->gDozerDir;
    s->gPlantNumFactor = in->gPlantNumFactor;
    s->gAnimalNumFactor = in->gAnimalNumFactor;
    s->gErosionFactor = in->gErosionFactor;
    s->gYearDayLenVar = in->gYearDayLenVar;
    s->gYearRainfallVar = in->gYearRainfallVar;
    s->gYearTempVar = in->gYearTempVar;
    s->gYearDayLenPeak = in->gYearDayLenPeak;
    s->gYearRainfallPeak = in->gYearRainfallPeak;
    s->gYearTempPeak = in->gYearTempPeak;
    s->gDifficultyLevel = in->gDifficultyLevel;
    s->gLastKnownDifficulty = in->gLastKnownDifficulty;
    s->gTutorCurrMsg = in->gTutorCurrMsg;
    s->gRedGraphSel = in->gRedGraphSel;
    s->gBlueGraphSel = in->gBlueGraphSel;
    s->gGreenGraphSel = in->gGreenGraphSel;
    s->gYellowGraphSel = in->gYellowGraphSel;
    s->gGraphAllDownRed = in->gGraphAllDownRed;
    s->gGraphAnimalDownRed = in->gGraphAnimalDownRed;
    s->gGraphAllDownBlue = in->gGraphAllDownBlue;
    s->gGraphAnimalDownBlue = in->gGraphAnimalDownBlue;
    s->gGraphAllDownGreen = in->gGraphAllDownGreen;
    s->gGraphAnimalDownGreen = in->gGraphAnimalDownGreen;
    s->gGraphAllDownYellow = in->gGraphAllDownYellow;
    s->gGraphAnimalDownYellow = in->gGraphAnimalDownYellow;
    s->gGraphScalesDayDown = in->gGraphScalesDayDown;
    s->gAllStatsOn = in->gAllStatsOn;
    s->gGraphMySelectedSpeciesRed = in->gGraphMySelectedSpeciesRed;
    s->gGraphMySelectedSpeciesBlue = in->gGraphMySelectedSpeciesBlue;
    s->gGraphMySelectedSpeciesGreen = in->gGraphMySelectedSpeciesGreen;
    s->gGraphMySelectedSpeciesYellow = in->gGraphMySelectedSpeciesYellow;
    s->gTime = in->gTime;
    s->gTicksPerDayExp = in->gTicksPerDayExp;
    s->gDaysPerYearExp = in->gDaysPerYearExp;
    s->gTheSeason = in->gTheSeason;
    s->gDayOfSeason = in->gDayOfSeason;
    s->gTheSelectedScenario = in->gTheSelectedScenario;
    s->gWorldSize = in->gWorldSize;
    /* _gLoadGameFile calls _AllocAMap, which records the
     * allocated size (session 29 item 4). */
    s->gLastWorldSizeAllocated = in->gWorldSize;
    s->gSeasonalPct = in->gSeasonalPct;
    s->gRegionalPct = in->gRegionalPct;
    s->gMountainsPct = in->gMountainsPct;
    s->gWaterPct = in->gWaterPct;
    s->gTempPct = in->gTempPct;
    s->gHumidPct = in->gHumidPct;
    s->gToxinsPct = in->gToxinsPct;
    s->gMutagensPct = in->gMutagensPct;
    s->gFoodPct = in->gFoodPct;
    s->gWallsPct = in->gWallsPct;
    s->gMapTempOn = in->gMapTempOn;
    s->gMapMoistOn = in->gMapMoistOn;
    s->gMapHillOn = in->gMapHillOn;
    s->gMapH20On = in->gMapH20On;
    s->gMapRockOn = in->gMapRockOn;
    s->gMapSoilOn = in->gMapSoilOn;
    s->gMapPoisonOn = in->gMapPoisonOn;
    s->gMapMutagenOn = in->gMapMutagenOn;
    s->gMapBioOn = in->gMapBioOn;
    s->gMapFoodOn = in->gMapFoodOn;
    s->gMapTrailOn = in->gMapTrailOn;
    s->gThingsToCreate = in->gThingsToCreate;
    s->gShowWorldSteps = in->gShowWorldSteps;
    s->gMakeLakes = in->gMakeLakes;
    s->gSeasonalChanges = in->gSeasonalChanges;
    s->gLifeChangesClimate = in->gLifeChangesClimate;
    s->gAutoSpeciateOn = in->gAutoSpeciateOn;
    s->gMortAllDown = in->gMortAllDown;
    s->gMortAnimalDown = in->gMortAnimalDown;
    s->gMortAllDeathsUp = in->gMortAllDeathsUp;
    s->gGeneAllDown = in->gGeneAllDown;
    s->gGeneAnimalDown = in->gGeneAnimalDown;
    s->gColorButtonUp = in->gColorButtonUp;
    s->gCensusPopAnimalsDown = in->gCensusPopAnimalsDown;
    s->gWebAnimalsDown = in->gWebAnimalsDown;
    s->gWebShowOneDown = in->gWebShowOneDown;
    s->gUseAlternateGA = in->gUseAlternateGA;
    s->gCreateCarnivoreMutants = in->gCreateCarnivoreMutants;
    s->gCreateFilterMutants = in->gCreateFilterMutants;
    s->gCreateImmortalMutants = in->gCreateImmortalMutants;
    s->gDoRandomMutants = in->gDoRandomMutants;
    s->gDoAnimalMutants = in->gDoAnimalMutants;
    s->gDoPlantMutants = in->gDoPlantMutants;
    s->gShowMutantMenu = in->gShowMutantMenu;
    s->gMutantMenuInstalled = in->gMutantMenuInstalled;
    s->gDoVerification = in->gDoVerification;
    s->gTallWalls = in->gTallWalls;
    s->gRovingFoodSources = in->gRovingFoodSources;
    s->gMarchingMutantNum = in->gMarchingMutantNum;
    s->gGeneSpeciesNum = in->gGeneSpeciesNum;
    s->gMortSelectedSpecies = in->gMortSelectedSpecies;
    s->gPopSelectedSpecies = in->gPopSelectedSpecies;
    s->gWebSpecies = in->gWebSpecies;
    s->gHistEventNextToWrite = in->gHistEventNextToWrite;
    s->gNumCrossOvers = in->gNumCrossOvers;
    s->gTrailRedraw = in->gTrailRedraw;
    // gKrillPredStats is int16[64] in SimState, 32 longs in the
    // original arena; write low/high words explicitly (LE layout).
    for (size_t i = 0; i < sizeof in->gKrillPredStats / sizeof in->gKrillPredStats[0]; ++i) {
        const uint32_t v =
            (uint32_t)(in->gKrillPredStats[i]);
        s->gKrillPredStats[2 * i] = (int16_t)(v & 0xffffu);
        s->gKrillPredStats[2 * i + 1] =
            (int16_t)(v >> 16);
    }
    // gHistEvent is int16[100] in SimState, 200 bytes in the arena.
    memcpy(s->gHistEvent, in->gHistEvent,
                sizeof in->gHistEvent);
    memcpy(s->gMeatGeneOrder, in->gMeatGeneOrder,
           sizeof s->gMeatGeneOrder);
    memcpy(s->gLeafGeneOrder, in->gLeafGeneOrder,
           sizeof s->gLeafGeneOrder);
}

void update_bio_game_state(BioGameState *io, const SimState *s) {
    io->gToxinHealthCostExp = s->gToxinHealthCostExp;
    io->gPlagueHealthCostExp = s->gPlagueHealthCostExp;
    io->gOldAgeHealthCostExp = s->gOldAgeHealthCostExp;
    io->gCrowdingHealthCostExp = s->gCrowdingHealthCostExp;
    io->gBattleHealthCostExp = s->gBattleHealthCostExp;
    io->gSwimCostExp = s->gSwimCostExp;
    io->gWalkCostExp = s->gWalkCostExp;
    io->gWalkUpCostExp = s->gWalkUpCostExp;
    io->gClimbCostExp = s->gClimbCostExp;
    io->gFlyCostExp = s->gFlyCostExp;
    io->gPlantEvapFactor = s->gPlantEvapFactor;
    io->gPlantFoodFactor = s->gPlantFoodFactor;
    io->gGestationCostExp = s->gGestationCostExp;
    io->gGrowthCostExp = s->gGrowthCostExp;
    io->gPreGestationCostExp = s->gPreGestationCostExp;
    io->gPreGrowthCostExp = s->gPreGrowthCostExp;
    io->gHealingCostExp = s->gHealingCostExp;
    io->gLifeSpanExp = s->gLifeSpanExp;
    io->gMutationExp = s->gMutationExp;
    io->gAnimalFoodValueExp = (uint8_t)s->gAnimalFoodValueExp;
    io->gPlantFoodValueExp = (uint8_t)s->gPlantFoodValueExp;
    io->gFilterFoodValueExp = (uint8_t)s->gFilterFoodValueExp;
    io->gFruitFoodValueExp = (uint8_t)s->gFruitFoodValueExp;
    io->gNectarFoodValueExp = (uint8_t)s->gNectarFoodValueExp;
    io->gSeedsFoodValueExp = (uint8_t)s->gSeedsFoodValueExp;
    io->gNoDisasters = s->gNoDisasters;
    io->gPlagueInProgress = s->gPlagueInProgress;
    io->gSTDInProgress = s->gSTDInProgress;
    io->gPlagueOrSTDInProgress = s->gPlagueOrSTDInProgress;
    io->gDisplayPlague = s->gDisplayPlague;
    io->gFireInProgress = s->gFireInProgress;
    io->gHeatWaveInProgress = s->gHeatWaveInProgress;
    io->gColdWaveInProgress = s->gColdWaveInProgress;
    io->gFloodInProgress = s->gFloodInProgress;
    io->gPoacherInProgress = s->gPoacherInProgress;
    io->gDroughtInProgress = s->gDroughtInProgress;
    io->gAutoHeatDisaster = s->gAutoHeatDisaster;
    io->gAutoColdDisaster = s->gAutoColdDisaster;
    io->gAutoFloodDisaster = s->gAutoFloodDisaster;
    io->gAutoDroughtDisaster = s->gAutoDroughtDisaster;
    io->gAutoPlagueDisaster = s->gAutoPlagueDisaster;
    io->gAutoSTDDisaster = s->gAutoSTDDisaster;
    io->gAutoPoacherDisaster = s->gAutoPoacherDisaster;
    io->gAutoFireDisaster = s->gAutoFireDisaster;
    io->gEndingDrought = s->gEndingDrought;
    io->gEndingFlood = s->gEndingFlood;
    io->gEndDroughtCount = s->gEndDroughtCount;
    io->gEndFloodCount = s->gEndFloodCount;
    io->gDozerCellnum = s->gDozerCellnum;  /* session 19 hunt 2 */
    io->gDozerDir = (uint8_t)s->gDozerDir;
    io->gPlantNumFactor = (uint8_t)s->gPlantNumFactor;
    io->gAnimalNumFactor = (uint8_t)s->gAnimalNumFactor;
    io->gErosionFactor = (uint8_t)s->gErosionFactor;
    io->gYearDayLenVar = (uint8_t)s->gYearDayLenVar;
    io->gYearRainfallVar = (uint8_t)s->gYearRainfallVar;
    io->gYearTempVar = (uint8_t)s->gYearTempVar;
    io->gYearDayLenPeak = (uint8_t)s->gYearDayLenPeak;
    io->gYearRainfallPeak = (uint8_t)s->gYearRainfallPeak;
    io->gYearTempPeak = (uint8_t)s->gYearTempPeak;
    io->gDifficultyLevel = s->gDifficultyLevel;
    io->gLastKnownDifficulty = s->gLastKnownDifficulty;
    io->gTutorCurrMsg = s->gTutorCurrMsg;
    io->gRedGraphSel = (uint8_t)s->gRedGraphSel;
    io->gBlueGraphSel = (uint8_t)s->gBlueGraphSel;
    io->gGreenGraphSel = (uint8_t)s->gGreenGraphSel;
    io->gYellowGraphSel = (uint8_t)s->gYellowGraphSel;
    io->gGraphAllDownRed = s->gGraphAllDownRed;
    io->gGraphAnimalDownRed = s->gGraphAnimalDownRed;
    io->gGraphAllDownBlue = s->gGraphAllDownBlue;
    io->gGraphAnimalDownBlue = s->gGraphAnimalDownBlue;
    io->gGraphAllDownGreen = s->gGraphAllDownGreen;
    io->gGraphAnimalDownGreen = s->gGraphAnimalDownGreen;
    io->gGraphAllDownYellow = s->gGraphAllDownYellow;
    io->gGraphAnimalDownYellow = s->gGraphAnimalDownYellow;
    io->gGraphScalesDayDown = s->gGraphScalesDayDown;
    io->gAllStatsOn = s->gAllStatsOn;
    io->gGraphMySelectedSpeciesRed = s->gGraphMySelectedSpeciesRed;
    io->gGraphMySelectedSpeciesBlue = s->gGraphMySelectedSpeciesBlue;
    io->gGraphMySelectedSpeciesGreen = s->gGraphMySelectedSpeciesGreen;
    io->gGraphMySelectedSpeciesYellow = s->gGraphMySelectedSpeciesYellow;
    io->gTime = s->gTime;
    io->gTicksPerDayExp = s->gTicksPerDayExp;
    io->gDaysPerYearExp = s->gDaysPerYearExp;
    io->gTheSeason = s->gTheSeason;
    io->gDayOfSeason = s->gDayOfSeason;
    io->gTheSelectedScenario = s->gTheSelectedScenario;
    io->gWorldSize = s->gWorldSize;
    io->gSeasonalPct = s->gSeasonalPct;
    io->gRegionalPct = s->gRegionalPct;
    io->gMountainsPct = s->gMountainsPct;
    io->gWaterPct = s->gWaterPct;
    io->gTempPct = s->gTempPct;
    io->gHumidPct = s->gHumidPct;
    io->gToxinsPct = s->gToxinsPct;
    io->gMutagensPct = s->gMutagensPct;
    io->gFoodPct = s->gFoodPct;
    io->gWallsPct = s->gWallsPct;
    io->gMapTempOn = s->gMapTempOn;
    io->gMapMoistOn = s->gMapMoistOn;
    io->gMapHillOn = s->gMapHillOn;
    io->gMapH20On = s->gMapH20On;
    io->gMapRockOn = s->gMapRockOn;
    io->gMapSoilOn = s->gMapSoilOn;
    io->gMapPoisonOn = s->gMapPoisonOn;
    io->gMapMutagenOn = s->gMapMutagenOn;
    io->gMapBioOn = s->gMapBioOn;
    io->gMapFoodOn = s->gMapFoodOn;
    io->gMapTrailOn = s->gMapTrailOn;
    io->gThingsToCreate = s->gThingsToCreate;
    io->gShowWorldSteps = s->gShowWorldSteps;
    io->gMakeLakes = s->gMakeLakes;
    io->gSeasonalChanges = s->gSeasonalChanges;
    io->gLifeChangesClimate = s->gLifeChangesClimate;
    io->gAutoSpeciateOn = s->gAutoSpeciateOn;
    io->gMortAllDown = s->gMortAllDown;
    io->gMortAnimalDown = s->gMortAnimalDown;
    io->gMortAllDeathsUp = s->gMortAllDeathsUp;
    io->gGeneAllDown = s->gGeneAllDown;
    io->gGeneAnimalDown = s->gGeneAnimalDown;
    io->gColorButtonUp = s->gColorButtonUp;
    io->gCensusPopAnimalsDown = s->gCensusPopAnimalsDown;
    io->gWebAnimalsDown = s->gWebAnimalsDown;
    io->gWebShowOneDown = s->gWebShowOneDown;
    io->gUseAlternateGA = s->gUseAlternateGA;
    io->gCreateCarnivoreMutants = s->gCreateCarnivoreMutants;
    io->gCreateFilterMutants = s->gCreateFilterMutants;
    io->gCreateImmortalMutants = s->gCreateImmortalMutants;
    io->gDoRandomMutants = s->gDoRandomMutants;
    io->gDoAnimalMutants = s->gDoAnimalMutants;
    io->gDoPlantMutants = s->gDoPlantMutants;
    io->gShowMutantMenu = s->gShowMutantMenu;
    io->gMutantMenuInstalled = s->gMutantMenuInstalled;
    io->gDoVerification = s->gDoVerification;
    io->gTallWalls = s->gTallWalls;
    io->gRovingFoodSources = s->gRovingFoodSources;
    io->gMarchingMutantNum = s->gMarchingMutantNum;
    io->gGeneSpeciesNum = s->gGeneSpeciesNum;
    io->gMortSelectedSpecies = s->gMortSelectedSpecies;
    io->gPopSelectedSpecies = s->gPopSelectedSpecies;
    io->gWebSpecies = s->gWebSpecies;
    io->gHistEventNextToWrite = (uint8_t)s->gHistEventNextToWrite;
    io->gNumCrossOvers = (uint8_t)s->gNumCrossOvers;
    io->gTrailRedraw = (uint8_t)(s->gTrailRedraw);
    for (size_t i = 0; i < sizeof io->gKrillPredStats / sizeof io->gKrillPredStats[0]; ++i) {
        const uint32_t lo =
            (uint16_t)(s->gKrillPredStats[2 * i]);
        const uint32_t hi =
            (uint16_t)(s->gKrillPredStats[2 * i + 1]);
        io->gKrillPredStats[i] = (int32_t)(lo | (hi << 16));
    }
    memcpy(io->gHistEvent, s->gHistEvent,
                sizeof io->gHistEvent);
    memcpy(io->gMeatGeneOrder, s->gMeatGeneOrder,
           sizeof io->gMeatGeneOrder);
    memcpy(io->gLeafGeneOrder, s->gLeafGeneOrder,
           sizeof io->gLeafGeneOrder);
}

bool do_day_calculation(SimState *s) {
    const uint32_t exp =
        (uint8_t)(s->gTicksPerDayExp);  // low byte only
    const uint32_t days_per_year =
        (uint16_t)(s->gDaysPerYear);
    if (exp >= 32) return false;
    const uint64_t divisor =
        (uint64_t)(days_per_year) << exp;
    if (divisor == 0 || divisor > 0xffffffffull) return false;
    const uint32_t time = (uint32_t)(s->gTime);
    const uint32_t year = (uint32_t)(time / divisor);
    const uint32_t rem = (uint32_t)(time % divisor);
    const uint32_t day = exp == 0 ? rem : rem >> exp;
    const uint32_t tod = rem - (day << exp);
    s->gYear = (int32_t)(year);
    s->gDay = (int32_t)(day);
    s->gTimeOfDay = (int32_t)(tod);
    return true;
}

DawdlePlan dawdle_plan(int16_t sim_speed, int64_t elapsed_ticks) {
    DawdlePlan plan;
    int64_t loop = 0;
    DawdlePlan_init(&plan);
    switch (sim_speed) {
        case 0:
            if (elapsed_ticks < 60) return plan;
            loop = 1;
            break;
        case 1:
            if (elapsed_ticks < 20) return plan;
            loop = elapsed_ticks / 60;
            break;
        case 2:
            if (elapsed_ticks < 5) return plan;
            loop = elapsed_ticks / 20;
            break;
        case 3:
            loop = elapsed_ticks / 5;
            break;
        case 4:
            loop = elapsed_ticks / 2;
            break;
        default:
            plan.service = true;
            plan.loop_count = 0;
            return plan;
    }
    /* Session 21 sweep 1: negative elapsed (32-bit ms clock wrap
     * or a restart race) divided to a negative loop count at
     * speeds 3/4, which have no gate.  Negative elapsed is "no
     * time passed", i.e. exactly the elapsed==0 plan: loop 1. */
    if (loop < 1) loop = 1;
    if (loop > 4) loop = 4;
    plan.service = true;
    plan.loop_count = loop;
    return plan;
}


bool save_lif_file(const LifFile *lif, const BioGameState *bio,
                   const LifSaveOptions *options, SlBytes *out,
                   SlString *error) {
    LifFile copy;
    bool ok;
    if (out == NULL) return gs_fail(error, "null output");
    if (lif == NULL || bio == NULL)
        return gs_fail(error, "null lif/bio");
    if (lif->bio_raw.size != kBioGameRecSize)
        return gs_fail(error, "bio_raw is not 1702 bytes");
    /* C++ took lif by value; deep-copy to preserve that semantics
     * (caller's LifFile is never modified). */
    LifFile_init(&copy);
    LifFile_copy(&copy, lif);
    if (!encode_bio_game_rec(bio, copy.bio_raw.data, copy.bio_raw.size)) {
        LifFile_free(&copy);
        return gs_fail(error, "bio encode failed");
    }
    copy.rng_seed = (uint32_t)bio->rng_seed;
    ok = recompute_lif_tail(&copy, options, error);
    if (ok) LifFile_serialize(&copy, out);
    LifFile_free(&copy);
    return ok;
}

bool save_lif_file_with_state(const LifFile *lif, const BioGameState *bio,
                              const SimState *state, int32_t rng_seed,
                              const LifSaveOptions *options, SlBytes *out,
                              SlString *error) {
    if (bio == NULL || state == NULL)
        return gs_fail(error, "null bio/state");
    BioGameState refreshed = *bio;
    update_bio_game_state(&refreshed, state);
    refreshed.rng_seed = rng_seed;
    return save_lif_file(lif, &refreshed, options, out, error);
}

/* Lambda captures from the C++ version become this explicit ctx:
 * base/view borrowed for the call, f is the LifFile being built. */
typedef struct {
    const LifFile *base;
    const EditedWorldView *view;
    LifFile *f;
} BuildEditedCtx;

static void build_species(BuildEditedCtx *ctx, bool animal,
                          SpeciesRecordVec *records_out) {
    const EditedWorldView *view = ctx->view;
    const ConstProto1012Span *protos =
        animal ? &view->zoo_protos : &view->leaf_protos;
    const SpeciesRecordVec *base_records =
        animal ? &ctx->base->animal_records : &ctx->base->plant_records;
    SpeciesRecordVec records;
    size_t i;
    SL_VEC_INIT(records);
    for (i = 0; i < protos->size; ++i) {
        SpeciesRecord r;
        uint8_t genome[58];
        SpeciesRecord_init(&r);
        if (i < base_records->size) {
            SpeciesRecord_copy(&r, &base_records->data[i]);
        } else {
            r.is_animal = animal;
            sl_bytes_resize(&r.raw, animal ? 384 : 680);
        }
        // Animal genome genes: the proto only holds a far
        // pointer to the genome.  Prefer the live proto inner
        // (genes at +0x1e) -- the only place an autospeciated
        // species' genome exists; fall back to the base
        // record (+40..63) for views without inner spans.
        memset(genome, 0, sizeof genome);
        if (animal && view->zoo_proto_inner.size >= (i + 1) * 58)
            memcpy(genome, view->zoo_proto_inner.data + i * 58, 58);
        else if (animal && r.raw.size == 384)
            memcpy(genome + 0x1e, r.raw.data + 40, 24);
        update_species_record_from_proto(
            &r, protos->data[i].bytes, animal ? genome : NULL,
            ctx->base->header.color_flag);
        SL_VEC_PUSH(records, r); /* ownership moves into vector */
    }
    /* Replace *records_out (freeing its old elements). */
    for (i = 0; i < records_out->size; ++i)
        SpeciesRecord_free(&records_out->data[i]);
    free(records_out->data);
    *records_out = records;
}

static void build_plant_member(BuildEditedCtx *ctx, size_t i,
                               uint16_t species, int32_t cell) {
    const EditedWorldView *view = ctx->view;
    const uint8_t *member = view->plant_member_model.data + i * 0x26;
    const uint8_t *pollen =
        view->plant_has_pollen.data[i]
            ? view->plant_pollen.data + i * 10
            : NULL;
    const uint16_t x = (uint16_t)(cell % view->cols);
    const uint16_t y = (uint16_t)(cell / view->cols);
    MemberRecord rec;
    MemberRecord_init(&rec);
    encode_plant_member_record(species, x, y, member, pollen, &rec);
    SL_VEC_PUSH(ctx->f->plant_member_records, rec);
}

bool build_edited_lif_file(const LifFile *base,
                           const EditedWorldView *view, LifFile *out,
                           SlString *error) {
    LifFile f;
    BuildEditedCtx ctx;
    size_t cells, plants, animals, i;
    int li;
    if (out == NULL) return gs_fail(error, "null output");
    if (view->rows <= 0 || view->cols <= 0)
        return gs_fail(error, "bad dimensions");
    if (view->leaf_protos.size > 32 || view->zoo_protos.size > 32)
        return gs_fail(error, "species count > 32");
    cells = (size_t)view->rows * (size_t)view->cols;
    for (li = 0; li < 5; ++li)
        if (view->layers[li].size != 0 && view->layers[li].size != cells)
            return gs_fail(error, "layer size != rows*cols");
    plants = view->plant_member_species.size;
    animals = view->animal_member_species.size;
    if (view->plant_member_model.size < plants * 0x26 ||
        view->plant_member_cell.size < plants ||
        view->plant_pollen.size < plants * 10 ||
        view->plant_has_pollen.size < plants)
        return gs_fail(error, "plant model spans too small");
    if (view->animal_member_model.size < animals * 0x26 ||
        view->animal_inner_model.size < animals * 58 ||
        view->animal_pollen.size < animals * 10 ||
        view->animal_has_pollen.size < animals ||
        view->animal_fathers.size < animals * 34 ||
        view->animal_has_fathers.size < animals)
        return gs_fail(error, "animal model spans too small");

    LifFile_init(&f);
    LifFile_copy(&f, base);
    f.rows = (uint16_t)view->rows;
    f.cols = (uint16_t)view->cols;
    for (li = 0; li < 5; ++li) {
        sl_bytes_clear(&f.layers[li]);
        sl_bytes_append(&f.layers[li], view->layers[li].data,
                        view->layers[li].size);
    }

    ctx.base = base;
    ctx.view = view;
    ctx.f = &f;
    build_species(&ctx, false, &f.plant_records);
    build_species(&ctx, true, &f.animal_records);

    clear_member_vec(&f.plant_member_records);
    if (view->layers[2].size != 0) {
        // Cell order, plantCell-gated, as _gSaveAllLeafLife.
        long *at_cell = (long *)sl_malloc(cells * sizeof *at_cell);
        size_t cell;
        for (cell = 0; cell < cells; ++cell) at_cell[cell] = -1;
        for (i = 0; i < plants; ++i) {
            const int32_t cell_i = view->plant_member_cell.data[i];
            const uint8_t *member =
                view->plant_member_model.data + i * 0x26;
            if ((member[8] & 1) && cell_i >= 0 &&
                (size_t)cell_i < cells &&
                at_cell[(size_t)cell_i] < 0)
                at_cell[(size_t)cell_i] = (long)i;
        }
        for (cell = 0; cell < cells; ++cell) {
            const uint8_t byte = view->layers[2].data[cell];
            long idx;
            if (!(byte & 0x80)) continue;
            /* Session 23 item 4: plantCell species past the leaf
             * proto count (crafted layer / edited state) cannot
             * be represented in the save's per-species counts;
             * omit the member like the dead/ungated cases rather
             * than write an unloadable file. */
            if ((byte & 0x1f) >= view->leaf_protos.size) continue;
            idx = at_cell[cell];
            if (idx < 0) continue;
            build_plant_member(&ctx, (size_t)idx,
                               (uint16_t)(byte & 0x1f),
                               (int32_t)cell);
        }
        free(at_cell);
    } else {
        for (i = 0; i < plants; ++i) {
            const uint8_t *member =
                view->plant_member_model.data + i * 0x26;
            if (!(member[8] & 1)) continue;
            if (view->plant_member_species.data[i] >=
                view->leaf_protos.size)
                continue; /* unrepresentable: see cell-gated path */
            build_plant_member(&ctx, i, view->plant_member_species.data[i],
                               view->plant_member_cell.data[i]);
        }
    }

    clear_member_vec(&f.animal_member_records);
    {
        size_t species;
        for (species = 0; species < view->zoo_protos.size; ++species) {
            for (i = 0; i < animals; ++i) {
                const uint8_t *member;
                MemberRecord rec;
                if (view->animal_member_species.data[i] != species)
                    continue;
                member = view->animal_member_model.data + i * 0x26;
                if (!(member[8] & 1)) continue;
                MemberRecord_init(&rec);
                encode_animal_member_record(
                    (uint16_t)species, member,
                    view->animal_inner_model.data + i * 58,
                    view->animal_has_fathers.data[i]
                        ? view->animal_fathers.data + i * 34
                        : NULL,
                    view->animal_has_pollen.data[i]
                        ? view->animal_pollen.data + i * 10
                        : NULL,
                    view->emulate_windows_pollen_bug, &rec);
                SL_VEC_PUSH(f.animal_member_records, rec);
            }
        }
    }
    LifFile_move(out, &f);
    LifFile_free(&f);
    return true;
}

bool save_edited_world(const LifFile *base, const EditedWorldView *view,
                       const BioGameState *bio, const SimState *state,
                       int32_t rng_seed,
                       const LifSaveOptions *options, SlBytes *out,
                       SlString *error) {
    LifFile edited;
    EditedWorldView view_copy = *view;
    bool ok;
    if (options && options->emulate_windows_pollen_bug)
        view_copy.emulate_windows_pollen_bug = true;
    LifFile_init(&edited);
    if (!build_edited_lif_file(base, &view_copy, &edited, error)) {
        LifFile_free(&edited);
        return false;
    }
    ok = save_lif_file_with_state(&edited, bio, state, rng_seed, options,
                                  out, error);
    LifFile_free(&edited);
    return ok;
}
