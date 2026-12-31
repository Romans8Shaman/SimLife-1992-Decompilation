/* Session 25: main-screen visual regressions.
 * the maintainer's screenshot showed the bare map bitmap with no menu,
 * dashboard or status.  Pin: menu bar draws while disengaged,
 * main-screen composite honours its origin offset, terrain
 * palette indices resolve to the original land/water colours,
 * and a map cell stays within its zoom square. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "lifemap.h"
#include "menu_ui.h"
#include "render.h"
#include "ui_draw.h"
#include "ui_panels.h"

static int checks = 0, failures = 0;
#define CHECK(cond, ...) do { ++checks; if (!(cond)) { ++failures; \
    printf("FAIL %s:%d ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

static int count_color(const Framebuffer *fb, int x0, int y0, int x1,
                       int y1, uint8_t color) {
    int n = 0;
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            uint8_t px = 0;
            if (Framebuffer_get_pixel(fb, x, y, &px) && px == color)
                ++n;
        }
    return n;
}

static void test_menu_always_visible(void) {
    MenuBar bar;
    MenuBar_init(&bar);
    bar.ok = true;
    const char *titles[] = {"&File", "&Edit", "&Simulation",
                            "&Speed", "&Windows", "&Disasters"};
    for (int i = 0; i < 6; ++i) {
        Menu menu;
        Menu_init(&menu);
        sl_string_assign(&menu.title, titles[i]);
        SL_VEC_PUSH(bar.menus, menu);
    }
    MenuUi ui;
    MenuUi_init(&ui);
    CHECK(!ui.engaged, "menu starts disengaged");
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 498, 8);
    DrawContext ctx;
    DrawContext_init(&ctx);
    CHECK(MenuUi_draw(&ui, &bar, NULL, &fb, &ctx),
          "disengaged menu bar draws");
    /* White bar with black title ink across the top 18 rows. */
    CHECK(count_color(&fb, 0, 0, 639, 17, 15) > 8000,
          "menu bar background present");
    CHECK(count_color(&fb, 0, 0, 400, 17, 0) > 100,
          "menu title ink present");
    CHECK(count_color(&fb, 0, 18, 639, 40, 15) == 0,
          "no dropdown while disengaged");
    DrawContext_free(&ctx);
    Framebuffer_free(&fb);
    MenuUi_free(&ui);
    MenuBar_free(&bar);
}

static void test_palette_and_cell_bounds(void) {
    Rgb rgb[16];
    windows_rgb16(rgb);
    /* _GetMapColors: land index 6 (teal), water index 4 (navy). */
    CHECK(rgb[6].r == 0 && rgb[6].g == 128 && rgb[6].b == 128,
          "land palette teal");
    CHECK(rgb[4].r == 0 && rgb[4].g == 0 && rgb[4].b == 128,
          "water palette navy");
    /* Edit-viewport rectangle is red (oracle), palette index 9;
     * index 12 is bright blue (2026-12-27 screenshot defect). */
    CHECK(rgb[9].r == 255 && rgb[9].g == 0 && rgb[9].b == 0,
          "viewport palette red");
    Framebuffer vfb;
    Framebuffer_init(&vfb, 200, 160, 8);
    draw_edit_viewport_rect(&vfb, RectI_make(10, 10, 185, 153));
    CHECK(count_color(&vfb, 0, 0, 199, 159, 9) > 1000,
          "viewport rectangle drawn red");
    CHECK(count_color(&vfb, 0, 0, 199, 159, 12) == 0,
          "viewport rectangle not blue");
    Framebuffer_free(&vfb);
    /* One zoom-8 cell paints exactly its 8x8 square. */
    uint8_t pixels[64 * 64];
    memset(pixels, 8, sizeof pixels);
    draw_map_cell(pixels, 64, 64, 64, 2, 3, 8, 0x66, 0x66);
    int painted = 0;
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x) {
            if (pixels[y * 64 + x] == 6) {
                ++painted;
                CHECK(x >= 16 && x < 24 && y >= 24 && y < 32,
                      "cell pixel %d,%d inside zoom square", x, y);
            }
        }
    CHECK(painted == 64, "zoom-8 cell paints 64px, got %d", painted);
}

static void test_composite_offset(void) {
    /* Empty window set: composite at an offset must not clear or
     * paint outside its (empty) windows; background preserved. */
    WingalfWindows windows;
    WingalfWindows_init(&windows);
    DrawContext ctx;
    DrawContext_init(&ctx);
    MainScreenOptions opts;
    MainScreenOptions_init(&opts);
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 498, 8);
    draw_main_screen_at(&fb, &ctx, &windows, &opts, NULL, NULL, 0, 18);
    CHECK(count_color(&fb, 0, 0, 639, 497, 8) == 640 * 498,
          "offset composite preserves background");
    Framebuffer_free(&fb);
    MainScreenOptions_free(&opts);
    DrawContext_free(&ctx);
    WingalfWindows_free(&windows);
}

int main(void) {
    test_menu_always_visible();
    test_palette_and_cell_bounds();
    test_composite_offset();
    printf("session25_main_screen_test: %d checks, %d failures\n",
           checks, failures);
    return failures ? 1 : 0;
}
