/* Panel drawing + edit-tool bodies (session 9 slice D): BioLab /
 * SpeciesLab windows, census graph / diversity / allele drawing,
 * edit-window tile area, and the non-terrain edit tools.
 * Bring-your-own-data: window definitions, pictures and fonts come
 * from the user's own WINGALF/FONT files via ui_draw; species tile
 * pixels come through a caller hook because the tile set
 * (_GetTile / _gr_FastMaskTileNoMask source) is not decoded yet.
 *
 * Lifted-original logic (decompiled bodies + loader_view
 * disassembly for dropped call arguments):
 *  - _win_DrawBioLabWindow (8:0x03b4): tile ids for objects
 *    0xc10 (0x217), 0xc0f (species tile / 5 / 6), icon grid 0xc0c.
 *  - _DrawIconGrid: 4x8 grid, 18px pitch, 16px tiles at +2,
 *    selected+present outline colour 0xd thickness 2, else
 *    colour 0 thickness 1; tile id formulae both modes.
 *  - _win_DrawSpeciesLabWindow (8:0x123a): part tiles 0xd24-0xd27
 *    formulae, colour grid 0xd2e (2 cols x 8 rows of 16px,
 *    colour = col*8+row (session 15 correction: the draw loop
 *    at 8:0x123a iterates columns outer, colour = col*8+row,
 *    matching the selected-cell geometry and the _ProcSpeciesLab
 *    0xd2e hit formula; the earlier row*8+col fill/hit produced
 *    colours up to 57), outline colour 1), part outlines
 *    colour 8, selected part colour 0xd, selected-colour cell
 *    geometry ((sel&0xfff8)*2, (sel&7)*16).
 *  - _win_DrawCensusGraphWindow (10:0x01ea): graph object 0x1402,
 *    outline colour 0, 4+4 grid lines colour 7 at fifths,
 *    series colours 1 / 4 / 2 / 0xb in draw order.
 *  - _DoSingleDayBioMass / _DoSingleYearBioMass: 50-slot ring
 *    index (base+offset+1, wrap past 0x31), u32 accumulation,
 *    selected-species copy.
 *  - _DrawPopColors: count thresholds 2/6/11/21/41/81, level
 *    colours 0/0xb/1/0xd/5/4/0xc, centred square side 2*level,
 *    background fill colour 8, level-0 outline colour 0.
 *  - _win_DrawCensusDiversityWindow: legend swatches at object
 *    0x1104, animal grid object 0x1102 (4x6, offset +0x3f/+3),
 *    plant grid object 0x1103 (8x8, offset +0x3b/+7), 15px pitch,
 *    10px cells.
 *  - _DrawAlleleGraph bar tail: 6 bars, outline colour 0, fill
 *    colour 0xb, width (count<<6)/total with minimum 1 for a
 *    nonzero count, present-allele label colour 0xd.
 *  - _ProcEditEvent tool dispatch (arguments recovered by
 *    disassembly at 6:0x87f0-0x8897): water 0x16 gated by
 *    _gWaterEditOnBool; rocks 0x17 -> _DrawArtifact(1,1,x,y)
 *    gated _gRocksEditOnBool; poison 0x18 -> artifact 4 gated
 *    _gPoisonEditOnBool; mutagen 0x19 -> artifact 3 gated
 *    _gMutagenEditOnBool; food 0x1b -> artifact 2 gated
 *    _gFoodEditOnBool.  Artifact types match lifemap.c
 *    (1 walls, 2 food, 3 mutagens, 4 toxins, 5 bones).
 *  - _DrawArtifact paint/erase: mode fixed by the starting cell;
 *    paint only into artifact-free cells with no animal/plant
 *    orgot (cell bit 0x80 clear in both orgot layers); erase
 *    clears pres bits 0-2 only where the type matches.
 *  - Water tool body: mode fixed by starting cellLo bit 0x40;
 *    paint sets cellLo bits 0xc0 and pres = (pres & 0x87) | 8;
 *    erase clears cellLo bits 0xc0 only.
 *  - _SquirtAnOrgot gate: artifact-free cell, matching orgot
 *    layer bit 0x80 clear, species selected; placement itself
 *    (_AddOrgotWithStorage) is a caller hook.
 *  - Dirty neighbourhood: FrameArrayDirty over x-1..x+1,
 *    y-1..y+1 (clipped) after water/artifact/orgot edits.
 * Reconstructed / placeholder (labelled at each site): graph
 * series polyline geometry (the unnamed plotter at 10:0x00e0 is
 * not decompiled), tile placeholder art, allele present-marker,
 * selected-colour invert, edit-tile fallback colours/markers,
 * _win_ScaleRect treated as identity (authoring coordinates).
 * Nothing here is oracle-verified. */
#ifndef SIMLIFE_UI_PANELS_H
#define SIMLIFE_UI_PANELS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "daily.h" /* DailyPresentationLog (session 13) */
#include "genome.h" /* session 11 BioLab genome editing */
#include "tile_set.h"
#include "ui_draw.h"

/* ---- Shared panel primitives / stats ------------------------------ */
typedef struct {
    int tiles_drawn;       /* tile hook drew the tile */
    int tiles_placeholder; /* no hook / hook declined */
    int graph_series;
    int graph_points;
    int pop_cells;
    int allele_bars;
    int allele_present;
    int icon_cells;
    int color_cells;
    int edit_cells;
    int objects_overlaid; /* window objects given panel content */
} PanelStats;
static inline void PanelStats_init(PanelStats *self) {
    memset(self, 0, sizeof *self);
}

/* Species/part tile provider: draw a 16x16 tile with its top-left
 * at (x, y); return false to decline (placeholder is drawn). */
typedef struct {
    bool (*fn)(void *ctx, int tile_id, Framebuffer *fb, int x, int y);
    void *ctx;
} PanelTileHook;
static inline void PanelTileHook_init(PanelTileHook *self) {
    self->fn = NULL;
    self->ctx = NULL;
}

void panel_fill_rect(Framebuffer *fb, RectI r, uint8_t color);
void panel_outline_rect(Framebuffer *fb, RectI r, uint8_t color,
                        int thickness);
/* Edit-viewport rectangle on the Map of World: red (palette
 * index 9 in the Windows _rgb table), per the oracle shot.
 * Index 12 is bright blue and was a port defect (the maintainer's
 * 2026-12-27 screenshot). */
void draw_edit_viewport_rect(Framebuffer *fb, RectI r);
void panel_draw_line(Framebuffer *fb, int x0, int y0, int x1, int y1,
                     uint8_t color);
/* Draw one 16x16 tile through the hook, or the placeholder. */
void panel_draw_tile(Framebuffer *fb, const PanelTileHook *hook,
                     int tile_id, int x, int y, PanelStats *stats);

/* ---- Census graph -------------------------------------------------- */
typedef struct {
    const uint32_t *values; /* ring order as supplied by caller */
    size_t count;
    uint8_t color;
    bool visible;
} GraphSeries;
static inline void GraphSeries_init(GraphSeries *self) {
    self->values = NULL;
    self->count = 0;
    self->color = 0;
    self->visible = true;
}
/* Series colours in _win_DrawCensusGraphWindow draw order. */
static const uint8_t kCensusGraphColors[4] = {1, 4, 2, 0xb};

uint32_t graph_series_max(const GraphSeries *series, size_t count);

/* Grid + series polylines inside rect (inclusive).  max_value 0
 * means auto-scale to the largest visible value (at least 1).
 * Returns points plotted. */
int draw_census_graph(Framebuffer *fb, RectI rect,
                      const GraphSeries *series, size_t series_count,
                      uint32_t max_value, PanelStats *stats);

/* _DoSingleDayBioMass/_DoSingleYearBioMass accumulation over one
 * proto's 50-slot u32 series: slot = base_counter + offset + 1,
 * wrapped by -50 when past 49.  Adds the slot to *total; when
 * is_selected, also copies it to *selected_out (either may be
 * NULL).  False when series is NULL or the slot is out of range
 * after wrapping (caller counters outside the original ranges). */
bool census_biomass_accumulate(const uint32_t series[50],
                               int base_counter, int offset,
                               bool is_selected, uint32_t *selected_out,
                               uint32_t *total);

/* ---- Population colours / diversity -------------------------------- */
int pop_color_level(uint32_t count);       /* 0..7 */
uint8_t pop_level_color(int level);        /* level 1..7, else 0 */
void draw_pop_color_cell(Framebuffer *fb, RectI rect, uint32_t count,
                         PanelStats *stats);
/* Legend swatches for object 0x1104's rect. */
void draw_diversity_legend(Framebuffer *fb, RectI obj_rect,
                           PanelStats *stats);
/* Diversity grid relative to the grid object's rect.  animal_mode
 * selects the 0x1102 geometry (4 cols x 6 rows); plant mode the
 * 0x1103 geometry (8x8).  counts is row-major cols*rows (NULL or
 * short reads as 0 via count_count). */
void draw_diversity_grid(Framebuffer *fb, RectI obj_rect,
                         const uint32_t *counts, size_t count_count,
                         bool animal_mode, PanelStats *stats);

/* ---- Allele bars ---------------------------------------------------- */
/* (count<<6)/total, minimum 1 when count > 0, 0 when total == 0. */
int allele_bar_width(uint32_t count, uint32_t total);
/* Six bars in caller-supplied rects (gene-pool window objects);
 * present[i] marks the selected species carrying allele i.
 * Returns bars with a nonzero fill. */
int draw_allele_bars(Framebuffer *fb, const RectI rects[6],
                     const uint32_t counts[6], uint32_t total,
                     const bool present[6], PanelStats *stats);

/* ---- BioLab / SpeciesLab -------------------------------------------- */
typedef struct {
    bool plant_mode; /* _gIsPlantLab-ish mode word != 0 */
    int species_index; /* 0..31, or -1 = none (absent click) */
    bool species_present[32];
    int selected_part;  /* 0..3, SpeciesLab part objects */
    int selected_color; /* 0..15, SpeciesLab colour grid */
    int picture[3];     /* proto+0x3f0..2 part picture bytes */
    bool has_picture;
} BioLabState;
static inline void BioLabState_init(BioLabState *self) {
    memset(self, 0, sizeof *self);
    self->species_index = 0;
    self->selected_part = 0;
    self->selected_color = 0;
}

/* Tile id formulae (see header).  selected_present is the
 * _win_DrawBioLabWindow selected-proto-non-null test. */
int biolab_main_tile_id(bool plant_mode, int species_index,
                        bool selected_present);
int biolab_icon_tile_id(bool plant_mode, int index, bool present);
int species_lab_part_tile_id(bool plant_mode, int species_index,
                             int part);
/* Session 28 item 4: SpeciesLab part picture id
 * (_DrawGenomePicture): animal 2000/3000/4000 + byte, plant
 * 5000/6000/7000 + byte.  -1 on bad part. */
int species_part_picture_id(bool plant_mode, int part, int value);

/* 4x8 icon grid with tiles at (origin_x+2+col*18,
 * origin_y+2+row*18).  Returns cells drawn (32). */
int draw_icon_grid(Framebuffer *fb, int origin_x, int origin_y,
                   const BioLabState *state, const PanelTileHook *hook,
                   PanelStats *stats);
/* Index under a point in the icon grid, or -1. */
int icon_grid_hit(int origin_x, int origin_y, int px, int py);

/* SpeciesLab colour grid inside rect (2 cols x 8 rows). */
void draw_species_color_grid(Framebuffer *fb, RectI rect,
                             int selected_color, PanelStats *stats);
int species_color_grid_hit(RectI rect, int px, int py);

/* Whole-window composites: draw_window base objects, then panel
 * overlays on the custom objects.  hits/stats may be NULL. */
void draw_biolab_window(Framebuffer *fb, DrawContext *ctx,
                        const WindowDef *window, int origin_x,
                        int origin_y, const BioLabState *state,
                        const PanelTileHook *hook, DrawStats *draw_stats,
                        PanelStats *stats, HitRectVec *hits);
void draw_species_lab_window(Framebuffer *fb, DrawContext *ctx,
                             const WindowDef *window, int origin_x,
                             int origin_y, const BioLabState *state,
                             const PanelTileHook *hook,
                             DrawStats *draw_stats, PanelStats *stats,
                             HitRectVec *hits);

typedef enum {
    PanelAction_None,
    PanelAction_SpeciesSelected,
    PanelAction_PartSelected,
    PanelAction_ColorSelected,
    /* Session 15: _ProcSpeciesLab 8:0x2704 click outcomes. */
    PanelAction_IconPainted,    /* canvas 0xd2f paint + commit */
    PanelAction_PictureCycled,  /* picture cycler, pending value */
    PanelAction_PictureApplied, /* 0xd19 apply (post-confirm) */
    PanelAction_PictureReset,   /* 0xd18 reset from proto */
    PanelAction_GaugeSet,       /* 0xd35..0xd37 gauge value */
    PanelAction_LabClosed,      /* 0xd1d close -> BioLab */
    PanelAction_LabUndo,        /* 0xd31 / menu undo */
    PanelAction_LabClear,       /* 0xd32 / menu clear */
    PanelAction_LabCopy,        /* menu copy */
    PanelAction_LabPaste,       /* menu paste */
    PanelAction_LabCut          /* menu cut = copy + clear */
} PanelAction;
/* Synthetic-click handling basics: icon grid selects a present
 * species; SpeciesLab part rects / colour grid select part/colour. */
PanelAction biolab_handle_click(BioLabState *state, int grid_origin_x,
                                int grid_origin_y, int px, int py);
PanelAction species_lab_handle_click(BioLabState *state,
                                     const RectI part_rects[4],
                                     RectI color_rect, int px, int py);

/* ---- Session 11: SpeciesLab icon editor + BioLab genome edit ------
 * Model of _InitSpeciesLab/_OpenSpeciesLab/_ProcSpeciesLab paint,
 * _DoSpeciesLabCopy/Paste/Undo/Clear.  Scratch buffers are
 * bottom-up (load row-reverses bank tiles, commit row-reverses
 * back); part objects 0..3 map to bank parts 0,2,1,3.  Animal
 * mode paints a mirrored second scratch (selected object 0 ->
 * second object 2, any nonzero -> object 3, preserved quirk)
 * and only objects 0/1 are selectable.  Clear fills 0xdd
 * (magenta/magenta, the transparent key).  Paint row 0 writes
 * scratch row 0, so a top-left canvas paint lands on the bank
 * tile's bottom-left after commit (faithful, tested).
 * Static-verified only. */
typedef struct {
    bool plant_mode;
    int species_index;   /* 0..31 */
    int selected_part;   /* part object 0..3 */
    int selected_color;  /* 0..15 */
    uint8_t scratch[4][128];
    uint8_t undo[4][128];
    uint8_t clipboard[2][128]; /* current + animal second */
    bool clipboard_valid;
    bool clipboard_plant; /* session 31: kind copied from */
    bool undo_valid;
    bool undo_full; /* all four parts vs current/second */
    int undo_part;  /* part the snapshot belongs to (hunt 4:
                     * undo after a part switch restored into
                     * the newly selected part) */
} SpeciesLabEditor;
static inline void SpeciesLabEditor_init(SpeciesLabEditor *self) {
    memset(self, 0, sizeof *self);
    self->plant_mode = true;
    self->selected_part = 1; /* _InitSpeciesLab plant default */
}
/* Load all four part tiles from the bank into scratch
 * (row-reversed).  False when the bank lacks the tiles. */
bool species_lab_editor_load(SpeciesLabEditor *editor,
                             const TileSet *tiles, bool plant_mode,
                             int species_index);
/* Commit current part (+ animal second) or all four parts
 * back to the bank (row-reversed). */
bool species_lab_editor_commit(SpeciesLabEditor *editor,
                               TileSet *tiles);
bool species_lab_editor_commit_all(SpeciesLabEditor *editor,
                                   TileSet *tiles);
/* Select part object; animal mode rejects objects 2/3. */
bool species_lab_editor_select_part(SpeciesLabEditor *editor,
                                    int part_object);
void species_lab_editor_select_color(SpeciesLabEditor *editor,
                                     int color);
/* Save undo snapshot before a stroke (current/second). */
void species_lab_editor_begin_stroke(SpeciesLabEditor *editor);
/* Paint one canvas pixel (0..15, 0..15) in the selected
 * colour, with the animal mirror write.  False out of range. */
bool species_lab_editor_paint(SpeciesLabEditor *editor, int x,
                              int y);
/* Canvas pixel accessor (scratch row = canvas row). */
int species_lab_editor_pixel(const SpeciesLabEditor *editor,
                             int part_object, int x, int y);
/* _DoSpeciesLabClear/Copy/Paste/Undo.  Paste/undo return
 * false when no clipboard/undo snapshot exists.  Clear and
 * paste save undo first, as in the original cases. */
void species_lab_editor_clear(SpeciesLabEditor *editor);
void species_lab_editor_copy(SpeciesLabEditor *editor);
bool species_lab_editor_paste(SpeciesLabEditor *editor);
bool species_lab_editor_undo(SpeciesLabEditor *editor,
                             TileSet *tiles);
/* Icon-select: save full undo, install library icon into the
 * bank (genome_install_library_icon), reload scratch, store
 * proto icon id + common colour when proto is non-null. */
bool species_lab_editor_install_library_icon(
    SpeciesLabEditor *editor, TileSet *tiles, uint8_t *proto,
    int icon_id);

/* BioLab picture edit: set proto picture byte for part
 * (animal 0 head/1 body/2 tail, plant 0 shoot/1 stem/2 root),
 * run the genome-from-picture getter, then
 * _MakeSpeciesConsistent.  False on bad part/proto. */
bool biolab_apply_picture_edit(bool plant_mode, uint8_t *proto,
                               uint8_t *inner, int part,
                               uint8_t value, SimRng *rng);

/* ---- Census window composites --------------------------------------- */
void draw_census_graph_window(Framebuffer *fb, DrawContext *ctx,
                              const WindowDef *window, int origin_x,
                              int origin_y, const GraphSeries *series,
                              size_t series_count, uint32_t max_value,
                              DrawStats *draw_stats, PanelStats *stats,
                              HitRectVec *hits);
void draw_census_diversity_window(Framebuffer *fb, DrawContext *ctx,
                                  const WindowDef *window, int origin_x,
                                  int origin_y, const uint32_t *counts,
                                  size_t count_count, bool animal_mode,
                                  DrawStats *draw_stats, PanelStats *stats,
                                  HitRectVec *hits);

/* ClimateLab composite (session 29 item 6): base objects plus
 * _win_DrawClimateLabWindow's tile 0xb at object 0x1311 and
 * the three seasonal-pattern graphs (unnamed helper
 * 1040:0x4e16, decoded from segment disassembly): each
 * pattern area (0x1312 day length colour 0xb, 0x1313 rainfall
 * colour 2, 0x1314 temperature colour 1) gets a colour-0
 * horizontal axis at its vertical middle and a colour-0
 * vertical axis at its left edge, then one full sine cycle
 * across the area width: angle starts at the peak offset
 * (0x00 +pi/2, 0x40 0, 0x80 -pi/2, 0xc0 pi, in radians*2^18)
 * and advances 0x1921fb/width per pixel; the y offset is
 * lookup_sine(angle) / (var ? 0xb1642/var : 0xb1642), so
 * var 255 peaks at +-23 px in the 46px-high area and var 0
 * is flat on the axis.  The static "1" / "Days" / %d row
 * under the graphs is the x-axis scale (day 1 .. days per
 * year), drawn by the base objects.  The original redraws a
 * changed graph by overdrawing the old curve in colour 8;
 * the port redraws the whole panel, so only the current
 * curve is drawn.  NULL pattern draws base objects + tile
 * only. */
typedef struct {
    int var[3];  /* day length, rainfall, temperature (bytes) */
    int peak[3]; /* peak-season bytes 0x00/0x40/0x80/0xc0 */
} ClimateLabPattern;
int climate_pattern_offset(int var, int peak, int x, int width);
void draw_climate_lab_window(Framebuffer *fb, DrawContext *ctx,
                             const WindowDef *window, int origin_x,
                             int origin_y, const PanelTileHook *hook,
                             const ClimateLabPattern *pattern,
                             DrawStats *draw_stats, PanelStats *stats,
                             HitRectVec *hits);

/* ---- Edit window tiles + tools -------------------------------------- */
typedef struct {
    SlByteSpan cell_lo;
    SlByteSpan pres;        /* altitude/artifact/plague */
    SlByteSpan animal_cell; /* bit 0x80 = animal present */
    SlByteSpan plant_cell;  /* bit 0x80 = plant present */
    int cols;
    int rows;
    /* Session 60: _DrawEditTiles 6:0x5532 tile composite.
     * tiles NULL (or bank not loaded) keeps the solid-colour
     * fallback.  The edit-on bools are the original int16
     * globals (SIMINIT defaults -1 = on); alt/wet/orgot use
     * the low byte as a mask exactly as the original, so
     * only -1 passes those, while artifact gates are word
     * ANDs (-1 or 1 both pass). */
    const TileSet *tiles;
    int16_t hill_on;   /* _gHillEditOnBool */
    int16_t water_on;  /* _gWaterEditOnBool */
    int16_t bio_on;    /* _gBioSelectEditOnBool */
    int16_t rocks_on;  /* _gRocksEditOnBool */
    int16_t food_on;   /* _gFoodEditOnBool */
    int16_t mutagen_on;/* _gMutagenEditOnBool */
    int16_t poison_on; /* _gPoisonEditOnBool */
    int16_t temp_on;   /* _gTempEditOnBool */
    int16_t moist_on;  /* _gMoistEditOnBool */
    int16_t can_edit_soil; /* _gCanEditSoil */
    int16_t tall_walls;    /* _gTallWalls */
    int16_t fire_in_progress;   /* _gFireInProgress */
    int16_t poacher_in_progress;/* _gPoacherInProgress */
    int16_t shifted_temp; /* _gShiftedTempFactor */
    int16_t shifted_rain; /* _gShiftedRainFactor */
    int32_t g_time;       /* _gTime (hilite tile parity) */
    int dozer_cell;       /* _GetXYfromCellNum(_gDozerCellnum),
                             as a cell index; -1 = none */
    int dozer_dir;        /* _gDozerDir byte 0..7 */
    int hilite_cell;      /* _gHiliteOrgotX/Y as index; -1 none */
    bool hilite_invert;   /* _TickCount() & 0x10 blink phase */
    /* proto+0x3e9 per slot; a slot with no record at all is
     * treated as inactive (original null-proto draws the
     * blank species tile and suppresses artifacts; the port
     * cannot distinguish that from absent -- documented). */
    bool animal_active[32];
    bool plant_active[32];
    /* Fire tile variant seed.  The original consumes
     * _Random() from the shared sim stream per redrawn fire
     * cell; the port redraws every frame, so it derives the
     * variant deterministically from this seed + cell index
     * instead of advancing the sim stream (labelled
     * deviation, same ruling family as the session-55
     * status pick; shared-stream is the maintainer's call). */
    uint32_t fire_seed;
} EditLayers;
static inline void EditLayers_init(EditLayers *self) {
    memset(self, 0, sizeof *self);
    self->dozer_cell = -1;
    self->hilite_cell = -1;
}

/* Pure _DrawEditTiles tile choice (session 60), exposed for
 * tests.  wet_nabe: shoreline mask north=8 south=4 east=2
 * west=1 from neighbour cellLo bit 0x40.  Base: wet -> 0,
 * alt==0 -> 0x230+shore[mask], else ((pres&0x78)*2)+
 * shore[mask] with shore = DGROUP 0x32e table. */
int edit_tile_shore_index(int wet_nabe);
int edit_tile_base_id(int pres, int alt, bool wet, int wet_nabe);
/* Wall connectivity mask (west=1 south=2 east=4 north=8)
 * -> tall-wall tile id, or 4 when tall walls are off. */
int edit_tile_wall_id(bool tall_walls, int wall_mask);
/* Dozer direction 0..7 -> tile id; -1 out of range (the
 * original reuses a stale local there; port draws none). */
int edit_tile_dozer_id(int dir);

/* Per-cell fallback colour when no tile hook draws the cell. */
typedef struct {
    uint8_t (*fn)(void *ctx, int cell_x, int cell_y);
    void *ctx;
} EditCellColorHook;
static inline void EditCellColorHook_init(EditCellColorHook *self) {
    self->fn = NULL;
    self->ctx = NULL;
}

/* 16px edit tiles filling rect from view origin cell
 * (view_cell_x, view_cell_y); clipped to rect and the map.
 * Artifact/orgot markers are reconstructed (see .c).  Returns
 * cells drawn. */
int draw_edit_tiles(Framebuffer *fb, RectI rect, int view_cell_x,
                    int view_cell_y, const EditLayers *layers,
                    const EditCellColorHook *color_hook,
                    PanelStats *stats);

/* Largest type-1 (custom area) object rect of an edit window,
 * in surface coords (origin applied); false when none.  Shared
 * by draw_edit_window and the session-37 chrome in main.c so
 * the title/legend strips align with the tiles actually drawn. */
bool edit_window_tile_rect(const WindowDef *window, int origin_x,
                           int origin_y, RectI *out);

/* Session 37 edit-window legend (port/reconstructed chrome:
 * the original title text and tile art in situ were never
 * oracle-seen, and the solid-colour tile fallback explained
 * none of its colours).  Swatch colours are the fallback tile
 * colours draw_edit_tiles uses: dry land 2 (altitude ramp
 * base), wet 4, orgot centre 15, artifact outline (food 5
 * shown; outline colour varies by artifact type). */
typedef enum {
    EditLegend_Fill,    /* solid swatch in `color` */
    EditLegend_Living,  /* land swatch, white centre dot */
    EditLegend_Outline  /* land swatch, outline in `color` */
} EditLegendKind;
typedef struct {
    const char *label;
    uint8_t color;
    EditLegendKind kind;
} EditLegendItem;
const char *edit_window_title(void);
int edit_legend_count(void);
const EditLegendItem *edit_legend_item(int i);

/* Edit-window composite: base objects plus edit tiles in the
 * largest type-1 (custom area) object, when one exists. */
void draw_edit_window(Framebuffer *fb, DrawContext *ctx,
                      const WindowDef *window, int origin_x, int origin_y,
                      int view_cell_x, int view_cell_y,
                      const EditLayers *layers,
                      const EditCellColorHook *color_hook,
                      DrawStats *draw_stats, PanelStats *stats,
                      HitRectVec *hits);

typedef struct {
    bool water;   /* _gWaterEditOnBool */
    bool rocks;   /* _gRocksEditOnBool */
    bool food;    /* _gFoodEditOnBool */
    bool mutagen; /* _gMutagenEditOnBool */
    bool poison;  /* _gPoisonEditOnBool */
} EditToolGates;
static inline void EditToolGates_init(EditToolGates *self) {
    self->water = self->rocks = self->food = self->mutagen =
        self->poison = true;
}

typedef enum {
    EditApply_Applied,
    EditApply_Erased,
    EditApply_Blocked,      /* cell refuses the paint */
    EditApply_GateOff,      /* world-building option off */
    EditApply_OutOfBounds,
    EditApply_NotEditTool,  /* terrain/inspect/unknown: elsewhere */
    EditApply_NeedsOrgot    /* bio tool: use squirt_orgot_cell */
} EditApplyResult;

/* Artifact type for a tool id (0x17/0x1b/0x19/0x18 -> 1/2/3/4),
 * or 0 when the tool is not an artifact tool. */
int edit_tool_artifact_type(int tool);
static inline bool is_water_tool(int tool) { return tool == 0x16; }
static inline bool is_bio_tool(int tool) { return tool == 1; }

/* A drag stroke: paint/erase mode is fixed at stroke start from
 * the starting cell, exactly as _DrawArtifact / the water body. */
typedef struct {
    int tool;
    bool erase_mode;
    bool active;
} EditStroke;
static inline void EditStroke_init(EditStroke *self) {
    self->tool = 0;
    self->erase_mode = false;
    self->active = false;
}

/* Begin a water/artifact stroke at a cell.  GateOff / NotEditTool
 * / OutOfBounds leave the stroke inactive. */
EditApplyResult begin_edit_stroke(int tool, const EditLayers *layers,
                                  int cx, int cy,
                                  const EditToolGates *gates,
                                  EditStroke *stroke);
/* Apply the stroke to one cell (drag repeat).  dirty_cells, when
 * non-NULL, receives the clipped 3x3 dirty neighbourhood in cell
 * coordinates on Applied/Erased. */
EditApplyResult apply_edit_stroke(const EditStroke *stroke,
                                  EditLayers *layers, int cx, int cy,
                                  RectI *dirty_cells);
/* One click: begin + apply. */
EditApplyResult apply_edit_tool_once(int tool, EditLayers *layers, int cx,
                                     int cy, const EditToolGates *gates,
                                     RectI *dirty_cells);

/* _SquirtAnOrgot gate + placement hook.  kind 1 = animal,
 * 2 = plant.  add_hook performs _AddOrgotWithStorage and returns
 * its success; NULL hook reports NeedsOrgot when the gate passes. */
typedef struct {
    bool (*fn)(void *ctx, int kind, int cx, int cy);
    void *ctx;
} OrgotAddHook;
static inline void OrgotAddHook_init(OrgotAddHook *self) {
    self->fn = NULL;
    self->ctx = NULL;
}
EditApplyResult squirt_orgot_cell(EditLayers *layers, int cx, int cy,
                                  int kind, bool species_selected,
                                  const OrgotAddHook *add_hook,
                                  RectI *dirty_cells);


/* ---- Session 13: panel layout on a surface -------------------------
 * Authored layout: WINGALF header words 0/1 are the window
 * left/top on the original 640x480-era surface (all twelve
 * panel windows -- BioLab 12, SpeciesLab 13, ClimateLab 19 and
 * the nine census windows 17/20/21/22/23/24/25/26/28 -- fit
 * 640x480 at their authored origin on the supplied data,
 * title objects at client y=-18 included; verified in
 * session10_main_test disc checks).  panel_layout_origin uses
 * the authored origin when the surface is at least 640x480
 * and the whole client bbox then fits; otherwise it centres
 * the bbox, centre-clipping equally on both sides when the
 * panel is larger than the surface (the 512x256 map surface).
 * Origin is the value draw_*_window / MainLoop_set_panel_origin
 * expect: client_rect coords + origin = surface coords. */
bool panel_window_bbox(const WindowDef *window, RectI *out_bbox);
bool panel_layout_origin(const WindowDef *window, int surface_w,
                         int surface_h, int *out_x, int *out_y);
/* Bbox at origin, intersected with the surface; empty rect
 * (right<left) when nothing is visible. */
RectI panel_layout_clipped_rect(RectI bbox, int origin_x, int origin_y,
                                int surface_w, int surface_h);

/* ---- Session 13: tile-bank sync (main <-> World) -------------------
 * main owns the decoded TileSet; World owns its copy of the
 * raw bank (World_set_species_tile_bank) that autospeciate /
 * initialize / icon edits mutate.  Supply after WINGALF load,
 * read back after ticks/menu disaster bodies/lab edits so
 * rendering and save stay in sync.  Both return false (no
 * change) when the source bank is absent/short. */
bool tile_set_sync_from_bank(TileSet *tiles, const uint8_t *bank,
                             int32_t bank_tiles);

/* ---- Session 13: World.presentation consumer -----------------------
 * Daily presentation defaults only record into
 * World.presentation (counters + last code).  This consumer
 * turns new records into real UI/audio actions through hooks
 * main supplies (dialog/news display state, census panel
 * open/update, MainLoop song/SFX).  Codes are the daily.c
 * code spaces: song k -> song index k-1, sound k -> SFX id
 * 10006+k (sound_main.h adapters; conversion is the hook's).
 * The log retains only the last code per kind, so a batch of
 * N>1 same-kind records between consumes fires the hook once
 * with the last code and counts the rest coalesced -- a log
 * design limitation, labelled, not hidden.  Service-song
 * records are faithful no-ops (retf stub) and only counted.
 * Census updates fire only the update hook; whether a census
 * window is open is main's state to publish back into
 * presentation.census_windows_open before ticks. */
typedef struct {
    void (*fn)(void *ctx, int code);
    void *ctx;
} PresentationCodeHook; /* dialog, song, sound, census update */
typedef struct {
    void (*fn)(void *ctx, int news_index, int event);
    void *ctx;
} PresentationNewsHook;
typedef struct {
    PresentationCodeHook show_dialog;   /* disaster + general */
    PresentationNewsHook show_news;     /* disaster over */
    PresentationCodeHook begin_song;    /* daily song code */
    PresentationCodeHook play_sound;    /* daily sound code */
    PresentationCodeHook census_update; /* window id */
} PresentationHooks;
static inline void PresentationHooks_init(PresentationHooks *self) {
    memset(self, 0, sizeof *self);
}
typedef struct {
    DailyPresentationLog seen; /* counters already consumed */
    bool dialog_visible;
    int dialog_code;
    bool news_visible;
    int news_index, news_event;
    uint64_t dialogs_shown, news_shown, songs_fired, sounds_fired,
        census_updates_fired, service_noops, coalesced;
    int last_song_code, last_sound_code, last_census_window;
} PresentationConsumer;
static inline void PresentationConsumer_init(
    PresentationConsumer *self) {
    memset(self, 0, sizeof *self);
    DailyPresentationLog_init(&self->seen);
    self->dialog_code = -1;
    self->news_index = self->news_event = -1;
    self->last_song_code = self->last_sound_code = -1;
    self->last_census_window = -1;
}
/* Consume records newer than consumer->seen.  Hooks may be
 * NULL (state still tracked).  Returns hook firings. */
int presentation_consume(PresentationConsumer *consumer,
                         const DailyPresentationLog *log,
                         const PresentationHooks *hooks);
void presentation_dismiss_dialog(PresentationConsumer *consumer);
void presentation_dismiss_news(PresentationConsumer *consumer);

/* ---- Session 15: SpeciesLab canvas + modal dialog rendering ------
 * Canvas object 0xd2f: _win_DrawSpeciesLabWindow 8:0x123a tail
 * draws the selected part scratch into 0xd2f (FUN_1038_10fe);
 * the paint loop at 8:0x617c maps mouse to cells with
 * (pos - rect_origin) >> 3, i.e. 8px cells, 16x16 over a
 * 128x128 canvas.  draw_species_lab_canvas renders the editor
 * scratch at that geometry (clipped to rect); the editor
 * variant of the window composite overlays it when object
 * 0xd2f exists.  The plain composite keeps its old stats. */
void draw_species_lab_canvas(Framebuffer *fb, RectI rect,
                             const SpeciesLabEditor *editor,
                             PanelStats *stats);
void draw_species_lab_window_editor(
    Framebuffer *fb, DrawContext *ctx, const WindowDef *window,
    int origin_x, int origin_y, const BioLabState *state,
    const SpeciesLabEditor *editor, const PanelTileHook *hook,
    DrawStats *draw_stats, PanelStats *stats, HitRectVec *hits);
/* Canvas cell under a point, or false outside the 16x16 grid. */
bool species_lab_canvas_hit(RectI rect, int px, int py, int *out_x,
                            int *out_y);

/* Modal dialog box (DISASTERDLG 5:0xaa24 / MessageBox): the
 * template is 100x100 dialog units with an OK button 30x15 at
 * ((100-30)/2, 100-20) (_AllocateDisasterTemplate 5:0xac4e);
 * paint fills white, bitmap centred at y=10, styled text below.
 * Geometry is reconstructed (centred box up to 320x200), but
 * session 24 draws real readable text: title in the caption
 * bar, word-wrapped body, and labelled buttons (OK/Cancel/
 * Abort/Retry/Ignore/Yes/No by result id).  Caller supplies
 * title/body (user-data strings resolved by MainLoop) and a
 * font (NULL/unresolved = embedded fallback).  The plain
 * draw_modal_dialog keeps a readable generic title/body.
 * modal_dialog_geometry is the single source for draw +
 * hit-test; buttons/results are caller arrays of 3 (results
 * from dialog_render modal_button_results, or {1} for
 * DISASTERDLG).  Returns the button count placed. */
int modal_dialog_geometry(int surface_w, int surface_h,
                          const int results[3], int result_count,
                          RectI *out_box, RectI buttons[3]);
/* Session 50: box_h > 0 requests a taller box (disaster/news
 * picture dialogs: the WINGALF art is 180x148 and did not fit
 * the 200px box, so it was never drawn).  Draw, hit-test and
 * geometry must all use the same box_h or drawn != clicked. */
int modal_dialog_geometry_h(int surface_w, int surface_h,
                            const int results[3], int result_count,
                            int box_h, RectI *out_box,
                            RectI buttons[3]);
const char *modal_button_label(int result_id);
void draw_modal_dialog_ex(Framebuffer *fb, int bitmap_id,
                          const int results[3], int result_count,
                          const char *title, const char *body,
                          const ResolvedFont *font, int focus,
                          PanelStats *stats);
/* Session 50: as draw_modal_dialog_ex, with an explicit box
 * height and a picture reserve: body text starts body_reserve
 * px lower, below the picture the caller blits (pre-fix the
 * news picture was blitted over the body text). */
void draw_modal_dialog_layout(Framebuffer *fb, int bitmap_id,
                              const int results[3],
                              int result_count, const char *title,
                              const char *body,
                              const ResolvedFont *font, int focus,
                              PanelStats *stats, int box_h,
                              int body_reserve);
void draw_modal_dialog(Framebuffer *fb, int bitmap_id,
                       const int results[3], int result_count,
                       PanelStats *stats);
/* Result id of the button under (px, py), or 0 for none. */
int modal_dialog_hit(int surface_w, int surface_h,
                     const int results[3], int result_count, int px,
                     int py);
int modal_dialog_hit_h(int surface_w, int surface_h,
                       const int results[3], int result_count,
                       int box_h, int px, int py);

#endif /* SIMLIFE_UI_PANELS_H */
