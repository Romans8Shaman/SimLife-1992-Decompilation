/* In-game Settings panel: see settings_panel.h. */
#include "settings_panel.h"

#include <stdio.h>

enum {
    kVkBack = 0x08,
    kVkTab = 0x09,
    kVkReturn = 0x0d,
    kVkEscape = 0x1b,
    kVkSpace = 0x20,
    kVkLeft = 0x25,
    kVkUp = 0x26,
    kVkRight = 0x27,
    kVkDown = 0x28,
    kVkF9 = 0x78
};

void SettingsPanel_init(SettingsPanel *self) {
    self->open = false;
    self->selected = SettingsRow_Fullscreen;
}

void SettingsPanel_open(SettingsPanel *self) {
    self->open = true;
    self->selected = SettingsRow_Fullscreen;
}

void SettingsPanel_close(SettingsPanel *self) { self->open = false; }

const char *settings_panel_row_label(int row) {
    switch (row) {
    case SettingsRow_Fullscreen: return "Fullscreen";
    case SettingsRow_WindowScale: return "Window scale";
    case SettingsRow_Volume: return "Volume";
    case SettingsRow_MapStyle: return "Map style";
    case SettingsRow_Timbre: return "Music timbre";
    case SettingsRow_Close: return "Close";
    default: return "";
    }
}

const char *settings_panel_row_value(int row,
                                     const PlayerSettings *settings,
                                     char *buf, int buf_size) {
    switch (row) {
    case SettingsRow_Fullscreen:
        return settings->fullscreen ? "On" : "Off";
    case SettingsRow_WindowScale:
        if (settings->window_scale >= 1 &&
            settings->window_scale <= 4)
            snprintf(buf, (size_t)buf_size, "%dx",
                     settings->window_scale);
        else
            snprintf(buf, (size_t)buf_size, "Auto");
        return buf;
    case SettingsRow_Volume:
        snprintf(buf, (size_t)buf_size, "%d%%",
                 settings->volume_percent);
        return buf;
    case SettingsRow_MapStyle:
        return settings->map_style == 1 ? "Classic (original)"
                                        : "Readable";
    case SettingsRow_Timbre:
        return settings->music_timbre == 1
                   ? "FM"
                   : (settings->music_timbre == 2 ? "All" : "GM");
    case SettingsRow_Close:
        return "Esc";
    default:
        return "";
    }
}

void settings_panel_row_rect(int row, int *x, int *y, int *w, int *h) {
    *x = kSettingsPanelX + 6;
    *y = kSettingsPanelY + kSettingsCaptionH + row * kSettingsRowH;
    *w = kSettingsPanelW - 12;
    *h = kSettingsRowH;
}

/* Adjust one row by dir (+1/-1); returns the action, or None
 * when the row cannot move that way (volume at a limit). */
static SettingsAction adjust_row(PlayerSettings *settings, int row,
                                 int dir) {
    switch (row) {
    case SettingsRow_Fullscreen:
        settings->fullscreen = !settings->fullscreen;
        return SettingsAction_Fullscreen;
    case SettingsRow_WindowScale: {
        /* Auto (0) adjusts from the 2x default; keyboard steps
         * clamp at 1x/4x like volume at its limits. */
        const int cur = settings->window_scale >= 1 &&
                                settings->window_scale <= 4
                            ? settings->window_scale
                            : 2;
        int scale = cur + dir;
        if (scale < 1) scale = 1;
        if (scale > 4) scale = 4;
        if (scale == settings->window_scale)
            return SettingsAction_None;
        settings->window_scale = scale;
        return SettingsAction_WindowScale;
    }
    case SettingsRow_Volume: {
        int vol = settings->volume_percent + dir * 10;
        if (vol < 0) vol = 0;
        if (vol > 100) vol = 100;
        if (vol == settings->volume_percent)
            return SettingsAction_None;
        settings->volume_percent = vol;
        return SettingsAction_Volume;
    }
    case SettingsRow_MapStyle:
        settings->map_style = settings->map_style == 1 ? 0 : 1;
        return SettingsAction_MapStyle;
    case SettingsRow_Timbre: {
        int t = settings->music_timbre + dir;
        if (t < 0) t = 2;
        if (t > 2) t = 0;
        settings->music_timbre = t;
        return SettingsAction_Timbre;
    }
    default:
        return SettingsAction_None;
    }
}

SettingsAction settings_panel_key(SettingsPanel *self,
                                  PlayerSettings *settings, int vk,
                                  bool shift) {
    if (!self->open) return SettingsAction_None;
    switch (vk) {
    case kVkEscape:
    case kVkF9:
        self->open = false;
        return SettingsAction_Close;
    case kVkUp:
        self->selected = (self->selected + kSettingsRowCount - 1) %
                         kSettingsRowCount;
        return SettingsAction_None;
    case kVkDown:
        self->selected = (self->selected + 1) % kSettingsRowCount;
        return SettingsAction_None;
    case kVkTab:
        self->selected =
            (self->selected +
             (shift ? kSettingsRowCount - 1 : 1)) %
            kSettingsRowCount;
        return SettingsAction_None;
    case kVkLeft:
        return adjust_row(settings, self->selected, -1);
    case kVkRight:
        return adjust_row(settings, self->selected, +1);
    case kVkReturn:
    case kVkSpace:
        if (self->selected == SettingsRow_Close) {
            self->open = false;
            return SettingsAction_Close;
        }
        return adjust_row(settings, self->selected, +1);
    default:
        return SettingsAction_None;
    }
}

SettingsAction settings_panel_click(SettingsPanel *self,
                                    PlayerSettings *settings, int x,
                                    int y) {
    if (!self->open) return SettingsAction_None;
    if (x < kSettingsPanelX || x >= kSettingsPanelX + kSettingsPanelW ||
        y < kSettingsPanelY || y >= kSettingsPanelY + kSettingsPanelH) {
        self->open = false;
        return SettingsAction_Close;
    }
    for (int row = 0; row < kSettingsRowCount; ++row) {
        int rx, ry, rw, rh;
        settings_panel_row_rect(row, &rx, &ry, &rw, &rh);
        if (x < rx || x >= rx + rw || y < ry || y >= ry + rh)
            continue;
        self->selected = row;
        if (row == SettingsRow_Close) {
            self->open = false;
            return SettingsAction_Close;
        }
        const int value_x = kSettingsPanelX + kSettingsValueX;
        if (x < value_x) return SettingsAction_None; /* select only */
        if (row == SettingsRow_Volume) {
            /* Click position on the bar sets the level, snapped
             * to the same 10-point steps as the keyboard. */
            int rel = x - value_x;
            if (rel > kSettingsVolumeBarW) rel = kSettingsVolumeBarW;
            int vol = (rel * 100 / kSettingsVolumeBarW + 5) / 10 * 10;
            if (vol == settings->volume_percent)
                return SettingsAction_None;
            settings->volume_percent = vol;
            return SettingsAction_Volume;
        }
        if (row == SettingsRow_WindowScale &&
            settings->window_scale >= 4) {
            settings->window_scale = 1;
            return SettingsAction_WindowScale;
        }
        return adjust_row(settings, row, +1);
    }
    return SettingsAction_None;
}
