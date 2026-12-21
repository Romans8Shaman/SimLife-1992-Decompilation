/* Session-10 slice A tests: species/edit tile-set decode.
 * Synthetic checks always run; with argv[1] = user-supplied SIMLIFE
 * dir (or disc root containing SIMLIFE/) every shipped species
 * record (ORGOTS .ANL/.PNT/.ZAN/.ZPL), every .LIF-embedded species
 * record and the WINGALF type-9 tile bank are decoded and checked
 * (aggregates + checksums only -- no asset content is printed). */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_compat.h" /* dirent.h + rmdir, MSVC-safe */
#include <sys/stat.h>

#include "tile_set.h"
#include "ui_panels.h"

static int checks = 0, failures = 0;
#define CHECK(cond) do { ++checks; if (!(cond)) { ++failures; \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); } } while (0)

static uint64_t fnv(const uint8_t *data, size_t size, uint64_t hash) {
    for (size_t i = 0; i < size; ++i) {
        hash ^= data[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

/* ---- Synthetic ---------------------------------------------------- */

static void test_ids(void) {
    CHECK(tile_set_species_base(true, 0) == 256);
    CHECK(tile_set_species_base(true, 31) == 380);
    CHECK(tile_set_species_base(false, 0) == 768);
    CHECK(tile_set_species_base(false, 31) == 892);
    CHECK(tile_set_species_base(true, 32) == -1);
    CHECK(tile_set_species_base(false, -1) == -1);
    /* BioLab main/icon-grid tile is part 2. */
    CHECK(tile_set_species_icon_tile_id(true, 3, true) == 0x100 + 12);
    CHECK(tile_set_species_icon_tile_id(false, 3, true) == 0x302 + 12);
    CHECK(tile_set_species_icon_tile_id(true, 3, false) == 5);
    CHECK(tile_set_species_icon_tile_id(false, 3, false) == 6);
    /* SpeciesLab part objects 0xd24..0xd27 -> parts 0,2,1,3. */
    CHECK(tile_set_species_lab_tile_id(true, 2, 0) == 256 + 8);
    CHECK(tile_set_species_lab_tile_id(true, 2, 1) == 256 + 8 + 2);
    CHECK(tile_set_species_lab_tile_id(true, 2, 2) == 256 + 8 + 1);
    CHECK(tile_set_species_lab_tile_id(false, 2, 3) == 768 + 8 + 3);
    CHECK(tile_set_species_lab_tile_id(true, 2, 4) == -1);
}

static void test_file_icon_codec(void) {
    uint8_t src[TILE_SET_TILE_BYTES];
    memset(src, 0, sizeof src);
    /* File row 15 (last) is the top row; file row 0 the bottom. */
    src[15 * 8 + 0] = 0x12; /* top-left pixels, Mac 1,2 */
    src[0 * 8 + 7] = 0x4f;  /* bottom-right pixels, Mac 4,15 */
    TileImage image;
    tile_icon_decode_file(src, 0, &image);
    CHECK(image.pixels[0] == 11);            /* load remap 1 -> 11 */
    CHECK(image.pixels[1] == 9);             /* 2 -> 9 */
    CHECK(image.pixels[2] == TILE_SET_TRANSPARENT); /* 0 -> 13 */
    CHECK(image.pixels[15 * 16 + 14] == TILE_SET_TRANSPARENT); /* 4 */
    CHECK(image.pixels[15 * 16 + 15] == 0);  /* 15 -> 0 */
    tile_icon_decode_file(src, 1, &image);   /* verbatim flag */
    CHECK(image.pixels[0] == 1 && image.pixels[1] == 2);
    CHECK(image.pixels[2] == 0);
    CHECK(image.pixels[15 * 16 + 14] == 4);
    CHECK(image.pixels[15 * 16 + 15] == 15);

    /* Encode is the exact inverse only on the verbatim path. */
    uint8_t back[TILE_SET_TILE_BYTES];
    tile_icon_encode_file(&image, 1, back);
    CHECK(memcmp(back, src, sizeof src) == 0);
    /* Remap path is lossy: white 15 -> Mac 12 -> Windows 8. */
    TileImage white;
    TileImage_init(&white);
    memset(white.pixels, 15, sizeof white.pixels);
    tile_icon_encode_file(&white, 0, back);
    CHECK(back[0] == 0xcc);
    tile_icon_decode_file(back, 0, &image);
    CHECK(image.pixels[0] == 8);
    /* But transparent survives: 13 -> Mac 0 -> 13. */
    memset(white.pixels, TILE_SET_TRANSPARENT, sizeof white.pixels);
    tile_icon_encode_file(&white, 0, back);
    CHECK(back[0] == 0x00);
    tile_icon_decode_file(back, 0, &image);
    CHECK(image.pixels[0] == TILE_SET_TRANSPARENT);
}

static void test_flip_mono(void) {
    uint8_t packed[TILE_SET_TILE_BYTES];
    for (int i = 0; i < TILE_SET_TILE_BYTES; ++i)
        packed[i] = (uint8_t)(i * 37 + 5);
    uint8_t flipped[TILE_SET_TILE_BYTES], twice[TILE_SET_TILE_BYTES];
    tile_flip_packed(packed, flipped);
    tile_flip_packed(flipped, twice);
    CHECK(memcmp(packed, twice, sizeof packed) == 0);
    /* Leftmost pixel of row 0 becomes rightmost, nibble swapped. */
    CHECK((flipped[7] & 0x0f) == (packed[0] >> 4));
    CHECK((flipped[0] >> 4) == (packed[7] & 0x0f));

    uint8_t color[TILE_SET_TILE_BYTES] = {0};
    color[0] = 0x10; /* left pixel set, right clear */
    color[1] = 0x01;
    color[3] = 0xff;
    uint8_t mono[32];
    tile_icon_color_to_mono(color, mono);
    CHECK(mono[0] == 0x93); /* 10 01 00 11, MSB first */
    uint8_t round[TILE_SET_TILE_BYTES];
    tile_icon_mono_to_color(mono, round);
    CHECK(round[0] == 0xf0 && round[1] == 0x0f && round[2] == 0x00 &&
          round[3] == 0xff);
    uint8_t mono2[32];
    tile_icon_color_to_mono(round, mono2);
    CHECK(memcmp(mono, mono2, sizeof mono) == 0);
}

static void test_species_install(void) {
    TileSet set;
    TileSet_init(&set);
    uint8_t animal_icons[256], plant_icons[512];
    for (int i = 0; i < 256; ++i) animal_icons[i] = (uint8_t)(i ^ 0x5a);
    for (int i = 0; i < 512; ++i) plant_icons[i] = (uint8_t)(i * 3 + 1);
    CHECK(tile_set_load_species_icons(&set, true, 7, animal_icons,
                                      sizeof animal_icons, 1));
    CHECK(TileSet_loaded(&set));
    /* Parts 1/3 are flips of 0/2. */
    uint8_t expect[TILE_SET_TILE_BYTES];
    tile_flip_packed(tile_set_tile_bytes(&set, 256 + 28), expect);
    CHECK(memcmp(expect, tile_set_tile_bytes(&set, 256 + 29),
                 TILE_SET_TILE_BYTES) == 0);
    tile_flip_packed(tile_set_tile_bytes(&set, 256 + 30), expect);
    CHECK(memcmp(expect, tile_set_tile_bytes(&set, 256 + 31),
                 TILE_SET_TILE_BYTES) == 0);
    /* Verbatim-flag encode round-trips colour + mono. */
    uint8_t color_out[256], mono_out[64];
    CHECK(tile_set_encode_species_icons(&set, true, 7, 1, color_out,
                                        sizeof color_out, mono_out,
                                        sizeof mono_out));
    CHECK(memcmp(color_out, animal_icons, sizeof animal_icons) == 0);
    uint8_t mono_expect[32];
    tile_icon_color_to_mono(animal_icons, mono_expect);
    CHECK(memcmp(mono_out, mono_expect, 32) == 0);

    CHECK(tile_set_load_species_icons(&set, false, 31, plant_icons,
                                      sizeof plant_icons, 1));
    uint8_t plant_out[512];
    CHECK(tile_set_encode_species_icons(&set, false, 31, 1, plant_out,
                                        sizeof plant_out, NULL, 0));
    CHECK(memcmp(plant_out, plant_icons, sizeof plant_icons) == 0);
    CHECK(!tile_set_load_species_icons(&set, true, 32, animal_icons,
                                       sizeof animal_icons, 1));
    CHECK(!tile_set_load_species_icons(&set, false, 0, plant_icons, 256,
                                       1));
    CHECK(tile_set_tile_bytes(&set, 1024) == NULL);
    CHECK(tile_set_tile_bytes(&set, -1) == NULL);

    /* Pixel edit + recolour + common colour. */
    CHECK(tile_set_set_pixel(&set, 256 + 28, 0, 0, 9));
    uint8_t px = 0;
    CHECK(tile_set_get_pixel(&set, 256 + 28, 0, 0, &px) && px == 9);
    CHECK(!tile_set_set_pixel(&set, 256 + 28, 16, 0, 9));
    TileSet copy;
    TileSet_init(&copy);
    TileSet_copy(&copy, &set);
    CHECK(tile_set_checksum(&copy) == tile_set_checksum(&set));
    tile_set_clear_species(&copy);
    CHECK(tile_set_tile_bytes(&copy, 256)[0] == 0xdd);
    CHECK(tile_set_tile_bytes(&copy, 768)[0] == 0xdd);
    TileSet_free(&copy);
    TileSet_free(&set);
    CHECK(!TileSet_loaded(&set));
}

static void test_common_color(void) {
    TileSet set;
    TileSet_init(&set);
    tile_set_clear(&set);
    uint8_t *tile = tile_set_tile_bytes_mut(&set, 40);
    memset(tile, 0x55, TILE_SET_TILE_BYTES); /* 256 px colour 5 */
    tile[0] = 0x66;
    tile[1] = 0x66; /* 252x colour5, 4x colour6 */
    uint8_t counts[16];
    /* Signed-byte argmax: 252 compares as -4, so colour 6 wins --
     * faithful _gr_CountTileColors behaviour. */
    CHECK(tile_set_common_color(&set, 40, counts) == 6);
    CHECK(counts[5] == 252 && counts[6] == 4 &&
          counts[TILE_SET_TRANSPARENT] == 0);
    memset(tile, 0xdd, TILE_SET_TILE_BYTES);
    CHECK(tile_set_common_color(&set, 40, counts) == 0);
    CHECK(tile_set_recolor(&set, 40, 13, 2));
    CHECK(tile[0] == 0x22);
    TileSet_free(&set);
}

static void test_draw(void) {
    TileSet set;
    TileSet_init(&set);
    tile_set_clear(&set);
    uint8_t *tile = tile_set_tile_bytes_mut(&set, 9);
    memset(tile, 0xdd, TILE_SET_TILE_BYTES);
    tile[0] = 0xd3; /* transparent, colour 3 */
    Framebuffer fb;
    Framebuffer_init(&fb, 32, 32, 8);
    CHECK(tile_set_draw_tile(&set, &fb, 9, 0, 0, true) == 1);
    uint8_t px = 0;
    CHECK(Framebuffer_get_pixel(&fb, 0, 0, &px) && px == 8);
    CHECK(Framebuffer_get_pixel(&fb, 1, 0, &px) && px == 3);
    Framebuffer_clear(&fb, 8);
    CHECK(tile_set_draw_tile(&set, &fb, 9, 0, 0, false) == 256);
    CHECK(Framebuffer_get_pixel(&fb, 0, 0, &px) && px == 15);
    /* Clipping: only the on-screen quadrant is written. */
    Framebuffer_clear(&fb, 8);
    CHECK(tile_set_draw_tile(&set, &fb, 9, -8, -8, false) == 64);
    CHECK(tile_set_panel_hook(&set, 9, &fb, 16, 16));
    CHECK(!tile_set_panel_hook(&set, 5000, &fb, 0, 0));
    CHECK(!tile_set_panel_hook(NULL, 9, &fb, 0, 0));
    Framebuffer_free(&fb);
    TileSet_free(&set);
}

static void test_bank_records(void) {
    static uint8_t records[4][32768];
    for (int i = 0; i < 4; ++i) memset(records[i], 0x10 + i, 32768);
    const uint8_t *ptrs[4] = {records[0], records[1], records[2],
                              records[3]};
    size_t sizes[4] = {32768, 32768, 32768, 32768};
    TileSet set;
    TileSet_init(&set);
    SlString error;
    sl_string_init(&error);
    CHECK(tile_set_load_bank_records(&set, ptrs, sizes, &error));
    CHECK(set.bank_loaded);
    CHECK(tile_set_tile_bytes(&set, 0)[0] == 0x10);
    CHECK(tile_set_tile_bytes(&set, 256)[0] == 0x11);
    CHECK(tile_set_tile_bytes(&set, 1023)[0] == 0x13);
    const uint64_t before = tile_set_checksum(&set);
    sizes[2] = 100;
    CHECK(!tile_set_load_bank_records(&set, ptrs, sizes, &error));
    CHECK(tile_set_checksum(&set) == before); /* untouched on failure */
    CHECK(error.size > 0);
    sl_string_free(&error);
    TileSet_free(&set);
}

/* ---- Disc --------------------------------------------------------- */

static bool resolve_dir(const char *dir, char *out, size_t cap) {
    char probe[1024];
    if (sl_path_join(probe, sizeof probe, dir, "WINGALF.DAT") &&
        sl_file_exists(probe)) {
        snprintf(out, cap, "%s", dir);
        return true;
    }
    if (sl_path_join(out, cap, dir, "SIMLIFE") &&
        sl_path_join(probe, sizeof probe, out, "WINGALF.DAT") &&
        sl_file_exists(probe))
        return true;
    return false;
}

typedef struct {
    char (*items)[1024];
    size_t size, cap;
} PathList;

static void collect_species_files(const char *dir, PathList *list) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *entry;
    while ((entry = readdir(d)) != NULL) {
        if (entry->d_name[0] == '.') continue;
        char path[1024];
        if (!sl_path_join(path, sizeof path, dir, entry->d_name))
            continue;
        struct stat st;
        if (stat(path, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            collect_species_files(path, list);
        } else {
            const char *dot = strrchr(entry->d_name, '.');
            if (dot && (strcmp(dot, ".ANL") == 0 ||
                        strcmp(dot, ".PNT") == 0 ||
                        strcmp(dot, ".ZAN") == 0 ||
                        strcmp(dot, ".ZPL") == 0)) {
                if (list->size == list->cap) {
                    list->cap = list->cap ? list->cap * 2 : 64;
                    list->items = realloc(list->items,
                                          list->cap * sizeof *list->items);
                }
                snprintf(list->items[list->size], 1024, "%s", path);
                ++list->size;
            }
        }
    }
    closedir(d);
}

static int path_cmp(const void *a, const void *b) {
    return strcmp((const char *)a, (const char *)b);
}

/* Validate one record against a scratch bank; returns decoded-tile
 * checksum contribution.  Aggregates are accumulated by caller. */
static uint64_t validate_record(TileSet *set, const SpeciesRecord *record,
                                int slot, uint8_t color_flag,
                                long *mono_mismatch_pixels,
                                long *roundtrip_diff_bytes) {
    CHECK(tile_set_load_species_record(set, record, slot, color_flag));
    const int base = tile_set_species_base(record->is_animal, slot);
    if (record->is_animal) {
        uint8_t expect[TILE_SET_TILE_BYTES];
        tile_flip_packed(tile_set_tile_bytes(set, base), expect);
        CHECK(memcmp(expect, tile_set_tile_bytes(set, base + 1),
                     TILE_SET_TILE_BYTES) == 0);
        tile_flip_packed(tile_set_tile_bytes(set, base + 2), expect);
        CHECK(memcmp(expect, tile_set_tile_bytes(set, base + 3),
                     TILE_SET_TILE_BYTES) == 0);
    }
    /* Mono icons in the file equal colour->mono of the file colour
     * bytes (loader never reads them; they are regenerated). */
    const int icons = record->is_animal ? 2 : 4;
    for (int icon = 0; icon < icons; ++icon) {
        uint8_t mono[32];
        tile_icon_color_to_mono(
            record->color_icons.data + icon * TILE_SET_TILE_BYTES, mono);
        CHECK(memcmp(mono, record->mono_icons.data + icon * 32, 32) == 0);
    }
    /* Encode back with the shipped flag (0): lossy remap, and mono
     * regenerated from the remapped bytes (differs from the file
     * mono exactly where a Mac-4 pixel became transparent). */
    uint8_t color_out[512], mono_out[128];
    CHECK(tile_set_encode_species_icons(
        set, record->is_animal, slot, color_flag, color_out,
        sizeof color_out, mono_out, sizeof mono_out));
    for (size_t i = 0; i < record->color_icons.size; ++i)
        if (color_out[i] != record->color_icons.data[i])
            ++*roundtrip_diff_bytes;
    for (int icon = 0; icon < icons; ++icon)
        for (int i = 0; i < 32; ++i) {
            uint8_t diff = (uint8_t)(mono_out[icon * 32 + i] ^
                                     record->mono_icons.data[icon * 32 + i]);
            while (diff) {
                *mono_mismatch_pixels += diff & 1;
                diff = (uint8_t)(diff >> 1);
            }
        }
    uint64_t hash = 1469598103934665603ull;
    for (int part = 0; part < 4; ++part)
        hash = fnv(tile_set_tile_bytes(set, base + part),
                   TILE_SET_TILE_BYTES, hash);
    return hash;
}

static void test_disc(const char *dir_arg) {
    char dir[1024];
    if (!resolve_dir(dir_arg, dir, sizeof dir)) {
        printf("disc data not found, skipping disc checks\n");
        return;
    }
    SlBytes dat, ndx;
    sl_bytes_init(&dat);
    sl_bytes_init(&ndx);
    char path[1024];
    CHECK(sl_path_join(path, sizeof path, dir, "WINGALF.DAT") &&
          sl_read_file(path, &dat));
    CHECK(sl_path_join(path, sizeof path, dir, "WINGALF.NDX") &&
          sl_read_file(path, &ndx));
    WingalfArchive archive;
    WingalfArchive_init(&archive);
    SlString error;
    sl_string_init(&error);
    SlBytes dat_copy;
    sl_bytes_init(&dat_copy);
    sl_bytes_append(&dat_copy, dat.data, dat.size);
    CHECK(parse_wingalf_archive(&dat_copy,
                                sl_const_byte_span(ndx.data, ndx.size),
                                &archive, &error));

    TileSet set;
    TileSet_init(&set);
    CHECK(tile_set_load_wingalf(&set, &archive, &error));
    CHECK(set.bank_loaded);
    printf("disc tile bank checksum %016llx\n",
           (unsigned long long)tile_set_checksum(&set));
    CHECK(tile_set_checksum(&set) == 0xebb5de0c991437c6ull);
    /* Species ranges arrive blank magenta; empty tiles 5/6 and the
     * BioLab/ClimateLab overlay tiles are fully opaque art. */
    long blank_species = 0;
    for (int t = 0; t < TILE_SET_BANK_TILES; ++t) {
        const uint8_t *tile = tile_set_tile_bytes(&set, t);
        bool all_magenta = true;
        for (int i = 0; i < TILE_SET_TILE_BYTES; ++i)
            if (tile[i] != 0xdd) all_magenta = false;
        const bool species_range =
            (t >= TILE_SET_ANIMAL_BASE && t < TILE_SET_ANIMAL_BASE + 128) ||
            (t >= TILE_SET_PLANT_BASE && t < TILE_SET_PLANT_BASE + 128);
        if (species_range && all_magenta) ++blank_species;
        if (!species_range && t < 256) CHECK(!all_magenta || t == 10);
    }
    CHECK(blank_species == 256);
    for (int t = 0; t < 4; ++t) {
        static const int opaque_tiles[4] = {5, 6, 0xb, 0x217};
        const uint8_t *tile = tile_set_tile_bytes(&set, opaque_tiles[t]);
        long magenta = 0;
        for (int i = 0; i < TILE_SET_TILE_BYTES; ++i) {
            if ((tile[i] >> 4) == TILE_SET_TRANSPARENT) ++magenta;
            if ((tile[i] & 0x0f) == TILE_SET_TRANSPARENT) ++magenta;
        }
        CHECK(magenta == 0);
    }

    /* Every shipped species/zoo record. */
    char orgots[1024];
    CHECK(sl_path_join(orgots, sizeof orgots, dir, "ORGOTS"));
    PathList list = {NULL, 0, 0};
    collect_species_files(orgots, &list);
    qsort(list.items, list.size, sizeof *list.items, path_cmp);
    CHECK(list.size == 104);
    long animal_records = 0, plant_records = 0;
    long mono_mismatch = 0, roundtrip_diff = 0;
    uint64_t species_hash = 1469598103934665603ull;
    for (size_t f = 0; f < list.size; ++f) {
        SlBytes bytes;
        sl_bytes_init(&bytes);
        CHECK(sl_read_file(list.items[f], &bytes));
        SpeciesFile file;
        SpeciesFile_init(&file);
        CHECK(parse_species_file(&bytes, &file, &error));
        CHECK(file.header.color_flag == 0);
        for (size_t r = 0; r < file.records.size; ++r) {
            const SpeciesRecord *record = &file.records.data[r];
            const int base = record->is_animal ? TILE_SET_ANIMAL_BASE
                                               : TILE_SET_PLANT_BASE;
            const int slot = (record->tile_base - base) / 4;
            CHECK(slot >= 0 && slot < 32);
            CHECK(record->tile_base == base + slot * 4);
            if (record->is_animal) ++animal_records;
            else ++plant_records;
            species_hash ^= validate_record(
                &set, record, slot, file.header.color_flag, &mono_mismatch,
                &roundtrip_diff);
            species_hash *= 1099511628211ull;
        }
        SpeciesFile_free(&file);
        sl_bytes_free(&bytes);
    }
    printf("disc species files %zu animal records %ld plant records %ld "
           "mono mismatch px %ld roundtrip diff bytes %ld hash %016llx\n",
           list.size, animal_records, plant_records, mono_mismatch,
           roundtrip_diff, (unsigned long long)species_hash);
    CHECK(animal_records == 163);
    CHECK(plant_records == 65);
    /* Mono regenerated after the lossy save remap differs from the
     * shipped mono exactly at Mac-magenta (nibble 4) pixels: 385
     * animal + 234 plant.  Colour round-trip differs in 3331 of
     * 163*256 + 65*512 bytes (remap duplicates). */
    CHECK(mono_mismatch == 619);
    CHECK(roundtrip_diff == 3331);
    CHECK(species_hash == 0x0565c09aead7aca9ull);
    free(list.items);

    /* .LIF-embedded species records, slotted by index. */
    static const char *games[6] = {"BREMSBIZ.LIF", "ECONOMIC.LIF",
                                   "SALMONRU.LIF", "SIMCITYE.LIF",
                                   "SIMOFFIC.LIF", "SOCIALLE.LIF"};
    long lif_animal = 0, lif_plant = 0;
    long lif_mono_mismatch = 0, lif_roundtrip_diff = 0;
    static const uint64_t lif_composites[6] = {
        0x7b19b8351d648701ull, 0x894c85a211091fd8ull,
        0x093638b6b4442d69ull, 0xc29ba3e584225df8ull,
        0x4f8db57842ab74f6ull, 0x9b816338230466baull};
    uint64_t lif_hash = 1469598103934665603ull;
    TileSet lif_set;
    TileSet_init(&lif_set);
    CHECK(tile_set_load_wingalf(&lif_set, &archive, &error));
    for (int g = 0; g < 6; ++g) {
        char game_path[1024], games_dir[1024];
        CHECK(sl_path_join(games_dir, sizeof games_dir, dir, "GAMES") &&
              sl_path_join(game_path, sizeof game_path, games_dir,
                           games[g]));
        SlBytes bytes;
        sl_bytes_init(&bytes);
        CHECK(sl_read_file(game_path, &bytes));
        LifFile lif;
        LifFile_init(&lif);
        CHECK(parse_lif_file(&bytes, &lif, &error));
        tile_set_clear_species(&lif_set);
        for (size_t r = 0; r < lif.plant_records.size; ++r) {
            lif_hash ^= validate_record(&lif_set, &lif.plant_records.data[r],
                                        (int)r, lif.header.color_flag,
                                        &lif_mono_mismatch,
                                        &lif_roundtrip_diff);
            lif_hash *= 1099511628211ull;
            ++lif_plant;
        }
        for (size_t r = 0; r < lif.animal_records.size; ++r) {
            lif_hash ^= validate_record(
                &lif_set, &lif.animal_records.data[r], (int)r,
                lif.header.color_flag, &lif_mono_mismatch,
                                        &lif_roundtrip_diff);
            lif_hash *= 1099511628211ull;
            ++lif_animal;
        }
        /* Composite: whole bank masked over grey, deterministic. */
        uint64_t composite = 0;
        for (int run = 0; run < 2; ++run) {
            Framebuffer fb;
            Framebuffer_init(&fb, 512, 512, 8);
            for (int t = 0; t < TILE_SET_BANK_TILES; ++t)
                tile_set_draw_tile(&lif_set, &fb, t, (t % 32) * 16,
                                   (t / 32) * 16, true);
            if (run == 0) composite = Framebuffer_checksum(&fb);
            else CHECK(Framebuffer_checksum(&fb) == composite);
            Framebuffer_free(&fb);
        }
        CHECK(composite == lif_composites[g]);
        printf("disc lif %s plants %zu animals %zu composite %016llx\n",
               games[g], lif.plant_records.size, lif.animal_records.size,
               (unsigned long long)composite);
        LifFile_free(&lif);
        sl_bytes_free(&bytes);
    }
    printf("disc lif records animal %ld plant %ld mono mismatch px %ld "
           "roundtrip diff bytes %ld hash %016llx\n",
           lif_animal, lif_plant, lif_mono_mismatch, lif_roundtrip_diff,
           (unsigned long long)lif_hash);
    CHECK(lif_animal == 17);
    CHECK(lif_plant == 53);
    CHECK(lif_hash == 0xeb43971a562e8c51ull);
    TileSet_free(&lif_set);

    /* Panel integration: BioLab window with the real tile hook must
     * draw every tile (no placeholders) and differ from placeholder
     * art.  Note ui_panels' plant_mode is inverted vs the original
     * mode word, fixed at integration (session 10 coordinator);
     * checksum pin is post-fix. */
    WingalfWindows windows;
    WingalfWindows_init(&windows);
    CHECK(parse_wingalf_windows(sl_const_byte_span(dat.data, dat.size),
                               sl_const_byte_span(ndx.data, ndx.size),
                               &windows, &error));
    recalc_windows(&windows, true);
    DrawContext ctx;
    DrawContext_init(&ctx);
    ctx.archive = &archive;
    parse_win_colors(&archive, true, &ctx.colors);
    const WindowDef *biolab = WingalfWindows_find(&windows, 12);
    CHECK(biolab != NULL);
    if (biolab) {
        BioLabState state;
        BioLabState_init(&state);
        state.species_index = 0;
        for (int i = 0; i < 32; ++i) state.species_present[i] = true;
        PanelTileHook hook;
        PanelTileHook_init(&hook);
        hook.fn = tile_set_panel_hook;
        hook.ctx = &set;
        uint64_t sums[2] = {0, 0};
        for (int run = 0; run < 2; ++run) {
            Framebuffer fb;
            Framebuffer_init(&fb, 1024, 768, 8);
            DrawStats draw_stats;
            DrawStats_init(&draw_stats);
            PanelStats stats;
            PanelStats_init(&stats);
            HitRectVec hits;
            HitRectVec_init(&hits);
            draw_biolab_window(&fb, &ctx, biolab, 0, 0, &state,
                               run == 0 ? &hook : NULL, &draw_stats,
                               &stats, &hits);
            sums[run] = Framebuffer_checksum(&fb);
            if (run == 0) {
                CHECK(stats.tiles_drawn > 0);
                CHECK(stats.tiles_placeholder == 0);
            } else {
                CHECK(stats.tiles_placeholder > 0);
            }
            HitRectVec_free(&hits);
            DrawStats_free(&draw_stats);
            Framebuffer_free(&fb);
        }
        CHECK(sums[0] != sums[1]);
        /* Session 24: ctx has no fonts loaded here, so panel text
         * now renders in the embedded readable font (was bars);
         * checksum re-pinned intentionally. */
        CHECK(sums[0] == 0x92b4f204110c5044ull);
        printf("disc biolab real-tiles checksum %016llx placeholder "
               "%016llx\n",
               (unsigned long long)sums[0], (unsigned long long)sums[1]);
    }
    DrawContext_free(&ctx);
    WingalfWindows_free(&windows);
    TileSet_free(&set);
    WingalfArchive_free(&archive);
    sl_string_free(&error);
    sl_bytes_free(&dat);
    sl_bytes_free(&ndx);
}

int main(int argc, char **argv) {
    test_ids();
    test_file_icon_codec();
    test_flip_mono();
    test_species_install();
    test_common_color();
    test_draw();
    test_bank_records();
    if (argc > 1) test_disc(argv[1]);
    printf("tile_set_test: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
