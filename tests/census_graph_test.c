/* Session-10 slice B tests: census overlays + graph data/labels.
 * Synthetic checks always run; with argv[1] = user-supplied
 * SIMLIFE dir (or disc root containing SIMLIFE/) the real census
 * windows (17,20,21,22,23,24,25,26,28) are composited from the
 * user's WINGALF/fonts and counted (aggregates + checksums only
 * -- no asset text is asserted or printed). */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "census_graph.h"

static int checks = 0, failures = 0;
#define CHECK(cond) do { ++checks; if (!(cond)) { ++failures; \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); } } while (0)

static size_t count_color(const Framebuffer *fb, uint8_t color) {
    size_t n = 0;
    for (size_t i = 0; i < fb->pixels.size; ++i)
        if (fb->pixels.data[i] == color) ++n;
    return n;
}

static bool fill_tile(void *ctx, int tile_id, Framebuffer *fb, int x,
                      int y) {
    int *calls = ctx;
    (*calls)++;
    Framebuffer_fill_rect(fb, x, y, 16, 16, (uint8_t)(tile_id & 0xf));
    return true;
}

/* ---- Registry / tiles ---------------------------------------------- */
static void test_registry(void) {
    const struct { CensusWindowKind kind; int index; int win; } want[] = {
        {CensusWindow_Graph, 20, 0x1400},
        {CensusWindow_Diversity, 17, 0x1100},
        {CensusWindow_Evaluation, 21, 0x1500},
        {CensusWindow_GenePool, 22, 0x1600},
        {CensusWindow_Attractor, 23, 0x1700},
        {CensusWindow_Mortality, 24, 0x1800},
        {CensusWindow_Population, 25, 0x1900},
        {CensusWindow_FoodWeb, 26, 0x1a00},
        {CensusWindow_History, 28, 0x1c00},
    };
    for (size_t i = 0; i < sizeof want / sizeof want[0]; ++i) {
        const CensusWindowInfo *info = census_window_info(want[i].kind);
        CHECK(info && info->window_index == want[i].index);
        CHECK(info && info->win_id == want[i].win);
        CensusWindowKind kind;
        CHECK(census_window_kind_for_index(want[i].index, &kind));
        CHECK(kind == want[i].kind);
    }
    CHECK(census_window_info(CensusWindow_Count) == NULL);
    CensusWindowKind kind;
    CHECK(!census_window_kind_for_index(27, &kind));
    CHECK(census_species_tile_id(true, 3) == (3 + 0x40) * 4);
    CHECK(census_species_tile_id(false, 3) == 3 * 4 + 0x302);
    CHECK(census_empty_tile_id(true) == 5);
    CHECK(census_empty_tile_id(false) == 6);
    CHECK(census_genepool_allele_object(0) == 0x163c);
    CHECK(census_genepool_allele_object(5) == 0x1641);
    CHECK(census_genepool_allele_object(6) == -1);
}

/* ---- Graph sources / accumulation ----------------------------------- */
static void test_graph_sources(void) {
    CensusGraphSource s = census_graph_stat_source(3, true);
    CHECK(s.kind == CensusGraphSource_InlineU16 && s.label_mode == 1);
    CHECK(s.proto_offset == 0x2b4);
    CHECK(census_graph_stat_source(5, true).proto_offset == 0x37c);
    CHECK(census_graph_stat_source(3, false).proto_offset == 0x188);
    CHECK(census_graph_stat_source(5, false).proto_offset == 0x250);
    s = census_graph_stat_source(6, true);
    CHECK(s.kind == CensusGraphSource_FarBytes && s.label_mode == 2);
    CHECK(s.proto_offset == 0x164);
    CHECK(census_graph_stat_source(12, true).proto_offset == 0x17c);
    CHECK(census_graph_stat_source(6, false).proto_offset == 0x148);
    CHECK(census_graph_stat_source(12, false).proto_offset == 0x160);
    s = census_graph_stat_source(13, true);
    CHECK(s.kind == CensusGraphSource_Biomass && s.label_mode == 2);
    CHECK(s.proto_offset == 0x184);
    CHECK(census_graph_stat_source(13, false).proto_offset == 0x180);
    s = census_graph_stat_source(14, true);
    CHECK(s.kind == CensusGraphSource_EcoScore && s.label_mode == 1);
    CHECK(census_graph_stat_source(1, true).kind ==
          CensusGraphSource_None);
    CHECK(census_graph_stat_source(0, true).label_mode == 3);
    CHECK(census_graph_stat_source(2, false).kind ==
          CensusGraphSource_None);

    /* Ring accumulation: counter 48 -> slots 49,0,1,... */
    uint16_t inline_data[50], population[50];
    uint8_t far_data[50];
    for (int i = 0; i < 50; ++i) {
        inline_data[i] = (uint16_t)(i + 1);
        far_data[i] = (uint8_t)(50 - i);
        population[i] = i % 2 ? 1 : 0;
    }
    uint32_t values[50] = {0};
    uint16_t counts[50] = {0};
    CHECK(census_graph_accumulate_species(
              values, counts, 48, census_graph_stat_source(3, true),
              inline_data, population) == 50);
    CHECK(values[0] == 50); /* slot 49 */
    CHECK(values[1] == 1);  /* slot 0 */
    CHECK(values[2] == 2);
    CHECK(counts[0] == 1);  /* population[49] odd */
    CHECK(counts[1] == 0);
    CHECK(census_graph_accumulate_species(
              values, counts, 48, census_graph_stat_source(6, true),
              far_data, population) == 50);
    CHECK(values[0] == 50 + 1);
    CHECK(counts[0] == 2);
    /* Averaging only for label_mode 2. */
    uint32_t avg[50];
    memcpy(avg, values, sizeof avg);
    census_graph_average_series(avg, counts, 1);
    CHECK(avg[0] == values[0]);
    census_graph_average_series(avg, counts, 2);
    CHECK(avg[0] == values[0] / 2);
    CHECK(avg[1] == values[1]); /* count 0 -> divide by 1 */
    CHECK(census_graph_accumulate_species(
              values, NULL, 0, census_graph_stat_source(14, true),
              inline_data, NULL) == 0);
    CHECK(census_graph_accumulate_species(
              values, NULL, 0, census_graph_stat_source(3, true), NULL,
              NULL) == 0);

    /* Biomass point wrap differs: counter+offset+1 past 49 wraps
     * by -50 (slot = counter+offset-0x31). */
    uint32_t series[50];
    for (int i = 0; i < 50; ++i) series[i] = (uint32_t)(i * 10);
    uint32_t total = 0, selected = 0;
    CHECK(census_graph_biomass_point(series, 0, 0, true, &selected,
                                     &total));
    CHECK(selected == 10 && total == 10);
    CHECK(census_graph_biomass_point(series, 48, 1, false, NULL, &total));
    CHECK(total == 10); /* slot 0 */
    CHECK(census_graph_biomass_point(series, 49, 0, true, &selected,
                                     &total));
    CHECK(selected == 0);
    CHECK(!census_graph_biomass_point(NULL, 0, 0, false, NULL, &total));
}

static uint32_t eco_stub(void *ctx, int index) {
    int *base = ctx;
    return (uint32_t)(*base + index);
}

static void test_graph_slots(void) {
    CensusGraphSeries slot;
    CensusGraphSeries_init(&slot);
    CHECK(slot.sel == 1 && slot.selected_species == -1);
    CHECK(!census_graph_slot_visible(&slot)); /* sel 1 = off */
    slot.sel = 3;
    CHECK(!census_graph_slot_visible(&slot)); /* no species, not all */
    slot.selected_species = 2;
    CHECK(census_graph_slot_visible(&slot));
    slot.selected_species = -1;
    slot.all_down = true;
    CHECK(census_graph_slot_visible(&slot));
    slot.all_down = false;
    slot.sel = 14;
    CHECK(census_graph_slot_visible(&slot)); /* eco always */
    CHECK(census_graph_tile_id(&slot) == 0x21a);
    slot.sel = 3;
    slot.all_down = true;
    slot.animal_down = false;
    CHECK(census_graph_tile_id(&slot) == 0x0e);
    slot.animal_down = true;
    CHECK(census_graph_tile_id(&slot) == 0x0f);
    slot.all_down = false;
    slot.selected_species = 2;
    CHECK(census_graph_tile_id(&slot) == (2 + 0x40) * 4);
    slot.animal_down = false;
    CHECK(census_graph_tile_id(&slot) == 2 * 4 + 0x302);
    slot.selected_species = -1;
    CHECK(census_graph_tile_id(&slot) == 6);
    CHECK(census_graph_slot_color(0) == 1);
    CHECK(census_graph_slot_color(1) == 4);
    CHECK(census_graph_slot_color(2) == 2);
    CHECK(census_graph_slot_color(3) == 0xb);
    CHECK(census_graph_tile_object(0) == 0x140b);
    CHECK(census_graph_species_box_object(3) == 0x140f);

    int base = 100;
    CensusEcoScoreHook hook;
    CensusEcoScoreHook_init(&hook);
    hook.fn = eco_stub;
    hook.ctx = &base;
    census_graph_fill_eco(&slot, &hook);
    CHECK(slot.label_mode == 1);
    CHECK(slot.values[0] == 100 && slot.values[49] == 149);
    census_graph_fill_eco(&slot, NULL);
    CHECK(slot.values[0] == 0);
}

/* ---- Scaling / plotter / labels ------------------------------------- */
static void test_graph_scaling(void) {
    CensusGraphSeries slots[4];
    for (int s = 0; s < 4; ++s) CensusGraphSeries_init(&slots[s]);
    const RectI rect = RectI_make(10, 10, 209, 111); /* height-2=99 */
    /* Red: mode 1, max 99. Blue: mode 2. Green: mode 1 but
     * invisible (no species) with a huge value that must not
     * raise label_max. Yellow: mode 3. */
    slots[0].sel = 3;
    slots[0].selected_species = 1;
    slots[0].label_mode = 1;
    for (int i = 0; i < 50; ++i) slots[0].values[i] = (uint32_t)(i * 2);
    slots[0].values[49] = 99;
    slots[1].sel = 6;
    slots[1].all_down = true;
    slots[1].label_mode = 2;
    slots[2].sel = 3;
    slots[2].label_mode = 1;
    slots[2].values[0] = 100000;
    slots[3].sel = 1;
    slots[3].label_mode = 3;
    slots[3].scale = 777;
    const uint32_t label_max = census_graph_compute_scales(rect, slots);
    CHECK(label_max == 99);
    CHECK(slots[1].scale == 99u << 1);
    CHECK(slots[0].scale == (99u << 9) / 99u);
    CHECK(slots[2].scale == slots[0].scale); /* mode 1 shares */
    CHECK(slots[3].scale == 777);             /* untouched */

    /* Zero max -> scale 0x200. */
    for (int i = 0; i < 50; ++i) slots[0].values[i] = 0;
    slots[2].values[0] = 0;
    CHECK(census_graph_compute_scales(rect, slots) == 0);
    CHECK(slots[0].scale == 0x200);

    /* Plotter: rescale (v*scale)>>9 truncated to u16, x/y clamps. */
    CensusGraphSeries slot;
    CensusGraphSeries_init(&slot);
    slot.sel = 3;
    slot.selected_species = 0;
    slot.scale = 512;
    for (int i = 0; i < 50; ++i) slot.values[i] = (uint32_t)i;
    CensusPoint points[50];
    uint32_t transformed[50];
    CHECK(census_graph_plot_points(rect, &slot, true, true, transformed,
                                   points) == 50);
    CHECK(transformed[10] == 10); /* (10*512)>>9 */
    CHECK(points[0].x == 11);
    CHECK(points[0].y == 111 - 0 - 1 - 1); /* clamp bottom-2 */
    CHECK(points[49].x == 209 - 2);        /* clamp right-2 */
    CHECK(points[49].y == 111 - 49 - 1);
    CHECK(census_graph_plot_points(rect, &slot, false, false, NULL,
                                   points) == 49);
    CHECK(points[10].y == 111 - 10 - 1); /* no rescale */
    slot.sel = 1;
    CHECK(census_graph_plot_points(rect, &slot, true, true, NULL,
                                   points) == 0);
    /* Overflow truncation: huge value wraps through u16. */
    slot.sel = 3;
    slot.values[0] = 0xffffffffu;
    slot.scale = 0xffffffffu;
    CHECK(census_graph_plot_points(rect, &slot, true, true, transformed,
                                   points) == 50);
    CHECK(transformed[0] ==
          ((uint32_t)(((uint64_t)0xffffffffu * 0xffffffffu) >> 9) &
           0xffffu));

    /* Labels. */
    CensusGraphLabels labels;
    const uint32_t eco[6] = {10, 20, 30, 40, 50, 60};
    census_graph_compute_labels(slots, 99, eco, &labels);
    CHECK(labels.numeric_visible && labels.eco_visible);
    CHECK(labels.intermediates_visible);
    CHECK(labels.numeric_values[0] == 0);
    CHECK(labels.numeric_values[1] == 99 * 2 / 10);
    CHECK(labels.numeric_values[2] == 99 * 4 / 10);
    CHECK(labels.numeric_values[3] == 99 * 6 / 10);
    CHECK(labels.numeric_values[4] == 99 * 8 / 10);
    CHECK(labels.numeric_values[5] == 99);
    CHECK(labels.eco_values[5] == 60);
    CHECK(census_graph_numeric_label_object(0) == 0x142c);
    CHECK(census_graph_numeric_label_object(5) == 0x142d);
    CHECK(census_graph_eco_label_object(0) == 0x1426);
    census_graph_compute_labels(slots, 4, eco, &labels);
    CHECK(labels.numeric_visible && !labels.intermediates_visible);
    for (int s = 0; s < 4; ++s) slots[s].label_mode = 3;
    census_graph_compute_labels(slots, 99, eco, &labels);
    CHECK(!labels.numeric_visible && !labels.eco_visible);
}

/* ---- History --------------------------------------------------------- */
static void test_history(void) {
    static int16_t year[200];
    static uint8_t day[200], event[200], species[200];
    memset(year, 0, sizeof year);
    memset(day, 0, sizeof day);
    memset(event, 0, sizeof event);
    memset(species, 0, sizeof species);
    /* Entries 0..2 written, next=3: newest is index 2. */
    event[0] = 0x1a; species[0] = 0x82; year[0] = 40; day[0] = 1;
    event[1] = 0x31; species[1] = 0x03; year[1] = 40; day[1] = 2;
    event[2] = 0x19; species[2] = 0xff; year[2] = 41; day[2] = 3;
    CensusHistoryView view;
    CensusHistoryView_init(&view);
    view.year = year; view.day = day; view.event = event;
    view.species = species; view.next_to_write = 3;
    CensusHistoryRow rows[CENSUS_HISTORY_ROWS];
    int n = census_history_rows(&view, rows);
    CHECK(n == 5); /* header + 3 events + end */
    CHECK(rows[0].kind == CensusHistoryRow_Header);
    CHECK(rows[0].string_index == 68);
    CHECK(rows[1].index == 2 && rows[1].event == 0x19);
    CHECK(rows[1].color == 5);
    CHECK(rows[2].index == 1 && rows[2].color == 2);
    CHECK(rows[3].index == 0 && rows[3].color == 0xd);
    CHECK(rows[4].kind == CensusHistoryRow_End);
    CHECK(rows[4].string_index == 67);
    /* Scrolled: no header. */
    view.scroll = 1;
    n = census_history_rows(&view, rows);
    CHECK(n == 3);
    CHECK(rows[0].index == 1);
    view.scroll = 0;
    /* Empty ring. */
    memset(event, 0, sizeof event);
    view.next_to_write = 0;
    n = census_history_rows(&view, rows);
    CHECK(n == 2);
    CHECK(rows[1].kind == CensusHistoryRow_End);
    /* Colours. */
    CHECK(census_history_event_color(1) == 1);
    CHECK(census_history_event_color(0x2a) == 1);
    CHECK(census_history_event_color(0x47) == 5);
    CHECK(census_history_event_color(0x1f) == 0xd);
    CHECK(census_history_event_color(0x29) == 4);
    CHECK(census_history_event_color(0x38) == 2);
    CHECK(census_history_event_color(0x60) == 0);
    /* Tiles. */
    CHECK(census_history_species_tile_id(0xff) == 0x22c);
    CHECK(census_history_species_tile_id(0xfe) == 0x22c);
    CHECK(census_history_species_tile_id(0x03) == 3 * 4 + 0x302);
    CHECK(census_history_species_tile_id(0x82) == (2 + 0x40) * 4);
    /* Message present + erase. */
    event[5] = 0x30; species[5] = 0x07;
    view.next_to_write = 6;
    CHECK(census_history_message_present(&view, 0x30, 0x07, 200));
    CHECK(census_history_message_present(&view, 0x30, 0x07, 1000));
    CHECK(!census_history_message_present(&view, 0x30, 0x07, 5));
    CHECK(!census_history_message_present(&view, 0x30, 0x87, 200));
    int next = 6;
    census_history_erase(event, &next);
    CHECK(next == 0 && event[5] == 0);
    /* Full ring cap: 200 events, rows capped at 22. */
    for (int i = 0; i < 200; ++i) {
        event[i] = 1;
        species[i] = 0xff;
    }
    view.next_to_write = 0;
    n = census_history_rows(&view, rows);
    CHECK(n == CENSUS_HISTORY_ROWS);
    CHECK(rows[1].index == 199);
}

/* ---- Food web / evaluation / proportion ------------------------------ */
static void test_foodweb_eval(void) {
    uint32_t values[32] = {0};
    bool present[32];
    for (int i = 0; i < 32; ++i) present[i] = true;
    values[3] = 100; values[7] = 300; values[9] = 300; values[1] = 50;
    present[7] = false; /* excluded despite the big value */
    CensusFoodWebRanking ranking;
    census_foodweb_rank(values, present, &ranking);
    CHECK(ranking.index[0] == 9 && ranking.value[0] == 300);
    CHECK(ranking.index[1] == 3 && ranking.value[1] == 100);
    CHECK(ranking.index[2] == 1 && ranking.value[2] == 50);
    CHECK(ranking.total == 450);
    CHECK(ranking.present == 31);
    /* Ties keep earlier index; zeros fill the tail. */
    present[7] = true;
    census_foodweb_rank(values, present, &ranking);
    CHECK(ranking.index[0] == 7 && ranking.index[1] == 9);
    CHECK(ranking.value[7] == 0);

    int16_t table[64] = {0};
    table[0] = 1; table[63] = -2;
    CHECK(census_diversity_nonzero(table, 64) == 2);
    CHECK(census_diversity_nonzero(table, 24) == 1);
    CHECK(census_diversity_nonzero(NULL, 64) == 0);
    CHECK(census_evaluation_percent_change(150, 100) == 150);
    CHECK(census_evaluation_percent_change(50, 100) == -150);
    CHECK(census_evaluation_percent_change(100, 0) == 0);
    CHECK(census_evaluation_score(0, 0, 1000, 10) == 0);
    CHECK(census_evaluation_score(24, 64, 6400, 63) > 0);
    CHECK(census_proportion_width(50, 100, 16) == 8);
    CHECK(census_proportion_width(200, 100, 16) == 16);
    CHECK(census_proportion_width(1, 0, 16) == 0);
}

/* ---- Disc composites -------------------------------------------------- */
static bool read_disc_file(const char *dir, const char *name,
                           SlBytes *out) {
    char path[1024];
    sl_bytes_init(out);
    if (sl_path_join(path, sizeof path, dir, name) &&
        sl_read_file(path, out) && out->size > 0)
        return true;
    char sub[1024];
    if (sl_path_join(sub, sizeof sub, dir, "SIMLIFE") &&
        sl_path_join(path, sizeof path, sub, name) &&
        sl_read_file(path, out) && out->size > 0)
        return true;
    return false;
}

static const char *history_string_stub(void *ctx, int string_index) {
    (void)ctx;
    (void)string_index;
    return "event text";
}
static const char *history_species_stub(void *ctx, uint8_t species) {
    (void)ctx;
    (void)species;
    return "Species";
}

static void test_disc(const char *dir) {
    SlBytes dat, ndx;
    if (!read_disc_file(dir, "WINGALF.DAT", &dat) ||
        !read_disc_file(dir, "WINGALF.NDX", &ndx)) {
        printf("disc data not found, skipping disc checks\n");
        sl_bytes_free(&dat);
        sl_bytes_free(&ndx);
        return;
    }
    WingalfWindows windows;
    WingalfWindows_init(&windows);
    SlString error;
    sl_string_init(&error);
    CHECK(parse_wingalf_windows(sl_const_byte_span(dat.data, dat.size),
                                sl_const_byte_span(ndx.data, ndx.size),
                                &windows, &error));
    recalc_windows(&windows, true);
    CHECK(windows.windows.size == 56);

    WingalfArchive archive;
    WingalfArchive_init(&archive);
    SlBytes dat_copy;
    sl_bytes_init(&dat_copy);
    sl_bytes_append(&dat_copy, dat.data, dat.size);
    CHECK(parse_wingalf_archive(&dat_copy,
                                sl_const_byte_span(ndx.data, ndx.size),
                                &archive, &error));
    DrawContext ctx;
    DrawContext_init(&ctx);
    ctx.archive = &archive;
    parse_win_colors(&archive, true, &ctx.colors);
    load_ui_fonts(dir, &ctx.fonts);
    if (UiFonts_loaded_count(&ctx.fonts) == 0) {
        char font_dir[1024];
        if (sl_path_join(font_dir, sizeof font_dir, dir, "SIMLIFE"))
            load_ui_fonts(font_dir, &ctx.fonts);
    }
    printf("disc fonts loaded %d\n", UiFonts_loaded_count(&ctx.fonts));

    /* Shared overlay data with deterministic synthetic content. */
    static int16_t year[200];
    static uint8_t day[200], event[200], species[200];
    for (int i = 0; i < 30; ++i) {
        year[i] = (int16_t)(40 + i / 10);
        day[i] = (uint8_t)(i % 28);
        event[i] = (uint8_t)(1 + i % 0x40);
        species[i] = (uint8_t)(i % 2 ? 0x80 | (i % 32) : i % 32);
    }
    uint32_t diversity[64];
    for (int i = 0; i < 64; ++i) diversity[i] = (uint32_t)(i * 2);
    CensusAttractorData attractor;
    CensusAttractorData_init(&attractor);
    attractor.valid = true;
    attractor.x_label = 100;
    attractor.y_label = 100;
    for (int i = 0; i < CENSUS_ATTRACTOR_POINTS; ++i) {
        attractor.x[i] = (uint32_t)(i * 2);
        attractor.y[i] = (uint32_t)((i * 7) % 100);
    }

    const CensusWindowKind kinds[] = {
        CensusWindow_Graph, CensusWindow_Diversity,
        CensusWindow_Evaluation, CensusWindow_GenePool,
        CensusWindow_Attractor, CensusWindow_Mortality,
        CensusWindow_Population, CensusWindow_FoodWeb,
        CensusWindow_History,
    };
    for (size_t k = 0; k < sizeof kinds / sizeof kinds[0]; ++k) {
        const CensusWindowInfo *info = census_window_info(kinds[k]);
        const WindowDef *w =
            WingalfWindows_find(&windows, info->window_index);
        CHECK(w != NULL);
        if (!w) continue;
        uint64_t first_checksum = 0;
        for (int run = 0; run < 2; ++run) {
            CensusOverlayData data;
            CensusOverlayData_init(&data);
            int tile_calls = 0;
            PanelTileHook hook;
            PanelTileHook_init(&hook);
            hook.fn = fill_tile;
            hook.ctx = &tile_calls;
            data.tile_hook = &hook;
            /* Graph slots: red numeric, blue averaged, green eco,
             * yellow biomass-labelled. */
            data.graph_slots[0].sel = 3;
            data.graph_slots[0].selected_species = 1;
            data.graph_slots[0].label_mode = 1;
            data.graph_slots[1].sel = 6;
            data.graph_slots[1].all_down = true;
            data.graph_slots[1].label_mode = 2;
            data.graph_slots[2].sel = 14;
            data.graph_slots[2].label_mode = 1;
            data.graph_slots[3].sel = 13;
            data.graph_slots[3].all_down = true;
            data.graph_slots[3].animal_down = true;
            data.graph_slots[3].label_mode = 2;
            for (int s = 0; s < 4; ++s)
                for (int i = 0; i < 50; ++i)
                    data.graph_slots[s].values[i] =
                        (uint32_t)((i * (s + 3)) % 97);
            for (int i = 0; i < 6; ++i)
                data.eco_label_values[i] = (uint32_t)(100 + i * 10);
            data.history.year = year;
            data.history.day = day;
            data.history.event = event;
            data.history.species = species;
            data.history.next_to_write = 30;
            data.history.selected_line = 1;
            data.history_strings.fn = history_string_stub;
            data.history_species.fn = history_species_stub;
            uint32_t fw_values[32] = {0};
            bool fw_present[32];
            for (int i = 0; i < 32; ++i) {
                fw_values[i] = (uint32_t)((i * 37) % 500);
                fw_present[i] = i % 5 != 0;
            }
            census_foodweb_rank(fw_values, fw_present, &data.foodweb);
            data.foodweb_tile_id = census_species_tile_id(true, 2);
            data.genepool_tile_id = census_species_tile_id(false, 1);
            const uint32_t allele[6] = {100, 50, 25, 0, 1, 10};
            memcpy(data.allele_counts, allele, sizeof allele);
            data.allele_total = 100;
            data.allele_present[0] = true;
            data.allele_present[2] = true;
            data.attractor_tile_x = census_species_tile_id(true, 1);
            data.attractor_tile_y = census_species_tile_id(false, 2);
            data.attractor = attractor;
            data.species_grid.animal_mode = kinds[k] == CensusWindow_Population;
            data.species_grid.selected_species = 3;
            for (int i = 0; i < 32; ++i) {
                data.species_grid.present[i] = i % 3 != 0;
                data.species_grid.value[i] = (uint32_t)(i * 3);
                data.species_grid.total[i] = 100;
            }
            data.evaluation.animal_diversity = 18;
            data.evaluation.plant_diversity = 40;
            data.evaluation.score = 12345;
            data.evaluation.percent_change = 25;
            for (int i = 0; i < 16; i += 2)
                data.evaluation.object_visible[i] = true;
            data.diversity_counts = diversity;
            data.diversity_count_count = 64;
            data.diversity_animal_mode = false;

            Framebuffer fb;
            Framebuffer_init(&fb, 1024, 768, 8);
            DrawStats draw_stats;
            DrawStats_init(&draw_stats);
            PanelStats stats;
            PanelStats_init(&stats);
            HitRectVec hits;
            HitRectVec_init(&hits);
            const int items = draw_census_overlay_window(
                &fb, &ctx, w, 0, 0, kinds[k], &data, &draw_stats, &stats,
                &hits);
            if (run == 0) {
                first_checksum = Framebuffer_checksum(&fb);
                const size_t nonbg = fb.pixels.size - count_color(&fb, 8);
                printf("disc census win %d kind %d objects %zu items %d "
                       "overlaid %d hits %zu nonbg %zu checksum %016llx\n",
                       info->window_index, (int)kinds[k],
                       w->objects.size, items, stats.objects_overlaid,
                       hits.size, nonbg,
                       (unsigned long long)first_checksum);
                CHECK(items > 0);
                CHECK(stats.objects_overlaid > 0);
                CHECK(hits.size > 0);
                CHECK(nonbg > 500);
                if (info->overlay_object) {
                    RectI r;
                    CHECK(census_object_rect(w, info->overlay_object, 0, 0,
                                             &r));
                    CHECK(!RectI_empty(r));
                }
            } else {
                CHECK(Framebuffer_checksum(&fb) == first_checksum);
            }
            HitRectVec_free(&hits);
            DrawStats_free(&draw_stats);
            Framebuffer_free(&fb);
        }
    }
    DrawContext_free(&ctx);
    WingalfArchive_free(&archive);
    WingalfWindows_free(&windows);
    sl_string_free(&error);
    sl_bytes_free(&dat);
    sl_bytes_free(&ndx);
}

int main(int argc, char **argv) {
    test_registry();
    test_graph_sources();
    test_graph_slots();
    test_graph_scaling();
    test_history();
    test_foodweb_eval();
    if (argc > 1) test_disc(argv[1]);
    printf("census_graph_test: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
