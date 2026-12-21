/* Native menu model from WINGALF type-6 resources (session 7).
 *
 * Evidence (decompiled bodies + disassembly + disc structure):
 *  * No RT_MENU in the NE resources (notes/resources.md); menus are
 *    WINGALF type 6 (49 records on the supplied disc).
 *  * Menu bar (_ms_InitMenu 11:0x6f90, id 0 normally, 1 = tutorial,
 *    2 = cheat/mutant): payload is a table of u32le offsets relative
 *    to payload start, 0-terminated.  Entry 0 points to the
 *    menu-title list, entries 1..N to each menu's item list; each
 *    list is itself u32le offsets to NUL-terminated strings,
 *    0-terminated.  Item i of menu m gets WM_COMMAND id
 *    0xfd01 + m*0x10 + i.  A label starting with '-' is a separator
 *    (MF_SEPARATOR 0x800).  A label containing '#'<digits> (strchr
 *    '#' confirmed at 11:0x7106) is a submenu: label truncated at
 *    '#', the number is a type-6 popup resource id loaded via
 *    _ms_LoadPopUpResource, popup items 1.. (item 0 is the popup
 *    title, skipped) get command ids
 *    0xf800 | (submenu_counter<<4) | popup_index, where
 *    submenu_counter counts '#' items across the whole bar in order.
 *    _ms_SetSubMenuResult (11:0x72c4) maps such a command back:
 *    stored submenu value = command & 0xf and the parent menu word
 *    is table[(command>>4)&0xf], filled by _ms_InitMenu with the
 *    parent item's 0xfd01+m*0x10+i word.  This module reproduces
 *    that table.
 *  * Popup (_ms_LoadPopUpResource 11:0x6e26): byte 0 unused, byte 1
 *    = string count, then Pascal strings.  The loader stops at a
 *    zero-length string; trailing bytes are recorded, not errors.
 *    Standalone popups (_ms_PopUpMenuResource 11:0x7308) show items
 *    1.. with command ids 0xf900|index, '-' = separator, optional
 *    checked index (Win16_CheckMenuItem 0xf900|checked).
 *  * Menu state: _SetMenuItemState (11:0x6d5a): command =
 *    byte|0xfd00; checked iff (state&0x7f)==0x10; disabled+grayed
 *    iff state&0x80, else enabled.  _SetMenuOptionState (11:0x6dc4):
 *    checked iff value != 0.  _SetMenuOptionText (11:0x6df6):
 *    Win16_ModifyMenu text by command.  _ms_SetMenuOptionDisabled is a
 *    _JunkRoutine stub (no-op).
 *
 * Labels come from the user's own data at runtime; no menu text is
 * baked in.  Parsing is bounds-checked.
 *
 * C17 conversion: owning results go through initialised
 * out-parameters (previous contents freed/replaced). */
#ifndef SIMLIFE_MENU_MODEL_H
#define SIMLIFE_MENU_MODEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "c_util.h"

#ifndef SIMLIFE_SL_SPAN_TYPES
#define SIMLIFE_SL_SPAN_TYPES
typedef struct { const uint8_t *data; size_t size; } SlConstByteSpan;
typedef struct { uint8_t *data; size_t size; } SlByteSpan;
typedef struct { const char *data; size_t size; } SlStringView;
typedef struct { bool has; uint8_t value; } SlOptionalU8;
static inline SlConstByteSpan sl_const_byte_span(const uint8_t *data,
                                                 size_t size) {
    SlConstByteSpan s; s.data = data; s.size = size; return s;
}
static inline SlStringView sl_string_view_n(const char *data, size_t size) {
    SlStringView s; s.data = data; s.size = size; return s;
}
static inline SlStringView sl_string_view(const char *data) {
    return sl_string_view_n(data, data ? strlen(data) : 0);
}
static inline SlOptionalU8 sl_optional_u8_none(void) {
    SlOptionalU8 o; o.has = false; o.value = 0; return o;
}
static inline SlOptionalU8 sl_optional_u8_some(uint8_t value) {
    SlOptionalU8 o; o.has = true; o.value = value; return o;
}
#endif /* SIMLIFE_SL_SPAN_TYPES */

typedef struct {
    bool ok;
    SlString error;
    struct { SlString *data; size_t size, cap; } items; /* 0 = title */
    size_t trailing_bytes;  /* after the parsed strings */
    bool stopped_on_empty;  /* zero-length string ended it */
} PopupMenu;
void PopupMenu_init(PopupMenu *self);
void PopupMenu_free(PopupMenu *self);
void parse_popup(SlConstByteSpan payload, PopupMenu *out);
/* Command id _ms_PopUpMenuResource assigns to popup item index
 * (index >= 1 is shown; index 0 is the title). */
static inline int popup_command_id(int index) { return 0xf900 | index; }
static inline bool is_separator_label(const SlString *label) {
    return label->size > 0 && label->data[0] == '-';
}

typedef struct {
    SlString label;        /* '#' suffix stripped for submenus */
    int command_id;        /* 0xfd01 + menu*0x10 + index */
    bool separator;
    int submenu_popup_id;  /* type-6 id after '#', -1 = none */
    int submenu_counter;   /* '#' order across the bar, -1 = none */
} MenuItem;
void MenuItem_init(MenuItem *self);
void MenuItem_free(MenuItem *self);

typedef struct {
    SlString title;
    struct { MenuItem *data; size_t size, cap; } items;
} Menu;
void Menu_init(Menu *self);
void Menu_free(Menu *self);

typedef struct {
    bool ok;
    SlString error;
    struct { Menu *data; size_t size, cap; } menus;
    /* Parent menu word per submenu_counter (the DGROUP table
     * _ms_SetSubMenuResult indexes with (command>>4)&0xf). */
    struct { int *data; size_t size, cap; } submenu_parent_words;
} MenuBar;
void MenuBar_init(MenuBar *self);
void MenuBar_free(MenuBar *self);
/* _ms_SetSubMenuResult: for a 0xf8xx command, returns the parent
 * 0xfdxx word (0 if the counter is out of range -- the original
 * would read stale DGROUP, the port reports 0 so the caller leaves
 * it unrouted, matching input_handlers policy). */
int MenuBar_submenu_word_for_command(const MenuBar *self, int command);
void parse_menu_bar(SlConstByteSpan payload, MenuBar *out);

/* Command classification for dispatch (Win16_MAINWNDPROC/_ProcMenu ranges
 * as decoded in input_handlers.h). */
typedef enum {
    CommandKind_MenuBar,
    CommandKind_Submenu,
    CommandKind_Popup,
    CommandKind_Window,
    CommandKind_Other
} CommandKind;
typedef struct {
    CommandKind kind;
    int menu_byte;     /* MenuBar: command & 0xff (_ProcMenu switch) */
    int submenu_index; /* Submenu: popup item index (command & 0xf) */
    int parent_word;   /* Submenu: resolved 0xfdxx word, 0 = unknown */
} CommandInfo;
static inline void CommandInfo_init(CommandInfo *self) {
    self->kind = CommandKind_Other;
    self->menu_byte = 0;
    self->submenu_index = 0;
    self->parent_word = 0;
}
/* bar may be NULL. */
CommandInfo classify_command(int command, const MenuBar *bar);

/* Checked/enabled/text state keyed by command id, applying the
 * _SetMenuItemState/_SetMenuOptionState/_SetMenuOptionText
 * semantics.  Defaults: unchecked, enabled, resource label.
 * Entries are a sorted array (was std::map<int, Entry>). */
typedef struct {
    bool checked;
    bool enabled;
    bool has_text;
    SlString text;
} MenuStateEntry;
void MenuStateEntry_init(MenuStateEntry *self);
void MenuStateEntry_free(MenuStateEntry *self);

typedef struct {
    struct {
        struct { int key; MenuStateEntry value; } *data;
        size_t size, cap;
    } entries;
} MenuState;
void MenuState_init(MenuState *self);
void MenuState_free(MenuState *self);
void MenuState_clear(MenuState *self);
void MenuState_set_item_state(MenuState *self, int menu_byte, int state);
void MenuState_set_option_state(MenuState *self, int menu_byte, bool on);
/* Copies text. */
void MenuState_set_option_text(MenuState *self, int menu_byte,
                               const char *text);
bool MenuState_checked(const MenuState *self, int command_id);
bool MenuState_enabled(const MenuState *self, int command_id);
/* Text override if set, else fallback; written to initialised out. */
void MenuState_label(const MenuState *self, int command_id,
                     const SlString *fallback, SlString *out);

#endif /* SIMLIFE_MENU_MODEL_H */
