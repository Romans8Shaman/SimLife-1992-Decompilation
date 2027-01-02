/* Session 60: edit-window tile art (_DrawEditTiles 6:0x5532).
 * Base shoreline/altitude choice, overlay priority, bank
 * bottom-up flip vs species top-down, masked transparency,
 * checker quadrants, fallback without a tile bank. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "test_compat.h"
#include "ui_panels.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...) do { ++g_checks; if (!(cond)) { \
    ++g_failures; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

static void set_tile(TileSet *ts, int id, uint8_t color) {
    uint8_t *b = tile_set_tile_bytes_mut(ts, id);
    memset(b, (color << 4) | color, TILE_SET_TILE_BYTES);
}
static void set_tile_pixel(TileSet *ts, int id, int x, int y,
                           uint8_t color) {
    tile_set_set_pixel(ts, id, x, y, color);
}

static uint8_t px(Framebuffer *fb, int x, int y) {
    uint8_t v = 0;
    Framebuffer_get_pixel(fb, x, y, &v);
    return v;
}
int main(void) {
    /* Pure choice helpers. */
    static const int shore[16] = {0,10,13,14,12,7,9,8,
                                  11,1,3,2,15,4,6,5};
    for (int i = 0; i < 16; ++i)
        CHECK(edit_tile_shore_index(i) == shore[i],
              "shore[%d]", i);
    CHECK(edit_tile_base_id(0, 0, true, 5) == 0, "wet base 0");
    CHECK(edit_tile_base_id(0, 0, false, 0) == 0x230, "flat land");
    CHECK(edit_tile_base_id(0, 0, false, 8) == 0x230 + 11,
          "north-water shoreline");
    CHECK(edit_tile_base_id(0x78, 0x78, false, 0) == 0xf0,
          "altitude 15 base");
    CHECK(edit_tile_base_id(0x08, 0x08, false, 1) == 16 + 10,
          "altitude 1 + shore");
    CHECK(edit_tile_wall_id(false, 15) == 4, "flat wall tile");
    CHECK(edit_tile_wall_id(true, 0) == 0x270, "tall wall 0");
    CHECK(edit_tile_wall_id(true, 5) == 0x270, "tall wall 5");
    CHECK(edit_tile_wall_id(true, 15) == 0x277, "tall wall 15");
    CHECK(edit_tile_wall_id(true, 12) == 0x276, "tall wall 12");
    CHECK(edit_tile_dozer_id(0) == 0x223, "dozer 0");
    CHECK(edit_tile_dozer_id(7) == 0x222, "dozer 7");
    CHECK(edit_tile_dozer_id(8) == -1, "dozer out of range");

    /* Synthetic bank: distinct solid colours per role. */
    TileSet ts;
    TileSet_init(&ts);
    tile_set_clear(&ts);
    ts.bank_loaded = true;
    set_tile(&ts, 0, 12);          /* water */
    set_tile(&ts, 0x230, 3);       /* flat land */
    set_tile(&ts, 0x230 + 11, 3);  /* north shoreline */
    set_tile_pixel(&ts, 0x230 + 11, 0, 15, 12); /* stored bottom */
    set_tile(&ts, 9, 14);          /* bones */
    set_tile(&ts, 1, 5);           /* food */
    set_tile(&ts, 256, 13);        /* animal slot0 part0: clear */
    set_tile_pixel(&ts, 256, 0, 0, 1); /* top-left, top-down */
    set_tile(&ts, 768, 13);        /* plant slot0 part0 */
    set_tile_pixel(&ts, 768, 1, 0, 2);

    enum { COLS = 4, ROWS = 4 };
    uint8_t cell_lo[COLS * ROWS] = {0};
    uint8_t pres[COLS * ROWS] = {0};
    uint8_t animal[COLS * ROWS] = {0};
    uint8_t plant[COLS * ROWS] = {0};
    EditLayers layers;
    EditLayers_init(&layers);
    layers.cell_lo.data = cell_lo;
    layers.cell_lo.size = sizeof cell_lo;
    layers.pres.data = pres;
    layers.pres.size = sizeof pres;
    layers.animal_cell.data = animal;
    layers.animal_cell.size = sizeof animal;
    layers.plant_cell.data = plant;
    layers.plant_cell.size = sizeof plant;
    layers.cols = COLS;
    layers.rows = ROWS;
    layers.tiles = &ts;
    layers.hill_on = layers.water_on = layers.bio_on = -1;
    layers.rocks_on = layers.food_on = layers.mutagen_on = -1;
    layers.poison_on = -1;
    layers.animal_active[0] = true;
    layers.plant_active[0] = true;

    Framebuffer fb;
    Framebuffer_init(&fb, COLS * 16, ROWS * 16, 8);
    /* (1,1) animal over land; (2,1) plant; (3,1) bones+animal
     * (bones win); (1,2) food; (2,2) wet; (1,3) land south of
     * wet (2,2)? north neighbour of (2,3) is wet. */
    animal[1 * COLS + 1] = 0x80;
    plant[1 * COLS + 2] = 0x80;
    pres[1 * COLS + 3] = 5;
    animal[1 * COLS + 3] = 0x80;
    pres[2 * COLS + 1] = 2;
    cell_lo[2 * COLS + 2] = 0x40;
    int drawn = draw_edit_tiles(&fb, RectI_make(0, 0, 63, 63),
                                0, 0, &layers, NULL, NULL);
    CHECK(drawn == 16, "16 cells drawn, got %d", drawn);
    CHECK(px(&fb, 16, 16) == 1,
          "animal tile top-left unflipped");
    CHECK(px(&fb, 17, 16) == 3,
          "animal transparent shows land");
    CHECK(px(&fb, 2 * 16 + 1, 16) == 2,
          "plant tile pixel");
    CHECK(px(&fb, 3 * 16, 16) == 14,
          "bones suppress animal");
    CHECK(px(&fb, 16, 2 * 16) == 5, "food tile");
    CHECK(px(&fb, 2 * 16, 2 * 16) == 12,
          "wet tile 0");
    /* (2,3): north neighbour wet -> shoreline tile, stored
     * bottom row is visual bottom: pixel (0,15) of tile. */
    CHECK(px(&fb, 2 * 16, 3 * 16) == 12,
          "shoreline bank art flipped: north water on top");
    CHECK(px(&fb, 2 * 16, 3 * 16 + 15) == 3,
          "shoreline bottom is land");

    /* Bio gate off (0): animal suppressed, bones word-AND
     * gate also off; food still shows. */
    layers.bio_on = 0;
    draw_edit_tiles(&fb, RectI_make(0, 0, 63, 63), 0, 0,
                    &layers, NULL, NULL);
    CHECK(px(&fb, 16, 16) == 3,
          "bio off hides animal");
    CHECK(px(&fb, 3 * 16, 16) == 3,
          "bio off hides bones");
    layers.bio_on = -1;

    /* Checker: temp on, parity-differ cell (1,0) top-left
     * 8x8 painted, (0,0) parity-match untouched. */
    layers.temp_on = -1;
    layers.shifted_temp = 0;
    cell_lo[0 * COLS + 1] = 0x38; /* temp bits 7 -> value 7 */
    draw_edit_tiles(&fb, RectI_make(0, 0, 63, 63), 0, 0,
                    &layers, NULL, NULL);
    /* tempHi[7]=0x11: px even -> 1, px odd -> 1. */
    CHECK(px(&fb, 16, 0) == 1, "temp checker");
    CHECK(px(&fb, 0, 0) == 3,
          "parity-match cell no temp checker");
    layers.temp_on = 0;
    cell_lo[0 * COLS + 1] = 0;

    /* Fallback without bank: solid colours return. */
    layers.tiles = NULL;
    draw_edit_tiles(&fb, RectI_make(0, 0, 63, 63), 0, 0,
                    &layers, NULL, NULL);
    CHECK(px(&fb, 0, 0) == 2, "fallback land");
    CHECK(px(&fb, 2 * 16, 2 * 16) == 4,
          "fallback water");

    Framebuffer_free(&fb);
    TileSet_free(&ts);
    printf("session60_edit_tiles: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
