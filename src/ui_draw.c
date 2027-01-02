/* See ui_draw.h for provenance.  Session-8 partial work converted
 * as-is; behaviour identical to the C++ header. */
#include "ui_draw.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void WingalfArchive_init(WingalfArchive *self) {
    sl_bytes_init(&self->dat);
    SL_VEC_INIT(self->records);
}
void WingalfArchive_free(WingalfArchive *self) {
    sl_bytes_free(&self->dat);
    SL_VEC_FREE(self->records);
    WingalfArchive_init(self);
}
void Picture_init(Picture *self) {
    memset(self, 0, sizeof *self);
    sl_bytes_init(&self->pixels);
}
void Picture_free(Picture *self) {
    sl_bytes_free(&self->pixels);
    Picture_init(self);
}
void WinColors_init(WinColors *self) {
    SL_VEC_INIT(self->entries);
    self->converted = false;
}
void WinColors_free(WinColors *self) {
    SL_VEC_FREE(self->entries);
    WinColors_init(self);
}
void UiFonts_init(UiFonts *self) {
    self->gaia_big.has = false;
    FonFace_init(&self->gaia_big.value);
    self->gaia_small.has = false;
    FonFace_init(&self->gaia_small.value);
    for (int i = 0; i < 7; ++i) {
        self->nfnt[i].has = false;
        NfntFont_init(&self->nfnt[i].value);
    }
}
void UiFonts_free(UiFonts *self) {
    FonFace_free(&self->gaia_big.value);
    FonFace_free(&self->gaia_small.value);
    for (int i = 0; i < 7; ++i) NfntFont_free(&self->nfnt[i].value);
    UiFonts_init(self);
}
void SpeciesSlot_init(SpeciesSlot *self) {
    sl_string_init(&self->name);
    self->color = 8;
    self->present = false;
    self->picture_id = -1;
    self->tile_id = -1;
    self->display_on = true;
}
void SpeciesSlot_free(SpeciesSlot *self) {
    sl_string_free(&self->name);
    SpeciesSlot_init(self);
}
void MainScreenOptions_init(MainScreenOptions *self) {
    self->mode = MainMode_Map;
    SL_VEC_INIT(self->species);
    self->species_scroll = 0;
    self->species_selected = -1;
    self->background = 8;
    self->have_clock = false;
    self->tick = self->day = self->year = 0;
    self->clock_permille = 0;
    sl_string_init(&self->species_name);
    sl_string_init(&self->species_kind);
    sl_string_init(&self->species_info);
    self->species_version = 0;
    self->tile_draw.fn = NULL;
    self->tile_draw.ctx = NULL;
}
void MainScreenOptions_free(MainScreenOptions *self) {
    for (size_t i = 0; i < self->species.size; ++i)
        SpeciesSlot_free(&self->species.data[i]);
    SL_VEC_FREE(self->species);
    sl_string_free(&self->species_name);
    sl_string_free(&self->species_kind);
    sl_string_free(&self->species_info);
    MainScreenOptions_init(self);
}
void DrawStats_init(DrawStats *self) {
    memset(self, 0, sizeof *self);
    SL_VEC_INIT(self->drawn_by_type);
}
void DrawStats_free(DrawStats *self) {
    SL_VEC_FREE(self->drawn_by_type);
    DrawStats_init(self);
}
static void draw_stats_increment_type(DrawStats *stats, int type) {
    if (!stats) return;
    size_t lo = 0;
    while (lo < stats->drawn_by_type.size &&
           stats->drawn_by_type.data[lo].key < type)
        ++lo;
    if (lo < stats->drawn_by_type.size &&
        stats->drawn_by_type.data[lo].key == type) {
        stats->drawn_by_type.data[lo].value++;
        return;
    }
    SL_VEC_RESERVE(stats->drawn_by_type, stats->drawn_by_type.size + 1);
    if (lo < stats->drawn_by_type.size) {
        memmove(stats->drawn_by_type.data + lo + 1,
                stats->drawn_by_type.data + lo,
                (stats->drawn_by_type.size - lo) *
                    sizeof *stats->drawn_by_type.data);
    }
    stats->drawn_by_type.size++;
    stats->drawn_by_type.data[lo].key = type;
    stats->drawn_by_type.data[lo].value = 1;
}

void DrawOptions_init(DrawOptions *self) {
    SL_VEC_INIT(self->text_overrides);
    SL_VEC_INIT(self->gauge_values);
    SL_VEC_INIT(self->gauge_color_overrides);
    SL_VEC_INIT(self->gauge_markers);
    SL_VEC_INIT(self->selected_overrides);
    SL_VEC_INIT(self->visible_overrides);
    SL_VEC_INIT(self->bitmap_overrides);
    SL_VEC_INIT(self->text_color_overrides);
    self->custom_draw.fn = NULL;
    self->custom_draw.ctx = NULL;
    self->fill_window_background = true;
    self->draw_title_bar = true;
    self->show_scroll_thumb = false;
}
void DrawOptions_free(DrawOptions *self) {
    for (size_t i = 0; i < self->text_overrides.size; ++i)
        sl_string_free(&self->text_overrides.data[i].value);
    SL_VEC_FREE(self->text_overrides);
    SL_VEC_FREE(self->gauge_values);
    SL_VEC_FREE(self->gauge_color_overrides);
    SL_VEC_FREE(self->gauge_markers);
    SL_VEC_FREE(self->selected_overrides);
    SL_VEC_FREE(self->visible_overrides);
    SL_VEC_FREE(self->bitmap_overrides);
    SL_VEC_FREE(self->text_color_overrides);
    DrawOptions_init(self);
}
void DrawOptions_clear_overrides(DrawOptions *self) {
    for (size_t i = 0; i < self->text_overrides.size; ++i)
        sl_string_free(&self->text_overrides.data[i].value);
    self->text_overrides.size = 0;
    self->gauge_values.size = 0;
    self->gauge_color_overrides.size = 0;
    self->gauge_markers.size = 0;
    self->selected_overrides.size = 0;
    self->visible_overrides.size = 0;
    self->bitmap_overrides.size = 0;
    self->text_color_overrides.size = 0;
}
void DrawOptions_set_text_override(DrawOptions *self, int object_id,
                                   const char *text) {
    size_t lo = 0;
    while (lo < self->text_overrides.size &&
           self->text_overrides.data[lo].key < object_id)
        ++lo;
    if (lo < self->text_overrides.size &&
        self->text_overrides.data[lo].key == object_id) {
        sl_string_assign(&self->text_overrides.data[lo].value, text);
        return;
    }
    SL_VEC_RESERVE(self->text_overrides, self->text_overrides.size + 1);
    if (lo < self->text_overrides.size) {
        memmove(self->text_overrides.data + lo + 1,
                self->text_overrides.data + lo,
                (self->text_overrides.size - lo) *
                    sizeof *self->text_overrides.data);
    }
    self->text_overrides.size++;
    self->text_overrides.data[lo].key = object_id;
    sl_string_init(&self->text_overrides.data[lo].value);
    sl_string_assign(&self->text_overrides.data[lo].value, text);
}
void DrawOptions_set_gauge_value(DrawOptions *self, int object_id,
                                 int value) {
    size_t lo = 0;
    while (lo < self->gauge_values.size &&
           self->gauge_values.data[lo].key < object_id)
        ++lo;
    if (lo < self->gauge_values.size &&
        self->gauge_values.data[lo].key == object_id) {
        self->gauge_values.data[lo].value = value;
        return;
    }
    SL_VEC_RESERVE(self->gauge_values, self->gauge_values.size + 1);
    if (lo < self->gauge_values.size) {
        memmove(self->gauge_values.data + lo + 1,
                self->gauge_values.data + lo,
                (self->gauge_values.size - lo) *
                    sizeof *self->gauge_values.data);
    }
    self->gauge_values.size++;
    self->gauge_values.data[lo].key = object_id;
    self->gauge_values.data[lo].value = value;
}
void DrawOptions_set_gauge_color(DrawOptions *self, int object_id,
                                 int color_index) {
    size_t lo = 0;
    while (lo < self->gauge_color_overrides.size &&
           self->gauge_color_overrides.data[lo].key < object_id)
        ++lo;
    if (lo < self->gauge_color_overrides.size &&
        self->gauge_color_overrides.data[lo].key == object_id) {
        self->gauge_color_overrides.data[lo].value = color_index;
        return;
    }
    SL_VEC_RESERVE(self->gauge_color_overrides,
                   self->gauge_color_overrides.size + 1);
    if (lo < self->gauge_color_overrides.size) {
        memmove(self->gauge_color_overrides.data + lo + 1,
                self->gauge_color_overrides.data + lo,
                (self->gauge_color_overrides.size - lo) *
                    sizeof *self->gauge_color_overrides.data);
    }
    self->gauge_color_overrides.size++;
    self->gauge_color_overrides.data[lo].key = object_id;
    self->gauge_color_overrides.data[lo].value = color_index;
}
void DrawOptions_set_gauge_markers(DrawOptions *self, int object_id,
                                   int hi, int lo_thr, int max) {
    size_t lo = 0;
    while (lo < self->gauge_markers.size &&
           self->gauge_markers.data[lo].key < object_id)
        ++lo;
    if (lo < self->gauge_markers.size &&
        self->gauge_markers.data[lo].key == object_id) {
        self->gauge_markers.data[lo].hi = hi;
        self->gauge_markers.data[lo].lo = lo_thr;
        self->gauge_markers.data[lo].max = max;
        return;
    }
    SL_VEC_RESERVE(self->gauge_markers,
                   self->gauge_markers.size + 1);
    if (lo < self->gauge_markers.size) {
        memmove(self->gauge_markers.data + lo + 1,
                self->gauge_markers.data + lo,
                (self->gauge_markers.size - lo) *
                    sizeof *self->gauge_markers.data);
    }
    self->gauge_markers.size++;
    self->gauge_markers.data[lo].key = object_id;
    self->gauge_markers.data[lo].hi = hi;
    self->gauge_markers.data[lo].lo = lo_thr;
    self->gauge_markers.data[lo].max = max;
}
void DrawOptions_set_selected_override(DrawOptions *self, int object_id,
                                       bool selected) {
    size_t lo = 0;
    while (lo < self->selected_overrides.size &&
           self->selected_overrides.data[lo].key < object_id)
        ++lo;
    if (lo < self->selected_overrides.size &&
        self->selected_overrides.data[lo].key == object_id) {
        self->selected_overrides.data[lo].value = selected;
        return;
    }
    SL_VEC_RESERVE(self->selected_overrides,
                   self->selected_overrides.size + 1);
    if (lo < self->selected_overrides.size) {
        memmove(self->selected_overrides.data + lo + 1,
                self->selected_overrides.data + lo,
                (self->selected_overrides.size - lo) *
                    sizeof *self->selected_overrides.data);
    }
    self->selected_overrides.size++;
    self->selected_overrides.data[lo].key = object_id;
    self->selected_overrides.data[lo].value = selected;
}

void DrawOptions_set_visible_override(DrawOptions *self, int object_id,
                                       bool visible) {
    size_t lo = 0;
    while (lo < self->visible_overrides.size &&
           self->visible_overrides.data[lo].key < object_id)
        ++lo;
    if (lo < self->visible_overrides.size &&
        self->visible_overrides.data[lo].key == object_id) {
        self->visible_overrides.data[lo].value = visible;
        return;
    }
    SL_VEC_RESERVE(self->visible_overrides,
                   self->visible_overrides.size + 1);
    if (lo < self->visible_overrides.size) {
        memmove(self->visible_overrides.data + lo + 1,
                self->visible_overrides.data + lo,
                (self->visible_overrides.size - lo) *
                    sizeof *self->visible_overrides.data);
    }
    self->visible_overrides.size++;
    self->visible_overrides.data[lo].key = object_id;
    self->visible_overrides.data[lo].value = visible;
}

int DrawOptions_visible_override(const DrawOptions *self,
                                 int object_id) {
    if (!self) return -1;
    for (size_t i = 0; i < self->visible_overrides.size; ++i)
        if (self->visible_overrides.data[i].key == object_id)
            return self->visible_overrides.data[i].value ? 1 : 0;
    return -1;
}
void DrawOptions_set_bitmap_override(DrawOptions *self, int object_id,
                                     int picture_id) {
    size_t lo = 0;
    while (lo < self->bitmap_overrides.size &&
           self->bitmap_overrides.data[lo].key < object_id)
        ++lo;
    if (lo < self->bitmap_overrides.size &&
        self->bitmap_overrides.data[lo].key == object_id) {
        self->bitmap_overrides.data[lo].value = picture_id;
        return;
    }
    SL_VEC_RESERVE(self->bitmap_overrides,
                   self->bitmap_overrides.size + 1);
    if (lo < self->bitmap_overrides.size)
        memmove(self->bitmap_overrides.data + lo + 1,
                self->bitmap_overrides.data + lo,
                (self->bitmap_overrides.size - lo) *
                    sizeof *self->bitmap_overrides.data);
    self->bitmap_overrides.size++;
    self->bitmap_overrides.data[lo].key = object_id;
    self->bitmap_overrides.data[lo].value = picture_id;
}
void DrawOptions_set_text_color_override(DrawOptions *self,
                                         int object_id, int color) {
    size_t lo = 0;
    while (lo < self->text_color_overrides.size &&
           self->text_color_overrides.data[lo].key < object_id)
        ++lo;
    if (lo < self->text_color_overrides.size &&
        self->text_color_overrides.data[lo].key == object_id) {
        self->text_color_overrides.data[lo].value = color;
        return;
    }
    SL_VEC_RESERVE(self->text_color_overrides,
                   self->text_color_overrides.size + 1);
    if (lo < self->text_color_overrides.size)
        memmove(self->text_color_overrides.data + lo + 1,
                self->text_color_overrides.data + lo,
                (self->text_color_overrides.size - lo) *
                    sizeof *self->text_color_overrides.data);
    self->text_color_overrides.size++;
    self->text_color_overrides.data[lo].key = object_id;
    self->text_color_overrides.data[lo].value = color;
}
static bool text_color_override_for(const DrawContext *ctx,
                                    int object_id, int *color) {
    const DrawOptions *o = &ctx->options;
    for (size_t i = 0; i < o->text_color_overrides.size; ++i)
        if (o->text_color_overrides.data[i].key == object_id) {
            *color = o->text_color_overrides.data[i].value;
            return true;
        }
    return false;
}
int DrawOptions_bitmap_override(const DrawOptions *self,
                                int object_id) {
    for (size_t i = 0; i < self->bitmap_overrides.size; ++i)
        if (self->bitmap_overrides.data[i].key == object_id)
            return self->bitmap_overrides.data[i].value;
    return -2;
}
static bool bitmap_override_for(const DrawContext *ctx, int object_id,
                                int *picture_id) {
    const DrawOptions *o = &ctx->options;
    for (size_t i = 0; i < o->bitmap_overrides.size; ++i)
        if (o->bitmap_overrides.data[i].key == object_id) {
            *picture_id = o->bitmap_overrides.data[i].value;
            return true;
        }
    return false;
}
static const SlString *draw_options_text_override(const DrawOptions *self,
                                                  int object_id) {
    for (size_t i = 0; i < self->text_overrides.size; ++i) {
        if (self->text_overrides.data[i].key == object_id)
            return &self->text_overrides.data[i].value;
        if (self->text_overrides.data[i].key > object_id) break;
    }
    return NULL;
}
static bool draw_options_gauge_value(const DrawOptions *self, int object_id,
                                     int *out) {
    for (size_t i = 0; i < self->gauge_values.size; ++i) {
        if (self->gauge_values.data[i].key == object_id) {
            *out = self->gauge_values.data[i].value;
            return true;
        }
        if (self->gauge_values.data[i].key > object_id) break;
    }
    return false;
}
static bool draw_options_gauge_color(const DrawOptions *self,
                                     int object_id, int *out) {
    for (size_t i = 0; i < self->gauge_color_overrides.size; ++i) {
        if (self->gauge_color_overrides.data[i].key == object_id) {
            *out = self->gauge_color_overrides.data[i].value;
            return true;
        }
        if (self->gauge_color_overrides.data[i].key > object_id)
            break;
    }
    return false;
}
static bool draw_options_gauge_markers(const DrawOptions *self,
                                       int object_id, int *hi,
                                       int *lo, int *max) {
    for (size_t i = 0; i < self->gauge_markers.size; ++i) {
        if (self->gauge_markers.data[i].key == object_id) {
            *hi = self->gauge_markers.data[i].hi;
            *lo = self->gauge_markers.data[i].lo;
            *max = self->gauge_markers.data[i].max;
            return true;
        }
        if (self->gauge_markers.data[i].key > object_id) break;
    }
    return false;
}
static bool draw_options_selected_override(const DrawOptions *self,
                                           int object_id, bool *out) {
    for (size_t i = 0; i < self->selected_overrides.size; ++i) {
        if (self->selected_overrides.data[i].key == object_id) {
            *out = self->selected_overrides.data[i].value;
            return true;
        }
        if (self->selected_overrides.data[i].key > object_id) break;
    }
    return false;
}

static bool draw_options_visible_override(const DrawOptions *self,
                                           int object_id, bool *out) {
    for (size_t i = 0; i < self->visible_overrides.size; ++i) {
        if (self->visible_overrides.data[i].key == object_id) {
            *out = self->visible_overrides.data[i].value;
            return true;
        }
        if (self->visible_overrides.data[i].key > object_id) break;
    }
    return false;
}

void DrawContext_init(DrawContext *self) {
    self->archive = NULL;
    WinColors_init(&self->colors);
    UiFonts_init(&self->fonts);
    DrawOptions_init(&self->options);
    SL_VEC_INIT(self->picture_cache);
}
void DrawContext_free(DrawContext *self) {
    WinColors_free(&self->colors);
    UiFonts_free(&self->fonts);
    DrawOptions_free(&self->options);
    for (size_t i = 0; i < self->picture_cache.size; ++i)
        Picture_free(&self->picture_cache.data[i].value.value);
    SL_VEC_FREE(self->picture_cache);
    DrawContext_init(self);
}
const Picture *DrawContext_picture(DrawContext *self, int index) {
    if (!self->archive || index <= 0) return NULL;
    /* Item 6: binary search (cache is key-sorted); the linear
     * scan ran per picture blit, hundreds per frame. */
    size_t lo = 0, hi = self->picture_cache.size;
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        if (self->picture_cache.data[mid].key < index)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (lo >= self->picture_cache.size ||
        self->picture_cache.data[lo].key != index) {
        SL_VEC_RESERVE(self->picture_cache, self->picture_cache.size + 1);
        if (lo < self->picture_cache.size) {
            memmove(self->picture_cache.data + lo + 1,
                    self->picture_cache.data + lo,
                    (self->picture_cache.size - lo) *
                        sizeof *self->picture_cache.data);
        }
        self->picture_cache.size++;
        self->picture_cache.data[lo].key = index;
        self->picture_cache.data[lo].value.has = false;
        Picture_init(&self->picture_cache.data[lo].value.value);
        self->picture_cache.data[lo].value.has = load_picture(
            self->archive, index, &self->picture_cache.data[lo].value.value);
    }
    return self->picture_cache.data[lo].value.has
               ? &self->picture_cache.data[lo].value.value
               : NULL;
}

static bool ui_draw_fail(SlString *error, const char *msg) {
    if (error) sl_string_assign(error, msg);
    return false;
}

bool parse_wingalf_archive(SlBytes *dat, SlConstByteSpan ndx,
                           WingalfArchive *out, SlString *error) {
    /* Steal dat unconditionally (C++ by-value move semantics). */
    SlBytes owned = *dat;
    sl_bytes_init(dat);
    const SlConstByteSpan d = sl_const_byte_span(owned.data, owned.size);
    if (d.size < 14 || ndx.size < 20) {
        sl_bytes_free(&owned);
        return ui_draw_fail(error, "archive too small");
    }
    if (ui_windows_rd32(d, 0) != 0x12345678u) {
        sl_bytes_free(&owned);
        return ui_draw_fail(error, "bad DAT magic");
    }
    const uint32_t count = ui_windows_rd16(d, 4);
    if (ui_windows_rd32(d, 6) != d.size - 14) {
        sl_bytes_free(&owned);
        return ui_draw_fail(error, "DAT payload size mismatch");
    }
    if (ui_windows_rd32(ndx, 0) != count) {
        sl_bytes_free(&owned);
        return ui_draw_fail(error, "NDX count mismatch");
    }
    if (ndx.size != 20 + (size_t)count * 8) {
        sl_bytes_free(&owned);
        return ui_draw_fail(error, "NDX size mismatch");
    }
    WingalfArchive result;
    WingalfArchive_init(&result);
    result.dat = owned;
    sl_bytes_init(&owned);
    for (uint32_t i = 0; i < count; ++i) {
        const size_t e = 20 + (size_t)i * 8;
        const uint32_t off = ui_windows_rd32(ndx, e);
        ArchiveRecord r;
        ArchiveRecord_init(&r);
        r.index = ui_windows_rd16(ndx, e + 4);
        r.type = ndx.data[e + 6];
        r.flags = ndx.data[e + 7];
        /* Compare in 64-bit: 14 + off wraps size_t on 32-bit
         * hosts for a lying offset (sweep 4). */
        if ((uint64_t)off + 24 > result.dat.size) {
            WingalfArchive_free(&result);
            return ui_draw_fail(error, "record offset out of range");
        }
        const size_t pos = 14 + off;
        if (pos + 10 > result.dat.size) {
            WingalfArchive_free(&result);
            return ui_draw_fail(error, "record offset out of range");
        }
        const SlConstByteSpan rd =
            sl_const_byte_span(result.dat.data, result.dat.size);
        if (ui_windows_rd32(rd, pos) != 0x12345678u) {
            WingalfArchive_free(&result);
            return ui_draw_fail(error, "bad record magic");
        }
        r.size = ui_windows_rd16(rd, pos + 6);
        r.offset = pos + 10;
        if (r.offset + r.size > result.dat.size) {
            WingalfArchive_free(&result);
            return ui_draw_fail(error, "record payload out of range");
        }
        SL_VEC_PUSH(result.records, r);
    }
    if (out) {
        WingalfArchive_free(out);
        *out = result;
    } else {
        WingalfArchive_free(&result);
    }
    return true;
}

bool lzss_unpack(SlConstByteSpan src, size_t out_size, SlBytes *out) {
    sl_bytes_clear(out);
    uint8_t ring[4096];
    /* _UnpackInit 12:0x91e0 fills only the first 0xfee bytes with
     * 0x20; the tail keeps prior (first-use zero) contents. */
    memset(ring, 0, sizeof ring);
    memset(ring, 0x20, 0xfee);
    size_t rpos = 0xfee;
    SL_VEC_RESERVE(*out, out_size);
    size_t i = 0;
    while (out->size < out_size) {
        if (i >= src.size) {
            sl_bytes_clear(out);
            return false;
        }
        const uint8_t flags = src.data[i++];
        for (int bit = 0; bit < 8 && out->size < out_size; ++bit) {
            if (flags & (1u << bit)) {
                if (i >= src.size) {
                    sl_bytes_clear(out);
                    return false;
                }
                const uint8_t b = src.data[i++];
                sl_bytes_push(out, b);
                ring[rpos] = b;
                rpos = (rpos + 1) & 0xfff;
            } else {
                if (i + 1 >= src.size) {
                    sl_bytes_clear(out);
                    return false;
                }
                const size_t pos =
                    src.data[i] | ((size_t)(src.data[i + 1] & 0xf0) << 4);
                const int len = (src.data[i + 1] & 0x0f) + 3;
                i += 2;
                for (int k = 0; k < len && out->size < out_size; ++k) {
                    const uint8_t b = ring[(pos + (size_t)k) & 0xfff];
                    sl_bytes_push(out, b);
                    ring[rpos] = b;
                    rpos = (rpos + 1) & 0xfff;
                }
            }
        }
    }
    return true;
}

bool decode_picture(SlConstByteSpan payload, int record_flags,
                    Picture *out) {
    Picture_free(out);
    SlBytes owned;
    sl_bytes_init(&owned);
    SlConstByteSpan p = payload;
    if (record_flags & 0x01) { /* packed (0x05 in the disc archive) */
        if (p.size < 2) return false;
        const size_t out_size = ui_windows_rd16(p, 0);
        if (!lzss_unpack(sl_const_byte_span(p.data + 2, p.size - 2),
                         out_size, &owned)) {
            sl_bytes_free(&owned);
            return false;
        }
        p = sl_const_byte_span(owned.data, owned.size);
    }
    if (p.size < 12) {
        sl_bytes_free(&owned);
        return false;
    }
    Picture pic;
    Picture_init(&pic);
    pic.type = ui_windows_rds16(p, 0);
    pic.depth_byte = p.data[2];
    pic.byte3 = p.data[3];
    pic.width = ui_windows_rd16(p, 8);
    pic.height = ui_windows_rd16(p, 10);
    if (pic.width <= 0 || pic.height <= 0 || pic.width > 4096 ||
        pic.height > 4096) {
        Picture_free(&pic);
        sl_bytes_free(&owned);
        return false;
    }
    const SlConstByteSpan data =
        sl_const_byte_span(p.data + 12, p.size - 12);
    /* Disc depth bytes are 0x04 (planar), 0x84 (DIB) and the
     * reconstructed mono 0x01/0x81; anything else was silently
     * reinterpreted as planar/DIB (sweep 4). */
    if (pic.depth_byte != 0x01 && pic.depth_byte != 0x81 &&
        pic.depth_byte != 0x04 && pic.depth_byte != 0x84) {
        Picture_free(&pic);
        sl_bytes_free(&owned);
        return false;
    }
    const int depth = pic.depth_byte & 0x7f;
    /* Validate payload size before allocating width*height
     * pixels (up to 16 MB for a 12-byte crafted header). */
    {
        size_t needed;
        if (depth == 1)
            needed = (size_t)((pic.width + 7) / 8) * (size_t)pic.height;
        else if (pic.depth_byte & 0x80)
            needed = (size_t)(((pic.width * 4 + 31) / 32) * 4) *
                     (size_t)pic.height;
        else
            needed = (size_t)((pic.width + 7) / 8) * 4 *
                     (size_t)pic.height;
        if (data.size < needed) {
            Picture_free(&pic);
            sl_bytes_free(&owned);
            return false;
        }
    }
    sl_bytes_resize(&pic.pixels, (size_t)pic.width * (size_t)pic.height);
    memset(pic.pixels.data, 0, pic.pixels.size);
    if (depth == 1) {
        /* Mono (_GPutImg/_DoMonoBitmap): 1bpp, MSB first.
         * Reconstructed; no disc record uses it. */
        const int stride = (pic.width + 7) / 8;
        if (data.size < (size_t)stride * (size_t)pic.height) {
            Picture_free(&pic);
            sl_bytes_free(&owned);
            return false;
        }
        const bool bottom_up = (pic.depth_byte & 0x80) != 0;
        for (int y = 0; y < pic.height; ++y) {
            const int sy = bottom_up ? pic.height - 1 - y : y;
            for (int x = 0; x < pic.width; ++x) {
                pic.pixels.data[(size_t)y * (size_t)pic.width + (size_t)x] =
                    (uint8_t)((data.data[(size_t)sy * (size_t)stride +
                                         (size_t)(x / 8)] >>
                               (7 - (x % 8))) &
                              1);
            }
        }
        sl_bytes_free(&owned);
        *out = pic;
        return true;
    }
    if (pic.depth_byte & 0x80) {
        /* Raw 4bpp DIB order, bottom-up (_DoBitmap copy path). */
        const int stride = ((pic.width * 4 + 31) / 32) * 4;
        if (data.size < (size_t)stride * (size_t)pic.height) {
            Picture_free(&pic);
            sl_bytes_free(&owned);
            return false;
        }
        for (int y = 0; y < pic.height; ++y) {
            const int sy = pic.height - 1 - y;
            for (int x = 0; x < pic.width; ++x) {
                const uint8_t b =
                    data.data[(size_t)sy * (size_t)stride + (size_t)(x / 2)];
                pic.pixels.data[(size_t)y * (size_t)pic.width + (size_t)x] =
                    (x & 1) ? (uint8_t)(b & 0x0f) : (uint8_t)(b >> 4);
            }
        }
        sl_bytes_free(&owned);
        *out = pic;
        return true;
    }
    /* Mac planar (_ConvertBitmap): 4 planes per row, top-down. */
    const int plane_stride = (pic.width + 7) / 8;
    if (data.size < (size_t)plane_stride * 4 * (size_t)pic.height) {
        Picture_free(&pic);
        sl_bytes_free(&owned);
        return false;
    }
    for (int y = 0; y < pic.height; ++y) {
        const size_t base = (size_t)y * 4 * (size_t)plane_stride;
        for (int x = 0; x < pic.width; ++x) {
            const int bit = 7 - (x % 8);
            uint8_t v = 0;
            for (int plane = 3; plane >= 0; --plane) {
                v = (uint8_t)((v << 1) |
                              ((data.data[base +
                                          (size_t)plane *
                                              (size_t)plane_stride +
                                          (size_t)(x / 8)] >>
                                bit) &
                               1));
            }
            pic.pixels.data[(size_t)y * (size_t)pic.width + (size_t)x] = v;
        }
    }
    sl_bytes_free(&owned);
    *out = pic;
    return true;
}

bool load_picture(const WingalfArchive *archive, int index, Picture *out) {
    int flags = 0;
    SlConstByteSpan payload;
    if (!WingalfArchive_find_payload(archive, index, 2, &flags, &payload)) {
        Picture_free(out);
        return false;
    }
    return decode_picture(payload, flags, out);
}

int blit_picture(Framebuffer *fb, const Picture *pic, int dst_x, int dst_y,
                 SlOptionalRectI clip, SlOptionalU8 transparent) {
    /* Sweep 5: a crafted Picture with a short pixel buffer (or
     * non-positive dims) over-read; decode_picture guarantees
     * width*height pixels, enforce it here too. */
    if (!fb || !pic || pic->width <= 0 || pic->height <= 0 ||
        (int64_t)pic->width * pic->height > (int64_t)pic->pixels.size)
        return 0;
    /* Extreme dst coords overflowed dst + x (sweep 4). */
    if ((int64_t)dst_x + pic->width <= 0 ||
        (int64_t)dst_y + pic->height <= 0 ||
        dst_x >= fb->width || dst_y >= fb->height)
        return 0;
    /* Item 6: intersect picture, clip and framebuffer once,
     * then write rows directly.  The per-pixel form (bounds +
     * clip test + Framebuffer_set_pixel call per pixel) was the
     * top frame cost with panel/chrome art.  Written count and
     * pixels are identical: clip rect is inclusive
     * (RectI_contains), transparency skips its index. */
    int64_t x0 = dst_x, y0 = dst_y;
    int64_t x1 = (int64_t)dst_x + pic->width - 1;
    int64_t y1 = (int64_t)dst_y + pic->height - 1;
    if (clip.has) {
        if (clip.value.left > x0) x0 = clip.value.left;
        if (clip.value.top > y0) y0 = clip.value.top;
        if (clip.value.right < x1) x1 = clip.value.right;
        if (clip.value.bottom < y1) y1 = clip.value.bottom;
    }
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > fb->width - 1) x1 = fb->width - 1;
    if (y1 > fb->height - 1) y1 = fb->height - 1;
    if (x1 < x0 || y1 < y0) return 0;
    {
        const int sx = (int)(x0 - dst_x), sy = (int)(y0 - dst_y);
        const int w = (int)(x1 - x0 + 1), h = (int)(y1 - y0 + 1);
        int written = 0;
        for (int row = 0; row < h; ++row) {
            const uint8_t *src = pic->pixels.data +
                (size_t)(sy + row) * (size_t)pic->width + (size_t)sx;
            uint8_t *dst = fb->pixels.data +
                (size_t)(y0 + row) * (size_t)fb->width + (size_t)x0;
            if (!transparent.has) {
                memcpy(dst, src, (size_t)w);
                written += w;
            } else {
                for (int col = 0; col < w; ++col) {
                    if (src[col] != transparent.value) {
                        dst[col] = src[col];
                        ++written;
                    }
                }
            }
        }
        return written;
    }
}

void parse_win_colors(const WingalfArchive *archive,
                      bool convert_mac_palette, WinColors *out) {
    WinColors_free(out);
    out->converted = convert_mac_palette;
    /* Initialised so -O2 -Wmaybe-uninitialized stays quiet;
     * has_header already guards every use. */
    SlConstByteSpan header = {NULL, 0}, table = {NULL, 0};
    const bool has_header =
        WingalfArchive_find_payload(archive, 128, 0, NULL, &header);
    if (!WingalfArchive_find_payload(archive, 129, 0, NULL, &table))
        return;
    size_t count = table.size / 6;
    if (has_header && header.size >= 4) {
        const size_t declared = ui_windows_rd16(header, 2);
        if (declared > 0 && declared <= count) count = declared;
    }
    /* _convertColorTable (lifemap.h) duplicated as literals. */
    static const uint8_t kConv[16] = {15, 11, 9, 1, 13, 5, 4, 12,
                                      10, 2,  3, 6, 8,  7, 7, 0};
    for (size_t i = 0; i < count; ++i) {
        ColorEntry e;
        ColorEntry_init(&e);
        for (int b = 0; b < 6; ++b) e.raw[b] = table.data[i * 6 + (size_t)b];
        e.fg = convert_mac_palette ? kConv[e.raw[0] & 0x0f]
                                   : (uint8_t)(e.raw[0] & 0x0f);
        e.bg = convert_mac_palette ? kConv[e.raw[3] & 0x0f]
                                   : (uint8_t)(e.raw[3] & 0x0f);
        SL_VEC_PUSH(out->entries, e);
    }
}

void load_ui_fonts(const char *dir, UiFonts *out) {
    UiFonts_free(out);
    /* Hunt 5: case-insensitive, no 1024-byte path cap. */
    for (int i = 0; i < 7; ++i) {
        char name[16];
        SlString path;
        snprintf(name, sizeof name, "FONT%d", i + 1);
        sl_string_init(&path);
        sl_join_ci(dir, name, &path);
        SlBytes bytes;
        sl_bytes_init(&bytes);
        if (sl_read_file(sl_string_cstr(&path), &bytes) &&
            bytes.size > 0) {
            out->nfnt[i].has = parse_nfnt(
                sl_const_byte_span(bytes.data, bytes.size),
                &out->nfnt[i].value);
        }
        sl_bytes_free(&bytes);
        sl_string_free(&path);
    }
    {
        SlString path;
        sl_string_init(&path);
        sl_join_ci(dir, "FONTRES.FON", &path);
        SlBytes fon;
        sl_bytes_init(&fon);
        if (sl_read_file(sl_string_cstr(&path), &fon) &&
            fon.size > 0) {
            FonFaceVec faces;
            FonFaceVec_init(&faces);
            parse_fon(sl_const_byte_span(fon.data, fon.size), &faces);
            for (size_t i = 0; i < faces.size; ++i) {
                /* Move-assign (C++ copied; ownership transfer here
                 * is unobservable, the source vector is discarded). */
                if (faces.data[i].pix_height >= 14) {
                    FonFace_free(&out->gaia_big.value);
                    out->gaia_big.value = faces.data[i];
                    out->gaia_big.has = true;
                } else {
                    FonFace_free(&out->gaia_small.value);
                    out->gaia_small.value = faces.data[i];
                    out->gaia_small.has = true;
                }
                FonFace_init(&faces.data[i]);
            }
            FonFaceVec_free(&faces);
        }
        sl_bytes_free(&fon);
        sl_string_free(&path);
    }
}

ResolvedFont resolve_font(const UiFonts *fonts, int font_id) {
    ResolvedFont r;
    ResolvedFont_init(&r);
    if (font_id < 0 || font_id > 8) font_id = 2;
    if (font_id == 0 && fonts->gaia_big.has) {
        r.fon = &fonts->gaia_big.value;
        r.height = r.fon->pix_height;
    } else if (font_id == 1 && fonts->gaia_small.has) {
        r.fon = &fonts->gaia_small.value;
        r.height = r.fon->pix_height;
    } else if (font_id >= 2 && font_id <= 7) {
        /* id 2..6 -> FONT1..5, id 7 -> FONT7 (slot quirk). */
        const int slot = font_id == 7 ? 6 : font_id - 2;
        if (fonts->nfnt[slot].has) {
            r.nfnt = &fonts->nfnt[slot].value;
            r.height = NfntFont_draw_height(r.nfnt);
        }
    }
    if (!ResolvedFont_ok(&r)) { /* fallback chain (reconstructed) */
        if (fonts->gaia_small.has) {
            r.fon = &fonts->gaia_small.value;
            r.height = r.fon->pix_height;
        } else if (fonts->gaia_big.has) {
            r.fon = &fonts->gaia_big.value;
            r.height = r.fon->pix_height;
        } else {
            for (int i = 0; i < 7; ++i) {
                if (fonts->nfnt[i].has) {
                    r.nfnt = &fonts->nfnt[i].value;
                    r.height = NfntFont_draw_height(r.nfnt);
                    break;
                }
            }
        }
    }
    if (!ResolvedFont_ok(&r)) {
        /* Session 24: no user font data loaded -- readable
         * embedded fallback instead of placeholder bars. */
        r = embedded_font();
    }
    return r;
}

int text_width(const ResolvedFont *f, SlStringView text) {
    if (f && f->fon) return fon_string_width(f->fon, text);
    if (f && f->nfnt) return nfnt_string_width(f->nfnt, text);
    return embedded_string_width(text);
}

int draw_text_clipped(Framebuffer *fb, RectI clip, int x, int y,
                      SlStringView text, const ResolvedFont *f, uint8_t fg,
                      SlOptionalU8 bg) {
    if (RectI_empty(clip) || text.size == 0) return 0;
    /* Sweep 5: intersect the clip with the framebuffer before
     * allocating the temp.  The old code allocated the whole clip
     * rect (a 200000x200000 clip on a 64x64 surface aborted in the
     * allocator) and computed x-clip.left in int (overflow).  The
     * visible result is identical: pixels outside the framebuffer
     * were blitted nowhere.  A clip that misses the framebuffer
     * still returns the advance the draw would have produced. */
    const int64_t ix0 = clip.left > 0 ? clip.left : 0;
    const int64_t iy0 = clip.top > 0 ? clip.top : 0;
    const int64_t ix1 =
        clip.right < fb->width - 1 ? clip.right : fb->width - 1;
    const int64_t iy1 =
        clip.bottom < fb->height - 1 ? clip.bottom : fb->height - 1;
    if (ix1 < ix0 || iy1 < iy0 || Framebuffer_empty(fb)) {
        return text_width(f, text);
    }
    const RectI vis = RectI_make((int)ix0, (int)iy0, (int)ix1, (int)iy1);
    /* Render into a temp copy of the visible clip region, then
     * blit back: font.c draws unclipped, the original clips.
     * Item 6: row memcpy both ways into a grow-only reused
     * temp (single-threaded, non-reentrant: font draws never
     * call back here).  The per-pixel get/set copy of the whole
     * clip rect per label made the History panel ~66 ms/frame
     * (many lines x panel-sized clip); pixels are identical. */
    static Framebuffer tmp;
    static bool tmp_ready;
    if (!tmp_ready) {
        memset(&tmp, 0, sizeof tmp);
        sl_bytes_init(&tmp.pixels);
        tmp_ready = true;
    }
    tmp.width = RectI_width(vis);
    tmp.height = RectI_height(vis);
    sl_bytes_resize(&tmp.pixels,
                    (size_t)tmp.width * (size_t)tmp.height);
    for (int row = 0; row < tmp.height; ++row)
        memcpy(tmp.pixels.data + (size_t)row * (size_t)tmp.width,
               fb->pixels.data +
                   (size_t)(vis.top + row) * (size_t)fb->width +
                   (size_t)vis.left,
               (size_t)tmp.width);
    /* Text origin relative to the visible region, clamped so the
     * font pen arithmetic stays in range; glyphs that far out are
     * clipped either way, but the advance must stay exact, so it
     * is taken from text_width when clamped. */
    const int64_t rel_x = (int64_t)x - vis.left;
    const int64_t rel_y = (int64_t)y - vis.top;
    const int tx = rel_x > 1000000 ? 1000000
                   : rel_x < -1000000 ? -1000000
                                      : (int)rel_x;
    const int ty = rel_y > 1000000 ? 1000000
                   : rel_y < -1000000 ? -1000000
                                      : (int)rel_y;
    int advance = 0;
    if (f && f->fon) {
        advance = draw_fon_text(&tmp, f->fon, tx, ty, text, fg, bg);
    } else if (f && f->nfnt) {
        /* Sweep 5: bg was dropped for NFNT (passed none) while FON
         * honoured it, so NFNT text over a non-prefilled rect left
         * the old pixels in glyph cells.  _font_MakeImage fills
         * the cell background; pass bg through. */
        advance = draw_nfnt_text(&tmp, f->nfnt, tx, ty, text, fg, bg);
    } else {
        /* Session 24: embedded readable glyphs (was one solid
         * bar per character when no font data was loaded). */
        advance = draw_embedded_text(&tmp, tx, ty, text, fg, bg);
    }
    if (tx != rel_x || ty != rel_y)
        advance = text_width(f, text);
    for (int row = 0; row < tmp.height; ++row)
        memcpy(fb->pixels.data +
                   (size_t)(vis.top + row) * (size_t)fb->width +
                   (size_t)vis.left,
               tmp.pixels.data + (size_t)row * (size_t)tmp.width,
               (size_t)tmp.width);
    return advance;
}

int draw_text_justified(Framebuffer *fb, RectI rect, SlStringView text,
                        const ResolvedFont *f, uint8_t fg, SlOptionalU8 bg) {
    struct { SlString *data; size_t size, cap; } lines;
    SL_VEC_INIT(lines);
    SlString cur;
    sl_string_init(&cur);
    for (size_t i = 0; i < text.size; ++i) {
        if (text.data[i] == '\\' && i + 1 < text.size &&
            text.data[i + 1] == 'n') {
            SL_VEC_PUSH(lines, cur);
            sl_string_init(&cur);
            ++i;
        } else if (text.data[i] == '\n') {
            SL_VEC_PUSH(lines, cur);
            sl_string_init(&cur);
        } else {
            sl_string_push(&cur, text.data[i]);
        }
    }
    SL_VEC_PUSH(lines, cur);
    const int font_h = f && f->height > 0 ? f->height
                                          : EMBEDDED_FONT_CHAR_HEIGHT;
    /* Sweep 5: centring in int64.  The int forms overflowed for
     * extreme rects / very wide text / many lines:
     * (bottom-(font_h-top))/2 == (bottom+top-font_h)/2 and
     * (left-(w-right))/2 == (left+right-w)/2 algebraically, with
     * identical truncation for in-range values. */
    int64_t y = ((int64_t)rect.bottom + rect.top - font_h) / 2;
    if (lines.size > 1)
        /* _gr_JustifyStrInRect 13:0x26d: (bottom+top-lines*font_h)/2 */
        y = ((int64_t)rect.bottom + rect.top -
             (int64_t)font_h * (int64_t)lines.size) /
            2;
    int drawn = 0;
    for (size_t i = 0; i < lines.size; ++i) {
        const SlString *line = &lines.data[i];
        if (line->size > 0) {
            const SlStringView view =
                sl_string_view_n(sl_string_cstr(line), line->size);
            const int w = text_width(f, view);
            int64_t x = ((int64_t)rect.left + rect.right - w) / 2;
            if (x < rect.left) x = rect.left;
            const int xi = x > 2147483647LL ? 2147483647 : (int)x;
            const int yi = y > 2147483647LL ? 2147483647
                           : y < -2147483647LL ? -2147483647
                                               : (int)y;
            if (draw_text_clipped(fb, rect, xi, yi, view, f, fg, bg) >= 0)
                ++drawn;
        }
        y += font_h;
    }
    for (size_t i = 0; i < lines.size; ++i)
        sl_string_free(&lines.data[i]);
    SL_VEC_FREE(lines);
    return drawn;
}

static void ui_draw_fill_inclusive(Framebuffer *fb, RectI r, uint8_t color) {
    if (RectI_empty(r)) return;
    /* Sweep 5: intersect first (see panel_fill_rect). */
    const int64_t x0 = r.left > 0 ? r.left : 0;
    const int64_t y0 = r.top > 0 ? r.top : 0;
    const int64_t x1 = r.right < fb->width - 1 ? r.right : fb->width - 1;
    const int64_t y1 =
        r.bottom < fb->height - 1 ? r.bottom : fb->height - 1;
    if (x1 < x0 || y1 < y0) return;
    Framebuffer_fill_rect(fb, (int)x0, (int)y0, (int)(x1 - x0 + 1),
                          (int)(y1 - y0 + 1), color);
}
static void ui_draw_outline_inclusive(Framebuffer *fb, RectI r,
                                      uint8_t color, int thickness) {
    if (thickness > 4096) thickness = 4096; /* sweep 5: work cap */
    for (int i = 0; i < thickness; ++i) {
        const RectI s = RectI_make(r.left + i, r.top + i, r.right - i,
                                   r.bottom - i);
        if (RectI_empty(s)) return;
        Framebuffer_fill_rect(fb, s.left, s.top, RectI_width(s), 1, color);
        Framebuffer_fill_rect(fb, s.left, s.bottom, RectI_width(s), 1,
                              color);
        Framebuffer_fill_rect(fb, s.left, s.top, 1, RectI_height(s), color);
        Framebuffer_fill_rect(fb, s.right, s.top, 1, RectI_height(s),
                              color);
    }
}
/* Bevelled border as in _win_DrawButton/_win_DrawGaugeObj: raised =
 * light top/left, dark bottom/right; pressed swaps.  Exact side/
 * colour assignment is reconstructed; colours 15/0 are the gauge
 * bevel literals. */
static void ui_draw_bevel(Framebuffer *fb, RectI r, bool pressed,
                          int thickness) {
    const uint8_t light = 15, dark = 0;
    if (thickness > 4096) thickness = 4096; /* sweep 5: work cap */
    for (int i = 0; i < thickness; ++i) {
        const RectI s = RectI_make(r.left + i, r.top + i, r.right - i,
                                   r.bottom - i);
        if (RectI_empty(s)) return;
        Framebuffer_fill_rect(fb, s.left, s.top, RectI_width(s), 1,
                              pressed ? dark : light);
        Framebuffer_fill_rect(fb, s.left, s.top, 1, RectI_height(s),
                              pressed ? dark : light);
        Framebuffer_fill_rect(fb, s.left, s.bottom, RectI_width(s), 1,
                              pressed ? light : dark);
        Framebuffer_fill_rect(fb, s.right, s.top, 1, RectI_height(s),
                              pressed ? light : dark);
    }
}
static void ui_draw_resolve_format_text(const DrawContext *ctx, int id,
                                        const SlString *format,
                                        SlString *out) {
    const SlString *override =
        draw_options_text_override(&ctx->options, id);
    if (override) {
        sl_string_assign_n(out, sl_string_cstr(override), override->size);
        return;
    }
    if (!strchr(sl_string_cstr(format), '%')) {
        sl_string_assign_n(out, sl_string_cstr(format), format->size);
        return;
    }
    sl_string_clear(out); /* placeholder: drop %-conversions */
    for (size_t i = 0; i < format->size; ++i) {
        const char c = format->data[i];
        if (c == '%' && i + 1 < format->size) {
            if (format->data[i + 1] == '%') {
                sl_string_push(out, '%');
                ++i;
                continue;
            }
            size_t j = i + 1;
            while (j < format->size &&
                   strchr("-+ #0123456789.lh", format->data[j]))
                ++j;
            i = j; /* skip conversion specifier */
            continue;
        }
        sl_string_push(out, c);
    }
}

bool draw_object(Framebuffer *fb, DrawContext *ctx, const WindowDef *window,
                 const ObjectDef *obj, RectI rect, DrawStats *stats) {
    const int id = (window->index << 8) | obj->index;
    bool selected = (obj->flags24 & kFlagSelected) != 0;
    bool selected_override = false;
    if (draw_options_selected_override(&ctx->options, id,
                                       &selected_override))
        selected = selected_override;
    int color_index = object_color_index(obj, selected);
    if (!selected) {
        /* Session 59: _win_SetObjColor writes tail[0] only,
         * so a gauge colour override replaces the
         * unselected index and never the selected one. */
        int override_index = 0;
        if (draw_options_gauge_color(&ctx->options, id,
                                     &override_index))
            color_index = override_index;
    }
    const ColorEntry color =
        WinColors_get(&ctx->colors, color_index);
    const SlOptionalRectI clip = (obj->flags25 & 0x02)
                                     ? sl_optional_recti_some(rect)
                                     : sl_optional_recti_none();
    bool handled = true;
    switch (obj->type) {
        case 0: /* window frame object: background (reconstructed) */
            ui_draw_fill_inclusive(fb, rect, color.bg);
            ui_draw_outline_inclusive(fb, rect, color.fg, 1);
            if (stats) ++stats->frames_drawn;
            break;
        case 1: /* custom area: hook-drawn surface (map/edit/strip) */
            if (stats) ++stats->custom_areas;
            if (ctx->options.custom_draw.fn)
                ctx->options.custom_draw.fn(ctx->options.custom_draw.ctx,
                                            fb, id, rect);
            break;
        case 2: /* _win_RectFill */
        case 0x15:
        case 0x16:
            ui_draw_fill_inclusive(fb, rect, color.bg);
            if (obj->type != 2)
                ui_draw_outline_inclusive(fb, rect, color.fg, 1);
            if (stats) ++stats->fills_drawn;
            break;
        case 0x13:
        case 0x14: /* _GRectPartialMixedOutline */
            ui_draw_outline_inclusive(fb, rect, color.fg, 1);
            if (stats) ++stats->frames_drawn;
            break;
        case 0x0f: { /* frame: inset outline layers (tail[2]) */
            const int inset = obj->tail.size >= 3 ? obj->tail.data[2] : 1;
            /* tail byte, so <=255 layers; each clips via fill_rect. */
            for (int i = 0; i < inset; ++i) {
                ui_draw_outline_inclusive(
                    fb,
                    RectI_make(rect.left + i, rect.top + i, rect.right - i,
                               rect.bottom - i),
                    color.fg, 1);
            }
            if (stats) ++stats->frames_drawn;
            break;
        }
        case 5:    /* button (_win_DrawButton) */
        case 0x11: { /* button + format text */
            ui_draw_outline_inclusive(fb, rect, color.fg, 1);
            const RectI inner = RectI_make(rect.left + 1, rect.top + 1,
                                           rect.right - 1, rect.bottom - 1);
            ui_draw_bevel(fb, inner, selected, 3);
            const RectI face = RectI_make(inner.left + 3, inner.top + 3,
                                          inner.right - 3,
                                          inner.bottom - 3);
            const uint8_t face_color = selected ? 7 : 8;
            ui_draw_fill_inclusive(fb, face, face_color);
            SlString text;
            sl_string_init(&text);
            object_inline_string(obj, &text);
            if (obj->type == 0x11) {
                SlString resolved;
                sl_string_init(&resolved);
                ui_draw_resolve_format_text(ctx, id, &text, &resolved);
                sl_string_free(&text);
                text = resolved;
            }
            if (text.size > 0) {
                const ResolvedFont f =
                    resolve_font(&ctx->fonts, object_font_id(obj));
                const int n = draw_text_justified(
                    fb, face,
                    sl_string_view_n(sl_string_cstr(&text), text.size), &f,
                    color.fg, sl_optional_u8_some(face_color));
                if (stats) {
                    stats->text_drawn += n;
                    if (!ResolvedFont_ok(&f)) ++stats->text_placeholder;
                }
            }
            sl_string_free(&text);
            if (stats) ++stats->buttons_drawn;
            break;
        }
        case 6:    /* bitmap (_win_DrawBitMapAtObj) */
        case 0x0d: { /* bitmap button (selected id swap) */
            int pic_id = object_bitmap_id(obj, selected);
            /* Session 29 item 5: _win_SetObjBitmap override;
             * -1 = invisible (draw nothing). */
            const bool overridden =
                bitmap_override_for(ctx, id, &pic_id);
            if (overridden && pic_id < 0) break;
            const Picture *pic = DrawContext_picture(ctx, pic_id);
            if (pic) {
                /* Session 26: magenta (13) is the WINGALF
                 * transparency key (genome/ribbon art). */
                const SlOptionalU8 transparent =
                    sl_optional_u8_some(13);
                blit_picture(fb, pic, rect.left, rect.top, clip,
                             transparent);
                if (stats) ++stats->bitmaps_drawn;
            } else {
                /* _win_DrawBitMapAtObj failure fill (fg colour). */
                ui_draw_fill_inclusive(fb, rect, color.fg);
                if (stats) ++stats->bitmaps_missing;
            }
            break;
        }
        case 9:     /* plain text */
        case 0x10:  /* format text */
        case 0x0c:  /* title (reconstructed title bar) */
        case 0x12: { /* title/format */
            SlString text;
            sl_string_init(&text);
            object_inline_string(obj, &text);
            if (obj->type == 0x10 || obj->type == 0x12) {
                SlString resolved;
                sl_string_init(&resolved);
                ui_draw_resolve_format_text(ctx, id, &text, &resolved);
                sl_string_free(&text);
                text = resolved;
            }
            bool skip_text = false;
            if (obj->type == 0x0c || obj->type == 0x12) {
                if (!ctx->options.draw_title_bar) {
                    skip_text = true;
                } else {
                    ui_draw_fill_inclusive(fb, rect, color.bg);
                    ui_draw_outline_inclusive(fb, rect, color.fg, 1);
                }
            }
            if (!skip_text && text.size > 0) {
                const ResolvedFont f =
                    resolve_font(&ctx->fonts, object_font_id(obj));
                int text_color = color.fg;
                text_color_override_for(ctx, id, &text_color);
                const int n = draw_text_justified(
                    fb, rect,
                    sl_string_view_n(sl_string_cstr(&text), text.size), &f,
                    (uint8_t)text_color,
                    (obj->type == 9 || obj->type == 0x10)
                        ? sl_optional_u8_some(color.bg)
                        : sl_optional_u8_none());
                if (stats) {
                    stats->text_drawn += n;
                    if (!ResolvedFont_ok(&f)) ++stats->text_placeholder;
                }
            }
            sl_string_free(&text);
            break;
        }
        case 0x17:  /* horizontal gauge */
        case 0x18: { /* vertical gauge (_win_DrawGaugeObj) */
            const bool horiz = obj->type == 0x17;
            int value = object_gauge_value(obj);
            int gauge_override = 0;
            if (draw_options_gauge_value(&ctx->options, id, &gauge_override))
                value = gauge_override;
            value = sl_max_i(0, sl_min_i(value, 0x400));
            ui_draw_fill_inclusive(fb, rect, 8);
            ui_draw_bevel(fb, rect, true, 2);
            const RectI track = RectI_make(rect.left + 2, rect.top + 2,
                                           rect.right - 2, rect.bottom - 2);
            ui_draw_fill_inclusive(fb, track, 7);
            if (horiz) {
                const int fill_w = (int)((int64_t)RectI_width(track) *
                                         value / 0x400);
                if (fill_w > 0)
                    Framebuffer_fill_rect(fb, track.left, track.top, fill_w,
                                          RectI_height(track),
                                          color.fg == 0 ? 9 : color.fg);
            } else {
                const int fill_h = (int)((int64_t)RectI_height(track) *
                                         value / 0x400);
                if (fill_h > 0)
                    Framebuffer_fill_rect(fb, track.left,
                                          track.bottom - fill_h + 1,
                                          RectI_width(track), fill_h,
                                          color.fg);
            }
            if ((obj->flags25 & kFlag25RadioGuard) == 0) {
                /* 15 tick marks at 1/16 steps, longer every 4th. */
                for (int i = 1; i < 16; ++i) {
                    const int len = (i % 4 == 3) ? 6 : 4;
                    if (horiz) {
                        const int x = (int)((int64_t)track.left +
                                            (int64_t)RectI_width(track) *
                                                i / 16);
                        Framebuffer_fill_rect(fb, x, rect.top - len + 2, 1,
                                              len, 7);
                    } else {
                        const int y = (int)((int64_t)track.top +
                                            (int64_t)RectI_height(track) *
                                                i / 16);
                        Framebuffer_fill_rect(fb, rect.left - len + 2, y,
                                              len, 1, 7);
                    }
                }
            }
            if (obj->flags24 & kFlagSelectable) {
                /* Thumb bitmaps 0x79 (horiz) / 0x78 (vert), masked. */
                const Picture *thumb =
                    DrawContext_picture(ctx, horiz ? 0x79 : 0x78);
                if (thumb) {
                    const int cx =
                        horiz ? (int)((int64_t)track.left +
                                      (int64_t)RectI_width(track) *
                                          value / 0x400)
                              : (int)(((int64_t)rect.left + rect.right) /
                                      2);
                    const int cy =
                        horiz ? (int)(((int64_t)rect.top + rect.bottom) /
                                      2)
                              : (int)((int64_t)track.bottom -
                                      (int64_t)RectI_height(track) *
                                          value / 0x400);
                    blit_picture(fb, thumb, cx - thumb->width / 2,
                                 cy - thumb->height / 2,
                                 sl_optional_recti_none(),
                                 sl_optional_u8_some(thumb->byte3));
                    if (stats) ++stats->bitmaps_drawn;
                }
            }
            if (horiz) {
                /* Session 59: threshold-marker strip
                 * (helper 9:0x6f22, Variables animal
                 * health/food/water/age).  Original: strip
                 * at (authored left-3, authored top-10),
                 * width (authored right+3)-authored left,
                 * height 8, filled colour 8; bitmap 7365
                 * at (width-6)*hi/max and 7366 at
                 * (width-6)*lo/max, each clamped to max
                 * and skipped when zero; both zero = no
                 * strip.  rect here is the expanded gauge
                 * rect (authored + (-4,-6,+6,+6)), so the
                 * strip lands at rect.left+1, rect.top-4
                 * with width RectI_width(rect)-7. */
                int m_hi = 0, m_lo = 0, m_max = 0;
                if (draw_options_gauge_markers(
                        &ctx->options, id, &m_hi, &m_lo,
                        &m_max) &&
                    (m_hi != 0 || m_lo != 0) && m_max > 0) {
                    const int sx = rect.left + 1;
                    const int sy = rect.top - 4;
                    const int sw = RectI_width(rect) - 7;
                    if (sw > 6) {
                        Framebuffer_fill_rect(fb, sx, sy, sw, 8,
                                              8);
                        const int thr[2] = {m_hi, m_lo};
                        for (int i = 0; i < 2; ++i) {
                            if (thr[i] == 0) continue;
                            int t = thr[i];
                            if (t > m_max) t = m_max;
                            if (t < 0) t = 0;
                            const int mx =
                                sx + (sw - 6) * t / m_max;
                            const Picture *mark =
                                DrawContext_picture(
                                    ctx, i == 0 ? 7365 : 7366);
                            if (mark) {
                                blit_picture(
                                    fb, mark, mx, sy,
                                    sl_optional_recti_none(),
                                    sl_optional_u8_some(
                                        mark->byte3));
                                if (stats)
                                    ++stats->bitmaps_drawn;
                            } else {
                                /* No-data fallback: a tick
                                 * so the threshold stays
                                 * visible without art. */
                                Framebuffer_fill_rect(
                                    fb, mx, sy, 2, 8,
                                    i == 0 ? 2 : 1);
                            }
                        }
                    }
                }
            }
            if (stats) ++stats->gauges_drawn;
            break;
        }
        case 4:   /* list (original: "JunkObject: List") */
        case 7:   /* slider (original: "JunkObject: Slider") */
        case 8: { /* slider variant in disc archive */
            ui_draw_fill_inclusive(fb, rect, color.bg);
            ui_draw_bevel(fb, rect, true, 1);
            if (obj->type != 4) { /* placeholder thumb at centre */
                const int cx =
                    (int)(((int64_t)rect.left + rect.right) / 2);
                const int cy =
                    (int)(((int64_t)rect.top + rect.bottom) / 2);
                const RectI thumb =
                    RectI_make(cx - 3, cy - 3, cx + 3, cy + 3);
                ui_draw_fill_inclusive(fb, thumb, 8);
                ui_draw_bevel(fb, thumb, false, 1);
            }
            if (stats) ++stats->placeholders;
            break;
        }
        default: /* type 0x0a and anything unrecovered: no draw case */
            handled = false;
            if (stats) ++stats->placeholders;
            break;
    }
    /* Selected type-1/6 objects are inverted (_GRectInv tail of
     * _win_DrawObjectI). */
    if (selected && (obj->type == 1 || obj->type == 6)) {
        /* Sweep 5: clamp to the framebuffer; an extreme rect
         * iterated billions of off-screen pixels (and x++ at
         * INT_MAX was UB). */
        const int iy0 = rect.top > 0 ? rect.top : 0;
        const int iy1 = rect.bottom < fb->height - 1 ? rect.bottom
                                                     : fb->height - 1;
        const int ix0 = rect.left > 0 ? rect.left : 0;
        const int ix1 = rect.right < fb->width - 1 ? rect.right
                                                   : fb->width - 1;
        for (int y = iy0; y <= iy1; ++y) {
            for (int x = ix0; x <= ix1; ++x) {
                uint8_t px = 0;
                if (Framebuffer_get_pixel(fb, x, y, &px))
                    Framebuffer_set_pixel(fb, x, y, (uint8_t)(px ^ 0x0f));
            }
        }
    }
    if (stats && handled) {
        ++stats->objects_drawn;
        draw_stats_increment_type(stats, obj->type);
    }
    return handled;
}

static RectI ui_draw_screen_rect(const ObjectDef *o, int origin_x,
                                 int origin_y) {
    RectI r = RectI_make(origin_x + o->client_rect[0],
                         origin_y + o->client_rect[1],
                         origin_x + o->client_rect[2],
                         origin_y + o->client_rect[3]);
    /* _win_DrawWindow gauge expansion. */
    if (o->type == 0x17) {
        r.left -= 4; r.top -= 6; r.right += 6; r.bottom += 6;
    } else if (o->type == 0x18) {
        r.left -= 6; r.top -= 6; r.right += 6; r.bottom += 6;
    }
    return r;
}

void draw_window(Framebuffer *fb, DrawContext *ctx, const WindowDef *window,
                 int origin_x, int origin_y, DrawStats *stats,
                 HitRectVec *hits) {
    /* Sweep 5: clamp origin (see census_object_rect). */
    if (origin_x > 1000000) origin_x = 1000000;
    if (origin_x < -1000000) origin_x = -1000000;
    if (origin_y > 1000000) origin_y = 1000000;
    if (origin_y < -1000000) origin_y = -1000000;
    if (stats) ++stats->windows_drawn;
    if (ctx->options.fill_window_background && window->objects.size > 0) {
        const ObjectDef *frame = &window->objects.data[0];
        const ColorEntry c =
            WinColors_get(&ctx->colors, object_color_index(frame, false));
        /* Session 39: the fill must land on the frame object
         * itself.  Real WINGALF frames sit at client (-2,-18)
         * (title strip above the client origin), so filling
         * from the origin shifted every panel background
         * (+2,+18): a grey strip below/right of each panel,
         * erasing the map legend under the Attractor.  Fall
         * back to the window rect only when the frame rect
         * never resolved. */
        const RectI bg =
            frame->rect_resolved &&
                    frame->client_rect[2] >= frame->client_rect[0] &&
                    frame->client_rect[3] >= frame->client_rect[1]
                ? RectI_make(origin_x + frame->client_rect[0],
                             origin_y + frame->client_rect[1],
                             origin_x + frame->client_rect[2],
                             origin_y + frame->client_rect[3])
                : RectI_make(origin_x, origin_y,
                             origin_x +
                                 (window->rect[2] - window->rect[0]),
                             origin_y +
                                 (window->rect[3] - window->rect[1]));
        ui_draw_fill_inclusive(fb, bg, c.bg);
    }
    for (size_t i = 0; i < window->objects.size; ++i) {
        const ObjectDef *obj = &window->objects.data[i];
        if (stats) ++stats->objects_seen;
        bool visible = (obj->flags24 & kFlagVisible) != 0;
        bool visible_override = false;
        if (draw_options_visible_override(
                &ctx->options, (window->index << 8) | obj->index,
                &visible_override))
            visible = visible_override;
        if (!visible) {
            if (stats) ++stats->objects_skipped_invisible;
            continue;
        }
        if (stats) ++stats->objects_visible;
        const RectI rect = ui_draw_screen_rect(obj, origin_x, origin_y);
        /* Object 0 is the frame; DrawWindow only draws it when it
         * is a bitmap (type 6).  Other frame types are the
         * background fill above (reconstructed erase). */
        if (obj->index == 0 && obj->type != 6 && obj->type != 0x0f &&
            obj->type != 2) {
            if (stats) {
                ++stats->objects_drawn;
                draw_stats_increment_type(stats, obj->type);
                ++stats->frames_drawn;
            }
        } else {
            draw_object(fb, ctx, window, obj, rect, stats);
        }
        if (hits) {
            HitRect h;
            HitRect_init(&h);
            h.id = (window->index << 8) | obj->index;
            h.window_index = window->index;
            h.object_index = obj->index;
            h.rect = rect;
            h.type = obj->type;
            h.flags24 = obj->flags24;
            h.flags25 = obj->flags25;
            h.group = obj->group;
            h.selected = (obj->flags24 & kFlagSelected) != 0;
            SL_VEC_PUSH(*hits, h);
            if (stats) ++stats->hit_rects;
        }
    }
    /* Session 48: gauge expansion (ui_draw_screen_rect) grows
     * a horizontal gauge 6px up over the label authored just
     * above it (Plant Genome right column: Health/Food/Water/
     * Mutation Rate/Maximum Size/Old Age labels sit 4px above
     * their gauges), and gauges draw after labels, so the bar
     * painted over the bottom half of those words.  Redraw
     * visible plain-text labels that intersect a visible
     * gauge's expanded rect, as session 44 redrew census
     * group-5 labels over chart bars.  Labels elsewhere are
     * untouched, so other surfaces' pixels do not change. */
    for (size_t i = 0; i < window->objects.size; ++i) {
        const ObjectDef *label = &window->objects.data[i];
        if (label->type != 9) continue;
        bool visible = (label->flags24 & kFlagVisible) != 0;
        bool visible_override = false;
        if (draw_options_visible_override(
                &ctx->options, (window->index << 8) | label->index,
                &visible_override))
            visible = visible_override;
        if (!visible) continue;
        const RectI lr =
            ui_draw_screen_rect(label, origin_x, origin_y);
        bool over_gauge = false;
        for (size_t j = 0; j < window->objects.size && !over_gauge;
             ++j) {
            const ObjectDef *gauge = &window->objects.data[j];
            if (gauge->type != 0x17 && gauge->type != 0x18)
                continue;
            bool gvisible = (gauge->flags24 & kFlagVisible) != 0;
            bool goverride = false;
            if (draw_options_visible_override(
                    &ctx->options,
                    (window->index << 8) | gauge->index,
                    &goverride))
                gvisible = goverride;
            if (!gvisible) continue;
            const RectI gr =
                ui_draw_screen_rect(gauge, origin_x, origin_y);
            over_gauge = lr.left <= gr.right && gr.left <= lr.right &&
                         lr.top <= gr.bottom && gr.top <= lr.bottom;
        }
        if (over_gauge)
            draw_object(fb, ctx, window, label, lr, NULL);
    }
}

size_t register_drawn_objects(GameInputHandler *handler,
                              const HitRectVec *hits, bool all_objects) {
    size_t n = 0;
    for (size_t i = 0; i < hits->size; ++i) {
        const HitRect *h = &hits->data[i];
        UiObject u;
        UiObject_init(&u);
        u.id = h->id;
        u.kind = (UiWindowKind)h->window_index;
        u.rect.left = (int16_t)h->rect.left;
        u.rect.top = (int16_t)h->rect.top;
        u.rect.right = (int16_t)(h->rect.right + 1);
        u.rect.bottom = (int16_t)(h->rect.bottom + 1);
        u.type = h->type;
        u.flags24 = h->flags24;
        u.flags25 = h->flags25;
        u.group = h->group;
        u.selected = h->selected;
        u.visible = all_objects || HitRect_selectable(h);
        GameInputHandler_add_object(handler, &u);
        ++n;
    }
    return n;
}

void draw_dashboard_species_strip(Framebuffer *fb, DrawContext *ctx,
                                  RectI strip, const SpeciesSlot *species,
                                  size_t species_count, int scroll_offset,
                                  int selected_index, DrawStats *stats,
                                  HitRectVec *hits, int hit_id_base) {
    draw_dashboard_species_strip_ex(fb, ctx, strip, species,
                                    species_count, scroll_offset,
                                    selected_index, stats, hits,
                                    hit_id_base, NULL);
}
void draw_dashboard_species_strip_ex(Framebuffer *fb, DrawContext *ctx,
                                     RectI strip,
                                     const SpeciesSlot *species,
                                     size_t species_count,
                                     int scroll_offset, int selected_index,
                                     DrawStats *stats, HitRectVec *hits,
                                     int hit_id_base,
                                     const UiTileDrawHook *tile_draw) {
    const int total = (int)species_count;
    scroll_offset =
        sl_max_i(0, sl_min_i(scroll_offset,
                             sl_max_i(0, total - kDashboardSlots)));
    for (int slot = 0; slot < kDashboardSlots; ++slot) {
        const int idx = scroll_offset + slot;
        const int x = strip.left + slot * kDashboardPitch;
        const RectI cell = RectI_make(x, strip.top,
                                      x + kDashboardPitch - 1,
                                      strip.top + kDashboardPitch - 1);
        ui_draw_fill_inclusive(fb, cell, 8);
        ui_draw_outline_inclusive(fb, cell, 0, 1);
        if (idx < total && species[idx].present) {
            const SpeciesSlot *s = &species[idx];
            const Picture *pic = s->picture_id > 0
                                     ? DrawContext_picture(ctx, s->picture_id)
                                     : NULL;
            if (tile_draw && tile_draw->fn && s->tile_id >= 0 &&
                tile_draw->fn(tile_draw->ctx, fb, s->tile_id, x + 1,
                              strip.top + 1)) {
                if (stats) ++stats->bitmaps_drawn;
            } else if (pic) {
                blit_picture(fb, pic, x + 1, strip.top + 1,
                             sl_optional_recti_some(RectI_make(
                                 x + 1, strip.top + 1, x + 16,
                                 strip.top + 16)),
                             pic->type == 3
                                 ? sl_optional_u8_some(pic->byte3)
                                 : sl_optional_u8_none());
                if (stats) ++stats->bitmaps_drawn;
            } else {
                /* Placeholder tile (reconstructed). */
                ui_draw_fill_inclusive(
                    fb, RectI_make(x + 1, strip.top + 1, x + 16,
                                   strip.top + 16),
                    s->color);
                if (s->name.size > 0) {
                    const ResolvedFont f = resolve_font(&ctx->fonts, 1);
                    draw_text_justified(
                        fb,
                        RectI_make(x + 1, strip.top + 1, x + 16,
                                   strip.top + 16),
                        sl_string_view_n(sl_string_cstr(&s->name), 1), &f, 0,
                        sl_optional_u8_none());
                }
                if (stats) ++stats->placeholders;
            }
        }
        if (idx < total && species[idx].present &&
            RectI_height(strip) >= 30) {
            /* Manual: colour rectangle + ON/OFF toggle under icon. */
            Framebuffer_fill_rect(fb, x + 1, strip.top + 18, 15, 3,
                                  species[idx].color);
            /* Session 29 item 5: original ON (7356) / OFF
             * (7357) caption pictures (_ProcRibbonEvent draws
             * 0x1cbc + (value == 0) at the slot); the 2px
             * state bar remains the no-data fallback. */
            const Picture *onoff = DrawContext_picture(
                ctx, species[idx].display_on ? 7356 : 7357);
            if (onoff && RectI_height(strip) >= 34) {
                blit_picture(fb, onoff, x, strip.top + 22,
                             sl_optional_recti_none(),
                             sl_optional_u8_none());
                if (stats) ++stats->bitmaps_drawn;
            } else {
                Framebuffer_fill_rect(
                    fb, x + 1, strip.top + 22, 15, 2,
                    species[idx].display_on ? 10 : 12);
            }
        }
        if (idx == selected_index)
            ui_draw_outline_inclusive(fb, cell, 0x0d, 2);
        if (hits) {
            HitRect h;
            HitRect_init(&h);
            h.id = hit_id_base + slot;
            h.window_index = hit_id_base >> 8;
            h.object_index = slot;
            h.rect = cell;
            h.type = 1;
            h.flags24 = (uint8_t)(kFlagVisible | kFlagSelectable);
            h.selected = idx == selected_index;
            SL_VEC_PUSH(*hits, h);
            if (stats) ++stats->hit_rects;
        }
    }
    if (ctx->options.show_scroll_thumb && total > kDashboardSlots) {
        /* Reconstructed scroll indicator under the strip. */
        const int track_w = kDashboardSlots * kDashboardPitch;
        const int thumb_w = track_w * kDashboardSlots / total;
        const int thumb_x = (int)(
            (int64_t)strip.left +
            (int64_t)(track_w - thumb_w) * scroll_offset /
                (total - kDashboardSlots));
        Framebuffer_fill_rect(fb, strip.left,
                              strip.top + kDashboardPitch + 1, track_w, 3, 7);
        Framebuffer_fill_rect(fb, thumb_x, strip.top + kDashboardPitch + 1,
                              thumb_w, 3, 0);
    }
}

void draw_species_scroll_list(Framebuffer *fb, DrawContext *ctx, RectI area,
                              const SpeciesSlot *species,
                              size_t species_count, int scroll_offset,
                              int selected_index, int row_height,
                              DrawStats *stats, HitRectVec *hits,
                              int hit_id_base) {
    /* Sweep 5: row_height 0 divided by zero; negative was nonsense. */
    if (row_height <= 0) return;
    const int rows = sl_max_i(0, RectI_height(area) / row_height);
    const int total = (int)species_count;
    scroll_offset =
        sl_max_i(0, sl_min_i(scroll_offset, sl_max_i(0, total - rows)));
    ui_draw_fill_inclusive(fb, area, 15);
    ui_draw_bevel(fb, area, true, 1);
    for (int row = 0; row < rows; ++row) {
        const int idx = scroll_offset + row;
        if (idx >= total) break;
        const SpeciesSlot *s = &species[idx];
        const RectI cell =
            RectI_make(area.left + 1, area.top + 1 + row * row_height,
                       area.right - 1,
                       area.top + row * row_height + row_height - 1);
        if (idx == selected_index) ui_draw_fill_inclusive(fb, cell, 8);
        if (s->present) {
            ui_draw_fill_inclusive(
                fb,
                RectI_make(cell.left + 1, cell.top + 1, cell.left + 16,
                           cell.top + 16),
                s->color);
            const ResolvedFont f = resolve_font(&ctx->fonts, 1);
            draw_text_clipped(
                fb, cell, cell.left + 20, cell.top + 2,
                sl_string_view_n(sl_string_cstr(&s->name), s->name.size), &f,
                0, sl_optional_u8_none());
            if (stats) ++stats->text_drawn;
        }
        if (hits) {
            HitRect h;
            HitRect_init(&h);
            h.id = hit_id_base + row;
            h.window_index = hit_id_base >> 8;
            h.object_index = row;
            h.rect = cell;
            h.type = 1;
            h.flags24 = (uint8_t)(kFlagVisible | kFlagSelectable);
            h.selected = idx == selected_index;
            SL_VEC_PUSH(*hits, h);
            if (stats) ++stats->hit_rects;
        }
    }
    if (total > rows && rows > 0) {
        /* Scrollbar track + thumb (reconstructed). */
        const int track_x = area.right - 9;
        Framebuffer_fill_rect(fb, track_x, area.top + 1, 8,
                              RectI_height(area) - 2, 7);
        const int thumb_h = sl_max_i(
            8, (int)(((int64_t)RectI_height(area) - 2) * rows / total));
        const int thumb_y = (int)(
            (int64_t)area.top + 1 +
            ((int64_t)RectI_height(area) - 2 - thumb_h) *
                scroll_offset / sl_max_i(1, total - rows));
        Framebuffer_fill_rect(fb, track_x + 1, thumb_y, 6, thumb_h, 8);
        ui_draw_bevel(fb,
                      RectI_make(track_x + 1, thumb_y, track_x + 6,
                                 thumb_y + thumb_h - 1),
                      false, 1);
    }
}

void draw_main_screen(Framebuffer *fb, DrawContext *ctx,
                      const WingalfWindows *windows,
                      const MainScreenOptions *opts, DrawStats *stats,
                      HitRectVec *hits) {
    Framebuffer_clear(fb, opts->background);
    draw_main_screen_at(fb, ctx, windows, opts, stats, hits, 0, 0);
}

void draw_main_screen_at(Framebuffer *fb, DrawContext *ctx,
                         const WingalfWindows *windows,
                         const MainScreenOptions *opts,
                         DrawStats *stats, HitRectVec *hits,
                         int origin_x, int origin_y) {
    if (!fb || !ctx || !windows || !opts) return;
    /* Session 26: live dashboard format values.  Object ids are
     * disc window 3 (map ribbon) / 4 (edit ribbon) format objects:
     * tick/day/year %d, info %s, species name %s, plant/animal %s,
     * "Version %d".  Overrides are caller-cleared per frame; setting
     * them here keeps every main-screen caller correct. */
    if (opts->have_clock) {
        const int base = opts->mode == MainMode_Map ? 0x300 : 0x400;
        char buf[32];
        const int t_off = opts->mode == MainMode_Map ? 0x16 : 0x1c;
        snprintf(buf, sizeof buf, "%d", opts->tick);
        DrawOptions_set_text_override(&ctx->options, base + t_off, buf);
        snprintf(buf, sizeof buf, "%d", opts->day);
        DrawOptions_set_text_override(&ctx->options, base + t_off + 1,
                                      buf);
        snprintf(buf, sizeof buf, "%d", opts->year);
        DrawOptions_set_text_override(&ctx->options, base + t_off + 2,
                                      buf);
        const int info_off = opts->mode == MainMode_Map ? 0x1a : 0x1b;
        const int name_off = opts->mode == MainMode_Map ? 0x1c : 0x23;
        if (opts->species_info.size > 0)
            DrawOptions_set_text_override(
                &ctx->options, base + info_off,
                sl_string_cstr(&opts->species_info));
        if (opts->species_kind.size > 0)
            DrawOptions_set_text_override(
                &ctx->options, base + name_off,
                sl_string_cstr(&opts->species_kind));
        if (opts->species_name.size > 0) {
            DrawOptions_set_text_override(
                &ctx->options, base + name_off + 1,
                sl_string_cstr(&opts->species_name));
            snprintf(buf, sizeof buf, "Version %d",
                     opts->species_version);
            DrawOptions_set_text_override(&ctx->options, base + name_off + 2,
                                          buf);
        }
    }
    const int main_idx = opts->mode == MainMode_Map ? 1 : 0;
    const int ribbon_idx = opts->mode == MainMode_Map ? 3 : 4;
    const int strip_obj = opts->mode == MainMode_Map ? 0x24 : 0x28;
    const int clock_obj = opts->mode == MainMode_Map ? 0x19 : 0x27;
    const int idxs[2] = {main_idx, ribbon_idx};
    for (int i = 0; i < 2; ++i) {
        const WindowDef *w = WingalfWindows_find(windows, idxs[i]);
        if (!w) continue;
        draw_window(fb, ctx, w, origin_x + w->rect[0],
                    origin_y + w->rect[1], stats, hits);
    }
    const WindowDef *ribbon = WingalfWindows_find(windows, ribbon_idx);
    if (!ribbon) return;
    RectI strip_rect = RectI_make(0, 0, 0, 0); /* guarded by has_strip */
    RectI clock_rect = RectI_make(0, 0, 0, 0); /* guarded by has_clock */
    bool has_strip = false;
    bool has_clock = false;
    const int wanted[2] = {strip_obj, clock_obj};
    for (int i = 0; i < 2; ++i) {
        const int obj_index = wanted[i];
        if (obj_index < 0 || obj_index >= (int)ribbon->objects.size)
            continue;
        const ObjectDef *o = &ribbon->objects.data[obj_index];
        if (!o->rect_resolved) continue;
        const RectI r = RectI_make(
            origin_x + ribbon->rect[0] + o->client_rect[0],
            origin_y + ribbon->rect[1] + o->client_rect[1],
            origin_x + ribbon->rect[0] + o->client_rect[2],
            origin_y + ribbon->rect[1] + o->client_rect[3]);
        if (i == 0) {
            strip_rect = r;
            has_strip = true;
        } else {
            clock_rect = r;
            has_clock = true;
        }
    }
    if (has_strip) {
        draw_dashboard_species_strip_ex(
            fb, ctx, strip_rect, opts->species.data, opts->species.size,
            opts->species_scroll, opts->species_selected, stats, hits,
            (ribbon_idx << 16) | (strip_obj << 8), &opts->tile_draw);
    }
    if (has_clock) {
        const Picture *pic = DrawContext_picture(ctx, 0x1cb2);
        if (pic) {
            blit_picture(fb, pic, clock_rect.left, clock_rect.top,
                         sl_optional_recti_none(), sl_optional_u8_none());
            if (stats) ++stats->bitmaps_drawn;
            if (opts->have_clock) {
                /* Session 29 item 5: _win_DrawRibbon clock --
                 * face 7346 (0x1cb2), sun 7344 and moon 7345
                 * mask pictures at opposite ends of the
                 * time-of-day angle; at tick 0 the season
                 * picture 7340+(_gTheSeason>>6) replaces the
                 * hands at the moon position.  Positions use
                 * the session-26 16-direction table (geometry
                 * reconstructed, pictures original).  The
                 * invented hand remains only as no-data
                 * fallback. */
                static const int kDir[16][2] = {
                    {0,-10},{4,-9},{7,-7},{9,-4},{10,0},{9,4},{7,7},
                    {4,9},{0,10},{-4,9},{-7,7},{-9,4},{-10,0},
                    {-9,-4},{-7,-7},{-4,-9}};
                const int cx = (clock_rect.left + clock_rect.right) / 2;
                const int cy = (clock_rect.top + clock_rect.bottom) / 2;
                int dir = (opts->clock_permille * 16 / 1000 + 8) % 16;
                if (dir < 0) dir += 16;
                const int ex = cx + kDir[dir][0] * 2;
                const int ey = cy + kDir[dir][1] * 2;
                const int mx = cx - kDir[dir][0] * 2;
                const int my = cy - kDir[dir][1] * 2;
                bool drew_pics = false;
                if (opts->tick == 0) {
                    const Picture *season = DrawContext_picture(
                        ctx, 7340 + (opts->season_quarter & 3));
                    if (season) {
                        blit_picture(fb, season,
                                     mx - season->width / 2,
                                     my - season->height / 2,
                                     sl_optional_recti_some(
                                         clock_rect),
                                     sl_optional_u8_some(13));
                        if (stats) ++stats->bitmaps_drawn;
                        drew_pics = true;
                    }
                } else {
                    const Picture *sun =
                        DrawContext_picture(ctx, 7344);
                    const Picture *moon =
                        DrawContext_picture(ctx, 7345);
                    if (sun && moon) {
                        blit_picture(fb, sun, ex - sun->width / 2,
                                     ey - sun->height / 2,
                                     sl_optional_recti_some(
                                         clock_rect),
                                     sl_optional_u8_some(13));
                        blit_picture(fb, moon,
                                     mx - moon->width / 2,
                                     my - moon->height / 2,
                                     sl_optional_recti_some(
                                         clock_rect),
                                     sl_optional_u8_some(13));
                        if (stats) stats->bitmaps_drawn += 2;
                        drew_pics = true;
                    }
                }
                if (!drew_pics) {
                    for (int i = 0; i <= 20; ++i) {
                        const int px = cx + (ex - cx) * i / 20;
                        const int py = cy + (ey - cy) * i / 20;
                        Framebuffer_fill_rect(fb, px - 1, py - 1, 3,
                                              3, 12);
                    }
                    Framebuffer_fill_rect(fb, cx - 2, cy - 2, 5, 5,
                                          0);
                }
            }
        }
    }
}
