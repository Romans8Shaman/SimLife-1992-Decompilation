/* In-game Settings panel (session 34, Steam-standard wave).
 *
 * Port addition, not original behaviour: session 32 added
 * fullscreen/volume/timbre/map-style settings but only behind
 * F11/Ctrl+Plus/Ctrl+M, CLI flags and an INI file -- a player
 * who does not already know those keys cannot discover them.
 * This panel is the discoverable surface: F9 opens it (F9 is
 * unused by the original accelerator table, like F11 in
 * session 32), arrow keys / mouse adjust, Esc or F9 closes.
 * Every change applies immediately through the same paths the
 * hotkeys use and persists via PlayerSettings on exit.
 *
 * This module is pure state + geometry + input mapping so it
 * is unit-testable without a display; main.c owns drawing
 * (font/chrome helpers) and applying actions to the platform,
 * sound and settings.  Drawing and hit-testing share the
 * geometry constants below, so the control drawn is the
 * control clicked.  Nothing here touches simulation state. */
#ifndef SIMLIFE_SETTINGS_PANEL_H
#define SIMLIFE_SETTINGS_PANEL_H

#include <stdbool.h>

#include "player_settings.h"

/* Panel geometry on the 640x498 surface, centred over the map
 * window.  Rows are uniform height; the value column starts at
 * kSettingsValueX (panel-relative). */
enum {
    kSettingsPanelX = 150,
    kSettingsPanelY = 120,
    kSettingsPanelW = 340,
    kSettingsCaptionH = 22,
    kSettingsRowH = 30,
    kSettingsRowCount = 6, /* fullscreen, scale, volume, map, timbre, close */
    kSettingsFooterH = 20,
    kSettingsPanelH = kSettingsCaptionH +
                      kSettingsRowCount * kSettingsRowH +
                      kSettingsFooterH,
    kSettingsValueX = 170, /* panel-relative value column */
    kSettingsVolumeBarW = 96 /* + percent text fits the panel;
                               * 120 clipped "100%" at the edge */
};

typedef enum {
    SettingsRow_Fullscreen = 0,
    SettingsRow_WindowScale,
    SettingsRow_Volume,
    SettingsRow_MapStyle,
    SettingsRow_Timbre,
    SettingsRow_Close
} SettingsRow;

/* What main.c must apply after an input.  Values are read back
 * from the PlayerSettings the panel mutated. */
typedef enum {
    SettingsAction_None = 0,
    SettingsAction_Fullscreen, /* settings.fullscreen changed */
    SettingsAction_WindowScale, /* settings.window_scale changed */
    SettingsAction_Volume,     /* settings.volume_percent changed */
    SettingsAction_MapStyle,   /* settings.map_style changed */
    SettingsAction_Timbre,     /* settings.music_timbre changed */
    SettingsAction_Close       /* panel closed */
} SettingsAction;

typedef struct {
    bool open;
    int selected; /* SettingsRow */
} SettingsPanel;

void SettingsPanel_init(SettingsPanel *self);
void SettingsPanel_open(SettingsPanel *self);
void SettingsPanel_close(SettingsPanel *self);

/* Row label and current value text (static storage; volume is
 * formatted into buf).  Used by the draw code and tests so the
 * displayed value is the underlying value. */
const char *settings_panel_row_label(int row);
const char *settings_panel_row_value(int row,
                                     const PlayerSettings *settings,
                                     char *buf, int buf_size);

/* Keyboard: vk is a Win32 virtual-key code (VK_UP 0x26 etc.),
 * shift for Shift+Tab.  Returns the action to apply.  Mutates
 * settings in place for adjust keys.  No-op when closed. */
SettingsAction settings_panel_key(SettingsPanel *self,
                                  PlayerSettings *settings, int vk,
                                  bool shift);

/* Mouse: surface coordinates.  Clicking a row selects it;
 * clicking the value column adjusts it (volume: click position
 * on the bar sets the level; other rows cycle forward).
 * Clicking outside the panel closes it.  No-op when closed. */
SettingsAction settings_panel_click(SettingsPanel *self,
                                    PlayerSettings *settings, int x,
                                    int y);

/* Row rectangle (surface coords) for drawing/hit-testing. */
void settings_panel_row_rect(int row, int *x, int *y, int *w, int *h);

#endif /* SIMLIFE_SETTINGS_PANEL_H */
