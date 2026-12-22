/* Session 19 bughunt 3: seeded random UI state-machine fuzzing.
 *
 * Drives the real MainLoop + GameInputHandler through the same
 * event-routing order as shipped src/main.c (modal > menu key >
 * menu-engaged char swallow > menu mouse > rename char > census
 * popup hover > SpeciesLab drag > TranslateAccelerator > help
 * viewer keys > shim dispatch), with random sequences mixing
 * targeted object clicks (active panel / ribbon windows), uniform
 * clicks (incl. slightly out of bounds), keys with modifiers
 * (menu Alt/F10/mnemonics/arrows, accelerators, help, tutorial),
 * chars, menu commands (real + wild), direct panel opens, modal
 * shows, help opens, tutorial starts, timer frames, focus and
 * resize.  This is sequence exploration; the single-path coverage
 * of session16 hunt 4 / session17 hunt 7 / session18 is not
 * repeated as assertions here.
 *
 * With a disc dir argv the fixture is the shipped configuration:
 * BREMSBIZ world, real WINGALF windows/objects/menus/popups,
 * real 62-entry NE accelerator table, SL31.HLP loaded (as
 * main.c now does beside --data; hunt 3 fixed the pre-existing
 * --help-topic-only load), SpeciesLab hooks resolving live
 * protos, census menu-items provider, disaster bodies applied to
 * the world, timer frames ticking the world.  Without disc data
 * a synthetic menu bar / accelerator table / lab protos keep the
 * short ctest mode meaningful.
 *
 * Invariants after every event (cheap tier): panel/menu/modal/
 * tutor/popup/lab state indices in range, sim_stop_depth >= 0,
 * modal queue bounded, speed in 0..4, rename text NUL-terminated.
 * Periodic probes (every 997 events and at sequence end):
 *   - modal dismissible: Enter/Space/Tab/Esc sequence (bounded)
 *     clears every queued modal; sim_stop_depth returns to the
 *     pre-probe quirk level or lower, never negative.
 *   - soft-lock escape: a bounded escape sequence (modal keys,
 *     menu Esc x3, help Esc, rename Esc, right-click help-mode
 *     off, close panel via Edit menu byte, timer frames) returns
 *     to no modal / no menu / no help viewer / no rename / no
 *     census popup / no panel.  Tutorial may stay active (it is
 *     a documented state, exitable via tutor menu when installed
 *     or by completion; probed separately).
 *   - panel framebuffer restore: draw map-only baseline, open
 *     each panel + draw, close, redraw baseline -- byte-identical
 *     (the port redraws the whole frame; nothing may leak).
 *   - help opens (contents + a context id) and Esc closes, when
 *     help data is loaded.
 *   - tutorial: start (if inactive) then timer frames; curr_msg
 *     stays in [0, kLastMsg] and the tutor-menu exit path is
 *     exercised when the tutorial menu is installed.
 * Probes perturb state by design; the sequence continues from
 * the escaped state, which is itself part of the exploration.
 *
 * Env gating (ctest stays short):
 *   SIMLIFE_UI_FUZZ_EVENTS=N   events per sequence (default 4000)
 *   SIMLIFE_UI_FUZZ_SEEDS=N    sequences (default 3)
 *   SIMLIFE_UI_FUZZ_SEED0=N    first seed (default 1)
 *   SIMLIFE_UI_FUZZ_REPLAY=seed:count  one sequence, exactly
 *                              count generated events (minimiser)
 * A failure prints seed + event index + the event + state, so
 * REPLAY with count=index+1 reproduces the prefix.
 */
#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c_util.h"
#include "input_handlers.h"
#include "main_loop.h"
#include "menu_ui.h"
#include "render.h"
#include "shim/win16_shim.h"
#include "sound.h"
#include "tile_set.h"
#include "ui_draw.h"
#include "ui_windows.h"
#include "world.h"

static int g_checks = 0;
static int g_failures = 0;
#define CHECK(cond, ...)                                                \
    do {                                                                \
        ++g_checks;                                                     \
        if (!(cond)) {                                                  \
            ++g_failures;                                               \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                 \
            printf(__VA_ARGS__);                                        \
            printf("\n");                                               \
        }                                                               \
    } while (0)

/* ---- seeded RNG (xorshift64*) ----------------------------------- */
typedef struct { uint64_t s; } Rng;
static uint64_t rng_next(Rng *r) {
    uint64_t x = r->s ? r->s : 0x9e3779b97f4a7c15ULL;
    x ^= x >> 12; x ^= x << 25; x ^= x >> 27;
    r->s = x;
    return x * 0x2545f4914f6cdd1dULL;
}
static int rng_below(Rng *r, int n) {
    return n <= 1 ? 0 : (int)(rng_next(r) % (uint64_t)n);
}
static bool rng_chance(Rng *r, int pct) { return rng_below(r, 100) < pct; }

/* ---- disc assets (loaded once, shared across sequences) --------- */
typedef struct { int index, type; SlBytes payload; } Record;
typedef struct {
    bool have_disc;
    char simlife_dir[1024];
    Record *records; size_t record_count, record_cap;
    WingalfWindows windows;
    WingalfArchive archive;
    DrawContext draw_ctx;
    TileSet tiles;
    SlBytes exe;
    SlBytes hlp;
    bool have_help;
} Assets;

static bool read_all(const char *path, SlBytes *out) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;
    uint8_t buf[8192]; size_t n;
    while ((n = fread(buf, 1, sizeof buf, fp)) > 0)
        sl_bytes_append(out, buf, n);
    fclose(fp);
    return true;
}
static bool file_exists(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (fp) fclose(fp);
    return fp != NULL;
}

static bool assets_load(Assets *a, const char *disc_arg) {
    memset(a, 0, sizeof *a);
    WingalfWindows_init(&a->windows);
    WingalfArchive_init(&a->archive);
    DrawContext_init(&a->draw_ctx);
    TileSet_init(&a->tiles);
    sl_bytes_init(&a->exe);
    sl_bytes_init(&a->hlp);
    if (!disc_arg) return false;
    char path[1200];
    snprintf(a->simlife_dir, sizeof a->simlife_dir, "%s", disc_arg);
    snprintf(path, sizeof path, "%s/WINGALF.DAT", a->simlife_dir);
    if (!file_exists(path)) {
        snprintf(a->simlife_dir, sizeof a->simlife_dir, "%s/SIMLIFE",
                 disc_arg);
        snprintf(path, sizeof path, "%s/WINGALF.DAT", a->simlife_dir);
        if (!file_exists(path)) return false;
    }
    SlBytes dat, ndx;
    sl_bytes_init(&dat); sl_bytes_init(&ndx);
    snprintf(path, sizeof path, "%s/WINGALF.DAT", a->simlife_dir);
    bool ok = read_all(path, &dat);
    snprintf(path, sizeof path, "%s/WINGALF.NDX", a->simlife_dir);
    ok = ok && read_all(path, &ndx);
    if (!ok) { sl_bytes_free(&dat); sl_bytes_free(&ndx); return false; }
    /* Records (menus/popups/songs) as in session18_test. */
    if (ndx.size >= 4) {
        const uint32_t count = (uint32_t)ndx.data[0] |
            ((uint32_t)ndx.data[1] << 8) | ((uint32_t)ndx.data[2] << 16) |
            ((uint32_t)ndx.data[3] << 24);
        for (uint32_t i = 0; i < count; ++i) {
            const size_t e = 20 + (size_t)i * 8;
            if (e + 8 > ndx.size) break;
            const uint32_t off = (uint32_t)ndx.data[e] |
                ((uint32_t)ndx.data[e + 1] << 8) |
                ((uint32_t)ndx.data[e + 2] << 16) |
                ((uint32_t)ndx.data[e + 3] << 24);
            Record rec;
            rec.index = ndx.data[e + 4] | (ndx.data[e + 5] << 8);
            rec.type = ndx.data[e + 6];
            const size_t pos = 14 + off;
            if (pos + 10 > dat.size) continue;
            const size_t size =
                dat.data[pos + 6] | ((size_t)dat.data[pos + 7] << 8);
            if (pos + 10 + size > dat.size) continue;
            sl_bytes_init(&rec.payload);
            sl_bytes_append(&rec.payload, dat.data + pos + 10, size);
            if (a->record_count == a->record_cap) {
                a->record_cap = a->record_cap ? a->record_cap * 2 : 256;
                a->records = realloc(a->records,
                    a->record_cap * sizeof *a->records);
            }
            a->records[a->record_count++] = rec;
        }
    }
    SlString error; sl_string_init(&error);
    SlBytes dat_copy; sl_bytes_init(&dat_copy);
    sl_bytes_append(&dat_copy, dat.data, dat.size);
    ok = parse_wingalf_archive(&dat_copy,
             sl_const_byte_span(ndx.data, ndx.size), &a->archive,
             &error) &&
         parse_wingalf_windows(
             sl_const_byte_span(a->archive.dat.data,
                                a->archive.dat.size),
             sl_const_byte_span(ndx.data, ndx.size), &a->windows,
             &error);
    if (ok) {
        recalc_windows(&a->windows, false); /* as main.c registers */
        a->draw_ctx.archive = &a->archive;
        parse_win_colors(&a->archive, true, &a->draw_ctx.colors);
        load_ui_fonts(a->simlife_dir, &a->draw_ctx.fonts);
        SlString tile_error; sl_string_init(&tile_error);
        tile_set_load_wingalf(&a->tiles, &a->archive, &tile_error);
        sl_string_free(&tile_error);
    }
    sl_string_free(&error);
    sl_bytes_free(&dat_copy);
    sl_bytes_free(&dat); sl_bytes_free(&ndx);
    if (!ok) return false;
    snprintf(path, sizeof path, "%s/SIMLIFEW.EXE", a->simlife_dir);
    read_all(path, &a->exe);
    snprintf(path, sizeof path, "%s/SL31.HLP", a->simlife_dir);
    a->have_help = read_all(path, &a->hlp);
    a->have_disc = true;
    printf("uifuzz: disc %s windows=%zu objects=%zu records=%zu "
           "help=%d exe=%zu\n", a->simlife_dir, a->windows.windows.size,
           WingalfWindows_object_count(&a->windows), a->record_count,
           (int)a->have_help, a->exe.size);
    return true;
}
static void assets_free(Assets *a) {
    for (size_t i = 0; i < a->record_count; ++i)
        sl_bytes_free(&a->records[i].payload);
    free(a->records);
    DrawContext_free(&a->draw_ctx);
    WingalfWindows_free(&a->windows);
    WingalfArchive_free(&a->archive);
    TileSet_free(&a->tiles);
    sl_bytes_free(&a->exe);
    sl_bytes_free(&a->hlp);
}
static const Record *find_record(const Assets *a, int type, int index) {
    for (size_t i = 0; i < a->record_count; ++i)
        if (a->records[i].type == type && a->records[i].index == index)
            return &a->records[i];
    return NULL;
}

/* ---- fixture ----------------------------------------------------- */
typedef struct {
    Assets *assets;
    bool have_world;
    World world;
    SimState fallback_sim;
    SimRng fallback_rng;
    NullSink sink;
    MainLoop loop;
    GameInputHandler input;
    TileSet tiles; /* per-sequence copy (lab edits mutate) */
    int surface_w, surface_h;
    bool mouse_left_down;
    /* hook counters */
    uint64_t quits, saves, menu_actions, disasters, unrouted,
        dialog_actions_seen, apply_tools, inspects, single_steps,
        tutor_msgs, beeps;
    /* synthetic lab protos (no-disc mode) */
    uint8_t synth_proto[1012];
    uint8_t synth_inner[58];
    bool zoo_present[32], leaf_present[32];
} Fixture;

static Fixture *g_fixture; /* shim handler ctx trampoline */

static bool fx_load_bar(void *ctx, int id, MenuBar *out) {
    Fixture *f = ctx;
    if (f->assets->have_disc) {
        const Record *r = find_record(f->assets, 6, id);
        if (!r) return false;
        parse_menu_bar(sl_const_byte_span(r->payload.data,
                                          r->payload.size), out);
        return out->ok;
    }
    /* Synthetic bar (session18 shape, compact): File/Speed/Windows
     * with a census submenu popup 33. */
    static const char *const titles[] = {"&File", "S&peed", "&Windows"};
    static const char *const m0[] = {"&About", "---", "&New\tCtrl+N",
        "&Load", "&Save", "Save &As", "---", "&Quit"};
    static const char *const m1[] = {"&Pause", "&Fast"};
    static const char *const m2[] = {"&Census#33", "&Map"};
    static const char *const *const menus[] = {m0, m1, m2};
    static const size_t counts[] = {8, 2, 2};
    const size_t n = 3;
    size_t top = (n + 2) * 4, lists = (n + 1) * 4;
    for (size_t i = 0; i < n; ++i) lists += (counts[i] + 1) * 4;
    size_t total = top + lists;
    for (size_t i = 0; i < n; ++i) total += strlen(titles[i]) + 1;
    for (size_t i = 0; i < n; ++i)
        for (size_t j = 0; j < counts[i]; ++j)
            total += strlen(menus[i][j]) + 1;
    SlBytes payload; sl_bytes_init(&payload);
    sl_bytes_resize(&payload, total);
    size_t list_at = top, at = top + lists;
    #define PUT32(at_, v_) do { uint32_t v__ = (v_); \
        payload.data[at_] = (uint8_t)v__; \
        payload.data[(at_) + 1] = (uint8_t)(v__ >> 8); \
        payload.data[(at_) + 2] = (uint8_t)(v__ >> 16); \
        payload.data[(at_) + 3] = (uint8_t)(v__ >> 24); } while (0)
    PUT32(0, (uint32_t)list_at);
    for (size_t i = 0; i < n; ++i) {
        PUT32(list_at + i * 4, (uint32_t)at);
        memcpy(payload.data + at, titles[i], strlen(titles[i]) + 1);
        at += strlen(titles[i]) + 1;
    }
    list_at += (n + 1) * 4;
    for (size_t m = 0; m < n; ++m) {
        PUT32((m + 1) * 4, (uint32_t)list_at);
        for (size_t j = 0; j < counts[m]; ++j) {
            PUT32(list_at + j * 4, (uint32_t)at);
            memcpy(payload.data + at, menus[m][j],
                   strlen(menus[m][j]) + 1);
            at += strlen(menus[m][j]) + 1;
        }
        list_at += (counts[m] + 1) * 4;
    }
    #undef PUT32
    parse_menu_bar(sl_const_byte_span(payload.data, payload.size), out);
    sl_bytes_free(&payload);
    return out->ok;
}
static bool fx_load_popup(void *ctx, int id, PopupMenu *out) {
    Fixture *f = ctx;
    if (f->assets->have_disc) {
        const Record *r = find_record(f->assets, 6, id);
        if (!r) return false;
        parse_popup(sl_const_byte_span(r->payload.data,
                                       r->payload.size), out);
        return out->ok;
    }
    if (id != 33) return false;
    static const uint8_t bytes[] = {0, 4, 6, 'C', 'e', 'n', 's', 'u',
        's', 7, '&', 'G', 'r', 'a', 'p', 'h', 's', 1, '-',
        8, '&', 'H', 'i', 's', 't', 'o', 'r', 'y'};
    parse_popup(sl_const_byte_span(bytes, sizeof bytes), out);
    return out->ok;
}
static bool fx_load_song(void *ctx, int id, SlBytes *out) {
    Fixture *f = ctx;
    const Record *r = find_record(f->assets, 20, id);
    if (!r) return false;
    sl_bytes_assign(out, &r->payload);
    return true;
}
static bool fx_load_sfx(void *ctx, int index, SlBytes *out, int *type) {
    Fixture *f = ctx;
    static const int types[2] = {51, 5};
    for (int t = 0; t < 2; ++t) {
        const Record *r = find_record(f->assets, types[t], index);
        if (r) { sl_bytes_assign(out, &r->payload); *type = types[t];
                 return true; }
    }
    return false;
}
static void fx_tick(void *ctx, int ticks) {
    Fixture *f = ctx;
    if (f->have_world && ticks > 0) World_run_ticks(&f->world, ticks);
}
static void fx_quit(void *ctx) { ++((Fixture *)ctx)->quits; }
static bool fx_save(void *ctx, bool save_as) {
    (void)save_as; ++((Fixture *)ctx)->saves;
    return true;
}
static void fx_menu_action(void *ctx, const MenuEvent *ev) {
    (void)ev; ++((Fixture *)ctx)->menu_actions;
}
static void fx_disaster(void *ctx, int id, bool on) {
    Fixture *f = ctx;
    ++f->disasters;
    if (f->have_world) World_apply_disaster_command(&f->world, id, on);
}
static void fx_unrouted(void *ctx, int id) {
    (void)id; ++((Fixture *)ctx)->unrouted;
}
static void fx_tutor_msg(void *ctx, const TutorState *st) {
    (void)st; ++((Fixture *)ctx)->tutor_msgs;
}
static void fx_beep(void *ctx) { ++((Fixture *)ctx)->beeps; }
static bool fx_census_menu_items(void *ctx, int resource,
                                 const uint8_t **payload, size_t *size) {
    Fixture *f = ctx;
    const Record *r = find_record(f->assets, 6, resource);
    if (!r) return false;
    *payload = r->payload.data;
    *size = r->payload.size;
    return true;
}
static bool fx_lab_resolve(void *ctx, bool plant_mode, int species,
                           uint8_t **proto, uint8_t **inner) {
    Fixture *f = ctx;
    *proto = NULL; *inner = NULL;
    if (!f->have_world) {
        if (species < 0 || species > 31) return false;
        *proto = f->synth_proto;
        *inner = f->synth_inner;
        return true;
    }
    if (species < 0 || species > 31) return false;
    World *w = &f->world;
    if (plant_mode) {
        if ((size_t)species >= w->leaf_protos.size) return false;
        *proto = w->leaf_protos.data[species].bytes;
        if (w->leaf_proto_inner.size >= (size_t)(species + 1) * 58)
            *inner = w->leaf_proto_inner.data + (size_t)species * 58;
    } else {
        if ((size_t)species >= w->zoo_protos.size) return false;
        *proto = w->zoo_protos.data[species].bytes;
        if (w->zoo_proto_inner.size >= (size_t)(species + 1) * 58)
            *inner = w->zoo_proto_inner.data + (size_t)species * 58;
    }
    return true;
}
static void fx_lab_edited(void *ctx) {
    Fixture *f = ctx;
    if (f->have_world && TileSet_loaded(&f->tiles))
        World_set_species_tile_bank(&f->world, f->tiles.tiles.data,
                                    TILE_SET_BANK_TILES);
}
static void fx_single_step(void *ctx) {
    Fixture *f = ctx;
    ++f->single_steps;
    if (f->have_world && !MainLoop_modal_open(&f->loop))
        World_run_ticks(&f->world, 1);
}
static void fx_inspect(void *ctx, int cx, int cy, int cell) {
    Fixture *f = ctx; (void)cx; (void)cy; (void)cell;
    ++f->inspects;
    if (!MainLoop_modal_open(&f->loop))
        MainLoop_on_edit_tool_use(&f->loop, 1);
}
static void fx_apply_tool(void *ctx, int tool, int cx, int cy, int cell) {
    Fixture *f = ctx; (void)cx; (void)cy; (void)cell;
    ++f->apply_tools;
    /* main.c applies terrain/edit tool bodies to the layers here;
     * those bodies are hunted elsewhere -- the state machine only
     * needs the tutor producer + counting (documented limit). */
    if (!MainLoop_modal_open(&f->loop))
        MainLoop_on_edit_tool_use(&f->loop, tool);
}
static Win16_Long fx_shim_handler(void *ctx, const Win16Msg *msg,
                                  const Win16InputAction *action) {
    return GameInputHandler_handle((GameInputHandler *)ctx, msg, action);
}

/* Simplified sync_panel_data (main.c): presence/counts/census
 * proc state from the live world; graph series from alive totals. */
static void fixture_sync_panel(Fixture *f) {
    if (!f->have_world) return;
    World *w = &f->world;
    const bool plant_mode = f->loop.panel.bio.plant_mode;
    const size_t species = plant_mode ? w->plant_records.size
                                      : w->animal_records.size;
    bool present[32];
    for (int i = 0; i < 32; ++i) present[i] = (size_t)i < species;
    MainLoop_set_panel_species(&f->loop, plant_mode, present,
                               f->loop.panel.bio.species_index);
    uint32_t counts[64] = {0};
    for (size_t i = 0; i < w->animal_member_species.size; ++i)
        if (w->animal_member_species.data[i] < 64)
            counts[w->animal_member_species.data[i]]++;
    MainLoop_set_census_counts(&f->loop, counts, 24, true);
    for (int i = 0; i < 32; ++i) {
        f->zoo_present[i] = (size_t)i < w->zoo_protos.size;
        f->leaf_present[i] = (size_t)i < w->leaf_protos.size;
    }
    f->loop.panel.census_state.zoo_present = f->zoo_present;
    f->loop.panel.census_state.leaf_present = f->leaf_present;
    f->loop.panel.census_state.num_animal_species =
        (int)w->animal_records.size;
    f->loop.panel.census_state.num_plant_species =
        (int)w->plant_records.size;
    if (w->has_bio)
        f->loop.panel.census_state.history_events = w->bio.gHistEvent;
    uint32_t series[50];
    for (int i = 0; i < 50; ++i) series[i] = (uint32_t)(i * 7 % 113);
    for (int s = 0; s < 4; ++s)
        MainLoop_set_graph_series(&f->loop, s, series, 50);
}

static bool fixture_init(Fixture *f, Assets *assets) {
    memset(f, 0, sizeof *f);
    f->assets = assets;
    f->surface_w = 640; f->surface_h = 480;
    SimState_init(&f->fallback_sim);
    SimRng_init(&f->fallback_rng);
    SimRng_set_qrand_seed(&f->fallback_rng, 12345);
    World_init(&f->world);
    TileSet_init(&f->tiles);
    if (assets->have_disc) {
        char path[1200];
        snprintf(path, sizeof path, "%s/GAMES/BREMSBIZ.LIF",
                 assets->simlife_dir);
        LoadOptions options; LoadOptions_init(&options);
        SlString error; sl_string_init(&error);
        f->have_world = load_world(path, &f->world, &error, &options);
        if (!f->have_world)
            printf("uifuzz: BREMSBIZ load failed: %s\n",
                   error.data ? error.data : "?");
        sl_string_free(&error);
        TileSet_copy(&f->tiles, &assets->tiles);
        for (size_t slot = 0; slot < f->world.animal_records.size &&
             slot < TILE_SET_SPECIES_SLOTS; ++slot)
            tile_set_load_species_record(&f->tiles,
                &f->world.animal_records.data[slot], (int)slot, 0);
        for (size_t slot = 0; slot < f->world.plant_records.size &&
             slot < TILE_SET_SPECIES_SLOTS; ++slot)
            tile_set_load_species_record(&f->tiles,
                &f->world.plant_records.data[slot], (int)slot, 0);
    } else {
        tile_set_clear(&f->tiles); /* allocates a blank bank */
        memset(f->synth_proto, 0x20, sizeof f->synth_proto);
        memcpy(f->synth_proto + 0xc, "FuzzSpecies", 12);
    }
    NullSink_init(&f->sink, 22050, 1);
    MainLoopHooks hooks; MainLoopHooks_init(&hooks);
    hooks.tick_world.fn = fx_tick; hooks.tick_world.ctx = f;
    hooks.quit.fn = fx_quit; hooks.quit.ctx = f;
    hooks.save_game.fn = fx_save; hooks.save_game.ctx = f;
    hooks.menu_action.fn = fx_menu_action; hooks.menu_action.ctx = f;
    hooks.disaster_body.fn = fx_disaster; hooks.disaster_body.ctx = f;
    hooks.do_command_unrouted.fn = fx_unrouted;
    hooks.do_command_unrouted.ctx = f;
    hooks.load_menu_bar.fn = fx_load_bar; hooks.load_menu_bar.ctx = f;
    hooks.load_popup.fn = fx_load_popup; hooks.load_popup.ctx = f;
    hooks.load_song_smf.fn = fx_load_song; hooks.load_song_smf.ctx = f;
    hooks.load_sfx_payload.fn = fx_load_sfx;
    hooks.load_sfx_payload.ctx = f;
    hooks.tutor_message.fn = fx_tutor_msg; hooks.tutor_message.ctx = f;
    hooks.beep.fn = fx_beep; hooks.beep.ctx = f;
    SimState *sim = f->have_world ? &f->world.state : &f->fallback_sim;
    MainLoop_init(&f->loop, sim, NullSink_as_sink(&f->sink), &hooks);
    {
        CensusProcHooks ch; CensusProcHooks_init(&ch);
        ch.menu_items.fn = fx_census_menu_items; ch.menu_items.ctx = f;
        MainLoop_set_census_hooks(&f->loop, &ch);
    }
    {
        MainLoopSpeciesLabHooks lh; MainLoopSpeciesLabHooks_init(&lh);
        lh.tiles = &f->tiles;
        lh.rng = f->have_world ? &f->world.rng : &f->fallback_rng;
        lh.resolve_species = fx_lab_resolve;
        lh.edited = fx_lab_edited;
        lh.ctx = f;
        MainLoop_set_species_lab_hooks(&f->loop, &lh);
    }
    if (assets->have_help)
        MainLoop_load_help(&f->loop,
            sl_const_byte_span(assets->hlp.data, assets->hlp.size));
    InputHooks ih; MainLoop_make_input_hooks(&f->loop, &ih);
    ih.single_step.fn = fx_single_step; ih.single_step.ctx = f;
    ih.inspect_cell.fn = fx_inspect; ih.inspect_cell.ctx = f;
    ih.apply_tool.fn = fx_apply_tool; ih.apply_tool.ctx = f;
    GameInputHandler_init(&f->input, sim, &ih);
    if (f->have_world) {
        f->input.edit_view.cols = f->world.cols;
        f->input.edit_view.rows = f->world.rows;
        f->input.edit_view.cols_exp = 0;
        while ((1 << (f->input.edit_view.cols_exp + 1)) <=
               f->world.cols)
            ++f->input.edit_view.cols_exp;
    }
    MainLoop_bind_input(&f->loop, &f->input);
    shim_reset();
    {
        ShimGameInputHandler h;
        h.fn = fx_shim_handler; h.ctx = &f->input;
        shim_set_game_input_handler(h);
    }
    if (assets->have_disc) {
        for (size_t i = 0; i < assets->windows.windows.size; ++i)
            register_window_objects(&f->input,
                &assets->windows.windows.data[i], false);
        MainLoop_set_panel_windows(&f->loop, &assets->windows);
    }
    if (!MainLoop_install_menu_bar(&f->loop, 0)) return false;
    if (assets->have_disc && assets->exe.size > 0) {
        int dialogs = 0;
        const Haccel accel = shim_load_ne_ui_resources(
            shim_byte_span(assets->exe.data, assets->exe.size),
            &dialogs);
        if (accel != 0) MainLoop_set_accelerator(&f->loop, (int)accel);
    } else {
        static const uint8_t table[] = {
            0x09, 'Q', 0, 0x08, 0xfd, 0x05, '2', 0, 0x12, 0xfd,
            0x80, 0x09, 0, 0xad, 0xfd};
        shim_register_accelerator_table((Haccel)4242,
            shim_byte_span(table, sizeof table));
        MainLoop_set_accelerator(&f->loop, 4242);
    }
    fixture_sync_panel(f);
    g_fixture = f;
    return true;
}
static void fixture_free(Fixture *f) {
    GameInputHandler_free(&f->input);
    MainLoop_free(&f->loop);
    NullSink_free(&f->sink);
    TileSet_free(&f->tiles);
    World_free(&f->world);
    if (g_fixture == f) g_fixture = NULL;
}

/* ---- events ------------------------------------------------------ */
enum {
    EV_KEY, EV_CHAR, EV_MOUSE, EV_TIMER, EV_COMMAND, EV_PANEL,
    EV_MODAL, EV_TUTOR, EV_HELP, EV_FOCUS, EV_RESIZE
};
/* KEY: a=vk, b=mods(1 shift,2 ctrl,4 alt)
 * CHAR: a=char, b=mods
 * MOUSE: a=0 move,1 down,2 up,3 dblclk; b=x,c=y,d=button|(mods<<8)
 * TIMER: a=elapsed ms   COMMAND: a=command   PANEL: a=MainPanel
 * MODAL: a=MainModalKind,b=code/id   HELP: a=0 contents,1 context,b=id
 * FOCUS: a=active   RESIZE: a=w,b=h */
typedef struct { int kind, a, b, c, d; } Event;

static void print_event(const Event *e) {
    printf("event kind=%d a=%d(0x%x) b=%d c=%d d=%d", e->kind, e->a,
           (unsigned)e->a, e->b, e->c, e->d);
}
static void print_state(Fixture *f) {
    printf(" panel=%s modal=%d/%d queue=%d depth=%d menu=%d/%d/%d "
           "help=%d helpmode=%d tutor=0x%x menu_inst=%d popup=%d "
           "rename=%d iconpopup=%d speed=%d surface=%dx%d quits=%" PRIu64,
           MainPanel_name(MainLoop_active_panel(&f->loop)),
           (int)f->loop.modal.open, f->loop.modal.kind,
           f->loop.modal.queue_count, f->loop.sim_stop_depth,
           (int)MainLoop_menu_engaged(&f->loop),
           f->loop.menu_ui.open_menu, f->loop.menu_ui.item,
           (int)MainLoop_help_open(&f->loop), (int)shim_help_mode(),
           (unsigned)f->loop.tutor.state.curr_msg,
           (int)f->loop.tutor.state.menu_installed,
           (int)f->loop.panel.census_state.popup.open,
           (int)f->loop.panel.lab_rename_active,
           (int)f->loop.panel.lab_icon_popup_open,
           (int)f->input.state.sim_speed, f->surface_w, f->surface_h,
           f->quits);
}

/* Coverage counters, accumulated across sequences. */
typedef struct {
    uint64_t events;
    uint64_t by_kind[11];
    uint64_t panel_seen[18];
    uint64_t modal_seen[5];
    uint64_t tutor_msgs_seen[0x560];
    uint64_t menu_engaged_events, help_open_events, popup_open_events,
        rename_events, icon_popup_events, help_mode_events,
        drag_events, probes, probe_events;
    int max_stop_depth, max_queue;
} Coverage;
static Coverage g_cov;

static void apply_panel_layout(Fixture *f) {
    const MainPanel panel = MainLoop_active_panel(&f->loop);
    if (panel == MainPanel_None || !f->assets->have_disc) return;
    const WindowDef *window = WingalfWindows_find(
        &f->assets->windows, (int)MainPanel_window_kind(panel));
    int ox, oy;
    if (window && panel_layout_origin(window, f->surface_w,
                                      f->surface_h, &ox, &oy)) {
        MainLoop_set_panel_origin(&f->loop, ox, oy);
        /* The shipped frame draw (MainLoop_draw_active_panel)
         * syncs the input hit-test origin to the drawn origin;
         * fuzzer events are human-paced, i.e. a frame draws
         * between them, so mirror that sync here.  (Two clicks
         * in one poll batch after a panel switch would still
         * see the stale origin in shipped main -- documented
         * suspected, notes/session19_bughunt3.md.) */
        GameInputHandler_set_active_origin(&f->input, ox, oy);
    }
}
/* One frame draw as main.c: clear, panel, menu, modal, help.
 * (Map drawing itself is hunted elsewhere; baseline is clear.) */
static uint64_t draw_frame(Fixture *f, Framebuffer *fb) {
    Framebuffer_clear(fb, 0);
    if (MainLoop_active_panel(&f->loop) != MainPanel_None) {
        fixture_sync_panel(f);
        apply_panel_layout(f);
        MainLoop_draw_active_panel(&f->loop, fb,
            f->assets->have_disc ? &f->assets->draw_ctx : NULL,
            NULL, NULL);
    }
    MainLoop_draw_menu(&f->loop, fb,
        f->assets->have_disc ? &f->assets->draw_ctx : NULL);
    MainLoop_draw_modal(&f->loop, fb);
    MainLoop_draw_help(&f->loop, fb);
    return Framebuffer_checksum(fb);
}

static void feed_modifiers(int mods) {
    shim_set_key_state(kVkShift, (mods & 1) != 0);
    shim_set_key_state(kVkControl, (mods & 2) != 0);
    shim_set_key_state(kVkMenu, (mods & 4) != 0);
}
/* Route one event exactly as main.c's poll loop does. */
static void route_event(Fixture *f, const Event *e) {
    MainLoop *loop = &f->loop;
    switch (e->kind) {
    case EV_TIMER:
        fixture_sync_panel(f);
        MainLoop_on_timer_frame(loop, (uint64_t)e->a, true);
        return;
    case EV_COMMAND:
        MainLoop_dispatch_command(loop, e->a);
        apply_panel_layout(f);
        return;
    case EV_PANEL:
        MainLoop_open_panel(loop, (MainPanel)e->a);
        apply_panel_layout(f);
        return;
    case EV_MODAL:
        if (e->a == MainModal_Disaster)
            MainLoop_show_disaster_dialog(loop, e->b);
        else if (e->a == MainModal_DisasterOver)
            MainLoop_show_disaster_over_news(loop, e->b, e->b + 1);
        else if (e->a == MainModal_General)
            MainLoop_show_general_dialog(loop, e->b,
                                         MainModalPending_None);
        else if (e->a == MainModal_GeneralStop)
            MainLoop_show_general_stop_dialog(loop);
        return;
    case EV_TUTOR:
        MainLoop_start_tutorial(loop);
        return;
    case EV_HELP:
        if (e->a == 0) MainLoop_open_help_contents(loop);
        else MainLoop_open_help_context(loop, (uint32_t)e->b);
        return;
    case EV_FOCUS:
        MainLoop_set_app_active(loop, e->a != 0);
        if (!e->a) {
            for (int vk = 0; vk < 256; ++vk)
                shim_set_key_state(vk, false);
            /* Sweep 3 main.c mirror: focus loss cancels
             * menu/drag/popup transients + held object. */
            MainLoop_cancel_input_transients(loop);
            GameInputHandler_release_held(&f->input);
            f->mouse_left_down = false;
        }
        return;
    case EV_RESIZE:
        f->surface_w = e->a; f->surface_h = e->b;
        apply_panel_layout(f);
        return;
    default:
        break;
    }
    if (e->kind == EV_KEY) {
        feed_modifiers(e->b);
        if (MainLoop_modal_open(loop)) {
            MainLoop_on_modal_key_ex(loop, e->a, (e->b & 1) != 0);
            return;
        }
        if (MainLoop_on_rename_key(loop, e->a)) return; /* sweep 3 */
        if (MainLoop_help_open(loop) &&
            MainLoop_on_help_key(loop, e->a))
            return; /* sweep 3: help before menu/accelerator */
        if (MainLoop_on_menu_key(loop, e->a, (e->b & 4) != 0,
                                 (e->b & 2) != 0, (e->b & 1) != 0)) {
            shim_set_key_state(e->a, true);
            return;
        }
        if (MainLoop_translate_accelerator(loop, kWmKeyDown, e->a)) {
            shim_set_key_state(e->a, true);
            return;
        }
        Win16Msg msg; Win16Msg_init(&msg);
        msg.message = kWmKeyDown;
        msg.w_param = (Word)e->a;
        shim_set_key_state(e->a, true);
        shim_dispatch_input(&msg);
        shim_set_key_state(e->a, false);
        return;
    }
    if (e->kind == EV_CHAR) {
        feed_modifiers(e->b);
        if (MainLoop_modal_open(loop)) return; /* modal owns Char
            (session19 hunt 3 fix in main.c) */
        if (MainLoop_help_open(loop) &&
            !MainLoop_rename_active(loop))
            return; /* sweep 3: help owns Char */
        if (MainLoop_menu_engaged(loop)) return; /* swallowed */
        if (MainLoop_on_char(loop, e->a)) return;
        if (MainLoop_translate_accelerator(loop, kWmChar, e->a))
            return;
        Win16Msg msg; Win16Msg_init(&msg);
        msg.message = kWmChar;
        msg.w_param = (Word)e->a;
        shim_dispatch_input(&msg);
        return;
    }
    /* EV_MOUSE */
    {
        const int button = e->d & 0xff;
        const int mods = (e->d >> 8) & 0xff;
        feed_modifiers(mods);
        Win16_SetCursorPos(e->b, e->c);
        if ((e->a == 1 || e->a == 3) && button == 1)
            f->mouse_left_down = true; /* sweep 3: dbl is a press */
        if (e->a == 2 && button == 1) f->mouse_left_down = false;
        if (MainLoop_modal_open(loop)) {
            /* Sweep 3: left down/dbl dismisses; modal owns
             * every other mouse event incl. right button. */
            if ((e->a == 1 || e->a == 3) && button == 1)
                MainLoop_on_modal_click(loop, e->b, e->c,
                                        f->surface_w, f->surface_h);
            return;
        }
        if (MainLoop_rename_active(loop)) return; /* sweep 3 */
        if (MainLoop_help_open(loop)) return; /* sweep 3 */
        if (e->a == 1 && button == 2 &&
            MainLoop_menu_engaged(loop))
            MainLoop_close_menu(loop); /* right cancels menu */
        if (button <= 1) {
            ResolvedFont font; ResolvedFont_init(&font);
            const ResolvedFont *fontp = NULL;
            if (f->assets->have_disc) {
                font = resolve_font(&f->assets->draw_ctx.fonts, 1);
                if (!ResolvedFont_ok(&font))
                    font = resolve_font(&f->assets->draw_ctx.fonts, 0);
                if (ResolvedFont_ok(&font)) fontp = &font;
            }
            if ((e->a == 0 || e->a == 1 || e->a == 3) &&
                MainLoop_on_menu_mouse(loop, fontp,
                                       e->a == 0 ? 0 : 1, e->b, e->c,
                                       f->surface_w, f->surface_h))
                return;
        }
        if (e->a == 0 && MainLoop_on_mouse_move(loop, e->b, e->c))
            return;
        if ((e->a == 0 || e->a == 1 || e->a == 2) && button <= 1 &&
            MainLoop_on_panel_drag(loop, e->b, e->c,
                                   f->mouse_left_down)) {
            ++g_cov.drag_events;
            return;
        }
        Win16Msg msg; Win16Msg_init(&msg);
        msg.message = (Word)(e->a == 0 ? kWmMouseMove :
            e->a == 2 ? (button == 2 ? kWmRButtonUp : kWmLButtonUp) :
            e->a == 3 ? (button == 2 ? kWmRButtonDblClk :
                                       kWmLButtonDblClk) :
                        (button == 2 ? kWmRButtonDown : kWmLButtonDown));
        msg.w_param = (Word)((button == 1 ? kMkLButton : kMkRButton) |
            ((mods & 1) ? kMkShift : 0) | ((mods & 2) ? kMkControl : 0));
        msg.l_param = (Win16_Long)(((uint32_t)(uint16_t)e->c << 16) |
                                   (uint16_t)e->b);
        shim_dispatch_input(&msg);
        apply_panel_layout(f);
    }
}

/* Cheap per-event invariants.  Returns false + reason on violation. */
static bool check_invariants(Fixture *f, const char **why) {
    MainLoop *loop = &f->loop;
    const int panel = (int)MainLoop_active_panel(loop);
    if (panel < 0 || panel > MainPanel_PlantGenome) {
        *why = "panel out of range"; return false;
    }
    if (loop->sim_stop_depth < 0) {
        *why = "sim_stop_depth negative"; return false;
    }
    if (loop->modal.queue_count < 0 || loop->modal.queue_count > 8) {
        *why = "modal queue out of range"; return false;
    }
    if (loop->modal.open && loop->sim_stop_depth == 0) {
        *why = "modal open but simulation not stopped"; return false;
    }
    if (!loop->modal.open && loop->modal.queue_count != 0) {
        *why = "queued modals with none open"; return false;
    }
    const MenuBar *bar = MainLoop_menu_bar(loop);
    if (bar) {
        const int menus = (int)bar->menus.size;
        if (loop->menu_ui.title < -1 || loop->menu_ui.title >= menus ||
            loop->menu_ui.open_menu < -1 ||
            loop->menu_ui.open_menu >= menus) {
            *why = "menu title/open out of range"; return false;
        }
        if (loop->menu_ui.open_menu >= 0) {
            const int items = (int)bar->menus.data[
                loop->menu_ui.open_menu].items.size;
            if (loop->menu_ui.item < -1 || loop->menu_ui.item >= items) {
                *why = "menu item out of range"; return false;
            }
        }
        if (loop->menu_ui.submenu_open) {
            const int items = (int)loop->menu_ui.submenu.items.size;
            if (loop->menu_ui.sub_item < 0 ||
                loop->menu_ui.sub_item >= items) {
                *why = "submenu item out of range"; return false;
            }
        }
    }
    const int msg = loop->tutor.state.curr_msg;
    if (msg < 0 || msg > kLastMsg) {
        *why = "tutor curr_msg out of range"; return false;
    }
    if (f->input.state.sim_speed < 0 || f->input.state.sim_speed > 4) {
        *why = "sim_speed out of range"; return false;
    }
    if (loop->panel.bio.species_index < -1 ||
        loop->panel.bio.species_index > 31) {
        *why = "species_index out of range"; return false;
    }
    if (loop->panel.populate_count < 1 ||
        loop->panel.populate_count > 400) {
        *why = "populate_count out of range"; return false;
    }
    if (!memchr(loop->panel.lab_rename_text, '\0',
                sizeof loop->panel.lab_rename_text) ||
        !memchr(loop->panel.lab_species_name, '\0',
                sizeof loop->panel.lab_species_name)) {
        *why = "rename text not NUL-terminated"; return false;
    }
    if (loop->panel.census_state.popup.open &&
        loop->panel.census_state.popup.kind == CensusPopup_None) {
        *why = "census popup open with kind None"; return false;
    }
    if (loop->open_windows.size > 64) {
        *why = "open_windows unbounded"; return false;
    }
    for (size_t i = 1; i < loop->open_windows.size; ++i)
        if (loop->open_windows.data[i] <= loop->open_windows.data[i - 1]) {
            *why = "open_windows not strictly sorted"; return false;
        }
    return true;
}

static void observe(Fixture *f) {
    const int panel = (int)MainLoop_active_panel(&f->loop);
    if (panel >= 0 && panel < 18) ++g_cov.panel_seen[panel];
    if (f->loop.modal.open && f->loop.modal.kind >= 0 &&
        f->loop.modal.kind < 5)
        ++g_cov.modal_seen[f->loop.modal.kind];
    const int msg = f->loop.tutor.state.curr_msg;
    if (msg >= 0 && msg < 0x560) ++g_cov.tutor_msgs_seen[msg];
    if (MainLoop_menu_engaged(&f->loop)) ++g_cov.menu_engaged_events;
    if (MainLoop_help_open(&f->loop)) ++g_cov.help_open_events;
    if (f->loop.panel.census_state.popup.open)
        ++g_cov.popup_open_events;
    if (f->loop.panel.lab_rename_active) ++g_cov.rename_events;
    if (f->loop.panel.lab_icon_popup_open) ++g_cov.icon_popup_events;
    if (shim_help_mode()) ++g_cov.help_mode_events;
    if (f->loop.sim_stop_depth > g_cov.max_stop_depth)
        g_cov.max_stop_depth = f->loop.sim_stop_depth;
    if (f->loop.modal.queue_count > g_cov.max_queue)
        g_cov.max_queue = f->loop.modal.queue_count;
}

/* Bounded escape sequence: returns true when the documented
 * resting state is reached (no modal/menu/help/rename/popup/
 * panel; tutorial and help-mode may remain -- help-mode is
 * toggled off explicitly, tutorial is a documented state). */
static bool escape_probe(Fixture *f) {
    ++g_cov.probes;
    const int depth_before = f->loop.sim_stop_depth;
    for (int i = 0; i < 40 && MainLoop_modal_open(&f->loop); ++i) {
        Event e = {EV_KEY, (i % 4 == 3) ? kVkTab : kVkReturn, 0, 0, 0};
        route_event(f, &e); ++g_cov.probe_events;
    }
    if (MainLoop_modal_open(&f->loop)) {
        printf("PROBE modal not dismissible in 40 keys:");
        print_state(f); printf("\n");
        return false;
    }
    if (f->loop.sim_stop_depth < 0 ||
        f->loop.sim_stop_depth > depth_before) {
        printf("PROBE stop depth grew across modal dismissal "
               "(%d -> %d):", depth_before, f->loop.sim_stop_depth);
        print_state(f); printf("\n");
        return false;
    }
    for (int i = 0; i < 6; ++i) {
        Event e = {EV_KEY, kVkEscape, 0, 0, 0};
        route_event(f, &e); ++g_cov.probe_events;
        Event c = {EV_CHAR, 27, 0, 0, 0}; /* rename cancel is Char */
        route_event(f, &c); ++g_cov.probe_events;
    }
    if (shim_help_mode()) {
        Event e = {EV_MOUSE, 1, 10, 100, 2}; /* right-click toggles */
        route_event(f, &e); ++g_cov.probe_events;
    }
    /* Close panel via Edit menu byte (0xfd40-ish path: dispatch
     * the Edit/Map open bytes) and direct close as last resort
     * is NOT used -- the probe must use user-reachable paths.
     * Census/dialog panels: menu Edit byte closes per session10. */
    if (MainLoop_active_panel(&f->loop) != MainPanel_None) {
        /* Try user paths: Edit menu command, then Map command. */
        Event e1 = {EV_COMMAND, 0xfd45, 0, 0, 0}; /* Edit window */
        route_event(f, &e1); ++g_cov.probe_events;
    }
    if (MainLoop_active_panel(&f->loop) != MainPanel_None) {
        Event e2 = {EV_COMMAND, 0xfd46, 0, 0, 0}; /* Map window */
        route_event(f, &e2); ++g_cov.probe_events;
    }
    for (int i = 0; i < 4; ++i) {
        Event e = {EV_TIMER, 340, 0, 0, 0};
        route_event(f, &e); ++g_cov.probe_events;
    }
    const bool resting =
        !MainLoop_modal_open(&f->loop) &&
        !MainLoop_menu_engaged(&f->loop) &&
        !MainLoop_help_open(&f->loop) &&
        !f->loop.panel.lab_rename_active &&
        !f->loop.panel.census_state.popup.open &&
        MainLoop_active_panel(&f->loop) == MainPanel_None;
    if (!resting) {
        printf("PROBE escape did not reach resting state:");
        print_state(f); printf("\n");
    }
    return resting;
}

/* Panel open/draw/close framebuffer restore + help open/close. */
static bool panel_help_probe(Fixture *f) {
    Framebuffer fb;
    Framebuffer_init(&fb, f->surface_w, f->surface_h, 0);
    /* Resting baseline (escape first). */
    if (!escape_probe(f)) { Framebuffer_free(&fb); return false; }
    const uint64_t baseline = draw_frame(f, &fb);
    bool ok = true;
    for (int p = 1; p <= MainPanel_PlantGenome; ++p) {
        MainLoop_open_panel(&f->loop, (MainPanel)p);
        apply_panel_layout(f);
        draw_frame(f, &fb);
        MainLoop_close_panel(&f->loop);
        const uint64_t after = draw_frame(f, &fb);
        if (after != baseline) {
            printf("PROBE panel %s close did not restore "
                   "framebuffer (%016" PRIx64 " != %016" PRIx64 "):",
                   MainPanel_name((MainPanel)p), after, baseline);
            print_state(f); printf("\n");
            ok = false;
        }
    }
    if (f->assets->have_help) {
        if (!MainLoop_open_help_contents(&f->loop)) {
            printf("PROBE help contents would not open\n");
            ok = false;
        } else {
            draw_frame(f, &fb);
            Event e = {EV_KEY, kVkEscape, 0, 0, 0};
            route_event(f, &e);
            if (MainLoop_help_open(&f->loop)) {
                printf("PROBE help Esc did not close\n");
                ok = false;
            }
        }
        if (MainLoop_open_help_context(&f->loop, 0x2db)) {
            Event e = {EV_KEY, kVkEscape, 0, 0, 0};
            route_event(f, &e);
            if (MainLoop_help_open(&f->loop)) {
                printf("PROBE help context Esc did not close\n");
                ok = false;
            }
        }
        const uint64_t after = draw_frame(f, &fb);
        if (after != baseline) {
            printf("PROBE help close did not restore framebuffer\n");
            ok = false;
        }
    }
    Framebuffer_free(&fb);
    return ok;
}

/* ---- generator --------------------------------------------------- */
static int gen_mods(Rng *r) {
    const int v = rng_below(r, 100);
    if (v < 58) return 0;
    if (v < 73) return 1;       /* shift */
    if (v < 88) return 2;       /* ctrl */
    if (v < 96) return 4;       /* alt */
    return 1 + rng_below(r, 7); /* combos */
}
static int gen_vk(Rng *r) {
    static const int special[] = {
        kVkLeft, kVkRight, kVkUp, kVkDown, kVkSpace, kVkInsert,
        kVkDelete, kVkEscape, kVkReturn, kVkTab, 0x70 /*F1*/,
        0x79 /*F10*/, kVkMenu, kVkBack, 0x21, 0x22, 0x24, 0x23,
        kVkShift, kVkControl, '0', '1', '2', '3', '4', '5', '9'};
    const int v = rng_below(r, 100);
    if (v < 45) return special[rng_below(r, (int)(sizeof special /
                                                  sizeof special[0]))];
    if (v < 85) return 'A' + rng_below(r, 26);
    return rng_below(r, 256); /* wild vk */
}
/* Targeted click: centre of a random object of the active panel
 * window (origin-translated), or of the edit/map ribbon windows
 * when no panel is open.  False when no geometry is available. */
static bool gen_object_click(Fixture *f, Rng *r, int *x, int *y) {
    if (!f->assets->have_disc) return false;
    apply_panel_layout(f); /* frame boundary before the click */
    const MainPanel panel = MainLoop_active_panel(&f->loop);
    int kind;
    if (panel != MainPanel_None) {
        kind = (int)MainPanel_window_kind(panel);
    } else {
        static const int ribbons[] = {3, 4, 0, 1}; /* map/edit ribbon,
                                                       edit, map */
        kind = ribbons[rng_below(r, 4)];
    }
    const WindowDef *w = WingalfWindows_find(&f->assets->windows, kind);
    if (!w || w->objects.size == 0) return false;
    /* SpeciesLab deep states (icon popup 0xd30, rename 0xd34,
     * genome 0xd1e, pop<->proto, canvas, gauges) are single
     * objects among dozens; bias half the targeted clicks to
     * them so those states are actually reached in sequence. */
    static const int lab_deep[] = {0x30, 0x34, 0x1e, 0x1a, 0x1b,
                                   0x2f, 0x35, 0x36, 0x37, 0x19,
                                   0x1d, 0x31, 0x32};
    const bool deep = panel == MainPanel_SpeciesLab &&
                      rng_chance(r, 55);
    for (int tries = 0; tries < 24; ++tries) {
        const ObjectDef *o;
        if (deep) {
            const int want = lab_deep[rng_below(
                r, (int)(sizeof lab_deep / sizeof lab_deep[0]))];
            o = NULL;
            for (size_t i = 0; i < w->objects.size; ++i)
                if (w->objects.data[i].index == want) {
                    o = &w->objects.data[i];
                    break;
                }
            if (!o) return false;
        } else {
            o = &w->objects.data[rng_below(r, (int)w->objects.size)];
        }
        if (!o->rect_resolved) continue;
        const int ox = panel != MainPanel_None ? f->loop.panel.origin_x
                                               : 0;
        const int oy = panel != MainPanel_None ? f->loop.panel.origin_y
                                               : 0;
        *x = ox + (o->client_rect[0] + o->client_rect[2]) / 2;
        *y = oy + (o->client_rect[1] + o->client_rect[3]) / 2;
        /* Jitter inside/near the object sometimes (edges, gauges,
         * canvas cells, popup grids). */
        if (rng_chance(r, 40)) {
            *x += rng_below(r, 33) - 16;
            *y += rng_below(r, 33) - 16;
        }
        return true;
    }
    return false;
}
static Event gen_mouse(Fixture *f, Rng *r, int type) {
    Event e = {EV_MOUSE, type, 0, 0, 0};
    if (!gen_object_click(f, r, &e.b, &e.c) || rng_chance(r, 35)) {
        e.b = rng_below(r, f->surface_w + 64) - 32;
        e.c = rng_below(r, f->surface_h + 64) - 32;
    }
    const int button = rng_chance(r, 82) ? 1 : 2;
    e.d = button | (gen_mods(r) << 8);
    return e;
}
static Event gen_event(Fixture *f, Rng *r) {
    /* State-aware bias: a purely uniform generator spends most
     * of a sequence trapped behind whichever modal/help/menu it
     * opened first (measured: help open 78% of events).  Bias
     * toward each state's dismissal/navigation keys so sequences
     * traverse states instead of lingering; the unbiased tail
     * still fires (modal Char, clicks behind modal, etc.). */
    if (MainLoop_modal_open(&f->loop) && rng_chance(r, 55)) {
        static const int keys[] = {kVkReturn, kVkReturn, kVkSpace,
                                   kVkTab, kVkEscape, kVkLeft,
                                   kVkRight};
        if (rng_chance(r, 75))
            return (Event){EV_KEY, keys[rng_below(r, 7)], 0, 0, 0};
        Event e = {EV_MOUSE, 1, f->surface_w / 2 + rng_below(r, 161) - 80,
                   f->surface_h / 2 + rng_below(r, 81) - 20, 1};
        return e;
    }
    if (f->loop.panel.lab_rename_active && rng_chance(r, 60)) {
        static const int chars[] = {'a', 'b', 'X', '9', 8, 13, 27};
        return (Event){EV_CHAR, chars[rng_below(r, 7)], 0, 0, 0};
    }
    if (MainLoop_menu_engaged(&f->loop) && rng_chance(r, 45)) {
        static const int nav[] = {kVkDown, kVkUp, kVkRight, kVkLeft,
                                  kVkReturn, kVkEscape, 0x24, 0x23};
        if (rng_chance(r, 70))
            return (Event){EV_KEY, nav[rng_below(r, 8)], 0, 0, 0};
        return (Event){EV_KEY, 'A' + rng_below(r, 26), 0, 0, 0};
    }
    if (MainLoop_help_open(&f->loop) && rng_chance(r, 35)) {
        static const int keys[] = {kVkEscape, kVkEscape, kVkDown,
                                   kVkUp, 0x22, 0x21};
        return (Event){EV_KEY, keys[rng_below(r, 6)], 0, 0, 0};
    }
    if (f->loop.panel.census_state.popup.open && rng_chance(r, 55))
        return gen_mouse(f, r, rng_chance(r, 60) ? 1 : 0);
    const int v = rng_below(r, 1000);
    Event e = {EV_TIMER, 34, 0, 0, 0};
    if (v < 300) { /* mouse down/dblclk */
        return gen_mouse(f, r, rng_chance(r, 22) ? 3 : 1);
    } else if (v < 380) { /* mouse move/up */
        return gen_mouse(f, r, rng_chance(r, 60) ? 0 : 2);
    } else if (v < 640) { /* key */
        e.kind = EV_KEY; e.a = gen_vk(r); e.b = gen_mods(r);
        /* Alt+letter menu mnemonics get a boost. */
        if (rng_chance(r, 18)) {
            e.a = 'A' + rng_below(r, 26); e.b = 4;
        }
    } else if (v < 700) { /* char */
        e.kind = EV_CHAR;
        static const int chars[] = {27, 8, 13, 9, 'a', 'b', 'c', 'e',
                                    'x', 'Z', '0', ' '};
        e.a = rng_chance(r, 60)
            ? chars[rng_below(r, (int)(sizeof chars / sizeof chars[0]))]
            : 32 + rng_below(r, 95);
        e.b = gen_mods(r);
    } else if (v < 800) { /* timer */
        e.kind = EV_TIMER;
        static const int elapsed[] = {0, 17, 34, 68, 340, 1000, 5000};
        e.a = elapsed[rng_below(r, 7)];
    } else if (v < 880) { /* menu command */
        e.kind = EV_COMMAND;
        const int w = rng_below(r, 100);
        if (w < 55) e.a = 0xfd00 | rng_below(r, 0x60);
        else if (w < 70) e.a = 0xfd00 | (0x60 + rng_below(r, 0x20));
        else if (w < 85) e.a = 0xf800 | (rng_below(r, 8) << 4) |
                               rng_below(r, 16);
        else if (w < 93) e.a = 0xfda0 + rng_below(r, 0x10);
        else e.a = rng_below(r, 0x10000); /* wild */
    } else if (v < 920) { /* direct panel open/close */
        e.kind = EV_PANEL;
        e.a = rng_below(r, MainPanel_PlantGenome + 1);
    } else if (v < 950) { /* modal show */
        e.kind = EV_MODAL;
        e.a = 1 + rng_below(r, 4);
        static const int codes[] = {0, 1, 2, 3, 0x3eb, 0x3ec, 0x3f0,
                                    0x40b, 0x1234};
        e.b = codes[rng_below(r, 9)];
    } else if (v < 965) { /* help */
        e.kind = EV_HELP;
        e.a = rng_below(r, 2);
        static const int topics[] = {0x2db, 0x2dc, 0xc00, 0xd00,
                                     0x1400, 0xfd45, 1, 0x9999};
        e.b = topics[rng_below(r, 8)];
    } else if (v < 975) { /* tutorial start (restart is rare:
                             it would pin curr_msg at the start) */
        if (MainLoop_tutor_active(&f->loop) && rng_chance(r, 85)) {
            e.kind = EV_TIMER; e.a = 1000;
        } else {
            e.kind = EV_TUTOR;
        }
    } else if (v < 990) { /* resize */
        e.kind = EV_RESIZE;
        static const int sizes[][2] = {{512, 256}, {640, 480},
                                       {800, 600}, {320, 200}};
        const int s = rng_below(r, 4);
        e.a = sizes[s][0]; e.b = sizes[s][1];
    } else { /* focus */
        e.kind = EV_FOCUS; e.a = rng_below(r, 2);
    }
    return e;
}

/* Run one seeded sequence.  Returns false on invariant/probe
 * failure (details printed; replay with seed:count). */
static bool run_sequence(Assets *assets, uint64_t seed,
                         uint64_t event_count, bool final_probe) {
    Fixture f;
    if (!fixture_init(&f, assets)) {
        printf("uifuzz seed=%" PRIu64 ": fixture init failed\n", seed);
        fixture_free(&f);
        return false;
    }
    Rng rng = {seed * 0x9e3779b97f4a7c15ULL + 0x1234567ULL};
    bool ok = true;
    uint64_t i = 0;
    for (; i < event_count && ok; ++i) {
        /* Macros: drag stroke / menu traversal, expanded inline
         * (each sub-event counted + invariant-checked). */
        Event macro[6];
        int macro_n = 0;
        const int roll = rng_below(&rng, 1000);
        if (roll < 35) { /* drag: down, moves, up */
            Event down = gen_mouse(&f, &rng, 1);
            down.d = 1 | ((down.d >> 8) << 8);
            macro[macro_n++] = down;
            const int moves = 1 + rng_below(&rng, 3);
            for (int m = 0; m < moves; ++m) {
                Event mv = down;
                mv.a = 0;
                mv.b += rng_below(&rng, 161) - 80;
                mv.c += rng_below(&rng, 121) - 60;
                macro[macro_n++] = mv;
            }
            Event up = macro[macro_n - 1];
            up.a = 2;
            macro[macro_n++] = up;
        } else if (roll < 70) { /* menu: Alt+letter, arrows, Enter/Esc */
            macro[macro_n++] = (Event){EV_KEY,
                'A' + rng_below(&rng, 26), 4, 0, 0};
            const int steps = 1 + rng_below(&rng, 3);
            for (int s = 0; s < steps; ++s) {
                static const int nav[] = {kVkDown, kVkUp, kVkRight,
                                          kVkLeft, 0x24, 0x23};
                macro[macro_n++] = (Event){EV_KEY,
                    nav[rng_below(&rng, 6)], 0, 0, 0};
            }
            macro[macro_n++] = (Event){EV_KEY,
                rng_chance(&rng, 65) ? kVkReturn : kVkEscape, 0, 0, 0};
        } else {
            macro[macro_n++] = gen_event(&f, &rng);
        }
        for (int m = 0; m < macro_n && ok; ++m) {
            route_event(&f, &macro[m]);
            ++g_cov.events;
            if (macro[m].kind >= 0 && macro[m].kind < 11)
                ++g_cov.by_kind[macro[m].kind];
            observe(&f);
            const char *why = NULL;
            if (!check_invariants(&f, &why)) {
                printf("INVARIANT seed=%" PRIu64 " event=%" PRIu64
                       " %s: ", seed, i, why);
                print_event(&macro[m]);
                print_state(&f);
                printf("\nreplay: SIMLIFE_UI_FUZZ_REPLAY=%" PRIu64
                       ":%" PRIu64 "\n", seed, i + 1);
                ok = false;
            }
        }
        if (ok && (i % 997) == 996) {
            Framebuffer fb;
            Framebuffer_init(&fb, f.surface_w, f.surface_h, 0);
            draw_frame(&f, &fb); /* draw must not crash/corrupt */
            Framebuffer_free(&fb);
            if (!escape_probe(&f)) {
                printf("PROBE-FAIL seed=%" PRIu64 " event=%" PRIu64
                       "\nreplay: SIMLIFE_UI_FUZZ_REPLAY=%" PRIu64
                       ":%" PRIu64 "\n", seed, i, seed, i + 1);
                ok = false;
            }
        }
    }
    if (ok && final_probe) {
        if (!panel_help_probe(&f)) {
            printf("PROBE-FAIL(final) seed=%" PRIu64 "\n", seed);
            ok = false;
        }
        /* Tutorial progress/exit probe: start if inactive, run
         * timers, then tutor-menu exit bytes when installed. */
        if (!MainLoop_tutor_active(&f.loop))
            MainLoop_start_tutorial(&f.loop);
        for (int t = 0; t < 30; ++t) {
            Event e = {EV_TIMER, 1000, 0, 0, 0};
            route_event(&f, &e);
        }
        const char *why = NULL;
        if (!check_invariants(&f, &why)) {
            printf("PROBE tutorial invariant %s:", why);
            print_state(&f); printf("\n");
            ok = false;
        }
        if (f.loop.tutor.state.menu_installed) {
            Event e = {EV_COMMAND, 0xfd63, 0, 0, 0}; /* 'c' part 2 */
            route_event(&f, &e);
            if (!check_invariants(&f, &why)) {
                printf("PROBE tutor-menu invariant %s:", why);
                print_state(&f); printf("\n");
                ok = false;
            }
        }
        if (!escape_probe(&f)) ok = false;
    }
    printf("uifuzz seed=%" PRIu64 " events=%" PRIu64 " %s "
           "quits=%" PRIu64 " saves=%" PRIu64 " disasters=%" PRIu64
           " tools=%" PRIu64 " tutor_msgs=%" PRIu64
           " panel_opens=%" PRIu64 " modal_shown=%" PRIu64
           " census_dispatches=%" PRIu64 "\n",
           seed, i, ok ? "ok" : "FAILED", f.quits, f.saves,
           f.disasters, f.apply_tools, f.tutor_msgs, f.loop.panel.opens,
           f.loop.modal.shown, f.loop.panel.census_dispatches);
    fixture_free(&f);
    return ok;
}

static long env_long(const char *name, long fallback) {
    const char *v = getenv(name);
    if (!v || !*v) return fallback;
    char *end = NULL;
    const long n = strtol(v, &end, 10);
    return end != v ? n : fallback;
}

/* Deterministic regression (hunt 3): SpeciesLab transient
 * sub-states must not survive leaving the panel.  Pre-fix the
 * icon popup stayed open across panel switches (202k/605k
 * events in the long run) so the first canvas click on return
 * picked an icon instead of painting, and rename text entry
 * kept consuming chars (routed before accelerators in main.c)
 * while other panels were foreground. */
static void test_lab_transient_clear(Assets *assets) {
    Fixture f;
    if (!fixture_init(&f, assets)) {
        CHECK(false, "lab transient fixture init");
        fixture_free(&f);
        return;
    }
    MainLoop_open_panel(&f.loop, MainPanel_SpeciesLab);
    UiEvent ev; UiEvent_init(&ev);
    ev.kind = UiWindowKind_SpeciesLab;
    ev.event_word = kEventLeftDown;
    ev.object_id = 0xd30;
    MainLoop_on_panel_event(&f.loop, &ev);
    CHECK(f.loop.panel.lab_icon_popup_open,
          "icon popup opens on 0xd30");
    ev.object_id = 0xd34;
    MainLoop_on_panel_event(&f.loop, &ev);
    CHECK(MainLoop_rename_active(&f.loop), "rename opens on 0xd34");
    f.loop.panel.lab_dragging = true;
    /* Switch away: all three transients clear. */
    MainLoop_open_panel(&f.loop, MainPanel_BioLab);
    CHECK(!f.loop.panel.lab_icon_popup_open,
          "icon popup cleared on panel switch");
    CHECK(!MainLoop_rename_active(&f.loop),
          "rename cleared on panel switch");
    CHECK(!f.loop.panel.lab_dragging,
          "drag cleared on panel switch");
    CHECK(!MainLoop_on_char(&f.loop, 'x'),
          "chars not consumed by stale rename");
    /* Close path too. */
    MainLoop_open_panel(&f.loop, MainPanel_SpeciesLab);
    ev.object_id = 0xd30;
    MainLoop_on_panel_event(&f.loop, &ev);
    CHECK(f.loop.panel.lab_icon_popup_open, "icon popup reopens");
    MainLoop_close_panel(&f.loop);
    CHECK(!f.loop.panel.lab_icon_popup_open,
          "icon popup cleared on panel close");
    /* Hunt 3 UBSan regression: edit_cell_at with negative
     * coords (click above/left of tile origin) must not
     * left-shift a negative cy. */
    {
        EditView v; EditView_init(&v);
        int cx = 0, cy = 0, num = 0;
        const bool inside = edit_cell_at(&v, -8, -8, &cx, &cy, &num);
        CHECK(!inside && cx == -1 && cy == -1 &&
              num == -1 - 512, "edit_cell_at negative coords");
        CHECK(edit_cell_at(&v, 32, 48, &cx, &cy, &num) &&
              cx == 2 && cy == 3 && num == 2 + 3 * 512,
              "edit_cell_at positive coords");
    }
    fixture_free(&f);
}

int main(int argc, char **argv) {
    Assets assets;
    assets_load(&assets, argc > 1 ? argv[1] : NULL);
    test_lab_transient_clear(&assets);
    bool ok = true;
    const char *replay = getenv("SIMLIFE_UI_FUZZ_REPLAY");
    if (replay && *replay) {
        uint64_t seed = 1, count = 0;
        if (sscanf(replay, "%" SCNu64 ":%" SCNu64, &seed, &count) == 2)
            ok = run_sequence(&assets, seed, count, true);
        else {
            printf("bad SIMLIFE_UI_FUZZ_REPLAY=%s\n", replay);
            ok = false;
        }
    } else {
        const long events = env_long("SIMLIFE_UI_FUZZ_EVENTS", 4000);
        const long seeds = env_long("SIMLIFE_UI_FUZZ_SEEDS", 3);
        const long seed0 = env_long("SIMLIFE_UI_FUZZ_SEED0", 1);
        for (long s = 0; s < seeds; ++s)
            if (!run_sequence(&assets, (uint64_t)(seed0 + s),
                              (uint64_t)events, true))
                ok = false;
    }
    /* Coverage summary. */
    static const char *const kind_names[11] = {
        "key", "char", "mouse", "timer", "command", "panel",
        "modal", "tutor", "help", "focus", "resize"};
    printf("uifuzz total events=%" PRIu64 " probes=%" PRIu64
           " probe_events=%" PRIu64 " drag_routed=%" PRIu64
           " max_stop_depth=%d max_queue=%d\n",
           g_cov.events, g_cov.probes, g_cov.probe_events,
           g_cov.drag_events, g_cov.max_stop_depth, g_cov.max_queue);
    for (int k = 0; k < 11; ++k)
        printf("  %-8s %" PRIu64 "\n", kind_names[k], g_cov.by_kind[k]);
    printf("  states: menu_engaged=%" PRIu64 " help_open=%" PRIu64
           " popup_open=%" PRIu64 " rename=%" PRIu64
           " icon_popup=%" PRIu64 " help_mode=%" PRIu64 "\n",
           g_cov.menu_engaged_events, g_cov.help_open_events,
           g_cov.popup_open_events, g_cov.rename_events,
           g_cov.icon_popup_events, g_cov.help_mode_events);
    printf("  panels seen:");
    for (int p = 0; p < 18; ++p)
        printf(" %s=%" PRIu64, MainPanel_name((MainPanel)p),
               g_cov.panel_seen[p]);
    printf("\n  modals seen: disaster=%" PRIu64 " news=%" PRIu64
           " general=%" PRIu64 " general_stop=%" PRIu64 "\n",
           g_cov.modal_seen[1], g_cov.modal_seen[2], g_cov.modal_seen[3],
           g_cov.modal_seen[4]);
    int tutor_distinct = 0;
    for (int m = 0; m < 0x560; ++m)
        if (g_cov.tutor_msgs_seen[m]) ++tutor_distinct;
    printf("  tutor distinct curr_msg values seen: %d [",
           tutor_distinct);
    for (int m = 0; m < 0x560; ++m)
        if (g_cov.tutor_msgs_seen[m]) printf(" 0x%x", m);
    printf(" ]\n");
    CHECK(ok, "ui fuzz sequences/probes failed (see above)");
    printf("session19_uifuzz_test: %d checks, %d failures\n",
           g_checks, g_failures);
    assets_free(&assets);
    return g_failures ? 1 : 0;
}
