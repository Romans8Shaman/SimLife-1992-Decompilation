/* Session-12 slice A + session-13 slice 4 tests: census helper bodies (10:0x46ee,
 * 10:0xb854, 10:0x9010, 10:0x9476) + census_proc_handle wired
 * into MainLoop click dispatch for all nine census windows.
 * Synthetic checks always run; with argv[1] = disc root (or
 * SIMLIFE dir) the BREMSBIZ 64-tick checksum identity is also
 * checked.  Not in CMakeLists yet (coordinator owns it): wire
 * as session12_census_test linked win16_shim simlife_platform
 * simlife_core, argv = disc dir like session11_census_test.
 * Standalone: see notes/session12_census.md. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "census_graph.h"
#include "input_handlers.h"
#include "main_loop.h"
#include "sim_state.h"
#include "sound.h"
#include "ui_panels.h"
#include "world.h"

static int checks = 0, failures = 0;
#define CHECK(cond) do { ++checks; if (!(cond)) { ++failures; \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); } } while (0)

/* --- Hook log ---------------------------------------------------- */
typedef struct {
    int menu_resource, menu_sel;
    int species;
    bool species_animal, species_all;
    int census_choice; /* -1 = unchanged */
    int tutor_id, help_id;
    int gene, foodweb_group, foodweb_index;
    int lab_species;
    bool lab_animal;
} HookLog;

static void hook_menu(void *ctx, int resource, int *sel) {
    HookLog *l = ctx;
    l->menu_resource = resource;
    *sel = l->menu_sel;
}
static void hook_species(void *ctx, bool all_enable, int *species,
                         bool *animal, bool *all) {
    HookLog *l = ctx;
    (void)all_enable;
    *species = l->species;
    *animal = l->species_animal;
    *all = l->species_all;
}
static int hook_census_menu(void *ctx, int current) {
    HookLog *l = ctx;
    return l->census_choice >= 0 ? l->census_choice : current;
}
static void hook_tutor(void *ctx, int id, int arg) {
    (void)arg;
    ((HookLog *)ctx)->tutor_id = id;
}
static void hook_help(void *ctx, int id) {
    ((HookLog *)ctx)->help_id = id;
}
static void hook_gene(void *ctx, int gene) {
    ((HookLog *)ctx)->gene = gene;
}
static void hook_bar(void *ctx, int group, int index) {
    HookLog *l = ctx;
    l->foodweb_group = group;
    l->foodweb_index = index;
}
static void hook_lab(void *ctx, bool animal, int species) {
    HookLog *l = ctx;
    l->lab_animal = animal;
    l->lab_species = species;
}
static void hooks_init(HookLog *l, CensusProcHooks *h) {
    memset(l, 0, sizeof *l);
    l->species = -1;
    l->census_choice = -1;
    l->lab_species = -1;
    CensusProcHooks_init(h);
    h->menu_popup.fn = hook_menu;       h->menu_popup.ctx = l;
    h->species_popup.fn = hook_species; h->species_popup.ctx = l;
    h->census_menu.fn = hook_census_menu; h->census_menu.ctx = l;
    h->tutor.fn = hook_tutor;           h->tutor.ctx = l;
    h->help.fn = hook_help;             h->help.ctx = l;
    h->genepool_gene.fn = hook_gene;    h->genepool_gene.ctx = l;
    h->foodweb_bar.fn = hook_bar;       h->foodweb_bar.ctx = l;
    h->open_species_lab.fn = hook_lab;  h->open_species_lab.ctx = l;
}

/* --- Helper 10:0x46ee -------------------------------------------- */
static void test_graph_sel_all(void) {
    SimState sim;
    SimState_init(&sim);
    sim.gRedGraphSel = 3;
    sim.gBlueGraphSel = 13;
    sim.gGreenGraphSel = 3;
    sim.gYellowGraphSel = 7;
    CensusGraphSelLabelUpdate up[3];
    const int changed = census_graph_apply_sel_all(&sim, 13, up);
    CHECK(changed == 2); /* blue already 13 */
    CHECK(sim.gRedGraphSel == 13 && sim.gBlueGraphSel == 13 &&
          sim.gGreenGraphSel == 13);
    CHECK(sim.gYellowGraphSel == 7); /* yellow untouched [V] */
    CHECK(up[0].object_id == 0x1408 && up[0].color == 1 &&
          up[0].changed && up[0].label_index == 0x13);
    CHECK(up[1].object_id == 0x1410 && up[1].color == 4 &&
          !up[1].changed);
    CHECK(up[2].object_id == 0x1411 && up[2].color == 2 &&
          up[2].changed);
    CHECK(census_graph_apply_sel_all(&sim, 13, NULL) == 0);
    CHECK(census_graph_apply_sel_all(NULL, 3, NULL) == 0);

    /* Through the proc: Ctrl-sel from the yellow button still
     * leaves yellow alone; no-change Ctrl redraws nothing. */
    CensusProcState st;
    CensusProcState_init(&st, &sim);
    HookLog log;
    CensusProcHooks hooks;
    hooks_init(&log, &hooks);
    CensusProcEvent ev;
    CensusProcEvent_init(&ev);
    ev.object_id = 0x141e; /* yellow sel */
    ev.ctrl_down = true;
    log.menu_sel = 4;
    CensusProcResult r =
        census_proc_handle(CensusWindow_Graph, &st, &ev, &hooks);
    CHECK(r.handled && r.redraw);
    CHECK(sim.gRedGraphSel == 4 && sim.gBlueGraphSel == 4 &&
          sim.gGreenGraphSel == 4 && sim.gYellowGraphSel == 7);
    r = census_proc_handle(CensusWindow_Graph, &st, &ev, &hooks);
    CHECK(r.handled && !r.redraw);
}

/* --- Helper 10:0xb854 -------------------------------------------- */
static void test_genepool_gene(void) {
    int label = 0, anchor = 0, clicked = 0;
    CHECK(census_genepool_gene_objects(0, &label, &anchor, &clicked));
    CHECK(label == 0x160e && anchor == 0x160f && clicked == 0x1610);
    CHECK(census_genepool_gene_objects(5, &label, &anchor, &clicked));
    CHECK(label == 0x1615 && anchor == 0x161d && clicked == 0x1625);
    CHECK(census_genepool_gene_objects(8, &label, &anchor, &clicked));
    CHECK(label == 0x1618 && anchor == 0x1620 && clicked == 0x1628);
    CHECK(!census_genepool_gene_objects(9, NULL, NULL, NULL));
    CHECK(census_genepool_gene_menu_resource(true) == 0x2d);
    CHECK(census_genepool_gene_menu_resource(false) == 0x2b);

    SimState sim;
    SimState_init(&sim);
    CensusProcState st;
    CensusProcState_init(&st, &sim);
    HookLog log;
    CensusProcHooks hooks;
    hooks_init(&log, &hooks);
    CensusProcEvent ev;
    CensusProcEvent_init(&ev);

    /* Plant: resource 0x2b, changed byte stored + redraw. */
    sim.gGeneAnimalDown = 0;
    sim.gCGeneSelPlant[3] = 1;
    ev.object_id = 0x1623; /* gene 3 */
    log.menu_sel = 6;
    CensusProcResult r =
        census_proc_handle(CensusWindow_GenePool, &st, &ev, &hooks);
    CHECK(r.handled && r.redraw && r.gene_index == 3);
    CHECK(log.menu_resource == 0x2b && log.gene == 3);
    CHECK(sim.gCGeneSelPlant[3] == 6);
    /* Unchanged pick: no redraw. */
    r = census_proc_handle(CensusWindow_GenePool, &st, &ev, &hooks);
    CHECK(r.handled && !r.redraw && sim.gCGeneSelPlant[3] == 6);
    /* Animal: resource 0x2d, animal array. */
    sim.gGeneAnimalDown = 1;
    sim.gCGeneSelAnimal[0] = 2;
    ev.object_id = 0x1610; /* gene 0 */
    log.menu_sel = 5;
    r = census_proc_handle(CensusWindow_GenePool, &st, &ev, &hooks);
    CHECK(r.redraw && r.gene_index == 0);
    CHECK(log.menu_resource == 0x2d && sim.gCGeneSelAnimal[0] == 5);
    CHECK(sim.gCGeneSelPlant[0] == 0);
}

/* --- Helpers 10:0x9010 / 10:0x9476 ------------------------------- */
static void test_foodweb_bars(void) {
    SimState sim;
    SimState_init(&sim);
    CensusProcState st;
    CensusProcState_init(&st, &sim);
    st.foodweb_rank_index[2] = 9;  /* A */
    st.foodweb_other_index[2] = 4; /* B */
    st.foodweb_other_kind[2] = 1;  /* plant */

    /* Group 0 plain: select B as plant, show-one. */
    sim.gWebShowOneDown = 0;
    CensusProcResult r = census_foodweb_bar_click(&st, 0, 2, false,
                                                  false);
    CHECK(r.handled && r.redraw && !r.open_attractor);
    CHECK(sim.gWebSpecies == 4 && sim.gWebAnimalsDown == 0 &&
          sim.gWebShowOneDown == 1);
    CHECK(st.foodweb_proto_species == 4 && st.foodweb_proto_plant);

    /* Group 1 in show-one: no-op. */
    r = census_foodweb_bar_click(&st, 1, 2, false, false);
    CHECK(r.handled && !r.redraw && sim.gWebSpecies == 4);

    /* Group 1 in show-all: select A as animal. */
    sim.gWebShowOneDown = 0;
    r = census_foodweb_bar_click(&st, 1, 2, false, false);
    CHECK(r.redraw && sim.gWebSpecies == 9 &&
          sim.gWebAnimalsDown == 1 && sim.gWebShowOneDown == 1);
    CHECK(st.foodweb_proto_species == 9 && !st.foodweb_proto_plant);

    /* Ctrl in show-all: attractor (x=B plant, y=A), close
     * food web unless Shift.  Group 0 sets gWebSpecies first. */
    sim.gWebShowOneDown = 0;
    sim.gWebSpecies = 0;
    r = census_foodweb_bar_click(&st, 0, 2, true, false);
    CHECK(r.open_attractor && r.attractor_x_plant &&
          r.attractor_x_species == 4 && r.attractor_y_species == 9);
    CHECK(r.close_current && sim.gWebSpecies == 4);
    CHECK(st.attract_x_species == 4 && st.attract_y_species == 9 &&
          st.attract_x_animal); /* ds:0x72e2 = x-is-plant */
    r = census_foodweb_bar_click(&st, 1, 2, true, true);
    CHECK(r.open_attractor && !r.close_current);
    CHECK(sim.gWebSpecies == 4); /* group 1 Ctrl: unchanged */

    /* Ctrl in show-one (group 0): falls through to select. */
    sim.gWebShowOneDown = 1;
    st.foodweb_other_kind[2] = 0; /* animal B */
    r = census_foodweb_bar_click(&st, 0, 2, true, false);
    CHECK(!r.open_attractor && r.redraw &&
          sim.gWebAnimalsDown == 1 && !st.foodweb_proto_plant);

    /* Empty / kind-3 no-ops, before any state change. */
    sim.gWebShowOneDown = 0;
    sim.gWebSpecies = 7;
    st.foodweb_other_kind[2] = 3;
    r = census_foodweb_bar_click(&st, 0, 2, false, false);
    CHECK(!r.redraw && sim.gWebSpecies == 7 &&
          sim.gWebShowOneDown == 0);
    r = census_foodweb_bar_click(&st, 1, 2, true, false);
    CHECK(!r.open_attractor); /* kind 3 excluded in Ctrl path */
    st.foodweb_other_index[2] = -1;
    st.foodweb_other_kind[2] = 0;
    r = census_foodweb_bar_click(&st, 0, 2, false, false);
    CHECK(!r.redraw && sim.gWebSpecies == 7);
    st.foodweb_rank_index[2] = -1;
    r = census_foodweb_bar_click(&st, 1, 2, false, false);
    CHECK(!r.redraw && sim.gWebSpecies == 7);

    /* Proto-gone refresh tail clears the selection. */
    bool zoo[32] = {0};
    st.zoo_present = zoo;
    st.foodweb_rank_index[2] = 9;
    sim.gWebShowOneDown = 0;
    r = census_foodweb_bar_click(&st, 1, 2, false, false);
    CHECK(r.redraw && sim.gWebSpecies == -1 &&
          st.foodweb_proto_species == -1);
    st.zoo_present = NULL;
}

/* --- MainLoop synthetic fixture ---------------------------------- */
typedef struct {
    SimState sim;
    NullSink sink;
    MainLoop loop;
    GameInputHandler input;
    WingalfWindows windows;
    DrawContext ctx;
    HookLog log;
} Fixture;

static void set_obj(WindowDef *w, int index, int l, int t, int r,
                    int b) {
    ObjectDef *o = &w->objects.data[index];
    o->index = index;
    o->type = 1;
    o->flags24 = (uint8_t)(kFlagVisible | kFlagSelectable);
    o->client_rect[0] = (int16_t)l;
    o->client_rect[1] = (int16_t)t;
    o->client_rect[2] = (int16_t)r;
    o->client_rect[3] = (int16_t)b;
    o->rect_resolved = true;
}
static void make_window(WingalfWindows *all, int index, int objects,
                        int header_x, int header_y) {
    WindowDef w;
    WindowDef_init(&w);
    w.index = index;
    w.header[0] = (int16_t)header_x;
    w.header[1] = (int16_t)header_y;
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

static void fixture_init(Fixture *f) {
    memset(f, 0, sizeof *f);
    SimState_init(&f->sim);
    NullSink_init(&f->sink, 22050, 1);
    MainLoop_init(&f->loop, &f->sim, NullSink_as_sink(&f->sink),
                  NULL);
    InputHooks input_hooks;
    MainLoop_make_input_hooks(&f->loop, &input_hooks);
    GameInputHandler_init(&f->input, &f->sim, &input_hooks);
    MainLoop_bind_input(&f->loop, &f->input);
    CensusProcHooks hooks;
    hooks_init(&f->log, &hooks);
    MainLoop_set_census_hooks(&f->loop, &hooks);

    WingalfWindows_init(&f->windows);
    /* All nine census windows, authored header origins inside
     * 640x480, plus SpeciesLab for grid double-click nav. */
    make_window(&f->windows, 13, 0x2f, 100, 60);
    make_window(&f->windows, 17, 0x10, 200, 100);
    make_window(&f->windows, 20, 0x40, 200, 80);
    make_window(&f->windows, 21, 0x14, 150, 90);
    make_window(&f->windows, 22, 0x50, 120, 70);
    make_window(&f->windows, 23, 0x16, 180, 110);
    make_window(&f->windows, 24, 0x28, 140, 85);
    make_window(&f->windows, 25, 0x0c, 160, 95);
    make_window(&f->windows, 26, 0x30, 130, 75);
    make_window(&f->windows, 28, 0x0e, 170, 105);
    /* Graph grid/objects used below. */
    set_obj(find_window(&f->windows, 20), 0x02, 10, 10, 209, 129);
    set_obj(find_window(&f->windows, 25), 0x06, 0, 0, 179, 131);
    set_obj(find_window(&f->windows, 28), 0x08, 0, 100, 199, 319);
    MainLoop_set_panel_windows(&f->loop, &f->windows);
    DrawContext_init(&f->ctx);
    SL_VEC_RESIZE(f->ctx.colors.entries, 25);
    for (size_t i = 0; i < f->ctx.colors.entries.size; ++i)
        ColorEntry_init(&f->ctx.colors.entries.data[i]);
}
static void fixture_free(Fixture *f) {
    GameInputHandler_free(&f->input);
    MainLoop_free(&f->loop);
    DrawContext_free(&f->ctx);
    WingalfWindows_free(&f->windows);
    NullSink_free(&f->sink);
}

/* Direct synthetic _DoEvent click on the foreground panel. */
static bool click_obj(Fixture *f, UiWindowKind kind, int object_id,
                      int x, int y, bool dbl, bool ctrl, bool shift) {
    UiEvent ev;
    UiEvent_init(&ev);
    ev.kind = kind;
    ev.object_id = object_id;
    ev.x = x;
    ev.y = y;
    ev.event_word = dbl ? kEventLeftDblClk : kEventLeftDown;
    ev.modifier_word = (shift ? 3 : 0) | (ctrl ? 4 : 0);
    return MainLoop_on_panel_event(&f->loop, &ev);
}

static void test_mainloop_census_clicks(void) {
    Fixture f;
    fixture_init(&f);

    /* Panel <-> census kind mapping, all nine. */
    static const MainPanel panels[9] = {
        MainPanel_CensusGraph, MainPanel_CensusDiversity,
        MainPanel_CensusEvaluation, MainPanel_CensusGenePool,
        MainPanel_CensusAttractor, MainPanel_CensusMortality,
        MainPanel_CensusPopulation, MainPanel_CensusFoodWeb,
        MainPanel_CensusHistory};
    for (int i = 0; i < 9; ++i) {
        CensusWindowKind kind;
        CHECK(MainPanel_census_kind(panels[i], &kind));
        CHECK(MainPanel_from_census_kind(kind) == panels[i]);
        CHECK(MainPanel_window_id(panels[i]) ==
              census_window_info(kind)->win_id);
    }
    CHECK(!MainPanel_census_kind(MainPanel_BioLab, NULL));

    /* Graph: day/year + Ctrl-sel through MainLoop. */
    CHECK(MainLoop_open_panel(&f.loop, MainPanel_CensusGraph));
    f.sim.gGraphScalesDayDown = 1;
    CHECK(click_obj(&f, UiWindowKind_CensusGraph, 0x1404, 0, 0,
                    false, false, false));
    CHECK(f.sim.gGraphScalesDayDown == 0);
    f.sim.gYellowGraphSel = 7;
    f.log.menu_sel = 13;
    CHECK(click_obj(&f, UiWindowKind_CensusGraph, 0x140a, 0, 0,
                    false, true, false));
    CHECK(f.sim.gRedGraphSel == 13 && f.sim.gYellowGraphSel == 7);
    /* Unhandled graph object: dispatched, no toggle (the old
     * reconstructed double-click toggle is gone). */
    const uint64_t disp = f.loop.panel.census_dispatches;
    CHECK(!click_obj(&f, UiWindowKind_CensusGraph, 0x1402, 50, 50,
                     true, false, false));
    CHECK(f.loop.panel.census_dispatches == disp + 1);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_CensusGraph);
    /* Release ignored, not dispatched. */
    UiEvent ev;
    UiEvent_init(&ev);
    ev.kind = UiWindowKind_CensusGraph;
    ev.object_id = 0x1403;
    ev.event_word = kEventLeftUp;
    CHECK(!MainLoop_on_panel_event(&f.loop, &ev));
    CHECK(f.loop.panel.census_dispatches == disp + 1);

    /* Nav button graph -> history (0x1438), then history
     * scroll + line select with object-rect hit geometry. */
    CHECK(click_obj(&f, UiWindowKind_CensusGraph, 0x1438, 0, 0,
                    false, false, false));
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_CensusHistory);
    CHECK(MainLoop_is_window_open(&f.loop, 0x1c00));
    CHECK(!MainLoop_is_window_open(&f.loop, 0x1400));
    static uint8_t events[200];
    memset(events, 1, sizeof events);
    f.loop.panel.census_state.history_events = events;
    CHECK(click_obj(&f, UiWindowKind_CensusHistory, 0x1c02, 0, 0,
                    false, false, false));
    CHECK(f.loop.panel.census_state.history_scroll == 11);
    f.loop.panel.census_state.history_species_by_line[2] = 0x83;
    /* Object 0x1c08 rect top=100 (origin 0); y for line 2. */
    CHECK(click_obj(&f, UiWindowKind_CensusHistory, 0x1c08, 10,
                    100 + 0x10 + 25, false, false, false));
    CHECK(f.loop.panel.census_state.history_selected_line == 2);

    /* Census menu choice: history menu button -> population. */
    f.log.census_choice = 7;
    CHECK(click_obj(&f, UiWindowKind_CensusHistory, 0x1c05, 0, 0,
                    false, false, false));
    CHECK(MainLoop_active_panel(&f.loop) ==
          MainPanel_CensusPopulation);
    f.log.census_choice = -1;

    /* Population grid: select, double-click -> SpeciesLab. */
    f.sim.gCensusPopAnimalsDown = 1;
    f.sim.gPopSelectedSpecies = -1;
    const int gy = 131 - 3 * ((131 >> 2) - 2) - 20;
    CHECK(click_obj(&f, UiWindowKind_CensusPopulation, 0x1906, 20,
                    gy, false, false, false));
    CHECK(f.sim.gPopSelectedSpecies == 0);
    CHECK(click_obj(&f, UiWindowKind_CensusPopulation, 0x1906, 20,
                    gy, true, false, false));
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_SpeciesLab);
    CHECK(f.log.lab_species == 0 && f.log.lab_animal);
    CHECK(f.loop.panel.bio.species_index == 0 &&
          !f.loop.panel.bio.plant_mode);

    /* Food web bar Ctrl -> attractor; attractor -> food web. */
    CHECK(MainLoop_open_panel(&f.loop, MainPanel_CensusFoodWeb));
    f.sim.gWebShowOneDown = 0;
    f.loop.panel.census_state.foodweb_rank_index[1] = 9;
    f.loop.panel.census_state.foodweb_other_index[1] = 4;
    f.loop.panel.census_state.foodweb_other_kind[1] = 1;
    CHECK(click_obj(&f, UiWindowKind_CensusFoodWeb, 0x1a18, 0, 0,
                    false, true, false));
    CHECK(MainLoop_active_panel(&f.loop) ==
          MainPanel_CensusAttractor);
    CHECK(f.loop.panel.last_census_result.open_attractor);
    CHECK(f.loop.panel.census_state.attract_x_species == 4);
    CHECK(click_obj(&f, UiWindowKind_CensusAttractor, 0x1705, 0, 0,
                    false, false, false));
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_CensusFoodWeb);

    /* Gene pool row through MainLoop (plant resource 0x2b). */
    CHECK(MainLoop_open_panel(&f.loop, MainPanel_CensusGenePool));
    f.sim.gGeneAnimalDown = 0;
    f.log.menu_sel = 6;
    CHECK(click_obj(&f, UiWindowKind_CensusGenePool, 0x1623, 0, 0,
                    false, false, false));
    CHECK(f.sim.gCGeneSelPlant[3] == 6 &&
          f.log.menu_resource == 0x2b);

    /* Diversity / evaluation / mortality dispatch smoke. */
    CHECK(MainLoop_open_panel(&f.loop, MainPanel_CensusDiversity));
    f.sim.gDiversityAnimalDown = 1;
    CHECK(click_obj(&f, UiWindowKind_CensusDiversity, 0x1105, 0, 0,
                    false, false, false));
    CHECK(f.sim.gDiversityAnimalDown == 0);
    CHECK(MainLoop_open_panel(&f.loop, MainPanel_CensusEvaluation));
    f.loop.panel.census_state.eval_values[0] = 42;
    CHECK(click_obj(&f, UiWindowKind_Evaluation, 0x1503, 0, 0,
                    false, false, false));
    CHECK(f.loop.panel.last_census_result.message_value == 42);
    /* Session 50: the picture click now presents the
     * _ShowMessage modal (was a dead click); dismiss it before
     * driving further panels. */
    CHECK(f.loop.modal.open);
    MainLoop_dismiss_modal(&f.loop, 1);
    CHECK(MainLoop_open_panel(&f.loop, MainPanel_CensusMortality));
    f.sim.gMortAllDeathsUp = 0;
    CHECK(click_obj(&f, UiWindowKind_CensusMortality, 0x1803, 0, 0,
                    false, false, false));
    CHECK(f.sim.gMortAllDeathsUp == 1);

    /* Foreground: Shift-nav keeps graph in open_windows; a
     * click on it foregrounds without dispatching. */
    CHECK(MainLoop_open_panel(&f.loop, MainPanel_CensusGraph));
    CHECK(click_obj(&f, UiWindowKind_CensusGraph, 0x1437, 0, 0,
                    false, false, true)); /* -> gene pool, Shift */
    CHECK(MainLoop_active_panel(&f.loop) ==
          MainPanel_CensusGenePool);
    CHECK(MainLoop_is_window_open(&f.loop, 0x1400));
    const uint64_t disp2 = f.loop.panel.census_dispatches;
    f.sim.gGraphScalesDayDown = 1;
    CHECK(click_obj(&f, UiWindowKind_CensusGraph, 0x1404, 0, 0,
                    false, false, false));
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_CensusGraph);
    CHECK(f.loop.panel.census_dispatches == disp2);
    CHECK(f.sim.gGraphScalesDayDown == 1); /* not dispatched */
    /* Now foreground: the same click dispatches. */
    CHECK(click_obj(&f, UiWindowKind_CensusGraph, 0x1404, 0, 0,
                    false, false, false));
    CHECK(f.sim.gGraphScalesDayDown == 0);
    /* Non-open census kind click ignored. */
    CHECK(!click_obj(&f, UiWindowKind_CensusHistory, 0x1c02, 0, 0,
                     false, false, false));

    fixture_free(&f);
}

/* --- Draw + 640x480 layout --------------------------------------- */
static void test_draw_and_layout(void) {
    Fixture f;
    fixture_init(&f);
    /* Every census panel draws on its synthetic window. */
    static const MainPanel panels[9] = {
        MainPanel_CensusGraph, MainPanel_CensusDiversity,
        MainPanel_CensusEvaluation, MainPanel_CensusGenePool,
        MainPanel_CensusAttractor, MainPanel_CensusMortality,
        MainPanel_CensusPopulation, MainPanel_CensusFoodWeb,
        MainPanel_CensusHistory};
    for (int i = 0; i < 9; ++i) {
        CHECK(MainLoop_open_panel(&f.loop, panels[i]));
        Framebuffer fb;
        Framebuffer_init(&fb, 640, 480, 8);
        CHECK(MainLoop_draw_active_panel(&f.loop, &fb, &f.ctx, NULL,
                                         NULL));
        Framebuffer_free(&fb);
    }
    /* Authored origin at 640x480 (graph header 200,80; bbox
     * min 0,0 from object 0), centred at 512x256. */
    CHECK(MainLoop_open_panel(&f.loop, MainPanel_CensusGraph));
    int ox = -1, oy = -1;
    MainLoop_panel_layout_origin(&f.loop, 640, 480, &ox, &oy);
    CHECK(ox == 200 && oy == 80);
    MainLoop_panel_layout_origin(&f.loop, 512, 256, &ox, &oy);
    CHECK(ox == (512 - 360) / 2 && oy == (256 - 260) / 2);
    fixture_free(&f);
}

/* --- Session 13: food-web B ranking ------------------------------ */
static void test_s13_foodweb_b_ranking(void) {
    uint32_t plant[32] = {0}, animal[32] = {0};
    plant[2] = 100;
    animal[2] = 100; /* plant wins the same-index tie */
    animal[5] = 100;
    plant[1] = 50;
    CensusFoodWebOtherRanking other;
    CensusFoodWebOtherRanking_init(&other);
    census_foodweb_rank_other_show_one(plant, animal, 400, &other);
    CHECK(other.produced && !other.show_all && other.count == 5);
    CHECK(other.total == 450); /* krill 400>>2 = 100 included */
    CHECK(other.index[0] == 2 && other.kind[0] == 1);
    CHECK(other.index[1] == 2 && other.kind[1] == 2);
    CHECK(other.index[2] == 5 && other.kind[2] == 2);
    CHECK(other.index[3] == 0x20 && other.kind[3] == 3);
    CHECK(other.index[4] == 1 && other.kind[4] == 1);
    CHECK(other.index[5] == -1 && other.value[0] == 100);

    /* Stale kind/value on unpicked rounds [V quirk]. */
    memset(plant, 0, sizeof plant);
    memset(animal, 0, sizeof animal);
    CensusFoodWebOtherRanking_init(&other);
    other.kind[7] = 9;
    other.value[7] = 123;
    census_foodweb_rank_other_show_one(plant, animal, 0, &other);
    CHECK(other.count == 0 && other.index[7] == -1);
    CHECK(other.kind[7] == 9 && other.value[7] == 123);

    /* Signed compare: 0x80000000 never picks. */
    plant[0] = 0x80000000u;
    animal[1] = 10;
    CensusFoodWebOtherRanking_init(&other);
    census_foodweb_rank_other_show_one(plant, animal, 0, &other);
    CHECK(other.count == 1 && other.index[0] == 1 &&
          other.kind[0] == 2);

    /* Show-all producer 10:0x881e. */
    static uint32_t pv[32][32], av[32][32];
    memset(pv, 0, sizeof pv);
    memset(av, 0, sizeof av);
    bool zoo_p[32] = {0}, leaf_p[32] = {0};
    zoo_p[0] = zoo_p[1] = true;
    leaf_p[0] = leaf_p[1] = true;
    pv[0][0] = 100;
    av[0][0] = 100;
    pv[0][1] = 100;
    av[1][1] = 95;
    av[1][0] = 90;
    uint32_t krill[32] = {0};
    krill[0] = 440; /* >>2 = 110, top rank */
    census_foodweb_rank_show_all(zoo_p, leaf_p, true, false, false,
                                 pv, av, krill, &other);
    CHECK(other.show_all && other.produced && other.count == 6);
    CHECK(other.total == 100 + 100 + 100 + 95 + 90 + 110);
    CHECK(other.a_index[0] == 0 && other.index[0] == 0x21 &&
          other.kind[0] == 3 && other.value[0] == 110);
    CHECK(other.a_index[1] == 0 && other.index[1] == 0 &&
          other.kind[1] == 1);
    CHECK(other.a_index[2] == 0 && other.index[2] == 0 &&
          other.kind[2] == 2);
    CHECK(other.a_index[3] == 1 && other.index[3] == 0 &&
          other.kind[3] == 1);
    CHECK(other.a_index[4] == 1 && other.index[4] == 1 &&
          other.kind[4] == 2);
    CHECK(other.a_index[5] == 0 && other.index[5] == 1 &&
          other.kind[5] == 2);
    CHECK(other.a_index[6] == -1 && other.index[6] == -1);

    /* Diet-leaf gate excludes animal + krill candidates. */
    census_foodweb_rank_show_all(zoo_p, leaf_p, false, true, false,
                                 pv, av, krill, &other);
    CHECK(other.count == 2 && other.total == 200);
    CHECK(other.kind[0] == 1 && other.kind[1] == 1);

    /* Bar width [V] and A-rank zero tail correction. */
    CHECK(census_foodweb_bar_width(50, 100, 30) == 15);
    CHECK(census_foodweb_bar_width(1, 1000, 30) == 2);
    CHECK(census_foodweb_bar_width(0, 100, 30) == 2);
    CHECK(census_foodweb_bar_width(200, 100, 30) == 0);
    CHECK(census_foodweb_bar_width(10, 0, 30) == 0);
    CHECK(census_foodweb_bar_width(0xffffff00u, 100, 30) == -76);
    CHECK(census_foodweb_other_tile_id(1, 2) == 2 * 4 + 0x302);
    CHECK(census_foodweb_other_tile_id(3, 0x20) == 0x21b);
    CHECK(census_foodweb_other_tile_id(0, 2) == -1);
    uint32_t values[32] = {0};
    bool present[32];
    for (int i = 0; i < 32; ++i) present[i] = true;
    CensusFoodWebRanking ranking;
    census_foodweb_rank(values, present, &ranking);
    CHECK(ranking.count == 0 && ranking.index[0] == -1);
    values[3] = 5;
    census_foodweb_rank(values, present, &ranking);
    CHECK(ranking.count == 1 && ranking.index[0] == 3 &&
          ranking.index[1] == -1);
}

static void s13_put32(uint8_t *proto, int offset, uint32_t v) {
    proto[offset] = (uint8_t)v;
    proto[offset + 1] = (uint8_t)(v >> 8);
    proto[offset + 2] = (uint8_t)(v >> 16);
    proto[offset + 3] = (uint8_t)(v >> 24);
}

static void test_s13_live_foodweb_fill(void) {
    static uint8_t zoo0[0x400], zoo1[0x400], leaf0[0x400];
    memset(zoo0, 0, sizeof zoo0);
    memset(zoo1, 0, sizeof zoo1);
    memset(leaf0, 0, sizeof leaf0);
    s13_put32(leaf0, 0xc6, 70);      /* leaf0 eaten by animal 0 */
    s13_put32(zoo1, 0xc6, 30);       /* zoo1 eaten by animal 0 */
    s13_put32(zoo0, 0xc6 + 4, 40);   /* zoo0 eaten by animal 1 */
    SimState sim;
    SimState_init(&sim);
    sim.gKrillPredStats[0] = 80;     /* krill for animal 0: 20 */
    CensusLiveInput in;
    CensusLiveInput_init(&in);
    in.state = &sim;
    in.zoo[0] = zoo0;
    in.zoo[1] = zoo1;
    in.leaf[0] = leaf0;

    sim.gWebSpecies = 0;
    sim.gWebShowOneDown = 1;
    sim.gWebAnimalsDown = 1;
    CensusFoodWebOtherRanking other;
    CensusFoodWebOtherRanking_init(&other);
    CHECK(census_live_foodweb_other(&in, &other));
    CHECK(other.produced && other.count == 3 && other.total == 120);
    CHECK(other.index[0] == 0 && other.kind[0] == 1);
    CHECK(other.index[1] == 1 && other.kind[1] == 2);
    CHECK(other.index[2] == 0x20 && other.kind[2] == 3);

    /* Apply into proc state + overlay (census data fill). */
    CensusProcState st;
    CensusProcState_init(&st, &sim);
    CensusOverlayData overlay;
    CensusOverlayData_init(&overlay);
    CensusFoodWebRanking ranking;
    CHECK(census_live_foodweb(&in, 0, true, &ranking, NULL));
    census_foodweb_apply_ranking(&st, &overlay, &ranking, &other);
    CHECK(st.foodweb_other_index[0] == 0 &&
          st.foodweb_other_kind[0] == 1);
    CHECK(st.foodweb_other_index[2] == 0x20 &&
          st.foodweb_other_kind[2] == 3);
    CHECK(overlay.foodweb_other_valid &&
          overlay.foodweb_other.count == 3);

    /* Show-one plant: B untouched. */
    sim.gWebAnimalsDown = 0;
    CensusFoodWebOtherRanking_init(&other);
    other.index[0] = 7;
    CHECK(census_live_foodweb_other(&in, &other));
    CHECK(!other.produced && other.index[0] == 7);
    census_foodweb_apply_ranking(&st, &overlay, NULL, &other);
    CHECK(st.foodweb_other_index[0] == 0); /* unchanged */

    /* Show-all dispatch. */
    sim.gWebShowOneDown = 0;
    sim.gWebDietAllDown = 1;
    CHECK(census_live_foodweb_other(&in, &other));
    CHECK(other.show_all && other.produced && other.count >= 3);
    CHECK(other.a_index[0] == 0 && other.index[0] == 0 &&
          other.kind[0] == 1 && other.value[0] == 70);

    /* Ranked draw into a framebuffer. */
    Fixture f;
    fixture_init(&f);
    WindowDef *win = find_window(&f.windows, 26);
    for (int i = 0; i < 8; ++i) {
        set_obj(win, 0x0f + i, 100, 10 + i * 20, 115, 25 + i * 20);
        set_obj(win, 0x17 + i, 200, 10 + i * 20, 215, 25 + i * 20);
        set_obj(win, 0x20 + i, 300, 10 + i * 20, 315, 25 + i * 20);
    }
    set_obj(win, 0x1f, 160, 10, 175, 25);
    sim.gWebShowOneDown = 1;
    sim.gWebAnimalsDown = 1;
    CensusFoodWebOtherRanking_init(&other);
    CHECK(census_live_foodweb_other(&in, &other));
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 480, 8);
    PanelStats stats;
    PanelStats_init(&stats);
    const int drawn = draw_census_foodweb_overlay_ranked(
        &fb, win, 0, 0, &ranking, &other, (0 + 0x40) * 4, NULL,
        &stats);
    CHECK(drawn == ranking.count + other.count);
    size_t bar_pixels = 0;
    for (size_t i = 0; i < fb.pixels.size; ++i)
        if (fb.pixels.data[i] == 0xb) bar_pixels++;
    CHECK(bar_pixels > 0);
    Framebuffer_free(&fb);
    fixture_free(&f);
}

/* --- Session 13: popups ------------------------------------------ */
static const uint8_t kS13MenuPayload[] = {
    0, 4, 5, 'T', 'i', 't', 'l', 'e', 3, 'O', 'n', 'e', 1, '-',
    3, 'T', 'w', 'o'};
static bool s13_menu_items(void *ctx, int resource,
                           const uint8_t **payload, size_t *size) {
    *(int *)ctx = resource;
    *payload = kS13MenuPayload;
    *size = sizeof kS13MenuPayload;
    return true;
}

static void test_s13_popups(void) {
    CensusPopupState popup;
    census_popup_menu_begin_payload(&popup, 0x2d, kS13MenuPayload,
                                    sizeof kS13MenuPayload, 2);
    CHECK(popup.open && popup.item_count == 4 && popup.checked == 2);
    char buf[32];
    CHECK(census_popup_menu_item(&popup, 1, buf, sizeof buf) == 4 &&
          strcmp(buf, " One") == 0);
    CHECK(census_popup_menu_item_separator(&popup, 2));
    CHECK(!census_popup_menu_item_separator(&popup, 3));
    census_popup_choose(&popup, 3);
    CHECK(popup.finished && !popup.cancelled && popup.sel == 3 &&
          popup.changed);
    /* Unchanged pick. */
    census_popup_menu_begin_payload(&popup, 0x2d, kS13MenuPayload,
                                    sizeof kS13MenuPayload, 3);
    census_popup_choose(&popup, 3);
    CHECK(!popup.changed && popup.sel == 3);
    /* Cancel leaves sel; clamp-then-cancel leaves -1. */
    census_popup_menu_begin_payload(&popup, 0x2d, kS13MenuPayload,
                                    sizeof kS13MenuPayload, 2);
    census_popup_cancel(&popup);
    CHECK(popup.cancelled && popup.sel == 2 && !popup.changed);
    census_popup_menu_begin_payload(&popup, 0x2d, kS13MenuPayload,
                                    sizeof kS13MenuPayload, 9);
    CHECK(popup.sel == -1 && popup.checked == -1); /* CheckMenuItem(0xf8ff) no-op [V] */
    census_popup_cancel(&popup);
    CHECK(popup.sel == -1 && popup.changed);
    /* Load failure: finished at once, sel unchanged. */
    census_popup_menu_begin_payload(&popup, 0x2d, NULL, 0, 2);
    CHECK(popup.finished && popup.cancelled && popup.sel == 2);
    /* Out-of-range choice is cancel. */
    census_popup_menu_begin_payload(&popup, 0x2d, kS13MenuPayload,
                                    sizeof kS13MenuPayload, 1);
    census_popup_choose(&popup, 4);
    CHECK(popup.cancelled && popup.sel == 1);

    /* Deferred gene-row popup through the proc + resume. */
    SimState sim;
    SimState_init(&sim);
    sim.gGeneAnimalDown = 1;
    sim.gCGeneSelAnimal[0] = 2;
    CensusProcState st;
    CensusProcState_init(&st, &sim);
    CensusProcHooks hooks;
    CensusProcHooks_init(&hooks);
    int resource_seen = 0;
    hooks.menu_items.fn = s13_menu_items;
    hooks.menu_items.ctx = &resource_seen;
    CensusProcEvent ev;
    CensusProcEvent_init(&ev);
    ev.object_id = 0x1610;
    CensusProcResult r =
        census_proc_handle(CensusWindow_GenePool, &st, &ev, &hooks);
    CHECK(r.handled && r.popup_opened && !r.redraw);
    CHECK(resource_seen == 0x2d && sim.gCGeneSelAnimal[0] == 2);
    CHECK(st.popup.kind == CensusPopup_Menu &&
          st.popup.item_count == 4 && st.popup.checked == 2);
    census_popup_choose(&st.popup, 3);
    r = census_popup_resume(&st, &hooks);
    CHECK(r.redraw && sim.gCGeneSelAnimal[0] == 3);
    /* Cancel: unchanged, no redraw. */
    r = census_proc_handle(CensusWindow_GenePool, &st, &ev, &hooks);
    CHECK(r.popup_opened);
    census_popup_cancel(&st.popup);
    r = census_popup_resume(&st, &hooks);
    CHECK(!r.redraw && sim.gCGeneSelAnimal[0] == 3);
    /* Unchanged pick: no redraw. */
    r = census_proc_handle(CensusWindow_GenePool, &st, &ev, &hooks);
    census_popup_choose(&st.popup, 3);
    r = census_popup_resume(&st, &hooks);
    CHECK(!r.redraw && sim.gCGeneSelAnimal[0] == 3);

    /* Deferred graph-sel popup; clamp-cancel maps -1 -> 1. */
    sim.gRedGraphSel = 20;
    ev.object_id = 0x140a;
    r = census_proc_handle(CensusWindow_Graph, &st, &ev, &hooks);
    CHECK(r.popup_opened && st.popup.sel == -1);
    CHECK(sim.gRedGraphSel == 20); /* nothing applied yet */
    census_popup_cancel(&st.popup);
    r = census_popup_resume(&st, &hooks);
    CHECK(sim.gRedGraphSel == 1 && r.redraw);

    /* Deferred census menu. */
    ev.object_id = 0x1435;
    r = census_proc_handle(CensusWindow_Graph, &st, &ev, &hooks);
    CHECK(r.popup_opened && st.popup.kind == CensusPopup_CensusMenu);
    CHECK(st.popup.resource == 0x21 &&
          st.popup.current_menu_index == 4);
    census_popup_set_items(&st.popup, 8, NULL, 0);
    census_popup_choose(&st.popup, 2);
    r = census_popup_resume(&st, &hooks);
    CHECK(r.open_menu_index == 2);
    r = census_proc_handle(CensusWindow_Graph, &st, &ev, &hooks);
    census_popup_set_items(&st.popup, 8, NULL, 0);
    census_popup_cancel(&st.popup);
    r = census_popup_resume(&st, &hooks);
    CHECK(r.open_menu_index == 0);

    /* Species popup model. */
    RectI animal_r = RectI_make(0, 15, 71, 158);
    RectI plant_r = RectI_make(82, 15, 153, 158);
    RectI all_a = RectI_make(0, 0, 71, 14);
    RectI all_p = RectI_make(82, 0, 153, 14);
    bool zoo_p[32] = {0}, leaf_p[32] = {0};
    zoo_p[5] = true;
    leaf_p[6] = true;
    census_popup_species_begin(&popup, true, 0, 0, &animal_r, &plant_r,
                               &all_a, &all_p, 640, 480, -1, true,
                               false);
    CHECK(popup.open && popup.all_enable);
    CHECK(census_popup_species_hover(&popup, 18 + 1, 15 + 18 + 1,
                                     zoo_p, leaf_p) == 5);
    census_popup_release_species(&popup, 19, 34, zoo_p, leaf_p);
    CHECK(popup.species == 5 && popup.animal_down && !popup.all_down);
    CHECK(!popup.cancelled && popup.changed);
    /* Absent proto: -1, all/animal still written. */
    census_popup_species_begin(&popup, true, 0, 0, &animal_r, &plant_r,
                               &all_a, &all_p, 640, 480, 5, true,
                               false);
    census_popup_release_species(&popup, 1, 16, zoo_p, leaf_p);
    CHECK(popup.species == -1 && popup.cancelled &&
          !popup.all_down && popup.animal_down);
    /* All-plant: species 1 quirk. */
    census_popup_species_begin(&popup, true, 0, 0, &animal_r, &plant_r,
                               &all_a, &all_p, 640, 480, -1, true,
                               false);
    census_popup_release_species(&popup, 90, 5, zoo_p, leaf_p);
    CHECK(popup.species == 1 && popup.all_down && !popup.animal_down);
    /* Outside: -1, all/animal unchanged. */
    census_popup_species_begin(&popup, true, 0, 0, &animal_r, &plant_r,
                               &all_a, &all_p, 640, 480, 5, false,
                               true);
    census_popup_release_species(&popup, 400, 400, zoo_p, leaf_p);
    CHECK(popup.species == -1 && popup.all_down && !popup.animal_down);
    /* Single-grid hover validity. */
    CHECK(census_species_popup_hover_single(animal_r, 20, 35, true,
                                            zoo_p, leaf_p) == 5);
    CHECK(census_species_popup_hover_single(animal_r, 1, 16, true,
                                            zoo_p, leaf_p) == -1);
    CHECK(census_species_popup_hover_single(animal_r, 200, 34, true,
                                            zoo_p, leaf_p) == -1);

    /* Deferred species popup through the graph proc. */
    CensusProcHooks no_hooks;
    CensusProcHooks_init(&no_hooks);
    st.popup_animal_rect = animal_r;
    st.popup_plant_rect = plant_r;
    st.popup_all_animal_rect = all_a;
    st.popup_all_plant_rect = all_p;
    st.popup_has_species_rects = true;
    st.popup_screen_w = 640;
    st.popup_screen_h = 480;
    st.zoo_present = zoo_p;
    st.leaf_present = leaf_p;
    sim.gGraphMySelectedSpeciesRed = -1;
    ev.object_id = 0x1407;
    ev.x = 10;
    ev.y = 10;
    r = census_proc_handle(CensusWindow_Graph, &st, &ev, &no_hooks);
    CHECK(r.popup_opened && st.popup.kind == CensusPopup_Species);
    CHECK(sim.gGraphMySelectedSpeciesRed == -1);
    census_popup_release_species(&st.popup, 19, 34, zoo_p, leaf_p);
    r = census_popup_resume(&st, &no_hooks);
    CHECK(r.redraw && sim.gGraphMySelectedSpeciesRed == 5);
    CHECK(sim.gGraphAnimalDownRed == 1 && sim.gGraphAllDownRed == 0);
    /* Cancel leaves the slot alone. */
    r = census_proc_handle(CensusWindow_Graph, &st, &ev, &no_hooks);
    CHECK(r.popup_opened);
    census_popup_cancel(&st.popup);
    r = census_popup_resume(&st, &no_hooks);
    CHECK(!r.redraw && sim.gGraphMySelectedSpeciesRed == 5);

    /* Menu + species popup drawing. */
    Fixture f;
    fixture_init(&f);
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 480, 8);
    census_popup_menu_begin_payload(&popup, 0x2d, kS13MenuPayload,
                                    sizeof kS13MenuPayload, 1);
    popup.anchor_x = 50;
    popup.anchor_y = 60;
    PanelStats stats;
    PanelStats_init(&stats);
    CHECK(draw_census_menu_popup(&fb, &f.ctx, &popup, 3, &stats) == 3);
    CHECK(census_popup_menu_hit(&popup, popup.rect.left + 5,
                                popup.rect.top + 3) == 1);
    CHECK(census_popup_menu_hit(&popup, 0, 0) == 0);
    census_popup_species_begin(&popup, true, 200, 100, NULL, NULL,
                               NULL, NULL, 640, 480, -1, true, false);
    CHECK(draw_census_species_popup(&fb, &f.ctx, NULL, 0, 0, &popup,
                                    zoo_p, leaf_p, NULL, NULL, &stats,
                                    NULL) == 64);
    size_t nonbg = 0;
    for (size_t i = 0; i < fb.pixels.size; ++i)
        if (fb.pixels.data[i] != 8) nonbg++;
    CHECK(nonbg > 0);
    Framebuffer_free(&fb);
    fixture_free(&f);
}

/* --- Session 13: background census panels ------------------------ */
static void test_s13_background_draw(void) {
    CensusWindowDrawItem items[3];
    memset(items, 0, sizeof items);
    items[0].kind = CensusWindow_Diversity;
    items[1].kind = CensusWindow_Graph;
    items[1].foreground = true;
    items[2].kind = CensusWindow_History;
    int order[3] = {-1, -1, -1};
    CHECK(census_draw_order(items, 3, order, 3) == 3);
    CHECK(order[0] == 0 && order[1] == 2 && order[2] == 1);

    Fixture f;
    fixture_init(&f);
    CensusOverlayData data;
    CensusOverlayData_init(&data);
    static uint32_t counts[64];
    for (int i = 0; i < 64; ++i) counts[i] = (uint32_t)(i + 1);
    data.diversity_counts = counts;
    data.diversity_count_count = 64;
    data.diversity_animal_mode = true;
    data.graph_slots[0].sel = 3;
    data.graph_slots[0].all_down = true;
    data.graph_slots[0].label_mode = 1;
    for (int i = 0; i < CENSUS_GRAPH_POINTS; ++i)
        data.graph_slots[0].values[i] = (uint32_t)(i * 2);
    CensusWindowDrawItem draw_items[2];
    memset(draw_items, 0, sizeof draw_items);
    draw_items[0].kind = CensusWindow_Graph;
    draw_items[0].window = find_window(&f.windows, 20);
    draw_items[0].origin_x = 50;
    draw_items[0].origin_y = 40;
    draw_items[0].foreground = true;
    draw_items[1].kind = CensusWindow_Diversity;
    draw_items[1].window = find_window(&f.windows, 17);
    draw_items[1].origin_x = 50;
    draw_items[1].origin_y = 40;
    draw_items[1].foreground = false;

    Framebuffer fb1, fb2, fb3;
    Framebuffer_init(&fb1, 640, 480, 8);
    Framebuffer_init(&fb2, 640, 480, 8);
    Framebuffer_init(&fb3, 640, 480, 8);
    DrawStats ds;
    DrawStats_init(&ds);
    PanelStats ps;
    PanelStats_init(&ps);
    /* Foreground listed first, drawn last. */
    CHECK(draw_census_windows(&fb1, &f.ctx, draw_items, 2, &data, &ds,
                              &ps, NULL) == 2);
    /* Manual background-then-foreground sequence. */
    draw_census_overlay_window(&fb2, &f.ctx, draw_items[1].window, 50,
                               40, CensusWindow_Diversity, &data, &ds,
                               &ps, NULL);
    draw_census_overlay_window(&fb2, &f.ctx, draw_items[0].window, 50,
                               40, CensusWindow_Graph, &data, &ds,
                               &ps, NULL);
    CHECK(fb1.pixels.size == fb2.pixels.size &&
          memcmp(fb1.pixels.data, fb2.pixels.data,
                 fb1.pixels.size) == 0);
    /* Reverse order differs somewhere in the overlap. */
    draw_census_overlay_window(&fb3, &f.ctx, draw_items[0].window, 50,
                               40, CensusWindow_Graph, &data, &ds,
                               &ps, NULL);
    draw_census_overlay_window(&fb3, &f.ctx, draw_items[1].window, 50,
                               40, CensusWindow_Diversity, &data, &ds,
                               &ps, NULL);
    CHECK(memcmp(fb1.pixels.data, fb3.pixels.data,
                 fb1.pixels.size) != 0);
    DrawStats_free(&ds);
    Framebuffer_free(&fb1);
    Framebuffer_free(&fb2);
    Framebuffer_free(&fb3);
    fixture_free(&f);
}


/* --- Session 15: attractor single-grid + diet tail --------------- */
static bool s15_override(const DrawContext *ctx, int object_id,
                         bool *found) {
    *found = false;
    for (size_t i = 0; i < ctx->options.selected_overrides.size; ++i)
        if (ctx->options.selected_overrides.data[i].key == object_id) {
            *found = true;
            return ctx->options.selected_overrides.data[i].value;
        }
    return false;
}

static void test_s15_census_quirks(void) {
    /* Diet tail helper 10:0x8fca: independent tests, order
     * all/leaf/meat, multiple flags select multiple buttons. */
    SimState sim;
    SimState_init(&sim);
    int objects[3] = {-1, -1, -1};
    CHECK(census_foodweb_diet_selected_objects(&sim, objects) == 0);
    sim.gWebDietLeafDown = 1;
    CHECK(census_foodweb_diet_selected_objects(&sim, objects) == 1 &&
          objects[0] == 0x1a0b);
    sim.gWebDietAllDown = 1;
    sim.gWebDietMeatDown = 1;
    CHECK(census_foodweb_diet_selected_objects(&sim, objects) == 3 &&
          objects[0] == 0x1a0a && objects[1] == 0x1a0b &&
          objects[2] == 0x1a0c);
    CHECK(census_foodweb_diet_selected_objects(NULL, objects) == 0);
    /* Apply form: overrides mirror the flags, stale cleared. */
    Fixture f;
    fixture_init(&f);
    bool found = false;
    CHECK(census_foodweb_apply_diet_selected(&f.ctx, &sim) == 3);
    CHECK(s15_override(&f.ctx, 0x1a0a, &found) && found);
    sim.gWebDietAllDown = 0;
    sim.gWebDietMeatDown = 0;
    CHECK(census_foodweb_apply_diet_selected(&f.ctx, &sim) == 1);
    CHECK(!s15_override(&f.ctx, 0x1a0a, &found) && found);
    CHECK(s15_override(&f.ctx, 0x1a0b, &found) && found);
    CHECK(!s15_override(&f.ctx, 0x1a0c, &found) && found);
    /* Overlay draw applies diet state only when valid. */
    CensusOverlayData data;
    CensusOverlayData_init(&data);
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 480, 8);
    PanelStats ps;
    PanelStats_init(&ps);
    draw_census_overlay_window(&fb, &f.ctx, find_window(&f.windows, 26),
                               0, 0, CensusWindow_FoodWeb, &data,
                               NULL, &ps, NULL);
    CHECK(s15_override(&f.ctx, 0x1a0b, &found) && found);
    data.foodweb_diet_valid = true;
    data.foodweb_diet_meat_down = true;
    draw_census_overlay_window(&fb, &f.ctx, find_window(&f.windows, 26),
                               0, 0, CensusWindow_FoodWeb, &data,
                               NULL, &ps, NULL);
    CHECK(s15_override(&f.ctx, 0x1a0c, &found) && found);
    CHECK(!s15_override(&f.ctx, 0x1a0b, &found) && found);
    Framebuffer_free(&fb);
    fixture_free(&f);

    /* Single-grid popup model (_SelectPOrASpecies 5:0xccbe). */
    bool zoo_p[32] = {0}, leaf_p[32] = {0};
    zoo_p[5] = zoo_p[6] = true;
    leaf_p[5] = true;
    RectI grid_r = RectI_make(100, 100, 171, 243);
    CensusPopupState popup;
    census_popup_species_begin_single(&popup, true, 100, 100,
                                      &grid_r, 640, 480);
    CHECK(popup.open && popup.single_grid && popup.single_animal &&
          !popup.all_enable && !popup.all_down &&
          popup.species == -1 && popup.hover_species == -1);
    /* Cell 5 = col 1, row 1 (x/y past the +2 inset). */
    CHECK(census_popup_species_hover(&popup, 121, 121, zoo_p,
                                     leaf_p) == 5);
    CHECK(popup.single_outline_species == 5 &&
          popup.single_prev_species == 5);
    /* Geometry-invalid: outline clears, prev kept (quirk). */
    CHECK(census_popup_species_hover(&popup, 300, 121, zoo_p,
                                     leaf_p) == -1);
    CHECK(popup.single_outline_species == -1 &&
          popup.single_prev_species == 5);
    /* Back onto cell 5: species reports, outline NOT redrawn. */
    CHECK(census_popup_species_hover(&popup, 121, 121, zoo_p,
                                     leaf_p) == 5);
    CHECK(popup.single_outline_species == -1);
    /* Absent proto cell 0: prev resets to -1. */
    CHECK(census_popup_species_hover(&popup, 103, 103, zoo_p,
                                     leaf_p) == -1);
    CHECK(popup.single_prev_species == -1);
    /* Cell 6 outlines again; release ignores its coordinates
     * because hover samples were fed (last held sample). */
    CHECK(census_popup_species_hover(&popup, 139, 121, zoo_p,
                                     leaf_p) == 6);
    CHECK(popup.single_outline_species == 6);
    census_popup_release_species(&popup, 0, 0, zoo_p, leaf_p);
    CHECK(popup.species == 6 && !popup.cancelled &&
          popup.animal_down && !popup.all_down);
    /* No hover fed: release point sampled (port adaptation). */
    census_popup_species_begin_single(&popup, true, 100, 100,
                                      &grid_r, 640, 480);
    census_popup_release_species(&popup, 121, 121, zoo_p, leaf_p);
    CHECK(popup.species == 5);
    /* Plant form (dead branch in binary, lifted): leaf
     * presence governs, zoo-only cell 6 rejects. */
    census_popup_species_begin_single(&popup, false, 100, 100,
                                      &grid_r, 640, 480);
    CHECK(census_popup_species_hover(&popup, 121, 121, zoo_p,
                                     leaf_p) == 5);
    CHECK(census_popup_species_hover(&popup, 139, 121, zoo_p,
                                     leaf_p) == -1);
    /* Single-grid draw: 32 cells + 0xd outline at cell 5. */
    Fixture f2;
    fixture_init(&f2);
    Framebuffer fb2;
    Framebuffer_init(&fb2, 640, 480, 8);
    census_popup_species_begin_single(&popup, true, 100, 100,
                                      &grid_r, 640, 480);
    census_popup_species_hover(&popup, 121, 121, zoo_p, leaf_p);
    PanelStats ps2;
    PanelStats_init(&ps2);
    CHECK(draw_census_species_popup(&fb2, &f2.ctx, NULL, 0, 0,
                                    &popup, zoo_p, leaf_p, NULL,
                                    NULL, &ps2, NULL) == 32);
    CHECK(fb2.pixels.data[118 * 640 + 118] == 0xd);
    Framebuffer_free(&fb2);
    fixture_free(&f2);

    /* Attractor proc: Y single-grid, X two-grid. */
    SimState sim2;
    SimState_init(&sim2);
    CensusProcState st;
    CensusProcState_init(&st, &sim2);
    st.popup_animal_rect = RectI_make(0, 15, 71, 158);
    st.popup_plant_rect = RectI_make(82, 15, 153, 158);
    st.popup_all_animal_rect = RectI_make(0, 0, 71, 14);
    st.popup_all_plant_rect = RectI_make(82, 0, 153, 14);
    st.popup_has_species_rects = true;
    st.popup_screen_w = 640;
    st.popup_screen_h = 480;
    st.zoo_present = zoo_p;
    st.leaf_present = leaf_p;
    st.graph_animal_down = 0;
    st.graph_all_down = 1;
    CensusProcHooks no_hooks;
    CensusProcHooks_init(&no_hooks);
    CensusProcEvent ev;
    CensusProcEvent_init(&ev);
    ev.object_id = 0x1711; /* Y */
    ev.x = 10;
    ev.y = 10;
    CensusProcResult r =
        census_proc_handle(CensusWindow_Attractor, &st, &ev, &no_hooks);
    CHECK(r.popup_opened && st.popup.single_grid &&
          st.popup.single_animal && !st.popup.all_enable);
    CHECK(st.attract_y_species == -1); /* nothing applied yet */
    /* Grid rect is popup_animal_rect (0,15): cell 5 at
     * x = 2+18+1, y = 15+2+18+1. */
    CHECK(census_popup_species_hover(&st.popup, 21, 36, zoo_p,
                                     leaf_p) == 5);
    census_popup_release_species(&st.popup, 21, 36, zoo_p, leaf_p);
    r = census_popup_resume(&st, &no_hooks);
    CHECK(r.redraw && st.attract_y_species == 5);
    CHECK(st.graph_selected == 5 && st.graph_animal_down == 0 &&
          st.graph_all_down == 1); /* globals untouched by Y */
    /* Y cancel: graph_selected = -1, attract_y kept, no redraw. */
    r = census_proc_handle(CensusWindow_Attractor, &st, &ev, &no_hooks);
    CHECK(r.popup_opened && st.popup.single_grid);
    census_popup_release_species(&st.popup, 400, 400, zoo_p, leaf_p);
    r = census_popup_resume(&st, &no_hooks);
    CHECK(!r.redraw && st.attract_y_species == 5 &&
          st.graph_selected == -1);
    /* X: two-grid popup, plant cell 6 (leaf_p[6] absent, so
     * use plant cell 5). */
    leaf_p[6] = true;
    ev.object_id = 0x1713;
    r = census_proc_handle(CensusWindow_Attractor, &st, &ev, &no_hooks);
    CHECK(r.popup_opened && !st.popup.single_grid &&
          !st.popup.all_enable);
    census_popup_release_species(&st.popup, 82 + 37, 15 + 19, zoo_p,
                                 leaf_p);
    r = census_popup_resume(&st, &no_hooks);
    CHECK(r.redraw && st.attract_x_species == 6 &&
          st.attract_x_animal); /* ds:0x72e2 = x-is-plant */
    CHECK(st.graph_animal_down == 0 && st.graph_all_down == 0);
    /* Synchronous hook Y: animal/all outputs ignored. */
    HookLog log;
    memset(&log, 0, sizeof log);
    log.species = 7;
    log.species_animal = false;
    log.species_all = true;
    CensusProcHooks hooks;
    CensusProcHooks_init(&hooks);
    hooks.species_popup.fn = hook_species;
    hooks.species_popup.ctx = &log;
    st.graph_animal_down = 0;
    st.graph_all_down = 0;
    ev.object_id = 0x1711;
    r = census_proc_handle(CensusWindow_Attractor, &st, &ev, &hooks);
    CHECK(r.redraw && st.attract_y_species == 7 &&
          st.graph_selected == 7);
    CHECK(st.graph_animal_down == 0 && st.graph_all_down == 0);
}

/* --- Disc checksum identity -------------------------------------- */
static void test_disc(const char *dir) {
    char path[1024];
    snprintf(path, sizeof path, "%s/GAMES/BREMSBIZ.LIF", dir);
    FILE *probe = fopen(path, "rb");
    if (!probe)
        snprintf(path, sizeof path, "%s/SIMLIFE/GAMES/BREMSBIZ.LIF",
                 dir);
    else
        fclose(probe);
    World w;
    World_init(&w);
    SlString error;
    sl_string_init(&error);
    if (!load_world(path, &w, &error, NULL)) {
        CHECK(0);
        printf("load BREMSBIZ failed: %s\n", sl_string_cstr(&error));
        sl_string_free(&error);
        World_free(&w);
        return;
    }
    World_run_ticks(&w, 64);
    CHECK(World_checksum(&w) == 0x81bc66b03e2a054dull /* sweep 2: loaded next-ID = count */);
    printf("BREMSBIZ 64t checksum %016llx\n",
           (unsigned long long)World_checksum(&w));
    sl_string_free(&error);
    World_free(&w);
}

int main(int argc, char **argv) {
    test_graph_sel_all();
    test_genepool_gene();
    test_foodweb_bars();
    test_mainloop_census_clicks();
    test_draw_and_layout();
    test_s13_foodweb_b_ranking();
    test_s13_live_foodweb_fill();
    test_s13_popups();
    test_s13_background_draw();
    test_s15_census_quirks();
    if (argc > 1) test_disc(argv[1]);
    printf("session12_census_test: %d checks, %d failures\n", checks,
           failures);
    return failures ? 1 : 0;
}
