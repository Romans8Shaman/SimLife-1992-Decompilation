/* Session 50: Disasters menu + Evaluation picture clicks,
 * live-driven at drawn coordinates.  Regression tests for the
 * defects driving found:
 *  - every disaster dialog was a blank white box: the WINGALF
 *    disaster art is 180x148 and the modal draw rejected
 *    pictures over 200x120;
 *  - the news (disaster-over) picture was blitted over its
 *    body text, hiding the start of every line;
 *  - Evaluation picture clicks called _ShowMessage into an
 *    unset hook (dead clicks under a "Click on pictures"
 *    hint);
 *  - MacRoman string bytes (0xc9 ellipsis etc.) rendered as
 *    accented letters through the Windows-charset Gaia FON;
 *  - the Evaluation score box clipped its fourth line. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "census_graph.h"
#include "font.h"
#include "main_loop.h"
#include "sim_state.h"
#include "sound.h"
#include "ui_draw.h"
#include "ui_panels.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...) do { ++g_checks; if (!(cond)) { \
    ++g_failures; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

static int count_color(const Framebuffer *fb, RectI r, uint8_t color) {
    int n = 0;
    for (int y = r.top; y <= r.bottom; ++y)
        for (int x = r.left; x <= r.right; ++x) {
            uint8_t px = 0;
            if (Framebuffer_get_pixel(fb, x, y, &px) && px == color)
                ++n;
        }
    return n;
}

/* Taller disaster box: drawn OK button is the hit button, and
 * the old 200px-box button centre no longer dismisses. */
static void test_disaster_geometry_and_click(void) {
    const int ok[3] = {1, 0, 0};
    RectI box, buttons[3], old_box, old_buttons[3];
    CHECK(modal_dialog_geometry_h(640, 498, ok, 1, 248, &box,
                                  buttons) == 1,
          "disaster geometry");
    CHECK(RectI_height(box) == 248, "disaster box height %d",
          RectI_height(box));
    modal_dialog_geometry(640, 498, ok, 1, &old_box, old_buttons);
    CHECK(RectI_height(old_box) == 200, "default box unchanged");
    const int cx = (buttons[0].left + buttons[0].right) / 2;
    const int cy = (buttons[0].top + buttons[0].bottom) / 2;
    CHECK(modal_dialog_hit_h(640, 498, ok, 1, 248, cx, cy) == 1,
          "drawn OK centre hits");
    const int ocy = (old_buttons[0].top + old_buttons[0].bottom) / 2;
    CHECK(modal_dialog_hit_h(640, 498, ok, 1, 248, cx, ocy) == 0,
          "old OK centre misses the taller box");

    SimState sim;
    SimState_init(&sim);
    sim.gMessagesOn = 1;
    NullSink sink;
    NullSink_init(&sink, 22050, 1);
    MainLoop loop;
    MainLoop_init(&loop, &sim, NullSink_as_sink(&sink), NULL);
    CHECK(MainLoop_show_disaster_dialog(&loop, 1), "plague opens");
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 498, 8);
    CHECK(MainLoop_draw_modal(&loop, &fb), "plague draws");
    CHECK(count_color(&fb, buttons[0], 0) > 15, "OK label ink");
    Framebuffer_free(&fb);
    CHECK(!MainLoop_on_modal_click(&loop, cx, ocy, 640, 498),
          "click above drawn OK does not dismiss");
    CHECK(loop.modal.open, "still open after missed click");
    CHECK(MainLoop_on_modal_click(&loop, cx, cy, 640, 498),
          "drawn OK dismisses");
    CHECK(!loop.modal.open, "closed after OK");
    MainLoop_free(&loop);
    NullSink_free(&sink);
}

/* Body text starts below the picture reserve, not under it. */
static void test_body_below_picture(void) {
    const int ok[3] = {1, 0, 0};
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 498, 8);
    draw_modal_dialog_layout(&fb, 1016, ok, 1, "News Flash",
                             "The plague has ended.", NULL, 0,
                             NULL, 248, 90);
    RectI box, buttons[3];
    modal_dialog_geometry_h(640, 498, ok, 1, 248, &box, buttons);
    /* Reserve region (below caption, above body): no body ink. */
    const RectI reserve = RectI_make(box.left + 8, box.top + 40,
                                     box.right - 8, box.top + 110);
    CHECK(count_color(&fb, reserve, 0) == 0,
          "no body ink inside picture reserve");
    const RectI body = RectI_make(box.left + 8, box.top + 115,
                                  box.right - 8,
                                  buttons[0].top - 8);
    CHECK(count_color(&fb, body, 0) > 50, "body ink below reserve");
    Framebuffer_free(&fb);
}

/* Evaluation picture click: hook wired by default, presents the
 * _ShowMessage value as an OK modal that dismisses cleanly. */
static void test_evaluation_message(void) {
    SimState sim;
    SimState_init(&sim);
    sim.gMessagesOn = 1;
    NullSink sink;
    NullSink_init(&sink, 22050, 1);
    MainLoop loop;
    MainLoop_init(&loop, &sim, NullSink_as_sink(&sink), NULL);
    CHECK(loop.panel.census_hooks.show_message.fn != NULL,
          "show_message hook wired at init");
    /* Caller-supplied empty hooks keep the default too. */
    CensusProcHooks empty;
    CensusProcHooks_init(&empty);
    MainLoop_set_census_hooks(&loop, &empty);
    CHECK(loop.panel.census_hooks.show_message.fn != NULL,
          "show_message default survives set_census_hooks");
    loop.panel.census_state.eval_values[0] = 42;
    CensusProcEvent ev;
    CensusProcEvent_init(&ev);
    ev.object_id = 0x1503;
    const CensusProcResult r = census_proc_handle(
        CensusWindow_Evaluation, &loop.panel.census_state, &ev,
        &loop.panel.census_hooks);
    CHECK(r.handled && r.has_message && r.message_value == 42,
          "evaluation proc reports value");
    CHECK(loop.modal.open, "picture click opens message modal");
    CHECK(loop.modal.pending == MainModalPending_EvalMessage &&
              loop.modal.code == 42,
          "modal carries the value");
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 498, 8);
    CHECK(MainLoop_draw_modal(&loop, &fb), "message draws");
    Framebuffer_free(&fb);
    CHECK(MainLoop_dismiss_modal(&loop, 1) != 0, "OK dismisses");
    CHECK(!loop.modal.open, "message closed");
    MainLoop_free(&loop);
    NullSink_free(&sink);
}

/* MacRoman punctuation through a Windows-charset FON face maps
 * to the ASCII equivalent glyph (width proves the mapping). */
static void test_fon_macroman(void) {
    FonFace face;
    FonFace_init(&face);
    face.first_char = 32;
    face.last_char = 255;
    face.default_char = '?';
    face.pix_height = 8;
    for (int i = 0; i < 224; ++i) {
        const uint16_t w = 9; /* default width */
        SL_VEC_PUSH(face.widths, w);
        const uint32_t o = 0;
        SL_VEC_PUSH(face.offsets, o);
    }
    face.widths.data['.' - 32] = 3;
    face.widths.data['"' - 32] = 5;
    face.widths.data['\'' - 32] = 2;
    face.widths.data['-' - 32] = 4;
    const char ellipsis[1] = {(char)0xc9};
    const char quote[1] = {(char)0xd2};
    const char apos[1] = {(char)0xd5};
    const char dash[1] = {(char)0xd1};
    CHECK(fon_string_width(&face, sl_string_view_n(ellipsis, 1)) ==
              3,
          "0xc9 renders as '.'");
    CHECK(fon_string_width(&face, sl_string_view_n(quote, 1)) == 5,
          "0xd2 renders as '\"'");
    CHECK(fon_string_width(&face, sl_string_view_n(apos, 1)) == 2,
          "0xd5 renders as '\\''");
    CHECK(fon_string_width(&face, sl_string_view_n(dash, 1)) == 4,
          "0xd1 renders as '-'");
    FonFace_free(&face);
}

int main(void) {
    test_disaster_geometry_and_click();
    test_body_below_picture();
    test_evaluation_message();
    test_fon_macroman();
    printf("session50: %d checks, %d failures\n", g_checks,
           g_failures);
    return g_failures ? 1 : 0;
}
