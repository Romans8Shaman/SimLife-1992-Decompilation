/* See ui_panels.h for provenance.  Reconstructed sites are
 * labelled inline; everything else follows the decompiled bodies
 * and disassembly cited there. */
#include "ui_panels.h"

#include "engine.h" /* lookup_sine */

#include <stdlib.h>

/* ---- Primitives ---------------------------------------------------- */
void panel_fill_rect(Framebuffer *fb, RectI r, uint8_t color) {
    if (!fb || RectI_empty(r)) return;
    /* Sweep 5: intersect with the framebuffer first; a rect
     * spanning INT_MIN..INT_MAX saturated RectI_width and the
     * fill then ended before x=0, drawing nothing. */
    const int64_t x0 = r.left > 0 ? r.left : 0;
    const int64_t y0 = r.top > 0 ? r.top : 0;
    const int64_t x1 = r.right < fb->width - 1 ? r.right : fb->width - 1;
    const int64_t y1 =
        r.bottom < fb->height - 1 ? r.bottom : fb->height - 1;
    if (x1 < x0 || y1 < y0) return;
    Framebuffer_fill_rect(fb, (int)x0, (int)y0, (int)(x1 - x0 + 1),
                          (int)(y1 - y0 + 1), color);
}

void panel_outline_rect(Framebuffer *fb, RectI r, uint8_t color,
                        int thickness) {
    if (!fb) return;
    if (thickness > 4096) thickness = 4096; /* sweep 5: work cap */
    for (int i = 0; i < thickness; ++i) {
        const RectI s = RectI_make(r.left + i, r.top + i, r.right - i,
                                   r.bottom - i);
        if (RectI_empty(s)) return;
        Framebuffer_fill_rect(fb, s.left, s.top, RectI_width(s), 1, color);
        Framebuffer_fill_rect(fb, s.left, s.bottom, RectI_width(s), 1,
                              color);
        Framebuffer_fill_rect(fb, s.left, s.top, 1, RectI_height(s),
                              color);
        Framebuffer_fill_rect(fb, s.right, s.top, 1, RectI_height(s),
                              color);
    }
}

void draw_edit_viewport_rect(Framebuffer *fb, RectI r) {
    panel_outline_rect(fb, r, 9, 2);
}

void panel_draw_line(Framebuffer *fb, int x0, int y0, int x1, int y1,
                     uint8_t color) {
    if (!fb) return;
    /* Bresenham; the original _GLine rasterisation is GDI's, so
     * exact diagonal pixels are reconstructed.
     * Sweep 5: int64 deltas (x1-x0 and abs(INT_MIN) were UB) and
     * endpoints far outside the framebuffer are clipped to an
     * expanded box first, so an extreme line cannot iterate
     * billions of off-screen steps.  Lines whose endpoints lie
     * within the expanded box (every panel/census line) keep the
     * exact Bresenham phase; only far-outside endpoints are
     * moved, along the segment, by integer interpolation. */
    int64_t ax = x0, ay = y0, bx = x1, by = y1;
    const int64_t mx = (int64_t)fb->width + 2, my = (int64_t)fb->height + 2;
    /* Clip segment to [-mx, fb->width+mx] x [-my, fb->height+my]
     * (Liang-Barsky in integers, one pass per edge). */
    for (int edge = 0; edge < 4; ++edge) {
        const int64_t lo = edge == 0 ? -mx : edge == 1 ? -my : 0;
        const int64_t hi = edge == 1 || edge == 3
                               ? fb->height + my
                               : fb->width + mx;
        const bool horiz = edge == 0 || edge == 2;
        const int64_t bound = edge < 2 ? lo : hi;
        int64_t *pa = horiz ? &ax : &ay;
        int64_t *pb = horiz ? &bx : &by;
        const bool a_out = edge < 2 ? *pa < bound : *pa > bound;
        const bool b_out = edge < 2 ? *pb < bound : *pb > bound;
        if (a_out && b_out) return;
        if (!a_out && !b_out) continue;
        /* Move the outside endpoint to the bound, interpolating
         * the other coordinate.  Denominator is nonzero because
         * exactly one endpoint is outside this edge. */
        int64_t *qa = horiz ? &ay : &ax;
        int64_t *qb = horiz ? &by : &bx;
        if (a_out) {
            *qa = *qa + (*qb - *qa) * (bound - *pa) / (*pb - *pa);
            *pa = bound;
        } else {
            *qb = *qb + (*qa - *qb) * (bound - *pb) / (*pa - *pb);
            *pb = bound;
        }
    }
    int64_t dx = bx >= ax ? bx - ax : ax - bx;
    int64_t dy = -(by >= ay ? by - ay : ay - by);
    const int64_t sx = ax < bx ? 1 : -1, sy = ay < by ? 1 : -1;
    int64_t err = dx + dy;
    for (;;) {
        if (ax >= 0 && ax < fb->width && ay >= 0 && ay < fb->height)
            Framebuffer_set_pixel(fb, (int)ax, (int)ay, color);
        if (ax == bx && ay == by) break;
        const int64_t e2 = 2 * err;
        if (e2 >= dy) { err += dy; ax += sx; }
        if (e2 <= dx) { err += dx; ay += sy; }
    }
}

void panel_draw_tile(Framebuffer *fb, const PanelTileHook *hook,
                     int tile_id, int x, int y, PanelStats *stats) {
    if (!fb) return;
    if (hook && hook->fn && hook->fn(hook->ctx, tile_id, fb, x, y)) {
        if (stats) stats->tiles_drawn++;
        return;
    }
    /* Placeholder (reconstructed): checkerboard in two greys with
     * the tile id's low nibble as a centre block, so distinct
     * tiles stay distinguishable headlessly. */
    for (int row = 0; row < 16; ++row)
        for (int col = 0; col < 16; ++col) {
            const int64_t dx = (int64_t)x + col, dy = (int64_t)y + row;
            if (dx >= 0 && dx < fb->width && dy >= 0 && dy < fb->height)
                Framebuffer_set_pixel(
                    fb, (int)dx, (int)dy,
                    (uint8_t)(((col >> 2) + (row >> 2)) & 1 ? 7 : 8));
        }
    if (x > -1000000 && x < 1000000 && y > -1000000 && y < 1000000)
        Framebuffer_fill_rect(fb, x + 6, y + 6, 4, 4,
                          (uint8_t)(tile_id & 0xf));
    if (stats) stats->tiles_placeholder++;
}

/* ---- Census graph --------------------------------------------------- */
uint32_t graph_series_max(const GraphSeries *series, size_t count) {
    uint32_t max = 0;
    if (!series) return 0;
    for (size_t i = 0; i < count; ++i) {
        if (!series[i].visible || !series[i].values) continue;
        for (size_t j = 0; j < series[i].count; ++j)
            if (series[i].values[j] > max) max = series[i].values[j];
    }
    return max;
}

int draw_census_graph(Framebuffer *fb, RectI rect,
                      const GraphSeries *series, size_t series_count,
                      uint32_t max_value, PanelStats *stats) {
    if (!fb || RectI_empty(rect)) return 0;
    /* _win_DrawCensusGraphWindow grid, verbatim geometry. */
    panel_outline_rect(fb, rect, 0, 1);
    const int step_x = (RectI_width(rect) - 1) / 5;
    const int step_y = (RectI_height(rect) - 1) / 5;
    for (int i = 1; i <= 4; ++i) {
        panel_draw_line(fb, rect.left + 1,
                        (int)((int64_t)rect.top + (int64_t)i * step_y),
                        rect.right - 2,
                        (int)((int64_t)rect.top + (int64_t)i * step_y), 7);
        panel_draw_line(fb,
                        (int)((int64_t)rect.left + (int64_t)i * step_x),
                        rect.top + 1,
                        (int)((int64_t)rect.left + (int64_t)i * step_x),
                        rect.bottom - 2, 7);
    }
    if (max_value == 0) max_value = graph_series_max(series, series_count);
    if (max_value == 0) max_value = 1;
    /* Series polyline geometry is reconstructed (plotter at
     * 10:0x00e0 not decompiled): points spread across the inset,
     * value scaled to the inset height, clamped to max_value. */
    const int plot_w = RectI_width(rect) - 3;
    const int plot_h = RectI_height(rect) - 3;
    int points = 0;
    if (!series || plot_w <= 0 || plot_h <= 0) return 0;
    for (size_t s = 0; s < series_count; ++s) {
        const GraphSeries *g = &series[s];
        if (!g->visible || !g->values || g->count == 0) continue;
        if (stats) stats->graph_series++;
        int prev_x = 0, prev_y = 0;
        for (size_t i = 0; i < g->count; ++i) {
            const uint32_t v =
                g->values[i] > max_value ? max_value : g->values[i];
            const int x = (int)((int64_t)rect.left + 1 +
                                (g->count > 1
                                     ? (int64_t)((i * (size_t)plot_w) /
                                                 (g->count - 1))
                                     : plot_w / 2));
            const int y = (int)((int64_t)rect.bottom - 1 -
                                (int64_t)(((uint64_t)v *
                                           (uint64_t)plot_h) /
                                          max_value));
            if (i > 0) panel_draw_line(fb, prev_x, prev_y, x, y, g->color);
            Framebuffer_set_pixel(fb, x, y, g->color);
            prev_x = x;
            prev_y = y;
            points++;
        }
    }
    if (stats) stats->graph_points += points;
    return points;
}

bool census_biomass_accumulate(const uint32_t series[50],
                               int base_counter, int offset,
                               bool is_selected, uint32_t *selected_out,
                               uint32_t *total) {
    if (!series) return false;
    int slot = base_counter + offset + 1;
    if (slot > 0x31) slot = base_counter + offset - 0x31;
    if (slot < 0 || slot >= 50) return false;
    if (total) *total += series[slot];
    if (is_selected && selected_out) *selected_out = series[slot];
    return true;
}

/* ---- Population colours / diversity --------------------------------- */
int pop_color_level(uint32_t count) {
    /* _DrawPopColors thresholds. */
    if (count >= 0x51) return 7;
    if (count >= 0x29) return 6;
    if (count >= 0x15) return 5;
    if (count >= 0xb) return 4;
    if (count >= 6) return 3;
    if (count >= 2) return 2;
    if (count >= 1) return 1;
    return 0;
}

uint8_t pop_level_color(int level) {
    static const uint8_t colors[8] = {0, 0, 0xb, 1, 0xd, 5, 4, 0xc};
    if (level < 0 || level > 7) return 0;
    return colors[level];
}

void draw_pop_color_cell(Framebuffer *fb, RectI rect, uint32_t count,
                         PanelStats *stats) {
    if (!fb || RectI_empty(rect)) return;
    const int level = pop_color_level(count);
    /* Background: colour 8 over (left, top, right-1, bottom-1);
     * _win_ScaleRect(+-2) treated as identity. */
    panel_fill_rect(
        fb, RectI_make(rect.left, rect.top, rect.right - 1, rect.bottom - 1),
        8);
    if (level == 0) {
        panel_outline_rect(fb, rect, 0, 1);
    } else {
        RectI sq = rect;
        sq.left -= level - 5;
        sq.right = sq.left + 2 * level;
        sq.top -= level - 5;
        sq.bottom = sq.top + 2 * level;
        panel_fill_rect(fb, sq, pop_level_color(level));
        panel_outline_rect(fb, sq, 0, 1);
    }
    if (stats) stats->pop_cells++;
}

void draw_diversity_legend(Framebuffer *fb, RectI obj_rect,
                           PanelStats *stats) {
    if (!fb || RectI_empty(obj_rect)) return;
    panel_outline_rect(
        fb,
        RectI_make(obj_rect.left, obj_rect.top + 12, obj_rect.left + 12,
                   obj_rect.top + 24),
        0, 1);
    int y_base = obj_rect.top + 12 + 15;
    for (int level = 1; level <= 7; ++level) {
        const int x = obj_rect.left - level + 7;
        const int y = y_base - level + 7;
        const RectI sq =
            RectI_make(x, y, x + 2 * level, y + 2 * level);
        panel_fill_rect(fb, sq, pop_level_color(level));
        panel_outline_rect(fb, sq, 0, 1);
        y_base += 15;
        if (stats) stats->pop_cells++;
    }
}

void draw_diversity_grid(Framebuffer *fb, RectI obj_rect,
                         const uint32_t *counts, size_t count_count,
                         bool animal_mode, PanelStats *stats) {
    if (!fb || RectI_empty(obj_rect)) return;
    const int cols = animal_mode ? 4 : 8;
    const int rows = animal_mode ? 6 : 8;
    const int off_x = animal_mode ? 0x3f : 0x3b;
    const int off_y = animal_mode ? 3 : 7;
    for (int row = 0; row < rows; ++row) {
        for (int col = 0; col < cols; ++col) {
            const size_t idx = (size_t)(row * cols + col);
            const uint32_t count =
                counts && idx < count_count ? counts[idx] : 0;
            const int x = obj_rect.left + off_x + col * 15;
            const int y = obj_rect.top + off_y + row * 15;
            draw_pop_color_cell(fb, RectI_make(x, y, x + 10, y + 10),
                                count, stats);
        }
    }
}

/* ---- Allele bars ------------------------------------------------------ */
int allele_bar_width(uint32_t count, uint32_t total) {
    if (total == 0 || count == 0) return 0;
    const uint64_t w = ((uint64_t)count << 6) / total;
    /* Sweep 5: count > total (crafted) gave widths past the bar
     * rect and past INT_MAX; the formula's range is 0..64. */
    if (w > 64) return 64;
    return w == 0 ? 1 : (int)w;
}

int draw_allele_bars(Framebuffer *fb, const RectI rects[6],
                     const uint32_t counts[6], uint32_t total,
                     const bool present[6], PanelStats *stats) {
    if (!fb || !rects || !counts) return 0;
    int filled = 0;
    for (int i = 0; i < 6; ++i) {
        const RectI r = rects[i];
        if (RectI_empty(r)) continue;
        panel_outline_rect(fb, r, 0, 1);
        const int w = allele_bar_width(counts[i], total);
        if (w > 0) {
            /* _QInsetRect then right = left + width, colour 0xb. */
            panel_fill_rect(
                fb,
                RectI_make(r.left + 1, r.top + 1, r.left + w, r.bottom - 1),
                0xb);
            filled++;
        }
        if (present && present[i]) {
            /* Reconstructed marker for the colour-0xd label. */
            panel_fill_rect(fb,
                            RectI_make(r.right - 3, r.top + 1, r.right - 1,
                                       r.top + 3),
                            0xd);
            if (stats) stats->allele_present++;
        }
        if (stats) stats->allele_bars++;
    }
    return filled;
}

/* ---- BioLab / SpeciesLab ---------------------------------------------- */
int biolab_main_tile_id(bool plant_mode, int species_index,
                        bool selected_present) {
    /* 8:0x04a9: empty tile iff the *selected* proto is null. */
    if (!selected_present || species_index < 0 || species_index > 31)
        return plant_mode ? 6 : 5;
    if (plant_mode) return species_index * 4 + 0x302;
    return (species_index + 0x40) * 4;
}

int biolab_icon_tile_id(bool plant_mode, int index, bool present) {
    if (!present || index < 0 || index > 31)
        return plant_mode ? 6 : 5;
    if (plant_mode) return index * 4 + 0x302;
    return (index + 0x40) * 4;
}

int species_lab_part_tile_id(bool plant_mode, int species_index, int part) {
    if (part < 0 || part > 3 || species_index < 0 || species_index > 31)
        return 5;
    if (plant_mode) {
        static const int base[4] = {0xc0, 0x302, 0x301, 0x303};
        if (part == 0) return (species_index + base[0]) * 4;
        return species_index * 4 + base[part];
    }
    static const int base[4] = {0x40, 0x102, 0x101, 0x103};
    if (part == 0) return (species_index + base[0]) * 4;
    return species_index * 4 + base[part];
}

int draw_icon_grid(Framebuffer *fb, int origin_x, int origin_y,
                   const BioLabState *state, const PanelTileHook *hook,
                   PanelStats *stats) {
    if (!fb || !state) return 0;
    int cells = 0;
    for (int row = 0; row < 8; ++row) {
        for (int col = 0; col < 4; ++col) {
            const int index = row * 4 + col;
            const int x = origin_x + 2 + col * 18;
            const int y = origin_y + 2 + row * 18;
            const RectI outline =
                RectI_make(x - 1, y - 1, x + 17, y + 17);
            const bool selected = index == state->species_index &&
                                  state->species_present[index];
            if (selected) {
                panel_draw_tile(
                    fb, hook,
                    biolab_icon_tile_id(state->plant_mode, index, true), x,
                    y, stats);
                panel_outline_rect(fb, outline, 0xd, 2);
            } else {
                panel_outline_rect(fb, outline, 0, 1);
                panel_draw_tile(
                    fb, hook,
                    biolab_icon_tile_id(state->plant_mode, index,
                                        state->species_present[index]),
                    x, y, stats);
            }
            cells++;
            if (stats) stats->icon_cells++;
        }
    }
    return cells;
}

int icon_grid_hit(int origin_x, int origin_y, int px, int py) {
    /* 8:0x58f9: col=(px-left)/18, row=(py-top)/18 (no +1). */
    const int64_t dx = (int64_t)px - origin_x;
    const int64_t dy = (int64_t)py - origin_y;
    if (dx < 0 || dy < 0) return -1;
    const int64_t col = dx / 18, row = dy / 18;
    if (col > 3 || row > 7) return -1;
    return (int)(row * 4 + col);
}

void draw_species_color_grid(Framebuffer *fb, RectI rect,
                             int selected_color, PanelStats *stats) {
    if (!fb || RectI_empty(rect)) return;
    panel_outline_rect(fb, rect, 0, 1);
    for (int col = 0; col < 2; ++col) {
        for (int row = 0; row < 8; ++row) {
            const int x = rect.left + col * 16;
            const int y = rect.top + row * 16;
            /* Session 15: colour = col*8+row (8:0x123a loop). */
            panel_fill_rect(fb, RectI_make(x, y, x + 15, y + 15),
                            (uint8_t)(col * 8 + row));
            panel_outline_rect(fb, RectI_make(x, y, x + 16, y + 16), 1, 1);
            if (stats) stats->color_cells++;
        }
    }
    if (selected_color >= 0 && selected_color < 16) {
        const int x = rect.left + (selected_color & 0xfff8) * 2;
        const int y = rect.top + (selected_color & 7) * 16;
        /* _GRectInvOutline: invert the 16x16 outline pixels
         * (palette XOR 0xf is reconstructed). */
        for (int i = 0; i < 16; ++i) {
            const int pts[4][2] = {{x + i, y}, {x + i, y + 15},
                                   {x, y + i}, {x + 15, y + i}};
            for (int p = 0; p < 4; ++p) {
                uint8_t px = 0;
                if (Framebuffer_get_pixel(fb, pts[p][0], pts[p][1], &px))
                    Framebuffer_set_pixel(fb, pts[p][0], pts[p][1],
                                          (uint8_t)(px ^ 0xf));
            }
        }
    }
}

int species_color_grid_hit(RectI rect, int px, int py) {
    const int dx = px - rect.left, dy = py - rect.top;
    if (dx < 0 || dy < 0 || dx >= 32 || dy >= 128) return -1;
    /* _ProcSpeciesLab 0xd2e (8:0x2704 case 0x2b):
     * ((dx & 0xfff1) >> 1) + (dy >> 4), minus 8 when > 15 --
     * col*8+row over the 2x8 grid.  Session 15 correction of
     * the transposed row*8+col form. */
    int color = ((dx & 0xfff1) >> 1) + (dy >> 4);
    if (color > 15) color -= 8;
    return color;
}

/* Object rect in framebuffer coords, or empty when absent. */
static bool panel_object_rect(const WindowDef *window, int object_id,
                              int origin_x, int origin_y, RectI *out) {
    if (!window) return false;
    const int index = object_id & 0xff;
    if (index < 0 || index >= (int)window->objects.size) return false;
    const ObjectDef *o = &window->objects.data[index];
    *out = RectI_make(origin_x + o->client_rect[0],
                      origin_y + o->client_rect[1],
                      origin_x + o->client_rect[2],
                      origin_y + o->client_rect[3]);
    return true;
}

void draw_biolab_window(Framebuffer *fb, DrawContext *ctx,
                        const WindowDef *window, int origin_x,
                        int origin_y, const BioLabState *state,
                        const PanelTileHook *hook, DrawStats *draw_stats,
                        PanelStats *stats, HitRectVec *hits) {
    if (!fb || !ctx || !window || !state) return;
    draw_window(fb, ctx, window, origin_x, origin_y, draw_stats, hits);
    RectI r;
    if (panel_object_rect(window, 0xc10, origin_x, origin_y, &r)) {
        panel_draw_tile(fb, hook, 0x217, r.left, r.top, stats);
        if (stats) stats->objects_overlaid++;
    }
    if (panel_object_rect(window, 0xc0f, origin_x, origin_y, &r)) {
        const bool selected_present =
            state->species_index >= 0 && state->species_index < 32 &&
            state->species_present[state->species_index];
        panel_draw_tile(
            fb, hook,
            biolab_main_tile_id(state->plant_mode, state->species_index,
                                selected_present),
            r.left, r.top, stats);
        if (stats) stats->objects_overlaid++;
    }
    if (panel_object_rect(window, 0xc0c, origin_x, origin_y, &r)) {
        draw_icon_grid(fb, r.left, r.top, state, hook, stats);
        if (stats) stats->objects_overlaid++;
    }
}

int species_part_picture_id(bool plant_mode, int part, int value) {
    if (part < 0 || part > 2) return -1;
    return (plant_mode ? 5000 : 2000) + part * 1000 + (value & 0xff);
}
void draw_species_lab_window(Framebuffer *fb, DrawContext *ctx,
                             const WindowDef *window, int origin_x,
                             int origin_y, const BioLabState *state,
                             const PanelTileHook *hook,
                             DrawStats *draw_stats, PanelStats *stats,
                             HitRectVec *hits) {
    if (!fb || !ctx || !window || !state) return;
    draw_window(fb, ctx, window, origin_x, origin_y, draw_stats, hits);
    for (int part = 0; part < 4; ++part) {
        RectI r;
        if (!panel_object_rect(window, 0xd24 + part, origin_x, origin_y,
                               &r))
            continue;
        panel_draw_tile(fb, hook,
                        species_lab_part_tile_id(state->plant_mode,
                                                 state->species_index, part),
                        r.left + 1, r.top + 1, stats);
        panel_outline_rect(
            fb, RectI_make(r.left, r.top, r.left + 18, r.top + 18),
            part == state->selected_part ? 0xd : 8, 1);
        if (stats) stats->objects_overlaid++;
    }
    /* Session 28 item 4: part pictures (objects 0xd05/0xd0a/
     * 0xd0b animal, 0xd0f/0xd10/0xd11 plant; authored bitmap
     * ids are the 2000/3000/... bases). */
    if (state->has_picture) {
        static const int kAnimalObj[3] = {0xd05, 0xd0a, 0xd0b};
        static const int kPlantObj[3] = {0xd0f, 0xd10, 0xd11};
        for (int part = 0; part < 3; ++part) {
            RectI pr;
            const int oid = state->plant_mode ? kPlantObj[part]
                                              : kAnimalObj[part];
            if (!panel_object_rect(window, oid, origin_x, origin_y,
                                   &pr))
                continue;
            const Picture *pic = DrawContext_picture(
                ctx, species_part_picture_id(state->plant_mode,
                                             part,
                                             state->picture[part]));
            if (pic) {
                blit_picture(fb, pic, pr.left, pr.top,
                             sl_optional_recti_some(pr),
                             pic->byte3 == 13
                                 ? sl_optional_u8_some(13)
                                 : sl_optional_u8_none());
                if (stats) stats->objects_overlaid++;
            }
        }
    }
    RectI r;
    if (panel_object_rect(window, 0xd2e, origin_x, origin_y, &r)) {
        draw_species_color_grid(fb, r, state->selected_color, stats);
        if (stats) stats->objects_overlaid++;
    }
}

PanelAction biolab_handle_click(BioLabState *state, int grid_origin_x,
                                int grid_origin_y, int px, int py) {
    if (!state) return PanelAction_None;
    const int index = icon_grid_hit(grid_origin_x, grid_origin_y, px, py);
    if (index < 0) return PanelAction_None;
    /* 8:0x5931: same index is a no-op; absent species clears
     * the selection to -1 (main tile goes empty). */
    if (index == state->species_index) return PanelAction_None;
    state->species_index = state->species_present[index] ? index : -1;
    return PanelAction_SpeciesSelected;
}

PanelAction species_lab_handle_click(BioLabState *state,
                                     const RectI part_rects[4],
                                     RectI color_rect, int px, int py) {
    if (!state) return PanelAction_None;
    if (part_rects) {
        for (int part = 0; part < 4; ++part) {
            if (RectI_contains(part_rects[part], px, py)) {
                state->selected_part = part;
                return PanelAction_PartSelected;
            }
        }
    }
    const int color = species_color_grid_hit(color_rect, px, py);
    if (color >= 0) {
        state->selected_color = color;
        return PanelAction_ColorSelected;
    }
    return PanelAction_None;
}

/* ---- Session 11: SpeciesLab icon editor + BioLab genome edit ------
 * See ui_panels.h.  Bank access goes through the tile_set API
 * (tile_set_tile_bytes_mut / tile_set_species_lab_tile_id);
 * the raw bank pointer is borrowed for genome icon helpers. */
static int editor_second_part(const SpeciesLabEditor *editor) {
    /* Preserved quirk: object 0 -> second 2, nonzero -> 3. */
    return editor->selected_part == 0 ? 2 : 3;
}
static void editor_row_reverse(const uint8_t src[128],
                               uint8_t dst[128]) {
    for (int row = 0; row < 16; ++row)
        memcpy(dst + row * 8, src + (15 - row) * 8, 8);
}
static bool editor_load_part(SpeciesLabEditor *editor,
                             const TileSet *tiles, int part) {
    int tile = tile_set_species_lab_tile_id(
        !editor->plant_mode, editor->species_index, part);
    const uint8_t *bytes = tile_set_tile_bytes(tiles, tile);
    if (!bytes) return false;
    editor_row_reverse(bytes, editor->scratch[part]);
    return true;
}
static bool editor_commit_part(SpeciesLabEditor *editor,
                               TileSet *tiles, int part) {
    int tile = tile_set_species_lab_tile_id(
        !editor->plant_mode, editor->species_index, part);
    uint8_t *bytes = tile_set_tile_bytes_mut(tiles, tile);
    if (!bytes) return false;
    uint8_t tmp[128];
    editor_row_reverse(editor->scratch[part], tmp);
    memcpy(bytes, tmp, 128);
    return true;
}

bool species_lab_editor_load(SpeciesLabEditor *editor,
                             const TileSet *tiles, bool plant_mode,
                             int species_index) {
    if (!editor || !tiles || species_index < 0 ||
        species_index > 31)
        return false;
    editor->plant_mode = plant_mode;
    editor->species_index = species_index;
    /* _InitSpeciesLab defaults: plant object 1, animal 0. */
    editor->selected_part = plant_mode ? 1 : 0;
    editor->undo_valid = false;
    editor->undo_full = false;
    for (int part = 0; part < 4; ++part)
        if (!editor_load_part(editor, tiles, part)) return false;
    return true;
}
bool species_lab_editor_commit(SpeciesLabEditor *editor,
                               TileSet *tiles) {
    if (!editor || !tiles) return false;
    if (!editor_commit_part(editor, tiles, editor->selected_part))
        return false;
    if (!editor->plant_mode)
        return editor_commit_part(editor, tiles,
                                  editor_second_part(editor));
    return true;
}
bool species_lab_editor_commit_all(SpeciesLabEditor *editor,
                                   TileSet *tiles) {
    if (!editor || !tiles) return false;
    for (int part = 0; part < 4; ++part)
        if (!editor_commit_part(editor, tiles, part)) return false;
    return true;
}
bool species_lab_editor_select_part(SpeciesLabEditor *editor,
                                    int part_object) {
    if (!editor || part_object < 0 || part_object > 3)
        return false;
    if (!editor->plant_mode && part_object > 1) return false;
    editor->selected_part = part_object;
    return true;
}
void species_lab_editor_select_color(SpeciesLabEditor *editor,
                                     int color) {
    if (editor) editor->selected_color = color & 0xf;
}
static void editor_save_undo(SpeciesLabEditor *editor, bool full) {
    if (full) {
        memcpy(editor->undo, editor->scratch, sizeof editor->undo);
    } else {
        memcpy(editor->undo[editor->selected_part],
               editor->scratch[editor->selected_part], 128);
        if (!editor->plant_mode) {
            int second = editor_second_part(editor);
            memcpy(editor->undo[second], editor->scratch[second],
                   128);
        }
    }
    editor->undo_full = full;
    editor->undo_part = editor->selected_part;
    editor->undo_valid = true;
}
void species_lab_editor_begin_stroke(SpeciesLabEditor *editor) {
    if (editor) editor_save_undo(editor, false);
}
static void editor_set_scratch_pixel(uint8_t scratch[128], int x,
                                     int y, int color) {
    uint8_t *byte = &scratch[y * 8 + x / 2];
    if ((x & 1) == 0)
        *byte = (uint8_t)((*byte & 0x0f) | (color << 4));
    else
        *byte = (uint8_t)((*byte & 0xf0) | color);
}
bool species_lab_editor_paint(SpeciesLabEditor *editor, int x,
                              int y) {
    if (!editor || x < 0 || x > 15 || y < 0 || y > 15)
        return false;
    editor_set_scratch_pixel(
        editor->scratch[editor->selected_part], x, y,
        editor->selected_color);
    if (!editor->plant_mode) {
        /* Mirror write into the second scratch. */
        editor_set_scratch_pixel(
            editor->scratch[editor_second_part(editor)], 15 - x, y,
            editor->selected_color);
    }
    return true;
}
int species_lab_editor_pixel(const SpeciesLabEditor *editor,
                             int part_object, int x, int y) {
    if (!editor || part_object < 0 || part_object > 3 || x < 0 ||
        x > 15 || y < 0 || y > 15)
        return -1;
    uint8_t byte = editor->scratch[part_object][y * 8 + x / 2];
    return (x & 1) == 0 ? byte >> 4 : byte & 0xf;
}
void species_lab_editor_clear(SpeciesLabEditor *editor) {
    if (!editor) return;
    editor_save_undo(editor, false);
    memset(editor->scratch[editor->selected_part], 0xdd, 128);
    if (!editor->plant_mode)
        memset(editor->scratch[editor_second_part(editor)], 0xdd,
               128);
}
void species_lab_editor_copy(SpeciesLabEditor *editor) {
    if (!editor) return;
    memcpy(editor->clipboard[0],
           editor->scratch[editor->selected_part], 128);
    if (!editor->plant_mode)
        memcpy(editor->clipboard[1],
               editor->scratch[editor_second_part(editor)], 128);
    editor->clipboard_valid = true;
    editor->clipboard_plant = editor->plant_mode;
}
bool species_lab_editor_paste(SpeciesLabEditor *editor) {
    if (!editor || !editor->clipboard_valid) return false;
    editor_save_undo(editor, false);
    memcpy(editor->scratch[editor->selected_part],
           editor->clipboard[0], 128);
    if (!editor->plant_mode) {
        uint8_t *second =
            editor->scratch[editor_second_part(editor)];
        if (editor->clipboard_plant) {
            /* Plant copy has no second part: mirror the copied
             * part instead of pasting stale clipboard[1]. */
            for (int y = 0; y < 16; ++y)
                for (int x = 0; x < 16; ++x)
                    editor_set_scratch_pixel(
                        second, 15 - x, y,
                        species_lab_editor_pixel(
                            editor, editor->selected_part, x, y));
        } else {
            memcpy(second, editor->clipboard[1], 128);
        }
    }
    return true;
}
bool species_lab_editor_undo(SpeciesLabEditor *editor,
                             TileSet *tiles) {
    if (!editor || !editor->undo_valid) return false;
    if (editor->undo_full) {
        memcpy(editor->scratch, editor->undo,
               sizeof editor->scratch);
        editor->undo_valid = false;
        return tiles ? species_lab_editor_commit_all(editor, tiles)
                     : true;
    }
    /* Restore into the part the snapshot was taken from, not
     * the currently selected part (hunt 4). */
    const int part = editor->undo_part;
    memcpy(editor->scratch[part], editor->undo[part], 128);
    if (!editor->plant_mode) {
        const int second = part == 0 ? 2 : 3;
        memcpy(editor->scratch[second], editor->undo[second], 128);
    }
    editor->undo_valid = false;
    return tiles ? species_lab_editor_commit_all(editor, tiles)
                 : true;
}
bool species_lab_editor_install_library_icon(
    SpeciesLabEditor *editor, TileSet *tiles, uint8_t *proto,
    int icon_id) {
    if (!editor || !tiles || !TileSet_loaded(tiles)) return false;
    editor_save_undo(editor, true);
    uint8_t tmp_proto[1012];
    uint8_t *p = proto ? proto : tmp_proto;
    if (!proto) memset(tmp_proto, 0, sizeof tmp_proto);
    p[0x3f3] = (uint8_t)icon_id;
    p[1000] = (uint8_t)editor->species_index;
    genome_install_library_icon(tiles->tiles.data,
                                TILE_SET_BANK_TILES,
                                !editor->plant_mode,
                                editor->species_index, p);
    for (int part = 0; part < 4; ++part)
        if (!editor_load_part(editor, tiles, part)) return false;
    return true;
}

bool biolab_apply_picture_edit(bool plant_mode, uint8_t *proto,
                               uint8_t *inner, int part,
                               uint8_t value, SimRng *rng) {
    if (!proto || part < 0 || part > 2) return false;
    if (!plant_mode && !inner) return false;
    return genome_apply_picture(proto, inner, !plant_mode, part,
                                value, rng);
}

/* ---- Census window composites ----------------------------------------- */
void draw_census_graph_window(Framebuffer *fb, DrawContext *ctx,
                              const WindowDef *window, int origin_x,
                              int origin_y, const GraphSeries *series,
                              size_t series_count, uint32_t max_value,
                              DrawStats *draw_stats, PanelStats *stats,
                              HitRectVec *hits) {
    if (!fb || !ctx || !window) return;
    draw_window(fb, ctx, window, origin_x, origin_y, draw_stats, hits);
    RectI r;
    if (panel_object_rect(window, 0x1402, origin_x, origin_y, &r)) {
        draw_census_graph(fb, r, series, series_count, max_value, stats);
        if (stats) stats->objects_overlaid++;
    }
}

void draw_census_diversity_window(Framebuffer *fb, DrawContext *ctx,
                                  const WindowDef *window, int origin_x,
                                  int origin_y, const uint32_t *counts,
                                  size_t count_count, bool animal_mode,
                                  DrawStats *draw_stats, PanelStats *stats,
                                  HitRectVec *hits) {
    if (!fb || !ctx || !window) return;
    draw_window(fb, ctx, window, origin_x, origin_y, draw_stats, hits);
    RectI r;
    if (panel_object_rect(window, 0x1104, origin_x, origin_y, &r)) {
        draw_diversity_legend(fb, r, stats);
        if (stats) stats->objects_overlaid++;
    }
    const int grid_obj = animal_mode ? 0x1102 : 0x1103;
    if (panel_object_rect(window, grid_obj, origin_x, origin_y, &r)) {
        draw_diversity_grid(fb, r, counts, count_count, animal_mode, stats);
        if (stats) stats->objects_overlaid++;
    }
}

int climate_pattern_offset(int var, int peak, int x, int width) {
    if (width <= 0 || x < 0) return 0;
    if (var < 0) var = 0;
    if (var > 255) var = 255;
    int32_t angle;
    switch (peak & 0xff) {
        case 0x00: angle = 0x6487f; break;
        case 0x40: angle = 0; break;
        case 0x80: angle = -0x6487f; break;
        case 0xc0: angle = 0xc90fe; break;
        default: angle = 0; break; /* original: uninitialised */
    }
    angle += (int32_t)(0x1921fb / width) * x;
    const int32_t denominator = var ? 0xb1642 / var : 0xb1642;
    return lookup_sine(angle) / denominator;
}

void draw_climate_lab_window(Framebuffer *fb, DrawContext *ctx,
                             const WindowDef *window, int origin_x,
                             int origin_y, const PanelTileHook *hook,
                             const ClimateLabPattern *pattern,
                             DrawStats *draw_stats, PanelStats *stats,
                             HitRectVec *hits) {
    if (!fb || !ctx || !window) return;
    draw_window(fb, ctx, window, origin_x, origin_y, draw_stats, hits);
    RectI r;
    if (panel_object_rect(window, 0x1311, origin_x, origin_y, &r)) {
        panel_draw_tile(fb, hook, 0xb, r.left, r.top, stats);
        if (stats) stats->objects_overlaid++;
    }
    if (!pattern) return;
    static const int kObject[3] = {0x1312, 0x1313, 0x1314};
    static const uint8_t kColor[3] = {0xb, 2, 1};
    for (int i = 0; i < 3; ++i) {
        if (!panel_object_rect(window, kObject[i], origin_x,
                               origin_y, &r))
            continue;
        /* Helper geometry: width = right-left (200 on disc),
         * points left..left+width-1, axes to right/bottom. */
        const int width = r.right - r.left;
        const int mid_y = r.top + (r.bottom - r.top) / 2;
        if (width <= 0) continue;
        panel_draw_line(fb, r.left, mid_y, r.right, mid_y, 0);
        int prev_x = r.left;
        int prev_y = mid_y + climate_pattern_offset(
                                 pattern->var[i], pattern->peak[i],
                                 0, width);
        for (int x = 1; x < width; ++x) {
            const int y = mid_y + climate_pattern_offset(
                                      pattern->var[i],
                                      pattern->peak[i], x, width);
            panel_draw_line(fb, prev_x, prev_y, r.left + x, y,
                            kColor[i]);
            prev_x = r.left + x;
            prev_y = y;
        }
        panel_draw_line(fb, r.left, r.top, r.left, r.bottom, 0);
        if (stats) stats->objects_overlaid++;
    }
}

/* ---- Edit window tiles -------------------------------------------------- */
static uint8_t edit_layer_byte(SlByteSpan layer, size_t idx) {
    return idx < layer.size ? layer.data[idx] : 0;
}

/* ---- Session 60: _DrawEditTiles 6:0x5532 tile composite --------
 * Per cell: opaque base terrain tile (_gr_FastTileBuf: copy,
 * nibble 13 -> 15), then at most one masked overlay in strict
 * priority bones > animal > plant > walls > toxins > mutagens
 * > food > house (_gr_FastMaskedTileBuf: nibble 13 skipped),
 * then hilite (invert + tile 7/8, animal/plant branch only),
 * fire and dozer masked overlays, then temp/moist/soil 8x8
 * checker quadrants over everything.
 *
 * Orientation: bank art is stored bottom-up (memory row 0 =
 * visual bottom; shoreline tile 571 north-water has water in
 * stored rows 11-15), so bank tiles draw flipped vertically
 * here.  Species tiles are the exception: the port's species
 * loader packs them top-down (tile_set.c), so they draw
 * unflipped and match BioLab.  The session-10 "rows top-down"
 * note in tile_set.h describes the port packing, not the
 * shipped bank. */
static const uint8_t kShoreTable[16] = {0, 10, 13, 14, 12, 7, 9, 8,
                                        11, 1, 3, 2, 15, 4, 6, 5};
int edit_tile_shore_index(int wet_nabe) {
    return kShoreTable[wet_nabe & 15];
}
int edit_tile_base_id(int pres, int alt, bool wet, int wet_nabe) {
    if (wet) return 0;
    if (alt == 0) return 0x230 + edit_tile_shore_index(wet_nabe);
    return ((pres & 0x78) * 2) + edit_tile_shore_index(wet_nabe);
}
int edit_tile_wall_id(bool tall_walls, int wall_mask) {
    if (!tall_walls) return 4;
    switch (wall_mask & 15) {
        case 0: case 5: case 13: return 0x270;
        case 1: case 9: return 0x273;
        case 2: case 6: return 0x272;
        case 3: case 7: case 11: case 15: return 0x277;
        case 4: return 0x275;
        case 8: return 0x274;
        case 10: case 14: return 0x271;
        default: return 0x276; /* 12 */
    }
}
int edit_tile_dozer_id(int dir) {
    switch (dir) {
        case 0: case 1: return 0x223;
        case 2: case 3: return 0x221;
        case 4: case 5: return 0x224;
        case 6: case 7: return 0x222;
        default: return -1;
    }
}

/* Composite one tile into buf[16*16] palette indices.
 * flip=true for shipped bank art (bottom-up), false for
 * port-packed species tiles.  masked: skip 13; opaque:
 * 13 -> 15. */
static void edit_composite_tile(const TileSet *tiles, int tile_id,
                                bool flip, bool masked,
                                uint8_t buf[256]) {
    const uint8_t *bytes = tile_set_tile_bytes(tiles, tile_id);
    if (!bytes) return;
    for (int row = 0; row < 16; ++row) {
        const int src_row = flip ? 15 - row : row;
        for (int i = 0; i < 8; ++i) {
            const uint8_t b = bytes[src_row * 8 + i];
            const uint8_t pair[2] = {(uint8_t)(b >> 4),
                                     (uint8_t)(b & 0x0f)};
            for (int k = 0; k < 2; ++k) {
                uint8_t color = pair[k];
                if (color == TILE_SET_TRANSPARENT) {
                    if (masked) continue;
                    color = 15;
                }
                buf[row * 16 + 2 * i + k] = color;
            }
        }
    }
}

static int edit_wet_nabe(const EditLayers *layers, int cx, int cy) {
    if (layers->water_on == 0) return 0;
    int mask = 0;
    const size_t idx = (size_t)(cy * layers->cols + cx);
    if (cy > 0 &&
        (edit_layer_byte(layers->cell_lo, idx - (size_t)layers->cols) &
         0x40))
        mask |= 8;
    if (cy < layers->rows - 1 &&
        (edit_layer_byte(layers->cell_lo, idx + (size_t)layers->cols) &
         0x40))
        mask |= 4;
    if (cx < layers->cols - 1 &&
        (edit_layer_byte(layers->cell_lo, idx + 1) & 0x40))
        mask |= 2;
    if (cx > 0 && (edit_layer_byte(layers->cell_lo, idx - 1) & 0x40))
        mask |= 1;
    return mask;
}

static int edit_wall_mask(const EditLayers *layers, int cx, int cy) {
    int mask = 0;
    const size_t idx = (size_t)(cy * layers->cols + cx);
    if (cx > 0 &&
        (edit_layer_byte(layers->pres, idx - 1) & 7) == 1)
        mask |= 1;
    if (cy != layers->rows - 1 &&
        (edit_layer_byte(layers->pres, idx + (size_t)layers->cols) & 7) ==
            1)
        mask |= 2;
    if (cx != layers->cols - 1 &&
        (edit_layer_byte(layers->pres, idx + 1) & 7) == 1)
        mask |= 4;
    if (cy > 0 &&
        (edit_layer_byte(layers->pres, idx - (size_t)layers->cols) & 7) ==
            1)
        mask |= 8;
    return mask;
}

/* _gr_CheckerBoxBuf quadrant: top-left 8x8, byte = py even ?
 * Hi[value] : Lo[value], colour = px even ? byte>>4 : byte&15.
 * Tables are the DGROUP pairs already in lifemap.c. */
static void edit_checker(uint8_t buf[256], int value,
                         const uint8_t lo[8], const uint8_t hi[8]) {
    if (value < 0) value = 0;
    if (value > 7) value = 7;
    for (int py = 0; py < 8; ++py) {
        const uint8_t byte = (py % 2 == 0) ? hi[value] : lo[value];
        for (int px = 0; px < 8; ++px)
            buf[py * 16 + px] =
                (uint8_t)((px % 2 == 0) ? (byte >> 4) : (byte & 0x0f));
    }
}

static void edit_draw_cell_tiles(const EditLayers *layers, int cx,
                                 int cy, uint8_t buf[256]) {
    static const uint8_t kMoistLo[8] = {0x66, 0xb6, 0xbb, 0xbb,
                                        0xab, 0xaa, 0x2a, 0x22};
    static const uint8_t kMoistHi[8] = {0x66, 0x6b, 0xbb, 0xba,
                                        0xba, 0xaa, 0xa2, 0x22};
    static const uint8_t kSoilLo[8] = {0x77, 0x76, 0x66, 0x66,
                                       0x63, 0x33, 0x30, 0x00};
    static const uint8_t kSoilHi[8] = {0x77, 0x67, 0x66, 0x66,
                                       0x36, 0x33, 0x03, 0x00};
    static const uint8_t kTempLo[8] = {0xff, 0xfb, 0xbb, 0xbb,
                                       0xb9, 0x99, 0x91, 0x11};
    static const uint8_t kTempHi[8] = {0xff, 0xbf, 0xbb, 0x9b,
                                       0x9b, 0x99, 0x19, 0x11};
    const size_t idx = (size_t)(cy * layers->cols + cx);
    const uint8_t pres = edit_layer_byte(layers->pres, idx);
    const uint8_t lo = edit_layer_byte(layers->cell_lo, idx);
    const int alt = (pres & (uint8_t)layers->hill_on) & 0x78;
    const bool wet = ((lo & (uint8_t)layers->water_on) & 0x40) != 0;
    const int art = pres & 7;
    const bool art_bones =
        art == 5 && (1 & layers->bio_on) != 0;
    const bool art_walls =
        art == 1 && (1 & layers->rocks_on) != 0;
    const bool art_food =
        art == 2 && (1 & layers->food_on) != 0;
    const bool art_mutagens =
        art == 3 && (1 & layers->mutagen_on) != 0;
    const bool art_toxins =
        art == 4 && (1 & layers->poison_on) != 0;
    const bool art_house = art == 7;
    const bool art_fire =
        layers->fire_in_progress != 0 && art == 6;
    const uint8_t animal = edit_layer_byte(layers->animal_cell, idx);
    const uint8_t plant = edit_layer_byte(layers->plant_cell, idx);
    const bool animal_here =
        ((animal & (uint8_t)layers->bio_on) & 0x80) != 0 &&
        layers->animal_active[animal & 0x1f];
    const bool plant_here =
        ((plant & (uint8_t)layers->bio_on) & 0x80) != 0 &&
        layers->plant_active[plant & 0x1f];

    edit_composite_tile(layers->tiles,
                        edit_tile_base_id(pres, alt, wet,
                                          edit_wet_nabe(layers, cx, cy)),
                        true, false, buf);
    bool living = false;
    if (art_bones) {
        edit_composite_tile(layers->tiles, 9, true, true, buf);
    } else if (animal_here) {
        edit_composite_tile(
            layers->tiles,
            256 + 4 * (animal & 0x1f) + ((animal & 0x60) >> 5),
            false, true, buf);
        living = true;
    } else if (plant_here) {
        edit_composite_tile(
            layers->tiles,
            768 + 4 * (plant & 0x1f) + ((plant & 0x60) >> 5),
            false, true, buf);
        living = true;
    } else if (art_walls) {
        edit_composite_tile(
            layers->tiles,
            edit_tile_wall_id(layers->tall_walls != 0,
                              edit_wall_mask(layers, cx, cy)),
            true, true, buf);
    } else if (art_toxins) {
        edit_composite_tile(layers->tiles, 2, true, true, buf);
    } else if (art_mutagens) {
        edit_composite_tile(layers->tiles, 3, true, true, buf);
    } else if (art_food) {
        edit_composite_tile(layers->tiles, 1, true, true, buf);
    } else if (art_house) {
        edit_composite_tile(layers->tiles, 0x225, true, true, buf);
    }
    if (living && (int)idx == layers->hilite_cell) {
        if (layers->hilite_invert)
            for (int i = 0; i < 256; ++i)
                buf[i] = (uint8_t)(15 - buf[i]);
        edit_composite_tile(layers->tiles,
                            7 + (int)((uint8_t)layers->g_time & 1),
                            true, true, buf);
    }
    if (art_fire) {
        uint32_t h = layers->fire_seed ^ (uint32_t)idx * 2654435761u;
        h ^= h >> 13;
        edit_composite_tile(layers->tiles, 0x21d + (int)(h & 3),
                            true, true, buf);
    }
    if (layers->poacher_in_progress != 0 &&
        (int)idx == layers->dozer_cell) {
        const int id = edit_tile_dozer_id(layers->dozer_dir);
        if (id >= 0)
            edit_composite_tile(layers->tiles, id, true, true, buf);
    }
    /* Checker quadrants, in original order temp, moist, soil
     * (soil last overwrites moist on shared parity). */
    const int parity_match = ((cx & 1) == (cy & 1));
    if (layers->temp_on != 0 && !parity_match) {
        const size_t q = (size_t)((cy & ~1) * layers->cols + (cx | 1));
        const int v = (int)((edit_layer_byte(layers->cell_lo, q) &
                             0x38) >>
                            3) +
                      layers->shifted_temp;
        edit_checker(buf, v, kTempLo, kTempHi);
    }
    if (layers->moist_on != 0 && parity_match) {
        const size_t q = (size_t)((cy & ~1) * layers->cols + (cx & ~1));
        const int v = (int)((edit_layer_byte(layers->cell_lo, q) &
                             0x38) >>
                            3) +
                      layers->shifted_rain;
        edit_checker(buf, v, kMoistLo, kMoistHi);
    }
    if (layers->can_edit_soil != 0 && alt != 0 && parity_match) {
        const size_t q = (size_t)((cy | 1) * layers->cols + (cx & ~1));
        const int v =
            (int)((edit_layer_byte(layers->cell_lo, q) & 0x38) >> 3);
        edit_checker(buf, v, kSoilLo, kSoilHi);
    }
}

int draw_edit_tiles(Framebuffer *fb, RectI rect, int view_cell_x,
                    int view_cell_y, const EditLayers *layers,
                    const EditCellColorHook *color_hook,
                    PanelStats *stats) {
    if (!fb || !layers || RectI_empty(rect)) return 0;
    const int cols = (RectI_width(rect) + 15) / 16;
    const int rows = (RectI_height(rect) + 15) / 16;
    const bool use_tiles = layers->tiles &&
                           TileSet_loaded(layers->tiles) &&
                           layers->tiles->bank_loaded;
    int drawn = 0;
    for (int row = 0; row < rows; ++row) {
        for (int col = 0; col < cols; ++col) {
            const int cx = view_cell_x + col;
            const int cy = view_cell_y + row;
            if (cx < 0 || cy < 0 || cx >= layers->cols ||
                cy >= layers->rows)
                continue;
            const size_t idx = (size_t)(cy * layers->cols + cx);
            const int x = rect.left + col * 16;
            const int y = rect.top + row * 16;
            const RectI cell = RectI_make(
                x, y,
                x + 15 < rect.right ? x + 15 : rect.right,
                y + 15 < rect.bottom ? y + 15 : rect.bottom);
            if (use_tiles && !(color_hook && color_hook->fn)) {
                uint8_t buf[256];
                memset(buf, 15, sizeof buf);
                edit_draw_cell_tiles(layers, cx, cy, buf);
                for (int py = 0; py < RectI_height(cell); ++py)
                    for (int px = 0; px < RectI_width(cell); ++px)
                        Framebuffer_set_pixel(
                            fb, cell.left + px, cell.top + py,
                            buf[py * 16 + px]);
                drawn++;
                if (stats) stats->edit_cells++;
                continue;
            }
            uint8_t color;
            if (color_hook && color_hook->fn) {
                color = color_hook->fn(color_hook->ctx, cx, cy);
            } else {
                /* Reconstructed fallback from layer bytes: wet
                 * cells blue, altitude ramp otherwise.  Used
                 * only when no tile bank is loaded (partial /
                 * no-data), where the original art is absent. */
                const uint8_t lo = edit_layer_byte(layers->cell_lo, idx);
                const uint8_t pres = edit_layer_byte(layers->pres, idx);
                color = (lo & 0xc0) ? 4
                        : (uint8_t)(2 + ((pres & 0x78) >> 5));
            }
            panel_fill_rect(fb, cell, color);
            /* Artifact marker (reconstructed): inner outline in
             * the lifemap solid colour for the artifact type. */
            static const uint8_t art_color[8] = {0, 7, 5, 0xb,
                                                 9, 15, 1, 1};
            const int art = edit_layer_byte(layers->pres, idx) & 7;
            if (art != 0 && RectI_width(cell) > 4 &&
                RectI_height(cell) > 4) {
                panel_outline_rect(
                    fb,
                    RectI_make(cell.left + 2, cell.top + 2,
                               cell.right - 2, cell.bottom - 2),
                    art_color[art], 1);
            }
            /* Orgot marker (reconstructed): centre block. */
            if ((edit_layer_byte(layers->animal_cell, idx) & 0x80) ||
                (edit_layer_byte(layers->plant_cell, idx) & 0x80)) {
                panel_fill_rect(
                    fb,
                    RectI_make(cell.left + 6, cell.top + 6,
                               cell.left + 9 < cell.right ? cell.left + 9
                                                          : cell.right,
                               cell.top + 9 < cell.bottom ? cell.top + 9
                                                          : cell.bottom),
                    0xf);
            }
            drawn++;
            if (stats) stats->edit_cells++;
        }
    }
    return drawn;
}

bool edit_window_tile_rect(const WindowDef *window, int origin_x,
                           int origin_y, RectI *out) {
    if (!window || !out) return false;
    /* Largest type-1 custom-area object is the tile area
     * (reconstructed selection; the edit object id is not yet
     * recovered from _win_DrawEditWindow). */
    RectI best = RectI_make(0, 0, -1, -1);
    long best_area = 0;
    for (size_t i = 0; i < window->objects.size; ++i) {
        const ObjectDef *o = &window->objects.data[i];
        if (o->type != 1) continue;
        const RectI r = RectI_make(origin_x + o->client_rect[0],
                                   origin_y + o->client_rect[1],
                                   origin_x + o->client_rect[2],
                                   origin_y + o->client_rect[3]);
        const long area = (long)RectI_width(r) * RectI_height(r);
        if (area > best_area) {
            best_area = area;
            best = r;
        }
    }
    if (best_area <= 0) return false;
    *out = best;
    return true;
}

const char *edit_window_title(void) {
    return "Edit Window - zoomed cells";
}

int edit_legend_count(void) { return 4; }

const EditLegendItem *edit_legend_item(int i) {
    static const EditLegendItem kItems[] = {
        {"Land", 3, EditLegend_Fill},
        {"Water", 12, EditLegend_Fill},
        {"Living", 15, EditLegend_Living},
        {"Artifact", 5, EditLegend_Outline},
    };
    if (i < 0 || i >= edit_legend_count()) return NULL;
    return &kItems[i];
}

void draw_edit_window(Framebuffer *fb, DrawContext *ctx,
                      const WindowDef *window, int origin_x, int origin_y,
                      int view_cell_x, int view_cell_y,
                      const EditLayers *layers,
                      const EditCellColorHook *color_hook,
                      DrawStats *draw_stats, PanelStats *stats,
                      HitRectVec *hits) {
    if (!fb || !ctx || !window) return;
    draw_window(fb, ctx, window, origin_x, origin_y, draw_stats, hits);
    RectI best;
    if (edit_window_tile_rect(window, origin_x, origin_y, &best)) {
        draw_edit_tiles(fb, best, view_cell_x, view_cell_y, layers,
                        color_hook, stats);
        if (stats) stats->objects_overlaid++;
    }
}

/* ---- Edit tools --------------------------------------------------------- */
int edit_tool_artifact_type(int tool) {
    switch (tool) {
        case 0x17: return 1; /* rocks/walls */
        case 0x1b: return 2; /* food */
        case 0x19: return 3; /* mutagen */
        case 0x18: return 4; /* poison/toxins */
        default: return 0;
    }
}

static bool edit_gate_open(int tool, const EditToolGates *gates) {
    if (!gates) return true;
    switch (tool) {
        case 0x16: return gates->water;
        case 0x17: return gates->rocks;
        case 0x1b: return gates->food;
        case 0x19: return gates->mutagen;
        case 0x18: return gates->poison;
        default: return true;
    }
}

static bool edit_cell_in_bounds(const EditLayers *layers, int cx, int cy) {
    return layers && cx >= 0 && cy >= 0 && cx < layers->cols &&
           cy < layers->rows &&
           (size_t)(cy * layers->cols + cx) < layers->cell_lo.size &&
           (size_t)(cy * layers->cols + cx) < layers->pres.size;
}

static void edit_dirty_rect(const EditLayers *layers, int cx, int cy,
                            RectI *dirty_cells) {
    if (!dirty_cells) return;
    *dirty_cells = RectI_make(cx - 1 < 0 ? 0 : cx - 1,
                              cy - 1 < 0 ? 0 : cy - 1,
                              cx + 1 >= layers->cols ? layers->cols - 1
                                                      : cx + 1,
                              cy + 1 >= layers->rows ? layers->rows - 1
                                                      : cy + 1);
}

EditApplyResult begin_edit_stroke(int tool, const EditLayers *layers,
                                  int cx, int cy,
                                  const EditToolGates *gates,
                                  EditStroke *stroke) {
    if (stroke) EditStroke_init(stroke);
    if (is_bio_tool(tool)) return EditApply_NeedsOrgot;
    if (!is_water_tool(tool) && edit_tool_artifact_type(tool) == 0)
        return EditApply_NotEditTool;
    if (!edit_gate_open(tool, gates)) return EditApply_GateOff;
    if (!edit_cell_in_bounds(layers, cx, cy))
        return EditApply_OutOfBounds;
    const size_t idx = (size_t)(cy * layers->cols + cx);
    if (stroke) {
        stroke->tool = tool;
        stroke->active = true;
        stroke->erase_mode =
            is_water_tool(tool)
                ? (layers->cell_lo.data[idx] & 0x40) != 0
                : (layers->pres.data[idx] & 7) ==
                      edit_tool_artifact_type(tool);
    }
    return EditApply_Applied;
}

EditApplyResult apply_edit_stroke(const EditStroke *stroke,
                                  EditLayers *layers, int cx, int cy,
                                  RectI *dirty_cells) {
    if (!stroke || !stroke->active) return EditApply_NotEditTool;
    if (!edit_cell_in_bounds(layers, cx, cy))
        return EditApply_OutOfBounds;
    const size_t idx = (size_t)(cy * layers->cols + cx);
    if (is_water_tool(stroke->tool)) {
        if (stroke->erase_mode) {
            layers->cell_lo.data[idx] &= 0x3f;
            edit_dirty_rect(layers, cx, cy, dirty_cells);
            return EditApply_Erased;
        }
        layers->cell_lo.data[idx] |= 0xc0;
        layers->pres.data[idx] =
            (uint8_t)((layers->pres.data[idx] & 0x87) | 8);
        edit_dirty_rect(layers, cx, cy, dirty_cells);
        return EditApply_Applied;
    }
    const int type = edit_tool_artifact_type(stroke->tool);
    if (type == 0) return EditApply_NotEditTool;
    if (stroke->erase_mode) {
        if ((layers->pres.data[idx] & 7) != type)
            return EditApply_Blocked;
        layers->pres.data[idx] &= 0xf8;
        edit_dirty_rect(layers, cx, cy, dirty_cells);
        return EditApply_Erased;
    }
    /* _DrawArtifact(1, type, x, y): the water check is bypassed
     * by the literal first argument; orgot cells refuse. */
    if ((layers->pres.data[idx] & 7) != 0) return EditApply_Blocked;
    if (edit_layer_byte(layers->animal_cell, idx) & 0x80)
        return EditApply_Blocked;
    if (edit_layer_byte(layers->plant_cell, idx) & 0x80)
        return EditApply_Blocked;
    layers->pres.data[idx] |= (uint8_t)type;
    edit_dirty_rect(layers, cx, cy, dirty_cells);
    return EditApply_Applied;
}

EditApplyResult apply_edit_tool_once(int tool, EditLayers *layers, int cx,
                                     int cy, const EditToolGates *gates,
                                     RectI *dirty_cells) {
    EditStroke stroke;
    EditStroke_init(&stroke);
    const EditApplyResult begun =
        begin_edit_stroke(tool, layers, cx, cy, gates, &stroke);
    if (begun != EditApply_Applied) return begun;
    return apply_edit_stroke(&stroke, layers, cx, cy, dirty_cells);
}

EditApplyResult squirt_orgot_cell(EditLayers *layers, int cx, int cy,
                                  int kind, bool species_selected,
                                  const OrgotAddHook *add_hook,
                                  RectI *dirty_cells) {
    if (!edit_cell_in_bounds(layers, cx, cy))
        return EditApply_OutOfBounds;
    if (!species_selected) return EditApply_Blocked;
    const size_t idx = (size_t)(cy * layers->cols + cx);
    if ((layers->pres.data[idx] & 7) != 0) return EditApply_Blocked;
    if (kind == 1) {
        if (edit_layer_byte(layers->animal_cell, idx) & 0x80)
            return EditApply_Blocked;
    } else if (kind == 2) {
        if (edit_layer_byte(layers->plant_cell, idx) & 0x80)
            return EditApply_Blocked;
    } else {
        return EditApply_Blocked;
    }
    if (!add_hook || !add_hook->fn) return EditApply_NeedsOrgot;
    if (!add_hook->fn(add_hook->ctx, kind, cx, cy))
        return EditApply_Blocked;
    edit_dirty_rect(layers, cx, cy, dirty_cells);
    return EditApply_Applied;
}

/* ---- Session 13: panel layout / tile sync / presentation -------- */
bool panel_window_bbox(const WindowDef *window, RectI *out_bbox) {
    if (!window || !out_bbox) return false;
    bool any = false;
    RectI bbox = RectI_make(0, 0, -1, -1);
    for (size_t i = 0; i < window->objects.size; ++i) {
        const ObjectDef *o = &window->objects.data[i];
        if (!o->rect_resolved) continue;
        if (!any) {
            bbox = RectI_make(o->client_rect[0], o->client_rect[1],
                              o->client_rect[2], o->client_rect[3]);
            any = true;
        } else {
            if (o->client_rect[0] < bbox.left)
                bbox.left = o->client_rect[0];
            if (o->client_rect[1] < bbox.top)
                bbox.top = o->client_rect[1];
            if (o->client_rect[2] > bbox.right)
                bbox.right = o->client_rect[2];
            if (o->client_rect[3] > bbox.bottom)
                bbox.bottom = o->client_rect[3];
        }
    }
    if (!any) return false;
    *out_bbox = bbox;
    return true;
}

bool panel_layout_origin(const WindowDef *window, int surface_w,
                         int surface_h, int *out_x, int *out_y) {
    RectI bbox;
    if (!out_x || !out_y || surface_w <= 0 || surface_h <= 0 ||
        !panel_window_bbox(window, &bbox))
        return false;
    const int bbox_w = bbox.right - bbox.left + 1;
    const int bbox_h = bbox.bottom - bbox.top + 1;
    if (surface_w >= 640 && surface_h >= 480 &&
        window->header[0] >= 0 && window->header[1] >= 0) {
        const int ax = window->header[0] - bbox.left;
        const int ay = window->header[1] - bbox.top;
        if (ax + bbox.left >= 0 && ay + bbox.top >= 0 &&
            ax + bbox.right < surface_w &&
            ay + bbox.bottom < surface_h) {
            *out_x = ax;
            *out_y = ay;
            return true;
        }
    }
    /* Centre; C truncation toward zero on a negative odd
     * difference clips one extra pixel on the right/bottom,
     * i.e. centre-clip within one pixel. */
    *out_x = (surface_w - bbox_w) / 2 - bbox.left;
    *out_y = (surface_h - bbox_h) / 2 - bbox.top;
    return true;
}

RectI panel_layout_clipped_rect(RectI bbox, int origin_x, int origin_y,
                                int surface_w, int surface_h) {
    RectI r = RectI_make(bbox.left + origin_x, bbox.top + origin_y,
                         bbox.right + origin_x,
                         bbox.bottom + origin_y);
    if (r.left < 0) r.left = 0;
    if (r.top < 0) r.top = 0;
    if (r.right >= surface_w) r.right = surface_w - 1;
    if (r.bottom >= surface_h) r.bottom = surface_h - 1;
    return r;
}

bool tile_set_sync_from_bank(TileSet *tiles, const uint8_t *bank,
                             int32_t bank_tiles) {
    if (!tiles || !bank || bank_tiles < TILE_SET_BANK_TILES)
        return false;
    if (!TileSet_loaded(tiles)) tile_set_clear(tiles);
    if (!TileSet_loaded(tiles)) return false;
    memcpy(tiles->tiles.data, bank, TILE_SET_BANK_BYTES);
    tiles->bank_loaded = true;
    return true;
}

static int32_t pres_delta(int32_t current, int32_t seen) {
    /* Counter reset (new world / log re-init) reads as a fresh
     * batch of `current`, never a negative delta. */
    return current >= seen ? current - seen : current;
}

int presentation_consume(PresentationConsumer *consumer,
                         const DailyPresentationLog *log,
                         const PresentationHooks *hooks) {
    if (!consumer || !log) return 0;
    int fired = 0;
    int32_t delta;
    /* Session 27: fire every queued event in order (rings of
     * 16 in the log); only overflow beyond the ring coalesces. */
    delta = pres_delta(log->disaster_dialogs,
                       consumer->seen.disaster_dialogs) +
            pres_delta(log->general_dialogs,
                       consumer->seen.general_dialogs);
    if (delta > 0) {
        int32_t d = pres_delta(log->disaster_dialogs,
                               consumer->seen.disaster_dialogs);
        int32_t start = log->disaster_dialogs < consumer->seen.disaster_dialogs ? 0 : consumer->seen.disaster_dialogs;
        if (d > 16) { consumer->coalesced += (uint64_t)(d - 16);
                      start += d - 16; d = 16; }
        for (int32_t i = 0; i < d; ++i) {
            consumer->dialog_visible = true;
            consumer->dialog_code =
                log->dialog_queue[(start + i) & 15];
            ++consumer->dialogs_shown;
            if (hooks && hooks->show_dialog.fn) {
                hooks->show_dialog.fn(hooks->show_dialog.ctx,
                                      consumer->dialog_code);
                ++fired;
            }
        }
        if (delta > d && d == 0) { /* general dialogs only */
            consumer->dialog_visible = true;
            consumer->dialog_code = log->last_disaster_dialog;
            consumer->dialogs_shown += (uint64_t)delta;
            if (hooks && hooks->show_dialog.fn) {
                hooks->show_dialog.fn(hooks->show_dialog.ctx,
                                      consumer->dialog_code);
                ++fired;
            }
        }
    }
    delta = pres_delta(log->disaster_over_news,
                       consumer->seen.disaster_over_news);
    if (delta > 0) {
        int32_t start = log->disaster_over_news < consumer->seen.disaster_over_news ? 0 : consumer->seen.disaster_over_news;
        int32_t d = delta;
        if (d > 16) { consumer->coalesced += (uint64_t)(d - 16);
                      start += d - 16; d = 16; }
        for (int32_t i = 0; i < d; ++i) {
            consumer->news_visible = true;
            consumer->news_index = log->news_queue[(start + i) & 15];
            consumer->news_event =
                log->news_event_queue[(start + i) & 15];
            ++consumer->news_shown;
            if (hooks && hooks->show_news.fn) {
                hooks->show_news.fn(hooks->show_news.ctx,
                                    consumer->news_index,
                                    consumer->news_event);
                ++fired;
            }
        }
    }
    delta = pres_delta(log->songs_begun, consumer->seen.songs_begun);
    if (delta > 0) {
        int32_t start = log->songs_begun < consumer->seen.songs_begun ? 0 : consumer->seen.songs_begun, d = delta;
        if (d > 16) { consumer->coalesced += (uint64_t)(d - 16);
                      start += d - 16; d = 16; }
        for (int32_t i = 0; i < d; ++i) {
            consumer->last_song_code = log->song_queue[(start + i) & 15];
            ++consumer->songs_fired;
            if (hooks && hooks->begin_song.fn) {
                hooks->begin_song.fn(hooks->begin_song.ctx,
                                     consumer->last_song_code);
                ++fired;
            }
        }
    }
    delta = pres_delta(log->sounds_played,
                       consumer->seen.sounds_played);
    if (delta > 0) {
        int32_t start = log->sounds_played < consumer->seen.sounds_played ? 0 : consumer->seen.sounds_played, d = delta;
        if (d > 16) { consumer->coalesced += (uint64_t)(d - 16);
                      start += d - 16; d = 16; }
        for (int32_t i = 0; i < d; ++i) {
            consumer->last_sound_code =
                log->sound_queue[(start + i) & 15];
            ++consumer->sounds_fired;
            if (hooks && hooks->play_sound.fn) {
                hooks->play_sound.fn(hooks->play_sound.ctx,
                                     consumer->last_sound_code);
                ++fired;
            }
        }
    }
    delta = pres_delta(log->census_window_updates,
                       consumer->seen.census_window_updates);
    if (delta > 0) {
        int32_t start = log->census_window_updates < consumer->seen.census_window_updates ? 0 : consumer->seen.census_window_updates, d = delta;
        if (d > 16) { consumer->coalesced += (uint64_t)(d - 16);
                      start += d - 16; d = 16; }
        for (int32_t i = 0; i < d; ++i) {
            consumer->last_census_window =
                log->census_queue[(start + i) & 15];
            ++consumer->census_updates_fired;
            if (hooks && hooks->census_update.fn) {
                hooks->census_update.fn(hooks->census_update.ctx,
                                        consumer->last_census_window);
                ++fired;
            }
        }
    }
    delta = pres_delta(log->service_songs,
                       consumer->seen.service_songs);
    if (delta > 0) consumer->service_noops += (uint64_t)delta;
    consumer->seen = *log;
    return fired;
}

void presentation_dismiss_dialog(PresentationConsumer *consumer) {
    if (consumer) consumer->dialog_visible = false;
}
void presentation_dismiss_news(PresentationConsumer *consumer) {
    if (consumer) consumer->news_visible = false;
}

/* ---- Session 15: SpeciesLab canvas + modal dialog ---------------- */
bool species_lab_canvas_hit(RectI rect, int px, int py, int *out_x,
                            int *out_y) {
    /* Paint loop 8:0x617c: cell = (pos - rect_origin) >> 3. */
    const int cx = (px - rect.left) >> 3;
    const int cy = (py - rect.top) >> 3;
    if (px < rect.left || py < rect.top || cx < 0 || cx > 15 ||
        cy < 0 || cy > 15)
        return false;
    if (out_x) *out_x = cx;
    if (out_y) *out_y = cy;
    return true;
}

void draw_species_lab_canvas(Framebuffer *fb, RectI rect,
                             const SpeciesLabEditor *editor,
                             PanelStats *stats) {
    if (!fb || !editor || RectI_empty(rect)) return;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            const int px = species_lab_editor_pixel(
                editor, editor->selected_part, x, y);
            if (px < 0) continue;
            RectI cell = RectI_make(rect.left + x * 8,
                                    rect.top + y * 8,
                                    rect.left + x * 8 + 7,
                                    rect.top + y * 8 + 7);
            if (cell.left > rect.right || cell.top > rect.bottom)
                continue;
            if (cell.right > rect.right) cell.right = rect.right;
            if (cell.bottom > rect.bottom) cell.bottom = rect.bottom;
            /* Session 30 item 5: 13 is the transparent key;
             * the opaque tile path (_gr_FastMaskTileNoMask)
             * maps it to white (15), it is never shown raw. */
            panel_fill_rect(fb, cell,
                            (uint8_t)(px == 13 ? 15 : px));
            if (stats) stats->edit_cells++;
        }
    }
    panel_outline_rect(
        fb,
        RectI_make(rect.left, rect.top,
                   rect.left + 127 < rect.right ? rect.left + 127
                                                : rect.right,
                   rect.top + 127 < rect.bottom ? rect.top + 127
                                                : rect.bottom),
        0, 1);
}

void draw_species_lab_window_editor(
    Framebuffer *fb, DrawContext *ctx, const WindowDef *window,
    int origin_x, int origin_y, const BioLabState *state,
    const SpeciesLabEditor *editor, const PanelTileHook *hook,
    DrawStats *draw_stats, PanelStats *stats, HitRectVec *hits) {
    draw_species_lab_window(fb, ctx, window, origin_x, origin_y,
                            state, hook, draw_stats, stats, hits);
    if (!fb || !window || !editor) return;
    RectI r;
    if (panel_object_rect(window, 0xd2f, origin_x, origin_y, &r)) {
        draw_species_lab_canvas(fb, r, editor, stats);
        if (stats) stats->objects_overlaid++;
    }
}

int modal_dialog_geometry_h(int surface_w, int surface_h,
                            const int results[3], int result_count,
                            int box_h, RectI *out_box,
                            RectI buttons[3]) {
    if (surface_w <= 0 || surface_h <= 0 || !out_box) return 0;
    if (result_count < 1) result_count = 1;
    if (result_count > 3) result_count = 3;
    (void)results;
    int w = surface_w - 32;
    if (w > 320) w = 320;
    if (w < 96) w = surface_w < 96 ? surface_w : 96;
    int h = surface_h - 32;
    const int cap = box_h > 0 ? box_h : 200;
    if (h > cap) h = cap;
    if (h < 80) h = surface_h < 80 ? surface_h : 80;
    const int left = (surface_w - w) / 2;
    const int top = (surface_h - h) / 2;
    *out_box = RectI_make(left, top, left + w - 1, top + h - 1);
    /* Buttons along the bottom, centred as a group; the
     * template OK button is 30x15 dialog units at y = cy-20
     * (5:0xac4e), scaled here to 64x24 px [reconstructed]. */
    const int bw = 64, bh = 24, gap = 12;
    const int total = result_count * bw + (result_count - 1) * gap;
    int bx = left + (w - total) / 2;
    const int by = top + h - bh - 12;
    for (int i = 0; i < result_count; ++i) {
        if (buttons)
            buttons[i] = RectI_make(bx, by, bx + bw - 1, by + bh - 1);
        bx += bw + gap;
    }
    return result_count;
}

int modal_dialog_geometry(int surface_w, int surface_h,
                          const int results[3], int result_count,
                          RectI *out_box, RectI buttons[3]) {
    return modal_dialog_geometry_h(surface_w, surface_h, results,
                                   result_count, 0, out_box,
                                   buttons);
}

const char *modal_button_label(int result_id) {
    switch (result_id) {
        case 1: return "OK";
        case 2: return "Cancel";
        case 3: return "Abort";
        case 4: return "Retry";
        case 5: return "Ignore";
        case 6: return "Yes";
        case 7: return "No";
        default: return "OK";
    }
}

/* Word-wrap body text into the modal box, centred per line.
 * Long words are hard-split.  Returns lines drawn. */
static int draw_modal_body(Framebuffer *fb, RectI box, int top,
                           int bottom, const char *body,
                           const ResolvedFont *font) {
    if (!body || !body[0]) return 0;
    const int line_h = font && font->height > 0
                           ? font->height + 2
                           : EMBEDDED_FONT_CHAR_HEIGHT + 2;
    const int avail_w = RectI_width(box) - 32;
    if (avail_w < 28) return 0;
    int lines = 0;
    const char *p = body;
    while (*p && top + line_h <= bottom) {
        /* Paragraph breaks: \n\n leaves a blank line (was
         * swallowed by the leading-blank skip). */
        if (p[0] == '\n' && p[1] == '\n') {
            p += 2; top += line_h; continue;
        }
        while (*p == ' ' || *p == '\t' || *p == '\n') ++p;
        if (!*p) break;
        /* Grow the line word by word while it fits. */
        const char *line_start = p;
        const char *line_end = p; /* exclusive, at a word end */
        const char *q = p;
        while (*q && *q != '\n') {
            const char *word_end = q;
            while (*word_end && *word_end != ' ' && *word_end != '\t' &&
                   *word_end != '\n')
                ++word_end;
            const SlStringView cand =
                sl_string_view_n(line_start, (size_t)(word_end - line_start));
            if (text_width(font, cand) > avail_w) break;
            line_end = word_end;
            q = word_end;
            while (*q == ' ' || *q == '\t' || *q == '\n') ++q;
        }
        if (line_end == line_start) {
            /* Single word wider than the box: hard-split it. */
            size_t n = 0;
            while (line_start[n] && line_start[n] != ' ' &&
                   line_start[n] != '\n' &&
                   text_width(font, sl_string_view_n(line_start, n + 1)) <=
                       avail_w)
                ++n;
            if (n == 0) n = 1;
            line_end = line_start + n;
            q = line_end;
        }
        const SlStringView view =
            sl_string_view_n(line_start, (size_t)(line_end - line_start));
        const int w = text_width(font, view);
        const int x = box.left + (RectI_width(box) - w) / 2;
        draw_text_clipped(
            fb,
            RectI_make(box.left + 8, top, box.right - 8, top + line_h - 1),
            x, top, view, font, 0, sl_optional_u8_some(15));
        ++lines;
        top += line_h;
        p = q;
    }
    return lines;
}

void draw_modal_dialog_layout(Framebuffer *fb, int bitmap_id,
                              const int results[3],
                              int result_count, const char *title,
                              const char *body,
                              const ResolvedFont *font, int focus,
                              PanelStats *stats, int box_h,
                              int body_reserve) {
    (void)bitmap_id; /* icon art is user data; caller blits it */
    if (!fb) return;
    if (body_reserve < 0) body_reserve = 0;
    RectI box, buttons[3];
    const int count = modal_dialog_geometry_h(
        fb->width, fb->height, results, result_count, box_h, &box,
        buttons);
    if (count == 0) return;
    ResolvedFont fallback = embedded_font();
    if (!font || !ResolvedFont_ok(font)) font = &fallback;
    const int font_h = font->height > 0 ? font->height
                                        : EMBEDDED_FONT_CHAR_HEIGHT;
    /* DISASTERDLG WM_PAINT: white fill (colour 15). */
    panel_fill_rect(fb, box, 15);
    panel_outline_rect(fb, box, 0, 2);
    /* Caption bar with readable title (white on colour 1). */
    const int caption_h = font_h + 6;
    panel_fill_rect(
        fb, RectI_make(box.left + 2, box.top + 2, box.right - 2,
                       box.top + 1 + caption_h),
        1);
    if (!title || !title[0]) title = "SimLife";
    {
        const SlStringView view = sl_string_view(title);
        const int w = text_width(font, view);
        int x = box.left + (RectI_width(box) - w) / 2;
        if (x < box.left + 8) x = box.left + 8;
        draw_text_clipped(
            fb,
            RectI_make(box.left + 4, box.top + 2, box.right - 4,
                       box.top + 1 + caption_h),
            x, box.top + 2 + (caption_h - font_h) / 2, view, font, 15,
            sl_optional_u8_some(1));
    }
    /* Body text between caption (plus any picture reserve the
     * caller blits into) and buttons. */
    draw_modal_body(fb, box, box.top + caption_h + 14 + body_reserve,
                    buttons[0].top - 8, body, font);
    for (int i = 0; i < count; ++i) {
        panel_fill_rect(fb, buttons[i], 7);
        panel_outline_rect(fb, buttons[i], 0, 1);
        if (i == focus)
            panel_outline_rect(
                fb,
                RectI_make(buttons[i].left + 2, buttons[i].top + 2,
                           buttons[i].right - 2, buttons[i].bottom - 2),
                0, 1);
        const char *label =
            modal_button_label(results ? results[i] : 1);
        const SlStringView view = sl_string_view(label);
        const int w = text_width(font, view);
        const int x = buttons[i].left + (RectI_width(buttons[i]) - w) / 2;
        const int y =
            buttons[i].top + (RectI_height(buttons[i]) - font_h) / 2;
        draw_text_clipped(fb, buttons[i], x, y, view, font, 0,
                          sl_optional_u8_some(7));
    }
    if (stats) stats->objects_overlaid++;
}

void draw_modal_dialog_ex(Framebuffer *fb, int bitmap_id,
                          const int results[3], int result_count,
                          const char *title, const char *body,
                          const ResolvedFont *font, int focus,
                          PanelStats *stats) {
    draw_modal_dialog_layout(fb, bitmap_id, results, result_count,
                             title, body, font, focus, stats, 0, 0);
}

void draw_modal_dialog(Framebuffer *fb, int bitmap_id,
                       const int results[3], int result_count,
                       PanelStats *stats) {
    draw_modal_dialog_ex(fb, bitmap_id, results, result_count,
                         "SimLife", "Choose an option.", NULL, 0,
                         stats);
}

int modal_dialog_hit_h(int surface_w, int surface_h,
                       const int results[3], int result_count,
                       int box_h, int px, int py) {
    RectI box, buttons[3];
    const int count = modal_dialog_geometry_h(
        surface_w, surface_h, results, result_count, box_h, &box,
        buttons);
    for (int i = 0; i < count; ++i)
        if (RectI_contains(buttons[i], px, py))
            return results ? results[i] : 1;
    return 0;
}

int modal_dialog_hit(int surface_w, int surface_h,
                     const int results[3], int result_count, int px,
                     int py) {
    return modal_dialog_hit_h(surface_w, surface_h, results,
                              result_count, 0, px, py);
}
