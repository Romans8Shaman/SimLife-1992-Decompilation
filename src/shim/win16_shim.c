/* Win16 shim implementation -- see win16_shim.h, notes/shim.md and
 * notes/shim_backend.md (session 4 software-surface backend).
 * C17 and platform-neutral: no Win32 calls; time, profile
 * persistence, file root and event handlers are injectable hooks.
 * Directory walking / stat use POSIX dirent+stat, or the MSVC CRT
 * _findfirst/_stat equivalents under _WIN32 (windows.h itself is
 * never included: its names collide with the shim API).
 * Every API logs (count + optional logger) then does its work.
 *
 * Container conversion: std::map -> sorted vector maps (insertion
 * keeps keys sorted, so iteration order matches std::map exactly);
 * std::set -> sorted vector set; std::shared_ptr<Surface> ->
 * reference-counted Win16Surface (surface_retain/release/assign);
 * std::string/vector -> SlString / SL_VEC_* structs with explicit
 * init/free.  Map values are freed on erase/clear/reset through the
 * per-map value-free statement in the DEFINE_*_MAP instantiation. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "win16_shim.h"
#include "../font.h" /* session 24 embedded glyphs */

#include <time.h>

#ifdef _WIN32
#include <io.h>
#include <sys/stat.h>
#include <sys/timeb.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

/* ---- public plain-struct init/free ---- */
void Win16Msg_init(Win16Msg *self) { memset(self, 0, sizeof *self); }
void Win16PaintStruct_init(Win16PaintStruct *self) {
    memset(self, 0, sizeof *self);
}
void Win16WndClass_init(Win16WndClass *self) {
    memset(self, 0, sizeof *self);
}
void Win16TextMetric_init(Win16TextMetric *self) {
    memset(self, 0, sizeof *self);
}
void Win16Surface_init(Win16Surface *self) {
    self->width = 0;
    self->height = 0;
    SL_VEC_INIT(self->pixels);
    self->ref_count_ = 0;
}
void Win16Surface_free(Win16Surface *self) {
    SL_VEC_FREE(self->pixels);
    self->width = 0;
    self->height = 0;
    self->ref_count_ = 0;
}
void Win16LogBitmap_init(Win16LogBitmap *self) {
    self->width = 0;
    self->height = 0;
    self->planes = 1;
    self->bits_pixel = 32;
}
void Win16InputAction_init(Win16InputAction *self) {
    memset(self, 0, sizeof *self);
    self->kind = Win16InputActionKind_None;
}
void ShimStringVec_free(ShimStringVec *self) {
    size_t i;
    for (i = 0; i < self->size; ++i) sl_string_free(&self->data[i]);
    SL_VEC_FREE(*self);
}
SL_MAYBE_UNUSED static inline void string_vec_assign(ShimStringVec *dst,
                              const ShimStringVec *src) {
    size_t i;
    ShimStringVec_free(dst);
    SL_VEC_RESERVE(*dst, src->size);
    for (i = 0; i < src->size; ++i) {
        SlString copy;
        sl_string_init(&copy);
        sl_string_assign(&copy, sl_string_cstr(&src->data[i]));
        SL_VEC_PUSH(*dst, copy);
    }
}
static void palette_vec_assign(Win16PaletteEntryVec *dst,
                               const Win16PaletteEntryVec *src) {
    SL_VEC_ASSIGN(*dst, *src);
}
void Win16NeResource_init(Win16NeResource *self) {
    self->type_id = 0;
    sl_string_init(&self->name);
    self->id = -1;
    self->offset = 0;
    self->size = 0;
    self->flags = 0;
}
void Win16NeResource_free(Win16NeResource *self) {
    sl_string_free(&self->name);
}
void Win16NeParseResult_init(Win16NeParseResult *self) {
    self->ok = false;
    sl_string_init(&self->error);
    SL_VEC_INIT(self->resources);
}
void Win16NeParseResult_free(Win16NeParseResult *self) {
    size_t i;
    sl_string_free(&self->error);
    for (i = 0; i < self->resources.size; ++i)
        Win16NeResource_free(&self->resources.data[i]);
    SL_VEC_FREE(self->resources);
    self->ok = false;
}
void Win16DialogItemTemplate_init(Win16DialogItemTemplate *self) {
    self->x = self->y = self->cx = self->cy = 0;
    self->id = 0;
    self->style = 0;
    self->class_atom = 0;
    sl_string_init(&self->class_name);
    sl_string_init(&self->text);
    self->text_id = -1;
    sl_bytes_init(&self->extra);
}
void Win16DialogItemTemplate_free(Win16DialogItemTemplate *self) {
    sl_string_free(&self->class_name);
    sl_string_free(&self->text);
    sl_bytes_free(&self->extra);
}
static void dialog_item_assign(Win16DialogItemTemplate *dst,
                               const Win16DialogItemTemplate *src) {
    dst->x = src->x; dst->y = src->y; dst->cx = src->cx; dst->cy = src->cy;
    dst->id = src->id;
    dst->style = src->style;
    dst->class_atom = src->class_atom;
    sl_string_assign(&dst->class_name, sl_string_cstr(&src->class_name));
    sl_string_assign(&dst->text, sl_string_cstr(&src->text));
    dst->text_id = src->text_id;
    sl_bytes_assign(&dst->extra, &src->extra);
}
void Win16DialogTemplate_init(Win16DialogTemplate *self) {
    self->style = 0;
    self->x = self->y = self->cx = self->cy = 0;
    sl_string_init(&self->menu);
    self->menu_id = -1;
    sl_string_init(&self->class_name);
    self->class_id = -1;
    sl_string_init(&self->caption);
    self->font_points = 0;
    sl_string_init(&self->font_face);
    SL_VEC_INIT(self->items);
    self->bytes_consumed = 0;
}
void Win16DialogTemplate_free(Win16DialogTemplate *self) {
    size_t i;
    sl_string_free(&self->menu);
    sl_string_free(&self->class_name);
    sl_string_free(&self->caption);
    sl_string_free(&self->font_face);
    for (i = 0; i < self->items.size; ++i)
        Win16DialogItemTemplate_free(&self->items.data[i]);
    SL_VEC_FREE(self->items);
}
void Win16DialogTemplate_assign(Win16DialogTemplate *dst,
                                const Win16DialogTemplate *src) {
    size_t i;
    if (dst == src) return;
    dst->style = src->style;
    dst->x = src->x; dst->y = src->y; dst->cx = src->cx; dst->cy = src->cy;
    sl_string_assign(&dst->menu, sl_string_cstr(&src->menu));
    dst->menu_id = src->menu_id;
    sl_string_assign(&dst->class_name, sl_string_cstr(&src->class_name));
    dst->class_id = src->class_id;
    sl_string_assign(&dst->caption, sl_string_cstr(&src->caption));
    dst->font_points = src->font_points;
    sl_string_assign(&dst->font_face, sl_string_cstr(&src->font_face));
    for (i = 0; i < dst->items.size; ++i)
        Win16DialogItemTemplate_free(&dst->items.data[i]);
    SL_VEC_CLEAR(dst->items);
    SL_VEC_RESERVE(dst->items, src->items.size);
    for (i = 0; i < src->items.size; ++i) {
        Win16DialogItemTemplate item;
        Win16DialogItemTemplate_init(&item);
        dialog_item_assign(&item, &src->items.data[i]);
        SL_VEC_PUSH(dst->items, item);
    }
    dst->bytes_consumed = src->bytes_consumed;
}
void Win16DialogParseResult_init(Win16DialogParseResult *self) {
    self->ok = false;
    sl_string_init(&self->error);
    Win16DialogTemplate_init(&self->dialog);
}
void Win16DialogParseResult_free(Win16DialogParseResult *self) {
    sl_string_free(&self->error);
    Win16DialogTemplate_free(&self->dialog);
    self->ok = false;
}
void Win16DialogControlState_init(Win16DialogControlState *self) {
    self->id = 0;
    self->check = 0;
    self->has_text = false;
    sl_string_init(&self->text);
    SL_VEC_INIT(self->items);
    self->cursel = -1;
    self->focused = false;
}
void Win16DialogControlState_free(Win16DialogControlState *self) {
    sl_string_free(&self->text);
    ShimStringVec_free(&self->items);
}
void Win16DialogRenderOptions_init(Win16DialogRenderOptions *self) {
    self->scale_x = 2;
    self->scale_y = 2;
    self->origin_x = 0;
    self->origin_y = 0;
    self->char_w = 7;
    self->char_h = 13;
    self->face = 0xffc0c0c0u;
    self->text = 0xff000000u;
    self->caption_bg = 0xff000080u;
    self->caption_text = 0xffffffffu;
    self->field_bg = 0xffffffffu;
    self->highlight = 0xff000080u;
    self->highlight_text = 0xffffffffu;
    self->shadow = 0xff808080u;
    self->light = 0xffffffffu;
    self->dark = 0xff000000u;
    self->draw_caption = true;
    SL_VEC_INIT(self->controls);
}
void Win16DialogRenderOptions_free(Win16DialogRenderOptions *self) {
    size_t i;
    for (i = 0; i < self->controls.size; ++i)
        Win16DialogControlState_free(&self->controls.data[i]);
    SL_VEC_FREE(self->controls);
}

/* ---- sorted vector maps (std::map / std::set replacements) ---- */
/* VAL_INIT / VAL_FREE are statements operating on `v` (Val *). */
#define DEFINE_INT_MAP(Name, Key, Val, VAL_INIT, VAL_FREE)                     \
    typedef struct { Key key; Val value; } Name##Entry;                        \
    typedef struct { Name##Entry *data; size_t size, cap; } Name;              \
    SL_MAYBE_UNUSED static inline void Name##_init(Name *m) { SL_VEC_INIT(*m); }               \
    SL_MAYBE_UNUSED static inline size_t Name##_lower(const Name *m, Key key, bool *found) {   \
        size_t lo = 0, hi = m->size;                                           \
        while (lo < hi) {                                                      \
            size_t mid = lo + (hi - lo) / 2;                                   \
            if (m->data[mid].key < key) lo = mid + 1; else hi = mid;           \
        }                                                                      \
        *found = lo < m->size && m->data[lo].key == key;                       \
        return lo;                                                             \
    }                                                                          \
    SL_MAYBE_UNUSED static inline Val *Name##_find(Name *m, Key key) {                         \
        bool found; size_t at = Name##_lower(m, key, &found);                  \
        return found ? &m->data[at].value : NULL;                              \
    }                                                                          \
    SL_MAYBE_UNUSED static inline Val *Name##_get_or_insert(Name *m, Key key) {                \
        bool found; size_t at = Name##_lower(m, key, &found);                  \
        Val *v;                                                                \
        if (found) return &m->data[at].value;                                  \
        SL_VEC_RESERVE(*m, m->size + 1);                                       \
        if (at < m->size)                                                      \
            memmove(m->data + at + 1, m->data + at,                            \
                    (m->size - at) * sizeof *m->data);                         \
        m->size++;                                                             \
        m->data[at].key = key;                                                 \
        v = &m->data[at].value;                                                \
        VAL_INIT;                                                              \
        return v;                                                              \
    }                                                                          \
    SL_MAYBE_UNUSED static inline void Name##_erase_at(Name *m, size_t at) {                   \
        Val *v = &m->data[at].value;                                           \
        VAL_FREE;                                                              \
        SL_VEC_ERASE(*m, at);                                                  \
    }                                                                          \
    SL_MAYBE_UNUSED static inline bool Name##_erase(Name *m, Key key) {                        \
        bool found; size_t at = Name##_lower(m, key, &found);                  \
        if (!found) return false;                                              \
        Name##_erase_at(m, at);                                                \
        return true;                                                           \
    }                                                                          \
    SL_MAYBE_UNUSED static inline void Name##_clear(Name *m) {                                 \
        while (m->size) Name##_erase_at(m, m->size - 1);                       \
    }                                                                          \
    SL_MAYBE_UNUSED static inline void Name##_free(Name *m) {                                  \
        Name##_clear(m);                                                       \
        SL_VEC_FREE(*m);                                                       \
    }

#define DEFINE_STR_MAP(Name, Val, VAL_INIT, VAL_FREE)                          \
    typedef struct { SlString key; Val value; } Name##Entry;                   \
    typedef struct { Name##Entry *data; size_t size, cap; } Name;              \
    SL_MAYBE_UNUSED static inline void Name##_init(Name *m) { SL_VEC_INIT(*m); }               \
    SL_MAYBE_UNUSED static inline size_t Name##_lower(const Name *m, const char *key,          \
                               bool *found) {                                  \
        size_t lo = 0, hi = m->size;                                           \
        while (lo < hi) {                                                      \
            size_t mid = lo + (hi - lo) / 2;                                   \
            if (strcmp(sl_string_cstr(&m->data[mid].key), key) < 0)            \
                lo = mid + 1;                                                  \
            else                                                               \
                hi = mid;                                                      \
        }                                                                      \
        *found = lo < m->size &&                                               \
                 strcmp(sl_string_cstr(&m->data[lo].key), key) == 0;           \
        return lo;                                                             \
    }                                                                          \
    SL_MAYBE_UNUSED static inline Val *Name##_find(Name *m, const char *key) {                 \
        bool found; size_t at = Name##_lower(m, key, &found);                  \
        return found ? &m->data[at].value : NULL;                              \
    }                                                                          \
    SL_MAYBE_UNUSED static inline Val *Name##_get_or_insert(Name *m, const char *key) {        \
        bool found; size_t at = Name##_lower(m, key, &found);                  \
        Val *v;                                                                \
        if (found) return &m->data[at].value;                                  \
        SL_VEC_RESERVE(*m, m->size + 1);                                       \
        if (at < m->size)                                                      \
            memmove(m->data + at + 1, m->data + at,                            \
                    (m->size - at) * sizeof *m->data);                         \
        m->size++;                                                             \
        sl_string_init(&m->data[at].key);                                      \
        sl_string_assign(&m->data[at].key, key);                               \
        v = &m->data[at].value;                                                \
        VAL_INIT;                                                              \
        return v;                                                              \
    }                                                                          \
    SL_MAYBE_UNUSED static inline void Name##_erase_at(Name *m, size_t at) {                   \
        Val *v = &m->data[at].value;                                           \
        VAL_FREE;                                                              \
        sl_string_free(&m->data[at].key);                                      \
        SL_VEC_ERASE(*m, at);                                                  \
    }                                                                          \
    SL_MAYBE_UNUSED static inline bool Name##_erase(Name *m, const char *key) {                \
        bool found; size_t at = Name##_lower(m, key, &found);                  \
        if (!found) return false;                                              \
        Name##_erase_at(m, at);                                                \
        return true;                                                           \
    }                                                                          \
    SL_MAYBE_UNUSED static inline void Name##_clear(Name *m) {                                 \
        while (m->size) Name##_erase_at(m, m->size - 1);                       \
    }                                                                          \
    SL_MAYBE_UNUSED static inline void Name##_free(Name *m) {                                  \
        Name##_clear(m);                                                       \
        SL_VEC_FREE(*m);                                                       \
    }

#define DEFINE_PAIR_MAP(Name, K1, K2, Val, VAL_INIT, VAL_FREE)                 \
    typedef struct { K1 first; K2 second; } Name##Key;                         \
    typedef struct { Name##Key key; Val value; } Name##Entry;                  \
    typedef struct { Name##Entry *data; size_t size, cap; } Name;              \
    SL_MAYBE_UNUSED static inline void Name##_init(Name *m) { SL_VEC_INIT(*m); }               \
    SL_MAYBE_UNUSED static inline int Name##_cmp(Name##Key a, Name##Key b) {                   \
        if (a.first != b.first) return a.first < b.first ? -1 : 1;             \
        if (a.second != b.second) return a.second < b.second ? -1 : 1;         \
        return 0;                                                              \
    }                                                                          \
    SL_MAYBE_UNUSED static inline size_t Name##_lower(const Name *m, Name##Key key,            \
                               bool *found) {                                  \
        size_t lo = 0, hi = m->size;                                           \
        while (lo < hi) {                                                      \
            size_t mid = lo + (hi - lo) / 2;                                   \
            if (Name##_cmp(m->data[mid].key, key) < 0)                         \
                lo = mid + 1;                                                  \
            else                                                               \
                hi = mid;                                                      \
        }                                                                      \
        *found = lo < m->size && Name##_cmp(m->data[lo].key, key) == 0;        \
        return lo;                                                             \
    }                                                                          \
    SL_MAYBE_UNUSED static inline Val *Name##_find(Name *m, K1 first, K2 second) {             \
        Name##Key key; bool found; size_t at;                                  \
        key.first = first; key.second = second;                                \
        at = Name##_lower(m, key, &found);                                     \
        return found ? &m->data[at].value : NULL;                              \
    }                                                                          \
    SL_MAYBE_UNUSED static inline Val *Name##_get_or_insert(Name *m, K1 first, K2 second) {    \
        Name##Key key; bool found; size_t at; Val *v;                          \
        key.first = first; key.second = second;                                \
        at = Name##_lower(m, key, &found);                                     \
        if (found) return &m->data[at].value;                                  \
        SL_VEC_RESERVE(*m, m->size + 1);                                       \
        if (at < m->size)                                                      \
            memmove(m->data + at + 1, m->data + at,                            \
                    (m->size - at) * sizeof *m->data);                         \
        m->size++;                                                             \
        m->data[at].key = key;                                                 \
        v = &m->data[at].value;                                                \
        VAL_INIT;                                                              \
        return v;                                                              \
    }                                                                          \
    SL_MAYBE_UNUSED static inline void Name##_erase_at(Name *m, size_t at) {                   \
        Val *v = &m->data[at].value;                                           \
        VAL_FREE;                                                              \
        SL_VEC_ERASE(*m, at);                                                  \
    }                                                                          \
    SL_MAYBE_UNUSED static inline bool Name##_erase(Name *m, K1 first, K2 second) {            \
        Name##Key key; bool found; size_t at;                                  \
        key.first = first; key.second = second;                                \
        at = Name##_lower(m, key, &found);                                     \
        if (!found) return false;                                              \
        Name##_erase_at(m, at);                                                \
        return true;                                                           \
    }                                                                          \
    SL_MAYBE_UNUSED static inline void Name##_clear(Name *m) {                                 \
        while (m->size) Name##_erase_at(m, m->size - 1);                       \
    }                                                                          \
    SL_MAYBE_UNUSED static inline void Name##_free(Name *m) {                                  \
        Name##_clear(m);                                                       \
        SL_VEC_FREE(*m);                                                       \
    }

/* Sorted set of pointer/integer values (std::set replacement). */
#define DEFINE_SET(Name, Elem)                                                 \
    typedef struct { Elem *data; size_t size, cap; } Name;                     \
    SL_MAYBE_UNUSED static inline void Name##_init(Name *m) { SL_VEC_INIT(*m); }               \
    SL_MAYBE_UNUSED static inline bool Name##_contains(const Name *m, Elem e) {                \
        size_t i;                                                              \
        for (i = 0; i < m->size; ++i) if (m->data[i] == e) return true;        \
        return false;                                                          \
    }                                                                          \
    SL_MAYBE_UNUSED static inline void Name##_insert(Name *m, Elem e) {                        \
        if (!Name##_contains(m, e)) SL_VEC_PUSH(*m, e);                        \
    }                                                                          \
    SL_MAYBE_UNUSED static inline bool Name##_erase(Name *m, Elem e) {                         \
        size_t i;                                                              \
        for (i = 0; i < m->size; ++i)                                          \
            if (m->data[i] == e) { SL_VEC_ERASE(*m, i); return true; }         \
        return false;                                                          \
    }                                                                          \
    SL_MAYBE_UNUSED static inline void Name##_clear(Name *m) { SL_VEC_CLEAR(*m); }             \
    SL_MAYBE_UNUSED static inline void Name##_free(Name *m) { SL_VEC_FREE(*m); }

/* Reference-counted surface (std::shared_ptr<Win16Surface>). */
static void surface_retain(Win16Surface *s) {
    if (s) s->ref_count_++;
}
static void surface_release(Win16Surface *s) {
    if (s && --s->ref_count_ <= 0) {
        Win16Surface_free(s);
        free(s);
    }
}
static void surface_assign(Win16Surface **dst, Win16Surface *src) {
    surface_retain(src);
    surface_release(*dst);
    *dst = src;
}
/* Take over an owned reference (e.g. make_surface's ref_count=1)
 * without retaining: surface_assign would leak the caller's ref. */
static void surface_assign_owned(Win16Surface **dst, Win16Surface *src) {
    surface_release(*dst);
    *dst = src;
}

/* std::optional<DWord> replacement. */
typedef struct { bool has; DWord value; } OptDWord;
static OptDWord opt_dword(DWord v) { OptDWord o; o.has = true; o.value = v; return o; }
static OptDWord opt_none(void) { OptDWord o; o.has = false; o.value = 0; return o; }

/* ---- internal state types ---- */
typedef struct {
    SlBytes data;  /* at least 1 byte storage */
    DWord size;
    Word flags;
    int locks, page_locks, wires;
    bool global, discarded;
} Block;
static void block_init(Block *b) {
    sl_bytes_init(&b->data);
    b->size = 0;
    b->flags = 0;
    b->locks = b->page_locks = b->wires = 0;
    b->global = true;
    b->discarded = false;
}
static void block_free(Block *b) { sl_bytes_free(&b->data); }

DEFINE_STR_MAP(PropMap, Handle, *v = 0, (void)v)
DEFINE_INT_MAP(LongMap, int, Win16_Long, *v = 0, (void)v)
DEFINE_INT_MAP(WordMap, int, Word, *v = 0, (void)v)
DEFINE_INT_MAP(IntMap, int, int, *v = 0, (void)v)

typedef struct {
    SlString class_name, title;
    Win16_Long style;
    Win16Rect rect;
    Hwnd parent;
    Hmenu menu, sys_menu;
    Hinstance instance;
    WndProc proc;
    Hbrush background;
    bool visible, iconic, zoomed;
    bool invalid, erase, menu_bar_drawn;
    Win16Rect invalid_rect;
    Win16Surface *surface;  /* owned reference */
    PropMap props;
    LongMap longs;
    WordMap class_words;
    IntMap scroll_pos, scroll_lo, scroll_hi;
} Window;
static void window_init(Window *w) {
    memset(w, 0, sizeof *w);
    sl_string_init(&w->class_name);
    sl_string_init(&w->title);
    PropMap_init(&w->props);
    LongMap_init(&w->longs);
    WordMap_init(&w->class_words);
    IntMap_init(&w->scroll_pos);
    IntMap_init(&w->scroll_lo);
    IntMap_init(&w->scroll_hi);
}
static void window_free(Window *w) {
    sl_string_free(&w->class_name);
    sl_string_free(&w->title);
    surface_release(w->surface);
    w->surface = NULL;
    PropMap_free(&w->props);
    LongMap_free(&w->longs);
    WordMap_free(&w->class_words);
    IntMap_free(&w->scroll_pos);
    IntMap_free(&w->scroll_lo);
    IntMap_free(&w->scroll_hi);
}

typedef struct {
    Word flags, id;
    SlString text;
    bool checked, disabled;
} MenuItem;
static void menu_item_init(MenuItem *it) {
    it->flags = 0;
    it->id = 0;
    sl_string_init(&it->text);
    it->checked = false;
    it->disabled = false;
}
static void menu_item_free(MenuItem *it) { sl_string_free(&it->text); }
typedef struct {
    MenuItem *data;
    size_t size, cap;
} MenuItemVec;
static void menu_item_vec_free(MenuItemVec *vec) {
    size_t i;
    for (i = 0; i < vec->size; ++i) menu_item_free(&vec->data[i]);
    SL_VEC_FREE(*vec);
}
typedef struct {
    bool popup;
    MenuItemVec items;
} Menu;
static void menu_init(Menu *m) {
    m->popup = false;
    SL_VEC_INIT(m->items);
}
static void menu_free(Menu *m) { menu_item_vec_free(&m->items); }

typedef struct {
    SlString kind, name;
    DWord color;
    int a, b, c, d, e;
    Win16Rect rect;
    Win16Surface *surface;          /* bitmap, owned reference */
    Win16PaletteEntryVec palette;   /* palette */
    bool unrealized;
} GdiObj;
static void gdi_init(GdiObj *o) {
    memset(o, 0, sizeof *o);
    sl_string_init(&o->kind);
    sl_string_init(&o->name);
    SL_VEC_INIT(o->palette);
}
static void gdi_free(GdiObj *o) {
    sl_string_free(&o->kind);
    sl_string_free(&o->name);
    surface_release(o->surface);
    o->surface = NULL;
    SL_VEC_FREE(o->palette);
}

DEFINE_STR_MAP(SelectedMap, Hgdi, *v = 0, (void)v)
typedef struct {
    DWord bk_color, text_color;
    int bk_mode, map_mode;          /* OPAQUE, MM_TEXT */
    Word text_align;
    Win16Point pos;
    Win16Rect clip;
    Hrgn clip_rgn;
    SelectedMap selected;
    Hpalette palette;
    bool palette_background;
    Win16PaletteEntryVec realized_palette;
    Word system_palette_use;        /* SYSPAL_STATIC */
    DWord mapper_flags;
} DcState;
static void dc_state_init(DcState *s) {
    memset(s, 0, sizeof *s);
    s->bk_color = 0xffffff;
    s->text_color = 0;
    s->bk_mode = 2;
    s->map_mode = 1;
    s->clip.left = 0;
    s->clip.top = 0;
    s->clip.right = 32767;
    s->clip.bottom = 32767;
    SelectedMap_init(&s->selected);
    SL_VEC_INIT(s->realized_palette);
    s->system_palette_use = 1;
}
static void dc_state_free(DcState *s) {
    SelectedMap_free(&s->selected);
    SL_VEC_FREE(s->realized_palette);
}
static void dc_state_assign(DcState *dst, const DcState *src) {
    size_t i;
    if (dst == src) return;
    SelectedMap_clear(&dst->selected);
    for (i = 0; i < src->selected.size; ++i)
        *SelectedMap_get_or_insert(
            &dst->selected,
            sl_string_cstr(&src->selected.data[i].key)) =
            src->selected.data[i].value;
    palette_vec_assign(&dst->realized_palette, &src->realized_palette);
    dst->bk_color = src->bk_color;
    dst->text_color = src->text_color;
    dst->bk_mode = src->bk_mode;
    dst->map_mode = src->map_mode;
    dst->text_align = src->text_align;
    dst->pos = src->pos;
    dst->clip = src->clip;
    dst->clip_rgn = src->clip_rgn;
    dst->palette = src->palette;
    dst->palette_background = src->palette_background;
    dst->system_palette_use = src->system_palette_use;
    dst->mapper_flags = src->mapper_flags;
}
typedef struct {
    DcState *data;
    size_t size, cap;
} DcStateVec;
typedef struct {
    Hwnd window;
    bool memory;
    Win16Surface *surface;  /* owned reference */
    /* Memory DCs get a fresh 1x1 default bitmap (make_dc); the DC
     * owns it and dc_free deletes it (hunt 4: it used to leak one
     * GDI object + surface per CreateCompatibleDC/DeleteDC cycle).
     * 0 for window DCs and stack dummies. */
    Hbitmap default_bitmap;
    DcState cur;
    DcStateVec saved;
} Dc;
static void dc_init(Dc *d) {
    d->window = 0;
    d->memory = false;
    d->surface = NULL;
    d->default_bitmap = 0;
    dc_state_init(&d->cur);
    SL_VEC_INIT(d->saved);
}
/* Defined after the state maps (needs GdiMap/DcMap). */
static void dc_release_default_bitmap(Dc *d);
static void dc_free(Dc *d) {
    size_t i;
    dc_release_default_bitmap(d);
    surface_release(d->surface);
    d->surface = NULL;
    dc_state_free(&d->cur);
    for (i = 0; i < d->saved.size; ++i) dc_state_free(&d->saved.data[i]);
    SL_VEC_FREE(d->saved);
}

typedef struct {
    Word elapse_ms;
    TimerProc proc;
    uint64_t next_due;
} ShimTimer;
static void shim_timer_init(ShimTimer *t) { memset(t, 0, sizeof *t); }

typedef struct {
    SlString text;
    ShimStringVec items;
    int cursel, check;
} DlgItemState;
static void dlg_item_state_init(DlgItemState *s) {
    sl_string_init(&s->text);
    SL_VEC_INIT(s->items);
    s->cursel = -1;
    s->check = 0;
}
static void dlg_item_state_free(DlgItemState *s) {
    sl_string_free(&s->text);
    ShimStringVec_free(&s->items);
}

typedef struct {
    SlString section, key, value;
} ProfileEntry;
static void profile_entry_free(ProfileEntry *e) {
    sl_string_free(&e->section);
    sl_string_free(&e->key);
    sl_string_free(&e->value);
}
typedef struct {
    ProfileEntry *data;
    size_t size, cap;
} ProfileVec;

typedef struct {
    Word vk, cmd;
    bool ctrl, alt, shift;
    bool virtkey;  /* FVIRTKEY; false = ASCII character entry */
} AccelEntry;
typedef struct {
    AccelEntry *data;
    size_t size, cap;
} AccelEntryVec;

typedef struct {
    int queue_bytes;
    Win16VoiceNoteVec notes;
} Voice;
static void voice_init(Voice *v) {
    v->queue_bytes = 0;
    SL_VEC_INIT(v->notes);
}
static void voice_free(Voice *v) { SL_VEC_FREE(v->notes); }

static Win16PaletteEntryVec default_system_palette(void) {
    Win16PaletteEntryVec pal;
    static const Win16PaletteEntry std20[10] = {
        {0,0,0,0},{128,0,0,0},{0,128,0,0},{128,128,0,0},{0,0,128,0},
        {128,0,128,0},{0,128,128,0},{192,192,192,0},{192,220,192,0},
        {166,202,240,0}};
    int i;
    SL_VEC_INIT(pal);
    SL_VEC_RESIZE(pal, 256);
    for (i = 0; i < 10; ++i) {
        pal.data[i] = std20[i];
        pal.data[246 + i] = std20[9 - i];
    }
    for (i = 10; i < 246; ++i) {
        unsigned char v = (unsigned char)(i - 10);
        pal.data[i].r = v;
        pal.data[i].g = v;
        pal.data[i].b = v;
        pal.data[i].flags = 0;
    }
    return pal;
}

DEFINE_INT_MAP(BlockMap, Handle, Block, block_init(v), block_free(v))
DEFINE_INT_MAP(FileMap, Hfile, FILE *, *v = NULL, (void)v)
DEFINE_INT_MAP(WindowMap, Hwnd, Window, window_init(v), window_free(v))
DEFINE_STR_MAP(ClassMap, Win16WndClass, Win16WndClass_init(v), (void)v)
DEFINE_INT_MAP(MenuMap, Hmenu, Menu, menu_init(v), menu_free(v))
DEFINE_INT_MAP(GdiMap, Hgdi, GdiObj, gdi_init(v), gdi_free(v))
DEFINE_INT_MAP(DcMap, Hdc, Dc, dc_init(v), dc_free(v))
DEFINE_INT_MAP(ModuleMap, Hinstance, SlString, sl_string_init(v),
               sl_string_free(v))
DEFINE_STR_MAP(ProcMap, ProcPtr, *v = NULL, (void)v)
DEFINE_SET(ProcInstanceSet, ProcPtr)
DEFINE_STR_MAP(ResourceMap, Handle, *v = 0, (void)v)
DEFINE_STR_MAP(RegisteredMsgMap, Word, *v = 0, (void)v)
DEFINE_PAIR_MAP(DlgItemStateMap, Hwnd, int, DlgItemState,
                dlg_item_state_init(v), dlg_item_state_free(v))
DEFINE_PAIR_MAP(DlgItemMap, Hwnd, int, Hwnd, *v = 0, (void)v)
DEFINE_INT_MAP(DialogResultMap, Hwnd, int, *v = 0, (void)v)
DEFINE_SET(DialogEndedSet, Hwnd)
DEFINE_PAIR_MAP(TimerMap, Hwnd, Word, ShimTimer, shim_timer_init(v),
                (void)v)
DEFINE_INT_MAP(StockMap, int, Hgdi, *v = 0, (void)v)
DEFINE_INT_MAP(AcceleratorMap, Haccel, AccelEntryVec, SL_VEC_INIT(*v),
               SL_VEC_FREE(*v))
DEFINE_STR_MAP(FontResourceMap, int, *v = 0, (void)v)
DEFINE_INT_MAP(SysColorMap, int, DWord, *v = 0, (void)v)
DEFINE_INT_MAP(KeyMap, int, bool, *v = false, (void)v)
DEFINE_STR_MAP(CountMap, uint64_t, *v = 0, (void)v)
DEFINE_INT_MAP(SegmentLockMap, Handle, int, *v = 0, (void)v)
DEFINE_INT_MAP(VoiceMap, int, Voice, voice_init(v), voice_free(v))
DEFINE_STR_MAP(DialogTemplateMap, Win16DialogTemplate,
               Win16DialogTemplate_init(v), Win16DialogTemplate_free(v))

typedef struct {
    Hwnd *data;
    size_t size, cap;
} HwndVec;
typedef struct {
    Win16Msg *data;
    size_t size, cap;
} MsgVec;
typedef struct {
    Hglobal *data;
    size_t size, cap;
} HglobalVec;

static uint64_t real_now_ms(void) {
#if defined(CLOCK_MONOTONIC) && !defined(_WIN32)
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
#else
    /* Windows fallback: CRT _ftime (wall clock; the monotonic
     * guarantee of steady_clock is not reproduced here -- a
     * backend can inject its own clock via shim_set_clock).
     * timespec_get is not used: MinGW hides it under strict
     * -std=c17. */
    struct _timeb tb;
    _ftime(&tb);
    return (uint64_t)tb.time * 1000u + (uint64_t)tb.millitm;
#endif
}

typedef struct {
    Handle next_handle;
    BlockMap blocks;
    FileMap files;
    Hfile next_file;
    WindowMap windows;
    HwndVec z_order;  /* back = topmost */
    ClassMap classes;
    MenuMap menus;
    GdiMap gdi;
    DcMap dcs;
    ModuleMap modules;
    ProcMap procs;
    ProcInstanceSet proc_instances;
    ProfileVec profile;
    SlString profile_path;
    SlString file_root;
    ResourceMap resources;
    RegisteredMsgMap registered_msgs;
    DlgItemStateMap dlg_items_state;
    DlgItemMap dlg_items;
    DialogResultMap dialog_result;
    DialogEndedSet dialog_ended;
    TimerMap timers;
    StockMap stock;
    AcceleratorMap accelerators;
    FontResourceMap font_resources;
    SysColorMap sys_color_overrides;
    Win16PaletteEntryVec system_palette;
    MsgVec queue;
    KeyMap keys;
    CountMap counts;
    ShimLogHandler logger;
    Hwnd focus, capture, top_window, desktop;
    Hcursor cursor;
    Win16Point cursor_pos;
    bool mouse_swapped, quit;
    int quit_code;
    int screen_w, screen_h;
    SlString exe_path;
    SlString windows_dir;
    uint64_t start_ms;
    ShimClockHandler clock_fn;
    bool manual_clock;
    uint64_t manual_ms;
    int popup_choice;
    Hmenu last_popup;
    SlString last_message_box, last_help_file, last_fatal_msg;
    int last_fatal_code;
    Hinstance init_app_instance;
    SegmentLockMap segment_locks;
    HglobalVec lru_order;
    /* Legacy SOUND driver state. */
    bool sound_open, sound_playing;
    VoiceMap voices;
    ShimMessageBoxHandler msgbox_handler;
    ShimBeepHandler beep_handler;
    ShimHelpHandler help_handler;
    ShimFatalHandler fatal_handler;
    ShimSoundHandler sound_handler;
    /* Session 5 input/dialog state. */
    KeyMap key_toggles;
    DialogTemplateMap dialog_templates;
    Word sound_blaster_message;
    bool help_mode;
    ShimGameInputHandler game_input_handler;
} State;

static void state_init(State *s) {
    memset(s, 0, sizeof *s);
    s->next_handle = 1;
    BlockMap_init(&s->blocks);
    FileMap_init(&s->files);
    s->next_file = 3;
    WindowMap_init(&s->windows);
    SL_VEC_INIT(s->z_order);
    ClassMap_init(&s->classes);
    MenuMap_init(&s->menus);
    GdiMap_init(&s->gdi);
    DcMap_init(&s->dcs);
    ModuleMap_init(&s->modules);
    ProcMap_init(&s->procs);
    ProcInstanceSet_init(&s->proc_instances);
    SL_VEC_INIT(s->profile);
    sl_string_init(&s->profile_path);
    sl_string_init(&s->file_root);
    ResourceMap_init(&s->resources);
    RegisteredMsgMap_init(&s->registered_msgs);
    DlgItemStateMap_init(&s->dlg_items_state);
    DlgItemMap_init(&s->dlg_items);
    DialogResultMap_init(&s->dialog_result);
    DialogEndedSet_init(&s->dialog_ended);
    TimerMap_init(&s->timers);
    StockMap_init(&s->stock);
    AcceleratorMap_init(&s->accelerators);
    FontResourceMap_init(&s->font_resources);
    SysColorMap_init(&s->sys_color_overrides);
    s->system_palette = default_system_palette();
    SL_VEC_INIT(s->queue);
    KeyMap_init(&s->keys);
    CountMap_init(&s->counts);
    s->screen_w = 1024;
    s->screen_h = 768;
    sl_string_init(&s->exe_path);
    sl_string_assign(&s->exe_path, "SIMLIFEW.EXE");
    sl_string_init(&s->windows_dir);
    sl_string_assign(&s->windows_dir, ".");
    s->start_ms = real_now_ms();
    s->popup_choice = -1;
    sl_string_init(&s->last_message_box);
    sl_string_init(&s->last_help_file);
    sl_string_init(&s->last_fatal_msg);
    s->last_fatal_code = -1;
    SegmentLockMap_init(&s->segment_locks);
    SL_VEC_INIT(s->lru_order);
    VoiceMap_init(&s->voices);
    KeyMap_init(&s->key_toggles);
    DialogTemplateMap_init(&s->dialog_templates);
}
static void state_free(State *s) {
    size_t i;
    BlockMap_free(&s->blocks);
    FileMap_free(&s->files);  /* FILEs closed by shim_reset first */
    WindowMap_free(&s->windows);
    SL_VEC_FREE(s->z_order);
    ClassMap_free(&s->classes);
    MenuMap_free(&s->menus);
    GdiMap_free(&s->gdi);
    DcMap_free(&s->dcs);
    ModuleMap_free(&s->modules);
    ProcMap_free(&s->procs);
    ProcInstanceSet_free(&s->proc_instances);
    for (i = 0; i < s->profile.size; ++i)
        profile_entry_free(&s->profile.data[i]);
    SL_VEC_FREE(s->profile);
    sl_string_free(&s->profile_path);
    sl_string_free(&s->file_root);
    ResourceMap_free(&s->resources);
    RegisteredMsgMap_free(&s->registered_msgs);
    DlgItemStateMap_free(&s->dlg_items_state);
    DlgItemMap_free(&s->dlg_items);
    DialogResultMap_free(&s->dialog_result);
    DialogEndedSet_free(&s->dialog_ended);
    TimerMap_free(&s->timers);
    StockMap_free(&s->stock);
    AcceleratorMap_free(&s->accelerators);
    FontResourceMap_free(&s->font_resources);
    SysColorMap_free(&s->sys_color_overrides);
    SL_VEC_FREE(s->system_palette);
    SL_VEC_FREE(s->queue);
    KeyMap_free(&s->keys);
    CountMap_free(&s->counts);
    sl_string_free(&s->exe_path);
    sl_string_free(&s->windows_dir);
    sl_string_free(&s->last_message_box);
    sl_string_free(&s->last_help_file);
    sl_string_free(&s->last_fatal_msg);
    SegmentLockMap_free(&s->segment_locks);
    SL_VEC_FREE(s->lru_order);
    VoiceMap_free(&s->voices);
    KeyMap_free(&s->key_toggles);
    DialogTemplateMap_free(&s->dialog_templates);
}
static State g_state;
static bool g_state_ready = false;
static State *state(void) {
    if (!g_state_ready) {
        state_init(&g_state);
        g_state_ready = true;
    }
    return &g_state;
}
static Handle next_handle(void) { return state()->next_handle++; }

static void log_line(const char *s) {
    if (state()->logger.fn) state()->logger.fn(state()->logger.ctx, s);
}
static void log_call(const char *name) {
    (*CountMap_get_or_insert(&state()->counts, name))++;
    if (state()->logger.fn) {
        SlString line;
        sl_string_init(&line);
        sl_string_assign(&line, "win16: ");
        sl_string_append(&line, name);
        state()->logger.fn(state()->logger.ctx, sl_string_cstr(&line));
        sl_string_free(&line);
    }
}
static uint64_t now_ms(void) {
    if (state()->clock_fn.fn)
        return state()->clock_fn.fn(state()->clock_fn.ctx);
    if (state()->manual_clock) return state()->manual_ms;
    return real_now_ms() - state()->start_ms;
}
/* Caller-owned lowercased copy. */
static SlString lower_str(const char *s) {
    SlString out;
    size_t i;
    sl_string_init(&out);
    sl_string_assign(&out, s ? s : "");
    for (i = 0; i < out.size; ++i)
        out.data[i] = (char)sl_ascii_tolower((unsigned char)out.data[i]);
    return out;
}
static bool lower_eq(const char *a, const char *b) {
    SlString la = lower_str(a), lb = lower_str(b);
    bool eq = strcmp(sl_string_cstr(&la), sl_string_cstr(&lb)) == 0;
    sl_string_free(&la);
    sl_string_free(&lb);
    return eq;
}
static Word copy_str(char *buf, Word size, const SlString *s) {
    size_t n = sl_min_sz(s->size, size ? (size_t)size - 1 : 0);
    if (buf && size > 0) {
        memcpy(buf, sl_string_cstr(s), n);  /* no zero padding */
        buf[n] = 0;
    }
    return (Word)n;
}
static int copy_str_int(char *buf, int size, const SlString *s) {
    size_t n = sl_min_sz(s->size, size > 0 ? (size_t)size - 1 : 0);
    if (buf && size > 0) {
        memcpy(buf, sl_string_cstr(s), n);
        buf[n] = 0;
    }
    return (int)n;
}
static int copy_cstr_int(char *buf, int size, const char *s) {
    SlString tmp;
    int n;
    sl_string_init(&tmp);
    sl_string_assign(&tmp, s ? s : "");
    n = copy_str_int(buf, size, &tmp);
    sl_string_free(&tmp);
    return n;
}

/* --- surfaces / drawing primitives --- */
static Win16Surface *make_surface(int w, int h, DWord fill) {
    Win16Surface *s = (Win16Surface *)sl_malloc(sizeof *s);
    size_t i, count;
    Win16Surface_init(s);
    s->ref_count_ = 1;
    s->width = sl_max_i(0, w);
    s->height = sl_max_i(0, h);
    count = (size_t)s->width * (size_t)s->height;
    SL_VEC_RESIZE(s->pixels, count);
    for (i = 0; i < count; ++i) s->pixels.data[i] = fill;
    return s;
}
static void resize_surface(Win16Surface *s, int w, int h, DWord fill) {
    Win16PixelVec next;
    int x, y;
    size_t i, count;
    if (!s) return;
    w = sl_max_i(0, w);
    h = sl_max_i(0, h);
    SL_VEC_INIT(next);
    count = (size_t)w * (size_t)h;
    SL_VEC_RESIZE(next, count);
    for (i = 0; i < count; ++i) next.data[i] = fill;
    for (y = 0; y < sl_min_i(h, s->height); ++y)
        for (x = 0; x < sl_min_i(w, s->width); ++x)
            next.data[(size_t)y * (size_t)w + (size_t)x] =
                s->pixels.data[(size_t)y * (size_t)s->width + (size_t)x];
    s->width = w;
    s->height = h;
    SL_VEC_FREE(s->pixels);
    s->pixels = next;
}
static Window *find_window(Hwnd w) {
    return WindowMap_find(&state()->windows, w);
}
static Dc *find_dc(Hdc h) { return DcMap_find(&state()->dcs, h); }
static GdiObj *find_gdi(Hgdi h) { return GdiMap_find(&state()->gdi, h); }
static DWord sys_color(int index);
static DWord resolve_color(const Dc *dc, DWord colorref) {
    DWord tag = colorref >> 24;
    if (tag == 1) {  /* PALETTEINDEX */
        int idx = (int)(colorref & 0xff);
        const Win16PaletteEntryVec *pal = &state()->system_palette;
        if (dc && dc->cur.realized_palette.size != 0)
            pal = &dc->cur.realized_palette;
        else if (dc && dc->cur.palette) {
            GdiObj *o = find_gdi(dc->cur.palette);
            if (o && o->palette.size != 0) pal = &o->palette;
        }
        if (idx < (int)pal->size) {
            Win16PaletteEntry e = pal->data[idx];
            return 0xff000000u | ((DWord)e.r << 16) | ((DWord)e.g << 8) |
                   e.b;
        }
        return 0xff000000u;
    }
    return colorref_to_rgba(colorref & 0x00ffffffu);
}
/* Brush handle -> fill colour; has=false = hollow / unknown brush.
 * A small integer is a system-colour pseudo-brush (COLOR_x + 1),
 * unless it happens to be a live GDI object handle. */
static OptDWord brush_rgba(const Dc *dc, Hbrush brush) {
    GdiObj *o;
    if (brush == 0) return opt_none();
    o = find_gdi(brush);
    if (o) {
        if (!sl_string_eq(&o->kind, "brush") ||
            sl_string_eq(&o->name, "null"))
            return opt_none();
        return opt_dword(resolve_color(dc, o->color));
    }
    if (brush >= 1 && brush <= 21)
        return opt_dword(colorref_to_rgba(sys_color((int)brush - 1)));
    return opt_none();
}
static Hgdi make_gdi(const char *kind) {
    Hgdi h = next_handle();
    sl_string_assign(&GdiMap_get_or_insert(&state()->gdi, h)->kind, kind);
    return h;
}
static Hgdi stock_object(int index) {
    Hgdi *found = StockMap_find(&state()->stock, index);
    const char *kind;
    Hgdi h;
    GdiObj *o;
    if (found) return *found;
    /* WHITE_BRUSH=0 LTGRAY=1 GRAY=2 DKGRAY=3 BLACK_BRUSH=4 NULL_BRUSH=5
     * WHITE_PEN=6 BLACK_PEN=7 NULL_PEN=8 OEM_FIXED_FONT=10
     * ANSI_FIXED=11 ANSI_VAR=12 SYSTEM_FONT=13 DEFAULT_PALETTE=15
     * SYSTEM_FIXED_FONT=16 */
    kind = index <= 5 ? "brush" : index <= 8 ? "pen"
           : index == 15 ? "palette" : "font";
    h = make_gdi(kind);
    o = find_gdi(h);
    switch (index) {
        case 0: o->color = 0xffffff; break;
        case 1: o->color = 0xc0c0c0; break;
        case 2: o->color = 0x808080; break;
        case 3: o->color = 0x404040; break;
        case 4: o->color = 0x000000; break;
        case 5: sl_string_assign(&o->name, "null"); break;
        case 6: o->color = 0xffffff; o->b = 1; break;
        case 7: o->color = 0x000000; o->b = 1; break;
        case 8: sl_string_assign(&o->name, "null"); break;
        case 15: palette_vec_assign(&o->palette,
                                    &state()->system_palette); break;
        default:
            o->a = 16; o->b = 8; o->c = 400;
            sl_string_assign(&o->name, "System");
            break;
    }
    *StockMap_get_or_insert(&state()->stock, index) = h;
    return h;
}
static bool is_stock(Hgdi h) {
    size_t i;
    for (i = 0; i < state()->stock.size; ++i)
        if (state()->stock.data[i].value == h) return true;
    return false;
}
static OptDWord selected_brush_rgba(const Dc *dc) {
    Hgdi *sel = SelectedMap_find((SelectedMap *)&dc->cur.selected,
                                 "brush");
    if (!sel || *sel == 0)
        return opt_dword(colorref_to_rgba(0xffffff));  /* default white */
    return brush_rgba(dc, *sel);
}
typedef struct {
    bool null_pen;
    DWord rgba;
    int width;
    int style;
} PenInfo;
static PenInfo selected_pen(const Dc *dc) {
    PenInfo p;
    Hgdi *sel;
    GdiObj *o;
    p.null_pen = false;
    p.rgba = 0xff000000;
    p.width = 1;
    p.style = 0;
    sel = SelectedMap_find((SelectedMap *)&dc->cur.selected, "pen");
    if (!sel) return p;
    o = find_gdi(*sel);
    if (!o) return p;
    p.null_pen = sl_string_eq(&o->name, "null");
    p.rgba = resolve_color(dc, o->color);
    p.width = sl_max_i(1, o->b);
    p.style = o->a;
    return p;
}
static bool dc_put_pixel(Dc *dc, int x, int y, DWord rgba) {
    Win16Rect c;
    if (!dc->surface) return false;
    c = dc->cur.clip;
    if (x < c.left || x >= c.right || y < c.top || y >= c.bottom)
        return false;
    if (x < 0 || y < 0 || x >= dc->surface->width ||
        y >= dc->surface->height)
        return false;
    dc->surface->pixels.data[(size_t)y * (size_t)dc->surface->width +
                             (size_t)x] = rgba | 0xff000000u;
    return true;
}
static void dc_fill_rect(Dc *dc, Win16Rect r, DWord rgba) {
    int x, y;
    for (y = r.top; y < r.bottom; ++y)
        for (x = r.left; x < r.right; ++x) dc_put_pixel(dc, x, y, rgba);
}
static void sync_dc_surface(Dc *dc) {
    Hgdi *sel;
    GdiObj *o;
    if (!dc->memory) return;
    sel = SelectedMap_find(&dc->cur.selected, "bitmap");
    if (sel) {
        o = find_gdi(*sel);
        if (o && o->surface) surface_assign(&dc->surface, o->surface);
    }
}
/* Delete a memory DC's owned default bitmap unless the caller
 * already deleted it (absent from the map) or it is still
 * selected into a different DC.  Safe during state_free, where
 * the GDI map is freed before the DC map (find on the emptied
 * map misses). */
static void dc_release_default_bitmap(Dc *d) {
    size_t i, j;
    if (!d->default_bitmap) return;
    if (!find_gdi(d->default_bitmap)) {
        d->default_bitmap = 0;
        return;
    }
    for (i = 0; i < state()->dcs.size; ++i) {
        Dc *other = &state()->dcs.data[i].value;
        SelectedMap *sel;
        if (other == d) continue;
        sel = &other->cur.selected;
        for (j = 0; j < sel->size; ++j)
            if (sel->data[j].value == d->default_bitmap) return;
    }
    GdiMap_erase(&state()->gdi, d->default_bitmap);
    d->default_bitmap = 0;
}
static Hdc make_dc(Hwnd w, bool memory) {
    Hdc h = next_handle();
    Dc *dc = DcMap_get_or_insert(&state()->dcs, h);
    dc->window = w;
    dc->memory = memory;
    if (memory) {
        Hbitmap bmp = make_gdi("bitmap");
        GdiObj *o = find_gdi(bmp);
        o->surface = make_surface(1, 1, 0xffffffffu);  /* owned ref */
        o->a = 1;
        o->b = 1;
        dc = find_dc(h);
        dc->default_bitmap = bmp;
        *SelectedMap_get_or_insert(&dc->cur.selected, "bitmap") = bmp;
        surface_assign(&dc->surface, find_gdi(bmp)->surface);
    } else {
        Window *win = find_window(w);
        if (win) surface_assign(&dc->surface, win->surface);
    }
    /* Hunt 4: a Win16 DC starts with stock WHITE_BRUSH /
     * BLACK_PEN / SYSTEM_FONT selected.  Starting empty made
     * the first SelectObject return 0, reselecting that 0 was
     * a no-op, and DeleteObject then refused the caller's
     * brush/pen as still-selected -- leaking both on every
     * GetDC/draw/ReleaseDC cycle that followed the usual
     * save-select-restore-delete pattern.  Rendering defaults
     * already matched these stock objects (white brush, black
     * 1px pen), so preselecting them changes no pixels. */
    {
        Hgdi brush = stock_object(0);   /* WHITE_BRUSH */
        Hgdi pen = stock_object(7);     /* BLACK_PEN */
        Hgdi font = stock_object(13);   /* SYSTEM_FONT */
        dc = find_dc(h);
        *SelectedMap_get_or_insert(&dc->cur.selected, "brush") = brush;
        *SelectedMap_get_or_insert(&dc->cur.selected, "pen") = pen;
        *SelectedMap_get_or_insert(&dc->cur.selected, "font") = font;
    }
    return h;
}

/* --- memory blocks --- */
static Block *find_block(Handle h) {
    return BlockMap_find(&state()->blocks, h);
}
static Handle alloc_block(Word flags, DWord bytes, bool global) {
    Handle h = next_handle();
    Block *b = BlockMap_get_or_insert(&state()->blocks, h);
    /* Zero-initialised always (GMEM_ZEROINIT assumed): deterministic
     * divergence from Win16 uninitialised memory, safer for the port. */
    sl_bytes_resize(&b->data, bytes > 1 ? bytes : 1);
    b->size = bytes;
    b->flags = flags;
    b->global = global;
    return h;
}
static Handle realloc_block(Handle h, DWord bytes, Word flags) {
    Block *b = find_block(h);
    if (!b) return alloc_block(flags, bytes, true);
    if (bytes == 0) {  /* discard, keep the handle */
        b->size = 0;
        b->discarded = true;
        sl_bytes_resize(&b->data, 1);
        b->data.data[0] = 0;
    } else {
        sl_bytes_resize(&b->data, bytes > 1 ? bytes : 1);
        b->size = bytes;
        b->discarded = false;
    }
    b->flags = flags;
    return h;
}
static void *lock_block(Handle h) {
    Block *b = find_block(h);
    if (!b || b->discarded) return NULL;
    b->locks++;
    return b->data.data;
}
static Win16_Bool unlock_block(Handle h) {
    Block *b = find_block(h);
    if (!b || b->locks <= 0) return false;
    b->locks--;
    return b->locks > 0;
}
static Handle free_block(Handle h) {
    size_t i;
    if (h == 0) return 0;
    if (!BlockMap_erase(&state()->blocks, h)) return h;
    /* Hunt 4: GlobalLRUNewest entries for freed blocks used to
     * accumulate in lru_order for the whole session. */
    for (i = 0; i < state()->lru_order.size;) {
        if (state()->lru_order.data[i] == h)
            SL_VEC_ERASE(state()->lru_order, i);
        else
            i++;
    }
    return 0;  /* 0 = success */
}

/* --- file mapping / I/O --- */
/* DOS paths from the original ("SOUND\X.MID", upper-case 8.3 names)
 * must find files on a case-sensitive Linux filesystem and under a
 * configurable data root; on Windows the same mapping is a no-op
 * semantically.  (std::filesystem in the C++ version; dirent/stat
 * or CRT _findfirst/_stat here -- no windows.h, see file header.) */
/* UTF-8-safe via c_util wrappers (RC1: ANSI _stat mangled
 * non-ASCII paths on Windows). */
static bool path_exists(const char *path) {
    return sl_path_exists(path);
}
static bool path_is_directory(const char *path) {
    return sl_path_is_dir(path);
}
typedef struct {
    SlString name;
    bool is_dir;
} DirEntry;
typedef struct {
    DirEntry *data;
    size_t size, cap;
} DirEntryVec;
static void dir_entry_vec_free(DirEntryVec *vec) {
    size_t i;
    for (i = 0; i < vec->size; ++i) sl_string_free(&vec->data[i].name);
    SL_VEC_FREE(*vec);
}
static SlString path_join_str(const char *a, const char *b) {
    SlString out;
    size_t alen = strlen(a);
    sl_string_init(&out);
    sl_string_assign(&out, a);
    if (alen > 0 && a[alen - 1] != '/') sl_string_append(&out, "/");
    sl_string_append(&out, b);
    return out;
}
/* List one directory (names only, "." and ".." excluded, as with
 * std::filesystem::directory_iterator).  False if it cannot open. */
static bool list_directory(const char *dir, DirEntryVec *out) {
#ifdef _WIN32
    SlString pattern = path_join_str(dir, "*");
    struct _wfinddata_t info;
    wchar_t *wpattern = sl_utf8_to_wide(sl_string_cstr(&pattern));
    intptr_t handle = wpattern ? _wfindfirst(wpattern, &info) : -1;
    free(wpattern);
    sl_string_free(&pattern);
    if (handle == -1) return false;
    do {
        DirEntry entry;
        sl_string_init(&entry.name);
        if (!sl_wide_to_utf8(info.name, &entry.name) ||
            strcmp(sl_string_cstr(&entry.name), ".") == 0 ||
            strcmp(sl_string_cstr(&entry.name), "..") == 0) {
            sl_string_free(&entry.name);
            continue;
        }
        entry.is_dir = (info.attrib & _A_SUBDIR) != 0;
        SL_VEC_PUSH(*out, entry);
    } while (_wfindnext(handle, &info) == 0);
    _findclose(handle);
    return true;
#else
    DIR *d = opendir(dir);
    struct dirent *de;
    if (!d) return false;
    while ((de = readdir(d)) != NULL) {
        DirEntry entry;
        SlString full;
        if (strcmp(de->d_name, ".") == 0 ||
            strcmp(de->d_name, "..") == 0)
            continue;
        sl_string_init(&entry.name);
        sl_string_assign(&entry.name, de->d_name);
        full = path_join_str(dir, de->d_name);
        entry.is_dir = path_is_directory(sl_string_cstr(&full));
        sl_string_free(&full);
        SL_VEC_PUSH(*out, entry);
    }
    closedir(d);
    return true;
#endif
}
static SlString resolve_path(const char *path, bool for_create) {
    SlString p, full, cur;
    ShimStringVec parts;
    size_t i, start;
    sl_string_init(&p);
    if (!path || !*path) return p;
    sl_string_assign(&p, path);
    for (i = 0; i < p.size; ++i)
        if (p.data[i] == '\\') p.data[i] = '/';
    if (p.size >= 2 && p.data[1] == ':' &&
        sl_ascii_isalpha((unsigned char)p.data[0])) {
        /* strip DOS drive; remainder is root-relative */
        memmove(p.data, p.data + 2, p.size - 1);
        p.size -= 2;
    }
    if (p.size > 0 && p.data[0] == '/') {
        /* Absolute host path: honour it as-is when no data root is
         * set or it exists; with a root set, a leading slash is the
         * DOS root-relative form and maps under the root. */
        if (sl_string_empty(&state()->file_root) ||
            path_exists(sl_string_cstr(&p)))
            return p;
        while (p.size > 0 && p.data[0] == '/') {
            memmove(p.data, p.data + 1, p.size);
            p.size--;
        }
    }
    if (sl_string_empty(&state()->file_root)) {
        sl_string_init(&full);
        sl_string_assign(&full, sl_string_cstr(&p));
    } else {
        full = path_join_str(sl_string_cstr(&state()->file_root),
                             sl_string_cstr(&p));
    }
    if (path_exists(sl_string_cstr(&full))) {
        sl_string_free(&p);
        return full;
    }
    /* Case-insensitive component walk from the root (or cwd). */
    sl_string_init(&cur);
    sl_string_assign(&cur, sl_string_empty(&state()->file_root)
                               ? "."
                               : sl_string_cstr(&state()->file_root));
    SL_VEC_INIT(parts);
    start = 0;
    for (i = 0; i <= p.size; ++i) {
        if (i == p.size || p.data[i] == '/') {
            if (i > start) {
                SlString part;
                sl_string_init(&part);
                sl_string_assign_n(&part, p.data + start, i - start);
                SL_VEC_PUSH(parts, part);
            }
            start = i + 1;
        }
    }
    sl_string_free(&p);
    for (i = 0; i < parts.size; ++i) {
        const char *part = sl_string_cstr(&parts.data[i]);
        SlString exact;
        bool found = false;
        if (strcmp(part, ".") == 0) continue;
        if (strcmp(part, "..") == 0) {
            SlString next = path_join_str(sl_string_cstr(&cur), "..");
            sl_string_free(&cur);
            cur = next;
            continue;
        }
        exact = path_join_str(sl_string_cstr(&cur), part);
        if (path_exists(sl_string_cstr(&exact))) {
            sl_string_free(&cur);
            cur = exact;
            continue;
        }
        sl_string_free(&exact);
        if (path_is_directory(sl_string_cstr(&cur))) {
            DirEntryVec entries;
            size_t j;
            SL_VEC_INIT(entries);
            if (list_directory(sl_string_cstr(&cur), &entries)) {
                for (j = 0; j < entries.size; ++j) {
                    if (lower_eq(sl_string_cstr(&entries.data[j].name),
                                 part)) {
                        SlString next = path_join_str(
                            sl_string_cstr(&cur),
                            sl_string_cstr(&entries.data[j].name));
                        sl_string_free(&cur);
                        cur = next;
                        found = true;
                        break;
                    }
                }
            }
            dir_entry_vec_free(&entries);
        }
        if (!found) {
            ShimStringVec_free(&parts);
            if (for_create && i + 1 == parts.size) {
                /* new file: keep caller's spelling */
                SlString next =
                    path_join_str(sl_string_cstr(&cur), part);
                sl_string_free(&cur);
                sl_string_free(&full);
                return next;
            }
            sl_string_free(&cur);
            return full;  /* let fopen report the failure */
        }
    }
    ShimStringVec_free(&parts);
    sl_string_free(&full);
    return cur;
}
static Hfile file_open(const char *path, int mode, bool create) {
    bool want_create;
    SlString mapped;
    const char *m;
    FILE *f;
    Hfile h;
    if (!path) return -1;
    /* Win16 _lopen modes: access 0 read / 1 write / 2 read-write,
     * OF_CREATE 0x1000, OF_EXIST 0x4000; sharing bits ignored. */
    want_create = create || (mode & 0x1000) != 0;
    mapped = resolve_path(path, want_create);
    if (sl_string_empty(&mapped)) {
        sl_string_free(&mapped);
        return -1;
    }
    if (mode & 0x4000) {  /* OF_EXIST: probe only */
        FILE *probe = sl_fopen(sl_string_cstr(&mapped), "rb");
        if (!probe) {
            sl_string_free(&mapped);
            return -1;
        }
        fclose(probe);
        /* fall through and open for real (documented divergence:
         * Win16 returns a handle that must still be closed) */
    }
    m = want_create ? "w+b" : (mode & 3) == 0 ? "rb"
        : (mode & 3) == 1 ? "wb" : "r+b";
    f = sl_fopen(sl_string_cstr(&mapped), m);
    sl_string_free(&mapped);
    if (!f) return -1;
    h = state()->next_file++;
    *FileMap_get_or_insert(&state()->files, h) = f;
    return h;
}
static FILE *find_file(Hfile h) {
    FILE **found = FileMap_find(&state()->files, h);
    return found ? *found : NULL;
}

/* --- profile INI --- */
static ProfileEntry *find_profile(const char *app, const char *key) {
    size_t i;
    for (i = 0; i < state()->profile.size; ++i) {
        ProfileEntry *e = &state()->profile.data[i];
        if (lower_eq(sl_string_cstr(&e->section), app ? app : "") &&
            lower_eq(sl_string_cstr(&e->key), key ? key : ""))
            return e;
    }
    return NULL;
}
/* Caller-owned trimmed copy of s[0..n). */
static SlString trim_n(const char *s, size_t n) {
    SlString out;
    size_t a = 0, b = n;
    sl_string_init(&out);
    while (a < n && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' ||
                     s[a] == '\n'))
        a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' ||
                     s[b - 1] == '\r' || s[b - 1] == '\n'))
        b--;
    if (a < b) sl_string_assign_n(&out, s + a, b - a);
    return out;
}
static void profile_clear(void) {
    size_t i;
    for (i = 0; i < state()->profile.size; ++i)
        profile_entry_free(&state()->profile.data[i]);
    SL_VEC_CLEAR(state()->profile);
}
static void profile_load(void) {
    FILE *in;
    SlString section;
    profile_clear();
    if (sl_string_empty(&state()->profile_path)) return;
    in = sl_fopen(sl_string_cstr(&state()->profile_path), "r");
    if (!in) return;
    sl_string_init(&section);
    /* Sweep 4 caps: a crafted profile must not grow without
     * bound (direct fopen bypasses the 64 MiB file cap). */
    size_t total_bytes = 0;
    for (;;) {
        if (total_bytes > 16u * 1024u * 1024u) break;
        /* Read one line (getline is POSIX; hand-rolled for MSVC). */
        SlString raw;
        SlString t;
        int ch;
        bool any = false;
        sl_string_init(&raw);
        while ((ch = fgetc(in)) != EOF) {
            any = true;
            ++total_bytes;
            if (ch == '\n') break;
            if (raw.size < 65536) sl_string_push(&raw, (char)ch);
        }
        if (!any) {
            sl_string_free(&raw);
            break;
        }
        t = trim_n(sl_string_cstr(&raw), raw.size);
        sl_string_free(&raw);
        if (sl_string_empty(&t) || t.data[0] == ';' || t.data[0] == '#') {
            sl_string_free(&t);
            continue;
        }
        if (t.data[0] == '[' && t.data[t.size - 1] == ']') {
            SlString inner = trim_n(t.data + 1, t.size - 2);
            sl_string_assign(&section, sl_string_cstr(&inner));
            sl_string_free(&inner);
            sl_string_free(&t);
            continue;
        }
        {
            char *eq = strchr(sl_string_cstr(&t), '=');
            if (eq) {
                ProfileEntry entry;
                sl_string_init(&entry.section);
                sl_string_assign(&entry.section,
                                 sl_string_cstr(&section));
                entry.key = trim_n(t.data, (size_t)(eq - t.data));
                entry.value =
                    trim_n(eq + 1, t.size - (size_t)(eq - t.data) - 1);
                SL_VEC_PUSH(state()->profile, entry);
            }
        }
        sl_string_free(&t);
    }
    sl_string_free(&section);
    fclose(in);
}
static bool profile_save(void) {
    FILE *out;
    bool first = true;
    ShimStringVec sections;
    size_t i, j;
    /* No profile path: in-memory only, by design (success).
     * Session 47 cert-err33 spot-fix: write errors used to be
     * silent; report them so WriteProfileString can fail. */
    if (sl_string_empty(&state()->profile_path)) return true;
    out = sl_fopen(sl_string_cstr(&state()->profile_path), "w");
    if (!out) return false;
    /* Group by section in first-appearance order. */
    SL_VEC_INIT(sections);
    for (i = 0; i < state()->profile.size; ++i) {
        const char *sec =
            sl_string_cstr(&state()->profile.data[i].section);
        bool seen = false;
        for (j = 0; j < sections.size; ++j)
            if (strcmp(sl_string_cstr(&sections.data[j]), sec) == 0)
                seen = true;
        if (!seen) {
            SlString copy;
            sl_string_init(&copy);
            sl_string_assign(&copy, sec);
            SL_VEC_PUSH(sections, copy);
        }
    }
    for (i = 0; i < sections.size; ++i) {
        const char *sec = sl_string_cstr(&sections.data[i]);
        if (!first) fputs("\n", out);
        first = false;
        fprintf(out, "[%s]\n", sec);
        for (j = 0; j < state()->profile.size; ++j) {
            ProfileEntry *e = &state()->profile.data[j];
            if (strcmp(sl_string_cstr(&e->section), sec) == 0)
                fprintf(out, "%s=%s\n", sl_string_cstr(&e->key),
                        sl_string_cstr(&e->value));
        }
    }
    ShimStringVec_free(&sections);
    {
        const bool ok = ferror(out) == 0;
        return fclose(out) == 0 && ok;
    }
}

/* --- windows / messages (internal, no log counting) --- */
static Win16_Long def_window_proc(Hwnd w, Word msg, Word wp, Win16_Long lp);
static Win16_Long send_internal(Hwnd w, Word msg, Word wp, Win16_Long lp);
static bool destroy_window_internal(Hwnd w);
static void post_internal(const Win16Msg *m) {
    Win16Msg copy = *m;
    copy.time = (DWord)now_ms();
    if (copy.pt.x == 0 && copy.pt.y == 0) copy.pt = state()->cursor_pos;
    SL_VEC_PUSH(state()->queue, copy);
}
static void pump_timers(void) {
    uint64_t now = now_ms();
    TimerMapKey *keys;
    size_t i, count = state()->timers.size;
    keys = (TimerMapKey *)sl_malloc((count ? count : 1) * sizeof *keys);
    for (i = 0; i < count; ++i) keys[i] = state()->timers.data[i].key;
    for (i = 0; i < count; ++i) {
        ShimTimer *t = TimerMap_find(&state()->timers, keys[i].first,
                                     keys[i].second);
        bool pending = false;
        size_t j;
        uint64_t period;
        if (!t) continue;
        if (now < t->next_due) continue;
        /* Coalesce: at most one pending WM_TIMER per timer, and the
         * schedule advances past `now` in whole periods (Win16 timers
         * do not queue up missed firings). */
        for (j = 0; j < state()->queue.size; ++j) {
            Win16Msg *m = &state()->queue.data[j];
            if (m->message == kWmTimer && m->hwnd == keys[i].first &&
                m->w_param == keys[i].second)
                pending = true;
        }
        if (!pending) {
            Win16Msg m;
            Win16Msg_init(&m);
            m.hwnd = keys[i].first;
            m.message = kWmTimer;
            m.w_param = keys[i].second;
            post_internal(&m);
            t = TimerMap_find(&state()->timers, keys[i].first,
                              keys[i].second);
            if (!t) continue;
        }
        period = t->elapse_ms > 1 ? t->elapse_ms : 1;
        while (t->next_due <= now) t->next_due += period;
    }
    free(keys);
}
static DWord window_background_rgba(const Window *win) {
    if (win->background) {
        Dc dummy;
        OptDWord c;
        dc_init(&dummy);
        c = brush_rgba(&dummy, win->background);
        dc_free(&dummy);
        if (c.has) return c.value;
    }
    return 0xffffffffu;
}
static Hwnd create_window_internal(const char *cls, const char *title,
                                   Win16_Long style, int x, int y, int w, int h,
                                   Hwnd parent, Hmenu menu,
                                   Hinstance inst, bool notify) {
    Hwnd id = next_handle();
    Window *win = WindowMap_get_or_insert(&state()->windows, id);
    Win16WndClass *cit;
    sl_string_assign(&win->class_name, cls ? cls : "");
    sl_string_assign(&win->title, title ? title : "");
    win->style = style;
    win->rect.left = (int16_t)x;
    win->rect.top = (int16_t)y;
    win->rect.right = (int16_t)(x + w);
    win->rect.bottom = (int16_t)(y + h);
    win->parent = parent;
    win->menu = menu;
    win->instance = inst;
    win->visible = (style & 0x10000000L) != 0;  /* WS_VISIBLE */
    cit = ClassMap_find(&state()->classes, sl_string_cstr(&win->class_name));
    if (cit) {
        win->proc = cit->proc;
        win->background = cit->background;
    }
    win->surface = make_surface(w, h, window_background_rgba(win));
    SL_VEC_PUSH(state()->z_order, id);
    state()->top_window = id;
    if (notify && find_window(id)->proc) {
        if (send_internal(id, kWmCreate, 0, 0) == -1) {
            destroy_window_internal(id);
            return 0;
        }
        if (find_window(id)) {
            send_internal(id, kWmMove, 0,
                          (Win16_Long)(((DWord)(Word)y << 16) | (Word)x));
            send_internal(id, kWmSize, 0,
                          (Win16_Long)(((DWord)(Word)h << 16) | (Word)w));
        }
    }
    return find_window(id) ? id : 0;
}
static Hwnd desktop_window(void) {
    if (!state()->desktop || !find_window(state()->desktop))
        state()->desktop = create_window_internal(
            "DESKTOP", "", 0x10000000L, 0, 0, state()->screen_w,
            state()->screen_h, 0, 0, 0, false);
    return state()->desktop;
}
static bool destroy_window_internal(Hwnd w) {
    HwndVec children;
    size_t i;
    Window *win;
    if (!find_window(w)) return false;
    SL_VEC_INIT(children);
    for (i = 0; i < state()->windows.size; ++i)
        if (state()->windows.data[i].value.parent == w)
            SL_VEC_PUSH(children, state()->windows.data[i].key);
    for (i = 0; i < children.size; ++i)
        destroy_window_internal(children.data[i]);
    SL_VEC_FREE(children);
    win = find_window(w);
    if (win && win->proc) send_internal(w, kWmDestroy, 0, 0);
    WindowMap_erase(&state()->windows, w);
    for (i = 0; i < state()->z_order.size;) {
        if (state()->z_order.data[i] == w)
            SL_VEC_ERASE(state()->z_order, i);
        else
            i++;
    }
    if (state()->focus == w) state()->focus = 0;
    if (state()->capture == w) state()->capture = 0;
    if (state()->top_window == w)
        state()->top_window = state()->z_order.size == 0
                                  ? 0
                                  : state()->z_order.data[
                                        state()->z_order.size - 1];
    if (state()->desktop == w) state()->desktop = 0;
    /* Timers/dialog state for the dead window go with it.
     * Hunt 4: dlg_items/dlg_items_state/dialog_result/
     * dialog_ended were not erased, so every modal dialog
     * (fresh hwnd each time; handles are never reused) leaked
     * its item windows' state entries -- text and listbox
     * strings included -- for the rest of the session.  Queued
     * messages for the dead window are likewise dropped, as
     * Win16 removes them on destroy. */
    for (i = 0; i < state()->timers.size;) {
        if (state()->timers.data[i].key.first == w)
            TimerMap_erase_at(&state()->timers, i);
        else
            i++;
    }
    for (i = 0; i < state()->dlg_items.size;) {
        if (state()->dlg_items.data[i].key.first == w)
            DlgItemMap_erase_at(&state()->dlg_items, i);
        else
            i++;
    }
    for (i = 0; i < state()->dlg_items_state.size;) {
        if (state()->dlg_items_state.data[i].key.first == w)
            DlgItemStateMap_erase_at(&state()->dlg_items_state, i);
        else
            i++;
    }
    DialogResultMap_erase(&state()->dialog_result, w);
    DialogEndedSet_erase(&state()->dialog_ended, w);
    for (i = 0; i < state()->queue.size;) {
        if (state()->queue.data[i].hwnd == w)
            SL_VEC_ERASE(state()->queue, i);
        else
            i++;
    }
    return true;
}
static Win16_Long def_window_proc(Hwnd w, Word msg, Word wp, Win16_Long lp) {
    Window *win;
    (void)wp;
    (void)lp;
    win = find_window(w);
    switch (msg) {
        case kWmClose:
            destroy_window_internal(w);
            return 0;
        case kWmPaint:
            if (win) win->invalid = false;
            return 0;
        case kWmEraseBkgnd:
            if (win && win->surface) {
                DWord bg = window_background_rgba(win);
                size_t i;
                for (i = 0; i < win->surface->pixels.size; ++i)
                    win->surface->pixels.data[i] = bg;
            }
            return 1;
        case 0x0011:  /* WM_QUERYENDSESSION */
            return 1;
        default:
            return 0;
    }
}
static Win16_Long send_internal(Hwnd w, Word msg, Word wp, Win16_Long lp) {
    Window *win = find_window(w);
    WndProc proc;
    if (!win) return 0;
    proc = win->proc;  /* copy: proc may destroy the window */
    if (proc) return proc(w, msg, wp, lp);
    return def_window_proc(w, msg, wp, lp);
}
static Win16_Long dispatch_internal(const Win16Msg *m) {
    if (m->message == kWmTimer) {
        ShimTimer *t =
            TimerMap_find(&state()->timers, m->hwnd, m->w_param);
        if (t && t->proc) {
            TimerProc proc = t->proc;
            proc(m->hwnd, m->message, m->w_param, m->time);
            return 0;
        }
    }
    if (m->hwnd)
        return send_internal(m->hwnd, m->message, m->w_param, m->l_param);
    return 0;
}
static bool msg_matches(const Win16Msg *m, Hwnd w, Word lo, Word hi) {
    if (w && m->hwnd != w) return false;
    if ((lo || hi) && (m->message < lo || m->message > hi)) return false;
    return true;
}
static bool peek_internal(Win16Msg *msg, Hwnd w, Word lo, Word hi,
                          bool remove) {
    size_t i;
    pump_timers();
    for (i = 0; i < state()->queue.size; ++i) {
        Win16Msg *m = &state()->queue.data[i];
        if (!msg_matches(m, w, lo, hi)) continue;
        if (msg) *msg = *m;
        if (remove) {
            bool quit = m->message == kWmQuit;
            Word code = m->w_param;
            SL_VEC_ERASE(state()->queue, i);
            if (quit) {
                state()->quit = true;
                state()->quit_code = code;
            }
        }
        return true;
    }
    return false;
}
static void invalidate_window(Window *win, const Win16Rect *r,
                              bool erase) {
    Win16Rect client, add;
    client.left = 0;
    client.top = 0;
    client.right = (int16_t)(win->rect.right - win->rect.left);
    client.bottom = (int16_t)(win->rect.bottom - win->rect.top);
    add = r ? *r : client;
    if (!win->invalid) {
        win->invalid_rect = add;
    } else {
        win->invalid_rect.left =
            (int16_t)sl_min_i(win->invalid_rect.left, add.left);
        win->invalid_rect.top =
            (int16_t)sl_min_i(win->invalid_rect.top, add.top);
        win->invalid_rect.right =
            (int16_t)sl_max_i(win->invalid_rect.right, add.right);
        win->invalid_rect.bottom =
            (int16_t)sl_max_i(win->invalid_rect.bottom, add.bottom);
    }
    win->invalid = true;
    win->erase = win->erase || erase;
}

/* --- menus / dialog items / resources / tables --- */
static Menu *find_menu(Hmenu m) {
    return MenuMap_find(&state()->menus, m);
}
static MenuItem *find_menu_item(Hmenu m, Word id) {
    Menu *menu = find_menu(m);
    size_t i;
    if (!menu) return NULL;
    for (i = 0; i < menu->items.size; ++i)
        if (menu->items.data[i].id == id) return &menu->items.data[i];
    return NULL;
}
static Hmenu make_menu(bool popup) {
    Hmenu h = next_handle();
    MenuMap_get_or_insert(&state()->menus, h)->popup = popup;
    return h;
}
static Hwnd dlg_item_window(Hwnd dlg, int id) {
    Hwnd *found = DlgItemMap_find(&state()->dlg_items, dlg, id);
    Hwnd w;
    if (found && find_window(*found)) return *found;
    /* Hunt 4: never mint item windows/state for a dead dialog;
     * they would outlive it in the maps forever. */
    if (!find_window(dlg)) return 0;
    w = create_window_internal("DLGITEM", "", 0, 0, 0, 0, 0, dlg, 0, 0,
                               false);
    *DlgItemMap_get_or_insert(&state()->dlg_items, dlg, id) = w;
    return w;
}
static Handle resource_handle(const char *kind, const char *name) {
    SlString key;
    Handle *found, h;
    sl_string_init(&key);
    sl_string_assign(&key, kind);
    sl_string_append(&key, ":");
    sl_string_append(&key, name ? name : "");
    found = ResourceMap_find(&state()->resources, sl_string_cstr(&key));
    if (found) {
        h = *found;
        sl_string_free(&key);
        return h;
    }
    h = next_handle();
    *ResourceMap_get_or_insert(&state()->resources,
                               sl_string_cstr(&key)) = h;
    sl_string_free(&key);
    return h;
}
static Hinstance load_library_internal(const char *name) {
    const char *n = name ? name : "";
    size_t i;
    Hinstance h;
    for (i = 0; i < state()->modules.size; ++i)
        if (sl_string_eq(&state()->modules.data[i].value, n))
            return state()->modules.data[i].key;
    h = next_handle();
    sl_string_assign(ModuleMap_get_or_insert(&state()->modules, h), n);
    return h;
}
static bool key_down(int vk) {
    bool *found = KeyMap_find(&state()->keys, vk);
    return found && *found;
}
static bool key_toggled(int vk) {
    bool *found = KeyMap_find(&state()->key_toggles, vk);
    return found && *found;
}
static int system_metric(int index) {
    switch (index) {
        case 0: return state()->screen_w;
        case 1: return state()->screen_h;
        case 2: case 3: case 4: case 9: case 10: case 15:
        case 20: case 21: case 31: return 20;
        case 5: case 6: case 7: case 8: case 32: case 33:
        case 42: case 43: return 4;
        case 11: case 12: case 13: case 14: case 30: return 32;
        case 16: return state()->screen_w;
        case 17: return state()->screen_h - 20;
        case 19: return 1;  /* SM_MOUSEPRESENT */
        case 23: return state()->mouse_swapped ? 1 : 0;
        case 28: return 112;
        case 29: return 27;
        case 36: case 38: return state()->screen_w;
        case 37: case 39: return state()->screen_h;
        default: return 0;
    }
}
static DWord sys_color(int index) {
    DWord *found = SysColorMap_find(&state()->sys_color_overrides, index);
    if (found) return *found;
    switch (index) {  /* COLOR_* approx Win3.1 scheme, 0x00BBGGRR */
        case 0: case 4: case 10: case 11: case 15: case 19:
            return 0xc0c0c0;
        case 1: case 2: case 13: return 0x800000;
        case 3: case 12: case 16: case 17: return 0x808080;
        case 5: case 9: case 14: case 20: return 0xffffff;
        default: return 0x000000;
    }
}
static int device_cap(int index) {
    /* 8bpp palette display assumed (palette APIs imported; verify
     * against oracle).  HORZRES/VERTRES follow the screen size. */
    switch (index) {
        case 0: return 1;
        case 2: return 2;  /* DT_RASDISPLAY */
        case 4: case 8: return state()->screen_w;
        case 6: case 10: return state()->screen_h;
        case 12: return 8;   /* BITSPIXEL */
        case 14: return 1;   /* PLANES */
        case 22: return 256; /* NUMCOLORS */
        case 26: return 0x0101;
        case 28: case 30: return 0x00ff;
        case 32: return 0x7fff;
        case 38: return 1;
        case 40: case 42: return 32;
        case 44: return 45;
        case 88: case 90: return 96;
        case 104: return 256;  /* SIZEPALETTE */
        case 106: return 20;   /* NUMRESERVED */
        case 108: return 8;    /* COLORRES */
        default: return 0;
    }
}
static Win16_Bool intersect_rect(Win16Rect *dst, const Win16Rect *a,
                           const Win16Rect *b) {
    if (!dst || !a || !b) return false;
    dst->left = (int16_t)sl_max_i(a->left, b->left);
    dst->top = (int16_t)sl_max_i(a->top, b->top);
    dst->right = (int16_t)sl_min_i(a->right, b->right);
    dst->bottom = (int16_t)sl_min_i(a->bottom, b->bottom);
    if (dst->right <= dst->left || dst->bottom <= dst->top) {
        memset(dst, 0, sizeof *dst);
        return false;
    }
    return true;
}
static int combine_rgn(Hrgn dst, Hrgn a, Hrgn b, int mode) {
    /* RGN_AND=1 OR=2 XOR=3 DIFF=4 COPY=5; rect-only model.  OR/XOR/
     * DIFF are bounding-box approximations (documented); AND/COPY
     * are exact for rect regions. */
    GdiObj *d = find_gdi(dst), *oa = find_gdi(a), *ob = find_gdi(b);
    if (!d || !oa) return 0;  /* ERROR */
    if (mode == 5 || !ob) {
        d->rect = oa->rect;
        return 2;
    }
    if (mode == 1) {
        Win16Rect out;
        bool any;
        memset(&out, 0, sizeof out);
        any = intersect_rect(&out, &oa->rect, &ob->rect);
        d->rect = out;
        return any ? 2 : 1;  /* SIMPLEREGION / NULLREGION */
    }
    d->rect.left = (int16_t)sl_min_i(oa->rect.left, ob->rect.left);
    d->rect.top = (int16_t)sl_min_i(oa->rect.top, ob->rect.top);
    d->rect.right = (int16_t)sl_max_i(oa->rect.right, ob->rect.right);
    d->rect.bottom = (int16_t)sl_max_i(oa->rect.bottom, ob->rect.bottom);
    return 2;
}

/* --- raster ops / DIB / text --- */
static DWord apply_rop(DWord rop, DWord pattern, DWord src, DWord dst) {
    /* Ternary ROP3: bits 16..23 are the truth table indexed by
     * (pattern, source, dest).  Evaluating it bitwise covers every
     * standard ROP (SRCCOPY, PATCOPY, BLACKNESS, ...) exactly. */
    int table = (int)((rop >> 16) & 0xff);
    DWord result = 0;
    int combo;
    for (combo = 0; combo < 8; ++combo) {
        DWord term;
        if (!(table & (1 << combo))) continue;
        term = ((combo & 4) ? pattern : ~pattern) &
               ((combo & 2) ? src : ~src) & ((combo & 1) ? dst : ~dst);
        result |= term;
    }
    return result | 0xff000000u;
}
static bool blt_internal(Dc *dst, int x, int y, int w, int h, Dc *src,
                         int sx, int sy, DWord rop) {
    OptDWord brush;
    DWord pattern;
    Win16PixelVec snap;
    int row, col;
    if (!dst->surface || w <= 0 || h <= 0) return false;
    brush = selected_brush_rgba(dst);
    pattern = brush.has ? brush.value : 0xff000000u;
    /* Snapshot the source region so overlapping same-surface blits
     * behave like a copy, not a smear. */
    SL_VEC_INIT(snap);
    if (src && src->surface) {
        size_t i, count = (size_t)w * (size_t)h;
        SL_VEC_RESIZE(snap, count);
        for (i = 0; i < count; ++i) snap.data[i] = 0xff000000u;
        for (row = 0; row < h; ++row)
            for (col = 0; col < w; ++col) {
                int px = sx + col, py = sy + row;
                if (px >= 0 && py >= 0 && px < src->surface->width &&
                    py < src->surface->height)
                    snap.data[(size_t)row * (size_t)w + (size_t)col] =
                        src->surface->pixels.data[
                            (size_t)py * (size_t)src->surface->width +
                            (size_t)px];
            }
    }
    for (row = 0; row < h; ++row)
        for (col = 0; col < w; ++col) {
            int dx = x + col, dy = y + row;
            DWord d = Win16Surface_at(dst->surface, dx, dy);
            DWord s = snap.size == 0
                          ? 0xff000000u
                          : snap.data[(size_t)row * (size_t)w +
                                      (size_t)col];
            dc_put_pixel(dst, dx, dy, apply_rop(rop, pattern, s, d));
        }
    SL_VEC_FREE(snap);
    return true;
}
static uint16_t rd16le(const unsigned char *p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}
static uint32_t rd32le(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
typedef struct {
    int width, height, bpp;
    bool top_down;
    Win16PixelVec palette_rgba;
    const unsigned char *bits;
    int stride;
} DibInfo;
static void dib_info_init(DibInfo *d) {
    memset(d, 0, sizeof *d);
    SL_VEC_INIT(d->palette_rgba);
}
static void dib_info_free(DibInfo *d) { SL_VEC_FREE(d->palette_rgba); }
/* Parse a BITMAPINFO (header + colour table) plus bits pointer.
 * Supports BI_RGB 1/4/8/24/32bpp; DIB_PAL_COLORS indices resolve
 * through the DC palette.  Returns false on anything else.
 * `out` must be dib_info_init'ed; caller dib_info_free's it. */
static bool parse_dib(const Dc *dc, const void *info, const void *bits,
                      Word usage, DibInfo *out) {
    const unsigned char *p;
    uint32_t header, compression, colors_used;
    int raw_h;
    if (!info || !bits) return false;
    p = (const unsigned char *)info;
    header = rd32le(p);
    if (header < 40) return false;  /* BITMAPCOREHEADER not modelled */
    out->width = (int)(int32_t)rd32le(p + 4);
    raw_h = (int)(int32_t)rd32le(p + 8);
    out->top_down = raw_h < 0;
    out->height = raw_h < 0 ? -raw_h : raw_h;
    out->bpp = rd16le(p + 14);
    compression = rd32le(p + 16);
    colors_used = rd32le(p + 32);
    if (out->width <= 0 || out->height <= 0 || compression != 0)
        return false;
    if (out->bpp != 1 && out->bpp != 4 && out->bpp != 8 &&
        out->bpp != 24 && out->bpp != 32)
        return false;
    out->stride =
        (int)(((size_t)out->width * (size_t)out->bpp + 31) / 32) * 4;
    out->bits = (const unsigned char *)bits;
    if (out->bpp <= 8) {
        size_t count = colors_used ? colors_used
                                   : (size_t)1 << out->bpp;
        const unsigned char *table = p + header;
        size_t i;
        SL_VEC_RESERVE(out->palette_rgba, count);
        for (i = 0; i < count; ++i) {
            if (usage == 1) {  /* DIB_PAL_COLORS: u16 palette indices */
                int idx = rd16le(table + i * 2);
                SL_VEC_PUSH(out->palette_rgba,
                            resolve_color(dc, 0x01000000u | (DWord)idx));
            } else {  /* DIB_RGB_COLORS: B,G,R,reserved */
                const unsigned char *e = table + i * 4;
                SL_VEC_PUSH(out->palette_rgba,
                            0xff000000u | ((DWord)e[2] << 16) |
                                ((DWord)e[1] << 8) | e[0]);
            }
        }
    }
    return true;
}
static DWord dib_pixel(const DibInfo *dib, int x, int y) {
    int row = dib->top_down ? y : (dib->height - 1 - y);
    const unsigned char *line =
        dib->bits + (size_t)row * (size_t)dib->stride;
    int idx;
    switch (dib->bpp) {
        case 1: idx = (line[x / 8] >> (7 - x % 8)) & 1; break;
        case 4: idx = (line[x / 2] >> (x % 2 ? 0 : 4)) & 0x0f; break;
        case 8: idx = line[x]; break;
        case 24: {
            const unsigned char *e = line + x * 3;
            return 0xff000000u | ((DWord)e[2] << 16) |
                   ((DWord)e[1] << 8) | e[0];
        }
        default: {
            const unsigned char *e = line + x * 4;
            return 0xff000000u | ((DWord)e[2] << 16) |
                   ((DWord)e[1] << 8) | e[0];
        }
    }
    return idx < (int)dib->palette_rgba.size
               ? dib->palette_rgba.data[idx]
               : 0xff000000u;
}
/* Session 24: readable mixed-case 5x7 embedded glyphs (font.c),
 * replacing the uppercase-only 3x5 placeholder set.  Still not
 * the original FONTRES.FON rendering; legible at dialog scale. */
static const uint8_t *glyph_rows(char c) {
    return embedded_glyph_rows((uint8_t)c);
}
static int font_cell_height(const Dc *dc) {
    Hgdi *sel = SelectedMap_find((SelectedMap *)&dc->cur.selected,
                                 "font");
    if (sel) {
        GdiObj *o = find_gdi(*sel);
        if (o && o->a != 0)
            return sl_max_i(5, o->a < 0 ? -o->a : o->a);
    }
    return 16;
}
static int font_cell_width(const Dc *dc) {
    Hgdi *sel = SelectedMap_find((SelectedMap *)&dc->cur.selected,
                                 "font");
    if (sel) {
        GdiObj *o = find_gdi(*sel);
        if (o && o->b > 0) return o->b;
    }
    return sl_max_i(4, font_cell_height(dc) / 2);
}

/* --- shim control --- */
void shim_set_logger(ShimLogHandler handler) {
    state()->logger = handler;
}
void shim_reset(void) {
    ShimLogHandler logger = state()->logger;
    size_t i;
    for (i = 0; i < state()->files.size; ++i)
        fclose(state()->files.data[i].value);
    state_free(state());
    state_init(state());
    state()->logger = logger;
}
uint64_t shim_call_count(const char *api_name) {
    uint64_t *found =
        CountMap_find(&state()->counts, api_name ? api_name : "");
    return found ? *found : 0;
}
uint64_t shim_total_calls(void) {
    uint64_t n = 0;
    size_t i;
    for (i = 0; i < state()->counts.size; ++i)
        n += state()->counts.data[i].value;
    return n;
}
void shim_set_key_state(int vk, bool down) {
    *KeyMap_get_or_insert(&state()->keys, vk) = down;
}
void shim_post_message(const Win16Msg *msg) { post_internal(msg); }
void shim_register_proc(const char *name, ProcPtr proc) {
    *ProcMap_get_or_insert(&state()->procs, name ? name : "") = proc;
}
void shim_set_exe_path(const char *path) {
    sl_string_assign(&state()->exe_path, path ? path : "");
}
void shim_set_screen_size(int width, int height) {
    Window *desk;
    state()->screen_w = width;
    state()->screen_h = height;
    desk = find_window(state()->desktop);
    if (desk) {
        desk->rect.right = (int16_t)width;
        desk->rect.bottom = (int16_t)height;
        resize_surface(desk->surface, width, height, 0xffffffffu);
    }
}
void shim_set_clock(ShimClockHandler handler) {
    state()->clock_fn = handler;
    state()->manual_clock = false;
}
void shim_set_manual_time(uint64_t now) {
    state()->clock_fn.fn = NULL;
    state()->clock_fn.ctx = NULL;
    state()->manual_clock = true;
    state()->manual_ms = now;
}
void shim_advance_time(uint64_t delta_ms) {
    if (!state()->manual_clock) shim_set_manual_time(now_ms());
    state()->manual_ms += delta_ms;
    pump_timers();
}
void shim_use_real_clock(void) {
    state()->clock_fn.fn = NULL;
    state()->clock_fn.ctx = NULL;
    state()->manual_clock = false;
    state()->start_ms = real_now_ms();
}
uint64_t shim_now_ms(void) { return now_ms(); }
void shim_pump_timers(void) { pump_timers(); }
size_t shim_queue_size(void) { return state()->queue.size; }
const Win16Surface *shim_window_surface(Hwnd w) {
    Window *win = find_window(w);
    return win ? win->surface : NULL;
}
const Win16Surface *shim_dc_surface(Hdc dc) {
    Dc *d = find_dc(dc);
    return d ? d->surface : NULL;
}
const Win16Surface *shim_desktop_surface(void) {
    return shim_window_surface(desktop_window());
}
Win16PaletteEntryVec shim_dc_palette(Hdc dc) {
    Win16PaletteEntryVec out;
    Dc *d;
    GdiObj *o;
    SL_VEC_INIT(out);
    d = find_dc(dc);
    if (!d) return out;
    if (d->cur.realized_palette.size != 0) {
        palette_vec_assign(&out, &d->cur.realized_palette);
        return out;
    }
    o = find_gdi(d->cur.palette);
    if (o) palette_vec_assign(&out, &o->palette);
    return out;
}
Win16PaletteEntryVec shim_system_palette(void) {
    Win16PaletteEntryVec out;
    SL_VEC_INIT(out);
    palette_vec_assign(&out, &state()->system_palette);
    return out;
}
void shim_set_profile_path(const char *path) {
    sl_string_assign(&state()->profile_path, path ? path : "");
    profile_load();
}
SlString shim_profile_path(void) {
    SlString out;
    sl_string_init(&out);
    sl_string_assign(&out, sl_string_cstr(&state()->profile_path));
    return out;
}
void shim_set_file_root(const char *root) {
    sl_string_assign(&state()->file_root, root ? root : "");
}
SlString shim_map_path(const char *path) {
    return resolve_path(path, false);
}
void shim_set_windows_directory(const char *dir) {
    sl_string_assign(&state()->windows_dir, dir ? dir : "");
}
void shim_set_window_proc(Hwnd w, WndProc proc) {
    Window *win = find_window(w);
    if (win) win->proc = proc;
}
void shim_register_accelerator(Haccel accel, Word virt_key, Word cmd,
                               bool ctrl, bool alt, bool shift) {
    AccelEntry entry;
    entry.vk = virt_key;
    entry.cmd = cmd;
    entry.ctrl = ctrl;
    entry.alt = alt;
    entry.shift = shift;
    entry.virtkey = true;
    SL_VEC_PUSH(*AcceleratorMap_get_or_insert(&state()->accelerators,
                                              accel),
                entry);
}
void shim_set_popup_choice(int cmd) { state()->popup_choice = cmd; }
void shim_set_message_box_handler(ShimMessageBoxHandler handler) {
    state()->msgbox_handler = handler;
}
void shim_set_beep_handler(ShimBeepHandler handler) {
    state()->beep_handler = handler;
}
void shim_set_help_handler(ShimHelpHandler handler) {
    state()->help_handler = handler;
}
void shim_set_fatal_handler(ShimFatalHandler handler) {
    state()->fatal_handler = handler;
}
void shim_set_sound_handler(ShimSoundHandler handler) {
    state()->sound_handler = handler;
}
Win16VoiceNoteVec shim_voice_notes(int voice) {
    Win16VoiceNoteVec out;
    Voice *found;
    SL_VEC_INIT(out);
    found = VoiceMap_find(&state()->voices, voice);
    if (found) SL_VEC_ASSIGN(out, found->notes);
    return out;
}
SlString shim_last_message_box_text(void) {
    SlString out;
    sl_string_init(&out);
    sl_string_assign(&out, sl_string_cstr(&state()->last_message_box));
    return out;
}
int shim_last_fatal_code(void) { return state()->last_fatal_code; }

/* ---- KERNEL ---- */
Hglobal Win16_GlobalAlloc(Word flags, DWord bytes) { log_call("GlobalAlloc"); return alloc_block(flags, bytes, true); }
Hglobal Win16_GlobalReAlloc(Hglobal h, DWord bytes, Word flags) { log_call("GlobalReAlloc"); return realloc_block(h, bytes, flags); }
void* Win16_GlobalLock(Hglobal h) { log_call("GlobalLock"); return lock_block(h); }
Win16_Bool Win16_GlobalUnlock(Hglobal h) { log_call("GlobalUnlock"); return unlock_block(h); }
Hglobal Win16_GlobalFree(Hglobal h) { log_call("GlobalFree"); return free_block(h); }
DWord Win16_GlobalSize(Hglobal h) { log_call("GlobalSize"); Block *b = find_block(h); return b ? b->size : 0; }
Word Win16_GlobalFlags(Hglobal h) {
    log_call("GlobalFlags");
    Block *b = find_block(h);
    if (!b) return 0;
    Word f = (Word)(b->flags & 0xff00);
    f = (Word)(f | sl_min_i(b->locks, 0xff));  /* GMEM_LOCKCOUNT */
    if (b->discarded) f = (Word)(f | 0x4000);  /* GMEM_DISCARDED */
    return f;
}
Hglobal Win16_GlobalHandle(Handle h) { log_call("GlobalHandle"); return find_block(h) ? h : 0; }
DWord Win16_GlobalCompact(DWord min_free) { log_call("GlobalCompact"); (void)min_free; return 0x00ffffffu; }
Win16_Bool Win16_GlobalPageLock(Hglobal h) { log_call("GlobalPageLock"); Block *b = find_block(h); if (!b) return false; b->page_locks++; return true; }
Win16_Bool Win16_GlobalPageUnlock(Hglobal h) { log_call("GlobalPageUnlock"); Block *b = find_block(h); if (!b) return false; if (b->page_locks > 0) b->page_locks--; return true; }
void* Win16_GlobalWire(Hglobal h) { log_call("GlobalWire"); void* p = lock_block(h); if (p) find_block(h)->wires++; return p; }
Win16_Bool Win16_GlobalUnWire(Hglobal h) { log_call("GlobalUnWire"); Block *b = find_block(h); if (!b) return false; if (b->wires > 0) { b->wires--; unlock_block(h); } return true; }
Hglobal Win16_GlobalLRUNewest(Hglobal h) {
    log_call("GlobalLRUNewest");
    if (!find_block(h)) return 0;
    size_t i;
    for (i = 0; i < state()->lru_order.size;) {
        if (state()->lru_order.data[i] == h)
            SL_VEC_ERASE(state()->lru_order, i);
        else
            i++;
    }
    SL_VEC_PUSH(state()->lru_order, h);
    return h;
}
Handle Win16_LockSegment(Handle h) { log_call("LockSegment"); (*SegmentLockMap_get_or_insert(&state()->segment_locks, h))++; return h; }
Hlocal Win16_LocalAlloc(Word flags, Word bytes) { log_call("LocalAlloc"); return alloc_block(flags, bytes, false); }
Hlocal Win16_LocalFree(Hlocal h) { log_call("LocalFree"); return free_block(h); }
void* Win16_LocalLock(Hlocal h) { log_call("LocalLock"); return lock_block(h); }
Win16_Bool Win16_LocalUnlock(Hlocal h) { log_call("LocalUnlock"); return unlock_block(h); }
DWord Win16_GetFreeSpace(Word flags) { log_call("GetFreeSpace"); (void)flags; return 0x00ffffffu; }
Hfile _lopen(const char* path, int mode) { log_call("_lopen"); return file_open(path, mode, false); }
Hfile _lcreat(const char* path, int attr) { log_call("_lcreat"); (void)attr; return file_open(path, 2, true); }
Word _lread(Hfile h, void* buf, Word bytes) {
    log_call("_lread");
    FILE* f = find_file(h);
    if (!f || (!buf && bytes)) return (Word)-1;
    return (Word)fread(buf, 1, bytes, f);
}
Word _lwrite(Hfile h, const void* buf, Word bytes) {
    log_call("_lwrite");
    FILE* f = find_file(h);
    if (!f || (!buf && bytes)) return (Word)-1;
    return (Word)fwrite(buf, 1, bytes, f);
}
Win16_Long _llseek(Hfile h, Win16_Long off, int origin) {
    log_call("_llseek");
    FILE* f = find_file(h);
    if (!f) return -1;
    int w = origin == 0 ? SEEK_SET : origin == 1 ? SEEK_CUR : SEEK_END;
    if (origin == 0 && off < 0) return -1;
    if (origin == 1 && (Win16_Long)ftell(f) + off < 0) return -1;
    if (fseek(f, (long)off, w) != 0) return -1;
    return (Win16_Long)ftell(f);
}
Hfile _lclose(Hfile h) {
    log_call("_lclose");
    FILE* f = find_file(h);
    if (!f) return -1;
    fclose(f);
    FileMap_erase(&state()->files, h);
    return 0;
}
int lstrlen(const char* s) { log_call("lstrlen"); return s ? (int)strlen(s) : 0; }
/* Session 47 (static analysis item 3): lstrcpy/lstrcat/wvsprintf
 * keep their faithful Win16 signatures (no size parameter, and
 * no live callers in the port -- only tests), but the copies are
 * bounded at the Win16 segment limit: a near-pointer buffer in
 * the original could not exceed 64 KiB, so at most 65535 chars
 * plus NUL are ever written, truncating rather than overflowing
 * past that.  Callers must still size dst for the result (see
 * win16_shim.h); the bound only caps the worst case. */
#define SHIM_STR_MAX 65535u
char* lstrcpy(char* dst, const char* src) {
    log_call("lstrcpy");
    if (dst && src) {
        size_t n = strlen(src);
        if (n > SHIM_STR_MAX) n = SHIM_STR_MAX;
        memcpy(dst, src, n);
        dst[n] = '\0';
    }
    return dst;
}
char* lstrcat(char* dst, const char* src) {
    log_call("lstrcat");
    if (dst && src) {
        size_t have = 0;
        while (have < SHIM_STR_MAX && dst[have]) ++have;
        size_t room = SHIM_STR_MAX - have;
        size_t n = strlen(src);
        if (n > room) n = room;
        memcpy(dst + have, src, n);
        dst[have + n] = '\0';
    }
    return dst;
}
int Win16_GetProfileInt(const char* app, const char* key, int def) {
    log_call("GetProfileInt");
    ProfileEntry* e = find_profile(app, key);
    if (!e) return def;
    char* end = NULL;
    long v = strtol(sl_string_cstr(&e->value), &end, 0);
    if (end == sl_string_cstr(&e->value)) return def;
    /* Clamp: (int)v wrapped huge stored values negative (sweep 4). */
    if (v > 2147483647L) return 2147483647;
    if (v < -2147483647L - 1) return -2147483647 - 1;
    return (int)v;
}
Win16_Bool Win16_WriteProfileString(const char *app, const char *key,
                        const char *val) {
    size_t i;
    ProfileEntry *e;
    log_call("WriteProfileString");
    if (!app) return false;
    if (!key) {  /* delete whole section (Win16 semantics) */
        for (i = 0; i < state()->profile.size;) {
            ProfileEntry *entry = &state()->profile.data[i];
            if (lower_eq(sl_string_cstr(&entry->section), app)) {
                profile_entry_free(entry);
                SL_VEC_ERASE(state()->profile, i);
            } else {
                i++;
            }
        }
    } else if (!val) {  /* delete key */
        for (i = 0; i < state()->profile.size;) {
            ProfileEntry *entry = &state()->profile.data[i];
            if (lower_eq(sl_string_cstr(&entry->section), app) &&
                lower_eq(sl_string_cstr(&entry->key), key)) {
                profile_entry_free(entry);
                SL_VEC_ERASE(state()->profile, i);
            } else {
                i++;
            }
        }
    } else if ((e = find_profile(app, key)) != NULL) {
        sl_string_assign(&e->value, val);
    } else {
        ProfileEntry entry;
        sl_string_init(&entry.section);
        sl_string_assign(&entry.section, app);
        sl_string_init(&entry.key);
        sl_string_assign(&entry.key, key);
        sl_string_init(&entry.value);
        sl_string_assign(&entry.value, val);
        SL_VEC_PUSH(state()->profile, entry);
    }
    return profile_save();
}
Word Win16_GetVersion(void) { log_call("GetVersion"); return 0x0a03; }
Word Win16_GetWindowsDirectory(char* buf, Word size) { log_call("GetWindowsDirectory"); return copy_str(buf, size, &state()->windows_dir); }
Word Win16_GetSystemDirectory(char *buf, Word size) {
    SlString path;
    Word n;
    log_call("GetSystemDirectory");
    sl_string_init(&path);
    sl_string_assign(&path, sl_string_cstr(&state()->windows_dir));
    sl_string_append(&path, "/SYSTEM");
    n = copy_str(buf, size, &path);
    sl_string_free(&path);
    return n;
}
void Win16_OutputDebugString(const char *s) {
    log_call("OutputDebugString");
    if (s) {
        SlString line;
        sl_string_init(&line);
        sl_string_assign(&line, "Win16_OutputDebugString: ");
        sl_string_append(&line, s);
        log_line(sl_string_cstr(&line));
        sl_string_free(&line);
    }
}
void Win16_FatalExit(int code) {
    log_call("FatalExit");
    state()->last_fatal_code = code;
    {
        char line[96];
        snprintf(line, sizeof line, "Win16_FatalExit(%d) recorded by shim",
                 code);
        log_line(line);
    }
    if (state()->fatal_handler.fn)
        state()->fatal_handler.fn(state()->fatal_handler.ctx, code, "");
/* Deliberate divergence: does not terminate.  A backend handler */
/* may exit; lifted CRT code paths must not rely on continuing. */
}
void Win16_FatalAppExit(Word action, const char* msg) {
    log_call("FatalAppExit");
    state()->last_fatal_code = action;
    sl_string_assign(&state()->last_fatal_msg, msg ? msg : "");
    {
        SlString line;
        sl_string_init(&line);
        sl_string_assign(&line, "Win16_FatalAppExit recorded: ");
        sl_string_append(&line, msg ? msg : "");
        log_line(sl_string_cstr(&line));
        sl_string_free(&line);
    }
    if (state()->fatal_handler.fn)
        state()->fatal_handler.fn(state()->fatal_handler.ctx, action,
                                  msg ? msg : "");
}
int Win16_WaitEvent(Handle task) {
    log_call("WaitEvent");
    (void)task;
    pump_timers();
    return state()->queue.size == 0 ? 0 : 1;
}
const char* Win16_GetDOSEnvironment(void) { log_call("GetDOSEnvironment"); return NULL; }
Win16_Bool Win16_DOS3Call(void) { log_call("DOS3Call"); return false; }
Win16_Bool Win16_InitTask(void) { log_call("InitTask"); return true; }
Hinstance Win16_LoadLibrary(const char* name) { log_call("LoadLibrary"); return load_library_internal(name); }
void Win16_FreeLibrary(Hinstance h) { log_call("FreeLibrary"); ModuleMap_erase(&state()->modules, h); }
int Win16_GetModuleFileName(Hinstance h, char* buf, int size) {
    log_call("GetModuleFileName");
    SlString *found = ModuleMap_find(&state()->modules, h);
    return copy_str_int(buf, size,
                        found ? found : &state()->exe_path);
}
ProcPtr Win16_GetProcAddress(Hmodule h, const char* name) {
    log_call("GetProcAddress");
    (void)h;
    ProcPtr *found = ProcMap_find(&state()->procs, name ? name : "");
    return found ? *found : NULL;
}
ProcPtr Win16_MakeProcInstance(ProcPtr proc, Hinstance h) {
    log_call("MakeProcInstance");
    (void)h;
    if (proc) ProcInstanceSet_insert(&state()->proc_instances, proc);
    return proc;  /* no DS thunk needed in the flat port */
}
void Win16_FreeProcInstance(ProcPtr proc) {
    log_call("FreeProcInstance");
    ProcInstanceSet_erase(&state()->proc_instances, proc);
}

/* ---- USER ---- */
Word Win16_RegisterClass(const Win16WndClass* wc) {
    log_call("RegisterClass");
    if (!wc || !wc->class_name) return 0;
    *ClassMap_get_or_insert(&state()->classes, wc->class_name) = *wc;
    return (Word)(0xc000 + state()->classes.size);
}
Win16_Bool Win16_GetClassInfo(Hinstance h, const char* name, Win16WndClass* out) {
    log_call("GetClassInfo");
    (void)h;
    Win16WndClass *found =
        ClassMap_find(&state()->classes, name ? name : "");
    if (!found || !out) return false;
    *out = *found;
    return true;
}
Hwnd Win16_CreateWindow(const char* cls, const char* title, Win16_Long style, int x,
                  int y, int w, int h, Hwnd parent, Hmenu menu,
                  Hinstance inst, void* param) {
    log_call("CreateWindow");
    (void)param;  /* CREATESTRUCT pointer cannot cross the flat port */
    return create_window_internal(cls, title, style, x, y, w, h, parent,
                                  menu, inst, true);
}
Win16_Bool Win16_DestroyWindow(Hwnd w) { log_call("DestroyWindow"); return destroy_window_internal(w); }
Win16_Bool Win16_ShowWindow(Hwnd w, int cmd) {
    log_call("ShowWindow");
    Window* win = find_window(w);
    if (!win) return false;
    bool prev = win->visible;
    win->visible = cmd != 0;
    win->iconic = cmd == 2 || cmd == 6;  /* SW_SHOWMINIMIZED / MINIMIZE */
    win->zoomed = cmd == 3;  /* SW_SHOWMAXIMIZED */
    if (win->visible != prev) send_internal(w, kWmShowWindow, win->visible, 0);
    if (win->visible) invalidate_window(win, NULL, false);
    return prev;
}
Win16_Bool Win16_IsWindowVisible(Hwnd w) { log_call("IsWindowVisible"); Window *win = find_window(w); return win && win->visible; }
Win16_Bool Win16_IsIconic(Hwnd w) { log_call("IsIconic"); Window *win = find_window(w); return win && win->iconic; }
Win16_Bool Win16_IsZoomed(Hwnd w) { log_call("IsZoomed"); Window *win = find_window(w); return win && win->zoomed; }
Win16_Bool Win16_BringWindowToTop(Hwnd w) {
    log_call("BringWindowToTop");
    Window* win = find_window(w);
    if (!win) return false;
    win->visible = true;
    size_t i;
    for (i = 0; i < state()->z_order.size;) {
        if (state()->z_order.data[i] == w)
            SL_VEC_ERASE(state()->z_order, i);
        else
            i++;
    }
    SL_VEC_PUSH(state()->z_order, w);
    state()->top_window = w;
    return true;
}
Win16_Bool Win16_SetWindowPos(Hwnd w, Hwnd after, int x, int y, int cx, int cy,
                  Word flags) {
    log_call("SetWindowPos");
    (void)after;  /* z-order insert-after not modelled beyond top/bottom */
    Window* win = find_window(w);
    if (!win) return false;
    int old_w = win->rect.right - win->rect.left;
    int old_h = win->rect.bottom - win->rect.top;
    int nx = (flags & 0x0002) ? win->rect.left : x;  /* SWP_NOMOVE */
    int ny = (flags & 0x0002) ? win->rect.top : y;
    int nw = (flags & 0x0001) ? old_w : cx;  /* SWP_NOSIZE */
    int nh = (flags & 0x0001) ? old_h : cy;
    bool moved = nx != win->rect.left || ny != win->rect.top;
    bool sized = nw != old_w || nh != old_h;
    win->rect.left = (int16_t)nx;
    win->rect.top = (int16_t)ny;
    win->rect.right = (int16_t)(nx + nw);
    win->rect.bottom = (int16_t)(ny + nh);
    if (sized) {
        resize_surface(win->surface, nw, nh, window_background_rgba(win));
        if (!(flags & 0x0008)) invalidate_window(win, NULL, false);
    }
    if (flags & 0x0040) win->visible = true;  /* SWP_SHOWWINDOW */
    if (flags & 0x0080) win->visible = false;  /* SWP_HIDEWINDOW */
    if (moved) send_internal(w, kWmMove, 0,
                             (Win16_Long)(((DWord)(Word)ny << 16) | (Word)nx));
    if (sized && find_window(w))
        send_internal(w, kWmSize, 0,
                      (Win16_Long)(((DWord)(Word)nh << 16) | (Word)nw));
    return true;
}
void Win16_GetClientRect(Hwnd w, Win16Rect* r) {
    log_call("GetClientRect");
    if (!r) return;
    Window* win = find_window(w);
    if (win) {
        r->left = 0;
        r->top = 0;
        r->right = (int16_t)(win->rect.right - win->rect.left);
        r->bottom = (int16_t)(win->rect.bottom - win->rect.top);
    } else {
        memset(r, 0, sizeof *r);
    }
}
void Win16_GetWindowRect(Hwnd w, Win16Rect* r) {
    log_call("GetWindowRect");
    if (!r) return;
    Window* win = find_window(w);
    if (win) *r = win->rect; else memset(r, 0, sizeof *r);
}
void Win16_ScreenToClient(Hwnd w, Win16Point* p) {
    log_call("ScreenToClient");
    Window* win = find_window(w);
    if (win && p) {
        p->x = (int16_t)(p->x - win->rect.left);
        p->y = (int16_t)(p->y - win->rect.top);
    }
}
void Win16_ClientToScreen(Hwnd w, Win16Point* p) {
    log_call("ClientToScreen");
    Window* win = find_window(w);
    if (win && p) {
        p->x = (int16_t)(p->x + win->rect.left);
        p->y = (int16_t)(p->y + win->rect.top);
    }
}
void Win16_SetWindowText(Hwnd w, const char* s) {
    log_call("SetWindowText");
    Window *win = find_window(w);
    if (win) sl_string_assign(&win->title, s ? s : "");
}
int Win16_GetWindowText(Hwnd w, char* buf, int size) {
    log_call("GetWindowText");
    Window* win = find_window(w);
    return win ? copy_str_int(buf, size, &win->title)
               : copy_cstr_int(buf, size, "");
}
Hwnd Win16_GetWindow(Hwnd w, Word cmd) {
    size_t i;
    log_call("GetWindow");
    /* GW_HWNDFIRST=0 LAST=1 NEXT=2 PREV=3 OWNER=4 CHILD=5 */
    if (state()->z_order.size == 0) return 0;
    if (cmd == 0) return state()->z_order.data[0];
    if (cmd == 1)
        return state()->z_order.data[state()->z_order.size - 1];
    if (cmd == 5) {
        for (i = 0; i < state()->z_order.size; ++i) {
            Hwnd id = state()->z_order.data[i];
            Window *win = find_window(id);
            if (win && win->parent == w) return id;
        }
        return 0;
    }
    if (cmd == 4) {
        Window *win = find_window(w);
        return win ? win->parent : 0;
    }
    for (i = 0; i < state()->z_order.size; ++i) {
        if (state()->z_order.data[i] != w) continue;
        if (cmd == 2)
            return i + 1 == state()->z_order.size
                       ? 0
                       : state()->z_order.data[i + 1];
        if (cmd == 3)
            return i == 0 ? 0 : state()->z_order.data[i - 1];
        return 0;
    }
    return 0;
}
Hwnd Win16_GetNextWindow(Hwnd w, Word cmd) {
    size_t i;
    log_call("GetNextWindow");
    /* GW_HWNDNEXT=2 / GW_HWNDPREV=3 in this shim's convention. */
    for (i = 0; i < state()->z_order.size; ++i) {
        if (state()->z_order.data[i] != w) continue;
        if (cmd == 3)
            return i == 0 ? 0 : state()->z_order.data[i - 1];
        return i + 1 == state()->z_order.size
                   ? 0
                   : state()->z_order.data[i + 1];
    }
    return 0;
}
Hwnd Win16_GetTopWindow(Hwnd parent) {
    size_t i;
    log_call("GetTopWindow");
    for (i = state()->z_order.size; i > 0; --i) {
        Hwnd id = state()->z_order.data[i - 1];
        Window *win = find_window(id);
        if (win && win->parent == parent) return id;
    }
    return parent ? 0 : state()->top_window;
}
Hwnd Win16_GetDesktopWindow(void) {
    log_call("GetDesktopWindow");
    return desktop_window();
}
Hwnd Win16_FindWindow(const char *cls, const char *title) {
    size_t i;
    log_call("FindWindow");
    for (i = 0; i < state()->windows.size; ++i) {
        Window *win = &state()->windows.data[i].value;
        if ((!cls || sl_string_eq(&win->class_name, cls)) &&
            (!title || sl_string_eq(&win->title, title)))
            return state()->windows.data[i].key;
    }
    return 0;
}
Hwnd Win16_WindowFromPoint(Win16Point p) {
    size_t i;
    log_call("WindowFromPoint");
    for (i = state()->z_order.size; i > 0; --i) {
        Hwnd id = state()->z_order.data[i - 1];
        Window *win = find_window(id);
        if (win && win->visible && p.x >= win->rect.left &&
            p.x < win->rect.right && p.y >= win->rect.top &&
            p.y < win->rect.bottom)
            return id;
    }
    return 0;
}
Win16_Bool Win16_EnumChildWindows(Hwnd parent, EnumProc proc, Win16_Long param) {
    HwndVec ids;
    size_t i;
    log_call("EnumChildWindows");
    if (!proc) return false;
    SL_VEC_INIT(ids);
    for (i = 0; i < state()->windows.size; ++i)
        if (state()->windows.data[i].value.parent == parent)
            SL_VEC_PUSH(ids, state()->windows.data[i].key);
    for (i = 0; i < ids.size; ++i) {
        if (!proc(ids.data[i], param)) {
            SL_VEC_FREE(ids);
            return false;
        }
    }
    SL_VEC_FREE(ids);
    return true;
}
Win16_Long Win16_SetWindowLong(Hwnd w, int index, Win16_Long val) {
    log_call("SetWindowLong");
    Window* win = find_window(w);
    if (!win) return 0;
    Win16_Long *slot = LongMap_get_or_insert(&win->longs, index);
    Win16_Long prev = *slot;
    *slot = val;
    return prev;
}
Win16_Long Win16_GetWindowLong(Hwnd w, int index) {
    log_call("GetWindowLong");
    Window* win = find_window(w);
    if (!win) return 0;
    Win16_Long *found = LongMap_find(&win->longs, index);
    return found ? *found : 0;
}
Word Win16_GetClassWord(Hwnd w, int index) {
    log_call("GetClassWord");
    Window* win = find_window(w);
    if (!win) return 0;
    Word *found = WordMap_find(&win->class_words, index);
    return found ? *found : 0;
}
Word Win16_SetClassWord(Hwnd w, int index, Word val) {
    log_call("SetClassWord");
    Window* win = find_window(w);
    if (!win) return 0;
    Word *slot = WordMap_get_or_insert(&win->class_words, index);
    Word prev = *slot;
    *slot = val;
    return prev;
}
Win16_Long Win16_DefWindowProc(Hwnd w, Word msg, Word wp, Win16_Long lp) {
    log_call("DefWindowProc");
    return def_window_proc(w, msg, wp, lp);
}
Win16_Long Win16_CallWindowProc(WndProc proc, Hwnd w, Word msg, Word wp, Win16_Long lp) {
    log_call("CallWindowProc");
    return proc ? proc(w, msg, wp, lp) : def_window_proc(w, msg, wp, lp);
}
Win16_Bool Win16_InitApp(Hinstance h) {
    log_call("InitApp");
    state()->init_app_instance = h;
    return true;
}
Handle Win16_GetProp(Hwnd w, const char* name) {
    log_call("GetProp");
    Window* win = find_window(w);
    if (!win) return 0;
    Handle *found = PropMap_find(&win->props, name ? name : "");
    return found ? *found : 0;
}
Win16_Bool Win16_SetProp(Hwnd w, const char* name, Handle val) {
    log_call("SetProp");
    Window* win = find_window(w);
    if (!win) return false;
    *PropMap_get_or_insert(&win->props, name ? name : "") = val;
    return true;
}
Handle Win16_RemoveProp(Hwnd w, const char* name) {
    log_call("RemoveProp");
    Window* win = find_window(w);
    if (!win) return 0;
    Handle *found = PropMap_find(&win->props, name ? name : "");
    Handle v;
    if (!found) return 0;
    v = *found;
    PropMap_erase(&win->props, name ? name : "");
    return v;
}
Hwnd Win16_SetFocus(Hwnd w) {
    log_call("SetFocus");
    Hwnd prev = state()->focus;
    if (prev == w) return prev;
    state()->focus = w;
    if (prev && find_window(prev)) send_internal(prev, kWmKillFocus, (Word)w, 0);
    if (w && find_window(w)) send_internal(w, kWmSetFocus, (Word)prev, 0);
    return prev;
}
Hwnd Win16_SetCapture(Hwnd w) {
    log_call("SetCapture");
    Hwnd prev = state()->capture;
    state()->capture = w;
    return prev;
}
Win16_Bool Win16_ReleaseCapture(void) { log_call("ReleaseCapture"); state()->capture = 0; return true; }
Hwnd Win16_GetCapture(void) { log_call("GetCapture"); return state()->capture; }
int Win16_SetScrollPos(Hwnd w, int bar, int pos, Win16_Bool redraw) {
    log_call("SetScrollPos");
    (void)redraw;
    Window* win = find_window(w);
    if (!win) return 0;
    int *slot = IntMap_get_or_insert(&win->scroll_pos, bar);
    int prev = *slot;
    int lo = *IntMap_get_or_insert(&win->scroll_lo, bar);
    int hi = *IntMap_get_or_insert(&win->scroll_hi, bar);
    if (hi > lo) pos = pos < lo ? lo : pos > hi ? hi : pos;
    *IntMap_get_or_insert(&win->scroll_pos, bar) = pos;
    return prev;
}
int Win16_GetScrollPos(Hwnd w, int bar) {
    log_call("GetScrollPos");
    Window* win = find_window(w);
    if (!win) return 0;
    int *found = IntMap_find(&win->scroll_pos, bar);
    return found ? *found : 0;
}
void Win16_SetScrollRange(Hwnd w, int bar, int lo, int hi, Win16_Bool redraw) {
    log_call("SetScrollRange");
    (void)redraw;
    Window *win = find_window(w);
    if (win) {
        *IntMap_get_or_insert(&win->scroll_lo, bar) = lo;
        *IntMap_get_or_insert(&win->scroll_hi, bar) = hi;
    }
}
void Win16_GetScrollRange(Hwnd w, int bar, int* lo, int* hi) {
    log_call("GetScrollRange");
    Window* win = find_window(w);
    if (lo)
        *lo = win ? *IntMap_get_or_insert(&win->scroll_lo, bar) : 0;
    if (hi)
        *hi = win ? *IntMap_get_or_insert(&win->scroll_hi, bar) : 0;
}
void Win16_ScrollWindow(Hwnd w, int dx, int dy, const Win16Rect *scroll,
                  const Win16Rect *clip) {
    Window *win;
    Win16Rect client, src, dst_clip;
    Win16PixelVec snap;
    int snap_w, snap_h, x, y;
    log_call("ScrollWindow");
    win = find_window(w);
    if (!win || !win->surface) return;
    client.left = 0;
    client.top = 0;
    client.right = (int16_t)win->surface->width;
    client.bottom = (int16_t)win->surface->height;
    src = scroll ? *scroll : client;
    dst_clip = clip ? *clip : client;
    SL_VEC_INIT(snap);
    SL_VEC_ASSIGN(snap, win->surface->pixels);
    snap_w = win->surface->width;
    snap_h = win->surface->height;
    for (y = src.top; y < src.bottom; ++y)
        for (x = src.left; x < src.right; ++x) {
            int tx = x + dx, ty = y + dy;
            if (tx < dst_clip.left || tx >= dst_clip.right ||
                ty < dst_clip.top || ty >= dst_clip.bottom)
                continue;
            if (tx < 0 || ty < 0 || tx >= win->surface->width ||
                ty >= win->surface->height)
                continue;
            if (x < 0 || y < 0 || x >= snap_w || y >= snap_h)
                continue;
            win->surface->pixels.data[(size_t)ty *
                                          (size_t)win->surface->width +
                                      (size_t)tx] =
                snap.data[(size_t)y * (size_t)snap_w + (size_t)x];
        }
    SL_VEC_FREE(snap);
    invalidate_window(win, &client, false);
}
void Win16_InvalidateRect(Hwnd w, const Win16Rect* r, Win16_Bool erase) {
    log_call("InvalidateRect");
    Window *win = find_window(w);
    if (win) invalidate_window(win, r, erase);
}
void Win16_InvalidateRgn(Hwnd w, Hrgn rgn, Win16_Bool erase) {
    log_call("InvalidateRgn");
    Window* win = find_window(w);
    if (!win) return;
    GdiObj *o = find_gdi(rgn);
    invalidate_window(win, o ? &o->rect : NULL, erase);
}
void Win16_ValidateRgn(Hwnd w, Hrgn rgn) {
    log_call("ValidateRgn");
    Window* win = find_window(w);
    if (!win) return;
    GdiObj *o = find_gdi(rgn);
    if (!o || (o->rect.left <= win->invalid_rect.left &&
               o->rect.top <= win->invalid_rect.top &&
               o->rect.right >= win->invalid_rect.right &&
               o->rect.bottom >= win->invalid_rect.bottom)) {
        win->invalid = false;
        win->erase = false;
    }
}
int Win16_GetUpdateRgn(Hwnd w, Hrgn rgn, Win16_Bool erase) {
    log_call("GetUpdateRgn");
    (void)erase;
    Window* win = find_window(w);
    GdiObj *o = find_gdi(rgn);
    if (!win || !o) return 0;  /* ERROR */
    if (!win->invalid) { memset(&o->rect, 0, sizeof o->rect); return 1; }  /* NULLREGION */
    o->rect = win->invalid_rect;
    return 2;  /* SIMPLEREGION */
}
void Win16_UpdateWindow(Hwnd w) {
    log_call("UpdateWindow");
    Window* win = find_window(w);
    if (!win || !win->invalid) return;
    win->invalid = false;  /* clear first: paint proc may re-invalidate */
    win->erase = false;
    send_internal(w, kWmPaint, 0, 0);
}
Hdc Win16_BeginPaint(Hwnd w, Win16PaintStruct *ps) {
    Window *win;
    Hdc dc;
    log_call("BeginPaint");
    win = find_window(w);
    if (!win) return 0;
    dc = make_dc(w, false);
    win = find_window(w);
    if (ps) {
        Win16PaintStruct_init(ps);
        ps->hdc = dc;
        ps->erase = win->erase;
        if (win->invalid) {
            ps->paint = win->invalid_rect;
        } else {
            ps->paint.left = 0;
            ps->paint.top = 0;
            ps->paint.right =
                (int16_t)(win->rect.right - win->rect.left);
            ps->paint.bottom =
                (int16_t)(win->rect.bottom - win->rect.top);
        }
        if (win->erase && win->surface) {
            Dc *d = find_dc(dc);
            if (d)
                dc_fill_rect(d, ps->paint, window_background_rgba(win));
        }
    }
    win->invalid = false;
    win->erase = false;
    return dc;
}
void Win16_EndPaint(Hwnd w, const Win16PaintStruct *ps) {
    log_call("EndPaint");
    (void)w;
    if (ps) DcMap_erase(&state()->dcs, ps->hdc);
}
int Win16_FillRect(Hdc dc, const Win16Rect* r, Hbrush brush) {
    log_call("FillRect");
    Dc* d = find_dc(dc);
    if (!d || !r) return 0;
    OptDWord color = brush_rgba(d, brush);
    if (!color.has) return 0;
    dc_fill_rect(d, *r, color.value);
    return 1;
}
void Win16_InvertRect(Hdc dc, const Win16Rect* r) {
    log_call("InvertRect");
    Dc* d = find_dc(dc);
    if (!d || !r || !d->surface) return;
    for (int y = r->top; y < r->bottom; ++y)
        for (int x = r->left; x < r->right; ++x) {
            DWord cur = Win16Surface_at(d->surface, x, y);
            if (cur) dc_put_pixel(d, x, y, cur ^ 0x00ffffffu);
        }
}
Hdc Win16_GetDC(Hwnd w) {
    log_call("GetDC");
    if (w == 0) w = desktop_window();
    if (!find_window(w)) return 0;
    return make_dc(w, false);
}
int Win16_ReleaseDC(Hwnd w, Hdc dc) {
    log_call("ReleaseDC");
    (void)w;
    return DcMap_erase(&state()->dcs, dc) ? 1 : 0;
}
Win16_Bool Win16_PeekMessage(Win16Msg* msg, Hwnd w, Word lo, Word hi, Word remove) {
    log_call("PeekMessage");
    return peek_internal(msg, w, lo, hi, (remove & 1) != 0);  /* PM_REMOVE */
}
Win16_Bool Win16_GetMessage(Win16Msg *msg, Hwnd w, Word lo, Word hi) {
    size_t i;
    log_call("GetMessage");
    pump_timers();
    for (i = 0; i < state()->queue.size; ++i) {
        Win16Msg *m = &state()->queue.data[i];
        if (m->message == kWmQuit) {
            if (msg) *msg = *m;
            state()->quit = true;
            state()->quit_code = m->w_param;
            SL_VEC_ERASE(state()->queue, i);
            return false;  /* WINMAIN loop exits on WM_QUIT */
        }
        if (!msg_matches(m, w, lo, hi)) continue;
        if (msg) *msg = *m;
        SL_VEC_ERASE(state()->queue, i);
        return true;
    }
    /* Non-blocking divergence (session 3, kept): Win16 blocks here.
     * The platform backend owns blocking; it must wait for input /
     * timer expiry and re-call, or WINMAIN's loop will spin. */
    return false;
}
void Win16_PostQuitMessage(int code) {
    log_call("PostQuitMessage");
    Win16Msg m; Win16Msg_init(&m);
    m.message = kWmQuit;
    m.w_param = (Word)code;
    post_internal(&m);
}
Win16_Bool Win16_TranslateMessage(const Win16Msg* msg) {
    log_call("TranslateMessage");
    if (!msg || (msg->message != kWmKeyDown &&
                 msg->message != kWmSysKeyDown))
        return false;
    Word vk = msg->w_param;
/* US-layout character mapping (the original ran under the user's */
/* Windows keyboard layout; a full layout table is backend work). */
/* Letters honour Shift XOR CapsLock; digits/punctuation honour */
/* Shift.  Ctrl+letter produces control codes 1-26 as in Win16. */
    bool shift = key_down(kVkShift);
    bool caps = key_toggled(kVkCapital);
    Word ch = 0;
    if (vk >= 'A' && vk <= 'Z') {
        if (key_down(kVkControl)) ch = (Word)(vk - 'A' + 1);
        else ch = (shift != caps) ? vk : (Word)(vk - 'A' + 'a');
    } else if (vk >= '0' && vk <= '9') {
        static const char shifted[] = ")!@#$%^&*(";
        ch = shift ? (Word)shifted[vk - '0'] : vk;
    } else {
        typedef struct { Word vk; char plain; char shifted; } Punct;
        static const Punct punct[] = {
            {0xba, ';', ':'}, {0xbb, '=', '+'}, {0xbc, ',', '<'},
            {0xbd, '-', '_'}, {0xbe, '.', '>'}, {0xbf, '/', '?'},
            {0xc0, '`', '~'}, {0xdb, '[', '{'}, {0xdc, '\\', '|'},
            {0xdd, ']', '}'}, {0xde, '\'', '"'}};
        size_t pi;
        for (pi = 0; pi < sizeof punct / sizeof punct[0]; ++pi)
            if (punct[pi].vk == vk)
                ch = (Word)(shift ? punct[pi].shifted : punct[pi].plain);
        if (vk == kVkSpace || vk == kVkReturn || vk == kVkBack ||
            vk == kVkTab || vk == kVkEscape)
            ch = vk;
    }
    if (ch == 0) return false;
    Win16Msg m; Win16Msg_init(&m);
    m.hwnd = msg->hwnd;
    m.message = msg->message == kWmSysKeyDown ? kWmSysChar : kWmChar;
    m.w_param = ch;
    m.l_param = msg->l_param;
    post_internal(&m);
    return true;
}
Win16_Long Win16_DispatchMessage(const Win16Msg* msg) {
    log_call("DispatchMessage");
    if (!msg) return 0;
    return dispatch_internal(msg);
}
Win16_Long Win16_SendMessage(Hwnd w, Word msg, Word wp, Win16_Long lp) {
    log_call("SendMessage");
    return send_internal(w, msg, wp, lp);
}
Word Win16_RegisterWindowMessage(const char *name) {
    Word *found;
    Word id;
    log_call("RegisterWindowMessage");
    found = RegisteredMsgMap_find(&state()->registered_msgs,
                                  name ? name : "");
    if (found) return *found;
    id = (Word)(0xc000 + state()->registered_msgs.size);
    *RegisteredMsgMap_get_or_insert(&state()->registered_msgs,
                                    name ? name : "") = id;
    return id;
}
int Win16_TranslateAccelerator(Hwnd w, Haccel accel, Win16Msg *msg) {
    AccelEntryVec *entries;
    bool is_char;
    size_t i;
    log_call("TranslateAccelerator");
    if (!msg || (msg->message != kWmKeyDown &&
                 msg->message != kWmSysKeyDown &&
                 msg->message != kWmChar && msg->message != kWmSysChar))
        return 0;
    entries = AcceleratorMap_find(&state()->accelerators, accel);
    if (!entries) return 0;
    is_char = msg->message == kWmChar || msg->message == kWmSysChar;
    for (i = 0; i < entries->size; ++i) {
        AccelEntry *e = &entries->data[i];
        Win16Msg cmd;
        /* FVIRTKEY entries match WM_KEYDOWN vk codes; ASCII entries
         * match WM_CHAR characters.  Modifier state must match
         * exactly (Win16 semantics), Alt arrives as WM_SYSKEYDOWN. */
        if (e->virtkey == is_char) continue;
        if (e->vk != msg->w_param) continue;
        if (e->ctrl != key_down(kVkControl) ||
            e->alt != key_down(kVkMenu) || e->shift != key_down(kVkShift))
            continue;
        Win16Msg_init(&cmd);
        cmd.hwnd = w ? w : msg->hwnd;
        cmd.message = kWmCommand;
        cmd.w_param = e->cmd;
        cmd.l_param = (Win16_Long)1 << 16;  /* HIWORD(lParam)=1: accelerator */
        post_internal(&cmd);
        return 1;
    }
    return 0;
}
Word Win16_SetTimer(Hwnd w, Word id, Word elapse_ms, TimerProc proc) {
    Word tid;
    ShimTimer *t;
    log_call("SetTimer");
    if (w && !find_window(w)) return 0;
    tid = id;
    if (tid == 0) {
        tid = 1;
        while (TimerMap_find(&state()->timers, w, tid)) ++tid;
    }
    t = TimerMap_get_or_insert(&state()->timers, w, tid);
    t->elapse_ms = (Word)sl_max_i(elapse_ms, 1);
    t->proc = proc;
    t->next_due = now_ms() + t->elapse_ms;
    return tid;
}
Win16_Bool Win16_KillTimer(Hwnd w, Word id) {
    log_call("KillTimer");
    return TimerMap_erase(&state()->timers, w, id);
}
DWord Win16_GetTickCount(void) {
    log_call("GetTickCount");
    return (DWord)now_ms();
}
int Win16_GetAsyncKeyState(int vk) {
    log_call("GetAsyncKeyState");
    return key_down(vk) ? (int)0x8000 : 0;
}
int Win16_GetKeyState(int vk) {
    int v;
    log_call("GetKeyState");
    v = key_down(vk) ? (int)0x8000 : 0;
    if (key_toggled(vk)) v |= 1;  /* toggled (CapsLock etc.) */
    return v;
}

/* ---- KEYBOARD ---- */
Word Win16_MapVirtualKey(Word code, Word mode) {
    log_call("MapVirtualKey");
/* US set-1 scan codes for the keys the game polls; layout beyond */
/* this table is backend work (documented approximation). */
    typedef struct { Word vk; Word scan; } VkScan;
    static const VkScan table[] = {
        {kVkEscape, 0x01}, {'1', 0x02}, {'2', 0x03}, {'3', 0x04},
        {'4', 0x05}, {'5', 0x06}, {'6', 0x07}, {'7', 0x08},
        {'8', 0x09}, {'9', 0x0a}, {'0', 0x0b}, {kVkBack, 0x0e},
        {kVkTab, 0x0f}, {'Q', 0x10}, {'W', 0x11}, {'E', 0x12},
        {'R', 0x13}, {'T', 0x14}, {'Y', 0x15}, {'U', 0x16},
        {'I', 0x17}, {'O', 0x18}, {'P', 0x19}, {kVkReturn, 0x1c},
        {kVkControl, 0x1d}, {'A', 0x1e}, {'S', 0x1f}, {'D', 0x20},
        {'F', 0x21}, {'G', 0x22}, {'H', 0x23}, {'J', 0x24},
        {'K', 0x25}, {'L', 0x26}, {kVkShift, 0x2a}, {'Z', 0x2c},
        {'X', 0x2d}, {'C', 0x2e}, {'V', 0x2f}, {'B', 0x30},
        {'N', 0x31}, {'M', 0x32}, {kVkMenu, 0x38}, {kVkSpace, 0x39},
        {kVkCapital, 0x3a}, {0x70, 0x3b}, {0x71, 0x3c}, {0x72, 0x3d},
        {0x73, 0x3e}, {0x74, 0x3f}, {0x75, 0x40}, {0x76, 0x41},
        {0x77, 0x42}, {0x78, 0x43}, {0x79, 0x44}, {0x7a, 0x45},
        {kVkUp, 0x48}, {kVkLeft, 0x4b}, {kVkRight, 0x4d},
        {kVkDown, 0x50}, {kVkInsert, 0x52}, {kVkDelete, 0x53}};
    if (mode == 0) {  /* scan code -> VK */
        size_t i;
        for (i = 0; i < sizeof table / sizeof table[0]; ++i)
            if (table[i].scan == code) return table[i].vk;
        return 0;
    }
    if (mode == 1) {  /* VK -> scan code */
        size_t i;
        for (i = 0; i < sizeof table / sizeof table[0]; ++i)
            if (table[i].vk == code) return table[i].scan;
        return 0;
    }
    if (mode == 2) {  /* VK -> character (unshifted) */
        if ((code >= 'A' && code <= 'Z') || (code >= '0' && code <= '9'))
            return code;
        if (code == kVkReturn || code == kVkBack || code == kVkTab ||
            code == kVkSpace || code == kVkEscape)
            return code;
        return 0;
    }
    return 0;
}

/* ---- USER (resources, dialogs, menus, palette selection) ---- */
Hcursor Win16_LoadCursor(Hinstance inst, const char* name) { log_call("LoadCursor"); (void)inst; return resource_handle("cursor", name); }
Hicon Win16_LoadIcon(Hinstance inst, const char* name) { log_call("LoadIcon"); (void)inst; return resource_handle("icon", name); }
Haccel Win16_LoadAccelerators(Hinstance inst, const char* name) { log_call("LoadAccelerators"); (void)inst; return resource_handle("accel", name); }
Hcursor Win16_SetCursor(Hcursor c) { log_call("SetCursor"); Hcursor prev = state()->cursor; state()->cursor = c; return prev; }
void Win16_GetCursorPos(Win16Point* p) { log_call("GetCursorPos"); if (p) *p = state()->cursor_pos; }
void Win16_SetCursorPos(int x, int y) { log_call("SetCursorPos"); state()->cursor_pos.x = (int16_t)x; state()->cursor_pos.y = (int16_t)y; }
Win16_Bool Win16_SwapMouseButton(Win16_Bool swap) { log_call("SwapMouseButton"); bool prev = state()->mouse_swapped; state()->mouse_swapped = swap; return prev; }
int Win16_GetSystemMetrics(int index) { log_call("GetSystemMetrics"); return system_metric(index); }
DWord Win16_GetSysColor(int index) { log_call("GetSysColor"); return sys_color(index); }
void Win16_SetSysColors(int count, const int* elements, const DWord* colors) {
    log_call("SetSysColors");
    if (!elements || !colors) return;
    for (int i = 0; i < count; ++i)
        *SysColorMap_get_or_insert(&state()->sys_color_overrides,
                                   elements[i]) = colors[i];
}
int Win16_MessageBox(Hwnd parent, const char *text, const char *caption,
               Word type) {
    SlString line;
    log_call("MessageBox");
    sl_string_assign(&state()->last_message_box, text ? text : "");
    sl_string_init(&line);
    sl_string_assign(&line, "Win16_MessageBox[");
    sl_string_append(&line, caption ? caption : "");
    sl_string_append(&line, "]: ");
    sl_string_append(&line, text ? text : "");
    log_line(sl_string_cstr(&line));
    sl_string_free(&line);
    if (state()->msgbox_handler.fn)
        return state()->msgbox_handler.fn(state()->msgbox_handler.ctx,
                                          parent, text, caption, type);
    return 1;  /* IDOK default; backend handler supplies real UI */
}
void Win16_MessageBeep(Word type) {
    log_call("MessageBeep");
    if (state()->beep_handler.fn)
        state()->beep_handler.fn(state()->beep_handler.ctx, type);
}
Win16_Bool Win16_WinHelp(Hwnd w, const char *file, Word cmd, DWord data) {
    SlString line;
    log_call("WinHelp");
    sl_string_assign(&state()->last_help_file, file ? file : "");
    sl_string_init(&line);
    sl_string_assign(&line, "Win16_WinHelp: ");
    sl_string_append(&line, file ? file : "");
    log_line(sl_string_cstr(&line));
    sl_string_free(&line);
    if (state()->help_handler.fn)
        return state()->help_handler.fn(state()->help_handler.ctx, w,
                                        file, cmd, data);
    return true;  /* recorded; help rendering is backend work */
}
int wvsprintf(char* buf, const char* fmt, va_list args) {
    log_call("wvsprintf");
    if (!buf || !fmt) return 0;
    /* Bounded at the Win16 segment limit (item 3, above):
     * vsnprintf truncates at 65535 chars + NUL instead of the
     * unbounded vsprintf.  Return is the would-be length, as
     * vsnprintf defines; identical to vsprintf's when the
     * result fits, which every real Win16 caller ensured. */
    return vsnprintf(buf, SHIM_STR_MAX + 1u, fmt, args);
}
const char* Win16_AnsiPrev(const char* start, const char* cur) {
    log_call("AnsiPrev");
    if (!start || !cur || cur <= start) return start;
    return cur - 1;
}
Win16_Bool Win16_IntersectRect(Win16Rect* dst, const Win16Rect* a, const Win16Rect* b) {
    log_call("IntersectRect");
    return intersect_rect(dst, a, b);
}
Win16_Bool Win16_EqualRect(const Win16Rect* a, const Win16Rect* b) {
    log_call("EqualRect");
    return a && b && a->left == b->left && a->top == b->top &&
           a->right == b->right && a->bottom == b->bottom;
}

/* --- Session 6: dialog rendering (see win16_shim.h) --- */

static void surf_fill(Win16Surface *s, int x, int y, int w, int h, DWord c) {
    /* Sweep 5: clip in int64 (y+h / x+w overflowed int) and never
     * write past the pixel buffer a crafted surface claims. */
    if (!s || s->width <= 0 || s->height <= 0) return;
    const int64_t x0 = x > 0 ? x : 0;
    const int64_t y0 = y > 0 ? y : 0;
    int64_t x1 = (int64_t)x + w;
    int64_t y1 = (int64_t)y + h;
    if (x1 > s->width) x1 = s->width;
    if (y1 > s->height) y1 = s->height;
    for (int64_t yy = y0; yy < y1; ++yy)
        for (int64_t xx = x0; xx < x1; ++xx) {
            const size_t at = (size_t)yy * (size_t)s->width + (size_t)xx;
            if (at < s->pixels.size) s->pixels.data[at] = c;
        }
}
static void surf_frame(Win16Surface *s, int x, int y, int w, int h, DWord c) {
    if (w <= 0 || h <= 0) return;
    surf_fill(s, x, y, w, 1, c);
    surf_fill(s, x, y + h - 1, w, 1, c);
    surf_fill(s, x, y, 1, h, c);
    surf_fill(s, x + w - 1, y, 1, h, c);
}
static void surf_raised(Win16Surface *s, int x, int y, int w, int h,
                 const Win16DialogRenderOptions *o) {
    surf_fill(s, x, y, w, h, o->face);
    surf_fill(s, x, y, w, 1, o->light);
    surf_fill(s, x, y, 1, h, o->light);
    surf_fill(s, x, y + h - 1, w, 1, o->dark);
    surf_fill(s, x + w - 1, y, 1, h, o->dark);
    surf_fill(s, x + 1, y + h - 2, w - 2, 1, o->shadow);
    surf_fill(s, x + w - 2, y + 1, 1, h - 2, o->shadow);
}
static void surf_sunken(Win16Surface *s, int x, int y, int w, int h,
                 const Win16DialogRenderOptions *o, DWord bg) {
    surf_fill(s, x, y, w, h, bg);
    surf_fill(s, x, y, w, 1, o->shadow);
    surf_fill(s, x, y, 1, h, o->shadow);
    surf_fill(s, x, y + h - 1, w, 1, o->light);
    surf_fill(s, x + w - 1, y, 1, h, o->light);
    surf_frame(s, x + 1, y + 1, w - 2, h - 2, o->dark);
}
/* Strip '&' mnemonic markers ('&&' -> '&'); returns mnemonic index */
/* in the stripped string, or -1. */
static int strip_mnemonic(const char *in, SlString *out) {
    size_t i, n;
    int mnemonic = -1;
    sl_string_clear(out);
    n = strlen(in);
    for (i = 0; i < n; ++i) {
        if (in[i] == '&' && i + 1 < n) {
            if (in[i + 1] == '&') {
                sl_string_push(out, '&');
                ++i;
            } else {
                mnemonic = (int)out->size;
            }
            continue;
        }
        sl_string_push(out, in[i]);
    }
    return mnemonic;
}
static void draw_label(Win16Surface *s, int x, int y, const char *raw,
                DWord fg, const Win16DialogRenderOptions *o,
                int max_w) {
    SlString text;
    int mnemonic, fit;
    sl_string_init(&text);
    mnemonic = strip_mnemonic(raw, &text);
    fit = o->char_w > 0 ? sl_max_i(0, max_w / o->char_w) : 0;
    if ((int)text.size > fit)
        sl_string_assign_n(&text, text.data, (size_t)fit);
    shim_surface_draw_text(s, x, y, sl_string_cstr(&text),
                           (int)text.size, fg, o->char_w, o->char_h);
    if (mnemonic >= 0 && mnemonic < (int)text.size)
        surf_fill(s, x + mnemonic * o->char_w, y + o->char_h - 1,
                  o->char_w - 1, 1, fg);
    sl_string_free(&text);
}
static int label_width(const char *raw, const Win16DialogRenderOptions *o) {
    SlString text;
    int w;
    sl_string_init(&text);
    strip_mnemonic(raw, &text);
    w = (int)text.size * o->char_w;
    sl_string_free(&text);
    return w;
}


int shim_surface_draw_text(Win16Surface *surface, int x, int y,
                           const char* text, int len, DWord fg,
                           int char_w, int char_h) {
    if (!text || len <= 0 || char_w <= 0 || char_h <= 0) return 0;
    for (int i = 0; i < len; ++i) {
        const uint8_t *glyph = glyph_rows(text[i]);
        int cell_x = x + i * char_w;
        int gw = sl_max_i(1, char_w - 2), gh = sl_max_i(1, char_h - 4);
        for (int gy = 0; gy < 7; ++gy)
            for (int gx = 0; gx < 5; ++gx) {
                if (!(glyph[gy] & (1u << (4 - gx)))) continue;
                int px0 = cell_x + 1 + gx * gw / 5;
                int px1 = cell_x + 1 + (gx + 1) * gw / 5;
                int py0 = y + 2 + gy * gh / 7;
                int py1 = y + 2 + (gy + 1) * gh / 7;
                surf_fill(surface, px0, py0,
                          sl_max_i(1, px1 - px0),
                          sl_max_i(1, py1 - py0), fg);
            }
    }
    return len * char_w;
}

void shim_render_dialog_template(
    Win16Surface *surface, const Win16DialogTemplate *dialog,
    const Win16DialogRenderOptions *o) {
    int dx = o->origin_x, dy = o->origin_y;
    int dw = shim_dialog_pixels(dialog->cx, o->scale_x);
    int dh = shim_dialog_pixels(dialog->cy, o->scale_y);
    size_t item_index;
    surf_fill(surface, dx, dy, dw, dh, o->face);
    surf_frame(surface, dx, dy, dw, dh, o->dark);
    surf_frame(surface, dx + 1, dy + 1, dw - 2, dh - 2, o->light);
    /* WS_CAPTION (0x00c00000) or a non-empty caption gets a title bar. */
    if (o->draw_caption &&
        ((dialog->style & 0x00c00000u) || dialog->caption.size != 0)) {
        int bar_h = sl_min_i(dh, o->char_h + 5);
        surf_fill(surface, dx + 2, dy + 2, dw - 4, bar_h, o->caption_bg);
        draw_label(surface, dx + 5,
                   dy + 2 + sl_max_i(0, (bar_h - o->char_h) / 2),
                   sl_string_cstr(&dialog->caption), o->caption_text, o,
                   dw - 10);
    }
    for (item_index = 0; item_index < dialog->items.size;
         ++item_index) {
        const Win16DialogItemTemplate *item =
            &dialog->items.data[item_index];
        const Win16DialogControlState *st = NULL;
        size_t ci;
        SlString text;
        int x, y, w, h, ty;
        bool disabled;
        DWord fg;
        for (ci = 0; ci < o->controls.size; ++ci)
            if (o->controls.data[ci].id == item->id) {
                st = &o->controls.data[ci];
                break;
            }
        sl_string_init(&text);
        sl_string_assign(&text, sl_string_cstr(
            st && st->has_text ? &st->text : &item->text));
        x = dx + shim_dialog_pixels(item->x, o->scale_x);
        y = dy + shim_dialog_pixels(item->y, o->scale_y);
        w = shim_dialog_pixels(item->cx, o->scale_x);
        h = shim_dialog_pixels(item->cy, o->scale_y);
        if (w <= 0 || h <= 0) {
            sl_string_free(&text);
            continue;
        }
        ty = y + sl_max_i(0, (h - o->char_h) / 2);
        disabled = (item->style & 0x08000000u) != 0;  /* WS_DISABLED */
        fg = disabled ? o->shadow : o->text;
        switch (item->class_atom) {
            case 0x80: {  /* BUTTON, BS_* in low nibble */
                int bs = (int)(item->style & 0x0f);
                if (bs == 7) {  /* BS_GROUPBOX */
                    surf_frame(surface, x, y + o->char_h / 2, w,
                               h - o->char_h / 2, o->shadow);
                    surf_fill(surface, x + 6, y, label_width(sl_string_cstr(&text), o) + 4,
                              o->char_h, o->face);
                    draw_label(surface, x + 8, y, sl_string_cstr(&text), fg, o, w - 12);
                } else if (bs == 2 || bs == 3 || bs == 5 ||
                           bs == 4 || bs == 9) {  /* check / radio */
                    int box = sl_min_i(13, h);
                    int by = y + sl_max_i(0, (h - box) / 2);
                    if (bs == 4 || bs == 9) {  /* radio: ring + dot */
                        surf_frame(surface, x + 1, by + 1, box - 2,
                                   box - 2, o->dark);
                        surf_fill(surface, x + 2, by + 2, box - 4,
                                  box - 4, o->field_bg);
                        if (st && st->check)
                            surf_fill(surface, x + box / 2 - 2,
                                      by + box / 2 - 2, 4, 4, o->dark);
                    } else {
                        surf_sunken(surface, x, by, box, box, o,
                                    o->field_bg);
                        if (st && st->check == 1) {  /* check mark */
                            for (int i = 0; i < box - 6; ++i) {
                                surf_fill(surface, x + 3 + i,
                                          by + box / 2 + (i < 3 ? i : 6 - i),
                                          2, 2, o->dark);
                            }
                        } else if (st && st->check == 2) {
                            surf_fill(surface, x + 3, by + 3, box - 6,
                                      box - 6, o->shadow);
                        }
                    }
                    draw_label(surface, x + box + 4, ty, sl_string_cstr(&text), fg, o,
                               w - box - 6);
                } else {  /* push / default-push / owner-draw fallback */
                    surf_raised(surface, x, y, w, h, o);
                    if (bs == 1) surf_frame(surface, x + 1, y + 1,
                                            w - 2, h - 2, o->dark);
                    int tx = x + sl_max_i(0, (w - label_width(sl_string_cstr(&text), o)) / 2);
                    draw_label(surface, tx, ty, sl_string_cstr(&text), fg, o, w - 4);
                }
                break;
            }
            case 0x81: {  /* EDIT */
                surf_sunken(surface, x, y, w, h, o, o->field_bg);
                SlString shown;
                size_t si;
                sl_string_init(&shown);
                sl_string_assign(&shown, sl_string_cstr(&text));
                if (item->style & 0x0020u)  /* ES_PASSWORD */
                    for (si = 0; si < shown.size; ++si)
                        shown.data[si] = '*';
                draw_label(surface, x + 3, ty, sl_string_cstr(&shown),
                           fg, o, w - 6);
                sl_string_free(&shown);
                break;
            }
            case 0x82: {  /* STATIC, SS_* in low byte */
                int ss = (int)(item->style & 0xff);
                if (ss == 4 || ss == 5 || ss == 6) {  /* black/gray/white rect */
                    surf_fill(surface, x, y, w, h,
                              ss == 4 ? o->dark : ss == 5 ? o->shadow
                                                         : o->light);
                } else if (ss >= 7 && ss <= 9) {  /* frames */
                    surf_frame(surface, x, y, w, h,
                               ss == 7 ? o->dark : ss == 8 ? o->shadow
                                                           : o->light);
                } else if (ss == 3) {  /* SS_ICON placeholder */
                    surf_frame(surface, x, y, w, h, o->shadow);
                    draw_label(surface, x + 2, ty, "?", fg, o, w - 4);
                } else {
                    int tx = x;
                    if (ss == 1)  /* SS_CENTER */
                        tx = x + sl_max_i(0, (w - label_width(sl_string_cstr(&text), o)) / 2);
                    else if (ss == 2)  /* SS_RIGHT */
                        tx = x + sl_max_i(0, w - label_width(sl_string_cstr(&text), o));
                    draw_label(surface, tx, ty, sl_string_cstr(&text), fg, o, w);
                }
                break;
            }
            case 0x83: {  /* LISTBOX */
                surf_sunken(surface, x, y, w, h, o, o->field_bg);
                if (st) {
                    int rows = o->char_h > 0 ? (h - 4) / o->char_h : 0;
                    for (int i = 0; i < rows &&
                                    i < (int)st->items.size; ++i) {
                        int ry = y + 2 + i * o->char_h;
                        bool sel = i == st->cursel;
                        if (sel)
                            surf_fill(surface, x + 2, ry, w - 4,
                                      o->char_h, o->highlight);
                        draw_label(surface, x + 4, ry,
                                   sl_string_cstr(&st->items.data[i]),
                                   sel ? o->highlight_text : fg, o, w - 8);
                    }
                }
                break;
            }
            case 0x84: {  /* SCROLLBAR (SBS_VERT = 1) */
                surf_fill(surface, x, y, w, h, o->face);
                surf_frame(surface, x, y, w, h, o->shadow);
                bool vert = (item->style & 0x01u) != 0;
                int btn = vert ? sl_min_i(w, h / 2) : sl_min_i(h, w / 2);
                if (vert) {
                    surf_raised(surface, x, y, w, btn, o);
                    surf_raised(surface, x, y + h - btn, w, btn, o);
                    surf_raised(surface, x, y + btn, w, btn, o);
                } else {
                    surf_raised(surface, x, y, btn, h, o);
                    surf_raised(surface, x + w - btn, y, btn, h, o);
                    surf_raised(surface, x + btn, y, btn, h, o);
                }
                break;
            }
            case 0x85: {  /* COMBOBOX */
                surf_sunken(surface, x, y, w, h, o, o->field_bg);
                SlString shown;
                sl_string_init(&shown);
                sl_string_assign(&shown, sl_string_cstr(&text));
                if (st && st->cursel >= 0 &&
                    st->cursel < (int)st->items.size)
                    sl_string_assign(
                        &shown,
                        sl_string_cstr(&st->items.data[st->cursel]));
                int btn = sl_min_i(h, 16);
                draw_label(surface, x + 3, ty, sl_string_cstr(&shown),
                           fg, o, w - btn - 6);
                sl_string_free(&shown);
                surf_raised(surface, x + w - btn, y, btn, h, o);
                int cx = x + w - btn / 2, cy = y + h / 2;
                for (int i = 0; i < 4; ++i)
                    surf_fill(surface, cx - 4 + i, cy - 2 + i,
                              9 - 2 * i, 1, o->dark);
                break;
            }
            default:  /* named class: frame + caption */
                surf_frame(surface, x, y, w, h, o->shadow);
                draw_label(surface, x + 3, ty, sl_string_cstr(&text), fg, o, w - 6);
                break;
        }
        if (st && st->focused)
            surf_frame(surface, x + 2, y + 2, w - 4, h - 4, o->dark);
        sl_string_free(&text);
    }
}


/* Modal dialog: when a template was registered for this name/id */
/* (parsed from the user's own EXE, session 5), the dialog window */
/* and its child controls are built from it -- caption, geometry */
/* scaled from dialog units to pixels (session 6, default 2x2) and */
/* rendered into the dialog surface, control classes/text/ids wired */
/* into the dlg-item state Win16_SendDlgItemMessage reads.  Without a */
/* template the session-4 behaviour stands (blank 320x200 dialog). */
/* Either way the proc runs: WM_INITDIALOG, then queued messages */
/* addressed to the dialog, until Win16_EndDialog or the queue drains.  A */
/* real modal loop that blocks for user input is backend work. */
static void string_vec_insert(ShimStringVec *vec, size_t at,
                              const char *text) {
    SlString item;
    SL_VEC_RESERVE(*vec, vec->size + 1);
    memmove(&vec->data[at + 1], &vec->data[at],
            (vec->size - at) * sizeof *vec->data);
    vec->size++;
    sl_string_init(&item);
    sl_string_assign(&item, text);
    vec->data[at] = item;
}
static void string_vec_clear(ShimStringVec *vec) {
    size_t i;
    for (i = 0; i < vec->size; ++i) sl_string_free(&vec->data[i]);
    SL_VEC_CLEAR(*vec);
}
static const char *dialog_class_name(const Win16DialogItemTemplate *item) {
    if (item->class_name.size != 0)
        return sl_string_cstr(&item->class_name);
    switch (item->class_atom) {
        case 0x80: return "BUTTON";
        case 0x81: return "EDIT";
        case 0x82: return "STATIC";
        case 0x83: return "LISTBOX";
        case 0x84: return "SCROLLBAR";
        case 0x85: return "COMBOBOX";
        default: return "DLGITEM";
    }
}
static int run_dialog(const char *templ, Hwnd parent, DlgProc proc,
               const Win16DialogTemplate *parsed_arg) {
    /* Deep copy: the proc may register templates (reallocating the
     * map) or reset state while the dialog runs. */
    Win16DialogTemplate parsed_copy;
    const Win16DialogTemplate *parsed = NULL;
    const int scale_x = 2, scale_y = 2;
    Hwnd dlg;
    int guard, result;
    if (!proc) return -1;
    Win16DialogTemplate_init(&parsed_copy);
    if (parsed_arg) {
        Win16DialogTemplate_assign(&parsed_copy, parsed_arg);
        parsed = &parsed_copy;
    } else {
        Win16DialogTemplate *found = DialogTemplateMap_find(
            &state()->dialog_templates, templ ? templ : "");
        if (found) {
            Win16DialogTemplate_assign(&parsed_copy, found);
            parsed = &parsed_copy;
        }
    }
    /* Session 6: dialog units scale to pixels (default 2x2, see
     * Win16DialogRenderOptions) for both window geometry and
     * rendering. */
    dlg = create_window_internal(
        "DIALOG",
        parsed && parsed->caption.size != 0
            ? sl_string_cstr(&parsed->caption)
            : (templ ? templ : ""),
        0x10000000L, parsed ? parsed->x * scale_x : 0,
        parsed ? parsed->y * scale_y : 0,
        parsed ? parsed->cx * scale_x : 320,
        parsed ? parsed->cy * scale_y : 200, parent, 0, 0, false);
    if (parsed) {
        Window *win = find_window(dlg);
        size_t i;
        if (win && win->surface) {
            Win16DialogRenderOptions opts;
            Win16DialogRenderOptions_init(&opts);
            opts.scale_x = scale_x;
            opts.scale_y = scale_y;
            shim_render_dialog_template(win->surface, parsed, &opts);
            Win16DialogRenderOptions_free(&opts);
        }
        for (i = 0; i < parsed->items.size; ++i) {
            const Win16DialogItemTemplate *item =
                &parsed->items.data[i];
            Hwnd child = create_window_internal(
                dialog_class_name(item), sl_string_cstr(&item->text),
                (Win16_Long)item->style, item->x * scale_x,
                item->y * scale_y, item->cx * scale_x,
                item->cy * scale_y, dlg, 0, 0, false);
            DlgItemState *st;
            *DlgItemMap_get_or_insert(&state()->dlg_items, dlg,
                                      item->id) = child;
            st = DlgItemStateMap_get_or_insert(
                &state()->dlg_items_state, dlg, item->id);
            sl_string_assign(&st->text, sl_string_cstr(&item->text));
            /* BS_AUTOCHECKBOX/radio initial state is unchecked in
             * Win16; check state is proc-driven from here. */
        }
    }
    DialogEndedSet_erase(&state()->dialog_ended, dlg);
    DialogResultMap_erase(&state()->dialog_result, dlg);
    proc(dlg, kWmInitDialog, (Word)parent, 0);
    for (guard = 0;
         guard < 1000 && !DialogEndedSet_contains(&state()->dialog_ended,
                                                  dlg);
         ++guard) {
        size_t i;
        bool found = false;
        Win16Msg m;
        pump_timers();
        for (i = 0; i < state()->queue.size; ++i)
            if (state()->queue.data[i].hwnd == dlg) {
                found = true;
                break;
            }
        if (!found) break;
        m = state()->queue.data[i];
        SL_VEC_ERASE(state()->queue, i);
        proc(dlg, m.message, m.w_param, m.l_param);
    }
    {
        int *res = DialogResultMap_find(&state()->dialog_result, dlg);
        result = DialogEndedSet_contains(&state()->dialog_ended, dlg) &&
                         res
                     ? *res
                     : -1;
    }
    destroy_window_internal(dlg);
    Win16DialogTemplate_free(&parsed_copy);
    return result;
}

int Win16_DialogBox(Hinstance inst, const char *templ, Hwnd parent,
              DlgProc proc) {
    SlString line;
    log_call("DialogBox");
    (void)inst;
    sl_string_init(&line);
    sl_string_assign(&line, "Win16_DialogBox: ");
    sl_string_append(&line, templ ? templ : "");
    log_line(sl_string_cstr(&line));
    sl_string_free(&line);
    return run_dialog(templ, parent, proc, NULL);
}
int Win16_DialogBoxIndirect(Hinstance inst, const void *templ, Hwnd parent,
                      DlgProc proc) {
    log_call("DialogBoxIndirect");
    (void)inst;
    /* The Win16 signature carries no length, so raw bytes cannot be
     * parsed safely here; if this pointer was registered through
     * shim_register_dialog_template the template is found by the
     * "(indirect)" key, otherwise use
     * shim_dialog_box_indirect_bytes with an explicit span. */
    (void)templ;
    return run_dialog("(indirect)", parent, proc, NULL);
}
void Win16_EndDialog(Hwnd dlg, int result) {
    log_call("EndDialog");
    if (!find_window(dlg)) return;  /* hunt 4: no state for dead dlg */
    *DialogResultMap_get_or_insert(&state()->dialog_result, dlg) =
        result;
    DialogEndedSet_insert(&state()->dialog_ended, dlg);
}
Win16_Long Win16_SendDlgItemMessage(Hwnd dlg, int id, Word msg, Word wp, Win16_Long lp) {
    DlgItemState *st;
    log_call("SendDlgItemMessage");
    if (!find_window(dlg)) return 0;  /* hunt 4: see EndDialog */
    st = DlgItemStateMap_get_or_insert(&state()->dlg_items_state, dlg,
                                       id);
    /* Control messages the hand-rolled file dialogs rely on.  String
     * pointers travel in lp as flat addresses (port divergence from
     * Win16 far pointers, same as wvsprintf). */
    switch (msg) {
        case 0x000c:  /* WM_SETTEXT */
            sl_string_assign(&st->text,
                             lp ? (const char *)(uintptr_t)lp : "");
            return 1;
        case 0x000d:  /* WM_GETTEXT */
            return lp ? copy_str_int((char *)(uintptr_t)lp, wp,
                                     &st->text)
                      : 0;
        case 0x000e:  /* WM_GETTEXTLENGTH */
            return (Win16_Long)st->text.size;
        case 0x0180:  /* LB_ADDSTRING */
        case 0x0143: {  /* CB_ADDSTRING */
            SlString item;
            sl_string_init(&item);
            sl_string_assign(&item,
                             lp ? (const char *)(uintptr_t)lp : "");
            SL_VEC_PUSH(st->items, item);
            return (Win16_Long)st->items.size - 1;
        }
        case 0x0181:  /* LB_INSERTSTRING */
        case 0x014a: {  /* CB_INSERTSTRING */
            size_t at = wp == (Word)-1
                            ? st->items.size
                            : sl_min_sz(wp, st->items.size);
            string_vec_insert(&st->items, at,
                              lp ? (const char *)(uintptr_t)lp : "");
            return (Win16_Long)at;
        }
        case 0x0182:  /* LB_DELETESTRING */
        case 0x0144:  /* CB_DELETESTRING */
            if (wp >= st->items.size) return -1;
            sl_string_free(&st->items.data[wp]);
            SL_VEC_ERASE(st->items, wp);
            return (Win16_Long)st->items.size;
        case 0x0184:  /* LB_RESETCONTENT */
        case 0x014b:  /* CB_RESETCONTENT */
            string_vec_clear(&st->items);
            st->cursel = -1;
            return 0;
        case 0x018b:  /* LB_GETCOUNT */
        case 0x0146:  /* CB_GETCOUNT */
            return (Win16_Long)st->items.size;
        case 0x0188:  /* LB_GETCURSEL */
        case 0x0147:  /* CB_GETCURSEL */
            return st->cursel;
        case 0x0186:  /* LB_SETCURSEL */
        case 0x014e:  /* CB_SETCURSEL */
            st->cursel =
                (wp == (Word)-1 || wp >= st->items.size) ? -1 : wp;
            return st->cursel;
        case 0x0189:  /* LB_GETTEXT */
        case 0x0148:  /* CB_GETLBTEXT */
            if (wp >= st->items.size || !lp) return -1;
            return copy_str_int((char *)(uintptr_t)lp, 256,
                                &st->items.data[wp]);
        case 0x018a:  /* LB_GETTEXTLEN */
        case 0x0149:  /* CB_GETLBTEXTLEN */
            return wp < st->items.size
                       ? (Win16_Long)st->items.data[wp].size
                       : -1;
        case 0x00f0:  /* BM_GETCHECK */
            return st->check;
        case 0x00f1:  /* BM_SETCHECK */
            st->check = wp;
            return 0;
        default:
            return 0;
    }
}
Hwnd Win16_GetDlgItem(Hwnd dlg, int id) { log_call("GetDlgItem"); return dlg_item_window(dlg, id); }
void Win16_SetDlgItemText(Hwnd dlg, int id, const char *s) {
    DlgItemState *st;
    Hwnd item;
    Window *win;
    log_call("SetDlgItemText");
    if (!find_window(dlg)) return;  /* hunt 4: see EndDialog */
    st = DlgItemStateMap_get_or_insert(&state()->dlg_items_state, dlg,
                                       id);
    sl_string_assign(&st->text, s ? s : "");
    item = dlg_item_window(dlg, id);
    win = find_window(item);
    if (win) sl_string_assign(&win->title, s ? s : "");
}
int Win16_GetDlgItemText(Hwnd dlg, int id, char *buf, int size) {
    DlgItemState *st;
    log_call("GetDlgItemText");
    st = DlgItemStateMap_find(&state()->dlg_items_state, dlg, id);
    return st ? copy_str_int(buf, size, &st->text)
              : copy_cstr_int(buf, size, "");
}
static int string_cmp(const void *a, const void *b) {
    return strcmp(sl_string_cstr((const SlString *)a),
                  sl_string_cstr((const SlString *)b));
}
static bool wildcard_match(const char *name, const char *pattern) {
    SlString n, p;
    bool result;
    sl_string_init(&n);
    sl_string_init(&p);
    {
        SlString tmp;
        tmp = lower_str(name);
        sl_string_assign(&n, sl_string_cstr(&tmp));
        sl_string_free(&tmp);
        tmp = lower_str(pattern);
        sl_string_assign(&p, sl_string_cstr(&tmp));
        sl_string_free(&tmp);
    }
    if (sl_string_eq(&p, "*") || sl_string_eq(&p, "*.*")) {
        result = true;
    } else {
        const char *star = strchr(sl_string_cstr(&p), '*');
        if (!star) {
            result = strcmp(sl_string_cstr(&n),
                            sl_string_cstr(&p)) == 0;
        } else {
            size_t pre = (size_t)(star - sl_string_cstr(&p));
            size_t post = p.size - pre - 1;
            result = n.size >= pre + post &&
                     strncmp(sl_string_cstr(&n), sl_string_cstr(&p),
                             pre) == 0 &&
                     strcmp(sl_string_cstr(&n) + n.size - post,
                            star + 1) == 0;
        }
    }
    sl_string_free(&n);
    sl_string_free(&p);
    return result;
}
int Win16_DlgDirList(Hwnd dlg, char *path, int listbox, int statik,
               Word attrs) {
    SlString spec, dir, pattern, mapped_dir;
    ShimStringVec names;
    DirEntryVec entries;
    DlgItemState *st;
    size_t i, slash;
    bool has_slash;
    int count;
    log_call("DlgDirList");
    if (!path || !find_window(dlg)) return 0;  /* hunt 4 */
    /* path is a directory or wildcard spec ("GAMES\*.SAV" style);
     * matching names populate the listbox item state, sorted. */
    sl_string_init(&spec);
    sl_string_assign(&spec, path);
    for (i = 0; i < spec.size; ++i)
        if (spec.data[i] == '\\') spec.data[i] = '/';
    sl_string_init(&dir);
    sl_string_init(&pattern);
    sl_string_assign(&dir, ".");
    sl_string_assign(&pattern, "*");
    has_slash = false;
    slash = 0;
    for (i = 0; i < spec.size; ++i)
        if (spec.data[i] == '/') {
            has_slash = true;
            slash = i;
        }
    if (has_slash) {
        sl_string_assign_n(&dir, spec.data, slash);
        sl_string_assign(&pattern, sl_string_cstr(&spec) + slash + 1);
    } else if (!strchr(sl_string_cstr(&spec), '*') &&
               !strchr(sl_string_cstr(&spec), '?')) {
        sl_string_assign(&dir, sl_string_cstr(&spec));
    } else {
        sl_string_assign(&pattern, sl_string_cstr(&spec));
    }
    if (dir.size == 0) sl_string_assign(&dir, ".");
    mapped_dir = resolve_path(sl_string_cstr(&dir), false);
    SL_VEC_INIT(names);
    SL_VEC_INIT(entries);
    list_directory(sl_string_cstr(&mapped_dir), &entries);
    for (i = 0; i < entries.size; ++i) {
        SlString item;
        if (entries.data[i].is_dir && !(attrs & 0x0010))
            continue;  /* DDL_DIRECTORY */
        if (!wildcard_match(sl_string_cstr(&entries.data[i].name),
                            sl_string_cstr(&pattern)))
            continue;
        sl_string_init(&item);
        if (entries.data[i].is_dir) {
            sl_string_assign(&item, "[");
            sl_string_append(&item,
                             sl_string_cstr(&entries.data[i].name));
            sl_string_append(&item, "]");
        } else {
            sl_string_assign(&item,
                             sl_string_cstr(&entries.data[i].name));
        }
        SL_VEC_PUSH(names, item);
    }
    for (i = 0; i < entries.size; ++i)
        sl_string_free(&entries.data[i].name);
    SL_VEC_FREE(entries);
    if (names.size > 1)
        qsort(names.data, names.size, sizeof *names.data, string_cmp);
    st = DlgItemStateMap_get_or_insert(&state()->dlg_items_state, dlg,
                                       listbox);
    string_vec_clear(&st->items);
    SL_VEC_FREE(st->items);
    st->items = names;
    st->cursel = names.size == 0 ? -1 : 0;
    if (statik) {
        DlgItemState *sst = DlgItemStateMap_get_or_insert(
            &state()->dlg_items_state, dlg, statik);
        sl_string_assign(&sst->text, sl_string_cstr(&dir));
    }
    count = (int)names.size;
    sl_string_free(&spec);
    sl_string_free(&dir);
    sl_string_free(&pattern);
    sl_string_free(&mapped_dir);
    return count;
}
Win16_Bool Win16_DlgDirSelect(Hwnd dlg, char *buf, int listbox) {
    DlgItemState *st;
    int sel;
    log_call("DlgDirSelect");
    if (!buf) return false;
    st = DlgItemStateMap_find(&state()->dlg_items_state, dlg, listbox);
    if (!st || st->items.size == 0) return false;
    sel = st->cursel;
    if (sel < 0 || sel >= (int)st->items.size) sel = 0;
    copy_str_int(buf, 256, &st->items.data[sel]);
    return true;
}
Hmenu Win16_CreateMenu(void) { log_call("CreateMenu"); return make_menu(false); }
Hmenu Win16_CreatePopupMenu(void) { log_call("CreatePopupMenu"); return make_menu(true); }
Win16_Bool Win16_DestroyMenu(Hmenu m) { log_call("DestroyMenu"); return MenuMap_erase(&state()->menus, m); }
Win16_Bool Win16_AppendMenu(Hmenu m, Word flags, Word id, const char *text) {
    Menu *menu;
    MenuItem item;
    log_call("AppendMenu");
    menu = find_menu(m);
    if (!menu) return false;
    menu_item_init(&item);
    item.flags = flags;
    item.id = id;
    sl_string_assign(&item.text, text ? text : "");
    SL_VEC_PUSH(menu->items, item);
    return true;
}
Win16_Bool Win16_InsertMenu(Hmenu m, Word pos, Word flags, Word id,
                const char *text) {
    Menu *menu;
    MenuItem item;
    size_t at;
    log_call("InsertMenu");
    menu = find_menu(m);
    if (!menu) return false;
    at = sl_min_sz(pos, menu->items.size);
    SL_VEC_RESERVE(menu->items, menu->items.size + 1);
    memmove(&menu->items.data[at + 1], &menu->items.data[at],
            (menu->items.size - at) * sizeof *menu->items.data);
    menu->items.size++;
    menu_item_init(&item);
    item.flags = flags;
    item.id = id;
    sl_string_assign(&item.text, text ? text : "");
    menu->items.data[at] = item;
    return true;
}
Win16_Bool Win16_RemoveMenu(Hmenu m, Word pos, Word flags) {
    Menu *menu;
    log_call("RemoveMenu");
    (void)flags;
    menu = find_menu(m);
    if (!menu || pos >= menu->items.size) return false;
    menu_item_free(&menu->items.data[pos]);
    SL_VEC_ERASE(menu->items, pos);
    return true;
}
Win16_Bool Win16_EnableMenuItem(Hmenu m, Word id, Word flags) {
    log_call("EnableMenuItem");
    MenuItem* it = find_menu_item(m, id);
    if (!it) return false;
    bool prev = it->disabled;
    it->disabled = (flags & 0x0002) != 0;  /* MF_DISABLED */
    return prev;
}
Win16_Bool Win16_CheckMenuItem(Hmenu m, Word id, Word flags) {
    log_call("CheckMenuItem");
    MenuItem* it = find_menu_item(m, id);
    if (!it) return false;
    bool prev = it->checked;
    it->checked = (flags & 0x0008) != 0;  /* MF_CHECKED */
    return prev;
}
int Win16_GetMenuItemCount(Hmenu m) {
    log_call("GetMenuItemCount");
    Menu* menu = find_menu(m);
    return menu ? (int)menu->items.size : -1;
}
Win16_Long Win16_GetMenuCheckMarkDimensions(void) {
    log_call("GetMenuCheckMarkDimensions");
    return (13L << 16) | 13L;
}
Hmenu Win16_GetMenu(Hwnd w) { log_call("GetMenu"); Window *win = find_window(w); return win ? win->menu : 0; }
Win16_Bool Win16_SetMenu(Hwnd w, Hmenu m) {
    log_call("SetMenu");
    Window* win = find_window(w);
    if (!win) return false;
    win->menu = m;
    return true;
}
Hmenu Win16_GetSystemMenu(Hwnd w, Win16_Bool revert) {
    log_call("GetSystemMenu");
    (void)revert;
    Window* win = find_window(w);
    if (!win) return 0;
    if (!win->sys_menu) win->sys_menu = make_menu(true);
    return win->sys_menu;
}
void Win16_DrawMenuBar(Hwnd w) {
    log_call("DrawMenuBar");
/* The menu bar lives outside the client surface in this model; */
/* record the request and invalidate the top strip so a backend */
/* repaints its own menu rendering. */
    Window *win = find_window(w);
    if (win) {
        Win16Rect strip;
        win->menu_bar_drawn = true;
        strip.left = 0;
        strip.top = 0;
        strip.right = (int16_t)(win->rect.right - win->rect.left);
        strip.bottom = 20;
        invalidate_window(win, &strip, false);
    }
}
Win16_Bool Win16_TrackPopupMenu(Hmenu m, Word flags, int x, int y, int reserved,
                    Hwnd w, const Win16Rect* r) {
    log_call("TrackPopupMenu");
    (void)flags; (void)x; (void)y; (void)reserved; (void)r;
    state()->last_popup = m;
    if (state()->popup_choice >= 0 && w) {
        Win16Msg cmd; Win16Msg_init(&cmd);
        cmd.hwnd = w;
        cmd.message = kWmCommand;
        cmd.w_param = (Word)state()->popup_choice;
        state()->popup_choice = -1;
        post_internal(&cmd);
        return true;
    }
    return false;  /* no user present; backend supplies the choice */
}
Hpalette Win16_SelectPalette(Hdc dc, Hpalette pal, Win16_Bool background) {
    log_call("SelectPalette");
    Dc* d = find_dc(dc);
    if (!d) return 0;
    Hpalette prev = d->cur.palette;
    d->cur.palette = pal;
    d->cur.palette_background = background;
    return prev;
}
Word Win16_RealizePalette(Hdc dc) {
    log_call("RealizePalette");
    Dc* d = find_dc(dc);
    if (!d || !d->cur.palette) return 0;
    GdiObj *o = find_gdi(d->cur.palette);
    if (!o || (o->palette.size == 0)) return 0;
    SL_VEC_ASSIGN(d->cur.realized_palette, o->palette);
    if (!d->cur.palette_background)
        SL_VEC_ASSIGN(state()->system_palette, o->palette);
    return (Word)o->palette.size;
}

/* ---- GDI ---- */
Hdc Win16_CreateCompatibleDC(Hdc dc) {
    log_call("CreateCompatibleDC");
    (void)dc;
    return make_dc(0, true);
}
Win16_Bool Win16_DeleteDC(Hdc dc) { log_call("DeleteDC"); return DcMap_erase(&state()->dcs, dc); }
int Win16_SaveDC(Hdc dc) {
    Dc *d;
    DcState copy;
    log_call("SaveDC");
    d = find_dc(dc);
    if (!d) return 0;
    dc_state_init(&copy);
    dc_state_assign(&copy, &d->cur);
    SL_VEC_PUSH(d->saved, copy);
    return (int)d->saved.size;
}
Win16_Bool Win16_RestoreDC(Hdc dc, int level) {
    Dc *d;
    size_t keep, i;
    log_call("RestoreDC");
    d = find_dc(dc);
    if (!d || d->saved.size == 0) return false;
    if (level < 0) {
        /* Compare before negating: -INT_MIN is UB. */
        if (level < -(int)d->saved.size) return false;
        int n = -level;
        dc_state_assign(&d->cur, &d->saved.data[d->saved.size - (size_t)n]);
        keep = d->saved.size - (size_t)n;
    } else {
        if (level == 0 || level > (int)d->saved.size) return false;
        dc_state_assign(&d->cur, &d->saved.data[level - 1]);
        keep = (size_t)level - 1;
    }
    for (i = keep; i < d->saved.size; ++i)
        dc_state_free(&d->saved.data[i]);
    d->saved.size = keep;
    sync_dc_surface(d);
    return true;
}
int Win16_GetDeviceCaps(Hdc dc, int index) {
    log_call("GetDeviceCaps");
    (void)dc;
    return device_cap(index);
}
int Win16_Escape(Hdc dc, int code, int in_count, const char* in, char* out) {
    log_call("Escape");
    (void)dc; (void)out;
    if (code == 8 && in && in_count >= 2) {  /* QUERYESCSUPPORT */
        int query = (int16_t)rd16le((const unsigned char*)in);
        return query == 8 ? 1 : 0;  /* only itself is supported */
    }
    return 0;
}
DWord Win16_SetBkColor(Hdc dc, DWord color) {
    log_call("SetBkColor");
    Dc* d = find_dc(dc);
    if (!d) return 0;
    DWord prev = d->cur.bk_color;
    d->cur.bk_color = color;
    return prev;
}
int Win16_SetBkMode(Hdc dc, int mode) {
    log_call("SetBkMode");
    Dc* d = find_dc(dc);
    if (!d) return 0;
    int prev = d->cur.bk_mode;
    d->cur.bk_mode = mode;
    return prev;
}
int Win16_SetMapMode(Hdc dc, int mode) {
    log_call("SetMapMode");
    Dc* d = find_dc(dc);
    if (!d) return 0;
    int prev = d->cur.map_mode;
    d->cur.map_mode = mode;
    return prev;
}
DWord Win16_SetTextColor(Hdc dc, DWord color) {
    log_call("SetTextColor");
    Dc* d = find_dc(dc);
    if (!d) return 0;
    DWord prev = d->cur.text_color;
    d->cur.text_color = color;
    return prev;
}
Word Win16_SetTextAlign(Hdc dc, Word align) {
    log_call("SetTextAlign");
    Dc* d = find_dc(dc);
    if (!d) return 0;
    Word prev = d->cur.text_align;
    d->cur.text_align = align;
    return prev;
}
Hgdi Win16_SelectObject(Hdc dc, Hgdi obj) {
    Dc *d;
    GdiObj *o;
    Hgdi *slot, prev;
    log_call("SelectObject");
    d = find_dc(dc);
    if (!d || obj == 0) return 0;
    o = find_gdi(obj);
    if (!o) return 0;
    if (sl_string_eq(&o->kind, "bitmap") && !d->memory)
        return 0;  /* Win16 rule */
    slot = SelectedMap_get_or_insert(&d->cur.selected,
                                     sl_string_cstr(&o->kind));
    prev = *slot;
    *slot = obj;
    if (sl_string_eq(&o->kind, "bitmap")) sync_dc_surface(d);
    if (sl_string_eq(&o->kind, "palette")) d->cur.palette = obj;
    return prev;
}
Win16_Bool Win16_DeleteObject(Hgdi obj) {
    size_t i, j;
    log_call("DeleteObject");
    if (!find_gdi(obj) || is_stock(obj)) return false;
    for (i = 0; i < state()->dcs.size; ++i) {
        SelectedMap *sel = &state()->dcs.data[i].value.cur.selected;
        for (j = 0; j < sel->size; ++j)
            if (sel->data[j].value == obj)
                return false;  /* still selected */
    }
    return GdiMap_erase(&state()->gdi, obj);
}
Hgdi Win16_GetStockObject(int index) { log_call("GetStockObject"); return stock_object(index); }
Hbrush Win16_CreateSolidBrush(DWord color) {
    log_call("CreateSolidBrush");
    Hgdi h = make_gdi("brush");
    find_gdi(h)->color = color;
    return h;
}
Hpen Win16_CreatePen(int style, int width, DWord color) {
    log_call("CreatePen");
    Hgdi h = make_gdi("pen");
    GdiObj *o = find_gdi(h);
    o->color = color;
    o->a = style;
    o->b = width;
    return h;
}
Hfont Win16_CreateFont(int height, int width, int esc, int orient, int weight,
                 unsigned char italic, unsigned char underline,
                 unsigned char strike, unsigned char charset,
                 unsigned char out_prec, unsigned char clip_prec,
                 unsigned char quality, unsigned char pitch,
                 const char* face) {
    log_call("CreateFont");
    (void)esc; (void)orient; (void)underline; (void)strike;
    (void)out_prec; (void)clip_prec; (void)quality;
    Hgdi h = make_gdi("font");
    GdiObj *o = find_gdi(h);
    o->a = height;
    o->b = width;
    o->c = weight;
    o->d = italic;
    o->e = charset | (pitch << 8);
    sl_string_assign(&o->name, face ? face : "");
    return h;
}
int Win16_GetObject(Hgdi obj, int bytes, void *buf) {
    GdiObj *o;
    int needed, n;
    log_call("GetObject");
    o = find_gdi(obj);
    if (!o) return 0;
    needed = sl_string_eq(&o->kind, "pen") ? (int)sizeof(Win16LogPen)
             : sl_string_eq(&o->kind, "brush")
                 ? (int)sizeof(Win16LogBrush)
             : sl_string_eq(&o->kind, "font")
                 ? (int)sizeof(Win16LogFont)
             : sl_string_eq(&o->kind, "bitmap")
                 ? (int)sizeof(Win16LogBitmap)
                 : 0;
    if (!buf || bytes <= 0) return needed;
    n = sl_min_i(bytes, needed);
    if (sl_string_eq(&o->kind, "pen")) {
        Win16LogPen v = {o->a, o->b, o->color};
        memcpy(buf, &v, (size_t)n);
    } else if (sl_string_eq(&o->kind, "brush")) {
        Win16LogBrush v = {sl_string_eq(&o->name, "null") ? 1 : 0,
                           o->color, 0};
        memcpy(buf, &v, (size_t)n);
    } else if (sl_string_eq(&o->kind, "font")) {
        Win16LogFont v;
        memset(&v, 0, sizeof v);
        v.height = o->a;
        v.width = o->b;
        v.weight = o->c;
        v.italic = (unsigned char)o->d;
        v.charset = (unsigned char)(o->e & 0xff);
        v.pitch_family = (unsigned char)(o->e >> 8);
        strncpy(v.face, sl_string_cstr(&o->name), sizeof v.face - 1);
        memcpy(buf, &v, (size_t)n);
    } else if (sl_string_eq(&o->kind, "bitmap")) {
        Win16LogBitmap v = {o->a, o->b, 1, 32};
        memcpy(buf, &v, (size_t)n);
    }
    return n;
}
Win16_Bool Win16_UnrealizeObject(Hgdi obj) {
    log_call("UnrealizeObject");
    GdiObj *o = find_gdi(obj);
    if (!o) return false;
    o->unrealized = true;
    return true;
}
Hrgn Win16_CreateRectRgn(int l, int t, int r, int b) {
    log_call("CreateRectRgn");
    Hgdi h = make_gdi("rgn");
    GdiObj *o = find_gdi(h);
    o->rect.left = (int16_t)l;
    o->rect.top = (int16_t)t;
    o->rect.right = (int16_t)r;
    o->rect.bottom = (int16_t)b;
    return h;
}
int Win16_CombineRgn(Hrgn dst, Hrgn a, Hrgn b, int mode) {
    log_call("CombineRgn");
    return combine_rgn(dst, a, b, mode);
}
Win16_Bool Win16_FillRgn(Hdc dc, Hrgn rgn, Hbrush brush) {
    log_call("FillRgn");
    Dc* d = find_dc(dc);
    GdiObj *o = find_gdi(rgn);
    if (!d || !o) return false;
    OptDWord color = brush_rgba(d, brush);
    if (!color.has) return false;
    dc_fill_rect(d, o->rect, color.value);
    return true;
}
Win16_Bool Win16_RectInRegion(Hrgn rgn, const Win16Rect* r) {
    log_call("RectInRegion");
    GdiObj *o = find_gdi(rgn);
    if (!o || !r) return false;
    return r->left < o->rect.right && r->right > o->rect.left &&
           r->top < o->rect.bottom && r->bottom > o->rect.top;
}
int Win16_IntersectClipRect(Hdc dc, int l, int t, int r, int b) {
    log_call("IntersectClipRect");
    Dc* d = find_dc(dc);
    if (!d) return 0;  /* ERROR */
    Win16Rect nr;
    nr.left = (int16_t)l;
    nr.top = (int16_t)t;
    nr.right = (int16_t)r;
    nr.bottom = (int16_t)b;
    Win16Rect out; memset(&out, 0, sizeof out);
    bool any = intersect_rect(&out, &d->cur.clip, &nr);
    d->cur.clip = out;
    return any ? 2 : 1;  /* SIMPLEREGION / NULLREGION */
}
int Win16_SelectClipRgn(Hdc dc, Hrgn rgn) {
    log_call("SelectClipRgn");
    Dc* d = find_dc(dc);
    if (!d) return 0;
    d->cur.clip_rgn = rgn;
    if (rgn == 0) {
        d->cur.clip.left = 0;
        d->cur.clip.top = 0;
        d->cur.clip.right = 32767;
        d->cur.clip.bottom = 32767;
        return 2;
    }
    GdiObj *o = find_gdi(rgn);
    if (!o) return 0;
    d->cur.clip = o->rect;
    return (o->rect.right > o->rect.left &&
            o->rect.bottom > o->rect.top) ? 2 : 1;
}
Win16_Bool Win16_BitBlt(Hdc dst, int x, int y, int w, int h, Hdc src, int sx, int sy,
            DWord rop) {
    log_call("BitBlt");
    Dc* d = find_dc(dst);
    if (!d) return false;
    Dc* s = src ? find_dc(src) : NULL;
    return blt_internal(d, x, y, w, h, s, sx, sy, rop);
}
int Win16_SetDIBitsToDevice(Hdc dc, int x, int y, Word w, Word h, int sx,
                      int sy, Word start_scan, Word scans,
                      const void *bits, const void *info, Word usage) {
    Dc *d;
    DibInfo dib;
    int rows, row, col;
    log_call("SetDIBitsToDevice");
    d = find_dc(dc);
    if (!d || w == 0 || h == 0 || scans == 0) return 0;
    dib_info_init(&dib);
    if (!parse_dib(d, info, bits, usage, &dib)) {
        dib_info_free(&dib);
        return 0;
    }
    /* start_scan/scans describe which DIB scan lines `bits` holds;
     * this model treats `bits` as the full DIB and copies the
     * requested source rect, returning scan lines copied. */
    (void)start_scan;
    rows = 0;
    for (row = 0; row < h; ++row) {
        int src_y = sy + row;
        if (src_y < 0 || src_y >= dib.height) continue;
        ++rows;
        for (col = 0; col < w; ++col) {
            int src_x = sx + col;
            if (src_x < 0 || src_x >= dib.width) continue;
            dc_put_pixel(d, x + col, y + row,
                         dib_pixel(&dib, src_x, src_y));
        }
    }
    dib_info_free(&dib);
    return sl_min_i(rows, scans);
}
Hbitmap Win16_CreateDIBitmap(Hdc dc, const void *info, DWord init,
                       const void *bits, const void *bitmap_info,
                       Word usage) {
    Dc *d;
    const void *header;
    const unsigned char *p;
    int w, h, raw_h;
    Hgdi handle;
    GdiObj *o;
    log_call("CreateDIBitmap");
    d = find_dc(dc);
    header = bitmap_info ? bitmap_info : info;
    if (!header) return 0;
    p = (const unsigned char *)header;
    if (rd32le(p) < 40) return 0;
    w = (int)(int32_t)rd32le(p + 4);
    raw_h = (int)(int32_t)rd32le(p + 8);
    h = raw_h < 0 ? -raw_h : raw_h;
    if (w <= 0 || h <= 0) return 0;
    handle = make_gdi("bitmap");
    o = find_gdi(handle);
    o->a = w;
    o->b = h;
    surface_assign_owned(&o->surface, make_surface(w, h, 0xffffffffu));
    if ((init & 4) && bits) {  /* CBM_INIT */
        DibInfo dib;
        dib_info_init(&dib);
        if (parse_dib(d, header, bits, usage, &dib)) {
            int yy, xx;
            for (yy = 0; yy < sl_min_i(h, dib.height); ++yy)
                for (xx = 0; xx < sl_min_i(w, dib.width); ++xx)
                    o->surface->pixels.data[(size_t)yy * (size_t)w +
                                            (size_t)xx] =
                        dib_pixel(&dib, xx, yy);
        }
        dib_info_free(&dib);
    }
    return handle;
}
Win16_Bool Win16_TextOut(Hdc dc, int x, int y, const char *s, int len) {
    Dc *d;
    int n, cw, ch, start_x, i;
    Word align;
    DWord fg, bg;
    log_call("TextOut");
    d = find_dc(dc);
    if (!d || !s) return false;
    n = len >= 0 ? len : (int)strlen(s);
    cw = font_cell_width(d);
    ch = font_cell_height(d);
    start_x = x;
    align = d->cur.text_align & 0x0006;  /* TA_RIGHT=2 TA_CENTER=6 */
    if (align == 6) start_x = x - (n * cw) / 2;
    else if (align == 2) start_x = x - n * cw;
    fg = resolve_color(d, d->cur.text_color);
    bg = resolve_color(d, d->cur.bk_color);
    for (i = 0; i < n; ++i) {
        int cell_x = start_x + i * cw;
        const uint8_t *glyph;
        int gw, gh, gy, gx;
        if (d->cur.bk_mode == 2) {  /* OPAQUE */
            Win16Rect cell;
            cell.left = (int16_t)cell_x;
            cell.top = (int16_t)y;
            cell.right = (int16_t)(cell_x + cw);
            cell.bottom = (int16_t)(y + ch);
            dc_fill_rect(d, cell, bg);
        }
        glyph = glyph_rows(s[i]);
        /* Scale the 5x7 glyph into the cell with a 1px inset. */
        gw = sl_max_i(1, cw - 2);
        gh = sl_max_i(1, ch - 4);
        for (gy = 0; gy < 7; ++gy)
            for (gx = 0; gx < 5; ++gx) {
                int px0, px1, py0, py1, py, px;
                if (!(glyph[gy] & (1u << (4 - gx)))) continue;
                px0 = cell_x + 1 + gx * gw / 5;
                px1 = cell_x + 1 + (gx + 1) * gw / 5;
                py0 = y + 2 + gy * gh / 7;
                py1 = y + 2 + (gy + 1) * gh / 7;
                for (py = py0; py < sl_max_i(py1, py0 + 1); ++py)
                    for (px = px0; px < sl_max_i(px1, px0 + 1); ++px)
                        dc_put_pixel(d, px, py, fg);
            }
    }
    return true;
}
DWord Win16_GetTextExtent(Hdc dc, const char *s, int len) {
    Dc *d;
    int n, cw, ch;
    log_call("GetTextExtent");
    d = find_dc(dc);
    n = len >= 0 ? len : (s ? (int)strlen(s) : 0);
    cw = d ? font_cell_width(d) : 8;
    ch = d ? font_cell_height(d) : 16;
    return (DWord)(((DWord)ch << 16) | (Word)(n * cw));
}
Win16_Bool Win16_GetTextMetrics(Hdc dc, Win16TextMetric *tm) {
    Dc *d;
    log_call("GetTextMetrics");
    d = find_dc(dc);
    if (!tm) return false;
    Win16TextMetric_init(tm);
    tm->height = d ? font_cell_height(d) : 16;
    tm->ascent = tm->height * 13 / 16;
    tm->descent = tm->height - tm->ascent;
    tm->ave_char_width = d ? font_cell_width(d) : 8;
    tm->max_char_width = tm->ave_char_width;
    tm->weight = 400;
    tm->first_char = 32;
    tm->last_char = 126;
    tm->default_char = '?';
    return true;
}
int Win16_AddFontResource(const char *file) {
    SlString line;
    int *slot;
    log_call("AddFontResource");
    if (!file) return 0;
    sl_string_init(&line);
    sl_string_assign(&line, "Win16_AddFontResource: ");
    sl_string_append(&line, file);
    log_line(sl_string_cstr(&line));
    sl_string_free(&line);
    slot = FontResourceMap_get_or_insert(&state()->font_resources,
                                         file);
    return ++*slot;
}
Win16_Bool Win16_RemoveFontResource(const char *file) {
    int *found;
    log_call("RemoveFontResource");
    if (!file) return false;
    found = FontResourceMap_find(&state()->font_resources, file);
    if (!found) return false;
    if (--*found <= 0)
        FontResourceMap_erase(&state()->font_resources, file);
    return true;
}
DWord Win16_SetMapperFlags(Hdc dc, DWord flags) {
    log_call("SetMapperFlags");
    Dc* d = find_dc(dc);
    if (!d) return 0;
    DWord prev = d->cur.mapper_flags;
    d->cur.mapper_flags = flags;
    return prev;
}
Hpalette Win16_CreatePalette(const void* log_palette) {
    log_call("CreatePalette");
    Hgdi h = make_gdi("palette");
    GdiObj* o = find_gdi(h);
    if (log_palette) {
        const unsigned char* p = (const unsigned char*)log_palette;
        int count = sl_min_i(rd16le(p + 2), 256);
        SL_VEC_RESERVE(o->palette, (size_t)count);
        for (int i = 0; i < count; ++i) {
            const unsigned char *e = p + 4 + i * 4;
            Win16PaletteEntry entry = {e[0], e[1], e[2], e[3]};
            SL_VEC_PUSH(o->palette, entry);
        }
    }
    return h;
}
Word Win16_SetSystemPaletteUse(Hdc dc, Word use) {
    log_call("SetSystemPaletteUse");
    Dc* d = find_dc(dc);
    if (!d) return 0;
    Word prev = d->cur.system_palette_use;
    d->cur.system_palette_use = use;
    return prev;
}
Win16_Bool Win16_LineTo(Hdc dc, int x, int y) {
    log_call("LineTo");
    Dc* d = find_dc(dc);
    if (!d) return false;
    PenInfo pen = selected_pen(d);
    int x0 = d->cur.pos.x, y0 = d->cur.pos.y;
    if (!pen.null_pen) {
        int dx = ((x - x0) < 0 ? -(x - x0) : (x - x0)), dy = -((y - y0) < 0 ? -(y - y0) : (y - y0));
        int step_x = x0 < x ? 1 : -1, step_y = y0 < y ? 1 : -1;
        int err = dx + dy, cx = x0, cy = y0;
        for (;;) {
            for (int oy = 0; oy < pen.width; ++oy)
                for (int ox = 0; ox < pen.width; ++ox)
                    dc_put_pixel(d, cx + ox, cy + oy, pen.rgba);
            if (cx == x && cy == y) break;
            int e2 = 2 * err;
            if (e2 >= dy) { err += dy; cx += step_x; }
            if (e2 <= dx) { err += dx; cy += step_y; }
        }
    }
    d->cur.pos.x = (int16_t)x; d->cur.pos.y = (int16_t)y;
    return true;
}
DWord Win16_MoveTo(Hdc dc, int x, int y) {
    log_call("MoveTo");
    Dc* d = find_dc(dc);
    DWord prev = 0;
    if (d) {
        prev = ((DWord)(Word)d->cur.pos.y << 16) | (Word)d->cur.pos.x;
        d->cur.pos.x = (int16_t)x; d->cur.pos.y = (int16_t)y;
    }
    return prev;
}

/* ---- SOUND (legacy driver; PC-speaker/MIDI-note path, not SFX) ---- */
int Win16_OpenSound(void) {
    log_call("OpenSound");
    state()->sound_open = true;
    state()->sound_playing = false;
    return 0;  /* provisional success value; verify vs oracle */
}
void Win16_CloseSound(void) {
    log_call("CloseSound");
    state()->sound_open = false;
    state()->sound_playing = false;
    VoiceMap_clear(&state()->voices);
}
int Win16_SetVoiceQueueSize(int voice, int bytes) {
    log_call("SetVoiceQueueSize");
    VoiceMap_get_or_insert(&state()->voices, voice)->queue_bytes =
        bytes;
    return 0;
}
int Win16_SetVoiceNote(int voice, int value, int length, int cdots) {
    Voice *v;
    Win16VoiceNote note;
    log_call("SetVoiceNote");
    v = VoiceMap_get_or_insert(&state()->voices, voice);
    /* Queue capacity from Win16_SetVoiceQueueSize, modelled at 4 bytes
     * per queued note (driver queue-entry size is unverified --
     * oracle-blocked; 0 capacity means the driver default, treated
     * as unbounded here).  Overflow returns 1 and drops the note. */
    if (v->queue_bytes > 0 &&
        (int)v->notes.size * 4 + 4 > v->queue_bytes)
        return 1;
    note.voice = voice;
    note.value = value;
    note.length = length;
    note.cdots = cdots;
    SL_VEC_PUSH(v->notes, note);
    return 0;
}
int Win16_StartSound(void) {
    log_call("StartSound");
    state()->sound_playing = true;
    if (state()->sound_handler.fn) {
        Win16VoiceNoteVec all;
        size_t i, j;
        SL_VEC_INIT(all);
        for (i = 0; i < state()->voices.size; ++i) {
            Voice *v = &state()->voices.data[i].value;
            for (j = 0; j < v->notes.size; ++j)
                SL_VEC_PUSH(all, v->notes.data[j]);
        }
        state()->sound_handler.fn(state()->sound_handler.ctx, all.data,
                                  all.size);
        SL_VEC_FREE(all);
    }
    return 0;
}

/* ---- USER ---- */
Win16_Bool Win16_ModifyMenu(Hmenu m, Word pos, Word flags, Word id, const char* text) {
    log_call("ModifyMenu");
    Menu* menu = find_menu(m);
    if (!menu || pos >= menu->items.size) return false;
    menu->items.data[pos].flags = flags;
    menu->items.data[pos].id = id;
    sl_string_assign(&menu->items.data[pos].text, text ? text : "");
    menu->items.data[pos].disabled = false;
    menu->items.data[pos].checked = false;
    return true;
}

/* MAKEINTRESOURCE-style overloads: call the named form so the
 * shim call counts match the C++ overloads exactly. */
static void id_resource_name(char *buf, size_t size, Word id) {
    snprintf(buf, size, "#%u", (unsigned)id);
}
Hcursor Win16_LoadCursor_by_id(Hinstance inst, Word id) {
    char name[16];
    id_resource_name(name, sizeof name, id);
    return Win16_LoadCursor(inst, name);
}
Hicon Win16_LoadIcon_by_id(Hinstance inst, Word id) {
    char name[16];
    id_resource_name(name, sizeof name, id);
    return Win16_LoadIcon(inst, name);
}
Haccel Win16_LoadAccelerators_by_id(Hinstance inst, Word id) {
    char name[16];
    id_resource_name(name, sizeof name, id);
    return Win16_LoadAccelerators(inst, name);
}
int Win16_DialogBox_by_id(Hinstance inst, Word templ_id, Hwnd parent,
                    DlgProc proc) {
    char name[16];
    id_resource_name(name, sizeof name, templ_id);
    return Win16_DialogBox(inst, name, parent, proc);
}

/* ---- port extras (not among the 201 imports) ---- */
Win16_Bool Win16_PostMessage(Hwnd w, Word msg, Word wp, Win16_Long lp) {
    log_call("PostMessage");
    if (w && !find_window(w)) return false;
    Win16Msg m; Win16Msg_init(&m);
    m.hwnd = w;
    m.message = msg;
    m.w_param = wp;
    m.l_param = lp;
    post_internal(&m);
    return true;
}
Win16_Bool Win16_PatBlt(Hdc dc, int x, int y, int w, int h, DWord rop) {
    log_call("PatBlt");
    Dc* d = find_dc(dc);
    if (!d) return false;
    return blt_internal(d, x, y, w, h, NULL, 0, 0, rop);
}
Hbitmap Win16_CreateCompatibleBitmap(Hdc dc, int w, int h) {
    log_call("CreateCompatibleBitmap");
    (void)dc;
    if (w <= 0 || h <= 0) return 0;
    Hgdi handle = make_gdi("bitmap");
    GdiObj* o = find_gdi(handle);
    o->a = w;
    o->b = h;
    surface_assign_owned(&o->surface,
                         make_surface(w, h, 0xffffffffu));
    return handle;
}
Hbitmap Win16_CreateBitmap(int w, int h, Word planes, Word bits_pixel,
                     const void* bits) {
    log_call("CreateBitmap");
    (void)planes;
    if (w <= 0 || h <= 0) return 0;
    Hgdi handle = make_gdi("bitmap");
    GdiObj* o = find_gdi(handle);
    o->a = w;
    o->b = h;
    surface_assign_owned(&o->surface,
                         make_surface(w, h, 0xffffffffu));
    if (bits && bits_pixel == 1) {
        const unsigned char* p = (const unsigned char*)bits;
        int stride = ((w + 15) / 16) * 2;
        for (int yy = 0; yy < h; ++yy)
            for (int xx = 0; xx < w; ++xx) {
                bool set = (p[yy * stride + xx / 8] >> (7 - xx % 8)) & 1;
                o->surface->pixels.data[(size_t)yy * (size_t)w + (size_t)xx] =
                    set ? 0xff000000u : 0xffffffffu;
            }
    } else if (bits && bits_pixel == 32) {
        const unsigned char* p = (const unsigned char*)bits;
        for (int i = 0; i < w * h; ++i)
            o->surface->pixels.data[i] = 0xff000000u | ((DWord)p[i * 4 + 2] << 16) |
                                    ((DWord)p[i * 4 + 1] << 8) | p[i * 4];
    }
    return handle;
}
DWord Win16_SetPixel(Hdc dc, int x, int y, DWord colorref) {
    log_call("SetPixel");
    Dc* d = find_dc(dc);
    if (!d) return (DWord)-1;
    DWord rgba = resolve_color(d, colorref);
    return dc_put_pixel(d, x, y, rgba) ? colorref : (DWord)-1;
}
DWord Win16_GetPixel(Hdc dc, int x, int y) {
    log_call("GetPixel");
    Dc* d = find_dc(dc);
    if (!d || !d->surface) return (DWord)-1;
    if (x < 0 || y < 0 || x >= d->surface->width ||
        y >= d->surface->height)
        return (DWord)-1;
    DWord rgba = Win16Surface_at(d->surface, x, y);
    return ((rgba & 0xff0000u) >> 16) | (rgba & 0x00ff00u) |
           ((rgba & 0x0000ffu) << 16);  /* back to COLORREF */
}
int Win16_GetProfileString(const char* app, const char* key, const char* def,
                     char* buf, int size) {
    log_call("GetProfileString");
    ProfileEntry* e = find_profile(app, key);
    return e ? copy_str_int(buf, size, &e->value)
             : copy_cstr_int(buf, size, def ? def : "");
}
Word Win16_LocalSize(Hlocal h) {
    log_call("LocalSize");
    Block *b = find_block(h);
    return b ? (Word)b->size : 0;
}
Hlocal Win16_LocalReAlloc(Hlocal h, Word bytes, Word flags) {
    log_call("LocalReAlloc");
    return realloc_block(h, bytes, flags);
}
Win16_Bool Win16_ValidateRect(Hwnd w, const Win16Rect* r) {
    log_call("ValidateRect");
    Window* win = find_window(w);
    if (!win) return false;
    if (!r || (r->left <= win->invalid_rect.left &&
               r->top <= win->invalid_rect.top &&
               r->right >= win->invalid_rect.right &&
               r->bottom >= win->invalid_rect.bottom)) {
        win->invalid = false;
        win->erase = false;
    }
    return true;
}
Hwnd Win16_GetFocus(void) { log_call("GetFocus"); return state()->focus; }
Win16_Bool Win16_IsWindow(Hwnd w) { log_call("IsWindow"); return find_window(w) != NULL; }

/* ---- session 5: input classification/dispatch, NE resources ---- */
/* Win16_MAINWNDPROC routing recovered from the decompiled function */
/* (work/ghidra/decompiled/Win16_MAINWNDPROC.c; params are Pascal-reversed */
/* there: param_4=hwnd, param_3=message, param_2=wParam, */
/* param_1=lParam).  Full table in notes/session5_expansion.md. */
Win16InputAction shim_classify_input(const Win16Msg *msg) {
    Win16InputAction a;
    Win16InputAction_init(&a);
    a.message = msg->message;
    switch (msg->message) {
        case kWmMouseMove:
            a.kind = Win16InputActionKind_MouseProx;
            a.x = (int16_t)(msg->l_param & 0xffff);
            a.y = (int16_t)((msg->l_param >> 16) & 0xffff);
            a.mk_flags = msg->w_param;
            break;
        case kWmLButtonDown: case kWmLButtonUp: case kWmLButtonDblClk:
        case kWmRButtonDown: case kWmRButtonUp: case kWmRButtonDblClk:
        case kWmMButtonDown: case kWmMButtonUp: case kWmMButtonDblClk:
            a.kind = Win16InputActionKind_MouseButton;
            a.x = (int16_t)(msg->l_param & 0xffff);
            a.y = (int16_t)((msg->l_param >> 16) & 0xffff);
            a.mk_flags = msg->w_param;
            a.button = msg->message <= kWmLButtonDblClk ? 1
                       : msg->message <= kWmRButtonDblClk ? 3 : 2;
            a.down = msg->message == kWmLButtonDown ||
                     msg->message == kWmRButtonDown ||
                     msg->message == kWmMButtonDown;
            a.double_click = msg->message == kWmLButtonDblClk ||
                             msg->message == kWmRButtonDblClk ||
                             msg->message == kWmMButtonDblClk;
            break;
        case kWmKeyDown: case kWmSysKeyDown:
            a.kind = Win16InputActionKind_KeyDown;
            a.vk = msg->w_param;
            a.down = true;
            break;
        case kWmKeyUp: case kWmSysKeyUp:
            a.kind = Win16InputActionKind_KeyUp;
            a.vk = msg->w_param;
            break;
        case kWmChar: case kWmSysChar:
            a.kind = Win16InputActionKind_Char;
            a.vk = msg->w_param;
            break;
        case kWmCommand: {
            a.command = msg->w_param;
            Word hi = (Word)(msg->w_param & 0xff00);
            Word lo = (Word)(msg->w_param & 0x00ff);
            if (hi == 0xf900) {
                a.kind = Win16InputActionKind_CommandOther;  /* stored byte */
            } else if (hi == 0xfd00 && (lo & 0xf0) == 0xa0) {
                a.kind = Win16InputActionKind_CommandWindow;
            } else if (hi == 0xfd00 || hi == 0xf800) {
                a.kind = state()->help_mode
                             ? Win16InputActionKind_CommandHelp
                             : Win16InputActionKind_CommandMenu;
            } else {
                a.kind = Win16InputActionKind_CommandOther;
            }
            break;
        }
        case kWmSysCommand:
            a.kind = Win16InputActionKind_SysCommand;
            a.command = msg->w_param;
            break;
        case kWmHScroll: case kWmVScroll:
            a.kind = Win16InputActionKind_Scroll;
            a.command = msg->w_param;
            break;
        case kWmTimer: a.kind = Win16InputActionKind_Timer; break;
        case kWmPaint: a.kind = Win16InputActionKind_Paint; break;
        case kWmClose: a.kind = Win16InputActionKind_Close; break;
        case kWmDestroy: a.kind = Win16InputActionKind_Destroy; break;
        case kWmActivateApp:
            a.kind = Win16InputActionKind_ActivateApp;
            a.down = msg->w_param != 0;
            break;
        case kWmQueryNewPalette: case kWmPaletteChanged:
            a.kind = Win16InputActionKind_Palette;
            break;
        case kWmInitMenuPopup:
            a.kind = Win16InputActionKind_MenuPopup;
            break;
        default:
            if (state()->sound_blaster_message != 0 &&
                msg->message == state()->sound_blaster_message)
                a.kind = Win16InputActionKind_SoundBlaster;
            else if (msg->message == 0x03bd)
                a.kind = Win16InputActionKind_Mci;
            else
                a.kind = Win16InputActionKind_Other;
            break;
    }
    return a;
}
void shim_set_sound_blaster_message(Word msg) {
    state()->sound_blaster_message = msg;
}
void shim_set_help_mode(bool on) { state()->help_mode = on; }
bool shim_help_mode(void) { return state()->help_mode; }
void shim_set_game_input_handler(ShimGameInputHandler fn) {
    state()->game_input_handler = fn;
}
Win16_Long shim_dispatch_input(const Win16Msg *msg) {
    Win16InputAction action = shim_classify_input(msg);
    if (state()->game_input_handler.fn)
        return state()->game_input_handler.fn(
            state()->game_input_handler.ctx, msg, &action);
    return Win16_DispatchMessage(msg);
}
void shim_inject_key(Hwnd w, int vk, bool down, bool repeat) {
    bool was = key_down(vk);
    *KeyMap_get_or_insert(&state()->keys, vk) = down;
    if (down && !was &&
        (vk == kVkCapital || vk == 0x90 || vk == 0x91)) {
        bool *slot =
            KeyMap_get_or_insert(&state()->key_toggles, vk);
        *slot = !*slot;
    }
    Win16Msg m; Win16Msg_init(&m);
    m.hwnd = w;
    bool alt = key_down(kVkMenu) && vk != kVkMenu;
    m.message = alt ? (down ? kWmSysKeyDown : kWmSysKeyUp)
                    : (down ? kWmKeyDown : kWmKeyUp);
    m.w_param = (Word)vk;
/* lParam: repeat count 1, scan code, extended 0, Alt context, */
/* previous state, transition state (Win16 key-message layout). */
    DWord lp = 1 | ((DWord)Win16_MapVirtualKey((Word)vk, 1) << 16);
    if (alt) lp |= 1u << 29;
    if (was || repeat) lp |= 1u << 30;
    if (!down) lp |= 1u << 31;
    m.l_param = (Win16_Long)lp;
    post_internal(&m);
}
void shim_inject_mouse(Hwnd w, Word message, int x, int y) {
    state()->cursor_pos.x = (int16_t)x;
    state()->cursor_pos.y = (int16_t)y;
    int vk = message == kWmLButtonDown || message == kWmLButtonUp ||
                     message == kWmLButtonDblClk
                 ? kVkLButton
                 : message == kWmRButtonDown || message == kWmRButtonUp ||
                           message == kWmRButtonDblClk
                       ? kVkRButton
                       : message == kWmMButtonDown ||
                                 message == kWmMButtonUp ||
                                 message == kWmMButtonDblClk
                             ? kVkMButton
                             : 0;
    if (vk) {
        bool down = message == kWmLButtonDown ||
                    message == kWmRButtonDown ||
                    message == kWmMButtonDown ||
                    message == kWmLButtonDblClk ||
                    message == kWmRButtonDblClk ||
                    message == kWmMButtonDblClk;
        *KeyMap_get_or_insert(&state()->keys, vk) = down;
    }
    Word mk = 0;
    if (key_down(kVkLButton)) mk |= kMkLButton;
    if (key_down(kVkRButton)) mk |= kMkRButton;
    if (key_down(kVkMButton)) mk |= kMkMButton;
    if (key_down(kVkShift)) mk |= kMkShift;
    if (key_down(kVkControl)) mk |= kMkControl;
    Win16Msg m; Win16Msg_init(&m);
    m.hwnd = w;
    m.message = message;
    m.w_param = mk;
    m.l_param = (Win16_Long)(((DWord)(Word)y << 16) | (Word)x);
    m.pt = state()->cursor_pos;
    post_internal(&m);
}
Win16ModifierKeys shim_modifier_keys(void) {
    Win16ModifierKeys m;
    memset(&m, 0, sizeof m);
    m.shift = key_down(kVkShift);
    m.control = key_down(kVkControl);
    m.alt = key_down(kVkMenu);
    m.option_key = m.control;  /* _GetCurModifierKeys mapping */
    m.command_key = m.shift;
    m.caps_lock = key_toggled(kVkCapital);
    m.num_lock = key_toggled(0x90);
    m.scroll_lock = key_toggled(0x91);
    return m;
}
void shim_set_key_toggle(int vk, bool toggled) {
    *KeyMap_get_or_insert(&state()->key_toggles, vk) =
        toggled;
}

/* --- NE resource / dialog / accelerator parsing (bounds-checked) --- */

static uint16_t rd16(ShimByteSpan b, size_t o) {
    return (uint16_t)(b.data[o] | (b.data[o + 1] << 8));
}
static uint32_t rd32(ShimByteSpan b, size_t o) {
    return (uint32_t)b.data[o] | ((uint32_t)b.data[o + 1] << 8) |
           ((uint32_t)b.data[o + 2] << 16) |
           ((uint32_t)b.data[o + 3] << 24);
}
/* sz-or-id field: 0x00 = empty, 0xff + WORD id, else NUL-terminated. */
static bool read_sz_or_id(ShimByteSpan b, size_t *pos, SlString *text,
                          int *id) {
    size_t end;
    sl_string_clear(text);
    *id = -1;
    if (*pos >= b.size) return false;
    if (b.data[*pos] == 0) {
        ++*pos;
        return true;
    }
    if (b.data[*pos] == 0xff) {
        if (*pos + 3 > b.size) return false;
        *id = rd16(b, *pos + 1);
        *pos += 3;
        return true;
    }
    end = *pos;
    while (end < b.size && b.data[end] != 0) ++end;
    if (end >= b.size) return false;
    sl_string_assign_n(text, (const char *)b.data + *pos, end - *pos);
    *pos = end + 1;
    return true;
}

Win16NeParseResult shim_parse_ne_resources(ShimByteSpan exe) {
    Win16NeParseResult out;
    size_t ne, base, pos;
    int shift;
    Win16NeParseResult_init(&out);
#define NE_FAIL(why)                       \
    do {                                   \
        out.ok = false;                    \
        sl_string_assign(&out.error, why); \
        return out;                        \
    } while (0)
    if (exe.size < 0x40 || exe.data[0] != 'M' || exe.data[1] != 'Z')
        NE_FAIL("not an MZ executable");
    ne = rd16(exe, 0x3c);
    if (ne + 0x26 > exe.size || exe.data[ne] != 'N' ||
        exe.data[ne + 1] != 'E')
        NE_FAIL("no NE header");
    base = ne + rd16(exe, ne + 0x24);  /* resource table */
    if (base + 2 > exe.size) NE_FAIL("resource table out of range");
    shift = rd16(exe, base);
    if (shift > 16) NE_FAIL("implausible resource alignment shift");
    pos = base + 2;
    for (;;) {
        Word type, count;
        int i;
        if (pos + 4 > exe.size) NE_FAIL("truncated type entry");
        type = rd16(exe, pos);
        count = rd16(exe, pos + 2);
        pos += 4;
        if (type == 0) break;
        if (pos + 4 > exe.size) NE_FAIL("truncated type entry");
        pos += 4;  /* reserved */
        for (i = 0; i < count; ++i) {
            Win16NeResource r;
            Word rid;
            if (pos + 12 > exe.size) NE_FAIL("truncated resource");
            Win16NeResource_init(&r);
            r.type_id = type & 0x7fff;
            r.offset = (size_t)rd16(exe, pos) << shift;
            r.size = (size_t)rd16(exe, pos + 2) << shift;
            r.flags = rd16(exe, pos + 4);
            rid = rd16(exe, pos + 6);
            pos += 12;
            if (rid & 0x8000) {
                r.id = rid & 0x7fff;
            } else {
                size_t np = base + rid;
                if (np >= exe.size ||
                    np + 1 + exe.data[np] > exe.size) {
                    Win16NeResource_free(&r);
                    NE_FAIL("resource name out of range");
                }
                sl_string_assign_n(&r.name,
                                   (const char *)exe.data + np + 1,
                                   exe.data[np]);
            }
            if (r.offset > exe.size) {
                Win16NeResource_free(&r);
                NE_FAIL("resource payload out of range");
            }
            SL_VEC_PUSH(out.resources, r);
        }
    }
    out.ok = true;
    return out;
#undef NE_FAIL
}
const Win16NeResource *shim_find_ne_resource_by_id(
    const Win16NeParseResult *parsed, int type_id, int id) {
    size_t i;
    for (i = 0; i < parsed->resources.size; ++i) {
        const Win16NeResource *r = &parsed->resources.data[i];
        if (r->type_id == type_id && r->id == id) return r;
    }
    return NULL;
}
const Win16NeResource *shim_find_ne_resource_by_name(
    const Win16NeParseResult *parsed, int type_id, const char *name) {
    size_t i;
    for (i = 0; i < parsed->resources.size; ++i) {
        const Win16NeResource *r = &parsed->resources.data[i];
        if (r->type_id == type_id &&
            sl_string_eq(&r->name, name ? name : ""))
            return r;
    }
    return NULL;
}

Win16DialogParseResult shim_parse_dialog_template(ShimByteSpan b) {
    Win16DialogParseResult out;
    Win16DialogTemplate *d;
    int cdit, i, caption_id;
    size_t pos;
    Win16DialogParseResult_init(&out);
    d = &out.dialog;
#define DLG_FAIL(why)                      \
    do {                                   \
        out.ok = false;                    \
        sl_string_assign(&out.error, why); \
        return out;                        \
    } while (0)
    if (b.size < 13) DLG_FAIL("dialog template too short");
    d->style = rd32(b, 0);
    cdit = b.data[4];
    d->x = rd16(b, 5);
    d->y = rd16(b, 7);
    d->cx = rd16(b, 9);
    d->cy = rd16(b, 11);
    pos = 13;
    caption_id = -1;  /* caption id form does not occur in practice */
    if (!read_sz_or_id(b, &pos, &d->menu, &d->menu_id) ||
        !read_sz_or_id(b, &pos, &d->class_name, &d->class_id) ||
        !read_sz_or_id(b, &pos, &d->caption, &caption_id))
        DLG_FAIL("truncated dialog header strings");
    if (d->style & 0x40) {  /* DS_SETFONT */
        int face_id = -1;
        if (pos + 2 > b.size) DLG_FAIL("truncated dialog font");
        d->font_points = rd16(b, pos);
        pos += 2;
        if (!read_sz_or_id(b, &pos, &d->font_face, &face_id))
            DLG_FAIL("truncated dialog font face");
    }
    for (i = 0; i < cdit; ++i) {
        Win16DialogItemTemplate item;
        int extra;
        if (pos + 14 > b.size) DLG_FAIL("truncated dialog item");
        Win16DialogItemTemplate_init(&item);
        item.x = rd16(b, pos);
        item.y = rd16(b, pos + 2);
        item.cx = rd16(b, pos + 4);
        item.cy = rd16(b, pos + 6);
        item.id = (int16_t)rd16(b, pos + 8);
        item.style = rd32(b, pos + 10);
        pos += 14;
#define ITEM_FAIL(why)                        \
        do {                                  \
            Win16DialogItemTemplate_free(&item); \
            DLG_FAIL(why);                    \
        } while (0)
        if (pos >= b.size) ITEM_FAIL("truncated dialog item class");
        if (b.data[pos] >= 0x80 && b.data[pos] <= 0x85) {
            item.class_atom = b.data[pos++];
        } else {
            int class_id = -1;
            if (!read_sz_or_id(b, &pos, &item.class_name, &class_id))
                ITEM_FAIL("truncated dialog item class");
            if (class_id >= 0) item.class_atom = class_id;
        }
        if (!read_sz_or_id(b, &pos, &item.text, &item.text_id))
            ITEM_FAIL("truncated dialog item text");
        if (pos >= b.size) ITEM_FAIL("truncated dialog item extra");
        extra = b.data[pos++];
        if (pos + (size_t)extra > b.size)
            ITEM_FAIL("dialog item extra out of range");
        sl_bytes_clear(&item.extra);
        sl_bytes_append(&item.extra, b.data + pos, (size_t)extra);
        pos += (size_t)extra;
        SL_VEC_PUSH(d->items, item);
#undef ITEM_FAIL
    }
    d->bytes_consumed = pos;
    out.ok = true;
    return out;
#undef DLG_FAIL
}
bool shim_register_dialog_template_by_id(int id, ShimByteSpan bytes) {
    Win16DialogParseResult parsed =
        shim_parse_dialog_template(bytes);
    char name[24];
    Win16DialogTemplate *slot;
    if (!parsed.ok) {
        Win16DialogParseResult_free(&parsed);
        return false;
    }
    snprintf(name, sizeof name, "#%d", id);
    slot = DialogTemplateMap_get_or_insert(&state()->dialog_templates,
                                           name);
    Win16DialogTemplate_assign(slot, &parsed.dialog);
    Win16DialogParseResult_free(&parsed);
    return true;
}
bool shim_register_dialog_template_by_name(const char *name,
                                           ShimByteSpan bytes) {
    Win16DialogParseResult parsed =
        shim_parse_dialog_template(bytes);
    Win16DialogTemplate *slot;
    if (!parsed.ok) {
        Win16DialogParseResult_free(&parsed);
        return false;
    }
    slot = DialogTemplateMap_get_or_insert(&state()->dialog_templates,
                                           name ? name : "");
    Win16DialogTemplate_assign(slot, &parsed.dialog);
    Win16DialogParseResult_free(&parsed);
    return true;
}
const Win16DialogTemplate *shim_dialog_template(int id) {
    char name[24];
    snprintf(name, sizeof name, "#%d", id);
    /* Borrowed pointer into shim state: invalidated by registering
     * another template or by shim_reset. */
    return DialogTemplateMap_find(&state()->dialog_templates, name);
}
int shim_dialog_box_indirect_bytes(ShimByteSpan templ, Hwnd parent,
                                   DlgProc proc) {
    Win16DialogParseResult parsed =
        shim_parse_dialog_template(templ);
    int result;
    if (!parsed.ok) {
        Win16DialogParseResult_free(&parsed);
        return -1;
    }
    result = run_dialog("(indirect)", parent, proc, &parsed.dialog);
    Win16DialogParseResult_free(&parsed);
    return result;
}
int shim_register_accelerator_table(Haccel accel, ShimByteSpan bytes) {
    AccelEntryVec entries;
    AccelEntryVec *slot;
    size_t pos, i;
    int count;
    SL_VEC_INIT(entries);
    for (pos = 0;; pos += 5) {
        unsigned char fvirt;
        AccelEntry e;
        if (pos + 5 > bytes.size) {
            SL_VEC_FREE(entries);
            return -1;
        }
        fvirt = bytes.data[pos];
        e.virtkey = (fvirt & 0x01) != 0;
        e.shift = (fvirt & 0x04) != 0;
        e.ctrl = (fvirt & 0x08) != 0;
        e.alt = (fvirt & 0x10) != 0;
        e.vk = rd16(bytes, pos + 1);
        e.cmd = rd16(bytes, pos + 3);
        SL_VEC_PUSH(entries, e);
        if (fvirt & 0x80) break;  /* last entry */
        if (entries.size > 4096) {
            SL_VEC_FREE(entries);
            return -1;
        }
    }
    slot = AcceleratorMap_get_or_insert(&state()->accelerators, accel);
    /* Hunt 4: registering a table defines it; appending made
     * every shim_load_ne_ui_resources reload duplicate all
     * entries (62 -> 3348 after 53 reloads).  Replace on
     * success only -- a failed parse above leaves the old
     * table intact. */
    SL_VEC_CLEAR(*slot);
    for (i = 0; i < entries.size; ++i)
        SL_VEC_PUSH(*slot, entries.data[i]);
    count = (int)entries.size;
    SL_VEC_FREE(entries);
    return count;
}
size_t shim_accelerator_count(Haccel accel) {
    AccelEntryVec *found =
        AcceleratorMap_find(&state()->accelerators, accel);
    return found ? found->size : 0;
}
Haccel shim_load_ne_ui_resources(ShimByteSpan exe,
                                 int *dialogs_loaded) {
    Win16NeParseResult parsed;
    Haccel accel = 0;
    size_t i;
    if (dialogs_loaded) *dialogs_loaded = 0;
    parsed = shim_parse_ne_resources(exe);
    if (!parsed.ok) {
        Win16NeParseResult_free(&parsed);
        return 0;
    }
    for (i = 0; i < parsed.resources.size; ++i) {
        const Win16NeResource *r = &parsed.resources.data[i];
        size_t avail = exe.size - r->offset;
        ShimByteSpan payload =
            shim_byte_span(exe.data + r->offset,
                           sl_min_sz(r->size, avail));
        if (r->type_id == 5) {  /* RT_DIALOG */
            bool ok = r->id >= 0
                          ? shim_register_dialog_template_by_id(
                                r->id, payload)
                          : shim_register_dialog_template_by_name(
                                sl_string_cstr(&r->name), payload);
            if (ok && dialogs_loaded) ++*dialogs_loaded;
        } else if (r->type_id == 9) {  /* RT_ACCELERATOR */
            accel = resource_handle(
                "accel",
                r->name.size == 0 ? "#0" : sl_string_cstr(&r->name));
            shim_register_accelerator_table(accel, payload);
        }
    }
    Win16NeParseResult_free(&parsed);
    return accel;
}

/* ---- Session 28 item 2: NE cursor resources ------------- */
const char *shim_cursor_name_for_num(int cursor_num) {
    /* _QSetCursorNum 2:0x009a + _LoadFancyCursor 7:0xc866.
     * 0x3ef's string at DGROUP 0x22e8 is unnamed in the
     * decompile; the resource list (notes/resources.md) and
     * the food-artifact tool identify it as FOOD. */
    switch (cursor_num) {
        case 0x3e9: return "TEMPERATURE";
        case 0x3ea: return "ALTITUDE";
        case 0x3eb: return "WATER";
        case 0x3ec: return "BARRIER";
        case 0x3ed: return "TOXIN";
        case 0x3ee: return "MUTAGEN";
        case 0x3ef: return "FOOD";
        case 0x3f0: return "POPULATE";
        case 0x3f1: return "MOISTURE";
        case 0x3f2: return "CLONE";
        case 0x3f3: return "CARROT";
        case 0x3f4: return "PENCIL";
        case 0x3f5: return "HIGHLIGHT";
        case 0x3f6: return "SMITE";
        case 0x3f7: return "OPENHAND";
        case 0x3f8: return "SHOWGENE";
        case 0x3f9: return "SHOWPHENOTYPE";
        case 0x3fa: return "SPECIATE";
        case 0x3fb: return "SHOWVARIABLE";
        case 0x3fc: return "CLONEINACTION";
        case 0x3fd: return "CLOSEDHAND";
        default: return NULL;
    }
}
static uint16_t shim_rd16(const uint8_t *p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}
static uint32_t shim_rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
bool shim_cursor_from_ne(ShimByteSpan exe, const char *name,
                         int *hot_x, int *hot_y,
                         uint8_t and_mask[128],
                         uint8_t xor_mask[128]) {
    Win16NeParseResult parsed;
    const Win16NeResource *group;
    const Win16NeResource *image = NULL;
    const uint8_t *g;
    const uint8_t *im;
    size_t gsize, isize;
    int image_id = -1;
    int row;
    if (!exe.data || !name || !and_mask || !xor_mask)
        return false;
    parsed = shim_parse_ne_resources(exe);
    if (!parsed.ok) {
        Win16NeParseResult_free(&parsed);
        return false;
    }
    group = shim_find_ne_resource_by_name(&parsed, 12, name);
    if (group && group->offset < exe.size) {
        g = exe.data + group->offset;
        gsize = sl_min_sz(group->size, exe.size - group->offset);
        /* NE cursor group: reserved, type(2=cursor), count;
         * entry WORDs w,h,planes,bitcount, bytes DWORD,
         * id WORD (14 bytes).  Verified on disc groups:
         * 32x64 1bpp, 0x134 bytes. */
        if (gsize >= 6 + 14 && shim_rd16(g + 2) == 2 &&
            shim_rd16(g + 4) >= 1)
            image_id = shim_rd16(g + 6 + 12);
    }
    if (image_id >= 0)
        image = shim_find_ne_resource_by_id(&parsed, 1, image_id);
    if (!image || image->offset >= exe.size) {
        Win16NeParseResult_free(&parsed);
        return false;
    }
    im = exe.data + image->offset;
    isize = sl_min_sz(image->size, exe.size - image->offset);
    /* RT_CURSOR payload: hotspot x/y WORDs, then a 1bpp DIB
     * (BITMAPINFOHEADER, height = 2*32, 2 palette entries),
     * XOR mask (128 B) then AND mask (128 B), rows bottom-up. */
    if (isize < 4 + 40 + 8 + 256 || shim_rd32(im + 4) != 40 ||
        (int32_t)shim_rd32(im + 8) != 32 ||
        (int32_t)shim_rd32(im + 12) != 64 ||
        shim_rd16(im + 16) != 1 || shim_rd16(im + 18) != 1) {
        Win16NeParseResult_free(&parsed);
        return false;
    }
    if (hot_x) *hot_x = shim_rd16(im);
    if (hot_y) *hot_y = shim_rd16(im + 2);
    for (row = 0; row < 32; ++row) {
        const uint8_t *xor_row = im + 4 + 40 + 8 + (31 - row) * 4;
        const uint8_t *and_row =
            im + 4 + 40 + 8 + 128 + (31 - row) * 4;
        memcpy(xor_mask + row * 4, xor_row, 4);
        memcpy(and_mask + row * 4, and_row, 4);
    }
    Win16NeParseResult_free(&parsed);
    return true;
}
bool shim_icon_from_ne(ShimByteSpan exe, const char *name,
                       uint8_t rgba[32 * 32 * 4]) {
    Win16NeParseResult parsed;
    const Win16NeResource *group;
    const Win16NeResource *image = NULL;
    const uint8_t *g;
    const uint8_t *im;
    size_t gsize, isize;
    int image_id = -1;
    int bpp, colors, row_bytes, x, y;
    const uint8_t *palette, *xor_bits, *and_bits;
    if (!exe.data || !name || !rgba) return false;
    parsed = shim_parse_ne_resources(exe);
    if (!parsed.ok) {
        Win16NeParseResult_free(&parsed);
        return false;
    }
    group = shim_find_ne_resource_by_name(&parsed, 14, name);
    if (group && group->offset < exe.size) {
        g = exe.data + group->offset;
        gsize = sl_min_sz(group->size, exe.size - group->offset);
        /* Icon group entry is 14 bytes like cursor, type 1. */
        if (gsize >= 6 + 14 && shim_rd16(g + 2) == 1 &&
            shim_rd16(g + 4) >= 1)
            image_id = shim_rd16(g + 6 + 12);
    }
    if (image_id >= 0)
        image = shim_find_ne_resource_by_id(&parsed, 3, image_id);
    if (!image || image->offset >= exe.size) {
        Win16NeParseResult_free(&parsed);
        return false;
    }
    im = exe.data + image->offset;
    isize = sl_min_sz(image->size, exe.size - image->offset);
    if (isize < 40 || shim_rd32(im) != 40 ||
        (int32_t)shim_rd32(im + 4) != 32 ||
        (int32_t)shim_rd32(im + 8) != 64 ||
        shim_rd16(im + 12) != 1) {
        Win16NeParseResult_free(&parsed);
        return false;
    }
    bpp = shim_rd16(im + 14);
    if (bpp != 1 && bpp != 4 && bpp != 8) {
        Win16NeParseResult_free(&parsed);
        return false;
    }
    colors = 1 << bpp;
    row_bytes = ((32 * bpp + 31) / 32) * 4;
    palette = im + 40;
    xor_bits = palette + (size_t)colors * 4;
    and_bits = xor_bits + (size_t)row_bytes * 32;
    if ((size_t)(and_bits - im) + 128 > isize) {
        Win16NeParseResult_free(&parsed);
        return false;
    }
    for (y = 0; y < 32; ++y) {
        const uint8_t *xr =
            xor_bits + (size_t)(31 - y) * (size_t)row_bytes;
        const uint8_t *ar = and_bits + (31 - y) * 4;
        for (x = 0; x < 32; ++x) {
            int idx;
            uint8_t *px = rgba + ((size_t)y * 32 + (size_t)x) * 4;
            if (bpp == 8)
                idx = xr[x];
            else if (bpp == 4)
                idx = (x & 1) ? (xr[x / 2] & 0xf) : (xr[x / 2] >> 4);
            else
                idx = (xr[x / 8] >> (7 - (x & 7))) & 1;
            if (idx >= colors) idx = 0;
            px[0] = palette[idx * 4 + 2];
            px[1] = palette[idx * 4 + 1];
            px[2] = palette[idx * 4 + 0];
            px[3] = ((ar[x / 8] >> (7 - (x & 7))) & 1) ? 0 : 255;
        }
    }
    Win16NeParseResult_free(&parsed);
    return true;
}
