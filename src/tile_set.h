/* Species / edit tile set decode (session 10 slice A).
 *
 * Bring-your-own-data: the tile bank comes from the user's own
 * WINGALF.DAT/.NDX and species icons from the user's own
 * .ANL/.PNT/.ZAN/.ZPL/.LIF records at runtime; nothing original is
 * bundled.  This module replaces the PanelTileHook placeholder art
 * in ui_panels.c: wire tile_set_panel_hook() (signature matches
 * PanelTileHook.fn exactly) with a TileSet as ctx.
 *
 * Format summary (evidence + verified/hypothesis labels in
 * notes/session10_tiles.md):
 *  - One tile is 16x16 pixels, 4bpp packed, 128 bytes, high nibble
 *    = left pixel, rows top-down in memory (_GetTile 5:0x9138:
 *    bank + id*0x80; _DoFastBitmap 11:0x4ffe builds a 4bpp DIB).
 *  - The bank holds 1024 tiles.  _LoadInitialEditTiles 5:0xfa12
 *    copies WINGALF type-9 records 100,101,102,103 (32768 B each =
 *    256 tiles) verbatim into it on the screen-depth-10 path, which
 *    is the shipped-data path (records already hold Windows-palette
 *    nibbles; species ranges arrive blank magenta).
 *  - Palette index 13 is magenta (255,0,255 in _rgb) and is the
 *    transparent key: _gr_FastMaskedTileBuf 12:0x9f99 skips 13
 *    nibbles when compositing, while _gr_FastMaskTileNoMask
 *    11:0x5c0e (BioLab/SpeciesLab/map _DrawTile) rewrites 13 -> 15
 *    (white) and draws opaque.
 *  - Species slots own 4 consecutive tiles: animal slot s at
 *    256+4s, plant slot s at 768+4s (s = 0..31; record tile_base
 *    +28 BE is exactly that base).  _gCvtFileIcon2TileIconData
 *    7:0x1d3c fills them from the record colour icons: plants copy
 *    their 4 file icons in order; animals copy file icon 0, its
 *    horizontal flip (_FlipTheIcon 5:0x9772), file icon 1, its flip.
 *    The BioLab/icon-grid/main tile is part 2 (animal 0x102+4s,
 *    plant 0x302+4s); SpeciesLab part objects 0xd24..0xd27 show
 *    parts in order 0,2,1,3.  Empty-slot tiles are 5 (animal) and
 *    6 (plant).
 *  - File colour icons (.ANL +128, 2x128 B; .PNT +168, 4x128 B)
 *    are the same 4bpp packing but stored bottom row first:
 *    _ConvertPlanarMaskBitmap2 5:0x9666 reverses the 16 rows on
 *    load (despite the name there is no planar step for species
 *    icons) and, when MacBinary header byte +74 is 0 (all shipped
 *    files), remaps each nibble through the Mac->Windows icon
 *    table at DGROUP 0x220: [13,11,9,1,13,5,4,12,10,2,3,6,8,7,7,0].
 *    File nibble 0 (and Mac magenta 4) therefore becomes the
 *    transparent key 13.  Nonzero +74 copies nibbles verbatim.
 *    Note this table differs from _convertColorTable 14:0x0302
 *    (species colour fields +34/+36, lifemap.h) only at index 0:
 *    13 here vs 15 there.
 *  - Saving reverses it (_gCvtTileIcon2FileIconData 7:0x19d8):
 *    rows flipped back to bottom-up, nibbles remapped through the
 *    Windows->Mac table at DGROUP 0x1e0
 *    [15,3,9,10,6,5,11,13,12,2,8,1,7,0,7,12] when the runtime
 *    colour flag (_egargb+6, the byte written to header +74) is 0,
 *    verbatim otherwise.  The remap pair is lossy (duplicates), so
 *    file->tile->file is not byte-identical in general.  Mono icons
 *    (animal +64 2x32 B, plant +40 4x32 B) are regenerated from the
 *    file-order colour bytes: one bit per pixel, MSB first, set iff
 *    the file nibble is nonzero (_gCvtSpeciesColorIcon2Mono
 *    7:0x1920); the loader never reads them.
 *  - The genome picture is NOT stored in the species record body:
 *    record bytes +37..39 (proto+0x3f0..0x3f2) are picture-id
 *    offsets into WINGALF type-2 bitmaps (animal head/body/tail
 *    2000/3000/4000 ranges, plant 5000 range; _DrawGenomePicture
 *    2:0xef22, _InitSpeciesPicture 8:0x15a4).  Picture decode
 *    already exists as decode_picture() in ui_draw.h.
 *
 * C17 ownership: TileSet owns its tile bytes; init fresh/freed
 * storage, free releases and re-inits, copy deep-copies, move
 * transfers (dst initialised, src re-inited).  Borrowed tile
 * pointers are invalidated by free/move/load.  All multi-byte file
 * fields are handled by data_files.c; this module only touches
 * nibble-packed bytes, so it is endian-safe by construction.
 * Nothing here is oracle-verified. */
#ifndef SIMLIFE_TILE_SET_H
#define SIMLIFE_TILE_SET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "c_util.h"
#include "data_files.h"
#include "render.h"
#include "ui_draw.h"

#define TILE_SET_TILE_W 16
#define TILE_SET_TILE_H 16
#define TILE_SET_TILE_BYTES 128 /* 16 rows x 8 packed bytes */
#define TILE_SET_BANK_TILES 1024
#define TILE_SET_BANK_BYTES (TILE_SET_BANK_TILES * TILE_SET_TILE_BYTES)
#define TILE_SET_TRANSPARENT 13 /* magenta key */
#define TILE_SET_ANIMAL_BASE 256 /* slot s: 256 + 4s */
#define TILE_SET_PLANT_BASE 768  /* slot s: 768 + 4s */
#define TILE_SET_EMPTY_ANIMAL_TILE 5
#define TILE_SET_EMPTY_PLANT_TILE 6
#define TILE_SET_SPECIES_SLOTS 32
#define TILE_SET_PARTS_PER_SPECIES 4

/* Mac->Windows icon nibble remap, DGROUP 0x220 (load, header+74=0). */
static const uint8_t kTileIconLoadRemap[16] = {
    13, 11, 9, 1, 13, 5, 4, 12, 10, 2, 3, 6, 8, 7, 7, 0};
/* Windows->Mac icon nibble remap, DGROUP 0x1e0 (save, flag=0). */
static const uint8_t kTileIconSaveRemap[16] = {
    15, 3, 9, 10, 6, 5, 11, 13, 12, 2, 8, 1, 7, 0, 7, 12};

/* One decoded tile, top-down palette indices 0..15. */
typedef struct {
    uint8_t pixels[TILE_SET_TILE_W * TILE_SET_TILE_H];
} TileImage;
static inline void TileImage_init(TileImage *self) {
    memset(self, 0, sizeof *self);
}

typedef struct {
    SlBytes tiles; /* TILE_SET_BANK_BYTES when loaded, else empty */
    bool bank_loaded; /* WINGALF type-9 records were copied in */
} TileSet;
void TileSet_init(TileSet *self);
void TileSet_free(TileSet *self);
void TileSet_copy(TileSet *dst, const TileSet *src);
void TileSet_move(TileSet *dst, TileSet *src);
static inline bool TileSet_loaded(const TileSet *self) {
    return self && self->tiles.size == TILE_SET_BANK_BYTES;
}

/* Allocate a blank bank (every pixel transparent magenta), the
 * state of the species ranges in the shipped WINGALF records.
 * Replaces any previous contents. */
void tile_set_clear(TileSet *self);
/* Reset only the animal+plant species ranges to magenta, keeping
 * edit/dashboard tiles (species unload / new world).  No-op when
 * the bank is not allocated. */
void tile_set_clear_species(TileSet *self);

/* _LoadInitialEditTiles depth-10 path: copy WINGALF type-9 records
 * 100..103 (each exactly 32768 B) verbatim into the bank, in order.
 * False (bank left untouched, *error set when non-NULL) when a
 * record is missing or the wrong size. */
bool tile_set_load_wingalf(TileSet *self, const WingalfArchive *archive,
                           SlString *error);
/* Same from four raw record payloads (sizes must be 32768 each). */
bool tile_set_load_bank_records(TileSet *self,
                                const uint8_t *records[4],
                                const size_t sizes[4], SlString *error);

/* Tile id helpers.  part is 0..3 in bank order (animal: icon0,
 * flip(icon0), icon1, flip(icon1); plant: file icons 0..3).
 * Return -1 for an out-of-range slot/part. */
int tile_set_species_base(bool is_animal, int slot);
int tile_set_species_tile_id(bool is_animal, int slot, int part);
/* BioLab main / icon-grid tile (part 2), or the empty-slot tile
 * (5 animal / 6 plant) when present is false. */
int tile_set_species_icon_tile_id(bool is_animal, int slot, bool present);
/* SpeciesLab part-object order 0xd24..0xd27 -> bank parts 0,2,1,3.
 * part_object is 0..3; -1 when out of range. */
int tile_set_species_lab_tile_id(bool is_animal, int slot,
                                 int part_object);

/* Borrowed packed tile bytes (128 B, top-down), NULL when the bank
 * is unallocated or id is outside 0..1023. */
const uint8_t *tile_set_tile_bytes(const TileSet *self, int tile_id);
uint8_t *tile_set_tile_bytes_mut(TileSet *self, int tile_id);
/* Decode one bank tile to top-down pixels.  False when absent. */
bool tile_set_decode_tile(const TileSet *self, int tile_id,
                          TileImage *out);
/* Pixel access for the SpeciesLab icon editor.  Colour is masked
 * to 0..15.  False when tile/coords are out of range. */
bool tile_set_get_pixel(const TileSet *self, int tile_id, int x, int y,
                        uint8_t *out);
bool tile_set_set_pixel(TileSet *self, int tile_id, int x, int y,
                        uint8_t color);

/* Decode one 128 B file colour icon (bottom-up rows) to top-down
 * pixels, applying the Mac->Windows remap when color_flag == 0
 * (MacBinary header +74).  src must hold 128 bytes. */
void tile_icon_decode_file(const uint8_t src[TILE_SET_TILE_BYTES],
                           uint8_t color_flag, TileImage *out);
/* Encode top-down pixels back to a 128 B file colour icon
 * (bottom-up rows; Windows->Mac remap when color_flag == 0, the
 * runtime byte written to header +74). */
void tile_icon_encode_file(const TileImage *image, uint8_t color_flag,
                           uint8_t dst[TILE_SET_TILE_BYTES]);
/* Pack top-down pixels into 128 B bank form (no remap, no flip). */
void tile_image_pack(const TileImage *image,
                     uint8_t dst[TILE_SET_TILE_BYTES]);
/* Unpack 128 B bank form to top-down pixels. */
void tile_image_unpack(const uint8_t src[TILE_SET_TILE_BYTES],
                       TileImage *out);
/* Horizontal flip of a packed tile (_FlipTheIcon / _FlipTile).
 * dst may alias src. */
void tile_flip_packed(const uint8_t src[TILE_SET_TILE_BYTES],
                      uint8_t dst[TILE_SET_TILE_BYTES]);
/* Mono icon (32 B, MSB first, file row order) from 128 B file-order
 * colour bytes: bit set iff nibble nonzero
 * (_gCvtSpeciesColorIcon2Mono). */
void tile_icon_color_to_mono(const uint8_t color[TILE_SET_TILE_BYTES],
                             uint8_t mono[32]);
/* Reverse (_gCvtSpeciesMonoIcon2Color): set bit -> nibble 0xf,
 * clear bit -> 0, file row order preserved. */
void tile_icon_mono_to_color(const uint8_t mono[32],
                             uint8_t color[TILE_SET_TILE_BYTES]);

/* _gCvtFileIcon2TileIconData: install a species record's colour
 * icons into its 4 bank tiles.  color_icons is the record's raw
 * colour-icon block (animal 256 B, plant 512 B); color_flag is the
 * file's MacBinary header +74 byte.  Allocates a blank bank first
 * when needed.  False on bad slot/size/NULL. */
bool tile_set_load_species_icons(TileSet *self, bool is_animal, int slot,
                                 const uint8_t *color_icons,
                                 size_t color_icons_size,
                                 uint8_t color_flag);
/* Convenience wrapper over a parsed SpeciesRecord (data_files.h). */
bool tile_set_load_species_record(TileSet *self,
                                  const SpeciesRecord *record, int slot,
                                  uint8_t color_flag);
/* _gCvtTileIcon2FileIconData: encode a slot's bank tiles back to
 * file colour icons (animal reads parts 0 and 2, ignoring the
 * flipped parts 1/3; plant reads parts 0..3) and, when mono_out is
 * non-NULL, the regenerated mono icons.  Buffers must hold animal
 * 256/64 B or plant 512/128 B.  color_flag is the runtime byte
 * written to header +74 (0 = apply save remap). */
bool tile_set_encode_species_icons(const TileSet *self, bool is_animal,
                                   int slot, uint8_t color_flag,
                                   uint8_t *color_out,
                                   size_t color_out_size,
                                   uint8_t *mono_out,
                                   size_t mono_out_size);

/* _gr_CountTileColors 12:0xa007: per-colour pixel counts with the
 * transparent count zeroed, returning the most common colour.
 * Faithful to the original's signed-byte comparison (counts are
 * bytes; a count above 127 compares negative), so a tile dominated
 * by one colour can report a minority colour -- see notes.
 * Returns 0 for an absent tile (counts zeroed). */
uint8_t tile_set_common_color(const TileSet *self, int tile_id,
                              uint8_t counts_out[16]);
/* Recolour every pixel of one tile (SpeciesLab/editor utility).
 * WARNING: the original _ChangeTileColor 5:0xb1e2 is a no-op --
 * it reads only the old-colour argument and rewrites it with
 * itself (verified in disassembly; its sole caller _ModifyIcons
 * 4:0x7cf4 therefore never changes icon colours).  Do not wire
 * this into a _ModifyIcons lift if 1:1 behaviour is wanted; it
 * exists for the icon editor, where painting is real. */
bool tile_set_recolor(TileSet *self, int tile_id, uint8_t old_color,
                      uint8_t new_color);

/* Draw one tile with top-left at (x, y), clipped to fb.
 * masked=true: _gr_FastMaskedTileBuf semantics, magenta pixels are
 * skipped (compositing over map/background).  masked=false:
 * _gr_FastMaskTileNoMask semantics, magenta becomes white (15) and
 * the tile is opaque (BioLab/SpeciesLab/icon grid).  Returns pixels
 * written (0 for an absent tile). */
int tile_set_draw_tile(const TileSet *self, Framebuffer *fb, int tile_id,
                       int x, int y, bool masked);
/* PanelTileHook-compatible adapter (ui_panels.h): ctx is a
 * TileSet*, draws opaque (magenta->white) exactly like
 * _DrawTileAtObj/_DrawIconGrid.  False declines (placeholder). */
bool tile_set_panel_hook(void *ctx, int tile_id, Framebuffer *fb, int x,
                         int y);
/* Masked variant for map compositing (_MaskTile 6:0x5150). */
bool tile_set_panel_hook_masked(void *ctx, int tile_id, Framebuffer *fb,
                                int x, int y);

/* FNV-1a 64 over the whole bank (0 when unallocated); deterministic
 * identity for tests/composites, same style as Framebuffer. */
uint64_t tile_set_checksum(const TileSet *self);

#endif /* SIMLIFE_TILE_SET_H */
