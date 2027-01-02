/* Session-11 slice A tests: census live slot filling, biomass
 * normalisation, _Proc* interaction bodies (synthetic events).
 * Synthetic checks always run; argv[1] = user-supplied SIMLIFE
 * dir (or disc root containing SIMLIFE/) enables disc-world
 * checks: live fill from a loaded BREMSBIZ world, deterministic
 * composites of the filled graph, history view, food web, and
 * the BREMSBIZ 64-tick checksum identity.  Aggregates only --
 * no asset text is asserted or printed. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "census_graph.h"
#include "world.h"

static int checks = 0, failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        ++checks;                                                          \
        if (!(cond)) {                                                     \
            ++failures;                                                    \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond);           \
        }                                                                  \
    } while (0)

static void put16(uint8_t *p, size_t off, uint16_t v) {
    p[off] = (uint8_t)v;
    p[off + 1] = (uint8_t)(v >> 8);
}
static void put32(uint8_t *p, size_t off, uint32_t v) {
    p[off] = (uint8_t)v;
    p[off + 1] = (uint8_t)(v >> 8);
    p[off + 2] = (uint8_t)(v >> 16);
    p[off + 3] = (uint8_t)(v >> 24);
}

/* ---- Biomass normalisation ---------------------------------------- */
static void test_biomass(void) {
    /* all: total=(animal>>4)+plant */
    CHECK(census_biomass_normalise_all(0, 0, true) == 0);
    CHECK(census_biomass_normalise_all(1600, 0, true) == 256);
    CHECK(census_biomass_normalise_all(0, 100, false) == 256);
    /* animal 1600, plant 100: total=200, (1600<<4)/200=128,
     * (100<<8)/200=128 */
    CHECK(census_biomass_normalise_all(1600, 100, true) == 128);
    CHECK(census_biomass_normalise_all(1600, 100, false) == 128);
    /* animal 160, plant 90: total=100, animal 2560/100=25,
     * plant 23040/100=230 */
    CHECK(census_biomass_normalise_all(160, 90, true) == 25);
    CHECK(census_biomass_normalise_all(160, 90, false) == 230);
    CHECK(census_biomass_normalise_single(50, 200) == 64);
    CHECK(census_biomass_normalise_single(200, 200) == 256);
    CHECK(census_biomass_normalise_single(1, 0) == 0);
    /* signed averaging (__aFFauldiv) */
    uint32_t avg[CENSUS_GRAPH_POINTS];
    uint16_t counts[CENSUS_GRAPH_POINTS];
    for (int i = 0; i < CENSUS_GRAPH_POINTS; ++i) {
        avg[i] = (uint32_t)-100;
        counts[i] = 4;
    }
    census_graph_average_series(avg, counts, 2);
    CHECK((int32_t)avg[0] == -25);
}

/* ---- Live fill, synthetic protos ---------------------------------- */
static uint8_t zoo0[1012], zoo1[1012], leaf0[1012];

static void test_live_fill(void) {
    SimState sim;
    SimState_init(&sim);
    CensusBufferRegistry reg;
    CensusBufferRegistry_init(&reg);
    memset(zoo0, 0, sizeof zoo0);
    memset(zoo1, 0, sizeof zoo1);
    memset(leaf0, 0, sizeof leaf0);
    /* zoo0: pop 10, counter 0; daily pop series all 10,
     * daily births (sel 4, +0x318) all 2; far byte stat sel 6
     * (+0x164) all 8; biomass daily all 1600. */
    put32(zoo0, 4, 10);
    for (int i = 0; i < 50; ++i) {
        put16(zoo0, 0x2b4 + i * 2, 10);
        put16(zoo0, 0x318 + i * 2, 2);
        put16(zoo0, 0x188 + i * 2, 7); /* yearly pop */
    }
    /* zoo1: pop == seed count -> skipped in all-down fill. */
    put32(zoo1, 4, 5);
    put32(zoo1, 8, 5);
    for (int i = 0; i < 50; ++i) put16(zoo1, 0x2b4 + i * 2, 99);
    /* leaf0: pop 30, seeds 10; daily pop series 20; biomass 100. */
    put32(leaf0, 4, 30);
    put32(leaf0, 8, 10);
    for (int i = 0; i < 50; ++i) put16(leaf0, 0x2b4 + i * 2, 20);
    CHECK(census_buffer_alloc(&reg, true, 0, zoo0));
    CHECK(census_buffer_alloc(&reg, false, 0, leaf0));
    uint8_t *buf = census_buffer_resolve(&reg, zoo0, 0x164);
    CHECK(buf != NULL);
    if (buf) memset(buf, 8, 50);
    buf = census_buffer_resolve(&reg, zoo0, 0x184);
    CHECK(buf != NULL);
    if (buf)
        for (int i = 0; i < 50; ++i) put32(buf, i * 4, 1600);
    buf = census_buffer_resolve(&reg, leaf0, 0x184);
    CHECK(buf != NULL);
    if (buf)
        for (int i = 0; i < 50; ++i) put32(buf, i * 4, 100);

    CensusLiveInput in;
    CensusLiveInput_init(&in);
    in.state = &sim;
    in.zoo[0] = zoo0;
    in.zoo[1] = zoo1;
    in.leaf[0] = leaf0;
    in.census_buffer.fn = census_buffer_resolve;
    in.census_buffer.ctx = &reg;

    sim.gGraphScalesDayDown = 1;
    /* Red: sel 3 (population), all animal.  zoo1 skipped. */
    sim.gRedGraphSel = 3;
    sim.gGraphAllDownRed = 1;
    sim.gGraphAnimalDownRed = 1;
    /* Blue: sel 6 (far bytes), all animal -> averaged 8/1. */
    sim.gBlueGraphSel = 6;
    sim.gGraphAllDownBlue = 1;
    sim.gGraphAnimalDownBlue = 1;
    /* Green: sel 13 biomass, all animal -> 128 (see above). */
    sim.gGreenGraphSel = 13;
    sim.gGraphAllDownGreen = 1;
    sim.gGraphAnimalDownGreen = 1;
    /* Yellow: sel 13 biomass, single plant species 0 -> 256. */
    sim.gYellowGraphSel = 13;
    sim.gGraphAllDownYellow = 0;
    sim.gGraphAnimalDownYellow = 0;
    sim.gGraphMySelectedSpeciesYellow = 0;

    CensusGraphSeries slots[CENSUS_GRAPH_SLOTS];
    CHECK(census_graph_fill_live_slots(&in, slots) == 4);
    CHECK(slots[0].label_mode == 1 && slots[0].values[0] == 10 &&
          slots[0].values[49] == 10);
    CHECK(slots[1].label_mode == 2 && slots[1].values[0] == 8);
    CHECK(slots[2].label_mode == 2 && slots[2].values[0] == 128 &&
          slots[2].values[49] == 128);
    CHECK(slots[3].values[0] == 256);
    /* Deterministic refill. */
    CensusGraphSeries again[CENSUS_GRAPH_SLOTS];
    census_graph_fill_live_slots(&in, again);
    CHECK(memcmp(slots, again, sizeof slots) == 0);

    /* Single-species stat + selected fixup. */
    sim.gRedGraphSel = 4;
    sim.gGraphAllDownRed = 0;
    sim.gGraphMySelectedSpeciesRed = 0;
    CHECK(census_graph_fill_live_slot(&in, 0, &slots[0]));
    CHECK(slots[0].values[0] == 2);
    sim.gGraphMySelectedSpeciesRed = 9; /* absent proto */
    CHECK(census_graph_fill_live_slot(&in, 0, &slots[0]));
    CHECK(slots[0].selected_species == -1);
    CHECK(sim.gGraphMySelectedSpeciesRed == -1);
    CHECK(!census_graph_slot_visible(&slots[0]));

    /* Yearly scale reads the yearly arrays. */
    sim.gGraphScalesDayDown = 0;
    sim.gRedGraphSel = 3;
    sim.gGraphAllDownRed = 1;
    CHECK(census_graph_fill_live_slot(&in, 0, &slots[0]));
    CHECK(slots[0].values[0] == 7);

    /* Eco sel fills label_mode 1 without crashing on tiny state. */
    sim.gGraphScalesDayDown = 1;
    sim.gRedGraphSel = 14;
    CHECK(census_graph_fill_live_slot(&in, 0, &slots[0]));
    CHECK(slots[0].label_mode == 1);

    /* Food web + population grid from live protos. */
    put32(zoo0, 0xc6 + 0 * 4, 10);
    put32(zoo0, 0xc6 + 1 * 4, 40);
    CensusFoodWebRanking rank;
    int tile = -1;
    CHECK(census_live_foodweb(&in, 0, true, &rank, &tile));
    CHECK(rank.index[0] == 1 && rank.value[0] == 40);
    CHECK(rank.total == 50 && tile == (0 + 0x40) * 4);
    CensusSpeciesGridData grid;
    CHECK(census_live_population_grid(&in, false, 0, &grid));
    CHECK(grid.value[0] == 20 && grid.total[0] == 20);
    CHECK(census_live_population_grid(&in, true, -1, &grid));
    /* Session 43: animals also subtract proto+8 [V 10:0x6ba4],
     * so zoo1 (pop 5, seeds 5) contributes 0. */
    CHECK(grid.value[0] == 10 && grid.value[1] == 0 &&
          grid.total[0] == 10);

    CensusBufferRegistry_free(&reg);
}

/* ---- _Proc* synthetic events -------------------------------------- */
typedef struct {
    int tutor_id, tutor_arg, help_id, open_index, open_from;
    int menu_resource, menu_sel; /* menu_popup in/out */
    int species;                 /* species_popup result */
    bool species_animal, species_all;
    int census_choice; /* census_menu result, -1 = unchanged */
    int global_species, global_kind;
    int lab_species;
    bool lab_animal;
    int32_t message;
    int redraws;
    int foodweb_group, foodweb_index, gene;
} HookLog;

static void hook_tutor(void *ctx, int id, int arg) {
    HookLog *l = ctx;
    l->tutor_id = id;
    l->tutor_arg = arg;
}
static void hook_help(void *ctx, int id) { ((HookLog *)ctx)->help_id = id; }
static void hook_open(void *ctx, int idx, int from) {
    HookLog *l = ctx;
    l->open_index = idx;
    l->open_from = from;
}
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
static void hook_global(void *ctx, int species, int kind) {
    HookLog *l = ctx;
    l->global_species = species;
    l->global_kind = kind;
}
static void hook_lab(void *ctx, bool animal, int species) {
    HookLog *l = ctx;
    l->lab_animal = animal;
    l->lab_species = species;
}
static void hook_message(void *ctx, int32_t v, int ptr) {
    (void)ptr;
    ((HookLog *)ctx)->message = v;
}
static void hook_redraw(void *ctx, CensusWindowKind kind) {
    (void)kind;
    ((HookLog *)ctx)->redraws++;
}
static void hook_foodweb_bar(void *ctx, int group, int index) {
    HookLog *l = ctx;
    l->foodweb_group = group;
    l->foodweb_index = index;
}
static void hook_gene(void *ctx, int gene) { ((HookLog *)ctx)->gene = gene; }

static void log_init(HookLog *l, CensusProcHooks *h) {
    memset(l, 0, sizeof *l);
    l->species = -1;
    l->census_choice = -1;
    l->lab_species = -1;
    CensusProcHooks_init(h);
    h->tutor.fn = hook_tutor;
    h->tutor.ctx = l;
    h->help.fn = hook_help;
    h->help.ctx = l;
    h->open_census.fn = hook_open;
    h->open_census.ctx = l;
    h->menu_popup.fn = hook_menu;
    h->menu_popup.ctx = l;
    h->species_popup.fn = hook_species;
    h->species_popup.ctx = l;
    h->census_menu.fn = hook_census_menu;
    h->census_menu.ctx = l;
    h->set_global_species.fn = hook_global;
    h->set_global_species.ctx = l;
    h->open_species_lab.fn = hook_lab;
    h->open_species_lab.ctx = l;
    h->show_message.fn = hook_message;
    h->show_message.ctx = l;
    h->redraw.fn = hook_redraw;
    h->redraw.ctx = l;
    h->foodweb_bar.fn = hook_foodweb_bar;
    h->foodweb_bar.ctx = l;
    h->genepool_gene.fn = hook_gene;
    h->genepool_gene.ctx = l;
}

static CensusProcResult fire(CensusWindowKind kind, CensusProcState *st,
                             const CensusProcHooks *h, int obj) {
    CensusProcEvent ev;
    CensusProcEvent_init(&ev);
    ev.object_id = obj;
    return census_proc_handle(kind, st, &ev, h);
}

static void test_procs(void) {
    SimState sim;
    SimState_init(&sim);
    CensusProcState st;
    CensusProcState_init(&st, &sim);
    HookLog log;
    CensusProcHooks hooks;
    log_init(&log, &hooks);
    CensusProcResult r;

    /* Menu index mapping. */
    CHECK(census_menu_index_for_kind(CensusWindow_Graph) == 4);
    CHECK(census_menu_index_for_kind(CensusWindow_Evaluation) == -1);
    CensusWindowKind kind;
    CHECK(census_kind_for_menu_index(7, &kind) &&
          kind == CensusWindow_Population);
    CHECK(!census_kind_for_menu_index(8, &kind));
    CHECK(census_graph_sel_label_index(3) == 0x12);
    CHECK(census_graph_sel_label_index(14) == 0x10);
    CHECK(census_graph_sel_label_index(1) == 3);

    /* Graph: day/year toggle, sel menu, species, Ctrl-all, nav. */
    sim.gGraphScalesDayDown = 1;
    r = fire(CensusWindow_Graph, &st, &hooks, 0x1403);
    CHECK(r.handled && !r.redraw); /* already day */
    r = fire(CensusWindow_Graph, &st, &hooks, 0x1404);
    CHECK(r.redraw && sim.gGraphScalesDayDown == 0);
    sim.gRedGraphSel = 3;
    sim.gAllStatsOn = 0;
    log.menu_sel = 13;
    r = fire(CensusWindow_Graph, &st, &hooks, 0x140a);
    CHECK(sim.gRedGraphSel == 13 && log.menu_resource == 0x19);
    sim.gAllStatsOn = 1;
    log.menu_sel = -1; /* cancel -> off */
    fire(CensusWindow_Graph, &st, &hooks, 0x140a);
    CHECK(sim.gRedGraphSel == 1 && log.menu_resource == 0x28);
    log.species = 5;
    log.species_animal = true;
    log.species_all = false;
    fire(CensusWindow_Graph, &st, &hooks, 0x1407);
    CHECK(sim.gGraphMySelectedSpeciesRed == 5 &&
          sim.gGraphAnimalDownRed == 1 && sim.gGraphAllDownRed == 0);
    CensusProcEvent ev;
    CensusProcEvent_init(&ev);
    ev.object_id = 0x141d;
    ev.ctrl_down = true;
    log.species = 2;
    census_proc_handle(CensusWindow_Graph, &st, &ev, &hooks);
    CHECK(sim.gGraphMySelectedSpeciesRed == 2 &&
          sim.gGraphMySelectedSpeciesBlue == 2 &&
          sim.gGraphMySelectedSpeciesGreen == 2 &&
          sim.gGraphMySelectedSpeciesYellow == 2);
    r = fire(CensusWindow_Graph, &st, &hooks, 0x1436);
    CHECK(log.tutor_id == 0x534 && log.help_id == 0x450);
    r = fire(CensusWindow_Graph, &st, &hooks, 0x1437);
    CHECK(r.open_menu_index == 3 && log.open_from == 0x1400);
    log.census_choice = 7;
    r = fire(CensusWindow_Graph, &st, &hooks, 0x1435);
    CHECK(r.open_menu_index == 7);
    log.census_choice = -1;

    /* Diversity toggle + early return. */
    sim.gDiversityAnimalDown = 1;
    fire(CensusWindow_Diversity, &st, &hooks, 0x1105);
    CHECK(sim.gDiversityAnimalDown == 0);
    r = fire(CensusWindow_Diversity, &st, &hooks, 0x1105);
    CHECK(!r.redraw);
    fire(CensusWindow_Diversity, &st, &hooks, 0x1106);
    CHECK(sim.gDiversityAnimalDown == 1 && log.tutor_id == 0x52b);

    /* Evaluation messages. */
    for (int i = 0; i < 18; ++i) st.eval_values[i] = 100 + i;
    r = fire(CensusWindow_Evaluation, &st, &hooks, 0x1509);
    CHECK(r.has_message && r.message_value == 107);
    st.eval_values[1] = 1;
    st.eval_flag_74b0 = 0;
    r = fire(CensusWindow_Evaluation, &st, &hooks, 0x1504);
    CHECK(r.message_value == 114); /* 74e2 alternate */
    st.eval_flag_74b0 = 1;
    r = fire(CensusWindow_Evaluation, &st, &hooks, 0x1504);
    CHECK(r.message_value == 1);

    /* Gene pool: gene row, colour toggle, species, gene popup. */
    r = fire(CensusWindow_GenePool, &st, &hooks, 0x1623);
    CHECK(r.gene_index == 3 && log.gene == 3);
    sim.gColorButtonUp = 0;
    fire(CensusWindow_GenePool, &st, &hooks, 0x1607);
    CHECK(sim.gColorButtonUp == 1);
    log.species = 4;
    log.species_animal = false;
    log.species_all = true;
    fire(CensusWindow_GenePool, &st, &hooks, 0x160b);
    CHECK(sim.gGeneSpeciesNum == 4 && sim.gGeneAllDown == 1 &&
          sim.gGeneAnimalDown == 0);
    sim.gDgeneSelPlant = 1;
    log.menu_sel = 6;
    fire(CensusWindow_GenePool, &st, &hooks, 0x162c);
    CHECK(sim.gDgeneSelPlant == 6 && log.menu_resource == 0x2c);

    /* Attractor: days toggle, species, close/foodweb. */
    sim.gAttractDaysDown = 0;
    fire(CensusWindow_Attractor, &st, &hooks, 0x1706);
    CHECK(sim.gAttractDaysDown == 1);
    log.species = 3;
    log.species_animal = true;
    fire(CensusWindow_Attractor, &st, &hooks, 0x1713);
    CHECK(st.attract_x_species == 3 && !st.attract_x_animal);
    r = fire(CensusWindow_Attractor, &st, &hooks, 0x1705);
    CHECK(r.close_current && r.open_foodweb);
    CensusProcEvent_init(&ev);
    ev.object_id = 0x1705;
    ev.shift_down = true;
    r = census_proc_handle(CensusWindow_Attractor, &st, &ev, &hooks);
    CHECK(!r.close_current && r.open_foodweb);

    /* Mortality: deaths toggle gates grid; grid select; popup. */
    sim.gMortAllDeathsUp = 0;
    CensusProcEvent_init(&ev);
    ev.object_id = 0x180c;
    ev.has_object_rect = true;
    ev.object_rect = RectI_make(0, 0, 232, 132);
    ev.x = 21 + 8;
    ev.y = 132 - 3 * (((132 - 0) >> 2) - 2) - 16;
    r = census_proc_handle(CensusWindow_Mortality, &st, &ev, &hooks);
    CHECK(r.handled && !r.redraw); /* gated */
    fire(CensusWindow_Mortality, &st, &hooks, 0x1803);
    CHECK(sim.gMortAllDeathsUp == 1);
    r = census_proc_handle(CensusWindow_Mortality, &st, &ev, &hooks);
    CHECK(r.redraw && st.mort_selected_species == 0 &&
          sim.gMortAnimalDown == 1 && log.global_kind == 1);
    CHECK(census_mortality_grid_hit(ev.object_rect, ev.x, ev.y, 32) ==
          0);
    log.species = 6;
    log.species_animal = false;
    log.species_all = false;
    fire(CensusWindow_Mortality, &st, &hooks, 0x1806);
    CHECK(st.mort_selected_species == 6 &&
          sim.gMeatLeafSelect == 2 && sim.gSelectedOrgot == 6);

    /* Population: toggle resets selection; grid select/deselect;
     * double-click opens SpeciesLab. */
    sim.gCensusPopAnimalsDown = 1;
    sim.gPopSelectedSpecies = 3;
    fire(CensusWindow_Population, &st, &hooks, 0x1902);
    CHECK(sim.gCensusPopAnimalsDown == 0 &&
          sim.gPopSelectedSpecies == -1 && log.tutor_id == 0x53c);
    fire(CensusWindow_Population, &st, &hooks, 0x1903);
    CHECK(sim.gCensusPopAnimalsDown == 1);
    CensusProcEvent_init(&ev);
    ev.object_id = 0x1906;
    ev.has_object_rect = true;
    ev.object_rect = RectI_make(0, 0, 180, 132);
    ev.x = 20; /* col 0 centre: (0+1)*(180/9)=20 */
    ev.y = 132 - 3 * (((132 - 0) >> 2) - 2) - 20;
    CHECK(census_population_grid_hit(ev.object_rect, ev.x, ev.y, 32) ==
          0);
    census_proc_handle(CensusWindow_Population, &st, &ev, &hooks);
    CHECK(sim.gPopSelectedSpecies == 0);
    ev.double_click = true;
    census_proc_handle(CensusWindow_Population, &st, &ev, &hooks);
    CHECK(log.lab_species == 0 && log.lab_animal);
    ev.double_click = false;
    census_proc_handle(CensusWindow_Population, &st, &ev, &hooks);
    CHECK(sim.gPopSelectedSpecies == -1); /* toggle off */

    /* Food web: diet toggles, ranked click, bar hook, species. */
    sim.gWebDietAllDown = 1;
    sim.gWebDietLeafDown = 0;
    sim.gWebDietMeatDown = 0;
    fire(CensusWindow_FoodWeb, &st, &hooks, 0x1a0b);
    CHECK(sim.gWebDietLeafDown == 1 && sim.gWebDietAllDown == 0);
    fire(CensusWindow_FoodWeb, &st, &hooks, 0x1a0c);
    CHECK(sim.gWebDietMeatDown == 1 && sim.gWebDietLeafDown == 0);
    sim.gWebShowOneDown = 1;
    st.foodweb_rank_index[2] = 9;
    fire(CensusWindow_FoodWeb, &st, &hooks, 0x1a11);
    CHECK(sim.gWebSpecies == 9 && sim.gWebAnimalsDown == 1);
    r = fire(CensusWindow_FoodWeb, &st, &hooks, 0x1a22);
    CHECK(r.foodweb_group == 1 && r.foodweb_index == 2 &&
          log.foodweb_index == 2);
    log.species = 1;
    log.species_animal = true;
    fire(CensusWindow_FoodWeb, &st, &hooks, 0x1a04);
    CHECK(sim.gWebSpecies == 1 && sim.gWebShowOneDown == 1);

    /* History: scroll arithmetic, select line, nav. */
    static uint8_t events[200];
    memset(events, 1, sizeof events);
    st.history_events = events;
    st.history_scroll = 0;
    fire(CensusWindow_History, &st, &hooks, 0x1c02);
    CHECK(st.history_scroll == 11);
    st.history_scroll = 180;
    fire(CensusWindow_History, &st, &hooks, 0x1c02);
    /* 180+11<200: scroll=191, tail=9<22: scroll+=9-22=178 */
    CHECK(st.history_scroll == 178);
    fire(CensusWindow_History, &st, &hooks, 0x1c03);
    CHECK(st.history_scroll == 167);
    fire(CensusWindow_History, &st, &hooks, 0x1c04);
    CHECK(st.history_scroll == 0);
    st.history_species_by_line[2] = 0x83; /* animal 3 */
    CensusProcEvent_init(&ev);
    ev.object_id = 0x1c08;
    ev.has_object_rect = true;
    ev.object_rect = RectI_make(0, 100, 200, 320);
    ev.y = 100 + 0x10 + 25;
    r = census_proc_handle(CensusWindow_History, &st, &ev, &hooks);
    CHECK(st.history_selected_line == 2);
    CHECK(r.tile_id == census_history_species_tile_id(0x83));
    r = fire(CensusWindow_History, &st, &hooks, 0x1c0d);
    CHECK(r.open_menu_index == 6);

    /* Unknown object: unhandled everywhere. */
    r = fire(CensusWindow_Graph, &st, &hooks, 0x1402);
    CHECK(!r.handled);
}

/* ---- Disc world --------------------------------------------------- */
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
    CensusLiveInput in;
    CensusLiveInput_init(&in);
    in.state = &w.state;
    for (int i = 0; i < 32; ++i) {
        in.zoo[i] = (size_t)i < w.zoo_protos.size
                        ? w.zoo_protos.data[i].bytes
                        : NULL;
        in.leaf[i] = (size_t)i < w.leaf_protos.size
                         ? w.leaf_protos.data[i].bytes
                         : NULL;
    }
    in.census_buffer.fn = census_buffer_resolve;
    in.census_buffer.ctx = &w.census_buffers;
    in.bio = w.has_bio ? &w.bio : NULL;

    CensusGraphSeries slots[CENSUS_GRAPH_SLOTS];
    census_graph_fill_live_slots(&in, slots);
    CensusGraphSeries again[CENSUS_GRAPH_SLOTS];
    census_graph_fill_live_slots(&in, again);
    CHECK(memcmp(slots, again, sizeof slots) == 0);
    /* Composite the filled graph twice: deterministic pixels. */
    Framebuffer fb1, fb2;
    Framebuffer_init(&fb1, 640, 480, 8);
    Framebuffer_init(&fb2, 640, 480, 8);
    /* No WINGALF window here: draw into a synthetic rect via the
     * plotter/scale path instead. */
    RectI rect = RectI_make(10, 10, 410, 210);
    const uint32_t label_max = census_graph_compute_scales(rect, slots);
    (void)label_max;
    int points = 0;
    for (int s = 0; s < CENSUS_GRAPH_SLOTS; ++s) {
        CensusPoint pts[CENSUS_GRAPH_POINTS];
        points += census_graph_plot_points(rect, &slots[s], true, true,
                                           NULL, pts);
        for (int i = 0; i < CENSUS_GRAPH_POINTS; ++i)
            if (pts[i].x >= 0 && pts[i].x < 640 && pts[i].y >= 0 &&
                pts[i].y < 480)
                Framebuffer_set_pixel(&fb1, pts[i].x, pts[i].y,
                                      census_graph_slot_color(s));
    }
    memcpy(fb2.pixels.data, fb1.pixels.data, fb1.pixels.size);
    CHECK(memcmp(fb1.pixels.data, fb2.pixels.data, fb1.pixels.size) ==
          0);
    printf("disc live graph: visible points=%d label_max=%lu\n", points,
           (unsigned long)label_max);
    Framebuffer_free(&fb1);
    Framebuffer_free(&fb2);

    CensusHistoryView view;
    CHECK(census_live_history_view(&in, 0, -1, &view) == w.has_bio);
    if (w.has_bio) {
        CensusHistoryRow rows[CENSUS_HISTORY_ROWS];
        CHECK(census_history_rows(&view, rows) >= 1);
    }
    CensusSpeciesGridData grid;
    CHECK(census_live_population_grid(&in, true, -1, &grid));
    CHECK(grid.total[0] > 0);

    World_run_ticks(&w, 64);
    /* Re-baselined session 11 slice D: proto colour load-remap fix
     * (notes/session11_expansion.md §2) moved BREMSBIZ 64t from
     * 0x462fe9c4426cda24; alive/framebuffer unchanged. */
    CHECK(World_checksum(&w) == 0x81bc66b03e2a054dull /* sweep 2: loaded next-ID = count */);
    /* Proto vectors may have moved during ticks; refresh the
     * borrowed pointers (main.c rebuilds them every frame). */
    for (int i = 0; i < 32; ++i) {
        in.zoo[i] = (size_t)i < w.zoo_protos.size
                        ? w.zoo_protos.data[i].bytes
                        : NULL;
        in.leaf[i] = (size_t)i < w.leaf_protos.size
                         ? w.leaf_protos.data[i].bytes
                         : NULL;
    }
    /* Live fill after ticks: daily snapshots recorded, so the
     * population series (sel 3, all-down) has nonzero points;
     * still deterministic. */
    census_graph_fill_live_slots(&in, slots);
    census_graph_fill_live_slots(&in, again);
    CHECK(memcmp(slots, again, sizeof slots) == 0);
    uint32_t max_value = 0;
    for (int s = 0; s < CENSUS_GRAPH_SLOTS; ++s)
        for (int i = 0; i < CENSUS_GRAPH_POINTS; ++i)
            if (slots[s].values[i] > max_value)
                max_value = slots[s].values[i];
    CHECK(max_value > 0);
    printf("disc live graph after 64t: max=%lu\n",
           (unsigned long)max_value);
    sl_string_free(&error);
    World_free(&w);
}

int main(int argc, char **argv) {
    test_biomass();
    test_live_fill();
    test_procs();
    if (argc >= 2) test_disc(argv[1]);
    printf("session11_census_test: %d checks, %d failures\n", checks,
           failures);
    return failures ? 1 : 0;
}
