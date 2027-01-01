/* Session 51: Evaluation picture group-count producer
 * (10:0xea1e), lifted after the GUI journey fuzz showed
 * picture clicks reporting "0" (zeroed defaults; the
 * producer was unlifted and census_state was never fed).
 * Checks the lifted arithmetic against hand-computed table
 * sums, including the original quirks: values[1] sums plant
 * row 1 twice, gated counts (9, 14, 16) stay zero unless
 * their gate exceeds 1, and a picture is visible only when
 * its count exceeds 1. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "daily.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...) do { ++g_checks; if (!(cond)) { \
    ++g_failures; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void) {
    int16_t plant[8][8];
    int16_t move_div[4] = {0, 0, 0, 0};
    int16_t food_div[6] = {0, 0, 0, 0, 0, 0};
    int32_t values[18];
    int16_t visible[16];
    memset(plant, 0, sizeof plant);
    memset(values, 0x5a, sizeof values);
    memset(visible, 0, sizeof visible);

    /* Empty world: all zero, nothing visible, no change. */
    bool changed = evaluation_group_counts(
        plant, move_div, food_div, values, visible);
    CHECK(!changed, "empty: visibility unchanged");
    for (int i = 0; i < 18; ++i)
        CHECK(values[i] == 0, "empty values[%d]=%d", i, values[i]);
    for (int i = 0; i < 16; ++i)
        CHECK(visible[i] == 0, "empty visible[%d]", i);

    /* Plant rows: row r gets r+1 in every column, so row sums
     * are 8,16,24,32,40,48,56,64. */
    for (int r = 0; r < 8; ++r)
        for (int c = 0; c < 8; ++c) plant[r][c] = (int16_t)(r + 1);
    changed = evaluation_group_counts(
        plant, move_div, food_div, values, visible);
    CHECK(changed, "rows: visibility changed");
    CHECK(values[0] == 24 + 56, "v0 rows2+6=%d", values[0]);
    CHECK(values[1] == 2 * 16, "v1 row1 twice=%d", values[1]);
    CHECK(values[2] == 8, "v2 row0=%d", values[2]);
    CHECK(values[3] == 40, "v3 row4=%d", values[3]);
    CHECK(values[4] == 32 + 64, "v4 rows3+7=%d", values[4]);
    for (int i = 0; i < 5; ++i)
        CHECK(visible[i] == 1, "rows visible[%d]", i);
    /* Gated counts stay zero while gates are zero. */
    CHECK(values[9] == 0 && values[14] == 0 && values[16] == 0,
          "gated counts zero without gates");
    CHECK(visible[7] == 0 && visible[12] == 0 &&
          visible[13] == 0 && visible[14] == 0,
          "gated pictures hidden without gates");

    /* Move/food gates at exactly 1: counts recorded, but
     * visibility needs > 1 and gated counts stay zero. */
    move_div[0] = 1; move_div[1] = 2; move_div[2] = 1;
    move_div[3] = 3;
    food_div[0] = 4; food_div[1] = 1; food_div[2] = 1;
    food_div[3] = 5; food_div[4] = 6; food_div[5] = 7;
    evaluation_group_counts(plant, move_div, food_div,
                            values, visible);
    CHECK(values[5] == 2 && visible[5] == 1, "move1");
    CHECK(values[7] == 1 && visible[6] == 0, "move0 at 1 hidden");
    CHECK(values[6] == 1 && values[9] == 0 && visible[7] == 0,
          "move2 gate at 1");
    CHECK(values[8] == 3 && visible[8] == 1, "move3");
    CHECK(values[10] == 7 && visible[9] == 1, "food5");
    CHECK(values[11] == 6 && visible[10] == 1, "food4");
    CHECK(values[12] == 4 && visible[11] == 1, "food0");
    CHECK(values[13] == 1 && values[14] == 0 &&
          visible[12] == 0, "food1 gate at 1");
    CHECK(values[15] == 1 && values[16] == 0 &&
          visible[13] == 0 && visible[14] == 0,
          "food2 gate at 1");
    CHECK(values[17] == 5 && visible[15] == 1, "food3");

    /* Gates above 1: gated plant sums appear.  Column sums
     * are 1+2+...+8 = 36 each. */
    move_div[2] = 2; food_div[1] = 2; food_div[2] = 2;
    evaluation_group_counts(plant, move_div, food_div,
                            values, visible);
    CHECK(values[9] == 8 + 40 && visible[7] == 1 &&
          visible[2] == 1, "gated v9 rows0+4=%d", values[9]);
    CHECK(values[14] == 36 + 36 && visible[12] == 1 &&
          visible[1] == 1, "gated v14 cols3+7=%d", values[14]);
    CHECK(values[16] == 4 * 36 && visible[13] == 1 &&
          visible[14] == 1, "gated v16 cols0..3=%d", values[16]);

    /* Same input again: no visibility change reported. */
    changed = evaluation_group_counts(
        plant, move_div, food_div, values, visible);
    CHECK(!changed, "repeat: visibility unchanged");

    /* NULL safety. */
    CHECK(!evaluation_group_counts(NULL, move_div, food_div,
                                   values, visible),
          "null plant rejected");

    printf("session51_eval_counts_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
