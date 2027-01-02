/* See census_graph.h for provenance and the [V]/[H] evidence key. */
#include "census_graph.h"

#include <stdio.h>
#include <stdlib.h>

/* ---- Window registry ---------------------------------------------- */
/* seg-10 offsets from notes/symbols.tsv [V]. */
static const CensusWindowInfo kWindows[CensusWindow_Count] = {
    {CensusWindow_Graph, 20, 0x1400, 0x01ea, 0x30e8, 0x17d2, 0x1402},
    {CensusWindow_Diversity, 17, 0x1100, 0x4b4a, 0x4d32, 0x4f60, 0x1102},
    {CensusWindow_Evaluation, 21, 0x1500, 0xd9ce, 0xd9de, 0xde92, 0},
    {CensusWindow_GenePool, 22, 0x1600, 0xa5f0, 0xb7b6, 0xba16, 0x163c},
    {CensusWindow_Attractor, 23, 0x1700, 0xc6f4, 0xc962, 0xca7a, 0x1703},
    {CensusWindow_Mortality, 24, 0x1800, 0x5320, 0x57e8, 0x593c, 0x180c},
    {CensusWindow_Population, 25, 0x1900, 0x6584, 0x6756, 0x6782, 0x1906},
    {CensusWindow_FoodWeb, 26, 0x1a00, 0x6f18, 0x7332, 0x7502, 0x1a28},
    {CensusWindow_History, 28, 0x1c00, 0xd44a, 0xd51c, 0xd5ae, 0x1c08},
};

const CensusWindowInfo *census_window_info(CensusWindowKind kind) {
    if (kind < 0 || kind >= CensusWindow_Count) return NULL;
    return &kWindows[kind];
}

bool census_window_kind_for_index(int window_index,
                                  CensusWindowKind *out_kind) {
    for (int i = 0; i < CensusWindow_Count; ++i) {
        if (kWindows[i].window_index == window_index) {
            if (out_kind) *out_kind = kWindows[i].kind;
            return true;
        }
    }
    return false;
}

bool census_object_rect(const WindowDef *window, int object_id,
                        int origin_x, int origin_y, RectI *out) {
    if (!window || !out) return false;
    const int index = object_id & 0xff;
    if (index < 0 || index >= (int)window->objects.size) return false;
    const ObjectDef *o = &window->objects.data[index];
    /* Sweep 5: clamp origin so origin+client_rect cannot overflow
     * (client_rect is int16; real origins are framebuffer-sized). */
    if (origin_x > 1000000) origin_x = 1000000;
    if (origin_x < -1000000) origin_x = -1000000;
    if (origin_y > 1000000) origin_y = 1000000;
    if (origin_y < -1000000) origin_y = -1000000;
    *out = RectI_make(origin_x + o->client_rect[0],
                      origin_y + o->client_rect[1],
                      origin_x + o->client_rect[2],
                      origin_y + o->client_rect[3]);
    return true;
}

int census_species_tile_id(bool animal, int species_index) {
    if (species_index < 0 || species_index > 31)
        return census_empty_tile_id(animal);
    return animal ? (species_index + 0x40) * 4
                  : species_index * 4 + 0x302;
}

int census_empty_tile_id(bool animal) { return animal ? 5 : 6; }

/* ---- Graph slots ---------------------------------------------------- */
void CensusGraphSeries_init(CensusGraphSeries *self) {
    memset(self, 0, sizeof *self);
    self->sel = 1; /* off */
    self->selected_species = -1;
    self->label_mode = 3;
}

uint8_t census_graph_slot_color(int slot) {
    static const uint8_t colors[CENSUS_GRAPH_SLOTS] = {1, 4, 2, 0xb};
    return slot >= 0 && slot < CENSUS_GRAPH_SLOTS ? colors[slot] : 0;
}

int census_graph_tile_object(int slot) {
    /* Helper 10:0x37f6 pushes [V]: red 140b, blue 141f,
     * green 1420, yellow 1421 (slot order red/blue/green/yellow). */
    static const int objs[CENSUS_GRAPH_SLOTS] = {0x140b, 0x141f, 0x1420,
                                                 0x1421};
    return slot >= 0 && slot < CENSUS_GRAPH_SLOTS ? objs[slot] : -1;
}

int census_graph_species_box_object(int slot) {
    /* _UpdateCensusGraph _FillInSpeciesBox calls [V]. */
    static const int objs[CENSUS_GRAPH_SLOTS] = {0x1405, 0x140d, 0x140e,
                                                 0x140f};
    return slot >= 0 && slot < CENSUS_GRAPH_SLOTS ? objs[slot] : -1;
}

int census_graph_tile_id(const CensusGraphSeries *slot) {
    if (!slot) return 6;
    if (slot->sel == 0x0e) return 0x21a; /* eco score [V] */
    if (slot->all_down && !slot->animal_down) return 0x0e;
    if (slot->all_down && slot->animal_down) return 0x0f;
    if (slot->selected_species < 0)
        return census_empty_tile_id(slot->animal_down);
    return census_species_tile_id(slot->animal_down,
                                  slot->selected_species);
}

CensusGraphSource census_graph_stat_source(uint8_t sel, bool daily) {
    CensusGraphSource src;
    src.kind = CensusGraphSource_None;
    src.label_mode = 3;
    src.proto_offset = -1;
    if (sel == 0x0e) {
        src.kind = CensusGraphSource_EcoScore;
        src.label_mode = 1;
        return src;
    }
    if (sel == 0x0d) {
        src.kind = CensusGraphSource_Biomass;
        src.label_mode = 2; /* 10:0x3fbe [V] */
        src.proto_offset = daily ? 0x184 : 0x180;
        return src;
    }
    if (sel >= 3 && sel <= 5) {
        /* Inline u16[50] arrays, 0x64 stride [V 10:0x059c]. */
        src.kind = CensusGraphSource_InlineU16;
        src.label_mode = 1;
        src.proto_offset =
            (daily ? 0x2b4 : 0x188) + (sel - 3) * 0x64;
        return src;
    }
    if (sel >= 6 && sel <= 12) {
        /* Far byte[50] stat buffers; far-pointer fields are
         * contiguous from +0x164 (daily) / +0x148 (yearly) for
         * sel 6..12 [V 10:0x059c switch]. */
        src.kind = CensusGraphSource_FarBytes;
        src.label_mode = 2;
        src.proto_offset =
            (daily ? 0x164 : 0x148) + (sel - 6) * 4;
        return src;
    }
    return src;
}

int census_graph_accumulate_species(uint32_t values[CENSUS_GRAPH_POINTS],
                                    uint16_t counts[CENSUS_GRAPH_POINTS],
                                    uint8_t counter,
                                    CensusGraphSource source,
                                    const void *data,
                                    const uint16_t *population) {
    if (!values || !data) return 0;
    if (source.kind != CensusGraphSource_InlineU16 &&
        source.kind != CensusGraphSource_FarBytes)
        return 0;
    const uint16_t *u16 = (const uint16_t *)data;
    const uint8_t *u8 = (const uint8_t *)data;
    int slot = counter;
    for (int i = 0; i < CENSUS_GRAPH_POINTS; ++i) {
        /* Stat reader: ++counter, wrap 50 -> 0, then read [V]. */
        slot++;
        if (slot == CENSUS_GRAPH_POINTS) slot = 0;
        if (slot < 0 || slot >= CENSUS_GRAPH_POINTS) slot = 0;
        values[i] += source.kind == CensusGraphSource_InlineU16
                         ? (uint32_t)u16[slot]
                         : (uint32_t)u8[slot];
        if (counts && population && population[slot] != 0) counts[i]++;
    }
    return CENSUS_GRAPH_POINTS;
}

void census_graph_average_series(uint32_t values[CENSUS_GRAPH_POINTS],
                                 const uint16_t counts[CENSUS_GRAPH_POINTS],
                                 uint8_t label_mode) {
    if (!values || !counts || label_mode != 2) return;
    for (int i = 0; i < CENSUS_GRAPH_POINTS; ++i) {
        /* __aFFauldiv: signed long divide in place [V 10:0x0a9d];
         * counts[i]==0 is first stored back as 1. */
        const int32_t n = counts[i] ? counts[i] : 1;
        values[i] = (uint32_t)((int32_t)values[i] / n);
    }
}

void census_graph_fill_eco(CensusGraphSeries *slot,
                           const CensusEcoScoreHook *hook) {
    if (!slot) return;
    slot->label_mode = 1;
    for (int i = 0; i < CENSUS_GRAPH_POINTS; ++i)
        slot->values[i] =
            hook && hook->fn ? hook->fn(hook->ctx, i) : 0;
}

bool census_graph_biomass_point(const uint32_t series[CENSUS_GRAPH_POINTS],
                                int counter, int offset, bool is_selected,
                                uint32_t *selected_out, uint32_t *total) {
    if (!series) return false;
    int slot = counter + offset + 1;
    if (slot > 0x31) slot = counter + offset - 0x31;
    if (slot < 0 || slot >= CENSUS_GRAPH_POINTS) return false;
    if (total) *total += series[slot];
    if (is_selected && selected_out) *selected_out = series[slot];
    return true;
}

bool census_graph_slot_visible(const CensusGraphSeries *slot) {
    if (!slot || slot->sel == 1) return false;
    if (slot->selected_species == -1 && !slot->all_down &&
        slot->sel != 0x0e)
        return false;
    return true;
}

uint32_t census_graph_compute_scales(
    RectI graph_rect, CensusGraphSeries slots[CENSUS_GRAPH_SLOTS]) {
    if (!slots) return 0;
    const int plot_height = graph_rect.bottom - graph_rect.top - 2;
    uint32_t label_max = 0;
    for (int s = 0; s < CENSUS_GRAPH_SLOTS; ++s) {
        if (slots[s].label_mode == 2)
            slots[s].scale = (uint32_t)(plot_height << 1);
    }
    for (int s = 0; s < CENSUS_GRAPH_SLOTS; ++s) {
        if (slots[s].label_mode != 1) continue;
        /* Helper 10:0x0ace inclusion test [V] (same shape as the
         * plotter visibility test, without the sel==1 skip). */
        if (slots[s].selected_species == -1 && !slots[s].all_down &&
            slots[s].sel != 0x0e)
            continue;
        for (int i = 0; i < CENSUS_GRAPH_POINTS; ++i)
            if (slots[s].values[i] > label_max)
                label_max = slots[s].values[i];
    }
    const uint32_t scale =
        label_max == 0
            ? 0x200u
            : (uint32_t)(((uint32_t)plot_height << 9) / label_max);
    for (int s = 0; s < CENSUS_GRAPH_SLOTS; ++s)
        if (slots[s].label_mode == 1) slots[s].scale = scale;
    return label_max;
}

int census_graph_plot_points(RectI graph_rect,
                             const CensusGraphSeries *slot, bool full_50,
                             bool rescale,
                             uint32_t transformed_out[CENSUS_GRAPH_POINTS],
                             CensusPoint points[CENSUS_GRAPH_POINTS]) {
    if (!slot || !points || RectI_empty(graph_rect)) return 0;
    if (!census_graph_slot_visible(slot)) return 0;
    const int count = full_50 ? CENSUS_GRAPH_POINTS : 49;
    for (int i = 0; i < count; ++i) {
        uint32_t v = slot->values[i];
        if (rescale) {
            /* (value*scale)>>9, high word zeroed [V 10:0x00e0]. */
            v = (uint32_t)(((uint64_t)v * slot->scale) >> 9) & 0xffffu;
        }
        if (transformed_out) transformed_out[i] = v;
        int x = graph_rect.left + 1 +
                (graph_rect.right - graph_rect.left) * i / 49;
        if (x >= graph_rect.right - 1) x = graph_rect.right - 2;
        int y = graph_rect.bottom - (int)(v & 0xffffu) - 1;
        if (y >= graph_rect.bottom - 1) y = graph_rect.bottom - 2;
        points[i].x = x;
        points[i].y = y;
    }
    return count;
}

/* ---- Graph labels --------------------------------------------------- */
void CensusGraphLabels_init(CensusGraphLabels *self) {
    memset(self, 0, sizeof *self);
}

void census_graph_compute_labels(
    const CensusGraphSeries slots[CENSUS_GRAPH_SLOTS], uint32_t label_max,
    const uint32_t eco_label_values[6], CensusGraphLabels *out) {
    if (!out) return;
    CensusGraphLabels_init(out);
    if (!slots) return;
    for (int s = 0; s < CENSUS_GRAPH_SLOTS; ++s) {
        if (slots[s].label_mode == 1) out->numeric_visible = true;
        if (slots[s].label_mode == 2) out->eco_visible = true;
    }
    out->numeric_values[0] = 0;
    out->numeric_values[5] = label_max;
    out->intermediates_visible =
        out->numeric_visible && label_max >= 5;
    for (int i = 1; i <= 4; ++i)
        out->numeric_values[i] =
            (uint32_t)((label_max * (uint32_t)(2 * i)) / 10u);
    if (eco_label_values)
        for (int i = 0; i < 6; ++i) out->eco_values[i] = eco_label_values[i];
}

int census_graph_numeric_label_object(int i) {
    static const int objs[6] = {0x142c, 0x142e, 0x142f,
                                0x1430, 0x1431, 0x142d};
    return i >= 0 && i < 6 ? objs[i] : -1;
}

int census_graph_eco_label_object(int i) {
    return i >= 0 && i < 6 ? 0x1426 + i : -1;
}

/* Draw decimal text into a label object using its font/colour.
 * [H] rendering; values are [V]. */
static void draw_label_value(Framebuffer *fb, DrawContext *ctx,
                             const WindowDef *window, int object_id,
                             int origin_x, int origin_y, uint32_t value,
                             PanelStats *stats) {
    RectI r;
    if (!census_object_rect(window, object_id, origin_x, origin_y, &r))
        return;
    char buf[16];
    snprintf(buf, sizeof buf, "%lu", (unsigned long)value);
    const ObjectDef *o = &window->objects.data[object_id & 0xff];
    const ResolvedFont font = resolve_font(&ctx->fonts, object_font_id(o));
    const ColorEntry color =
        WinColors_get(&ctx->colors, object_color_index(o, false));
    panel_fill_rect(fb, r, color.bg);
    draw_text_clipped(fb, r, r.left, r.top, sl_string_view(buf), &font,
                      color.fg, sl_optional_u8_none());
    if (stats) stats->objects_overlaid++;
}

/* Erase a label object to its own background colour (session
 * 39: hidden axis labels). */
static void blank_label_object(Framebuffer *fb, DrawContext *ctx,
                               const WindowDef *window, int object_id,
                               int origin_x, int origin_y,
                               PanelStats *stats) {
    RectI r;
    if (!census_object_rect(window, object_id, origin_x, origin_y, &r))
        return;
    const ObjectDef *o = &window->objects.data[object_id & 0xff];
    const ColorEntry color =
        WinColors_get(&ctx->colors, object_color_index(o, false));
    panel_fill_rect(fb, r, color.bg);
    if (stats) stats->objects_overlaid++;
}

int draw_census_graph_overlay(Framebuffer *fb, DrawContext *ctx,
                              const WindowDef *window, int origin_x,
                              int origin_y,
                              CensusGraphSeries slots[CENSUS_GRAPH_SLOTS],
                              const uint32_t eco_label_values[6],
                              const PanelTileHook *tile_hook,
                              PanelStats *stats) {
    if (!fb || !ctx || !window || !slots) return 0;
    RectI rect;
    if (!census_object_rect(window, 0x1402, origin_x, origin_y, &rect))
        return 0;
    const uint32_t label_max = census_graph_compute_scales(rect, slots);
    /* Grid verbatim [V]: outline colour 0, fifths colour 7. */
    panel_fill_rect(fb, rect, 8);
    panel_outline_rect(fb, rect, 0, 1);
    const int step_x = (RectI_width(rect) - 1) / 5;
    const int step_y = (RectI_height(rect) - 1) / 5;
    for (int i = 1; i <= 4; ++i) {
        panel_draw_line(fb, rect.left + 1, rect.top + i * step_y,
                        rect.right - 2, rect.top + i * step_y, 7);
        panel_draw_line(fb, rect.left + i * step_x, rect.top + 1,
                        rect.left + i * step_x, rect.bottom - 2, 7);
    }
    int plotted = 0;
    for (int s = 0; s < CENSUS_GRAPH_SLOTS; ++s) {
        CensusPoint points[CENSUS_GRAPH_POINTS];
        const int n = census_graph_plot_points(rect, &slots[s], true,
                                               true, NULL, points);
        if (n > 0 && stats) stats->graph_series++;
        for (int i = 1; i < n; ++i)
            panel_draw_line(fb, points[i - 1].x, points[i - 1].y,
                            points[i].x, points[i].y,
                            census_graph_slot_color(s));
        plotted += n;
        RectI tr;
        if (census_object_rect(window, census_graph_tile_object(s),
                               origin_x, origin_y, &tr)) {
            panel_draw_tile(fb, tile_hook, census_graph_tile_id(&slots[s]),
                            tr.left, tr.top, stats);
            if (stats) stats->objects_overlaid++;
        }
    }
    if (stats) stats->graph_points += plotted;
    if (stats) stats->objects_overlaid++; /* graph object itself */
    CensusGraphLabels labels;
    census_graph_compute_labels(slots, label_max, eco_label_values,
                                &labels);
    if (labels.numeric_visible) {
        draw_label_value(fb, ctx, window,
                         census_graph_numeric_label_object(0), origin_x,
                         origin_y, labels.numeric_values[0], stats);
        draw_label_value(fb, ctx, window,
                         census_graph_numeric_label_object(5), origin_x,
                         origin_y, labels.numeric_values[5], stats);
        if (labels.intermediates_visible) {
            for (int i = 1; i <= 4; ++i)
                draw_label_value(fb, ctx, window,
                                 census_graph_numeric_label_object(i),
                                 origin_x, origin_y,
                                 labels.numeric_values[i], stats);
        } else {
            /* Session 39: hidden intermediates must be blanked,
             * not left as the authored "%ld" objects' default
             * "0" text (draw_window already painted them), or
             * the axis reads 1,0,0,0,0,0. */
            for (int i = 1; i <= 4; ++i)
                blank_label_object(
                    fb, ctx, window,
                    census_graph_numeric_label_object(i), origin_x,
                    origin_y, stats);
        }
    } else {
        /* No numeric series: blank the whole numeric axis so
         * no stale authored "0" labels survive. */
        for (int i = 0; i < 6; ++i)
            blank_label_object(fb, ctx, window,
                               census_graph_numeric_label_object(i),
                               origin_x, origin_y, stats);
    }
    if (labels.eco_visible)
        for (int i = 0; i < 6; ++i)
            draw_label_value(fb, ctx, window,
                             census_graph_eco_label_object(i), origin_x,
                             origin_y, labels.eco_values[i], stats);
    return plotted;
}

void draw_census_graph_overlay_window(
    Framebuffer *fb, DrawContext *ctx, const WindowDef *window,
    int origin_x, int origin_y, CensusGraphSeries slots[CENSUS_GRAPH_SLOTS],
    const uint32_t eco_label_values[6], const PanelTileHook *tile_hook,
    DrawStats *draw_stats, PanelStats *stats, HitRectVec *hits) {
    if (!fb || !ctx || !window) return;
    draw_window(fb, ctx, window, origin_x, origin_y, draw_stats, hits);
    draw_census_graph_overlay(fb, ctx, window, origin_x, origin_y, slots,
                              eco_label_values, tile_hook, stats);
}

/* ---- History -------------------------------------------------------- */
void CensusHistoryView_init(CensusHistoryView *self) {
    memset(self, 0, sizeof *self);
    self->selected_line = -1;
}

bool census_history_message_present(const CensusHistoryView *view,
                                    uint8_t event, uint8_t species,
                                    int count) {
    if (!view || !view->event || !view->species) return false;
    if (count > CENSUS_HISTORY_ENTRIES) count = CENSUS_HISTORY_ENTRIES;
    for (int i = 0; i < count; ++i)
        if (view->event[i] == event && view->species[i] == species)
            return true;
    return false;
}

void census_history_erase(uint8_t event[CENSUS_HISTORY_ENTRIES],
                          int *next_to_write) {
    if (event) memset(event, 0, CENSUS_HISTORY_ENTRIES);
    if (next_to_write) *next_to_write = 0;
}

uint8_t census_history_event_color(uint8_t event) {
    /* Switch in _DrawHistoryText [V]. */
    switch (event) {
        case 1: case 3: case 4: case 5: case 7: case 9: case 0xb:
        case 0xd: case 0xf: case 0x10: case 0x12: case 0x14: case 0x2a:
            return 1;
        case 0x19: case 0x3c: case 0x42: case 0x45: case 0x46: case 0x47:
            return 5;
        case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f:
            return 0xd;
        case 0x20: case 0x21: case 0x22: case 0x23: case 0x24: case 0x25:
        case 0x26: case 0x27: case 0x28: case 0x29:
            return 4;
        case 0x31: case 0x32: case 0x33: case 0x34: case 0x35: case 0x36:
        case 0x37: case 0x38:
            return 2;
        default:
            return 0;
    }
}

int census_history_species_tile_id(uint8_t stored_species) {
    if (stored_species == 0xff || stored_species == 0xfe) return 0x22c;
    if ((stored_species & 0x80) == 0)
        return (stored_species & 0x1f) * 4 + 0x302;
    return ((stored_species & 0x1f) + 0x40) * 4;
}

int census_history_rows(const CensusHistoryView *view,
                        CensusHistoryRow rows[CENSUS_HISTORY_ROWS]) {
    if (!view || !rows || !view->event) return 0;
    int n = 0;
    if (view->scroll == 0) {
        CensusHistoryRow *r = &rows[n++];
        memset(r, 0, sizeof *r);
        r->kind = CensusHistoryRow_Header;
        r->index = -1;
        r->color = 5;
        r->string_index = 68;
    }
    int idx = (view->next_to_write == 0 ? 199 : view->next_to_write - 1) -
              view->scroll;
    if (idx < 0) idx += 199; /* original quirk [V] */
    while (n < CENSUS_HISTORY_ROWS) {
        if (idx < 0 || idx >= CENSUS_HISTORY_ENTRIES) break;
        if (view->event[idx] == 0) {
            CensusHistoryRow *r = &rows[n++];
            memset(r, 0, sizeof *r);
            r->kind = CensusHistoryRow_End;
            r->index = -1;
            r->color = 5;
            r->string_index = 67;
            break;
        }
        CensusHistoryRow *r = &rows[n++];
        memset(r, 0, sizeof *r);
        r->kind = CensusHistoryRow_Event;
        r->index = idx;
        r->year = view->year ? view->year[idx] : 0;
        r->day = view->day ? view->day[idx] : 0;
        r->event = view->event[idx];
        r->species = view->species ? view->species[idx] : 0xff;
        r->color = census_history_event_color(r->event);
        r->string_index = r->event < 0x48 ? r->event : -1;
        if (idx == view->next_to_write) {
            /* Walk reached the oldest slot: end marker next [V]. */
            if (n < CENSUS_HISTORY_ROWS) {
                CensusHistoryRow *e = &rows[n++];
                memset(e, 0, sizeof *e);
                e->kind = CensusHistoryRow_End;
                e->index = -1;
                e->color = 5;
                e->string_index = 67;
            }
            break;
        }
        idx = idx == 0 ? 199 : idx - 1;
    }
    return n;
}

int draw_census_history_overlay(Framebuffer *fb, DrawContext *ctx,
                                const WindowDef *window, int origin_x,
                                int origin_y,
                                const CensusHistoryView *view,
                                const CensusHistoryStringHook *strings,
                                const CensusHistorySpeciesHook *species_names,
                                const PanelTileHook *tile_hook,
                                PanelStats *stats) {
    if (!fb || !ctx || !window || !view) return 0;
    RectI rect;
    if (!census_object_rect(window, 0x1c08, origin_x, origin_y, &rect))
        return 0;
    panel_fill_rect(fb, rect, 8);
    const ResolvedFont font = resolve_font(&ctx->fonts, 6); /* [V] */
    const int width = RectI_width(rect) - 4;
    CensusHistoryRow rows[CENSUS_HISTORY_ROWS];
    const int n = census_history_rows(view, rows);
    int line = 0;
    for (int i = 0; i < n && line < CENSUS_HISTORY_ROWS; ++i) {
        const CensusHistoryRow *r = &rows[i];
        const int y = rect.top + 12 + line * 10;
        if (r->kind != CensusHistoryRow_Event) {
            const char *text =
                strings && strings->fn
                    ? strings->fn(strings->ctx, r->string_index)
                    : NULL;
            if (text) {
                const int w = text_width(&font, sl_string_view(text));
                draw_text_clipped(fb, rect,
                                  rect.left + (width - w) / 2, y,
                                  sl_string_view(text), &font, r->color,
                                  sl_optional_u8_none());
            }
            line++;
            continue;
        }
        char buf[16];
        snprintf(buf, sizeof buf, "%d", (int)r->year);
        draw_text_clipped(fb, rect, rect.left + 5, y, sl_string_view(buf),
                          &font, r->color, sl_optional_u8_none());
        snprintf(buf, sizeof buf, "%u", (unsigned)r->day);
        draw_text_clipped(fb, rect, rect.left + 0x26, y,
                          sl_string_view(buf), &font, r->color,
                          sl_optional_u8_none());
        int species_w = 0;
        if (r->species == 0xfe && strings && strings->fn) {
            const char *prefix = strings->fn(strings->ctx, 57);
            if (prefix) {
                species_w = text_width(&font, sl_string_view(prefix));
                draw_text_clipped(fb, rect, rect.left + 0x44, y,
                                  sl_string_view(prefix), &font, r->color,
                                  sl_optional_u8_none());
            }
        } else if (r->species != 0xff && species_names &&
                   species_names->fn) {
            const char *name =
                species_names->fn(species_names->ctx, r->species);
            if (name) {
                species_w = text_width(&font, sl_string_view(name));
                draw_text_clipped(fb, rect, rect.left + 0x44, y,
                                  sl_string_view(name), &font, r->color,
                                  sl_optional_u8_none());
            }
        }
        const char *event_text =
            strings && strings->fn && r->string_index >= 0
                ? strings->fn(strings->ctx, r->string_index)
                : NULL;
        if (event_text) {
            const int ew = text_width(&font, sl_string_view(event_text));
            if (ew + species_w + 0x48 <= width) {
                draw_text_clipped(fb, rect,
                                  rect.left + species_w + 0x48, y,
                                  sl_string_view(event_text), &font,
                                  r->color, sl_optional_u8_none());
            } else if (line + 1 < CENSUS_HISTORY_ROWS) {
                line++;
                draw_text_clipped(fb, rect, rect.left + 0x48,
                                  rect.top + 12 + line * 10,
                                  sl_string_view(event_text), &font,
                                  r->color, sl_optional_u8_none());
            }
        }
        line++;
    }
    if (stats) stats->objects_overlaid++;
    /* Selected-line species tile at 0x1c0b [V]. */
    RectI tr;
    if (census_object_rect(window, 0x1c0b, origin_x, origin_y, &tr)) {
        int tile = 0x22c;
        if (view->selected_line >= 0 && view->selected_line < n &&
            rows[view->selected_line].kind == CensusHistoryRow_Event)
            tile = census_history_species_tile_id(
                rows[view->selected_line].species);
        panel_draw_tile(fb, tile_hook, tile, tr.left, tr.top, stats);
        if (stats) stats->objects_overlaid++;
    }
    return n;
}

/* ---- Food web ------------------------------------------------------- */
void CensusFoodWebRanking_init(CensusFoodWebRanking *self) {
    memset(self, 0, sizeof *self);
    for (int i = 0; i < CENSUS_FOODWEB_TOP; ++i) self->index[i] = -1;
}

void census_foodweb_rank(const uint32_t values[32],
                         const bool species_present[32],
                         CensusFoodWebRanking *out) {
    if (!out) return;
    CensusFoodWebRanking_init(out);
    if (!values) return;
    uint32_t work[32];
    for (int i = 0; i < 32; ++i) {
        const bool present = !species_present || species_present[i];
        work[i] = present ? values[i] : 0;
        if (present) {
            out->total += values[i];
            out->present++;
        }
    }
    for (int rank = 0; rank < CENSUS_FOODWEB_TOP; ++rank) {
        /* Session 13 correction [V draw window inline scan]:
         * best starts at 0 and the compare is strict, so a
         * zero/negative value never picks and the tail stays
         * index -1 (the session-10 form repeated index 0). */
        int best = -1;
        int32_t best_value = 0;
        for (int i = 0; i < 32; ++i) {
            if ((int32_t)work[i] > best_value) {
                best_value = (int32_t)work[i];
                best = i;
            }
        }
        if (best < 0) break;
        out->index[rank] = best;
        out->value[rank] = work[best];
        work[best] = 0;
        out->count++;
    }
}

void CensusFoodWebOtherRanking_init(CensusFoodWebOtherRanking *self) {
    memset(self, 0, sizeof *self);
    for (int i = 0; i < CENSUS_FOODWEB_TOP; ++i) {
        self->a_index[i] = -1;
        self->index[i] = -1;
    }
}

/* Producer 10:0x8318 [V]: see header.  The compare is signed
 * high word / unsigned low word = signed 32-bit. */
void census_foodweb_rank_other_show_one(
    const uint32_t plant_values[32], const uint32_t animal_values[32],
    uint32_t krill_raw, CensusFoodWebOtherRanking *out) {
    if (!out) return;
    uint32_t plant[32], animal[32];
    uint32_t total = 0;
    for (int i = 0; i < 32; ++i) {
        plant[i] = plant_values ? plant_values[i] : 0;
        animal[i] = animal_values ? animal_values[i] : 0;
        total += plant[i] + animal[i];
    }
    uint32_t krill = krill_raw >> 2;
    total += krill;
    out->total = total;
    out->count = 0;
    out->show_all = false;
    out->produced = true;
    for (int rank = 0; rank < CENSUS_FOODWEB_TOP; ++rank) {
        out->index[rank] = -1;
        /* kind/value deliberately not reset [V quirk]. */
        int32_t best = 0;
        for (int i = 0; i < 32; ++i) {
            if ((int32_t)plant[i] > best) {
                best = (int32_t)plant[i];
                out->index[rank] = i;
                out->kind[rank] = 1;
            }
            if ((int32_t)animal[i] > best) {
                best = (int32_t)animal[i];
                out->index[rank] = i;
                out->kind[rank] = 2;
            }
        }
        if ((int32_t)krill > best) {
            best = (int32_t)krill;
            out->index[rank] = 0x20;
            out->kind[rank] = 3;
        }
        if (out->index[rank] == -1) continue;
        if (out->kind[rank] == 1) plant[out->index[rank]] = 0;
        else if (out->kind[rank] == 2) animal[out->index[rank]] = 0;
        else krill = 0;
        out->value[rank] = (uint32_t)best;
        out->count++;
    }
}

/* Producer 10:0x881e [V]: see header.  Unsigned compares. */
void census_foodweb_rank_show_all(
    const bool zoo_present[32], const bool leaf_present[32],
    bool diet_all, bool diet_leaf, bool diet_meat,
    uint32_t (*plant_values)[32],
    uint32_t (*animal_values)[32],
    const uint32_t krill_raw[32], CensusFoodWebOtherRanking *out) {
    if (!out) return;
    CensusFoodWebOtherRanking_init(out);
    out->show_all = true;
    out->produced = true;
    const bool plant_gate = diet_leaf || diet_all;
    const bool animal_gate = diet_meat || diet_all;
    uint32_t total = 0;
    for (int a = 0; a < 32; ++a) {
        if (zoo_present && !zoo_present[a]) continue;
        for (int i = 0; i < 32; ++i) {
            if (plant_gate && plant_values &&
                (!leaf_present || leaf_present[i]))
                total += plant_values[i][a];
            if (animal_gate && animal_values &&
                (!zoo_present || zoo_present[i]))
                total += animal_values[i][a];
        }
        if (diet_all && krill_raw) total += krill_raw[a] >> 2;
    }
    out->total = total;
    for (int rank = 0; rank < CENSUS_FOODWEB_TOP; ++rank) {
        uint32_t best = 0;
        for (int a = 0; a < 32; ++a) {
            if (zoo_present && !zoo_present[a]) continue;
            for (int i = 0; i < 32; ++i) {
                for (int k = 0; k < 2; ++k) {
                    const int kind = k + 1; /* plant, then animal */
                    if (kind == 1 &&
                        (!plant_gate || !plant_values ||
                         (leaf_present && !leaf_present[i])))
                        continue;
                    if (kind == 2 &&
                        (!animal_gate || !animal_values ||
                         (zoo_present && !zoo_present[i])))
                        continue;
                    const uint32_t v = kind == 1
                                           ? plant_values[i][a]
                                           : animal_values[i][a];
                    if (v <= best) continue;
                    bool dup = false;
                    for (int r = 0; r < rank; ++r)
                        if (out->a_index[r] == a &&
                            out->index[r] == i &&
                            out->kind[r] == kind)
                            dup = true;
                    if (dup) continue;
                    best = v;
                    out->a_index[rank] = a;
                    out->index[rank] = i;
                    out->kind[rank] = kind;
                    out->value[rank] = v;
                }
            }
            if (!diet_all || !krill_raw) continue;
            const uint32_t v = krill_raw[a] >> 2;
            if (v <= best) continue;
            bool dup = false;
            for (int r = 0; r < rank; ++r)
                if (out->a_index[r] == a && out->index[r] == 0x21 &&
                    out->kind[r] == 3)
                    dup = true;
            if (dup) continue;
            best = v;
            out->a_index[rank] = a;
            out->index[rank] = 0x21;
            out->kind[rank] = 3;
            out->value[rank] = v;
        }
        if (out->a_index[rank] != -1) out->count++;
    }
}

int census_foodweb_bar_width(uint32_t value, uint32_t total, int full) {
    if (total == 0 || (int32_t)value > (int32_t)total) return 0;
    const int32_t w =
        (int32_t)(((int64_t)(int32_t)value * full) / (int32_t)total);
    if (w >= 0 && w < 2) return 2;
    return w;
}

int census_foodweb_other_tile_id(int kind, int index) {
    switch (kind) {
        case 1: return index * 4 + 0x302;
        case 2: return (index + 0x40) * 4;
        case 3: return 0x21b;
        default: return -1;
    }
}

int draw_census_foodweb_overlay(Framebuffer *fb, const WindowDef *window,
                                int origin_x, int origin_y,
                                const CensusFoodWebRanking *ranking,
                                int tile_id,
                                const PanelTileHook *tile_hook,
                                PanelStats *stats) {
    if (!fb || !window || !ranking) return 0;
    RectI rect;
    int drawn = 0;
    if (census_object_rect(window, 0x1a28, origin_x, origin_y, &rect)) {
        panel_fill_rect(fb, rect, 8);
        panel_outline_rect(fb, rect, 0, 1);
        /* [H] bar geometry; ranking data is [V]. */
        const int row_h = RectI_height(rect) / CENSUS_FOODWEB_TOP;
        for (int i = 0; i < CENSUS_FOODWEB_TOP; ++i) {
            if (ranking->index[i] < 0 || ranking->value[i] == 0) continue;
            const int w = census_proportion_width(
                ranking->value[i], ranking->total,
                RectI_width(rect) - 2);
            const int y = rect.top + 1 + i * row_h;
            panel_fill_rect(
                fb, RectI_make(rect.left + 1, y, rect.left + w,
                               y + row_h - 2),
                0xb);
            drawn++;
        }
        if (stats) stats->objects_overlaid++;
    }
    RectI tr;
    if (census_object_rect(window, 0x1a1f, origin_x, origin_y, &tr)) {
        panel_draw_tile(fb, tile_hook, tile_id, tr.left, tr.top, stats);
        if (stats) stats->objects_overlaid++;
    }
    return drawn;
}

/* One ranked bar area [V helpers 10:0x8112/0x85d0/0x8d90]:
 * outline colour 0 + fill 8 (_gr_FillOutlineRect with
 * ds:0x771a = 0, ds:0x7608 = 8), inset 1, then the value
 * fill colour 0xb anchored at the right (grow_left) or left
 * edge, exclusive of the far edge as _GBoxFill is called. */
static void foodweb_bar_area(Framebuffer *fb, RectI area, int width,
                             bool grow_left) {
    panel_fill_rect(fb, area, 8);
    panel_outline_rect(fb, area, 0, 1);
    if (width <= 0) return;
    const RectI inset =
        RectI_make(area.left + 1, area.top + 1, area.right - 1,
                   area.bottom - 1);
    RectI fill = inset;
    if (grow_left) fill.left = inset.right - width;
    else fill.right = inset.left + width - 1;
    if (fill.right >= fill.left && fill.bottom >= fill.top)
        panel_fill_rect(fb, fill, 0xb);
}

int draw_census_foodweb_overlay_ranked(
    Framebuffer *fb, const WindowDef *window, int origin_x,
    int origin_y, const CensusFoodWebRanking *ranking,
    const CensusFoodWebOtherRanking *other, int tile_id,
    const PanelTileHook *tile_hook, PanelStats *stats) {
    if (!fb || !window || !ranking || !other) return 0;
    int drawn = 0;
    if (!other->show_all) {
        /* Helper 10:0x8112: A tiles 0x1a0f.., bar left. */
        for (int i = 0; i < CENSUS_FOODWEB_TOP; ++i) {
            RectI r;
            if (!census_object_rect(window, 0x1a0f + i, origin_x,
                                    origin_y, &r))
                continue;
            const RectI area = RectI_make(r.left - 0x20, r.top,
                                          r.left, r.top + 0x12);
            if (i < ranking->count && ranking->index[i] >= 0) {
                panel_draw_tile(fb, tile_hook,
                                (ranking->index[i] + 0x40) * 4,
                                r.left, r.top, stats);
                foodweb_bar_area(
                    fb, area,
                    census_foodweb_bar_width(ranking->value[i],
                                             ranking->total, 0x1e),
                    true);
                drawn++;
            } else {
                panel_outline_rect(fb, r, 0, 1);
                foodweb_bar_area(fb, area, 0, true);
            }
            if (stats) stats->objects_overlaid++;
        }
        /* Helper 10:0x85d0: B tiles 0x1a17.., bar right. */
        if (other->produced) {
            for (int i = 0; i < CENSUS_FOODWEB_TOP; ++i) {
                RectI r;
                if (!census_object_rect(window, 0x1a17 + i, origin_x,
                                        origin_y, &r))
                    continue;
                const RectI area = RectI_make(r.right, r.top,
                                              r.right + 0x20,
                                              r.top + 0x12);
                if (i < other->count && other->index[i] >= 0) {
                    const int tile = census_foodweb_other_tile_id(
                        other->kind[i], other->index[i]);
                    if (tile >= 0)
                        panel_draw_tile(fb, tile_hook, tile, r.left,
                                        r.top, stats);
                    foodweb_bar_area(
                        fb, area,
                        census_foodweb_bar_width(other->value[i],
                                                 other->total, 0x1e),
                        false);
                    drawn++;
                } else {
                    panel_outline_rect(fb, r, 0, 1);
                    foodweb_bar_area(fb, area, 0, false);
                }
                if (stats) stats->objects_overlaid++;
            }
        }
    } else {
        /* Helper 10:0x8d90: A tiles 0x1a20.., 64px bar left,
         * B tiles 0x1a17..; all eight ranks visited. */
        for (int i = 0; i < CENSUS_FOODWEB_TOP; ++i) {
            RectI ra, rb;
            const bool have_a = census_object_rect(
                window, 0x1a20 + i, origin_x, origin_y, &ra);
            const bool have_b = census_object_rect(
                window, 0x1a17 + i, origin_x, origin_y, &rb);
            if (other->a_index[i] == -1) {
                if (have_a) {
                    panel_fill_rect(fb, ra, 8);
                    panel_outline_rect(fb, ra, 0, 1);
                    foodweb_bar_area(
                        fb,
                        RectI_make(ra.left - 0x40, ra.top, ra.left,
                                   ra.top + 0x12),
                        0, true);
                }
                if (have_b) {
                    panel_fill_rect(fb, rb, 8);
                    panel_outline_rect(fb, rb, 0, 1);
                }
                continue;
            }
            if (have_a) {
                panel_draw_tile(fb, tile_hook,
                                (other->a_index[i] + 0x40) * 4,
                                ra.left, ra.top, stats);
                foodweb_bar_area(
                    fb,
                    RectI_make(ra.left - 0x40, ra.top, ra.left,
                               ra.top + 0x12),
                    census_foodweb_bar_width(other->value[i],
                                             other->total, 0x3e),
                    true);
                drawn++;
            }
            if (have_b) {
                const int tile = census_foodweb_other_tile_id(
                    other->kind[i], other->index[i]);
                if (tile >= 0) {
                    panel_draw_tile(fb, tile_hook, tile, rb.left,
                                    rb.top, stats);
                    drawn++;
                }
            }
            if (stats) stats->objects_overlaid++;
        }
    }
    RectI tr;
    if (tile_id >= 0 &&
        census_object_rect(window, 0x1a1f, origin_x, origin_y, &tr)) {
        panel_draw_tile(fb, tile_hook, tile_id, tr.left, tr.top, stats);
        if (stats) stats->objects_overlaid++;
    }
    return drawn;
}

/* ---- Gene pool ------------------------------------------------------ */
int census_genepool_allele_object(int bar) {
    return bar >= 0 && bar < 6 ? 0x163c + bar : -1;
}

/* Session 40: see census_graph.h.  Jump tables at 10:0xa83a
 * (animal, 23 entries) and 10:0xa9a8 (plant, 9 entries) in
 * helper 10:0xa800; each case pushes one far string pointer
 * (table base + ptr*4) for _win_SetObjFormatStr. */
#define GS(t, p) {t, p, NULL}
#define GL(s) {0, 0, s}
static const CensusGeneString kGeneContAnimal[23] = {
    GS(1011, 12), GS(1011, 24), GS(1011, 25), GS(1011, 10),
    GS(1013, 1),  GS(1013, 2),  GS(1013, 3),  GS(1013, 4),
    GS(1013, 5),  GS(1013, 6),  GS(1013, 7),  GS(1013, 8),
    GS(1013, 9),  GS(1008, 20), GS(1013, 10), GS(1013, 11),
    GS(1013, 12), GS(1011, 20), GS(1008, 21), GS(1011, 40),
    GS(1011, 39), GS(1011, 49), GS(1011, 21),
};
static const CensusGeneString kGeneContPlant[9] = {
    GS(1013, 13), GS(1013, 14), GS(1013, 15), GS(1013, 1),
    GS(1013, 4),  GS(1013, 7),  GS(1008, 21), GS(1011, 12),
    GS(1008, 20),
};
bool census_genepool_continuous_string(bool animal, int sel,
                                       CensusGeneString *out) {
    if (!out) return false;
    if (animal) {
        if (sel < 1 || sel > 23) return false;
        *out = kGeneContAnimal[sel - 1];
    } else {
        if (sel < 1 || sel > 9) return false;
        *out = kGeneContPlant[sel - 1];
    }
    return true;
}

/* _DrawAlleleStrings 10:0xabe6 jump tables at 10:0xac72
 * (animal gDgeneSel 1..9) and 10:0xb1c0 (plant 1..6); each
 * case sets 0x162a then 0x162d..0x1632 (last via the shared
 * 10:0xb565 tail).  DGROUP literals: only "1"/"2"/"4"/"8"
 * are non-empty (see header). */
static const CensusGeneString kGeneAlleleAnimal[9][7] = {
    {GS(1018, 8), GS(1011, 26), GS(1011, 27), GS(1011, 28),
     GS(1011, 35), GL(""), GL("")},
    {GS(1011, 5), GS(1011, 6), GS(1011, 7), GS(1011, 8),
     GS(1011, 9), GL(""), GL("")},
    {GS(1009, 20), GS(1011, 2), GS(1015, 10), GS(1011, 37),
     GS(1011, 3), GS(1011, 4), GS(1011, 1)},
    {GS(1013, 16), GS(1011, 31), GS(1011, 32), GS(1011, 33),
     GL(""), GL(""), GL("")},
    {GS(1011, 22), GL("1"), GL("2"), GL("4"), GL("8"),
     GL(""), GL("")},
    {GS(1013, 20), GL(""), GL(""), GL(""), GL(""), GL(""),
     GL("")},
    {GS(1013, 21), GL(""), GL(""), GL(""), GL(""), GL(""),
     GL("")},
    {GS(1011, 44), GS(1003, 13), GS(1003, 42), GS(1003, 43),
     GS(1003, 14), GL(""), GL("")},
    {GS(1011, 45), GS(1011, 46), GS(1011, 47), GS(1011, 48),
     GL(""), GL(""), GL("")},
};
static const CensusGeneString kGeneAllelePlant[6][7] = {
    {GS(1018, 8), GS(1011, 28), GS(1011, 26), GS(1011, 27),
     GS(1015, 2), GL(""), GL("")},
    {GS(1015, 15), GS(1015, 3), GS(1015, 4), GS(1015, 5),
     GS(1015, 6), GL(""), GL("")},
    {GS(1015, 18), GS(1015, 7), GS(1015, 8), GS(1015, 9),
     GS(1015, 10), GL(""), GL("")},
    {GS(1013, 17), GS(1015, 11), GS(1015, 12), GS(1015, 13),
     GS(1015, 14), GL(""), GL("")},
    {GS(1015, 16), GS(1008, 37), GS(1008, 36), GL(""), GL(""),
     GL(""), GL("")},
    {GS(1015, 17), GS(1008, 37), GS(1008, 36), GL(""), GL(""),
     GL(""), GL("")},
};
#undef GS
#undef GL
bool census_genepool_allele_strings(bool animal, int sel,
                                    CensusGeneString out[7]) {
    if (!out) return false;
    if (animal) {
        if (sel < 1 || sel > 9) return false;
        memcpy(out, kGeneAlleleAnimal[sel - 1], sizeof out[0] * 7);
    } else {
        if (sel < 1 || sel > 6) return false;
        memcpy(out, kGeneAllelePlant[sel - 1], sizeof out[0] * 7);
    }
    return true;
}

/* ---- Gene Pool slice graphs (session 41) ---------------------------
 * Helper 10:0x9ab4 + marker tail 10:0xc0ac; see census_graph.h.
 * Original rects are right/bottom-exclusive (_win_GetObjRect /
 * _PaintRect); the port's RectI is inclusive, so each original
 * rect (l,t,r,b) is drawn as (l,t,r-1,b-1).  The object rect
 * itself follows the allele-bar precedent (outline on the
 * inclusive client rect). */
void CensusGenePoolSlices_init(CensusGenePoolSlices *self) {
    if (self) memset(self, 0, sizeof *self);
}

uint8_t census_genepool_slice_color(uint32_t bin, uint32_t total) {
    /* Local table at [bp-0x3c] in helper 10:0x9ab4. */
    static const uint8_t kColors[32] = {
        0, 7, 8, 8, 3, 3, 15, 15, 15, 15, 11, 11, 11, 11, 11, 11,
        9, 9, 9, 9, 9, 9, 1, 1, 1, 1, 13, 13, 5, 5, 4, 12};
    uint32_t idx = (uint32_t)(((uint64_t)bin << 5) / total);
    if (idx == 32) idx = 31; /* helper caps exactly 32 */
    return kColors[idx & 0x1f];
}

int census_genepool_bar_height(uint32_t bin, uint32_t total,
                               int height) {
    const uint32_t h =
        (uint32_t)(((uint64_t)bin * (uint32_t)height) / total);
    if (h == 0 && bin != 0) return 1;
    return (int)h;
}

int draw_census_genepool_slices(Framebuffer *fb,
                                const WindowDef *window,
                                int origin_x, int origin_y,
                                const CensusGenePoolSlices *slices,
                                PanelStats *stats) {
    if (!fb || !window || !slices) return 0;
    int rows = 0;
    for (int row = 0; row < 9; ++row) {
        RectI rect;
        if (!census_object_rect(window, 0x1633 + row, origin_x,
                                origin_y, &rect))
            continue;
        /* _win_ClearObjArea + _GRectOutline(rect, 1) in the
         * current fore colour (0 at every call site path). */
        panel_fill_rect(fb, rect, 8);
        panel_outline_rect(fb, rect, 0, 1);
        const int height = rect.bottom - rect.top;
        /* _QInsetRect(rect, 1, 1). */
        const RectI inset = RectI_make(rect.left + 1, rect.top + 1,
                                       rect.right - 1,
                                       rect.bottom - 1);
        if (!slices->color) {
            /* Monochrome: colour-7 outline per column (rect
             * left-1..left+4 exclusive, top = inset.bottom -
             * height - 1, bottom = inset.bottom + 1), then
             * colour-8 column fill (left..left+3 exclusive,
             * top = inset.bottom - height + 1). */
            for (int i = 0; i < 32; ++i) {
                const int x = inset.left + i * 4;
                panel_outline_rect(
                    fb,
                    RectI_make(x - 1, inset.bottom - height - 1,
                               x + 3, inset.bottom),
                    7, 1);
            }
            for (int i = 0; i < 32; ++i) {
                const int x = inset.left + i * 4;
                panel_fill_rect(
                    fb,
                    RectI_make(x, inset.bottom - height + 1, x + 2,
                               inset.bottom - 1),
                    8);
            }
        }
        if (slices->data_valid && slices->total != 0) {
            for (int i = 0; i < 32; ++i) {
                const uint32_t bin = slices->bins[row][i];
                const int x = inset.left + i * 4;
                if (slices->color) {
                    panel_fill_rect(
                        fb,
                        RectI_make(x, inset.top, x + 3,
                                   inset.bottom - 1),
                        census_genepool_slice_color(bin,
                                                    slices->total));
                } else {
                    const int h = census_genepool_bar_height(
                        bin, slices->total, height);
                    if (h > 0)
                        panel_fill_rect(
                            fb,
                            RectI_make(x, inset.bottom - h, x + 2,
                                       inset.bottom - 1),
                            0);
                }
            }
        }
        if (slices->marker_valid) {
            const int x = rect.left +
                          ((slices->marker_value[row] >> 1) & 0xfc) +
                          2;
            panel_draw_line(fb, x, rect.top, x, rect.bottom - 1,
                            0xd);
        }
        if (stats) stats->objects_overlaid++;
        ++rows;
    }
    return rows;
}

int draw_census_genepool_overlay(Framebuffer *fb, const WindowDef *window,
                                 int origin_x, int origin_y, int tile_id,
                                 const uint32_t allele_counts[6],
                                 uint32_t allele_total,
                                 const bool allele_present[6],
                                 const CensusGenePoolSlices *slices,
                                 const PanelTileHook *tile_hook,
                                 PanelStats *stats) {
    if (!fb || !window) return 0;
    RectI tr;
    if (census_object_rect(window, 0x160c, origin_x, origin_y, &tr)) {
        panel_draw_tile(fb, tile_hook, tile_id, tr.left, tr.top, stats);
        if (stats) stats->objects_overlaid++;
    }
    /* Session 41: slice rows before _DrawAlleleGraph, as in
     * _win_DrawCensusGenePoolWindow. */
    if (slices)
        draw_census_genepool_slices(fb, window, origin_x, origin_y,
                                    slices, stats);
    RectI rects[6];
    bool have[6];
    for (int i = 0; i < 6; ++i) {
        have[i] = census_object_rect(window, census_genepool_allele_object(i),
                                     origin_x, origin_y, &rects[i]);
        if (!have[i]) rects[i] = RectI_make(0, 0, -1, -1);
        /* Allele tiles 0x162d..0x1632 [V]: empty tile 5 in the
         * no-species path; present-allele art is tile-set data. */
        RectI ar;
        if (census_object_rect(window, 0x162d + i, origin_x, origin_y,
                               &ar)) {
            panel_draw_tile(fb, tile_hook,
                            allele_present && allele_present[i] ? 0x217 : 5,
                            ar.left, ar.top, stats);
            if (stats) stats->objects_overlaid++;
        }
    }
    if (!allele_counts) return 0;
    const int filled =
        draw_allele_bars(fb, rects, allele_counts, allele_total,
                         allele_present, stats);
    if (stats) stats->objects_overlaid += 6;
    return filled;
}

/* ---- Attractor ------------------------------------------------------ */
void CensusAttractorData_init(CensusAttractorData *self) {
    if (self) memset(self, 0, sizeof *self);
}

uint32_t census_attractor_axis_label(uint32_t max_value) {
    if (max_value == 0) return 0;
    if (max_value < 15) return max_value + 1;
    return (uint32_t)(((uint64_t)max_value * 11u) / 10u);
}

int census_attractor_point_color(int index) {
    static const int kColors[10] = {3, 7, 0, 2, 10,
                                    11, 9, 1, 13, 5};
    if (index < 0 || index > 45 || index % 5 != 0) return -1;
    return kColors[index / 5];
}

/* Original pixel form [V 10:0xc3e8 + 10:0xcd56]: scale =
 * extent*512/label (512 when label == 0), offset =
 * value*scale>>9, truncated to a 16-bit word in the original
 * array.  Ring values are u16 and label >= max (or max+1), so
 * offsets stay within the extent for real data. */
static int attractor_pixel(uint32_t value, uint32_t label,
                           int extent) {
    if (extent <= 0) return 0;
    const uint64_t scale =
        label ? ((uint64_t)(uint32_t)extent * 512u) / label : 512u;
    return (int)(((uint64_t)value * scale) >> 9);
}

int draw_census_attractor_overlay(Framebuffer *fb, const WindowDef *window,
                                  int origin_x, int origin_y,
                                  int tile_id_x, int tile_id_y,
                                  const CensusAttractorData *data,
                                  const PanelTileHook *tile_hook,
                                  PanelStats *stats) {
    if (!fb || !window) return 0;
    RectI tr;
    if (census_object_rect(window, 0x1709, origin_x, origin_y, &tr)) {
        panel_draw_tile(fb, tile_hook, tile_id_x, tr.left, tr.top, stats);
        if (stats) stats->objects_overlaid++;
    }
    if (census_object_rect(window, 0x170a, origin_x, origin_y, &tr)) {
        panel_draw_tile(fb, tile_hook, tile_id_y, tr.left, tr.top, stats);
        if (stats) stats->objects_overlaid++;
    }
    RectI rect;
    if (!census_object_rect(window, 0x1703, origin_x, origin_y, &rect))
        return 0;
    /* Grid verbatim [V], same form as the census graph. */
    panel_fill_rect(fb, rect, 8);
    panel_outline_rect(fb, rect, 0, 1);
    const int step_x = (RectI_width(rect) - 1) / 5;
    const int step_y = (RectI_height(rect) - 1) / 5;
    for (int i = 1; i <= 4; ++i) {
        panel_draw_line(fb, rect.left + 1, rect.top + i * step_y,
                        rect.right - 2, rect.top + i * step_y, 7);
        panel_draw_line(fb, rect.left + i * step_x, rect.top + 1,
                        rect.left + i * step_x, rect.bottom - 2, 7);
    }
    if (stats) stats->objects_overlaid++;
    /* Polyline helper 10:0xcd56 [V]: colour set at every fifth
     * point before its segment is drawn, first point unjoined. */
    static const CensusAttractorData kZero;
    if (!data) data = &kZero;
    const int extent_x = RectI_width(rect) - 2;
    const int extent_y = RectI_height(rect) - 2;
    int prev_x = 0, prev_y = 0, color = 3;
    for (int i = 0; i < CENSUS_ATTRACTOR_POINTS; ++i) {
        const int x = rect.left + 1 +
                      attractor_pixel(data->x[i], data->x_label,
                                      extent_x);
        const int y = rect.bottom - 1 -
                      attractor_pixel(data->y[i], data->y_label,
                                      extent_y);
        const int c = census_attractor_point_color(i);
        if (c >= 0) color = c;
        if (i > 0)
            panel_draw_line(fb, prev_x, prev_y, x, y, (uint8_t)color);
        prev_x = x;
        prev_y = y;
    }
    return CENSUS_ATTRACTOR_POINTS;
}

/* ---- Mortality / Population ----------------------------------------- */
void CensusSpeciesGridData_init(CensusSpeciesGridData *self) {
    memset(self, 0, sizeof *self);
    self->selected_species = -1;
}

int census_proportion_width(uint32_t value, uint32_t total, int width) {
    if (total == 0 || width <= 0) return 0;
    uint64_t w = ((uint64_t)value * (uint64_t)width) / total;
    if (w > (uint64_t)width) w = (uint64_t)width;
    return (int)w;
}

int census_species_bar_height(uint32_t value, uint32_t total,
                              bool mortality) {
    if (total == 0) return 0;
    uint64_t h = ((uint64_t)value * 33u) / total;
    if (h < 3 && (mortality ? h > 0 : value != 0)) h = 3;
    return h > 0x7fffffffu ? 0x7fffffff : (int)h;
}

int census_mortality_cause_length(uint32_t value, uint32_t group_total,
                                  int width) {
    if (group_total == 0 || width <= 0) return 3;
    uint64_t len = ((uint64_t)value * (uint64_t)width) / group_total;
    if (len == 0) len = 3;
    return len > 0x7fffffffu ? 0x7fffffff : (int)len;
}

static RectI rect_inset(RectI r, int d) {
    return RectI_make(r.left + d, r.top + d, r.right - d, r.bottom - d);
}

/* Vertical bar above a tile at (x, y), mirroring the helpers'
 * rect arithmetic step for step: outline (x-1,y-33)-(x+17,y),
 * grey inset fill, then the coloured fill inset by 1 with the
 * top pulled up one more pixel when height < 32. */
static void draw_species_bar(Framebuffer *fb, int x, int y, int height,
                             uint8_t color) {
    RectI r = RectI_make(x - 1, y - 33, x + 17, y);
    panel_outline_rect(fb, r, 0, 1);
    panel_fill_rect(fb, rect_inset(r, 1), 8);
    r.top = r.bottom - height;
    r = rect_inset(r, 1);
    if (height < 32) r.top--;
    panel_fill_rect(fb, r, color);
}

/* All Deaths cause chart (helper 10:0x61e4).  No background
 * fill: the group-5 cause/count labels are base window
 * objects in the port and must survive (the original clears
 * object 0x180c, draws the chart, then redraws group 5). */
static int draw_mortality_chart(Framebuffer *fb, const WindowDef *window,
                                int origin_x, int origin_y,
                                const CensusSpeciesGridData *data,
                                PanelStats *stats) {
    RectI front, back;
    if (!census_object_rect(window, 0x180a, origin_x, origin_y, &front) ||
        !census_object_rect(window, 0x180b, origin_x, origin_y, &back))
        return 0;
    const int width = front.right - front.left;
    const int depth_step = (int)((uint32_t)(back.right - front.right) >> 2);
    const int cause_step = (front.bottom - front.top) / 6;
    /* Axis edges: front/back left + bottom. */
    panel_draw_line(fb, front.left, front.top, front.left, front.bottom, 0);
    panel_draw_line(fb, back.left, back.top, back.left, back.bottom, 0);
    panel_draw_line(fb, front.left, front.bottom, front.right,
                    front.bottom, 0);
    panel_draw_line(fb, back.left, back.bottom, back.right, back.bottom, 0);
    /* Depth lines at each cause height. */
    for (int i = 0; i < 6; ++i)
        panel_draw_line(fb, front.left, front.top + i * cause_step,
                        back.left, back.top + i * cause_step, 0);
    /* Bottom depth lines + ticks at fifths of the front width. */
    const int fifth = width / 5;
    for (int i = 0; i < 6; ++i) {
        const int x = front.left + i * fifth;
        panel_draw_line(fb, x, front.bottom, back.left + i * fifth,
                        back.bottom, 0);
        panel_draw_line(fb, x, front.bottom, x, front.bottom + 3, 0);
    }
    /* Arrow past the back bottom-right corner. */
    const int arrow_x = width + back.left + 8;
    const int arrow_y = back.bottom - 4;
    panel_draw_line(fb, front.right, front.bottom, arrow_x, arrow_y, 0);
    panel_draw_line(fb, arrow_x - 6, arrow_y, arrow_x, arrow_y, 0);
    panel_draw_line(fb, arrow_x, arrow_y + 4, arrow_x, arrow_y, 0);
    static const uint8_t kGroupColor[5] = {0, 7, 7, 15, 1};
    int drawn = 0;
    for (int g = 0; g < 5; ++g) {
        uint32_t group_total = 0;
        for (int c = 0; c < 6; ++c) group_total += data->cause[g][c];
        int bottom = front.bottom + 4 * g - 15;
        for (int c = 0; c < 6; ++c) {
            const int len = census_mortality_cause_length(
                data->cause[g][c], group_total, width);
            const int left = front.left + (4 - g) * depth_step;
            RectI r = RectI_make(left, bottom - 14, left + len, bottom);
            panel_outline_rect(fb, r, 0, 1);
            panel_fill_rect(fb, rect_inset(r, 1), kGroupColor[g]);
            bottom -= cause_step;
            drawn++;
        }
    }
    if (stats) stats->objects_overlaid += 3;
    return drawn;
}

int draw_census_species_grid_overlay(Framebuffer *fb,
                                     const WindowDef *window,
                                     int origin_x, int origin_y,
                                     CensusWindowKind kind,
                                     const CensusSpeciesGridData *data,
                                     const PanelTileHook *tile_hook,
                                     PanelStats *stats) {
    if (!fb || !window || !data) return 0;
    const CensusWindowInfo *info = census_window_info(kind);
    if (!info || (kind != CensusWindow_Mortality &&
                  kind != CensusWindow_Population))
        return 0;
    if (kind == CensusWindow_Mortality && data->mortality_chart)
        return draw_mortality_chart(fb, window, origin_x, origin_y, data,
                                    stats);
    RectI rect;
    if (!census_object_rect(window, info->overlay_object, origin_x,
                            origin_y, &rect))
        return 0;
    const bool mortality = kind == CensusWindow_Mortality;
    panel_fill_rect(fb, rect, 8);
    const int row_pitch = ((rect.bottom - rect.top) >> 2) - 2;
    const int col_pitch = (rect.right - rect.left) / 9;
    int drawn = 0;
    for (int i = 0; i < 32; ++i) {
        const int col = i % 8, row = i / 8;
        const int x = mortality
                          ? rect.left + 21 + col * 29
                          : rect.left + (col + 1) * col_pitch - 8;
        const int y = rect.bottom + (row - 3) * row_pitch - 24;
        const int tile = data->present[i]
                             ? census_species_tile_id(data->animal_mode, i)
                             : census_empty_tile_id(data->animal_mode);
        panel_draw_tile(fb, tile_hook, tile, x, y, stats);
        const RectI tile_rect = RectI_make(x - 1, y - 1, x + 17, y + 17);
        if (mortality) {
            panel_outline_rect(fb, tile_rect, 0, 1);
            if (data->present[i] && i != data->selected_species) {
                const int h = census_species_bar_height(
                    data->value[i], data->total[i], true);
                if (h > 0) draw_species_bar(fb, x, y, h, 0xb);
            }
        } else if (!data->present[i]) {
            /* Empty tile painted over with grey [V]. */
            panel_fill_rect(fb, tile_rect, 8);
            if (i == data->selected_species) {
                panel_outline_rect(fb, tile_rect, 0xd, 1);
                panel_outline_rect(fb, rect_inset(tile_rect, 1), 0xd, 1);
            } else {
                panel_outline_rect(fb, tile_rect, 0, 1);
            }
        } else {
            draw_species_bar(
                fb, x, y,
                census_species_bar_height(data->value[i], data->total[i],
                                          false),
                4);
            if (i == data->selected_species) {
                panel_outline_rect(fb, tile_rect, 0xd, 1);
                panel_outline_rect(fb, rect_inset(tile_rect, 1), 0xd, 1);
            } else {
                panel_outline_rect(fb, tile_rect, 0, 1);
            }
        }
        drawn++;
    }
    if (stats) stats->objects_overlaid++;
    return drawn;
}

/* ---- Evaluation ----------------------------------------------------- */
void CensusEvaluationData_init(CensusEvaluationData *self) {
    memset(self, 0, sizeof *self);
}

int census_diversity_nonzero(const int16_t *table, int count) {
    if (!table || count <= 0) return 0;
    int n = 0;
    for (int i = 0; i < count; ++i)
        if (table[i] != 0) n++;
    return n;
}

int32_t census_evaluation_percent_change(uint32_t score,
                                         uint32_t last_score) {
    if (last_score == 0) return 0;
    const int64_t diff = (int64_t)score - (int64_t)last_score;
    return (int32_t)((diff * 300) / (int64_t)last_score);
}

uint32_t census_evaluation_score(int animal_diversity,
                                 int plant_diversity, uint32_t eco_score,
                                 uint32_t log_factor) {
    /* [H] Visible shape of _UpdateEvaluation 10:0xd9de: diversity
     * weight (4*animal+plant) times an eco-score product, shifted
     * down, then scaled by a DirtyLog64x(year) factor.  Exact
     * operand order/shifts were not recovered from the decompiled
     * shift soup; do not treat as 1:1. */
    const uint64_t weight = 4 * (uint64_t)animal_diversity +
                            (uint64_t)plant_diversity;
    uint64_t score = (weight * eco_score) >> 6;
    score = (score * (uint64_t)(log_factor + 1)) >> 6;
    return score > 0xffffffffu ? 0xffffffffu : (uint32_t)score;
}

int census_evaluation_rating_ptr(uint32_t score,
                                 int32_t percent_change) {
    /* Helper 10:0xf2c6 [V, session 54]: thresholds compare
     * the u32 score at ds:0x74f2; 80000 is 0x13880 (hi 1,
     * lo 0x3880), not 100000. */
    static const uint32_t kThresholds[6] = {500, 2000, 20000,
                                            80000, 200000,
                                            400000};
    int band = 0;
    while (band < 6 && score >= kThresholds[band]) ++band;
    const int base = percent_change >= 1    ? 15
                     : percent_change <= -3 ? 1
                                            : 8;
    return base + band;
}

int census_evaluation_arrow_pic(int32_t percent_change) {
    /* 10:0xef70 [V]: >= 1 loads picture 0x1cc2, <= -3 loads
     * 0x1cc1 (db_LoadObject(id, 2, 1)), -2..0 draws none. */
    if (percent_change >= 1) return 0x1cc2;
    if (percent_change <= -3) return 0x1cc1;
    return 0;
}

int draw_census_evaluation_overlay(Framebuffer *fb, DrawContext *ctx,
                                   const WindowDef *window, int origin_x,
                                   int origin_y,
                                   const CensusEvaluationData *data,
                                   PanelStats *stats) {
    if (!fb || !ctx || !window || !data) return 0;
    int drawn = 0;
    /* Object visibility states 0x1503..0x1512 [V] are kept in
     * data->object_visible, but session 39 removed the port's
     * magenta outline around every picture: it was invented
     * [H] rendering (helper 10:0xef70 not lifted) and on
     * screen it read as debug boxes over the Evaluation
     * artwork.  The pictures themselves are the type-6
     * bitmap objects draw_window paints; session 53 proved
     * from _UpdateEvaluation (10:0xdb9a..) that the original
     * sets visible == selectable == ds:0x748a+2*i per
     * picture, and shipped main now feeds that as a draw
     * visible-override, so absent groups are neither drawn
     * nor clickable. */
    for (int i = 0; i < 16; ++i) {
        RectI r;
        if (!census_object_rect(window, 0x1503 + i, origin_x, origin_y,
                                &r))
            continue;
        if (data->object_visible[i]) drawn++;
        if (stats) stats->objects_overlaid++;
    }
    /* Draw helper 10:0xef70 lifted (session 54): the text
     * block is object 0x1513's rect, font 2, fore colour 4.
     * Each of the first three lines prints its label at the
     * rect left, clears [left+label_width+4, right] x
     * [y, y+12] to colour 8, then prints the value there.
     * Lines are 12px apart.  The fourth line is the hint in
     * colour 13, or a colour-8 clear of [value_x, right] x
     * [y, y+10] when there is no life (hint NULL).  The
     * background fill of the whole rect to colour 8 stands
     * in for the group-object background the original draws
     * under the helper (its clears are colour 8); the score
     * format literal at ds:0x2b52 is unrecovered, plain
     * decimal is used. */
    RectI rect;
    if (!census_object_rect(window, 0x1513, origin_x, origin_y,
                            &rect))
        return drawn;
    panel_fill_rect(fb, rect, 8);
    const ResolvedFont font = resolve_font(&ctx->fonts, 2);
    char buf[64];
    snprintf(buf, sizeof buf, "%lu", (unsigned long)data->score);
    const char *labels[3] = {
        data->score_label ? data->score_label : "Score:",
        data->rating_label ? data->rating_label : "Rating:",
        data->status_label ? data->status_label : "Status:"};
    const char *values[3] = {buf, data->rating_title,
                             data->status_text};
    int value_x = rect.left;
    for (int line = 0; line < 3; ++line) {
        const int y = rect.top + line * 12;
        draw_text_clipped(fb, rect, rect.left, y,
                          sl_string_view(labels[line]), &font, 4,
                          sl_optional_u8_none());
        value_x = rect.left +
                  text_width(&font, sl_string_view(labels[line])) +
                  4;
        if (value_x < rect.right)
            panel_fill_rect(
                fb, RectI_make(value_x, y, rect.right, y + 12), 8);
        if (values[line])
            draw_text_clipped(fb, rect, value_x, y,
                              sl_string_view(values[line]), &font,
                              4, sl_optional_u8_none());
    }
    /* Trend arrow right-aligned on the score line [V]:
     * x = rect.right - picture width, y = rect.top. */
    const int arrow = census_evaluation_arrow_pic(
        data->percent_change);
    if (arrow != 0) {
        const Picture *pic = DrawContext_picture(ctx, arrow);
        if (pic && !Picture_empty(pic))
            blit_picture(fb, pic, rect.right - pic->width,
                         rect.top, sl_optional_recti_some(rect),
                         sl_optional_u8_some(13));
    }
    const int hint_y = rect.top + 36;
    if (data->hint) {
        draw_text_clipped(fb, rect, rect.left, hint_y,
                          sl_string_view(data->hint), &font, 13,
                          sl_optional_u8_none());
    } else if (value_x < rect.right) {
        panel_fill_rect(
            fb,
            RectI_make(value_x, hint_y, rect.right, hint_y + 10),
            8);
    }
    if (stats) stats->objects_overlaid++;
    drawn++;
    return drawn;
}

/* ---- Diet-button select tail (session 15) ------------------------- */
int census_foodweb_diet_selected_objects(const SimState *sim,
                                         int objects[3]) {
    if (!sim) return 0;
    int n = 0;
    /* Helper 10:0x8fca [V]: independent tests, this order. */
    if (sim->gWebDietAllDown != 0) {
        if (objects) objects[n] = 0x1a0a;
        n++;
    }
    if (sim->gWebDietLeafDown != 0) {
        if (objects) objects[n] = 0x1a0b;
        n++;
    }
    if (sim->gWebDietMeatDown != 0) {
        if (objects) objects[n] = 0x1a0c;
        n++;
    }
    return n;
}

int census_foodweb_apply_diet_selected(DrawContext *ctx,
                                       const SimState *sim) {
    if (!ctx || !sim) return 0;
    DrawOptions_set_selected_override(&ctx->options, 0x1a0a,
                                      sim->gWebDietAllDown != 0);
    DrawOptions_set_selected_override(&ctx->options, 0x1a0b,
                                      sim->gWebDietLeafDown != 0);
    DrawOptions_set_selected_override(&ctx->options, 0x1a0c,
                                      sim->gWebDietMeatDown != 0);
    return census_foodweb_diet_selected_objects(sim, NULL);
}

/* ---- Composite dispatch --------------------------------------------- */
void CensusOverlayData_init(CensusOverlayData *self) {
    memset(self, 0, sizeof *self);
    for (int s = 0; s < CENSUS_GRAPH_SLOTS; ++s)
        CensusGraphSeries_init(&self->graph_slots[s]);
    CensusHistoryView_init(&self->history);
    CensusHistoryStringHook_init(&self->history_strings);
    CensusHistorySpeciesHook_init(&self->history_species);
    CensusFoodWebRanking_init(&self->foodweb);
    CensusFoodWebOtherRanking_init(&self->foodweb_other);
    CensusSpeciesGridData_init(&self->species_grid);
    CensusSpeciesGridData_init(&self->mortality_grid);
    CensusEvaluationData_init(&self->evaluation);
    self->foodweb_tile_id = 6;
    self->genepool_tile_id = 6;
    self->attractor_tile_x = 6;
    self->attractor_tile_y = 5;
}

int draw_census_overlay_window(Framebuffer *fb, DrawContext *ctx,
                               const WindowDef *window, int origin_x,
                               int origin_y, CensusWindowKind kind,
                               CensusOverlayData *data,
                               DrawStats *draw_stats, PanelStats *stats,
                               HitRectVec *hits) {
    if (!fb || !ctx || !window || !data) return 0;
    if (kind == CensusWindow_Diversity) {
        draw_census_diversity_window(
            fb, ctx, window, origin_x, origin_y, data->diversity_counts,
            data->diversity_count_count, data->diversity_animal_mode,
            draw_stats, stats, hits);
        return stats ? stats->pop_cells : 0;
    }
    if (kind == CensusWindow_FoodWeb && data->foodweb_diet_valid) {
        /* Diet-button select tail 10:0x8fca presentation:
         * selected overrides must be set before the base
         * window draw reads them. */
        SimState diet;
        SimState_init(&diet);
        diet.gWebDietAllDown = data->foodweb_diet_all_down ? 1 : 0;
        diet.gWebDietLeafDown = data->foodweb_diet_leaf_down ? 1 : 0;
        diet.gWebDietMeatDown = data->foodweb_diet_meat_down ? 1 : 0;
        census_foodweb_apply_diet_selected(ctx, &diet);
    }
    draw_window(fb, ctx, window, origin_x, origin_y, draw_stats, hits);
    switch (kind) {
        case CensusWindow_Graph:
            return draw_census_graph_overlay(
                fb, ctx, window, origin_x, origin_y, data->graph_slots,
                data->eco_label_values, data->tile_hook, stats);
        case CensusWindow_History:
            return draw_census_history_overlay(
                fb, ctx, window, origin_x, origin_y, &data->history,
                &data->history_strings, &data->history_species,
                data->tile_hook, stats);
        case CensusWindow_FoodWeb:
            if (data->foodweb_other_valid)
                return draw_census_foodweb_overlay_ranked(
                    fb, window, origin_x, origin_y, &data->foodweb,
                    &data->foodweb_other, data->foodweb_tile_id,
                    data->tile_hook, stats);
            return draw_census_foodweb_overlay(
                fb, window, origin_x, origin_y, &data->foodweb,
                data->foodweb_tile_id, data->tile_hook, stats);
        case CensusWindow_GenePool:
            return draw_census_genepool_overlay(
                fb, window, origin_x, origin_y, data->genepool_tile_id,
                data->allele_counts, data->allele_total,
                data->allele_present,
                data->genepool_slices_valid ? &data->genepool_slices
                                            : NULL,
                data->tile_hook, stats);
        case CensusWindow_Attractor:
            return draw_census_attractor_overlay(
                fb, window, origin_x, origin_y, data->attractor_tile_x,
                data->attractor_tile_y, &data->attractor,
                data->tile_hook, stats);
        case CensusWindow_Mortality: {
            const int drawn = draw_census_species_grid_overlay(
                fb, window, origin_x, origin_y, kind, &data->mortality_grid,
                data->tile_hook, stats);
            if (data->mortality_grid.mortality_chart) {
                /* Session 44 (session 43 remainder): the
                 * original redraws group 5 after the All
                 * Deaths chart (_UpdateCensusMortality ->
                 * _win_DrawGroupObjects); long back-group
                 * bars otherwise paint over the group-5
                 * labels (e.g. 0x1813 "Years" inside the
                 * back axis rect) in base-then-overlay
                 * order. */
                for (size_t i = 0; i < window->objects.size; ++i) {
                    const ObjectDef *obj = &window->objects.data[i];
                    if (obj->group != 5) continue;
                    const int id = (window->index << 8) | obj->index;
                    const int vis =
                        DrawOptions_visible_override(&ctx->options, id);
                    if (vis == 0 ||
                        (vis < 0 && !(obj->flags24 & kFlagVisible)))
                        continue;
                    RectI rect;
                    if (census_object_rect(window, id, origin_x,
                                           origin_y, &rect))
                        draw_object(fb, ctx, window, obj, rect,
                                    draw_stats);
                }
            }
            return drawn;
        }
        case CensusWindow_Population:
            return draw_census_species_grid_overlay(
                fb, window, origin_x, origin_y, kind, &data->species_grid,
                data->tile_hook, stats);
        case CensusWindow_Evaluation:
            return draw_census_evaluation_overlay(fb, ctx, window, origin_x,
                                                  origin_y,
                                                  &data->evaluation, stats);
        default:
            return 0;
    }
}

void census_foodweb_apply_ranking(CensusProcState *state,
                                  CensusOverlayData *overlay,
                                  const CensusFoodWebRanking *ranking,
                                  const CensusFoodWebOtherRanking *other) {
    if (state && ranking)
        for (int i = 0; i < CENSUS_FOODWEB_TOP; ++i)
            state->foodweb_rank_index[i] = ranking->index[i];
    if (state && other && other->produced) {
        for (int i = 0; i < CENSUS_FOODWEB_TOP; ++i) {
            if (other->show_all)
                state->foodweb_rank_index[i] = other->a_index[i];
            state->foodweb_other_index[i] = other->index[i];
            state->foodweb_other_kind[i] = other->kind[i];
        }
    }
    if (overlay && ranking) overlay->foodweb = *ranking;
    if (overlay && other && other->produced) {
        overlay->foodweb_other = *other;
        overlay->foodweb_other_valid = true;
        if (other->show_all) {
            /* Values array is shared in the original; the A
             * ranking mirrors the show-all ranks for callers
             * that only read overlay.foodweb. */
            for (int i = 0; i < CENSUS_FOODWEB_TOP; ++i) {
                overlay->foodweb.index[i] = other->a_index[i];
                overlay->foodweb.value[i] = other->value[i];
            }
            overlay->foodweb.total = other->total;
            overlay->foodweb.count = other->count;
        }
    }
}

/* ---- Background census panels (session 13) ------------------------- */
int census_draw_order(const CensusWindowDrawItem *items, int count,
                      int *order_out, int order_cap) {
    if (!items || count <= 0 || !order_out || order_cap <= 0) return 0;
    int n = 0;
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < count && n < order_cap; ++i)
            if ((pass == 1) == items[i].foreground)
                order_out[n++] = i;
    return n;
}

int draw_census_windows(Framebuffer *fb, DrawContext *ctx,
                        const CensusWindowDrawItem *items, int count,
                        CensusOverlayData *data,
                        DrawStats *draw_stats, PanelStats *stats,
                        HitRectVec *hits) {
    if (!fb || !ctx || !items || count <= 0) return 0;
    int drawn = 0;
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < count; ++i) {
            if ((pass == 1) != items[i].foreground) continue;
            if (!items[i].window) continue;
            CensusOverlayData *item_data =
                items[i].data ? items[i].data : data;
            if (!item_data) continue;
            draw_census_overlay_window(
                fb, ctx, items[i].window, items[i].origin_x,
                items[i].origin_y, items[i].kind, item_data,
                draw_stats, stats, hits);
            drawn++;
        }
    }
    return drawn;
}

/* ---- Live slot filling (session 11) ------------------------------- */
void CensusLiveInput_init(CensusLiveInput *self) {
    memset(self, 0, sizeof *self);
}

static uint16_t live_le16(const uint8_t *p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}
static uint32_t live_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint32_t census_biomass_normalise_all(uint32_t animal_total,
                                      uint32_t plant_total,
                                      bool animal_down) {
    const uint32_t total = (animal_total >> 4) + plant_total;
    if (total == 0) return 0;
    return animal_down ? (animal_total << 4) / total
                       : (plant_total << 8) / total;
}
uint32_t census_biomass_normalise_single(uint32_t selected,
                                         uint32_t kind_total) {
    if (kind_total == 0) return 0;
    return (selected << 8) / kind_total;
}

/* One species' biomass point (helper 10:0x3a1c inner step):
 * ring slot counter+offset+1, -50 when >= 50 [V]; absent proto
 * or absent census buffer contributes 0 (original checks the
 * far pointer; a null resolver is the documented deviation). */
static uint32_t live_biomass_point(CensusLiveInput *input, uint8_t *proto,
                                   bool daily, int offset) {
    if (!proto || !input->census_buffer.fn) return 0;
    uint8_t *buf = input->census_buffer.fn(
        input->census_buffer.ctx, proto, daily ? 0x184 : 0x180);
    if (!buf) return 0;
    int slot = proto[daily ? 0x3e1 : 0x3e0] + offset + 1;
    if (slot >= CENSUS_GRAPH_POINTS) slot -= CENSUS_GRAPH_POINTS;
    if (slot < 0 || slot >= CENSUS_GRAPH_POINTS) return 0;
    return live_le32(buf + slot * 4);
}

static void live_fill_biomass(CensusLiveInput *input,
                              CensusGraphSeries *slot, bool daily) {
    slot->label_mode = 2;
    for (int i = 0; i < CENSUS_GRAPH_POINTS; ++i) {
        if (slot->all_down) {
            uint32_t animal = 0, plant = 0;
            for (int s = 0; s < 32; ++s) {
                animal += live_biomass_point(input, input->zoo[s],
                                             daily, i);
                plant += live_biomass_point(input, input->leaf[s],
                                            daily, i);
            }
            slot->values[i] = census_biomass_normalise_all(
                animal, plant, slot->animal_down);
        } else {
            uint8_t **protos =
                slot->animal_down ? input->zoo : input->leaf;
            uint32_t total = 0, selected = 0;
            for (int s = 0; s < 32; ++s) {
                const uint32_t v =
                    live_biomass_point(input, protos[s], daily, i);
                total += v;
                if (s == slot->selected_species) selected = v;
            }
            slot->values[i] =
                census_biomass_normalise_single(selected, total);
        }
    }
}

/* Accumulate one proto's stat series (stat reader 10:0x059c). */
static void live_accumulate_proto(CensusLiveInput *input, uint8_t *proto,
                                  bool daily, CensusGraphSource source,
                                  uint32_t values[CENSUS_GRAPH_POINTS],
                                  uint16_t counts[CENSUS_GRAPH_POINTS]) {
    if (!proto) return;
    uint16_t population[CENSUS_GRAPH_POINTS];
    const int pop_off = daily ? 0x2b4 : 0x188;
    for (int i = 0; i < CENSUS_GRAPH_POINTS; ++i)
        population[i] = live_le16(proto + pop_off + i * 2);
    const uint8_t counter = proto[daily ? 0x3e1 : 0x3e0];
    if (source.kind == CensusGraphSource_InlineU16) {
        uint16_t data[CENSUS_GRAPH_POINTS];
        for (int i = 0; i < CENSUS_GRAPH_POINTS; ++i)
            data[i] = live_le16(proto + source.proto_offset + i * 2);
        census_graph_accumulate_species(values, counts, counter, source,
                                        data, population);
    } else if (source.kind == CensusGraphSource_FarBytes) {
        if (!input->census_buffer.fn) return;
        const uint8_t *buf = input->census_buffer.fn(
            input->census_buffer.ctx, proto,
            (size_t)source.proto_offset);
        if (!buf) return;
        census_graph_accumulate_species(values, counts, counter, source,
                                        buf, population);
    }
}

bool census_graph_fill_live_slot(CensusLiveInput *input, int slot_index,
                                 CensusGraphSeries *slot) {
    if (!input || !input->state || !slot || slot_index < 0 ||
        slot_index >= CENSUS_GRAPH_SLOTS)
        return false;
    SimState *st = input->state;
    const int16_t sels[CENSUS_GRAPH_SLOTS] = {
        st->gRedGraphSel, st->gBlueGraphSel, st->gGreenGraphSel,
        st->gYellowGraphSel};
    const int16_t alls[CENSUS_GRAPH_SLOTS] = {
        st->gGraphAllDownRed, st->gGraphAllDownBlue,
        st->gGraphAllDownGreen, st->gGraphAllDownYellow};
    const int16_t animals[CENSUS_GRAPH_SLOTS] = {
        st->gGraphAnimalDownRed, st->gGraphAnimalDownBlue,
        st->gGraphAnimalDownGreen, st->gGraphAnimalDownYellow};
    int16_t *selected_ptrs[CENSUS_GRAPH_SLOTS] = {
        &st->gGraphMySelectedSpeciesRed,
        &st->gGraphMySelectedSpeciesBlue,
        &st->gGraphMySelectedSpeciesGreen,
        &st->gGraphMySelectedSpeciesYellow};
    const bool daily = st->gGraphScalesDayDown != 0;
    CensusGraphSeries_init(slot);
    slot->sel = (uint8_t)sels[slot_index];
    slot->all_down = alls[slot_index] != 0;
    slot->animal_down = animals[slot_index] != 0;
    slot->selected_species = *selected_ptrs[slot_index];
    /* Selected-proto fixup [V _UpdateCensusGraph]: not all-down
     * and the selected proto is absent -> selected = -1. */
    if (!slot->all_down) {
        uint8_t **protos = slot->animal_down ? input->zoo : input->leaf;
        if (slot->selected_species < 0 || slot->selected_species >= 32 ||
            !protos[slot->selected_species]) {
            slot->selected_species = -1;
            *selected_ptrs[slot_index] = -1;
        }
    }
    const CensusGraphSource source =
        census_graph_stat_source(slot->sel, daily);
    slot->label_mode = source.label_mode;
    if (source.kind == CensusGraphSource_EcoScore) {
        DailyWorldIO io;
        DailyWorldIO_init(&io);
        io.state = st;
        for (int i = 0; i < 32; ++i) {
            io.zoo[i] = input->zoo[i];
            io.leaf[i] = input->leaf[i];
        }
        io.census_buffer = input->census_buffer;
        for (int i = 0; i < CENSUS_GRAPH_POINTS; ++i)
            slot->values[i] = (uint32_t)(daily
                                             ? get_eco_score_day(&io, (int16_t)i)
                                             : get_eco_score_year(&io, (int16_t)i));
        return true;
    }
    if (source.kind == CensusGraphSource_Biomass) {
        live_fill_biomass(input, slot, daily);
        return true;
    }
    if (source.kind == CensusGraphSource_None) return true;
    uint16_t counts[CENSUS_GRAPH_POINTS];
    memset(counts, 0, sizeof counts);
    uint8_t **protos = slot->animal_down ? input->zoo : input->leaf;
    if (slot->all_down) {
        for (int s = 0; s < 32; ++s) {
            uint8_t *proto = protos[s];
            /* Skip proto+4 == proto+8 (pop == seed count) [V]. */
            if (!proto || live_le32(proto + 4) == live_le32(proto + 8))
                continue;
            live_accumulate_proto(input, proto, daily, source,
                                  slot->values, counts);
        }
        census_graph_average_series(slot->values, counts,
                                    slot->label_mode);
    } else if (slot->selected_species >= 0) {
        live_accumulate_proto(input, protos[slot->selected_species],
                              daily, source, slot->values, counts);
    }
    return true;
}

int census_graph_fill_live_slots(CensusLiveInput *input,
                                 CensusGraphSeries slots[CENSUS_GRAPH_SLOTS]) {
    if (!input || !slots) return 0;
    int visible = 0;
    for (int s = 0; s < CENSUS_GRAPH_SLOTS; ++s) {
        if (census_graph_fill_live_slot(input, s, &slots[s]) &&
            census_graph_slot_visible(&slots[s]))
            ++visible;
    }
    return visible;
}

bool census_live_history_view(const CensusLiveInput *input, int scroll,
                              int selected_line, CensusHistoryView *out) {
    if (!input || !input->bio || !out) return false;
    CensusHistoryView_init(out);
    out->year = input->bio->gHistYear;
    out->day = input->bio->gHistDay;
    out->event = input->bio->gHistEvent;
    out->species = input->bio->gHistSpecies;
    out->next_to_write = input->bio->gHistEventNextToWrite;
    out->scroll = scroll;
    out->selected_line = selected_line;
    return true;
}

bool census_live_foodweb(const CensusLiveInput *input, int species,
                         bool animal, CensusFoodWebRanking *out,
                         int *tile_id) {
    if (!input || !out || species < 0 || species >= 32) return false;
    uint8_t *proto = animal ? input->zoo[species] : input->leaf[species];
    if (!proto) return false;
    uint32_t values[32];
    bool present[32];
    for (int i = 0; i < 32; ++i) {
        values[i] = live_le32(proto + 0xc6 + i * 4);
        present[i] = input->zoo[i] != NULL;
    }
    census_foodweb_rank(values, present, out);
    if (tile_id) *tile_id = census_species_tile_id(animal, species);
    return true;
}

/* _gKrillPredStats[a] as the u32 at 14:0xb364 + 4a. */
static uint32_t live_krill_raw(const CensusLiveInput *input, int a) {
    const SimState *st = input->state;
    return (uint32_t)(uint16_t)st->gKrillPredStats[2 * a] |
           ((uint32_t)(uint16_t)st->gKrillPredStats[2 * a + 1] << 16);
}

bool census_live_foodweb_other(const CensusLiveInput *input,
                               CensusFoodWebOtherRanking *out) {
    if (!input || !input->state || !out) return false;
    SimState *st = input->state;
    if (st->gWebSpecies == -1 || st->gWebShowOneDown == 0) {
        /* Producer 10:0x881e.  Candidate matrices on the heap
         * of the stack frame would be 8 KB; static thread-local
         * storage is avoided -- plain static is not reentrant,
         * so allocate via a scratch struct on the stack is
         * what the original does too (its frame is small
         * because it re-reads protos).  We re-read through
         * small row buffers instead: build the matrices in
         * one 8 KB stack block, acceptable here. */
        uint32_t plant_values[32][32];
        uint32_t animal_values[32][32];
        uint32_t krill[32];
        bool zoo_present[32], leaf_present[32];
        for (int i = 0; i < 32; ++i) {
            zoo_present[i] = input->zoo[i] != NULL;
            leaf_present[i] = input->leaf[i] != NULL;
            krill[i] = live_krill_raw(input, i);
            for (int a = 0; a < 32; ++a) {
                plant_values[i][a] =
                    input->leaf[i]
                        ? live_le32(input->leaf[i] + 0xc6 + a * 4)
                        : 0;
                animal_values[i][a] =
                    input->zoo[i]
                        ? live_le32(input->zoo[i] + 0xc6 + a * 4)
                        : 0;
            }
        }
        census_foodweb_rank_show_all(
            zoo_present, leaf_present, st->gWebDietAllDown != 0,
            st->gWebDietLeafDown != 0, st->gWebDietMeatDown != 0,
            plant_values, animal_values, krill, out);
        return true;
    }
    if (st->gWebAnimalsDown == 0) {
        /* Show-one plant: no B producer [V]; leave arrays. */
        out->show_all = false;
        out->produced = false;
        return true;
    }
    /* Producer 10:0x8318.  gWebSpecies outside 0..31 would
     * read past the proto row in the original; guard. */
    const int species = st->gWebSpecies;
    if (species < 0 || species >= 32) return false;
    uint32_t plant_values[32], animal_values[32];
    for (int i = 0; i < 32; ++i) {
        plant_values[i] =
            input->leaf[i]
                ? live_le32(input->leaf[i] + 0xc6 + species * 4)
                : 0;
        animal_values[i] =
            input->zoo[i]
                ? live_le32(input->zoo[i] + 0xc6 + species * 4)
                : 0;
    }
    census_foodweb_rank_other_show_one(plant_values, animal_values,
                                       live_krill_raw(input, species),
                                       out);
    return true;
}

bool census_live_population_grid(const CensusLiveInput *input, bool animal,
                                 int selected_species,
                                 CensusSpeciesGridData *out) {
    if (!input || !out) return false;
    CensusSpeciesGridData_init(out);
    out->animal_mode = animal;
    out->selected_species = selected_species;
    uint32_t total = 0;
    for (int i = 0; i < 32; ++i) {
        uint8_t *proto = animal ? input->zoo[i] : input->leaf[i];
        if (!proto) continue;
        out->present[i] = true;
        /* (proto+4)-(proto+8) for both kinds [V 10:0x6ba4]. */
        const uint32_t pop = live_le32(proto + 4) - live_le32(proto + 8);
        out->value[i] = pop;
        total += pop;
    }
    for (int i = 0; i < 32; ++i) out->total[i] = total;
    return true;
}

uint32_t census_live_population_label(const CensusLiveInput *input,
                                      bool animal, int selected_species) {
    if (!input) return 0;
    uint32_t total = 0;
    for (int i = 0; i < 32; ++i) {
        uint8_t *proto = animal ? input->zoo[i] : input->leaf[i];
        if (proto) total += live_le32(proto + 4) - live_le32(proto + 8);
    }
    if (selected_species < 0 || selected_species >= 32) return total;
    uint8_t *proto =
        animal ? input->zoo[selected_species] : input->leaf[selected_species];
    if (!proto) return total;
    return live_le32(proto + 4) - live_le32(proto + 8);
}

bool census_live_mortality(const CensusLiveInput *input,
                           CensusSpeciesGridData *out) {
    if (!input || !out) return false;
    CensusSpeciesGridData_init(out);
    out->animal_mode = true;
    const SimState *st = input->state;
    const bool all_down = !st || st->gMortAllDown != 0;
    const bool animal_down = !st || st->gMortAnimalDown != 0;
    out->mortality_chart = !st || st->gMortAllDeathsUp == 0;
    for (int i = 0; i < 32; ++i) out->present[i] = input->zoo[i] != NULL;
    /* Shown species set (recompute 10:0x535a). */
    const uint8_t *shown[32] = {0};
    if (all_down) {
        for (int i = 0; i < 32; ++i)
            shown[i] = animal_down ? input->zoo[i] : input->leaf[i];
    } else {
        const int sel = st ? st->gMortSelectedSpecies : -1;
        const uint8_t *proto =
            sel >= 0 && sel < 32
                ? (animal_down ? input->zoo[sel] : input->leaf[sel])
                : NULL;
        if (!proto) {
            if (input->state) input->state->gMortSelectedSpecies = -1;
            return true;
        }
        shown[sel] = proto;
        if (animal_down) out->selected_species = sel;
    }
    for (int i = 0; i < 32; ++i) {
        const uint8_t *proto = shown[i];
        if (!proto) continue;
        for (int k = 0; k < 32; ++k)
            out->value[k] += live_le32(proto + 0xc6 + (size_t)k * 4);
        const uint16_t word = live_le16(proto + 0x146);
        int row = word < 4 ? word + 1 : 0;
        for (int g = 0; g < 5; ++g) {
            for (int c = 0; c < 6; ++c)
                out->cause[g][c] +=
                    live_le32(proto + 0x4e + ((size_t)row * 6 + (size_t)c) * 4);
            row = row < 4 ? row + 1 : 0;
        }
    }
    uint32_t total = 0;
    for (int i = 0; i < 32; ++i)
        if (out->present[i]) total += out->value[i];
    for (int i = 0; i < 32; ++i) out->total[i] = total;
    return true;
}

bool census_live_attractor(const CensusLiveInput *input, bool x_plant,
                           int x_species, int y_species,
                           CensusAttractorData *out, int *tile_x,
                           int *tile_y) {
    if (!input || !out) return false;
    CensusAttractorData_init(out);
    uint8_t *x_proto =
        x_species >= 0 && x_species < 32
            ? (x_plant ? input->leaf[x_species]
                       : input->zoo[x_species])
            : NULL;
    uint8_t *y_proto = y_species >= 0 && y_species < 32
                           ? input->zoo[y_species]
                           : NULL;
    if (tile_x) {
        if (x_proto) {
            const bool animal = live_le16(x_proto + 0x28) != 0 ||
                                live_le16(x_proto + 0x2a) != 0;
            *tile_x = census_species_tile_id(animal,
                                             x_proto[0x3e8]);
        } else {
            *tile_x = census_empty_tile_id(!x_plant);
        }
    }
    if (tile_y)
        *tile_y = y_proto
                      ? census_species_tile_id(true, y_proto[0x3e8])
                      : census_empty_tile_id(true);
    if (!x_proto || !y_proto) return true;
    const bool daily =
        input->state && input->state->gAttractDaysDown != 0;
    const size_t ring_off = daily ? 0x2b4 : 0x188;
    const size_t counter_off = daily ? 0x3e1 : 0x3e0;
    uint32_t max_x = 0, max_y = 0;
    for (int i = 0; i < CENSUS_ATTRACTOR_POINTS; ++i) {
        /* Pre-increment + single 50-wrap [V 10:0xc590]; a
         * crafted counter byte above 49 reads past the ring
         * in the original -- the port yields 0 there. */
        int xi = x_proto[counter_off] + 1 + i;
        if (xi >= CENSUS_ATTRACTOR_POINTS)
            xi -= CENSUS_ATTRACTOR_POINTS;
        int yi = y_proto[counter_off] + 1 + i;
        if (yi >= CENSUS_ATTRACTOR_POINTS)
            yi -= CENSUS_ATTRACTOR_POINTS;
        out->x[i] = xi < CENSUS_ATTRACTOR_POINTS
                        ? live_le16(x_proto + ring_off + xi * 2)
                        : 0;
        out->y[i] = yi < CENSUS_ATTRACTOR_POINTS
                        ? live_le16(y_proto + ring_off + yi * 2)
                        : 0;
        if (out->x[i] > max_x) max_x = out->x[i];
        if (out->y[i] > max_y) max_y = out->y[i];
    }
    out->x_label = census_attractor_axis_label(max_x);
    out->y_label = census_attractor_axis_label(max_y);
    out->valid = true;
    return true;
}

/* ---- _Proc* interaction bodies (session 11) ----------------------- */
void CensusProcEvent_init(CensusProcEvent *self) {
    memset(self, 0, sizeof *self);
    RectI_init(&self->object_rect);
}
void CensusProcState_init(CensusProcState *self, SimState *sim) {
    memset(self, 0, sizeof *self);
    self->sim = sim;
    self->graph_selected = -1;
    self->mort_selected_species = -1;
    self->attract_x_species = -1;
    self->attract_y_species = -1;
    self->history_selected_line = -1;
    for (int i = 0; i < CENSUS_FOODWEB_TOP; ++i) {
        self->foodweb_rank_index[i] = -1;
        self->foodweb_other_index[i] = -1;
        self->foodweb_other_kind[i] = 0;
    }
    self->foodweb_proto_species = -1;
    for (int i = 0; i < 16; ++i) self->eval_visible[i] = true;
    self->num_animal_species = 32;
    self->num_plant_species = 32;
    CensusPopupState_init(&self->popup);
    RectI_init(&self->popup_animal_rect);
    RectI_init(&self->popup_plant_rect);
    RectI_init(&self->popup_all_animal_rect);
    RectI_init(&self->popup_all_plant_rect);
}
void CensusProcHooks_init(CensusProcHooks *self) {
    memset(self, 0, sizeof *self);
}
void CensusProcResult_init(CensusProcResult *self) {
    memset(self, 0, sizeof *self);
    self->tile_id = -1;
    self->gene_index = -1;
    self->foodweb_group = -1;
    self->foodweb_index = -1;
    self->attractor_x_species = -1;
    self->attractor_y_species = -1;
    self->lab_species = -1;
    CensusPopupState_init(&self->popup);
}

/* ---- Popup bodies (session 13) ------------------------------------- */
void CensusPopupState_init(CensusPopupState *self) {
    memset(self, 0, sizeof *self);
    self->item_count = -1;
    self->species = -1;
    self->hover_species = -1;
    self->single_prev_species = -1;
    self->single_outline_species = -1;
    RectI_init(&self->anchor_rect);
    RectI_init(&self->rect);
    RectI_init(&self->animal_rect);
    RectI_init(&self->plant_rect);
    RectI_init(&self->all_animal_rect);
    RectI_init(&self->all_plant_rect);
    CensusProcEvent_init(&self->pending_event);
}

/* _ms_LoadPopUpResource count: byte 1, then Pascal strings;
 * the loader stops at a zero-length string [V].  Returns the
 * usable string count, 0 for a missing/short payload. */
static int popup_payload_count(const uint8_t *payload, size_t size) {
    if (!payload || size < 2) return 0;
    int count = payload[1];
    size_t pos = 2;
    int usable = 0;
    while (usable < count && pos < size) {
        const int len = payload[pos];
        if (len == 0) break;
        if (pos + 1 + (size_t)len > size) break;
        pos += 1 + (size_t)len;
        usable++;
    }
    return usable;
}

static void popup_menu_apply_count(CensusPopupState *popup) {
    if (popup->item_count < 0) return;
    if (popup->item_count == 0) {
        /* Load failure: no popup, sel unchanged [V]. */
        popup->open = false;
        popup->finished = true;
        popup->cancelled = true;
        popup->sel = popup->sel_in;
        popup->checked = 0;
        return;
    }
    /* Pre-clamp [V]: count < sel (signed char) -> sel = -1. */
    if (popup->item_count < (int)(int8_t)popup->sel)
        popup->sel = -1;
    popup->checked = popup->sel != 0 ? popup->sel : 0;
}

void census_popup_menu_begin(CensusPopupState *popup, int resource,
                             int item_count, int sel) {
    if (!popup) return;
    const CensusWindowKind pending_window = popup->pending_window;
    const CensusProcEvent pending_event = popup->pending_event;
    const bool pending_valid = popup->pending_valid;
    const int anchor_x = popup->anchor_x, anchor_y = popup->anchor_y;
    const RectI anchor_rect = popup->anchor_rect;
    const bool has_anchor_rect = popup->has_anchor_rect;
    CensusPopupState_init(popup);
    popup->pending_window = pending_window;
    popup->pending_event = pending_event;
    popup->pending_valid = pending_valid;
    popup->anchor_x = anchor_x;
    popup->anchor_y = anchor_y;
    popup->anchor_rect = anchor_rect;
    popup->has_anchor_rect = has_anchor_rect;
    popup->kind = CensusPopup_Menu;
    popup->open = true;
    popup->resource = resource;
    popup->item_count = item_count;
    popup->sel_in = sel;
    popup->sel = sel;
    popup_menu_apply_count(popup);
    /* Hunt 4: give the menu a rect at begin (default width;
     * draw widens for labels) so a press before the first draw
     * hit-tests the menu instead of cancelling it. */
    {
        const int items = item_count > 1 ? item_count - 1 : 0;
        const int x = has_anchor_rect ? anchor_rect.left : anchor_x;
        const int y = has_anchor_rect ? anchor_rect.bottom + 1
                                      : anchor_y;
        popup->rect = RectI_make(x, y, x + 79, y + items * 14 + 3);
    }
}

void census_popup_menu_begin_payload(CensusPopupState *popup,
                                     int resource,
                                     const uint8_t *payload,
                                     size_t payload_size, int sel) {
    census_popup_menu_begin(popup, resource,
                            popup_payload_count(payload, payload_size),
                            sel);
    if (popup) {
        popup->payload = payload;
        popup->payload_size = payload_size;
    }
}

void census_popup_set_items(CensusPopupState *popup, int item_count,
                            const uint8_t *payload,
                            size_t payload_size) {
    if (!popup) return;
    if (payload) {
        popup->payload = payload;
        popup->payload_size = payload_size;
        item_count = popup_payload_count(payload, payload_size);
    }
    popup->item_count = item_count;
    if (popup->open && !popup->finished) popup_menu_apply_count(popup);
}

int census_popup_menu_item(const CensusPopupState *popup, int index,
                           char *buf, size_t cap) {
    if (!popup || !buf || cap == 0 || index < 0 ||
        !popup->payload || popup->payload_size < 2)
        return -1;
    size_t pos = 2;
    for (int i = 0;; ++i) {
        if (pos >= popup->payload_size) return -1;
        const int len = popup->payload[pos];
        if (len == 0 || pos + 1 + (size_t)len > popup->payload_size)
            return -1;
        if (i == index) {
            /* Loader prefixes a space [V]. */
            size_t n = 0;
            if (n + 1 < cap) buf[n++] = ' ';
            for (int j = 0; j < len && n + 1 < cap; ++j)
                buf[n++] = (char)popup->payload[pos + 1 + (size_t)j];
            buf[n] = '\0';
            return (int)n;
        }
        pos += 1 + (size_t)len;
    }
}

bool census_popup_menu_item_separator(const CensusPopupState *popup,
                                      int index) {
    char buf[8];
    /* Label after the loader's space prefix starts '-' [V]. */
    return census_popup_menu_item(popup, index, buf, sizeof buf) >= 2 &&
           buf[1] == '-';
}

void census_popup_choose(CensusPopupState *popup, int choice) {
    if (!popup || popup->finished) return;
    popup->open = false;
    popup->finished = true;
    if (choice >= 1 &&
        (popup->item_count < 0 || choice < popup->item_count)) {
        popup->choice = choice;
        popup->sel = choice;
        popup->cancelled = false;
    } else {
        popup->choice = 0;
        popup->cancelled = true;
        /* sel keeps its possibly-clamped value [V]. */
    }
    popup->changed = popup->sel != popup->sel_in;
}

void census_popup_cancel(CensusPopupState *popup) {
    if (!popup) return;
    if (popup->kind == CensusPopup_Species) {
        /* No Esc in the original; cancel = release outside. */
        popup->open = false;
        popup->finished = true;
        popup->species = -1;
        popup->cancelled = true;
        popup->changed = false;
        return;
    }
    census_popup_choose(popup, 0);
}

void census_popup_species_begin_single(CensusPopupState *popup,
                                       bool animal, int anchor_x,
                                       int anchor_y,
                                       const RectI *grid_rect,
                                       int screen_w, int screen_h) {
    if (!popup) return;
    const CensusWindowKind pending_window = popup->pending_window;
    const CensusProcEvent pending_event = popup->pending_event;
    const bool pending_valid = popup->pending_valid;
    CensusPopupState_init(popup);
    popup->pending_window = pending_window;
    popup->pending_event = pending_event;
    popup->pending_valid = pending_valid;
    popup->kind = CensusPopup_Species;
    popup->open = true;
    popup->single_grid = true;
    popup->single_animal = animal;
    popup->all_enable = false;
    popup->anchor_x = anchor_x;
    popup->anchor_y = anchor_y;
    popup->species = -1;
    popup->animal_down = animal;
    popup->all_down = false;
    /* Grid rect stored in animal_rect whichever kind it is;
     * plant/all rects stay empty.  Default [H]: one 72x144
     * grid at the anchor. */
    popup->animal_rect = grid_rect
        ? *grid_rect
        : RectI_make(anchor_x, anchor_y, anchor_x + 71,
                     anchor_y + 143);
    popup->has_species_rects = true;
    const int w = RectI_width(popup->animal_rect) + 10;
    const int h = RectI_height(popup->animal_rect) + 10;
    int x = anchor_x, y = anchor_y;
    if (screen_w > 0 && screen_w - 10 < x + w)
        x = screen_w - 10 - w;
    if (screen_h > 0 && screen_h - 10 < y + h)
        y = screen_h - 10 - h;
    popup->rect = RectI_make(x, y, x + w - 1, y + h - 1);
    /* Hunt 4: the clamp must move the grid with the frame, or
     * cells stay off-surface while the frame is on it. */
    const int dx = x - anchor_x, dy = y - anchor_y;
    popup->animal_rect.left += dx; popup->animal_rect.right += dx;
    popup->animal_rect.top += dy; popup->animal_rect.bottom += dy;
}

void census_popup_species_begin(CensusPopupState *popup,
                                bool all_enable, int anchor_x,
                                int anchor_y, const RectI *animal_rect,
                                const RectI *plant_rect,
                                const RectI *all_animal_rect,
                                const RectI *all_plant_rect,
                                int screen_w, int screen_h,
                                int species, bool animal_down,
                                bool all_down) {
    if (!popup) return;
    const CensusWindowKind pending_window = popup->pending_window;
    const CensusProcEvent pending_event = popup->pending_event;
    const bool pending_valid = popup->pending_valid;
    CensusPopupState_init(popup);
    popup->pending_window = pending_window;
    popup->pending_event = pending_event;
    popup->pending_valid = pending_valid;
    popup->kind = CensusPopup_Species;
    popup->open = true;
    popup->all_enable = all_enable;
    popup->anchor_x = anchor_x;
    popup->anchor_y = anchor_y;
    popup->species = species;
    popup->animal_down = animal_down;
    popup->all_down = all_down;
    if (animal_rect && plant_rect) {
        popup->animal_rect = *animal_rect;
        popup->plant_rect = *plant_rect;
        if (all_animal_rect) popup->all_animal_rect = *all_animal_rect;
        if (all_plant_rect) popup->all_plant_rect = *all_plant_rect;
        popup->has_species_rects = true;
    } else {
        /* Reconstructed default [H]: two 72x144 grids side by
         * side at the anchor, all row above when enabled. */
        const int top = anchor_y + (all_enable ? 15 : 0);
        popup->animal_rect =
            RectI_make(anchor_x, top, anchor_x + 71, top + 143);
        popup->plant_rect = RectI_make(anchor_x + 82, top,
                                       anchor_x + 153, top + 143);
        popup->all_animal_rect =
            RectI_make(anchor_x, anchor_y, anchor_x + 71,
                       anchor_y + 14);
        popup->all_plant_rect =
            RectI_make(anchor_x + 82, anchor_y, anchor_x + 153,
                       anchor_y + 14);
        popup->has_species_rects = true;
    }
    /* Size/clamp formulae [V _SpeciesSelectPopUp]: width =
     * animal grid width + 10 + plant grid width, height =
     * grid height + 10 (+0x19 total when all enabled); the
     * origin is pulled back so the popup ends 10px inside
     * the screen edge. */
    const int grid_w = RectI_width(popup->animal_rect);
    const int grid_h = RectI_height(popup->animal_rect);
    const int w = grid_w + 10 + RectI_width(popup->plant_rect);
    const int h = grid_h + (all_enable ? 0x19 : 10);
    int x = anchor_x, y = anchor_y;
    if (screen_w > 0 && screen_w - 10 < x + w)
        x = screen_w - 10 - w;
    if (screen_h > 0 && screen_h - 10 < y + h)
        y = screen_h - 10 - h;
    popup->rect = RectI_make(x, y, x + w - 1, y + h - 1);
    /* Hunt 4: move every grid rect with the clamped frame. */
    const int dx = x - anchor_x, dy = y - anchor_y;
    RectI *grids[4] = {&popup->animal_rect, &popup->plant_rect,
                       &popup->all_animal_rect,
                       &popup->all_plant_rect};
    for (int i = 0; i < 4; ++i) {
        grids[i]->left += dx; grids[i]->right += dx;
        grids[i]->top += dy; grids[i]->bottom += dy;
    }
}

static bool popup_pt_in_rect(int x, int y, RectI r) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}
/* Cell in a species grid [V]: ((y-top)/18)*4 + (x-left)/18. */
static int popup_grid_cell(RectI r, int x, int y) {
    if (!popup_pt_in_rect(x, y, r)) return -1;
    return ((y - r.top) / 0x12) * 4 + (x - r.left) / 0x12;
}

/* One _SelectPOrASpecies poll sample [V 5:0xccbe loop]:
 * geometry cell from (point - grid_origin - 2)/18 (C
 * truncation matches idiv, so a point up to 19px above/left
 * of the origin still lands in row/col 0), col must be
 * 0..3 and index 0..31; presence of the chosen kind is
 * checked only when the cell changed.  Outline-state quirk
 * preserved (see header). */
static int popup_hover_single_sample(CensusPopupState *popup,
                                     int x, int y,
                                     const bool *zoo_present,
                                     const bool *leaf_present) {
    const RectI r = popup->animal_rect;
    const int col = (x - r.left - 2) / 0x12;
    int si;
    if (col < 0 || col > 3) {
        si = -1;
    } else {
        si = col + ((y - r.top - 2) / 0x12) * 4;
        if (si < 0 || si > 31) si = -1;
    }
    popup->single_hover_fed = true;
    popup->hover_all = false;
    popup->hover_animal = popup->single_animal;
    if (popup->single_prev_species != si) {
        if (popup->single_prev_species != -1)
            popup->single_outline_species = -1;
        if (si != -1) {
            const bool *present = popup->single_animal
                                      ? zoo_present
                                      : leaf_present;
            if (present && !present[si]) {
                si = -1;
            } else {
                popup->single_outline_species = si;
            }
            popup->single_prev_species = si;
        }
        /* si == -1 (geometry): prev deliberately unchanged. */
    }
    popup->hover_species = si;
    return si;
}

int census_popup_species_hover(CensusPopupState *popup, int x, int y,
                               const bool *zoo_present,
                               const bool *leaf_present) {
    if (!popup) return -1;
    if (popup->single_grid)
        return popup_hover_single_sample(popup, x, y, zoo_present,
                                         leaf_present);
    popup->hover_species = -1;
    popup->hover_animal = false;
    popup->hover_all = false;
    int cell = popup_grid_cell(popup->animal_rect, x, y);
    if (cell >= 0) {
        popup->hover_species = cell;
        popup->hover_animal = true;
        return cell;
    }
    cell = popup_grid_cell(popup->plant_rect, x, y);
    if (cell >= 0) {
        popup->hover_species = cell;
        popup->hover_animal = false;
        return cell;
    }
    if (popup->all_enable &&
        (popup_pt_in_rect(x, y, popup->all_animal_rect) ||
         popup_pt_in_rect(x, y, popup->all_plant_rect))) {
        popup->hover_all = true;
        popup->hover_animal =
            popup_pt_in_rect(x, y, popup->all_animal_rect);
    }
    return -1;
}

/* _SelectPOrASpecies 5:0xccbe hover [V]: col/row from
 * (point - rect origin - 2)/18, col must be 0..3, index
 * 0..31, and the proto of the chosen kind must be present. */
int census_species_popup_hover_single(RectI grid_rect, int x, int y,
                                      bool animal,
                                      const bool *zoo_present,
                                      const bool *leaf_present) {
    const int col = (x - grid_rect.left - 2) / 0x12;
    if (col < 0 || col > 3) return -1;
    const int index = col + ((y - grid_rect.top - 2) / 0x12) * 4;
    if (index < 0 || index > 31) return -1;
    const bool *present = animal ? zoo_present : leaf_present;
    if (present && !present[index]) return -1;
    return index;
}

void census_popup_release_species(CensusPopupState *popup, int x,
                                  int y, const bool *zoo_present,
                                  const bool *leaf_present) {
    if (!popup || popup->finished) return;
    popup->open = false;
    popup->finished = true;
    const int species_in = popup->species;
    if (popup->single_grid) {
        /* Last held-button sample wins; release point only
         * sampled when no hover was fed (see header). */
        popup->species = popup->single_hover_fed
            ? popup->hover_species
            : popup_hover_single_sample(popup, x, y, zoo_present,
                                        leaf_present);
        popup->animal_down = popup->single_animal;
        popup->all_down = false;
        popup->cancelled = popup->species == -1;
        popup->changed = popup->species != species_in;
        return;
    }
    int cell = popup_grid_cell(popup->animal_rect, x, y);
    if (cell >= 0) {
        popup->all_down = false;
        popup->animal_down = true;
        popup->species =
            (!zoo_present || zoo_present[cell]) ? cell : -1;
    } else if ((cell = popup_grid_cell(popup->plant_rect, x, y)) >=
               0) {
        popup->all_down = false;
        popup->animal_down = false;
        popup->species =
            (!leaf_present || leaf_present[cell]) ? cell : -1;
    } else if (popup->all_enable &&
               popup_pt_in_rect(x, y, popup->all_animal_rect)) {
        popup->all_down = true;
        popup->animal_down = true;
        popup->species = 1; /* original quirk [V] */
    } else if (popup->all_enable &&
               popup_pt_in_rect(x, y, popup->all_plant_rect)) {
        popup->all_down = true;
        popup->animal_down = false;
        popup->species = 1;
    } else {
        popup->species = -1;
    }
    popup->cancelled = popup->species == -1;
    popup->changed = popup->species != species_in;
}

int draw_census_species_popup(Framebuffer *fb, DrawContext *ctx,
                              const WindowDef *window, int origin_x,
                              int origin_y,
                              const CensusPopupState *popup,
                              const bool *zoo_present,
                              const bool *leaf_present,
                              const PanelTileHook *tile_hook,
                              DrawStats *draw_stats, PanelStats *stats,
                              HitRectVec *hits) {
    if (!fb || !popup) return 0;
    if (window && ctx)
        draw_window(fb, ctx, window, origin_x, origin_y, draw_stats,
                    hits);
    if (popup->single_grid) {
        /* _SelectPOrASpecies window 0x2e00 / grid 0x2e01:
         * one icon grid plus the 20x20 hover outline
         * (colour 0xd, width 2) [V 5:0xcde5..0xce41].  The
         * caller supplies window 46 as `window` for the base
         * objects; grid rect is framebuffer coords. */
        const RectI r = popup->animal_rect;
        BioLabState grid;
        BioLabState_init(&grid);
        grid.plant_mode = !popup->single_animal;
        grid.species_index = popup->single_outline_species;
        const bool *present =
            popup->single_animal ? zoo_present : leaf_present;
        for (int i = 0; i < 32; ++i)
            grid.species_present[i] = !present || present[i];
        panel_fill_rect(fb, r, 8);
        const int cells =
            draw_icon_grid(fb, r.left, r.top, &grid, tile_hook,
                           stats);
        if (popup->single_outline_species >= 0) {
            const int i = popup->single_outline_species;
            const RectI o = RectI_make(
                r.left + (i % 4) * 0x12, r.top + (i / 4) * 0x12,
                r.left + (i % 4) * 0x12 + 0x14,
                r.top + (i / 4) * 0x12 + 0x14);
            panel_outline_rect(fb, o, 0xd, 2);
        }
        return cells;
    }
    int cells = 0;
    for (int g = 0; g < 2; ++g) {
        const bool animal = g == 0;
        const RectI r = animal ? popup->animal_rect : popup->plant_rect;
        BioLabState grid;
        BioLabState_init(&grid);
        grid.plant_mode = !animal;
        grid.species_index =
            popup->hover_animal == animal ? popup->hover_species : -1;
        const bool *present = animal ? zoo_present : leaf_present;
        for (int i = 0; i < 32; ++i)
            grid.species_present[i] = !present || present[i];
        panel_fill_rect(fb, r, 8);
        cells += draw_icon_grid(fb, r.left, r.top, &grid, tile_hook,
                                stats);
    }
    if (popup->all_enable) {
        panel_outline_rect(fb, popup->all_animal_rect,
                           popup->hover_all && popup->hover_animal
                               ? 0xd
                               : 0,
                           1);
        panel_outline_rect(fb, popup->all_plant_rect,
                           popup->hover_all && !popup->hover_animal
                               ? 0xd
                               : 0,
                           1);
    }
    return cells;
}

/* Native menu list [H geometry; items/checked/separator V]. */
#define CENSUS_POPUP_ITEM_H 14
RectI census_popup_menu_item_rect(const CensusPopupState *popup,
                                  int index) {
    if (!popup || index < 1) return RectI_make(0, 0, -1, -1);
    const int top = popup->rect.top + 2 + (index - 1) * CENSUS_POPUP_ITEM_H;
    return RectI_make(popup->rect.left + 2, top, popup->rect.right - 2,
                      top + CENSUS_POPUP_ITEM_H - 1);
}
int census_popup_menu_hit(const CensusPopupState *popup, int x, int y) {
    if (!popup || popup->item_count < 2) return 0;
    for (int i = 1; i < popup->item_count; ++i)
        if (popup_pt_in_rect(x, y,
                             census_popup_menu_item_rect(popup, i)))
            /* Separators are not selectable (hunt 4). */
            return census_popup_menu_item_separator(popup, i)
                       ? 0
                       : i;
    return 0;
}
int draw_census_menu_popup(Framebuffer *fb, DrawContext *ctx,
                           CensusPopupState *popup, int hover_choice,
                           PanelStats *stats) {
    if (!fb || !popup || popup->item_count < 2) return 0;
    const int items = popup->item_count - 1;
    int width = 80;
    {
        const ResolvedFont font =
            ctx ? resolve_font(&ctx->fonts, 0) : embedded_font();
        for (int i = 1; i < popup->item_count; ++i) {
            char buf[128];
            if (census_popup_menu_item(popup, i, buf, sizeof buf) < 0)
                continue;
            const int w = text_width(&font, sl_string_view(buf)) + 24;
            if (w > width) width = w;
        }
    }
    int x = popup->has_anchor_rect ? popup->anchor_rect.left
                                   : popup->anchor_x;
    int y = popup->has_anchor_rect ? popup->anchor_rect.bottom + 1
                                   : popup->anchor_y;
    popup->rect = RectI_make(x, y, x + width - 1,
                             y + items * CENSUS_POPUP_ITEM_H + 3);
    /* Session 44: clamp inside the framebuffer, as
     * TrackPopupMenu does on screen.  Pre-fix a trait menu
     * anchored near the right/bottom edge (Gene Pool gene
     * rows) drew clipped off-surface with most items
     * unreachable, while hit-testing used the unclamped
     * rect.  The stored rect is the clamped one, so drawn
     * item = clicked item.  A menu taller/wider than the
     * surface pins to the top/left edge. */
    if (popup->rect.right >= fb->width)
        popup->rect.left -= popup->rect.right - (fb->width - 1);
    if (popup->rect.left < 0) popup->rect.left = 0;
    popup->rect.right = popup->rect.left + width - 1;
    if (popup->rect.bottom >= fb->height)
        popup->rect.top -= popup->rect.bottom - (fb->height - 1);
    if (popup->rect.top < 0) popup->rect.top = 0;
    popup->rect.bottom =
        popup->rect.top + items * CENSUS_POPUP_ITEM_H + 3;
    panel_fill_rect(fb, popup->rect, 8);
    panel_outline_rect(fb, popup->rect, 0, 1);
    int drawn = 0;
    for (int i = 1; i < popup->item_count; ++i) {
        const RectI r = census_popup_menu_item_rect(popup, i);
        if (i == hover_choice) panel_fill_rect(fb, r, 0xd);
        if (census_popup_menu_item_separator(popup, i)) {
            panel_draw_line(fb, r.left, (r.top + r.bottom) / 2, r.right,
                            (r.top + r.bottom) / 2, 0);
            drawn++;
            continue;
        }
        {
            char buf[128];
            const ResolvedFont font =
                ctx ? resolve_font(&ctx->fonts, 0) : embedded_font();
            if (census_popup_menu_item(popup, i, buf, sizeof buf) >=
                0) {
                draw_text_clipped(fb, r, r.left + 12, r.top + 2,
                                  sl_string_view(buf), &font, 0,
                                  sl_optional_u8_none());
            }
            if (i == popup->checked)
                draw_text_clipped(fb, r, r.left + 2, r.top + 2,
                                  sl_string_view("*"), &font, 0,
                                  sl_optional_u8_none());
        }
        drawn++;
    }
    if (stats) stats->objects_overlaid++;
    return drawn;
}

int census_menu_index_for_kind(CensusWindowKind kind) {
    switch (kind) {
        case CensusWindow_Diversity: return 1;
        case CensusWindow_FoodWeb: return 2;
        case CensusWindow_GenePool: return 3;
        case CensusWindow_Graph: return 4;
        case CensusWindow_History: return 5;
        case CensusWindow_Mortality: return 6;
        case CensusWindow_Population: return 7;
        default: return -1;
    }
}
bool census_kind_for_menu_index(int menu_index, CensusWindowKind *out) {
    static const CensusWindowKind kKinds[8] = {
        CensusWindow_Count, CensusWindow_Diversity, CensusWindow_FoodWeb,
        CensusWindow_GenePool, CensusWindow_Graph, CensusWindow_History,
        CensusWindow_Mortality, CensusWindow_Population};
    if (menu_index < 1 || menu_index > 7) return false;
    if (out) *out = kKinds[menu_index];
    return true;
}

int census_graph_sel_label_index(uint8_t sel) {
    /* _ProcCensusGraph label switch [V]. */
    switch (sel) {
        case 3: return 0x12;
        case 4: return 1;
        case 5: return 2;
        case 6: return 0xf;
        case 7: return 0x11;
        case 8: return 4;
        case 9: return 5;
        case 10: return 6;
        case 11: return 7;
        case 12: return 8;
        case 13: return 0x13;
        case 14: return 0x10;
        default: return 3;
    }
}

/* Helper 10:0x46ee [V disassembly]: three unrolled blocks for
 * _gRedGraphSel 14:0xaf92 (label 0x1408, colour 1),
 * _gBlueGraphSel 14:0xde52 (0x1410, colour 4),
 * _gGreenGraphSel 14:0xd45e (0x1411, colour 2).  No yellow
 * block exists; retf at 0x49dd, next symbol _DrawPopColors
 * 0x49de.  Sel bytes are compared/stored as bytes. */
int census_graph_apply_sel_all(
    SimState *sim, int sel,
    CensusGraphSelLabelUpdate updates[3]) {
    static const int kObject[3] = {0x1408, 0x1410, 0x1411};
    static const int kColor[3] = {1, 4, 2};
    if (!sim) return 0;
    int16_t *fields[3] = {&sim->gRedGraphSel, &sim->gBlueGraphSel,
                          &sim->gGreenGraphSel};
    const uint8_t byte = (uint8_t)sel;
    int changed = 0;
    for (int s = 0; s < 3; ++s) {
        const bool diff = (uint8_t)*fields[s] != byte;
        if (diff) {
            *fields[s] = (int16_t)byte;
            ++changed;
        }
        if (updates) {
            updates[s].slot = s;
            updates[s].object_id = kObject[s];
            updates[s].color = kColor[s];
            updates[s].label_index =
                census_graph_sel_label_index(byte);
            updates[s].changed = diff;
        }
    }
    return changed;
}

/* Helper 10:0xb854 call sites in _ProcCensusGenePool [V]:
 * gene 0: (0x160e, 0x160f, 0x1610); genes 1..8:
 * (0x1610+gene, 0x1618+gene, 0x1620+gene). */
bool census_genepool_gene_objects(int gene, int *label_obj,
                                  int *anchor_obj, int *clicked_obj) {
    if (gene < 0 || gene > 8) return false;
    if (label_obj) *label_obj = gene == 0 ? 0x160e : 0x1610 + gene;
    if (anchor_obj) *anchor_obj = gene == 0 ? 0x160f : 0x1618 + gene;
    if (clicked_obj)
        *clicked_obj = gene == 0 ? 0x1610 : 0x1620 + gene;
    return true;
}
int census_genepool_gene_menu_resource(bool animal) {
    return animal ? 0x2d : 0x2b;
}
uint8_t *census_genepool_gene_sel_ptr(SimState *sim, bool animal,
                                      int gene) {
    if (!sim || gene < 0 || gene > 8) return NULL;
    /* _gCGeneSelAnimal 14:0xacf4 / _gCGeneSelPlant 14:0xd8d4. */
    return animal ? &sim->gCGeneSelAnimal[gene]
                  : &sim->gCGeneSelPlant[gene];
}

/* Helpers 10:0x9010 / 10:0x9476 [V disassembly].  State-only
 * lift: the group-visibility / species-box / _win_DrawCensus-
 * FoodWebWindow(0xff) tails collapse to redraw, and the
 * ds:0x70b6 far proto pointer is kept as species+plant
 * identity (the refresh tail re-reads it from _gZoo/_gLeaf and
 * clears gWebSpecies when the proto is gone; presence arrays
 * model that here when supplied). */
CensusProcResult census_foodweb_bar_click(CensusProcState *state,
                                          int group, int index,
                                          bool ctrl_down,
                                          bool shift_down) {
    CensusProcResult r;
    CensusProcResult_init(&r);
    r.handled = true;
    r.foodweb_group = group;
    r.foodweb_index = index;
    if (!state || !state->sim || index < 0 ||
        index >= CENSUS_FOODWEB_TOP ||
        (group != 0 && group != 1))
        return r;
    SimState *sim = state->sim;
    const int a = state->foodweb_rank_index[index];  /* ds:0x70ba */
    const int b = state->foodweb_other_index[index]; /* ds:0x70fa */
    const int kind = state->foodweb_other_kind[index]; /* ds:0x711a */
    if (group == 1) {
        /* 0x9476: show-one already down, or A empty -> return. */
        if (sim->gWebShowOneDown != 0 || a == -1) return r;
    } else {
        /* 0x9010: B empty or kind 3 -> return, before any
         * state change (gWebSpecies included). */
        if (b == -1 || kind == 3) return r;
        sim->gWebSpecies = (int16_t)b;
    }
    if (ctrl_down && sim->gWebShowOneDown == 0) {
        /* Attractor path (both helpers).  Group 1 re-checks
         * kind 3 here; group 0 already excluded it. */
        if (kind == 3) return r;
        r.open_attractor = true;
        r.attractor_x_plant = kind == 1;
        r.attractor_x_species = b;
        r.attractor_y_species = a;
        r.close_current = !shift_down;
        state->attract_x_animal = kind == 1; /* ds:0x72e2 */
        state->attract_x_species = b;        /* ds:0x72e4 */
        state->attract_y_species = a;        /* ds:0x72e6 */
        /* _gAttractSpeciesX/Y far proto pointers are not
         * written: SimState carries them as int32 placeholders,
         * and storing an index would corrupt their meaning. */
        return r;
    }
    if (group == 0) {
        sim->gWebShowOneDown = 1;
        sim->gWebAnimalsDown = kind == 1 ? 0 : 1;
        state->foodweb_proto_species = b;
        state->foodweb_proto_plant = kind == 1;
    } else {
        sim->gWebAnimalsDown = 1;
        sim->gWebShowOneDown = 1;
        sim->gWebSpecies = (int16_t)a;
        state->foodweb_proto_species = a;
        state->foodweb_proto_plant = false;
    }
    /* Refresh tail: proto gone -> gWebSpecies = -1 [V]. */
    {
        const bool *present = state->foodweb_proto_plant
                                  ? state->leaf_present
                                  : state->zoo_present;
        const int sp = state->foodweb_proto_species;
        if (present && sp >= 0 && sp < 32 && !present[sp]) {
            sim->gWebSpecies = -1;
            state->foodweb_proto_species = -1;
        }
    }
    r.redraw = true;
    return r;
}

static bool proc_pt_in_rect(int x, int y, int l, int t, int r, int b) {
    return x >= l && x <= r && y >= t && y <= b;
}
int census_population_grid_hit(RectI rect, int x, int y, int count) {
    if (count > 32) count = 32;
    const int row_pitch = ((rect.bottom - rect.top) >> 2) - 2;
    const int col_pitch = (rect.right - rect.left) / 9;
    for (int i = 0; i < count; ++i) {
        const int cx = (i % 8 + 1) * col_pitch + rect.left;
        const int cy = (i / 8 - 3) * row_pitch + rect.bottom;
        if (proc_pt_in_rect(x, y, cx - 8, cy - 0x38, cx + 8, cy - 8))
            return i;
    }
    return -1;
}
int census_mortality_grid_hit(RectI rect, int x, int y, int count) {
    if (count > 32) count = 32;
    const int row_pitch = ((rect.bottom - rect.top) >> 2) - 2;
    for (int i = 0; i < count; ++i) {
        const int cx = (i % 8) * 0x1d + rect.left;
        const int cy = (i / 8 - 3) * row_pitch + rect.bottom;
        if (proc_pt_in_rect(x, y, cx + 0x15, cy - 0x18, cx + 0x25,
                            cy - 8))
            return i;
    }
    return -1;
}

typedef struct {
    CensusWindowKind kind;
    CensusProcState *st;
    SimState *sim;
    const CensusProcEvent *ev;
    const CensusProcHooks *hooks;
    CensusProcResult r;
} ProcCtx;

static void proc_tutor(ProcCtx *c, int id) {
    if (c->hooks && c->hooks->tutor.fn)
        c->hooks->tutor.fn(c->hooks->tutor.ctx, id, 0x96);
}
static void proc_help(ProcCtx *c, int id) {
    if (c->hooks && c->hooks->help.fn)
        c->hooks->help.fn(c->hooks->help.ctx, id);
}
static void proc_redraw(ProcCtx *c) {
    c->r.redraw = true;
    if (c->hooks && c->hooks->redraw.fn)
        c->hooks->redraw.fn(c->hooks->redraw.ctx, c->kind);
}
static void proc_open(ProcCtx *c, int menu_index) {
    c->r.open_menu_index = menu_index;
    const CensusWindowInfo *info = census_window_info(c->kind);
    if (c->hooks && c->hooks->open_census.fn)
        c->hooks->open_census.fn(c->hooks->open_census.ctx, menu_index,
                                 info ? info->win_id : 0);
}
/* Session 13 deferred popup: record the pending continuation
 * and snapshot into the result.  Callers' existing unchanged/
 * -1 handling makes the first dispatch apply nothing. */
static void proc_begin_popup(ProcCtx *c) {
    CensusPopupState *popup = &c->st->popup;
    popup->pending_valid = true;
    popup->pending_window = c->kind;
    popup->pending_event = *c->ev;
    popup->anchor_x = c->ev->x;
    popup->anchor_y = c->ev->y;
    if (c->ev->has_object_rect) {
        popup->anchor_rect = c->ev->object_rect;
        popup->has_anchor_rect = true;
    }
    c->r.popup_opened = true;
    c->r.popup = *popup;
}

/* _ms_PopUpMenuResource(resource, &sel) [V]: synchronous hook
 * when installed, else begin the deferred menu popup (sel
 * left unchanged for this dispatch; resume applies it). */
static bool proc_menu_popup(ProcCtx *c, int resource, int *sel) {
    if (c->hooks && c->hooks->menu_popup.fn) {
        c->hooks->menu_popup.fn(c->hooks->menu_popup.ctx, resource,
                                sel);
        return false;
    }
    const uint8_t *payload = NULL;
    size_t size = 0;
    if (c->hooks && c->hooks->menu_items.fn &&
        c->hooks->menu_items.fn(c->hooks->menu_items.ctx, resource,
                                &payload, &size) &&
        payload) {
        census_popup_menu_begin_payload(&c->st->popup, resource,
                                        payload, size, *sel);
    } else {
        census_popup_menu_begin(&c->st->popup, resource, -1, *sel);
    }
    proc_begin_popup(c);
    return true;
}

/* _ChooseCensusMenu(x, y, current) [V]: popup resource 0x21,
 * open the chosen window only when it changed. */
static void proc_census_menu(ProcCtx *c, int current) {
    int chosen = current;
    if (c->hooks && c->hooks->census_menu.fn) {
        chosen = c->hooks->census_menu.fn(c->hooks->census_menu.ctx,
                                          current);
    } else if (c->hooks && c->hooks->menu_popup.fn) {
        /* Resume path: one-shot menu result. */
        c->hooks->menu_popup.fn(c->hooks->menu_popup.ctx, 0x21,
                                &chosen);
    } else {
        const uint8_t *payload = NULL;
        size_t size = 0;
        if (c->hooks && c->hooks->menu_items.fn &&
            c->hooks->menu_items.fn(c->hooks->menu_items.ctx, 0x21,
                                    &payload, &size) &&
            payload)
            census_popup_menu_begin_payload(&c->st->popup, 0x21,
                                            payload, size, current);
        else
            census_popup_menu_begin(&c->st->popup, 0x21, -1, current);
        c->st->popup.kind = CensusPopup_CensusMenu;
        c->st->popup.current_menu_index = current;
        proc_begin_popup(c);
        return;
    }
    if (chosen != current) proc_open(c, chosen);
}
/* Species popup: sets _gSpeciesSelAllEnable first [V], then the
 * generic globals.  Returns the chosen species or -1 (also -1
 * when a deferred popup was begun; result.popup_opened says
 * which). */
static int proc_species_popup(ProcCtx *c, bool all_enable) {
    c->st->species_sel_all_enable = all_enable;
    int species = -1;
    bool animal = c->st->graph_animal_down != 0;
    bool all = c->st->graph_all_down != 0;
    if (c->hooks && c->hooks->species_popup.fn) {
        c->hooks->species_popup.fn(c->hooks->species_popup.ctx,
                                   all_enable, &species, &animal, &all);
        c->st->graph_selected = species;
        c->st->graph_animal_down = animal ? 1 : 0;
        c->st->graph_all_down = all ? 1 : 0;
        return species;
    }
    census_popup_species_begin(
        &c->st->popup, all_enable, c->ev->x, c->ev->y,
        c->st->popup_has_species_rects ? &c->st->popup_animal_rect
                                       : NULL,
        c->st->popup_has_species_rects ? &c->st->popup_plant_rect
                                       : NULL,
        c->st->popup_has_species_rects
            ? &c->st->popup_all_animal_rect
            : NULL,
        c->st->popup_has_species_rects ? &c->st->popup_all_plant_rect
                                       : NULL,
        c->st->popup_screen_w, c->st->popup_screen_h,
        c->st->graph_selected, animal, all);
    proc_begin_popup(c);
    return -1;
}
/* _SelectPOrASpecies route (attractor Y only) [V
 * 10:0xcb28..0xcbed]: all-enable cleared, single animal
 * grid, result stored to graph_selected even on cancel,
 * graph animal/all globals untouched.  Synchronous hook
 * receives animal=true/all=false; its animal/all outputs are
 * ignored, matching the original's non-writes. */
static int proc_species_popup_single(ProcCtx *c, bool animal) {
    c->st->species_sel_all_enable = false;
    int species = -1;
    bool hook_animal = animal;
    bool hook_all = false;
    if (c->hooks && c->hooks->species_popup.fn) {
        c->hooks->species_popup.fn(c->hooks->species_popup.ctx,
                                   false, &species, &hook_animal,
                                   &hook_all);
        c->st->graph_selected = species;
        return species;
    }
    census_popup_species_begin_single(
        &c->st->popup, animal, c->ev->x, c->ev->y,
        c->st->popup_has_species_rects ? &c->st->popup_animal_rect
                                       : NULL,
        c->st->popup_screen_w, c->st->popup_screen_h);
    proc_begin_popup(c);
    return -1;
}
static void proc_set_global(ProcCtx *c, int species, int kind) {
    if (c->hooks && c->hooks->set_global_species.fn)
        c->hooks->set_global_species.fn(
            c->hooks->set_global_species.ctx, species, kind);
}

/* Graph slot field accessors in slot order red/blue/green/yellow. */
static int16_t *graph_sel_ptr(SimState *sim, int slot) {
    int16_t *p[4] = {&sim->gRedGraphSel, &sim->gBlueGraphSel,
                     &sim->gGreenGraphSel, &sim->gYellowGraphSel};
    return p[slot];
}
static int16_t *graph_all_ptr(SimState *sim, int slot) {
    int16_t *p[4] = {&sim->gGraphAllDownRed, &sim->gGraphAllDownBlue,
                     &sim->gGraphAllDownGreen, &sim->gGraphAllDownYellow};
    return p[slot];
}
static int16_t *graph_animal_ptr(SimState *sim, int slot) {
    int16_t *p[4] = {&sim->gGraphAnimalDownRed,
                     &sim->gGraphAnimalDownBlue,
                     &sim->gGraphAnimalDownGreen,
                     &sim->gGraphAnimalDownYellow};
    return p[slot];
}
static int16_t *graph_species_ptr(SimState *sim, int slot) {
    int16_t *p[4] = {&sim->gGraphMySelectedSpeciesRed,
                     &sim->gGraphMySelectedSpeciesBlue,
                     &sim->gGraphMySelectedSpeciesGreen,
                     &sim->gGraphMySelectedSpeciesYellow};
    return p[slot];
}

static void proc_graph(ProcCtx *c) {
    /* Species buttons 1407/141a/141b/141d, sel buttons
     * 140a/1419/141c/141e, in slot order [V]. */
    static const int kSpeciesObj[4] = {0x1407, 0x141a, 0x141b, 0x141d};
    static const int kSelObj[4] = {0x140a, 0x1419, 0x141c, 0x141e};
    const int obj = c->ev->object_id;
    c->st->species_sel_all_enable = true; /* proc entry [V] */
    for (int s = 0; s < 4; ++s) {
        if (obj == kSpeciesObj[s]) {
            c->r.handled = true;
            if (proc_species_popup(c, true) == -1) return;
            if (c->ev->ctrl_down) {
                for (int t = 0; t < 4; ++t) {
                    *graph_all_ptr(c->sim, t) =
                        (int16_t)c->st->graph_all_down;
                    *graph_animal_ptr(c->sim, t) =
                        (int16_t)c->st->graph_animal_down;
                    *graph_species_ptr(c->sim, t) =
                        (int16_t)c->st->graph_selected;
                }
            } else {
                *graph_all_ptr(c->sim, s) =
                    (int16_t)c->st->graph_all_down;
                *graph_animal_ptr(c->sim, s) =
                    (int16_t)c->st->graph_animal_down;
                *graph_species_ptr(c->sim, s) =
                    (int16_t)c->st->graph_selected;
            }
            proc_redraw(c);
            return;
        }
        if (obj == kSelObj[s]) {
            c->r.handled = true;
            int sel = *graph_sel_ptr(c->sim, s);
            /* Menu resource depends on gAllStatsOn [V]. */
            const int resource = c->sim->gAllStatsOn != 0 ? 0x28 : 0x19;
            if (proc_menu_popup(c, resource, &sel)) return;
            if (sel == -1) sel = 1; /* cancelled -> off [V] */
            if (c->ev->ctrl_down) {
                /* Helper 10:0x46ee [V]: red/blue/green only,
                 * yellow untouched; update only on change. */
                if (census_graph_apply_sel_all(c->sim, sel, NULL) > 0)
                    proc_redraw(c);
            } else if (*graph_sel_ptr(c->sim, s) != sel) {
                *graph_sel_ptr(c->sim, s) = (int16_t)sel;
                proc_redraw(c);
            }
            return;
        }
    }
    switch (obj) {
        case 0x1403: /* day scale */
            c->r.handled = true;
            if (c->sim->gGraphScalesDayDown == 0) {
                c->sim->gGraphScalesDayDown = 1;
                proc_redraw(c);
            }
            break;
        case 0x1404: /* year scale */
            c->r.handled = true;
            if (c->sim->gGraphScalesDayDown != 0) {
                c->sim->gGraphScalesDayDown = 0;
                proc_redraw(c);
            }
            break;
        case 0x1435: c->r.handled = true; proc_census_menu(c, 4); break;
        case 0x1436:
            c->r.handled = true;
            proc_tutor(c, 0x534);
            proc_help(c, 0x450);
            break;
        case 0x1437: c->r.handled = true; proc_open(c, 3); break;
        case 0x1438: c->r.handled = true; proc_open(c, 5); break;
        default: break;
    }
}

static void proc_diversity(ProcCtx *c) {
    switch (c->ev->object_id) {
        case 0x1105: /* plant */
            c->r.handled = true;
            if (c->sim->gDiversityAnimalDown == 0) return;
            c->sim->gDiversityAnimalDown = 0;
            proc_redraw(c);
            break;
        case 0x1106: /* animal */
            c->r.handled = true;
            proc_tutor(c, 0x52b);
            if (c->sim->gDiversityAnimalDown != 0) return;
            c->sim->gDiversityAnimalDown = 1;
            proc_redraw(c);
            break;
        case 0x1108: c->r.handled = true; proc_census_menu(c, 1); break;
        case 0x1109:
            c->r.handled = true;
            proc_tutor(c, 0x52a);
            proc_help(c, 0x452);
            break;
        case 0x110b: c->r.handled = true; proc_open(c, 7); break;
        case 0x110c: c->r.handled = true; proc_open(c, 2); break;
        default: break;
    }
}

static void proc_evaluation(ProcCtx *c) {
    /* Object -> eval_values index (ds:0x74aa + 4*i) [V]. */
    static const int kIndex[16] = {0, 1, 2, 3, 4, 5, 7, 6,
                                   8, 10, 11, 12, 13, 15, 16, 17};
    const int obj = c->ev->object_id;
    if (obj < 0x1503 || obj > 0x1512) return;
    /* Session 53: _UpdateEvaluation sets selectable ==
     * visible == ds:0x748a+2*i for 0x1503+i (10:0xdb9a..,
     * _win_SetObjVisibleState + _win_SetObjSelectableState),
     * so a hidden picture never dispatches here. */
    if (!c->st->eval_visible[obj - 0x1503]) return;
    c->r.handled = true;
    int idx = kIndex[obj - 0x1503];
    /* DAT_74b0==0 && DAT_74ae<2 -> DAT_74e2 [V].  Session 55:
     * each case also pushes its table-1020 group phrase --
     * ptr25+i for object 0x1503+i, ptr43 for the alternate
     * above -- and the shared tail at 10:0xe197 calls
     * _ShowMessage(ptr41, itoa(value), group ptr, seg14:
     * 0xca88 empty string). */
    int ptr = 25 + (obj - 0x1503);
    if (obj == 0x1504 && c->st->eval_flag_74b0 == 0 &&
        c->st->eval_values[1] < 2) {
        idx = 14; /* 0x74e2 */
        ptr = 43;
    }
    c->r.has_message = true;
    c->r.message_value = c->st->eval_values[idx];
    c->r.message_ptr = ptr;
    if (c->hooks && c->hooks->show_message.fn)
        c->hooks->show_message.fn(c->hooks->show_message.ctx,
                                  c->r.message_value, ptr);
    if (c->hooks && c->hooks->tutor.fn)
        c->hooks->tutor.fn(c->hooks->tutor.ctx, 0x4cf, 400);
}

static void proc_genepool(ProcCtx *c) {
    const int obj = c->ev->object_id;
    /* Gene rows: 1610 = gene 0, 1621..1628 = genes 1..8 [V]. */
    int gene = -1;
    if (obj == 0x1610) gene = 0;
    else if (obj >= 0x1621 && obj <= 0x1628) gene = obj - 0x1620;
    if (gene >= 0) {
        /* Helper 10:0xb854 [V]: popup over the continuous-gene
         * sel byte; unchanged pick redraws nothing.  No -1
         * cancel handling in the original: a returned byte is
         * stored verbatim. */
        c->r.handled = true;
        c->r.gene_index = gene;
        if (c->hooks && c->hooks->genepool_gene.fn)
            c->hooks->genepool_gene.fn(c->hooks->genepool_gene.ctx, gene);
        const bool animal = c->sim->gGeneAnimalDown != 0;
        uint8_t *byte =
            census_genepool_gene_sel_ptr(c->sim, animal, gene);
        int sel = *byte;
        if (proc_menu_popup(c,
                            census_genepool_gene_menu_resource(animal),
                            &sel))
            return;
        if ((uint8_t)sel != *byte) {
            *byte = (uint8_t)sel;
            proc_redraw(c);
        }
        return;
    }
    switch (obj) {
        case 0x1607: /* colour button toggle */
            c->r.handled = true;
            c->sim->gColorButtonUp =
                (int16_t)(c->sim->gColorButtonUp == 0);
            proc_redraw(c);
            break;
        case 0x160b: /* species popup */
            c->r.handled = true;
            proc_tutor(c, 0x532);
            if (proc_species_popup(c, true) != -1) {
                c->sim->gGeneAnimalDown =
                    (int16_t)c->st->graph_animal_down;
                c->sim->gGeneAllDown = (int16_t)c->st->graph_all_down;
                c->sim->gGeneSpeciesNum =
                    (int16_t)c->st->graph_selected;
                proc_redraw(c);
            }
            break;
        case 0x162c: { /* discrete-gene select popup */
            c->r.handled = true;
            const bool animal = c->sim->gGeneAnimalDown != 0;
            int sel = animal ? c->sim->gDgeneSelAnimal
                             : c->sim->gDgeneSelPlant;
            const int before = sel;
            if (proc_menu_popup(c, animal ? 0x2e : 0x2c, &sel))
                break;
            if (sel != before) {
                if (animal) c->sim->gDgeneSelAnimal = (int16_t)sel;
                else c->sim->gDgeneSelPlant = (int16_t)sel;
                proc_redraw(c);
            }
            break;
        }
        case 0x1648: c->r.handled = true; proc_census_menu(c, 3); break;
        case 0x1649:
            c->r.handled = true;
            proc_tutor(c, 0x531);
            proc_help(c, 0x455);
            break;
        case 0x164a: c->r.handled = true; proc_open(c, 2); break;
        case 0x164b: c->r.handled = true; proc_open(c, 4); break;
        default: break;
    }
}

static void proc_attractor(ProcCtx *c) {
    switch (c->ev->object_id) {
        case 0x1705: /* close (unless Shift) + food web [V] */
            c->r.handled = true;
            c->r.close_current = !c->ev->shift_down;
            c->r.open_foodweb = true;
            break;
        case 0x1706: /* days */
            c->r.handled = true;
            if (c->sim->gAttractDaysDown == 0) {
                c->sim->gAttractDaysDown = 1;
                proc_redraw(c);
            }
            break;
        case 0x1707: /* years */
            c->r.handled = true;
            if (c->sim->gAttractDaysDown != 0) {
                c->sim->gAttractDaysDown = 0;
                proc_redraw(c);
            }
            break;
        case 0x1711: /* Y species: _SelectPOrASpecies single
                        animal grid [V 10:0xcb84] */
            c->r.handled = true;
            if (proc_species_popup_single(c, true) != -1) {
                c->st->attract_y_species = c->st->graph_selected;
                proc_redraw(c);
            }
            break;
        case 0x1713: /* X species: two-grid _SpeciesSelectPopUp
                        [V 10:0xcc30], all-enable cleared */
            c->r.handled = true;
            if (proc_species_popup(c, false) != -1) {
                c->st->attract_x_animal =
                    c->st->graph_animal_down == 0;
                c->st->attract_x_species = c->st->graph_selected;
                proc_redraw(c);
            }
            break;
        case 0x1714:
            c->r.handled = true;
            proc_help(c, 0x457);
            break;
        default: break;
    }
}

static void proc_mortality(ProcCtx *c) {
    const int obj = c->ev->object_id;
    if (obj == 0x180c) { /* species grid */
        c->r.handled = true;
        if (c->sim->gMortAllDeathsUp == 0) return;
        if (!c->ev->has_object_rect) return;
        const int hit = census_mortality_grid_hit(
            c->ev->object_rect, c->ev->x, c->ev->y,
            c->st->num_animal_species);
        if (c->ev->double_click) {
            if (hit >= 0 && hit == c->st->mort_selected_species) {
                c->r.open_species_lab = true;
                c->r.lab_animal = true;
                c->r.lab_species = hit;
                if (c->hooks && c->hooks->open_species_lab.fn)
                    c->hooks->open_species_lab.fn(
                        c->hooks->open_species_lab.ctx, true, hit);
            }
            return;
        }
        if (hit < 0) return;
        if (c->st->zoo_present && !c->st->zoo_present[hit]) return;
        c->sim->gMortAllDown = 0;
        c->sim->gMortAnimalDown = 1;
        c->st->mort_selected_species = hit;
        c->sim->gMortSelectedSpecies = (int16_t)hit;
        proc_set_global(c, hit, 1);
        proc_redraw(c);
        return;
    }
    switch (obj) {
        case 0x1802:
            c->r.handled = true;
            if (c->sim->gMortAllDeathsUp == 0) return;
            c->sim->gMortAllDeathsUp = 0;
            proc_redraw(c);
            break;
        case 0x1803:
            c->r.handled = true;
            if (c->sim->gMortAllDeathsUp != 0) return;
            c->sim->gMortAllDeathsUp = 1;
            proc_redraw(c);
            break;
        case 0x1806: /* species popup */
            c->r.handled = true;
            if (proc_species_popup(c, true) != -1) {
                c->sim->gMortAnimalDown =
                    (int16_t)c->st->graph_animal_down;
                c->st->mort_selected_species = c->st->graph_selected;
                c->sim->gMortSelectedSpecies =
                    (int16_t)c->st->graph_selected;
                c->sim->gMortAllDown = (int16_t)c->st->graph_all_down;
                if (c->sim->gMortAllDown == 0) {
                    c->sim->gMeatLeafSelect =
                        c->sim->gMortAnimalDown ? 1 : 2;
                    c->sim->gSelectedOrgot =
                        (int16_t)c->st->mort_selected_species;
                }
                proc_redraw(c);
            }
            break;
        case 0x1822: c->r.handled = true; proc_census_menu(c, 6); break;
        case 0x1823:
            c->r.handled = true;
            proc_tutor(c, 0x539);
            proc_help(c, 0x454);
            break;
        case 0x1824: c->r.handled = true; proc_open(c, 5); break;
        case 0x1825: c->r.handled = true; proc_open(c, 7); break;
        default: break;
    }
}

static void proc_population(ProcCtx *c) {
    const int obj = c->ev->object_id;
    if (obj == 0x1906) { /* species grid */
        c->r.handled = true;
        if (!c->ev->has_object_rect) return;
        const bool animal = c->sim->gCensusPopAnimalsDown != 0;
        const int count = animal ? c->st->num_animal_species
                                 : c->st->num_plant_species;
        const int hit = census_population_grid_hit(
            c->ev->object_rect, c->ev->x, c->ev->y, count);
        if (c->ev->double_click) {
            if (hit >= 0 && hit == c->sim->gPopSelectedSpecies) {
                proc_set_global(c, hit, animal ? 1 : 2);
                c->r.open_species_lab = true;
                c->r.lab_animal = animal;
                c->r.lab_species = hit;
                if (c->hooks && c->hooks->open_species_lab.fn)
                    c->hooks->open_species_lab.fn(
                        c->hooks->open_species_lab.ctx, animal, hit);
            }
            return;
        }
        if (hit < 0) return;
        const bool *present = animal ? c->st->zoo_present
                                     : c->st->leaf_present;
        if ((present && !present[hit]) ||
            c->sim->gPopSelectedSpecies == hit)
            c->sim->gPopSelectedSpecies = -1;
        else
            c->sim->gPopSelectedSpecies = (int16_t)hit;
        proc_set_global(c, c->sim->gPopSelectedSpecies,
                        animal ? 1 : 2);
        proc_redraw(c);
        return;
    }
    switch (obj) {
        case 0x1902: /* plant */
            c->r.handled = true;
            proc_tutor(c, 0x53c);
            if (c->sim->gCensusPopAnimalsDown == 0) return;
            c->sim->gPopSelectedSpecies = -1;
            c->sim->gCensusPopAnimalsDown = 0;
            proc_redraw(c);
            break;
        case 0x1903: /* animal */
            c->r.handled = true;
            proc_tutor(c, 0x53b);
            if (c->sim->gCensusPopAnimalsDown != 0) return;
            c->sim->gPopSelectedSpecies = -1;
            c->sim->gCensusPopAnimalsDown = 1;
            proc_redraw(c);
            break;
        case 0x1907: c->r.handled = true; proc_census_menu(c, 7); break;
        case 0x1908:
            c->r.handled = true;
            proc_help(c, 0x453);
            break;
        case 0x1909: c->r.handled = true; proc_open(c, 6); break;
        case 0x190a: c->r.handled = true; proc_open(c, 1); break;
        default: break;
    }
}

static void proc_foodweb(ProcCtx *c) {
    const int obj = c->ev->object_id;
    if (obj >= 0x1a0f && obj <= 0x1a16) { /* ranked species [V] */
        c->r.handled = true;
        if (c->sim->gWebShowOneDown == 0) return;
        const int rank = c->st->foodweb_rank_index[obj - 0x1a0f];
        if (rank == -1) return;
        c->sim->gWebAnimalsDown = 1;
        c->sim->gWebSpecies = (int16_t)rank;
        c->st->foodweb_proto_species = rank; /* ds:0x70b6 = zoo */
        c->st->foodweb_proto_plant = false;
        proc_redraw(c);
        return;
    }
    if ((obj >= 0x1a17 && obj <= 0x1a1e) ||
        (obj >= 0x1a20 && obj <= 0x1a27)) {
        /* Helpers 10:0x9010 / 10:0x9476 [V]. */
        const int group = obj <= 0x1a1e ? 0 : 1;
        const int index = obj - (group == 0 ? 0x1a17 : 0x1a20);
        if (c->hooks && c->hooks->foodweb_bar.fn)
            c->hooks->foodweb_bar.fn(c->hooks->foodweb_bar.ctx, group,
                                     index);
        const CensusProcResult bar = census_foodweb_bar_click(
            c->st, group, index, c->ev->ctrl_down, c->ev->shift_down);
        c->r = bar;
        if (bar.redraw) proc_redraw(c);
        return;
    }
    switch (obj) {
        case 0x1a04: /* species popup */
            c->r.handled = true;
            if (proc_species_popup(c, false) != -1) {
                c->sim->gWebAnimalsDown =
                    (int16_t)c->st->graph_animal_down;
                c->sim->gWebSpecies = (int16_t)c->st->graph_selected;
                c->sim->gWebShowOneDown = 1;
                c->sim->gMeatLeafSelect =
                    c->sim->gWebAnimalsDown ? 1 : 2;
                c->sim->gSelectedOrgot = c->sim->gWebSpecies;
                c->st->foodweb_proto_species = c->sim->gWebSpecies;
                c->st->foodweb_proto_plant =
                    c->sim->gWebAnimalsDown == 0;
                proc_redraw(c);
            }
            break;
        case 0x1a06: /* show all */
            c->r.handled = true;
            if (c->sim->gWebShowOneDown == 0) return;
            c->sim->gWebShowOneDown = 0;
            proc_redraw(c);
            break;
        case 0x1a07: /* show one */
            c->r.handled = true;
            if (c->sim->gWebShowOneDown != 0) return;
            c->sim->gWebShowOneDown = 1;
            proc_redraw(c);
            break;
        case 0x1a0a: /* diet all */
            c->r.handled = true;
            if (c->sim->gWebDietAllDown != 0) return;
            c->sim->gWebDietAllDown = 1;
            c->sim->gWebDietLeafDown = 0;
            c->sim->gWebDietMeatDown = 0;
            proc_redraw(c);
            break;
        case 0x1a0b: /* diet leaf */
            c->r.handled = true;
            proc_tutor(c, 0x52d);
            if (c->sim->gWebDietLeafDown != 0) return;
            c->sim->gWebDietLeafDown = 1;
            c->sim->gWebDietAllDown = 0;
            c->sim->gWebDietMeatDown = 0;
            proc_redraw(c);
            break;
        case 0x1a0c: /* diet meat */
            c->r.handled = true;
            proc_tutor(c, 0x52e);
            if (c->sim->gWebDietMeatDown != 0) return;
            c->sim->gWebDietMeatDown = 1;
            c->sim->gWebDietAllDown = 0;
            c->sim->gWebDietLeafDown = 0;
            proc_redraw(c);
            break;
        case 0x1a29: c->r.handled = true; proc_census_menu(c, 2); break;
        case 0x1a2a:
            c->r.handled = true;
            proc_help(c, 0x456);
            break;
        case 0x1a2e: c->r.handled = true; proc_open(c, 1); break;
        case 0x1a2f: c->r.handled = true; proc_open(c, 3); break;
        default: break;
    }
}

static void proc_history(ProcCtx *c) {
    const int obj = c->ev->object_id;
    switch (obj) {
        case 0x1c02: { /* scroll down 11 [V, quirk preserved] */
            c->r.handled = true;
            int count = 0;
            if (c->st->history_events)
                for (int i = 0; i < CENSUS_HISTORY_ENTRIES; ++i)
                    if (c->st->history_events[i] != 0) ++count;
            const int old = c->st->history_scroll;
            if (old + 0xb < count) {
                c->st->history_scroll = old + 0xb;
                const int tail = 0xbd - old;
                if (tail < 0x16)
                    c->st->history_scroll += tail - 0x16;
            }
            c->st->history_selected_line = -1;
            c->r.tile_id = 0x22c;
            proc_redraw(c);
            break;
        }
        case 0x1c03: /* scroll up 11 */
            c->r.handled = true;
            c->st->history_scroll -= 0xb;
            if (c->st->history_scroll < 0) c->st->history_scroll = 0;
            c->st->history_selected_line = -1;
            c->r.tile_id = 0x22c;
            proc_redraw(c);
            break;
        case 0x1c04: /* top */
            c->r.handled = true;
            c->st->history_scroll = 0;
            c->st->history_selected_line = -1;
            c->r.tile_id = 0x22c;
            proc_redraw(c);
            break;
        case 0x1c05: c->r.handled = true; proc_census_menu(c, 5); break;
        case 0x1c06:
            c->r.handled = true;
            proc_tutor(c, 0x536);
            proc_help(c, 0x451);
            break;
        case 0x1c08: { /* click text: select line [V] */
            c->r.handled = true;
            const int top = c->ev->has_object_rect
                                ? c->ev->object_rect.top
                                : 0;
            const int line = (c->ev->y - top - 0x10) / 10;
            c->st->history_selected_line = line;
            if (line >= 0 && line < CENSUS_HISTORY_ROWS)
                c->r.tile_id = census_history_species_tile_id(
                    c->st->history_species_by_line[line]);
            else
                c->r.tile_id = 0x22c;
            break;
        }
        case 0x1c0c: c->r.handled = true; proc_open(c, 4); break;
        case 0x1c0d: c->r.handled = true; proc_open(c, 6); break;
        default: break;
    }
}

CensusProcResult census_proc_handle(CensusWindowKind kind,
                                    CensusProcState *state,
                                    const CensusProcEvent *event,
                                    const CensusProcHooks *hooks) {
    CensusProcResult result;
    CensusProcResult_init(&result);
    if (!state || !state->sim || !event) return result;
    ProcCtx c;
    c.kind = kind;
    c.st = state;
    c.sim = state->sim;
    c.ev = event;
    c.hooks = hooks;
    CensusProcResult_init(&c.r);
    switch (kind) {
        case CensusWindow_Graph: proc_graph(&c); break;
        case CensusWindow_Diversity: proc_diversity(&c); break;
        case CensusWindow_Evaluation: proc_evaluation(&c); break;
        case CensusWindow_GenePool: proc_genepool(&c); break;
        case CensusWindow_Attractor: proc_attractor(&c); break;
        case CensusWindow_Mortality: proc_mortality(&c); break;
        case CensusWindow_Population: proc_population(&c); break;
        case CensusWindow_FoodWeb: proc_foodweb(&c); break;
        case CensusWindow_History: proc_history(&c); break;
        default: break;
    }
    return c.r;
}

/* ---- Deferred popup resume (session 13) ---------------------------- */
typedef struct {
    CensusPopupState popup;
} PopupResumeCtx;
static void resume_menu(void *ctx, int resource, int *sel) {
    (void)resource;
    *sel = ((PopupResumeCtx *)ctx)->popup.sel;
}
static void resume_species(void *ctx, bool all_enable, int *species,
                           bool *animal, bool *all) {
    (void)all_enable;
    const CensusPopupState *p = &((PopupResumeCtx *)ctx)->popup;
    *species = p->species;
    *animal = p->animal_down;
    *all = p->all_down;
}
static int resume_census_menu(void *ctx, int current) {
    (void)current;
    return ((PopupResumeCtx *)ctx)->popup.sel;
}

CensusProcResult census_popup_resume(CensusProcState *state,
                                     const CensusProcHooks *hooks) {
    CensusProcResult result;
    CensusProcResult_init(&result);
    if (!state || !state->popup.pending_valid ||
        !state->popup.finished)
        return result;
    PopupResumeCtx ctx;
    ctx.popup = state->popup;
    const CensusWindowKind kind = state->popup.pending_window;
    const CensusProcEvent event = state->popup.pending_event;
    /* Clear pending first so the re-dispatch cannot recurse
     * into this popup; a new popup begun by the continuation
     * (none in the current bodies) would replace it. */
    state->popup.pending_valid = false;
    state->popup.open = false;
    CensusProcHooks resumed;
    if (hooks) resumed = *hooks;
    else CensusProcHooks_init(&resumed);
    resumed.menu_popup.fn = resume_menu;
    resumed.menu_popup.ctx = &ctx;
    resumed.species_popup.fn = resume_species;
    resumed.species_popup.ctx = &ctx;
    if (ctx.popup.kind == CensusPopup_CensusMenu) {
        resumed.census_menu.fn = resume_census_menu;
        resumed.census_menu.ctx = &ctx;
    }
    return census_proc_handle(kind, state, &event, &resumed);
}
