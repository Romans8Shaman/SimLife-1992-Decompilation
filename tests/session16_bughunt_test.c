/* Session 16 bughunt regression tests.  Synthetic fixtures only;
 * no original data.  Each section names the hunt that found it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "data_files.h"
#include "font.h"
#include "help_viewer.h"
#include "menu_model.h"
#include "rng.h"
#include "sim_one.h"
#include "world.h"
#include "census_graph.h"
#include "input_handlers.h"
#include "ui_panels.h"

static int checks = 0;
static int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        ++checks;                                                       \
        if (!(cond)) {                                                  \
            ++failures;                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
        }                                                               \
    } while (0)

/* Hunt 1: parse_fon NE offset must not wrap past the bounds check. */
static void test_fon_ne_offset_wrap(void) {
    uint8_t buf[128];
    memset(buf, 0, sizeof buf);
    buf[0] = 'M'; buf[1] = 'Z';
    /* ne_off = 0xFFFFFFF0: ne_off + 0x40 wraps to 0x30. */
    buf[0x3c] = 0xf0; buf[0x3d] = 0xff; buf[0x3e] = 0xff;
    buf[0x3f] = 0xff;
    FonFaceVec faces;
    FonFaceVec_init(&faces);
    parse_fon(sl_const_byte_span(buf, sizeof buf), &faces);
    CHECK(faces.size == 0);
    FonFaceVec_free(&faces);
    /* ne_off exactly at end, and ne_off leaving < 0x40 bytes. */
    buf[0x3c] = 128; buf[0x3d] = 0; buf[0x3e] = 0; buf[0x3f] = 0;
    FonFaceVec_init(&faces);
    parse_fon(sl_const_byte_span(buf, sizeof buf), &faces);
    CHECK(faces.size == 0);
    FonFaceVec_free(&faces);
}

/* Hunt 1: exact LZ77 with expected size 0 rejects non-empty output,
 * accepts empty input. */
static void test_lz77_exact_zero(void) {
    static const uint8_t lit[] = {0x00, 'A'};
    SlBytes out;
    sl_bytes_init(&out);
    CHECK(!winhelp_lz77_decompress(
        sl_const_byte_span(lit, sizeof lit), 0, &out));
    CHECK(winhelp_lz77_decompress(
        sl_const_byte_span(lit, 0), 0, &out));
    CHECK(out.size == 0);
    sl_bytes_free(&out);
}

/* Hunt 1: phrase expansion must reject before expanding past the
 * file-controlled expected size (no unbounded allocation). */
static void test_phrase_expand_cap(void) {
    WinHelpPhrases ph;
    WinHelpPhrases_init(&ph);
    SlString big;
    sl_string_init(&big);
    for (int i = 0; i < 60000; ++i) sl_string_append(&big, "x");
    SL_VEC_PUSH(ph.phrases, big);
    /* Stored: phrase code 0 (bytes 01 00) repeated.  Expected size
     * far below one phrase: must fail on the first code. */
    static const uint8_t stored[] = {1, 0, 1, 0, 1, 0};
    SlBytes out;
    sl_bytes_init(&out);
    CHECK(!winhelp_phrase_expand(
        &ph, sl_const_byte_span(stored, sizeof stored), 100, &out));
    /* Expected size exactly one phrase + trailing space (odd code
     * 1 = bytes 01 01): succeeds. */
    static const uint8_t stored_odd[] = {1, 1};
    CHECK(winhelp_phrase_expand(
        &ph, sl_const_byte_span(stored_odd, sizeof stored_odd),
        60001, &out));
    CHECK(out.size == 60001);
    /* One byte short: fails. */
    CHECK(!winhelp_phrase_expand(
        &ph, sl_const_byte_span(stored_odd, sizeof stored_odd),
        60000, &out));
    sl_bytes_free(&out);
    WinHelpPhrases_free(&ph);
}

/* Hunt 2 (fuzz): animal age params with mutated record byte and
 * large life-span exponent must not signed-shift-overflow. */
static void test_age_params_shift(void) {
    uint8_t rec[0x30]; uint8_t inner[0x30];
    memset(rec, 0, sizeof rec); memset(inner, 0, sizeof inner);
    rec[0x21] = 252; inner[0x29] = 200;
    int32_t a, b, c;
    get_animal_age_params(rec, inner, 27, &a, &b, &c);
    CHECK(b >= 0);
    get_animal_age_params(rec, inner, 255, &a, &b, &c);
    rec[0x21] = 255;
    get_animal_age_params(rec, inner, 31, &a, &b, &c);
}

/* Hunt 3 (determinism): MS CRT rand sequence from seed 1 is the
 * documented 41 18467 6334 26500 19169...; synthetic world ticks
 * are reproducible run-to-run. */
static void test_determinism(void) {
    static const int16_t expect[5] = {41, 18467, 6334, 26500, 19169};
    SimRng rng; SimRng_init(&rng); SimRng_set_qrand_seed(&rng, 1);
    for (int i = 0; i < 5; ++i) CHECK(SimRng_random(&rng) == expect[i]);
    uint64_t ck[2];
    for (int r = 0; r < 2; ++r) {
        World w; World_init(&w); SlString e; sl_string_init(&e);
        LoadOptions o; LoadOptions_init(&o);
        o.load_wingalf = false; o.seed.has = true; o.seed.value = 42;
        CHECK(make_empty_world(32, 64, &w, &e, &o));
        World_run_ticks(&w, 500);
        ck[r] = World_checksum(&w);
        World_free(&w); sl_string_free(&e);
    }
    CHECK(ck[0] == ck[1]);
}

/* Hunt 4: SpeciesLab undo after a part switch must restore the
 * part the snapshot belongs to, not blank the selected part. */
static void test_lab_undo_part_switch(void) {
    SpeciesLabEditor ed; SpeciesLabEditor_init(&ed);
    ed.plant_mode = false;
    memset(ed.scratch, 0x11, sizeof ed.scratch);
    ed.selected_part = 0;
    species_lab_editor_clear(&ed);      /* snapshot part 0/2 */
    CHECK(species_lab_editor_select_part(&ed, 1));
    CHECK(species_lab_editor_undo(&ed, NULL));
    CHECK(ed.scratch[0][0] == 0x11);   /* restored */
    CHECK(ed.scratch[1][0] == 0x11);   /* not blanked */
    CHECK(ed.scratch[3][0] == 0x11);
}

/* Hunt 4: popup clamp moves grids with the frame; menu popup
 * has a hit rect before first draw. */
static void test_popup_geometry(void) {
    CensusPopupState pop; CensusPopupState_init(&pop);
    census_popup_species_begin(&pop, false, 500, 200, NULL, NULL,
                               NULL, NULL, 512, 256, -1, true,
                               false);
    CHECK(pop.animal_rect.right <= 512);
    CHECK(pop.plant_rect.right <= 512);
    CHECK(pop.animal_rect.bottom <= 256);
    CensusPopupState_init(&pop);
    pop.anchor_x = 10; pop.anchor_y = 10;
    census_popup_menu_begin(&pop, 0, 4, 1);
    CHECK(census_popup_menu_hit(&pop, 15, 15) == 1);
}

/* Hunt 4: foreground hit-testing — closed-window objects are
 * not clickable, active-panel origin translates surface clicks
 * to client coords, gauge clicks emit when no gauge hook. */
static int g_last_object = -1, g_last_x = -1;
static void record_event(void *ctx, const UiEvent *ev) {
    (void)ctx; g_last_object = ev->object_id; g_last_x = ev->x;
}
static void click(GameInputHandler *h, int x, int y) {
    Win16Msg msg; Win16Msg_init(&msg);
    msg.message = kWmLButtonDown;
    Win16InputAction a; Win16InputAction_init(&a);
    a.kind = Win16InputActionKind_MouseButton;
    a.message = msg.message; a.x = x; a.y = y;
    a.button = 1; a.down = true;
    GameInputHandler_handle(h, &msg, &a);
}
static void add_obj(GameInputHandler *h, int id, UiWindowKind kind,
                    int type) {
    UiObject o; UiObject_init(&o);
    o.id = id; o.kind = kind; o.type = type;
    o.rect.left = 0; o.rect.top = 0;
    o.rect.right = 50; o.rect.bottom = 50;
    o.flags24 = 0x03; o.visible = true;
    GameInputHandler_add_object(h, &o);
}
static void test_foreground_hit_test(void) {
    SimState sim; SimState_init(&sim);
    InputHooks hooks; InputHooks_init(&hooks);
    hooks.ui_event.fn = record_event;
    GameInputHandler h; GameInputHandler_init(&h, &sim, &hooks);
    add_obj(&h, 0xc01, UiWindowKind_BiologyLab, 0);
    g_last_object = -1;
    click(&h, 10, 10);                  /* panel closed */
    CHECK(g_last_object == -1);
    GameInputHandler_set_active_kind(&h, UiWindowKind_BiologyLab,
                                     true);
    GameInputHandler_set_active_origin(&h, 100, 40);
    click(&h, 10, 10);                  /* client space: miss */
    CHECK(g_last_object == -1);
    click(&h, 110, 50);                 /* drawn position: hit */
    CHECK(g_last_object == 0xc01);
    CHECK(g_last_x == 10);              /* client coords */
    /* Gauge with no gauge hook still emits. */
    add_obj(&h, 0xc02, UiWindowKind_BiologyLab, 0x17);
    g_last_object = -1;
    click(&h, 110, 50);
    CHECK(g_last_object == 0xc02);
    GameInputHandler_free(&h);
}

int main(void) {
    test_fon_ne_offset_wrap();
    test_lz77_exact_zero();
    test_phrase_expand_cap();
    test_age_params_shift();
    test_determinism();
    test_lab_undo_part_switch();
    test_popup_geometry();
    test_foreground_hit_test();
    printf("session16_bughunt_test: %d checks, %d failures\n",
           checks, failures);
    return failures ? 1 : 0;
}
