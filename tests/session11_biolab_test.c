/* Session 11 slice B tests: BioLab genome editing (genome.c),
 * SpeciesLab icon editor (ui_panels.c), daily owner-hook
 * defaults (daily.c).  Synthetic checks always run; argv[1] =
 * user-supplied SIMLIFE disc dir enables BREMSBIZ 64-tick
 * checksum identity + WINGALF tile-bank checks.  Static-
 * verified only; nothing here is oracle-verified. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "daily.h"
#include "genome.h"
#include "tile_set.h"
#include "ui_panels.h"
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

static void seed_rng(SimRng *rng, int32_t seed) {
    SimRng_init(rng);
    SimRng_set_qrand_seed(rng, seed);
}
static GenomeParams test_params(int alternate) {
    GenomeParams p;
    GenomeParams_init(&p);
    p.mutation_exp = 4;
    p.use_alternate_ga = (int16_t)alternate;
    p.num_cross_overs = 2;
    p.num_animal_species = 4;
    p.num_plant_species = 4;
    for (int i = 0; i < 32; ++i) p.meat_gene_order[i] = (uint8_t)i;
    for (int i = 0; i < 9; ++i) p.leaf_gene_order[i] = (uint8_t)i;
    return p;
}
static void fill_genes(uint8_t *genes, size_t n, uint8_t base) {
    for (size_t i = 0; i < n; ++i)
        genes[i] = (uint8_t)(base + i * 37);
    genes[4] = 0x55; /* mutate gate byte nonzero */
}

/* ---- genome mutate/combine determinism ------------------------ */
static void check_genome(void) {
    for (int alternate = 0; alternate <= 1; ++alternate) {
        GenomeParams p = test_params(alternate);
        /* Plant mutate determinism + radiation-0 no-op. */
        uint8_t a[10], b[10];
        fill_genes(a, 10, 3);
        memcpy(b, a, 10);
        SimRng r1, r2;
        seed_rng(&r1, 1234);
        seed_rng(&r2, 1234);
        genome_mutate_plant(&p, a, 0x40, &r1);
        genome_mutate_plant(&p, b, 0x40, &r2);
        CHECK(memcmp(a, b, 10) == 0,
              "plant mutate deterministic alt=%d", alternate);
        uint8_t c[10];
        fill_genes(c, 10, 3);
        seed_rng(&r1, 7);
        genome_mutate_plant(&p, c, 0, &r1);
        uint8_t orig[10];
        fill_genes(orig, 10, 3);
        CHECK(memcmp(c, orig, 10) == 0,
              "plant mutate radiation 0 no-op");
        /* Plant combine determinism; dst[9] untouched. */
        uint8_t pa[10], pb[10], d1[10], d2[10];
        uint8_t species[1012];
        memset(species, 0, sizeof species);
        species[0x3ec] = 0x7f;
        fill_genes(pa, 10, 11);
        fill_genes(pb, 10, 99);
        memset(d1, 0xa5, 10);
        memset(d2, 0xa5, 10);
        seed_rng(&r1, 555);
        seed_rng(&r2, 555);
        genome_combine_plant(&p, pa, pb, species, d1, &r1);
        genome_combine_plant(&p, pa, pb, species, d2, &r2);
        CHECK(memcmp(d1, d2, 10) == 0,
              "plant combine deterministic alt=%d", alternate);
        CHECK(d1[9] == 0xa5, "plant combine dst[9] untouched");
        /* Animal mutate + combine determinism. */
        uint8_t g1[34], g2[34];
        fill_genes(g1, 34, 5);
        memcpy(g2, g1, 34);
        seed_rng(&r1, 99);
        seed_rng(&r2, 99);
        genome_mutate_animal(&p, g1, 0x40, &r1);
        genome_mutate_animal(&p, g2, 0x40, &r2);
        CHECK(memcmp(g1, g2, 34) == 0,
              "animal mutate deterministic alt=%d", alternate);
        uint8_t mother[0x26], minner[58], fathers[34];
        uint8_t child1[0x26], cinner1[58], sp1[1012];
        uint8_t child2[0x26], cinner2[58], sp2[1012];
        memset(mother, 0, sizeof mother);
        memset(minner, 0, sizeof minner);
        for (int i = 0; i < 10; ++i)
            mother[0x1c + i] = (uint8_t)(20 + i * 13);
        mother[8] = 1;
        mother[9] = 0x30; /* radiation */
        for (int i = 0; i < 24; ++i)
            minner[0x1e + i] = (uint8_t)(7 + i * 29);
        fill_genes(fathers, 34, 77);
        memset(child1, 0, sizeof child1);
        memset(cinner1, 0, sizeof cinner1);
        memset(sp1, 0, sizeof sp1);
        sp1[0x3ec] = 0x7f;
        sp1[1000] = 2;
        memcpy(child2, child1, sizeof child2);
        memcpy(cinner2, cinner1, sizeof cinner2);
        memcpy(sp2, sp1, sizeof sp2);
        seed_rng(&r1, 4242);
        seed_rng(&r2, 4242);
        genome_combine_animal(&p, mother, minner, fathers, child1,
                              cinner1, sp1, NULL, &r1);
        genome_combine_animal(&p, mother, minner, fathers, child2,
                              cinner2, sp2, NULL, &r2);
        CHECK(memcmp(child1, child2, 0x26) == 0 &&
                  memcmp(cinner1, cinner2, 58) == 0,
              "animal combine deterministic alt=%d", alternate);
        /* No-fathers path runs (bug-preserved default GA /
         * documented real-GA deviation) and is deterministic. */
        memset(child1, 0, sizeof child1);
        memset(cinner1, 0, sizeof cinner1);
        memset(child2, 0, sizeof child2);
        memset(cinner2, 0, sizeof cinner2);
        seed_rng(&r1, 31337);
        seed_rng(&r2, 31337);
        genome_combine_animal(&p, mother, minner, NULL, child1,
                              cinner1, sp1, NULL, &r1);
        genome_combine_animal(&p, mother, minner, NULL, child2,
                              cinner2, sp2, NULL, &r2);
        CHECK(memcmp(child1, child2, 0x26) == 0,
              "animal combine no-fathers deterministic alt=%d",
              alternate);
    }
    /* Picture getters + thresholds. */
    uint8_t proto[1012], inner[58];
    memset(proto, 0, sizeof proto);
    memset(inner, 0, sizeof inner);
    SimRng rng;
    seed_rng(&rng, 17);
    CHECK(biolab_apply_picture_edit(false, proto, inner, 0, 5,
                                    &rng),
          "animal head picture edit");
    CHECK(proto[0x3f0] == 5, "head picture byte stored");
    CHECK(biolab_apply_picture_edit(true, proto, NULL, 1, 9,
                                    &rng),
          "plant stem picture edit");
    CHECK(proto[0x3f1] == 9, "stem picture byte stored");
    CHECK(!biolab_apply_picture_edit(true, proto, NULL, 3, 0,
                                     &rng),
          "bad picture part rejected");
    GenomeThresholds t = {0x3f, 0x1f, 0x7f};
    genome_thresholds_set(proto, t);
    GenomeThresholds got = genome_thresholds_get(proto);
    CHECK(got.radiation == 0x3f && got.speciation == 0x1f &&
              got.ga == 0x7f,
          "threshold gauge round-trip");
}

/* ---- icon semantics ------------------------------------------- */
static void check_icons(void) {
    /* Common colour: magenta excluded. */
    uint8_t tile[128];
    memset(tile, 0xdd, 128); /* all magenta */
    tile[0] = 0x22;
    tile[1] = 0x22;
    CHECK(genome_tile_common_color(tile, NULL) == 2,
          "magenta excluded from common colour");
    /* Signed-byte argmax: 200 pixels of colour 3 count as
     * -56, so 10 pixels of colour 4 win. */
    memset(tile, 0x33, 100); /* 200 px colour 3 */
    memset(tile + 100, 0x44, 5); /* 10 px colour 4 */
    memset(tile + 105, 0xdd, 23);
    CHECK(genome_tile_common_color(tile, NULL) == 4,
          "signed-byte argmax preserved");
    /* Faithful _ChangeTileColor is a no-op; fixed recolours. */
    memset(tile, 0x25, 128);
    uint8_t before[128];
    memcpy(before, tile, 128);
    genome_change_tile_color(tile, 2, 9);
    CHECK(memcmp(tile, before, 128) == 0,
          "faithful ChangeTileColor no-op (bug preserved)");
    genome_change_tile_color_fixed(tile, 2, 9);
    CHECK(tile[0] == 0x95 && tile[127] == 0x95,
          "fixed ChangeTileColor recolours");
    /* Flip: nibble order reverses per row. */
    memset(tile, 0xdd, 128);
    tile[0] = 0x12;
    genome_flip_tile(tile);
    CHECK(tile[7] == 0x21, "flip tile mirrors nibbles");
    /* Library install + modify icons on a synthetic bank. */
    static uint8_t bank[1024 * 128];
    memset(bank, 0xdd, sizeof bank);
    /* Animal library icon 3: tiles 390,391. */
    memset(bank + 390 * 128, 0x22, 40); /* 79 px: signed argmax */
    bank[390 * 128] = 0x12;
    memset(bank + 391 * 128, 0x44, 40);
    uint8_t proto[1012];
    memset(proto, 0, sizeof proto);
    proto[0x3f3] = 3;
    proto[1000] = 1;
    CHECK(genome_install_library_icon(bank, 1024, true, 1,
                                      proto),
          "animal library icon install");
    int base = (1 + 0x40) * 4;
    CHECK(bank[base * 128] == 0x12, "animal part0 copied");
    CHECK(bank[(base + 2) * 128] == 0x44, "animal part2 copied");
    CHECK(bank[(base + 1) * 128 + 7] == 0x21,
          "animal part1 is flip of part0");
    CHECK(proto[0x3ea] == 2, "common colour stored (animal)");
    /* ModifyIcons faithful: tiles + bytes unchanged. */
    uint8_t bank_before[4 * 128];
    memcpy(bank_before, bank + base * 128, sizeof bank_before);
    SimRng rng;
    seed_rng(&rng, 8);
    uint8_t picked = genome_modify_icons(bank, 1024, true, proto,
                                         false, &rng);
    CHECK(picked >= 1 && picked != 2, "modify icons pick loop");
    CHECK(memcmp(bank_before, bank + base * 128,
                 sizeof bank_before) == 0 &&
              proto[0x3ea] == 2,
          "modify icons faithful no-op");
    /* Fixed: recolour to picked, bytes follow. */
    seed_rng(&rng, 8);
    picked = genome_modify_icons(bank, 1024, true, proto, true,
                                 &rng);
    CHECK(proto[0x3ea] == picked,
          "modify icons fixed recolours common byte");
    /* Plant library icon 2: tiles 904..907 -> slot 0 parts. */
    memset(bank + 904 * 128, 0x55, 40);
    memset(bank + 906 * 128, 0x66, 40);
    memset(proto, 0, sizeof proto);
    proto[0x3f3] = 2;
    proto[1000] = 0;
    CHECK(genome_install_library_icon(bank, 1024, false, 0,
                                      proto),
          "plant library icon install");
    CHECK(bank[768 * 128] == 0x55 && bank[770 * 128] == 0x66,
          "plant parts copied");
    CHECK(proto[0x3ea] == 6,
          "plant common colour from part 2");
    /* Choose-unique icon determinism. */
    uint8_t *protos[2] = {proto, proto};
    SimRng r1, r2;
    seed_rng(&r1, 21);
    seed_rng(&r2, 21);
    CHECK(genome_choose_unique_icon(true, protos, 2, &r1) ==
              genome_choose_unique_icon(true, protos, 2, &r2),
          "choose unique icon deterministic");
}

/* ---- SpeciesLab editor ---------------------------------------- */
static void check_editor(void) {
    TileSet tiles;
    TileSet_init(&tiles);
    tile_set_clear(&tiles);
    CHECK(TileSet_loaded(&tiles), "blank tile bank");
    SpeciesLabEditor ed;
    SpeciesLabEditor_init(&ed);
    CHECK(species_lab_editor_load(&ed, &tiles, false, 3),
          "editor load animal");
    CHECK(ed.selected_part == 0, "animal default part object 0");
    CHECK(!species_lab_editor_select_part(&ed, 2),
          "animal part object 2 not selectable");
    species_lab_editor_select_color(&ed, 9);
    species_lab_editor_begin_stroke(&ed);
    CHECK(species_lab_editor_paint(&ed, 0, 0), "paint pixel");
    CHECK(species_lab_editor_pixel(&ed, 0, 0, 0) == 9,
          "painted pixel reads back");
    CHECK(species_lab_editor_pixel(&ed, 2, 15, 0) == 9,
          "animal mirror pixel in second scratch");
    CHECK(species_lab_editor_commit(&ed, &tiles), "commit");
    /* Faithful row reversal: canvas (0,0) -> bank bottom-left. */
    int tile = tile_set_species_lab_tile_id(true, 3, 0);
    uint8_t px = 0;
    CHECK(tile_set_get_pixel(&tiles, tile, 0, 15, &px) && px == 9,
          "paint lands on bank bottom row (row-reversed)");
    /* Undo restores magenta and commits. */
    CHECK(species_lab_editor_undo(&ed, &tiles), "undo stroke");
    CHECK(tile_set_get_pixel(&tiles, tile, 0, 15, &px) &&
              px == 13,
          "undo restores magenta");
    CHECK(!species_lab_editor_undo(&ed, &tiles),
          "second undo has no snapshot");
    /* Clear/copy/paste round-trip (plant, no mirror). */
    CHECK(species_lab_editor_load(&ed, &tiles, true, 1),
          "editor load plant");
    CHECK(ed.selected_part == 1, "plant default part object 1");
    species_lab_editor_select_color(&ed, 4);
    species_lab_editor_begin_stroke(&ed);
    species_lab_editor_paint(&ed, 3, 5);
    species_lab_editor_copy(&ed);
    species_lab_editor_clear(&ed);
    CHECK(species_lab_editor_pixel(&ed, 1, 3, 5) == 13,
          "clear fills magenta");
    CHECK(species_lab_editor_paste(&ed), "paste clipboard");
    CHECK(species_lab_editor_pixel(&ed, 1, 3, 5) == 4,
          "paste restores pixel");
    CHECK(species_lab_editor_commit(&ed, &tiles),
          "plant commit");
    /* Reload round-trip: scratch row 5 = bank row 10. */
    SpeciesLabEditor ed2;
    SpeciesLabEditor_init(&ed2);
    CHECK(species_lab_editor_load(&ed2, &tiles, true, 1),
          "editor reload");
    CHECK(species_lab_editor_pixel(&ed2, 1, 3, 5) == 4,
          "icon edit round-trip");
    TileSet_free(&tiles);
}

/* ---- daily owner defaults ------------------------------------- */
typedef struct {
    SimState state;
    SimRng rng;
    WeatherFactors weather;
    BioGameState bio;
    uint8_t cell_lo[64 * 64];
    uint8_t pres[64 * 64];
    uint8_t plant_cell[64 * 64];
    uint8_t animal_cell[64 * 64];
    DailyWorldIO io;
    CensusBufferRegistry registry;
    int kill_calls;
} Fx;

static uint8_t *fx_proto_inner(void *ctx, uint8_t *proto) {
    Fx *f = (Fx *)ctx;
    for (int i = 0; i < 32; ++i) {
        if (f->io.zoo[i] == proto)
            return f->io.owned_inner[0][i];
        if (f->io.leaf[i] == proto)
            return f->io.owned_inner[1][i];
    }
    return NULL;
}
static void fx_init(Fx *f, int32_t seed) {
    memset(f, 0, sizeof *f);
    SimState_init(&f->state);
    seed_rng(&f->rng, seed);
    BioGameState_init(&f->bio);
    DailyWorldIO_init(&f->io);
    CensusBufferRegistry_init(&f->registry);
    f->io.state = &f->state;
    f->io.rng = &f->rng;
    f->io.weather = &f->weather;
    f->io.bio = &f->bio;
    f->io.cell_lo = f->cell_lo;
    f->io.pres = f->pres;
    f->io.plant_cell = f->plant_cell;
    f->io.animal_cell = f->animal_cell;
    f->io.cols = 64;
    f->io.rows = 64;
    f->io.num_cells = 64 * 64;
    f->io.census_registry = &f->registry;
    f->io.census_buffer.fn = census_buffer_resolve;
    f->io.census_buffer.ctx = &f->registry;
    f->io.proto_inner_of.fn = fx_proto_inner;
    f->io.proto_inner_of.ctx = f;
    f->state.gMarchingMutantNum = 4;
    f->state.gMutationExp = 4;
    f->state.gYear = 3;
}
static void put32(uint8_t *p, size_t off, uint32_t v) {
    p[off] = (uint8_t)v;
    p[off + 1] = (uint8_t)(v >> 8);
    p[off + 2] = (uint8_t)(v >> 16);
    p[off + 3] = (uint8_t)(v >> 24);
}

static void check_daily_defaults(void) {
    static Fx f;
    static uint8_t bank[1024 * 128];
    memset(bank, 0xdd, sizeof bank);
    memset(bank + 384 * 128, 0x22, 40); /* animal lib 0 */
    memset(bank + 896 * 128, 0x33, 40); /* plant lib 0 */
    memset(bank + (0x40 * 4) * 128, 0x22, 40); /* zoo slot 0 */
    fx_init(&f, 2024);
    f.io.tile_bank = bank;
    f.io.tile_bank_tiles = 1024;
    int installed = daily_install_default_owner_hooks(&f.io);
    CHECK(installed == 13, "13 default hooks installed (%d)",
          installed);
    CHECK(daily_install_default_owner_hooks(&f.io) == 0,
          "second install is a no-op");
    /* Initialize two live parents of each kind, then randomize
     * a third slot: mutate/combine/icon defaults must run. */
    for (int i = 0; i < 2; ++i) {
        uint8_t *z = f.io.initialize_species.fn(
            f.io.initialize_species.ctx, true, (int16_t)i, "A");
        uint8_t *l = f.io.initialize_species.fn(
            f.io.initialize_species.ctx, false, (int16_t)i, "P");
        CHECK(z && l, "default initialize slot %d", i);
        put32(z, 4, 10); /* population */
        put32(l, 4, 10);
        put32(l, 8, 3);  /* seeds: pop != seeds = live */
        z[0x31] = 0x40;
        l[0x31] = 0x40;
    }
    CHECK(f.io.zoo[0][0x3ea] == 2,
          "initialize common colour from bank");
    randomize_animal_species(&f.io, 2, true);
    randomize_plant_species(&f.io, 2, true);
    CHECK(f.io.zoo[2] && f.io.zoo[2][1000] == 2,
          "randomize animal via defaults");
    CHECK(f.io.leaf[2] && f.io.leaf[2][1000] == 2,
          "randomize plant via defaults");
    CHECK(f.io.zoo[2][0x3f3] != 0xff &&
              f.io.leaf[2][0x3f3] != 0xff,
          "randomize icon ids assigned");
    CHECK(f.io.presentation.service_songs >= 0,
          "presentation log present");
    /* Dump default with option gates. */
    FILE *tmp = tmpfile();
    CHECK(tmp != NULL, "tmpfile for dump");
    if (tmp) {
        f.io.data_log_on = true;
        f.io.data_log_file = tmp;
        f.io.data_log_options = DUMP_OPT_YEAR; /* yearly only (24-bit word, session 13) */
        daily_owner_dump_species_data(&f.io, f.io.zoo[0], true,
                                      true, 0);
        CHECK(ftell(tmp) == 0, "dump daily gate blocks");
        daily_owner_dump_species_data(&f.io, f.io.zoo[0], true,
                                      false, 0);
        CHECK(ftell(tmp) > 0, "dump yearly writes");
        fclose(tmp);
        f.io.data_log_file = NULL;
    }
    /* Free default: pop-0 no-op, live species zeroes fields
     * and clears plant cells. */
    uint8_t *leaf0 = f.io.leaf[0];
    f.io.plant_cell[10] = 0x80;
    f.io.plant_cell[11] = 0x81;
    int32_t killed =
        daily_owner_free_one_species(&f.io, false, 0, leaf0);
    CHECK(killed == 0, "free without member model kills 0");
    CHECK(f.io.plant_cell[10] == 0 && f.io.plant_cell[11] == 0x81,
          "free clears plant cells of species");
    CHECK(leaf0[8] == 0 && leaf0[0x1c] == 0,
          "free zeroes proto fields");
    CHECK(daily_owner_free_one_species(&f.io, false, 0, leaf0) ==
              0,
          "free pop-0 species is a no-op");
    /* Presentation defaults record without sim effect. */
    f.io.show_disaster_dialog.fn(f.io.show_disaster_dialog.ctx,
                                 7);
    f.io.begin_song.fn(f.io.begin_song.ctx, 3);
    f.io.service_song.fn(f.io.service_song.ctx);
    CHECK(f.io.presentation.disaster_dialogs == 1 &&
              f.io.presentation.last_disaster_dialog == 7 &&
              f.io.presentation.songs_begun == 1 &&
              f.io.presentation.service_songs >= 1,
          "presentation defaults log");
    daily_free_owned_species_storage(&f.io);
    CHECK(f.io.zoo[0] == NULL && f.io.leaf[2] == NULL,
          "owned storage freed and slots cleared");
    CensusBufferRegistry_free(&f.registry);
}

/* ---- disc checks ---------------------------------------------- */
static void check_disc(const char *dir) {
    char path[1024];
    snprintf(path, sizeof path, "%s/GAMES/BREMSBIZ.LIF", dir);
    FILE *probe = fopen(path, "rb");
    if (!probe)
        snprintf(path, sizeof path, "%s/SIMLIFE/GAMES/BREMSBIZ.LIF",
                 dir);
    else
        fclose(probe);
    World w;
    World_init(&w);
    LoadOptions options;
    LoadOptions_init(&options);
    SlString error;
    sl_string_init(&error);
    if (!load_world(path, &w, &error, &options)) {
        CHECK(0, "load BREMSBIZ: %s", sl_string_cstr(&error));
    } else {
        World_run_ticks(&w, 64);
        CHECK(World_checksum(&w) == 0x81bc66b03e2a054dull /* sweep 2: loaded next-ID = count */ /* session 11 expansion slice: proto colour load-remap fix */,
              "BREMSBIZ 64t checksum identity 0x%016llx",
              (unsigned long long)World_checksum(&w));
        /* Save path still serialises after ticks. */
        SlBytes out;
        sl_bytes_init(&out);
        SlString serr;
        sl_string_init(&serr);
        CHECK(World_save_lif(&w, &out, NULL, &serr) &&
                  out.size > 0,
              "save after ticks (%zu bytes)", out.size);
        sl_string_free(&serr);
        sl_bytes_free(&out);
    }
    sl_string_free(&error);
    World_free(&w);
}

int main(int argc, char **argv) {
    check_genome();
    check_icons();
    check_editor();
    check_daily_defaults();
    if (argc >= 2) check_disc(argv[1]);
    printf("session11_biolab_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
