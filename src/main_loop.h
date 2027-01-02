/* Main-loop wiring (session 8 slice C): menus / tutor / audio
 * driven from the frame loop, headless-testable.
 *
 * Until session 7 the pieces existed side by side but nothing in
 * main.cpp connected them: the menu model was never loaded,
 * submenu_word was unset so 0xf8xx submenu commands were unrouted,
 * menu_action/begin_song were unset, the LIFETUTOR state machine
 * was never driven, and the SoundPlayer / PCM sink were never fed.
 * This is the coordinator object main.cpp owns.
 *
 * What is wired here, and on what evidence:
 *  * Menu dispatch: raw WM_COMMAND ids are classified exactly as
 *    the shim classifies them and handed to GameInputHandler, whose
 *    menu_action hook lands in MainLoop_on_menu_event.  The loaded
 *    MenuBar supplies submenu_word and MenuState checked marks are
 *    refreshed for speed (_MenuMarkSpeedSelected 6:0x3a82) and
 *    disasters (_MenuMarkDisasters 6:0x3ace, checked part only).
 *  * _DoCommand subset (6:0xc986 -> _DoCommandB): ids 0..4 set
 *    gSimSpeed, option toggles 0x7d2/0x7d7/0x7d8/0x7d9/0x7da/0x7ef/
 *    0x801/0x86d, difficulty ids 0x7fc..0x7ff/0x842 via
 *    set_difficulty + make_physics_consistent, and the
 *    Disasters-menu toggles (plague 0x888, STD 0x7f4, heat 0x884,
 *    cold 0x88c, flood 0x885, drought 0x886, fire 0x882,
 *    poacher/dozer 0x866, no-disasters 0x86e).  Disaster start/end
 *    bodies are reported through MainLoopHooks.disaster_body.
 *    Comet 0x841 and teleport 0x843 are one-shot body hooks.
 *    Everything else is counted unrouted and reported, never
 *    guessed.
 *  * Speed/pause -> world: MainLoop_on_timer_frame runs the
 *    verified _Dawdle pacing (dawdle_plan) and calls
 *    MainLoopHooks.tick_world when speed != 0.
 *  * Tutor: MainLoop_start_tutorial runs _SetupTutorial, applies
 *    its effects to SimState, installs menu bar 1; every timer
 *    frame syncs the external mirrors and calls Tutor_engine with
 *    _TickCount() = elapsed_ms/55.
 *  * Audio (session 13, applying notes/session12_sound.md section
 *    6): an embedded SoundMain (src/sound_main.h) over the caller's
 *    PcmSink, advanced by the frame's elapsed ms (explicit clock,
 *    no threads).  MainLoop_play_sfx_id / begin_song_id / stop_song
 *    delegate to it, so the exact _PlayResourceSound gate truth
 *    table replaces the old both-off approximation; the 0x7d7/
 *    0x7d8/0x801 toggles delegate to SoundMain_toggle_* (driver/
 *    capability gates + _gOptionKey title-restart quirk, 5:0xe83a);
 *    0xfdac cycles via SoundMain_cycle_next_song (raw SZ codes,
 *    skip 0x2afe, wrap past 0x2b01, MAINWNDPROC 11:0xdb1e).
 *    SimState flags are authoritative: delegates sync sim ->
 *    sound.config before and stats after, toggles/config-apply
 *    write back to sim.  Payloads come from the user's own data
 *    through hooks.  QRand pitch jitter is not plumbed (qrand 0):
 *    _QRand 5:0x0014 shares the CRT rand stream, so drawing it
 *    would move the simulation RNG sequence; see
 *    notes/session13_sound.md.
 *
 * C17 conversion: was header-only; implementation moved to
 * main_loop.c (report for CMake).  Hooks are {fn, ctx} pairs, NULL
 * fn = unset.  Loader hooks that returned std::optional<T> now
 * return bool and fill an initialised out-parameter (ownership
 * transfers to the MainLoop).
 *
 * Session 10 slice D: panel wiring.  The session-9 ui_panels
 * composites (BioLab win 12, SpeciesLab 13, ClimateLab 19, census
 * graph 20, census diversity 17) are reachable from the running
 * port: _ProcMenu bytes 0x47/0x48/0x49 (ClimateLab/BiologyLab/
 * CensusWindow, already decoded in input_handlers) open panels
 * here instead of only recording an open-window id, the species
 * edit-menu actions (0x11/0x13..0x16) bring SpeciesLab forward,
 * Edit/Map menu actions close the panel, and _DoEvent clicks
 * (InputHooks.ui_event, filled by MainLoop_make_input_hooks) are
 * routed to the active panel's click basics.  Drawing goes
 * through MainLoop_draw_active_panel with caller-owned
 * WingalfWindows/DrawContext (bring-your-own-data; main.c loads
 * them).  Navigation that has no lifted _Proc* body yet is
 * labelled reconstructed at each site in main_loop.c: BioLab
 * main-tile click -> SpeciesLab.  No panel is open by default,
 * so headless smoke rendering/checksums are unchanged until a
 * panel is opened by menu, click navigation, or the --panel
 * CLI flag.
 *
 * Session 15 slice A: SpeciesLab editing is reachable from
 * main clicks (editor load on open, canvas paint/commit,
 * picture cyclers + confirm-modal apply, gauges saved on
 * close, menu undo/cut/copy/paste/clear in-front only) via
 * borrowed MainLoopSpeciesLabHooks, and presentation
 * dialog/news are modal (stop depth blocks tick/tutor/menu/
 * panel input, DISASTERDLG 15 s auto-dismiss, queue FIFO).
 * Evidence/citations: notes/session15_main.md.
 *
 * Session 12 slice A: all nine census windows are panels and
 * clicks on the foreground census panel dispatch through the
 * lifted _Proc* bodies (census_proc_handle, _DoEvent dispatch
 * by win_id>>8 [V]), replacing the reconstructed census
 * double-click graph<->diversity toggle.  Navigation results
 * (census menu / prev-next, attractor -> food web, food-web
 * Ctrl bar -> attractor, grid double-click -> SpeciesLab) open
 * the target panel; a click for an open-but-not-foreground
 * census window brings it forward without dispatching
 * [H single-panel foreground model].  Caller popup/tutor/help
 * behaviour goes through MainLoop_set_census_hooks; overlay
 * data for the seven non-graph/diversity windows through
 * MainLoop_set_census_overlay_data. */
#ifndef SIMLIFE_MAIN_LOOP_H
#define SIMLIFE_MAIN_LOOP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "c_util.h"
#include "census_graph.h" /* census _Proc* dispatch (session 12) */
#include "game_state_io.h"
#include "help_viewer.h" /* WinHelp viewer (session 15) */ /* dawdle_plan, tick_count_from_ms */
#include "input_handlers.h"
#include "lifetutor.h"
#include "menu_model.h"
#include "menu_ui.h" /* session 18 menu-bar UI */
#include "midi.h"
#include "sim_init.h" /* set_difficulty, make_physics_consistent */
#include "sim_state.h"
#include "sound.h"
#include "sound_main.h" /* embedded SoundMain (session 13) */
#include "ui_panels.h" /* BioLabState, PanelStats, draw_*_window */

typedef struct {
    void (*fn)(void *ctx, int ticks);
    void *ctx;
} MainLoopTickWorldHook;
typedef struct { void (*fn)(void *ctx); void *ctx; } MainLoopVoidHook;
typedef struct {
    bool (*fn)(void *ctx, bool save_as); /* true = saved */
    void *ctx;
} MainLoopSaveGameHook;
typedef struct {
    void (*fn)(void *ctx, const MenuEvent *ev);
    void *ctx;
} MainLoopMenuActionHook;
typedef struct {
    void (*fn)(void *ctx, int do_command_id, bool turning_on);
    void *ctx;
} MainLoopDisasterBodyHook;
typedef struct {
    void (*fn)(void *ctx, int value);
    void *ctx;
} MainLoopIntHook; /* do_command_unrouted, open/close window */
/* Loader hooks: return false to leave current menu / silence in
 * place (counted).  On true, *out ownership transfers. */
typedef struct {
    bool (*fn)(void *ctx, int menu_id, MenuBar *out);
    void *ctx;
} MainLoopLoadMenuBarHook;
/* Session 18: WINGALF type-6 submenu popup by resource id. */
typedef struct {
    bool (*fn)(void *ctx, int popup_id, PopupMenu *out);
    void *ctx;
} MainLoopLoadPopupHook;
typedef struct {
    bool (*fn)(void *ctx, int song_id, SlBytes *out);
    void *ctx;
} MainLoopLoadSongHook;
/* WINGALF index -> (payload, resource type 5 or 51). */
typedef struct {
    bool (*fn)(void *ctx, int wingalf_index, SlBytes *out_payload,
               int *out_type);
    void *ctx;
} MainLoopLoadSfxHook;
typedef struct {
    void (*fn)(void *ctx, const TutorState *state);
    void *ctx;
} MainLoopTutorMessageHook;
typedef struct {
    void (*fn)(void *ctx, const char *text);
    void *ctx;
} MainLoopLogHook;

typedef struct {
    /* Advance the world n engine ticks (_Dawdle loop iterations). */
    MainLoopTickWorldHook tick_world;
    MainLoopVoidHook quit;
    /* Sweep 2: _SelectScenarioDialog continuation after the
     * _CheckSaveGame prompt (MenuAction_NewScenario). */
    MainLoopVoidHook new_scenario;
    MainLoopSaveGameHook save_game;
    /* Observer for every decoded menu event. */
    MainLoopMenuActionHook menu_action;
    /* Disaster start/end body (DailyWorldIO territory). */
    MainLoopDisasterBodyHook disaster_body;
    MainLoopIntHook do_command_unrouted;
    /* User-data loaders (bring-your-own-data). */
    MainLoopLoadMenuBarHook load_menu_bar;
    MainLoopLoadPopupHook load_popup;
    MainLoopLoadSongHook load_song_smf;
    MainLoopLoadSfxHook load_sfx_payload;
    /* _PopUpHelpWin rendering (drawing layer pending). */
    MainLoopTutorMessageHook tutor_message;
    MainLoopIntHook open_window;
    MainLoopIntHook close_window;
    MainLoopLogHook log;
    /* Session 18: dialog world effects (populate place/kill,
     * build world).  action: 1 place, 2 kill, 3 build;
     * a = count/size code, b = species index | plant<<8.
     * Unset = counted in panel.dialog_actions only. */
    struct {
        void (*fn)(void *ctx, int action, int a, int b);
        void *ctx;
    } dialog_action;
    /* _QBeep = MessageBeep (6 sites, sound_main trigger table);
     * session 13.  Unset = counted in sound.stats.beeps only. */
    MainLoopVoidHook beep;
    /* Session 27: HELP buttons / label help -> WinHelp topic. */
    MainLoopIntHook help_topic;
    /* Session 58: Orgot Variables gauge writeback.  The
     * caller owns the live member records; MainLoop reports
     * the gauge object id and the clicked fraction
     * (0..1024 of the authored gauge rect).  The caller
     * converts through the gauge's original min/max and
     * writes the member field (_win_ShowVarsGaugeHandler
     * 9:0x692e / _ProcShowVariables 9:0x7cca scaling). */
    struct {
        void (*fn)(void *ctx, int object_id, int fraction1024);
        void *ctx;
    } variables_gauge;
    /* Session 58: Physics accept side-effects that need the
     * world (_ClosePhysicsDlg 9:0x2dcc steps 4+6):
     * _UpdateAllSpeciesTimeStuff when time_stuff is true
     * (age rescale old_lifespan_exp -> new_lifespan_exp),
     * and the unconditional _RecordHistory(0xff,0xff,0x2c).
     * Fired at the original point in the accept sequence,
     * after the gTime rescales and before the difficulty
     * custom marking is observable to the caller. */
    struct {
        void (*fn)(void *ctx, bool time_stuff,
                   int old_lifespan_exp, int new_lifespan_exp);
        void *ctx;
    } physics_accept;
} MainLoopHooks;
void MainLoopHooks_init(MainLoopHooks *self);

typedef struct {
    uint64_t frames;
    uint64_t menu_commands;    /* dispatch_command calls */
    uint64_t menu_events;      /* decoded MenuEvents seen */
    uint64_t do_commands;      /* do_command() calls */
    uint64_t do_commands_handled;
    uint64_t do_commands_unrouted;
    uint64_t world_ticks;      /* ticks requested of hook */
    uint64_t tutor_engine_calls;
    uint64_t tutor_messages;   /* pop_up_help_win firings */
    int last_tutor_msg;
    uint64_t sfx_played;
    uint64_t sfx_dropped;      /* gated / no payload / decode */
    uint64_t songs_started;
    uint64_t songs_dropped;
    int current_song;
    uint64_t audio_frames_written;
} MainLoopStats;
void MainLoopStats_init(MainLoopStats *self);

/* --- Panels (session 10) ----------------------------------------
 * One panel is active at a time (the port draws it over the map;
 * the original's multi-window manager is not lifted).  Window ids
 * are the win_ ids (kind << 8) already used by open_windows. */
typedef enum {
    MainPanel_None = 0,
    MainPanel_BioLab,          /* win 12, _ProcBiologyLab */
    MainPanel_SpeciesLab,      /* win 13, _ProcSpeciesLab */
    MainPanel_ClimateLab,      /* win 19, _ProcClimateLab */
    MainPanel_CensusGraph,     /* win 20, _ProcCensusGraph */
    MainPanel_CensusDiversity, /* win 17, _ProcCensusDiversity */
    /* Session 12: remaining census windows (appended so the
     * session-10 values above are unchanged). */
    MainPanel_CensusEvaluation, /* win 21, _ProcEvaluation */
    MainPanel_CensusGenePool,   /* win 22, _ProcCensusGenePool */
    MainPanel_CensusAttractor,  /* win 23, _ProcCensusAttractor */
    MainPanel_CensusMortality,  /* win 24, _ProcCensusMortality */
    MainPanel_CensusPopulation, /* win 25, _ProcCensusPopulation */
    MainPanel_CensusFoodWeb,    /* win 26, _ProcCensusFoodWeb */
    MainPanel_CensusHistory,    /* win 28, _ProcCensusHistory */
    /* Session 18: dialog panels (tutorial producers live here). */
    MainPanel_Populate,         /* win 6, _DoPopulateDialog */
    MainPanel_WorldDesign,      /* win 2, _ShowWorldDesignDLOG */
    MainPanel_Physics,          /* win 16, _ProcPhysicsDlg */
    MainPanel_AnimalGenome,     /* win 14, _ProcAnimalGenome */
    MainPanel_PlantGenome,      /* win 15, _ProcPlantGenome */
    /* Session 30 item 1: World Building Options dialog. */
    MainPanel_WorldOptions,     /* win 32, _DoWorldBuildingOptionDLOG */
    /* Session 58: orgot inspectors + Gene Order cheat panel.
     * Phenotype windows have no _Proc* in the original;
     * Variables animal has _ProcShowVariables, plant kind 39
     * has none (gauge hook only); Gene Order _ProcGeneOrder. */
    MainPanel_PhenotypeAnimal,  /* win 7, _ShowAnimalPhenotypeDLOG */
    MainPanel_PhenotypePlant,   /* win 8, _ShowPlantPhenotypeDLOG */
    MainPanel_VariablesAnimal,  /* win 30, _ProcShowVariables */
    MainPanel_VariablesPlant,   /* win 39, plant variables */
    MainPanel_GeneOrder,        /* win 43, _ProcGeneOrder (EGAD) */
    MainPanel_Speciate,         /* win 9, _ShowSpeciateDLOG */
    MainPanel_Fund,             /* win 38, _ShowFundDialog */
    MainPanel_Rodney            /* win 53, _ShowAboutRodDLOG */
} MainPanel;
const char *MainPanel_name(MainPanel panel);
/* win_ id for a panel, -1 for MainPanel_None. */
int MainPanel_window_id(MainPanel panel);
/* UiWindowKind for a panel (UiWindowKind_Edit for None; check
 * panel != MainPanel_None first). */
UiWindowKind MainPanel_window_kind(MainPanel panel);
/* Panel for a _DoEvent window kind, MainPanel_None when the kind
 * has no ui_panels composite. */
MainPanel MainPanel_from_window_kind(UiWindowKind kind);
/* Census kind for a panel; false for non-census panels. */
bool MainPanel_census_kind(MainPanel panel, CensusWindowKind *out);
MainPanel MainPanel_from_census_kind(CensusWindowKind kind);
/* Session 30 item 1: reconstructed no-data fallback geometry
 * for the World Design / World Building Options dialogs
 * (client coords; drawn and hit-tested from the same rects
 * when the user's WINGALF window definition is absent).
 * Returns the object id at index, or -1 past the end. */
int MainLoop_fallback_object(MainPanel panel, int index,
                             RectI *out_rect);

/* Session 15: SpeciesLab editing producer hooks.  The caller
 * (main.c) owns the tile bank, species protos and RNG; MainLoop
 * owns the editor model and click routing (_ProcSpeciesLab
 * 8:0x2704).  resolve_species fills borrowed proto (1012 B) and
 * inner (58 B, may be NULL for plants) pointers for the current
 * plant_mode/species_index; edited fires after any commit/proto
 * edit so the caller can supply the tile bank back to the world
 * (main.c: World_set_species_tile_bank) before its read-back. */
typedef struct {
    TileSet *tiles; /* borrowed; NULL = selection-only panel */
    SimRng *rng;    /* borrowed; picture getters draw QRandom */
    bool (*resolve_species)(void *ctx, bool plant_mode,
                            int species_index, uint8_t **proto,
                            uint8_t **inner);
    /* Session 23 item 5 (_ProcSpeciesLab cases 0x17/0x18,
     * 8:0x2e5c/8:0x2f10): execute pop->proto
     * (_DoPopulation2Protoype 4:0x5e54) / proto->pop
     * (_ModifyAnimal/PlantPopulationGenome 4:0x6c52/0x6d44)
     * for the selected species.  MainLoop owns the equality
     * and confirm-dialog gates; the hook owns the world. */
    bool (*population_to_prototype)(void *ctx, bool plant_mode,
                                    int species_index);
    bool (*prototype_to_population)(void *ctx, bool plant_mode,
                                    int species_index);
    /* Session 23 item 5 (_ProcBiologyLab cases 0xc06/0xc0a,
     * 8:0x3d4a switch): create a new species of the current
     * kind (_CreateNewSpecies 4:0x6e30) / copy the selected
     * species (_CopyASpecies 4:0x54c6).  MainLoop owns the
     * validity/count gates and selection update. */
    bool (*biolab_create_species)(void *ctx, bool plant_mode);
    bool (*biolab_copy_species)(void *ctx, bool plant_mode,
                                int species_index);
    /* Session 28 item 2: remaining _ProcBiologyLab buttons
     * (8:0x3d4a switch): 0xc02 save set, 0xc03 delete all,
     * 0xc04 load set, 0xc07 load one, 0xc08 save one,
     * 0xc0b delete one.  MainLoop owns validity gates and
     * the gMessagesOn confirm dialog (0x3f0) for delete/
     * delete-all/load-set; the hook owns the world and any
     * file dialog.  action is MainBioLabAction; returns
     * true when the action ran (or its dialog opened). */
    bool (*biolab_action)(void *ctx, int action, bool plant_mode,
                          int species_index);
    void (*edited)(void *ctx);
    void *ctx;
} MainLoopSpeciesLabHooks;
static inline void MainLoopSpeciesLabHooks_init(
    MainLoopSpeciesLabHooks *self) {
    memset(self, 0, sizeof *self);
}

typedef enum {
    MainBioLab_SaveSet = 0,   /* 0xc02 _SaveSpeciesSet */
    MainBioLab_DeleteAll,     /* 0xc03 _DeleteAllSpecies */
    MainBioLab_LoadSet,       /* 0xc04 _LoadSpeciesSet */
    MainBioLab_LoadOne,       /* 0xc07 _LoadOneSpecies */
    MainBioLab_SaveOne,       /* 0xc08 _SaveOneSpecies */
    MainBioLab_DeleteOne      /* 0xc0b _DeleteASpecies */
} MainBioLabAction;
typedef struct {
    MainPanel active;
    /* Shared BioLab/SpeciesLab selection state (ui_panels). */
    BioLabState bio;
    /* Session 15 SpeciesLab editor state: scratch editor loaded
     * on panel open (_InitSpeciesLab 8:0x175a), pending picture
     * values + dirty flags (DGROUP 0x6136/0x6138/0x613a), gauge
     * values saved to the proto on close (_CloseSpeciesLab
     * 8:0x1b10: 0xd35->proto+0x31, 0xd36->+0x3ed, 0xd37->+0x3ec). */
    SpeciesLabEditor lab_editor;
    bool lab_editor_loaded;
    int lab_picture[3];
    bool lab_picture_dirty[3];
    GenomeThresholds lab_gauges;
    bool lab_gauges_loaded;
    MainLoopSpeciesLabHooks lab_hooks;
    uint64_t lab_paints, lab_commits, lab_picture_applies,
        lab_gauge_saves, lab_menu_edits, lab_ignored_clicks;
    /* Census diversity input: per-species counts, row-major as
     * draw_diversity_grid expects (24 animal / 64 plant cells). */
    bool census_animal_mode;
    uint32_t census_counts[64];
    size_t census_count_count;
    /* Census graph input: 4 series x up to 50 points (the
     * original's 50-slot ring width), colours in
     * kCensusGraphColors order.  Series semantics are the
     * caller's (main.c records alive/species totals); the lifted
     * _UpdateCensusGraph data filling is still unlifted. */
    uint32_t graph_values[4][50];
    size_t graph_count; /* points per series */
    /* Census _Proc* state/hooks/result (session 12).  sim is
     * bound by MainLoop_init; zoo/leaf presence, history and
     * food-web ranked arrays are the caller's to fill (main.c
     * sync patch in notes/session12_census.md).  census_data
     * feeds draw_census_overlay_window for the seven census
     * panels other than graph/diversity. */
    CensusProcState census_state;
    CensusProcHooks census_hooks;
    CensusProcResult last_census_result;
    CensusOverlayData census_data;
    uint64_t census_dispatches; /* census_proc_handle calls */
    int origin_x, origin_y; /* framebuffer origin for drawing;
                             * auto-layout (session 11) rewrites
                             * these at draw time unless explicit */
    bool origin_explicit;   /* set via MainLoop_set_panel_origin */
    int surface_w, surface_h; /* last drawn framebuffer size;
                               * bounds census popups (hunt 4) */
    /* Borrowed window definitions for draw + click geometry;
     * must outlive the MainLoop (main.c owns them). */
    const WingalfWindows *windows;
    PanelStats last_draw_stats;
    PanelAction last_click_action;
    uint64_t opens;
    uint64_t closes;
    uint64_t draws;
    uint64_t draw_failures; /* active panel, no window definition */
    uint64_t clicks;        /* press events routed to the panel */
    uint64_t click_actions; /* clicks that changed state/panel */
    /* Session 18 dialog state.  Populate: mode 9/10/11
     * (_DoPopulateDialog local_e0: 9/10 place, 11 kill),
     * count clamped 1..400 (_gPopulatePlaceNumber), species
     * selection from the species box.  WorldDesign: size code
     * (0/1/4/0x10) + option bits. */
    int populate_mode;
    int populate_count;
    int populate_species;
    bool populate_plant;
    int world_size_code;
    uint32_t world_options;
    uint64_t dialog_actions; /* populate/build hook firings */
    /* Session 18 SpeciesLab popups: pop<->proto mode
     * (0xd1a pop->proto _DoPopulation2Protoype, 0xd1b
     * proto->pop), icon-select popup 0xd30 open state +
     * chosen icon, rename 0xd34 text entry (NE dialog 400;
     * name copied to proto+0xc on OK), drag-paint stroke. */
    bool lab_proto_mode;
    bool lab_icon_popup_open;
    int lab_icon_choice; /* -1 none */
    bool lab_rename_active;
    char lab_rename_text[32];
    char lab_species_name[32];
    bool lab_dragging;
    uint64_t lab_popup_actions;
    /* Session 23 item 5: BioLab buttons whose original
     * bodies are not lifted yet (0xc02-0xc04, 0xc07, 0xc08,
     * 0xc0b) are counted here, never faked. */
    uint64_t biolab_ignored_clicks;
    /* Session 27: surface draw offset (menu bar height in
     * main.c); panel origin/click geometry stay in authored
     * coords, drawing adds this. */
    int draw_offset_y;
    /* Physics snapshot for Never Mind restore. */
    SimState physics_snapshot;
    bool physics_snapshot_valid;
    /* Genome scratch (proto copy + animal inner copy). */
    uint8_t genome_scratch_proto[1012];
    uint8_t genome_scratch_inner[58];
    bool genome_scratch_valid;
    bool genome_scratch_plant;
    /* Session 28 item 3 (metamorphic): species the scratch was
     * loaded from; commit must not land on a later selection. */
    int genome_scratch_species;
    int genome_gauges[23]; /* pending 0..255 (plant read on OK) */
    /* Populate placement 0x12 land / 0x13 water / 0x18 anywhere. */
    int populate_placement;
    /* Build World pending gauge values 0..0x40 by object order
     * 0x21c..0x224; -1 = untouched (use live field). */
    int build_gauges[9];
    /* Session 56: World Design "New World Name" edit field
     * (object 0x226; original overlays a Win16 edit control
     * seeded from _gWorldNameStr, kept on OK, restored on
     * cancel).  Pending text only: main.c seeds it from
     * World.world_name on open and commits it in the build
     * hook; editing is click-to-focus text entry. */
    char world_name_text[64];
    bool world_name_editing;
    bool world_name_seeded;
    /* Session 30 item 1: World Building Options pending state
     * (_DoWorldBuildingOptionDLOG locals: gShowWorldSteps,
     * gMakeLakes, gThingsToCreate normalised 1..5).  Committed
     * only by 0x2009/fa0d; 0x200a/fa1b/Esc discard. */
    int opt_show_steps;
    int opt_make_lakes;
    int opt_things;
    bool opt_stop_held; /* _StopSimulation depth held by panel */
    /* Session 29 item 5: original value popup
     * (_ms_PopUpMenuResource) for Physics/Genome/Climate
     * discrete fields; value_popup_field is the descriptor
     * index in main_loop.c, -1 = none.  Without a type-6
     * payload (no data) clicks keep the step/cycle fallback. */
    CensusPopupState value_popup;
    int value_popup_field;
    uint64_t value_popup_opens;
    uint64_t value_popup_choices;
    /* Session 59: Animal Genome preference-tile species
     * popup (_ProcAnimalGenome 8:0x881e+i*0x8a ->
     * _SpeciesSelectPopUp 5:0x8242, All disabled).  The
     * popup itself is the census species popup in
     * census_state; pref_popup_tile is the preference
     * slot 0..7 it will write on a pick, -1 = none. */
    int pref_popup_tile;
    uint64_t pref_popup_opens;
    uint64_t pref_popup_choices;
    /* Session 59: Populate species popup
     * (_DoPopulateDialog case 0x60c at 9:0x0734:
     * _gSpeciesSelAllEnable=1, _SpeciesSelectPopUp at
     * event point +4,+4; replaces cycle-on-click). */
    bool populate_popup_pending;
    /* Session 61: Speciate dialog (_ShowSpeciateDLOG
     * 6:0x6aca, win 0x900).  Source/target species indices
     * (DGROUP ds:0x60d8/0x60d6), kind fixed at open. */
    bool speciate_plant;
    int speciate_source;
    int speciate_target;
    bool speciate_popup_pending;
    uint64_t speciate_actions;
    /* Session 61: Rodney Mandelbrot (_ShowAboutRodDLOG
     * 5:0xb730).  Bounds x10000, max_iter persists across
     * opens (init 128, clamp 16..256), run_max refreshed
     * only on restart/zoom (original quirk).  Visited
     * 270x135 canvas, bit7 = plotted, low bits colour. */
    int rod_xmin, rod_xmax, rod_ymin, rod_ymax;
    int rod_max_iter, rod_run_max, rod_plotted;
    uint8_t rod_visited[270 * 135];
    /* Session 60: LifeOps popup (ribbon 0x415, resource
     * 0x2a) reusing value_popup; completion applies
     * popup.sel so cancel reapplies the current submode,
     * as _ms_PopUpMenuResource leaves sel untouched. */
    bool lifeops_popup_pending;
    uint64_t lifeops_popup_opens;
    uint64_t lifeops_popup_choices;
    uint64_t populate_popup_opens;
    uint64_t populate_popup_choices;
    /* Session 58: highlighted orgot identity
     * (_gHiliteOrgot/_gHiliteSpecies).  The original holds
     * far pointers to the member record and species proto;
     * the port holds kind + species index + member slot +
     * member number (member+4, the title number), and the
     * caller re-resolves slot/number against the live
     * member model each frame, so a dead/reused slot does
     * not silently show a different orgot. */
    bool hilite_valid;
    bool hilite_plant;
    int hilite_species;
    int hilite_member;
    int32_t hilite_number;
    /* Session 58: Gene Order open-time snapshot
     * (_OpenGeneOrder DGROUP copies); Never Mind restores
     * it, Make It So keeps the live edits. */
    int16_t gene_saved_alt_ga;
    uint8_t gene_saved_meat[32];
    uint8_t gene_saved_leaf[9];
    uint8_t gene_saved_crossovers;
    bool gene_snapshot_valid;
    /* Species strip scroll offsets (animal/plant). */
    int strip_scroll[2];
    /* Lab name ownership (rename display sync). */
    int lab_name_species;
    bool lab_name_plant;
} MainPanelState;
void MainPanelState_init(MainPanelState *self);

typedef struct {
    SimState *sim;   /* not owned */
    PcmSink *sink;   /* not owned */
    MainLoopHooks hooks;
    /* Session 13: the sound adoption layer, embedded.  The union
     * keeps the pre-session-13 `loop.player` spelling (main.c
     * --song report, mainloop8 test) valid: SoundMain.player is
     * its first member, so &loop.player == &loop.sound.player
     * (static-asserted in main_loop.c).  New code uses loop.sound. */
    union {
        SoundMain sound;
        SoundPlayer player;
    };
    Tutor tutor;
    GameInputHandler *input; /* not owned; bind before dispatching */
    struct { bool has; MenuBar value; } menu_bar;
    int menu_bar_id;
    MenuState menu_state;
    /* Session 18: interactive menu bar + NE accelerator table
     * handle (shim Haccel, 0 = none loaded). */
    MenuUi menu_ui;
    int accel_handle;
    /* Open window ids, sorted array (was std::set<int>). */
    struct { int *data; size_t size, cap; } open_windows;
    MainPanelState panel;
    bool edit_mode; /* session 26: edit window/ribbon vs map */
    bool species_popup_open; /* session 26 dashboard popup */
    /* Session 15 modal dialog/news (dialog_render.h plans):
     * _ShowDisasterDialog 5:0xada0 / _DisasterOver 5:0xae54 /
     * _ShowGeneralDialog 5:0xa968 stop the simulation
     * (_StopSimulation 11:0xabcc depth++) and present a modal
     * box; dismissal restarts (11:0xac0a) except the preserved
     * general-dialog quirk where an unmapped MessageBox result
     * leaves the depth raised.  While sim_stop_depth > 0 the
     * timer frame does not tick the world or tutor, and menu /
     * panel input is blocked (counted); the DISASTERDLG 15 s
     * auto-dismiss timer still advances.  Further dialogs queue
     * FIFO (the original shows them synchronously in sequence;
     * the presentation log batches, so the port queues). */
    struct {
        bool open;
        int kind; /* MainModalKind */
        int code; /* disaster code / general dialog id */
        int news_index, news_event;
        int style;       /* MessageBox style (general) */
        int bitmap_id;   /* DISASTERDLG paint bitmap */
        int pending;     /* MainModalPending confirm action */
        int text_table;  /* session 30 item 2: WINGALF type-4
                          * table for _ShowGeneralDialog text,
                          * 0 = type-10 archive text by code */
        int text_ptr;    /* original ptr index in text_table */
        uint64_t elapsed_ms;
        bool iconic;     /* IsIconic(main) gate input */
        struct {
            int kind, code, news_index, news_event, style, pending;
            int text_table, text_ptr;
        } queue[8];
        int queue_count;
        uint64_t shown, dismissed, auto_dismissed, suppressed,
            queued, queue_dropped, blocked_ticks, blocked_inputs;
        int last_result, last_return;
        bool save_prompt_proceeding; /* session 31: true only while
         * dismissing a save prompt that said proceed, so the
         * quit/new-scenario continuation does not re-prompt;
         * Cancel/failed save never sets it (was: main.c latches
         * set before the outcome, disarming the next prompt). */
        int focus; /* hunt 7: keyboard-focused button index */
    } modal;
    int sim_stop_depth;  /* _StopSimulation nesting depth */
    /* Session 15 WinHelp viewer adoption: document loaded lazily
     * from user-supplied SL31.HLP/SL30.HLP bytes (main owns file
     * choice: SL31 first, SL30 fallback; both extract identical
     * text).  View borrows document topics. */
    WinHelpDocument help_doc;
    WinHelpView help_view;
    bool help_loaded;
    /* Session 29 item 6 viewer navigation: fixed back-history
     * (topic index + scroll line), browse prev/next, and
     * full-text search prompt state.  Chrome is reconstructed;
     * the underlying browse fields / keyword refs / topic text
     * are the document's own. */
    struct {
        struct { size_t topic_index; size_t scroll_line; }
            history[32];
        int history_count;
        bool searching;
        char query[64];
        size_t hit_topic;   /* last search hit position */
        size_t hit_offset;
        bool has_hit;
        /* Session 29 item 7: cached hit list for the current
         * query; next-hit used to rescan the whole document
         * per press (~7 ms under ASan on SIMLIFE.MVB). */
        WinHelpSearchHit hits[256];
        size_t hit_total;
        char cached_query[64];
        bool cache_valid;
        /* Session 30 item 3 MediaView chrome state. */
        int surface; /* 0 topic, 1 keyword index, 2 goto menu */
        int index_set;
        size_t index_scroll;
        size_t index_sel;
        char footer[64];  /* SetFooter entry macro */
        int active_tab;   /* SetTab entry macro, -1 none */
        char status[96];  /* print/bookmark status line */
        int macro_executed;
        int macro_rejected;
        int macro_depth;
        int routines_registered;
        int buttons_changed;
        struct { char label[48]; char macro[160]; }
            goto_items[16];
        int goto_count;
        char menu_labels[8][32];
        int menu_count;
        char marks[8][48];
        int mark_count;
        bool has_bookmark;
        size_t bookmark_topic;
        size_t bookmark_scroll;
    } help_nav;
    /* Session 28 item 4: _DoHelpText (5:0x8f42) type-10 text
     * popup, distinct from WinHelp HELP_CONTEXT.  Panel help
     * buttons load a WINGALF type-10 record and show it in a
     * small window until the mouse is released; the port
     * previously sent those ids to WinHelp as context ids
     * (wrong behaviour).  Text is resolved at draw time from
     * the archive, like modal text. */
    struct {
        bool open;
        int code; /* type-10 record id */
        uint64_t shown;
    } help_text;
    int timer_period_ms; /* 34 active / 340 inactive restart */
    bool app_active;     /* DGROUP 0x1fcc inactive flag */
    bool update_all_wind;
    uint64_t clock_ms;
    int64_t last_dawdle_tick;
    int last_dawdle_speed; /* session 31 burst guard */
    MainLoopStats stats;
    /* Session 28 item 2 hold-repeat: last stepper press
     * (populate count / physics arrows / SpeciesLab
     * cyclers) re-fires while the button stays down.
     * Timing (350 ms delay, 60 ms repeat) is reconstructed:
     * the original polls _StillDown in _DoEvent for hold
     * objects (flags25 kObjHold) with no recovered rate. */
    struct {
        bool armed;
        UiEvent event;
        uint64_t press_ms;
        uint64_t next_ms;
        uint64_t repeats;
    } hold_repeat;
} MainLoop;

/* hooks may be NULL (all unset); copied by value otherwise.
 * self must be zeroed or previously initialised/freed. */
void MainLoop_init(MainLoop *self, SimState *sim, PcmSink *sink,
                   const MainLoopHooks *hooks);
void MainLoop_free(MainLoop *self);

/* The input handler is constructed after the loop (its hooks
 * forward here); bind it before dispatching. */
static inline void MainLoop_bind_input(MainLoop *self,
                                       GameInputHandler *handler) {
    self->input = handler;
}
/* Fills the forwarding hooks into initialised out (all other hooks
 * unset); the caller may add apply_tool / inspect_cell /
 * single_step on top before constructing the handler.  Session 10:
 * ui_event is also filled (panel click routing); overriding it
 * disconnects panel clicks.  The hooks' ctx is the MainLoop,
 * which must outlive the handler. */
void MainLoop_make_input_hooks(MainLoop *self, InputHooks *out);

static inline const MenuBar *MainLoop_menu_bar(const MainLoop *self) {
    return self->menu_bar.has ? &self->menu_bar.value : NULL;
}
/* _TickCount(): 55 ms units. */
static inline uint32_t MainLoop_now_ticks(const MainLoop *self) {
    return (uint32_t)tick_count_from_ms((uint32_t)self->clock_ms);
}
static inline bool MainLoop_is_window_open(const MainLoop *self,
                                           int window_id) {
    for (size_t i = 0; i < self->open_windows.size; ++i) {
        if (self->open_windows.data[i] == window_id) return true;
        if (self->open_windows.data[i] > window_id) break;
    }
    return false;
}

/* _ms_InitMenu(id): 0 normal, 1 tutorial, 2 cheat/mutant. */
bool MainLoop_install_menu_bar(MainLoop *self, int menu_id);
/* Takes ownership of *bar (re-initialised empty on return). */
void MainLoop_set_menu_bar(MainLoop *self, MenuBar *bar, int menu_id);

/* Synthetic or backend WM_COMMAND through the real handler.
 * Classification mirrors the shim. */
long MainLoop_dispatch_command(MainLoop *self, int command);

/* --- Session 18 menu-bar UI + accelerators ----------------------
 * Key/mouse entry points for main.c's event loop, in Win16
 * message-loop order: modal first (existing), then the menu
 * modal loop, then TranslateAccelerator, then game keys.
 * Both return true when consumed; activation dispatches the
 * command through MainLoop_dispatch_command.  font may be NULL
 * (fallback metrics; must match the draw font for hit tests). */
bool MainLoop_on_menu_key(MainLoop *self, int vk, bool alt,
                          bool ctrl, bool shift);
bool MainLoop_on_menu_mouse(MainLoop *self, const ResolvedFont *font,
                            int kind, int x, int y, int surface_w,
                            int surface_h);
static inline bool MainLoop_menu_engaged(const MainLoop *self) {
    return MenuUi_active(&self->menu_ui);
}
void MainLoop_close_menu(MainLoop *self);
/* Session 36 headless hook: open dropdown `menu` (item >= 0
 * highlights it / opens its flyout) through the same MenuUi
 * state the interactive paths reach.  False: no bar / bad index. */
bool MainLoop_open_menu_dropdown(MainLoop *self, int menu, int item);
bool MainLoop_draw_menu(MainLoop *self, Framebuffer *fb,
                        DrawContext *ctx);
/* Register the shim accelerator table loaded from the user's
 * SIMLIFEW.EXE (shim_load_ne_ui_resources return). */
static inline void MainLoop_set_accelerator(MainLoop *self,
                                            int handle) {
    self->accel_handle = handle;
}
/* Win16 TranslateAccelerator for one key/char message: on a
 * match the posted WM_COMMAND is drained and dispatched here,
 * true returned (caller must not dispatch the key to the game).
 * message is kWmKeyDown/kWmSysKeyDown/kWmChar/kWmSysChar, vk the
 * virtual-key or character code.  Modifier state is read from
 * the shim key state, as in the original message loop. */
bool MainLoop_translate_accelerator(MainLoop *self, int message,
                                    int vk);

/* _DoCommand(id, 0) supportable subset; true = handled here. */
bool MainLoop_do_command(MainLoop *self, int id);

/* --- Tutor ----------------------------------------------------- */
/* _SetupTutorial + install tutorial menu (bar 1).  Returns the
 * applied effects for logging/tests. */
TutorSetupEffects MainLoop_start_tutorial(MainLoop *self);
static inline bool MainLoop_tutor_active(const MainLoop *self) {
    return self->tutor.state.curr_msg != 0 ||
           self->tutor.state.menu_installed;
}
/* The game reports the player did what message `msg` asked. */
void MainLoop_tutor_response(MainLoop *self, int msg, uint32_t delay);
/* Session 18: _ProcEditEvent tool-use producers (seg06
 * 0x7c54; disasm push/call sites in address order).  tool is
 * gBioEditTool.  Called by main's apply/inspect hooks. */
void MainLoop_on_edit_tool_use(MainLoop *self, int tool);

/* --- Audio (session 13: delegates to embedded SoundMain) -------- */
/* Flag/stats synchronisation.  SimState is authoritative for the
 * three flags (gMusicOn/gAnimalSoundOn/gSoundOn); every delegate
 * below syncs sim -> sound.config first and stats after, so a
 * caller may set sim flags at any time (existing tests do so
 * after MainLoop_init).  Call sync_from_sim explicitly before
 * handing &loop.sound to the sound_main hook adapters (world/
 * daily/engine installation is the coordinator's). */
void MainLoop_sound_sync_from_sim(MainLoop *self);
void MainLoop_sound_sync_stats(MainLoop *self);
/* _PlayResourceSound(id) with the exact gate truth table
 * (sound_sfx_gate_allows) + rate limiter.  qrand_value is the
 * caller's QRand jitter draw for the rate table; pass 0 (the
 * port does not draw QRand -- it would move the sim RNG stream,
 * notes/session13_sound.md). */
bool MainLoop_play_sfx_id(MainLoop *self, int id, int qrand_value);
/* _SZ_BeginSong by song index 0..8 (5 has no record), music-gated,
 * volume 0x3f (event songs). */
bool MainLoop_begin_song_id(MainLoop *self, int song_id);
/* _SZ_BeginSong by index with explicit (dead, recorded) volume:
 * the engine_loops begin_song hook shape (DIE 8/0x3f,
 * extinction ALLDIE 2/0x3f / DEATH 0/0x3e). */
bool MainLoop_begin_song_index(MainLoop *self, int song_index,
                               int volume);
/* _SZ_BeginSong by raw code 0x2af9+index: the sim_one
 * DisasterHooks shape (WARN 0x2b00/0x3f, _StartHeatWave
 * 2:0x5b2f, _StartColdWave 2:0x5b6b). */
bool MainLoop_begin_song_sz(MainLoop *self, int sz_code, int volume);
/* WINMAIN startup title song (11:0xea18, TITLE/126, before
 * _ShowIntro), music-gated.  main.c call, after menu install and
 * after CFG/profile flags are applied, before the frame loop:
 *     MainLoop_begin_title_song(&main_loop);
 * Returns false (counted dropped) when music is off, as in the
 * original. */
bool MainLoop_begin_title_song(MainLoop *self);
/* MAINWNDPROC 0xfdac cycle (11:0xdb1e): raw-code skip/wrap via
 * SoundMain_cycle_next_song, volume 126.  The input handler's
 * begin_song hook is wired to this; its counter argument (the
 * mirrored raw code) is ignored, SoundMain.cycle_code owns it. */
bool MainLoop_cycle_next_song(MainLoop *self);
/* Daily code-space adapters (daily.c codes: song k = index+1,
 * sfx k = id-10006), for the coordinator's daily/world wiring.
 * qrand 0, see above. */
bool MainLoop_daily_begin_song(MainLoop *self, int daily_code);
bool MainLoop_daily_play_sound(MainLoop *self, int daily_code);
/* _SZ_EndSong/_StopSong: stop queued audio, clear current song. */
void MainLoop_stop_song(MainLoop *self);
void MainLoop_end_song(MainLoop *self); /* alias of stop_song */
/* _QBeep: counted, forwarded to hooks.beep when set. */
void MainLoop_beep(MainLoop *self);
/* MAINWNDPROC deactivate/activate (11:0xd44a): deactivate stops
 * the song and saves+zeroes the three flags in sim and sound;
 * activate restores them, no song restart. */
void MainLoop_sound_deactivate(MainLoop *self);
void MainLoop_sound_activate(MainLoop *self);
/* Parse + render + enqueue an SMF song (Replace mode), ungated:
 * the --song CLI path, not _SZ_BeginSong.  song_id is recorded
 * in stats (-1 = unknown). */
bool MainLoop_begin_song_smf(MainLoop *self, SlConstByteSpan smf_bytes,
                             int song_id);
/* Copies *pcm; the caller keeps ownership and must free it. */
bool MainLoop_enqueue_pcm(MainLoop *self, const PcmBuffer *pcm,
                          SoundPlayMode mode);
/* CFG/profile apply (WINMAIN GetProfileInt [SimLife] music/
 * animalsound/othersound; SIMLIFEW.CFG "Sound Mode: N").  Text
 * is caller-read (paths/storage are main.c's decision); applied
 * values write back to the sim flags.  Missing keys keep current
 * values (the original default rule).  apply_profile returns the
 * number of keys applied; apply_cfg returns true when a Sound
 * Mode line was found.  Sound Mode 0 gating is a labelled
 * hypothesis, off unless set_cfg_gates(true). */
bool MainLoop_sound_apply_cfg_text(MainLoop *self, const char *text);
int MainLoop_sound_apply_profile_text(MainLoop *self, const char *text);
void MainLoop_sound_set_cfg_gates(MainLoop *self, bool gates);
/* Exit write-back text for the three profile keys (caller-owned,
 * sl_string_free).  Syncs from sim first. */
SlString MainLoop_sound_profile_text(MainLoop *self);
/* Port master gain/mute (not an original control): 0..512 q8,
 * 256 unity; 0 also stops queued audio. */
void MainLoop_sound_set_master_gain_q8(MainLoop *self, int gain_q8);

/* --- Frame ----------------------------------------------------- */
/* One timer frame (34 ms active / 340 ms inactive in the
 * original).  tick_world_enabled=false keeps headless smoke
 * checksums unchanged while tutor/audio/menu still advance. */
void MainLoop_on_timer_frame(MainLoop *self, uint64_t elapsed_ms,
                             bool tick_world_enabled);

/* Checked marks for speed + disaster menu items. */
void MainLoop_refresh_menu_marks(MainLoop *self);

/* --- Panels (session 10) ---------------------------------------- */
/* Borrowed WINGALF window definitions (draw + click geometry).
 * NULL clears them; panels then open/route but cannot draw. */
static inline void MainLoop_set_panel_windows(
    MainLoop *self, const WingalfWindows *windows) {
    self->panel.windows = windows;
}
static inline MainPanel MainLoop_active_panel(const MainLoop *self) {
    return self->panel.active;
}
static inline void MainLoop_set_panel_origin(MainLoop *self, int x,
                                             int y) {
    self->panel.origin_x = x;
    self->panel.origin_y = y;
    self->panel.origin_explicit = true;
}
/* Session 11 panel layout: framebuffer origin for the active
 * panel.  Explicit origin wins.  Otherwise the panel window's
 * client bounding box (from the WINGALF object client_rects,
 * i.e. _win_Recalc output; title objects sit at y=-18) is
 * centred in the framebuffer -- deterministic, data-driven, and
 * the closest analogue of the original's authored 640x480-era
 * window rects (BioLab 140,160 380x190, SpeciesLab 100,125
 * 445x330, ClimateLab 75,160 445x215, census graph 200,115
 * 330x315, diversity 200,115 280x260; header flag bit7
 * centre-on-screen is clear on all five, so authored position
 * was the original layout, but the port framebuffer is the
 * 512x256 map surface, where authored origins would clip
 * harder than centring).  Session 12: on a framebuffer at
 * least 640x480 a census panel instead uses its authored
 * WINGALF header-rect origin when that rect fits [H: header
 * words 0/1 are the authored left/top].  Panels larger than
 * the framebuffer centre-clip equally on both sides.  No
 * window definition:
 * stored origin.  MainLoop_draw_active_panel stores the result
 * back into panel.origin_x/y so click geometry
 * (main_loop_panel_object_rect) and the ev->x/y translation in
 * MainLoop_on_panel_event use the same origin. */
void MainLoop_panel_layout_origin(const MainLoop *self, int fb_width,
                                  int fb_height, int *out_x,
                                  int *out_y);
/* Open a panel (MainPanel_None closes).  Switching closes the
 * previous panel window and opens the new one through the
 * open_window/close_window hooks and open_windows, and sets the
 * matching redraw flag (gRedrawBioLab / gRedrawCensus /
 * gRedrawWeather).  Returns true when the active panel changed
 * or was already the requested panel. */
bool MainLoop_open_panel(MainLoop *self, MainPanel panel);
void MainLoop_close_panel(MainLoop *self);
/* Session 58: set/clear the highlighted orgot
 * (_gHiliteOrgot).  Also mirrors sim->gHiliteOrgot as the
 * 0/1 presentation flag the tutor/engine branches read. */
void MainLoop_set_hilite(MainLoop *self, bool plant, int species,
                         int member, int32_t number);
void MainLoop_clear_hilite(MainLoop *self);
/* Feed BioLab/SpeciesLab species presence (present may be NULL =
 * none present).  selected is clamped to 0..31. */
void MainLoop_set_panel_species(MainLoop *self, bool plant_mode,
                                const bool present[32], int selected);
/* Feed census diversity counts (copied, at most 64). */
void MainLoop_set_census_counts(MainLoop *self, const uint32_t *counts,
                                size_t count, bool animal_mode);
/* Replace one census graph series (0..3, at most 50 points);
 * graph_count becomes the longest series length. */
void MainLoop_set_graph_series(MainLoop *self, int series,
                               const uint32_t *values, size_t count);
/* Append one census sample (shift-left ring of 50): series 0..3
 * take the four values in order.  main.c samples alive/species
 * totals when the world tick count changes; the original's
 * daily _GetSpeciesStatsDay filling is unlifted, so this is port
 * sampling, not lifted behaviour. */
void MainLoop_record_census_sample(MainLoop *self, uint32_t series0,
                                   uint32_t series1, uint32_t series2,
                                   uint32_t series3);
/* Census popup/tutor/help hooks (copied; NULL clears).  The
 * open_census/open_species_lab hooks are observers: MainLoop
 * performs the navigation itself from the proc result. */
void MainLoop_set_census_hooks(MainLoop *self,
                               const CensusProcHooks *hooks);
/* Overlay data for evaluation/gene-pool/attractor/mortality/
 * population/food-web/history drawing (copied; the tile_hook
 * pointer inside is borrowed).  NULL resets to empty. */
void MainLoop_set_census_overlay_data(MainLoop *self,
                                      const CensusOverlayData *data);
/* Draw the active panel over fb via the ui_panels composite for
 * its window.  False when no panel is active or its window
 * definition is unavailable (counted in draw_failures); fb is
 * untouched then.  hook/hits may be NULL.  Clears the panel's
 * redraw flag on success. */
bool MainLoop_draw_active_panel(MainLoop *self, Framebuffer *fb,
                                DrawContext *ctx,
                                const PanelTileHook *hook,
                                HitRectVec *hits);
/* Route one _DoEvent click to the active panel.  Wired into
 * InputHooks.ui_event by MainLoop_make_input_hooks; also callable
 * directly with synthetic events.  Press events only (left
 * down / left double-click; modifier_word shift bits 0-1, ctrl
 * bit 2).  Census clicks dispatch to census_proc_handle for
 * the foreground census panel; a census click for an open but
 * non-foreground census window brings it forward and is
 * consumed without dispatching [H]; other non-active kinds
 * are ignored.  Returns true when the click was handled by a
 * census proc, changed panel/selection state, or foregrounded
 * a census window. */
bool MainLoop_on_panel_event(MainLoop *self, const UiEvent *ev);
/* Session 28 item 2 hold-repeat: call once per frame with
 * the button state; re-fires the armed stepper press while
 * held (350 ms initial delay, then every 60 ms).  Returns
 * repeats fired this call.  Arming happens inside
 * MainLoop_on_panel_event for stepper objects only. */
int MainLoop_hold_repeat_tick(MainLoop *self, bool mouse_down);
/* Session 18: rename text entry (0xd34) + drag-paint.
 * on_char returns true while rename owns the keyboard
 * (printable append, Backspace, Enter commit, Esc cancel).
 * on_panel_drag: button down/move/up in framebuffer coords
 * while SpeciesLab is active; paints canvas cells along the
 * stroke without restarting it (begin_stroke once). */
bool MainLoop_on_char(MainLoop *self, int ch);
bool MainLoop_rename_active(const MainLoop *self);
/* Sweep 3: rename dialog owns KeyDown (swallowed; action
 * arrives as Char).  True while rename is active. */
bool MainLoop_on_rename_key(MainLoop *self, int vk);
/* Sweep 3: focus/capture loss -- cancel menu engagement,
 * SpeciesLab drag stroke and census popup (held-button /
 * modal-loop states); modal/help/rename persist. */
void MainLoop_cancel_input_transients(MainLoop *self);
bool MainLoop_on_panel_drag(MainLoop *self, int x, int y,
                            bool down);
/* Session 18: census popup hover producer (mouse-move):
 * feeds census_popup_species_hover / menu hit while a popup
 * is open; true when a popup consumed the move. */
bool MainLoop_on_mouse_move(MainLoop *self, int x, int y);
/* Session 45: complete an open Physics/Genome/Climate value
 * popup from a press in surface coords wherever it lands
 * (pick applies, elsewhere cancels, press consumed); false
 * when no value popup is open.  The caller must route every
 * left press here before generic hit-testing, because popup
 * items are not registered objects. */
bool MainLoop_on_value_popup_click(MainLoop *self, int x, int y);
/* Session 48: current selection (1-based popup item) and type-6
 * popup resource for a discrete-field arrow object, so the
 * caller can feed the field's display text from the same
 * original popup labels the picker shows.  Returns the sel
 * (>= 1), or -1 when the object is not a value-popup arrow.
 * resource_out may be NULL. */
int MainLoop_value_popup_sel(MainLoop *self, MainPanel panel,
                             int object_id, int *resource_out);
/* SpeciesLab icon-select library tile id for a popup choice
 * (session 23 item 5 sources): animal (choice+0xc0)*2,
 * plant (choice+0xe0)*4. */
static inline int MainLoop_library_icon_tile(bool plant_mode,
                                             int choice) {
    return plant_mode ? (choice + 0xe0) * 4 : (choice + 0xc0) * 2;
}

/* --- SpeciesLab editing producer (session 15) ------------------- */
/* Install borrowed tile/proto/RNG hooks (copied; NULL clears).
 * If SpeciesLab is already active the editor loads immediately. */
void MainLoop_set_species_lab_hooks(
    MainLoop *self, const MainLoopSpeciesLabHooks *hooks);
/* (Re)load editor/picture/gauges for the current selection
 * (_InitSpeciesLab); saves outgoing gauges first when a
 * different species was loaded.  False without hooks/proto. */
void MainLoop_lab_flush_gauges(MainLoop *self);
bool MainLoop_species_lab_reload(MainLoop *self);

/* --- Modal dialog/news (session 15) ----------------------------- */
typedef enum {
    MainModal_None = 0,
    MainModal_Disaster,       /* _ShowDisasterDialog 5:0xada0 */
    MainModal_DisasterOver,   /* _DisasterOver 5:0xae54 (news) */
    MainModal_General,        /* _ShowGeneralDialog 5:0xa968 */
    MainModal_GeneralStop,    /* _ShowGeneralStopDialog 5:0xa9f4 */
    MainModal_SavePrompt      /* _CheckSaveGame 7:0x1028 (sweep 2) */
} MainModalKind;
typedef enum {
    MainModalPending_None = 0,
    MainModalPending_SpeciesLabPictureApply,
    /* Session 18: _BagTheTutorial confirm (general dialog
     * 0x3f0) when closing a dialog inside its tutor range. */
    MainModalPending_BagTutorial,
    MainModalPending_SavePromptQuit,
    MainModalPending_SavePromptNewScenario,
    /* Session 23 item 5: SpeciesLab pop<->proto confirm
     * 0x3f0 (_ProcSpeciesLab cases 0x17/0x18). */
    MainModalPending_SpeciesLabPopToProto,
    MainModalPending_SpeciesLabProtoToPop,
    /* Session 28 item 2: BioLab delete/delete-all/load-set
     * confirm (general dialog 0x3f0 when gMessagesOn). */
    MainModalPending_BioLabDeleteOne,
    MainModalPending_BioLabDeleteAll,
    MainModalPending_BioLabLoadSet,
    /* Session 30 item 1: Build World OK sequence
     * (_ShowWorldDesignDLOG): tutor-bag confirm, save prompt
     * (_CheckSaveGame type-10 0x7d9), partial-build info
     * (_ShowMessage) / size-change verify (_VerifyMessage),
     * population-wipe confirm (_ShowGeneralDialog 0x3f0 with
     * _gWorldStringPtrs[1]).  Modal code = gThingsToCreate
     * for info/verify text resolution. */
    MainModalPending_BuildBagTutorial,
    MainModalPending_BuildBagTutorialCancel,
    MainModalPending_BuildSavePrompt,
    MainModalPending_BuildInfo,
    MainModalPending_BuildVerify,
    MainModalPending_BuildWipeConfirm,
    /* Session 50: Evaluation picture click _ShowMessage(itoa
     * (value)); modal code carries the value.  The eval_values
     * producer (_UpdateEvaluation group counts) is unlifted, so
     * shipped values are still the zeroed defaults. */
    MainModalPending_EvalMessage,
    /* Session 61: Speciate prototype confirm (1007/21). */
    MainModalPending_SpeciatePrototype
} MainModalPending;

static inline bool MainLoop_save_prompt_proceeding(
    const MainLoop *self) {
    return self->modal.save_prompt_proceeding;
}
static inline bool MainLoop_modal_open(const MainLoop *self) {
    return self->modal.open;
}
static inline bool MainLoop_simulation_stopped(const MainLoop *self) {
    return self->sim_stop_depth > 0;
}
/* _StopSimulation 11:0xabcc / _RestartSimulation 11:0xac0a:
 * depth nesting; restart to zero resets the dawdle tick (no
 * catch-up burst) and records the timer period (340 ms when
 * the inactive flag DGROUP 0x1fcc is clear, else 34 ms -- the
 * port has no inactive flag, so 34 ms; labelled). */
void MainLoop_stop_simulation(MainLoop *self);
/* Session 18: WM_ACTIVATEAPP inactive flag (DGROUP 0x1fcc):
 * timer period 340 ms inactive / 34 ms active. */
void MainLoop_set_app_active(MainLoop *self, bool active);
void MainLoop_restart_simulation(MainLoop *self);
/* Present (or queue) a modal.  Disaster/news honour the
 * !iconic && gMessagesOn gate: gated out = suppressed, no stop,
 * returns false.  General dialogs honour general_dialog_plan
 * (iconic early return for 0x3eb/0x40b returns true with
 * nothing shown).  pending runs on a confirming dismissal. */
bool MainLoop_show_disaster_dialog(MainLoop *self, int code);
bool MainLoop_show_disaster_over_news(MainLoop *self, int news_index,
                                      int event);
bool MainLoop_show_general_dialog(MainLoop *self, int dialog_id,
                                  MainModalPending pending);
/* Session 30 item 2: _ShowGeneralDialog(text, dialog_id) where
 * text is a WINGALF type-4 string-table entry (original ptr
 * index); fallback wording is used without the user's data. */
bool MainLoop_show_general_dialog_text(MainLoop *self, int table_id,
                                       int ptr_index, int dialog_id,
                                       MainModalPending pending);
bool MainLoop_show_general_stop_dialog(MainLoop *self);
/* _CheckSaveGame 7:0x1028: Yes/No/Cancel MessageBox
 * (_YesNoCancelDialog 5:0xb23e, style 0x23, stop/restart).
 * Yes saves via hooks.save_game then runs the pending
 * action; No runs it; Cancel aborts.  String ids: quit
 * 0x7d7 (6:0x4177), new scenario 0x7d8 (6:0x40fb) -- text
 * is WINGALF type-10 user data, not embedded. */
bool MainLoop_show_save_prompt(MainLoop *self,
                               MainModalPending pending);
/* Dismiss the open modal with a MessageBox/DISASTERDLG result
 * (1 OK, 6 Yes, 7 No, ...).  Returns the _ShowGeneralDialog
 * return value for general dialogs, 1 for DISASTERDLG kinds,
 * 0 when no modal was open.  Queued modals present next. */
int MainLoop_dismiss_modal(MainLoop *self, int box_result);
/* Click in surface coords: dismisses when a button is hit. */
bool MainLoop_on_modal_click(MainLoop *self, int x, int y,
                             int surface_w, int surface_h);
/* Hunt 7: modal keyboard (Win16 DialogBox chrome, reconstructed
 * like the modal box itself): Tab/Left/Right cycle the focused
 * button, Enter/Space activate it, Escape cancels when a
 * cancel button exists (ignored otherwise, as MessageBox).  Returns
 * true when the key was consumed by the modal. */
bool MainLoop_on_modal_key(MainLoop *self, int vk);
bool MainLoop_on_modal_key_ex(MainLoop *self, int vk, bool shift);
/* Hunt 7: help-viewer keyboard (reconstructed WinHelp chrome):
 * Escape closes, Up/Down scroll a line, PageUp/PageDown a page.
 * Returns true when consumed (viewer open). */
bool MainLoop_on_help_key(MainLoop *self, int vk);
bool MainLoop_on_panel_key(MainLoop *self, int vk);
bool MainLoop_on_census_release(MainLoop *self, int x, int y);
bool MainLoop_on_help_click(MainLoop *self, int x, int y,
                            const ResolvedFont *font);
/* Draw the open modal over fb; false when none is open.
 * Session 24: readable title/body/button labels.  The _ex form
 * resolves user-data strings (WINGALF type-10) and fonts from
 * ctx; the plain form uses authored fallback text + embedded
 * font, so the dialog is never placeholder bars. */
bool MainLoop_draw_modal(MainLoop *self, Framebuffer *fb);
bool MainLoop_draw_modal_ex(MainLoop *self, Framebuffer *fb,
                            DrawContext *ctx);
/* Session 15 help viewer: load .HLP bytes, open contents or a
 * context id (HELP_CONTENTS / HELP_CONTEXT), scroll, close,
 * draw overlay box with real readable text lines (session 24;
 * formerly one bar per line). */
bool MainLoop_load_help(MainLoop *self, SlConstByteSpan hlp_bytes);
bool MainLoop_open_help_contents(MainLoop *self);
bool MainLoop_open_help_context(MainLoop *self, uint32_t context_id);
void MainLoop_scroll_help(MainLoop *self, int delta_lines);
void MainLoop_close_help(MainLoop *self);
bool MainLoop_help_open(const MainLoop *self);
/* Session 30 item 3: execute one macro text through the
 * viewer's safe verb subset (SetFooter/SetTab/JumpID/
 * PopupID/DoSearch/DoIndex/DoContents/Credits/DoPrint/
 * DefineBookmark/KeyJump/menu+button declarations/
 * SaveMark/IfThen).  Unknown or malformed macros are
 * counted in help_nav.macro_rejected and return false;
 * macro text is never executed as code. */
bool MainLoop_help_exec_macro(MainLoop *self, const char *text);
bool MainLoop_draw_help(MainLoop *self, Framebuffer *fb);
/* Session 28 item 4: _DoHelpText type-10 popup (see help_text
 * field).  show_help_text opens it; any key/click dismisses
 * (original: until mouse release).  Draw resolves the record
 * text from ctx's archive. */
void MainLoop_show_help_text(MainLoop *self, int code);
bool MainLoop_help_text_open(const MainLoop *self);
bool MainLoop_dismiss_help_text(MainLoop *self);
bool MainLoop_draw_help_text(MainLoop *self, Framebuffer *fb,
                             DrawContext *ctx);
bool MainLoop_draw_help_ex(MainLoop *self, Framebuffer *fb,
                           DrawContext *ctx);

#endif /* SIMLIFE_MAIN_LOOP_H */
