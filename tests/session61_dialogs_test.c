/* Session 61: Carrot tick override, Speciate actions,
 * Fund/Rodney panels. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "main_loop.h"
#include "world.h"
static int checks = 0, failures = 0;
#define CHECK(cond, ...) do { ++checks; if (!(cond)) { ++failures; \
    printf("FAIL %s:%d ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)
static int32_t member_number(World *w, bool plant, int slot) {
    const uint8_t *m = (plant ? w->plant_member_model.data
                              : w->animal_member_model.data) +
                       (size_t)slot * 0x26;
    return (int32_t)((uint32_t)m[4] | ((uint32_t)m[5] << 8) |
                     ((uint32_t)m[6] << 16) |
                     ((uint32_t)m[7] << 24));
}
int main(void) {
    World w; LoadOptions opt; LoadOptions_init(&opt);
    opt.seed.has = true; opt.seed.value = 42;
    SlString err; sl_string_init(&err);
    World_init(&w);
    CHECK(make_empty_world(32, 64, &w, &err, &opt), "empty");
    World_initialize_species(&w, true, 0, "Animal0");
    World_initialize_species(&w, true, 1, "Animal1");
    World_initialize_species(&w, false, 0, "Plant0");
    const int cell = 10 * w.cols + 20;
    const int slot = World_add_orgot_at_cell(&w, true, 0, cell);
    CHECK(slot >= 0, "placed");
    const int32_t num = member_number(&w, false, slot);
    /* Prototype: genome bytes land in proto. */
    uint8_t *member = w.animal_member_model.data + (size_t)slot * 0x26;
    member[0x1c] = 0x5a;
    int out_t = -1; int32_t out_n = 0;
    CHECK(World_speciate_action(&w, 0, false, 0, 0, num,
                                &out_t, &out_n), "proto ok");
    CHECK(w.zoo_protos.data[0].bytes[0x44] == 0x5a,
          "proto genome copied");
    CHECK(out_t == 0 && out_n == num, "proto identity");
    /* Change into species 1. */
    CHECK(World_speciate_action(&w, 2, false, 0, 1, num,
                                &out_t, &out_n), "change ok");
    CHECK(out_t == 1, "changed target");
    CHECK(w.animal_member_species.data[slot] == 1,
          "member species changed");
    const SlBytes *al = World_layer(&w, kAnimalCell);
    CHECK((al->data[cell] & 0x1f) == 1, "cell species changed");
    /* Same-species change refused at World level too. */
    CHECK(!World_speciate_action(&w, 2, false, 1, 1, out_n,
                                 NULL, NULL), "same refused");
    /* New species from member. */
    const size_t before = w.zoo_protos.size;
    CHECK(World_speciate_action(&w, 1, false, 1, 0, out_n,
                                &out_t, &out_n), "new ok");
    CHECK(w.zoo_protos.size == before + 1, "species appended");
    CHECK(out_t == (int)before, "new index");
    CHECK(w.animal_member_species.data[slot] == out_t,
          "member in new species");
    CHECK(w.state.gSelectedOrgot == out_t, "selection new");
    CHECK(strcmp((const char *)w.zoo_protos.data[out_t].bytes + 0xc,
                 "New Animal") == 0, "new name");
    /* Unknown member refused. */
    CHECK(!World_speciate_action(&w, 0, false, 0, 0, 999999,
                                 NULL, NULL), "unknown refused");
    /* Carrot: tool 6, button held, mouse far east of tile.
     * Dashboard species = new species; animal should move
     * east (or at least set direction/action) over ticks. */
    w.state.gLifeOpsTool = 6;
    w.state.gLifeOpsToolOn = 1;
    const uint8_t *inner =
        w.animal_inner_model.data + (size_t)slot * 58;
    const int x0 = inner[0] | (inner[1] << 8);
    World_set_carrot_input(&w, true, false, 10000, 0, 0, 0,
                           0, 0, false, out_t, false, false,
                           0, 0);
    World_run_ticks(&w, 8);
    inner = w.animal_inner_model.data + (size_t)slot * 58;
    const int x1 = inner[0] | (inner[1] << 8);
    CHECK(x1 > x0, "carrot steered east %d -> %d", x0, x1);
    /* Button released: no override (direction not forced). */
    World_set_carrot_input(&w, false, false, 10000, 0, 0, 0,
                           0, 0, false, out_t, false, false,
                           0, 0);
    CHECK(!w.carrot.still_down, "carrot released");
    /* Panels exist with authored window ids. */
    CHECK(MainPanel_window_id(MainPanel_Speciate) == 0x900,
          "speciate win");
    CHECK(MainPanel_window_id(MainPanel_Fund) == 0x2600,
          "fund win");
    CHECK(MainPanel_window_id(MainPanel_Rodney) == 0x3500,
          "rodney win");
    CHECK(strcmp(MainPanel_name(MainPanel_Rodney), "rodney") == 0,
          "rodney name");
    World_free(&w);
    sl_string_free(&err);
    printf("session61_dialogs_test: %d checks, %d failures\n",
           checks, failures);
    return failures ? 1 : 0;
}
