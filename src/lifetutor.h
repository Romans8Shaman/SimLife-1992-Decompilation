/* LIFETUTOR tutorial state machine lift (session 7, start).
 *
 * Scope: the tutorial-proper functions at the head of segment 11
 * (LIFETUTOR_MOD, 254 symbols total -- most of the segment is the
 * GALF platform layer; see notes/lifetutor_survey.md).  Lifted from
 * the decompiled bodies (static-verified only, no oracle):
 *   _TutorEngine 11:0x0000 (618 B), _TutorResponse 11:0x026a,
 *   _BagTheTutorial 11:0x02fc, _ShowTutorMessage 11:0x04e2
 *   (parameter tables; the _PopUpHelpWin rendering is a hook),
 *   _SetupTutorial 11:0x09e2, _ShowTutorHelp 11:0x0b2a,
 *   _TutorPart2 11:0x0b70, _TutorMenu 11:0x0bb8.
 * Session 13 slice 7 lifted the decision/plan bodies of
 * _win_DrawTutorWindow 11:0x033e, _PopUpHelpWin 11:0x03b8,
 * _DoTestTutorial 11:0x02b6, _ProcMenuHelp 11:0xbf90,
 * _HelpKeyDown 11:0xb22a, and the _SetHelpCursor 11:0x107c
 * help-file choice; rendering/event pumping stays with the
 * caller through the existing hooks.  _PopUpHelpWin is WINGALF
 * type-10 tutor text (window 0x2500), not WinHelp; the WinHelp
 * container data path is src/help_viewer.*.
 *
 * Time is _TickCount() = Win16_GetTickCount()/55 (11:0x2aa0), a u32.
 * Deadline comparisons are plain u32 compares (now <= deadline
 * waits), including the asymmetry that the success path uses `<`
 * and the idle paths `<=`.  After showing a message the engine
 * resamples _TickCount() and stores the full fresh u32 as
 * curr_msg_time (11:0x0256; s19 hunt6 corrected an earlier
 * decompiler-artefact reading).
 *
 * Globals (seg14): _gTutorCurrMsg 0xbaa2, _gTutorSuccessBool
 * 0xaa84, _gTutorCurrMsgTime 0xa8a0 (u32), _gTutorNextMsgDelay
 * 0xaf8c (u32), _gTutorSuccessTime 0xb992 (u32),
 * _gTutorMenuInstalled 0xd46e, _gTutorDontRecurse 0xdc22,
 * _gShowTutorMsgNums 0xacc2 (not touched here).  External mirrors
 * in TutorState are fields the original reads/writes outside the
 * tutor globals; the coordinator syncs them with SimState/world.
 *
 * C17 conversion: hooks are {fn, ctx} pairs; a NULL fn means the
 * hook is unset (was an empty std::function). */
#ifndef SIMLIFE_LIFETUTOR_H
#define SIMLIFE_LIFETUTOR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static const int kFirstMsg = 0x4b0;
static const int kLastMsg = 0x552;
static const int kSetupMsg = 0x4af;  /* _SetupTutorial start */
static const int kPart2Msg = 0x4f0;  /* _TutorPart2/_TutorMenu 'c' */
static const int kDialogMsg = 0x4d6; /* general-dialog message */

typedef struct {
    int curr_msg;           /* _gTutorCurrMsg */
    bool success;           /* _gTutorSuccessBool */
    uint32_t curr_msg_time; /* _gTutorCurrMsgTime */
    uint32_t next_msg_delay; /* _gTutorNextMsgDelay */
    uint32_t success_time;  /* _gTutorSuccessTime */
    bool menu_installed;    /* _gTutorMenuInstalled */
    bool dont_recurse;      /* _gTutorDontRecurse */
    int help_id_a;          /* DGROUP 0x7504 (word, -1 = 0xffff) */
    int help_id_b;          /* DGROUP 0x7506 */
    /* External mirrors (sync with the game state): */
    int sim_speed;             /* _gSimSpeed 0xbaae (read) */
    bool hilite_orgot;         /* _gHiliteOrgot 0xa8ce (read) */
    bool hilite_word_d0;       /* unnamed 0xa8d0 (read) [open name] */
    bool animal_genome_open;   /* _gAnimalGenomeEdOpen 0xbac2 */
    bool populate_dialog_open; /* _gPopulateDialogOpen 0xd2dc */
    bool physics_dialog_open;  /* _gPhysicsDialogOpen 0xaf58 */
    bool build_world_dialog_open; /* _gBuildWorldDialogOpen 0xb950 */
    bool messages_on;          /* _gMessagesOn 0xa934 (written) */
    bool show_msg_nums;        /* _gShowTutorMsgNums 0xacc2 (read) */
    bool command_key;          /* _gCommandKey 0xaf90 (read) */
} TutorState;
static inline void TutorState_init(TutorState *self) {
    self->curr_msg = 0;
    self->success = false;
    self->curr_msg_time = 0;
    self->next_msg_delay = 0;
    self->success_time = 0;
    self->menu_installed = false;
    self->dont_recurse = false;
    self->help_id_a = -1;
    self->help_id_b = -1;
    self->sim_speed = 0;
    self->hilite_orgot = false;
    self->hilite_word_d0 = false;
    self->animal_genome_open = false;
    self->populate_dialog_open = false;
    self->physics_dialog_open = false;
    self->build_world_dialog_open = false;
    self->messages_on = false;
    self->show_msg_nums = false;
    self->command_key = false;
}

typedef struct {
    void (*fn)(void *ctx, const TutorState *state);
    void *ctx;
} TutorPopUpHelpWinHook;
typedef struct { void (*fn)(void *ctx); void *ctx; } TutorVoidHook;
typedef struct {
    void (*fn)(void *ctx, int id);
    void *ctx;
} TutorIntHook;
typedef struct { bool (*fn)(void *ctx); void *ctx; } TutorBoolHook;
typedef struct {
    bool (*fn)(void *ctx, int window_id);
    void *ctx;
} TutorWindowActiveHook;

typedef struct {
    /* _PopUpHelpWin: render help for state->curr_msg with
     * help_id_a/help_id_b already set.  May be unset. */
    TutorPopUpHelpWinHook pop_up_help_win;
    /* _ShowGeneralDialog(str_a, str_b, 0x3ec) for kDialogMsg. */
    TutorVoidHook show_general_dialog;
    /* _DoCommand(id, 0). */
    TutorIntHook do_command;
    /* _ms_InitMenu(id) + _ms_PrintMenuBar(1) pair used when the
     * tutorial ends / is bagged. */
    TutorIntHook init_menu;
    TutorVoidHook print_menu_bar;
    /* _win_Close(window_id), _InitSomeCommonStuff,
     * _snd_CanPlayPCM() for _SetupTutorial. */
    TutorIntHook close_window;
    TutorVoidHook init_common_stuff;
    TutorBoolHook can_play_pcm;
    /* _win_IsWinActive(id) for the auto-advance window check in
     * _ShowTutorMessage; unset = no window active. */
    TutorWindowActiveHook is_window_active;
    /* _TutorMenu 'b': open the (unnamed) window, pump _win_Events
     * until nonzero, close it.  Backend-owned; unset = skip. */
    TutorVoidHook tutor_menu_b_window;
} TutorHooks;
static inline void TutorHooks_init(TutorHooks *self) {
    self->pop_up_help_win.fn = NULL; self->pop_up_help_win.ctx = NULL;
    self->show_general_dialog.fn = NULL;
    self->show_general_dialog.ctx = NULL;
    self->do_command.fn = NULL; self->do_command.ctx = NULL;
    self->init_menu.fn = NULL; self->init_menu.ctx = NULL;
    self->print_menu_bar.fn = NULL; self->print_menu_bar.ctx = NULL;
    self->close_window.fn = NULL; self->close_window.ctx = NULL;
    self->init_common_stuff.fn = NULL; self->init_common_stuff.ctx = NULL;
    self->can_play_pcm.fn = NULL; self->can_play_pcm.ctx = NULL;
    self->is_window_active.fn = NULL; self->is_window_active.ctx = NULL;
    self->tutor_menu_b_window.fn = NULL;
    self->tutor_menu_b_window.ctx = NULL;
}

/* Pure parameter tables from _ShowTutorMessage.  in_range is false
 * outside [kFirstMsg, kLastMsg].  normalized_msg applies the
 * 0x4df -> 0x4e0 rewrite (which makes the 0x4df case in the help-id
 * table unreachable, as in the original).  auto_delay > 0: message
 * auto-advances.  win_check_id >= 0: if that window is active,
 * success is set with next_msg_delay = 0 (immediate advance). */
typedef struct {
    bool in_range;
    int normalized_msg;
    int help_id_a; /* 0x7504 value (-1 = 0xffff none) */
    int help_id_b; /* 0x7506 value */
    int auto_delay;
    int win_check_id;
} MessageParams;
MessageParams message_params(int msg);

/* _SetupTutorial side effects that land outside TutorState,
 * returned for the coordinator to apply (was Tutor::SetupEffects). */
typedef struct {
    bool diversity_animal_down; /* _gDiversityAnimalDown=0 */
    bool animal_sound_on;       /* _gAnimalSoundOn = 1 & canPlay */
    bool sound_on;              /* _gSoundOn = 1 & canPlay */
    bool update_all_wind;       /* _gUpdateAllWind = 1 */
    bool no_disasters;          /* _gNoDisasters = 1 */
    int erosion_factor;         /* byte _gErosionFactor = 0x1f */
    int plant_num_factor;       /* byte _gPlantNumFactor = 0x1f */
} TutorSetupEffects;

typedef struct {
    TutorHooks hooks;
    TutorState state;
} Tutor;

/* hooks may be NULL (all unset); copied by value otherwise. */
void Tutor_init(Tutor *self, const TutorHooks *hooks);
void Tutor_free(Tutor *self); /* no owned resources; resets state */

/* _ShowTutorMessage: apply message_params, pop up help, arm
 * auto-advance.  now = _TickCount(). */
void Tutor_show_message(Tutor *self, uint32_t now);
/* _TutorEngine: call periodically (from _Dawdle in the original). */
void Tutor_engine(Tutor *self, uint32_t now);
/* _TutorResponse(msg, delay): the game reports the player did what
 * message `msg` asked; arms advance after delay ticks.  No-op
 * unless curr_msg == msg and not already successful. */
void Tutor_response(Tutor *self, int msg, uint32_t delay, uint32_t now);
/* _BagTheTutorial: abandon tutorial, restore menu 0. */
void Tutor_bag(Tutor *self);
/* _TutorPart2: jump to part 2 and run the engine once. */
void Tutor_part2(Tutor *self, uint32_t now);
/* _ShowTutorHelp: temporarily show message kFirstMsg help. */
void Tutor_show_help(Tutor *self);
/* _TutorMenu: dispatch on the menu-entry char ('a' continue, 'b'
 * window, 'c' part 2, 'e' help); only when the tutorial menu is
 * installed.  Returns true if the char was handled.  Note: 'c' also
 * calls the junk-routine _ms_SetMenuOptionDisabled(99) in the
 * original (no-op). */
bool Tutor_tutor_menu(Tutor *self, char entry, uint32_t now);
/* all_stats_on = _gAllStatsOn (read; if false, DoCommand 0x86d
 * fires).  now = _TickCount() at setup.  Hook actions fire
 * immediately, in original order. */
TutorSetupEffects Tutor_setup(Tutor *self, uint32_t now, bool all_stats_on);

/* ---- Session 13: help/tutor presentation bodies ----------------- */

/* _PopUpHelpWin 11:0x03b8 plan.  The caller locks window 0x2500,
 * shows/hides the message-number object 0x2505 (format string is
 * curr_msg when _gShowTutorMsgNums is set), loads WINGALF record
 * (curr_msg, type 10), measures styled text at text_object width
 * with height arguments (0, 0, width, 4, 4), resizes the text
 * object to (width, measured height), opens the window, pumps
 * events while it is open, then closes/unlocks/purges and destroys
 * the top window handle (DGROUP 0x46a8, cleared).  Event-loop
 * quirk preserved: the loop continues only for event id 0xfa0d;
 * the explicit 0x2500 comparison before it is redundant because
 * every other id also exits (loader_view 11:0x0499..0x04ac). */
typedef struct {
    int window_id;       /* 0x2500 */
    int text_object_id;  /* 0x2501 */
    int image_object_id; /* 0x2502 (bitmap/tile, draw plan) */
    int msgnum_object_id; /* 0x2505 */
    int record_id;       /* _gTutorCurrMsg */
    int record_type;     /* 10 */
    bool msgnum_visible; /* _gShowTutorMsgNums != 0 */
    int msgnum_value;    /* format argument when visible */
    int text_width;      /* rect[2] - rect[0] of text object */
    int height_arg[5];   /* 0, 0, text_width, 4, 4 */
    int continue_event_id; /* 0xfa0d */
} TutorPopUpHelpPlan;
TutorPopUpHelpPlan tutor_pop_up_help_plan(const TutorState *state,
                                          int text_rect_left,
                                          int text_rect_right);
bool tutor_pop_up_help_event_continues(int event_id);

/* _win_DrawTutorWindow 11:0x033e plan: only when (flags & 2).
 * Font 4 for the text record, font 0 restored after; bitmap
 * help_id_a and tile help_id_b are drawn at object 0x2502 only
 * when each is != -1 (0xffff). */
typedef struct {
    bool draw;
    int font_id;         /* 4 */
    int restore_font_id; /* 0 */
    int text_record_id;  /* _gTutorCurrMsg */
    int text_object_id;  /* 0x2501 */
    bool draw_bitmap;
    int bitmap_id;       /* DGROUP 0x7504 */
    bool draw_tile;
    int tile_id;         /* DGROUP 0x7506 */
    int image_object_id; /* 0x2502 */
} TutorDrawWindowPlan;
TutorDrawWindowPlan tutor_draw_window_plan(const TutorState *state,
                                           int flags);

/* _DoTestTutorial 11:0x02b6: show every message kFirstMsg..
 * kLastMsg in order, stopping after the message during which the
 * command key is held; restores curr_msg only (help ids, success
 * and timers keep whatever _ShowTutorMessage left -- preserved).
 * command_key may be NULL, in which case state->command_key is
 * consulted after each message.  Returns messages shown. */
int Tutor_test_tutorial(Tutor *self, uint32_t now,
                        const TutorBoolHook *command_key);

/* _ProcMenuHelp 11:0xbf90: WinHelp HELP_CONTEXT (command 1) with
 * the help filename at seg14:0xad04.  word_440c is the seg14 word
 * at 0x440c (name unrecovered).  All arithmetic is 16-bit. */
typedef enum {
    TutorMenuHelp_Plain,        /* context = param */
    TutorMenuHelp_TutorOffset,  /* context = param + 0x10 */
    TutorMenuHelp_Remapped      /* nibble remap | word | 0xf800 */
} TutorMenuHelpBranch;
typedef struct {
    uint16_t context_id;
    int winhelp_command; /* 1 = HELP_CONTEXT */
    TutorMenuHelpBranch branch;
} TutorMenuHelpPlan;
TutorMenuHelpPlan tutor_menu_help_plan(uint16_t param,
                                       bool tutor_menu_installed,
                                       uint16_t word_440c);

/* _HelpKeyDown 11:0xb22a.  mode is DGROUP 0x1fbe (help-cursor
 * mode); toggling sets it to (mode == 0) ? 1 : 0 (DAT=(DAT==0),
 * hunt 7 corrected a (mode==1) transcription).
 * Quirks preserved: the 0x2e key toggles the cursor but returns
 * not-handled; Escape only acts when the mode is on. */
typedef enum {
    TutorHelpKey_NotHandled,
    TutorHelpKey_WinHelpContents, /* WinHelp command 3, data 0 */
    TutorHelpKey_SetHelpCursor,   /* _hHelpCursor seg14:0xa91e */
    TutorHelpKey_SetClassCursor   /* GetClassWord(hwnd, -12) */
} TutorHelpKeyAction;
typedef struct {
    int mode; /* DGROUP 0x1fbe */
    bool handled;
    TutorHelpKeyAction action;
    int winhelp_command; /* 3 when action is WinHelpContents */
} TutorHelpKeyResult;
TutorHelpKeyResult tutor_help_key_down(int mode, int key,
                                       bool shift_down);

/* _SetHelpCursor 11:0x107c help-file choice: the 3.0 file
 * (_helpFileName30 seg14:0x0244) only when GetVersion reports
 * minor == 0 and major <= 3; otherwise the 3.1 file
 * (_helpFileName31 seg14:0x0248).  The filename strings are user
 * data; only the choice is lifted.  The full path is cwd, plus a
 * separator string when cwd does not end in a backslash, plus the
 * chosen filename, stored at seg14:0xad04. */
typedef enum {
    TutorHelpFile_30,
    TutorHelpFile_31
} TutorHelpFileChoice;
TutorHelpFileChoice tutor_help_file_choice(int version_major,
                                           int version_minor);
bool tutor_help_path_needs_separator(const char *cwd);

#endif /* SIMLIFE_LIFETUTOR_H */
