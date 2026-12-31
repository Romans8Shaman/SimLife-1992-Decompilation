/* Menu-bar UI (session 18): the interactive layer over the
 * session-7 menu model.  Until now the bar was parsed but never
 * drawn and menus were keyboard-unreachable (session 17 hunt 7,
 * the largest remaining gap).
 *
 * Evidence for structure/semantics:
 *  * Bar/items/submenus: WINGALF type-6 resources via
 *    _ms_InitMenu 11:0x6f90 (menu_model.h).  Labels carry Win16
 *    '&' mnemonics and '\t' accelerator hints in the user's own
 *    data; '#' items are submenus whose popup is another type-6
 *    record (_ms_LoadPopUpResource 11:0x6e26).
 *  * Activation ids are exactly the model's command ids
 *    (0xfd01+m*0x10+i, submenu 0xf800|(counter<<4)|index), so
 *    dispatch goes through the existing _ProcMenu path.
 *  * Traversal follows the Win16 menu modal loop the original
 *    ran under (Alt/F10 engage, Alt+mnemonic opens, arrows move
 *    skipping separators, Enter activates, Esc backs out one
 *    level, click outside cancels and is swallowed).
 *
 * Reconstructed chrome (labelled, not original evidence): the
 * original bar lived in the Win16 non-client area, which the
 * port's framebuffer does not have.  The bar is therefore an
 * overlay strip at the top of the framebuffer, shown only while
 * engaged (Alt/F10/mouse hover over the strip), so the default
 * client-area rendering and its framebuffer checksum are
 * unchanged.  Colours/metrics are Win3.1-style approximations
 * (white menu, navy highlight, 18 px bar, 16 px items); the
 * original's system metrics/colours are not in the game data.
 * Text uses the user's Gaia small font when loaded, the
 * embedded readable fallback otherwise (session 24).
 */
#ifndef SIMLIFE_MENU_UI_H
#define SIMLIFE_MENU_UI_H

#include <stdbool.h>
#include <stdint.h>

#include "menu_model.h"
#include "render.h"
#include "ui_draw.h" /* DrawContext, ResolvedFont, RectI */

#define MENU_UI_BAR_HEIGHT 18
#define MENU_UI_ITEM_HEIGHT 16

/* Submenu popup provider: fill initialised out (ownership
 * transfers), false when the type-6 popup is unavailable. */
typedef struct {
    bool (*fn)(void *ctx, int popup_id, PopupMenu *out);
    void *ctx;
} MenuUiPopupHook;

typedef struct {
    bool engaged;      /* bar visible / menu modal loop active */
    int title;         /* highlighted title index, -1 = none */
    int open_menu;     /* dropdown menu index, -1 = none */
    int item;          /* highlighted dropdown item, -1 = none */
    bool submenu_open; /* flyout for item is open */
    int sub_item;      /* highlighted flyout item (popup index) */
    PopupMenu submenu; /* loaded flyout (items[0] is its title) */
    int submenu_for;   /* popup id in submenu, -1 = none */
    int surface_w, surface_h; /* last draw/mouse surface size */
    uint64_t activations, opens, closes;
} MenuUi;
void MenuUi_init(MenuUi *self);
void MenuUi_free(MenuUi *self);
/* Disengage and forget any loaded flyout (bar reinstall, modal). */
void MenuUi_reset(MenuUi *self);
static inline bool MenuUi_active(const MenuUi *self) {
    return self->engaged;
}

/* '&' mnemonic of a label as an uppercase char, 0 when none.
 * "&&" is a literal ampersand, not a mnemonic. */
int menu_label_mnemonic(const char *label);
/* Display form into initialised out/hint: '&' markers stripped
 * ("&&" -> "&"), text after '\t' goes to hint ("" when absent).
 * mnemonic_pos (may be NULL) receives the display index of the
 * mnemonic char, -1 when none. */
void menu_label_display(const char *label, SlString *out,
                        SlString *hint, int *mnemonic_pos);

/* Key-down handling.  vk is a Win16 virtual-key code; alt/ctrl/
 * shift are the modifier state for this key.  Returns true when
 * the menu layer consumed the key.  On activation *out_command
 * receives the WM_COMMAND id (0 otherwise) and the menu
 * disengages.  bar/state may be NULL (never consumes). */
bool MenuUi_on_key(MenuUi *self, const MenuBar *bar,
                   const MenuState *state, MenuUiPopupHook popups,
                   int vk, bool alt, bool ctrl, bool shift,
                   int *out_command);

/* Mouse handling: kind 0 = move, 1 = left-button down.
 * font (may be NULL) must match the font MenuUi_draw uses so
 * hit geometry equals drawn geometry.  Same return/command
 * contract as MenuUi_on_key. */
bool MenuUi_on_mouse(MenuUi *self, const MenuBar *bar,
                     const MenuState *state, MenuUiPopupHook popups,
                     const ResolvedFont *font, int kind, int x,
                     int y, int surface_w, int surface_h,
                     int *out_command);

/* Draw the engaged bar + dropdown/flyout.  ctx may be NULL
 * (embedded fallback font).  Returns false when not engaged. */
/* Session 36: open dropdown `menu` directly (headless render
 * hook --menu; same state open_dropdown reaches via Alt+mnemonic
 * or a title click).  item >= 0 highlights that item and opens
 * its flyout when it is a submenu.  False when menu is out of
 * range (state unchanged). */
bool MenuUi_open_dropdown(MenuUi *self, const MenuBar *bar,
                          const MenuState *state,
                          MenuUiPopupHook popups, int menu, int item);

bool MenuUi_draw(MenuUi *self, const MenuBar *bar,
                 const MenuState *state, Framebuffer *fb,
                 DrawContext *ctx);

/* Geometry, exposed for tests and mouse/draw agreement.  font
 * may be NULL (7 px/char fallback metrics). */
int MenuUi_title_x(const MenuBar *bar, const ResolvedFont *font,
                   int title);
int MenuUi_title_width(const MenuBar *bar, const ResolvedFont *font,
                       int title);
RectI MenuUi_dropdown_rect(const MenuUi *self, const MenuBar *bar,
                           const MenuState *state,
                           const ResolvedFont *font);
RectI MenuUi_flyout_rect(const MenuUi *self, const MenuBar *bar,
                         const MenuState *state,
                         const ResolvedFont *font);

#endif /* SIMLIFE_MENU_UI_H */
