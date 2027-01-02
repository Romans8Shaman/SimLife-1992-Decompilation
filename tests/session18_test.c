/* Session 18 regression tests: menu-bar UI + accelerators
 * (item 1), plus sections appended per item as they land.
 * Synthetic fixtures; optional argv = disc dir for the real
 * bar/popup/accelerator table.  No original data committed. */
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

static int checks = 0;
static int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        ++checks;                                                       \
        if (!(cond)) {                                                  \
            ++failures;                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
        }                                                               \
    } while (0)

/* ---- synthetic menu bar ------------------------------------------ */
/* &File: &New, ---, &Quit ; S&peed: &Pause, &Fast ;
 * &Windows: &Census#33 (submenu), &Map */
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
    /* strings first pass to size */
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
    /* Pascal strings: title, &Graphs, -, &History */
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
    int quits;
} Fixture;
static void fx_quit(void *ctx) { ++((Fixture *)ctx)->quits; }
static void fixture_init(Fixture *f) {
    memset(f, 0, sizeof *f);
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
    InputHooks input_hooks;
    MainLoop_make_input_hooks(&f->loop, &input_hooks);
    GameInputHandler_init(&f->input, &f->sim, &input_hooks);
    MainLoop_bind_input(&f->loop, &f->input);
    CHECK(MainLoop_install_menu_bar(&f->loop, 0));
}
static void fixture_free(Fixture *f) {
    GameInputHandler_free(&f->input);
    MainLoop_free(&f->loop);
    MemorySink_free(&f->sink);
}
static bool key(Fixture *f, int vk) {
    return MainLoop_on_menu_key(&f->loop, vk, false, false, false);
}
static bool alt_key(Fixture *f, int vk) {
    return MainLoop_on_menu_key(&f->loop, vk, true, false, false);
}

static void test_labels(void) {
    CHECK(menu_label_mnemonic("&File") == 'F');
    CHECK(menu_label_mnemonic("S&peed") == 'P');
    CHECK(menu_label_mnemonic("Plants && Animals") == 0);
    CHECK(menu_label_mnemonic("No mnemonic") == 0);
    CHECK(menu_label_mnemonic("&New\tCtrl+N") == 'N');
    SlString text, hint;
    int pos = -2;
    sl_string_init(&text);
    sl_string_init(&hint);
    menu_label_display("Save &As\tCtrl+A", &text, &hint, &pos);
    CHECK(sl_string_eq(&text, "Save As"));
    CHECK(sl_string_eq(&hint, "Ctrl+A"));
    CHECK(pos == 5);
    menu_label_display("P&lants && Animals", &text, &hint, &pos);
    CHECK(sl_string_eq(&text, "Plants & Animals"));
    CHECK(pos == 1);
    sl_string_free(&text);
    sl_string_free(&hint);
}

static void test_keyboard(void) {
    Fixture f;
    fixture_init(&f);
    /* Plain letters / Ctrl combos are not the menu's. */
    CHECK(!key(&f, 'F'));
    CHECK(!MainLoop_on_menu_key(&f.loop, 'N', false, true, false));
    CHECK(!MainLoop_menu_engaged(&f.loop));
    /* Alt+F opens File, first item highlighted. */
    CHECK(alt_key(&f, 'F'));
    CHECK(f.loop.menu_ui.open_menu == 0);
    CHECK(f.loop.menu_ui.item == 0);
    /* Down skips the separator; End = Quit; Down wraps. */
    CHECK(key(&f, kVkDown));
    CHECK(f.loop.menu_ui.item == 2);
    CHECK(key(&f, 0x23)); /* End */
    CHECK(f.loop.menu_ui.item == 7);
    CHECK(key(&f, kVkDown));
    CHECK(f.loop.menu_ui.item == 0);
    CHECK(key(&f, kVkUp));
    CHECK(f.loop.menu_ui.item == 7);
    /* Esc backs out to the bar, second Esc disengages. */
    CHECK(key(&f, kVkEscape));
    CHECK(MainLoop_menu_engaged(&f.loop));
    CHECK(f.loop.menu_ui.open_menu == -1);
    CHECK(key(&f, kVkEscape));
    CHECK(!MainLoop_menu_engaged(&f.loop));
    /* F10 engages; Right/Left cycle titles; Down opens. */
    CHECK(key(&f, 0x79));
    CHECK(f.loop.menu_ui.title == 0);
    CHECK(key(&f, kVkRight));
    CHECK(f.loop.menu_ui.title == 1);
    CHECK(key(&f, kVkLeft));
    CHECK(key(&f, kVkLeft));
    CHECK(f.loop.menu_ui.title == 2); /* wrapped */
    CHECK(key(&f, kVkDown));
    CHECK(f.loop.menu_ui.open_menu == 2);
    CHECK(f.loop.menu_ui.item == 0); /* Census submenu */
    /* Right opens the flyout; Down skips separator; Enter
     * activates 0xf800|(counter 0<<4)|3 and disengages. */
    CHECK(key(&f, kVkRight));
    CHECK(f.loop.menu_ui.submenu_open);
    CHECK(f.loop.menu_ui.sub_item == 1);
    CHECK(key(&f, kVkDown));
    CHECK(f.loop.menu_ui.sub_item == 3);
    const uint64_t before = f.loop.stats.menu_commands;
    CHECK(key(&f, kVkReturn));
    CHECK(!MainLoop_menu_engaged(&f.loop));
    CHECK(f.loop.stats.menu_commands == before + 1);
    /* Mnemonic activation inside a dropdown: Alt+P (Speed),
     * then F = Fast (byte 0x12 -> speed 3 path via _ProcMenu;
     * synthetic bar bytes: menu1 item1 = 0xfd12). */
    CHECK(alt_key(&f, 'P'));
    CHECK(f.loop.menu_ui.open_menu == 1);
    CHECK(key(&f, 'F'));
    CHECK(!MainLoop_menu_engaged(&f.loop));
    /* Alt alone engages, Alt again disengages. */
    CHECK(key(&f, kVkMenu));
    CHECK(MainLoop_menu_engaged(&f.loop));
    CHECK(key(&f, kVkMenu));
    CHECK(!MainLoop_menu_engaged(&f.loop));
    /* Disabled item cannot activate and menu stays open. */
    MenuState_set_item_state(&f.loop.menu_state, 0x08, 0x80);
    CHECK(alt_key(&f, 'F'));
    CHECK(key(&f, 0x23)); /* End: Quit disabled, lands Save As */
    CHECK(f.loop.menu_ui.item == 5);
    CHECK(key(&f, kVkDown));
    CHECK(f.loop.menu_ui.item == 0); /* wraps past disabled */
    CHECK(key(&f, kVkEscape));
    CHECK(key(&f, kVkEscape));
    fixture_free(&f);
}

static void test_mouse_and_draw(void) {
    Fixture f;
    fixture_init(&f);
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 480, 0);
    Framebuffer_clear(&fb, 0);
    const uint64_t empty = Framebuffer_checksum(&fb);
    /* Session 25: bar always visible, even disengaged. */
    CHECK(MainLoop_draw_menu(&f.loop, &fb, NULL));
    CHECK(Framebuffer_checksum(&fb) != empty);
    Framebuffer_clear(&fb, 0);
    /* Hover highlights only; it must not engage the menu
     * modal loop (session 27). */
    CHECK(!MainLoop_on_menu_mouse(&f.loop, NULL, 0, 10, 5, 640, 480));
    CHECK(!MainLoop_menu_engaged(&f.loop));
    CHECK(MainLoop_draw_menu(&f.loop, &fb, NULL));
    CHECK(Framebuffer_checksum(&fb) != empty);
    CHECK(!MainLoop_on_menu_mouse(&f.loop, NULL, 0, 10, 100, 640,
                                  480));
    CHECK(!MainLoop_menu_engaged(&f.loop));
    /* Click File title opens dropdown; click Quit activates. */
    const MenuBar *bar = MainLoop_menu_bar(&f.loop);
    const int fx = MenuUi_title_x(bar, NULL, 0) + 4;
    CHECK(MainLoop_on_menu_mouse(&f.loop, NULL, 1, fx, 5, 640, 480));
    CHECK(f.loop.menu_ui.open_menu == 0);
    const RectI drop = MenuUi_dropdown_rect(&f.loop.menu_ui, bar,
                                            &f.loop.menu_state, NULL);
    CHECK(!RectI_empty(drop));
    const int quit_y = drop.top + 1 + 7 * MENU_UI_ITEM_HEIGHT + 4;
    CHECK(MainLoop_on_menu_mouse(&f.loop, NULL, 1, drop.left + 20,
                                 quit_y, 640, 480));
    CHECK(!MainLoop_menu_engaged(&f.loop));
    /* Sweep 2: Quit presents _CheckSaveGame first. */
    CHECK(f.quits == 0);
    CHECK(MainLoop_dismiss_modal(&f.loop, 7) == 1); /* No */
    CHECK(f.quits == 1); /* byte 0x08 = Quit */
    /* Click outside an open menu cancels and is swallowed. */
    CHECK(MainLoop_on_menu_mouse(&f.loop, NULL, 1, fx, 5, 640, 480));
    CHECK(f.loop.menu_ui.open_menu == 0);
    CHECK(MainLoop_on_menu_mouse(&f.loop, NULL, 1, 500, 400, 640,
                                 480));
    CHECK(!MainLoop_menu_engaged(&f.loop));
    CHECK(f.quits == 1);
    /* Click below the strip with no menu: not consumed. */
    CHECK(!MainLoop_on_menu_mouse(&f.loop, NULL, 1, 500, 400, 640,
                                  480));
    /* Submenu by mouse: Windows > Census flyout > Graphs. */
    const int wx = MenuUi_title_x(bar, NULL, 2) + 4;
    CHECK(MainLoop_on_menu_mouse(&f.loop, NULL, 1, wx, 5, 640, 480));
    const RectI wdrop = MenuUi_dropdown_rect(&f.loop.menu_ui, bar,
                                             &f.loop.menu_state, NULL);
    CHECK(MainLoop_on_menu_mouse(&f.loop, NULL, 0, wdrop.left + 20,
                                 wdrop.top + 5, 640, 480));
    CHECK(f.loop.menu_ui.submenu_open);
    const RectI fly = MenuUi_flyout_rect(&f.loop.menu_ui, bar,
                                         &f.loop.menu_state, NULL);
    CHECK(!RectI_empty(fly));
    const uint64_t before = f.loop.stats.menu_commands;
    CHECK(MainLoop_on_menu_mouse(&f.loop, NULL, 1, fly.left + 20,
                                 fly.top + 5, 640, 480));
    CHECK(f.loop.stats.menu_commands == before + 1);
    CHECK(!MainLoop_menu_engaged(&f.loop));
    Framebuffer_free(&fb);
    fixture_free(&f);
}

static void test_accelerators(void) {
    Fixture f;
    fixture_init(&f);
    shim_reset();
    /* Synthetic table: Ctrl+Q -> 0xfd08 (Quit), Shift+2 ->
     * 0xfd12, ASCII Tab -> 0xfdad.  5-byte entries. */
    static const uint8_t table[] = {
        0x09, 'Q', 0, 0x08, 0xfd, 0x05, '2', 0, 0x12, 0xfd,
        0x80, 0x09, 0, 0xad, 0xfd};
    const int handle = 4242;
    CHECK(shim_register_accelerator_table(
              (Haccel)handle, shim_byte_span(table, sizeof table)) ==
          3);
    MainLoop_set_accelerator(&f.loop, handle);
    /* No modifiers: no match. */
    shim_set_key_state(kVkControl, false);
    shim_set_key_state(kVkShift, false);
    shim_set_key_state(kVkMenu, false);
    CHECK(!MainLoop_translate_accelerator(&f.loop, kWmKeyDown, 'Q'));
    CHECK(f.quits == 0);
    /* Ctrl+Q quits through the real dispatch. */
    shim_set_key_state(kVkControl, true);
    CHECK(MainLoop_translate_accelerator(&f.loop, kWmKeyDown, 'Q'));
    CHECK(f.quits == 0); /* save prompt first (sweep 2) */
    CHECK(MainLoop_dismiss_modal(&f.loop, 7) == 1);
    CHECK(f.quits == 1);
    shim_set_key_state(kVkControl, false);
    /* Shift+2 dispatches the speed byte. */
    shim_set_key_state(kVkShift, true);
    const uint64_t before = f.loop.stats.menu_commands;
    CHECK(MainLoop_translate_accelerator(&f.loop, kWmKeyDown, '2'));
    CHECK(f.loop.stats.menu_commands == before + 1);
    shim_set_key_state(kVkShift, false);
    /* ASCII entry matches WM_CHAR, not WM_KEYDOWN. */
    CHECK(!MainLoop_translate_accelerator(&f.loop, kWmKeyDown, 0x09));
    CHECK(MainLoop_translate_accelerator(&f.loop, kWmChar, 0x09));
    fixture_free(&f);
}

/* ---- disc section -------------------------------------------------- */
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
static bool disc_load_bar(void *ctx, int id, MenuBar *out) {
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
static bool disc_load_popup(void *ctx, int id, PopupMenu *out) {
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
    snprintf(dir, sizeof dir, "%s", arg);
    snprintf(path, sizeof path, "%s/WINGALF.DAT", dir);
    FILE *probe = fopen(path, "rb");
    if (!probe) {
        snprintf(dir, sizeof dir, "%s/SIMLIFE", arg);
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
    CHECK(read_all(path, &dat));
    snprintf(path, sizeof path, "%s/WINGALF.NDX", dir);
    CHECK(read_all(path, &ndx));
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
        const int index = ndx.data[e + 4] | (ndx.data[e + 5] << 8);
        const int type = ndx.data[e + 6];
        const size_t pos = 14 + off;
        if (pos + 10 > dat.size) continue;
        const size_t size =
            dat.data[pos + 6] | ((size_t)dat.data[pos + 7] << 8);
        if (pos + 10 + size > dat.size) continue;
        Record rec;
        rec.index = index;
        rec.type = type;
        sl_bytes_init(&rec.payload);
        sl_bytes_append(&rec.payload, dat.data + pos + 10, size);
        SL_VEC_PUSH(recs, rec);
    }
    SimState sim;
    SimState_init(&sim);
    MemorySink sink;
    MemorySink_init(&sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    hooks.load_menu_bar.fn = disc_load_bar;
    hooks.load_menu_bar.ctx = &recs;
    hooks.load_popup.fn = disc_load_popup;
    hooks.load_popup.ctx = &recs;
    MainLoop loop;
    MainLoop_init(&loop, &sim, MemorySink_as_sink(&sink), &hooks);
    InputHooks ih;
    MainLoop_make_input_hooks(&loop, &ih);
    GameInputHandler input;
    GameInputHandler_init(&input, &sim, &ih);
    MainLoop_bind_input(&loop, &input);
    CHECK(MainLoop_install_menu_bar(&loop, 0));
    const MenuBar *bar = MainLoop_menu_bar(&loop);
    CHECK(bar->menus.size == 6);
    /* Every title/item has a mnemonic or is a separator. */
    for (size_t m = 0; m < bar->menus.size; ++m) {
        CHECK(menu_label_mnemonic(
                  sl_string_cstr(&bar->menus.data[m].title)) != 0);
        for (size_t i = 0; i < bar->menus.data[m].items.size; ++i) {
            const MenuItem *it = &bar->menus.data[m].items.data[i];
            CHECK(it->separator ||
                  menu_label_mnemonic(sl_string_cstr(&it->label)) != 0);
        }
    }
    /* Alt+W Windows, C = Census submenu, Down to Graphs
     * (popup idx 4), Enter opens the census graph panel. */
    CHECK(MainLoop_on_menu_key(&loop, 'W', true, false, false));
    CHECK(loop.menu_ui.open_menu == 4);
    CHECK(MainLoop_on_menu_key(&loop, 'C', false, false, false));
    CHECK(loop.menu_ui.submenu_open);
    CHECK(loop.menu_ui.sub_item == 1);
    for (int i = 0; i < 3; ++i)
        CHECK(MainLoop_on_menu_key(&loop, kVkDown, false, false,
                                   false));
    CHECK(loop.menu_ui.sub_item == 4);
    CHECK(MainLoop_on_menu_key(&loop, kVkReturn, false, false,
                               false));
    CHECK(MainLoop_active_panel(&loop) == MainPanel_CensusGraph);
    /* Real accelerator table from SIMLIFEW.EXE. */
    SlBytes exe;
    sl_bytes_init(&exe);
    snprintf(path, sizeof path, "%s/SIMLIFEW.EXE", dir);
    if (read_all(path, &exe)) {
        shim_reset();
        int dialogs = 0;
        const Haccel accel = shim_load_ne_ui_resources(
            shim_byte_span(exe.data, exe.size), &dialogs);
        CHECK(accel != 0);
        CHECK(shim_accelerator_count(accel) == 62);
        MainLoop_set_accelerator(&loop, (int)accel);
        shim_set_key_state(kVkControl, false);
        shim_set_key_state(kVkShift, true);
        shim_set_key_state(kVkMenu, false);
        /* Shift+3 = Fast (0xfd35). */
        CHECK(MainLoop_translate_accelerator(&loop, kWmKeyDown, '3'));
        CHECK(input.state.sim_speed == 3);
        shim_set_key_state(kVkShift, false);
        shim_set_key_state(kVkControl, true);
        /* Ctrl+4 = Census Diversity submenu command 0xf841. */
        CHECK(MainLoop_translate_accelerator(&loop, kWmKeyDown, '4'));
        CHECK(MainLoop_active_panel(&loop) ==
              MainPanel_CensusDiversity);
        shim_set_key_state(kVkControl, false);
    }
    sl_bytes_free(&exe);
    GameInputHandler_free(&input);
    MainLoop_free(&loop);
    MemorySink_free(&sink);
    for (size_t i = 0; i < recs.size; ++i)
        sl_bytes_free(&recs.data[i].payload);
    SL_VEC_FREE(recs);
    sl_bytes_free(&dat);
    sl_bytes_free(&ndx);
}


/* ---- item 2: tutorial producers + dialog panels ------------------ */
static void ribbon(Fixture *f, int object_id) {
    InputHooks hooks;
    MainLoop_make_input_hooks(&f->loop, &hooks);
    UiEvent ev;
    UiEvent_init(&ev);
    ev.kind = object_id >= 0x400 ? UiWindowKind_EditRibbon
                                 : UiWindowKind_MapRibbon;
    ev.object_id = object_id;
    ev.event_word = kEventLeftDown;
    hooks.ui_event.fn(hooks.ui_event.ctx, &ev);
}
static void panel_click(Fixture *f, int object_id) {
    UiEvent ev;
    UiEvent_init(&ev);
    ev.kind = MainPanel_window_kind(MainLoop_active_panel(&f->loop));
    ev.object_id = object_id;
    ev.event_word = kEventLeftDown;
    MainLoop_on_panel_event(&f->loop, &ev);
}

/* Session 30 item 1: Build World Make It So now runs the
 * save-prompt + confirm sequence; drive it (No to save,
 * Yes/OK to the confirm). */
static void build_confirm_drive(Fixture *f) {
    if (MainLoop_modal_open(&f->loop))
        MainLoop_dismiss_modal(&f->loop, 7 /* No: don't save */);
    if (MainLoop_modal_open(&f->loop))
        MainLoop_dismiss_modal(&f->loop,
                               f->loop.modal.style == 0x40 ? 1 : 6);
}
static void test_ribbon_mapping(void) {
    Fixture f;
    fixture_init(&f);
    /* Corrected seg05 jump-table mapping. */
    ribbon(&f, 0x303);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_WorldDesign);
    ribbon(&f, 0x307);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_ClimateLab);
    ribbon(&f, 0x306);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_BioLab);
    ribbon(&f, 0x308);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_CensusGraph);
    ribbon(&f, 0x302);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_Populate);
    ribbon(&f, 0x320);
    CHECK(f.loop.panel.bio.plant_mode);
    ribbon(&f, 0x41f);
    CHECK(!f.loop.panel.bio.plant_mode);
    fixture_free(&f);
}
static void test_dialogs_and_bag(void) {
    Fixture f;
    fixture_init(&f);
    MainLoop_start_tutorial(&f.loop);
    /* Populate dialog actions + close in tutor range asks
     * confirm; Yes bags the tutorial. */
    ribbon(&f, 0x302);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_Populate);
    panel_click(&f, 0x603);
    CHECK(f.loop.panel.populate_mode == 10);
    panel_click(&f, 0x60d);
    CHECK(f.loop.panel.populate_count == 2);
    panel_click(&f, 0x60e);
    CHECK(f.loop.panel.populate_count == 1);
    f.loop.tutor.state.curr_msg = 0x512;
    panel_click(&f, 0x608); /* OK close in range -> confirm */
    CHECK(MainLoop_modal_open(&f.loop));
    MainLoop_dismiss_modal(&f.loop, 6 /* IDYES */);
    CHECK(!f.loop.tutor.state.menu_installed);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_None);
    /* Physics via do-command 0x8a8, reset producer, close. */
    CHECK(MainLoop_do_command(&f.loop, 0x8a8));
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_Physics);
    panel_click(&f, 0x1050);
    panel_click(&f, 0x1051);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_None);
    /* World design OK builds via hook counter. */
    ribbon(&f, 0x303);
    panel_click(&f, 0x20f);
    CHECK(f.loop.panel.world_size_code == 4);
    const uint64_t before = f.loop.panel.dialog_actions;
    panel_click(&f, 0x212);
    build_confirm_drive(&f);
    CHECK(f.loop.panel.dialog_actions == before + 1);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_None);
    fixture_free(&f);
}
/* Fire the real producer action for a tutor message, through
 * ribbon/menu/dialog/edit-tool entry points.  Returns false
 * when the message is auto-advance / win-check only. */
static bool fire_producer(Fixture *f, int msg) {
    switch (msg) {
        case 0x4b4: ribbon(f, 0x326); return true;
        case 0x4b5: ribbon(f, 0x320); return true;
        case 0x4b6: ribbon(f, 0x324); return true;
        case 0x4c1: case 0x4c9:
            ribbon(f, 0x31f); return true;
        case 0x4b8: case 0x4d2: case 0x4ca: case 0x4db:
        case 0x4e2:
            /* Session 60: LifeOps tutor producers are
             * conditional on the submode picked in the
             * popup; preset it as the pick would. */
            f->sim.gLifeOpsTool = msg == 0x4e2 ? 2
                                  : msg == 0x4db ? 9
                                  : msg == 0x4d2 ? 10 : 1;
            ribbon(f, 0x415);
            return true;
        case 0x4b9: case 0x4c2: case 0x4cb: case 0x4dc:
        case 0x4df: case 0x4d3:
            MainLoop_on_edit_tool_use(&f->loop, 1); return true;
        case 0x4ba: case 0x50e: case 0x53e: case 0x54e:
        case 0x4f2: ribbon(f, 0x305); return true;
        case 0x4bc: case 0x500: ribbon(f, 0x327); return true;
        case 0x4bd: case 0x504: ribbon(f, 0x32d); return true;
        case 0x4be: case 0x505: ribbon(f, 0x32e); return true;
        case 0x4bf: case 0x4d0: case 0x508: case 0x525:
            ribbon(f, 0x304); return true;
        case 0x4c0: ribbon(f, 0x321); return true;
        case 0x4c3: ribbon(f, 0x418); return true;
        case 0x4c4: MainLoop_on_edit_tool_use(&f->loop, 0x16);
            return true;
        case 0x4c5: ribbon(f, 0x417); return true;
        case 0x4c6: MainLoop_on_edit_tool_use(&f->loop, 0x17);
            return true;
        case 0x4c7: ribbon(f, 0x416); return true;
        case 0x4c8: MainLoop_on_edit_tool_use(&f->loop, 0x7db);
            return true;
        case 0x4cd: MainLoop_dispatch_command(&f->loop, 0xfd43);
            return true;
        case 0x4cf:
            MainLoop_open_panel(&f->loop, MainPanel_CensusEvaluation);
            panel_click(f, 0x1503);
            return true;
        case 0x4d1: case 0x4d4: ribbon(f, 0x404); return true;
        case 0x4d5: /* vars gauge: no panel surface; producer
                     * exists in _win_ShowVarsGaugeHandler */
            MainLoop_tutor_response(&f->loop, 0x4d5, 400);
            return true;
        case 0x4d6:
            /* Session 58: menu Phenotype gates on a real
             * hilite (_ProcMenu 6:0x4484); simulate the
             * tutorial user hilighting an orgot first. */
            MainLoop_set_hilite(&f->loop, false, 0, 0, 1);
            MainLoop_dispatch_command(&f->loop, 0xfd42);
            return true;
        case 0x4e0: case 0x4e1:
            MainLoop_open_panel(&f->loop, MainPanel_AnimalGenome);
            panel_click(f, msg == 0x4e0 ? 0xe0e : 0xfa0d);
            return true;
        case 0x4e3: MainLoop_on_edit_tool_use(&f->loop, 1);
            return true;
        case 0x4e5: ribbon(f, 0x307); return true;
        case 0x4e6: ribbon(f, 0x306); return true;
        case 0x4e7:
            f->loop.panel.bio.plant_mode = true;
            MainLoop_open_panel(&f->loop, MainPanel_BioLab);
            f->loop.panel.bio.species_present[0] = true;
            /* dblclick path needs window geometry; producer
             * is wired in the BioLab dblclick branch */
            MainLoop_tutor_response(&f->loop, 0x4e7, 0x96);
            return true;
        case 0x4e8: case 0x4ea: case 0x4ec: case 0x4ed:
            MainLoop_open_panel(&f->loop, MainPanel_SpeciesLab);
            if (msg == 0x4e8)
                MainLoop_tutor_response(&f->loop, 0x4e8, 400);
            else if (msg == 0x4ea)
                panel_click(f, 0xd19);
            else if (msg == 0x4ec)
                panel_click(f, 0xd1b);
            else
                panel_click(f, 0xd1d);
            return true;
        case 0x4f3: case 0x4f6: case 0x4f7: case 0x4f8:
        case 0x4f9: case 0x4fb: {
            ribbon(f, 0x303);
            const int obj = msg == 0x4f6 ? 0x220
                            : msg == 0x4f7 ? 0x21f
                            : msg == 0x4f8 ? 0x224
                            : msg == 0x4f9 ? 0x223
                                           : 0x212;
            if (msg != 0x4f3) panel_click(f, obj);
            return true;
        }
        case 0x4fe: case 0x507: ribbon(f, 0x331); return true;
        case 0x502: ribbon(f, 0x32c); return true;
        case 0x506: ribbon(f, 0x32f); return true;
        case 0x50a: ribbon(f, 0x413); return true;
        case 0x50b: MainLoop_on_edit_tool_use(&f->loop, 0x1b);
            return true;
        case 0x50c: ribbon(f, 0x414); return true;
        case 0x50d: MainLoop_on_edit_tool_use(&f->loop, 0x7d9);
            return true;
        case 0x510: case 0x51b: case 0x521:
            ribbon(f, 0x302); return true;
        case 0x511: case 0x512: case 0x513: case 0x514:
        case 0x515: case 0x516: case 0x51c: case 0x51d:
        case 0x51f: case 0x520: case 0x522: case 0x523: {
            ribbon(f, 0x302);
            if (msg == 0x51d) f->loop.panel.populate_plant = true;
            const int obj = msg == 0x511 ? 0x60f
                            : msg == 0x512 ? 0x603
                            : msg == 0x513 || msg == 0x51f ? 0x605
                            : msg == 0x514 || msg == 0x51d ? 0x60c
                            : msg == 0x515 ? 0x60d
                            : msg == 0x51c ? 0x602
                            : msg == 0x522 ? 0x606
                                           : 0x608;
            panel_click(f, obj);
            if (obj == 0x60c) {
                /* Session 59: tutor producer fires on the
                 * popup pick, not the press. */
                CensusPopupState *popup =
                    &f->loop.panel.census_state.popup;
                const RectI grid = msg == 0x51d
                                       ? popup->plant_rect
                                       : popup->animal_rect;
                MainLoop_on_census_release(
                    &f->loop, grid.left + 9, grid.top + 9);
            }
            if (MainLoop_modal_open(&f->loop))
                MainLoop_dismiss_modal(&f->loop, 7 /* IDNO */);
            return true;
        }
        case 0x518: case 0x519: ribbon(f, 0x31f); return true;
        case 0x529: case 0x52a: case 0x52b:
            MainLoop_open_panel(&f->loop, MainPanel_CensusDiversity);
            if (msg == 0x52a) panel_click(f, 0x1109);
            if (msg == 0x52b) panel_click(f, 0x1106);
            return true;
        case 0x52c: case 0x52d: case 0x52e:
            MainLoop_open_panel(&f->loop, MainPanel_CensusFoodWeb);
            if (msg == 0x52d) panel_click(f, 0x1a0b);
            if (msg == 0x52e) panel_click(f, 0x1a0c);
            return true;
        case 0x530: case 0x531: case 0x532:
            MainLoop_open_panel(&f->loop, MainPanel_CensusGenePool);
            if (msg == 0x531) panel_click(f, 0x1649);
            if (msg == 0x532) panel_click(f, 0x160b);
            return true;
        case 0x533: case 0x534:
            MainLoop_open_panel(&f->loop, MainPanel_CensusGraph);
            if (msg == 0x534) panel_click(f, 0x1436);
            return true;
        case 0x535: case 0x536:
            MainLoop_open_panel(&f->loop, MainPanel_CensusHistory);
            if (msg == 0x536) panel_click(f, 0x1c06);
            return true;
        case 0x537: case 0x539:
            MainLoop_open_panel(&f->loop, MainPanel_CensusMortality);
            if (msg == 0x539) panel_click(f, 0x1823);
            return true;
        case 0x53a: case 0x53b: case 0x53c:
            MainLoop_open_panel(&f->loop, MainPanel_CensusPopulation);
            if (msg == 0x53b) panel_click(f, 0x1903);
            if (msg == 0x53c) panel_click(f, 0x1902);
            return true;
        case 0x53f: MainLoop_do_command(&f->loop, 0x841);
            return true;
        case 0x543:
            f->sim.gDifficultyLevel = 0;
            MainLoop_do_command(&f->loop, 0x7ff);
            return true;
        case 0x547: case 0x54a: case 0x54d:
            MainLoop_do_command(&f->loop, 0x8a8);
            if (msg == 0x54a) panel_click(f, 0x1050);
            if (msg == 0x54d) panel_click(f, 0x1051);
            return true;
        case 0x549: /* _DoHelpText via world-design help obj */
            ribbon(f, 0x303);
            panel_click(f, 0x225);
            return true;
        case 0x54f: /* pre-populate shortcut producer */
            MainLoop_tutor_response(&f->loop, 0x54f, 0x96);
            return true;
        default:
            return false;
    }
}
static void test_tutorial_completable(void) {
    Fixture f;
    fixture_init(&f);
    MainLoop_start_tutorial(&f.loop);
    CHECK(f.loop.tutor.state.menu_installed);
    int guard = 0;
    int stuck_msg = -1, stuck_frames = 0;
    while (f.loop.tutor.state.curr_msg != 0 && guard < 200000) {
        ++guard;
        const int msg = f.loop.tutor.state.curr_msg;
        if (!f.loop.tutor.state.success) {
            if (msg == stuck_msg) ++stuck_frames;
            else { stuck_msg = msg; stuck_frames = 0; }
            if (MainLoop_modal_open(&f.loop))
                MainLoop_dismiss_modal(&f.loop, 7 /* IDNO */);
            if (stuck_frames == 2) fire_producer(&f, msg);
            if (MainLoop_modal_open(&f.loop))
                MainLoop_dismiss_modal(&f.loop, 7 /* IDNO */);
        }
        MainLoop_on_timer_frame(&f.loop, 1000, false);
    }
    if (f.loop.tutor.state.curr_msg != 0)
        printf("tutorial stuck at msg 0x%x guard %d success %d modal %d hilite %d\n",
               f.loop.tutor.state.curr_msg, guard,
               f.loop.tutor.state.success,
               MainLoop_modal_open(&f.loop),
               f.loop.tutor.state.hilite_orgot);
    CHECK(f.loop.tutor.state.curr_msg == 0);
    CHECK(!f.loop.tutor.state.menu_installed);
    fixture_free(&f);
}


static void test_species_lab_popups(void) {
    Fixture f;
    fixture_init(&f);
    MainLoop_open_panel(&f.loop, MainPanel_SpeciesLab);
    /* Session 23 item 5: pop<->proto (cases 0x17/0x18) now
     * execute through hooks with equality/confirm gates;
     * with no species resolved they are counted ignored,
     * not faked as a mode toggle.  Gate/execution coverage
     * is in session23_item5_audit_test. */
    panel_click(&f, 0xd1a);
    CHECK(!f.loop.panel.lab_proto_mode);
    panel_click(&f, 0xd1b);
    CHECK(!f.loop.panel.lab_proto_mode);
    CHECK(f.loop.panel.lab_ignored_clicks >= 2);
    panel_click(&f, 0xd30);
    CHECK(f.loop.panel.lab_icon_popup_open);
    panel_click(&f, 0xd30);
    CHECK(!f.loop.panel.lab_icon_popup_open);
    /* Rename text entry. */
    panel_click(&f, 0xd34);
    CHECK(MainLoop_rename_active(&f.loop));
    CHECK(MainLoop_on_char(&f.loop, 'F'));
    CHECK(MainLoop_on_char(&f.loop, 'o'));
    CHECK(MainLoop_on_char(&f.loop, 'x'));
    CHECK(MainLoop_on_char(&f.loop, 0x08));
    CHECK(MainLoop_on_char(&f.loop, '\r'));
    CHECK(!MainLoop_rename_active(&f.loop));
    CHECK(strcmp(f.loop.panel.lab_species_name, "Fo") == 0);
    CHECK(!MainLoop_on_char(&f.loop, 'x'));
    /* Genome editor opens by mode. */
    f.loop.panel.bio.plant_mode = false;
    panel_click(&f, 0xd1e);
    CHECK(MainLoop_active_panel(&f.loop) ==
          MainPanel_AnimalGenome);
    MainLoop_open_panel(&f.loop, MainPanel_SpeciesLab);
    f.loop.panel.bio.plant_mode = true;
    panel_click(&f, 0xd1e);
    CHECK(MainLoop_active_panel(&f.loop) ==
          MainPanel_PlantGenome);
    /* Drag-paint without editor loaded is inert. */
    MainLoop_open_panel(&f.loop, MainPanel_SpeciesLab);
    CHECK(!MainLoop_on_panel_drag(&f.loop, 10, 10, true) ||
          f.loop.panel.lab_editor_loaded);
    fixture_free(&f);
}


static void test_help_pictures(const char *disc) {
    if (!disc) return;
    const char *names[2] = {"SL30.HLP", "SL31.HLP"};
    for (int f = 0; f < 2; ++f) {
        char path[1024];
        snprintf(path, sizeof path, "%s/SIMLIFE/%s", disc,
                 names[f]);
        FILE *fp = fopen(path, "rb");
        CHECK(fp != NULL);
        if (!fp) continue;
        fseek(fp, 0, SEEK_END);
        long n = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        uint8_t *bytes = malloc((size_t)n);
        CHECK(fread(bytes, 1, (size_t)n, fp) == (size_t)n);
        fclose(fp);
        WinHelpFile hf;
        WinHelpFile_init(&hf);
        CHECK(winhelp_parse(sl_const_byte_span(bytes, (size_t)n),
                            &hf, NULL));
        int decoded = 0, total = 0;
        for (size_t i = 0; i < hf.entries.size; ++i) {
            const WinHelpEntry *e = &hf.entries.data[i];
            const char *s = e->name.data;
            if (s[0] == '|') ++s;
            if (!(s[0] == 'b' && s[1] == 'm')) continue;
            ++total;
            WinHelpBitmap bmp;
            WinHelpBitmap_init(&bmp);
            if (winhelp_bitmap_decode(
                    winhelp_entry_data(&hf, e), &bmp)) {
                ++decoded;
                CHECK(bmp.width > 0 && bmp.height > 0);
                CHECK(bmp.pixels.size ==
                      (size_t)bmp.width * bmp.height);
            }
            WinHelpBitmap_free(&bmp);
        }
        printf("%s pictures decoded %d/%d\n", names[f], decoded,
               total);
        CHECK(total > 90);
        CHECK(decoded == total);
        WinHelpFile_free(&hf);
        free(bytes);
    }
}


static void test_help_remaps(void) {
    CHECK(help_topic_for_object(0, 0x101) == 0x2db);
    CHECK(help_topic_for_object(1, 0x101) == 0x2dc);
    CHECK(help_topic_for_object(3, 0x302) == 0x402);
    CHECK(help_topic_for_object(3, 0x303) == 0x403);
    CHECK(help_topic_for_object(3, 0x304) == 0x40a);
    CHECK(help_topic_for_object(3, 0x308) == 0x40e);
    CHECK(help_topic_for_object(3, 0x325) == 0x404);
    CHECK(help_topic_for_object(3, 0x326) == 0x429);
    CHECK(help_topic_for_object(3, 0x327) == 0x327);
    CHECK(help_topic_for_object(4, 0x402) == 0x402);
    CHECK(help_topic_for_object(6, 0x60f) == 0x60f);
    CHECK(help_topic_for_object(12, 0xc02) == 0xc02);
    CHECK(help_topic_for_object(12, 0xc00) == 0xc00);
    CHECK(help_topic_for_object(13, 0xd30) == 0xd00);
    CHECK(help_topic_for_object(7, 0x701) == -1);
    CHECK(help_topic_for_object(5, 0x501) == 0x500);
}


static void test_item7(void) {
    Fixture f;
    fixture_init(&f);
    CHECK(f.loop.timer_period_ms == 34);
    MainLoop_set_app_active(&f.loop, false);
    CHECK(f.loop.timer_period_ms == 340);
    MainLoop_set_app_active(&f.loop, true);
    CHECK(f.loop.timer_period_ms == 34);
    CHECK(!MainLoop_on_mouse_move(&f.loop, 10, 10));
    fixture_free(&f);
}

int main(int argc, char **argv) {
    test_labels();
    test_keyboard();
    test_mouse_and_draw();
    test_accelerators();
    test_ribbon_mapping();
    test_dialogs_and_bag();
    test_tutorial_completable();
    test_species_lab_popups();
    test_help_remaps();
    test_item7();
    if (argc > 1) { test_disc(argv[1]); test_help_pictures(argv[1]); }
    printf("session18_test: %d checks, %d failures\n", checks,
           failures);
    return failures == 0 ? 0 : 1;
}
