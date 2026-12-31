/* Session 30 item 5: chrome pixels / contact-sheet audit.
 *
 * Regressions for defects seen by rendering every surface
 * (real data + no data) and looking at the contact sheets:
 *  - SpeciesLab icon-editor canvas showed the magenta (13)
 *    transparent key raw; the opaque tile path
 *    (_gr_FastMaskTileNoMask) maps magenta to white (15).
 *  - Authored-only panels opened with no WINGALF data drew
 *    nothing (invisible but open, draw_failures++).  Every
 *    panel must now draw a visible framed fallback naming
 *    the panel and the missing data, and Esc must close it.
 *  - Mortality axis outlines were drawn over the species
 *    icon grid where the authored rects overlap.
 *  - Help footer text overflowed its clip rect (disc arm:
 *    MVB footer must end inside the page).
 *  - Disc arm: every tool cursor 0x3e9..0x3fd + HELPCURSOR
 *    decodes from the EXE with an in-bounds hotspot and a
 *    non-empty XOR mask.
 * argv[1] = disc dir (optional). */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_compat.h"
#include "census_graph.h"
#include "help_viewer.h"
#include "main_loop.h"
#include "render.h"
#include "shim/win16_shim.h"
#include "sound.h"
#include "ui_panels.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...) do { ++g_checks; if (!(cond)) { \
    ++g_failures; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint8_t px(const Framebuffer *fb, int x, int y) {
    uint8_t v = 0;
    Framebuffer_get_pixel(fb, x, y, &v);
    return v;
}

/* Canvas: editor pixels are palette indices; 13 is the
 * transparent key and must render white, other colours
 * verbatim, at the same cells hit-testing uses (8px cells). */
static void test_canvas_magenta(void) {
    SpeciesLabEditor ed;
    SpeciesLabEditor_init(&ed);
    ed.selected_part = 0;
    /* Paint via the editor's own storage if reachable:
     * pixel() reads parts[selected]; seed through paint. */
    ed.selected_color = 13;
    species_lab_editor_begin_stroke(&ed);
    CHECK(species_lab_editor_paint(&ed, 0, 0), "paint magenta");
    ed.selected_color = 2;
    CHECK(species_lab_editor_paint(&ed, 1, 0), "paint green");
    Framebuffer fb;
    Framebuffer_init(&fb, 160, 160, 7);
    PanelStats stats;
    PanelStats_init(&stats);
    draw_species_lab_canvas(&fb, RectI_make(10, 10, 137, 137),
                            &ed, &stats);
    CHECK(px(&fb, 14, 14) == 15,
          "magenta key renders white, got %d", px(&fb, 14, 14));
    CHECK(px(&fb, 22, 14) == 2,
          "green cell verbatim, got %d", px(&fb, 22, 14));
    /* No magenta anywhere on the canvas. */
    int magenta = 0;
    for (int y = 10; y < 138; ++y)
        for (int x = 10; x < 138; ++x)
            if (px(&fb, x, y) == 13) ++magenta;
    CHECK(magenta == 0, "no raw magenta on canvas (%d)", magenta);
    Framebuffer_free(&fb);
}

/* Every panel, no window definitions: visible fallback,
 * no draw failure, Esc closes.  Small surface too. */
static void test_nodata_panels_visible(void) {
    SimState sim;
    memset(&sim, 0, sizeof sim);
    MemorySink sink;
    MemorySink_init(&sink, 22050, 1);
    MainLoop loop;
    MainLoop_init(&loop, &sim, MemorySink_as_sink(&sink), NULL);
    MainLoop_set_panel_windows(&loop, NULL);
    for (int p = MainPanel_BioLab; p <= MainPanel_WorldOptions;
         ++p) {
        Framebuffer fb;
        Framebuffer_init(&fb, 640, 498, 8);
        const uint64_t before = Framebuffer_checksum(&fb);
        const uint64_t fail0 = loop.panel.draw_failures;
        CHECK(MainLoop_open_panel(&loop, (MainPanel)p),
              "open %s", MainPanel_name((MainPanel)p));
        CHECK(MainLoop_draw_active_panel(&loop, &fb, NULL, NULL,
                                         NULL),
              "draw %s no-data", MainPanel_name((MainPanel)p));
        CHECK(Framebuffer_checksum(&fb) != before,
              "%s no-data draw is visible",
              MainPanel_name((MainPanel)p));
        CHECK(loop.panel.draw_failures == fail0,
              "%s no-data is not a draw failure",
              MainPanel_name((MainPanel)p));
        CHECK(MainLoop_on_panel_key(&loop, 0x1b),
              "esc consumed %s", MainPanel_name((MainPanel)p));
        CHECK(MainLoop_active_panel(&loop) == MainPanel_None,
              "esc closes %s", MainPanel_name((MainPanel)p));
        Framebuffer_free(&fb);
    }
    /* Tiny surface: fallback clamps, still visible, no crash. */
    Framebuffer fb;
    Framebuffer_init(&fb, 64, 64, 8);
    const uint64_t before = Framebuffer_checksum(&fb);
    MainLoop_open_panel(&loop, MainPanel_ClimateLab);
    CHECK(MainLoop_draw_active_panel(&loop, &fb, NULL, NULL,
                                     NULL),
          "tiny no-data draw");
    CHECK(Framebuffer_checksum(&fb) != before, "tiny visible");
    MainLoop_close_panel(&loop);
    Framebuffer_free(&fb);
    MainLoop_free(&loop);
    MemorySink_free(&sink);
}

/* Mortality (session 43 lift): axis objects 0x180a/0x180b are
 * the All Deaths chart axes, drawn only in chart mode; the
 * Who's Eating Me grid mode draws no axis outline over the
 * species grid.  Synthetic rects: grid 0,0..99,159; axes
 * 60,10..199,149. */
static void test_mortality_axis_under_grid(void) {
    WindowDef win;
    WindowDef_init(&win);
    win.index = 24; /* mortality: id = index<<8 | obj index */
    const struct { int id, l, t, r, b; } objs[] = {
        {0x180c, 0, 0, 99, 159},
        {0x180a, 60, 10, 199, 149},
        {0x180b, 60, 10, 199, 149},
    };
    for (int i = 0; i < 13; ++i) { /* pad to authored indices */
        ObjectDef pad;
        ObjectDef_init(&pad);
        pad.index = i;
        SL_VEC_PUSH(win.objects, pad);
    }
    for (size_t i = 0; i < sizeof objs / sizeof objs[0]; ++i) {
        ObjectDef o;
        ObjectDef_init(&o);
        o.index = objs[i].id & 0xff;
        o.type = 1;
        o.client_rect[0] = (int16_t)objs[i].l;
        o.client_rect[1] = (int16_t)objs[i].t;
        o.client_rect[2] = (int16_t)objs[i].r;
        o.client_rect[3] = (int16_t)objs[i].b;
        o.rect_resolved = true;
        win.objects.data[o.index] = o;
    }
    CensusSpeciesGridData data;
    CensusSpeciesGridData_init(&data);
    data.animal_mode = true;
    Framebuffer fb;
    Framebuffer_init(&fb, 220, 180, 7);
    PanelStats stats;
    PanelStats_init(&stats);
    const int drawn = draw_census_species_grid_overlay(
        &fb, &win, 0, 0, CensusWindow_Mortality, &data, NULL,
        &stats);
    CHECK(drawn == 32, "grid drawn (%d)", drawn);
    CHECK(px(&fb, 199, 80) != 0, "no axis in grid mode");
    /* Chart mode: front left + bottom axis lines drawn. */
    data.mortality_chart = true;
    Framebuffer fb2;
    Framebuffer_init(&fb2, 220, 180, 7);
    const int bars = draw_census_species_grid_overlay(
        &fb2, &win, 0, 0, CensusWindow_Mortality, &data, NULL,
        &stats);
    CHECK(bars == 30, "chart bars (%d)", bars);
    CHECK(px(&fb2, 60, 80) == 0, "front left axis drawn");
    CHECK(px(&fb2, 130, 149) == 0, "front bottom axis drawn");
    Framebuffer_free(&fb2);
    Framebuffer_free(&fb);
    WindowDef_free(&win);
}

/* Disc arm: cursors + MVB footer fit. */
static void test_disc(const char *disc) {
    if (!disc) return;
    char path[1024];
    snprintf(path, sizeof path, "%s/SIMLIFE/SIMLIFEW.EXE", disc);
    SlBytes exe;
    sl_bytes_init(&exe);
    if (sl_read_file(path, &exe)) {
        for (int num = 0x3e9; num <= 0x3fd; ++num) {
            const char *name = shim_cursor_name_for_num(num);
            CHECK(name != NULL, "cursor 0x%x named", num);
            if (!name) continue;
            int hx = -1, hy = -1;
            uint8_t and_mask[128], xor_mask[128];
            CHECK(shim_cursor_from_ne(
                      shim_byte_span(exe.data, exe.size), name,
                      &hx, &hy, and_mask, xor_mask),
                  "decode cursor %s", name);
            CHECK(hx >= 0 && hx < 32 && hy >= 0 && hy < 32,
                  "%s hotspot in bounds (%d,%d)", name, hx, hy);
            int bits = 0;
            for (int i = 0; i < 128; ++i)
                bits += xor_mask[i] != 0;
            CHECK(bits > 0, "%s XOR non-empty", name);
        }
        int hx = -1, hy = -1;
        uint8_t and_mask[128], xor_mask[128];
        CHECK(shim_cursor_from_ne(shim_byte_span(exe.data, exe.size),
                                  "HELPCURSOR", &hx, &hy, and_mask,
                                  xor_mask),
              "decode HELPCURSOR");
        CHECK(hx >= 0 && hx < 32 && hy >= 0 && hy < 32,
              "HELPCURSOR hotspot (%d,%d)", hx, hy);
    } else {
        printf("note: no EXE at %s, cursor check skipped\n", path);
    }
    sl_bytes_free(&exe);

    /* MVB footer: render the intro topic; footer band
     * y 430..449 must have no text touching the page right
     * edge (x>=592), i.e. the hint is not clipped. */
    snprintf(path, sizeof path, "%s/SIMLIFE/SIMLIFE.MVB", disc);
    SimState sim;
    memset(&sim, 0, sizeof sim);
    MemorySink sink;
    MemorySink_init(&sink, 22050, 1);
    MainLoop loop;
    MainLoop_init(&loop, &sim, MemorySink_as_sink(&sink), NULL);
    SlBytes mvb;
    sl_bytes_init(&mvb);
    const bool have_mvb = sl_read_file(path, &mvb);
    if (have_mvb &&
        MainLoop_load_help(&loop,
                           sl_const_byte_span(mvb.data, mvb.size)) &&
        MainLoop_help_open(&loop)) {
        Framebuffer fb;
        Framebuffer_init(&fb, 640, 498, 8);
        CHECK(MainLoop_draw_help_ex(&loop, &fb, NULL),
              "draw MVB intro");
        int edge = 0, ink = 0;
        for (int y = 430; y < 450; ++y)
            for (int x = 44; x < 600; ++x) {
                if (px(&fb, x, y) == 0) {
                    ++ink;
                    if (x >= 590) ++edge;
                }
            }
        CHECK(ink > 0, "footer text drawn");
        CHECK(edge == 0, "footer not clipped at right (%d)", edge);
        Framebuffer_free(&fb);
    } else {
        printf("note: MVB not loaded from %s, footer skipped\n",
               path);
    }
    sl_bytes_free(&mvb);
    MainLoop_free(&loop);
    MemorySink_free(&sink);
}

int main(int argc, char **argv) {
    test_canvas_magenta();
    test_nodata_panels_visible();
    test_mortality_axis_under_grid();
    test_disc(argc > 1 ? argv[1] : NULL);
    printf("session30_item5_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
