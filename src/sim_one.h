#ifndef SIMLIFE_SIM_ONE_H
#define SIMLIFE_SIM_ONE_H

// SIMONE_MOD (segment 2) lifted functions, session 3 slice C.
// Records are raw byte buffers at the original offsets (species /
// orgot / inner-genome records are not yet modelled as structs);
// every offset below is cited from the disassembly.  "inner" is the
// far pointer at orgot+0x00.  Globals are grouped in DisasterState
// with their segment-14 offsets so the coordinator can merge them
// into SimState later.


#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "c_util.h"
#include "rng.h"


// Segment-14 globals touched by the lifted SIMONE functions.
typedef struct DisasterState {
    int16_t year_temp_factor;    // 14:0xa942 _gYearTempFactor
    int16_t shifted_temp_factor; // 14:0xb48c _gShiftedTempFactor
    int16_t year_rain_factor;    // 14:0xdc6a _gYearRainFactor
    int16_t shifted_rain_factor; // 14:0xad02 _gShiftedRainFactor
    int16_t ending_flood;        // 14:0xd33c _gEndingFlood
    int16_t auto_flood;          // 14:0xd34e _gAutoFloodDisaster
    int16_t flood_in_progress;   // 14:0xaa94 _gFloodInProgress
    int16_t auto_heat;           // 14:0xd2b8 _gAutoHeatDisaster
    int16_t heat_in_progress;    // 14:0xaf6a _gHeatWaveInProgress
    int16_t auto_cold;           // 14:0xb358 _gAutoColdDisaster
    int16_t cold_in_progress;    // 14:0xdcb6 _gColdWaveInProgress
    int16_t ending_drought;      // 14:0xa91a _gEndingDrought
    int16_t auto_drought;        // 14:0xb47c _gAutoDroughtDisaster
    int16_t drought_in_progress; // 14:0xb608 _gDroughtInProgress
    int16_t auto_fire;           // 14:0xb52a _gAutoFireDisaster
    int16_t fire_in_progress;    // 14:0xb938 _gFireInProgress
    int16_t num_animal_species;  // 14:0xba9a _gNumAnimalSpecies
    int16_t num_plant_species;   // 14:0xbaaa _gNumPlantSpecies
    int16_t create_immortal;     // 14:0xa8cc _gCreateImmortalMutants
    int16_t create_filter;       // 14:0xb604 _gCreateFilterMutants
    int16_t create_carnivore;    // 14:0xd2ae _gCreateCarnivoreMutants
    int16_t use_alternate_ga;    // 14:0xb482 _gUseAlternateGA
    int16_t selected_scenario;   // 14:0xba9c _gTheSelectedScenario
} DisasterState;
static inline void DisasterState_init(DisasterState *self) {
    memset(self, 0, sizeof *self);
}

typedef struct {
    void (*fn)(void *ctx, int16_t, int16_t);
    void *ctx;
} DisasterHooksBeginSongFn;
typedef struct {
    void (*fn)(void *ctx, int16_t);
    void *ctx;
} DisasterHooksShowDisasterDialogFn;
typedef struct {
    void (*fn)(void *ctx, int16_t, int16_t, int16_t);
    void *ctx;
} DisasterHooksRecordHistoryFn;
typedef struct {
    void (*fn)(void *ctx, int, int16_t);
    void *ctx;
} DisasterHooksDisasterOverFn;
typedef struct DisasterHooks {
    // _SZ_BeginSong (5:0x9c70), args as pushed (0x2b00, 0x3f).
    DisasterHooksBeginSongFn begin_song;
    // _ShowDisasterDialog (5:0xada0).
    DisasterHooksShowDisasterDialogFn show_disaster_dialog;
    // _RecordHistory (10:0xd7ec).
    DisasterHooksRecordHistoryFn
        record_history;
    // _DisasterOver (5:0xae54): news-flash string index into
    // _gNewsFlashStringPtrs and history code; the two middle far
    // pointers are both seg14:0xca88 (_gData+0xfc4) at every lifted
    // call site, and the two byte args are 0xff, 0xff.
    DisasterHooksDisasterOverFn disaster_over;
} DisasterHooks;
static inline void DisasterHooks_init(DisasterHooks *self) {
    memset(self, 0, sizeof *self);
}

// Disaster start/end (all void(void) in the original).
void start_heat_wave(DisasterState *s, const DisasterHooks *h);  // 2:0x5b2a
void start_cold_wave(DisasterState *s, const DisasterHooks *h);  // 2:0x5b66
void end_heat_wave(DisasterState *s, const DisasterHooks *h);    // 2:0x5ba2
void end_cold_wave(DisasterState *s, const DisasterHooks *h);    // 2:0x5bf6
void end_of_flood(DisasterState *s, const DisasterHooks *h);     // 2:0x3a0a
void end_of_drought(DisasterState *s, const DisasterHooks *h);   // 2:0x2922
// _CheckIfFireOut 2:0x3d2c: if no presence byte has low bits == 6,
// the fire disaster ends (news 4, code 0x11).
void check_if_fire_out(DisasterState *s, const DisasterHooks *h,
                       const uint8_t* pres, size_t pres_size,
                       int32_t num_cells);

// _GetNumRiverBedCells 2:0x693c / _GetNumWaterCells 2:0x69c4:
// count cellLo bytes with bit 0x80 / 0x40 over gNumCells cells.
int32_t get_num_river_bed_cells(const uint8_t* cell_lo,
                                     size_t size,
                                     int32_t num_cells);
int32_t get_num_water_cells(const uint8_t* cell_lo,
                                 size_t size, int32_t num_cells);

// --- Gene-value accessors (record = orgot/species genome record) ---
int16_t get_gestation_time_gene_val(const uint8_t* rec); // 2:0xe256, (rec[0x26]+1)*2
int16_t get_height_gene_val(const uint8_t* rec);         // 2:0xe3fc, rec[0x1f] or 1
int16_t get_female_pct_gene_val(const uint8_t* rec);     // 2:0xe3c8, rec[0x23]>>4 or 1
int16_t get_gest_size_pct_gene_val(const uint8_t* rec);  // 2:0xe3e2, rec[0x27]>>2 or 1
// 2:0xe414: 0 if rec is null, else 1 << (rec[0x23] & 3).
int16_t get_num_children_gene_val(const uint8_t* rec);
// 2:0xe436: inner[0x28] & 3, 0 if orgot or inner is null (modelled
// by passing the inner pointer, NULL for either null).
int16_t get_gender_gene_val(const uint8_t* inner);
// _GetPlantAgeParams 2:0xe38a: out_a = rec[0x16];
// out_b = rec[0x21] + (rec[0x21] < 0xff ? 1 : 0).
void get_plant_age_params(const uint8_t* rec, int32_t *out_a,
                          int32_t *out_b);
// _GetAnimalAgeParams 2:0xe29a.  base = (int16)(rec[0x21] <<
// life_span_exp) sign-extended, or (1<<exp)+4 if that is 0.
// out_a = base*14/10 (unsigned), out_b = (inner[0x29]*base)>>8 or 4,
// out_c = base, replaced by out_a when (rec[0x23]&0xc)==0xc.
// Engine call sites pass &gSimDailyMaxAge, &gSimDailyFertileAge,
// &gSimDailyOldAge for out_a/b/c respectively.
void get_animal_age_params(const uint8_t* rec,
                           const uint8_t* inner,
                           uint8_t life_span_exp, int32_t *out_a,
                           int32_t *out_b, int32_t *out_c);

// _GetTheRealHeight 2:0xee50 / _GetTheRealWeight 2:0xeea8.
// has_inner = orgot+0 far pointer nonzero.  Stage bits are
// rec[0x22] & 0x30.  See .cpp for the exact shift table.
int32_t get_the_real_height(const uint8_t* rec, bool has_inner);
int32_t get_the_real_weight(const uint8_t* rec, bool has_inner);
// _GetBaselineRoot 2:0x70c2.
int32_t get_baseline_root(const uint8_t* rec,
                               const uint8_t* inner);
// _SetActionDangerLimits 2:0xe268: out_hi = a*b (byte args at
// bp+0xc/bp+0xa), out_lo = (out_hi>>8)*c (bp+0xe); if equal, nudge
// apart (out_lo-- if nonzero, else out_hi++).  bp+6/bp+8 unused.
void set_action_danger_limits(uint8_t a, uint8_t b,
                              uint8_t c, int16_t *out_lo,
                              int16_t *out_hi);

// _GetRandomSpeciesG 2:0xe002: random species-gene byte.  Animal
// branch (bit 0x20) only when QRandom() is odd and animals exist;
// QRand(count) can return count itself (range [0,count]), preserved.
int16_t get_random_species_g(const DisasterState *s, SimRng *rng);
// _TouchUpMutantGenes 2:0xdf46.
void touch_up_mutant_genes(uint8_t* rec, uint8_t* inner,
                           const DisasterState *s, SimRng *rng);
// _CombineGenomeMoveBit 2:0xc844 / _CombineGenomeFoodBit 2:0xc7f8:
// dst byte (rec[0x24] / inner[0x28]) masked bit inherited from
// parent_a (src byte +0x08 / +0x14) when (Random()&0x7f) >=
// threshold, else from parent_b.
void combine_genome_move_bit(uint8_t* dst, const uint8_t* parent_a,
                             const uint8_t* parent_b,
                             uint16_t mask, int16_t threshold,
                             SimRng *rng);
void combine_genome_food_bit(uint8_t* dst_inner,
                             const uint8_t* parent_a,
                             const uint8_t* parent_b,
                             uint16_t mask, int16_t threshold,
                             SimRng *rng);
// _CopyToGenesOnlyStruct 2:0xe460: dst[0..9] = rec[0x1c..0x25];
// if inner, dst[10..33] = inner[0x1e..0x35].
void copy_to_genes_only_struct(const uint8_t* rec,
                               const uint8_t* inner, uint8_t* dst);
// _CopyOrgotGenome 2:0xe062: genome copy dst <- src, then dst bytes
// 0x1c/0x1d/0x1e are raised from 0 to 1.
void copy_orgot_genome(uint8_t* dst, const uint8_t* src,
                       uint8_t* dst_inner,
                       const uint8_t* src_inner);
// _GetGenomeDist 2:0xd448 (orgot vs genes-only struct) and
// _GetGenomeDist2 2:0xd6ba (orgot vs orgot): popcount of XOR over
// orgot bytes 0x1c..0x24 plus, when inner pointers are non-null,
// inner bytes 0x28,0x29,0x1e..0x27,0x2a,0x2b,0x2c (24 bytes max;
// bytes 0x25..0x27 of the orgot and 0x28/0x29-adjacent gaps are
// skipped, verified from the unrolled loads).
int16_t get_genome_dist(const uint8_t* rec,
                             const uint8_t* inner,
                             const uint8_t* genes_only);
int16_t get_genome_dist2(const uint8_t* a,
                              const uint8_t* a_inner,
                              const uint8_t* b,
                              const uint8_t* b_inner);
// _MutateCharGene 2:0xd210: per bit, flip with probability from
// _Get24BitPercent((a*b) << gMutationExp).  Hook stands in for
// _Get24BitPercent (5:0x04cc, not yet lifted).
typedef struct {
    bool (*fn)(void *ctx, int32_t);
    void *ctx;
} Get24BitPercentFn;
void mutate_char_gene(uint8_t *gene, uint8_t a, uint8_t b,
                      uint8_t mutation_exp,
                      const Get24BitPercentFn *get_24_bit_percent);


typedef struct {
    void (*fn)(void *ctx, uint8_t* const (*)[3]);
    void *ctx;
} CombineParentsHooksDoRealGaFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t* const (*)[3]);
    void *ctx;
} CombineParentsHooksDoDefaultGaFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t*);
    void *ctx;
} CombineParentsHooksTouchUpMutantGenesFn;
typedef struct {
    void (*fn)(void *ctx, uint8_t*, uint8_t*);
    void *ctx;
} CombineParentsHooksCheckAnimalMutationFn;
// --- Session 5 tranche ---
// _CombineParentsGenomes 2:0xbbce: dispatch on _gUseAlternateGA to
// _DoAnimalRealGA/_DoAnimalDefaultGA with all three far-pointer
// args; in scenario 5 the second arg (child) is touched up
// (_TouchUpMutantGenes); _CheckAnimalMutation always runs on
// args 2+3.  Verified instruction-by-instruction (loader_view).
typedef struct CombineParentsHooks {
    CombineParentsHooksDoRealGaFn do_real_ga;
    CombineParentsHooksDoDefaultGaFn do_default_ga;
    CombineParentsHooksTouchUpMutantGenesFn touch_up_mutant_genes;
    CombineParentsHooksCheckAnimalMutationFn check_animal_mutation;
} CombineParentsHooks;
static inline void CombineParentsHooks_init(CombineParentsHooks *self) {
    memset(self, 0, sizeof *self);
}
void combine_parents_genomes(const DisasterState *s,
                             uint8_t* const (*args)[3],
                             const CombineParentsHooks *hooks);
// _GetPlantGenomeFromShootPict 2:0xf818: derive genome byte
// rec[0x4a] low bits from picture byte rec[0x3f0]: bits 0x0e are
// cleared (mask 0xf1), then v<2: none; 2-3: 0x08; 4-5: 0x0c;
// >=6: 0x04; plus 0x02 when the remainder (v, v-2, v-4, v-6)
// is exactly 1.  Verified against disassembly thresholds
// (v+0x1388 compared with 0x138a/0x138c/0x138e).
void get_plant_genome_from_shoot_pict(uint8_t* rec);
// 2-byte retf-only stubs (verified): present in the original as
// no-ops, lifted as such so call sites have a faithful target.
void redraw_cells(void);              // _RedrawCells 2:0x1d4c
void seg_code_stub8(void);           // _SegCodeStub8 2:0x6f22
void draw_the_picture_strings(void);  // _DrawThePictureStrings 2:0xfdb8

#endif /* SIMLIFE_SIM_ONE_H */
