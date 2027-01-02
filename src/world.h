// Deterministic world loading + headless engine-run backbone.
//
// This is the bring-your-own-data spine of the native port: it owns the
// provisional SimState, the seedable SimRng, the five .LIF grid layers,
// the embedded species/member records (raw, via data_files parser) and
// an optional WINGALF index summary, and it advances the world one
// engine call ("tick") at a time through run_sim_life_engine.
//
// Session 5 wiring: the lifted cell/animal loop drivers and helpers
// (bone, plant age/seasonal/metabolism/sprout/drop-leaves, animal
// neighbourhood/health/older/gestation/tick-energy decision tree,
// kill/death) run against a decoded engine model (species protos,
// member/inner records) built from the raw .LIF records at load.
// Session 6 wiring: the eat/move/sex/birth/turn/seed/pollination
// action bodies are lifted and wired (notes/engine_actions.md);
// births and seeds append/reuse member slots in the flat model.
// Session 7/8: daily/disaster/soil/climate/autospeciate bodies
// wired; remaining no-op hooks are UI/dialog/song/dump plus the
// precise hooks listed in notes/daily_session8.md.
// Session 12: default initialize/free species are backed by
// World storage (protos/inner/records/members/census/tile bank),
// so scramble randomize/populate runs in the World path; see
// notes/session12_world.md.
//
// Evidence/hypothesis status: notes/world_loading.md (loading),
// notes/engine_wiring.md (tick wiring, checksum change rationale).

#ifndef SIMLIFE_WORLD_H
#define SIMLIFE_WORLD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "c_util.h"
#include "daily.h"  /* CensusBufferRegistry (session 10) */
#include "data_files.h"
#include "engine.h"
#include "engine_loops.h"
#include "game_state_io.h"
#include "rng.h"
#include "sim_state.h"

/* C17 ownership: World_init/World_free own layers, records,
 * members, strings, bio, lif_base, wingalf, loop_state and every
 * model vector below.  World_copy deep-copies, World_move
 * transfers (dst initialised; move re-inits src).  WingalfSummary/
 * WorldSummary/LoadOptions likewise have _init/_free (LoadOptions
 * _init sets load_wingalf=true, seed unset).  Output params must
 * be initialised and are reset before use; error may be NULL;
 * options may be NULL meaning defaults.  Methods are
 * World_<name>(World *self, ...) / (const World *self, ...);
 * WorldSummary_to_string(const WorldSummary *, SlString *out). */

/* Named vector types for World model fields (field names kept). */
typedef struct { uint16_t *data; size_t size, cap; } U16Vec;
typedef struct { int32_t *data; size_t size, cap; } I32Vec;
typedef struct { char *data; size_t size, cap; } CharVec;

// .LIF layer order (loader order, notes/record_layouts.md): flags bits
// 2..6 in _gLoadMapLayers.  _cellHi2/_gPresPtr are not persisted.
typedef enum {
    kCellLo = 0,
    kCellHi1 = 1,
    kPlantCell = 2,
    kAnimalCell = 3,
    kTrailCell = 4
} Layer;
enum { kLayerCount = 5 };

// WINGALF.DAT/.NDX index summary.  Header/index validation only; the
// payload/LZSS/DPCM decoding stays in tools/wingalf_unpack.py until a
// C++ consumer (renderer/sound) exists -- no duplicated unpacker here.
// Format: notes/wingalf.md + tools/wingalf_unpack.py header.
typedef struct {
    uint32_t record_count;
    uint32_t payload_bytes;   // DAT header field; file is 14+this
    uint32_t packed_records;  // NDX flags bit0 set (0x05/0x01)
    // Record count per NDX type/class byte (index = type).
    uint32_t by_type[256];
} WingalfSummary;
void WingalfSummary_init(WingalfSummary *self);
void WingalfSummary_free(WingalfSummary *self);

typedef struct {
    SlString world_name;
    SlString source_path;  // .LIF path loaded, "" for synthetic
    int32_t rows;
    int32_t cols;
    size_t plant_species;
    size_t animal_species;
    size_t plant_members;
    size_t animal_members;
    int32_t day;
    int32_t year;
    int32_t time_of_day;
    int16_t season;
    int16_t day_of_season;
    uint64_t ticks_run;
    bool has_wingalf;
    uint32_t wingalf_records;
    uint64_t checksum;
} WorldSummary;
void WorldSummary_init(WorldSummary *self);
void WorldSummary_free(WorldSummary *self);
void WorldSummary_copy(WorldSummary *dst, const WorldSummary *src);
void WorldSummary_to_string(const WorldSummary *self, SlString *out);

typedef struct {
    SimState state;
    SimRng rng;

    int32_t rows;
    int32_t cols;
    SlBytes layers[kLayerCount];

    SpeciesRecordVec plant_records;
    SpeciesRecordVec animal_records;
    MemberRecordVec plant_members;
    MemberRecordVec animal_members;

    // .LIF metadata preserved verbatim (empty/zero for synthetic worlds).
    SlString world_name;
    SlString source_path;
    uint8_t lif_flags;
    SlBytes bio_raw;  // 1702-byte BioGameRec as loaded
    BioGameState bio;  // decoded converter state (session 5)
    bool has_bio;
    // Parsed .LIF as loaded (session 8), retained as the save
    // base for container/icon preservation in World_save_lif().
    // plant_records/animal_records above are the live species
    // records (appended/erased by autospeciation); lif_base's
    // copies stay as-loaded.
    LifFile lif_base;
    bool has_lif_base;
    struct { bool has; WingalfSummary value; } wingalf;

    // Decoded engine model (session 5; authoritative during ticks,
    // raw records above remain the loaded source).  Flat storage so
    // World stays copyable; pointer views are rebuilt every tick.
    // Far pointers in the original records are marker dwords (0/1)
    // here, resolved by index through the hook lambdas in world.c.
    WeatherFactors weather;
    int16_t sound_count[11];  // gSoundCount, zeroed daily
    EngineLoopState loop_state;
    Proto1012Vec leaf_protos;
    Proto1012Vec zoo_protos;
    SlBytes leaf_proto_inner;  // stride 58, aligned with leaf_protos
    SlBytes zoo_proto_inner;   // stride 58, aligned with zoo_protos;
                             // genes at +0x1e from record +40..63
    SlBytes plant_member_model;   // stride 0x26, file order
    SlBytes animal_member_model;  // stride 0x26, grouped by species
    SlBytes animal_inner_model;   // stride 58, aligned with animals
    U16Vec plant_member_species;
    I32Vec plant_member_cell;
    U16Vec animal_member_species;
    SlBytes plant_pollen;    // 10 B per plant member
    SlBytes animal_pollen;   // 10 B per animal member
    SlBytes animal_fathers;  // 34 B per animal member
    CharVec plant_has_pollen;
    CharVec animal_has_pollen;
    CharVec animal_has_fathers;
    // Cell -> animal slot index for find hooks (backbone only,
    // rebuilt each tick, maintained on move/birth/kill; not part
    // of the checksum).  Without it the find hooks are O(n^2) at
    // map-filling populations (SOCIALLE reaches ~8000 animals).
    I32Vec animal_cell_index;
    /* Census dynamic-stat buffers (session 10): persist across
     * days; proto pointers remapped on copy. */
    CensusBufferRegistry census_buffers;
    /* Session 12 species-storage integration.  species_tile_bank
     * is the World-owned raw icon tile bank (128 B/tile, genome.h
     * layout; empty until World_set_species_tile_bank copies one
     * in, e.g. from TileSet.tiles).  Daily initialize/icon/
     * modify-icons bodies operate on it in place; it is
     * presentation state and deliberately excluded from
     * World_checksum (like the WINGALF summary).  Deep-copied.
     * presentation/mutant counters/diversity/evaluation are the
     * DailyWorldIO fields that must persist across the stack-lived
     * DailyIoOwner instances world.c builds per daily/engine call
     * (original DGROUP globals); synced in/out by the owner.
     * data_log_file is borrowed (caller owns/closes it, World_free
     * never does; a World_copy shares the sink). */
    SlBytes species_tile_bank;
    int32_t species_tile_bank_tiles;
    DailyPresentationLog presentation;
    int32_t leaf_mutant_num;  /* _gLeafMutantNum */
    int32_t meat_mutant_num;  /* _gMeatMutantNum */
    int16_t animal_diversity[4][6];
    int16_t plant_diversity[8][8];
    int16_t animal_move_diversity[4];
    int16_t animal_food_diversity[6];
    int32_t evaluation_score;
    int32_t evaluation_pct_change;
    int32_t eval_values[18];   /* ds:0x74aa, session 51 */
    int16_t eval_visible[16];  /* ds:0x748a */
    int16_t eval_status_ptr;   /* ds:0x74f6, session 55 */
    bool data_log_on;
    FILE *data_log_file;
    uint32_t data_log_options; /* 24-bit DUMP_OPT_* word; 0 = ALL sentinel */
    const DumpTables *dump_tables;        /* borrowed, may be NULL */
    const DumpStringTable *dump_history_texts; /* borrowed, may be NULL */
    bool fix_icon_recolour;  /* opt-in _ChangeTileColor fix */
    // Hook/action statistics (not original globals).  stub_* names
    // kept for compatibility; session 6 they count lifted calls.
    uint64_t deaths_by_cause[8];
    uint64_t kills;
    uint64_t sprout_calls;
    uint64_t stub_try_birth;
    uint64_t stub_drop_seed;
    uint64_t stub_bring_seed;
    uint64_t stub_pollinate;
    uint64_t stub_give_pollen;
    uint64_t stub_eat;
    uint64_t stub_move;
    uint64_t stub_sex;
    uint64_t stub_share;
    uint64_t stub_turn;
    uint64_t stub_auto_speciate;  // lifted calls (session 7)

    // Backbone bookkeeping (not original globals).
    uint64_t ticks_run;
    uint64_t cells_visited;
    uint64_t trail_cleared;
    uint64_t krill_gate_draws;  // Random() draws at the krill gate
    uint64_t krill_steps;       // sun_krill_step calls that changed a byte
    int16_t last_animal_start_species;  // QRandom()&31 draw, see .c
    /* Session 61: Carrot input snapshot (presentation/input
     * state, excluded from checksum; still_down false in
     * headless runs so determinism is untouched).  Mouse in
     * edit-window client pixels; tile_left/top = edit tile
     * area origin; edit_origin = view cell origin. */
    struct {
        bool still_down, option_key;
        int mouse_x, mouse_y;
        int edit_origin_x, edit_origin_y;
        int tile_left, tile_top;
        bool dashboard_plant;
        int dashboard_species;
        bool hilite_valid, hilite_plant;
        int hilite_species;
        int32_t hilite_number;
    } carrot;
} World;
void World_init(World *self);
void World_free(World *self);
void World_copy(World *dst, const World *src);
void World_move(World *dst, World *src);
size_t World_plant_alive(const World *self);
size_t World_animal_alive(const World *self);
SlBytes *World_layer(World *self, Layer l);
const SlBytes *World_layer_const(const World *self, Layer l);
int32_t World_num_cells(const World *self);
/* One tick = one _RunSimLifeEngine call at the current
 * gTimeOfDay, then counter advance (notes/world_loading.md).
 * run_ticks(n) is n ticks; n<=0 is a no-op.  Deterministic for
 * a given (data, seed). */
void World_run_tick(World *self);
void World_run_ticks(World *self, int64_t n);
/* Disasters-menu body dispatch (session 9): run the lifted
 * _DoCommandB start/end body for a disaster command id whose
 * in-progress flag the caller (MainLoop) has already toggled
 * to turning_on.  Ids: plague 0x888, STD 0x7f4, heat 0x884,
 * cold 0x88c, flood 0x885 (off = _EndOfFlood), drought 0x886
 * (off = _EndOfDrought), fire 0x882 (on = _StartAFire with
 * the _DoCommandB QRandom count, off = _ExtinguishFires),
 * poacher 0x866 (_StartDozer/_EndDozer), comet 0x841 and
 * teleport 0x843 (one-shot, turning_on ignored).  Returns
 * false for any other id (nothing run).  UI/dialog/song
 * effects inside the bodies are the DailyWorldIO no-op hooks
 * (headless); history is recorded. */
bool World_apply_disaster_command(World *self, int id,
                                  bool turning_on);
/* ---- Species storage (session 12) -------------------------------
 * The default _InitializeSpecies/_FreeOneSpecies owner hooks,
 * backed by World storage instead of daily.c's owned slots:
 * proto (1012 B) + proto inner (58 B) + SpeciesRecord (save
 * record, icons synced from the tile bank when one is set) stay
 * index-aligned in leaf/zoo arrays, members keep flat slots
 * (dead slots are reused by later births/populate), census
 * buffers are freed/reallocated through census_buffers, and
 * io.zoo/io.leaf views are refreshed for the daily bodies.
 * These hooks are wired into every DailyIoOwner world.c builds,
 * so _ScrambleExtinctSpecies randomize/populate and the
 * scenario-5 yearly free run on World storage in the tick path.
 *
 * World_set_species_tile_bank copies tiles*128 bytes in
 * (bank NULL with tiles 0 clears); false on bad arguments.
 * The bank is presentation state, excluded from the checksum. */
bool World_set_species_tile_bank(World *self, const uint8_t *bank,
                                 int32_t tiles);
/* Session 13 read-back: copy the World bank (autospeciate /
 * initialize / icon edits) into dst (tiles*128 bytes).
 * False, dst untouched, when no bank is set or it is shorter
 * than requested. */
bool World_read_species_tile_bank(const World *self, uint8_t *dst,
                                  int32_t tiles);
/* Initialize (create or reuse) species slot `index`: live
 * members of a reused slot are killed, its census buffer freed,
 * proto/inner/record zeroed, then initialize_species_core runs
 * (genome, icon tile base/flips/common colour, census alloc
 * when gAllStatsOn).  `index` must be 0..31 and at most the
 * current slot count (append); a gap index is rejected (NULL,
 * no state change) because World storage is contiguous where
 * the original zoo/leaf pointer arrays could hold holes --
 * scramble fills slots sequentially, so it never hits this.
 * Appending bumps gNumPlant/AnimalSpecies to index+1 (the
 * randomize is_new caller duty; the hook itself does not, so
 * scramble does not double-count).  Returns the proto in World
 * storage (invalidated by species delete/copy/move/free), or
 * NULL on a bad index.  RNG draws are initialize_species_core's. */
uint8_t *World_initialize_species(World *self, bool is_animal,
                                  int16_t index, const char *name);
/* _FreeOneSpecies on a World slot: daily default semantics
 * (population-dword-zero is a no-op returning 0) plus World
 * cell-index/side-record cleanup.  The slot, record and species
 * count are retained (extinct species, reusable by
 * World_initialize_species); the census buffer is freed.
 * Returns members killed, or -1 on a bad index. */
int32_t World_free_one_species(World *self, bool is_animal,
                               int16_t index);
/* _ScrambleExtinctSpecies(0) against World storage (the daily
 * block already calls it yearly in scenario 5; this entry is
 * for menus/tests).  Randomize/populate now run because the
 * initialize hook is World-backed. */
void World_scramble_extinct_species(World *self);
/* Session 30 item 1: _FillUpRandomSpecies 4:0x8524 (scenario
 * 5): randomize empty plant slots then empty animal slots up
 * to count (clamped 0x20; gates gDoPlantMutants/
 * gDoAnimalMutants), then populate each empty-population
 * species interleaved plant/animal with gDefs words 42..45
 * (plant) / 46..49 (animal) counts by world size, grouping
 * 9/10 by _QRandom&1, placement by proto habitat bits.
 * Existing extinct protos are populated, not re-randomized
 * (the original randomizes only null slots; port slots are
 * retained). */
void World_fill_up_random_species(World *self, int count);
int World_populate_species(World *self, bool is_animal, int species,
                           int count, int placement, int grouping);
int World_kill_species(World *self, bool is_animal, int species,
                       int count);
/* Session 60: LifeOps exact-cell add/kill/move. */
int World_add_orgot_at_cell(World *self, bool is_animal,
                            int species, int cell);
bool World_kill_orgot_at_cell(World *self, bool is_animal,
                              int cell);
bool World_move_orgot_cell(World *self, bool is_animal, int src,
                           int dst);
/* Session 61: publish Carrot mouse/modifier/target snapshot
 * sampled by the UI before ticking (_ComputeTickEnergy
 * 2:0x97ba carrot block). */
void World_set_carrot_input(World *self, bool still_down,
                            bool option_key, int mouse_x,
                            int mouse_y, int edit_origin_x,
                            int edit_origin_y, int tile_left,
                            int tile_top, bool dashboard_plant,
                            int dashboard_species,
                            bool hilite_valid, bool hilite_plant,
                            int hilite_species,
                            int32_t hilite_number);
/* Session 29 item 4: Build World OK tail (_ShowWorldDesignDLOG
 * wipe/alloc semantics) + _BuildAWorld terrain chain.  Gauge,
 * option (gThingsToCreate/gMakeLakes/gShowWorldSteps, modifier
 * keys) and size fields are read from SimState; size_code is the
 * dialog's pending size (0/1/4/0x10).  See
 * notes/session29_item4_build_world.md. */
void World_build_world(World *self, int size_code);
/* _PrePopulateTheWorld(animal_groups, plant_groups): grouping 9,
 * per-species placement, gDefs place counts by world size. */
void World_pre_populate(World *self, int animal_groups,
                        int plant_groups);
size_t World_species_alive(const World *self, bool is_animal,
                           int species);
/* Session 60: _UpdateAllSpeciesTimeStuff (Physics accept). */
/* Session 61: Speciate dialog actions (_ShowSpeciateDLOG
 * 6:0x6aca): 0 = make member prototype of its species
 * (_CopyOrgotGenome to proto), 1 = make member into a new
 * species (_CreateNewSpecies + history 0x3c/0x19 +
 * _ChangeTheSpecies + genome/icon copy + _ModifyIcons),
 * 2 = change member into target species.  Member resolved
 * by kind+source species+member number; false (no change)
 * when not found / target invalid / kind full (==32 gate
 * is in MainLoop; >=32 also refused here).  On success
 * *out_target (if non-NULL) = resulting species index and
 * *out_number = resulting member number. */
bool World_speciate_action(World *self, int action, bool plant,
                           int source, int target,
                           int32_t member_number,
                           int *out_target,
                           int32_t *out_number);
int World_update_all_species_time_stuff(World *w, int old_exp,
                                        int new_exp);
/* Session 23 item 5: SpeciesLab/BiologyLab world operations.
 * World_population_to_prototype: _DoPopulation2Protoype
 * 4:0x5e54 on the selected proto (do_population2_prototype).
 * World_prototype_to_population:
 * _ModifyAnimalPopulationGenome 4:0x6c52 /
 * _ModifyPlantPopulationGenome 4:0x6d44 via
 * _ModifyOneInPopulation 4:0x6b4c + _SetConsistentState
 * 2:0xe4ba (lifted in world.c).  Plant iteration is every
 * live plant pointer in cell order with NO species filter,
 * as in the original (preserved quirk).
 * World_create_species: _CreateNewSpecies 4:0x6e30 append
 * (initialize, blank icon tile 0x218 animal / 0x219 plant
 * into all four species tiles, count++, icon common colour;
 * history 0x17 + data-log species-created in the caller
 * case are recorded here).  The blab-string default name is
 * not extracted, so the name is left empty (labelled
 * remainder, as in owner_copy_species).
 * World_copy_species: _CopyASpecies 4:0x54c6 append via
 * owner_copy_species + history 0x17.  All return false on a
 * bad index / full kind, with no state change. */
bool World_population_to_prototype(World *self, bool is_animal,
                                   int16_t index);
bool World_prototype_to_population(World *self, bool is_animal,
                                   int16_t index);
bool World_create_species(World *self, bool is_animal);
bool World_copy_species(World *self, bool is_animal,
                        int16_t index);
/* Session 28 item 2: remaining _ProcBiologyLab buttons.
 * World_delete_species: _DeleteASpecies 4:0x4be8 -- dump
 * DELE record, free the species' members
 * (World_free_one_species), remove proto/record/inner,
 * shift later species down and renumber proto+0x3e8,
 * member species tags and the animal/plant cell layer
 * species field (byte & 0x1f, values above the deleted
 * index decrement [V tail loop]).  Returns members freed,
 * or -1 on a bad index (no state change).
 * World_delete_all_species: _ZapAllSpecies kind arm --
 * delete every species of the kind, highest index first.
 * Returns species deleted.
 * World_save_species_bytes: _gSaveSpeciesFile (one, SPAL/
 * SPPL) / _gSaveSpeciesSet (set, SLAS/SLPS) byte image:
 * MacBinary header (type = chunk tag, creator SMLS,
 * colour flag = world flag) + 22-byte chunk + records
 * synced from live protos.  index < 0 saves the whole set.
 * The original stamps chunk field8/timestamp from
 * _GetDateTime; the port writes 0 (deterministic; loaders
 * ignore both, zoo specimens carry field8 = 0).
 * World_load_species_bytes: _gLoadSpeciesFile (append one
 * created species from the first record) /
 * _gLoadSpeciesSet (_ZapAllSpecies then create each record,
 * at most 32).  replace_set selects the set form.  Kind
 * comes from the chunk (chunk+18 bit0); a kind mismatch
 * with is_animal is rejected before any state change.
 * Returns species loaded, or -1 on parse/kind failure. */
int32_t World_delete_species(World *self, bool is_animal,
                             int16_t index);
int World_delete_all_species(World *self, bool is_animal);
bool World_save_species_bytes(World *self, bool is_animal,
                              int16_t index, SlBytes *out);
int World_load_species_bytes(World *self, bool is_animal,
                             bool replace_set,
                             const SlBytes *data);
/* Session 28 item 4 (evidence sweep): WINGALF records the port
 * never consumed.  World_load_gdefs: _LoadGDefs (5:0x085c)
 * type-9 id 10001 payload -> state.gDefsWords (copy from +4,
 * BE u32s at +26, BE u16s at +46; notes/gdata_gdefs.md).
 * False (no state change) on a short/foreign payload.
 * World_load_scenario: _gLoadScenarioResource (5:0x2ea6) +
 * _loadResourceToSpecies/_loadSpeciesResource for scenario
 * 0..7: type-30 physics/world params, type-31 species id
 * lists, type-32/33 species genome records, type-160/161
 * names ('_' -> ' ').  All records are validated before any
 * mutation; then all species are deleted and recreated.
 * The caller builds the world afterwards (_BuildAWorld in
 * _g_SelectScenarioNumber).  Provider returns a borrowed
 * payload span for (type,index) or false. */
bool World_load_gdefs(World *self, SlConstByteSpan payload);
typedef bool (*WorldWingalfProvider)(void *ctx, int type,
                                     int index,
                                     SlConstByteSpan *out);
bool World_load_scenario(World *self, int scenario,
                         WorldWingalfProvider provider,
                         void *provider_ctx);
/* Session 28 item 2: Gene Pool allele data.  Counts are the
 * lifted discrete gene pool (_GetSingleDiscreteSpeciesGenePool
 * 3:0x6a12 via daily_discrete_gene_pool) of the selected
 * species for discrete gene dgene_sel (gDgeneSelAnimal/
 * Plant, 1..9 animal / 1..6 plant); counts[0..5] are the
 * six bar buckets _DrawAlleleGraph 10:0xa06e draws
 * (objects 0x163c..0x1641), total is the sum over all 64
 * buckets (the pred/prey-bin total the original uses for
 * genes 6/7), present[i] marks the proto itself carrying
 * allele i (the _DrawAlleleGraph local_30 computation, same
 * bucket mapping applied to the proto/inner).  False (zeroed
 * outputs) on a bad species/gene. */
bool World_genepool_alleles(World *self, bool is_animal,
                            int16_t index, int dgene_sel,
                            uint32_t counts[6],
                            uint32_t *total, bool present[6]);
/* Session 41: whole Gene Pool panel data for the original
 * gGene* selection (recompute helper 10:0x98ac +
 * _GetSpeciesGenePool 3:0x6002): bins[row] is the 32-bin
 * continuous-gene histogram for sel[row]
 * (gCGeneSelAnimal/Plant) summed over the shown species
 * (all of the kind when all_down, else species_num);
 * *total is the population total (proto+4 minus proto+8
 * summed over the same species, skipping species whose two
 * counters are equal, as the original does); marker[row] is
 * the single shown species' prototypical gene byte for the
 * 10:0xc0ac marker line (*marker_valid false in all mode or
 * with no species); allele_counts/present follow
 * _DrawAlleleGraph for dgene_sel over the same species set,
 * with *allele_total the bar denominator (population total,
 * except animal genes 6/7 use the pred/prey-bin sum).
 * Outputs are zeroed first; false only on bad arguments. */
bool World_genepool_panel(World *self, bool is_animal,
                          bool all_down, int species_num,
                          const uint8_t sel[9], int dgene_sel,
                          uint16_t bins[9][32], uint32_t *total,
                          uint8_t marker[9], bool *marker_valid,
                          uint32_t allele_counts[6],
                          uint32_t *allele_total,
                          bool allele_present[6]);
/* FNV-1a 64 over a defined field list (world.c) + all layer,
 * species-record and member-record bytes; includes RNG state.
 * grid_checksum covers layers only. */
uint64_t World_checksum(const World *self);
/* Sweep 2: _DrawTheMap plague pre-pass input (6:0x25ea):
 * out[cell] = 1 where a live animal with member[8] & 2
 * (plague/STD) sits.  out is zeroed for n cells first. */
void World_plague_cells(const World *self, uint8_t *out, size_t n);
uint64_t World_grid_checksum(const World *self);
/* Save the live world as .LIF bytes (session 8; see world.c).
 * Requires has_lif_base.  When options->world_name is unset and
 * world_name is non-empty it is passed through, as the CLI did. */
bool World_save_lif(const World *self, SlBytes *out,
                    const LifSaveOptions *options, SlString *error);
void World_summary(const World *self, WorldSummary *out);

typedef struct {
    // Deterministic seed.  When unset, a .LIF load uses the file's
    // BioGameRec rng_seed (the original _gLoadGameFile re-seeds via
    // _SetQRandSeed, notes/record_layouts.md); a synthetic world uses 1
    // (the DGROUP initial QRand seed).
    struct { bool has; int32_t value; } seed;
    // When loading from a directory, also summarise WINGALF.DAT/.NDX if
    // found next to the game data.  Absent archive is not an error;
    // a present-but-corrupt one is.
    bool load_wingalf;
} LoadOptions;
void LoadOptions_init(LoadOptions *self);
void LoadOptions_free(LoadOptions *self);

// Initialise a synthetic empty world (zeroed layers) through the same
// SIMINIT order as a file load.  rows/cols must be positive.
bool make_empty_world(int32_t rows, int32_t cols, World *out,
                      SlString *error, const LoadOptions *options);

// Load a .LIF world from raw file bytes (MacBinary-wrapped, as shipped).
bool load_world_from_lif_bytes(const SlBytes *data, World *out,
                               SlString *error,
                               const LoadOptions *options);

// Load from a path that is either a .LIF file or a data directory.
// Directory search (first match wins, .LIF names sorted for
// determinism): <dir>/*.LIF, <dir>/GAMES/*.LIF, <dir>/SIMLIFE/GAMES/*.LIF.
// WINGALF is looked for in <dir>, <dir>/SIMLIFE and the .LIF's parent's
// parent (GAMES/..).  The chosen .LIF is recorded in source_path.
bool load_world(const char *path, World *out, SlString *error,
                const LoadOptions *options);

// Read + parse a standalone species/zoo file (ANL/PNT/ZAN/ZPL) via the
// data_files parser.  Exposed so callers/tests need not duplicate the
// file-reading + error-reporting boilerplate.
bool load_species_file(const char *path, SpeciesFile *out,
                       SlString *error);

// Validate + summarise a WINGALF.DAT/.NDX pair (headers and index only;
// payloads are bounds-checked, not retained or decoded).
bool load_wingalf_summary(const char *dat_path, const char *ndx_path,
                          WingalfSummary *out, SlString *error);

#endif /* SIMLIFE_WORLD_H */
