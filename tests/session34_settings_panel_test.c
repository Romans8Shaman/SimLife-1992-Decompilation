/* Session 34: in-game Settings panel regressions.  Session 32
 * settings were hotkey/CLI/INI only -- undiscoverable.  The
 * panel must mutate the same PlayerSettings the hotkeys use,
 * displayed values must equal underlying values, drawn rows
 * must be the hit rows, and Esc/outside-click must close
 * without mutating anything. */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "test_compat.h"
#include "settings_panel.h"

static int g_checks, g_failures;
#define CHECK(c, ...) do { ++g_checks; if (!(c)) { ++g_failures; \
    printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); \
    printf("\n"); } } while (0)

enum { VK_TAB = 0x09, VK_RETURN = 0x0d, VK_ESCAPE = 0x1b,
       VK_SPACE = 0x20, VK_LEFT = 0x25, VK_UP = 0x26,
       VK_RIGHT = 0x27, VK_DOWN = 0x28, VK_F9 = 0x78 };

int main(void) {
    PlayerSettings s;
    PlayerSettings_init(&s);
    SettingsPanel p;
    SettingsPanel_init(&p);
    CHECK(!p.open, "starts closed");
    /* Closed panel ignores input and mutates nothing. */
    CHECK(settings_panel_key(&p, &s, VK_RIGHT, false) ==
              SettingsAction_None &&
              !s.fullscreen,
          "closed panel key is a no-op");
    CHECK(settings_panel_click(&p, &s, 320, 200) ==
              SettingsAction_None,
          "closed panel click is a no-op");

    SettingsPanel_open(&p);
    CHECK(p.open && p.selected == SettingsRow_Fullscreen,
          "opens on fullscreen row");
    /* Fullscreen toggle both ways. */
    CHECK(settings_panel_key(&p, &s, VK_RIGHT, false) ==
                  SettingsAction_Fullscreen &&
              s.fullscreen,
          "right toggles fullscreen on");
    char buf[16];
    CHECK(strcmp(settings_panel_row_value(SettingsRow_Fullscreen,
                                          &s, buf, sizeof buf),
                 "On") == 0,
          "displayed fullscreen matches state");
    CHECK(settings_panel_key(&p, &s, VK_LEFT, false) ==
                  SettingsAction_Fullscreen &&
              !s.fullscreen,
          "left toggles fullscreen off");

    /* Navigation wraps; Tab/Shift+Tab agree with Down/Up. */
    settings_panel_key(&p, &s, VK_UP, false);
    CHECK(p.selected == SettingsRow_Close, "up wraps to close");
    settings_panel_key(&p, &s, VK_DOWN, false);
    CHECK(p.selected == SettingsRow_Fullscreen, "down wraps back");
    settings_panel_key(&p, &s, VK_TAB, false);
    CHECK(p.selected == SettingsRow_WindowScale,
          "tab moves down to window scale (session 38 row)");
    settings_panel_key(&p, &s, VK_TAB, true);
    CHECK(p.selected == SettingsRow_Fullscreen,
          "shift+tab moves up");

    /* Volume steps and clamps; at the limit it reports None. */
    settings_panel_key(&p, &s, VK_DOWN, false);
    settings_panel_key(&p, &s, VK_DOWN, false);
    CHECK(s.volume_percent == 100, "default volume 100");
    CHECK(settings_panel_key(&p, &s, VK_RIGHT, false) ==
              SettingsAction_None &&
              s.volume_percent == 100,
          "volume clamps at 100");
    CHECK(settings_panel_key(&p, &s, VK_LEFT, false) ==
                  SettingsAction_Volume &&
              s.volume_percent == 90,
          "volume steps down 10");
    CHECK(strcmp(settings_panel_row_value(SettingsRow_Volume, &s,
                                          buf, sizeof buf),
                 "90%") == 0,
          "displayed volume matches state");

    /* Map style and timbre cycle. */
    settings_panel_key(&p, &s, VK_DOWN, false);
    CHECK(settings_panel_key(&p, &s, VK_SPACE, false) ==
                  SettingsAction_MapStyle &&
              s.map_style == 1,
          "space toggles classic map");
    CHECK(strstr(settings_panel_row_value(SettingsRow_MapStyle,
                                          &s, buf, sizeof buf),
                 "Classic") != NULL,
          "displayed map style matches state");
    settings_panel_key(&p, &s, VK_DOWN, false);
    settings_panel_key(&p, &s, VK_RIGHT, false);
    CHECK(s.music_timbre == 1, "timbre gm -> fm");
    settings_panel_key(&p, &s, VK_LEFT, false);
    settings_panel_key(&p, &s, VK_LEFT, false);
    CHECK(s.music_timbre == 2, "timbre wraps gm -> all");

    /* Esc closes without mutating. */
    const PlayerSettings before = s;
    CHECK(settings_panel_key(&p, &s, VK_ESCAPE, false) ==
                  SettingsAction_Close &&
              !p.open,
          "esc closes");
    CHECK(memcmp(&before, &s, sizeof s) == 0,
          "esc mutates nothing");

    /* Mouse: label click selects only; value click adjusts;
     * volume bar click sets level; outside click closes. */
    SettingsPanel_open(&p);
    int rx, ry, rw, rh;
    settings_panel_row_rect(SettingsRow_Volume, &rx, &ry, &rw, &rh);
    CHECK(settings_panel_click(&p, &s, rx + 5, ry + rh / 2) ==
                  SettingsAction_None &&
              p.selected == SettingsRow_Volume &&
              s.volume_percent == 90,
          "label click selects only");
    const int vx = kSettingsPanelX + kSettingsValueX;
    CHECK(settings_panel_click(&p, &s, vx + kSettingsVolumeBarW / 2,
                               ry + rh / 2) ==
                  SettingsAction_Volume &&
              s.volume_percent == 50,
          "bar midpoint click sets 50%% (got %d)",
          s.volume_percent);
    settings_panel_row_rect(SettingsRow_MapStyle, &rx, &ry, &rw, &rh);
    CHECK(settings_panel_click(&p, &s, vx + 20, ry + rh / 2) ==
                  SettingsAction_MapStyle &&
              s.map_style == 0,
          "value click cycles map style back to readable");
    CHECK(settings_panel_click(&p, &s, 10, 10) ==
                  SettingsAction_Close &&
              !p.open,
          "outside click closes");

    /* Close row via Enter; F9 closes too. */
    SettingsPanel_open(&p);
    for (int i = 0; i < SettingsRow_Close; ++i)
        settings_panel_key(&p, &s, VK_DOWN, false);
    CHECK(settings_panel_key(&p, &s, VK_RETURN, false) ==
                  SettingsAction_Close &&
              !p.open,
          "enter on close row closes");
    SettingsPanel_open(&p);
    CHECK(settings_panel_key(&p, &s, VK_F9, false) ==
                  SettingsAction_Close &&
              !p.open,
          "F9 closes");

    /* Geometry: panel fits the 640x498 surface, rows tile the
     * panel body without overlap. */
    CHECK(kSettingsPanelX + kSettingsPanelW <= 640 &&
              kSettingsPanelY + kSettingsPanelH <= 498,
          "panel fits surface");
    for (int row = 0; row < kSettingsRowCount; ++row) {
        settings_panel_row_rect(row, &rx, &ry, &rw, &rh);
        CHECK(ry >= kSettingsPanelY + kSettingsCaptionH &&
                  ry + rh <= kSettingsPanelY + kSettingsPanelH -
                                 kSettingsFooterH,
              "row %d inside panel body", row);
    }
    /* Labels are real text, never placeholder. */
    for (int row = 0; row < kSettingsRowCount; ++row)
        CHECK(strlen(settings_panel_row_label(row)) >= 4,
              "row %d has a label", row);

    printf("session34_settings_panel_test: %d checks, %d "
           "failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
