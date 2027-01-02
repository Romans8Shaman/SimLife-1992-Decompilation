/* Port entry point (session 4 vertical slice).
 *
 * Exercises the lifted SIMINIT defaults, the platform abstraction,
 * and the software renderer end to end.  The grid drawn here is a
 * deterministic synthetic pattern (make_synthetic_grid), NOT
 * simulation output when no world is loaded.  Session 8 wires
 * menus/tutor/audio into the frame loop (src/main_loop.h,
 * notes/mainloop_session8.md): windowed mode ticks the world on
 * the 34 ms timer at _Dawdle pacing; headless smoke does not, so
 * its checksums are unchanged.  No game assets are bundled;
 * original data files are supplied by the user
 * (bring-your-own-data).
 *
 * Exit codes: 0 success, 1 runtime failure (backend unavailable,
 * window/present/PPM failure), 2 command-line error.
 *
 * C17 conversion of main.cpp: lambdas become static hook functions
 * over a MainRunContext, std::string/vector/unique_ptr become
 * SlString / {data,size,cap} vectors / heap sinks released with
 * PcmSink_destroy, and every early return goes through one cleanup
 * label so destruction order (input handler, main loop, audio sink
 * before the platform, framebuffer, platform, world) matches the
 * C++ destructor order. */
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "audio_sdl.h"
#include "main_loop.h"
#include "platform.h"
#include "player_settings.h"
#include "settings_panel.h"
#include "first_run.h"
#include "render.h"
#include "rng.h"
#include "sim_init.h"
#include "input_handlers.h"
#include "ui_draw.h"
#include "census_graph.h"
#include "dump.h"
#include "orig_strings.h"
#include "sound_main.h"
#include "tile_set.h"
#include "ui_panels.h"
#include "ui_windows.h"
#include "engine_loops.h"
#include "game_state_io.h"
#include "lifemap.h"
#include "shim/win16_shim.h"
#include "world.h"
/* Session 58: status/pheno pure helpers (rename clash as
 * in main_loop.c). */
#define history_message_present dialog_history_message_present
#include "dialog_render.h"
#undef history_message_present

typedef struct {
    bool help;
    bool headless_smoke;
    bool window;
    SlString dump_ppm_path;
    long frames;  /* -1 = default (1 headless, until-quit windowed) */
    long seed;    /* -1 = keep SIMINIT's seed */
    SlString data_path;  /* .LIF file or data dir (bring-your-own-data) */
    long ticks;          /* engine ticks to run on loaded world */
    SlString save_path;  /* --save PATH: write edited .LIF here */
    long save_after_ticks;  /* extra ticks before saving */
    bool save_original_windows;  /* original container defect */
    bool save_pollen_bug;        /* original pollen defect */
    /* Session 8 main-loop wiring (all opt-in; defaults preserve
     * the session-7 headless-smoke behaviour and checksums). */
    struct { long *data; size_t size, cap; } menu_commands;
    /* --menu-command 0xfd31 ... */
    bool tutor;               /* --tutor: _SetupTutorial */
    bool splash;              /* --splash: show title splash
                               * even headless (s30 item 5) */
    MainPanel panel;          /* --panel NAME (session 10) */
    bool panel_chosen;
    int dialog; /* --dialog datalog|saveas|species (s28) */
    SlString audio_wav_path;  /* --audio-wav PATH sink */
    SlString song_path;       /* --song PATH.MID */
    /* Session 13 main adoption (opt-in; defaults preserve
     * headless-smoke behaviour/checksums). */
    SlString data_log_path;   /* --data-log PATH (Data Log) */
    bool data_log_append;     /* --data-log-append */
    SlString profile_path;    /* --profile PATH (WIN.INI style) */
    SlString help_file_path;  /* --help-file PATH (.HLP, session 15) */
    long help_topic;          /* --help-topic ID; -1 contents, -2 none */
    int title_song;           /* -1 auto (music flag), 0 off, 1 force */
    int music_timbre;         /* --music-timbre gm|fm|all (session 20) */
    bool music_timbre_chosen;
    /* Session 32 player settings (presentation only). */
    SlString settings_path;   /* --settings PATH (explicit file) */
    bool no_settings;         /* --no-settings: never read/write */
    int fullscreen;           /* -1 auto (settings), 0, 1 */
    int window_scale;         /* 0 auto, 1..4 (--scale) */
    int volume_percent;       /* -1 auto (settings), 0..100 */
    int map_style;            /* -1 auto, 0 readable, 1 classic */
    bool settings_panel;      /* --settings-panel: open at start */
    /* Session 36 graphical-rotation hooks. */
    SlString menu_open;       /* --menu INDEX|NAME: dropdown open */
    long menu_item;           /* --menu-item N: highlight/flyout */
    bool edit_window;         /* --edit-window: edit view at start */
    /* Session 44: --click X,Y / --double-click X,Y (repeatable,
     * headless only): injected through the real platform-event
     * path, one per frame after the first drawn frame, so panel
     * origins/hit rects exist and popups can be picked by a
     * following click.  Coordinates are framebuffer pixels. */
    /* kind 5 = --key, 6 = --key-down, 7 = --key-up:
     * x = VK, y = kMod* modifiers, character = WM_CHAR to
     * follow on down (0 = none).  Keys share the click queue
     * so mixed journeys keep CLI order.  Session 53: a
     * key-down holds its modifiers for later mouse/key
     * injections until the matching key-up; repeating
     * --key-down is key repeat. */
    struct { int x, y, kind; uint32_t character; } *clicks_data;
    /* 0 click 1 dbl 2 press 3 release 4 move 5 key 6/7 down/up */
    size_t clicks_size, clicks_cap;
    bool no_options;          /* argc == 1: bare double-click
                                 launch (session 35) */
    PlatformBackend backend;
    bool backend_chosen;
    SlString exe_dir; /* for no---data search beside the exe */
} CliOptions;

static void CliOptions_init(CliOptions *self) {
    memset(self, 0, sizeof *self);
    sl_string_init(&self->dump_ppm_path);
    self->frames = -1;
    self->seed = -1;
    sl_string_init(&self->data_path);
    self->ticks = 0;
    sl_string_init(&self->save_path);
    self->save_after_ticks = 0;
    SL_VEC_INIT(self->menu_commands);
    self->clicks_data = NULL;
    self->clicks_size = 0;
    self->clicks_cap = 0;
    sl_string_init(&self->audio_wav_path);
    sl_string_init(&self->song_path);
    sl_string_init(&self->data_log_path);
    sl_string_init(&self->profile_path);
    sl_string_init(&self->help_file_path);
    sl_string_init(&self->settings_path);
    sl_string_init(&self->menu_open);
    self->menu_item = -1;
    sl_string_init(&self->exe_dir);
    self->help_topic = -2;
    self->title_song = -1;
    self->fullscreen = -1;
    self->volume_percent = -1;
    self->backend = default_backend();
    self->panel = MainPanel_None;
}

static void CliOptions_free(CliOptions *self) {
    sl_string_free(&self->dump_ppm_path);
    sl_string_free(&self->data_path);
    sl_string_free(&self->save_path);
    SL_VEC_FREE(self->menu_commands);
    free(self->clicks_data);
    sl_string_free(&self->audio_wav_path);
    sl_string_free(&self->song_path);
    sl_string_free(&self->data_log_path);
    sl_string_free(&self->profile_path);
    sl_string_free(&self->help_file_path);
    sl_string_free(&self->settings_path);
    sl_string_free(&self->menu_open);
    sl_string_free(&self->exe_dir);
}

static void print_help(const char *argv0) {
    printf(
        "Usage: %s [options]\n"
        "\n"
        "  --help              show this help and exit\n"
        "  --headless-smoke    run without a display: init SIMINIT,\n"
        "                      render synthetic frames, print checksum\n"
        "  --window            open a window (sdl/win32 backend if\n"
        "                      compiled in, else headless) and run\n"
        "  --backend NAME      headless | sdl | win32\n"
        "  --frames N          frames to render (default: 1 headless,\n"
        "                      until quit when windowed; 0 = until quit)\n"
        "  --seed N            seed for the synthetic pattern (and the\n"
        "                      recorded QRand seed); default: SIMINIT's\n"
        "  --dump-ppm PATH     write the final frame as a binary PPM\n"
        "  --data PATH         your SimLife data, any Windows\n"
        "                      pressing: disc image (.iso/.bin/.cue),\n"
        "                      floppy image(s) (.img/.ima), installed\n"
        "                      or extracted folder (any layout),\n"
        "                      SIMLIFEW.EXE, or a .LIF world.  A bare\n"
        "                      PATH argument (drag-and-drop) works\n"
        "                      too.  With no --data, the current\n"
        "                      folder and the folder beside this\n"
        "                      program are searched.\n"
        "  --ticks N           engine ticks to run on the loaded\n"
        "                      world before rendering (default 0)\n"
        "  --save PATH         save the loaded world as a .LIF file\n"
        "                      (after --ticks; needs --data)\n"
        "  --save-after-ticks N  run N extra ticks before saving\n"
        "  --save-original-windows  reproduce the original Windows\n"
        "                      save container (chunk-length defect)\n"
        "  --save-pollen-bug   reproduce the original pollen-only\n"
        "                      animal save defect\n"
        "  --menu-command ID   dispatch a WM_COMMAND menu id\n"
        "                      (e.g. 0xfd31 pause, 0xfd35 speed 3;\n"
        "                      repeatable, before frames run)\n"
        "",
        argv0);
    printf(
        "  --tutor             start the tutorial (_SetupTutorial,\n"
        "                      menu bar 1, tutor engine per frame)\n"
        "  --splash            show the title splash (also headless)\n"
        "  --panel NAME        open a panel over the map: biolab |\n"
        "                      species | climate | census |\n"
        "                      diversity | evaluation | genepool |\n"
        "                      attractor | mortality | population |\n"
        "                      foodweb | history | world |\n"
        "                      worldoptions | populate | physics |\n"
        "                      animalgenome | plantgenome |\n"
                      "                      phenotype | plantphenotype |\n"
                      "                      variables | plantvariables |\n"
                      "                      geneorder\n"
        "                      (needs --data\n"
        "                      WINGALF window definitions)\n"
        "  --menu INDEX|NAME   open that menu dropdown at start\n"
        "                      (0-based index or title, e.g. 0 or\n"
        "                      File; needs game data for menus)\n"
        "  --menu-item N       with --menu: highlight item N\n"
        "                      (opens its submenu flyout)\n"
        "  --edit-window       open the Edit Window at start\n"
        "  --click X,Y         inject a left click at framebuffer\n"
        "                      X,Y (headless; repeatable, one per\n"
        "                      frame after the first; needs\n"
        "                      --frames > clicks + 1)\n"
        "  --double-click X,Y  inject a double click instead\n"
        "  --press X,Y         inject mouse-down only (hold; for\n"
        "                      press-hold-release popups)\n"
        "  --release X,Y       inject mouse-up only\n"
        "  --move X,Y          inject mouse-move (hover/drag)\n"
        "  --key NAME          inject a key press (headless;\n"
        "                      repeatable, interleaved with\n"
        "                      --click in CLI order): esc,\n"
        "                      enter, tab, space, f1-f12,\n"
        "                      arrows, a letter/digit, or a\n"
        "                      chord like ctrl+m, alt+enter,\n"
        "                      shift+tab\n"
        "  --key-down NAME     inject key-down only and hold\n"
        "                      its modifiers (shift/ctrl/alt)\n"
        "                      for later clicks/keys; repeat\n"
        "                      for key repeat\n"
        "  --key-up NAME       inject key-up, releasing the\n"
        "                      hold\n"
        "  --dialog NAME       open a dialog: datalog | saveas |\n"
        "                      species (session 28)\n"
        "  --help-file PATH    load WinHelp/MediaView file\n"
        "                      (SL31.HLP/SL30.HLP/SIMLIFE.MVB from\n"
        "                      your disc; session 15/29 viewer)\n"
        "  --help-contents     open help contents topic\n"
        "  --help-topic ID     open help context id (decimal)\n"
        "  --audio-wav PATH    write played PCM to a WAV file\n"
        "                      instead of the SDL/null sink\n"
        "  --song PATH         play an SMF/.MID file through the\n"
        "                      PCM sink (minimal note synth)\n"
        "  --data-log PATH     open the Data Log at PATH (NOTE +\n"
        "                      species legend on open, NOTE\n"
        "                      closed at exit; menu 0x870\n"
        "                      (--menu-command 0xf839) \n"
        "                      toggles it; needs --data WINGALF\n"
        "                      type-4 tables 2501/2502)\n"
        "  --data-log-append   append to the Data Log instead of\n"
        "                      recreating it (option bit 0)\n"
        "  --profile PATH      WIN.INI-style [SimLife] profile\n"
        "                      (music/animalsound/othersound);\n"
        "                      read at startup, written back\n"
        "                      at exit.  SIMLIFEW.CFG beside\n"
        "                      the data is read either way\n"
        "  --title-song        force the TITLE song at startup\n"
        "                      (default: only when music is on,\n"
        "                      as WINMAIN gates it)\n"
        "  --no-title-song     never start the TITLE song\n"
        "  --music-timbre MODE gm (wavetable, Extended channels,\n"
        "                      default) | fm (OPL-style, Base\n"
        "                      channels) | all (legacy doubled)\n"
        "");
    printf(
        "  --fullscreen        open fullscreen (F11 / Alt+Enter\n"
        "                      toggles in game)\n"
        "  --windowed          open windowed (overrides settings)\n"
        "  --scale N           initial window scale 1-4 of the\n"
        "                      640x498 surface (default: remembered\n"
        "                      size, else 2x, clamped to display)\n"
        "  --volume N          master volume 0-100 (Ctrl+Plus /\n"
        "                      Ctrl+Minus adjusts in game)\n"
        "  --settings PATH     player settings file (window size,\n"
        "                      fullscreen, volume, timbre).\n"
        "                      Windowed runs default to a\n"
        "                      per-user settings.ini and remember\n"
        "                      changes; headless runs ignore it\n"
        "                      unless PATH is given here\n"
        "  --no-settings       do not read or write player settings\n"
        "  --map-style STYLE   readable (default: terrain-first\n"
        "                      map with legend) | classic\n"
        "                      (original 16-colour dither).\n"
        "                      Ctrl+M toggles in game; the\n"
        "                      choice is remembered\n"
        "\n"
        "In game: F9 opens Settings, F11 or Alt+Enter\n"
        "toggles fullscreen,\n"
        "Ctrl+Plus/Ctrl+Minus adjusts master volume, Ctrl+M\n"
        "toggles readable/classic map style.  Window\n"
        "size, fullscreen, volume and music timbre are\n"
        "remembered between windowed runs.\n"
        "\n");
    printf(
        "With no options, opens the game window: data beside\n"
        "the program is found automatically, and without\n"
        "data a welcome panel explains what to add.\n"
        "Backends compiled in: headless%s%s.  Default backend: %s.\n",
        backend_available(PlatformBackend_Sdl) ? ", sdl" : "",
        backend_available(PlatformBackend_Win32) ? ", win32" : "",
        backend_name(default_backend()));
}

static bool parse_long(const char *text, long *value) {
    if (text == NULL || *text == '\0') return false;
    char *end = NULL;
    const long parsed = strtol(text, &end, 10);
    if (end == text || *end != '\0') return false;
    *value = parsed;
    return true;
}

static const char *need_value(int argc, char **argv, int *i,
                              const char *flag) {
    if (*i + 1 >= argc) {
        fprintf(stderr, "simlife_port: %s needs a value\n", flag);
        return NULL;
    }
    return argv[++(*i)];
}

/* Returns false on a command-line error (message already printed). */
static bool parse_options(int argc, char **argv, CliOptions *options) {
    options->no_options = argc <= 1;
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (strcmp(arg, "--help") == 0 || strcmp(arg, "-h") == 0) {
            options->help = true;
        } else if (strcmp(arg, "--headless-smoke") == 0) {
            options->headless_smoke = true;
            options->backend = PlatformBackend_Headless;
            options->backend_chosen = true;
        } else if (strcmp(arg, "--window") == 0) {
            options->window = true;
        } else if (strcmp(arg, "--dump-ppm") == 0) {
            const char *value = need_value(argc, argv, &i, "--dump-ppm");
            if (value == NULL) return false;
            sl_string_assign(&options->dump_ppm_path, value);
        } else if (strcmp(arg, "--data") == 0) {
            const char *value = need_value(argc, argv, &i, "--data");
            if (value == NULL) return false;
            sl_string_assign(&options->data_path, value);
        } else if (strcmp(arg, "--save") == 0) {
            const char *value = need_value(argc, argv, &i, "--save");
            if (value == NULL) return false;
            sl_string_assign(&options->save_path, value);
        } else if (strcmp(arg, "--tutor") == 0) {
            options->tutor = true;
        } else if (strcmp(arg, "--splash") == 0) {
            options->splash = true;
        } else if (strcmp(arg, "--settings-panel") == 0) {
            options->settings_panel = true;
        } else if (strcmp(arg, "--menu") == 0) {
            const char *value = need_value(argc, argv, &i, "--menu");
            if (value == NULL) return false;
            sl_string_assign(&options->menu_open, value);
        } else if (strcmp(arg, "--menu-item") == 0) {
            const char *value =
                need_value(argc, argv, &i, "--menu-item");
            long parsed = 0;
            if (value == NULL || !parse_long(value, &parsed) ||
                parsed < 0) {
                fprintf(stderr,
                        "simlife_port: --menu-item needs a "
                        "non-negative integer\n");
                return false;
            }
            options->menu_item = parsed;
        } else if (strcmp(arg, "--edit-window") == 0) {
            options->edit_window = true;
        } else if (strcmp(arg, "--panel") == 0) {
            const char *value = need_value(argc, argv, &i, "--panel");
            if (value == NULL) return false;
            if (strcmp(value, "biolab") == 0) {
                options->panel = MainPanel_BioLab;
            } else if (strcmp(value, "species") == 0) {
                options->panel = MainPanel_SpeciesLab;
            } else if (strcmp(value, "climate") == 0) {
                options->panel = MainPanel_ClimateLab;
            } else if (strcmp(value, "census") == 0) {
                options->panel = MainPanel_CensusGraph;
            } else if (strcmp(value, "diversity") == 0) {
                options->panel = MainPanel_CensusDiversity;
            } else if (strcmp(value, "evaluation") == 0) {
                options->panel = MainPanel_CensusEvaluation;
            } else if (strcmp(value, "genepool") == 0) {
                options->panel = MainPanel_CensusGenePool;
            } else if (strcmp(value, "attractor") == 0) {
                options->panel = MainPanel_CensusAttractor;
            } else if (strcmp(value, "mortality") == 0) {
                options->panel = MainPanel_CensusMortality;
            } else if (strcmp(value, "population") == 0) {
                options->panel = MainPanel_CensusPopulation;
            } else if (strcmp(value, "foodweb") == 0) {
                options->panel = MainPanel_CensusFoodWeb;
            } else if (strcmp(value, "history") == 0) {
                options->panel = MainPanel_CensusHistory;
            } else if (strcmp(value, "world") == 0) {
                options->panel = MainPanel_WorldDesign;
            } else if (strcmp(value, "worldoptions") == 0) {
                options->panel = MainPanel_WorldOptions;
            } else if (strcmp(value, "populate") == 0) {
                options->panel = MainPanel_Populate;
            } else if (strcmp(value, "physics") == 0) {
                options->panel = MainPanel_Physics;
            } else if (strcmp(value, "animalgenome") == 0) {
                options->panel = MainPanel_AnimalGenome;
            } else if (strcmp(value, "plantgenome") == 0) {
                options->panel = MainPanel_PlantGenome;
            } else if (strcmp(value, "phenotype") == 0) {
                options->panel = MainPanel_PhenotypeAnimal;
            } else if (strcmp(value, "plantphenotype") == 0) {
                options->panel = MainPanel_PhenotypePlant;
            } else if (strcmp(value, "variables") == 0) {
                options->panel = MainPanel_VariablesAnimal;
            } else if (strcmp(value, "plantvariables") == 0) {
                options->panel = MainPanel_VariablesPlant;
            } else if (strcmp(value, "geneorder") == 0) {
                options->panel = MainPanel_GeneOrder;
            } else if (strcmp(value, "speciate") == 0) {
                options->panel = MainPanel_Speciate;
            } else if (strcmp(value, "fund") == 0) {
                options->panel = MainPanel_Fund;
            } else if (strcmp(value, "rodney") == 0) {
                options->panel = MainPanel_Rodney;
            } else if (strcmp(value, "none") == 0) {
                options->panel = MainPanel_None;
            } else {
                fprintf(stderr,
                        "simlife_port: unknown panel '%s' "
                        "(biolab|species|climate|census|world|populate|"
                        "worldoptions|evaluation|genepool|attractor|mortality|"
                        "population|foodweb|history|physics|animalgenome|"
                        "plantgenome|phenotype|plantphenotype|"
                        "variables|plantvariables|geneorder|none)\n",
                        value);
                return false;
            }
            options->panel_chosen = true;
        } else if (strcmp(arg, "--dialog") == 0) {
            const char *value = need_value(argc, argv, &i,
                                           "--dialog");
            if (value == NULL) return false;
            if (strcmp(value, "datalog") == 0) options->dialog = 6;
            else if (strcmp(value, "saveas") == 0)
                options->dialog = 2;
            else if (strcmp(value, "species") == 0)
                options->dialog = 7;
            else {
                fprintf(stderr,
                        "simlife_port: unknown dialog '%s' "
                        "(datalog|saveas|species)\n", value);
                return false;
            }
        } else if (strcmp(arg, "--menu-command") == 0) {
            const char *value =
                need_value(argc, argv, &i, "--menu-command");
            if (value == NULL) return false;
            char *end = NULL;
            const long parsed = strtol(value, &end, 0);
            if (end == value || *end != '\0' || parsed < 0 ||
                parsed > 0xffff) {
                fprintf(stderr,
                        "simlife_port: --menu-command needs a "
                        "16-bit id (e.g. 0xfd31)\n");
                return false;
            }
            SL_VEC_PUSH(options->menu_commands, parsed);
        } else if (strcmp(arg, "--click") == 0 ||
                   strcmp(arg, "--double-click") == 0 ||
                   strcmp(arg, "--press") == 0 ||
                   strcmp(arg, "--release") == 0 ||
                   strcmp(arg, "--move") == 0) {
            const int click_kind = arg[2] == 'd' ? 1
                                   : arg[2] == 'p' ? 2
                                   : arg[2] == 'r' ? 3
                                   : arg[2] == 'm' ? 4 : 0;
            const char *value = need_value(argc, argv, &i, arg);
            if (value == NULL) return false;
            char *end = NULL;
            const long cx = strtol(value, &end, 10);
            long cy = 0;
            bool ok = end != value && end && *end == ',';
            if (ok) {
                const char *rest = end + 1;
                cy = strtol(rest, &end, 10);
                ok = end != rest && end && *end == '\0' &&
                     cx >= -10000 && cx <= 10000 &&
                     cy >= -10000 && cy <= 10000;
            }
            if (!ok) {
                fprintf(stderr,
                        "simlife_port: %s needs X,Y framebuffer "
                        "coordinates (e.g. --click 320,200)\n",
                        arg);
                return false;
            }
            if (options->clicks_size == options->clicks_cap) {
                const size_t cap =
                    options->clicks_cap ? options->clicks_cap * 2 : 8;
                void *grown = realloc(
                    options->clicks_data,
                    cap * sizeof *options->clicks_data);
                if (!grown) return false;
                options->clicks_data = grown;
                options->clicks_cap = cap;
            }
            options->clicks_data[options->clicks_size].x = (int)cx;
            options->clicks_data[options->clicks_size].y = (int)cy;
            options->clicks_data[options->clicks_size].kind =
                click_kind;
            options->clicks_data[options->clicks_size].character =
                0;
            ++options->clicks_size;
        } else if (strcmp(arg, "--key") == 0 ||
                   strcmp(arg, "--key-down") == 0 ||
                   strcmp(arg, "--key-up") == 0) {
            const char *value = need_value(argc, argv, &i, arg);
            int vk = 0, modifiers = 0;
            uint32_t character = 0;
            if (value == NULL) return false;
            if (!platform_parse_key_name(value, &vk, &modifiers,
                                         &character)) {
                fprintf(stderr,
                        "simlife_port: %s needs a key name "
                        "(esc, enter, f9, ctrl+m, a, ...), "
                        "got '%s'\n", arg, value);
                return false;
            }
            if (options->clicks_size == options->clicks_cap) {
                const size_t cap =
                    options->clicks_cap ? options->clicks_cap * 2 : 8;
                void *grown = realloc(
                    options->clicks_data,
                    cap * sizeof *options->clicks_data);
                if (!grown) return false;
                options->clicks_data = grown;
                options->clicks_cap = cap;
            }
            options->clicks_data[options->clicks_size].x = vk;
            options->clicks_data[options->clicks_size].y =
                modifiers;
            options->clicks_data[options->clicks_size].kind =
                arg[5] == '-' ? (arg[6] == 'd' ? 6 : 7) : 5;
            options->clicks_data[options->clicks_size].character =
                character;
            ++options->clicks_size;
        } else if (strcmp(arg, "--audio-wav") == 0) {
            const char *value = need_value(argc, argv, &i, "--audio-wav");
            if (value == NULL) return false;
            sl_string_assign(&options->audio_wav_path, value);
        } else if (strcmp(arg, "--song") == 0) {
            const char *value = need_value(argc, argv, &i, "--song");
            if (value == NULL) return false;
            sl_string_assign(&options->song_path, value);
        } else if (strcmp(arg, "--help-file") == 0) {
            const char *value = need_value(argc, argv, &i, "--help-file");
            if (value == NULL) return false;
            sl_string_assign(&options->help_file_path, value);
        } else if (strcmp(arg, "--help-contents") == 0) {
            options->help_topic = -1;
        } else if (strcmp(arg, "--help-topic") == 0) {
            const char *value = need_value(argc, argv, &i, "--help-topic");
            long parsed = 0;
            if (value == NULL || !parse_long(value, &parsed) ||
                parsed < 0) {
                fprintf(stderr,
                        "simlife_port: --help-topic needs a "
                        "context id\n");
                return false;
            }
            options->help_topic = parsed;
        } else if (strcmp(arg, "--data-log") == 0) {
            const char *value = need_value(argc, argv, &i, "--data-log");
            if (value == NULL) return false;
            sl_string_assign(&options->data_log_path, value);
        } else if (strcmp(arg, "--data-log-append") == 0) {
            options->data_log_append = true;
        } else if (strcmp(arg, "--profile") == 0) {
            const char *value = need_value(argc, argv, &i, "--profile");
            if (value == NULL) return false;
            sl_string_assign(&options->profile_path, value);
        } else if (strcmp(arg, "--title-song") == 0) {
            options->title_song = 1;
        } else if (strcmp(arg, "--no-title-song") == 0) {
            options->title_song = 0;
        } else if (strcmp(arg, "--music-timbre") == 0) {
            const char *value = need_value(argc, argv, &i,
                                           "--music-timbre");
            if (value == NULL) return false;
            if (strcmp(value, "gm") == 0) options->music_timbre = 0;
            else if (strcmp(value, "fm") == 0)
                options->music_timbre = 1;
            else if (strcmp(value, "all") == 0)
                options->music_timbre = 2;
            else {
                fprintf(stderr,
                        "simlife_port: --music-timbre needs "
                        "gm, fm or all\n");
                return false;
            }
            options->music_timbre_chosen = true;
        } else if (strcmp(arg, "--fullscreen") == 0) {
            options->fullscreen = 1;
            options->window = true;
        } else if (strcmp(arg, "--windowed") == 0) {
            options->fullscreen = 0;
            options->window = true;
        } else if (strcmp(arg, "--map-style") == 0) {
            const char *value = need_value(argc, argv, &i, arg);
            if (value == NULL) return false;
            if (strcmp(value, "readable") == 0) {
                options->map_style = 0;
            } else if (strcmp(value, "classic") == 0) {
                options->map_style = 1;
            } else {
                fprintf(stderr,
                        "simlife_port: --map-style needs "
                        "readable or classic\n");
                return false;
            }
        } else if (strcmp(arg, "--no-settings") == 0) {
            options->no_settings = true;
        } else if (strcmp(arg, "--settings") == 0) {
            const char *value = need_value(argc, argv, &i,
                                           "--settings");
            if (value == NULL) return false;
            sl_string_assign(&options->settings_path, value);
        } else if (strcmp(arg, "--scale") == 0 ||
                   strcmp(arg, "--volume") == 0) {
            const char *value = need_value(argc, argv, &i, arg);
            long parsed = 0;
            if (value == NULL || !parse_long(value, &parsed)) {
                fprintf(stderr,
                        "simlife_port: %s needs an integer\n", arg);
                return false;
            }
            if (strcmp(arg, "--scale") == 0) {
                if (parsed < 1 || parsed > 4) {
                    fprintf(stderr,
                            "simlife_port: --scale needs 1-4\n");
                    return false;
                }
                options->window_scale = (int)parsed;
            } else {
                if (parsed < 0 || parsed > 100) {
                    fprintf(stderr,
                            "simlife_port: --volume needs 0-100\n");
                    return false;
                }
                options->volume_percent = (int)parsed;
            }
        } else if (strcmp(arg, "--save-original-windows") == 0) {
            options->save_original_windows = true;
        } else if (strcmp(arg, "--save-pollen-bug") == 0) {
            options->save_pollen_bug = true;
        } else if (strcmp(arg, "--frames") == 0 ||
                   strcmp(arg, "--seed") == 0 ||
                   strcmp(arg, "--ticks") == 0 ||
                   strcmp(arg, "--save-after-ticks") == 0) {
            const char *value = need_value(argc, argv, &i, arg);
            long parsed = 0;
            if (value == NULL || !parse_long(value, &parsed) ||
                parsed < 0) {
                fprintf(stderr,
                        "simlife_port: %s needs a non-negative "
                        "integer\n",
                        arg);
                return false;
            }
            if (strcmp(arg, "--frames") == 0) {
                options->frames = parsed;
            } else if (strcmp(arg, "--ticks") == 0) {
                options->ticks = parsed;
            } else if (strcmp(arg, "--save-after-ticks") == 0) {
                options->save_after_ticks = parsed;
            } else {
                options->seed = parsed;
            }
        } else if (strcmp(arg, "--backend") == 0) {
            const char *value = need_value(argc, argv, &i, "--backend");
            if (value == NULL) return false;
            if (strcmp(value, "headless") == 0) {
                options->backend = PlatformBackend_Headless;
            } else if (strcmp(value, "sdl") == 0) {
                options->backend = PlatformBackend_Sdl;
            } else if (strcmp(value, "win32") == 0) {
                options->backend = PlatformBackend_Win32;
            } else {
                fprintf(stderr,
                        "simlife_port: unknown backend '%s' "
                        "(headless|sdl|win32)\n",
                        value);
                return false;
            }
            options->backend_chosen = true;
        } else if (arg[0] != '-' && sl_string_empty(&options->data_path)) {
            /* Drag-and-drop / bare path = --data. */
            sl_string_assign(&options->data_path, arg);
        } else {
            fprintf(stderr, "simlife_port: unknown option '%s'\n", arg);
            return false;
        }
    }
    return true;
}

static bool read_file_bytes(const char *path, SlBytes *out) {
    return sl_read_file(path, out);
}

/* Save via World_save_lif (session 9): the base is the loaded
 * .LIF retained in the World, species records come from the
 * live model (autospeciated species appended, deleted erased)
 * and proto-inner spans are included, so an autospeciated
 * world round-trips.  The session-7 manual view re-parsed the
 * base file and left proto-inner spans empty, losing exactly
 * that.  Seed policy mirrors the original (_GetQRandSeed);
 * the two original save defects stay opt-in CLI flags. */
static bool save_world_lif(World *world, const CliOptions *options,
                           SlString *error) {
    LifSaveOptions save_options;
    SlBytes out;
    bool ok = false;
    LifSaveOptions_init(&save_options);
    sl_bytes_init(&out);
    save_options.original_windows = options->save_original_windows;
    save_options.emulate_windows_pollen_bug =
        options->save_pollen_bug;
    if (!World_save_lif(world, &out, &save_options, error))
        goto done;
    {
        /* Hunt 5 + item 7: temp+rename; a short write must
         * not corrupt an existing save, and the error names
         * the OS reason (disk full vs permission). */
        if (!sl_write_file_atomic_err(
                sl_string_cstr(&options->save_path), out.data,
                out.size, error))
            goto done;
    }
    printf("simlife_port: saved %s (%zu bytes, checksum=%016llx)\n",
           sl_string_cstr(&options->save_path), out.size,
           (unsigned long long)World_checksum(world));
    ok = true;
done:
    sl_bytes_free(&out);
    LifSaveOptions_free(&save_options);
    return ok;
}

/* WINGALF record access for the main loop (session 8): menu bars
 * (type 6, indices 0/1/2), songs (type 20), SFX (type 51 snd
 * preferred over type 5 DPCM when both exist for an index, as on
 * the supplied disc -- the two driver branches).  Record layout
 * as validated in tests/expansion_test.cpp: NDX u32 count at 0,
 * 8-byte entries at 20 (u32 offset, u16 index, u8 type), DAT
 * payload at 14+offset+10 with u16 size at +6. */
typedef struct {
    int index, type;
    SlBytes payload;
} WingalfRecord;
typedef struct {
    WingalfRecord *data;
    size_t size, cap;
} WingalfRecordVec;
typedef struct {
    SlString *data;
    size_t size, cap;
} WingalfDirVec;

static void wingalf_records_free(WingalfRecordVec *records) {
    for (size_t i = 0; i < records->size; ++i)
        sl_bytes_free(&records->data[i].payload);
    SL_VEC_FREE(*records);
}

static void wingalf_dirs_free(WingalfDirVec *dirs) {
    for (size_t i = 0; i < dirs->size; ++i)
        sl_string_free(&dirs->data[i]);
    SL_VEC_FREE(*dirs);
}

/* Parent directory: sl_parent_dir in c_util.h (splits on the
 * last '/' or '\'; RC1 fix for Windows --data paths). */

static void wingalf_dir_push(WingalfDirVec *dirs, const char *path) {
    SlString dir;
    sl_string_init(&dir);
    sl_string_assign(&dir, path);
    SL_VEC_PUSH(*dirs, dir);
}

static void wingalf_dirs(const CliOptions *options, const World *world,
                         WingalfDirVec *dirs) {
    if (!sl_string_empty(&options->data_path)) {
        SlString simlife_dir, root;
        sl_string_init(&root);
        if (sl_find_game_root(sl_string_cstr(&options->data_path),
                              &root))
            SL_VEC_PUSH(*dirs, root);
        else
            sl_string_free(&root);
        wingalf_dir_push(dirs, sl_string_cstr(&options->data_path));
        sl_string_init(&simlife_dir);
        sl_join_ci(sl_string_cstr(&options->data_path),
                   "SIMLIFE", &simlife_dir);
        SL_VEC_PUSH(*dirs, simlife_dir);
    }
    if (!sl_string_empty(&world->source_path)) {
        SlString parent, grandparent;
        sl_string_init(&parent);
        sl_string_init(&grandparent);
        sl_parent_dir(sl_string_cstr(&world->source_path), &parent);
        sl_parent_dir(sl_string_cstr(&parent), &grandparent);
        SL_VEC_PUSH(*dirs, grandparent);
        SL_VEC_PUSH(*dirs, parent);
    }
}

static uint32_t wingalf_u32(const SlBytes *b, size_t o) {
    return (uint32_t)b->data[o] | ((uint32_t)b->data[o + 1] << 8) |
           ((uint32_t)b->data[o + 2] << 16) |
           ((uint32_t)b->data[o + 3] << 24);
}

/* Read dir + "/WINGALF.DAT" / ".NDX" into initialised dat/ndx.
 * False (both left valid) when either is missing. */
static bool read_wingalf_pair(const char *dir, SlBytes *dat,
                              SlBytes *ndx) {
    SlString dat_path, ndx_path;
    bool ok;
    sl_string_init(&dat_path);
    sl_string_init(&ndx_path);
    sl_join_ci(dir, "WINGALF.DAT", &dat_path);
    sl_join_ci(dir, "WINGALF.NDX", &ndx_path);
    ok = read_file_bytes(sl_string_cstr(&dat_path), dat) &&
         read_file_bytes(sl_string_cstr(&ndx_path), ndx);
    sl_string_free(&dat_path);
    sl_string_free(&ndx_path);
    return ok;
}

static void load_wingalf_records(const CliOptions *options,
                                 const World *world,
                                 WingalfRecordVec *out) {
    WingalfDirVec dirs;
    SL_VEC_INIT(dirs);
    wingalf_dirs(options, world, &dirs);
    for (size_t d = 0; d < dirs.size; ++d) {
        SlBytes dat, ndx;
        sl_bytes_init(&dat);
        sl_bytes_init(&ndx);
        if (!read_wingalf_pair(sl_string_cstr(&dirs.data[d]), &dat,
                               &ndx)) {
            sl_bytes_free(&dat);
            sl_bytes_free(&ndx);
            continue;
        }
        if (dat.size < 14 || ndx.size < 20) {
            sl_bytes_free(&dat);
            sl_bytes_free(&ndx);
            break;  /* the C++ returned {} here, not continue */
        }
        const uint32_t count = wingalf_u32(&ndx, 0);
        for (uint32_t i = 0; i < count; ++i) {
            const size_t e = 20 + (size_t)i * 8;
            if (e + 8 > ndx.size) break;
            const uint32_t off = wingalf_u32(&ndx, e);
            WingalfRecord rec;
            rec.index = ndx.data[e + 4] | (ndx.data[e + 5] << 8);
            rec.type = ndx.data[e + 6];
            sl_bytes_init(&rec.payload);
            if ((uint64_t)off + 24 > dat.size) continue;
            const size_t pos = 14 + off;
            if (pos + 10 > dat.size) continue;
            const size_t size =
                dat.data[pos + 6] | (dat.data[pos + 7] << 8);
            if (pos + 10 + size > dat.size) continue;
            sl_bytes_append(&rec.payload, dat.data + pos + 10, size);
            SL_VEC_PUSH(*out, rec);
        }
        sl_bytes_free(&dat);
        sl_bytes_free(&ndx);
        break;
    }
    wingalf_dirs_free(&dirs);
}


/* Session 30 item 1: register the reconstructed fallback
 * objects for the build dialogs when the user's WINGALF
 * window definition is absent, so the fallback draw is
 * clickable through the real input path. */
static void main_register_fallback_objects(
    GameInputHandler *handler, const WingalfWindows *windows) {
    const MainPanel panels[2] = {MainPanel_WorldDesign,
                                 MainPanel_WorldOptions};
    for (int pi = 0; pi < 2; ++pi) {
        const MainPanel panel = panels[pi];
        if (windows &&
            WingalfWindows_find(
                windows, (int)MainPanel_window_kind(panel)))
            continue;
        for (int i = 0;; ++i) {
            RectI r;
            const int id = MainLoop_fallback_object(panel, i, &r);
            if (id < 0) break;
            UiObject u;
            UiObject_init(&u);
            u.id = id;
            u.kind = MainPanel_window_kind(panel);
            u.rect.left = (int16_t)r.left;
            u.rect.top = (int16_t)r.top;
            u.rect.right = (int16_t)(r.right + 1);
            u.rect.bottom = (int16_t)(r.bottom + 1);
            u.flags24 = kObjVisible | kObjSelectable;
            u.visible = true;
            GameInputHandler_add_object(handler, &u);
        }
    }
}
/* Locate WINGALF.DAT/.NDX next to the loaded data (same search
 * shape as load_world), register its window objects, and retain
 * the window definitions + archive + draw context for panel
 * drawing (session 10).  windows/archive/ctx must be initialised
 * by the caller and freed by the caller (ctx first).  Returns
 * the registered object count, 0 when no WINGALF was found. */
static size_t load_wingalf_ui(const CliOptions *options,
                              const World *world,
                              GameInputHandler *handler,
                              WingalfWindows *windows,
                              WingalfArchive *archive,
                              DrawContext *ctx, TileSet *tiles,
                              bool keep_tiles) {
    WingalfDirVec dirs;
    size_t result = 0;
    SL_VEC_INIT(dirs);
    wingalf_dirs(options, world, &dirs);
    for (size_t d = 0; d < dirs.size; ++d) {
        SlBytes dat, ndx;
        SlString error;
        sl_bytes_init(&dat);
        sl_bytes_init(&ndx);
        if (!read_wingalf_pair(sl_string_cstr(&dirs.data[d]), &dat,
                               &ndx)) {
            sl_bytes_free(&dat);
            sl_bytes_free(&ndx);
            continue;
        }
        sl_string_init(&error);
        /* Archive first (it steals dat); window definitions parse
         * from the archive's retained copy, as in ui8_test. */
        if (!parse_wingalf_archive(
                &dat, sl_const_byte_span(ndx.data, ndx.size), archive,
                &error) ||
            !parse_wingalf_windows(
                sl_const_byte_span(archive->dat.data,
                                   archive->dat.size),
                sl_const_byte_span(ndx.data, ndx.size), windows,
                &error)) {
            fprintf(stderr, "simlife_port: WINGALF parse failed: %s\n",
                    sl_string_cstr(&error));
            sl_string_free(&error);
            sl_bytes_free(&dat); /* stolen/empty; safe */
            sl_bytes_free(&ndx);
            break;
        }
        recalc_windows(windows, false);
        size_t registered = 0;
        for (size_t w = 0; w < windows->windows.size; ++w)
            registered += register_window_objects(
                handler, &windows->windows.data[w], false);
        ctx->archive = archive;
        /* Session 10: real species tiles.  Bank from WINGALF
         * type-9 records, then live species icons (colour flag
         * from the loaded .LIF header, 0 on shipped data).
         * Session 13: skipped when main already loaded tiles
         * before ticks and read the World bank back, so
         * autospeciate/icon edits are not overwritten. */
        if (!keep_tiles) {
            SlString tile_error;
            const uint8_t color_flag =
                world->has_lif_base
                    ? world->lif_base.header.color_flag : 0;
            size_t slot;
            sl_string_init(&tile_error);
            if (!tile_set_load_wingalf(tiles, archive, &tile_error))
                fprintf(stderr, "simlife_port: tile bank: %s\n",
                        sl_string_cstr(&tile_error));
            sl_string_free(&tile_error);
            tile_set_clear_species(tiles);
            for (slot = 0; slot < world->animal_records.size &&
                           slot < TILE_SET_SPECIES_SLOTS; ++slot)
                tile_set_load_species_record(
                    tiles, &world->animal_records.data[slot],
                    (int)slot, color_flag);
            for (slot = 0; slot < world->plant_records.size &&
                           slot < TILE_SET_SPECIES_SLOTS; ++slot)
                tile_set_load_species_record(
                    tiles, &world->plant_records.data[slot],
                    (int)slot, color_flag);
        }
        parse_win_colors(archive, true, &ctx->colors);
        load_ui_fonts(sl_string_cstr(&dirs.data[d]), &ctx->fonts);
        printf("simlife_port: WINGALF %zu windows, %zu objects, "
               "%zu registered\n",
               windows->windows.size,
               WingalfWindows_object_count(windows), registered);
        result = registered;
        sl_string_free(&error);
        sl_bytes_free(&dat);
        sl_bytes_free(&ndx);
        break;
    }
    wingalf_dirs_free(&dirs);
    return result;
}


/* ---- Session 13: Data Log / config / tile sync --------------------
 * Data Log (dump.h, notes/session12_dump.md): main loads the
 * WINGALF type-4 tables 2501/2502 from the user's archive,
 * owns DumpTables + FILE, writes NOTE started + paused/
 * in-progress + LEGN legend on open and NOTE closed on close,
 * and publishes on/file/options into World so the daily dump
 * path fires during ticks.  Gap (dump slice, parallel):
 * DailyWorldIO.data_log_options is still the 16-bit word with
 * the reconstructed writer's gates (0x08/0x10/...), so main
 * sets 0xffff -- every gate in both the old and the recovered
 * DUMP_OPT_* numbering passes except GENE (0x10000, does not
 * fit the field); daily DATA/YEAR lines therefore still come
 * from daily.c's reconstructed writer until that slice wires
 * dump_species_data + the 24-bit options + tables through
 * DailyWorldIO.  NOTE/legend here are the recovered format. */
typedef struct {
    DumpTables tables;
    DumpStringTable history_texts; /* WINGALF type-4 id 1000 */
    bool history_loaded;
    bool tables_loaded;
    DumpLog log;
    FILE *file; /* owned; world.data_log_file borrows it */
    SlString path;
    bool open;
    uint64_t opens, closes, notes, legend_lines;
} DataLogState;
static void DataLogState_init(DataLogState *self) {
    memset(self, 0, sizeof *self);
    DumpTables_init(&self->tables);
    DumpStringTable_init(&self->history_texts);
    DumpLog_init(&self->log);
    sl_string_init(&self->path);
}
static void DataLogState_free(DataLogState *self) {
    if (self->file) fclose(self->file);
    self->file = NULL;
    self->open = false;
    DumpTables_free(&self->tables);
    DumpStringTable_free(&self->history_texts);
    sl_string_free(&self->path);
}
static const WingalfRecord *find_wingalf_record(
    const WingalfRecordVec *records, int type, int index) {
    for (size_t i = 0; i < records->size; ++i)
        if (records->data[i].type == type &&
            records->data[i].index == index)
            return &records->data[i];
    return NULL;
}
/* Session 28 item 4: WINGALF payload provider for
 * World_load_scenario / World_load_gdefs. */
static bool main_wingalf_provider(void *ctx, int type, int index,
                                  SlConstByteSpan *out) {
    const WingalfRecord *rec = find_wingalf_record(
        (const WingalfRecordVec *)ctx, type, index);
    if (!rec) return false;
    *out = sl_const_byte_span(rec->payload.data, rec->payload.size);
    return true;
}
static bool load_dump_tables(const WingalfRecordVec *records,
                             DataLogState *state) {
    const WingalfRecord *tags = find_wingalf_record(
        records, DUMP_WINGALF_TYPE, DUMP_TAGS_WINGALF_ID);
    const WingalfRecord *formats = find_wingalf_record(
        records, DUMP_WINGALF_TYPE, DUMP_FORMATS_WINGALF_ID);
    if (!tags || !formats) return false;
    const WingalfRecord *history = find_wingalf_record(
        records, DUMP_WINGALF_TYPE, 1000);
    if (history)
        state->history_loaded = dump_string_table_parse(
            sl_const_byte_span(history->payload.data,
                               history->payload.size),
            &state->history_texts);
    state->tables_loaded = dump_tables_parse(
        sl_const_byte_span(tags->payload.data, tags->payload.size),
        sl_const_byte_span(formats->payload.data,
                           formats->payload.size),
        &state->tables);
    return state->tables_loaded;
}
static void data_log_sync_time(DataLogState *state,
                               const World *world) {
    state->log.year = world->state.gYear;
    state->log.day = world->state.gDay;
    state->log.time_of_day = world->state.gTimeOfDay;
}
static int data_log_note(DataLogState *state, World *world, int note) {
    time_t now = time(NULL);
    const char *text = ctime(&now);
    data_log_sync_time(state, world);
    const int rc = dump_log_note(&state->log, note,
                                 text ? text : "");
    if (rc == 1) ++state->notes;
    return rc;
}
static bool data_log_open(DataLogState *state, World *world,
                          const char *path, bool append,
                          int sim_speed, uint32_t options) {
    if (state->open || !state->tables_loaded || !path || !*path)
        return false;
    FILE *file = sl_fopen(path, append ? "ab" : "wb");
    if (!file) {
        fprintf(stderr,
                "simlife_port: cannot open data log '%s': %s\n",
                path, strerror(errno));
        return false;
    }
    setvbuf(file, NULL, _IONBF, 0); /* hunt 5: surface write
                                       * errors now, not at an
                                       * unchecked fclose */
    state->file = file;
    sl_string_assign(&state->path, path);
    DumpLog_init(&state->log);
    state->log.out = file;
    state->log.on = true;
    state->log.options = options ? options : DUMP_OPT_ALL;
    state->log.tables = &state->tables;
    state->open = true;
    ++state->opens;
    /* Publish into World before NOTE/legend so a tick racing
     * the open already sees the log (single-threaded here). */
    world->data_log_on = true;
    world->data_log_file = file;
    world->data_log_options =
        options ? options : DUMP_OPT_ALL;
    world->dump_tables = &state->tables;
    world->dump_history_texts =
        state->history_loaded ? &state->history_texts : NULL;
    const int note1 = data_log_note(state, world, 1);
    const int note2 =
        data_log_note(state, world, sim_speed == 0 ? 2 : 4);
    if (note1 < 0 || note2 < 0) {
        fprintf(stderr,
                "simlife_port: cannot write data log '%s': %s\n",
                path,
                state->log.write_errno
                    ? strerror(state->log.write_errno)
                    : strerror(errno));
        fclose(file);
        state->file = NULL;
        state->open = false;
        state->log.on = false;
        state->log.out = NULL;
        world->data_log_on = false;
        world->data_log_file = NULL;
        return false;
    }
    const uint8_t *zoo[32], *leaf[32];
    for (int i = 0; i < 32; ++i) {
        zoo[i] = (size_t)i < world->zoo_protos.size
                     ? world->zoo_protos.data[i].bytes : NULL;
        leaf[i] = (size_t)i < world->leaf_protos.size
                      ? world->leaf_protos.data[i].bytes : NULL;
    }
    data_log_sync_time(state, world);
    const int legend = dump_species_legend(&state->log, zoo, leaf);
    if (legend > 0) state->legend_lines += (uint64_t)legend;
    if (legend < 0 || fflush(file) != 0) {
        fprintf(stderr,
                "simlife_port: cannot write data log '%s': %s\n",
                path,
                state->log.write_errno
                    ? strerror(state->log.write_errno)
                    : strerror(errno));
        fclose(file);
        state->file = NULL;
        state->open = false;
        state->log.on = false;
        state->log.out = NULL;
        world->data_log_on = false;
        world->data_log_file = NULL;
        return false;
    }
    printf("simlife_port: data log %s opened (%s, %d legend lines)\n",
           path, append ? "append" : "recreate",
           legend > 0 ? legend : 0);
    return true;
}
static bool data_log_close(DataLogState *state, World *world) {
    bool ok;
    int err;
    if (!state->open) return true;
    /* Item 7: the daily writers shut the log down on a write
     * error (world->data_log_on cleared, or the latched
     * flag); that mid-run loss must fail the close instead
     * of being forgiven by a successful final note. */
    ok = world->data_log_on && !state->log.write_failed;
    err = state->log.write_errno;
    if (ok) ok = data_log_note(state, world, 0) >= 0; /* closed */
    if (!ok && err == 0) err = state->log.write_errno;
    if (fclose(state->file) != 0) {
        if (err == 0) err = errno;
        ok = false;
    }
    if (!ok)
        fprintf(stderr,
                "simlife_port: failed writing data log '%s'%s%s\n",
                sl_string_cstr(&state->path), err ? ": " : "",
                err ? strerror(err) : "");
    state->file = NULL;
    state->open = false;
    state->log.on = false;
    state->log.out = NULL;
    ++state->closes;
    world->data_log_on = false;
    world->data_log_file = NULL;
    world->dump_tables = NULL;
    world->dump_history_texts = NULL;
    printf("simlife_port: data log %s closed\n",
           sl_string_cstr(&state->path));
    return ok;
}

/* Read a whole text file into an initialised SlString. */
static bool read_text_file(const char *path, SlString *out) {
    SlBytes bytes;
    sl_bytes_init(&bytes);
    if (!read_file_bytes(path, &bytes) || bytes.size > (1u << 20)) {
        sl_bytes_free(&bytes);
        return false;
    }
    if (bytes.size == 0)
        sl_string_assign(out, "");
    else
        sl_string_assign_n(out, (const char *)bytes.data,
                           bytes.size);
    sl_bytes_free(&bytes);
    return true;
}
/* SIMLIFEW.CFG + profile (sound_main.h parsers; session12_sound
 * §6.5): CFG beside the data, profile from --profile or a
 * SIMLIFE.INI beside the data when present (port storage
 * decision: no WIN.INI exists on Linux/Win11; write-back only
 * to an explicit --profile path, never into the data dir).
 * Defaults are SoundMainConfig_init (music 0, animal 0,
 * other 1); profile keys override.  CFG Sound Mode is parsed
 * and reported only -- mode-0 gating is a labelled hypothesis
 * (cfg_sound_mode_gates stays false). */
static void read_sound_config(const CliOptions *options,
                              const World *world,
                              SoundMainConfig *config,
                              bool *cfg_found, int *profile_keys) {
    WingalfDirVec dirs;
    *cfg_found = false;
    *profile_keys = 0;
    SL_VEC_INIT(dirs);
    wingalf_dirs(options, world, &dirs);
    for (size_t d = 0; d < dirs.size && !*cfg_found; ++d) {
        SlString path, text;
        sl_string_init(&path);
        sl_string_init(&text);
        sl_join_ci(sl_string_cstr(&dirs.data[d]),
                   "SIMLIFEW.CFG", &path);
        if (read_text_file(sl_string_cstr(&path), &text))
            *cfg_found = sound_main_config_parse_cfg(
                config, sl_string_cstr(&text));
        sl_string_free(&path);
        sl_string_free(&text);
    }
    if (!sl_string_empty(&options->profile_path)) {
        SlString text;
        sl_string_init(&text);
        if (read_text_file(sl_string_cstr(&options->profile_path),
                           &text))
            *profile_keys = sound_main_config_parse_profile(
                config, sl_string_cstr(&text));
        sl_string_free(&text);
    } else {
        for (size_t d = 0; d < dirs.size && *profile_keys == 0;
             ++d) {
            SlString path, text;
            sl_string_init(&path);
            sl_string_init(&text);
            sl_join_ci(sl_string_cstr(&dirs.data[d]),
                       "SIMLIFE.INI", &path);
            if (read_text_file(sl_string_cstr(&path), &text))
                *profile_keys = sound_main_config_parse_profile(
                    config, sl_string_cstr(&text));
            sl_string_free(&path);
            sl_string_free(&text);
        }
    }
    wingalf_dirs_free(&dirs);
}
static void apply_sound_config(const SoundMainConfig *config,
                               SimState *sim) {
    sim->gMusicOn = config->music_on ? 1 : 0;
    sim->gAnimalSoundOn = config->animal_sound_on ? 1 : 0;
    sim->gSoundOn = config->other_sound_on ? 1 : 0;
}

/* Early tile load (before ticks): archive parse only for the
 * tile bank + live species icons, so the bank can be supplied
 * to World before autospeciate/initialize run.  The later
 * load_wingalf_ui re-parses for windows/draw context and is
 * told to keep these tiles. */
static bool load_tiles_early(const CliOptions *options,
                             const World *world, TileSet *tiles) {
    WingalfDirVec dirs;
    bool ok = false;
    SL_VEC_INIT(dirs);
    wingalf_dirs(options, world, &dirs);
    for (size_t d = 0; d < dirs.size && !ok; ++d) {
        SlBytes dat, ndx;
        WingalfArchive archive;
        SlString error;
        sl_bytes_init(&dat);
        sl_bytes_init(&ndx);
        WingalfArchive_init(&archive);
        sl_string_init(&error);
        if (read_wingalf_pair(sl_string_cstr(&dirs.data[d]), &dat,
                              &ndx) &&
            parse_wingalf_archive(
                &dat, sl_const_byte_span(ndx.data, ndx.size),
                &archive, &error) &&
            tile_set_load_wingalf(tiles, &archive, &error)) {
            const uint8_t color_flag =
                world->has_lif_base
                    ? world->lif_base.header.color_flag : 0;
            tile_set_clear_species(tiles);
            for (size_t slot = 0;
                 slot < world->animal_records.size &&
                 slot < TILE_SET_SPECIES_SLOTS; ++slot)
                tile_set_load_species_record(
                    tiles, &world->animal_records.data[slot],
                    (int)slot, color_flag);
            for (size_t slot = 0;
                 slot < world->plant_records.size &&
                 slot < TILE_SET_SPECIES_SLOTS; ++slot)
                tile_set_load_species_record(
                    tiles, &world->plant_records.data[slot],
                    (int)slot, color_flag);
            ok = TileSet_loaded(tiles);
        }
        sl_string_free(&error);
        WingalfArchive_free(&archive);
        sl_bytes_free(&dat);
        sl_bytes_free(&ndx);
    }
    wingalf_dirs_free(&dirs);
    return ok;
}

/* Hook context (was the lambdas' captures in run()). */
typedef struct {
    World *world;
    CliOptions *options;
    bool have_world;
    bool *input_quit;
    const WingalfRecordVec *wingalf_records;
    /* Session 13 adoption state (set as run() builds it). */
    MainLoop *loop;
    TileSet *tile_set;
    DataLogState *data_log;
    PresentationConsumer *presentation;
    int sim_speed; /* last known, for data-log NOTE on toggle */
    GameInputHandler *input;
    int pending_picker_mode; /* session 31: picker mode awaiting
     * the save prompt; cleared on open, never a latch */
    uint64_t tile_supplies, tile_readbacks, tile_readback_changes;
} MainRunContext;
static void sync_panel_data(MainLoop *loop, World *world);

/* Tile bank supply/read-back (session 13 task a). */
/* Item 6: the 128 KB tile bank was copied and FNV-checksummed
 * twice on every timer frame (readback) and copied on every
 * supply, ~0.6 ms/frame for a bank that almost never changes.
 * A memcmp (~0.003 ms) now gates both copies; state and the
 * supplies/readbacks/changes counters are identical. */
static bool main_tile_bank_in_sync(MainRunContext *ctx) {
    return ctx->world->species_tile_bank_tiles ==
               TILE_SET_BANK_TILES &&
           ctx->world->species_tile_bank.size ==
               TILE_SET_BANK_BYTES &&
           TileSet_loaded(ctx->tile_set) &&
           memcmp(ctx->world->species_tile_bank.data,
                  ctx->tile_set->tiles.data, TILE_SET_BANK_BYTES) == 0;
}
static bool main_supply_tile_bank(MainRunContext *ctx) {
    if (!ctx->have_world || !ctx->tile_set ||
        !TileSet_loaded(ctx->tile_set))
        return false;
    if (!main_tile_bank_in_sync(ctx) &&
        !World_set_species_tile_bank(
            ctx->world, ctx->tile_set->tiles.data,
            TILE_SET_BANK_TILES))
        return false;
    ++ctx->tile_supplies;
    return true;
}
static bool main_readback_tile_bank(MainRunContext *ctx) {
    if (!ctx->have_world || !ctx->tile_set) return false;
    if (main_tile_bank_in_sync(ctx)) {
        ctx->tile_set->bank_loaded = true;
        ++ctx->tile_readbacks;
        return true;
    }
    if (!TileSet_loaded(ctx->tile_set)) tile_set_clear(ctx->tile_set);
    /* Change detection without the FNV pair: the copy changes
     * the TileSet iff it was not already byte-equal (checked
     * above), or was not loaded at all. */
    if (!World_read_species_tile_bank(ctx->world,
                                      ctx->tile_set->tiles.data,
                                      TILE_SET_BANK_TILES))
        return false;
    ctx->tile_set->bank_loaded = true;
    ++ctx->tile_readbacks;
    ++ctx->tile_readback_changes;
    return true;
}

/* SpeciesLab editing producer hooks (session 15): resolve the
 * live proto/inner for the panel selection; after an edit,
 * supply the tile bank back to the World so the world (and
 * save) reflects canvas/icon edits before the next read-back
 * would overwrite the TileSet.  Proto edits land directly in
 * the World's proto bytes. */
static bool main_lab_resolve_species(void *vctx, bool plant_mode,
                                     int species_index,
                                     uint8_t **proto,
                                     uint8_t **inner) {
    MainRunContext *ctx = (MainRunContext *)vctx;
    *proto = NULL;
    *inner = NULL;
    if (!ctx->have_world || species_index < 0 || species_index > 31)
        return false;
    World *world = ctx->world;
    if (plant_mode) {
        if ((size_t)species_index >= world->leaf_protos.size)
            return false;
        *proto = world->leaf_protos.data[species_index].bytes;
        if (world->leaf_proto_inner.size >=
            (size_t)(species_index + 1) * 58)
            *inner = world->leaf_proto_inner.data +
                     (size_t)species_index * 58;
    } else {
        if ((size_t)species_index >= world->zoo_protos.size)
            return false;
        *proto = world->zoo_protos.data[species_index].bytes;
        if (world->zoo_proto_inner.size >=
            (size_t)(species_index + 1) * 58)
            *inner = world->zoo_proto_inner.data +
                     (size_t)species_index * 58;
    }
    return true;
}
static void main_lab_edited(void *vctx) {
    main_supply_tile_bank((MainRunContext *)vctx);
}
/* Session 23 item 5: SpeciesLab pop<->proto and BioLab
 * create/copy hooks onto the World operations.  Tile bank is
 * supplied first so icon/common-colour writes land in the
 * World bank; edited read-back happens in MainLoop. */
static bool main_lab_pop_to_proto(void *vctx, bool plant_mode,
                                  int species_index) {
    MainRunContext *ctx = (MainRunContext *)vctx;
    if (!ctx->have_world) return false;
    if (ctx->loop) MainLoop_lab_flush_gauges(ctx->loop);
    main_supply_tile_bank(ctx);
    const bool ok = World_population_to_prototype(
        ctx->world, !plant_mode, (int16_t)species_index);
    if (ok) main_readback_tile_bank(ctx);
    return ok;
}
static bool main_lab_proto_to_pop(void *vctx, bool plant_mode,
                                  int species_index) {
    MainRunContext *ctx = (MainRunContext *)vctx;
    if (!ctx->have_world) return false;
    if (ctx->loop) MainLoop_lab_flush_gauges(ctx->loop);
    main_supply_tile_bank(ctx);
    const bool ok = World_prototype_to_population(
        ctx->world, !plant_mode, (int16_t)species_index);
    if (ok) main_readback_tile_bank(ctx);
    return ok;
}
static bool main_lab_biolab_create(void *vctx, bool plant_mode) {
    MainRunContext *ctx = (MainRunContext *)vctx;
    if (!ctx->have_world) return false;
    main_supply_tile_bank(ctx);
    const bool ok = World_create_species(ctx->world, !plant_mode);
    /* Session 28 item 5: read the bank back, or the next save
     * supply overwrites the new species' blank icon slot with
     * the TileSet's stale slot. */
    if (ok) main_readback_tile_bank(ctx);
    return ok;
}
static bool main_lab_biolab_copy(void *vctx, bool plant_mode,
                                 int species_index) {
    MainRunContext *ctx = (MainRunContext *)vctx;
    if (!ctx->have_world) return false;
    main_supply_tile_bank(ctx);
    const bool ok = World_copy_species(ctx->world, !plant_mode,
                                       (int16_t)species_index);
    if (ok) main_readback_tile_bank(ctx);
    return ok;
}
static bool main_lab_biolab_action(void *vctx, int action,
                                   bool plant_mode,
                                   int species_index);
static void main_install_lab_hooks(MainRunContext *ctx) {
    if (!ctx->loop) return;
    MainLoopSpeciesLabHooks hooks;
    MainLoopSpeciesLabHooks_init(&hooks);
    hooks.tiles = ctx->tile_set;
    hooks.rng = ctx->have_world ? &ctx->world->rng : NULL;
    hooks.resolve_species = main_lab_resolve_species;
    hooks.population_to_prototype = main_lab_pop_to_proto;
    hooks.prototype_to_population = main_lab_proto_to_pop;
    hooks.biolab_create_species = main_lab_biolab_create;
    hooks.biolab_copy_species = main_lab_biolab_copy;
    hooks.biolab_action = main_lab_biolab_action;
    hooks.edited = main_lab_edited;
    hooks.ctx = ctx;
    MainLoop_set_species_lab_hooks(ctx->loop, &hooks);
}

/* Presentation consumer hooks (session 13 task b): daily codes
 * converted with the sound_main adapters, then the existing
 * MainLoop song/SFX APIs.  SoundMain embedding + exact SFX
 * gate are the sound slice's main_loop job; MainLoop's gate
 * is the both-off approximation until then (labelled). */
static void pres_hook_dialog(void *vctx, int code) {
    MainRunContext *ctx = (MainRunContext *)vctx;
    /* Session 15: real modal (_ShowDisasterDialog 5:0xada0);
     * gated by !iconic && gMessagesOn inside MainLoop. */
    const bool shown =
        ctx->loop && MainLoop_show_disaster_dialog(ctx->loop, code);
    printf("simlife_port: disaster dialog %d (%s)\n", code,
           shown ? "modal" : "suppressed");
}
static void pres_hook_news(void *vctx, int news, int event) {
    MainRunContext *ctx = (MainRunContext *)vctx;
    /* _DisasterOver 5:0xae54 modal news box. */
    const bool shown = ctx->loop && MainLoop_show_disaster_over_news(
                                        ctx->loop, news, event);
    printf("simlife_port: disaster over news %d event %d (%s)\n",
           news, event, shown ? "modal" : "suppressed");
}
static void pres_hook_song(void *vctx, int daily_code) {
    MainRunContext *ctx = (MainRunContext *)vctx;
    if (ctx->loop) MainLoop_daily_begin_song(ctx->loop, daily_code);
}
static void pres_hook_sound(void *vctx, int daily_code) {
    MainRunContext *ctx = (MainRunContext *)vctx;
    /* Daily codes 0..4; engine records use the same offset
     * (birth -5 -> 10001, kill -4 -> 10002). */
    const int id = 10006 + daily_code;
    if (ctx->loop && id >= 10000 && id <= 10010)
        MainLoop_play_sfx_id(ctx->loop, id, 0);
}
static void pres_hook_census(void *vctx, int window_id) {
    MainRunContext *ctx = (MainRunContext *)vctx;
    CensusWindowKind kind;
    if (ctx->loop && ctx->have_world &&
        MainPanel_census_kind(MainLoop_active_panel(ctx->loop),
                              &kind)) {
        sync_panel_data(ctx->loop, ctx->world);
        ctx->world->state.gRedrawCensus = 1;
    }
    printf("simlife_port: census window %d update\n", window_id);
}
static int main_consume_presentation(MainRunContext *ctx) {
    if (!ctx->have_world || !ctx->presentation) return 0;
    PresentationHooks hooks;
    PresentationHooks_init(&hooks);
    hooks.show_dialog.fn = pres_hook_dialog;
    hooks.show_dialog.ctx = ctx;
    hooks.show_news.fn = pres_hook_news;
    hooks.show_news.ctx = ctx;
    hooks.begin_song.fn = pres_hook_song;
    hooks.begin_song.ctx = ctx;
    hooks.play_sound.fn = pres_hook_sound;
    hooks.play_sound.ctx = ctx;
    hooks.census_update.fn = pres_hook_census;
    hooks.census_update.ctx = ctx;
    return presentation_consume(ctx->presentation,
                                &ctx->world->presentation, &hooks);
}
/* Publish real census-window state so daily census updates
 * fire only while a census panel is foreground. */
static void main_publish_census_open(MainRunContext *ctx) {
    if (!ctx->have_world) return;
    CensusWindowKind kind;
    ctx->world->presentation.census_windows_open =
        ctx->loop &&
        MainPanel_census_kind(MainLoop_active_panel(ctx->loop),
                              &kind);
}
/* Menu 0x870 Data Log toggle (dialog filename equivalent:
 * --data-log path, else SIMLIFE.DTL in the cwd (extension
 * recovered session 15: _AddFileExt type 5 -> "DTL"); reopening
 * appends, as the original append option bit does). */
static void picker_open_datalog(MainRunContext *ctx);
static void main_toggle_data_log(MainRunContext *ctx) {
    if (!ctx->have_world || !ctx->data_log) {
        printf("simlife_port: data log toggle (no world)\n");
        return;
    }
    if (ctx->data_log->open) {
        data_log_close(ctx->data_log, ctx->world);
    } else if (!ctx->data_log->tables_loaded) {
        printf("simlife_port: data log toggle (no WINGALF "
               "type-4 tables)\n");
    } else {
        /* Session 28 item 2: _gShowDataLogDLOG shows the
         * options dialog (template 100) instead of opening
         * SIMLIFE.DTL directly. */
        picker_open_datalog(ctx);
    }
}

/* Session 26: Populate/Build World effects (were counted-only).
 * Place clones an existing member record of the species (the
 * original placement body is unlifted; population increase is
 * real and visible), kill removes members, build scrambles
 * extinct species into the world.  Reconstructed, labelled. */
static void main_do_egg(MainRunContext *run_ctx, int ignored);
static void hook_dialog_action(void *ctx, int action, int a, int b) {
    MainRunContext *run_ctx = (MainRunContext *)ctx;
    if (!run_ctx->have_world) return;
    World *world = run_ctx->world;
    const bool plant = (b & 0x100) != 0;
    const int species = b & 0xff;
    const int placement = (b >> 16) & 0xff;
    const int grouping = (b >> 24) & 0xff;
    /* Session 28 item 5: supply the tile bank first (build
     * scramble/populate icon writes land in the World bank)
     * and read it back after, or the next save supply clobbers
     * them with the TileSet's stale slots. */
    main_supply_tile_bank(run_ctx);
    if (action == 7) {
        /* Fund choice a=1 prompt / 2,3,4 = 10/50/100%.
         * Empty world -> ptr71 regardless; else _DoEgg
         * then thank-you ptr 66+a (68/69/70). */
        if (world->state.gAnimalPopulation == 0 &&
            world->state.gPlantPopulation == 0) {
            if (run_ctx->loop)
                MainLoop_show_general_dialog_text(
                    run_ctx->loop, 1008, 71, 0x3eb,
                    MainModalPending_None);
        } else if (a >= 2 && a <= 4) {
            main_do_egg(run_ctx, a == 2 ? 3 : a == 3 ? 1 : 0);
            if (run_ctx->loop)
                MainLoop_show_general_dialog_text(
                    run_ctx->loop, 1008, 66 + a, 0x3eb,
                    MainModalPending_None);
        }
        return;
    }
    if (action >= 4 && action <= 6) {
        /* Session 61 Speciate: a = source | plant<<8,
         * b = target.  Member from panel hilite identity. */
        const bool splant = (a & 0x100) != 0;
        int out_target = -1;
        int32_t out_number = 0;
        const bool ok = run_ctx->loop && World_speciate_action(
            world, action - 4, splant, a & 0xff, b,
            run_ctx->loop->panel.hilite_number, &out_target,
            &out_number);
        printf("simlife_port: speciate action %d %s source %d "
               "target %d ok=%d\n",
               action - 4, splant ? "plant" : "animal",
               a & 0xff, b, ok ? 1 : 0);
        if (ok && run_ctx->loop) {
            run_ctx->loop->panel.hilite_species = out_target;
            run_ctx->loop->panel.hilite_number = out_number;
            if (action == 5) {
                run_ctx->loop->panel.bio.plant_mode = splant;
                run_ctx->loop->panel.bio.species_index =
                    out_target;
            }
        }
        main_readback_tile_bank(run_ctx);
        if (run_ctx->loop) sync_panel_data(run_ctx->loop, world);
        return;
    }
    if (action == 3) {
        /* Build: gauges/options/size already written to
         * SimState by the dialog; real _BuildAWorld terrain
         * regeneration (session 29 item 4).  Session 56:
         * commit the pending New World Name first, as the
         * original edit control's OK kept it. */
        if (run_ctx->loop &&
            run_ctx->loop->panel.world_name_seeded)
            sl_string_assign(
                &world->world_name,
                run_ctx->loop->panel.world_name_text);
        World_build_world(world, a);
        main_readback_tile_bank(run_ctx);
        if (run_ctx->loop) sync_panel_data(run_ctx->loop, world);
        printf("simlife_port: build world (size code %d, "
               "things %d, grid %dx%d, population %d)\n",
               a, world->state.gThingsToCreate, world->cols,
               world->rows, world->state.gWorldPopulation);
        return;
    }
    if (action == 1) {
        const int placed = World_populate_species(
            world, !plant, species, a,
            /* Session 56: unset placement means land (the
             * _InitSim default), not anywhere. */
            placement ? placement : 0x12, grouping ? grouping : 10);
        printf("simlife_port: populate placed %d of species %d\n",
               placed, species);
    } else if (action == 2) {
        const int killed =
            World_kill_species(world, !plant, species, a);
        printf("simlife_port: populate killed %d of species %d\n",
               killed, species);
    }
    main_readback_tile_bank(run_ctx);
    if (run_ctx->loop) sync_panel_data(run_ctx->loop, world);
}
static void hook_beep(void *ctx) {
    /* _QBeep is MessageBeep: a short platform beep, not the
     * plague sample gated by animal sound (session 31). */
    MainRunContext *run_ctx = (MainRunContext *)ctx;
    if (!run_ctx->loop) return;
    PcmBuffer pcm;
    PcmBuffer_init(&pcm);
    pcm.sample_rate = 22050;
    pcm.channels = 1;
    for (int i = 0; i < 2205; ++i) {
        int16_t v = (i / 28) % 2 ? 6000 : -6000; /* ~880 Hz */
        SL_VEC_PUSH(pcm.samples, v);
    }
    SoundMain_enqueue_sfx_pcm(&run_ctx->loop->sound, &pcm);
    PcmBuffer_free(&pcm);
}


/* Session 61: Carrot live input state, sampled at tick time
 * as the original polls _StillDown/GetCursorPos per animal. */
static int g_carrot_mouse_x, g_carrot_mouse_y;
static bool g_carrot_left_down, g_carrot_right_down;
static void main_publish_carrot(MainRunContext *run_ctx) {
    if (!run_ctx->have_world || !run_ctx->world || !run_ctx->loop)
        return;
    const bool keys = Win16_GetAsyncKeyState(0x2d) != 0 ||
                      Win16_GetAsyncKeyState(0x20) != 0 ||
                      Win16_GetAsyncKeyState(0x2e) != 0;
    const EditView *v = run_ctx->input
                            ? &run_ctx->input->edit_view : NULL;
    World_set_carrot_input(
        run_ctx->world,
        g_carrot_left_down || g_carrot_right_down || keys,
        shim_modifier_keys().control, g_carrot_mouse_x,
        g_carrot_mouse_y, v ? v->view_cell_x : 0,
        v ? v->view_cell_y : 0, v ? v->tile_origin_x : 0,
        v ? v->tile_origin_y : 0,
        run_ctx->loop->panel.bio.plant_mode,
        run_ctx->loop->panel.bio.species_index,
        run_ctx->loop->panel.hilite_valid,
        run_ctx->loop->panel.hilite_plant,
        run_ctx->loop->panel.hilite_species,
        run_ctx->loop->panel.hilite_number);
}
static void hook_tick_world(void *ctx, int ticks) {
    MainRunContext *run_ctx = (MainRunContext *)ctx;
    if (run_ctx->have_world) {
        main_publish_census_open(run_ctx);
        main_publish_carrot(run_ctx);
        World_run_ticks(run_ctx->world, ticks);
        main_readback_tile_bank(run_ctx);
        main_consume_presentation(run_ctx);
    }
}

/* Session 26 picker, extended session 28 item 2: Save As
 * filename editor (NE dialog 300: Name/File Name edits,
 * Make Backup? 0x6c, Windows Format? 0x12d), Data Log
 * options dialog (NE dialog 100 via DumpLogDialog), BioLab
 * species load/save file dialog (ORGOTS ANL/PNT/ZAN/ZPL).
 * Modes: 0 none 1 open 2 saveas 3 about 4 scenario
 * 5 overwrite-confirm 6 datalog 7 species-file. */
/* Session 30 item 5: one geometry table for picker draw
 * and hit-testing.  Before this the drawn labels and the
 * click rects disagreed (Never Mind drawn at x=286, hit
 * at x=320..395; overwrite "No" was any click anywhere;
 * About closed on any click).  Chrome is reconstructed
 * Win16-style (caption bar, bevelled buttons, checkbox
 * squares, listbox frame); the NE dialog templates give
 * control ids/order, not these pixels. */
enum {
    kPickerBoxX = 120, kPickerBoxY = 90,
    kPickerBoxW = 400, kPickerBoxH = 320,
    kPickerCancelX = 295, kPickerCancelW = 100,
    kPickerOkX = 405, kPickerOkW = 95,
    kPickerBtnY = 370, kPickerBtnH = 28,
    kPickerYesX = 190, kPickerNoX = 310,
    kPickerYesNoY = 260, kPickerYesNoW = 110,
    kPickerYesNoH = 40,
    kPickerCloseX = 340, kPickerCloseY = 308,
    kPickerCloseW = 110, kPickerCloseH = 30,
    kPickerListX = 148, kPickerListY = 188,
    kPickerListW = 324, kPickerRowH = 16
};
static int g_picker_mode;
static char g_picker_names[64][64];
static char g_picker_paths[64][1024];
static int g_picker_scenario[64]; /* -1 file, else scenario 0..7 */
static int g_picker_count;
static int g_picker_scroll;
static char g_picker_dir[1024];
static char g_picker_ext[8]; /* species-file extension filter */
/* Save As editor state (SAVEASDLGPROC 7:0x098e). */
static char g_saveas_name[128];
static bool g_saveas_backup;   /* control 0x6c, DGROUP 0x60de */
static bool g_saveas_windows;  /* control 0x12d, DGROUP 0x08c2 */
static char g_saveas_target[512];
/* Data Log dialog state (DATALOGDLGPROC 7:0x97d0). */
static DumpLogDialog g_datalog_dlg;
static uint32_t g_datalog_options = DUMP_OPT_ALL;
static bool g_datalog_need_name;
/* BioLab species file pending action. */
static int g_species_action; /* MainBioLabAction */
static bool g_species_plant;
static int g_species_sel;
static char g_species_name[128];
static int g_overwrite_return_mode = 2; /* editor to return to */
static bool g_overwrite_species;
/* Session 28 item 2 cursors: EXE bytes kept for RT_CURSOR
 * decode (bring-your-own-data; freed at exit via atexit-less
 * static, process-lifetime like the picker state). */
static SlBytes g_exe_bytes;
/* Session 29 item 5: HELIX0-2 iconic icon animation.  The
 * original cycles the three HELIX icons while iconic; the
 * port cycles them on the unfocused 340 ms timer while
 * minimized and restores SIMLIFE on restore. */
static uint8_t g_icon_rgba[32 * 32 * 4];
static uint8_t g_helix_rgba[3][32 * 32 * 4];
static bool g_icon_loaded;
static int g_helix_loaded; /* frames decoded, 0..3 */
static bool g_iconic;
static int g_helix_frame;
static uint64_t g_helix_next_ms;
static int g_cursor_applied = -2; /* -2 none, -1 help, else num */
static void main_apply_cursor(Platform *platform, int cursor_num,
                              bool help_mode) {
    const int want = help_mode ? -1 : cursor_num;
    if (want == g_cursor_applied) return;
    g_cursor_applied = want;
    if (want == 0 || want == 1) {
        Platform_set_system_cursor(platform, want);
        return;
    }
    const char *name = want == -1 ? "HELPCURSOR"
                                  : shim_cursor_name_for_num(want);
    int hot_x = 0, hot_y = 0;
    uint8_t and_mask[128], xor_mask[128];
    if (name && g_exe_bytes.data &&
        shim_cursor_from_ne(
            shim_byte_span(g_exe_bytes.data, g_exe_bytes.size),
            name, &hot_x, &hot_y, and_mask, xor_mask))
        Platform_set_cursor_image(platform, hot_x, hot_y,
                                  and_mask, xor_mask);
    else
        Platform_set_system_cursor(platform, 0);
}
static void picker_collect_cb(const char *name, bool is_dir,
                              void *ctx) {
    (void)ctx;
    if (is_dir || g_picker_count >= 64) return;
    if (!sl_name_has_ext_ci(name, g_picker_ext[0] ? g_picker_ext
                                                 : ".LIF"))
        return;
    g_picker_scenario[g_picker_count] = -1;
    snprintf(g_picker_names[g_picker_count],
             sizeof g_picker_names[0], "%s", name);
    if (!sl_path_join(g_picker_paths[g_picker_count],
                      sizeof g_picker_paths[0], g_picker_dir, name))
        snprintf(g_picker_paths[g_picker_count],
                 sizeof g_picker_paths[0], "%s", name);
    ++g_picker_count;
}
static char g_picker_subdirs[32][256];
static int g_picker_subdir_count;
static void picker_subdir_cb(const char *name, bool is_dir,
                             void *ctx) {
    (void)ctx;
    if (!is_dir || g_picker_subdir_count >= 32) return;
    if (name[0] == '.') return;
    snprintf(g_picker_subdirs[g_picker_subdir_count],
             sizeof g_picker_subdirs[0], "%s", name);
    ++g_picker_subdir_count;
}
static bool picker_collect_dir(const char *dir) {
    const int before = g_picker_count;
    snprintf(g_picker_dir, sizeof g_picker_dir, "%s", dir);
    sl_list_dir(dir, picker_collect_cb, NULL);
    /* Shipped ORGOTS keeps species in subfolders
     * (ANIMALS and FANCIFUL, .ANL files); descend one level. */
    g_picker_subdir_count = 0;
    sl_list_dir(dir, picker_subdir_cb, NULL);
    for (int i = 0; i < g_picker_subdir_count; ++i) {
        char sub[1024];
        if (!sl_path_join(sub, sizeof sub, dir,
                          g_picker_subdirs[i]))
            continue;
        snprintf(g_picker_dir, sizeof g_picker_dir, "%s", sub);
        sl_list_dir(sub, picker_collect_cb, NULL);
    }
    snprintf(g_picker_dir, sizeof g_picker_dir, "%s", dir);
    return g_picker_count > before;
}
static void picker_open(MainRunContext *run_ctx, int mode) {
    /* Open/New with a live world: save prompt first (session
     * 27; was: loaded over unsaved work).  The prompt's
     * continuation reopens the requested picker mode. */
    if ((mode == 1 || mode == 4) && run_ctx->have_world &&
        run_ctx->loop &&
        !MainLoop_save_prompt_proceeding(run_ctx->loop) &&
        !MainLoop_modal_open(run_ctx->loop)) {
        run_ctx->pending_picker_mode = mode;
        MainLoop_show_save_prompt(
            run_ctx->loop, MainModalPending_SavePromptNewScenario);
        return;
    }
    run_ctx->pending_picker_mode = 0;
    g_picker_mode = mode;
    g_picker_count = 0;
    g_picker_scroll = 0;
    g_picker_ext[0] = '\0';
    if (mode == 1 || mode == 4 || mode == 2) {
        const char *data =
            sl_string_cstr(&run_ctx->options->data_path);
        char games[1024];
        bool any = false;
        if (data[0] && sl_path_join(games, sizeof games, data,
                                    "GAMES"))
            any = picker_collect_dir(games);
        if (!any && data[0]) any = picker_collect_dir(data);
        if (!any) picker_collect_dir(".");
        if (mode == 4 && run_ctx->wingalf_records) {
            /* Session 28 item 4: New Game is the scenario
             * dialog (_SelectScenarioDialog): 8 scenarios
             * named by type-4 table 1019, ahead of the .LIF
             * list (the dialog's Load arm). */
            SlConstByteSpan payload;
            DumpStringTable names;
            DumpStringTable_init(&names);
            if (main_wingalf_provider(
                    (void *)run_ctx->wingalf_records, 4, 1019,
                    &payload) &&
                dump_string_table_parse(payload, &names)) {
                const int files = g_picker_count;
                const int keep = files < 56 ? files : 56;
                memmove(&g_picker_names[8], &g_picker_names[0],
                        (size_t)keep * sizeof g_picker_names[0]);
                memmove(&g_picker_paths[8], &g_picker_paths[0],
                        (size_t)keep * sizeof g_picker_paths[0]);
                memmove(&g_picker_scenario[8],
                        &g_picker_scenario[0],
                        (size_t)keep * sizeof g_picker_scenario[0]);
                for (int i = 0; i < 8; ++i) {
                    const char *nm =
                        dump_string_table_get(&names, (size_t)i);
                    snprintf(g_picker_names[i],
                             sizeof g_picker_names[i], "%s",
                             nm && nm[0] ? nm : "Scenario");
                    for (char *c = g_picker_names[i]; *c; ++c)
                        if (*c == '_') *c = ' ';
                    g_picker_paths[i][0] = '\0';
                    g_picker_scenario[i] = i;
                }
                g_picker_count = 8 + keep;
            }
            DumpStringTable_free(&names);
        }
        if (mode == 2) {
            /* Save As editor: default to the current save
             * path basename, else SAVE.LIF. */
            const char *cur =
                sl_string_cstr(&run_ctx->options->save_path);
            const char *base = cur;
            for (const char *p = cur; *p; ++p)
                if (*p == '/' || *p == '\\') base = p + 1;
            snprintf(g_saveas_name, sizeof g_saveas_name, "%s",
                     *base ? base : "SAVE.LIF");
            g_saveas_windows =
                run_ctx->options->save_original_windows;
        }
    }
}
static void picker_resync(MainRunContext *run_ctx, const char *path) {
    /* GUI resync after load: tile bank from records, editor
     * gauges/selection reset, census, edit dims, save path,
     * sim pointers (fallback -> world state). */
    World *world = run_ctx->world;
    if (run_ctx->tile_set) {
        tile_set_clear_species(run_ctx->tile_set);
        const uint8_t color_flag =
            world->has_lif_base ? world->lif_base.header.color_flag
                                : 0;
        for (size_t i = 0; i < world->animal_records.size && i < 32;
             ++i)
            tile_set_load_species_record(
                run_ctx->tile_set, &world->animal_records.data[i],
                (int)i, color_flag);
        for (size_t i = 0; i < world->plant_records.size && i < 32;
             ++i)
            tile_set_load_species_record(
                run_ctx->tile_set, &world->plant_records.data[i],
                (int)i, color_flag);
        main_supply_tile_bank(run_ctx);
    }
    if (run_ctx->loop) {
        run_ctx->loop->sim = &world->state;
        run_ctx->loop->panel.census_state.sim = &world->state;
        run_ctx->loop->panel.lab_gauges_loaded = false;
        run_ctx->loop->panel.lab_editor_loaded = false;
        run_ctx->loop->panel.bio.species_index =
            world->animal_records.size ? 0 : -1;
        run_ctx->loop->panel.bio.plant_mode = false;
        run_ctx->loop->species_popup_open = false;
        MainLoop_close_panel(run_ctx->loop);
        sync_panel_data(run_ctx->loop, world);
    }
    if (run_ctx->input) {
        run_ctx->input->sim = &world->state;
        run_ctx->input->edit_view.cols = world->cols;
        run_ctx->input->edit_view.rows = world->rows;
    }
    sl_string_assign(&run_ctx->options->save_path, path);
}
/* Species resync after BioLab load/delete: tiles from
 * records (slots shifted), panel presence/selection clamp. */
static void picker_species_resync(MainRunContext *run_ctx) {
    World *world = run_ctx->world;
    if (run_ctx->tile_set) {
        tile_set_clear_species(run_ctx->tile_set);
        const uint8_t color_flag =
            world->has_lif_base ? world->lif_base.header.color_flag
                                : 0;
        for (size_t i = 0; i < world->animal_records.size && i < 32;
             ++i)
            tile_set_load_species_record(
                run_ctx->tile_set, &world->animal_records.data[i],
                (int)i, color_flag);
        for (size_t i = 0; i < world->plant_records.size && i < 32;
             ++i)
            tile_set_load_species_record(
                run_ctx->tile_set, &world->plant_records.data[i],
                (int)i, color_flag);
        main_supply_tile_bank(run_ctx);
    }
    if (run_ctx->loop) {
        run_ctx->loop->panel.lab_gauges_loaded = false;
        run_ctx->loop->panel.lab_editor_loaded = false;
        sync_panel_data(run_ctx->loop, world);
    }
}
static bool picker_do_save_as(MainRunContext *run_ctx) {
    if (!run_ctx->have_world) return false;
    if (run_ctx->loop) MainLoop_lab_flush_gauges(run_ctx->loop);
    main_supply_tile_bank(run_ctx);
    /* Make Backup? (_gMakeBackupFileName 7:0x1718): copy the
     * existing target to <base>.BAK before overwriting (the
     * backup extension string is an XIndString, not recovered;
     * .BAK is the labelled reconstruction). */
    if (g_saveas_backup && sl_file_exists(g_saveas_target)) {
        char bak[560];
        snprintf(bak, sizeof bak, "%s", g_saveas_target);
        char *dot = strrchr(bak, '.');
        if (dot) *dot = '\0';
        strncat(bak, ".BAK", sizeof bak - strlen(bak) - 1);
        SlBytes old;
        sl_bytes_init(&old);
        const bool backed_up =
            sl_read_file(g_saveas_target, &old) &&
            sl_write_file_atomic(bak, old.data, old.size);
        sl_bytes_free(&old);
        if (!backed_up) {
            /* Session 28 item 5: Make Backup was requested;
             * do not destroy the only copy when the backup
             * could not be written. */
            fprintf(stderr,
                    "simlife_port: save as aborted: backup %s "
                    "failed\n", bak);
            return false;
        }
    }
    CliOptions opts = *run_ctx->options;
    sl_string_init(&opts.save_path);
    sl_string_assign(&opts.save_path, g_saveas_target);
    opts.save_original_windows = g_saveas_windows;
    SlString error;
    sl_string_init(&error);
    const bool ok = save_world_lif(run_ctx->world, &opts, &error);
    if (!ok)
        fprintf(stderr, "simlife_port: save as failed: %s\n",
                sl_string_cstr(&error));
    else {
        sl_string_assign(&run_ctx->options->save_path,
                         g_saveas_target);
        run_ctx->options->save_original_windows =
            g_saveas_windows;
    }
    sl_string_free(&error);
    sl_string_free(&opts.save_path);
    return ok;
}
/* Save As OK: sanitise (_AddFileExt, .LIF), confirm
 * overwrite of an existing different file, else save. */
static void picker_saveas_ok(MainRunContext *run_ctx) {
    SlString name;
    sl_string_init(&name);
    if (!dump_data_log_sanitise_filename(g_saveas_name, ".LIF",
                                         &name) ||
        sl_string_empty(&name)) {
        sl_string_free(&name);
        return; /* empty name: stay in the editor */
    }
    snprintf(g_saveas_target, sizeof g_saveas_target, "%s",
             sl_string_cstr(&name));
    sl_string_free(&name);
    if (sl_file_exists(g_saveas_target) &&
        strcmp(g_saveas_target,
               sl_string_cstr(&run_ctx->options->save_path)) != 0) {
        g_overwrite_return_mode = 2;
        g_overwrite_species = false;
        g_picker_mode = 5; /* confirm overwrite */
        return;
    }
    g_picker_mode = 0;
    if (!picker_do_save_as(run_ctx))
        g_picker_mode = 2; /* retry: typed name still in editor */
}
static void picker_datalog_ok(MainRunContext *run_ctx) {
    const DumpLogDialogResult r =
        DumpLogDialog_click(&g_datalog_dlg, 1, false);
    if (r == DumpLogDialog_NeedName) {
        g_datalog_need_name = true;
        return;
    }
    if (r != DumpLogDialog_Ok) return;
    g_picker_mode = 0;
    g_datalog_options = g_datalog_dlg.options;
    SlString name;
    sl_string_init(&name);
    if (dump_data_log_sanitise_filename(g_datalog_dlg.filename,
                                        ".DTL", &name) &&
        run_ctx->data_log && run_ctx->have_world)
        data_log_open(run_ctx->data_log, run_ctx->world,
                      sl_string_cstr(&name),
                      (g_datalog_options & DUMP_OPT_APPEND) != 0,
                      run_ctx->sim_speed, g_datalog_options);
    sl_string_free(&name);
}
static void picker_species_ok(MainRunContext *run_ctx) {
    const bool load = g_species_action == MainBioLab_LoadOne ||
                      g_species_action == MainBioLab_LoadSet;
    if (load) {
        /* Filename must match a listed file (click fills it)
         * or be a readable path as typed. */
        char path[1024];
        snprintf(path, sizeof path, "%s", g_species_name);
        for (int i = 0; i < g_picker_count; ++i)
            if (strcmp(g_picker_names[i], g_species_name) == 0)
                /* %.1023s: source row is char[1024], so this
                 * never truncates; precision stated to keep
                 * -Wformat-truncation quiet (session 47). */
                snprintf(path, sizeof path, "%.1023s",
                         g_picker_paths[i]);
        SlBytes data;
        sl_bytes_init(&data);
        if (!sl_read_file(path, &data)) {
            fprintf(stderr,
                    "simlife_port: species load: cannot read %s\n",
                    path);
            sl_bytes_free(&data);
            return;
        }
        const int loaded = World_load_species_bytes(
            run_ctx->world, !g_species_plant,
            g_species_action == MainBioLab_LoadSet, &data);
        sl_bytes_free(&data);
        if (loaded < 0) {
            fprintf(stderr,
                    "simlife_port: species load failed (%s)\n",
                    path);
            return;
        }
        printf("simlife_port: loaded %d species from %s\n",
               loaded, path);
        g_picker_mode = 0;
        picker_species_resync(run_ctx);
        return;
    }
    /* Save one/set: sanitise with the kind extension. */
    const char *ext = g_species_action == MainBioLab_SaveSet
                          ? (g_species_plant ? ".ZPL" : ".ZAN")
                          : (g_species_plant ? ".PNT" : ".ANL");
    SlString name;
    sl_string_init(&name);
    if (!dump_data_log_sanitise_filename(g_species_name, ext,
                                         &name) ||
        sl_string_empty(&name)) {
        sl_string_free(&name);
        return;
    }
    if (sl_file_exists(sl_string_cstr(&name)) &&
        !g_overwrite_species) {
        g_overwrite_return_mode = 7;
        g_overwrite_species = true;
        g_picker_mode = 5; /* confirm overwrite */
        sl_string_free(&name);
        return;
    }
    g_overwrite_species = false;
    if (run_ctx->loop) MainLoop_lab_flush_gauges(run_ctx->loop);
    main_supply_tile_bank(run_ctx);
    SlBytes out;
    sl_bytes_init(&out);
    const bool ok = World_save_species_bytes(
        run_ctx->world, !g_species_plant,
        g_species_action == MainBioLab_SaveSet
            ? -1
            : (int16_t)g_species_sel,
        &out);
    if (ok && sl_write_file_atomic(sl_string_cstr(&name),
                                   out.data, out.size)) {
        printf("simlife_port: saved species %s (%zu bytes)\n",
               sl_string_cstr(&name), out.size);
        g_picker_mode = 0;
    } else {
        fprintf(stderr, "simlife_port: species save failed (%s)\n",
                sl_string_cstr(&name));
    }
    sl_bytes_free(&out);
    sl_string_free(&name);
}
static bool picker_click(MainRunContext *run_ctx, int x, int y) {
    if (!g_picker_mode) return false;
    const int mode = g_picker_mode;
    if (mode == 5) { /* overwrite confirm: drawn Yes/No
                      * buttons are the only click targets;
                      * Esc cancels (picker_key). */
        if (x >= kPickerYesX && x < kPickerYesX + kPickerYesNoW &&
            y >= kPickerYesNoY &&
            y < kPickerYesNoY + kPickerYesNoH) {
            g_picker_mode = 0;
            if (g_overwrite_return_mode == 7)
                picker_species_ok(run_ctx);
            else if (!picker_do_save_as(run_ctx))
                g_picker_mode = 2; /* retry, name preserved */
        } else if (x >= kPickerNoX &&
                   x < kPickerNoX + kPickerYesNoW &&
                   y >= kPickerYesNoY &&
                   y < kPickerYesNoY + kPickerYesNoH) {
            g_overwrite_species = false;
            g_picker_mode = g_overwrite_return_mode;
        }
        return true;
    }
    if (mode == 3) { /* About: drawn Close button / Esc */
        if (x >= kPickerCloseX &&
            x < kPickerCloseX + kPickerCloseW &&
            y >= kPickerCloseY &&
            y < kPickerCloseY + kPickerCloseH)
            g_picker_mode = 0;
        return true;
    }
    if (mode == 2 || mode == 6 || mode == 7) {
        /* Editor dialogs share geometry (drawn 120,90 400x320):
         * filename box, list, checkboxes, OK/Cancel. */
        if (x >= kPickerOkX && x < kPickerOkX + kPickerOkW &&
            y >= kPickerBtnY && y < kPickerBtnY + kPickerBtnH) {
            if (mode == 2) picker_saveas_ok(run_ctx);
            else if (mode == 6) picker_datalog_ok(run_ctx);
            else picker_species_ok(run_ctx);
            return true;
        }
        if (x >= kPickerCancelX &&
            x < kPickerCancelX + kPickerCancelW &&
            y >= kPickerBtnY && y < kPickerBtnY + kPickerBtnH) {
            if (mode == 6)
                DumpLogDialog_click(&g_datalog_dlg, 2, false);
            g_picker_mode = 0;
            return true;
        }
        if (mode == 2) {
            if (x >= 150 && x < 320 && y >= 300 && y < 320)
                g_saveas_backup = !g_saveas_backup;
            else if (x >= 150 && x < 320 && y >= 326 && y < 346)
                g_saveas_windows = !g_saveas_windows;
            else {
                const int row = (y - 190) / 16;
                if (x >= 150 && x < 470 && row >= 0 && row < 6 &&
                    g_picker_scroll + row < g_picker_count)
                    snprintf(g_saveas_name, sizeof g_saveas_name,
                             "%s",
                             g_picker_names[g_picker_scroll + row]);
            }
            return true;
        }
        if (mode == 7) {
            const int row = (y - 190) / 16;
            if (x >= 150 && x < 470 && row >= 0 && row < 9 &&
                g_picker_scroll + row < g_picker_count)
                snprintf(g_species_name, sizeof g_species_name,
                         "%s",
                         g_picker_names[g_picker_scroll + row]);
            return true;
        }
        /* Data Log: checkbox grid + append/select/unselect.
         * Ctrl state comes from the shim key registry (fed
         * from platform modifiers before routing). */
        const bool ctrl = shim_modifier_keys().control;
        if (x >= 150 && x < 380 && y >= 300 && y < 320)
            DumpLogDialog_click(&g_datalog_dlg, 0x82, ctrl);
        else if (x >= 360 && x < 470 && y >= 296 && y < 316)
            DumpLogDialog_click(&g_datalog_dlg, 0x80, ctrl);
        else if (x >= 360 && x < 470 && y >= 322 && y < 342)
            DumpLogDialog_click(&g_datalog_dlg, 0x81, ctrl);
        else {
            const int col = (x - 150) / 82;
            const int row = (y - 190) / 24;
            if (col >= 0 && col < 4 && row >= 0 && row < 4)
                DumpLogDialog_click(&g_datalog_dlg,
                                    0x6d + col * 4 + row, ctrl);
        }
        return true;
    }
    /* Open/scenario: 9 visible rows from scroll offset; title
     * area and rows past the drawn list are not clickable. */
    const int row = (y - 190) / 16;
    if (x < 170 || x >= 470 || y < 190 || row < 0 || row >= 9)
        return true; /* click elsewhere: stay open */
    const int idx = g_picker_scroll + row;
    if (idx >= g_picker_count) return true;
    g_picker_mode = 0;
    if (mode == 4 && g_picker_scenario[idx] >= 0) {
        /* _g_SelectScenarioNumber: load scenario resources,
         * then build the world. */
        main_supply_tile_bank(run_ctx);
        if (run_ctx->have_world &&
            World_load_scenario(
                run_ctx->world, g_picker_scenario[idx],
                main_wingalf_provider,
                (void *)run_ctx->wingalf_records)) {
            /* _g_SelectScenarioNumber 5:0x1758 (session 30
             * item 1): common state, build, per-scenario
             * setup.  The unmodelled startup flag DGROUP
             * 0xbb82 / caller param_4 arms are documented in
             * notes/session30_item1_world_building.md; the
             * picker takes the menu route (design dialog for
             * scenario 6, build only on Make It So). */
            {
                World *world = run_ctx->world;
                SimState *st = &world->state;
                const int sc = g_picker_scenario[idx];
                st->gTheSelectedScenario = (int16_t)sc;
                sl_string_assign(&world->world_name,
                                 g_picker_names[idx]);
                turn_off_disasters(st);
                st->gShowWorldSteps = 1;
                st->gMakeLakes = 1;
                st->gThingsToCreate = 5;
                if (sc == 6) {
                    /* Design-your-own: gauges/size from the
                     * scenario params seed the dialog; Make
                     * It So builds through the confirm
                     * sequence, Never Mind builds nothing. */
                    picker_resync(run_ctx, "");
                    if (run_ctx->loop)
                        MainLoop_open_panel(
                            run_ctx->loop, MainPanel_WorldDesign);
                    printf("simlife_port: scenario %d (%s) "
                           "design dialog opened\n",
                           sc, g_picker_names[idx]);
                    return true;
                }
                /* Common factors + per-case overrides are set
                 * before the build, as in the original. */
                st->gAnimalNumFactor = 4;
                st->gPlantNumFactor = 0x7f;
                st->gErosionFactor = 0x7f;
                st->gAutoSpeciateOn = 0;
                static const int kPrePop[5][2] = {
                    {0, 3}, {4, 16}, {5, 8}, {2, 3}, {2, 6}};
                switch (sc) {
                    case 0:
                        st->gMapRockOn = 0;
                        st->gMapHillOn = 0;
                        st->gMapSoilOn = -1;
                        st->gAnimalNumFactor = 2;
                        break;
                    case 1:
                        st->gAnimalNumFactor = 2;
                        break;
                    case 4:
                        st->gAutoSpeciateOn = 1;
                        break;
                    default:
                        break;
                }
                World_build_world(world, st->gWorldSize);
                if (sc != 7 && run_ctx->loop)
                    run_ctx->loop->tutor.state.curr_msg = 0;
                st->gShowWorldSteps = 1;
                if (sc >= 0 && sc < 5) {
                    World_pre_populate(world, kPrePop[sc][0],
                                       kPrePop[sc][1]);
                    st->gNoDisasters = 0;
                } else if (sc == 5) {
                    /* Mutant scenario: no-disasters stays on,
                     * marching mutants 0x10, random species
                     * filled + populated.  gMeatMutantNum /
                     * gLeafMutantNum counters are not modelled
                     * in SimState (documented remainder). */
                    if (st->gShowMutantMenu != 0)
                        st->gMutantMenuInstalled = 1;
                    st->gNoDisasters = 1;
                    st->gMarchingMutantNum = 0x10;
                    World_fill_up_random_species(world, 0x10);
                    st->gRedrawCensus = 1;
                } else if (sc == 7) {
                    picker_resync(run_ctx, "");
                    if (run_ctx->loop)
                        MainLoop_start_tutorial(run_ctx->loop);
                    printf("simlife_port: scenario %d (%s) "
                           "tutorial started\n",
                           sc, g_picker_names[idx]);
                    return true;
                }
                make_physics_consistent(st, NULL);
            }
            picker_resync(run_ctx, "");
            printf("simlife_port: scenario %d (%s) loaded\n",
                   g_picker_scenario[idx], g_picker_names[idx]);
        } else {
            fprintf(stderr,
                    "simlife_port: scenario %d load failed\n",
                    g_picker_scenario[idx]);
        }
        return true;
    }
    World fresh;
    World_init(&fresh);
    LoadOptions load_options;
    LoadOptions_init(&load_options);
    SlString error;
    sl_string_init(&error);
    if (load_world(g_picker_paths[idx], &fresh, &error,
                   &load_options)) {
        World_free(run_ctx->world);
        World_move(run_ctx->world, &fresh);
        run_ctx->have_world = true;
        picker_resync(run_ctx, g_picker_paths[idx]);
        printf("simlife_port: opened %s\n", g_picker_paths[idx]);
    } else {
        fprintf(stderr, "simlife_port: open %s failed: %s\n",
                g_picker_paths[idx], sl_string_cstr(&error));
        World_free(&fresh);
    }
    sl_string_free(&error);
    LoadOptions_free(&load_options);
    return true;
}
static char *picker_edit_buffer(void) {
    if (g_picker_mode == 2) return g_saveas_name;
    if (g_picker_mode == 6) return g_datalog_dlg.filename;
    if (g_picker_mode == 7) return g_species_name;
    return NULL;
}
static bool picker_char(MainRunContext *run_ctx, int ch) {
    char *buf = picker_edit_buffer();
    if (!buf) return false;
    /* All three edit buffers are 128; assert it so a resize
     * of any one is caught here instead of silently capping
     * another (session 47, duplicated-branch cleanup). */
    _Static_assert(sizeof g_saveas_name == sizeof g_species_name &&
                       sizeof g_saveas_name ==
                           sizeof g_datalog_dlg.filename,
                   "picker edit buffers must stay the same size");
    const size_t cap = sizeof g_saveas_name;
    size_t n = strlen(buf);
    if (ch == '\r' || ch == '\n') {
        if (g_picker_mode == 2) picker_saveas_ok(run_ctx);
        else if (g_picker_mode == 6) picker_datalog_ok(run_ctx);
        else picker_species_ok(run_ctx);
    } else if (ch == 8 || ch == 127) {
        if (n > 0) buf[n - 1] = '\0';
    } else if (ch >= 32 && ch < 127 && n + 1 < cap) {
        buf[n] = (char)ch;
        buf[n + 1] = '\0';
        g_datalog_need_name = false;
    }
    return true;
}
static bool picker_key(MainRunContext *run_ctx, int vk) {
    if (!g_picker_mode) return false;
    switch (vk) {
        case 0x1b: /* Esc */
            if (g_picker_mode == 5) {
                g_overwrite_species = false;
                g_picker_mode = g_overwrite_return_mode;
                break;
            }
            if (g_picker_mode == 6)
                DumpLogDialog_click(&g_datalog_dlg, 2, false);
            g_picker_mode = 0;
            break;
        case 0x0d: /* Enter = OK in editor dialogs */
            if (g_picker_mode == 2) picker_saveas_ok(run_ctx);
            else if (g_picker_mode == 6)
                picker_datalog_ok(run_ctx);
            else if (g_picker_mode == 7)
                picker_species_ok(run_ctx);
            break;
        case 0x26: /* Up */
            if (g_picker_scroll > 0) --g_picker_scroll;
            break;
        case 0x28: /* Down */
            if (g_picker_scroll + 9 < g_picker_count)
                ++g_picker_scroll;
            break;
        case 0x21: /* PgUp */
            g_picker_scroll -= 9;
            if (g_picker_scroll < 0) g_picker_scroll = 0;
            break;
        case 0x22: /* PgDn */
            g_picker_scroll += 9;
            if (g_picker_scroll + 9 > g_picker_count)
                g_picker_scroll =
                    g_picker_count > 9 ? g_picker_count - 9 : 0;
            break;
        default: break; /* other keys do not close */
    }
    return true;
}

static void picker_open_datalog(MainRunContext *ctx) {
    const char *path =
        !sl_string_empty(&ctx->options->data_log_path)
            ? sl_string_cstr(&ctx->options->data_log_path)
            : "SIMLIFE.DTL";
    DumpLogDialog_init(&g_datalog_dlg, g_datalog_options, path);
    g_datalog_need_name = false;
    g_picker_mode = 6;
    g_picker_count = 0;
    g_picker_scroll = 0;
}
/* BioLab action hook (session 28 item 2): delete runs
 * immediately (confirm already handled in MainLoop);
 * load/save open the species file dialog listing ORGOTS
 * files of the matching extension beside the data. */
static bool main_lab_biolab_action(void *vctx, int action,
                                   bool plant_mode,
                                   int species_index) {
    MainRunContext *ctx = (MainRunContext *)vctx;
    if (!ctx->have_world) return false;
    if (action == MainBioLab_DeleteOne ||
        action == MainBioLab_DeleteAll) {
        main_supply_tile_bank(ctx);
        const int32_t n =
            action == MainBioLab_DeleteOne
                ? World_delete_species(ctx->world, !plant_mode,
                                       (int16_t)species_index)
                : World_delete_all_species(ctx->world,
                                           !plant_mode);
        if (n < 0) return false;
        printf("simlife_port: biolab delete %s (%d)\n",
               action == MainBioLab_DeleteOne ? "one" : "all",
               (int)n);
        picker_species_resync(ctx);
        return true;
    }
    g_species_action = action;
    g_species_plant = plant_mode;
    g_species_sel = species_index;
    const bool set = action == MainBioLab_LoadSet ||
                     action == MainBioLab_SaveSet;
    snprintf(g_picker_ext, sizeof g_picker_ext, "%s",
             set ? (plant_mode ? ".ZPL" : ".ZAN")
                 : (plant_mode ? ".PNT" : ".ANL"));
    g_species_name[0] = '\0';
    if (action == MainBioLab_SaveOne &&
        species_index >= 0 &&
        (size_t)species_index <
            (plant_mode ? ctx->world->plant_records.size
                        : ctx->world->animal_records.size)) {
        const SpeciesRecord *rec =
            plant_mode
                ? &ctx->world->plant_records.data[species_index]
                : &ctx->world->animal_records.data[species_index];
        snprintf(g_species_name, sizeof g_species_name, "%s",
                 sl_string_cstr(&rec->name));
    }
    g_picker_mode = 7;
    g_picker_count = 0;
    g_picker_scroll = 0;
    {
        const char *data =
            sl_string_cstr(&ctx->options->data_path);
        char dir[1024];
        bool any = false;
        const char *sub = set ? "ORGOTS/ZOOS"
                              : (plant_mode ? "ORGOTS/PLANTS"
                                            : "ORGOTS/ANIMALS");
        /* Disc layout nests ORGOTS under SIMLIFE/. */
        const char *prefixes[2] = {"", "SIMLIFE"};
        for (int pi = 0; pi < 2 && !any && data[0]; ++pi) {
            char base[1024];
            if (prefixes[pi][0]) {
                if (!sl_path_join(base, sizeof base, data,
                                  prefixes[pi]))
                    continue;
            } else {
                snprintf(base, sizeof base, "%s", data);
            }
            if (sl_path_join(dir, sizeof dir, base, sub))
                any = picker_collect_dir(dir);
            if (!any &&
                sl_path_join(dir, sizeof dir, base,
                             "ORGOTS/ZOOS"))
                any = picker_collect_dir(dir);
        }
        if (!any && data[0]) any = picker_collect_dir(data);
        if (!any) picker_collect_dir(".");
    }
    return true;
}
/* Session 28 item 2 edit viewport: origin lives in
 * input.edit_view.view_cell_x/y (DGROUP edit origin);
 * view size 22x18 cells (red viewport rect evidence).
 * _CenterEdit 8:0x4e50 / _BoundEditPosition 8:0x4d50:
 * origin = clamp(target - view/2, 0, cols-view). */
enum { kEditViewW = 22, kEditViewH = 18 };
static int g_follow_cell_x = -1, g_follow_cell_y = -1;
static void main_edit_bound(MainRunContext *ctx) {
    if (!ctx->input || !ctx->have_world) return;
    EditView *v = &ctx->input->edit_view;
    const int max_x = ctx->world->cols - kEditViewW;
    const int max_y = ctx->world->rows - kEditViewH;
    if (v->view_cell_x < 0) v->view_cell_x = 0;
    if (v->view_cell_y < 0) v->view_cell_y = 0;
    if (max_x >= 0 && v->view_cell_x > max_x)
        v->view_cell_x = max_x;
    if (max_y >= 0 && v->view_cell_y > max_y)
        v->view_cell_y = max_y;
    if (max_x < 0) v->view_cell_x = 0;
    if (max_y < 0) v->view_cell_y = 0;
}
static void hook_center_edit(void *vctx, int cx, int cy) {
    MainRunContext *ctx = (MainRunContext *)vctx;
    if (!ctx->input) return;
    ctx->input->edit_view.view_cell_x = cx - kEditViewW / 2;
    ctx->input->edit_view.view_cell_y = cy - kEditViewH / 2;
    main_edit_bound(ctx);
}
static void hook_edit_scroll(void *vctx, int dx, int dy) {
    MainRunContext *ctx = (MainRunContext *)vctx;
    if (!ctx->input) return;
    ctx->input->edit_view.view_cell_x += dx;
    ctx->input->edit_view.view_cell_y += dy;
    main_edit_bound(ctx);
}
/* _UpdateOrTrackEdit 8:0x7a80: with follow on, scroll the
 * minimum amount to keep the hilite orgot in view.  The
 * port's hilite position is the last inspected cell
 * (producer unlifted; labelled). */
static void main_edit_follow(MainRunContext *ctx) {
    if (!ctx->input || !ctx->have_world) return;
    if (ctx->world->state.gFollowSelectedOn == 0) return;
    if (g_follow_cell_x < 0) return;
    EditView *v = &ctx->input->edit_view;
    if (g_follow_cell_x < v->view_cell_x)
        v->view_cell_x = g_follow_cell_x;
    else if (g_follow_cell_x >= v->view_cell_x + kEditViewW)
        v->view_cell_x = g_follow_cell_x - kEditViewW + 1;
    if (g_follow_cell_y < v->view_cell_y)
        v->view_cell_y = g_follow_cell_y;
    else if (g_follow_cell_y >= v->view_cell_y + kEditViewH)
        v->view_cell_y = g_follow_cell_y - kEditViewH + 1;
    main_edit_bound(ctx);
}
static void hook_new_scenario(void *ctx) {
    MainRunContext *run_ctx = (MainRunContext *)ctx;
    /* Continuation of the save prompt: reopen the picker mode
     * that was actually requested (Open=1 vs New=4). */
    picker_open(run_ctx, run_ctx->pending_picker_mode
                             ? run_ctx->pending_picker_mode
                             : 4);
}
static void hook_quit(void *ctx) {
    MainRunContext *run_ctx = (MainRunContext *)ctx;
    if (run_ctx->have_world && run_ctx->loop &&
        !MainLoop_save_prompt_proceeding(run_ctx->loop) &&
        !MainLoop_modal_open(run_ctx->loop)) {
        MainLoop_show_save_prompt(
            run_ctx->loop, MainModalPending_SavePromptQuit);
        return;
    }
    *run_ctx->input_quit = true;
}

static bool hook_save_game(void *ctx, bool save_as) {
    MainRunContext *run_ctx = (MainRunContext *)ctx;
    if (save_as) {
        picker_open(run_ctx, 2);
        return false; /* not saved yet */
    }
    if (!run_ctx->have_world) return false;
    if (run_ctx->loop) MainLoop_lab_flush_gauges(run_ctx->loop);
    main_supply_tile_bank(run_ctx);
    if (sl_string_empty(&run_ctx->options->save_path))
        /* Default save path: SAVE.LIF in the current folder
         * (documented; was a silent no-op without --save). */
        sl_string_assign(&run_ctx->options->save_path, "SAVE.LIF");
    SlString error;
    sl_string_init(&error);
    const bool ok =
        save_world_lif(run_ctx->world, run_ctx->options, &error);
    if (!ok)
        fprintf(stderr, "simlife_port: menu save failed: %s\n",
                sl_string_cstr(&error));
    sl_string_free(&error);
    return ok;
}

static void hook_menu_action(void *ctx, const MenuEvent *ev) {
    if (ev->action == MenuAction_OpenGame)
        picker_open((MainRunContext *)ctx, 1);
    else if (ev->action == MenuAction_About)
        picker_open((MainRunContext *)ctx, 3);
    printf("simlife_port: menu byte=0x%02x action=%d "
           "submenu=%d do_command=0x%x\n",
           ev->menu_byte, (int)ev->action, ev->submenu,
           ev->do_command_id);
}

static void hook_disaster_body(void *ctx, int id, bool turning_on) {
    MainRunContext *run_ctx = (MainRunContext *)ctx;
    /* Session 9: dispatch to the lifted _DoCommandB start/end
     * bodies in the world (flag already toggled by MainLoop). */
    const bool ran = run_ctx->have_world &&
                     World_apply_disaster_command(run_ctx->world, id,
                                                  turning_on);
    printf("simlife_port: disaster 0x%x %s (%s)\n", id,
           turning_on ? "on" : "off",
           ran ? "body run" : "no world loaded; flag only");
    if (ran) {
        main_readback_tile_bank(run_ctx);
        main_consume_presentation(run_ctx);
    }
}

static void hook_do_command_unrouted(void *ctx, int id) {
    /* Session 13: 0x870 is the Data Log toggle (_DoCommandB);
     * MainLoop does not route it, main does. */
    if (id == 0x870) {
        main_toggle_data_log((MainRunContext *)ctx);
        return;
    }
    printf("simlife_port: _DoCommand 0x%x unrouted\n", id);
}

static bool hook_load_menu_bar(void *ctx, int menu_id, MenuBar *out) {
    MainRunContext *run_ctx = (MainRunContext *)ctx;
    const WingalfRecordVec *records = run_ctx->wingalf_records;
    for (size_t i = 0; i < records->size; ++i) {
        const WingalfRecord *rec = &records->data[i];
        if (rec->type == 6 && rec->index == menu_id) {
            parse_menu_bar(
                sl_const_byte_span(rec->payload.data, rec->payload.size),
                out);
            if (out->ok) return true;
            MenuBar_free(out);
            MenuBar_init(out);
            return false;
        }
    }
    return false;
}

/* Session 18: submenu popup (WINGALF type 6) for the menu bar. */
static bool hook_load_popup(void *ctx, int popup_id, PopupMenu *out) {
    MainRunContext *run_ctx = (MainRunContext *)ctx;
    const WingalfRecordVec *records = run_ctx->wingalf_records;
    for (size_t i = 0; i < records->size; ++i) {
        const WingalfRecord *rec = &records->data[i];
        if (rec->type == 6 && rec->index == popup_id) {
            parse_popup(
                sl_const_byte_span(rec->payload.data, rec->payload.size),
                out);
            if (out->ok) return true;
            PopupMenu_free(out);
            PopupMenu_init(out);
            return false;
        }
    }
    return false;
}

static bool hook_load_song_smf(void *ctx, int song_id, SlBytes *out) {
    MainRunContext *run_ctx = (MainRunContext *)ctx;
    const WingalfRecordVec *records = run_ctx->wingalf_records;
    for (size_t i = 0; i < records->size; ++i) {
        const WingalfRecord *rec = &records->data[i];
        if (rec->type == 20 && rec->index == song_id) {
            sl_bytes_assign(out, &rec->payload);
            return true;
        }
    }
    return false;  /* e.g. index 5 does not exist */
}

static bool hook_load_sfx_payload(void *ctx, int index,
                                  SlBytes *out_payload, int *out_type) {
    MainRunContext *run_ctx = (MainRunContext *)ctx;
    const WingalfRecordVec *records = run_ctx->wingalf_records;
    /* Type 51 (snd) preferred over type 5 (DPCM). */
    static const int types[2] = {51, 5};
    for (int t = 0; t < 2; ++t)
        for (size_t i = 0; i < records->size; ++i) {
            const WingalfRecord *rec = &records->data[i];
            if (rec->type == types[t] && rec->index == index) {
                sl_bytes_assign(out_payload, &rec->payload);
                *out_type = types[t];
                return true;
            }
        }
    return false;
}

/* Session 13: census menu popup type-6 payload provider. */
static bool hook_census_menu_items(void *ctx, int resource,
                                   const uint8_t **payload,
                                   size_t *size) {
    MainRunContext *run_ctx = (MainRunContext *)ctx;
    const WingalfRecordVec *records = run_ctx->wingalf_records;
    for (size_t i = 0; i < records->size; ++i) {
        const WingalfRecord *rec = &records->data[i];
        if (rec->type == 6 && rec->index == resource) {
            *payload = rec->payload.data;
            *size = rec->payload.size;
            return true;
        }
    }
    return false;
}

static void hook_tutor_message(void *ctx, const TutorState *state) {
    (void)ctx;
    printf("simlife_port: tutor message 0x%x "
           "(help %d/%d; rendering hook)\n",
           (unsigned)state->curr_msg, state->help_id_a,
           state->help_id_b);
}

static void hook_log(void *ctx, const char *text) {
    (void)ctx;
    printf("simlife_port: %s\n", text);
}

static void hook_open_window(void *ctx, int window_id) {
    (void)ctx;
    printf("simlife_port: open window 0x%04x\n", window_id);
}

static void hook_close_window(void *ctx, int window_id) {
    (void)ctx;
    printf("simlife_port: close window 0x%04x\n", window_id);
}

/* Feed the active panel from the live world.  Species presence
 * from the live record counts; diversity counts from the
 * per-member species indices; census graph series filled live
 * from SimState graph globals + protos + census buffers
 * (session 11, _UpdateCensusGraph filler; replaces the
 * session-10 port sampling).  Filling may apply the original
 * selected-species fixup to world->state, hence non-const. */
/* Session 28 item 4: census history strings are WINGALF
 * type-4 table 1000 (_InitStrings _gHistoryStringPtrs;
 * ptrs[i] = parsed[i-1]), not hardcoded English.  The
 * fallback below only covers a run with no WINGALF. */
static const WingalfRecordVec *g_history_records;
static const char *main_history_string(void *ctx, int idx) {
    (void)ctx;
    static DumpStringTable table;
    static bool tried;
    if (!tried && g_history_records) {
        SlConstByteSpan payload;
        tried = true;
        DumpStringTable_init(&table);
        if (main_wingalf_provider((void *)g_history_records, 4,
                                  1000, &payload))
            dump_string_table_parse(payload, &table);
    }
    if (tried && idx >= 1) {
        const char *s =
            dump_string_table_get(&table, (size_t)(idx - 1));
        if (s && s[0]) return s;
    }
    if (idx == 68) return "History";
    if (idx == 67) return "- end -";
    if (idx == 57) return "Species";
    return "event";
}
static const char *main_history_species(void *ctx,
                                        uint8_t stored) {
    World *world = (World *)ctx;
    const int idx = stored & 0x1f;
    if (stored & 0x20) {
        if (idx < (int)world->plant_records.size)
            return sl_string_cstr(&world->plant_records.data[idx].name);
    } else if (idx < (int)world->animal_records.size) {
        return sl_string_cstr(&world->animal_records.data[idx].name);
    }
    return "";
}

/* Attractor X/Y resolution (session 42): the original state
 * is census_state attract_x_* (ds:0x72e2/e4, x-is-plant +
 * species) and attract_y_species (ds:0x72e6), set by the
 * food-web Ctrl path and the X/Y popups.  When never chosen
 * (-1, e.g. the port's --panel attractor entry, which has no
 * original equivalent) default X/Y to the two most populous
 * animal species by proto population (else first plant /
 * first animal) so the panel shows a real interaction
 * instead of a blank graph -- BREMSBIZ species 1 is extinct,
 * so index defaults would draw a flat zero line.
 * Reconstructed default; state itself is not written. */
static void main_attractor_args(const MainLoop *loop,
                                const World *world, bool *x_plant,
                                int *x_species, int *y_species) {
    *x_plant = loop->panel.census_state.attract_x_animal;
    *x_species = loop->panel.census_state.attract_x_species;
    *y_species = loop->panel.census_state.attract_y_species;
    if (*x_species < 0 || *y_species < 0) {
        int best = -1, second = -1;
        uint32_t best_pop = 0, second_pop = 0;
        for (size_t i = 0; i < world->zoo_protos.size && i < 32;
             ++i) {
            const uint8_t *proto =
                world->zoo_protos.data[i].bytes;
            const uint32_t pop =
                (uint32_t)proto[4] | ((uint32_t)proto[5] << 8) |
                ((uint32_t)proto[6] << 16) |
                ((uint32_t)proto[7] << 24);
            if (best < 0 || pop > best_pop) {
                second = best;
                second_pop = best_pop;
                best = (int)i;
                best_pop = pop;
            } else if (second < 0 || pop > second_pop) {
                second = (int)i;
                second_pop = pop;
            }
        }
        if (*x_species < 0) {
            if (best >= 0) {
                *x_plant = false;
                *x_species = best;
            } else if (world->plant_records.size > 0) {
                *x_plant = true;
                *x_species = 0;
            }
        }
        if (*y_species < 0 && best >= 0)
            *y_species = second >= 0 && *x_species == best
                             ? second
                             : best;
    }
}

static void sync_panel_data(MainLoop *loop, World *world) {
    /* Session 56: seed the World Design name field from the
     * world name once per open (not while editing). */
    if (loop->panel.active == MainPanel_WorldDesign &&
        !loop->panel.world_name_seeded &&
        !loop->panel.world_name_editing) {
        snprintf(loop->panel.world_name_text,
                 sizeof loop->panel.world_name_text, "%s",
                 world->world_name.size
                     ? sl_string_cstr(&world->world_name)
                     : "New World");
        loop->panel.world_name_seeded = true;
    }
    bool present[32];
    /* Session 15: keep the lab's plant/animal mode (the
     * _gBlabAnimals flag); presence follows the mode. */
    const bool plant_mode = loop->panel.bio.plant_mode;
    const size_t species = plant_mode ? world->plant_records.size
                                      : world->animal_records.size;
    for (int i = 0; i < 32; ++i)
        present[i] = (size_t)i < species;
    int selected = loop->panel.bio.species_index;
    /* _ProcBiologyLab redraw resolve: a selection with no
     * proto (e.g. slot 0 after the 0xc05 mode toggle into an
     * empty kind) clears to -1. */
    if (selected >= 0 && (size_t)selected >= species)
        selected = -1;
    MainLoop_set_panel_species(loop, plant_mode, present, selected);
    uint32_t counts[64];
    for (int i = 0; i < 64; ++i) counts[i] = 0;
    for (size_t i = 0; i < world->animal_member_species.size; ++i) {
        const uint16_t member_species =
            world->animal_member_species.data[i];
        if (member_species < 64 &&
            (i + 1) * 0x26 <= world->animal_member_model.size &&
            (world->animal_member_model.data[i * 0x26 + 8] & 1))
            counts[member_species]++; /* live alive only */
    }
    /* Item 6: plant counts computed once (evaluation/diversity
     * below reuse them; plant mode used to scan members twice
     * per frame). */
    uint32_t plant_counts[64] = {0};
    for (size_t i = 0; i < world->plant_member_species.size; ++i) {
        const uint16_t ms = world->plant_member_species.data[i];
        if (ms < 64 &&
            (i + 1) * 0x26 <= world->plant_member_model.size &&
            (world->plant_member_model.data[i * 0x26 + 8] & 1))
            plant_counts[ms]++;
    }
    if (plant_mode) {
        MainLoop_set_census_counts(loop, plant_counts, 64, false);
    } else {
        MainLoop_set_census_counts(loop, counts, 24, true);
    }
    CensusLiveInput live;
    CensusLiveInput_init(&live);
    live.state = &world->state;
    for (int i = 0; i < 32; ++i) {
        live.zoo[i] = (size_t)i < world->zoo_protos.size
                          ? world->zoo_protos.data[i].bytes
                          : NULL;
        live.leaf[i] = (size_t)i < world->leaf_protos.size
                           ? world->leaf_protos.data[i].bytes
                           : NULL;
    }
    live.census_buffer.fn = census_buffer_resolve;
    live.census_buffer.ctx = &world->census_buffers;
    live.bio = world->has_bio ? &world->bio : NULL;
    CensusGraphSeries slots[CENSUS_GRAPH_SLOTS];
    census_graph_fill_live_slots(&live, slots);
    loop->panel.graph_count = 0;
    for (int i = 0; i < CENSUS_GRAPH_SLOTS; ++i)
        MainLoop_set_graph_series(
            loop, i, slots[i].values,
            census_graph_slot_visible(&slots[i])
                ? CENSUS_GRAPH_POINTS
                : 0);
    /* Session 12: census proc state + overlay data from live
     * world (presence pointers are borrowed, hence static). */
    static bool zoo_present[32], leaf_present[32];
    for (int i = 0; i < 32; ++i) {
        zoo_present[i] = live.zoo[i] != NULL;
        leaf_present[i] = live.leaf[i] != NULL;
    }
    loop->panel.census_state.zoo_present = zoo_present;
    loop->panel.census_state.leaf_present = leaf_present;
    loop->panel.census_state.num_animal_species =
        (int)world->animal_records.size;
    loop->panel.census_state.num_plant_species =
        (int)world->plant_records.size;
    if (world->has_bio)
        loop->panel.census_state.history_events =
            world->bio.gHistEvent;
    /* Session 51: Evaluation picture counts (10:0xea1e) from
     * the world's diversity tables, fed to the census proc
     * state so picture clicks report real numbers instead of
     * the zeroed defaults.  eval_flag_74b0 is the high word
     * of eval_values[1] (ds:0x74b0). */
    evaluation_group_counts(world->plant_diversity,
                            world->animal_move_diversity,
                            world->animal_food_diversity,
                            world->eval_values,
                            world->eval_visible);
    memcpy(loop->panel.census_state.eval_values,
           world->eval_values,
           sizeof loop->panel.census_state.eval_values);
    loop->panel.census_state.eval_flag_74b0 =
        (int)((uint32_t)world->eval_values[1] >> 16);
    /* Session 53: selectable == visible (10:0xdb9a..). */
    for (int i = 0; i < 16; ++i)
        loop->panel.census_state.eval_visible[i] =
            world->eval_visible[i] != 0;
    CensusOverlayData overlay;
    CensusOverlayData_init(&overlay);
    for (int i = 0; i < CENSUS_GRAPH_SLOTS; ++i)
        overlay.graph_slots[i] = slots[i];
    census_live_history_view(
        &live, loop->panel.census_state.history_scroll,
        loop->panel.census_state.history_selected_line,
        &overlay.history);
    census_live_foodweb(&live, world->state.gWebSpecies,
                        world->state.gWebAnimalsDown != 0,
                        &overlay.foodweb, &overlay.foodweb_tile_id);
    /* Session 13: B-ranking producer fill (10:0x881e/0x8318). */
    {
        CensusFoodWebOtherRanking other = overlay.foodweb_other;
        if (census_live_foodweb_other(&live, &other)) {
            census_foodweb_apply_ranking(
                &loop->panel.census_state, &overlay,
                &overlay.foodweb, &other);
            overlay.foodweb_tile_id =
                other.show_all
                    ? -1
                    : census_species_tile_id(
                          world->state.gWebAnimalsDown != 0,
                          world->state.gWebSpecies);
        }
    }
    /* Population/mortality follow their own census state
     * (session 43), not the BioLab selection. */
    census_live_population_grid(
        &live, world->state.gCensusPopAnimalsDown != 0,
        world->state.gPopSelectedSpecies, &overlay.species_grid);
    census_live_mortality(&live, &overlay.mortality_grid);
    loop->panel.census_state.mort_selected_species =
        world->state.gMortSelectedSpecies;
    /* Session 15: diet-button select tail (10:0x8fca) flags. */
    overlay.foodweb_diet_valid = true;
    overlay.foodweb_diet_all_down = world->state.gWebDietAllDown != 0;
    overlay.foodweb_diet_leaf_down =
        world->state.gWebDietLeafDown != 0;
    overlay.foodweb_diet_meat_down =
        world->state.gWebDietMeatDown != 0;
    /* Session 26: fill previously-zero overlay fields. */
    {
        int animal_div = 0, plant_div = 0;
        for (size_t i = 0; i < world->animal_records.size; ++i)
            if (counts[i] > 0) ++animal_div;
        for (int i = 0; i < 64; ++i)
            if (plant_counts[i] > 0) ++plant_div;
        overlay.evaluation.animal_diversity = animal_div;
        overlay.evaluation.plant_diversity = plant_div;
        overlay.evaluation.score =
            world->evaluation_score > 0
                ? (uint32_t)world->evaluation_score : 0;
        overlay.evaluation.percent_change =
            world->evaluation_pct_change;
        for (int i = 0; i < 16; ++i)
            overlay.evaluation.object_visible[i] =
                world->eval_visible[i] != 0;
        overlay.eco_label_values[0] =
            (uint32_t)World_animal_alive(world);
        overlay.eco_label_values[1] =
            (uint32_t)World_plant_alive(world);
        overlay.eco_label_values[2] =
            (uint32_t)world->animal_records.size;
        overlay.eco_label_values[3] =
            (uint32_t)world->plant_records.size;
        overlay.eco_label_values[4] = overlay.evaluation.score;
        overlay.eco_label_values[5] = (uint32_t)world->state.gYear;
        /* Gene pool (session 41): slices, allele bars and
         * species tile follow the original gGene* selection
         * (recompute 10:0x98ac, draw 10:0xa5f0), not the
         * BioLab selection.  Tile: all-down 0xf animal /
         * 0xe plant, single species its tile, none empty. */
        {
            const SimState *st = &world->state;
            const bool animal = st->gGeneAnimalDown != 0;
            const bool all = st->gGeneAllDown != 0;
            const int species_num = st->gGeneSpeciesNum;
            const uint8_t *sel = animal ? st->gCGeneSelAnimal
                                        : st->gCGeneSelPlant;
            const int dgene = animal ? st->gDgeneSelAnimal
                                     : st->gDgeneSelPlant;
            CensusGenePoolSlices *slices =
                &overlay.genepool_slices;
            CensusGenePoolSlices_init(slices);
            slices->color = st->gColorButtonUp == 0;
            World_genepool_panel(
                world, animal, all, species_num, sel,
                dgene >= 1 ? dgene : 1, slices->bins,
                &slices->total, slices->marker_value,
                &slices->marker_valid, overlay.allele_counts,
                &overlay.allele_total, overlay.allele_present);
            /* Session 52: World_genepool_panel can realloc
             * the proto arrays (DailyIoOwner_init reserves
             * species storage), which frees the buffers
             * live.zoo/live.leaf point into; the Attractor
             * read below then used freed memory (ASan
             * heap-use-after-free, keyboard journey seed
             * 24 after a picker load).  Rebind before any
             * further live.* use. */
            for (int i = 0; i < 32; ++i) {
                live.zoo[i] = (size_t)i < world->zoo_protos.size
                                  ? world->zoo_protos.data[i]
                                        .bytes
                                  : NULL;
                live.leaf[i] =
                    (size_t)i < world->leaf_protos.size
                        ? world->leaf_protos.data[i].bytes
                        : NULL;
            }
            slices->data_valid =
                slices->total != 0 &&
                (all || (species_num >= 0 &&
                         species_num <
                             (int)(animal
                                       ? world->animal_records
                                             .size
                                       : world->plant_records
                                             .size)));
            overlay.genepool_slices_valid = true;
            overlay.genepool_tile_id =
                all ? (animal ? 0xf : 0xe)
                : species_num >= 0
                    ? census_species_tile_id(animal, species_num)
                    : census_empty_tile_id(animal);
        }
        /* Attractor (session 42): 50-point population-ring
         * polyline for the chosen X/Y species (fill/scale/
         * draw helpers 10:0xc590/c3e8/cd56), not a scatter
         * of current counts. */
        {
            bool x_plant;
            int x_species, y_species;
            main_attractor_args(loop, world, &x_plant, &x_species,
                                &y_species);
            census_live_attractor(&live, x_plant, x_species,
                                  y_species, &overlay.attractor,
                                  &overlay.attractor_tile_x,
                                  &overlay.attractor_tile_y);
        }
        /* Diversity counts follow lab kind. */
        static uint32_t div_counts[64];
        for (int i = 0; i < 64; ++i)
            div_counts[i] = plant_mode ? plant_counts[i]
                                       : (i < 32 ? counts[i] : 0);
        overlay.diversity_counts = div_counts;
        overlay.diversity_count_count = plant_mode ? 64 : 24;
        overlay.diversity_animal_mode = !plant_mode;
        overlay.history_strings.fn = main_history_string;
        overlay.history_strings.ctx = NULL;
        overlay.history_species.fn = main_history_species;
        overlay.history_species.ctx = world;
    }
    MainLoop_set_census_overlay_data(loop, &overlay);
}

static void hook_single_step(void *ctx) {
    MainRunContext *run_ctx = (MainRunContext *)ctx;
    if (run_ctx->loop &&
        (MainLoop_modal_open(run_ctx->loop) ||
         MainLoop_help_open(run_ctx->loop) ||
         MainLoop_rename_active(run_ctx->loop) ||
         MainLoop_menu_engaged(run_ctx->loop)))
        return;
    main_publish_carrot(run_ctx);
    if (run_ctx->have_world) World_run_ticks(run_ctx->world, 1);
}

/* Session 60: LifeOps dispatch (_ProcEditEvent 6:0x7c54,
 * submode jump table 6:0xa734).  Common head: chosen orgot
 * by display-active priority (animal proto+0x3e9, else
 * plant), not animal-always.  Carrot (6) skips the head and
 * click; its tick effect needs mouse plumbing (remainder).
 * Speciate (12) sets hilite; _ShowSpeciateDLOG is unlifted
 * (logged, not silent).  Clone copies genome/state bytes
 * from the source member (Option-key mutation branch
 * unmodelled).  Move/Clone drop on mouse-up via
 * main_lifeops_release below. */
typedef struct {
    bool valid, plant;
    int species, slot;
    int32_t number;
} LifeOpsChosen;
static LifeOpsChosen lifeops_chosen(World *w, int cell_num,
                                    bool any_present) {
    LifeOpsChosen c;
    memset(&c, 0, sizeof c);
    c.slot = -1;
    if (!w || cell_num < 0 || cell_num >= World_num_cells(w))
        return c;
    const SlBytes *animal = World_layer(w, kAnimalCell);
    const SlBytes *plant = World_layer(w, kPlantCell);
    const uint8_t ab = (size_t)cell_num < animal->size
                           ? animal->data[cell_num] : 0;
    const uint8_t pb = (size_t)cell_num < plant->size
                           ? plant->data[cell_num] : 0;
    const bool a_pres = (ab & 0x80) != 0;
    const bool p_pres = (pb & 0x80) != 0;
    const bool a_active =
        a_pres && (size_t)(ab & 0x1f) < w->zoo_protos.size &&
        w->zoo_protos.data[ab & 0x1f].bytes[0x3e9] != 0;
    const bool p_active =
        p_pres && (size_t)(pb & 0x1f) < w->leaf_protos.size &&
        w->leaf_protos.data[pb & 0x1f].bytes[0x3e9] != 0;
    bool use_animal;
    if (any_present) {
        /* Show Variables/Phenotype drag loops: animal
         * present wins regardless of display-active. */
        if (!a_pres && !p_pres) return c;
        use_animal = a_pres;
    } else {
        if (!a_active && !p_active) return c;
        use_animal = a_active;
    }
    c.plant = !use_animal;
    c.species = (use_animal ? ab : pb) & 0x1f;
    if (use_animal) {
        if ((size_t)cell_num < w->animal_cell_index.size)
            c.slot = w->animal_cell_index.data[cell_num];
    } else {
        for (size_t i = 0; i < w->plant_member_cell.size; ++i)
            if (w->plant_member_cell.data[i] == cell_num) {
                c.slot = (int)i;
                break;
            }
    }
    const SlBytes *model = use_animal ? &w->animal_member_model
                                      : &w->plant_member_model;
    if (c.slot < 0 || (size_t)(c.slot + 1) * 0x26 > model->size)
        return c;
    const uint8_t *m = model->data + (size_t)c.slot * 0x26;
    if (!(m[8] & 1)) return c;
    c.number = (int32_t)((uint32_t)m[4] | ((uint32_t)m[5] << 8) |
                         ((uint32_t)m[6] << 16) |
                         ((uint32_t)m[7] << 24));
    c.valid = true;
    return c;
}
static void lifeops_set_hilite(MainRunContext *run_ctx,
                               const LifeOpsChosen *c) {
    MainLoop_set_hilite(run_ctx->loop, c->plant, c->species,
                        c->slot, c->number);
}
/* Move/Clone drag capture (press in hook_inspect_cell,
 * drop in main_lifeops_release on mouse-up). */
static struct {
    bool active, plant;
    int tool, src_cell, species, slot;
    int cur_cx, cur_cy;
    uint8_t member[0x26];
    uint8_t inner[58];
} g_lifeops_drag;
static void lifeops_populate(MainRunContext *run_ctx, int cx,
                             int cy, int cell_num) {
    World *w = run_ctx->world;
    MainLoop *loop = run_ctx->loop;
    const bool plant = loop->panel.bio.plant_mode;
    const int species = loop->panel.bio.species_index;
    /* Mirror UI selection into the sim globals the original
     * reads (_gMeatLeafSelect/_gSelectedOrgot). */
    w->state.gMeatLeafSelect = plant ? 2 : 1;
    w->state.gSelectedOrgot = (int16_t)species;
    /* _DoCommand 0x88e/0x890: all species display-on. */
    if (!plant && w->state.gAllAnimalsOn == 0) {
        for (size_t i = 0; i < w->zoo_protos.size; ++i)
            w->zoo_protos.data[i].bytes[0x3e9] = 1;
        w->state.gAllAnimalsOn = 1;
        w->state.gRedrawDashboard = 1;
        w->state.gDrawAllMapCells = 1;
        w->state.gDrawAllEditTiles = 1;
    }
    if (plant && w->state.gAllPlantsOn == 0) {
        for (size_t i = 0; i < w->leaf_protos.size; ++i)
            w->leaf_protos.data[i].bytes[0x3e9] = 1;
        w->state.gAllPlantsOn = 1;
        w->state.gRedrawDashboard = 1;
        w->state.gDrawAllMapCells = 1;
        w->state.gDrawAllEditTiles = 1;
    }
    /* Gate: species selected, artifact-free, same-kind
     * empty.  No terrain/habitat check in the original. */
    const SlBytes *pres = World_layer(w, kCellHi1);
    const SlBytes *occ =
        World_layer(w, plant ? kPlantCell : kAnimalCell);
    bool placed = false;
    if (species >= 0 && cell_num >= 0 &&
        (size_t)cell_num < pres->size &&
        (size_t)cell_num < occ->size &&
        (pres->data[cell_num] & 7) == 0 &&
        !(occ->data[cell_num] & 0x80)) {
        placed = World_add_orgot_at_cell(w, !plant, species,
                                         cell_num) >= 0;
    }
    if (placed) MainLoop_play_sfx_id(loop, 10000, 0);
    MainLoop_tutor_response(loop, 0x4b9, 0x320);
    MainLoop_tutor_response(loop, 0x4c2, 0x190);
    MainLoop_tutor_response(loop, 0x4cb, 0x190);
    printf("simlife_port: lifeops populate %s species %d at "
           "(%d,%d) #%d placed=%d\n",
           plant ? "plant" : "animal", species, cx, cy,
           cell_num, placed ? 1 : 0);
}
static void hook_inspect_cell(void *ctx, int cx, int cy, int cell_num) {
    g_follow_cell_x = cx;
    g_follow_cell_y = cy;
    MainRunContext *run_ctx = (MainRunContext *)ctx;
    if (run_ctx->loop && MainLoop_modal_open(run_ctx->loop)) return;
    if (run_ctx->loop) MainLoop_on_edit_tool_use(run_ctx->loop, 1);
    if (!run_ctx->loop || !run_ctx->have_world || !run_ctx->world) {
        printf("simlife_port: inspect cell (%d,%d) #%d\n", cx, cy,
               cell_num);
        return;
    }
    World *w = run_ctx->world;
    MainLoop *loop = run_ctx->loop;
    const int tool = w->state.gLifeOpsTool;
    if (tool == 6) { /* Carrot: click does nothing */
        printf("simlife_port: lifeops carrot at (%d,%d) #%d\n",
               cx, cy, cell_num);
        return;
    }
    if (tool == 1) {
        lifeops_populate(run_ctx, cx, cy, cell_num);
        return;
    }
    const bool drag_show = tool == 10 || tool == 11;
    const LifeOpsChosen c =
        lifeops_chosen(w, cell_num, drag_show);
    switch (tool) {
        case 2: /* Smite */
            if (!c.valid) return;
            if (!c.plant)
                MainLoop_tutor_response(loop, 0x4e3, 0x190);
            MainLoop_play_sfx_id(loop, 10003, 0);
            World_kill_orgot_at_cell(w, !c.plant, cell_num);
            MainLoop_clear_hilite(loop);
            printf("simlife_port: lifeops smite %s species %d "
                   "at (%d,%d) #%d\n",
                   c.plant ? "plant" : "animal", c.species, cx,
                   cy, cell_num);
            return;
        case 3: case 4: { /* Move / Clone: capture source */
            if (!c.valid) return;
            lifeops_set_hilite(run_ctx, &c);
            memset(&g_lifeops_drag, 0, sizeof g_lifeops_drag);
            g_lifeops_drag.active = true;
            g_lifeops_drag.plant = c.plant;
            g_lifeops_drag.tool = tool;
            g_lifeops_drag.src_cell = cell_num;
            g_lifeops_drag.species = c.species;
            g_lifeops_drag.slot = c.slot;
            g_lifeops_drag.cur_cx = cx;
            g_lifeops_drag.cur_cy = cy;
            const SlBytes *model =
                c.plant ? &w->plant_member_model
                        : &w->animal_member_model;
            memcpy(g_lifeops_drag.member,
                   model->data + (size_t)c.slot * 0x26, 0x26);
            if (!c.plant &&
                (size_t)(c.slot + 1) * 58 <=
                    w->animal_inner_model.size)
                memcpy(g_lifeops_drag.inner,
                       w->animal_inner_model.data +
                           (size_t)c.slot * 58,
                       58);
            printf("simlife_port: lifeops %s capture (%d,%d) "
                   "#%d\n",
                   tool == 3 ? "move" : "clone", cx, cy, cell_num);
            return;
        }
        case 7: { /* Highlight: toggle + dashboard selection */
            if (c.valid) {
                const bool same =
                    loop->panel.hilite_valid &&
                    loop->panel.hilite_plant == c.plant &&
                    loop->panel.hilite_species == c.species &&
                    loop->panel.hilite_number == c.number;
                if (same) {
                    MainLoop_clear_hilite(loop);
                } else {
                    lifeops_set_hilite(run_ctx, &c);
                    loop->panel.bio.plant_mode = c.plant;
                    loop->panel.bio.species_index = c.species;
                    w->state.gMeatLeafSelect = c.plant ? 2 : 1;
                    w->state.gSelectedOrgot = (int16_t)c.species;
                }
            }
            w->state.gRedrawDashboard = 1;
            printf("simlife_port: inspect cell (%d,%d) #%d\n", cx,
                   cy, cell_num);
            return;
        }
        case 9: /* Show Genes */
            if (!c.valid) return;
            if (!c.plant) {
                MainLoop_tutor_response(loop, 0x4dc, 0x190);
                MainLoop_tutor_response(loop, 0x4df, 0x96);
            }
            lifeops_set_hilite(run_ctx, &c);
            loop->panel.bio.plant_mode = c.plant;
            loop->panel.bio.species_index = c.species;
            MainLoop_open_panel(loop, c.plant
                                          ? MainPanel_PlantGenome
                                          : MainPanel_AnimalGenome);
            return;
        case 10: /* Show Variables */
            if (!c.valid) return;
            lifeops_set_hilite(run_ctx, &c);
            if (!c.plant)
                MainLoop_tutor_response(loop, 0x4d3, 0x96);
            MainLoop_open_panel(loop, c.plant
                                          ? MainPanel_VariablesPlant
                                          : MainPanel_VariablesAnimal);
            return;
        case 11: /* Show Phenotype */
            if (!c.valid) return;
            lifeops_set_hilite(run_ctx, &c);
            MainLoop_open_panel(loop, c.plant
                                          ? MainPanel_PhenotypePlant
                                          : MainPanel_PhenotypeAnimal);
            return;
        case 12: /* Speciate: _ShowSpeciateDLOG (session 61) */
            if (!c.valid) return;
            lifeops_set_hilite(run_ctx, &c);
            MainLoop_open_panel(loop, MainPanel_Speciate);
            printf("simlife_port: lifeops speciate at (%d,%d) "
                   "#%d\n", cx, cy, cell_num);
            return;
        default: /* separators / out of range: return */
            return;
    }
}
/* Move/Clone drop on mouse-up at the last tracked cell
 * (clamped to the grid, as the original clamps dest). */
static bool main_lifeops_release(MainRunContext *run_ctx) {
    if (!g_lifeops_drag.active || !run_ctx->have_world ||
        !run_ctx->world || !run_ctx->loop)
        return false;
    World *w = run_ctx->world;
    MainLoop *loop = run_ctx->loop;
    int dx = g_lifeops_drag.cur_cx;
    int dy = g_lifeops_drag.cur_cy;
    if (dx < 0) dx = 0;
    if (dy < 0) dy = 0;
    if (dx >= w->cols) dx = w->cols - 1;
    if (dy >= w->rows) dy = w->rows - 1;
    const int dst = dy * w->cols + dx;
    const int src = g_lifeops_drag.src_cell;
    const bool plant = g_lifeops_drag.plant;
    const int tool = g_lifeops_drag.tool;
    g_lifeops_drag.active = false;
    if (dst == src) return true;
    const SlBytes *occ =
        World_layer(w, plant ? kPlantCell : kAnimalCell);
    if ((size_t)dst < occ->size && (occ->data[dst] & 0x80)) {
        MainLoop_beep(loop);
        printf("simlife_port: lifeops %s dest occupied #%d\n",
               tool == 3 ? "move" : "clone", dst);
        return true;
    }
    if (tool == 3) {
        if (World_move_orgot_cell(w, !plant, src, dst)) {
            g_follow_cell_x = dx;
            g_follow_cell_y = dy;
            printf("simlife_port: lifeops move #%d -> #%d\n", src,
                   dst);
        }
        return true;
    }
    /* Clone: gate as Populate, then copy source genome/state
     * bytes over the new member (ID and placement fixed up;
     * plant word+0x14 zeroed and +0xe=1 per _AddOneToPopulation
     * clone branch; _SetCommonState tail unmodelled). */
    const SlBytes *pres = World_layer(w, kCellHi1);
    if ((size_t)dst >= pres->size || (pres->data[dst] & 7) != 0) {
        MainLoop_beep(loop);
        return true;
    }
    const int slot = World_add_orgot_at_cell(
        w, !plant, g_lifeops_drag.species, dst);
    if (slot < 0) return true;
    SlBytes *model = plant ? &w->plant_member_model
                           : &w->animal_member_model;
    uint8_t *m = model->data + (size_t)slot * 0x26;
    const uint8_t id_bytes[4] = {m[4], m[5], m[6], m[7]};
    memcpy(m, g_lifeops_drag.member, 0x26);
    memcpy(m + 4, id_bytes, 4); /* new member ID stands */
    m[8] = plant ? 0x11 : 1;
    if (plant) {
        m[0x14] = 0;
        m[0x15] = 0;
        m[0x0e] = 1;
        m[0x0f] = 0;
        for (size_t i = 0; i < w->plant_member_cell.size; ++i)
            if ((int)i == slot) w->plant_member_cell.data[i] = dst;
    } else if ((size_t)(slot + 1) * 58 <=
               w->animal_inner_model.size) {
        uint8_t *inner =
            w->animal_inner_model.data + (size_t)slot * 58;
        memcpy(inner, g_lifeops_drag.inner, 58);
        inner[0] = (uint8_t)dx;
        inner[1] = (uint8_t)(dx >> 8);
        inner[2] = (uint8_t)dy;
        if ((m[8] & 0x0c) == 0) {
            SlBytes *alayer = World_layer(w, kAnimalCell);
            if ((size_t)dst < alayer->size)
                alayer->data[dst] =
                    (uint8_t)(alayer->data[dst] + 0x40);
        }
    }
    MainLoop_play_sfx_id(loop, 10000, 0);
    printf("simlife_port: lifeops clone #%d -> #%d slot %d\n",
           src, dst, slot);
    return true;
}

static bool edit_tool_percent(void *ctx, int pct) {
    World *world = (World *)ctx;
    return get_percent(&world->rng, (uint16_t)pct) != 0;
}

static uint8_t edit_tool_random_byte(void *ctx) {
    World *world = (World *)ctx;
    return (uint8_t)SimRng_random(&world->rng);
}

static void hook_apply_tool(void *ctx, int tool, int cx, int cy,
                            int cell_num) {
    MainRunContext *run_ctx = (MainRunContext *)ctx;
    World *world = run_ctx->world;
    if (run_ctx->loop && MainLoop_modal_open(run_ctx->loop)) return;
    if (run_ctx->loop) MainLoop_on_edit_tool_use(run_ctx->loop, tool);
    if (run_ctx->have_world && is_terrain_tool(tool)) {
        EditToolLayers layers;
        EditToolRng rng;
        SlBytes *cell_lo = World_layer(world, kCellLo);
        SlBytes *pres = World_layer(world, kCellHi1);
        int changed = 0;
        EditToolLayers_init(&layers);
        layers.cell_lo.data = cell_lo->data;
        layers.cell_lo.size = cell_lo->size;
        layers.pres.data = pres->data;
        layers.pres.size = pres->size;
        layers.cols = world->cols;
        layers.rows = world->rows;
        EditToolRng_init(&rng);
        rng.percent.fn = edit_tool_percent;
        rng.percent.ctx = world;
        rng.random_byte.fn = edit_tool_random_byte;
        rng.random_byte.ctx = world;
        apply_terrain_tool(tool, cx, cy, &layers, &rng, false,
                           &changed);
        printf("simlife_port: terrain tool %d at (%d,%d) "
               "#%d changed %d cells\n",
               tool, cx, cy, cell_num, changed);
        return;
    }
    if (run_ctx->have_world &&
        (is_water_tool(tool) || edit_tool_artifact_type(tool) != 0)) {
        /* Session 10: non-terrain edit tools (session-9 ui_panels
         * bodies) dispatched from input, gates from the sim
         * edit-on bools.  The bio tool (1) routes to inspect_cell
         * in the input handler, and its placement body
         * (_AddOrgotWithStorage) is unlifted, so squirt_orgot_cell
         * stays unwired here. */
        EditLayers layers;
        EditToolGates gates;
        RectI dirty;
        EditLayers_init(&layers);
        SlBytes *cell_lo = World_layer(world, kCellLo);
        SlBytes *pres = World_layer(world, kCellHi1);
        SlBytes *animal = World_layer(world, kAnimalCell);
        SlBytes *plant = World_layer(world, kPlantCell);
        layers.cell_lo.data = cell_lo->data;
        layers.cell_lo.size = cell_lo->size;
        layers.pres.data = pres->data;
        layers.pres.size = pres->size;
        layers.animal_cell.data = animal->data;
        layers.animal_cell.size = animal->size;
        layers.plant_cell.data = plant->data;
        layers.plant_cell.size = plant->size;
        layers.cols = world->cols;
        layers.rows = world->rows;
        EditToolGates_init(&gates);
        gates.water = world->state.gWaterEditOnBool != 0;
        gates.rocks = world->state.gRocksEditOnBool != 0;
        gates.food = world->state.gFoodEditOnBool != 0;
        gates.mutagen = world->state.gMutagenEditOnBool != 0;
        gates.poison = world->state.gPoisonEditOnBool != 0;
        RectI_init(&dirty);
        const EditApplyResult applied = apply_edit_tool_once(
            tool, &layers, cx, cy, &gates, &dirty);
        printf("simlife_port: edit tool %d at (%d,%d) #%d "
               "result=%d dirty=(%d,%d)-(%d,%d)\n",
               tool, cx, cy, cell_num, (int)applied, dirty.left,
               dirty.top, dirty.right, dirty.bottom);
        return;
    }
    printf("simlife_port: apply tool %d at (%d,%d) #%d\n", tool, cx,
           cy, cell_num);
}

static Win16_Long shim_input_handler(void *ctx, const Win16Msg *msg,
                               const Win16InputAction *action) {
    return GameInputHandler_handle((GameInputHandler *)ctx, msg,
                                   action);
}

/* Panel layout (session 13 task c): authored origin on a
 * >=640x480 surface, centred/centre-clipped otherwise
 * (ui_panels panel_layout_origin).  Recomputed before every
 * draw so click geometry (stored origin) matches. */
static void main_apply_panel_layout(MainLoop *loop,
                                    const WingalfWindows *windows,
                                    int surface_w, int surface_h) {
    const MainPanel panel = MainLoop_active_panel(loop);
    if (panel == MainPanel_None || !windows) return;
    const WindowDef *window = WingalfWindows_find(
        windows, (int)MainPanel_window_kind(panel));
    int ox, oy;
    if (window &&
        panel_layout_origin(window, surface_w, surface_h, &ox, &oy))
        MainLoop_set_panel_origin(loop, ox, oy);
}


/* Session 25: main-window presentation.  The original main
 * window is menu bar + dashboard ribbon + grey workspace with
 * the "Map of World" child window (oracle_session7.md); the
 * port previously presented the bare 512x256 map bitmap, so no
 * menu/toolbar/status was visible.  Surface is 640x498: menu
 * (18) + WINGALF authoring composite (640x480, dashboard ribbon
 * window 3 + map window 1) ; the map bitmap sits inside the map
 * window body at (118,156) sized 512x256.  Mouse coords sent to
 * the shim/input handler are translated back by the menu height
 * so registered WINGALF hit rects stay in authoring coords. */
enum {
    kSurfaceW = 640, kSurfaceH = 498, kMenuH = 18,
    kMapX = 120, kMapY = 168, kMapW = 512, kMapH = 256,
    kStatusY = 474
};

/* Session 49: edit drag-paint target.  With WINGALF, painting
 * happens on the drawn edit-window tiles (16px cells at the
 * tile-area rect); pre-fix it used the Map of World area
 * behind/right of the edit window, so a click on a drawn tile
 * painted a different cell and tiles left of the map area
 * painted nothing.  Without WINGALF the edit view is the
 * whole map (session 37), keeping the map-area mapping.
 * Returns false outside the paint surface. */
static bool main_edit_paint_target(const WindowDef *edit_win,
                                   int x, int y, int view_x,
                                   int view_y, int *cx, int *cy,
                                   RectI *surface) {
    RectI tiles;
    if (edit_win &&
        edit_window_tile_rect(edit_win, edit_win->rect[0],
                              edit_win->rect[1] + kMenuH, &tiles)) {
        if (x < tiles.left || x > tiles.right || y < tiles.top ||
            y > tiles.bottom)
            return false;
        *cx = view_x + (x - tiles.left) / 16;
        *cy = view_y + (y - tiles.top) / 16;
        if (surface) *surface = tiles;
        return true;
    }
    if (x < kMapX || x >= kMapX + kMapW || y < kMapY ||
        y >= kMapY + kMapH)
        return false;
    *cx = view_x + (x - kMapX) * kEditViewW / kMapW;
    *cy = view_y + (y - kMapY) * kEditViewH / kMapH;
    if (surface)
        *surface = RectI_make(kMapX, kMapY, kMapX + kMapW - 1,
                              kMapY + kMapH - 1);
    return true;
}
static bool main_is_paint_tool(int tool) {
    return is_terrain_tool(tool) || is_water_tool(tool) ||
           edit_tool_artifact_type(tool) != 0;
}

static void main_draw_text(Framebuffer *fb, DrawContext *ctx,
                           int x, int y, const char *text,
                           uint8_t fg, uint8_t bg) {
    ResolvedFont font = resolve_font(&ctx->fonts, 1);
    if (!ResolvedFont_ok(&font)) font = resolve_font(&ctx->fonts, 0);
    draw_text_clipped(
        fb, RectI_make(x, y, fb->width - 1, y + 15), x, y,
        sl_string_view_n(text, strlen(text)),
        ResolvedFont_ok(&font) ? &font : NULL, fg,
        sl_optional_u8_some(bg));
}

/* Session 30 item 5 picker chrome: bevelled button,
 * checkbox square and caption bar, drawn exactly on the
 * hit rects in the geometry table above. */
static void main_draw_button(Framebuffer *fb, DrawContext *ctx,
                             int x, int y, int w, int h,
                             const char *label) {
    Framebuffer_fill_rect(fb, x, y, w, h, 7);
    Framebuffer_fill_rect(fb, x, y, w, 2, 15);
    Framebuffer_fill_rect(fb, x, y, 2, h, 15);
    Framebuffer_fill_rect(fb, x, y + h - 2, w, 2, 0);
    Framebuffer_fill_rect(fb, x + w - 2, y, 2, h, 0);
    ResolvedFont font = resolve_font(&ctx->fonts, 1);
    if (!ResolvedFont_ok(&font)) font = resolve_font(&ctx->fonts, 0);
    const int tw = ResolvedFont_ok(&font)
                       ? text_width(&font, sl_string_view(label))
                       : (int)strlen(label) * 7;
    int tx = x + (w - tw) / 2;
    if (tx < x + 3) tx = x + 3;
    draw_text_clipped(fb, RectI_make(x + 2, y + 2, x + w - 3,
                                     y + h - 3),
                      tx, y + (h - 14) / 2, sl_string_view(label),
                      ResolvedFont_ok(&font) ? &font : NULL, 0,
                      sl_optional_u8_some(7));
}
static void main_draw_checkbox(Framebuffer *fb, DrawContext *ctx,
                               int x, int y, bool on,
                               const char *label) {
    Framebuffer_fill_rect(fb, x, y, 13, 13, 15);
    panel_outline_rect(fb, RectI_make(x, y, x + 12, y + 12), 0, 1);
    if (on) {
        for (int i = 0; i < 9; ++i) {
            Framebuffer_fill_rect(fb, x + 2 + i, y + 2 + i, 2, 2, 0);
            Framebuffer_fill_rect(fb, x + 10 - i, y + 2 + i, 2, 2, 0);
        }
    }
    main_draw_text(fb, ctx, x + 18, y, label, 0, 7);
}
static void main_draw_caption(Framebuffer *fb, DrawContext *ctx,
                              int x, int y, int w,
                              const char *title) {
    Framebuffer_fill_rect(fb, x, y, w, 22, 4);
    ResolvedFont font = resolve_font(&ctx->fonts, 1);
    if (!ResolvedFont_ok(&font)) font = resolve_font(&ctx->fonts, 0);
    draw_text_clipped(fb, RectI_make(x, y, x + w - 1, y + 21),
                      x + 8, y + 4, sl_string_view(title),
                      ResolvedFont_ok(&font) ? &font : NULL, 15,
                      sl_optional_u8_some(4));
}


/* Session 26: feed live values into WINGALF format/gauge/selected
 * objects every frame.  Previously DrawOptions overrides had no
 * live caller, so every %s/%d object rendered blank and every
 * gauge rendered its static tail value (0).  Object ids are the
 * disc window definitions (notes/session26_interface_audit.md). */
/* Session 29 item 5: WINGALF type-4 string tables via the
 * OrigStrings registry (_InitStrings + proven loaders; see
 * orig_strings.h).  Loaded once per archive; ptr index i
 * reads parsed[i-1] (proven _db_LoadStrings shift).  This
 * replaces the session-26 six-table cache, which silently
 * dropped every table past the sixth. */
static OrigStrings g_orig_strings;
static const WingalfArchive *g_orig_archive;
static bool main_orig_provider(void *ctx, int type, int index,
                               SlConstByteSpan *out) {
    return WingalfArchive_find_payload(
        (const WingalfArchive *)ctx, index, type, NULL, out);
}
static const OrigStrings *main_orig_strings(DrawContext *ctx) {
    if (!ctx || !ctx->archive) return NULL;
    if (g_orig_archive != ctx->archive) {
        OrigStrings_load(&g_orig_strings, main_orig_provider,
                         (void *)ctx->archive);
        g_orig_archive = ctx->archive;
    }
    return &g_orig_strings;
}
static const char *main_table_string(DrawContext *ctx, int table_id,
                                     int ptr_index) {
    return OrigStrings_get(main_orig_strings(ctx), table_id,
                           ptr_index);
}
static const char *main_table_or(DrawContext *ctx, int table_id,
                                 int ptr_index,
                                 const char *fallback) {
    return OrigStrings_or(main_orig_strings(ctx), table_id,
                          ptr_index, fallback);
}
static const char *main_phys_label(DrawContext *ctx, int ptr_index,
                                   const char *fallback) {
    const char *s = main_table_string(ctx, 1003, ptr_index);
    return s && s[0] ? s : fallback;
}
/* Session 48: display text for a genome discrete field.
 * Sources are the proven string-table entries the original
 * _UpdateAnimalGenome/_UpdatePlantGenome feed these format
 * objects (notes/session26_panel_map_draft.md), indexed by
 * the field's popup selection; the readable fallback list
 * covers a run with no WINGALF.  Pre-fix these format
 * objects were never fed and drew blank dropdowns.
 * tables/ptrs are per-selection (table 0 = fallback only,
 * e.g. Number Of Children, whose original DGROUP literals
 * are 1-char strings at stride 2). */
static void main_feed_genome_field(DrawContext *ctx, MainLoop *loop,
                                   MainPanel panel, int arrow_id,
                                   int display_id,
                                   const int *tables,
                                   const int *ptrs,
                                   const char *const *fallbacks,
                                   int count) {
    const int sel =
        MainLoop_value_popup_sel(loop, panel, arrow_id, NULL);
    if (sel < 1) return;
    int idx = sel - 1;
    if (idx >= count) idx = count - 1;
    const char *text = fallbacks[idx];
    if (tables[idx] > 0) {
        const char *s =
            main_table_string(ctx, tables[idx], ptrs[idx]);
        if (s && s[0]) text = s;
    }
    DrawOptions_set_text_override(&ctx->options, display_id, text);
}

/* --- Session 58: Phenotype / Orgot Variables / Gene Order --- */
static uint16_t main_le16(const uint8_t *p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}
static void main_put_le16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
typedef struct {
    bool valid, plant;
    int species, member;
    uint8_t *rec;   /* 38-byte member record */
    uint8_t *inner; /* animal only, stride 58 */
    uint8_t *proto; /* 1012-byte species proto */
} MainHiliteView;
/* Re-resolve the hilite identity (kind+species+number)
 * against the live member model; stored slot is a hint.
 * A dead/reused slot does not silently show another orgot. */
static MainHiliteView main_resolve_hilite(MainLoop *loop,
                                          const World *world) {
    MainHiliteView v;
    memset(&v, 0, sizeof v);
    if (!loop || !world || !loop->panel.hilite_valid) return v;
    v.plant = loop->panel.hilite_plant;
    v.species = loop->panel.hilite_species;
    const SlBytes *model = v.plant ? &world->plant_member_model
                                   : &world->animal_member_model;
    const U16Vec *species = v.plant ? &world->plant_member_species
                                    : &world->animal_member_species;
    const size_t count = model->size / 0x26;
    int found = -1;
    for (int pass = 0; pass < 2 && found < 0; ++pass) {
        for (size_t i = 0; i < count; ++i) {
            if (pass == 0 && (int)i != loop->panel.hilite_member)
                continue;
            if (i >= species->size ||
                species->data[i] != (uint16_t)v.species)
                continue;
            const uint8_t *m = model->data + i * 0x26;
            const int32_t num = (int32_t)(
                (uint32_t)m[4] | ((uint32_t)m[5] << 8) |
                ((uint32_t)m[6] << 16) | ((uint32_t)m[7] << 24));
            if ((m[8] & 1) && num == loop->panel.hilite_number) {
                found = (int)i;
                break;
            }
        }
    }
    if (found < 0) return v;
    v.member = found;
    v.rec = (uint8_t *)model->data + (size_t)found * 0x26;
    if (!v.plant &&
        (size_t)(found + 1) * 58 <= world->animal_inner_model.size)
        v.inner = (uint8_t *)world->animal_inner_model.data +
                  (size_t)found * 58;
    const Proto1012Vec *protos =
        v.plant ? &world->leaf_protos : &world->zoo_protos;
    if (v.species >= 0 && (size_t)v.species < protos->size)
        v.proto = protos->data[v.species].bytes;
    v.valid = v.proto != NULL && (v.plant || v.inner != NULL);
    return v;
}
static const char *main_str_or(DrawContext *ctx, int table, int ptr,
                               const char *fallback) {
    const char *s = main_table_string(ctx, table, ptr);
    return s && s[0] ? s : fallback;
}
/* _SetPhenoString 9:0x85a8 composed lines.  Animal table
 * 1005; plant table 1006 plus PlGene 1015 / AnGene 1011
 * fragments.  Arg order from the push sequence; empty
 * DGROUP args contribute nothing. */
static void main_pheno_lines(DrawContext *ctx, const uint8_t *proto,
                             bool plant, char lines[3][160]) {
    const int b0 = proto[0x3f0], b1 = proto[0x3f1], b2 = proto[0x3f2];
    if (!plant) {
        const PhenoBucket bk = pheno_animal_first_bucket(b0);
        snprintf(lines[0], 160, "%s %s",
                 main_str_or(ctx, 1005, bk.sub > 0 ? bk.sub : 1, ""),
                 main_str_or(ctx, 1005, bk.group > 0 ? bk.group : 4,
                             ""));
        int g = 10 + b1 / 5; if (g > 13) g = 13;
        int sub = 14 + b1 % 5; if (sub > 18) sub = 18;
        snprintf(lines[1], 160, "%s %s",
                 main_str_or(ctx, 1005, g, ""),
                 main_str_or(ctx, 1005, sub, ""));
        snprintf(lines[2], 160, "%s %s",
                 main_str_or(ctx, 1005, 19 + (b2 % 3 > 2 ? 2 : b2 % 3),
                             ""),
                 main_str_or(ctx, 1005, b2 >= 3 ? 23 : 22, ""));
    } else {
        int g = 7 + b0 / 2; if (g > 10) g = 10;
        snprintf(lines[0], 160, "%s %s %s",
                 main_str_or(ctx, 1006, (b0 % 2) ? 1 : 2, ""),
                 main_str_or(ctx, 1015, g, ""),
                 main_str_or(ctx, 1011, 1, ""));
        int g2 = 4 + b1 / 6; if (g2 > 6) g2 = 6;
        const int rem = b1 % 6;
        snprintf(lines[1], 160, "%s %s %s",
                 main_str_or(ctx, 1006, rem < 3 ? 6 : 13, ""),
                 main_str_or(ctx, 1006, 3 + rem % 3, ""),
                 main_str_or(ctx, 1015, g2, ""));
        const int rem2 = b2 % 4;
        const int an = (rem2 == 0 || rem2 == 1) ? 0x1e : 0x1d;
        const int si = (rem2 == 0 || rem2 == 2) ? 10 : 11;
        snprintf(lines[2], 160, "%s %s %s %s %s",
                 main_str_or(ctx, 1006, b2 >= 4 ? 8 : 7, ""),
                 main_str_or(ctx, 1006, 9, ""),
                 main_str_or(ctx, 1011, an, ""),
                 main_str_or(ctx, 1006, si, ""),
                 main_str_or(ctx, 1006, 12, ""));
    }
}
/* Variables gauge value/max (draw bodies 9:0x746c/0x795e).
 * Returns field kind for writeback, or -1. */
enum { MV_Health, MV_Food, MV_Water, MV_Radiation, MV_Height,
       MV_Weight, MV_Age, MV_Forage, MV_Gestation };
static int main_variables_gauge(const World *world,
                                const MainHiliteView *v,
                                int object_id, int *value,
                                int *max) {
    const uint8_t *m = v->rec;
    int kind = -1;
    if (!v->plant) {
        switch (object_id) {
            case 0x1e0a: kind = MV_Health; break;
            case 0x1e0b: kind = MV_Food; break;
            case 0x1e0c: kind = MV_Water; break;
            case 0x1e0d: kind = MV_Radiation; break;
            case 0x1e0e: kind = MV_Height; break;
            case 0x1e0f: kind = MV_Weight; break;
            case 0x1e10: kind = MV_Age; break;
            case 0x1e1e: kind = MV_Forage; break;
            case 0x1e1f: kind = MV_Gestation; break;
            default: return -1;
        }
    } else {
        switch (object_id) {
            case 0x2709: kind = MV_Health; break;
            case 0x270a: kind = MV_Food; break;
            case 0x270b: kind = MV_Water; break;
            case 0x270c: kind = MV_Radiation; break;
            case 0x270d: kind = MV_Height; break;
            case 0x270e: kind = MV_Weight; break;
            case 0x270f: kind = MV_Age; break;
            default: return -1;
        }
    }
    *value = 0;
    *max = 1;
    switch (kind) {
        case MV_Health:
            *value = (main_le16(m + 0xa) + 0x80) >> 8;
            *max = m[0x1e];
            break;
        case MV_Food:
            *value = (main_le16(m + 0xc) + 0x80) >> 8;
            *max = m[0x1c];
            break;
        case MV_Water:
            *value = (main_le16(m + 0x10) + 0x80) >> 8;
            *max = m[0x1d];
            break;
        case MV_Radiation:
            *value = m[9];
            *max = 0x100;
            break;
        case MV_Height:
            *value = (main_le16(m + 0x14) + 0x80) >> 8;
            *max = get_height_gene_val(m + 0x1c - 0x1c + 0x1c);
            /* gene head at member+0x1c; accessor reads
             * rec[0x1f] of the head-relative record the
             * engine passes -- see note in history. */
            *max = m[0x1f] ? m[0x1f] : 1;
            break;
        case MV_Weight:
            *value = main_le16(m + 0xe);
            *max = main_le16(m + 0x12);
            break;
        case MV_Age: {
            *value = main_le16(m + 0x16);
            if (v->plant) {
                int32_t a = 0, b = 0;
                get_plant_age_params(m, &a, &b);
                *max = (int)b;
            } else {
                int32_t a = 0, b = 0, c = 0;
                get_animal_age_params(
                    m, v->inner,
                    (uint8_t)world->state.gLifeSpanExp, &a, &b, &c);
                *max = (int)a;
            }
            break;
        }
        case MV_Forage:
            *value = 0; /* dead in original: never set */
            *max = 1;
            break;
        case MV_Gestation:
            *value = v->inner ? main_le16(v->inner + 4) : 0;
            *max = v->inner ? get_gestation_time_gene_val(v->inner)
                            : 1;
            break;
    }
    if (*max < 1) *max = 1;
    return kind;
}

static void main_feed_panel_overrides(DrawContext *ctx,
                                      MainLoop *loop,
                                      const World *world,
                                      bool have_world) {
    if (!loop) return;
    DrawOptions *o = &ctx->options;
    char buf[160];
    const bool plant_mode = loop->panel.bio.plant_mode;
    const SpeciesRecordVec *records =
        have_world ? (plant_mode ? &world->plant_records
                                : &world->animal_records)
                   : NULL;
    int selected = loop->panel.bio.species_index;
    if (records && selected < 0 && records->size > 0) selected = 0;
    const char *sel_name =
        records && selected >= 0 && selected < (int)records->size
            ? sl_string_cstr(&records->data[selected].name)
            : "";
    /* Ribbon A/P + layer toggles selected state. */
    DrawOptions_set_selected_override(o, 0x320, plant_mode);
    DrawOptions_set_selected_override(o, 0x321, !plant_mode);
    DrawOptions_set_selected_override(o, 0x420, plant_mode);
    DrawOptions_set_selected_override(o, 0x41f, !plant_mode);
    /* Pause face: selected = paused. */
    {
        const bool paused = loop->input &&
                            loop->input->state.sim_speed == 0;
        DrawOptions_set_selected_override(o, 0x325, paused);
        DrawOptions_set_selected_override(o, 0x404, paused);
    }
    /* Rename display: lab name wins when it owns the selection. */
    if (loop->panel.lab_name_species == selected &&
        loop->panel.lab_name_plant == plant_mode &&
        loop->panel.lab_species_name[0])
        sel_name = loop->panel.lab_species_name;
    if (have_world) {
        const SimState *st = &world->state;
        /* Session 53: Evaluation pictures 0x1503..0x1512
         * visible == selectable == ds:0x748a+2*i
         * (_UpdateEvaluation 10:0xdb9a.., both
         * _win_SetObjVisibleState and
         * _win_SetObjSelectableState).  Recomputed here
         * because this feed runs before sync_panel_data;
         * the override removes the bitmap and its hit rect
         * together, so absent groups are neither drawn nor
         * clickable. */
        {
            int32_t values[18];
            int16_t visible[16];
            memcpy(visible, world->eval_visible,
                   sizeof visible);
            evaluation_group_counts(
                (int16_t (*)[8])world->plant_diversity,
                (int16_t *)world->animal_move_diversity,
                (int16_t *)world->animal_food_diversity,
                values, visible);
            for (int i = 0; i < 16; ++i)
                DrawOptions_set_visible_override(
                    o, 0x1503 + i, visible[i] != 0);
        }
        /* Map ribbon ON/OFF captions (session 26 ribbon map):
         * gradient five 0x310-0x314, independent seven
         * 0x30b,0x30c,0x309,0x30a,0x30d,0x30e,0x30f. */
        {
            const struct { int id; int flag; } kCaps[] = {
                {0x310, st->gMapSoilOn}, {0x311, st->gMapKrillOn},
                {0x312, st->gMapTempOn}, {0x313, st->gMapMoistOn},
                {0x314, st->gMapHillOn}, {0x30b, st->gMapBioOn},
                {0x30c, st->gMapH20On}, {0x309, st->gMapRockOn},
                {0x30a, st->gMapPoisonOn},
                {0x30d, st->gMapMutagenOn},
                {0x30e, st->gMapFoodOn}, {0x30f, st->gMapTrailOn},
                {0x405, st->gTempEditOnBool},
                {0x406, st->gMoistEditOnBool},
                {0x407, st->gHillEditOnBool},
                /* Session 49: bio/water captions were never
                 * fed, so they read OFF while their bools
                 * default on. */
                {0x408, st->gBioSelectEditOnBool},
                {0x409, st->gWaterEditOnBool},
            };
            for (size_t i = 0; i < sizeof kCaps / sizeof kCaps[0];
                 ++i)
                DrawOptions_set_selected_override(
                    o, kCaps[i].id, kCaps[i].flag != 0);
            /* Gradient legend picture (_ProcRibbonEvent
             * _win_SetObjBitmap(0x31b, ...)): soil 7350,
             * krill 7351, temp 7352, moist 7353, hill 7354;
             * no gradient layer = invisible.  Session 29
             * item 5 (7351-7354 were unwired). */
            {
                const int legend =
                    st->gMapSoilOn ? 7350
                    : st->gMapKrillOn ? 7351
                    : st->gMapTempOn ? 7352
                    : st->gMapMoistOn ? 7353
                    : st->gMapHillOn ? 7354
                                     : -1;
                DrawOptions_set_bitmap_override(o, 0x31b, legend);
            }
        }
        /* Session 49: edit-ribbon tool name object 0x431
         * (_gToolStringPtrs[_editToolStrIndex], table 1021;
         * 22 = No Tool).  It was never fed, so the ribbon
         * showed a blank where the tool name belongs; the
         * status line already showed it. */
        if (loop->input) {
            int idx = loop->input->state.edit_tool_str_index;
            if (idx < 1 || idx > 22) idx = 22;
            const char *tn = main_table_string(ctx, 1021, idx);
            DrawOptions_set_text_override(
                o, 0x431, tn && tn[0] ? tn : "No Tool");
        }
        /* Biology Lab (win 12) + Species Lab (win 13). */
        /* _OpenBiologyLab title/goto kind words are
         * _gMiscStringPtrs ptr34/35 (Animal/Plant), not the
         * gene table (session 30 item 2 correction). */
        snprintf(buf, sizeof buf, "%s - %s",
                 main_table_or(ctx, 1007, 1, "The Biology Lab"),
                 plant_mode
                     ? main_table_or(ctx, 1008, 35, "Plant")
                     : main_table_or(ctx, 1008, 34, "Animal"));
        DrawOptions_set_text_override(o, 0xc01, buf);
        /* _gMiscStringPtrs ptr15 when nothing is selected
         * (_ProcBiologyLab/_UpdateRibbonSpeciesSelected). */
        DrawOptions_set_text_override(
            o, 0xc0d,
            sel_name[0]
                ? sel_name
                : main_table_or(ctx, 1008, 15, "No Selection"));
        snprintf(buf, sizeof buf, "Goto Biology Lab:\n%s",
                 plant_mode
                     ? main_table_or(ctx, 1008, 34, "Animal")
                     : main_table_or(ctx, 1008, 35, "Plant"));
        DrawOptions_set_text_override(o, 0xc05, buf);
        snprintf(buf, sizeof buf, "%s Lab", sel_name);
        DrawOptions_set_text_override(o, 0xd01, buf);
        snprintf(buf, sizeof buf, "Name: %s",
                 loop->panel.lab_rename_active
                     ? loop->panel.lab_rename_text
                     : sel_name);
        DrawOptions_set_text_override(o, 0xd02, buf);
        if (loop->panel.lab_gauges_loaded) {
            DrawOptions_set_gauge_value(
                o, 0xd35,
                loop->panel.lab_gauges.radiation * 1024 / 255);
            DrawOptions_set_gauge_value(
                o, 0xd36, loop->panel.lab_gauges.speciation * 1024 / 255);
            DrawOptions_set_gauge_value(
                o, 0xd37, loop->panel.lab_gauges.ga * 1024 / 255);
        }
        /* Climate Lab (win 19): peak-season names + gauges. */
        static const char *kSeasons[4] = {"Summer", "Fall",
                                          "Winter", "Spring"};
        /* Season names: _gPlGeneStringPtrs (1015) ptrs 11-14,
         * same table _ProcPlantGenome/_ProcClimateLab popup 38
         * labels come from. */
        DrawOptions_set_text_override(
            o, 0x1307,
            main_table_or(ctx, 1015,
                          11 + ((st->gYearDayLenPeak >> 6) & 3),
                          kSeasons[(st->gYearDayLenPeak >> 6) & 3]));
        DrawOptions_set_text_override(
            o, 0x130a,
            main_table_or(ctx, 1015,
                          11 + ((st->gYearRainfallPeak >> 6) & 3),
                          kSeasons[(st->gYearRainfallPeak >> 6) & 3]));
        DrawOptions_set_text_override(
            o, 0x130e,
            main_table_or(ctx, 1015,
                          11 + ((st->gYearTempPeak >> 6) & 3),
                          kSeasons[(st->gYearTempPeak >> 6) & 3]));
        /* Peak labels are drawn under _PmForeColor(0xd) in
         * _OpenClimateLab/_UpdateClimateLab (session 29
         * item 6). */
        DrawOptions_set_text_color_override(o, 0x1307, 0xd);
        DrawOptions_set_text_color_override(o, 0x130a, 0xd);
        DrawOptions_set_text_color_override(o, 0x130e, 0xd);
        DrawOptions_set_gauge_value(o, 0x131a,
                                    st->gYearDayLenVar * 1024 / 255);
        DrawOptions_set_gauge_value(o, 0x131b,
                                    st->gYearRainfallVar * 1024 / 255);
        DrawOptions_set_gauge_value(o, 0x131c,
                                    st->gYearTempVar * 1024 / 255);
        /* 0x1316 is the graph x-axis end: _OpenClimateLab sets
         * it from _gDaysPerYear directly (session 29 item 6);
         * the exponent form is only a guard for a zero field. */
        snprintf(buf, sizeof buf, "%d",
                 st->gDaysPerYear > 0
                     ? (int)st->gDaysPerYear
                     : 1 << (st->gDaysPerYearExp > 0 &&
                                     st->gDaysPerYearExp < 16
                                 ? st->gDaysPerYearExp
                                 : 6));
        DrawOptions_set_text_override(o, 0x1316, buf);
        /* Populate (win 6) + Build World (win 2). */
        {
            const SpeciesRecordVec *pr =
                loop->panel.populate_plant
                    ? &world->plant_records
                    : &world->animal_records;
            const int ps = loop->panel.populate_species;
            DrawOptions_set_text_override(
                o, 0x60a,
                ps >= 0 && ps < (int)pr->size
                    ? sl_string_cstr(&pr->data[ps].name)
                    : "(none)");
            snprintf(buf, sizeof buf, "%d",
                     loop->panel.populate_count);
            DrawOptions_set_text_override(o, 0x60b, buf);
        }
        {
            /* Session 61 Speciate 0x902 "%s #%d" / 0x909 "%s"
             * (_ShowSpeciateDLOG format strings). */
            const SpeciesRecordVec *sr =
                loop->panel.speciate_plant
                    ? &world->plant_records
                    : &world->animal_records;
            const int src = loop->panel.speciate_source;
            const int tgt = loop->panel.speciate_target;
            char sbuf[96];
            snprintf(sbuf, sizeof sbuf, "%s #%d",
                     src >= 0 && src < (int)sr->size
                         ? sl_string_cstr(&sr->data[src].name)
                         : "(none)",
                     (int)loop->panel.hilite_number);
            DrawOptions_set_text_override(o, 0x902, sbuf);
            {
                char rbuf[16];
                snprintf(rbuf, sizeof rbuf, "%d",
                         loop->panel.rod_max_iter);
                DrawOptions_set_text_override(o, 0x3505, rbuf);
            }
            DrawOptions_set_text_override(
                o, 0x909,
                tgt >= 0 && tgt < (int)sr->size
                    ? sl_string_cstr(&sr->data[tgt].name)
                    : "(none)");
        }
        {
            /* Session 56: pending name text (seeded from the
             * world name), cursor while editing. */
            char name_buf[72];
            snprintf(name_buf, sizeof name_buf, "%s%s",
                     loop->panel.world_name_seeded
                         ? loop->panel.world_name_text
                         : (world->world_name.size
                                ? sl_string_cstr(&world->world_name)
                                : "New World"),
                     loop->panel.world_name_editing ? "_" : "");
            DrawOptions_set_text_override(o, 0x226, name_buf);
        }
        /* Build World gauges (0..0x40 stored x16). */
        DrawOptions_set_gauge_value(o, 0x21d, st->gRegionalPct * 16);
        DrawOptions_set_gauge_value(o, 0x21c, st->gTempPct * 16);
        DrawOptions_set_gauge_value(o, 0x21e, st->gHumidPct * 16);
        DrawOptions_set_gauge_value(o, 0x21f, st->gWaterPct * 16);
        DrawOptions_set_gauge_value(o, 0x220, st->gMountainsPct * 16);
        DrawOptions_set_gauge_value(o, 0x221, st->gToxinsPct * 16);
        DrawOptions_set_gauge_value(o, 0x222, st->gMutagensPct * 16);
        DrawOptions_set_gauge_value(o, 0x223, st->gFoodPct * 16);
        DrawOptions_set_gauge_value(o, 0x224, st->gWallsPct * 16);
        DrawOptions_set_gauge_value(
            o, 0x1078, st->gErosionFactor * 1024 / 255);
        {
            static const int kBuildIds[9] = {0x21c, 0x21d, 0x21e,
                0x21f, 0x220, 0x221, 0x222, 0x223, 0x224};
            for (int i = 0; i < 9; ++i)
                if (loop->panel.build_gauges[i] >= 0)
                    DrawOptions_set_gauge_value(
                        o, kBuildIds[i],
                        loop->panel.build_gauges[i] * 16);
            DrawOptions_set_selected_override(
                o, 0x20d, loop->panel.world_size_code == 0);
            DrawOptions_set_selected_override(
                o, 0x20e, loop->panel.world_size_code == 1);
            DrawOptions_set_selected_override(
                o, 0x20f, loop->panel.world_size_code == 4);
            DrawOptions_set_selected_override(
                o, 0x210, loop->panel.world_size_code == 0x10);
            /* Session 30 item 1: World Building Options
             * (win 32): pending toggles as format text
             * (Show Steps _gMiscStringPtrs[36/37], Lake Size
             * _gWorldStringPtrs[51/52]) + things radio. */
            DrawOptions_set_text_override(
                o, 0x2002,
                main_table_or(ctx, 1008,
                              loop->panel.opt_show_steps != 0
                                  ? 36
                                  : 37,
                              loop->panel.opt_show_steps != 0
                                  ? "Yes"
                                  : "No"));
            DrawOptions_set_text_override(
                o, 0x2003,
                main_table_or(ctx, 1009,
                              loop->panel.opt_make_lakes == 1
                                  ? 51
                                  : 52,
                              loop->panel.opt_make_lakes == 1
                                  ? "Large"
                                  : "Small"));
            for (int i = 0; i < 5; ++i)
                DrawOptions_set_selected_override(
                    o, 0x2004 + i,
                    loop->panel.opt_things == i + 1);
            DrawOptions_set_selected_override(
                o, 0x602, loop->panel.populate_mode == 9);
            DrawOptions_set_selected_override(
                o, 0x603, loop->panel.populate_mode == 10);
            DrawOptions_set_selected_override(
                o, 0x604, loop->panel.populate_mode == 11);
            DrawOptions_set_selected_override(
                o, 0x605, loop->panel.populate_placement == 0x12);
            DrawOptions_set_selected_override(
                o, 0x606, loop->panel.populate_placement == 0x13);
            DrawOptions_set_selected_override(
                o, 0x607, loop->panel.populate_placement == 0x18);
        }
        /* Census graph % axis labels: _DrawLabels feeds
         * table 1012 ptr9-14 to objects 0x1426-0x142b
         * (session 30 item 2). */
        {
            static const char *kPct[6] = {"0%", "20%", "40%",
                                          "60%", "80%", "100%"};
            for (int i = 0; i < 6; ++i)
                DrawOptions_set_text_override(
                    o, 0x1426 + i,
                    main_table_or(ctx, 1012, 9 + i, kPct[i]));
        }
        /* Mortality (win 24, session 43): species box 0x1805
         * from gMort* state (_FillInSpeciesBox as called from
         * _Open/_UpdateCensusMortality: all-down -> table 1016
         * ptr13/14, else species name, else table 1008 ptr15);
         * All Deaths 0x1802 selected when gMortAllDeathsUp == 0,
         * Who's Eating Me 0x1803 when != 0, group-5 labels
         * 0x180d..0x1820 visible only in All Deaths mode
         * (_OpenCensusMortality); latest-group cause counts
         * feed format objects 0x181b..0x1820 (cause 5..0).
         * Population (win 25): All Plants 0x1902 / All Animals
         * 0x1903 selected from gCensusPopAnimalsDown
         * (_OpenCensusPopulation); label 0x1904 is the selected
         * species' population or the kind total. */
        {
            const bool mort_animal = st->gMortAnimalDown != 0;
            const SpeciesRecordVec *mort_records =
                mort_animal ? &world->animal_records
                            : &world->plant_records;
            const int mort_species = st->gMortSelectedSpecies;
            DrawOptions_set_text_override(
                o, 0x1805,
                st->gMortAllDown != 0
                    ? main_table_or(ctx, 1016, mort_animal ? 13 : 14,
                                    mort_animal ? "All Animals"
                                                : "All Plants")
                : mort_species >= 0 &&
                          mort_species < (int)mort_records->size
                    ? sl_string_cstr(
                          &mort_records->data[mort_species].name)
                    : main_table_or(ctx, 1008, 15, "No Selection"));
            const bool chart = st->gMortAllDeathsUp == 0;
            DrawOptions_set_selected_override(o, 0x1802, chart);
            DrawOptions_set_selected_override(o, 0x1803, !chart);
            for (int obj = 0x180d; obj <= 0x1820; ++obj)
                DrawOptions_set_visible_override(o, obj, chart);
            CensusLiveInput live;
            CensusLiveInput_init(&live);
            live.state = (SimState *)st;
            for (int i = 0; i < 32; ++i) {
                live.zoo[i] =
                    (size_t)i < world->zoo_protos.size
                        ? ((World *)world)->zoo_protos.data[i].bytes
                        : NULL;
                live.leaf[i] =
                    (size_t)i < world->leaf_protos.size
                        ? ((World *)world)->leaf_protos.data[i].bytes
                        : NULL;
            }
            CensusSpeciesGridData mort;
            census_live_mortality(&live, &mort);
            for (int j = 0; j < 6; ++j) {
                snprintf(buf, sizeof buf, "%lu",
                         (unsigned long)mort.cause[4][5 - j]);
                DrawOptions_set_text_override(o, 0x181b + j, buf);
            }
            const bool pop_animal = st->gCensusPopAnimalsDown != 0;
            DrawOptions_set_selected_override(o, 0x1902, !pop_animal);
            DrawOptions_set_selected_override(o, 0x1903, pop_animal);
            snprintf(buf, sizeof buf, "%lu",
                     (unsigned long)census_live_population_label(
                         &live, pop_animal, st->gPopSelectedSpecies));
            DrawOptions_set_text_override(o, 0x1904, buf);
        }
        /* Attractor (win 23, session 42): axis labels 0x170d
         * (X) / 0x170e (Y) are the scale helper's label values
         * (_UpdateCensusAttractor feeds ds:0x72d6/da); Days
         * 0x1706 / Years 0x1707 selected follows
         * _gAttractDaysDown (_OpenCensusAttractor).  Recomputed
         * here because the feed runs before sync_panel_data. */
        {
            CensusLiveInput live;
            CensusLiveInput_init(&live);
            live.state = (SimState *)st;
            for (int i = 0; i < 32; ++i) {
                live.zoo[i] =
                    (size_t)i < world->zoo_protos.size
                        ? ((World *)world)->zoo_protos.data[i].bytes
                        : NULL;
                live.leaf[i] =
                    (size_t)i < world->leaf_protos.size
                        ? ((World *)world)->leaf_protos.data[i].bytes
                        : NULL;
            }
            bool x_plant;
            int x_species, y_species;
            main_attractor_args(loop, world, &x_plant, &x_species,
                                &y_species);
            CensusAttractorData attr;
            census_live_attractor(&live, x_plant, x_species,
                                  y_species, &attr, NULL, NULL);
            snprintf(buf, sizeof buf, "%lu",
                     (unsigned long)attr.x_label);
            DrawOptions_set_text_override(o, 0x170d, buf);
            snprintf(buf, sizeof buf, "%lu",
                     (unsigned long)attr.y_label);
            DrawOptions_set_text_override(o, 0x170e, buf);
            DrawOptions_set_selected_override(
                o, 0x1706, st->gAttractDaysDown != 0);
            DrawOptions_set_selected_override(
                o, 0x1707, st->gAttractDaysDown == 0);
        }
        /* Gene Pool (win 22) text (session 40): continuous-gene
         * row labels, discrete-gene header + allele labels,
         * species box and colour button, all from the lifted
         * _DrawAllGeneStrings/_DrawAlleleStrings/
         * _FillInSpeciesBox/_OpenCensusGenePool sources (see
         * census_graph.h).  Kind/selection are the original
         * gGene* state, not the BioLab selection.  Fallbacks
         * are reconstructed generic labels for absent data;
         * the panel itself needs WINGALF to open. */
        {
            const bool gene_animal = st->gGeneAnimalDown != 0;
            for (int gene = 0; gene < 9; ++gene) {
                const int obj = gene == 0 ? 0x160e : 0x1610 + gene;
                const int sel = gene_animal
                                    ? st->gCGeneSelAnimal[gene]
                                    : st->gCGeneSelPlant[gene];
                CensusGeneString gs;
                char fallback[16];
                snprintf(fallback, sizeof fallback, "Gene %d",
                         gene + 1);
                DrawOptions_set_text_override(
                    o, obj,
                    census_genepool_continuous_string(gene_animal,
                                                      sel, &gs)
                        ? main_table_or(ctx, gs.table, gs.ptr,
                                        fallback)
                        : fallback);
            }
            CensusGeneString allele[7];
            const int dsel = gene_animal ? st->gDgeneSelAnimal
                                         : st->gDgeneSelPlant;
            if (census_genepool_allele_strings(gene_animal, dsel,
                                               allele)) {
                for (int i = 0; i < 7; ++i) {
                    const int obj = i == 0 ? 0x162a : 0x162c + i;
                    DrawOptions_set_text_override(
                        o, obj,
                        allele[i].table
                            ? main_table_or(ctx, allele[i].table,
                                            allele[i].ptr,
                                            i == 0 ? "Alleles" : "")
                            : allele[i].literal);
                }
            }
            /* Species box 0x1609 (_FillInSpeciesBox 5:0x7af4
             * as called from _OpenCensusGenePool): all-down ->
             * table 1016 ptr13/14, else the species proto name,
             * else table 1008 ptr15. */
            const SpeciesRecordVec *gene_records =
                gene_animal ? &world->animal_records
                            : &world->plant_records;
            const int gene_species = st->gGeneSpeciesNum;
            DrawOptions_set_text_override(
                o, 0x1609,
                st->gGeneAllDown != 0
                    ? main_table_or(ctx, 1016,
                                    gene_animal ? 13 : 14,
                                    gene_animal ? "All Animals"
                                                : "All Plants")
                : gene_species >= 0 &&
                          gene_species < (int)gene_records->size
                    ? sl_string_cstr(
                          &gene_records->data[gene_species].name)
                    : main_table_or(ctx, 1008, 15, "No Selection"));
            /* Colour button 0x1607 (_OpenCensusGenePool
             * 10:0xb5ca): gColorButtonUp -> table 1008 ptr37,
             * unselected, explanation picture 0x1603 visible;
             * else ptr36, selected, picture 0x1602 visible.
             * Fallback words corrected session 41: ptr36 is
             * the colour-mode ("Yes") text. */
            DrawOptions_set_text_override(
                o, 0x1607,
                main_table_or(ctx, 1008,
                              st->gColorButtonUp != 0 ? 37 : 36,
                              st->gColorButtonUp != 0 ? "No"
                                                      : "Yes"));
            DrawOptions_set_selected_override(
                o, 0x1607, st->gColorButtonUp == 0);
            DrawOptions_set_visible_override(
                o, 0x1602, st->gColorButtonUp == 0);
            DrawOptions_set_visible_override(
                o, 0x1603, st->gColorButtonUp != 0);
            /* Title 0x1604 (_UpdateCensusGenePool 10:0xb7b6):
             * the object's own format fed the population
             * total ds:0x713a.  Reconstructed format fallback
             * only (panel needs WINGALF to open).  Computed
             * here when the panel is active because the feed
             * runs before sync_panel_data in the frame.
             * Allele percent signs 0x1642..0x1647
             * (_DrawAlleleGraph 10:0xa06e tail): table 1013
             * ptr18 in colour 0xd when the allele is present
             * in the shown proto and its bucket is non-zero,
             * cleared otherwise. */
            {
                uint16_t bins[9][32];
                uint32_t total = 0, allele_total = 0;
                uint8_t marker[9];
                bool marker_valid = false;
                uint32_t counts[6] = {0};
                bool present[6] = {false};
                if (MainLoop_active_panel(loop) ==
                    MainPanel_CensusGenePool) {
                    const int dgene = gene_animal
                                          ? st->gDgeneSelAnimal
                                          : st->gDgeneSelPlant;
                    World_genepool_panel(
                        (World *)world, gene_animal,
                        st->gGeneAllDown != 0, gene_species,
                        gene_animal ? st->gCGeneSelAnimal
                                    : st->gCGeneSelPlant,
                        dgene >= 1 ? dgene : 1, bins, &total,
                        marker, &marker_valid, counts,
                        &allele_total, present);
                }
                char title[64];
                snprintf(title, sizeof title, "Population %lu",
                         (unsigned long)total);
                DrawOptions_set_text_override(o, 0x1604, title);
                for (int i = 0; i < 6; ++i) {
                    DrawOptions_set_text_override(
                        o, 0x1642 + i,
                        present[i] && counts[i] > 0
                            ? main_table_or(ctx, 1013, 18, "%")
                            : "");
                    DrawOptions_set_text_color_override(
                        o, 0x1642 + i, 0xd);
                }
            }
        }
        /* Evaluation (win 21) table-1020 text (session 30
         * item 2): labels ptr22-24, rating title ptr1-21 by
         * score/change bands, hint ptr65 (no life) / ptr44
         * (stats off) / ptr42 (click pictures).  Status
         * phrases ptr45-75 remain remainder. */
        {
            CensusEvaluationData *ev =
                &loop->panel.census_data.evaluation;
            const int rating = census_evaluation_rating_ptr(
                ev->score, ev->percent_change);
            ev->score_label =
                main_table_or(ctx, 1020, 22, "Score:");
            ev->rating_label =
                main_table_or(ctx, 1020, 23, "Rating:");
            ev->status_label =
                main_table_or(ctx, 1020, 24, "Status:");
            /* No verbatim titles without the user's data. */
            ev->rating_title =
                main_table_or(ctx, 1020, rating, "(unrated)");
            /* Draw helper 10:0xef70 branches (session 54):
             * status value is ptr44 when stats recording is
             * off (checked first), else ptr65 when no life,
             * else the ds:0x74f6 phrase from the lifted
             * 10:0xe1be producer (session 55; NULL only
             * before the first evaluation update or
             * without the user's string table).
             * The ptr42 hint line shows whenever life is
             * present, regardless of stats; no life blanks
             * the line. */
            const bool no_life =
                World_animal_alive(world) == 0 &&
                World_plant_alive(world) == 0;
            ev->status_text =
                st->gAllStatsOn == 0
                    ? main_table_or(ctx, 1020, 44,
                                    "Record All Stats is off.")
                : no_life ? main_table_or(ctx, 1020, 65,
                                          "Please add some life!")
                          : main_table_string(
                                ctx, 1020,
                                world->eval_status_ptr);
            ev->hint =
                no_life ? NULL
                        : main_table_or(
                              ctx, 1020, 42,
                              "Click on pictures for more info");
        }
        /* Laws of Physics (win 16): qualitative labels from
         * table 1003 (fallback words), correct row fields. */
        {
            static const char *kGen[5] = {"Tiny", "Low", "Medium",
                                          "High", "Huge"};
            static const int kGenPtr[5] = {0xc, 0xd, 1, 0xe, 0xf};
            static const int kRevPtr[5] = {0xf, 0xe, 1, 0xd, 0xc};
            struct { int id; int idx; const int *ptrs; } rows[] = {
                {0x1002, st->gSwimCostExp, kGenPtr},
                {0x1006, st->gWalkCostExp, kGenPtr},
                {0x1009, st->gClimbCostExp, kGenPtr},
                {0x100c, st->gFlyCostExp, kGenPtr},
                {0x1010, st->gAnimalFoodValueExp, kGenPtr},
                {0x1013, st->gPlantFoodValueExp, kGenPtr},
                {0x1016, st->gFilterFoodValueExp, kGenPtr},
                {0x1019, st->gFruitFoodValueExp, kGenPtr},
                {0x101c, st->gNectarFoodValueExp, kGenPtr},
                {0x101f, st->gSeedsFoodValueExp, kGenPtr},
                {0x102e, st->gPreGestationCostExp - 3, kRevPtr},
                {0x1031, st->gPreGrowthCostExp - 9, kRevPtr},
                {0x1034, st->gHealingCostExp, kGenPtr},
                {0x1039, st->gToxinHealthCostExp - 7, kGenPtr},
                {0x103d, st->gPlagueHealthCostExp - 7, kGenPtr},
                {0x1040, st->gOldAgeHealthCostExp - 7, kGenPtr},
                {0x1043, st->gCrowdingHealthCostExp - 7, kGenPtr},
                {0x1046, st->gBattleHealthCostExp - 7, kGenPtr},
                {0x104a, st->gPlantFoodFactor - 8, kGenPtr},
                {0x104d, st->gPlantEvapFactor - 4, kGenPtr},
            };
            for (size_t i = 0; i < sizeof rows / sizeof rows[0];
                 ++i) {
                int idx = rows[i].idx;
                if (idx < 0) idx = 0;
                if (idx > 4) idx = 4;
                const char *fb = rows[i].ptrs == kRevPtr
                                     ? kGen[4 - idx] : kGen[idx];
                DrawOptions_set_text_override(
                    o, rows[i].id,
                    main_phys_label(ctx, rows[i].ptrs[idx], fb));
            }
            /* Animal limit 1..6 = 50..1600, else Unlimited. */
            {
                static const char *kLim[6] = {"50", "100", "200",
                                              "400", "800", "1600"};
                const int f = st->gAnimalNumFactor;
                DrawOptions_set_text_override(
                    o, 0x105e,
                    f >= 1 && f <= 6
                        ? kLim[f - 1]
                        : main_phys_label(ctx, 0x24, "Unlimited"));
            }
            /* Plant limit factor values -> table 0x1b..0x21. */
            {
                static const int kVals[7] = {127, 63, 31, 15,
                                             7, 3, 1};
                const char *label = NULL;
                for (int i = 0; i < 7; ++i)
                    if (st->gPlantNumFactor == kVals[i])
                        label = main_phys_label(ctx, 0x1b + i,
                                                "Limited");
                if (!label)
                    label = main_phys_label(ctx, 0x24, "Unlimited");
                DrawOptions_set_text_override(o, 0x1064, label);
            }
            /* Mutation -1/0/2/4/6/8 -> Zero..Huge. */
            {
                static const int kMut[6] = {-1, 0, 2, 4, 6, 8};
                static const int kMutPtr[6] = {0x22, 0xc, 0xd,
                                               1, 0xe, 0xf};
                static const char *kMutFb[6] = {"Zero", "Tiny",
                    "Low", "Medium", "High", "Huge"};
                int idx = 3;
                for (int i = 0; i < 6; ++i)
                    if (st->gMutationExp == kMut[i]) idx = i;
                DrawOptions_set_text_override(
                    o, 0x1061,
                    main_phys_label(ctx, kMutPtr[idx], kMutFb[idx]));
            }
            /* Lifespan Brief/Short/Med/Long/Longer. */
            {
                static const int kPtr[5] = {2, 3, 1, 4, 5};
                static const char *kFb[5] = {"Brief", "Short",
                    "Medium", "Long", "Longer"};
                int idx = st->gLifeSpanExp;
                if (idx < 0) idx = 0;
                if (idx > 4) idx = 4;
                DrawOptions_set_text_override(
                    o, 0x106d, main_phys_label(ctx, kPtr[idx],
                                               kFb[idx]));
            }
            snprintf(buf, sizeof buf, "%d %s",
                     1 << (st->gTicksPerDayExp >= 0 &&
                                   st->gTicksPerDayExp < 16
                               ? st->gTicksPerDayExp : 5),
                     main_phys_label(ctx, 0x17, "ticks"));
            DrawOptions_set_text_override(o, 0x106a, buf);
            snprintf(buf, sizeof buf, "%d %s",
                     1 << (st->gDaysPerYearExp >= 0 &&
                                   st->gDaysPerYearExp < 16
                               ? st->gDaysPerYearExp : 4),
                     main_phys_label(ctx, 0x18, "days"));
            DrawOptions_set_text_override(o, 0x1067, buf);
        }
        /* Genome panels: gauge values + Yes/No + labels. */
        {
            const bool plant_g = loop->panel.genome_scratch_plant;
            const int n = plant_g ? 9 : 23;
            const int base = plant_g ? 0xf29 : 0xe66;
            for (int i = 0; i < n; ++i)
                DrawOptions_set_gauge_value(
                    o, base + i,
                    loop->panel.genome_gauges[i] * 1024 / 255);
            const uint8_t *sp = loop->panel.genome_scratch_proto;
            const uint8_t *si = loop->panel.genome_scratch_inner;
            if (loop->panel.genome_scratch_valid && !plant_g) {
                static const struct { int id, off, bit, inner; }
                    kTog[] = {{0xe03,0x4c,0,0},{0xe0f,0x4c,1,0},
                              {0xe10,0x4c,2,0},{0xe11,0x4c,3,0},
                              {0xe12,0x28,5,1},{0xe14,0x28,6,1},
                              {0xe15,0x28,7,1},{0xe16,0x28,4,1},
                              {0xe17,0x28,3,1},{0xe18,0x28,2,1}};
                for (size_t i = 0; i < sizeof kTog / sizeof kTog[0];
                     ++i) {
                    const bool on =
                        (((kTog[i].inner ? si : sp)[kTog[i].off] >>
                          kTog[i].bit) & 1) != 0;
                    const char *yes = main_table_string(ctx, 1008,
                                                        0x24);
                    const char *no = main_table_string(ctx, 1008,
                                                       0x25);
                    DrawOptions_set_text_override(
                        o, kTog[i].id,
                        on ? (yes ? yes : "Yes")
                           : (no ? no : "No"));
                    DrawOptions_set_selected_override(o, kTog[i].id,
                                                      on);
                }
                snprintf(buf, sizeof buf, "%s Lab", sel_name);
                DrawOptions_set_text_override(o, 0xe0a, buf);
                {
                    static const int kGenderPtr[4] = {0x1a, 0x1b,
                                                      0x1c, 0x23};
                    const char *s = main_table_string(
                        ctx, 1011, kGenderPtr[si[0x28] & 3]);
                    DrawOptions_set_text_override(
                        o, 0xe0c, s ? s : "Gender");
                }
                /* Session 58: preference sign buttons
                 * 0xe4a,0xe4c..0xe52 (FUN_1038_635e at
                 * 8:0x635e, called from
                 * _win_DrawAnimalGenomeWindow 8:0x642e).
                 * Scratch inner byte +0x2d+i: bits 7-6 sign
                 * (11 prefer "+", 10 avoid "-", bit7 clear
                 * ignore), bit5 kind, bits 4-0 species.
                 * "+" is _gAnGeneStringPtrs ptr41, "-" ptr42
                 * (table 1011); ignore is the single byte
                 * 0xaf from _gMiscStringPtrs ptr10 (table
                 * 1008), MacRoman empty-set glyph matching
                 * the "(0)Ignore" legend.  The port font
                 * has no 0xaf glyph, so the ignore sign is
                 * fed as "0" (the legend's own spelling)
                 * rather than a box/?; the species tiles
                 * above the buttons are drawn by the
                 * MainLoop overlay.  Pre-fix these %s
                 * objects were never fed and drew blank. */
                {
                    static const int kPref[8] = {0xe4a, 0xe4c,
                        0xe4d, 0xe4e, 0xe4f, 0xe50, 0xe51, 0xe52};
                    for (int i = 0; i < 8; ++i) {
                        const uint8_t b = si[0x2d + i];
                        const char *sign;
                        if ((b & 0xc0) == 0xc0)
                            sign = main_table_or(ctx, 1011, 41,
                                                 "+");
                        else if (b & 0x80)
                            sign = main_table_or(ctx, 1011, 42,
                                                 "-");
                        else
                            sign = "0";
                        DrawOptions_set_text_override(
                            o, kPref[i], sign);
                    }
                }
                /* Session 48: Turn Type / Turn Angle / Die-Off /
                 * Number Of Children display fields (were blank). */
                {
                    static const int kAnGene3[3] = {1011, 1011,
                                                    1011};
                    static const int kTurnTypePtr[3] = {0x2e, 0x2f,
                                                        0x30};
                    static const char *const kTurnType[] = {
                        "Looping", "Random", "Zig-Zag"};
                    static const int kPhys4[4] = {1003, 1003, 1003,
                                                  1003};
                    static const int kTurnAnglePtr[4] = {0xd, 0x2a,
                                                         0x2b, 0xe};
                    static const char *const kTurnAngle[] = {
                        "Low", "Medium-Low", "Medium-High",
                        "High"};
                    static const int kDieOffPtr[3] = {0x1f, 0x20,
                                                      0x21};
                    static const char *const kDieOff[] = {
                        "Immortal", "Old Age", "Medium Age"};
                    static const int kNoTable[4] = {0, 0, 0, 0};
                    static const int kNoPtr[4] = {0, 0, 0, 0};
                    static const char *const kChildren[] = {
                        "1", "2", "4", "8"};
                    main_feed_genome_field(
                        ctx, loop, MainPanel_AnimalGenome, 0xe06,
                        0xe05, kAnGene3, kTurnTypePtr, kTurnType,
                        3);
                    main_feed_genome_field(
                        ctx, loop, MainPanel_AnimalGenome, 0xe47,
                        0xe45, kPhys4, kTurnAnglePtr, kTurnAngle,
                        4);
                    main_feed_genome_field(
                        ctx, loop, MainPanel_AnimalGenome, 0xe2e,
                        0xe2c, kAnGene3, kDieOffPtr, kDieOff, 3);
                    main_feed_genome_field(
                        ctx, loop, MainPanel_AnimalGenome, 0xe55,
                        0xe53, kNoTable, kNoPtr, kChildren, 4);
                }
            }
            if (loop->panel.genome_scratch_valid && plant_g) {
                const bool nectar = (sp[0x4a] & 2) != 0;
                const bool evergreen = (sp[0x4a] & 1) == 0;
                DrawOptions_set_text_override(
                    o, 0xf26,
                    nectar ? main_table_or(ctx, 1008, 36, "Yes")
                           : main_table_or(ctx, 1008, 37, "No"));
                DrawOptions_set_selected_override(o, 0xf26, nectar);
                DrawOptions_set_text_override(
                    o, 0xf27,
                    evergreen ? main_table_or(ctx, 1008, 36, "Yes")
                              : main_table_or(ctx, 1008, 37, "No"));
                DrawOptions_set_selected_override(o, 0xf27,
                                                  evergreen);
                snprintf(buf, sizeof buf, "%s Lab", sel_name);
                DrawOptions_set_text_override(o, 0xf01, buf);
                {
                    static const char *kSeas[4] = {"Summer",
                        "Fall", "Winter", "Spring"};
                    const int q = (sp[0x4c] >> 6) & 3;
                    DrawOptions_set_text_override(
                        o, 0xf0d,
                        main_table_or(ctx, 1015, 11 + q, kSeas[q]));
                    DrawOptions_set_text_override(
                        o, 0xf0c,
                        main_table_or(ctx, 1015, 11 + ((q + 1) & 3),
                                      kSeas[(q + 1) & 3]));
                    DrawOptions_set_text_override(
                        o, 0xf0b,
                        main_table_or(ctx, 1015, 11 + ((q + 2) & 3),
                                      kSeas[(q + 2) & 3]));
                }
                /* Session 48: Gender / Structure / Seeds display
                 * fields (were blank). */
                {
                    static const int kGenderTable[4] = {1011, 1011,
                                                        1011, 1015};
                    static const int kGenderPtr[4] = {0x1c, 0x1a,
                                                      0x1b, 2};
                    static const char *const kGender[] = {
                        "Asexual", "Male", "Female", "Both"};
                    static const int kPlGene4[4] = {1015, 1015,
                                                    1015, 1015};
                    static const int kStructurePtr[4] = {3, 4, 5,
                                                         6};
                    static const char *const kStructure[] = {
                        "Floating", "Grass", "Shrub", "Tree"};
                    static const int kSeedsPtr[4] = {7, 0xa, 8, 9};
                    static const char *const kSeeds[] = {
                        "Sticky", "Dropping", "Drifting", "Fruit"};
                    main_feed_genome_field(
                        ctx, loop, MainPanel_PlantGenome, 0xf17,
                        0xf10, kGenderTable, kGenderPtr, kGender,
                        4);
                    main_feed_genome_field(
                        ctx, loop, MainPanel_PlantGenome, 0xf18,
                        0xf0f, kPlGene4, kStructurePtr, kStructure,
                        4);
                    main_feed_genome_field(
                        ctx, loop, MainPanel_PlantGenome, 0xf19,
                        0xf0e, kPlGene4, kSeedsPtr, kSeeds, 4);
                }
            }
        }

        /* Session 58: Phenotype / Variables / Gene Order. */
        {
            const MainPanel active = loop->panel.active;
            if (active == MainPanel_GeneOrder) {
                static const int kMeatMap[33] = {
                    -1, 10, 11, 12, 13, 14, 15, 16, 17, 18, 6,
                    19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29,
                    30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40};
                static const int kLeafMap[10] = {
                    -1, 10, 13, 16, 5, 23, 6, 7, 8, 9};
                for (int i = 0; i < 9; ++i) {
                    const int val = st->gLeafGeneOrder[i];
                    const int ptr =
                        (val >= 1 && val <= 9) ? kLeafMap[val] : -1;
                    DrawOptions_set_text_override(
                        o, 0x2b03 + i,
                        ptr > 0 ? main_str_or(ctx, 1022, ptr, "?")
                                : "?");
                }
                for (int i = 0; i < 32; ++i) {
                    const int val = st->gMeatGeneOrder[i];
                    const int ptr =
                        (val >= 1 && val <= 32) ? kMeatMap[val] : -1;
                    DrawOptions_set_text_override(
                        o, 0x2b0c + i,
                        ptr > 0 ? main_str_or(ctx, 1022, ptr, "?")
                                : "?");
                }
                snprintf(buf, sizeof buf, "%u",
                         (unsigned)st->gNumCrossOvers);
                DrawOptions_set_text_override(o, 0x2b33, buf);
                DrawOptions_set_text_override(
                    o, 0x2b32,
                    st->gUseAlternateGA
                        ? main_str_or(ctx, 1008, 36, "Yes")
                        : main_str_or(ctx, 1008, 37, "No"));
                DrawOptions_set_selected_override(
                    o, 0x2b32, st->gUseAlternateGA != 0);
            }
            if (active == MainPanel_PhenotypeAnimal ||
                active == MainPanel_PhenotypePlant ||
                active == MainPanel_VariablesAnimal ||
                active == MainPanel_VariablesPlant) {
                const bool plant =
                    active == MainPanel_PhenotypePlant ||
                    active == MainPanel_VariablesPlant;
                const MainHiliteView v =
                    main_resolve_hilite(loop, world);
                const int title_id = plant
                    ? (active == MainPanel_PhenotypePlant ? 0x801
                                                          : 0x2701)
                    : (active == MainPanel_PhenotypeAnimal ? 0x701
                                                           : 0x1e01);
                if (!v.valid) {
                    DrawOptions_set_text_override(
                        o, title_id, "No Selection");
                } else {
                    snprintf(buf, sizeof buf, "%s %d",
                             (const char *)v.proto + 0x0c,
                             (int)loop->panel.hilite_number);
                    DrawOptions_set_text_override(o, title_id, buf);
                    if (active == MainPanel_PhenotypeAnimal ||
                        active == MainPanel_PhenotypePlant) {
                        const int base = plant ? 5000 : 2000;
                        const int pic = plant ? 0x802 : 0x702;
                        for (int i = 0; i < 3; ++i)
                            DrawOptions_set_bitmap_override(
                                o, pic + i,
                                base + i * 1000 + v.proto[0x3f0 + i]);
                        char lines[3][160];
                        main_pheno_lines(ctx, v.proto, plant, lines);
                        const int text = plant ? 0x806 : 0x706;
                        for (int i = 0; i < 3; ++i)
                            DrawOptions_set_text_override(
                                o, text + i, lines[i]);
                    } else {
                        static const int kAnimalGauges[9] = {
                            0x1e0a, 0x1e0b, 0x1e0c, 0x1e0d, 0x1e0e,
                            0x1e0f, 0x1e10, 0x1e1e, 0x1e1f};
                        static const int kPlantGauges[7] = {
                            0x2709, 0x270a, 0x270b, 0x270c, 0x270d,
                            0x270e, 0x270f};
                        const int *gauges =
                            plant ? kPlantGauges : kAnimalGauges;
                        const int n = plant ? 7 : 9;
                        for (int i = 0; i < n; ++i) {
                            int value = 0, max = 1;
                            main_variables_gauge(world, &v,
                                                 gauges[i], &value,
                                                 &max);
                            int scaled = value * 1024 / max;
                            if (scaled < 0) scaled = 0;
                            if (scaled > 1024) scaled = 1024;
                            DrawOptions_set_gauge_value(
                                o, gauges[i], scaled);
                        }
                        if (!plant && v.inner) {
                            /* Session 59: threshold colours
                             * + marker strip for the four
                             * animal gauges the original
                             * recolours (draw body
                             * 9:0x746c; helper 9:0x6f22).
                             * Threshold bytes are the high
                             * bytes of the inner danger-
                             * limit words.  Plant gauges
                             * are never recoloured. */
                            static const struct {
                                int obj, hi_off, lo_off;
                            } kThr[3] = {
                                {0x1e0a, 0xf, 0x11},  /* health */
                                {0x1e0b, 0xb, 0xd},   /* food */
                                {0x1e0c, 0x7, 0x9}};  /* water */
                            for (int i = 0; i < 3; ++i) {
                                int value = 0, max = 1;
                                main_variables_gauge(
                                    world, &v, kThr[i].obj,
                                    &value, &max);
                                const int hi =
                                    v.inner[kThr[i].hi_off];
                                const int lo =
                                    v.inner[kThr[i].lo_off];
                                DrawOptions_set_gauge_color(
                                    o, kThr[i].obj,
                                    variables_gauge_color(
                                        value, lo, hi));
                                DrawOptions_set_gauge_markers(
                                    o, kThr[i].obj, hi, lo,
                                    max);
                            }
                            int32_t age_a = 0, age_b = 0,
                                    age_c = 0;
                            get_animal_age_params(
                                v.rec, v.inner,
                                (uint8_t)world->state
                                    .gLifeSpanExp,
                                &age_a, &age_b, &age_c);
                            const int age =
                                main_le16(v.rec + 0x16);
                            DrawOptions_set_gauge_color(
                                o, 0x1e10,
                                variables_age_gauge_color(
                                    age, (int)age_b,
                                    (int)age_c));
                            DrawOptions_set_gauge_markers(
                                o, 0x1e10, (int)age_b,
                                (int)age_c, (int)age_a);
                        }
                        const int read = plant ? 0x2710 : 0x1e11;
                        snprintf(buf, sizeof buf, "%d",
                                 (int)get_the_real_height(v.rec,
                                                          !plant));
                        DrawOptions_set_text_override(o, read, buf);
                        snprintf(buf, sizeof buf, "%d",
                                 (int)get_the_real_weight(v.rec,
                                                          !plant));
                        DrawOptions_set_text_override(o, read + 1,
                                                      buf);
                        snprintf(buf, sizeof buf, "%d",
                                 (int)main_le16(v.rec + 0x16));
                        DrawOptions_set_text_override(o, read + 2,
                                                      buf);
                        if (!plant && v.inner) {
                            const int gender =
                                get_gender_gene_val(v.inner);
                            DrawOptions_set_visible_override(
                                o, 0x1e1f,
                                gender == 1 || gender == 2);
                            /* Status line (_GetStatusString
                             * 9:0x7146): mask + cloned-stream
                             * pick (session-55 precedent;
                             * shared-stream ruling is
                             * the maintainer's).  Session 59 adds the
                             * temperature bits 11/12
                             * (9:0x725b..0x72e7): cell temp
                             * bits at the hilite orgot's cell
                             * plus _gShiftedTempFactor. */
                            uint32_t mask = 0x0007c100u;
                            const uint8_t *m = v.rec;
                            if (m[8] & 2) mask |= 1u << 0;
                            if (main_le16(m + 0x10) <
                                (uint32_t)m[0x1d] * 128)
                                mask |= 1u << 1;
                            if (main_le16(v.inner + 4) != 0)
                                mask |= 1u << 2;
                            if (main_le16(m + 0xc) <
                                (uint32_t)m[0x1c] * 128)
                                mask |= 1u << 10;
                            if (main_le16(m + 0xa) <
                                (uint32_t)m[0x1e] * 128)
                                mask |= 1u << 13;
                            static const int kGenderBit[4] = {
                                5, 6, 7, 9};
                            mask |= 1u << kGenderBit[gender & 3];
                            /* Temperature (9:0x72bf): base =
                             * cell, minus cols on odd rows;
                             * temp byte at base|1.  The
                             * orgot's cell is recovered from
                             * the cell->slot index (the
                             * original reads _gHiliteOrgotX/Y
                             * globals the port does not keep). */
                            {
                                int cell = -1;
                                for (size_t ci = 0;
                                     ci < world->animal_cell_index
                                              .size;
                                     ++ci)
                                    if (world->animal_cell_index
                                            .data[ci] ==
                                        v.member) {
                                        cell = (int)ci;
                                        break;
                                    }
                                const SlBytes *cell_lo =
                                    &world->layers[kCellLo];
                                if (cell >= 0 && world->cols > 0 &&
                                    cell_lo->data) {
                                    const int row =
                                        cell / world->cols;
                                    int base = (row & 1)
                                        ? cell - world->cols
                                        : cell;
                                    if (base < 0) base = 0;
                                    const int idx = base | 1;
                                    if ((size_t)idx <
                                        cell_lo->size) {
                                        const int temp =
                                            ((cell_lo->data[idx] &
                                              0x38) >>
                                             3) +
                                            world->weather
                                                .shifted_temp;
                                        const int bit =
                                            status_temperature_bit(
                                                temp);
                                        if (bit >= 0)
                                            mask |= 1u << bit;
                                    }
                                }
                            }
                            SimRng clone = world->rng;
                            const int start =
                                SimRng_q_random(&clone) & 31;
                            const int idx =
                                status_string_index(mask, start);
                            DrawOptions_set_text_override(
                                o, 0x1e14,
                                idx > 0 ? main_str_or(ctx, 1004, idx,
                                                      "")
                                        : "");
                        }
                    }
                }
            }
        }
        /* Census Graphs (win 20): series names + axis maxima. */
        {
            static const char *kSeries[4] = {
                "Animals", "Plants", "Animal Species",
                "Plant Species"};
            static const int kNameIds[4] = {0x1405, 0x140e, 0x140d,
                                            0x140f};
            uint32_t mx = 1;
            for (int i = 0; i < 4; ++i) {
                DrawOptions_set_text_override(o, kNameIds[i],
                                              kSeries[i]);
                for (size_t j = 0; j < loop->panel.graph_count;
                     ++j)
                    if (loop->panel.graph_values[i][j] > mx)
                        mx = loop->panel.graph_values[i][j];
            }
            /* _DrawLabels (10:0x0d42) order, session 54: the
             * previous {142c,142e,1431,142f,1430,142d} table
             * scrambled the intermediate axis labels (rendered
             * 356,142,284,213,71,0 top to bottom).  142e..1431
             * are max*{2,4,6,8}/10 in that order, matching
             * census_graph_numeric_label_object. */
            static const int kAxisIds[6] = {0x142c, 0x142e, 0x142f,
                                            0x1430, 0x1431, 0x142d};
            for (int i = 0; i < 6; ++i) {
                snprintf(buf, sizeof buf, "%u",
                         mx * (uint32_t)i / 5);
                DrawOptions_set_text_override(o, kAxisIds[i], buf);
            }
        }
    }
}


/* Session 58 hooks: Variables gauge writeback + Physics
 * accept world side-effects + EGAD cheat. */
static void hook_variables_gauge(void *ctx, int object_id,
                                 int fraction1024) {
    MainRunContext *run_ctx = (MainRunContext *)ctx;
    if (!run_ctx->loop || !run_ctx->have_world || !run_ctx->world)
        return;
    World *w = run_ctx->world;
    MainHiliteView v = main_resolve_hilite(run_ctx->loop, w);
    if (!v.valid) return;
    int value = 0, max = 1;
    const int kind =
        main_variables_gauge(w, &v, object_id, &value, &max);
    if (kind < 0 || kind == MV_Forage) return;
    int nv = fraction1024 * max / 1024;
    if (nv < 0) nv = 0;
    if (nv > max) nv = max;
    uint8_t *m = v.rec;
    switch (kind) {
        case MV_Health:
            main_put_le16(m + 0xa, (uint16_t)((nv << 8) | 0x80));
            break;
        case MV_Food:
            main_put_le16(m + 0xc, (uint16_t)((nv << 8) | 0x80));
            break;
        case MV_Water:
            main_put_le16(m + 0x10, (uint16_t)((nv << 8) | 0x80));
            break;
        case MV_Radiation: m[9] = (uint8_t)nv; break;
        case MV_Height:
            main_put_le16(m + 0x14, (uint16_t)((nv << 8) | 0x80));
            break;
        case MV_Weight: main_put_le16(m + 0xe, (uint16_t)nv); break;
        case MV_Age:
            if (v.plant) m[0x16] = (uint8_t)nv; /* keep m[0x17] */
            else main_put_le16(m + 0x16, (uint16_t)nv);
            break;
        case MV_Gestation:
            if (v.inner) main_put_le16(v.inner + 4, (uint16_t)nv);
            break;
        default: break;
    }
}
static void hook_physics_accept(void *ctx, bool time_stuff,
                                int old_lifespan_exp,
                                int new_lifespan_exp) {
    MainRunContext *run_ctx = (MainRunContext *)ctx;
    if (!run_ctx->have_world || !run_ctx->world) return;
    World *w = run_ctx->world;
    if (time_stuff) {
        /* Session 60: full _UpdateAllSpeciesTimeStuff --
         * _SetConsistentState per animal in cell order
         * (threshold recompute, clamps, _SetCommonState),
         * then age rescale iff lifespan changed. */
        World_update_all_species_time_stuff(w, old_lifespan_exp,
                                            new_lifespan_exp);
    }
    /* Unconditional history event on accept. */
    record_history(&w->bio, &w->state, w->has_bio, 0xff, 0xff,
                   0x2c, NULL);
}
/* Session 60: full cheat table.  DGROUP 0x2844 holds 54
 * 4-byte NOT-encoded codes; _DoKeyDown NOTs the ring and
 * passes the match index to _DoCheats 11:0xef8e.  Codes
 * with digits/space (mu08..MU32, "ken ") can never enter
 * the A-Z ring through the sole caller and stay
 * unreachable here too -- faithful, not a bug to fix
 * without the maintainer's ruling.  Toggle idiom: new = old==0.
 * Sound tails: on = 10009, off = beep, unless noted.
 * Unlifted callees (documented remainder): _ShowFundDialog
 * (FUND/fund), _DoEgg (BABY/baby/SEED/seed), About-Rod
 * window kind 53 (rodL/RODL); their gating, flag writes
 * and sounds below are exact, the dialog/placement itself
 * is not shown.  JOKE dialogs queue sequentially. */
static const char *const kCheatCodes[54] = {
    "JOKE", "FUND", "fund", "BABY", "baby", "SEED", "seed",
    "free", "FREE", "food", "RFOO", "FOOD", "WIPE", "VERS",
    "colr", "COLR", "VRFY", "NUMS", "TUTO", "ken ", "EGAD",
    "luci", "just", "plnt", "PLNT", "anml", "ANML", "mu08",
    "MU08", "mu12", "MU12", "mu16", "MU16", "mu24", "MU24",
    "mu32", "MU32", "carn", "CARN", "filt", "FILT", "rmut",
    "RMUT", "SLOP", "MUTM", "weis", "WEIS", "wall", "WALL",
    "dbug", "dang", "DANG", "rodL", "RODL",
};
static bool cheat_toggle(MainLoop *loop, int16_t *field) {
    *field = (*field == 0) ? 1 : 0;
    if (*field) MainLoop_play_sfx_id(loop, 10009, 0);
    else MainLoop_beep(loop);
    return *field != 0;
}
/* Session 61: _DoEgg 3:0x7fd6 -- argument dead, no state
 * writes: wait cursor + per-member-block song service and
 * busy-count to block capacity (sum = proto capacity dword
 * at +0).  Hilite-only filters to dashboard species
 * (panel.bio selection in the port). */
static void main_do_egg(MainRunContext *run_ctx, int ignored) {
    (void)ignored;
    World *w = run_ctx->have_world ? run_ctx->world : NULL;
    if (!w) return;
    const bool only = w->state.gDoEEggHiliteOnly != 0;
    volatile uint32_t sink = 0;
    for (int kind = 0; kind < 2; ++kind) {
        const Proto1012Vec *protos =
            kind == 0 ? &w->zoo_protos : &w->leaf_protos;
        for (size_t i = 0; i < protos->size && i < 32; ++i) {
            if (only && run_ctx->loop &&
                (run_ctx->loop->panel.bio.plant_mode !=
                     (kind == 1) ||
                 run_ctx->loop->panel.bio.species_index !=
                     (int)i))
                continue;
            const uint8_t *proto = protos->data[i].bytes;
            const uint32_t cap =
                (uint32_t)proto[0] | ((uint32_t)proto[1] << 8) |
                ((uint32_t)proto[2] << 16) |
                ((uint32_t)proto[3] << 24);
            for (uint32_t n = 0; n < cap; ++n) sink += n;
        }
    }
    (void)sink;
}
static void hook_cheat(void *ctx, const char *code) {
    MainRunContext *run_ctx = (MainRunContext *)ctx;
    if (!run_ctx->loop || !code) return;
    MainLoop *loop = run_ctx->loop;
    World *w = run_ctx->have_world ? run_ctx->world : NULL;
    SimState *st = w ? &w->state : loop->sim;
    int idx = -1;
    for (int i = 0; i < 54; ++i)
        if (strcmp(code, kCheatCodes[i]) == 0) { idx = i; break; }
    if (idx < 0 || !st) return;
    switch (idx) {
        case 0: /* JOKE */
            MainLoop_show_general_dialog_text(loop, 1008, 65,
                                              0x40b,
                                              MainModalPending_None);
            MainLoop_show_general_dialog_text(loop, 1008, 66,
                                              0x40b,
                                              MainModalPending_None);
            MainLoop_show_general_dialog_text(loop, 1008, 67,
                                              0x3ec,
                                              MainModalPending_None);
            break;
        case 1: /* FUND */
            st->gDoEEggHiliteOnly = 0;
            MainLoop_open_panel(loop, MainPanel_Fund);
            break;
        case 3: case 5: /* BABY SEED: _DoEgg, then sound */
            st->gDoEEggHiliteOnly = 0;
            main_do_egg(run_ctx, 0);
            if (idx == 3) MainLoop_play_sfx_id(loop, 10004, 0);
            else MainLoop_beep(loop);
            break;
        case 2: case 4: case 6: /* fund baby seed: dashboard gate */
            if (st->gDashboardSpeciesPtr == 0) {
                MainLoop_play_sfx_id(loop, 10002, 0);
            } else {
                st->gDoEEggHiliteOnly = 1;
                if (idx == 2)
                    MainLoop_open_panel(loop, MainPanel_Fund);
                else {
                    main_do_egg(run_ctx, 0);
                    if (idx == 4)
                        MainLoop_play_sfx_id(loop, 10004, 0);
                    else MainLoop_beep(loop);
                }
            }
            break;
        case 7: case 8: /* free/FREE */
            if (MainLoop_active_panel(loop) == MainPanel_VariablesAnimal ||
                MainLoop_active_panel(loop) ==
                    MainPanel_VariablesPlant ||
                MainLoop_active_panel(loop) == MainPanel_PhenotypeAnimal ||
                MainLoop_active_panel(loop) ==
                    MainPanel_PhenotypePlant)
                MainLoop_close_panel(loop);
            MainLoop_clear_hilite(loop);
            break;
        case 9: /* food: clear food artifacts */
            if (w) {
                SlBytes *pres = World_layer(w, kCellHi1);
                for (size_t i = 0; i < pres->size; ++i)
                    if ((pres->data[i] & 7) == 2)
                        pres->data[i] &= 0xf8;
            }
            st->gDrawAllMapCells = 1;
            st->gDrawAllEditTiles = 1;
            st->gRovingFoodSources = 0;
            MainLoop_play_sfx_id(loop, 10002, 0);
            break;
        case 10: case 11: /* RFOO/FOOD: silent toggle */
            st->gRovingFoodSources =
                st->gRovingFoodSources == 0 ? 1 : 0;
            break;
        case 12: /* WIPE: _EraseHistory, _ClearMostAllStats,
                    _EraseAllTrails, _UpdateCensusAndEvalData */
            erase_history(st);
            memset(st->gKrillPredStats, 0,
                   sizeof st->gKrillPredStats);
            if (w) {
                for (int kind = 0; kind < 2; ++kind) {
                    Proto1012Vec *protos = kind == 0
                        ? &w->zoo_protos : &w->leaf_protos;
                    for (size_t i = 0; i < protos->size && i < 32;
                         ++i) {
                        uint8_t *proto = protos->data[i].bytes;
                        memset(proto + 0x4e, 0, 0xfa);
                        memset(proto + 0x188, 0, 0x258);
                        proto[0x3e0] = 0;
                        proto[0x3e1] = 0;
                    }
                }
                if (st->gAllStatsOn)
                    census_buffer_clear_all(&w->census_buffers);
                SlBytes *trail = World_layer(w, kTrailCell);
                memset(trail->data, 0, trail->size);
            }
            if (st->gMapTrailOn) st->gDrawAllMapCells = 1;
            break;
        case 13: /* VERS: DGROUP literal not reproduced;
                    dialog shell with fallback text */
            MainLoop_show_general_dialog(loop, 0x3eb,
                                         MainModalPending_None);
            break;
        case 14: case 15: /* colr/COLR */
            if (w && run_ctx->tile_set &&
                TileSet_loaded(run_ctx->tile_set)) {
                const uint8_t *bank = run_ctx->tile_set->tiles.data;
                for (int i = 0; i < 32; ++i) {
                    if ((size_t)i < w->zoo_protos.size)
                        genome_store_icon_common_color(
                            bank, TILE_SET_BANK_TILES, true, i,
                            w->zoo_protos.data[i].bytes);
                    if ((size_t)i < w->leaf_protos.size)
                        genome_store_icon_common_color(
                            bank, TILE_SET_BANK_TILES, false, i,
                            w->leaf_protos.data[i].bytes);
                }
            }
            st->gDrawAllMapCells = 1;
            st->gRedrawDashboard = 1;
            MainLoop_play_sfx_id(loop, 10001, 0);
            break;
        case 16: cheat_toggle(loop, &st->gDoVerification); break;
        case 17: /* NUMS: beep either way */
            st->gShowTutorMsgNums =
                st->gShowTutorMsgNums == 0 ? 1 : 0;
            MainLoop_beep(loop);
            break;
        case 18: /* TUTO */
            MainLoop_start_tutorial(loop);
            break;
        case 19: case 22: case 50: case 51:
            /* ken /just/dang/DANG: About stubs = sound only. */
            MainLoop_play_sfx_id(loop, 10001, 0);
            break;
        case 52: case 53: /* rodL/RODL: Rodney Mandelbrot */
            MainLoop_play_sfx_id(loop, 10001, 0);
            MainLoop_open_panel(loop, MainPanel_Rodney);
            break;
        case 20: /* EGAD */
            MainLoop_open_panel(loop, MainPanel_GeneOrder);
            break;
        case 21: /* luci */
            MainLoop_play_sfx_id(loop, 10004, 0);
            break;
        case 23: case 24: cheat_toggle(loop, &st->gDoPlantMutants); break;
        case 25: case 26: cheat_toggle(loop, &st->gDoAnimalMutants); break;
        case 27: case 28: case 29: case 30: case 31: case 32:
        case 33: case 34: case 35: case 36:
            /* muNN/MUNN unreachable via ring; kept exact. */
            st->gMarchingMutantNum =
                (int16_t)(idx < 29 ? 8 : idx < 31 ? 12
                          : idx < 33 ? 16 : idx < 35 ? 24 : 32);
            MainLoop_beep(loop);
            break;
        case 37: case 38:
            cheat_toggle(loop, &st->gCreateCarnivoreMutants);
            break;
        case 39: case 40:
            cheat_toggle(loop, &st->gCreateFilterMutants);
            break;
        case 41: case 42: cheat_toggle(loop, &st->gDoRandomMutants); break;
        case 43: cheat_toggle(loop, &st->gReplicateSloppy); break;
        case 44: { /* MUTM: silent, scenario-5 menu swap */
            st->gShowMutantMenu =
                st->gShowMutantMenu == 0 ? 1 : 0;
            if (st->gTheSelectedScenario == 5) {
                MainLoop_install_menu_bar(
                    loop, st->gShowMutantMenu ? 2 : 0);
                st->gMutantMenuInstalled =
                    st->gShowMutantMenu ? 1 : 0;
            }
            break;
        }
        case 45: case 46: /* weis/WEIS: silent + redraw */
            st->gCanEditSoil = st->gCanEditSoil == 0 ? 1 : 0;
            st->gDrawAllEditTiles = 1;
            break;
        case 47: case 48: /* wall/WALL */
            cheat_toggle(loop, &st->gTallWalls);
            st->gDrawAllEditTiles = 1;
            break;
        case 49: /* dbug: _DebugStr stub, no-op */
            break;
        default: break;
    }
}

static bool main_tile_draw(void *ctx, Framebuffer *fb, int tile_id,
                           int x, int y) {
    return tile_set_panel_hook(ctx, tile_id, fb, x, y);
}

/* Session 33 map legend: the original shipped no legend, which
 * is half of why the map read as gibberish.  Drawn in the grey
 * workspace below the Map of World window (map ends y=424,
 * status line y=474), so it covers no original surface.
 * Swatches use the readable palette in readable style and the
 * classic indices in classic style. */
static void main_draw_map_legend(Framebuffer *fb, DrawContext *ctx,
                                 bool classic) {
    static const struct { const char *label; uint8_t readable;
                          uint8_t classic; } items[] = {
        {"Land", kReadableLand, 6},   {"Water", kReadableWater, 4},
        {"Plants", kReadableSpeciesBase + 2, 2},
        {"Animals", kReadableSpeciesBase + 9, 9},
        {"Food", kReadableFood, 5},   {"Walls", kReadableWall, 7},
    };
    const int y = kMapY + kMapH + 12;
    Framebuffer_fill_rect(fb, kMapX - 2, y - 4, kMapW + 4, 34, 8);
    int x = kMapX;
    for (size_t i = 0; i < sizeof items / sizeof items[0]; ++i) {
        Framebuffer_fill_rect(fb, x, y, 12, 12,
                              classic ? items[i].classic
                                      : items[i].readable);
        panel_outline_rect(fb, RectI_make(x, y, x + 11, y + 11), 0, 1);
        main_draw_text(fb, ctx, x + 15, y, items[i].label, 0, 8);
        x += 15 + (int)strlen(items[i].label) * 7 + 14;
    }
    main_draw_text(fb, ctx, kMapX, y + 16,
                   classic ? "Classic map (original colours) - "
                             "Ctrl+M: readable   F9: Settings"
                           : "Readable map - Ctrl+M: classic "
                             "original colours   F9: Settings",
                   0, 8);
}

/* Session 35: first-run / no-data welcome panel.  Drawn
 * instead of the synthetic noise grid when no world is
 * loaded, so a new player sees what is missing and what to
 * do next, in the window.  Text/geometry: first_run.h. */
static void main_draw_first_run_panel(Framebuffer *fb,
                                      DrawContext *ctx) {
    const int h = first_run_panel_height();
    Framebuffer_fill_rect(fb, kFirstRunPanelX, kFirstRunPanelY,
                          kFirstRunPanelW, h, 7);
    panel_outline_rect(
        fb,
        RectI_make(kFirstRunPanelX, kFirstRunPanelY,
                   kFirstRunPanelX + kFirstRunPanelW - 1,
                   kFirstRunPanelY + h - 1),
        0, 2);
    main_draw_caption(fb, ctx, kFirstRunPanelX, kFirstRunPanelY,
                      kFirstRunPanelW, first_run_title());
    for (int i = 0; i < first_run_line_count(); ++i) {
        const char *line = first_run_line(i);
        if (!line[0]) continue;
        main_draw_text(fb, ctx, kFirstRunPanelX + 16,
                       kFirstRunPanelY + kFirstRunCaptionH + 6 +
                           i * kFirstRunLineH,
                       line, 0, 7);
    }
}

/* Session 37: partial-data (.LIF-only) notice.  Drawn when a
 * world is loaded but WINGALF is not: grey fallback menus, no
 * labs/help/art, and edit mode showing the whole map.  Banner
 * sits in the empty workspace above the map title, covering
 * no play area.  Text/geometry: first_run.h. */
static void main_draw_partial_notice(Framebuffer *fb,
                                     DrawContext *ctx,
                                     bool edit_mode) {
    Framebuffer_fill_rect(fb, kPartialNoticeX, kPartialNoticeY,
                          kPartialNoticeW, kPartialNoticeH, 15);
    panel_outline_rect(
        fb,
        RectI_make(kPartialNoticeX, kPartialNoticeY,
                   kPartialNoticeX + kPartialNoticeW - 1,
                   kPartialNoticeY + kPartialNoticeH - 1),
        0, 2);
    main_draw_text(fb, ctx, kPartialNoticeX + 12,
                   kPartialNoticeY + 5, partial_data_title(), 0, 15);
    for (int i = 0; i < 2; ++i)
        main_draw_text(fb, ctx, kPartialNoticeX + 12,
                       kPartialNoticeY + 5 +
                           (i + 1) * kPartialNoticeLineH,
                       partial_data_line(edit_mode, i), 0, 15);
}

/* Session 37: edit-window title + legend (port chrome, labelled
 * as such in the title).  Before: a blank grey title strip, a
 * blank yellow strip below the tiles, and unexplained white
 * orgot dots / artifact outlines.  Title goes on the existing
 * strip above the tiles; the legend repaints the blank strip
 * below them.  Both align to the tile rect actually drawn
 * (edit_window_tile_rect) and are skipped when a pressing's
 * window def leaves no room, rather than covering tiles. */
static void main_draw_edit_chrome(Framebuffer *fb, DrawContext *ctx,
                                  const WindowDef *edit_win) {
    RectI tiles;
    if (!edit_window_tile_rect(edit_win, edit_win->rect[0],
                               edit_win->rect[1] + kMenuH, &tiles))
        return;
    const int w = RectI_width(tiles);
    if (w < 300) return;
    if (tiles.top >= 16)
        main_draw_text(fb, ctx, tiles.left + 8, tiles.top - 14,
                       edit_window_title(), 0, 7);
    const int ly = tiles.bottom + 1;
    if (ly + 18 > kStatusY) return;
    Framebuffer_fill_rect(fb, tiles.left, ly, w, 18, 8);
    panel_outline_rect(fb, RectI_make(tiles.left, ly,
                                      tiles.right, ly + 17),
                       0, 1);
    int x = tiles.left + 8;
    for (int i = 0; i < edit_legend_count(); ++i) {
        const EditLegendItem *item = edit_legend_item(i);
        const int sy = ly + 4;
        if (item->kind == EditLegend_Fill) {
            Framebuffer_fill_rect(fb, x, sy, 12, 10, item->color);
        } else {
            Framebuffer_fill_rect(fb, x, sy, 12, 10, 3);
            if (item->kind == EditLegend_Living)
                Framebuffer_fill_rect(fb, x + 4, sy + 3, 4, 4,
                                      item->color);
            else
                panel_outline_rect(
                    fb, RectI_make(x + 1, sy + 1, x + 10, sy + 8),
                    item->color, 1);
        }
        panel_outline_rect(fb, RectI_make(x, sy, x + 11, sy + 9),
                           0, 1);
        main_draw_text(fb, ctx, x + 15, ly + 3, item->label, 0, 8);
        x += 15 + (int)strlen(item->label) * 7 + 14;
    }
}

/* Session 34: in-game Settings panel (F9).  Port surface, drawn
 * in the picker's bevelled chrome style on the geometry in
 * settings_panel.h, so drawn rows are the hit rows.  Values
 * come from settings_panel_row_value: displayed == underlying. */
static void main_draw_settings_panel(Framebuffer *fb,
                                     DrawContext *ctx,
                                     const SettingsPanel *panel,
                                     const PlayerSettings *settings) {
    if (!panel->open) return;
    Framebuffer_fill_rect(fb, kSettingsPanelX, kSettingsPanelY,
                          kSettingsPanelW, kSettingsPanelH, 7);
    panel_outline_rect(
        fb,
        RectI_make(kSettingsPanelX, kSettingsPanelY,
                   kSettingsPanelX + kSettingsPanelW - 1,
                   kSettingsPanelY + kSettingsPanelH - 1),
        0, 2);
    main_draw_caption(fb, ctx, kSettingsPanelX, kSettingsPanelY,
                      kSettingsPanelW, "Settings");
    for (int row = 0; row < kSettingsRowCount; ++row) {
        int rx, ry, rw, rh;
        settings_panel_row_rect(row, &rx, &ry, &rw, &rh);
        const bool sel = row == panel->selected;
        if (sel)
            Framebuffer_fill_rect(fb, rx, ry + 2, rw, rh - 4, 4);
        const uint8_t fg = sel ? 15 : 0;
        const uint8_t bg = sel ? 4 : 7;
        main_draw_text(fb, ctx, rx + 10, ry + 8,
                       settings_panel_row_label(row), fg, bg);
        char buf[16];
        const char *value =
            settings_panel_row_value(row, settings, buf, sizeof buf);
        const int vx = kSettingsPanelX + kSettingsValueX;
        if (row == SettingsRow_Volume) {
            /* Bar plus percent: bar fill is the value. */
            Framebuffer_fill_rect(fb, vx, ry + 9,
                                  kSettingsVolumeBarW, 10, 15);
            Framebuffer_fill_rect(
                fb, vx, ry + 9,
                kSettingsVolumeBarW * settings->volume_percent / 100,
                10, 2);
            panel_outline_rect(
                fb,
                RectI_make(vx, ry + 9, vx + kSettingsVolumeBarW - 1,
                           ry + 18),
                0, 1);
            main_draw_text(fb, ctx, vx + kSettingsVolumeBarW + 8,
                           ry + 8, value, fg, bg);
        } else if (row == SettingsRow_Close) {
            main_draw_text(fb, ctx, vx, ry + 8, value, fg, bg);
        } else {
            main_draw_text(fb, ctx, vx, ry + 8, "< ", fg, bg);
            main_draw_text(fb, ctx, vx + 16, ry + 8, value, fg, bg);
            main_draw_text(fb, ctx, vx + 140, ry + 8, ">", fg, bg);
        }
    }
    main_draw_text(fb, ctx, kSettingsPanelX + 10,
                   kSettingsPanelY + kSettingsPanelH -
                       kSettingsFooterH + 3,
                   "Arrows: choose/change   Esc: close",
                   0, 7);
}

/* Session 38: apply the persisted window scale to the live
 * windowed window.  In fullscreen the size is deferred: the
 * remembered windowed size is updated now and this runs again
 * when fullscreen is left (backends restore the pre-fullscreen
 * rect, which would otherwise silently drop the new scale).
 * A backend clamp to a small display arrives as a Resize with
 * the granted size; the resize handler then clears the scale
 * to Auto so the panel never claims a size the window is not. */
static void main_apply_window_scale(Platform *platform,
                                    PlayerSettings *settings,
                                    int *last_window_w,
                                    int *last_window_h) {
    if (settings->window_scale < 1 || settings->window_scale > 4)
        return;
    const int w = kSurfaceW * settings->window_scale;
    const int h = kSurfaceH * settings->window_scale;
    settings->window_width = w;
    settings->window_height = h;
    *last_window_w = w;
    *last_window_h = h;
    if (Platform_is_fullscreen(platform)) {
        printf("simlife_port: window scale %dx (Settings; "
               "applies when fullscreen is left)\n",
               settings->window_scale);
    } else if (Platform_set_window_size(platform, w, h)) {
        printf("simlife_port: window scale %dx (%dx%d, "
               "Settings)\n",
               settings->window_scale, w, h);
    } else {
        printf("simlife_port: window scale %dx remembered "
               "(Settings; window resize unavailable)\n",
               settings->window_scale);
    }
}

/* Apply a Settings panel change through the same paths as the
 * session-32/33 hotkeys.  Fullscreen failure reverts the
 * setting so the panel never displays a state the window is
 * not in.  Timbre takes effect from the next song (the synth
 * reads it at song start). */
static void main_apply_settings_action(Platform *platform,
                                       MainLoop *loop,
                                       PlayerSettings *settings,
                                       SettingsAction action,
                                       int *last_window_w,
                                       int *last_window_h) {
    switch (action) {
    case SettingsAction_Fullscreen:
        if (Platform_set_fullscreen(platform,
                                    settings->fullscreen)) {
            printf("simlife_port: fullscreen %s (Settings)\n",
                   settings->fullscreen ? "on" : "off");
            if (!settings->fullscreen)
                main_apply_window_scale(platform, settings,
                                        last_window_w,
                                        last_window_h);
        } else {
            settings->fullscreen = Platform_is_fullscreen(platform);
        }
        break;
    case SettingsAction_WindowScale:
        main_apply_window_scale(platform, settings, last_window_w,
                                last_window_h);
        break;
    case SettingsAction_Volume:
        MainLoop_sound_set_master_gain_q8(
            loop, player_settings_volume_gain_q8(
                      settings->volume_percent));
        printf("simlife_port: volume %d%% (Settings)\n",
               settings->volume_percent);
        break;
    case SettingsAction_MapStyle:
        printf("simlife_port: map style %s (Settings)\n",
               settings->map_style == 1 ? "classic" : "readable");
        break;
    case SettingsAction_Timbre:
        loop->sound.config.timbre_mode = settings->music_timbre;
        printf("simlife_port: music timbre %d (Settings, "
               "next song)\n",
               settings->music_timbre);
        break;
    default:
        break;
    }
}

static void main_draw_chrome(Framebuffer *fb, DrawContext *ctx,
                             const WingalfWindows *windows,
                             bool have_wingalf, const World *world,
                             bool have_world, const MainLoop *loop,
                             TileSet *tile_set) {
    Framebuffer_clear(fb, 8); /* grey workspace */
    const bool edit_mode = loop && loop->edit_mode;
    if (have_wingalf && windows) {
        MainScreenOptions opts;
        MainScreenOptions_init(&opts);
        opts.mode = edit_mode ? MainMode_Edit : MainMode_Map;
        opts.background = 8;
        if (tile_set && TileSet_loaded(tile_set)) {
            opts.tile_draw.fn = main_tile_draw;
            opts.tile_draw.ctx = tile_set;
        }
        if (have_world) {
            const bool plant_mode =
                loop && loop->panel.bio.plant_mode;
            const SpeciesRecordVec *records =
                plant_mode ? &world->plant_records
                           : &world->animal_records;
            int selected = loop ? loop->panel.bio.species_index : -1;
            if (selected < 0 && records->size > 0) selected = 0;
            if (selected >= (int)records->size) selected = -1;
            opts.species_selected = selected;
            opts.species_scroll =
                loop ? loop->panel.strip_scroll[plant_mode ? 1 : 0]
                     : 0;
            for (size_t i = 0; i < records->size && i < 32; ++i) {
                SpeciesSlot slot;
                SpeciesSlot_init(&slot);
                sl_string_assign_n(
                    &slot.name,
                    sl_string_cstr(&records->data[i].name),
                    records->data[i].name.size);
                slot.present = true;
                slot.color = species_map_color(
                                 !plant_mode,
                                 records->data[i].color,
                                 records->data[i].color_pair, true)
                                 .color_single &
                             0x0f;
                slot.tile_id = biolab_icon_tile_id(
                    plant_mode, (int)i, true);
                {
                    const Proto1012Vec *protos =
                        plant_mode ? &world->leaf_protos
                                   : &world->zoo_protos;
                    slot.display_on =
                        i < protos->size &&
                        protos->data[i].bytes[0x3e9] != 0;
                }
                SL_VEC_PUSH(opts.species, slot);
            }
            const SimState *st = &world->state;
            opts.have_clock = true;
            opts.tick = (int)st->gTimeOfDay;
            opts.season_quarter = (st->gTheSeason >> 6) & 3;
            opts.day = (int)st->gDay;
            opts.year = (int)st->gYear;
            {
                const int tpd = 1 << (st->gTicksPerDayExp > 0 &&
                                              st->gTicksPerDayExp < 16
                                          ? st->gTicksPerDayExp
                                          : 5);
                int tod = (int)st->gTimeOfDay % tpd;
                if (tod < 0) tod += tpd;
                opts.clock_permille = tod * 1000 / tpd;
            }
            /* Ribbon species kind: _gMiscStringPtrs
             * ptr34/35 (_UpdateRibbonSpeciesSelected). */
            sl_string_assign(
                &opts.species_kind,
                plant_mode
                    ? main_table_or(ctx, 1008, 35, "Plant")
                    : main_table_or(ctx, 1008, 34, "Animal"));
            if (selected >= 0) {
                const SpeciesRecord *rec =
                    &records->data[selected];
                {
                    const char *nm = sl_string_cstr(&rec->name);
                    if (loop &&
                        loop->panel.lab_name_species == selected &&
                        loop->panel.lab_name_plant == plant_mode &&
                        loop->panel.lab_species_name[0])
                        nm = loop->panel.lab_species_name;
                    char trunc[32];
                    /* Dropdown budget: rect width 80 - 5 px,
                     * ~8 px/char, ellipsis when truncated. */
                    if (strlen(nm) > 9)
                        snprintf(trunc, sizeof trunc, "%.6s...",
                                 nm);
                    else
                        snprintf(trunc, sizeof trunc, "%s", nm);
                    sl_string_assign(&opts.species_name, trunc);
                }
                opts.species_version = rec->field30;
                const size_t pop = World_species_alive(
                    world, !plant_mode, selected);
                char info[128];
                snprintf(info, sizeof info, "%s: %zu alive",
                         sl_string_cstr(&rec->name), pop);
                sl_string_assign(&opts.species_info, info);
            }
        }
        draw_main_screen_at(fb, ctx, windows, &opts, NULL, NULL, 0,
                            kMenuH);
        MainScreenOptions_free(&opts);
        if (!edit_mode) {
            Framebuffer_fill_rect(fb, 0, 130, kSurfaceW, 1, 8);
            Framebuffer_fill_rect(fb, kMapX - 2, kMapY - 21,
                                  kMapW + 4, 3, 8);
            Framebuffer_fill_rect(fb, kMapX - 2, kMapY + kMapH,
                                  kMapW + 4, 16, 8);
            Framebuffer_fill_rect(fb, kMapX - 2, kMapY - 21, 2,
                                  kMapH + 37, 8);
            Framebuffer_fill_rect(fb, kMapX + kMapW, kMapY - 21, 2,
                                  kMapH + 37, 8);
        }
    } else {
        Framebuffer_fill_rect(fb, 0, kMenuH, kSurfaceW, 88, 8);
        Framebuffer_fill_rect(fb, 0, kMenuH + 87, kSurfaceW, 1, 0);
        char line[128];
        if (have_world)
            snprintf(line, sizeof line,
                     "Tick %d   Day %d   Year %d",
                     (int)world->state.gTimeOfDay,
                     (int)world->state.gDay,
                     (int)world->state.gYear);
        else
            snprintf(line, sizeof line, "TICK  DAY  YEAR");
        main_draw_text(fb, ctx, 12, kMenuH + 8, line, 0, 8);
        main_draw_text(fb, ctx, 300, kMenuH + 8,
                       loop && loop->panel.bio.plant_mode
                           ? "Plant"
                           : "Animal",
                       5, 8);
        /* Session 38: no inert Populate / Build World / HELP /
         * Low-High labels here.  Without WINGALF those controls
         * do not exist; drawing their names promised buttons
         * that cannot be clicked (the partial-data notice and
         * welcome panel explain the state instead). */
        Framebuffer_fill_rect(fb, kMapX - 2, kMapY - 20, kMapW + 4,
                              18, 7);
        main_draw_text(fb, ctx, kMapX + 200, kMapY - 17,
                       edit_mode ? "Edit Window" : "Map of World",
                       0, 7);
        Framebuffer_fill_rect(fb, kMapX - 2, kMapY - 2, kMapW + 4,
                              kMapH + 4, 7);
    }
    /* Status line (port addition, session 25): always readable. */
    Framebuffer_fill_rect(fb, 0, kStatusY, kSurfaceW,
                          kSurfaceH - kStatusY, 8);
    Framebuffer_fill_rect(fb, 0, kStatusY, kSurfaceW, 1, 0);
    char status[256];
    if (have_world) {
        /* Tool name: _editToolStrIndex is a ptr index into
         * type-4 table 1021 (tool names, _InitStrings 0x0c5c
         * global); 22 = No Tool.  Shown in edit mode. */
        const char *tool_name = "";
        char tool_buf[64];
        tool_buf[0] = '\0';
        if (edit_mode && loop && loop->input) {
            int idx = loop->input->state.edit_tool_str_index;
            if (idx < 1 || idx > 22) idx = 22;
            const char *tn = main_table_string(ctx, 1021, idx);
            if (tn && tn[0]) {
                snprintf(tool_buf, sizeof tool_buf, "   %s", tn);
                tool_name = tool_buf;
            }
        }
        if (edit_mode) {
            /* Session 36: the full status plus the tool name
             * overflowed the 640px surface ("No Tool" clipped
             * to "No"); drop the species counts in edit mode
             * so the tool name -- the edit-relevant part --
             * always fits. */
            snprintf(status, sizeof status,
                     "Edit   Year %d   Day %d   Tick %d   "
                     "Animals %zu   Plants %zu%s",
                     (int)world->state.gYear,
                     (int)world->state.gDay,
                     (int)world->state.gTimeOfDay,
                     World_animal_alive(world),
                     World_plant_alive(world), tool_name);
        } else {
            snprintf(status, sizeof status,
                     "Map   Year %d   Day %d   Tick %d   "
                     "Animals %zu   Plants %zu   Species %zu/%zu",
                     (int)world->state.gYear,
                     (int)world->state.gDay,
                     (int)world->state.gTimeOfDay,
                     World_animal_alive(world),
                     World_plant_alive(world),
                     world->animal_records.size,
                     world->plant_records.size);
        }
    } else {
        snprintf(status, sizeof status, "%s",
                 first_run_status());
    }
    main_draw_text(fb, ctx, 10, kStatusY + 5, status, 0, 8);
}

static void print_world_summary(const World *world) {
    WorldSummary summary;
    SlString text;
    WorldSummary_init(&summary);
    sl_string_init(&text);
    World_summary(world, &summary);
    WorldSummary_to_string(&summary, &text);
    printf("simlife_port: %s\n", sl_string_cstr(&text));
    sl_string_free(&text);
    WorldSummary_free(&summary);
}


/* No---data search (session 22): current folder, then folder
 * beside the exe.  A folder qualifies when it is/contains a
 * game root, or holds a disc/floppy image. */
typedef struct {
    SlString best;
    int rank; /* 1 cue, 2 iso, 3 bin, 4 img/ima */
} ImageFindCtx;
static void image_find_cb(const char *name, bool is_dir, void *ctx_) {
    ImageFindCtx *ctx = (ImageFindCtx *)ctx_;
    int rank = 0;
    if (is_dir) return;
    if (sl_name_has_ext_ci(name, ".cue")) rank = 1;
    else if (sl_name_has_ext_ci(name, ".iso")) rank = 2;
    else if (sl_name_has_ext_ci(name, ".bin")) rank = 3;
    else if (sl_fat_path_is_image(name)) rank = 4;
    if (rank && (ctx->rank == 0 || rank < ctx->rank ||
                 (rank == ctx->rank &&
                  strcmp(name, sl_string_cstr(&ctx->best)) < 0))) {
        ctx->rank = rank;
        sl_string_assign(&ctx->best, name);
    }
}
static bool search_data_in(const char *dir, SlString *out) {
    SlString root;
    ImageFindCtx ctx;
    bool found = false;
    if (!dir || !*dir || !sl_path_is_dir(dir)) return false;
    sl_string_init(&root);
    if (sl_find_game_root(dir, &root)) {
        sl_string_assign(out, dir);
        found = true;
    }
    sl_string_free(&root);
    if (found) return true;
    memset(&ctx, 0, sizeof ctx);
    sl_string_init(&ctx.best);
    sl_list_dir(dir, image_find_cb, &ctx);
    if (ctx.rank) {
        sl_join_entry(dir, sl_string_cstr(&ctx.best), out);
        found = true;
    }
    sl_string_free(&ctx.best);
    return found;
}
static void auto_find_data(CliOptions *options) {
    SlString found;
    if (!sl_string_empty(&options->data_path)) return;
    sl_string_init(&found);
    if (search_data_in(".", &found) ||
        search_data_in(sl_string_cstr(&options->exe_dir), &found)) {
        printf("simlife_port: found SimLife data at %s "
               "(searched current folder and beside the "
               "program; use --data to choose another)\n",
               sl_string_cstr(&found));
        sl_string_assign(&options->data_path,
                         sl_string_cstr(&found));
    }
    sl_string_free(&found);
}

static int run(CliOptions *options) {
    SimState state;
    SimRng rng;
    World world;
    Platform *platform = NULL;
    PlatformWindowConfig config;
    Framebuffer framebuffer;
    Palette palette;
    SimState fallback_state;
    WingalfRecordVec wingalf_records;
    WingalfWindows wingalf_windows;
    WingalfArchive wingalf_archive;
    DrawContext draw_ctx;
    TileSet tile_set;
    bool have_wingalf_ui = false;
    bool panel_draw_warned = false;
    bool present_warned = false; /* hunt 3: log present failure once */
    PcmSink *audio_sink = NULL;
    WavFileSink *wav_sink = NULL;
    MainLoop main_loop;
    GameInputHandler input_handler;
    SlBytes synthetic;
    bool main_loop_ready = false;
    bool input_handler_ready = false;
    bool shim_handler_set = false;
    int result = 0;
    /* Session 13 adoption state. */
    bool input_quit = false;
    DataLogState data_log;
    SoundMainConfig sound_config;
    PresentationConsumer presentation;
    MainRunContext run_ctx;
    bool tiles_early = false;
    bool cfg_found = false;
    int profile_keys = 0;
    /* Session 32 player settings (presentation only). */
    PlayerSettings settings;
    SlString settings_file;
    bool settings_active = false;
    PlayerSettings_init(&settings);
    sl_string_init(&settings_file);
    bool windowed_backend = false;
    int last_window_w = 0, last_window_h = 0;

    SimState_init(&state);
    SimRng_init(&rng);
    World_init(&world);
    PlatformWindowConfig_init(&config);
    memset(&framebuffer, 0, sizeof framebuffer);
    Palette_init(&palette);
    SimState_init(&fallback_state);
    SL_VEC_INIT(wingalf_records);
    WingalfWindows_init(&wingalf_windows);
    WingalfArchive_init(&wingalf_archive);
    DrawContext_init(&draw_ctx);
    TileSet_init(&tile_set);
    memset(&main_loop, 0, sizeof main_loop);
    memset(&input_handler, 0, sizeof input_handler);
    sl_bytes_init(&synthetic);
    DataLogState_init(&data_log);
    SoundMainConfig_init(&sound_config);
    PresentationConsumer_init(&presentation);
    memset(&run_ctx, 0, sizeof run_ctx);
    run_ctx.world = &world;
    run_ctx.options = options;
    run_ctx.input_quit = &input_quit;
    run_ctx.wingalf_records = &wingalf_records;
    run_ctx.tile_set = &tile_set;
    run_ctx.data_log = &data_log;
    run_ctx.presentation = &presentation;

    init_globals(&state, &rng, NULL, NULL, NULL);
    if (options->seed >= 0) {
        SimRng_set_qrand_seed(&rng, (int32_t)options->seed);
    }
    const uint32_t seed = (uint32_t)SimRng_get_qrand_seed(&rng);

    const int width = state.gMapPixelsH > 0 ? state.gMapPixelsH : 512;
    const int height = state.gMapPixelsV > 0 ? state.gMapPixelsV : 256;
    printf("simlife_port: lifted SIMINIT defaults applied "
           "(difficulty=0x%x, map=%dx%d, seed=%d)\n",
           state.gDifficultyLevel, width, height,
           SimRng_get_qrand_seed(&rng));

    /* Optional real world (bring-your-own-data): load + tick before
     * rendering.  Rendering uses the raw cellLo layer with the
     * placeholder palette -- _DrawTheMap/_GetMapColors are not yet
     * lifted, so colours are not 1:1 yet (notes/port_architecture.md). */
    auto_find_data(options);
    bool have_world = !sl_string_empty(&options->data_path);
    run_ctx.have_world = have_world;
    if (have_world &&
        sl_path_is_dir(sl_string_cstr(&options->data_path))) {
        /* A folder holding only a disc image (the extracted
         * .zip form of the CD-ROM Classics pressing, session
         * 23 item 9) is that image: search_data_in returns
         * the folder itself when it contains a game root,
         * else the best image inside it (.cue > .iso >
         * .bin > floppy).  Floppy folders keep the folder
         * path so all disks merge below. */
        SlString found;
        sl_string_init(&found);
        if (search_data_in(sl_string_cstr(&options->data_path),
                           &found) &&
            strcmp(sl_string_cstr(&found),
                   sl_string_cstr(&options->data_path)) != 0 &&
            sl_iso_path_is_image(sl_string_cstr(&found))) {
            printf("simlife_port: using disc image %s inside "
                   "%s\n",
                   sl_string_cstr(&found),
                   sl_string_cstr(&options->data_path));
            sl_string_assign(&options->data_path,
                             sl_string_cstr(&found));
        }
        sl_string_free(&found);
    }
    if (have_world &&
        (sl_fat_path_is_image(sl_string_cstr(&options->data_path)) ||
         (sl_path_is_dir(sl_string_cstr(&options->data_path)) &&
          sl_game_root_score(
              sl_string_cstr(&options->data_path)) <= 0))) {
        /* Floppy image, or a folder of floppy images with no
         * extracted game root: mount merged FAT.  Only when
         * the folder actually holds images. */
        SlString error;
        bool is_img = sl_fat_path_is_image(
            sl_string_cstr(&options->data_path));
        ImageFindCtx probe;
        memset(&probe, 0, sizeof probe);
        sl_string_init(&probe.best);
        if (!is_img)
            sl_list_dir(sl_string_cstr(&options->data_path),
                        image_find_cb, &probe);
        if (is_img || probe.rank == 4) {
            sl_string_init(&error);
            if (!sl_fat_mount(sl_string_cstr(&options->data_path),
                              &error)) {
                fprintf(stderr, "simlife_port: floppy image: %s\n",
                        sl_string_cstr(&error));
                sl_string_free(&error);
                sl_string_free(&probe.best);
                result = 1;
                goto cleanup;
            }
            printf("simlife_port: mounted floppy image(s) %s\n",
                   sl_string_cstr(&options->data_path));
            sl_string_assign(&options->data_path, SL_ISO_ROOT);
            sl_string_free(&error);
        }
        sl_string_free(&probe.best);
    }
    if (have_world &&
        sl_iso_path_is_image(sl_string_cstr(&options->data_path))) {
        /* Disc image: mount it and address the data through
         * virtual sliso:/ paths (no extraction).  Default
         * world = first .LIF sorted, as in directory mode
         * (BREMSBIZ on the shipped disc). */
        SlString error;
        sl_string_init(&error);
        if (!sl_iso_mount(sl_string_cstr(&options->data_path),
                          &error)) {
            fprintf(stderr, "simlife_port: disc image: %s\n",
                    sl_string_cstr(&error));
            sl_string_free(&error);
            result = 1;
            goto cleanup;
        }
        printf("simlife_port: mounted disc image %s\n",
               sl_string_cstr(&options->data_path));
        sl_string_assign(&options->data_path, SL_ISO_ROOT);
        sl_string_free(&error);
    }
    if (have_world) {
        LoadOptions load_options;
        SlString error;
        LoadOptions_init(&load_options);
        sl_string_init(&error);
        if (options->seed >= 0) {
            load_options.seed.has = true;
            load_options.seed.value = (int32_t)options->seed;
        }
        if (!load_world(sl_string_cstr(&options->data_path), &world,
                        &error, &load_options)) {
            fprintf(stderr, "simlife_port: load failed: %s\n",
                    sl_string_cstr(&error));
            sl_string_free(&error);
            LoadOptions_free(&load_options);
            result = 1;
            goto cleanup;
        }
        sl_string_free(&error);
        LoadOptions_free(&load_options);
        /* Session 13, before ticks: WINGALF records, Data Log
         * tables, CFG/profile, tile bank supply, Data Log open
         * -- so autospeciate/icon edits and daily dump records
         * during --ticks see them. */
        load_wingalf_records(options, &world, &wingalf_records);
        g_history_records = &wingalf_records;
        load_dump_tables(&wingalf_records, &data_log);
        {
            /* _LoadGDefs: type-9 id 10001 -> gDefsWords
             * (session 28 item 4; was never populated). */
            SlConstByteSpan gdefs;
            if (main_wingalf_provider(&wingalf_records, 9, 10001,
                                      &gdefs) &&
                World_load_gdefs(&world, gdefs))
                printf("simlife_port: gDefs loaded\n");
        }
        read_sound_config(options, &world, &sound_config,
                          &cfg_found, &profile_keys);
        apply_sound_config(&sound_config, &world.state);
        printf("simlife_port: sound config music=%d animal=%d "
               "other=%d cfg=%s sound_mode=%d profile_keys=%d\n",
               sound_config.music_on, sound_config.animal_sound_on,
               sound_config.other_sound_on,
               cfg_found ? "read" : "absent",
               sound_config.sound_mode, profile_keys);
        tiles_early = load_tiles_early(options, &world, &tile_set);
        if (tiles_early) main_supply_tile_bank(&run_ctx);
        if (!sl_string_empty(&options->data_log_path)) {
            if (!data_log.tables_loaded) {
                fprintf(stderr, "simlife_port: --data-log needs "
                                "WINGALF type-4 tables 2501/2502 "
                                "beside --data\n");
                result = 1;
                goto cleanup;
            }
            if (!data_log_open(
                    &data_log, &world,
                    sl_string_cstr(&options->data_log_path),
                    options->data_log_append, 0, DUMP_OPT_ALL)) {
                result = 1;
                goto cleanup;
            }
        }
        World_run_ticks(&world, options->ticks);
        main_readback_tile_bank(&run_ctx);
        print_world_summary(&world);
        if (!sl_string_empty(&options->save_path)) {
            if (options->save_after_ticks > 0) {
                main_supply_tile_bank(&run_ctx);
                World_run_ticks(&world, options->save_after_ticks);
                main_readback_tile_bank(&run_ctx);
                print_world_summary(&world);
            }
            SlString save_error;
            sl_string_init(&save_error);
            if (!save_world_lif(&world, options, &save_error)) {
                fprintf(stderr, "simlife_port: save failed: %s\n",
                        sl_string_cstr(&save_error));
                sl_string_free(&save_error);
                result = 1;
                goto cleanup;
            }
            sl_string_free(&save_error);
        }
    } else if (!sl_string_empty(&options->save_path)) {
        fprintf(stderr, "simlife_port: --save needs --data\n");
        result = 2;
        goto cleanup;
    } else if (!sl_string_empty(&options->data_log_path)) {
        fprintf(stderr, "simlife_port: --data-log needs --data\n");
        result = 2;
        goto cleanup;
    } else {
        /* No world: CFG/profile still apply to the fallback
         * state the main loop will use. */
        read_sound_config(options, &world, &sound_config,
                          &cfg_found, &profile_keys);
        apply_sound_config(&sound_config, &fallback_state);
        apply_sound_config(&sound_config, &state);
    }

    /* Session 35: a bare launch (double-click) always opens
     * the window -- with data auto-found it plays, without it
     * the welcome panel explains what to add.  Before, the
     * no-data bare launch printed to an invisible console and
     * exited, which reads as "the game does not start". */
    const bool want_run = options->no_options || have_world ||
                          options->headless_smoke ||
                          options->window || options->panel_chosen ||
                          options->edit_window ||
                          !sl_string_empty(&options->menu_open) ||
                          !sl_string_empty(&options->dump_ppm_path) ||
                          options->frames >= 0 ||
                          options->title_song == 1 ||
                          options->backend_chosen ||
                          options->help_topic != -2;
    if (!want_run) {
        printf("simlife_port: no SimLife data found. Put your "
               "disc image or installed game folder beside "
               "this program, drag it onto the program, or "
               "use --data PATH (see --help).\n");
        result = 0;
        goto cleanup;
    }

    /* Help-only invocation: one headless frame unless the user
     * asked for a window/backend explicitly. */
    PlatformBackend backend = options->backend;
    if (options->help_topic != -2 && !options->window &&
        !options->backend_chosen && !have_world)
        backend = PlatformBackend_Headless;
    platform = create_platform(backend);
    if (platform == NULL) {
        fprintf(stderr,
                "simlife_port: backend '%s' is not compiled into "
                "this build\n",
                backend_name(backend));
        result = 1;
        goto cleanup;
    }
    /* Session 32: player settings.  Windowed runs remember
     * window size/fullscreen/volume/timbre in a per-user file;
     * headless runs never touch it (deterministic tests and
     * checksums) unless --settings names a file explicitly.
     * CLI flags override the file for this run and are what
     * gets remembered at exit. */
    if (!options->no_settings &&
        (!sl_string_empty(&options->settings_path) ||
         backend != PlatformBackend_Headless)) {
        settings_active = true;
        if (!sl_string_empty(&options->settings_path)) {
            sl_string_assign(&settings_file,
                             sl_string_cstr(&options->settings_path));
        } else {
            SlString dir = user_data_dir();
            sl_join_entry(sl_string_cstr(&dir), "settings.ini",
                          &settings_file);
            sl_string_free(&dir);
        }
        if (player_settings_load(&settings,
                                 sl_string_cstr(&settings_file)))
            printf("simlife_port: player settings from %s "
                   "(window %dx%d fullscreen=%d volume=%d "
                   "timbre=%d)\n",
                   sl_string_cstr(&settings_file),
                   settings.window_width, settings.window_height,
                   settings.fullscreen ? 1 : 0,
                   settings.volume_percent, settings.music_timbre);
    }
    if (options->fullscreen >= 0)
        settings.fullscreen = options->fullscreen != 0;
    if (options->volume_percent >= 0)
        settings.volume_percent = options->volume_percent;
    if (options->music_timbre_chosen)
        settings.music_timbre = options->music_timbre;
    if (options->map_style >= 0)
        settings.map_style = options->map_style;
    if (options->window_scale >= 1 && options->window_scale <= 4)
        settings.window_scale = options->window_scale;
    player_settings_initial_window_size(
        &settings, options->window_scale, kSurfaceW, kSurfaceH,
        &config.width, &config.height);
    config.fullscreen =
        settings.fullscreen && backend != PlatformBackend_Headless;
    windowed_backend = backend != PlatformBackend_Headless;
    if (windowed_backend && !config.fullscreen) {
        last_window_w = config.width;
        last_window_h = config.height;
    }
    if (!Platform_create_window(platform, &config)) {
        fprintf(stderr,
                "simlife_port: failed to create window "
                "(backend '%s')\n",
                Platform_backend_name(platform));
        result = 1;
        goto cleanup;
    }
    /* Original timer: 34 ms active / 340 ms inactive (_Dawdle,
     * notes/biogamerec.md + session5_expansion.md). */
    Platform_set_timer(platform, 34);

    const bool headless =
        backend == PlatformBackend_Headless;
    const long frame_limit =
        options->frames >= 0 ? options->frames : (headless ? 1 : 0);

    /* Real grid when a world is loaded, else synthetic 8px cells. */
    const int cols = have_world ? world.cols : width / 8;
    const int rows = have_world ? world.rows : height / 8;
    Framebuffer_init(&framebuffer, kSurfaceW, kSurfaceH, 8);
    default_palette(&palette);

    /* Session 6/7: WINMAIN input handlers behind shim dispatch.
     * WINGALF window objects are registered from the user's data
     * (ui_windows.h); terrain edit tools apply to the world layers,
     * other apply/inspect hooks log until their bodies lift. */
    /* Session 8: main loop (menus/tutor/audio).  Sink selection:
     * --audio-wav file sink, else SDL device when the SDL backend
     * is in use, else a counting null sink.  Destroyed before the
     * platform so the SDL sink closes before SDL_Quit (audio_sdl.h
     * ordering note). */
    if (!sl_string_empty(&options->audio_wav_path)) {
        audio_sink = WavFileSink_create(
            sl_string_cstr(&options->audio_wav_path), 22050, 1);
        /* The concrete sink embeds PcmSink first (sound.h), so the
         * heap sink pointer is the WavFileSink pointer. */
        wav_sink = (WavFileSink *)audio_sink;
    } else if (!headless && sdl_audio_available()) {
        SlString audio_error;
        SdlPcmSink *sdl_sink;
        sl_string_init(&audio_error);
        sdl_sink = create_sdl_pcm_sink(22050, 1, &audio_error);
        if (sdl_sink != NULL) {
            audio_sink = SdlPcmSink_as_sink(sdl_sink);
        } else {
            fprintf(stderr,
                    "simlife_port: SDL audio unavailable (%s); "
                    "silent sink\n",
                    sl_string_cstr(&audio_error));
        }
        sl_string_free(&audio_error);
    }
    if (audio_sink == NULL)
        audio_sink = NullSink_create(22050, 1);


    MainLoopHooks loop_hooks;
    MainLoopHooks_init(&loop_hooks);
    loop_hooks.tick_world.fn = hook_tick_world;
    loop_hooks.tick_world.ctx = &run_ctx;
    loop_hooks.new_scenario.fn = hook_new_scenario;
    loop_hooks.new_scenario.ctx = &run_ctx;
    loop_hooks.quit.fn = hook_quit;
    loop_hooks.quit.ctx = &run_ctx;
    loop_hooks.save_game.fn = hook_save_game;
    loop_hooks.save_game.ctx = &run_ctx;
    loop_hooks.menu_action.fn = hook_menu_action;
    loop_hooks.menu_action.ctx = &run_ctx;
    loop_hooks.disaster_body.fn = hook_disaster_body;
    loop_hooks.disaster_body.ctx = &run_ctx;
    loop_hooks.do_command_unrouted.fn = hook_do_command_unrouted;
    loop_hooks.do_command_unrouted.ctx = &run_ctx;
    loop_hooks.load_menu_bar.fn = hook_load_menu_bar;
    loop_hooks.load_menu_bar.ctx = &run_ctx;
    loop_hooks.load_popup.fn = hook_load_popup;
    loop_hooks.load_popup.ctx = &run_ctx;
    loop_hooks.load_song_smf.fn = hook_load_song_smf;
    loop_hooks.load_song_smf.ctx = &run_ctx;
    loop_hooks.load_sfx_payload.fn = hook_load_sfx_payload;
    loop_hooks.load_sfx_payload.ctx = &run_ctx;
    loop_hooks.tutor_message.fn = hook_tutor_message;
    loop_hooks.tutor_message.ctx = &run_ctx;
    loop_hooks.log.fn = hook_log;
    loop_hooks.log.ctx = &run_ctx;
    loop_hooks.open_window.fn = hook_open_window;
    loop_hooks.open_window.ctx = &run_ctx;
    loop_hooks.close_window.fn = hook_close_window;
    loop_hooks.close_window.ctx = &run_ctx;
    loop_hooks.dialog_action.fn = hook_dialog_action;
    loop_hooks.dialog_action.ctx = &run_ctx;
    loop_hooks.variables_gauge.fn = hook_variables_gauge;
    loop_hooks.variables_gauge.ctx = &run_ctx;
    loop_hooks.physics_accept.fn = hook_physics_accept;
    loop_hooks.physics_accept.ctx = &run_ctx;
    loop_hooks.beep.fn = hook_beep;
    loop_hooks.beep.ctx = &run_ctx;
    SimState *sim_state = have_world ? &world.state : &fallback_state;
    MainLoop_init(&main_loop, sim_state, audio_sink, &loop_hooks);
    main_loop.sound.config.timbre_mode = settings.music_timbre;
    MainLoop_sound_set_master_gain_q8(
        &main_loop,
        player_settings_volume_gain_q8(settings.volume_percent));
    {
        CensusProcHooks census_hooks;
        CensusProcHooks_init(&census_hooks);
        census_hooks.menu_items.fn = hook_census_menu_items;
        census_hooks.menu_items.ctx = &run_ctx;
        MainLoop_set_census_hooks(&main_loop, &census_hooks);
    }
    main_loop_ready = true;
    run_ctx.loop = &main_loop;
    main_install_lab_hooks(&run_ctx); /* session 15 */
    /* Session 15 WinHelp viewer: --help-file bytes, else try
     * SL31.HLP then SL30.HLP beside --data.  Session 19 hunt 3:
     * load whenever data is present, not only for --help-topic
     * -- pre-fix F1 / help-mode clicks in a normal run reached
     * the help_topic hook with no document loaded and silently
     * did nothing.  A requested topic still opens + prints and
     * is fatal when unavailable; a plain load failure is not. */
    if (options->help_topic != -2 ||
        !sl_string_empty(&options->help_file_path) ||
        !sl_string_empty(&options->data_path)) {
        SlBytes hlp;
        sl_bytes_init(&hlp);
        bool loaded = false;
        if (!sl_string_empty(&options->help_file_path)) {
            loaded = sl_read_file(
                sl_string_cstr(&options->help_file_path), &hlp);
        } else if (!sl_string_empty(&options->data_path)) {
            const char *names[2] = {"SL31.HLP", "SL30.HLP"};
            for (int ni = 0; ni < 2 && !loaded; ++ni) {
                SlString path, sub, path2;
                sl_string_init(&path);
                sl_string_init(&sub);
                sl_string_init(&path2);
                sl_join_ci(sl_string_cstr(&options->data_path),
                           names[ni], &path);
                loaded = sl_read_file(sl_string_cstr(&path), &hlp);
                if (!loaded) {
                    sl_join_ci(
                        sl_string_cstr(&options->data_path),
                        "SIMLIFE", &sub);
                    sl_join_ci(sl_string_cstr(&sub), names[ni],
                               &path2);
                    loaded =
                        sl_read_file(sl_string_cstr(&path2), &hlp);
                }
                sl_string_free(&path);
                sl_string_free(&sub);
                sl_string_free(&path2);
            }
        }
        if (!loaded ||
            !MainLoop_load_help(
                &main_loop,
                sl_const_byte_span(hlp.data, hlp.size))) {
            sl_bytes_free(&hlp);
            if (options->help_topic != -2) {
                fprintf(stderr,
                        "simlife_port: the help file was not "
                        "found. It (SL31.HLP) is part of your "
                        "SimLife data; point --data at that "
                        "data, or --help-file at the file.\n");
                result = 1;
                goto cleanup;
            }
        } else if (options->help_topic != -2) {
        sl_bytes_free(&hlp);
        const bool opened =
            options->help_topic < 0
                ? MainLoop_open_help_contents(&main_loop)
                : MainLoop_open_help_context(
                      &main_loop, (uint32_t)options->help_topic);
        if (!opened) {
            fprintf(stderr, "simlife_port: help topic not found\n");
            result = 1;
            goto cleanup;
        }
        printf("simlife_port: help title=%s lines=%zu\n",
               main_loop.help_view.topic->title.data
                   ? main_loop.help_view.topic->title.data : "",
               winhelp_view_line_count(&main_loop.help_view));
        for (size_t li = 0;
             li < winhelp_view_line_count(&main_loop.help_view);
             ++li)
            printf("%s\n",
                   winhelp_view_line(&main_loop.help_view, li));
        } else {
            sl_bytes_free(&hlp);
        }
    }
    /* Consume presentation records accumulated during --ticks
     * now that song/SFX/census hooks have a loop. */
    main_consume_presentation(&run_ctx);

    InputHooks input_hooks;
    InputHooks_init(&input_hooks);
    MainLoop_make_input_hooks(&main_loop, &input_hooks);
    input_hooks.single_step.fn = hook_single_step;
    input_hooks.single_step.ctx = &run_ctx;
    input_hooks.inspect_cell.fn = hook_inspect_cell;
    input_hooks.inspect_cell.ctx = &run_ctx;
    input_hooks.apply_tool.fn = hook_apply_tool;
    input_hooks.apply_tool.ctx = &run_ctx;
    input_hooks.center_edit.fn = hook_center_edit;
    input_hooks.center_edit.ctx = &run_ctx;
    input_hooks.edit_scroll.fn = hook_edit_scroll;
    input_hooks.edit_scroll.ctx = &run_ctx;
    GameInputHandler_init(&input_handler, sim_state, &input_hooks);
    {
        /* Session 58: EGAD cheat (_DoCheats 0x14). */
        {
            SlString codes[54];
            for (int i = 0; i < 54; ++i) {
                sl_string_init(&codes[i]);
                sl_string_assign(&codes[i], kCheatCodes[i]);
            }
            GameInputHandler_set_cheat_codes(&input_handler,
                                             codes, 54);
            for (int i = 0; i < 54; ++i) sl_string_free(&codes[i]);
        }
        input_handler.hooks.cheat.fn = hook_cheat;
        input_handler.hooks.cheat.ctx = &run_ctx;
    }
    /* Session 36: remembered game speed (settings.ini).  Only
     * when settings are active, so headless determinism and
     * the default Medium check mark are unchanged otherwise.
     * Menu check marks refresh when the bar installs below. */
    if (settings_active)
        GameInputHandler_set_speed(&input_handler,
                                   settings.game_speed);
    input_handler_ready = true;
    MainLoop_bind_input(&main_loop, &input_handler);
    run_ctx.input = &input_handler;
    main_loop.panel.draw_offset_y = kMenuH;
    /* Sweep 3: arrow-cursor clamp surface (framebuffer size;
     * resize stretches presentation, not the surface). */
    GameInputHandler_set_cursor_surface(&input_handler, kSurfaceW,
                                        kSurfaceH - kMenuH);
    if (have_world) {
        input_handler.edit_view.cols = world.cols;
        input_handler.edit_view.rows = world.rows;
        /* Session 19 hunt 3: gColsExp is log2(cols) and feeds
         * _gEditClickCellNum; it was never synced from the
         * world (stuck at the 512-col default). */
        input_handler.edit_view.cols_exp = 0;
        while ((1 << (input_handler.edit_view.cols_exp + 1)) <=
               world.cols)
            ++input_handler.edit_view.cols_exp;
        have_wingalf_ui =
            load_wingalf_ui(options, &world, &input_handler,
                            &wingalf_windows, &wingalf_archive,
                            &draw_ctx, &tile_set, tiles_early) > 0;
        if (have_wingalf_ui) {
            /* Session 49: drawn origins of the always-open
             * windows, so hit-testing matches drawing (see
             * input_handlers.h).  Edit tile origin is the
             * tile-area object's client origin. */
            static const UiWindowKind kAlwaysOpen[4] = {
                UiWindowKind_Edit, UiWindowKind_Map,
                UiWindowKind_MapRibbon, UiWindowKind_EditRibbon};
            for (int i = 0; i < 4; ++i) {
                const WindowDef *w = WingalfWindows_find(
                    &wingalf_windows, (int)kAlwaysOpen[i]);
                if (w)
                    GameInputHandler_set_kind_origin(
                        &input_handler, kAlwaysOpen[i], w->rect[0],
                        w->rect[1]);
            }
            const WindowDef *edit_win =
                WingalfWindows_find(&wingalf_windows, 0);
            RectI tiles;
            if (edit_win &&
                edit_window_tile_rect(edit_win, 0, 0, &tiles)) {
                input_handler.edit_view.tile_origin_x = tiles.left;
                input_handler.edit_view.tile_origin_y = tiles.top;
            }
        }
        if (!tiles_early && TileSet_loaded(&tile_set))
            main_supply_tile_bank(&run_ctx);
        if (have_wingalf_ui)
            MainLoop_set_panel_windows(&main_loop, &wingalf_windows);
        main_register_fallback_objects(
            &input_handler,
            have_wingalf_ui ? &wingalf_windows : NULL);
        if (MainLoop_install_menu_bar(&main_loop, 0)) {
            const MenuBar *bar = MainLoop_menu_bar(&main_loop);
            printf("simlife_port: menu bar 0 installed "
                   "(%zu menus)\n",
                   bar != NULL ? bar->menus.size : (size_t)0);
        }
        /* Session 18: NE resources from the user's own
         * SIMLIFEW.EXE beside the data (bring-your-own-data):
         * the ACCELERATORTABLE (62 entries) + dialog templates.
         * WINMAIN LoadAccelerators + TranslateAccelerator in
         * the message loop (notes/resources.md). */
        {
            WingalfDirVec dirs;
            SL_VEC_INIT(dirs);
            wingalf_dirs(options, &world, &dirs);
            for (size_t d = 0; d < dirs.size; ++d) {
                SlString exe_path;
                SlBytes exe;
                sl_string_init(&exe_path);
                sl_bytes_init(&exe);
                sl_join_ci(sl_string_cstr(&dirs.data[d]),
                           "SIMLIFEW.EXE", &exe_path);
                if (read_file_bytes(sl_string_cstr(&exe_path),
                                    &exe)) {
                    int dialogs = 0;
                    /* EXE identity: recognised build is
                     * 718336 bytes, "Ver 1.00z Apr  2 1993"
                     * (1997 CDs + SZDD installer, verified).
                     * An unrecognised build still runs from
                     * its data; only EXE-derived accelerator/
                     * dialog tables are skipped. */
                    bool recognised = exe.size == 718336;
                    if (recognised) {
                        recognised = false;
                        for (size_t k = 0; k + 21 <= exe.size; k++) {
                            if (memcmp(exe.data + k,
                                       "Ver 1.00z Apr  2 1993",
                                       21) == 0) {
                                recognised = true;
                                break;
                            }
                        }
                    }
                    if (!recognised) {
                        printf("simlife_port: SIMLIFEW.EXE is "
                               "not the recognised 1.00z build "
                               "(%zu bytes); continuing from "
                               "data files, EXE-derived tables "
                               "skipped\n", exe.size);
                        sl_bytes_free(&exe);
                        sl_string_free(&exe_path);
                        break;
                    }
                    const Haccel accel = shim_load_ne_ui_resources(
                        shim_byte_span(exe.data, exe.size),
                        &dialogs);
                    if (accel != 0) {
                        MainLoop_set_accelerator(&main_loop,
                                                 (int)accel);
                        printf("simlife_port: accelerators %zu, "
                               "dialog templates %d (from "
                               "SIMLIFEW.EXE)\n",
                               shim_accelerator_count(accel),
                               dialogs);
                    }
                    /* Keep EXE bytes for cursor decode. */
                    sl_bytes_free(&g_exe_bytes);
                    g_exe_bytes = exe;
                    {
                        /* _InitApplication: SIMLIFE window
                         * icon (session 28 item 4) + HELIX0-2
                         * iconic frames (session 29 item 5). */
                        if (shim_icon_from_ne(
                                shim_byte_span(g_exe_bytes.data,
                                               g_exe_bytes.size),
                                "SIMLIFE", g_icon_rgba)) {
                            g_icon_loaded = true;
                            if (platform &&
                                Platform_set_window_icon(
                                    platform, g_icon_rgba))
                                printf("simlife_port: window "
                                       "icon set (SIMLIFE)\n");
                        }
                        {
                            static const char *kHelix[3] = {
                                "HELIX0", "HELIX1", "HELIX2"};
                            g_helix_loaded = 0;
                            for (int i = 0; i < 3; ++i)
                                if (shim_icon_from_ne(
                                        shim_byte_span(
                                            g_exe_bytes.data,
                                            g_exe_bytes.size),
                                        kHelix[i],
                                        g_helix_rgba[i]))
                                    ++g_helix_loaded;
                        }
                    }
                    sl_bytes_init(&exe);
                    sl_string_free(&exe_path);
                    break;
                }
                sl_bytes_free(&exe);
                sl_string_free(&exe_path);
            }
            wingalf_dirs_free(&dirs);
        }
    } else {
        /* No world/data: build dialogs still open on the
         * reconstructed fallback geometry. */
        main_register_fallback_objects(&input_handler, NULL);
    }
    /* Title song (session 13 task e): WINMAIN starts TITLE
     * (index 6, volume 126 -- dead arg) after profile read,
     * gated by _gMusicOn, via the sound slice's
     * MainLoop_begin_title_song (embedded SoundMain). */
    if (options->title_song == 1 ||
        (options->title_song < 0 && sim_state->gMusicOn != 0)) {
        if (options->title_song == 1) sim_state->gMusicOn = 1;
        const bool started =
            MainLoop_begin_title_song(&main_loop);
        printf("simlife_port: title song %s (%zu frames queued)\n",
               started ? "started" : "dropped (no WINGALF song)",
               SoundPlayer_queued_frames(&main_loop.player));
    }
    if (options->tutor) {
        MainLoop_start_tutorial(&main_loop);
        printf("simlife_port: tutorial started (msg=0x%x, "
               "menu bar %d)\n",
               (unsigned)main_loop.tutor.state.curr_msg,
               main_loop.menu_bar_id);
    }
    if (options->panel_chosen &&
        options->panel != MainPanel_None) {
        /* Session 58: --panel phenotype/variables seed the
         * hilite with the first live member of the kind so
         * the surface is reachable headlessly.  Invented
         * testing route; the menu gate stays faithful. */
        if (have_world &&
            (options->panel == MainPanel_PhenotypeAnimal ||
             options->panel == MainPanel_VariablesAnimal ||
             options->panel == MainPanel_PhenotypePlant ||
             options->panel == MainPanel_VariablesPlant ||
             options->panel == MainPanel_Speciate)) {
            const bool plant =
                options->panel == MainPanel_PhenotypePlant ||
                options->panel == MainPanel_VariablesPlant;
            const SlBytes *model =
                plant ? &world.plant_member_model
                      : &world.animal_member_model;
            const U16Vec *species =
                plant ? &world.plant_member_species
                      : &world.animal_member_species;
            for (size_t i = 0; i < model->size / 0x26; ++i) {
                const uint8_t *m = model->data + i * 0x26;
                if (!(m[8] & 1) || i >= species->size) continue;
                const int32_t num = (int32_t)(
                    (uint32_t)m[4] | ((uint32_t)m[5] << 8) |
                    ((uint32_t)m[6] << 16) | ((uint32_t)m[7] << 24));
                MainLoop_set_hilite(&main_loop, plant,
                                    species->data[i], (int)i, num);
                break;
            }
        }
        MainLoop_open_panel(&main_loop, options->panel);
        printf("simlife_port: panel %s opened%s\n",
               MainPanel_name(options->panel),
               have_wingalf_ui
                   ? ""
                   : " (no WINGALF data; reconstructed fallback "
                     "for build dialogs)");
        main_apply_panel_layout(&main_loop, &wingalf_windows,
                                framebuffer.width,
                                framebuffer.height);
        main_publish_census_open(&run_ctx);
    }
    if (options->dialog == 6) picker_open_datalog(&run_ctx);
    else if (options->dialog == 2) picker_open(&run_ctx, 2);
    else if (options->dialog == 7)
        main_lab_biolab_action(&run_ctx, MainBioLab_LoadOne,
                               false, 0);
    for (size_t i = 0; i < options->menu_commands.size; ++i) {
        const long command = options->menu_commands.data[i];
        MainLoop_dispatch_command(&main_loop, (int)command);
        printf("simlife_port: dispatched menu command "
               "0x%04lx (speed=%d)\n",
               command, (int)input_handler.state.sim_speed);
        run_ctx.sim_speed = input_handler.state.sim_speed;
        main_apply_panel_layout(&main_loop, &wingalf_windows,
                                framebuffer.width,
                                framebuffer.height);
        main_publish_census_open(&run_ctx);
        main_readback_tile_bank(&run_ctx);
        main_consume_presentation(&run_ctx);
        if (input_quit) break;
    }
    /* Session 36 hooks, applied last so the requested surface
     * is the one rendered: --edit-window goes through the real
     * Windows-menu command 0xfd45 (_OpenEditWindow), --menu
     * opens the real
     * MenuUi dropdown state.  Without game data there is no
     * menu bar to open (labels live in the user's WINGALF);
     * say so plainly and leave the welcome panel up. */
    if (options->edit_window) {
        MainLoop_dispatch_command(&main_loop, 0xfd45);
        printf("simlife_port: edit window %s\n",
               !have_world ? "requested (no game data yet)"
               : have_wingalf_ui
                   ? "opened"
                   : "whole map only (incomplete game data, "
                     "see notice in window)");
    }
    if (!sl_string_empty(&options->menu_open)) {
        const char *want = sl_string_cstr(&options->menu_open);
        const MenuBar *bar = MainLoop_menu_bar(&main_loop);
        int menu_index = -1;
        long as_index = 0;
        if (parse_long(want, &as_index) && as_index >= 0)
            menu_index = (int)as_index;
        else if (bar) {
            for (size_t m = 0; m < bar->menus.size; ++m) {
                SlString text, hint;
                sl_string_init(&text);
                sl_string_init(&hint);
                menu_label_display(
                    sl_string_cstr(&bar->menus.data[m].title),
                    &text, &hint, NULL);
                const bool match =
                    sl_ascii_ieq(sl_string_cstr(&text), want);
                sl_string_free(&text);
                sl_string_free(&hint);
                if (match) { menu_index = (int)m; break; }
            }
        }
        if (menu_index >= 0 &&
            MainLoop_open_menu_dropdown(
                &main_loop, menu_index, (int)options->menu_item)) {
            SlString text, hint;
            sl_string_init(&text);
            sl_string_init(&hint);
            menu_label_display(
                sl_string_cstr(&bar->menus.data[menu_index].title),
                &text, &hint, NULL);
            printf("simlife_port: menu %d (%s) open, item %ld\n",
                   menu_index, sl_string_cstr(&text),
                   options->menu_item);
            sl_string_free(&text);
            sl_string_free(&hint);
        } else if (!bar) {
            printf("simlife_port: --menu %s: no menus %s\n", want,
                   have_world ? "with incomplete game data "
                                "(see notice in window)"
                              : "without game data "
                                "(see welcome panel)");
        } else {
            printf("simlife_port: --menu %s: no such menu "
                   "(%zu menus, 0-based)\n",
                   want, bar->menus.size);
        }
    }
    if (!sl_string_empty(&options->song_path)) {
        SlBytes song_bytes;
        bool song_ok;
        sl_bytes_init(&song_bytes);
        song_ok =
            read_file_bytes(sl_string_cstr(&options->song_path),
                            &song_bytes) &&
            MainLoop_begin_song_smf(
                &main_loop,
                sl_const_byte_span(song_bytes.data, song_bytes.size),
                -1);
        sl_bytes_free(&song_bytes);
        if (!song_ok) {
            fprintf(stderr, "simlife_port: cannot play song '%s'\n",
                    sl_string_cstr(&options->song_path));
            result = 1;
            goto cleanup;
        }
        printf("simlife_port: song %s queued (%zu frames)\n",
               sl_string_cstr(&options->song_path),
               SoundPlayer_queued_frames(&main_loop.player));
    }
    {
        ShimGameInputHandler shim_handler;
        shim_handler.fn = shim_input_handler;
        shim_handler.ctx = &input_handler;
        shim_set_game_input_handler(shim_handler);
        shim_handler_set = true;
    }

    long frames_done = 0;
    bool quit = false;
    bool splash_open =
        ((!headless && !options->edit_window &&
          sl_string_empty(&options->menu_open)) ||
         options->splash) &&
        have_wingalf_ui;
    /* Session 34: in-game Settings panel (F9). */
    SettingsPanel settings_panel;
    SettingsPanel_init(&settings_panel);
    if (options->settings_panel) SettingsPanel_open(&settings_panel);
    bool mouse_left_down = false;
    /* Hunt 4 + item 6: present letterboxes the framebuffer into
     * the window (aspect preserved), so mouse coords map back
     * through the same letterbox rect after a resize. */
    int window_w = config.width, window_h = config.height;
    /* Item 6 input-draw state: windowed until-quit mode draws
     * immediately after input (throttled to one input-only draw
     * per 8 ms) instead of waiting up to a full 34 ms timer
     * period for the click/key/resize to become visible.  Timer
     * frames still own ticking/tutor/audio/hold-repeat. */
    bool pending_input_draw = false;
    uint64_t last_input_draw_ms = 0;
    size_t clicks_injected = 0; /* session 44 --click queue */
    int held_modifiers = 0; /* session 53 --key-down holds */
    while (!quit && (frame_limit == 0 || frames_done < frame_limit)) {
        /* Session 49: foreground ribbon/main-window pair
         * follows the loop's edit mode every frame (covers
         * --edit-window, menu, ribbon and tutor routes). */
        GameInputHandler_set_edit_mode(&input_handler,
                                       main_loop.edit_mode);
        /* Session 49: species presence/selection sync ran only
         * at load and while a panel was drawn, so on the main
         * screen the ribbon species strip/arrows saw a stale
         * presence table (only slot 0 present after a .LIF
         * load) and strip clicks did nothing.  Sync every
         * frame before events dispatch. */
        if (have_world) sync_panel_data(&main_loop, &world);
        if (headless) {
            /* Deterministic manual clock: one timer interval/frame. */
            HeadlessPlatform *headless_platform =
                HeadlessPlatform_from_platform(platform);
            if (headless_platform != NULL) {
                HeadlessPlatform_advance_time(headless_platform, 34);
                /* Session 44: one queued --click per frame, only
                 * after the first drawn frame so the panel origin
                 * and hit rects the click must land on exist.
                 * MouseDown+MouseUp (or one MouseDoubleClick)
                 * through the same event path a real press takes. */
                if (frames_done >= 1 &&
                    clicks_injected < options->clicks_size) {
                    const int cx =
                        options->clicks_data[clicks_injected].x;
                    const int cy =
                        options->clicks_data[clicks_injected].y;
                    const int click_kind =
                        options->clicks_data[clicks_injected].kind;
                    ++clicks_injected;
                    if (click_kind >= 5) {
                        /* Session 52 --key: KeyDown, the
                         * WM_CHAR a real keyboard follows
                         * with (rename typing needs it), then
                         * KeyUp -- same order SDL/Win32
                         * deliver.  Headless key codes are
                         * VKs, so no backend translation. */
                        PlatformEvent key_event;
                        PlatformEvent_init(&key_event);
                        key_event.key = cx;
                        if (click_kind == 6)
                            held_modifiers |= cy;
                        else if (click_kind == 7)
                            held_modifiers &= ~cy;
                        key_event.modifiers =
                            click_kind == 5
                                ? (cy | held_modifiers)
                                : held_modifiers;
                        if (click_kind != 7) {
                            key_event.type =
                                PlatformEventType_KeyDown;
                            HeadlessPlatform_inject_event(
                                headless_platform, &key_event);
                        }
                        if (click_kind != 7 &&
                            options->clicks_data
                                [clicks_injected - 1]
                                .character != 0) {
                            key_event.type =
                                PlatformEventType_Char;
                            key_event.character =
                                options->clicks_data
                                    [clicks_injected - 1]
                                    .character;
                            HeadlessPlatform_inject_event(
                                headless_platform, &key_event);
                        }
                        if (click_kind != 6) {
                            key_event.type =
                                PlatformEventType_KeyUp;
                            key_event.character = 0;
                            HeadlessPlatform_inject_event(
                                headless_platform, &key_event);
                        }
                        printf("simlife_port: injected %s "
                               "vk=0x%02x modifiers=%d "
                               "held=%d\n",
                               click_kind == 6 ? "key-down"
                               : click_kind == 7 ? "key-up"
                                                 : "key",
                               cx, cy, held_modifiers);
                    } else {
                    PlatformEvent click;
                    PlatformEvent_init(&click);
                    /* --click is framebuffer coords; the event
                     * path letterbox-maps window coords back, so
                     * unmap through the same box (a 2x window
                     * otherwise halves the click). */
                    if (window_w > 0 && window_h > 0 &&
                        framebuffer.width > 0 &&
                        framebuffer.height > 0 &&
                        (window_w != framebuffer.width ||
                         window_h != framebuffer.height)) {
                        const PlatformLetterbox box =
                            platform_letterbox(
                                window_w, window_h,
                                framebuffer.width,
                                framebuffer.height);
                        click.x = platform_letterbox_unmap_coord(
                            cx, box.x, box.w, framebuffer.width);
                        click.y = platform_letterbox_unmap_coord(
                            cy, box.y, box.h, framebuffer.height);
                    } else {
                        click.x = cx;
                        click.y = cy;
                    }
                    click.button = 1;
                    /* Session 53: modifier-held mouse chords. */
                    click.modifiers = held_modifiers;
                    if (click_kind == 1) {
                        click.type =
                            PlatformEventType_MouseDoubleClick;
                        click.buttons = kButtonHeldLeft;
                        HeadlessPlatform_inject_event(
                            headless_platform, &click);
                    } else if (click_kind == 2) {
                        click.type = PlatformEventType_MouseDown;
                        click.buttons = kButtonHeldLeft;
                        HeadlessPlatform_inject_event(
                            headless_platform, &click);
                    } else if (click_kind == 3) {
                        click.type = PlatformEventType_MouseUp;
                        click.buttons = 0;
                        HeadlessPlatform_inject_event(
                            headless_platform, &click);
                    } else if (click_kind == 4) {
                        click.type = PlatformEventType_MouseMove;
                        click.buttons = kButtonHeldLeft;
                        HeadlessPlatform_inject_event(
                            headless_platform, &click);
                    } else {
                        click.type = PlatformEventType_MouseDown;
                        click.buttons = kButtonHeldLeft;
                        HeadlessPlatform_inject_event(
                            headless_platform, &click);
                        click.type = PlatformEventType_MouseUp;
                        click.buttons = 0;
                        HeadlessPlatform_inject_event(
                            headless_platform, &click);
                    }
                    printf("simlife_port: injected %s %d,%d\n",
                           click_kind == 1 ? "double-click"
                           : click_kind == 2 ? "press"
                           : click_kind == 3 ? "release"
                           : click_kind == 4 ? "move" : "click",
                           cx, cy);
                    }
                }
            }
        }
        PlatformEvent event;
        int paint_cx = 0, paint_cy = 0;
        RectI paint_surface = RectI_make(0, 0, 0, 0);
        bool saw_timer = false;
        bool saw_input = false;
        int events_this_frame = 0;
        /* Menu font is fixed for the drain (fonts load once);
         * resolving it per event was pure overhead (item 6). */
        ResolvedFont menu_font = resolve_font(&draw_ctx.fonts, 1);
        if (!ResolvedFont_ok(&menu_font))
            menu_font = resolve_font(&draw_ctx.fonts, 0);
        PlatformEvent_init(&event);
        /* Item 6 event budget: an input flood backlog must not
         * delay the frame/timer behind unbounded dispatch; the
         * remainder stays queued for the next iteration. */
        while (events_this_frame < 1024 &&
               Platform_poll_event(platform, &event)) {
            ++events_this_frame;
            if (event.type != PlatformEventType_Timer)
                saw_input = true;
            if (event.type == PlatformEventType_Resize &&
                event.width > 0 && event.height > 0) {
                window_w = event.width;
                window_h = event.height;
                /* Remember the windowed size only: a fullscreen
                 * Resize carries the monitor size, which must
                 * not become next run's window size. */
                if (windowed_backend &&
                    !Platform_is_fullscreen(platform) &&
                    player_settings_window_size_usable(
                        event.width, event.height)) {
                    last_window_w = event.width;
                    last_window_h = event.height;
                    /* Session 38: a size that is not the exact
                     * scale multiple (manual drag, or a backend
                     * display clamp) means the scale row must
                     * read Auto, not a size the window is not. */
                    if (settings.window_scale >= 1 &&
                        settings.window_scale <= 4 &&
                        (event.width !=
                             kSurfaceW * settings.window_scale ||
                         event.height !=
                             kSurfaceH * settings.window_scale))
                        settings.window_scale = 0;
                }
            }
            /* Session 32 window-level keys, before picker /
             * splash / modal routing: F11 or Alt+Enter toggles
             * fullscreen, Ctrl+Plus/Ctrl+Minus adjusts master
             * volume.  These are port controls, not original
             * game keys (F11 and Ctrl+OEM-plus/minus are unused
             * by the original accelerator table); they work on
             * the splash and over modals because they only
             * touch presentation, never game state. */
            if (event.type == PlatformEventType_KeyDown) {
                const int vk = translate_event(&event,
                                               options->backend)
                                   .vk;
                const bool alt =
                    (event.modifiers & kModAlt) != 0;
                const bool ctrl =
                    (event.modifiers & kModControl) != 0;
                if (!event.repeat &&
                    (vk == 0x7a /* VK_F11 */ ||
                     (alt && vk == 0x0d /* VK_RETURN */))) {
                    const bool want =
                        !Platform_is_fullscreen(platform);
                    if (Platform_set_fullscreen(platform, want)) {
                        settings.fullscreen = want;
                        printf("simlife_port: fullscreen %s "
                               "(F11 / Alt+Enter toggles)\n",
                               want ? "on" : "off");
                        if (!want)
                            main_apply_window_scale(
                                platform, &settings,
                                &last_window_w, &last_window_h);
                    }
                    continue;
                }
                if (!event.repeat && vk == 0x78 /* VK_F9 */ &&
                    !MainLoop_modal_open(&main_loop) &&
                    !MainLoop_rename_active(&main_loop) &&
                    !MainLoop_help_open(&main_loop) &&
                    !g_picker_mode && !splash_open) {
                    /* Session 34: Settings panel.  F9 is unused
                     * by the original accelerator table. */
                    if (settings_panel.open)
                        SettingsPanel_close(&settings_panel);
                    else
                        SettingsPanel_open(&settings_panel);
                    continue;
                }
                if (!event.repeat && ctrl &&
                    vk == 0x4d /* VK_M: readable/classic map */) {
                    settings.map_style =
                        settings.map_style == 1 ? 0 : 1;
                    printf("simlife_port: map style %s "
                           "(Ctrl+M toggles)\n",
                           settings.map_style == 1 ? "classic"
                                                   : "readable");
                    continue;
                }
                if (ctrl && (vk == 0xbb /* VK_OEM_PLUS */ ||
                             vk == 0x6b /* VK_ADD */ ||
                             vk == 0xbd /* VK_OEM_MINUS */ ||
                             vk == 0x6d /* VK_SUBTRACT */)) {
                    const int step =
                        (vk == 0xbb || vk == 0x6b) ? 10 : -10;
                    int vol = settings.volume_percent + step;
                    if (vol < 0) vol = 0;
                    if (vol > 100) vol = 100;
                    settings.volume_percent = vol;
                    MainLoop_sound_set_master_gain_q8(
                        &main_loop,
                        player_settings_volume_gain_q8(vol));
                    printf("simlife_port: volume %d%%\n", vol);
                    continue;
                }
            }
            if ((event.type == PlatformEventType_MouseMove ||
                 event.type == PlatformEventType_MouseDown ||
                 event.type == PlatformEventType_MouseUp ||
                 event.type == PlatformEventType_MouseDoubleClick) &&
                window_w > 0 && window_h > 0 &&
                (window_w != framebuffer.width ||
                 window_h != framebuffer.height)) {
                /* Letterbox mapping (item 6; floor division as
                 * sweep 3: truncating division mapped off-window
                 * negative coords onto framebuffer edge 0, and
                 * clicks in the letterbox bars now map outside
                 * the surface instead of onto stretched edge
                 * objects). */
                const PlatformLetterbox box = platform_letterbox(
                    window_w, window_h, framebuffer.width,
                    framebuffer.height);
                event.x = platform_letterbox_map_coord(
                    event.x, box.x, box.w, framebuffer.width);
                event.y = platform_letterbox_map_coord(
                    event.y, box.y, box.h, framebuffer.height);
            }
            /* Overlay precedence: modal > rename > help >
             * picker > splash > species popup.  Picker/splash/
             * popup never swallow a modal. */
            const bool overlay_blocked =
                MainLoop_modal_open(&main_loop) ||
                MainLoop_rename_active(&main_loop) ||
                MainLoop_help_open(&main_loop);
            if (g_picker_mode && !overlay_blocked &&
                event.type == PlatformEventType_MouseDown &&
                event.button == 1) {
                picker_click(&run_ctx, event.x, event.y);
                continue;
            }
            if (g_picker_mode && !overlay_blocked &&
                event.type == PlatformEventType_KeyDown) {
                picker_key(&run_ctx,
                           translate_event(&event,
                                           options->backend).vk);
                continue;
            }
            if (g_picker_mode && !overlay_blocked &&
                event.type == PlatformEventType_Char) {
                picker_char(&run_ctx,
                            translate_event(&event,
                                            options->backend)
                                .w_param);
                continue;
            }
            if (g_picker_mode && !overlay_blocked &&
                event.type != PlatformEventType_Timer &&
                event.type != PlatformEventType_Resize &&
                event.type != PlatformEventType_Quit)
                continue; /* picker owns other input */
            if (splash_open && !overlay_blocked && !g_picker_mode &&
                (event.type == PlatformEventType_MouseDown ||
                 event.type == PlatformEventType_KeyDown)) {
                splash_open = false;
                continue;
            }
            if (main_loop.species_popup_open && !overlay_blocked &&
                !g_picker_mode && !splash_open &&
                event.type == PlatformEventType_MouseDown &&
                event.button == 1) {
                const bool plant_mode =
                    main_loop.panel.bio.plant_mode;
                const size_t n = have_world
                    ? (plant_mode ? world.plant_records.size
                                  : world.animal_records.size)
                    : 0;
                const int drawn = n > 16 ? 16 : (int)n;
                const int scroll =
                    main_loop.panel.strip_scroll[plant_mode ? 1 : 0];
                const int row = (event.y - 64) / 16;
                if (event.x >= 375 && event.x < 555 && row >= 0 &&
                    row < drawn && scroll + row < (int)n)
                    main_loop.panel.bio.species_index =
                        scroll + row;
                main_loop.species_popup_open = false;
                continue;
            }
            /* Hunt 4: feed modifier/cursor state the input
             * handler reads (shim_modifier_keys/GetCursorPos);
             * previously only tests injected it, so Shift/Ctrl
             * paths were unreachable and Space/Insert acted at
             * (0,0). */
            /* Hunt 3: only key/char/mouse events carry modifiers.
             * Timer/Resize/Quit events have modifiers == 0 and
             * feeding those cleared Shift/Ctrl/Alt every frame. */
            if (platform_event_carries_modifiers(event.type)) {
                shim_set_key_state(kVkShift,
                                   (event.modifiers & kModShift) != 0);
                shim_set_key_state(kVkControl,
                                   (event.modifiers & kModControl) != 0);
                shim_set_key_state(kVkMenu,
                                   (event.modifiers & kModAlt) != 0);
                shim_set_key_toggle(
                    kVkCapital, (event.modifiers & kModCapsLock) != 0);
            }
            if (event.type == PlatformEventType_MouseMove ||
                event.type == PlatformEventType_MouseDown ||
                event.type == PlatformEventType_MouseUp ||
                event.type == PlatformEventType_MouseDoubleClick)
                Win16_SetCursorPos(event.x, event.y);
            /* Session 18: menu hit geometry must use the same
             * font MenuUi_draw resolves (Gaia small, else big,
             * else fallback metrics). */
            /* Sweep 3: right-button down cancels an engaged
             * menu, then dispatch below toggles help mode
             * (MAINWNDPROC WM_RBUTTONDOWN).  Pre-fix both menu
             * and help mode stayed active together, so the
             * next menu activation became a help command.
             * Modal/rename/help own the click instead, so
             * only cancel when none of them is up. */
            if (event.type == PlatformEventType_MouseDown &&
                event.button == 3 &&
                MainLoop_menu_engaged(&main_loop) &&
                !MainLoop_modal_open(&main_loop) &&
                !MainLoop_rename_active(&main_loop) &&
                !MainLoop_help_open(&main_loop))
                MainLoop_close_menu(&main_loop);
            /* Sweep 3: DoubleClick is a press (drag after it
             * was dead) and FocusLost releases (the up may
             * never arrive; drag-paint stuck on). */
            mouse_left_down =
                platform_left_down_after(&event, mouse_left_down);
            g_carrot_left_down = mouse_left_down;
            if (event.type == PlatformEventType_MouseMove ||
                event.type == PlatformEventType_MouseDown ||
                event.type == PlatformEventType_MouseUp ||
                event.type == PlatformEventType_MouseDoubleClick) {
                g_carrot_mouse_x = event.x;
                g_carrot_mouse_y = event.y;
                if (event.button == 3) {
                    if (event.type ==
                            PlatformEventType_MouseDown ||
                        event.type ==
                            PlatformEventType_MouseDoubleClick)
                        g_carrot_right_down = true;
                    else if (event.type ==
                             PlatformEventType_MouseUp)
                        g_carrot_right_down = false;
                }
            }
            if (event.type == PlatformEventType_FocusLost ||
                event.type == PlatformEventType_Minimized)
                g_carrot_right_down = false;
            if (event.type == PlatformEventType_Quit) {
                if (have_world && !headless &&
                    MainLoop_modal_open(&main_loop)) {
                    /* Close during a modal: ignore, do not quit
                     * past the save prompt. */
                } else if (have_world && !headless) {
                    MainLoop_show_save_prompt(
                        &main_loop,
                        MainModalPending_SavePromptQuit);
                } else {
                    quit = true;
                }
            } else if (event.type == PlatformEventType_Minimized ||
                       event.type == PlatformEventType_FocusLost) {
                if (event.type == PlatformEventType_Minimized &&
                    !g_iconic) {
                    g_iconic = true;
                    g_helix_frame = 0;
                    g_helix_next_ms = 0;
                    if (platform && g_helix_loaded > 0)
                        Platform_set_window_icon(
                            platform, g_helix_rgba[0]);
                }
                MainLoop_set_app_active(&main_loop, false);
                MainLoop_sound_deactivate(&main_loop);
                Platform_set_timer(platform, 340);
                /* Hunt 3: key-ups released while unfocused never
                 * arrive; clear held-key state so modifiers/keys
                 * do not stick.  CapsLock toggle persists. */
                for (int vk = 0; vk < 256; ++vk)
                    shim_set_key_state(vk, false);
                /* Sweep 3: held-button / menu-loop states also
                 * do not survive focus loss (menu engagement,
                 * lab drag, census popup, held object). */
                MainLoop_cancel_input_transients(&main_loop);
                main_loop.species_popup_open = false;
                GameInputHandler_release_held(&input_handler);
            } else if (event.type == PlatformEventType_Restored ||
                       event.type == PlatformEventType_FocusGained) {
                if (event.type == PlatformEventType_Restored &&
                    g_iconic) {
                    g_iconic = false;
                    if (platform && g_icon_loaded)
                        Platform_set_window_icon(platform,
                                                 g_icon_rgba);
                }
                MainLoop_set_app_active(&main_loop, true);
                MainLoop_sound_activate(&main_loop);
                Platform_set_timer(platform, 34);
                /* Next key/mouse event re-feeds modifier state. */
            } else if (event.type == PlatformEventType_Timer) {
                saw_timer = true;
                /* HELIX cycle while iconic (340 ms timer). */
                if (g_iconic && platform && g_helix_loaded > 1) {
                    const uint64_t now = Platform_now_ms(platform);
                    if (now >= g_helix_next_ms) {
                        g_helix_frame =
                            (g_helix_frame + 1) % g_helix_loaded;
                        Platform_set_window_icon(
                            platform,
                            g_helix_rgba[g_helix_frame]);
                        g_helix_next_ms = now + 340;
                    }
                }
            } else if (MainLoop_modal_open(&main_loop) &&
                       event.type == PlatformEventType_KeyDown) {
                /* Hunt 4: modal owns the keyboard too.  Hunt 7:
                 * Tab/arrows cycle buttons, Enter/Space activate,
                 * Esc cancels.  Sweep 3: Shift+Tab backward. */
                const PlatformTranslatedInput tr =
                    translate_event(&event, options->backend);
                MainLoop_on_modal_key_ex(
                    &main_loop, tr.vk,
                    (event.modifiers & kModShift) != 0);
            } else if (MainLoop_modal_open(&main_loop) &&
                       event.button == 1 &&
                       (event.type == PlatformEventType_MouseDown ||
                        event.type ==
                            PlatformEventType_MouseDoubleClick)) {
                /* Session 15: modal box owns mouse input;
                 * surface coords hit-test its buttons.  Sweep
                 * 3: left button only -- a right/middle click
                 * on a button previously dismissed the modal. */
                MainLoop_on_modal_click(&main_loop, event.x, event.y,
                                        framebuffer.width,
                                        framebuffer.height);
            } else if (MainLoop_modal_open(&main_loop)) {
                /* Session 19 hunt 3 + sweep 3: modal owns
                 * everything else too (Char, move/up,
                 * right/middle buttons, KeyUp).  Pre-fix a
                 * Char behind a modal reached rename /
                 * accelerators / the cheat ring, mouse-move/up
                 * reached census hover and lab drag-paint, a
                 * right click dismissed the box, and KeyUp
                 * dispatched to the game (DialogBox disables
                 * the owner).  Button/key state was already
                 * tracked above; clear the released key so it
                 * cannot stick in the shim registry. */
                if (event.type == PlatformEventType_KeyUp)
                    shim_set_key_state(
                        translate_event(&event, options->backend).vk,
                        false);
            } else if (MainLoop_rename_active(&main_loop) &&
                       event.type == PlatformEventType_KeyDown) {
                /* Sweep 3: rename dialog owns KeyDown (action
                 * arrives as Char below); accelerators, menu
                 * mnemonics and cheat letters must not fire
                 * behind it. */
                MainLoop_on_rename_key(
                    &main_loop,
                    translate_event(&event, options->backend).vk);
            } else if (MainLoop_rename_active(&main_loop) &&
                       event.type != PlatformEventType_Char) {
                /* Rename owns the mouse too (modal dialog):
                 * clicks must not reach menu/panel/game. */
                if (event.type == PlatformEventType_KeyUp)
                    shim_set_key_state(
                        translate_event(&event, options->backend).vk,
                        false);
            } else if (MainLoop_help_text_open(&main_loop) &&
                       (event.type == PlatformEventType_KeyDown ||
                        event.type == PlatformEventType_MouseDown)) {
                /* _DoHelpText popup: dismiss on next press. */
                MainLoop_dismiss_help_text(&main_loop);
            } else if (MainLoop_help_open(&main_loop) &&
                       event.type == PlatformEventType_KeyDown &&
                       MainLoop_on_help_key(
                           &main_loop,
                           translate_event(&event, options->backend)
                               .vk)) {
                /* Sweep 3: help viewer owns the keyboard
                 * (Esc/arrows/PgUp/PgDn/Home/End/Space; other
                 * keys swallowed, no cheat/accelerator behind
                 * it).  Routed before the menu so Alt+mnemonic
                 * does not open the menu over the viewer. */
            } else if (MainLoop_help_open(&main_loop) &&
                       !MainLoop_rename_active(&main_loop) &&
                       event.type != PlatformEventType_KeyUp) {
                /* Help viewer owns Char/mouse too; click follows
                 * hotspots.  KeyUp falls through. */
                if (event.type == PlatformEventType_MouseDown &&
                    event.button == 1)
                    MainLoop_on_help_click(
                        &main_loop, event.x, event.y,
                        ResolvedFont_ok(&menu_font) ? &menu_font
                                                    : NULL);
            } else if (settings_panel.open &&
                       event.type == PlatformEventType_KeyDown) {
                /* Session 34: Settings owns the keyboard while
                 * open (modal/rename/help branches above keep
                 * precedence if one is raised over it). */
                const PlatformTranslatedInput tr =
                    translate_event(&event, options->backend);
                main_apply_settings_action(
                    platform, &main_loop, &settings,
                    settings_panel_key(
                        &settings_panel, &settings, tr.vk,
                        (event.modifiers & kModShift) != 0),
                    &last_window_w, &last_window_h);
            } else if (settings_panel.open &&
                       event.type == PlatformEventType_MouseDown &&
                       event.button == 1) {
                main_apply_settings_action(
                    platform, &main_loop, &settings,
                    settings_panel_click(&settings_panel, &settings,
                                         event.x, event.y),
                    &last_window_w, &last_window_h);
            } else if (settings_panel.open &&
                       event.type != PlatformEventType_Timer &&
                       event.type != PlatformEventType_Resize &&
                       event.type != PlatformEventType_Quit &&
                       event.type != PlatformEventType_Minimized &&
                       event.type != PlatformEventType_Restored &&
                       event.type != PlatformEventType_FocusLost &&
                       event.type != PlatformEventType_FocusGained) {
                /* Settings owns Char/move/up/right-button and
                 * KeyUp too: nothing reaches the game behind
                 * it.  (Session 47: the KeyUp exclusion that
                 * used to be in the condition above made the
                 * clear below dead code and dispatched KeyUp
                 * to the game; clearing here also unsticks a
                 * key pressed before Settings opened.) */
                if (event.type == PlatformEventType_KeyUp)
                    shim_set_key_state(
                        translate_event(&event, options->backend).vk,
                        false);
            } else if (event.type == PlatformEventType_MouseDown &&
                       event.button == 2 &&
                       MainLoop_menu_engaged(&main_loop)) {
                /* Sweep 3: middle-click cancels an engaged
                 * menu (menu modal loop owns the mouse);
                 * pre-fix it fell through and left the menu
                 * engaged.  Right-click cancels too, below,
                 * then toggles help mode as MAINWNDPROC does. */
                MainLoop_close_menu(&main_loop);
            } else if (event.type == PlatformEventType_KeyDown &&
                       !MainLoop_menu_engaged(&main_loop) &&
                       MainLoop_on_panel_key(
                           &main_loop,
                           translate_event(&event, options->backend)
                               .vk)) {
                /* Esc closes panel/dialog (cancel semantics). */
            } else if (event.type == PlatformEventType_KeyDown &&
                       MainLoop_on_menu_key(
                           &main_loop,
                           translate_event(&event, options->backend)
                               .vk,
                           (event.modifiers & kModAlt) != 0,
                           (event.modifiers & kModControl) != 0,
                           (event.modifiers & kModShift) != 0)) {
                /* Session 18: menu modal loop (Alt/F10/mnemonics/
                 * arrows/Enter/Esc) before accelerators and game
                 * keys, as in the Win16 message loop.  Alt+letter
                 * no longer falls into the cheat ring. */
                shim_set_key_state(
                    translate_event(&event, options->backend).vk,
                    true);
                if (input_quit) quit = true;
            } else if (event.type == PlatformEventType_Char &&
                       MainLoop_menu_engaged(&main_loop)) {
                /* Menu loop swallows character input. */
            } else if ((event.type ==
                            PlatformEventType_MouseDown ||
                        event.type ==
                            PlatformEventType_MouseDoubleClick) &&
                       event.button == 1 &&
                       MainLoop_on_value_popup_click(
                           &main_loop, event.x, event.y)) {
                /* Session 45: an open value popup owns the
                 * press wherever it lands (pick or cancel);
                 * routing only through panel-object hit-tests
                 * let picks over non-object areas fall through
                 * to the map tool and left the popup stuck. */
            } else if ((event.type == PlatformEventType_MouseMove ||
                        event.type == PlatformEventType_MouseDown ||
                        event.type == PlatformEventType_MouseUp ||
                        event.type ==
                            PlatformEventType_MouseDoubleClick) &&
                       event.button <= 1 &&
                       MainLoop_on_menu_mouse(
                           &main_loop,
                           ResolvedFont_ok(&menu_font) ? &menu_font
                                                       : NULL,
                           event.type == PlatformEventType_MouseMove
                               ? 0
                           : event.type == PlatformEventType_MouseUp
                               ? 2
                               : 1,
                           event.x, event.y, framebuffer.width,
                           framebuffer.height)) {
                /* Session 18: hover reveals the bar, click opens
                 * / activates / cancels (swallowed). */
                if (input_quit) quit = true;
            } else if (event.type == PlatformEventType_Char &&
                       MainLoop_on_char(
                           &main_loop,
                           translate_event(&event, options->backend)
                               .w_param)) {
                /* Session 18: SpeciesLab rename text entry. */
            } else if (event.type == PlatformEventType_MouseMove &&
                       MainLoop_on_mouse_move(&main_loop, event.x,
                                              event.y)) {
                /* Session 18: census popup hover. */
            } else if (event.type == PlatformEventType_MouseUp &&
                       event.button == 1 &&
                       MainLoop_on_census_release(&main_loop, event.x,
                                                  event.y)) {
                /* Census popup press-hold-release completion. */
            } else if (main_loop.edit_mode && have_world &&
                       MainLoop_active_panel(&main_loop) ==
                           MainPanel_None &&
                       mouse_left_down &&
                       (event.type == PlatformEventType_MouseDown ||
                        event.type == PlatformEventType_MouseMove) &&
                       (main_is_paint_tool(
                            world.state.gBioEditTool) ||
                        (world.state.gBioEditTool == 1 &&
                         (world.state.gLifeOpsTool == 1 ||
                          world.state.gLifeOpsTool == 3 ||
                          world.state.gLifeOpsTool == 4 ||
                          world.state.gLifeOpsTool == 10 ||
                          world.state.gLifeOpsTool == 11))) &&
                       main_edit_paint_target(
                           have_wingalf_ui
                               ? WingalfWindows_find(
                                     &wingalf_windows, 0)
                               : NULL,
                           event.x, event.y,
                           input_handler.edit_view.view_cell_x,
                           input_handler.edit_view.view_cell_y,
                           &paint_cx, &paint_cy, &paint_surface)) {
                /* Drag painting on the drawn edit tiles
                 * (session 49; main_edit_paint_target).
                 * _AutoScrollTest 8:0x72c8: at the viewport
                 * edge with gAutoscrollOn, scroll one cell
                 * toward the edge.  Non-paint tools (bio-select
                 * inspect, no tool) fall through to the shim
                 * object path instead of applying here. */
                if (world.state.gAutoscrollOn != 0) {
                    if (event.x < paint_surface.left + 8)
                        hook_edit_scroll(&run_ctx, -1, 0);
                    else if (event.x > paint_surface.right - 8)
                        hook_edit_scroll(&run_ctx, 1, 0);
                    if (event.y < paint_surface.top + 8)
                        hook_edit_scroll(&run_ctx, 0, -1);
                    else if (event.y > paint_surface.bottom - 8)
                        hook_edit_scroll(&run_ctx, 0, 1);
                }
                if (paint_cx >= 0 && paint_cy >= 0 &&
                    paint_cx < world.cols &&
                    paint_cy < world.rows) {
                    if (world.state.gBioEditTool == 1) {
                        /* LifeOps drag: Populate paints,
                         * Variables/Phenotype hover,
                         * Move/Clone track dest cell. */
                        if (g_lifeops_drag.active &&
                            event.type ==
                                PlatformEventType_MouseMove) {
                            g_lifeops_drag.cur_cx = paint_cx;
                            g_lifeops_drag.cur_cy = paint_cy;
                        } else {
                            hook_inspect_cell(
                                &run_ctx, paint_cx, paint_cy,
                                paint_cy * world.cols + paint_cx);
                        }
                    } else {
                        hook_apply_tool(&run_ctx,
                                        world.state.gBioEditTool,
                                        paint_cx, paint_cy,
                                        paint_cy * world.cols +
                                            paint_cx);
                    }
                }
            } else if (event.type == PlatformEventType_MouseUp &&
                       event.button == 1 &&
                       main_lifeops_release(&run_ctx)) {
                /* LifeOps Move/Clone drop. */
            } else if ((event.type == PlatformEventType_MouseMove ||
                        event.type == PlatformEventType_MouseDown ||
                        event.type == PlatformEventType_MouseUp) &&
                       event.button <= 1 &&
                       MainLoop_on_panel_drag(&main_loop, event.x,
                                              event.y,
                                              mouse_left_down)) {
                /* Session 18: SpeciesLab drag-paint stroke. */
            } else if ((event.type == PlatformEventType_KeyDown ||
                        event.type == PlatformEventType_Char) &&
                       MainLoop_translate_accelerator(
                           &main_loop,
                           translate_event(&event, options->backend)
                               .message,
                           translate_event(&event, options->backend)
                               .w_param)) {
                /* Session 18: TranslateAccelerator before game
                 * dispatch (Ctrl+N/L/S/Q, Shift+speed, ...). */
                if (event.type == PlatformEventType_KeyDown)
                    shim_set_key_state(
                        translate_event(&event, options->backend).vk,
                        true);
                if (input_quit) quit = true;
            } else {
                /* Session 25: shim/input hit rects are in WINGALF
                 * authoring coords below the menu bar. */
                PlatformEvent shim_event = event;
                if (shim_event.type == PlatformEventType_MouseMove ||
                    shim_event.type == PlatformEventType_MouseDown ||
                    shim_event.type == PlatformEventType_MouseUp ||
                    shim_event.type ==
                        PlatformEventType_MouseDoubleClick)
                    shim_event.y -= kMenuH;
                const PlatformTranslatedInput translated =
                    translate_event(&shim_event, options->backend);
                if (translated.message != 0) {
                    Win16Msg msg;
                    Win16Msg_init(&msg);
                    msg.message = (Word)translated.message;
                    msg.w_param = (Word)translated.w_param;
                    msg.l_param = (Win16_Long)translated.l_param;
                    if (event.type == PlatformEventType_KeyDown ||
                        event.type == PlatformEventType_KeyUp)
                        shim_set_key_state(
                            translated.vk,
                            event.type == PlatformEventType_KeyDown);
                    shim_dispatch_input(&msg);
                    if (event.type == PlatformEventType_KeyDown &&
                        translated.vk >= kVkLeft &&
                        translated.vk <= kVkDown) {
                        /* Hunt 7: _DoKeyDown arrows SetCursorPos;
                         * warp the visible cursor to the shim
                         * position (scaled to the window) or
                         * keyboard traversal is invisible. */
                        Win16Point cpos = {0, 0};
                        Win16_GetCursorPos(&cpos);
                        int wx = cpos.x, wy = cpos.y;
                        if (framebuffer.width > 0 &&
                            framebuffer.height > 0) {
                            const PlatformLetterbox box =
                                platform_letterbox(
                                    window_w, window_h,
                                    framebuffer.width,
                                    framebuffer.height);
                            wx = platform_letterbox_unmap_coord(
                                cpos.x, box.x, box.w,
                                framebuffer.width);
                            wy = platform_letterbox_unmap_coord(
                                cpos.y + kMenuH, box.y, box.h,
                                framebuffer.height);
                        }
                        Platform_warp_cursor(platform, wx, wy);
                        /* Sweep 3: keyboard cursor movement
                         * also drives census-popup hover, so
                         * arrows+Space can choose a popup item
                         * with the highlight following (mouse
                         * move was the only hover producer). */
                        MainLoop_on_mouse_move(&main_loop, cpos.x,
                                               cpos.y);
                    }
                    if (input_quit) quit = true;
                }
            }
        }
        if (quit) break;
        /* Timer frames own ticking (original _Dawdle pacing).
         * Headless/frame-limited runs draw every iteration as
         * before, so checksums/frame counts are unchanged. */
        const bool timer_frame =
            headless || frame_limit != 0 || saw_timer;
        bool input_draw = false;
        if (!timer_frame) {
            if (saw_input) pending_input_draw = true;
            const uint64_t now_ms = steady_now_ms();
            if (pending_input_draw &&
                now_ms - last_input_draw_ms >= 8) {
                input_draw = true;
                pending_input_draw = false;
                last_input_draw_ms = now_ms;
            } else {
                /* Sleep instead of spinning between events;
                 * 1 ms keeps event->draw latency ~1 ms + draw. */
                sleep_ms(1);
                continue;
            }
        } else {
            pending_input_draw = false;
        }
        (void)input_draw;

        if (timer_frame)
            MainLoop_hold_repeat_tick(&main_loop, mouse_left_down);
        main_edit_follow(&run_ctx);
        if (!have_world)
            make_synthetic_grid(cols, rows,
                                seed + (uint32_t)frames_done,
                                &synthetic);
        DrawOptions_clear_overrides(&draw_ctx.options);
        main_feed_panel_overrides(&draw_ctx, &main_loop, &world,
                                  have_world);
        main_draw_chrome(&framebuffer, &draw_ctx, &wingalf_windows,
                         have_wingalf_ui, &world, have_world,
                         &main_loop, &tile_set);
        if (have_world) {
            /* Real _DrawTheMap path (session 5): pres = cellHi1
             * confirmed session 6 (notes/pres_hypothesis.md). */
            MapLayersView view;
            MapLayersView_init(&view);
            const SlBytes *layer;
            layer = World_layer_const(&world, kCellLo);
            view.cell_lo = layer->data;
            view.cell_lo_size = layer->size;
            layer = World_layer_const(&world, kCellHi1);
            view.pres = layer->data;
            view.pres_size = layer->size;
            layer = World_layer_const(&world, kPlantCell);
            view.plant_cell = layer->data;
            view.plant_cell_size = layer->size;
            layer = World_layer_const(&world, kAnimalCell);
            view.animal_cell = layer->data;
            view.animal_cell_size = layer->size;
            layer = World_layer_const(&world, kTrailCell);
            view.trail_cell = layer->data;
            view.trail_cell_size = layer->size;
            for (size_t i = 0; i < world.animal_records.size &&
                               i < 32;
                 ++i)
                view.animal_species[i] = species_map_color(
                    true, world.animal_records.data[i].color,
                    world.animal_records.data[i].color_pair, true);
            for (size_t i = 0; i < world.plant_records.size &&
                               i < 32;
                 ++i)
                view.plant_species[i] = species_map_color(
                    true, world.plant_records.data[i].color,
                    world.plant_records.data[i].color_pair, true);
            MapModes modes;
            MapModes_init(&modes);
            const SimState *st = &world.state;
            modes.hill_on = st->gMapHillOn;
            modes.h2o_on = st->gMapH20On;
            modes.rock_on = st->gMapRockOn;
            modes.poison_on = st->gMapPoisonOn;
            modes.mutagen_on = st->gMapMutagenOn;
            modes.bio_on = st->gMapBioOn;
            modes.food_on = st->gMapFoodOn;
            modes.temp_on = st->gMapTempOn;
            modes.moist_on = st->gMapMoistOn;
            modes.soil_on = st->gMapSoilOn;
            modes.krill_on = st->gMapKrillOn;
            modes.trail_on = st->gMapTrailOn;
            modes.fire_in_progress = st->gFireInProgress;
            modes.plague_in_progress = st->gPlagueInProgress;
            modes.year_rain_factor = st->gYearRainFactor;
            modes.year_temp_factor = st->gYearTempFactor;
            /* Sweep 5: _gColsExp = log2(cols) feeds the climate
             * quadrant stride in get_map_cell_values.  It was left
             * at the MapModes_init default (6 = 64 cols), so the
             * 128-column worlds (SALMONRU/SOCIALLE) read climate
             * quadrants from the wrong rows whenever a climate
             * layer was on.  BREMSBIZ (64 cols) is unchanged. */
            modes.cols_exp = 0;
            while ((1 << (modes.cols_exp + 1)) <= world.cols)
                ++modes.cols_exp;
            const int zoom =
                map_zoom_for_world_size(st->gWorldSize);
            /* Plague pre-pass input (sweep 2). */
            {
                static uint8_t *plague_cells;
                static size_t plague_cap;
                size_t cells = (size_t)world.cols *
                               (size_t)world.rows;
                if (cells > plague_cap) {
                    free(plague_cells);
                    plague_cells = (uint8_t *)malloc(cells);
                    plague_cap = plague_cells ? cells : 0;
                }
                if (plague_cells) {
                    World_plague_cells(&world, plague_cells,
                                       cells);
                    view.plague_cells = plague_cells;
                    view.plague_cells_size = cells;
                }
            }
            if (settings.map_style == 1) {
                draw_the_map(&view, &modes, world.cols, world.rows,
                             zoom,
                             Framebuffer_pixels_mutable(&framebuffer) +
                                 kMapY * framebuffer.width + kMapX,
                             kMapW, kMapH, framebuffer.width, NULL);
            } else {
                /* Session 33 readable default (lifemap.h). */
                draw_the_map_readable(
                    &view, &modes, world.cols, world.rows, zoom,
                    Framebuffer_pixels_mutable(&framebuffer) +
                        kMapY * framebuffer.width + kMapX,
                    kMapW, kMapH, framebuffer.width);
            }
            /* Session 45: tall panels (Species Lab, Physics,
             * Genome) cover the legend row; drawing it anyway
             * left text fragments ("Settings", "gs") showing
             * beside the panel.  Suppress the legend when the
             * active panel's authored bottom (surface coords,
             * +menu height) reaches the legend row. */
            bool legend_covered = false;
            if (MainLoop_active_panel(&main_loop) !=
                MainPanel_None) {
                const WindowDef *panel_window =
                    WingalfWindows_find(
                        &wingalf_windows,
                        (int)MainPanel_window_kind(
                            MainLoop_active_panel(&main_loop)));
                if (panel_window &&
                    panel_window->rect[3] + kMenuH >
                        kMapY + kMapH + 8)
                    legend_covered = true;
                /* Session 56: the taller fallback World
                 * Design (with name row) also reaches the
                 * legend row; suppress instead of leaving
                 * text fragments beside the panel. */
                if (!panel_window &&
                    MainLoop_active_panel(&main_loop) ==
                        MainPanel_WorldDesign)
                    legend_covered = true;
            }
            if (!main_loop.edit_mode && !legend_covered)
                main_draw_map_legend(&framebuffer, &draw_ctx,
                                     settings.map_style == 1);
        } else {
            /* Session 35: no world -> welcome panel over a
             * blank map window, not the synthetic noise grid
             * (that read as a broken game to a new player).
             * The synthetic grid remains for render tests. */
            Framebuffer_fill_rect(&framebuffer, kMapX, kMapY,
                                  kMapW, kMapH, 8);
            /* Session 56: a panel (or the F9 Settings panel)
             * over the welcome panel left its edges/title
             * fragments showing around the panel; the panel
             * replaces it until closed. */
            if (MainLoop_active_panel(&main_loop) ==
                    MainPanel_None &&
                !settings_panel.open)
                main_draw_first_run_panel(&framebuffer,
                                          &draw_ctx);
        }
        if (MainLoop_active_panel(&main_loop) != MainPanel_None) {
            /* Session 10: panel overlay.  Only reachable when a
             * panel was opened (menu/--panel/click navigation),
             * so the default headless-smoke framebuffer and its
             * checksum are unchanged; with a panel open the
             * framebuffer checksum changes by design. */
            if (have_world)
                sync_panel_data(&main_loop, &world);
            main_apply_panel_layout(&main_loop, &wingalf_windows,
                                    framebuffer.width,
                                    framebuffer.height);
            /* Session 60: a panel opened from the edit
             * window (LifeOps Show Genes/Variables/
             * Phenotype) left the edit window's yellow
             * background object showing around the panel,
             * because draw_edit_window is skipped while a
             * panel is active.  Clear that area to the
             * surface grey first. */
            if (main_loop.edit_mode) {
                const WindowDef *edit_win_bg =
                    WingalfWindows_find(&wingalf_windows, 0);
                if (edit_win_bg)
                    Framebuffer_fill_rect(
                        &framebuffer, edit_win_bg->rect[0],
                        edit_win_bg->rect[1] + kMenuH - 6,
                        edit_win_bg->rect[2] - edit_win_bg->rect[0] + 1,
                        edit_win_bg->rect[3] - edit_win_bg->rect[1] + 7,
                        8);
            }
            PanelTileHook tile_hook;
            tile_hook.fn = TileSet_loaded(&tile_set)
                               ? tile_set_panel_hook : NULL;
            tile_hook.ctx = &tile_set;
            if (!MainLoop_draw_active_panel(&main_loop, &framebuffer,
                                            &draw_ctx, &tile_hook,
                                            NULL) &&
                !panel_draw_warned) {
                fprintf(stderr,
                        "simlife_port: panel %s has no window "
                        "definition (needs --data)\n",
                        MainPanel_name(
                            MainLoop_active_panel(&main_loop)));
                panel_draw_warned = true;
            }
        }
        /* Session 15: modal dialog/news over map+panel.  Only
         * when a modal was raised, so the default framebuffer
         * checksum is unchanged. */
        if (main_loop.edit_mode && have_world &&
            MainLoop_active_panel(&main_loop) == MainPanel_None) {
            /* Session 26: edit window with real edit tiles. */
            const WindowDef *edit_win = WingalfWindows_find(
                &wingalf_windows, 0);
            if (edit_win) {
                EditLayers layers;
                EditLayers_init(&layers);
                layers.cell_lo.data =
                    World_layer(&world, kCellLo)->data;
                layers.cell_lo.size =
                    World_layer(&world, kCellLo)->size;
                layers.pres.data =
                    World_layer(&world, kCellHi1)->data;
                layers.pres.size =
                    World_layer(&world, kCellHi1)->size;
                layers.animal_cell.data =
                    World_layer(&world, kAnimalCell)->data;
                layers.animal_cell.size =
                    World_layer(&world, kAnimalCell)->size;
                layers.plant_cell.data =
                    World_layer(&world, kPlantCell)->data;
                layers.plant_cell.size =
                    World_layer(&world, kPlantCell)->size;
                layers.cols = world.cols;
                layers.rows = world.rows;
                /* Session 60: _DrawEditTiles tile composite
                 * inputs (bools are the original int16
                 * globals; -1 = on). */
                {
                    const SimState *st = &world.state;
                    layers.tiles = &tile_set;
                    layers.hill_on = st->gHillEditOnBool;
                    layers.water_on = st->gWaterEditOnBool;
                    layers.bio_on = st->gBioSelectEditOnBool;
                    layers.rocks_on = st->gRocksEditOnBool;
                    layers.food_on = st->gFoodEditOnBool;
                    layers.mutagen_on = st->gMutagenEditOnBool;
                    layers.poison_on = st->gPoisonEditOnBool;
                    layers.temp_on = st->gTempEditOnBool;
                    layers.moist_on = st->gMoistEditOnBool;
                    layers.can_edit_soil = st->gCanEditSoil;
                    layers.tall_walls = st->gTallWalls;
                    layers.fire_in_progress = st->gFireInProgress;
                    layers.poacher_in_progress =
                        st->gPoacherInProgress;
                    layers.shifted_temp = world.weather.shifted_temp;
                    layers.shifted_rain = world.weather.shifted_rain;
                    layers.g_time = st->gTime;
                    layers.fire_seed = (uint32_t)st->gTime;
                    if (st->gPoacherInProgress != 0 &&
                        world.cols > 0 &&
                        st->gDozerCellnum >= 0 &&
                        st->gDozerCellnum <
                            world.cols * world.rows) {
                        layers.dozer_cell = st->gDozerCellnum;
                        layers.dozer_dir = st->gDozerDir;
                    }
                    if (main_loop.panel.hilite_valid &&
                        g_follow_cell_x >= 0 &&
                        g_follow_cell_y >= 0 &&
                        g_follow_cell_x < world.cols &&
                        g_follow_cell_y < world.rows) {
                        layers.hilite_cell =
                            g_follow_cell_y * world.cols +
                            g_follow_cell_x;
                        /* Blink phase from sim time (original
                         * uses wall-clock TickCount; labelled
                         * adaptation, same ~0.9s cadence at
                         * typical speeds is not claimed). */
                        layers.hilite_invert =
                            (st->gTime & 0x10) != 0;
                    }
                    for (size_t i = 0;
                         i < world.zoo_protos.size && i < 32; ++i)
                        layers.animal_active[i] =
                            world.zoo_protos.data[i].bytes[0x3e9] != 0;
                    for (size_t i = 0;
                         i < world.leaf_protos.size && i < 32; ++i)
                        layers.plant_active[i] =
                            world.leaf_protos.data[i].bytes[0x3e9] != 0;
                }
                DrawStats ds;
                DrawStats_init(&ds);
                PanelStats ps;
                PanelStats_init(&ps);
                draw_edit_window(&framebuffer, &draw_ctx, edit_win,
                                 edit_win->rect[0],
                                 edit_win->rect[1] + kMenuH,
                                 input_handler.edit_view.view_cell_x,
                                 input_handler.edit_view.view_cell_y,
                                 &layers, NULL, &ds, &ps, NULL);
                main_draw_edit_chrome(&framebuffer, &draw_ctx,
                                      edit_win);
                DrawStats_free(&ds);
                /* Session 60: LifeOps popup over the edit
                 * window (no panel is active to draw it). */
                if (main_loop.panel.lifeops_popup_pending &&
                    main_loop.panel.value_popup.open &&
                    !main_loop.panel.value_popup.finished) {
                    PanelStats pps;
                    PanelStats_init(&pps);
                    draw_census_menu_popup(
                        &framebuffer, &draw_ctx,
                        &main_loop.panel.value_popup,
                        main_loop.panel.value_popup.hover_choice,
                        &pps);
                }
            }
        } else if (have_world &&
                   MainLoop_active_panel(&main_loop) ==
                       MainPanel_None) {
            /* Red edit-viewport rectangle on Map of World
             * (oracle shot_dialog2). */
            const int vw = kMapW * 22 / (world.cols > 0 ? world.cols : 64);
            const int vh = kMapH * 18 / (world.rows > 0 ? world.rows : 32);
            const int vx = kMapX + (world.cols > 0
                ? input_handler.edit_view.view_cell_x * kMapW /
                      world.cols
                : 0);
            const int vy = kMapY + (world.rows > 0
                ? input_handler.edit_view.view_cell_y * kMapH /
                      world.rows
                : 0);
            draw_edit_viewport_rect(
                &framebuffer,
                RectI_make(vx, vy, vx + vw, vy + vh));
        }
        /* Session 37: partial data gets its explanation in the
         * window (before menu/settings/splash, which draw over
         * it).  Session 56: not while a panel is open -- the
         * banner covered the fallback World Design title and
         * Temp gauge (invisible but clickable); it returns
         * when the panel closes. */
        if (have_world && !have_wingalf_ui &&
            MainLoop_active_panel(&main_loop) == MainPanel_None)
            main_draw_partial_notice(&framebuffer, &draw_ctx,
                                     main_loop.edit_mode);
        if (main_loop.species_popup_open && have_world) {
            const bool plant_mode = main_loop.panel.bio.plant_mode;
            const SpeciesRecordVec *records =
                plant_mode ? &world.plant_records
                           : &world.animal_records;
            const int pop_rows = records->size > 16 ? 16
                                                : (int)records->size;
            const int pop_scroll =
                main_loop.panel.strip_scroll[plant_mode ? 1 : 0];
            Framebuffer_fill_rect(&framebuffer, 375, 62, 180,
                                  pop_rows * 16 + 4, 15);
            panel_outline_rect(
                &framebuffer,
                RectI_make(375, 62, 554, 62 + pop_rows * 16 + 3), 0, 1);
            for (int i = 0; i < pop_rows; ++i) {
                if (pop_scroll + i >= (int)records->size) break;
                if (pop_scroll + i ==
                    main_loop.panel.bio.species_index)
                    Framebuffer_fill_rect(&framebuffer, 376,
                                          64 + i * 16, 178, 15, 8);
                main_draw_text(
                    &framebuffer, &draw_ctx, 382, 65 + i * 16,
                    sl_string_cstr(&records->data[pop_scroll + i].name), 0,
                    pop_scroll + i == main_loop.panel.bio.species_index ? 8
                                                           : 15);
            }
        }
        if (main_loop.tutor.state.curr_msg != 0) {
            /* Tutor text from WINGALF type-10 record curr_msg
             * (was placeholder).  Fallback names the message. */
            char tline[512];
            SlConstByteSpan payload;
            bool have_text = false;
            if (WingalfArchive_find_payload(
                    &wingalf_archive,
                    (int)main_loop.tutor.state.curr_msg, 10, NULL,
                    &payload) &&
                payload.size > 0) {
                size_t n = payload.size < sizeof tline - 1
                               ? payload.size
                               : sizeof tline - 1;
                memcpy(tline, payload.data, n);
                tline[n] = '\0';
                for (size_t i = 0; i < n; ++i) {
                    const uint8_t ch = (uint8_t)tline[i];
                    if (ch == 0) { tline[i] = '\0'; break; }
                    if (ch < 32 && ch != '\n') tline[i] = ' ';
                    else if (ch >= 127) tline[i] = ' ';
                }
                have_text = tline[0] != '\0';
            }
            if (!have_text)
                snprintf(tline, sizeof tline, "%s",
                         first_run_tutor_fallback());
            /* Session 35: wrap first, then size the box to
             * the wrapped text (bottom fixed at 466, grows
             * upward).  The old fixed 3-line box silently
             * cut longer messages mid-sentence.  Wrap width
             * leaves margin for the proportional disc font;
             * the bitmap (when present) narrows it below. */
            int tutor_text_x = 72;
            const Picture *tutor_bitmap = NULL;
            if (main_loop.tutor.state.help_id_a > 0) {
                tutor_bitmap = DrawContext_picture(
                    &draw_ctx, main_loop.tutor.state.help_id_a);
                if (tutor_bitmap) tutor_text_x = 118;
            }
            const int tutor_max_chars = (567 - tutor_text_x) / 8;
            char tutor_lines[10][80];
            const int tutor_line_count = first_run_wrap(
                tline, tutor_max_chars, &tutor_lines[0][0], 10,
                (int)sizeof tutor_lines[0]);
            const int tutor_box_h =
                tutor_line_count * 15 + 14 > 52
                    ? tutor_line_count * 15 + 14
                    : 52;
            const int tutor_box_y = 466 - tutor_box_h;
            Framebuffer_fill_rect(&framebuffer, 60, tutor_box_y,
                                  520, tutor_box_h, 15);
            panel_outline_rect(
                &framebuffer,
                RectI_make(60, tutor_box_y, 579, 465), 0, 2);
            /* Session 28 item 4: tutor bitmap (help_id_a,
             * _win_DrawHelpWindow) at the box left. */
            if (tutor_bitmap) {
                blit_picture(
                    &framebuffer, tutor_bitmap, 66,
                    tutor_box_y + 4,
                    sl_optional_recti_some(RectI_make(
                        66, tutor_box_y + 4, 66 + 44,
                        tutor_box_y + 4 + 44)),
                    tutor_bitmap->byte3 == 13
                        ? sl_optional_u8_some(13)
                        : sl_optional_u8_none());
            }
            for (int line = 0; line < tutor_line_count; ++line)
                main_draw_text(&framebuffer, &draw_ctx,
                               tutor_text_x,
                               tutor_box_y + 6 + line * 15,
                               tutor_lines[line], 0, 15);
        }
        /* Session 25: menu bar always visible over chrome.
         * Session 36: drawn after the edit window, viewport
         * rectangle, species popup and tutor box -- the menu
         * modal loop is topmost of those, and drawing it
         * before them let edit tiles cover the Disasters
         * dropdown's bottom rows and the red viewport
         * rectangle strike through the Layers flyout's last
         * row.  Picker/modal/help/settings/splash still draw
         * after (they block menu input). */
        if (!MainLoop_draw_menu(&main_loop, &framebuffer, &draw_ctx)) {
            Framebuffer_fill_rect(&framebuffer, 0, 0, kSurfaceW,
                                  kMenuH, 15);
            Framebuffer_fill_rect(&framebuffer, 0, kMenuH - 1,
                                  kSurfaceW, 1, 0);
            /* Session 36: no menu bar without game data
             * (labels live in WINGALF); grey the titles so
             * they do not promise menus that cannot open. */
            main_draw_text(&framebuffer, &draw_ctx, 8, 2,
                           "File  Edit  Simulation  Speed  Windows  "
                           "Disasters",
                           8, 15);
        }
        if (g_picker_mode == 2 || g_picker_mode == 6 ||
            g_picker_mode == 7) {
            /* Editor dialogs (session 28 item 2), geometry
             * shared with picker_click: box 120,90 400x320,
             * filename 150,140, list/grid from y190,
             * checkboxes y300+, OK/Cancel y370. */
            Framebuffer_fill_rect(&framebuffer, 120, 90, 400, 320,
                                  7);
            panel_outline_rect(
                &framebuffer, RectI_make(120, 90, 519, 409), 0, 2);
            const char *title =
                g_picker_mode == 2   ? "Save As..."
                : g_picker_mode == 6 ? "Data Log"
                : g_species_action == MainBioLab_LoadOne
                    ? "Load Species"
                : g_species_action == MainBioLab_LoadSet
                    ? "Load Species Set"
                : g_species_action == MainBioLab_SaveSet
                    ? "Save Species Set"
                    : "Save Species";
            main_draw_caption(&framebuffer, &draw_ctx,
                              kPickerBoxX + 2, kPickerBoxY + 2,
                              kPickerBoxW - 4, title);
            main_draw_text(&framebuffer, &draw_ctx, 140, 126,
                           g_picker_mode == 6
                               ? main_table_or(&draw_ctx, 11001, 9,
                                               "Save Data Log "
                                               "File As:")
                               : "File Name:",
                           0, 7);
            Framebuffer_fill_rect(&framebuffer, 148, 138, 324, 22,
                                  15);
            panel_outline_rect(
                &framebuffer, RectI_make(148, 138, 471, 159), 0, 1);
            {
                char line[160];
                const char *buf = g_picker_mode == 2
                                      ? g_saveas_name
                                  : g_picker_mode == 6
                                      ? g_datalog_dlg.filename
                                      : g_species_name;
                snprintf(line, sizeof line, "%s_", buf);
                main_draw_text(&framebuffer, &draw_ctx, 154, 142,
                               line, 0, 15);
            }
            if (g_picker_mode == 6) {
                for (int col = 0; col < 4; ++col)
                    for (int row = 0; row < 4; ++row) {
                        const int id = 0x6d + col * 4 + row;
                        const bool on =
                            (g_datalog_dlg.options &
                             DumpLogDialog_checkbox_bit(id)) != 0;
                        main_draw_checkbox(
                            &framebuffer, &draw_ctx,
                            150 + col * 82, 190 + row * 24, on,
                            DumpLogDialog_checkbox_label(id));
                    }
                main_draw_checkbox(
                    &framebuffer, &draw_ctx, 150, 304,
                    (g_datalog_dlg.options & DUMP_OPT_APPEND) != 0,
                    "Append To Existing File");
                main_draw_button(&framebuffer, &draw_ctx, 360,
                                 296, 110, 20, "Select All");
                main_draw_button(&framebuffer, &draw_ctx, 360,
                                 322, 110, 20, "Unselect All");
                if (g_datalog_need_name)
                    main_draw_text(
                        &framebuffer, &draw_ctx, 150, 348,
                        "Please specify filename or Never Mind",
                        0, 7);
            } else {
                const int picker_rows = g_picker_mode == 2 ? 6 : 9;
                /* Listbox frame on the hit rows (y190, 16px
                 * pitch in picker_click); the row matching
                 * the filename editor is highlighted. */
                Framebuffer_fill_rect(&framebuffer, kPickerListX,
                                      kPickerListY, kPickerListW,
                                      picker_rows * kPickerRowH + 4, 15);
                panel_outline_rect(
                    &framebuffer,
                    RectI_make(kPickerListX, kPickerListY,
                               kPickerListX + kPickerListW - 1,
                               kPickerListY + picker_rows * kPickerRowH + 3),
                    0, 1);
                if (g_picker_count == 0)
                    main_draw_text(&framebuffer, &draw_ctx, 154,
                                   196, "(no files listed)", 0, 15);
                for (int i = 0; i < picker_rows &&
                                g_picker_scroll + i < g_picker_count;
                     ++i) {
                    const char *name =
                        g_picker_names[g_picker_scroll + i];
                    const char *editor =
                        g_picker_mode == 2 ? g_saveas_name
                                           : g_species_name;
                    const bool selected =
                        strcmp(name, editor) == 0;
                    if (selected)
                        Framebuffer_fill_rect(
                            &framebuffer, kPickerListX + 2,
                            190 + i * kPickerRowH, kPickerListW - 4,
                            kPickerRowH, 4);
                    main_draw_text(&framebuffer, &draw_ctx, 154,
                                   192 + i * 16, name,
                                   selected ? 15 : 0,
                                   selected ? 4 : 15);
                }
                if (g_picker_mode == 2) {
                    main_draw_checkbox(&framebuffer, &draw_ctx,
                                       150, 304, g_saveas_backup,
                                       "Make Backup?");
                    main_draw_checkbox(&framebuffer, &draw_ctx,
                                       150, 330, g_saveas_windows,
                                       "Windows Format?");
                }
            }
            main_draw_button(&framebuffer, &draw_ctx,
                             kPickerCancelX, kPickerBtnY,
                             kPickerCancelW, kPickerBtnH,
                             "Never Mind");
            main_draw_button(&framebuffer, &draw_ctx, kPickerOkX,
                             kPickerBtnY, kPickerOkW, kPickerBtnH,
                             g_picker_mode == 2 ? "OK"
                                                : "Make It So");
        } else if (g_picker_mode) {
            Framebuffer_fill_rect(&framebuffer, 170, 150, 300, 200,
                                  7);
            panel_outline_rect(
                &framebuffer, RectI_make(170, 150, 469, 349), 0, 2);
            char title_buf[560];
            const char *title = g_picker_mode == 1   ? "Open Game"
                                : g_picker_mode == 3 ? "About SimLife"
                                : g_picker_mode == 5
                                    ? title_buf
                                                     : "New Scenario";
            if (g_picker_mode == 5)
                /* _gFileIOStringPtrs ptr10 (session 30
                 * item 2); fallback keeps the target name. */
                snprintf(title_buf, sizeof title_buf, "%s %s?",
                         main_table_or(&draw_ctx, 14001, 10,
                                       "Overwrite"),
                         g_saveas_target);
            main_draw_caption(&framebuffer, &draw_ctx, 172, 152,
                              296, title);
            if (g_picker_mode == 3) {
                /* _AboutDialog: scrolling credits from type-4
                 * table 1700 (64 entries on disc).  Up/Down
                 * scrolls; without data the port credit lines
                 * below stay readable. */
                const OrigStrings *orig =
                    main_orig_strings(&draw_ctx);
                const int credits = OrigStrings_count(orig, 1700);
                if (credits > 0) {
                    g_picker_count = credits;
                    for (int i = 0; i < 7; ++i) {
                        const int idx = g_picker_scroll + i;
                        if (idx >= credits) break;
                        const char *line = OrigStrings_get(
                            orig, 1700, idx + 1);
                        if (line && line[0])
                            main_draw_text(&framebuffer, &draw_ctx,
                                           186, 192 + i * 16, line,
                                           0, 7);
                    }
                    main_draw_text(&framebuffer, &draw_ctx, 186,
                                   316, "Up/Down: scroll", 0, 7);
                } else {
                    main_draw_text(&framebuffer, &draw_ctx, 186,
                                   196,
                                   "SimLife (1992) Decompilation",
                                   0, 7);
                    main_draw_text(&framebuffer, &draw_ctx, 186,
                                   216,
                                   "Native Windows/Linux port (C17).",
                                   0, 7);
                    main_draw_text(&framebuffer, &draw_ctx, 186,
                                   236,
                                   "Bring your own SimLife data.",
                                   0, 7);
                }
                main_draw_button(&framebuffer, &draw_ctx,
                                 kPickerCloseX, kPickerCloseY,
                                 kPickerCloseW, kPickerCloseH,
                                 "Close");
            } else if (g_picker_mode == 5) {
                char line[560];
                snprintf(line, sizeof line, "%s already exists.",
                         g_saveas_target);
                main_draw_text(&framebuffer, &draw_ctx, 186, 196,
                               line, 0, 7);
                main_draw_button(&framebuffer, &draw_ctx,
                                 kPickerYesX, kPickerYesNoY,
                                 kPickerYesNoW, kPickerYesNoH,
                                 "Yes");
                main_draw_button(&framebuffer, &draw_ctx,
                                 kPickerNoX, kPickerYesNoY,
                                 kPickerYesNoW, kPickerYesNoH,
                                 "No");
            } else if (g_picker_count == 0) {
                main_draw_text(&framebuffer, &draw_ctx, 186, 196,
                               "No .LIF worlds found beside data.",
                               0, 7);
            } else {
                Framebuffer_fill_rect(&framebuffer, 180, 188, 280,
                                      148, 15);
                panel_outline_rect(
                    &framebuffer, RectI_make(180, 188, 459, 335),
                    0, 1);
                for (int i = 0; i < 9 &&
                                g_picker_scroll + i < g_picker_count;
                     ++i)
                    main_draw_text(
                        &framebuffer, &draw_ctx, 186, 192 + i * 16,
                        g_picker_names[g_picker_scroll + i], 0, 15);
                if (g_picker_count > 9)
                    main_draw_text(&framebuffer, &draw_ctx, 186,
                                   336, "Up/Down: scroll  Esc: cancel",
                                   0, 7);
            }
        }
        MainLoop_draw_modal_ex(&main_loop, &framebuffer, &draw_ctx);
        MainLoop_draw_help_ex(&main_loop, &framebuffer, &draw_ctx);
        MainLoop_draw_help_text(&main_loop, &framebuffer, &draw_ctx);
        main_draw_settings_panel(&framebuffer, &draw_ctx,
                                 &settings_panel, &settings);
        if (splash_open) {
            /* Session 26: original splash (oracle shot_startup):
             * title art pictures 7327+7328 stacked, centred on
             * the grey workspace; click/key dismisses. */
            Framebuffer_clear(&framebuffer, 8);
            const Picture *top =
                DrawContext_picture(&draw_ctx, 7327);
            const Picture *bot =
                DrawContext_picture(&draw_ctx, 7328);
            if (top && bot) {
                const int sx = (kSurfaceW - top->width) / 2;
                const int sy =
                    (kSurfaceH - top->height - bot->height) / 2;
                blit_picture(&framebuffer, top, sx, sy,
                             sl_optional_recti_none(),
                             sl_optional_u8_none());
                blit_picture(&framebuffer, bot, sx, sy + top->height,
                             sl_optional_recti_none(),
                             sl_optional_u8_none());
                panel_outline_rect(
                    &framebuffer,
                    RectI_make(sx - 1, sy - 1, sx + top->width,
                               sy + top->height + bot->height),
                    0, 1);
            } else {
                main_draw_text(&framebuffer, &draw_ctx, 280, 220,
                               "SimLife", 0, 8);
            }
            main_draw_text(&framebuffer, &draw_ctx, 250,
                           kSurfaceH - 28,
                           "Click to continue", 0, 8);
        }
        main_apply_cursor(platform,
                          input_handler.state.cursor_num,
                          shim_help_mode());
        if (!Platform_present(platform, &framebuffer) &&
            !present_warned) {
            /* Hunt 3: a transient present failure (minimized /
             * device-lost window) must not exit the game; keep
             * ticking and let quit/resize recover.  Log once. */
            fprintf(stderr,
                    "simlife_port: present failed "
                    "(backend '%s'); continuing\n",
                    Platform_backend_name(platform));
            present_warned = true;
        }
        if (!timer_frame) {
            /* Input-only draw: present already done above; no
             * tick/tutor/audio/hold-repeat/frame count, so the
             * sim cadence and headless semantics are untouched. */
            if (input_quit) quit = true;
            continue;
        }
        ++frames_done;
        /* Session 8: one 34 ms timer frame of menu/tutor/audio.
         * World ticking on the timer is windowed-only so the
         * headless-smoke path (render after --ticks) keeps its
         * session-7 checksums; windowed mode now ticks at the
         * _Dawdle pacing for the current speed/pause state. */
        run_ctx.sim_speed = input_handler.state.sim_speed;
        main_publish_census_open(&run_ctx);
        /* Sweep 3: elapsed is the timer period (34 active /
         * 340 inactive).  Passing a fixed 34 while the
         * unfocused platform timer ran at 340 slowed sim,
         * music, tutor and the disaster-dialog auto-dismiss
         * 10x while unfocused (session 17 warned of exactly
         * this when the inactive timer was wired). */
        if (run_ctx.have_world) have_world = true;
        MainLoop_on_timer_frame(
            &main_loop, (uint64_t)main_loop.timer_period_ms,
            !headless && have_world && !splash_open &&
                !g_picker_mode);
        main_readback_tile_bank(&run_ctx);
        main_consume_presentation(&run_ctx);
        if (input_quit) quit = true;
    }

    if (options->tutor || options->menu_commands.size != 0 ||
        options->panel_chosen ||
        !sl_string_empty(&options->song_path) ||
        !sl_string_empty(&options->audio_wav_path)) {
        const MainLoopStats *st = &main_loop.stats;
        printf("simlife_port: mainloop frames=%llu "
               "menu_events=%llu do_commands=%llu/%llu "
               "tutor_msgs=%llu last_tutor_msg=0x%x "
               "world_ticks=%llu audio_frames=%llu\n",
               (unsigned long long)st->frames,
               (unsigned long long)st->menu_events,
               (unsigned long long)st->do_commands_handled,
               (unsigned long long)st->do_commands,
               (unsigned long long)st->tutor_messages,
               (unsigned)st->last_tutor_msg,
               (unsigned long long)st->world_ticks,
               (unsigned long long)st->audio_frames_written);
    }
    if (main_loop.panel.opens != 0) {
        printf("simlife_port: panel=%s opens=%llu closes=%llu "
               "draws=%llu draw_failures=%llu clicks=%llu "
               "click_actions=%llu overlaid=%d\n",
               MainPanel_name(MainLoop_active_panel(&main_loop)),
               (unsigned long long)main_loop.panel.opens,
               (unsigned long long)main_loop.panel.closes,
               (unsigned long long)main_loop.panel.draws,
               (unsigned long long)main_loop.panel.draw_failures,
               (unsigned long long)main_loop.panel.clicks,
               (unsigned long long)main_loop.panel.click_actions,
               main_loop.panel.last_draw_stats.objects_overlaid);
    }
    if (main_loop.modal.shown != 0 ||
        main_loop.panel.lab_paints != 0 ||
        main_loop.panel.lab_picture_applies != 0) {
        printf("simlife_port: modal shown=%llu dismissed=%llu "
               "auto=%llu suppressed=%llu blocked_ticks=%llu "
               "blocked_inputs=%llu open=%d stop_depth=%d "
               "lab_paints=%llu lab_commits=%llu "
               "lab_picture_applies=%llu lab_gauge_saves=%llu\n",
               (unsigned long long)main_loop.modal.shown,
               (unsigned long long)main_loop.modal.dismissed,
               (unsigned long long)main_loop.modal.auto_dismissed,
               (unsigned long long)main_loop.modal.suppressed,
               (unsigned long long)main_loop.modal.blocked_ticks,
               (unsigned long long)main_loop.modal.blocked_inputs,
               MainLoop_modal_open(&main_loop) ? 1 : 0,
               main_loop.sim_stop_depth,
               (unsigned long long)main_loop.panel.lab_paints,
               (unsigned long long)main_loop.panel.lab_commits,
               (unsigned long long)
                   main_loop.panel.lab_picture_applies,
               (unsigned long long)main_loop.panel.lab_gauge_saves);
    }
    if (have_world) {
        printf("simlife_port: adoption tile_supplies=%llu "
               "readbacks=%llu readback_changes=%llu "
               "pres_dialogs=%llu news=%llu songs=%llu "
               "sounds=%llu census_updates=%llu coalesced=%llu "
               "data_log_opens=%llu closes=%llu notes=%llu "
               "legend=%llu\n",
               (unsigned long long)run_ctx.tile_supplies,
               (unsigned long long)run_ctx.tile_readbacks,
               (unsigned long long)run_ctx.tile_readback_changes,
               (unsigned long long)presentation.dialogs_shown,
               (unsigned long long)presentation.news_shown,
               (unsigned long long)presentation.songs_fired,
               (unsigned long long)presentation.sounds_fired,
               (unsigned long long)
                   presentation.census_updates_fired,
               (unsigned long long)presentation.coalesced,
               (unsigned long long)data_log.opens,
               (unsigned long long)data_log.closes,
               (unsigned long long)data_log.notes,
               (unsigned long long)data_log.legend_lines);
    }
    if (wav_sink != NULL) {
        if (!WavFileSink_close(wav_sink)) {
            fprintf(stderr, "simlife_port: %s\n",
                    WavFileSink_error(wav_sink)[0]
                        ? WavFileSink_error(wav_sink)
                        : "failed to write WAV");
            if (result == 0) result = 1;
        } else {
            printf("simlife_port: wrote %s (%zu audio frames)\n",
                   sl_string_cstr(&options->audio_wav_path),
                   WavFileSink_frames_written(wav_sink));
        }
    }

    printf("simlife_port: backend=%s frames=%ld checksum=%016llx\n",
           Platform_backend_name(platform), frames_done,
           (unsigned long long)Framebuffer_checksum(&framebuffer));

    if (!sl_string_empty(&options->dump_ppm_path)) {
        SlString ppm_error;
        sl_string_init(&ppm_error);
        if (!Framebuffer_write_ppm_err(
                &framebuffer, sl_string_cstr(&options->dump_ppm_path),
                &palette, &ppm_error)) {
            fprintf(stderr, "simlife_port: %s\n",
                    sl_string_cstr(&ppm_error));
            sl_string_free(&ppm_error);
            result = 1;
            goto cleanup;
        }
        sl_string_free(&ppm_error);
        printf("simlife_port: wrote %s (%dx%d PPM)\n",
               sl_string_cstr(&options->dump_ppm_path), framebuffer.width,
               framebuffer.height);
    }
    /* Hunt 5: no unconditional result = 0 here; it erased an
     * earlier WAV-write failure. */

cleanup:
    if (settings_active) {
        /* Session 32 write-back: remember windowed size,
         * fullscreen, volume and timbre.  Failure warns but
         * does not fail the run -- losing settings must never
         * look like losing the game. */
        if (windowed_backend && platform &&
            !Platform_is_fullscreen(platform) &&
            player_settings_window_size_usable(last_window_w,
                                               last_window_h)) {
            settings.window_width = last_window_w;
            settings.window_height = last_window_h;
        }
        if (windowed_backend && platform)
            settings.fullscreen = Platform_is_fullscreen(platform);
        /* Session 36: remember speed; if paused at exit,
         * remember the speed pause would resume to. */
        if (input_handler_ready) {
            const int speed = input_handler.state.sim_speed;
            const int saved = input_handler.state.saved_sim_speed;
            const int remember = speed != 0 ? speed : saved;
            if (remember >= 1 && remember <= 4)
                settings.game_speed = remember;
        }
        {
            SlString settings_error;
            sl_string_init(&settings_error);
            if (!player_settings_save(
                    &settings, sl_string_cstr(&settings_file),
                    &settings_error))
                fprintf(stderr,
                        "simlife_port: could not save player "
                        "settings: %s\n",
                        sl_string_cstr(&settings_error));
            sl_string_free(&settings_error);
        }
    }
    sl_string_free(&settings_file);
    if (main_loop_ready) main_consume_presentation(&run_ctx);
    if (data_log.open && !data_log_close(&data_log, &world) &&
        result == 0)
        result = 1;
    if (!sl_string_empty(&options->profile_path)) {
        /* Exit write-back (WINMAIN WriteProfileString x7;
         * sound keys here), only to the explicit path. */
        SoundMainConfig out_config = sound_config;
        const SimState *sim = have_world ? &world.state
                                         : &fallback_state;
        out_config.music_on = sim->gMusicOn != 0;
        out_config.animal_sound_on = sim->gAnimalSoundOn != 0;
        out_config.other_sound_on = sim->gSoundOn != 0;
        SlString text = sound_main_config_profile_text(&out_config);
        SlString profile_error;
        sl_string_init(&profile_error);
        if (!sl_write_file_atomic_err(
                sl_string_cstr(&options->profile_path),
                sl_string_cstr(&text),
                strlen(sl_string_cstr(&text)), &profile_error)) {
            fprintf(stderr, "simlife_port: %s\n",
                    sl_string_cstr(&profile_error));
            if (result == 0) result = 1;
        }
        sl_string_free(&profile_error);
        sl_string_free(&text);
    }
    DataLogState_free(&data_log);
    if (shim_handler_set) {
        ShimGameInputHandler shim_handler;
        shim_handler.fn = NULL;
        shim_handler.ctx = NULL;
        shim_set_game_input_handler(shim_handler);
    }
    if (input_handler_ready) GameInputHandler_free(&input_handler);
    if (main_loop_ready) MainLoop_free(&main_loop);
    TileSet_free(&tile_set);
    DrawContext_free(&draw_ctx);
    WingalfArchive_free(&wingalf_archive);
    WingalfWindows_free(&wingalf_windows);
    PcmSink_destroy(audio_sink);
    wingalf_records_free(&wingalf_records);
    sl_bytes_free(&synthetic);
    Framebuffer_free(&framebuffer);
    PlatformWindowConfig_free(&config);
    Platform_destroy(platform);
    World_free(&world);
    return result;
}

static int simlife_main(int argc, char **argv) {
    CliOptions options;
    int result;
    CliOptions_init(&options);
    if (!parse_options(argc, argv, &options)) {
        fprintf(stderr, "Try '%s --help'.\n", argv[0]);
        CliOptions_free(&options);
        return 2;
    }
    sl_parent_dir(argv[0], &options.exe_dir);
    if (sl_string_empty(&options.exe_dir))
        sl_string_assign(&options.exe_dir, ".");
#ifdef _WIN32
    {
        /* Beside-the-exe search needs the real module path. */
        __declspec(dllimport) unsigned long __stdcall
        GetModuleFileNameW(void *, wchar_t *, unsigned long);
        wchar_t wbuf[4096];
        unsigned long n =
            GetModuleFileNameW(NULL, wbuf, 4096);
        if (n > 0 && n < 4096) {
            SlString exe_path;
            sl_string_init(&exe_path);
            if (sl_wide_to_utf8(wbuf, &exe_path))
                sl_parent_dir(sl_string_cstr(&exe_path),
                              &options.exe_dir);
            sl_string_free(&exe_path);
        }
    }
#else
    {
        char exe_buf[4096];
        ssize_t n = readlink("/proc/self/exe", exe_buf,
                             sizeof exe_buf - 1);
        if (n > 0) {
            exe_buf[n] = 0;
            sl_parent_dir(exe_buf, &options.exe_dir);
        }
    }
#endif
    if (options.help) {
        print_help(argv[0]);
        CliOptions_free(&options);
        return 0;
    }
    result = run(&options);
    CliOptions_free(&options);
    return result;
}

#ifdef _WIN32
/* RC1: parse the wide command line and convert argv to UTF-8.
 * The ANSI argv (__argv / main's char**) is converted through the
 * system code page by the CRT, mangling non-ASCII --data/--save
 * paths before our UTF-8 file I/O ever sees them. */
/* windows.h is not included here: its _lread/_lwrite/_llseek
 * declarations collide with the Win16 shim API (win16_shim.h).
 * The three entry points needed are declared directly. */
#include <wchar.h>
__declspec(dllimport) wchar_t *__stdcall GetCommandLineW(void);
__declspec(dllimport) wchar_t **__stdcall CommandLineToArgvW(
    const wchar_t *cmd_line, int *argc);
__declspec(dllimport) void *__stdcall LocalFree(void *mem);

static int windows_main_utf8(int fallback_argc, char **fallback_argv) {
    int wargc = 0;
    wchar_t **wargv = CommandLineToArgvW(GetCommandLineW(), &wargc);
    char **argv;
    SlString *converted;
    int result, i;
    if (!wargv || wargc <= 0)
        return simlife_main(fallback_argc, fallback_argv);
    argv = (char **)sl_malloc((size_t)wargc * sizeof *argv);
    converted = (SlString *)sl_calloc((size_t)wargc, sizeof *converted);
    for (i = 0; i < wargc; ++i) {
        sl_string_init(&converted[i]);
        if (!sl_wide_to_utf8(wargv[i], &converted[i]))
            sl_string_assign(&converted[i], "");
        argv[i] = converted[i].data ? converted[i].data : (char *)"";
    }
    result = simlife_main(wargc, argv);
    for (i = 0; i < wargc; ++i) sl_string_free(&converted[i]);
    free(converted);
    free(argv);
    LocalFree(wargv);
    return result;
}
#if defined(SIMLIFE_WIN32_SUBSYSTEM)
/* GUI-subsystem entry (CMake option SIMLIFE_WIN32_SUBSYSTEM, default
 * off so the CLI/smoke path keeps a console on Windows). */
int __stdcall WinMain(void *h_instance, void *h_prev_instance,
                      char *cmd_line, int cmd_show) {
    (void)h_instance;
    (void)h_prev_instance;
    (void)cmd_line;
    (void)cmd_show;
    return windows_main_utf8(__argc, __argv);
}
#else
int main(int argc, char **argv) {
    return windows_main_utf8(argc, argv);
}
#endif
#else
int main(int argc, char **argv) { return simlife_main(argc, argv); }
#endif
