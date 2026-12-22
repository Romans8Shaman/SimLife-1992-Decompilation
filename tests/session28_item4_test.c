/* Session 28 item 4: original-evidence sweep regressions.
 * gDefs load, scenario resource load (synthetic + disc),
 * help-text popup routing, SpeciesLab part picture ids,
 * NE icon decode (disc).  argv[1] = disc dir (optional). */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_compat.h"
#include "c_util.h"
#include "main_loop.h"
#include "sim_state.h"
#include "sound.h"
#include "shim/win16_shim.h"
#include "ui_panels.h"
#include "world.h"

static int checks, failures;
#define CHECK(cond, ...) do { ++checks; if (!(cond)) { \
    ++failures; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

static void test_gdefs(void) {
    World w;
    World_init(&w);
    uint8_t payload[112];
    memset(payload, 0, sizeof payload);
    memcpy(payload, "SMLSDEFS", 8);
    /* BE u32 at payload+4+26, BE u16 at payload+4+46. */
    payload[4 + 26] = 0x12; payload[4 + 27] = 0x34;
    payload[4 + 28] = 0x56; payload[4 + 29] = 0x78;
    payload[4 + 46] = 0xab; payload[4 + 47] = 0xcd;
    CHECK(World_load_gdefs(&w, sl_const_byte_span(payload,
                                                  sizeof payload)),
          "gdefs load");
    /* word index 26/2=13..14 little-endian after swap. */
    CHECK((uint16_t)w.state.gDefsWords[13] == 0x5678 &&
          (uint16_t)w.state.gDefsWords[14] == 0x1234,
          "gdefs u32 swap %04x %04x", w.state.gDefsWords[13],
          w.state.gDefsWords[14]);
    CHECK((uint16_t)w.state.gDefsWords[23] == 0xabcd,
          "gdefs u16 swap %04x", w.state.gDefsWords[23]);
    CHECK(!World_load_gdefs(&w, sl_const_byte_span(payload, 40)),
          "gdefs short rejected");
    World_free(&w);
}

/* Synthetic scenario provider. */
typedef struct { bool fail_species; } Synth;
static uint8_t kParams[84];
static uint8_t kList[10];
static uint8_t kAnimal[36];
static uint8_t kPlant[12];
static const char kAnimalName[] = "Test_Animal";
static const char kPlantName[] = "Test_Plant";
static bool synth_provider(void *ctx, int type, int index,
                           SlConstByteSpan *out) {
    Synth *s = (Synth *)ctx;
    (void)index;
    switch (type) {
        case 30: *out = sl_const_byte_span(kParams, sizeof kParams);
                 return true;
        case 31: *out = sl_const_byte_span(kList, sizeof kList);
                 return true;
        case 32: if (s->fail_species) return false;
                 *out = sl_const_byte_span(kAnimal, sizeof kAnimal);
                 return true;
        case 33: *out = sl_const_byte_span(kPlant, sizeof kPlant);
                 return true;
        case 160: *out = sl_const_byte_span(
                      (const uint8_t *)kAnimalName,
                      sizeof kAnimalName - 1); return true;
        case 161: *out = sl_const_byte_span(
                      (const uint8_t *)kPlantName,
                      sizeof kPlantName - 1); return true;
        default: return false;
    }
}
static void be16(uint8_t *p, int v) {
    p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v;
}
static void test_scenario_synth(void) {
    memset(kParams, 0, sizeof kParams);
    be16(kParams + 0, 7);   /* toxin exp */
    be16(kParams + 54, 33); /* seasonal pct */
    be16(kParams + 72, 9);  /* walls pct */
    kParams[38] = 5;        /* animal food exp */
    be16(kList + 0, 1); be16(kList + 2, 10000);
    be16(kList + 4, 1); be16(kList + 6, 10000);
    be16(kList + 8, 0);
    memset(kAnimal, 0, sizeof kAnimal);
    for (int i = 0; i < 10; ++i) kAnimal[i] = (uint8_t)(i + 1);
    kAnimal[34] = 3; /* radiation */
    kAnimal[35] = 4; /* speciation */
    memset(kPlant, 0, sizeof kPlant);
    for (int i = 0; i < 10; ++i) kPlant[i] = (uint8_t)(20 + i);
    kPlant[10] = 1; kPlant[11] = 2;

    World w;
    World_init(&w);
    SlString err; sl_string_init(&err);
    CHECK(make_empty_world(32, 32, &w, &err, NULL),
          "empty world: %s", sl_string_cstr(&err));
    sl_string_free(&err);
    Synth s = {false};
    CHECK(World_load_scenario(&w, 0, synth_provider, &s),
          "synthetic scenario load");
    CHECK(w.state.gToxinHealthCostExp == 7, "toxin param %d",
          w.state.gToxinHealthCostExp);
    CHECK(w.state.gSeasonalPct == 33, "seasonal param %d",
          w.state.gSeasonalPct);
    CHECK(w.state.gWallsPct == 9, "walls param %d",
          w.state.gWallsPct);
    CHECK(w.state.gAnimalFoodValueExp == 5, "food param %d",
          w.state.gAnimalFoodValueExp);
    CHECK(w.animal_records.size == 1 && w.plant_records.size == 1,
          "species counts %zu/%zu", w.animal_records.size,
          w.plant_records.size);
    if (w.animal_records.size == 1)
        CHECK(strcmp(sl_string_cstr(&w.animal_records.data[0].name),
                     "Test Animal") == 0,
              "animal name underscore->space: %s",
              sl_string_cstr(&w.animal_records.data[0].name));
    /* Invalid record leaves world unchanged. */
    Synth bad = {true};
    CHECK(!World_load_scenario(&w, 0, synth_provider, &bad),
          "missing species record rejected");
    CHECK(w.animal_records.size == 1,
          "world unchanged after failed scenario");
    CHECK(!World_load_scenario(&w, 8, synth_provider, &s),
          "scenario 8 rejected");
    World_free(&w);
}

static void test_help_text(void) {
    MainLoop loop;
    SimState sim;
    MemorySink sink;
    MainLoopHooks hooks;
    memset(&loop, 0, sizeof loop);
    SimState_init(&sim);
    MemorySink_init(&sink, 22050, 1);
    MainLoopHooks_init(&hooks);
    MainLoop_init(&loop, &sim, MemorySink_as_sink(&sink), &hooks);
    CHECK(!MainLoop_help_text_open(&loop), "help text closed");
    MainLoop_show_help_text(&loop, 0x46f);
    CHECK(MainLoop_help_text_open(&loop), "help text open");
    CHECK(loop.help_text.code == 0x46f, "help text code");
    MainLoop_dismiss_help_text(&loop);
    CHECK(!MainLoop_help_text_open(&loop), "help text dismissed");
    MainLoop_free(&loop);
    MemorySink_free(&sink);
}

static void test_part_pictures(void) {
    CHECK(species_part_picture_id(false, 0, 5) == 2005, "animal top");
    CHECK(species_part_picture_id(false, 1, 5) == 3005, "animal mid");
    CHECK(species_part_picture_id(false, 2, 5) == 4005, "animal bot");
    CHECK(species_part_picture_id(true, 0, 5) == 5005, "plant top");
    CHECK(species_part_picture_id(true, 2, 5) == 7005, "plant bot");
    CHECK(species_part_picture_id(false, 3, 5) == -1, "bad part");
}

/* Disc WINGALF provider (test-local parse; no assets kept). */
typedef struct {
    SlBytes dat, ndx;
    int count;
} DiscArchive;
static bool disc_provider(void *ctx, int type, int index,
                          SlConstByteSpan *out) {
    DiscArchive *a = (DiscArchive *)ctx;
    for (int i = 0; i < a->count; ++i) {
        const uint8_t *e = a->ndx.data + 20 + (size_t)i * 8;
        uint32_t off = (uint32_t)e[0] | ((uint32_t)e[1] << 8) |
                       ((uint32_t)e[2] << 16) |
                       ((uint32_t)e[3] << 24);
        int idx = e[4] | (e[5] << 8);
        if (e[6] != type || idx != index) continue;
        size_t base = 14 + off;
        if (base + 10 > a->dat.size) return false;
        int size = a->dat.data[base + 6] |
                   (a->dat.data[base + 7] << 8);
        if (base + 10 + (size_t)size > a->dat.size) return false;
        *out = sl_const_byte_span(a->dat.data + base + 10,
                                  (size_t)size);
        return true;
    }
    return false;
}
static void test_disc(const char *disc) {
    if (!disc) return;
    char path[1024];
    DiscArchive a;
    sl_bytes_init(&a.dat);
    sl_bytes_init(&a.ndx);
    snprintf(path, sizeof path, "%s/SIMLIFE/WINGALF.DAT", disc);
    bool ok = sl_read_file(path, &a.dat);
    snprintf(path, sizeof path, "%s/SIMLIFE/WINGALF.NDX", disc);
    ok = ok && sl_read_file(path, &a.ndx);
    if (!ok) {
        printf("note: no WINGALF under %s, disc checks skipped\n",
               disc);
        sl_bytes_free(&a.dat);
        sl_bytes_free(&a.ndx);
        return;
    }
    a.count = (int)(a.ndx.data[0] | (a.ndx.data[1] << 8) |
                    (a.ndx.data[2] << 16) |
                    ((uint32_t)a.ndx.data[3] << 24));
    CHECK(a.count == 1336, "WINGALF record count %d", a.count);

    World w;
    World_init(&w);
    SlString err; sl_string_init(&err);
    CHECK(make_empty_world(64, 64, &w, &err, NULL),
          "empty disc world: %s", sl_string_cstr(&err));
    sl_string_free(&err);
    SlConstByteSpan payload;
    CHECK(disc_provider(&a, 9, 10001, &payload) &&
          World_load_gdefs(&w, payload), "disc gDefs load");
    int nonzero = 0;
    for (int i = 0; i < 64; ++i)
        if (w.state.gDefsWords[i]) ++nonzero;
    CHECK(nonzero > 20, "disc gDefs populated (%d words)", nonzero);

    for (int sc = 0; sc < 8; ++sc) {
        CHECK(World_load_scenario(&w, sc, disc_provider, &a),
              "disc scenario %d loads", sc);
        printf("scenario %d: %zu animals, %zu plants\n", sc,
               w.animal_records.size, w.plant_records.size);
        if (sc == 5)
            CHECK(w.animal_records.size == 0 &&
                  w.plant_records.size == 0,
                  "scenario 5 empty species list");
        else
            CHECK(w.animal_records.size + w.plant_records.size > 0,
                  "scenario %d has species", sc);
    }
    World_free(&w);

    snprintf(path, sizeof path, "%s/SIMLIFE/SIMLIFEW.EXE", disc);
    SlBytes exe;
    sl_bytes_init(&exe);
    if (sl_read_file(path, &exe)) {
        static const char *names[] = {"SIMLIFE", "HELIX0",
                                      "HELIX1", "HELIX2"};
        for (int i = 0; i < 4; ++i) {
            uint8_t rgba[32 * 32 * 4];
            CHECK(shim_icon_from_ne(
                      shim_byte_span(exe.data, exe.size), names[i],
                      rgba),
                  "decode icon %s", names[i]);
            int opaque = 0;
            for (int px = 0; px < 32 * 32; ++px)
                if (rgba[px * 4 + 3]) ++opaque;
            CHECK(opaque > 0, "icon %s has opaque pixels", names[i]);
        }
        uint8_t rgba[32 * 32 * 4];
        CHECK(!shim_icon_from_ne(shim_byte_span(exe.data, exe.size),
                                 "NOSUCHICON", rgba),
              "missing icon rejected");
    }
    sl_bytes_free(&exe);
    sl_bytes_free(&a.dat);
    sl_bytes_free(&a.ndx);
}

int main(int argc, char **argv) {
    test_gdefs();
    test_scenario_synth();
    test_help_text();
    test_part_pictures();
    test_disc(argc > 1 ? argv[1] : NULL);
    printf("session28_item4_test: %d checks, %d failures\n",
           checks, failures);
    return failures ? 1 : 0;
}
