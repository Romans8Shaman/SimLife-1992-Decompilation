// Bring-your-own-data parsers for SimLife species / zoo / .LIF files.
//
// Layouts reverse-engineered from FILE_MOD (segment 7) of the supplied
// SIMLIFEW.EXE; see notes/record_layouts.md for the offset tables and
// the verified-vs-hypothesis status of every field.
//
// Design: parse preserves every byte of the original file (MacBinary
// header, chunk header, raw records, padding).  Decoded fields are
// views computed from those raw bytes.  serialize() reassembles the
// preserved segments, so parse -> serialize is byte-identical for any
// file the parser accepts.  Edited worlds go through
// recompute_lif_tail() (session 6: full .LIF save writer, see
// notes/save_writer.md), which recomputes every tail/chunk/MacBinary
// length and count from the edited layers/records while preserving
// unknown bytes wherever the edit does not force a change.

#ifndef SIMLIFE_DATA_FILES_H
#define SIMLIFE_DATA_FILES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "c_util.h"

/* C17 ownership: every struct has TypeName_init/TypeName_free
 * (init fresh/freed storage; free releases owned storage and
 * re-inits).  TypeName_copy(dst,src) deep-copies and
 * TypeName_move(dst,src) transfers ownership; dst must be
 * initialised, move re-inits src.  Output params must point at
 * initialised storage and are reset before use; error may be NULL.
 * SlBytes is now SlBytes.  serialize() is now
 * SpeciesFile_serialize/LifFile_serialize(const T *self,
 * SlBytes *out); encode_*_member_record take MemberRecord *out
 * (initialised, reset) instead of returning by value. */

/* 1012-byte species proto (was array<uint8_t,1012> in vectors/
 * spans; wrapped so vector elements are assignable). */
typedef struct {
    uint8_t bytes[1012];
} Proto1012;

// ---- MacBinary wrapper (128-byte header) ---------------------------------
// Field offsets are the standard MacBinary layout, confirmed against
// _WriteMacBinaryHeader 7:0x27ca and the _ConvertByteOrder format at
// DGROUP:0x14cc.  Byte 74 is SimLife-specific in practice: loaders copy
// it to a global flag; 0 (all shipped files) means species colour
// bytes are Mac-palette values remapped on load, nonzero means
// Windows-palette values copied verbatim (see record_layouts.md).
typedef struct {
    uint8_t raw[128];
    SlString name;            // Pascal string at +1, length at +0
    char type[4];      // +65
    char creator[4];   // +69, "SMLS" for SimLife files
    uint8_t color_flag;     // +74
    uint32_t data_fork_len;     // +83, big-endian
    uint32_t resource_fork_len; // +87, big-endian
    uint32_t created;           // +91, Mac epoch, big-endian
    uint32_t modified;          // +95, Mac epoch, big-endian
} MacBinaryHeader;
void MacBinaryHeader_init(MacBinaryHeader *self);
void MacBinaryHeader_free(MacBinaryHeader *self);
void MacBinaryHeader_copy(MacBinaryHeader *dst, const MacBinaryHeader *src);

// ---- Species record -------------------------------------------------------
// Animal records are 384 bytes, plant records 680 bytes, in standalone
// files, zoos, and .LIF species areas alike.  Offsets below are
// record-relative; see notes/record_layouts.md for evidence.
typedef struct {
    bool is_animal;
    SlBytes raw;  // 384 (animal) or 680 (plant) bytes, verbatim

    // Decoded views (computed from raw at parse time).
    uint8_t gene_head[10];  // +0..9
    SlString name;                          // Pascal at +10
    uint16_t category;                // +26 BE, semantics unknown
    uint16_t tile_base;               // +28 BE, (64|192+slot)*4
    uint16_t field30;                 // +30 BE, usually 1
    uint8_t field32;                  // +32, always 1 in specimens
    uint8_t field33;                  // +33, always 127
    uint8_t color;                    // +34, palette index 0..15
    uint8_t field35;                  // +35, mode 31
    uint8_t color_pair;               // +36, two nibble colours
    uint8_t field37;                  // +37
    uint8_t field38;                  // +38
    uint8_t field39;                  // +39

    // Animal only: 24 genome gene bytes at +40..63 (genome+0x1e..0x35
    // in memory).  Empty for plants.
    SlBytes genome_genes;
    // Mono icons: animal 2x32 B at +64, plant 4x32 B at +40.  Verified
    // byte-identical to colour->mono conversion of the colour icons.
    SlBytes mono_icons;
    // Colour icons: animal 2x128 B at +128, plant 4x128 B at +168,
    // 4bpp, two pixels per byte.
    SlBytes color_icons;
} SpeciesRecord;
void SpeciesRecord_init(SpeciesRecord *self);
void SpeciesRecord_free(SpeciesRecord *self);
void SpeciesRecord_copy(SpeciesRecord *dst, const SpeciesRecord *src);
void SpeciesRecord_move(SpeciesRecord *dst, SpeciesRecord *src);

/* Named vector types (fields keep their original names; named so
 * helper functions can take them -- anonymous structs would be
 * distinct incompatible types in C). */
typedef struct { SpeciesRecord *data; size_t size, cap; } SpeciesRecordVec;
typedef struct { Proto1012 *data; size_t size, cap; } Proto1012Vec;

// ---- Species / zoo file ---------------------------------------------------
// Data fork = 22-byte chunk header + count * record.  Chunk tags:
// SPAL (animal), SPPL (plant), SLAS (animal zoo), SLPS (plant zoo).
typedef struct {
    MacBinaryHeader header;
    char chunk_tag[4];
    uint32_t chunk_inner_len;  // chunk+4 BE = count*record size
    uint32_t chunk_field8;     // chunk+8 BE, unknown; 0 in zoos
    uint32_t chunk_timestamp;  // chunk+12 BE, Mac epoch
    uint16_t chunk_version;    // chunk+16 BE, loader requires <=1
    bool is_animal;             // chunk+18 BE bit0
    uint16_t count;            // chunk+20 BE
    SpeciesRecordVec records;
    SlBytes chunk_raw;   // 22 bytes verbatim
    SlBytes tail_raw;    // everything after the records (padding etc.)

} SpeciesFile;
void SpeciesFile_init(SpeciesFile *self);
void SpeciesFile_free(SpeciesFile *self);
void SpeciesFile_copy(SpeciesFile *dst, const SpeciesFile *src);
void SpeciesFile_move(SpeciesFile *dst, SpeciesFile *src);
void SpeciesFile_serialize(const SpeciesFile *self, SlBytes *out);

// Returns false and sets *error (if non-NULL) on any structural
// mismatch; on success *out is fully populated.
bool parse_species_file(const SlBytes *data, SpeciesFile *out,
                        SlString *error);

// ---- .LIF world file ------------------------------------------------------
// Data fork = 20-byte chunk (tag SLZO) + 1702-byte BioGameRec +
// 5 planar map layers (rows*cols bytes each) + plant species records +
// animal species records + plant member records + animal member
// records, ending exactly at the data-fork end.
typedef struct {
    uint16_t species_index;  // +0 BE
    uint8_t flags;           // +2: bit0 pollen, bit1 fathers
    SlBytes raw;                        // whole record verbatim
    // Spans inside raw, as (offset, length); length 0 when absent.
    size_t pollen_offset;    // 10 bytes when flags bit0
    size_t fathers_offset;   // 34 bytes, animal flags bit1
} MemberRecord;
void MemberRecord_init(MemberRecord *self);
void MemberRecord_free(MemberRecord *self);
void MemberRecord_copy(MemberRecord *dst, const MemberRecord *src);
void MemberRecord_move(MemberRecord *dst, MemberRecord *src);

typedef struct { MemberRecord *data; size_t size, cap; } MemberRecordVec;

typedef struct {
    MacBinaryHeader header;
    char chunk_tag[4];    // "SLZO"
    uint32_t chunk_inner_len;  // chunk+4 BE = data fork - 20
    uint32_t chunk_field8;     // chunk+8 BE, 0 in specimens
    uint32_t chunk_timestamp;  // chunk+12 BE
    uint16_t chunk_version;    // chunk+16 BE, loader requires <=1
    SlBytes chunk_raw;                    // 20 bytes verbatim

    SlBytes bio_raw;  // 1702-byte BioGameRec verbatim (big-endian fields)
    // Decoded BioGameRec tail fields (offsets are Bio-relative).
    uint32_t rng_seed;          // +0x000 BE
    SlString world_name;              // Pascal at +0x544
    uint8_t flags;              // file byte +0x584 (see notes)
    uint32_t layer_bytes;       // +0x586 BE = 5*rows*cols
    uint16_t rows;              // +0x58a BE
    uint16_t cols;              // +0x58c BE
    uint16_t plant_species;     // +0x58e BE
    uint16_t animal_species;    // +0x590 BE
    int32_t plant_members;      // +0x592 BE
    int32_t animal_members;     // +0x596 BE
    int32_t plant_member_bytes;   // +0x59a BE
    int32_t animal_member_bytes;  // +0x59e BE
    int32_t plant_members_per_species[32];
    int32_t animal_members_per_species[32];

    // Five planar layers in loader order: _cellLo, _cellHi1,
    // _gPlantCell, _gAnimalCell, _gTrailCell.
    SlBytes layers[5];

    SpeciesRecordVec plant_records;
    SpeciesRecordVec animal_records;
    MemberRecordVec plant_member_records;
    MemberRecordVec animal_member_records;
    SlBytes tail_raw;  // padding after the data fork

} LifFile;
void LifFile_init(LifFile *self);
void LifFile_free(LifFile *self);
void LifFile_copy(LifFile *dst, const LifFile *src);
void LifFile_move(LifFile *dst, LifFile *src);
void LifFile_serialize(const LifFile *self, SlBytes *out);

bool parse_lif_file(const SlBytes *data, LifFile *out, SlString *error);

// ---- Edited-world .LIF save (session 6, notes/save_writer.md) --------
// Recompute every derived field of a (possibly edited) LifFile from
// its layers / species records / member records, in place:
//   BioGameRec tail: flags (bit0/1 life present, bits2..6 layers
//   present), layer_bytes, rows/cols, species counts, member counts
//   and byte totals, per-species member counts (from each member
//   record's species_index -- for plants the original counts from
//   the plantCell byte instead, so callers rebuilding plant members
//   must keep species_index == plantCell & 0x1f), tail tag "SLZO".
//   Chunk: tag SLZO, inner length, field8, version, field18.
//   MacBinary: data-fork length (+83), zero padding to a 128-byte
//   boundary (tail_raw; only when there is no resource fork).
// The BioGameRec body (0x000..0x542) is NOT touched here; encode it
// with encode_bio_game_rec() (game_state_io.h) first or use
// save_lif_file() there, which does both.
//
// Default (preserve) mode is byte-identical for an unedited shipped
// file: chunk timestamp/field8, MacBinary header bytes (incl. the
// 81 81 + CRC tail), world-name field and has-name word are kept.
// original_windows mode instead reproduces _gSaveGameFile
// (7:0x6a56) exactly as far as the container goes: zeroed MacBinary
// header (name/type/creator/length/dates/colour flag only, no
// padding, no CRC), chunk field8=0/version=1/field18=0, chunk inner
// length == data-fork length (the Windows saver adds the 20-byte
// chunk to its own length field -- verified in disassembly; the
// loader ignores the field, and shipped Mac-written files hold
// fork-20), has-name word = 1, world name from options.world_name.
typedef struct {
    bool original_windows;
    // Reproduce the original Windows pollen-only animal save
    // defect (session 9: threaded through World_save_lif /
    // save_edited_world; OR-ed with the view flag there).
    bool emulate_windows_pollen_bug;
    // World name (BioGameRec Pascal at +0x544, capped at 63 chars;
    // the original copies strlen unbounded).  Unset: preserve the
    // existing name field (preserve mode) / empty (original mode).
    struct { bool has; SlString value; } world_name;
    // MacBinary name (+1 Pascal, capped 63).  Unset: world_name
    // if set (session 22: original loader prefers Mac name;
    // rename must sync both), else preserve (preserve mode).
    struct { bool has; SlString value; } mac_name;
    // Mac-epoch timestamp for chunk +12 and MacBinary dates.
    // Unset: preserve chunk timestamp and header dates (preserve
    // mode); 0 in original mode.  Callers wanting "now" pass
    // unix_time + 2082844800 (Mac epoch offset).
    struct { bool has; uint32_t value; } timestamp;
    // MacBinary colour flag (+74).  Unset: preserve header byte
    // (preserve mode) / base header flag (original mode;
    // session 22: records are remapped with the base flag, so
    // the header must carry it or colours shift in original).
    struct { bool has; uint8_t value; } color_flag;
} LifSaveOptions;
void LifSaveOptions_init(LifSaveOptions *self);
void LifSaveOptions_free(LifSaveOptions *self);
void LifSaveOptions_copy(LifSaveOptions *dst, const LifSaveOptions *src);

// Validates structure (record sizes, member flag/size agreement,
// layer sizes empty-or-rows*cols, species counts <= 32, member
// species_index < 32) and recomputes as above.  On failure returns
// false, sets *error, and leaves *f in an unspecified but valid
// state (work on a copy if that matters).
bool recompute_lif_tail(LifFile *f, const LifSaveOptions *options,
                        SlString *error);

// Recompute the decoded views of a species/member record from its
// raw bytes after editing raw directly.  False on wrong raw size.
bool refresh_species_record(SpeciesRecord *r);
bool refresh_member_record(MemberRecord *m, bool is_animal);

// _gSaveOnePlant (7:0x63aa): build a plant member record from the
// 38-byte in-memory member and optional 10-byte pollen.  species is
// plantCell[cell] & 0x1f in the original; x = cell % cols,
// y = cell / cols (cols a power of two there).  Byte +3 is zeroed.
void encode_plant_member_record(uint16_t species_index,
                                uint16_t x, uint16_t y,
                                const uint8_t *member38,
                                const uint8_t *pollen_or_null,
                                MemberRecord *out);

// _gSaveOneAnimal (7:0x651a): build an animal member record from
// the 38-byte member, 58-byte inner genome, optional 34-byte
// fathers-stuff and optional 10-byte pollen, in that file order.
// With emulate_windows_pollen_bug, a pollen-only animal reproduces
// the original defect (verified in disassembly): pollen is copied
// at buffer offset 122 but only 98 bytes are written, so the file
// carries 10 zero bytes where the loader reads pollen.  Default
// writes the pollen correctly at offset 88.
void encode_animal_member_record(
    uint16_t species_index, const uint8_t *member38,
    const uint8_t *inner58, const uint8_t *fathers_or_null,
    const uint8_t *pollen_or_null, bool emulate_windows_pollen_bug,
    MemberRecord *out);

// _gCopySpecies2SpeciesFileRec (7:0x1e24) field update: rewrite a
// species record's non-icon fields from the 1012-byte proto (name
// capped at 15 chars; the original copies unbounded), preserving
// the existing mono/colour icon bytes.  The original regenerates
// icons from the tile set (_gCvtTileIcon2FileIconData, unlifted),
// so an edited proto whose tiles changed will not match it here.
// animal_genome58 supplies the 24 genome gene bytes for animals
// (proto+0x28 far pointer in the original); ignored for plants,
// required (non-NULL) for animals.  color_flag is the MacBinary
// +74 byte: 0 applies the lossy save palette remap to the colour
// bytes, nonzero copies them verbatim, exactly as the original.
bool update_species_record_from_proto(SpeciesRecord *r,
                                      const uint8_t *proto1012,
                                      const uint8_t *animal_genome58,
                                      uint8_t color_flag);

#endif /* SIMLIFE_DATA_FILES_H */
