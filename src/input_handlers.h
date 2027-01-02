/* WINMAIN input handlers (session 6 slice C): the game-action layer
 * behind the session-5 Win16_MAINWNDPROC classification/dispatch in the
 * Win16 shim.  Register GameInputHandler_handle through
 * shim_set_game_input_handler; synthetic or backend messages then
 * perform real state changes (pause/speed, edit-tool selection, cell
 * inspection, cursor movement, cheat ring, help mode, edit scroll
 * offsets, menu/window-command routing).
 *
 * Evidence: decompiled Win16_MAINWNDPROC / _DoMouse / _DoKeyDown /
 * _DoEvent / _ProcMenu / _TogglePause / _ProcRibbonEvent /
 * _ProcEditEvent / _ProcMapEvent.  Full inventory in
 * notes/input_handlers.md.  Nothing here is oracle-verified.
 *
 * World/engine are deliberately not depended on: cell/tool/menu
 * effects that need the world go through InputHooks, which main.cpp
 * wires to World.  SimState fields that exist (gBioEditTool, edit-on
 * bools, gSingleStep, gLastDawdleTime) are written directly;
 * globals SimState does not model yet (gSimSpeed 14:0xbaae,
 * _gSavedSimSpeed 14:0xd7f0, _editToolStrIndex 14:0xb96e,
 * _gEditClickCellNum 14:0xb474, _gEditClickOrgotX/Y) live in
 * GameInputState.
 *
 * C17 conversion: was header-only; implementation moved to
 * input_handlers.c (report for CMake).  Hooks are {fn, ctx} pairs,
 * NULL fn = unset.  Assumes the shim conversion keeps Win16Rect,
 * Win16ModifierKeys, Win16Msg, Win16InputAction, Win16InputActionKind_* and Win16_Long with
 * their field names. */
#ifndef SIMLIFE_INPUT_HANDLERS_H
#define SIMLIFE_INPUT_HANDLERS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "c_util.h"
#include "shim/win16_shim.h"
#include "sim_state.h"

/* _DoEvent dispatch byte == win_ window id >> 8 (edit window 0,
 * map 0x100, map ribbon 0x300, edit ribbon 0x400, biology lab
 * 0xc00, species lab 0xd00, ...). */
typedef enum {
    UiWindowKind_Edit = 0,
    UiWindowKind_Map = 1,
    UiWindowKind_WorldDesign = 2, /* _ShowWorldDesignDLOG 0x200 */
    UiWindowKind_Populate = 6,    /* _DoPopulateDialog 0x600 */
    UiWindowKind_MapRibbon = 3,
    UiWindowKind_EditRibbon = 4,
    UiWindowKind_PhenotypeAnimal = 7,
    UiWindowKind_PhenotypePlant = 8,
    UiWindowKind_Speciate = 9, /* _ShowSpeciateDLOG 0x900 */
    UiWindowKind_Fund = 38,    /* _ShowFundDialog 0x2600 */
    UiWindowKind_Rodney = 53,  /* _ShowAboutRodDLOG 0x3500 */
    UiWindowKind_BiologyLab = 12,
    UiWindowKind_SpeciesLab = 13,
    UiWindowKind_AnimalGenome = 14,
    UiWindowKind_PlantGenome = 15,
    UiWindowKind_Physics = 16,
    UiWindowKind_CensusDiversity = 17,
    UiWindowKind_ClimateLab = 19,
    UiWindowKind_CensusGraph = 20,
    UiWindowKind_Evaluation = 21,
    UiWindowKind_CensusGenePool = 22,
    UiWindowKind_CensusAttractor = 23,
    UiWindowKind_CensusMortality = 24,
    UiWindowKind_CensusPopulation = 25,
    UiWindowKind_CensusFoodWeb = 26,
    UiWindowKind_CensusHistory = 28,
    UiWindowKind_ShowVariables = 30,
    /* Session 58: plant Orgot Variables window 0x2700
     * (_ShowOrgotVariablesDLOG plant arm; _DoEvent kind 39
     * has no _Proc* in the original, gauge editing goes
     * through the global gauge hook). */
    UiWindowKind_ShowPVariables = 39,
    UiWindowKind_Rename = 41,
    UiWindowKind_GeneOrder = 43,
    UiWindowKind_WorldBuildingOptions = 32 /* _DoWorldBuildingOptionDLOG 0x2000 */
} UiWindowKind;
static inline int window_id(UiWindowKind kind) {
    return (int)kind << 8;
}
/* Session 18: _DoEvent 11:0xade8 help-mode topic remap,
 * recovered in full from the decompiled switch.  Returns the
 * WinHelp HELP_CONTEXT id, or -1 when the original returns
 * without calling WinHelp (unlisted window kinds).  Edit
 * window -> 0x2db, map -> 0x2dc; listed kinds default to
 * kind<<8; enumerated object ranges are identity; ribbon
 * specials 0x302->0x402, 0x303->0x403, 0x304..0x308->+0x106,
 * 0x325->0x404, 0x326->0x429. */
int help_topic_for_object(int kind, int object_id);
static inline const char *window_kind_name(UiWindowKind kind) {
    switch (kind) {
        case UiWindowKind_Edit: return "_ProcEditEvent";
        case UiWindowKind_Map: return "_ProcMapEvent";
        case UiWindowKind_MapRibbon: return "_ProcMapLongRibbonEvent";
        case UiWindowKind_EditRibbon: return "_ProcEditLongRibbonEvent";
        case UiWindowKind_BiologyLab: return "_ProcBiologyLab";
        case UiWindowKind_SpeciesLab: return "_ProcSpeciesLab";
        case UiWindowKind_AnimalGenome: return "_ProcAnimalGenome";
        case UiWindowKind_PlantGenome: return "_ProcPlantGenome";
        case UiWindowKind_Physics: return "_ProcPhysicsDlg";
        case UiWindowKind_CensusDiversity: return "_ProcCensusDiversity";
        case UiWindowKind_ClimateLab: return "_ProcClimateLab";
        case UiWindowKind_CensusGraph: return "_ProcCensusGraph";
        case UiWindowKind_Evaluation: return "_ProcEvaluation";
        case UiWindowKind_CensusGenePool: return "_ProcCensusGenePool";
        case UiWindowKind_CensusAttractor: return "_ProcCensusAttractor";
        case UiWindowKind_CensusMortality: return "_ProcCensusMortality";
        case UiWindowKind_CensusPopulation: return "_ProcCensusPopulation";
        case UiWindowKind_CensusFoodWeb: return "_ProcCensusFoodWeb";
        case UiWindowKind_CensusHistory: return "_ProcCensusHistory";
        case UiWindowKind_ShowVariables: return "_ProcShowVariables";
        case UiWindowKind_GeneOrder: return "_ProcGeneOrder";
        default: return "(no _DoEvent route)";
    }
}
/* Session 10: window kinds whose drawing composites live in
 * ui_panels (BioLab/SpeciesLab/ClimateLab/census graph +
 * diversity).  MainLoop routes menu opens and _DoEvent clicks for
 * exactly these kinds to the panel layer; every other kind keeps
 * its existing route. */
static inline bool ui_window_kind_is_panel(UiWindowKind kind) {
    switch (kind) {
        case UiWindowKind_BiologyLab:
        case UiWindowKind_SpeciesLab:
        case UiWindowKind_CensusDiversity:
        case UiWindowKind_ClimateLab:
        case UiWindowKind_CensusGraph:
            return true;
        default:
            return false;
    }
}

/* One win_ object as _win_FindObject would return it.  Flag bits
 * mirror the object-record bytes _DoMouse tests (+0x24 / +0x25);
 * names are behavioural, layout is provisional.  Flag semantics
 * corrected session 7: +0x24 bit3 is auto-toggle, not group;
 * grouping is the +0x20 byte + radio bit. */
static const uint8_t kObjVisible = 0x01;    /* +0x24 & 1 */
static const uint8_t kObjSelectable = 0x02; /* +0x24 & 2 */
static const uint8_t kObjSelected = 0x04;   /* +0x24 & 4 */
static const uint8_t kObjAutoToggle = 0x08; /* +0x24 & 8 */
static const uint8_t kObjGroup = 0x08;      /* legacy alias */
static const uint8_t kObjProx = 0x10;       /* +0x24 & 0x10 */
static const uint8_t kObjRadio = 0x20;      /* +0x24 & 0x20 */
static const uint8_t kObjAutoSize = 0x40;   /* +0x24 & 0x40 */
static const uint8_t kObjFlash = 0x08;      /* +0x25 & 8 */
static const uint8_t kObjHold = 0x10;       /* +0x25 & 0x10 */
static const uint8_t kObjToggle = 0x04;     /* +0x25 & 4 (radio guard) */

typedef struct {
    int id;             /* e.g. 0x404 pause, 0x102 map */
    UiWindowKind kind;
    Win16Rect rect;          /* client pixels, right/bottom excl. */
    int type;           /* record +0x21 (0x17/0x18 = gauge) */
    uint8_t flags24;
    uint8_t flags25;
    int group;          /* record +0x20 (radio group) */
    bool selected;
    bool visible;
} UiObject;
static inline void UiObject_init(UiObject *self) {
    self->id = 0;
    self->kind = UiWindowKind_Edit;
    self->rect.left = self->rect.top = 0;
    self->rect.right = self->rect.bottom = 0;
    self->type = 0;
    self->flags24 = 0;
    self->flags25 = 0;
    self->group = 0;
    self->selected = false;
    self->visible = true;
}
static inline bool UiObject_is_gauge(const UiObject *self) {
    return self->type == 0x17 || self->type == 0x18;
}
static inline bool UiObject_contains(const UiObject *self, int x, int y) {
    return self->visible && x >= self->rect.left && x < self->rect.right &&
           y >= self->rect.top && y < self->rect.bottom;
}

/* Event word bits built by _DoMouse/_DoKeyDown before _DoEvent. */
static const int kEventLeftDown = 0x0200;
static const int kEventLeftUp = 0x0400;
static const int kEventRightDown = 0x0800;
static const int kEventRightUp = 0x1000;
static const int kEventLeftDblClk = 0x2000;
static const int kEventRightDblClk = 0x4000;

typedef struct {
    UiWindowKind kind;
    int object_id;
    int x, y;          /* client pixels */
    int event_word;    /* kEvent* | modifier low bits */
    int modifier_word; /* toggles/shift/ctrl (see below) */
    int vk;            /* keyboard-originated events */
} UiEvent;
static inline void UiEvent_init(UiEvent *self) {
    self->kind = UiWindowKind_Edit;
    self->object_id = 0;
    self->x = self->y = 0;
    self->event_word = 0;
    self->modifier_word = 0;
    self->vk = 0;
}

/* Modifier word (event-struct field built from Win16_GetKeyState polls).
 * Shift contributes bits 0-1 (value 3), Ctrl bit 2 (value 4).  The
 * toggle-bit assignment (caps 0x80, scroll 0x40, num 0x10, insert
 * 0x20) follows poll order and is provisional. */
static inline int modifier_word(const Win16ModifierKeys *m, bool insert_down) {
    int w = 0;
    if (m->caps_lock) w |= 0x80;
    if (m->scroll_lock) w |= 0x40;
    if (m->num_lock) w |= 0x10;
    if (insert_down) w |= 0x20;
    if (m->shift) w |= 3;
    if (m->control) w |= 4;
    return w;
}

/* Menu actions decoded from _ProcMenu's low-byte switch.  Speed and
 * pause are performed internally; everything else is reported to
 * InputHooks.menu_action. */
typedef enum {
    MenuAction_None,
    MenuAction_About,
    MenuAction_NewScenario,
    MenuAction_OpenGame,
    MenuAction_SaveGame,
    MenuAction_SaveAs,
    MenuAction_Cleanup,
    MenuAction_SpeciesLabUndo,
    MenuAction_SpeciesLabCut,
    MenuAction_SpeciesLabCopy,
    MenuAction_SpeciesLabPaste,
    MenuAction_SpeciesLabClear,
    MenuAction_ClipboardWindow,
    MenuAction_SubmenuCommand,
    MenuAction_PauseToggle,
    MenuAction_Speed1,
    MenuAction_Speed2,
    MenuAction_Speed3,
    MenuAction_Speed4,
    MenuAction_ShowVariables,
    MenuAction_ShowPhenotype,
    MenuAction_Evaluation,
    MenuAction_EditWindow,
    MenuAction_MapWindow,
    MenuAction_ClimateLab,
    MenuAction_BiologyLab,
    MenuAction_CensusWindow,
    MenuAction_TutorMenu, /* menu bytes 'a'/'b'/'c'/'e': _TutorMenu
                             11:0x0bb8, called first by _ProcMenu
                             6:0x400c (hunt 7) */
    MenuAction_DoCommand
} MenuAction;
typedef struct {
    MenuAction action;
    int menu_byte;     /* _ProcMenu switch value (command & 0xff) */
    int command;       /* raw WM_COMMAND wParam */
    int submenu;       /* DAT_1070_440c (0xf8xx low nibble) */
    int do_command_id; /* _DoCommand argument when applicable */
    bool save_as;      /* SaveGame(1) vs SaveGame(0) */
} MenuEvent;
static inline void MenuEvent_init(MenuEvent *self) {
    self->action = MenuAction_None;
    self->menu_byte = 0;
    self->command = 0;
    self->submenu = 0;
    self->do_command_id = 0;
    self->save_as = false;
}

/* _ProcMenu cases 0x51..0x5c and the submenu-dependent 0x21..0x24
 * tables.  Returns -1 when the (case, submenu) pair has no
 * _DoCommand route; 0x24/submenu 4 is the world-building dialog,
 * reported as MenuAction_SubmenuCommand with do_command_id == -2
 * by the caller. */
static inline int menu_do_command_id(int menu_byte, int submenu) {
    switch (menu_byte) {
        case 0x21:
            switch (submenu) {
                case 1: return 0x7d8; case 2: return 0x7d7;
                case 3: return 0x801; case 5: return 0x7d9;
                case 6: return 0x7ef; case 7: return 0x7da;
                case 8: return 0x871; default: return -1;
            }
        case 0x22:
            switch (submenu) {
                case 1: return 0x88b; case 2: return 0x88a;
                case 4: return 0x88d; case 5: return 0x88e;
                case 6: return 0x88f; case 7: return 0x890;
                case 9: return 0x8a9; default: return -1;
            }
        case 0x23:
            switch (submenu) {
                case 1: return 0x842; case 2: return 0x7fc;
                case 3: return 0x7fd; case 4: return 0x7fe;
                case 5: return 0x7ff; default: return -1;
            }
        case 0x24:
            switch (submenu) {
                case 1: return 0x898; case 2: return 0x8a8;
                case 3: return 0x899; case 5: return 0x86d;
                case 7: return 0x7f8; case 8: return 0x3ea;
                case 9: return 0x870; case 0xb: return 0x7d2;
                case 0xc: return 0x7fa; default: return -1;
            }
        case 0x51: return 0x888; case 0x52: return 0x7f4;
        case 0x53: return 0x884; case 0x54: return 0x88c;
        case 0x55: return 0x885; case 0x56: return 0x886;
        case 0x57: return 0x882; case 0x58: return 0x841;
        case 0x59: return 0x843; case 0x5a: return 0x866;
        case 0x5c: return 0x86e;
        default: return -1;
    }
}

/* Edit-ribbon tool selection (_ProcRibbonEvent, objects
 * 0x408..0x41a).  tool/str_index/cursor are the exact constants
 * written; select_obj is the ribbon object made selected (0 = none).
 * Toggle objects flip an edit-on bool instead. */
typedef struct {
    bool handled;
    bool is_toggle;
    int tool;       /* gBioEditTool value */
    int str_index;  /* _editToolStrIndex */
    int cursor_num; /* _QSetCursorNum argument (0 = unchanged) */
    int select_obj;
} ToolSelection;
static inline ToolSelection edit_ribbon_tool(int object_id) {
    ToolSelection t;
    t.handled = false; t.is_toggle = false; t.tool = 0;
    t.str_index = -1; t.cursor_num = 0; t.select_obj = 0;
    switch (object_id) {
        case 0x408: case 0x409: /* BioSelect / Water toggles */
            t.handled = true; t.is_toggle = true; return t;
        case 0x40f: t.handled = true; t.tool = 0x7d7; t.str_index = 1;
            t.cursor_num = 0x3e9; t.select_obj = 0x405; return t;
        case 0x410: t.handled = true; t.tool = 0x7d5; t.str_index = 2;
            t.cursor_num = 0x3e9; t.select_obj = 0x405; return t;
        case 0x411: t.handled = true; t.tool = 0x7d3; t.str_index = 3;
            t.cursor_num = 0x3f1; t.select_obj = 0x406; return t;
        case 0x412: t.handled = true; t.tool = 0x7d1; t.str_index = 4;
            t.cursor_num = 0x3f1; t.select_obj = 0x406; return t;
        case 0x413: t.handled = true; t.tool = 0x7db; t.str_index = 5;
            t.cursor_num = 0x3ea; t.select_obj = 0x407; return t;
        case 0x414: t.handled = true; t.tool = 0x7d9; t.str_index = 6;
            t.cursor_num = 0x3ea; t.select_obj = 0x407; return t;
        case 0x415: t.handled = true; t.tool = 1; t.str_index = -1;
            t.cursor_num = 0; t.select_obj = 0x415; return t;
        case 0x416: t.handled = true; t.tool = 0x16; t.str_index = 0x11;
            t.cursor_num = 0x3eb; return t;
        case 0x417: t.handled = true; t.tool = 0x1b; t.str_index = 0x12;
            t.cursor_num = 0x3ef; return t;
        case 0x418: t.handled = true; t.tool = 0x17; t.str_index = 0x13;
            t.cursor_num = 0x3ec; return t;
        case 0x419: t.handled = true; t.tool = 0x18; t.str_index = 0x14;
            t.cursor_num = 0x3ed; return t;
        case 0x41a: t.handled = true; t.tool = 0x19; t.str_index = 0x15;
            t.cursor_num = 0x3ee; return t;
        default: return t;
    }
}

/* Edit-window cell geometry (_ProcEditEvent head): 16-pixel tiles,
 * cell = ((px - tile_origin) >> 4) + view_cell_origin, and
 * _gEditClickCellNum = cell_x + (cell_y << gColsExp). */
typedef struct {
    int tile_origin_x, tile_origin_y; /* _editTileArea */
    int view_cell_x, view_cell_y;     /* DGROUP edit origin */
    int cols_exp;                     /* gColsExp (512 cols) */
    int map_cell_size_exp;            /* _gMapCellSizeExp */
    int cols, rows;
} EditView;
static inline void EditView_init(EditView *self) {
    self->tile_origin_x = self->tile_origin_y = 0;
    self->view_cell_x = self->view_cell_y = 0;
    self->cols_exp = 9;
    self->map_cell_size_exp = 0;
    self->cols = 512;
    self->rows = 256;
}
static inline bool edit_cell_at(const EditView *v, int px, int py,
                                int *cell_x, int *cell_y, int *cell_num) {
    const int cx = ((px - v->tile_origin_x) >> 4) + v->view_cell_x;
    const int cy = ((py - v->tile_origin_y) >> 4) + v->view_cell_y;
    if (cell_x) *cell_x = cx;
    if (cell_y) *cell_y = cy;
    /* Multiplication, not cy << cols_exp: cy is negative for
     * clicks above the tile origin and left-shifting a negative
     * is UB (session 19 hunt 3, UBSan).  Value-identical. */
    if (cell_num)
        *cell_num = cx + cy * (v->cols_exp >= 0 && v->cols_exp < 31
                                   ? (1 << v->cols_exp)
                                   : 1);
    return cx >= 0 && cy >= 0 && cx < v->cols && cy < v->rows;
}
/* _ProcMapEvent object 0x102: centre the edit view on the map
 * click.  Pure transcription. */
static inline void map_center_target(int click_x, int click_y, int edit_w,
                                     int edit_h, int view_x, int view_y,
                                     int cell_exp, int *cell_x,
                                     int *cell_y) {
    const int off_x = -((edit_w / 2 + (view_x << cell_exp)) - click_x);
    const int off_y = -((edit_h / 2 + (view_y << cell_exp)) - click_y);
    if (cell_x) *cell_x = (click_x - off_x) >> cell_exp;
    if (cell_y) *cell_y = (click_y - off_y) >> cell_exp;
}

typedef struct {
    void (*fn)(void *ctx, const UiEvent *ev);
    void *ctx;
} InputUiEventHook;
typedef struct {
    void (*fn)(void *ctx, const MenuEvent *ev);
    void *ctx;
} InputMenuActionHook;
typedef struct {
    void (*fn)(void *ctx, int cell_x, int cell_y, int cell_num);
    void *ctx;
} InputInspectCellHook;
typedef struct {
    void (*fn)(void *ctx, int tool, int cell_x, int cell_y, int cell_num);
    void *ctx;
} InputApplyToolHook;
typedef struct {
    void (*fn)(void *ctx, int a, int b);
    void *ctx;
} InputPairHook; /* center_edit (cell_x, cell_y), edit_scroll (dx, dy) */
typedef struct {
    void (*fn)(void *ctx, int object_id, int x, int y);
    void *ctx;
} InputGaugeEventHook;
typedef struct {
    void (*fn)(void *ctx, const char *code);
    void *ctx;
} InputCheatHook;
typedef struct {
    void (*fn)(void *ctx, int value);
    void *ctx;
} InputIntHook; /* help_topic, begin_song */
typedef struct { void (*fn)(void *ctx); void *ctx; } InputVoidHook;
typedef struct {
    int (*fn)(void *ctx, int command);
    void *ctx;
} InputSubmenuWordHook;

typedef struct {
    /* _DoEvent route for objects with no internal action. */
    InputUiEventHook ui_event;
    InputMenuActionHook menu_action;
    /* Edit cell click: tool 1 = inspect/select orgot, else apply. */
    InputInspectCellHook inspect_cell;
    InputApplyToolHook apply_tool;
    InputPairHook center_edit;
    InputGaugeEventHook gauge_event;
    InputCheatHook cheat;
    InputIntHook help_topic;
    InputVoidHook quit;         /* _MenuQuit accepted path */
    InputVoidHook show_version; /* 0xfdab */
    /* 0xfdac: argument is the raw _SZ_BeginSong code to play
     * (0x2af9..0x2b01 skipping 0x2afe), already advanced in
     * state.song_index.  MainLoop ignores it and cycles its
     * SoundMain instead (authoritative copy). */
    InputIntHook begin_song;
    InputVoidHook free_hilite;  /* 0xfdae */
    InputVoidHook single_step;  /* ribbon pause + Option key */
    InputPairHook edit_scroll;
    /* 0xf8xx menu-word table: map the raw command to the _ProcMenu
     * word; return 0 to leave unrouted. */
    InputSubmenuWordHook submenu_word;
} InputHooks;
void InputHooks_init(InputHooks *self);

typedef struct {
    int16_t sim_speed;       /* gSimSpeed: 0 pause, 1..4 */
    int16_t saved_sim_speed; /* _gSavedSimSpeed */
    int edit_tool_str_index; /* _editToolStrIndex */
    int cursor_num;          /* last _QSetCursorNum argument */
    int click_cell_num;      /* _gEditClickCellNum */
    int click_cell_x, click_cell_y;
    int prox_object;         /* __win_SetProxItem target */
    int held_object;         /* DAT_1070_21a6 (hold-select) */
    int stored_f9;           /* 0xf9xx stored low byte */
    int submenu;             /* DAT_1070_440c */
    int song_index;          /* DAT_1070_23ac: raw SZ cycle code
                              * 0x2af9..0x2b01, skip 0x2afe; name
                              * kept, value is NOT an index */
    bool zoomed;             /* 0xfda5 toggle state */
    int edit_scroll_x, edit_scroll_y;
    /* Cheat ring (_DoKeyDown): 4 chars, write index + count. */
    char cheat_ring[4];
    int cheat_write, cheat_count;
    uint64_t events_handled;
    uint64_t menu_events;
} GameInputState;
void GameInputState_init(GameInputState *self);

typedef struct {
    SimState *sim; /* not owned */
    InputHooks hooks;
    GameInputState state;
    EditView edit_view;
    struct { UiObject *data; size_t size, cap; } objects;
    struct { SlString *data; size_t size, cap; } cheat_codes;
    bool space_is_cheat_path; /* DAT_1070_1fd8 == 1 case */
    /* Session 10: foreground window kind for hit-testing.  Every
     * WINGALF window's objects are registered at client coords, so
     * frames overlap; without a foreground kind the last-registered
     * window wins every click.  When set, mouse/key hit-tests
     * prefer objects of this kind and fall back to the overall
     * topmost object.  MainLoop sets it for the active panel and
     * for Edit/Map menu opens. */
    UiWindowKind active_kind;
    bool has_active_kind;
    /* Drawn origin of the active panel (surface coords of its
     * client-rect origin).  Mouse events arrive in surface
     * coords; objects are registered at client_rect, so
     * hit-testing translates by this origin and emitted events
     * carry client coords.  Hunt 4: without this, panel clicks
     * were offset by the origin twice (drawn != hit-tested). */
    int active_origin_x, active_origin_y;
    /* Sweep 3: surface size for _DoKeyDown arrow-cursor
     * clamping (0 = unset, clamp to int16 range only).  The
     * original SetCursorPos clamped to the screen; the port
     * clamped only the low edge, so holding Right walked the
     * cursor off-surface and eventually wrapped int16 to a
     * negative teleport to 0. */
    int cursor_surface_w, cursor_surface_h;
    /* Session 49: drawn origins of the always-open windows
     * (Edit 0, Map 1, MapRibbon 3, EditRibbon 4) in authoring
     * coords (surface minus menu bar).  Their objects are
     * registered at client_rect but drawn at window rect +
     * client_rect, so hit-testing must translate by the window
     * rect or every ribbon/layer/tool click lands one window
     * origin above/left of the drawn control.  edit_mode picks
     * the foreground pair (Edit+EditRibbon vs Map+MapRibbon);
     * the hidden pair is not hit-testable at all (pre-fix the
     * edit ribbon shadowed every map layer column and the
     * Edit/Map window object shadowed the ribbon). */
    int kind_origin_x[5], kind_origin_y[5];
    bool edit_mode;
    /* Was the clicked object already selected before this
     * press toggled it?  _ProcRibbonEvent re-clicking the
     * selected edit tool deselects it (tool 9999). */
    bool press_was_selected;
} GameInputHandler;

/* hooks may be NULL (all unset); copied by value otherwise.
 * self must be zeroed or previously initialised/freed. */
void GameInputHandler_init(GameInputHandler *self, SimState *sim,
                           const InputHooks *hooks);
void GameInputHandler_free(GameInputHandler *self);
static inline void GameInputHandler_set_space_is_cheat_path(
    GameInputHandler *self, bool v) {
    self->space_is_cheat_path = v;
}
/* Copies the code strings. */
void GameInputHandler_set_cheat_codes(GameInputHandler *self,
                                      const SlString *codes, size_t count);
void GameInputHandler_add_object(GameInputHandler *self,
                                 const UiObject *obj);
/* Topmost (last registered) visible object containing the point,
 * optionally restricted to one window kind (kind may be NULL).
 * _win_FindObject equivalent for the registered set.  The returned
 * pointer is invalidated by adding objects. */
UiObject *GameInputHandler_find_object(GameInputHandler *self, int x, int y,
                                       const UiWindowKind *kind);
static inline void GameInputHandler_set_active_kind(
    GameInputHandler *self, UiWindowKind kind, bool has) {
    self->active_kind = kind;
    self->has_active_kind = has;
    self->active_origin_x = 0;
    self->active_origin_y = 0;
}
static inline void GameInputHandler_set_active_origin(
    GameInputHandler *self, int x, int y) {
    self->active_origin_x = x;
    self->active_origin_y = y;
}

static inline void GameInputHandler_set_kind_origin(
    GameInputHandler *self, UiWindowKind kind, int x, int y) {
    if ((int)kind >= 0 && (int)kind < 5) {
        self->kind_origin_x[(int)kind] = x;
        self->kind_origin_y[(int)kind] = y;
    }
}
static inline void GameInputHandler_set_edit_mode(
    GameInputHandler *self, bool edit_mode) {
    self->edit_mode = edit_mode;
}
static inline void GameInputHandler_set_cursor_surface(
    GameInputHandler *self, int w, int h) {
    self->cursor_surface_w = w > 0 ? w : 0;
    self->cursor_surface_h = h > 0 ? h : 0;
}
/* Sweep 3: focus/capture loss -- release a hold-selected
 * object and prox highlight whose button-up may never
 * arrive, so selection does not stick across Alt-Tab. */
void GameInputHandler_release_held(GameInputHandler *self);

/* _TogglePause (6:0x3a2e), exact. */
void GameInputHandler_toggle_pause(GameInputHandler *self);
/* _ProcMenu speed cases 0x33..0x36 + _gLastDawdleTime reset. */
void GameInputHandler_set_speed(GameInputHandler *self, int speed);
/* _MenuMarkSpeedSelected: checked menu byte for current speed
 * (0x31 pause, 0x33..0x36 speeds 1..4), -1 if none. */
int GameInputHandler_speed_menu_checked(const GameInputHandler *self);

/* Register with shim_set_game_input_handler. */
Win16_Long GameInputHandler_handle(GameInputHandler *self, const Win16Msg *msg,
                             const Win16InputAction *action);

#endif /* SIMLIFE_INPUT_HANDLERS_H */
