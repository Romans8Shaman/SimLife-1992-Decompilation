/* WINGALF window/object definitions + edit tools + census/graph
 * pure helpers (session 7 slice C).  Bring-your-own-data: window
 * definitions are parsed from the user's own WINGALF.DAT/.NDX at
 * runtime; no original data is bundled or reproduced here.
 *
 * Evidence: _win_LoadWindow/_RepointObjects/_win_ObjAddr/
 * _win_GetObjRect/_win_FindObject/__win_CalcObjElement/_win_Recalc/
 * _win_AutoSize and the _win_MakeObj/SetObjState family, plus
 * notes/wingalf.md for the container.  Nothing is oracle-verified;
 * see notes/ui_save_session7.md for the validation aggregates.
 *
 * C17 conversion: was header-only; implementation moved to
 * ui_windows.c (report for CMake).  Owning out-parameters must be
 * initialised; parse functions leave *out untouched on failure
 * (as the C++ original did). */
#ifndef SIMLIFE_UI_WINDOWS_H
#define SIMLIFE_UI_WINDOWS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "c_util.h"
#include "input_handlers.h"

#ifndef SIMLIFE_SL_SPAN_TYPES
#define SIMLIFE_SL_SPAN_TYPES
typedef struct { const uint8_t *data; size_t size; } SlConstByteSpan;
typedef struct { uint8_t *data; size_t size; } SlByteSpan;
typedef struct { const char *data; size_t size; } SlStringView;
typedef struct { bool has; uint8_t value; } SlOptionalU8;
static inline SlConstByteSpan sl_const_byte_span(const uint8_t *data,
                                                 size_t size) {
    SlConstByteSpan s; s.data = data; s.size = size; return s;
}
static inline SlStringView sl_string_view_n(const char *data, size_t size) {
    SlStringView s; s.data = data; s.size = size; return s;
}
static inline SlStringView sl_string_view(const char *data) {
    return sl_string_view_n(data, data ? strlen(data) : 0);
}
static inline SlOptionalU8 sl_optional_u8_none(void) {
    SlOptionalU8 o; o.has = false; o.value = 0; return o;
}
static inline SlOptionalU8 sl_optional_u8_some(uint8_t value) {
    SlOptionalU8 o; o.has = true; o.value = value; return o;
}
#endif /* SIMLIFE_SL_SPAN_TYPES */

/* ---- Object flag bits (record +0x24 / +0x25) ----------------------
 * +0x24: visible (bit0), selectable (bit1), selected (bit2),
 * auto-toggle (bit3), prox test (bit4), radio (bit5), autosize
 * test (bit6).  Bit7 is unrecovered.
 * +0x25: sel-flash (bit3), hold test (bit4), radio re-click guard
 * (bit2), _win_DrawObjectI bit1 (meaning unrecovered). */
static const uint8_t kFlagVisible = 0x01;
static const uint8_t kFlagSelectable = 0x02;
static const uint8_t kFlagSelected = 0x04;
static const uint8_t kFlagAutoToggle = 0x08;
static const uint8_t kFlagProx = 0x10;
static const uint8_t kFlagRadio = 0x20;
static const uint8_t kFlagAutoSize = 0x40;
static const uint8_t kFlag25RadioGuard = 0x04;
static const uint8_t kFlag25SelFlash = 0x08;
static const uint8_t kFlag25Hold = 0x10;

/* ---- WINGALF type-0 window definitions ----------------------------
 * _win_LoadWindow(id): loads DB object (id>>8, type 0).  Layout:
 * header 0x2c bytes (words 0..3 window rect, word 6 object count,
 * word 7 total record size, word 14 flags, ...), then count far
 * pointers, then object records back to back.  Object: +0x00 rect
 * words, +0x08 coord offsets, +0x10 anchor object ids, +0x18 anchor
 * modes, +0x20 group byte, +0x21 type byte, +0x22 record size word,
 * +0x24/+0x25 flag bytes, +0x26.. type-specific tail (kept verbatim
 * in `tail`). */
typedef struct {
    int index;
    int16_t stored_rect[4];
    int16_t offset[4];
    int16_t anchor[4];
    int16_t mode[4];
    uint8_t group;
    uint8_t type;
    int16_t record_size;
    uint8_t flags24;
    uint8_t flags25;
    SlBytes tail; /* bytes from +0x26 to record end */
    /* _win_Recalc output: client-relative, right/bottom inclusive.
     * Valid after recalc_windows(). */
    int16_t client_rect[4];
    bool rect_resolved;
} ObjectDef;
void ObjectDef_init(ObjectDef *self);
void ObjectDef_free(ObjectDef *self);

typedef struct {
    int index; /* DB index == win_ id >> 8 */
    int16_t header[22];
    struct { ObjectDef *data; size_t size, cap; } objects;
    /* Window rect after Recalc phase 1 (object 0 rect, inset when
     * object 0 type is 0x0f).  Authoring header rect until then. */
    int16_t rect[4];
} WindowDef;
void WindowDef_init(WindowDef *self);
void WindowDef_free(WindowDef *self);

typedef struct {
    struct { WindowDef *data; size_t size, cap; } windows; /* by index */
    int skipped_type0; /* type-0 records that are not windows */
} WingalfWindows;
void WingalfWindows_init(WingalfWindows *self);
void WingalfWindows_free(WingalfWindows *self);
static inline const WindowDef *WingalfWindows_find(
    const WingalfWindows *self, int index) {
    for (size_t i = 0; i < self->windows.size; ++i)
        if (self->windows.data[i].index == index)
            return &self->windows.data[i];
    return NULL;
}
static inline size_t WingalfWindows_object_count(
    const WingalfWindows *self) {
    size_t n = 0;
    for (size_t i = 0; i < self->windows.size; ++i)
        n += self->windows.data[i].objects.size;
    return n;
}

/* Little-endian readers (were ui::detail::rd16/rd32/rds16; also
 * used by ui_draw).  Callers guarantee the bytes are in range. */
static inline uint16_t ui_windows_rd16(SlConstByteSpan b, size_t o) {
    return (uint16_t)(b.data[o] | (b.data[o + 1] << 8));
}
static inline uint32_t ui_windows_rd32(SlConstByteSpan b, size_t o) {
    return (uint32_t)ui_windows_rd16(b, o) |
           ((uint32_t)ui_windows_rd16(b, o + 2) << 16);
}
static inline int16_t ui_windows_rds16(SlConstByteSpan b, size_t o) {
    return (int16_t)ui_windows_rd16(b, o);
}

/* Parse one type-0 payload as a window definition.  Returns false
 * (without touching *out) when it is not a well-formed window. */
bool parse_window_def(int index, SlConstByteSpan payload, WindowDef *out);

/* Parse WINGALF.DAT/.NDX and collect every type-0 window
 * definition.  Container corruption is an error (message in *error
 * when error != NULL); individual non-window type-0 records are
 * counted in skipped_type0.  *out untouched on failure. */
bool parse_wingalf_windows(SlConstByteSpan dat, SlConstByteSpan ndx,
                           WingalfWindows *out, SlString *error);

/* _win_Recalc, both phases, for every window at once (anchors can
 * reference other windows).  Phase 1 iterates to a fixed point from
 * the 0x8000 sentinel; unresolved coords stay sentinel and are
 * reported via rect_resolved == false.  Autosize objects take their
 * size from the stored rect here.  Phase 2 normalises, translates
 * to client coordinates (+2 when framed, +0x12 title offset when
 * header flag bit2 is set or object 1 is a title/gauge type) and
 * makes right/bottom inclusive.  The screen-centring tail is
 * backend work and is not applied. */
void recalc_windows(WingalfWindows *all, bool framed);

/* Register one window's objects with the input handler (client
 * rects, right/bottom made exclusive).  Frame/non-selectable
 * objects are registered invisible unless all_objects is set. */
size_t register_window_objects(GameInputHandler *handler,
                               const WindowDef *w, bool all_objects);

/* ---- Object tail accessors (session 8 slice D) --------------------
 * tail[0] colour-table index, tail[1] selected colour index;
 * tail[2] font id / frame inset / bitmap-id low byte; tail[4..]
 * NUL string for types 5/9/0x0c; tail[8..] format string for types
 * 0x10/0x11/0x12; gauge value word at tail[6..7]. */
int object_color_index(const ObjectDef *o, bool selected);
int object_font_id(const ObjectDef *o);
int object_bitmap_id(const ObjectDef *o, bool selected);
int object_gauge_value(const ObjectDef *o);
/* Inline string for the string-carrying types, or empty; written
 * to initialised out. */
void object_inline_string(const ObjectDef *o, SlString *out);

/* ---- Edit tools (_ProcEditEvent / _ChangeMoist / _ChangeTemp /
 * _ChangeHill) ------------------------------------------------------
 * Terrain tools write the 2x2-quadrant climate fields.  A click
 * applies the centre cell with probability 0x2d/128, then the
 * radius-2 ring at 20% and radius-4 ring at 10%, stepping by 2
 * cells for moist/temp and 1 for hill.  Modifier-key path: centre
 * cell only, deterministic.  Direction pairing (first tool of each
 * ribbon pair raises) is a flagged hypothesis.  RNG is
 * caller-supplied and consumes the world RNG in centre-then-ring
 * order. */
typedef struct {
    SlByteSpan cell_lo;
    SlByteSpan pres; /* cellHi1 */
    int cols;
    int rows;
} EditToolLayers;
static inline void EditToolLayers_init(EditToolLayers *self) {
    self->cell_lo.data = NULL;
    self->cell_lo.size = 0;
    self->pres.data = NULL;
    self->pres.size = 0;
    self->cols = 0;
    self->rows = 0;
}
typedef struct {
    bool (*fn)(void *ctx, int pct);
    void *ctx;
} EditToolPercentHook;
typedef struct {
    uint8_t (*fn)(void *ctx);
    void *ctx;
} EditToolRandomByteHook;
typedef struct {
    EditToolPercentHook percent;        /* _GetPercent(pct) != 0 */
    EditToolRandomByteHook random_byte; /* _Random() */
} EditToolRng;
static inline void EditToolRng_init(EditToolRng *self) {
    self->percent.fn = NULL;
    self->percent.ctx = NULL;
    self->random_byte.fn = NULL;
    self->random_byte.ctx = NULL;
}
typedef enum {
    EditToolResult_Applied,
    EditToolResult_NotTerrainTool,
    EditToolResult_OutOfBounds
} EditToolResult;

static inline bool is_terrain_tool(int tool) {
    return tool == 0x7d1 || tool == 0x7d3 || tool == 0x7d5 ||
           tool == 0x7d7 || tool == 0x7d9 || tool == 0x7db;
}

/* Apply a terrain tool at cell (cx, cy).  `changed` (may be NULL)
 * counts cells whose field actually moved.  Ring geometry: the
 * perimeter of the (2r+1)x(2r+1) block, clipped to the map,
 * visited top row, bottom row, left column, right column. */
EditToolResult apply_terrain_tool(int tool, int cx, int cy,
                                  EditToolLayers *layers,
                                  const EditToolRng *rng, bool modifier,
                                  int *changed);

/* ---- Census / graph data path (pure parts) ------------------------
 * _AllocStatStorage: one 0x44c-byte block per species proto, series
 * pointers at proto+0x148.. in 50-byte strides. */
static const int kStatBlockBytes = 0x44c;
static const int kStatSeriesStride = 50;
typedef struct { int proto_offset; int block_offset; } StatSeriesField;
static const StatSeriesField kStatSeriesFields[16] = {
    {0x148, 0},   {0x14c, 50},  {0x150, 100}, {0x154, 150},
    {0x158, 200}, {0x15c, 250}, {0x160, 300}, {0x180, 350},
    {0x164, 550}, {0x168, 600}, {0x16c, 650}, {0x170, 700},
    {0x174, 750}, {0x178, 800}, {0x17c, 850}, {0x184, 900}};
static inline int stat_ring_slot(int counter) {
    const int s = counter % 50;
    return s < 0 ? s + 50 : s;
}
/* _UpdateCensusGraph species-box fill rule and slot order (1,4,2,0). */
typedef struct { int object_id; int slot_order; } CensusGraphSlot;
static const CensusGraphSlot kCensusGraphSlots[4] = {
    {0x1405, 1}, {0x140d, 4}, {0x140e, 2}, {0x140f, 0}};
static inline bool census_species_box_filled(uint8_t type_byte,
                                             int16_t species_index) {
    return type_byte == 0x0e || species_index != 0;
}
static const int kWinCensusGenePool = 0x1600;   /* kind 22 */
static const int kWinCensusAttractor = 0x1700;  /* kind 23 */
static const int kWinCensusPopulation = 0x1900; /* kind 25 */
static const int kWinCensusFoodWeb = 0x1a00;    /* kind 26 */

/* ---- Tutor/help windows (session 13 slice 7) ----------------------
 * _PopUpHelpWin 11:0x03b8 / _win_DrawTutorWindow 11:0x033e use
 * window 0x2500 with text object 0x2501, image object 0x2502 and
 * message-number object 0x2505; _win_DrawHelpWindow 5:0x8ef2 /
 * _DoHelpText 5:0x8f42 use window 0x1b00 with text object 0x1b01.
 * Both text bodies are WINGALF type-10 records loaded by id
 * (_db_LoadObject(id, 10, ...)); the record text is user data. */
static const int kWinTutorHelp = 0x2500;
static const int kObjTutorText = 0x2501;
static const int kObjTutorImage = 0x2502;
static const int kObjTutorMsgNum = 0x2505;
static const int kWinHelpText = 0x1b00;
static const int kObjHelpText = 0x1b01;
static const int kWingalfTypeTextRecord = 10;

/* Find an object by full object id (window index << 8 | object
 * index) in a parsed window definition, or NULL. */
const ObjectDef *window_def_find_object(const WindowDef *w,
                                        int object_id);

#endif /* SIMLIFE_UI_WINDOWS_H */
