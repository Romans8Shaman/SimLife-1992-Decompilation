/* Session 27 bug-hunt regressions (clusters A-G). */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "input_handlers.h"
#include "main_loop.h"
#include "shim/win16_shim.h"
#include "sound.h"
#include "ui_panels.h"
#include "world.h"

static int checks = 0, failures = 0;
#define CHECK(cond, ...) do { ++checks; if (!(cond)) { ++failures; \
    printf("FAIL %s:%d ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct {
    SimState sim;
    MemorySink sink;
    MainLoop loop;
    int saves, quits, save_result;
    uint8_t protos[2][1012];
    uint8_t inners[2][58];
    TileSet tiles;
} Fx;
static bool fx_save(void *ctx, bool save_as) {
    Fx *f = ctx; (void)save_as; ++f->saves;
    return f->save_result != 0;
}
static void fx_quit(void *ctx) { ++((Fx *)ctx)->quits; }
static bool fx_resolve(void *ctx, bool plant, int idx,
                       uint8_t **proto, uint8_t **inner) {
    Fx *f = ctx; (void)plant;
    if (idx < 0 || idx > 1) return false;
    *proto = f->protos[idx];
    *inner = f->inners[idx];
    return true;
}
static void fx_init(Fx *f) {
    memset(f, 0, sizeof *f);
    SimState_init(&f->sim);
    MemorySink_init(&f->sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    hooks.save_game.fn = fx_save; hooks.save_game.ctx = f;
    hooks.quit.fn = fx_quit; hooks.quit.ctx = f;
    MainLoop_init(&f->loop, &f->sim, MemorySink_as_sink(&f->sink),
                  &hooks);
    TileSet_init(&f->tiles);
    tile_set_clear(&f->tiles);
    MainLoopSpeciesLabHooks lh;
    MainLoopSpeciesLabHooks_init(&lh);
    lh.tiles = &f->tiles;
    lh.resolve_species = fx_resolve;
    lh.ctx = f;
    MainLoop_set_species_lab_hooks(&f->loop, &lh);
    f->save_result = 1;
}
static void fx_free(Fx *f) {
    MainLoop_free(&f->loop);
    TileSet_free(&f->tiles);
    MemorySink_free(&f->sink);
}
static bool panel_click(Fx *f, int object_id) {
    UiEvent ev;
    UiEvent_init(&ev);
    ev.kind = MainPanel_window_kind(MainLoop_active_panel(&f->loop));
    ev.object_id = object_id;
    ev.event_word = kEventLeftDown;
    return MainLoop_on_panel_event(&f->loop, &ev);
}
static bool ribbon(Fx *f, int object_id) {
    InputHooks hooks;
    MainLoop_make_input_hooks(&f->loop, &hooks);
    UiEvent ev;
    UiEvent_init(&ev);
    ev.kind = object_id >= 0x400 ? UiWindowKind_EditRibbon
                                 : UiWindowKind_MapRibbon;
    ev.object_id = object_id;
    ev.event_word = kEventLeftDown;
    ev.x = 167 + 17 * 2 + 2; /* strip slot 2 */
    ev.y = 10;
    hooks.ui_event.fn(hooks.ui_event.ctx, &ev);
    return true;
}

static void test_save_prompt(void) {
    Fx f; fx_init(&f);
    f.save_result = 0; /* save fails */
    MainLoop_show_save_prompt(&f.loop,
                              MainModalPending_SavePromptQuit);
    CHECK(MainLoop_dismiss_modal(&f.loop, 6) == 0,
          "Yes with failed save does not quit");
    CHECK(f.quits == 0, "quit hook not fired on failed save");
    f.save_result = 1;
    MainLoop_show_save_prompt(&f.loop,
                              MainModalPending_SavePromptQuit);
    CHECK(MainLoop_dismiss_modal(&f.loop, 6) == 1,
          "Yes with successful save proceeds");
    CHECK(f.quits == 1, "quit fired after successful save");
    fx_free(&f);
}

static void test_physics_climate(void) {
    Fx f; fx_init(&f);
    f.sim.gSwimCostExp = 2;
    f.sim.gPreGestationCostExp = 5;
    MainLoop_open_panel(&f.loop, MainPanel_Physics);
    CHECK(f.sim.gPhysicsDialogOpen == 1, "physics flag set");
    panel_click(&f, 0x1002); /* label: help, no step */
    CHECK(f.sim.gSwimCostExp == 2, "label click does not step");
    panel_click(&f, 0x1005); /* swim arrow */
    CHECK(f.sim.gSwimCostExp == 3, "arrow steps swim only");
    for (int i = 0; i < 10; ++i) panel_click(&f, 0x1005);
    CHECK(f.sim.gSwimCostExp == 4, "swim clamped at 4");
    panel_click(&f, 0x1052); /* Never Mind restores snapshot */
    CHECK(f.sim.gSwimCostExp == 2, "cancel restores physics");
    CHECK(f.sim.gPhysicsDialogOpen == 0, "physics flag cleared");
    /* Climate peak arrows only. */
    f.sim.gYearDayLenPeak = 0;
    MainLoop_open_panel(&f.loop, MainPanel_ClimateLab);
    panel_click(&f, 0x1307); /* label */
    CHECK(f.sim.gYearDayLenPeak == 0, "peak label does not cycle");
    panel_click(&f, 0x1309); /* arrow */
    CHECK(f.sim.gYearDayLenPeak == 0x40, "peak arrow cycles");
    CHECK(MainLoop_on_panel_key(&f.loop, 0x1b), "Esc closes climate");
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_None,
          "panel closed by Esc");
    fx_free(&f);
}

static void test_genome_populate_build(void) {
    Fx f; fx_init(&f);
    f.protos[0][0x44] = 100;
    f.loop.panel.bio.species_index = 0;
    f.loop.panel.bio.species_present[0] = true;
    MainLoop_open_panel(&f.loop, MainPanel_AnimalGenome);
    CHECK(f.sim.gAnimalGenomeEdOpen == 1, "genome flag set");
    CHECK(f.loop.panel.genome_scratch_valid, "scratch loaded");
    panel_click(&f, 0xe03); /* walk toggle in scratch */
    CHECK((f.protos[0][0x4c] & 1) == 0, "proto untouched pre-OK");
    panel_click(&f, 0xe08); /* Never Mind */
    CHECK((f.protos[0][0x4c] & 1) == 0, "cancel discards scratch");
    MainLoop_open_panel(&f.loop, MainPanel_AnimalGenome);
    panel_click(&f, 0xe03);
    panel_click(&f, 0xe09); /* Make It So */
    CHECK((f.protos[0][0x4c] & 1) == 1, "OK commits scratch");
    CHECK(f.sim.gAnimalGenomeEdOpen == 0, "genome flag cleared");
    /* Populate placement stored; plant toggle via Shift+species. */
    MainLoop_open_panel(&f.loop, MainPanel_Populate);
    panel_click(&f, 0x605);
    CHECK(f.loop.panel.populate_placement == 0x12, "land stored");
    panel_click(&f, 0x606);
    CHECK(f.loop.panel.populate_placement == 0x13, "water stored");
    /* Session 59: species arrow opens the two-grid popup;
     * release on a plant cell. */
    panel_click(&f, 0x60c);
    {
        CensusPopupState *popup =
            &f.loop.panel.census_state.popup;
        MainLoop_on_census_release(
            &f.loop, popup->plant_rect.left + 9,
            popup->plant_rect.top + 9);
    }
    CHECK(f.loop.panel.populate_plant, "plant populate reachable");
    MainLoop_close_panel(&f.loop);
    CHECK(f.sim.gPopulateDialogOpen == 0, "populate flag cleared");
    /* Build gauge click does not toggle options bits. */
    MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
    const uint32_t opts_before = f.loop.panel.world_options;
    panel_click(&f, 0x221);
    CHECK(f.loop.panel.world_options == opts_before,
          "build gauge does not toggle options");
    CHECK(f.loop.panel.build_gauges[0x221 - 0x21c] >= 0,
          "build gauge pending stored");
    fx_free(&f);
}

static void test_gauge_cross_write(void) {
    Fx f; fx_init(&f);
    f.protos[0][0x31] = 10; f.protos[0][0x3ed] = 20;
    f.protos[0][0x3ec] = 30;
    f.protos[1][0x31] = 40; f.protos[1][0x3ed] = 50;
    f.protos[1][0x3ec] = 60;
    bool present[32] = {0};
    present[0] = present[1] = true;
    MainLoop_set_panel_species(&f.loop, false, present, 0);
    MainLoop_open_panel(&f.loop, MainPanel_SpeciesLab);
    f.loop.panel.lab_gauges.radiation = 99;
    f.loop.panel.lab_gauges_loaded = true;
    MainLoop_set_panel_species(&f.loop, false, present, 1);
    CHECK(f.protos[0][0x31] == 99, "outgoing species got gauges");
    CHECK(f.protos[1][0x31] == 40,
          "new species not cross-written");
    fx_free(&f);
}

static void test_ribbon_modal(void) {
    Fx f; fx_init(&f);
    f.loop.panel.bio.species_present[2] = true;
    ribbon(&f, 0x324); /* strip slot 2 */
    CHECK(f.loop.panel.bio.species_index == 2,
          "strip click selects species");
    f.loop.species_popup_open = true;
    ribbon(&f, 0x320); /* plant toggle clears popup */
    CHECK(!f.loop.species_popup_open, "A/P clears species popup");
    CHECK(f.loop.panel.bio.plant_mode, "plant mode set");
    /* Modal bitmap mapping. */
    f.sim.gMessagesOn = 1;
    MainLoop_show_disaster_dialog(&f.loop, 3);
    CHECK(f.loop.modal.bitmap_id == 8007,
          "small disaster code bitmap 8004+code");
    MainLoop_dismiss_modal(&f.loop, 1);
    MainLoop_show_general_dialog(&f.loop, 0x3f0,
                                 MainModalPending_None);
    CHECK(f.loop.modal.bitmap_id == 0,
          "general dialog id is not a picture id");
    MainLoop_dismiss_modal(&f.loop, 1);
    fx_free(&f);
}

static void test_input_ribbon_with_panel(void) {
    Fx f; fx_init(&f);
    GameInputHandler input;
    InputHooks hooks;
    MainLoop_make_input_hooks(&f.loop, &hooks);
    GameInputHandler_init(&input, &f.sim, &hooks);
    MainLoop_bind_input(&f.loop, &input);
    UiObject ribbon_obj;
    UiObject_init(&ribbon_obj);
    ribbon_obj.kind = UiWindowKind_MapRibbon;
    ribbon_obj.id = 0x306;
    ribbon_obj.rect.left=0; ribbon_obj.rect.top=0;
    ribbon_obj.rect.right=50; ribbon_obj.rect.bottom=50;
    GameInputHandler_add_object(&input, &ribbon_obj);
    MainLoop_open_panel(&f.loop, MainPanel_ClimateLab);
    int x = 10, y = 10;
    /* find via mouse button dispatch */
    Win16Msg msg; Win16Msg_init(&msg);
    msg.message = kWmLButtonDown;
    Win16InputAction act; Win16InputAction_init(&act);
    act.kind = Win16InputActionKind_MouseButton;
    act.x = (int16_t)x; act.y = (int16_t)y;
    act.button = 1; act.down = true;
    GameInputHandler_handle(&input, &msg, &act);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_BioLab,
          "ribbon live while panel open");
    GameInputHandler_free(&input);
    fx_free(&f);
}

static void test_world_populate_kill(void) {
    World w;
    LoadOptions opt; LoadOptions_init(&opt);
    opt.seed.has = true; opt.seed.value = 42;
    SlString err; sl_string_init(&err);
    World_init(&w);
    CHECK(make_empty_world(32, 64, &w, &err, &opt), "empty world");
    World_initialize_species(&w, true, 0, "Animal0");
    World_initialize_species(&w, false, 0, "Plant0");
    const int placed = World_populate_species(&w, true, 0, 20,
                                              0x18, 10);
    CHECK(placed == 20, "populate placed 20 (%d)", placed);
    CHECK(World_species_alive(&w, true, 0) == 20,
          "alive count matches placed");
    CHECK(World_animal_alive(&w) == 20, "total alive matches");
    const int pplaced = World_populate_species(&w, false, 0, 15,
                                               0x18, 9);
    CHECK(pplaced == 15, "plant populate placed (%d)", pplaced);
    CHECK(World_species_alive(&w, false, 0) == 15,
          "plant alive matches");
    const int killed = World_kill_species(&w, true, 0, 5);
    CHECK(killed == 5, "kill 5 (%d)", killed);
    CHECK(World_species_alive(&w, true, 0) == 15,
          "alive after kill");
    World_free(&w);
    sl_string_free(&err);
}

static int pres_count;
static void pres_dialog(void *ctx, int code) {
    (void)ctx; (void)code; ++pres_count;
}
static void test_presentation_queue(void) {
    DailyPresentationLog log;
    DailyPresentationLog_init(&log);
    for (int i = 0; i < 3; ++i) {
        log.dialog_queue[log.disaster_dialogs & 15] = (int16_t)i;
        ++log.disaster_dialogs;
    }
    PresentationConsumer consumer;
    PresentationConsumer_init(&consumer);
    PresentationHooks hooks;
    PresentationHooks_init(&hooks);
    hooks.show_dialog.fn = pres_dialog;
    pres_count = 0;
    CHECK(presentation_consume(&consumer, &log, &hooks) == 3,
          "all queued dialogs fire");
    CHECK(pres_count == 3, "hook saw all 3");
    CHECK(consumer.coalesced == 0, "nothing coalesced");
}

int main(void) {
    test_save_prompt();
    test_physics_climate();
    test_genome_populate_build();
    test_gauge_cross_write();
    test_ribbon_modal();
    test_input_ribbon_with_panel();
    test_world_populate_kill();
    test_presentation_queue();
    printf("session27_bughunt_test: %d checks, %d failures\n",
           checks, failures);
    return failures ? 1 : 0;
}
