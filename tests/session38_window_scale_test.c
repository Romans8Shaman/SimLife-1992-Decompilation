/* Session 38: window-scale Settings row + Platform set-size.
 * Before this, window scale was --scale at launch or a manual
 * drag only -- a player in game could not change it, and the
 * platform had no set-size path at all.  The row must clamp
 * 1x..4x, display the underlying value, persist through the
 * INI, win over a stale remembered size at launch, and the
 * headless backend must record the size and emit the Resize
 * the real backends generate (fullscreen refuses: main defers
 * the size until fullscreen is left). */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "test_compat.h"
#include "platform.h"
#include "settings_panel.h"

static int g_checks, g_failures;
#define CHECK(c, ...) do { ++g_checks; if (!(c)) { ++g_failures; \
    printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); \
    printf("\n"); } } while (0)

enum { VK_LEFT = 0x25, VK_RIGHT = 0x27, VK_DOWN = 0x28 };

int main(void) {
    PlayerSettings s;
    PlayerSettings_init(&s);
    char buf[16];
    CHECK(s.window_scale == 0, "scale defaults to auto");
    CHECK(strcmp(settings_panel_row_value(SettingsRow_WindowScale,
                                          &s, buf, sizeof buf),
                 "Auto") == 0,
          "auto displays as Auto");

    /* Keyboard: auto adjusts from the 2x default, clamps. */
    SettingsPanel p;
    SettingsPanel_init(&p);
    SettingsPanel_open(&p);
    settings_panel_key(&p, &s, VK_DOWN, false);
    CHECK(p.selected == SettingsRow_WindowScale,
          "scale row below fullscreen");
    CHECK(settings_panel_key(&p, &s, VK_RIGHT, false) ==
                  SettingsAction_WindowScale &&
              s.window_scale == 3,
          "right from auto gives 3x (got %d)", s.window_scale);
    CHECK(strcmp(settings_panel_row_value(SettingsRow_WindowScale,
                                          &s, buf, sizeof buf),
                 "3x") == 0,
          "displayed scale matches state");
    settings_panel_key(&p, &s, VK_RIGHT, false);
    CHECK(s.window_scale == 4, "right gives 4x");
    CHECK(settings_panel_key(&p, &s, VK_RIGHT, false) ==
                  SettingsAction_None &&
              s.window_scale == 4,
          "keyboard clamps at 4x");
    settings_panel_key(&p, &s, VK_LEFT, false);
    settings_panel_key(&p, &s, VK_LEFT, false);
    settings_panel_key(&p, &s, VK_LEFT, false);
    CHECK(s.window_scale == 1, "left steps down to 1x");
    CHECK(settings_panel_key(&p, &s, VK_LEFT, false) ==
                  SettingsAction_None &&
              s.window_scale == 1,
          "keyboard clamps at 1x");

    /* Mouse: label selects only; value click steps and wraps
     * 4x -> 1x so every scale is reachable by clicking. */
    int rx, ry, rw, rh;
    settings_panel_row_rect(SettingsRow_WindowScale, &rx, &ry,
                            &rw, &rh);
    const int vx = kSettingsPanelX + kSettingsValueX;
    CHECK(settings_panel_click(&p, &s, rx + 5, ry + rh / 2) ==
                  SettingsAction_None &&
              s.window_scale == 1,
          "label click selects only");
    for (int want = 2; want <= 4; ++want) {
        CHECK(settings_panel_click(&p, &s, vx + 20,
                                   ry + rh / 2) ==
                      SettingsAction_WindowScale &&
                  s.window_scale == want,
              "value click steps to %dx", want);
    }
    CHECK(settings_panel_click(&p, &s, vx + 20, ry + rh / 2) ==
                  SettingsAction_WindowScale &&
              s.window_scale == 1,
          "value click wraps 4x -> 1x");

    /* INI round-trip + range guard. */
    s.window_scale = 3;
    SlString text = player_settings_text(&s);
    PlayerSettings back;
    PlayerSettings_init(&back);
    CHECK(player_settings_parse(&back, sl_string_cstr(&text)) >= 1 &&
              back.window_scale == 3,
          "window_scale survives INI round-trip");
    sl_string_free(&text);
    player_settings_parse(&back,
                          "[SimLifePort]\nwindow_scale=9\n");
    CHECK(back.window_scale == 3,
          "out-of-range window_scale never applies");
    player_settings_parse(&back,
                          "[SimLifePort]\nwindow_scale=0\n");
    CHECK(back.window_scale == 0, "window_scale=0 restores auto");

    /* Launch precedence: CLI > persisted scale > remembered
     * size > 2x default. */
    int w = 0, h = 0;
    PlayerSettings_init(&s);
    s.window_width = 800;
    s.window_height = 600;
    s.window_scale = 3;
    player_settings_initial_window_size(&s, 0, 640, 498, &w, &h);
    CHECK(w == 1920 && h == 1494,
          "persisted scale beats remembered size (%dx%d)", w, h);
    player_settings_initial_window_size(&s, 1, 640, 498, &w, &h);
    CHECK(w == 640 && h == 498, "CLI scale beats persisted");
    s.window_scale = 0;
    player_settings_initial_window_size(&s, 0, 640, 498, &w, &h);
    CHECK(w == 800 && h == 600,
          "auto falls back to remembered size");

    /* Platform set-size: headless records + Resize event;
     * nonsense sizes and fullscreen are refused untouched. */
    HeadlessPlatform hp;
    HeadlessPlatform_init(&hp);
    Platform *platform = HeadlessPlatform_as_platform(&hp);
    PlatformWindowConfig config;
    PlatformWindowConfig_init(&config);
    config.width = 1280;
    config.height = 996;
    CHECK(Platform_create_window(platform, &config),
          "headless window created");
    CHECK(Platform_set_window_size(platform, 1920, 1494),
          "set-size accepted windowed");
    const PlatformWindowConfig *recorded =
        HeadlessPlatform_config(&hp);
    CHECK(recorded->width == 1920 && recorded->height == 1494,
          "headless config records new size");
    PlatformEvent event;
    CHECK(Platform_poll_event(platform, &event) &&
              event.type == PlatformEventType_Resize &&
              event.width == 1920 && event.height == 1494,
          "set-size emits Resize with granted size");
    CHECK(!Platform_set_window_size(platform, 100, 100) &&
              !Platform_set_window_size(platform, 99999, 1494),
          "out-of-range sizes refused");
    CHECK(HeadlessPlatform_config(&hp)->width == 1920,
          "refused size leaves window untouched");
    CHECK(Platform_set_fullscreen(platform, true),
          "fullscreen on");
    CHECK(!Platform_set_window_size(platform, 640, 498),
          "set-size refused in fullscreen (caller defers)");
    CHECK(Platform_set_fullscreen(platform, false),
          "fullscreen off");
    CHECK(Platform_set_window_size(platform, 640, 498),
          "set-size works again windowed");
    PlatformWindowConfig_free(&config);
    HeadlessPlatform_free(&hp);

    printf("session38_window_scale_test: %d checks, %d "
           "failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
