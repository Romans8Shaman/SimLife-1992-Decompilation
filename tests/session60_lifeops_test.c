/* Session 60: LifeOps exact-cell add/kill/move
 * (_AddOrgotWithStorage / _KillOffOrgotWithCellStuff /
 * Move bookkeeping). */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "input_handlers.h"
#include "world.h"

static int checks = 0, failures = 0;
#define CHECK(cond, ...) do { ++checks; if (!(cond)) { ++failures; \
    printf("FAIL %s:%d ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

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
    World_initialize_species(&w, false, 0, "Plant0");

    const int cell = 5 * w.cols + 11;
    const int slot = World_add_orgot_at_cell(&w, true, 0, cell);
    CHECK(slot >= 0, "animal placed slot %d", slot);
    const SlBytes *alayer = World_layer(&w, kAnimalCell);
    CHECK((alayer->data[cell] & 0x80) != 0 &&
              (alayer->data[cell] & 0x1f) == 0,
          "animal cell byte set");
    CHECK(World_species_alive(&w, true, 0) == 1, "animal alive 1");
    CHECK(w.animal_cell_index.data[cell] == slot,
          "animal index points at slot");
    const SlBytes *lo = World_layer(&w, kCellLo);
    CHECK((lo->data[cell] & 4) != 0, "cellLo dirty bit set");

    /* Plant on the same cell is allowed (other-kind). */
    const int pslot = World_add_orgot_at_cell(&w, false, 0, cell);
    CHECK(pslot >= 0, "plant placed on animal cell");
    CHECK(World_species_alive(&w, false, 0) == 1, "plant alive 1");

    /* Bad species / cell rejected. */
    CHECK(World_add_orgot_at_cell(&w, true, -1, cell + 1) < 0,
          "species -1 rejected");
    CHECK(World_add_orgot_at_cell(&w, true, 0, -1) < 0,
          "cell -1 rejected");

    /* Move animal to a free cell; occupied dest rejected. */
    const int dst = cell + 2;
    CHECK(World_move_orgot_cell(&w, true, cell, dst), "move ok");
    CHECK(!(alayer->data[cell] & 0x80) &&
              (alayer->data[dst] & 0x80),
          "animal layer moved");
    CHECK(w.animal_cell_index.data[dst] == slot &&
              w.animal_cell_index.data[cell] == -1,
          "animal index moved");
    const uint8_t *inner =
        w.animal_inner_model.data + (size_t)slot * 58;
    CHECK((inner[0] | (inner[1] << 8)) == dst % w.cols &&
              inner[2] == dst / w.cols,
          "inner x/y moved");
    CHECK(!World_move_orgot_cell(&w, true, dst, dst),
          "move onto occupied rejected");

    /* Smite animal: layer cleared, bones artifact (pres&7==5)
     * on artifact-free cell, population decremented. */
    CHECK(World_kill_orgot_at_cell(&w, true, dst), "smite animal");
    CHECK(!(alayer->data[dst] & 0x80), "animal layer cleared");
    const SlBytes *pres = World_layer(&w, kCellHi1);
    CHECK((pres->data[dst] & 7) == 5, "bones artifact left (%d)",
          pres->data[dst] & 7);
    CHECK(World_species_alive(&w, true, 0) == 0, "animal alive 0");
    CHECK(!World_kill_orgot_at_cell(&w, true, dst),
          "smite empty cell false");

    /* Smite plant. */
    CHECK(World_kill_orgot_at_cell(&w, false, cell), "smite plant");
    CHECK(World_species_alive(&w, false, 0) == 0, "plant alive 0");

    World_free(&w);
    sl_string_free(&err);
    printf("session60_lifeops_test: %d checks, %d failures\n",
           checks, failures);
    return failures ? 1 : 0;
}
