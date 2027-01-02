/* See input_handlers.h for provenance.  Session-8 partial work
 * converted as-is; behaviour identical to the C++ header. */
#include "input_handlers.h"

#include "lifetutor.h" /* tutor_help_key_down (_HelpKeyDown) */

#include <string.h>

void InputHooks_init(InputHooks *self) { memset(self, 0, sizeof *self); }

void GameInputState_init(GameInputState *self) {
    memset(self, 0, sizeof *self);
    self->sim_speed = 2;
    self->click_cell_num = -1;
    self->click_cell_x = -1;
    self->click_cell_y = -1;
    self->stored_f9 = -1;
    /* 0xfdac cycle variable (DAT_1070_23ac): a raw _SZ_BeginSong
     * code, not an index.  Initial 0x2af9 is an assumption (the
     * DGROUP initial value was not recovered; session12_sound.md).
     * MainLoop's SoundMain.cycle_code is authoritative when wired;
     * this mirror keeps standalone begin_song hook consumers on
     * the exact raw-code sequence. */
    self->song_index = 0x2af9;
}

void GameInputHandler_init(GameInputHandler *self, SimState *sim,
                           const InputHooks *hooks) {
    self->sim = sim;
    if (hooks) {
        self->hooks = *hooks;
    } else {
        InputHooks_init(&self->hooks);
    }
    GameInputState_init(&self->state);
    EditView_init(&self->edit_view);
    SL_VEC_INIT(self->objects);
    SL_VEC_INIT(self->cheat_codes);
    self->space_is_cheat_path = false;
    self->active_kind = UiWindowKind_Edit;
    self->has_active_kind = false;
    /* Session 23 item 8 (valgrind): these four were added after
     * init was written and never initialised here, so arrow-key
     * clamping and hit-test origin translation read stack
     * garbage whenever the setters had not run first. */
    self->active_origin_x = 0;
    self->active_origin_y = 0;
    self->cursor_surface_w = 0;
    self->cursor_surface_h = 0;
    memset(self->kind_origin_x, 0, sizeof self->kind_origin_x);
    memset(self->kind_origin_y, 0, sizeof self->kind_origin_y);
    self->edit_mode = false;
    self->press_was_selected = false;
}

void GameInputHandler_free(GameInputHandler *self) {
    SL_VEC_FREE(self->objects);
    for (size_t i = 0; i < self->cheat_codes.size; ++i)
        sl_string_free(&self->cheat_codes.data[i]);
    SL_VEC_FREE(self->cheat_codes);
    self->sim = NULL;
    InputHooks_init(&self->hooks);
    GameInputState_init(&self->state);
    EditView_init(&self->edit_view);
    self->space_is_cheat_path = false;
    self->active_kind = UiWindowKind_Edit;
    self->has_active_kind = false;
    self->active_origin_x = 0;
    self->active_origin_y = 0;
    self->cursor_surface_w = 0;
    self->cursor_surface_h = 0;
    memset(self->kind_origin_x, 0, sizeof self->kind_origin_x);
    memset(self->kind_origin_y, 0, sizeof self->kind_origin_y);
    self->edit_mode = false;
    self->press_was_selected = false;
}

void GameInputHandler_set_cheat_codes(GameInputHandler *self,
                                      const SlString *codes, size_t count) {
    for (size_t i = 0; i < self->cheat_codes.size; ++i)
        sl_string_free(&self->cheat_codes.data[i]);
    SL_VEC_CLEAR(self->cheat_codes);
    for (size_t i = 0; i < count; ++i) {
        SlString copy;
        sl_string_init(&copy);
        sl_string_assign_n(&copy, sl_string_cstr(&codes[i]), codes[i].size);
        SL_VEC_PUSH(self->cheat_codes, copy);
    }
}

void GameInputHandler_add_object(GameInputHandler *self,
                                 const UiObject *obj) {
    SL_VEC_PUSH(self->objects, *obj);
}

UiObject *GameInputHandler_find_object(GameInputHandler *self, int x, int y,
                                       const UiWindowKind *kind) {
    for (size_t i = self->objects.size; i > 0; --i) {
        UiObject *o = &self->objects.data[i - 1];
        if (UiObject_contains(o, x, y) && (!kind || o->kind == *kind))
            return o;
    }
    return NULL;
}

/* Hit-test in the foreground window only (hunt 4).  Every
 * WINGALF window's objects are registered, so falling back to
 * any kind made closed windows' objects clickable over the map
 * and over panels.  With an active panel kind, only that kind
 * is hit-tested, translated by its drawn origin (coords become
 * client coords).  With no panel, only the always-open
 * Edit/Map/ribbon kinds (0,1,3,4) are hit-testable; kinds
 * outside the known window enum (drawn-object registration
 * encodes resource ids there) pass through.
 *
 * Session 49: the always-open kinds are drawn at their window
 * rect + client_rect but were hit-tested at client_rect, so
 * every ribbon button/layer/tool click landed a window origin
 * (20px up, plus 7px left on the edit ribbon) from the drawn
 * control; and both ribbon pairs plus both main windows were
 * hit-testable at once, so the hidden edit ribbon shadowed
 * every map layer column and the Edit/Map window object (set
 * as the "active panel" by menu opens) shadowed the ribbon.
 * Now: only the foreground pair for edit_mode is hit-testable,
 * translated by its drawn origin, ribbon before main window;
 * emitted coords are client coords for every kind. */
static UiObject *input_find_kind_translated(GameInputHandler *self,
                                            UiWindowKind kind,
                                            int x, int y,
                                            int *out_x, int *out_y) {
    const int cx = x - self->kind_origin_x[(int)kind];
    const int cy = y - self->kind_origin_y[(int)kind];
    UiObject *obj = GameInputHandler_find_object(self, cx, cy, &kind);
    if (obj) { *out_x = cx; *out_y = cy; }
    return obj;
}
static UiObject *input_find_object_preferred(GameInputHandler *self,
                                             int *x, int *y) {
    const UiWindowKind ribbon = self->edit_mode
                                    ? UiWindowKind_EditRibbon
                                    : UiWindowKind_MapRibbon;
    const UiWindowKind main_win = self->edit_mode
                                      ? UiWindowKind_Edit
                                      : UiWindowKind_Map;
    const bool panel_active =
        self->has_active_kind &&
        self->active_kind != UiWindowKind_Edit &&
        self->active_kind != UiWindowKind_Map &&
        self->active_kind != UiWindowKind_MapRibbon &&
        self->active_kind != UiWindowKind_EditRibbon;
    if (panel_active) {
        /* Session 27: panel first (translated), then the
         * foreground ribbon/main window.  The old exclusive
         * filter killed the ribbon whenever a panel was
         * active. */
        int px = *x - self->active_origin_x;
        int py = *y - self->active_origin_y;
        UiObject *obj = GameInputHandler_find_object(
            self, px, py, &self->active_kind);
        if (obj) { *x = px; *y = py; return obj; }
        /* Session 48: a press on the active panel's own
         * background (inside its frame object rect, hitting
         * no selectable object) must not fall through to the
         * Edit/Map window behind it -- live-driving Populate
         * showed blank-area clicks applying the map tool
         * through the dialog.  The ribbon stays reachable
         * (it sits above the panels).  The frame object is
         * registered invisible (not selectable), so test its
         * rect directly. */
        bool inside_panel = false;
        for (size_t i = 0; i < self->objects.size; ++i) {
            const UiObject *o = &self->objects.data[i];
            if (o->kind == self->active_kind &&
                (o->id & 0xff) == 0 && px >= o->rect.left &&
                px < o->rect.right && py >= o->rect.top &&
                py < o->rect.bottom)
                inside_panel = true;
        }
        obj = input_find_kind_translated(self, ribbon, *x, *y, x, y);
        if (obj) return obj;
        if (!inside_panel) {
            obj = input_find_kind_translated(self, main_win, *x, *y,
                                             x, y);
            if (obj) return obj;
        }
        *x = px; *y = py;
        return NULL;
    }
    UiObject *obj =
        input_find_kind_translated(self, ribbon, *x, *y, x, y);
    if (obj) return obj;
    obj = input_find_kind_translated(self, main_win, *x, *y, x, y);
    if (obj) return obj;
    for (size_t i = self->objects.size; i > 0; --i) {
        UiObject *o = &self->objects.data[i - 1];
        if (((o->kind >= UiWindowKind_Edit &&
              o->kind <= UiWindowKind_CensusHistory) ||
             o->kind == UiWindowKind_WorldBuildingOptions) &&
            o->kind != UiWindowKind_Edit &&
            o->kind != UiWindowKind_Map &&
            o->kind != UiWindowKind_MapRibbon &&
            o->kind != UiWindowKind_EditRibbon)
            continue; /* closed panel/lab/census window */
        if (o->kind == UiWindowKind_Edit ||
            o->kind == UiWindowKind_Map ||
            o->kind == UiWindowKind_MapRibbon ||
            o->kind == UiWindowKind_EditRibbon)
            continue; /* hidden pair member, handled above */
        if (UiObject_contains(o, *x, *y)) return o;
    }
    return NULL;
}

void GameInputHandler_release_held(GameInputHandler *self) {
    if (self->state.held_object != 0) {
        for (size_t i = 0; i < self->objects.size; ++i)
            if (self->objects.data[i].id == self->state.held_object)
                self->objects.data[i].selected = false;
        self->state.held_object = 0;
    }
    self->state.prox_object = 0;
}

void GameInputHandler_toggle_pause(GameInputHandler *self) {
    if (self->state.sim_speed == 0) {
        self->state.sim_speed = self->state.saved_sim_speed == 0
                                    ? 2
                                    : self->state.saved_sim_speed;
    } else {
        self->state.saved_sim_speed = self->state.sim_speed;
        self->state.sim_speed = 0;
    }
}

void GameInputHandler_set_speed(GameInputHandler *self, int speed) {
    self->state.sim_speed = (int16_t)speed;
    self->sim->gLastDawdleTime = (int32_t)Win16_GetTickCount() / 55;
}

int GameInputHandler_speed_menu_checked(const GameInputHandler *self) {
    if (self->state.sim_speed == 0) return 0x31;
    if (self->state.sim_speed >= 1 && self->state.sim_speed <= 4)
        return 0x32 + self->state.sim_speed;
    return -1;
}

static int input_current_modifier_word(void) {
    const Win16ModifierKeys mods = shim_modifier_keys();
    return modifier_word(&mods, (Win16_GetKeyState(kVkInsert) & 0x8000) != 0);
}

static void input_apply_tool_selection(GameInputHandler *self, int object_id,
                                       const ToolSelection *t) {
    if (t->is_toggle) {
        /* _ProcRibbonEvent cases 5/6: flip the edit-on bool; turning
         * BioSelect/Water off while its tool is active resets
         * gBioEditTool to 9999 (the _InitSim "no tool" value),
         * flagged in notes/input_handlers.md. */
        if (object_id == 0x408) {
            self->sim->gBioSelectEditOnBool =
                self->sim->gBioSelectEditOnBool == 0 ? -1 : 0;
            if (self->sim->gBioSelectEditOnBool == 0 &&
                self->sim->gBioEditTool == 1) {
                self->sim->gBioEditTool = 9999;
                self->state.edit_tool_str_index = 0x16;
                for (size_t i = 0; i < self->objects.size; ++i)
                    if (self->objects.data[i].id == 0x415)
                        self->objects.data[i].selected = false;
            }
        } else {
            self->sim->gWaterEditOnBool =
                self->sim->gWaterEditOnBool == 0 ? -1 : 0;
            if (self->sim->gWaterEditOnBool == 0 &&
                self->sim->gBioEditTool == 0x16) {
                self->sim->gBioEditTool = 9999;
                self->state.edit_tool_str_index = 0x16;
                for (size_t i = 0; i < self->objects.size; ++i)
                    if (self->objects.data[i].id == 0x416)
                        self->objects.data[i].selected = false;
            }
        }
        return;
    }
    /* Session 49 (_ProcRibbonEvent, session-26 ribbon map):
     * re-clicking the selected tool button deselects it --
     * tool 9999 (no tool), str index 0x16, cursor 0.  The
     * bio-select button (0x415) is the exception: it pops up
     * its submode menu instead.  press_was_selected is the
     * button state before this press toggled it. */
    if (self->press_was_selected && object_id != 0x415 &&
        self->sim->gBioEditTool == (int16_t)t->tool) {
        self->sim->gBioEditTool = 9999;
        self->state.edit_tool_str_index = 0x16;
        self->state.cursor_num = 0;
        return;
    }
    self->sim->gBioEditTool = (int16_t)t->tool;
    if (t->str_index >= 0) self->state.edit_tool_str_index = t->str_index;
    if (t->cursor_num) self->state.cursor_num = t->cursor_num;
    /* Paired edit-on bools written by the ribbon cases. */
    switch (object_id) {
        case 0x40f: case 0x410:
            self->sim->gMoistEditOnBool = 0;
            self->sim->gTempEditOnBool = -1;
            break;
        case 0x411: case 0x412:
            self->sim->gMoistEditOnBool = -1;
            self->sim->gTempEditOnBool = 0;
            break;
        case 0x413: case 0x414:
            self->sim->gHillEditOnBool = -1;
            break;
        case 0x415: self->sim->gBioSelectEditOnBool = -1; break;
        case 0x416: self->sim->gWaterEditOnBool = -1; break;
        default: break;
    }
    if (t->select_obj) {
        for (size_t i = 0; i < self->objects.size; ++i) {
            if (self->objects.data[i].id == t->select_obj)
                self->objects.data[i].selected = true;
        }
    }
}

static void input_route_object_event(GameInputHandler *self,
                                     const UiEvent *ev) {
    const bool press =
        (ev->event_word & (kEventLeftDown | kEventLeftDblClk)) != 0;
    if (!press) return;
    if (ev->kind == UiWindowKind_EditRibbon) {
        if (ev->object_id == 0x404) { /* pause button */
            if (shim_modifier_keys().option_key) {
                /* Option+pause: single-step (_ProcRibbonEvent). */
                if (self->state.sim_speed != 0)
                    GameInputHandler_toggle_pause(self);
                self->state.sim_speed = 3;
                self->sim->gSingleStep = 1;
                if (self->hooks.single_step.fn)
                    self->hooks.single_step.fn(self->hooks.single_step.ctx);
                self->state.sim_speed = 0;
            } else {
                GameInputHandler_toggle_pause(self);
                self->sim->gLastDawdleTime =
                    (int32_t)Win16_GetTickCount() / 55;
            }
            return;
        }
        if (ev->object_id >= 0x42e && ev->object_id <= 0x430) {
            /* Session 49: terrain caption columns toggle the
             * pair's edit-on bool; turning it off while its
             * tool is active deselects the tool (9999).
             * 0x42e temp, 0x42f moist, 0x430 hill
             * (session-26 ribbon map).  Pre-fix these drawn
             * columns were dead clicks. */
            int16_t *boolp =
                ev->object_id == 0x42e ? &self->sim->gTempEditOnBool
                : ev->object_id == 0x42f
                    ? &self->sim->gMoistEditOnBool
                    : &self->sim->gHillEditOnBool;
            *boolp = *boolp == 0 ? -1 : 0;
            const int tool = self->sim->gBioEditTool;
            const bool pair_tool =
                (ev->object_id == 0x42e &&
                 (tool == 0x7d5 || tool == 0x7d7)) ||
                (ev->object_id == 0x42f &&
                 (tool == 0x7d1 || tool == 0x7d3)) ||
                (ev->object_id == 0x430 &&
                 (tool == 0x7d9 || tool == 0x7db));
            if (*boolp == 0 && pair_tool) {
                self->sim->gBioEditTool = 9999;
                self->state.edit_tool_str_index = 0x16;
                self->state.cursor_num = 0;
                for (size_t i = 0; i < self->objects.size; ++i)
                    if (self->objects.data[i].kind ==
                            UiWindowKind_EditRibbon &&
                        self->objects.data[i].group == 4)
                        self->objects.data[i].selected = false;
            }
            return;
        }
        const ToolSelection t = edit_ribbon_tool(ev->object_id);
        if (t.handled) {
            input_apply_tool_selection(self, ev->object_id, &t);
            return;
        }
    }
    if (ev->kind == UiWindowKind_Map && ev->object_id == 0x102) {
        int cx = 0, cy = 0;
        map_center_target(ev->x, ev->y, self->sim->gMapPixelsH,
                          self->sim->gMapPixelsV, self->edit_view.view_cell_x,
                          self->edit_view.view_cell_y,
                          self->edit_view.map_cell_size_exp, &cx, &cy);
        if (self->hooks.center_edit.fn)
            self->hooks.center_edit.fn(self->hooks.center_edit.ctx, cx, cy);
        return;
    }
    if (ev->kind == UiWindowKind_Edit) {
        int cx = 0, cy = 0, num = 0;
        const bool inside =
            edit_cell_at(&self->edit_view, ev->x, ev->y, &cx, &cy, &num);
        self->state.click_cell_x = cx;
        self->state.click_cell_y = cy;
        self->state.click_cell_num = num;
        if (!inside) return;
        if (self->sim->gBioEditTool == 1) {
            if (self->hooks.inspect_cell.fn)
                self->hooks.inspect_cell.fn(self->hooks.inspect_cell.ctx, cx,
                                            cy, num);
        } else if (self->hooks.apply_tool.fn) {
            self->hooks.apply_tool.fn(self->hooks.apply_tool.ctx,
                                      self->sim->gBioEditTool, cx, cy, num);
        }
    }
}

static void input_emit_event(GameInputHandler *self, UiObject *obj, int x,
                             int y, int event_word, int vk) {
    UiEvent ev;
    UiEvent_init(&ev);
    ev.kind = obj->kind;
    ev.object_id = obj->id;
    ev.x = x;
    ev.y = y;
    ev.modifier_word = input_current_modifier_word();
    ev.event_word = event_word | (ev.modifier_word & 7);
    ev.vk = vk;
    /* Internal routes first, then the generic _DoEvent hook so
     * unlifted _Proc* handlers still see every event exactly once. */
    input_route_object_event(self, &ev);
    if (self->hooks.ui_event.fn)
        self->hooks.ui_event.fn(self->hooks.ui_event.ctx, &ev);
}

/* Hunt 7: help-mode object activation.  Original _DoEvent
 * 11:0xade8: with help mode (DGROUP 0x1fbe) on, an object event
 * clears the mode and calls WinHelp(HELP_CONTEXT, topic) instead
 * of dispatching to the _Proc* handler.  Topic mapping lifted
 * subset: edit window -> 0x2db, map window -> 0x2dc, otherwise
 * the object id itself (the identity arm at 11:0xaed4 for most
 * ranges; the 0x302..0x430 remap arms are documented unlifted in
 * notes/session17_bughunt7.md).  Returns true when consumed. */
int help_topic_for_object(int kind, int object_id) {
    if (kind == 0) return 0x2db;
    if (kind == 1) return 0x2dc;
    static const int kListed[] = {2, 3, 4, 6, 9, 12, 13, 14, 15,
                                  16, 17, 19, 20, 21, 22, 23, 24,
                                  25, 26, 28, 32, 45, 49};
    bool listed = false;
    for (size_t i = 0; i < sizeof kListed / sizeof kListed[0]; ++i)
        if (kind == kListed[i]) listed = true;
    if (kind == 5) return 0x500;
    if (!listed) return -1;
    switch (object_id) {
        case 0x302: return 0x402;
        case 0x303: return 0x403;
        case 0x325: return 0x404;
        case 0x326: return 0x429;
        default: break;
    }
    if (object_id >= 0x304 && object_id <= 0x308)
        return object_id + 0x106;
    static const int kIdentity[][2] = {
        {0x327, 0x327}, {0x32b, 0x336}, {0x402, 0x404},
        {0x40a, 0x40e}, {0x415, 0x41a}, {0x429, 0x42a},
        {0x42e, 0x430}, {0x602, 0x609}, {0x60f, 0x60f},
        {0xc02, 0xc04}, {0xc06, 0xc0b}, {0xe01, 0xe02},
        {0xe07, 0xe07}, {0xe09, 0xe09}, {0xe13, 0xe27},
        {0xe29, 0xe30}, {0xe3d, 0xe47}, {0xe49, 0xe49},
        {0xe59, 0xe5a}, {0xe65, 0xe7c}, {0xf09, 0xf0a},
        {0xf29, 0xf31},
    };
    for (size_t i = 0; i < sizeof kIdentity / sizeof kIdentity[0];
         ++i)
        if (object_id >= kIdentity[i][0] &&
            object_id <= kIdentity[i][1])
            return object_id;
    return kind << 8;
}
static bool input_help_activate(GameInputHandler *self,
                                const UiObject *obj) {
    if (!shim_help_mode()) return false;
    shim_set_help_mode(false);
    const int topic = help_topic_for_object((int)obj->kind, obj->id);
    if (topic >= 0 && self->hooks.help_topic.fn)
        self->hooks.help_topic.fn(self->hooks.help_topic.ctx, topic);
    return true;
}

static Win16_Long input_on_mouse_move(GameInputHandler *self,
                                const Win16InputAction *a) {
    /* Win16_MAINWNDPROC WM_MOUSEMOVE: prox highlight; selection cleared
     * unless the left button is held. */
    int cx = a->x, cy = a->y;
    UiObject *obj = input_find_object_preferred(self, &cx, &cy);
    self->state.prox_object =
        (obj && (obj->flags24 & kObjProx)) ? obj->id : 0;
    if (!(a->mk_flags & kMkLButton)) {
        for (size_t i = 0; i < self->objects.size; ++i) {
            if (self->objects.data[i].id != self->state.held_object)
                self->objects.data[i].selected = false;
        }
    }
    return 0;
}

static Win16_Long input_on_mouse_button(GameInputHandler *self, const Win16Msg *msg,
                                  const Win16InputAction *a) {
    /* Win16_MAINWNDPROC: WM_RBUTTONDOWN toggles help mode and is NOT
     * forwarded to _DoMouse; WM_RBUTTONUP is. */
    if (msg->message == kWmRButtonDown) {
        shim_set_help_mode(!shim_help_mode());
        return 0;
    }
    int cx = a->x, cy = a->y;
    UiObject *obj = input_find_object_preferred(self, &cx, &cy);
    if (!obj) {
        /* Release outside any object still clears a held object
         * (hunt 4: selection stuck on drag-off release). */
        if ((msg->message == kWmLButtonUp ||
             msg->message == kWmRButtonUp) &&
            self->state.held_object != 0) {
            for (size_t i = 0; i < self->objects.size; ++i)
                if (self->objects.data[i].id ==
                    self->state.held_object)
                    self->objects.data[i].selected = false;
            self->state.held_object = 0;
        }
        return 0;
    }
    if (msg->message == kWmLButtonDown &&
        input_help_activate(self, obj))
        return 0; /* help click: no selection, no _Proc* event */
    if (UiObject_is_gauge(obj) && a->down && a->button == 1 &&
        self->hooks.gauge_event.fn) {
        self->hooks.gauge_event.fn(self->hooks.gauge_event.ctx, obj->id,
                                   cx, cy);
        return 0;
    }
    /* No gauge hook installed: fall through and emit the event
     * so panel gauge handling (SpeciesLab 0xd35..0xd37) sees
     * the click (hunt 4: gauge clicks were swallowed). */
    int event_word = 0;
    switch (msg->message) {
        case kWmLButtonDown: event_word = kEventLeftDown; break;
        case kWmLButtonUp: event_word = kEventLeftUp; break;
        case kWmLButtonDblClk: event_word = kEventLeftDblClk; break;
        case kWmRButtonUp: event_word = kEventRightUp; break;
        case kWmRButtonDblClk: event_word = kEventRightDblClk; break;
        default: return 0; /* middle button: no _DoMouse route */
    }
    /* Selection behaviour on left-down (_DoMouse): auto-toggle
     * objects toggle, except radio objects select within their
     * +0x20 group (re-clicking a selected radio object toggles it
     * off unless the +0x25 bit2 guard is set); flash objects pulse;
     * hold objects stay selected until button-up. */
    self->press_was_selected = obj->selected;
    if (msg->message == kWmLButtonDown && (obj->flags24 & kObjSelectable)) {
        if (obj->flags24 & kObjAutoToggle) {
            if ((obj->flags24 & kObjRadio) &&
                !(!(obj->flags25 & kObjToggle) && obj->selected)) {
                for (size_t i = 0; i < self->objects.size; ++i) {
                    UiObject *o = &self->objects.data[i];
                    if (o->group == obj->group && o->kind == obj->kind)
                        o->selected = (o == obj);
                }
            } else {
                obj->selected = !obj->selected;
            }
        } else if (obj->flags25 & kObjFlash) {
            if (obj->flags25 & kObjHold) {
                obj->selected = true;
                self->state.held_object = obj->id;
            } else {
                obj->selected = false;
            }
        } else {
            obj->selected = true;
            if (obj->flags25 & kObjHold) self->state.held_object = obj->id;
        }
    }
    input_emit_event(self, obj, cx, cy, event_word, 0);
    if ((msg->message == kWmLButtonUp || msg->message == kWmRButtonUp) &&
        self->state.held_object != 0) {
        for (size_t i = 0; i < self->objects.size; ++i)
            if (self->objects.data[i].id == self->state.held_object)
                self->objects.data[i].selected = false;
        self->state.held_object = 0;
    }
    return 0;
}

static void input_cheat_letter(GameInputHandler *self, int vk) {
    /* Case handling (session 60, _DoKeyDown 11:0xb7be):
     * uppercase iff Shift is down; CapsLock is ignored. */
    const Win16ModifierKeys mods = shim_modifier_keys();
    char c = (char)vk;
    if (!mods.shift) c = (char)(vk + 32);
    self->state.cheat_ring[self->state.cheat_write] = c;
    self->state.cheat_write = (self->state.cheat_write + 1) & 3;
    if (self->state.cheat_count < 4) ++self->state.cheat_count;
    if (self->state.cheat_count != 4) return;
    char code[5];
    for (int i = 0; i < 4; ++i)
        code[i] = self->state.cheat_ring[(self->state.cheat_write + i) & 3];
    code[4] = '\0';
    for (size_t i = 0; i < self->cheat_codes.size; ++i) {
        if (sl_string_eq(&self->cheat_codes.data[i], code) &&
            self->hooks.cheat.fn)
            self->hooks.cheat.fn(self->hooks.cheat.ctx, code);
    }
}

static Win16_Long input_on_key_down(GameInputHandler *self, const Win16Msg *msg,
                              const Win16InputAction *a) {
    const int vk = a->vk;
    /* Previous-state bit is bit 30 (producers set 1<<30;
     * 0x4000 is inside the repeat-count word, hunt 4). */
    const bool repeat = (msg->l_param & (1 << 30)) != 0;
    const bool object_path =
        !repeat && (vk == kVkInsert ||
                    (vk == kVkSpace && !self->space_is_cheat_path));
    if (!object_path) {
        /* _DoKeyDown first branch (11:0xb3ae): _HelpKeyDown
         * 11:0xb22a runs first and only F1/Shift+F1/Escape/
         * Delete are help keys; arrows, Return and cheat
         * letters still work with help mode on (hunt 7: the
         * port previously swallowed every key into the unset
         * help_topic hook, a keyboard trap with no exit).
         * F1 reports topic -1 = WinHelp HELP_CONTENTS. */
        {
            const TutorHelpKeyResult hk = tutor_help_key_down(
                shim_help_mode() ? 1 : 0, vk,
                shim_modifier_keys().shift);
            if (hk.action == TutorHelpKey_WinHelpContents) {
                if (self->hooks.help_topic.fn)
                    self->hooks.help_topic.fn(
                        self->hooks.help_topic.ctx, -1);
                return 0;
            }
            if (hk.action == TutorHelpKey_SetHelpCursor ||
                hk.action == TutorHelpKey_SetClassCursor)
                shim_set_help_mode(hk.mode != 0);
            if (hk.handled) return 0;
            /* Delete toggles but returns not-handled in the
             * original, then falls into the <0x41 return. */
            if (vk == kVkDelete) return 0;
        }
        Win16Point pos;
        pos.x = 0;
        pos.y = 0;
        Win16_GetCursorPos(&pos);
        /* int domain: pos is int16, += 8 at 32760 would wrap
         * negative before the clamp below could see it. */
        int px = pos.x, py = pos.y;
        switch (vk) {
            case kVkLeft: px -= 8; break;
            case kVkRight: px += 8; break;
            case kVkUp: py -= 8; break;
            case kVkDown: py += 8; break;
            case kVkReturn:
                self->state.cheat_write = 0;
                self->state.cheat_count = 0;
                return 0;
            default:
                if (vk >= 'A' && vk <= 'Z') input_cheat_letter(self, vk);
                return 0;
        }
        /* SetCursorPos clamps to the screen in the original;
         * keep the shim cursor on-surface so arrow traversal
         * cannot walk it off and lose it (hunt 7 low edge;
         * sweep 3 upper edge via the surface size main sets,
         * int16 range when unset -- no wrap teleport). */
        {
            /* pos is int16: clamp the bound itself too, or a
             * surface wider than 32768 would wrap on assignment
             * (MSVC C4244 / gcc -Wconversion, sweep 6). */
            const int max_x = self->cursor_surface_w > 0 &&
                                      self->cursor_surface_w - 1 < 32767
                                  ? self->cursor_surface_w - 1
                                  : 32767;
            const int max_y = self->cursor_surface_h > 0 &&
                                      self->cursor_surface_h - 1 < 32767
                                  ? self->cursor_surface_h - 1
                                  : 32767;
            if (px < 0) px = 0;
            if (py < 0) py = 0;
            if (px > max_x) px = max_x;
            if (py > max_y) py = max_y;
        }
        Win16_SetCursorPos((int16_t)px, (int16_t)py);
        return 0;
    }
    /* Insert/Space act on the object under the cursor. */
    Win16Point pos;
    pos.x = 0;
    pos.y = 0;
    Win16_GetCursorPos(&pos);
    int cx = pos.x, cy = pos.y;
    UiObject *obj = input_find_object_preferred(self, &cx, &cy);
    if (!obj) return 0;
    if (input_help_activate(self, obj)) return 0;
    if (UiObject_is_gauge(obj) && self->hooks.gauge_event.fn) {
        self->hooks.gauge_event.fn(self->hooks.gauge_event.ctx, obj->id,
                                   cx, cy);
        return 0;
    }
    self->press_was_selected = obj->selected;
    if (obj->flags24 & kObjSelectable) obj->selected = true;
    input_emit_event(self, obj, cx, cy, kEventLeftDown, vk);
    return 0;
}

static Win16_Long input_on_menu_command(GameInputHandler *self, int command) {
    int menu_word = command;
    if ((command & 0xff00) == 0xf800) {
        self->state.submenu = command & 0xf; /* _ms_SetSubMenuResult */
        menu_word = self->hooks.submenu_word.fn
                        ? self->hooks.submenu_word.fn(
                              self->hooks.submenu_word.ctx, command)
                        : 0;
        if (menu_word == 0) {
            /* Table not lifted: report raw, do not guess. */
            MenuEvent ev;
            MenuEvent_init(&ev);
            ev.action = MenuAction_SubmenuCommand;
            ev.command = command;
            ev.submenu = self->state.submenu;
            ev.do_command_id = -1;
            ++self->state.menu_events;
            if (self->hooks.menu_action.fn)
                self->hooks.menu_action.fn(self->hooks.menu_action.ctx, &ev);
            return 1;
        }
    } else {
        self->state.submenu = 0;
    }
    MenuEvent ev;
    MenuEvent_init(&ev);
    ev.command = command;
    ev.menu_byte = menu_word & 0xff;
    ev.submenu = self->state.submenu;
    switch (ev.menu_byte) {
        case 0x01: ev.action = MenuAction_About; break;
        case 0x03: ev.action = MenuAction_NewScenario; break;
        case 0x04: ev.action = MenuAction_OpenGame; break;
        case 0x05: ev.action = MenuAction_SaveGame; break;
        case 0x06:
            ev.action = MenuAction_SaveGame;
            ev.save_as = true;
            break;
        case 0x08: ev.action = MenuAction_Cleanup; break;
        case 0x11: ev.action = MenuAction_SpeciesLabUndo; break;
        case 0x13: ev.action = MenuAction_SpeciesLabCut; break;
        case 0x14: ev.action = MenuAction_SpeciesLabCopy; break;
        case 0x15: ev.action = MenuAction_SpeciesLabPaste; break;
        case 0x16: ev.action = MenuAction_SpeciesLabClear; break;
        case 0x17: ev.action = MenuAction_ClipboardWindow; break;
        case 0x31:
            ev.action = MenuAction_PauseToggle;
            GameInputHandler_toggle_pause(self);
            break;
        case 0x33: case 0x34: case 0x35: case 0x36: {
            const int speed = ev.menu_byte - 0x32;
            ev.action = speed == 1   ? MenuAction_Speed1
                        : speed == 2 ? MenuAction_Speed2
                        : speed == 3 ? MenuAction_Speed3
                                     : MenuAction_Speed4;
            GameInputHandler_set_speed(self, speed);
            break;
        }
        case 0x41: ev.action = MenuAction_ShowVariables; break;
        case 0x42: ev.action = MenuAction_ShowPhenotype; break;
        case 0x43: ev.action = MenuAction_Evaluation; break;
        case 0x45: ev.action = MenuAction_EditWindow; break;
        case 0x46: ev.action = MenuAction_MapWindow; break;
        case 0x47: ev.action = MenuAction_ClimateLab; break;
        case 0x48: ev.action = MenuAction_BiologyLab; break;
        case 0x49: ev.action = MenuAction_CensusWindow; break;
        case 0x61: case 0x62: case 0x63: case 0x65:
            /* 'a'/'b'/'c'/'e': _TutorMenu entries (tutorial
             * menu bar 1).  _ProcMenu calls _TutorMenu before
             * its switch; the handler gates on menu_installed,
             * so these are inert on the normal menu bar. */
            ev.action = MenuAction_TutorMenu;
            break;
        default: {
            int id = menu_do_command_id(ev.menu_byte, ev.submenu);
            /* Session 30 item 1: World Building Options menu
             * item routes to _DoCommand 0x8ab
             * (_DoWorldBuildingOptionDLOG), not the old -2
             * unrouted marker. */
            if (ev.menu_byte == 0x24 && ev.submenu == 4) id = 0x8ab;
            if (id == -1) return 1; /* flush-events only */
            ev.action = MenuAction_DoCommand;
            ev.do_command_id = id;
            break;
        }
    }
    ++self->state.menu_events;
    if (self->hooks.menu_action.fn)
        self->hooks.menu_action.fn(self->hooks.menu_action.ctx, &ev);
    return 1;
}

static Win16_Long input_on_help_command(GameInputHandler *self, int command) {
    /* _ProcMenuHelp 11:0xbf90 (session 18): word_440c is the
     * submenu index (_ms_SetSubMenuResult param&0xf).  With a
     * submenu, topic = ((cmd&0xf)<<4 | (cmd&0xf0)) | index |
     * 0xf800 (disc-verified: census submenu 0xf841 -> 0xf851
     * in |CTXOMAP); without, topic is the command itself
     * (tutor-menu +0x10 arm needs the tutor flag, not modelled
     * in the input handler -- documented). */
    int topic = command;
    if ((command & 0xff00) == 0xf800) {
        self->state.submenu = command & 0xf;
        if (self->state.submenu != 0)
            topic = ((command & 0xf) << 4 | (command & 0xf0)) |
                    self->state.submenu | 0xf800;
    }
    shim_set_help_mode(false);
    if (self->hooks.help_topic.fn)
        self->hooks.help_topic.fn(self->hooks.help_topic.ctx, topic);
    return 1;
}

static void input_scroll_edit(GameInputHandler *self, int dx, int dy) {
    self->state.edit_scroll_x += dx;
    self->state.edit_scroll_y += dy;
    if (self->hooks.edit_scroll.fn)
        self->hooks.edit_scroll.fn(self->hooks.edit_scroll.ctx, dx, dy);
}

static Win16_Long input_on_window_command(GameInputHandler *self, int command) {
    /* 0xfda0..0xfdae (see header notes in the C++ original). */
    switch (command & 0xff) {
        case 0xa5: self->state.zoomed = !self->state.zoomed; break;
        case 0xa6: input_scroll_edit(self, 0, -1); break;
        case 0xa7: input_scroll_edit(self, 0, 1); break;
        case 0xa8: input_scroll_edit(self, -1, 0); break;
        case 0xa9: input_scroll_edit(self, 1, 0); break;
        case 0xab:
            if (self->hooks.show_version.fn)
                self->hooks.show_version.fn(self->hooks.show_version.ctx);
            break;
        case 0xac: { /* 0xfdac next song, MAINWNDPROC 11:0xdb1e */
            /* Exact cycle: play current raw code, increment, skip
             * 0x2afe (index 5, no WINGALF type-20 record), wrap
             * past 0x2b01 (index 8) to 0x2af9 (index 0).  Volume
             * 126 is the receiver's (SoundMain_cycle_next_song). */
            const int song = self->state.song_index;
            self->state.song_index += 1;
            if (self->state.song_index == 0x2afe)
                self->state.song_index += 1;
            if (self->state.song_index > 0x2b01)
                self->state.song_index = 0x2af9;
            if (self->hooks.begin_song.fn)
                self->hooks.begin_song.fn(self->hooks.begin_song.ctx, song);
            break;
        }
        case 0xae:
            if (self->hooks.free_hilite.fn)
                self->hooks.free_hilite.fn(self->hooks.free_hilite.ctx);
            break;
        default: break; /* a0-a4, ad: backend/top-window owned */
    }
    return 1;
}

static Win16_Long input_on_sys_command(GameInputHandler *self, int command) {
    const int sc = command & 0xfff0;
    if (sc == 0xf060) { /* SC_CLOSE: quit path */
        if (self->hooks.quit.fn) self->hooks.quit.fn(self->hooks.quit.ctx);
        return 1;
    }
    if (sc == 0xf020) Win16_ReleaseCapture(); /* SC_MINIMIZE */
    return 0; /* SC_NEXTWINDOW etc.: backend window cycling */
}

static Win16_Long input_on_scroll(GameInputHandler *self, const Win16Msg *msg,
                            const Win16InputAction *a) {
    /* _DoEditScroll line codes 0/1; page/thumb codes backend-owned.
     * Repeat-while-button-held is not looped headless. */
    const int step = a->command == 0 ? -1 : a->command == 1 ? 1 : 0;
    if (step == 0) return 0;
    if (msg->message == kWmVScroll)
        input_scroll_edit(self, 0, step);
    else
        input_scroll_edit(self, step, 0);
    return 0;
}

Win16_Long GameInputHandler_handle(GameInputHandler *self, const Win16Msg *msg,
                             const Win16InputAction *action) {
    ++self->state.events_handled;
    if (self->sim)
        self->sim->gOptionKey =
            shim_modifier_keys().option_key ? 1 : 0;
    switch (action->kind) {
        case Win16InputActionKind_MouseProx:
            return input_on_mouse_move(self, action);
        case Win16InputActionKind_MouseButton:
            return input_on_mouse_button(self, msg, action);
        case Win16InputActionKind_KeyDown:
            return input_on_key_down(self, msg, action);
        case Win16InputActionKind_CommandMenu:
            return input_on_menu_command(self, action->command);
        case Win16InputActionKind_CommandHelp:
            return input_on_help_command(self, action->command);
        case Win16InputActionKind_CommandWindow:
            return input_on_window_command(self, action->command);
        case Win16InputActionKind_CommandOther:
            if ((action->command & 0xff00) == 0xf900) {
                self->state.stored_f9 = action->command & 0xff;
                return 1;
            }
            return 0;
        case Win16InputActionKind_SysCommand:
            return input_on_sys_command(self, action->command);
        case Win16InputActionKind_Scroll:
            return input_on_scroll(self, msg, action);
        case Win16InputActionKind_Close:
            if (self->hooks.quit.fn)
                self->hooks.quit.fn(self->hooks.quit.ctx);
            return 1;
        default:
            return 0;
    }
}
