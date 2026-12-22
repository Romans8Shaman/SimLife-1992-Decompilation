/* Session 21 sweep 2: unfinished-evidence regression tests.
 * Save prompt (_CheckSaveGame 7:0x1028), SpeciesLab rename
 * write-back, plague pres pre-pass input (6:0x25ea), |FONT
 * parser, sound trigger table shape, loaded next-ID = member
 * count (disc), BREMSBIZ checksum pin.  See
 * notes/session21_sweep2.md. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "help_viewer.h"
#include "lifemap.h"
#include "main_loop.h"
#include "sound_main.h"
#include "world.h"

static int checks = 0, failures = 0;
#define CHECK(cond, ...)                                                \
    do {                                                                \
        ++checks;                                                       \
        if (!(cond)) {                                                  \
            ++failures;                                                 \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                 \
            printf(__VA_ARGS__);                                        \
            printf("\n");                                               \
        }                                                               \
    } while (0)

/* ---- save prompt -------------------------------------------------- */
typedef struct {
    SimState sim;
    MemorySink sink;
    MainLoop loop;
    int quits, saves, scenarios;
} Fx;
static void fx_quit(void *ctx) { ++((Fx *)ctx)->quits; }
static void fx_scenario(void *ctx) { ++((Fx *)ctx)->scenarios; }
static bool fx_save(void *ctx, bool save_as) {
    (void)save_as;
    ++((Fx *)ctx)->saves;
    return true;
}
static void fx_init(Fx *f, bool with_save) {
    MainLoopHooks hooks;
    memset(f, 0, sizeof *f);
    SimState_init(&f->sim);
    MemorySink_init(&f->sink, 22050, 1);
    MainLoopHooks_init(&hooks);
    hooks.quit.fn = fx_quit;
    hooks.quit.ctx = f;
    hooks.new_scenario.fn = fx_scenario;
    hooks.new_scenario.ctx = f;
    if (with_save) {
        hooks.save_game.fn = fx_save;
        hooks.save_game.ctx = f;
    }
    MainLoop_init(&f->loop, &f->sim, MemorySink_as_sink(&f->sink),
                  &hooks);
}
static void fx_free(Fx *f) {
    MainLoop_free(&f->loop);
    MemorySink_free(&f->sink);
}
static void test_save_prompt(void) {
    Fx f;
    /* Cancel aborts quit. */
    fx_init(&f, true);
    CHECK(MainLoop_show_save_prompt(
              &f.loop, MainModalPending_SavePromptQuit),
          "prompt shows");
    CHECK(MainLoop_modal_open(&f.loop), "modal open");
    CHECK(MainLoop_dismiss_modal(&f.loop, 2) == 0, "cancel ret 0");
    CHECK(f.quits == 0 && f.saves == 0, "cancel: no quit/save");
    /* No quits without saving. */
    CHECK(MainLoop_show_save_prompt(
              &f.loop, MainModalPending_SavePromptQuit),
          "prompt reshows");
    CHECK(MainLoop_dismiss_modal(&f.loop, 7) == 1, "no ret 1");
    CHECK(f.quits == 1 && f.saves == 0, "no: quit, no save");
    /* Yes saves then proceeds (new scenario). */
    CHECK(MainLoop_show_save_prompt(
              &f.loop, MainModalPending_SavePromptNewScenario),
          "scenario prompt");
    CHECK(MainLoop_dismiss_modal(&f.loop, 6) == 1, "yes ret 1");
    CHECK(f.saves == 1 && f.scenarios == 1, "yes: save+scenario");
    fx_free(&f);
    /* Yes with no save hook aborts (cannot save). */
    fx_init(&f, false);
    CHECK(MainLoop_show_save_prompt(
              &f.loop, MainModalPending_SavePromptQuit),
          "prompt no hook");
    CHECK(MainLoop_dismiss_modal(&f.loop, 6) == 0,
          "yes no hook ret 0");
    CHECK(f.quits == 0, "yes no hook: no quit");
    fx_free(&f);
}

/* ---- rename write-back -------------------------------------------- */
static uint8_t g_proto[1012];
static bool fx_resolve(void *ctx, bool plant, int idx,
                       uint8_t **proto, uint8_t **inner) {
    (void)ctx; (void)plant; (void)idx;
    *proto = g_proto;
    *inner = NULL;
    return true;
}
static void test_rename(void) {
    Fx f;
    MainLoopSpeciesLabHooks lab;
    fx_init(&f, true);
    memset(g_proto, 0, sizeof g_proto);
    memcpy(g_proto + 0xc, "OldName", 8);
    MainLoopSpeciesLabHooks_init(&lab);
    lab.resolve_species = fx_resolve;
    MainLoop_set_species_lab_hooks(&f.loop, &lab);
    f.loop.panel.lab_rename_active = true;
    snprintf(f.loop.panel.lab_rename_text,
             sizeof f.loop.panel.lab_rename_text,
             "ABCDEFGHIJKLMNOPQRSTUVWXYZ");
    CHECK(MainLoop_on_char(&f.loop, '\r'), "enter consumed");
    CHECK(strcmp((char *)g_proto + 0xc, "ABCDEFGHIJKLMNO") == 0,
          "proto name capped 15: %s", g_proto + 0xc);
    CHECK(!f.loop.panel.lab_rename_active, "rename closed");
    /* Esc cancels without write-back. */
    f.loop.panel.lab_rename_active = true;
    snprintf(f.loop.panel.lab_rename_text,
             sizeof f.loop.panel.lab_rename_text, "Nope");
    CHECK(MainLoop_on_char(&f.loop, 0x1b), "esc consumed");
    CHECK(strcmp((char *)g_proto + 0xc, "ABCDEFGHIJKLMNO") == 0,
          "esc keeps proto name");
    fx_free(&f);
}

/* ---- plague pre-pass input ---------------------------------------- */
static void test_plague(void) {
    MapLayersView view;
    MapModes modes;
    uint8_t pres[4] = {0, 0, 0, 0};
    uint8_t plague[4] = {0, 1, 0, 0};
    MapLayersView_init(&view);
    MapModes_init(&modes);
    view.pres = pres;
    view.pres_size = 4;
    view.plague_cells = plague;
    view.plague_cells_size = 4;
    modes.plague_in_progress = 1;
    CHECK(get_map_cell_values(&view, &modes, 1, 0, 1).plague_here,
          "member-state plague cell");
    CHECK(!get_map_cell_values(&view, &modes, 0, 0, 0).plague_here,
          "clean cell");
    modes.plague_in_progress = 0;
    CHECK(!get_map_cell_values(&view, &modes, 1, 0, 1).plague_here,
          "gated by plague_in_progress");
    /* pres bit alone still works. */
    modes.plague_in_progress = 1;
    pres[2] = 0x80;
    view.plague_cells = NULL;
    view.plague_cells_size = 0;
    CHECK(get_map_cell_values(&view, &modes, 2, 0, 2).plague_here,
          "pres bit plague");
}

/* ---- |FONT synthetic ---------------------------------------------- */
static void test_font(void) {
    WinHelpFile h;
    WinHelpFonts fonts;
    WinHelpEntry e;
    /* payload: hdr 2 faces,1 desc, names@8, desc@48 */
    uint8_t payload[8 + 40 + 11];
    memset(payload, 0, sizeof payload);
    payload[0] = 2; payload[2] = 1; payload[4] = 8;
    payload[6] = 48;
    memcpy(payload + 8, "Helv", 5);
    memcpy(payload + 28, "Courier", 8);
    payload[48] = 1; payload[49] = 20; payload[50] = 3;
    WinHelpFile_init(&h);
    sl_bytes_resize(&h.data, 9 + sizeof payload);
    memcpy(h.data.data + 9, payload, sizeof payload);
    WinHelpEntry_init(&e);
    sl_string_assign(&e.name, "|FONT");
    e.offset = 0;
    e.used = sizeof payload;
    SL_VEC_PUSH(h.entries, e);
    CHECK(winhelp_fonts(&h, &fonts), "fonts parse");
    CHECK(fonts.face_count == 2 &&
              strcmp(fonts.faces[0], "Helv") == 0 &&
              strcmp(fonts.faces[1], "Courier") == 0,
          "face names");
    CHECK(fonts.descriptor_count == 1 &&
              fonts.descriptors[0].face_index == 1 &&
              fonts.descriptors[0].size_halfpoints == 20,
          "descriptor");
    WinHelpFile_free(&h);
}

/* ---- sound trigger table shape ------------------------------------ */
static void test_triggers(void) {
    size_t n = 0;
    const SoundTrigger *t = sound_trigger_table(&n);
    CHECK(t != NULL && n == 62, "62 sites, got %zu", n);
    CHECK(sound_trigger_count_of_kind(SoundTrigger_Sfx) == 23,
          "23 sfx");
    CHECK(sound_trigger_count_of_kind(SoundTrigger_BeginSong) == 23,
          "23 begin");
    CHECK(sound_trigger_count_of_kind(SoundTrigger_EndSong) == 9,
          "9 end");
    CHECK(sound_trigger_count_of_kind(SoundTrigger_StopSong) == 1,
          "1 stop");
    CHECK(sound_trigger_count_of_kind(SoundTrigger_Beep) == 6,
          "6 beep");
}

/* ---- disc: loaded next-ID + checksum ------------------------------ */
static void test_disc(const char *disc) {
    char path[1024];
    World w;
    SlString err;
    size_t s, i;
    snprintf(path, sizeof path, "%s/SIMLIFE/GAMES/BREMSBIZ.LIF",
             disc);
    World_init(&w);
    sl_string_init(&err);
    if (!load_world(path, &w, &err, NULL)) {
        printf("skip disc: %s\n", sl_string_cstr(&err));
        sl_string_free(&err);
        World_free(&w);
        return;
    }
    for (s = 0; s < w.zoo_protos.size; ++s) {
        long cnt = 0;
        const uint8_t *proto = w.zoo_protos.data[s].bytes;
        long nid = proto[0x1c] | (proto[0x1d] << 8) |
                   (proto[0x1e] << 16) | ((long)proto[0x1f] << 24);
        for (i = 0; i < w.animal_member_species.size; ++i)
            if (w.animal_member_species.data[i] == s &&
                (w.animal_member_model.data[i * 0x26 + 8] & 1))
                ++cnt;
        CHECK(nid == cnt,
              "animal sp%zu next-id %ld == count %ld", s, nid,
              cnt);
    }
    World_run_ticks(&w, 64);
    CHECK(World_checksum(&w) == 0x81bc66b03e2a054dull,
          "BREMSBIZ 64t checksum %016llx",
          (unsigned long long)World_checksum(&w));
    /* Save round-trip byte identity. */
    {
        SlBytes saved, saved2;
        World w2;
        sl_bytes_init(&saved);
        sl_bytes_init(&saved2);
        CHECK(World_save_lif(&w, &saved, NULL, &err),
              "save: %s", sl_string_cstr(&err));
        World_init(&w2);
        CHECK(load_world_from_lif_bytes(&saved, &w2, &err, NULL),
              "reload: %s", sl_string_cstr(&err));
        CHECK(World_save_lif(&w2, &saved2, NULL, &err),
              "resave: %s", sl_string_cstr(&err));
        CHECK(saved.size == saved2.size &&
                  memcmp(saved.data, saved2.data, saved.size) == 0,
              "save round-trip byte-identical");
        World_free(&w2);
        sl_bytes_free(&saved);
        sl_bytes_free(&saved2);
    }
    sl_string_free(&err);
    World_free(&w);
}

int main(int argc, char **argv) {
    test_save_prompt();
    test_rename();
    test_plague();
    test_font();
    test_triggers();
    if (argc > 1) test_disc(argv[1]);
    printf("session21_sweep2: %d checks, %d failures\n", checks,
           failures);
    return failures ? 1 : 0;
}
