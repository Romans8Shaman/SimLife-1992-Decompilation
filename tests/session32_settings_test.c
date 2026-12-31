/* Session 32 player-settings regressions (Steam-standard
 * wave 1): settings parse/serialise round-trip, malformed and
 * out-of-range values never apply, volume->gain mapping,
 * initial window size precedence (scale > remembered > 2x),
 * headless fullscreen toggle through the platform vtable, and
 * letterbox mouse mapping at the new 2x default size.
 * Presentation only: nothing here touches simulation state. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "test_compat.h"
#include "platform.h"
#include "player_settings.h"
#include "sound_main.h"
static int g_checks, g_failures;
#define CHECK(c, ...) do { ++g_checks; if (!(c)) { ++g_failures; \
    printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); \
    printf("\n"); } } while (0)

int main(void) {
    PlayerSettings s;
    int w, h;

    /* Defaults. */
    PlayerSettings_init(&s);
    CHECK(s.window_width == 0 && s.window_height == 0 &&
              !s.fullscreen && s.volume_percent == 100 &&
              s.music_timbre == 0 && s.game_speed == 2,
          "defaults");

    /* Parse a full file. */
    {
        int applied = player_settings_parse(
            &s,
            "[SimLifePort]\n"
            "window_width=1600\n"
            "window_height=900\n"
            "fullscreen=1\n"
            "volume=40\n"
            "music_timbre=fm\n");
        CHECK(applied == 5, "applied %d", applied);
        CHECK(s.window_width == 1600 && s.window_height == 900 &&
                  s.fullscreen && s.volume_percent == 40 &&
                  s.music_timbre == 1,
              "parsed values");
    }

    /* Round-trip through serialised text. */
    {
        SlString text = player_settings_text(&s);
        PlayerSettings back;
        PlayerSettings_init(&back);
        /* 8 keys since session 38 added window_scale. */
        CHECK(player_settings_parse(&back,
                                    sl_string_cstr(&text)) == 8,
              "round-trip applied");
        CHECK(back.window_width == 1600 &&
                  back.window_height == 900 && back.fullscreen &&
                  back.volume_percent == 40 &&
                  back.music_timbre == 1,
              "round-trip values");
        sl_string_free(&text);
    }

    /* Malformed / hostile values never apply; wrong section
     * ignored; volume clamps instead of wrapping. */
    {
        PlayerSettings t;
        int applied;
        PlayerSettings_init(&t);
        applied = player_settings_parse(
            &t,
            "[Other]\nvolume=5\n"
            "[SimLifePort]\n"
            "window_width=12\n"        /* too small: ignored */
            "window_height=999999\n"   /* too large: ignored */
            "window_width=abc\n"
            "fullscreen=maybe\n"
            "music_timbre=loud\n"
            "volume=250\n"             /* clamps to 100 */
            "unknown_key=3\n");
        CHECK(t.window_width == 0 && t.window_height == 0,
              "bad sizes ignored %dx%d", t.window_width,
              t.window_height);
        CHECK(!t.fullscreen && t.music_timbre == 0,
              "bad words ignored");
        CHECK(t.volume_percent == 100, "volume clamped %d",
              t.volume_percent);
        CHECK(applied == 1, "only clamped volume applied %d",
              applied);
        /* Negative volume clamps to mute, not a huge gain. */
        player_settings_parse(&t, "[SimLifePort]\nvolume=-5\n");
        CHECK(t.volume_percent == 0, "negative volume %d",
              t.volume_percent);
        /* Key prefix must not match a longer key. */
        PlayerSettings_init(&t);
        player_settings_parse(&t, "[SimLifePort]\nvolumes=5\n");
        CHECK(t.volume_percent == 100, "prefix key ignored");
        /* No section header: nothing applies. */
        player_settings_parse(&t, "volume=5\nfullscreen=1\n");
        CHECK(t.volume_percent == 100 && !t.fullscreen,
              "section required");
        /* NULL safety. */
        CHECK(player_settings_parse(NULL, "x") == 0, "null self");
        CHECK(player_settings_parse(&t, NULL) == 0, "null text");
    }

    /* Game speed (session 36): 1..4 apply, pause/out-of-range
     * never do (a reopened game must not look frozen). */
    {
        PlayerSettings t;
        PlayerSettings_init(&t);
        CHECK(player_settings_parse(
                  &t, "[SimLifePort]\ngame_speed=4\n") == 1 &&
                  t.game_speed == 4,
              "speed 4 applies");
        CHECK(player_settings_parse(
                  &t, "[SimLifePort]\ngame_speed=0\n") == 0 &&
                  t.game_speed == 4,
              "pause not persisted");
        CHECK(player_settings_parse(
                  &t, "[SimLifePort]\ngame_speed=9\n") == 0 &&
                  t.game_speed == 4,
              "speed 9 ignored");
    }

    /* Volume -> gain q8. */
    CHECK(player_settings_volume_gain_q8(100) == 256, "unity");
    CHECK(player_settings_volume_gain_q8(0) == 0, "mute");
    CHECK(player_settings_volume_gain_q8(50) == 128, "half");
    CHECK(player_settings_volume_gain_q8(250) == 256, "clamp hi");
    CHECK(player_settings_volume_gain_q8(-10) == 0, "clamp lo");

    /* Initial window size precedence. */
    PlayerSettings_init(&s);
    player_settings_initial_window_size(&s, 0, 640, 498, &w, &h);
    CHECK(w == 1280 && h == 996, "default 2x %dx%d", w, h);
    s.window_width = 1600;
    s.window_height = 900;
    player_settings_initial_window_size(&s, 0, 640, 498, &w, &h);
    CHECK(w == 1600 && h == 900, "remembered %dx%d", w, h);
    player_settings_initial_window_size(&s, 1, 640, 498, &w, &h);
    CHECK(w == 640 && h == 498, "scale 1 beats remembered");
    player_settings_initial_window_size(&s, 3, 640, 498, &w, &h);
    CHECK(w == 1920 && h == 1494, "scale 3 %dx%d", w, h);
    player_settings_initial_window_size(&s, 9, 640, 498, &w, &h);
    CHECK(w == 1600 && h == 900, "bad scale falls back");
    player_settings_initial_window_size(NULL, 0, 0, 0, &w, &h);
    CHECK(w == 1280 && h == 996, "degenerate surface %dx%d", w, h);

    /* Save/load through a real file, parents created. */
    {
        const char *path = "session32_settings_test.ini";
        PlayerSettings out, in;
        SlString err;
        PlayerSettings_init(&out);
        out.window_width = 1024;
        out.window_height = 768;
        out.volume_percent = 30;
        out.music_timbre = 2;
        sl_string_init(&err);
        CHECK(player_settings_save(&out, path, &err),
              "save: %s", sl_string_cstr(&err));
        PlayerSettings_init(&in);
        CHECK(player_settings_load(&in, path), "load");
        CHECK(in.window_width == 1024 && in.window_height == 768 &&
                  in.volume_percent == 30 && in.music_timbre == 2 &&
                  !in.fullscreen,
              "file round-trip");
        remove(path);
        CHECK(!player_settings_load(&in, path),
              "absent file reports false");
        sl_string_free(&err);
    }

    /* Headless fullscreen toggle via the platform vtable:
     * create windowed, toggle on/off, state reported. */
    {
        HeadlessPlatform headless;
        PlatformWindowConfig config;
        Platform *platform;
        HeadlessPlatform_init(&headless);
        platform = HeadlessPlatform_as_platform(&headless);
        PlatformWindowConfig_init(&config);
        config.width = 1280;
        config.height = 996;
        config.fullscreen = false;
        CHECK(Platform_create_window(platform, &config),
              "headless create");
        CHECK(!Platform_is_fullscreen(platform), "starts windowed");
        CHECK(Platform_set_fullscreen(platform, true), "fs on");
        CHECK(Platform_is_fullscreen(platform) &&
                  HeadlessPlatform_is_fullscreen(&headless) &&
                  HeadlessPlatform_config(&headless)->fullscreen,
              "fs state recorded");
        CHECK(Platform_set_fullscreen(platform, false), "fs off");
        CHECK(!Platform_is_fullscreen(platform), "windowed again");
        PlatformWindowConfig_free(&config);
        HeadlessPlatform_free(&headless);
        /* NULL platform is a safe no-op. */
        CHECK(!Platform_set_fullscreen(NULL, true), "null set");
        CHECK(!Platform_is_fullscreen(NULL), "null query");
    }

    /* Letterbox at the 2x default: exact 2:1 mapping, centre
     * of the window maps to centre of the surface, and a
     * fullscreen 1920x1080 letterbox keeps aspect (bars on
     * the sides, clicks in bars map outside the surface). */
    {
        PlatformLetterbox box =
            platform_letterbox(1280, 996, 640, 498);
        CHECK(box.x == 0 && box.y == 0 && box.w == 1280 &&
                  box.h == 996,
              "2x letterbox fills");
        CHECK(platform_letterbox_map_coord(640, box.x, box.w,
                                           640) == 320,
              "2x centre x");
        box = platform_letterbox(1920, 1080, 640, 498);
        CHECK(box.h == 1080 && box.w < 1920 && box.x > 0,
              "1080p letterbox %d,%d %dx%d", box.x, box.y, box.w,
              box.h);
        CHECK(platform_letterbox_map_coord(0, box.x, box.w, 640) <
                  0,
              "bar click maps outside");
    }

    /* Gain reaches SoundMain config (the value main.c sets
     * from settings at startup and on Ctrl+Plus/Minus). */
    {
        SoundMainConfig cfg;
        SoundMainConfig_init(&cfg);
        cfg.master_gain_q8 = player_settings_volume_gain_q8(40);
        CHECK(cfg.master_gain_q8 == 102, "gain 40%% = %d",
              cfg.master_gain_q8);
    }

    printf("session32_settings_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
