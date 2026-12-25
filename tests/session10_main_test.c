/* Session-10 slice D tests: panel wiring into the main loop.
 *
 * Synthetic checks always run: synthetic WINGALF window
 * definitions for wins 12/13/17/19/20 drive MainLoop exactly as
 * main.c does (menu command -> GameInputHandler -> MainLoop panel
 * open -> MainLoop_draw_active_panel -> ui_panels composite;
 * synthetic mouse events -> GameInputHandler -> ui_event ->
 * MainLoop_on_panel_event).  With argv[1] = user-supplied SIMLIFE
 * dir (or disc root containing SIMLIFE/) the real panel windows
 * are opened through the menu path and drawn (aggregates +
 * checksums only -- no asset text is asserted or printed).
 *
 * Not in CMakeLists yet (coordinator owns it): wire as
 * session10_main_test linked win16_shim simlife_platform
 * simlife_core, argv = disc SIMLIFE dir like ui_panels_test. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "input_handlers.h"
#include "main_loop.h"
#include "sim_state.h"
#include "sound.h"
#include "ui_panels.h"
#include "dump.h"
#include "sound_main.h"
#include "world.h"

static int checks = 0, failures = 0;
#define CHECK(cond) do { ++checks; if (!(cond)) { ++failures; \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); } } while (0)

static size_t count_not(const Framebuffer *fb, uint8_t color) {
    size_t n = 0;
    for (size_t i = 0; i < fb->pixels.size; ++i)
        if (fb->pixels.data[i] != color) ++n;
    return n;
}

/* --- Synthetic panel windows -------------------------------------- */
static void set_obj(WindowDef *w, int index, int l, int t, int r,
                    int b) {
    ObjectDef *o = &w->objects.data[index];
    o->index = index;
    o->type = 1; /* custom area */
    o->flags24 = (uint8_t)(kFlagVisible | kFlagSelectable);
    o->client_rect[0] = (int16_t)l;
    o->client_rect[1] = (int16_t)t;
    o->client_rect[2] = (int16_t)r;
    o->client_rect[3] = (int16_t)b;
    o->rect_resolved = true;
}

static void make_window(WingalfWindows *all, int index, int objects) {
    WindowDef w;
    WindowDef_init(&w);
    w.index = index;
    w.rect[0] = 0;
    w.rect[1] = 0;
    w.rect[2] = 359;
    w.rect[3] = 259;
    for (int i = 0; i < objects; ++i) {
        ObjectDef o;
        ObjectDef_init(&o);
        o.index = i;
        SL_VEC_PUSH(w.objects, o);
    }
    set_obj(&w, 0, 0, 0, 359, 259);
    SL_VEC_PUSH(all->windows, w);
}

static WindowDef *find_window(WingalfWindows *all, int index) {
    for (size_t i = 0; i < all->windows.size; ++i)
        if (all->windows.data[i].index == index)
            return &all->windows.data[i];
    return NULL;
}

static void make_synthetic_windows(WingalfWindows *all) {
    WingalfWindows_init(all);
    make_window(all, 12, 0x11); /* BioLab */
    make_window(all, 13, 0x38); /* SpeciesLab (session 15 objs) */
    make_window(all, 17, 0x05); /* census diversity */
    make_window(all, 19, 0x12); /* ClimateLab */
    make_window(all, 20, 0x03); /* census graph */
    WindowDef *bio = find_window(all, 12);
    set_obj(bio, 0x09, 100, 40, 131, 55);  /* SpeciesLab btn 0xc09 */
    set_obj(bio, 0x0c, 10, 10, 81, 153);   /* icon grid 0xc0c */
    set_obj(bio, 0x0f, 100, 10, 115, 25);  /* main tile 0xc0f */
    set_obj(bio, 0x10, 130, 10, 145, 25);  /* tile 0xc10 */
    WindowDef *species = find_window(all, 13);
    for (int part = 0; part < 4; ++part)
        set_obj(species, 0x24 + part, 10 + part * 30, 10,
                28 + part * 30, 28);
    set_obj(species, 0x2e, 10, 50, 41, 177); /* colour grid 0xd2e */
    /* Session 15 _ProcSpeciesLab objects, clear of the above. */
    set_obj(species, 0x03, 290, 10, 305, 25);  /* animal pic0 + */
    set_obj(species, 0x04, 310, 10, 325, 25);  /* animal pic0 - */
    set_obj(species, 0x12, 290, 30, 305, 45);  /* plant pic0 + */
    set_obj(species, 0x18, 290, 50, 321, 65);  /* reset 0xd18 */
    set_obj(species, 0x19, 290, 70, 321, 85);  /* apply 0xd19 */
    set_obj(species, 0x1d, 290, 90, 321, 105); /* close 0xd1d */
    set_obj(species, 0x2f, 150, 10, 277, 137); /* canvas 0xd2f */
    set_obj(species, 0x31, 290, 110, 321, 125); /* undo 0xd31 */
    set_obj(species, 0x32, 290, 130, 321, 145); /* clear 0xd32 */
    set_obj(species, 0x35, 10, 200, 137, 215);  /* gauge 0xd35 */
    set_obj(species, 0x36, 10, 220, 137, 235);  /* gauge 0xd36 */
    set_obj(species, 0x37, 150, 200, 277, 215); /* gauge 0xd37 */
    WindowDef *diversity = find_window(all, 17);
    set_obj(diversity, 0x02, 10, 10, 120, 110);   /* animal grid */
    set_obj(diversity, 0x03, 10, 120, 140, 240);  /* plant grid */
    set_obj(diversity, 0x04, 200, 10, 220, 150);  /* legend */
    WindowDef *climate = find_window(all, 19);
    set_obj(climate, 0x11, 10, 10, 25, 25); /* tile 0x1311 */
    WindowDef *graph = find_window(all, 20);
    set_obj(graph, 0x02, 10, 10, 209, 129); /* graph 0x1402 */
}

static void make_synthetic_ctx(DrawContext *ctx) {
    DrawContext_init(ctx);
    SL_VEC_RESIZE(ctx->colors.entries, 25);
    for (size_t i = 0; i < ctx->colors.entries.size; ++i)
        ColorEntry_init(&ctx->colors.entries.data[i]);
}

/* --- Fixture -------------------------------------------------------- */
typedef struct {
    SimState sim;
    NullSink sink;
    int opened[16];
    int opened_count;
    int closed[16];
    int closed_count;
    int tick_calls;
    int tick_total;
    MainLoop loop;
    GameInputHandler input;
    WingalfWindows windows;
    DrawContext ctx;
} Fixture;

static void fx_open_window(void *ctx, int window_id) {
    Fixture *f = (Fixture *)ctx;
    if (f->opened_count < 16) f->opened[f->opened_count++] = window_id;
}
static void fx_close_window(void *ctx, int window_id) {
    Fixture *f = (Fixture *)ctx;
    if (f->closed_count < 16) f->closed[f->closed_count++] = window_id;
}

static void fx_tick_world(void *ctx, int ticks) {
    Fixture *f = (Fixture *)ctx;
    ++f->tick_calls;
    f->tick_total += ticks;
}

static void fixture_init(Fixture *f) {
    memset(f, 0, sizeof *f);
    SimState_init(&f->sim);
    NullSink_init(&f->sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    hooks.tick_world.fn = fx_tick_world;
    hooks.tick_world.ctx = f;
    hooks.open_window.fn = fx_open_window;
    hooks.open_window.ctx = f;
    hooks.close_window.fn = fx_close_window;
    hooks.close_window.ctx = f;
    MainLoop_init(&f->loop, &f->sim, NullSink_as_sink(&f->sink),
                  &hooks);
    InputHooks input_hooks;
    MainLoop_make_input_hooks(&f->loop, &input_hooks);
    GameInputHandler_init(&f->input, &f->sim, &input_hooks);
    MainLoop_bind_input(&f->loop, &f->input);
    make_synthetic_windows(&f->windows);
    make_synthetic_ctx(&f->ctx);
    MainLoop_set_panel_windows(&f->loop, &f->windows);
    /* Register panel objects for synthetic mouse dispatch, as
     * main.c registers every WINGALF window's objects. */
    for (size_t i = 0; i < f->windows.windows.size; ++i)
        register_window_objects(&f->input, &f->windows.windows.data[i],
                                false);
}

static void fixture_free(Fixture *f) {
    GameInputHandler_free(&f->input);
    MainLoop_free(&f->loop);
    DrawContext_free(&f->ctx);
    WingalfWindows_free(&f->windows);
    NullSink_free(&f->sink);
}

static bool draw_panel(Fixture *f, Framebuffer *fb) {
    Framebuffer_init(fb, 360, 260, 8);
    return MainLoop_draw_active_panel(&f->loop, fb, &f->ctx, NULL,
                                      NULL);
}

/* Synthetic left-button event through the real input handler. */
static void click_at(Fixture *f, int x, int y, bool double_click) {
    Win16Msg msg;
    Win16Msg_init(&msg);
    msg.message = double_click ? kWmLButtonDblClk : kWmLButtonDown;
    Win16InputAction action;
    Win16InputAction_init(&action);
    action.kind = Win16InputActionKind_MouseButton;
    action.message = msg.message;
    action.x = x;
    action.y = y;
    action.button = 1;
    action.down = true;
    GameInputHandler_handle(&f->input, &msg, &action);
}

/* --- Menu dispatch opens panels ------------------------------------- */
static void test_menu_opens_panels(void) {
    Fixture f;
    fixture_init(&f);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_None);
    CHECK(f.loop.panel.opens == 0);

    /* BiologyLab menu byte 0x48. */
    MainLoop_dispatch_command(&f.loop, 0xfd48);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_BioLab);
    CHECK(MainLoop_is_window_open(&f.loop, 0xc00));
    CHECK(f.sim.gRedrawBioLab == 1);
    CHECK(f.opened_count == 1 && f.opened[0] == 0xc00);

    bool present[32] = {0};
    present[0] = present[3] = present[5] = true;
    MainLoop_set_panel_species(&f.loop, false, present, 3);
    Framebuffer fb;
    CHECK(draw_panel(&f, &fb));
    CHECK(f.loop.panel.draws == 1);
    CHECK(f.loop.panel.last_draw_stats.objects_overlaid == 3);
    CHECK(f.loop.panel.last_draw_stats.icon_cells == 32);
    CHECK(count_not(&fb, 8) > 500);
    CHECK(f.sim.gRedrawBioLab == 0); /* cleared by draw */
    printf("synthetic biolab checksum %016llx nonbg %zu\n",
           (unsigned long long)Framebuffer_checksum(&fb),
           count_not(&fb, 8));
    Framebuffer_free(&fb);

    /* ClimateLab 0x47 switches, closing BioLab. */
    MainLoop_dispatch_command(&f.loop, 0xfd47);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_ClimateLab);
    CHECK(!MainLoop_is_window_open(&f.loop, 0xc00));
    CHECK(MainLoop_is_window_open(&f.loop, 0x1300));
    CHECK(f.closed_count == 1 && f.closed[0] == 0xc00);
    CHECK(draw_panel(&f, &fb));
    CHECK(f.loop.panel.last_draw_stats.objects_overlaid == 1);
    CHECK(count_not(&fb, 8) > 100);
    Framebuffer_free(&fb);

    /* Census 0x49 opens the graph; feed samples + series. */
    MainLoop_dispatch_command(&f.loop, 0xfd49);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_CensusGraph);
    CHECK(MainLoop_is_window_open(&f.loop, 0x1400));
    for (int i = 0; i < 60; ++i)
        MainLoop_record_census_sample(&f.loop, (uint32_t)(10 + i),
                                      (uint32_t)(100 + i), 6, 3);
    CHECK(f.loop.panel.graph_count == 50); /* ring capped */
    CHECK(f.loop.panel.graph_values[0][0] == 20); /* shifted */
    CHECK(f.loop.panel.graph_values[0][49] == 69);
    CHECK(draw_panel(&f, &fb));
    CHECK(f.loop.panel.last_draw_stats.graph_series == 4);
    CHECK(f.loop.panel.last_draw_stats.graph_points == 200);
    CHECK(count_not(&fb, 8) > 500);
    Framebuffer_free(&fb);

    /* Map menu 0x46 closes the panel. */
    MainLoop_dispatch_command(&f.loop, 0xfd46);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_None);
    CHECK(!MainLoop_is_window_open(&f.loop, 0x1400));
    CHECK(f.loop.panel.opens == 3);
    CHECK(f.loop.panel.closes == 3);

    /* Session 15: species edit-menu actions act only with
     * SpeciesLab in front (_ProcMenu); copy here is ignored. */
    MainLoop_dispatch_command(&f.loop, 0xfd14); /* copy */
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_None);
    CHECK(f.loop.panel.lab_ignored_clicks == 1);
    MainLoop_open_panel(&f.loop, MainPanel_SpeciesLab);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_SpeciesLab);
    CHECK(MainLoop_is_window_open(&f.loop, 0xd00));
    CHECK(draw_panel(&f, &fb));
    CHECK(f.loop.panel.last_draw_stats.objects_overlaid == 5);
    CHECK(f.loop.panel.last_draw_stats.color_cells == 16);
    Framebuffer_free(&fb);

    /* Edit menu 0x45 closes it again. */
    MainLoop_dispatch_command(&f.loop, 0xfd45);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_None);
    fixture_free(&f);
}

/* --- Click routing ---------------------------------------------------- */
static void test_panel_clicks(void) {
    Fixture f;
    fixture_init(&f);
    bool present[32] = {0};
    present[0] = present[5] = present[9] = true;
    MainLoop_set_panel_species(&f.loop, false, present, 0);

    /* Clicks with no panel open are ignored. */
    click_at(&f, 15, 15, false);
    CHECK(f.loop.panel.clicks == 0);

    MainLoop_dispatch_command(&f.loop, 0xfd48); /* BioLab */
    /* Icon grid cell 5: col 1, row 1 -> origin + 2 + pitch. */
    click_at(&f, 10 + 2 + 18 + 4, 10 + 2 + 18 + 4, false);
    CHECK(f.loop.panel.clicks == 1);
    CHECK(f.loop.panel.bio.species_index == 5);
    CHECK(f.loop.panel.last_click_action ==
          PanelAction_SpeciesSelected);
    /* Absent species cell 1 clears selection (8:0x5931);
     * reselect cell 5 for the SpeciesLab button below. */
    click_at(&f, 10 + 2 + 18 + 4, 10 + 2 + 4, false);
    CHECK(f.loop.panel.bio.species_index == -1);
    click_at(&f, 10 + 2 + 18 + 4, 10 + 2 + 18 + 4, false);
    CHECK(f.loop.panel.bio.species_index == 5);
    /* Session 15: main tile 0xc0f does not navigate; the
     * 0xc09 button opens SpeciesLab (_ProcBiologyLab). */
    click_at(&f, 104, 14, false);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_BioLab);
    click_at(&f, 104, 44, false);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_SpeciesLab);

    /* Animal part 2 is not selectable (_ProcSpeciesLab case
     * 0x23); part 1 is.  Colour cell col 1, row 3 is colour
     * 1*8+3=11 (session-15 col*8+row correction). */
    click_at(&f, 10 + 2 * 30 + 4, 14, false);
    CHECK(f.loop.panel.bio.selected_part == 0);
    CHECK(f.loop.panel.lab_ignored_clicks == 1);
    click_at(&f, 10 + 30 + 4, 14, false);
    CHECK(f.loop.panel.bio.selected_part == 1);
    CHECK(f.loop.panel.last_click_action == PanelAction_PartSelected);
    click_at(&f, 10 + 16 + 4, 50 + 3 * 16 + 4, false);
    CHECK(f.loop.panel.bio.selected_color == 11);
    CHECK(f.loop.panel.last_click_action ==
          PanelAction_ColorSelected);
    CHECK(f.loop.panel.click_actions == 6);

    /* Session 12: census clicks dispatch through the lifted
     * _Proc* bodies; the session-10 reconstructed graph <->
     * diversity double-click toggle is gone.  An unhandled
     * graph object does nothing. */
    MainLoop_dispatch_command(&f.loop, 0xfd49);
    uint32_t counts[64];
    for (int i = 0; i < 64; ++i) counts[i] = (uint32_t)(i * 4);
    MainLoop_set_census_counts(&f.loop, counts, 24, true);
    click_at(&f, 50, 50, false);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_CensusGraph);
    click_at(&f, 50, 50, true);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_CensusGraph);
    CHECK(MainLoop_open_panel(&f.loop,
                              MainPanel_CensusDiversity));
    Framebuffer fb;
    CHECK(draw_panel(&f, &fb));
    CHECK(f.loop.panel.last_draw_stats.objects_overlaid == 2);
    CHECK(f.loop.panel.last_draw_stats.pop_cells == 7 + 24);
    CHECK(count_not(&fb, 8) > 500);
    printf("synthetic diversity checksum %016llx nonbg %zu\n",
           (unsigned long long)Framebuffer_checksum(&fb),
           count_not(&fb, 8));
    Framebuffer_free(&fb);
    /* Diversity object 0x1102 double-click dispatches to
     * _ProcCensusDiversity (no toggle back).  Note:
     * synthetic objects overlap across windows, and the input
     * handler hit-tests topmost-registered first (graph window
     * registered last), so route this one as a direct synthetic
     * UiEvent, as MainLoop_on_panel_event accepts. */
    UiEvent ev;
    UiEvent_init(&ev);
    ev.kind = UiWindowKind_CensusDiversity;
    ev.object_id = 0x1102;
    ev.x = 50;
    ev.y = 50;
    ev.event_word = kEventLeftDblClk;
    /* 0x1102 is unhandled by _ProcCensusDiversity: no toggle. */
    CHECK(!MainLoop_on_panel_event(&f.loop, &ev));
    CHECK(MainLoop_active_panel(&f.loop) ==
          MainPanel_CensusDiversity);
    /* Release events and wrong-kind events are ignored. */
    ev.event_word = kEventLeftUp;
    CHECK(!MainLoop_on_panel_event(&f.loop, &ev));
    ev.kind = UiWindowKind_BiologyLab;
    ev.event_word = kEventLeftDown;
    CHECK(!MainLoop_on_panel_event(&f.loop, &ev));
    fixture_free(&f);
}

/* --- Draw failures / no-data behaviour -------------------------------- */
static void test_panel_no_windows(void) {
    Fixture f;
    fixture_init(&f);
    MainLoop_set_panel_windows(&f.loop, NULL);
    Framebuffer fb;
    Framebuffer_init(&fb, 64, 64, 8);
    const uint64_t before = Framebuffer_checksum(&fb);
    CHECK(!MainLoop_draw_active_panel(&f.loop, &fb, &f.ctx, NULL,
                                      NULL));
    CHECK(f.loop.panel.draw_failures == 0); /* none active: no-op */
    MainLoop_open_panel(&f.loop, MainPanel_BioLab);
    /* Session 30 item 5: no-data panels draw a visible
     * labelled placeholder instead of nothing. */
    CHECK(MainLoop_draw_active_panel(&f.loop, &fb, &f.ctx, NULL,
                                     NULL));
    CHECK(f.loop.panel.draw_failures == 0);
    CHECK(Framebuffer_checksum(&fb) != before); /* visible */
    CHECK(!MainLoop_open_panel(&f.loop, (MainPanel)99));
    MainLoop_close_panel(&f.loop);
    MainLoop_close_panel(&f.loop); /* idempotent */
    CHECK(f.loop.panel.closes == 1);
    Framebuffer_free(&fb);
    fixture_free(&f);
}

/* --- Disc panels through the menu path (optional) --------------------- */
static bool read_disc_file(const char *dir, const char *name,
                           SlBytes *out, char *used_dir,
                           size_t used_dir_size) {
    char path[1024];
    sl_bytes_init(out);
    if (sl_path_join(path, sizeof path, dir, name) &&
        sl_read_file(path, out) && out->size > 0) {
        snprintf(used_dir, used_dir_size, "%s", dir);
        return true;
    }
    char sub[1024];
    if (sl_path_join(sub, sizeof sub, dir, "SIMLIFE") &&
        sl_path_join(path, sizeof path, sub, name) &&
        sl_read_file(path, out) && out->size > 0) {
        snprintf(used_dir, used_dir_size, "%s", sub);
        return true;
    }
    return false;
}

static void test_disc(const char *dir) {
    SlBytes dat, ndx;
    char used_dir[1024] = "";
    if (!read_disc_file(dir, "WINGALF.DAT", &dat, used_dir,
                        sizeof used_dir) ||
        !read_disc_file(dir, "WINGALF.NDX", &ndx, used_dir,
                        sizeof used_dir)) {
        printf("disc data not found, skipping disc checks\n");
        sl_bytes_free(&dat);
        sl_bytes_free(&ndx);
        return;
    }
    WingalfArchive archive;
    WingalfArchive_init(&archive);
    WingalfWindows windows;
    WingalfWindows_init(&windows);
    SlString error;
    sl_string_init(&error);
    CHECK(parse_wingalf_archive(
        &dat, sl_const_byte_span(ndx.data, ndx.size), &archive,
        &error));
    CHECK(parse_wingalf_windows(
        sl_const_byte_span(archive.dat.data, archive.dat.size),
        sl_const_byte_span(ndx.data, ndx.size), &windows, &error));
    recalc_windows(&windows, false); /* as main.c registers */
    CHECK(windows.windows.size == 56);

    DrawContext ctx;
    DrawContext_init(&ctx);
    ctx.archive = &archive;
    parse_win_colors(&archive, true, &ctx.colors);
    load_ui_fonts(used_dir, &ctx.fonts);

    Fixture f;
    fixture_init(&f);
    MainLoop_set_panel_windows(&f.loop, &windows);
    bool present[32] = {0};
    for (int i = 0; i < 6; ++i) present[i] = true;
    MainLoop_set_panel_species(&f.loop, false, present, 3);
    uint32_t counts[64];
    for (int i = 0; i < 64; ++i) counts[i] = (uint32_t)(i * 3);
    MainLoop_set_census_counts(&f.loop, counts, 24, true);
    for (int i = 0; i < 20; ++i)
        MainLoop_record_census_sample(&f.loop, (uint32_t)(30 + i),
                                      (uint32_t)(500 + i * 2), 6, 3);

    const struct {
        int command;
        MainPanel panel;
    } routes[] = {{0xfd48, MainPanel_BioLab},
                  {0xfd14, MainPanel_SpeciesLab},
                  {0xfd47, MainPanel_ClimateLab},
                  {0xfd49, MainPanel_CensusGraph}};
    for (size_t i = 0; i < sizeof routes / sizeof routes[0]; ++i) {
        if (routes[i].command == 0xfd14)
            MainLoop_open_panel(&f.loop, routes[i].panel);
        else
            MainLoop_dispatch_command(&f.loop, routes[i].command);
        CHECK(MainLoop_active_panel(&f.loop) == routes[i].panel);
        Framebuffer fb;
        Framebuffer_init(&fb, 1024, 768, 8);
        HitRectVec hits;
        HitRectVec_init(&hits);
        CHECK(MainLoop_draw_active_panel(&f.loop, &fb, &ctx, NULL,
                                         &hits));
        const size_t nonbg = count_not(&fb, 8);
        printf("disc panel %s overlaid %d hits %zu nonbg %zu "
               "checksum %016llx\n",
               MainPanel_name(routes[i].panel),
               f.loop.panel.last_draw_stats.objects_overlaid,
               hits.size, nonbg,
               (unsigned long long)Framebuffer_checksum(&fb));
        CHECK(f.loop.panel.last_draw_stats.objects_overlaid > 0);
        CHECK(hits.size > 0);
        CHECK(nonbg > 1000);
        HitRectVec_free(&hits);
        Framebuffer_free(&fb);
    }
    /* Diversity via direct open (census double-click route is
     * covered synthetically). */
    MainLoop_open_panel(&f.loop, MainPanel_CensusDiversity);
    Framebuffer fb;
    Framebuffer_init(&fb, 1024, 768, 8);
    CHECK(MainLoop_draw_active_panel(&f.loop, &fb, &ctx, NULL, NULL));
    printf("disc panel diversity overlaid %d nonbg %zu checksum "
           "%016llx\n",
           f.loop.panel.last_draw_stats.objects_overlaid,
           count_not(&fb, 8),
           (unsigned long long)Framebuffer_checksum(&fb));
    CHECK(f.loop.panel.last_draw_stats.objects_overlaid > 0);
    CHECK(count_not(&fb, 8) > 1000);
    Framebuffer_free(&fb);

    fixture_free(&f);
    DrawContext_free(&ctx);
    WingalfWindows_free(&windows);
    WingalfArchive_free(&archive);
    sl_string_free(&error);
    sl_bytes_free(&dat);
    sl_bytes_free(&ndx);
}


/* --- Session 13: layout / tile sync / presentation / data log --- */
static void test_s13_layout_synthetic(void) {
    /* Twelve panel windows, authored headers inside 640x480,
     * bbox 300x200 at client (0,-18)..(299,181). */
    const int kinds[12] = {12, 13, 19, 20, 17, 21,
                           22, 23, 24, 25, 26, 28};
    WingalfWindows all;
    WingalfWindows_init(&all);
    for (int i = 0; i < 12; ++i) {
        make_window(&all, kinds[i], 1);
        WindowDef *w = find_window(&all, kinds[i]);
        w->header[0] = 100;
        w->header[1] = 50;
        set_obj(w, 0, 0, -18, 299, 181);
        RectI bbox;
        CHECK(panel_window_bbox(w, &bbox));
        CHECK(bbox.left == 0 && bbox.top == -18 &&
              bbox.right == 299 && bbox.bottom == 181);
        int ox = -1, oy = -1;
        CHECK(panel_layout_origin(w, 640, 480, &ox, &oy));
        CHECK(ox == 100 && oy == 68); /* authored */
        RectI clip = panel_layout_clipped_rect(bbox, ox, oy, 640, 480);
        CHECK(clip.left == 100 && clip.top == 50 &&
              clip.right == 399 && clip.bottom == 249);
        /* Map surface: centred, clipped top/bottom equally. */
        CHECK(panel_layout_origin(w, 512, 256, &ox, &oy));
        CHECK(ox == (512 - 300) / 2 && oy == (256 - 200) / 2 + 18);
        clip = panel_layout_clipped_rect(bbox, ox, oy, 512, 256);
        CHECK(clip.left >= 0 && clip.top >= 0 &&
              clip.right < 512 && clip.bottom < 256);
    }
    /* Oversize panel centre-clips on 640x480 too. */
    WindowDef *w = find_window(&all, 12);
    set_obj(w, 0, 0, 0, 799, 599);
    int ox, oy;
    CHECK(panel_layout_origin(w, 640, 480, &ox, &oy));
    CHECK(ox == -80 && oy == -60);
    RectI bbox;
    CHECK(panel_window_bbox(w, &bbox));
    RectI clip = panel_layout_clipped_rect(bbox, ox, oy, 640, 480);
    CHECK(clip.left == 0 && clip.top == 0 && clip.right == 639 &&
          clip.bottom == 479);
    CHECK(!panel_layout_origin(NULL, 640, 480, &ox, &oy));
    CHECK(!panel_layout_origin(w, 0, 480, &ox, &oy));
    WingalfWindows_free(&all);
}

static void test_s13_tile_roundtrip(void) {
    TileSet tiles;
    TileSet_init(&tiles);
    tile_set_clear(&tiles);
    CHECK(TileSet_loaded(&tiles));
    CHECK(tile_set_set_pixel(&tiles, 256, 3, 4, 9));
    World world;
    World_init(&world);
    SlString error;
    sl_string_init(&error);
    CHECK(make_empty_world(32, 64, &world, &error, NULL));
    CHECK(World_set_species_tile_bank(&world, tiles.tiles.data,
                                      TILE_SET_BANK_TILES));
    /* Simulate autospeciate/icon edit in the World bank. */
    world.species_tile_bank.data[256 * 128 + 10] ^= 0x55;
    const uint64_t before = tile_set_checksum(&tiles);
    TileSet back;
    TileSet_init(&back);
    CHECK(tile_set_sync_from_bank(&back, world.species_tile_bank.data,
                                  world.species_tile_bank_tiles));
    CHECK(tile_set_checksum(&back) != before);
    uint8_t dst[TILE_SET_BANK_BYTES];
    CHECK(World_read_species_tile_bank(&world, dst,
                                       TILE_SET_BANK_TILES));
    CHECK(memcmp(dst, back.tiles.data, TILE_SET_BANK_BYTES) == 0);
    uint8_t pixel = 0;
    CHECK(tile_set_get_pixel(&back, 256, 3, 4, &pixel));
    CHECK(pixel == 9);
    CHECK(!World_read_species_tile_bank(&world, dst,
                                        TILE_SET_BANK_TILES + 1));
    CHECK(!tile_set_sync_from_bank(&back, NULL, 0));
    /* Initialize a species against the supplied bank: icon
     * install must land in the World bank and read back. */
    uint8_t *proto =
        World_initialize_species(&world, true, 0, "S13Test");
    CHECK(proto != NULL);
    CHECK(World_read_species_tile_bank(&world, dst,
                                       TILE_SET_BANK_TILES));
    CHECK(tile_set_sync_from_bank(&back, dst, TILE_SET_BANK_TILES));
    TileSet_free(&back);
    sl_string_free(&error);
    World_free(&world);
    TileSet_free(&tiles);
}

typedef struct {
    int dialogs, news, songs, sounds, census;
    int last_dialog, last_song, last_sound, last_census;
} PresRec;
static void pres_rec_dialog(void *ctx, int code) {
    PresRec *r = (PresRec *)ctx; ++r->dialogs; r->last_dialog = code;
}
static void pres_rec_news(void *ctx, int news, int event) {
    PresRec *r = (PresRec *)ctx; ++r->news;
    r->last_dialog = news * 100 + event;
}
static void pres_rec_song(void *ctx, int code) {
    PresRec *r = (PresRec *)ctx; ++r->songs; r->last_song = code;
}
static void pres_rec_sound(void *ctx, int code) {
    PresRec *r = (PresRec *)ctx; ++r->sounds; r->last_sound = code;
}
static void pres_rec_census(void *ctx, int id) {
    PresRec *r = (PresRec *)ctx; ++r->census; r->last_census = id;
}
static void test_s13_presentation(void) {
    DailyPresentationLog log;
    DailyPresentationLog_init(&log);
    PresentationConsumer consumer;
    PresentationConsumer_init(&consumer);
    PresRec rec;
    memset(&rec, 0, sizeof rec);
    PresentationHooks hooks;
    PresentationHooks_init(&hooks);
    hooks.show_dialog.fn = pres_rec_dialog; hooks.show_dialog.ctx = &rec;
    hooks.show_news.fn = pres_rec_news; hooks.show_news.ctx = &rec;
    hooks.begin_song.fn = pres_rec_song; hooks.begin_song.ctx = &rec;
    hooks.play_sound.fn = pres_rec_sound; hooks.play_sound.ctx = &rec;
    hooks.census_update.fn = pres_rec_census;
    hooks.census_update.ctx = &rec;
    CHECK(presentation_consume(&consumer, &log, &hooks) == 0);
    /* Session 27: every queued event fires (rings), not only
     * the last of each kind. */
    log.dialog_queue[0] = 7;
    log.disaster_dialogs = 1; log.last_disaster_dialog = 7;
    log.news_queue[0] = 2; log.news_queue[1] = 3;
    log.news_event_queue[0] = 8; log.news_event_queue[1] = 9;
    log.disaster_over_news = 2; log.last_news_index = 3;
    log.last_news_event = 9;
    log.song_queue[0] = 6; log.song_queue[1] = 7;
    log.song_queue[2] = 8;
    log.songs_begun = 3; log.last_song = 8; /* daily WARN */
    log.sound_queue[0] = -5;
    log.sounds_played = 1; log.last_sound = -5; /* engine birth */
    log.census_queue[0] = 17; log.census_queue[1] = 18;
    log.census_queue[2] = 19; log.census_queue[3] = 20;
    log.census_window_updates = 4; log.last_census_window = 20;
    log.service_songs = 11;
    CHECK(presentation_consume(&consumer, &log, &hooks) == 11);
    CHECK(rec.dialogs == 1 && rec.last_dialog == 309);
    CHECK(consumer.dialog_visible && consumer.dialog_code == 7);
    CHECK(consumer.news_visible && consumer.news_index == 3);
    CHECK(rec.songs == 3 && rec.last_song == 8);
    CHECK(sound_song_index_for_daily_code(rec.last_song) == 7);
    CHECK(rec.sounds == 1 && 10006 + rec.last_sound == 10001);
    CHECK(rec.census == 4 && rec.last_census == 20);
    CHECK(consumer.coalesced == 0);
    CHECK(consumer.service_noops == 11);
    CHECK(presentation_consume(&consumer, &log, &hooks) == 0);
    presentation_dismiss_dialog(&consumer);
    CHECK(!consumer.dialog_visible);
    /* Counter reset reads as a fresh batch. */
    DailyPresentationLog_init(&log);
    log.song_queue[0] = 2;
    log.songs_begun = 1; log.last_song = 2;
    CHECK(presentation_consume(&consumer, &log, &hooks) == 1);
    CHECK(rec.songs == 4 && rec.last_song == 2);
}

static void test_s13_disc_layout_and_datalog(const char *dir) {
    SlBytes dat, ndx;
    char used_dir[1024] = "";
    if (!read_disc_file(dir, "WINGALF.DAT", &dat, used_dir,
                        sizeof used_dir) ||
        !read_disc_file(dir, "WINGALF.NDX", &ndx, used_dir,
                        sizeof used_dir)) {
        sl_bytes_free(&dat);
        sl_bytes_free(&ndx);
        return;
    }
    WingalfArchive archive;
    WingalfArchive_init(&archive);
    WingalfWindows windows;
    WingalfWindows_init(&windows);
    SlString error;
    sl_string_init(&error);
    CHECK(parse_wingalf_archive(
        &dat, sl_const_byte_span(ndx.data, ndx.size), &archive,
        &error));
    CHECK(parse_wingalf_windows(
        sl_const_byte_span(archive.dat.data, archive.dat.size),
        sl_const_byte_span(ndx.data, ndx.size), &windows, &error));
    recalc_windows(&windows, false);
    const int kinds[12] = {12, 13, 19, 20, 17, 21,
                           22, 23, 24, 25, 26, 28};
    for (int i = 0; i < 12; ++i) {
        const WindowDef *w = WingalfWindows_find(&windows, kinds[i]);
        CHECK(w != NULL);
        if (!w) continue;
        RectI bbox;
        CHECK(panel_window_bbox(w, &bbox));
        int ox, oy;
        CHECK(panel_layout_origin(w, 640, 480, &ox, &oy));
        /* All twelve fit authored on the supplied data. */
        CHECK(ox == w->header[0] - bbox.left);
        CHECK(oy == w->header[1] - bbox.top);
        RectI clip =
            panel_layout_clipped_rect(bbox, ox, oy, 640, 480);
        CHECK(clip.left == ox + bbox.left &&
              clip.top == oy + bbox.top &&
              clip.right == ox + bbox.right &&
              clip.bottom == oy + bbox.bottom);
        printf("s13 layout win %d origin %d,%d bbox %dx%d "
               "clip %d,%d-%d,%d\n",
               kinds[i], ox, oy, bbox.right - bbox.left + 1,
               bbox.bottom - bbox.top + 1, clip.left, clip.top,
               clip.right, clip.bottom);
        /* 512x256 map surface: centred/clipped inside. */
        CHECK(panel_layout_origin(w, 512, 256, &ox, &oy));
        clip = panel_layout_clipped_rect(bbox, ox, oy, 512, 256);
        CHECK(clip.left >= 0 && clip.top >= 0 &&
              clip.right < 512 && clip.bottom < 256);
    }
    /* Data Log tables from the user's archive + NOTE/legend. */
    SlConstByteSpan tags, formats;
    CHECK(WingalfArchive_find_payload(&archive, 2501, 4, NULL, &tags));
    CHECK(WingalfArchive_find_payload(&archive, 2502, 4, NULL, &formats));
    DumpTables tables;
    DumpTables_init(&tables);
    CHECK(dump_tables_parse(tags, formats, &tables));
    FILE *tmp = tmpfile();
    CHECK(tmp != NULL);
    if (tmp) {
        DumpLog log;
        DumpLog_init(&log);
        log.out = tmp;
        log.on = true;
        log.options = DUMP_OPT_ALL;
        log.tables = &tables;
        log.year = 40; log.day = 12; log.time_of_day = 27;
        CHECK(dump_log_note(&log, 1, "test\n") == 1);
        static uint8_t proto[1012];
        memset(proto, 0, sizeof proto);
        memcpy(proto + 0xc, "S13", 4);
        const uint8_t *zoo[32] = {0};
        const uint8_t *leaf[32] = {0};
        zoo[0] = proto;
        CHECK(dump_species_legend(&log, zoo, leaf) == 1);
        CHECK(dump_log_note(&log, 0, "test\n") == 1);
        fflush(tmp);
        CHECK(ftell(tmp) > 40);
        fclose(tmp);
    }
    DumpTables_free(&tables);
    sl_string_free(&error);
    WingalfWindows_free(&windows);
    WingalfArchive_free(&archive);
    sl_bytes_free(&dat);
    sl_bytes_free(&ndx);
}


/* --- Session 15: SpeciesLab click producer + modal dialog/news --- */
typedef struct {
    World *world;
    TileSet *tiles;
    int edited_calls;
} LabFixture;
static bool lab_resolve(void *vctx, bool plant_mode, int species_index,
                        uint8_t **proto, uint8_t **inner) {
    LabFixture *lf = (LabFixture *)vctx;
    *proto = NULL;
    *inner = NULL;
    if (species_index < 0 || species_index > 31) return false;
    World *world = lf->world;
    if (plant_mode) {
        if ((size_t)species_index >= world->leaf_protos.size)
            return false;
        *proto = world->leaf_protos.data[species_index].bytes;
        if (world->leaf_proto_inner.size >=
            (size_t)(species_index + 1) * 58)
            *inner = world->leaf_proto_inner.data +
                     (size_t)species_index * 58;
    } else {
        if ((size_t)species_index >= world->zoo_protos.size)
            return false;
        *proto = world->zoo_protos.data[species_index].bytes;
        if (world->zoo_proto_inner.size >=
            (size_t)(species_index + 1) * 58)
            *inner = world->zoo_proto_inner.data +
                     (size_t)species_index * 58;
    }
    return true;
}
static void lab_edited(void *vctx) {
    LabFixture *lf = (LabFixture *)vctx;
    ++lf->edited_calls;
    World_set_species_tile_bank(lf->world, lf->tiles->tiles.data,
                                TILE_SET_BANK_TILES);
}

static void test_s15_species_lab_clicks(void) {
    Fixture f;
    fixture_init(&f);
    World world;
    World_init(&world);
    SlString error;
    sl_string_init(&error);
    CHECK(make_empty_world(32, 64, &world, &error, NULL));
    TileSet tiles;
    TileSet_init(&tiles);
    tile_set_clear(&tiles);
    CHECK(World_set_species_tile_bank(&world, tiles.tiles.data,
                                      TILE_SET_BANK_TILES));
    uint8_t *proto =
        World_initialize_species(&world, true, 0, "S15Animal");
    CHECK(proto != NULL);
    CHECK(World_initialize_species(&world, false, 0, "S15Plant") !=
          NULL);
    proto = world.zoo_protos.data[0].bytes;
    proto[0x3f0] = 3;  /* head picture */
    proto[0x31] = 40;  /* radiation gauge */
    proto[0x3ed] = 50; /* speciation gauge */
    proto[0x3ec] = 60; /* GA gauge */
    LabFixture lf = {&world, &tiles, 0};
    MainLoopSpeciesLabHooks hooks;
    MainLoopSpeciesLabHooks_init(&hooks);
    hooks.tiles = &tiles;
    hooks.rng = &world.rng;
    hooks.resolve_species = lab_resolve;
    hooks.edited = lab_edited;
    hooks.ctx = &lf;
    MainLoop_set_species_lab_hooks(&f.loop, &hooks);
    f.sim.gMessagesOn = 1;
    f.input.state.sim_speed = 4;

    bool present[32] = {0};
    present[0] = true;
    MainLoop_set_panel_species(&f.loop, false, present, 0);
    MainLoop_dispatch_command(&f.loop, 0xfd48); /* BioLab */
    click_at(&f, 104, 44, false);               /* 0xc09 button */
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_SpeciesLab);
    CHECK(f.loop.panel.lab_editor_loaded);
    CHECK(f.loop.panel.lab_picture[0] == 3);
    CHECK(f.loop.panel.lab_gauges.radiation == 40);
    CHECK(f.loop.panel.lab_gauges.speciation == 50);
    CHECK(f.loop.panel.lab_gauges.ga == 60);
    /* Canvas overlay draws with the editor loaded. */
    Framebuffer fb;
    CHECK(draw_panel(&f, &fb));
    CHECK(f.loop.panel.last_draw_stats.objects_overlaid == 6);
    CHECK(f.loop.panel.last_draw_stats.edit_cells == 256);
    Framebuffer_free(&fb);

    /* Colour 9 (col 1, row 1), then paint canvas cell (2,3). */
    click_at(&f, 10 + 16 + 4, 50 + 16 + 4, false);
    CHECK(f.loop.panel.bio.selected_color == 9);
    CHECK(f.loop.panel.lab_editor.selected_color == 9);
    click_at(&f, 150 + 2 * 8 + 4, 10 + 3 * 8 + 4, false);
    CHECK(f.loop.panel.last_click_action == PanelAction_IconPainted);
    CHECK(f.loop.panel.lab_paints == 1);
    CHECK(species_lab_editor_pixel(&f.loop.panel.lab_editor, 0, 2,
                                   3) == 9);
    /* Animal mirror into part object 2 at (13,3). */
    CHECK(species_lab_editor_pixel(&f.loop.panel.lab_editor, 2, 13,
                                   3) == 9);
    /* World bank reflects the commit (edited hook supplied it):
     * canvas row 3 lands on bank row 12 (row-reversed commit). */
    CHECK(lf.edited_calls >= 1);
    {
        TileSet back;
        TileSet_init(&back);
        CHECK(tile_set_sync_from_bank(
            &back, world.species_tile_bank.data,
            world.species_tile_bank_tiles));
        const int tile = tile_set_species_lab_tile_id(true, 0, 0);
        uint8_t pixel = 0;
        CHECK(tile_set_get_pixel(&back, tile, 2, 12, &pixel));
        CHECK(pixel == 9);
        TileSet_free(&back);
    }
    /* Menu copy/clear/paste/undo with the lab in front. */
    MainLoop_dispatch_command(&f.loop, 0xfd14); /* copy */
    CHECK(f.loop.panel.lab_editor.clipboard_valid);
    CHECK(f.loop.panel.last_click_action == PanelAction_LabCopy);
    MainLoop_dispatch_command(&f.loop, 0xfd16); /* clear */
    CHECK(species_lab_editor_pixel(&f.loop.panel.lab_editor, 0, 2,
                                   3) == 13);
    MainLoop_dispatch_command(&f.loop, 0xfd15); /* paste */
    CHECK(species_lab_editor_pixel(&f.loop.panel.lab_editor, 0, 2,
                                   3) == 9);
    MainLoop_dispatch_command(&f.loop, 0xfd11); /* undo paste */
    CHECK(species_lab_editor_pixel(&f.loop.panel.lab_editor, 0, 2,
                                   3) == 13);
    MainLoop_dispatch_command(&f.loop, 0xfd15); /* paste again */
    CHECK(species_lab_editor_pixel(&f.loop.panel.lab_editor, 0, 2,
                                   3) == 9);
    CHECK(f.loop.panel.lab_menu_edits == 5);

    /* Picture cycler + apply through the confirm modal. */
    click_at(&f, 294, 14, false); /* 0xd03 head + */
    CHECK(f.loop.panel.lab_picture[0] == 4);
    CHECK(f.loop.panel.lab_picture_dirty[0]);
    CHECK(proto[0x3f0] == 3); /* pending only */
    click_at(&f, 294, 74, false); /* 0xd19 apply */
    CHECK(MainLoop_modal_open(&f.loop));
    CHECK(f.loop.modal.kind == MainModal_General);
    CHECK(f.loop.modal.code == 0x3f0);
    CHECK(MainLoop_simulation_stopped(&f.loop));
    CHECK(proto[0x3f0] == 3); /* not applied before confirm */
    const int ticks_before = f.tick_total;
    MainLoop_on_timer_frame(&f.loop, 1000, true);
    CHECK(f.tick_total == ticks_before); /* tick blocked */
    CHECK(f.loop.modal.blocked_ticks >= 1);
    /* Panel + menu input blocked while modal. */
    click_at(&f, 294, 14, false);
    CHECK(f.loop.panel.lab_picture[0] == 4);
    MainLoop_dispatch_command(&f.loop, 0xfd47);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_SpeciesLab);
    /* Dismiss with Yes via the modal button hit-test. */
    {
        int results[3] = {6, 7, 0};
        RectI box, buttons[3];
        CHECK(modal_dialog_geometry(360, 260, results, 2, &box,
                                    buttons) == 2);
        const int bx = (buttons[0].left + buttons[0].right) / 2;
        const int by = (buttons[0].top + buttons[0].bottom) / 2;
        CHECK(MainLoop_on_modal_click(&f.loop, bx, by, 360, 260));
    }
    CHECK(!MainLoop_modal_open(&f.loop));
    CHECK(!MainLoop_simulation_stopped(&f.loop));
    CHECK(proto[0x3f0] == 4); /* world proto reflects the edit */
    CHECK(f.loop.panel.lab_picture_applies == 1);
    MainLoop_on_timer_frame(&f.loop, 1000, true);
    CHECK(f.tick_total > ticks_before); /* dismissal resumes */

    /* Reset discards pending; gauge click + close saves. */
    click_at(&f, 294, 14, false);
    CHECK(f.loop.panel.lab_picture[0] == 5);
    click_at(&f, 294, 54, false); /* 0xd18 reset */
    CHECK(f.loop.panel.lab_picture[0] == 4);
    CHECK(!f.loop.panel.lab_picture_dirty[0]);
    click_at(&f, 10 + 127, 207, false); /* gauge 0xd35 far right */
    CHECK(f.loop.panel.last_click_action == PanelAction_GaugeSet);
    CHECK(f.loop.panel.lab_gauges.radiation == 255);
    click_at(&f, 294, 94, false); /* 0xd1d close -> BioLab */
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_BioLab);
    CHECK(proto[0x31] == 255); /* gauge saved on close */
    CHECK(f.loop.panel.lab_gauge_saves >= 1);

    /* Plant mode: part 2 selectable, plant cycler wraps. */
    MainLoop_set_panel_species(&f.loop, true, present, 0);
    MainLoop_open_panel(&f.loop, MainPanel_SpeciesLab);
    CHECK(f.loop.panel.lab_editor_loaded);
    CHECK(f.loop.panel.lab_editor.plant_mode);
    click_at(&f, 10 + 2 * 30 + 4, 14, false);
    CHECK(f.loop.panel.bio.selected_part == 2);
    const int plant_pic = f.loop.panel.lab_picture[0];
    click_at(&f, 294, 34, false); /* 0xd12 plant shoot + */
    CHECK(f.loop.panel.lab_picture[0] ==
          (plant_pic + 1 > 7 ? 0 : plant_pic + 1));
    MainLoop_close_panel(&f.loop);

    sl_string_free(&error);
    TileSet_free(&tiles);
    World_free(&world);
    fixture_free(&f);
}

static void test_s15_modal_dialog_news(void) {
    Fixture f;
    fixture_init(&f);
    f.input.state.sim_speed = 4;
    MainLoop_open_panel(&f.loop, MainPanel_BioLab);

    /* Messages off: disaster dialog suppressed, no stop. */
    f.sim.gMessagesOn = 0;
    CHECK(!MainLoop_show_disaster_dialog(&f.loop, 7));
    CHECK(!MainLoop_modal_open(&f.loop));
    CHECK(!MainLoop_simulation_stopped(&f.loop));
    CHECK(f.loop.modal.suppressed == 1);
    /* Iconic gate likewise. */
    f.sim.gMessagesOn = 1;
    f.loop.modal.iconic = true;
    CHECK(!MainLoop_show_disaster_over_news(&f.loop, 3, 9));
    CHECK(f.loop.modal.suppressed == 2);
    f.loop.modal.iconic = false;

    /* Disaster dialog modal: tick + input blocked, rendering. */
    CHECK(MainLoop_show_disaster_dialog(&f.loop, 7));
    CHECK(MainLoop_modal_open(&f.loop));
    CHECK(f.loop.modal.bitmap_id == 0); /* code 7: no picture */
    CHECK(MainLoop_simulation_stopped(&f.loop));
    /* News queues behind it (sequential in the original). */
    CHECK(MainLoop_show_disaster_over_news(&f.loop, 3, 9));
    CHECK(f.loop.modal.queue_count == 1);
    Framebuffer fb;
    Framebuffer_init(&fb, 512, 256, 8);
    const uint64_t before = Framebuffer_checksum(&fb);
    CHECK(MainLoop_draw_modal(&f.loop, &fb));
    CHECK(Framebuffer_checksum(&fb) != before);
    CHECK(count_not(&fb, 8) > 5000);
    Framebuffer_free(&fb);
    const int ticks_before = f.tick_total;
    MainLoop_on_timer_frame(&f.loop, 1000, true);
    CHECK(f.tick_total == ticks_before);
    click_at(&f, 104, 44, false); /* panel click blocked */
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_BioLab);
    CHECK(f.loop.modal.blocked_inputs >= 1);
    /* Click outside the buttons does not dismiss. */
    CHECK(!MainLoop_on_modal_click(&f.loop, 2, 2, 512, 256));
    CHECK(MainLoop_modal_open(&f.loop));
    /* OK dismisses; queued news presents next. */
    CHECK(MainLoop_dismiss_modal(&f.loop, 1) == 1);
    CHECK(MainLoop_modal_open(&f.loop));
    CHECK(f.loop.modal.kind == MainModal_DisasterOver);
    CHECK(f.loop.modal.bitmap_id == 0x3f8);
    CHECK(f.loop.modal.news_index == 3);
    CHECK(MainLoop_simulation_stopped(&f.loop));
    /* 15 s DISASTERDLG timer auto-dismisses and resumes. */
    MainLoop_on_timer_frame(&f.loop, 14999, true);
    CHECK(MainLoop_modal_open(&f.loop));
    CHECK(f.tick_total == ticks_before);
    MainLoop_on_timer_frame(&f.loop, 1, true);
    CHECK(!MainLoop_modal_open(&f.loop));
    CHECK(f.loop.modal.auto_dismissed == 1);
    CHECK(!MainLoop_simulation_stopped(&f.loop));
    MainLoop_on_timer_frame(&f.loop, 1000, true);
    CHECK(f.tick_total > ticks_before);

    /* General dialog result mapping + preserved quirk. */
    CHECK(MainLoop_show_general_dialog(&f.loop, 0x3f0,
                                       MainModalPending_None));
    CHECK(f.loop.modal.style == 0x14);
    CHECK(MainLoop_dismiss_modal(&f.loop, 7) == 0); /* No */
    CHECK(!MainLoop_simulation_stopped(&f.loop));
    CHECK(MainLoop_show_general_dialog(&f.loop, 0x3ec,
                                       MainModalPending_None));
    CHECK(f.loop.modal.style == 0x10);
    CHECK(MainLoop_dismiss_modal(&f.loop, 2) == 2); /* unmapped */
    CHECK(MainLoop_simulation_stopped(&f.loop));    /* quirk */
    const int ticks2 = f.tick_total;
    MainLoop_on_timer_frame(&f.loop, 1000, true);
    CHECK(f.tick_total == ticks2);
    MainLoop_restart_simulation(&f.loop);
    CHECK(!MainLoop_simulation_stopped(&f.loop));
    /* Iconic early return for 0x3eb: nothing shown. */
    f.loop.modal.iconic = true;
    CHECK(MainLoop_show_general_dialog(&f.loop, 0x3eb,
                                       MainModalPending_None));
    CHECK(!MainLoop_modal_open(&f.loop));
    f.loop.modal.iconic = false;
    /* General-stop: style 0x30, unconditional restart. */
    CHECK(MainLoop_show_general_stop_dialog(&f.loop));
    CHECK(f.loop.modal.style == 0x30);
    CHECK(MainLoop_dismiss_modal(&f.loop, 1) == 1);
    CHECK(!MainLoop_simulation_stopped(&f.loop));
    CHECK(MainLoop_dismiss_modal(&f.loop, 1) == 0); /* none open */

    /* Presentation log -> modal, as main.c wires it. */
    DailyPresentationLog log;
    DailyPresentationLog_init(&log);
    PresentationConsumer consumer;
    PresentationConsumer_init(&consumer);
    log.dialog_queue[0] = 11;
    log.disaster_dialogs = 1;
    log.last_disaster_dialog = 11;
    PresentationHooks hooks;
    PresentationHooks_init(&hooks);
    PresRec rec;
    memset(&rec, 0, sizeof rec);
    hooks.show_dialog.fn = pres_rec_dialog;
    hooks.show_dialog.ctx = &rec;
    /* pres_rec_dialog only records; raise the modal directly
     * from the consumed state to mirror main's hook. */
    CHECK(presentation_consume(&consumer, &log, &hooks) == 1);
    CHECK(consumer.dialog_visible && consumer.dialog_code == 11);
    CHECK(MainLoop_show_disaster_dialog(&f.loop,
                                        consumer.dialog_code));
    CHECK(MainLoop_modal_open(&f.loop));
    CHECK(MainLoop_dismiss_modal(&f.loop, 1) == 1);
    fixture_free(&f);
}

/* Session 15 disc geometry: the _ProcSpeciesLab objects the
 * click producer routes exist in the user's WINGALF window 13
 * (canvas 0xd2f is 16 cells x 8px), and BioLab 0xc09 exists. */
static void test_s15_disc_lab_geometry(const char *dir) {
    SlBytes dat, ndx;
    char used_dir[1024] = "";
    if (!read_disc_file(dir, "WINGALF.DAT", &dat, used_dir,
                        sizeof used_dir) ||
        !read_disc_file(dir, "WINGALF.NDX", &ndx, used_dir,
                        sizeof used_dir)) {
        sl_bytes_free(&dat);
        sl_bytes_free(&ndx);
        return;
    }
    WingalfArchive archive;
    WingalfArchive_init(&archive);
    WingalfWindows windows;
    WingalfWindows_init(&windows);
    SlString error;
    sl_string_init(&error);
    CHECK(parse_wingalf_archive(
        &dat, sl_const_byte_span(ndx.data, ndx.size), &archive,
        &error));
    CHECK(parse_wingalf_windows(
        sl_const_byte_span(archive.dat.data, archive.dat.size),
        sl_const_byte_span(ndx.data, ndx.size), &windows, &error));
    recalc_windows(&windows, false);
    const WindowDef *lab = WingalfWindows_find(&windows, 13);
    CHECK(lab != NULL);
    if (lab) {
        const int objects[] = {0x03, 0x12, 0x18, 0x19, 0x1d, 0x24,
                               0x2e, 0x2f, 0x31, 0x32, 0x35, 0x36,
                               0x37};
        for (size_t i = 0; i < sizeof objects / sizeof objects[0];
             ++i) {
            CHECK(objects[i] < (int)lab->objects.size);
            if (objects[i] < (int)lab->objects.size) {
                const ObjectDef *o = &lab->objects.data[objects[i]];
                printf("s15 lab obj 0xd%02x rect %d,%d-%d,%d "
                       "type %d\n",
                       objects[i], o->client_rect[0],
                       o->client_rect[1], o->client_rect[2],
                       o->client_rect[3], o->type);
                CHECK(o->rect_resolved);
            }
        }
        if (0x2f < (int)lab->objects.size) {
            const ObjectDef *canvas = &lab->objects.data[0x2f];
            const int w =
                canvas->client_rect[2] - canvas->client_rect[0] + 1;
            const int h =
                canvas->client_rect[3] - canvas->client_rect[1] + 1;
            printf("s15 canvas %dx%d\n", w, h);
            CHECK(w >= 128 && h >= 128);
        }
    }
    const WindowDef *bio = WingalfWindows_find(&windows, 12);
    CHECK(bio != NULL);
    if (bio) CHECK(0x09 < (int)bio->objects.size);
    sl_string_free(&error);
    WingalfWindows_free(&windows);
    WingalfArchive_free(&archive);
    sl_bytes_free(&dat);
    sl_bytes_free(&ndx);
}

/* Session 15: WinHelp viewer adopted in MainLoop (disc). */
static void test_s15_help_mainloop(const char *dir) {
    SlBytes hlp;
    char used[1024] = "";
    if (!read_disc_file(dir, "SL31.HLP", &hlp, used, sizeof used)) {
        printf("disc help not found, skipping\n");
        sl_bytes_free(&hlp);
        return;
    }
    Fixture f;
    fixture_init(&f);
    CHECK(!MainLoop_help_open(&f.loop));
    CHECK(MainLoop_load_help(
        &f.loop, sl_const_byte_span(hlp.data, hlp.size)));
    CHECK(MainLoop_open_help_contents(&f.loop));
    CHECK(MainLoop_help_open(&f.loop));
    CHECK(winhelp_view_line_count(&f.loop.help_view) > 0);
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 480, 0);
    CHECK(MainLoop_draw_help(&f.loop, &fb));
    CHECK(count_not(&fb, 0) > 1000);
    MainLoop_scroll_help(&f.loop, 5);
    CHECK(f.loop.help_view.scroll_line <= 5);
    MainLoop_close_help(&f.loop);
    CHECK(!MainLoop_help_open(&f.loop));
    CHECK(!MainLoop_draw_help(&f.loop, &fb));
    Framebuffer_free(&fb);
    fixture_free(&f);
    sl_bytes_free(&hlp);
}

int main(int argc, char **argv) {
    test_menu_opens_panels();
    test_panel_clicks();
    test_panel_no_windows();
    test_s13_layout_synthetic();
    test_s13_tile_roundtrip();
    test_s13_presentation();
    test_s15_species_lab_clicks();
    test_s15_modal_dialog_news();
    if (argc > 1) {
        test_disc(argv[1]);
        test_s13_disc_layout_and_datalog(argv[1]);
        test_s15_disc_lab_geometry(argv[1]);
        test_s15_help_mainloop(argv[1]);
    }
    printf("session10_main_test: %d checks, %d failures\n", checks,
           failures);
    return failures ? 1 : 0;
}
