/* Session 21 sweep 3: input/device sweep (structured, not
 * random; complementary to session19 hunt 3 UI fuzz).
 * Keyboard reachability, mouse edges, double-click/modifier
 * matrices, focus/resize, modal/panel/help/tutorial traps.
 * See notes/session21_sweep3.md. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "input_handlers.h"
#include "main_loop.h"
#include "menu_ui.h"
#include "platform.h"
#include "shim/win16_shim.h"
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

/* ---- fixture (synthetic menu bar, as session18) ------------------- */
static void put32(SlBytes *out, size_t at, uint32_t v) {
    out->data[at] = (uint8_t)v;
    out->data[at + 1] = (uint8_t)(v >> 8);
    out->data[at + 2] = (uint8_t)(v >> 16);
    out->data[at + 3] = (uint8_t)(v >> 24);
}
static bool fx_load_menu_bar(void *ctx, int menu_id, MenuBar *out) {
    (void)ctx;
    (void)menu_id;
    static const char *const titles[] = {"&File", "S&peed", "&Windows"};
    static const char *const m0[] = {"&About", "---", "&New\tCtrl+N",
                                     "&Load",  "&Save", "Save &As",
                                     "---",    "&Quit"};
    static const char *const m1[] = {"&Pause", "&Fast"};
    static const char *const m2[] = {"&Census#33", "&Map"};
    static const char *const *const menus[] = {m0, m1, m2};
    static const size_t counts[] = {8, 2, 2};
    const size_t n = 3;
    size_t top = (n + 2) * 4, lists = (n + 1) * 4;
    for (size_t i = 0; i < n; ++i) lists += (counts[i] + 1) * 4;
    size_t str_at = top + lists;
    SlBytes payload;
    sl_bytes_init(&payload);
    size_t total = str_at;
    for (size_t i = 0; i < n; ++i) total += strlen(titles[i]) + 1;
    for (size_t i = 0; i < n; ++i)
        for (size_t j = 0; j < counts[i]; ++j)
            total += strlen(menus[i][j]) + 1;
    sl_bytes_resize(&payload, total);
    size_t list_at = top, at = str_at;
    put32(&payload, 0, (uint32_t)list_at);
    for (size_t i = 0; i < n; ++i) {
        put32(&payload, list_at + i * 4, (uint32_t)at);
        memcpy(payload.data + at, titles[i], strlen(titles[i]) + 1);
        at += strlen(titles[i]) + 1;
    }
    list_at += (n + 1) * 4;
    for (size_t m = 0; m < n; ++m) {
        put32(&payload, (m + 1) * 4, (uint32_t)list_at);
        for (size_t j = 0; j < counts[m]; ++j) {
            put32(&payload, list_at + j * 4, (uint32_t)at);
            memcpy(payload.data + at, menus[m][j],
                   strlen(menus[m][j]) + 1);
            at += strlen(menus[m][j]) + 1;
        }
        list_at += (counts[m] + 1) * 4;
    }
    parse_menu_bar(sl_const_byte_span(payload.data, payload.size), out);
    sl_bytes_free(&payload);
    return out->ok;
}
static bool fx_load_popup(void *ctx, int popup_id, PopupMenu *out) {
    (void)ctx;
    if (popup_id != 33) return false;
    static const uint8_t bytes[] = {0, 4, 6, 'C', 'e', 'n', 's', 'u',
                                    's', 7, '&', 'G', 'r', 'a', 'p',
                                    'h', 's', 1, '-', 8, '&', 'H',
                                    'i', 's', 't', 'o', 'r', 'y'};
    parse_popup(sl_const_byte_span(bytes, sizeof bytes), out);
    return out->ok;
}

typedef struct {
    SimState sim;
    MemorySink sink;
    MainLoop loop;
    GameInputHandler input;
    int quits, ui_events, last_object, last_event_word;
    char cheat[8];
} Fx;
static void fx_quit(void *ctx) { ++((Fx *)ctx)->quits; }
static void fx_ui(void *ctx, const UiEvent *ev) {
    Fx *f = (Fx *)ctx;
    ++f->ui_events;
    f->last_object = ev->object_id;
    f->last_event_word = ev->event_word;
}
static void fx_cheat(void *ctx, const char *code) {
    snprintf(((Fx *)ctx)->cheat, sizeof ((Fx *)ctx)->cheat, "%s", code);
}
static void fx_init(Fx *f) {
    memset(f, 0, sizeof *f);
    shim_reset();
    SimState_init(&f->sim);
    MemorySink_init(&f->sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    hooks.load_menu_bar.fn = fx_load_menu_bar;
    hooks.load_menu_bar.ctx = f;
    hooks.load_popup.fn = fx_load_popup;
    hooks.load_popup.ctx = f;
    hooks.quit.fn = fx_quit;
    hooks.quit.ctx = f;
    MainLoop_init(&f->loop, &f->sim, MemorySink_as_sink(&f->sink),
                  &hooks);
    InputHooks ih;
    MainLoop_make_input_hooks(&f->loop, &ih);
    ih.ui_event.fn = fx_ui;
    ih.ui_event.ctx = f;
    ih.cheat.fn = fx_cheat;
    ih.cheat.ctx = f;
    GameInputHandler_init(&f->input, &f->sim, &ih);
    MainLoop_bind_input(&f->loop, &f->input);
    CHECK(MainLoop_install_menu_bar(&f->loop, 0), "bar installs");
}
static void fx_free(Fx *f) {
    GameInputHandler_free(&f->input);
    MainLoop_free(&f->loop);
    MemorySink_free(&f->sink);
}
static void dispatch(Fx *f, int message, int w, int32_t l) {
    Win16Msg msg;
    Win16Msg_init(&msg);
    msg.message = (Word)message;
    msg.w_param = (Word)w;
    msg.l_param = l;
    Win16InputAction a = shim_classify_input(&msg);
    GameInputHandler_handle(&f->input, &msg, &a);
}
static int32_t pack_xy(int x, int y) {
    return (int32_t)(((uint32_t)(uint16_t)y << 16) | (uint16_t)x);
}

/* ---- 1. SDL VK mapping matrix ------------------------------------- */
static void test_vk_mapping(void) {
    /* Punctuation must not collide with Insert/Delete/etc. */
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, '-') == 0xbd, "-");
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, '.') == 0xbe, ".");
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, '/') == 0xbf, "/");
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, ';') == 0xba, ";");
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, '=') == 0xbb, "=");
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, '[') == 0xdb, "[");
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, '\\') == 0xdc, "\\");
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, ']') == 0xdd, "]");
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, '\'') == 0xde, "'");
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, '`') == 0xc0, "`");
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, ',') == 0xbc, ",");
    /* Shifted symbols -> base VK (Win32 reports base + Shift). */
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, '!') == '1', "!");
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, '_') == 0xbd, "_");
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, '?') == 0xbf, "?");
    /* Keypad: Shift+KP0..4 are the speed accelerators. */
    for (int i = 0; i <= 9; ++i) {
        const int sdl = i == 0 ? 1073741922 : 1073741912 + i;
        CHECK(vk_from_backend_key(PlatformBackend_Sdl, sdl) == 0x60 + i,
              "KP%d", i);
    }
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, 1073741912) == 0x0d,
          "KP enter");
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, 1073741907) == 0x90,
          "numlock");
    /* Unmapped SDL special: 0, not a truncating raw value. */
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, 1073742000) == 0,
          "unmapped special -> 0");
    /* Letters/digits/F-keys/arrows unchanged. */
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, 'a') == 'A', "a");
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, '5') == '5', "5");
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, 1073741882) == 0x70,
          "F1");
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, 1073741893) == 0x7b,
          "F12");
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, 1073741903) == 0x27,
          "right");
    /* Win32/headless pass through. */
    CHECK(vk_from_backend_key(PlatformBackend_Win32, 0x2d) == 0x2d,
          "win32 insert");
}

/* ---- 2. translate_event button/modifier matrix -------------------- */
static void test_translate_matrix(void) {
    static const int bases[4] = {0, 0x201, 0x207, 0x204};
    int combos = 0;
    for (int button = 0; button <= 5; ++button)
        for (int kind = 0; kind < 3; ++kind)
            for (int mods = 0; mods < 8; ++mods) {
                PlatformEvent e;
                PlatformEvent_init(&e);
                e.type = kind == 0   ? PlatformEventType_MouseDown
                         : kind == 1 ? PlatformEventType_MouseUp
                                     : PlatformEventType_MouseDoubleClick;
                e.button = button;
                e.x = -5;
                e.y = 700;
                e.modifiers = (mods & 1 ? kModShift : 0) |
                              (mods & 2 ? kModControl : 0) |
                              (mods & 4 ? kModAlt : 0);
                e.buttons = kButtonHeldLeft | kButtonHeldMiddle;
                PlatformTranslatedInput t =
                    translate_event(&e, PlatformBackend_Headless);
                ++combos;
                if (button < 1 || button > 3) {
                    CHECK(t.message == 0, "side button %d no msg",
                          button);
                    continue;
                }
                const int want = bases[button] + (kind == 2 ? 2 : kind);
                CHECK(t.message == want, "btn%d kind%d msg %x != %x",
                      button, kind, t.message, want);
                CHECK((t.w_param & 0x0001) != 0, "MK_LBUTTON held");
                CHECK((t.w_param & 0x0010) != 0, "MK_MBUTTON held");
                CHECK(((t.w_param & 0x0004) != 0) == ((mods & 1) != 0),
                      "MK_SHIFT mods%d", mods);
                CHECK(((t.w_param & 0x0008) != 0) == ((mods & 2) != 0),
                      "MK_CONTROL mods%d", mods);
                /* Negative coords survive pack/unpack as int16. */
                Win16Msg msg;
                Win16Msg_init(&msg);
                msg.message = (Word)t.message;
                msg.w_param = (Word)t.w_param;
                msg.l_param = (Win16_Long)t.l_param;
                Win16InputAction a = shim_classify_input(&msg);
                CHECK(a.x == -5 && a.y == 700, "xy %d,%d", a.x, a.y);
                CHECK(a.button == button, "classify button");
                CHECK(a.double_click == (kind == 2), "dbl flag");
            }
    printf("translate matrix combos: %d\n", combos);
    /* Move carries held buttons; key alt -> SYSKEYDOWN. */
    PlatformEvent e;
    PlatformEvent_init(&e);
    e.type = PlatformEventType_MouseMove;
    e.buttons = kButtonHeldLeft;
    CHECK(translate_event(&e, PlatformBackend_Headless).w_param == 1,
          "move MK_LBUTTON");
    e.type = PlatformEventType_KeyDown;
    e.key = 'A';
    e.modifiers = kModAlt;
    PlatformTranslatedInput t =
        translate_event(&e, PlatformBackend_Headless);
    CHECK(t.message == 0x0104, "alt keydown syskey");
    e.type = PlatformEventType_KeyUp;
    CHECK(translate_event(&e, PlatformBackend_Headless).message ==
              0x0105,
          "alt keyup syskey");
}

/* ---- 3. scale + left-down state ----------------------------------- */
static void test_scale_and_button_state(void) {
    CHECK(platform_scale_coord(-1, 1280, 640) == -1, "neg floor");
    CHECK(platform_scale_coord(-3, 1280, 640) == -2, "neg floor 2");
    CHECK(platform_scale_coord(0, 1280, 640) == 0, "zero");
    CHECK(platform_scale_coord(1279, 1280, 640) == 639, "last px");
    CHECK(platform_scale_coord(1280, 1280, 640) == 640, "right edge");
    CHECK(platform_scale_coord(100000, 10, 640) == 32767, "clamp hi");
    CHECK(platform_scale_coord(-100000, 10, 640) == -32768, "clamp lo");
    CHECK(platform_scale_coord(50, 0, 640) == 50, "no window");
    CHECK(platform_scale_coord(50, 640, 640) == 50, "identity");
    PlatformEvent e;
    PlatformEvent_init(&e);
    e.button = 1;
    e.type = PlatformEventType_MouseDown;
    CHECK(platform_left_down_after(&e, false), "down presses");
    e.type = PlatformEventType_MouseUp;
    CHECK(!platform_left_down_after(&e, true), "up releases");
    e.type = PlatformEventType_MouseDoubleClick;
    CHECK(platform_left_down_after(&e, false), "dblclick presses");
    e.type = PlatformEventType_FocusLost;
    CHECK(!platform_left_down_after(&e, true), "focus releases");
    e.type = PlatformEventType_MouseMove;
    CHECK(platform_left_down_after(&e, true), "move keeps");
    e.type = PlatformEventType_MouseDown;
    e.button = 3;
    CHECK(!platform_left_down_after(&e, false), "right keeps left");
    CHECK(platform_left_down_after(&e, true), "right keeps held");
}

/* ---- 4. menu keyboard exhaustive + mouse edges -------------------- */
static void test_menu_keyboard_exhaustive(void) {
    Fx f;
    fx_init(&f);
    const MenuBar *bar = MainLoop_menu_bar(&f.loop);
    int items = 0, enabled = 0, visited = 0;
    for (size_t m = 0; m < bar->menus.size; ++m) {
        const int mnemonic =
            menu_label_mnemonic(sl_string_cstr(&bar->menus.data[m].title));
        CHECK(mnemonic != 0, "menu %zu mnemonic", m);
        CHECK(MainLoop_on_menu_key(&f.loop, mnemonic, true, false,
                                   false),
              "alt+mnemonic opens %zu", m);
        CHECK(f.loop.menu_ui.open_menu == (int)m, "menu %zu open", m);
        /* Down-cycle must visit every enabled item exactly. */
        bool seen[32] = {false};
        int want = 0;
        for (size_t i = 0; i < bar->menus.data[m].items.size; ++i) {
            ++items;
            if (!bar->menus.data[m].items.data[i].separator) {
                ++enabled;
                ++want;
            }
        }
        for (int step = 0; step < want; ++step) {
            const int it = f.loop.menu_ui.item;
            CHECK(it >= 0 && it < 32 && !seen[it],
                  "menu %zu visit %d", m, it);
            if (it >= 0 && it < 32) seen[it] = true;
            ++visited;
            CHECK(MainLoop_on_menu_key(&f.loop, kVkDown, false, false,
                                       false),
                  "down consumed");
        }
        CHECK(MainLoop_on_menu_key(&f.loop, kVkEscape, false, false,
                                   false),
              "esc to bar");
        CHECK(MainLoop_on_menu_key(&f.loop, kVkEscape, false, false,
                                   false),
              "esc disengage");
        CHECK(!MainLoop_menu_engaged(&f.loop), "disengaged");
    }
    printf("synthetic menus: %d items, %d enabled, %d visited\n", items,
           enabled, visited);
    CHECK(visited == enabled, "all enabled visited");
    /* Modifier matrix while disengaged: only Alt+mnemonic /
     * F10 / Alt engage; Ctrl/Shift/plain letters do not. */
    for (int mods = 0; mods < 8; ++mods) {
        const bool alt = (mods & 4) != 0, ctrl = (mods & 2) != 0,
                   shift = (mods & 1) != 0;
        const bool consumed =
            MainLoop_on_menu_key(&f.loop, 'F', alt, ctrl, shift);
        const bool want = alt && !ctrl;
        CHECK(consumed == want, "menu F mods%d consumed %d", mods,
              consumed);
        if (MainLoop_menu_engaged(&f.loop)) MainLoop_close_menu(&f.loop);
    }
    fx_free(&f);
}

static void test_menu_mouse_edges(void) {
    Fx f;
    fx_init(&f);
    const MenuBar *bar = MainLoop_menu_bar(&f.loop);
    /* Hover title highlights only (session 27: engaging on
     * hover swallowed keys); empty-bar click not swallowed. */
    CHECK(!MainLoop_on_menu_mouse(&f.loop, NULL, 0, 10, 5, 640, 480),
          "hover does not engage");
    CHECK(!MainLoop_menu_engaged(&f.loop), "not engaged");
    CHECK(!MainLoop_on_menu_mouse(&f.loop, NULL, 1, 630, 5, 640, 480),
          "empty-bar click passes");
    CHECK(!MainLoop_menu_engaged(&f.loop), "cancelled");
    /* Click title opens; border clicks do not activate. */
    const int tx = MenuUi_title_x(bar, NULL, 0);
    CHECK(MainLoop_on_menu_mouse(&f.loop, NULL, 1, tx + 2, 5, 640, 480),
          "title click opens");
    CHECK(f.loop.menu_ui.open_menu == 0, "file open");
    RectI r = MenuUi_dropdown_rect(&f.loop.menu_ui, bar,
                                   &f.loop.menu_state, NULL);
    const uint64_t cmds = f.loop.stats.menu_commands;
    const int borders[][2] = {{r.left + 5, r.top},
                              {r.left, r.top + 5},
                              {r.right, r.top + 5},
                              {r.left + 5, r.bottom},
                              {r.left, r.top},
                              {r.right, r.bottom}};
    for (size_t i = 0; i < sizeof borders / sizeof borders[0]; ++i) {
        /* Reopen if a border click cancelled. */
        if (f.loop.menu_ui.open_menu != 0)
            MainLoop_on_menu_key(&f.loop, 'F', true, false, false);
        MainLoop_on_menu_mouse(&f.loop, NULL, 1, borders[i][0],
                               borders[i][1], 640, 480);
        CHECK(f.loop.stats.menu_commands == cmds,
              "border %zu no activation", i);
    }
    /* Negative / off-surface clicks cancel, swallowed. */
    if (!MainLoop_menu_engaged(&f.loop))
        MainLoop_on_menu_key(&f.loop, 'F', true, false, false);
    CHECK(MainLoop_on_menu_mouse(&f.loop, NULL, 1, -100, -100, 640,
                                 480),
          "off-surface cancel swallowed");
    CHECK(!MainLoop_menu_engaged(&f.loop), "cancelled off-surface");
    /* Item interior click activates exactly once. */
    MainLoop_on_menu_key(&f.loop, 'F', true, false, false);
    r = MenuUi_dropdown_rect(&f.loop.menu_ui, bar, &f.loop.menu_state,
                             NULL);
    CHECK(MainLoop_on_menu_mouse(&f.loop, NULL, 1, r.left + 10,
                                 r.top + 1 + 7, 640, 480),
          "item click");
    CHECK(f.loop.stats.menu_commands == cmds + 1, "one command");
    fx_free(&f);
}

/* ---- 5. modal / help / rename keyboard ---------------------------- */
static void test_modal_help_rename(void) {
    Fx f;
    fx_init(&f);
    /* Save prompt: 3 buttons, Tab fwd, Shift+Tab back, wrap. */
    CHECK(MainLoop_show_save_prompt(
              &f.loop, MainModalPending_SavePromptQuit),
          "prompt");
    CHECK(f.loop.modal.focus == 0, "focus yes");
    CHECK(MainLoop_on_modal_key_ex(&f.loop, kVkTab, true), "shift-tab");
    CHECK(f.loop.modal.focus == 2, "shift-tab to cancel");
    CHECK(MainLoop_on_modal_key_ex(&f.loop, kVkTab, false), "tab");
    CHECK(f.loop.modal.focus == 0, "tab wraps to yes");
    CHECK(MainLoop_on_modal_key(&f.loop, kVkLeft), "left");
    CHECK(f.loop.modal.focus == 2, "left to cancel");
    CHECK(MainLoop_on_modal_key(&f.loop, kVkEscape), "esc");
    CHECK(!MainLoop_modal_open(&f.loop), "esc cancels prompt");
    CHECK(f.quits == 0, "no quit on cancel");
    /* Disaster modal (OK only): Esc ignored, Enter dismisses. */
    f.sim.gMessagesOn = 1;
    CHECK(MainLoop_show_disaster_dialog(&f.loop, 1), "disaster");
    CHECK(MainLoop_on_modal_key(&f.loop, kVkEscape), "esc consumed");
    CHECK(MainLoop_modal_open(&f.loop), "esc ignored for OK modal");
    CHECK(MainLoop_on_modal_key(&f.loop, 'Q'), "letter consumed");
    CHECK(MainLoop_modal_open(&f.loop), "letter no dismiss");
    CHECK(MainLoop_on_modal_key(&f.loop, kVkReturn), "enter");
    CHECK(!MainLoop_modal_open(&f.loop), "enter dismisses");
    /* Rename owns KeyDown; Char types/commits/cancels. */
    f.loop.panel.lab_rename_active = true;
    snprintf(f.loop.panel.lab_rename_text,
             sizeof f.loop.panel.lab_rename_text, "Ab");
    const int keys[] = {'Q', kVkReturn, kVkEscape, 0x79, kVkLeft, 'F'};
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; ++i)
        CHECK(MainLoop_on_rename_key(&f.loop, keys[i]),
              "rename owns key %zu", i);
    CHECK(MainLoop_on_char(&f.loop, 'c'), "type c");
    CHECK(strcmp(f.loop.panel.lab_rename_text, "Abc") == 0, "typed");
    CHECK(MainLoop_on_char(&f.loop, 0x08), "backspace");
    CHECK(strcmp(f.loop.panel.lab_rename_text, "Ab") == 0, "erased");
    CHECK(MainLoop_on_char(&f.loop, 0x1b), "esc char");
    CHECK(!MainLoop_rename_active(&f.loop), "rename cancelled");
    CHECK(!MainLoop_on_rename_key(&f.loop, 'Q'), "rename done");
    fx_free(&f);
}

/* ---- 6. focus-loss transients + held object ----------------------- */
static void test_focus_transients(void) {
    Fx f;
    fx_init(&f);
    MainLoop_on_menu_key(&f.loop, 'F', true, false, false);
    CHECK(MainLoop_menu_engaged(&f.loop), "menu engaged");
    f.loop.panel.lab_dragging = true;
    census_popup_menu_begin(&f.loop.panel.census_state.popup, 1, 4, 0);
    CHECK(f.loop.panel.census_state.popup.open, "popup open");
    /* Modal + rename persist across the cancel. */
    MainLoop_show_save_prompt(&f.loop, MainModalPending_SavePromptQuit);
    f.loop.panel.lab_rename_active = true;
    MainLoop_cancel_input_transients(&f.loop);
    CHECK(!MainLoop_menu_engaged(&f.loop), "menu cancelled");
    CHECK(!f.loop.panel.lab_dragging, "drag cancelled");
    CHECK(!f.loop.panel.census_state.popup.open ||
              f.loop.panel.census_state.popup.finished,
          "popup cancelled");
    CHECK(MainLoop_modal_open(&f.loop), "modal persists");
    CHECK(MainLoop_rename_active(&f.loop), "rename persists");
    MainLoop_dismiss_modal(&f.loop, 2);
    /* Held object release. */
    UiObject obj;
    UiObject_init(&obj);
    obj.id = 0x404;
    obj.kind = UiWindowKind_EditRibbon;
    obj.rect.left=0; obj.rect.top=0; obj.rect.right=20; obj.rect.bottom=20;
    obj.selected = true;
    GameInputHandler_add_object(&f.input, &obj);
    f.input.state.held_object = 0x404;
    f.input.state.prox_object = 0x404;
    GameInputHandler_release_held(&f.input);
    CHECK(f.input.state.held_object == 0, "held cleared");
    CHECK(f.input.state.prox_object == 0, "prox cleared");
    CHECK(!f.input.objects.data[0].selected, "selection cleared");
    fx_free(&f);
}

/* ---- 7. game keyboard: cursor, space/insert, cheat matrix --------- */
static void test_game_keyboard(void) {
    Fx f;
    fx_init(&f);
    UiObject obj;
    UiObject_init(&obj);
    obj.id = 0x404; /* ribbon pause */
    obj.kind = UiWindowKind_EditRibbon;
    obj.rect.left=16; obj.rect.top=16; obj.rect.right=48; obj.rect.bottom=48;
    GameInputHandler_add_object(&f.input, &obj);
    GameInputHandler_set_edit_mode(&f.input, true); /* session 49 */
    GameInputHandler_set_cursor_surface(&f.input, 640, 480);
    Win16_SetCursorPos(24, 24);
    const int speed0 = f.input.state.sim_speed;
    dispatch(&f, 0x0100, kVkSpace, 1);
    CHECK(f.input.state.sim_speed != speed0, "space pauses");
    dispatch(&f, 0x0100, kVkSpace, 1 | (1 << 30)); /* repeat */
    CHECK(f.input.state.sim_speed != speed0, "space repeat no toggle");
    dispatch(&f, 0x0100, kVkInsert, 1);
    CHECK(f.input.state.sim_speed == speed0, "insert resumes");
    /* Arrow clamp at all four edges, no wrap. */
    Win16_SetCursorPos(636, 476);
    for (int i = 0; i < 10; ++i) dispatch(&f, 0x0100, kVkRight, 1);
    for (int i = 0; i < 10; ++i) dispatch(&f, 0x0100, kVkDown, 1);
    Win16Point pos = {0, 0};
    Win16_GetCursorPos(&pos);
    CHECK(pos.x == 639 && pos.y == 479, "clamp SE %d,%d", pos.x, pos.y);
    for (int i = 0; i < 200; ++i) dispatch(&f, 0x0100, kVkLeft, 1);
    for (int i = 0; i < 200; ++i) dispatch(&f, 0x0100, kVkUp, 1);
    Win16_GetCursorPos(&pos);
    CHECK(pos.x == 0 && pos.y == 0, "clamp NW %d,%d", pos.x, pos.y);
    /* Sweep 6: surface wider than int16 must clamp to 32767,
     * not wrap negative on assignment. */
    GameInputHandler_set_cursor_surface(&f.input, 100000, 100000);
    Win16_SetCursorPos(32760, 32760);
    for (int i = 0; i < 10; ++i) dispatch(&f, 0x0100, kVkRight, 1);
    for (int i = 0; i < 10; ++i) dispatch(&f, 0x0100, kVkDown, 1);
    Win16_GetCursorPos(&pos);
    CHECK(pos.x == 32767 && pos.y == 32767,
          "clamp int16 surface %d,%d", pos.x, pos.y);
    GameInputHandler_set_cursor_surface(&f.input, 640, 480);
    /* Cheat ring case matrix: plain lower, Shift upper,
     * Caps upper, Shift+Caps lower; Return resets. */
    SlString code;
    sl_string_init(&code);
    sl_string_assign(&code, "test");
    GameInputHandler_set_cheat_codes(&f.input, &code, 1);
    sl_string_free(&code);
    const char *word = "TEST";
    for (int i = 0; word[i]; ++i) dispatch(&f, 0x0100, word[i], 1);
    CHECK(strcmp(f.cheat, "test") == 0, "cheat plain %s", f.cheat);
    f.cheat[0] = '\0';
    shim_set_key_state(kVkShift, true);
    for (int i = 0; word[i]; ++i) dispatch(&f, 0x0100, word[i], 1);
    CHECK(f.cheat[0] == '\0', "cheat shift is TEST, no match");
    shim_set_key_state(kVkShift, false);
    dispatch(&f, 0x0100, kVkReturn, 1);
    CHECK(f.input.state.cheat_count == 0, "return resets ring");
    fx_free(&f);
}

/* ---- 8. mouse buttons / held selection / populate ----------------- */
static void test_mouse_buttons(void) {
    Fx f;
    fx_init(&f);
    UiObject obj;
    UiObject_init(&obj);
    obj.id = 0x500;
    obj.kind = UiWindowKind_MapRibbon;
    obj.rect.left=0; obj.rect.top=0; obj.rect.right=40; obj.rect.bottom=40;
    obj.flags24 = 0x01; /* selectable-ish; exact bits in header */
    GameInputHandler_add_object(&f.input, &obj);
    /* Right down toggles help, right up emits, middle inert,
     * left dblclick emits dbl event word. */
    CHECK(!shim_help_mode(), "help off");
    dispatch(&f, 0x0204, 0x0002, pack_xy(10, 10)); /* RBUTTONDOWN */
    CHECK(shim_help_mode(), "right down help on");
    dispatch(&f, 0x0204, 0x0002, pack_xy(10, 10));
    CHECK(!shim_help_mode(), "right down help off");
    const int before = f.ui_events;
    dispatch(&f, 0x0207, 0x0010, pack_xy(10, 10)); /* MBUTTONDOWN */
    dispatch(&f, 0x0208, 0x0000, pack_xy(10, 10)); /* MBUTTONUP */
    CHECK(f.ui_events == before, "middle inert");
    dispatch(&f, 0x0203, 0x0001, pack_xy(10, 10)); /* LBUTTONDBLCLK */
    CHECK(f.ui_events == before + 1, "dblclick emits");
    CHECK((f.last_event_word & kEventLeftDblClk) != 0, "dbl word");
    /* Held-button move keeps selection; unheld move clears. */
    f.input.objects.data[0].selected = true;
    dispatch(&f, 0x0200, 0x0001, pack_xy(100, 100)); /* move MK_L */
    CHECK(f.input.objects.data[0].selected, "held move keeps sel");
    dispatch(&f, 0x0200, 0x0000, pack_xy(100, 100));
    CHECK(!f.input.objects.data[0].selected, "unheld move clears");
    /* Off-object / negative clicks: no event, no crash. */
    const int ev0 = f.ui_events;
    dispatch(&f, 0x0201, 0x0001, pack_xy(-1000, -1000));
    dispatch(&f, 0x0201, 0x0001, pack_xy(30000, 30000));
    dispatch(&f, 0x0202, 0x0000, pack_xy(-1, -1));
    CHECK(f.ui_events == ev0, "off-object clicks inert");
    /* Populate Ctrl +/-10 with clamps (modifier bit 2). */
    CHECK(MainLoop_open_panel(&f.loop, MainPanel_Populate), "populate");
    UiEvent ev;
    UiEvent_init(&ev);
    ev.kind = UiWindowKind_Populate;
    ev.object_id = 0x60d;
    ev.event_word = kEventLeftDown;
    f.loop.panel.populate_count = 395;
    ev.modifier_word = 4; /* Ctrl */
    MainLoop_on_panel_event(&f.loop, &ev);
    CHECK(f.loop.panel.populate_count == 400, "ctrl+10 clamp %d",
          f.loop.panel.populate_count);
    ev.modifier_word = 3; /* Shift: plain +1, already at cap */
    MainLoop_on_panel_event(&f.loop, &ev);
    CHECK(f.loop.panel.populate_count == 400, "shift is not +10");
    ev.object_id = 0x60e;
    ev.modifier_word = 4;
    MainLoop_on_panel_event(&f.loop, &ev);
    CHECK(f.loop.panel.populate_count == 390, "ctrl-10 %d",
          f.loop.panel.populate_count);
    f.loop.panel.populate_count = 5;
    MainLoop_on_panel_event(&f.loop, &ev);
    CHECK(f.loop.panel.populate_count == 1, "ctrl-10 floor");
    fx_free(&f);
}

/* ---- 9. every panel opens + keyboard close route ------------------ */
static void test_panels_keyboard_close(void) {
    Fx f;
    fx_init(&f);
    int opened = 0;
    for (int p = MainPanel_BioLab; p <= MainPanel_PlantGenome; ++p) {
        CHECK(MainLoop_open_panel(&f.loop, (MainPanel)p), "panel %d", p);
        CHECK(MainLoop_active_panel(&f.loop) == (MainPanel)p,
              "panel %d active", p);
        ++opened;
        /* Ctrl+E route: Edit-window menu command closes panel. */
        MainLoop_dispatch_command(&f.loop, 0xfd45);
        CHECK(MainLoop_active_panel(&f.loop) == MainPanel_None,
              "panel %d keyboard-closed", p);
    }
    printf("panels opened/closed by command: %d\n", opened);
    CHECK(opened == 17, "17 panels");
    fx_free(&f);
}

/* ---- 10. disc: real menus, accelerators, checksum ----------------- */
typedef struct {
    int index, type;
    SlBytes payload;
} Record;
typedef struct {
    Record *data;
    size_t size, cap;
} Records;
static bool read_all(const char *path, SlBytes *out) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;
    uint8_t buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, fp)) > 0)
        sl_bytes_append(out, buf, n);
    fclose(fp);
    return true;
}
static bool disc_load(void *ctx, int id, MenuBar *out) {
    Records *r = (Records *)ctx;
    for (size_t i = 0; i < r->size; ++i)
        if (r->data[i].type == 6 && r->data[i].index == id) {
            parse_menu_bar(sl_const_byte_span(r->data[i].payload.data,
                                              r->data[i].payload.size),
                           out);
            return out->ok;
        }
    return false;
}
static bool disc_popup(void *ctx, int id, PopupMenu *out) {
    Records *r = (Records *)ctx;
    for (size_t i = 0; i < r->size; ++i)
        if (r->data[i].type == 6 && r->data[i].index == id) {
            parse_popup(sl_const_byte_span(r->data[i].payload.data,
                                           r->data[i].payload.size),
                        out);
            return out->ok;
        }
    return false;
}

static void test_disc(const char *arg) {
    char dir[1024], path[1200];
    snprintf(dir, sizeof dir, "%s/SIMLIFE", arg);
    snprintf(path, sizeof path, "%s/WINGALF.DAT", dir);
    FILE *probe = fopen(path, "rb");
    if (!probe) {
        snprintf(dir, sizeof dir, "%s", arg);
        snprintf(path, sizeof path, "%s/WINGALF.DAT", dir);
        probe = fopen(path, "rb");
    }
    if (!probe) {
        printf("disc data not found under %s; skipped\n", arg);
        return;
    }
    fclose(probe);
    SlBytes dat, ndx;
    sl_bytes_init(&dat);
    sl_bytes_init(&ndx);
    snprintf(path, sizeof path, "%s/WINGALF.DAT", dir);
    CHECK(read_all(path, &dat), "wingalf dat");
    snprintf(path, sizeof path, "%s/WINGALF.NDX", dir);
    CHECK(read_all(path, &ndx), "wingalf ndx");
    Records recs;
    memset(&recs, 0, sizeof recs);
    const uint32_t count = (uint32_t)ndx.data[0] |
                           ((uint32_t)ndx.data[1] << 8) |
                           ((uint32_t)ndx.data[2] << 16) |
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
        SL_VEC_PUSH(recs, rec);
    }
    sl_bytes_free(&dat);
    sl_bytes_free(&ndx);

    Fx f;
    memset(&f, 0, sizeof f);
    shim_reset();
    SimState_init(&f.sim);
    MemorySink_init(&f.sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    hooks.load_menu_bar.fn = disc_load;
    hooks.load_menu_bar.ctx = &recs;
    hooks.load_popup.fn = disc_popup;
    hooks.load_popup.ctx = &recs;
    hooks.quit.fn = fx_quit;
    hooks.quit.ctx = &f;
    MainLoop_init(&f.loop, &f.sim, MemorySink_as_sink(&f.sink), &hooks);
    InputHooks ih;
    MainLoop_make_input_hooks(&f.loop, &ih);
    GameInputHandler_init(&f.input, &f.sim, &ih);
    MainLoop_bind_input(&f.loop, &f.input);
    CHECK(MainLoop_install_menu_bar(&f.loop, 0), "real bar");
    const MenuBar *bar = MainLoop_menu_bar(&f.loop);
    int menus = 0, items = 0, enabled = 0, visited = 0, submenus = 0,
        sub_items = 0, sub_visited = 0;
    for (size_t m = 0; m < bar->menus.size; ++m) {
        ++menus;
        const int mnemonic =
            menu_label_mnemonic(sl_string_cstr(&bar->menus.data[m].title));
        CHECK(mnemonic != 0, "real menu %zu mnemonic", m);
        CHECK(MainLoop_on_menu_key(&f.loop, mnemonic, true, false,
                                   false),
              "real alt+mnemonic %zu", m);
        int want = 0;
        for (size_t i = 0; i < bar->menus.data[m].items.size; ++i) {
            ++items;
            if (!bar->menus.data[m].items.data[i].separator) {
                ++enabled;
                ++want;
            }
        }
        bool seen[64] = {false};
        for (int step = 0; step < want; ++step) {
            const int it = f.loop.menu_ui.item;
            CHECK(it >= 0 && it < 64 && !seen[it], "real visit %d", it);
            if (it >= 0 && it < 64) seen[it] = true;
            ++visited;
            /* Submenu flyout traversal for this item. */
            const MenuItem *mi = &bar->menus.data[m].items.data[it];
            if (mi->submenu_popup_id >= 0) {
                ++submenus;
                CHECK(MainLoop_on_menu_key(&f.loop, kVkRight, false,
                                           false, false),
                      "flyout opens");
                if (f.loop.menu_ui.submenu_open) {
                    int swant = 0;
                    for (size_t i = 1;
                         i < f.loop.menu_ui.submenu.items.size; ++i) {
                        ++sub_items;
                        if (!is_separator_label(
                                &f.loop.menu_ui.submenu.items.data[i]))
                            ++swant;
                    }
                    bool sseen[64] = {false};
                    for (int s2 = 0; s2 < swant; ++s2) {
                        const int si = f.loop.menu_ui.sub_item;
                        CHECK(si >= 1 && si < 64 && !sseen[si],
                              "flyout visit %d", si);
                        if (si >= 1 && si < 64) sseen[si] = true;
                        ++sub_visited;
                        MainLoop_on_menu_key(&f.loop, kVkDown, false,
                                             false, false);
                    }
                    MainLoop_on_menu_key(&f.loop, kVkEscape, false,
                                         false, false);
                }
            }
            MainLoop_on_menu_key(&f.loop, kVkDown, false, false, false);
        }
        MainLoop_on_menu_key(&f.loop, kVkEscape, false, false, false);
        MainLoop_on_menu_key(&f.loop, kVkEscape, false, false, false);
    }
    printf("real menus: %d menus, %d items (%d enabled, %d visited), "
           "%d submenus, %d flyout items (%d visited)\n",
           menus, items, enabled, visited, submenus, sub_items,
           sub_visited);
    CHECK(visited == enabled, "real all enabled visited");

    /* Real accelerator table: brute-force vk x mods x
     * KeyDown/Char must find exactly the 62 entries, and
     * every command must dispatch without trapping (modal
     * dismissed by Esc/Enter, panel closed, quit counted). */
    SlBytes exe;
    sl_bytes_init(&exe);
    snprintf(path, sizeof path, "%s/SIMLIFEW.EXE", dir);
    if (read_all(path, &exe)) {
        int dialogs = 0;
        Haccel accel = shim_load_ne_ui_resources(
            shim_byte_span(exe.data, exe.size), &dialogs);
        CHECK(accel != 0 && shim_accelerator_count(accel) == 62,
              "62 accelerators");
        MainLoop_set_accelerator(&f.loop, (int)accel);
        int found = 0, dispatched = 0;
        static const int msgs[2] = {0x0100, 0x0102};
        for (int mi = 0; mi < 2; ++mi)
            for (int vk = 0; vk < 256; ++vk)
                for (int mods = 0; mods < 8; ++mods) {
                    shim_set_key_state(kVkShift, (mods & 1) != 0);
                    shim_set_key_state(kVkControl, (mods & 2) != 0);
                    shim_set_key_state(kVkMenu, (mods & 4) != 0);
                    Win16Msg msg;
                    Win16Msg_init(&msg);
                    msg.message = (Word)msgs[mi];
                    msg.w_param = (Word)vk;
                    if (!Win16_TranslateAccelerator(0, accel, &msg))
                        continue;
                    ++found;
                    Win16Msg q;
                    Win16Msg_init(&q);
                    CHECK(Win16_PeekMessage(&q, 0, 0x0111, 0x0111, 1),
                          "accel posts command");
                    MainLoop_dispatch_command(&f.loop, q.w_param);
                    ++dispatched;
                    int guard = 0;
                    while (MainLoop_modal_open(&f.loop) && guard++ < 4) {
                        if (!MainLoop_on_modal_key(&f.loop, kVkEscape) ||
                            MainLoop_modal_open(&f.loop))
                            MainLoop_on_modal_key(&f.loop, kVkReturn);
                    }
                    CHECK(!MainLoop_modal_open(&f.loop),
                          "accel cmd %04x modal dismissible",
                          q.w_param);
                    MainLoop_close_panel(&f.loop);
                    MainLoop_close_menu(&f.loop);
                    shim_set_help_mode(false);
                }
        printf("accelerators: %d found, %d dispatched, quits %d\n",
               found, dispatched, f.quits);
        /* 62 entries but 60 unique combos: Ctrl+U (0xf808
         * before 0xfdaa) and Ctrl+Insert (0xfd14 before
         * 0xfda0) are duplicated in the original table and
         * TranslateAccelerator first-match shadows the
         * second -- original bug, preserved.  0xfda0 stays
         * reachable via Ctrl+F4 / Ctrl+KP-. */
        CHECK(found == 60, "60 unique accel combos, got %d", found);
        CHECK(dispatched == 60, "60 dispatched");
        shim_set_key_state(kVkShift, false);
        shim_set_key_state(kVkControl, false);
        shim_set_key_state(kVkMenu, false);
    }
    sl_bytes_free(&exe);
    fx_free(&f);
    for (size_t i = 0; i < recs.size; ++i)
        sl_bytes_free(&recs.data[i].payload);
    SL_VEC_FREE(recs);

    /* BREMSBIZ checksum + save round-trip (unchanged). */
    World w;
    SlString err;
    World_init(&w);
    sl_string_init(&err);
    snprintf(path, sizeof path, "%s/GAMES/BREMSBIZ.LIF", dir);
    if (load_world(path, &w, &err, NULL)) {
        World_run_ticks(&w, 64);
        CHECK(World_checksum(&w) == 0x81bc66b03e2a054dull,
              "BREMSBIZ checksum %016llx",
              (unsigned long long)World_checksum(&w));
        SlBytes saved, saved2;
        World w2;
        sl_bytes_init(&saved);
        sl_bytes_init(&saved2);
        CHECK(World_save_lif(&w, &saved, NULL, &err), "save");
        World_init(&w2);
        CHECK(load_world_from_lif_bytes(&saved, &w2, &err, NULL),
              "reload");
        CHECK(World_save_lif(&w2, &saved2, NULL, &err), "resave");
        CHECK(saved.size == saved2.size &&
                  memcmp(saved.data, saved2.data, saved.size) == 0,
              "save round-trip byte-identical");
        World_free(&w2);
        sl_bytes_free(&saved);
        sl_bytes_free(&saved2);
    } else {
        printf("skip BREMSBIZ: %s\n", sl_string_cstr(&err));
    }
    sl_string_free(&err);
    World_free(&w);
}

int main(int argc, char **argv) {
    test_vk_mapping();
    test_translate_matrix();
    test_scale_and_button_state();
    test_menu_keyboard_exhaustive();
    test_menu_mouse_edges();
    test_modal_help_rename();
    test_focus_transients();
    test_game_keyboard();
    test_mouse_buttons();
    test_panels_keyboard_close();
    if (argc > 1) test_disc(argv[1]);
    printf("session21_sweep3: %d checks, %d failures\n", checks,
           failures);
    return failures ? 1 : 0;
}
