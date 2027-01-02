/* Session 61: Carrot tick steering (_ComputeTickEnergy
 * 2:0x97ba), Speciate dialog actions (_ShowSpeciateDLOG
 * 6:0x6aca), Fund/Rodney panels (_ShowFundDialog 5:0xce60,
 * _ShowAboutRodDLOG 5:0xb730). */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "input_handlers.h"
#include "main_loop.h"
#include "sound.h"
#include "world.h"

static int checks = 0, failures = 0;
#define CHECK(cond, ...) do { ++checks; if (!(cond)) { ++failures; \
    printf("FAIL %s:%d ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

static int32_t member_number(World *w, int slot) {
    const uint8_t *m = w->animal_member_model.data +
                       (size_t)slot * 0x26;
    return (int32_t)((uint32_t)m[4] | ((uint32_t)m[5] << 8) |
                     ((uint32_t)m[6] << 16) |
                     ((uint32_t)m[7] << 24));
}

int main(void) {
    World w;
    LoadOptions opt;
    LoadOptions_init(&opt);
    opt.seed.has = true;
    opt.seed.value = 42;
    SlString err;
    sl_string_init(&err);
    World_init(&w);
    CHECK(make_empty_world(32, 64, &w, &err, &opt), "empty world");
    World_initialize_species(&w, true, 0, "Animal0");
    World_initialize_species(&w, true, 1, "Animal1");
    const int cell = 10 * w.cols + 10;
    const int slot = World_add_orgot_at_cell(&w, true, 0, cell);
    CHECK(slot >= 0, "animal placed");
    const int32_t num = member_number(&w, slot);

    /* Carrot: tool 6, button held, mouse far east of the
     * animal tile -> steps east (direction 3) on tick. */
    w.state.gLifeOpsTool = 6;
    w.state.gLifeOpsToolOn = 1;
    World_set_carrot_input(&w, true, false, 10000, 10 * 16 + 8,
                           0, 0, 0, 0, false, 0, false, false,
                           0, 0);
    World_run_ticks(&w, 1);
    const uint8_t *inner =
        w.animal_inner_model.data + (size_t)slot * 58;
    const int ax = inner[0] | (inner[1] << 8);
    CHECK(ax > 10, "carrot steered east x=%d", ax);
    CHECK(inner[0x38] == 3, "carrot direction east (%d)",
          inner[0x38]);

    /* Wrong dashboard species: no override (direction may
     * be anything, but action byte is not forced 0x0c by
     * carrot; check stand-still case instead below). */
    /* Same-tile mouse: stand still, action 0. */
    const int cx = ax, cy = inner[2];
    World_set_carrot_input(&w, true, false, cx * 16 + 8,
                           cy * 16 + 8, 0, 0, 0, 0, false, 0,
                           false, false, 0, 0);
    World_run_ticks(&w, 1);
    inner = w.animal_inner_model.data + (size_t)slot * 58;
    CHECK((inner[0] | (inner[1] << 8)) == cx && inner[2] == cy,
          "carrot same-tile stands still");

    /* Button released: hook inert (checksum path). */
    World_set_carrot_input(&w, false, false, 10000, 0, 0, 0, 0,
                           0, false, 0, false, false, 0, 0);
    w.state.gLifeOpsTool = 1;

    /* Speciate prototype: member genome -> proto. */
    uint8_t *member =
        w.animal_member_model.data + (size_t)slot * 0x26;
    member[0x1c] = 0x5a;
    int out_target = -1;
    int32_t out_number = 0;
    CHECK(World_speciate_action(&w, 0, false, 0, 0, num,
                                &out_target, &out_number),
          "speciate prototype ok");
    CHECK(w.zoo_protos.data[0].bytes[0x44] == 0x5a,
          "proto genome overwritten (%02x)",
          w.zoo_protos.data[0].bytes[0x44]);

    /* Change into species 1. */
    CHECK(World_speciate_action(&w, 2, false, 0, 1, num,
                                &out_target, &out_number),
          "speciate change ok");
    CHECK(out_target == 1,
          "change target/new id %d/%d", out_target,
          (int)out_number);
    CHECK(w.animal_member_species.data[slot] == 1,
          "member species now 1");
    const SlBytes *alayer = World_layer(&w, kAnimalCell);
    bool layer_ok = false;
    for (size_t i = 0; i < alayer->size; ++i)
        if ((alayer->data[i] & 0x80) &&
            (alayer->data[i] & 0x1f) == 1)
            layer_ok = true;
    CHECK(layer_ok, "animal layer species 1");
    /* Same-species change rejected at world level. */
    CHECK(!World_speciate_action(&w, 2, false, 1, 1,
                                 out_number, NULL, NULL),
          "same species change rejected");
    /* Unknown member rejected. */
    CHECK(!World_speciate_action(&w, 0, false, 1, 1, 999999,
                                 NULL, NULL),
          "unknown member rejected");

    /* New species from member. */
    const size_t before = w.zoo_protos.size;
    CHECK(World_speciate_action(&w, 1, false, 1, 1, out_number,
                                &out_target, &out_number),
          "speciate new species ok");
    CHECK(w.zoo_protos.size == before + 1 &&
              out_target == (int)before,
          "new species appended %d", out_target);
    CHECK(w.animal_member_species.data[slot] ==
              (uint16_t)out_target,
          "member in new species");
    CHECK(w.state.gSelectedOrgot == out_target,
          "selection follows new species");

    /* Panels: Fund + Rodney open/click. */
    MemorySink sink;
    MemorySink_init(&sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    MainLoop loop;
    MainLoop_init(&loop, &w.state, MemorySink_as_sink(&sink),
                  &hooks);
    CHECK(MainLoop_open_panel(&loop, MainPanel_Fund),
          "fund panel opens");
    CHECK(MainPanel_window_id(MainPanel_Fund) == 0x2600,
          "fund window id");
    CHECK(MainLoop_open_panel(&loop, MainPanel_Rodney),
          "rodney panel opens");
    CHECK(MainPanel_window_id(MainPanel_Rodney) == 0x3500,
          "rodney window id");
    CHECK(loop.panel.rod_max_iter == 128, "rod iter init 128");
    UiEvent ev;
    UiEvent_init(&ev);
    ev.kind = UiWindowKind_Rodney;
    ev.object_id = 0x3503;
    ev.event_word = kEventLeftDown;
    MainLoop_on_panel_event(&loop, &ev);
    CHECK(loop.panel.rod_max_iter == 129, "rod iter +1");
    CHECK(loop.panel.rod_run_max == 128,
          "rod run_max quirk (refresh on restart only)");
    ev.object_id = 0x3509;
    MainLoop_on_panel_event(&loop, &ev);
    CHECK(loop.panel.rod_run_max == 129 &&
              loop.panel.rod_plotted == 0,
          "rod restart refreshes run_max");
    ev.object_id = 0x350a;
    MainLoop_on_panel_event(&loop, &ev);
    CHECK(MainLoop_active_panel(&loop) == MainPanel_None,
          "rod done closes");

    /* Speciate panel seeding from hilite. */
    MainLoop_set_hilite(&loop, false, 1, slot, out_number);
    CHECK(MainLoop_open_panel(&loop, MainPanel_Speciate),
          "speciate panel opens");
    CHECK(loop.panel.speciate_source == 1 &&
              loop.panel.speciate_target == 1 &&
              !loop.panel.speciate_plant,
          "speciate seeded source=target");
    ev.kind = UiWindowKind_Speciate;
    ev.object_id = 0x906;
    MainLoop_on_panel_event(&loop, &ev);
    CHECK(MainLoop_active_panel(&loop) == MainPanel_None,
          "speciate never mind closes");

    MainLoop_free(&loop);
    MemorySink_free(&sink);
    World_free(&w);
    sl_string_free(&err);
    LoadOptions_free(&opt);
    printf("session61_test: %d checks, %d failures\n", checks,
           failures);
    return failures ? 1 : 0;
}
