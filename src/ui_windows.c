/* See ui_windows.h for provenance.  Session-8 partial work
 * converted as-is; behaviour identical to the C++ header. */
#include "ui_windows.h"

#include <stdlib.h>
#include <string.h>

void ObjectDef_init(ObjectDef *self) {
    memset(self, 0, sizeof *self);
    sl_bytes_init(&self->tail);
}
void ObjectDef_free(ObjectDef *self) {
    sl_bytes_free(&self->tail);
    ObjectDef_init(self);
}
void WindowDef_init(WindowDef *self) {
    memset(self, 0, sizeof *self);
    SL_VEC_INIT(self->objects);
}
void WindowDef_free(WindowDef *self) {
    for (size_t i = 0; i < self->objects.size; ++i)
        ObjectDef_free(&self->objects.data[i]);
    SL_VEC_FREE(self->objects);
    WindowDef_init(self);
}
void WingalfWindows_init(WingalfWindows *self) {
    SL_VEC_INIT(self->windows);
    self->skipped_type0 = 0;
}
void WingalfWindows_free(WingalfWindows *self) {
    for (size_t i = 0; i < self->windows.size; ++i)
        WindowDef_free(&self->windows.data[i]);
    SL_VEC_FREE(self->windows);
    WingalfWindows_init(self);
}

bool parse_window_def(int index, SlConstByteSpan payload, WindowDef *out) {
    if (payload.size < 0x2c) return false;
    const int16_t count = ui_windows_rds16(payload, 0x0c);
    const int16_t total = ui_windows_rds16(payload, 0x0e);
    if (count < 0 || count > 255) return false;
    if (total != (int16_t)payload.size) return false;
    size_t off = 0x2c + (size_t)count * 4;
    if (off > payload.size) return false;
    WindowDef w;
    WindowDef_init(&w);
    w.index = index;
    for (int i = 0; i < 22; ++i)
        w.header[i] = ui_windows_rds16(payload, (size_t)i * 2);
    w.rect[0] = w.header[0];
    w.rect[1] = w.header[1];
    w.rect[2] = w.header[2];
    w.rect[3] = w.header[3];
    for (int i = 0; i < count; ++i) {
        if (off + 0x26 > payload.size) {
            WindowDef_free(&w);
            return false;
        }
        ObjectDef o;
        ObjectDef_init(&o);
        o.index = i;
        for (int c = 0; c < 4; ++c) {
            o.stored_rect[c] =
                ui_windows_rds16(payload, off + (size_t)c * 2);
            o.offset[c] =
                ui_windows_rds16(payload, off + 8 + (size_t)c * 2);
            o.anchor[c] =
                ui_windows_rds16(payload, off + 0x10 + (size_t)c * 2);
            o.mode[c] =
                ui_windows_rds16(payload, off + 0x18 + (size_t)c * 2);
        }
        o.group = payload.data[off + 0x20];
        o.type = payload.data[off + 0x21];
        o.record_size = ui_windows_rds16(payload, off + 0x22);
        o.flags24 = payload.data[off + 0x24];
        o.flags25 = payload.data[off + 0x25];
        if (o.record_size < 0x26 ||
            off + (size_t)o.record_size > payload.size) {
            ObjectDef_free(&o);
            WindowDef_free(&w);
            return false;
        }
        sl_bytes_append(&o.tail, payload.data + off + 0x26,
                        (size_t)o.record_size - 0x26);
        memcpy(o.client_rect, o.stored_rect, sizeof o.client_rect);
        SL_VEC_PUSH(w.objects, o);
        off += (size_t)o.record_size;
    }
    if (off != payload.size) {
        WindowDef_free(&w);
        return false;
    }
    if (out) {
        WindowDef_free(out);
        *out = w;
    } else {
        WindowDef_free(&w);
    }
    return true;
}

static bool ui_windows_fail(SlString *error, const char *msg) {
    if (error) sl_string_assign(error, msg);
    return false;
}

bool parse_wingalf_windows(SlConstByteSpan dat, SlConstByteSpan ndx,
                           WingalfWindows *out, SlString *error) {
    if (dat.size < 14 || ndx.size < 20)
        return ui_windows_fail(error, "archive too small");
    if (ui_windows_rd32(dat, 0) != 0x12345678u)
        return ui_windows_fail(error, "bad DAT magic");
    const uint32_t count = ui_windows_rd16(dat, 4);
    if (ui_windows_rd32(dat, 6) != dat.size - 14)
        return ui_windows_fail(error, "DAT payload size mismatch");
    if (ui_windows_rd32(ndx, 0) != count)
        return ui_windows_fail(error, "NDX count mismatch");
    if (ndx.size != 20 + (size_t)count * 8)
        return ui_windows_fail(error, "NDX size mismatch");
    WingalfWindows result;
    WingalfWindows_init(&result);
    for (uint32_t i = 0; i < count; ++i) {
        const size_t e = 20 + (size_t)i * 8;
        const uint32_t off = ui_windows_rd32(ndx, e);
        const int index = ui_windows_rd16(ndx, e + 4);
        const int type = ndx.data[e + 6];
        if (type != 0) continue;
        const size_t pos = 14 + off;
        if (pos + 10 > dat.size) {
            WingalfWindows_free(&result);
            return ui_windows_fail(error, "record offset out of range");
        }
        if (ui_windows_rd32(dat, pos) != 0x12345678u) {
            WingalfWindows_free(&result);
            return ui_windows_fail(error, "bad record magic");
        }
        const size_t size = ui_windows_rd16(dat, pos + 6);
        if (pos + 10 + size > dat.size) {
            WingalfWindows_free(&result);
            return ui_windows_fail(error, "record payload out of range");
        }
        WindowDef w;
        WindowDef_init(&w);
        if (parse_window_def(
                index, sl_const_byte_span(dat.data + pos + 10, size), &w)) {
            SL_VEC_PUSH(result.windows, w);
        } else {
            WindowDef_free(&w);
            ++result.skipped_type0;
        }
    }
    /* Insertion sort by index (was std::sort; indices are unique in
     * practice, and the sort is stable here). */
    for (size_t i = 1; i < result.windows.size; ++i) {
        WindowDef tmp = result.windows.data[i];
        size_t j = i;
        while (j > 0 && result.windows.data[j - 1].index > tmp.index) {
            result.windows.data[j] = result.windows.data[j - 1];
            --j;
        }
        result.windows.data[j] = tmp;
    }
    if (out) {
        WingalfWindows_free(out);
        *out = result;
    } else {
        WingalfWindows_free(&result);
    }
    return true;
}

void recalc_windows(WingalfWindows *all, bool framed) {
    const int16_t kSentinel = (int16_t)-32768;
    const size_t nw = all->windows.size;
    /* Working absolute rects, sentinel-initialised like Recalc:
     * work[wi] is an array of int16_t[4], one per object. */
    int16_t (**work)[4] =
        (int16_t (**)[4])sl_calloc(nw ? nw : 1, sizeof *work);
    for (size_t wi = 0; wi < nw; ++wi) {
        const size_t no = all->windows.data[wi].objects.size;
        work[wi] = (int16_t (*)[4])sl_malloc((no ? no : 1) * sizeof *work[wi]);
        for (size_t oi = 0; oi < no; ++oi) {
            work[wi][oi][0] = kSentinel;
            work[wi][oi][1] = kSentinel;
            work[wi][oi][2] = kSentinel;
            work[wi][oi][3] = kSentinel;
        }
    }
    for (int iter = 0; iter < 64; ++iter) {
        bool changed = false;
        for (size_t wi = 0; wi < nw; ++wi) {
            WindowDef *w = &all->windows.data[wi];
            for (size_t oi = 0; oi < w->objects.size; ++oi) {
                ObjectDef *o = &w->objects.data[oi];
                int16_t off[4];
                memcpy(off, o->offset, sizeof off);
                if (o->flags24 & kFlagAutoSize) {
                    /* _win_AutoSize result lands in offset[2]/[3]. */
                    off[2] = (int16_t)(o->stored_rect[2] - o->stored_rect[0]);
                    off[3] = (int16_t)(o->stored_rect[3] - o->stored_rect[1]);
                }
                for (int c = 0; c < 4; ++c) {
                    int32_t base = 0;
                    bool ok = true;
                    switch (o->mode[c]) {
                        case 0: base = 0; break;
                        case 1: case 2: case 3: case 4: {
                            const int aw = (o->anchor[c] >> 8) & 0xff;
                            const int ao = o->anchor[c] & 0xff;
                            size_t awi = nw;
                            for (size_t i = 0; i < nw; ++i) {
                                if (all->windows.data[i].index == aw) {
                                    awi = i;
                                    break;
                                }
                            }
                            if (awi == nw ||
                                ao >= (int)all->windows.data[awi]
                                          .objects.size) {
                                ok = false;
                                break;
                            }
                            base = work[awi][ao][o->mode[c] - 1];
                            if (base == kSentinel) ok = false;
                            break;
                        }
                        case 5: {
                            /* Header word at +0x10 + 2*anchor. */
                            const int hw = 8 + o->anchor[c];
                            if (hw < 0 || hw >= 22) {
                                ok = false;
                                break;
                            }
                            base = w->header[hw];
                            break;
                        }
                        default: ok = false; break;
                    }
                    const int16_t value =
                        ok ? (int16_t)(base + off[c]) : kSentinel;
                    if (work[wi][oi][c] != value) {
                        work[wi][oi][c] = value;
                        changed = true;
                    }
                }
            }
        }
        if (!changed) break;
    }
    for (size_t wi = 0; wi < nw; ++wi) {
        WindowDef *w = &all->windows.data[wi];
        if (w->objects.size > 0) {
            memcpy(w->rect, work[wi][0], sizeof w->rect);
            if (w->objects.data[0].type == 0x0f &&
                w->objects.data[0].tail.size >= 3) {
                /* Inset by the byte at object0+0x28 (tail[2]). */
                const int inset = w->objects.data[0].tail.data[2];
                w->rect[0] = (int16_t)(w->rect[0] + inset);
                w->rect[1] = (int16_t)(w->rect[1] + inset);
                w->rect[2] = (int16_t)(w->rect[2] - (inset + 1));
                w->rect[3] = (int16_t)(w->rect[3] - (inset + 1));
            }
        }
        const bool title_offset =
            (w->header[14] & 4) != 0 ||
            (w->objects.size >= 2 &&
             (w->objects.data[1].type == 0x0c ||
              w->objects.data[1].type == 0x12));
        for (size_t oi = 0; oi < w->objects.size; ++oi) {
            ObjectDef *o = &w->objects.data[oi];
            int16_t r[4];
            memcpy(r, work[wi][oi], sizeof r);
            o->rect_resolved = r[0] != kSentinel && r[1] != kSentinel &&
                               r[2] != kSentinel && r[3] != kSentinel;
            if (!o->rect_resolved) {
                memcpy(o->client_rect, o->stored_rect,
                       sizeof o->client_rect);
                continue;
            }
            if (r[2] < r[0]) {
                const int16_t tmp = r[0]; r[0] = r[2]; r[2] = tmp;
            }
            if (r[3] < r[1]) {
                const int16_t tmp = r[1]; r[1] = r[3]; r[3] = tmp;
            }
            const int dx = w->rect[0] + (framed ? 2 : 0);
            const int dy =
                w->rect[1] + (title_offset ? 0x12 : (framed ? 2 : 0));
            r[0] = (int16_t)(r[0] - dx);
            r[2] = (int16_t)(r[2] - dx - 1);
            r[1] = (int16_t)(r[1] - dy);
            r[3] = (int16_t)(r[3] - dy - 1);
            memcpy(o->client_rect, r, sizeof o->client_rect);
        }
    }
    for (size_t wi = 0; wi < nw; ++wi) free(work[wi]);
    free(work);
}

size_t register_window_objects(GameInputHandler *handler,
                               const WindowDef *w, bool all_objects) {
    size_t n = 0;
    for (size_t i = 0; i < w->objects.size; ++i) {
        const ObjectDef *o = &w->objects.data[i];
        if (!o->rect_resolved) continue;
        UiObject u;
        UiObject_init(&u);
        u.id = (w->index << 8) | o->index;
        u.kind = (UiWindowKind)w->index;
        u.rect.left = o->client_rect[0];
        u.rect.top = o->client_rect[1];
        u.rect.right = (int16_t)(o->client_rect[2] + 1);
        u.rect.bottom = (int16_t)(o->client_rect[3] + 1);
        u.type = o->type;
        u.flags24 = o->flags24;
        u.flags25 = o->flags25;
        u.group = o->group;
        u.selected = (o->flags24 & kFlagSelected) != 0;
        /* Session 49: three selectable objects carry no
         * visible bit because their content is custom-drawn:
         * the map area (0x102, click-to-centre) and the
         * species strips (0x324/0x428).  Requiring the visible
         * bit made all three dead clicks.  Frame objects
         * (type 0x0f, also selectable-only in some windows)
         * stay non-hit-testable: panel-background detection
         * relies on them being invisible. */
        const bool custom_drawn =
            u.id == 0x102 || u.id == 0x324 || u.id == 0x428;
        u.visible =
            (all_objects || (o->flags24 & kFlagSelectable) != 0) &&
            (((o->flags24 & kFlagVisible) != 0) || custom_drawn);
        GameInputHandler_add_object(handler, &u);
        ++n;
    }
    return n;
}

int object_color_index(const ObjectDef *o, bool selected) {
    if (o->tail.size < 2) return 0;
    return selected ? o->tail.data[1] : o->tail.data[0];
}
int object_font_id(const ObjectDef *o) {
    return o->tail.size >= 3 ? o->tail.data[2] : 0;
}
int object_bitmap_id(const ObjectDef *o, bool selected) {
    /* Type 0x06: id word at +0x28.  Type 0x0d: SELECTED id at
     * +0x28, unselected at +0x2a (session 26 ribbon map:
     * _win_DrawObjectI case 0xd adds 2 when selected bit clear;
     * verified against Populate depressed/raised art and ON/OFF
     * captions 1606/1607). */
    const size_t at = (o->type == 0x0d && !selected) ? 4 : 2;
    if (o->tail.size < at + 2) return 0;
    return o->tail.data[at] | (o->tail.data[at + 1] << 8);
}
int object_gauge_value(const ObjectDef *o) {
    if (o->tail.size < 8) return 0;
    return (int16_t)(o->tail.data[6] | (o->tail.data[7] << 8));
}
void object_inline_string(const ObjectDef *o, SlString *out) {
    sl_string_clear(out);
    size_t at = 0;
    switch (o->type) {
        case 5: case 9: case 0x0c: at = 4; break;
        case 0x10: case 0x11: case 0x12: at = 8; break;
        default: return;
    }
    if (o->tail.size <= at) return;
    size_t end = at;
    while (end < o->tail.size && o->tail.data[end] != 0) ++end;
    sl_string_assign_n(out, (const char *)(o->tail.data + at), end - at);
}

/* One quadrant-field step: bits 0x38 of cell_lo at (x,y), +-8,
 * clamped exactly as _ChangeMoistTempSingle. */
static bool ui_windows_step_climate(EditToolLayers *l, int x, int y,
                                    bool raise) {
    if (x < 0 || y < 0 || x >= l->cols || y >= l->rows) return false;
    uint8_t *b = &l->cell_lo.data[(size_t)y * (size_t)l->cols + (size_t)x];
    if (raise) {
        if ((*b & 0x38) >= 0x38) return false;
        *b = (uint8_t)(*b + 8);
    } else {
        if ((*b & 0x38) == 0) return false;
        *b = (uint8_t)(*b - 8);
    }
    return true;
}
/* One hill step: pres bits 0x78 +-8 (asymmetric floor,
 * _ChangeHillSingle); raising also clears cell_lo bits 0xc0, and
 * every touched cell gets cell_lo bit2 set. */
static bool ui_windows_step_hill(EditToolLayers *l, int x, int y,
                                 bool raise) {
    if (x < 0 || y < 0 || x >= l->cols || y >= l->rows) return false;
    const size_t i = (size_t)y * (size_t)l->cols + (size_t)x;
    bool changed = false;
    if (raise) {
        if ((l->pres.data[i] & 0x78) < 0x78) {
            l->pres.data[i] = (uint8_t)(l->pres.data[i] + 8);
            changed = true;
        }
        l->cell_lo.data[i] = (uint8_t)(l->cell_lo.data[i] & 0x3f);
    } else if ((l->pres.data[i] & 0x78) > 8) {
        l->pres.data[i] = (uint8_t)(l->pres.data[i] - 8);
        changed = true;
    }
    l->cell_lo.data[i] = (uint8_t)(l->cell_lo.data[i] | 4);
    return changed;
}

typedef struct {
    EditToolLayers *layers;
    bool hill;
    bool raise;
    int n_changed;
} EditToolStepCtx;
static void edit_tool_step(EditToolStepCtx *ctx, int sx, int sy) {
    const bool c = ctx->hill
                       ? ui_windows_step_hill(ctx->layers, sx, sy, ctx->raise)
                       : ui_windows_step_climate(ctx->layers, sx, sy,
                                                 ctx->raise);
    if (c) ++ctx->n_changed;
}
static void edit_tool_visit(EditToolStepCtx *ctx, const EditToolRng *rng,
                            int pct, int sx, int sy) {
    if (rng->percent.fn && rng->percent.fn(rng->percent.ctx, pct))
        edit_tool_step(ctx, sx, sy);
}

EditToolResult apply_terrain_tool(int tool, int cx, int cy,
                                  EditToolLayers *layers,
                                  const EditToolRng *rng, bool modifier,
                                  int *changed) {
    if (!is_terrain_tool(tool)) return EditToolResult_NotTerrainTool;
    if (cx < 0 || cy < 0 || cx >= layers->cols || cy >= layers->rows)
        return EditToolResult_OutOfBounds;
    const bool hill = tool == 0x7d9 || tool == 0x7db;
    const bool temp = tool == 0x7d5 || tool == 0x7d7;
    const bool raise = tool == 0x7d3 || tool == 0x7d7 || tool == 0x7db;
    /* Quadrant alignment (_ProcEditEvent). */
    int x = cx, y = cy;
    if (!hill) {
        y = cy & ~1;
        x = temp ? (cx | 1) : (cx & ~1);
        if (x >= layers->cols) x -= 2;
    }
    EditToolStepCtx ctx;
    ctx.layers = layers;
    ctx.hill = hill;
    ctx.raise = raise;
    ctx.n_changed = 0;
    if (modifier) {
        edit_tool_step(&ctx, x, y);
        if (changed) *changed = ctx.n_changed;
        return EditToolResult_Applied;
    }
    /* Centre: Random()&0x7f < 0x2d gate, only when the field can
     * move (the original short-circuits the RNG draw otherwise). */
    const size_t ci = (size_t)y * (size_t)layers->cols + (size_t)x;
    const bool can_move =
        hill ? (raise ? (layers->pres.data[ci] & 0x78) < 0x78
                      : (layers->pres.data[ci] & 0x78) > 8)
             : (raise ? (layers->cell_lo.data[ci] & 0x38) < 0x38
                      : (layers->cell_lo.data[ci] & 0x38) != 0);
    if (can_move && rng->random_byte.fn &&
        (rng->random_byte.fn(rng->random_byte.ctx) & 0x7f) < 0x2d)
        edit_tool_step(&ctx, x, y);
    const int stride = hill ? 1 : 2;
    static const struct { int radius, pct; } rings[2] = {{2, 20}, {4, 10}};
    for (int ri = 0; ri < 2; ++ri) {
        const int r = rings[ri].radius;
        const int pct = rings[ri].pct;
        for (int sx = x - r; sx <= x + r; sx += stride)
            edit_tool_visit(&ctx, rng, pct, sx, y - r);
        for (int sx = x - r; sx <= x + r; sx += stride)
            edit_tool_visit(&ctx, rng, pct, sx, y + r);
        for (int sy = y - r + stride; sy <= y + r - stride; sy += stride)
            edit_tool_visit(&ctx, rng, pct, x - r, sy);
        for (int sy = y - r + stride; sy <= y + r - stride; sy += stride)
            edit_tool_visit(&ctx, rng, pct, x + r, sy);
    }
    if (changed) *changed = ctx.n_changed;
    return EditToolResult_Applied;
}

const ObjectDef *window_def_find_object(const WindowDef *w,
                                        int object_id) {
    if (!w) return NULL;
    if ((object_id >> 8) != w->index) return NULL;
    const int index = object_id & 0xff;
    for (size_t i = 0; i < w->objects.size; ++i)
        if (w->objects.data[i].index == index)
            return &w->objects.data[i];
    return NULL;
}
