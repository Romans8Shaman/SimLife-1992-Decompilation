/* Session 35: first-run / no-data onboarding.
 * User-visible properties: the welcome panel fits the surface
 * and every line fits the panel; the panel text actually
 * explains the missing data and names a next action; the
 * status line and tutor fallback are plain language (no raw
 * hex placeholder, no CLI flag as the only instruction); the
 * word wrap used by the tutor box never exceeds its width,
 * preserves the full message when lines allow, and marks
 * truncation visibly when they do not. */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "first_run.h"

static int checks, failures;
#define CHECK(cond, msg)                                        \
    do {                                                        \
        ++checks;                                               \
        if (!(cond)) {                                          \
            ++failures;                                         \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); \
        }                                                       \
    } while (0)

static bool contains(const char *hay, const char *needle) {
    return strstr(hay, needle) != NULL;
}

int main(void) {
    /* Panel geometry inside the 640x498 surface, clear of the
     * status line at y=474. */
    CHECK(kFirstRunPanelX >= 0 && kFirstRunPanelY >= 0,
          "panel on surface");
    CHECK(kFirstRunPanelX + kFirstRunPanelW <= 640,
          "panel width fits");
    CHECK(kFirstRunPanelY + first_run_panel_height() <= 474,
          "panel height fits above status line");

    /* Every line fits the panel at 7px/char with padding. */
    const int max_chars = (kFirstRunPanelW - 32) / 7;
    char all[4096] = "";
    for (int i = 0; i < first_run_line_count(); ++i) {
        const char *line = first_run_line(i);
        CHECK((int)strlen(line) <= max_chars, "line fits panel");
        strcat(all, line);
        strcat(all, "\n");
    }
    CHECK(first_run_line(-1)[0] == '\0', "line -1 empty");
    CHECK(first_run_line(999)[0] == '\0', "line 999 empty");

    /* The panel explains and gives next actions. */
    CHECK(contains(first_run_title(), "no game data"),
          "title names the problem");
    CHECK(contains(all, "your own copy"), "explains BYO data");
    CHECK(contains(all, "beside"), "action: beside program");
    CHECK(contains(all, "Drag and drop"), "action: drag-drop");
    CHECK(contains(all, "--data"), "action: --data");
    CHECK(contains(all, "F9"), "settings discoverable");
    CHECK(contains(all, "quit"), "way out named");

    /* Plain-language status / tutor fallback. */
    CHECK(!contains(first_run_status(), "--data"),
          "status is not CLI jargon only");
    CHECK(contains(first_run_status(), "no game data"),
          "status names the problem");
    CHECK(!contains(first_run_tutor_fallback(), "0x"),
          "tutor fallback has no raw hex");
    CHECK(contains(first_run_tutor_fallback(), "data"),
          "tutor fallback explains");

    /* Wrap: the real first tutor message (session 35 render)
     * must survive whole at tutor width, in more than the old
     * fixed 3 lines if needed. */
    const char *tutor =
        "Welcome to the SimLife Tutorial! To quit the "
        "Tutorial, select New Game from the Edit menu. Use "
        "the Tutorial menu to repeat a message at any time, "
        "to go to the next message instead of waiting, or "
        "to leave the Tutorial.";
    char lines[10][80];
    int n = first_run_wrap(tutor, 61, &lines[0][0], 10, 80);
    CHECK(n >= 3 && n <= 10, "tutor wraps to sane line count");
    char joined[1024] = "";
    for (int i = 0; i < n; ++i) {
        CHECK((int)strlen(lines[i]) <= 61, "wrap width held");
        if (i) strcat(joined, " ");
        strcat(joined, lines[i]);
    }
    CHECK(strcmp(joined, tutor) == 0,
          "wrap preserves the whole message");
    CHECK(!contains(joined, "..."), "no truncation mark needed");

    /* Wrap: forced truncation is visible, never silent. */
    n = first_run_wrap(tutor, 20, &lines[0][0], 2, 80);
    CHECK(n == 2, "truncated to max lines");
    CHECK(contains(lines[1], "..."), "truncation marked");
    CHECK((int)strlen(lines[1]) <= 20, "truncated line fits");

    /* Wrap: newlines and blank lines honoured; long word
     * hard-split; empty input yields no lines. */
    n = first_run_wrap("one\n\ntwo three", 61, &lines[0][0],
                       10, 80);
    CHECK(n == 3 && lines[1][0] == '\0', "blank line kept");
    n = first_run_wrap("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", 10,
                       &lines[0][0], 10, 80);
    CHECK(n == 4, "long word split");
    CHECK(first_run_wrap("", 61, &lines[0][0], 10, 80) == 0,
          "empty text no lines");
    CHECK(first_run_wrap(NULL, 61, &lines[0][0], 10, 80) == 0,
          "null text no lines");

    printf("session35_first_run_test: %d checks, %d failures\n",
           checks, failures);
    return failures ? 1 : 0;
}
