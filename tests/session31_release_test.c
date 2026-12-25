/* Session 31 release-readiness regressions: save-prompt cancel
 * must not disarm the next prompt (proceeding flag only during
 * continuation), Esc cancels sub-popups before panels, leaving
 * Physics without Make It So cancels, plant->animal clipboard
 * paste mirrors instead of stale second part. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "test_compat.h"
#include "main_loop.h"
#include "ui_panels.h"
static int g_checks, g_failures;
#define CHECK(c, ...) do { ++g_checks; if (!(c)) { ++g_failures; \
    printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); \
    printf("\n"); } } while (0)
typedef struct { MainLoop *loop; int quits; bool proceeding_seen; } Ctx;
static void on_quit(void *v) {
    Ctx *c = v; ++c->quits;
    c->proceeding_seen = MainLoop_save_prompt_proceeding(c->loop);
}
static bool on_save(void *v, bool as) { (void)v; (void)as; return false; }
int main(void) {
    SimState sim; SimState_init(&sim);
    MemorySink sink; MemorySink_init(&sink, 22050, 1);
    MainLoop loop; Ctx ctx = { &loop, 0, false };
    MainLoopHooks hooks; MainLoopHooks_init(&hooks);
    hooks.quit.fn = on_quit; hooks.quit.ctx = &ctx;
    hooks.save_game.fn = on_save; hooks.save_game.ctx = &ctx;
    MainLoop_init(&loop, &sim, MemorySink_as_sink(&sink), &hooks);
    /* Cancel: no quit, flag clear, prompt can show again. */
    CHECK(MainLoop_show_save_prompt(&loop,
          MainModalPending_SavePromptQuit), "prompt shows");
    MainLoop_dismiss_modal(&loop, 2); /* Cancel */
    CHECK(ctx.quits == 0, "cancel does not quit");
    CHECK(!MainLoop_save_prompt_proceeding(&loop), "flag clear");
    CHECK(MainLoop_show_save_prompt(&loop,
          MainModalPending_SavePromptQuit), "prompt re-shows");
    MainLoop_dismiss_modal(&loop, 6); /* Yes, save fails */
    CHECK(ctx.quits == 0, "failed save does not quit");
    CHECK(MainLoop_show_save_prompt(&loop,
          MainModalPending_SavePromptQuit), "prompt re-shows 2");
    MainLoop_dismiss_modal(&loop, 7); /* No */
    CHECK(ctx.quits == 1 && ctx.proceeding_seen,
          "No proceeds with flag set during hook");
    CHECK(!MainLoop_save_prompt_proceeding(&loop), "flag cleared");
    /* Esc: sub-popup first. */
    MainLoop_open_panel(&loop, MainPanel_Physics);
    loop.panel.value_popup.open = true;
    CHECK(MainLoop_on_panel_key(&loop, 0x1b), "esc handled");
    CHECK(!loop.panel.value_popup.open &&
          MainLoop_active_panel(&loop) == MainPanel_Physics,
          "esc closed popup only");
    /* Physics switch-away cancels. */
    sim.gSwimCostExp = 4;
    MainLoop_open_panel(&loop, MainPanel_ClimateLab);
    CHECK(sim.gSwimCostExp != 4, "physics edit reverted %d",
          sim.gSwimCostExp);
    MainLoop_free(&loop); MemorySink_free(&sink);
    /* Clipboard plant -> animal mirrors. */
    SpeciesLabEditor ed; memset(&ed, 0, sizeof ed);
    ed.plant_mode = true; ed.selected_part = 1;
    memset(ed.scratch[1], 0x12, 128);
    species_lab_editor_copy(&ed);
    ed.plant_mode = false; ed.selected_part = 0;
    memset(ed.scratch[2], 0x99, 128);
    CHECK(species_lab_editor_paste(&ed), "paste");
    CHECK(ed.scratch[0][0] == 0x12, "pasted part");
    CHECK(ed.scratch[2][0] == 0x21,
          "mirrored second part %02x", ed.scratch[2][0]);
    printf("session31: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
