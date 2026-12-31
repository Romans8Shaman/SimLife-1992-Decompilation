/* Session-9 slice D tests: BioLab/SpeciesLab/census panel drawing,
 * graph data->drawing, edit tiles and non-terrain edit tools.
 * Synthetic checks always run; with argv[1] = user-supplied
 * SIMLIFE dir (or disc root containing SIMLIFE/) the real panel
 * windows are composited and counted (aggregates + checksums
 * only -- no asset text is asserted or printed). */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ui_panels.h"

static int checks = 0, failures = 0;
#define CHECK(cond) do { ++checks; if (!(cond)) { ++failures; \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); } } while (0)

static size_t count_color(const Framebuffer *fb, uint8_t color) {
    size_t n = 0;
    for (size_t i = 0; i < fb->pixels.size; ++i)
        if (fb->pixels.data[i] == color) ++n;
    return n;
}
static uint8_t pixel(const Framebuffer *fb, int x, int y) {
    uint8_t v = 0xff;
    Framebuffer_get_pixel(fb, x, y, &v);
    return v;
}

static bool fill_tile(void *ctx, int tile_id, Framebuffer *fb, int x,
                      int y) {
    int *calls = ctx;
    (*calls)++;
    Framebuffer_fill_rect(fb, x, y, 16, 16, (uint8_t)(tile_id & 0xf));
    return true;
}

/* ---- Graph / census pure + drawing --------------------------------- */
static void test_graph(void) {
    uint32_t a[50] = {0}, b[50] = {0};
    for (int i = 0; i < 50; ++i) {
        a[i] = (uint32_t)(i * 2);
        b[i] = (uint32_t)(100 - i);
    }
    GraphSeries series[4];
    for (int i = 0; i < 4; ++i) {
        GraphSeries_init(&series[i]);
        series[i].color = kCensusGraphColors[i];
    }
    series[0].values = a; series[0].count = 50;
    series[1].values = b; series[1].count = 50;
    series[2].values = a; series[2].count = 50;
    series[2].visible = false;
    CHECK(graph_series_max(series, 4) == 100);

    Framebuffer fb;
    Framebuffer_init(&fb, 220, 140, 8);
    PanelStats stats;
    PanelStats_init(&stats);
    const RectI rect = RectI_make(10, 10, 209, 129);
    const int points = draw_census_graph(&fb, rect, series, 4, 0, &stats);
    CHECK(points == 100);
    CHECK(stats.graph_series == 2);
    CHECK(stats.graph_points == 100);
    CHECK(pixel(&fb, 10, 10) == 0);            /* outline */
    CHECK(pixel(&fb, 11, 10 + 119 / 5) == 7);  /* grid line */
    CHECK(count_color(&fb, 1) > 20);           /* series 0 */
    CHECK(count_color(&fb, 4) > 20);           /* series 1 */
    CHECK(count_color(&fb, 2) == 0);           /* hidden series */
    Framebuffer fb2;
    Framebuffer_init(&fb2, 220, 140, 8);
    draw_census_graph(&fb2, rect, series, 4, 0, NULL);
    CHECK(Framebuffer_checksum(&fb) == Framebuffer_checksum(&fb2));
    printf("graph checksum %016llx\n",
           (unsigned long long)Framebuffer_checksum(&fb));
    Framebuffer_free(&fb);
    Framebuffer_free(&fb2);

    /* Biomass ring accumulation + wrap. */
    uint32_t total = 0, selected = 0;
    CHECK(census_biomass_accumulate(a, 0, 0, true, &selected, &total));
    CHECK(selected == 2 && total == 2);        /* slot 1 */
    CHECK(census_biomass_accumulate(a, 48, 1, false, NULL, &total));
    CHECK(total == 2);                         /* slot 0 */
    CHECK(census_biomass_accumulate(a, 49, 0, true, &selected, &total));
    CHECK(selected == 0 && total == 2);        /* wraps to slot 0 */
    CHECK(!census_biomass_accumulate(NULL, 0, 0, false, NULL, &total));
    CHECK(!census_biomass_accumulate(a, -5, 0, false, NULL, &total));
}

static void test_pop_diversity_allele(void) {
    CHECK(pop_color_level(0) == 0);
    CHECK(pop_color_level(1) == 1);
    CHECK(pop_color_level(2) == 2);
    CHECK(pop_color_level(5) == 2);
    CHECK(pop_color_level(6) == 3);
    CHECK(pop_color_level(11) == 4);
    CHECK(pop_color_level(21) == 5);
    CHECK(pop_color_level(41) == 6);
    CHECK(pop_color_level(81) == 7);
    CHECK(pop_color_level(100000) == 7);
    CHECK(pop_level_color(2) == 0xb);
    CHECK(pop_level_color(7) == 0xc);

    Framebuffer fb;
    Framebuffer_init(&fb, 400, 300, 8);
    PanelStats stats;
    PanelStats_init(&stats);
    uint32_t counts[64];
    for (int i = 0; i < 64; ++i) counts[i] = (uint32_t)(i * 3);
    draw_diversity_legend(&fb, RectI_make(0, 0, 20, 140), &stats);
    draw_diversity_grid(&fb, RectI_make(40, 0, 200, 140), counts, 24,
                        true, &stats);
    draw_diversity_grid(&fb, RectI_make(40, 150, 240, 290), counts, 64,
                        false, &stats);
    CHECK(stats.pop_cells == 7 + 24 + 64);
    CHECK(count_color(&fb, 0xc) > 0);
    printf("diversity checksum %016llx\n",
           (unsigned long long)Framebuffer_checksum(&fb));
    Framebuffer_free(&fb);

    CHECK(allele_bar_width(0, 100) == 0);
    CHECK(allele_bar_width(50, 100) == 32);
    CHECK(allele_bar_width(100, 100) == 64);
    CHECK(allele_bar_width(1, 10000) == 1);
    CHECK(allele_bar_width(5, 0) == 0);

    Framebuffer_init(&fb, 120, 120, 8);
    PanelStats_init(&stats);
    RectI rects[6];
    const uint32_t acounts[6] = {100, 50, 25, 0, 1, 10};
    const bool present[6] = {true, false, true, false, false, false};
    for (int i = 0; i < 6; ++i)
        rects[i] = RectI_make(5, 5 + i * 18, 75, 5 + i * 18 + 12);
    CHECK(draw_allele_bars(&fb, rects, acounts, 100, present, &stats) ==
          5);
    CHECK(stats.allele_bars == 6 && stats.allele_present == 2);
    CHECK(pixel(&fb, 6, 6) == 0xb);    /* full bar fill */
    CHECK(pixel(&fb, 5 + 32, 5 + 18 + 1) == 0xb);
    CHECK(pixel(&fb, 5 + 40, 5 + 18 + 6) == 8); /* past half bar */
    printf("allele checksum %016llx\n",
           (unsigned long long)Framebuffer_checksum(&fb));
    Framebuffer_free(&fb);
}

/* ---- BioLab / SpeciesLab -------------------------------------------- */
static void test_biolab(void) {
    CHECK(biolab_main_tile_id(false, 3, false) == 5);
    CHECK(biolab_main_tile_id(true, 3, false) == 6);
    CHECK(biolab_main_tile_id(false, 3, true) == (3 + 0x40) * 4);
    CHECK(biolab_main_tile_id(true, 3, true) == 3 * 4 + 0x302);
    CHECK(species_lab_part_tile_id(true, 2, 0) == (2 + 0xc0) * 4);
    CHECK(species_lab_part_tile_id(true, 2, 1) == 2 * 4 + 0x302);
    CHECK(species_lab_part_tile_id(false, 2, 2) == 2 * 4 + 0x101);
    CHECK(species_lab_part_tile_id(false, 2, 3) == 2 * 4 + 0x103);

    BioLabState state;
    BioLabState_init(&state);
    state.species_index = 5;
    state.species_present[5] = true;
    state.species_present[0] = true;
    state.selected_color = 9;

    Framebuffer fb;
    Framebuffer_init(&fb, 200, 300, 8);
    PanelStats stats;
    PanelStats_init(&stats);
    int tile_calls = 0;
    PanelTileHook hook;
    PanelTileHook_init(&hook);
    hook.fn = fill_tile;
    hook.ctx = &tile_calls;
    CHECK(draw_icon_grid(&fb, 10, 10, &state, &hook, &stats) == 32);
    CHECK(stats.icon_cells == 32 && stats.tiles_drawn == 32);
    CHECK(tile_calls == 32);
    /* Selected species 5 = row1 col1, outline colour 0xd. */
    CHECK(pixel(&fb, 10 + 1 + 18, 10 + 1 + 18) == 0xd);
    CHECK(icon_grid_hit(10, 10, 10 + 2 + 18 + 3, 10 + 2 + 18 + 3) == 5);
    CHECK(icon_grid_hit(10, 10, 0, 0) == -1);
    CHECK(icon_grid_hit(10, 10, 10 + 4 * 18 + 5, 20) == -1);

    draw_species_color_grid(&fb, RectI_make(100, 10, 131, 137), 9,
                            &stats);
    CHECK(stats.color_cells == 16);
    CHECK(species_color_grid_hit(RectI_make(100, 10, 131, 137), 100 + 17,
                                 10 + 17) == 9);
    CHECK(species_color_grid_hit(RectI_make(100, 10, 131, 137), 99, 10) ==
          -1);
    printf("biolab checksum %016llx\n",
           (unsigned long long)Framebuffer_checksum(&fb));
    Framebuffer_free(&fb);

    /* Placeholder tiles without a hook. */
    Framebuffer_init(&fb, 100, 160, 8);
    PanelStats_init(&stats);
    draw_icon_grid(&fb, 0, 0, &state, NULL, &stats);
    CHECK(stats.tiles_placeholder == 32);
    Framebuffer_free(&fb);

    /* Synthetic clicks. */
    CHECK(biolab_handle_click(&state, 10, 10, 13, 13) ==
          PanelAction_SpeciesSelected);
    CHECK(state.species_index == 0);
    CHECK(biolab_handle_click(&state, 10, 10, 13 + 18, 13) ==
          PanelAction_SpeciesSelected); /* absent: clears (8:0x5931) */
    CHECK(state.species_index == -1);
    const RectI parts[4] = {RectI_make(0, 0, 17, 17),
                            RectI_make(20, 0, 37, 17),
                            RectI_make(40, 0, 57, 17),
                            RectI_make(60, 0, 77, 17)};
    CHECK(species_lab_handle_click(&state, parts,
                                   RectI_make(100, 10, 131, 137), 45, 5) ==
          PanelAction_PartSelected);
    CHECK(state.selected_part == 2);
    CHECK(species_lab_handle_click(&state, parts,
                                   RectI_make(100, 10, 131, 137), 117,
                                   27) == PanelAction_ColorSelected);
    CHECK(state.selected_color == 9);
}

/* ---- Edit tiles + tools ---------------------------------------------- */
static uint8_t cell_lo_buf[64], pres_buf[64], animal_buf[64],
    plant_buf[64];
static EditLayers make_layers(void) {
    memset(cell_lo_buf, 0, sizeof cell_lo_buf);
    memset(pres_buf, 0x08, sizeof pres_buf); /* altitude 1 */
    memset(animal_buf, 0, sizeof animal_buf);
    memset(plant_buf, 0, sizeof plant_buf);
    EditLayers layers;
    EditLayers_init(&layers);
    layers.cell_lo = (SlByteSpan){cell_lo_buf, sizeof cell_lo_buf};
    layers.pres = (SlByteSpan){pres_buf, sizeof pres_buf};
    layers.animal_cell = (SlByteSpan){animal_buf, sizeof animal_buf};
    layers.plant_cell = (SlByteSpan){plant_buf, sizeof plant_buf};
    layers.cols = 8;
    layers.rows = 8;
    return layers;
}

static void test_edit_tools(void) {
    EditLayers layers = make_layers();
    EditToolGates gates;
    EditToolGates_init(&gates);
    RectI dirty;
    RectI_init(&dirty);

    CHECK(edit_tool_artifact_type(0x17) == 1);
    CHECK(edit_tool_artifact_type(0x1b) == 2);
    CHECK(edit_tool_artifact_type(0x19) == 3);
    CHECK(edit_tool_artifact_type(0x18) == 4);
    CHECK(edit_tool_artifact_type(0x16) == 0);

    /* Water paint then erase (mode from starting cell). */
    CHECK(apply_edit_tool_once(0x16, &layers, 2, 2, &gates, &dirty) ==
          EditApply_Applied);
    CHECK((cell_lo_buf[2 * 8 + 2] & 0xc0) == 0xc0);
    CHECK(pres_buf[2 * 8 + 2] == 0x08);
    CHECK(dirty.left == 1 && dirty.top == 1 && dirty.right == 3 &&
          dirty.bottom == 3);
    pres_buf[2 * 8 + 2] = 0x79; /* artifact+altitude preserved bits */
    CHECK(apply_edit_tool_once(0x16, &layers, 2, 2, &gates, NULL) ==
          EditApply_Erased);
    CHECK((cell_lo_buf[2 * 8 + 2] & 0xc0) == 0);
    CHECK(pres_buf[2 * 8 + 2] == 0x79);
    pres_buf[2 * 8 + 2] = 0x08;

    /* Artifact paint, blocked cells, erase stroke drag. */
    CHECK(apply_edit_tool_once(0x17, &layers, 3, 3, &gates, NULL) ==
          EditApply_Applied);
    CHECK((pres_buf[3 * 8 + 3] & 7) == 1);
    EditStroke stroke;
    EditStroke_init(&stroke);
    CHECK(begin_edit_stroke(0x17, &layers, 3, 3, &gates, &stroke) ==
          EditApply_Applied);
    CHECK(stroke.erase_mode);
    CHECK(apply_edit_stroke(&stroke, &layers, 3, 3, NULL) ==
          EditApply_Erased);
    CHECK((pres_buf[3 * 8 + 3] & 7) == 0);
    CHECK(apply_edit_stroke(&stroke, &layers, 4, 3, NULL) ==
          EditApply_Blocked); /* no rock there */
    animal_buf[4 * 8 + 4] = 0x80;
    CHECK(apply_edit_tool_once(0x1b, &layers, 4, 4, &gates, NULL) ==
          EditApply_Blocked); /* orgot present */
    plant_buf[5 * 8 + 5] = 0x80;
    CHECK(apply_edit_tool_once(0x19, &layers, 5, 5, &gates, NULL) ==
          EditApply_Blocked);
    CHECK(apply_edit_tool_once(0x18, &layers, 6, 6, &gates, NULL) ==
          EditApply_Applied);
    CHECK((pres_buf[6 * 8 + 6] & 7) == 4);
    CHECK(apply_edit_tool_once(0x17, &layers, 6, 6, &gates, NULL) ==
          EditApply_Blocked); /* other artifact present */

    /* Gates, bounds, non-edit tools. */
    gates.rocks = false;
    CHECK(apply_edit_tool_once(0x17, &layers, 0, 0, &gates, NULL) ==
          EditApply_GateOff);
    gates.rocks = true;
    CHECK(apply_edit_tool_once(0x17, &layers, -1, 0, &gates, NULL) ==
          EditApply_OutOfBounds);
    CHECK(apply_edit_tool_once(0x7d1, &layers, 0, 0, &gates, NULL) ==
          EditApply_NotEditTool);
    CHECK(apply_edit_tool_once(1, &layers, 0, 0, &gates, NULL) ==
          EditApply_NeedsOrgot);

    /* Bio squirt gate + hook. */
    OrgotAddHook hook;
    OrgotAddHook_init(&hook);
    CHECK(squirt_orgot_cell(&layers, 1, 1, 1, true, &hook, NULL) ==
          EditApply_NeedsOrgot);
    CHECK(squirt_orgot_cell(&layers, 6, 6, 1, true, &hook, NULL) ==
          EditApply_Blocked); /* artifact */
    CHECK(squirt_orgot_cell(&layers, 4, 4, 1, true, &hook, NULL) ==
          EditApply_Blocked); /* animal present */
    CHECK(squirt_orgot_cell(&layers, 1, 1, 1, false, &hook, NULL) ==
          EditApply_Blocked); /* no species */
}

static bool add_orgot(void *ctx, int kind, int cx, int cy) {
    int *calls = ctx;
    (*calls)++;
    (void)kind; (void)cx; (void)cy;
    return true;
}

static void test_edit_tiles(void) {
    EditLayers layers = make_layers();
    pres_buf[1 * 8 + 1] |= 1;    /* walls */
    animal_buf[2 * 8 + 2] = 0x80;
    cell_lo_buf[3 * 8 + 3] = 0xc0; /* wet */
    int calls = 0;
    OrgotAddHook hook;
    OrgotAddHook_init(&hook);
    hook.fn = add_orgot;
    hook.ctx = &calls;
    RectI dirty;
    CHECK(squirt_orgot_cell(&layers, 0, 0, 2, true, &hook, &dirty) ==
          EditApply_Applied);
    CHECK(calls == 1 && dirty.left == 0 && dirty.right == 1);

    Framebuffer fb;
    Framebuffer_init(&fb, 128, 128, 8);
    PanelStats stats;
    PanelStats_init(&stats);
    CHECK(draw_edit_tiles(&fb, RectI_make(0, 0, 127, 127), 0, 0, &layers,
                          NULL, &stats) == 64);
    CHECK(stats.edit_cells == 64);
    CHECK(pixel(&fb, 16 + 2, 16 + 2) == 7);  /* walls marker */
    CHECK(pixel(&fb, 32 + 7, 32 + 7) == 0xf); /* orgot marker */
    CHECK(pixel(&fb, 48 + 1, 48 + 1) == 4);  /* wet fallback: blue (s36; was maroon 1) */
    Framebuffer fb2;
    Framebuffer_init(&fb2, 128, 128, 8);
    draw_edit_tiles(&fb2, RectI_make(0, 0, 127, 127), 0, 0, &layers,
                    NULL, NULL);
    CHECK(Framebuffer_checksum(&fb) == Framebuffer_checksum(&fb2));
    printf("edit tiles checksum %016llx\n",
           (unsigned long long)Framebuffer_checksum(&fb));
    Framebuffer_free(&fb);
    Framebuffer_free(&fb2);
}

/* ---- Disc composites (optional) --------------------------------------- */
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
    CHECK(parse_wingalf_windows(
        sl_const_byte_span(dat.data, dat.size),
        sl_const_byte_span(ndx.data, ndx.size), &windows, &error));
    recalc_windows(&windows, true);
    CHECK(windows.windows.size == 56);

    WingalfArchive archive;
    WingalfArchive_init(&archive);
    SlBytes dat_copy;
    sl_bytes_init(&dat_copy);
    sl_bytes_append(&dat_copy, dat.data, dat.size);
    CHECK(parse_wingalf_archive(
        &dat_copy, sl_const_byte_span(ndx.data, ndx.size), &archive,
        &error));

    DrawContext ctx;
    DrawContext_init(&ctx);
    ctx.archive = &archive;
    parse_win_colors(&archive, true, &ctx.colors);
    char font_dir[1024];
    if (sl_path_join(font_dir, sizeof font_dir, dir, "WINGALF.DAT")) {
        /* Fonts sit beside WINGALF; strip the file name. */
        char *slash = strrchr(font_dir, '/');
        if (slash) *slash = '\0';
        load_ui_fonts(font_dir, &ctx.fonts);
    }

    BioLabState state;
    BioLabState_init(&state);
    state.species_index = 3;
    for (int i = 0; i < 32; i += 2) state.species_present[i] = true;
    state.species_present[3] = true;

    uint32_t series_a[50], series_b[50];
    for (int i = 0; i < 50; ++i) {
        series_a[i] = (uint32_t)(i * i);
        series_b[i] = (uint32_t)(2500 - i * i);
    }
    GraphSeries series[2];
    for (int i = 0; i < 2; ++i) {
        GraphSeries_init(&series[i]);
        series[i].color = kCensusGraphColors[i];
        series[i].count = 50;
    }
    series[0].values = series_a;
    series[1].values = series_b;
    uint32_t counts[64];
    for (int i = 0; i < 64; ++i) counts[i] = (uint32_t)(i * 2);

    EditLayers layers = make_layers();

    const struct {
        int window;
        const char *name;
    } panels[] = {{12, "biolab"}, {13, "specieslab"}, {20, "graph"},
                  {17, "diversity"}, {19, "climatelab"}, {0, "edit"}};
    for (size_t p = 0; p < sizeof panels / sizeof panels[0]; ++p) {
        const WindowDef *w =
            WingalfWindows_find(&windows, panels[p].window);
        CHECK(w != NULL);
        if (!w) continue;
        uint64_t first_checksum = 0;
        for (int run = 0; run < 2; ++run) {
            Framebuffer fb;
            Framebuffer_init(&fb, 1024, 768, 8);
            DrawStats draw_stats;
            DrawStats_init(&draw_stats);
            PanelStats stats;
            PanelStats_init(&stats);
            HitRectVec hits;
            HitRectVec_init(&hits);
            switch (panels[p].window) {
                case 12:
                    draw_biolab_window(&fb, &ctx, w, 0, 0, &state, NULL,
                                       &draw_stats, &stats, &hits);
                    break;
                case 13:
                    draw_species_lab_window(&fb, &ctx, w, 0, 0, &state,
                                            NULL, &draw_stats, &stats,
                                            &hits);
                    break;
                case 20:
                    draw_census_graph_window(&fb, &ctx, w, 0, 0, series,
                                             2, 0, &draw_stats, &stats,
                                             &hits);
                    break;
                case 17:
                    draw_census_diversity_window(
                        &fb, &ctx, w, 0, 0, counts, 64, false,
                        &draw_stats, &stats, &hits);
                    break;
                case 19:
                    {
                        const ClimateLabPattern pattern = {
                            {200, 128, 64}, {0x00, 0x40, 0x80}};
                        draw_climate_lab_window(
                            &fb, &ctx, w, 0, 0, NULL, &pattern,
                            &draw_stats, &stats, &hits);
                    }
                    break;
                default:
                    draw_edit_window(&fb, &ctx, w, 0, 0, 0, 0, &layers,
                                     NULL, &draw_stats, &stats, &hits);
                    break;
            }
            if (run == 0) {
                first_checksum = Framebuffer_checksum(&fb);
                size_t nonbg = fb.pixels.size - count_color(&fb, 8);
                printf("disc panel %s win %d objects %zu overlaid %d "
                       "hits %zu nonbg %zu checksum %016llx\n",
                       panels[p].name, panels[p].window,
                       w->objects.size, stats.objects_overlaid, hits.size,
                       nonbg, (unsigned long long)first_checksum);
                CHECK(stats.objects_overlaid > 0);
                CHECK(hits.size > 0);
                CHECK(nonbg > 1000);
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
    test_graph();
    test_pop_diversity_allele();
    test_biolab();
    test_edit_tools();
    test_edit_tiles();
    if (argc > 1) test_disc(argv[1]);
    printf("ui_panels_test: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
