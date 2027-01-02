/* Census overlays + graph data/labels (session 10 slice B).
 * Bring-your-own-data: window definitions, pictures, fonts and
 * history strings come from the user's own WINGALF/FONT/string
 * resources at runtime; nothing original is bundled here.
 *
 * Evidence key used below and in notes/session10_census.md:
 *  [V] verified from decompiled body and/or loader_view disassembly
 *      of the named seg:offset (static verification only; nothing
 *      here is oracle-verified).
 *  [H] hypothesis / reconstructed geometry where the original
 *      helper body was not fully recovered; labelled at each site.
 *
 * Window map [V]: census windows are WINGALF windows whose index is
 * win_id>>8.  Graph 20 (0x1400, _OpenCensusGraph 10:0x117c),
 * diversity 17 (0x1100, session 9), evaluation 21 (0x1500,
 * _OpenEvaluation 10:0xddd2), gene pool 22 (0x1600), attractor 23
 * (0x1700), mortality 24 (0x1800, _OpenCensusMortality 10:0x56f6),
 * population 25 (0x1900), food web 26 (0x1a00), history 28
 * (0x1c00, _OpenCensusHistory 10:0xd4c2).  The seven overlays
 * added here are evaluation/gene-pool/attractor/mortality/
 * population/food-web/history; graph data/labels complete win 20.
 * _OpenCensusWindow (5:0x85d4) menu cases 1..7 map to diversity,
 * food web, gene pool, graph, history, mortality, population [V].
 */
#ifndef SIMLIFE_CENSUS_GRAPH_H
#define SIMLIFE_CENSUS_GRAPH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "daily.h" /* SimState, BioGameState, CensusBufferFn, eco */
#include "ui_panels.h" /* Framebuffer/RectI/DrawContext via ui_draw.h */

/* ---- Window registry ---------------------------------------------- */
typedef enum {
    CensusWindow_Graph = 0,
    CensusWindow_Diversity,
    CensusWindow_Evaluation,
    CensusWindow_GenePool,
    CensusWindow_Attractor,
    CensusWindow_Mortality,
    CensusWindow_Population,
    CensusWindow_FoodWeb,
    CensusWindow_History,
    CensusWindow_Count
} CensusWindowKind;

typedef struct {
    CensusWindowKind kind;
    int window_index;     /* WINGALF index == win_id >> 8 */
    int win_id;
    int draw_offset;      /* seg 10 _win_Draw*Window offset, -1 n/a */
    int update_offset;    /* seg 10 _Update* offset */
    int proc_offset;      /* seg 10 _Proc* offset */
    int overlay_object;   /* main custom object id, 0 when none */
} CensusWindowInfo;

/* NULL for an out-of-range kind.  Offsets from notes/symbols.tsv. */
const CensusWindowInfo *census_window_info(CensusWindowKind kind);
bool census_window_kind_for_index(int window_index,
                                  CensusWindowKind *out_kind);

/* Object rect in framebuffer coords (client_rect + origin), the
 * same convention as ui_panels' panel_object_rect.  False when the
 * object index is absent from the window definition. */
bool census_object_rect(const WindowDef *window, int object_id,
                        int origin_x, int origin_y, RectI *out);

/* Species tile id formulae shared by census windows [V]:
 * animal (index+0x40)*4, plant index*4+0x302, empty animal 5,
 * empty plant 6, eco-score tile 0x21a (graph, sel==0x0e),
 * all-species animal 0x0e / plant 0x0f (graph tile helper
 * 10:0x37f6), history no-species 0x22c. */
int census_species_tile_id(bool animal, int species_index);
int census_empty_tile_id(bool animal);

/* ---- Census graph data (win 20) ------------------------------------
 * Four series slots in _UpdateCensusGraph (10:0x30e8) fill order:
 * red, blue, green, yellow; draw colours 1/4/2/0xb [V].  Each
 * slot's DGROUP series buffer is 50 u32 (red ds:0x6c20, yellow
 * ds:0x6ce8, green ds:0x6db0, blue ds:0x6e78); label-mode bytes
 * ds:0x6f50..0x53, scale u32s ds:0x6f40..0x4e, shared label max
 * u32 ds:0x6f54, per-point species counts ds:0x6f58[50] u16,
 * rescale flag ds:0x6c1e, full-50 flag ds:0x6fbc [V]. */
#define CENSUS_GRAPH_POINTS 50
#define CENSUS_GRAPH_SLOTS 4

typedef enum {
    CensusGraphSeries_Red = 0,
    CensusGraphSeries_Blue,
    CensusGraphSeries_Green,
    CensusGraphSeries_Yellow
} CensusGraphSeriesId;

typedef struct {
    uint8_t sel;          /* _g*GraphSel byte: 1=off, 3..12 stat,
                             13=biomass, 14=eco score [V] */
    bool all_down;        /* _gGraphAllDown* word != 0 */
    bool animal_down;     /* _gGraphAnimalDown* word != 0 */
    int selected_species; /* _gGraphMySelectedSpecies*, -1 none */
    uint8_t label_mode;   /* filled by the series fill: 1 numeric,
                             2 eco-label/averaged, 3 none [V] */
    uint32_t values[CENSUS_GRAPH_POINTS];
    uint32_t scale;       /* ds:0x6f40 slot scale (see below) */
} CensusGraphSeries;
void CensusGraphSeries_init(CensusGraphSeries *self);
uint8_t census_graph_slot_color(int slot);        /* 1/4/2/0xb */
int census_graph_tile_object(int slot);  /* 140b/141f/1420/1421 */
int census_graph_species_box_object(int slot); /* 1405/140d/140e/140f */
/* Tile for the slot's species box (helper 10:0x37f6) [V]. */
int census_graph_tile_id(const CensusGraphSeries *slot);

/* Which proto series a sel byte reads (filler 10:0x0884, stat
 * reader 10:0x059c) [V].  daily is _gGraphScalesDayDown != 0
 * (14:0xaf60): daily counter byte proto+0x3e1, yearly +0x3e0.
 * sel 3..5: inline u16[50] arrays in the proto; sel 6..12: far
 * byte[50] stat buffers (proto far-pointer fields, block offsets
 * in ui_windows.h kStatSeriesFields); sel 13 is intercepted by
 * the biomass helper 10:0x3a1c (label_mode 2, verified at
 * 10:0x3fbe) so the stat reader's sel-13 case (+0x184/+0x180
 * u32 biomass buffer) is only reached from inside that helper;
 * sel 14: _GetEcoScoreDay/_GetEcoScoreYear (3:0x74d6/3:0x7a58),
 * label_mode 1.  Other sel values read nothing, label_mode 3. */
typedef enum {
    CensusGraphSource_None = 0, /* sel 0/1/2/other: zero series */
    CensusGraphSource_InlineU16,
    CensusGraphSource_FarBytes,
    CensusGraphSource_Biomass,
    CensusGraphSource_EcoScore
} CensusGraphSourceKind;
typedef struct {
    CensusGraphSourceKind kind;
    uint8_t label_mode;
    int proto_offset; /* inline array offset, or far-pointer field
                         offset; -1 for eco/none */
} CensusGraphSource;
CensusGraphSource census_graph_stat_source(uint8_t sel, bool daily);

/* Accumulate one species into a 50-point series exactly as the
 * stat reader 10:0x059c [V]: point i reads ring slot
 * counter+i+1 wrapped at 50 (counter is the proto day/year byte);
 * inline sources add u16 values, far sources add byte values.
 * counts[i] (may be NULL) increments when population[slot] != 0,
 * population being the proto inline population array (daily
 * +0x2b4, yearly +0x188 -- the sel-3 array).  data points at the
 * 50 u16 (inline) or 50 bytes (far) for the source; NULL data or
 * a None/Eco/Biomass source adds nothing.  Returns points added. */
int census_graph_accumulate_species(uint32_t values[CENSUS_GRAPH_POINTS],
                                    uint16_t counts[CENSUS_GRAPH_POINTS],
                                    uint8_t counter,
                                    CensusGraphSource source,
                                    const void *data,
                                    const uint16_t *population);

/* All-species finish (filler 10:0x0884 tail) [V]: when
 * label_mode == 2, values[i] /= max(counts[i],1) (unsigned). */
void census_graph_average_series(uint32_t values[CENSUS_GRAPH_POINTS],
                                 const uint16_t counts[CENSUS_GRAPH_POINTS],
                                 uint8_t label_mode);

/* Eco-score series (sel 14) [V]: values[i] = score(i), i in
 * 0..49, day or year variant chosen by the caller supplying the
 * matching _GetEcoScoreDay/_GetEcoScoreYear equivalent. */
typedef struct {
    uint32_t (*fn)(void *ctx, int index);
    void *ctx;
} CensusEcoScoreHook;
static inline void CensusEcoScoreHook_init(CensusEcoScoreHook *self) {
    self->fn = NULL;
    self->ctx = NULL;
}
void census_graph_fill_eco(CensusGraphSeries *slot,
                           const CensusEcoScoreHook *hook);

/* Biomass point accumulation (_DoSingleDayBioMass 10:0x0000 /
 * _DoSingleYearBioMass 10:0x0070, already lifted in ui_panels as
 * census_biomass_accumulate) [V]: slot = counter+offset+1,
 * wrapped by -50 when past 49 -- note this differs from the stat
 * reader's wrap-at-50.  Adds series[slot] to *total and copies it
 * to *selected_out when is_selected.  The full sel-13 helper
 * (10:0x3a1c) additionally divides by species totals; that
 * normalisation is census_biomass_normalise_* below
 * (session 11). */
bool census_graph_biomass_point(const uint32_t series[CENSUS_GRAPH_POINTS],
                                int counter, int offset, bool is_selected,
                                uint32_t *selected_out, uint32_t *total);

/* Scaling (helper 10:0x0ace) [V].  plot_height = rect.bottom -
 * rect.top - 2.  Slots with label_mode 2 get scale =
 * plot_height<<1 (the original's sign-extended shift; heights
 * here are small positive).  Slots with label_mode 1 share
 * label_max = max value over mode-1 slots that pass the plotter
 * visibility test (selected_species != -1 || all_down ||
 * sel == 14); their scale = label_max==0 ? 0x200 :
 * (plot_height<<9)/label_max (unsigned, 32-bit wrap preserved).
 * Other slots keep their scale.  Returns label_max (ds:0x6f54). */
uint32_t census_graph_compute_scales(RectI graph_rect,
                                     CensusGraphSeries slots[CENSUS_GRAPH_SLOTS]);

/* Plotter visibility (10:0x00e0) [V]: skipped when sel == 1, or
 * when selected_species == -1 && !all_down && sel != 14. */
bool census_graph_slot_visible(const CensusGraphSeries *slot);

/* Plot points for one slot (plotter 10:0x00e0) [V]:
 *  - count is 50 when full_50 (ds:0x6fbc >= 1, set by
 *    _UpdateCensusGraph) else 49.
 *  - when rescale (ds:0x6c1e != 0) each value is first replaced
 *    in the caller's copy by (value*scale)>>9 truncated to u16
 *    (the original transforms its DGROUP buffer in place; pass a
 *    scratch copy -- slot->values is not modified here, the
 *    transformed values are written to transformed_out when
 *    non-NULL).
 *  - x = left+1+(right-left)*i/49, clamped to right-2 when
 *    x >= right-1; y = bottom-(uint16)value-1, clamped to
 *    bottom-2 when y >= bottom-1.  No top clamp (original).
 * Returns points written (0 when the slot is not visible). */
typedef struct { int x, y; } CensusPoint;
int census_graph_plot_points(RectI graph_rect,
                             const CensusGraphSeries *slot, bool full_50,
                             bool rescale,
                             uint32_t transformed_out[CENSUS_GRAPH_POINTS],
                             CensusPoint points[CENSUS_GRAPH_POINTS]);

/* ---- Graph labels (_DrawLabels 10:0x0d42) [V] ----------------------
 * Numeric group (any slot label_mode 1): objects 0x142c=0,
 * 0x142d=label_max, 0x142e..0x1431 = label_max*{2,4,6,8}/10
 * (32-bit wrap in the multiply, unsigned divide).  Intermediates
 * hidden when label_max < 5.  Eco group (any slot label_mode 2):
 * objects 0x1426..0x142b take six u32s from the eco-score struct
 * at far-ptr ds:0x1e8a +0x24..+0x3a (caller supplies them; the
 * struct layout beyond those words is unrecovered [H]). */
typedef struct {
    bool numeric_visible;
    bool intermediates_visible;
    uint32_t numeric_values[6]; /* obj 142c,142e,142f,1430,1431,142d */
    bool eco_visible;
    uint32_t eco_values[6];     /* obj 1426..142b */
} CensusGraphLabels;
void CensusGraphLabels_init(CensusGraphLabels *self);
void census_graph_compute_labels(
    const CensusGraphSeries slots[CENSUS_GRAPH_SLOTS], uint32_t label_max,
    const uint32_t eco_label_values[6], CensusGraphLabels *out);
/* Object id for numeric_values[i] / eco_values[i]. */
int census_graph_numeric_label_object(int i);
int census_graph_eco_label_object(int i);

/* Draw the graph overlay into object 0x1402's rect: grid (session
 * 9 draw_census_graph geometry, verbatim [V]) plus the four
 * series through the lifted plotter above, species tiles at
 * 0x140b/141f/1420/1421 through the tile hook, and label values
 * as text in their label objects using each object's font id /
 * colour via the lifted font API [H: the original sets format
 * strings on type-0x10 objects; the format text itself lives in
 * WINGALF and is not reproduced -- plain decimal is drawn].
 * Base objects are NOT drawn; call draw_window first (see
 * draw_census_graph_overlay_window for the composite).  Returns
 * series points plotted.  stats may be NULL. */
int draw_census_graph_overlay(Framebuffer *fb, DrawContext *ctx,
                              const WindowDef *window, int origin_x,
                              int origin_y,
                              CensusGraphSeries slots[CENSUS_GRAPH_SLOTS],
                              const uint32_t eco_label_values[6],
                              const PanelTileHook *tile_hook,
                              PanelStats *stats);
void draw_census_graph_overlay_window(
    Framebuffer *fb, DrawContext *ctx, const WindowDef *window,
    int origin_x, int origin_y, CensusGraphSeries slots[CENSUS_GRAPH_SLOTS],
    const uint32_t eco_label_values[6], const PanelTileHook *tile_hook,
    DrawStats *draw_stats, PanelStats *stats, HitRectVec *hits);

/* ---- History (win 28) ----------------------------------------------
 * 200-entry ring: year i16[200] (14:0xd492), day u8[200]
 * (14:0xb538), event u8[200] (14:0xd80a), species u8[200]
 * (14:0xdcb8), next-to-write u8 (14:0xacc5) [V].  Recording is
 * _RecordHistory 10:0xd7ec, already lifted as record_history in
 * daily.c; this module consumes the ring for display and lifts
 * the pure predicates. */
#define CENSUS_HISTORY_ENTRIES 200
#define CENSUS_HISTORY_ROWS 22 /* _DrawHistoryText line cap 0x16 [V] */

typedef struct {
    const int16_t *year;    /* [200] */
    const uint8_t *day;     /* [200] */
    const uint8_t *event;   /* [200], 0 = empty */
    const uint8_t *species; /* [200], bit7 = plant, 0xfe/0xff special */
    int next_to_write;      /* 0..199 */
    int scroll;             /* ds:0x72e8 lines scrolled back */
    int selected_line;      /* ds:0x7316, -1 none */
} CensusHistoryView;
void CensusHistoryView_init(CensusHistoryView *self);

/* _HistoryMessagePresent 10:0xd980 [V]: scan first min(count,200)
 * entries for (event, species) exactly as stored. */
bool census_history_message_present(const CensusHistoryView *view,
                                    uint8_t event, uint8_t species,
                                    int count);
/* _EraseHistory 1:0x1590 [V]: zero the event array (100 words)
 * and next-to-write.  (It also sets _gRedrawCensus; caller's.) */
void census_history_erase(uint8_t event[CENSUS_HISTORY_ENTRIES],
                          int *next_to_write);
/* Event colour switch in _DrawHistoryText [V]. */
uint8_t census_history_event_color(uint8_t event);
/* Tile for a stored species byte (history window draw
 * 10:0xd44a / _RecordHistory tail) [V]: 0xfe/0xff/other special
 * -> 0x22c; bit7 clear -> (sp&0x1f)*4+0x302 (plant form);
 * bit7 set -> ((sp&0x1f)+0x40)*4 (animal form).  Note the stored
 * byte's bit7 meaning is opposite to census_species_tile_id's
 * animal flag because _RecordHistory sets bit7 for plants. */
int census_history_species_tile_id(uint8_t stored_species);

typedef enum {
    CensusHistoryRow_Header = 0, /* centred string index 68 [V] */
    CensusHistoryRow_Event,
    CensusHistoryRow_End         /* centred string index 67 [V] */
} CensusHistoryRowKind;
typedef struct {
    CensusHistoryRowKind kind;
    int index;          /* ring index, -1 for header/end */
    int16_t year;
    uint8_t day;
    uint8_t event;
    uint8_t species;    /* stored byte */
    uint8_t color;
    int string_index;   /* history string table index: event when
                           event < 0x48, else -1 (out-of-range
                           message); header 68, end 67 [V] */
} CensusHistoryRow;
/* Row walk of _DrawHistoryText 10:0xcea2 [V, with the wrap
 * arithmetic preserved]: start = (next==0?199:next-1)-scroll,
 * +199 when negative (original quirk, not +200); walk backwards
 * (0 wraps to 199) collecting at most 22 rows including the
 * header (only when scroll==0, first row) and end marker (when
 * the walk reaches an empty event or the next-to-write slot).
 * Returns rows written. */
int census_history_rows(const CensusHistoryView *view,
                        CensusHistoryRow rows[CENSUS_HISTORY_ROWS]);

/* History text/strings are bring-your-own-data: the caller
 * resolves a history string index (event < 0x48, 57 = species
 * prefix for 0xfe rows, 67 end, 68 header) and a species name
 * (stored byte) to text, or returns NULL to skip that part. */
typedef struct {
    const char *(*fn)(void *ctx, int string_index);
    void *ctx;
} CensusHistoryStringHook;
typedef struct {
    const char *(*fn)(void *ctx, uint8_t stored_species);
    void *ctx;
} CensusHistorySpeciesHook;
static inline void CensusHistoryStringHook_init(
    CensusHistoryStringHook *self) { self->fn = NULL; self->ctx = NULL; }
static inline void CensusHistorySpeciesHook_init(
    CensusHistorySpeciesHook *self) { self->fn = NULL; self->ctx = NULL; }

/* Draw history text into object 0x1c08 [V geometry]: font id 6,
 * first line top+12, 10px line pitch, year at left+5, day at
 * left+38, species at left+68, event text after the species name
 * (+72 from left when it fits the object width-4, else wrapped
 * to the next line at left+72); header/end centred.  Year/day
 * format strings are DGROUP literals (ds:0x1f3e/0x1f41) not
 * reproduced [H: plain decimal].  Also draws the selected-line
 * species tile at object 0x1c0b through the tile hook [V].
 * Returns rows drawn. */
int draw_census_history_overlay(Framebuffer *fb, DrawContext *ctx,
                                const WindowDef *window, int origin_x,
                                int origin_y,
                                const CensusHistoryView *view,
                                const CensusHistoryStringHook *strings,
                                const CensusHistorySpeciesHook *species_names,
                                const PanelTileHook *tile_hook,
                                PanelStats *stats);

/* ---- Food web (win 26) ---------------------------------------------
 * _win_DrawCensusFoodWebWindow 10:0x6f18 [V]: copies 32 u32
 * values (proto+0xc6 array of the selected species; zeroed where
 * the species far-pointer slot 14:0xd638[i] is null), then picks
 * the top 8 by repeated max scan (signed high-word compare,
 * ties keep the earlier index; picked entries zeroed).  Indices
 * land at ds:0x70ba[8] i32 (-1 none), values ds:0x70da[8] u32. */
#define CENSUS_FOODWEB_TOP 8
typedef struct {
    int index[CENSUS_FOODWEB_TOP];     /* -1 = none */
    uint32_t value[CENSUS_FOODWEB_TOP];
    uint32_t total;                    /* sum of present values */
    int present;                       /* entries with a species */
    int count; /* session 13: ranks actually picked (value > 0,
                  signed compare); the count argument the draw
                  helper 10:0x8112 loops over [V] */
} CensusFoodWebRanking;
void CensusFoodWebRanking_init(CensusFoodWebRanking *self);
void census_foodweb_rank(const uint32_t values[32],
                         const bool species_present[32],
                         CensusFoodWebRanking *out);

/* Food-web B ranking (session 13) [V disassembly, static only].
 * The ranked arrays the bar helpers consume -- A ds:0x70ba,
 * B ds:0x70fa, values ds:0x70da, kind ds:0x711a -- are produced
 * in _win_DrawCensusFoodWebWindow 10:0x6f18 by two unnamed
 * helpers inside the _ProcCensusFoodWeb span:
 *  - show-all (gWebSpecies == -1 || gWebShowOneDown == 0):
 *    producer 10:0x881e (1,394 B), draw 10:0x8d90.  A = predator
 *    animal, B = prey, kind 1 plant / 2 animal / 3 krill
 *    (B = 0x21 for krill here).
 *  - show-one animal (gWebAnimalsDown != 0): A ranked inline in
 *    the draw window from the selected proto+0xc6 row, draw
 *    10:0x8112; B producer 10:0x8318 (696 B), draw 10:0x85d0.
 *    B = what eats the selected animal, kind 1 plant /
 *    2 animal / 3 krill (B = 0x20 for krill here -- the two
 *    producers disagree, preserved).
 *  - show-one plant: no B producer runs; B/kind keep whatever
 *    a previous draw left in DGROUP (modelled by produced =
 *    false and the caller keeping its previous arrays).
 * Candidate value for (prey i, predator a) is prey proto+0xc6
 * u32[a]; krill value is _gKrillPredStats[a] (14:0xb364) >> 2
 * (logical shift of the u32).  See notes/session13_census.md. */
typedef struct {
    int a_index[CENSUS_FOODWEB_TOP]; /* ds:0x70ba (show-all;
                                        show-one mirrors A) */
    int index[CENSUS_FOODWEB_TOP];   /* ds:0x70fa B, -1 none */
    int kind[CENSUS_FOODWEB_TOP];    /* ds:0x711a: 1/2/3 */
    uint32_t value[CENSUS_FOODWEB_TOP]; /* ds:0x70da */
    uint32_t total;  /* denominator the draw helper divides by */
    int count;       /* ranks picked (show-one count out-param;
                        show-all: A != -1 entries) */
    bool show_all;
    bool produced;   /* false: show-one plant, arrays untouched */
} CensusFoodWebOtherRanking;
void CensusFoodWebOtherRanking_init(CensusFoodWebOtherRanking *self);

/* Producer 10:0x8318 core [V]: plant_values[i] =
 * leaf[i] ? leaf[i] proto+0xc6[gWebSpecies] : 0, animal_values
 * likewise over zoo, krill_raw = _gKrillPredStats[gWebSpecies]
 * (shifted >> 2 inside).  total = sum of all candidates
 * including the shifted krill value.  Eight rounds of strict
 * signed-max scan (best starts 0, so zero/negative candidates
 * never pick; plant is tested before animal at each index, so
 * a plant wins a tie against the same-index animal, earlier
 * indices win other ties, krill is tested last and loses
 * ties).  Picked entries are zeroed.  Faithful DGROUP quirk:
 * kind/value of an unpicked round are NOT written (only B is
 * set -1), so they keep whatever *out held on entry; count is
 * the number picked. */
void census_foodweb_rank_other_show_one(
    const uint32_t plant_values[32], const uint32_t animal_values[32],
    uint32_t krill_raw, CensusFoodWebOtherRanking *out);

/* Producer 10:0x881e [V]: plant_values[i][a] = leaf[i]
 * proto+0xc6[a], animal_values[i][a] = zoo[i] proto+0xc6[a]
 * (read only when the prey proto is present), krill_raw[a] =
 * _gKrillPredStats[a].  Diet gates: plant candidates need
 * diet_leaf || diet_all, animal candidates diet_meat ||
 * diet_all, krill needs diet_all.  Total sums every gated
 * candidate over present predators (zoo[a] present) plus
 * krill>>2 per present predator under diet_all.  Ranking is
 * eight rounds of strict UNSIGNED max scan over (a, i) in
 * order, plant before animal at each (a, i), krill after the
 * i loop for that a; a candidate already picked in an earlier
 * round (same A, B and kind) is excluded.  All four arrays
 * are fully initialised first (A/B -1, values/kind 0). */
void census_foodweb_rank_show_all(
    const bool zoo_present[32], const bool leaf_present[32],
    bool diet_all, bool diet_leaf, bool diet_meat,
    uint32_t (*plant_values)[32],
    uint32_t (*animal_values)[32],
    const uint32_t krill_raw[32], CensusFoodWebOtherRanking *out);

/* Bar fill width shared by draw helpers 10:0x8112/0x85d0
 * (full = 0x1e) and 10:0x8d90 (full = 0x3e) [V]: 0 when total
 * is 0 or (int32)value > (int32)total; else the signed
 * __aFlmul/__aFldiv result value*full/total, raised to 2 when
 * it is a small non-negative value (hi word 0 and lo < 2 --
 * so a picked zero-value bar still draws 2px; a negative
 * result is kept). */
int census_foodweb_bar_width(uint32_t value, uint32_t total, int full);
/* B tile id by kind [V 10:0x85d0/0x8d90]: 1 plant
 * index*4+0x302, 2 animal (index+0x40)*4, 3 krill 0x21b,
 * other kind -1 (no tile drawn). */
int census_foodweb_other_tile_id(int kind, int index);
/* Overlay: tile at 0x1a1f [V] plus ranked bars inside object
 * 0x1a28 [H geometry: the bar helpers 10:0x8112/0x8318/0x85d0/
 * 0x881e/0x8d90 inside _ProcCensusFoodWeb were not lifted;
 * bars are value/total of the object width, 8 rows]. */
int draw_census_foodweb_overlay(Framebuffer *fb, const WindowDef *window,
                                int origin_x, int origin_y,
                                const CensusFoodWebRanking *ranking,
                                int tile_id,
                                const PanelTileHook *tile_hook,
                                PanelStats *stats);
/* Ranked-bar overlay with the lifted draw helpers (session 13)
 * [V geometry]: show-one draws A tiles at objects 0x1a0f..16
 * with bars growing left from the object (32px area, fill
 * value*30/total, helper 10:0x8112), then B tiles at
 * 0x1a17..1e with bars growing right (helper 10:0x85d0);
 * unpicked tail objects are cleared/outlined with an empty
 * bar area.  Show-all draws A tiles at 0x1a20..27 with a 64px
 * bar area (fill value*62/total) and B tiles at 0x1a17..1e
 * (helper 10:0x8d90); empty ranks fill-outline both objects
 * and the bar area.  Bar area: outline colour 0, fill 8,
 * inset 1, value fill colour 0xb, height 0x12 from the object
 * top.  The selected-species tile at 0x1a1f is drawn when
 * tile_id >= 0 (show-one only in the original).  Returns bars
 * drawn (A + B). */
int draw_census_foodweb_overlay_ranked(
    Framebuffer *fb, const WindowDef *window, int origin_x,
    int origin_y, const CensusFoodWebRanking *ranking,
    const CensusFoodWebOtherRanking *other, int tile_id,
    const PanelTileHook *tile_hook, PanelStats *stats);
/* Diet-button select tail, helper 10:0x8fca (0x45 bytes
 * incl. retf) [V disassembly]: three INDEPENDENT tests in
 * order -- _gWebDietAllDown (14:0xd320) -> _win_MakeObjSelected
 * (0x1a0a), _gWebDietLeafDown (14:0xa93e) -> (0x1a0b),
 * _gWebDietMeatDown (14:0xae04) -> (0x1a0c) -- no unselect,
 * no clip set inside (callers own clip/lock state).  Multiple
 * nonzero flags select multiple buttons (preserved; the proc
 * diet cases normally keep exactly one set).  Call sites
 * [V _ProcCensusFoodWeb decompilation]: the show-all
 * (gWebShowOneDown == 0) presentation tails of the species
 * popup case, the ranked-species case and the common
 * diet/show-mode tail; _UpdateCensusFoodWeb 10:0x7332 inlines
 * the same three tests under show-all; the diet-button cases
 * themselves inline them unconditionally after setting the
 * flags.  census_foodweb_diet_selected_objects is the exact
 * helper: writes the selected object ids in order, returns
 * the count.  census_foodweb_apply_diet_selected is the port
 * presentation form: sets the DrawContext selected override
 * of each diet object to its flag (the port has no persistent
 * per-object selected state, so zero flags must clear a stale
 * override -- the one deliberate difference from 0x8fca,
 * which only ever selects); returns the selected count. */
int census_foodweb_diet_selected_objects(const SimState *sim,
                                         int objects[3]);
int census_foodweb_apply_diet_selected(DrawContext *ctx,
                                       const SimState *sim);

/* ---- Gene pool (win 22) --------------------------------------------
 * _win_DrawCensusGenePoolWindow 10:0xa5f0 [V]: species tile at
 * object 0x160c (disassembly push; decompiler obscured it),
 * nine gene-string rows via helper 10:0x9ab4 (objects
 * 0x1633..0x163b [V pushes]), then _DrawAlleleGraph 10:0xa06e.
 * Allele tile objects are 0x162d..0x1632 and bar objects
 * 0x163c..0x1641 [V: lea si+0x162d loop, ax=i+0x163c loop];
 * bar fill geometry is
 * session 9's draw_allele_bars [V tail]. */
int census_genepool_allele_object(int bar); /* 0..5, else -1 */

/* Session 40: Gene Pool text sources, lifted from disassembly
 * (loader_view, user's SIMLIFEW.EXE; static evidence only, no
 * oracle claim).  _DrawAllGeneStrings 10:0xaa54 feeds each
 * continuous-gene row label object (gene 0: 0x160e, genes
 * 1..8: 0x1611..0x1618) through helper 10:0xa800 with the
 * gCGeneSelAnimal/Plant[gene] byte; the helper switches on
 * that byte (animal 1..23, plant 1..9; out of range draws the
 * object with no format string) and _win_SetObjFormatStr's a
 * WINGALF type-4 string: table 1013 (loaded by
 * _OpenCensusGenePool into ds:0x1ee4), 1011 _gAnGeneStringPtrs,
 * or 1008 _gMiscStringPtrs.  _DrawAlleleStrings 10:0xabe6
 * switches on gDgeneSelAnimal (1..9) / gDgeneSelPlant (1..6)
 * and sets objects 0x162a (discrete-gene header) and
 * 0x162d..0x1632 (allele labels) from tables 1003/1008/1009/
 * 1011/1013/1015/1018 (_gVarStringPtrs, seg14:0xdcae) or
 * DGROUP literal strings at ds:0x1ee8..0x1f19, of which only
 * 0x1ef4/0x1ef6/0x1ef8/0x1efa are non-empty ("1"/"2"/"4"/"8",
 * the numeric-gene allele labels); the rest are empty.
 * ptr is the original _db_LoadStrings ptr index (far-pointer
 * table byte offset / 4).  table == 0 means literal text. */
typedef struct {
    int table;          /* WINGALF type-4 table id, 0 = literal */
    int ptr;            /* original ptr index when table != 0 */
    const char *literal; /* when table == 0 ("" or a digit) */
} CensusGeneString;
/* Continuous-gene row label for a gCGeneSel byte.  False when
 * sel is outside the original switch (object drawn blank). */
bool census_genepool_continuous_string(bool animal, int sel,
                                       CensusGeneString *out);
/* Discrete-gene header + allele labels for a gDgeneSel byte:
 * out[0] = object 0x162a, out[1..6] = objects 0x162d..0x1632.
 * False when sel is outside the original switch. */
bool census_genepool_allele_strings(bool animal, int sel,
                                    CensusGeneString out[7]);
/* Session 41: continuous-gene slice graphs, helper 10:0x9ab4
 * + marker tail 10:0xc0ac, lifted from disassembly (static
 * evidence only, no oracle claim).  Each row object
 * 0x1633..0x163b shows _gGenePoolCBins[row] (seg14:0xd91c,
 * 9 rows x 32 u16 bins, filled by _GetSpeciesGenePool
 * 3:0x6002 per gCGeneSelAnimal/Plant[row]) against the
 * population total ds:0x713a (sum over the shown species of
 * proto+4 minus proto+8, recompute helper 10:0x98ac; the
 * same total feeds title object 0x1604 in
 * _UpdateCensusGenePool 10:0xb7b6).  Data is drawn only when
 * total != 0 and (a species proto is shown or gGeneAllDown).
 * gColorButtonUp == 0 ("Use Colors? Yes", button selected):
 * each bin is a full-height 4px slice of the inset rect,
 * coloured by census_genepool_slice_color.  gColorButtonUp
 * != 0: colour-7 outlines + colour-8 columns, then a black
 * 3px bar of height bin*rect_height/total (min 1 when the
 * bin is non-zero).  The tail then draws a colour-0xd
 * vertical marker at the shown species' prototypical gene
 * value (single-species mode only): x = rect.left +
 * ((value>>1)&0xfc) + 2, y = rect.top..rect.bottom-1.
 * Explanation pictures: _OpenCensusGenePool 10:0xb5ca makes
 * 0x1602 visible / 0x1603 invisible in colour mode and the
 * reverse in monochrome mode. */
typedef struct {
    uint16_t bins[9][32]; /* _gGenePoolCBins rows */
    uint32_t total;       /* ds:0x713a population total */
    bool color;           /* gColorButtonUp == 0 */
    bool data_valid;      /* total != 0 && species-or-all gate */
    bool marker_valid;    /* single species shown */
    uint8_t marker_value[9]; /* prototypical gene byte/row */
} CensusGenePoolSlices;
void CensusGenePoolSlices_init(CensusGenePoolSlices *self);
/* Colour-mode slice colour: index = bin*32/total capped at
 * 31, through the helper's 32-entry local table at
 * [bp-0x3c].  Caller guarantees total != 0. */
uint8_t census_genepool_slice_color(uint32_t bin, uint32_t total);
/* Monochrome bar height: bin*height/total, raised to 1 when
 * bin != 0 but the quotient is 0.  Caller guarantees
 * total != 0. */
int census_genepool_bar_height(uint32_t bin, uint32_t total,
                               int height);
/* Draw the nine slice rows (objects 0x1633..0x163b) plus
 * markers.  Returns rows drawn. */
int draw_census_genepool_slices(Framebuffer *fb,
                                const WindowDef *window,
                                int origin_x, int origin_y,
                                const CensusGenePoolSlices *slices,
                                PanelStats *stats);
int draw_census_genepool_overlay(Framebuffer *fb, const WindowDef *window,
                                 int origin_x, int origin_y, int tile_id,
                                 const uint32_t allele_counts[6],
                                 uint32_t allele_total,
                                 const bool allele_present[6],
                                 const CensusGenePoolSlices *slices,
                                 const PanelTileHook *tile_hook,
                                 PanelStats *stats);

/* ---- Attractor (win 23) --------------------------------------------
 * Session 42 lift (loader_view disassembly, static only):
 * _OpenCensusAttractor 10:0xc85a stores x-is-plant / X species /
 * Y species (ds:0x72e2/e4/e6); _UpdateCensusAttractor 10:0xc962
 * resolves X from _gLeaf (plant) or _gZoo and Y always from
 * _gZoo into _gAttractSpeciesX/Y, then fill helper 10:0xc590,
 * scale helper 10:0xc3e8 and _win_DrawCensusAttractorWindow
 * 10:0xc6f4 (X tile 0x1709, Y tile 0x170a, graph object 0x1703
 * outline + fifths grid, polyline helper 10:0xcd56).
 * Fill: 50 population-ring words per species, oldest first --
 * daily ring proto+0x2b4 with counter byte proto+0x3e1 when
 * _gAttractDaysDown != 0, yearly proto+0x188 / +0x3e0 otherwise;
 * each step pre-increments the counter, wrapping 50 -> 0 [V].
 * Either proto absent: both arrays stay zero [V].
 * Scale: axis label = 0 when max == 0, max+1 when max < 15,
 * else max*11/10 (floor) [V 10:0xc3e8]; labels feed objects
 * 0x170d (X) / 0x170e (Y).  Pixel offset = value * extent /
 * label, extent = rect width-2 (X) / height-2 (Y), via the
 * original scale = extent*512/label then value*scale>>9 [V];
 * the port evaluates that exact integer form.  Points plot at
 * (rect.left+1+px, rect.bottom-1-py), joined by lines; colour
 * changes at points 0,5,...,45 to 3,7,0,2,10,11,9,1,13,5 [V
 * jump table 10:0xce22], matching the authored older->newer
 * legend.  The open-time draw plots 49 points (ds:0x72e0 == 0)
 * and update draws 50; the port's per-frame sync is the update
 * path, so it always plots 50 (documented deviation). */
#define CENSUS_ATTRACTOR_POINTS 50
typedef struct {
    uint32_t x[CENSUS_ATTRACTOR_POINTS]; /* X ring values */
    uint32_t y[CENSUS_ATTRACTOR_POINTS]; /* Y ring values */
    uint32_t x_label;                    /* object 0x170d */
    uint32_t y_label;                    /* object 0x170e */
    bool valid; /* both protos present */
} CensusAttractorData;
void CensusAttractorData_init(CensusAttractorData *self);
/* Axis label for a ring maximum [V 10:0xc3e8]. */
uint32_t census_attractor_axis_label(uint32_t max_value);
/* Colour set at point index (multiple of 5, 0..45); -1 else. */
int census_attractor_point_color(int index);
int draw_census_attractor_overlay(Framebuffer *fb, const WindowDef *window,
                                  int origin_x, int origin_y,
                                  int tile_id_x, int tile_id_y,
                                  const CensusAttractorData *data,
                                  const PanelTileHook *tile_hook,
                                  PanelStats *stats);

/* ---- Mortality (24) / Population (25) ------------------------------
 * Lifted session 43 (disassembly, static only).  Both grids are
 * 8 cols x 4 rows of species tiles with a vertical proportion
 * bar above each tile (bar rect x-1..x+17, y-33..y, outline
 * colour 0, grey inset fill, bar fill inset by 1):
 *  - Population helper 10:0x6ba4 (object 0x1906): col pitch
 *    (right-left)/9, tile x = left+(col+1)*pitch-8; row pitch
 *    ((bottom-top)>>2)-2, tile y = bottom+(row-3)*pitch-24.
 *    Value = (proto+4)-(proto+8) for BOTH kinds, total = sum
 *    over present species; bar height value*33/total, min 3
 *    for a non-zero value, colour 4.  Absent species: empty
 *    tile 5/6 painted over with colour 8.  Selected species
 *    (gPopSelectedSpecies) gets a double colour-0xd tile
 *    outline, others a single colour-0 outline.
 *  - Mortality "Who's Eating Me?" helper 10:0x5f74 (object
 *    0x180c, gMortAllDeathsUp != 0): tile x = left+21+col*29,
 *    same row pitch/y form; animal tiles only, absent = empty
 *    tile 5 left visible.  Value[k] = sum over the shown
 *    species (all of a kind, or the selected one) of
 *    proto+0xc6[k] u32; denominator = sum of value[k] over
 *    present animal species; bar colour 0xb, height
 *    value*33/total with 1..2 raised to 3 and 0 = no bar.
 *    The selected single animal's own bar is skipped.
 *  - Mortality "All Deaths" helper 10:0x61e4 (the default,
 *    gMortAllDeathsUp == 0): cause chart over axis objects
 *    0x180a (front) / 0x180b (back, offset depth).  Data is
 *    5 rotating yearly groups x 6 causes: group g sums the
 *    shown species' proto+0x4e rows starting at row
 *    (proto+0x146 word + 1) mod 5 (word > 4 -> row 0 first),
 *    wrapping.  Each cause is a horizontal bar of length
 *    value*front_width/group_total (min 3 even for zero),
 *    14px tall, cause pitch (front height)/6, group depth
 *    offset (4-g)*((back.right-front.right)>>2), group
 *    colours 0/7/7/15/1.  Latest-group counts feed format
 *    objects 0x181b..0x1820 (cause 5..0); group-5 label
 *    objects are visible only in this mode
 *    (_OpenCensusMortality 10:0x56f6).
 * Recompute producer _win_DrawCensusMortalityWindow+0x3a
 * (10:0x535a) also resets gMortSelectedSpecies to -1 when the
 * selected single species' proto is absent. */
typedef struct {
    uint32_t value[32];
    uint32_t total[32];
    bool present[32];
    bool animal_mode;
    int selected_species; /* -1 none; mortality: skip-bar slot */
    bool mortality_chart; /* All Deaths cause chart vs grid */
    uint32_t cause[5][6]; /* [group][cause], group 4 = latest */
} CensusSpeciesGridData;
void CensusSpeciesGridData_init(CensusSpeciesGridData *self);
/* Bar width proportion: value*width/total, 0 when total==0,
 * clamped to width [V form: __aFlmul/__aFuldiv in helpers]. */
int census_proportion_width(uint32_t value, uint32_t total, int width);
/* Grid bar height value*33/total (0 when total==0); population
 * raises any non-zero value to at least 3, mortality only
 * raises 1..2 (0 stays 0 = no bar) [V helpers above]. */
int census_species_bar_height(uint32_t value, uint32_t total,
                              bool mortality);
/* All Deaths bar length value*width/group_total, min 3 even
 * for a zero value/total [V 10:0x61e4]. */
int census_mortality_cause_length(uint32_t value, uint32_t group_total,
                                  int width);
int draw_census_species_grid_overlay(Framebuffer *fb,
                                     const WindowDef *window,
                                     int origin_x, int origin_y,
                                     CensusWindowKind kind,
                                     const CensusSpeciesGridData *data,
                                     const PanelTileHook *tile_hook,
                                     PanelStats *stats);

/* ---- Evaluation (win 21) -------------------------------------------
 * _UpdateEvaluation 10:0xd9de [V parts]: animal diversity table
 * 14:0xdd94 counted over 4x6 words, plant table 14:0xddd2 over
 * 8x8 (nonzero entries); objects 0x1503..0x1512 visibility/
 * selectable from ds:0x748a.. words; percent change =
 * (score-last_score)*300/last_score (signed, 0 when last==0).
 * The score core (eco score x diversity, DirtyLog64x year
 * factor) is only partly recovered [H]: census_evaluation_score
 * implements the visible arithmetic shape with caller-supplied
 * eco/log factors and must not be treated as 1:1. */
typedef struct {
    int animal_diversity; /* nonzero of 24 */
    int plant_diversity;  /* nonzero of 64 */
    uint32_t score;
    int32_t percent_change; /* vs last score, x300 form [V] */
    bool object_visible[16]; /* 0x1503..0x1512 */
    /* Session 30 item 2: table-1020 label/title text fed by
     * the caller from the user's data (fallbacks without);
     * NULL = omit the line.  Status phrases (ptr45-75) stay
     * remainder: their producer conditions are unlifted. */
    const char *score_label;  /* ptr22 */
    const char *rating_label; /* ptr23 */
    const char *status_label; /* ptr24 */
    const char *rating_title; /* ptr1-21 via rating_ptr */
    /* Session 54 (draw helper 10:0xef70 lifted): status_text
     * is the value after the ptr24 label -- ptr44 when stats
     * recording is off, else ptr65 when no life, else the
     * ds:0x74f6 phrase (producer 10:0xe1be lifted session
     * 55; NULL only before the first update / no table).
     * hint is ptr42, drawn only when life is present; NULL
     * blanks the fourth line exactly as the original. */
    const char *status_text;
    const char *hint; /* ptr42 or NULL */
} CensusEvaluationData;
/* Rating title ptr (1-21), helper 10:0xf2c6 lifted session
 * 54: score thresholds 500/2000/20000/80000/200000/400000;
 * percent change >= 1 -> ptr15-21, <= -3 -> ptr1-7, else
 * (-2..0) -> ptr8-14, ascending with score in each band.
 * (Session 30 had the falling/flat bases swapped, <= -4,
 * and 100000; all three corrected from disassembly.) */
int census_evaluation_rating_ptr(uint32_t score,
                                 int32_t percent_change);
/* Score-trend arrow picture (10:0xef70): percent change
 * >= 1 -> 0x1cc2, <= -3 -> 0x1cc1, else 0 (no picture). */
int census_evaluation_arrow_pic(int32_t percent_change);
void CensusEvaluationData_init(CensusEvaluationData *self);
int census_diversity_nonzero(const int16_t *table, int count);
int32_t census_evaluation_percent_change(uint32_t score,
                                         uint32_t last_score);
/* [H] score = ((4*animal+plant) * eco_score >> 6) combined with
 * log_factor as in the decompiled tail; see .c. */
uint32_t census_evaluation_score(int animal_diversity,
                                 int plant_diversity, uint32_t eco_score,
                                 uint32_t log_factor);
/* Overlay: draw helper 10:0xef70 lifted session 54.  Four
 * 12px-pitch lines inside object 0x1513, font 2, fore colour
 * 4, value areas cleared to colour 8 from label-width+4 to
 * the rect right edge: score value (+ trend arrow picture
 * right-aligned), rating title, status text, hint in colour
 * 13 (blanked when NULL).  No diversity bars: the original
 * draws none. */
int draw_census_evaluation_overlay(Framebuffer *fb, DrawContext *ctx,
                                   const WindowDef *window, int origin_x,
                                   int origin_y,
                                   const CensusEvaluationData *data,
                                   PanelStats *stats);


/* ---- Live slot filling (session 11) --------------------------------
 * _UpdateCensusGraph 10:0x30e8 + filler 10:0x0884 + stat reader
 * 10:0x059c + biomass helper 10:0x3a1c, wired to live state.
 * The caller borrows out the World's pieces: SimState (seg-14
 * graph globals), the 32 zoo/leaf proto pointers (NULL absent),
 * the census-buffer resolver (World's CensusBufferRegistry via
 * census_buffer_resolve) and BioGameState (history ring).
 * Filling is read-only except the original's selected-species
 * fixup: when a slot is not all-down and its selected proto is
 * absent, gGraphMySelectedSpecies* is reset to -1 [V].  The
 * original reads proto[-1] when selected is already -1; the port
 * guards that (documented deviation, same result).  A stale
 * DGROUP label-mode byte survives an empty fill in the original;
 * the port deterministically reports label_mode 3 then. */
typedef struct {
    SimState *state;            /* borrowed, required for graph */
    uint8_t *zoo[32];           /* borrowed protos, NULL absent */
    uint8_t *leaf[32];
    CensusBufferFn census_buffer; /* {fn,ctx}, may be null */
    const BioGameState *bio;    /* borrowed, may be NULL */
} CensusLiveInput;
void CensusLiveInput_init(CensusLiveInput *self);

/* Biomass normalisation (helper 10:0x3a1c) [V, disassembly]:
 * all-down: total = (animal_total>>4) + plant_total;
 *   animal_down: (animal_total<<4)/total
 *   else:        (plant_total<<8)/total
 * single species: (selected<<8)/kind_total.
 * All arithmetic is 32-bit unsigned wrap, __aFuldiv; a zero
 * total yields 0 (the helper branches around the divide).
 * Results are 0..256 for in-range inputs (256 = full scale,
 * matching label_mode 2's plot_height<<1 scale). */
uint32_t census_biomass_normalise_all(uint32_t animal_total,
                                      uint32_t plant_total,
                                      bool animal_down);
uint32_t census_biomass_normalise_single(uint32_t selected,
                                         uint32_t kind_total);

/* Fill one graph slot (0 red, 1 blue, 2 green, 3 yellow) from
 * live state exactly as the filler: sel 14 eco via the lifted
 * _GetEcoScoreDay/Year, sel 13 biomass via the helper above,
 * sel 3..12 stat accumulation (all-down: every species of the
 * chosen kind whose proto+4 != proto+8 [V]; single: the
 * selected species), then signed averaging when label_mode 2.
 * Returns false only for bad arguments. */
bool census_graph_fill_live_slot(CensusLiveInput *input, int slot_index,
                                 CensusGraphSeries *slot);
/* Fill all four slots; returns how many are plotter-visible. */
int census_graph_fill_live_slots(CensusLiveInput *input,
                                 CensusGraphSeries slots[CENSUS_GRAPH_SLOTS]);

/* History view over BioGameState's ring (false when no bio). */
bool census_live_history_view(const CensusLiveInput *input, int scroll,
                              int selected_line, CensusHistoryView *out);
/* Food-web ranking for one species: values are the proto+0xc6
 * u32[32] array (little-endian), zeroed where the zoo proto is
 * absent [V _win_DrawCensusFoodWebWindow].  tile_id (may be
 * NULL) is the 0x1a1f species tile. */
bool census_live_foodweb(const CensusLiveInput *input, int species,
                         bool animal, CensusFoodWebRanking *out,
                         int *tile_id);
/* B ranking from live state (session 13): dispatch exactly as
 * _win_DrawCensusFoodWebWindow 10:0x6f18 [V] -- show-all
 * producer 10:0x881e when gWebSpecies == -1 or
 * gWebShowOneDown == 0, show-one producer 10:0x8318 when
 * gWebAnimalsDown != 0, otherwise produced = false with *out
 * otherwise untouched.  Krill stats come from SimState's
 * _gKrillPredStats word pairs (14:0xb364).  False only for bad
 * arguments (no state).  *out is NOT initialised first: the
 * show-one producer's stale kind/value quirk reads it. */
bool census_live_foodweb_other(const CensusLiveInput *input,
                               CensusFoodWebOtherRanking *out);
/* Population grid data: per-species (proto+4)-(proto+8) for
 * both kinds [V 10:0x6ba4], total = sum over present species. */
bool census_live_population_grid(const CensusLiveInput *input, bool animal,
                                 int selected_species,
                                 CensusSpeciesGridData *out);
/* Population label object 0x1904 value (_win_DrawCensus-
 * PopulationWindow+0x10, 10:0x6594): the selected species'
 * (proto+4)-(proto+8), or the kind total when none is selected
 * or its proto is absent (the original also resets
 * gPopSelectedSpecies then; this helper is pure). */
uint32_t census_live_population_label(const CensusLiveInput *input,
                                      bool animal, int selected_species);
/* Mortality data from gMort* state (recompute 10:0x535a):
 * cause groups + eater values over the shown species (all of
 * gMortAnimalDown's kind when gMortAllDown, else
 * gMortSelectedSpecies), present = animal species present,
 * mortality_chart = gMortAllDeathsUp == 0.  Resets
 * gMortSelectedSpecies to -1 when the selected proto is
 * absent, as the original.  False only for bad arguments. */
bool census_live_mortality(const CensusLiveInput *input,
                           CensusSpeciesGridData *out);
/* Attractor data + tiles from live protos (session 42, above).
 * x_plant selects _gLeaf vs _gZoo for X; Y is always animal.
 * Tile ids follow _win_DrawCensusAttractorWindow: X proto
 * present -> animal tile when proto+0x28/0x2a nonzero else
 * plant tile (species byte proto+0x3e8), absent -> empty 6
 * (plant) / 5 (animal); Y present -> animal tile, absent -> 5.
 * False only for bad arguments; absent species yield zeroed
 * data with valid == false, as the original. */
bool census_live_attractor(const CensusLiveInput *input, bool x_plant,
                           int x_species, int y_species,
                           CensusAttractorData *out, int *tile_x,
                           int *tile_y);

/* ---- _Proc* interaction bodies (session 11) ------------------------
 * Event = the original proc argument block reduced to what the
 * bodies read: object id at +0xc, click x/y at +8/+0xa, the
 * double-click bit (+7 & 0x20) [V population/mortality], plus
 * Ctrl (0x11, graph apply-to-all) / Shift (0x10, attractor)
 * key state and the clicked object's rect where a body calls
 * _win_GetObjRect on it (grid/history hit tests, popup anchor).
 * Presentation (clip/select/redraw of individual objects) is
 * collapsed into result.redraw + hooks; state changes, tutor/
 * help ids, menu resources and navigation are lifted [V] from
 * the decompiled bodies (sizes in notes/session11_census.md).
 * Session 12 lifted the remaining helpers (all seg 10, verified
 * by loader_view disassembly; notes/session12_census.md):
 * 10:0x46ee Ctrl graph-sel apply (752 B, inside the
 * _UpdateCensusGraph span), 10:0xb854 gene-pool continuous-gene
 * row popup (450 B, inside _UpdateCensusGenePool), and the
 * food-web bar helpers 10:0x9010 (1,126 B) / 10:0x9476
 * (1,078 B, inside _ProcCensusFoodWeb).  Their presentation
 * tails (clip/select/group visibility/species box) still
 * collapse into result.redraw + observer hooks. */
typedef struct {
    int object_id;
    int x, y;
    bool double_click;
    bool ctrl_down;
    bool shift_down;
    RectI object_rect; /* clicked object's rect, when known */
    bool has_object_rect;
} CensusProcEvent;
void CensusProcEvent_init(CensusProcEvent *self);

/* ---- Popup bodies (session 13) -------------------------------------
 * Lifted popup logic, modelled as explicit state so MainLoop
 * (coordinator) can render and complete a popup instead of the
 * synchronous hooks above.  When a proc needs a popup and no
 * hook is installed, census_proc_handle begins the popup in
 * CensusProcState.popup, sets result.popup_opened, and applies
 * nothing yet; the coordinator renders from the state, then
 * calls census_popup_choose / census_popup_release_species /
 * census_popup_cancel followed by census_popup_resume, which
 * re-dispatches the pending proc event with a one-shot hook
 * carrying the result, so the original proc continuation
 * (store/redraw/navigate) runs unchanged.  Installed hooks
 * keep the old synchronous behaviour exactly.
 *
 * Menu popup = _ms_PopUpMenuResource 11:0x7308 over
 * _ms_LoadPopUpResource 11:0x6e26 [V]: type-6 payload byte 1
 * is the string count, then Pascal strings; item 0 is the
 * title (not shown), items 1..count-1 are shown with command
 * ids 0xf900|index, a label starting '-' is a separator, the
 * loader prefixes each label with a space, and the checked
 * item is sel when sel != 0.  Before tracking, if count > 0
 * and count < sel (signed char compare) sel is clamped to -1;
 * cancel (TrackPopupMenu returns 0) leaves sel at that
 * possibly-clamped value, a pick stores the index byte.  A
 * failed load (count 0) shows nothing and leaves sel alone.
 * Census menu = _ChooseCensusMenu 5:0x8862 [V]: resource
 * 0x21 over the current index, open only when changed (so a
 * clamp-then-cancel would open index -1 -- preserved).
 * Species popup = _SpeciesSelectPopUp 5:0x8242 + draw
 * _win_DrawSpeciesSelPopUpWindow 5:0x7cfc [V]: window 18,
 * animal grid object 0x1201, plant grid 0x1202, all-animal
 * 0x1203 / all-plant 0x1204 (only when _gSpeciesSelAllEnable),
 * 18px cells, 4 columns.  Release in a grid selects that
 * species (all=0, animal per grid) unless the proto is absent
 * (species = -1, all/animal still written); release on an
 * all object sets all=1 and species = 1 (original quirk, not
 * -1); release elsewhere sets species = -1 and leaves
 * all/animal unchanged.
 * Attractor Y (object 0x1711) is the ONLY _SelectPOrASpecies
 * 5:0xccbe caller in the binary [V disassembly
 * 10:0xcb84..0xcb90: push 1 (animal), push far point, call
 * 5:0xccbe]: a single animal grid in window 0x2e00, grid
 * object 0x2e01, hover-validated against zoo presence, result
 * stored to _gGraphMySelectedSpecies (14:0xd476) even on
 * cancel (-1), graph animal/all globals NOT written.
 * Attractor X (0x1713) by contrast calls the two-grid
 * _SpeciesSelectPopUp 5:0x8242 [V 10:0xcc30..0xcc39] -- the
 * session-13 note that both were single-grid was wrong.
 * Session 15 models the Y popup as single_grid (below).
 * Rendering geometry for the native menu list is
 * reconstructed [H]; the species popup draw uses the lifted
 * icon grid. */
typedef enum {
    CensusPopup_None = 0,
    CensusPopup_Menu,       /* _ms_PopUpMenuResource */
    CensusPopup_Species,    /* _SpeciesSelectPopUp */
    CensusPopup_CensusMenu  /* _ChooseCensusMenu, resource 0x21 */
} CensusPopupKind;

typedef struct {
    CensusPopupKind kind;
    bool open;     /* begun, not yet completed */
    bool finished; /* choose/release/cancel has run */
    bool cancelled;
    bool changed;  /* result differs from the value on entry */
    /* Menu / census menu. */
    int resource;    /* type-6 id (0x21 census, 0x2b/0x2d gene
                        rows, 0x2c/0x2e discrete gene, 0x19/0x28
                        graph sel, ...) */
    int item_count;  /* strings incl. title; -1 = not yet
                        supplied by the coordinator */
    const uint8_t *payload; /* borrowed type-6 payload, or NULL */
    size_t payload_size;
    int sel_in;      /* sel byte on entry */
    int sel;         /* current/result sel (post-clamp) */
    int checked;     /* checked item index, 0 = none; -1
                        after the pre-clamp (original calls
                        CheckMenuItem(0xf8ff), a no-op) [V] */
    int choice;      /* picked index, 0 = cancel/none */
    int hover_choice; /* menu item under the cursor, 0 = none;
                         highlight only -- session 44: hover
                         must not overwrite sel, or releasing
                         outside after hovering outside stored
                         sel 0 verbatim into the gene byte */
    int current_menu_index; /* census menu entry value */
    /* Anchor: clicked object rect / point the popup hangs from
     * (gene-row helper anchors at its anchor object [V]). */
    int anchor_x, anchor_y;
    RectI anchor_rect;
    bool has_anchor_rect;
    RectI rect; /* popup rect once laid out (species [V]
                   formulae; menu [H] list geometry) */
    /* Species popup. */
    bool single_grid; /* _SelectPOrASpecies form (attractor Y) */
    bool single_animal; /* its animal flag (1 at the only
                           caller; 0 = plant grid, dead branch
                           in this binary but lifted) */
    int single_prev_species; /* di in 5:0xccbe: last outlined/
                                absent-validated cell, -1 none;
                                NOT updated on a geometry-invalid
                                sample (preserved quirk) */
    int single_outline_species; /* cell currently outlined
                                   0xd, -1 none */
    bool single_hover_fed; /* coordinator fed hover samples */
    bool all_enable;
    int species;     /* result _gGraphMySelectedSpecies */
    bool animal_down;
    bool all_down;
    int hover_species; /* -1 none */
    bool hover_animal;
    bool hover_all;    /* hovering an all object */
    RectI animal_rect, plant_rect;
    RectI all_animal_rect, all_plant_rect;
    bool has_species_rects;
    /* Pending proc continuation for census_popup_resume. */
    bool pending_valid;
    CensusWindowKind pending_window;
    CensusProcEvent pending_event;
} CensusPopupState;
void CensusPopupState_init(CensusPopupState *self);

/* Begin a menu popup.  item_count < 0 means the coordinator
 * supplies it (or the payload) before rendering via
 * census_popup_set_items; the pre-clamp runs then.  With a
 * known count the clamp/checked state is final immediately;
 * count 0 finishes at once (load failure, sel unchanged). */
void census_popup_menu_begin(CensusPopupState *popup, int resource,
                             int item_count, int sel);
void census_popup_menu_begin_payload(CensusPopupState *popup,
                                     int resource,
                                     const uint8_t *payload,
                                     size_t payload_size, int sel);
void census_popup_set_items(CensusPopupState *popup, int item_count,
                            const uint8_t *payload, size_t payload_size);
/* Item label with the loader's leading space [V], NUL-
 * terminated into buf; returns length written, -1 when the
 * payload/item is unavailable.  Item 0 is the title. */
int census_popup_menu_item(const CensusPopupState *popup, int index,
                           char *buf, size_t cap);
bool census_popup_menu_item_separator(const CensusPopupState *popup,
                                      int index);
/* Complete a menu/census-menu popup: choice 0 (or out of
 * 1..item_count-1) is cancel; otherwise sel = choice. */
void census_popup_choose(CensusPopupState *popup, int choice);
void census_popup_cancel(CensusPopupState *popup);

/* Begin a species popup.  animal_rect/plant_rect are the
 * 0x1201/0x1202 grid rects in framebuffer coords (all rects
 * may be empty when all_enable is false); pass NULL rects for
 * the reconstructed default layout at the anchor [H].  The
 * popup rect follows _SpeciesSelectPopUp's size/clamp
 * formulae [V] against screen_w/screen_h (<= 0 = no clamp).
 * species/animal_down/all_down carry the globals on entry. */
/* Begin the single-grid _SelectPOrASpecies popup [V
 * 5:0xccbe]: window 0x2e00, grid object 0x2e01, 18px cells
 * with a +2 inset in the cell arithmetic, presence-validated
 * hover, 20x20 outline (colour 0xd, width 2) at
 * grid_origin + (col,row)*18.  grid_rect is the 0x2e01 rect
 * in framebuffer coords, or NULL for the reconstructed
 * default at the anchor [H].  animal_down carries the kind;
 * all_down is false and all_enable false.  The original
 * returns an uninitialised local when the button is not held
 * on entry or the window closes mid-poll ([bp-2] read at
 * 5:0xcd60/0xcd03, never written); the port returns -1
 * instead (documented deviation, unreachable in the
 * press-drag-release flow). */
void census_popup_species_begin_single(CensusPopupState *popup,
                                       bool animal, int anchor_x,
                                       int anchor_y,
                                       const RectI *grid_rect,
                                       int screen_w, int screen_h);
void census_popup_species_begin(CensusPopupState *popup,
                                bool all_enable, int anchor_x,
                                int anchor_y, const RectI *animal_rect,
                                const RectI *plant_rect,
                                const RectI *all_animal_rect,
                                const RectI *all_plant_rect,
                                int screen_w, int screen_h,
                                int species, bool animal_down,
                                bool all_down);
/* Hover tracking [V cell arithmetic]: updates hover_* and
 * returns the hovered species or -1.  Presence arrays may be
 * NULL (all present); an absent proto hovers as -1 in the
 * single-grid form but still reports its cell in the
 * two-grid form, matching the two originals.  Single-grid
 * hover is one _SelectPOrASpecies poll sample, including its
 * outline-state quirk: moving to a geometry-invalid point
 * clears the outline but leaves single_prev_species at the
 * old cell, so moving back onto that same cell does NOT
 * redraw the outline (hover still reports the species);
 * moving onto an absent-proto cell resets prev to -1, so
 * returning to a present cell does outline it. */
int census_popup_species_hover(CensusPopupState *popup, int x, int y,
                               const bool *zoo_present,
                               const bool *leaf_present);
int census_species_popup_hover_single(RectI grid_rect, int x, int y,
                                      bool animal,
                                      const bool *zoo_present,
                                      const bool *leaf_present);
/* Release: apply the _SpeciesSelectPopUp result rules [V]
 * and finish.  cancelled = species == -1.  Single-grid: the
 * original returns the last poll sample taken while the
 * button was held, so when hover samples were fed the
 * release coordinates are ignored and hover_species is the
 * result; with no hover fed (press-to-complete coordinators)
 * one sample is taken at the release point [port
 * adaptation, labelled]. */
void census_popup_release_species(CensusPopupState *popup, int x,
                                  int y, const bool *zoo_present,
                                  const bool *leaf_present);

/* Draw the species popup: base window 18 objects (when window
 * is supplied) plus animal/plant icon grids and all-object
 * outlines (colour 0xd hovered, 0 otherwise [V]).  Returns
 * grid cells drawn. */
int draw_census_species_popup(Framebuffer *fb, DrawContext *ctx,
                              const WindowDef *window, int origin_x,
                              int origin_y,
                              const CensusPopupState *popup,
                              const bool *zoo_present,
                              const bool *leaf_present,
                              const PanelTileHook *tile_hook,
                              DrawStats *draw_stats, PanelStats *stats,
                              HitRectVec *hits);
/* Native menu list rendering [H geometry]: lays out
 * popup->rect from the anchor (item height 14, width from the
 * longest label), draws box, checked mark, separators and
 * hover highlight.  census_popup_menu_hit maps a point to a
 * choice index (0 = outside/cancel, separators included as
 * their index -- the coordinator may ignore them). */
int draw_census_menu_popup(Framebuffer *fb, DrawContext *ctx,
                           CensusPopupState *popup, int hover_choice,
                           PanelStats *stats);
int census_popup_menu_hit(const CensusPopupState *popup, int x, int y);
RectI census_popup_menu_item_rect(const CensusPopupState *popup,
                                  int index);

/* State the procs read/write that SimState does not carry:
 * DGROUP history scroll/selected + per-line species bytes
 * (ds:0x72e8/0x7316/0x72ea, filled by _DrawHistoryText),
 * evaluation message values (ds:0x74aa..), food-web ranked
 * indices (ds:0x70ba), and seg-14 globals with no SimState
 * field (generic species-popup results, mortality selection,
 * attractor species indices).  sim is borrowed. */
typedef struct {
    SimState *sim;
    int graph_all_down;       /* _gGraphAllDown 14:0xae0a */
    int graph_animal_down;    /* _gGraphAnimalDown 14:0xdca6 */
    int graph_selected;       /* _gGraphMySelectedSpecies 14:0xd476 */
    bool species_sel_all_enable; /* _gSpeciesSelAllEnable 14:0xdbb8 */
    int mort_selected_species;   /* _gMortSelectedSpecies 14:0xb82e */
    int attract_x_species;    /* ds:0x72e4 */
    bool attract_x_animal;    /* ds:0x72e2; session 12: value is
                                 X-is-plant (_OpenCensusAttractor
                                 arg1 = kind==1 [V]; the attractor
                                 X popup stores !animal_down).
                                 Name kept for compatibility. */
    int attract_y_species;    /* ds:0x72e6 */
    int history_scroll;       /* ds:0x72e8 */
    int history_selected_line; /* ds:0x7316, -1 none */
    uint8_t history_species_by_line[CENSUS_HISTORY_ROWS]; /* ds:0x72ea */
    const uint8_t *history_events; /* 200 bytes, for scroll count */
    int32_t eval_values[18];  /* ds:0x74aa + 4*i */
    int eval_flag_74b0;       /* ds:0x74b0 word */
    /* ds:0x748a + 2*i: _UpdateEvaluation (10:0xdb9a..)
     * passes each word to BOTH _win_SetObjVisibleState and
     * _win_SetObjSelectableState for object 0x1503+i, so a
     * hidden picture is also unselectable (session 53,
     * disassembly-proven).  Init all-true for callers that
     * never feed it; shipped main feeds the real words. */
    bool eval_visible[16];
    int foodweb_rank_index[CENSUS_FOODWEB_TOP]; /* ds:0x70ba i32[8]:
                                                   ranked species A */
    int foodweb_other_index[CENSUS_FOODWEB_TOP]; /* ds:0x70fa i32[8]:
                                                    ranked species B */
    int foodweb_other_kind[CENSUS_FOODWEB_TOP];  /* ds:0x711a i32[8]:
        kind of B: 1 = plant (leaf proto), 3 = no-op category,
        else animal (zoo proto) [V helpers 0x9010/0x9476] */
    int foodweb_proto_species; /* ds:0x70b6 far proto ptr, as
                                  (species, plant) identity; -1 none */
    bool foodweb_proto_plant;
    int num_animal_species;   /* _gNumAnimalSpecies 14:0xba9a */
    int num_plant_species;    /* _gNumPlantSpecies 14:0xbaaa */
    const bool *zoo_present;  /* [32] or NULL = all present */
    const bool *leaf_present;
    /* Session 13: deferred popup state (see popup section).
     * Coordinator-supplied species-popup geometry: grid rects
     * in framebuffer coords and the surface size for the
     * clamp; zero/empty = reconstructed defaults. */
    CensusPopupState popup;
    RectI popup_animal_rect, popup_plant_rect;
    RectI popup_all_animal_rect, popup_all_plant_rect;
    bool popup_has_species_rects;
    int popup_screen_w, popup_screen_h;
} CensusProcState;
void CensusProcState_init(CensusProcState *self, SimState *sim);

/* Popup/menu/presentation hooks; every hook is optional.
 * species_popup mirrors _SpeciesSelectPopUp/_SelectPOrASpecies:
 * it receives the _gSpeciesSelAllEnable value the body set and
 * writes the generic popup globals (species -1 = cancelled).
 * menu_popup mirrors _ms_PopUpMenuResource(resource, &sel):
 * sel is in/out (graph sel byte, or gene-pool discrete-gene
 * byte).  census_menu mirrors _ChooseCensusMenu: returns the
 * chosen menu index (1..7); unchanged = no navigation. */
typedef struct {
    struct { void (*fn)(void *ctx, bool all_enable, int *species,
                        bool *animal_down, bool *all_down); void *ctx; }
        species_popup;
    struct { void (*fn)(void *ctx, int resource, int *sel); void *ctx; }
        menu_popup;
    struct { int (*fn)(void *ctx, int current); void *ctx; } census_menu;
    struct { void (*fn)(void *ctx, int menu_index, int from_win_id);
             void *ctx; } open_census;
    struct { void (*fn)(void *ctx, bool animal, int species); void *ctx; }
        open_species_lab;
    struct { void (*fn)(void *ctx, int species, int kind); void *ctx; }
        set_global_species; /* kind 1 animal, 2 plant [V] */
    struct { void (*fn)(void *ctx, int tutor_id, int arg); void *ctx; }
        tutor;
    struct { void (*fn)(void *ctx, int help_id); void *ctx; } help;
    struct { void (*fn)(void *ctx, int32_t value, int ptr);
             void *ctx; }
        show_message; /* evaluation _ShowMessage(ptr41,
                       * itoa(value), ptr25..40/43, empty):
                       * value + group-phrase ptr index */
    struct { void (*fn)(void *ctx, CensusWindowKind kind); void *ctx; }
        redraw;
    struct { void (*fn)(void *ctx, int group, int index); void *ctx; }
        foodweb_bar; /* observer; helpers 10:0x9010/0x9476 lifted */
    struct { void (*fn)(void *ctx, int gene); void *ctx; }
        genepool_gene; /* observer; helper 10:0xb854 lifted */
    /* Session 13: type-6 payload provider for deferred menu
     * popups; return false when the resource is unavailable
     * (popup then waits for census_popup_set_items).  The
     * payload is borrowed and must outlive the popup. */
    struct { bool (*fn)(void *ctx, int resource,
                        const uint8_t **payload, size_t *size);
             void *ctx; } menu_items;
} CensusProcHooks;
void CensusProcHooks_init(CensusProcHooks *self);

typedef struct {
    bool handled;        /* object id recognised by the body */
    bool redraw;         /* body redraws/updates its window */
    int open_menu_index; /* _OpenCensusWindow index 1..7, 0 none */
    bool close_current;  /* attractor Shift-close [V] */
    bool open_foodweb;   /* attractor -> _OpenCensusFoodWeb [V] */
    int tile_id;         /* history selected tile, -1 none */
    bool has_message;    /* evaluation message value present */
    int32_t message_value;
    int message_ptr;     /* table-1020 group phrase ptr */
    int gene_index;      /* gene-pool row 0..8, -1 none */
    int foodweb_group;   /* 0 = 1a17.., 1 = 1a20.., -1 none */
    int foodweb_index;
    bool open_attractor; /* food-web Ctrl bar -> _OpenCensusAttractor */
    bool attractor_x_plant; /* arg1: B kind == 1 */
    int attractor_x_species; /* arg2: B species, -1 none */
    int attractor_y_species; /* arg3: A species, -1 none */
    bool open_species_lab;   /* grid double-click */
    bool lab_animal;
    int lab_species;         /* -1 none */
    /* Session 13: a deferred popup was begun (state in
     * CensusProcState.popup; snapshot copied here).  Nothing
     * was applied yet; complete + census_popup_resume. */
    bool popup_opened;
    CensusPopupState popup;
} CensusProcResult;
void CensusProcResult_init(CensusProcResult *self);

/* _OpenCensusWindow menu index (1 diversity, 2 food web,
 * 3 gene pool, 4 graph, 5 history, 6 mortality, 7 population
 * [V]) <-> kind; -1 / false when out of range.  Evaluation and
 * attractor have no menu index. */
int census_menu_index_for_kind(CensusWindowKind kind);
bool census_kind_for_menu_index(int menu_index, CensusWindowKind *out);
/* Graph sel -> label string index (ds:0x1e8a table) [V]. */
int census_graph_sel_label_index(uint8_t sel);
/* Grid hit tests [V formulae]: species index or -1.  rect is
 * the grid object rect (0x1906 population / 0x180c mortality);
 * count caps the scan (gNum*Species). */
int census_population_grid_hit(RectI rect, int x, int y, int count);
int census_mortality_grid_hit(RectI rect, int x, int y, int count);

/* Helper 10:0x46ee (752 B) [V]: Ctrl graph-sel apply.  Writes
 * sel (byte) to the red/blue/green sel globals only -- yellow
 * is NOT touched, whichever slot was clicked (original quirk,
 * correcting the session-11 all-four hypothesis).  Per changed
 * slot the original redraws its label object (0x1408/0x1410/
 * 0x1411) in the slot colour (1/4/2) with the sel label string;
 * updates[] (may be NULL) reports those three slots in order.
 * Returns the changed count (the helper's return value, which
 * _ProcCensusGraph uses as its update flag). */
typedef struct {
    int slot;        /* 0 red, 1 blue, 2 green */
    int object_id;   /* label object 0x1408/0x1410/0x1411 */
    int color;       /* 1/4/2 */
    int label_index; /* census_graph_sel_label_index(sel) */
    bool changed;
} CensusGraphSelLabelUpdate;
int census_graph_apply_sel_all(
    SimState *sim, int sel,
    CensusGraphSelLabelUpdate updates[3]);

/* Helper 10:0xb854 (450 B) [V]: gene-pool continuous-gene row.
 * Clicked objects 0x1610 (gene 0) and 0x1621..0x1628 (genes
 * 1..8) call it with (label_obj, anchor_obj, clicked_obj, gene);
 * it popups menu resource 0x2d (animal) / 0x2b (plant) over
 * gCGeneSelAnimal/Plant[gene], stores a changed byte, redraws
 * via helper 10:0xa800(label_obj, sel) + the window tail, and
 * does nothing on an unchanged pick.  census_proc_handle
 * implements that flow through the menu_popup hook; these
 * accessors expose the object triple / resource / byte. */
bool census_genepool_gene_objects(int gene, int *label_obj,
                                  int *anchor_obj, int *clicked_obj);
int census_genepool_gene_menu_resource(bool animal); /* 0x2d/0x2b */
uint8_t *census_genepool_gene_sel_ptr(SimState *sim, bool animal,
                                      int gene); /* NULL bad gene */

/* Helpers 10:0x9010 (group 0, objects 0x1a17..0x1a1e, 1,126 B)
 * and 10:0x9476 (group 1, 0x1a20..0x1a27, 1,078 B) [V]:
 * food-web bar click.  Group 0 selects ranked species B
 * (kind 1 plant / else animal; B==-1 or kind==3 is a no-op);
 * group 1 selects ranked species A as animal and is a no-op
 * unless show-all (gWebShowOneDown==0; A==-1 also no-op).
 * Either sets gWebShowOneDown=1 and the ds:0x70b6 proto
 * identity.  Ctrl in show-all instead opens the attractor on
 * (x=B, y=A) -- kind==3 excluded -- and closes the food web
 * unless Shift is held (Shift polled twice in the original).
 * Presentation tails collapse to result.redraw. */
CensusProcResult census_foodweb_bar_click(CensusProcState *state,
                                          int group, int index,
                                          bool ctrl_down,
                                          bool shift_down);

/* Dispatch one synthetic event to a window's _Proc* body. */
CensusProcResult census_proc_handle(CensusWindowKind kind,
                                    CensusProcState *state,
                                    const CensusProcEvent *event,
                                    const CensusProcHooks *hooks);

/* Complete a deferred popup (session 13): after
 * census_popup_choose / census_popup_release_species /
 * census_popup_cancel on state->popup, re-dispatch the
 * pending proc event with the popup result as a one-shot
 * hook (other hooks forwarded from `hooks`, may be NULL) and
 * return that dispatch's result.  No pending/finished popup
 * returns an empty result. */
CensusProcResult census_popup_resume(CensusProcState *state,
                                     const CensusProcHooks *hooks);


/* ---- Composite dispatch --------------------------------------------
 * All data a census overlay can consume; unused fields ignored
 * per kind.  draw_census_overlay_window draws base objects via
 * draw_window then the kind's overlay.  Diversity delegates to
 * session 9's draw_census_diversity_window.  Returns overlay
 * items drawn (points/rows/bars/cells by kind). */
typedef struct {
    CensusGraphSeries graph_slots[CENSUS_GRAPH_SLOTS];
    uint32_t eco_label_values[6];
    CensusHistoryView history;
    CensusHistoryStringHook history_strings;
    CensusHistorySpeciesHook history_species;
    CensusFoodWebRanking foodweb;
    int foodweb_tile_id;
    int genepool_tile_id;
    uint32_t allele_counts[6];
    uint32_t allele_total;
    bool allele_present[6];
    /* Session 41: continuous-gene slice rows; drawn only when
     * genepool_slices_valid (caller filled from live state). */
    CensusGenePoolSlices genepool_slices;
    bool genepool_slices_valid;
    int attractor_tile_x, attractor_tile_y;
    CensusAttractorData attractor;
    CensusSpeciesGridData species_grid;   /* population */
    CensusSpeciesGridData mortality_grid; /* mortality */
    CensusEvaluationData evaluation;
    const uint32_t *diversity_counts;
    size_t diversity_count_count;
    bool diversity_animal_mode;
    const PanelTileHook *tile_hook;
    /* Session 13: B ranking for the ranked food-web draw;
     * foodweb_other_valid selects it over the session-10
     * reconstructed bars. */
    CensusFoodWebOtherRanking foodweb_other;
    bool foodweb_other_valid;
    /* Session 15: diet-button selected state for the food-web
     * draw (helper 10:0x8fca, above).  Applied by
     * draw_census_overlay_window before the base window draw
     * only when foodweb_diet_valid is set, so existing
     * callers that do not fill the flags keep the authored
     * object state.  Coordinator fills these from
     * gWebDietAllDown/LeafDown/MeatDown. */
    bool foodweb_diet_valid;
    bool foodweb_diet_all_down;
    bool foodweb_diet_leaf_down;
    bool foodweb_diet_meat_down;
} CensusOverlayData;
void CensusOverlayData_init(CensusOverlayData *self);
/* Copy rankings into proc state + overlay data (session 13
 * census data fill): A/B/kind arrays for the bar helpers,
 * overlay A ranking + B ranking for the ranked draw.  Any
 * argument may be NULL.  A show-one-plant ranking
 * (produced = false) leaves B/kind and the overlay B ranking
 * untouched, as the original draw does. */
void census_foodweb_apply_ranking(CensusProcState *state,
                                  CensusOverlayData *overlay,
                                  const CensusFoodWebRanking *ranking,
                                  const CensusFoodWebOtherRanking *other);
int draw_census_overlay_window(Framebuffer *fb, DrawContext *ctx,
                               const WindowDef *window, int origin_x,
                               int origin_y, CensusWindowKind kind,
                               CensusOverlayData *data,
                               DrawStats *draw_stats, PanelStats *stats,
                               HitRectVec *hits);

/* ---- Background census panels (session 13) -------------------------
 * Draw every open census window, background windows first (in
 * the order given) and the foreground window last, so the
 * foreground panel overpaints overlaps -- the multi-window
 * counterpart of MainLoop's single foreground draw.  The
 * original keeps census windows as separate Win16 windows
 * (Shift in _OpenCensusWindow leaves the previous one open
 * [V]); z-order beyond foreground-last is the caller's list
 * order [H].  Per-item data overrides the shared overlay
 * data when non-NULL.  Hit rects append in draw order, so a
 * coordinator hit-tests from the end (foreground first).
 * census_draw_order is the pure ordering half: writes item
 * indices in draw order, returns how many. */
typedef struct {
    CensusWindowKind kind;
    const WindowDef *window;
    int origin_x, origin_y;
    bool foreground;
    CensusOverlayData *data; /* NULL = shared data argument */
} CensusWindowDrawItem;
int census_draw_order(const CensusWindowDrawItem *items, int count,
                      int *order_out, int order_cap);
int draw_census_windows(Framebuffer *fb, DrawContext *ctx,
                        const CensusWindowDrawItem *items, int count,
                        CensusOverlayData *data,
                        DrawStats *draw_stats, PanelStats *stats,
                        HitRectVec *hits);

#endif /* SIMLIFE_CENSUS_GRAPH_H */
