// Tests for the session-4 platform/render slice: framebuffer,
// palette, grid drawing, PPM bytes, FNV-1a checksum, event queue,
// timer abstraction, headless backend, and file-path helpers.
// Expected values are computed independently in this file (e.g. the
// FNV-1a recomputation below), not copied from the implementation.

#include <ctype.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/platform.h"
#include "../src/font.h"
#include "../src/lifemap.h"
#include "../src/render.h"


static int failures = 0;
static int checks = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        ++checks;                                                       \
        if (!(cond)) {                                                  \
            ++failures;                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                               \
    } while (0)
#define CHECK_EQ(a, b)                                                  \
    do {                                                                \
        ++checks;                                                       \
        long long va_ = (long long)(a);                      \
        long long vb_ = (long long)(b);                      \
        if (va_ != vb_) {                                               \
            ++failures;                                                 \
            printf("FAIL %s:%d: %s=%lld != %s=%lld\n", __FILE__,   \
                        __LINE__, #a, va_, #b, vb_);                    \
        }                                                               \
    } while (0)

static bool pixel_is(const Framebuffer *fb, int x, int y, uint8_t want) {
    uint8_t v = 0;
    return Framebuffer_get_pixel(fb, x, y, &v) && v == want;
}
static bool bytes_equal(const SlBytes *a, const SlBytes *b) {
    return a->size == b->size &&
           (a->size == 0 || memcmp(a->data, b->data, a->size) == 0);
}

// Independent FNV-1a 64 recomputation over the documented byte order:
// width (4 LE bytes), height (4 LE bytes), then palette indices.
static uint64_t fnv1a_frame(int w, int h, const uint8_t *pixels,
                            size_t count) {
    uint64_t hash = 14695981039346656037ull;
    for (int shift = 0; shift < 32; shift += 8) {
        hash ^= (uint8_t)(((uint32_t)w >> shift) & 0xffu);
        hash *= 1099511628211ull;
    }
    for (int shift = 0; shift < 32; shift += 8) {
        hash ^= (uint8_t)(((uint32_t)h >> shift) & 0xffu);
        hash *= 1099511628211ull;
    }
    for (size_t i = 0; i < count; ++i) {
        hash ^= pixels[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

static void test_framebuffer(void) {
    Framebuffer fb; Framebuffer_init(&fb, 4, 3, 7);
    CHECK_EQ(fb.width, 4);
    CHECK_EQ(fb.height, 3);
    CHECK_EQ(fb.pixels.size, 12);
    for (size_t i = 0; i < fb.pixels.size; ++i) CHECK_EQ(fb.pixels.data[i], 7);

    CHECK(Framebuffer_set_pixel(&fb, 0, 0, 1));
    CHECK(Framebuffer_set_pixel(&fb, 3, 2, 2));
    CHECK(!Framebuffer_set_pixel(&fb, -1, 0, 3));   // clipped, no crash
    CHECK(!Framebuffer_set_pixel(&fb, 4, 0, 3));
    CHECK(!Framebuffer_set_pixel(&fb, 0, 3, 3));
    CHECK(pixel_is(&fb, 0, 0, 1));
    CHECK(pixel_is(&fb, 3, 2, 2));
    CHECK(pixel_is(&fb, 1, 1, 7));
    CHECK(!pixel_is(&fb, -1, -1, 0) && !Framebuffer_get_pixel(&fb, -1, -1, &(uint8_t){0}));
    CHECK(!pixel_is(&fb, 4, 2, 0) && !Framebuffer_get_pixel(&fb, 4, 2, &(uint8_t){0}));

    Framebuffer_clear(&fb, 0);
    Framebuffer_fill_rect(&fb, 1, 1, 2, 2, 9);
    CHECK(pixel_is(&fb, 0, 0, 0));
    CHECK(pixel_is(&fb, 1, 1, 9));
    CHECK(pixel_is(&fb, 2, 2, 9));
    CHECK(pixel_is(&fb, 3, 2, 0));
    // Partially off-screen rect clips instead of wrapping.
    Framebuffer_fill_rect(&fb, -2, -2, 3, 3, 5);  // covers only (0,0)
    CHECK(pixel_is(&fb, 0, 0, 5));
    CHECK(pixel_is(&fb, 1, 0, 0));
    Framebuffer_fill_rect(&fb, 0, 0, 0, 3, 6);    // no-op
    Framebuffer_fill_rect(&fb, 0, 0, 4, -1, 6);   // no-op
    CHECK(pixel_is(&fb, 0, 0, 5));

    Framebuffer empty; Framebuffer_init(&empty, 0, 5, 0);
    CHECK(Framebuffer_empty(&empty));
    CHECK_EQ(empty.width, 0);
    CHECK(!Framebuffer_set_pixel(&empty, 0, 0, 1));
    Framebuffer negative; Framebuffer_init(&negative, -3, -3, 0);
    CHECK(Framebuffer_empty(&negative));
    Framebuffer_free(&fb);
    Framebuffer_free(&empty);
    Framebuffer_free(&negative);
}

static void test_palette(void) {
    // Lifted _rgb 14:0x08fc / _egargb 14:0x08bc (notes/map_rendering.md).
    Rgb rgb[16];
    windows_rgb16(rgb);
    CHECK(Rgb_equal(rgb[0], (Rgb){0, 0, 0}));
    CHECK(Rgb_equal(rgb[1], (Rgb){128, 0, 0}));
    CHECK(Rgb_equal(rgb[6], (Rgb){0, 128, 128}));   // land colour index
    CHECK(Rgb_equal(rgb[8], (Rgb){192, 192, 192}));
    CHECK(Rgb_equal(rgb[15], (Rgb){255, 255, 255}));
    Rgb ega[16];
    ega_rgb16(ega);
    CHECK(Rgb_equal(ega[1], (Rgb){0, 0, 170}));
    CHECK(Rgb_equal(ega[6], (Rgb){170, 85, 0}));
    CHECK(Rgb_equal(ega[15], (Rgb){255, 255, 255}));

    // _InitPalette: 16-colour / non-palette displays get _rgb only.
    RgbVec pal16; RgbVec_init(&pal16);
    init_palette_entries(16, true, &pal16);
    CHECK_EQ(pal16.size, 16);
    CHECK(Rgb_equal(pal16.data[9], rgb[9]));
    {
        RgbVec t; RgbVec_init(&t);
        init_palette_entries(256, false, &t);
        CHECK_EQ(t.size, 16);
        RgbVec_free(&t);
    }
    // 256-colour palette display: 236 entries, _rgb first, _egargb
    // at 16..31, reversed tables at the end, _rgb[i%15] cycling in
    // the middle.
    RgbVec pal256; RgbVec_init(&pal256);
    init_palette_entries(256, true, &pal256);
    CHECK_EQ(pal256.size, 236);
    for (size_t i = 0; i < 16; ++i) {
        CHECK(Rgb_equal(pal256.data[i], rgb[i]));
        CHECK(Rgb_equal(pal256.data[16 + i], ega[i]));
        CHECK(Rgb_equal(pal256.data[235 - i], rgb[15 - i]));
        CHECK(Rgb_equal(pal256.data[236 - 17 - i], ega[15 - i]));
    }
    CHECK(Rgb_equal(pal256.data[100], rgb[100 % 15]));
    {
        RgbVec t; RgbVec_init(&t);
        init_palette_entries(256, true, &t);
        CHECK(t.size == pal256.size &&
              memcmp(t.data, pal256.data, t.size * sizeof *t.data) == 0);
        RgbVec_free(&t);
    }

    Palette palette; Palette_init(&palette);
    default_palette(&palette);
    CHECK_EQ(sizeof palette.entries / sizeof palette.entries[0], 256);
    /* Session 33: entries 32..63 are the readable-map palette
     * (port addition over unused padding); every other entry
     * still equals the lifted _InitPalette construction. */
    for (size_t i = 0; i < pal256.size; ++i)
        if (i < 32 || i >= 64)
            CHECK(Rgb_equal(palette.entries[i], pal256.data[i]));
    {
        Palette t; Palette_init(&t);
        default_palette(&t);
        CHECK(memcmp(t.entries, palette.entries,
                     sizeof palette.entries) == 0);  // deterministic
    }
    RgbVec_free(&pal16);
    RgbVec_free(&pal256);
}

static void test_map_rendering(void) {
    // _ConvColor / species colour remap (Mac -> Windows palette).
    CHECK_EQ(conv_color(0x25, 10), 0x25);  // table[5] == 5
    CHECK_EQ(conv_color(0x20, 10), 0x2f);  // table[0] == 15
    CHECK_EQ(conv_color(0x20, 8), 0x20);   // only depth 10 remaps
    const SpeciesMapColor sp = species_map_color(true, 0, 0x12, true);
    CHECK(sp.active);
    CHECK_EQ(sp.color_single, 13);  // load remap idx0 (7:0x20d2)
    CHECK_EQ(sp.color_pair, (11 << 4) | 9);
    CHECK_EQ(map_zoom_for_world_size(0), 8);
    CHECK_EQ(map_zoom_for_world_size(1), 4);
    CHECK_EQ(map_zoom_for_world_size(4), 2);
    CHECK_EQ(map_zoom_for_world_size(2), 0);  // invalid: no draw
    CHECK_EQ(map_zoom_for_world_size(0x10), 1);
    CHECK_EQ(map_cols_for_zoom(8), 64);
    CHECK_EQ(map_cols_for_zoom(1), 512);

    // Synthetic 2x2 world exercising priority + dither + quadrants.
    // cellLo quadrants encode moist/temp/soil/krill in bits 0x38.
    uint8_t cell_lo[4] = {0x40, 0x38, 0x10, 0x08};
    uint8_t pres[4] = {0x08, 0, 7, 0};  // alt, -, house, -
    uint8_t plant[4] = {0, 0x80, 0, 0};
    uint8_t animal[4] = {0, 0, 0, 0x81};
    uint8_t trail[4] = {0, 0, 0, 0};
    MapLayersView layers; MapLayersView_init(&layers);
    layers.cell_lo = cell_lo; layers.cell_lo_size = 4;
    layers.pres = pres; layers.pres_size = 4;
    layers.plant_cell = plant; layers.plant_cell_size = 4;
    layers.animal_cell = animal; layers.animal_cell_size = 4;
    layers.trail_cell = trail; layers.trail_cell_size = 4;
    layers.plant_species[0] = (SpeciesMapColor){true, 2, 0x22};
    layers.animal_species[1] = (SpeciesMapColor){true, 9, 0x99};
    MapModes modes; MapModes_init(&modes);
    modes.cols_exp = 1;

    // Cell 0: wet (0x44) beats altitude.
    MapCellValues v = get_map_cell_values(&layers, &modes, 0, 0, 0);
    CHECK_EQ(v.alt, 0x08);
    CHECK_EQ(v.wet, 0x40);
    MapCellColors c = get_map_colors(&layers, &v, &modes, 0, 8);
    CHECK_EQ(c.colors1, 0x44);
    CHECK_EQ(c.colors2, 0x44);
    // Cell 1: plant stage bits 0x60 are zero, so no plant; land 0x66.
    v = get_map_cell_values(&layers, &modes, 1, 0, 1);
    CHECK(!v.plant_here);
    c = get_map_colors(&layers, &v, &modes, 1, 8);
    CHECK_EQ(c.colors1, 0x66);
    // Cell 2: house artifact.
    v = get_map_cell_values(&layers, &modes, 2, 1, 0);
    CHECK(v.art_house);
    CHECK_EQ(get_map_colors(&layers, &v, &modes, 2, 8).colors1, 0x11);
    // Cell 3: animal species colour pair; zoom 1 uses single colour.
    v = get_map_cell_values(&layers, &modes, 3, 1, 1);
    CHECK(v.orgot_here);
    CHECK_EQ(get_map_colors(&layers, &v, &modes, 3, 8).colors1, 0x99);
    CHECK_EQ(get_map_colors(&layers, &v, &modes, 3, 1).colors1, 9);
    // Gradient mode: temp from quadrant (row&~1, col|1) = cell 1.
    modes.temp_on = -1;
    v = get_map_cell_values(&layers, &modes, 0, 0, 0);
    CHECK_EQ(v.temp, 0x38);
    // Altitude still beats temp; clear pres alt via hill off.
    modes.hill_on = 0;
    v = get_map_cell_values(&layers, &modes, 0, 0, 0);
    CHECK_EQ(v.alt, 0);
    // Wet still beats temp; turn h2o off too.
    modes.h2o_on = 0;
    v = get_map_cell_values(&layers, &modes, 0, 0, 0);
    c = get_map_colors(&layers, &v, &modes, 0, 8);
    CHECK_EQ(c.colors1, 0x11);  // temp table index 7
    CHECK_EQ(c.colors2, 0x11);

    // Checkerboard dither: top-left pixel is c2, parity alternates;
    // only low nibbles of the raw colour bytes are used.
    Framebuffer fb; Framebuffer_init(&fb, 16, 16, 0);
    render_draw_map_cell(&fb, 0, 0, 8, 0x11, 0x99, 0, 0);
    CHECK(pixel_is(&fb, 0, 0, 9));
    CHECK(pixel_is(&fb, 1, 0, 1));
    CHECK(pixel_is(&fb, 0, 1, 1));
    CHECK(pixel_is(&fb, 1, 1, 9));
    // Zoom 1 parity: (col+row) odd -> colors1, even -> colors2.
    Framebuffer fb1; Framebuffer_init(&fb1, 4, 4, 0);
    render_draw_map_cell(&fb1, 0, 0, 1, 0x11, 0x99, 0, 0);
    render_draw_map_cell(&fb1, 1, 0, 1, 0x11, 0x99, 0, 0);
    CHECK(pixel_is(&fb1, 0, 0, 9));
    CHECK(pixel_is(&fb1, 1, 0, 1));

    // Full-map determinism + dirty-bit redraw semantics.
    MapModes_init(&modes);
    modes.cols_exp = 1;
    SlBytes pix; sl_bytes_init(&pix); sl_bytes_resize(&pix, 16 * 16);
    CHECK_EQ(draw_the_map(&layers, &modes, 2, 2, 8, pix.data, 16, 16,
                          16, NULL),
             4);
    SlBytes pix2; sl_bytes_init(&pix2); sl_bytes_resize(&pix2, 16 * 16);
    draw_the_map(&layers, &modes, 2, 2, 8, pix2.data, 16, 16, 16, NULL);
    CHECK(bytes_equal(&pix, &pix2));
    uint8_t dirty[4] = {0x04, 0, 0x04, 0};
    SlBytes pix3; sl_bytes_init(&pix3); sl_bytes_resize(&pix3, 16 * 16);
    CHECK_EQ(draw_the_map(&layers, &modes, 2, 2, 8, pix3.data, 16, 16, 16, dirty),
             2);
    CHECK_EQ(dirty[0], 0);  // bit cleared
    CHECK_EQ(dirty[2], 0);
    Framebuffer_free(&fb);
    Framebuffer_free(&fb1);
    sl_bytes_free(&pix); sl_bytes_free(&pix2); sl_bytes_free(&pix3);
}

static void nfnt_be16(SlBytes *nfnt, int v) {
    SL_VEC_PUSH(*nfnt, (uint8_t)(v >> 8));
    SL_VEC_PUSH(*nfnt, (uint8_t)v);
}

static void test_font(void) {
    // Synthetic NFNT: first 0, last 1 ('\0' and '\x01'), rect 8x3,
    // row_words 1.  Glyph 1 is a 2px-wide checker in rows 0..1
    // (row 2 dropped by the rect_height-1 draw quirk).
    SlBytes nfnt; sl_bytes_init(&nfnt);
    // type, first, last, widMax, kernMax, nDescent, rectW, rectH,
    // owTLoc, ascent, descent, leading, rowWords
    {
        static const int vals[] = {0x9001, 0, 1, 4, 0, 0, 8, 3, 0, 2, 1, 0, 1};
        for (size_t i = 0; i < sizeof vals / sizeof vals[0]; ++i)
            nfnt_be16(&nfnt, vals[i]);
    }
    {
        static const uint8_t bits[] = {0x60, 0x00, 0x90, 0x00, 0xff, 0xff};
        sl_bytes_append(&nfnt, bits, sizeof bits);
    }
    {
        static const int vals[] = {0, 0, 2, 2};        // loc table
        for (size_t i = 0; i < sizeof vals / sizeof vals[0]; ++i)
            nfnt_be16(&nfnt, vals[i]);
    }
    {
        static const int vals[] = {0x0002, 0x0003, 0x0002, 0x0002};  // ow table
        for (size_t i = 0; i < sizeof vals / sizeof vals[0]; ++i)
            nfnt_be16(&nfnt, vals[i]);
    }
    NfntFont parsed; NfntFont_init(&parsed);
    const bool parsed_ok =
        parse_nfnt(sl_const_byte_span(nfnt.data, nfnt.size), &parsed);
    CHECK(parsed_ok);
    if (parsed_ok) {
        CHECK_EQ(NfntFont_glyph_count(&parsed), 2);
        CHECK_EQ(NfntFont_draw_height(&parsed), 2);
        CHECK_EQ(nfnt_char_width(&parsed, 1), 3);
        CHECK_EQ(nfnt_string_width(&parsed, sl_string_view("\x01\x01")), 6);
        Framebuffer fb; Framebuffer_init(&fb, 8, 4, 0);
        const int adv = draw_nfnt_text(&fb, &parsed, 0, 0,
                                             sl_string_view("\x01"), 15,
                                             sl_optional_u8_none());
        CHECK_EQ(adv, 3);
        CHECK(pixel_is(&fb, 0, 0, 0));
        CHECK(pixel_is(&fb, 1, 0, 15));
        CHECK(pixel_is(&fb, 0, 1, 15));
        CHECK(pixel_is(&fb, 1, 1, 0));
        CHECK(pixel_is(&fb, 0, 2, 0));
        // Deterministic.
        Framebuffer fb2; Framebuffer_init(&fb2, 8, 4, 0);
        draw_nfnt_text(&fb2, &parsed, 0, 0, sl_string_view("\x01"), 15,
                       sl_optional_u8_none());
        CHECK(Framebuffer_checksum(&fb) == Framebuffer_checksum(&fb2));
        Framebuffer_free(&fb);
        Framebuffer_free(&fb2);
    }
    {
        static const uint8_t tiny[] = {1, 2, 3};
        NfntFont t; NfntFont_init(&t);
        CHECK(!parse_nfnt(sl_const_byte_span(tiny, sizeof tiny), &t));
        NfntFont_free(&t);
        FonFaceVec faces; FonFaceVec_init(&faces);
        parse_fon(sl_const_byte_span(tiny, sizeof tiny), &faces);
        CHECK(faces.size == 0);
        FonFaceVec_free(&faces);
    }
    NfntFont_free(&parsed);
    sl_bytes_free(&nfnt);
}

static void test_draw_grid(void) {
    Framebuffer fb; Framebuffer_init(&fb, 16, 16, 0);
    const uint8_t cells[4] = {1, 2, 3, 4};
    GridView grid; GridView_init(&grid);
    grid.cols = 2;
    grid.rows = 2;
    grid.cells = cells;
    grid.cell_count = 4;
    grid.cell_w = 8;
    grid.cell_h = 8;
    CHECK_EQ(draw_grid(&fb, &grid), 4);
    CHECK(pixel_is(&fb, 0, 0, 1));
    CHECK(pixel_is(&fb, 7, 7, 1));
    CHECK(pixel_is(&fb, 8, 0, 2));
    CHECK(pixel_is(&fb, 0, 8, 3));
    CHECK(pixel_is(&fb, 15, 15, 4));

    // Negative origin: only the bottom-right cell intersects.
    Framebuffer fb2; Framebuffer_init(&fb2, 8, 8, 0);
    grid.origin_x = -8;
    grid.origin_y = -8;
    CHECK_EQ(draw_grid(&fb2, &grid), 1);
    CHECK(pixel_is(&fb2, 0, 0, 4));
    CHECK(pixel_is(&fb2, 7, 7, 4));

    // Fully off-screen, invalid views, and short buffers.
    grid.origin_x = 100;
    grid.origin_y = 0;
    CHECK_EQ(draw_grid(&fb2, &grid), 0);
    grid.origin_x = 0;
    grid.cells = NULL;
    CHECK_EQ(draw_grid(&fb2, &grid), 0);
    grid.cells = cells;
    grid.cell_w = 0;
    CHECK_EQ(draw_grid(&fb2, &grid), 0);
    grid.cell_w = 8;
    grid.cell_count = 2;  // only first row available
    Framebuffer fb3; Framebuffer_init(&fb3, 16, 16, 0);
    CHECK_EQ(draw_grid(&fb3, &grid), 2);
    CHECK(pixel_is(&fb3, 0, 8, 0));

    // Zero grid (all index 0) draws and stays black.
    SlBytes zeros; sl_bytes_init(&zeros); sl_bytes_resize(&zeros, 64 * 32);
    Framebuffer fb4; Framebuffer_init(&fb4, 512, 256, 9);
    GridView zero_grid; GridView_init(&zero_grid);
    zero_grid.cols = 64;
    zero_grid.rows = 32;
    zero_grid.cells = zeros.data;
    zero_grid.cell_count = zeros.size;
    CHECK_EQ(draw_grid(&fb4, &zero_grid), 64 * 32);
    bool all_zero = true;
    for (size_t i = 0; i < fb4.pixels.size; ++i)
        all_zero = all_zero && fb4.pixels.data[i] == 0;
    CHECK(all_zero);
    Framebuffer_free(&fb);
    Framebuffer_free(&fb2);
    Framebuffer_free(&fb3);
    Framebuffer_free(&fb4);
    sl_bytes_free(&zeros);
}

static void test_checksum_and_ppm(void) {
    Framebuffer a; Framebuffer_init(&a, 2, 2, 0);
    Framebuffer_set_pixel(&a, 0, 0, 1);
    Framebuffer_set_pixel(&a, 1, 0, 2);
    Framebuffer_set_pixel(&a, 0, 1, 3);
    Framebuffer_set_pixel(&a, 1, 1, 4);
    { static const uint8_t px[] = {1, 2, 3, 4};
    CHECK(Framebuffer_checksum(&a) == fnv1a_frame(2, 2, px, sizeof px)); }
    // Determinism: identical contents, identical checksum.
    Framebuffer b; Framebuffer_init(&b, 2, 2, 0);
    Framebuffer_set_pixel(&b, 0, 0, 1);
    Framebuffer_set_pixel(&b, 1, 0, 2);
    Framebuffer_set_pixel(&b, 0, 1, 3);
    Framebuffer_set_pixel(&b, 1, 1, 4);
    CHECK(Framebuffer_checksum(&a) == Framebuffer_checksum(&b));
    // Sensitivity: one pixel and dimensions both matter.
    Framebuffer_set_pixel(&b, 1, 1, 5);
    CHECK(Framebuffer_checksum(&a) != Framebuffer_checksum(&b));
    Framebuffer transposed; Framebuffer_init(&transposed, 1, 4, 0);
    Framebuffer_set_pixel(&transposed, 0, 0, 1);
    Framebuffer_set_pixel(&transposed, 0, 1, 2);
    Framebuffer_set_pixel(&transposed, 0, 2, 3);
    Framebuffer_set_pixel(&transposed, 0, 3, 4);
    CHECK(Framebuffer_checksum(&a) != Framebuffer_checksum(&transposed));
    { static const uint8_t px[] = {1, 2, 3, 4};
    CHECK(Framebuffer_checksum(&transposed) == fnv1a_frame(1, 4, px, sizeof px)); }

    Palette palette; Palette_init(&palette);
    default_palette(&palette);
    SlBytes ppm; sl_bytes_init(&ppm);
    Framebuffer_ppm_bytes(&a, &palette, &ppm);
    const char *header = "P6\n2 2\n255\n";
    const size_t header_size = strlen(header);
    CHECK_EQ(ppm.size, header_size + 2 * 2 * 3);
    CHECK(ppm.size >= header_size &&
          memcmp(ppm.data, header, header_size) == 0);
    // Pixel (0,0) is index 1 -> palette[1]; (1,1) is index 4.
    CHECK_EQ(ppm.data[header_size + 0], palette.entries[1].r);
    CHECK_EQ(ppm.data[header_size + 1], palette.entries[1].g);
    CHECK_EQ(ppm.data[header_size + 2], palette.entries[1].b);
    CHECK_EQ(ppm.data[header_size + 9], palette.entries[4].r);
    CHECK_EQ(ppm.data[header_size + 10], palette.entries[4].g);
    CHECK_EQ(ppm.data[header_size + 11], palette.entries[4].b);

    // write_ppm round-trips through a real file; empty fb fails.
    const char *path = "/tmp/simlife_platform_test.ppm";
    CHECK(Framebuffer_write_ppm(&a, path, &palette));
    SlBytes on_disk; sl_bytes_init(&on_disk);
    sl_read_file(path, &on_disk);
    CHECK(bytes_equal(&on_disk, &ppm));
    remove(path);
    Framebuffer empty; Framebuffer_init(&empty, 0, 0, 0);
    {
        SlBytes t; sl_bytes_init(&t);
        Framebuffer_ppm_bytes(&empty, &palette, &t);
        CHECK(t.size == 0);
        sl_bytes_free(&t);
    }
    CHECK(!Framebuffer_write_ppm(&empty, path, &palette));
    CHECK(!Framebuffer_write_ppm(&a, "/nonexistent-dir-xyz/out.ppm", &palette));
    Framebuffer_free(&a);
    Framebuffer_free(&b);
    Framebuffer_free(&transposed);
    Framebuffer_free(&empty);
    sl_bytes_free(&ppm);
    sl_bytes_free(&on_disk);
}

static void test_synthetic_grid(void) {
    SlBytes g1; sl_bytes_init(&g1); make_synthetic_grid(64, 32, 42, &g1);
    SlBytes g2; sl_bytes_init(&g2); make_synthetic_grid(64, 32, 42, &g2);
    SlBytes g3; sl_bytes_init(&g3); make_synthetic_grid(64, 32, 43, &g3);
    CHECK_EQ(g1.size, 64 * 32);
    CHECK(bytes_equal(&g1, &g2));   // deterministic for a seed
    CHECK(!bytes_equal(&g1, &g3));   // seed matters
    bool in_range = true;
    for (size_t i = 0; i < g1.size; ++i)
        in_range = in_range && g1.data[i] >= 1 && g1.data[i] <= 15;
    CHECK(in_range);
    {
        SlBytes t; sl_bytes_init(&t); make_synthetic_grid(0, 4, 1, &t);
        CHECK(t.size == 0);
        sl_bytes_free(&t);
    }
    {
        SlBytes t; sl_bytes_init(&t); make_synthetic_grid(4, -1, 1, &t);
        CHECK(t.size == 0);
        sl_bytes_free(&t);
    }
    // Seed 0 must not degenerate to a constant grid.
    SlBytes g0; sl_bytes_init(&g0); make_synthetic_grid(16, 16, 0, &g0);
    bool varied = false;
    for (size_t i = 0; i < g0.size; ++i)
        varied = varied || g0.data[i] != g0.data[0];
    CHECK(varied);
    sl_bytes_free(&g1); sl_bytes_free(&g2); sl_bytes_free(&g3);
    sl_bytes_free(&g0);
}

static void test_event_queue_and_timer(void) {
    PlatformEventQueue queue; PlatformEventQueue_init(&queue);
    CHECK(PlatformEventQueue_empty(&queue));
    {
        PlatformEvent t; PlatformEvent_init(&t);
        CHECK(!PlatformEventQueue_pop(&queue, &t));
    }
    PlatformEvent quit; PlatformEvent_init(&quit);
    quit.type = PlatformEventType_Quit;
    PlatformEvent key; PlatformEvent_init(&key);
    key.type = PlatformEventType_KeyDown;
    key.key = 27;
    PlatformEventQueue_push(&queue, &quit);
    PlatformEventQueue_push(&queue, &key);
    CHECK_EQ(PlatformEventQueue_size(&queue), 2);
    PlatformEvent first; PlatformEvent_init(&first);
    const bool first_ok = PlatformEventQueue_pop(&queue, &first);  // FIFO
    CHECK(first_ok && first.type == PlatformEventType_Quit);
    PlatformEvent second; PlatformEvent_init(&second);
    const bool second_ok = PlatformEventQueue_pop(&queue, &second);
    CHECK(second_ok && second.key == 27);
    CHECK(PlatformEventQueue_empty(&queue));
    PlatformEventQueue_push(&queue, &key);
    PlatformEventQueue_clear(&queue);
    CHECK(PlatformEventQueue_empty(&queue));
    PlatformEventQueue_free(&queue);

    PlatformTimer timer; PlatformTimer_init(&timer);
    CHECK(!PlatformTimer_running(&timer));
    CHECK(!PlatformTimer_poll(&timer, 1000));  // never started
    PlatformTimer_start(&timer, 100, 16);
    CHECK(PlatformTimer_running(&timer));
    CHECK_EQ(PlatformTimer_deadline_ms(&timer), 116);
    CHECK(!PlatformTimer_poll(&timer, 115));
    CHECK(PlatformTimer_poll(&timer, 116));
    CHECK(!PlatformTimer_poll(&timer, 116));   // one firing per interval
    CHECK_EQ(PlatformTimer_deadline_ms(&timer), 132);
    // Catch-up: deadlines 132/148/164/180 all due by t=180 (4 firings).
    CHECK(PlatformTimer_poll(&timer, 180));
    CHECK(PlatformTimer_poll(&timer, 180));
    CHECK(PlatformTimer_poll(&timer, 180));
    CHECK(PlatformTimer_poll(&timer, 180));
    CHECK(!PlatformTimer_poll(&timer, 180));
    PlatformTimer_stop(&timer);
    CHECK(!PlatformTimer_poll(&timer, 10000));
    PlatformTimer_start(&timer, 0, 0);         // interval 0 disables
    CHECK(!PlatformTimer_running(&timer));
    CHECK(!PlatformTimer_poll(&timer, 10000));
}

static void test_headless_platform(void) {
    HeadlessPlatform headless; HeadlessPlatform_init(&headless);
    PlatformWindowConfig config; PlatformWindowConfig_init(&config);
    config.width = 512;
    config.height = 256;
    CHECK(HeadlessPlatform_create_window(&headless, &config));
    CHECK_EQ(HeadlessPlatform_config(&headless)->width, 512);
    CHECK(strcmp(HeadlessPlatform_backend_name(&headless), "headless") == 0);
    CHECK_EQ(HeadlessPlatform_now_ms(&headless), 0);
    CHECK_EQ(HeadlessPlatform_frames_presented(&headless), 0);

    Framebuffer fb; Framebuffer_init(&fb, 8, 8, 3);
    CHECK(HeadlessPlatform_present(&headless, &fb));
    CHECK_EQ(HeadlessPlatform_frames_presented(&headless), 1);
    CHECK(HeadlessPlatform_last_checksum(&headless) ==
          Framebuffer_checksum(&fb));
    Framebuffer empty; Framebuffer_init(&empty, 0, 0, 0);
    CHECK(!HeadlessPlatform_present(&headless, &empty));
    CHECK_EQ(HeadlessPlatform_frames_presented(&headless), 1);

    // Injected events come back FIFO.
    PlatformEvent mouse; PlatformEvent_init(&mouse);
    mouse.type = PlatformEventType_MouseDown;
    mouse.x = 10;
    mouse.y = 20;
    mouse.button = 1;
    HeadlessPlatform_inject_event(&headless, &mouse);
    PlatformEvent event; PlatformEvent_init(&event);
    CHECK(HeadlessPlatform_poll_event(&headless, &event));
    CHECK(event.type == PlatformEventType_MouseDown);
    CHECK_EQ(event.x, 10);
    CHECK_EQ(event.button, 1);
    CHECK(!HeadlessPlatform_poll_event(&headless, &event));

    // Timer events are generated by advance_time, deterministically.
    HeadlessPlatform_set_timer(&headless, 16);
    HeadlessPlatform_advance_time(&headless, 15);
    CHECK(!HeadlessPlatform_poll_event(&headless, &event));
    HeadlessPlatform_advance_time(&headless, 1);  // now = 16, one due
    CHECK(HeadlessPlatform_poll_event(&headless, &event));
    CHECK(event.type == PlatformEventType_Timer);
    CHECK_EQ(event.timestamp_ms, 16);
    HeadlessPlatform_advance_time(&headless, 48);  // 3 more intervals
    int timers = 0;
    while (HeadlessPlatform_poll_event(&headless, &event)) {
        CHECK(event.type == PlatformEventType_Timer);
        ++timers;
    }
    CHECK_EQ(timers, 3);
    CHECK_EQ(HeadlessPlatform_now_ms(&headless), 64);
    HeadlessPlatform_set_timer(&headless, 0);  // disable
    HeadlessPlatform_advance_time(&headless, 1000);
    CHECK(!HeadlessPlatform_poll_event(&headless, &event));
    Framebuffer_free(&fb);
    Framebuffer_free(&empty);
    PlatformWindowConfig_free(&config);
    HeadlessPlatform_free(&headless);
}

static const char *path_basename_c(const char *p) {
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}
static bool path_parent_equals(const char *p, const char *dir) {
    const char *s = strrchr(p, '/');
    if (!s) return dir[0] == '\0';
    size_t n = (size_t)(s - p);
    if (n == 0) n = 1;  // root "/"
    return strlen(dir) == n && strncmp(p, dir, n) == 0;
}

static void test_factory_and_paths(void) {
    CHECK(backend_available(PlatformBackend_Headless));
    Platform *headless = create_platform(PlatformBackend_Headless);
    CHECK(headless != NULL);
    CHECK(strcmp(Platform_backend_name(headless), "headless") == 0);
    CHECK(strcmp(backend_name(PlatformBackend_Sdl), "sdl") == 0);
    CHECK(strcmp(backend_name(PlatformBackend_Win32), "win32") == 0);
    // Uncompiled backends report unavailable and construct to NULL;
    // compiled ones construct.  (Which case applies depends on the
    // build machine: no SDL / no Windows on the session-4 box.)
    {
        static const PlatformBackend backends[] = {
            PlatformBackend_Sdl, PlatformBackend_Win32};
        for (size_t i = 0; i < sizeof backends / sizeof backends[0]; ++i) {
            Platform *made = create_platform(backends[i]);
            CHECK(backend_available(backends[i]) == (made != NULL));
            if (made) Platform_destroy(made);
        }
    }
    CHECK(backend_available(default_backend()));
    Platform_destroy(headless);

    // Path helpers: non-empty, and resolve_data_file falls back to
    // the executable directory for a file that does not exist.
    SlString exe_dir = executable_dir();
    CHECK(exe_dir.size != 0);
    SlString user_dir = user_data_dir();
    CHECK(user_dir.size != 0);
    SlString missing =
        resolve_data_file("simlife-no-such-data-file-xyz.dat");
    CHECK(strcmp(path_basename_c(sl_string_cstr(&missing)),
                 "simlife-no-such-data-file-xyz.dat") == 0);
    CHECK(path_parent_equals(sl_string_cstr(&missing),
                             sl_string_cstr(&exe_dir)));
    // A file that exists in the working directory resolves to itself.
    const char *probe = "simlife_platform_test_probe.tmp";
    sl_write_file(probe, "probe", 5);
    {
        SlString resolved = resolve_data_file(probe);
        char joined[4096];
        sl_path_join(joined, sizeof joined, sl_string_cstr(&exe_dir),
                     probe);
        CHECK(strcmp(sl_string_cstr(&resolved), probe) == 0 ||
              strcmp(sl_string_cstr(&resolved), joined) == 0);
        sl_string_free(&resolved);
    }
    remove(probe);
    sl_string_free(&exe_dir);
    sl_string_free(&user_dir);
    sl_string_free(&missing);

    // Clock helpers are sane (monotonic, sleep is a no-op at 0).
    const uint64_t t0 = steady_now_ms();
    sleep_ms(0);
    sleep_ms(2);
    CHECK(steady_now_ms() >= t0);
}

int main(void) {
    test_framebuffer();
    test_palette();
    test_map_rendering();
    test_font();
    test_draw_grid();
    test_checksum_and_ppm();
    test_synthetic_grid();
    test_event_queue_and_timer();
    test_headless_platform();
    test_factory_and_paths();
    printf("platform_test: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
