/* Tile set decode implementation; see tile_set.h for the format
 * summary and notes/session10_tiles.md for evidence. */

#include "tile_set.h"

#include <string.h>

static bool fail(SlString *error, const char *msg) {
    if (error) sl_string_assign(error, msg);
    return false;
}

static void ensure_bank(TileSet *self) {
    if (self->tiles.size != TILE_SET_BANK_BYTES) {
        sl_bytes_resize(&self->tiles, TILE_SET_BANK_BYTES);
        memset(self->tiles.data, 0xdd, TILE_SET_BANK_BYTES);
        self->bank_loaded = false;
    }
}

void TileSet_init(TileSet *self) {
    sl_bytes_init(&self->tiles);
    self->bank_loaded = false;
}
void TileSet_free(TileSet *self) {
    sl_bytes_free(&self->tiles);
    TileSet_init(self);
}
void TileSet_copy(TileSet *dst, const TileSet *src) {
    sl_bytes_assign(&dst->tiles, &src->tiles);
    dst->bank_loaded = src->bank_loaded;
}
void TileSet_move(TileSet *dst, TileSet *src) {
    TileSet_free(dst);
    dst->tiles = src->tiles;
    dst->bank_loaded = src->bank_loaded;
    TileSet_init(src);
}

void tile_set_clear(TileSet *self) {
    sl_bytes_resize(&self->tiles, TILE_SET_BANK_BYTES);
    memset(self->tiles.data, 0xdd, TILE_SET_BANK_BYTES);
    self->bank_loaded = false;
}

void tile_set_clear_species(TileSet *self) {
    if (!TileSet_loaded(self)) return;
    memset(self->tiles.data + TILE_SET_ANIMAL_BASE * TILE_SET_TILE_BYTES,
           0xdd, TILE_SET_SPECIES_SLOTS * TILE_SET_PARTS_PER_SPECIES *
                     TILE_SET_TILE_BYTES);
    memset(self->tiles.data + TILE_SET_PLANT_BASE * TILE_SET_TILE_BYTES,
           0xdd, TILE_SET_SPECIES_SLOTS * TILE_SET_PARTS_PER_SPECIES *
                     TILE_SET_TILE_BYTES);
}

bool tile_set_load_bank_records(TileSet *self,
                                const uint8_t *records[4],
                                const size_t sizes[4], SlString *error) {
    if (!self || !records || !sizes)
        return fail(error, "tile bank: null argument");
    for (int i = 0; i < 4; ++i) {
        if (!records[i] || sizes[i] != 32768)
            return fail(error, "tile bank: type-9 record not 32768 bytes");
    }
    sl_bytes_resize(&self->tiles, TILE_SET_BANK_BYTES);
    for (int i = 0; i < 4; ++i)
        memcpy(self->tiles.data + (size_t)i * 32768, records[i], 32768);
    self->bank_loaded = true;
    return true;
}

bool tile_set_load_wingalf(TileSet *self, const WingalfArchive *archive,
                           SlString *error) {
    if (!self || !archive)
        return fail(error, "tile bank: null argument");
    const uint8_t *records[4] = {NULL, NULL, NULL, NULL};
    size_t sizes[4] = {0, 0, 0, 0};
    for (int i = 0; i < 4; ++i) {
        SlConstByteSpan payload;
        if (!WingalfArchive_find_payload(archive, 100 + i, 9, NULL,
                                         &payload))
            return fail(error, "tile bank: WINGALF type-9 record missing");
        records[i] = payload.data;
        sizes[i] = payload.size;
    }
    return tile_set_load_bank_records(self, records, sizes, error);
}

int tile_set_species_base(bool is_animal, int slot) {
    if (slot < 0 || slot >= TILE_SET_SPECIES_SLOTS) return -1;
    return (is_animal ? TILE_SET_ANIMAL_BASE : TILE_SET_PLANT_BASE) +
           slot * TILE_SET_PARTS_PER_SPECIES;
}
int tile_set_species_tile_id(bool is_animal, int slot, int part) {
    const int base = tile_set_species_base(is_animal, slot);
    if (base < 0 || part < 0 || part >= TILE_SET_PARTS_PER_SPECIES)
        return -1;
    return base + part;
}
int tile_set_species_icon_tile_id(bool is_animal, int slot, bool present) {
    if (!present)
        return is_animal ? TILE_SET_EMPTY_ANIMAL_TILE
                         : TILE_SET_EMPTY_PLANT_TILE;
    /* Animal icon is part 0, plant icon part 2 (BioLab formulae
     * in ui_panels.c; session 11 correction). */
    return tile_set_species_tile_id(is_animal, slot, is_animal ? 0 : 2);
}
int tile_set_species_lab_tile_id(bool is_animal, int slot,
                                 int part_object) {
    static const int order[TILE_SET_PARTS_PER_SPECIES] = {0, 2, 1, 3};
    if (part_object < 0 || part_object >= TILE_SET_PARTS_PER_SPECIES)
        return -1;
    return tile_set_species_tile_id(is_animal, slot, order[part_object]);
}

const uint8_t *tile_set_tile_bytes(const TileSet *self, int tile_id) {
    if (!TileSet_loaded(self) || tile_id < 0 ||
        tile_id >= TILE_SET_BANK_TILES)
        return NULL;
    return self->tiles.data + (size_t)tile_id * TILE_SET_TILE_BYTES;
}
uint8_t *tile_set_tile_bytes_mut(TileSet *self, int tile_id) {
    if (!TileSet_loaded(self) || tile_id < 0 ||
        tile_id >= TILE_SET_BANK_TILES)
        return NULL;
    return self->tiles.data + (size_t)tile_id * TILE_SET_TILE_BYTES;
}

void tile_image_unpack(const uint8_t src[TILE_SET_TILE_BYTES],
                       TileImage *out) {
    if (!src || !out) return;
    for (int i = 0; i < TILE_SET_TILE_BYTES; ++i) {
        out->pixels[2 * i] = (uint8_t)(src[i] >> 4);
        out->pixels[2 * i + 1] = (uint8_t)(src[i] & 0x0f);
    }
}
void tile_image_pack(const TileImage *image,
                     uint8_t dst[TILE_SET_TILE_BYTES]) {
    if (!image || !dst) return;
    for (int i = 0; i < TILE_SET_TILE_BYTES; ++i) {
        dst[i] = (uint8_t)(((image->pixels[2 * i] & 0x0f) << 4) |
                           (image->pixels[2 * i + 1] & 0x0f));
    }
}

bool tile_set_decode_tile(const TileSet *self, int tile_id,
                          TileImage *out) {
    const uint8_t *bytes = tile_set_tile_bytes(self, tile_id);
    if (!bytes || !out) return false;
    tile_image_unpack(bytes, out);
    return true;
}

bool tile_set_get_pixel(const TileSet *self, int tile_id, int x, int y,
                        uint8_t *out) {
    const uint8_t *bytes = tile_set_tile_bytes(self, tile_id);
    if (!bytes || !out || x < 0 || x >= TILE_SET_TILE_W || y < 0 ||
        y >= TILE_SET_TILE_H)
        return false;
    const uint8_t b = bytes[y * 8 + x / 2];
    *out = (x & 1) ? (uint8_t)(b & 0x0f) : (uint8_t)(b >> 4);
    return true;
}
bool tile_set_set_pixel(TileSet *self, int tile_id, int x, int y,
                        uint8_t color) {
    uint8_t *bytes = tile_set_tile_bytes_mut(self, tile_id);
    if (!bytes || x < 0 || x >= TILE_SET_TILE_W || y < 0 ||
        y >= TILE_SET_TILE_H)
        return false;
    uint8_t *b = &bytes[y * 8 + x / 2];
    if (x & 1)
        *b = (uint8_t)((*b & 0xf0) | (color & 0x0f));
    else
        *b = (uint8_t)((*b & 0x0f) | ((color & 0x0f) << 4));
    return true;
}

void tile_icon_decode_file(const uint8_t src[TILE_SET_TILE_BYTES],
                           uint8_t color_flag, TileImage *out) {
    /* _ConvertPlanarMaskBitmap2: dst row r = src row 15-r, nibbles
     * remapped through DGROUP 0x220 when the flag is 0. */
    for (int row = 0; row < TILE_SET_TILE_H; ++row) {
        const uint8_t *src_row =
            src + (TILE_SET_TILE_H - 1 - row) * 8;
        for (int i = 0; i < 8; ++i) {
            uint8_t hi = (uint8_t)(src_row[i] >> 4);
            uint8_t lo = (uint8_t)(src_row[i] & 0x0f);
            if (color_flag == 0) {
                hi = kTileIconLoadRemap[hi];
                lo = kTileIconLoadRemap[lo];
            }
            out->pixels[row * TILE_SET_TILE_W + 2 * i] = hi;
            out->pixels[row * TILE_SET_TILE_W + 2 * i + 1] = lo;
        }
    }
}

void tile_icon_encode_file(const TileImage *image, uint8_t color_flag,
                           uint8_t dst[TILE_SET_TILE_BYTES]) {
    for (int row = 0; row < TILE_SET_TILE_H; ++row) {
        uint8_t *dst_row = dst + (TILE_SET_TILE_H - 1 - row) * 8;
        for (int i = 0; i < 8; ++i) {
            uint8_t hi = (uint8_t)(image->pixels[row * TILE_SET_TILE_W +
                                                 2 * i] &
                                   0x0f);
            uint8_t lo = (uint8_t)(image->pixels[row * TILE_SET_TILE_W +
                                                 2 * i + 1] &
                                   0x0f);
            if (color_flag == 0) {
                hi = kTileIconSaveRemap[hi];
                lo = kTileIconSaveRemap[lo];
            }
            dst_row[i] = (uint8_t)((hi << 4) | lo);
        }
    }
}

void tile_flip_packed(const uint8_t src[TILE_SET_TILE_BYTES],
                      uint8_t dst[TILE_SET_TILE_BYTES]) {
    uint8_t tmp[TILE_SET_TILE_BYTES];
    for (int row = 0; row < TILE_SET_TILE_H; ++row) {
        for (int i = 0; i < 8; ++i) {
            const uint8_t b = src[row * 8 + (7 - i)];
            tmp[row * 8 + i] =
                (uint8_t)(((b & 0x0f) << 4) | (b >> 4));
        }
    }
    memcpy(dst, tmp, TILE_SET_TILE_BYTES);
}

void tile_icon_color_to_mono(const uint8_t color[TILE_SET_TILE_BYTES],
                             uint8_t mono[32]) {
    memset(mono, 0, 32);
    for (int i = 0; i < TILE_SET_TILE_BYTES; ++i) {
        if (color[i] & 0xf0)
            mono[i / 4] = (uint8_t)(mono[i / 4] | (0x80 >> (2 * (i % 4))));
        if (color[i] & 0x0f)
            mono[i / 4] = (uint8_t)(mono[i / 4] | (0x40 >> (2 * (i % 4))));
    }
}

void tile_icon_mono_to_color(const uint8_t mono[32],
                             uint8_t color[TILE_SET_TILE_BYTES]) {
    for (int i = 0; i < TILE_SET_TILE_BYTES; ++i) {
        const uint8_t bits = mono[i / 4];
        uint8_t b = 0;
        if (bits & (0x80 >> (2 * (i % 4)))) b = 0xf0;
        if (bits & (0x40 >> (2 * (i % 4)))) b = (uint8_t)(b | 0x0f);
        color[i] = b;
    }
}

bool tile_set_load_species_icons(TileSet *self, bool is_animal, int slot,
                                 const uint8_t *color_icons,
                                 size_t color_icons_size,
                                 uint8_t color_flag) {
    const int base = tile_set_species_base(is_animal, slot);
    const size_t want = is_animal ? 256 : 512;
    if (!self || base < 0 || !color_icons || color_icons_size < want)
        return false;
    ensure_bank(self);
    if (is_animal) {
        for (int icon = 0; icon < 2; ++icon) {
            TileImage image;
            tile_icon_decode_file(color_icons + icon * TILE_SET_TILE_BYTES,
                                  color_flag, &image);
            uint8_t *dst = tile_set_tile_bytes_mut(self, base + icon * 2);
            tile_image_pack(&image, dst);
            tile_flip_packed(dst,
                             tile_set_tile_bytes_mut(self,
                                                     base + icon * 2 + 1));
        }
    } else {
        for (int icon = 0; icon < 4; ++icon) {
            TileImage image;
            tile_icon_decode_file(color_icons + icon * TILE_SET_TILE_BYTES,
                                  color_flag, &image);
            tile_image_pack(&image,
                            tile_set_tile_bytes_mut(self, base + icon));
        }
    }
    return true;
}

bool tile_set_load_species_record(TileSet *self,
                                  const SpeciesRecord *record, int slot,
                                  uint8_t color_flag) {
    if (!record) return false;
    return tile_set_load_species_icons(
        self, record->is_animal, slot, record->color_icons.data,
        record->color_icons.size, color_flag);
}

bool tile_set_encode_species_icons(const TileSet *self, bool is_animal,
                                   int slot, uint8_t color_flag,
                                   uint8_t *color_out,
                                   size_t color_out_size,
                                   uint8_t *mono_out,
                                   size_t mono_out_size) {
    const int base = tile_set_species_base(is_animal, slot);
    const int icons = is_animal ? 2 : 4;
    if (!TileSet_loaded(self) || base < 0 || !color_out ||
        color_out_size < (size_t)icons * TILE_SET_TILE_BYTES ||
        (mono_out && mono_out_size < (size_t)icons * 32))
        return false;
    for (int icon = 0; icon < icons; ++icon) {
        /* Animal parts 1/3 are flips and are not written back. */
        const int part = is_animal ? icon * 2 : icon;
        TileImage image;
        tile_set_decode_tile(self, base + part, &image);
        uint8_t *dst = color_out + icon * TILE_SET_TILE_BYTES;
        tile_icon_encode_file(&image, color_flag, dst);
        if (mono_out)
            tile_icon_color_to_mono(dst, mono_out + icon * 32);
    }
    return true;
}

uint8_t tile_set_common_color(const TileSet *self, int tile_id,
                              uint8_t counts_out[16]) {
    uint8_t counts[16] = {0};
    const uint8_t *bytes = tile_set_tile_bytes(self, tile_id);
    if (bytes) {
        for (int i = 0; i < TILE_SET_TILE_BYTES; ++i) {
            counts[bytes[i] >> 4] =
                (uint8_t)(counts[bytes[i] >> 4] + 1);
            counts[bytes[i] & 0x0f] =
                (uint8_t)(counts[bytes[i] & 0x0f] + 1);
        }
        counts[TILE_SET_TRANSPARENT] = 0;
    }
    if (counts_out) memcpy(counts_out, counts, sizeof counts);
    /* _gr_CountTileColors argmax: signed-byte compare, first wins
     * ties, colours scanned 1..15 against running best from 0. */
    int best = 0;
    int8_t best_count = (int8_t)counts[0];
    for (int c = 1; c < 16; ++c) {
        if ((int8_t)counts[c] > best_count) {
            best = c;
            best_count = (int8_t)counts[c];
        }
    }
    return (uint8_t)best;
}

bool tile_set_recolor(TileSet *self, int tile_id, uint8_t old_color,
                      uint8_t new_color) {
    uint8_t *bytes = tile_set_tile_bytes_mut(self, tile_id);
    if (!bytes) return false;
    old_color &= 0x0f;
    new_color &= 0x0f;
    for (int i = 0; i < TILE_SET_TILE_BYTES; ++i) {
        uint8_t hi = (uint8_t)(bytes[i] >> 4);
        uint8_t lo = (uint8_t)(bytes[i] & 0x0f);
        if (hi == old_color) hi = new_color;
        if (lo == old_color) lo = new_color;
        bytes[i] = (uint8_t)((hi << 4) | lo);
    }
    return true;
}

int tile_set_draw_tile(const TileSet *self, Framebuffer *fb, int tile_id,
                       int x, int y, bool masked) {
    const uint8_t *bytes = tile_set_tile_bytes(self, tile_id);
    if (!bytes || !fb) return 0;
    int written = 0;
    for (int row = 0; row < TILE_SET_TILE_H; ++row) {
        for (int i = 0; i < 8; ++i) {
            const uint8_t pair[2] = {(uint8_t)(bytes[row * 8 + i] >> 4),
                                     (uint8_t)(bytes[row * 8 + i] & 0x0f)};
            for (int k = 0; k < 2; ++k) {
                uint8_t color = pair[k];
                if (color == TILE_SET_TRANSPARENT) {
                    if (masked) continue;
                    color = 15; /* _gr_FastMaskTileNoMask */
                }
                /* Sweep 5: int64 coords; x near INT_MAX overflowed. */
                const int64_t dx = (int64_t)x + 2 * i + k;
                const int64_t dy = (int64_t)y + row;
                if (dx >= 0 && dx < fb->width && dy >= 0 &&
                    dy < fb->height &&
                    Framebuffer_set_pixel(fb, (int)dx, (int)dy, color))
                    ++written;
            }
        }
    }
    return written;
}

bool tile_set_panel_hook(void *ctx, int tile_id, Framebuffer *fb, int x,
                         int y) {
    const TileSet *self = (const TileSet *)ctx;
    if (!tile_set_tile_bytes(self, tile_id)) return false;
    tile_set_draw_tile(self, fb, tile_id, x, y, false);
    return true;
}
bool tile_set_panel_hook_masked(void *ctx, int tile_id, Framebuffer *fb,
                                int x, int y) {
    const TileSet *self = (const TileSet *)ctx;
    if (!tile_set_tile_bytes(self, tile_id)) return false;
    tile_set_draw_tile(self, fb, tile_id, x, y, true);
    return true;
}

uint64_t tile_set_checksum(const TileSet *self) {
    if (!TileSet_loaded(self)) return 0;
    uint64_t hash = 1469598103934665603ull;
    for (size_t i = 0; i < self->tiles.size; ++i) {
        hash ^= self->tiles.data[i];
        hash *= 1099511628211ull;
    }
    return hash;
}
