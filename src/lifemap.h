#ifndef SIMLIFE_LIFEMAP_H
#define SIMLIFE_LIFEMAP_H

// LIFEMAP_MOD (segment 6) pure helpers, session 3 slice C.
// Survey: notes/lifemap_census_survey.md.  The module is mostly
// Win16 drawing/menu code; only the call-free helpers are lifted.



// Edit-window geometry.  _editWidth 14:0xaa96, _editHeight
// 14:0xb334; the edit origin words live in DGROUP at 0x790/0x792
// (no SYM name; hypothesis: edit window left/top in cells).
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "c_util.h"

typedef struct LifemapState {
    int16_t edit_width;    // 14:0xaa96 _editWidth
    int16_t edit_height;   // 14:0xb334 _editHeight
    int16_t edit_origin_x; // DGROUP:0x790 (unnamed)
    int16_t edit_origin_y; // DGROUP:0x792 (unnamed)
    int16_t wet_nabe;      // 14:0xd2b2 _gWetNabe
    int16_t map_needs_redraw;  // 14:0xacfe
} LifemapState;
static inline void LifemapState_init(LifemapState *self) {
    memset(self, 0, sizeof *self);
}

// _GetEditBoxCenter 6:0x497e: axis != 0 -> origin_x + width/2,
// else origin_y + height/2 (division truncates toward zero).
int16_t get_edit_box_center(const LifemapState *s,
                                 int16_t axis);

// _FrameArrayDirty 6:0x549e: mark one edit-frame cell dirty.
// Coordinates are world cells; the edit origin is subtracted and
// out-of-frame points are ignored.  Inside: dirty[y*width+x] = 1
// (16-bit index arithmetic) and _gMapNeedsRedraw = 1.  The dirty
// array is the locked DGROUP:0x79e handle in the original; the
// caller supplies the locked buffer.  This is the hook target for
// SIMTWO _FlowerPlant/_DontFlowerPlant (their raw frame words are
// x,y as int32 pairs -- verified against this signature).
void frame_array_dirty(LifemapState *s, uint8_t* dirty,
                       size_t dirty_size, int32_t x,
                       int32_t y);

// _CountWaterNeighbors 6:0x5366: sets _gWetNabe to a bitmask of
// water neighbours (cellLo bit 0x40): north (cell-cols, row !)
//, south (row < rows_m1), east (col < cols_m1),
// west (col !) = 1.  North assigns, the rest add (equivalent
// for distinct bits).  Out-of-span reads are 0 (original trusts
// the heap allocation).
void count_water_neighbors(LifemapState *s, const uint8_t* cell_lo,
                           size_t size, int32_t cell,
                           int32_t row, int32_t col,
                           int32_t cols, int32_t rows_m1,
                           int32_t cols_m1);

// ---------------------------------------------------------------------
// Map rendering lift (session 5 slice C): _GetMapCellValues 6:0x1a96
// (1,480 B), _GetMapColors 6:0x17b6 (736 B), _DrawMapCellx1/x2/x4/x8
// 6:0x06ee/0x0cde/0x0e9e/0x1170, _DrawTheMap 6:0x2594 (3,712 B),
// _InitializeDitherMaps 1:0x06ba, _ConvColor 11:0x6ca4.
// Full evidence and caveats: notes/map_rendering.md.
//
// The map is a 512x256 4bpp offscreen bitmap in the original.  Each
// world cell resolves to a colour PAIR (c1, c2) of palette indices
// 0..15 (only the low nibble of each _gMapCellColors1/2 byte is used
// by _DrawMapCellx2/x4/x8) drawn as a checkerboard dither inside the
// cell's zoom square.  Zoom is fixed by _gWorldSize: 0 -> x8
// (64 cols), 1 -> x4 (128 cols), other -> x2 (256 cols), 0x10 -> x1
// (512 cols, single pixel, c1/c2 chosen by (col+row) parity).
// ---------------------------------------------------------------------

// Map-layer toggles and seasonal factors read by _GetMapCellValues /
// _GetMapColors.  Values are the original int16 globals; the SIMINIT
// defaults are hill/h2o/rock/poison/mutagen/bio/food = -1 (on) and
// temp/moist/soil/krill/trail = 0 (off).  Note the original uses the
// low byte of hill/h2o as a bit mask and bitwise-ANDs the artifact
// toggles, so -1 and 1 both mean "on" but are not identical for
// alt/wet (mask 0xff vs 0x01).
typedef struct MapModes {
    int16_t hill_on;     // _gMapHillOn 14:0xd306
    int16_t h2o_on;      // _gMapH20On 14:0xaf88
    int16_t rock_on;     // _gMapRockOn 14:0xdc9c (walls)
    int16_t poison_on;   // _gMapPoisonOn 14:0xb35a (toxins)
    int16_t mutagen_on;  // _gMapMutagenOn 14:0xd32e
    int16_t bio_on;      // _gMapBioOn 14:0xaaba
    int16_t food_on;     // _gMapFoodOn 14:0xd7f4
    int16_t temp_on;      // _gMapTempOn 14:0xd76c
    int16_t moist_on;     // _gMapMoistOn 14:0xb984
    int16_t soil_on;      // _gMapSoilOn 14:0xde5e
    int16_t krill_on;     // _gMapKrillOn 14:0xb4a2
    int16_t trail_on;     // _gMapTrailOn 14:0xb61c
    int16_t fire_in_progress;    // _gFireInProgress 14:0xb938
    int16_t plague_in_progress;  // _gPlagueInProgress 14:0xb964
    int16_t year_rain_factor;    // _gYearRainFactor 14:0xdc6a
    int16_t year_temp_factor;    // _gYearTempFactor 14:0xa942
    int16_t cols_exp;            // _gColsExp 14:0xb35c (log2 cols)
} MapModes;
static inline void MapModes_init(MapModes *self) {
    memset(self, 0, sizeof *self);
    self->hill_on = -1;
    self->h2o_on = -1;
    self->rock_on = -1;
    self->poison_on = -1;
    self->mutagen_on = -1;
    self->bio_on = -1;
    self->food_on = -1;
    self->cols_exp = 6;
}

// Per-species map colours: proto+0x3e9 active flag, proto+0x3ea
// single colour (file record +34, used by _DrawMapCellx1 only),
// proto+0x3eb nibble colour pair (file record +36, used by
// _GetMapColors; only its low nibble reaches the bitmap at x2/x4/x8).
typedef struct SpeciesMapColor {
    bool active;
    uint8_t color_single;
    uint8_t color_pair;
} SpeciesMapColor;
static inline void SpeciesMapColor_init(SpeciesMapColor *self) {
    memset(self, 0, sizeof *self);
}

// _convertColorTable 14:0x0302: Mac-palette index -> Windows-palette
// index.  Applied by the species loader to record +34 and to each
// nibble of +36 when MacBinary header byte +74 is 0 (the shipped
// files; notes/record_layouts.md), and by _ConvColor when the screen
// depth byte (DGROUP:0x75d4) is 10.
static const uint8_t kConvertColorTable[16] = {
    15, 11, 9, 1, 13, 5, 4, 12, 10, 2, 3, 6, 8, 7, 7, 0};

// _ConvColor 11:0x6ca4: if depth == 10, remap the low nibble through
// kConvertColorTable (high nibble preserved); else identity.
uint16_t conv_color(uint16_t color, uint8_t screen_depth);

// Build a SpeciesMapColor from file-record colour bytes, applying the
// Mac->Windows remap when `mac_palette` (header+74 == 0).
SpeciesMapColor species_map_color(bool active, uint8_t record_color,
                                  uint8_t record_color_pair,
                                  bool mac_palette);

// Borrowed views of the five cell layers plus species colours.
// `pres` is _gPresPtr (altitude/artifact/plague byte); it is not
// persisted in .LIF files -- for a freshly loaded world the caller
// passes the cellHi1 layer as a hypothesis (notes/map_rendering.md).
// Null/short layers read as 0 (the original trusts its allocations).
typedef struct MapLayersView {
    const uint8_t* cell_lo;
    size_t cell_lo_size;
    const uint8_t* pres;
    size_t pres_size;
    const uint8_t* plant_cell;
    size_t plant_cell_size;
    const uint8_t* animal_cell;
    size_t animal_cell_size;
    const uint8_t* trail_cell;
    size_t trail_cell_size;
    /* Sweep 2: _DrawTheMap plague pre-pass (6:0x25ea) sets
     * pres bit 0x80 where the animal at the cell has
     * member[8] & 2.  The port does not mutate pres; the
     * caller supplies that member state here (1 = plagued
     * animal at cell, NULL = pres bit only). */
    const uint8_t* plague_cells;
    size_t plague_cells_size;
    SpeciesMapColor animal_species[32];
    SpeciesMapColor plant_species[32];
} MapLayersView;
static inline void MapLayersView_init(MapLayersView *self) {
    memset(self, 0, sizeof *self);
    for (int i = 0; i < 32; i++) {
        SpeciesMapColor_init(&self->animal_species[i]);
        SpeciesMapColor_init(&self->plant_species[i]);
    }
}

// Output globals of _GetMapCellValues for one cell.
typedef struct MapCellValues {
    int16_t alt;    // _gAlt: (pres & hill_mask) & 0x78
    int16_t wet;    // _gWet: (cellLo & h2o_mask) & 0x40
    int16_t moist;  // _gMoist 0..0x38 (2x2 quadrant, see .cpp)
    int16_t temp;   // _gTemp 0..0x38
    int16_t soil;   // _gSoilDepth 0..0x38
    int16_t krill;  // _gKrill 0..0x38
    bool art_fire;
    bool art_bones;
    bool art_walls;
    bool art_toxins;
    bool art_mutagens;
    bool art_food;
    bool art_house;
    bool plague_here;
    bool orgot_here;  // animal present + active species + bio on
    bool plant_here;
    bool trail_here;
} MapCellValues;
static inline void MapCellValues_init(MapCellValues *self) {
    memset(self, 0, sizeof *self);
}

// _GetMapCellValues(cell): `cell` is the flat index, (row, col) the
// _gMapRow/_gMapCol globals the _DrawMapCellx* caller set first.
// Moist/temp/soil/krill come from bits 0x38 of the four cellLo bytes
// of the 2x2 block containing the cell (even/odd row/col quadrants),
// moist/temp offset by the seasonal factors and clamped to 0..0x38.
MapCellValues get_map_cell_values(const MapLayersView *layers,
                                  const MapModes *modes,
                                  int32_t cell, int32_t row,
                                  int32_t col);

typedef struct MapCellColors {
    uint8_t colors1;  // _gMapCellColors1 raw byte
    uint8_t colors2;  // _gMapCellColors2 raw byte
} MapCellColors;
static inline void MapCellColors_init(MapCellColors *self) {
    memset(self, 0, sizeof *self);
}

// _GetMapColors(cell): priority fire > bones > plague > animal >
// trail > plant > walls > toxins > mutagens > food > house > wet >
// altitude dither > temp > moist > soil > krill > 0x66 land.
// At zoom 1 the original inlines a variant using species
// color_single instead of color_pair (and switch tables for the
// gradient modes whose pairs match these tables' low nibbles in the
// cases checked); pass zoom==1 to select the species-single form.
MapCellColors get_map_colors(const MapLayersView *layers,
                             const MapCellValues *values,
                             const MapModes *modes, int32_t cell,
                             int zoom);

// _gWorldSize -> cell zoom in pixels (1, 2, 4 or 8) and the column
// count each zoom implies for the 512-pixel-wide map bitmap.
int map_zoom_for_world_size(int16_t world_size);
int map_cols_for_zoom(int zoom);

// Draw one cell's checkerboard into an 8-bit indexed pixel buffer
// (row-major, `stride` pixels per row, origin top-left).  c1/c2 are
// the raw _gMapCellColors bytes; only their low nibbles are used.
// Zoom 1 writes the single parity-selected colour; zoom 2/4/8 write
// the dither with the cell's top-left pixel = c2 (derived from the
// bottom-up 4bpp bitmap writes; notes/map_rendering.md).  Clipped.
void draw_map_cell(uint8_t* pixels, int width, int height,
                   int stride, int col, int row, int zoom,
                   uint8_t colors1, uint8_t colors2);

// _DrawTheMap equivalent over a cols x rows world: resolves every
// cell through get_map_cell_values/get_map_colors and draws it at
// `zoom`.  Returns cells drawn.  If `dirty_cell_lo` is non-null it
// must point at a writable copy of the cellLo layer: only cells with
// bit 0x04 set are redrawn and the bit is cleared, exactly as
// _DrawTheMap does (its 4-chunk _SZ_ServiceSong interleaving is
// not reproduced; the plague pre-pass is supplied via
// MapLayersView.plague_cells, sweep 2).
int draw_the_map(const MapLayersView *layers, const MapModes *modes,
                 int cols, int rows, int zoom, uint8_t* pixels,
                 int width, int height, int stride,
                 uint8_t* dirty_cell_lo);

/* Session 33 readable map style (port addition, Steam-standard
 * graphical quality; Maintainer: "the world map is visual
 * gibberish").  The classic _GetMapColors rendering is faithful
 * but piles every default-on layer (hill/water/walls/toxins/
 * mutagens/bio/food, _InitMapLayerSels) into one saturated
 * 16-colour checkerboard dither with no legend, so a new player
 * cannot tell land from life.  The readable style keeps the
 * same layer toggles and priority information but draws
 * terrain first (muted land/water/wall bases, palette indices
 * 32..41 in render.c) with life as inset markers: plants fill
 * the cell centre, animals are a dark-outlined centre block in
 * their species colour, food/toxins/mutagens are small dots.
 * Species colours are the desaturated variants at 48..63.
 * Presentation only: no simulation state is read differently
 * or written, and the classic style remains available
 * (settings map_style=classic, --map-style classic, Ctrl+M). */
enum {
    kReadableLand = 32, kReadableLandDry = 33, kReadableHill = 34,
    kReadableRock = 35, kReadablePeak = 36, kReadableWater = 37,
    kReadableWaterDeep = 38, kReadableWaterShallow = 39,
    kReadableWall = 40, kReadableHouse = 41, kReadableFood = 42,
    kReadableToxin = 43, kReadableMutagen = 44, kReadableBones = 45,
    kReadableFire = 46, kReadablePlague = 47,
    kReadableSpeciesBase = 48 /* + classic index 0..15 */
};
int draw_the_map_readable(const MapLayersView *layers,
                          const MapModes *modes, int cols, int rows,
                          int zoom, uint8_t* pixels, int width,
                          int height, int stride);

#endif /* SIMLIFE_LIFEMAP_H */
