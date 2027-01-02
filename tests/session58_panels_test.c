/* Session 58: Phenotype / Orgot Variables / Gene Order
 * panels, Physics accept side-effects, Animal Genome
 * preference signs/bars.  Evidence: _ProcMenu 6:0x446a/
 * 0x4484 hilite gate, _ProcGeneOrder 9:0x6408 swap/toggle/
 * restore, _ClosePhysicsDlg 9:0x2dcc accept sequence,
 * _ProcAnimalGenome sign cycle + bar no-op/help topics. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "test_compat.h"
#define history_message_present dialog_history_message_present
#include "dialog_render.h"
#undef history_message_present
#include "input_handlers.h"
#include "main_loop.h"
#include "sound.h"
#include "world.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...) do { ++g_checks; if (!(cond)) { \
    ++g_failures; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct {
    World world;
    MemorySink sink;
    MainLoop loop;
    GameInputHandler input;
    uint8_t proto[1012];
    uint8_t inner[58];
    int gauge_obj, gauge_frac, gauge_calls;
    int accept_calls;
    bool accept_time_stuff;
    int help_topic, help_calls;
} Fx;

static bool fx_resolve(void *ctx, bool plant_mode,
                       int species_index, uint8_t **proto,
                       uint8_t **inner) {
    Fx *f = ctx;
    (void)species_index;
    *proto = f->proto;
    *inner = plant_mode ? NULL : f->inner;
    return true;
}
static void fx_gauge(void *ctx, int object_id, int fraction1024) {
    Fx *f = ctx;
    f->gauge_obj = object_id;
    f->gauge_frac = fraction1024;
    ++f->gauge_calls;
}
static void fx_accept(void *ctx, bool time_stuff,
                      int old_exp, int new_exp) {
    Fx *f = ctx;
    (void)old_exp; (void)new_exp;
    f->accept_time_stuff = time_stuff;
    ++f->accept_calls;
}
static void fx_help(void *ctx, int topic) {
    Fx *f = ctx;
    f->help_topic = topic;
    ++f->help_calls;
}
static bool fx_init(Fx *f) {
    memset(f, 0, sizeof *f);
    SlString err; sl_string_init(&err);
    LoadOptions opt; LoadOptions_init(&opt);
    opt.seed.has = true; opt.seed.value = 999;
    World_init(&f->world);
    bool ok = make_empty_world(64, 128, &f->world, &err, &opt);
    sl_string_free(&err);
    LoadOptions_free(&opt);
    if (!ok) return false;
    MemorySink_init(&f->sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    hooks.variables_gauge.fn = fx_gauge;
    hooks.variables_gauge.ctx = f;
    hooks.physics_accept.fn = fx_accept;
    hooks.physics_accept.ctx = f;
    hooks.help_topic.fn = fx_help;
    hooks.help_topic.ctx = f;
    MainLoop_init(&f->loop, &f->world.state,
                  MemorySink_as_sink(&f->sink), &hooks);
    MainLoopSpeciesLabHooks lab;
    MainLoopSpeciesLabHooks_init(&lab);
    lab.resolve_species = fx_resolve;
    lab.ctx = f;
    MainLoop_set_species_lab_hooks(&f->loop, &lab);
    InputHooks input_hooks;
    MainLoop_make_input_hooks(&f->loop, &input_hooks);
    GameInputHandler_init(&f->input, &f->world.state, &input_hooks);
    MainLoop_bind_input(&f->loop, &f->input);
    return true;
}
static void fx_free(Fx *f) {
    GameInputHandler_free(&f->input);
    MainLoop_free(&f->loop);
    MemorySink_free(&f->sink);
    World_free(&f->world);
}
static bool panel_click(Fx *f, int object_id) {
    UiEvent ev;
    UiEvent_init(&ev);
    ev.kind = MainPanel_window_kind(MainLoop_active_panel(&f->loop));
    ev.object_id = object_id;
    ev.event_word = kEventLeftDown;
    return MainLoop_on_panel_event(&f->loop, &ev);
}
static bool is_permutation(const uint8_t *v, int n) {
    bool seen[33] = {0};
    for (int i = 0; i < n; ++i) {
        if (v[i] < 1 || v[i] > n || seen[v[i]]) return false;
        seen[v[i]] = true;
    }
    return true;
}

int main(void) {
    Fx f;
    CHECK(fx_init(&f), "fx init");
    SimState *s = &f.world.state;

    /* Pure helpers: pheno bucket + status pick. */
    PhenoBucket bk = pheno_animal_first_bucket(7);
    CHECK(bk.group == 6 && bk.sub == 2,
          "pheno bucket 7 -> group6 sub2, got %d/%d",
          bk.group, bk.sub);
    CHECK(status_string_index(0x0007c100u, 8) == 11,
          "status base bit8 -> index 11");
    CHECK(status_string_index(1u << 2, 0) == 4,
          "status gestating bit2 -> index 4");

    /* Menu gate: no hilite, Phenotype/Variables are no-ops
     * (0xfd42/0xfd41 accelerator ids from session 18). */
    MainLoop_close_panel(&f.loop);
    MainLoop_dispatch_command(&f.loop, 0xfd42);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_None,
          "phenotype without hilite opens nothing");
    MainLoop_dispatch_command(&f.loop, 0xfd41);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_None,
          "variables without hilite opens nothing");
    MainLoop_set_hilite(&f.loop, false, 0, 0, 1);
    MainLoop_dispatch_command(&f.loop, 0xfd42);
    CHECK(MainLoop_active_panel(&f.loop) ==
              MainPanel_PhenotypeAnimal,
          "phenotype with animal hilite opens animal panel");
    MainLoop_dispatch_command(&f.loop, 0xfd41);
    CHECK(MainLoop_active_panel(&f.loop) ==
              MainPanel_VariablesAnimal,
          "variables with animal hilite opens animal panel");
    MainLoop_set_hilite(&f.loop, true, 0, 0, 2);
    MainLoop_dispatch_command(&f.loop, 0xfd41);
    CHECK(MainLoop_active_panel(&f.loop) ==
              MainPanel_VariablesPlant,
          "variables with plant hilite opens plant panel");

    /* Variables gauge click reaches writeback hook; label
     * click is help, not a gauge write. */
    MainLoop_open_panel(&f.loop, MainPanel_VariablesAnimal);
    panel_click(&f, 0x1e0a);
    CHECK(f.gauge_calls == 1 && f.gauge_obj == 0x1e0a &&
              f.gauge_frac >= 0 && f.gauge_frac <= 1024,
          "health gauge click -> hook obj/frac %x/%d",
          f.gauge_obj, f.gauge_frac);
    panel_click(&f, 0x1e15);
    CHECK(f.loop.help_text.code == 0x470 && f.gauge_calls == 1,
          "health label -> help 0x470, got %x",
          f.loop.help_text.code);
    MainLoop_dismiss_help_text(&f.loop);
    panel_click(&f, 0x1e1d);
    CHECK(f.loop.help_text.code == 0x458, "help button -> 0x458");
    MainLoop_dismiss_help_text(&f.loop);

    /* Gene Order: snapshot, toggle, swap, crossover,
     * Never Mind restores, Make It So keeps. */
    for (int i = 0; i < 32; ++i) s->gMeatGeneOrder[i] = i + 1;
    for (int i = 0; i < 9; ++i) s->gLeafGeneOrder[i] = i + 1;
    s->gUseAlternateGA = 0;
    s->gNumCrossOvers = 2;
    MainLoop_open_panel(&f.loop, MainPanel_GeneOrder);
    panel_click(&f, 0x2b32);
    CHECK(s->gUseAlternateGA == 1, "alt GA toggles on");
    panel_click(&f, 0x2b0c); /* animal slot 0 fallback swap */
    CHECK(is_permutation(s->gMeatGeneOrder, 32),
          "animal slot swap keeps permutation");
    CHECK(s->gMeatGeneOrder[0] == 2 && s->gMeatGeneOrder[1] == 1,
          "slot0 swapped with holder of next value");
    panel_click(&f, 0x2b03);
    CHECK(is_permutation(s->gLeafGeneOrder, 9),
          "plant slot swap keeps permutation");
    panel_click(&f, 0x2b35);
    CHECK(s->gNumCrossOvers == 4,
          "crossover cycles 2->4, got %u", s->gNumCrossOvers);
    panel_click(&f, 0x2b02); /* Never Mind */
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_None,
          "gene order Never Mind closes");
    CHECK(s->gUseAlternateGA == 0 && s->gNumCrossOvers == 2 &&
              s->gMeatGeneOrder[0] == 1 && s->gLeafGeneOrder[0] == 1,
          "Never Mind restores snapshot");
    MainLoop_open_panel(&f.loop, MainPanel_GeneOrder);
    panel_click(&f, 0x2b32);
    panel_click(&f, 0x2b01); /* Make It So */
    CHECK(s->gUseAlternateGA == 1, "Make It So keeps edits");
    s->gUseAlternateGA = 0;

    /* Physics accept: unchanged accept fires hook with
     * time_stuff false and leaves difficulty alone. */
    const int16_t diff0 = s->gDifficultyLevel;
    MainLoop_open_panel(&f.loop, MainPanel_Physics);
    panel_click(&f, 0x1051);
    CHECK(f.accept_calls == 1 && !f.accept_time_stuff,
          "unchanged accept hook, no time stuff");
    CHECK(s->gDifficultyLevel == diff0,
          "unchanged accept keeps difficulty");
    /* Changed cost marks difficulty custom; 0xfa0d accepts. */
    MainLoop_open_panel(&f.loop, MainPanel_Physics);
    s->gSwimCostExp = (int16_t)(s->gSwimCostExp < 4
                                    ? s->gSwimCostExp + 1
                                    : s->gSwimCostExp - 1);
    panel_click(&f, 0xfa0d);
    CHECK(s->gDifficultyLevel == 0x83e,
          "cost change -> difficulty custom 0x83e, got %x",
          s->gDifficultyLevel);
    CHECK(MainLoop_active_panel(&f.loop) == MainPanel_None,
          "0xfa0d accept closes physics");
    /* Days/year change rescales gTime. */
    s->gTime = 100000;
    const int32_t old_days = s->gDaysPerYearExp;
    MainLoop_open_panel(&f.loop, MainPanel_Physics);
    s->gDaysPerYearExp = old_days + 1;
    panel_click(&f, 0x1051);
    CHECK(s->gTime == 200000 || s->gTime == 199999 ||
              s->gTime == 200001,
          "days/year +1 doubles gTime (day calc may adjust), "
          "got %d", s->gTime);
    s->gDaysPerYearExp = old_days;
    /* Session 60: gLastTimePct set only in rescale branches;
     * difficulty list has pre-gestation/pre-growth, not
     * gestation/growth (9:0x2f0f). */
    CHECK(s->gLastTimePct == 1,
          "days rescale sets gLastTimePct=1, got %d",
          (int)s->gLastTimePct);
    s->gLastTimePct = 0;
    s->gDifficultyLevel = diff0;
    MainLoop_open_panel(&f.loop, MainPanel_Physics);
    s->gGestationCostExp = (int16_t)(s->gGestationCostExp + 1);
    panel_click(&f, 0x1051);
    CHECK(s->gDifficultyLevel == diff0,
          "gestation change does not mark custom");
    CHECK(s->gLastTimePct == 0,
          "no rescale leaves gLastTimePct alone");
    MainLoop_open_panel(&f.loop, MainPanel_Physics);
    s->gPreGestationCostExp =
        (int16_t)(s->gPreGestationCostExp + 1);
    panel_click(&f, 0x1051);
    CHECK(s->gDifficultyLevel == 0x83e,
          "pre-gestation change marks custom");

    /* Animal Genome preference sign cycle + bar no-op. */
    f.loop.panel.bio.plant_mode = false;
    f.loop.panel.bio.species_index = 0;
    MainLoop_open_panel(&f.loop, MainPanel_AnimalGenome);
    CHECK(f.loop.panel.genome_scratch_valid, "genome scratch");
    uint8_t *si = f.loop.panel.genome_scratch_inner;
    si[0x2d] = 0x21; /* ignore, animal kind, species 1 */
    panel_click(&f, 0xe4a);
    CHECK((si[0x2d] & 0xc0) == 0xc0 && (si[0x2d] & 0x3f) == 0x21,
          "sign ignore->prefer keeps kind/index %02x", si[0x2d]);
    panel_click(&f, 0xe4a);
    CHECK((si[0x2d] & 0xc0) == 0x80, "sign prefer->avoid");
    panel_click(&f, 0xe4a);
    CHECK((si[0x2d] & 0x80) == 0, "sign avoid->ignore");
    const uint64_t help_before = f.loop.help_text.shown;
    panel_click(&f, 0xe57);
    panel_click(&f, 0xe58);
    CHECK(f.loop.help_text.shown == help_before,
          "Max Size/Energy bars are no-op, not help");
    panel_click(&f, 0xe59);
    CHECK(f.loop.help_text.code == 0x42b,
          "Max Size label help 0x42b");
    MainLoop_dismiss_help_text(&f.loop);
    panel_click(&f, 0xe5a);
    CHECK(f.loop.help_text.code == 0x42c,
          "Energy label help 0x42c");

    fx_free(&f);
    printf("session58_panels_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}
