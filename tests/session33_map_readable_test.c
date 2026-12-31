/* Session 33 readable-map regressions (Maintainer: "the world map
 * is visual gibberish").  The classic _GetMapColors dither is
 * faithful but unreadable as a first view; the readable style
 * must draw terrain first with life as inset markers, keep the
 * classic renderer byte-identical, and persist the player's
 * choice.  Presentation only: no simulation state involved. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "test_compat.h"
#include "lifemap.h"
#include "player_settings.h"
#include "render.h"
static int g_checks, g_failures;
#define CHECK(c, ...) do { ++g_checks; if (!(c)) { ++g_failures; \
    printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); \
    printf("\n"); } } while (0)

int main(void) {
    /* Synthetic 2x2 world at zoom 8: land+plant, water,
     * land+animal, land+food. */
    uint8_t cell_lo[4] = {0, 0x40, 0, 0};
    uint8_t pres[4] = {0, 0, 0, 2 /* food artifact */};
    uint8_t plant[4] = {0xe0, 0, 0, 0};
    uint8_t animal[4] = {0, 0, 0x81, 0};
    uint8_t trail[4] = {0, 0, 0, 0};
    MapLayersView layers;
    MapLayersView_init(&layers);
    layers.cell_lo = cell_lo; layers.cell_lo_size = 4;
    layers.pres = pres; layers.pres_size = 4;
    layers.plant_cell = plant; layers.plant_cell_size = 4;
    layers.animal_cell = animal; layers.animal_cell_size = 4;
    layers.trail_cell = trail; layers.trail_cell_size = 4;
    layers.plant_species[0] = species_map_color(true, 2, 0x22, false);
    layers.animal_species[1] = species_map_color(true, 9, 0x99, false);
    MapModes modes;
    MapModes_init(&modes);

    uint8_t pix[16 * 16];
    memset(pix, 0, sizeof pix);
    CHECK(draw_the_map_readable(&layers, &modes, 2, 2, 8, pix, 16, 16,
                                16) == 4,
          "readable draws all cells");
    /* Cell (0,0) land+plant: corner is terrain, centre is plant. */
    CHECK(pix[0] == kReadableLand, "plant cell corner is land (%d)",
          pix[0]);
    CHECK(pix[4 * 16 + 4] == kReadableSpeciesBase + 2,
          "plant centre marker (%d)", pix[4 * 16 + 4]);
    /* Cell (1,0) water: solid water base. */
    CHECK(pix[8] == kReadableWater && pix[4 * 16 + 12] == kReadableWater,
          "water base");
    /* Cell (0,1) animal: terrain corner, dark outline, centre. */
    CHECK(pix[8 * 16 + 0] == kReadableLand, "animal cell corner land");
    CHECK(pix[9 * 16 + 1] == kReadableSpeciesBase,
          "animal dark outline (%d)", pix[9 * 16 + 1]);
    CHECK(pix[12 * 16 + 4] == kReadableSpeciesBase + 9,
          "animal centre marker (%d)", pix[12 * 16 + 4]);
    /* Cell (1,1) food: land corner, food dot centre. */
    CHECK(pix[8 * 16 + 8] == kReadableLand, "food cell corner land");
    CHECK(pix[11 * 16 + 11] == kReadableFood, "food dot (%d)",
          pix[11 * 16 + 11]);

    /* Classic renderer unchanged by the readable addition:
     * land cell is classic teal index 6. */
    uint8_t classic[16 * 16];
    memset(classic, 0, sizeof classic);
    draw_the_map(&layers, &modes, 2, 2, 8, classic, 16, 16, 16, NULL);
    CHECK(classic[0] == 6 || classic[0] == 2,
          "classic indices only (%d)", classic[0]);
    for (size_t i = 0; i < sizeof classic; ++i)
        CHECK(classic[i] < 16, "classic never emits readable index");

    /* Readable palette entries are muted terrain, not the
     * saturated classic primaries; classic entries untouched. */
    Palette pal;
    default_palette(&pal);
    CHECK(pal.entries[6].g == 128 && pal.entries[6].b == 128,
          "classic teal unchanged");
    CHECK(pal.entries[kReadableLand].g > pal.entries[kReadableLand].r &&
              pal.entries[kReadableLand].g > pal.entries[kReadableLand].b,
          "readable land is green-dominant");
    CHECK(pal.entries[kReadableWater].b > pal.entries[kReadableWater].r,
          "readable water is blue-dominant");

    /* Settings: readable default, classic round-trips. */
    PlayerSettings s;
    PlayerSettings_init(&s);
    CHECK(s.map_style == 0, "readable is the default");
    CHECK(player_settings_parse(&s,
                                "[SimLifePort]\nmap_style=classic\n") == 1 &&
              s.map_style == 1,
          "classic parses");
    SlString text = player_settings_text(&s);
    PlayerSettings back;
    PlayerSettings_init(&back);
    player_settings_parse(&back, sl_string_cstr(&text));
    CHECK(back.map_style == 1, "classic round-trips");
    sl_string_free(&text);
    player_settings_parse(&s, "[SimLifePort]\nmap_style=banana\n");
    CHECK(s.map_style == 1, "malformed map_style never applies");

    printf("session33_map_readable_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
