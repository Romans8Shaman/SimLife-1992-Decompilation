/* Session 28 item 2: deferred features regressions. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "dump.h"
#include "main_loop.h"
#include "platform.h"
#include "shim/win16_shim.h"
#include "world.h"

static int checks = 0, failures = 0;
#define CHECK(cond, ...) do { ++checks; if (!(cond)) { ++failures; \
    printf("FAIL %s:%d ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

static void test_datalog_dialog(void) {
    DumpLogDialog d;
    DumpLogDialog_init(&d, DUMP_OPT_ALL, "SIMLIFE.DTL");
    CHECK(DumpLogDialog_checkbox_bit(0x6d) == DUMP_OPT_NOTE,
          "NOTE bit");
    CHECK(DumpLogDialog_checkbox_bit(0x7c) == DUMP_OPT_GENE,
          "GENE bit");
    CHECK(DumpLogDialog_checkbox_bit(0x82) == DUMP_OPT_APPEND,
          "append bit");
    CHECK(strcmp(DumpLogDialog_checkbox_label(0x77), "DATA") == 0,
          "DATA label");
    /* Toggle NOTE off/on. */
    DumpLogDialog_click(&d, 0x6d, false);
    CHECK(!(d.options & DUMP_OPT_NOTE), "NOTE toggled off");
    DumpLogDialog_click(&d, 0x6d, false);
    CHECK(d.options & DUMP_OPT_NOTE, "NOTE toggled on");
    /* Ctrl-click a set bit: ends clear -> clear all record
     * bits, append preserved (original quirk). */
    DumpLogDialog_click(&d, 0x6e, true);
    CHECK((d.options & 0x1fffeu) == 0, "ctrl-clear all: %x",
          d.options);
    CHECK(d.options & DUMP_OPT_APPEND, "append preserved");
    /* Ctrl-click a clear bit: ends set -> set all. */
    DumpLogDialog_click(&d, 0x6e, true);
    CHECK((d.options & 0x1fffeu) == 0x1fffeu, "ctrl-set all");
    /* Unselect/Select All. */
    DumpLogDialog_click(&d, 0x81, false);
    CHECK((d.options & 0x1fffeu) == 0, "unselect all");
    DumpLogDialog_click(&d, 0x80, false);
    CHECK((d.options & 0x1fffeu) == 0x1fffeu, "select all");
    /* Append toggle has no Ctrl arm. */
    DumpLogDialog_click(&d, 0x82, true);
    CHECK(!(d.options & DUMP_OPT_APPEND), "append off");
    CHECK((d.options & 0x1fffeu) == 0x1fffeu,
          "ctrl-append keeps records");
    /* Never Mind restores snapshot + clears filename. */
    DumpLogDialog_click(&d, 0x6d, false);
    CHECK(DumpLogDialog_click(&d, 2, false) ==
              DumpLogDialog_Cancel,
          "cancel result");
    CHECK(d.options == DUMP_OPT_ALL, "snapshot restored");
    CHECK(d.filename[0] == '\0', "filename cleared");
    /* Empty filename rejected; valid accepted. */
    DumpLogDialog_init(&d, DUMP_OPT_ALL, "");
    CHECK(DumpLogDialog_click(&d, 1, false) ==
              DumpLogDialog_NeedName,
          "need name");
    CHECK(!d.finished, "need-name stays open");
    snprintf(d.filename, sizeof d.filename, "LOG");
    CHECK(DumpLogDialog_click(&d, 1, false) == DumpLogDialog_Ok,
          "ok result");
    CHECK(d.accepted, "accepted");
}

static void test_cursor(void) {
    CHECK(strcmp(shim_cursor_name_for_num(0x3e9),
                 "TEMPERATURE") == 0, "temp cursor");
    CHECK(strcmp(shim_cursor_name_for_num(0x3ef), "FOOD") == 0,
          "food cursor");
    CHECK(strcmp(shim_cursor_name_for_num(0x3fd),
                 "CLOSEDHAND") == 0, "closed hand");
    CHECK(shim_cursor_name_for_num(0) == NULL, "arrow system");
    CHECK(shim_cursor_name_for_num(1) == NULL, "wait system");
    HeadlessPlatform hp;
    HeadlessPlatform_init(&hp);
    Platform *p = HeadlessPlatform_as_platform(&hp);
    uint8_t and_mask[128], xor_mask[128];
    memset(and_mask, 0xff, sizeof and_mask);
    memset(xor_mask, 0, sizeof xor_mask);
    xor_mask[0] = 0x80;
    CHECK(Platform_set_cursor_image(p, 3, 4, and_mask, xor_mask),
          "headless cursor image");
    int system = 0, hx = 0, hy = 0;
    uint64_t sum = 0;
    HeadlessPlatform_cursor_state(&hp, &system, &hx, &hy, &sum);
    CHECK(system == -1 && hx == 3 && hy == 4 && sum != 0,
          "cursor state recorded");
    CHECK(Platform_set_system_cursor(p, 1), "wait cursor");
    HeadlessPlatform_cursor_state(&hp, &system, &hx, &hy, &sum);
    CHECK(system == 1, "wait recorded");
    HeadlessPlatform_free(&hp);
}

static bool make_world(World *w) {
    SlString error;
    LoadOptions opts;
    World_init(w);
    sl_string_init(&error);
    LoadOptions_init(&opts);
    const bool ok = make_empty_world(32, 64, w, &error, &opts);
    sl_string_free(&error);
    LoadOptions_free(&opts);
    return ok;
}

static void test_world_species(void) {
    World w;
    CHECK(make_world(&w), "synthetic world");
    CHECK(World_create_species(&w, true), "create animal 0");
    CHECK(World_create_species(&w, true), "create animal 1");
    CHECK(World_create_species(&w, false), "create plant 0");
    CHECK(w.zoo_protos.size == 2 && w.leaf_protos.size == 1,
          "proto counts");
    const int placed = World_populate_species(&w, true, 1, 20,
                                              0x18, 10);
    CHECK(placed > 0, "populate species 1: %d", placed);
    /* GenePool: real counts sum to alive (discrete gene 5,
     * one bucket per member). */
    uint32_t counts[6], total = 0;
    bool present[6];
    CHECK(World_genepool_alleles(&w, true, 1, 5, counts, &total,
                                 present),
          "genepool ok");
    CHECK(total == (uint32_t)World_species_alive(&w, true, 1),
          "genepool total %u vs alive %zu", total,
          World_species_alive(&w, true, 1));
    CHECK(counts[0] + counts[1] + counts[2] + counts[3] ==
              total,
          "genepool buckets sum");
    CHECK(!World_genepool_alleles(&w, true, 9, 5, counts, &total,
                                  present),
          "genepool bad species rejected");
    /* Save one + set, parse back. */
    SlBytes one, set;
    sl_bytes_init(&one);
    sl_bytes_init(&set);
    CHECK(World_save_species_bytes(&w, true, 1, &one),
          "save one");
    CHECK(one.size == 128 + 512, "one size %zu", one.size); /* padded fork */
    CHECK(memcmp(one.data + 65, "SPAL", 4) == 0, "SPAL type");
    CHECK(World_save_species_bytes(&w, true, -1, &set),
          "save set");
    CHECK(set.size == 128 + 896, "set size %zu", /* padded fork */
          set.size);
    CHECK(memcmp(set.data + 65, "SLAS", 4) == 0, "SLAS type");
    /* Load one appends; kind mismatch rejected. */
    CHECK(World_load_species_bytes(&w, false, false, &one) == -1,
          "kind mismatch rejected");
    CHECK(World_load_species_bytes(&w, true, false, &one) == 1,
          "load one appends");
    CHECK(w.zoo_protos.size == 3, "3 animals after load");
    /* Load set replaces. */
    CHECK(World_load_species_bytes(&w, true, true, &set) == 2,
          "load set replaces");
    CHECK(w.zoo_protos.size == 2, "2 animals after set load");
    /* Delete renumbers: populate species 1, delete 0, the
     * populated species becomes 0 with members intact. */
    const int placed2 = World_populate_species(&w, true, 1, 15,
                                               0x18, 10);
    CHECK(placed2 > 0, "populate again %d", placed2);
    const size_t alive1 = World_species_alive(&w, true, 1);
    CHECK(World_delete_species(&w, true, 0) >= 0, "delete 0");
    CHECK(w.zoo_protos.size == 1, "1 animal after delete");
    CHECK(w.zoo_protos.data[0].bytes[0x3e8] == 0,
          "proto renumbered");
    CHECK(World_species_alive(&w, true, 0) == alive1,
          "members renumbered %zu vs %zu",
          World_species_alive(&w, true, 0), alive1);
    CHECK(World_delete_species(&w, true, 5) == -1,
          "delete bad index");
    CHECK(World_delete_all_species(&w, true) == 1,
          "delete all");
    CHECK(w.zoo_protos.size == 0, "empty after delete all");
    sl_bytes_free(&one);
    sl_bytes_free(&set);
    World_free(&w);
}

typedef struct {
    SimState sim;
    MemorySink sink;
    MainLoop loop;
    int actions[8];
    int last_action;
} Fx;
static bool fx_biolab(void *ctx, int action, bool plant, int sel) {
    Fx *f = ctx;
    (void)plant; (void)sel;
    if (action >= 0 && action < 8) ++f->actions[action];
    f->last_action = action;
    return true;
}
static void fx_click(Fx *f, int object_id) {
    UiEvent ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = MainPanel_window_kind(MainPanel_BioLab);
    ev.object_id = object_id;
    ev.event_word = kEventLeftDown;
    MainLoop_on_panel_event(&f->loop, &ev);
}
static void test_biolab_dispatch(void) {
    Fx f;
    memset(&f, 0, sizeof f);
    SimState_init(&f.sim);
    MemorySink_init(&f.sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    MainLoop_init(&f.loop, &f.sim, MemorySink_as_sink(&f.sink),
                  &hooks);
    MainLoopSpeciesLabHooks lh;
    MainLoopSpeciesLabHooks_init(&lh);
    lh.biolab_action = fx_biolab;
    lh.ctx = &f;
    MainLoop_set_species_lab_hooks(&f.loop, &lh);
    MainLoop_open_panel(&f.loop, MainPanel_BioLab);
    f.loop.panel.bio.species_present[0] = true;
    f.loop.panel.bio.species_index = 0;
    f.sim.gMessagesOn = 0;
    fx_click(&f, 0xc02); /* save set */
    CHECK(f.actions[MainBioLab_SaveSet] == 1, "save set hook");
    fx_click(&f, 0xc07); /* load one */
    CHECK(f.actions[MainBioLab_LoadOne] == 1, "load one hook");
    fx_click(&f, 0xc08); /* save one */
    CHECK(f.actions[MainBioLab_SaveOne] == 1, "save one hook");
    fx_click(&f, 0xc0b); /* delete one, no confirm */
    CHECK(f.actions[MainBioLab_DeleteOne] == 1, "delete hook");
    /* With messages on, delete confirms first. */
    f.sim.gMessagesOn = 1;
    fx_click(&f, 0xc03); /* delete all -> confirm */
    CHECK(f.actions[MainBioLab_DeleteAll] == 0,
          "delete all held for confirm");
    CHECK(MainLoop_modal_open(&f.loop), "confirm modal open");
    MainLoop_dismiss_modal(&f.loop, 1); /* OK/Yes result */
    CHECK(f.actions[MainBioLab_DeleteAll] == 1,
          "delete all after confirm");
    MainLoop_free(&f.loop);
    MemorySink_free(&f.sink);
}

static void test_hold_repeat(void) {
    Fx f;
    memset(&f, 0, sizeof f);
    SimState_init(&f.sim);
    MemorySink_init(&f.sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    MainLoop_init(&f.loop, &f.sim, MemorySink_as_sink(&f.sink),
                  &hooks);
    MainLoop_open_panel(&f.loop, MainPanel_Populate);
    f.loop.panel.populate_count = 10;
    UiEvent ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = MainPanel_window_kind(MainPanel_Populate);
    ev.object_id = 0x60d; /* count +1 */
    ev.event_word = kEventLeftDown;
    MainLoop_on_panel_event(&f.loop, &ev);
    CHECK(f.loop.panel.populate_count == 11, "press +1: %d",
          f.loop.panel.populate_count);
    /* Before delay: no repeat. */
    f.loop.clock_ms += 300;
    CHECK(MainLoop_hold_repeat_tick(&f.loop, true) == 0,
          "no repeat before delay");
    CHECK(f.loop.panel.populate_count == 11, "still 11");
    /* Past delay + several intervals. */
    f.loop.clock_ms += 200;
    const int fired = MainLoop_hold_repeat_tick(&f.loop, true);
    CHECK(fired >= 2, "repeats fired %d", fired);
    CHECK(f.loop.panel.populate_count == 11 + fired,
          "count advanced %d", f.loop.panel.populate_count);
    /* Release stops. */
    f.loop.clock_ms += 1000;
    CHECK(MainLoop_hold_repeat_tick(&f.loop, false) == 0,
          "release stops repeat");
    MainLoop_free(&f.loop);
    MemorySink_free(&f.sink);
}

static void test_disc_cursor(const char *disc) {
    if (!disc) return;
    char path[1024];
    snprintf(path, sizeof path, "%s/SIMLIFE/SIMLIFEW.EXE", disc);
    SlBytes exe;
    sl_bytes_init(&exe);
    if (!sl_read_file(path, &exe)) {
        printf("note: no EXE at %s, cursor disc check skipped\n",
               path);
        sl_bytes_free(&exe);
        return;
    }
    int hx = -1, hy = -1;
    uint8_t and_mask[128], xor_mask[128];
    CHECK(shim_cursor_from_ne(shim_byte_span(exe.data, exe.size),
                              "TEMPERATURE", &hx, &hy, and_mask,
                              xor_mask),
          "decode TEMPERATURE cursor");
    int bits = 0;
    for (int i = 0; i < 128; ++i) bits += xor_mask[i] != 0;
    CHECK(bits > 0, "cursor XOR non-empty");
    CHECK(shim_cursor_from_ne(shim_byte_span(exe.data, exe.size),
                              "HELPCURSOR", &hx, &hy, and_mask,
                              xor_mask),
          "decode HELPCURSOR");
    CHECK(!shim_cursor_from_ne(shim_byte_span(exe.data, exe.size),
                               "NOSUCHCURSOR", &hx, &hy, and_mask,
                               xor_mask),
          "missing cursor rejected");
    sl_bytes_free(&exe);
}

int main(int argc, char **argv) {
    test_datalog_dialog();
    test_cursor();
    test_world_species();
    test_biolab_dispatch();
    test_hold_repeat();
    test_disc_cursor(argc > 1 ? argv[1] : NULL);
    printf("session28_item2_test: %d checks, %d failures\n",
           checks, failures);
    return failures ? 1 : 0;
}
