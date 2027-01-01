#include "lifemap.h"


int16_t get_edit_box_center(const LifemapState *s,
                                 int16_t axis) {
    if (axis != 0)
        return (int16_t)(s->edit_origin_x +
                                         s->edit_width / 2);
    return (int16_t)(s->edit_origin_y +
                                     s->edit_height / 2);
}

void frame_array_dirty(LifemapState *s, uint8_t* dirty,
                       size_t dirty_size, int32_t x,
                       int32_t y) {
    x -= s->edit_origin_x;
    y -= s->edit_origin_y;
    if (x < 0 || y < 0 || x >= s->edit_width || y >= s->edit_height)
        return;
    uint16_t index = (uint16_t)(
        (uint16_t)(s->edit_width) *
            (uint16_t)(y) +
        (uint16_t)(x));
    if (index < dirty_size) dirty[index] = 1;
    s->map_needs_redraw = 1;
}

static bool water_neighbor(const uint8_t *cell_lo, size_t size, int64_t i) {
    return i >= 0 && (uint64_t)(i) < size && (cell_lo[i] & 0x40);
}

void count_water_neighbors(LifemapState *s, const uint8_t* cell_lo,
                           size_t size, int32_t cell,
                           int32_t row, int32_t col,
                           int32_t cols, int32_t rows_m1,
                           int32_t cols_m1) {
    s->wet_nabe = 0;
    if (row != 0 && water_neighbor(cell_lo, size, (int64_t)(cell) - cols))
        s->wet_nabe = 8;
    if (row < rows_m1 && water_neighbor(cell_lo, size, (int64_t)(cell) + cols))
        s->wet_nabe = (int16_t)(s->wet_nabe + 4);
    if (col < cols_m1 && water_neighbor(cell_lo, size, (int64_t)(cell) + 1))
        s->wet_nabe = (int16_t)(s->wet_nabe + 2);
    if (col != 0 && water_neighbor(cell_lo, size, (int64_t)(cell) - 1))
        s->wet_nabe = (int16_t)(s->wet_nabe + 1);
}

// --- Map rendering lift (session 5 slice C) ---------------------------
// Tables below are lifted constants: altitude dither from
// _InitializeDitherMaps 1:0x06ba (index 0 is never written and never
// read: _GetMapColors only indexes it when alt != 0); gradient
// tables from DGROUP (seg 15) initialized data at 0x03ae..0x03ed --
// note these are DGROUP, not seg14, verified via the SEGMENT
// relocation target of the ES-selector copies (notes/map_rendering.md).

// _gMapAltDitherLo 14:0xb974 / _gMapAltDitherHi 14:0xb45c, index
// alt>>3 (alt is 0x08..0x78 in steps of 8 when nonzero).
static const uint8_t kAltDitherLo[16] = {
    0x00, 0x66, 0x66, 0x36, 0x36, 0x33, 0x33, 0x73,
    0x73, 0x73, 0x77, 0x77, 0x87, 0x87, 0x87, 0xf8};
static const uint8_t kAltDitherHi[16] = {
    0x00, 0x66, 0x36, 0x63, 0x33, 0x33, 0x73, 0x63,
    0x37, 0x77, 0x77, 0x87, 0x37, 0x78, 0xf8, 0x8f};
// DGROUP gradient tables, index value>>3 (value 0..0x38).
static const uint8_t kMoistLo[8] = {0x66, 0xb6, 0xbb, 0xbb,
                                      0xab, 0xaa, 0x2a, 0x22};
static const uint8_t kMoistHi[8] = {0x66, 0x6b, 0xbb, 0xba,
                                      0xba, 0xaa, 0xa2, 0x22};
static const uint8_t kSoilLo[8] = {0x77, 0x76, 0x66, 0x66,
                                     0x63, 0x33, 0x30, 0x00};
static const uint8_t kSoilHi[8] = {0x77, 0x67, 0x66, 0x66,
                                     0x36, 0x33, 0x03, 0x00};
static const uint8_t kKrillLo[8] = {0x88, 0x8c, 0xcc, 0xcc,
                                      0x5c, 0x55, 0xd5, 0xdd};
static const uint8_t kKrillHi[8] = {0x88, 0xc8, 0xcc, 0xcc,
                                      0xc5, 0x55, 0x5d, 0xdd};
static const uint8_t kTempLo[8] = {0xff, 0xfb, 0xbb, 0xbb,
                                     0xb9, 0x99, 0x91, 0x11};
static const uint8_t kTempHi[8] = {0xff, 0xbf, 0xbb, 0x9b,
                                     0x9b, 0x99, 0x19, 0x11};

static uint8_t layer_byte(const uint8_t* layer, size_t size,
                        int64_t index) {
    if (layer == NULL || index < 0 ||
        (uint64_t)(index) >= size) {
        return 0;
    }
    return layer[(size_t)(index)];
}

static int16_t clamp_0_38(int32_t v) {
    if (v < 0) return 0;
    if (v > 0x38) return 0x38;
    return (int16_t)(v);
}


uint16_t conv_color(uint16_t color, uint8_t screen_depth) {
    if (screen_depth == 10) {
        return (uint16_t)(
            (color & 0xf0u) | kConvertColorTable[color & 0x0fu]);
    }
    return color;
}

SpeciesMapColor species_map_color(bool active, uint8_t record_color,
                                  uint8_t record_color_pair,
                                  bool mac_palette) {
    SpeciesMapColor out;
    SpeciesMapColor_init(&out);
    out.active = active;
    if (!mac_palette) {
        out.color_single = record_color;
        out.color_pair = record_color_pair;
        return out;
    }
    /* Record colours remap through the seg14 0x200 load table
     * (7:0x20d2), index0=13 -- not _ConvColor's 0x302 table
     * (index0=15).  s19 hunt6. */
    static const uint8_t kLoadRemap[16] = {13,11,9,1,13,5,4,12,
                                           10,2,3,6,8,7,7,0};
    out.color_single = kLoadRemap[record_color & 0x0f];
    out.color_pair = (uint8_t)(
        (kLoadRemap[(record_color_pair >> 4) & 0x0f] << 4) |
        kLoadRemap[record_color_pair & 0x0f]);
    return out;
}

static int quadrant_byte(const MapLayersView *layers, const MapModes *modes,
                         int32_t r, int32_t c) {
    const int sh = modes->cols_exp < 0 ? 0
                   : modes->cols_exp > 40 ? 40 : modes->cols_exp;
    const int64_t index = ((int64_t)(r) << sh) + c;
    return layer_byte(layers->cell_lo, layers->cell_lo_size, index) & 0x38;
}

MapCellValues get_map_cell_values(const MapLayersView *layers,
                                  const MapModes *modes,
                                  int32_t cell, int32_t row,
                                  int32_t col) {
    MapCellValues v;
    MapCellValues_init(&v);
    const uint8_t pres =
        layer_byte(layers->pres, layers->pres_size, cell);
    const uint8_t cell_lo =
        layer_byte(layers->cell_lo, layers->cell_lo_size, cell);
    v.alt = (int16_t)(
        (pres & (uint8_t)(modes->hill_on)) & 0x78);
    v.wet = (int16_t)(
        (cell_lo & (uint8_t)(modes->h2o_on)) & 0x40);

    // 2x2 quadrant fields: the four cellLo bytes of the even-aligned
    // 2x2 block each carry one climate quantity in bits 0x38.
    if (modes->moist_on != 0) {
        v.moist = clamp_0_38((int16_t)(quadrant_byte(layers, modes, row & ~1, col & ~1) +
                             modes->year_rain_factor));
    }
    if (modes->temp_on != 0) {
        v.temp = clamp_0_38((int16_t)(quadrant_byte(layers, modes, row & ~1, col | 1) +
                            modes->year_temp_factor));
    }
    if (modes->soil_on != 0) {
        v.soil = (int16_t)(quadrant_byte(layers, modes, row | 1, col & ~1));
    }
    if (modes->krill_on != 0) {
        v.krill = (int16_t)(quadrant_byte(layers, modes, row | 1, col | 1));
    }

    // Artifact type in pres bits 0..2, gated by the layer toggles
    // (house is ungated; bones/fire/plague have their own gates).
    const int art = pres & 7;
    v.art_mutagens = (art == 3) && (modes->mutagen_on & 1) != 0;
    v.art_toxins = (art == 4) && (modes->poison_on & 1) != 0;
    v.art_food = (art == 2) && (modes->food_on & 1) != 0;
    v.art_house = (art == 7);
    v.art_walls = (art == 1) && (modes->rock_on & 1) != 0;
    v.art_bones = (art == 5) && (modes->bio_on & 1) != 0;
    v.art_fire = (art == 6) && modes->fire_in_progress != 0;
    v.plague_here = modes->plague_in_progress != 0 &&
                    ((pres & 0x80) != 0 ||
                     layer_byte(layers->plague_cells,
                                layers->plague_cells_size,
                                cell) != 0);

    const uint8_t animal = layer_byte(
        layers->animal_cell, layers->animal_cell_size, cell);
    v.orgot_here = (animal & 0x80) != 0 && modes->bio_on != 0 &&
                   layers->animal_species[animal & 0x1f].active;
    const uint8_t plant =
        layer_byte(layers->plant_cell, layers->plant_cell_size, cell);
    v.plant_here = (plant & 0x80) != 0 && modes->bio_on != 0 &&
                   (plant & 0x60) != 0 &&
                   layers->plant_species[plant & 0x1f].active;
    if (modes->trail_on != 0) {
        const uint8_t trail = layer_byte(
            layers->trail_cell, layers->trail_cell_size, cell);
        v.trail_here = (trail & 0x20) != 0 &&
                       layers->animal_species[trail & 0x1f].active;
    }
    return v;
}

static MapCellColors make_map_cell_colors(uint8_t c1, uint8_t c2) {
    MapCellColors out;
    MapCellColors_init(&out);
    out.colors1 = c1;
    out.colors2 = c2;
    return out;
}
static MapCellColors solid_color(uint8_t c) {
    return make_map_cell_colors(c, c);
}
static MapCellColors species_color(const SpeciesMapColor *s, int zoom) {
    return solid_color(zoom == 1 ? s->color_single : s->color_pair);
}

MapCellColors get_map_colors(const MapLayersView *layers,
                             const MapCellValues *v,
                             const MapModes *modes, int32_t cell,
                             int zoom) {
    if (v->art_fire) return make_map_cell_colors(0x11, 0x99);
    if (v->art_bones) return solid_color(0xff);
    if (v->plague_here) return solid_color(0xdd);
    if (v->orgot_here) {
        const uint8_t animal = layer_byte(
            layers->animal_cell, layers->animal_cell_size, cell);
        return species_color(&layers->animal_species[animal & 0x1f], zoom);
    }
    /* _DrawMapCellx1 6:0x0814: plant before trail at zoom 1;
     * _GetMapColors (zoom>=2) is trail before plant. */
    if (zoom == 1 && v->plant_here) {
        const uint8_t plant = layer_byte(
            layers->plant_cell, layers->plant_cell_size, cell);
        return species_color(&layers->plant_species[plant & 0x1f], zoom);
    }
    if (v->trail_here) {
        const uint8_t trail = layer_byte(
            layers->trail_cell, layers->trail_cell_size, cell);
        return species_color(&layers->animal_species[trail & 0x1f], zoom);
    }
    if (v->plant_here) {
        const uint8_t plant = layer_byte(
            layers->plant_cell, layers->plant_cell_size, cell);
        return species_color(&layers->plant_species[plant & 0x1f], zoom);
    }
    if (v->art_walls) return solid_color(0x77);
    if (v->art_toxins) return solid_color(0x99);
    if (v->art_mutagens) return solid_color(0xbb);
    if (v->art_food) return solid_color(0x55);
    if (v->art_house) return solid_color(0x11);
    if (v->wet != 0) return solid_color(0x44);
    /* Zoom-1 switch pairs (_DrawMapCellx1 jump tables seg6
     * 0x976/0xa20/0xa98/0xbc0; soil matches zoom>=2 low
     * nibbles).  s19 hunt6. */
    static const uint8_t kAltX1[16][2] = {
        {6,6},{6,6},{6,3},{6,3},{6,3},{6,3},{3,3},{3,3},
        {3,3},{3,7},{3,7},{3,7},{7,8},{7,8},{7,8},{8,15}};
    static const uint8_t kTempX1[8][2] = {{15,15},{15,11},{11,11},
        {11,9},{11,9},{9,9},{9,1},{1,1}};
    static const uint8_t kMoistX1[8][2] = {{6,6},{11,6},{11,11},
        {10,11},{10,11},{10,10},{2,10},{2,2}};
    static const uint8_t kKrillX1[8][2] = {{8,8},{4,8},{4,4},
        {4,5},{4,5},{5,5},{5,13},{13,13}};
    if (v->alt != 0) {
        const int i = (v->alt >> 3) & 0x0f;
        if (zoom == 1) return make_map_cell_colors(kAltX1[i][0], kAltX1[i][1]);
        return make_map_cell_colors(kAltDitherLo[i], kAltDitherHi[i]);
    }
    if (modes->temp_on != 0) {
        const int i = (v->temp >> 3) & 7;
        if (zoom == 1) return make_map_cell_colors(kTempX1[i][0], kTempX1[i][1]);
        return make_map_cell_colors(kTempLo[i], kTempHi[i]);
    }
    if (modes->moist_on != 0) {
        const int i = (v->moist >> 3) & 7;
        if (zoom == 1) return make_map_cell_colors(kMoistX1[i][0], kMoistX1[i][1]);
        return make_map_cell_colors(kMoistLo[i], kMoistHi[i]);
    }
    if (modes->soil_on != 0) {
        const int i = (v->soil >> 3) & 7;
        return make_map_cell_colors(kSoilLo[i], kSoilHi[i]);
    }
    if (modes->krill_on != 0) {
        const int i = (v->krill >> 3) & 7;
        if (zoom == 1) return make_map_cell_colors(kKrillX1[i][0], kKrillX1[i][1]);
        return make_map_cell_colors(kKrillLo[i], kKrillHi[i]);
    }
    return solid_color(0x66);
}

int map_zoom_for_world_size(int16_t world_size) {
    /* 6:0x26e2: 0x10->x1, 0->x8, 1->x4, 4->x2, else no draw. */
    if (world_size == 0x10) return 1;
    if (world_size == 0) return 8;
    if (world_size == 1) return 4;
    if (world_size == 4) return 2;
    return 0;
}

int map_cols_for_zoom(int zoom) {
    if (zoom <= 0) return 0;
    return 512 / zoom;
}

void draw_map_cell(uint8_t* pixels, int width, int height,
                   int stride, int col, int row, int zoom,
                   uint8_t colors1, uint8_t colors2) {
    if (pixels == NULL || width <= 0 || height <= 0 || stride <= 0 ||
        zoom <= 0) {
        return;
    }
    const uint8_t c1 = (uint8_t)(colors1 & 0x0f);
    const uint8_t c2 = (uint8_t)(colors2 & 0x0f);
    /* Sweep 5: clip in int64 before iterating (col*zoom overflowed
     * int; a huge zoom iterated billions of off-screen pixels).
     * stride < width would write past the caller's rows; the only
     * caller passes stride == width, and a smaller stride is now
     * rejected instead of corrupting the buffer. */
    if (stride < width) return;
    const int64_t x0 = (int64_t)col * zoom;
    const int64_t y0 = (int64_t)row * zoom;
    const int64_t px_lo = x0 < 0 ? -x0 : 0;
    const int64_t py_lo = y0 < 0 ? -y0 : 0;
    const int64_t px_hi = zoom < width - x0 ? zoom : width - x0;
    const int64_t py_hi = zoom < height - y0 ? zoom : height - y0;
    for (int64_t py = py_lo; py < py_hi; ++py) {
        const int64_t y = y0 + py;
        for (int64_t px = px_lo; px < px_hi; ++px) {
            const int64_t x = x0 + px;
            uint8_t c;
            if (zoom == 1) {
                c = ((col + row) & 1) ? c1 : c2;
            } else {
                c = ((px + py) & 1) ? c1 : c2;
            }
            pixels[(size_t)y * (size_t)stride + (size_t)x] = c;
        }
    }
}

int draw_the_map(const MapLayersView *layers, const MapModes *modes,
                 int cols, int rows, int zoom, uint8_t* pixels,
                 int width, int height, int stride,
                 uint8_t* dirty_cell_lo) {
    if (cols <= 0 || rows <= 0 || zoom <= 0 || pixels == NULL) {
        return 0;
    }
    /* Sweep 5: worlds are capped at 2^20 cells (world.c); a crafted
     * cols/rows pair beyond that overflowed row*cols and hung the
     * renderer.  Reject instead of iterating. */
    if ((int64_t)cols * (int64_t)rows > (int64_t)1 << 20) return 0;
    int drawn = 0;
    for (int row = 0; row < rows; ++row) {
        for (int col = 0; col < cols; ++col) {
            const int32_t cell = (int32_t)((int64_t)row * cols + col);
            if (dirty_cell_lo != NULL) {
                if ((dirty_cell_lo[cell] & 0x04) == 0) continue;
                dirty_cell_lo[cell] =
                    (uint8_t)(dirty_cell_lo[cell] & 0xfb);
            }
            const MapCellValues values =
                get_map_cell_values(layers, modes, cell, row, col);
            const MapCellColors colors =
                get_map_colors(layers, &values, modes, cell, zoom);
            draw_map_cell(pixels, width, height, stride, col, row, zoom,
                          colors.colors1, colors.colors2);
            ++drawn;
        }
    }
    return drawn;
}


/* --- Session 33 readable map style (see lifemap.h) ----------- */

static void readable_fill(uint8_t *pixels, int width, int height,
                          int stride, int x, int y, int w, int h,
                          uint8_t index) {
    for (int yy = y; yy < y + h; ++yy) {
        if (yy < 0 || yy >= height) continue;
        for (int xx = x; xx < x + w; ++xx) {
            if (xx < 0 || xx >= width) continue;
            pixels[(size_t)yy * (size_t)stride + (size_t)xx] = index;
        }
    }
}

static uint8_t readable_species_index(const SpeciesMapColor *s) {
    return (uint8_t)(kReadableSpeciesBase + (s->color_pair & 0x0f));
}

int draw_the_map_readable(const MapLayersView *layers,
                          const MapModes *modes, int cols, int rows,
                          int zoom, uint8_t *pixels, int width,
                          int height, int stride) {
    if (cols <= 0 || rows <= 0 || zoom <= 0 || pixels == NULL ||
        width <= 0 || height <= 0 || stride < width) {
        return 0;
    }
    if ((int64_t)cols * (int64_t)rows > (int64_t)1 << 20) return 0;
    int drawn = 0;
    for (int row = 0; row < rows; ++row) {
        for (int col = 0; col < cols; ++col) {
            const int32_t cell =
                (int32_t)((int64_t)row * cols + col);
            const MapCellValues v =
                get_map_cell_values(layers, modes, cell, row, col);
            const int x = col * zoom, y = row * zoom;

            /* Terrain first: the base a new player reads as
             * land/water/wall before any life marker.  Climate
             * layers, when the player turns one on, tint the
             * base through the muted species ramp instead of
             * the classic saturated gradient dither. */
            uint8_t base;
            if (v.art_walls) {
                base = kReadableWall;
            } else if (v.art_house) {
                base = kReadableHouse;
            } else if (v.wet != 0) {
                base = kReadableWater;
            } else if (modes->temp_on != 0 || modes->moist_on != 0 ||
                       modes->soil_on != 0 || modes->krill_on != 0) {
                /* Session 49: readable climate ramp.  The old
                 * tint fed the classic dither nibble through
                 * the species palette, so temperature read as
                 * saturated red/purple/green patches with no
                 * low-to-high order.  Each gradient layer now
                 * maps its 8 levels onto a muted ordered ramp
                 * (temp cold blue -> hot maroon, moist/krill
                 * dry -> wet blue, soil poor -> rich), matching
                 * the ribbon Low-High key.  Priority follows
                 * get_map_colors (temp, moist, soil, krill). */
                static const uint8_t kTempRamp[8] = {
                    kReadableSpeciesBase + 12,
                    kReadableSpeciesBase + 14,
                    kReadableSpeciesBase + 2,
                    kReadableSpeciesBase + 10,
                    kReadableSpeciesBase + 11, kReadableMutagen,
                    kReadableSpeciesBase + 9,
                    kReadableSpeciesBase + 1};
                static const uint8_t kWetRamp[8] = {
                    kReadableLandDry, kReadableSpeciesBase + 3,
                    kReadableSpeciesBase + 2,
                    kReadableSpeciesBase + 6,
                    kReadableSpeciesBase + 14,
                    kReadableSpeciesBase + 12,
                    kReadableSpeciesBase + 4, kReadableWaterDeep};
                static const uint8_t kSoilRamp[8] = {
                    kReadablePeak, kReadableLandDry,
                    kReadableSpeciesBase + 3,
                    kReadableSpeciesBase + 2,
                    kReadableSpeciesBase + 10,
                    kReadableSpeciesBase + 6,
                    kReadableSpeciesBase + 14,
                    kReadableSpeciesBase + 12};
                if (modes->temp_on != 0)
                    base = kTempRamp[(v.temp >> 3) & 7];
                else if (modes->moist_on != 0)
                    base = kWetRamp[(v.moist >> 3) & 7];
                else if (modes->soil_on != 0)
                    base = kSoilRamp[(v.soil >> 3) & 7];
                else
                    base = kWetRamp[(v.krill >> 3) & 7];
            } else if (v.alt >= 0x58) {
                base = kReadablePeak;
            } else if (v.alt >= 0x38) {
                base = kReadableRock;
            } else if (v.alt >= 0x18) {
                base = kReadableHill;
            } else if (v.alt != 0) {
                base = kReadableLandDry;
            } else {
                base = kReadableLand;
            }
            readable_fill(pixels, width, height, stride, x, y, zoom,
                          zoom, base);

            if (v.art_fire) {
                readable_fill(pixels, width, height, stride, x, y,
                              zoom, zoom, kReadableFire);
                ++drawn;
                continue;
            }
            /* Inset geometry: at zoom 8 plants occupy the
             * centre 4x4, animals a dark-outlined centre block;
             * zoom 4 shrinks both to 2x2; zoom <=2 has no room
             * for insets, so the highest-priority marker takes
             * the cell in its muted colour. */
            const int inset = zoom >= 8 ? 2 : zoom >= 4 ? 1 : 0;
            const int inner = zoom - 2 * inset;
            if (zoom <= 2) {
                uint8_t solid = base;
                if (v.orgot_here) {
                    const uint8_t a = layer_byte(
                        layers->animal_cell, layers->animal_cell_size,
                        cell);
                    solid = readable_species_index(
                        &layers->animal_species[a & 0x1f]);
                } else if (v.plant_here) {
                    const uint8_t pl = layer_byte(
                        layers->plant_cell, layers->plant_cell_size,
                        cell);
                    solid = readable_species_index(
                        &layers->plant_species[pl & 0x1f]);
                } else if (v.art_food) {
                    solid = kReadableFood;
                } else if (v.art_toxins) {
                    solid = kReadableToxin;
                } else if (v.art_mutagens) {
                    solid = kReadableMutagen;
                } else if (v.art_bones) {
                    solid = kReadableBones;
                }
                readable_fill(pixels, width, height, stride, x, y,
                              zoom, zoom, solid);
                ++drawn;
                continue;
            }
            if (v.plant_here) {
                const uint8_t pl = layer_byte(
                    layers->plant_cell, layers->plant_cell_size, cell);
                readable_fill(pixels, width, height, stride,
                              x + inset, y + inset, inner, inner,
                              readable_species_index(
                                  &layers->plant_species[pl & 0x1f]));
            } else if (v.art_food || v.art_toxins ||
                       v.art_mutagens || v.art_bones) {
                const uint8_t dot = v.art_food    ? kReadableFood
                                    : v.art_toxins ? kReadableToxin
                                    : v.art_mutagens
                                        ? kReadableMutagen
                                        : kReadableBones;
                const int d = 2; /* fixed 2px dot at any zoom */
                readable_fill(pixels, width, height, stride,
                              x + (zoom - d) / 2, y + (zoom - d) / 2,
                              d, d, dot);
            } else if (v.trail_here) {
                const uint8_t t = layer_byte(
                    layers->trail_cell, layers->trail_cell_size, cell);
                readable_fill(pixels, width, height, stride,
                              x + zoom / 2 - 1, y + zoom / 2 - 1, 2, 2,
                              readable_species_index(
                                  &layers->animal_species[t & 0x1f]));
            }
            if (v.orgot_here) {
                const uint8_t a = layer_byte(
                    layers->animal_cell, layers->animal_cell_size,
                    cell);
                /* Dark outline so animals read as creatures on
                 * top of plants/terrain, not more terrain. */
                if (zoom >= 8) {
                    readable_fill(pixels, width, height, stride,
                                  x + 1, y + 1, zoom - 2, zoom - 2,
                                  kReadableSpeciesBase /* near-black */);
                }
                readable_fill(pixels, width, height, stride,
                              x + inset, y + inset, inner, inner,
                              readable_species_index(
                                  &layers->animal_species[a & 0x1f]));
            }
            if (v.plague_here) {
                /* Plague ring around the cell edge. */
                readable_fill(pixels, width, height, stride, x, y,
                              zoom, 1, kReadablePlague);
                readable_fill(pixels, width, height, stride, x,
                              y + zoom - 1, zoom, 1, kReadablePlague);
                readable_fill(pixels, width, height, stride, x, y, 1,
                              zoom, kReadablePlague);
                readable_fill(pixels, width, height, stride,
                              x + zoom - 1, y, 1, zoom,
                              kReadablePlague);
            }
            ++drawn;
        }
    }
    return drawn;
}
