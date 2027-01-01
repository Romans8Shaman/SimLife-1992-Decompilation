/* Session 53: --key-down/--key-up holds (bare modifier names)
 * and Evaluation picture selectable==visible gating.
 * _UpdateEvaluation (10:0xdb9a..) passes each ds:0x748a+2*i
 * word to both _win_SetObjVisibleState (13:0x4d4c, flags24
 * bit0) and _win_SetObjSelectableState (13:0x44ca, bit1) for
 * object 0x1503+i, so a hidden picture is unselectable and
 * must not dispatch _ProcEvaluation.  Shipped main also feeds
 * the words as draw visible-overrides (bitmap + hit rect
 * removed together); that path is exercised live, this test
 * pins the parser and the proc gate. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "census_graph.h"
#include "platform.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...) do { ++g_checks; if (!(cond)) { \
    ++g_failures; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

static void expect(const char *name, int vk, int modifiers,
                   uint32_t character) {
    int got_vk = -1, got_mod = -1;
    uint32_t got_ch = 0xdead;
    bool ok = platform_parse_key_name(name, &got_vk, &got_mod,
                                      &got_ch);
    CHECK(ok, "'%s' parses", name);
    CHECK(got_vk == vk, "'%s' vk 0x%02x want 0x%02x", name,
          got_vk, vk);
    CHECK(got_mod == modifiers, "'%s' modifiers %d want %d",
          name, got_mod, modifiers);
    CHECK(got_ch == character, "'%s' char %u want %u", name,
          got_ch, character);
}

int main(void) {
    /* Bare modifiers for --key-down shift/ctrl/alt holds:
     * VK_SHIFT/CONTROL/MENU with their own bit down, no char. */
    expect("shift", 0x10, kModShift, 0);
    expect("Shift", 0x10, kModShift, 0);
    expect("ctrl", 0x11, kModControl, 0);
    expect("control", 0x11, kModControl, 0);
    expect("alt", 0x12, kModAlt, 0);
    /* Chords still parse as before. */
    expect("shift+tab", 0x09, kModShift, 0x09);
    expect("ctrl+m", 'M', kModControl, 0);

    /* Evaluation gate: default all-visible dispatches;
     * hidden picture does not handle, show, or tutor. */
    SimState sim;
    SimState_init(&sim);
    CensusProcState st;
    CensusProcState_init(&st, &sim);
    CensusProcHooks hooks;
    CensusProcHooks_init(&hooks);
    for (int i = 0; i < 18; ++i) st.eval_values[i] = 100 + i;
    for (int i = 0; i < 16; ++i) {
        CensusProcEvent ev;
        CensusProcEvent_init(&ev);
        ev.object_id = 0x1503 + i;
        CensusProcResult r = census_proc_handle(
            CensusWindow_Evaluation, &st, &ev, &hooks);
        CHECK(r.handled && r.has_message,
              "visible picture %d dispatches", i);
        st.eval_visible[i] = false;
        r = census_proc_handle(CensusWindow_Evaluation, &st,
                               &ev, &hooks);
        CHECK(!r.handled && !r.has_message,
              "hidden picture %d gated", i);
        st.eval_visible[i] = true;
    }
    /* Out-of-range objects unchanged. */
    CensusProcEvent ev;
    CensusProcEvent_init(&ev);
    ev.object_id = 0x1513;
    CensusProcResult r = census_proc_handle(
        CensusWindow_Evaluation, &st, &ev, &hooks);
    CHECK(!r.handled, "0x1513 not an evaluation picture");

    printf("session53: %d checks, %d failures\n", g_checks,
           g_failures);
    return g_failures ? 1 : 0;
}
