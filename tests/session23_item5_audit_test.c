/* Session 23 item 5: whole-body lift audit remainder
 * regression tests.  _ProcSpeciesLab 8:0x2704 /
 * _ProcBiologyLab 8:0x3d4a case fixes, animal gene mapping
 * and sound trigger table shape pins, World pop<->proto /
 * create / copy operations, BREMSBIZ checksum pin.
 * See notes/session23_item5_audit.md. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "genome.h"
#include "main_loop.h"
#include "sound_main.h"
#include "world.h"

static int checks = 0, failures = 0;
#define CHECK(cond, ...)                                                \
    do {                                                                \
        ++checks;                                                       \
        if (!(cond)) {                                                  \
            ++failures;                                                 \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                 \
            printf(__VA_ARGS__);                                        \
            printf("\n");                                               \
        }                                                               \
    } while (0)

typedef struct {
    SimState sim;
    MemorySink sink;
    MainLoop loop;
    uint8_t proto[1012];
    uint8_t inner[58];
    TileSet tiles;
    int pop_to_proto_calls, proto_to_pop_calls;
    int create_calls, copy_calls;
} Fx;
static bool fx_resolve(void *ctx, bool plant, int idx,
                       uint8_t **proto, uint8_t **inner) {
    Fx *f = (Fx *)ctx;
    (void)plant;
    if (idx < 0 || idx >= 32) return false;
    *proto = f->proto;
    *inner = f->inner;
    return true;
}
static bool fx_pop_to_proto(void *ctx, bool plant, int idx) {
    (void)plant;
    (void)idx;
    ++((Fx *)ctx)->pop_to_proto_calls;
    return true;
}
static bool fx_proto_to_pop(void *ctx, bool plant, int idx) {
    (void)plant;
    (void)idx;
    ++((Fx *)ctx)->proto_to_pop_calls;
    return true;
}
static bool fx_create(void *ctx, bool plant) {
    (void)plant;
    ++((Fx *)ctx)->create_calls;
    return true;
}
static bool fx_copy(void *ctx, bool plant, int idx) {
    (void)plant;
    (void)idx;
    ++((Fx *)ctx)->copy_calls;
    return true;
}
static void fx_init(Fx *f) {
    MainLoopHooks hooks;
    MainLoopSpeciesLabHooks lab;
    memset(f, 0, sizeof *f);
    SimState_init(&f->sim);
    MemorySink_init(&f->sink, 22050, 1);
    MainLoopHooks_init(&hooks);
    MainLoop_init(&f->loop, &f->sim, MemorySink_as_sink(&f->sink),
                  &hooks);
    TileSet_init(&f->tiles);
    tile_set_clear(&f->tiles);
    MainLoopSpeciesLabHooks_init(&lab);
    lab.tiles = &f->tiles;
    lab.resolve_species = fx_resolve;
    lab.population_to_prototype = fx_pop_to_proto;
    lab.prototype_to_population = fx_proto_to_pop;
    lab.biolab_create_species = fx_create;
    lab.biolab_copy_species = fx_copy;
    lab.ctx = f;
    MainLoop_set_species_lab_hooks(&f->loop, &lab);
    bool present[32] = {true, true};
    MainLoop_set_panel_species(&f->loop, false, present, 0);
}
static void fx_free(Fx *f) {
    MainLoop_free(&f->loop);
    MemorySink_free(&f->sink);
    TileSet_free(&f->tiles);
}
static bool click(Fx *f, int object_id, int x, int y, int word) {
    UiEvent ev;
    UiEvent_init(&ev);
    ev.kind =
        MainPanel_window_kind(MainLoop_active_panel(&f->loop));
    ev.object_id = object_id;
    ev.x = x;
    ev.y = y;
    ev.event_word = word;
    return MainLoop_on_panel_event(&f->loop, &ev);
}
static void set_proto_pop(Fx *f, uint32_t pop, uint32_t seeds) {
    memcpy(f->proto + 4, &pop, 4);
    memcpy(f->proto + 8, &seeds, 4);
}

/* BioLab: 0xc05 toggle, 0xc09 bounds, create/copy gates,
 * unlifted buttons counted. */
static void test_biolab(void) {
    Fx f;
    fx_init(&f);
    MainLoop_open_panel(&f.loop, MainPanel_BioLab);
    f.loop.panel.bio.species_index = 1;
    CHECK(click(&f, 0xc05, 0, 0, kEventLeftDown), "toggle click");
    CHECK(f.loop.panel.bio.plant_mode, "toggle to plant");
    CHECK(f.loop.panel.bio.species_index == 0,
          "toggle selection slot 0");
    CHECK(click(&f, 0xc05, 0, 0, kEventLeftDown), "toggle back");
    CHECK(!f.loop.panel.bio.plant_mode, "toggle to animal");
    /* Crafted out-of-range selection must not read
     * species_present[32] (8:0x3ce8 validity). */
    f.loop.panel.bio.species_index = 100;
    click(&f, 0xc09, 0, 0, kEventLeftDown);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_BioLab,
          "invalid selection stays in BioLab");
    CHECK(MainLoop_modal_open(&f.loop), "invalid dialog 0x3ec");
    MainLoop_dismiss_modal(&f.loop, 1);
    /* Create: selection becomes new last index. */
    f.loop.panel.bio.species_index = 0;
    CHECK(click(&f, 0xc06, 0, 0, kEventLeftDown), "create click");
    CHECK(f.create_calls == 1, "create hook");
    CHECK(f.loop.panel.bio.species_index == 2 &&
              f.loop.panel.bio.species_present[2],
          "create selection/presence");
    /* Copy: same, from valid selection. */
    CHECK(click(&f, 0xc0a, 0, 0, kEventLeftDown), "copy click");
    CHECK(f.copy_calls == 1, "copy hook");
    CHECK(f.loop.panel.bio.species_index == 3, "copy selection");
    /* Copy with invalid selection: dialog, no hook. */
    f.loop.panel.bio.species_index = -1;
    click(&f, 0xc0a, 0, 0, kEventLeftDown);
    CHECK(f.copy_calls == 1, "copy invalid: no hook");
    CHECK(MainLoop_modal_open(&f.loop), "copy invalid dialog");
    MainLoop_dismiss_modal(&f.loop, 1);
    /* Session 28 item 2: save-set/delete-all dispatch to
     * the biolab_action hook; with no hook installed they
     * are counted, never faked.  Delete-one with an invalid
     * selection shows dialog 0x3ec instead. */
    const uint64_t before = f.loop.panel.biolab_ignored_clicks;
    click(&f, 0xc02, 0, 0, kEventLeftDown);
    click(&f, 0xc03, 0, 0, kEventLeftDown);
    CHECK(f.loop.panel.biolab_ignored_clicks == before + 2,
          "hookless BioLab buttons counted");
    click(&f, 0xc0b, 0, 0, kEventLeftDown);
    CHECK(MainLoop_modal_open(&f.loop),
          "delete-one invalid selection dialog");
    MainLoop_dismiss_modal(&f.loop, 1);
    fx_free(&f);
}

/* SpeciesLab pop<->proto gates (cases 0x17/0x18) and apply
 * confirm (case 0x16). */
static void test_species_lab_gates(void) {
    Fx f;
    fx_init(&f);
    MainLoop_open_panel(&f.loop, MainPanel_SpeciesLab);
    /* Equality gate: dialog 0x3ec, no execution, proto->pop
     * tutor 0x4ec still fires. */
    set_proto_pop(&f, 5, 5);
    f.sim.gMessagesOn = 0;
    click(&f, 0xd1a, 0, 0, kEventLeftDown);
    CHECK(f.pop_to_proto_calls == 0, "pop==seeds: no pop->proto");
    CHECK(MainLoop_modal_open(&f.loop), "equality dialog");
    MainLoop_dismiss_modal(&f.loop, 1);
    f.loop.tutor.state.curr_msg = 0x4ec;
    f.loop.tutor.state.success = false;
    click(&f, 0xd1b, 0, 0, kEventLeftDown);
    CHECK(f.proto_to_pop_calls == 0, "pop==seeds: no proto->pop");
    CHECK(f.loop.tutor.state.success,
          "proto->pop tutor on equality path");
    MainLoop_dismiss_modal(&f.loop, 1);
    /* Messages off, populated: immediate execution. */
    set_proto_pop(&f, 5, 2);
    CHECK(click(&f, 0xd1a, 0, 0, kEventLeftDown), "pop->proto");
    CHECK(f.pop_to_proto_calls == 1, "pop->proto executed");
    CHECK(f.loop.panel.lab_proto_mode, "proto mode recorded");
    f.loop.tutor.state.curr_msg = 0x4ec;
    f.loop.tutor.state.success = false;
    CHECK(click(&f, 0xd1b, 0, 0, kEventLeftDown), "proto->pop");
    CHECK(f.proto_to_pop_calls == 1, "proto->pop executed");
    CHECK(f.loop.tutor.state.success, "proto->pop tutor");
    /* Messages on: confirm 0x3f0; No aborts, Yes executes. */
    f.sim.gMessagesOn = 1;
    click(&f, 0xd1a, 0, 0, kEventLeftDown);
    CHECK(MainLoop_modal_open(&f.loop), "confirm shows");
    CHECK(f.pop_to_proto_calls == 1, "confirm pending");
    MainLoop_dismiss_modal(&f.loop, 7 /* IDNO */);
    CHECK(f.pop_to_proto_calls == 1, "confirm No aborts");
    click(&f, 0xd1a, 0, 0, kEventLeftDown);
    MainLoop_dismiss_modal(&f.loop, 6 /* IDYES */);
    CHECK(f.pop_to_proto_calls == 2, "confirm Yes executes");
    /* Apply confirm shows even with nothing dirty (8:0x2ccc),
     * tutor 0x4ea after dismissal either way. */
    for (int p = 0; p < 3; ++p)
        f.loop.panel.lab_picture_dirty[p] = false;
    click(&f, 0xd19, 0, 0, kEventLeftDown);
    CHECK(MainLoop_modal_open(&f.loop),
          "apply confirm with no dirty parts");
    f.loop.tutor.state.curr_msg = 0x4ea;
    f.loop.tutor.state.success = false;
    MainLoop_dismiss_modal(&f.loop, 7);
    CHECK(f.loop.tutor.state.success,
          "apply tutor after decline");
    fx_free(&f);
}

/* Default/no-op SpeciesLab objects and 0xd1c are consumed,
 * not geometry fallback; same-part select is a no-op. */
static void test_species_lab_noops(void) {
    Fx f;
    fx_init(&f);
    MainLoop_open_panel(&f.loop, MainPanel_SpeciesLab);
    const int color_before = f.loop.panel.bio.selected_color;
    const int part_before = f.loop.panel.bio.selected_part;
    const uint64_t ignored_before =
        f.loop.panel.lab_ignored_clicks;
    click(&f, 0xd05, 0, 0, kEventLeftDown);
    click(&f, 0xd1c, 0, 0, kEventLeftDown);
    click(&f, 0xd33, 0, 0, kEventLeftDown);
    click(&f, 0xd12, 0, 0, kEventLeftDown); /* plant cycler, animal mode */
    CHECK(f.loop.panel.lab_ignored_clicks >= ignored_before + 4,
          "default objects counted ignored");
    CHECK(f.loop.panel.bio.selected_color == color_before &&
              f.loop.panel.bio.selected_part == part_before,
          "no geometry fallback selection");
    /* Same part: no action. */
    f.loop.panel.bio.selected_part = 1;
    f.loop.panel.lab_editor.selected_part = 1;
    const uint64_t actions = f.loop.panel.click_actions;
    click(&f, 0xd25, 0, 0, kEventLeftDown);
    CHECK(f.loop.panel.click_actions == actions,
          "same-part select no-op");
    fx_free(&f);
}


/* Icon-select pick installs the library icon (case 0x2d):
 * animal grid 8x8, plant 4x8; full undo snapshot saved. */
static void test_icon_pick(void) {
    Fx f;
    WingalfWindows windows;
    fx_init(&f);
    WingalfWindows_init(&windows);
    WindowDef w;
    WindowDef_init(&w);
    w.index = 13;
    w.rect[2] = 359;
    w.rect[3] = 259;
    for (int i = 0; i < 0x38; ++i) {
        ObjectDef o;
        ObjectDef_init(&o);
        o.index = i;
        SL_VEC_PUSH(w.objects, o);
    }
    ObjectDef *canvas = &w.objects.data[0x2f];
    canvas->type = 1;
    canvas->flags24 = (uint8_t)(kFlagVisible | kFlagSelectable);
    canvas->client_rect[0] = 0;
    canvas->client_rect[1] = 0;
    canvas->client_rect[2] = 127;
    canvas->client_rect[3] = 127;
    canvas->rect_resolved = true;
    SL_VEC_PUSH(windows.windows, w);
    MainLoop_set_panel_windows(&f.loop, &windows);
    /* Paint library icon 9 (animal src tiles (9+0xc0)*2)
     * with a marker byte, species 0 dst tile 0x100. */
    f.tiles.tiles.data[(9 + 0xc0) * 2 * 128] = 0xab;
    MainLoop_open_panel(&f.loop, MainPanel_SpeciesLab);
    CHECK(f.loop.panel.lab_editor_loaded, "editor loaded");
    click(&f, 0xd30, 0, 0, kEventLeftDown);
    CHECK(f.loop.panel.lab_icon_popup_open, "popup open");
    /* Cell (1,1) of 8x8 over 128px canvas -> choice 9. */
    click(&f, 0xd2f, 20, 20, kEventLeftDown);
    CHECK(!f.loop.panel.lab_icon_popup_open, "popup closed");
    CHECK(f.loop.panel.lab_icon_choice == 9,
          "animal choice 9, got %d", f.loop.panel.lab_icon_choice);
    CHECK(f.tiles.tiles.data[0x100 * 128] == 0xab,
          "library icon installed into species tiles");
    CHECK(f.loop.panel.lab_editor.undo_valid,
          "full undo snapshot saved");
    WingalfWindows_free(&windows);
    fx_free(&f);
}

/* Animal gene mapping pin (cases 1..32 gene order) via the
 * public genome GA table shape: the order itself is pinned
 * in notes; here pin the sound table shape alongside. */
static void test_tables(void) {
    size_t n = 0;
    const SoundTrigger *t = sound_trigger_table(&n);
    CHECK(t != NULL && n == 62, "62 sound sites, got %zu", n);
    CHECK(sound_trigger_count_of_kind(SoundTrigger_Sfx) == 23,
          "23 sfx");
    CHECK(sound_trigger_count_of_kind(SoundTrigger_BeginSong) ==
              23,
          "23 begin");
    CHECK(sound_trigger_count_of_kind(SoundTrigger_EndSong) == 9,
          "9 end");
    CHECK(sound_trigger_count_of_kind(SoundTrigger_StopSong) == 1,
          "1 stop");
    CHECK(sound_trigger_count_of_kind(SoundTrigger_Beep) == 6,
          "6 beep");
}

/* Disc: World operations on BREMSBIZ + checksum pin. */
static void test_disc(const char *disc) {
    char path[1024];
    World w;
    SlString err;
    snprintf(path, sizeof path, "%s/SIMLIFE/GAMES/BREMSBIZ.LIF",
             disc);
    World_init(&w);
    sl_string_init(&err);
    if (!load_world(path, &w, &err, NULL)) {
        printf("skip disc: %s\n", sl_string_cstr(&err));
        sl_string_free(&err);
        World_free(&w);
        return;
    }
    World_run_ticks(&w, 64);
    CHECK(World_checksum(&w) == 0x81bc66b03e2a054dull,
          "BREMSBIZ 64t checksum %016llx",
          (unsigned long long)World_checksum(&w));
    /* Create + copy append species of both kinds. */
    const size_t zoo_before = w.zoo_protos.size;
    const size_t leaf_before = w.leaf_protos.size;
    CHECK(World_create_species(&w, true), "create animal");
    CHECK(w.zoo_protos.size == zoo_before + 1, "animal appended");
    CHECK(w.animal_records.size == w.zoo_protos.size,
          "animal record appended");
    CHECK(World_create_species(&w, false), "create plant");
    CHECK(w.leaf_protos.size == leaf_before + 1, "plant appended");
    CHECK(World_copy_species(&w, true, 0), "copy animal 0");
    CHECK(w.zoo_protos.size == zoo_before + 2, "copy appended");
    CHECK(!World_copy_species(&w, true, 31), "copy bad index");
    CHECK(!World_create_species(&w, true) ||
              w.zoo_protos.size <= 32,
          "create bounded");
    /* Pop->proto and proto->pop on populated species run and
     * keep alive counts. */
    long alive_before = 0;
    for (size_t i = 0; i < w.animal_member_species.size; ++i)
        if (w.animal_member_model.data[i * 0x26 + 8] & 1)
            ++alive_before;
    CHECK(World_population_to_prototype(&w, true, 0),
          "pop->proto animal");
    CHECK(World_prototype_to_population(&w, true, 0),
          "proto->pop animal");
    CHECK(World_prototype_to_population(&w, false, 0),
          "proto->pop plant (all-plants quirk)");
    long alive_after = 0;
    for (size_t i = 0; i < w.animal_member_species.size; ++i)
        if (w.animal_member_model.data[i * 0x26 + 8] & 1)
            ++alive_after;
    CHECK(alive_after == alive_before,
          "alive count kept %ld -> %ld", alive_before, alive_after);
    CHECK(!World_prototype_to_population(&w, true, 31),
          "proto->pop bad index");
    /* Save still serialises after lab operations. */
    SlBytes saved;
    sl_bytes_init(&saved);
    CHECK(World_save_lif(&w, &saved, NULL, &err) && saved.size > 0,
          "save after lab ops: %s", sl_string_cstr(&err));
    sl_bytes_free(&saved);
    sl_string_free(&err);
    World_free(&w);
}

int main(int argc, char **argv) {
    test_biolab();
    test_species_lab_gates();
    test_species_lab_noops();
    test_icon_pick();
    test_tables();
    if (argc > 1) test_disc(argv[1]);
    printf("session23_item5_audit: %d checks, %d failures\n",
           checks, failures);
    return failures ? 1 : 0;
}
