/* Software rendering slice for the SimLife native port (session 4).
 * Decoupled from the simulation core: consumes a plain GridView of
 * palette indices.  Framebuffer: 8-bit palette indices, row-major,
 * origin top-left.  Palette values are lifted constants (session 5
 * slice C, notes/map_rendering.md): _rgb 14:0x08fc and _egargb
 * 14:0x08bc, the two 16-colour tables _InitPalette 12:0x0388 builds
 * the logical palette from; map-cell colours are indices 0..15.
 *
 * C17 conversion: owning results go through out-parameters, which
 * must be initialised (Type_init or zeroed) before the call; the
 * callee frees/replaces previous contents, the caller owns the
 * result and frees it with Type_free. */
#ifndef SIMLIFE_RENDER_H
#define SIMLIFE_RENDER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "c_util.h"

/* Shared span / string-view / optional types.  Ideally these live in
 * c_util.h; defined here (and identically, behind the same guard, in
 * menu_model.h / dialog_render.h / ui_windows.h) because c_util.h is
 * outside this slice's ownership. */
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

typedef struct { uint8_t r, g, b; } Rgb;
static inline bool Rgb_equal(Rgb a, Rgb b) {
    return a.r == b.r && a.g == b.g && a.b == b.b;
}
static inline void Rgb_init(Rgb *self) { self->r = self->g = self->b = 0; }

/* 256-entry palette for PPM output (was std::array<Rgb, 256>). */
typedef struct { Rgb entries[256]; } Palette;
static inline void Palette_init(Palette *self) {
    memset(self->entries, 0, sizeof self->entries);
}

/* Owning vector of Rgb (was std::vector<Rgb>). */
typedef struct { Rgb *data; size_t size, cap; } RgbVec;
static inline void RgbVec_init(RgbVec *self) { SL_VEC_INIT(*self); }
static inline void RgbVec_free(RgbVec *self) { SL_VEC_FREE(*self); }

/* The two lifted 16-colour tables: _rgb (Windows palette, map
 * indices 0..15) and _egargb (EGA/VGA palette).  Writes 16 entries. */
void windows_rgb16(Rgb out[16]);
void ega_rgb16(Rgb out[16]);

/* _InitPalette 12:0x0388 logical-palette construction, pure function
 * of display colour count and the RC_PALETTE capability bit:
 *  - num_colors <= 20 or no RC_PALETTE: 16 entries, _rgb[0..15].
 *  - otherwise num_colors-20 entries: filled cycling _rgb[i % 15],
 *    then 0..15 overwritten with _rgb, last 16 with _rgb reversed,
 *    and (when > 31 entries) 16..31 with _egargb and N-32..N-17 with
 *    _egargb reversed.  _SetUpPalette 12:0x00ba is the device-facing
 *    wrapper; only this entry construction is reproduced. */
void init_palette_entries(int num_colors, bool rc_palette, RgbVec *out);

/* 256-colour display palette: init_palette_entries(256, true) (236
 * entries) padded to 256 by cycling _rgb; padding is not original
 * data and no map colour uses it. */
void default_palette(Palette *out);

/* 8-bit indexed software framebuffer; all drawing clipped.
 * Fields were width_/height_/pixels_ in C++. */
typedef struct Framebuffer {
    int width;
    int height;
    SlBytes pixels;
} Framebuffer;

/* width/height <= 0 yields an empty (0x0) framebuffer.  Fresh-init:
 * self is uninitialised (or freed) storage; init does not free a
 * previous pixel buffer, so free a live framebuffer before re-init. */
void Framebuffer_init(Framebuffer *self, int width, int height,
                      uint8_t clear_index);
void Framebuffer_free(Framebuffer *self);
static inline int Framebuffer_width(const Framebuffer *self) { return self->width; }
static inline int Framebuffer_height(const Framebuffer *self) { return self->height; }
static inline const SlBytes *Framebuffer_pixels(const Framebuffer *self) {
    return &self->pixels;
}
/* Heap copy / release (platform WM_PAINT repaint cache). */
Framebuffer *Framebuffer_clone(const Framebuffer *self);
void Framebuffer_destroy(Framebuffer *self);
static inline bool Framebuffer_empty(const Framebuffer *self) {
    return self->pixels.size == 0;
}
/* Mutable access for bulk renderers; size width*height, row-major,
 * stride == width. */
static inline uint8_t *Framebuffer_pixels_mutable(Framebuffer *self) {
    return self->pixels.data;
}
void Framebuffer_clear(Framebuffer *self, uint8_t index);
bool Framebuffer_set_pixel(Framebuffer *self, int x, int y, uint8_t index);
/* False (and *out untouched) when out of bounds. */
bool Framebuffer_get_pixel(const Framebuffer *self, int x, int y,
                           uint8_t *out);
/* Clipped filled rectangle; non-positive w/h is a no-op. */
void Framebuffer_fill_rect(Framebuffer *self, int x, int y, int w, int h,
                           uint8_t index);
/* FNV-1a 64-bit over width/height (4 bytes LE each) then every
 * palette index row-major; frame identity for headless tests. */
uint64_t Framebuffer_checksum(const Framebuffer *self);
/* Binary PPM (P6, maxval 255) bytes through palette; write_ppm
 * returns false on any I/O error including an empty framebuffer. */
void Framebuffer_ppm_bytes(const Framebuffer *self, const Palette *palette,
                           SlBytes *out);
bool Framebuffer_write_ppm(const Framebuffer *self, const char *path,
                           const Palette *palette);
/* As above, with the OS reason in *error (initialised by
 * caller) on failure.  The write is atomic: a disk-full
 * cannot truncate an existing PPM. */
bool Framebuffer_write_ppm_err(const Framebuffer *self,
                               const char *path,
                               const Palette *palette,
                               SlString *error);

/* Rectangular grid of palette indices to draw as solid cells.
 * cells row-major cols*rows; cell_count is the caller's actual
 * buffer length so a short buffer is truncated, not over-read. */
typedef struct {
    int cols, rows;
    const uint8_t *cells;
    size_t cell_count;
    int cell_w, cell_h;
    int origin_x, origin_y;
} GridView;
static inline void GridView_init(GridView *self) {
    self->cols = 0; self->rows = 0; self->cells = NULL;
    self->cell_count = 0; self->cell_w = 8; self->cell_h = 8;
    self->origin_x = 0; self->origin_y = 0;
}

/* Draw every cell of grid into fb; returns cells whose rectangle
 * intersected the framebuffer.  Invalid views draw nothing, return 0. */
int draw_grid(Framebuffer *fb, const GridView *grid);

/* One map cell's checkerboard dither (_DrawMapCellx2/x4/x8; zoom 1
 * picks by (col+row) parity).  colors1/colors2 are raw
 * _gMapCellColors bytes from get_map_colors (lifemap.h); only low
 * nibbles used.  Prefixed render_ because lifemap.h also exports a
 * draw_map_cell with a different signature. */
void render_draw_map_cell(Framebuffer *fb, int col, int row, int zoom,
                          uint8_t colors1, uint8_t colors2, int origin_x,
                          int origin_y);

/* Deterministic synthetic pattern for smoke tests/demos only -- NOT
 * simulation data (xorshift32 over checkerboard base, indices
 * 1..15).  Non-positive dimensions yield an empty buffer. */
void make_synthetic_grid(int cols, int rows, uint32_t seed, SlBytes *out);

#endif /* SIMLIFE_RENDER_H */
