/* Session 12 slice B tests: World storage integration for the
 * default initialize/free species hooks (world.c), scramble
 * randomize/populate on World storage, tile-bank/record icon
 * sync, census buffer lifetime, presentation/counter
 * persistence.  Synthetic checks always run; argv[1] =
 * user-supplied SIMLIFE disc dir enables BREMSBIZ checks
 * (64-tick checksum identity, initialize/tick/save/reload,
 * free/reuse, scramble determinism).  Static-verified only;
 * nothing here is oracle-verified. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "daily.h"
#include "world.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...)                                       \
    do {                                                       \
        ++g_checks;                                            \
        if (!(cond)) {                                         \
            ++g_failures;                                      \
            printf("FAIL %s:%d ", __FILE__, __LINE__);         \
            printf(__VA_ARGS__);                               \
            printf("\n");                                      \
        }                                                      \
    } while (0)

static uint32_t proto_dword(const uint8_t *p, size_t off) {
    return (uint32_t)p[off] | ((uint32_t)p[off + 1] << 8) |
           ((uint32_t)p[off + 2] << 16) |
           ((uint32_t)p[off + 3] << 24);
}
static uint16_t proto_word(const uint8_t *p, size_t off) {
    return (uint16_t)(p[off] | (p[off + 1] << 8));
}
static size_t live_members_of(const World *w, bool is_animal,
                              int16_t index) {
    const U16Vec *species_of =
        is_animal ? &w->animal_member_species
                  : &w->plant_member_species;
    const SlBytes *model =
        is_animal ? &w->animal_member_model : &w->plant_member_model;
    size_t n = 0, i;
    for (i = 0; i < species_of->size; ++i)
        if (species_of->data[i] == (uint16_t)index &&
            (model->data[i * 0x26 + 8] & 1))
            ++n;
    return n;
}
static size_t cell_layer_species(const World *w, bool is_animal,
                                 int16_t index) {
    const SlBytes *layer =
        World_layer_const(w, is_animal ? kAnimalCell : kPlantCell);
    size_t n = 0, i;
    for (i = 0; i < layer->size; ++i)
        if ((layer->data[i] & 0x80) &&
            (layer->data[i] & 0x1f) == index)
            ++n;
    return n;
}
static bool make_world(World *w, int32_t seed) {
    LoadOptions options;
    SlString error;
    bool ok;
    LoadOptions_init(&options);
    options.seed.has = true;
    options.seed.value = seed;
    sl_string_init(&error);
    World_init(w);
    ok = make_empty_world(32, 64, w, &error, &options);
    if (!ok)
        printf("make_empty_world: %s\n", sl_string_cstr(&error));
    sl_string_free(&error);
    return ok;
}
/* 1024-tile bank: magenta everywhere, library icons filled with
 * a per-id colour, animal slot 0 part 0 mostly colour 4 with
 * asymmetric markers, plant slot 0 part 2 all colour 2. */
static uint8_t *make_bank(void) {
    uint8_t *bank = (uint8_t *)malloc(1024 * 128);
    int id;
    memset(bank, 0xdd, 1024 * 128);
    /* Partial fills: a full single-colour tile wraps the
     * original signed-byte common-colour count to 0. */
    for (id = 0; id < 64; ++id) {
        uint8_t c = (uint8_t)((id % 15) + 1);
        memset(bank + (384 + 2 * id) * 128, (c << 4) | c, 40);
        memset(bank + (385 + 2 * id) * 128, (c << 4) | c, 40);
    }
    for (id = 0; id < 32; ++id) {
        uint8_t c = (uint8_t)((id % 15) + 1);
        int part;
        for (part = 0; part < 4; ++part)
            memset(bank + (896 + 4 * id + part) * 128,
                   (c << 4) | c, 40);
    }
    memset(bank + 256 * 128, 0x44, 40);       /* zoo slot 0 part 0 */
    bank[256 * 128] = 0x41;
    bank[256 * 128 + 7] = 0x14;
    memset(bank + (768 + 2) * 128, 0x22, 40); /* leaf slot 0 part 2 */
    return bank;
}

/* ---- initialize on synthetic world ---------------------------- */
static void check_initialize(void) {
    uint8_t *bank = make_bank();
    World w, w2;
    uint8_t *plant, *animal;
    uint64_t before;
    int row, i;
    CHECK(make_world(&w, 1234), "synthetic world");
    CHECK(World_set_species_tile_bank(&w, bank, 1024),
          "set tile bank");
    CHECK(!World_set_species_tile_bank(&w, NULL, 4),
          "tile bank NULL with tiles rejected");
    CHECK(!World_set_species_tile_bank(&w, bank, -1),
          "tile bank negative tiles rejected");
    plant = World_initialize_species(&w, false, 0, "TestPlant");
    animal = World_initialize_species(&w, true, 0, "TestAnimal");
    CHECK(plant && animal, "initialize append slots");
    if (!plant || !animal) {
        World_free(&w);
        free(bank);
        return;
    }
    CHECK(plant == w.leaf_protos.data[0].bytes &&
              animal == w.zoo_protos.data[0].bytes,
          "protos are World storage");
    CHECK(w.leaf_protos.size == 1 && w.zoo_protos.size == 1 &&
              w.plant_records.size == 1 &&
              w.animal_records.size == 1,
          "proto/record alignment");
    CHECK(w.leaf_proto_inner.size == 58 &&
              w.zoo_proto_inner.size == 58,
          "proto inner alignment");
    CHECK(w.state.gNumPlantSpecies == 1 &&
              w.state.gNumAnimalSpecies == 1,
          "append bumps species counts");
    CHECK(plant[1000] == 0 && animal[1000] == 0, "index bytes");
    CHECK(proto_word(plant, 0x3e6) == 0xc0 * 4 &&
              proto_word(animal, 0x3e6) == 0x40 * 4,
          "icon tile bases");
    CHECK(proto_word(plant, 0x3e4) == 1 &&
              proto_word(animal, 0x3e4) == 1,
          "generation 1");
    CHECK(strcmp((const char *)plant + 0xc, "TestPlant") == 0 &&
              strcmp((const char *)animal + 0xc, "TestAnimal") == 0,
          "names in protos");
    CHECK(plant[0x31] == 0x3f && plant[0x3ed] == 0x1f &&
              plant[0x3ec] == 0x7f,
          "initialize thresholds");
    CHECK(proto_dword(plant, 4) == 0 && proto_dword(animal, 4) == 0,
          "populations zero");
    CHECK(plant[0x3ea] == 2 && plant[0x3eb] == 0x22,
          "plant common colour from bank part 2 (%u)",
          plant[0x3ea]);
    CHECK(animal[0x3ea] == 4, "animal common colour (%u)",
          animal[0x3ea]);
    /* Animal flip part 1 is the horizontal flip of part 0. */
    {
        const uint8_t *src = w.species_tile_bank.data + 256 * 128;
        const uint8_t *flip = w.species_tile_bank.data + 257 * 128;
        bool ok = true;
        for (row = 0; row < 16 && ok; ++row)
            for (i = 0; i < 8; ++i) {
                uint8_t b = src[row * 8 + (7 - i)];
                uint8_t want =
                    (uint8_t)(((b & 0x0f) << 4) | (b >> 4));
                if (flip[row * 8 + i] != want) ok = false;
            }
        CHECK(ok, "animal flip tile regenerated in World bank");
    }
    /* Census buffers allocated in World registry (stats on by
     * default) and resolve by World proto pointer. */
    CHECK(w.state.gAllStatsOn != 0, "stats on by default");
    CHECK(w.census_buffers.leaf[0] && w.census_buffers.zoo[0],
          "census buffers allocated on initialize");
    CHECK(w.census_buffers.leaf_proto[0] == plant &&
              w.census_buffers.zoo_proto[0] == animal,
          "census registry proto pointers are World protos");
    /* Save records synced from protos + bank icons. */
    CHECK(w.plant_records.data[0].raw.size == 680 &&
              w.animal_records.data[0].raw.size == 384,
          "record sizes");
    CHECK(strcmp(sl_string_cstr(&w.plant_records.data[0].name),
                 "TestPlant") == 0,
          "record name synced");
    CHECK(w.plant_records.data[0].color_icons.size == 512 &&
              w.plant_records.data[0].color_icons
                      .data[2 * 128 + 15 * 8] == 0x22 &&
              w.plant_records.data[0].mono_icons
                      .data[2 * 32 + 30] == 0xff,
          "plant record icons synced from bank (row-reversed)");
    CHECK(w.animal_records.data[0].color_icons.size == 256 &&
              w.animal_records.data[0].color_icons.data[0] ==
                  w.species_tile_bank.data[256 * 128 + 15 * 8],
          "animal record icon row-reversed from bank");
    /* Gap / out-of-range indices rejected without state change. */
    before = World_checksum(&w);
    CHECK(World_initialize_species(&w, false, 5, "Gap") == NULL,
          "gap index rejected");
    CHECK(World_initialize_species(&w, true, 32, "Big") == NULL,
          "index 32 rejected");
    CHECK(World_initialize_species(&w, true, -1, "Neg") == NULL,
          "negative index rejected");
    CHECK(World_checksum(&w) == before,
          "rejected initialize leaves state unchanged");
    CHECK(World_free_one_species(&w, true, 7) == -1,
          "free bad index -1");
    CHECK(World_free_one_species(&w, true, 0) == 0,
          "free pop-0 species is a no-op");
    /* Determinism: same seed + bank + calls, same checksum. */
    CHECK(make_world(&w2, 1234), "second synthetic world");
    World_set_species_tile_bank(&w2, bank, 1024);
    World_initialize_species(&w2, false, 0, "TestPlant");
    World_initialize_species(&w2, true, 0, "TestAnimal");
    CHECK(World_checksum(&w2) == before,
          "initialize deterministic 0x%016llx vs 0x%016llx",
          (unsigned long long)World_checksum(&w2),
          (unsigned long long)before);
    /* Copy: deep bank, same checksum; original freed first. */
    {
        World copy;
        World_init(&copy);
        World_copy(&copy, &w2);
        CHECK(World_checksum(&copy) == before, "copy checksum");
        CHECK(copy.species_tile_bank.data &&
                  copy.species_tile_bank.data !=
                      w2.species_tile_bank.data &&
                  memcmp(copy.species_tile_bank.data,
                         w2.species_tile_bank.data,
                         w2.species_tile_bank.size) == 0,
              "copy deep-copies tile bank");
        CHECK(copy.census_buffers.leaf_proto[0] ==
                  copy.leaf_protos.data[0].bytes,
              "copy remaps census proto pointer");
        World_free(&w2);
        World_run_ticks(&copy, 4);
        World_free(&copy);
    }
    World_run_ticks(&w, 8);
    World_free(&w);
    free(bank);
}

/* ---- scramble / free / reuse on synthetic world --------------- */
static void setup_scramble_world(World *w, const uint8_t *bank) {
    make_world(w, 777);
    World_set_species_tile_bank(w, bank, 1024);
    w->state.gMarchingMutantNum = 4;
    w->state.gDoPlantMutants = 1;
    w->state.gDoAnimalMutants = 1;
    /* Unknown world size leaves the populate count stale, as in
     * the original; cap it small for the test. */
    w->state.gWorldSize = 2;
    w->state.gPopulatePlaceNumber = 3;
    w->state.gLastError = 0;
    w->state.gSelectedOrgot = -1;
}
static void check_scramble_free_reuse(void) {
    uint8_t *bank = make_bank();
    World w, w2;
    int16_t animal_index = -1, plant_index = -1;
    int16_t i;
    int32_t killed;
    size_t alive_before;
    int32_t songs_before;
    setup_scramble_world(&w, bank);
    World_scramble_extinct_species(&w);
    CHECK(w.leaf_protos.size == 4 && w.zoo_protos.size == 4,
          "scramble appends to marching limit (%zu/%zu)",
          w.leaf_protos.size, w.zoo_protos.size);
    CHECK(w.plant_records.size == 4 && w.animal_records.size == 4,
          "scramble records aligned");
    CHECK(w.state.gNumPlantSpecies == 4 &&
              w.state.gNumAnimalSpecies == 4,
          "scramble species counts");
    CHECK(World_plant_alive(&w) > 0 && World_animal_alive(&w) > 0,
          "scramble populates (%zu plants, %zu animals)",
          World_plant_alive(&w), World_animal_alive(&w));
    CHECK(w.leaf_mutant_num == 4 && w.meat_mutant_num == 4,
          "mutant counters persist in World (%d/%d)",
          (int)w.leaf_mutant_num, (int)w.meat_mutant_num);
    CHECK(w.presentation.service_songs > 0,
          "presentation log persists (%d service songs)",
          (int)w.presentation.service_songs);
    for (i = 0; i < 4; ++i) {
        CHECK(w.leaf_protos.data[i].bytes[0x3f3] != 0xff &&
                  w.zoo_protos.data[i].bytes[0x3f3] != 0xff,
              "randomize icon ids slot %d", i);
        CHECK(w.census_buffers.leaf[i] && w.census_buffers.zoo[i],
              "scramble census buffers slot %d", i);
    }
    /* Determinism across identical worlds, including ticks. */
    setup_scramble_world(&w2, bank);
    World_scramble_extinct_species(&w2);
    CHECK(World_checksum(&w2) == World_checksum(&w),
          "scramble deterministic");
    World_run_ticks(&w, 64);
    World_run_ticks(&w2, 64);
    CHECK(World_checksum(&w2) == World_checksum(&w),
          "post-scramble ticks deterministic");
    World_free(&w2);
    World_free(&w);

    /* Free/reuse on a fresh scramble (the ticked synthetic
     * animals starve on empty terrain). */
    setup_scramble_world(&w, bank);
    World_scramble_extinct_species(&w);
    /* Free a live animal species, then reuse its slot. */
    for (i = 0; i < (int16_t)w.zoo_protos.size; ++i)
        if (proto_dword(w.zoo_protos.data[i].bytes, 4) > 0 &&
            live_members_of(&w, true, i) > 0) {
            animal_index = i;
            break;
        }
    CHECK(animal_index >= 0, "live animal species to free");
    if (animal_index >= 0) {
        alive_before = World_animal_alive(&w);
        songs_before = w.presentation.service_songs;
        killed = World_free_one_species(&w, true, animal_index);
        CHECK(killed > 0, "free kills members (%d)", (int)killed);
        CHECK(live_members_of(&w, true, animal_index) == 0,
              "no live members after free");
        CHECK(cell_layer_species(&w, true, animal_index) == 0,
              "animal cells cleared after free");
        CHECK(proto_dword(w.zoo_protos.data[animal_index].bytes,
                          8) == 0 &&
                  proto_dword(w.zoo_protos.data[animal_index].bytes,
                              0x1c) == 0,
              "free zeroes proto fields");
        CHECK(w.census_buffers.zoo[animal_index] == NULL,
              "free releases census buffer");
        CHECK(w.zoo_protos.size == 4 &&
                  w.state.gNumAnimalSpecies == 4,
              "free retains slot and count");
        CHECK(World_animal_alive(&w) < alive_before,
              "animal population drops");
        CHECK(w.presentation.service_songs > songs_before,
              "free service-song presentation recorded");
        CHECK(World_free_one_species(&w, true, animal_index) == 0,
              "second free is pop-0 no-op");
        {
            uint8_t *proto = World_initialize_species(
                &w, true, animal_index, "ReusedA");
            CHECK(proto != NULL &&
                      strcmp((const char *)proto + 0xc,
                             "ReusedA") == 0,
                  "reuse freed slot");
            CHECK(proto && proto_dword(proto, 4) == 0,
                  "reused slot population zero");
            CHECK(w.census_buffers.zoo[animal_index] != NULL,
                  "reuse reallocates census buffer");
            CHECK(w.zoo_protos.size == 4 &&
                      w.state.gNumAnimalSpecies == 4,
                  "reuse keeps size and count");
            CHECK(strcmp(sl_string_cstr(
                             &w.animal_records.data[animal_index]
                                  .name),
                         "ReusedA") == 0,
                  "reuse syncs record");
        }
    }
    /* Initialize directly over a live plant species kills its
     * members (reuse path without an explicit free). */
    for (i = 0; i < (int16_t)w.leaf_protos.size; ++i)
        if (live_members_of(&w, false, i) > 0) {
            plant_index = i;
            break;
        }
    CHECK(plant_index >= 0, "live plant species to reinitialize");
    if (plant_index >= 0) {
        uint8_t *proto = World_initialize_species(
            &w, false, plant_index, "ReusedP");
        CHECK(proto != NULL, "reinitialize live plant slot");
        CHECK(live_members_of(&w, false, plant_index) == 0,
              "reinitialize kills live plant members");
        CHECK(cell_layer_species(&w, false, plant_index) == 0,
              "plant cells cleared on reinitialize");
        CHECK(proto && proto_dword(proto, 4) == 0 &&
                  proto_dword(proto, 8) == 0,
              "reinitialized plant pop/seeds zero");
    }
    World_run_ticks(&w, 32);
    World_free(&w);
    free(bank);
}

/* ---- disc checks ---------------------------------------------- */
static bool load_bremsbiz(const char *dir, World *w) {
    char path[1024];
    FILE *probe;
    LoadOptions options;
    SlString error;
    bool ok;
    snprintf(path, sizeof path, "%s/GAMES/BREMSBIZ.LIF", dir);
    probe = fopen(path, "rb");
    if (probe)
        fclose(probe);
    else
        snprintf(path, sizeof path, "%s/SIMLIFE/GAMES/BREMSBIZ.LIF",
                 dir);
    LoadOptions_init(&options);
    sl_string_init(&error);
    World_init(w);
    ok = load_world(path, w, &error, &options);
    if (!ok)
        printf("load BREMSBIZ: %s\n", sl_string_cstr(&error));
    sl_string_free(&error);
    return ok;
}
static void check_disc(const char *dir) {
    World w;
    /* Checksum identity on the untouched path. */
    if (!load_bremsbiz(dir, &w)) {
        CHECK(0, "load BREMSBIZ for identity");
        return;
    }
    /* Data-log sink wiring: daily stats dump reaches the
     * borrowed FILE through the owner (format is the daily
     * default's reconstructed text), with no checksum effect. */
    {
        FILE *tmp = tmpfile();
        CHECK(tmp != NULL, "tmpfile for data log");
        if (tmp) {
            w.data_log_on = true;
            w.data_log_file = tmp;
            w.data_log_options = 0;
            World_run_ticks(&w, 64);
            CHECK(ftell(tmp) > 0, "data log dump written (%ld)",
                  ftell(tmp));
            w.data_log_on = false;
            w.data_log_file = NULL;
            fclose(tmp);
        } else {
            World_run_ticks(&w, 64);
        }
    }
    CHECK(World_checksum(&w) == 0x81bc66b03e2a054dull /* sweep 2: loaded next-ID = count */,
          "BREMSBIZ 64t checksum identity 0x%016llx",
          (unsigned long long)World_checksum(&w));
    CHECK(World_plant_alive(&w) == 587 &&
              World_animal_alive(&w) == 38,
          "BREMSBIZ 64t alive 587/38 (%zu/%zu)",
          World_plant_alive(&w), World_animal_alive(&w));
    World_free(&w);

    /* Initialize new species in the loaded world, tick, save,
     * reload, save again byte-identical. */
    if (!load_bremsbiz(dir, &w)) {
        CHECK(0, "load BREMSBIZ for initialize");
        return;
    }
    {
        size_t plants = w.leaf_protos.size;
        size_t animals = w.zoo_protos.size;
        uint8_t *plant, *animal;
        SlBytes saved, saved2;
        SlString error;
        World reloaded;
        w.state.gAllStatsOn = 1;
        plant = World_initialize_species(&w, false,
                                         (int16_t)plants, "NewPlant");
        animal = World_initialize_species(&w, true,
                                          (int16_t)animals, "NewAnimal");
        CHECK(plant && animal, "initialize in loaded world");
        CHECK(w.leaf_protos.size == plants + 1 &&
                  w.zoo_protos.size == animals + 1 &&
                  w.plant_records.size == plants + 1 &&
                  w.animal_records.size == animals + 1,
              "loaded initialize alignment");
        CHECK(w.state.gNumPlantSpecies == (int16_t)(plants + 1) &&
                  w.state.gNumAnimalSpecies ==
                      (int16_t)(animals + 1),
              "loaded initialize counts");
        CHECK(w.census_buffers.leaf[plants] &&
                  w.census_buffers.zoo[animals],
              "loaded initialize census buffers");
        World_run_ticks(&w, 64);
        sl_bytes_init(&saved);
        sl_bytes_init(&saved2);
        sl_string_init(&error);
        CHECK(World_save_lif(&w, &saved, NULL, &error) &&
                  saved.size > 0,
              "save with initialized species: %s",
              sl_string_cstr(&error));
        World_init(&reloaded);
        CHECK(load_world_from_lif_bytes(&saved, &reloaded, &error,
                                        NULL),
              "reload saved world: %s", sl_string_cstr(&error));
        if (reloaded.leaf_protos.size == plants + 1 &&
            reloaded.zoo_protos.size == animals + 1) {
            const uint8_t *rp =
                reloaded.leaf_protos.data[plants].bytes;
            const uint8_t *ra =
                reloaded.zoo_protos.data[animals].bytes;
            CHECK(strcmp((const char *)rp + 0xc, "NewPlant") == 0 &&
                      strcmp((const char *)ra + 0xc, "NewAnimal") ==
                          0,
                  "reloaded species names");
            CHECK(proto_word(rp, 0x3e6) ==
                          (uint16_t)((plants + 0xc0) * 4) &&
                      proto_word(ra, 0x3e6) ==
                          (uint16_t)((animals + 0x40) * 4),
                  "reloaded tile bases");
            CHECK(rp[0x3ec] == plant[0x3ec] &&
                      ra[0x3ec] == animal[0x3ec] &&
                      rp[0x3f3] == plant[0x3f3],
                  "reloaded threshold/icon bytes");
            CHECK(World_save_lif(&reloaded, &saved2, NULL, &error) &&
                      saved2.size == saved.size &&
                      memcmp(saved2.data, saved.data, saved.size) ==
                          0,
                  "save-reload-save byte-identical");
        } else {
            CHECK(0, "reloaded species counts %zu/%zu",
                  reloaded.leaf_protos.size,
                  reloaded.zoo_protos.size);
        }
        World_free(&reloaded);
        sl_string_free(&error);
        sl_bytes_free(&saved);
        sl_bytes_free(&saved2);
    }
    World_free(&w);

    /* Free/reuse a live species in the loaded world. */
    if (!load_bremsbiz(dir, &w)) {
        CHECK(0, "load BREMSBIZ for free/reuse");
        return;
    }
    {
        int16_t index = -1, i;
        int32_t killed;
        SlBytes saved;
        SlString error;
        World reloaded;
        for (i = 0; i < (int16_t)w.zoo_protos.size; ++i)
            if (proto_dword(w.zoo_protos.data[i].bytes, 4) > 0 &&
                live_members_of(&w, true, i) > 0) {
                index = i;
                break;
            }
        CHECK(index >= 0, "loaded live animal species");
        killed = World_free_one_species(&w, true, index);
        CHECK(killed > 0, "loaded free kills (%d)", (int)killed);
        CHECK(live_members_of(&w, true, index) == 0 &&
                  cell_layer_species(&w, true, index) == 0,
              "loaded free clears members/cells");
        CHECK(World_initialize_species(&w, true, index,
                                       "ReusedLoaded") != NULL,
              "loaded reuse slot");
        World_run_ticks(&w, 32);
        sl_bytes_init(&saved);
        sl_string_init(&error);
        CHECK(World_save_lif(&w, &saved, NULL, &error),
              "save after free/reuse: %s", sl_string_cstr(&error));
        World_init(&reloaded);
        CHECK(load_world_from_lif_bytes(&saved, &reloaded, &error,
                                        NULL) &&
                  reloaded.zoo_protos.size == w.zoo_protos.size &&
                  strcmp((const char *)reloaded.zoo_protos
                             .data[index]
                             .bytes +
                             0xc,
                         "ReusedLoaded") == 0,
              "reload after free/reuse");
        World_free(&reloaded);
        sl_string_free(&error);
        sl_bytes_free(&saved);
    }
    World_free(&w);

    /* Scramble in the loaded world: deterministic across a copy,
     * appends/randomizes/populates on World storage. */
    if (!load_bremsbiz(dir, &w)) {
        CHECK(0, "load BREMSBIZ for scramble");
        return;
    }
    {
        World copy;
        w.state.gMarchingMutantNum = 8;
        w.state.gDoPlantMutants = 1;
        w.state.gDoAnimalMutants = 1;
        w.state.gWorldSize = 2;
        w.state.gPopulatePlaceNumber = 2;
        w.state.gLastError = 0;
        World_init(&copy);
        World_copy(&copy, &w);
        World_scramble_extinct_species(&w);
        World_scramble_extinct_species(&copy);
        CHECK(w.leaf_protos.size == 8 && w.zoo_protos.size == 8,
              "loaded scramble sizes %zu/%zu", w.leaf_protos.size,
              w.zoo_protos.size);
        CHECK(w.plant_records.size == w.leaf_protos.size &&
                  w.animal_records.size == w.zoo_protos.size,
              "loaded scramble alignment");
        CHECK(World_checksum(&copy) == World_checksum(&w),
              "loaded scramble deterministic");
        CHECK(w.presentation.service_songs > 0,
              "loaded scramble presentation recorded");
        World_run_ticks(&w, 32);
        World_run_ticks(&copy, 32);
        CHECK(World_checksum(&copy) == World_checksum(&w),
              "loaded post-scramble ticks deterministic");
        World_free(&copy);
        /* Scrambled species save/reload with aligned records. */
        {
            SlBytes saved;
            SlString error;
            World reloaded;
            sl_bytes_init(&saved);
            sl_string_init(&error);
            CHECK(World_save_lif(&w, &saved, NULL, &error),
                  "save after loaded scramble: %s",
                  sl_string_cstr(&error));
            World_init(&reloaded);
            CHECK(load_world_from_lif_bytes(&saved, &reloaded,
                                            &error, NULL) &&
                      reloaded.leaf_protos.size == 8 &&
                      reloaded.zoo_protos.size == 8,
                  "reload after loaded scramble");
            World_free(&reloaded);
            sl_string_free(&error);
            sl_bytes_free(&saved);
        }
    }
    World_free(&w);
}

int main(int argc, char **argv) {
    check_initialize();
    check_scramble_free_reuse();
    if (argc >= 2) check_disc(argv[1]);
    printf("session12_world_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
