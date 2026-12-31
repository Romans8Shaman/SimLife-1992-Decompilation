/* Session 36: menu-open dropdown + edit-window graphical
 * rotation.  User-visible properties: the --menu/--edit-window
 * headless hooks drive the same MenuUi state and command
 * dispatch as interactive use; every dropdown/flyout fits the
 * 640x498 surface; the highlighted row is navy (palette 4,
 * not maroon 1); checked/disabled rows are visibly distinct;
 * a click on a drawn row activates that row's command
 * (draw == hit geometry); edit-window wet cells are blue
 * (palette 4), not maroon.  Synthetic menu fixture (session
 * 18 pattern); no original data. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c_util.h"
#include "input_handlers.h"
#include "main_loop.h"
#include "menu_ui.h"
#include "render.h"
#include "sound.h"
#include "ui_panels.h"

static int checks, failures;
#define CHECK(cond, msg)                                        \
    do {                                                        \
        ++checks;                                               \
        if (!(cond)) {                                          \
            ++failures;                                         \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); \
        }                                                       \
    } while (0)

/* &File: &About, ---, &New\tCtrl+N, &Load, &Save, Save &As,
 * ---, &Quit ; S&peed: &Pause, &Fast ;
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
    static const char *const titles[] = {"&File", "S&peed",
                                         "&Windows"};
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
    parse_menu_bar(sl_const_byte_span(payload.data, payload.size),
                   out);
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
} Fixture;
static void fixture_init(Fixture *f) {
    memset(f, 0, sizeof *f);
    SimState_init(&f->sim);
    MemorySink_init(&f->sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    hooks.load_menu_bar.fn = fx_load_menu_bar;
    hooks.load_popup.fn = fx_load_popup;
    MainLoop_init(&f->loop, &f->sim, MemorySink_as_sink(&f->sink),
                  &hooks);
    InputHooks input_hooks;
    MainLoop_make_input_hooks(&f->loop, &input_hooks);
    GameInputHandler_init(&f->input, &f->sim, &input_hooks);
    MainLoop_bind_input(&f->loop, &f->input);
    CHECK(MainLoop_install_menu_bar(&f->loop, 0), "bar installs");
}
static void fixture_free(Fixture *f) {
    GameInputHandler_free(&f->input);
    MainLoop_free(&f->loop);
    MemorySink_free(&f->sink);
}
static uint8_t pixel(const Framebuffer *fb, int x, int y) {
    return Framebuffer_pixels(fb)->data[(size_t)y * fb->width + x];
}
static bool rect_on_surface(RectI r) {
    return r.left >= 0 && r.top >= 0 && r.right < 640 &&
           r.bottom < 498 && !RectI_empty(r);
}

int main(void) {
    Fixture f;
    fixture_init(&f);
    const MenuBar *bar = MainLoop_menu_bar(&f.loop);
    CHECK(bar && bar->menus.size == 3, "three menus");

    /* Hook rejects bad indices without engaging. */
    CHECK(!MainLoop_open_menu_dropdown(&f.loop, 3, -1),
          "menu 3 rejected");
    CHECK(!MainLoop_open_menu_dropdown(&f.loop, -1, -1),
          "menu -1 rejected");
    CHECK(!MainLoop_menu_engaged(&f.loop), "not engaged");

    /* Every dropdown: opens, first enabled item highlighted,
     * geometry on surface, highlight drawn navy. */
    for (int m = 0; m < 3; ++m) {
        CHECK(MainLoop_open_menu_dropdown(&f.loop, m, -1),
              "dropdown opens");
        CHECK(f.loop.menu_ui.open_menu == m, "open menu index");
        CHECK(f.loop.menu_ui.item >= 0, "item highlighted");
        Framebuffer fb;
        Framebuffer_init(&fb, 640, 498, 8);
        CHECK(MainLoop_draw_menu(&f.loop, &fb, NULL), "draws");
        const RectI r = MenuUi_dropdown_rect(
            &f.loop.menu_ui, bar, &f.loop.menu_state, NULL);
        CHECK(rect_on_surface(r), "dropdown on surface");
        const int hy = r.top + 1 +
                       f.loop.menu_ui.item * MENU_UI_ITEM_HEIGHT;
        CHECK(pixel(&fb, r.left + 2, hy + 2) == 4,
              "highlight row is navy (4), not maroon (1)");
        const int tx = MenuUi_title_x(bar, NULL, m);
        CHECK(pixel(&fb, tx + 1, 1) == 4,
              "highlight title is navy");
        Framebuffer_free(&fb);
        MainLoop_close_menu(&f.loop);
    }

    /* Item hook: highlight a chosen row; submenu opens flyout. */
    CHECK(MainLoop_open_menu_dropdown(&f.loop, 2, 0),
          "windows opens");
    CHECK(f.loop.menu_ui.item == 0, "census highlighted");
    CHECK(f.loop.menu_ui.submenu_open, "flyout open");
    {
        Framebuffer fb;
        Framebuffer_init(&fb, 640, 498, 8);
        MainLoop_draw_menu(&f.loop, &fb, NULL);
        const RectI fr = MenuUi_flyout_rect(
            &f.loop.menu_ui, bar, &f.loop.menu_state, NULL);
        CHECK(rect_on_surface(fr), "flyout on surface");
        /* Click the drawn History row (popup index 3):
         * command 0xf800 | counter<<4 | 3 must dispatch. */
        const uint64_t before = f.loop.stats.menu_commands;
        const int cx = fr.left + 20;
        const int cy = fr.top + 1 + 2 * MENU_UI_ITEM_HEIGHT + 8;
        CHECK(MainLoop_on_menu_mouse(&f.loop, NULL, 1, cx, cy,
                                     640, 498),
              "flyout click consumed");
        CHECK(f.loop.stats.menu_commands == before + 1,
              "flyout click dispatched a command");
        CHECK(!MainLoop_menu_engaged(&f.loop),
              "activation disengages");
        Framebuffer_free(&fb);
    }

    /* The flyout activation opened a census panel; start
     * clean for the row-click section. */
    fixture_free(&f);
    fixture_init(&f);
    bar = MainLoop_menu_bar(&f.loop);

    /* Draw == hit: clicking each drawn File row activates
     * that row (separators stay open, dispatch nothing). */
    for (int i = 0; i < 8; ++i) {
        /* Rows like About open a modal; reset each time. */
        fixture_free(&f);
        fixture_init(&f);
        bar = MainLoop_menu_bar(&f.loop);
        CHECK(MainLoop_open_menu_dropdown(&f.loop, 0, -1),
              "file reopens");
        Framebuffer fb;
        Framebuffer_init(&fb, 640, 498, 8);
        MainLoop_draw_menu(&f.loop, &fb, NULL);
        const RectI r = MenuUi_dropdown_rect(
            &f.loop.menu_ui, bar, &f.loop.menu_state, NULL);
        const uint64_t before = f.loop.stats.menu_commands;
        const int cx = r.left + 30;
        const int cy = r.top + 1 + i * MENU_UI_ITEM_HEIGHT + 8;
        MainLoop_on_menu_mouse(&f.loop, NULL, 1, cx, cy, 640, 498);
        const bool separator = (i == 1 || i == 6);
        if (separator) {
            CHECK(f.loop.stats.menu_commands == before,
                  "separator click dispatches nothing");
            CHECK(MainLoop_menu_engaged(&f.loop),
                  "separator click stays open");
        } else {
            CHECK(f.loop.stats.menu_commands == before + 1,
                  "row click dispatches its command");
        }
        Framebuffer_free(&fb);
        MainLoop_close_menu(&f.loop);
    }

    fixture_free(&f);
    fixture_init(&f);
    bar = MainLoop_menu_bar(&f.loop);

    /* Checked + disabled rows are visibly distinct: mark
     * Speed>Fast checked and Speed>Pause disabled, draw, and
     * look for the check mark / grey text in those rows. */
    {
        const int pause_cmd =
            bar->menus.data[1].items.data[0].command_id;
        const int fast_cmd =
            bar->menus.data[1].items.data[1].command_id;
        MenuState_set_option_state(&f.loop.menu_state,
                                   fast_cmd & 0xff, true);
        MenuState_set_item_state(&f.loop.menu_state,
                                 pause_cmd & 0xff, 0x80);
        CHECK(MainLoop_open_menu_dropdown(&f.loop, 1, -1),
              "speed opens");
        CHECK(f.loop.menu_ui.item == 1,
              "highlight skips disabled Pause");
        Framebuffer fb;
        Framebuffer_init(&fb, 640, 498, 8);
        MainLoop_draw_menu(&f.loop, &fb, NULL);
        const RectI r = MenuUi_dropdown_rect(
            &f.loop.menu_ui, bar, &f.loop.menu_state, NULL);
        bool grey_text = false, check_mark = false;
        for (int y = r.top + 1; y < r.top + 1 + MENU_UI_ITEM_HEIGHT;
             ++y)
            for (int x = r.left + 18; x < r.right; ++x)
                if (pixel(&fb, x, y) == 8) grey_text = true;
        const int fy = r.top + 1 + MENU_UI_ITEM_HEIGHT;
        for (int y = fy; y < fy + MENU_UI_ITEM_HEIGHT; ++y)
            for (int x = r.left + 2; x < r.left + 16; ++x)
                if (pixel(&fb, x, y) == 15) check_mark = true;
        CHECK(grey_text, "disabled row drawn grey");
        CHECK(check_mark, "checked row shows check mark");
        Framebuffer_free(&fb);
        MainLoop_close_menu(&f.loop);
    }

    /* --edit-window hook path: the Windows-menu command
     * 0xfd45 enters edit mode through real dispatch. */
    CHECK(!f.loop.edit_mode, "starts in map mode");
    MainLoop_dispatch_command(&f.loop, 0xfd45);
    CHECK(f.loop.edit_mode, "0xfd45 opens edit window");
    MainLoop_dispatch_command(&f.loop, 0xfd46);
    CHECK(!f.loop.edit_mode, "0xfd46 returns to map");

    /* Edit tiles: wet cell blue, dry cell not maroon. */
    {
        static uint8_t cell_lo[64], pres[64], animal[64], plant[64];
        memset(cell_lo, 0, sizeof cell_lo);
        memset(pres, 0, sizeof pres);
        memset(animal, 0, sizeof animal);
        memset(plant, 0, sizeof plant);
        cell_lo[0] = 0xc0; /* wet */
        EditLayers layers;
        EditLayers_init(&layers);
        layers.cell_lo.data = cell_lo;
        layers.cell_lo.size = sizeof cell_lo;
        layers.pres.data = pres;
        layers.pres.size = sizeof pres;
        layers.animal_cell.data = animal;
        layers.animal_cell.size = sizeof animal;
        layers.plant_cell.data = plant;
        layers.plant_cell.size = sizeof plant;
        layers.cols = 8;
        layers.rows = 8;
        Framebuffer fb;
        Framebuffer_init(&fb, 128, 128, 8);
        draw_edit_tiles(&fb, RectI_make(0, 0, 127, 127), 0, 0,
                        &layers, NULL, NULL);
        CHECK(pixel(&fb, 1, 1) == 4, "wet edit cell is blue (4)");
        CHECK(pixel(&fb, 17, 1) != 1, "dry edit cell not maroon");
        Framebuffer_free(&fb);
    }

    fixture_free(&f);
    printf("session36: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
