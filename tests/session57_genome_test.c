/* Session 57: Physics / Animal Genome / Plant Genome
 * graphical rotation (all three data states rendered and
 * viewed; real BREMSBIZ, no-data, .LIF-only partial).
 * Defect found: opening Plant Genome while the shared
 * BioLab selection was still in animal mode (the --panel
 * plantgenome route; the SpeciesLab route sets the mode
 * first) loaded the ANIMAL proto into the plant scratch.
 * The title showed the animal's name ("Runnin' BigBuck
 * Lab"), plant fields were decoded from animal bytes, and
 * Make It So silently discarded on the commit guard
 * (scratch_plant != bio.plant_mode).  The shared species
 * index could also name a slot the other kind lacks
 * (animal 5, only 3 plants), opening an editor with no
 * scratch at all.  Open now adopts the panel's kind and
 * falls back to slot 0 of that kind. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_compat.h"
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
    uint8_t animal_proto[6][1012];
    uint8_t plant_proto[3][1012];
    uint8_t inner[58];
    int edited;
} Fx;

static bool fx_resolve(void *ctx, bool plant_mode,
                       int species_index, uint8_t **proto,
                       uint8_t **inner) {
    Fx *f = ctx;
    *proto = NULL;
    *inner = NULL;
    if (plant_mode) {
        if (species_index < 0 || species_index >= 3)
            return false;
        *proto = f->plant_proto[species_index];
    } else {
        if (species_index < 0 || species_index >= 6)
            return false;
        *proto = f->animal_proto[species_index];
        *inner = f->inner;
    }
    return true;
}
static void fx_edited(void *ctx) { ++((Fx *)ctx)->edited; }

static bool fx_init(Fx *f) {
    memset(f, 0, sizeof *f);
    SlString err; sl_string_init(&err);
    LoadOptions opt; LoadOptions_init(&opt);
    opt.seed.has = true; opt.seed.value = 12345;
    World_init(&f->world);
    bool ok = make_empty_world(64, 128, &f->world, &err, &opt);
    sl_string_free(&err);
    LoadOptions_free(&opt);
    if (!ok) return false;
    for (int i = 0; i < 6; ++i)
        f->animal_proto[i][0x44] = (uint8_t)(0xa0 + i);
    for (int i = 0; i < 3; ++i)
        f->plant_proto[i][0x44] = (uint8_t)(0xb0 + i);
    MemorySink_init(&f->sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    MainLoop_init(&f->loop, &f->world.state,
                  MemorySink_as_sink(&f->sink), &hooks);
    MainLoopSpeciesLabHooks lab;
    MainLoopSpeciesLabHooks_init(&lab);
    lab.resolve_species = fx_resolve;
    lab.edited = fx_edited;
    lab.ctx = f;
    MainLoop_set_species_lab_hooks(&f->loop, &lab);
    return true;
}
static void fx_free(Fx *f) {
    MainLoop_free(&f->loop);
    MemorySink_free(&f->sink);
    World_free(&f->world);
}
static bool panel_click(Fx *f, int object_id) {
    UiEvent ev;
    UiEvent_init(&ev);
    ev.kind = MainPanel_window_kind(
        MainLoop_active_panel(&f->loop));
    ev.object_id = object_id;
    ev.event_word = kEventLeftDown;
    return MainLoop_on_panel_event(&f->loop, &ev);
}

int main(void) {
    Fx f;
    CHECK(fx_init(&f), "fx init");

    /* Animal mode, animal index 5 selected; open Plant
     * Genome directly.  Must adopt plant kind, fall back
     * to plant slot 0, and load the plant proto. */
    f.loop.panel.bio.plant_mode = false;
    f.loop.panel.bio.species_index = 5;
    MainLoop_open_panel(&f.loop, MainPanel_PlantGenome);
    CHECK(f.loop.panel.bio.plant_mode,
          "plant genome adopts plant mode");
    CHECK(f.loop.panel.bio.species_index == 0,
          "out-of-range index falls back to slot 0, got %d",
          f.loop.panel.bio.species_index);
    CHECK(f.loop.panel.genome_scratch_valid,
          "plant scratch loaded");
    CHECK(f.loop.panel.genome_scratch_plant,
          "scratch is plant");
    CHECK(f.loop.panel.genome_scratch_proto[0x44] == 0xb0,
          "scratch holds plant proto, got 0x%02x",
          f.loop.panel.genome_scratch_proto[0x44]);

    /* Make It So commits to the plant proto, not animal 5. */
    f.loop.panel.genome_gauges[4] = 0x5a; /* -> proto[0x44] */
    CHECK(panel_click(&f, 0xf0a), "plant Make It So handled");
    CHECK(f.plant_proto[0][0x44] == 0x5a,
          "commit wrote plant proto, got 0x%02x",
          f.plant_proto[0][0x44]);
    CHECK(f.animal_proto[5][0x44] == 0xa5,
          "animal proto untouched");

    /* Reverse: plant mode/index 2, open Animal Genome. */
    f.loop.panel.bio.plant_mode = true;
    f.loop.panel.bio.species_index = 2;
    MainLoop_open_panel(&f.loop, MainPanel_AnimalGenome);
    CHECK(!f.loop.panel.bio.plant_mode,
          "animal genome adopts animal mode");
    CHECK(f.loop.panel.genome_scratch_valid &&
              !f.loop.panel.genome_scratch_plant,
          "animal scratch loaded");
    CHECK(f.loop.panel.genome_scratch_proto[0x44] == 0xa2,
          "scratch holds animal proto 2, got 0x%02x",
          f.loop.panel.genome_scratch_proto[0x44]);

    /* Never Mind discards: scratch invalidated, no write. */
    f.loop.panel.genome_scratch_proto[0x44] = 0x11;
    CHECK(panel_click(&f, 0xe08), "animal Never Mind handled");
    CHECK(f.animal_proto[2][0x44] == 0xa2,
          "cancel wrote nothing");

    /* Ribbon A/P toggle while a Genome editor is open must
     * not change the selection under the scratch (mixed
     * title/gauges, silently uncommittable). */
    f.loop.panel.bio.plant_mode = false;
    f.loop.panel.bio.species_index = 1;
    MainLoop_open_panel(&f.loop, MainPanel_AnimalGenome);
    {
        InputHooks hooks;
        MainLoop_make_input_hooks(&f.loop, &hooks);
        UiEvent ev;
        UiEvent_init(&ev);
        ev.kind = UiWindowKind_MapRibbon;
        ev.object_id = 0x320; /* plant toggle */
        ev.event_word = kEventLeftDown;
        hooks.ui_event.fn(hooks.ui_event.ctx, &ev);
    }
    CHECK(!f.loop.panel.bio.plant_mode,
          "A/P toggle blocked while genome open");
    CHECK(f.loop.panel.genome_scratch_valid,
          "scratch survives blocked toggle");
    MainLoop_close_panel(&f.loop);
    {
        InputHooks hooks;
        MainLoop_make_input_hooks(&f.loop, &hooks);
        UiEvent ev;
        UiEvent_init(&ev);
        ev.kind = UiWindowKind_MapRibbon;
        ev.object_id = 0x320;
        ev.event_word = kEventLeftDown;
        hooks.ui_event.fn(hooks.ui_event.ctx, &ev);
    }
    CHECK(f.loop.panel.bio.plant_mode,
          "A/P toggle works again after close");

    fx_free(&f);
    printf("session57_genome_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
