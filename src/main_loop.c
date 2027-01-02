/* See main_loop.h for provenance.  Session-8 partial work converted
 * as-is; behaviour identical to the C++ header.  Session 13:
 * audio delegates to the embedded SoundMain (sound_main.h). */
#include "main_loop.h"

/* Session 15 modal plans.  dialog_render.h's span-based
 * history_message_present helper clashes with daily.h's
 * BioGameState one (both pre-existing); rename on include. */
#define history_message_present dialog_history_message_present
#include "dialog_render.h"
#include "dump.h"
#include "engine_loops.h"
#undef history_message_present

#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* loop.player must alias loop.sound.player (see main_loop.h). */
_Static_assert(offsetof(SoundMain, player) == 0,
               "SoundMain.player must be the first member");

void MainLoopHooks_init(MainLoopHooks *self) {
    memset(self, 0, sizeof *self);
}
void MainLoopStats_init(MainLoopStats *self) {
    memset(self, 0, sizeof *self);
    self->current_song = -1;
}

static void main_loop_log(MainLoop *self, const char *text) {
    if (self->hooks.log.fn) self->hooks.log.fn(self->hooks.log.ctx, text);
}
static void main_loop_open_window(MainLoop *self, int window_id);
static void main_loop_panel_redraw_flag(MainLoop *self,
                                        MainPanel panel,
                                        int16_t value);
static void main_loop_help(MainLoop *self, int topic);
static void main_loop_input_help_topic(void *ctx, int topic);
static void main_loop_genome_apply_gauge(MainLoop *self, int idx,
                                         int value);
static int main_loop_lab_gauge_value(RectI rect, int px, int py);
static void main_loop_close_window(MainLoop *self, int window_id);
static void main_loop_on_menu_event(MainLoop *self, const MenuEvent *ev);
static void main_loop_census_tutor(void *ctx, int tutor_id, int arg);
static void main_loop_census_show_message(void *ctx, int32_t value,
                                          int ptr);
/* Session 15 helpers (defined with the panel/modal code below). */
static bool main_loop_lab_resolve(MainLoop *self, uint8_t **proto,
                                  uint8_t **inner);
static void main_loop_lab_save_gauges(MainLoop *self);
static void main_loop_lab_edited(MainLoop *self);
static bool main_loop_lab_apply_picture(MainLoop *self);
static bool main_loop_lab_execute_pop_proto(MainLoop *self,
                                            bool pop_to_proto);
static bool main_loop_modal_present(MainLoop *self, int kind, int code,
                                    int news_index, int news_event,
                                    int style, int pending);
static bool main_loop_modal_present_text(MainLoop *self, int kind,
                                         int code, int news_index,
                                         int news_event, int style,
                                         int pending, int text_table,
                                         int text_ptr);
/* Session 30 item 1: Build World OK sequence (defined with
 * the dialog panels below; dismiss_modal drives it). */
static void main_loop_build_save_stage(MainLoop *self);
static void main_loop_build_confirm_stage(MainLoop *self);
static void main_loop_build_do(MainLoop *self);
static void main_loop_build_cancel(MainLoop *self);
static void main_loop_dialog_action(MainLoop *self, int action,
                                    int a, int b);

/* --- Panels (session 10) ---------------------------------------- */
const char *MainPanel_name(MainPanel panel) {
    switch (panel) {
        case MainPanel_BioLab: return "biolab";
        case MainPanel_SpeciesLab: return "species";
        case MainPanel_ClimateLab: return "climate";
        case MainPanel_CensusGraph: return "census";
        case MainPanel_CensusDiversity: return "diversity";
        case MainPanel_CensusEvaluation: return "evaluation";
        case MainPanel_CensusGenePool: return "genepool";
        case MainPanel_CensusAttractor: return "attractor";
        case MainPanel_CensusMortality: return "mortality";
        case MainPanel_CensusPopulation: return "population";
        case MainPanel_CensusFoodWeb: return "foodweb";
        case MainPanel_CensusHistory: return "history";
        case MainPanel_Populate: return "populate";
        case MainPanel_WorldDesign: return "world";
        case MainPanel_Physics: return "physics";
        case MainPanel_AnimalGenome: return "animalgenome";
        case MainPanel_PlantGenome: return "plantgenome";
        case MainPanel_WorldOptions: return "worldoptions";
        case MainPanel_PhenotypeAnimal: return "phenotype";
        case MainPanel_PhenotypePlant: return "plantphenotype";
        case MainPanel_VariablesAnimal: return "variables";
        case MainPanel_VariablesPlant: return "plantvariables";
        case MainPanel_GeneOrder: return "geneorder";
        case MainPanel_Speciate: return "speciate";
        case MainPanel_Fund: return "fund";
        case MainPanel_Rodney: return "rodney";
        case MainPanel_None: return "none";
    }
    return "none";
}
UiWindowKind MainPanel_window_kind(MainPanel panel) {
    switch (panel) {
        case MainPanel_BioLab: return UiWindowKind_BiologyLab;
        case MainPanel_SpeciesLab: return UiWindowKind_SpeciesLab;
        case MainPanel_ClimateLab: return UiWindowKind_ClimateLab;
        case MainPanel_CensusGraph: return UiWindowKind_CensusGraph;
        case MainPanel_CensusDiversity:
            return UiWindowKind_CensusDiversity;
        case MainPanel_CensusEvaluation:
            return UiWindowKind_Evaluation;
        case MainPanel_CensusGenePool:
            return UiWindowKind_CensusGenePool;
        case MainPanel_CensusAttractor:
            return UiWindowKind_CensusAttractor;
        case MainPanel_CensusMortality:
            return UiWindowKind_CensusMortality;
        case MainPanel_CensusPopulation:
            return UiWindowKind_CensusPopulation;
        case MainPanel_CensusFoodWeb:
            return UiWindowKind_CensusFoodWeb;
        case MainPanel_CensusHistory:
            return UiWindowKind_CensusHistory;
        case MainPanel_Populate: return UiWindowKind_Populate;
        case MainPanel_WorldDesign: return UiWindowKind_WorldDesign;
        case MainPanel_Physics: return UiWindowKind_Physics;
        case MainPanel_AnimalGenome: return UiWindowKind_AnimalGenome;
        case MainPanel_PlantGenome: return UiWindowKind_PlantGenome;
        case MainPanel_WorldOptions:
            return UiWindowKind_WorldBuildingOptions;
        case MainPanel_PhenotypeAnimal:
            return UiWindowKind_PhenotypeAnimal;
        case MainPanel_PhenotypePlant:
            return UiWindowKind_PhenotypePlant;
        case MainPanel_VariablesAnimal:
            return UiWindowKind_ShowVariables;
        case MainPanel_VariablesPlant:
            return UiWindowKind_ShowPVariables;
        case MainPanel_GeneOrder: return UiWindowKind_GeneOrder;
        case MainPanel_Speciate: return UiWindowKind_Speciate;
        case MainPanel_Fund: return UiWindowKind_Fund;
        case MainPanel_Rodney: return UiWindowKind_Rodney;
        case MainPanel_None: return UiWindowKind_Edit;
    }
    return UiWindowKind_Edit;
}
int MainPanel_window_id(MainPanel panel) {
    if (panel == MainPanel_None) return -1;
    return window_id(MainPanel_window_kind(panel));
}
MainPanel MainPanel_from_window_kind(UiWindowKind kind) {
    switch (kind) {
        case UiWindowKind_BiologyLab: return MainPanel_BioLab;
        case UiWindowKind_SpeciesLab: return MainPanel_SpeciesLab;
        case UiWindowKind_ClimateLab: return MainPanel_ClimateLab;
        case UiWindowKind_CensusGraph: return MainPanel_CensusGraph;
        case UiWindowKind_CensusDiversity:
            return MainPanel_CensusDiversity;
        case UiWindowKind_Evaluation:
            return MainPanel_CensusEvaluation;
        case UiWindowKind_CensusGenePool:
            return MainPanel_CensusGenePool;
        case UiWindowKind_CensusAttractor:
            return MainPanel_CensusAttractor;
        case UiWindowKind_CensusMortality:
            return MainPanel_CensusMortality;
        case UiWindowKind_CensusPopulation:
            return MainPanel_CensusPopulation;
        case UiWindowKind_CensusFoodWeb:
            return MainPanel_CensusFoodWeb;
        case UiWindowKind_CensusHistory:
            return MainPanel_CensusHistory;
        case UiWindowKind_Populate: return MainPanel_Populate;
        case UiWindowKind_WorldDesign: return MainPanel_WorldDesign;
        case UiWindowKind_Physics: return MainPanel_Physics;
        case UiWindowKind_AnimalGenome: return MainPanel_AnimalGenome;
        case UiWindowKind_PlantGenome: return MainPanel_PlantGenome;
        case UiWindowKind_WorldBuildingOptions:
            return MainPanel_WorldOptions;
        case UiWindowKind_PhenotypeAnimal:
            return MainPanel_PhenotypeAnimal;
        case UiWindowKind_PhenotypePlant:
            return MainPanel_PhenotypePlant;
        case UiWindowKind_ShowVariables:
            return MainPanel_VariablesAnimal;
        case UiWindowKind_ShowPVariables:
            return MainPanel_VariablesPlant;
        case UiWindowKind_GeneOrder: return MainPanel_GeneOrder;
        case UiWindowKind_Speciate: return MainPanel_Speciate;
        case UiWindowKind_Fund: return MainPanel_Fund;
        case UiWindowKind_Rodney: return MainPanel_Rodney;
        default: return MainPanel_None;
    }
}
bool MainPanel_census_kind(MainPanel panel, CensusWindowKind *out) {
    CensusWindowKind kind;
    switch (panel) {
        case MainPanel_CensusGraph: kind = CensusWindow_Graph; break;
        case MainPanel_CensusDiversity:
            kind = CensusWindow_Diversity; break;
        case MainPanel_CensusEvaluation:
            kind = CensusWindow_Evaluation; break;
        case MainPanel_CensusGenePool:
            kind = CensusWindow_GenePool; break;
        case MainPanel_CensusAttractor:
            kind = CensusWindow_Attractor; break;
        case MainPanel_CensusMortality:
            kind = CensusWindow_Mortality; break;
        case MainPanel_CensusPopulation:
            kind = CensusWindow_Population; break;
        case MainPanel_CensusFoodWeb:
            kind = CensusWindow_FoodWeb; break;
        case MainPanel_CensusHistory:
            kind = CensusWindow_History; break;
        default: return false;
    }
    if (out) *out = kind;
    return true;
}
MainPanel MainPanel_from_census_kind(CensusWindowKind kind) {
    switch (kind) {
        case CensusWindow_Graph: return MainPanel_CensusGraph;
        case CensusWindow_Diversity: return MainPanel_CensusDiversity;
        case CensusWindow_Evaluation:
            return MainPanel_CensusEvaluation;
        case CensusWindow_GenePool: return MainPanel_CensusGenePool;
        case CensusWindow_Attractor:
            return MainPanel_CensusAttractor;
        case CensusWindow_Mortality:
            return MainPanel_CensusMortality;
        case CensusWindow_Population:
            return MainPanel_CensusPopulation;
        case CensusWindow_FoodWeb: return MainPanel_CensusFoodWeb;
        case CensusWindow_History: return MainPanel_CensusHistory;
        default: return MainPanel_None;
    }
}
void MainPanelState_init(MainPanelState *self) {
    memset(self, 0, sizeof *self);
    self->active = MainPanel_None;
    BioLabState_init(&self->bio);
    SpeciesLabEditor_init(&self->lab_editor);
    MainLoopSpeciesLabHooks_init(&self->lab_hooks);
    self->census_animal_mode = true;
    CensusProcState_init(&self->census_state, NULL);
    CensusPopupState_init(&self->value_popup);
    self->value_popup_field = -1;
    self->pref_popup_tile = -1;
    CensusProcHooks_init(&self->census_hooks);
    CensusProcResult_init(&self->last_census_result);
    CensusOverlayData_init(&self->census_data);
    PanelStats_init(&self->last_draw_stats);
    self->last_click_action = PanelAction_None;
    self->lab_icon_choice = -1;
    self->populate_mode = 9;
    self->populate_count = 1;
    /* Session 56: placement defaults to land, matching
     * _InitSim gPopulatePlacement=18 (0x12).  It was 0 until
     * a Where button was clicked, so no button drew selected
     * and Make It So placed anywhere instead of on land. */
    self->populate_placement = 0x12;
    self->rod_max_iter = 128;
    self->rod_run_max = 128;
    self->rod_xmin = -20000; self->rod_xmax = 5000;
    self->rod_ymin = -12500; self->rod_ymax = 12500;
}

/* --- Tutor hook forwarding (ctx = MainLoop) ---------------------- */
static void main_loop_tutor_pop_up(void *ctx, const TutorState *state) {
    MainLoop *self = (MainLoop *)ctx;
    ++self->stats.tutor_messages;
    self->stats.last_tutor_msg = state->curr_msg;
    if (self->hooks.tutor_message.fn)
        self->hooks.tutor_message.fn(self->hooks.tutor_message.ctx, state);
}
static void main_loop_tutor_general_dialog(void *ctx) {
    main_loop_log((MainLoop *)ctx, "tutor general dialog (rendering hook)");
}
static void main_loop_tutor_do_command(void *ctx, int id) {
    MainLoop_do_command((MainLoop *)ctx, id);
}
static void main_loop_tutor_init_menu(void *ctx, int menu_id) {
    MainLoop_install_menu_bar((MainLoop *)ctx, menu_id);
}
static void main_loop_tutor_print_menu_bar(void *ctx) {
    MainLoop_refresh_menu_marks((MainLoop *)ctx);
}
static void main_loop_tutor_close_window(void *ctx, int window_id) {
    MainLoop *self = (MainLoop *)ctx;
    /* Session 28 journey fuzz: _SetupTutorial closes the lab
     * windows (0xc00/0xd00/0xe00/0xf00/0x1300...).  If one is the
     * foreground panel, close the panel properly (flags, gauges,
     * input kind); pre-fix panel.active stayed set with its
     * window unregistered, so the panel kept drawing/routing
     * while is_window_open said closed. */
    if (self->panel.active != MainPanel_None &&
        MainPanel_window_id(self->panel.active) == window_id) {
        MainLoop_close_panel(self);
        return;
    }
    main_loop_close_window(self, window_id);
}
static void main_loop_tutor_init_common(void *ctx) {
    main_loop_log((MainLoop *)ctx, "tutor _InitSomeCommonStuff (hook)");
}
static bool main_loop_tutor_can_play_pcm(void *ctx) {
    MainLoop *self = (MainLoop *)ctx;
    return PcmSink_sample_rate(self->sink) > 0;
}
static bool main_loop_tutor_is_window_active(void *ctx, int window_id) {
    return MainLoop_is_window_open((const MainLoop *)ctx, window_id);
}
static void main_loop_tutor_menu_b(void *ctx) {
    main_loop_log((MainLoop *)ctx, "tutor menu 'b' window (backend hook)");
}


/* --- Sound (session 13) ------------------------------------------ */
void MainLoop_sound_sync_from_sim(MainLoop *self) {
    self->sound.config.music_on = self->sim->gMusicOn != 0;
    self->sound.config.animal_sound_on = self->sim->gAnimalSoundOn != 0;
    self->sound.config.other_sound_on = self->sim->gSoundOn != 0;
}
static void main_loop_sound_write_flags_to_sim(MainLoop *self) {
    self->sim->gMusicOn = self->sound.config.music_on ? 1 : 0;
    self->sim->gAnimalSoundOn = self->sound.config.animal_sound_on ? 1 : 0;
    self->sim->gSoundOn = self->sound.config.other_sound_on ? 1 : 0;
}
void MainLoop_sound_sync_stats(MainLoop *self) {
    const SoundMainStats *st = &self->sound.stats;
    self->stats.sfx_played = st->sfx_played;
    self->stats.sfx_dropped = st->sfx_dropped_gate +
                              st->sfx_dropped_limiter +
                              st->sfx_dropped_payload;
    self->stats.songs_started = st->songs_started;
    self->stats.songs_dropped = st->songs_dropped;
    self->stats.current_song = st->current_song;
    self->stats.audio_frames_written = st->frames_written;
}
/* SoundMainHooks adapters over MainLoopHooks (ctx = MainLoop). */
static bool main_loop_sound_load_song(void *ctx, int song_index,
                                      SlBytes *out) {
    MainLoop *self = (MainLoop *)ctx;
    if (!self->hooks.load_song_smf.fn) return false;
    return self->hooks.load_song_smf.fn(self->hooks.load_song_smf.ctx,
                                        song_index, out);
}
static bool main_loop_sound_load_sfx(void *ctx, int wingalf_index,
                                     SlBytes *out_payload,
                                     int *out_type) {
    MainLoop *self = (MainLoop *)ctx;
    if (!self->hooks.load_sfx_payload.fn) return false;
    return self->hooks.load_sfx_payload.fn(
        self->hooks.load_sfx_payload.ctx, wingalf_index, out_payload,
        out_type);
}
static void main_loop_sound_beep(void *ctx) {
    MainLoop *self = (MainLoop *)ctx;
    if (self->hooks.beep.fn) self->hooks.beep.fn(self->hooks.beep.ctx);
}
/* _DoCommandB sound toggles via SoundMain (5:0xe82b/0xe83a/0xe84c
 * music; animal/other same driver/capability shape).  driver_ok =
 * a sink with a sample rate is present; can_play_pcm/fm = true
 * for the port's SDL/Wav/Null sinks (session12_sound.md section
 * 6; device-capability plumbing is a coordinator decision).
 * Refused toggles (-1) leave flags unchanged; the original shows
 * a text record, here it is logged.  Handled either way. */
static bool main_loop_sound_toggle(MainLoop *self, int id) {
    const bool driver_ok =
        self->sink && PcmSink_sample_rate(self->sink) > 0;
    int result;
    MainLoop_sound_sync_from_sim(self);
    switch (id) {
        case 0x7d7:
            result = SoundMain_toggle_animal_sound(&self->sound,
                                                   driver_ok, true);
            break;
        case 0x801:
            result = SoundMain_toggle_other_sound(&self->sound,
                                                  driver_ok, true);
            break;
        default: /* 0x7d8 music; title restart iff _gOptionKey */
            result = SoundMain_toggle_music(
                &self->sound, driver_ok, true,
                self->sim->gOptionKey != 0);
            break;
    }
    if (result < 0)
        main_loop_log(self, "sound toggle refused (no audio driver)");
    main_loop_sound_write_flags_to_sim(self);
    MainLoop_sound_sync_stats(self);
    return true;
}

void MainLoop_init(MainLoop *self, SimState *sim, PcmSink *sink,
                   const MainLoopHooks *hooks) {
    self->sim = sim;
    self->sink = sink;
    if (hooks) {
        self->hooks = *hooks;
    if (!self->hooks.help_topic.fn) {
        self->hooks.help_topic.fn = main_loop_input_help_topic;
        self->hooks.help_topic.ctx = self;
    }
    } else {
        MainLoopHooks_init(&self->hooks);
    }
    {
        SoundMainHooks sound_hooks;
        SoundMainConfig sound_config;
        SoundMainHooks_init(&sound_hooks);
        sound_hooks.load_song_smf.fn = main_loop_sound_load_song;
        sound_hooks.load_song_smf.ctx = self;
        sound_hooks.load_sfx_payload.fn = main_loop_sound_load_sfx;
        sound_hooks.load_sfx_payload.ctx = self;
        sound_hooks.beep.fn = main_loop_sound_beep;
        sound_hooks.beep.ctx = self;
        SoundMainConfig_init(&sound_config);
        /* Sim flags as they stand at init (main.c applies CFG/
         * profile to sim before MainLoop_init); delegates re-sync
         * on every call, so later sim writes win. */
        sound_config.music_on = sim->gMusicOn != 0;
        sound_config.animal_sound_on = sim->gAnimalSoundOn != 0;
        sound_config.other_sound_on = sim->gSoundOn != 0;
        SoundMain_init(&self->sound, sink, &sound_hooks, &sound_config);
    }
    TutorHooks tutor_hooks;
    TutorHooks_init(&tutor_hooks);
    tutor_hooks.pop_up_help_win.fn = main_loop_tutor_pop_up;
    tutor_hooks.pop_up_help_win.ctx = self;
    tutor_hooks.show_general_dialog.fn = main_loop_tutor_general_dialog;
    tutor_hooks.show_general_dialog.ctx = self;
    tutor_hooks.do_command.fn = main_loop_tutor_do_command;
    tutor_hooks.do_command.ctx = self;
    tutor_hooks.init_menu.fn = main_loop_tutor_init_menu;
    tutor_hooks.init_menu.ctx = self;
    tutor_hooks.print_menu_bar.fn = main_loop_tutor_print_menu_bar;
    tutor_hooks.print_menu_bar.ctx = self;
    tutor_hooks.close_window.fn = main_loop_tutor_close_window;
    tutor_hooks.close_window.ctx = self;
    tutor_hooks.init_common_stuff.fn = main_loop_tutor_init_common;
    tutor_hooks.init_common_stuff.ctx = self;
    tutor_hooks.can_play_pcm.fn = main_loop_tutor_can_play_pcm;
    tutor_hooks.can_play_pcm.ctx = self;
    tutor_hooks.is_window_active.fn = main_loop_tutor_is_window_active;
    tutor_hooks.is_window_active.ctx = self;
    tutor_hooks.tutor_menu_b_window.fn = main_loop_tutor_menu_b;
    tutor_hooks.tutor_menu_b_window.ctx = self;
    Tutor_init(&self->tutor, &tutor_hooks);
    self->input = NULL;
    self->menu_bar.has = false;
    MenuBar_init(&self->menu_bar.value);
    self->menu_bar_id = -1;
    MenuState_init(&self->menu_state);
    MenuUi_init(&self->menu_ui);
    self->accel_handle = 0;
    SL_VEC_INIT(self->open_windows);
    MainPanelState_init(&self->panel);
    self->edit_mode = false;
    self->species_popup_open = false;
    self->panel.census_hooks.tutor.fn = main_loop_census_tutor;
    self->panel.census_hooks.tutor.ctx = self;
    self->panel.census_hooks.show_message.fn =
        main_loop_census_show_message;
    self->panel.census_hooks.show_message.ctx = self;
    self->panel.census_state.sim = sim;
    memset(&self->modal, 0, sizeof self->modal);
    self->modal.news_index = self->modal.news_event = -1;
    self->sim_stop_depth = 0;
    self->timer_period_ms = 34;
    self->app_active = true;
    self->update_all_wind = false;
    self->clock_ms = 0;
    self->last_dawdle_tick = 0;
    WinHelpDocument_init(&self->help_doc);
    WinHelpView_init(&self->help_view);
    self->help_loaded = false;
    MainLoopStats_init(&self->stats);
}

void MainLoop_free(MainLoop *self) {
    SoundMain_free(&self->sound);
    Tutor_free(&self->tutor);
    MenuBar_free(&self->menu_bar.value);
    self->menu_bar.has = false;
    MenuState_free(&self->menu_state);
    MenuUi_free(&self->menu_ui);
    self->accel_handle = 0;
    SL_VEC_FREE(self->open_windows);
    MainPanelState_init(&self->panel);
    memset(&self->modal, 0, sizeof self->modal);
    self->modal.news_index = self->modal.news_event = -1;
    self->sim_stop_depth = 0;
    self->timer_period_ms = 34;
    self->sim = NULL;
    self->sink = NULL;
    self->input = NULL;
    WinHelpView_free(&self->help_view);
    WinHelpDocument_free(&self->help_doc);
    self->help_loaded = false;
    MainLoopHooks_init(&self->hooks);
    self->menu_bar_id = -1;
    self->update_all_wind = false;
    self->clock_ms = 0;
    self->last_dawdle_tick = 0;
    MainLoopStats_init(&self->stats);
}

/* --- Input hook forwarding (ctx = MainLoop) ---------------------- */
static void main_loop_input_menu_action(void *ctx, const MenuEvent *ev) {
    main_loop_on_menu_event((MainLoop *)ctx, ev);
}
static int main_loop_input_submenu_word(void *ctx, int command) {
    MainLoop *self = (MainLoop *)ctx;
    return self->menu_bar.has
               ? MenuBar_submenu_word_for_command(&self->menu_bar.value,
                                                  command)
               : 0;
}
static void main_loop_input_begin_song(void *ctx, int raw_code) {
    /* 0xfdac next-song (MAINWNDPROC 11:0xdb1e): the input handler
     * passes its mirrored raw SZ code; SoundMain.cycle_code is
     * authoritative and advances with skip-0x2afe/wrap inside
     * SoundMain_cycle_next_song, so the argument is not used. */
    (void)raw_code;
    MainLoop_cycle_next_song((MainLoop *)ctx);
}
static void main_loop_input_quit(void *ctx) {
    MainLoop *self = (MainLoop *)ctx;
    if (self->hooks.quit.fn) self->hooks.quit.fn(self->hooks.quit.ctx);
}
static void main_loop_input_help_topic(void *ctx, int topic) {
    /* Hunt 7: F1 (topic -1) = WinHelp HELP_CONTENTS
     * (_HelpKeyDown 11:0xb22a command 3); other topics are
     * HELP_CONTEXT ids (_DoEvent 11:0xade8 help arm, menu-help
     * transform in _ProcMenuHelp 11:0xbf90 unlifted).  No-ops
     * when no .HLP is loaded, as before. */
    MainLoop *self = (MainLoop *)ctx;
    if (topic < 0)
        MainLoop_open_help_contents(self);
    else
        MainLoop_open_help_context(self, (uint32_t)topic);
}
static void main_loop_census_tutor(void *ctx, int tutor_id, int arg) {
    MainLoop_tutor_response((MainLoop *)ctx, tutor_id,
                            (uint32_t)arg);
}
/* Session 50: Evaluation picture clicks called _ShowMessage
 * into an unset hook, so every picture was a dead click
 * despite the "Click on pictures" hint.  Present it as the
 * OK-only general modal _ShowMessage uses.  Session 55: the
 * proven composition is _ShowMessage(table-1020 ptr41,
 * itoa(value), group ptr25..40/43, empty string) at
 * 10:0xe197; the group ptr rides in modal text_ptr. */
static void main_loop_census_show_message(void *ctx, int32_t value,
                                          int ptr) {
    main_loop_modal_present_text((MainLoop *)ctx,
                                 MainModal_General, (int)value,
                                 -1, -1, 0x40,
                                 MainModalPending_EvalMessage,
                                 1020, ptr);
}
static bool main_loop_ribbon_event(MainLoop *self, const UiEvent *ev);
static void main_loop_input_ui_event(void *ctx, const UiEvent *ev) {
    MainLoop *self = (MainLoop *)ctx;
    /* Hunt 7: ribbon events (_ProcRibbonEvent 5:0x4a62) were
     * dropped unless a panel was open, so the window-open and
     * animal/plant toggle objects -- including the 0x4b5
     * tutorial producer -- were unreachable by mouse or by
     * arrows+Space.  Route them first; panel events follow. */
    if (main_loop_ribbon_event(self, ev)) return;
    MainLoop_on_panel_event(self, ev);
}

void MainLoop_make_input_hooks(MainLoop *self, InputHooks *out) {
    InputHooks_init(out);
    out->menu_action.fn = main_loop_input_menu_action;
    out->menu_action.ctx = self;
    out->submenu_word.fn = main_loop_input_submenu_word;
    out->submenu_word.ctx = self;
    out->begin_song.fn = main_loop_input_begin_song;
    out->begin_song.ctx = self;
    out->quit.fn = main_loop_input_quit;
    out->quit.ctx = self;
    out->ui_event.fn = main_loop_input_ui_event;
    out->ui_event.ctx = self;
    out->help_topic.fn = main_loop_input_help_topic;
    out->help_topic.ctx = self;
}

bool MainLoop_install_menu_bar(MainLoop *self, int menu_id) {
    if (!self->hooks.load_menu_bar.fn) return false;
    MenuBar bar;
    MenuBar_init(&bar);
    const bool loaded =
        self->hooks.load_menu_bar.fn(self->hooks.load_menu_bar.ctx, menu_id,
                                     &bar);
    if (!loaded || !bar.ok) {
        char msg[96];
        snprintf(msg, sizeof msg, "menu bar %d unavailable; keeping current",
                 menu_id);
        main_loop_log(self, msg);
        MenuBar_free(&bar);
        return false;
    }
    MainLoop_set_menu_bar(self, &bar, menu_id);
    return true;
}

void MainLoop_set_menu_bar(MainLoop *self, MenuBar *bar, int menu_id) {
    MenuBar_free(&self->menu_bar.value);
    self->menu_bar.value = *bar;
    self->menu_bar.has = true;
    MenuBar_init(bar);
    self->menu_bar_id = menu_id;
    MenuUi_reset(&self->menu_ui);
    MenuState_clear(&self->menu_state);
    MainLoop_refresh_menu_marks(self);
}

long MainLoop_dispatch_command(MainLoop *self, int command) {
    ++self->stats.menu_commands;
    if (self->modal.open) { /* DialogBox disables the owner */
        ++self->modal.blocked_inputs;
        return 0;
    }
    if (!self->input) return 0;
    Win16Msg msg;
    Win16Msg_init(&msg);
    msg.message = kWmCommand;
    msg.w_param = (Word)command;
    Win16InputAction action;
    Win16InputAction_init(&action);
    action.message = kWmCommand;
    action.command = (Word)command;
    const int hi = command & 0xff00;
    const int lo = command & 0xff;
    if (hi == 0xf900) {
        action.kind = Win16InputActionKind_CommandOther;
    } else if (hi == 0xfd00 && (lo & 0xf0) == 0xa0) {
        action.kind = Win16InputActionKind_CommandWindow;
    } else if (hi == 0xfd00 || hi == 0xf800) {
        action.kind = Win16InputActionKind_CommandMenu;
    } else {
        action.kind = Win16InputActionKind_CommandOther;
    }
    return (long)GameInputHandler_handle(self->input, &msg, &action);
}

/* --- Session 18 menu-bar UI + accelerators ---------------------- */
static MenuUiPopupHook main_loop_popup_hook(MainLoop *self) {
    MenuUiPopupHook hook;
    hook.fn = self->hooks.load_popup.fn;
    hook.ctx = self->hooks.load_popup.ctx;
    return hook;
}
bool MainLoop_on_menu_key(MainLoop *self, int vk, bool alt,
                          bool ctrl, bool shift) {
    if (self->modal.open || !self->menu_bar.has) return false;
    if (shim_help_mode()) return false; /* help mode: no menu exec */
    int command = 0;
    const bool consumed = MenuUi_on_key(
        &self->menu_ui, &self->menu_bar.value, &self->menu_state,
        main_loop_popup_hook(self), vk, alt, ctrl, shift, &command);
    if (command != 0) MainLoop_dispatch_command(self, command);
    return consumed;
}
bool MainLoop_on_menu_mouse(MainLoop *self, const ResolvedFont *font,
                            int kind, int x, int y, int surface_w,
                            int surface_h) {
    if (self->modal.open || !self->menu_bar.has) return false;
    if (shim_help_mode() && kind == 1) {
        shim_set_help_mode(false);
        main_loop_help(self, 0x2e7);
        return true;
    }
    int command = 0;
    const bool consumed = MenuUi_on_mouse(
        &self->menu_ui, &self->menu_bar.value, &self->menu_state,
        main_loop_popup_hook(self), font, kind, x, y, surface_w,
        surface_h, &command);
    if (command != 0) MainLoop_dispatch_command(self, command);
    return consumed;
}
void MainLoop_close_menu(MainLoop *self) {
    MenuUi_reset(&self->menu_ui);
}
bool MainLoop_open_menu_dropdown(MainLoop *self, int menu, int item) {
    if (self->modal.open || !self->menu_bar.has) return false;
    return MenuUi_open_dropdown(&self->menu_ui,
                                &self->menu_bar.value,
                                &self->menu_state,
                                main_loop_popup_hook(self), menu,
                                item);
}
bool MainLoop_draw_menu(MainLoop *self, Framebuffer *fb,
                        DrawContext *ctx) {
    if (!self->menu_bar.has) return false;
    return MenuUi_draw(&self->menu_ui, &self->menu_bar.value,
                       &self->menu_state, fb, ctx);
}
bool MainLoop_translate_accelerator(MainLoop *self, int message,
                                    int vk) {
    if (self->accel_handle == 0 || self->modal.open) return false;
    Win16Msg msg;
    Win16Msg_init(&msg);
    msg.message = (Word)message;
    msg.w_param = (Word)vk;
    if (!Win16_TranslateAccelerator(0, (Haccel)self->accel_handle,
                                    &msg))
        return false;
    /* Drain the posted WM_COMMAND(s) and dispatch them through
     * the same handler a menu activation uses.  The peek is
     * filtered to WM_COMMAND so other queued messages (timers
     * etc.) stay for their owners. */
    for (;;) {
        Win16Msg queued;
        Win16Msg_init(&queued);
        if (!Win16_PeekMessage(&queued, 0, kWmCommand, kWmCommand,
                               1 /* PM_REMOVE */))
            break;
        MainLoop_dispatch_command(self, queued.w_param);
    }
    return true;
}

static bool main_loop_toggle_flag(int16_t *flag) {
    *flag = *flag == 0 ? 1 : 0;
    return *flag != 0;
}
/* Disaster toggle: flip the exact flag, report the body. */
static bool main_loop_disaster_toggle(MainLoop *self, int id, int16_t *flag) {
    const bool on = main_loop_toggle_flag(flag);
    /* _gPlagueOrSTDInProgress (0xb964) is derived in both the
     * plague and STD cases of _DoCommandB. */
    if (id == 0x888 || id == 0x7f4) {
        self->sim->gPlagueOrSTDInProgress =
            (self->sim->gPlagueInProgress != 0 ||
             self->sim->gSTDInProgress != 0)
                ? 1
                : 0;
    }
    if (self->hooks.disaster_body.fn)
        self->hooks.disaster_body.fn(self->hooks.disaster_body.ctx, id, on);
    return true;
}

static bool main_loop_do_command_inner(MainLoop *self, int id) {
    if (id >= 0 && id <= 4) {
        /* _DoCommandB speed set. */
        if (!self->input) return false;
        GameInputState *st = &self->input->state;
        if (st->sim_speed == 0 && id == 0) {
            st->sim_speed = st->saved_sim_speed;
        } else {
            st->sim_speed = (int16_t)id;
            if (id != 0) st->saved_sim_speed = st->sim_speed;
        }
        return true;
    }
    switch (id) {
        case 0x7d2: /* auto-speciate (not during tutorial) */
            if (self->tutor.state.curr_msg != 0) return false;
            main_loop_toggle_flag(&self->sim->gAutoSpeciateOn);
            return true;
        case 0x7d7: /* animal sound on/off */
            return main_loop_sound_toggle(self, id);
        case 0x7d8: /* music on/off */
            return main_loop_sound_toggle(self, id);
        case 0x7d9:
            main_loop_toggle_flag(&self->sim->gAutoscrollOn);
            return true;
        case 0x7da:
            main_loop_toggle_flag(&self->sim->gMessagesOn);
            return true;
        case 0x7ef:
            main_loop_toggle_flag(&self->sim->gFollowSelectedOn);
            return true;
        case 0x801: /* other sound on/off */
            return main_loop_sound_toggle(self, id);
        case 0x86d: /* all-stats flag (storage alloc/clear hook) */
            main_loop_toggle_flag(&self->sim->gAllStatsOn);
            main_loop_log(self, "all-stats toggled (stat storage hook)");
            return true;
        case 0x871: /* update-all-windows toggle */
            self->update_all_wind = !self->update_all_wind;
            return true;
        case 0x7fc: case 0x7fd: case 0x7fe: case 0x7ff:
        case 0x842: { /* difficulty */
            if (self->sim->gDifficultyLevel == id) return true;
            self->sim->gDifficultyLevel = (int16_t)id;
            set_difficulty(self->sim, NULL);
            make_physics_consistent(self->sim, NULL);
            if (id == 0x7ff) MainLoop_tutor_response(self, 0x543, 400);
            return true;
        }
        /* Disasters menu (_DoCommandB exact flags). */
        case 0x888:
            return main_loop_disaster_toggle(self, id,
                                             &self->sim->gPlagueInProgress);
        case 0x7f4:
            return main_loop_disaster_toggle(self, id,
                                             &self->sim->gSTDInProgress);
        case 0x884:
            return main_loop_disaster_toggle(
                self, id, &self->sim->gHeatWaveInProgress);
        case 0x88c:
            return main_loop_disaster_toggle(
                self, id, &self->sim->gColdWaveInProgress);
        case 0x885:
            return main_loop_disaster_toggle(self, id,
                                             &self->sim->gFloodInProgress);
        case 0x886:
            return main_loop_disaster_toggle(
                self, id, &self->sim->gDroughtInProgress);
        case 0x882:
            return main_loop_disaster_toggle(self, id,
                                             &self->sim->gFireInProgress);
        case 0x866:
            return main_loop_disaster_toggle(
                self, id, &self->sim->gPoacherInProgress);
        case 0x86e: /* no-disasters gate (no body in original) */
            main_loop_toggle_flag(&self->sim->gNoDisasters);
            return true;
        case 0x841: /* comet strike (one-shot body) */
            MainLoop_tutor_response(self, 0x53f, 0x96);
            if (self->hooks.disaster_body.fn)
                self->hooks.disaster_body.fn(self->hooks.disaster_body.ctx,
                                             id, true);
            return true;
        case 0x8a8: /* _ShowPhysicsDLOG (producer 0x547) */
            MainLoop_tutor_response(self, 0x547, 0x96);
            self->sim->gPhysicsDialogOpen = 1;
            MainLoop_open_panel(self, MainPanel_Physics);
            return true;
        case 0x883: /* _ShowWorldDesignDLOG + _BuildAWorld on OK;
                     * the build fires from Make It So through
                     * the dialog_action hook, as the ribbon
                     * 0x303/0x403 path does. */
            MainLoop_tutor_response(self, 0x4f3, 0x96);
            self->sim->gBuildWorldDialogOpen = 1;
            MainLoop_open_panel(self, MainPanel_WorldDesign);
            return true;
        case 0x8ab: /* _DoWorldBuildingOptionDLOG (win 0x2000);
                     * _DoCommandB gates it on no tutor message. */
            if (self->tutor.state.curr_msg != 0) return false;
            MainLoop_open_panel(self, MainPanel_WorldOptions);
            return true;
        case 0x7d0: /* Show Phenotype (_DoCommand) */
            if (!self->panel.hilite_valid) return true;
            MainLoop_tutor_response(self, 0x4d6, 0x96);
            MainLoop_open_panel(
                self, self->panel.hilite_plant
                          ? MainPanel_PhenotypePlant
                          : MainPanel_PhenotypeAnimal);
            return true;
        case 0x7ed: /* Speciate (_DoCommand 6:0xca74) */
            if (!self->panel.hilite_valid) return true;
            MainLoop_open_panel(self, MainPanel_Speciate);
            return true;
        case 0x895: /* Show Variables (_DoCommand) */
            if (!self->panel.hilite_valid) return true;
            MainLoop_open_panel(
                self, self->panel.hilite_plant
                          ? MainPanel_VariablesPlant
                          : MainPanel_VariablesAnimal);
            return true;
        case 0x843: /* teleport disaster (one-shot body) */
            if (self->hooks.disaster_body.fn)
                self->hooks.disaster_body.fn(self->hooks.disaster_body.ctx,
                                             id, true);
            return true;
        default:
            return false;
    }
}

bool MainLoop_do_command(MainLoop *self, int id) {
    ++self->stats.do_commands;
    if (self->modal.open) {
        /* Session 30 item 4 hunt: DialogBox disables the
         * owner; dispatch/menu/panel paths already guard,
         * but a direct command (tutor hook, shortcut) could
         * switch panels behind an open modal. */
        ++self->modal.blocked_inputs;
        return false;
    }
    const bool handled = main_loop_do_command_inner(self, id);
    if (handled) {
        ++self->stats.do_commands_handled;
        MainLoop_refresh_menu_marks(self);
    } else {
        ++self->stats.do_commands_unrouted;
        if (self->hooks.do_command_unrouted.fn)
            self->hooks.do_command_unrouted.fn(
                self->hooks.do_command_unrouted.ctx, id);
    }
    return handled;
}

static bool main_loop_panel_object_rect(const MainLoop *self,
                                        MainPanel panel,
                                        int object_id, RectI *out);
static bool main_loop_lab_commit(MainLoop *self);
bool MainLoop_on_mouse_move(MainLoop *self, int x, int y) {
    /* Session 44: popup rects are stored in surface coords
     * (shifted by draw_offset_y when the popup opens), so
     * hover/release hit-test in surface coords directly.
     * Pre-fix the rects were authored coords drawn on the
     * surface, so the drawn popup sat draw_offset_y above
     * its hit rects. */
    if (self->panel.value_popup.open &&
        !self->panel.value_popup.finished) {
        self->panel.value_popup.hover_choice =
            census_popup_menu_hit(&self->panel.value_popup, x, y);
        return true;
    }
    CensusPopupState *popup = &self->panel.census_state.popup;
    if (!popup->open || popup->finished) return false;
    if (popup->kind == CensusPopup_Species) {
        census_popup_species_hover(
            popup, x, y, self->panel.census_state.zoo_present,
            self->panel.census_state.leaf_present);
        return true;
    }
    popup->hover_choice = census_popup_menu_hit(popup, x, y);
    return true;
}
bool MainLoop_on_census_release(MainLoop *self, int x, int y) {
    CensusPopupState *popup = &self->panel.census_state.popup;
    if (!popup->open || popup->finished) return false;
    if (popup->kind == CensusPopup_Species)
        census_popup_release_species(
            popup, x, y, self->panel.census_state.zoo_present,
            self->panel.census_state.leaf_present);
    else
        census_popup_choose(popup,
                            census_popup_menu_hit(popup, x, y));
    printf("simlife_port: census popup release kind=%d at %d,%d "
           "rect=%d,%d-%d,%d sel=%d\n",
           (int)popup->kind, x, y, popup->rect.left, popup->rect.top,
           popup->rect.right, popup->rect.bottom, popup->sel);
    if (self->panel.pref_popup_tile >= 0) {
        /* Session 59 (_ProcAnimalGenome tile cases
         * 8:0x881e+i*0x8a): a pick rewrites only kind+index
         * in scratch inner +0x2d+tile, preserving the sign
         * bits; species -1 (cancel/outside/absent cell)
         * leaves the byte unchanged.  The graph globals
         * take the popup result either way, as the
         * original's _SpeciesSelectPopUp writes them. */
        const int tile = self->panel.pref_popup_tile;
        self->panel.pref_popup_tile = -1;
        self->panel.census_state.graph_selected = popup->species;
        self->panel.census_state.graph_animal_down =
            popup->animal_down ? 1 : 0;
        self->panel.census_state.graph_all_down =
            popup->all_down ? 1 : 0;
        if (popup->species >= 0 &&
            self->panel.genome_scratch_valid &&
            !self->panel.genome_scratch_plant) {
            uint8_t *b =
                &self->panel.genome_scratch_inner[0x2d + tile];
            *b = (uint8_t)((*b & 0xc0) |
                           (popup->animal_down ? 0x20 : 0) |
                           (popup->species & 0x1f));
            ++self->panel.pref_popup_choices;
        }
        main_loop_panel_redraw_flag(self, self->panel.active, 1);
        return true;
    }
    if (self->panel.speciate_popup_pending) {
        /* Session 61: _SelectPOrASpecies pick sets target
         * (ds:0x60d6); -1 leaves it unchanged. */
        self->panel.speciate_popup_pending = false;
        if (popup->species >= 0)
            self->panel.speciate_target = popup->species;
        main_loop_panel_redraw_flag(self, self->panel.active, 1);
        return true;
    }
    if (self->panel.populate_popup_pending) {
        /* Session 59 (_DoPopulateDialog 9:0x0734): species
         * -1 leaves the selection unchanged; a pick (All
         * included, species 1 quirk) sets species + kind
         * and fires the animal/plant tutor producer. */
        self->panel.populate_popup_pending = false;
        self->panel.census_state.graph_selected = popup->species;
        self->panel.census_state.graph_animal_down =
            popup->animal_down ? 1 : 0;
        self->panel.census_state.graph_all_down =
            popup->all_down ? 1 : 0;
        if (popup->species >= 0) {
            self->panel.populate_species = popup->species;
            self->panel.populate_plant = !popup->animal_down;
            ++self->panel.populate_popup_choices;
            MainLoop_tutor_response(
                self,
                self->panel.populate_plant ? 0x51d : 0x514,
                400);
        }
        main_loop_panel_redraw_flag(self, self->panel.active, 1);
        return true;
    }
    CensusProcResult r =
        census_popup_resume(&self->panel.census_state,
                            &self->panel.census_hooks);
    self->panel.last_census_result = r;
    CensusWindowKind target;
    if (r.open_menu_index != 0 &&
        census_kind_for_menu_index(r.open_menu_index, &target))
        MainLoop_open_panel(self,
                            MainPanel_from_census_kind(target));
    else if (r.open_attractor)
        MainLoop_open_panel(self, MainPanel_CensusAttractor);
    else if (r.open_foodweb)
        MainLoop_open_panel(self, MainPanel_CensusFoodWeb);
    else if (r.close_current)
        MainLoop_close_panel(self);
    return true;
}
bool MainLoop_rename_active(const MainLoop *self) {
    return self->panel.lab_rename_active;
}
bool MainLoop_on_rename_key(MainLoop *self, int vk) {
    (void)vk;
    /* Sweep 3: the rename dialog (RENAMEDLGPROC) is modal --
     * while it is up, owner accelerators, menu mnemonics,
     * cheat letters and arrow-cursor movement must not fire
     * behind it (pre-fix Ctrl+Q quit and Alt+mnemonic opened
     * the menu mid-rename, because only Char was routed to
     * the rename).  KeyDown is swallowed whole; the text /
     * Enter / Esc / Backspace action arrives as Char
     * (WM_CHAR on Win32, synthesised on SDL), exactly as the
     * original edit control received it. */
    return self->panel.lab_rename_active;
}
static bool main_loop_lab_resolve(MainLoop *self, uint8_t **proto,
                                  uint8_t **inner);
static void main_loop_lab_edited(MainLoop *self);
bool MainLoop_on_char(MainLoop *self, int ch) {
    /* Session 56: World Design name field text entry
     * (click-to-focus; Enter ends editing, Esc cancels it
     * in MainLoop_on_panel_key). */
    if (self->panel.active == MainPanel_WorldDesign &&
        self->panel.world_name_editing) {
        char *text = self->panel.world_name_text;
        const size_t len = strlen(text);
        if (ch == '\r' || ch == '\n') {
            self->panel.world_name_editing = false;
        } else if (ch == 0x1b) {
            self->panel.world_name_editing = false;
            self->panel.world_name_seeded = false;
        } else if (ch == 0x08 || ch == 0x7f) {
            if (len > 0) text[len - 1] = '\0';
        } else if (ch >= 0x20 && ch < 0x7f &&
                   len + 1 < sizeof self->panel.world_name_text) {
            text[len] = (char)ch;
            text[len + 1] = '\0';
        }
        return true;
    }
    if (!self->panel.lab_rename_active) return false;
    char *text = self->panel.lab_rename_text;
    const size_t len = strlen(text);
    if (ch == '\r' || ch == '\n') {
        /* RENAMEDLGPROC (1038:2688): edit control capped at
         * 0x10 incl. NUL (15 chars); OK lstrcpy-s back to
         * proto+0xc.  Sweep 2 write-back (was panel-only). */
        uint8_t *proto, *inner;
        char capped[16];
        {
            size_t n = strlen(text);
            if (n > 15) n = 15;
            memcpy(capped, text, n);
            capped[n] = '\0';
        }
        snprintf(self->panel.lab_species_name,
                 sizeof(self->panel.lab_species_name), "%s",
                 capped);
        if (main_loop_lab_resolve(self, &proto, &inner)) {
            memcpy(proto + 0xc, capped, strlen(capped) + 1);
            main_loop_lab_edited(self);
        }
        self->panel.lab_rename_active = false;
        ++self->panel.lab_popup_actions;
    } else if (ch == 0x1b) {
        self->panel.lab_rename_active = false;
    } else if (ch == 0x08 || ch == 0x7f) {
        if (len > 0) text[len - 1] = '\0';
    } else if (ch >= 0x20 && ch < 0x7f && len < 15 &&
               len + 1 < sizeof(self->panel.lab_rename_text)) {
        text[len] = (char)ch;
        text[len + 1] = '\0';
    }
    return true;
}
bool MainLoop_on_panel_drag(MainLoop *self, int x, int y,
                            bool down) {
    y -= self->panel.draw_offset_y; /* surface -> authored */
    if (!down) {
        const bool was = self->panel.lab_dragging;
        self->panel.lab_dragging = false;
        return was;
    }
    /* Gauge drag (SpeciesLab/Climate/Build/Genome/Physics
     * erosion): press/drag inside a gauge rect sets its value. */
    {
        static const struct { MainPanel panel; int lo, hi; } kG[] = {
            {MainPanel_SpeciesLab, 0xd35, 0xd37},
            {MainPanel_ClimateLab, 0x131a, 0x131c},
            {MainPanel_WorldDesign, 0x21c, 0x224},
            {MainPanel_AnimalGenome, 0xe66, 0xe7c},
            {MainPanel_PlantGenome, 0xf29, 0xf31},
            {MainPanel_Physics, 0x1078, 0x1078}};
        for (size_t k = 0; k < sizeof kG / sizeof kG[0]; ++k) {
            if (self->panel.active != kG[k].panel) continue;
            for (int id = kG[k].lo; id <= kG[k].hi; ++id) {
                RectI r; RectI_init(&r);
                if (!main_loop_panel_object_rect(self, kG[k].panel,
                                                 id, &r))
                    continue;
                /* Session 57: drawn != hit.  draw_window
                 * expands horizontal gauges by (-4,-6,+6,+6)
                 * (ui_draw_screen_rect, _win_DrawWindow), but
                 * this hit test used the thin authored rect,
                 * so most of every visible gauge bar was dead
                 * (Physics erosion centre click: 0 px; only a
                 * few px at the bar's bottom set the value).
                 * Containment uses the drawn rect; the value
                 * still comes from the authored x-range. */
                if (x < r.left - 4 || x > r.right + 6 ||
                    y < r.top - 6 || y > r.bottom + 6)
                    continue;
                const int v = main_loop_lab_gauge_value(r, x, y);
                if (kG[k].panel == MainPanel_SpeciesLab) {
                    if (id == 0xd35)
                        self->panel.lab_gauges.radiation = (uint8_t)v;
                    else if (id == 0xd36)
                        self->panel.lab_gauges.speciation = (uint8_t)v;
                    else
                        self->panel.lab_gauges.ga = (uint8_t)v;
                    self->panel.lab_gauges_loaded = true;
                } else if (kG[k].panel == MainPanel_ClimateLab) {
                    int16_t *var = id == 0x131a
                        ? &self->sim->gYearDayLenVar
                        : id == 0x131b ? &self->sim->gYearRainfallVar
                                       : &self->sim->gYearTempVar;
                    *var = (int16_t)v;
                } else if (kG[k].panel == MainPanel_WorldDesign) {
                    /* Table ids 0x21c..0x224 = build_gauges[9];
                     * guard anyway (item 4, same shape). */
                    if (id >= 0x21c && id <= 0x224)
                        self->panel.build_gauges[id - 0x21c] =
                            v * 0x40 / 255;
                } else if (kG[k].panel == MainPanel_Physics) {
                    self->sim->gErosionFactor = (int16_t)v;
                } else {
                    main_loop_genome_apply_gauge(
                        self,
                        id - (kG[k].panel == MainPanel_AnimalGenome
                                  ? 0xe66 : 0xf29), v);
                }
                return true;
            }
        }
    }
    if (self->panel.active != MainPanel_SpeciesLab ||
        !self->panel.lab_editor_loaded ||
        self->panel.lab_icon_popup_open)
        return false; /* icon popup pick is a click, not paint */
    RectI rect;
    RectI_init(&rect);
    if (!main_loop_panel_object_rect(self, MainPanel_SpeciesLab,
                                     0xd2f, &rect))
        return false;
    int cx, cy;
    if (!species_lab_canvas_hit(rect, x, y, &cx, &cy))
        return self->panel.lab_dragging;
    if (!self->panel.lab_dragging) {
        species_lab_editor_begin_stroke(&self->panel.lab_editor);
        self->panel.lab_dragging = true;
    }
    if (species_lab_editor_paint(&self->panel.lab_editor, cx, cy) &&
        main_loop_lab_commit(self))
        ++self->panel.lab_paints;
    return true;
}


TutorSetupEffects MainLoop_start_tutorial(MainLoop *self) {
    const TutorSetupEffects fx = Tutor_setup(
        &self->tutor, MainLoop_now_ticks(self), self->sim->gAllStatsOn != 0);
    self->sim->gDiversityAnimalDown = fx.diversity_animal_down ? 1 : 0;
    self->sim->gAnimalSoundOn = fx.animal_sound_on ? 1 : 0;
    self->sim->gSoundOn = fx.sound_on ? 1 : 0;
    self->update_all_wind = fx.update_all_wind;
    self->sim->gNoDisasters = fx.no_disasters ? 1 : 0;
    self->sim->gErosionFactor = (int16_t)fx.erosion_factor;
    self->sim->gPlantNumFactor = (int16_t)fx.plant_num_factor;
    self->sim->gMessagesOn = self->tutor.state.messages_on ? 1 : 0;
    /* _SetupTutorial forces animal/other sound on (ANDed with
     * can-play-PCM in the fx above); mirror into SoundMain. */
    MainLoop_sound_sync_from_sim(self);
    if (MainLoop_install_menu_bar(self, 1))
        self->tutor.state.menu_installed = true;
    MainLoop_refresh_menu_marks(self);
    return fx;
}

void MainLoop_tutor_response(MainLoop *self, int msg, uint32_t delay) {
    Tutor_response(&self->tutor, msg, delay, MainLoop_now_ticks(self));
}

void MainLoop_on_edit_tool_use(MainLoop *self, int tool) {
    switch (tool) {
        case 0x1b: MainLoop_tutor_response(self, 0x50b, 400); break;
        case 0x7d9: MainLoop_tutor_response(self, 0x50d, 400); break;
        case 0x7db: MainLoop_tutor_response(self, 0x4c8, 400); break;
        case 0x16: MainLoop_tutor_response(self, 0x4c4, 400); break;
        case 0x17: MainLoop_tutor_response(self, 0x4c6, 400); break;
        case 1: /* bio-select subcases (acd6): all producers;
                 * only the current message can match */
            MainLoop_tutor_response(self, 0x4b9, 800);
            MainLoop_tutor_response(self, 0x4c2, 400);
            MainLoop_tutor_response(self, 0x4cb, 400);
            MainLoop_tutor_response(self, 0x4e3, 400);
            MainLoop_tutor_response(self, 0x4dc, 400);
            MainLoop_tutor_response(self, 0x4df, 0x96);
            MainLoop_tutor_response(self, 0x4d3, 0x96);
            break;
        default: break;
    }
}

bool MainLoop_play_sfx_id(MainLoop *self, int id, int qrand_value) {
    MainLoop_sound_sync_from_sim(self);
    const bool ok = SoundMain_play_sfx_id(&self->sound, id, qrand_value);
    MainLoop_sound_sync_stats(self);
    return ok;
}

bool MainLoop_begin_song_index(MainLoop *self, int song_index,
                               int volume) {
    MainLoop_sound_sync_from_sim(self);
    const bool ok =
        SoundMain_begin_song_index(&self->sound, song_index, volume);
    MainLoop_sound_sync_stats(self);
    return ok;
}

bool MainLoop_begin_song_id(MainLoop *self, int song_id) {
    return MainLoop_begin_song_index(self, song_id,
                                     SOUND_SZ_VOLUME_EVENT);
}

bool MainLoop_begin_song_sz(MainLoop *self, int sz_code, int volume) {
    MainLoop_sound_sync_from_sim(self);
    const bool ok = SoundMain_begin_song_sz(&self->sound, sz_code, volume);
    MainLoop_sound_sync_stats(self);
    return ok;
}

bool MainLoop_begin_title_song(MainLoop *self) {
    MainLoop_sound_sync_from_sim(self);
    const bool ok = SoundMain_begin_title_song(&self->sound);
    MainLoop_sound_sync_stats(self);
    return ok;
}

bool MainLoop_cycle_next_song(MainLoop *self) {
    MainLoop_sound_sync_from_sim(self);
    const bool ok = SoundMain_cycle_next_song(&self->sound);
    MainLoop_sound_sync_stats(self);
    return ok;
}

bool MainLoop_daily_begin_song(MainLoop *self, int daily_code) {
    MainLoop_sound_sync_from_sim(self);
    const bool ok = SoundMain_daily_begin_song(&self->sound, daily_code);
    MainLoop_sound_sync_stats(self);
    return ok;
}

bool MainLoop_daily_play_sound(MainLoop *self, int daily_code) {
    MainLoop_sound_sync_from_sim(self);
    /* qrand 0: QRand jitter not plumbed (RNG-stream decision). */
    const bool ok = SoundMain_daily_play_sound(&self->sound, daily_code, 0);
    MainLoop_sound_sync_stats(self);
    return ok;
}

void MainLoop_stop_song(MainLoop *self) {
    SoundMain_end_song(&self->sound);
    MainLoop_sound_sync_stats(self);
}

void MainLoop_end_song(MainLoop *self) { MainLoop_stop_song(self); }

void MainLoop_beep(MainLoop *self) {
    SoundMain_beep(&self->sound);
    MainLoop_sound_sync_stats(self);
}

void MainLoop_sound_deactivate(MainLoop *self) {
    MainLoop_sound_sync_from_sim(self);
    SoundMain_deactivate(&self->sound);
    main_loop_sound_write_flags_to_sim(self);
    MainLoop_sound_sync_stats(self);
}

void MainLoop_sound_activate(MainLoop *self) {
    SoundMain_activate(&self->sound);
    main_loop_sound_write_flags_to_sim(self);
    MainLoop_sound_sync_stats(self);
}

bool MainLoop_begin_song_smf(MainLoop *self, SlConstByteSpan smf_bytes,
                             int song_id) {
    const bool ok =
        SoundMain_begin_song_smf(
            &self->sound,
            sound_byte_span(smf_bytes.data, smf_bytes.size), song_id);
    if (!ok) main_loop_log(self, "song render failed");
    MainLoop_sound_sync_stats(self);
    return ok;
}

bool MainLoop_enqueue_pcm(MainLoop *self, const PcmBuffer *pcm,
                          SoundPlayMode mode) {
    return SoundMain_enqueue_pcm(&self->sound, pcm, mode);
}

bool MainLoop_sound_apply_cfg_text(MainLoop *self, const char *text) {
    MainLoop_sound_sync_from_sim(self);
    const bool found =
        sound_main_config_parse_cfg(&self->sound.config, text);
    main_loop_sound_write_flags_to_sim(self);
    return found;
}

int MainLoop_sound_apply_profile_text(MainLoop *self, const char *text) {
    MainLoop_sound_sync_from_sim(self);
    const int applied =
        sound_main_config_parse_profile(&self->sound.config, text);
    main_loop_sound_write_flags_to_sim(self);
    return applied;
}

void MainLoop_sound_set_cfg_gates(MainLoop *self, bool gates) {
    self->sound.config.cfg_sound_mode_gates = gates;
}

SlString MainLoop_sound_profile_text(MainLoop *self) {
    MainLoop_sound_sync_from_sim(self);
    return sound_main_config_profile_text(&self->sound.config);
}

void MainLoop_sound_set_master_gain_q8(MainLoop *self, int gain_q8) {
    SoundMain_set_master_gain_q8(&self->sound, gain_q8);
    MainLoop_sound_sync_stats(self);
}

static void main_loop_sync_tutor_mirrors(MainLoop *self) {
    TutorState *s = &self->tutor.state;
    if (self->input) s->sim_speed = self->input->state.sim_speed;
    s->hilite_orgot = self->sim->gHiliteOrgot != 0;
    s->animal_genome_open = self->sim->gAnimalGenomeEdOpen != 0;
    s->populate_dialog_open = self->sim->gPopulateDialogOpen != 0;
    s->physics_dialog_open = self->sim->gPhysicsDialogOpen != 0;
    s->build_world_dialog_open = self->sim->gBuildWorldDialogOpen != 0;
}

void MainLoop_on_timer_frame(MainLoop *self, uint64_t elapsed_ms,
                             bool tick_world_enabled) {
    self->clock_ms += elapsed_ms;
    ++self->stats.frames;
    const uint32_t now = MainLoop_now_ticks(self);
    /* Session 15: _StopSimulation killed timer 1, so a stopped
     * simulation neither ticks nor drives the tutor.  The
     * DISASTERDLG modal timer (15 s, 5:0xaa24 WM_INITDIALOG)
     * is a dialog timer and still advances; expiry dismisses
     * with EndDialog(1).  Sound advance below is kept (the
     * modal message loop still pumps; labelled). */
    if (self->modal.open &&
        (self->modal.kind == MainModal_Disaster ||
         self->modal.kind == MainModal_DisasterOver)) {
        self->modal.elapsed_ms += elapsed_ms;
        if (self->modal.elapsed_ms >=
            (uint64_t)kDisasterDialogTimerMs) {
            ++self->modal.auto_dismissed;
            MainLoop_dismiss_modal(self, 1);
        }
    }
    const bool stopped = self->sim_stop_depth > 0;
    if (stopped && tick_world_enabled) ++self->modal.blocked_ticks;
    if ((stopped || !tick_world_enabled) && self->input) {
        /* Session 31: splash/picker/modal time must not bank
         * into a tick burst on entry (was 3-4 ticks). */
        self->last_dawdle_tick =
            (int64_t)(self->clock_ms / kTickCountDivisorMs);
        self->last_dawdle_speed = self->input->state.sim_speed;
    }
    if (!stopped && tick_world_enabled && self->input) {
        if (self->input->state.sim_speed !=
            self->last_dawdle_speed) {
            /* Speed/pause change resets dawdle clock (original
             * _gLastDawdleTime reset; port reset a dead field). */
            self->last_dawdle_speed =
                self->input->state.sim_speed;
            self->last_dawdle_tick =
                (int64_t)(self->clock_ms / kTickCountDivisorMs);
        }
        /* Session 21 sweep 1: dawdle elapsed from the 64-bit
         * clock, not MainLoop_now_ticks (uint32 ms truncation
         * stalled a frame at the 2^32 ms wrap and fed dawdle_plan
         * a huge negative elapsed).  `now` (uint32) still drives
         * the tutor, matching _TickCount wraparound there. */
        const int64_t now64 =
            (int64_t)(self->clock_ms / kTickCountDivisorMs);
        const int64_t elapsed_ticks = now64 - self->last_dawdle_tick;
        const DawdlePlan plan =
            dawdle_plan(self->input->state.sim_speed, elapsed_ticks);
        if (plan.service) {
            self->last_dawdle_tick = now64;
            if (self->input->state.sim_speed != 0 && plan.loop_count > 0 &&
                self->hooks.tick_world.fn) {
                self->hooks.tick_world.fn(self->hooks.tick_world.ctx,
                                          (int)plan.loop_count);
                self->stats.world_ticks += (uint64_t)plan.loop_count;
            }
        }
    }
    if (!stopped && MainLoop_tutor_active(self)) {
        main_loop_sync_tutor_mirrors(self);
        ++self->stats.tutor_engine_calls;
        Tutor_engine(&self->tutor, now);
        self->sim->gMessagesOn = self->tutor.state.messages_on ? 1 : 0;
    }
    SoundMain_advance_ms(&self->sound, elapsed_ms);
    MainLoop_sound_sync_stats(self);
}

void MainLoop_refresh_menu_marks(MainLoop *self) {
    if (self->input) {
        const int checked =
            GameInputHandler_speed_menu_checked(self->input);
        static const int bytes[5] = {0x31, 0x33, 0x34, 0x35, 0x36};
        for (int i = 0; i < 5; ++i) {
            MenuState_set_item_state(&self->menu_state, bytes[i],
                                     bytes[i] == checked ? 0x10 : 0x20);
        }
    }
    const struct {
        int byte;
        int16_t *flag;
    } disasters[9] = {
        {0x51, &self->sim->gPlagueInProgress},
        {0x52, &self->sim->gSTDInProgress},
        {0x53, &self->sim->gHeatWaveInProgress},
        {0x54, &self->sim->gColdWaveInProgress},
        {0x55, &self->sim->gFloodInProgress},
        {0x56, &self->sim->gDroughtInProgress},
        {0x57, &self->sim->gFireInProgress},
        {0x5a, &self->sim->gPoacherInProgress},
        {0x5c, &self->sim->gNoDisasters}};
    for (int i = 0; i < 9; ++i) {
        MenuState_set_item_state(&self->menu_state, disasters[i].byte,
                                 *disasters[i].flag != 0 ? 0x10 : 0x20);
    }
}

static void main_loop_open_window(MainLoop *self, int window_id) {
    size_t lo = 0;
    while (lo < self->open_windows.size &&
           self->open_windows.data[lo] < window_id)
        ++lo;
    if (lo >= self->open_windows.size ||
        self->open_windows.data[lo] != window_id) {
        SL_VEC_RESERVE(self->open_windows, self->open_windows.size + 1);
        if (lo < self->open_windows.size) {
            memmove(self->open_windows.data + lo + 1,
                    self->open_windows.data + lo,
                    (self->open_windows.size - lo) *
                        sizeof *self->open_windows.data);
        }
        self->open_windows.size++;
        self->open_windows.data[lo] = window_id;
    }
    if (self->hooks.open_window.fn)
        self->hooks.open_window.fn(self->hooks.open_window.ctx, window_id);
}

static void main_loop_close_window(MainLoop *self, int window_id) {
    for (size_t i = 0; i < self->open_windows.size; ++i) {
        if (self->open_windows.data[i] == window_id) {
            SL_VEC_ERASE(self->open_windows, i);
            break;
        }
    }
    if (self->hooks.close_window.fn)
        self->hooks.close_window.fn(self->hooks.close_window.ctx,
                                    window_id);
}

/* --- Panel open/close/data/draw/click (session 10) --------------- */
static void main_loop_panel_redraw_flag(MainLoop *self, MainPanel panel,
                                        int16_t value) {
    switch (panel) {
        case MainPanel_BioLab:
        case MainPanel_SpeciesLab:
            self->sim->gRedrawBioLab = value;
            break;
        case MainPanel_CensusGraph:
        case MainPanel_CensusDiversity:
        case MainPanel_CensusEvaluation:
        case MainPanel_CensusGenePool:
        case MainPanel_CensusAttractor:
        case MainPanel_CensusMortality:
        case MainPanel_CensusPopulation:
        case MainPanel_CensusFoodWeb:
        case MainPanel_CensusHistory:
            self->sim->gRedrawCensus = value;
            break;
        case MainPanel_ClimateLab:
            self->sim->gRedrawWeather = value;
            break;
        case MainPanel_Populate:
        case MainPanel_WorldDesign:
        case MainPanel_Physics:
        case MainPanel_AnimalGenome:
        case MainPanel_PlantGenome:
        case MainPanel_WorldOptions:
        case MainPanel_PhenotypeAnimal:
        case MainPanel_PhenotypePlant:
        case MainPanel_VariablesAnimal:
        case MainPanel_VariablesPlant:
        case MainPanel_GeneOrder:
        case MainPanel_Speciate:
        case MainPanel_Fund:
        case MainPanel_Rodney:
        case MainPanel_None:
            break;
    }
}

/* Hunt 4: a census popup pending on one panel must not
 * survive a panel switch/close and hijack the next census
 * click.  Cancel without resuming the stale proc. */
static void main_loop_clear_census_popup(MainLoop *self) {
    CensusPopupState *popup = &self->panel.census_state.popup;
    if (popup->open && !popup->finished)
        census_popup_cancel(popup);
    popup->pending_valid = false;
    /* Session 59: a cancelled preference-tile popup writes
     * nothing; drop its slot with the popup itself. */
    self->panel.pref_popup_tile = -1;
    self->panel.populate_popup_pending = false;
    self->panel.speciate_popup_pending = false;
}

/* Session 19 hunt 3: SpeciesLab transient sub-states (icon
 * popup 0xd30, rename text entry 0xd34, drag-paint stroke) must
 * not survive leaving the panel -- the same leak class as the
 * census popup above.  Pre-fix the icon popup stayed open
 * across switches (first canvas click on return picked an
 * icon instead of painting) and rename kept consuming chars
 * routed before accelerators while other panels were
 * foreground.  lab_proto_mode is a mode toggle and persists. */
static void main_loop_clear_lab_transients(MainLoop *self) {
    self->panel.lab_icon_popup_open = false;
    self->panel.lab_rename_active = false;
    self->panel.lab_dragging = false;
}
void MainLoop_cancel_input_transients(MainLoop *self) {
    /* Sweep 3: focus/capture loss.  States that assume a
     * button is still held or a menu modal loop is running
     * must not survive Alt-Tab: the matching button-up /
     * menu-cancel click may never arrive, and pre-fix a
     * SpeciesLab drag kept painting on plain mouse-move
     * after refocus and the menu stayed engaged swallowing
     * keys.  Modal / help / rename dialogs persist (they are
     * windows, not held-button states); the census popup is
     * press-hold-release, so it cancels. */
    MenuUi_reset(&self->menu_ui);
    self->panel.lab_dragging = false;
    main_loop_clear_census_popup(self);
}

static void main_loop_help(MainLoop *self, int topic) {
    /* WinHelp HELP_CONTEXT (ribbon HELP, menu help mode). */
    if (self->hooks.help_topic.fn)
        self->hooks.help_topic.fn(self->hooks.help_topic.ctx, topic);
}
void MainLoop_show_help_text(MainLoop *self, int code) {
    if (!self) return;
    self->help_text.open = true;
    self->help_text.code = code;
    ++self->help_text.shown;
}
bool MainLoop_help_text_open(const MainLoop *self) {
    return self && self->help_text.open;
}
bool MainLoop_dismiss_help_text(MainLoop *self) {
    if (!self || !self->help_text.open) return false;
    self->help_text.open = false;
    return true;
}
static void main_loop_help_text(MainLoop *self, int code) {
    /* _DoHelpText: WINGALF type-10 popup, not WinHelp. */
    MainLoop_show_help_text(self, code);
}
/* Session 27 genome scratch load (animal: gauges write scratch
 * per click; plant: gauge values held, read into scratch on OK). */
static void main_loop_genome_load(MainLoop *self, bool plant) {
    uint8_t *proto, *inner;
    self->panel.genome_scratch_valid = false;
    self->panel.genome_scratch_plant = plant;
    self->panel.genome_scratch_species =
        self->panel.bio.species_index;
    if (!main_loop_lab_resolve(self, &proto, &inner)) {
        /* Session 57: the shared species index may name a
         * slot the other kind does not have (animal index 5,
         * only 3 plant species).  Fall back to slot 0 of the
         * panel's kind rather than opening an editor with no
         * scratch (blank fields, dead Make It So); keep bio
         * and scratch species in agreement for the commit
         * guard. */
        if (self->panel.bio.species_index == 0) return;
        self->panel.bio.species_index = 0;
        self->panel.genome_scratch_species = 0;
        if (!main_loop_lab_resolve(self, &proto, &inner))
            return;
    }
    memcpy(self->panel.genome_scratch_proto, proto, 1012);
    if (inner) memcpy(self->panel.genome_scratch_inner, inner, 58);
    else memset(self->panel.genome_scratch_inner, 0, 58);
    self->panel.genome_scratch_valid = true;
    uint8_t *p = self->panel.genome_scratch_proto;
    uint8_t *in = self->panel.genome_scratch_inner;
    if (plant) {
        int g[9] = {(p[0x4b] & 0x3f) << 2, (p[0x4c] & 7) << 5,
                    (p[0x4c] & 0x38) << 2, p[0x46], p[0x44],
                    p[0x45], p[0x48], p[0x47], p[0x49]};
        for (int i = 0; i < 9; ++i) self->panel.genome_gauges[i] = g[i];
    } else {
        int g[23] = {p[0x4c] & 0xf0, (in[0x1e] & 0x0f) << 4,
                     in[0x1e] & 0xf0, in[0x2c], p[0x49], in[0x29],
                     p[0x47], p[0x4a], in[0x2a], in[0x1f], in[0x27],
                     in[0x26], p[0x4b] & 0xf0, p[0x48], p[0x44],
                     in[0x20], in[0x23], p[0x45], in[0x21], in[0x24],
                     p[0x46], in[0x22], in[0x25]};
        for (int i = 0; i < 23; ++i) self->panel.genome_gauges[i] = g[i];
    }
}
static void main_loop_genome_apply_gauge(MainLoop *self, int idx,
                                         int value) {
    /* Session 47 (static analysis item 4): defence in depth.
     * Callers bound idx today (animal 0xe66..0xe7c, plant
     * 0xf29..0xf31, gauge table), but the write below had no
     * guard of its own. */
    if (idx < 0 || idx >= 23) return;
    if (value < 0) value = 0;
    if (value > 255) value = 255;
    self->panel.genome_gauges[idx] = value;
    if (self->panel.genome_scratch_plant ||
        !self->panel.genome_scratch_valid)
        return; /* plant: read on OK only */
    uint8_t *p = self->panel.genome_scratch_proto;
    uint8_t *in = self->panel.genome_scratch_inner;
    switch (idx) {
        case 0: p[0x4c] = (uint8_t)((p[0x4c] & 0x0f) | (value & 0xf0)); break;
        case 1: in[0x1e] = (in[0x1e] & 0xf0) | ((value >> 4) & 0x0f); break;
        case 2: in[0x1e] = (uint8_t)((in[0x1e] & 0x0f) | (value & 0xf0)); break;
        case 3: in[0x2c] = (uint8_t)value; break;
        case 4: p[0x49] = (uint8_t)value; break;
        case 5: in[0x29] = (uint8_t)value; break;
        case 6: p[0x47] = (uint8_t)value; break;
        case 7: p[0x4a] = (uint8_t)value; break;
        case 8: in[0x2a] = (uint8_t)value; break;
        case 9: in[0x1f] = (uint8_t)value; break;
        case 10: in[0x27] = (uint8_t)value; break;
        case 11: in[0x26] = (uint8_t)value; break;
        case 12: p[0x4b] = (uint8_t)((p[0x4b] & 0x0f) | (value & 0xf0)); break;
        case 13: p[0x48] = (uint8_t)value; break;
        case 14: p[0x44] = (uint8_t)value; break;
        case 15: in[0x20] = (uint8_t)value; break;
        case 16: in[0x23] = (uint8_t)value; break;
        case 17: p[0x45] = (uint8_t)value; break;
        case 18: in[0x21] = (uint8_t)value; break;
        case 19: in[0x24] = (uint8_t)value; break;
        case 20: p[0x46] = (uint8_t)value; break;
        case 21: in[0x22] = (uint8_t)value; break;
        case 22: in[0x25] = (uint8_t)value; break;
        default: break; /* unreachable after the idx guard */
    }
}
static bool main_loop_genome_commit(MainLoop *self) {
    if (!self->panel.genome_scratch_valid) return false;
    /* Session 28 item 3 (metamorphic): the scratch belongs to
     * the species selected when the panel opened.  If the
     * strip reselected meanwhile, committing would write
     * species A's genome into species B; discard instead
     * (set_panel_species also invalidates the scratch, so a
     * later toggle reloads the new species). */
    if (self->panel.genome_scratch_plant !=
            self->panel.bio.plant_mode ||
        self->panel.genome_scratch_species !=
            self->panel.bio.species_index) {
        self->panel.genome_scratch_valid = false;
        return false;
    }
    uint8_t *proto, *inner;
    if (!main_loop_lab_resolve(self, &proto, &inner)) return false;
    uint8_t *p = self->panel.genome_scratch_proto;
    if (self->panel.genome_scratch_plant) {
        int *g = self->panel.genome_gauges;
        p[0x4b] = (p[0x4b] & 0xc0) | ((g[0] >> 2) & 0x3f);
        p[0x4c] = (p[0x4c] & 0xc0) | ((g[1] >> 5) & 7) |
                  ((g[2] >> 2) & 0x38);
        p[0x46] = (uint8_t)g[3]; p[0x44] = (uint8_t)g[4];
        p[0x45] = (uint8_t)g[5]; p[0x48] = (uint8_t)g[6];
        p[0x47] = (uint8_t)g[7]; p[0x49] = (uint8_t)g[8];
    }
    /* copy_orgot_genome semantics: member head proto+0x44..0x4c
     * (+ animal inner genes); name/picture/thresholds untouched. */
    memcpy(proto + 0x44, p + 0x44, 9);
    if (inner && !self->panel.genome_scratch_plant)
        memcpy(inner, self->panel.genome_scratch_inner, 58);
    make_species_consistent(proto,
                            self->panel.genome_scratch_plant ? NULL
                                                             : inner);
    self->panel.genome_scratch_valid = false;
    main_loop_lab_edited(self);
    return true;
}

/* Session 28 item 3 (metamorphic): Physics Never Mind/Esc
 * restores the open-time snapshot, but only the fields the
 * dialog can change (arrow rows, erosion gauge, plant limit,
 * days/ticks exponents, and the Set Defaults fields).
 * Restoring the whole SimState rewound gTime/gDay and the
 * population counters to panel-open time while the world
 * members had ticked on -- the same world reached by
 * "open Physics, tick, cancel" disagreed with "tick" alone.
 * Derived values are recomputed by make_physics_consistent
 * at the call sites (gYear derives from current gTime). */
static void main_loop_physics_restore(MainLoop *self) {
    const SimState *snap = &self->panel.physics_snapshot;
    SimState *s = self->sim;
#define RESTORE(f) s->f = snap->f
    RESTORE(gSwimCostExp); RESTORE(gWalkCostExp);
    RESTORE(gWalkUpCostExp); RESTORE(gClimbCostExp);
    RESTORE(gFlyCostExp); RESTORE(gAnimalFoodValueExp);
    RESTORE(gPlantFoodValueExp); RESTORE(gFilterFoodValueExp);
    RESTORE(gFruitFoodValueExp); RESTORE(gNectarFoodValueExp);
    RESTORE(gSeedsFoodValueExp); RESTORE(gPreGestationCostExp);
    RESTORE(gPreGrowthCostExp); RESTORE(gGestationCostExp);
    RESTORE(gGrowthCostExp); RESTORE(gHealingCostExp);
    RESTORE(gToxinHealthCostExp); RESTORE(gPlagueHealthCostExp);
    RESTORE(gOldAgeHealthCostExp);
    RESTORE(gCrowdingHealthCostExp);
    RESTORE(gBattleHealthCostExp); RESTORE(gPlantFoodFactor);
    RESTORE(gPlantEvapFactor); RESTORE(gAnimalNumFactor);
    RESTORE(gPlantNumFactor); RESTORE(gMutationExp);
    RESTORE(gLifeSpanExp); RESTORE(gErosionFactor);
    RESTORE(gDaysPerYearExp); RESTORE(gTicksPerDayExp);
    /* Set Defaults (initialize_laws_of_physics) fields */
    RESTORE(gYearDayLenVar); RESTORE(gYearRainfallVar);
    RESTORE(gYearTempVar); RESTORE(gYearDayLenPeak);
    RESTORE(gYearRainfallPeak); RESTORE(gYearTempPeak);
    RESTORE(gKrillOdds); RESTORE(gSunKrillOdds);
#undef RESTORE
}
/* Session 31: leaving Physics by any route other than Make
 * It So cancels (restore snapshot); Make It So invalidates
 * the snapshot first so close commits. */
static void main_loop_physics_cancel(MainLoop *self) {
    if (self->panel.active == MainPanel_Physics &&
        self->panel.physics_snapshot_valid) {
        main_loop_physics_restore(self);
        make_physics_consistent(self->sim, NULL);
    }
    self->panel.physics_snapshot_valid = false;
}


/* Session 58: _ClosePhysicsDlg accept side-effects
 * (9:0x2dcc), in original order.  Snapshot is the
 * open-time SimState copy.  Session 60: gLastTimePct=1
 * modelled (set only inside the rescale branches, after
 * _DoDayCalculation, as at 9:0x2e42/9:0x2ead). */
static int32_t physics_rescale_time(int32_t t, int32_t new_exp,
                                    int32_t old_exp) {
    unsigned n = (unsigned)new_exp & 0xffu;
    unsigned o = (unsigned)old_exp & 0xffu;
    uint32_t v = (uint32_t)t;
    v = n >= 32 ? 0u : (v << n);
    int32_t sv = (int32_t)v;
    if (o >= 32) return sv < 0 ? -1 : 0;
    return sv >> o; /* arithmetic, as original SAR */
}
static void main_loop_physics_accept(MainLoop *self) {
    SimState *s = self->sim;
    const SimState *snap = &self->panel.physics_snapshot;
    const bool have_snap = self->panel.physics_snapshot_valid;
    make_physics_consistent(s, NULL);
    if (!have_snap) {
        if (self->hooks.physics_accept.fn)
            self->hooks.physics_accept.fn(
                self->hooks.physics_accept.ctx, false,
                s->gLifeSpanExp, s->gLifeSpanExp);
        return;
    }
    if (s->gTicksPerDayExp != snap->gTicksPerDayExp) {
        s->gTime = physics_rescale_time(s->gTime,
                                        s->gTicksPerDayExp,
                                        snap->gTicksPerDayExp);
        do_day_calculation(s);
        s->gLastTimePct = 1;
    }
    if (s->gDaysPerYearExp != snap->gDaysPerYearExp) {
        s->gTime = physics_rescale_time(s->gTime,
                                        s->gDaysPerYearExp,
                                        snap->gDaysPerYearExp);
        do_day_calculation(s);
        s->gLastTimePct = 1;
    }
    const bool time_stuff =
        s->gTicksPerDayExp != snap->gTicksPerDayExp ||
        s->gPreGestationCostExp != snap->gPreGestationCostExp ||
        s->gPreGrowthCostExp != snap->gPreGrowthCostExp ||
        s->gLifeSpanExp != snap->gLifeSpanExp;
    if (self->hooks.physics_accept.fn)
        self->hooks.physics_accept.fn(
            self->hooks.physics_accept.ctx, time_stuff,
            snap->gLifeSpanExp, s->gLifeSpanExp);
    /* Exactly 20 fields mark difficulty custom (0x83e). */
#define DIFF(f) if (s->f != snap->f) s->gDifficultyLevel = 0x83e
    DIFF(gToxinHealthCostExp); DIFF(gPlagueHealthCostExp);
    DIFF(gOldAgeHealthCostExp); DIFF(gCrowdingHealthCostExp);
    DIFF(gBattleHealthCostExp); DIFF(gSwimCostExp);
    DIFF(gWalkCostExp); DIFF(gClimbCostExp);
    DIFF(gFlyCostExp); DIFF(gPreGestationCostExp);
    DIFF(gPreGrowthCostExp); DIFF(gHealingCostExp);
    DIFF(gPlantEvapFactor); DIFF(gPlantFoodFactor);
    DIFF(gAnimalFoodValueExp); DIFF(gPlantFoodValueExp);
    DIFF(gFilterFoodValueExp); DIFF(gFruitFoodValueExp);
    DIFF(gNectarFoodValueExp); DIFF(gSeedsFoodValueExp);
#undef DIFF
}

bool MainLoop_open_panel(MainLoop *self, MainPanel panel) {
    if (panel < MainPanel_None || panel > MainPanel_Rodney)
        return false;
    if (panel == MainPanel_None) {
        MainLoop_close_panel(self);
        return true;
    }
    if (self->panel.active == panel) {
        /* _OpenSpeciesLab already-open: _win_ToTop only, no
         * reload (8:0x18b6); same for other panels here. */
        main_loop_panel_redraw_flag(self, panel, 1);
        return true;
    }
    if (self->panel.active != MainPanel_None) {
        /* Session 28 journey fuzz: switching panels is a close of
         * the previous dialog; clear its open flags (tutor mirrors
         * them) and pending snapshot/scratch, exactly as
         * MainLoop_close_panel does.  Pre-fix the flags stayed set
         * after e.g. Populate -> Census, so the tutor believed the
         * dialog was still open. */
        self->sim->gPopulateDialogOpen = 0;
        self->sim->gBuildWorldDialogOpen = 0;
        self->sim->gPhysicsDialogOpen = 0;
        self->sim->gAnimalGenomeEdOpen = 0;
        self->panel.genome_scratch_valid = false;
        main_loop_physics_cancel(self);
        if (self->panel.opt_stop_held) {
            /* Leaving World Building Options without its
             * Make It So discards the pending locals, as
             * _DoWorldBuildingOptionDLOG's Never Mind does. */
            self->panel.opt_stop_held = false;
            MainLoop_restart_simulation(self);
        }
        main_loop_clear_census_popup(self);
        self->panel.value_popup.open = false;
        self->panel.value_popup_field = -1;
        self->panel.lifeops_popup_pending = false;
        self->panel.world_name_editing = false;
        main_loop_clear_lab_transients(self);
        if (self->panel.active == MainPanel_SpeciesLab)
            main_loop_lab_save_gauges(self); /* _CloseSpeciesLab */
        main_loop_close_window(
            self, MainPanel_window_id(self->panel.active));
        ++self->panel.closes;
    }
    self->panel.active = panel;
    ++self->panel.opens;
    self->species_popup_open = false; /* stale across panels */
    if (panel == MainPanel_Physics) {
        self->panel.physics_snapshot = *self->sim;
        self->panel.physics_snapshot_valid = true;
        self->sim->gPhysicsDialogOpen = 1;
    }
    if (panel == MainPanel_Rodney) {
        self->panel.rod_xmin = -20000;
        self->panel.rod_xmax = 5000;
        self->panel.rod_ymin = -12500;
        self->panel.rod_ymax = 12500;
        memset(self->panel.rod_visited, 0,
               sizeof self->panel.rod_visited);
        self->panel.rod_plotted = 0;
        self->panel.rod_run_max = self->panel.rod_max_iter;
    }
    if (panel == MainPanel_Speciate) {
        /* _ShowSpeciateDLOG 6:0x6aca: kind/source from the
         * hilited orgot, target starts = source.  Guarded
         * on hilite (original dereferences blindly). */
        self->panel.speciate_plant = self->panel.hilite_plant;
        self->panel.speciate_source = self->panel.hilite_species;
        self->panel.speciate_target = self->panel.hilite_species;
        self->panel.speciate_popup_pending = false;
    }
    if (panel == MainPanel_Populate) {
        self->sim->gPopulateDialogOpen = 1;
        /* Seed Where from the live global (session 56), as
         * the dialog locals are seeded on open. */
        if (self->sim->gPopulatePlacement == 0x12 ||
            self->sim->gPopulatePlacement == 0x13 ||
            self->sim->gPopulatePlacement == 0x18)
            self->panel.populate_placement =
                self->sim->gPopulatePlacement;
    }
    if (panel == MainPanel_WorldDesign) {
        self->sim->gBuildWorldDialogOpen = 1;
        /* Name edit starts unseeded; main.c sync seeds the
         * pending text from World.world_name (session 56). */
        self->panel.world_name_editing = false;
        self->panel.world_name_seeded = false;
        snprintf(self->panel.world_name_text,
                 sizeof self->panel.world_name_text, "New World");
        for (int i = 0; i < 9; ++i) self->panel.build_gauges[i] = -1;
        /* Session 28 item 5: seed the pending size from the
         * live world size.  It used to keep whatever a previous
         * (possibly cancelled) dialog left, so Never Mind ->
         * reopen -> Make It So applied the cancelled size.
         * Session 29 item 4: _ShowWorldDesignDLOG normalises a
         * non-code gWorldSize to pending 1 (128x64). */
        self->panel.world_size_code = self->sim->gWorldSize;
        if (self->panel.world_size_code != 0 &&
            self->panel.world_size_code != 1 &&
            self->panel.world_size_code != 4 &&
            self->panel.world_size_code != 0x10)
            self->panel.world_size_code = 1;
    }
    if (panel == MainPanel_WorldOptions) {
        /* _DoWorldBuildingOptionDLOG 5:0xbfaa: _StopSimulation,
         * locals seeded from gShowWorldSteps/gMakeLakes/
         * gThingsToCreate (invalid things normalised to 5),
         * written back only on Make It So (0x2009/fa0d). */
        self->panel.opt_show_steps = self->sim->gShowWorldSteps;
        self->panel.opt_make_lakes = self->sim->gMakeLakes;
        self->panel.opt_things = self->sim->gThingsToCreate;
        if (self->panel.opt_things < 1 ||
            self->panel.opt_things > 5)
            self->panel.opt_things = 5;
        self->panel.opt_stop_held = true;
        MainLoop_stop_simulation(self);
    }
    if (panel == MainPanel_AnimalGenome ||
        panel == MainPanel_PlantGenome) {
        self->sim->gAnimalGenomeEdOpen =
            panel == MainPanel_AnimalGenome ? 1 : 0;
        /* Session 57: the genome editor's kind is the panel's,
         * not whatever BioLab mode was last selected.  Opening
         * Plant Genome while bio.plant_mode was still animal
         * (e.g. --panel plantgenome, or any future direct
         * route) loaded the ANIMAL proto into the plant
         * scratch: the title showed the animal's name, plant
         * fields were decoded from animal bytes, and Make It
         * So silently discarded on the commit guard
         * (scratch_plant != bio.plant_mode).  _OpenPlantGenome
         * / _OpenAnimalGenome are kind-specific, so adopt the
         * panel's kind before loading; the per-frame sync
         * preserves bio.plant_mode, so this sticks. */
        self->panel.bio.plant_mode =
            panel == MainPanel_PlantGenome;
        main_loop_genome_load(self,
                              panel == MainPanel_PlantGenome);
    }
    /* Hunt 7: _OpenCensus* tutor producers (delay 0x96):
     * Diversity 10:0x4e16->0x529, FoodWeb 10:0x713b->0x52c,
     * GenePool 10:0xb5d2->0x530, Graph 10:0x1189->0x533,
     * History 10:0xd4ca->0x535, Mortality 10:0x56fe->0x537,
     * Population 10:0x66c8->0x53a.  Evaluation/Attractor have
     * no open producer (0x4cf is _ProcEvaluation's). */
    switch (panel) {
        case MainPanel_CensusDiversity:
            MainLoop_tutor_response(self, 0x529, 0x96); break;
        case MainPanel_CensusFoodWeb:
            MainLoop_tutor_response(self, 0x52c, 0x96); break;
        case MainPanel_CensusGenePool:
            MainLoop_tutor_response(self, 0x530, 0x96); break;
        case MainPanel_CensusGraph:
            MainLoop_tutor_response(self, 0x533, 0x96); break;
        case MainPanel_CensusHistory:
            MainLoop_tutor_response(self, 0x535, 0x96); break;
        case MainPanel_CensusMortality:
            MainLoop_tutor_response(self, 0x537, 0x96); break;
        case MainPanel_CensusPopulation:
            MainLoop_tutor_response(self, 0x53a, 0x96); break;
        default: break;
    }
    if (panel == MainPanel_GeneOrder) {
        /* _OpenGeneOrder 9:0x620a snapshots the GA globals;
         * edits are live, Never Mind restores this copy. */
        self->panel.gene_saved_alt_ga = self->sim->gUseAlternateGA;
        memcpy(self->panel.gene_saved_meat,
               self->sim->gMeatGeneOrder, 32);
        memcpy(self->panel.gene_saved_leaf,
               self->sim->gLeafGeneOrder, 9);
        self->panel.gene_saved_crossovers =
            self->sim->gNumCrossOvers;
        self->panel.gene_snapshot_valid = true;
    }
    if (panel == MainPanel_SpeciesLab)
        MainLoop_species_lab_reload(self); /* _InitSpeciesLab */
    if (self->input)
        GameInputHandler_set_active_kind(
            self->input, MainPanel_window_kind(panel), true);
    main_loop_open_window(self, MainPanel_window_id(panel));
    main_loop_panel_redraw_flag(self, panel, 1);
    return true;
}

void MainLoop_close_panel(MainLoop *self) {
    if (self->panel.active == MainPanel_None) return;
    self->species_popup_open = false;
    self->sim->gPopulateDialogOpen = 0;
    self->sim->gBuildWorldDialogOpen = 0;
    self->sim->gPhysicsDialogOpen = 0;
    self->sim->gAnimalGenomeEdOpen = 0;
    self->panel.genome_scratch_valid = false;
    main_loop_physics_cancel(self);
    if (self->panel.opt_stop_held) {
        self->panel.opt_stop_held = false;
        MainLoop_restart_simulation(self);
    }
    main_loop_clear_census_popup(self);
    self->panel.value_popup.open = false;
    self->panel.value_popup_field = -1;
    self->panel.lifeops_popup_pending = false;
    self->panel.world_name_editing = false;
    main_loop_clear_lab_transients(self);
    if (self->panel.active == MainPanel_SpeciesLab)
        main_loop_lab_save_gauges(self); /* _CloseSpeciesLab */
    main_loop_close_window(self,
                           MainPanel_window_id(self->panel.active));
    self->panel.active = MainPanel_None;
    ++self->panel.closes;
    if (self->input)
        GameInputHandler_set_active_kind(self->input,
                                         UiWindowKind_Edit, false);
}

void MainLoop_set_hilite(MainLoop *self, bool plant, int species,
                         int member, int32_t number) {
    if (!self) return;
    self->panel.hilite_valid = true;
    self->panel.hilite_plant = plant;
    self->panel.hilite_species = species;
    self->panel.hilite_member = member;
    self->panel.hilite_number = number;
    if (self->sim) self->sim->gHiliteOrgot = 1;
}
void MainLoop_clear_hilite(MainLoop *self) {
    if (!self) return;
    self->panel.hilite_valid = false;
    if (self->sim) self->sim->gHiliteOrgot = 0;
}

void MainLoop_set_panel_species(MainLoop *self, bool plant_mode,
                                const bool present[32], int selected) {
    if (selected < -1) selected = -1;
    if (selected > 31) selected = 31;
    const bool changed = self->panel.bio.plant_mode != plant_mode ||
                         self->panel.bio.species_index != selected;
    /* Session 27: save outgoing gauges while bio still names
     * the outgoing species; overwriting first made reload save
     * them into the NEW species (cross-write corruption). */
    if (changed && self->panel.active == MainPanel_SpeciesLab &&
        self->panel.lab_gauges_loaded)
        main_loop_lab_save_gauges(self);
    self->panel.bio.plant_mode = plant_mode;
    for (int i = 0; i < 32; ++i)
        self->panel.bio.species_present[i] = present && present[i];
    self->panel.bio.species_index = selected;
    /* _InitSpeciesLab on a new species: save outgoing gauges,
     * load the new editor/picture/gauges (session 15).  The
     * per-frame sync in main.c passes the same selection, so
     * this does not reload under the user's edits. */
    if (changed) self->species_popup_open = false;
    if (changed &&
        (self->panel.active == MainPanel_AnimalGenome ||
         self->panel.active == MainPanel_PlantGenome))
        self->panel.genome_scratch_valid = false;
    if (changed && self->panel.active == MainPanel_SpeciesLab)
        MainLoop_species_lab_reload(self);
}

void MainLoop_set_census_counts(MainLoop *self, const uint32_t *counts,
                                size_t count, bool animal_mode) {
    if (count > 64) count = 64;
    if (!counts) count = 0;
    for (size_t i = 0; i < 64; ++i)
        self->panel.census_counts[i] = i < count ? counts[i] : 0;
    self->panel.census_count_count = count;
    self->panel.census_animal_mode = animal_mode;
}

void MainLoop_set_graph_series(MainLoop *self, int series,
                               const uint32_t *values, size_t count) {
    if (series < 0 || series > 3) return;
    if (count > 50) count = 50;
    if (!values) count = 0;
    for (size_t i = 0; i < 50; ++i)
        self->panel.graph_values[series][i] =
            i < count ? values[i] : 0;
    if (count > self->panel.graph_count)
        self->panel.graph_count = count;
}

void MainLoop_record_census_sample(MainLoop *self, uint32_t series0,
                                   uint32_t series1, uint32_t series2,
                                   uint32_t series3) {
    const uint32_t values[4] = {series0, series1, series2, series3};
    if (self->panel.graph_count >= 50) {
        for (int s = 0; s < 4; ++s)
            memmove(&self->panel.graph_values[s][0],
                    &self->panel.graph_values[s][1],
                    49 * sizeof self->panel.graph_values[s][0]);
        self->panel.graph_count = 49;
    }
    for (int s = 0; s < 4; ++s)
        self->panel.graph_values[s][self->panel.graph_count] = values[s];
    ++self->panel.graph_count;
}

void MainLoop_set_census_hooks(MainLoop *self,
                               const CensusProcHooks *hooks) {
    if (hooks)
        self->panel.census_hooks = *hooks;
    else
        CensusProcHooks_init(&self->panel.census_hooks);
    /* Hunt 7: census _Proc* tutor producers (0x52a..0x53c,
     * 0x4cf) fired into an unset hook in shipped main; default
     * to the tutor unless the caller supplied its own. */
    if (!self->panel.census_hooks.tutor.fn) {
        self->panel.census_hooks.tutor.fn = main_loop_census_tutor;
        self->panel.census_hooks.tutor.ctx = self;
    }
    if (!self->panel.census_hooks.show_message.fn) {
        self->panel.census_hooks.show_message.fn =
            main_loop_census_show_message;
        self->panel.census_hooks.show_message.ctx = self;
    }
}
void MainLoop_set_census_overlay_data(MainLoop *self,
                                      const CensusOverlayData *data) {
    if (data) {
        /* Preserve caller-fed evaluation text (session 30
         * item 2): sync rebuilds numeric data each frame,
         * text pointers are fed separately. */
        CensusEvaluationData *ev =
            &self->panel.census_data.evaluation;
        const char *score_label = ev->score_label;
        const char *rating_label = ev->rating_label;
        const char *status_label = ev->status_label;
        const char *rating_title = ev->rating_title;
        const char *status_text = ev->status_text;
        const char *hint = ev->hint;
        self->panel.census_data = *data;
        ev = &self->panel.census_data.evaluation;
        if (!ev->score_label) ev->score_label = score_label;
        if (!ev->rating_label) ev->rating_label = rating_label;
        if (!ev->status_label) ev->status_label = status_label;
        if (!ev->rating_title) ev->rating_title = rating_title;
        /* status_text/hint: NULL is a fed value (session 54:
         * no-life blanks the hint line), so the fed pointers
         * always win over the rebuilt numeric data. */
        ev->status_text = status_text;
        ev->hint = hint;
    } else
        CensusOverlayData_init(&self->panel.census_data);
}

void MainLoop_panel_layout_origin(const MainLoop *self, int fb_width,
                                  int fb_height, int *out_x,
                                  int *out_y) {
    *out_x = self->panel.origin_x;
    *out_y = self->panel.origin_y;
    if (self->panel.origin_explicit ||
        self->panel.active == MainPanel_None ||
        !self->panel.windows || fb_width <= 0 || fb_height <= 0)
        return;
    const WindowDef *window = WingalfWindows_find(
        self->panel.windows,
        (int)MainPanel_window_kind(self->panel.active));
    if (!window) return;
    int min_x = 0, min_y = 0, max_x = -1, max_y = -1;
    bool any = false;
    for (size_t i = 0; i < window->objects.size; ++i) {
        const ObjectDef *o = &window->objects.data[i];
        if (!o->rect_resolved) continue;
        if (!any) {
            min_x = o->client_rect[0];
            min_y = o->client_rect[1];
            max_x = o->client_rect[2];
            max_y = o->client_rect[3];
            any = true;
        } else {
            if (o->client_rect[0] < min_x) min_x = o->client_rect[0];
            if (o->client_rect[1] < min_y) min_y = o->client_rect[1];
            if (o->client_rect[2] > max_x) max_x = o->client_rect[2];
            if (o->client_rect[3] > max_y) max_y = o->client_rect[3];
        }
    }
    if (!any) return;
    /* client_rect right/bottom are inclusive. */
    const int bbox_w = max_x - min_x + 1;
    const int bbox_h = max_y - min_y + 1;
    /* Session 12 expansion: at the authored 640x480 surface a
     * census panel sits at its WINGALF header-rect origin
     * (header words 0/1 = left/top [H]) when the whole client
     * bbox then fits; smaller surfaces keep session-11
     * centring.  Origin is header origin minus bbox min so
     * client_rect coords land at authored positions. */
    CensusWindowKind census_kind;
    if (fb_width >= 640 && fb_height >= 480 &&
        MainPanel_census_kind(self->panel.active, &census_kind)) {
        const int ax = window->header[0] - min_x;
        const int ay = window->header[1] - min_y;
        if (window->header[0] >= 0 && window->header[1] >= 0 &&
            ax + min_x >= 0 && ay + min_y >= 0 &&
            ax + max_x < fb_width && ay + max_y < fb_height) {
            *out_x = ax;
            *out_y = ay;
            return;
        }
    }
    *out_x = (fb_width - bbox_w) / 2 - min_x;
    *out_y = (fb_height - bbox_h) / 2 - min_y;
}


/* --- Session 30 item 1: no-data fallback dialogs ----------------
 * Without the user's WINGALF window definitions the World
 * Design / World Building Options panels drew nothing
 * (draw_failures++, invisible but open).  Reconstructed
 * geometry, labelled as such: one rect table drives both
 * the fallback draw and hit-testing (main.c registers these
 * objects when the authored definition is absent), so the
 * control drawn is the control clicked.  Labels are the
 * authored dialog's English names from the evidence notes;
 * exact layout/pixels are not original. */
typedef struct { int id, x, y, w, h; } FallbackObject;
static const FallbackObject kFallbackOptions[] = {
    {0x2002, 40, 48, 360, 26},   /* show world steps toggle */
    {0x2003, 40, 84, 360, 26},   /* make lakes toggle */
    {0x2004, 40, 144, 360, 20},  /* things 1..5 */
    {0x2005, 40, 166, 360, 20},
    {0x2006, 40, 188, 360, 20},
    {0x2007, 40, 210, 360, 20},
    {0x2008, 40, 232, 360, 20},
    {0x200a, 40, 276, 170, 30},  /* Never Mind (left, authored) */
    {0x2009, 230, 276, 170, 30}, /* Make It So (right) */
};
static const FallbackObject kFallbackDesign[] = {
    /* Session 56: bars start at x=205 (was 190) so the
     * "Regional Weather Variation" label fits left of its
     * bar instead of being overpainted by it. */
    {0x21c, 205, 44, 205, 18}, {0x21d, 205, 68, 205, 18},
    {0x21e, 205, 92, 205, 18}, {0x21f, 205, 116, 205, 18},
    {0x220, 205, 140, 205, 18}, {0x221, 205, 164, 205, 18},
    {0x222, 205, 188, 205, 18}, {0x223, 205, 212, 205, 18},
    {0x224, 205, 236, 205, 18},
    /* Session 56: New World Name field (authored 0x226),
     * missing from the fallback before. */
    {0x226, 205, 264, 205, 26},
    {0x20d, 30, 304, 105, 26}, {0x20e, 145, 304, 105, 26},
    {0x20f, 260, 304, 105, 26}, {0x210, 375, 304, 105, 26},
    {0x211, 30, 342, 200, 30},  /* Never Mind */
    {0x212, 280, 342, 200, 30}, /* Make It So */
};
static void fallback_box_size(MainPanel panel, int *w, int *h) {
    if (panel == MainPanel_WorldOptions) { *w = 440; *h = 330; }
    else { *w = 520; *h = 384; } /* +name row (session 56) */
}
int MainLoop_fallback_object(MainPanel panel, int index,
                             RectI *out_rect) {
    const FallbackObject *table;
    int count;
    if (panel == MainPanel_WorldOptions) {
        table = kFallbackOptions;
        count = (int)(sizeof kFallbackOptions /
                      sizeof kFallbackOptions[0]);
    } else if (panel == MainPanel_WorldDesign) {
        table = kFallbackDesign;
        count = (int)(sizeof kFallbackDesign /
                      sizeof kFallbackDesign[0]);
    } else {
        return -1;
    }
    if (index < 0 || index >= count) return -1;
    if (out_rect)
        *out_rect = RectI_make(table[index].x, table[index].y,
                               table[index].x + table[index].w - 1,
                               table[index].y + table[index].h - 1);
    return table[index].id;
}
static bool main_loop_fallback_rect(const MainLoop *self,
                                    MainPanel panel, int object_id,
                                    RectI *out) {
    for (int i = 0;; ++i) {
        RectI r;
        const int id = MainLoop_fallback_object(panel, i, &r);
        if (id < 0) return false;
        if (id == object_id) {
            *out = RectI_make(self->panel.origin_x + r.left,
                              self->panel.origin_y + r.top,
                              self->panel.origin_x + r.right,
                              self->panel.origin_y + r.bottom);
            return true;
        }
    }
}
static void fallback_text_bg(Framebuffer *fb,
                             const ResolvedFont *font, int x, int y,
                             const char *text, uint8_t bg) {
    draw_text_clipped(fb, RectI_make(0, 0, fb->width - 1,
                                     fb->height - 1),
                      x, y, sl_string_view(text), font, 0,
                      sl_optional_u8_some(bg));
}
static void fallback_text(Framebuffer *fb, const ResolvedFont *font,
                          int x, int y, const char *text) {
    fallback_text_bg(fb, font, x, y, text, 7);
}
static void fallback_button(Framebuffer *fb,
                            const ResolvedFont *font, RectI r,
                            const char *label, bool selected) {
    Framebuffer_fill_rect(fb, r.left, r.top, r.right - r.left + 1,
                          r.bottom - r.top + 1, selected ? 14 : 15);
    panel_outline_rect(fb, r, 0, selected ? 2 : 1);
    /* Session 56: label background must match the button
     * face (15/14), not the panel grey (7); the hardcoded
     * grey drew a highlight box behind every button label. */
    fallback_text_bg(fb, font, r.left + 8, r.top + 5, label,
                     selected ? 14 : 15);
}
static bool main_loop_draw_fallback_panel(MainLoop *self,
                                          Framebuffer *fb,
                                          MainPanel panel) {
    int bw, bh;
    fallback_box_size(panel, &bw, &bh);
    const int ox = (fb->width - bw) / 2;
    const int oy = (fb->height - bh) / 2;
    self->panel.origin_x = ox;
    self->panel.origin_y = oy;
    if (self->input)
        GameInputHandler_set_active_origin(self->input, ox, oy);
    self->panel.surface_w = fb->width;
    self->panel.surface_h = fb->height;
    const int dy = oy + self->panel.draw_offset_y;
    Framebuffer_fill_rect(fb, ox, dy, bw, bh, 7);
    panel_outline_rect(fb, RectI_make(ox, dy, ox + bw - 1,
                                      dy + bh - 1), 0, 2);
    ResolvedFont font = embedded_font();
    char line[128];
    if (panel == MainPanel_WorldOptions) {
        fallback_text(fb, &font, ox + 24, dy + 14,
                      "World Building Options");
        RectI r;
        main_loop_fallback_rect(self, panel, 0x2002, &r);
        r.top += self->panel.draw_offset_y;
        r.bottom += self->panel.draw_offset_y;
        snprintf(line, sizeof line, "Show Steps: %s",
                 self->panel.opt_show_steps != 0 ? "Yes" : "No");
        fallback_button(fb, &font, r, line,
                        self->panel.opt_show_steps != 0);
        main_loop_fallback_rect(self, panel, 0x2003, &r);
        r.top += self->panel.draw_offset_y;
        r.bottom += self->panel.draw_offset_y;
        snprintf(line, sizeof line, "Lake Size: %s",
                 self->panel.opt_make_lakes == 1 ? "Large"
                                                  : "Small");
        fallback_button(fb, &font, r, line,
                        self->panel.opt_make_lakes == 1);
        fallback_text(fb, &font, ox + 40, dy + 122,
                      "Create the Environment's:");
        static const char *kThings[5] = {
            "Temperature Zones", "Moisture Zones",
            "Rivers and Lakes", "Artifacts", "Everything"};
        for (int i = 0; i < 5; ++i) {
            main_loop_fallback_rect(self, panel, 0x2004 + i, &r);
            r.top += self->panel.draw_offset_y;
            r.bottom += self->panel.draw_offset_y;
            snprintf(line, sizeof line, "%s %s",
                     self->panel.opt_things == i + 1 ? "(*)" : "( )",
                     kThings[i]);
            fallback_button(fb, &font, r, line,
                            self->panel.opt_things == i + 1);
        }
        main_loop_fallback_rect(self, panel, 0x2009, &r);
        r.top += self->panel.draw_offset_y;
        r.bottom += self->panel.draw_offset_y;
        fallback_button(fb, &font, r, "Make It So", false);
        main_loop_fallback_rect(self, panel, 0x200a, &r);
        r.top += self->panel.draw_offset_y;
        r.bottom += self->panel.draw_offset_y;
        fallback_button(fb, &font, r, "Never Mind", false);
    } else {
        fallback_text(fb, &font, ox + 24, dy + 14, "World Design");
        static const char *kGauges[9] = {
            "World Average Temp.", "Regional Weather Variation",
            "World Average Moisture", "Rivers And Lakes",
            "Mountains", "Toxins", "Mutagens", "Food Sources",
            "Barriers"};
        const int live[9] = {
            self->sim->gTempPct, self->sim->gRegionalPct,
            self->sim->gHumidPct, self->sim->gWaterPct,
            self->sim->gMountainsPct, self->sim->gToxinsPct,
            self->sim->gMutagensPct, self->sim->gFoodPct,
            self->sim->gWallsPct};
        for (int i = 0; i < 9; ++i) {
            RectI r;
            main_loop_fallback_rect(self, panel, 0x21c + i, &r);
            r.top += self->panel.draw_offset_y;
            r.bottom += self->panel.draw_offset_y;
            fallback_text(fb, &font, ox + 24, r.top + 3,
                          kGauges[i]);
            Framebuffer_fill_rect(fb, r.left, r.top,
                                  r.right - r.left + 1,
                                  r.bottom - r.top + 1, 15);
            int v = self->panel.build_gauges[i] >= 0
                        ? self->panel.build_gauges[i]
                        : live[i];
            if (v < 0) v = 0;
            if (v > 0x40) v = 0x40;
            Framebuffer_fill_rect(
                fb, r.left, r.top,
                (r.right - r.left + 1) * v / 0x40,
                r.bottom - r.top + 1, 14);
            panel_outline_rect(fb, r, 0, 1);
            snprintf(line, sizeof line, "%d", v);
            fallback_text(fb, &font, r.right + 10, r.top + 3, line);
        }
        {
            RectI r;
            main_loop_fallback_rect(self, panel, 0x226, &r);
            r.top += self->panel.draw_offset_y;
            r.bottom += self->panel.draw_offset_y;
            fallback_text(fb, &font, ox + 24, r.top + 6,
                          "New World Name:");
            Framebuffer_fill_rect(fb, r.left, r.top,
                                  r.right - r.left + 1,
                                  r.bottom - r.top + 1, 15);
            panel_outline_rect(fb, r, 0,
                               self->panel.world_name_editing ? 2
                                                              : 1);
            snprintf(line, sizeof line, "%s%s",
                     self->panel.world_name_text,
                     self->panel.world_name_editing ? "_" : "");
            fallback_text_bg(fb, &font, r.left + 8, r.top + 6,
                             line, 15);
        }
        static const char *kSizes[4] = {"Tiny", "Small", "Medium",
                                        "Large"};
        static const int kCodes[4] = {0, 1, 4, 0x10};
        for (int i = 0; i < 4; ++i) {
            RectI r;
            main_loop_fallback_rect(self, panel, 0x20d + i, &r);
            r.top += self->panel.draw_offset_y;
            r.bottom += self->panel.draw_offset_y;
            fallback_button(fb, &font, r, kSizes[i],
                            self->panel.world_size_code ==
                                kCodes[i]);
        }
        RectI r;
        main_loop_fallback_rect(self, panel, 0x211, &r);
        r.top += self->panel.draw_offset_y;
        r.bottom += self->panel.draw_offset_y;
        fallback_button(fb, &font, r, "Never Mind", false);
        main_loop_fallback_rect(self, panel, 0x212, &r);
        r.top += self->panel.draw_offset_y;
        r.bottom += self->panel.draw_offset_y;
        fallback_button(fb, &font, r, "Make It So", false);
    }
    ++self->panel.draws;
    main_loop_panel_redraw_flag(self, panel, 0);
    return true;
}

/* Session 30 item 5: authored-only panels (labs, census,
 * populate, physics, genomes) opened without the user's
 * WINGALF definitions drew nothing -- invisible but open.
 * Draw a framed, labelled placeholder instead: it names
 * the panel, says what data is missing and how to close
 * it.  No controls are registered for it (nothing drawn
 * is clickable, nothing clickable is undrawn); Esc closes
 * through the normal panel-key path.  Reconstructed
 * chrome, not original pixels. */
static const char *main_loop_panel_title(MainPanel panel) {
    switch (panel) {
        case MainPanel_BioLab: return "The Biology Lab";
        case MainPanel_SpeciesLab: return "Species Lab";
        case MainPanel_ClimateLab: return "The Climate Lab";
        case MainPanel_CensusGraph: return "Graphs";
        case MainPanel_CensusDiversity: return "Diversity";
        case MainPanel_CensusEvaluation: return "Evaluation";
        case MainPanel_CensusGenePool: return "Gene Pool";
        case MainPanel_CensusAttractor:
            return "Population Interaction";
        case MainPanel_CensusMortality: return "Mortality";
        case MainPanel_CensusPopulation: return "Population";
        case MainPanel_CensusFoodWeb: return "Food Web";
        case MainPanel_CensusHistory: return "History";
        case MainPanel_Populate: return "Populate";
        case MainPanel_WorldDesign: return "World Design";
        case MainPanel_Physics: return "The Laws of Physics";
        case MainPanel_AnimalGenome: return "Animal Genome";
        case MainPanel_PlantGenome: return "Plant Genome";
        case MainPanel_WorldOptions:
            return "World Building Options";
        case MainPanel_PhenotypeAnimal:
        case MainPanel_PhenotypePlant: return "Phenotype";
        case MainPanel_VariablesAnimal:
        case MainPanel_VariablesPlant: return "Orgot Variables";
        case MainPanel_GeneOrder: return "Gene Order";
        case MainPanel_Speciate: return "Speciate";
        case MainPanel_Fund: return "Fund";
        case MainPanel_Rodney: return "Rodney's Window";
        case MainPanel_None: return "";
    }
    return "";
}
static bool main_loop_draw_nodata_panel(MainLoop *self,
                                        Framebuffer *fb,
                                        MainPanel panel) {
    int bw = 440, bh = 200;
    if (bw > fb->width) bw = fb->width;
    if (bh > fb->height) bh = fb->height;
    if (bw < 8 || bh < 8) return false;
    const int ox = (fb->width - bw) / 2;
    const int oy = (fb->height - bh) / 2;
    self->panel.origin_x = ox;
    self->panel.origin_y = oy;
    if (self->input)
        GameInputHandler_set_active_origin(self->input, ox, oy);
    self->panel.surface_w = fb->width;
    self->panel.surface_h = fb->height;
    const int dy = oy + self->panel.draw_offset_y;
    Framebuffer_fill_rect(fb, ox, dy, bw, bh, 7);
    panel_outline_rect(fb, RectI_make(ox, dy, ox + bw - 1,
                                      dy + bh - 1), 0, 2);
    /* Title bar, like the authored panels' grey strip. */
    Framebuffer_fill_rect(fb, ox + 2, dy + 2, bw - 4, 22, 8);
    ResolvedFont font = embedded_font();
    draw_text_clipped(
        fb, RectI_make(ox, dy, ox + bw - 1, dy + bh - 1),
        ox + 16, dy + 6,
        sl_string_view(main_loop_panel_title(panel)), &font, 0,
        sl_optional_u8_some(8));
    static const char *kLines[] = {
        "This panel is drawn from your SimLife data",
        "(WINGALF.DAT window definitions), which is",
        "not loaded.  Start with --data pointing at",
        "your SimLife disc, folder or SIMLIFEW.EXE.",
        "",
        "Esc closes this panel.",
    };
    for (size_t i = 0; i < sizeof kLines / sizeof kLines[0];
         ++i) {
        const int y = dy + 44 + (int)i * 20;
        if (y + 14 > dy + bh) break;
        fallback_text(fb, &font, ox + 24, y, kLines[i]);
    }
    ++self->panel.draws;
    main_loop_panel_redraw_flag(self, panel, 0);
    return true;
}
/* _DirtyLog64x (daily.c); declared here to avoid pulling
 * daily.h into the panel layer. */
int32_t dirty_log64x(uint32_t value);

/* Session 58: Animal Genome custom objects (type 0x01),
 * which draw_window leaves blank: the eight preference
 * species tiles 0xe5d..0xe64 and the Max Size / Energy
 * bars 0xe57/0xe58.  Evidence: _win_DrawAnimalGenomeWindow
 * 8:0x642e and its preference drawer FUN_1038_635e
 * (8:0x635e).  Preference byte = scratch inner +0x2d+i
 * (bits 7-6 sign, bit5 kind 1=animal, bits 4-0 species):
 * active (bit7 set) draws the species tile when the index
 * is inside the live species count, else the empty tile
 * (5 animal / 6 plant); ignore (bit7 clear) always draws
 * the empty tile for its kind bit.  Max Size fill width =
 * box_width * _ComputeWeight(scratch,1,0) / 0x11bc;
 * Energy recomputes _ComputeBaselineEnergy on the scratch
 * (as the original does each draw) and fills
 * box_width * _DirtyLog64x(inner word +0x14) / 0x406,
 * both colour 2.  The original does not clamp the fill;
 * the port clamps to the box so an extreme genome cannot
 * paint over the labels (labelled deviation, only
 * reachable past the original's own scale). */
static void main_loop_draw_animal_genome_custom(
    MainLoop *self, Framebuffer *fb, const PanelTileHook *hook,
    PanelStats *stats) {
    if (!self->panel.genome_scratch_valid ||
        self->panel.genome_scratch_plant)
        return;
    uint8_t *sp = self->panel.genome_scratch_proto;
    uint8_t *si = self->panel.genome_scratch_inner;
    const int dy = self->panel.draw_offset_y;
    for (int i = 0; i < 8; ++i) {
        RectI r;
        RectI_init(&r);
        if (!main_loop_panel_object_rect(
                self, MainPanel_AnimalGenome, 0xe5d + i, &r))
            continue;
        const uint8_t b = si[0x2d + i];
        const bool animal = (b & 0x20) != 0;
        const int idx = b & 0x1f;
        const int count = animal
            ? self->panel.census_state.num_animal_species
            : self->panel.census_state.num_plant_species;
        const int tile =
            (b & 0x80) && idx < count
                ? census_species_tile_id(animal, idx)
                : census_empty_tile_id(animal);
        /* 16x16 tile centred in the 18x18 box (+1,+1;
         * _DrawTileAtObj inset unproven). */
        panel_draw_tile(fb, hook, tile, r.left + 1,
                        r.top + dy + 1, stats);
    }
    {
        static const int kBar[2] = {0xe57, 0xe58};
        const uint32_t weight =
            compute_weight(sp + 0x28, si, 1, 0);
        compute_baseline_energy(sp + 0x28, si);
        const uint16_t baseline =
            (uint16_t)(si[0x14] | (si[0x15] << 8));
        const int32_t energy = dirty_log64x(baseline);
        for (int i = 0; i < 2; ++i) {
            RectI r;
            RectI_init(&r);
            if (!main_loop_panel_object_rect(
                    self, MainPanel_AnimalGenome, kBar[i], &r))
                continue;
            const int bw = r.right - r.left + 1;
            const int bh = r.bottom - r.top + 1;
            if (bw <= 0 || bh <= 0) continue;
            /* _win_ClearObjArea, then the colour-2 fill. */
            Framebuffer_fill_rect(fb, r.left, r.top + dy, bw,
                                  bh, 15);
            int64_t fill = i == 0
                ? (int64_t)bw * (int64_t)weight / 0x11bc
                : (int64_t)bw * (int64_t)energy / 0x406;
            if (fill < 0) fill = 0;
            if (fill > bw) fill = bw;
            if (fill > 0)
                Framebuffer_fill_rect(fb, r.left, r.top + dy,
                                      (int)fill, bh, 2);
        }
    }
}

bool MainLoop_draw_active_panel(MainLoop *self, Framebuffer *fb,
                                DrawContext *ctx,
                                const PanelTileHook *hook,
                                HitRectVec *hits) {
    const MainPanel panel = self->panel.active;
    if (panel == MainPanel_None) return false;
    const WindowDef *window =
        self->panel.windows
            ? WingalfWindows_find(
                  self->panel.windows,
                  (int)MainPanel_window_kind(panel))
            : NULL;
    if (!fb) {
        ++self->panel.draw_failures;
        return false;
    }
    if (!window) {
        /* Session 30 item 1: reconstructed fallback so the
         * build dialogs are visible and clickable without
         * the user's WINGALF definitions.  Item 5: every
         * other panel gets a visible labelled placeholder
         * instead of drawing nothing. */
        if (panel == MainPanel_WorldDesign ||
            panel == MainPanel_WorldOptions)
            return main_loop_draw_fallback_panel(self, fb, panel);
        return main_loop_draw_nodata_panel(self, fb, panel);
    }
    if (!ctx) {
        ++self->panel.draw_failures;
        return false;
    }
    DrawStats draw_stats;
    DrawStats_init(&draw_stats);
    PanelStats stats;
    PanelStats_init(&stats);
    /* Auto-layout unless explicit; stored back so click
     * geometry uses the drawn origin (session 11). */
    int ox, oy;
    MainLoop_panel_layout_origin(self, fb->width, fb->height, &ox,
                                 &oy);
    self->panel.origin_x = ox;
    self->panel.origin_y = oy;
    /* Hunt 4: hit-testing translates surface clicks by the
     * drawn origin; keep the input handler in sync. */
    if (self->input)
        GameInputHandler_set_active_origin(self->input, ox, oy);
    self->panel.surface_w = fb->width;
    self->panel.surface_h = fb->height;
    /* Session 27: authored origin + menu-bar offset for
     * drawing; input origin above stays authored so shim
     * coords (surface - menu height) hit the drawn panel. */
    oy += self->panel.draw_offset_y;
    /* Session 13: background census windows (Shift-kept open)
     * draw first, foreground panel overpaints.  Overlay kinds
     * only; graph/diversity keep their dedicated draws when
     * foreground.  Same authored origin [H z-order/origin]. */
    {
        CensusWindowKind active_kind;
        if (MainPanel_census_kind(panel, &active_kind)) {
            CensusWindowDrawItem items[9];
            int n = 0;
            CensusOverlayData shared = self->panel.census_data;
            if (hook) shared.tile_hook = hook;
            for (size_t i = 0; i < self->open_windows.size && n < 9;
                 ++i) {
                const MainPanel bg = MainPanel_from_window_kind(
                    (UiWindowKind)(self->open_windows.data[i] >> 8));
                CensusWindowKind bg_kind;
                if (bg == panel || bg == MainPanel_None ||
                    !MainPanel_census_kind(bg, &bg_kind) ||
                    bg == MainPanel_CensusGraph ||
                    bg == MainPanel_CensusDiversity)
                    continue;
                const WindowDef *bg_win = WingalfWindows_find(
                    self->panel.windows,
                    (int)MainPanel_window_kind(bg));
                if (!bg_win) continue;
                items[n].kind = bg_kind;
                items[n].window = bg_win;
                items[n].origin_x = ox;
                items[n].origin_y = oy;
                items[n].foreground = false;
                items[n].data = NULL;
                ++n;
            }
            if (n > 0)
                draw_census_windows(fb, ctx, items, n, &shared,
                                    &draw_stats, &stats, hits);
        }
    }
    switch (panel) {
        case MainPanel_BioLab:
            draw_biolab_window(fb, ctx, window, ox, oy, &self->panel.bio,
                               hook, &draw_stats, &stats, hits);
            break;
        case MainPanel_SpeciesLab:
            for (int part = 0; part < 3; ++part)
                self->panel.bio.picture[part] =
                    self->panel.lab_picture[part];
            self->panel.bio.has_picture =
                self->panel.bio.species_index >= 0;
            if (self->panel.lab_editor_loaded) {
                draw_species_lab_window_editor(
                    fb, ctx, window, ox, oy, &self->panel.bio,
                    &self->panel.lab_editor, hook, &draw_stats,
                    &stats, hits);
                if (self->panel.lab_icon_popup_open) {
                    /* Icon popup grid (case 0x2d): animal
                     * 8x8 / plant 4x8 library icons
                     * (_win_DrawIconSelectWindow 8:0x0000,
                     * 18 px cells; session 23 item 5).  Drawn
                     * over the icon canvas rect (0xd2f, the
                     * same rect the pick handler maps);
                     * session 45: this used 0xd24 (the 19x19
                     * seeds part icon), so 64 full tiles were
                     * stamped into 2px cells over the
                     * seeds/flowers labels.  Exact popup
                     * pixels/position remain reconstructed. */
                    RectI canvas;
                    RectI_init(&canvas);
                    if (main_loop_panel_object_rect(
                            self, panel, 0xd2f, &canvas) &&
                        canvas.right - canvas.left >= 15 &&
                        canvas.bottom - canvas.top >= 15) {
                        const int cols =
                            self->panel.bio.plant_mode ? 4 : 8;
                        const int gx = canvas.left;
                        const int gy = canvas.top +
                                       self->panel.draw_offset_y;
                        const int cw = (canvas.right - canvas.left +
                                        1) /
                                       cols;
                        const int chh = (canvas.bottom - canvas.top +
                                         1) /
                                        8;
                        Framebuffer_fill_rect(fb, gx, gy, cw * cols,
                                              chh * 8, 15);
                        for (int i = 0; i <= cols; ++i)
                            Framebuffer_fill_rect(
                                fb, gx + i * cw, gy, 1, chh * 8, 0);
                        for (int i = 0; i <= 8; ++i)
                            Framebuffer_fill_rect(
                                fb, gx, gy + i * chh, cw * cols, 1,
                                0);
                        if (hook && hook->fn) {
                            /* Library tile ids, as installed by
                             * the pick: animal src
                             * (choice+0xc0)*2, plant src
                             * (choice+0xe0)*4 (session 23 item
                             * 5).  Session 45: the raw choice
                             * index was drawn, i.e. unrelated
                             * bank tiles.  Centre the 16px tile
                             * in its cell (plant cells are
                             * wider than the tile). */
                            for (int gy2 = 0; gy2 < 8; ++gy2)
                                for (int gx2 = 0; gx2 < cols; ++gx2) {
                                    const int choice =
                                        gy2 * cols + gx2;
                                    const int tile =
                                        MainLoop_library_icon_tile(
                                            self->panel.bio
                                                .plant_mode,
                                            choice);
                                    hook->fn(
                                        hook->ctx, tile, fb,
                                        gx + gx2 * cw +
                                            (cw > 16 ? (cw - 16) / 2
                                                     : 1),
                                        gy + gy2 * chh +
                                            (chh > 16 ? (chh - 16) / 2
                                                      : 1));
                                }
                        }
                        if (self->panel.lab_icon_choice >= 0) {
                            const int cx =
                                self->panel.lab_icon_choice % cols;
                            const int cy =
                                self->panel.lab_icon_choice / cols;
                            if (cy < 8)
                                panel_outline_rect(
                                    fb,
                                    RectI_make(gx + cx * cw + 1,
                                               gy + cy * chh + 1,
                                               gx + (cx + 1) * cw - 1,
                                               gy + (cy + 1) * chh - 1),
                                    12, 2);
                        }
                    }
                }
            }
            else
                draw_species_lab_window(fb, ctx, window, ox, oy,
                                        &self->panel.bio, hook,
                                        &draw_stats, &stats, hits);
            break;
        case MainPanel_ClimateLab: {
            ClimateLabPattern pattern;
            pattern.var[0] = self->sim ? self->sim->gYearDayLenVar : 0;
            pattern.var[1] =
                self->sim ? self->sim->gYearRainfallVar : 0;
            pattern.var[2] = self->sim ? self->sim->gYearTempVar : 0;
            pattern.peak[0] =
                self->sim ? self->sim->gYearDayLenPeak : 0;
            pattern.peak[1] =
                self->sim ? self->sim->gYearRainfallPeak : 0;
            pattern.peak[2] =
                self->sim ? self->sim->gYearTempPeak : 0;
            draw_climate_lab_window(fb, ctx, window, ox, oy, hook,
                                    &pattern, &draw_stats, &stats,
                                    hits);
            break;
        }
        case MainPanel_CensusGraph: {
            GraphSeries series[4];
            for (int s = 0; s < 4; ++s) {
                GraphSeries_init(&series[s]);
                series[s].values = self->panel.graph_values[s];
                series[s].count = self->panel.graph_count;
                series[s].color = kCensusGraphColors[s];
                series[s].visible = self->panel.graph_count > 0;
            }
            draw_census_graph_window(fb, ctx, window, ox, oy, series, 4,
                                     0, &draw_stats, &stats, hits);
            break;
        }
        case MainPanel_CensusDiversity:
            draw_census_diversity_window(
                fb, ctx, window, ox, oy, self->panel.census_counts,
                self->panel.census_count_count,
                self->panel.census_animal_mode, &draw_stats, &stats,
                hits);
            break;
        case MainPanel_CensusEvaluation:
        case MainPanel_CensusGenePool:
        case MainPanel_CensusAttractor:
        case MainPanel_CensusMortality:
        case MainPanel_CensusPopulation:
        case MainPanel_CensusFoodWeb:
        case MainPanel_CensusHistory: {
            CensusWindowKind kind;
            if (MainPanel_census_kind(panel, &kind)) {
                /* census_data.tile_hook is borrowed; the draw
                 * hook argument wins when supplied. */
                CensusOverlayData data = self->panel.census_data;
                if (hook) data.tile_hook = hook;
                draw_census_overlay_window(fb, ctx, window, ox, oy,
                                           kind, &data, &draw_stats,
                                           &stats, hits);
            }
            break;
        }
        case MainPanel_Populate:
        case MainPanel_WorldDesign:
        case MainPanel_WorldOptions:
        case MainPanel_Physics:
        case MainPanel_PlantGenome:
        case MainPanel_PhenotypeAnimal:
        case MainPanel_PhenotypePlant:
        case MainPanel_VariablesAnimal:
        case MainPanel_VariablesPlant:
        case MainPanel_GeneOrder:
        case MainPanel_Fund:
            /* Session 18: dialog windows draw their authored
             * WINGALF objects (draw_window base path). */
            draw_window(fb, ctx, window, ox, oy, &draw_stats, hits);
            break;
        case MainPanel_Rodney: {
            draw_window(fb, ctx, window, ox, oy, &draw_stats, hits);
            /* _win_DrawRodneyWindow 5:0xb61c + render loop
             * 5:0xb730: random-order fixed-point Mandelbrot
             * (x10000), escape |z|^2>39999, interior colour
             * 15 else (iter-1)*16/(run_max-1).  Port plots
             * a budget per draw so Done/Restart stay live;
             * CRT rand draws are the shared stream. */
            RectI cr;
            RectI_init(&cr);
            if (main_loop_panel_object_rect(
                    self, MainPanel_Rodney, 0x3502, &cr)) {
                MainPanelState *rp = &self->panel;
                const int total = 270 * 135;
                int budget = 6000;
                while (budget-- > 0 && rp->rod_plotted < total) {
                    int idx = self->panel.lab_hooks.rng
                        ? (int)((int32_t)SimRng_random(self->panel.lab_hooks.rng) *
                                total / 32767)
                        : rp->rod_plotted;
                    if (idx < 0) idx = 0;
                    if (idx >= total) idx = total - 1;
                    while (rp->rod_visited[idx] & 0x80)
                        idx = (idx + 1) % total;
                    const int px = idx % 270, py = idx / 270;
                    const int32_t cx = rp->rod_xmin +
                        (rp->rod_xmax - rp->rod_xmin) * px / 269;
                    const int32_t cy = rp->rod_ymax -
                        (rp->rod_ymax - rp->rod_ymin) * py / 134;
                    int32_t zx = 0, zy = 0;
                    int iter = 0;
                    while (iter < rp->rod_run_max) {
                        const int64_t x2 =
                            (int64_t)zx * zx / 10000;
                        const int64_t y2 =
                            (int64_t)zy * zy / 10000;
                        if (x2 + y2 > 39999) break;
                        const int32_t nzy = (int32_t)(
                            2 * (int64_t)zx * zy / 10000 + cy);
                        zx = (int32_t)(x2 - y2 + cx);
                        zy = nzy;
                        ++iter;
                    }
                    const int colour =
                        iter >= rp->rod_run_max ? 15
                        : rp->rod_run_max > 1
                            ? (iter > 0 ? iter - 1 : 0) * 16 /
                                  (rp->rod_run_max - 1)
                            : 0;
                    rp->rod_visited[idx] =
                        (uint8_t)(0x80 | (colour & 0x1f));
                    ++rp->rod_plotted;
                }
                const int dy = self->panel.draw_offset_y;
                const int cw = cr.right - cr.left;
                const int ch = cr.bottom - cr.top;
                for (int py = 0; py < 135; ++py)
                    for (int px = 0; px < 270; ++px) {
                        const uint8_t v =
                            rp->rod_visited[py * 270 + px];
                        if (!(v & 0x80)) continue;
                        Framebuffer_fill_rect(
                            fb, cr.left + px * cw / 270,
                            cr.top + dy + py * ch / 135,
                            cw / 270 + 1, ch / 135 + 1,
                            (uint8_t)(v & 0x1f));
                    }
            }
            break;
        }
        case MainPanel_Speciate: {
            draw_window(fb, ctx, window, ox, oy, &draw_stats, hits);
            /* _win_DrawSpeciateWindow 6:0x6a3e: source icon
             * 0x901, target icon 0x907 (type-1 custom). */
            const int dy = self->panel.draw_offset_y;
            const struct { int obj, species; } icons[2] = {
                {0x901, self->panel.speciate_source},
                {0x907, self->panel.speciate_target}};
            for (int i = 0; i < 2; ++i) {
                RectI r;
                RectI_init(&r);
                if (!main_loop_panel_object_rect(
                        self, MainPanel_Speciate, icons[i].obj,
                        &r))
                    continue;
                panel_draw_tile(
                    fb, hook,
                    census_species_tile_id(
                        !self->panel.speciate_plant,
                        icons[i].species),
                    r.left, r.top + dy, &stats);
            }
            break;
        }
        case MainPanel_AnimalGenome:
            draw_window(fb, ctx, window, ox, oy, &draw_stats, hits);
            /* Session 58: preference tiles + Max Size/Energy
             * bars (type-0x01 custom objects). */
            main_loop_draw_animal_genome_custom(self, fb, hook,
                                                &stats);
            break;
        case MainPanel_None:
            break;
    }
    if (self->panel.lab_rename_active) {
        /* Session 26: visible rename entry (was blind typing). */
        const int bw = 320, bh = 72;
        const int bx = (fb->width - bw) / 2;
        const int by = (fb->height - bh) / 2;
        Framebuffer_fill_rect(fb, bx, by, bw, bh, 7);
        panel_outline_rect(fb, RectI_make(bx, by, bx + bw - 1,
                                          by + bh - 1), 0, 2);
        ResolvedFont rf = resolve_font(&ctx->fonts, 0);
        if (!ResolvedFont_ok(&rf)) rf = embedded_font();
        char line[96];
        snprintf(line, sizeof line, "Rename species: %s_",
                 self->panel.lab_rename_text);
        draw_text_clipped(fb, RectI_make(bx + 8, by + 8, bx + bw - 8,
                                         by + 30),
                          bx + 12, by + 12, sl_string_view(line), &rf,
                          0, sl_optional_u8_some(7));
        draw_text_clipped(
            fb, RectI_make(bx + 8, by + 36, bx + bw - 8, by + 60),
            bx + 12, by + 40,
            sl_string_view("Enter = OK    Esc = Cancel"), &rf, 0,
            sl_optional_u8_some(7));
    }
    /* Session 13: deferred census popup draws over the panel. */
    if (self->panel.census_state.popup.open &&
        !self->panel.census_state.popup.finished) {
        CensusPopupState *popup = &self->panel.census_state.popup;
        if (popup->kind == CensusPopup_Species) {
            /* Session 15: single-grid attractor-Y popup uses
             * window 46 (0x2e00), two-grid uses window 18. */
            const WindowDef *win18 = WingalfWindows_find(
                self->panel.windows, popup->single_grid ? 46 : 18);
            /* Session 44: draw window 18/46 at the popup's
             * own origin (grid rect minus the grid object's
             * client offset), not the panel origin, so the
             * authored frame/All labels align with the
             * grids; All buttons only when all-enable. */
            int pop_ox = ox, pop_oy = oy;
            if (win18 && win18->objects.size >= 2) {
                pop_ox = popup->animal_rect.left -
                         win18->objects.data[1].client_rect[0];
                pop_oy = popup->animal_rect.top -
                         win18->objects.data[1].client_rect[1];
            }
            if (ctx && !popup->single_grid) {
                DrawOptions_set_visible_override(
                    &ctx->options, 0x1203, popup->all_enable);
                DrawOptions_set_visible_override(
                    &ctx->options, 0x1204, popup->all_enable);
            }
            draw_census_species_popup(
                fb, ctx, win18, pop_ox, pop_oy, popup,
                self->panel.census_state.zoo_present,
                self->panel.census_state.leaf_present, hook,
                &draw_stats, &stats, hits);
        } else if (popup->kind == CensusPopup_Menu ||
                   popup->kind == CensusPopup_CensusMenu) {
            draw_census_menu_popup(fb, ctx, popup,
                                   popup->hover_choice, &stats);
        }
    }
    /* Session 29 item 5: value popup over Physics/Genome/
     * Climate panels, hover = current sel. */
    if (self->panel.value_popup.open &&
        !self->panel.value_popup.finished)
        draw_census_menu_popup(
            fb, ctx, &self->panel.value_popup,
            self->panel.value_popup.hover_choice, &stats);
    DrawStats_free(&draw_stats);
    self->panel.last_draw_stats = stats;
    ++self->panel.draws;
    main_loop_panel_redraw_flag(self, panel, 0);
    return true;
}

/* Object rect in framebuffer coords from the borrowed window
 * definitions (same geometry ui_panels composites use). */
static bool main_loop_panel_object_rect(const MainLoop *self,
                                        MainPanel panel, int object_id,
                                        RectI *out) {
    const WindowDef *window =
        self->panel.windows
            ? WingalfWindows_find(
                  self->panel.windows,
                  (int)MainPanel_window_kind(panel))
            : NULL;
    if (!window)
        return main_loop_fallback_rect(self, panel, object_id, out);
    const int index = object_id & 0xff;
    if (index < 0 || index >= (int)window->objects.size) return false;
    const ObjectDef *o = &window->objects.data[index];
    *out = RectI_make(self->panel.origin_x + o->client_rect[0],
                      self->panel.origin_y + o->client_rect[1],
                      self->panel.origin_x + o->client_rect[2],
                      self->panel.origin_y + o->client_rect[3]);
    return true;
}

/* --- Session 15: SpeciesLab editing producer ---------------------
 * _ProcSpeciesLab 8:0x2704 switch is object_id - 0xd03 (jump
 * table verified by loader_view at 8:0x270a).  Picture cyclers:
 * animal part0 0xd03/0xd04 -> bitmap 0xd05 in 2000..2017,
 * part1 0xd06/0xd07 -> 0xd0a in 3000..3019, part2 0xd08/0xd09
 * -> 0xd0b in 4000..4005; plant part0 0xd12/0xd15 -> 0xd0f in
 * 5000..5007, part1 0xd13/0xd16 -> 0xd10 in 6000..6017, part2
 * 0xd14/0xd17 -> 0xd11 in 7000..7007 (wrap both ways, dirty
 * flag per part).  0xd18 resets pending values from the proto
 * (_DrawGenomePicture 2:0xef22 + bitmap refresh, dirty flags
 * cleared); 0xd19 applies dirty parts (confirm _ShowGeneralDialog
 * 0x3f0 when _gMessagesOn, skipped on a No result) writing
 * proto+0x3f0..0x3f2 and running the picture getters.
 * 0xd1d closes to BioLab (gauges saved, _win_ToTop/_win_Open
 * 0xc00); 0xd24..0xd27 select part objects 0..3 (animal mode
 * rejects 2/3); 0xd2e colour grid; 0xd2f canvas paint (undo
 * snapshot, paint loop 8:0x617c, commit FUN_1038_1fa6);
 * 0xd30 icon-select popup (unlifted, counted ignored);
 * 0xd31 undo, 0xd32 clear; gauges 0xd35..0xd37
 * (_win_ProcGaugeEvent 13:0x5342 value scale, saved on close).
 * Menu undo/cut/copy/paste/clear act only with SpeciesLab in
 * front (_ProcMenu 6:0x3ff0 cases 0x11/0x13..0x16; cut is
 * copy+clear). */
static bool main_loop_lab_resolve(MainLoop *self, uint8_t **proto,
                                  uint8_t **inner) {
    *proto = NULL;
    *inner = NULL;
    if (!self->panel.lab_hooks.resolve_species) return false;
    return self->panel.lab_hooks.resolve_species(
               self->panel.lab_hooks.ctx,
               self->panel.bio.plant_mode,
               self->panel.bio.species_index, proto, inner) &&
           *proto != NULL;
}
static void main_loop_lab_edited(MainLoop *self) {
    if (self->panel.lab_hooks.edited)
        self->panel.lab_hooks.edited(self->panel.lab_hooks.ctx);
}
static void main_loop_lab_save_gauges(MainLoop *self) {
    if (!self->panel.lab_gauges_loaded) return;
    uint8_t *proto, *inner;
    if (!main_loop_lab_resolve(self, &proto, &inner)) return;
    genome_thresholds_set(proto, self->panel.lab_gauges);
    ++self->panel.lab_gauge_saves;
    main_loop_lab_edited(self);
}
void MainLoop_lab_flush_gauges(MainLoop *self) {
    if (self->panel.lab_gauges_loaded)
        main_loop_lab_save_gauges(self);
}
bool MainLoop_species_lab_reload(MainLoop *self) {
    /* Save the outgoing species' gauges first (_InitSpeciesLab
     * head, 8:0x175a), unless this is the same load. */
    /* Save outgoing gauges only while the editor selection
     * still matches bio; set_panel_species already saved
     * before switching, and saving here after a switch would
     * cross-write the old gauges into the new species. */
    if (self->panel.lab_editor_loaded &&
        self->panel.lab_editor.plant_mode ==
            self->panel.bio.plant_mode &&
        self->panel.lab_editor.species_index ==
            self->panel.bio.species_index)
        main_loop_lab_save_gauges(self);
    uint8_t *proto, *inner;
    if (!self->panel.lab_hooks.tiles ||
        !main_loop_lab_resolve(self, &proto, &inner)) {
        self->panel.lab_editor_loaded = false;
        self->panel.lab_gauges_loaded = false;
        return false;
    }
    if (!species_lab_editor_load(&self->panel.lab_editor,
                                 self->panel.lab_hooks.tiles,
                                 self->panel.bio.plant_mode,
                                 self->panel.bio.species_index)) {
        self->panel.lab_editor_loaded = false;
        return false;
    }
    self->panel.lab_editor_loaded = true;
    self->panel.bio.selected_part =
        self->panel.lab_editor.selected_part;
    self->panel.lab_editor.selected_color =
        self->panel.bio.selected_color & 0xf;
    for (int part = 0; part < 3; ++part) {
        self->panel.lab_picture[part] = proto[0x3f0 + part];
        self->panel.lab_picture_dirty[part] = false;
    }
    self->panel.lab_gauges = genome_thresholds_get(proto);
    self->panel.lab_gauges_loaded = true;
    /* Rename seed = proto name (sweep 2; was never loaded). */
    {
        size_t n = 0;
        while (n < 31 && proto[0xc + n] != 0) ++n;
        memcpy(self->panel.lab_species_name, proto + 0xc, n);
        self->panel.lab_species_name[n] = '\0';
        self->panel.lab_name_species = self->panel.bio.species_index;
        self->panel.lab_name_plant = self->panel.bio.plant_mode;
    }
    return true;
}
void MainLoop_set_species_lab_hooks(
    MainLoop *self, const MainLoopSpeciesLabHooks *hooks) {
    if (hooks)
        self->panel.lab_hooks = *hooks;
    else
        MainLoopSpeciesLabHooks_init(&self->panel.lab_hooks);
    if (self->panel.active == MainPanel_SpeciesLab)
        MainLoop_species_lab_reload(self);
}
static bool main_loop_lab_commit(MainLoop *self) {
    if (!self->panel.lab_editor_loaded ||
        !self->panel.lab_hooks.tiles)
        return false;
    if (!species_lab_editor_commit(&self->panel.lab_editor,
                                   self->panel.lab_hooks.tiles))
        return false;
    ++self->panel.lab_commits;
    main_loop_lab_edited(self);
    return true;
}
static bool main_loop_lab_apply_picture(MainLoop *self) {
    uint8_t *proto, *inner;
    if (!main_loop_lab_resolve(self, &proto, &inner)) return false;
    bool any = false;
    for (int part = 0; part < 3; ++part) {
        if (!self->panel.lab_picture_dirty[part]) continue;
        /* biolab_apply_picture_edit also runs
         * _MakeSpeciesConsistent, which _ProcSpeciesLab's
         * apply case does not call directly (labelled in
         * notes/session15_main.md). */
        if (biolab_apply_picture_edit(
                self->panel.bio.plant_mode, proto, inner, part,
                (uint8_t)self->panel.lab_picture[part],
                self->panel.lab_hooks.rng))
            any = true;
        self->panel.lab_picture_dirty[part] = false;
    }
    if (any) {
        ++self->panel.lab_picture_applies;
        main_loop_lab_edited(self);
    }
    return any;
}

/* Session 23 item 5: _ProcSpeciesLab cases 0x17 (pop->proto,
 * 8:0x2e5c) and 0x18 (proto->pop, 8:0x2f10).  Both gate on
 * proto dword +4 == dword +8 (live population == seed count,
 * i.e. no non-seed members): general dialog 0x3ec, no work.
 * Otherwise _gMessagesOn (seg14:0xa934) gates confirm dialog
 * 0x3f0; a No result aborts.  Execution is the caller's hook
 * (_DoPopulation2Protoype 4:0x5e54 /
 * _ModifyAnimalPopulationGenome 4:0x6c52 /
 * _ModifyPlantPopulationGenome 4:0x6d44); without a hook the
 * click is counted ignored, never faked as a mode toggle
 * (the pre-item-5 behaviour).  Proto->pop fires tutor
 * producer 0x4ec on every path (8:0x2ff0 tail, including the
 * equality and confirm-No paths); pop->proto has no tutor.
 * Census gene-pool/orgot-variable window refresh and
 * _gRedrawPhenotype (seg14:0xb600) are presentation state the
 * port redraws per frame, so they need no port action. */
static bool main_loop_lab_execute_pop_proto(MainLoop *self,
                                            bool pop_to_proto) {
    bool (*hook)(void *, bool, int) =
        pop_to_proto
            ? self->panel.lab_hooks.population_to_prototype
            : self->panel.lab_hooks.prototype_to_population;
    if (!hook || !hook(self->panel.lab_hooks.ctx,
                       self->panel.bio.plant_mode,
                       self->panel.bio.species_index)) {
        ++self->panel.lab_ignored_clicks;
        return false;
    }
    self->panel.lab_proto_mode = pop_to_proto;
    ++self->panel.lab_popup_actions;
    /* Original redraws SpeciesLab after the transfer; reload
     * picture/gauges/editor from the (possibly rewritten)
     * proto. */
    MainLoop_species_lab_reload(self);
    main_loop_lab_edited(self);
    return true;
}
static bool main_loop_lab_pop_proto_click(MainLoop *self,
                                          bool pop_to_proto) {
    uint8_t *proto, *inner;
    if (!main_loop_lab_resolve(self, &proto, &inner)) {
        /* Original dereferences the selected proto; the port
         * guards an unresolvable selection. */
        ++self->panel.lab_ignored_clicks;
        if (!pop_to_proto)
            MainLoop_tutor_response(self, 0x4ec, 0x96);
        return false;
    }
    const uint32_t pop = (uint32_t)proto[4] |
                         ((uint32_t)proto[5] << 8) |
                         ((uint32_t)proto[6] << 16) |
                         ((uint32_t)proto[7] << 24);
    const uint32_t seeds = (uint32_t)proto[8] |
                           ((uint32_t)proto[9] << 8) |
                           ((uint32_t)proto[10] << 16) |
                           ((uint32_t)proto[11] << 24);
    if (pop == seeds) {
        const bool shown = MainLoop_show_general_dialog_text(
            self, 1007, 22, 0x3ec, MainModalPending_None);
        if (!pop_to_proto)
            MainLoop_tutor_response(self, 0x4ec, 0x96);
        return shown;
    }
    if (self->sim->gMessagesOn != 0)
        return MainLoop_show_general_dialog_text(
            self, 1007, pop_to_proto ? 23 : 21, 0x3f0,
            pop_to_proto ? MainModalPending_SpeciesLabPopToProto
                         : MainModalPending_SpeciesLabProtoToPop);
    const bool done =
        main_loop_lab_execute_pop_proto(self, pop_to_proto);
    if (!pop_to_proto)
        MainLoop_tutor_response(self, 0x4ec, 0x96);
    return done;
}
/* Picture cycler object -> (part, delta, max value), current
 * mode only; false for other objects. */
static bool main_loop_lab_cycler(const MainLoop *self, int object_id,
                                 int *part, int *delta, int *max_value) {
    static const struct {
        int object_id, part, delta, animal_max, plant_max;
    } cyclers[] = {
        {0xd03, 0, +1, 17, -1}, {0xd04, 0, -1, 17, -1},
        {0xd06, 1, +1, 19, -1}, {0xd07, 1, -1, 19, -1},
        {0xd08, 2, +1, 5, -1},  {0xd09, 2, -1, 5, -1},
        {0xd12, 0, +1, -1, 7},  {0xd15, 0, -1, -1, 7},
        {0xd13, 1, +1, -1, 17}, {0xd16, 1, -1, -1, 17},
        {0xd14, 2, +1, -1, 7},  {0xd17, 2, -1, -1, 7},
    };
    for (size_t i = 0; i < sizeof cyclers / sizeof cyclers[0]; ++i) {
        if (cyclers[i].object_id != object_id) continue;
        const int limit = self->panel.bio.plant_mode
                              ? cyclers[i].plant_max
                              : cyclers[i].animal_max;
        if (limit < 0) return false;
        *part = cyclers[i].part;
        *delta = cyclers[i].delta;
        *max_value = limit;
        return true;
    }
    return false;
}
/* Gauge click value: _win_ProcGaugeEvent 13:0x5342 stores
 * 0..0x400 across the object rect (horizontal type 0x17:
 * (x-left)*0x400/(right-left); vertical: inverted y), and
 * _win_GetGaugeValue 13:0x5758 maps stored -> 0..0xff as
 * stored*0xff/0x400.  Object type is not in the port's window
 * model, so orientation follows the rect aspect [reconstructed]. */
static int main_loop_lab_gauge_value(RectI rect, int px, int py) {
    int stored;
    if (RectI_width(rect) >= RectI_height(rect)) {
        int x = px;
        if (x < rect.left) x = rect.left;
        if (x > rect.right) x = rect.right;
        const int span = rect.right - rect.left;
        stored = span > 0 ? (x - rect.left) * 0x400 / span : 0;
    } else {
        int y = py;
        if (y < rect.top) y = rect.top;
        if (y > rect.bottom) y = rect.bottom;
        const int span = rect.bottom - rect.top;
        stored = span > 0 ? (rect.bottom - y) * 0x400 / span : 0;
    }
    if (stored > 0x400) stored = 0x400;
    return stored * 0xff / 0x400;
}

/* --- Session 15: modal dialog/news ------------------------------- */
void MainLoop_set_app_active(MainLoop *self, bool active) {
    self->app_active = active;
    self->timer_period_ms = active ? 34 : 340;
}
void MainLoop_stop_simulation(MainLoop *self) {
    /* _StopSimulation 11:0xabcc: at depth 0 kill timer 1 and
     * drain queued WM_TIMER; depth++ unconditionally.  The
     * port has no queued timer messages to drain. */
    ++self->sim_stop_depth;
}
void MainLoop_restart_simulation(MainLoop *self) {
    /* _RestartSimulation 11:0xac0a: depth--; at zero SetTimer
     * (340/34 ms by DGROUP 0x1fcc).  The dawdle-tick reset
     * (_TickCount store, ac44..ac4f) runs unconditionally --
     * the jne at ac13 skips only SetTimer -- so a nested
     * restart resets the cadence clock even while still
     * stopped (session 21 sweep 1, disassembly-checked).
     * Depth dec is likewise unconditional in the original:
     * an unbalanced restart takes it negative. */
    --self->sim_stop_depth;
    if (self->sim_stop_depth == 0)
        self->timer_period_ms = self->app_active ? 34 : 340;
    self->last_dawdle_tick =
        (int64_t)(self->clock_ms / kTickCountDivisorMs);
}
static int main_loop_modal_bitmap(int kind, int code) {
    /* Session 27: small disaster codes 0..5 paint bitmaps
     * 8004..8009; general/save dialog ids are NOT picture ids
     * (was: blitted over the body). */
    if (kind == MainModal_DisasterOver) return kDisasterOverBitmapId;
    if (kind == MainModal_Disaster && code >= 0 && code <= 5)
        return 8004 + code;
    if (kind == MainModal_Disaster && code >= 8000 && code <= 8009)
        return code;
    return 0;
}
static bool main_loop_modal_present_text(MainLoop *self, int kind,
                                         int code, int news_index,
                                         int news_event, int style,
                                         int pending, int text_table,
                                         int text_ptr) {
    if (self->modal.open) {
        if (self->modal.queue_count >= 8) {
            /* Session 30 item 4 hunt: a pending-action modal
             * (build confirm, save-prompt quit, lab apply...)
             * must never be dropped behind a full queue of
             * informational boxes -- dropping it silently
             * cancels the action it gates.  Evict the oldest
             * informational entry to make room; only when
             * every queued entry carries a pending action is
             * the incoming box dropped. */
            int evict = -1;
            if (pending != MainModalPending_None)
                for (int i = 0; i < self->modal.queue_count; ++i)
                    if (self->modal.queue[i].pending ==
                        MainModalPending_None) {
                        evict = i;
                        break;
                    }
            if (evict < 0) {
                ++self->modal.queue_dropped;
                return false;
            }
            memmove(&self->modal.queue[evict],
                    &self->modal.queue[evict + 1],
                    (size_t)(self->modal.queue_count - evict - 1) *
                        sizeof self->modal.queue[0]);
            --self->modal.queue_count;
            ++self->modal.queue_dropped; /* the evicted box */
        }
        const int i = self->modal.queue_count++;
        self->modal.queue[i].kind = kind;
        self->modal.queue[i].code = code;
        self->modal.queue[i].news_index = news_index;
        self->modal.queue[i].news_event = news_event;
        self->modal.queue[i].style = style;
        self->modal.queue[i].pending = pending;
        self->modal.queue[i].text_table = text_table;
        self->modal.queue[i].text_ptr = text_ptr;
        ++self->modal.queued;
        return true;
    }
    self->modal.open = true;
    self->modal.kind = kind;
    self->modal.code = code;
    self->modal.news_index = news_index;
    self->modal.news_event = news_event;
    self->modal.style = style;
    self->modal.bitmap_id = main_loop_modal_bitmap(kind, code);
    self->modal.pending = pending;
    self->modal.text_table = text_table;
    self->modal.text_ptr = text_ptr;
    self->modal.elapsed_ms = 0;
    self->modal.focus = 0;
    ++self->modal.shown;
    MainLoop_stop_simulation(self);
    return true;
}
static bool main_loop_modal_present(MainLoop *self, int kind, int code,
                                    int news_index, int news_event,
                                    int style, int pending) {
    return main_loop_modal_present_text(self, kind, code, news_index,
                                        news_event, style, pending,
                                        0, 0);
}
bool MainLoop_show_disaster_dialog(MainLoop *self, int code) {
    const DisasterDialogPlan plan = disaster_dialog_plan(
        code, self->modal.iconic, self->sim->gMessagesOn != 0);
    if (!plan.show) {
        ++self->modal.suppressed;
        return false;
    }
    return main_loop_modal_present(self, MainModal_Disaster, code, -1,
                                   -1, 0, MainModalPending_None);
}
bool MainLoop_show_disaster_over_news(MainLoop *self, int news_index,
                                      int event) {
    const DisasterDialogPlan plan = disaster_over_plan(
        self->modal.iconic, self->sim->gMessagesOn != 0);
    if (!plan.show) {
        ++self->modal.suppressed;
        return false;
    }
    return main_loop_modal_present(self, MainModal_DisasterOver, 0,
                                   news_index, event, 0,
                                   MainModalPending_None);
}
bool MainLoop_show_general_dialog(MainLoop *self, int dialog_id,
                                  MainModalPending pending) {
    const GeneralDialogPlan plan =
        general_dialog_plan(dialog_id, self->modal.iconic);
    if (plan.early_return) return true; /* iconic: return 1 */
    return main_loop_modal_present(self, MainModal_General, dialog_id,
                                   -1, -1, plan.style, (int)pending);
}
bool MainLoop_show_general_dialog_text(MainLoop *self, int table_id,
                                       int ptr_index, int dialog_id,
                                       MainModalPending pending) {
    const GeneralDialogPlan plan =
        general_dialog_plan(dialog_id, self->modal.iconic);
    if (plan.early_return) return true;
    return main_loop_modal_present_text(
        self, MainModal_General, dialog_id, -1, -1, plan.style,
        (int)pending, table_id, ptr_index);
}
bool MainLoop_show_general_stop_dialog(MainLoop *self) {
    return main_loop_modal_present(
        self, MainModal_GeneralStop, 0, -1, -1,
        kGeneralStopDialogStyle, MainModalPending_None);
}
bool MainLoop_show_save_prompt(MainLoop *self,
                               MainModalPending pending) {
    int code = pending == MainModalPending_SavePromptQuit
                   ? 0x7d7
                   : 0x7d8;
    return main_loop_modal_present(self, MainModal_SavePrompt,
                                   code, -1, -1, 0x23,
                                   (int)pending);
}
int MainLoop_dismiss_modal(MainLoop *self, int box_result) {
    if (!self->modal.open) return 0;
    const int kind = self->modal.kind;
    const int pending = self->modal.pending;
    self->modal.open = false;
    self->modal.kind = MainModal_None;
    self->modal.pending = MainModalPending_None;
    self->modal.last_result = box_result;
    ++self->modal.dismissed;
    int return_value;
    if (kind == MainModal_SavePrompt) {
        /* _YesNoCancelDialog restarts on Cancel/Yes/No;
         * _CheckSaveGame: Cancel -> 0, No -> 1, Yes ->
         * _SaveGame(0) result.  Save hook returns success. */
        MainLoop_restart_simulation(self);
        if (box_result == 7) {
            return_value = 1;
        } else if (box_result == 6 && self->hooks.save_game.fn &&
                   self->hooks.save_game.fn(
                       self->hooks.save_game.ctx, false)) {
            /* Yes only proceeds when the save succeeded;
             * failure/no path aborts instead of discarding. */
            return_value = 1;
        } else {
            return_value = 0;
        }
        if (return_value != 0) {
            self->modal.save_prompt_proceeding = true;
            if (pending == MainModalPending_SavePromptQuit &&
                self->hooks.quit.fn)
                self->hooks.quit.fn(self->hooks.quit.ctx);
            if (pending ==
                    MainModalPending_SavePromptNewScenario &&
                self->hooks.new_scenario.fn)
                self->hooks.new_scenario.fn(
                    self->hooks.new_scenario.ctx);
            /* Build World save prompt: Yes (saved) / No proceed
             * to the confirm stage; Cancel or a failed save
             * stays in the design dialog, as _ShowWorldDesign-
             * DLOG's local_c = -1 loop does. */
            if (pending == MainModalPending_BuildSavePrompt &&
                return_value != 0)
                main_loop_build_confirm_stage(self);
            self->modal.save_prompt_proceeding = false;
        }
    } else if (kind == MainModal_General) {
        const GeneralDialogResult result =
            general_dialog_result(box_result);
        return_value = result.return_value;
        if (result.restart) MainLoop_restart_simulation(self);
        /* else: preserved quirk -- depth stays raised, the
         * simulation remains stopped (dialog_render.h). */
    } else {
        /* DISASTERDLG EndDialog(1) / general-stop unconditional
         * restart (5:0xa9f4). */
        return_value = 1;
        MainLoop_restart_simulation(self);
    }
    self->modal.last_return = return_value;
    if (pending == MainModalPending_SpeciesLabPictureApply) {
        /* _ProcSpeciesLab case 0x16: tutor producer 0x4ea at
         * 8:0x2e4e runs after the apply/decline path either
         * way (session 23 item 5; was fired before the
         * confirm). */
        if (return_value != 0)
            main_loop_lab_apply_picture(self);
        MainLoop_tutor_response(self, 0x4ea, 0x96);
    }
    if (pending == MainModalPending_SpeciatePrototype &&
        return_value != 0) {
        /* 0x903 Yes: copy genome to proto, close dialog. */
        ++self->panel.speciate_actions;
        main_loop_dialog_action(
            self, 4,
            self->panel.speciate_source |
                (self->panel.speciate_plant ? 0x100 : 0),
            self->panel.speciate_target);
        MainLoop_close_panel(self);
    }
    if (pending == MainModalPending_SpeciesLabPopToProto &&
        return_value != 0)
        main_loop_lab_execute_pop_proto(self, true);
    if (pending == MainModalPending_SpeciesLabProtoToPop) {
        if (return_value != 0)
            main_loop_lab_execute_pop_proto(self, false);
        /* Producer 0x4ec on every proto->pop path (8:0x2ff0). */
        MainLoop_tutor_response(self, 0x4ec, 0x96);
    }
    if ((pending == MainModalPending_BioLabDeleteOne ||
         pending == MainModalPending_BioLabDeleteAll ||
         pending == MainModalPending_BioLabLoadSet) &&
        return_value != 0 && self->panel.lab_hooks.biolab_action) {
        const int action =
            pending == MainModalPending_BioLabDeleteOne
                ? MainBioLab_DeleteOne
            : pending == MainModalPending_BioLabDeleteAll
                ? MainBioLab_DeleteAll
                : MainBioLab_LoadSet;
        self->panel.lab_hooks.biolab_action(
            self->panel.lab_hooks.ctx, action,
            self->panel.bio.plant_mode,
            self->panel.bio.species_index);
    }
    if (pending == MainModalPending_BagTutorial) {
        /* Dialog close confirm: Yes bags the tutorial
         * (_BagTheTutorial restores menu 0 via tutor hooks);
         * the dialog panel closes either way. */
        if (return_value != 0) Tutor_bag(&self->tutor);
        MainLoop_close_panel(self);
    }
    /* Session 30 item 1: Build World confirm sequence.  A No
     * at the tutor-bag confirm stays in the dialog (the
     * original only sets local_c when the confirm returns
     * nonzero); a No at verify/wipe cancels the whole build
     * with gauges/size/things untouched. */
    if (pending == MainModalPending_BuildBagTutorial &&
        return_value != 0) {
        Tutor_bag(&self->tutor);
        main_loop_build_save_stage(self);
    }
    if (pending == MainModalPending_BuildBagTutorialCancel &&
        return_value != 0) {
        Tutor_bag(&self->tutor);
        main_loop_build_cancel(self);
    }
    if (pending == MainModalPending_BuildInfo)
        main_loop_build_do(self);
    if (pending == MainModalPending_BuildVerify) {
        if (return_value != 0) {
            self->sim->gThingsToCreate = 5;
            main_loop_build_do(self);
        } else {
            main_loop_build_cancel(self);
        }
    }
    if (pending == MainModalPending_BuildWipeConfirm) {
        if (return_value != 0)
            main_loop_build_do(self);
        else
            main_loop_build_cancel(self);
    }
    /* Session 30 item 4 hunt: only dequeue when the pending
     * handler did not already present the next stage.  The
     * unconditional dequeue re-queued queue[0] at the back
     * (present_text queues while a box is open), rotating
     * queued informational modals out of FIFO order at every
     * build-confirm stage. */
    if (!self->modal.open && self->modal.queue_count > 0) {
        const int kind0 = self->modal.queue[0].kind;
        const int code0 = self->modal.queue[0].code;
        const int news0 = self->modal.queue[0].news_index;
        const int event0 = self->modal.queue[0].news_event;
        const int style0 = self->modal.queue[0].style;
        const int pending0 = self->modal.queue[0].pending;
        const int text_table0 = self->modal.queue[0].text_table;
        const int text_ptr0 = self->modal.queue[0].text_ptr;
        memmove(&self->modal.queue[0], &self->modal.queue[1],
                (size_t)(self->modal.queue_count - 1) *
                    sizeof self->modal.queue[0]);
        --self->modal.queue_count;
        main_loop_modal_present_text(self, kind0, code0, news0,
                                     event0, style0, pending0,
                                     text_table0, text_ptr0);
    }
    return return_value;
}
/* Session 50: disaster/news boxes are taller so the WINGALF
 * picture (180x148 disaster art, 118x73 news) plus caption,
 * body and OK button all fit; the 200px box rejected the
 * disaster art outright (blank dialog) and the news picture
 * was blitted over its body text.  Single source for draw +
 * hit-test so the drawn OK button is the clicked one. */
static int main_loop_modal_box_h(int kind) {
    return (kind == MainModal_Disaster ||
            kind == MainModal_DisasterOver)
               ? 248
               : 0;
}
static int main_loop_modal_results(const MainLoop *self,
                                   int results[3]) {
    if (self->modal.kind == MainModal_Disaster ||
        self->modal.kind == MainModal_DisasterOver) {
        results[0] = 1; /* template OK button */
        return 1;
    }
    return modal_button_results(self->modal.style, results);
}
bool MainLoop_on_modal_click(MainLoop *self, int x, int y,
                             int surface_w, int surface_h) {
    if (!self->modal.open) return false;
    int results[3];
    const int count = main_loop_modal_results(self, results);
    const int hit = modal_dialog_hit_h(
        surface_w, surface_h, results, count,
        main_loop_modal_box_h(self->modal.kind), x, y);
    if (hit == 0) {
        ++self->modal.blocked_inputs;
        return false;
    }
    MainLoop_dismiss_modal(self, hit);
    return true;
}
bool MainLoop_on_modal_key(MainLoop *self, int vk) {
    return MainLoop_on_modal_key_ex(self, vk, false);
}
bool MainLoop_on_modal_key_ex(MainLoop *self, int vk, bool shift) {
    if (!self->modal.open) return false;
    int results[3];
    const int count = main_loop_modal_results(self, results);
    if (count <= 0) return true;
    if (self->modal.focus < 0 || self->modal.focus >= count)
        self->modal.focus = 0;
    switch (vk) {
        case kVkTab:
            /* DialogBox: Shift+Tab cycles backward (sweep 3;
             * pre-fix it cycled forward like plain Tab). */
            self->modal.focus =
                shift ? (self->modal.focus + count - 1) % count
                      : (self->modal.focus + 1) % count;
            return true;
        case kVkRight: case kVkDown:
            self->modal.focus = (self->modal.focus + 1) % count;
            return true;
        case kVkLeft: case kVkUp:
            self->modal.focus =
                (self->modal.focus + count - 1) % count;
            return true;
        case kVkReturn: case kVkSpace:
            MainLoop_dismiss_modal(self, results[self->modal.focus]);
            return true;
        case kVkEscape:
            /* MessageBox: Escape only dismisses when a Cancel
             * button exists (MB_YESNO ignores it). */
            for (int i = 0; i < count; ++i)
                if (results[i] == 2)
                    MainLoop_dismiss_modal(self, 2);
            return true;
        default:
            return true; /* modal owns the keyboard */
    }
}
/* --- Session 30 item 3: MediaView chrome + macro subset ---
 * Chrome geometry is reconstructed (no oracle); the data it
 * shows is the document's own: init tabs, SetFooter/SetTab
 * entry macros, config-macro Goto menu items, keyword-list
 * names, TTL/catalog TOC entries, BLOCK/LINE objects.
 * Macros execute only through the safe verb subset below;
 * unknown verbs are counted and rejected, never run. */
#define HELP_PAGE_X 40
#define HELP_PAGE_Y 30
#define HELP_PAGE_W 560
#define HELP_CHROME_Y 48
#define HELP_CHROME_H 16
enum { HELP_SURFACE_TOPIC = 0, HELP_SURFACE_INDEX = 1,
       HELP_SURFACE_GOTO = 2 };

static bool help_has_chrome(const MainLoop *self) {
    return self->help_loaded &&
           (self->help_doc.is_mvb || self->help_doc.tabs.size > 0);
}
static int help_text_top(const MainLoop *self) {
    return help_has_chrome(self) ? 70 : 56;
}
static bool help_topic_is_toc(const MainLoop *self) {
    const WinHelpTopic *t = self->help_view.topic;
    if (!t) return false;
    for (size_t i = 0; i < t->pictures.size; ++i)
        if (t->pictures.data[i].object_kind ==
            WINHELP_OBJECT_TOC)
            return true;
    return false;
}
static bool help_topic_has_block(const MainLoop *self) {
    const WinHelpTopic *t = self->help_view.topic;
    if (!t) return false;
    for (size_t i = 0; i < t->pictures.size; ++i)
        if (t->pictures.data[i].object_kind ==
            WINHELP_OBJECT_BLOCK)
            return true;
    return false;
}
/* Body text top: BLOCK heading banner sits above the text. */
static int help_body_top(const MainLoop *self) {
    return help_text_top(self) +
           (help_topic_has_block(self) ? 22 : 0);
}
static void help_set_status(MainLoop *self, const char *text) {
    snprintf(self->help_nav.status,
             sizeof self->help_nav.status, "%s", text);
}
static const WinHelpKeyword *help_index_keyword_at(
    const MainLoop *self, size_t ordinal) {
    size_t seen = 0;
    for (size_t i = 0; i < self->help_doc.keywords.size; ++i) {
        const WinHelpKeyword *kw = &self->help_doc.keywords.data[i];
        if (kw->set != self->help_nav.index_set) continue;
        if (seen == ordinal) return kw;
        ++seen;
    }
    return NULL;
}
static size_t help_index_keyword_count(const MainLoop *self) {
    size_t count = 0;
    for (size_t i = 0; i < self->help_doc.keywords.size; ++i)
        if (self->help_doc.keywords.data[i].set ==
            self->help_nav.index_set)
            ++count;
    return count;
}
static bool help_jump_to_topic(MainLoop *self,
                               const WinHelpTopic *topic,
                               bool push_history);
static bool help_macro_exec_text(MainLoop *self, const char *text);

static bool help_macro_is_marked(MainLoop *self, const char *name) {
    for (int i = 0; i < self->help_nav.mark_count; ++i)
        if (strcmp(self->help_nav.marks[i], name) == 0)
            return true;
    return false;
}
static const char *help_macro_arg(const WinHelpMacroCall *call,
                                  size_t index) {
    return index < call->args.size
               ? sl_string_cstr(&call->args.data[index])
               : "";
}
/* JumpID/PopupID argument form: (file>window, context) or
 * (context).  The context name is the last argument. */
static bool help_macro_jump(MainLoop *self,
                            const WinHelpMacroCall *call) {
    if (call->args.size == 0) return false;
    const char *context =
        help_macro_arg(call, call->args.size - 1);
    /* "CONTEXT>window" form (disc splash PopupID). */
    char context_name[96];
    snprintf(context_name, sizeof context_name, "%s", context);
    char *gt = strchr(context_name, '>');
    if (gt) *gt = '\0';
    const WinHelpTopic *topic =
        winhelp_document_topic_by_context_name(&self->help_doc,
                                               context_name);
    if (!topic) return false;
    return help_jump_to_topic(self, topic, true);
}
static bool help_macro_exec_call(MainLoop *self,
                                 const WinHelpMacroCall *call) {
    const char *verb = sl_string_cstr(&call->verb);
    if (strcmp(verb, "SetFooter") == 0) {
        snprintf(self->help_nav.footer,
                 sizeof self->help_nav.footer, "%s",
                 help_macro_arg(call, 0));
        return true;
    }
    if (strcmp(verb, "SetTab") == 0) {
        self->help_nav.active_tab =
            sl_atoi_clamped(help_macro_arg(call, 0));
        return true;
    }
    if (strcmp(verb, "JumpID") == 0 ||
        strcmp(verb, "PopupID") == 0 ||
        strcmp(verb, "JumpContext") == 0)
        return help_macro_jump(self, call);
    if (strcmp(verb, "DoSearch") == 0) {
        self->help_nav.surface = HELP_SURFACE_TOPIC;
        self->help_nav.searching = true;
        return true;
    }
    if (strcmp(verb, "DoIndex") == 0) {
        self->help_nav.surface = HELP_SURFACE_INDEX;
        return true;
    }
    if (strcmp(verb, "DoContents") == 0 ||
        strcmp(verb, "DoHelp") == 0) {
        self->help_nav.surface = HELP_SURFACE_TOPIC;
        return MainLoop_open_help_contents(self);
    }
    if (strcmp(verb, "Credits") == 0) {
        for (size_t i = 0; i < self->help_doc.titles.size; ++i) {
            if (strcmp(sl_string_cstr(
                           &self->help_doc.titles.data[i].title),
                       "Credits") == 0)
                return help_jump_to_topic(
                    self,
                    winhelp_document_title_topic(&self->help_doc, i),
                    true);
        }
        return false;
    }
    if (strcmp(verb, "DoPrint") == 0) {
        char buf[96];
        snprintf(buf, sizeof buf,
                 "Print: %zu print topics (no printer in port)",
                 self->help_doc.print_topics.size);
        help_set_status(self, buf);
        return true;
    }
    if (strcmp(verb, "DefineBookmark") == 0 ||
        strcmp(verb, "DefineUser") == 0) {
        if (!self->help_view.topic) return false;
        self->help_nav.has_bookmark = true;
        self->help_nav.bookmark_topic = (size_t)(
            self->help_view.topic - self->help_doc.topics.data);
        self->help_nav.bookmark_scroll =
            self->help_view.scroll_line;
        help_set_status(self, "Bookmark defined");
        return true;
    }
    if (strcmp(verb, "KeyJump") == 0) {
        const WinHelpTopic *out[1] = {NULL};
        if (winhelp_document_keyword_topics(
                &self->help_doc, help_macro_arg(call, 0), out, 1) ==
                0 ||
            !out[0])
            return false;
        return help_jump_to_topic(self, out[0], true);
    }
    if (strcmp(verb, "InsertMenu") == 0) {
        if (self->help_nav.menu_count < 8)
            snprintf(
                self->help_nav
                    .menu_labels[self->help_nav.menu_count++],
                32, "%s", help_macro_arg(call, 1));
        return true;
    }
    if (strcmp(verb, "InsertItem") == 0) {
        if (strcmp(help_macro_arg(call, 0), "mnu_goto") == 0 &&
            self->help_nav.goto_count < 16) {
            const int at = self->help_nav.goto_count++;
            snprintf(self->help_nav.goto_items[at].label, 48,
                     "%s", help_macro_arg(call, 2));
            snprintf(self->help_nav.goto_items[at].macro, 160,
                     "%s", help_macro_arg(call, 3));
        }
        return true;
    }
    if (strcmp(verb, "RegisterRoutine") == 0) {
        ++self->help_nav.routines_registered;
        return true;
    }
    if (strcmp(verb, "DestroyButton") == 0 ||
        strcmp(verb, "ChangeButtonBinding") == 0) {
        ++self->help_nav.buttons_changed;
        return true;
    }
    if (strcmp(verb, "SaveMark") == 0) {
        const char *name = help_macro_arg(call, 0);
        if (!help_macro_is_marked(self, name) &&
            self->help_nav.mark_count < 8)
            snprintf(
                self->help_nav.marks[self->help_nav.mark_count++],
                48, "%s", name);
        return true;
    }
    if (strcmp(verb, "IfThen") == 0 && call->args.size >= 2) {
        /* Condition forms on disc: Not(IsMark(`name')). */
        WinHelpMacroCall cond;
        WinHelpMacroCall_init(&cond);
        bool value = false, known = false;
        if (winhelp_macro_parse(help_macro_arg(call, 0), &cond)) {
            const char *cv = sl_string_cstr(&cond.verb);
            if (strcmp(cv, "IsMark") == 0) {
                value = help_macro_is_marked(
                    self, help_macro_arg(&cond, 0));
                known = true;
            } else if (strcmp(cv, "Not") == 0 &&
                       cond.args.size >= 1) {
                WinHelpMacroCall inner;
                WinHelpMacroCall_init(&inner);
                if (winhelp_macro_parse(help_macro_arg(&cond, 0),
                                        &inner) &&
                    strcmp(sl_string_cstr(&inner.verb),
                           "IsMark") == 0) {
                    value = !help_macro_is_marked(
                        self, help_macro_arg(&inner, 0));
                    known = true;
                }
                WinHelpMacroCall_free(&inner);
            }
        }
        WinHelpMacroCall_free(&cond);
        if (!known) return false;
        if (value)
            return help_macro_exec_text(
                self, help_macro_arg(call, 1));
        return true;
    }
    if (strcmp(verb, "Std20Menus") == 0 ||
        strcmp(verb, "Std20Buttons") == 0 ||
        strcmp(verb, "BrowseButtons") == 0 ||
        strcmp(verb, "DeleteItem") == 0 ||
        strcmp(verb, "DeleteMenu") == 0 ||
        strcmp(verb, "InsertSeparator") == 0 ||
        strcmp(verb, "AddAccelerator") == 0 ||
        strcmp(verb, "NotebookDisplay") == 0)
        return true; /* chrome declarations, modelled above */
    return false;
}
static bool help_macro_exec_text(MainLoop *self, const char *text) {
    if (!text || self->help_nav.macro_depth >= 4) return false;
    WinHelpMacroList list;
    WinHelpMacroList_init(&list);
    if (!winhelp_macro_parse_sequence(text, &list)) {
        WinHelpMacroList_free(&list);
        ++self->help_nav.macro_rejected;
        return false;
    }
    bool all = true;
    ++self->help_nav.macro_depth;
    for (size_t i = 0; i < list.size; ++i) {
        if (help_macro_exec_call(self, &list.data[i]))
            ++self->help_nav.macro_executed;
        else {
            ++self->help_nav.macro_rejected;
            all = false;
        }
    }
    --self->help_nav.macro_depth;
    WinHelpMacroList_free(&list);
    return all;
}
bool MainLoop_help_exec_macro(MainLoop *self, const char *text) {
    return self && self->help_loaded &&
           help_macro_exec_text(self, text);
}
/* Entry macros of the open topic (SetFooter/SetTab on disc). */
static void help_apply_entry_macros(MainLoop *self) {
    const WinHelpTopic *t = self->help_view.topic;
    if (!t) return;
    for (size_t i = 0; i < t->macros.size; ++i)
        help_macro_exec_text(self,
                             sl_string_cstr(&t->macros.data[i]));
}

static void help_nav_push_history(MainLoop *self) {
    if (!self->help_view.topic) return;
    size_t index = 0;
    for (size_t i = 0; i < self->help_doc.topics.size; ++i)
        if (&self->help_doc.topics.data[i] ==
            self->help_view.topic)
            index = i;
    if (self->help_nav.history_count >= 32) {
        memmove(&self->help_nav.history[0],
                &self->help_nav.history[1],
                31 * sizeof self->help_nav.history[0]);
        self->help_nav.history_count = 31;
    }
    const int at = self->help_nav.history_count++;
    self->help_nav.history[at].topic_index = index;
    self->help_nav.history[at].scroll_line =
        self->help_view.scroll_line;
}
static bool help_jump_to_topic(MainLoop *self,
                               const WinHelpTopic *topic,
                               bool push_history) {
    if (!topic) return false;
    if (push_history && self->help_view.topic &&
        self->help_view.topic != topic)
        help_nav_push_history(self);
    if (!winhelp_view_open_topic(&self->help_view, &self->help_doc,
                                 topic, 64))
        return false;
    self->help_nav.surface = HELP_SURFACE_TOPIC;
    help_apply_entry_macros(self);
    return true;
}
static bool help_nav_go_back(MainLoop *self) {
    if (self->help_nav.history_count <= 0) return false;
    const int at = --self->help_nav.history_count;
    const size_t index = self->help_nav.history[at].topic_index;
    if (index >= self->help_doc.topics.size) return false;
    if (!winhelp_view_open_topic(
            &self->help_view, &self->help_doc,
            &self->help_doc.topics.data[index], 64))
        return false;
    self->help_view.scroll_line =
        self->help_nav.history[at].scroll_line;
    return true;
}
static bool help_nav_search_next(MainLoop *self) {
    if (!self->help_nav.query[0]) return false;
    if (!self->help_nav.cache_valid ||
        strcmp(self->help_nav.cached_query,
               self->help_nav.query) != 0) {
        self->help_nav.hit_total = winhelp_document_search(
            &self->help_doc, self->help_nav.query,
            self->help_nav.hits, 256);
        snprintf(self->help_nav.cached_query,
                 sizeof self->help_nav.cached_query, "%s",
                 self->help_nav.query);
        self->help_nav.cache_valid = true;
    }
    WinHelpSearchHit *hits = self->help_nav.hits;
    const size_t total = self->help_nav.hit_total;
    if (total == 0) return false;
    const size_t shown = total < 256 ? total : 256;
    size_t pick = 0;
    if (self->help_nav.has_hit) {
        pick = shown; /* wrap to first unless a later hit */
        for (size_t i = 0; i < shown; ++i) {
            if (hits[i].topic_index > self->help_nav.hit_topic ||
                (hits[i].topic_index == self->help_nav.hit_topic &&
                 hits[i].plain_offset > self->help_nav.hit_offset)) {
                pick = i;
                break;
            }
        }
        if (pick == shown) pick = 0;
    }
    help_nav_push_history(self);
    const WinHelpTopic *topic =
        &self->help_doc.topics.data[hits[pick].topic_index];
    if (!winhelp_view_open_topic_at(&self->help_view,
                                    &self->help_doc, topic,
                                    hits[pick].plain_offset, 64))
        return false;
    self->help_nav.hit_topic = hits[pick].topic_index;
    self->help_nav.hit_offset = hits[pick].plain_offset;
    self->help_nav.has_hit = true;
    return true;
}
bool MainLoop_on_help_key(MainLoop *self, int vk) {
    if (!MainLoop_help_open(self)) return false;
    if (self->help_nav.searching) {
        if (vk == kVkEscape) {
            self->help_nav.searching = false;
        } else if (vk == kVkReturn) {
            self->help_nav.searching = false;
            help_nav_search_next(self);
        } else if (vk == 0x08) { /* Backspace */
            const size_t n = strlen(self->help_nav.query);
            if (n > 0) self->help_nav.query[n - 1] = 0;
            self->help_nav.has_hit = false;
        } else if ((vk >= 'A' && vk <= 'Z') ||
                   (vk >= '0' && vk <= '9') || vk == kVkSpace) {
            const size_t n = strlen(self->help_nav.query);
            if (n + 1 < sizeof self->help_nav.query) {
                self->help_nav.query[n] = (char)vk;
                self->help_nav.query[n + 1] = 0;
            }
            self->help_nav.has_hit = false;
        }
        return true;
    }
    const WinHelpTopic *topic_before = self->help_view.topic;
    if (self->help_nav.surface == HELP_SURFACE_INDEX) {
        const size_t count = help_index_keyword_count(self);
        switch (vk) {
            case kVkEscape: /* Escape always exits (sweep 3) */
                MainLoop_close_help(self);
                break;
            case 'I':
                self->help_nav.surface = HELP_SURFACE_TOPIC;
                break;
            case kVkUp:
                if (self->help_nav.index_sel > 0)
                    --self->help_nav.index_sel;
                break;
            case kVkDown:
                if (self->help_nav.index_sel + 1 < count)
                    ++self->help_nav.index_sel;
                break;
            case 0x21: /* PgUp */
                self->help_nav.index_sel =
                    self->help_nav.index_sel > 20
                        ? self->help_nav.index_sel - 20 : 0;
                break;
            case 0x22: /* PgDn */
                self->help_nav.index_sel += 20;
                if (count > 0 &&
                    self->help_nav.index_sel >= count)
                    self->help_nav.index_sel = count - 1;
                break;
            case kVkReturn: {
                const WinHelpKeyword *kw = help_index_keyword_at(
                    self, self->help_nav.index_sel);
                if (kw && kw->topic_refs.size > 0) {
                    help_nav_push_history(self);
                    if (winhelp_view_open_ref(
                            &self->help_view, &self->help_doc,
                            kw->topic_refs.data[0], 64)) {
                        self->help_nav.surface =
                            HELP_SURFACE_TOPIC;
                        help_apply_entry_macros(self);
                    }
                }
                break;
            }
            default:
                if (vk >= '0' && vk <= '4') {
                    self->help_nav.index_set = vk - '0';
                    self->help_nav.index_sel = 0;
                    self->help_nav.index_scroll = 0;
                }
                break;
        }
        if (self->help_nav.index_sel < self->help_nav.index_scroll)
            self->help_nav.index_scroll = self->help_nav.index_sel;
        if (self->help_nav.index_sel >=
            self->help_nav.index_scroll + 20)
            self->help_nav.index_scroll =
                self->help_nav.index_sel - 19;
        return true;
    }
    if (self->help_nav.surface == HELP_SURFACE_GOTO) {
        if (vk == kVkEscape) {
            MainLoop_close_help(self);
        } else if (vk == 'G') {
            self->help_nav.surface = HELP_SURFACE_TOPIC;
        } else if (vk >= '0' && vk <= '9') {
            const int at = vk - '0';
            if (at < self->help_nav.goto_count)
                help_macro_exec_text(
                    self, self->help_nav.goto_items[at].macro);
        }
        return true;
    }
    switch (vk) {
        case kVkEscape: MainLoop_close_help(self); break;
        case kVkUp: MainLoop_scroll_help(self, -1); break;
        case kVkDown: MainLoop_scroll_help(self, 1); break;
        case 0x21: MainLoop_scroll_help(self, -26); break; /* PgUp */
        case 0x22: MainLoop_scroll_help(self, 26); break;  /* PgDn */
        case kVkSpace: MainLoop_scroll_help(self, 26); break;
        case 0x24: /* Home */
            MainLoop_scroll_help(self, -1000000);
            break;
        case 0x23: /* End */
            MainLoop_scroll_help(self, 1000000);
            break;
        case kVkLeft: { /* browse previous topic/chapter */
            const WinHelpTopic *t = winhelp_document_browse_prev(
                &self->help_doc, self->help_view.topic);
            if (t) {
                help_nav_push_history(self);
                winhelp_view_open_topic(&self->help_view,
                                        &self->help_doc, t, 64);
            }
            break;
        }
        case kVkRight: { /* browse next topic/chapter */
            const WinHelpTopic *t = winhelp_document_browse_next(
                &self->help_doc, self->help_view.topic);
            if (t) {
                help_nav_push_history(self);
                winhelp_view_open_topic(&self->help_view,
                                        &self->help_doc, t, 64);
            }
            break;
        }
        case 0x08: /* Backspace: back */
            help_nav_go_back(self);
            break;
        case 'C': /* contents */
            help_nav_push_history(self);
            MainLoop_open_help_contents(self);
            break;
        case 0xbf: /* '/' search prompt */
        case 0x72: /* F3 */
            if (vk == 0x72 && self->help_nav.query[0] &&
                self->help_nav.has_hit)
                help_nav_search_next(self);
            else
                self->help_nav.searching = true;
            break;
        case 'N': /* next search hit */
            help_nav_search_next(self);
            break;
        case 'I': /* keyword index (btn_keyindex/DoIndex) */
            self->help_nav.surface = HELP_SURFACE_INDEX;
            break;
        case 'G': /* Goto menu from config macros */
            if (self->help_nav.goto_count > 0)
                self->help_nav.surface = HELP_SURFACE_GOTO;
            break;
        case 'T': /* TOC / contents */
            help_nav_push_history(self);
            MainLoop_open_help_contents(self);
            break;
        case 0x70: /* F1: DoHelp accelerator */
            help_macro_exec_text(self, "DoHelp()");
            break;
        case 'B': /* define bookmark */
            help_macro_exec_text(self, "DefineBookmark()");
            break;
        case 'J': /* jump to bookmark */
            if (self->help_nav.has_bookmark &&
                self->help_nav.bookmark_topic <
                    self->help_doc.topics.size &&
                help_jump_to_topic(
                    self,
                    &self->help_doc.topics.data
                        [self->help_nav.bookmark_topic],
                    true))
                self->help_view.scroll_line =
                    self->help_nav.bookmark_scroll;
            break;
        case 'P': /* print topics status */
            help_macro_exec_text(self, "DoPrint()");
            break;
        default:
            /* Sweep 3: the help viewer owns the keyboard
             * while open (WinHelp is the focused window);
             * pre-fix letters fell through to the cheat ring
             * and Ctrl+Q quit behind the viewer.  Escape
             * always exits, so this cannot trap. */
            break;
    }
    if (self->help_view.topic &&
        self->help_view.topic != topic_before)
        help_apply_entry_macros(self);
    return true;
}
/* Session 24: resolve readable modal title/body.  User-data
 * strings come from WINGALF type-10 records (save prompt and
 * general dialogs); disaster/news text was built in DGROUP by
 * the original and is not in the archive, so those use short
 * port-authored labels naming the event (never bars/ticks). */
bool MainLoop_on_panel_key(MainLoop *self, int vk) {
    if (self->modal.open || self->panel.active == MainPanel_None)
        return false;
    if (vk != kVkEscape) return false;
    /* Session 56: Esc cancels name editing first (pending
     * text reseeds from the world name), panel second. */
    if (self->panel.active == MainPanel_WorldDesign &&
        self->panel.world_name_editing) {
        self->panel.world_name_editing = false;
        self->panel.world_name_seeded = false;
        return true;
    }
    /* Session 31: Esc cancels a sub-popup first, panel second. */
    if (self->panel.lab_icon_popup_open) {
        self->panel.lab_icon_popup_open = false;
        return true;
    }
    if (self->panel.value_popup.open) {
        self->panel.value_popup.open = false;
        self->panel.value_popup_field = -1;
        self->panel.lifeops_popup_pending = false;
        return true;
    }
    if (self->panel.census_state.popup.open) {
        main_loop_clear_census_popup(self);
        return true;
    }
    if (self->species_popup_open) {
        self->species_popup_open = false;
        return true;
    }
    /* Esc closes BioLab/Climate/Census/etc. (no close button
     * was reachable); dialogs cancel with their semantics. */
    if (self->panel.active == MainPanel_Physics &&
        self->panel.physics_snapshot_valid) {
        main_loop_physics_restore(self);
        make_physics_consistent(self->sim, NULL);
    }
    self->panel.genome_scratch_valid = false;
    MainLoop_close_panel(self);
    return true;
}
bool MainLoop_on_help_click(MainLoop *self, int x, int y,
                            const ResolvedFont *font) {
    if (!MainLoop_help_open(self)) return false;
    ResolvedFont fallback = embedded_font();
    if (!font || !ResolvedFont_ok(font)) font = &fallback;
    const int line_h = (font->height > 0 ? font->height : 12) + 2;
    const int text_top = help_text_top(self);
    /* MediaView chrome row: tabs left, buttons right.  The
     * boxes drawn in MainLoop_draw_help_ex use the same
     * geometry (tab width from the same font metrics). */
    if (help_has_chrome(self) && y >= HELP_CHROME_Y &&
        y < HELP_CHROME_Y + HELP_CHROME_H) {
        int tx = 50;
        for (size_t i = 0; i < self->help_doc.tabs.size; ++i) {
            const char *label =
                sl_string_cstr(&self->help_doc.tabs.data[i].label);
            const int w =
                text_width(font, sl_string_view(label)) + 16;
            if (x >= tx && x < tx + w) {
                help_macro_exec_text(
                    self, sl_string_cstr(
                              &self->help_doc.tabs.data[i].macro));
                return true;
            }
            tx += w + 4;
        }
        static const struct { const char *label; int w; }
            buttons[4] = {{"Contents", 76}, {"Index", 56},
                          {"Search", 64}, {"Back", 48}};
        int bx = HELP_PAGE_X + HELP_PAGE_W - 4;
        for (int i = 3; i >= 0; --i) {
            bx -= buttons[i].w;
            if (x >= bx && x < bx + buttons[i].w) {
                switch (i) {
                    case 0:
                        help_nav_push_history(self);
                        MainLoop_open_help_contents(self);
                        break;
                    case 1:
                        self->help_nav.surface =
                            HELP_SURFACE_INDEX;
                        break;
                    case 2:
                        self->help_nav.surface =
                            HELP_SURFACE_TOPIC;
                        self->help_nav.searching = true;
                        break;
                    default:
                        help_nav_go_back(self);
                        help_apply_entry_macros(self);
                        break;
                }
                return true;
            }
            bx -= 4;
        }
        return true;
    }
    if (self->help_nav.surface == HELP_SURFACE_GOTO) {
        const int box_x = 380, box_y = HELP_CHROME_Y +
                                       HELP_CHROME_H + 2;
        if (x >= box_x && x < box_x + 210 && y >= box_y) {
            const int at = (y - box_y) / line_h;
            if (at >= 0 && at < self->help_nav.goto_count)
                help_macro_exec_text(
                    self, self->help_nav.goto_items[at].macro);
        }
        return true;
    }
    if (self->help_nav.surface == HELP_SURFACE_INDEX) {
        if (y >= text_top + 4 + line_h && x >= 50) {
            const size_t ordinal = self->help_nav.index_scroll +
                (size_t)((y - text_top - 4 - line_h) / line_h);
            const WinHelpKeyword *kw =
                help_index_keyword_at(self, ordinal);
            if (kw) {
                self->help_nav.index_sel = ordinal;
                if (kw->topic_refs.size > 0) {
                    help_nav_push_history(self);
                    if (winhelp_view_open_ref(
                            &self->help_view, &self->help_doc,
                            kw->topic_refs.data[0], 64)) {
                        self->help_nav.surface =
                            HELP_SURFACE_TOPIC;
                        help_apply_entry_macros(self);
                    }
                }
            }
        }
        return true;
    }
    if (help_topic_is_toc(self)) {
        /* TOC object: TTL/catalog entries as clickable lines
         * (contents entry itself and empty titles skipped). */
        if (y >= text_top && x >= 50) {
            size_t want = (size_t)((y - text_top) / line_h);
            for (size_t i = 1; i < self->help_doc.titles.size;
                 ++i) {
                if (self->help_doc.titles.data[i].title.size == 0)
                    continue;
                if (want == 0) {
                    const WinHelpTopic *target =
                        winhelp_document_title_topic(
                            &self->help_doc, i);
                    /* Interior offsets (Font Change) open the
                     * containing topic scrolled to the record. */
                    help_nav_push_history(self);
                    if (winhelp_view_open_ref(
                            &self->help_view, &self->help_doc,
                            self->help_doc.titles.data[i].offset,
                            64)) {
                        self->help_nav.surface =
                            HELP_SURFACE_TOPIC;
                        help_apply_entry_macros(self);
                    } else if (target) {
                        help_jump_to_topic(self, target, false);
                    }
                    break;
                }
                --want;
            }
        }
        return true;
    }
    const int body_top = help_body_top(self);
    if (y < body_top || x < 50) return true; /* viewer owns click */
    const size_t line = self->help_view.scroll_line +
                        (size_t)((y - body_top) / line_h);
    if (line >= winhelp_view_line_count(&self->help_view))
        return true;
    const char *text = winhelp_view_line(&self->help_view, line);
    if (!text) return true;
    size_t col = 0;
    while (text[col]) {
        const int w = text_width(
            font, sl_string_view_n(text, col + 1));
        if (50 + w > x) break;
        ++col;
    }
    const size_t plain =
        winhelp_view_line_plain_offset(&self->help_view, line) + col;
    const WinHelpTopic *topic = self->help_view.topic;
    for (size_t i = 0; topic && i < topic->hotspots.size; ++i) {
        const WinHelpHotspot *h = &topic->hotspots.data[i];
        if (plain < h->text_start || plain >= h->text_end)
            continue;
        const WinHelpTopic *target =
            winhelp_document_follow_hotspot(&self->help_doc, topic, i);
        if (target) help_jump_to_topic(self, target, true);
        return true;
    }
    return true;
}
static void modal_sanitize(SlString *text) {
    for (size_t i = 0; i < text->size; ++i) {
        const uint8_t ch = (uint8_t)text->data[i];
        if (ch == 0) { sl_string_assign_n(text, text->data, i); break; }
        if (ch == '\n') text->data[i] = '\n';
        else if (ch == 0xd2 || ch == 0xd3) text->data[i] = '"';
        else if (ch == 0xd4 || ch == 0xd5) text->data[i] = '\'';
        else if (ch == 0xd0 || ch == 0xd1) text->data[i] = '-';
        else if (ch < 32 && ch != '\n' && ch != '\t')
            text->data[i] = ' ';
        else if (ch >= 127) text->data[i] = ' ';
    }
}
static bool modal_archive_text(DrawContext *ctx, int code,
                               SlString *out) {
    sl_string_clear(out);
    if (!ctx || !ctx->archive) return false;
    SlConstByteSpan payload;
    if (!WingalfArchive_find_payload(ctx->archive, code, 10, NULL,
                                     &payload))
        return false;
    sl_string_assign_n(out, (const char *)payload.data, payload.size);
    modal_sanitize(out);
    return out->size > 0;
}

/* Session 30 item 1/2: WINGALF type-4 string-table entry by
 * original ptr index (parsed[ptr-1]). */
static bool modal_table_string(DrawContext *ctx, int table_id,
                               int ptr_index, SlString *out) {
    sl_string_clear(out);
    if (!ctx || !ctx->archive || ptr_index < 1) return false;
    SlConstByteSpan payload;
    if (!WingalfArchive_find_payload(ctx->archive, table_id, 4,
                                     NULL, &payload))
        return false;
    DumpStringTable table;
    DumpStringTable_init(&table);
    bool ok = false;
    if (dump_string_table_parse(payload, &table)) {
        const char *str =
            dump_string_table_get(&table, (size_t)(ptr_index - 1));
        if (str && str[0]) {
            sl_string_assign(out, str);
            modal_sanitize(out);
            ok = out->size > 0;
        }
    }
    DumpStringTable_free(&table);
    return ok;
}
static void modal_append_part(SlString *body, const SlString *part) {
    if (part->size == 0) return;
    if (body->size > 0) sl_string_append(body, " ");
    sl_string_append_n(body, part->data, part->size);
}
static void modal_split_title(SlString *title, SlString *body) {
    /* "QUIT:  Do you want..." -> title "QUIT", body rest. */
    for (size_t i = 0; i + 2 < body->size && i < 40; ++i) {
        if (body->data[i] == ':' && body->data[i + 1] == ' ' &&
            body->data[i + 2] == ' ') {
            SlString rest;
            sl_string_init(&rest);
            sl_string_assign_n(title, body->data, i);
            /* body is sanitized + NUL-terminated. */
            sl_string_assign(&rest, body->data + i + 3);
            sl_string_assign_n(body, rest.data, rest.size);
            sl_string_free(&rest);
            return;
        }
    }
}
static void modal_disaster_text(int code, SlString *title,
                                SlString *body) {
    const char *name = "Disaster";
    const char *what = "A disaster has struck your world.";
    switch (code) {
        case 0: case 0x1f44:
            name = "Heat Wave";
            what = "A heat wave is raising temperatures.";
            break;
        case 1:
            name = "Plague";
            what = "A plague has broken out among your animals.";
            break;
        case 2:
            name = "Disease";
            what = "A sexually transmitted disease is spreading.";
            break;
        case 3:
            name = "Comet";
            what = "A comet has struck your world.";
            break;
        case 4:
            name = "Teleport";
            what = "Creatures have been teleported around the world.";
            break;
        case 5:
            name = "Bulldozer";
            what = "A bulldozer is loose in your world.";
            break;
        case 0x1f40: /* 8000 decimal */
            name = "Cold Wave";
            what = "A cold wave is lowering temperatures.";
            break;
        case 0x1f41:
            name = "Drought";
            what = "A drought is drying out your world.";
            break;
        case 0x1f42:
            name = "Fire";
            what = "Fire has broken out in your world.";
            break;
        case 0x1f43:
            name = "Flood";
            what = "Flood waters are rising in your world.";
            break;
        default: break;
    }
    (void)name; (void)what;
    sl_string_assign(title, "SimLife Message");
    sl_string_clear(body);
}
static void modal_news_text(int news, SlString *title,
                            SlString *body) {
    const char *what = "The disaster is over.";
    switch (news) {
        case 1: what = "No fire could be started."; break;
        case 2: what = "The plague is over."; break;
        case 3: what = "The disease outbreak is over."; break;
        case 4: what = "The fires are out."; break;
        case 5: what = "The heat wave is over."; break;
        case 6: what = "The cold wave is over."; break;
        case 7: what = "The flood is over."; break;
        case 8: what = "The drought is over."; break;
        case 9: what = "The bulldozer has stopped."; break;
        case 10: what = "No bulldozer could be started."; break;
        default: break;
    }
    sl_string_assign(title, "News Flash");
    sl_string_assign(body, what);
}
static void modal_resolve_text(MainLoop *self, DrawContext *ctx,
                               SlString *title, SlString *body) {
    sl_string_assign(title, "SimLife");
    sl_string_clear(body);
    switch (self->modal.kind) {
        case MainModal_SavePrompt:
            if (modal_archive_text(ctx, self->modal.code, body)) {
                modal_split_title(title, body);
            } else {
                sl_string_assign(
                    body,
                    self->modal.code == 0x7d7
                        ? "Do you want to save your game before "
                          "quitting?"
                    : self->modal.code == 0x7d9
                        ? "Do you want to save your game before "
                          "building a new world?"
                        : "Do you want to save your game before "
                          "starting a new one?");
            }
            break;
        case MainModal_General:
            if (self->modal.pending ==
                MainModalPending_EvalMessage) {
                /* _ShowMessage(ptr41, itoa(value), group ptr,
                 * empty) at 10:0xe197 (session 55): compose
                 * the table-1020 parts space-joined, as
                 * _ShowMessage does; without the user's
                 * table the count alone remains. */
                char buf[32];
                snprintf(buf, sizeof buf, "%d", self->modal.code);
                sl_string_assign(title, "Evaluation");
                SlString part;
                sl_string_init(&part);
                if (modal_table_string(ctx, 1020, 41, &part))
                    modal_append_part(body, &part);
                sl_string_assign(&part, buf);
                modal_append_part(body, &part);
                if (modal_table_string(ctx, 1020,
                                       self->modal.text_ptr,
                                       &part))
                    modal_append_part(body, &part);
                sl_string_free(&part);
            } else if (self->modal.pending ==
                    MainModalPending_BuildInfo ||
                self->modal.pending ==
                    MainModalPending_BuildVerify ||
                self->modal.pending ==
                    MainModalPending_BuildWipeConfirm) {
                /* _ShowMessage/_VerifyMessage text is
                 * _gWorldStringPtrs[48] + [35+things] +
                 * [49/50]; the wipe confirm is [1].  Fallback
                 * wording is reconstructed, used only without
                 * the user's data. */
                SlString part;
                sl_string_init(&part);
                if (self->modal.pending ==
                    MainModalPending_BuildWipeConfirm) {
                    if (!modal_table_string(ctx, 1009, 1, body))
                        sl_string_assign(
                            body,
                            "Building a whole new world will "
                            "wipe out the current population. "
                            "Continue?");
                } else {
                    const int things = self->modal.code;
                    if (modal_table_string(ctx, 1009, 48, &part))
                        modal_append_part(body, &part);
                    if (modal_table_string(ctx, 1009, 35 + things,
                                           &part))
                        modal_append_part(body, &part);
                    if (modal_table_string(
                            ctx, 1009,
                            self->modal.pending ==
                                    MainModalPending_BuildVerify
                                ? 50
                                : 49,
                            &part))
                        modal_append_part(body, &part);
                    if (body->size == 0)
                        sl_string_assign(
                            body,
                            self->modal.pending ==
                                    MainModalPending_BuildVerify
                                ? "Changing the world size will "
                                  "rebuild everything and wipe "
                                  "out the current population. "
                                  "Continue?"
                                : "The selected parts of the "
                                  "world will be rebuilt.");
                }
                sl_string_free(&part);
            } else if (self->modal.text_table > 0 &&
                       modal_table_string(ctx,
                                          self->modal.text_table,
                                          self->modal.text_ptr,
                                          body)) {
                /* _ShowGeneralDialog text from the user's
                 * string table (session 30 item 2). */
            } else if (modal_archive_text(ctx, self->modal.code,
                                          body)) {
                modal_split_title(title, body);
            } else if (self->modal.pending ==
                           MainModalPending_SpeciesLabPictureApply ||
                       self->modal.pending ==
                           MainModalPending_SpeciesLabPopToProto ||
                       self->modal.pending ==
                           MainModalPending_SpeciesLabProtoToPop) {
                sl_string_assign(body, "Apply this change?");
            } else if (self->modal.pending ==
                       MainModalPending_BagTutorial) {
                sl_string_assign(body, "End the tutorial?");
            } else {
                sl_string_assign(body, "Choose an option.");
            }
            break;
        case MainModal_GeneralStop:
            sl_string_assign(body, "The simulation is stopped.");
            break;
        case MainModal_Disaster:
            modal_disaster_text(self->modal.code, title, body);
            break;
        case MainModal_DisasterOver: {
            modal_news_text(self->modal.news_index, title, body);
            /* Original news strings: WINGALF type-4 table 1001,
             * ptrs[i] = parsed[i-1] (proven shift), so the
             * news index reads parsed[news-1]. */
            if (ctx && ctx->archive && self->modal.news_index >= 1) {
                SlConstByteSpan payload;
                if (WingalfArchive_find_payload(ctx->archive, 1001,
                                                4, NULL, &payload)) {
                    DumpStringTable table;
                    DumpStringTable_init(&table);
                    if (dump_string_table_parse(payload, &table)) {
                        const char *s = dump_string_table_get(
                            &table,
                            (size_t)(self->modal.news_index - 1));
                        if (s && s[0]) {
                            sl_string_assign(body, s);
                            modal_sanitize(body);
                        }
                    }
                    DumpStringTable_free(&table);
                }
            }
            break;
        }
        default:
            sl_string_assign(body, "Choose an option.");
            break;
    }
}

bool MainLoop_draw_modal_ex(MainLoop *self, Framebuffer *fb,
                            DrawContext *ctx) {
    if (!self->modal.open || !fb) return false;
    int results[3];
    const int count = main_loop_modal_results(self, results);
    SlString title, body;
    sl_string_init(&title);
    sl_string_init(&body);
    modal_resolve_text(self, ctx, &title, &body);
    ResolvedFont font = embedded_font();
    if (ctx) {
        font = resolve_font(&ctx->fonts, 0); /* Gaia big */
        if (!ResolvedFont_ok(&font))
            font = resolve_font(&ctx->fonts, 1);
    }
    PanelStats stats;
    PanelStats_init(&stats);
    const int box_h = main_loop_modal_box_h(self->modal.kind);
    /* Session 26/50: dialog bitmap art from user's WINGALF
     * (DISASTERDLG WM_PAINT blits DGROUP paint bitmap centred
     * near the top, styled text below).  Resolve the picture
     * before drawing so the body can start below it; the old
     * 200x120 size guard rejected every 180x148 disaster
     * picture, leaving a blank white dialog. */
    const Picture *pic = NULL;
    RectI box, btns[3];
    const bool have_box =
        modal_dialog_geometry_h(fb->width, fb->height, results,
                                count, box_h, &box, btns) > 0;
    if (ctx && self->modal.bitmap_id > 0 && have_box) {
        const Picture *found =
            DrawContext_picture(ctx, self->modal.bitmap_id);
        if (found && found->width <= RectI_width(box) - 8 &&
            found->height <= RectI_height(box) - 64)
            pic = found;
    }
    const int font_h = font.height > 0 ? font.height
                                       : EMBEDDED_FONT_CHAR_HEIGHT;
    const int caption_h = font_h + 6;
    const int pic_y = box.top + caption_h + 8;
    const int body_reserve =
        pic ? (pic_y + pic->height + 6) -
                  (box.top + caption_h + 14)
            : 0;
    draw_modal_dialog_layout(fb, self->modal.bitmap_id, results,
                             count, sl_string_cstr(&title),
                             sl_string_cstr(&body), &font,
                             self->modal.focus, &stats, box_h,
                             body_reserve > 0 ? body_reserve : 0);
    if (pic) {
        const int pic_x =
            box.left + (RectI_width(box) - pic->width) / 2;
        blit_picture(fb, pic, pic_x, pic_y,
                     sl_optional_recti_some(RectI_make(
                         box.left + 4, box.top + caption_h + 2,
                         box.right - 4, btns[0].top - 8)),
                     pic->byte3 == 13 ? sl_optional_u8_some(13)
                                      : sl_optional_u8_none());
    }
    sl_string_free(&title);
    sl_string_free(&body);
    return true;
}
bool MainLoop_draw_modal(MainLoop *self, Framebuffer *fb) {
    return MainLoop_draw_modal_ex(self, fb, NULL);
}


/* --- Session 15 WinHelp viewer adoption ---------------------- */
bool MainLoop_load_help(MainLoop *self, SlConstByteSpan hlp_bytes) {
    WinHelpDocument doc;
    WinHelpDocument_init(&doc);
    if (!winhelp_document_open(hlp_bytes, &doc, NULL)) {
        WinHelpDocument_free(&doc);
        return false;
    }
    winhelp_view_close(&self->help_view);
    WinHelpDocument_free(&self->help_doc);
    self->help_doc = doc;
    self->help_loaded = true;
    memset(&self->help_nav, 0, sizeof self->help_nav);
    self->help_nav.active_tab = -1;
    /* Config macros run at title open (menus/buttons/tabs
     * declarations, splash IfThen/SaveMark on the MVB). */
    for (size_t i = 0; i < self->help_doc.config_macros.size; ++i)
        help_macro_exec_text(
            self,
            sl_string_cstr(&self->help_doc.config_macros.data[i]));
    return true;
}
bool MainLoop_open_help_contents(MainLoop *self) {
    if (!self->help_loaded ||
        !winhelp_view_open_contents(&self->help_view,
                                    &self->help_doc, 64))
        return false;
    self->help_nav.surface = HELP_SURFACE_TOPIC;
    help_apply_entry_macros(self);
    return true;
}
bool MainLoop_open_help_context(MainLoop *self,
                                uint32_t context_id) {
    if (!self->help_loaded ||
        !winhelp_view_open_context_id(&self->help_view,
                                      &self->help_doc,
                                      context_id, 64))
        return false;
    self->help_nav.surface = HELP_SURFACE_TOPIC;
    help_apply_entry_macros(self);
    return true;
}
void MainLoop_scroll_help(MainLoop *self, int delta_lines) {
    winhelp_view_scroll(&self->help_view, delta_lines, 26);
}
void MainLoop_close_help(MainLoop *self) {
    winhelp_view_close(&self->help_view);
    self->help_nav.searching = false;
    self->help_nav.surface = HELP_SURFACE_TOPIC;
}
bool MainLoop_help_open(const MainLoop *self) {
    return self->help_view.topic != NULL;
}
bool MainLoop_draw_help_ex(MainLoop *self, Framebuffer *fb,
                           DrawContext *ctx) {
    if (!fb || !MainLoop_help_open(self)) return false;
    /* Session 24: real readable help text (was one bar per
     * line).  White page, title bar with topic title, text
     * lines in the user's Gaia font or the embedded fallback,
     * footer key hint.  Chrome geometry reconstructed. */
    ResolvedFont font = embedded_font();
    if (ctx) {
        font = resolve_font(&ctx->fonts, 1); /* Gaia small */
        if (!ResolvedFont_ok(&font))
            font = resolve_font(&ctx->fonts, 0);
    }
    const int font_h = font.height > 0 ? font.height
                                       : EMBEDDED_FONT_CHAR_HEIGHT;
    const int line_h = font_h + 2;
    Framebuffer_fill_rect(fb, 40, 30, 560, 420, 15);
    Framebuffer_fill_rect(fb, 40, 30, 560, 18, 1);
    {
        const WinHelpTopic *t = self->help_view.topic;
        const char *title =
            t && t->title.size > 0 ? sl_string_cstr(&t->title) : "Help";
        draw_text_clipped(fb, RectI_make(44, 30, 596, 47), 50,
                          30 + (18 - font_h) / 2, sl_string_view(title),
                          &font, 15, sl_optional_u8_some(1));
    }
    /* Session 30 item 3 MediaView chrome row: init tabs
     * (active from SetTab) + Contents/Index/Search/Back
     * buttons (btn_keyindex/btn_ftsearch bindings).  Same
     * geometry as MainLoop_on_help_click. */
    if (help_has_chrome(self)) {
        Framebuffer_fill_rect(fb, HELP_PAGE_X, HELP_CHROME_Y,
                              HELP_PAGE_W, HELP_CHROME_H, 7);
        int tx = 50;
        for (size_t i = 0; i < self->help_doc.tabs.size; ++i) {
            const char *label =
                sl_string_cstr(&self->help_doc.tabs.data[i].label);
            const int w =
                text_width(&font, sl_string_view(label)) + 16;
            const bool active =
                (int)i == self->help_nav.active_tab;
            Framebuffer_fill_rect(fb, tx, HELP_CHROME_Y, w,
                                  HELP_CHROME_H,
                                  active ? 15 : 7);
            draw_text_clipped(
                fb, RectI_make(tx, HELP_CHROME_Y, tx + w,
                               HELP_CHROME_Y + HELP_CHROME_H - 1),
                tx + 8,
                HELP_CHROME_Y + (HELP_CHROME_H - font_h) / 2,
                sl_string_view(label), &font, active ? 4 : 0,
                sl_optional_u8_some(active ? 15 : 7));
            tx += w + 4;
        }
        static const struct { const char *label; int w; }
            buttons[4] = {{"Contents", 76}, {"Index", 56},
                          {"Search", 64}, {"Back", 48}};
        int bx = HELP_PAGE_X + HELP_PAGE_W - 4;
        for (int i = 3; i >= 0; --i) {
            bx -= buttons[i].w;
            Framebuffer_fill_rect(fb, bx, HELP_CHROME_Y,
                                  buttons[i].w, HELP_CHROME_H, 7);
            draw_text_clipped(
                fb, RectI_make(bx, HELP_CHROME_Y,
                               bx + buttons[i].w,
                               HELP_CHROME_Y + HELP_CHROME_H - 1),
                bx + 6,
                HELP_CHROME_Y + (HELP_CHROME_H - font_h) / 2,
                sl_string_view(buttons[i].label), &font, 0,
                sl_optional_u8_some(7));
            bx -= 4;
        }
    }
    const int text_top = help_text_top(self);
    const int body_top = help_body_top(self);
    /* BLOCK heading banner (init [BlockStyle1]: red block,
     * black text) and first LINE rule of the topic. */
    {
        const WinHelpTopic *t = self->help_view.topic;
        for (size_t i = 0; t && i < t->pictures.size; ++i) {
            const WinHelpPicture *pic = &t->pictures.data[i];
            if (pic->object_kind == WINHELP_OBJECT_BLOCK) {
                Framebuffer_fill_rect(fb, 50, text_top, 500, 20,
                                      1);
                draw_text_clipped(
                    fb, RectI_make(50, text_top, 550,
                                   text_top + 19),
                    58, text_top + (20 - font_h) / 2,
                    sl_string_view(
                        sl_string_cstr(&pic->block_text)),
                    &font, 15, sl_optional_u8_some(1));
                break;
            }
        }
        for (size_t i = 0; t && i < t->pictures.size; ++i) {
            const WinHelpPicture *pic = &t->pictures.data[i];
            if (pic->object_kind == WINHELP_OBJECT_LINE) {
                const int thick = pic->line_thickness > 0 &&
                                          pic->line_thickness < 8
                                      ? pic->line_thickness
                                      : 2;
                const int w = pic->line_percent > 0 &&
                                      pic->line_percent <= 100
                                  ? 500 * pic->line_percent / 100
                                  : 500;
                /* Game palette: 1 red, 2 green, 4 blue. */
                const uint8_t color =
                    pic->line_rgb[0] > 128 ? 1
                    : pic->line_rgb[1] > 128 ? 2
                    : pic->line_rgb[2] > 128 ? 4
                    : (pic->line_rgb[0] || pic->line_rgb[1] ||
                       pic->line_rgb[2]) ? 8 : 0;
                Framebuffer_fill_rect(fb, 50, body_top - 4, w,
                                      thick, color);
                break;
            }
        }
    }
    const bool toc_surface = help_topic_is_toc(self) &&
        self->help_nav.surface == HELP_SURFACE_TOPIC;
    const bool index_surface =
        self->help_nav.surface == HELP_SURFACE_INDEX;
    if (toc_surface) {
        size_t row = 0;
        for (size_t i = 1; i < self->help_doc.titles.size; ++i) {
            const WinHelpTitleEntry *te =
                &self->help_doc.titles.data[i];
            if (te->title.size == 0) continue;
            const int y = text_top + (int)row * line_h;
            if (y + line_h > 424) break;
            draw_text_clipped(
                fb, RectI_make(44, y, 596, y + line_h - 1), 50, y,
                sl_string_view(sl_string_cstr(&te->title)), &font,
                1, sl_optional_u8_some(15));
            Framebuffer_fill_rect(
                fb, 50, y + line_h - 2,
                text_width(&font,
                           sl_string_view(
                               sl_string_cstr(&te->title))),
                1, 2);
            ++row;
        }
    } else if (index_surface) {
        char header[96];
        snprintf(header, sizeof header, "Index: %s  (0-4 list, "
                 "Enter jump, I back)",
                 winhelp_document_keyword_list_name(
                     &self->help_doc, self->help_nav.index_set));
        draw_text_clipped(
            fb, RectI_make(44, text_top, 596, text_top + line_h - 1),
            50, text_top, sl_string_view(header), &font, 1,
            sl_optional_u8_some(15));
        for (size_t row = 0; row < 20; ++row) {
            const size_t ordinal =
                self->help_nav.index_scroll + row;
            const WinHelpKeyword *kw =
                help_index_keyword_at(self, ordinal);
            if (!kw) break;
            const int y = text_top + 4 + (int)(row + 1) * line_h;
            if (y + line_h > 424) break;
            const bool selected =
                ordinal == self->help_nav.index_sel;
            if (selected)
                Framebuffer_fill_rect(fb, 46, y, 540, line_h, 1);
            draw_text_clipped(
                fb, RectI_make(44, y, 596, y + line_h - 1), 50, y,
                sl_string_view(sl_string_cstr(&kw->keyword)),
                &font, selected ? 15 : 0,
                sl_optional_u8_some(selected ? 1 : 15));
        }
    }
    const bool has_picture = self->help_view.topic &&
                             self->help_view.topic->pictures.size > 0 &&
                             !toc_surface && !index_surface;
    const int text_bottom = has_picture ? 284 : 424;
    const size_t total = winhelp_view_line_count(&self->help_view);
    for (size_t i = 0; !toc_surface && !index_surface; ++i) {
        const int y = body_top + (int)i * line_h;
        if (y + line_h > text_bottom) break;
        const size_t line = self->help_view.scroll_line + i;
        if (line >= total) break;
        const char *text = winhelp_view_line(&self->help_view, line);
        if (text && text[0])
            draw_text_clipped(fb, RectI_make(44, y, 596, y + line_h - 1),
                              50, y, sl_string_view(text), &font, 0,
                              sl_optional_u8_some(15));
    }
    /* Hotspot underlines (green) over visible lines. */
    {
        const WinHelpTopic *t = self->help_view.topic;
        for (size_t i = 0; t && i < t->hotspots.size; ++i) {
            const WinHelpHotspot *h = &t->hotspots.data[i];
            if (!h->underlined) continue;
            for (size_t v = 0; !toc_surface && !index_surface;
                 ++v) {
                const int y = body_top + (int)v * line_h;
                if (y + line_h > text_bottom) break;
                const size_t line = self->help_view.scroll_line + v;
                if (line >= total) break;
                const size_t off =
                    winhelp_view_line_plain_offset(&self->help_view,
                                                   line);
                const char *text =
                    winhelp_view_line(&self->help_view, line);
                if (!text) continue;
                const size_t line_end = off + strlen(text);
                if (h->text_end <= off || h->text_start >= line_end)
                    continue;
                const size_t a = h->text_start > off
                                     ? h->text_start - off : 0;
                const size_t b = h->text_end < line_end
                                     ? h->text_end - off
                                     : strlen(text);
                const int x1 = 50 + text_width(
                    &font, sl_string_view_n(text, a));
                const int x2 = 50 + text_width(
                    &font, sl_string_view_n(text, b));
                if (x2 > x1)
                    Framebuffer_fill_rect(fb, x1, y + line_h - 2,
                                          x2 - x1, 1, 2);
            }
        }
    }
    {
        char footer[192];
        if (self->help_nav.searching)
            snprintf(footer, sizeof footer,
                     "Search: %s_  Enter: find  Esc: cancel",
                     self->help_nav.query);
        else if (self->help_nav.status[0])
            snprintf(footer, sizeof footer, "%s  |  %s",
                     self->help_nav.footer, self->help_nav.status);
        else if (help_has_chrome(self))
            snprintf(footer, sizeof footer,
                     "%s  |  Esc close  I index  G goto  "
                     "B bookmark  / search",
                     self->help_nav.footer);
        else
            snprintf(footer, sizeof footer,
                     "Esc close  Arrows scroll/browse  Back  "
                     "C contents  / search");
        /* Session 30 item 5: the footer hint overflowed
         * the page at Gaia metrics and clipped mid-word.
         * Drop the topic-title prefix, then the goto/
         * bookmark hints, until it fits the page width. */
        if (text_width(&font, sl_string_view(footer)) > 540 &&
            help_has_chrome(self) && !self->help_nav.searching &&
            !self->help_nav.status[0])
            snprintf(footer, sizeof footer,
                     "Esc close  I index  G goto  B bookmark  "
                     "/ search");
        if (text_width(&font, sl_string_view(footer)) > 540)
            snprintf(footer, sizeof footer,
                     "Esc close  I index  / search");
        draw_text_clipped(fb, RectI_make(44, 430, 596, 449), 50,
                          432, sl_string_view(footer), &font, 0,
                          sl_optional_u8_some(15));
    }
    /* Session 18/29: topic picture pixels.  First decodable
     * picture of the topic (HLP |bm MRB, MVB |bm 8bpp MRB or
     * embedded-object .bmp DIB), nearest-neighbour into the
     * page foot.  16-colour palettes are the standard VGA 16,
     * matching the framebuffer; larger palettes map each
     * entry to the nearest framebuffer palette colour.
     * Inline placement in the text flow is not modelled
     * (reconstructed chrome). */
    if (self->help_nav.surface == HELP_SURFACE_GOTO) {
        const int box_x = 380;
        const int box_y = HELP_CHROME_Y + HELP_CHROME_H + 2;
        const int box_h = self->help_nav.goto_count * line_h + 4;
        Framebuffer_fill_rect(fb, box_x, box_y, 210, box_h, 15);
        Framebuffer_fill_rect(fb, box_x, box_y, 210, 1, 0);
        for (int i = 0; i < self->help_nav.goto_count; ++i) {
            const int y = box_y + i * line_h;
            draw_text_clipped(
                fb, RectI_make(box_x, y, box_x + 210,
                               y + line_h - 1),
                box_x + 8, y,
                sl_string_view(self->help_nav.goto_items[i].label),
                &font, 0, sl_optional_u8_some(15));
        }
    }
    const WinHelpTopic *topic = self->help_view.topic;
    if (topic && topic->pictures.size > 0 && self->help_loaded &&
        !toc_surface && !index_surface) {
        WinHelpBitmap bmp;
        WinHelpBitmap_init(&bmp);
        bool decoded = false;
        for (size_t pi = 0; pi < topic->pictures.size && !decoded;
             ++pi) {
            const WinHelpPicture *pic = &topic->pictures.data[pi];
            if (!pic->internal_name.data ||
                !pic->internal_name.data[0])
                continue;
            const WinHelpEntry *entry = winhelp_find(
                &self->help_doc.file, pic->internal_name.data);
            if (entry)
                decoded = winhelp_bitmap_decode(
                    winhelp_entry_data(&self->help_doc.file, entry),
                    &bmp);
        }
        if (decoded) {
            {
                uint8_t color_map[256];
                for (int i = 0; i < 256; ++i)
                    color_map[i] = (uint8_t)i;
                if (bmp.palette_count > 16) {
                    Palette palette;
                    default_palette(&palette);
                    for (size_t i = 0; i < bmp.palette_count; ++i) {
                        int best = 0;
                        long best_dist = -1;
                        for (int j = 0; j < 256; ++j) {
                            const long dr =
                                (long)bmp.palette[i][0] -
                                palette.entries[j].r;
                            const long dg =
                                (long)bmp.palette[i][1] -
                                palette.entries[j].g;
                            const long db =
                                (long)bmp.palette[i][2] -
                                palette.entries[j].b;
                            const long dist =
                                dr * dr + dg * dg + db * db;
                            if (best_dist < 0 || dist < best_dist) {
                                best_dist = dist;
                                best = j;
                            }
                        }
                        color_map[i] = (uint8_t)best;
                    }
                }
                const int box_w = 260, box_h = 150;
                const int scale_w = bmp.width > box_w
                                        ? (bmp.width + box_w - 1) /
                                              box_w
                                        : 1;
                const int scale_h = bmp.height > box_h
                                        ? (bmp.height + box_h - 1) /
                                              box_h
                                        : 1;
                const int scale =
                    scale_w > scale_h ? scale_w : scale_h;
                for (int y = 0; y < bmp.height / scale; ++y)
                    for (int x = 0; x < bmp.width / scale; ++x)
                        Framebuffer_fill_rect(
                            fb, 50 + x, 290 + y, 1, 1,
                            color_map[bmp.pixels.data
                                          [(size_t)(y * scale) *
                                               (size_t)bmp.width +
                                           (size_t)(x * scale)]]);
            }
        }
        WinHelpBitmap_free(&bmp);
    }
    return true;
}
bool MainLoop_draw_help(MainLoop *self, Framebuffer *fb) {
    return MainLoop_draw_help_ex(self, fb, NULL);
}
bool MainLoop_draw_help_text(MainLoop *self, Framebuffer *fb,
                             DrawContext *ctx) {
    if (!fb || !MainLoop_help_text_open(self)) return false;
    SlString body;
    sl_string_init(&body);
    if (!modal_archive_text(ctx, self->help_text.code, &body))
        sl_string_assign(&body, "Help text unavailable.");
    ResolvedFont font = embedded_font();
    if (ctx) {
        font = resolve_font(&ctx->fonts, 1);
        if (!ResolvedFont_ok(&font))
            font = resolve_font(&ctx->fonts, 0);
    }
    const int w = fb->width < 360 ? fb->width - 16 : 344;
    const int x0 = (fb->width - w) / 2;
    const int y0 = 90;
    const int line_h = (font.height > 0 ? font.height : 12) + 2;
    /* Wrap by measured text width, up to 12 lines (original
     * window is 0x106 wide, height from
     * _win_GetStyleTextHeight).  Session 48: the old fixed
     * 44-char wrap overran the 344px box with the real font
     * (44 chars measure wider than the clip), clipping the
     * last word of most lines at the right edge. */
    const int avail_w = w - 13; /* x0+8 .. x0+w-5 clip */
    /* Line cap from the surface height (the narrower
     * measured wrap needs more lines than the old 12-line
     * cap allowed without truncating the text). */
    char lines[24][64];
    int max_lines = (fb->height - y0 - 28) / line_h;
    if (max_lines > 24) max_lines = 24;
    if (max_lines < 1) max_lines = 1;
    int nlines = 0;
    const char *p = sl_string_cstr(&body);
    while (*p && nlines < max_lines) {
        size_t n = strlen(p);
        if (n > 63) n = 63;
        while (n > 0 &&
               text_width(&font, sl_string_view_n(p, n)) >
                   avail_w)
            --n;
        if (n == 0) n = 1;
        if (p[n] && p[n] != ' ' && p[n] != '\n') {
            size_t m = n;
            while (m > 0 && p[m] != ' ' && p[m] != '\n') --m;
            if (m > 0) n = m;
        }
        const char *nl = strchr(p, '\n');
        if (nl && (size_t)(nl - p) < n) n = (size_t)(nl - p);
        if (n > 63) n = 63;
        memcpy(lines[nlines], p, n);
        lines[nlines][n] = '\0';
        ++nlines;
        p += n;
        while (*p == ' ' || *p == '\n') ++p;
    }
    const int h = 28 + (nlines > 0 ? nlines : 1) * line_h;
    Framebuffer_fill_rect(fb, x0, y0, w, h, 15);
    Framebuffer_fill_rect(fb, x0, y0, w, 18, 1);
    draw_text_clipped(fb, RectI_make(x0 + 4, y0, x0 + w - 5,
                                     y0 + 17),
                      x0 + 8, y0 + 3, sl_string_view("Help"),
                      &font, 15, sl_optional_u8_some(1));
    for (int i = 0; i < nlines; ++i)
        draw_text_clipped(
            fb,
            RectI_make(x0 + 4, y0 + 22 + i * line_h, x0 + w - 5,
                       y0 + 22 + (i + 1) * line_h - 1),
            x0 + 8, y0 + 22 + i * line_h,
            sl_string_view(lines[i]), &font, 0,
            sl_optional_u8_some(15));
    sl_string_free(&body);
    return true;
}

/* Census click dispatch (session 12): translate the _DoEvent
 * click into a CensusProcEvent and run the lifted _Proc* body
 * for the foreground census panel (_DoEvent switches on
 * win_id>>8 to the nine census procs [V]).  Navigation in the
 * result opens the target panel; caller hooks observe. */
/* Session 44: shift a just-opened popup from authored coords
 * (proc/object-rect space) to surface coords for draw and
 * hit-testing.  No-op when draw_offset_y is 0 (tests). */
static void main_loop_popup_to_surface(MainLoop *self,
                                       CensusPopupState *popup) {
    const int dy = self->panel.draw_offset_y;
    if (!popup || dy == 0) return;
    RectI *rects[6] = {&popup->rect, &popup->animal_rect,
                       &popup->plant_rect, &popup->all_animal_rect,
                       &popup->all_plant_rect, &popup->anchor_rect};
    for (int i = 0; i < 6; ++i) {
        rects[i]->top += dy;
        rects[i]->bottom += dy;
    }
    popup->anchor_y += dy;
}
/* Session 44: species-popup grid/all rects from the authored
 * window-18 (two-grid) or window-46 (attractor-Y single)
 * object rects, placed at the click anchor in authored
 * coords.  This is the coordinator step session 13 specified
 * but never wired: pre-fix the reconstructed default put
 * the All row above the grids while the authored All
 * buttons sit below them, and the window-18 labels drew at
 * the panel origin, far from the grids. */
static void main_loop_species_popup_rects(MainLoop *self,
                                          int object_id,
                                          int anchor_x, int anchor_y) {
    CensusProcState *st = &self->panel.census_state;
    st->popup_has_species_rects = false;
    if (!self->panel.windows) return;
    const bool single = object_id == 0x1711;
    const WindowDef *win = WingalfWindows_find(
        self->panel.windows, single ? 46 : 18);
    if (!win || win->objects.size < (single ? 2u : 5u)) return;
    RectI *dst[4] = {&st->popup_animal_rect, &st->popup_plant_rect,
                     &st->popup_all_animal_rect,
                     &st->popup_all_plant_rect};
    const int n = single ? 1 : 4;
    for (int i = 0; i < n; ++i) {
        const ObjectDef *o = &win->objects.data[i + 1];
        *dst[i] = RectI_make(anchor_x + o->client_rect[0],
                             anchor_y + o->client_rect[1],
                             anchor_x + o->client_rect[2],
                             anchor_y + o->client_rect[3]);
    }
    st->popup_has_species_rects = true;
}
static bool main_loop_census_click(MainLoop *self, MainPanel panel,
                                   const UiEvent *ev, int click_x,
                                   int click_y) {
    CensusWindowKind kind;
    if (!MainPanel_census_kind(panel, &kind)) return false;
    if (!self->panel.census_state.sim)
        self->panel.census_state.sim = self->sim;
    CensusProcEvent proc_ev;
    CensusProcEvent_init(&proc_ev);
    proc_ev.object_id = ev->object_id;
    proc_ev.x = click_x;
    proc_ev.y = click_y;
    proc_ev.double_click =
        (ev->event_word & kEventLeftDblClk) != 0;
    /* modifier_word: shift bits 0-1 (value 3), ctrl bit 2
     * (value 4) -- _ms_CheckKeyState(0x10/0x11) in the bodies. */
    proc_ev.shift_down = (ev->modifier_word & 3) != 0;
    proc_ev.ctrl_down = (ev->modifier_word & 4) != 0;
    RectI rect;
    RectI_init(&rect);
    if (main_loop_panel_object_rect(self, panel, ev->object_id,
                                    &rect)) {
        proc_ev.object_rect = rect;
        proc_ev.has_object_rect = true;
    }
    ++self->panel.census_dispatches;
    CensusProcResult r;
    CensusPopupState *popup = &self->panel.census_state.popup;
    if (popup->open && !popup->finished) {
        /* Session 13: press completes the deferred popup, then
         * resume runs the original proc continuation. */
        /* Popup rects are surface coords (session 44);
         * click_x/click_y are authored. */
        const int surf_y = click_y + self->panel.draw_offset_y;
        if (popup->kind == CensusPopup_Species)
            census_popup_release_species(
                popup, click_x, surf_y,
                self->panel.census_state.zoo_present,
                self->panel.census_state.leaf_present);
        else
            census_popup_choose(
                popup, census_popup_menu_hit(popup, click_x,
                                             surf_y));
        r = census_popup_resume(&self->panel.census_state,
                                &self->panel.census_hooks);
    } else {
        /* Species-popup geometry for a popup this click may
         * begin: authored window-18/46 rects at the anchor
         * (session 44); authored screen size bounds the
         * clamp (surface minus the menu-bar offset). */
        main_loop_species_popup_rects(self, ev->object_id, click_x,
                                      click_y);
        self->panel.census_state.popup_screen_w =
            self->panel.surface_w > 0 ? self->panel.surface_w : 640;
        self->panel.census_state.popup_screen_h =
            self->panel.surface_h > self->panel.draw_offset_y
                ? self->panel.surface_h - self->panel.draw_offset_y
                : 480;
        r = census_proc_handle(kind, &self->panel.census_state,
                               &proc_ev, &self->panel.census_hooks);
        if (r.popup_opened)
            main_loop_popup_to_surface(
                self, &self->panel.census_state.popup);
    }
    self->panel.last_census_result = r;
    printf("simlife_port: census click obj=0x%x at %d,%d "
           "handled=%d redraw=%d popup=%d\n",
           proc_ev.object_id, click_x, click_y, r.handled ? 1 : 0,
           r.redraw ? 1 : 0, r.popup_opened ? 1 : 0);
    bool changed = r.handled;
    bool census_nav = false;
    /* Navigation: census menu / prev-next buttons. */
    CensusWindowKind target_kind;
    if (r.open_menu_index != 0 &&
        census_kind_for_menu_index(r.open_menu_index, &target_kind)) {
        census_nav = true;
        changed = MainLoop_open_panel(
                      self, MainPanel_from_census_kind(target_kind)) ||
                  changed;
    } else if (r.open_attractor) {
        census_nav = true;
        changed = MainLoop_open_panel(self,
                                      MainPanel_CensusAttractor) ||
                  changed;
    } else if (r.open_foodweb) {
        census_nav = true;
        changed = MainLoop_open_panel(self, MainPanel_CensusFoodWeb) ||
                  changed;
    }
    else if (r.open_species_lab) {
        self->panel.bio.plant_mode = !r.lab_animal;
        if (r.lab_species >= 0 && r.lab_species < 32)
            self->panel.bio.species_index = r.lab_species;
        changed = MainLoop_open_panel(self, MainPanel_SpeciesLab) ||
                  changed;
    } else if (r.close_current)
        MainLoop_close_panel(self);
    /* _OpenCensusWindow [V]: with Shift held the other census
     * windows stay open.  The port draws one foreground panel,
     * but keep the previous census window in open_windows so a
     * later click on it foregrounds it (see
     * MainLoop_on_panel_event) instead of being dropped. */
    if (census_nav && proc_ev.shift_down &&
        self->panel.active != panel &&
        self->panel.active != MainPanel_None)
        main_loop_open_window(self, MainPanel_window_id(panel));
    if (r.redraw)
        main_loop_panel_redraw_flag(self, self->panel.active, 1);
    return changed;
}

/* Hunt 7: _ProcRibbonEvent 5:0x4a62 window-open / toggle subset
 * with its _TutorResponse producers.  Object ids from the jump
 * tables at 5:0x4aa6 (0x302..0x308), 5:0x4ad2 (0x320..0x336)
 * and 5:0x4b14 (0x402..0x42f), verified against seg05
 * disassembly; producer messages/delays from the decompiled
 * bodies at the handler addresses.  Only the surfaces the port
 * has are acted on; populate/world-design dialogs are unlifted,
 * so their producer messages fire and nothing else is faked.
 * Census ribbon opens the census menu in the original
 * (_ChooseCensusMenu); the port opens the graph panel, matching
 * MenuAction_CensusWindow [reconstructed].  Returns true when
 * the event was a ribbon press this table owns. */

/* --- Session 18 dialog panels ------------------------------------
 * _DoPopulateDialog (win 6), _ShowWorldDesignDLOG (win 2),
 * _ProcPhysicsDlg (win 16), _ProcAnimalGenome/_ProcPlantGenome
 * (win 14/15).  Object switches and _TutorResponse producers
 * transcribed from the decompiled bodies; closing a dialog
 * while the tutor message is in that dialog's range asks the
 * general-dialog 0x3f0 confirm and _BagTheTutorial on Yes
 * (populate ranges 0x510-0x515/0x51b-0x51f/0x521-0x522, world
 * 0x4f3-0x4fa, physics 0x547-0x54c, genome 0x4dd-0x4e0).
 * World effects (place/kill/build) go through the
 * dialog_action hook; the dialog state itself is exact. */
static bool main_loop_dialog_close(MainLoop *self, int lo, int hi,
                                   int lo2, int hi2) {
    const int msg = self->tutor.state.curr_msg;
    const bool in_range =
        msg != 0 && ((msg >= lo && msg <= hi) ||
                     (lo2 >= 0 && msg >= lo2 && msg <= hi2));
    if (in_range && self->tutor.state.menu_installed) {
        /* Confirm first; panel closes on dismiss either way
         * (pending handler), bagging only on Yes. */
        /* _gMiscStringPtrs ptr85 (session 30 item 2). */
        return MainLoop_show_general_dialog_text(
            self, 1008, 85, 0x3f0,
            MainModalPending_BagTutorial);
    }
    MainLoop_close_panel(self);
    return true;
}
static void main_loop_dialog_action(MainLoop *self, int action,
                                    int a, int b) {
    ++self->panel.dialog_actions;
    if (self->hooks.dialog_action.fn)
        self->hooks.dialog_action.fn(self->hooks.dialog_action.ctx,
                                     action, a, b);
}
/* --- Session 29 item 5: original value popups ------------------
 * _ProcPhysicsDlg / _ProcAnimalGenome / _ProcPlantGenome /
 * _ProcClimateLab open _ms_PopUpMenuResource (type-6 label
 * sets) on the discrete-field arrows; the port stepped/cycled
 * instead (hardcoded substitute).  With a type-6 payload from
 * the census menu_items hook the click now opens the original
 * popup (sel = current value, checked item, cancel = no
 * change); without data the step/cycle fallback remains so
 * the surface stays readable.  Sel mappings transcribed from
 * the decompiled bodies (see notes/session29_item5). */
enum {
    VF_PhysCost = 0, /* + row 0..19, popup 31 */
    VF_AnimalLimit = 20, /* popup 21 */
    VF_PlantLimit,       /* popup 24 */
    VF_Mutation,         /* popup 41 */
    VF_Lifespan,         /* popup 30 */
    VF_YearLen,          /* popup 34 */
    VF_DayLen,           /* popup 32 */
    VF_Gender,           /* popup 20 */
    VF_TurnType,         /* popup 27 */
    VF_TurnAngle,        /* popup 47 */
    VF_DieOff,           /* popup 22 */
    VF_Children,         /* popup 23 */
    VF_PlantGender,      /* popup 35 */
    VF_PlantStructure,   /* popup 36 */
    VF_PlantSeeds,       /* popup 37 */
    VF_PlantSeason,      /* popup 38 */
    VF_ClimatePeak,      /* + 0..2, popup 38 */
    /* Session 58: Gene Order slots (_ProcGeneOrder). */
    VF_GenePlant,        /* + 0..8, popup 26 */
    VF_GeneAnimal = VF_GenePlant + 9, /* + 0..31, popup 39 */
    VF_Crossovers = VF_GeneAnimal + 32, /* popup 48 */
    VF_Count = VF_Crossovers + 1
};
/* Physics cost rows: arrow object, SimState field offset,
 * value range.  Same rows the step fallback uses. */
static const struct { int arrow; size_t off; int lo, hi; }
kPhysCostRows[20] = {
    {0x1005, offsetof(SimState, gSwimCostExp), 0, 4},
    {0x1008, offsetof(SimState, gWalkCostExp), 0, 4},
    {0x100b, offsetof(SimState, gClimbCostExp), 0, 4},
    {0x100f, offsetof(SimState, gFlyCostExp), 0, 4},
    {0x1012, offsetof(SimState, gAnimalFoodValueExp), 0, 4},
    {0x1015, offsetof(SimState, gPlantFoodValueExp), 0, 4},
    {0x1018, offsetof(SimState, gFilterFoodValueExp), 0, 4},
    {0x101b, offsetof(SimState, gFruitFoodValueExp), 0, 4},
    {0x101e, offsetof(SimState, gNectarFoodValueExp), 0, 4},
    {0x1022, offsetof(SimState, gSeedsFoodValueExp), 0, 4},
    {0x1030, offsetof(SimState, gPreGestationCostExp), 3, 7},
    {0x1033, offsetof(SimState, gPreGrowthCostExp), 9, 13},
    {0x1037, offsetof(SimState, gHealingCostExp), 0, 4},
    {0x103c, offsetof(SimState, gToxinHealthCostExp), 7, 11},
    {0x103f, offsetof(SimState, gPlagueHealthCostExp), 7, 11},
    {0x1042, offsetof(SimState, gOldAgeHealthCostExp), 7, 11},
    {0x1045, offsetof(SimState, gCrowdingHealthCostExp), 7, 11},
    {0x1049, offsetof(SimState, gBattleHealthCostExp), 7, 11},
    {0x104c, offsetof(SimState, gPlantFoodFactor), 8, 12},
    {0x104f, offsetof(SimState, gPlantEvapFactor), 4, 8},
};
static int16_t *phys_cost_field(MainLoop *self, int row) {
    return (int16_t *)((char *)self->sim + kPhysCostRows[row].off);
}
/* Descriptor for (panel, object): field + popup resource, or
 * field -1 when the object is not a value-popup arrow. */
static int value_popup_descriptor(MainPanel panel, int object_id,
                                  int *resource) {
    *resource = 0;
    if (panel == MainPanel_Physics) {
        for (int i = 0; i < 20; ++i)
            if (kPhysCostRows[i].arrow == object_id) {
                *resource = 31;
                return VF_PhysCost + i;
            }
        switch (object_id) {
            case 0x1060: *resource = 21; return VF_AnimalLimit;
            case 0x1066: *resource = 24; return VF_PlantLimit;
            case 0x1063: *resource = 41; return VF_Mutation;
            case 0x106f: case 0x1070:
                *resource = 30; return VF_Lifespan;
            case 0x1069: *resource = 34; return VF_YearLen;
            case 0x106c: *resource = 32; return VF_DayLen;
            default: return -1;
        }
    }
    if (panel == MainPanel_AnimalGenome) {
        switch (object_id) {
            case 0xe0e: *resource = 20; return VF_Gender;
            case 0xe06: *resource = 27; return VF_TurnType;
            case 0xe47: *resource = 47; return VF_TurnAngle;
            case 0xe2e: *resource = 22; return VF_DieOff;
            case 0xe55: *resource = 23; return VF_Children;
            default: return -1;
        }
    }
    if (panel == MainPanel_PlantGenome) {
        switch (object_id) {
            case 0xf17: *resource = 35; return VF_PlantGender;
            case 0xf18: *resource = 36; return VF_PlantStructure;
            case 0xf19: *resource = 37; return VF_PlantSeeds;
            case 0xf1a: *resource = 38; return VF_PlantSeason;
            default: return -1;
        }
    }
    if (panel == MainPanel_ClimateLab) {
        switch (object_id) {
            case 0x1309: *resource = 38; return VF_ClimatePeak;
            case 0x130c: *resource = 38; return VF_ClimatePeak + 1;
            case 0x1310: *resource = 38; return VF_ClimatePeak + 2;
            default: return -1;
        }
    }
    if (panel == MainPanel_GeneOrder) {
        if (object_id >= 0x2b03 && object_id <= 0x2b0b) {
            *resource = 26;
            return VF_GenePlant + (object_id - 0x2b03);
        }
        if (object_id >= 0x2b0c && object_id <= 0x2b2b) {
            *resource = 39;
            return VF_GeneAnimal + (object_id - 0x2b0c);
        }
        if (object_id == 0x2b35) {
            *resource = 48;
            return VF_Crossovers;
        }
        return -1;
    }
    return -1;
}
static int value_popup_current_sel(MainLoop *self, int field) {
    SimState *s = self->sim;
    uint8_t *sp = self->panel.genome_scratch_proto;
    uint8_t *si = self->panel.genome_scratch_inner;
    if (field >= VF_PhysCost && field < VF_PhysCost + 20) {
        const int row = field - VF_PhysCost;
        int v = *phys_cost_field(self, row) - kPhysCostRows[row].lo;
        if (v < 0) v = 0;
        if (v > 4) v = 4;
        return v + 1;
    }
    if (field >= VF_GenePlant && field < VF_GenePlant + 9) {
        int v = s->gLeafGeneOrder[field - VF_GenePlant];
        if (v < 1) v = 1;
        if (v > 9) v = 9;
        return v;
    }
    if (field >= VF_GeneAnimal && field < VF_GeneAnimal + 32) {
        int v = s->gMeatGeneOrder[field - VF_GeneAnimal];
        if (v < 1) v = 1;
        if (v > 32) v = 32;
        return v;
    }
    if (field == VF_Crossovers) {
        switch (s->gNumCrossOvers) {
            case 1: return 1;
            case 2: return 2;
            case 4: return 3;
            case 8: return 4;
            default: return 2;
        }
    }
    switch (field) {
        case VF_AnimalLimit: {
            int v = s->gAnimalNumFactor;
            if (v < 0) v = 0;
            if (v > 6) v = 6;
            return v + 1;
        }
        case VF_PlantLimit: {
            static const int kVals[8] = {255, 127, 63, 31,
                                         15, 7, 3, 1};
            for (int i = 0; i < 8; ++i)
                if (s->gPlantNumFactor == kVals[i]) return i + 1;
            return 1;
        }
        case VF_Mutation: {
            static const int kVals[6] = {-1, 0, 2, 4, 6, 8};
            for (int i = 0; i < 6; ++i)
                if (s->gMutationExp == kVals[i]) return i + 1;
            return 4;
        }
        case VF_Lifespan: {
            int v = s->gLifeSpanExp;
            if (v < 0) v = 0;
            if (v > 4) v = 4;
            return v + 1;
        }
        case VF_YearLen: {
            int v = (int)s->gDaysPerYearExp - 3;
            if (v < 1) v = 1;
            if (v > 5) v = 5;
            return v;
        }
        case VF_DayLen: {
            int v = (int)s->gTicksPerDayExp - 2;
            if (v < 1) v = 1;
            if (v > 6) v = 6;
            return v;
        }
        case VF_Gender: {
            static const int kSel[4] = {2, 1, 3, 4};
            return kSel[si[0x28] & 3];
        }
        case VF_TurnType: {
            const int bits = si[0x2b] & 0x0c;
            return bits == 0x0c ? 3 : bits == 8 ? 2 : 1;
        }
        case VF_TurnAngle: return (si[0x2b] & 3) + 1;
        case VF_DieOff: {
            const int bits = sp[0x4b] & 0x0c;
            return bits == 0x0c ? 1 : bits == 8 ? 2 : 3;
        }
        case VF_Children: return (sp[0x4b] & 3) + 1;
        case VF_PlantGender: return ((sp[0x4a] >> 6) & 3) + 1;
        case VF_PlantStructure: return ((sp[0x4a] >> 4) & 3) + 1;
        case VF_PlantSeeds: return ((sp[0x4a] >> 2) & 3) + 1;
        case VF_PlantSeason: return ((sp[0x4c] >> 6) & 3) + 1;
        default: { /* climate peaks */
            int16_t *peaks[3] = {&s->gYearDayLenPeak,
                                 &s->gYearRainfallPeak,
                                 &s->gYearTempPeak};
            return ((*peaks[field - VF_ClimatePeak] >> 6) & 3) + 1;
        }
    }
}
static void value_popup_apply(MainLoop *self, int field, int choice) {
    SimState *s = self->sim;
    uint8_t *sp = self->panel.genome_scratch_proto;
    uint8_t *si = self->panel.genome_scratch_inner;
    if (choice < 1) return; /* cancel: original leaves value */
    if (field >= VF_PhysCost && field < VF_PhysCost + 20) {
        const int row = field - VF_PhysCost;
        int v = kPhysCostRows[row].lo + choice - 1;
        if (v > kPhysCostRows[row].hi) v = kPhysCostRows[row].hi;
        *phys_cost_field(self, row) = (int16_t)v;
        make_physics_consistent(s, NULL);
        return;
    }
    /* Session 58 _ProcGeneOrder: choosing a gene swaps it
     * with the slot currently holding that value, keeping
     * the order a permutation.  Cancel (choice<1) already
     * returned above. */
    if (field >= VF_GenePlant && field < VF_GenePlant + 9) {
        if (choice > 9) return;
        const int slot = field - VF_GenePlant;
        for (int i = 0; i < 9; ++i)
            if (s->gLeafGeneOrder[i] == choice) {
                s->gLeafGeneOrder[i] = s->gLeafGeneOrder[slot];
                break;
            }
        s->gLeafGeneOrder[slot] = (uint8_t)choice;
        return;
    }
    if (field >= VF_GeneAnimal && field < VF_GeneAnimal + 32) {
        if (choice > 32) return;
        const int slot = field - VF_GeneAnimal;
        for (int i = 0; i < 32; ++i)
            if (s->gMeatGeneOrder[i] == choice) {
                s->gMeatGeneOrder[i] = s->gMeatGeneOrder[slot];
                break;
            }
        s->gMeatGeneOrder[slot] = (uint8_t)choice;
        return;
    }
    if (field == VF_Crossovers) {
        if (choice <= 4)
            s->gNumCrossOvers = (uint8_t)(1 << (choice - 1));
        return;
    }
    switch (field) {
        case VF_AnimalLimit:
            /* Session 29 item 7: bound like every other field
             * (factor range 0..6); an oversized payload row
             * must not write an out-of-range factor. */
            if (choice <= 7)
                s->gAnimalNumFactor = (int16_t)(choice - 1);
            break;
        case VF_PlantLimit: {
            static const int kVals[8] = {255, 127, 63, 31,
                                         15, 7, 3, 1};
            if (choice <= 8)
                s->gPlantNumFactor = (int16_t)kVals[choice - 1];
            break;
        }
        case VF_Mutation: {
            static const int kVals[6] = {-1, 0, 2, 4, 6, 8};
            if (choice <= 6)
                s->gMutationExp = (int16_t)kVals[choice - 1];
            break;
        }
        case VF_Lifespan:
            if (choice <= 5) s->gLifeSpanExp = (int16_t)(choice - 1);
            break;
        case VF_YearLen:
            if (choice <= 5) s->gDaysPerYearExp = choice + 3;
            break;
        case VF_DayLen:
            if (choice <= 6) s->gTicksPerDayExp = choice + 2;
            break;
        case VF_Gender: {
            static const int kBits[4] = {1, 0, 2, 3};
            if (choice <= 4)
                si[0x28] = (uint8_t)((si[0x28] & 0xfc) |
                                     kBits[choice - 1]);
            break;
        }
        case VF_TurnType:
            /* Sel 1 (Looping) randomises bit 2 in the
             * original (_Random); both 0 and 4 read Looping,
             * so the existing bit is kept -- no RNG-stream
             * consumption is invented here. */
            if (choice == 1) si[0x2b] &= 0xf7;
            else if (choice == 2)
                si[0x2b] = (uint8_t)((si[0x2b] & 0xf3) | 8);
            else if (choice == 3)
                si[0x2b] = (uint8_t)((si[0x2b] & 0xf3) | 0x0c);
            break;
        case VF_TurnAngle:
            if (choice <= 4)
                si[0x2b] = (uint8_t)((si[0x2b] & 0xfc) |
                                     (choice - 1));
            break;
        case VF_DieOff:
            if (choice == 1)
                sp[0x4b] = (uint8_t)((sp[0x4b] & 0xf3) | 0x0c);
            else if (choice == 2)
                sp[0x4b] = (uint8_t)((sp[0x4b] & 0xf3) | 8);
            else if (choice == 3)
                sp[0x4b] = (uint8_t)((sp[0x4b] & 0xf3) | 4);
            break;
        case VF_Children:
            if (choice <= 4)
                sp[0x4b] = (uint8_t)((sp[0x4b] & 0xfc) |
                                     (choice - 1));
            break;
        case VF_PlantGender:
            if (choice <= 4)
                sp[0x4a] = (uint8_t)((sp[0x4a] & 0x3f) |
                                     ((choice - 1) << 6));
            break;
        case VF_PlantStructure:
            if (choice <= 4)
                sp[0x4a] = (uint8_t)((sp[0x4a] & 0xcf) |
                                     ((choice - 1) << 4));
            break;
        case VF_PlantSeeds:
            if (choice <= 4)
                sp[0x4a] = (uint8_t)((sp[0x4a] & 0xf3) |
                                     ((choice - 1) << 2));
            break;
        case VF_PlantSeason:
            if (choice <= 4)
                sp[0x4c] = (uint8_t)((sp[0x4c] & 0x3f) |
                                     ((choice - 1) << 6));
            break;
        default: { /* climate peaks */
            int16_t *peaks[3] = {&s->gYearDayLenPeak,
                                 &s->gYearRainfallPeak,
                                 &s->gYearTempPeak};
            if (choice <= 4)
                *peaks[field - VF_ClimatePeak] =
                    (int16_t)((choice - 1) << 6);
            break;
        }
    }
    if (field >= VF_AnimalLimit && field <= VF_DayLen)
        make_physics_consistent(s, NULL);
}
/* Open the original popup for this arrow when its type-6
 * payload is available; false = caller keeps step/cycle. */
static bool main_loop_value_popup_open(MainLoop *self,
                                       MainPanel panel,
                                       const UiEvent *ev) {
    int resource = 0;
    const int field =
        value_popup_descriptor(panel, ev->object_id, &resource);
    if (field < 0) return false;
    const uint8_t *payload = NULL;
    size_t size = 0;
    if (!self->panel.census_hooks.menu_items.fn ||
        !self->panel.census_hooks.menu_items.fn(
            self->panel.census_hooks.menu_items.ctx, resource,
            &payload, &size) ||
        !payload || size == 0)
        return false;
    CensusPopupState *popup = &self->panel.value_popup;
    census_popup_menu_begin_payload(
        popup, resource, payload, size,
        value_popup_current_sel(self, field));
    if (!popup->open || popup->finished) return false;
    popup->anchor_x = ev->x + self->panel.origin_x;
    popup->anchor_y = ev->y + self->panel.origin_y;
    RectI rect;
    RectI_init(&rect);
    if (main_loop_panel_object_rect(self, panel, ev->object_id,
                                    &rect)) {
        popup->anchor_rect = rect;
        popup->has_anchor_rect = true;
        popup->anchor_x = rect.left;
        popup->anchor_y = rect.bottom + 1;
    }
    /* Provisional rect so hit-testing works before the next
     * draw refines the width (item height 14, census_graph). */
    popup->rect = RectI_make(popup->anchor_x, popup->anchor_y,
                             popup->anchor_x + 179,
                             popup->anchor_y +
                                 (popup->item_count - 1) * 14 + 3);
    /* Session 44: surface coords, like the census popup. */
    main_loop_popup_to_surface(self, popup);
    self->panel.value_popup_field = field;
    ++self->panel.value_popup_opens;
    return true;
}

/* Session 60: LifeOps submodes.  DGROUP tables indexed by
 * popup item (0 dummy, 5/8 separators): value 0xbc8 (equals
 * the index for real items), cursor 0xbe2, tool-string
 * index 0xbfc into table 1021.  Popup resource 0x2a:
 * Populate/Smite/Move/Clone/-/The Carrot/Highlight/-/
 * Show Genes/Show Variables/Show Phenotype/Speciate. */
static const int16_t kLifeOpsCursor[13] = {
    -1, 0x3f0, 0x3f6, 0x3f7, 0x3f2, 0, 0x3f3,
    0x3f5, 0, 0x3f8, 0x3fb, 0x3f9, 0x3fa};
static const int16_t kLifeOpsStrIndex[13] = {
    -1, 7, 8, 9, 10, 0, 11, 12, 0, 13, 14, 15, 16};
static void main_loop_lifeops_apply(MainLoop *self, int sel) {
    if (sel > 0 && sel <= 12 && kLifeOpsStrIndex[sel] != 0) {
        self->sim->gLifeOpsTool = (int16_t)sel;
        if (self->input) {
            self->input->state.cursor_num = kLifeOpsCursor[sel];
            self->input->state.edit_tool_str_index =
                kLifeOpsStrIndex[sel];
        }
    }
    /* Tutor producers conditional on resulting submode
     * (5:0x60e6); the old unconditional five were wrong. */
    switch (self->sim->gLifeOpsTool) {
        case 1:
            MainLoop_tutor_response(self, 0x4b8, 0x96);
            MainLoop_tutor_response(self, 0x4ca, 0x96);
            break;
        case 2: MainLoop_tutor_response(self, 0x4e2, 0x96); break;
        case 9: MainLoop_tutor_response(self, 0x4db, 0x96); break;
        case 10: MainLoop_tutor_response(self, 0x4d2, 0x96); break;
        default: break;
    }
}
static void main_loop_lifeops_popup_open(MainLoop *self,
                                         const UiEvent *ev) {
    const uint8_t *payload = NULL;
    size_t size = 0;
    int sel = self->sim->gLifeOpsTool;
    /* _gLifeOpsTool inits to 1 (_InitSim/_InitGlobals);
     * an out-of-range value cannot occur in the original. */
    if (sel < 1 || sel > 12) sel = 1;
    if (!self->panel.census_hooks.menu_items.fn ||
        !self->panel.census_hooks.menu_items.fn(
            self->panel.census_hooks.menu_items.ctx, 0x2a,
            &payload, &size) ||
        !payload || size == 0) {
        /* No data: no popup; bio tool already selected by
         * input, current submode stands (cancel semantics). */
        main_loop_lifeops_apply(self, sel);
        return;
    }
    CensusPopupState *popup = &self->panel.value_popup;
    census_popup_menu_begin_payload(popup, 0x2a, payload, size, sel);
    if (!popup->open || popup->finished) {
        main_loop_lifeops_apply(self, sel);
        return;
    }
    /* Anchor at the ribbon button; original passes
     * (rect.left, 0) client coords -- exact surface mapping
     * not oracle-verified, button-anchored is labelled. */
    popup->anchor_x = ev->x;
    /* ev is in authoring coords below the 17px menu bar;
     * +20 button height +17 menu = surface coords, so
     * drawn item == clicked item. */
    popup->anchor_y = ev->y + 37;
    popup->rect = RectI_make(popup->anchor_x, popup->anchor_y,
                             popup->anchor_x + 179,
                             popup->anchor_y +
                                 (popup->item_count - 1) * 14 + 3);
    self->panel.value_popup_field = -1;
    self->panel.lifeops_popup_pending = true;
    ++self->panel.lifeops_popup_opens;
}

/* Session 45: complete an open value popup from a press in
 * surface coords, wherever it lands.  The popup items are not
 * registered WINGALF objects, so routing completion only
 * through MainLoop_on_panel_event meant a pick over a
 * non-object area (Climate Peak items over the graph) fell
 * through to the map tool and a cancel click outside the
 * panel left the popup stuck open.  TrackPopupMenu
 * semantics: pick applies, click elsewhere cancels, either
 * way the press is consumed.  Returns false when no value
 * popup is open. */
static bool main_loop_value_popup_complete(MainLoop *self, int x,
                                           int y) {
    CensusPopupState *popup = &self->panel.value_popup;
    if (!popup->open || popup->finished) return false;
    const int choice = census_popup_menu_hit(popup, x, y);
    census_popup_choose(popup, choice);
    if (self->panel.lifeops_popup_pending) {
        /* popup.sel is the pick, or the preselected current
         * submode on cancel (original reapplies it). */
        main_loop_lifeops_apply(self, popup->sel);
        if (choice >= 1) ++self->panel.lifeops_popup_choices;
        self->panel.lifeops_popup_pending = false;
    } else if (choice >= 1 && self->panel.value_popup_field >= 0) {
        value_popup_apply(self, self->panel.value_popup_field,
                          choice);
        ++self->panel.value_popup_choices;
    }
    popup->open = false;
    self->panel.value_popup_field = -1;
    ++self->panel.click_actions;
    main_loop_panel_redraw_flag(self, self->panel.active, 1);
    return true;
}
bool MainLoop_on_value_popup_click(MainLoop *self, int x, int y) {
    if (!self || !self->panel.value_popup.open ||
        self->panel.value_popup.finished)
        return false;
    ++self->panel.clicks;
    return main_loop_value_popup_complete(self, x, y);
}
int MainLoop_value_popup_sel(MainLoop *self, MainPanel panel,
                             int object_id, int *resource_out) {
    if (resource_out) *resource_out = 0;
    if (!self) return -1;
    int resource = 0;
    const int field =
        value_popup_descriptor(panel, object_id, &resource);
    if (field < 0) return -1;
    if (resource_out) *resource_out = resource;
    return value_popup_current_sel(self, field);
}

/* --- Session 30 item 1: Build World OK sequence -----------------
 * _ShowWorldDesignDLOG 5:0x0f40, decompiled + disassembly
 * checked.  Make It So (0x212): tutor-bag confirm when the
 * tutor message is in 0x4f3..0x4fa; then _CheckSaveGame
 * (type-10 0x7d9) when no tutor message (the original also
 * skips it when the unmodelled startup flag DGROUP 0xbb82
 * is 1); then the tail confirms with gauges/size still
 * unwritten:
 *   - partial things 1..4 (or population 0, or tutor active):
 *     same size -> _ShowMessage info (style 0x40, OK only),
 *     size change -> _VerifyMessage Yes/No (style 0x24);
 *     No cancels the whole build, Yes converts things to 5.
 *     Text: _gWorldStringPtrs[48] + [35+things] + [49 info /
 *     50 verify], gMessagesOn forced on for the message.
 *   - things 5 with population and no tutor:
 *     _ShowGeneralDialog(_gWorldStringPtrs[1], 0x3f0) wipe
 *     confirm; No cancels.
 *   - invalid things: no message, build proceeds (no wipe).
 * Only then are gauges read to fields, gWorldSize set, the
 * population wiped (things 5, inside World_build_world) and
 * _BuildAWorld run (dialog_action 3 hook). */
static void main_loop_build_do(MainLoop *self) {
    MainPanelState *p = &self->panel;
    int16_t *fields[9] = {
        &self->sim->gTempPct, &self->sim->gRegionalPct,
        &self->sim->gHumidPct, &self->sim->gWaterPct,
        &self->sim->gMountainsPct, &self->sim->gToxinsPct,
        &self->sim->gMutagensPct, &self->sim->gFoodPct,
        &self->sim->gWallsPct};
    for (int i = 0; i < 9; ++i)
        if (p->build_gauges[i] >= 0)
            *fields[i] = (int16_t)p->build_gauges[i];
    if (p->world_size_code != self->sim->gWorldSize &&
        self->sim->gThingsToCreate != 5)
        self->sim->gThingsToCreate = 5;
    self->sim->gWorldSize = (int16_t)p->world_size_code;
    MainLoop_tutor_response(self, 0x4fb, 0x96);
    main_loop_dialog_action(self, 3, p->world_size_code,
                            (int)p->world_options);
    MainLoop_close_panel(self);
}
static void main_loop_build_cancel(MainLoop *self) {
    MainPanelState *p = &self->panel;
    for (int i = 0; i < 9; ++i) p->build_gauges[i] = -1;
    p->world_size_code = self->sim->gWorldSize;
    MainLoop_close_panel(self);
}
static void main_loop_build_confirm_stage(MainLoop *self) {
    const int things = self->sim->gThingsToCreate;
    const bool partial_branch =
        self->sim->gWorldPopulation == 0 || things != 5 ||
        self->tutor.state.curr_msg != 0;
    if (!partial_branch) {
        MainLoop_show_general_dialog(
            self, 0x3f0, MainModalPending_BuildWipeConfirm);
        return;
    }
    if (things < 1 || things > 4) {
        main_loop_build_do(self);
        return;
    }
    const bool size_changed =
        self->panel.world_size_code != self->sim->gWorldSize;
    /* _VerifyMessage/_ShowMessage gate on !iconic &&
     * (gMessagesOn || win 0x1500 active); the dialog forces
     * gMessagesOn on, so only iconic suppresses, and a
     * suppressed verify returns Yes. */
    if (self->modal.iconic) {
        if (size_changed) self->sim->gThingsToCreate = 5;
        main_loop_build_do(self);
        return;
    }
    main_loop_modal_present(
        self, MainModal_General, things, -1, -1,
        size_changed ? 0x24 : 0x40,
        size_changed ? MainModalPending_BuildVerify
                     : MainModalPending_BuildInfo);
}
static void main_loop_build_save_stage(MainLoop *self) {
    if (self->tutor.state.curr_msg != 0) {
        main_loop_build_confirm_stage(self);
        return;
    }
    main_loop_modal_present(self, MainModal_SavePrompt, 0x7d9,
                            -1, -1, 0x23,
                            MainModalPending_BuildSavePrompt);
}
static bool main_loop_build_tutor_bag_gate(MainLoop *self,
                                           bool cancel) {
    const int msg = self->tutor.state.curr_msg;
    if (msg < 0x4f3 || msg > 0x4fa) return false;
    MainLoop_show_general_dialog_text(
        self, 1008, 85, 0x3f0,
        cancel ? MainModalPending_BuildBagTutorialCancel
               : MainModalPending_BuildBagTutorial);
    return true;
}
static bool main_loop_dialog_click(MainLoop *self, MainPanel panel,
                                   const UiEvent *ev) {
    const int id = ev->object_id;
    MainPanelState *p = &self->panel;
    switch (panel) {
        case MainPanel_Populate:
            switch (id) {
                case 0x602: /* place mode A: producer 0x51c */
                    p->populate_mode = 9;
                    MainLoop_tutor_response(self, 0x51c, 0x96);
                    return true;
                case 0x603: /* place mode B */
                    p->populate_mode = 10;
                    MainLoop_tutor_response(self, 0x512, 0x96);
                    return true;
                case 0x604: /* kill mode */
                    p->populate_mode = 11;
                    return true;
                case 0x605:
                    p->populate_placement = 0x12; /* land */
                    self->sim->gPopulatePlacement = 0x12;
                    MainLoop_tutor_response(self, 0x513, 0x96);
                    MainLoop_tutor_response(self, 0x51f, 0x96);
                    return true;
                case 0x606:
                    p->populate_placement = 0x13; /* water */
                    self->sim->gPopulatePlacement = 0x13;
                    MainLoop_tutor_response(self, 0x522, 0x96);
                    return true;
                case 0x607:
                    p->populate_placement = 0x18; /* anywhere */
                    self->sim->gPopulatePlacement = 0x18;
                    return true;
                case 0x60c: {
                    /* Session 59: species-select popup
                     * (_DoPopulateDialog 9:0x0734):
                     * _gSpeciesSelAllEnable=1, popup at the
                     * event point +4,+4, press-hold-release;
                     * the pick lands in
                     * MainLoop_on_census_release.  Replaces
                     * the cycle-on-click fallback (Shift for
                     * plants was Help-text-only). */
                    CensusProcState *st = &p->census_state;
                    if (!st->sim) st->sim = self->sim;
                    const int anchor_x =
                        ev->x + p->origin_x + 4;
                    const int anchor_y =
                        ev->y + p->origin_y + 4;
                    main_loop_species_popup_rects(
                        self, id, anchor_x, anchor_y);
                    st->popup_screen_w =
                        p->surface_w > 0 ? p->surface_w : 640;
                    st->popup_screen_h =
                        p->surface_h > p->draw_offset_y
                            ? p->surface_h - p->draw_offset_y
                            : 480;
                    st->species_sel_all_enable = true;
                    census_popup_species_begin(
                        &st->popup, true, anchor_x, anchor_y,
                        st->popup_has_species_rects
                            ? &st->popup_animal_rect
                            : NULL,
                        st->popup_has_species_rects
                            ? &st->popup_plant_rect
                            : NULL,
                        st->popup_has_species_rects
                            ? &st->popup_all_animal_rect
                            : NULL,
                        st->popup_has_species_rects
                            ? &st->popup_all_plant_rect
                            : NULL,
                        st->popup_screen_w, st->popup_screen_h,
                        st->graph_selected,
                        st->graph_animal_down != 0,
                        st->graph_all_down != 0);
                    main_loop_popup_to_surface(self, &st->popup);
                    p->populate_popup_pending = true;
                    ++p->populate_popup_opens;
                    return true;
                }
                case 0x60d: /* count +1, Ctrl(Option) +10 */
                    /* _DoPopulateDialog 9:0x0000 case 0x60d:
                     * modifier word bit 2 (Ctrl/Option, not
                     * Shift as an earlier comment claimed)
                     * selects +10; result clamped to 400
                     * (395+10 -> 400, not 405).  The original
                     * first re-reads the count edit control;
                     * the port has no text field, so the state
                     * count is the value (documented gap). */
                    MainLoop_tutor_response(self, 0x515, 400);
                    p->populate_count +=
                        (ev->modifier_word & 4) ? 10 : 1;
                    if (p->populate_count > 400)
                        p->populate_count = 400;
                    self->sim->gPopulatePlaceNumber =
                        (int16_t)p->populate_count;
                    return true;
                case 0x60e: /* count -1, Ctrl -10, floor 1 */
                    p->populate_count -=
                        (ev->modifier_word & 4) ? 10 : 1;
                    if (p->populate_count < 1)
                        p->populate_count = 1;
                    self->sim->gPopulatePlaceNumber =
                        (int16_t)p->populate_count;
                    return true;
                case 0x60f: /* help text 0x46f */
                    MainLoop_tutor_response(self, 0x549, 0x96);
                    MainLoop_tutor_response(self, 0x511, 0x96);
                    main_loop_help_text(self, 0x46f);
                    return true;
                case 0x608: /* Make it so: place or kill, then
                             * producers 0x520/0x523/0x516 */
                    if (p->populate_mode == 11)
                        main_loop_dialog_action(
                            self, 2, p->populate_count,
                            p->populate_species |
                                (p->populate_plant ? 0x100 : 0) |
                                (p->populate_placement << 16) |
                                (p->populate_mode << 24));
                    else {
                        MainLoop_tutor_response(self, 0x520, 0x96);
                        MainLoop_tutor_response(self, 0x523, 0x96);
                        MainLoop_tutor_response(self, 0x516, 0x96);
                        main_loop_dialog_action(
                            self, 1, p->populate_count,
                            p->populate_species |
                                (p->populate_plant ? 0x100 : 0) |
                                (p->populate_placement << 16) |
                                (p->populate_mode << 24));
                    }
                    return main_loop_dialog_close(self, 0x510,
                                                  0x515, 0x51b,
                                                  0x51f);
                case 0x609: /* Never Mind: close, no action */
                    return main_loop_dialog_close(self, 0x510,
                                                  0x515, 0x51b,
                                                  0x51f);
                default:
                    return false;
            }
        case MainPanel_WorldDesign:
            if (id != 0x226) p->world_name_editing = false;
            switch (id) {
                case 0x226: /* New World Name edit field */
                    p->world_name_editing = true;
                    return true;
                case 0x20d: p->world_size_code = 0; return true;
                case 0x20e: p->world_size_code = 1; return true;
                case 0x20f: p->world_size_code = 4; return true;
                case 0x210: p->world_size_code = 0x10; return true;
                case 0x211: /* Never Mind: discard pending;
                             * tutor-bag confirm first, No
                             * stays in the dialog. */
                    if (main_loop_build_tutor_bag_gate(self, true))
                        return true;
                    main_loop_build_cancel(self);
                    return true;
                case 0x212: /* Make It So: confirm sequence
                             * (bag/save/info/verify/wipe),
                             * then gauges+size+build. */
                    if (main_loop_build_tutor_bag_gate(self, false))
                        return true;
                    main_loop_build_save_stage(self);
                    return true;
                case 0x225: main_loop_help_text(self, 2000); return true;
                default:
                    if (id >= 0x21c && id <= 0x224) {
                        /* Gauge click: pending value from click
                         * position (drag handled in panel_drag). */
                        RectI r; RectI_init(&r);
                        int v = 0x20;
                        if (main_loop_panel_object_rect(self, panel,
                                                        id, &r))
                            v = main_loop_lab_gauge_value(
                                    r, ev->x + p->origin_x,
                                    ev->y + p->origin_y) *
                                0x40 / 255;
                        p->build_gauges[id - 0x21c] = v;
                        if (id == 0x21f)
                            MainLoop_tutor_response(self, 0x4f7, 0x96);
                        if (id == 0x220)
                            MainLoop_tutor_response(self, 0x4f6, 0x96);
                        if (id == 0x223)
                            MainLoop_tutor_response(self, 0x4f9, 0x96);
                        if (id == 0x224)
                            MainLoop_tutor_response(self, 0x4f8, 0x96);
                        return true;
                    }
                    if (id >= 0x213 && id <= 0x21b) {
                        static const int kHelp[9] = {
                            0x466, 0x464, 0x465, 0x46a, 0x46c,
                            0x46b, 0x46d, 0x467, 0x468};
                        main_loop_help_text(self, kHelp[id - 0x213]);
                        return true;
                    }
                    if (id == 0x227) { main_loop_help_text(self, 0x469); return true; }
                    if (id == 0x228) { main_loop_help_text(self, 0x46e); return true; }
                    return false;
            }
        case MainPanel_WorldOptions:
            /* _DoWorldBuildingOptionDLOG 5:0xbfaa (disassembly
             * checked): pending locals only until Make It So.
             * 0x2002 toggles gShowWorldSteps (0 -> -1, nonzero
             * -> 0); 0x2003 toggles gMakeLakes (1 -> 0, else
             * 1) and falls through into things = 5 (verified
             * in the raw disassembly at 5:0xc150..0xc1a0, an
             * original quirk, preserved); 0x2004..0x2008 set
             * things 1..5; 0x2009/fa0d commit, 0x200a/fa1b
             * discard.  Session 29's note had 0x2009/0x200a
             * swapped; the commit path writes the locals. */
            switch (id) {
                case 0x2002:
                    p->opt_show_steps =
                        p->opt_show_steps == 0 ? -1 : 0;
                    return true;
                case 0x2003:
                    p->opt_make_lakes =
                        p->opt_make_lakes == 1 ? 0 : 1;
                    p->opt_things = 5; /* fallthrough quirk */
                    return true;
                case 0x2004: case 0x2005: case 0x2006:
                case 0x2007: case 0x2008:
                    p->opt_things = id - 0x2003;
                    return true;
                case 0x2009: case 0xfa0d: /* Make It So */
                    self->sim->gShowWorldSteps =
                        (int16_t)p->opt_show_steps;
                    self->sim->gMakeLakes =
                        (int16_t)p->opt_make_lakes;
                    self->sim->gThingsToCreate =
                        (int16_t)p->opt_things;
                    ++p->dialog_actions;
                    MainLoop_close_panel(self);
                    return true;
                case 0x200a: case 0xfa1b: /* Never Mind */
                    MainLoop_close_panel(self);
                    return true;
                default:
                    return false;
            }
        case MainPanel_Physics: {
            if (id == 0x1050) { /* Set Defaults */
                initialize_laws_of_physics(self->sim);
                make_physics_consistent(self->sim, NULL);
                MainLoop_tutor_response(self, 0x54a, 0x96);
                return true;
            }
            if (id == 0x1051 || id == 0xfa0d) { /* Make It So */
                main_loop_physics_accept(self);
                p->physics_snapshot_valid = false; /* commit */
                MainLoop_tutor_response(self, 0x54d, 0x96);
                return main_loop_dialog_close(self, 0x547, 0x54c,
                                              -1, -1);
            }
            if (id == 0x1052 || id == 0xfa1b) { /* Never Mind */
                if (p->physics_snapshot_valid)
                    main_loop_physics_restore(self);
                make_physics_consistent(self->sim, NULL);
                return main_loop_dialog_close(self, 0x547, 0x54c,
                                              -1, -1);
            }
            if (id == 0x1078) { /* erosion gauge */
                RectI r; RectI_init(&r);
                if (main_loop_panel_object_rect(self, panel, id, &r))
                    self->sim->gErosionFactor = (int16_t)
                        main_loop_lab_gauge_value(
                            r, ev->x + p->origin_x,
                            ev->y + p->origin_y);
                return true;
            }
            /* Session 29 item 5: arrows open the original
             * type-6 value popup when its payload is present. */
            if (main_loop_value_popup_open(self, panel, ev))
                return true;
            /* Popup arrows only (format id + 3): step the field
             * the row actually shows, clamped to its range.
             * Shift steps down.  Label clicks are help. */
            {
                struct PhysRow { int arrow; int16_t *field;
                                 int lo, hi, step; };
                SimState *s = self->sim;
                struct PhysRow rows[] = {
                    {0x1005, &s->gSwimCostExp, 0, 4, 1},
                    {0x1009 - 1, &s->gWalkCostExp, 0, 4, 1},
                    {0x100c - 1, &s->gClimbCostExp, 0, 4, 1},
                    {0x1010 - 1, &s->gFlyCostExp, 0, 4, 1},
                    {0x1013 - 1, &s->gAnimalFoodValueExp, 0, 4, 1},
                    {0x1016 - 1, &s->gPlantFoodValueExp, 0, 4, 1},
                    {0x1019 - 1, &s->gFilterFoodValueExp, 0, 4, 1},
                    {0x101c - 1, &s->gFruitFoodValueExp, 0, 4, 1},
                    {0x101f - 1, &s->gNectarFoodValueExp, 0, 4, 1},
                    {0x1022, &s->gSeedsFoodValueExp, 0, 4, 1},
                    {0x1031 - 1, &s->gPreGestationCostExp, 3, 7, 1},
                    {0x1034 - 1, &s->gPreGrowthCostExp, 9, 13, 1},
                    {0x1037, &s->gHealingCostExp, 0, 4, 1},
                    {0x103c, &s->gToxinHealthCostExp, 7, 11, 1},
                    {0x1040 - 1, &s->gPlagueHealthCostExp, 7, 11, 1},
                    {0x1043 - 1, &s->gOldAgeHealthCostExp, 7, 11, 1},
                    {0x1046 - 1, &s->gCrowdingHealthCostExp, 7, 11, 1},
                    {0x1049, &s->gBattleHealthCostExp, 7, 11, 1},
                    {0x104d - 1, &s->gPlantFoodFactor, 8, 12, 1},
                    {0x1050 - 1, &s->gPlantEvapFactor, 4, 8, 1},
                    {0x1061 - 1, &s->gAnimalNumFactor, 1, 7, 1},
                    {0x1064 - 1, &s->gMutationExp, -1, 8, 2},
                    {0x1070, &s->gLifeSpanExp, 0, 4, 1},
                };
                for (size_t i = 0; i < sizeof rows / sizeof rows[0];
                     ++i) {
                    if (rows[i].arrow != id) continue;
                    int v = *rows[i].field +
                            ((ev->modifier_word & 1) ? -rows[i].step
                                                     : rows[i].step);
                    /* Mutation sequence -1,0,2,4,6,8. */
                    if (rows[i].field == &s->gMutationExp &&
                        v == 1) v = (ev->modifier_word & 1) ? 0 : 2;
                    if (v < rows[i].lo) v = rows[i].lo;
                    if (v > rows[i].hi) v = rows[i].hi;
                    *rows[i].field = (int16_t)v;
                    make_physics_consistent(self->sim, NULL);
                    return true;
                }
            }
            if (id == 0x1066) { /* plant limit sequence */
                static const int kVals[8] = {127, 63, 31, 15,
                                             7, 3, 1, 255};
                int idx = 7;
                for (int i = 0; i < 8; ++i)
                    if (self->sim->gPlantNumFactor == kVals[i])
                        idx = i;
                idx += (ev->modifier_word & 1) ? -1 : 1;
                if (idx < 0) idx = 0;
                if (idx > 7) idx = 7;
                self->sim->gPlantNumFactor = (int16_t)kVals[idx];
                make_physics_consistent(self->sim, NULL);
                return true;
            }
            if (id == 0x1069 || id == 0x106c) {
                int32_t *f = id == 0x1069 ? &self->sim->gDaysPerYearExp
                                          : &self->sim->gTicksPerDayExp;
                *f += (ev->modifier_word & 1) ? -1 : 1;
                if (*f < 0) *f = 0;
                if (*f > 8) *f = 8;
                make_physics_consistent(self->sim, NULL);
                return true;
            }
            if (id >= 0x1000 && id < 0x1080) {
                main_loop_help_text(self, 0x42d + ((id - 0x1000) & 0x1f));
                return true;
            }
            return false;
        }
        case MainPanel_AnimalGenome:
        case MainPanel_PlantGenome: {
            const bool plant = panel == MainPanel_PlantGenome;
            const int ok_id = plant ? 0xf0a : 0xe09;
            const int cancel_id = plant ? 0xf09 : 0xe08;
            if (id == ok_id || id == 0xfa0d) {
                main_loop_genome_commit(self);
                MainLoop_tutor_response(self, 0x4e1, 0x96);
                return main_loop_dialog_close(self, 0x4dd, 0x4e0,
                                              -1, -1);
            }
            if (id == cancel_id || id == 0xfa1b) {
                p->genome_scratch_valid = false; /* discard */
                return main_loop_dialog_close(self, 0x4dd, 0x4e0,
                                              -1, -1);
            }
            if (!p->genome_scratch_valid)
                main_loop_genome_load(self, plant);
            /* Session 29 item 5: discrete fields open the
             * original popup (gender/turn/die-off/children,
             * plant gender/structure/seeds/season). */
            if (main_loop_value_popup_open(self, panel, ev))
                return true;
            uint8_t *sp = p->genome_scratch_proto;
            uint8_t *si = p->genome_scratch_inner;
            if (!plant && id >= 0xe66 && id <= 0xe7c) {
                RectI r; RectI_init(&r);
                int v = p->genome_gauges[id - 0xe66];
                if (main_loop_panel_object_rect(self, panel, id, &r))
                    v = main_loop_lab_gauge_value(
                        r, ev->x + p->origin_x, ev->y + p->origin_y);
                main_loop_genome_apply_gauge(self, id - 0xe66, v);
                return true;
            }
            if (plant && id >= 0xf29 && id <= 0xf31) {
                RectI r; RectI_init(&r);
                int v = p->genome_gauges[id - 0xf29];
                if (main_loop_panel_object_rect(self, panel, id, &r))
                    v = main_loop_lab_gauge_value(
                        r, ev->x + p->origin_x, ev->y + p->origin_y);
                main_loop_genome_apply_gauge(self, id - 0xf29, v);
                return true;
            }
            if (!plant) {
                /* Yes/No toggles: walk/climb/swim/fly proto+0x4c
                 * bits 0..3; diet inner+0x28 bits. */
                static const struct { int id, byte_off, bit, inner; }
                    kTog[] = {{0xe03, 0x4c, 0, 0}, {0xe0f, 0x4c, 1, 0},
                              {0xe10, 0x4c, 2, 0}, {0xe11, 0x4c, 3, 0},
                              {0xe12, 0x28, 5, 1}, {0xe14, 0x28, 6, 1},
                              {0xe15, 0x28, 7, 1}, {0xe16, 0x28, 4, 1},
                              {0xe17, 0x28, 3, 1}, {0xe18, 0x28, 2, 1}};
                for (size_t i = 0; i < sizeof kTog / sizeof kTog[0];
                     ++i)
                    if (kTog[i].id == id) {
                        uint8_t *b = (kTog[i].inner ? si : sp) +
                                     kTog[i].byte_off;
                        *b ^= (uint8_t)(1u << kTog[i].bit);
                        return true;
                    }
                if (id == 0xe0e) { /* gender cycle */
                    si[0x28] = (si[0x28] & 0xfc) |
                               ((si[0x28] + 1) & 3);
                    MainLoop_tutor_response(self, 0x4e0, 0x96);
                    return true;
                }
                if (id == 0xe06) { /* turn type */
                    si[0x2b] = (si[0x2b] & 0xf3) |
                               ((si[0x2b] + 4) & 0x0c);
                    return true;
                }
                if (id == 0xe47) { /* turn angle */
                    si[0x2b] = (si[0x2b] & 0xfc) |
                               ((si[0x2b] + 1) & 3);
                    return true;
                }
                if (id == 0xe2e) { /* life heading */
                    sp[0x4b] = (sp[0x4b] & 0xf3) |
                               ((sp[0x4b] + 4) & 0x0c);
                    return true;
                }
                if (id == 0xe55) { /* children */
                    sp[0x4b] = (sp[0x4b] & 0xfc) |
                               ((sp[0x4b] + 1) & 3);
                    return true;
                }
                if (id >= 0xe4a && id <= 0xe52 && id != 0xe4b) {
                    static const int kPref[8] = {0xe4a, 0xe4c, 0xe4d,
                        0xe4e, 0xe4f, 0xe50, 0xe51, 0xe52};
                    for (int i = 0; i < 8; ++i)
                        if (kPref[i] == id) {
                            uint8_t *b = &si[0x2d + i];
                            if (!(*b & 0x80)) *b |= 0xc0;
                            else if (!(*b & 0x40)) *b &= 0x7f;
                            else *b &= 0xbf;
                            return true;
                        }
                }
            } else {
                if (id == 0xf26) { sp[0x4a] ^= 2; return true; }
                if (id == 0xf27) { sp[0x4a] ^= 1; return true; }
                if (id == 0xf17) {
                    sp[0x4a] = (sp[0x4a] & 0x3f) |
                               ((sp[0x4a] + 0x40) & 0xc0);
                    return true;
                }
                if (id == 0xf18) {
                    sp[0x4a] = (sp[0x4a] & 0xcf) |
                               ((sp[0x4a] + 0x10) & 0x30);
                    return true;
                }
                if (id == 0xf19) {
                    sp[0x4a] = (sp[0x4a] & 0xf3) |
                               ((sp[0x4a] + 4) & 0x0c);
                    return true;
                }
                if (id == 0xf1a) {
                    sp[0x4c] = (sp[0x4c] & 0x3f) |
                               ((sp[0x4c] + 0x40) & 0xc0);
                    return true;
                }
                if (id == 0xf28) { main_loop_help_text(self, 0x458); return true; }
            }
            if (!plant) {
                /* Session 58 (_ProcAnimalGenome 8:0x7ae6
                 * jump table): Max Size / Energy bars
                 * 0xe57/0xe58 are a no-op case (8:0x8f55),
                 * their labels open help 0x42b/0x42c, and
                 * the preference tile boxes 0xe5d..0xe64
                 * open the species-select popup only when
                 * the preference byte is active.  The
                 * generic 0x403+(id&0x1f) help below was
                 * wrong for all of these (session 57 saw
                 * Weapons/Vision help from the bars).
                 * Session 59 wires the tile popup (below). */
                if (id == 0xe57 || id == 0xe58) return true;
                if (id == 0xe59) {
                    main_loop_help_text(self, 0x42b);
                    return true;
                }
                if (id == 0xe5a) {
                    main_loop_help_text(self, 0x42c);
                    return true;
                }
                if (id >= 0xe5d && id <= 0xe64) {
                    /* Session 59: tile cases 8:0x881e+i*0x8a.
                     * Inactive (ignore, bit7 clear): no popup,
                     * no help, straight to the epilogue.
                     * Active: _gSpeciesSelAllEnable=0, then
                     * _SpeciesSelectPopUp at the event point;
                     * entry globals are NOT seeded from the
                     * preference byte.  Press-hold-release:
                     * the pick lands in
                     * MainLoop_on_census_release. */
                    const int tile = id - 0xe5d;
                    if (!(si[0x2d + tile] & 0x80)) return true;
                    CensusProcState *st =
                        &self->panel.census_state;
                    if (!st->sim) st->sim = self->sim;
                    const int anchor_x = ev->x + p->origin_x;
                    const int anchor_y = ev->y + p->origin_y;
                    main_loop_species_popup_rects(
                        self, id, anchor_x, anchor_y);
                    st->popup_screen_w =
                        p->surface_w > 0 ? p->surface_w : 640;
                    st->popup_screen_h =
                        p->surface_h > p->draw_offset_y
                            ? p->surface_h - p->draw_offset_y
                            : 480;
                    st->species_sel_all_enable = false;
                    census_popup_species_begin(
                        &st->popup, false, anchor_x, anchor_y,
                        st->popup_has_species_rects
                            ? &st->popup_animal_rect
                            : NULL,
                        st->popup_has_species_rects
                            ? &st->popup_plant_rect
                            : NULL,
                        st->popup_has_species_rects
                            ? &st->popup_all_animal_rect
                            : NULL,
                        st->popup_has_species_rects
                            ? &st->popup_all_plant_rect
                            : NULL,
                        st->popup_screen_w, st->popup_screen_h,
                        st->graph_selected,
                        st->graph_animal_down != 0,
                        st->graph_all_down != 0);
                    main_loop_popup_to_surface(self, &st->popup);
                    p->pref_popup_tile = tile;
                    ++p->pref_popup_opens;
                    return true;
                }
            }
            if ((id & 0xff00) == (plant ? 0xf00 : 0xe00)) {
                main_loop_help_text(self, 0x403 + (id & 0x1f));
                return true;
            }
            return false;
        }

        case MainPanel_PhenotypeAnimal:
        case MainPanel_PhenotypePlant:
            /* No _Proc* in the original; pictures/text only.
             * Consume clicks so they cannot fall through to
             * the map tool under the panel. */
            return true;
        case MainPanel_VariablesAnimal:
        case MainPanel_VariablesPlant: {
            const bool plant = panel == MainPanel_VariablesPlant;
            const int base = plant ? 0x2700 : 0x1e00;
            /* Label help (_ProcShowVariables; plant labels
             * share the same topics via the gauge hook). */
            static const struct { int off, topic; } kHelp[] = {
                {0x15, 0x470}, {0x16, 0x471}, {0x17, 0x472},
                {0x09, 0x473}, {0x18, 0x474}, {0x19, 0x475},
                {0x1a, 0x476}, {0x1b, 0x477}, {0x1c, 0x478}};
            if (!plant) {
                for (size_t i = 0; i < sizeof kHelp / sizeof kHelp[0]; ++i)
                    if (id == base + kHelp[i].off) {
                        main_loop_help_text(self, kHelp[i].topic);
                        return true;
                    }
                if (id == 0x1e1d) {
                    main_loop_help_text(self, 0x458);
                    return true;
                }
            } else {
                static const struct { int id, topic; } kPHelp[] = {
                    {0x2713, 0x470}, {0x2714, 0x471},
                    {0x2715, 0x472}, {0x2708, 0x473},
                    {0x2716, 0x474}, {0x2717, 0x475},
                    {0x2718, 0x476}, {0x2719, 0x458}};
                for (size_t i = 0; i < sizeof kPHelp / sizeof kPHelp[0]; ++i)
                    if (id == kPHelp[i].id) {
                        main_loop_help_text(self, kPHelp[i].topic);
                        return true;
                    }
            }
            const bool gauge = plant
                ? (id >= 0x2709 && id <= 0x270f)
                : ((id >= 0x1e0a && id <= 0x1e10) ||
                   id == 0x1e1e || id == 0x1e1f);
            if (gauge) {
                if (id == 0x1e0d || id == 0x270c)
                    MainLoop_tutor_response(self, 0x4d5, 0x96);
                RectI r; RectI_init(&r);
                int frac = 512;
                if (main_loop_panel_object_rect(self, panel, id, &r) &&
                    r.right > r.left) {
                    frac = (ev->x + p->origin_x - r.left) * 1024 /
                           (r.right - r.left);
                    if (frac < 0) frac = 0;
                    if (frac > 1024) frac = 1024;
                }
                if (self->hooks.variables_gauge.fn)
                    self->hooks.variables_gauge.fn(
                        self->hooks.variables_gauge.ctx, id, frac);
                return true;
            }
            return true; /* frames/title/status: consume */
        }
        case MainPanel_Speciate:
            /* _ShowSpeciateDLOG 6:0x6aca event loop: press
             * events on 0x903-0x906/0x908 only; no keyboard. */
            switch (id) {
                case 0x903: /* Make Me Protype Of Species */
                    MainLoop_show_general_dialog_text(
                        self, 1007, 21, 0x3f0,
                        MainModalPending_SpeciatePrototype);
                    return true;
                case 0x904: { /* Make Me Into A New Species */
                    const int count = p->speciate_plant
                        ? self->sim->gNumPlantSpecies
                        : self->sim->gNumAnimalSpecies;
                    if (count == 32) {
                        MainLoop_show_general_dialog_text(
                            self, 1007,
                            p->speciate_plant ? 8 : 9, 0x3ec,
                            MainModalPending_None);
                        return true;
                    }
                    ++p->speciate_actions;
                    main_loop_dialog_action(
                        self, 5,
                        p->speciate_source |
                            (p->speciate_plant ? 0x100 : 0),
                        p->speciate_target);
                    MainLoop_close_panel(self);
                    return true;
                }
                case 0x905: /* Change Me Into Species Below */
                    if (p->speciate_target ==
                        p->speciate_source) {
                        MainLoop_show_general_dialog_text(
                            self, 1007, 27, 0x3eb,
                            MainModalPending_None);
                        return true;
                    }
                    ++p->speciate_actions;
                    main_loop_dialog_action(
                        self, 6,
                        p->speciate_source |
                            (p->speciate_plant ? 0x100 : 0),
                        p->speciate_target);
                    /* Hilite follows the member to target. */
                    p->hilite_species = p->speciate_target;
                    MainLoop_close_panel(self);
                    return true;
                case 0x906: /* Never Mind */
                    MainLoop_close_panel(self);
                    return true;
                case 0x908: { /* species-select arrow */
                    CensusProcState *st = &p->census_state;
                    if (!st->sim) st->sim = self->sim;
                    const int anchor_x = ev->x + p->origin_x + 4;
                    const int anchor_y = ev->y + p->origin_y + 4;
                    main_loop_species_popup_rects(
                        self, id, anchor_x, anchor_y);
                    st->popup_screen_w =
                        p->surface_w > 0 ? p->surface_w : 640;
                    st->popup_screen_h =
                        p->surface_h > p->draw_offset_y
                            ? p->surface_h - p->draw_offset_y
                            : 480;
                    st->species_sel_all_enable = false;
                    census_popup_species_begin_single(
                        &st->popup, !p->speciate_plant,
                        anchor_x, anchor_y,
                        st->popup_has_species_rects
                            ? (p->speciate_plant
                                   ? &st->popup_plant_rect
                                   : &st->popup_animal_rect)
                            : NULL,
                        st->popup_screen_w, st->popup_screen_h);
                    main_loop_popup_to_surface(self, &st->popup);
                    p->speciate_popup_pending = true;
                    return true;
                }
                default:
                    return false;
            }
        case MainPanel_Fund:
            /* _ShowFundDialog 5:0xce60: any window-38 event
             * closes; choice handled in main (empty-world
             * dialog / _DoEgg + thank-you). */
            if (id >= 0x2601 && id <= 0x2604) {
                main_loop_dialog_action(self, 7, id - 0x2600, 0);
                MainLoop_close_panel(self);
                return true;
            }
            return false;
        case MainPanel_Rodney:
            switch (id) {
                case 0x3503:
                    if (p->rod_max_iter < 256) ++p->rod_max_iter;
                    return true;
                case 0x3504:
                    if (p->rod_max_iter > 16) --p->rod_max_iter;
                    return true;
                case 0x3509: /* Restart */
                    memset(p->rod_visited, 0,
                           sizeof p->rod_visited);
                    p->rod_plotted = 0;
                    p->rod_run_max = p->rod_max_iter;
                    return true;
                case 0x350a: /* Done */
                    MainLoop_close_panel(self);
                    return true;
                case 0x3502: { /* canvas: zoom 2x on click
                                  (original drag-rect;
                                  labelled simplification) */
                    RectI r;
                    RectI_init(&r);
                    if (main_loop_panel_object_rect(
                            self, MainPanel_Rodney, 0x3502,
                            &r) && r.right > r.left &&
                        r.bottom > r.top) {
                        const int fx = (ev->x + p->origin_x -
                                        r.left) * 1000 /
                                       (r.right - r.left);
                        const int fy = (ev->y + p->origin_y -
                                        r.top) * 1000 /
                                       (r.bottom - r.top);
                        const int32_t cx = p->rod_xmin +
                            (p->rod_xmax - p->rod_xmin) * fx /
                                1000;
                        const int32_t cy = p->rod_ymax -
                            (p->rod_ymax - p->rod_ymin) * fy /
                                1000;
                        const int32_t hw =
                            (p->rod_xmax - p->rod_xmin) / 4;
                        const int32_t hh =
                            (p->rod_ymax - p->rod_ymin) / 4;
                        p->rod_xmin = cx - hw;
                        p->rod_xmax = cx + hw;
                        p->rod_ymin = cy - hh;
                        p->rod_ymax = cy + hh;
                        memset(p->rod_visited, 0,
                               sizeof p->rod_visited);
                        p->rod_plotted = 0;
                        p->rod_run_max = p->rod_max_iter;
                    }
                    return true;
                }
                default:
                    return false;
            }
        case MainPanel_GeneOrder: {
            if (id == 0x2b01 || id == 0xfa0d) {
                /* Make It So: edits already live; just close. */
                p->gene_snapshot_valid = false;
                ++p->dialog_actions;
                MainLoop_close_panel(self);
                return true;
            }
            if (id == 0x2b02 || id == 0xfa1b) {
                if (p->gene_snapshot_valid) {
                    self->sim->gUseAlternateGA =
                        p->gene_saved_alt_ga;
                    memcpy(self->sim->gMeatGeneOrder,
                           p->gene_saved_meat, 32);
                    memcpy(self->sim->gLeafGeneOrder,
                           p->gene_saved_leaf, 9);
                    self->sim->gNumCrossOvers =
                        p->gene_saved_crossovers;
                    p->gene_snapshot_valid = false;
                }
                MainLoop_close_panel(self);
                return true;
            }
            if (id == 0x2b32) { /* Use Alternate GA? toggle */
                self->sim->gUseAlternateGA =
                    self->sim->gUseAlternateGA == 0 ? 1 : 0;
                return true;
            }
            if (main_loop_value_popup_open(self, panel, ev))
                return true;
            /* No-data fallback: cycle-swap slot with next
             * value, crossover cycles 1,2,4,8. */
            if (id >= 0x2b03 && id <= 0x2b0b) {
                const int slot = id - 0x2b03;
                int want = self->sim->gLeafGeneOrder[slot] % 9 + 1;
                value_popup_apply(self, VF_GenePlant + slot, want);
                return true;
            }
            if (id >= 0x2b0c && id <= 0x2b2b) {
                const int slot = id - 0x2b0c;
                int want = self->sim->gMeatGeneOrder[slot] % 32 + 1;
                value_popup_apply(self, VF_GeneAnimal + slot, want);
                return true;
            }
            if (id == 0x2b35) {
                int cur = value_popup_current_sel(self, VF_Crossovers);
                value_popup_apply(self, VF_Crossovers, cur % 4 + 1);
                return true;
            }
            return true;
        }
        default:
            return false;
    }
}

static bool main_loop_ribbon_event(MainLoop *self, const UiEvent *ev) {
    if (!ev || self->modal.open) return false;
    if ((ev->event_word & (kEventLeftDown | kEventLeftDblClk)) == 0)
        return false;
    /* Session 18: object mapping corrected against the seg05
     * jump tables (5:0x4aa6 map ribbon 0x302..0x308, 5:0x4ad2
     * tools 0x320..0x336, 5:0x4b14 edit ribbon 0x403..0x42f).
     * The hunt-7 mapping was off by one from 0x303: 0x303 is
     * world-design (0x4f3), edit is 0x304/0x40a, map
     * 0x305/0x40b, BioLab 0x306/0x40c, Climate 0x307/0x40d,
     * census 0x308/0x40e; animal toggle 0x321/0x41f (5:0x5156),
     * plant 0x320/0x420 (5:0x511a). */
    switch (ev->object_id) {
        case 0x302: case 0x402: /* _DoPopulateDialog */
            MainLoop_tutor_response(self, 0x510, 0x96);
            MainLoop_tutor_response(self, 0x51b, 0x96);
            MainLoop_tutor_response(self, 0x521, 0x96);
            self->sim->gPopulateDialogOpen = 1;
            MainLoop_open_panel(self, MainPanel_Populate);
            return true;
        case 0x303: case 0x403: /* _ShowWorldDesignDLOG */
            MainLoop_tutor_response(self, 0x4f3, 0x96);
            self->sim->gBuildWorldDialogOpen = 1;
            MainLoop_open_panel(self, MainPanel_WorldDesign);
            return true;
        case 0x304: case 0x40a: /* _OpenEditWindow */
            MainLoop_tutor_response(self, 0x4d0, 0x96);
            MainLoop_tutor_response(self, 0x4bf, 0x96);
            MainLoop_tutor_response(self, 0x508, 0x96);
            MainLoop_tutor_response(self, 0x525, 0x96);
            MainLoop_close_panel(self);
            self->edit_mode = true;
            if (self->input)
                GameInputHandler_set_edit_mode(self->input, true);
            main_loop_open_window(self, window_id(UiWindowKind_Edit));
            return true;
        case 0x305: case 0x40b: /* _OpenMapWindow */
            MainLoop_tutor_response(self, 0x4ba, 0x96);
            MainLoop_tutor_response(self, 0x50e, 0x96);
            MainLoop_tutor_response(self, 0x53e, 0x96);
            MainLoop_tutor_response(self, 0x54e, 0x96);
            MainLoop_tutor_response(self, 0x4f2, 0x96);
            MainLoop_close_panel(self);
            self->edit_mode = false;
            if (self->input)
                GameInputHandler_set_edit_mode(self->input, false);
            main_loop_open_window(self, window_id(UiWindowKind_Map));
            return true;
        case 0x306: case 0x40c: /* _OpenBiologyLab */
            MainLoop_tutor_response(self, 0x4e6, 0x96);
            MainLoop_open_panel(self, MainPanel_BioLab);
            return true;
        case 0x307: case 0x40d: /* _OpenClimateLab */
            MainLoop_tutor_response(self, 0x4e5, 0x96);
            MainLoop_open_panel(self, MainPanel_ClimateLab);
            return true;
        case 0x308: case 0x40e: /* census menu -> graph panel */
            MainLoop_open_panel(self, MainPanel_CensusGraph);
            return true;
        case 0x320: case 0x420:
            /* Session 57: while a Genome editor is open the
             * selection is the scratch's species; changing it
             * here left title=kind B over kind A's gauges and
             * Make It So silently discarding.  The editor is
             * modal in effect: ignore selection changes
             * until Never Mind / Make It So. */
            if (self->panel.active == MainPanel_AnimalGenome ||
                self->panel.active == MainPanel_PlantGenome)
                return true;
            /* Animal/plant toggle, plant side (5:0x511a):
             * _gBlabAnimals=0, producer for message 0x4b5. */
            MainLoop_tutor_response(self, 0x4b5, 0x96);
            self->panel.bio.plant_mode = true;
            self->species_popup_open = false;
            return true;
        case 0x321: case 0x41f:
            /* Session 57: while a Genome editor is open the
             * selection is the scratch's species; changing it
             * here left title=kind B over kind A's gauges and
             * Make It So silently discarding.  The editor is
             * modal in effect: ignore selection changes
             * until Never Mind / Make It So. */
            if (self->panel.active == MainPanel_AnimalGenome ||
                self->panel.active == MainPanel_PlantGenome)
                return true;
            /* Animal side (5:0x5156): _gBlabAnimals=1. */
            MainLoop_tutor_response(self, 0x4c0, 0x96);
            self->panel.bio.plant_mode = false;
            self->species_popup_open = false;
            return true;
        case 0x31f: case 0x426:
            /* Session 57: while a Genome editor is open the
             * selection is the scratch's species; changing it
             * here left title=kind B over kind A's gauges and
             * Make It So silently discarding.  The editor is
             * modal in effect: ignore selection changes
             * until Never Mind / Make It So. */
            if (self->panel.active == MainPanel_AnimalGenome ||
                self->panel.active == MainPanel_PlantGenome)
                return true;
            /* Species-select popup (5:0x4fb6): producers
             * 0x518/0x519, plus 0x4b6/0x4c1/0x4c9 on selection
             * (5:0x517a species cycler).  The popup surface is
             * the census species popup machinery; selection
             * state is the BioLab species index. */
            MainLoop_tutor_response(self, 0x518, 0x96);
            MainLoop_tutor_response(self, 0x519, 0x96);
            MainLoop_tutor_response(self, 0x4c1, 0x96);
            MainLoop_tutor_response(self, 0x4c9, 0x96);
            self->species_popup_open = !self->species_popup_open;
            return true;
        case 0x32b: case 0x32c: case 0x32d: case 0x32e:
        case 0x32f: case 0x330: case 0x331: case 0x332:
        case 0x333: case 0x334: case 0x335: case 0x336: {
            /* Session 26: map layer toggles (_ProcRibbonEvent).
             * Gradient five (0x32b-0x32f) mutually exclusive;
             * independent seven plain toggles.  Flags -1 on/0 off. */
            int16_t *flags[12] = {
                &self->sim->gMapSoilOn, &self->sim->gMapKrillOn,
                &self->sim->gMapTempOn, &self->sim->gMapMoistOn,
                &self->sim->gMapHillOn, &self->sim->gMapBioOn,
                &self->sim->gMapH20On, &self->sim->gMapRockOn,
                &self->sim->gMapPoisonOn,
                &self->sim->gMapMutagenOn,
                &self->sim->gMapFoodOn, &self->sim->gMapTrailOn};
            const int idx = ev->object_id - 0x32b;
            const bool turning_on = *flags[idx] == 0;
            if (idx < 5 && turning_on)
                for (int i = 0; i < 5; ++i) *flags[i] = 0;
            *flags[idx] = turning_on ? -1 : 0;
            break; /* fall through to tutor producers */
        }
        case 0x322: case 0x323: case 0x421: case 0x422: {
            /* Strip arrows: plain scroll +-1, Ctrl/Option +-12,
             * Shift moves selection to prev/next present. */
            const int dir = (ev->object_id == 0x322 ||
                             ev->object_id == 0x422)
                                ? 1 : -1;
            int *scroll =
                &self->panel.strip_scroll[self->panel.bio.plant_mode
                                              ? 1 : 0];
            if ((ev->modifier_word & 1) &&
                self->panel.active != MainPanel_AnimalGenome &&
                self->panel.active != MainPanel_PlantGenome) {
                int sel = self->panel.bio.species_index;
                for (int i = 0; i < 32; ++i) {
                    sel += dir;
                    if (sel < 0 || sel > 31) break;
                    if (self->panel.bio.species_present[sel]) {
                        self->panel.bio.species_index = sel;
                        break;
                    }
                }
            } else {
                *scroll += dir * ((ev->modifier_word & 4) ? 12 : 1);
                if (*scroll < 0) *scroll = 0;
                if (*scroll > 20) *scroll = 20;
            }
            if (self->panel.bio.species_index >= 0) {
                int sel = self->panel.bio.species_index;
                if (sel < *scroll) *scroll = sel;
                if (sel > *scroll + 11) *scroll = sel - 11;
            }
            return true;
        }
        case 0x326: case 0x429: /* HELP upper ribbon */
            MainLoop_tutor_response(self, 0x4b4, 400);
            main_loop_help(self, 0x2e7);
            return true;
        case 0x327: /* HELP lower map ribbon */
            MainLoop_tutor_response(self, 0x4bc, 400);
            MainLoop_tutor_response(self, 0x500, 0x96);
            main_loop_help(self, 0x30e);
            return true;
        case 0x42a: /* HELP lower edit ribbon */
            main_loop_help(self, 0x2f8);
            return true;
        case 0x324: case 0x428: { /* species strip click-select */
            /* Session 57: while a Genome editor is open the
             * selection is the scratch's species; changing it
             * here left title=kind B over kind A's gauges and
             * Make It So silently discarding.  The editor is
             * modal in effect: ignore selection changes
             * until Never Mind / Make It So. */
            if (self->panel.active == MainPanel_AnimalGenome ||
                self->panel.active == MainPanel_PlantGenome)
                return true;
            MainLoop_tutor_response(self, 0x4b6, 400);
            MainLoop_tutor_response(self, 0x4c1, 0x96);
            const int scroll =
                self->panel.strip_scroll[self->panel.bio.plant_mode
                                             ? 1 : 0];
            const int slot = (ev->x - 167) / 17;
            const int idx = scroll + slot;
            if (slot >= 0 && slot < 12 && idx >= 0 && idx < 32 &&
                self->panel.bio.species_present[idx]) {
                self->panel.bio.species_index = idx;
                self->species_popup_open = false;
                if ((ev->event_word & kEventLeftDblClk) != 0)
                    MainLoop_open_panel(self, MainPanel_SpeciesLab);
            }
            return true;
        }
        default:
            break;
    }
    /* Tool/layer/pause producers by handler (seg05 disasm
     * push/call 0x26a sites): fire and fall through so tool
     * selection in the input handler still runs. */
    switch (ev->object_id) {
        case 0x31f: case 0x426:
            break;
        case 0x325: case 0x404: /* pause (5:0x5672) */
            MainLoop_tutor_response(self, 0x4d1, 0x96);
            MainLoop_tutor_response(self, 0x4d4, 400);
            break;
        case 0x327: /* layer toggle (5:0x5734) */
            MainLoop_tutor_response(self, 0x4bc, 400);
            MainLoop_tutor_response(self, 0x500, 0x96);
            break;
        case 0x32c: /* 5:0x583c */
            MainLoop_tutor_response(self, 0x502, 0x96);
            break;
        case 0x32d: case 0x42a: /* 5:0x5908 / 5:0x63c6 */
            MainLoop_tutor_response(self, 0x4bd, 0x96);
            MainLoop_tutor_response(self, 0x504, 0x96);
            break;
        case 0x32e: case 0x42e: /* 5:0x59e8 / 5:0x63da */
            MainLoop_tutor_response(self, 0x4be, 0x96);
            MainLoop_tutor_response(self, 0x505, 0x96);
            break;
        case 0x32f: case 0x42f: /* 5:0x5ac8 / 5:0x6458 */
            MainLoop_tutor_response(self, 0x506, 0x96);
            break;
        case 0x331: /* 5:0x5bb6 */
            MainLoop_tutor_response(self, 0x4fe, 0x96);
            MainLoop_tutor_response(self, 0x507, 0x96);
            break;
        case 0x413: /* temp tool (5:0x5ec0) */
            MainLoop_tutor_response(self, 0x50a, 0x96);
            break;
        case 0x414: /* moist tool (5:0x5f38) */
            MainLoop_tutor_response(self, 0x50c, 0x96);
            break;
        case 0x415: /* bio-select tool (5:0x5fca): LifeOps
                      * popup; tutors on completion by
                      * resulting submode (session 60) */
            main_loop_lifeops_popup_open(self, ev);
            break;
        case 0x416: /* water tool (5:0x6146) */
            MainLoop_tutor_response(self, 0x4c7, 400);
            break;
        case 0x417: /* 5:0x61d6 */
            MainLoop_tutor_response(self, 0x4c5, 400);
            break;
        case 0x418: /* 5:0x625a */
            MainLoop_tutor_response(self, 0x4c3, 400);
            break;
        default:
            break;
    }
    return false;
}

/* Session 28 item 2 hold-repeat stepper set: populate
 * count arrows, physics step arrows, SpeciesLab picture
 * cyclers.  Gauges already drag-track (_win_ProcGaugeEvent
 * polls _StillDown); toggles/cyclers that flip state are
 * deliberately excluded. */
static bool main_loop_is_stepper(MainPanel panel, int object_id) {
    if (panel == MainPanel_Populate)
        return object_id == 0x60d || object_id == 0x60e;
    if (panel == MainPanel_SpeciesLab)
        return (object_id >= 0xd03 && object_id <= 0xd09) ||
               (object_id >= 0xd12 && object_id <= 0xd17);
    if (panel == MainPanel_Physics) {
        static const int kArrows[] = {
            0x1005, 0x1008, 0x100b, 0x100f, 0x1012, 0x1015,
            0x1018, 0x101b, 0x101e, 0x1022, 0x1030, 0x1033,
            0x1037, 0x103c, 0x103f, 0x1042, 0x1045, 0x1049,
            0x104c, 0x104f, 0x1060, 0x1063, 0x1070};
        for (size_t i = 0; i < sizeof kArrows / sizeof kArrows[0];
             ++i)
            if (object_id == kArrows[i]) return true;
        return false;
    }
    return false;
}
int MainLoop_hold_repeat_tick(MainLoop *self, bool mouse_down) {
    int fired = 0;
    if (!self) return 0;
    if (!mouse_down || self->modal.open) {
        self->hold_repeat.armed = false;
        return 0;
    }
    /* Session 29 item 7: a press that opened a value popup
     * also armed the stepper repeat (physics arrows are
     * steppers); the repeat press would land on the open
     * popup and cancel/apply it before the user picks.
     * The popup owns the press until it completes. */
    if (self->panel.value_popup.open &&
        !self->panel.value_popup.finished) {
        self->hold_repeat.armed = false;
        return 0;
    }
    while (self->hold_repeat.armed &&
           self->clock_ms >= self->hold_repeat.next_ms) {
        UiEvent ev = self->hold_repeat.event;
        const uint64_t next = self->hold_repeat.next_ms + 60;
        self->hold_repeat.armed = false;
        if (!MainLoop_on_panel_event(self, &ev)) break;
        /* Re-arm from the dispatch, then restore schedule. */
        self->hold_repeat.next_ms = next;
        ++self->hold_repeat.repeats;
        ++fired;
        if (fired >= 8) break; /* frame budget */
    }
    return fired;
}
bool MainLoop_on_panel_event(MainLoop *self, const UiEvent *ev) {
    if (!ev) return false;
    const bool press =
        (ev->event_word & (kEventLeftDown | kEventLeftDblClk)) != 0;
    if (!press) return false;
    if (self->modal.open) {
        /* Modal box owns input; panel clicks are blocked.  The
         * dismissal click path is MainLoop_on_modal_click in
         * surface coords (main.c intercepts platform clicks). */
        ++self->modal.blocked_inputs;
        return false;
    }
    const MainPanel panel = self->panel.active;
    if (panel == MainPanel_None) return false;
    const MainPanel ev_panel = MainPanel_from_window_kind(ev->kind);
    if (ev_panel == MainPanel_None) return false;
    if (ev_panel != panel) {
        /* Foreground [H]: a press on an open but non-foreground
         * census window brings it forward and is consumed;
         * the proc does not also receive the click.  (The
         * original hit-tests the topmost window object in
         * _win_FindObject; the port models one foreground
         * panel, and input_handlers already prefers the active
         * kind when hit-testing.) */
        CensusWindowKind kind;
        if (MainPanel_census_kind(ev_panel, &kind) &&
            MainLoop_is_window_open(self,
                                    MainPanel_window_id(ev_panel))) {
            ++self->panel.clicks;
            ++self->panel.click_actions;
            return MainLoop_open_panel(self, ev_panel);
        }
        return false;
    }
    ++self->panel.clicks;
    if (self->panel.value_popup.open &&
        !self->panel.value_popup.finished) {
        /* Session 29 item 5 + session 45: press completes the
         * value popup (see main_loop_value_popup_complete);
         * ev coords are client coords, popup rects surface. */
        return main_loop_value_popup_complete(
            self, ev->x + self->panel.origin_x,
            ev->y + self->panel.origin_y +
                self->panel.draw_offset_y);
    }
    if ((self->panel.pref_popup_tile >= 0 ||
         self->panel.populate_popup_pending) &&
        self->panel.census_state.popup.open &&
        !self->panel.census_state.popup.finished) {
        /* Session 59: the preference-tile species popup is
         * a press-hold-release poll in the original; a
         * second press while it is up (only reachable via
         * injected/double-click sequences) must not act on
         * the panel behind it.  Release completes it. */
        return true;
    }
    if (main_loop_is_stepper(panel, ev->object_id)) {
        self->hold_repeat.armed = true;
        self->hold_repeat.event = *ev;
        self->hold_repeat.press_ms = self->clock_ms;
        self->hold_repeat.next_ms = self->clock_ms + 350;
    } else {
        self->hold_repeat.armed = false;
    }
    bool changed = false;
    PanelAction action = PanelAction_None;
    /* ev->x/y are input-handler client coords (objects are
     * registered at client_rect, origin 0); object rects below
     * are framebuffer coords (origin + client_rect).  Translate
     * the click by the drawn origin so both sides agree
     * (session 11; origin was always 0 before auto-layout). */
    const int click_x = ev->x + self->panel.origin_x;
    const int click_y = ev->y + self->panel.origin_y;
    switch (panel) {
        case MainPanel_BioLab:
            if (ev->object_id == 0xc05) {
                /* _ProcBiologyLab case 0xc05 (8:0x459a):
                 * _gBlabAnimals = (old < 1), selection reset
                 * to slot 0; the redraw resolves slot 0 and
                 * clears the selection to -1 when that kind
                 * has no species (main.c sync does the -1
                 * fixup once presence follows the new mode).
                 * Session 23 item 5: was unhandled. */
                self->panel.bio.plant_mode =
                    !self->panel.bio.plant_mode;
                self->panel.bio.species_index = 0;
                changed = true;
            } else if (ev->object_id == 0xc06 ||
                       ev->object_id == 0xc0a) {
                /* _ProcBiologyLab create (0xc06,
                 * _CreateNewSpecies 4:0x6e30) / copy (0xc0a,
                 * _CopyASpecies 4:0x54c6), session 23 item 5.
                 * Copy first checks _CheckValidSpecies
                 * 8:0x3ce8; both show dialog 0x3ec at the
                 * 32-species cap.  Selection becomes the new
                 * last index.  Without a hook the click is
                 * counted ignored. */
                int count = 0;
                for (int i = 0; i < 32; ++i)
                    if (self->panel.bio.species_present[i])
                        ++count;
                const int sel = self->panel.bio.species_index;
                const bool valid =
                    sel >= 0 && sel < 32 &&
                    self->panel.bio.species_present[sel];
                if (ev->object_id == 0xc0a && !valid) {
                    changed = MainLoop_show_general_dialog_text(
                        self, 1007,
                        self->panel.bio.plant_mode ? 9 : 8, 0x3ec,
                        MainModalPending_None);
                } else if (count >= 32) {
                    changed = MainLoop_show_general_dialog(
                        self, 0x3ec, MainModalPending_None);
                } else {
                    bool done = false;
                    if (ev->object_id == 0xc06 &&
                        self->panel.lab_hooks
                            .biolab_create_species)
                        done = self->panel.lab_hooks
                                   .biolab_create_species(
                                       self->panel.lab_hooks.ctx,
                                       self->panel.bio
                                           .plant_mode);
                    if (ev->object_id == 0xc0a &&
                        self->panel.lab_hooks
                            .biolab_copy_species)
                        done = self->panel.lab_hooks
                                   .biolab_copy_species(
                                       self->panel.lab_hooks.ctx,
                                       self->panel.bio.plant_mode,
                                       sel);
                    if (done) {
                        self->panel.bio.species_present[count] =
                            true;
                        self->panel.bio.species_index = count;
                        changed = true;
                    } else {
                        ++self->panel.biolab_ignored_clicks;
                    }
                }
            } else if (ev->object_id == 0xc02 ||
                       ev->object_id == 0xc03 ||
                       ev->object_id == 0xc04 ||
                       ev->object_id == 0xc07 ||
                       ev->object_id == 0xc08 ||
                       ev->object_id == 0xc0b) {
                /* Session 28 item 2: _ProcBiologyLab cases
                 * 0xc02 save set / 0xc03 delete all / 0xc04
                 * load set / 0xc07 load one / 0xc08 save one
                 * / 0xc0b delete one.  Validity: save/delete
                 * one need a valid selection, save set needs
                 * a non-empty kind (dialog 0x3ec otherwise);
                 * delete/delete-all/load-set confirm via
                 * general dialog 0x3f0 when gMessagesOn. */
                const int bio_action =
                    ev->object_id == 0xc02 ? MainBioLab_SaveSet
                    : ev->object_id == 0xc03
                        ? MainBioLab_DeleteAll
                    : ev->object_id == 0xc04 ? MainBioLab_LoadSet
                    : ev->object_id == 0xc07 ? MainBioLab_LoadOne
                    : ev->object_id == 0xc08 ? MainBioLab_SaveOne
                                             : MainBioLab_DeleteOne;
                const int sel = self->panel.bio.species_index;
                const bool valid =
                    sel >= 0 && sel < 32 &&
                    self->panel.bio.species_present[sel];
                int count = 0;
                for (int i = 0; i < 32; ++i)
                    if (self->panel.bio.species_present[i])
                        ++count;
                if ((bio_action == MainBioLab_SaveOne ||
                     bio_action == MainBioLab_DeleteOne) &&
                    !valid) {
                    changed =
                        bio_action == MainBioLab_SaveOne
                            ? MainLoop_show_general_dialog_text(
                                  self, 1008, 16, 0x3ec,
                                  MainModalPending_None)
                            : MainLoop_show_general_dialog(
                                  self, 0x3ec,
                                  MainModalPending_None);
                } else if (bio_action == MainBioLab_SaveSet &&
                           count == 0) {
                    changed = MainLoop_show_general_dialog_text(
                        self, 1007,
                        self->panel.bio.plant_mode ? 36 : 35,
                        0x3ec, MainModalPending_None);
                } else if (!self->panel.lab_hooks.biolab_action) {
                    ++self->panel.biolab_ignored_clicks;
                } else if (self->sim->gMessagesOn != 0 &&
                           (bio_action == MainBioLab_DeleteOne ||
                            bio_action == MainBioLab_DeleteAll ||
                            (bio_action == MainBioLab_LoadSet &&
                             count > 0))) {
                    changed = MainLoop_show_general_dialog_text(
                        self, 1007,
                        bio_action == MainBioLab_DeleteOne ? 18
                        : bio_action == MainBioLab_DeleteAll
                            ? 46
                            : 40,
                        0x3f0,
                        bio_action == MainBioLab_DeleteOne
                            ? MainModalPending_BioLabDeleteOne
                        : bio_action == MainBioLab_DeleteAll
                            ? MainModalPending_BioLabDeleteAll
                            : MainModalPending_BioLabLoadSet);
                } else {
                    changed =
                        self->panel.lab_hooks.biolab_action(
                            self->panel.lab_hooks.ctx, bio_action,
                            self->panel.bio.plant_mode, sel);
                    if (!changed)
                        ++self->panel.biolab_ignored_clicks;
                }
            } else if (ev->object_id == 0xc0c) {
                RectI grid;
                if (main_loop_panel_object_rect(self, panel, 0xc0c,
                                                &grid)) {
                    action = biolab_handle_click(
                        &self->panel.bio, grid.left, grid.top, click_x,
                        click_y);
                    changed = action != PanelAction_None;
                    /* _ProcBiologyLab 0xc0c tail: double-click
                     * (event byte & 0x20) closes BioLab and
                     * opens SpeciesLab for the selection. */
                    if (changed &&
                        (ev->event_word & kEventLeftDblClk) != 0) {
                        /* _ProcBiologyLab dblclick: producer
                         * 0x4e7 at 8:0x5b93 fires only in
                         * animal mode (8:0x5b83 compares
                         * _gBlabAnimals with 0 and skips in
                         * plant mode; session 23 item 5 fix --
                         * was inverted). */
                        if (!self->panel.bio.plant_mode)
                            MainLoop_tutor_response(self, 0x4e7,
                                                    0x96);
                        changed = MainLoop_open_panel(
                            self, MainPanel_SpeciesLab);
                    }
                }
            } else if (ev->object_id == 0xc09) {
                /* _ProcBiologyLab case 0xc09: SpeciesLab button
                 * (valid selection; the invalid path shows
                 * general dialog 0x3ec).  Session 15 replaces
                 * the reconstructed 0xc0f main-tile navigation. */
                /* _CheckValidSpecies 8:0x3ce8 also requires
                 * index < species count; presence in the port
                 * is derived from the count (main.c sync), and
                 * the index must be bounds-checked before
                 * indexing species_present[32] (session 23
                 * item 5: crafted index >= 32 read OOB). */
                if (self->panel.bio.species_index >= 0 &&
                    self->panel.bio.species_index < 32 &&
                    self->panel.bio.species_present
                        [self->panel.bio.species_index])
                    changed = MainLoop_open_panel(
                        self, MainPanel_SpeciesLab);
                else
                    changed = MainLoop_show_general_dialog_text(
                        self, 1008, 16, 0x3ec,
                        MainModalPending_None);
            }
            break;
        case MainPanel_SpeciesLab: {
            const int object_id = ev->object_id;
            int part, delta, max_value;
            RectI rect;
            RectI_init(&rect);
            if (main_loop_lab_cycler(self, object_id, &part, &delta,
                                     &max_value)) {
                int value = self->panel.lab_picture[part] + delta;
                if (value > max_value) value = 0;
                if (value < 0) value = max_value;
                self->panel.lab_picture[part] = value;
                self->panel.lab_picture_dirty[part] = true;
                /* _ProcSpeciesLab cycler cases: 0x4e8/400. */
                MainLoop_tutor_response(self, 0x4e8, 400);
                action = PanelAction_PictureCycled;
                changed = true;
            } else if (object_id == 0xd18) {
                uint8_t *proto, *inner;
                if (main_loop_lab_resolve(self, &proto, &inner)) {
                    for (int p = 0; p < 3; ++p) {
                        self->panel.lab_picture[p] =
                            proto[0x3f0 + p];
                        self->panel.lab_picture_dirty[p] = false;
                    }
                    action = PanelAction_PictureReset;
                    changed = true;
                }
            } else if (object_id == 0xd1b) {
                /* proto->pop (case 0x18, 8:0x2f10). */
                changed =
                    main_loop_lab_pop_proto_click(self, false);
            } else if (object_id == 0xd19) {
                /* _ProcSpeciesLab case 0x16 (8:0x2ccc): the
                 * confirm dialog 0x3f0 shows whenever
                 * _gMessagesOn is set, regardless of the
                 * dirty flags 0x6136/0x6138/0x613a -- those
                 * are only consulted after the gate (session
                 * 23 item 5 fix; was suppressed when nothing
                 * was dirty).  Tutor producer 0x4ea runs at
                 * 8:0x2e4e after the apply/decline path. */
                if (self->sim->gMessagesOn != 0) {
                    changed = MainLoop_show_general_dialog_text(
                        self, 1007, 32, 0x3f0,
                        MainModalPending_SpeciesLabPictureApply);
                    if (changed)
                        action = PanelAction_PictureApplied;
                } else {
                    changed = main_loop_lab_apply_picture(self);
                    if (changed)
                        action = PanelAction_PictureApplied;
                    MainLoop_tutor_response(self, 0x4ea, 0x96);
                }
            } else if (object_id == 0xd1d) {
                /* Close -> BioLab (gauges saved by open_panel);
                 * _ProcSpeciesLab case 0x1a producer 0x4ed. */
                MainLoop_tutor_response(self, 0x4ed, 0x96);
                changed =
                    MainLoop_open_panel(self, MainPanel_BioLab);
                if (changed) action = PanelAction_LabClosed;
            } else if (object_id >= 0xd24 && object_id <= 0xd27) {
                const int want = object_id - 0xd24;
                if (want == self->panel.bio.selected_part &&
                    (!self->panel.lab_editor_loaded ||
                     want ==
                         self->panel.lab_editor.selected_part)) {
                    /* Cases 0x21-0x24 return immediately when
                     * the part is already selected (session
                     * 23 item 5). */
                    ++self->panel.lab_ignored_clicks;
                } else if (self->panel.lab_editor_loaded) {
                    if (species_lab_editor_select_part(
                            &self->panel.lab_editor, want)) {
                        self->panel.bio.selected_part = want;
                        action = PanelAction_PartSelected;
                        changed = true;
                    } else {
                        ++self->panel.lab_ignored_clicks;
                    }
                } else if (self->panel.bio.plant_mode || want <= 1) {
                    self->panel.bio.selected_part = want;
                    action = PanelAction_PartSelected;
                    changed = true;
                } else {
                    /* Animal objects 2/3 are not selectable
                     * (_ProcSpeciesLab cases 0x23/0x24). */
                    ++self->panel.lab_ignored_clicks;
                }
            } else if (object_id == 0xd2e &&
                       main_loop_panel_object_rect(
                           self, panel, 0xd2e, &rect)) {
                const int color =
                    species_color_grid_hit(rect, click_x, click_y);
                if (color >= 0) {
                    self->panel.bio.selected_color = color;
                    if (self->panel.lab_editor_loaded)
                        species_lab_editor_select_color(
                            &self->panel.lab_editor, color);
                    action = PanelAction_ColorSelected;
                    changed = true;
                }
            } else if (object_id == 0xd2f &&
                       self->panel.lab_icon_popup_open) {
                /* Icon-select pick (case 0x2d, 8:0x35aa;
                 * _win_DrawIconSelectWindow 8:0x0000): 18 px
                 * cells, animal 8 cols x 8 rows = 64 icons,
                 * plant 4 x 8 = 32.  A valid pick saves the
                 * full undo snapshot, installs the library
                 * icon tiles (animal src (choice+0xc0)*2 with
                 * flipped parts 1/3; plant src
                 * (choice+0xe0)*4 into dst (species+0xc0)*4,
                 * 8:0x38e5/8:0x38f6), reloads the editor
                 * scratch and redraws.  Session 23 item 5:
                 * was a 16x16 choice record with no install.
                 * NULL proto: case 0x2d writes no proto bytes
                 * (no +0x3f3 / common-colour store). */
                if (main_loop_panel_object_rect(self, panel,
                                                0xd2f, &rect)) {
                    const int cols =
                        self->panel.bio.plant_mode ? 4 : 8;
                    const int w = rect.right - rect.left + 1;
                    const int h = rect.bottom - rect.top + 1;
                    if (w > 0 && h > 0 && click_x >= rect.left &&
                        click_x <= rect.right &&
                        click_y >= rect.top &&
                        click_y <= rect.bottom) {
                        int cx = (click_x - rect.left) * cols / w;
                        int cy = (click_y - rect.top) * 8 / h;
                        if (cx >= cols) cx = cols - 1;
                        if (cy >= 8) cy = 7;
                        self->panel.lab_icon_choice =
                            cy * cols + cx;
                        if (self->panel.lab_editor_loaded &&
                            self->panel.lab_hooks.tiles &&
                            species_lab_editor_install_library_icon(
                                &self->panel.lab_editor,
                                self->panel.lab_hooks.tiles, NULL,
                                self->panel.lab_icon_choice)) {
                            ++self->panel.lab_commits;
                            main_loop_lab_edited(self);
                            action = PanelAction_IconPainted;
                        }
                    }
                }
                self->panel.lab_icon_popup_open = false;
                ++self->panel.lab_popup_actions;
                changed = true;
            } else if (object_id == 0xd2f &&
                       main_loop_panel_object_rect(
                           self, panel, 0xd2f, &rect)) {
                int cx, cy;
                if (self->panel.lab_editor_loaded &&
                    species_lab_canvas_hit(rect, click_x, click_y,
                                           &cx, &cy)) {
                    species_lab_editor_begin_stroke(
                        &self->panel.lab_editor);
                    if (species_lab_editor_paint(
                            &self->panel.lab_editor, cx, cy) &&
                        main_loop_lab_commit(self)) {
                        ++self->panel.lab_paints;
                        action = PanelAction_IconPainted;
                        changed = true;
                    }
                } else {
                    ++self->panel.lab_ignored_clicks;
                }
            } else if (object_id == 0xd31) {
                if (self->panel.lab_editor_loaded &&
                    species_lab_editor_undo(
                        &self->panel.lab_editor,
                        self->panel.lab_hooks.tiles)) {
                    ++self->panel.lab_commits;
                    main_loop_lab_edited(self);
                    action = PanelAction_LabUndo;
                    changed = true;
                }
            } else if (object_id == 0xd32) {
                if (self->panel.lab_editor_loaded) {
                    species_lab_editor_clear(
                        &self->panel.lab_editor);
                    if (main_loop_lab_commit(self)) {
                        action = PanelAction_LabClear;
                        changed = true;
                    }
                }
            } else if (object_id >= 0xd35 && object_id <= 0xd37 &&
                       main_loop_panel_object_rect(
                           self, panel, object_id, &rect)) {
                const int value =
                    main_loop_lab_gauge_value(rect, click_x, click_y);
                if (object_id == 0xd35)
                    self->panel.lab_gauges.radiation =
                        (uint8_t)value;
                else if (object_id == 0xd36)
                    self->panel.lab_gauges.speciation =
                        (uint8_t)value;
                else
                    self->panel.lab_gauges.ga = (uint8_t)value;
                self->panel.lab_gauges_loaded = true;
                action = PanelAction_GaugeSet;
                changed = true;
            } else if (object_id == 0xd1a) {
                /* pop->proto (case 0x17, 8:0x2e5c). */
                changed =
                    main_loop_lab_pop_proto_click(self, true);
            } else if (object_id == 0xd1e) {
                /* Genome editor (case 0x1b): _OpenAnimalGenome
                 * / _OpenPlantGenome by mode. */
                ++self->panel.lab_popup_actions;
                changed = MainLoop_open_panel(
                    self, self->panel.bio.plant_mode
                              ? MainPanel_PlantGenome
                              : MainPanel_AnimalGenome);
            } else if (object_id == 0xd30) {
                /* Icon-select popup (case 0x2d): press opens
                 * the icon grid, release over an icon copies
                 * its tile set into the editor.  Port: toggle
                 * open; next canvas/part click picks. */
                self->panel.lab_icon_popup_open =
                    !self->panel.lab_icon_popup_open;
                ++self->panel.lab_popup_actions;
                changed = true;
            } else if (object_id >= 0xd21 &&
                       object_id <= 0xd23) {
                /* Help buttons cases 0x1e..0x20:
                 * _DoHelpText(0x45a..0x45c). */
                MainLoop_tutor_response(
                    self, 0x45a + (object_id - 0xd21), 0x96);
                main_loop_help_text(self, 0x45a + (object_id - 0xd21));
                changed = true;
            } else if (object_id >= 0xd28 &&
                       object_id <= 0xd2d) {
                /* Help buttons cases 0x25..0x2a:
                 * _DoHelpText(0x461,0x462,0x45d..0x460). */
                static const int kHelpIds[6] = {0x461, 0x462,
                                                0x45d, 0x45e,
                                                0x45f, 0x460};
                MainLoop_tutor_response(
                    self, kHelpIds[object_id - 0xd28], 0x96);
                main_loop_help_text(self, kHelpIds[object_id - 0xd28]);
                changed = true;
            } else if (object_id == 0xd34) {
                /* Rename (case 0x31): NE dialog 400 seeded
                 * with proto name; OK copies back.  Port text
                 * entry via MainLoop_on_char. */
                self->panel.lab_rename_active = true;
                snprintf(self->panel.lab_rename_text,
                         sizeof(self->panel.lab_rename_text),
                         "%s", self->panel.lab_species_name);
                ++self->panel.lab_popup_actions;
                changed = true;
            } else if (object_id >= 0xd03 && object_id <= 0xd37) {
                /* A real _ProcSpeciesLab object with no live
                 * port action: the 11 default/no-op cases
                 * (0xd05, 0xd0a-0xd11, 0xd1f, 0xd20, 0xd33),
                 * wrong-mode picture cyclers, and 0xd1c
                 * (case 0x19, 8:0x2ffc: press-and-hold debug
                 * object / WinHelp; presentation unlifted).
                 * Consumed and counted; must not fall through
                 * to part/colour geometry (session 23 item 5). */
                ++self->panel.lab_ignored_clicks;
            } else {
                /* Geometry fallback (synthetic events without a
                 * proc object id): part rects / colour grid. */
                RectI parts[4];
                RectI color;
                bool have_parts = true;
                for (int p = 0; p < 4; ++p) {
                    RectI_init(&parts[p]);
                    if (!main_loop_panel_object_rect(
                            self, panel, 0xd24 + p, &parts[p]))
                        have_parts = false;
                }
                RectI_init(&color);
                const bool have_color = main_loop_panel_object_rect(
                    self, panel, 0xd2e, &color);
                if (have_parts || have_color) {
                    action = species_lab_handle_click(
                        &self->panel.bio,
                        have_parts ? parts : NULL, color, click_x,
                        click_y);
                    if (action == PanelAction_PartSelected &&
                        !self->panel.bio.plant_mode &&
                        self->panel.bio.selected_part > 1) {
                        self->panel.bio.selected_part =
                            self->panel.lab_editor_loaded
                                ? self->panel.lab_editor
                                      .selected_part
                                : 0;
                        action = PanelAction_None;
                        ++self->panel.lab_ignored_clicks;
                    }
                    if (action == PanelAction_PartSelected &&
                        self->panel.lab_editor_loaded)
                        species_lab_editor_select_part(
                            &self->panel.lab_editor,
                            self->panel.bio.selected_part);
                    if (action == PanelAction_ColorSelected &&
                        self->panel.lab_editor_loaded)
                        species_lab_editor_select_color(
                            &self->panel.lab_editor,
                            self->panel.bio.selected_color);
                    changed = action != PanelAction_None;
                }
            }
            break;
        }
        case MainPanel_CensusGraph:
        case MainPanel_CensusDiversity:
        case MainPanel_CensusEvaluation:
        case MainPanel_CensusGenePool:
        case MainPanel_CensusAttractor:
        case MainPanel_CensusMortality:
        case MainPanel_CensusPopulation:
        case MainPanel_CensusFoodWeb:
        case MainPanel_CensusHistory:
            changed = main_loop_census_click(self, panel, ev, click_x,
                                             click_y);
            break;
        case MainPanel_ClimateLab: {
            /* Session 26: gauge + peak-season interaction.
             * Gauge click sets variation from click fraction;
             * peak dropdown cycles season. */
            const int oid = ev->object_id;
            int16_t *var = oid == 0x131a ? &self->sim->gYearDayLenVar
                           : oid == 0x131b
                               ? &self->sim->gYearRainfallVar
                           : oid == 0x131c
                               ? &self->sim->gYearTempVar
                               : NULL;
            int16_t *peak =
                oid == 0x1309 ? &self->sim->gYearDayLenPeak
                : oid == 0x130c ? &self->sim->gYearRainfallPeak
                : oid == 0x1310 ? &self->sim->gYearTempPeak
                                : NULL;
            if (oid == 0x1319) {
                main_loop_help_text(self, 0x463);
                changed = true;
            }
            if (var) {
                /* Session 28 item 3 (metamorphic): a gauge
                 * click and a gauge drag to the same x must
                 * set the same value.  The click path used
                 * (x-left)*255/width, which disagrees with
                 * the drag path's _win_ProcGaugeEvent mapping
                 * (stored 0..0x400, then *0xff/0x400) at the
                 * right edge (254 vs 255) and by rounding
                 * elsewhere; use the shared gauge mapping. */
                RectI r;
                RectI_init(&r);
                int frac = 128;
                if (main_loop_panel_object_rect(self, panel, oid,
                                                &r))
                    frac = main_loop_lab_gauge_value(r, click_x,
                                                     click_y);
                *var = (int16_t)frac;
                changed = true;
            } else if (peak) {
                /* Session 29 item 5: _ProcClimateLab popup 38. */
                if (!main_loop_value_popup_open(self, panel, ev))
                    *peak = (int16_t)((*peak + 0x40) & 0xc0);
                changed = true;
            }
            break;
        }
        case MainPanel_Populate:
        case MainPanel_WorldDesign:
        case MainPanel_WorldOptions:
        case MainPanel_Physics:
        case MainPanel_AnimalGenome:
        case MainPanel_PlantGenome:
        case MainPanel_PhenotypeAnimal:
        case MainPanel_PhenotypePlant:
        case MainPanel_VariablesAnimal:
        case MainPanel_VariablesPlant:
        case MainPanel_GeneOrder:
        case MainPanel_Speciate:
        case MainPanel_Fund:
        case MainPanel_Rodney:
            changed = main_loop_dialog_click(self, panel, ev);
            break;
        case MainPanel_None:
            break;
    }
    self->panel.last_click_action = action;
    if (changed) {
        ++self->panel.click_actions;
        main_loop_panel_redraw_flag(self, self->panel.active, 1);
    }
    return changed;
}

static void main_loop_on_menu_event(MainLoop *self, const MenuEvent *ev) {
    ++self->stats.menu_events;
    if (self->modal.open) { /* owner window disabled by modal */
        ++self->modal.blocked_inputs;
        return;
    }
    if (self->hooks.menu_action.fn)
        self->hooks.menu_action.fn(self->hooks.menu_action.ctx, ev);
    switch (ev->action) {
        case MenuAction_TutorMenu:
            /* _TutorMenu 11:0x0bb8 (gates on menu_installed). */
            Tutor_tutor_menu(&self->tutor, (char)ev->menu_byte,
                             MainLoop_now_ticks(self));
            break;
        case MenuAction_Evaluation:
            /* _ProcMenu case 0x43 producer 0x4cd, then
             * _OpenEvaluation. */
            MainLoop_tutor_response(self, 0x4cd, 0x96);
            MainLoop_open_panel(self, MainPanel_CensusEvaluation);
            break;
        case MenuAction_ShowPhenotype:
            /* _ProcMenu 6:0x4484: no hilite -> no-op (the
             * port previously set the flag and showed
             * nothing).  With a hilite: producer 0x4d6,
             * then animal/plant dispatch on member+0. */
            if (!self->panel.hilite_valid) break;
            MainLoop_tutor_response(self, 0x4d6, 0x96);
            MainLoop_open_panel(
                self, self->panel.hilite_plant
                          ? MainPanel_PhenotypePlant
                          : MainPanel_PhenotypeAnimal);
            break;
        case MenuAction_PauseToggle:
        case MenuAction_Speed1:
        case MenuAction_Speed2:
        case MenuAction_Speed3:
        case MenuAction_Speed4:
            MainLoop_refresh_menu_marks(self);
            break;
        case MenuAction_SaveGame:
            if (self->hooks.save_game.fn)
                self->hooks.save_game.fn(self->hooks.save_game.ctx,
                                         ev->save_as);
            break;
        case MenuAction_DoCommand:
        case MenuAction_SubmenuCommand:
            if (ev->do_command_id >= 0) {
                MainLoop_do_command(self, ev->do_command_id);
            } else {
                /* -1: no _DoCommand route. */
                ++self->stats.do_commands_unrouted;
                if (self->hooks.do_command_unrouted.fn)
                    self->hooks.do_command_unrouted.fn(
                        self->hooks.do_command_unrouted.ctx,
                        ev->do_command_id);
            }
            break;
        case MenuAction_EditWindow:
            /* _OpenEditWindow producers 0x508/0x525. */
            MainLoop_tutor_response(self, 0x508, 0x96);
            MainLoop_tutor_response(self, 0x525, 0x96);
            MainLoop_close_panel(self);
            self->edit_mode = true;
            if (self->input) {
                /* Session 49: Edit/Map are not panels; setting
                 * them as the active kind shadowed the ribbon.
                 * Foreground pair follows edit_mode instead. */
                GameInputHandler_set_edit_mode(self->input, true);
                GameInputHandler_set_active_kind(
                    self->input, UiWindowKind_Edit, false);
            }
            main_loop_open_window(self, window_id(UiWindowKind_Edit));
            break;
        case MenuAction_MapWindow:
            /* _OpenMapWindow producers. */
            MainLoop_tutor_response(self, 0x50e, 0x96);
            MainLoop_tutor_response(self, 0x53e, 0x96);
            MainLoop_tutor_response(self, 0x54e, 0x96);
            MainLoop_tutor_response(self, 0x4f2, 0x96);
            MainLoop_close_panel(self);
            self->edit_mode = false;
            if (self->input) {
                GameInputHandler_set_edit_mode(self->input, false);
                GameInputHandler_set_active_kind(
                    self->input, UiWindowKind_Map, false);
            }
            main_loop_open_window(self, window_id(UiWindowKind_Map));
            break;
        case MenuAction_ClimateLab:
            MainLoop_open_panel(self, MainPanel_ClimateLab);
            break;
        case MenuAction_BiologyLab:
            MainLoop_open_panel(self, MainPanel_BioLab);
            break;
        case MenuAction_CensusWindow: {
            /* _ProcMenu case 0x49: _OpenCensusWindow(submenu, 0)
             * -- the popup index selects the census window
             * (1 Diversity .. 7 Population).  submenu 0 (direct
             * byte / ribbon) keeps the graph fallback. */
            CensusWindowKind kind;
            if (census_kind_for_menu_index(ev->submenu, &kind))
                MainLoop_open_panel(
                    self, MainPanel_from_census_kind(kind));
            else
                MainLoop_open_panel(self, MainPanel_CensusGraph);
            break;
        }
        case MenuAction_Cleanup:
            /* _ProcMenu case 8 (File > Quit / Ctrl+Q):
             * _CheckSaveGame(0x7d7) at 6:0x4193, _CleanUp
             * only on a nonzero result (sweep 2). */
            MainLoop_show_save_prompt(
                self, MainModalPending_SavePromptQuit);
            break;
        case MenuAction_NewScenario:
            /* _ProcMenu case 3: _CheckSaveGame(0x7d8) at
             * 6:0x4117, _SelectScenarioDialog on nonzero. */
            MainLoop_show_save_prompt(
                self, MainModalPending_SavePromptNewScenario);
            break;
        case MenuAction_SpeciesLabUndo:
        case MenuAction_SpeciesLabCut:
        case MenuAction_SpeciesLabCopy:
        case MenuAction_SpeciesLabPaste:
        case MenuAction_SpeciesLabClear: {
            /* _ProcMenu cases 0x11/0x13..0x16: act only with
             * SpeciesLab in front (_win_IsWinInFront 0xd00);
             * cut is copy+clear.  Session 15 performs the
             * editor bodies instead of merely opening the
             * panel (the session-10 behaviour). */
            if (self->panel.active != MainPanel_SpeciesLab ||
                !self->panel.lab_editor_loaded) {
                ++self->panel.lab_ignored_clicks;
                break;
            }
            SpeciesLabEditor *editor = &self->panel.lab_editor;
            bool done = false;
            PanelAction action = PanelAction_None;
            switch (ev->action) {
                case MenuAction_SpeciesLabUndo:
                    done = species_lab_editor_undo(
                        editor, self->panel.lab_hooks.tiles);
                    if (done) {
                        ++self->panel.lab_commits;
                        main_loop_lab_edited(self);
                    }
                    action = PanelAction_LabUndo;
                    break;
                case MenuAction_SpeciesLabCopy:
                    species_lab_editor_copy(editor);
                    done = true;
                    action = PanelAction_LabCopy;
                    break;
                case MenuAction_SpeciesLabCut:
                    species_lab_editor_copy(editor);
                    species_lab_editor_clear(editor);
                    done = main_loop_lab_commit(self);
                    action = PanelAction_LabCut;
                    break;
                case MenuAction_SpeciesLabPaste:
                    done = species_lab_editor_paste(editor) &&
                           main_loop_lab_commit(self);
                    action = PanelAction_LabPaste;
                    break;
                default: /* Clear */
                    species_lab_editor_clear(editor);
                    done = main_loop_lab_commit(self);
                    action = PanelAction_LabClear;
                    break;
            }
            if (done) {
                ++self->panel.lab_menu_edits;
                self->panel.last_click_action = action;
                main_loop_panel_redraw_flag(self, self->panel.active,
                                            1);
            }
            break;
        }
        case MenuAction_ShowVariables:
            /* _ProcMenu 6:0x446a: no hilite -> no-op; else
             * _ShowOrgotVariablesDLOG (kind by member+0). */
            if (!self->panel.hilite_valid) break;
            MainLoop_open_panel(
                self, self->panel.hilite_plant
                          ? MainPanel_VariablesPlant
                          : MainPanel_VariablesAnimal);
            break;
        default:
            break; /* observer hook above is the route */
    }
}
