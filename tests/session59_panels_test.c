/* Session 59: Animal Genome preference-tile species popup
 * (_ProcAnimalGenome tile cases 8:0x881e+i*0x8a ->
 * _SpeciesSelectPopUp 5:0x8242, All disabled; pick rewrites
 * kind+index preserving sign, cancel/absent leaves the
 * byte), Variables gauge threshold colours and status
 * temperature bits (evidence in development-history
 * session 59). */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "test_compat.h"
#include "ui_draw.h"
#include "input_handlers.h"
#include "main_loop.h"
#include "sound.h"
#include "world.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...) do { ++g_checks; if (!(cond)) { \
    ++g_failures; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct {
    World world;
    MemorySink sink;
    MainLoop loop;
    GameInputHandler input;
    uint8_t proto[1012];
    uint8_t inner[58];
} Fx;

static bool fx_resolve(void *ctx, bool plant_mode,
                       int species_index, uint8_t **proto,
                       uint8_t **inner) {
    Fx *f = ctx;
    (void)species_index;
    *proto = f->proto;
    *inner = plant_mode ? NULL : f->inner;
    return true;
}
static bool fx_init(Fx *f) {
    memset(f, 0, sizeof *f);
    SlString err; sl_string_init(&err);
    LoadOptions opt; LoadOptions_init(&opt);
    opt.seed.has = true; opt.seed.value = 999;
    World_init(&f->world);
    bool ok = make_empty_world(64, 128, &f->world, &err, &opt);
    sl_string_free(&err);
    LoadOptions_free(&opt);
    if (!ok) return false;
    MemorySink_init(&f->sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    MainLoop_init(&f->loop, &f->world.state,
                  MemorySink_as_sink(&f->sink), &hooks);
    MainLoopSpeciesLabHooks lab;
    MainLoopSpeciesLabHooks_init(&lab);
    lab.resolve_species = fx_resolve;
    lab.ctx = f;
    MainLoop_set_species_lab_hooks(&f->loop, &lab);
    InputHooks input_hooks;
    MainLoop_make_input_hooks(&f->loop, &input_hooks);
    GameInputHandler_init(&f->input, &f->world.state, &input_hooks);
    MainLoop_bind_input(&f->loop, &f->input);
    return true;
}
static void fx_free(Fx *f) {
    GameInputHandler_free(&f->input);
    MainLoop_free(&f->loop);
    MemorySink_free(&f->sink);
    World_free(&f->world);
}
static bool panel_click(Fx *f, int object_id) {
    UiEvent ev;
    UiEvent_init(&ev);
    ev.kind = MainPanel_window_kind(MainLoop_active_panel(&f->loop));
    ev.object_id = object_id;
    ev.event_word = kEventLeftDown;
    return MainLoop_on_panel_event(&f->loop, &ev);
}

int main(void) {
    Fx f;
    CHECK(fx_init(&f), "fx init");
    CensusPopupState *popup = &f.loop.panel.census_state.popup;

    /* --- Preference tile popup --- */
    f.loop.panel.bio.plant_mode = false;
    f.loop.panel.bio.species_index = 0;
    MainLoop_open_panel(&f.loop, MainPanel_AnimalGenome);
    CHECK(f.loop.panel.genome_scratch_valid, "genome scratch");
    uint8_t *si = f.loop.panel.genome_scratch_inner;

    /* Inactive (ignore) tile: no popup, byte unchanged. */
    si[0x2d] = 0x21;
    panel_click(&f, 0xe5d);
    CHECK(!popup->open, "inactive tile opens no popup");
    CHECK(si[0x2d] == 0x21, "inactive tile byte unchanged");
    CHECK(f.loop.panel.pref_popup_tile == -1,
          "inactive tile leaves no pending slot");

    /* Prefer + animal 5: popup opens, All disabled; release
     * on plant grid cell 3 -> prefer + plant 3 (0xc3). */
    si[0x2d] = 0xe5;
    panel_click(&f, 0xe5d);
    CHECK(popup->open && popup->kind == CensusPopup_Species,
          "active tile opens species popup");
    CHECK(!popup->all_enable, "tile popup All disabled");
    CHECK(f.loop.panel.pref_popup_tile == 0,
          "pending slot 0, got %d", f.loop.panel.pref_popup_tile);
    CHECK(f.loop.panel.pref_popup_opens == 1, "opens counter");
    MainLoop_on_census_release(
        &f.loop, popup->plant_rect.left + 3 * 18 + 9,
        popup->plant_rect.top + 9);
    CHECK(si[0x2d] == 0xc3,
          "plant pick keeps prefer sign: %02x", si[0x2d]);
    CHECK(f.loop.panel.pref_popup_tile == -1,
          "slot cleared after pick");
    CHECK(f.loop.panel.pref_popup_choices == 1, "choices counter");
    CHECK(MainLoop_active_panel(&f.loop) ==
              MainPanel_AnimalGenome,
          "panel stays open after pick");

    /* Avoid tile 7 (0x83 = avoid, plant 3): release on
     * animal cell 7 -> avoid + animal 7 (0xa7). */
    si[0x34] = 0x83;
    panel_click(&f, 0xe64);
    CHECK(f.loop.panel.pref_popup_tile == 7,
          "tile 7 mapping, got %d", f.loop.panel.pref_popup_tile);
    MainLoop_on_census_release(
        &f.loop, popup->animal_rect.left + 3 * 18 + 9,
        popup->animal_rect.top + 18 + 9);
    CHECK(si[0x34] == 0xa7,
          "animal pick keeps avoid sign: %02x", si[0x34]);

    /* Cancel: release far outside both grids. */
    si[0x2e] = 0xe1;
    panel_click(&f, 0xe5e);
    CHECK(popup->open, "cancel case popup open");
    MainLoop_on_census_release(&f.loop, 630, 20);
    CHECK(si[0x2e] == 0xe1, "outside release leaves byte");
    CHECK(f.loop.panel.pref_popup_tile == -1,
          "slot cleared after cancel");

    /* Absent cell: presence hole at animal 0. */
    static bool zoo[32], leaf[32];
    for (int i = 0; i < 32; ++i) zoo[i] = leaf[i] = true;
    zoo[0] = false;
    f.loop.panel.census_state.zoo_present = zoo;
    f.loop.panel.census_state.leaf_present = leaf;
    panel_click(&f, 0xe5e);
    MainLoop_on_census_release(&f.loop,
                               popup->animal_rect.left + 9,
                               popup->animal_rect.top + 9);
    CHECK(si[0x2e] == 0xe1, "absent cell leaves byte");
    f.loop.panel.census_state.zoo_present = NULL;
    f.loop.panel.census_state.leaf_present = NULL;

    /* Esc cancels popup first, panel second; byte intact. */
    panel_click(&f, 0xe5e);
    CHECK(popup->open, "esc case popup open");
    MainLoop_on_panel_key(&f.loop, 0x1b);
    CHECK(!popup->open, "esc closes tile popup");
    CHECK(f.loop.panel.pref_popup_tile == -1,
          "esc clears pending slot");
    CHECK(si[0x2e] == 0xe1, "esc leaves byte");
    CHECK(MainLoop_active_panel(&f.loop) ==
              MainPanel_AnimalGenome,
          "esc keeps genome panel open");

    /* --- Variables gauge colours / temp bits (pure) --- */
    CHECK(variables_gauge_color(11, 10, 20) == 4, "mid yellow");
    CHECK(variables_gauge_color(20, 10, 20) == 4, "v==hi yellow");
    CHECK(variables_gauge_color(21, 10, 20) == 16, "v>hi green");
    CHECK(variables_gauge_color(10, 10, 20) == 10, "v==lo red");
    CHECK(variables_gauge_color(9, 10, 20) == 10, "v<lo red");
    CHECK(variables_age_gauge_color(99, 100, 500) == 16,
          "young green");
    CHECK(variables_age_gauge_color(100, 100, 500) == 4,
          "age==fertile yellow");
    CHECK(variables_age_gauge_color(499, 100, 500) == 4,
          "adult yellow");
    CHECK(variables_age_gauge_color(500, 100, 500) == 10,
          "age==old red");
    CHECK(status_temperature_bit(1) == 12, "temp 1 cold");
    CHECK(status_temperature_bit(2) == -1, "temp 2 neither");
    CHECK(status_temperature_bit(5) == -1, "temp 5 neither");
    CHECK(status_temperature_bit(6) == 11, "temp 6 hot");

    /* --- Populate species popup --- */
    MainLoop_open_panel(&f.loop, MainPanel_Populate);
    f.loop.panel.populate_species = 2;
    f.loop.panel.populate_plant = false;
    panel_click(&f, 0x60c);
    CHECK(popup->open && popup->kind == CensusPopup_Species,
          "populate arrow opens species popup");
    CHECK(popup->all_enable, "populate popup All enabled");
    CHECK(f.loop.panel.populate_popup_pending,
          "populate pending set");
    MainLoop_on_census_release(
        &f.loop, popup->plant_rect.left + 18 + 9,
        popup->plant_rect.top + 18 + 9);
    CHECK(f.loop.panel.populate_species == 5 &&
              f.loop.panel.populate_plant,
          "plant pick sets species+kind: %d/%d",
          f.loop.panel.populate_species,
          (int)f.loop.panel.populate_plant);
    CHECK(!f.loop.panel.populate_popup_pending,
          "populate pending cleared");
    /* Cancel leaves selection. */
    panel_click(&f, 0x60c);
    MainLoop_on_census_release(&f.loop, 630, 20);
    CHECK(f.loop.panel.populate_species == 5 &&
              f.loop.panel.populate_plant,
          "populate cancel leaves selection");
    /* Animal pick flips kind back. */
    panel_click(&f, 0x60c);
    MainLoop_on_census_release(
        &f.loop, popup->animal_rect.left + 9,
        popup->animal_rect.top + 9);
    CHECK(f.loop.panel.populate_species == 0 &&
              !f.loop.panel.populate_plant,
          "animal pick sets species+kind");

    fx_free(&f);
    printf("session59_panels_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
