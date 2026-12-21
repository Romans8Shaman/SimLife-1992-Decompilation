/* BioLab genome editing + species icon bodies (session 11
 * slice B).  See notes/session11_biolab.md for evidence.
 *
 * Records are raw byte buffers at original offsets, as elsewhere
 * in the port: a species proto is 1012 bytes, its genome record
 * is proto+0x28 (0x26 bytes), the animal inner is 58 bytes.
 * Pollen genes are 10 bytes, animal genes-only structs 34 bytes.
 *
 * Lifted bodies:
 *  - _MutatePlantGenome 3:0x0040 (373 B) / _MutateAnimalGenome
 *    2:0xc888 (2,440 B): already lifted in engine_loops.c; the
 *    wrappers here build the EngineLoopState fields they read
 *    from GenomeParams so daily/BioLab callers need no engine
 *    state.  RNG order is the engine lift's.
 *  - _CombinePlantGenomes 3:0x02c8 (77 B) dispatching
 *    _DoPlantDefaultGA 3:0x0316 (636 B) / _DoPlantRealGA
 *    3:0x059a (359 B).  Args (a, b, species, dst); the default
 *    GA threshold is species[0x3ec]>>1 (in randomize, species
 *    is the new proto).  Neither GA mutates; callers mutate
 *    both pollen structs first.
 *  - _CombineParentsGenomes 2:0xbbce (111 B) dispatching
 *    _DoAnimalDefaultGA 2:0xbc3e (1,816 B) / _DoAnimalRealGA
 *    2:0xc376 (1,029 B), then scenario-5 _TouchUpMutantGenes
 *    and _CheckAnimalMutation.  Args (mother, child, species);
 *    fathers is the mother's fathers-stuff genes-only struct
 *    (already mutated by the caller), or NULL.  Both GAs copy
 *    and mutate the mother genes internally (radiation
 *    mother[9]).  BUG-PRESERVED: default GA with no fathers
 *    copies+mutates a second time, copies to the child, and
 *    runs touch-up/check inside the GA and again in the
 *    dispatcher, exactly as the original.  Real GA with no
 *    fathers dereferences the null fathers pointer in the
 *    original; the port treats missing fathers as mother genes
 *    (documented deviation, no RNG change).
 *  - Genome picture getters _GetAnimalGenomeFromHeadPict
 *    2:0xf45c (508 B), ...BodyPict 2:0xf662 (194 B),
 *    ...TailPict 2:0xf728 (236 B), _GetPlantGenomeFromShootPict
 *    2:0xf818 (119 B), ...StemPict 2:0xf892 (347 B),
 *    ...RootPict 2:0xf9f2 (212 B).  Picture choice bytes are
 *    proto+0x3f0..0x3f2 (animal head/body/tail, plant
 *    shoot/stem/root).  Tail/stem/root draw QRandom.
 *  - _GetIconCommonColor 5:0x080e (70 B), _FlipTheIcon
 *    5:0x9772 (229 B), _FlipIconGlobal 5:0x0550 (48 B),
 *    _ChangeTileColor 5:0xb1e2 (86 B), _ModifyIcons 4:0x7cf4
 *    (170 B), _ChooseUniqueNewSpeciesIcon 4:0x8f24 (172 B),
 *    and the randomize icon-library install (animal source
 *    tiles 384+2*id, plant 896+4*id).
 *
 * _ChangeTileColor BUG-PRESERVED: the original reads only its
 * old-colour argument and rewrites matching nibbles with that
 * same colour; the new colour is never read, so autospeciate
 * icon recolouring is a no-op and _ModifyIcons leaves the
 * common-colour bytes unchanged.  genome_change_tile_color()
 * is faithful; genome_change_tile_color_fixed() and the
 * fix_recolour flag on genome_modify_icons() are the opt-in
 * intended semantics (same pattern as tile_set_recolor).
 *
 * Tile bank here is the raw 1024-tile bank (128 B/tile) so the
 * core library needs no tile_set (win16_shim) dependency;
 * callers pass TileSet.tiles.data / tile count.  Magenta
 * (13) is the transparent key and is excluded from the common
 * colour count, with the original signed-byte argmax.
 * Nothing here is oracle-verified. */
#ifndef SIMLIFE_GENOME_H
#define SIMLIFE_GENOME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "rng.h"
#include "sim_state.h"

/* Globals the genome bodies read, grouped so BioLab/daily
 * callers do not need EngineLoopState/DisasterState. */
typedef struct GenomeParams {
    int16_t mutation_exp;        /* _gMutationExp 14:0xa92c */
    int16_t replicate_sloppy;    /* 14:0xb958 */
    int16_t replicate_error_offset; /* 14:0xb316 */
    int16_t use_alternate_ga;    /* _gUseAlternateGA 14:0xb482 */
    int16_t num_cross_overs;     /* byte 14:0xd764 */
    int16_t num_animal_species;  /* 14:0xba9a */
    int16_t num_plant_species;   /* 14:0xbaaa */
    int16_t selected_scenario;   /* 14:0xba9c */
    int16_t create_immortal;     /* touch-up gates */
    int16_t create_filter;
    int16_t create_carnivore;
    uint8_t meat_gene_order[32]; /* 14:0xdc24 */
    uint8_t leaf_gene_order[9];  /* 14:0xd330 */
} GenomeParams;
static inline void GenomeParams_init(GenomeParams *self) {
    memset(self, 0, sizeof *self);
}
void genome_params_from_sim_state(GenomeParams *out,
                                  const SimState *state);

/* History callback for _CheckAnimalMutation events (species
 * index, kind 0 animal, event code).  NULL = record nothing
 * (the species seen-bits still update). */
typedef struct {
    void (*fn)(void *ctx, uint8_t species, int16_t kind,
               int16_t code);
    void *ctx;
} GenomeHistoryFn;

/* Mutate a 10-byte pollen struct / 34-byte genes-only struct
 * in place.  No-op when genes[4]==0, mutation_exp==-1, or the
 * effective radiation is 0, as in the original. */
void genome_mutate_plant(const GenomeParams *params,
                         uint8_t genes[10], uint8_t radiation,
                         SimRng *rng);
void genome_mutate_animal(const GenomeParams *params,
                          uint8_t genes[34], uint8_t radiation,
                          SimRng *rng);

/* _CombinePlantGenomes: dst pollen from a/b; species supplies
 * the default-GA threshold byte proto+0x3ec (may be NULL,
 * threshold 0).  dst[9] is never written by either GA. */
void genome_combine_plant(const GenomeParams *params,
                          const uint8_t a[10], const uint8_t b[10],
                          const uint8_t *species, uint8_t dst[10],
                          SimRng *rng);

/* _CombineParentsGenomes: child record+inner from mother
 * record+inner and fathers genes-only struct (NULL allowed,
 * see header).  species is the child species proto (threshold
 * +0x3ec, seen-bits +0x3ee/+0x3ef, index +1000). */
void genome_combine_animal(const GenomeParams *params,
                           const uint8_t *mother,
                           const uint8_t *mother_inner,
                           const uint8_t *fathers,
                           uint8_t *child, uint8_t *child_inner,
                           uint8_t *species,
                           const GenomeHistoryFn *history,
                           SimRng *rng);

/* Genome picture getters.  proto is the species proto; inner
 * is its animal inner (NULL for plants / when absent, in
 * which case animal getters that need it only apply the
 * proto-byte parts). */
void genome_from_head_pict(uint8_t *proto, uint8_t *inner);
void genome_from_body_pict(uint8_t *proto);
void genome_from_tail_pict(uint8_t *proto, uint8_t *inner,
                           SimRng *rng);
void genome_from_shoot_pict(uint8_t *proto);
void genome_from_stem_pict(uint8_t *proto, SimRng *rng);
void genome_from_root_pict(uint8_t *proto, SimRng *rng);

/* BioLab picture edit: set proto+0x3f0+part (part 0..2) to
 * value, run the matching getter, then
 * _MakeSpeciesConsistent.  Returns false on bad part/proto. */
bool genome_apply_picture(uint8_t *proto, uint8_t *inner,
                          bool is_animal, int part, uint8_t value,
                          SimRng *rng);

/* SpeciesLab threshold gauges (proto+0x31 radiation,
 * +0x3ed speciation distance, +0x3ec GA threshold): the
 * _InitSpeciesLab/_CloseSpeciesLab save/restore bytes. */
typedef struct GenomeThresholds {
    uint8_t radiation;
    uint8_t speciation;
    uint8_t ga;
} GenomeThresholds;
GenomeThresholds genome_thresholds_get(const uint8_t *proto);
void genome_thresholds_set(uint8_t *proto,
                           GenomeThresholds thresholds);

/* ---- Species icons on a raw tile bank ---------------------- */
#define GENOME_TILE_BYTES 128
#define GENOME_TILE_TRANSPARENT 13 /* magenta key */

/* Tile id of the common-colour source tile: animal part 0,
 * plant part 2 (see header).  -1 on bad index. */
int genome_icon_common_tile_id(bool is_animal, int index);
/* _gr_CountTileColors common colour of one packed tile:
 * magenta count zeroed, signed-byte argmax (count >127
 * compares negative, preserved).  counts_out may be NULL. */
uint8_t genome_tile_common_color(const uint8_t *tile,
                                 uint8_t counts_out[16]);
/* _GetIconCommonColor over a bank; 0 when the tile is absent
 * (original dereferences the bank unconditionally). */
uint8_t genome_icon_common_color(const uint8_t *bank,
                                 int bank_tiles, bool is_animal,
                                 int index);
/* Store common colour into proto+0x3ea/0x3eb
 * (second byte = colour<<4 ^ colour&0xf).  Returns colour. */
uint8_t genome_store_icon_common_color(const uint8_t *bank,
                                       int bank_tiles,
                                       bool is_animal, int index,
                                       uint8_t *proto);

/* _FlipTheIcon: horizontal flip in place. */
void genome_flip_tile(uint8_t tile[GENOME_TILE_BYTES]);
/* _FlipIconGlobal(part, base): tile base+part+1 becomes the
 * flip of tile base+part.  False when out of bank. */
bool genome_flip_icon_global(uint8_t *bank, int bank_tiles,
                             int base_tile, int part);

/* _ChangeTileColor faithful (BUG-PRESERVED no-op recolour:
 * old-colour nibbles are rewritten with old colour; new
 * colour is ignored) and the opt-in fixed form. */
void genome_change_tile_color(uint8_t tile[GENOME_TILE_BYTES],
                              uint8_t old_color,
                              uint8_t new_color);
void genome_change_tile_color_fixed(uint8_t tile[GENOME_TILE_BYTES],
                                    uint8_t old_color,
                                    uint8_t new_color);

/* _ModifyIcons: pick a colour 1..15 != common (QRandom & 0xf
 * loop), recolour the species' 4 tiles (faithful no-op unless
 * fix_recolour), recompute and store common-colour bytes.
 * Without a bank the common colour is read from proto+0x3ea
 * and, faithful mode, left unchanged.  Returns picked colour
 * (0 when proto is NULL). */
uint8_t genome_modify_icons(uint8_t *bank, int bank_tiles,
                            bool is_animal, uint8_t *proto,
                            bool fix_recolour, SimRng *rng);

/* _ChooseUniqueNewSpeciesIcon: QRandom & 0x3f (animal) /
 * 0x1f (plant), unique against protos[0..limit) icon bytes
 * proto+0x3f3, 32 tries then one unchecked draw.  This is
 * the same draw sequence randomize_species uses inline. */
uint8_t genome_choose_unique_icon(bool is_animal,
                                  uint8_t *const *protos,
                                  int limit, SimRng *rng);

/* Randomize icon install: copy the library icon proto+0x3f3
 * into the species slot tiles (animal parts 0,2 + flips;
 * plant parts 0..3), then store common-colour bytes.
 * False when the bank cannot hold source or destination. */
bool genome_install_library_icon(uint8_t *bank, int bank_tiles,
                                 bool is_animal, int index,
                                 uint8_t *proto);

#endif /* SIMLIFE_GENOME_H */
