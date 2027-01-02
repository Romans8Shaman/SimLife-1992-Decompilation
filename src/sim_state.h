#ifndef SIMLIFE_SIM_STATE_H
#define SIMLIFE_SIM_STATE_H

// Provisional simulation state: only the EDITWIN7_DATA (segment 14)
// globals actually touched by the lifted SIMINIT functions, named after
// their SYM symbols (leading underscore dropped).  Types are inferred
// from write width in segment 1 and are PROVISIONAL: byte globals are
// widened to int16_t, far pointers to int32_t placeholders, and 32-bit
// pairs (written as two words) to int32_t.  Do not treat layout as the
// original arena layout; see notes/lifting.md.



#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "c_util.h"

typedef struct SimState {
    int32_t cellHi1;
    int32_t cellLo;
    int16_t gAllAnimalsOn;
    int16_t gAllPlantsOn;
    int16_t gAllPopulate;
    int16_t gAllStatsOn;
    int32_t gAnimalCell;
    int16_t gAnimalFoodValueExp;  // byte in original (provisional widening)
    int16_t gAnimalGenomeEdOpen;
    int16_t gAnimalNumFactor;
    int32_t gAnimalPopulation;
    int16_t gAttractDaysDown;
    int32_t gAttractSpeciesX;
    int32_t gAttractSpeciesY;
    int16_t gAutoColdDisaster;
    int16_t gAutoDroughtDisaster;
    int16_t gAutoFireDisaster;
    int16_t gAutoFloodDisaster;
    int16_t gAutoHeatDisaster;
    int16_t gAutoPlagueDisaster;
    int16_t gAutoPoacherDisaster;
    int16_t gAutoSTDDisaster;
    int16_t gAutoSpeciateOn;
    int16_t gAutoscrollOn;
    int16_t gBackToWebWindow;
    int16_t gBattleHealthCostExp;
    int16_t gBioEditTool;
    int16_t gBioSelectEditOnBool;
    int16_t gBlueGraphSel;  // byte in original (provisional widening)
    int16_t gBuildWorldDialogOpen;
    uint8_t gCGeneSelAnimal[9];
    uint8_t gCGeneSelPlant[9];
    int16_t gCanEditSoil;
    int16_t gCensusPopAnimalsDown;
    int16_t gCensusWindID;
    int32_t gCensusWindowOpen;
    int16_t gClimbCostExp;
    int16_t gClipCopy;
    int16_t gColdWaveInProgress;
    int16_t gColorButtonUp;
    int16_t gCreateCarnivoreMutants;
    int16_t gCreateFilterMutants;
    int16_t gCreateImmortalMutants;
    int16_t gCrowdingHealthCostExp;
    int32_t gDashboardSpeciesPtr;
    int32_t gDay;
    int16_t gDayOfSeason;
    int32_t gDaysPerYearExp;
    int16_t gDelayCensusWindChange;
    int16_t gDgeneSelAnimal;  // byte in original (provisional widening)
    int16_t gDgeneSelPlant;  // byte in original (provisional widening)
    int16_t gDifficultyLevel;
    uint8_t gDirectionBitTable[8];
    int16_t gDisplayPlague;
    int16_t gDiversityAnimalDown;
    int16_t gDoAnimalMutants;
    int16_t gDoPlantMutants;
    int16_t gDoRandomMutants;
    int16_t gDoVerification;
    int16_t gDrawHelp;
    int16_t gDriveHiliteOrgot;  // byte in original (provisional widening)
    int16_t gDroughtInProgress;
    int32_t gEasterEgg;
    int16_t gEditRectDrawn;
    int16_t gEditingSpeciesProto;
    int16_t gEndDroughtCount;
    int16_t gEndFloodCount;
    int16_t gEndingDrought;
    int16_t gEndingFlood;
    int16_t gErosionFactor;
    int16_t gFilterFoodValueExp;  // byte in original (provisional widening)
    int16_t gFireInProgress;
    int16_t gFirstPassMap;
    int16_t gFloodInProgress;
    int16_t gFlyCostExp;
    int16_t gFollowSelectedOn;
    int16_t gFoodEditOnBool;
    int16_t gFoodPct;
    int16_t gFruitFoodValueExp;  // byte in original (provisional widening)
    int16_t gGeneAllDown;
    int16_t gGeneAnimalDown;
    int16_t gGeneSpeciesNum;
    int16_t gGraphAllDownBlue;
    int16_t gGraphAllDownGreen;
    int16_t gGraphAllDownRed;
    int16_t gGraphAllDownYellow;
    int16_t gGraphAnimalDownBlue;
    int16_t gGraphAnimalDownGreen;
    int16_t gGraphAnimalDownRed;
    int16_t gGraphAnimalDownYellow;
    int16_t gGraphMySelectedSpeciesBlue;
    int16_t gGraphMySelectedSpeciesGreen;
    int16_t gGraphMySelectedSpeciesRed;
    int16_t gGraphMySelectedSpeciesYellow;
    int16_t gGraphScalesDayDown;
    int16_t gGreenGraphSel;  // byte in original (provisional widening)
    int16_t gHealingCostExp;
    int16_t gHeatWaveInProgress;
    int32_t gHiliteOrgot;
    int16_t gHillEditOnBool;
    int16_t gHistEventNextToWrite;  // byte in original (provisional widening)
    int16_t gHumidPct;
    int16_t gKrillOdds;
    int32_t gLastCensusWindowOpen;
    int32_t gLastDawdleTime;
    int16_t gLastKnownDifficulty;
    int32_t gLastScore;
    int16_t gLastWorldSizeAllocated;
    int16_t gLifeChangesClimate;
    int16_t gLifeOpsTool;
    int16_t gLifeOpsToolOn;
    int16_t gLifeSpanExp;
    int16_t gMakeClones;
    int16_t gMakeLakes;
    int16_t gMapAllocFailedOnce;
    uint8_t gMapAltDitherHi[16];
    uint8_t gMapAltDitherLo[16];
    int16_t gMapBioOn;
    int16_t gMapFoodOn;
    int16_t gMapH20On;
    int16_t gMapHillOn;
    int16_t gMapKrillOn;
    int16_t gMapMoistOn;
    int16_t gMapMutagenOn;
    int16_t gMapNeedsRedraw;
    int16_t gMapPixelsH;
    int16_t gMapPixelsV;
    int16_t gMapPoisonOn;
    int16_t gMapRockOn;
    int16_t gMapSoilOn;
    int16_t gMapTempOn;
    int16_t gMapTrailOn;
    int16_t gMarchingMutantNum;
    int16_t gMeatLeafSelect;
    int16_t gMessagesOn;
    int16_t gMoistEditOnBool;
    int16_t gMortAllDeathsUp;
    int16_t gMortAllDown;
    int16_t gMortAnimalDown;
    int16_t gMortSelectedSpecies; /* session 43: was IO-only */
    int16_t gMountainsPct;
    int16_t gMusicOn;
    int16_t gMutagenEditOnBool;
    int16_t gMutagensPct;
    int16_t gMutantMenuInstalled;
    int16_t gMutationExp;
    int16_t gNectarFoodValueExp;  // byte in original (provisional widening)
    int16_t gNoDisasters;
    int16_t gNumAnimalSpecies;
    int16_t gNumCrossOvers;  // byte in original (provisional widening)
    int16_t gNumPlantSpecies;
    int16_t gOldAgeHealthCostExp;
    int32_t gPauseSimCount;
    int16_t gPauseSimDays;
    int32_t gPauseSimOrig;
    int16_t gPauseSimYears;
    int16_t gPhysicsDialogOpen;
    int16_t gPlagueHealthCostExp;
    int16_t gPlagueInProgress;
    int16_t gPlagueOrSTDInProgress;
    int32_t gPlantCell;
    int16_t gPlantEvapFactor;
    int16_t gPlantFoodFactor;
    int16_t gPlantFoodValueExp;  // byte in original (provisional widening)
    int16_t gPlantNumFactor;
    int32_t gPlantPopulation;
    int32_t gPlantPtrs;
    int16_t gPoacherInProgress;
    int16_t gPoisonEditOnBool;
    int16_t gPopSelectedSpecies;
    int16_t gPopulateDialogOpen;
    int16_t gPopulateGrouping;
    int16_t gPopulatePlaceNumber;
    int16_t gPopulatePlacement;
    int16_t gPreGestationCostExp;
    int16_t gPreGrowthCostExp;
    int16_t gRedGraphSel;  // byte in original (provisional widening)
    int16_t gRedrawBioLab;
    int16_t gRedrawCensus;
    int16_t gRedrawDashboard;
    int16_t gRedrawPhenotype;
    int16_t gRedrawWeather;
    int16_t gRegionalPct;
    int16_t gReplicateSloppy;
    int16_t gRocksEditOnBool;
    int16_t gRovingFoodSources;
    int16_t gSTDInProgress;
    int16_t gSeasonalChanges;
    int16_t gSeasonalPct;
    int16_t gSeedsFoodValueExp;  // byte in original (provisional widening)
    int16_t gSelectedOrgot;
    int16_t gShowAttractWindow;
    int16_t gShowExtinction;
    int16_t gShowMutantMenu;
    int16_t gShowTutorMsgNums;
    int16_t gShowWorldSteps;
    int16_t gSingleStep;
    int16_t gSmitten;
    int16_t gSoundOn;
    int16_t gSunKrillOdds;
    int32_t gSunMoonRadius11;
    int32_t gSunMoonRadius7;
    int16_t gSwimCostExp;
    int16_t gTallWalls;
    int16_t gTempEditOnBool;
    int16_t gTempPct;
    int16_t gTheSeason;
    int16_t gTheSelectedScenario;
    int16_t gThingsToCreate;
    int32_t gTicksPerDayExp;
    int32_t gTime;
    int32_t gTimeOfDay;
    int16_t gToxinHealthCostExp;
    int16_t gToxinsPct;
    int32_t gTrailCell;
    int16_t gTrailRedraw;
    int16_t gTutorCurrMsg;
    int16_t gTutorDontRecurse;
    int16_t gTutorMenuInstalled;
    int16_t gUseAlternateGA;
    int16_t gWalkCostExp;
    int16_t gWallsPct;
    int16_t gWaterEditOnBool;
    int16_t gWaterPct;
    int16_t gWebAnimalsDown;
    int16_t gWebDietAllDown;
    int16_t gWebDietLeafDown;
    int16_t gWebDietMeatDown;
    int16_t gWebShowOneDown;
    int16_t gWebSpecies;
    int16_t gWorldBuildPhase;
    int32_t gWorldPopulation;
    int16_t gWorldSize;
    int32_t gYear;
    int16_t gYearDayLenPeak;  // byte in original (provisional widening)
    int16_t gYearDayLenVar;
    int16_t gYearRainfallPeak;
    int16_t gYearRainfallVar;  // byte in original (provisional widening)
    int16_t gYearTempPeak;  // byte in original (provisional widening)
    int16_t gYearTempVar;  // byte in original (provisional widening)
    int16_t gYellowGraphSel;  // byte in original (provisional widening)

    // --- manual additions (arrays / fields the write-extractor cannot see)
    uint8_t gNumOnesTable[256];        // 14:0xb99a
    uint8_t gMovementWeightFactor[16]; // 14:0xaf76
    uint8_t gMeatGeneOrder[32];        // 14:0xdc24
    uint8_t gLeafGeneOrder[9];         // 14:0xd330
    int16_t gHistEvent[100];           // 14:0xd80a, 100 words
    int32_t gZoo[32];                  // 14:0xd638, far ptrs (provisional)
    int32_t gLeaf[32];                 // 14:0xd76e, far ptrs (provisional)
    int16_t gKrillPredStats[64];       // 14:0xb364, 64 words
    int16_t gDefsWords[64];            // 14:0xd6b8 _gDefs, word view (provisional)
    int32_t gSunMoonRadius;                      // 14:0xb930 (read in _InitGlobals)
    int16_t gDataWordBe;                         // 14:0xbb82 = _gData+0xbe
    int16_t gEditNeedsRedraw;                    // 14:0xb322
    int16_t gControlKey;                         // 14:0xde56
    int16_t gOptionKey;                          // 14:0xae08
    int16_t gCommandKey;                         // 14:0xaf90
    /* Session 29 item 4: _BuildAWorld chain globals. */
    int16_t gClimateSmoothSteps;                 // 14:0xb532
    int16_t gMountLowBound;                      // 14:0xacbe
    int16_t gMountHighBound;                     // 14:0xd7f2
    int16_t gRiverDownHillThresh;                // 14:0xa8d4
    int16_t gLastAlt;                            // 14:0xb60e (byte)

    // --- _MakePhysicsConsistent derived fields (segment 14 offsets in notes)
    int16_t gDaysPerYear;
    int16_t gTicksPerDay;
    int32_t gSwimCost;
    int32_t gWalkCost;
    int32_t gClimbCost;
    int32_t gFlyCost;
    int16_t gToxinHealthCost;
    int16_t gPlagueHealthCost;
    int16_t gOldAgeHealthCost;
    int16_t gCrowdingHealthCost;
    int16_t gDaysPerYearM1;
    int16_t gDaysPerYearM1Div4;
    int16_t gVernalEquinox;
    int16_t gSummerSolstice;
    int16_t gAutunmalEquinox;  // SYM spelling
    int32_t gPlantDeathOdds;
    int16_t gNoSproutHealthLoss;
    int16_t gGestationCostExp;
    int16_t gGrowthCostExp;
    int32_t gMaxPlantHealthGain;
    int16_t gWalkUpCostExp;
    int32_t gWalkUpCost;
    int16_t gPlantToxinHealthCost;
    int32_t gMoveModeNRG[6];
    int32_t gDLoss[8];
    int32_t gALoss[8];
    int16_t gGrowthUnitsPerTick;
    int16_t gGrowthUnitsNoInc;
    int32_t gBgRadLongVal;
    int32_t gBgPlantRadLongVal;
    int32_t gNumCells;
    int32_t gMaxNumPlants;
    int32_t gMaxNumAnimals;
    int16_t gDropSeedTickOdds;
    int16_t gSunFactor;
    int16_t gYearRainFactor;
    int16_t gYearTempFactor;
    int32_t gSoilBioMassFactors[7];
    uint8_t gSoilClimateExt[8];
    int32_t gScoreFactor;
    int16_t gReplicateErrorOffset;
    // DGROUP handle words zeroed by _InitGlobals (unnamed in SYM):
    int16_t dgroupHandleWords[6];

    // --- session 7 daily/disaster globals (segment-14 offsets) ---
    int16_t gPlaguePct;        // 14:0xa8ea
    int16_t gFloodDroughtOdds; // 14:0xacb4
    int32_t gDozerCellnum;     // 14:0xd2c0 (dword)
    int16_t gDozerDir;         // 14:0xb31c (byte)
    int16_t gDrawAllMapCells;  // 14:0xb486
    int16_t gDrawAllEditTiles; // 14:0xb314
    int32_t gTotalNumPopulated;  // 14:0xd2b4 (dword)
    int32_t gTotalNumRequested;  // 14:0xb60a (dword)
    int16_t gLastError;          // 14:0xdbfc
    int16_t gAnimalSoundOn;      // 14:0xd8e2
    /* Session 60: cheat/physics globals with no port field
     * before.  gLastTimePct is write-only in the shipped
     * build (set to 1 on ticks/days rescale and post-load;
     * no direct readers found). */
    int32_t gLastTimePct;        // 14:0xb488
    int16_t gDoEEggHiliteOnly;   // 14:0xd2b0
} SimState;
static inline void SimState_init(SimState *self) {
    memset(self, 0, sizeof *self);
}

#endif /* SIMLIFE_SIM_STATE_H */
