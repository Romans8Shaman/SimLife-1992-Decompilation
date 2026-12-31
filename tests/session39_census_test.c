/* Session 39: census-family graphical rotation.
 * Three proven defects, each checked at the pixel property a
 * player sees:
 *  1. draw_window filled the panel background from the client
 *     origin instead of the frame object rect (real frames sit
 *     at client (-2,-18)), shifting every panel background
 *     (+2,+18) -- a grey strip below/right of each panel that
 *     erased the map legend labels under the Attractor.
 *  2. Census Graphs: hidden intermediate numeric axis labels
 *     (max < 5) were left as the authored "%ld" objects'
 *     default "0" text, so the axis read 1,0,0,0,0,0.
 *  3. Evaluation drew an invented magenta outline around
 *     every picture (all-true visibility feed), reading as
 *     debug boxes over the artwork. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "test_compat.h"
#include "census_graph.h"
#include "ui_draw.h"

static int g_checks, g_failures;
#define CHECK(c, ...) do { ++g_checks; if (!(c)) { ++g_failures; \
    printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); \
    printf("\n"); } } while (0)

static void make_obj(ObjectDef *o, int index, int type, int l, int t,
                     int r, int b) {
    static const uint8_t tail[] = {9, 9, 0, 0};
    ObjectDef_init(o);
    o->index = index;
    o->type = (uint8_t)type;
    o->flags24 = kFlagVisible;
    sl_bytes_append(&o->tail, tail, sizeof tail);
    o->client_rect[0] = (int16_t)l;
    o->client_rect[1] = (int16_t)t;
    o->client_rect[2] = (int16_t)r;
    o->client_rect[3] = (int16_t)b;
    o->rect_resolved = true;
}

static void init_ctx(DrawContext *ctx) {
    DrawContext_init(ctx);
    SL_VEC_RESIZE(ctx->colors.entries, 25);
    for (size_t i = 0; i < ctx->colors.entries.size; ++i) {
        ColorEntry_init(&ctx->colors.entries.data[i]);
        ctx->colors.entries.data[i].fg = 0;
        ctx->colors.entries.data[i].bg = 8;
    }
    /* Frame/label colour entry 9: black on colour 7, so a fill
     * is distinguishable from the framebuffer's colour 8. */
    ctx->colors.entries.data[9].bg = 7;
}

static uint8_t px(const Framebuffer *fb, int x, int y) {
    uint8_t v = 0xff;
    Framebuffer_get_pixel(fb, x, y, &v);
    return v;
}

static void test_frame_background(void) {
    WindowDef w;
    WindowDef_init(&w);
    w.index = 23; /* Attractor */
    w.rect[0] = 195; w.rect[1] = 140; w.rect[2] = 439; w.rect[3] = 404;
    ObjectDef o;
    make_obj(&o, 0, 0, -2, -18, 100, 80);
    SL_VEC_PUSH(w.objects, o);
    DrawContext ctx;
    init_ctx(&ctx);
    Framebuffer fb;
    Framebuffer_init(&fb, 300, 300, 8);
    draw_window(&fb, &ctx, &w, 50, 50, NULL, NULL);
    CHECK(px(&fb, 48, 32) == 7, "fill covers frame top-left");
    CHECK(px(&fb, 150, 130) == 7, "fill covers frame bottom-right");
    CHECK(px(&fb, 50, 131) == 8,
          "no fill strip below frame (got %d)", px(&fb, 50, 131));
    CHECK(px(&fb, 50, 148) == 8,
          "no fill 18px below frame (got %d)", px(&fb, 50, 148));
    CHECK(px(&fb, 151, 50) == 8,
          "no fill strip right of frame (got %d)", px(&fb, 151, 50));
    CHECK(px(&fb, 47, 50) == 8, "no fill left of frame");
    Framebuffer_free(&fb);
    DrawContext_free(&ctx);
    WindowDef_free(&w);
}

static void test_graph_labels_blanked(void) {
    WindowDef w;
    WindowDef_init(&w);
    w.index = 20; /* Graphs */
    for (int i = 0; i < 0x32; ++i) {
        ObjectDef o;
        make_obj(&o, i, 1, 0, 0, 1, 1);
        SL_VEC_PUSH(w.objects, o);
    }
    /* Graph plot object 0x1402 and numeric labels 0x142c..0x1431
     * (objects vector index = low byte). */
    int16_t *g = w.objects.data[0x02].client_rect;
    g[0] = 40; g[1] = 10; g[2] = 200; g[3] = 110;
    for (int i = 0; i < 6; ++i) {
        const int idx = census_graph_numeric_label_object(i) & 0xff;
        int16_t *r = w.objects.data[idx].client_rect;
        r[0] = 210; r[1] = (int16_t)(10 + i * 18);
        r[2] = 240; r[3] = (int16_t)(24 + i * 18);
    }
    DrawContext ctx;
    init_ctx(&ctx);
    Framebuffer fb;
    Framebuffer_init(&fb, 300, 200, 9); /* stale "0" text colour */
    CensusGraphSeries slots[CENSUS_GRAPH_SLOTS];
    for (int s = 0; s < CENSUS_GRAPH_SLOTS; ++s)
        CensusGraphSeries_init(&slots[s]);
    slots[0].label_mode = 1;
    slots[0].all_down = true;
    slots[0].sel = 3;
    slots[0].values[0] = 1; /* label_max 1 < 5: intermediates hidden */
    const uint32_t eco[6] = {0, 0, 0, 0, 0, 0};
    draw_census_graph_overlay(&fb, &ctx, &w, 0, 0, slots, eco, NULL,
                              NULL);
    /* Intermediate labels (values index 1..4) must be blanked to
     * the label background (7), not left stale (9).  Their rect
     * rows are i=1..4 in numeric_values order; the object order
     * differs, so check every label rect except top/bottom by
     * scanning all six: at least the four intermediates blank. */
    int blanked = 0;
    for (int i = 0; i < 6; ++i)
        if (px(&fb, 225, 17 + i * 18) == 7) blanked++;
    CHECK(blanked >= 4, "intermediate labels blanked (%d/6)", blanked);
    Framebuffer_free(&fb);

    /* No numeric series at all: whole numeric axis blanked. */
    Framebuffer_init(&fb, 300, 200, 9);
    for (int s = 0; s < CENSUS_GRAPH_SLOTS; ++s)
        slots[s].label_mode = 3;
    draw_census_graph_overlay(&fb, &ctx, &w, 0, 0, slots, eco, NULL,
                              NULL);
    blanked = 0;
    for (int i = 0; i < 6; ++i)
        if (px(&fb, 225, 17 + i * 18) == 7) blanked++;
    CHECK(blanked == 6, "numeric axis fully blanked (%d/6)", blanked);
    Framebuffer_free(&fb);
    DrawContext_free(&ctx);
    WindowDef_free(&w);
}

static void test_evaluation_no_outlines(void) {
    WindowDef w;
    WindowDef_init(&w);
    w.index = 21; /* Evaluation */
    for (int i = 0; i < 0x14; ++i) {
        ObjectDef o;
        make_obj(&o, i, i == 0x13 ? 1 : 6, 10 + i * 5, 10,
                 30 + i * 5, 40);
        SL_VEC_PUSH(w.objects, o);
    }
    int16_t *score = w.objects.data[0x13].client_rect;
    score[0] = 100; score[1] = 60; score[2] = 280; score[3] = 110;
    DrawContext ctx;
    init_ctx(&ctx);
    Framebuffer fb;
    Framebuffer_init(&fb, 300, 200, 8);
    CensusEvaluationData data;
    CensusEvaluationData_init(&data);
    for (int i = 0; i < 16; ++i) data.object_visible[i] = true;
    data.score = 1758;
    data.rating_title = "Rating";
    const int drawn =
        draw_census_evaluation_overlay(&fb, &ctx, &w, 0, 0, &data,
                                       NULL);
    CHECK(drawn > 0, "evaluation overlay still draws score block");
    size_t magenta = 0;
    for (size_t i = 0; i < fb.pixels.size; ++i)
        if (fb.pixels.data[i] == 0xd) magenta++;
    CHECK(magenta == 0, "no magenta picture outlines (%zu px)",
          magenta);
    Framebuffer_free(&fb);
    DrawContext_free(&ctx);
    WindowDef_free(&w);
}

int main(void) {
    test_frame_background();
    test_graph_labels_blanked();
    test_evaluation_no_outlines();
    printf("session39 census: %d checks, %d failures\n", g_checks,
           g_failures);
    return g_failures ? 1 : 0;
}
