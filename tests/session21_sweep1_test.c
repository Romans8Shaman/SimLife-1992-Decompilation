/* Session 21 sweep 1: behavioural / property (metamorphic) sweep.
 *
 * Angles not covered by sessions 16/17/19/20: tick-batch invariance,
 * pause/resume + speed-change equivalence (world state depends only
 * on total ticks executed, not on the cadence path), panel cycling
 * between ticks, edit-stroke idempotence/reversal, Dawdle plan
 * properties over the full elapsed range (incl. negative elapsed
 * from the 32-bit ms clock wrap), audio queue bounds under an
 * enqueue storm, resource bounds over panel/dialog/help cycling,
 * numeric extremes in physics exponents, and locale/encoding
 * (non-ASCII species names, Data Log filename sanitising).
 *
 * ctest mode is short and synthetic-first; disc worlds run when
 * argv[1] is a disc dir.  Long mode: SIMLIFE_SWEEP1_LONG=1 raises
 * tick counts / cycle counts (used under ASan/UBSan for the sweep;
 * see notes/session21_sweep1.md).
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__linux__)
#include <dirent.h>
#endif

#include "dump.h"
#include "game_state_io.h"
#include "input_handlers.h"
#include "main_loop.h"
#include "sound.h"
#include "ui_panels.h"
#include "world.h"

static int checks = 0, failures = 0;
#define CHECK(cond, ...)                                                \
    do {                                                                \
        ++checks;                                                       \
        if (!(cond)) {                                                  \
            ++failures;                                                 \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                 \
            printf(__VA_ARGS__);                                        \
            printf("\n");                                               \
        }                                                               \
    } while (0)

static bool long_mode(void) {
    const char *e = getenv("SIMLIFE_SWEEP1_LONG");
    return e && e[0] && strcmp(e, "0") != 0;
}

/* ---- Dawdle plan properties -------------------------------------- */

static void test_dawdle_properties(void) {
    /* Full elapsed sweep incl. negative (clock wrap / restart race):
     * service implies 0 <= loop_count <= 4; speeds 1..4 loop_count
     * is monotone non-decreasing in elapsed and negative elapsed
     * behaves exactly like 0 (no time passed). */
    for (int speed = -2; speed <= 6; ++speed) {
        int64_t prev_loop = -1;
        for (int64_t elapsed = -100000; elapsed <= 100000;
             elapsed += (elapsed < -1000 || elapsed > 1000) ? 997 : 1) {
            DawdlePlan p = dawdle_plan((int16_t)speed, elapsed);
            if (p.service)
                CHECK(p.loop_count >= 0 && p.loop_count <= 4,
                      "dawdle speed %d elapsed %lld loop %lld", speed,
                      (long long)elapsed, (long long)p.loop_count);
            if (speed >= 1 && speed <= 4 && p.service) {
                CHECK(p.loop_count >= 1,
                      "dawdle speed %d elapsed %lld loop %lld < 1",
                      speed, (long long)elapsed,
                      (long long)p.loop_count);
                if (prev_loop >= 0)
                    CHECK(p.loop_count >= prev_loop,
                          "dawdle speed %d not monotone at %lld",
                          speed, (long long)elapsed);
                prev_loop = p.loop_count;
            }
        }
        if (speed >= 0 && speed <= 4) {
            DawdlePlan neg = dawdle_plan((int16_t)speed, -5000);
            DawdlePlan zero = dawdle_plan((int16_t)speed, 0);
            CHECK(neg.service == zero.service &&
                      neg.loop_count == zero.loop_count,
                  "dawdle speed %d negative elapsed != 0 (%d/%lld vs "
                  "%d/%lld)",
                  speed, (int)neg.service, (long long)neg.loop_count,
                  (int)zero.service, (long long)zero.loop_count);
        }
    }
    /* Pause never ticks, however long the frame. */
    CHECK(dawdle_plan(0, INT64_MAX / 2).loop_count == 1,
          "pause loop_count");
}

/* ---- MainLoop fixture with a real world on the tick hook --------- */

typedef struct {
    SimState sim;
    MemorySink sink;
    MainLoop loop;
    GameInputHandler input;
    World *world; /* borrowed; tick hook advances it */
    uint64_t ticks;
} Fixture;

static void fx_tick(void *ctx, int n) {
    Fixture *f = (Fixture *)ctx;
    if (f->world && n > 0) World_run_ticks(f->world, n);
    f->ticks += (uint64_t)(n > 0 ? n : 0);
}

static void fixture_init(Fixture *f, World *world) {
    memset(f, 0, sizeof *f);
    SimState_init(&f->sim);
    MemorySink_init(&f->sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    hooks.tick_world.fn = fx_tick;
    hooks.tick_world.ctx = f;
    MainLoop_init(&f->loop, &f->sim, MemorySink_as_sink(&f->sink),
                  &hooks);
    InputHooks ih;
    MainLoop_make_input_hooks(&f->loop, &ih);
    GameInputHandler_init(&f->input, &f->sim, &ih);
    MainLoop_bind_input(&f->loop, &f->input);
    f->world = world;
}
static void fixture_free(Fixture *f) {
    GameInputHandler_free(&f->input);
    MainLoop_free(&f->loop);
    MemorySink_free(&f->sink);
}

/* _RestartSimulation (11:0xac0a) resets _gLastDawdleTime
 * unconditionally (disassembly: dec depth; jne skips only the
 * SetTimer; _TickCount store at ac44..ac4f runs always).  A nested
 * stop/restart must therefore reset the cadence clock even though
 * the simulation is still stopped at depth 1. */
static void test_restart_resets_dawdle(void) {
    Fixture f;
    fixture_init(&f, NULL);
    f.loop.clock_ms = 55000; /* now = 1000 ticks */
    f.loop.last_dawdle_tick = 0;
    MainLoop_stop_simulation(&f.loop);
    MainLoop_stop_simulation(&f.loop);
    MainLoop_restart_simulation(&f.loop); /* depth 2 -> 1 */
    CHECK(f.loop.sim_stop_depth == 1, "depth after nested restart");
    CHECK(f.loop.last_dawdle_tick == 1000,
          "nested restart resets dawdle tick (got %lld)",
          (long long)f.loop.last_dawdle_tick);
    MainLoop_restart_simulation(&f.loop); /* depth 1 -> 0 */
    CHECK(f.loop.last_dawdle_tick == 1000, "final restart dawdle");
    /* Unbalanced restart: original dec is unconditional, depth goes
     * negative and a later single stop does not stop.  Faithful;
     * pinned so it is a documented choice, not an accident. */
    MainLoop_restart_simulation(&f.loop);
    CHECK(f.loop.sim_stop_depth == -1, "unbalanced restart depth");
    MainLoop_stop_simulation(&f.loop);
    CHECK(f.loop.sim_stop_depth == 0 &&
              !MainLoop_simulation_stopped(&f.loop),
          "stop after unbalanced restart (faithful original)");
    fixture_free(&f);
}

/* Cadence equivalence: drive MainLoop through different speed /
 * frame-split / pause sequences that execute the same total tick
 * count; the world checksum must equal the direct run.  Also the
 * 32-bit ms clock wrap must not stall or burst ticks. */
static void test_cadence_equivalence(World *base, int total) {
    uint64_t direct;
    {
        World w;
        World_init(&w);
        World_copy(&w, base);
        World_run_ticks(&w, total);
        direct = World_checksum(&w);
        World_free(&w);
    }
    /* Sequence A: speed 4, 34 ms frames. */
    /* Sequence B: speed 1, 340 ms frames + pause interludes +
     * speed changes.  Both run until >= total ticks, then the
     * direct comparison uses the exact executed count. */
    for (int seq = 0; seq < 3; ++seq) {
        World w;
        World_init(&w);
        World_copy(&w, base);
        Fixture f;
        fixture_init(&f, &w);
        if (seq == 0) {
            f.input.state.sim_speed = 4;
            while (f.ticks < (uint64_t)total)
                MainLoop_on_timer_frame(&f.loop, 34, true);
        } else if (seq == 1) {
            int frame = 0;
            while (f.ticks < (uint64_t)total && frame < 1000000) {
                ++frame;
                if (frame % 50 == 0) {
                    /* Pause for a simulated minute: no ticks. */
                    int16_t saved = f.input.state.sim_speed;
                    f.input.state.sim_speed = 0;
                    uint64_t before = f.ticks;
                    for (int i = 0; i < 20; ++i)
                        MainLoop_on_timer_frame(&f.loop, 3000, true);
                    CHECK(f.ticks == before,
                          "pause interlude ticked (%llu -> %llu)",
                          (unsigned long long)before,
                          (unsigned long long)f.ticks);
                    f.input.state.sim_speed = saved;
                }
                f.input.state.sim_speed =
                    (int16_t)(1 + (frame / 37) % 4);
                MainLoop_on_timer_frame(
                    &f.loop, (uint64_t)(frame % 3 == 0 ? 340 : 34),
                    true);
            }
        } else {
            /* Stop/restart nesting between frames. */
            f.input.state.sim_speed = 3;
            int frame = 0;
            while (f.ticks < (uint64_t)total && frame < 1000000) {
                ++frame;
                if (frame % 40 == 0) {
                    MainLoop_stop_simulation(&f.loop);
                    uint64_t before = f.ticks;
                    for (int i = 0; i < 10; ++i)
                        MainLoop_on_timer_frame(&f.loop, 1000, true);
                    CHECK(f.ticks == before,
                          "stopped frames ticked");
                    MainLoop_restart_simulation(&f.loop);
                }
                MainLoop_on_timer_frame(&f.loop, 34, true);
            }
        }
        World ref;
        World_init(&ref);
        World_copy(&ref, base);
        World_run_ticks(&ref, (int64_t)f.ticks);
        CHECK(World_checksum(&w) == World_checksum(&ref),
              "cadence seq %d checksum != direct %llu ticks", seq,
              (unsigned long long)f.ticks);
        if (f.ticks == (uint64_t)total)
            CHECK(World_checksum(&w) == direct, "cadence direct");
        World_free(&ref);
        fixture_free(&f);
        World_free(&w);
    }
    /* Clock wrap: start just before 2^32 ms, speed 3, 34 ms
     * frames.  Ticks must keep flowing at the same rate across
     * the wrap (no stall frame, no catch-up burst > 4). */
    {
        Fixture f;
        fixture_init(&f, NULL);
        f.input.state.sim_speed = 3;
        f.loop.clock_ms = (uint64_t)0xffffffffu - 34u * 10u;
        f.loop.last_dawdle_tick =
            (int64_t)(f.loop.clock_ms / 55u);
        uint64_t per_frame_max = 0;
        for (int i = 0; i < 40; ++i) {
            uint64_t before = f.ticks;
            MainLoop_on_timer_frame(&f.loop, 34, true);
            uint64_t got = f.ticks - before;
            if (got > per_frame_max) per_frame_max = got;
            CHECK(got >= 1, "wrap frame %d ticked %llu", i,
                  (unsigned long long)got);
        }
        CHECK(per_frame_max <= 4, "wrap burst %llu",
              (unsigned long long)per_frame_max);
        fixture_free(&f);
    }
}

/* ---- Tick-batch invariance + copy independence ------------------- */

static void test_tick_batch(World *base, int total) {
    World a, b, c;
    World_init(&a);
    World_init(&b);
    World_init(&c);
    World_copy(&a, base);
    World_copy(&b, base);
    World_copy(&c, base);
    World_run_ticks(&a, total);
    /* Split with 0 / negative no-op calls interleaved. */
    int done = 0;
    static const int splits[] = {1, 7, 0, 64, -5, 13, 128, 3};
    size_t si = 0;
    while (done < total) {
        int n = splits[si++ % (sizeof splits / sizeof *splits)];
        if (n > total - done) n = total - done;
        World_run_ticks(&b, n);
        if (n > 0) done += n;
    }
    for (int i = 0; i < total; ++i) World_run_tick(&c);
    CHECK(World_checksum(&a) == World_checksum(&b),
          "tick batch vs split checksum");
    CHECK(World_checksum(&a) == World_checksum(&c),
          "tick batch vs single checksum");
    CHECK(a.ticks_run == b.ticks_run && a.ticks_run == c.ticks_run,
          "ticks_run accounting %llu/%llu/%llu",
          (unsigned long long)a.ticks_run,
          (unsigned long long)b.ticks_run,
          (unsigned long long)c.ticks_run);
    /* Copy mid-run: both copies continue identically, and mutating
     * one does not touch the other (no shared storage). */
    World d;
    World_init(&d);
    World_copy(&d, &a);
    World_run_ticks(&a, 50);
    World_run_ticks(&d, 50);
    CHECK(World_checksum(&a) == World_checksum(&d),
          "copy-continue checksum");
    uint64_t before = World_checksum(&a);
    if (d.layers[kCellLo].size > 0) d.layers[kCellLo].data[0] ^= 0xff;
    if (d.zoo_protos.size > 0) d.zoo_protos.data[0].bytes[0] ^= 0xff;
    CHECK(World_checksum(&a) == before, "copy aliasing");
    World_free(&a);
    World_free(&b);
    World_free(&c);
    World_free(&d);
}

/* ---- Panel cycling between ticks + resource bounds --------------- */

#if defined(__linux__)
static long rss_kb(void) {
    FILE *fp = fopen("/proc/self/status", "r");
    if (!fp) return -1;
    char line[256];
    long v = -1;
    while (fgets(line, sizeof line, fp))
        if (sscanf(line, "VmRSS: %ld kB", &v) == 1) break;
    fclose(fp);
    return v;
}
static int fd_count(void) {
    /* opendir/readdir only: fopen-ing /proc/self/fd/N can block
     * on pipes.  The DIR itself adds one fd to both samples. */
    DIR *d = opendir("/proc/self/fd");
    if (!d) return -1;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL)
        if (e->d_name[0] != '.') ++n;
    closedir(d);
    return n;
}
#endif

static void test_panel_cycling(World *base) {
    World w, ref;
    World_init(&w);
    World_init(&ref);
    World_copy(&w, base);
    World_copy(&ref, base);
    Fixture f;
    fixture_init(&f, &w);
    Framebuffer fb;
    Framebuffer_init(&fb, 640, 480, 0);
    const int cycles = long_mode() ? 2000 : 200;
#if defined(__linux__)
    /* Warm up, then measure growth over the measured cycles. */
    for (int i = 0; i < 20; ++i) {
        MainLoop_open_panel(&f.loop, (MainPanel)(1 + i % 17));
        MainLoop_close_panel(&f.loop);
    }
    long rss0 = rss_kb();
    int fds0 = fd_count();
#endif
    for (int i = 0; i < cycles; ++i) {
        MainLoop_open_panel(&f.loop, (MainPanel)(1 + i % 17));
        (void)MainLoop_draw_active_panel(&f.loop, &fb, NULL, NULL,
                                         NULL);
        if (i % 7 == 0) MainLoop_close_panel(&f.loop);
        if (i % 25 == 0) World_run_ticks(&w, 4);
    }
    MainLoop_close_panel(&f.loop);
#if defined(__linux__)
    long rss1 = rss_kb();
    int fds1 = fd_count();
    printf("panel cycling: cycles=%d rss %ld -> %ld kB, fds %d -> %d\n",
           cycles, rss0, rss1, fds0, fds1);
    if (rss0 > 0 && rss1 > 0)
        CHECK(rss1 - rss0 < 8192, "RSS growth %ld kB over panel "
              "cycling", rss1 - rss0);
    CHECK(fds1 <= fds0, "fd growth %d -> %d", fds0, fds1);
#endif
    World_run_ticks(&ref, (int64_t)w.ticks_run -
                              (int64_t)base->ticks_run);
    CHECK(World_checksum(&w) == World_checksum(&ref),
          "panel cycling changed world trajectory");
    Framebuffer_free(&fb);
    fixture_free(&f);
    World_free(&w);
    World_free(&ref);
}

/* ---- Edit tools: stroke idempotence, reversal -------------------- */

static void test_edit_tools(void) {
    static const int artifact_tools[] = {0x17, 0x18, 0x19, 0x1b};
    for (size_t ti = 0; ti < sizeof artifact_tools / sizeof *artifact_tools;
         ++ti) {
        uint8_t lo[64] = {0}, pres[64] = {0}, an[64] = {0},
                pl[64] = {0};
        EditLayers L;
        EditLayers_init(&L);
        L.cell_lo.data = lo; L.cell_lo.size = 64;
        L.pres.data = pres; L.pres.size = 64;
        L.animal_cell.data = an; L.animal_cell.size = 64;
        L.plant_cell.data = pl; L.plant_cell.size = 64;
        L.cols = 8; L.rows = 8;
        EditToolGates g;
        EditToolGates_init(&g);
        /* Stroke repeat (drag over same cell) is idempotent. */
        EditStroke st;
        EditStroke_init(&st);
        CHECK(begin_edit_stroke(artifact_tools[ti], &L, 3, 3, &g,
                                &st) == EditApply_Applied,
              "artifact begin");
        CHECK(apply_edit_stroke(&st, &L, 3, 3, NULL) ==
                  EditApply_Applied,
              "artifact apply");
        uint8_t once = pres[27];
        /* State-idempotent; the repeat reports Blocked (cell
         * already holds the artifact, _DrawArtifact refusal). */
        EditApplyResult rep = apply_edit_stroke(&st, &L, 3, 3, NULL);
        CHECK((rep == EditApply_Applied || rep == EditApply_Blocked) &&
                  pres[27] == once,
              "artifact stroke repeat idempotent");
        /* Click again (new stroke) erases: full reversal. */
        CHECK(apply_edit_tool_once(artifact_tools[ti], &L, 3, 3, &g,
                                   NULL) == EditApply_Erased &&
                  pres[27] == 0,
              "artifact click-toggle reversal");
        /* Gate off: no change. */
        g.rocks = g.food = g.mutagen = g.poison = false;
        CHECK(apply_edit_tool_once(artifact_tools[ti], &L, 3, 3, &g,
                                   NULL) == EditApply_GateOff &&
                  pres[27] == 0,
              "artifact gate off");
    }
    /* Water: stroke repeat idempotent; click-toggle erases the
     * water bits but leaves the altitude nibble the paint set
     * (pres 0x08).  Documented as-is: whether the original
     * restores altitude on erase is oracle-needed (notes). */
    {
        uint8_t lo[64] = {0}, pres[64] = {0}, an[64] = {0},
                pl[64] = {0};
        EditLayers L;
        EditLayers_init(&L);
        L.cell_lo.data = lo; L.cell_lo.size = 64;
        L.pres.data = pres; L.pres.size = 64;
        L.animal_cell.data = an; L.animal_cell.size = 64;
        L.plant_cell.data = pl; L.plant_cell.size = 64;
        L.cols = 8; L.rows = 8;
        EditToolGates g;
        EditToolGates_init(&g);
        EditStroke st;
        EditStroke_init(&st);
        CHECK(begin_edit_stroke(0x16, &L, 3, 3, &g, &st) ==
                  EditApply_Applied,
              "water begin");
        apply_edit_stroke(&st, &L, 3, 3, NULL);
        uint8_t lo1 = lo[27], pres1 = pres[27];
        apply_edit_stroke(&st, &L, 3, 3, NULL);
        CHECK(lo[27] == lo1 && pres[27] == pres1,
              "water stroke repeat idempotent");
        CHECK(apply_edit_tool_once(0x16, &L, 3, 3, &g, NULL) ==
                  EditApply_Erased,
              "water erase");
        CHECK((lo[27] & 0xc0) == 0, "water bits erased");
        CHECK(pres[27] == 0x08,
              "water erase leaves altitude nibble (documented, "
              "oracle-needed) got %02x", pres[27]);
        /* Out-of-bounds and unknown tools change nothing. */
        uint8_t snap_lo[64], snap_pres[64];
        memcpy(snap_lo, lo, 64);
        memcpy(snap_pres, pres, 64);
        CHECK(apply_edit_tool_once(0x16, &L, -1, 3, &g, NULL) ==
                  EditApply_OutOfBounds,
              "water OOB");
        CHECK(apply_edit_tool_once(99, &L, 3, 3, &g, NULL) ==
                  EditApply_NotEditTool,
              "unknown tool");
        CHECK(memcmp(snap_lo, lo, 64) == 0 &&
                  memcmp(snap_pres, pres, 64) == 0,
              "rejected edits changed layers");
    }
}

/* ---- Audio queue bounds under storm ------------------------------ */

static void test_audio_storm(void) {
    MemorySink sink;
    MemorySink_init(&sink, 22050, 1);
    SoundPlayer p;
    SoundPlayer_init(&p, MemorySink_as_sink(&sink));
    PcmBuffer b;
    PcmBuffer_init(&b);
    b.sample_rate = 22050;
    b.channels = 1;
    SL_VEC_RESIZE(b.samples, 22050); /* 1 s */
    int accepted = 0;
    const int storm = long_mode() ? 50000 : 5000;
    for (int i = 0; i < storm; ++i)
        if (SoundPlayer_enqueue(&p, &b, SoundPlayMode_Queue))
            ++accepted;
    size_t queued = SoundPlayer_queued_frames(&p);
    printf("audio storm: %d enqueues, %d accepted, %zu frames "
           "queued\n", storm, accepted, queued);
    CHECK(queued <= (size_t)16 * 1024 * 1024,
          "queue bound exceeded: %zu", queued);
    CHECK(accepted < storm, "storm excess must drop");
    size_t written = SoundPlayer_advance_time_ms(&p, 16);
    CHECK(written > 0 && SoundPlayer_queued_frames(&p) ==
                             queued - written,
          "advance accounting %zu -> %zu (wrote %zu)", queued,
          SoundPlayer_queued_frames(&p), written);
    /* Replace mode collapses the storm to one buffer. */
    CHECK(SoundPlayer_enqueue(&p, &b, SoundPlayMode_Replace),
          "replace enqueue");
    CHECK(SoundPlayer_queued_frames(&p) == 22050,
          "replace queue %zu", SoundPlayer_queued_frames(&p));
    /* Flush drains exactly. */
    CHECK(SoundPlayer_flush(&p) == 22050 &&
              SoundPlayer_queued_frames(&p) == 0 &&
              !SoundPlayer_playing(&p),
          "flush drains");
    SoundPlayer_free(&p);
    PcmBuffer_free(&b);
    MemorySink_free(&sink);
}

/* ---- Numeric extremes -------------------------------------------- */

static void test_numeric_extremes(World *base, int ticks) {
    /* Physics exponents at field limits: ticks must not UB/crash
     * (run under ASan/UBSan in long mode) and state stays finite
     * in the structural sense (checksum computable, ticks_run
     * advances exactly).  Values are port-state extremes, not
     * claimed original-reachable. */
    static const struct {
        int16_t mutation, gestation, sun;
        int32_t ticks_exp, days_exp;
    } cases[] = {
        {0, 0, 0, 5, 6},          /* baseline-ish */
        {32767, 32767, 32767, 5, 6},
        {-32768, -32768, -32768, 5, 6},
        {30, 30, 1, 0, 0},
        {-30, -30, -1, 10, 10},
        {15, -15, 100, 5, 6},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; ++i) {
        World w;
        World_init(&w);
        World_copy(&w, base);
        w.state.gMutationExp = cases[i].mutation;
        w.state.gGestationCostExp = cases[i].gestation;
        w.state.gSunFactor = cases[i].sun;
        w.state.gTicksPerDayExp = cases[i].ticks_exp;
        w.state.gDaysPerYearExp = cases[i].days_exp;
        uint64_t t0 = w.ticks_run;
        World_run_ticks(&w, ticks);
        CHECK(w.ticks_run - t0 == (uint64_t)ticks,
              "extreme case %zu ticks_run", i);
        (void)World_checksum(&w);
        World_free(&w);
    }
    /* Map-size extremes (synthetic): 1x1, 1x512, 512x1, and a
     * large map; tick + checksum + copy. */
    static const int dims[][2] = {{1, 1}, {1, 512}, {512, 1},
                                  {256, 512}};
    for (size_t i = 0; i < sizeof dims / sizeof *dims; ++i) {
        World w;
        World_init(&w);
        SlString err;
        sl_string_init(&err);
        LoadOptions opt;
        LoadOptions_init(&opt);
        bool ok = make_empty_world(dims[i][0], dims[i][1], &w, &err,
                                   &opt);
        CHECK(ok, "empty world %dx%d: %s", dims[i][0], dims[i][1],
              sl_string_cstr(&err));
        if (ok) {
            World_run_ticks(&w, 64);
            World c;
            World_init(&c);
            World_copy(&c, &w);
            CHECK(World_checksum(&c) == World_checksum(&w),
                  "empty %dx%d copy checksum", dims[i][0],
                  dims[i][1]);
            World_free(&c);
        }
        LoadOptions_free(&opt);
        sl_string_free(&err);
        World_free(&w);
    }
    /* Invalid map sizes rejected, not crash. */
    {
        World w;
        World_init(&w);
        SlString err;
        sl_string_init(&err);
        LoadOptions opt;
        LoadOptions_init(&opt);
        CHECK(!make_empty_world(0, 10, &w, &err, &opt), "0 rows");
        CHECK(!make_empty_world(10, -3, &w, &err, &opt), "neg cols");
        CHECK(!make_empty_world(100000, 100000, &w, &err, &opt),
              "huge map rejected");
        LoadOptions_free(&opt);
        sl_string_free(&err);
        World_free(&w);
    }
}

/* ---- Locale / encoding ------------------------------------------- */

static void test_locale(World *base) {
    /* Data Log filename sanitising: non-ASCII bytes become '_'
     * per byte, 8.3 truncation (DOS-era _AddFileExt behaviour,
     * pinned as-is). */
    static const struct {
        const char *in, *want;
    } names[] = {
        {"caf\xc3\xa9", "caf__.DTL"},
        {"\xe2\x82\xac\xe2\x82\xac", "______.DTL"},
        {"a/b", "a_b.DTL"},
        {"verylongname", "verylong.DTL"},
        {"plain", "plain.DTL"},
    };
    for (size_t i = 0; i < sizeof names / sizeof *names; ++i) {
        SlString out;
        sl_string_init(&out);
        bool ok = dump_data_log_sanitise_filename(names[i].in, NULL,
                                                  &out);
        CHECK(ok && strcmp(sl_string_cstr(&out), names[i].want) == 0,
              "sanitise case %zu -> %s", i, sl_string_cstr(&out));
        sl_string_free(&out);
    }
    /* Non-ASCII species name: initialize, save, reload; name bytes
     * preserved up to the 15-byte cap (byte truncation may split a
     * UTF-8 sequence -- pinned/documented, original is byte-based). */
    if (base->has_lif_base) {
        World w;
        World_init(&w);
        World_copy(&w, base);
        const char *name = "caf\xc3\xa9-\xe2\x82\xac\xe2\x82\xac"
                           "\xe2\x82\xac\xe2\x82\xac"; /* >15 bytes */
        size_t idx = w.animal_records.size;
        if (idx < 32) {
            uint8_t *proto = World_initialize_species(
                &w, true, (int16_t)idx, name);
            CHECK(proto != NULL, "initialize non-ascii species");
            SlBytes saved;
            sl_bytes_init(&saved);
            SlString err;
            sl_string_init(&err);
            LifSaveOptions sopt;
            LifSaveOptions_init(&sopt);
            bool ok = World_save_lif(&w, &saved, &sopt, &err);
            CHECK(ok, "save with non-ascii name: %s",
                  sl_string_cstr(&err));
            if (ok) {
                World w2;
                World_init(&w2);
                LoadOptions opt;
                LoadOptions_init(&opt);
                bool lok = load_world_from_lif_bytes(&saved, &w2,
                                                     &err, &opt);
                CHECK(lok, "reload non-ascii save: %s",
                      sl_string_cstr(&err));
                if (lok) {
                    /* Save->load->save byte stability. */
                    SlBytes saved2;
                    sl_bytes_init(&saved2);
                    CHECK(World_save_lif(&w2, &saved2, &sopt, &err),
                          "re-save");
                    CHECK(saved.size == saved2.size &&
                              memcmp(saved.data, saved2.data,
                                     saved.size) == 0,
                          "save/load/save byte-identical (%zu vs %zu)",
                          saved.size, saved2.size);
                    sl_bytes_free(&saved2);
                }
                LoadOptions_free(&opt);
                World_free(&w2);
            }
            LifSaveOptions_free(&sopt);
            sl_string_free(&err);
            sl_bytes_free(&saved);
        }
        World_free(&w);
    }
}

/* ---- Disc world loading ------------------------------------------ */

static bool load_named(const char *disc_dir, const char *name,
                       World *out) {
    static const char *fmts[] = {"SIMLIFE/GAMES/%s.LIF",
                                 "GAMES/%s.LIF", "%s.LIF"};
    LoadOptions opt;
    LoadOptions_init(&opt);
    SlString err;
    sl_string_init(&err);
    bool ok = false;
    for (size_t i = 0; i < sizeof fmts / sizeof *fmts && !ok; ++i) {
        char rel[128], path[1024];
        snprintf(rel, sizeof rel, fmts[i], name);
        if (!sl_path_join(path, sizeof path, disc_dir, rel)) continue;
        ok = load_world(path, out, &err, &opt);
    }
    sl_string_free(&err);
    LoadOptions_free(&opt);
    return ok;
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0); /* _IOLBF size 0: MSVC invalid-param */
    test_dawdle_properties(); test_restart_resets_dawdle(); test_edit_tools(); test_audio_storm();

    /* Synthetic base world for the metamorphic core. */
    World synth;
    World_init(&synth);
    {
        SlString err;
        sl_string_init(&err);
        LoadOptions opt;
        LoadOptions_init(&opt);
        opt.seed.has = true;
        opt.seed.value = 42;
        bool ok = make_empty_world(32, 64, &synth, &err, &opt);
        CHECK(ok, "synthetic world: %s", sl_string_cstr(&err));
        LoadOptions_free(&opt);
        sl_string_free(&err);
        if (!ok) {
            printf("session21_sweep1: %d checks, %d failures\n",
                   checks, failures);
            return 1;
        }
    }
    const int total = long_mode() ? 2000 : 300;
    test_tick_batch(&synth, total);
    test_cadence_equivalence(&synth, total);
    test_panel_cycling(&synth);
    test_numeric_extremes(&synth, long_mode() ? 256 : 64);
    test_locale(&synth);
    World_free(&synth);

    /* Disc worlds: same metamorphic core on real data. */
    if (argc > 1) {
        static const char *worlds[] = {"BREMSBIZ", "ECONOMIC",
                                       "SALMONRU", "SIMCITYE",
                                       "SIMOFFIC", "SOCIALLE"};
        for (size_t i = 0; i < sizeof worlds / sizeof *worlds; ++i) {
            World w;
            World_init(&w);
            if (!load_named(argv[1], worlds[i], &w)) {
                CHECK(false, "load %s", worlds[i]);
                World_free(&w);
                continue;
            }
            int t = long_mode() ? 1000 : 200;
            if (strcmp(worlds[i], "SOCIALLE") == 0 && !long_mode())
                t = 64;
            test_tick_batch(&w, t);
            if (i == 0) {
                test_cadence_equivalence(&w, t);
                test_panel_cycling(&w);
                /* Disc extremes: few ticks -- ticks/day=1 + days/year=1
                 * runs the yearly scramble every tick and the
                 * population explodes (case 3); 8 ticks already
                 * exercises the paths under sanitizers. */
                test_numeric_extremes(&w, long_mode() ? 32 : 8);
                test_locale(&w);
                /* Canonical checksum pin. */
                World c;
                World_init(&c);
                World_copy(&c, &w);
                World_run_ticks(&c, 64);
                CHECK(World_checksum(&c) ==
                          0x81bc66b03e2a054dull /* sweep 2: loaded next-ID = count */,
                      "BREMSBIZ 64t checksum %016llx",
                      (unsigned long long)World_checksum(&c));
                World_free(&c);
            }
            World_free(&w);
        }
    }
    printf("session21_sweep1: %d checks, %d failures\n", checks,
           failures);
    return failures ? 1 : 0;
}
