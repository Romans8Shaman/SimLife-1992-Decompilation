/* See font.h for provenance.  All parsing is bounds-checked; the
 * original loaders trust their files, the port must not over-read
 * user-supplied data. */
#include "font.h"

#include <string.h>

static int16_t be16(const uint8_t *p) {
    return (int16_t)((uint16_t)(((uint16_t)p[0] << 8) | p[1]));
}
static uint16_t le16(const uint8_t *p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}
static uint32_t le32(const uint8_t *p) {
    return (uint32_t)le16(p) | ((uint32_t)le16(p + 2) << 16);
}

void NfntFont_init(NfntFont *self) {
    memset(self, 0, sizeof *self);
    self->proportional = true;
    sl_bytes_init(&self->bitmap);
    SL_VEC_INIT(self->loc);
    SL_VEC_INIT(self->ow);
}
void NfntFont_free(NfntFont *self) {
    sl_bytes_free(&self->bitmap);
    SL_VEC_FREE(self->loc);
    SL_VEC_FREE(self->ow);
    NfntFont_init(self);
}

void FonFace_init(FonFace *self) {
    memset(self, 0, sizeof *self);
    sl_string_init(&self->name);
    SL_VEC_INIT(self->widths);
    sl_bytes_init(&self->bits);
    SL_VEC_INIT(self->offsets);
}
void FonFace_free(FonFace *self) {
    sl_string_free(&self->name);
    SL_VEC_FREE(self->widths);
    sl_bytes_free(&self->bits);
    SL_VEC_FREE(self->offsets);
    FonFace_init(self);
}
void FonFaceVec_free(FonFaceVec *self) {
    for (size_t i = 0; i < self->size; ++i) FonFace_free(&self->data[i]);
    SL_VEC_FREE(*self);
}

/* Resolve a character to an ow/loc table index following
 * _font_MakeImage: index is the raw byte (fonts here have
 * first_char == 0); a 0xffff ow entry substitutes index
 * glyph_count().  Returns -1 when unusable. */
static int nfnt_glyph_index(const NfntFont *font, uint8_t ch) {
    int index = (int)ch - font->first_char;
    if (index < 0 || index >= (int)font->ow.size) {
        index = NfntFont_glyph_count(font);
    } else if (font->ow.data[index] == 0xffff) {
        index = NfntFont_glyph_count(font);
    }
    if (index < 0 || index >= (int)font->ow.size ||
        index + 1 >= (int)font->loc.size) {
        return -1;
    }
    return index;
}

bool parse_nfnt(SlConstByteSpan bytes, NfntFont *out) {
    NfntFont_free(out);
    if (bytes.size < 26) return false;
    NfntFont font;
    NfntFont_init(&font);
    int16_t *fields[13] = {&font.type,       &font.first_char,
                           &font.last_char,  &font.wid_max,
                           &font.kern_max,   &font.n_descent,
                           &font.rect_width, &font.rect_height,
                           &font.ow_t_loc,   &font.ascent,
                           &font.descent,    &font.leading,
                           &font.row_words};
    for (int i = 0; i < 13; ++i) *fields[i] = be16(bytes.data + i * 2);
    if (font.first_char < 0 || font.last_char < font.first_char ||
        font.last_char > 255 || font.rect_height <= 0 ||
        font.rect_height > 128 || font.row_words <= 0 ||
        font.row_words > 512 || font.wid_max < 0 ||
        font.wid_max > 1024 || font.rect_width < 0 ||
        font.rect_width > 1024) {
        /* Negative wid_max gave negative advances/widths from a
         * crafted header (sweep 4); shipped fonts are small. */
        NfntFont_free(&font);
        return false;
    }
    font.proportional = ((uint8_t)font.type & 0x20) == 0;
    const size_t bitmap_bytes =
        (size_t)font.row_words * 2 * (size_t)font.rect_height;
    const size_t table_count = (size_t)NfntFont_glyph_count(&font) + 2;
    const size_t needed = 26 + bitmap_bytes + table_count * 2 * 2;
    if (bytes.size < needed) {
        NfntFont_free(&font);
        return false;
    }
    sl_bytes_append(&font.bitmap, bytes.data + 26, bitmap_bytes);
    const uint8_t *loc_ptr = bytes.data + 26 + bitmap_bytes;
    const uint8_t *ow_ptr = loc_ptr + table_count * 2;
    SL_VEC_RESERVE(font.loc, table_count);
    SL_VEC_RESERVE(font.ow, table_count);
    for (size_t i = 0; i < table_count; ++i) {
        const int16_t loc_v = be16(loc_ptr + i * 2);
        const uint16_t ow_v = (uint16_t)be16(ow_ptr + i * 2);
        SL_VEC_PUSH(font.loc, loc_v);
        SL_VEC_PUSH(font.ow, ow_v);
    }
    *out = font;
    return true;
}

int nfnt_char_width(const NfntFont *font, uint8_t ch) {
    if (!font->proportional) return font->wid_max;
    const int index = nfnt_glyph_index(font, ch);
    if (index < 0) return 0;
    const int width = font->ow.data[index] & 0xff;
    return width + (font->kern_max < 0 ? 1 : 0);
}

int nfnt_string_width(const NfntFont *font, SlStringView text) {
    int64_t width = 0;
    if (!font->proportional) {
        width = (int64_t)font->wid_max * (int64_t)text.size;
    } else {
        for (size_t i = 0; i < text.size; ++i)
            width += nfnt_char_width(font, (uint8_t)text.data[i]);
    }
    if (width > 2147483647LL) return 2147483647;
    if (width < 0) return 0;
    return (int)width;
}

int draw_nfnt_text(Framebuffer *fb, const NfntFont *font, int x, int y,
                   SlStringView text, uint8_t fg, SlOptionalU8 bg) {
    const int row_bytes = font->row_words * 2;
    /* Sweep 5: pen/coords in int64; x near INT_MAX overflowed
     * pen_x + draw_offset + px (UB) before set_pixel could clip. */
    int64_t pen_x = x;
    for (size_t ti = 0; ti < text.size; ++ti) {
        const uint8_t ch = (uint8_t)text.data[ti];
        const int index = nfnt_glyph_index(font, ch);
        const int advance = nfnt_char_width(font, ch);
        if (index >= 0) {
            const uint16_t ow = font->ow.data[index];
            const int glyph_x0 = font->loc.data[index];
            const int glyph_w = font->loc.data[index + 1] - glyph_x0;
            /* _font_MakeImage horizontal placement. */
            const int draw_offset =
                font->kern_max < 0 ? 0 : (int)(ow >> 8) + font->kern_max;
            if (bg.has && pen_x > -1000000 && pen_x < 1000000) {
                Framebuffer_fill_rect(fb, (int)pen_x, y, advance,
                                      NfntFont_draw_height(font), bg.value);
            }
            /* Clamp the pixel walk to bits that exist in the
             * bitmap row; a crafted loc table otherwise walks
             * 65535 px/row of guaranteed skips (sweep 4). */
            const int row_bits = row_bytes * 8;
            const int px_lo = glyph_x0 < 0 ? -glyph_x0 : 0;
            const int px_hi = glyph_w < row_bits - glyph_x0
                                  ? glyph_w
                                  : row_bits - glyph_x0;
            for (int row = 0; row < NfntFont_draw_height(font); ++row) {
                const size_t row_off = (size_t)row * (size_t)row_bytes;
                if (row_off >= font->bitmap.size) break;
                for (int px = px_lo; px < px_hi; ++px) {
                    const int bit = glyph_x0 + px;
                    if (bit < 0) continue;
                    const size_t byte_off = row_off + (size_t)(bit / 8);
                    if (byte_off >= font->bitmap.size) continue;
                    const bool set =
                        (font->bitmap.data[byte_off] >> (7 - (bit % 8))) & 1;
                    if (set) {
                        const int64_t dx = pen_x + draw_offset + px;
                        const int64_t dy = (int64_t)y + row;
                        if (dx >= 0 && dx < fb->width && dy >= 0 &&
                            dy < fb->height)
                            fb->pixels.data[(size_t)dy *
                                                (size_t)fb->width +
                                            (size_t)dx] = fg;
                    }
                }
            }
        }
        pen_x += advance;
        if (pen_x > 1000000000) pen_x = 1000000000;
        if (pen_x < -1000000000) pen_x = -1000000000;
    }
    {
        const int64_t adv = pen_x - x;
        return adv > 2147483647LL ? 2147483647
               : adv < -2147483647LL ? -2147483647
                                     : (int)adv;
    }
}

void parse_fon(SlConstByteSpan bytes, FonFaceVec *out) {
    FonFaceVec_free(out);
    if (bytes.size < 0x40 || bytes.data[0] != 'M' || bytes.data[1] != 'Z')
        return;
    const uint32_t ne_off = le32(bytes.data + 0x3c);
    if (ne_off > bytes.size || bytes.size - ne_off < 0x40 ||
        bytes.data[ne_off] != 'N' ||
        bytes.data[ne_off + 1] != 'E') {
        return;
    }
    const int align_shift = le16(bytes.data + ne_off + 50);
    if (align_shift > 16) return;
    size_t pos = ne_off + le16(bytes.data + ne_off + 36);
    if (pos + 2 > bytes.size) return;
    pos += 2; /* alignment shift word inside the resource table */
    while (pos + 8 <= bytes.size) {
        const uint16_t type = le16(bytes.data + pos);
        const uint16_t count = le16(bytes.data + pos + 2);
        pos += 8; /* type, count, reserved dword */
        if (type == 0) break;
        for (int i = 0; i < count; ++i) {
            if (pos + 12 > bytes.size) {
                /* Header promises an empty vector on structural
                 * failure; do not keep partial faces (sweep 4). */
                FonFaceVec_free(out);
                return;
            }
            const uint32_t off =
                (uint32_t)le16(bytes.data + pos) << align_shift;
            const uint32_t len =
                (uint32_t)le16(bytes.data + pos + 2) << align_shift;
            pos += 12;
            if (type != 0x8008) continue; /* RT_FONT only */
            if (off >= bytes.size) continue;
            const size_t avail = sl_min_sz(len, bytes.size - off);
            const uint8_t *f = bytes.data + off;
            /* .FNT v2 header is 117 bytes + 1 reserved byte before
             * the char table (verified against FONTRES.FON). */
            if (avail < 118) continue;
            const uint32_t df_size = le32(f + 2);
            if (df_size < 118 || df_size > avail) continue;
            FonFace face;
            FonFace_init(&face);
            face.points = le16(f + 68);
            face.ascent = le16(f + 74);
            face.pix_width = le16(f + 86);
            face.pix_height = le16(f + 88);
            face.first_char = f[95];
            face.last_char = f[96];
            face.default_char = f[97];
            const uint32_t face_off = le32(f + 105);
            if (face_off < df_size) {
                const char *name = (const char *)(f + face_off);
                const size_t max_len = df_size - face_off;
                size_t name_len = 0;
                while (name_len < max_len && name[name_len] != '\0')
                    ++name_len;
                sl_string_assign_n(&face.name, name, name_len);
            }
            if (face.pix_height == 0 || face.pix_height > 128 ||
                face.last_char < face.first_char) {
                FonFace_free(&face);
                continue;
            }
            const int glyphs = face.last_char - face.first_char + 2;
            if (118 + (size_t)glyphs * 4 > df_size) {
                FonFace_free(&face);
                continue;
            }
            sl_bytes_append(&face.bits, f, df_size);
            for (int g = 0; g < glyphs; ++g) {
                const uint16_t w = le16(f + 118 + g * 4);
                const uint32_t o = le16(f + 118 + g * 4 + 2);
                SL_VEC_PUSH(face.widths, w);
                SL_VEC_PUSH(face.offsets, o);
            }
            SL_VEC_PUSH(*out, face);
        }
    }
}

/* Session 50: WINGALF strings are MacRoman, the Gaia FON faces
 * are Windows-charset.  MacRoman punctuation bytes rendered as
 * unrelated accented letters (the Evaluation hint ended
 * "info" + 0xc9, drawn as an e-acute instead of an ellipsis).
 * Map the proven punctuation bytes to ASCII equivalents, as
 * the embedded font already does.  NFNT faces are Mac fonts
 * and keep their native glyphs. */
static uint8_t fon_map_char(uint8_t ch) {
    switch (ch) {
        case 0xa5: return '*'; /* bullet */
        case 0xaa: return 'T'; /* trademark */
        case 0xc9: return '.'; /* ellipsis */
        case 0xd0: case 0xd1: return '-'; /* en/em dash */
        case 0xd2: case 0xd3: return '"'; /* curly quotes */
        case 0xd4: case 0xd5: return '\''; /* curly apostrophes */
        default: return ch;
    }
}

static int fon_glyph_index(const FonFace *face, uint8_t ch) {
    int index = (int)fon_map_char(ch) - face->first_char;
    if (index < 0 || index > face->last_char - face->first_char)
        index = (int)face->default_char - face->first_char;
    if (index < 0 || index >= (int)face->widths.size) return -1;
    return index;
}

int fon_string_width(const FonFace *face, SlStringView text) {
    int64_t width = 0;
    for (size_t i = 0; i < text.size; ++i) {
        const int index = fon_glyph_index(face, (uint8_t)text.data[i]);
        if (index >= 0) width += face->widths.data[index];
    }
    if (width > 2147483647LL) return 2147483647;
    return (int)width;
}

int draw_fon_text(Framebuffer *fb, const FonFace *face, int x, int y,
                  SlStringView text, uint8_t fg, SlOptionalU8 bg) {
    int64_t pen_x = x; /* sweep 5: see draw_nfnt_text */
    for (size_t ti = 0; ti < text.size; ++ti) {
        const int index = fon_glyph_index(face, (uint8_t)text.data[ti]);
        if (index < 0) continue;
        const int width = face->widths.data[index];
        const uint32_t offset = face->offsets.data[index];
        const int row_bytes = (width + 7) / 8;
        if (bg.has && pen_x > -1000000 && pen_x < 1000000)
            Framebuffer_fill_rect(fb, (int)pen_x, y, width,
                                  face->pix_height, bg.value);
        /* Clamp to pixels backed by bits; crafted widths up to
         * 65535 otherwise walk guaranteed skips (sweep 4). */
        const int64_t px_max64 =
            offset < face->bits.size
                ? (int64_t)(face->bits.size - offset) * 8
                : 0;
        const int px_max =
            px_max64 > 2147483647LL ? 2147483647 : (int)px_max64;
        const int px_hi = width < px_max ? width : px_max;
        for (int row = 0; row < face->pix_height; ++row) {
            for (int px = 0; px < px_hi; ++px) {
                const size_t byte_off =
                    offset + (size_t)(row * row_bytes + px / 8);
                if (byte_off >= face->bits.size) continue;
                if ((face->bits.data[byte_off] >> (7 - (px % 8))) & 1) {
                    const int64_t dx = pen_x + px;
                    const int64_t dy = (int64_t)y + row;
                    if (dx >= 0 && dx < fb->width && dy >= 0 &&
                        dy < fb->height)
                        fb->pixels.data[(size_t)dy * (size_t)fb->width +
                                        (size_t)dx] = fg;
                }
            }
        }
        pen_x += width;
        if (pen_x > 1000000000) pen_x = 1000000000;
        if (pen_x < -1000000000) pen_x = -1000000000;
    }
    {
        const int64_t adv = pen_x - x;
        return adv > 2147483647LL ? 2147483647
               : adv < -2147483647LL ? -2147483647
                                     : (int)adv;
    }
}

/* --- Embedded fallback font (session 24) ---------------------------
 * Port-authored glyphs: 5x7 bitmap per ASCII character, rows
 * MSB-first in the low five bits.  Drawn at (+1, +2) inside a
 * 7x12 cell so lines have readable leading at the port's
 * 640x480 framebuffer scale. */
static const uint8_t kEmbeddedGlyphs[95][7] = {
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, /* ' ' */
    {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04}, /* '!' */
    {0x0a, 0x0a, 0x0a, 0x00, 0x00, 0x00, 0x00}, /* '"' */
    {0x0a, 0x0a, 0x1f, 0x0a, 0x1f, 0x0a, 0x0a}, /* '#' */
    {0x04, 0x0f, 0x14, 0x0e, 0x05, 0x1e, 0x04}, /* '$' */
    {0x18, 0x19, 0x01, 0x02, 0x04, 0x0b, 0x03}, /* '%' */
    {0x0c, 0x12, 0x14, 0x08, 0x15, 0x12, 0x0d}, /* '&' */
    {0x04, 0x04, 0x08, 0x00, 0x00, 0x00, 0x00}, /* "'" */
    {0x01, 0x02, 0x04, 0x04, 0x04, 0x02, 0x01}, /* '(' */
    {0x10, 0x08, 0x04, 0x04, 0x04, 0x08, 0x10}, /* ')' */
    {0x00, 0x0a, 0x04, 0x1f, 0x04, 0x0a, 0x00}, /* '*' */
    {0x00, 0x04, 0x04, 0x1f, 0x04, 0x04, 0x00}, /* '+' */
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x08}, /* ',' */
    {0x00, 0x00, 0x00, 0x1f, 0x00, 0x00, 0x00}, /* '-' */
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04}, /* '.' */
    {0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10}, /* '/' */
    {0x0e, 0x13, 0x15, 0x19, 0x11, 0x11, 0x0e}, /* '0' */
    {0x04, 0x0c, 0x14, 0x04, 0x04, 0x04, 0x1f}, /* '1' */
    {0x0e, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1f}, /* '2' */
    {0x1f, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0e}, /* '3' */
    {0x02, 0x06, 0x0a, 0x12, 0x1f, 0x02, 0x02}, /* '4' */
    {0x1f, 0x10, 0x1e, 0x01, 0x01, 0x11, 0x0e}, /* '5' */
    {0x04, 0x08, 0x10, 0x1e, 0x11, 0x11, 0x0e}, /* '6' */
    {0x1f, 0x01, 0x02, 0x04, 0x04, 0x04, 0x04}, /* '7' */
    {0x0e, 0x11, 0x11, 0x0e, 0x11, 0x11, 0x0e}, /* '8' */
    {0x0e, 0x11, 0x11, 0x0f, 0x01, 0x02, 0x04}, /* '9' */
    {0x00, 0x04, 0x00, 0x00, 0x00, 0x04, 0x00}, /* ':' */
    {0x00, 0x04, 0x00, 0x00, 0x00, 0x04, 0x08}, /* ';' */
    {0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02}, /* '<' */
    {0x00, 0x00, 0x1f, 0x00, 0x1f, 0x00, 0x00}, /* '=' */
    {0x10, 0x08, 0x04, 0x02, 0x04, 0x08, 0x10}, /* '>' */
    {0x0e, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04}, /* '?' */
    {0x0e, 0x11, 0x17, 0x15, 0x17, 0x10, 0x0e}, /* '@' */
    {0x0e, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11}, /* 'A' */
    {0x1e, 0x11, 0x11, 0x1e, 0x11, 0x11, 0x1e}, /* 'B' */
    {0x0e, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0e}, /* 'C' */
    {0x1c, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1c}, /* 'D' */
    {0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x1f}, /* 'E' */
    {0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x10}, /* 'F' */
    {0x0e, 0x11, 0x10, 0x13, 0x11, 0x11, 0x0e}, /* 'G' */
    {0x11, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11}, /* 'H' */
    {0x1f, 0x04, 0x04, 0x04, 0x04, 0x04, 0x1f}, /* 'I' */
    {0x07, 0x01, 0x01, 0x01, 0x01, 0x11, 0x0e}, /* 'J' */
    {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}, /* 'K' */
    {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1f}, /* 'L' */
    {0x11, 0x1b, 0x15, 0x15, 0x11, 0x11, 0x11}, /* 'M' */
    {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}, /* 'N' */
    {0x0e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e}, /* 'O' */
    {0x1e, 0x11, 0x11, 0x1e, 0x10, 0x10, 0x10}, /* 'P' */
    {0x0e, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0d}, /* 'Q' */
    {0x1e, 0x11, 0x11, 0x1e, 0x14, 0x12, 0x11}, /* 'R' */
    {0x0f, 0x10, 0x10, 0x0e, 0x01, 0x01, 0x1e}, /* 'S' */
    {0x1f, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}, /* 'T' */
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e}, /* 'U' */
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x0a, 0x04}, /* 'V' */
    {0x11, 0x11, 0x11, 0x15, 0x15, 0x1b, 0x11}, /* 'W' */
    {0x11, 0x0a, 0x04, 0x04, 0x0a, 0x11, 0x11}, /* 'X' */
    {0x11, 0x11, 0x0a, 0x04, 0x04, 0x04, 0x04}, /* 'Y' */
    {0x1f, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1f}, /* 'Z' */
    {0x07, 0x04, 0x04, 0x04, 0x04, 0x04, 0x07}, /* '[' */
    {0x10, 0x10, 0x08, 0x04, 0x02, 0x01, 0x01}, /* '\\' */
    {0x1c, 0x04, 0x04, 0x04, 0x04, 0x04, 0x1c}, /* ']' */
    {0x04, 0x0a, 0x11, 0x00, 0x00, 0x00, 0x00}, /* '^' */
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1f}, /* '_' */
    {0x04, 0x04, 0x02, 0x00, 0x00, 0x00, 0x00}, /* '`' */
    {0x00, 0x00, 0x0f, 0x01, 0x0f, 0x11, 0x0f}, /* 'a' */
    {0x10, 0x10, 0x1e, 0x11, 0x11, 0x11, 0x1e}, /* 'b' */
    {0x00, 0x00, 0x0e, 0x10, 0x10, 0x10, 0x0e}, /* 'c' */
    {0x01, 0x01, 0x0f, 0x11, 0x11, 0x11, 0x0f}, /* 'd' */
    {0x00, 0x00, 0x0e, 0x11, 0x1f, 0x10, 0x0e}, /* 'e' */
    {0x06, 0x08, 0x08, 0x1e, 0x08, 0x08, 0x08}, /* 'f' */
    {0x00, 0x00, 0x0f, 0x11, 0x11, 0x0f, 0x0e}, /* 'g' */
    {0x10, 0x10, 0x1e, 0x11, 0x11, 0x11, 0x11}, /* 'h' */
    {0x04, 0x00, 0x0c, 0x04, 0x04, 0x04, 0x1f}, /* 'i' */
    {0x01, 0x00, 0x03, 0x01, 0x01, 0x01, 0x12}, /* 'j' */
    {0x10, 0x10, 0x12, 0x14, 0x18, 0x14, 0x12}, /* 'k' */
    {0x18, 0x08, 0x08, 0x08, 0x08, 0x08, 0x1c}, /* 'l' */
    {0x00, 0x00, 0x1a, 0x15, 0x15, 0x15, 0x15}, /* 'm' */
    {0x00, 0x00, 0x1e, 0x11, 0x11, 0x11, 0x11}, /* 'n' */
    {0x00, 0x00, 0x0e, 0x11, 0x11, 0x11, 0x0e}, /* 'o' */
    {0x00, 0x00, 0x1e, 0x11, 0x11, 0x1e, 0x10}, /* 'p' */
    {0x00, 0x00, 0x0f, 0x11, 0x11, 0x0f, 0x01}, /* 'q' */
    {0x00, 0x00, 0x16, 0x19, 0x10, 0x10, 0x10}, /* 'r' */
    {0x00, 0x00, 0x0f, 0x10, 0x0e, 0x01, 0x1e}, /* 's' */
    {0x08, 0x08, 0x1e, 0x08, 0x08, 0x09, 0x04}, /* 't' */
    {0x00, 0x00, 0x11, 0x11, 0x11, 0x13, 0x0d}, /* 'u' */
    {0x00, 0x00, 0x11, 0x11, 0x11, 0x0a, 0x04}, /* 'v' */
    {0x00, 0x00, 0x11, 0x15, 0x15, 0x15, 0x0a}, /* 'w' */
    {0x00, 0x00, 0x11, 0x0a, 0x04, 0x0a, 0x11}, /* 'x' */
    {0x00, 0x00, 0x11, 0x11, 0x11, 0x0f, 0x0e}, /* 'y' */
    {0x00, 0x00, 0x1f, 0x02, 0x04, 0x08, 0x1f}, /* 'z' */
    {0x03, 0x04, 0x04, 0x18, 0x04, 0x04, 0x03}, /* '{' */
    {0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}, /* '|' */
    {0x18, 0x04, 0x04, 0x03, 0x04, 0x04, 0x18}, /* '}' */
    {0x00, 0x00, 0x0d, 0x16, 0x00, 0x00, 0x00}, /* '~' */
};

static uint8_t embedded_map_char(uint8_t ch) {
    if (ch >= 32 && ch <= 126) return ch;
    switch (ch) {
        case 0xa5: return '*'; /* MacRoman bullet */
        case 0xaa: return 'T'; /* trademark: nearest readable */
        case 0xc9: return '.'; /* ellipsis lead-in */
        case 0xd1: case 0xd0: return '-'; /* en/em dash */
        case 0xd2: case 0xd3: return '"'; /* curly quotes */
        case 0xd4: case 0xd5: return '\''; /* curly apostrophes */
        case '\t': return ' ';
        default: return '?';
    }
}

const uint8_t *embedded_glyph_rows(uint8_t ch) {
    return kEmbeddedGlyphs[embedded_map_char(ch) - 32];
}

int embedded_string_width(SlStringView text) {
    if (text.size > 306783378u) return 2147483647;
    return (int)text.size * EMBEDDED_FONT_CHAR_WIDTH;
}

int draw_embedded_text(Framebuffer *fb, int x, int y,
                       SlStringView text, uint8_t fg,
                       SlOptionalU8 bg) {
    int64_t pen_x = x;
    for (size_t i = 0; i < text.size; ++i) {
        const uint8_t ch = embedded_map_char((uint8_t)text.data[i]);
        const uint8_t *glyph = kEmbeddedGlyphs[ch - 32];
        if (bg.has && pen_x > -1000000 && pen_x < 1000000)
            Framebuffer_fill_rect(fb, (int)pen_x, y,
                                  EMBEDDED_FONT_CHAR_WIDTH,
                                  EMBEDDED_FONT_CHAR_HEIGHT, bg.value);
        for (int row = 0; row < 7; ++row) {
            for (int col = 0; col < 5; ++col) {
                if (!(glyph[row] & (1u << (4 - col)))) continue;
                const int64_t dx = pen_x + 1 + col;
                const int64_t dy = (int64_t)y + 2 + row;
                if (dx >= 0 && dx < fb->width && dy >= 0 &&
                    dy < fb->height)
                    fb->pixels.data[(size_t)dy * (size_t)fb->width +
                                    (size_t)dx] = fg;
            }
        }
        pen_x += EMBEDDED_FONT_CHAR_WIDTH;
        if (pen_x > 1000000000) pen_x = 1000000000;
    }
    const int64_t adv = pen_x - x;
    return adv > 2147483647LL ? 2147483647 : (int)adv;
}
