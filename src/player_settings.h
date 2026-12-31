/* Player settings (session 32, Steam-standard wave 1).
 *
 * Port addition, not original behaviour: the original kept only
 * sound on/off flags in WIN.INI (see sound_main.h profile keys,
 * still handled separately).  A modern player expects the window
 * size, fullscreen state, master volume and music timbre to
 * survive between runs; before this module none of them did
 * (window always opened at the 640x498 surface size, volume had
 * no player-facing control at all, timbre was a CLI flag only).
 *
 * Storage: a small INI file, [SimLifePort] section, written
 * atomically (sl_write_file_atomic_err).  main.c decides where it
 * lives (default: user_data_dir()/settings.ini for windowed runs;
 * --settings PATH overrides; --no-settings disables).  Headless
 * runs never read or write it unless --settings is explicit, so
 * tests and checksums stay deterministic.
 *
 * Nothing here touches simulation state: window size, fullscreen,
 * volume and timbre are presentation only, so the BREMSBIZ sim
 * checksum cannot move because of a settings file. */
#ifndef SIMLIFE_PLAYER_SETTINGS_H
#define SIMLIFE_PLAYER_SETTINGS_H

#include "c_util.h"

typedef struct {
    int window_width;   /* 0 = unset (use default scale) */
    int window_height;  /* 0 = unset */
    int window_scale;   /* 0 = auto (remembered size / default),
                         * 1..4 = exact multiple of the 640x498
                         * surface (session 38 Settings row).
                         * A manual resize that no longer matches
                         * the scale clears it back to auto. */
    bool fullscreen;
    int volume_percent; /* 0..100, default 100 */
    int music_timbre;   /* 0 gm, 1 fm, 2 all (SynthTimbreMode) */
    int map_style;      /* 0 readable (default), 1 classic original */
    int game_speed;     /* 1..4 (Slow..Ultra), default 2 Medium;
                         * pause (0) is never persisted -- a game
                         * that reopens paused looks frozen
                         * (session 36) */
} PlayerSettings;

/* Defaults: no remembered size, windowed, volume 100, timbre gm,
 * readable map style (session 33; classic is the original
 * saturated dither, one toggle away). */
void PlayerSettings_init(PlayerSettings *self);

/* Parse INI text ([SimLifePort] window_width/window_height/
 * fullscreen/volume/music_timbre).  Line-bounded like the
 * sound profile parser: malformed values never apply, unknown
 * keys/sections are ignored, out-of-range sizes are ignored
 * (a corrupt file must not open a 1x1 or 100000x100000 window),
 * volume is clamped to 0..100.  Returns keys applied. */
int player_settings_parse(PlayerSettings *self, const char *text);

/* Serialise for write-back.  Caller-owned (sl_string_free).
 * Unset window size is written as 0. */
SlString player_settings_text(const PlayerSettings *self);

/* Load from path if present.  Returns true when the file was
 * read (even if it applied zero keys); false when absent or
 * unreadable, leaving *self unchanged. */
bool player_settings_load(PlayerSettings *self, const char *path);

/* Save to path atomically, creating parent directories.
 * Returns false with a human-readable *error (initialised by
 * caller, may be NULL) on failure; the previous file is left
 * intact by the atomic write. */
bool player_settings_save(const PlayerSettings *self, const char *path,
                          SlString *error);

/* Master volume percent -> SoundMain master gain q8
 * (256 = unity).  Percent is clamped; 100 -> 256, 0 -> 0. */
int player_settings_volume_gain_q8(int volume_percent);

/* Initial window size for a surface_w x surface_h framebuffer.
 * Precedence: explicit scale (1..4) > persisted window_scale
 * (1..4) > remembered size >
 * default 2x surface (the 640x498 surface at 1x is unreadably
 * small on a modern display; backends clamp to the display).
 * Degenerate surface falls back to 640x498. */
void player_settings_initial_window_size(const PlayerSettings *self,
                                         int scale_override,
                                         int surface_w, int surface_h,
                                         int *out_w, int *out_h);

/* Clamp a remembered/resized window size into the range we are
 * willing to reopen at; returns false when unusable. */
bool player_settings_window_size_usable(int width, int height);

#endif /* SIMLIFE_PLAYER_SETTINGS_H */
