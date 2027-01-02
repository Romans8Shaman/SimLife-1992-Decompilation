/* Session 37: partial-data (.LIF-only) notice + edit-window
 * title/legend chrome.
 * User-visible properties: the notice fits the surface above
 * the map title (covers no play area), every line fits it,
 * and it names what is missing, what to point at, and what
 * still works, in both map and edit wording; the edit legend
 * labels/colours match the tile fallback draw_edit_tiles
 * actually draws and fit the disc edit-window width; the
 * tile-rect helper picks the largest type-1 object so chrome
 * aligns with the tiles. */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "first_run.h"
#include "ui_panels.h"

static int checks, failures;
#define CHECK(cond, msg)                                        \
    do {                                                        \
        ++checks;                                               \
        if (!(cond)) {                                          \
            ++failures;                                         \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); \
        }                                                       \
    } while (0)

static bool contains(const char *hay, const char *needle) {
    return strstr(hay, needle) != NULL;
}

int main(void) {
    /* Notice geometry: full-width banner above the Map of
     * World title strip (y=148), clear of the status line. */
    CHECK(kPartialNoticeX >= 0 && kPartialNoticeY > 18,
          "notice below menu bar");
    CHECK(kPartialNoticeX + kPartialNoticeW <= 640,
          "notice width fits surface");
    CHECK(kPartialNoticeY + kPartialNoticeH <= 148,
          "notice covers no map/play area");
    CHECK(5 + 3 * kPartialNoticeLineH <= kPartialNoticeH,
          "title + 2 lines fit notice height");

    const int max_chars = (kPartialNoticeW - 24) / 7;
    CHECK((int)strlen(partial_data_title()) <= max_chars,
          "notice title fits");
    CHECK(contains(partial_data_title(), "Incomplete"),
          "title names the problem");
    for (int edit = 0; edit <= 1; ++edit) {
        char all[512] = "";
        for (int i = 0; i < 2; ++i) {
            const char *line = partial_data_line(edit != 0, i);
            CHECK(line[0] != '\0', "notice line present");
            CHECK((int)strlen(line) <= max_chars,
                  "notice line fits");
            strcat(all, line);
            strcat(all, " ");
        }
        CHECK(contains(all, "disc/folder"),
              "notice says what to point at");
        CHECK(contains(all, "F9"),
              "notice says what still works");
        if (edit) {
            CHECK(contains(all, "whole map"),
                  "edit notice: whole map, not tiles");
            CHECK(contains(all, "not zoomed"),
                  "edit notice: not zoomed tiles");
        } else {
            CHECK(contains(all, ".LIF"),
                  "map notice names the .LIF-only cause");
            CHECK(contains(all, "grey menus cannot open"),
                  "map notice explains grey menus");
            CHECK(contains(all, "menus, labs, help"),
                  "map notice names what is missing");
        }
    }
    CHECK(partial_data_line(false, -1)[0] == '\0',
          "line -1 empty");
    CHECK(partial_data_line(true, 2)[0] == '\0', "line 2 empty");

    /* Edit title/legend: labelled port chrome, fits the disc
     * edit tile width (372px), colours are the tile fallback's. */
    CHECK(contains(edit_window_title(), "Edit Window"),
          "edit title present");
    CHECK(!contains(edit_window_title(), "port legend"),
          "session60: real tile art, legend is plain chrome");
    CHECK((int)strlen(edit_window_title()) * 7 + 16 <= 372,
          "edit title fits tile width");
    CHECK(edit_legend_count() == 4, "four legend items");
    int legend_w = 8;
    static const char *const kLabels[4] = {"Land", "Water",
                                           "Living", "Artifact"};
    static const uint8_t kColors[4] = {3, 12, 15, 5};
    for (int i = 0; i < edit_legend_count(); ++i) {
        const EditLegendItem *item = edit_legend_item(i);
        CHECK(item != NULL, "legend item present");
        if (!item) continue;
        CHECK(strcmp(item->label, kLabels[i]) == 0,
              "legend label");
        CHECK(item->color == kColors[i],
              "legend colour matches tile art");
        legend_w += 15 + (int)strlen(item->label) * 7 + 14;
    }
    CHECK(legend_w <= 372, "legend fits tile width");
    CHECK(edit_legend_item(-1) == NULL, "legend -1 null");
    CHECK(edit_legend_item(99) == NULL, "legend 99 null");
    CHECK(edit_legend_item(2)->kind == EditLegend_Living,
          "living is the white-dot swatch");
    CHECK(edit_legend_item(3)->kind == EditLegend_Outline,
          "artifact is the outline swatch");

    /* Tile-rect helper: largest type-1 object, origin applied;
     * non-type-1 and empty windows rejected. */
    WindowDef win;
    WindowDef_init(&win);
    RectI r;
    CHECK(!edit_window_tile_rect(&win, 0, 0, &r),
          "no objects -> no tile rect");
    CHECK(!edit_window_tile_rect(NULL, 0, 0, &r),
          "null window -> no tile rect");
    ObjectDef small, big, other;
    ObjectDef_init(&small);
    ObjectDef_init(&big);
    ObjectDef_init(&other);
    small.type = 1;
    small.client_rect[0] = 0; small.client_rect[1] = 0;
    small.client_rect[2] = 31; small.client_rect[3] = 31;
    big.type = 1;
    big.client_rect[0] = 14; big.client_rect[1] = 121;
    big.client_rect[2] = 385; big.client_rect[3] = 408;
    other.type = 2; /* larger, but not a custom area */
    other.client_rect[0] = 0; other.client_rect[1] = 0;
    other.client_rect[2] = 639; other.client_rect[3] = 479;
    SL_VEC_PUSH(win.objects, small);
    SL_VEC_PUSH(win.objects, other);
    SL_VEC_PUSH(win.objects, big);
    CHECK(edit_window_tile_rect(&win, 0, 18, &r),
          "tile rect found");
    CHECK(r.left == 14 && r.top == 139 && r.right == 385 &&
              r.bottom == 426,
          "tile rect is largest type-1, origin applied");
    WindowDef_free(&win);

    printf("session37: %d checks, %d failures\n", checks,
           failures);
    return failures ? 1 : 0;
}
