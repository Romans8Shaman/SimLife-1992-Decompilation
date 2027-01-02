/* Session 28 item 1: GUI journey fuzzing.
 *
 * Long random sequences of REAL click/key/char/timer events routed
 * in shipped src/main.c order (modal > rename > help > panel-Esc >
 * menu key > menu-engaged char swallow > menu mouse > rename char
 * > census hover/release > SpeciesLab drag > accelerator > shim
 * dispatch) plus targeted _DoEvent object clicks for every panel
 * surface (menus, dashboard ribbon, Map/Edit ribbons, SpeciesLab,
 * BioLab, Climate, Physics, all census windows, animal/plant
 * genome, populate, build, modal dialogs incl. save prompt, help,
 * tutor).  The fixture is world-backed: dialog actions really
 * populate/kill/build in the World, timer frames really tick it,
 * the save hook really saves (disc worlds) and periodic probes
 * reload the save.  Synthetic worlds (no disc arg) rotate sizes,
 * seeds and species mixes; with a disc dir the six shipped GAMES
 * worlds rotate.  Picker/splash live as statics in main.c and are
 * NOT reachable here (documented limit; session 27 covered their
 * routing by inspection + targeted checks).
 *
 * Invariants after every event: panel/modal/menu/tutor/popup/lab
 * indices in range, sim_stop_depth >= 0 and modal-open => stopped,
 * modal queue bounded, open_windows sorted and containing the
 * active panel window, dialog-open flags match the active panel,
 * rename/icon-popup only inside SpeciesLab, census popup only on
 * a census panel, populate count 1..400, species index in range,
 * rename text NUL-terminated, speed 0..4.
 * Periodic probes (every SIMLIFE_S28_PROBE events, default 2000,
 * and at sequence end):
 *   - displayed counts == actual: census diversity counts fed
 *     from World_species_alive equal an independent recount of
 *     live members in the member model; strip presence matches
 *     proto counts.
 *   - save always reloads (disc worlds): World_save_lif ->
 *     load_world_from_lif_bytes -> resave byte-identical, gTime
 *     and proto counts preserved, reloaded alive <= pre-save
 *     alive (save compaction may drop dead slots; it may never
 *     invent live ones).  Save-prompt semantics: Yes with a
 *     failing save hook must not quit; Yes with success must.
 *   - no stuck states: bounded user-path escape (modal keys,
 *     Escapes, rename-cancel char, help Esc) reaches no modal /
 *     no menu / no help / no rename; panel then closes by Esc.
 *   - every panel + modal + help draws into a framebuffer
 *     without crashing (ASan/UBSan campaign).
 *
 * Env: SIMLIFE_S28_EVENTS (per sequence, default 6000),
 * SIMLIFE_S28_SEEDS (default 3), SIMLIFE_S28_SEED0 (default 1),
 * SIMLIFE_S28_PROBE (default 2000), SIMLIFE_S28_REPLAY=seed:count.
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
#include "ui_panels.h"
#include "world.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...) do { ++g_checks; if (!(cond)) { \
    ++g_failures; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct { uint64_t s; } Rng;
static uint64_t rng_next(Rng *r) {
    uint64_t x = r->s ? r->s : 0x9e3779b97f4a7c15ULL;
    x ^= x >> 12; x ^= x << 25; x ^= x >> 27; r->s = x;
    return x * 0x2545f4914f6cdd1dULL;
}
static int rng_below(Rng *r, int n) {
    return n <= 1 ? 0 : (int)(rng_next(r) % (uint64_t)n);
}
static bool rng_chance(Rng *r, int pct) { return rng_below(r, 100) < pct; }

typedef struct {
    World world;
    bool have_lif;          /* disc world: real save/reload */
    NullSink sink;
    MainLoop loop;
    GameInputHandler input;
    TileSet tiles;
    int surface_w, surface_h;
    bool mouse_left_down;
    int save_result;        /* save hook outcome (synthetic) */
    uint64_t quits, saves, dialog_actions, ticks, help_topics;
    bool zoo_present[32], leaf_present[32];
} Fx;

static void fx_tick(void *ctx, int ticks) {
    Fx *f = ctx;
    if (ticks > 0) { World_run_ticks(&f->world, ticks); f->ticks += (uint64_t)ticks; }
}
static void fx_quit(void *ctx) { ++((Fx *)ctx)->quits; }
static bool fx_save(void *ctx, bool save_as) {
    Fx *f = ctx; (void)save_as; ++f->saves;
    if (!f->have_lif) return f->save_result != 0;
    SlBytes out; sl_bytes_init(&out);
    SlString err; sl_string_init(&err);
    MainLoop_lab_flush_gauges(&f->loop);
    const bool ok = World_save_lif(&f->world, &out, NULL, &err);
    sl_bytes_free(&out); sl_string_free(&err);
    return ok;
}
static void fx_dialog(void *ctx, int action, int a, int b) {
    Fx *f = ctx; ++f->dialog_actions;
    const bool plant = (b & 0x100) != 0;
    const int species = b & 0xff;
    const int placement = (b >> 16) & 0xff;
    const int grouping = (b >> 24) & 0xff;
    if (action == 3) World_build_world(&f->world, a);
    else if (action == 1)
        World_populate_species(&f->world, !plant, species, a,
                               placement ? placement : 0x18,
                               grouping ? grouping : 10);
    else if (action == 2)
        World_kill_species(&f->world, !plant, species, a);
}
static void fx_help_topic(void *ctx, int topic) {
    Fx *f = ctx; (void)topic; ++f->help_topics;
    /* main.c opens the WinHelp viewer at the topic. */
    if (!MainLoop_help_open(&f->loop))
        MainLoop_open_help_contents(&f->loop);
}
static bool fx_load_bar(void *ctx, int id, MenuBar *out) {
    (void)ctx; (void)id;
    static const char *const titles[] = {"&File", "S&peed", "&Windows",
                                         "&Options", "&Help"};
    static const char *const m0[] = {"&About", "---", "&New",
        "&Load", "&Save", "Save &As", "---", "&Quit"};
    static const char *const m1[] = {"&Pause", "&Slow", "&Fast"};
    static const char *const m2[] = {"&Map", "&Edit", "&Biology Lab",
        "&Climate", "&Census"};
    static const char *const m3[] = {"&Disasters", "&Sound", "&Music"};
    static const char *const m4[] = {"&Contents", "&Tutorial"};
    static const char *const *const menus[] = {m0, m1, m2, m3, m4};
    static const size_t counts[] = {8, 3, 5, 3, 2};
    const size_t n = 5;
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
#define PUT32(at_, v_) do { uint32_t v__ = (uint32_t)(v_); \
    payload.data[at_] = (uint8_t)v__; \
    payload.data[(at_) + 1] = (uint8_t)(v__ >> 8); \
    payload.data[(at_) + 2] = (uint8_t)(v__ >> 16); \
    payload.data[(at_) + 3] = (uint8_t)(v__ >> 24); } while (0)
    PUT32(0, list_at);
    for (size_t i = 0; i < n; ++i) {
        PUT32(list_at + i * 4, at);
        memcpy(payload.data + at, titles[i], strlen(titles[i]) + 1);
        at += strlen(titles[i]) + 1;
    }
    list_at += (n + 1) * 4;
    for (size_t m = 0; m < n; ++m) {
        PUT32((m + 1) * 4, list_at);
        for (size_t j = 0; j < counts[m]; ++j) {
            PUT32(list_at + j * 4, at);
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
static bool fx_lab_resolve(void *ctx, bool plant, int idx,
                           uint8_t **proto, uint8_t **inner) {
    Fx *f = ctx; *proto = NULL; *inner = NULL;
    if (idx < 0 || idx > 31) return false;
    World *w = &f->world;
    if (plant) {
        if ((size_t)idx >= w->leaf_protos.size) return false;
        *proto = w->leaf_protos.data[idx].bytes;
        if (w->leaf_proto_inner.size >= (size_t)(idx + 1) * 58)
            *inner = w->leaf_proto_inner.data + (size_t)idx * 58;
    } else {
        if ((size_t)idx >= w->zoo_protos.size) return false;
        *proto = w->zoo_protos.data[idx].bytes;
        if (w->zoo_proto_inner.size >= (size_t)(idx + 1) * 58)
            *inner = w->zoo_proto_inner.data + (size_t)idx * 58;
    }
    return true;
}
static void fx_lab_edited(void *ctx) {
    Fx *f = ctx;
    if (TileSet_loaded(&f->tiles))
        World_set_species_tile_bank(&f->world, f->tiles.tiles.data,
                                    TILE_SET_BANK_TILES);
}
static bool fx_pop_to_proto(void *ctx, bool plant, int idx) {
    return World_population_to_prototype(&((Fx *)ctx)->world, !plant, idx);
}
static bool fx_proto_to_pop(void *ctx, bool plant, int idx) {
    return World_prototype_to_population(&((Fx *)ctx)->world, !plant, idx);
}
static bool fx_create_species(void *ctx, bool plant) {
    Fx *f = ctx;
    const size_t n = plant ? f->world.leaf_protos.size
                           : f->world.zoo_protos.size;
    if (n >= 32) return false;
    return World_initialize_species(&f->world, !plant, (int16_t)n,
                                    plant ? "NewPlant" : "NewAnimal") != NULL;
}
static bool fx_copy_species(void *ctx, bool plant, int idx) {
    return World_copy_species(&((Fx *)ctx)->world, !plant, (int16_t)idx);
}
static Win16_Long fx_shim_handler(void *ctx, const Win16Msg *msg,
                                  const Win16InputAction *action) {
    return GameInputHandler_handle((GameInputHandler *)ctx, msg, action);
}

/* Mirror main.c sync_panel_data (presence + census counts). */
static void fx_sync_panel(Fx *f) {
    World *w = &f->world;
    const bool plant = f->loop.panel.bio.plant_mode;
    const size_t species = plant ? w->leaf_protos.size
                                 : w->zoo_protos.size;
    bool present[32];
    for (int i = 0; i < 32; ++i) present[i] = (size_t)i < species;
    MainLoop_set_panel_species(&f->loop, plant, present,
                               f->loop.panel.bio.species_index);
    uint32_t counts[64] = {0};
    for (int i = 0; i < 24; ++i)
        counts[i] = (uint32_t)World_species_alive(w, true, i);
    MainLoop_set_census_counts(&f->loop, counts, 24, true);
    for (int i = 0; i < 32; ++i) {
        f->zoo_present[i] = (size_t)i < w->zoo_protos.size;
        f->leaf_present[i] = (size_t)i < w->leaf_protos.size;
    }
    f->loop.panel.census_state.zoo_present = f->zoo_present;
    f->loop.panel.census_state.leaf_present = f->leaf_present;
    f->loop.panel.census_state.num_animal_species =
        (int)w->zoo_protos.size;
    f->loop.panel.census_state.num_plant_species =
        (int)w->leaf_protos.size;
}

static const char *const kGames[] = {"BREMSBIZ", "ECONOMIC", "SALMONRU",
                                     "SIMCITYE", "SIMOFFIC", "SOCIALLE"};

static bool fx_init(Fx *f, const char *disc, uint64_t seq) {
    memset(f, 0, sizeof *f);
    f->surface_w = 640; f->surface_h = 498;
    f->save_result = 1;
    World_init(&f->world);
    TileSet_init(&f->tiles);
    tile_set_clear(&f->tiles);
    SlString err; sl_string_init(&err);
    bool ok = false;
    if (disc) {
        char path[1200];
        const char *game = kGames[seq % 6];
        snprintf(path, sizeof path, "%s/GAMES/%s.LIF", disc, game);
        LoadOptions opt; LoadOptions_init(&opt);
        opt.seed.has = true;
        opt.seed.value = (int32_t)(1000 + seq * 7919);
        ok = load_world(path, &f->world, &err, &opt);
        if (!ok) {
            snprintf(path, sizeof path, "%s/SIMLIFE/GAMES/%s.LIF",
                     disc, game);
            ok = load_world(path, &f->world, &err, &opt);
        }
        f->have_lif = ok;
        if (!ok)
            printf("journey: disc load %s failed: %s\n", game,
                   err.data ? err.data : "?");
    }
    if (!ok) {
        /* Synthetic worlds rotate size/seed/species mix. */
        static const int dims[][2] = {{32, 64}, {48, 96}, {24, 48},
                                      {64, 128}, {40, 80}};
        const int *d = dims[seq % 5];
        LoadOptions opt; LoadOptions_init(&opt);
        opt.seed.has = true;
        opt.seed.value = (int32_t)(4242 + seq * 104729);
        ok = make_empty_world(d[0], d[1], &f->world, &err, &opt);
        if (ok) {
            const int na = 1 + (int)(seq % 4);
            const int np = 1 + (int)((seq / 2) % 4);
            char name[24];
            for (int i = 0; i < na; ++i) {
                snprintf(name, sizeof name, "Animal%d", i);
                World_initialize_species(&f->world, true, (int16_t)i, name);
                World_populate_species(&f->world, true, i, 12 + i * 7,
                                       0x18, 10);
            }
            for (int i = 0; i < np; ++i) {
                snprintf(name, sizeof name, "Plant%d", i);
                World_initialize_species(&f->world, false, (int16_t)i, name);
                World_populate_species(&f->world, false, i, 15 + i * 5,
                                       0x18, 9);
            }
            World_run_ticks(&f->world, 32);
        }
    }
    sl_string_free(&err);
    if (!ok) return false;
    NullSink_init(&f->sink, 22050, 1);
    MainLoopHooks hooks; MainLoopHooks_init(&hooks);
    hooks.tick_world.fn = fx_tick; hooks.tick_world.ctx = f;
    hooks.quit.fn = fx_quit; hooks.quit.ctx = f;
    hooks.save_game.fn = fx_save; hooks.save_game.ctx = f;
    hooks.dialog_action.fn = fx_dialog; hooks.dialog_action.ctx = f;
    hooks.help_topic.fn = fx_help_topic; hooks.help_topic.ctx = f;
    hooks.load_menu_bar.fn = fx_load_bar; hooks.load_menu_bar.ctx = f;
    MainLoop_init(&f->loop, &f->world.state,
                  NullSink_as_sink(&f->sink), &hooks);
    MainLoopSpeciesLabHooks lh; MainLoopSpeciesLabHooks_init(&lh);
    lh.tiles = &f->tiles;
    lh.rng = &f->world.rng;
    lh.resolve_species = fx_lab_resolve;
    lh.population_to_prototype = fx_pop_to_proto;
    lh.prototype_to_population = fx_proto_to_pop;
    lh.biolab_create_species = fx_create_species;
    lh.biolab_copy_species = fx_copy_species;
    lh.edited = fx_lab_edited;
    lh.ctx = f;
    MainLoop_set_species_lab_hooks(&f->loop, &lh);
    InputHooks ih; MainLoop_make_input_hooks(&f->loop, &ih);
    GameInputHandler_init(&f->input, &f->world.state, &ih);
    MainLoop_bind_input(&f->loop, &f->input);
    shim_reset();
    ShimGameInputHandler h;
    h.fn = fx_shim_handler; h.ctx = &f->input;
    shim_set_game_input_handler(h);
    if (!MainLoop_install_menu_bar(&f->loop, 0)) return false;
    fx_sync_panel(f);
    return true;
}
static void fx_free(Fx *f) {
    GameInputHandler_free(&f->input);
    MainLoop_free(&f->loop);
    NullSink_free(&f->sink);
    TileSet_free(&f->tiles);
    World_free(&f->world);
}

/* ---- events ------------------------------------------------------ */
enum { EV_KEY, EV_CHAR, EV_MOUSE, EV_TIMER, EV_COMMAND, EV_PANEL,
       EV_OBJCLICK, EV_MODAL, EV_TUTOR, EV_HELP, EV_FOCUS, EV_RESIZE,
       EV_SAVEPROMPT };
typedef struct { int kind, a, b, c, d; } Event;
static uint64_t g_cov_events, g_cov_by_kind[13], g_cov_panel[18];
static uint64_t g_cov_modal[6], g_probes, g_probe_events, g_save_probes;
static int g_max_depth, g_max_queue;

static void feed_mods(int mods) {
    shim_set_key_state(kVkShift, (mods & 1) != 0);
    shim_set_key_state(kVkControl, (mods & 2) != 0);
    shim_set_key_state(kVkMenu, (mods & 4) != 0);
}
/* Route in shipped main.c order (picker/splash absent here). */
static void route(Fx *f, const Event *e) {
    MainLoop *loop = &f->loop;
    switch (e->kind) {
    case EV_TIMER:
        fx_sync_panel(f);
        MainLoop_on_timer_frame(loop, (uint64_t)e->a, true);
        return;
    case EV_COMMAND: MainLoop_dispatch_command(loop, e->a); return;
    case EV_PANEL:
        fx_sync_panel(f);
        MainLoop_open_panel(loop, (MainPanel)e->a);
        return;
    case EV_OBJCLICK: {
        UiEvent ev; UiEvent_init(&ev);
        ev.kind = (UiWindowKind)e->a;
        ev.object_id = e->b;
        ev.event_word = e->c ? kEventLeftDblClk : kEventLeftDown;
        ev.modifier_word = e->d;
        ev.x = e->b % 512; ev.y = (e->b / 7) % 300;
        InputHooks ih; MainLoop_make_input_hooks(loop, &ih);
        ih.ui_event.fn(ih.ui_event.ctx, &ev);
        return;
    }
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
    case EV_SAVEPROMPT:
        MainLoop_show_save_prompt(loop, e->a
            ? MainModalPending_SavePromptNewScenario
            : MainModalPending_SavePromptQuit);
        return;
    case EV_TUTOR: MainLoop_start_tutorial(loop); return;
    case EV_HELP:
        if (e->a == 0) MainLoop_open_help_contents(loop);
        else MainLoop_open_help_context(loop, (uint32_t)e->b);
        return;
    case EV_FOCUS:
        MainLoop_set_app_active(loop, e->a != 0);
        if (!e->a) {
            for (int vk = 0; vk < 256; ++vk)
                shim_set_key_state(vk, false);
            MainLoop_cancel_input_transients(loop);
            GameInputHandler_release_held(&f->input);
            f->mouse_left_down = false;
        }
        return;
    case EV_RESIZE:
        f->surface_w = e->a; f->surface_h = e->b;
        return;
    default: break;
    }
    if (e->kind == EV_KEY) {
        feed_mods(e->b);
        if (MainLoop_modal_open(loop)) {
            MainLoop_on_modal_key_ex(loop, e->a, (e->b & 1) != 0);
            return;
        }
        if (MainLoop_on_rename_key(loop, e->a)) return;
        if (MainLoop_help_open(loop) &&
            MainLoop_on_help_key(loop, e->a)) return;
        if (!MainLoop_menu_engaged(loop) &&
            MainLoop_on_panel_key(loop, e->a)) return;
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
        msg.message = kWmKeyDown; msg.w_param = (Word)e->a;
        shim_set_key_state(e->a, true);
        shim_dispatch_input(&msg);
        shim_set_key_state(e->a, false);
        return;
    }
    if (e->kind == EV_CHAR) {
        feed_mods(e->b);
        if (MainLoop_modal_open(loop)) return;
        if (MainLoop_help_open(loop) &&
            !MainLoop_rename_active(loop)) return;
        if (MainLoop_menu_engaged(loop)) return;
        if (MainLoop_on_char(loop, e->a)) return;
        if (MainLoop_translate_accelerator(loop, kWmChar, e->a))
            return;
        Win16Msg msg; Win16Msg_init(&msg);
        msg.message = kWmChar; msg.w_param = (Word)e->a;
        shim_dispatch_input(&msg);
        return;
    }
    /* EV_MOUSE: a=0 move 1 down 2 up 3 dbl; b=x c=y d=button|mods<<8 */
    {
        const int button = e->d & 0xff, mods = (e->d >> 8) & 0xff;
        feed_mods(mods);
        Win16_SetCursorPos(e->b, e->c);
        if ((e->a == 1 || e->a == 3) && button == 1)
            f->mouse_left_down = true;
        if (e->a == 2 && button == 1) f->mouse_left_down = false;
        if (MainLoop_modal_open(loop)) {
            if ((e->a == 1 || e->a == 3) && button == 1)
                MainLoop_on_modal_click(loop, e->b, e->c,
                                        f->surface_w, f->surface_h);
            return;
        }
        if (MainLoop_rename_active(loop)) return;
        if (MainLoop_help_open(loop)) {
            if (e->a == 1 && button == 1)
                MainLoop_on_help_click(loop, e->b, e->c, NULL);
            return;
        }
        if (e->a == 1 && button == 2 && MainLoop_menu_engaged(loop))
            MainLoop_close_menu(loop);
        if (button <= 1 &&
            MainLoop_on_menu_mouse(loop, NULL,
                                   e->a == 0 ? 0 : e->a == 2 ? 2 : 1,
                                   e->b, e->c, f->surface_w,
                                   f->surface_h))
            return;
        if (e->a == 0 && MainLoop_on_mouse_move(loop, e->b, e->c))
            return;
        if (e->a == 2 && button == 1 &&
            MainLoop_on_census_release(loop, e->b, e->c))
            return;
        if ((e->a == 0 || e->a == 1 || e->a == 2) && button <= 1 &&
            MainLoop_on_panel_drag(loop, e->b, e->c,
                                   f->mouse_left_down))
            return;
        Win16Msg msg; Win16Msg_init(&msg);
        msg.message = (Word)(e->a == 0 ? kWmMouseMove :
            e->a == 2 ? (button == 2 ? kWmRButtonUp : kWmLButtonUp) :
            e->a == 3 ? (button == 2 ? kWmRButtonDblClk
                                     : kWmLButtonDblClk) :
                        (button == 2 ? kWmRButtonDown : kWmLButtonDown));
        msg.w_param = (Word)((button == 1 ? kMkLButton : kMkRButton) |
            ((mods & 1) ? kMkShift : 0) |
            ((mods & 2) ? kMkControl : 0));
        msg.l_param = (Win16_Long)(((uint32_t)(uint16_t)e->c << 16) |
                                   (uint16_t)e->b);
        shim_dispatch_input(&msg);
    }
}

static bool is_census_panel(MainPanel p) {
    CensusWindowKind k;
    return MainPanel_census_kind(p, &k);
}
static bool invariants(Fx *f, const char **why) {
    MainLoop *loop = &f->loop;
    const MainPanel panel = MainLoop_active_panel(loop);
    if ((int)panel < 0 || panel > MainPanel_WorldOptions) {
        *why = "panel out of range"; return false;
    }
    if (loop->sim_stop_depth < 0) { *why = "stop depth < 0"; return false; }
    if (loop->modal.queue_count < 0 || loop->modal.queue_count > 8) {
        *why = "modal queue out of range"; return false;
    }
    if (loop->modal.open && loop->sim_stop_depth == 0) {
        *why = "modal open, sim not stopped"; return false;
    }
    if (!loop->modal.open && loop->modal.queue_count != 0) {
        *why = "queued modals, none open"; return false;
    }
    for (size_t i = 1; i < loop->open_windows.size; ++i)
        if (loop->open_windows.data[i] <= loop->open_windows.data[i - 1]) {
            *why = "open_windows not sorted"; return false;
        }
    if (panel != MainPanel_None &&
        !MainLoop_is_window_open(loop, MainPanel_window_id(panel))) {
        *why = "active panel window not in open_windows"; return false;
    }
    /* Dialog-open flags match the foreground panel. */
    const SimState *s = &f->world.state;
    if ((s->gPhysicsDialogOpen != 0) != (panel == MainPanel_Physics)) {
        *why = "gPhysicsDialogOpen mismatch"; return false;
    }
    if ((s->gPopulateDialogOpen != 0) != (panel == MainPanel_Populate)) {
        *why = "gPopulateDialogOpen mismatch"; return false;
    }
    if ((s->gBuildWorldDialogOpen != 0) !=
        (panel == MainPanel_WorldDesign)) {
        *why = "gBuildWorldDialogOpen mismatch"; return false;
    }
    if ((s->gAnimalGenomeEdOpen != 0) !=
        (panel == MainPanel_AnimalGenome)) {
        *why = "gAnimalGenomeEdOpen mismatch"; return false;
    }
    if (loop->panel.lab_rename_active && panel != MainPanel_SpeciesLab) {
        *why = "rename active outside SpeciesLab"; return false;
    }
    if (loop->panel.lab_icon_popup_open && panel != MainPanel_SpeciesLab) {
        *why = "icon popup open outside SpeciesLab"; return false;
    }
    if (loop->panel.census_state.popup.open &&
        !is_census_panel(panel) &&
        /* Session 59: the species popup is also the
         * Animal Genome preference-tile popup and the
         * Populate species popup. */
        panel != MainPanel_AnimalGenome &&
        panel != MainPanel_Populate) {
        *why = "census popup open off census panel"; return false;
    }
    if (loop->panel.populate_count < 1 ||
        loop->panel.populate_count > 400) {
        *why = "populate_count out of range"; return false;
    }
    if (loop->panel.bio.species_index < -1 ||
        loop->panel.bio.species_index > 31) {
        *why = "species_index out of range"; return false;
    }
    if (!memchr(loop->panel.lab_rename_text, '\0',
                sizeof loop->panel.lab_rename_text) ||
        !memchr(loop->panel.lab_species_name, '\0',
                sizeof loop->panel.lab_species_name)) {
        *why = "rename text not NUL-terminated"; return false;
    }
    if (f->input.state.sim_speed < 0 || f->input.state.sim_speed > 4) {
        *why = "sim_speed out of range"; return false;
    }
    const int msg = loop->tutor.state.curr_msg;
    if (msg < 0 || msg > kLastMsg) {
        *why = "tutor curr_msg out of range"; return false;
    }
    const MenuBar *bar = MainLoop_menu_bar(loop);
    if (bar) {
        const int menus = (int)bar->menus.size;
        if (loop->menu_ui.open_menu < -1 ||
            loop->menu_ui.open_menu >= menus) {
            *why = "menu open out of range"; return false;
        }
        if (loop->menu_ui.open_menu >= 0) {
            const int items = (int)bar->menus.data[
                loop->menu_ui.open_menu].items.size;
            if (loop->menu_ui.item < -1 || loop->menu_ui.item >= items) {
                *why = "menu item out of range"; return false;
            }
        }
    }
    return true;
}
static void observe(Fx *f) {
    const int p = (int)MainLoop_active_panel(&f->loop);
    if (p >= 0 && p < 18) ++g_cov_panel[p];
    if (f->loop.modal.open && f->loop.modal.kind >= 0 &&
        f->loop.modal.kind < 6) ++g_cov_modal[f->loop.modal.kind];
    if (f->loop.sim_stop_depth > g_max_depth)
        g_max_depth = f->loop.sim_stop_depth;
    if (f->loop.modal.queue_count > g_max_queue)
        g_max_queue = f->loop.modal.queue_count;
}

/* ---- probes ------------------------------------------------------ */
static bool escape_probe(Fx *f) {
    ++g_probes;
    for (int i = 0; i < 48 && MainLoop_modal_open(&f->loop); ++i) {
        Event e = {EV_KEY, (i % 4 == 3) ? kVkTab : kVkReturn, 0, 0, 0};
        route(f, &e); ++g_probe_events;
    }
    for (int i = 0; i < 8; ++i) {
        Event e = {EV_KEY, kVkEscape, 0, 0, 0};
        route(f, &e); ++g_probe_events;
        Event c = {EV_CHAR, 27, 0, 0, 0};
        route(f, &c); ++g_probe_events;
    }
    const bool resting = !MainLoop_modal_open(&f->loop) &&
        !MainLoop_menu_engaged(&f->loop) &&
        !MainLoop_help_open(&f->loop) &&
        !f->loop.panel.lab_rename_active &&
        !f->loop.panel.census_state.popup.open &&
        MainLoop_active_panel(&f->loop) == MainPanel_None;
    if (!resting)
        printf("PROBE escape stuck: panel=%s modal=%d menu=%d help=%d "
               "rename=%d popup=%d depth=%d\n",
               MainPanel_name(MainLoop_active_panel(&f->loop)),
               (int)f->loop.modal.open,
               (int)MainLoop_menu_engaged(&f->loop),
               (int)MainLoop_help_open(&f->loop),
               (int)f->loop.panel.lab_rename_active,
               (int)f->loop.panel.census_state.popup.open,
               f->loop.sim_stop_depth);
    return resting;
}
static bool counts_probe(Fx *f) {
    fx_sync_panel(f);
    /* Independent recount straight from the member model. */
    uint32_t want[24] = {0};
    const World *w = &f->world;
    for (size_t i = 0; i < w->animal_member_species.size; ++i) {
        const uint16_t sp = w->animal_member_species.data[i];
        if (sp < 24 && (i + 1) * 0x26 <= w->animal_member_model.size &&
            (w->animal_member_model.data[i * 0x26 + 8] & 1))
            ++want[sp];
    }
    for (int i = 0; i < 24; ++i)
        if (f->loop.panel.census_counts[i] != want[i]) {
            printf("PROBE census count species %d displayed=%u "
                   "actual=%u\n", i, f->loop.panel.census_counts[i],
                   want[i]);
            return false;
        }
    const size_t species = f->loop.panel.bio.plant_mode
        ? w->leaf_protos.size : w->zoo_protos.size;
    for (int i = 0; i < 32; ++i)
        if (f->loop.panel.bio.species_present[i] != ((size_t)i < species)) {
            printf("PROBE strip presence %d mismatch\n", i);
            return false;
        }
    return true;
}
static bool save_probe(Fx *f) {
    if (!f->have_lif) return true;
    ++g_save_probes;
    SlBytes saved; sl_bytes_init(&saved);
    SlString err; sl_string_init(&err);
    MainLoop_lab_flush_gauges(&f->loop);
    bool ok = World_save_lif(&f->world, &saved, NULL, &err);
    if (!ok) {
        printf("PROBE save failed: %s\n", err.data ? err.data : "?");
        sl_bytes_free(&saved); sl_string_free(&err);
        return false;
    }
    World b; World_init(&b);
    ok = load_world_from_lif_bytes(&saved, &b, &err, NULL);
    if (!ok) {
        printf("PROBE reload failed: %s\n", err.data ? err.data : "?");
    } else {
        const size_t alive_a = World_animal_alive(&f->world) +
                               World_plant_alive(&f->world);
        const size_t alive_b = World_animal_alive(&b) +
                               World_plant_alive(&b);
        if (alive_b > alive_a) {
            printf("PROBE reload invented live members %zu > %zu\n",
                   alive_b, alive_a);
            ok = false;
        }
        if (b.state.gTime != f->world.state.gTime ||
            b.zoo_protos.size != f->world.zoo_protos.size ||
            b.leaf_protos.size != f->world.leaf_protos.size) {
            printf("PROBE reload header mismatch gTime %d/%d "
                   "protos %zu/%zu %zu/%zu\n", b.state.gTime,
                   f->world.state.gTime, b.zoo_protos.size,
                   f->world.zoo_protos.size, b.leaf_protos.size,
                   f->world.leaf_protos.size);
            ok = false;
        }
        SlBytes resaved; sl_bytes_init(&resaved);
        if (!World_save_lif(&b, &resaved, NULL, &err) ||
            resaved.size != saved.size ||
            memcmp(resaved.data, saved.data, saved.size) != 0) {
            printf("PROBE resave not byte-identical\n");
            ok = false;
        }
        sl_bytes_free(&resaved);
    }
    World_free(&b);
    sl_bytes_free(&saved); sl_string_free(&err);
    return ok;
}
static bool draw_probe(Fx *f) {
    Framebuffer fb;
    Framebuffer_init(&fb, f->surface_w, f->surface_h, 0);
    for (int p = 1; p <= MainPanel_WorldOptions; ++p) {
        fx_sync_panel(f);
        MainLoop_open_panel(&f->loop, (MainPanel)p);
        MainLoop_draw_active_panel(&f->loop, &fb, NULL, NULL, NULL);
    }
    MainLoop_close_panel(&f->loop);
    MainLoop_draw_menu(&f->loop, &fb, NULL);
    MainLoop_show_general_dialog(&f->loop, 0x3f0,
                                 MainModalPending_None);
    MainLoop_draw_modal(&f->loop, &fb);
    MainLoop_dismiss_modal(&f->loop, 1);
    if (MainLoop_open_help_contents(&f->loop)) {
        MainLoop_draw_help(&f->loop, &fb);
        MainLoop_close_help(&f->loop);
    }
    Framebuffer_free(&fb);
    const char *why = NULL;
    if (!invariants(f, &why)) {
        printf("PROBE draw left bad state: %s\n", why);
        return false;
    }
    return true;
}
static bool full_probe(Fx *f) {
    bool ok = counts_probe(f);
    ok = save_probe(f) && ok;
    ok = escape_probe(f) && ok;
    ok = draw_probe(f) && ok;
    ok = escape_probe(f) && ok;
    return ok;
}

/* ---- generator --------------------------------------------------- */
static int gen_mods(Rng *r) {
    const int v = rng_below(r, 100);
    if (v < 58) return 0;
    if (v < 73) return 1;
    if (v < 88) return 2;
    if (v < 96) return 4;
    return 1 + rng_below(r, 7);
}
/* Object-id pools per panel kind (authored _DoEvent ids). */
static int gen_obj_id(Rng *r, MainPanel panel, int *kind) {
    *kind = (int)MainPanel_window_kind(panel);
    switch (panel) {
    case MainPanel_BioLab: return 0xc00 + rng_below(r, 0x14);
    case MainPanel_SpeciesLab: {
        static const int deep[] = {0xd30, 0xd34, 0xd1e, 0xd1a, 0xd1b,
            0xd2f, 0xd35, 0xd36, 0xd37, 0xd19, 0xd1d, 0xd31, 0xd32,
            0xd16, 0xd17, 0xd18};
        if (rng_chance(r, 55))
            return deep[rng_below(r, (int)(sizeof deep / sizeof deep[0]))];
        return 0xd00 + rng_below(r, 0x38);
    }
    case MainPanel_ClimateLab: return 0x1300 + rng_below(r, 0x24);
    case MainPanel_Populate: return 0x600 + rng_below(r, 0x10);
    case MainPanel_WorldDesign: return 0x200 + rng_below(r, 0x29);
    case MainPanel_Physics: return 0x1000 + rng_below(r, 0x79);
    case MainPanel_AnimalGenome: return 0xe00 + rng_below(r, 0x60);
    case MainPanel_PlantGenome: return 0xf00 + rng_below(r, 0x30);
    case MainPanel_WorldOptions: return 0x2000 + rng_below(r, 0xc);
    default: /* census panels */
        return (*kind << 8) + rng_below(r, 0x34);
    }
}
static Event gen_event(Fx *f, Rng *r) {
    MainLoop *loop = &f->loop;
    if (MainLoop_modal_open(loop) && rng_chance(r, 55)) {
        static const int keys[] = {kVkReturn, kVkReturn, kVkSpace,
            kVkTab, kVkEscape, kVkLeft, kVkRight};
        if (rng_chance(r, 70))
            return (Event){EV_KEY, keys[rng_below(r, 7)],
                           rng_chance(r, 20) ? 1 : 0, 0, 0};
        return (Event){EV_MOUSE, 1,
                       f->surface_w / 2 + rng_below(r, 201) - 100,
                       f->surface_h / 2 + rng_below(r, 101) - 50, 1};
    }
    if (loop->panel.lab_rename_active && rng_chance(r, 60)) {
        static const int chars[] = {'a', 'B', '9', ' ', 8, 13, 27, 'x'};
        return (Event){EV_CHAR, chars[rng_below(r, 8)], 0, 0, 0};
    }
    if (MainLoop_menu_engaged(loop) && rng_chance(r, 45)) {
        static const int nav[] = {kVkDown, kVkUp, kVkRight, kVkLeft,
                                  kVkReturn, kVkEscape, 0x24, 0x23};
        if (rng_chance(r, 70))
            return (Event){EV_KEY, nav[rng_below(r, 8)], 0, 0, 0};
        return (Event){EV_KEY, 'A' + rng_below(r, 26), 0, 0, 0};
    }
    if (MainLoop_help_open(loop) && rng_chance(r, 35)) {
        static const int keys[] = {kVkEscape, kVkEscape, kVkDown,
                                   kVkUp, 0x22, 0x21, kVkSpace};
        return (Event){EV_KEY, keys[rng_below(r, 7)], 0, 0, 0};
    }
    const MainPanel panel = MainLoop_active_panel(loop);
    const int v = rng_below(r, 1000);
    if (v < 300 && panel != MainPanel_None) { /* panel object click */
        int kind;
        const int id = gen_obj_id(r, panel, &kind);
        return (Event){EV_OBJCLICK, kind, id, rng_chance(r, 15),
                       gen_mods(r) & 3};
    }
    if (v < 380) { /* ribbon / map / edit object click */
        static const int kinds[] = {3, 4, 0, 1}; /* map/edit ribbon, edit, map */
        const int kind = kinds[rng_below(r, 4)];
        const int id = kind == 3 ? 0x300 + rng_below(r, 0x35)
                     : kind == 4 ? 0x400 + rng_below(r, 0x31)
                     : (kind << 8) + rng_below(r, 0x20);
        return (Event){EV_OBJCLICK, kind, id, rng_chance(r, 15),
                       gen_mods(r) & 3};
    }
    if (v < 500) { /* raw mouse (menu bar, dashboard, map, drags) */
        const int type = rng_chance(r, 45) ? 1
                       : rng_chance(r, 40) ? 0
                       : rng_chance(r, 60) ? 2 : 3;
        int x, y;
        if (rng_chance(r, 35)) { /* menu bar / dashboard strip */
            x = rng_below(r, f->surface_w);
            y = rng_below(r, 90);
        } else {
            x = rng_below(r, f->surface_w + 64) - 32;
            y = rng_below(r, f->surface_h + 64) - 32;
        }
        const int button = rng_chance(r, 85) ? 1 : 2;
        return (Event){EV_MOUSE, type, x, y,
                       button | (gen_mods(r) << 8)};
    }
    if (v < 680) { /* key */
        static const int special[] = {kVkLeft, kVkRight, kVkUp,
            kVkDown, kVkSpace, kVkInsert, kVkDelete, kVkEscape,
            kVkReturn, kVkTab, 0x70, 0x79, kVkMenu, kVkBack, 0x21,
            0x22, 0x24, 0x23, '0', '1', '2', '3', '4'};
        int vk, mods = gen_mods(r);
        const int w = rng_below(r, 100);
        if (w < 45) vk = special[rng_below(r, 23)];
        else if (w < 85) vk = 'A' + rng_below(r, 26);
        else vk = rng_below(r, 256);
        if (rng_chance(r, 16)) { vk = 'A' + rng_below(r, 26); mods = 4; }
        return (Event){EV_KEY, vk, mods, 0, 0};
    }
    if (v < 730) { /* char */
        static const int chars[] = {27, 8, 13, 9, 'a', 'c', 'e', 'x',
                                    'Z', '0', ' '};
        const int ch = rng_chance(r, 60) ? chars[rng_below(r, 11)]
                                         : 32 + rng_below(r, 95);
        return (Event){EV_CHAR, ch, gen_mods(r), 0, 0};
    }
    if (v < 830) { /* timer: world really ticks */
        static const int elapsed[] = {0, 17, 34, 68, 340, 1000};
        return (Event){EV_TIMER, elapsed[rng_below(r, 6)], 0, 0, 0};
    }
    if (v < 890) { /* menu command */
        const int w = rng_below(r, 100);
        int cmd;
        if (w < 55) cmd = 0xfd00 | rng_below(r, 0x60);
        else if (w < 75) cmd = 0xf800 | (rng_below(r, 8) << 4) |
                               rng_below(r, 16);
        else if (w < 90) cmd = 0xfda0 + rng_below(r, 0x10);
        else cmd = rng_below(r, 0x10000);
        return (Event){EV_COMMAND, cmd, 0, 0, 0};
    }
    if (v < 940) /* journey step: open a (weighted) panel */
        return (Event){EV_PANEL, rng_below(r, MainPanel_PlantGenome + 1),
                       0, 0, 0};
    if (v < 960) { /* modal show */
        static const int codes[] = {0, 1, 2, 3, 4, 5, 0x3eb, 0x3ec,
                                    0x3f0, 0x40b, 0x1234};
        return (Event){EV_MODAL, 1 + rng_below(r, 4),
                       codes[rng_below(r, 11)], 0, 0};
    }
    if (v < 970) return (Event){EV_SAVEPROMPT, rng_below(r, 2), 0, 0, 0};
    if (v < 980) {
        static const int topics[] = {0x2db, 0x2dc, 0xc00, 0xd00,
                                     0x1400, 1, 0x9999};
        return (Event){EV_HELP, rng_below(r, 2),
                       topics[rng_below(r, 7)], 0, 0};
    }
    if (v < 988) {
        if (MainLoop_tutor_active(loop) && rng_chance(r, 80))
            return (Event){EV_TIMER, 1000, 0, 0, 0};
        return (Event){EV_TUTOR, 0, 0, 0, 0};
    }
    if (v < 995) {
        static const int sizes[][2] = {{640, 498}, {512, 256},
                                       {800, 600}, {320, 200}};
        const int s = rng_below(r, 4);
        return (Event){EV_RESIZE, sizes[s][0], sizes[s][1], 0, 0};
    }
    return (Event){EV_FOCUS, rng_below(r, 2), 0, 0, 0};
}

static bool run_sequence(const char *disc, uint64_t seq, uint64_t seed,
                         uint64_t event_count, uint64_t probe_every) {
    Fx f;
    if (!fx_init(&f, disc, seq)) {
        printf("journey seed=%" PRIu64 ": fixture init failed\n", seed);
        fx_free(&f);
        return false;
    }
    Rng rng = {seed * 0x9e3779b97f4a7c15ULL + 0x5eedULL};
    bool ok = true;
    uint64_t i = 0;
    for (; i < event_count && ok; ++i) {
        /* Macros: drag stroke / menu traversal / panel journey
         * (open panel, click around, Esc) expanded inline. */
        Event macro[8];
        int macro_n = 0;
        const int roll = rng_below(&rng, 1000);
        if (roll < 40) {
            Event down = gen_event(&f, &rng);
            down.kind = EV_MOUSE; down.a = 1;
            down.d = 1 | ((down.d >> 8) << 8);
            macro[macro_n++] = down;
            const int moves = 1 + rng_below(&rng, 3);
            for (int m = 0; m < moves; ++m) {
                Event mv = down; mv.a = 0;
                mv.b += rng_below(&rng, 161) - 80;
                mv.c += rng_below(&rng, 121) - 60;
                macro[macro_n++] = mv;
            }
            Event up = macro[macro_n - 1]; up.a = 2;
            macro[macro_n++] = up;
        } else if (roll < 80) {
            macro[macro_n++] = (Event){EV_KEY,
                'A' + rng_below(&rng, 26), 4, 0, 0};
            const int steps = 1 + rng_below(&rng, 3);
            static const int nav[] = {kVkDown, kVkUp, kVkRight,
                                      kVkLeft, 0x24, 0x23};
            for (int s = 0; s < steps; ++s)
                macro[macro_n++] = (Event){EV_KEY,
                    nav[rng_below(&rng, 6)], 0, 0, 0};
            macro[macro_n++] = (Event){EV_KEY,
                rng_chance(&rng, 65) ? kVkReturn : kVkEscape, 0, 0, 0};
        } else if (roll < 130) { /* panel journey */
            const int p = 1 + rng_below(&rng, MainPanel_PlantGenome);
            macro[macro_n++] = (Event){EV_PANEL, p, 0, 0, 0};
            const int clicks = 2 + rng_below(&rng, 4);
            for (int c = 0; c < clicks; ++c) {
                int kind;
                const int id = gen_obj_id(&rng, (MainPanel)p, &kind);
                macro[macro_n++] = (Event){EV_OBJCLICK, kind, id,
                                           rng_chance(&rng, 15),
                                           gen_mods(&rng) & 3};
            }
            macro[macro_n++] = (Event){EV_KEY, kVkEscape, 0, 0, 0};
        } else {
            macro[macro_n++] = gen_event(&f, &rng);
        }
        for (int m = 0; m < macro_n && ok; ++m) {
            route(&f, &macro[m]);
            ++g_cov_events;
            if (macro[m].kind >= 0 && macro[m].kind < 13)
                ++g_cov_by_kind[macro[m].kind];
            observe(&f);
            const char *why = NULL;
            if (!invariants(&f, &why)) {
                printf("INVARIANT seed=%" PRIu64 " event=%" PRIu64
                       " %s: kind=%d a=%d b=%d c=%d d=%d panel=%s "
                       "modal=%d depth=%d\nreplay: "
                       "SIMLIFE_S28_REPLAY=%" PRIu64 ":%" PRIu64 "\n",
                       seed, i, why, macro[m].kind, macro[m].a,
                       macro[m].b, macro[m].c, macro[m].d,
                       MainPanel_name(MainLoop_active_panel(&f.loop)),
                       (int)f.loop.modal.open, f.loop.sim_stop_depth,
                       seed, i + 1);
                ok = false;
            }
        }
        if (ok && probe_every && (i % probe_every) == probe_every - 1) {
            if (!full_probe(&f)) {
                printf("PROBE-FAIL seed=%" PRIu64 " event=%" PRIu64
                       "\nreplay: SIMLIFE_S28_REPLAY=%" PRIu64
                       ":%" PRIu64 "\n", seed, i, seed, i + 1);
                ok = false;
            }
        }
    }
    if (ok && !full_probe(&f)) ok = false;
    printf("journey seed=%" PRIu64 " world=%s events=%" PRIu64
           " %s quits=%" PRIu64 " saves=%" PRIu64 " dialog=%" PRIu64
           " ticks=%" PRIu64 " help_topics=%" PRIu64
           " panel_opens=%" PRIu64 " modal_shown=%" PRIu64
           " alive=%zu/%zu\n",
           seed, f.have_lif ? kGames[seq % 6] : "synthetic", i,
           ok ? "ok" : "FAILED", f.quits, f.saves, f.dialog_actions,
           f.ticks, f.help_topics, f.loop.panel.opens,
           f.loop.modal.shown, World_animal_alive(&f.world),
           World_plant_alive(&f.world));
    fx_free(&f);
    return ok;
}

/* Deterministic save-prompt semantics (data-loss guard). */
static void test_save_prompt_semantics(const char *disc) {
    Fx f;
    if (!fx_init(&f, disc, 0)) {
        CHECK(false, "save-prompt fixture init");
        fx_free(&f);
        return;
    }
    if (!f.have_lif) {
        f.save_result = 0;
        MainLoop_show_save_prompt(&f.loop,
                                  MainModalPending_SavePromptQuit);
        MainLoop_dismiss_modal(&f.loop, 6); /* Yes, save fails */
        CHECK(f.quits == 0, "Yes+failed save must not quit");
        f.save_result = 1;
    }
    const uint64_t quits0 = f.quits;
    MainLoop_show_save_prompt(&f.loop, MainModalPending_SavePromptQuit);
    MainLoop_dismiss_modal(&f.loop, 7); /* No: quit without saving */
    CHECK(f.quits == quits0 + 1, "No quits");
    MainLoop_show_save_prompt(&f.loop, MainModalPending_SavePromptQuit);
    MainLoop_dismiss_modal(&f.loop, 2); /* Cancel: abort */
    CHECK(f.quits == quits0 + 1, "Cancel aborts quit");
    MainLoop_show_save_prompt(&f.loop, MainModalPending_SavePromptQuit);
    MainLoop_dismiss_modal(&f.loop, 6); /* Yes: save then quit */
    CHECK(f.quits == quits0 + 2, "Yes+save quits");
    CHECK(save_probe(&f), "save reloads after prompt journey");
    fx_free(&f);
}

/* Deterministic regressions for the two bugs the journey fuzz
 * found (session 28): stale dialog flags on panel switch, and
 * tutor setup closing the foreground panel's window only. */
static void test_panel_switch_flags(const char *disc) {
    Fx f;
    if (!fx_init(&f, disc, 0)) {
        CHECK(false, "panel-switch fixture init");
        fx_free(&f);
        return;
    }
    MainLoop_open_panel(&f.loop, MainPanel_Populate);
    CHECK(f.world.state.gPopulateDialogOpen == 1, "populate flag set");
    MainLoop_open_panel(&f.loop, MainPanel_CensusGraph);
    CHECK(f.world.state.gPopulateDialogOpen == 0,
          "populate flag cleared on panel switch");
    MainLoop_open_panel(&f.loop, MainPanel_WorldDesign);
    MainLoop_open_panel(&f.loop, MainPanel_BioLab);
    CHECK(f.world.state.gBuildWorldDialogOpen == 0,
          "build flag cleared on panel switch");
    MainLoop_open_panel(&f.loop, MainPanel_Physics);
    MainLoop_open_panel(&f.loop, MainPanel_ClimateLab);
    CHECK(f.world.state.gPhysicsDialogOpen == 0,
          "physics flag cleared on panel switch");
    CHECK(!f.loop.panel.physics_snapshot_valid,
          "physics snapshot invalid after switch");
    /* Tutor setup closes lab windows: foreground panel must close. */
    MainLoop_open_panel(&f.loop, MainPanel_BioLab);
    MainLoop_start_tutorial(&f.loop);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_None,
          "tutor setup closes foreground BioLab panel");
    const char *why = NULL;
    CHECK(invariants(&f, &why), "invariants after tutor setup: %s",
          why ? why : "?");
    fx_free(&f);
}

static long env_long(const char *name, long fallback) {
    const char *v = getenv(name);
    if (!v || !*v) return fallback;
    char *end = NULL;
    const long n = strtol(v, &end, 10);
    return end != v ? n : fallback;
}

int main(int argc, char **argv) {
    const char *disc = argc > 1 ? argv[1] : NULL;
    test_save_prompt_semantics(disc);
    test_panel_switch_flags(disc);
    bool ok = true;
    const uint64_t probe_every =
        (uint64_t)env_long("SIMLIFE_S28_PROBE", 2000);
    const char *replay = getenv("SIMLIFE_S28_REPLAY");
    if (replay && *replay) {
        uint64_t seed = 1, count = 0;
        if (sscanf(replay, "%" SCNu64 ":%" SCNu64, &seed, &count) == 2)
            ok = run_sequence(disc, seed, seed, count, probe_every);
        else { printf("bad SIMLIFE_S28_REPLAY=%s\n", replay); ok = false; }
    } else {
        const long events = env_long("SIMLIFE_S28_EVENTS", 6000);
        const long seeds = env_long("SIMLIFE_S28_SEEDS", 3);
        const long seed0 = env_long("SIMLIFE_S28_SEED0", 1);
        for (long s = 0; s < seeds; ++s)
            if (!run_sequence(disc, (uint64_t)s,
                              (uint64_t)(seed0 + s),
                              (uint64_t)events, probe_every))
                ok = false;
    }
    static const char *const kind_names[13] = {
        "key", "char", "mouse", "timer", "command", "panel",
        "objclick", "modal", "tutor", "help", "focus", "resize",
        "saveprompt"};
    printf("journey total events=%" PRIu64 " probes=%" PRIu64
           " probe_events=%" PRIu64 " save_probes=%" PRIu64
           " max_stop_depth=%d max_queue=%d\n",
           g_cov_events, g_probes, g_probe_events, g_save_probes,
           g_max_depth, g_max_queue);
    for (int k = 0; k < 13; ++k)
        printf("  %-10s %" PRIu64 "\n", kind_names[k], g_cov_by_kind[k]);
    printf("  panels seen:");
    for (int p = 0; p < 18; ++p)
        printf(" %s=%" PRIu64, MainPanel_name((MainPanel)p),
               g_cov_panel[p]);
    printf("\n  modals seen: disaster=%" PRIu64 " news=%" PRIu64
           " general=%" PRIu64 " general_stop=%" PRIu64
           " save_prompt=%" PRIu64 "\n",
           g_cov_modal[1], g_cov_modal[2], g_cov_modal[3],
           g_cov_modal[4], g_cov_modal[5]);
    CHECK(ok, "journey sequences/probes failed (see above)");
    printf("session28_journey_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
