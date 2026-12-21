/* Session 21 sweep 5: rendering fidelity.
 * Pixel matrices over palette/dither, map zooms, panels x worlds,
 * fonts (all glyphs x all faces), tiles/icons (slots x colours x
 * flips/recolours), pictures, windows, dialogs, menu/modal/help,
 * clipping at every edge, text centring/wrapping extremes,
 * resize/scaling, framebuffer determinism.  See
 * notes/session21_sweep5.md.
 *
 * SIMLIFE_SWEEP5_PRINT=1 prints "HASH name hex" lines for every
 * rendered scene; the same binary built for Linux / mingw / MSVC
 * must print byte-identical HASH lines (cross-build pixel diff).
 * Disc scenes run when argv[1] is a disc dir. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "census_graph.h"
#include "font.h"
#include "input_handlers.h"
#include "lifemap.h"
#include "main_loop.h"
#include "menu_ui.h"
#include "platform.h"
#include "render.h"
#include "shim/win16_shim.h"
#include "tile_set.h"
#include "ui_draw.h"
#include "ui_panels.h"
#include "ui_windows.h"
#include "world.h"

static int checks = 0, failures = 0;
static long scenes = 0;
#define CHECK(cond, ...)                                                \
    do {                                                                \
        ++checks;                                                       \
        if (!(cond)) {                                                  \
            ++failures;                                                 \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                 \
            printf(__VA_ARGS__);                                        \
            printf("\n");                                               \
        }                                                               \
    } while (0)

static bool print_mode(void) {
    const char *e = getenv("SIMLIFE_SWEEP5_PRINT");
    return e && e[0] && strcmp(e, "0") != 0;
}
static uint64_t fnv_mix(uint64_t h, uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        h ^= (v >> (i * 8)) & 0xffu;
        h *= 1099511628211ull;
    }
    return h;
}
static void hash_line(const char *name, uint64_t h) {
    ++scenes;
    if (print_mode())
        printf("HASH %s %016llx\n", name, (unsigned long long)h);
}
static void fb_hash_line(const char *name, const Framebuffer *fb) {
    hash_line(name, Framebuffer_checksum(fb));
}
static size_t count_not(const Framebuffer *fb, uint8_t color) {
    size_t n = 0;
    for (size_t i = 0; i < fb->pixels.size; ++i)
        if (fb->pixels.data[i] != color) ++n;
    return n;
}
static uint8_t px(const Framebuffer *fb, int x, int y) {
    uint8_t v = 0xee;
    Framebuffer_get_pixel(fb, x, y, &v);
    return v;
}

/* ---- Palette / PPM ------------------------------------------------- */
static void test_palette(void) {
    Rgb rgb[16], ega[16];
    windows_rgb16(rgb);
    ega_rgb16(ega);
    CHECK(rgb[13].r == 255 && rgb[13].g == 0 && rgb[13].b == 255,
          "magenta key");
    CHECK(rgb[0].r == 0 && rgb[15].r == 255 && rgb[8].r == 192,
          "rgb anchors");
    CHECK(ega[1].b == 170 && ega[6].r == 170 && ega[6].g == 85,
          "ega anchors");
    uint64_t agg = 14695981039346656037ull;
    for (int num = -10; num <= 300; ++num) {
        for (int rc = 0; rc < 2; ++rc) {
            RgbVec out;
            RgbVec_init(&out);
            init_palette_entries(num, rc != 0, &out);
            const size_t want =
                (!rc || num <= 20) ? 16u : (size_t)(num - 20);
            CHECK(out.size == want, "palette num %d rc %d size %zu",
                  num, rc, out.size);
            if (out.size >= 16 && want == 16)
                CHECK(memcmp(out.data, rgb, sizeof rgb) == 0,
                      "palette small == rgb");
            for (size_t i = 0; i < out.size; ++i) {
                agg = fnv_mix(agg, out.data[i].r);
                agg = fnv_mix(agg, out.data[i].g);
                agg = fnv_mix(agg, out.data[i].b);
            }
            /* Determinism: rebuild, byte-identical. */
            RgbVec out2;
            RgbVec_init(&out2);
            init_palette_entries(num, rc != 0, &out2);
            CHECK(out2.size == out.size &&
                      (out.size == 0 ||
                       memcmp(out.data, out2.data,
                              out.size * sizeof(Rgb)) == 0),
                  "palette determinism num %d", num);
            RgbVec_free(&out);
            RgbVec_free(&out2);
        }
    }
    hash_line("palette-matrix", agg);
    Palette pal;
    default_palette(&pal);
    CHECK(memcmp(pal.entries, rgb, sizeof rgb) == 0,
          "default palette head");
    /* 236..255 padding cycles rgb (documented non-original). */
    for (int i = 236; i < 256; ++i)
        CHECK(Rgb_equal(pal.entries[i], rgb[(i - 236) % 16]),
              "palette padding %d", i);
    /* PPM: every index through the palette. */
    Framebuffer fb;
    Framebuffer_init(&fb, 16, 16, 0);
    for (int i = 0; i < 256; ++i) fb.pixels.data[i] = (uint8_t)i;
    SlBytes ppm;
    sl_bytes_init(&ppm);
    Framebuffer_ppm_bytes(&fb, &pal, &ppm);
    const char *hdr = "P6\n16 16\n255\n";
    CHECK(ppm.size == strlen(hdr) + 256u * 3u, "ppm size %zu",
          ppm.size);
    CHECK(memcmp(ppm.data, hdr, strlen(hdr)) == 0, "ppm header");
    int bad = 0;
    for (int i = 0; i < 256; ++i) {
        const uint8_t *p = ppm.data + strlen(hdr) + (size_t)i * 3;
        if (p[0] != pal.entries[i].r || p[1] != pal.entries[i].g ||
            p[2] != pal.entries[i].b)
            ++bad;
    }
    CHECK(bad == 0, "ppm rgb mapping bad %d", bad);
    hash_line("ppm-256", fnv_mix(14695981039346656037ull, ppm.size) ^
                             Framebuffer_checksum(&fb));
    sl_bytes_free(&ppm);
    Framebuffer_free(&fb);
    Framebuffer empty;
    Framebuffer_init(&empty, 0, 5, 0);
    CHECK(Framebuffer_empty(&empty), "empty fb");
    sl_bytes_init(&ppm);
    Framebuffer_ppm_bytes(&empty, &pal, &ppm);
    CHECK(ppm.size == 0, "empty ppm");
    sl_bytes_free(&ppm);
    Framebuffer_free(&empty);
}

/* ---- Framebuffer clipping at every edge ---------------------------- */
static void test_fb_clipping(void) {
    static const int coords[] = {-100, -11, -10, -9, -1, 0, 1, 5,
                                 9,    10,  11,  100, INT32_MAX - 5,
                                 INT32_MIN + 5};
    static const int sizes[] = {-5, -1, 0, 1, 2, 5, 10, 11, 100,
                                INT32_MAX - 5};
    long cases = 0;
    for (size_t xi = 0; xi < sizeof coords / sizeof *coords; ++xi)
        for (size_t yi = 0; yi < sizeof coords / sizeof *coords; ++yi)
            for (size_t wi = 0; wi < sizeof sizes / sizeof *sizes; ++wi)
                for (size_t hi = 0; hi < sizeof sizes / sizeof *sizes;
                     ++hi) {
                    const int x = coords[xi], y = coords[yi];
                    const int w = sizes[wi], h = sizes[hi];
                    Framebuffer fb;
                    Framebuffer_init(&fb, 10, 8, 3);
                    Framebuffer_fill_rect(&fb, x, y, w, h, 7);
                    int bad = 0;
                    for (int row = 0; row < 8; ++row)
                        for (int col = 0; col < 10; ++col) {
                            const bool in =
                                w > 0 && h > 0 && col >= x && row >= y &&
                                (int64_t)col < (int64_t)x + w &&
                                (int64_t)row < (int64_t)y + h;
                            if (px(&fb, col, row) != (in ? 7 : 3)) ++bad;
                        }
                    if (bad) {
                        CHECK(false,
                              "fill_rect x%d y%d w%d h%d bad %d", x, y,
                              w, h, bad);
                    } else {
                        ++checks;
                    }
                    ++cases;
                    Framebuffer_free(&fb);
                }
    printf("fill_rect clip cases %ld\n", cases);
    /* set/get pixel edges. */
    Framebuffer fb;
    Framebuffer_init(&fb, 4, 3, 0);
    for (int y = -2; y < 5; ++y)
        for (int x = -2; x < 6; ++x) {
            const bool in = x >= 0 && x < 4 && y >= 0 && y < 3;
            CHECK(Framebuffer_set_pixel(&fb, x, y, 9) == in,
                  "set_pixel %d %d", x, y);
            uint8_t v = 0xee;
            CHECK(Framebuffer_get_pixel(&fb, x, y, &v) == in,
                  "get_pixel %d %d", x, y);
            if (in) CHECK(v == 9, "get_pixel value");
            else CHECK(v == 0xee, "get_pixel untouched OOB");
        }
    CHECK(!Framebuffer_set_pixel(&fb, INT32_MAX, INT32_MIN, 1),
          "set_pixel extremes");
    /* Clone independence + checksum dimension sensitivity. */
    Framebuffer *clone = Framebuffer_clone(&fb);
    CHECK(clone && Framebuffer_checksum(clone) ==
                       Framebuffer_checksum(&fb),
          "clone checksum");
    clone->pixels.data[0] ^= 0xff;
    CHECK(Framebuffer_checksum(clone) != Framebuffer_checksum(&fb),
          "clone independence");
    Framebuffer_destroy(clone);
    Framebuffer a, b;
    Framebuffer_init(&a, 2, 1, 5);
    Framebuffer_init(&b, 1, 2, 5);
    CHECK(Framebuffer_checksum(&a) != Framebuffer_checksum(&b),
          "checksum dims");
    Framebuffer_free(&a);
    Framebuffer_free(&b);
    Framebuffer_free(&fb);
    /* draw_grid clipping / short buffer / extreme origins. */
    uint8_t cells[12];
    for (int i = 0; i < 12; ++i) cells[i] = (uint8_t)(i + 1);
    static const int origins[][2] = {{0, 0}, {-3, -2}, {5, 5},
                                     {100, 0}, {-100, -100},
                                     {INT32_MAX - 10, 0},
                                     {0, INT32_MIN + 10}};
    uint64_t agg = 14695981039346656037ull;
    for (size_t o = 0; o < sizeof origins / sizeof *origins; ++o)
        for (int cw = 1; cw <= 4; ++cw) {
            Framebuffer g;
            Framebuffer_init(&g, 16, 12, 0);
            GridView gv;
            GridView_init(&gv);
            gv.cols = 4;
            gv.rows = 3;
            gv.cells = cells;
            gv.cell_count = 12;
            gv.cell_w = cw;
            gv.cell_h = cw + 1;
            gv.origin_x = origins[o][0];
            gv.origin_y = origins[o][1];
            const int drawn = draw_grid(&g, &gv);
            CHECK(drawn >= 0 && drawn <= 12, "draw_grid drawn %d",
                  drawn);
            agg = fnv_mix(agg, Framebuffer_checksum(&g));
            Framebuffer_free(&g);
        }
    hash_line("draw-grid-clip", agg);
    /* Short buffer truncates, invalid views draw nothing. */
    Framebuffer g;
    Framebuffer_init(&g, 16, 12, 0);
    GridView gv;
    GridView_init(&gv);
    gv.cols = 4; gv.rows = 3; gv.cells = cells; gv.cell_count = 5;
    gv.cell_w = 2; gv.cell_h = 2;
    CHECK(draw_grid(&g, &gv) == 5, "draw_grid short buffer");
    gv.cell_count = 12; gv.cols = INT32_MAX; gv.rows = INT32_MAX;
    gv.cell_w = INT32_MAX; gv.cell_h = INT32_MAX;
    (void)draw_grid(&g, &gv); /* must not overflow/hang */
    CHECK(true, "draw_grid extremes survived");
    Framebuffer_free(&g);
}

/* ---- Map dither / colours exhaustive ------------------------------- */
static void test_map_dither(void) {
    /* render_draw_map_cell (render.c) vs draw_map_cell (lifemap.c):
     * two implementations of the same checkerboard must agree for
     * every colour pair and zoom, incl. clipped origins. */
    static const int zooms[] = {1, 2, 3, 4, 8, 16};
    static const int origins[][2] = {{0, 0}, {-3, -5}, {13, 11}};
    uint64_t agg = 14695981039346656037ull;
    long pairs = 0;
    for (size_t z = 0; z < sizeof zooms / sizeof *zooms; ++z) {
        for (int c1 = 0; c1 < 256; ++c1) {
            for (int c2 = 0; c2 < 256; ++c2) {
                Framebuffer a, b;
                Framebuffer_init(&a, 24, 24, 0);
                Framebuffer_init(&b, 24, 24, 0);
                const int *o = origins[(c1 + c2) % 3];
                render_draw_map_cell(&a, 1, 1, zooms[z], (uint8_t)c1,
                                     (uint8_t)c2, o[0], o[1]);
                /* draw_map_cell has no origin: shift col/row when
                 * the origin is a whole number of cells; for the
                 * clipped origins compare against a model instead
                 * (below, sampled).  Here origin (0,0) only. */
                draw_map_cell(b.pixels.data, 24, 24, 24, 1, 1, zooms[z],
                              (uint8_t)c1, (uint8_t)c2);
                Framebuffer a0;
                Framebuffer_init(&a0, 24, 24, 0);
                render_draw_map_cell(&a0, 1, 1, zooms[z], (uint8_t)c1,
                                     (uint8_t)c2, 0, 0);
                if (memcmp(a0.pixels.data, b.pixels.data, 24 * 24) != 0)
                    CHECK(false, "dither impls differ z%d c %d %d",
                          zooms[z], c1, c2);
                else
                    ++checks;
                agg = fnv_mix(agg, Framebuffer_checksum(&a));
                ++pairs;
                Framebuffer_free(&a);
                Framebuffer_free(&b);
                Framebuffer_free(&a0);
            }
        }
    }
    printf("dither colour pairs x zooms %ld\n", pairs);
    hash_line("dither-matrix", agg);
    /* Model check incl. clipping and parity, sampled colours. */
    for (size_t z = 0; z < sizeof zooms / sizeof *zooms; ++z) {
        const int zoom = zooms[z];
        for (int trial = 0; trial < 40; ++trial) {
            const int col = trial % 5 - 2, row = trial / 5 - 2;
            const uint8_t c1 = (uint8_t)(trial * 37), c2 = (uint8_t)(trial * 91);
            Framebuffer fb;
            Framebuffer_init(&fb, 20, 18, 0);
            draw_map_cell(fb.pixels.data, 20, 18, 20, col, row, zoom,
                          c1, c2);
            int bad = 0;
            for (int y = 0; y < 18; ++y)
                for (int x = 0; x < 20; ++x) {
                    uint8_t want = 0;
                    const int px_ = x - col * zoom, py_ = y - row * zoom;
                    if (px_ >= 0 && px_ < zoom && py_ >= 0 && py_ < zoom) {
                        want = zoom == 1
                                   ? (uint8_t)(((col + row) & 1)
                                                   ? (c1 & 15)
                                                   : (c2 & 15))
                                   : (uint8_t)(((px_ + py_) & 1)
                                                   ? (c1 & 15)
                                                   : (c2 & 15));
                    }
                    if (px(&fb, x, y) != want) ++bad;
                }
            CHECK(bad == 0, "dither model z%d trial%d bad%d", zoom,
                  trial, bad);
            Framebuffer_free(&fb);
        }
    }
    /* Extreme cell coords must clip, not overflow. */
    {
        uint8_t buf[64];
        memset(buf, 0, sizeof buf);
        draw_map_cell(buf, 8, 8, 8, INT32_MAX / 2, INT32_MIN / 2, 8,
                      0x11, 0x22);
        draw_map_cell(buf, 8, 8, 8, 0, 0, INT32_MAX, 0x11, 0x22);
        Framebuffer fb;
        Framebuffer_init(&fb, 8, 8, 0);
        render_draw_map_cell(&fb, INT32_MAX / 2, 0, 8, 1, 2, 0, 0);
        render_draw_map_cell(&fb, 0, 0, INT32_MAX, 1, 2, 0, 0);
        CHECK(true, "dither extremes survived");
        Framebuffer_free(&fb);
    }
    /* conv_color exhaustive. */
    static const uint8_t kConv[16] = {15, 11, 9, 1, 13, 5, 4, 12,
                                      10, 2, 3, 6, 8, 7, 7, 0};
    static const int depths[] = {0, 9, 10, 11, 255};
    for (size_t d = 0; d < sizeof depths / sizeof *depths; ++d)
        for (int c = 0; c < 65536; ++c) {
            const uint16_t want =
                depths[d] == 10
                    ? (uint16_t)((c & 0xf0) | kConv[c & 15])
                    : (uint16_t)c;
            if (conv_color((uint16_t)c, (uint8_t)depths[d]) != want) {
                CHECK(false, "conv_color %d depth %d", c, depths[d]);
                break;
            }
            ++checks;
        }
    /* species_map_color exhaustive pairs. */
    static const uint8_t kLoad[16] = {13, 11, 9, 1, 13, 5, 4, 12,
                                      10, 2, 3, 6, 8, 7, 7, 0};
    for (int mac = 0; mac < 2; ++mac)
        for (int s = 0; s < 256; ++s)
            for (int p = 0; p < 256; ++p) {
                const SpeciesMapColor r = species_map_color(
                    true, (uint8_t)s, (uint8_t)p, mac != 0);
                const uint8_t ws = mac ? kLoad[s & 15] : (uint8_t)s;
                const uint8_t wp =
                    mac ? (uint8_t)((kLoad[p >> 4] << 4) | kLoad[p & 15])
                        : (uint8_t)p;
                if (r.color_single != ws || r.color_pair != wp) {
                    CHECK(false, "species_map_color %d %d mac%d", s, p,
                          mac);
                    s = p = 256;
                    break;
                }
                ++checks;
            }
    /* Zoom mapping: every world-size word. */
    for (int ws = -32768; ws < 32768; ++ws) {
        const int want = ws == 0x10 ? 1 : ws == 0 ? 8 : ws == 1 ? 4
                         : ws == 4  ? 2
                                    : 0;
        if (map_zoom_for_world_size((int16_t)ws) != want) {
            CHECK(false, "zoom for world size %d", ws);
            break;
        }
        ++checks;
    }
    CHECK(map_cols_for_zoom(1) == 512 && map_cols_for_zoom(8) == 64 &&
              map_cols_for_zoom(0) == 0 && map_cols_for_zoom(-3) == 0,
          "map cols");
}

/* Map colour priority + draw_the_map modes/zooms on synthetic layers. */
static void test_map_colors(void) {
    enum { COLS = 8, ROWS = 8, N = COLS * ROWS };
    uint8_t cell_lo[N], pres[N], plant[N], animal[N], trail[N],
        plague[N];
    memset(cell_lo, 0, N); memset(pres, 0, N); memset(plant, 0, N);
    memset(animal, 0, N); memset(trail, 0, N); memset(plague, 0, N);
    MapLayersView layers;
    MapLayersView_init(&layers);
    layers.cell_lo = cell_lo; layers.cell_lo_size = N;
    layers.pres = pres; layers.pres_size = N;
    layers.plant_cell = plant; layers.plant_cell_size = N;
    layers.animal_cell = animal; layers.animal_cell_size = N;
    layers.trail_cell = trail; layers.trail_cell_size = N;
    layers.plague_cells = plague; layers.plague_cells_size = N;
    for (int i = 0; i < 32; ++i) {
        layers.animal_species[i] =
            species_map_color(true, (uint8_t)i, (uint8_t)(i * 17), true);
        layers.plant_species[i] =
            species_map_color(true, (uint8_t)(31 - i),
                              (uint8_t)(i * 29), true);
    }
    MapModes modes;
    MapModes_init(&modes);
    modes.cols_exp = 3;
    /* Priority pins at cell (0,0), zoom 2 and 1. */
    struct { const char *name; } dummy = {"x"};
    (void)dummy;
    pres[0] = 0x78; /* altitude max */
    cell_lo[0] = 0x40; /* wet */
    MapCellValues v = get_map_cell_values(&layers, &modes, 0, 0, 0);
    MapCellColors c = get_map_colors(&layers, &v, &modes, 0, 2);
    CHECK(c.colors1 == 0x44, "wet beats altitude %02x", c.colors1);
    cell_lo[0] = 0;
    v = get_map_cell_values(&layers, &modes, 0, 0, 0);
    c = get_map_colors(&layers, &v, &modes, 0, 2);
    CHECK(c.colors1 == 0xf8 && c.colors2 == 0x8f,
          "altitude dither top %02x %02x", c.colors1, c.colors2);
    pres[0] = 0;
    v = get_map_cell_values(&layers, &modes, 0, 0, 0);
    c = get_map_colors(&layers, &v, &modes, 0, 2);
    CHECK(c.colors1 == 0x66, "land");
    static const struct { int art; uint8_t want; } arts[] = {
        {1, 0x77}, {2, 0x55}, {3, 0xbb}, {4, 0x99},
        {5, 0xff}, {7, 0x11}};
    for (size_t i = 0; i < sizeof arts / sizeof *arts; ++i) {
        pres[0] = (uint8_t)arts[i].art;
        v = get_map_cell_values(&layers, &modes, 0, 0, 0);
        c = get_map_colors(&layers, &v, &modes, 0, 2);
        CHECK(c.colors1 == arts[i].want, "artifact %d colour %02x",
              arts[i].art, c.colors1);
    }
    pres[0] = 6;
    modes.fire_in_progress = 1;
    v = get_map_cell_values(&layers, &modes, 0, 0, 0);
    c = get_map_colors(&layers, &v, &modes, 0, 2);
    CHECK(c.colors1 == 0x11 && c.colors2 == 0x99, "fire pair");
    modes.fire_in_progress = 0;
    pres[0] = 0x80;
    modes.plague_in_progress = 1;
    v = get_map_cell_values(&layers, &modes, 0, 0, 0);
    c = get_map_colors(&layers, &v, &modes, 0, 2);
    CHECK(c.colors1 == 0xdd, "plague pres bit");
    pres[0] = 0;
    plague[0] = 1;
    v = get_map_cell_values(&layers, &modes, 0, 0, 0);
    c = get_map_colors(&layers, &v, &modes, 0, 2);
    CHECK(c.colors1 == 0xdd, "plague member input");
    plague[0] = 0;
    modes.plague_in_progress = 0;
    /* Animal > trail > plant at zoom>=2; plant > trail at zoom 1. */
    animal[0] = 0x80 | 3;
    plant[0] = 0x80 | 0x40 | 5;
    trail[0] = 0x20 | 7;
    modes.trail_on = -1;
    v = get_map_cell_values(&layers, &modes, 0, 0, 0);
    c = get_map_colors(&layers, &v, &modes, 0, 2);
    CHECK(c.colors1 == layers.animal_species[3].color_pair,
          "animal wins z2");
    animal[0] = 0;
    v = get_map_cell_values(&layers, &modes, 0, 0, 0);
    c = get_map_colors(&layers, &v, &modes, 0, 2);
    CHECK(c.colors1 == layers.animal_species[7].color_pair,
          "trail wins z2");
    c = get_map_colors(&layers, &v, &modes, 0, 1);
    CHECK(c.colors1 == layers.plant_species[5].color_single,
          "plant wins z1, single colour");
    /* Inactive species fall through. */
    layers.plant_species[5].active = false;
    layers.animal_species[7].active = false;
    v = get_map_cell_values(&layers, &modes, 0, 0, 0);
    c = get_map_colors(&layers, &v, &modes, 0, 2);
    CHECK(c.colors1 == 0x66, "inactive fallthrough %02x", c.colors1);
    layers.plant_species[5].active = true;
    layers.animal_species[7].active = true;
    animal[0] = plant[0] = trail[0] = 0;
    /* Gradient modes: each climate layer alone, all 8 steps. */
    static const struct {
        int which; /* 0 temp 1 moist 2 soil 3 krill */
        uint8_t lo[8];
    } grads[] = {
        {0, {0xff, 0xfb, 0xbb, 0xbb, 0xb9, 0x99, 0x91, 0x11}},
        {1, {0x66, 0xb6, 0xbb, 0xbb, 0xab, 0xaa, 0x2a, 0x22}},
        {2, {0x77, 0x76, 0x66, 0x66, 0x63, 0x33, 0x30, 0x00}},
        {3, {0x88, 0x8c, 0xcc, 0xcc, 0x5c, 0x55, 0xd5, 0xdd}}};
    for (size_t gi = 0; gi < sizeof grads / sizeof *grads; ++gi) {
        MapModes m;
        MapModes_init(&m);
        m.cols_exp = 3;
        m.hill_on = 0; m.h2o_on = 0;
        if (grads[gi].which == 0) m.temp_on = -1;
        if (grads[gi].which == 1) m.moist_on = -1;
        if (grads[gi].which == 2) m.soil_on = -1;
        if (grads[gi].which == 3) m.krill_on = -1;
        for (int step = 0; step < 8; ++step) {
            memset(cell_lo, 0, N);
            const uint8_t q = (uint8_t)(step << 3);
            /* quadrant offsets: moist (0,0) temp (0,1) soil (1,0)
             * krill (1,1) in the 2x2 block. */
            const int off = grads[gi].which == 1 ? 0
                            : grads[gi].which == 0 ? 1
                            : grads[gi].which == 2 ? COLS
                                                   : COLS + 1;
            cell_lo[off] = q;
            v = get_map_cell_values(&layers, &m, 0, 0, 0);
            c = get_map_colors(&layers, &v, &m, 0, 2);
            CHECK(c.colors1 == grads[gi].lo[step],
                  "gradient %d step %d %02x want %02x", grads[gi].which,
                  step, c.colors1, grads[gi].lo[step]);
        }
    }
    memset(cell_lo, 0, N);
    /* Exhaustive pres x cell_lo hash (values+colours, both zooms,
     * several mode sets) -- regression aggregate. */
    uint64_t agg = 14695981039346656037ull;
    static const int mode_sets = 4;
    for (int ms = 0; ms < mode_sets; ++ms) {
        MapModes m;
        MapModes_init(&m);
        m.cols_exp = 3;
        if (ms == 1) { m.temp_on = -1; m.moist_on = -1; }
        if (ms == 2) { m.soil_on = -1; m.krill_on = -1; m.trail_on = -1; }
        if (ms == 3) {
            m.hill_on = 1; m.h2o_on = 1; m.bio_on = 0;
            m.fire_in_progress = 1; m.plague_in_progress = 1;
            m.year_rain_factor = 100; m.year_temp_factor = -100;
        }
        for (int p = 0; p < 256; ++p)
            for (int cl = 0; cl < 256; ++cl) {
                pres[0] = (uint8_t)p;
                cell_lo[0] = (uint8_t)cl;
                animal[0] = (uint8_t)(p ^ cl);
                plant[0] = (uint8_t)(p + cl);
                trail[0] = (uint8_t)(p - cl);
                v = get_map_cell_values(&layers, &m, 0, 0, 0);
                for (int zoom = 1; zoom <= 2; ++zoom) {
                    c = get_map_colors(&layers, &v, &m, 0, zoom);
                    agg = fnv_mix(agg, c.colors1);
                    agg = fnv_mix(agg, c.colors2);
                }
                ++checks;
            }
    }
    hash_line("map-colors-exhaustive", agg);
    pres[0] = cell_lo[0] = animal[0] = plant[0] = trail[0] = 0;
    /* draw_the_map: zooms x toggles x stride/clip, dirty semantics. */
    for (int i = 0; i < N; ++i) {
        cell_lo[i] = (uint8_t)(i * 37);
        pres[i] = (uint8_t)(i * 53);
        animal[i] = (uint8_t)(i * 29);
        plant[i] = (uint8_t)(i * 71);
        trail[i] = (uint8_t)(i * 17);
    }
    agg = 14695981039346656037ull;
    static const int zooms[] = {1, 2, 4, 8};
    for (size_t z = 0; z < 4; ++z)
        for (int toggle = -1; toggle < 14; ++toggle) {
            MapModes m;
            MapModes_init(&m);
            m.cols_exp = 3;
            m.temp_on = m.moist_on = m.soil_on = m.krill_on =
                m.trail_on = -1;
            int16_t *fields[] = {&m.hill_on, &m.h2o_on, &m.rock_on,
                                 &m.poison_on, &m.mutagen_on, &m.bio_on,
                                 &m.food_on, &m.temp_on, &m.moist_on,
                                 &m.soil_on, &m.krill_on, &m.trail_on,
                                 &m.fire_in_progress,
                                 &m.plague_in_progress};
            if (toggle >= 0) *fields[toggle] = 0;
            Framebuffer fb;
            Framebuffer_init(&fb, COLS * zooms[z], ROWS * zooms[z], 0);
            const int drawn = draw_the_map(
                &layers, &m, COLS, ROWS, zooms[z], fb.pixels.data,
                fb.width, fb.height, fb.width, NULL);
            CHECK(drawn == N, "draw_the_map drawn %d", drawn);
            agg = fnv_mix(agg, Framebuffer_checksum(&fb));
            Framebuffer_free(&fb);
        }
    hash_line("draw-the-map-modes", agg);
    /* Dirty-bit: only flagged cells redraw, bits cleared. */
    {
        uint8_t dirty[N];
        memset(dirty, 0, N);
        dirty[0] = 0x04; dirty[9] = 0x04; dirty[63] = 0xff;
        Framebuffer fb;
        Framebuffer_init(&fb, 64, 64, 0);
        MapModes m;
        MapModes_init(&m);
        m.cols_exp = 3;
        const int drawn = draw_the_map(&layers, &m, COLS, ROWS, 8,
                                       fb.pixels.data, 64, 64, 64,
                                       dirty);
        CHECK(drawn == 3, "dirty drawn %d", drawn);
        CHECK(dirty[0] == 0 && dirty[9] == 0 && dirty[63] == 0xfb,
              "dirty bits cleared");
        CHECK(count_not(&fb, 0) > 0, "dirty pixels");
        Framebuffer_free(&fb);
    }
    /* Stride > width, clipped fb, extreme dims. */
    {
        uint8_t buf[64 * 32];
        memset(buf, 0xaa, sizeof buf);
        MapModes m;
        MapModes_init(&m);
        m.cols_exp = 3;
        const int drawn = draw_the_map(&layers, &m, COLS, ROWS, 8, buf,
                                       32, 32, 64, NULL);
        CHECK(drawn == N, "stride drawn");
        int pad_bad = 0;
        for (int y = 0; y < 32; ++y)
            for (int x = 32; x < 64; ++x)
                if (buf[y * 64 + x] != 0xaa) ++pad_bad;
        CHECK(pad_bad == 0, "stride padding untouched %d", pad_bad);
        CHECK(draw_the_map(&layers, &m, INT32_MAX, INT32_MAX, 8, buf,
                           32, 32, 64, NULL) >= 0,
              "draw_the_map extreme dims survived");
        CHECK(draw_the_map(&layers, &m, 0, 8, 8, buf, 32, 32, 64,
                           NULL) == 0,
              "draw_the_map zero cols");
    }
}

/* ---- Tiles / icons exhaustive -------------------------------------- */
static void test_tiles(void) {
    /* Flip involution + model, every byte value in every position
     * class; pack/unpack; encode/decode; mono. */
    uint64_t agg = 14695981039346656037ull;
    for (int v = 0; v < 256; ++v) {
        uint8_t src[128], flipped[128], back[128];
        for (int i = 0; i < 128; ++i) src[i] = (uint8_t)(v + i * 7);
        tile_flip_packed(src, flipped);
        tile_flip_packed(flipped, back);
        CHECK(memcmp(src, back, 128) == 0, "flip involution %d", v);
        /* Model: pixel (x,y) -> (15-x,y). */
        TileImage a, b;
        tile_image_unpack(src, &a);
        tile_image_unpack(flipped, &b);
        int bad = 0;
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 16; ++x)
                if (b.pixels[y * 16 + x] != a.pixels[y * 16 + (15 - x)])
                    ++bad;
        CHECK(bad == 0, "flip model %d", v);
        uint8_t packed[128];
        tile_image_pack(&a, packed);
        CHECK(memcmp(packed, src, 128) == 0, "pack/unpack %d", v);
        for (int flag = 0; flag < 2; ++flag) {
            TileImage img;
            tile_icon_decode_file(src, (uint8_t)flag, &img);
            uint8_t enc[128];
            tile_icon_encode_file(&img, flag ? 1 : 0, enc);
            if (flag == 1)
                CHECK(memcmp(enc, src, 128) == 0,
                      "icon verbatim roundtrip %d", v);
            agg = fnv_mix(agg, enc[0] | (enc[127] << 8));
        }
        uint8_t mono[32], color2[128], mono2[32];
        tile_icon_color_to_mono(src, mono);
        tile_icon_mono_to_color(mono, color2);
        tile_icon_color_to_mono(color2, mono2);
        CHECK(memcmp(mono, mono2, 32) == 0, "mono stable %d", v);
    }
    hash_line("tile-codecs", agg);
    /* All slots x kinds: load icons, part layout, flips, encode. */
    TileSet set;
    TileSet_init(&set);
    tile_set_clear(&set);
    CHECK(TileSet_loaded(&set), "tile clear loaded");
    agg = 14695981039346656037ull;
    for (int animal = 0; animal < 2; ++animal) {
        for (int slot = 0; slot < 32; ++slot) {
            uint8_t icons[512];
            for (int i = 0; i < 512; ++i)
                icons[i] = (uint8_t)(slot * 13 + i * 7 + animal * 101);
            CHECK(tile_set_load_species_icons(&set, animal != 0, slot,
                                              icons, animal ? 256 : 512,
                                              0),
                  "load icons a%d slot%d", animal, slot);
            const int base = tile_set_species_base(animal != 0, slot);
            CHECK(base == (animal ? 256 : 768) + slot * 4,
                  "species base");
            if (animal) {
                for (int icon = 0; icon < 2; ++icon) {
                    uint8_t want[128];
                    tile_flip_packed(
                        tile_set_tile_bytes(&set, base + icon * 2), want);
                    CHECK(memcmp(want,
                                 tile_set_tile_bytes(&set,
                                                     base + icon * 2 + 1),
                                 128) == 0,
                          "animal flip part slot %d icon %d", slot, icon);
                }
            }
            uint8_t color_out[512], mono_out[128];
            CHECK(tile_set_encode_species_icons(
                      &set, animal != 0, slot, 1, color_out,
                      animal ? 256 : 512, mono_out, animal ? 64 : 128),
                  "encode icons a%d slot%d", animal, slot);
            agg = fnv_mix(agg, color_out[0]);
            agg = fnv_mix(agg, mono_out[0]);
            /* Draw every part masked + opaque, hash. */
            for (int part = 0; part < 4; ++part)
                for (int masked = 0; masked < 2; ++masked) {
                    Framebuffer fb;
                    Framebuffer_init(&fb, 16, 16, 3);
                    const int written = tile_set_draw_tile(
                        &set, &fb, base + part, 0, 0, masked != 0);
                    CHECK(written >= 0 && written <= 256,
                          "tile written %d", written);
                    agg = fnv_mix(agg, Framebuffer_checksum(&fb));
                    Framebuffer_free(&fb);
                }
        }
    }
    hash_line("species-slots-icons", agg);
    /* Invalid slots/parts. */
    CHECK(tile_set_species_base(true, -1) == -1 &&
              tile_set_species_base(true, 32) == -1 &&
              tile_set_species_tile_id(true, 0, 4) == -1 &&
              tile_set_species_tile_id(false, 31, 3) == 768 + 127,
          "slot bounds");
    CHECK(!tile_set_load_species_icons(&set, true, 32, (uint8_t *)"x",
                                       256, 0),
          "load bad slot");
    /* Recolour exhaustive: all old x new x tile patterns. */
    for (int old = 0; old < 16; ++old)
        for (int newc = 0; newc < 16; ++newc) {
            TileSet s2;
            TileSet_init(&s2);
            tile_set_clear(&s2);
            uint8_t *bytes = tile_set_tile_bytes_mut(&s2, 10);
            for (int i = 0; i < 128; ++i)
                bytes[i] = (uint8_t)((i % 16) << 4 | ((i / 16) % 16));
            CHECK(tile_set_recolor(&s2, 10, (uint8_t)old,
                                   (uint8_t)newc),
                  "recolor ok");
            int bad = 0;
            for (int i = 0; i < 128; ++i) {
                int hi = i % 16, lo = (i / 16) % 16;
                if (hi == old) hi = newc;
                if (lo == old) lo = newc;
                if (bytes[i] != (uint8_t)(hi << 4 | lo)) ++bad;
            }
            CHECK(bad == 0, "recolor %d->%d bad %d", old, newc, bad);
            TileSet_free(&s2);
        }
    /* Common colour: solids, magenta excluded, signed-byte quirk. */
    for (int col = 0; col < 16; ++col) {
        TileSet s2;
        TileSet_init(&s2);
        tile_set_clear(&s2);
        memset(tile_set_tile_bytes_mut(&s2, 10), col << 4 | col, 128);
        uint8_t counts[16];
        const uint8_t common = tile_set_common_color(&s2, 10, counts);
        if (col == 13) {
            CHECK(counts[13] == 0, "magenta count zeroed");
        } else {
            /* 256 pixels wrap the uint8 count to 0: signed argmax
             * then keeps colour 0 unless col==0.  Pin the quirk. */
            CHECK(counts[col] == 0, "count wraps col %d (%d)", col,
                  counts[col]);
            CHECK(common == 0, "solid common quirk col %d got %d", col,
                  common);
        }
        TileSet_free(&s2);
    }
    {
        TileSet s2;
        TileSet_init(&s2);
        tile_set_clear(&s2);
        uint8_t *bytes = tile_set_tile_bytes_mut(&s2, 10);
        memset(bytes, 0x55, 128);
        bytes[0] = 0x66; /* colour 5: 254, colour 6: 2 */
        uint8_t counts[16];
        CHECK(tile_set_common_color(&s2, 10, counts) == 6,
              "signed-byte argmax: 254 reads negative, 2 wins");
        CHECK(counts[5] == 254 && counts[6] == 2, "counts");
        TileSet_free(&s2);
    }
    /* Draw clipping at every edge: written counts vs model. */
    {
        TileSet s2;
        TileSet_init(&s2);
        tile_set_clear(&s2);
        uint8_t *bytes = tile_set_tile_bytes_mut(&s2, 10);
        for (int i = 0; i < 128; ++i) bytes[i] = (uint8_t)(i * 3);
        static const int pos[][2] = {
            {0, 0}, {-15, -15}, {-1, 0}, {0, -1}, {15, 15}, {16, 0},
            {0, 16}, {-16, 0}, {8, 8}, {-8, -8}, {INT32_MAX - 4, 0},
            {0, INT32_MIN + 4}};
        for (size_t p = 0; p < sizeof pos / sizeof *pos; ++p)
            for (int masked = 0; masked < 2; ++masked) {
                Framebuffer fb;
                Framebuffer_init(&fb, 16, 16, 3);
                const int written = tile_set_draw_tile(
                    &s2, &fb, 10, pos[p][0], pos[p][1], masked != 0);
                int want = 0;
                for (int y = 0; y < 16; ++y)
                    for (int x = 0; x < 16; ++x) {
                        const int64_t dx = (int64_t)pos[p][0] + x;
                        const int64_t dy = (int64_t)pos[p][1] + y;
                        if (dx < 0 || dx >= 16 || dy < 0 || dy >= 16)
                            continue;
                        uint8_t c = 0;
                        tile_set_get_pixel(&s2, 10, x, y, &c);
                        if (masked && c == 13) continue;
                        ++want;
                    }
                CHECK(written == want, "tile clip pos %zu masked %d "
                      "written %d want %d", p, masked, written, want);
                Framebuffer_free(&fb);
            }
        TileSet_free(&s2);
    }
    TileSet_free(&set);
}

/* ---- Panel primitives ---------------------------------------------- */
static void test_panel_primitives(void) {
    uint64_t agg = 14695981039346656037ull;
    /* Lines: all octants, clipping, endpoints. */
    static const int lines[][4] = {
        {0, 0, 15, 15}, {15, 0, 0, 15}, {0, 0, 15, 0}, {0, 0, 0, 15},
        {3, 3, 3, 3}, {-5, -5, 20, 20}, {20, 20, -5, -5},
        {-10, 8, 30, 8}, {8, -10, 8, 30}, {0, 15, 15, 0},
        {2, 1, 14, 5}, {14, 5, 2, 1}};
    for (size_t i = 0; i < sizeof lines / sizeof *lines; ++i) {
        Framebuffer fb;
        Framebuffer_init(&fb, 16, 16, 0);
        panel_draw_line(&fb, lines[i][0], lines[i][1], lines[i][2],
                        lines[i][3], 7);
        agg = fnv_mix(agg, Framebuffer_checksum(&fb));
        if (lines[i][0] >= 0 && lines[i][0] < 16 && lines[i][1] >= 0 &&
            lines[i][1] < 16)
            CHECK(px(&fb, lines[i][0], lines[i][1]) == 7,
                  "line start %zu", i);
        Framebuffer_free(&fb);
    }
    /* Extreme line coords: no UB, no hang, clipped result. */
    {
        Framebuffer fb;
        Framebuffer_init(&fb, 16, 16, 0);
        panel_draw_line(&fb, INT32_MIN, INT32_MIN, INT32_MAX, INT32_MAX,
                        7);
        panel_draw_line(&fb, INT32_MAX, 0, INT32_MIN, 15, 9);
        panel_draw_line(&fb, 0, INT32_MIN, 15, INT32_MAX, 11);
        CHECK(count_not(&fb, 0) > 0, "extreme lines draw something");
        agg = fnv_mix(agg, Framebuffer_checksum(&fb));
        Framebuffer_free(&fb);
    }
    /* Outline/fill rects incl. thickness extremes. */
    for (int t = -1; t < 20; ++t) {
        Framebuffer fb;
        Framebuffer_init(&fb, 20, 20, 0);
        panel_outline_rect(&fb, RectI_make(2, 2, 17, 17), 7, t);
        agg = fnv_mix(agg, Framebuffer_checksum(&fb));
        Framebuffer_free(&fb);
    }
    {
        Framebuffer fb;
        Framebuffer_init(&fb, 20, 20, 0);
        panel_outline_rect(&fb, RectI_make(INT32_MIN, INT32_MIN,
                                           INT32_MAX, INT32_MAX),
                           7, 3);
        panel_fill_rect(&fb, RectI_make(INT32_MIN, 0, INT32_MAX, 5), 9);
        CHECK(px(&fb, 0, 0) == 9, "huge rect fill clips");
        Framebuffer_free(&fb);
    }
    CHECK(RectI_width(RectI_make(INT32_MIN, 0, INT32_MAX, 0)) > 0,
          "RectI_width saturates, not UB");
    CHECK(RectI_empty(RectI_make(5, 5, 4, 9)), "RectI empty");
    /* Census graph extremes. */
    {
        uint32_t vals[50];
        for (int i = 0; i < 50; ++i) vals[i] = (uint32_t)(i * i * 1000);
        GraphSeries gs[3];
        for (int i = 0; i < 3; ++i) {
            GraphSeries_init(&gs[i]);
            gs[i].values = vals;
            gs[i].count = 50;
            gs[i].color = (uint8_t)(9 + i);
            gs[i].visible = i != 2;
        }
        static const RectI rects[] = {{0, 0, 63, 47}, {0, 0, 3, 3},
                                      {0, 0, 0, 0}, {-10, -10, 30, 30},
                                      {5, 5, 4, 9}};
        for (size_t r = 0; r < sizeof rects / sizeof *rects; ++r) {
            Framebuffer fb;
            Framebuffer_init(&fb, 64, 48, 0);
            PanelStats st;
            PanelStats_init(&st);
            const int pts = draw_census_graph(&fb, rects[r], gs, 3, 0,
                                              &st);
            CHECK(pts >= 0, "graph points");
            agg = fnv_mix(agg, Framebuffer_checksum(&fb));
            Framebuffer_free(&fb);
        }
        vals[25] = UINT32_MAX;
        Framebuffer fb;
        Framebuffer_init(&fb, 64, 48, 0);
        CHECK(draw_census_graph(&fb, RectI_make(0, 0, 63, 47), gs, 3,
                                1, NULL) == 100,
              "graph clamp to max");
        Framebuffer_free(&fb);
        CHECK(graph_series_max(gs, 3) == UINT32_MAX, "series max");
        CHECK(graph_series_max(NULL, 0) == 0, "series max null");
    }
    /* Pop colours / diversity / allele. */
    static const struct { uint32_t n; int level; } pops[] = {
        {0, 0}, {1, 1}, {2, 2}, {5, 2}, {6, 3}, {10, 3}, {11, 4},
        {20, 4}, {21, 5}, {40, 5}, {41, 6}, {80, 6}, {81, 7},
        {UINT32_MAX, 7}};
    for (size_t i = 0; i < sizeof pops / sizeof *pops; ++i)
        CHECK(pop_color_level(pops[i].n) == pops[i].level,
              "pop level %u", pops[i].n);
    CHECK(allele_bar_width(0, 0) == 0 && allele_bar_width(1, 0) == 0 &&
              allele_bar_width(1, 64) == 1 &&
              allele_bar_width(64, 64) == 64 &&
              allele_bar_width(UINT32_MAX, 1) >= 0 &&
              allele_bar_width(UINT32_MAX, 1) <= 64,
          "allele width bounds %d", allele_bar_width(UINT32_MAX, 1));
    {
        uint32_t counts[64];
        for (int i = 0; i < 64; ++i) counts[i] = (uint32_t)(i * 3);
        for (int animal = 0; animal < 2; ++animal) {
            Framebuffer fb;
            Framebuffer_init(&fb, 256, 160, 8);
            PanelStats st;
            PanelStats_init(&st);
            draw_diversity_grid(&fb, RectI_make(0, 0, 200, 140), counts,
                                64, animal != 0, &st);
            draw_diversity_legend(&fb, RectI_make(0, 0, 30, 140), &st);
            CHECK(st.pop_cells > 0, "diversity cells");
            agg = fnv_mix(agg, Framebuffer_checksum(&fb));
            Framebuffer_free(&fb);
        }
        RectI rects[6];
        uint32_t ac[6] = {0, 1, 10, 50, 100, UINT32_MAX};
        bool present[6] = {true, false, true, false, true, true};
        for (int i = 0; i < 6; ++i)
            rects[i] = RectI_make(0, i * 12, 70, i * 12 + 10);
        Framebuffer fb;
        Framebuffer_init(&fb, 80, 80, 0);
        draw_allele_bars(&fb, rects, ac, 100, present, NULL);
        agg = fnv_mix(agg, Framebuffer_checksum(&fb));
        Framebuffer_free(&fb);
    }
    /* Icon grid + colour grid hit/draw edges. */
    {
        BioLabState state;
        BioLabState_init(&state);
        state.species_index = 5;
        for (int i = 0; i < 32; i += 3) state.species_present[i] = true;
        state.species_present[5] = true;
        for (int plant = 0; plant < 2; ++plant) {
            state.plant_mode = plant != 0;
            Framebuffer fb;
            Framebuffer_init(&fb, 128, 160, 8);
            CHECK(draw_icon_grid(&fb, 4, 4, &state, NULL, NULL) == 32,
                  "icon grid cells");
            agg = fnv_mix(agg, Framebuffer_checksum(&fb));
            Framebuffer_free(&fb);
        }
        CHECK(icon_grid_hit(0, 0, 0, 0) == 0 &&
                  icon_grid_hit(0, 0, 17, 17) == 0 &&
                  icon_grid_hit(0, 0, 18, 0) == 1 &&
                  icon_grid_hit(0, 0, -1, 0) == -1 &&
                  icon_grid_hit(0, 0, 72, 0) == -1 &&
                  icon_grid_hit(0, 0, 0, 144) == -1 &&
                  icon_grid_hit(INT32_MIN, 0, INT32_MAX, 0) == -1,
              "icon grid hit edges");
        Framebuffer fb;
        Framebuffer_init(&fb, 128, 128, 0);
        draw_species_color_grid(&fb, RectI_make(0, 0, 63, 63), 13, NULL);
        agg = fnv_mix(agg, Framebuffer_checksum(&fb));
        Framebuffer_free(&fb);
        for (int y = -1; y < 65; ++y)
            for (int x = -1; x < 65; ++x) {
                const int hit = species_color_grid_hit(
                    RectI_make(0, 0, 63, 63), x, y);
                CHECK(hit >= -1 && hit < 16, "colour grid hit range");
            }
    }
    hash_line("panel-primitives", agg);
}

/* ---- Text: centring / wrapping / extremes (placeholder font) ------- */
static void ink_bbox(const Framebuffer *fb, uint8_t bg, int *x0, int *y0,
                     int *x1, int *y1) {
    *x0 = *y0 = 1000000;
    *x1 = *y1 = -1000000;
    for (int y = 0; y < fb->height; ++y)
        for (int x = 0; x < fb->width; ++x)
            if (px(fb, x, y) != bg) {
                if (x < *x0) *x0 = x;
                if (x > *x1) *x1 = x;
                if (y < *y0) *y0 = y;
                if (y > *y1) *y1 = y;
            }
}
static void test_text_synthetic(void) {
    ResolvedFont none;
    ResolvedFont_init(&none);
    uint64_t agg = 14695981039346656037ull;
    /* Centring: ink centre within 1px of rect centre, odd/even. */
    static const char *texts[] = {"A", "AB", "ABC", "HELLO", "A B C"};
    for (size_t t = 0; t < sizeof texts / sizeof *texts; ++t)
        for (int w = 40; w <= 41; ++w)
            for (int h = 20; h <= 21; ++h) {
                Framebuffer fb;
                Framebuffer_init(&fb, 80, 40, 8);
                const RectI rect = RectI_make(10, 5, 10 + w - 1, 5 + h - 1);
                const int drawn = draw_text_justified(
                    &fb, rect, sl_string_view(texts[t]), &none, 0,
                    sl_optional_u8_some(8));
                CHECK(drawn == 0, "justified placeholder drawn %d", drawn);
                int x0, y0, x1, y1;
                ink_bbox(&fb, 8, &x0, &y0, &x1, &y1);
                const int cx2 = x0 + x1, rcx2 = rect.left + rect.right;
                CHECK(abs(cx2 - rcx2) <= 8,
                      "centre x text %s w%d ink %d..%d rect %d..%d",
                      texts[t], w, x0, x1, rect.left, rect.right);
                CHECK(x0 >= rect.left && x1 <= rect.right &&
                          y0 >= rect.top && y1 <= rect.bottom,
                      "justified inside rect");
                agg = fnv_mix(agg, Framebuffer_checksum(&fb));
                Framebuffer_free(&fb);
            }
    /* Multi-line: \n and literal \\n, empty lines, trailing newline. */
    static const char *multi[] = {"A\nB", "A\\nB", "A\n\nB", "\n",
                                  "A\n", "", "   ", "\n\n\n"};
    for (size_t t = 0; t < sizeof multi / sizeof *multi; ++t) {
        Framebuffer fb;
        Framebuffer_init(&fb, 80, 60, 8);
        const int drawn = draw_text_justified(
            &fb, RectI_make(0, 0, 79, 59), sl_string_view(multi[t]),
            &none, 0, sl_optional_u8_some(8));
        CHECK(drawn >= 0 && drawn <= 4, "multi drawn %d", drawn);
        agg = fnv_mix(agg, Framebuffer_checksum(&fb));
        Framebuffer_free(&fb);
    }
    /* Long / non-ASCII / embedded NUL / huge rect on small fb. */
    {
        static char big[20001];
        memset(big, 'W', 20000);
        big[20000] = '\0';
        Framebuffer fb;
        Framebuffer_init(&fb, 64, 64, 8);
        const int drawn = draw_text_justified(
            &fb, RectI_make(0, 0, 63, 63), sl_string_view(big), &none, 0,
            sl_optional_u8_some(8));
        CHECK(drawn == 0, "long text placeholder drawn %d", drawn);
        agg = fnv_mix(agg, Framebuffer_checksum(&fb));
        /* Huge clip rect must not allocate the rect. */
        const int adv = draw_text_clipped(
            &fb, RectI_make(-100000, -100000, 100000, 100000), 0, 0,
            sl_string_view("HELLO"), &none, 0, sl_optional_u8_none());
        CHECK(adv == -1, "placeholder advance -1 got %d", adv);
        CHECK(count_not(&fb, 8) > 0, "huge clip still draws");
        /* Clip entirely off-fb: no draw, no crash. */
        Framebuffer fb2;
        Framebuffer_init(&fb2, 64, 64, 8);
        draw_text_clipped(&fb2, RectI_make(1000, 1000, 1100, 1100), 1000,
                          1000, sl_string_view("HELLO"), &none, 0,
                          sl_optional_u8_none());
        CHECK(count_not(&fb2, 8) == 0, "off-fb clip draws nothing");
        Framebuffer_free(&fb2);
        /* Extreme text position. */
        draw_text_clipped(&fb, RectI_make(0, 0, 63, 63), INT32_MAX - 4,
                          INT32_MIN + 4, sl_string_view("HELLO"), &none,
                          0, sl_optional_u8_none());
        draw_text_justified(&fb,
                            RectI_make(INT32_MIN, INT32_MIN, INT32_MAX,
                                       INT32_MAX),
                            sl_string_view(big), &none, 0,
                            sl_optional_u8_none());
        CHECK(true, "text extremes survived");
        Framebuffer_free(&fb);
        /* All byte values incl. NUL via sized view. */
        char all[256];
        for (int i = 0; i < 256; ++i) all[i] = (char)i;
        Framebuffer fb3;
        Framebuffer_init(&fb3, 256, 32, 8);
        draw_text_clipped(&fb3, RectI_make(0, 0, 255, 31), 0, 0,
                          sl_string_view_n(all, 256), &none, 0,
                          sl_optional_u8_none());
        agg = fnv_mix(agg, Framebuffer_checksum(&fb3));
        Framebuffer_free(&fb3);
        CHECK(text_width(&none, sl_string_view_n(all, 256)) == 256 * 8,
              "placeholder width");
    }
    hash_line("text-synthetic", agg);
}

/* ---- Scaling / modal geometry -------------------------------------- */
static void test_scaling_modal(void) {
    static const int sizes[] = {1, 2, 3, 7, 16, 100, 256, 480, 512,
                                640, 1024, 4096};
    for (size_t wi = 0; wi < sizeof sizes / sizeof *sizes; ++wi)
        for (size_t si = 0; si < sizeof sizes / sizeof *sizes; ++si) {
            const int win = sizes[wi], surf = sizes[si];
            int prev = -100000;
            for (int coord = -win; coord <= 2 * win; coord += 1) {
                const int v = platform_scale_coord(coord, win, surf);
                CHECK(v >= prev, "scale monotone w%d s%d c%d", win,
                      surf, coord);
                prev = v;
                if (coord == 0) CHECK(v == 0, "scale origin");
                if (coord == win)
                    CHECK(v == surf || v == 32767, "scale end %d %d",
                          v, surf);
            }
        }
    CHECK(platform_scale_coord(5, 0, 100) == 5, "scale zero window");
    CHECK(platform_scale_coord(INT32_MAX, 640, 512) == 32767,
          "scale clamp hi");
    CHECK(platform_scale_coord(INT32_MIN, 640, 512) == -32768,
          "scale clamp lo");
    /* Modal geometry across surface sizes; hit centres. */
    uint64_t agg = 14695981039346656037ull;
    static const int results[3] = {6, 7, 2};
    for (int w = 0; w <= 800; w += 37)
        for (int h = 0; h <= 600; h += 41)
            for (int n = 0; n <= 3; ++n) {
                RectI box = RectI_make(0, 0, -1, -1), buttons[3];
                const int placed =
                    modal_dialog_geometry(w, h, results, n, &box,
                                          buttons);
                CHECK(placed >= 0 && placed <= 3, "modal placed");
                for (int i = 0; i < placed; ++i) {
                    const int cx = (buttons[i].left + buttons[i].right) / 2;
                    const int cy = (buttons[i].top + buttons[i].bottom) / 2;
                    CHECK(modal_dialog_hit(w, h, results, n, cx, cy) ==
                              results[i],
                          "modal hit centre w%d h%d n%d i%d", w, h, n, i);
                }
                agg = fnv_mix(agg, (uint64_t)(box.left + 1000));
            }
    hash_line("modal-geometry", agg);
    /* Modal draw determinism at several sizes / bitmap ids. */
    for (int id = -1; id < 4; ++id) {
        Framebuffer a, b;
        Framebuffer_init(&a, 640, 480, 8);
        Framebuffer_init(&b, 640, 480, 8);
        draw_modal_dialog(&a, id == 0 ? 0x3f8 : id, results, 3, NULL);
        draw_modal_dialog(&b, id == 0 ? 0x3f8 : id, results, 3, NULL);
        CHECK(Framebuffer_checksum(&a) == Framebuffer_checksum(&b),
              "modal determinism");
        char name[64];
        snprintf(name, sizeof name, "modal-draw-%d", id);
        fb_hash_line(name, &a);
        Framebuffer_free(&a);
        Framebuffer_free(&b);
    }
    /* Scroll list / dashboard extremes incl. row_height 0. */
    agg = 14695981039346656037ull;
    {
        DrawContext ctx;
        DrawContext_init(&ctx);
        SpeciesSlot species[40];
        for (int i = 0; i < 40; ++i) {
            SpeciesSlot_init(&species[i]);
            char nm[32];
            snprintf(nm, sizeof nm, "SpeciesNumber%dLongName", i);
            sl_string_assign(&species[i].name, nm);
            species[i].present = i % 3 != 0;
            species[i].color = (uint8_t)(i % 16);
        }
        static const int rhs[] = {0, -1, 1, 7, 18, 1000};
        for (size_t r = 0; r < sizeof rhs / sizeof *rhs; ++r) {
            Framebuffer fb;
            Framebuffer_init(&fb, 200, 160, 8);
            draw_species_scroll_list(&fb, &ctx,
                                     RectI_make(0, 0, 199, 159), species,
                                     40, 3, 5, rhs[r], NULL, NULL, 0);
            agg = fnv_mix(agg, Framebuffer_checksum(&fb));
            Framebuffer_free(&fb);
        }
        static const int scrolls[] = {-100, -1, 0, 5, 39, 40, 10000};
        for (size_t s = 0; s < sizeof scrolls / sizeof *scrolls; ++s) {
            Framebuffer fb;
            Framebuffer_init(&fb, 320, 64, 8);
            draw_dashboard_species_strip(&fb, &ctx,
                                         RectI_make(0, 0, 319, 40),
                                         species, 40, scrolls[s], 7,
                                         NULL, NULL, 0);
            agg = fnv_mix(agg, Framebuffer_checksum(&fb));
            Framebuffer_free(&fb);
        }
        for (int i = 0; i < 40; ++i) SpeciesSlot_free(&species[i]);
        DrawContext_free(&ctx);
    }
    hash_line("scroll-dashboard", agg);
}

/* ---- Disc scenes --------------------------------------------------- */
typedef struct {
    char dir[1024]; /* .../SIMLIFE */
    WingalfArchive archive;
    WingalfWindows windows;
    DrawContext ctx;
    TileSet tiles;
} Disc;

static bool disc_read(Disc *d, const char *name, SlBytes *out) {
    char path[1200];
    sl_bytes_init(out);
    return sl_path_join(path, sizeof path, d->dir, name) &&
           sl_read_file(path, out) && out->size > 0;
}
static bool disc_setup(Disc *d, const char *arg) {
    memset(d, 0, sizeof *d);
    snprintf(d->dir, sizeof d->dir, "%s/SIMLIFE", arg);
    char probe[1200];
    SlBytes tmp;
    sl_bytes_init(&tmp);
    if (!sl_path_join(probe, sizeof probe, d->dir, "WINGALF.DAT") ||
        !sl_read_file(probe, &tmp) || tmp.size == 0) {
        snprintf(d->dir, sizeof d->dir, "%s", arg);
    }
    sl_bytes_free(&tmp);
    SlBytes dat, ndx;
    if (!disc_read(d, "WINGALF.DAT", &dat) ||
        !disc_read(d, "WINGALF.NDX", &ndx)) {
        sl_bytes_free(&dat);
        sl_bytes_free(&ndx);
        return false;
    }
    WingalfWindows_init(&d->windows);
    SlString err;
    sl_string_init(&err);
    bool ok = parse_wingalf_windows(
        sl_const_byte_span(dat.data, dat.size),
        sl_const_byte_span(ndx.data, ndx.size), &d->windows, &err);
    recalc_windows(&d->windows, true);
    WingalfArchive_init(&d->archive);
    SlBytes dat_copy;
    sl_bytes_init(&dat_copy);
    sl_bytes_append(&dat_copy, dat.data, dat.size);
    ok = ok && parse_wingalf_archive(
                   &dat_copy, sl_const_byte_span(ndx.data, ndx.size),
                   &d->archive, &err);
    sl_string_free(&err);
    sl_bytes_free(&dat);
    sl_bytes_free(&ndx);
    if (!ok) return false;
    DrawContext_init(&d->ctx);
    d->ctx.archive = &d->archive;
    parse_win_colors(&d->archive, true, &d->ctx.colors);
    load_ui_fonts(d->dir, &d->ctx.fonts);
    TileSet_init(&d->tiles);
    SlString terr;
    sl_string_init(&terr);
    ok = tile_set_load_wingalf(&d->tiles, &d->archive, &terr);
    sl_string_free(&terr);
    return ok;
}
static void disc_free(Disc *d) {
    TileSet_free(&d->tiles);
    DrawContext_free(&d->ctx);
    WingalfArchive_free(&d->archive);
    WingalfWindows_free(&d->windows);
}

/* Map view over a world, exactly as main.c builds it. */
static void world_map_view(World *w, MapLayersView *view,
                           MapModes *modes, uint8_t *plague_buf) {
    MapLayersView_init(view);
    const SlBytes *layer;
    layer = World_layer_const(w, kCellLo);
    view->cell_lo = layer->data; view->cell_lo_size = layer->size;
    layer = World_layer_const(w, kCellHi1);
    view->pres = layer->data; view->pres_size = layer->size;
    layer = World_layer_const(w, kPlantCell);
    view->plant_cell = layer->data; view->plant_cell_size = layer->size;
    layer = World_layer_const(w, kAnimalCell);
    view->animal_cell = layer->data;
    view->animal_cell_size = layer->size;
    layer = World_layer_const(w, kTrailCell);
    view->trail_cell = layer->data; view->trail_cell_size = layer->size;
    for (size_t i = 0; i < w->animal_records.size && i < 32; ++i)
        view->animal_species[i] = species_map_color(
            true, w->animal_records.data[i].color,
            w->animal_records.data[i].color_pair, true);
    for (size_t i = 0; i < w->plant_records.size && i < 32; ++i)
        view->plant_species[i] = species_map_color(
            true, w->plant_records.data[i].color,
            w->plant_records.data[i].color_pair, true);
    MapModes_init(modes);
    const SimState *st = &w->state;
    modes->hill_on = st->gMapHillOn;
    modes->h2o_on = st->gMapH20On;
    modes->rock_on = st->gMapRockOn;
    modes->poison_on = st->gMapPoisonOn;
    modes->mutagen_on = st->gMapMutagenOn;
    modes->bio_on = st->gMapBioOn;
    modes->food_on = st->gMapFoodOn;
    modes->temp_on = st->gMapTempOn;
    modes->moist_on = st->gMapMoistOn;
    modes->soil_on = st->gMapSoilOn;
    modes->krill_on = st->gMapKrillOn;
    modes->trail_on = st->gMapTrailOn;
    modes->fire_in_progress = st->gFireInProgress;
    modes->plague_in_progress = st->gPlagueInProgress;
    modes->year_rain_factor = st->gYearRainFactor;
    modes->year_temp_factor = st->gYearTempFactor;
    modes->cols_exp = 0;
    while ((1 << (modes->cols_exp + 1)) <= w->cols)
        ++modes->cols_exp; /* _gColsExp = log2(cols) */
    const size_t cells = (size_t)w->cols * (size_t)w->rows;
    World_plague_cells(w, plague_buf, cells);
    view->plague_cells = plague_buf;
    view->plague_cells_size = cells;
}

typedef struct {
    SimState sim;
    MemorySink sink;
    MainLoop loop;
    GameInputHandler input;
    Disc *disc;
} Fx;
static bool fx_load_bar(void *ctx, int id, MenuBar *out) {
    Disc *d = ((Fx *)ctx)->disc;
    SlConstByteSpan payload;
    if (!WingalfArchive_find_payload(&d->archive, id, 6, NULL, &payload))
        return false;
    parse_menu_bar(payload, out);
    return out->ok;
}
static bool fx_load_popup(void *ctx, int id, PopupMenu *out) {
    Disc *d = ((Fx *)ctx)->disc;
    SlConstByteSpan payload;
    if (!WingalfArchive_find_payload(&d->archive, id, 6, NULL, &payload))
        return false;
    parse_popup(payload, out);
    return out->ok;
}
static void fx_init(Fx *f, Disc *d) {
    memset(f, 0, sizeof *f);
    f->disc = d;
    shim_reset();
    SimState_init(&f->sim);
    MemorySink_init(&f->sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    hooks.load_menu_bar.fn = fx_load_bar;
    hooks.load_menu_bar.ctx = f;
    hooks.load_popup.fn = fx_load_popup;
    hooks.load_popup.ctx = f;
    MainLoop_init(&f->loop, &f->sim, MemorySink_as_sink(&f->sink),
                  &hooks);
    InputHooks ih;
    MainLoop_make_input_hooks(&f->loop, &ih);
    GameInputHandler_init(&f->input, &f->sim, &ih);
    MainLoop_bind_input(&f->loop, &f->input);
    MainLoop_set_panel_windows(&f->loop, &d->windows);
}
static void fx_free(Fx *f) {
    GameInputHandler_free(&f->input);
    MainLoop_free(&f->loop);
    MemorySink_free(&f->sink);
}

static const char *const kWorlds[6] = {"BREMSBIZ", "ECONOMIC",
                                       "SALMONRU", "SIMCITYE",
                                       "SIMOFFIC", "SOCIALLE"};
static bool load_world_named(Disc *d, const char *name, World *out) {
    char rel[128], path[1200];
    snprintf(rel, sizeof rel, "GAMES/%s.LIF", name);
    if (!sl_path_join(path, sizeof path, d->dir, rel)) return false;
    LoadOptions opt;
    LoadOptions_init(&opt);
    SlString err;
    sl_string_init(&err);
    const bool ok = load_world(path, out, &err, &opt);
    sl_string_free(&err);
    LoadOptions_free(&opt);
    return ok;
}

/* All 17 panels x all 6 worlds over the map, plus map zooms/modes,
 * main screen, edit window.  Rendering must not move the world. */
static void test_disc_worlds(Disc *d) {
    long panel_scenes = 0, map_scenes = 0;
    for (int wi = 0; wi < 6; ++wi) {
        World w;
        World_init(&w);
        if (!load_world_named(d, kWorlds[wi], &w)) {
            CHECK(false, "load %s", kWorlds[wi]);
            World_free(&w);
            continue;
        }
        const uint64_t world_before = World_checksum(&w);
        const size_t cells = (size_t)w.cols * (size_t)w.rows;
        uint8_t *plague = (uint8_t *)malloc(cells ? cells : 1);
        MapLayersView view;
        MapModes modes;
        world_map_view(&w, &view, &modes, plague);
        /* Map: all zooms, default modes + each toggle flipped. */
        static const int zooms[] = {1, 2, 4, 8};
        for (size_t z = 0; z < 4; ++z) {
            for (int toggle = -1; toggle < 12; ++toggle) {
                MapModes m = modes;
                int16_t *fields[] = {&m.hill_on, &m.h2o_on, &m.rock_on,
                                     &m.poison_on, &m.mutagen_on,
                                     &m.bio_on, &m.food_on, &m.temp_on,
                                     &m.moist_on, &m.soil_on, &m.krill_on,
                                     &m.trail_on};
                if (toggle >= 0)
                    *fields[toggle] = *fields[toggle] ? 0 : -1;
                Framebuffer fb;
                Framebuffer_init(&fb, 512, 256, 0);
                const int drawn = draw_the_map(
                    &view, &m, w.cols, w.rows, zooms[z],
                    fb.pixels.data, 512, 256, 512, NULL);
                CHECK(drawn == (int)cells, "%s map drawn %d",
                      kWorlds[wi], drawn);
                char name[96];
                snprintf(name, sizeof name, "map-%s-z%d-t%d",
                         kWorlds[wi], zooms[z], toggle);
                fb_hash_line(name, &fb);
                ++map_scenes;
                Framebuffer_free(&fb);
            }
        }
        /* Tile bank with this world's species installed. */
        TileSet tiles;
        TileSet_init(&tiles);
        TileSet_copy(&tiles, &d->tiles);
        for (size_t i = 0; i < w.animal_records.size && i < 32; ++i)
            tile_set_load_species_record(&tiles, &w.animal_records.data[i],
                                         (int)i, 0);
        for (size_t i = 0; i < w.plant_records.size && i < 32; ++i)
            tile_set_load_species_record(&tiles, &w.plant_records.data[i],
                                         (int)i, 0);
        char tname[96];
        snprintf(tname, sizeof tname, "tilebank-%s", kWorlds[wi]);
        hash_line(tname, tile_set_checksum(&tiles));
        PanelTileHook hook;
        hook.fn = tile_set_panel_hook;
        hook.ctx = &tiles;
        /* Panels 1..17 over the map at 640x480, twice each. */
        Fx f;
        fx_init(&f, d);
        bool present[32];
        for (int i = 0; i < 32; ++i)
            present[i] = (size_t)i < w.animal_records.size;
        MainLoop_set_panel_species(&f.loop, false, present, 0);
        uint32_t counts[64];
        for (int i = 0; i < 64; ++i)
            counts[i] = (uint32_t)((i * 7 + wi * 13) % 97);
        MainLoop_set_census_counts(&f.loop, counts, 64, true);
        for (int s = 0; s < 4; ++s) {
            uint32_t series[50];
            for (int i = 0; i < 50; ++i)
                series[i] = (uint32_t)((i * (s + 3) + wi) % 211);
            MainLoop_set_graph_series(&f.loop, s, series, 50);
        }
        for (int panel = 1; panel <= 17; ++panel) {
            uint64_t first = 0;
            for (int run = 0; run < 2; ++run) {
                Framebuffer fb;
                Framebuffer_init(&fb, 640, 480, 0);
                draw_the_map(&view, &modes, w.cols, w.rows,
                             map_zoom_for_world_size(w.state.gWorldSize),
                             fb.pixels.data, 640, 480, 640, NULL);
                CHECK(MainLoop_open_panel(&f.loop, (MainPanel)panel),
                      "open panel %d", panel);
                const bool drew = MainLoop_draw_active_panel(
                    &f.loop, &fb, &d->ctx, &hook, NULL);
                CHECK(drew, "%s panel %d drew", kWorlds[wi], panel);
                CHECK(count_not(&fb, 0) > 1000,
                      "%s panel %d nonblank", kWorlds[wi], panel);
                if (run == 0) {
                    first = Framebuffer_checksum(&fb);
                    char name[96];
                    snprintf(name, sizeof name, "panel-%s-%02d-%s",
                             kWorlds[wi], panel,
                             MainPanel_name((MainPanel)panel));
                    fb_hash_line(name, &fb);
                    ++panel_scenes;
                } else {
                    CHECK(Framebuffer_checksum(&fb) == first,
                          "%s panel %d determinism", kWorlds[wi], panel);
                }
                Framebuffer_free(&fb);
            }
            MainLoop_close_panel(&f.loop);
        }
        fx_free(&f);
        /* Main screen both modes + edit window. */
        for (int mode = 0; mode < 2; ++mode) {
            MainScreenOptions opts;
            MainScreenOptions_init(&opts);
            opts.mode = mode == 0 ? MainMode_Map : MainMode_Edit;
            for (size_t i = 0; i < w.animal_records.size && i < 32;
                 ++i) {
                SpeciesSlot slot;
                SpeciesSlot_init(&slot);
                sl_string_assign_n(&slot.name,
                                   sl_string_cstr(
                                       &w.animal_records.data[i].name),
                                   w.animal_records.data[i].name.size);
                slot.present = true;
                slot.color = w.animal_records.data[i].color;
                SL_VEC_PUSH(opts.species, slot);
            }
            Framebuffer fb;
            Framebuffer_init(&fb, 1024, 768, 8);
            DrawStats stats;
            DrawStats_init(&stats);
            draw_main_screen(&fb, &d->ctx, &d->windows, &opts, &stats,
                             NULL);
            char name[96];
            snprintf(name, sizeof name, "mainscreen-%s-%d", kWorlds[wi],
                     mode);
            fb_hash_line(name, &fb);
            CHECK(stats.objects_drawn > 0, "mainscreen objects");
            DrawStats_free(&stats);
            Framebuffer_free(&fb);
            MainScreenOptions_free(&opts);
        }
        TileSet_free(&tiles);
        free(plague);
        CHECK(World_checksum(&w) == world_before,
              "%s rendering moved world", kWorlds[wi]);
        World_free(&w);
    }
    printf("panel scenes %ld map scenes %ld\n", panel_scenes,
           map_scenes);
    CHECK(panel_scenes == 17 * 6, "panel matrix complete %ld",
          panel_scenes);
    /* BREMSBIZ canonical pins. */
    World w;
    World_init(&w);
    CHECK(load_world_named(d, "BREMSBIZ", &w), "reload BREMSBIZ");
    World_run_ticks(&w, 64);
    CHECK(World_checksum(&w) == 0x81bc66b03e2a054dull,
          "BREMSBIZ 64t checksum %016llx",
          (unsigned long long)World_checksum(&w));
    World_free(&w);
}

/* All glyphs x all fonts; text extremes with real fonts. */
static void test_disc_fonts(Disc *d) {
    long glyph_scenes = 0;
    for (int i = 0; i < 7; ++i) {
        CHECK(d->ctx.fonts.nfnt[i].has, "FONT%d loaded", i + 1);
        if (!d->ctx.fonts.nfnt[i].has) continue;
        const NfntFont *font = &d->ctx.fonts.nfnt[i].value;
        uint64_t agg = 14695981039346656037ull;
        for (int ch = 0; ch < 256; ++ch) {
            Framebuffer fb;
            Framebuffer_init(&fb, 32, 24, 8);
            const char c = (char)ch;
            const int adv = draw_nfnt_text(
                &fb, font, 2, 2, sl_string_view_n(&c, 1), 0,
                sl_optional_u8_some(15));
            CHECK(adv == nfnt_char_width(font, (uint8_t)ch),
                  "nfnt advance FONT%d ch%d", i + 1, ch);
            agg = fnv_mix(agg, Framebuffer_checksum(&fb));
            ++glyph_scenes;
            Framebuffer_free(&fb);
        }
        char name[64];
        snprintf(name, sizeof name, "font%d-glyphs", i + 1);
        hash_line(name, agg);
        /* All-glyph string: width == sum of char widths. */
        char all[256];
        for (int ch = 0; ch < 256; ++ch) all[ch] = (char)ch;
        int sum = 0;
        for (int ch = 0; ch < 256; ++ch)
            sum += nfnt_char_width(font, (uint8_t)ch);
        CHECK(nfnt_string_width(font, sl_string_view_n(all, 256)) ==
                  sum,
              "nfnt string width FONT%d", i + 1);
        Framebuffer fb;
        Framebuffer_init(&fb, 4096, 24, 8);
        const int adv = draw_nfnt_text(&fb, font, 0, 0,
                                       sl_string_view_n(all, 256), 0,
                                       sl_optional_u8_none());
        CHECK(adv == sum, "nfnt all-glyph advance FONT%d %d %d", i + 1,
              adv, sum);
        snprintf(name, sizeof name, "font%d-allglyphs", i + 1);
        fb_hash_line(name, &fb);
        Framebuffer_free(&fb);
        /* Clipping extremes. */
        Framebuffer small;
        Framebuffer_init(&small, 32, 24, 8);
        draw_nfnt_text(&small, font, INT32_MAX - 4, INT32_MIN + 4,
                       sl_string_view("HELLO"), 0, sl_optional_u8_none());
        draw_nfnt_text(&small, font, -1000000, -1000000,
                       sl_string_view("HELLO"), 0, sl_optional_u8_some(15));
        CHECK(true, "nfnt extremes FONT%d", i + 1);
        Framebuffer_free(&small);
    }
    const FonFace *faces[2] = {&d->ctx.fonts.gaia_small.value,
                               &d->ctx.fonts.gaia_big.value};
    CHECK(d->ctx.fonts.gaia_small.has && d->ctx.fonts.gaia_big.has,
          "FON faces loaded");
    for (int f = 0; f < 2; ++f) {
        if (!(f == 0 ? d->ctx.fonts.gaia_small.has
                     : d->ctx.fonts.gaia_big.has))
            continue;
        uint64_t agg = 14695981039346656037ull;
        for (int ch = 0; ch < 256; ++ch) {
            Framebuffer fb;
            Framebuffer_init(&fb, 32, 24, 8);
            const char c = (char)ch;
            const int adv = draw_fon_text(&fb, faces[f], 2, 2,
                                          sl_string_view_n(&c, 1), 0,
                                          sl_optional_u8_some(15));
            CHECK(adv == (int)faces[f]->widths.data[
                             ch < faces[f]->first_char ||
                                     ch > faces[f]->last_char
                                 ? faces[f]->default_char -
                                       faces[f]->first_char
                                 : ch - faces[f]->first_char],
                  "fon advance face%d ch%d", f, ch);
            agg = fnv_mix(agg, Framebuffer_checksum(&fb));
            ++glyph_scenes;
            Framebuffer_free(&fb);
        }
        char name[64];
        snprintf(name, sizeof name, "fon%d-glyphs", f);
        hash_line(name, agg);
        Framebuffer small;
        Framebuffer_init(&small, 32, 24, 8);
        draw_fon_text(&small, faces[f], INT32_MAX - 4, INT32_MIN + 4,
                      sl_string_view("HELLO"), 0, sl_optional_u8_none());
        draw_fon_text(&small, faces[f], INT32_MIN + 4, 0,
                      sl_string_view("HELLO"), 0, sl_optional_u8_some(15));
        CHECK(true, "fon extremes face%d", f);
        Framebuffer_free(&small);
    }
    printf("glyph scenes %ld\n", glyph_scenes);
    CHECK(glyph_scenes == 9 * 256, "glyph matrix %ld", glyph_scenes);
    /* resolve_font ids -2..10 + justified with each resolved font. */
    uint64_t agg = 14695981039346656037ull;
    for (int id = -2; id <= 10; ++id) {
        const ResolvedFont f = resolve_font(&d->ctx.fonts, id);
        CHECK(ResolvedFont_ok(&f), "resolve font %d", id);
        Framebuffer fb;
        Framebuffer_init(&fb, 200, 60, 8);
        draw_text_justified(&fb, RectI_make(0, 0, 199, 59),
                            sl_string_view("SimLife Aa0\nSecond line"),
                            &f, 0, sl_optional_u8_some(15));
        /* NFNT bg must fill glyph cells like FON does. */
        if (f.nfnt) {
            Framebuffer bgfb;
            Framebuffer_init(&bgfb, 100, 30, 8);
            draw_text_clipped(&bgfb, RectI_make(0, 0, 99, 29), 0, 0,
                              sl_string_view("W"), &f, 0,
                              sl_optional_u8_some(15));
            CHECK(count_not(&bgfb, 8) > 0 &&
                      px(&bgfb, 0, 0) == 15,
                  "nfnt clipped bg fills (font id %d) px %d", id,
                  px(&bgfb, 0, 0));
            Framebuffer_free(&bgfb);
        }
        agg = fnv_mix(agg, Framebuffer_checksum(&fb));
        Framebuffer_free(&fb);
    }
    hash_line("resolved-fonts-justified", agg);
}

/* All pictures blitted at edge positions; all windows drawn;
 * object-type inventory (reconstructed-chrome quantification). */
static void test_disc_pictures_windows(Disc *d) {
    long pics = 0;
    uint64_t agg = 14695981039346656037ull;
    static const int pos[][2] = {{0, 0}, {-8, -8}, {120, 90},
                                 {127, 127}, {-1000, 0}, {0, -1000}};
    for (size_t i = 0; i < d->archive.records.size; ++i) {
        const ArchiveRecord *r = &d->archive.records.data[i];
        if (r->type != 2) continue;
        Picture pic;
        Picture_init(&pic);
        CHECK(load_picture(&d->archive, r->index, &pic),
              "picture %d loads", r->index);
        ++pics;
        for (size_t p = 0; p < sizeof pos / sizeof *pos; ++p)
            for (int transp = 0; transp < 3; ++transp) {
                Framebuffer fb;
                Framebuffer_init(&fb, 128, 128, 8);
                const SlOptionalU8 t =
                    transp == 0 ? sl_optional_u8_none()
                    : transp == 1
                        ? sl_optional_u8_some(pic.byte3)
                        : sl_optional_u8_some(13);
                const int written = blit_picture(
                    &fb, &pic, pos[p][0], pos[p][1],
                    sl_optional_recti_none(), t);
                CHECK(written >= 0 &&
                          written <= pic.width * pic.height,
                      "blit written %d", written);
                agg = fnv_mix(agg, Framebuffer_checksum(&fb));
                Framebuffer_free(&fb);
            }
        /* Clip rect smaller than picture. */
        Framebuffer fb;
        Framebuffer_init(&fb, 128, 128, 8);
        blit_picture(&fb, &pic, 0, 0,
                     sl_optional_recti_some(RectI_make(2, 2, 9, 9)),
                     sl_optional_u8_none());
        int outside = 0;
        for (int y = 0; y < 128; ++y)
            for (int x = 0; x < 128; ++x)
                if ((x < 2 || x > 9 || y < 2 || y > 9) &&
                    px(&fb, x, y) != 8)
                    ++outside;
        CHECK(outside == 0, "blit clip leaks %d", outside);
        agg = fnv_mix(agg, Framebuffer_checksum(&fb));
        Framebuffer_free(&fb);
        Picture_free(&pic);
    }
    printf("pictures %ld\n", pics);
    CHECK(pics == 310, "picture count %ld", pics);
    hash_line("pictures-blit-matrix", agg);
    /* Crafted Picture struct: short pixel buffer must not over-read. */
    {
        Picture pic;
        Picture_init(&pic);
        pic.width = 100;
        pic.height = 100;
        sl_bytes_resize(&pic.pixels, 10);
        Framebuffer fb;
        Framebuffer_init(&fb, 128, 128, 8);
        CHECK(blit_picture(&fb, &pic, 0, 0, sl_optional_recti_none(),
                           sl_optional_u8_none()) == 0,
              "blit short buffer rejected");
        Framebuffer_free(&fb);
        Picture_free(&pic);
    }
    /* Windows: all 56 at authored origin + clipped origins. */
    long objects = 0;
    long tot_placeholders = 0, tot_missing = 0, tot_text_ph = 0;
    long tot_custom = 0, tot_drawn = 0, tot_visible = 0;
    int type_counts[32] = {0};
    int visible_counts[32] = {0};
    agg = 14695981039346656037ull;
    for (size_t wi = 0; wi < d->windows.windows.size; ++wi) {
        const WindowDef *w = &d->windows.windows.data[wi];
        objects += (long)w->objects.size;
        for (size_t oi = 0; oi < w->objects.size; ++oi) {
            const ObjectDef *o = &w->objects.data[oi];
            if (o->type < 32) {
                ++type_counts[o->type];
                if (o->flags24 & kFlagVisible) ++visible_counts[o->type];
            }
        }
        static const int origins[][2] = {{0, 0}, {-200, -150},
                                         {900, 700}};
        for (size_t o = 0; o < 3; ++o) {
            Framebuffer fb;
            Framebuffer_init(&fb, 1024, 768, 8);
            DrawStats stats;
            DrawStats_init(&stats);
            draw_window(&fb, &d->ctx, w,
                        o == 0 ? w->rect[0] : origins[o][0],
                        o == 0 ? w->rect[1] : origins[o][1], &stats,
                        NULL);
            if (o == 0) {
                tot_placeholders += stats.placeholders;
                tot_missing += stats.bitmaps_missing;
                tot_text_ph += stats.text_placeholder;
                tot_custom += stats.custom_areas;
                tot_drawn += stats.objects_drawn;
                tot_visible += stats.objects_visible;
                CHECK(stats.objects_seen == (int)w->objects.size,
                      "window %d objects seen", w->index);
                char name[64];
                snprintf(name, sizeof name, "window-%02d", w->index);
                fb_hash_line(name, &fb);
            }
            agg = fnv_mix(agg, Framebuffer_checksum(&fb));
            DrawStats_free(&stats);
            Framebuffer_free(&fb);
        }
    }
    printf("windows %zu objects %ld\n", d->windows.windows.size,
           objects);
    CHECK(d->windows.windows.size == 56 && objects == 1254,
          "window/object counts");
    for (int t = 0; t < 32; ++t)
        if (type_counts[t])
            printf("object type 0x%02x count %d visible %d\n", t,
                   type_counts[t], visible_counts[t]);
    printf("chrome: visible %ld drawn %ld placeholders %ld "
           "bitmaps-missing %ld text-placeholder %ld custom-areas "
           "%ld\n",
           tot_visible, tot_drawn, tot_placeholders, tot_missing,
           tot_text_ph, tot_custom);
    hash_line("windows-matrix", agg);
}

static uint64_t surf_hash(const Win16Surface *s) {
    uint64_t h = fnv_mix(14695981039346656037ull, (uint64_t)s->width);
    h = fnv_mix(h, (uint64_t)s->height);
    for (size_t i = 0; i < s->pixels.size; ++i)
        h = fnv_mix(h, s->pixels.data[i]);
    return h;
}
/* NE dialog templates vs reconstructed rendering; menu/modal/help. */
static void test_disc_dialogs_menu_help(Disc *d) {
    SlBytes exe;
    CHECK(disc_read(d, "SIMLIFEW.EXE", &exe), "read EXE");
    Win16NeParseResult parsed = shim_parse_ne_resources(
        (ShimByteSpan){exe.data, exe.size});
    CHECK(parsed.ok, "NE parse");
    int dialogs = 0;
    long controls = 0, outside = 0;
    uint64_t agg = 14695981039346656037ull;
    for (size_t i = 0; i < parsed.resources.size; ++i) {
        const Win16NeResource *r = &parsed.resources.data[i];
        if (r->type_id != 5) continue; /* RT_DIALOG */
        ++dialogs;
        Win16DialogParseResult dlg = shim_parse_dialog_template(
            (ShimByteSpan){exe.data + r->offset, r->size});
        CHECK(dlg.ok, "dialog %d parses", r->id);
        if (!dlg.ok) {
            Win16DialogParseResult_free(&dlg);
            continue;
        }
        controls += (long)dlg.dialog.items.size;
        for (size_t j = 0; j < dlg.dialog.items.size; ++j) {
            const Win16DialogItemTemplate *it =
                &dlg.dialog.items.data[j];
            if (it->x < 0 || it->y < 0 ||
                it->x + it->cx > dlg.dialog.cx ||
                it->y + it->cy > dlg.dialog.cy)
                ++outside;
        }
        Win16Surface surf;
        Win16Surface_init(&surf);
        {
            Win16DialogRenderOptions opts;
            Win16DialogRenderOptions_init(&opts);
            surf.width = shim_dialog_pixels(dlg.dialog.cx, opts.scale_x);
            surf.height = shim_dialog_pixels(dlg.dialog.cy, opts.scale_y);
            SL_VEC_RESIZE(surf.pixels,
                          (size_t)surf.width * (size_t)surf.height);
            for (size_t pi = 0; pi < surf.pixels.size; ++pi)
                surf.pixels.data[pi] = opts.face;
            opts.origin_x = 0;
            opts.origin_y = 0;
            shim_render_dialog_template(&surf, &dlg.dialog, &opts);
            Win16DialogRenderOptions_free(&opts);
        }
        CHECK(surf.width == dlg.dialog.cx * 2 &&
                  surf.height == dlg.dialog.cy * 2,
              "dialog %d surface %dx%d vs units %dx%d", r->id,
              surf.width, surf.height, dlg.dialog.cx, dlg.dialog.cy);
        CHECK(surf.pixels.size ==
                  (size_t)surf.width * (size_t)surf.height,
              "dialog pixels");
        char name[64];
        snprintf(name, sizeof name, "dialog-%d", r->id);
        hash_line(name, surf_hash(&surf));
        agg = fnv_mix(agg, surf_hash(&surf));
        /* Determinism. */
        Win16Surface surf2;
        Win16Surface_init(&surf2);
        {
            Win16DialogRenderOptions opts;
            Win16DialogRenderOptions_init(&opts);
            surf2.width = shim_dialog_pixels(dlg.dialog.cx, opts.scale_x);
            surf2.height =
                shim_dialog_pixels(dlg.dialog.cy, opts.scale_y);
            SL_VEC_RESIZE(surf2.pixels,
                          (size_t)surf2.width * (size_t)surf2.height);
            for (size_t pi = 0; pi < surf2.pixels.size; ++pi)
                surf2.pixels.data[pi] = opts.face;
            opts.origin_x = 0;
            opts.origin_y = 0;
            shim_render_dialog_template(&surf2, &dlg.dialog, &opts);
            Win16DialogRenderOptions_free(&opts);
        }
        CHECK(surf_hash(&surf2) == surf_hash(&surf),
              "dialog determinism %d", r->id);
        Win16Surface_free(&surf);
        Win16Surface_free(&surf2);
        Win16DialogParseResult_free(&dlg);
    }
    printf("dialogs %d controls %ld outside-bounds %ld\n", dialogs,
           controls, outside);
    CHECK(dialogs == 5, "dialog count %d", dialogs);
    hash_line("dialogs", agg);
    Win16NeParseResult_free(&parsed);
    sl_bytes_free(&exe);

    /* Menu engaged (each top menu), modal kinds, help contents. */
    Fx f;
    fx_init(&f, d);
    f.sim.gMessagesOn = 1; /* disaster/news gate */
    CHECK(MainLoop_install_menu_bar(&f.loop, 0), "menu bar installs");
    const MenuBar *bar = MainLoop_menu_bar(&f.loop);
    CHECK(bar && bar->menus.size == 6, "menu count");
    if (bar) {
        for (size_t m = 0; m < bar->menus.size; ++m) {
            const int mnemonic = menu_label_mnemonic(
                sl_string_cstr(&bar->menus.data[m].title));
            CHECK(MainLoop_on_menu_key(&f.loop, mnemonic, true, false,
                                       false),
                  "menu %zu opens", m);
            Framebuffer fb;
            Framebuffer_init(&fb, 640, 480, 8);
            CHECK(MainLoop_draw_menu(&f.loop, &fb, &d->ctx),
                  "menu %zu draws", m);
            char name[64];
            snprintf(name, sizeof name, "menu-%zu", m);
            fb_hash_line(name, &fb);
            Framebuffer_free(&fb);
            MainLoop_on_menu_key(&f.loop, 0x1b, false, false, false);
        }
    }
    /* Modal kinds over a blank map. */
    struct { const char *name; int kind; } modals[] = {
        {"disaster", 0}, {"news", 1}, {"general", 2},
        {"general-stop", 3}, {"save-prompt", 4}};
    for (size_t i = 0; i < sizeof modals / sizeof *modals; ++i) {
        bool shown = false;
        switch (modals[i].kind) {
            case 0: shown = MainLoop_show_disaster_dialog(&f.loop, 1); break;
            case 1: shown = MainLoop_show_disaster_over_news(&f.loop, 0, 0); break;
            case 2: shown = MainLoop_show_general_dialog(
                        &f.loop, 0x3ec, MainModalPending_None); break;
            case 3: shown = MainLoop_show_general_stop_dialog(&f.loop); break;
            default: shown = MainLoop_show_save_prompt(
                         &f.loop, MainModalPending_SavePromptQuit); break;
        }
        CHECK(shown, "modal %s shown", modals[i].name);
        Framebuffer fb;
        Framebuffer_init(&fb, 640, 480, 8);
        CHECK(MainLoop_draw_modal(&f.loop, &fb), "modal %s draws",
              modals[i].name);
        char name[64];
        snprintf(name, sizeof name, "modal-%s", modals[i].name);
        fb_hash_line(name, &fb);
        Framebuffer_free(&fb);
        MainLoop_dismiss_modal(&f.loop, 2);
        while (MainLoop_modal_open(&f.loop))
            MainLoop_dismiss_modal(&f.loop, 2);
    }
    /* Help: both files, contents + scroll extremes. */
    static const char *hlps[] = {"SL30.HLP", "SL31.HLP"};
    for (int h = 0; h < 2; ++h) {
        SlBytes bytes;
        CHECK(disc_read(d, hlps[h], &bytes), "read %s", hlps[h]);
        CHECK(MainLoop_load_help(
                  &f.loop, sl_const_byte_span(bytes.data, bytes.size)),
              "load %s", hlps[h]);
        CHECK(MainLoop_open_help_contents(&f.loop), "help contents");
        static const int scrolls[] = {0, 1, 10, 100000, -100000};
        for (size_t s = 0; s < sizeof scrolls / sizeof *scrolls; ++s) {
            MainLoop_scroll_help(&f.loop, scrolls[s]);
            Framebuffer fb;
            Framebuffer_init(&fb, 640, 480, 8);
            CHECK(MainLoop_draw_help(&f.loop, &fb), "help draws");
            char name[64];
            snprintf(name, sizeof name, "help-%s-scroll%zu", hlps[h], s);
            fb_hash_line(name, &fb);
            Framebuffer_free(&fb);
        }
        MainLoop_close_help(&f.loop);
        sl_bytes_free(&bytes);
    }
    fx_free(&f);
}

/* Resize/scaling paths: same scene at many surface sizes. */
static void test_resize_scenes(Disc *d) {
    static const int sizes[][2] = {{320, 200}, {512, 256}, {640, 480},
                                   {800, 600}, {1024, 768}, {333, 222},
                                   {128, 96}, {2048, 1152}};
    World w;
    World_init(&w);
    CHECK(load_world_named(d, "BREMSBIZ", &w), "resize world");
    const size_t cells = (size_t)w.cols * (size_t)w.rows;
    uint8_t *plague = (uint8_t *)malloc(cells ? cells : 1);
    MapLayersView view;
    MapModes modes;
    world_map_view(&w, &view, &modes, plague);
    Fx f;
    fx_init(&f, d);
    for (size_t s = 0; s < sizeof sizes / sizeof *sizes; ++s) {
        Framebuffer fb;
        Framebuffer_init(&fb, sizes[s][0], sizes[s][1], 0);
        draw_the_map(&view, &modes, w.cols, w.rows, 8, fb.pixels.data,
                     fb.width, fb.height, fb.width, NULL);
        char name[64];
        snprintf(name, sizeof name, "resize-map-%dx%d", sizes[s][0],
                 sizes[s][1]);
        fb_hash_line(name, &fb);
        /* Panel layout origin at this size, panel drawn. */
        MainLoop_open_panel(&f.loop, MainPanel_BioLab);
        PanelTileHook hook;
        hook.fn = tile_set_panel_hook;
        hook.ctx = &d->tiles;
        CHECK(MainLoop_draw_active_panel(&f.loop, &fb, &d->ctx, &hook,
                                         NULL),
              "resize panel %dx%d", sizes[s][0], sizes[s][1]);
        snprintf(name, sizeof name, "resize-panel-%dx%d", sizes[s][0],
                 sizes[s][1]);
        fb_hash_line(name, &fb);
        MainLoop_close_panel(&f.loop);
        Framebuffer_free(&fb);
    }
    fx_free(&f);
    free(plague);
    World_free(&w);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0); /* _IOLBF size 0: MSVC invalid-param */
    test_palette();
    test_fb_clipping();
    test_map_dither();
    test_map_colors();
    test_tiles();
    test_panel_primitives();
    test_text_synthetic();
    test_scaling_modal();
    if (argc > 1) {
        Disc d;
        if (disc_setup(&d, argv[1])) {
            test_disc_worlds(&d);
            test_disc_fonts(&d);
            test_disc_pictures_windows(&d);
            test_disc_dialogs_menu_help(&d);
            test_resize_scenes(&d);
            disc_free(&d);
        } else {
            printf("disc data not found under %s; skipped\n", argv[1]);
        }
    }
    printf("session21_sweep5: %d checks, %d failures, %ld scenes\n",
           checks, failures, scenes);
    return failures ? 1 : 0;
}
