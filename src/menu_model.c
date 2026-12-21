/* Menu model implementation; see menu_model.h for evidence. */
#include "menu_model.h"

#include <stdlib.h>
#include <string.h>

void PopupMenu_init(PopupMenu *self) {
    self->ok = false;
    sl_string_init(&self->error);
    SL_VEC_INIT(self->items);
    self->trailing_bytes = 0;
    self->stopped_on_empty = false;
}
void PopupMenu_free(PopupMenu *self) {
    sl_string_free(&self->error);
    for (size_t i = 0; i < self->items.size; ++i)
        sl_string_free(&self->items.data[i]);
    SL_VEC_FREE(self->items);
    PopupMenu_init(self);
}

void MenuItem_init(MenuItem *self) {
    sl_string_init(&self->label);
    self->command_id = 0;
    self->separator = false;
    self->submenu_popup_id = -1;
    self->submenu_counter = -1;
}
void MenuItem_free(MenuItem *self) {
    sl_string_free(&self->label);
    MenuItem_init(self);
}

void Menu_init(Menu *self) {
    sl_string_init(&self->title);
    SL_VEC_INIT(self->items);
}
void Menu_free(Menu *self) {
    sl_string_free(&self->title);
    for (size_t i = 0; i < self->items.size; ++i)
        MenuItem_free(&self->items.data[i]);
    SL_VEC_FREE(self->items);
    Menu_init(self);
}

void MenuBar_init(MenuBar *self) {
    self->ok = false;
    sl_string_init(&self->error);
    SL_VEC_INIT(self->menus);
    SL_VEC_INIT(self->submenu_parent_words);
}
void MenuBar_free(MenuBar *self) {
    sl_string_free(&self->error);
    for (size_t i = 0; i < self->menus.size; ++i)
        Menu_free(&self->menus.data[i]);
    SL_VEC_FREE(self->menus);
    SL_VEC_FREE(self->submenu_parent_words);
    MenuBar_init(self);
}

static uint32_t menu_u32le(SlConstByteSpan d, size_t o) {
    return (uint32_t)d.data[o] | ((uint32_t)d.data[o + 1] << 8) |
           ((uint32_t)d.data[o + 2] << 16) |
           ((uint32_t)d.data[o + 3] << 24);
}

/* Read a 0-terminated u32le offset list at `at`; each offset must
 * point inside the payload.  Returns false on structural error.
 * out is a vector of uint32_t (anonymous struct at the call site is
 * passed via its fields). */
typedef struct { uint32_t *data; size_t size, cap; } U32Vec;
static bool read_offset_list(SlConstByteSpan d, size_t at, U32Vec *out) {
    for (size_t p = at;; p += 4) {
        if (p + 4 > d.size) return false;
        const uint32_t v = menu_u32le(d, p);
        if (v == 0) return true;
        if (v >= d.size) return false;
        SL_VEC_PUSH(*out, v);
        if (out->size > 4096) return false; /* sanity bound */
    }
}

static bool read_cstring(SlConstByteSpan d, size_t at, SlString *out) {
    size_t len = 0;
    if (at >= d.size) return false;
    while (at + len < d.size && d.data[at + len] != 0) ++len;
    if (at + len >= d.size) return false; /* unterminated */
    sl_string_assign_n(out, (const char *)(d.data + at), len);
    return true;
}

void parse_popup(SlConstByteSpan d, PopupMenu *out) {
    PopupMenu_free(out);
    if (d.size < 2) {
        sl_string_assign(&out->error, "popup payload too small");
        return;
    }
    const int count = d.data[1];
    size_t pos = 2;
    for (int i = 0; i < count; ++i) {
        if (pos >= d.size) {
            sl_string_assign(&out->error, "popup string overruns payload");
            return;
        }
        const size_t len = d.data[pos++];
        if (len == 0) { /* loader breaks here (_ms_LoadPopUpResource) */
            out->stopped_on_empty = true;
            break;
        }
        if (pos + len > d.size) {
            sl_string_assign(&out->error, "popup string overruns payload");
            return;
        }
        SlString item;
        sl_string_init(&item);
        sl_string_assign_n(&item, (const char *)(d.data + pos), len);
        SL_VEC_PUSH(out->items, item);
        pos += len;
    }
    out->trailing_bytes = d.size - pos;
    out->ok = true;
}

void parse_menu_bar(SlConstByteSpan d, MenuBar *out) {
    MenuBar_free(out);
    U32Vec lists;
    SL_VEC_INIT(lists);
    if (!read_offset_list(d, 0, &lists) || lists.size < 2) {
        sl_string_assign(&out->error, "bad menu-bar offset table");
        SL_VEC_FREE(lists);
        return;
    }
    U32Vec title_offsets;
    SL_VEC_INIT(title_offsets);
    if (!read_offset_list(d, lists.data[0], &title_offsets)) {
        sl_string_assign(&out->error, "bad menu title list");
        SL_VEC_FREE(lists);
        SL_VEC_FREE(title_offsets);
        return;
    }
    if (title_offsets.size != lists.size - 1) {
        sl_string_assign(&out->error,
                         "menu title/item list count mismatch");
        SL_VEC_FREE(lists);
        SL_VEC_FREE(title_offsets);
        return;
    }
    int submenu_counter = 0;
    for (size_t m = 0; m < title_offsets.size; ++m) {
        Menu menu;
        Menu_init(&menu);
        bool bad = false;
        if (!read_cstring(d, title_offsets.data[m], &menu.title)) {
            sl_string_assign(&out->error, "unterminated menu title");
            bad = true;
        }
        U32Vec item_offsets;
        SL_VEC_INIT(item_offsets);
        if (!bad &&
            !read_offset_list(d, lists.data[m + 1], &item_offsets)) {
            sl_string_assign(&out->error, "bad menu item list");
            bad = true;
        }
        for (size_t i = 0; !bad && i < item_offsets.size; ++i) {
            MenuItem item;
            MenuItem_init(&item);
            if (!read_cstring(d, item_offsets.data[i], &item.label)) {
                sl_string_assign(&out->error, "unterminated menu item");
                MenuItem_free(&item);
                bad = true;
                break;
            }
            item.command_id = 0xfd01 + (int)m * 0x10 + (int)i;
            item.separator = is_separator_label(&item.label);
            if (!item.separator) {
                const char *hash =
                    strchr(sl_string_cstr(&item.label), '#');
                if (hash) {
                    const size_t hash_at =
                        (size_t)(hash - sl_string_cstr(&item.label));
                    /* atoi(label+hash+1) in the original; a
                     * non-numeric suffix yields popup id 0 there. */
                    {
                        /* strtol, not atoi: a huge digit suffix
                         * in a crafted menu payload would make
                         * atoi overflow (UB).  Clamp to int. */
                        long v = strtol(hash + 1, NULL, 10);
                        if (v > 2147483647L) v = 2147483647L;
                        if (v < -2147483647L - 1L)
                            v = -2147483647L - 1L;
                        item.submenu_popup_id = (int)v;
                    }
                    item.submenu_counter = submenu_counter++;
                    item.label.size = hash_at;
                    item.label.data[hash_at] = '\0';
                    SL_VEC_PUSH(out->submenu_parent_words,
                                item.command_id);
                }
            }
            SL_VEC_PUSH(menu.items, item);
        }
        SL_VEC_FREE(item_offsets);
        if (bad) {
            Menu_free(&menu);
            SL_VEC_FREE(lists);
            SL_VEC_FREE(title_offsets);
            return;
        }
        SL_VEC_PUSH(out->menus, menu);
    }
    SL_VEC_FREE(lists);
    SL_VEC_FREE(title_offsets);
    out->ok = true;
}

int MenuBar_submenu_word_for_command(const MenuBar *self, int command) {
    if ((command & 0xff00) != 0xf800) return 0;
    const size_t counter = (size_t)((command >> 4) & 0xf);
    if (counter >= self->submenu_parent_words.size) return 0;
    return self->submenu_parent_words.data[counter];
}

CommandInfo classify_command(int command, const MenuBar *bar) {
    CommandInfo info;
    CommandInfo_init(&info);
    const int hi = command & 0xff00;
    if (hi == 0xfd00 && (command & 0xff) < 0xa0) {
        info.kind = CommandKind_MenuBar;
        info.menu_byte = command & 0xff;
    } else if (hi == 0xfd00) { /* 0xfda0..0xfdae window commands */
        info.kind = CommandKind_Window;
        info.menu_byte = command & 0xff;
    } else if (hi == 0xf800) {
        info.kind = CommandKind_Submenu;
        info.submenu_index = command & 0xf;
        info.parent_word =
            bar ? MenuBar_submenu_word_for_command(bar, command) : 0;
        if (info.parent_word != 0)
            info.menu_byte = info.parent_word & 0xff;
    } else if (hi == 0xf900) {
        info.kind = CommandKind_Popup;
        info.submenu_index = command & 0xff;
    }
    return info;
}

void MenuStateEntry_init(MenuStateEntry *self) {
    self->checked = false;
    self->enabled = true;
    self->has_text = false;
    sl_string_init(&self->text);
}
void MenuStateEntry_free(MenuStateEntry *self) {
    sl_string_free(&self->text);
    MenuStateEntry_init(self);
}

void MenuState_init(MenuState *self) { SL_VEC_INIT(self->entries); }
void MenuState_clear(MenuState *self) {
    for (size_t i = 0; i < self->entries.size; ++i)
        MenuStateEntry_free(&self->entries.data[i].value);
    SL_VEC_CLEAR(self->entries);
}
void MenuState_free(MenuState *self) {
    MenuState_clear(self);
    SL_VEC_FREE(self->entries);
}

/* Sorted-array map access: returns the entry for key, inserting a
 * default entry (in key order) when absent. */
static MenuStateEntry *menu_state_entry(MenuState *self, int key) {
    size_t lo = 0;
    while (lo < self->entries.size && self->entries.data[lo].key < key)
        ++lo;
    if (lo < self->entries.size && self->entries.data[lo].key == key)
        return &self->entries.data[lo].value;
    SL_VEC_RESERVE(self->entries, self->entries.size + 1);
    if (lo < self->entries.size) {
        memmove(self->entries.data + lo + 1, self->entries.data + lo,
                (self->entries.size - lo) * sizeof *self->entries.data);
    }
    self->entries.size++;
    self->entries.data[lo].key = key;
    MenuStateEntry_init(&self->entries.data[lo].value);
    return &self->entries.data[lo].value;
}
static const MenuStateEntry *menu_state_find(const MenuState *self,
                                             int key) {
    for (size_t i = 0; i < self->entries.size; ++i) {
        if (self->entries.data[i].key == key)
            return &self->entries.data[i].value;
        if (self->entries.data[i].key > key) break;
    }
    return NULL;
}

void MenuState_set_item_state(MenuState *self, int menu_byte, int state) {
    MenuStateEntry *e = menu_state_entry(self, menu_byte | 0xfd00);
    e->checked = (state & 0x7f) == 0x10;
    e->enabled = (state & 0x80) == 0;
}
void MenuState_set_option_state(MenuState *self, int menu_byte, bool on) {
    menu_state_entry(self, menu_byte | 0xfd00)->checked = on;
}
void MenuState_set_option_text(MenuState *self, int menu_byte,
                               const char *text) {
    MenuStateEntry *e = menu_state_entry(self, menu_byte | 0xfd00);
    e->has_text = true;
    sl_string_assign(&e->text, text);
}
bool MenuState_checked(const MenuState *self, int command_id) {
    const MenuStateEntry *e = menu_state_find(self, command_id);
    return e && e->checked;
}
bool MenuState_enabled(const MenuState *self, int command_id) {
    const MenuStateEntry *e = menu_state_find(self, command_id);
    return !e || e->enabled;
}
void MenuState_label(const MenuState *self, int command_id,
                     const SlString *fallback, SlString *out) {
    const MenuStateEntry *e = menu_state_find(self, command_id);
    const SlString *src = (e && e->has_text) ? &e->text : fallback;
    sl_string_assign_n(out, sl_string_cstr(src), src->size);
}
