/* First-run / no-data onboarding (session 35, Steam-standard
 * wave).
 *
 * Port addition, not original behaviour: the original shipped
 * with its data installed, so it never had a "no data" state.
 * This port is bring-your-own-data, so a new player who
 * launches it before putting their SimLife data beside it is
 * the first-run case.  Before session 35 that player got a
 * rainbow synthetic-noise map, an empty dashboard and the
 * status line "no world loaded (use --data)" -- no plain
 * explanation and no next action in the window, and a bare
 * double-click launch with no data found printed to an
 * invisible console and exited.
 *
 * This module is pure text + geometry + word wrap so it is
 * unit-testable without a display; main.c owns drawing.
 * Nothing here touches simulation state. */
#ifndef SIMLIFE_FIRST_RUN_H
#define SIMLIFE_FIRST_RUN_H

#include <stdbool.h>

/* Panel geometry on the 640x498 surface, centred over the
 * (empty) map window.  Height derives from the line count so
 * the drawn panel always contains every line. */
enum {
    kFirstRunPanelX = 80,
    kFirstRunPanelY = 138,
    kFirstRunPanelW = 480,
    kFirstRunCaptionH = 22,
    kFirstRunLineH = 16,
    kFirstRunPadH = 12 /* top+bottom padding inside the body */
};

const char *first_run_title(void);
int first_run_line_count(void);
/* Line i (0-based), or "" when out of range.  Every line fits
 * the panel width at the embedded font's 7px advance with
 * margin for the proportional disc font. */
const char *first_run_line(int i);
int first_run_panel_height(void);

/* Status-line text for the no-data state (plain language, no
 * CLI jargon as the only instruction). */
const char *first_run_status(void);

/* Session 37: partial-data notice.  A .LIF-only launch loads a
 * world but no WINGALF, so menus/labs/help/art are absent and
 * the fallback menu titles are grey.  Before this, nothing in
 * the window explained that, and edit mode just retitled the
 * whole map "Edit Window".  Port addition, like the welcome
 * panel.  Geometry: a banner in the empty workspace between
 * the fallback dashboard and the Map of World title (map title
 * strip starts y=148), so it covers no play area. */
enum {
    kPartialNoticeX = 0,
    kPartialNoticeY = 90,
    kPartialNoticeW = 640,
    kPartialNoticeH = 56,
    kPartialNoticeLineH = 15
};
const char *partial_data_title(void);
/* Body line i (0..1); edit_mode selects the edit-window
 * wording (whole map, not zoomed tiles).  "" out of range. */
const char *partial_data_line(bool edit_mode, int i);

/* Tutor fallback when the tutorial text record is not loaded
 * (was the raw placeholder "Tutorial message 0x4b0"). */
const char *first_run_tutor_fallback(void);

/* Word-wrap `text` to at most max_chars per line, writing up
 * to max_lines NUL-terminated lines of line_size bytes each
 * into `lines` (row-major).  Honours embedded '\n'.  Returns
 * the number of lines written; when the text needs more than
 * max_lines, the last line ends with "..." so truncation is
 * visible instead of silent.  No line exceeds max_chars. */
int first_run_wrap(const char *text, int max_chars,
                   char *lines, int max_lines, int line_size);

#endif
