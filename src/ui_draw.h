/* UI drawing layer (session 8 slice D): renders registered WINGALF
 * window objects into a Framebuffer, with hit-rect registration for
 * input dispatch.  Bring-your-own-data: window definitions,
 * win_colors, pictures and fonts are all read from the user's own
 * WINGALF.DAT/.NDX + FONT* files at runtime; nothing original is
 * bundled.
 *
 * Lifted-original logic (WIN_MODULE seg 13 / LIFETUTOR seg 11 /
 * SIMANT seg 12 decompiled bodies): _win_DrawWindow object walk,
 * _win_DrawObjectI type dispatch + colour selection,
 * _win_SetColorFromObj / _win_SetColorNum colour-table indexing,
 * _win_LoadAllWindows win_colors load, WINMAIN _ConvColor pass,
 * _win_DrawButton bevel/face colours + multiline text,
 * _gr_JustifyStrInRect(I) centring formulae,
 * _win_DrawBitMap/_GPutPic/_DoBitmap DIB geometry, _ConvertBitmap
 * planar decode, _Unpack LZSS, _win_DrawGaugeObj value
 * scale/bevel/ticks/thumb ids, _UpdateSpeciesInDashboard strip
 * geometry (12 x 17px slots).
 * Reconstructed / placeholder (labelled at each site): window
 * background fill and title-bar rendering, bevel light/dark
 * assignment, list/slider/custom-area placeholders, format-string
 * value substitution, species-tile placeholder, clock hands.
 * Nothing here is oracle-verified.
 *
 * C17 conversion: was header-only; implementation moved to
 * ui_draw.c (report for CMake).  Owning out-parameters must be
 * initialised (previous contents freed/replaced).  DrawContext is
 * non-const in draw entry points because its picture cache is
 * filled on demand (was a mutable member). */
#ifndef SIMLIFE_UI_DRAW_H
#define SIMLIFE_UI_DRAW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "c_util.h"
#include "font.h"
#include "render.h"
#include "ui_windows.h"

/* Inclusive rectangle in framebuffer pixels (original win_ rects
 * are right/bottom inclusive after _win_Recalc). */
typedef struct {
    int left, top, right, bottom;
} RectI;
static inline void RectI_init(RectI *self) {
    self->left = 0;
    self->top = 0;
    self->right = -1;
    self->bottom = -1;
}
static inline RectI RectI_make(int left, int top, int right, int bottom) {
    RectI r;
    r.left = left;
    r.top = top;
    r.right = right;
    r.bottom = bottom;
    return r;
}
/* Sweep 5: saturating width/height.  right-left+1 overflowed int
 * (UB) for extreme rects; saturation preserves the <=0 empty test
 * and every in-range value. */
static inline int RectI_width(RectI r) {
    const int64_t w = (int64_t)r.right - r.left + 1;
    return w > 2147483647LL ? 2147483647
           : w < -2147483647LL ? -2147483647
                               : (int)w;
}
static inline int RectI_height(RectI r) {
    const int64_t h = (int64_t)r.bottom - r.top + 1;
    return h > 2147483647LL ? 2147483647
           : h < -2147483647LL ? -2147483647
                               : (int)h;
}
static inline bool RectI_empty(RectI r) {
    return RectI_width(r) <= 0 || RectI_height(r) <= 0;
}
static inline bool RectI_contains(RectI r, int x, int y) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}
typedef struct {
    bool has;
    RectI value;
} SlOptionalRectI;
static inline SlOptionalRectI sl_optional_recti_none(void) {
    SlOptionalRectI o;
    o.has = false;
    RectI_init(&o.value);
    return o;
}
static inline SlOptionalRectI sl_optional_recti_some(RectI value) {
    SlOptionalRectI o;
    o.has = true;
    o.value = value;
    return o;
}

/* ---- WINGALF archive (all record types) ---------------------------
 * Container: notes/wingalf.md.  ui_windows.h parses type-0 window
 * definitions; this keeps every record so pictures (type 2),
 * win_colors (type 0 idx 128/129) and strings can be fetched by
 * (index, type) exactly as _db_LoadObject(id, type) does. */
typedef struct {
    int index;
    int type;
    int flags;
    size_t offset; /* payload offset inside dat */
    size_t size;
} ArchiveRecord;
static inline void ArchiveRecord_init(ArchiveRecord *self) {
    memset(self, 0, sizeof *self);
}
typedef struct {
    SlBytes dat;
    struct { ArchiveRecord *data; size_t size, cap; } records;
} WingalfArchive;
void WingalfArchive_init(WingalfArchive *self);
void WingalfArchive_free(WingalfArchive *self);
static inline const ArchiveRecord *WingalfArchive_find(
    const WingalfArchive *self, int index, int type) {
    for (size_t i = 0; i < self->records.size; ++i) {
        const ArchiveRecord *r = &self->records.data[i];
        if (r->index == index && r->type == type) return r;
    }
    return NULL;
}
static inline SlConstByteSpan WingalfArchive_payload(
    const WingalfArchive *self, const ArchiveRecord *r) {
    return sl_const_byte_span(self->dat.data + r->offset, r->size);
}
/* False when absent; flags may be NULL. */
static inline bool WingalfArchive_find_payload(
    const WingalfArchive *self, int index, int type, int *flags,
    SlConstByteSpan *out) {
    const ArchiveRecord *r = WingalfArchive_find(self, index, type);
    if (!r) return false;
    if (flags) *flags = r->flags;
    *out = WingalfArchive_payload(self, r);
    return true;
}

/* dat is stolen (moved) in all cases: on return *dat is empty and
 * must not be freed by the caller, matching the C++ by-value
 * parameter.  *out untouched on failure. */
bool parse_wingalf_archive(SlBytes *dat, SlConstByteSpan ndx,
                           WingalfArchive *out, SlString *error);

/* _Unpack 12:0x90ae LZSS (notes/wingalf.md): 4096-byte ring
 * initialised to 0x20, write pos 0xFEE, flag byte LSB-first.
 * False on truncated input (*out left empty). */
bool lzss_unpack(SlConstByteSpan src, size_t out_size, SlBytes *out);

/* ---- Pictures (WINGALF type 2) ------------------------------------
 * Header 12 bytes: +0 type word (0 picture, 3 mask picture), +2
 * depth byte (0x84 = raw 4bpp DIB-order, 0x04 = Mac planar, low
 * nibble 1 = mono), +3 mask/transparent colour index, +4 total
 * size, +6 zero / 0xffff, +8 width, +10 height.  Pixel data at +12.
 * Decoded to top-down palette indices.  Packed records (flags 0x05)
 * are u16 unpacked size + LZSS stream. */
typedef struct {
    int type;
    uint8_t depth_byte;
    uint8_t byte3;
    int width;
    int height;
    SlBytes pixels; /* width*height, top-down */
} Picture;
void Picture_init(Picture *self);
void Picture_free(Picture *self);
static inline bool Picture_empty(const Picture *self) {
    return self->width <= 0 || self->height <= 0;
}
/* False on malformed input (*out left empty). */
bool decode_picture(SlConstByteSpan payload, int record_flags,
                    Picture *out);
bool load_picture(const WingalfArchive *archive, int index, Picture *out);

/* Blit with framebuffer clipping and an optional clip rect /
 * transparent index.  Returns pixels written. */
int blit_picture(Framebuffer *fb, const Picture *pic, int dst_x, int dst_y,
                 SlOptionalRectI clip, SlOptionalU8 transparent);

/* ---- win_colors ----------------------------------------------------
 * 6-byte entries from type-0 index 129 (count = word 1 of index
 * 128; disc: 25 entries).  Entry: [0] fg, [1] fg copy, [2] bg
 * (mono-depth), [3] bg (colour), [4..5] pattern words.  Default is
 * the depth-10 colour path after the _ConvColor remap. */
typedef struct {
    uint8_t fg;
    uint8_t bg;
    uint8_t raw[6];
} ColorEntry;
static inline void ColorEntry_init(ColorEntry *self) {
    self->fg = 0;
    self->bg = 8;
    memset(self->raw, 0, sizeof self->raw);
}
typedef struct {
    struct { ColorEntry *data; size_t size, cap; } entries;
    bool converted;
} WinColors;
void WinColors_init(WinColors *self);
void WinColors_free(WinColors *self);
static inline ColorEntry WinColors_get(const WinColors *self, int index) {
    ColorEntry fallback;
    ColorEntry_init(&fallback);
    if (index < 0 || index >= (int)self->entries.size) return fallback;
    return self->entries.data[index];
}
void parse_win_colors(const WingalfArchive *archive,
                      bool convert_mac_palette, WinColors *out);

/* ---- Fonts ---------------------------------------------------------
 * _font_SetFont: 0 = Gaia big (FONTRES.FON 8x14), 1 = Gaia small
 * (8x8), 2..8 = NFNT slots FONT1..FONT7 with the quirk that FONT7
 * overwrites the FONT6 slot (id 7 -> FONT7, id 8 -> unset).
 * Out-of-range becomes 2. */
typedef struct {
    struct { bool has; FonFace value; } gaia_big;
    struct { bool has; FonFace value; } gaia_small;
    struct { bool has; NfntFont value; } nfnt[7]; /* FONT1..7 */
} UiFonts;
void UiFonts_init(UiFonts *self);
void UiFonts_free(UiFonts *self);
static inline int UiFonts_loaded_count(const UiFonts *self) {
    int n = (self->gaia_big.has ? 1 : 0) + (self->gaia_small.has ? 1 : 0);
    for (int i = 0; i < 7; ++i) n += self->nfnt[i].has ? 1 : 0;
    return n;
}
/* dir is a filesystem path (was std::filesystem::path). */
void load_ui_fonts(const char *dir, UiFonts *out);

/* Resolved font for an object font id; exactly one pointer set, or
 * none when that font was not loaded (caller falls back).  Pointers
 * borrow from the UiFonts and are invalidated by freeing/reloading
 * it. */
typedef struct {
    const FonFace *fon;
    const NfntFont *nfnt;
    bool embedded; /* session 24 port-authored fallback font */
    int height;
} ResolvedFont;
static inline void ResolvedFont_init(ResolvedFont *self) {
    self->fon = NULL;
    self->nfnt = NULL;
    self->embedded = false;
    self->height = 0;
}
static inline bool ResolvedFont_ok(const ResolvedFont *self) {
    return self->fon || self->nfnt || self->embedded;
}
/* The always-available readable fallback (no user font data). */
static inline ResolvedFont embedded_font(void) {
    ResolvedFont r;
    ResolvedFont_init(&r);
    r.embedded = true;
    r.height = EMBEDDED_FONT_CHAR_HEIGHT;
    return r;
}
ResolvedFont resolve_font(const UiFonts *fonts, int font_id);
int text_width(const ResolvedFont *f, SlStringView text);

/* Draw text clipped to clip.  Returns advance width.  A NULL or
 * unresolved font draws with the embedded readable fallback
 * (session 24; formerly placeholder bars). */
int draw_text_clipped(Framebuffer *fb, RectI clip, int x, int y,
                      SlStringView text, const ResolvedFont *f, uint8_t fg,
                      SlOptionalU8 bg);

/* _gr_JustifyStrInRect + _gr_JustifyStrInRectI mode 0 (centred):
 * literal "\n" becomes a line break, lines centred horizontally
 * and the block vertically. */
int draw_text_justified(Framebuffer *fb, RectI rect, SlStringView text,
                        const ResolvedFont *f, uint8_t fg, SlOptionalU8 bg);

/* ---- Drawing context / stats / hit rects --------------------------- */
typedef struct {
    int windows_drawn;
    int objects_seen;
    int objects_visible;
    int objects_drawn;
    int objects_skipped_invisible;
    int text_drawn;
    int text_placeholder;
    int bitmaps_drawn;
    int bitmaps_missing;
    int buttons_drawn;
    int gauges_drawn;
    int frames_drawn;
    int fills_drawn;
    int custom_areas;
    int placeholders; /* list/slider/unknown types */
    int hit_rects;
    /* Sorted array (was std::map<int, int>). */
    struct {
        struct { int key; int value; } *data;
        size_t size, cap;
    } drawn_by_type;
} DrawStats;
void DrawStats_init(DrawStats *self);
void DrawStats_free(DrawStats *self);
static inline int DrawStats_drawn_by_type(const DrawStats *self, int type) {
    for (size_t i = 0; i < self->drawn_by_type.size; ++i) {
        if (self->drawn_by_type.data[i].key == type)
            return self->drawn_by_type.data[i].value;
        if (self->drawn_by_type.data[i].key > type) break;
    }
    return 0;
}

typedef struct {
    int id; /* (window index << 8) | object index */
    int window_index;
    int object_index;
    RectI rect; /* framebuffer coords, inclusive */
    int type;
    uint8_t flags24;
    uint8_t flags25;
    int group;
    bool selected;
} HitRect;
static inline void HitRect_init(HitRect *self) {
    memset(self, 0, sizeof *self);
    RectI_init(&self->rect);
}
static inline bool HitRect_selectable(const HitRect *self) {
    return (self->flags24 & kFlagSelectable) != 0;
}
typedef struct { HitRect *data; size_t size, cap; } HitRectVec;
static inline void HitRectVec_init(HitRectVec *self) { SL_VEC_INIT(*self); }
static inline void HitRectVec_free(HitRectVec *self) { SL_VEC_FREE(*self); }

typedef struct {
    void (*fn)(void *ctx, Framebuffer *fb, int object_id, RectI rect);
    void *ctx;
} UiDrawCustomDrawHook;

typedef struct {
    /* Runtime values for type 0x10/0x11/0x12 format objects, by
     * object id (sorted array; was std::map<int, std::string>). */
    struct {
        struct { int key; SlString value; } *data;
        size_t size, cap;
    } text_overrides;
    /* Gauge values by object id (default: tail value word). */
    struct {
        struct { int key; int value; } *data;
        size_t size, cap;
    } gauge_values;
    /* Session 59: gauge colour overrides by object id
     * (_win_SetObjColor 13:0x3aaa writes the unselected
     * colour index tail[0]; the Variables draw body
     * recolours health/food/water/age by threshold).
     * Value is a WinColors table index, not a palette
     * index.  Applied only when not selected. */
    struct {
        struct { int key; int value; } *data;
        size_t size, cap;
    } gauge_color_overrides;
    /* Session 59: Variables threshold-marker strip
     * (helper 9:0x6f22): marker bitmaps 7365 (hi) and
     * 7366 (lo) above the gauge at hi/max and lo/max.
     * A zero threshold draws no marker; both zero draws
     * no strip. */
    struct {
        struct { int key; int hi; int lo; int max; } *data;
        size_t size, cap;
    } gauge_markers;
    /* Selected-state overrides by object id. */
    struct {
        struct { int key; bool value; } *data;
        size_t size, cap;
    } selected_overrides;
    /* Session 41: visibility overrides by object id
     * (_win_MakeObjVisible/_win_MakeObjInvisible), e.g. the
     * Gene Pool explanation pictures 0x1602/0x1603. */
    struct {
        struct { int key; bool value; } *data;
        size_t size, cap;
    } visible_overrides;
    /* Session 29 item 5: bitmap picture overrides by object
     * id (_win_SetObjBitmap); value -1 hides the bitmap
     * (_win_MakeObjInvisible). */
    struct {
        struct { int key; int value; } *data;
        size_t size, cap;
    } bitmap_overrides;
    /* Session 29 item 6: text foreground colour overrides by
     * object id (the original sets _PmForeColor around some
     * _win_SetObjText draws, e.g. ClimateLab peak labels in
     * colour 0xd). */
    struct {
        struct { int key; int value; } *data;
        size_t size, cap;
    } text_color_overrides;
    /* Custom-area (type 1) hook: map/edit/dashboard surfaces. */
    UiDrawCustomDrawHook custom_draw;
    bool fill_window_background; /* reconstructed erase */
    bool draw_title_bar;         /* reconstructed (OS title) */
    bool show_scroll_thumb;      /* reconstructed indicator */
} DrawOptions;
void DrawOptions_init(DrawOptions *self);
void DrawOptions_free(DrawOptions *self);
/* Map-style setters (were direct std::map assignments). */
void DrawOptions_set_text_override(DrawOptions *self, int object_id,
                                   const char *text);
void DrawOptions_set_gauge_value(DrawOptions *self, int object_id,
                                 int value);
void DrawOptions_set_gauge_color(DrawOptions *self, int object_id,
                                 int color_index);
void DrawOptions_set_gauge_markers(DrawOptions *self, int object_id,
                                   int hi, int lo, int max);
/* Variables gauge threshold colours (draw body
 * 9:0x746c, _win_SetObjColor index): health/food/water
 * value > hi -> 16 (green), value <= lo -> 10 (dark
 * red), else 4 (yellow).  Boundaries exact: v==hi -> 4,
 * v==lo -> 10. */
static inline int variables_gauge_color(int value, int lo,
                                        int hi) {
    if (value > hi) return 16;
    if (value <= lo) return 10;
    return 4;
}
/* Age gauge: age < fertile -> 16, age < old -> 4, else
 * 10 (age==fertile -> 4, age==old -> 10). */
static inline int variables_age_gauge_color(int age, int fertile,
                                            int old) {
    if (age < fertile) return 16;
    if (age < old) return 4;
    return 10;
}
/* _GetStatusString temperature bits (9:0x72bf..0x72e7):
 * temp = ((cellLo[base|1] & 0x38) >> 3) +
 * _gShiftedTempFactor, unclamped; temp > 5 sets mask bit
 * 11, temp < 2 sets bit 12, else neither.  Returns the
 * bit to set, or -1. */
static inline int status_temperature_bit(int temp) {
    if (temp > 5) return 11;
    if (temp < 2) return 12;
    return -1;
}

void DrawOptions_set_selected_override(DrawOptions *self, int object_id,
                                       bool selected);
void DrawOptions_set_visible_override(DrawOptions *self, int object_id,
                                      bool visible);
/* Visible override for object_id: 1 visible, 0 invisible,
 * -1 = no override (session 44 group-5 redraw). */
int DrawOptions_visible_override(const DrawOptions *self,
                                 int object_id);
void DrawOptions_set_bitmap_override(DrawOptions *self, int object_id,
                                     int picture_id);
void DrawOptions_set_text_color_override(DrawOptions *self,
                                         int object_id, int color);
/* Picture id override for object_id, -1 = hide, -2 = none. */
int DrawOptions_bitmap_override(const DrawOptions *self,
                                int object_id);
/* Session 26: clear per-frame live overrides (text/gauge/selected)
 * before repopulating from sim state; hooks/flags are kept. */
void DrawOptions_clear_overrides(DrawOptions *self);

typedef struct {
    const WingalfArchive *archive; /* not owned */
    WinColors colors;
    UiFonts fonts;
    DrawOptions options;
    /* Picture cache (decoded on demand); sorted array of optional
     * Picture (was std::map<int, std::optional<Picture>>). */
    struct {
        struct {
            int key;
            struct { bool has; Picture value; } value;
        } *data;
        size_t size, cap;
    } picture_cache;
} DrawContext;
void DrawContext_init(DrawContext *self);
void DrawContext_free(DrawContext *self);
/* Cached picture or NULL.  Returned pointer is invalidated by
 * freeing the context or inserting another cache entry. */
const Picture *DrawContext_picture(DrawContext *self, int index);

/* Draw one object (_win_DrawObjectI dispatch).  rect is the
 * object's framebuffer rect (inclusive).  Returns true when the
 * type has a drawing case.  stats may be NULL. */
bool draw_object(Framebuffer *fb, DrawContext *ctx, const WindowDef *window,
                 const ObjectDef *obj, RectI rect, DrawStats *stats);

/* Draw one window (_win_DrawWindow walk) at framebuffer origin
 * (origin_x, origin_y) = window client origin.  Hit rects for every
 * visible object are appended when hits is non-null. */
void draw_window(Framebuffer *fb, DrawContext *ctx, const WindowDef *window,
                 int origin_x, int origin_y, DrawStats *stats,
                 HitRectVec *hits);

/* Register drawn hit rects with the input handler.  Only
 * selectable objects are hit-testable unless all_objects. */
size_t register_drawn_objects(GameInputHandler *handler,
                              const HitRectVec *hits, bool all_objects);

/* ---- Dashboard species strip ---------------------------------------
 * _UpdateSpeciesInDashboard: 12 slots at 17px pitch, 16x16 tile at
 * slot+1, selected slot outlined in colour 0xd with a 2px box. */
typedef struct {
    SlString name;
    uint8_t color;
    bool present;
    int picture_id;
    int tile_id; /* session 26: tile-bank icon, -1 none */
    bool display_on; /* ON/OFF caption under the strip icon */
} SpeciesSlot;
/* Session 26: tile-bank icon painter for the dashboard strip
 * (returns false when the tile is unavailable). */
typedef struct {
    bool (*fn)(void *ctx, Framebuffer *fb, int tile_id, int x, int y);
    void *ctx;
} UiTileDrawHook;
void SpeciesSlot_init(SpeciesSlot *self);
void SpeciesSlot_free(SpeciesSlot *self);
static const int kDashboardSlots = 12;
static const int kDashboardPitch = 17;

/* species is an array of species_count slots.  stats/hits may be
 * NULL. */
void draw_dashboard_species_strip(Framebuffer *fb, DrawContext *ctx,
                                  RectI strip, const SpeciesSlot *species,
                                  size_t species_count, int scroll_offset,
                                  int selected_index, DrawStats *stats,
                                  HitRectVec *hits, int hit_id_base);
void draw_dashboard_species_strip_ex(Framebuffer *fb, DrawContext *ctx,
                                     RectI strip,
                                     const SpeciesSlot *species,
                                     size_t species_count,
                                     int scroll_offset, int selected_index,
                                     DrawStats *stats, HitRectVec *hits,
                                     int hit_id_base,
                                     const UiTileDrawHook *tile_draw);

/* Vertical species scroll list (species-lab style; reconstructed
 * layout, same slot/tile rules as the dashboard strip). */
void draw_species_scroll_list(Framebuffer *fb, DrawContext *ctx, RectI area,
                              const SpeciesSlot *species,
                              size_t species_count, int scroll_offset,
                              int selected_index, int row_height,
                              DrawStats *stats, HitRectVec *hits,
                              int hit_id_base);

/* ---- Main screen composite -----------------------------------------
 * Map mode: map window (1) + map ribbon (3); edit mode: edit
 * window (0) + edit ribbon (4).  Windows placed at their authoring
 * rect origin; dashboard strip drawn into the ribbon strip object
 * and the ribbon clock picture (0x1cb2) into the clock object when
 * present.  Clock hands are not drawn yet. */
typedef enum { MainMode_Map, MainMode_Edit } MainMode;
typedef struct {
    MainMode mode;
    struct { SpeciesSlot *data; size_t size, cap; } species;
    int species_scroll;
    int species_selected;
    uint8_t background;
    /* Session 26 live dashboard values (format objects). */
    bool have_clock;
    int tick, day, year;
    int clock_permille; /* time of day 0..1000 for clock hands */
    int season_quarter; /* _gTheSeason >> 6, 0..3 (session 29
                           item 5: season picture 7340+q) */
    SlString species_name; /* dropdown selected name */
    SlString species_kind; /* Plant/Animal line above name */
    SlString species_info; /* info box under TICK/DAY/YEAR */
    int species_version;
    UiTileDrawHook tile_draw;
} MainScreenOptions;
void MainScreenOptions_init(MainScreenOptions *self);
void MainScreenOptions_free(MainScreenOptions *self);

void draw_main_screen(Framebuffer *fb, DrawContext *ctx,
                      const WingalfWindows *windows,
                      const MainScreenOptions *opts, DrawStats *stats,
                      HitRectVec *hits);
/* Session 25: same composite offset by (origin_x, origin_y) so
 * the menu bar can sit above the dashboard in the main surface.
 * Does not clear; caller paints the workspace background. */
void draw_main_screen_at(Framebuffer *fb, DrawContext *ctx,
                         const WingalfWindows *windows,
                         const MainScreenOptions *opts,
                         DrawStats *stats, HitRectVec *hits,
                         int origin_x, int origin_y);

#endif /* SIMLIFE_UI_DRAW_H */
