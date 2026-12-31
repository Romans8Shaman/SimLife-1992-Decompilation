#include "first_run.h"

#include <stdbool.h>
#include <string.h>

static const char *const kLines[] = {
    "This program plays SimLife using the data files from",
    "your own copy of the game. No SimLife data was found",
    "in this folder or beside the program, so there is no",
    "world to show yet.",
    "",
    "To start playing, do one of these, then launch again:",
    "  1. Put your SimLife disc image (.iso/.bin/.cue),",
    "     floppy images, or installed game folder beside",
    "     this program.",
    "  2. Drag and drop that file or folder onto the",
    "     program icon.",
    "  3. Or run it with:  --data PATH",
    "",
    "F9 opens Settings.  Close the window to quit.",
};

const char *first_run_title(void) {
    return "Welcome to SimLife - no game data found yet";
}

int first_run_line_count(void) {
    return (int)(sizeof kLines / sizeof kLines[0]);
}

const char *first_run_line(int i) {
    if (i < 0 || i >= first_run_line_count()) return "";
    return kLines[i];
}

int first_run_panel_height(void) {
    return kFirstRunCaptionH + kFirstRunPadH +
           first_run_line_count() * kFirstRunLineH;
}

const char *first_run_status(void) {
    return "SimLife - no game data found yet (see panel)";
}

const char *first_run_tutor_fallback(void) {
    return "The tutorial text lives in your SimLife data "
           "files, which are not loaded yet. Add your game "
           "data (see the welcome panel) and start the "
           "tutorial again.";
}

int first_run_wrap(const char *text, int max_chars,
                   char *lines, int max_lines, int line_size) {
    if (!text || !lines || max_chars < 4 || max_lines < 1 ||
        line_size < 5)
        return 0;
    if (max_chars > line_size - 1) max_chars = line_size - 1;
    int written = 0;
    const char *p = text;
    while (*p && written < max_lines) {
        while (*p == ' ') ++p;
        if (!*p) break;
        if (*p == '\n') { /* blank line */
            lines[(size_t)written * (size_t)line_size] = '\0';
            ++written;
            ++p;
            continue;
        }
        size_t n = strlen(p);
        const char *nl = strchr(p, '\n');
        if (nl && (size_t)(nl - p) < n) n = (size_t)(nl - p);
        bool last_allowed = written == max_lines - 1;
        if (n > (size_t)max_chars) {
            size_t cut = (size_t)max_chars;
            while (cut > 0 && p[cut] != ' ') --cut;
            if (cut == 0) cut = (size_t)max_chars;
            char *dst = lines + (size_t)written * (size_t)line_size;
            if (last_allowed) {
                /* More text follows but no lines left: mark
                 * the truncation visibly. */
                size_t keep = cut;
                if (keep > (size_t)max_chars - 3)
                    keep = (size_t)max_chars - 3;
                while (keep > 0 && p[keep - 1] == ' ') --keep;
                memcpy(dst, p, keep);
                memcpy(dst + keep, "...", 4);
            } else {
                memcpy(dst, p, cut);
                dst[cut] = '\0';
            }
            ++written;
            p += cut;
            continue;
        }
        char *dst = lines + (size_t)written * (size_t)line_size;
        memcpy(dst, p, n);
        dst[n] = '\0';
        ++written;
        p += n;
        if (*p == '\n') ++p;
    }
    return written;
}

/* Session 37 partial-data notice (see first_run.h).  Every
 * line fits kPartialNoticeW at 7px/char with padding. */
const char *partial_data_title(void) {
    return "Incomplete game data - only part of SimLife was loaded";
}

const char *partial_data_line(bool edit_mode, int i) {
    static const char *const kMapLines[] = {
        "This .LIF world loaded, but menus, labs, help and art "
        "need the full game data,",
        "so the grey menus cannot open. Relaunch with your "
        "disc/folder; F9 Settings works.",
    };
    static const char *const kEditLines[] = {
        "Edit Window needs the full game data too, so below is "
        "the whole map,",
        "not zoomed tiles. Relaunch with your disc/folder; "
        "F9 Settings works.",
    };
    if (i < 0 || i > 1) return "";
    return edit_mode ? kEditLines[i] : kMapLines[i];
}
