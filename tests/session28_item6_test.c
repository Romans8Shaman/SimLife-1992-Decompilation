/* Session 28 item 6: performance / interaction.
 *
 * Frame pacing, render cost per surface, input-latency proxies,
 * large-population GUI responsiveness, resize/scaling, timer
 * coalescing, redraw dirty-region efficiency.  Measurements are
 * printed (bench lines); assertions are the regressions for the
 * bugs proven and fixed in this item plus loose order-of-
 * magnitude budgets (scaled under ASan) so a return to the old
 * costs fails without timing flake:
 *
 *  - History panel was ~66 ms/frame: draw_text_clipped copied
 *    the whole clip rect per label pixel-by-pixel (get/set).
 *    Now row memcpy into a reused temp; blit_picture writes
 *    rows directly; font glyph writes are direct.
 *  - Timer starvation: SDL/Win32 pollers generated the timer
 *    only on an empty queue, so a continuous mouse stream
 *    froze the frame.  platform_queue_timer_if_due enqueues a
 *    due timer behind queued input.
 *  - Input->draw latency was up to a full 34 ms timer period
 *    (draw only on timer); main.c now draws immediately after
 *    input in windowed until-quit mode (throttled 8 ms, no
 *    tick) -- main.c-static, covered here by the queue/timer
 *    helpers it relies on, not by driving the shipped loop.
 *  - Resize stretched the surface to fill the window
 *    (aspect distortion, linear-filtered on SDL); present now
 *    letterboxes (nearest) and mouse/warp map through the
 *    same rect.  SDL2 SIZE_CHANGED (maximize/restore) was
 *    ignored, leaving mouse mapping stale.
 *  - Present malloc'd 1.27 MB + palette-converted + uploaded
 *    the full surface every frame (Win32 also cloned the
 *    framebuffer and created a DIB/DC per present); buffers
 *    are cached, conversion is LUT-based, and an unchanged
 *    frame at an unchanged window size is skipped.
 *  - Tile-bank readback FNV-checksummed 128 KB twice + copied
 *    it every timer frame; memcmp gates the copies now
 *    (main.c-static; the memcmp-vs-FNV cost is benched here).
 *  - DrawContext_picture linear-scanned its cache per blit;
 *    binary search now (disc arm benches repeated lookups).
 *
 * argv[1] = disc dir (optional).  Without it the synthetic
 * arms run (letterbox/timer/present/blit/text/queue/dawdle).
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_compat.h"

#include "c_util.h"
#include "game_state_io.h"
#include "lifemap.h"
#include "platform.h"
#include "render.h"
#include "ui_draw.h"
#include "world.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...) do { ++g_checks; if (!(cond)) { \
    ++g_failures; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_UNDEFINED__)
#define BUDGET_SCALE 20.0
#else
#define BUDGET_SCALE 1.0
#endif

static double now_ms(void) {
    /* steady_now_ms (platform): timespec_get/TIME_UTC are not
     * declared by mingw/MSVC headers.  ms resolution is enough
     * for the printed benches and loose budgets. */
    return (double)steady_now_ms();
}
/* Print ms/op; fail only past budget_ms (order-of-magnitude). */
static void bench(const char *name, int iters, double elapsed_ms,
                  double budget_ms) {
    const double per = elapsed_ms / (iters > 0 ? iters : 1);
    printf("bench %-44s %8.3f ms/op (%d iters)\n", name, per, iters);
    CHECK(per < budget_ms * BUDGET_SCALE,
          "%s %.3f ms/op over budget %.3f", name, per,
          budget_ms * BUDGET_SCALE);
}

/* ---- letterbox / scaling ------------------------------------ */
static void test_letterbox(void) {
    static const struct { int ww, wh; } sizes[] = {
        {640, 498}, {1280, 996}, {320, 249}, {1920, 1080},
        {800, 1200}, {64, 50}, {1, 1}, {3840, 2160},
        {641, 499}, {10000, 100}, {100, 10000}, {639, 497},
    };
    for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; ++i) {
        const int ww = sizes[i].ww, wh = sizes[i].wh;
        PlatformLetterbox b = platform_letterbox(ww, wh, 640, 498);
        CHECK(b.w >= 1 && b.h >= 1 && b.x >= 0 && b.y >= 0 &&
                  b.x + b.w <= ww && b.y + b.h <= wh,
              "letterbox %dx%d inside window (%d,%d %dx%d)", ww, wh,
              b.x, b.y, b.w, b.h);
        CHECK(b.x == (ww - b.w) / 2 && b.y == (wh - b.h) / 2,
              "letterbox %dx%d centred", ww, wh);
        /* Aspect preserved within one destination pixel. */
        const int64_t lhs = (int64_t)b.w * 498;
        const int64_t rhs = (int64_t)b.h * 640;
        const int64_t diff = lhs > rhs ? lhs - rhs : rhs - lhs;
        CHECK(diff <= 640, "letterbox %dx%d aspect %dx%d", ww, wh,
              b.w, b.h);
        /* One axis always fills the window (unless clamped). */
        CHECK(b.w == ww || b.h == wh || ww == 1 || wh == 1,
              "letterbox %dx%d fills an axis", ww, wh);
        /* Surface corners map inside; bar centres map outside
         * (when bars exist on that axis). */
        CHECK(platform_letterbox_map_coord(b.x, b.x, b.w, 640) == 0,
              "letterbox %dx%d left edge", ww, wh);
        CHECK(platform_letterbox_map_coord(b.x + b.w - 1, b.x, b.w,
                                           640) >= 0 &&
                  platform_letterbox_map_coord(b.x + b.w - 1, b.x,
                                               b.w, 640) < 640,
              "letterbox %dx%d right edge", ww, wh);
        if (b.x > 0)
            CHECK(platform_letterbox_map_coord(b.x - 1, b.x, b.w,
                                               640) < 0,
                  "letterbox %dx%d left bar outside", ww, wh);
        if (b.y > 0)
            CHECK(platform_letterbox_map_coord(b.y - 1, b.y, b.h,
                                               498) < 0,
                  "letterbox %dx%d top bar outside", ww, wh);
        /* Unmap lands inside the box; map(unmap(c)) is c when
         * upscaling, within one dest pixel's surface span when
         * downscaling. */
        for (int c = 0; c < 640; c += 37) {
            const int wx =
                platform_letterbox_unmap_coord(c, b.x, b.w, 640);
            CHECK(wx >= b.x && wx < b.x + b.w,
                  "unmap %dx%d c=%d -> %d in box", ww, wh, c, wx);
            const int back =
                platform_letterbox_map_coord(wx, b.x, b.w, 640);
            const int span = 640 / b.w + 1;
            CHECK(back <= c && c - back <= span,
                  "roundtrip %dx%d c=%d back=%d span=%d", ww, wh, c,
                  back, span);
            if (b.w >= 1280)
                CHECK(back == c, "2x upscale roundtrip exact %dx%d c=%d",
                      ww, wh, c);
        }
    }
    /* Degenerate sizes: identity / window rect, no crash. */
    PlatformLetterbox b = platform_letterbox(0, 0, 640, 498);
    CHECK(b.w == 0 && b.h == 0, "letterbox 0x0");
    b = platform_letterbox(800, 600, 0, 0);
    CHECK(b.w == 800 && b.h == 600 && b.x == 0 && b.y == 0,
          "letterbox degenerate surface");
    CHECK(platform_letterbox_map_coord(123, 0, 0, 640) == 123,
          "map degenerate identity");
    CHECK(platform_letterbox_map_coord(-100000, 0, 640, 640) ==
              -32768,
          "map clamps int16");
    /* Exact-size identity (the common case is unchanged). */
    for (int c = -5; c < 645; c += 53)
        CHECK(platform_letterbox_map_coord(c, 0, 640, 640) == c,
              "identity map %d", c);
}

/* ---- timer coalescing / starvation -------------------------- */
static void test_timer_queue(void) {
    PlatformEventQueue q;
    PlatformTimer t;
    PlatformEvent e, out;
    PlatformEventQueue_init(&q);
    PlatformTimer_init(&t);
    PlatformTimer_start(&t, 1000, 34);
    CHECK(!platform_queue_timer_if_due(&t, &q, 1033),
          "timer not due yet");
    CHECK(PlatformEventQueue_empty(&q), "queue empty before due");
    /* Flood of keys queued before the deadline: the due timer
     * must still enqueue (starvation regression) behind them. */
    PlatformEvent_init(&e);
    e.type = PlatformEventType_KeyDown;
    for (int i = 0; i < 100; ++i) {
        e.key = i;
        PlatformEventQueue_push(&q, &e);
    }
    CHECK(platform_queue_timer_if_due(&t, &q, 1034),
          "due timer enqueues behind input flood");
    CHECK(PlatformEventQueue_size(&q) == 101, "flood + timer size");
    for (int i = 0; i < 100; ++i) {
        CHECK(PlatformEventQueue_pop(&q, &out) &&
                  out.type == PlatformEventType_KeyDown &&
                  out.key == i,
              "flood order preserved %d", i);
    }
    CHECK(PlatformEventQueue_pop(&q, &out) &&
              out.type == PlatformEventType_Timer &&
              out.timestamp_ms == 1034,
          "timer reached after finite flood");
    /* Behind by 10 intervals: one firing per call, successive
     * calls catch up (main.c coalesces to one frame). */
    int firings = 0;
    while (platform_queue_timer_if_due(&t, &q, 1034 + 340)) {
        ++firings;
        CHECK(PlatformEventQueue_pop(&q, &out) &&
                  out.type == PlatformEventType_Timer,
              "catch-up firing %d", firings);
        if (firings > 20) break;
    }
    CHECK(firings == 10, "catch-up firings %d == 10", firings);
    /* Disabled timer never fires. */
    PlatformTimer_stop(&t);
    CHECK(!platform_queue_timer_if_due(&t, &q, 999999),
          "stopped timer silent");
    PlatformEventQueue_free(&q);

    /* Mouse-move coalescing bounds the flood: 10000 moves, one
     * pending, latest position wins. */
    PlatformEventQueue_init(&q);
    PlatformEvent_init(&e);
    e.type = PlatformEventType_MouseMove;
    const double t0 = now_ms();
    for (int i = 0; i < 10000; ++i) {
        e.x = i;
        PlatformEventQueue_push(&q, &e);
    }
    bench("event queue move flood x10000", 1, now_ms() - t0, 50.0);
    CHECK(PlatformEventQueue_size(&q) == 1, "moves coalesced");
    CHECK(PlatformEventQueue_pop(&q, &out) && out.x == 9999,
          "latest move wins");
    PlatformEventQueue_free(&q);

    /* Dawdle cap: no catch-up spiral at any speed/elapsed. */
    for (int speed = 0; speed <= 5; ++speed) {
        DawdlePlan plan = dawdle_plan((int16_t)speed, 1000000);
        CHECK(plan.loop_count <= 4,
              "dawdle speed %d loop %lld capped", speed,
              (long long)plan.loop_count);
    }
}

/* ---- present helpers ---------------------------------------- */
static void test_present_helpers(void) {
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 498, 8);
    uint8_t *prev = malloc(fb.pixels.size);
    memcpy(prev, fb.pixels.data, fb.pixels.size);
    CHECK(platform_present_unchanged(prev, 640, 498, 640, 498, &fb,
                                     640, 498),
          "unchanged frame skips");
    CHECK(!platform_present_unchanged(prev, 640, 498, 640, 498, &fb,
                                      1280, 996),
          "resize re-presents");
    fb.pixels.data[12345] ^= 1;
    CHECK(!platform_present_unchanged(prev, 640, 498, 640, 498, &fb,
                                      640, 498),
          "one changed pixel re-presents");
    fb.pixels.data[12345] ^= 1;
    CHECK(!platform_present_unchanged(NULL, 640, 498, 640, 498, &fb,
                                      640, 498),
          "no prev re-presents");
    CHECK(!platform_present_unchanged(prev, 320, 498, 640, 498, &fb,
                                      640, 498),
          "surface size change re-presents");
    /* LUT matches default_palette conversion exactly. */
    uint32_t lut[256];
    platform_palette_argb_lut(lut);
    Palette pal;
    default_palette(&pal);
    for (int i = 0; i < 256; ++i) {
        Rgb c = pal.entries[i];
        const uint32_t want = (0xffu << 24) | ((uint32_t)c.r << 16) |
                              ((uint32_t)c.g << 8) | (uint32_t)c.b;
        CHECK(lut[i] == want, "lut[%d]", i);
    }
    /* Bench: unchanged check + LUT conversion vs old costs. */
    double t0 = now_ms();
    volatile long sink = 0;
    for (int i = 0; i < 2000; ++i)
        sink += platform_present_unchanged(prev, 640, 498, 640, 498,
                                           &fb, 640, 498);
    bench("present unchanged check 640x498", 2000, now_ms() - t0,
          1.0);
    uint32_t *argb = malloc(fb.pixels.size * 4);
    t0 = now_ms();
    for (int i = 0; i < 2000; ++i) {
        for (size_t k = 0; k < fb.pixels.size; ++k)
            argb[k] = lut[fb.pixels.data[k]];
        sink += argb[1000] & 1;
    }
    bench("present LUT convert 640x498", 2000, now_ms() - t0, 2.0);
    printf("bench sink %ld\n", (long)sink);
    free(argb);
    free(prev);
    Framebuffer_free(&fb);
}

/* ---- blit / text equivalence + cost ------------------------- */
static int blit_reference(Framebuffer *fb, const Picture *pic, int dx,
                          int dy, SlOptionalRectI clip,
                          SlOptionalU8 transparent) {
    int written = 0;
    for (int y = 0; y < pic->height; ++y)
        for (int x = 0; x < pic->width; ++x) {
            const uint8_t v =
                pic->pixels.data[(size_t)y * (size_t)pic->width +
                                 (size_t)x];
            if (transparent.has && v == transparent.value) continue;
            if (clip.has && !RectI_contains(clip.value, dx + x, dy + y))
                continue;
            if (Framebuffer_set_pixel(fb, dx + x, dy + y, v))
                ++written;
        }
    return written;
}
static void test_blit_text(void) {
    uint32_t rng = 12345;
    Picture pic;
    Picture_init(&pic);
    pic.width = 37;
    pic.height = 23;
    sl_bytes_resize(&pic.pixels, 37 * 23);
    for (size_t i = 0; i < pic.pixels.size; ++i) {
        rng = rng * 1664525u + 1013904223u;
        pic.pixels.data[i] = (uint8_t)(rng >> 24) & 0x0f;
    }
    static const struct { int dx, dy; } dsts[] = {
        {0, 0}, {100, 50}, {-10, -5}, {630, 490}, {-37, 0},
        {640, 0}, {0, -23}, {603, 475}, {-100, -100},
    };
    for (size_t d = 0; d < sizeof dsts / sizeof dsts[0]; ++d) {
        for (int variant = 0; variant < 4; ++variant) {
            Framebuffer a, b;
            Framebuffer_init(&a, 640, 498, 8);
            Framebuffer_init(&b, 640, 498, 8);
            SlOptionalRectI clip = variant & 1
                ? sl_optional_recti_some(RectI_make(50, 40, 200, 150))
                : sl_optional_recti_none();
            SlOptionalU8 tr = variant & 2
                ? sl_optional_u8_some(13)
                : sl_optional_u8_none();
            const int wa = blit_picture(&a, &pic, dsts[d].dx,
                                        dsts[d].dy, clip, tr);
            const int wb = blit_reference(&b, &pic, dsts[d].dx,
                                          dsts[d].dy, clip, tr);
            CHECK(wa == wb, "blit written dst %d,%d v%d %d==%d",
                  dsts[d].dx, dsts[d].dy, variant, wa, wb);
            CHECK(Framebuffer_checksum(&a) == Framebuffer_checksum(&b),
                  "blit pixels dst %d,%d v%d", dsts[d].dx, dsts[d].dy,
                  variant);
            Framebuffer_free(&a);
            Framebuffer_free(&b);
        }
    }
    Picture_free(&pic);

    /* Text: pixels outside clip untouched, advance exact,
     * repeat draw idempotent, big-clip cost budget (the
     * History-panel regression: ~3.1 ms/op pre-fix Release). */
    UiFonts fonts;
    UiFonts_init(&fonts);
    ResolvedFont rf = resolve_font(&fonts, 1);
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 498, 8);
    const char *text = "History: species evolved in year 12";
    const int adv = draw_text_clipped(
        &fb, RectI_make(100, 100, 279, 115), 100, 100,
        sl_string_view_n(text, strlen(text)), &rf, 0,
        sl_optional_u8_some(15));
    CHECK(adv == text_width(&rf, sl_string_view_n(text, strlen(text))),
          "text advance %d", adv);
    bool outside_ok = true;
    for (int y = 0; y < 498 && outside_ok; ++y)
        for (int x = 0; x < 640; ++x) {
            if (x >= 100 && x <= 279 && y >= 100 && y <= 115)
                continue;
            if (fb.pixels.data[(size_t)y * 640 + (size_t)x] != 8) {
                outside_ok = false;
                break;
            }
        }
    CHECK(outside_ok, "text clip leaves outside untouched");
    const uint64_t sum1 = Framebuffer_checksum(&fb);
    draw_text_clipped(&fb, RectI_make(100, 100, 279, 115), 100, 100,
                      sl_string_view_n(text, strlen(text)), &rf, 0,
                      sl_optional_u8_some(15));
    CHECK(Framebuffer_checksum(&fb) == sum1, "text redraw idempotent");
    double t0 = now_ms();
    volatile long sink = 0;
    for (int i = 0; i < 500; ++i)
        sink += draw_text_clipped(
            &fb, RectI_make(0, 0, 639, 497), 8, 2,
            sl_string_view_n("Species name label", 18), &rf, 0,
            sl_optional_u8_some(15));
    bench("draw_text_clipped clip640x498", 500, now_ms() - t0, 1.0);
    /* History-like: 20 lines, panel-sized clip each. */
    t0 = now_ms();
    for (int frame = 0; frame < 100; ++frame)
        for (int line = 0; line < 20; ++line)
            sink += draw_text_clipped(
                &fb, RectI_make(120, 135, 560, 474), 130,
                140 + line * 16,
                sl_string_view_n("Year 12: a species evolved", 26),
                &rf, 0, sl_optional_u8_some(15));
    bench("history-like 20 lines panel clip", 100, now_ms() - t0,
          5.0);
    printf("bench sink %ld\n", (long)sink);
    Framebuffer_free(&fb);
    UiFonts_free(&fonts);
}

/* ---- disc arms: SOCIALLE + populated max -------------------- */
static bool load_disc_world(const char *disc, const char *game,
                            World *w) {
    char path[1200];
    SlString err;
    sl_string_init(&err);
    LoadOptions opt;
    LoadOptions_init(&opt);
    opt.seed.has = true;
    opt.seed.value = 20261222;
    World_init(w);
    snprintf(path, sizeof path, "%s/SIMLIFE/GAMES/%s.LIF", disc, game);
    bool ok = load_world(path, w, &err, &opt);
    if (!ok) {
        snprintf(path, sizeof path, "%s/GAMES/%s.LIF", disc, game);
        ok = load_world(path, w, &err, &opt);
    }
    if (!ok)
        printf("note: disc load %s failed: %s\n", game,
               err.data ? err.data : "?");
    sl_string_free(&err);
    LoadOptions_free(&opt);
    return ok;
}

static void bench_map(World *w, const char *label) {
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 498, 8);
    MapLayersView view;
    MapLayersView_init(&view);
    view.cell_lo = World_layer_const(w, kCellLo)->data;
    view.cell_lo_size = World_layer_const(w, kCellLo)->size;
    view.pres = World_layer_const(w, kCellHi1)->data;
    view.pres_size = World_layer_const(w, kCellHi1)->size;
    view.plant_cell = World_layer_const(w, kPlantCell)->data;
    view.plant_cell_size = World_layer_const(w, kPlantCell)->size;
    view.animal_cell = World_layer_const(w, kAnimalCell)->data;
    view.animal_cell_size = World_layer_const(w, kAnimalCell)->size;
    view.trail_cell = World_layer_const(w, kTrailCell)->data;
    view.trail_cell_size = World_layer_const(w, kTrailCell)->size;
    for (int i = 0; i < 32; ++i) {
        view.animal_species[i].active = true;
        view.animal_species[i].color_single = 9;
        view.animal_species[i].color_pair = 10;
        view.plant_species[i].active = true;
        view.plant_species[i].color_single = 2;
        view.plant_species[i].color_pair = 3;
    }
    MapModes modes;
    MapModes_init(&modes);
    modes.bio_on = 1;
    modes.hill_on = 1;
    modes.h2o_on = 1;
    modes.rock_on = 1;
    modes.food_on = 1;
    modes.trail_on = 1;
    modes.temp_on = 1;
    modes.moist_on = 1;
    modes.soil_on = 1;
    modes.krill_on = 1;
    modes.cols_exp = 0;
    while ((1 << (modes.cols_exp + 1)) <= w->cols) ++modes.cols_exp;
    const int zoom = map_zoom_for_world_size(w->state.gWorldSize);
    char name[96];
    snprintf(name, sizeof name, "draw_the_map %s zoom%d all-layers",
             label, zoom);
    double t0 = now_ms();
    volatile long sink = 0;
    for (int i = 0; i < 1000; ++i)
        sink += draw_the_map(&view, &modes, w->cols, w->rows, zoom,
                             fb.pixels.data + 168 * 640 + 120, 512,
                             256, 640, NULL);
    bench(name, 1000, now_ms() - t0, 5.0);
    printf("bench sink %ld fb checksum %016llx\n", (long)sink,
           (unsigned long long)Framebuffer_checksum(&fb));
    Framebuffer_free(&fb);
}

static void test_disc(const char *disc) {
    World w;
    if (!load_disc_world(disc, "SOCIALLE", &w)) {
        CHECK(false, "SOCIALLE loads");
        return;
    }
    printf("SOCIALLE %dx%d species a=%zu p=%zu alive a=%zu p=%zu\n",
           w.cols, w.rows, w.animal_records.size,
           w.plant_records.size, World_animal_alive(&w),
           World_plant_alive(&w));
    bench_map(&w, "SOCIALLE");
    double t0 = now_ms();
    World_run_ticks(&w, 500);
    bench("SOCIALLE tick (growing pop)", 500, now_ms() - t0, 34.0);
    printf("SOCIALLE after 500 ticks alive a=%zu p=%zu\n",
           World_animal_alive(&w), World_plant_alive(&w));
    bench_map(&w, "SOCIALLE grown");
    World_free(&w);

    /* Populated max: 32+32 species x populate-400 (the dialog
     * clamp), then tick + map + member scans at that size. */
    if (!load_disc_world(disc, "SOCIALLE", &w)) {
        CHECK(false, "SOCIALLE reloads");
        return;
    }
    for (int i = (int)w.animal_records.size; i < 32; ++i) {
        char nm[24];
        snprintf(nm, sizeof nm, "Animal%d", i);
        World_initialize_species(&w, true, (int16_t)i, nm);
    }
    for (int i = (int)w.plant_records.size; i < 32; ++i) {
        char nm[24];
        snprintf(nm, sizeof nm, "Plant%d", i);
        World_initialize_species(&w, false, (int16_t)i, nm);
    }
    t0 = now_ms();
    long placed = 0;
    for (int i = 0; i < 32; ++i)
        placed += World_populate_species(&w, true, i, 400, 0x18, 10);
    for (int i = 0; i < 32; ++i)
        placed += World_populate_species(&w, false, i, 400, 0x18, 9);
    bench("populate 32+32 species x400", 1, now_ms() - t0, 5000.0);
    printf("max-pop placed=%ld alive a=%zu p=%zu members a=%zu "
           "p=%zu\n",
           placed, World_animal_alive(&w), World_plant_alive(&w),
           w.animal_member_species.size, w.plant_member_species.size);
    CHECK(placed > 5000, "max-pop placed %ld", placed);
    bench_map(&w, "max-pop");
    t0 = now_ms();
    World_run_ticks(&w, 100);
    bench("max-pop tick", 100, now_ms() - t0, 34.0);
    printf("max-pop after 100 ticks alive a=%zu p=%zu\n",
           World_animal_alive(&w), World_plant_alive(&w));
    /* GUI responsiveness proxy: census/panel member scans. */
    t0 = now_ms();
    volatile long sink = 0;
    for (int i = 0; i < 200; ++i)
        sink += (long)(World_animal_alive(&w) + World_plant_alive(&w));
    bench("alive scans max-pop", 200, now_ms() - t0, 1.0);
    printf("bench sink %ld\n", (long)sink);
    World_free(&w);
}

int main(int argc, char **argv) {
    test_letterbox();
    test_timer_queue();
    test_present_helpers();
    test_blit_text();
    if (argc > 1)
        test_disc(argv[1]);
    else
        printf("note: no disc dir, SOCIALLE/max-pop arms skipped\n");
    printf("session28_item6_test: %d checks, %d failures\n", g_checks,
           g_failures);
    return g_failures ? 1 : 0;
}
