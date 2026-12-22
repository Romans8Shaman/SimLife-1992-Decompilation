/* Session 26: interface/graphics audit regressions.
 * Pins: bitmap-button pair order (tail+2 selected, tail+4
 * unselected -- was inverted, so every ribbon/panel button
 * showed depressed at rest), per-frame override clearing, and
 * gauge/text overrides actually reaching the draw options. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ui_draw.h"
#include "ui_windows.h"

static int checks = 0, failures = 0;
#define CHECK(cond, ...) do { ++checks; if (!(cond)) { ++failures; \
    printf("FAIL %s:%d ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

static void test_bitmap_pair_order(void) {
    ObjectDef o;
    ObjectDef_init(&o);
    o.type = 0x0d;
    /* tail bytes: +0..1 ?, +2..3 selected id, +4..5 unselected */
    const uint8_t tail[8] = {0, 0, 0x46, 0x06, 0x47, 0x06, 0, 0};
    sl_bytes_append(&o.tail, tail, sizeof tail);
    CHECK(object_bitmap_id(&o, true) == 0x0646,
          "selected bitmap is tail+2 (ON picture 1606)");
    CHECK(object_bitmap_id(&o, false) == 0x0647,
          "unselected bitmap is tail+4 (OFF picture 1607)");
    ObjectDef_free(&o);
}

static void test_overrides(void) {
    DrawOptions o;
    DrawOptions_init(&o);
    DrawOptions_set_text_override(&o, 0x316, "27");
    DrawOptions_set_gauge_value(&o, 0x131a, 512);
    DrawOptions_set_selected_override(&o, 0x32f, true);
    CHECK(o.text_overrides.size == 1, "text override stored");
    CHECK(o.gauge_values.size == 1, "gauge override stored");
    CHECK(o.selected_overrides.size == 1,
          "selected override stored");
    DrawOptions_clear_overrides(&o);
    CHECK(o.text_overrides.size == 0, "text overrides cleared");
    CHECK(o.gauge_values.size == 0, "gauge overrides cleared");
    CHECK(o.selected_overrides.size == 0,
          "selected overrides cleared");
    DrawOptions_free(&o);
}

int main(void) {
    test_bitmap_pair_order();
    test_overrides();
    printf("session26_interface_test: %d checks, %d failures\n",
           checks, failures);
    return failures ? 1 : 0;
}
