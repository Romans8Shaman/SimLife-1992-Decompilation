/* Session 30 item 2: evidence-remainder string triage wiring.
 *
 * Rating title ptr bands/thresholds (table 1020), modal
 * _ShowGeneralDialog text source (table, ptr) state + queue
 * preservation, BioLab delete-one confirm carries 1007/18,
 * fallback modal draw without data.  Disc arm: wired ptrs
 * resolve non-empty through OrigStrings, modal body pixels
 * differ with the user's archive vs fallback, BREMSBIZ
 * checksum unchanged.  argv[1] = disc dir (optional). */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_compat.h"
#include "census_graph.h"
#include "input_handlers.h"
#include "main_loop.h"
#include "orig_strings.h"
#include "sound.h"
#include "ui_draw.h"
#include "world.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...) do { ++g_checks; if (!(cond)) { \
    ++g_failures; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

static void test_rating(void) {
    /* Helper 10:0xf2c6 lifted session 54 (supersedes the
     * session-30 bands): change >=1 -> 15.., <=-3 -> 1..,
     * -2..0 -> 8..; thresholds
     * 500/2000/20000/80000/200000/400000. */
    CHECK(census_evaluation_rating_ptr(0, 0) == 8, "rating low");
    CHECK(census_evaluation_rating_ptr(499, 0) == 8, "rating 499");
    CHECK(census_evaluation_rating_ptr(500, 0) == 9, "rating 500");
    CHECK(census_evaluation_rating_ptr(1999, -3) == 2, "rating b2");
    CHECK(census_evaluation_rating_ptr(2000, -3) == 3, "rating b3");
    CHECK(census_evaluation_rating_ptr(20000, 0) == 11, "rating b4");
    CHECK(census_evaluation_rating_ptr(100000, 0) == 12, "rating b5");
    CHECK(census_evaluation_rating_ptr(200000, 0) == 13, "rating b6");
    CHECK(census_evaluation_rating_ptr(400000, 0) == 14, "rating top");
    CHECK(census_evaluation_rating_ptr(999999, 0) == 14, "rating cap");
    CHECK(census_evaluation_rating_ptr(0, 1) == 15, "rising low");
    CHECK(census_evaluation_rating_ptr(400000, 5) == 21,
          "rising top");
    CHECK(census_evaluation_rating_ptr(0, -4) == 1, "falling low");
    CHECK(census_evaluation_rating_ptr(400000, -9) == 7,
          "falling top");
}

typedef struct {
    World world;
    MemorySink sink;
    MainLoop loop;
} Fx;

static bool fx_biolab_action(void *ctx, int action, bool plant_mode,
                             int species_index) {
    (void)ctx; (void)action; (void)plant_mode;
    (void)species_index;
    return true;
}
static void fx_init(Fx *f) {
    memset(f, 0, sizeof *f);
    SlString err;
    sl_string_init(&err);
    LoadOptions opt;
    LoadOptions_init(&opt);
    opt.seed.has = true;
    opt.seed.value = 777;
    World_init(&f->world);
    CHECK(make_empty_world(64, 128, &f->world, &err, &opt),
          "make world");
    sl_string_free(&err);
    LoadOptions_free(&opt);
    World_initialize_species(&f->world, true, 0, "Animal0");
    MemorySink_init(&f->sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    MainLoop_init(&f->loop, &f->world.state,
                  MemorySink_as_sink(&f->sink), &hooks);
    f->loop.panel.lab_hooks.biolab_action = fx_biolab_action;
    f->loop.panel.lab_hooks.ctx = f;
}
static void fx_free(Fx *f) {
    MainLoop_free(&f->loop);
    MemorySink_free(&f->sink);
    World_free(&f->world);
}

static long modal_pixels(Fx *f, DrawContext *ctx) {
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 498, 8);
    Framebuffer_fill_rect(&fb, 0, 0, 640, 498, 0);
    CHECK(MainLoop_draw_modal_ex(&f->loop, &fb, ctx),
          "modal draws");
    long nonzero = 0;
    for (size_t j = 0; j < fb.pixels.size; ++j)
        if (fb.pixels.data[j] != 0) ++nonzero;
    Framebuffer_free(&fb);
    return nonzero;
}

static void test_modal_text(void) {
    Fx f;
    fx_init(&f);
    f.loop.sim->gMessagesOn = 1;
    CHECK(MainLoop_show_general_dialog_text(
              &f.loop, 1007, 18, 0x3f0,
              MainModalPending_BioLabDeleteOne),
          "show text dialog");
    CHECK(f.loop.modal.text_table == 1007 &&
              f.loop.modal.text_ptr == 18,
          "modal carries text source");
    /* Queue preserves the text source. */
    CHECK(MainLoop_show_general_dialog_text(
              &f.loop, 1008, 85, 0x3f0,
              MainModalPending_BagTutorial),
          "queue text dialog");
    DrawContext ctx;
    DrawContext_init(&ctx);
    CHECK(modal_pixels(&f, &ctx) > 1000,
          "fallback modal visible without data");
    DrawContext_free(&ctx);
    MainLoop_dismiss_modal(&f.loop, 6);
    CHECK(f.loop.modal.open && f.loop.modal.text_table == 1008 &&
              f.loop.modal.text_ptr == 85,
          "queued text source survives dismiss");
    MainLoop_dismiss_modal(&f.loop, 7);
    CHECK(!f.loop.modal.open, "modal closed");

    /* BioLab delete-one click carries 1007/18. */
    f.loop.tutor.state.curr_msg = 0;
    f.loop.tutor.state.menu_installed = false;
    MainLoop_open_panel(&f.loop, MainPanel_BioLab);
    bool present[32] = {true};
    MainLoop_set_panel_species(&f.loop, false, present, 0);
    UiEvent ev;
    UiEvent_init(&ev);
    ev.kind = MainPanel_window_kind(MainPanel_BioLab);
    ev.object_id = 0xc0b;
    ev.event_word = kEventLeftDown;
    MainLoop_on_panel_event(&f.loop, &ev);
    CHECK(f.loop.modal.open && f.loop.modal.text_table == 1007 &&
              f.loop.modal.text_ptr == 18,
          "delete-one confirm text 1007/18 (got %d/%d)",
          f.loop.modal.text_table, f.loop.modal.text_ptr);
    if (f.loop.modal.open) MainLoop_dismiss_modal(&f.loop, 7);
    fx_free(&f);
}

static bool disc_provider(void *ctx, int type_id, int table_id,
                          SlConstByteSpan *out) {
    return WingalfArchive_find_payload((const WingalfArchive *)ctx,
                                       table_id, type_id, NULL,
                                       out);
}

static void test_disc(const char *disc) {
    char path[1024];
    SlBytes dat, ndx;
    sl_bytes_init(&dat);
    sl_bytes_init(&ndx);
    snprintf(path, sizeof path, "%s/SIMLIFE/WINGALF.DAT", disc);
    bool have = sl_read_file(path, &dat);
    if (!have) {
        snprintf(path, sizeof path, "%s/WINGALF.DAT", disc);
        have = sl_read_file(path, &dat);
    }
    snprintf(path, sizeof path, "%s/SIMLIFE/WINGALF.NDX", disc);
    bool have_ndx = sl_read_file(path, &ndx);
    if (!have_ndx) {
        snprintf(path, sizeof path, "%s/WINGALF.NDX", disc);
        have_ndx = sl_read_file(path, &ndx);
    }
    CHECK(have && have_ndx, "read WINGALF");
    if (!have || !have_ndx) {
        sl_bytes_free(&dat);
        sl_bytes_free(&ndx);
        return;
    }
    WingalfArchive archive;
    WingalfArchive_init(&archive);
    SlString err;
    sl_string_init(&err);
    bool ok = parse_wingalf_archive(
        &dat, sl_const_byte_span(ndx.data, ndx.size), &archive,
        &err);
    sl_string_free(&err);
    sl_bytes_free(&ndx);
    CHECK(ok, "parse WINGALF archive");
    if (!ok) {
        WingalfArchive_free(&archive);
        sl_bytes_free(&dat);
        return;
    }
    OrigStrings orig;
    OrigStrings_init(&orig);
    OrigStrings_load(&orig, disc_provider, &archive);
    static const struct { int table, ptr; } kWired[] = {
        {1007, 8}, {1007, 9}, {1007, 18}, {1007, 21}, {1007, 22},
        {1007, 23}, {1007, 32}, {1007, 35}, {1007, 36}, {1007, 40},
        {1007, 46}, {1008, 15}, {1008, 16}, {1008, 34}, {1008, 35},
        {1008, 85}, {1012, 9}, {1012, 14}, {1016, 13}, {1016, 14},
        {1020, 1}, {1020, 21}, {1020, 22}, {1020, 42}, {1020, 44},
        {1020, 65}, {11001, 9}, {14001, 10},
    };
    for (size_t i = 0; i < sizeof kWired / sizeof kWired[0]; ++i) {
        const char *s =
            OrigStrings_get(&orig, kWired[i].table, kWired[i].ptr);
        CHECK(s && s[0], "wired %d/%d resolves", kWired[i].table,
              kWired[i].ptr);
    }
    OrigStrings_free(&orig);

    Fx f;
    fx_init(&f);
    f.loop.sim->gMessagesOn = 1;
    MainLoop_show_general_dialog_text(
        &f.loop, 1007, 46, 0x3f0, MainModalPending_BioLabDeleteAll);
    DrawContext ctx;
    DrawContext_init(&ctx);
    const long fallback_px = modal_pixels(&f, &ctx);
    ctx.archive = &archive;
    const long archive_px = modal_pixels(&f, &ctx);
    CHECK(archive_px != fallback_px,
          "archive modal text drawn (%ld vs %ld)", archive_px,
          fallback_px);
    ctx.archive = NULL;
    DrawContext_free(&ctx);
    MainLoop_dismiss_modal(&f.loop, 7);
    fx_free(&f);
    WingalfArchive_free(&archive);
    sl_bytes_free(&dat);

    World w;
    World_init(&w);
    SlString werr;
    sl_string_init(&werr);
    snprintf(path, sizeof path, "%s/SIMLIFE/GAMES/BREMSBIZ.LIF",
             disc);
    ok = load_world(path, &w, &werr, NULL);
    if (!ok) {
        snprintf(path, sizeof path, "%s/GAMES/BREMSBIZ.LIF", disc);
        ok = load_world(path, &w, &werr, NULL);
    }
    CHECK(ok, "load BREMSBIZ");
    if (ok) {
        World_run_ticks(&w, 64);
        CHECK(World_checksum(&w) == 0x81bc66b03e2a054dULL,
              "BREMSBIZ checksum 0x%016llx",
              (unsigned long long)World_checksum(&w));
    }
    sl_string_free(&werr);
    World_free(&w);
}

int main(int argc, char **argv) {
    test_rating();
    test_modal_text();
    if (argc > 1) test_disc(argv[1]);
    printf("session30_item2: %d checks, %d failures\n", g_checks,
           g_failures);
    return g_failures ? 1 : 0;
}
