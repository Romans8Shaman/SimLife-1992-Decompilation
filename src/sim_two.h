#ifndef SIMLIFE_SIM_TWO_H
#define SIMLIFE_SIM_TWO_H

// SIMTWO_MOD (segment 3) lifted functions, session 3 slice C.
// Records are raw byte buffers at original offsets; far pointers in
// the original become host pointers / spans here.  Member records
// have stride 0x26; a member-list node is {next at +0x00, count word
// at +0x08, members far pointer at +0x0a} and a species record holds
// its list head at +0x20 (all verified in the lifts below).


#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "c_util.h"
#include "rng.h"


typedef struct SimTwoState {
    int16_t meat_leaf_select;   // 14:0xaaa0 _gMeatLeafSelect
    int16_t selected_orgot;     // 14:0xa90e _gSelectedOrgot
    uint8_t* dashboard_species;  // 14:0xd470
    int16_t std_in_progress;    // 14:0xb82c _gSTDInProgress
    int16_t all_stats_on;       // 14:0xb454 _gAllStatsOn
    int16_t the_season;         // 14:0xdbbe _gTheSeason
    int16_t day_of_season;      // 14:0xd322 _gDayOfSeason
    int16_t has_water;          // 14:0xaa5a _gHasWater
    int16_t lower_any;          // 14:0xd304 _gLowerAny
    int16_t same_hi;            // 14:0xd35c _gSameHi
    int16_t lower_one;          // 14:0xb4b2 _gLowerOne
    int16_t draw_all_map_cells; // 14:0xb486 _gDrawAllMapCells
    int16_t map_trail_on;       // 14:0xb61c _gMapTrailOn
    uint8_t sim_tick_plant_stage;  // 14:0xd2bf (byte)
    int16_t use_alternate_ga;   // 14:0xb482 _gUseAlternateGA
    int32_t world_population;   // 14:0xd90c _gWorldPopulation
    int16_t show_extinction;    // 14:0xdb82 _gShowExtinction
} SimTwoState;
static inline void SimTwoState_init(SimTwoState *self) {
    memset(self, 0, sizeof *self);
}

typedef struct MemberListNode {
    struct MemberListNode *next;  // +0x00 far pointer
    int16_t count;          // +0x08 word
    uint8_t* members; // +0x0a far pointer, stride 0x26
} MemberListNode;
static inline void MemberListNode_init(MemberListNode *self) {
    memset(self, 0, sizeof *self);
}
typedef uint8_t* SpeciesArray[32];       // _gZoo/_gLeaf
typedef MemberListNode* SpeciesListArray[32];

// _CopyToPollen 3:0x0000 / _CopyFromPollen 3:0x0020 (10 bytes).
void copy_to_pollen(const uint8_t* rec, uint8_t* pollen);
void copy_from_pollen(const uint8_t* pollen, uint8_t* rec);
// _ClearPredData 3:0x51ec: word at +0x146, clear 0x80 at +0xc6.
void clear_pred_data(uint8_t* rec);
// _ClearPopData 3:0x5160: six 100-byte arrays + two flag bytes.
void clear_pop_data(uint8_t* rec);
// _ClearOutDynamicStats 3:0x4e12: clear 0x44c bytes at the buffer
// pointed to by species+0x148 (NULL modelled directly).
void clear_out_dynamic_stats(uint8_t* dyn_buffer);
// _ClearOutAllDynamicStats 3:0x4e46: only if _gAllStatsOn; zoo and
// leaf dynamic buffers interleaved per index.
void clear_out_all_dynamic_stats(
    const SimTwoState *s,
    uint8_t* const (*zoo_dyn)[32],
    uint8_t* const (*leaf_dyn)[32]);

// _SpreadSTD 3:0x4dd8: infection bit 0x02 at rec+8 spreads to the
// other record, only while _gSTDInProgress.
void spread_std(const SimTwoState *s, uint8_t* a, uint8_t* b);
// _SwapCellHi 3:0xac64: swap _gNextPtr and _gPresPtr.
void swap_cell_hi(void* *next_ptr, void* *pres_ptr);
// _GetSpecies 3:0x8402: kind==2 -> leaf[index], else zoo[index];
// index -1 -> NULL.  No other bounds check in the original.
uint8_t* get_species(int16_t kind, int16_t index,
                           const SpeciesArray *zoo,
                           const SpeciesArray *leaf);
// _SetGlobalSpecies 3:0x844c: sets select/selected/dashboard.
void set_global_species(SimTwoState *s, int16_t index,
                        int16_t kind, const SpeciesArray *zoo,
                        const SpeciesArray *leaf);
// _GetSoilDepth 3:0x36d0: (cellLo[idx] & 0x38) >> 3 where idx is
// cell (flag&1) or cell+gCols, forced even.
int16_t get_soil_depth(const uint8_t* cell_lo, size_t size,
                            int32_t cell, uint8_t flag,
                            int32_t cols);
// _GetWaterXY 3:0xc5fe: step (x,y) by direction bit
// 1,2,4,8,16,32,64,128 = NW,N,NE,E,SE,S,SW,W (y down); no step if
// dir == blocked or dir is not a single listed bit.
void get_water_xy(int16_t dir, int16_t *x, int16_t *y,
                  int16_t blocked);
// _GetLineLengths 3:0xa8a6: |c-a| and |d-b| with sign outputs
// (-1 if the difference was negative, else +1; zero gives +1).
void get_line_lengths(int32_t a, int32_t b, int32_t c,
                      int32_t d, int32_t *out_x,
                      int16_t *sign_x, int32_t *out_y,
                      int16_t *sign_y);
// _SetAltVectors 3:0xc584.
void set_alt_vectors(SimTwoState *s, const uint8_t* cell_lo,
                     size_t size, int8_t v1, int8_t v2,
                     int8_t v3, int8_t bit, int32_t cell);
// _ChangeSeason 3:0x2338: season from gDay vs equinox/solstice
// words (zero-extended); resets day_of_season on a match.
void change_season(SimTwoState *s, int32_t day,
                   int16_t vernal_equinox,
                   int16_t summer_solstice,
                   int16_t autumnal_equinox);
// _EraseAllTrails 3:0xe5a4: zero trail bytes; redraw flag if the
// trail layer is on.  (Lock/unlock of the trail handle and nulling
// _gTrailCell are caller-side in this model.)
void erase_all_trails(SimTwoState *s, uint8_t* trail,
                      size_t size, int32_t num_cells);

// _FlowerPlant 3:0x2c40 / _DontFlowerPlant 3:0x2caa.  frame_dirty
// stands in for _FrameArrayDirty (6:0x549e) with the four words as
// pushed; note the originals pass overlapping stack words, so the
// word roles are not yet named.
typedef struct {
    void (*fn)(void *ctx, const int16_t (*)[4]);
    void *ctx;
} FrameDirtyFn;
void flower_plant(SimTwoState *s, int32_t cell,
                  uint8_t* plant_cell, size_t plant_cell_size,
                  uint8_t* cell_lo, size_t cell_lo_size,
                  const int16_t (*frame_words)[4],
                  const FrameDirtyFn *frame_dirty);
void dont_flower_plant(SimTwoState *s, int32_t cell,
                       uint8_t* plant_rec, uint8_t* plant_cell,
                       size_t plant_cell_size, uint8_t* cell_lo,
                       size_t cell_lo_size,
                       const int16_t (*frame_words)[4],
                       const FrameDirtyFn *frame_dirty);

// _FindTheOrgot 3:0x838a: first member at/after start_index in the
// species chain whose (member[8]&1) equals alive_byte.
uint8_t* find_the_orgot(MemberListNode* head,
                             int16_t start_index,
                             uint8_t alive_byte);
// _FindOrgotXYSpecies 3:0x8b0a: live member (member[8] !, any
// bit) whose inner record is at (x, y): inner word+0 == x (with
// high word 0), inner byte+2 == y.  inner_of resolves member+0.
typedef struct {
    const uint8_t* (*fn)(void *ctx, const uint8_t*);
    void *ctx;
} InnerOfFn;
uint8_t* find_orgot_xy_species(
    int32_t x, int32_t y, MemberListNode* head,
    const InnerOfFn *inner_of);
// _FindOrgotNumSpecies 3:0x8bbe: live member (bit 0) with dword id
// at member+4, in leaf[index] if meat_leaf_select==2 else zoo.
uint8_t* find_orgot_num_species(int16_t index, int32_t id,
                                     const SimTwoState *s,
                                     const SpeciesListArray *zoo_lists,
                                     const SpeciesListArray *leaf_lists);
// _PlaceOneOrgot 3:0x8a42: kind==2 plants (also bumps species+8),
// else animals; cell byte = index|0x80, species population at +4
// incremented, cellLo low bits set to 4.
void place_one_orgot(int32_t cell, int16_t kind,
                     int16_t index, uint8_t* plant_cell,
                     size_t plant_cell_size,
                     uint8_t* animal_cell,
                     size_t animal_cell_size, uint8_t* cell_lo,
                     size_t cell_lo_size, const SpeciesArray *zoo,
                     const SpeciesArray *leaf);

// _GetPlantGenomeDist 3:0x01b6: 2 * popcount XOR over 9 bytes.
int16_t get_plant_genome_dist(const uint8_t* a,
                                   const uint8_t* b);
// _CombinePlantGenomes 3:0x02c8: dispatch on _gUseAlternateGA; the
// four far-pointer args are passed through unnamed.
typedef struct {
    void (*fn)(void *ctx, const uint8_t *const (*)[4]);
    void *ctx;
} DoRealGaFn;
typedef struct {
    void (*fn)(void *ctx, const uint8_t *const (*)[4]);
    void *ctx;
} DoDefaultGaFn;
void combine_plant_genomes(
    const SimTwoState *s, const uint8_t* const (*args)[4],
    const DoRealGaFn *do_real_ga,
    const DoDefaultGaFn *do_default_ga);
// _AsexualPlantGenetics 3:0x0a92: copy 10 genome bytes via a temp,
// mutate hook (_MutatePlantGenome 3:0x0040) with src[9].
typedef struct {
    void (*fn)(void *ctx, uint8_t*, uint8_t);
    void *ctx;
} MutateFn;
void asexual_plant_genetics(
    const uint8_t* src, uint8_t* dst,
    const MutateFn *mutate);

// _GetPointNum 3:0x9c46: nth node (1-based) of the fractal point
// list, NULL past the end.  Original dereferences a null head
// when n != 1; guarded here.
typedef struct FractPoint {
    struct FractPoint *next;  // +0x00 far pointer
} FractPoint;
static inline void FractPoint_init(FractPoint *self) {
    memset(self, 0, sizeof *self);
}
const FractPoint* get_point_num(const FractPoint* head, int16_t n);

// _AddBranchPoint 3:0xa3a8 / _AddRiverPoint 3:0xa414: append to a
// point list capped at 0x31f entries; when full, overwrite slot
// QRand(0x320) (which can be 0x320 itself, one past the cap --
// preserved; the caller's array must have room).
typedef struct PointListPoint {
    int16_t first;
    int16_t second;
} PointListPoint;
typedef struct PointList {
    PointListPoint *points;
    int16_t next_free;  // _gNextFreeBranch/RiverPoint
} PointList;
static inline void PointList_init(PointList *self) {
    memset(self, 0, sizeof *self);
}
void add_branch_point(PointList *list, int32_t x, int32_t y,
                      SimRng *rng);
void add_river_point(PointList *list, int32_t x, int32_t y,
                     SimRng *rng);


// --- Session 5 tranche ---
// _CheckAnimalDiversityFood 3:0x71c6: bump _gAnimalDiversity
// (14:0xdd94, 6 int16 counters per species row, stride 12) from
// inner-genome food bits at inner[0x28]: bit 0x80->row[0],
// 0x10->row[1], 0x20->row[2], 0x04->row[3], 0x40->row[4],
// 0x08->row[5].  Offsets verified from the inc displacements
// (es:[index*12-0x2262] == 0xdd9e+index*12, etc.).
typedef int16_t AnimalDiversityRow[6];
void check_animal_diversity_food(int16_t index,
                                 const uint8_t* inner,
                                 AnimalDiversityRow* rows,
                                 size_t row_count);
// _CheckPlantDivSeedNect 3:0x73e8: bump one _gPlantDiversity
// counter (14:0xddd2, 8 int16 per row, stride 16) selected by
// rec[0x22] stage bits (0x0c) and bit 0x02:
//   stage 0x0c: bit2 ? row[0] : row[4]
//   stage 0x00: bit2 ? row[2] : row[6]
//   stage 0x04: bit2 ? row[3] : row[7]
//   stage 0x08: bit2 ? row[1] : row[5]
typedef int16_t PlantDiversityRow[8];
void check_plant_div_seed_nect(int16_t index,
                               const uint8_t* rec,
                               PlantDiversityRow* rows,
                               size_t row_count);
// _GetSingleContinueSpeciesGeneMax 3:0x66f2 /
// _GetSingleDiscreteSpeciesGeneMax 3:0x673e: fill a 64-entry
// uint16 gene pool via the pool hook (_GetSingle*SpeciesGenePool,
// not yet lifted), return the first index holding the maximum,
// or -1 when every entry is 0 (strict > comparison, verified).
typedef uint16_t GenePool[64];
typedef struct {
    void (*fn)(void *ctx, GenePool *pool);
    void *ctx;
} FillPoolFn;
int16_t get_single_continue_species_gene_max(
    const FillPoolFn *fill_pool);
int16_t get_single_discrete_species_gene_max(
    const FillPoolFn *fill_pool);
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} WipeOutHooksFreeTheHiliteOrgotFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} WipeOutHooksCloseAllButMapAndEditFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} WipeOutHooksFreeAllSpeciesFn;
// _WipeOutPop 3:0xaca6: no-op returning 0 when the world is empty;
// otherwise free hilite, close windows, free all species with
// _gShowExtinction temporarily cleared (restored after), return 1.
typedef struct WipeOutHooks {
    WipeOutHooksFreeTheHiliteOrgotFn free_the_hilite_orgot;
    WipeOutHooksCloseAllButMapAndEditFn close_all_but_map_and_edit;
    WipeOutHooksFreeAllSpeciesFn free_all_species;
} WipeOutHooks;
static inline void WipeOutHooks_init(WipeOutHooks *self) {
    memset(self, 0, sizeof *self);
}
int16_t wipe_out_pop(SimTwoState *s, const WipeOutHooks *hooks);
// _GetOneOrgotStorage 3:0x8194: _GetOrgotStorage(1, a, b).
typedef struct {
    void (*fn)(void *ctx, int16_t, uint8_t*, uint8_t*);
    void *ctx;
} GetOrgotStorageFn;
void get_one_orgot_storage(
    uint8_t* a, uint8_t* b,
    const GetOrgotStorageFn *get_orgot_storage);
// _RedrawMapLayerButtons 3:0xacf4: 2-byte retf-only stub.
void redraw_map_layer_buttons(void);

#endif /* SIMLIFE_SIM_TWO_H */
