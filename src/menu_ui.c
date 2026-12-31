/* Menu-bar UI implementation; see menu_ui.h for evidence and
 * the reconstructed-chrome labelling. */
#include "menu_ui.h"

#include "c_util.h" /* sl_ascii_toupper (locale-proof) */
#include <string.h>

/* Win16 VK codes not already in the shim header. */
enum { kVkEnd = 0x23, kVkHome = 0x24, kVkF10 = 0x79 };

/* Palette indices (port framebuffer): reconstructed Win3.1
 * menu colours.  Highlight is navy (index 4, the Win16 _rgb
 * table); session 36 render audit found index 1 here, which
 * is maroon -- legible, but not the navy this module's header
 * documents and not a Win3.1 menu highlight. */
enum {
    kColText = 0, kColHighlight = 4, kColDisabled = 8,
    kColMenuBg = 15, kColHighlightText = 15
};

void MenuUi_init(MenuUi *self) {
    memset(self, 0, sizeof *self);
    self->title = -1;
    self->open_menu = -1;
    self->item = -1;
    self->sub_item = -1;
    PopupMenu_init(&self->submenu);
    self->submenu_for = -1;
}
void MenuUi_free(MenuUi *self) {
    PopupMenu_free(&self->submenu);
    MenuUi_init(self);
}
void MenuUi_reset(MenuUi *self) {
    const uint64_t a = self->activations, o = self->opens,
                   c = self->closes;
    const int w = self->surface_w, h = self->surface_h;
    PopupMenu_free(&self->submenu);
    MenuUi_init(self);
    self->activations = a;
    self->opens = o;
    self->closes = c;
    self->surface_w = w;
    self->surface_h = h;
}

int menu_label_mnemonic(const char *label) {
    if (!label) return 0;
    for (const char *p = label; *p && *p != '\t'; ++p) {
        if (*p != '&') continue;
        if (p[1] == '&') { ++p; continue; }
        if (p[1]) return sl_ascii_toupper((unsigned char)p[1]);
    }
    return 0;
}

void menu_label_display(const char *label, SlString *out,
                        SlString *hint, int *mnemonic_pos) {
    sl_string_clear(out);
    sl_string_clear(hint);
    if (mnemonic_pos) *mnemonic_pos = -1;
    if (!label) return;
    const char *p = label;
    for (; *p && *p != '\t'; ++p) {
        if (*p == '&' && p[1] == '&') {
            sl_string_push(out, '&');
            ++p;
        } else if (*p == '&' && p[1]) {
            if (mnemonic_pos && *mnemonic_pos < 0)
                *mnemonic_pos = (int)out->size;
        } else {
            sl_string_push(out, *p);
        }
    }
    if (*p == '\t') sl_string_assign(hint, p + 1);
}

/* ---- item helpers ------------------------------------------------ */

static bool bar_ok(const MenuBar *bar) {
    return bar && bar->ok && bar->menus.size > 0;
}
static const Menu *menu_at(const MenuBar *bar, int m) {
    if (!bar_ok(bar) || m < 0 || (size_t)m >= bar->menus.size)
        return NULL;
    return &bar->menus.data[m];
}
static const MenuItem *item_at(const MenuBar *bar, int m, int i) {
    const Menu *menu = menu_at(bar, m);
    if (!menu || i < 0 || (size_t)i >= menu->items.size)
        return NULL;
    return &menu->items.data[i];
}
static bool item_enabled(const MenuState *state,
                         const MenuItem *item) {
    if (!item || item->separator) return false;
    return !state || MenuState_enabled(state, item->command_id);
}
static bool popup_item_enabled(const MenuUi *self, int index) {
    if (index < 1 || (size_t)index >= self->submenu.items.size)
        return false;
    return !is_separator_label(&self->submenu.items.data[index]);
}
/* First/last selectable dropdown item, -1 when none. */
static int first_item(const MenuBar *bar, const MenuState *state,
                      int m, bool last) {
    const Menu *menu = menu_at(bar, m);
    if (!menu) return -1;
    const int n = (int)menu->items.size;
    for (int k = 0; k < n; ++k) {
        const int i = last ? n - 1 - k : k;
        if (item_enabled(state, &menu->items.data[i])) return i;
    }
    return -1;
}
static int step_item(const MenuBar *bar, const MenuState *state,
                     int m, int from, int dir) {
    const Menu *menu = menu_at(bar, m);
    if (!menu || menu->items.size == 0) return -1;
    const int n = (int)menu->items.size;
    int i = from;
    for (int k = 0; k < n; ++k) {
        i = (i + dir + n) % n;
        if (item_enabled(state, &menu->items.data[i])) return i;
    }
    return from;
}
static int first_sub_item(const MenuUi *self, bool last) {
    const int n = (int)self->submenu.items.size;
    for (int k = 0; k < n; ++k) {
        const int i = last ? n - 1 - k : 1 + k;
        if (popup_item_enabled(self, i)) return i;
    }
    return -1;
}
static int step_sub_item(const MenuUi *self, int from, int dir) {
    const int n = (int)self->submenu.items.size;
    if (n <= 1) return -1;
    int i = from;
    for (int k = 0; k < n; ++k) {
        i += dir;
        if (i < 1) i = n - 1;
        if (i >= n) i = 1;
        if (popup_item_enabled(self, i)) return i;
    }
    return from;
}

/* ---- state transitions ------------------------------------------- */

static void close_flyout(MenuUi *self) {
    self->submenu_open = false;
    self->sub_item = -1;
}
static void close_dropdown(MenuUi *self) {
    close_flyout(self);
    self->open_menu = -1;
    self->item = -1;
}
static void disengage(MenuUi *self) {
    if (self->engaged) ++self->closes;
    close_dropdown(self);
    self->engaged = false;
    self->title = -1;
}
static void engage(MenuUi *self, int title) {
    if (!self->engaged) ++self->opens;
    self->engaged = true;
    self->title = title;
}
/* Load the flyout popup for a submenu item (cached by popup id;
 * the original loads it when building the bar). */
static bool load_flyout(MenuUi *self, MenuUiPopupHook popups,
                        const MenuItem *item) {
    if (!item || item->submenu_popup_id < 0) return false;
    if (self->submenu_for == item->submenu_popup_id &&
        self->submenu.ok)
        return true;
    if (!popups.fn) return false;
    PopupMenu fresh;
    PopupMenu_init(&fresh);
    if (!popups.fn(popups.ctx, item->submenu_popup_id, &fresh) ||
        !fresh.ok) {
        PopupMenu_free(&fresh);
        return false;
    }
    PopupMenu_free(&self->submenu);
    self->submenu = fresh;
    self->submenu_for = item->submenu_popup_id;
    return true;
}
static void open_dropdown(MenuUi *self, const MenuBar *bar,
                          const MenuState *state, int m,
                          bool highlight_last) {
    engage(self, m);
    close_flyout(self);
    self->open_menu = m;
    self->item = first_item(bar, state, m, highlight_last);
}
static bool open_flyout(MenuUi *self, const MenuBar *bar,
                        MenuUiPopupHook popups, bool highlight_last) {
    const MenuItem *item = item_at(bar, self->open_menu, self->item);
    if (!load_flyout(self, popups, item)) return false;
    self->submenu_open = true;
    self->sub_item = first_sub_item(self, highlight_last);
    return true;
}
static void activate(MenuUi *self, int command, int *out_command) {
    *out_command = command;
    ++self->activations;
    disengage(self);
}
/* Activate the highlighted dropdown item (or open its flyout).
 * True when consumed. */
static bool activate_item(MenuUi *self, const MenuBar *bar,
                          const MenuState *state,
                          MenuUiPopupHook popups, int *out_command) {
    const MenuItem *item = item_at(bar, self->open_menu, self->item);
    if (!item_enabled(state, item)) return true; /* stay open */
    if (item->submenu_popup_id >= 0) {
        open_flyout(self, bar, popups, false);
        return true;
    }
    activate(self, item->command_id, out_command);
    return true;
}
static bool activate_sub_item(MenuUi *self, const MenuBar *bar,
                              int *out_command) {
    const MenuItem *parent =
        item_at(bar, self->open_menu, self->item);
    if (!parent || !popup_item_enabled(self, self->sub_item))
        return true;
    /* _ms_InitMenu submenu command encoding (menu_model.h). */
    const int command = 0xf800 | (parent->submenu_counter << 4) |
                        self->sub_item;
    activate(self, command, out_command);
    return true;
}
static int title_mnemonic_match(const MenuBar *bar, int vk) {
    if (!bar_ok(bar)) return -1;
    for (size_t m = 0; m < bar->menus.size; ++m)
        if (menu_label_mnemonic(
                sl_string_cstr(&bar->menus.data[m].title)) == vk)
            return (int)m;
    return -1;
}

bool MenuUi_open_dropdown(MenuUi *self, const MenuBar *bar,
                          const MenuState *state,
                          MenuUiPopupHook popups, int menu, int item) {
    if (!menu_at(bar, menu)) return false;
    open_dropdown(self, bar, state, menu, false);
    if (item >= 0 && item_at(bar, menu, item)) {
        self->item = item;
        const MenuItem *it = item_at(bar, menu, item);
        if (it->submenu_popup_id >= 0)
            open_flyout(self, bar, popups, false);
    }
    return true;
}

/* ---- keyboard ------------------------------------------------------ */

bool MenuUi_on_key(MenuUi *self, const MenuBar *bar,
                   const MenuState *state, MenuUiPopupHook popups,
                   int vk, bool alt, bool ctrl, bool shift,
                   int *out_command) {
    (void)shift;
    *out_command = 0;
    if (!bar_ok(bar)) return false;
    const int menus = (int)bar->menus.size;
    if (!self->engaged) {
        if (ctrl) return false; /* accelerators own Ctrl+key */
        if (vk == kVkF10 || vk == kVkMenu) {
            engage(self, 0);
            return true;
        }
        if (alt && vk >= 'A' && vk <= 'Z') {
            const int m = title_mnemonic_match(bar, vk);
            if (m >= 0) {
                open_dropdown(self, bar, state, m, false);
                return true;
            }
        }
        return false;
    }
    /* Engaged: the Win16 menu modal loop swallows keys. */
    if (self->submenu_open) {
        switch (vk) {
            case kVkEscape:
            case kVkLeft:
                close_flyout(self);
                return true;
            case kVkUp:
                self->sub_item = step_sub_item(self, self->sub_item, -1);
                return true;
            case kVkDown:
                self->sub_item = step_sub_item(self, self->sub_item, 1);
                return true;
            case kVkHome:
                self->sub_item = first_sub_item(self, false);
                return true;
            case kVkEnd:
                self->sub_item = first_sub_item(self, true);
                return true;
            case kVkRight: {
                const int m = (self->open_menu + 1) % menus;
                open_dropdown(self, bar, state, m, false);
                return true;
            }
            case kVkReturn:
            case kVkSpace:
                return activate_sub_item(self, bar, out_command);
            default:
                break;
        }
        if (vk >= 'A' && vk <= 'Z') {
            for (size_t i = 1; i < self->submenu.items.size; ++i) {
                if (popup_item_enabled(self, (int)i) &&
                    menu_label_mnemonic(sl_string_cstr(
                        &self->submenu.items.data[i])) == vk) {
                    self->sub_item = (int)i;
                    return activate_sub_item(self, bar, out_command);
                }
            }
        }
        return true;
    }
    if (self->open_menu >= 0) {
        switch (vk) {
            case kVkEscape:
                self->title = self->open_menu;
                close_dropdown(self);
                return true;
            case kVkUp:
                self->item =
                    step_item(bar, state, self->open_menu, self->item, -1);
                return true;
            case kVkDown:
                self->item =
                    step_item(bar, state, self->open_menu, self->item, 1);
                return true;
            case kVkHome:
                self->item =
                    first_item(bar, state, self->open_menu, false);
                return true;
            case kVkEnd:
                self->item =
                    first_item(bar, state, self->open_menu, true);
                return true;
            case kVkLeft: {
                const int m = (self->open_menu + menus - 1) % menus;
                open_dropdown(self, bar, state, m, false);
                return true;
            }
            case kVkRight: {
                const MenuItem *item =
                    item_at(bar, self->open_menu, self->item);
                if (item && item->submenu_popup_id >= 0 &&
                    open_flyout(self, bar, popups, false))
                    return true;
                const int m = (self->open_menu + 1) % menus;
                open_dropdown(self, bar, state, m, false);
                return true;
            }
            case kVkReturn:
            case kVkSpace:
                return activate_item(self, bar, state, popups,
                                     out_command);
            default:
                break;
        }
        if (vk >= 'A' && vk <= 'Z') {
            const Menu *menu = menu_at(bar, self->open_menu);
            if (menu)
                for (size_t i = 0; i < menu->items.size; ++i) {
                    const MenuItem *item = &menu->items.data[i];
                    if (item_enabled(state, item) &&
                        menu_label_mnemonic(
                            sl_string_cstr(&item->label)) == vk) {
                        self->item = (int)i;
                        return activate_item(self, bar, state, popups,
                                             out_command);
                    }
                }
            const int m = title_mnemonic_match(bar, vk);
            if (m >= 0) open_dropdown(self, bar, state, m, false);
        }
        return true;
    }
    /* Engaged, no dropdown. */
    switch (vk) {
        case kVkEscape:
        case kVkMenu:
        case kVkF10:
            disengage(self);
            return true;
        case kVkLeft:
            self->title = (self->title + menus - 1) % menus;
            return true;
        case kVkRight:
            self->title = (self->title + 1) % menus;
            return true;
        case kVkDown:
        case kVkReturn:
        case kVkSpace:
            open_dropdown(self, bar, state, self->title, false);
            return true;
        case kVkUp:
            open_dropdown(self, bar, state, self->title, true);
            return true;
        default:
            break;
    }
    if (vk >= 'A' && vk <= 'Z') {
        const int m = title_mnemonic_match(bar, vk);
        if (m >= 0) open_dropdown(self, bar, state, m, false);
    }
    return true;
}

/* ---- geometry ------------------------------------------------------ */

static int label_width(const ResolvedFont *font, const char *label) {
    SlString text, hint;
    sl_string_init(&text);
    sl_string_init(&hint);
    menu_label_display(label, &text, &hint, NULL);
    int w;
    if (font && ResolvedFont_ok(font)) {
        w = text_width(font, sl_string_view_n(text.data, text.size));
        if (hint.size > 0)
            w += 16 + text_width(
                          font, sl_string_view_n(hint.data, hint.size));
    } else {
        w = (int)text.size * 7;
        if (hint.size > 0) w += 16 + (int)hint.size * 7;
    }
    sl_string_free(&text);
    sl_string_free(&hint);
    return w;
}
int MenuUi_title_width(const MenuBar *bar, const ResolvedFont *font,
                       int title) {
    const Menu *menu = menu_at(bar, title);
    if (!menu) return 0;
    return label_width(font, sl_string_cstr(&menu->title)) + 16;
}
int MenuUi_title_x(const MenuBar *bar, const ResolvedFont *font,
                   int title) {
    int x = 4;
    for (int m = 0; m < title; ++m)
        x += MenuUi_title_width(bar, font, m);
    return x;
}
static int dropdown_width(const MenuBar *bar, const MenuState *state,
                          const ResolvedFont *font, int m) {
    const Menu *menu = menu_at(bar, m);
    if (!menu) return 0;
    int w = 0;
    for (size_t i = 0; i < menu->items.size; ++i) {
        SlString label;
        sl_string_init(&label);
        if (state)
            MenuState_label(state, menu->items.data[i].command_id,
                            &menu->items.data[i].label, &label);
        else
            sl_string_assign(&label,
                             sl_string_cstr(&menu->items.data[i].label));
        const int iw = label_width(font, sl_string_cstr(&label));
        if (iw > w) w = iw;
        sl_string_free(&label);
    }
    return w + 36; /* check gutter + submenu arrow + padding */
}
RectI MenuUi_dropdown_rect(const MenuUi *self, const MenuBar *bar,
                           const MenuState *state,
                           const ResolvedFont *font) {
    RectI r = RectI_make(0, 0, -1, -1);
    const Menu *menu = menu_at(bar, self->open_menu);
    if (!menu) return r;
    int x = MenuUi_title_x(bar, font, self->open_menu);
    const int w = dropdown_width(bar, state, font, self->open_menu);
    if (self->surface_w > 0 && x + w > self->surface_w)
        x = self->surface_w - w;
    if (x < 0) x = 0;
    const int h = (int)menu->items.size * MENU_UI_ITEM_HEIGHT + 2;
    return RectI_make(x, MENU_UI_BAR_HEIGHT, x + w - 1,
                      MENU_UI_BAR_HEIGHT + h - 1);
}
RectI MenuUi_flyout_rect(const MenuUi *self, const MenuBar *bar,
                         const MenuState *state,
                         const ResolvedFont *font) {
    RectI r = RectI_make(0, 0, -1, -1);
    if (!self->submenu_open || self->submenu.items.size <= 1)
        return r;
    const RectI drop = MenuUi_dropdown_rect(self, bar, state, font);
    if (RectI_empty(drop)) return r;
    int w = 0;
    for (size_t i = 1; i < self->submenu.items.size; ++i) {
        const int iw = label_width(
            font, sl_string_cstr(&self->submenu.items.data[i]));
        if (iw > w) w = iw;
    }
    w += 36;
    int x = drop.right + 1;
    if (self->surface_w > 0 && x + w > self->surface_w)
        x = drop.left - w;
    if (x < 0) x = 0;
    int y = drop.top + 1 + self->item * MENU_UI_ITEM_HEIGHT;
    const int h = ((int)self->submenu.items.size - 1) *
                      MENU_UI_ITEM_HEIGHT +
                  2;
    if (self->surface_h > 0 && y + h > self->surface_h)
        y = self->surface_h - h;
    if (y < MENU_UI_BAR_HEIGHT) y = MENU_UI_BAR_HEIGHT;
    return RectI_make(x, y, x + w - 1, y + h - 1);
}
static int title_at(const MenuBar *bar, const ResolvedFont *font,
                    int x) {
    if (!bar_ok(bar)) return -1;
    for (size_t m = 0; m < bar->menus.size; ++m) {
        const int tx = MenuUi_title_x(bar, font, (int)m);
        if (x >= tx && x < tx + MenuUi_title_width(bar, font, (int)m))
            return (int)m;
    }
    return -1;
}
static int dropdown_item_at(const MenuUi *self, const MenuBar *bar,
                            const MenuState *state,
                            const ResolvedFont *font, int x, int y) {
    const RectI r = MenuUi_dropdown_rect(self, bar, state, font);
    if (!RectI_contains(r, x, y)) return -1;
    /* Sweep 3: the 1px box border is not an item.  The top
     * border row previously computed (-1)/height == 0 in C
     * truncation and selected/activated item 0; side/bottom
     * borders likewise fall outside the item rows. */
    if (x <= r.left || x >= r.right || y <= r.top || y >= r.bottom)
        return -1;
    const int i = (y - r.top - 1) / MENU_UI_ITEM_HEIGHT;
    const Menu *menu = menu_at(bar, self->open_menu);
    if (!menu || i < 0 || (size_t)i >= menu->items.size) return -1;
    return i;
}
static int flyout_item_at(const MenuUi *self, const MenuBar *bar,
                          const MenuState *state,
                          const ResolvedFont *font, int x, int y) {
    const RectI r = MenuUi_flyout_rect(self, bar, state, font);
    if (!RectI_contains(r, x, y)) return -1;
    if (x <= r.left || x >= r.right || y <= r.top || y >= r.bottom)
        return -1; /* border, as dropdown_item_at (sweep 3) */
    const int i = 1 + (y - r.top - 1) / MENU_UI_ITEM_HEIGHT;
    if (i < 1 || (size_t)i >= self->submenu.items.size) return -1;
    return i;
}

/* ---- mouse --------------------------------------------------------- */

bool MenuUi_on_mouse(MenuUi *self, const MenuBar *bar,
                     const MenuState *state, MenuUiPopupHook popups,
                     const ResolvedFont *font, int kind, int x, int y,
                     int surface_w, int surface_h,
                     int *out_command) {
    *out_command = 0;
    if (!bar_ok(bar)) return false;
    self->surface_w = surface_w;
    self->surface_h = surface_h;
    const bool in_bar = y >= 0 && y < MENU_UI_BAR_HEIGHT;
    if (kind == 0) { /* move: hover reveals / tracks, never eats */
        if (in_bar) {
            const int t = title_at(bar, font, x);
            if (t >= 0) {
                if (self->open_menu >= 0 && t != self->open_menu)
                    open_dropdown(self, bar, state, t, false);
                else
                    self->title = t; /* hover highlight only:
                                        engaging here swallowed
                                        keys (session 27) */
            }
            return self->engaged;
        }
        if (!self->engaged) return false;
        if (self->open_menu < 0) {
            disengage(self);
            return false;
        }
        const int fi = flyout_item_at(self, bar, state, font, x, y);
        if (fi >= 0) {
            if (popup_item_enabled(self, fi)) self->sub_item = fi;
            return true;
        }
        const int di = dropdown_item_at(self, bar, state, font, x, y);
        if (di >= 0) {
            const MenuItem *item = item_at(bar, self->open_menu, di);
            if (item_enabled(state, item)) {
                if (di != self->item) close_flyout(self);
                self->item = di;
                if (item->submenu_popup_id >= 0)
                    open_flyout(self, bar, popups, false);
            }
            return true;
        }
        return true; /* modal loop owns the mouse while open */
    }
    if (kind == 2) { /* left up: press-drag-release activates */
        if (!self->engaged) return false;
        const int fi = flyout_item_at(self, bar, state, font, x, y);
        if (fi >= 0 && popup_item_enabled(self, fi)) {
            self->sub_item = fi;
            return activate_sub_item(self, bar, out_command);
        }
        const int di = dropdown_item_at(self, bar, state, font, x, y);
        if (di >= 0) {
            const MenuItem *item = item_at(bar, self->open_menu, di);
            if (item_enabled(state, item)) {
                self->item = di;
                return activate_item(self, bar, state, popups,
                                     out_command);
            }
        }
        return true; /* release elsewhere: menu stays open */
    }
    /* Left-button down. */
    if (in_bar) {
        const int t = title_at(bar, font, x);
        if (t < 0) {
            /* Sweep 3: a cancel click on the empty bar area
             * while engaged is swallowed by the menu modal
             * loop; returning self->engaged (false after
             * disengage) let it click through to the ribbon /
             * map object underneath. */
            const bool was = self->engaged;
            if (was) disengage(self);
            return was;
        }
        if (self->open_menu == t) {
            disengage(self); /* click open title again: cancel */
            return true;
        }
        open_dropdown(self, bar, state, t, false);
        return true;
    }
    if (!self->engaged) return false;
    const int fi = flyout_item_at(self, bar, state, font, x, y);
    if (fi >= 0) {
        if (popup_item_enabled(self, fi)) {
            self->sub_item = fi;
            return activate_sub_item(self, bar, out_command);
        }
        return true;
    }
    const int di = dropdown_item_at(self, bar, state, font, x, y);
    if (di >= 0) {
        const MenuItem *item = item_at(bar, self->open_menu, di);
        if (item_enabled(state, item)) {
            self->item = di;
            return activate_item(self, bar, state, popups,
                                 out_command);
        }
        return true;
    }
    disengage(self); /* click outside cancels, swallowed */
    return true;
}

/* ---- drawing ------------------------------------------------------- */

static void draw_label(Framebuffer *fb, const ResolvedFont *font,
                       int x, int y, int width, const char *label,
                       uint8_t fg, uint8_t bg) {
    SlString text, hint;
    int mnemonic_pos = -1;
    sl_string_init(&text);
    sl_string_init(&hint);
    menu_label_display(label, &text, &hint, &mnemonic_pos);
    const int font_h =
        font && ResolvedFont_ok(font) && font->height > 0
            ? font->height
            : EMBEDDED_FONT_CHAR_HEIGHT;
    const int text_y = y + (MENU_UI_ITEM_HEIGHT - font_h) / 2;
    draw_text_clipped(fb, RectI_make(x, y, x + width - 1,
                                     y + MENU_UI_ITEM_HEIGHT - 1),
                      x, text_y,
                      sl_string_view_n(text.data, text.size), font,
                      fg, sl_optional_u8_some(bg));
    if (mnemonic_pos >= 0) {
        int mx = x;
        if (font && ResolvedFont_ok(font))
            mx += text_width(
                font, sl_string_view_n(text.data,
                                       (size_t)mnemonic_pos));
        else
            mx += mnemonic_pos * 7;
        const int mw = font && ResolvedFont_ok(font)
                           ? text_width(font, sl_string_view_n(
                                                  text.data +
                                                      mnemonic_pos,
                                                  1))
                           : 7;
        Framebuffer_fill_rect(fb, mx, text_y + font_h,
                              mw > 0 ? mw : 7, 1, fg);
    }
    if (hint.size > 0) {
        const int hw = font && ResolvedFont_ok(font)
                           ? text_width(font, sl_string_view_n(
                                                  hint.data, hint.size))
                           : (int)hint.size * 7;
        draw_text_clipped(fb,
                          RectI_make(x, y, x + width - 1,
                                     y + MENU_UI_ITEM_HEIGHT - 1),
                          x + width - hw, text_y,
                          sl_string_view_n(hint.data, hint.size), font,
                          fg, sl_optional_u8_some(bg));
    }
    sl_string_free(&text);
    sl_string_free(&hint);
}
static void draw_check(Framebuffer *fb, int x, int y, uint8_t fg) {
    /* Reconstructed check mark (original: system bitmap). */
    static const int pts[][2] = {{0, 4}, {1, 5}, {2, 6}, {3, 5},
                                 {4, 4}, {5, 3}, {6, 2}, {7, 1}};
    for (size_t i = 0; i < sizeof pts / sizeof pts[0]; ++i)
        Framebuffer_set_pixel(fb, x + pts[i][0], y + pts[i][1], fg);
}
static void draw_arrow(Framebuffer *fb, int x, int y, uint8_t fg) {
    for (int row = 0; row < 7; ++row) {
        const int w = row <= 3 ? row + 1 : 7 - row;
        Framebuffer_fill_rect(fb, x, y + row, w, 1, fg);
    }
}
static void draw_box(Framebuffer *fb, RectI r) {
    Framebuffer_fill_rect(fb, r.left, r.top, RectI_width(r),
                          RectI_height(r), kColMenuBg);
    Framebuffer_fill_rect(fb, r.left, r.top, RectI_width(r), 1,
                          kColText);
    Framebuffer_fill_rect(fb, r.left, r.bottom, RectI_width(r), 1,
                          kColText);
    Framebuffer_fill_rect(fb, r.left, r.top, 1, RectI_height(r),
                          kColText);
    Framebuffer_fill_rect(fb, r.right, r.top, 1, RectI_height(r),
                          kColText);
}

bool MenuUi_draw(MenuUi *self, const MenuBar *bar,
                 const MenuState *state, Framebuffer *fb,
                 DrawContext *ctx) {
    /* Session 25: the bar is always visible (original main
     * window); engagement only highlights/opens dropdowns. */
    if (!bar_ok(bar) || !fb) return false;
    self->surface_w = fb->width;
    self->surface_h = fb->height;
    ResolvedFont font = embedded_font();
    if (ctx) {
        font = resolve_font(&ctx->fonts, 1); /* Gaia small */
        if (!ResolvedFont_ok(&font))
            font = resolve_font(&ctx->fonts, 0);
    }
    const ResolvedFont *fp = ResolvedFont_ok(&font) ? &font : NULL;
    Framebuffer_fill_rect(fb, 0, 0, fb->width, MENU_UI_BAR_HEIGHT,
                          kColMenuBg);
    Framebuffer_fill_rect(fb, 0, MENU_UI_BAR_HEIGHT - 1, fb->width, 1,
                          kColText);
    for (size_t m = 0; m < bar->menus.size; ++m) {
        const int x = MenuUi_title_x(bar, fp, (int)m);
        const int w = MenuUi_title_width(bar, fp, (int)m);
        const bool hot = ((int)m == self->title ||
                          (int)m == self->open_menu);
        if (hot)
            Framebuffer_fill_rect(fb, x, 0, w, MENU_UI_BAR_HEIGHT - 1,
                                  kColHighlight);
        draw_label(fb, &font, x + 8, 1, w - 16,
                   sl_string_cstr(&bar->menus.data[m].title),
                   hot ? kColHighlightText : kColText,
                   hot ? kColHighlight : kColMenuBg);
    }
    const Menu *menu = menu_at(bar, self->open_menu);
    if (menu) {
        const RectI r = MenuUi_dropdown_rect(self, bar, state, fp);
        draw_box(fb, r);
        for (size_t i = 0; i < menu->items.size; ++i) {
            const MenuItem *item = &menu->items.data[i];
            const int y = r.top + 1 + (int)i * MENU_UI_ITEM_HEIGHT;
            if (item->separator) {
                Framebuffer_fill_rect(fb, r.left + 2,
                                      y + MENU_UI_ITEM_HEIGHT / 2,
                                      RectI_width(r) - 4, 1,
                                      kColDisabled);
                continue;
            }
            const bool hot = (int)i == self->item;
            const bool enabled = item_enabled(state, item);
            if (hot)
                Framebuffer_fill_rect(fb, r.left + 1, y,
                                      RectI_width(r) - 2,
                                      MENU_UI_ITEM_HEIGHT,
                                      kColHighlight);
            const uint8_t fg = !enabled ? kColDisabled
                               : hot    ? kColHighlightText
                                        : kColText;
            const uint8_t bg = hot ? kColHighlight : kColMenuBg;
            if (state && MenuState_checked(state, item->command_id))
                draw_check(fb, r.left + 4,
                           y + MENU_UI_ITEM_HEIGHT / 2 - 3, fg);
            SlString label;
            sl_string_init(&label);
            if (state)
                MenuState_label(state, item->command_id, &item->label,
                                &label);
            else
                sl_string_assign(&label, sl_string_cstr(&item->label));
            draw_label(fb, &font, r.left + 18, y, RectI_width(r) - 34,
                       sl_string_cstr(&label), fg, bg);
            sl_string_free(&label);
            if (item->submenu_popup_id >= 0)
                draw_arrow(fb, r.right - 12,
                           y + MENU_UI_ITEM_HEIGHT / 2 - 3, fg);
        }
    }
    if (self->submenu_open && self->submenu.items.size > 1) {
        const RectI r = MenuUi_flyout_rect(self, bar, state, fp);
        if (!RectI_empty(r)) {
            draw_box(fb, r);
            const MenuItem *parent =
                item_at(bar, self->open_menu, self->item);
            for (size_t i = 1; i < self->submenu.items.size; ++i) {
                const SlString *label = &self->submenu.items.data[i];
                const int y =
                    r.top + 1 + ((int)i - 1) * MENU_UI_ITEM_HEIGHT;
                if (is_separator_label(label)) {
                    Framebuffer_fill_rect(fb, r.left + 2,
                                          y + MENU_UI_ITEM_HEIGHT / 2,
                                          RectI_width(r) - 4, 1,
                                          kColDisabled);
                    continue;
                }
                const bool hot = (int)i == self->sub_item;
                if (hot)
                    Framebuffer_fill_rect(fb, r.left + 1, y,
                                          RectI_width(r) - 2,
                                          MENU_UI_ITEM_HEIGHT,
                                          kColHighlight);
                const uint8_t fg = hot ? kColHighlightText : kColText;
                const uint8_t bg = hot ? kColHighlight : kColMenuBg;
                if (state && parent) {
                    const int command =
                        0xf800 | (parent->submenu_counter << 4) |
                        (int)i;
                    if (MenuState_checked(state, command))
                        draw_check(fb, r.left + 4,
                                   y + MENU_UI_ITEM_HEIGHT / 2 - 3, fg);
                }
                draw_label(fb, &font, r.left + 18, y,
                           RectI_width(r) - 34, sl_string_cstr(label),
                           fg, bg);
            }
        }
    }
    return true;
}
