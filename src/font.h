/* Font parsing/rendering for the SimLife native port (session 5
 * slice C).  Two original font sources, both bring-your-own-data:
 *
 * 1. FONT1..FONT7: raw big-endian Mac NFNT resources, loaded by
 *    _font_InitFonts 11:0x7b74 / _font_ReadFont 12:0x94b0 and drawn
 *    by _font_MakeImage 12:0x9844 + _DrawChar 12:0x9a97 through
 *    _font_PrintStr 11:0x7c36 when _font_SetFont selects font 2..8.
 *    (Quirk: _font_InitFonts stores FONT7 over the FONT6 slot, so
 *    slot 6 ends up holding FONT7 and slot 7 is never set.)
 * 2. FONTRES.FON: a Windows 3.x NE font-resource DLL holding two
 *    fixed-width raster faces, "Gaia8x8" (8pt) and "Gaia8x14"
 *    (14pt), registered with Win16_AddFontResource by _GSetSmallFont /
 *    _GSetBigFont and used through GDI Win16_TextOut for font 0/1.
 *
 * Rendering writes palette indices into a Framebuffer.  Evidence and
 * format details: notes/map_rendering.md.
 *
 * C17 conversion: parse functions return bool and fill an
 * initialised out-parameter (previous contents freed/replaced on
 * success; on failure the out-parameter is left empty). */
#ifndef SIMLIFE_FONT_H
#define SIMLIFE_FONT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "c_util.h"
#include "render.h"

/* --- Mac NFNT (FONT1..FONT7) ----------------------------------------
 * Header is 13 big-endian int16 words; then the glyph bitmap
 * (row_words * rect_height words, MSB-first bits, glyphs packed by
 * bit offset), then the location table and the offset/width table,
 * each (last_char - first_char + 3) big-endian words.  Trailing
 * bytes beyond those tables (present in FONT1/2/4/5/6) are ignored,
 * exactly as _font_ReadFont ignores them. */
typedef struct {
    int16_t type;
    int16_t first_char;
    int16_t last_char;
    int16_t wid_max;
    int16_t kern_max;
    int16_t n_descent;
    int16_t rect_width;
    int16_t rect_height;
    int16_t ow_t_loc;
    int16_t ascent;
    int16_t descent;
    int16_t leading;
    int16_t row_words;
    /* _font_ReadFont flag at +0x26: ((type low byte) & 0x20) == 0. */
    bool proportional;
    SlBytes bitmap; /* row_words*2*rect_height bytes */
    struct { int16_t *data; size_t size, cap; } loc;  /* bit offsets */
    struct { uint16_t *data; size_t size, cap; } ow;  /* (off<<8)|width */
} NfntFont;

void NfntFont_init(NfntFont *self);
void NfntFont_free(NfntFont *self);
static inline int NfntFont_glyph_count(const NfntFont *self) {
    return self->last_char - self->first_char + 1;
}
/* Rows actually drawn by _font_MakeImage: rect_height - 1 (its
 * _DrawChar height argument; the last bitmap row is dropped). */
static inline int NfntFont_draw_height(const NfntFont *self) {
    return self->rect_height > 0 ? self->rect_height - 1 : 0;
}

/* Parse one FONTn file's bytes.  False on truncation or implausible
 * header values (the original trusts the file; the port validates
 * instead of over-reading). */
bool parse_nfnt(SlConstByteSpan bytes, NfntFont *out);

/* __font_CharWidth 12:0x97c0 / __font_StringWidth 12:0x972a.
 * Missing glyphs (ow == 0xffff) substitute the glyph at index
 * glyph_count() (the original reads the low byte of its count field
 * as a character code), bounds-checked here. */
int nfnt_char_width(const NfntFont *font, uint8_t ch);
int nfnt_string_width(const NfntFont *font, SlStringView text);

/* _font_MakeImage + _GPutImgS equivalent: draw text with its
 * top-left at (x, y) in palette index fg; if bg.has, the glyph cell
 * background is filled with bg.value first.  Returns the advance
 * width in pixels (the _lastStrPos delta). */
int draw_nfnt_text(Framebuffer *fb, const NfntFont *font, int x, int y,
                   SlStringView text, uint8_t fg, SlOptionalU8 bg);

/* --- Windows .FON (FONTRES.FON) -------------------------------------
 * One RT_FONT resource: a version-2 .FNT raster face.  Glyphs are
 * fixed-width, row-major, MSB-first, one byte row per pixel row at
 * this width (general widths use ceil(width/8) bytes per row in the
 * char-table offsets, honoured via stored offsets). */
typedef struct {
    SlString name; /* dfFace string, e.g. "Gaia8x8" */
    uint16_t points;
    uint16_t ascent;
    uint16_t pix_width;
    uint16_t pix_height;
    uint8_t first_char;
    uint8_t last_char;
    uint8_t default_char;
    /* Per glyph (first_char..last_char, plus the sentinel entry): */
    struct { uint16_t *data; size_t size, cap; } widths;
    SlBytes bits; /* whole .FNT resource copy */
    struct { uint32_t *data; size_t size, cap; } offsets;
} FonFace;

void FonFace_init(FonFace *self);
void FonFace_free(FonFace *self);

/* Owning vector of FonFace. */
typedef struct { FonFace *data; size_t size, cap; } FonFaceVec;
static inline void FonFaceVec_init(FonFaceVec *self) { SL_VEC_INIT(*self); }
void FonFaceVec_free(FonFaceVec *self);

/* Parse an NE font-resource file (FONTRES.FON) and return every
 * RT_FONT face in resource order (Gaia8x8 first, then Gaia8x14 in
 * the shipped file).  Empty vector on any structural failure. */
void parse_fon(SlConstByteSpan bytes, FonFaceVec *out);

int fon_string_width(const FonFace *face, SlStringView text);

/* GDI Win16_TextOut equivalent for these fixed faces: draw at (x, y)
 * top-left in fg, optional bg cell fill, return advance width.
 * Characters outside first..last use default_char, as GDI does. */
int draw_fon_text(Framebuffer *fb, const FonFace *face, int x, int y,
                  SlStringView text, uint8_t fg, SlOptionalU8 bg);

/* --- Embedded fallback font (session 24) ---------------------------
 * Port-authored 5x7 glyphs in a 7x12 cell, used only when the
 * user's FONT/FONTRES data is absent or a surface has no font
 * wired in.  This guarantees readable UI text (never placeholder
 * bars or solid black boxes) without bundling any original font
 * data.  Common MacRoman punctuation bytes in WINGALF strings are
 * mapped to ASCII equivalents; other non-ASCII bytes draw '?'. */
#define EMBEDDED_FONT_CHAR_WIDTH 7
#define EMBEDDED_FONT_CHAR_HEIGHT 12
int embedded_string_width(SlStringView text);
/* 7 row bytes (low 5 bits, MSB-first) for one character, with
 * the same MacRoman mapping; for non-Framebuffer surfaces. */
const uint8_t *embedded_glyph_rows(uint8_t ch);
int draw_embedded_text(Framebuffer *fb, int x, int y,
                       SlStringView text, uint8_t fg,
                       SlOptionalU8 bg);

#endif /* SIMLIFE_FONT_H */
