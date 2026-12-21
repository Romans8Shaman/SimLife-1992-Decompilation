/* Session 17 bughunt regression tests.  Synthetic fixtures only;
 * no original data.  Each section names the hunt that found it. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* setenv */
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio_sdl.h"
#include "engine_loops.h"
#include "midi.h"
#include "platform.h"
#include "shim/win16_shim.h"
#include "sound.h"
#include "synth.h"
#include "c_util.h"
#include "world.h"
#include "input_handlers.h"
#include "daily.h"
#include "engine.h"
#include "genome.h"
#include "lifetutor.h"
#include "sim_one.h"
#include "sim_two.h"
#include "main_loop.h"
#include <time.h>
#ifdef _WIN32
#include <direct.h>
#else
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

static int checks = 0;
static int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        ++checks;                                                       \
        if (!(cond)) {                                                  \
            ++failures;                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
        }                                                               \
    } while (0)

/* Minimal SMF builder: one track, caller supplies event bytes. */
static size_t put_vlq(uint8_t *out, uint32_t v) {
    uint8_t tmp[4];
    int n = 0;
    tmp[n++] = (uint8_t)(v & 0x7f);
    v >>= 7;
    while (v) {
        tmp[n++] = (uint8_t)(0x80 | (v & 0x7f));
        v >>= 7;
    }
    for (int i = 0; i < n; ++i) out[i] = tmp[n - 1 - i];
    return (size_t)n;
}

typedef struct {
    uint8_t data[65536];
    size_t size;
} TrackBuf;

static void tb_vlq(TrackBuf *t, uint32_t v) {
    t->size += put_vlq(t->data + t->size, v);
}
static void tb_bytes(TrackBuf *t, const uint8_t *b, size_t n) {
    memcpy(t->data + t->size, b, n);
    t->size += n;
}
static void tb_tempo(TrackBuf *t, uint32_t delta, uint32_t usec) {
    const uint8_t ev[6] = {0xff, 0x51, 0x03, (uint8_t)(usec >> 16),
                           (uint8_t)(usec >> 8), (uint8_t)usec};
    tb_vlq(t, delta);
    tb_bytes(t, ev, sizeof ev);
}
static void tb_note_on(TrackBuf *t, uint32_t delta) {
    const uint8_t ev[3] = {0x90, 60, 100};
    tb_vlq(t, delta);
    tb_bytes(t, ev, sizeof ev);
}
static void tb_eot(TrackBuf *t, uint32_t delta) {
    const uint8_t ev[3] = {0xff, 0x2f, 0x00};
    tb_vlq(t, delta);
    tb_bytes(t, ev, sizeof ev);
}

/* Render mono, no tail; returns frame count or -1 on failure. */
static long render_frames(const TrackBuf *track, int tpq, int rate,
                          double max_seconds) {
    uint8_t smf[65536 + 32];
    size_t n = 0;
    memcpy(smf + n, "MThd", 4);
    n += 4;
    smf[n++] = 0; smf[n++] = 0; smf[n++] = 0; smf[n++] = 6;
    smf[n++] = 0; smf[n++] = 0; /* format 0 */
    smf[n++] = 0; smf[n++] = 1; /* one track */
    smf[n++] = (uint8_t)(tpq >> 8);
    smf[n++] = (uint8_t)tpq;
    memcpy(smf + n, "MTrk", 4);
    n += 4;
    smf[n++] = (uint8_t)(track->size >> 24);
    smf[n++] = (uint8_t)(track->size >> 16);
    smf[n++] = (uint8_t)(track->size >> 8);
    smf[n++] = (uint8_t)track->size;
    memcpy(smf + n, track->data, track->size);
    n += track->size;
    Smf parsed = parse_smf(sound_byte_span(smf, n));
    if (!parsed.ok) {
        Smf_free(&parsed);
        return -1;
    }
    MidiRenderOptions options;
    MidiRenderOptions_init(&options);
    options.sample_rate = rate;
    options.max_seconds = max_seconds;
    MidiRenderResult r = render_smf_to_pcm(&parsed, &options);
    Smf_free(&parsed);
    long frames = r.ok ? (long)r.pcm.samples.size : -1;
    MidiRenderResult_free(&r);
    return frames;
}

/* Hunt 1: tick->frame conversion must stay exact (remainder
 * carried across tempo spans, round-to-nearest) after replacing
 * the 1e5-tick chunk loop with closed-form mul/div.  Expected
 * values computed with exact integer arithmetic. */
static void test_tick_to_frame_exact(void) {
    TrackBuf t;
    /* A: default tempo, delta past the old chunk size. */
    t.size = 0;
    tb_note_on(&t, 0);
    tb_eot(&t, 1000003);
    CHECK(render_frames(&t, 96, 1000, 0) == 5208349L);
    /* B: two tempo spans. */
    t.size = 0;
    tb_tempo(&t, 0, 250000);
    tb_note_on(&t, 0);
    tb_tempo(&t, 123457, 1000000);
    tb_eot(&t, 987654 - 123457);
    CHECK(render_frames(&t, 96, 1000, 0) == 9323555L);
    /* D: remainder exactly half the denominator rounds up. */
    t.size = 0;
    tb_note_on(&t, 0);
    tb_eot(&t, 1);
    CHECK(render_frames(&t, 1000, 1000, 0) == 1L);
    /* E: max PPQ, minimum tempo, max rate. */
    t.size = 0;
    tb_tempo(&t, 0, 1);
    tb_note_on(&t, 0);
    tb_eot(&t, 10000000);
    CHECK(render_frames(&t, 32767, 192000, 0) == 59L);
    /* F: same-tick tempos, last wins. */
    t.size = 0;
    tb_tempo(&t, 0, 400000);
    tb_tempo(&t, 0, 600000);
    tb_note_on(&t, 0);
    tb_tempo(&t, 50000, 300000);
    tb_eot(&t, 150000);
    CHECK(render_frames(&t, 480, 22050, 0) == 3445313L);
}

/* Hunt 1: a 14 KB crafted SMF of maximum delta-times hung the
 * renderer >30 s (per-event chunk loop) even with a 0.25 s cap,
 * and uncapped it declared ~6e16 frames.  Capped must render the
 * cap promptly; uncapped must fail cleanly, not abort/hang. */
static void test_huge_delta_render(void) {
    TrackBuf t;
    t.size = 0;
    for (int i = 0; i < 2000; ++i) tb_note_on(&t, 0x0fffffffu);
    tb_eot(&t, 0);
    /* 0.25 s at 22050 Hz, rounded to nearest frame. */
    CHECK(render_frames(&t, 96, 22050, 0.25) == 5513L);
    CHECK(render_frames(&t, 96, 22050, 0) == -1L);
}

/* Hunt 2 (lift-vs-binary audit): regression tests for the four
 * proven mismatches.  Expected values hand-computed from the
 * disassembly cited in notes/session17_bughunt2.md. */
static void put16(uint8_t *p, size_t off, uint16_t v) {
    p[off] = (uint8_t)v;
    p[off + 1] = (uint8_t)(v >> 8);
}
static uint16_t get16(const uint8_t *p, size_t off) {
    return (uint16_t)(p[off] | (p[off + 1] << 8));
}
static uint8_t *inner_of_cb(void *ctx, uint8_t *member) {
    (void)member;
    return (uint8_t *)ctx;
}

static void test_hunt2_lift_fixes(void) {
    /* _GetAnimalAgeParams: unsigned __aFuldiv for out_a. */
    {
        uint8_t rec[0x40] = {0}, inner[0x40] = {0};
        rec[0x21] = 0xff;
        inner[0x29] = 128;
        int32_t a = 0, b = 0, c = 0;
        get_animal_age_params(rec, inner, 8, &a, &b, &c);
        /* base = (int16)(0xff00) = -256; out_a is the unsigned
         * quotient ((uint32)-256 * 14) / 10. */
        CHECK(a == 429496371);
        CHECK(b == 16777088);
        CHECK(c == -256);
    }
    /* _TryToMoochFood: 32-bit surplus/need, ratio 0 -> 1. */
    {
        uint8_t me[0x26] = {0}, mate[0x26] = {0};
        uint8_t mate_inner[58] = {0};
        EngineLoopHooks hooks;
        EngineLoopHooks_init(&hooks);
        hooks.inner_of.fn = inner_of_cb;
        hooks.inner_of.ctx = mate_inner;
        /* Surplus 60000 (> int16 max) must transfer. */
        me[0x1c] = 255;
        put16(me, 0x0e, 50);
        put16(mate, 0x0e, 50);
        put16(mate, 0x0c, 60000);
        share_food_transfer(me, mate, &hooks);
        CHECK(get16(me, 0x0c) == 60000);
        CHECK(get16(mate, 0x0c) == 0);
        /* Need 65280 (> int16 max), ratio 64: take 32640. */
        memset(me, 0, sizeof me);
        me[0x1c] = 255;
        put16(me, 0x0e, 50);
        put16(mate, 0x0e, 100);
        put16(mate, 0x0c, 60000);
        share_food_transfer(me, mate, &hooks);
        CHECK(get16(me, 0x0c) == 65280);
        CHECK(get16(mate, 0x0c) == 27360);
        /* Ratio (1<<5)/100 = 0 clamps to 1: scaled = surplus. */
        memset(me, 0, sizeof me);
        me[0x1c] = 10;
        put16(me, 0x0c, 2000);
        put16(me, 0x0e, 100);
        put16(mate, 0x0e, 1);
        put16(mate_inner, 0x0a, 400);
        put16(mate, 0x0c, 500);
        share_food_transfer(me, mate, &hooks);
        CHECK(get16(me, 0x0c) == 2003);
        CHECK(get16(mate, 0x0c) == 400);
    }
    /* _MutatePlantGenome: negative sloppy offset sum caps to
     * 0xff (unsigned 16-bit cmp), same as radiation 255. */
    {
        EngineLoopState s;
        EngineLoopState_init(&s);
        s.mutation_exp = 4;
        s.replicate_sloppy = 1;
        s.replicate_error_offset = -10;
        uint8_t genes_a[10] = {0}, genes_b[10] = {0};
        genes_a[4] = genes_b[4] = 10;
        SimRng rng_a, rng_b;
        SimRng_init(&rng_a);
        SimRng_init(&rng_b);
        SimRng_set_srand_seed(&rng_a, 12345);
        SimRng_set_srand_seed(&rng_b, 12345);
        mutate_plant_genome(&s, genes_a, 5, &rng_a);
        s.replicate_sloppy = 0;
        mutate_plant_genome(&s, genes_b, 255, &rng_b);
        CHECK(memcmp(genes_a, genes_b, sizeof genes_a) == 0);
    }
    /* _DoAnimalMoveNRG: edge validation rejects nx == cols_m1. */
    {
        EngineLoopState s;
        EngineLoopState_init(&s);
        s.cols = 8;
        s.cols_m1 = 7;
        s.cols_p1 = 9;
        s.rows_m1 = 7;
        s.cols_exp = 3;
        s.num_cells = 64;
        {
            static const uint8_t table[8] = {1, 2, 4, 8,
                                             16, 32, 64, 128};
            memcpy(s.direction_bit_table, table, sizeof table);
        }
        s.nabes_edge = 7;         /* on the top edge */
        s.nabes_no_animal = 8;    /* only east is animal-free */
        s.nabes_empty = 8;
        s.nabes_land = 8;
        s.nabes_not_cliff_alt = 8;
        s.sim_tick_move_gene_bits = 1;  /* walk */
        s.walk_cost = 22;
        s.move_mode_nrg[2] = 22;
        s.available_nrg = 100;
        uint8_t pres[64] = {0}, lo[64] = {0}, plant[64] = {0};
        uint8_t animal[64] = {0}, trail[64] = {0};
        CellLayers view;
        CellLayers_init(&view);
        view.pres.p = pres; view.pres.n = 64;
        view.cell_lo.p = lo; view.cell_lo.n = 64;
        view.plant_cell.p = plant; view.plant_cell.n = 64;
        view.animal_cell.p = animal; view.animal_cell.n = 64;
        view.trail.p = trail; view.trail.n = 64;
        uint8_t member[0x26] = {0}, inner[58] = {0};
        inner[0x2b] = 4;  /* retry offsets cycle all directions */
        s.sim_tick_animal_ptr = inner;
        EngineLoopHooks hooks;
        EngineLoopHooks_init(&hooks);
        SimRng rng;
        SimRng_init(&rng);
        SimRng_set_srand_seed(&rng, 7);
        /* East from (6,1) to (7,1): nx == cols_m1, rejected. */
        CHECK(!do_animal_move_nrg(&s, 14, member, 6, 1, 2, &view,
                                  &rng, &hooks));
        CHECK(s.available_nrg == 100);
        /* East from (5,1) to (6,1): nx < cols_m1, accepted. */
        CHECK(do_animal_move_nrg(&s, 13, member, 5, 1, 2, &view,
                                 &rng, &hooks));
        CHECK(s.available_nrg == 78);
        CHECK(get16(inner, 0) == 6);
    }
}

/* ---- Hunt 3: platform/timing ------------------------------------ */

static PlatformEvent hunt3_event(PlatformEventType type, int x) {
    PlatformEvent e;
    PlatformEvent_init(&e);
    e.type = type;
    e.x = x;
    return e;
}

static void test_hunt3_queue_bounds(void) {
    /* Never-empty queue: 200k pop/push pairs with 2 pending must
     * not grow the backing vector without bound (was ~58 MB at
     * 1M pairs), and FIFO order must survive compaction. */
    PlatformEventQueue q;
    PlatformEventQueue_init(&q);
    PlatformEvent e = hunt3_event(PlatformEventType_KeyDown, 0);
    PlatformEventQueue_push(&q, &e);
    e = hunt3_event(PlatformEventType_KeyDown, 1);
    PlatformEventQueue_push(&q, &e);
    for (int i = 2; i < 200000; ++i) {
        PlatformEvent out;
        CHECK(PlatformEventQueue_pop(&q, &out));
        CHECK(out.x == i - 2);
        e = hunt3_event(PlatformEventType_KeyDown, i);
        PlatformEventQueue_push(&q, &e);
    }
    CHECK(PlatformEventQueue_size(&q) == 2);
    CHECK(q.queue_.cap < 8192);
    PlatformEventQueue_free(&q);

    /* Mouse-move coalescing: a motion flood collapses to the
     * latest move; interleaved buttons are never dropped. */
    PlatformEventQueue_init(&q);
    for (int i = 0; i < 10000; ++i) {
        e = hunt3_event(PlatformEventType_MouseMove, i);
        PlatformEventQueue_push(&q, &e);
    }
    CHECK(PlatformEventQueue_size(&q) == 1);
    e = hunt3_event(PlatformEventType_MouseDown, 7);
    PlatformEventQueue_push(&q, &e);
    e = hunt3_event(PlatformEventType_MouseMove, 8);
    PlatformEventQueue_push(&q, &e);
    e = hunt3_event(PlatformEventType_MouseMove, 9);
    PlatformEventQueue_push(&q, &e);
    CHECK(PlatformEventQueue_size(&q) == 3);
    {
        PlatformEvent out;
        CHECK(PlatformEventQueue_pop(&q, &out) &&
              out.type == PlatformEventType_MouseMove && out.x == 9999);
        CHECK(PlatformEventQueue_pop(&q, &out) &&
              out.type == PlatformEventType_MouseDown && out.x == 7);
        CHECK(PlatformEventQueue_pop(&q, &out) &&
              out.type == PlatformEventType_MouseMove && out.x == 9);
    }
    PlatformEventQueue_free(&q);
}

static void test_hunt3_timer_and_modifiers(void) {
    /* Deadline saturation instead of wrap. */
    PlatformTimer t;
    PlatformTimer_init(&t);
    PlatformTimer_start(&t, UINT64_MAX - 10, 34);
    CHECK(PlatformTimer_deadline_ms(&t) == UINT64_MAX);
    CHECK(!PlatformTimer_poll(&t, UINT64_MAX - 5));
    CHECK(PlatformTimer_poll(&t, UINT64_MAX));
    CHECK(!PlatformTimer_running(&t)); /* no next deadline */
    /* Ordinary cadence unchanged: absolute deadlines, catch-up. */
    PlatformTimer_start(&t, 1000, 34);
    CHECK(!PlatformTimer_poll(&t, 1033));
    CHECK(PlatformTimer_poll(&t, 1034));
    CHECK(PlatformTimer_deadline_ms(&t) == 1068);
    CHECK(PlatformTimer_poll(&t, 1200));
    CHECK(PlatformTimer_deadline_ms(&t) == 1102);

    /* Only key/char/mouse events carry modifiers; timer/resize/
     * quit/focus feeding cleared Shift/Ctrl/Alt in main. */
    CHECK(platform_event_carries_modifiers(PlatformEventType_KeyDown));
    CHECK(platform_event_carries_modifiers(PlatformEventType_MouseMove));
    CHECK(platform_event_carries_modifiers(PlatformEventType_Char));
    CHECK(!platform_event_carries_modifiers(PlatformEventType_Timer));
    CHECK(!platform_event_carries_modifiers(PlatformEventType_Resize));
    CHECK(!platform_event_carries_modifiers(PlatformEventType_Quit));
    CHECK(!platform_event_carries_modifiers(PlatformEventType_FocusLost));
    CHECK(!platform_event_carries_modifiers(
        PlatformEventType_FocusGained));
    /* Focus events translate to no Win16 message (main handles). */
    PlatformEvent e = hunt3_event(PlatformEventType_FocusLost, 0);
    PlatformTranslatedInput tr =
        translate_event(&e, PlatformBackend_Sdl);
    CHECK(tr.message == 0);
}

static void test_hunt3_audio_sink_guards(void) {
    /* Invalid params rejected before arithmetic/device open
     * (INT_MAX rate overflowed sample_rate * 2 pre-fix). */
    SdlPcmSink sink;
    SdlPcmSink_init(&sink, 0, 1, 0);
    CHECK(!SdlPcmSink_ok(&sink));
    CHECK(SdlPcmSink_error(&sink)[0] != '\0');
    SdlPcmSink_free(&sink);
    SdlPcmSink_init(&sink, 22050, 99, 0);
    CHECK(!SdlPcmSink_ok(&sink));
    SdlPcmSink_free(&sink);
    SdlPcmSink_init(&sink, -5, 1, 0);
    CHECK(!SdlPcmSink_ok(&sink));
    SdlPcmSink_free(&sink);

    if (!sdl_audio_available()) return;
#ifdef _WIN32
    _putenv_s("SDL_AUDIODRIVER", "dummy");
#else
    setenv("SDL_AUDIODRIVER", "dummy", 1);
#endif
    SlString err;
    sl_string_init(&err);
    SdlPcmSink *dev = create_sdl_pcm_sink(22050, 1, &err);
    if (!dev) {
        printf("hunt3: SDL dummy sink unavailable: %s\n",
               sl_string_cstr(&err));
        sl_string_free(&err);
        return;
    }
    static int16_t buf[1024];
    /* 2^31+100 frames: byte count truncated to 200 pre-fix and
     * the write was accepted with a lying frames_written. */
    PcmFrameSpan huge = {buf, (size_t)2147483748u};
    CHECK(!SdlPcmSink_write(dev, huge));
    CHECK(SdlPcmSink_frames_written(dev) == 0);
    PcmFrameSpan small = {buf, 1000};
    CHECK(SdlPcmSink_write(dev, small));
    CHECK(SdlPcmSink_frames_written(dev) == 1000);
    SdlPcmSink_destroy(dev);
    sl_string_free(&err);
}

static void test_hunt3_sound_player_queue_bounds(void) {
    /* Continuous playback: keep a 2-buffer backlog, enqueue
     * 16 frames and advance 2 ms (16 frames at 8000 Hz) per
     * iteration -- queue never empties, head advances steadily,
     * and the backing vector must stay bounded (hunt 3). */
    PcmSink *null_sink = NullSink_create(8000, 1);
    CHECK(null_sink != NULL);
    if (!null_sink) return;
    SoundPlayer player;
    SoundPlayer_init(&player, null_sink);
    PcmBuffer tone;
    PcmBuffer_init(&tone);
    tone.sample_rate = 8000;
    tone.channels = 1;
    SL_VEC_RESIZE(tone.samples, 16);
    for (size_t i = 0; i < tone.samples.size; ++i)
        tone.samples.data[i] = 500;
    CHECK(SoundPlayer_enqueue(&player, &tone, SoundPlayMode_Queue));
    CHECK(SoundPlayer_enqueue(&player, &tone, SoundPlayMode_Queue));
    for (int i = 0; i < 5000; ++i) {
        CHECK(SoundPlayer_enqueue(&player, &tone,
                                  SoundPlayMode_Queue));
        SoundPlayer_advance_time_ms(&player, 2);
    }
    CHECK(SoundPlayer_playing(&player));
    CHECK(player.queue_.size < 256);
    CHECK(SoundPlayer_total_frames_played(&player) == 80000);
    PcmBuffer_free(&tone);
    SoundPlayer_free(&player);
    PcmSink_destroy(null_sink);
}


/* Hunt 4 (resource lifecycle): shim handle/state cleanup over
 * repeated create/destroy cycles.  Growth itself is measured
 * by the /tmp cycle harness (notes/session17_bughunt4.md);
 * these checks pin the observable cleanup semantics. */
static Hwnd g_hunt4_dlg;
static Win16_Bool hunt4_dlg_proc(Hwnd dlg, Word msg, Word wp,
                                Win16_Long lp) {
    (void)wp; (void)lp;
    if (msg == kWmInitDialog) {
        g_hunt4_dlg = dlg;
        Win16_SetDlgItemText(dlg, 101, "hello");
        Win16_SendDlgItemMessage(
            dlg, 102, 0x0180, 0,
            (Win16_Long)(uintptr_t)"item"); /* LB_ADDSTRING */
        Win16_PostMessage(dlg, 0x0400, 0, 0);
        Win16_EndDialog(dlg, 7);
    }
    return false;
}
static Win16_Long hunt4_wnd_proc(Hwnd w, Word msg, Word wp,
                                 Win16_Long lp) {
    (void)w; (void)msg; (void)wp; (void)lp;
    return 0;
}

static void test_hunt4_shim_lifecycle(void) {
    shim_reset();
    /* Modal dialog state dies with the dialog window. */
    for (int i = 0; i < 50; ++i) {
        char buf[32] = "x";
        CHECK(Win16_DialogBox(0, "HUNT4DLG", 0, hunt4_dlg_proc) == 7);
        CHECK(Win16_GetDlgItemText(g_hunt4_dlg, 101, buf,
                                   sizeof buf) == 0);
        CHECK(buf[0] == '\0');
        CHECK(Win16_GetDlgItem(g_hunt4_dlg, 101) == 0);
        CHECK(Win16_SendDlgItemMessage(g_hunt4_dlg, 102, 0x018b,
                                       0, 0) == 0); /* LB_GETCOUNT */
        CHECK(shim_queue_size() == 0); /* posted msg purged */
    }
    /* Dead-handle writes must not recreate dialog state. */
    Win16_SetDlgItemText(g_hunt4_dlg, 101, "zombie");
    {
        char buf[32] = "x";
        CHECK(Win16_GetDlgItemText(g_hunt4_dlg, 101, buf,
                                   sizeof buf) == 0);
    }

    Win16WndClass wc;
    Win16WndClass_init(&wc);
    wc.class_name = "Hunt4Test";
    wc.proc = hunt4_wnd_proc;
    CHECK(Win16_RegisterClass(&wc) != 0);
    for (int i = 0; i < 50; ++i) {
        Hwnd w = Win16_CreateWindow("Hunt4Test", "t", 0x10000000L,
                                    0, 0, 200, 100, 0, 0, 0, NULL);
        CHECK(w != 0);
        Hdc dc = Win16_GetDC(w);
        CHECK(dc != 0);
        /* Stock objects preselected: save/restore/delete works. */
        Hbrush brush = Win16_CreateSolidBrush(0x112233);
        Hpen pen = Win16_CreatePen(0, 1, 0x445566);
        Hgdi old_brush = Win16_SelectObject(dc, brush);
        Hgdi old_pen = Win16_SelectObject(dc, pen);
        CHECK(old_brush != 0 && old_brush != brush);
        CHECK(old_pen != 0 && old_pen != pen);
        CHECK(Win16_SelectObject(dc, old_brush) == brush);
        CHECK(Win16_SelectObject(dc, old_pen) == pen);
        CHECK(Win16_DeleteObject(brush));
        CHECK(Win16_DeleteObject(pen));
        CHECK(Win16_ReleaseDC(w, dc) == 1);
        /* Queued messages die with the window. */
        CHECK(Win16_PostMessage(w, 0x0400, 0, 0));
        CHECK(shim_queue_size() == 1);
        CHECK(Win16_DestroyWindow(w));
        CHECK(shim_queue_size() == 0);
    }
    /* Memory DC owns its default bitmap. */
    for (int i = 0; i < 50; ++i) {
        Hdc mdc = Win16_CreateCompatibleDC(0);
        CHECK(mdc != 0);
        Hbitmap bmp = Win16_CreateCompatibleBitmap(0, 8, 8);
        Hgdi def = Win16_SelectObject(mdc, bmp);
        CHECK(def != 0 && def != bmp);
        CHECK(Win16_SelectObject(mdc, def) == bmp);
        CHECK(Win16_DeleteObject(bmp));
        CHECK(Win16_DeleteDC(mdc));
        Win16LogBitmap lb;
        Win16LogBitmap_init(&lb);
        CHECK(Win16_GetObject(def, (int)sizeof lb, &lb) == 0);
    }
    /* Accelerator table registration replaces, not appends. */
    {
        static const uint8_t table[] = {0x09, 'N', 0, 0x03, 0xfd,
                                        0x85, '.', 0, 0x13, 0xfd};
        Haccel accel = Win16_LoadAccelerators(0, "HUNT4ACCEL");
        for (int i = 0; i < 10; ++i)
            CHECK(shim_register_accelerator_table(
                      accel, shim_byte_span(table, sizeof table)) == 2);
        CHECK(shim_accelerator_count(accel) == 2);
        /* Failed parse leaves the old table intact. */
        CHECK(shim_register_accelerator_table(
                  accel, shim_byte_span(table, 3)) == -1);
        CHECK(shim_accelerator_count(accel) == 2);
    }
    /* GlobalAlloc/LRUNewest/Free cycles stay consistent. */
    for (int i = 0; i < 50; ++i) {
        Hglobal g = Win16_GlobalAlloc(0, 256);
        CHECK(g != 0);
        CHECK(Win16_GlobalLRUNewest(g) == g);
        CHECK(Win16_GlobalFree(g) == 0);
        CHECK(Win16_GlobalLRUNewest(g) == 0);
    }
    shim_reset();
}

/* Hunt 5 (data integrity): atomic write preserves an existing
 * file on short write, case-insensitive lookup finds lowercased
 * disc extractions, reads are bounded and reject directories.
 * Synthetic files in the cwd; cleaned up after. */
static void test_hunt5_data_integrity(void) {
    const char *dir = "hunt5_test_data";
    char path[256];
    SlString joined;
    SlBytes bytes;
    sl_string_init(&joined);
    sl_bytes_init(&bytes);
#ifndef _WIN32
    mkdir(dir, 0777);
#else
    _mkdir(dir);
#endif
    /* Lowercase file found by uppercase query and vice versa. */
    snprintf(path, sizeof path, "%s/wingalf.dat", dir);
    CHECK(sl_write_file(path, "x", 1));
    CHECK(sl_join_ci(dir, "WINGALF.DAT", &joined));
    CHECK(strstr(sl_string_cstr(&joined), "wingalf.dat") != NULL);
    CHECK(!sl_join_ci(dir, "NOPE.DAT", &joined));
    CHECK(sl_read_file(path, &bytes) && bytes.size == 1);
    /* Directory read fails, does not hang or grow. */
    CHECK(!sl_read_file(dir, &bytes));
#ifndef _WIN32
    /* Unbounded special file is capped, not OOM. */
    CHECK(!sl_read_file("/dev/zero", &bytes));
    CHECK(bytes.size == 0);
#endif
    /* RC1: parent dir splits on backslash as well as slash, so a
     * Windows --data path finds WINGALF in the grandparent. */
    {
        SlString parent, grandparent;
        sl_string_init(&parent);
        sl_string_init(&grandparent);
        sl_parent_dir("C:\\Games\\SimLife\\SIMLIFE\\GAMES\\"
                      "BREMSBIZ.LIF", &parent);
        CHECK(strcmp(sl_string_cstr(&parent),
                     "C:\\Games\\SimLife\\SIMLIFE\\GAMES") == 0);
        sl_parent_dir(sl_string_cstr(&parent), &grandparent);
        CHECK(strcmp(sl_string_cstr(&grandparent),
                     "C:\\Games\\SimLife\\SIMLIFE") == 0);
        sl_parent_dir("a/b\\c.LIF", &parent);
        CHECK(strcmp(sl_string_cstr(&parent), "a/b") == 0);
        sl_parent_dir("BREMSBIZ.LIF", &parent);
        CHECK(strcmp(sl_string_cstr(&parent), ".") == 0);
        sl_parent_dir("\\BREMSBIZ.LIF", &parent);
        CHECK(strcmp(sl_string_cstr(&parent), "") == 0);
        sl_string_free(&parent);
        sl_string_free(&grandparent);
    }
    /* Atomic write: success replaces, incl. spaces/unicode.
     * RC1: on Windows this needs the wide-char CRT path; the ANSI
     * fopen/remove/rename mangled the UTF-8 name. */
    snprintf(path, sizeof path, "%s/my save \xc3\xa9.LIF", dir);
    CHECK(sl_write_file_atomic(path, "old-content", 11));
    CHECK(sl_write_file_atomic(path, "new", 3));
    CHECK(sl_read_file(path, &bytes) && bytes.size == 3 &&
          memcmp(bytes.data, "new", 3) == 0);
    CHECK(sl_path_exists(path));
    CHECK(sl_path_is_regular_file(path));
    CHECK(!sl_path_is_dir(path));
#ifndef _WIN32
    /* Short write under RLIMIT_FSIZE leaves the old file intact
     * and no temp file behind. */
    {
        static uint8_t big[65536];
        struct rlimit rl, old_rl;
        memset(big, 0x5a, sizeof big);
        CHECK(sl_write_file_atomic(path, "keep-me", 7));
        getrlimit(RLIMIT_FSIZE, &old_rl);
        rl = old_rl;
        rl.rlim_cur = 4096;
        signal(SIGXFSZ, SIG_IGN);
        setrlimit(RLIMIT_FSIZE, &rl);
        CHECK(!sl_write_file_atomic(path, big, sizeof big));
        setrlimit(RLIMIT_FSIZE, &old_rl);
        signal(SIGXFSZ, SIG_DFL);
        CHECK(sl_read_file(path, &bytes) && bytes.size == 7 &&
              memcmp(bytes.data, "keep-me", 7) == 0);
    }
#endif
    /* Atomic write onto a directory fails, directory intact. */
    CHECK(!sl_write_file_atomic(dir, "x", 1));
    CHECK(sl_remove(path) == 0);
    CHECK(!sl_path_exists(path));
    snprintf(path, sizeof path, "%s/wingalf.dat", dir);
    remove(path);
#ifndef _WIN32
    rmdir(dir);
#else
    _rmdir(dir);
#endif
    sl_bytes_free(&bytes);
    sl_string_free(&joined);
}

/* Hunt 6 (performance-with-correctness): dense birth/death churn
 * must reuse dead member slots (slot count bounded by the cell
 * count, not by the birth count) and stay fast.  The alloc scan
 * hint in world.c resumes the first-free-slot scan per species;
 * if it ever skipped a dead slot, births would append instead
 * and slots would grow past the 8192 cells within this fixture
 * (tens of thousands of births).  Synthetic fixture: scramble-
 * randomized species, template-cloned to 4000 animals on a
 * 64x128 water world, food/water/health topped up and gestation
 * forced periodically so churn continues.  Bounds are generous
 * (Release runs this in well under a second). */
static uint64_t hunt6_dense_churn(double *elapsed, size_t *slots,
                                  uint64_t *births) {
    SlString err;
    World w;
    LoadOptions options;
    uint8_t tmpl[0x26], tin[58];
    const size_t n = 4000;
    size_t i;
    int t;
    clock_t t0;
    uint64_t checksum;
    sl_string_init(&err);
    LoadOptions_init(&options);
    options.seed.has = true;
    options.seed.value = 4242;
    World_init(&w);
    CHECK(make_empty_world(64, 128, &w, &err, &options));
    w.state.gDoAnimalMutants = 1;
    w.state.gDoPlantMutants = 1;
    w.state.gMarchingMutantNum = 1;
    w.state.gWorldSize = 16;
    for (i = 42; i < 50; ++i) w.state.gDefsWords[i] = 80;
    World_scramble_extinct_species(&w);
    CHECK(w.animal_member_species.size > 0);
    memcpy(tmpl, w.animal_member_model.data, 0x26);
    memcpy(tin, w.animal_inner_model.data, 58);
    sl_bytes_resize(&w.animal_member_model, n * 0x26);
    sl_bytes_resize(&w.animal_inner_model, n * 58);
    sl_bytes_resize(&w.animal_pollen, n * 10);
    sl_bytes_resize(&w.animal_fathers, n * 34);
    while (w.animal_member_species.size < n) {
        SL_VEC_PUSH(w.animal_member_species, 0);
        SL_VEC_PUSH(w.animal_has_pollen, 0);
        SL_VEC_PUSH(w.animal_has_fathers, 0);
    }
    {
        SlBytes *ac = World_layer(&w, kAnimalCell);
        SlBytes *lo = World_layer(&w, kCellLo);
        memset(lo->data, 0xf8, lo->size); /* water */
        for (i = 0; i < n; ++i) {
            uint8_t *m = w.animal_member_model.data + i * 0x26;
            uint8_t *in = w.animal_inner_model.data + i * 58;
            int cell = (int)(i * 2) % (64 * 128);
            memcpy(m, tmpl, 0x26);
            memcpy(in, tin, 58);
            m[8] = 1;
            in[0x28] = (uint8_t)((in[0x28] & ~3) | ((i & 1) ? 1 : 2));
            if (i & 1) {
                in[4] = 0xff;
                in[5] = 0x7f; /* gestation elapsed */
                m[8] = 0x05;  /* alive, stage 4 */
            }
            in[0] = (uint8_t)(cell % 128);
            in[1] = (uint8_t)((cell % 128) >> 8);
            in[2] = (uint8_t)(cell / 128);
            ac->data[cell] = 0x80;
            m[0xa] = 0;
            m[0xb] = m[0x1e]; /* health at cap */
            m[0xc] = 0xff;
            m[0xd] = 0x7f; /* food */
            m[0x10] = 0xff;
            m[0x11] = 0x7f; /* water */
        }
    }
    {
        uint8_t *proto = w.zoo_protos.data[0].bytes;
        proto[0] = proto[4] = (uint8_t)(n & 0xff);
        proto[1] = proto[5] = (uint8_t)(n >> 8);
        proto[2] = proto[6] = 0;
        proto[3] = proto[7] = 0;
    }
    /* One tick first: aligns the top-up/gestation poke with
     * the daily animal loop, as in the probe this came from. */
    World_run_ticks(&w, 1);
    t0 = clock();
    for (t = 0; t < 60; ++t) {
        World_run_ticks(&w, 10);
        for (i = 0; i < w.animal_member_species.size; ++i) {
            uint8_t *m = w.animal_member_model.data + i * 0x26;
            uint8_t *in = w.animal_inner_model.data + i * 58;
            if (!(m[8] & 1)) continue;
            if (i & 1) {
                in[4] = 0xff;
                in[5] = 0x7f;
                m[8] = (uint8_t)((m[8] & ~0x0c) | 4);
            }
            m[0xa] = 0;
            m[0xb] = m[0x1e];
            m[0xc] = 0xff;
            m[0xd] = 0x7f;
            m[0x10] = 0xff;
            m[0x11] = 0x7f;
        }
    }
    *elapsed = (double)(clock() - t0) / (double)CLOCKS_PER_SEC;
    *slots = w.animal_member_species.size;
    *births = w.stub_try_birth;
    checksum = World_checksum(&w);
    World_free(&w);
    sl_string_free(&err);
    return checksum;
}

static void test_hunt6_dense_churn_bounds(void) {
    double elapsed1 = 0, elapsed2 = 0;
    size_t slots1 = 0, slots2 = 0;
    uint64_t births1 = 0, births2 = 0;
    uint64_t c1 = hunt6_dense_churn(&elapsed1, &slots1, &births1);
    uint64_t c2 = hunt6_dense_churn(&elapsed2, &slots2, &births2);
    /* Churn really happened, dead slots were reused (slots stay
     * within the cell count despite far more births), the run
     * is deterministic, and 600 dense ticks are nowhere near
     * the generous bound even under sanitizers. */
    CHECK(births1 > 1000);
    CHECK(slots1 <= 64u * 128u);
    CHECK(c1 == c2 && slots1 == slots2 && births1 == births2);
    /* Pinned trajectory: slot identity is part of the state, so
     * any alloc-order change (e.g. a hint that skips a dead
     * slot) moves this checksum. */
    printf("dense churn checksum %016llx\n",(unsigned long long)c1);
    CHECK(c1 == 0x96021a4bc76a3ebdULL /* sweep 2: add_one SetRandomState/census */);
    CHECK(elapsed1 < 30.0 && elapsed2 < 30.0);
    /* Format-cap empty grid and tiny grids tick in bounded
     * time (no per-cell quadratic work). */
    {
        SlString err;
        World w;
        clock_t t0;
        double elapsed;
        sl_string_init(&err);
        World_init(&w);
        CHECK(make_empty_world(1024, 1024, &w, &err, NULL));
        t0 = clock();
        World_run_ticks(&w, 20);
        elapsed = (double)(clock() - t0) / (double)CLOCKS_PER_SEC;
        CHECK(elapsed < 30.0);
        World_free(&w);
        World_init(&w);
        CHECK(make_empty_world(1, 1, &w, &err, NULL));
        World_run_ticks(&w, 10000);
        World_free(&w);
        sl_string_free(&err);
    }
}

/* Hunt 7: keyboard traversal + tutorial/help dead ends.
 * Synthetic key/mouse events through shim dispatch, exactly as
 * main.c feeds them. */
static int h7_help_topics[16];
static int h7_help_count;
static void h7_help_topic(void *ctx, int topic) {
    (void)ctx;
    if (h7_help_count < 16) h7_help_topics[h7_help_count++] = topic;
}
static Win16_Long h7_forward(void *ctx, const Win16Msg *msg,
                             const Win16InputAction *a) {
    return GameInputHandler_handle((GameInputHandler *)ctx, msg, a);
}
static void h7_key(int vk) {
    shim_inject_key(0, vk, true, false);
    Win16Msg out; Win16Msg_init(&out);
    if (Win16_GetMessage(&out, 0, 0, 0)) shim_dispatch_input(&out);
    shim_inject_key(0, vk, false, false);
    if (Win16_GetMessage(&out, 0, 0, 0)) shim_dispatch_input(&out);
}
static void h7_click(int msg, int x, int y) {
    shim_inject_mouse(0, (Word)msg, x, y);
    Win16Msg out; Win16Msg_init(&out);
    if (Win16_GetMessage(&out, 0, 0, 0)) shim_dispatch_input(&out);
}
static void test_hunt7_keyboard(void) {
    shim_reset();
    SimState sim; SimState_init(&sim);
    MemorySink sink; MemorySink_init(&sink, 22050, 1);
    MainLoop loop;
    MainLoop_init(&loop, &sim, MemorySink_as_sink(&sink), NULL);
    InputHooks hooks;
    MainLoop_make_input_hooks(&loop, &hooks);
    CHECK(hooks.help_topic.fn != NULL); /* was unset: F1 dead */
    hooks.help_topic.fn = h7_help_topic; hooks.help_topic.ctx = NULL;
    GameInputHandler input;
    GameInputHandler_init(&input, &sim, &hooks);
    MainLoop_bind_input(&loop, &input);
    UiObject obj; UiObject_init(&obj);
    obj.id = 0x320; obj.kind = UiWindowKind_MapRibbon;
    obj.rect.left = 0; obj.rect.top = 0;
    obj.rect.right = 20; obj.rect.bottom = 20;
    obj.flags24 = kObjSelectable;
    GameInputHandler_add_object(&input, &obj);
    ShimGameInputHandler gh = {h7_forward, &input};
    shim_set_game_input_handler(gh);
    h7_help_count = 0;

    /* Help mode: right-click enters; arrows still move the
     * cursor and Escape exits (was: every key swallowed). */
    h7_click(kWmRButtonDown, 5, 5);
    CHECK(shim_help_mode());
    Win16_SetCursorPos(100, 100);
    h7_key(kVkLeft);
    Win16Point pos = {0, 0}; Win16_GetCursorPos(&pos);
    CHECK(pos.x == 92 && shim_help_mode());
    h7_key(kVkEscape);
    CHECK(!shim_help_mode());
    /* Delete toggles help mode on and off. */
    h7_key(kVkDelete); CHECK(shim_help_mode());
    h7_key(kVkDelete); CHECK(!shim_help_mode());
    /* Shift+F1 toggles; plain F1 asks for contents (-1). */
    shim_set_key_state(kVkShift, true);
    h7_key(0x70); CHECK(shim_help_mode());
    h7_key(0x70); CHECK(!shim_help_mode());
    shim_set_key_state(kVkShift, false);
    h7_key(0x70);
    CHECK(h7_help_count == 1 && h7_help_topics[0] == -1);
    /* Help-mode Space on an object: topic, mode cleared, and
     * the object does not also act (plant toggle stays put). */
    loop.panel.bio.plant_mode = false;
    shim_set_help_mode(true);
    Win16_SetCursorPos(10, 10);
    h7_key(kVkSpace);
    CHECK(!shim_help_mode());
    /* Session 18: _DoEvent remap recovered; 0x320 is not an
     * identity object, topic is kind<<8 = 0x300. */
    CHECK(h7_help_count == 2 && h7_help_topics[1] == 0x300);
    CHECK(!loop.panel.bio.plant_mode);
    /* Arrow cursor clamps at the low edge instead of going
     * negative and getting lost. */
    Win16_SetCursorPos(4, 4);
    h7_key(kVkLeft); h7_key(kVkUp);
    Win16_GetCursorPos(&pos);
    CHECK(pos.x == 0 && pos.y == 0);

    /* Tutorial dead end 0x4b5: ribbon object 0x320 is its
     * producer (5:0x511a).  Arrows+Space reach it. */
    loop.tutor.state.curr_msg = 0x4b5;
    loop.tutor.state.success = false;
    loop.tutor.state.menu_installed = true;
    Win16_SetCursorPos(10, 10);
    h7_key(kVkSpace);
    CHECK(loop.tutor.state.success);
    CHECK(loop.tutor.state.next_msg_delay == 0x96);
    CHECK(loop.panel.bio.plant_mode);
    /* Tutor menu 'c' jumps to part 2 via menu command 0xfd63;
     * inert without the tutorial menu installed. */
    CHECK(MainLoop_dispatch_command(&loop, 0xfd63) == 1);
    CHECK(loop.tutor.state.curr_msg == 0x4f1); /* engine ran */
    loop.tutor.state.menu_installed = false;
    loop.tutor.state.curr_msg = 0x4b5;
    MainLoop_dispatch_command(&loop, 0xfd63);
    CHECK(loop.tutor.state.curr_msg == 0x4b5);
    /* Census open producer + census proc tutor hook default. */
    loop.tutor.state.curr_msg = 0x533;
    loop.tutor.state.success = false;
    CHECK(MainLoop_open_panel(&loop, MainPanel_CensusGraph));
    CHECK(loop.tutor.state.success);
    CHECK(loop.panel.census_hooks.tutor.fn != NULL);
    /* Menu evaluation producer 0x4cd. */
    loop.tutor.state.curr_msg = 0x4cd;
    loop.tutor.state.success = false;
    MainLoop_dispatch_command(&loop, 0xfd43);
    CHECK(loop.tutor.state.success);
    CHECK(loop.panel.active == MainPanel_CensusEvaluation);

    /* Modal keyboard: Tab cycles, Space activates focused,
     * Escape cancels.  0x3f0 style 0x14 = Yes/No. */
    sim.gMessagesOn = 1;
    CHECK(MainLoop_show_general_dialog(&loop, 0x3f0,
                                       MainModalPending_None));
    CHECK(MainLoop_on_modal_key(&loop, kVkTab));
    CHECK(loop.modal.focus == 1);
    CHECK(MainLoop_on_modal_key(&loop, kVkSpace));
    CHECK(!MainLoop_modal_open(&loop));
    CHECK(loop.modal.last_result == 7); /* No */
    CHECK(MainLoop_show_general_dialog(&loop, 0x3f0,
                                       MainModalPending_None));
    CHECK(MainLoop_on_modal_key(&loop, kVkEscape));
    CHECK(MainLoop_modal_open(&loop)); /* Yes/No: Esc ignored */
    CHECK(MainLoop_on_modal_key(&loop, kVkReturn));
    CHECK(loop.modal.last_result == 6); /* Yes */
    /* Cursor warp reaches the backend (headless records it). */
    {
        HeadlessPlatform hp; HeadlessPlatform_init(&hp);
        Platform_warp_cursor(HeadlessPlatform_as_platform(&hp),
                             33, 44);
        int wx = 0, wy = 0;
        HeadlessPlatform_cursor_pos(&hp, &wx, &wy);
        CHECK(wx == 33 && wy == 44);
        HeadlessPlatform_free(&hp);
    }
    /* Help viewer keys are inert when closed. */
    CHECK(!MainLoop_on_help_key(&loop, kVkEscape));

    ShimGameInputHandler none = {0, NULL};
    shim_set_game_input_handler(none);
    GameInputHandler_free(&input);
    MainLoop_free(&loop);
    MemorySink_free(&sink);
}

/* Hunt 8 (mutation testing): each block below kills a mutant
 * that survived the full suite in the first pass; ids match
 * notes/session17_bughunt8.md.  Expected values are the
 * pre-mutant code's, cross-checked against the cited tables /
 * comments in the source. */
static void h8_fill_pool_tie(void *ctx, GenePool *pool) {
    (void)ctx;
    (*pool)[5] = 10;
    (*pool)[9] = 10; /* tie: first maximum wins (strict >) */
}
static void test_hunt8_mutant_kills(void) {
    /* E1: species index is 5 bits; indices >= 16 must decrement
     * too (mask 0x1f, not 0x0f). */
    {
        uint8_t g[8] = {0x20 | 20, 0x20 | 16, 0, 0, 0, 0, 0, 0};
        adjust_animal_species_g(&g, 5, 32);
        CHECK(g[0] == (0x20 | 19));
        CHECK(g[1] == (0x20 | 15));
    }
    /* L2: get_percent boundary is <= : seed 89 first rand is
     * 329, (329*100)/0x7fff == 1 == pct, so the roll succeeds. */
    {
        SimRng rng;
        SimRng_init(&rng);
        SimRng_set_qrand_seed(&rng, 89);
        CHECK(get_percent(&rng, 1) == 1);
    }
    /* L4: left-edge mask 0xc1 includes bit0; the corner test
     * elsewhere cannot see it (row-0 mask 7 also sets bit0), so
     * probe col 0 on a middle row. */
    {
        static uint8_t pres[256], lo[256], pc[256], ac[256],
            trail[256];
        CellLayers layers;
        CellLayers_init(&layers);
        layers.pres.p = pres; layers.pres.n = sizeof pres;
        layers.cell_lo.p = lo; layers.cell_lo.n = sizeof lo;
        layers.plant_cell.p = pc; layers.plant_cell.n = sizeof pc;
        layers.animal_cell.p = ac; layers.animal_cell.n = sizeof ac;
        layers.trail.p = trail; layers.trail.n = sizeof trail;
        EngineLoopState s;
        EngineLoopState_init(&s);
        s.cols = 16; s.cols_m1 = 15; s.cols_p1 = 17;
        s.rows_m1 = 15; s.cols_exp = 4; s.num_cells = 256;
        get_plant_neighborhood(&s, 8 * 16, 0, 8, &layers);
        CHECK(s.nabes_edge == 0xc1);
    }
    /* S5: genome distance compares 9 gene-head bytes, incl.
     * the last one. */
    {
        uint8_t rec[0x30] = {0};
        uint8_t genes[40] = {0};
        rec[0x1c + 8] = 0xff;
        CHECK(get_genome_dist(rec, NULL, genes) == 8);
    }
    /* S6: shoot picture value 2 is the second group (bits
     * 0x08, remainder 0), not the first. */
    {
        static uint8_t rec[0x400];
        memset(rec, 0, sizeof rec);
        rec[0x3f0] = 2;
        get_plant_genome_from_shoot_pict(rec);
        CHECK(rec[0x4a] == 0x08);
        rec[0x4a] = 0;
        rec[0x3f0] = 1;
        get_plant_genome_from_shoot_pict(rec);
        CHECK(rec[0x4a] == 0x02);
    }
    /* T1: every water direction, incl. dir 8 = +x (only dirs
     * 1 and 16 were covered before). */
    {
        static const struct { int16_t dir, dx, dy; } kDirs[8] = {
            {1, -1, -1}, {2, 0, -1}, {4, 1, -1}, {8, 1, 0},
            {16, 1, 1}, {32, 0, 1}, {64, -1, 1}, {128, -1, 0}};
        for (int i = 0; i < 8; ++i) {
            int16_t x = 10, y = 10;
            get_water_xy(kDirs[i].dir, &x, &y, 0);
            CHECK(x == 10 + kDirs[i].dx && y == 10 + kDirs[i].dy);
        }
    }
    /* T6: gene-pool argmax keeps the first of tied maxima. */
    {
        FillPoolFn fill = {h8_fill_pool_tie, NULL};
        CHECK(get_single_continue_species_gene_max(&fill) == 5);
        CHECK(get_single_discrete_species_gene_max(&fill) == 5);
    }
    /* D1/D2: dirty_log64x at exact powers of two (table index
     * 0, so the value is exactly e*64) and a mid value. */
    CHECK(dirty_log64x(0) == 0);
    CHECK(dirty_log64x(1) == 0);
    CHECK(dirty_log64x(2) == 64);
    CHECK(dirty_log64x(4) == 128);
    CHECK(dirty_log64x(100) == 434);
    /* D6/D7: smooth-moisture pass bias and the climate year
     * gate.  One 0x30 neighbour: (0x30+16)>>2 = 0x10 after
     * masking; the swapped bias 8 would give 0x08.  Through
     * climate_sim the 2-pass smooth runs only when
     * (gYear & 7) == 7 and lands 0x08 at (6,4). */
    {
        static uint8_t cell_lo[256], pres[256], pc[256], ac[256];
        SimState state;
        SimRng rng;
        WeatherFactors weather;
        DailyWorldIO io;
        for (int year = 6; year <= 7; ++year) {
            memset(cell_lo, 0, sizeof cell_lo);
            memset(pres, 0, sizeof pres);
            memset(pc, 0, sizeof pc);
            memset(ac, 0, sizeof ac);
            cell_lo[2 * 16 + 4] = 0x30;
            SimState_init(&state);
            SimRng_init(&rng);
            WeatherFactors_init(&weather);
            DailyWorldIO_init(&io);
            io.state = &state; io.rng = &rng; io.weather = &weather;
            io.cell_lo = cell_lo; io.pres = pres;
            io.plant_cell = pc; io.animal_cell = ac;
            io.cols = 16; io.rows = 16; io.num_cells = 256;
            memset(state.gSoilClimateExt, 0,
                   sizeof state.gSoilClimateExt);
            if (year == 6) {
                smooth_the_moisture(&io, 1, false);
                CHECK((cell_lo[2 * 16 + 2] & 0x38) == 0x10);
                memset(cell_lo, 0, sizeof cell_lo);
                cell_lo[2 * 16 + 4] = 0x30;
            }
            state.gYear = year;
            climate_sim(&io);
            CHECK((cell_lo[4 * 16 + 6] & 0x38) ==
                  (year == 7 ? 0x08 : 0x00));
        }
    }
    /* F5: genes-only copy is the full 10-byte gene head. */
    {
        uint8_t rec[0x30] = {0};
        uint8_t dst[40] = {0};
        rec[0x1c + 9] = 0xab;
        copy_to_genes_only_struct(rec, NULL, dst);
        CHECK(dst[9] == 0xab);
    }
    /* G2: an all-transparent tile's common colour is not the
     * transparent key (its count is forced to 0). */
    {
        uint8_t tile[GENOME_TILE_BYTES];
        uint8_t counts[16];
        memset(tile, 0xdd, sizeof tile); /* both nibbles 13 */
        CHECK(genome_tile_common_color(tile, counts) == 0);
        CHECK(counts[GENOME_TILE_TRANSPARENT] == 0);
    }
    /* G5: icon tile id index bound is 32 exclusive. */
    CHECK(genome_icon_common_tile_id(false, 32) == -1);
    CHECK(genome_icon_common_tile_id(true, 32) == -1);
    CHECK(genome_icon_common_tile_id(false, 31) == 31 * 4 + 0x302);
    /* G6: with no species threshold (thresh 0) the plant GA
     * picks parent a's bytes/bits; dst[9] is untouched. */
    {
        uint8_t a[10], b[10], dst[10];
        SimRng rng;
        for (int i = 0; i < 10; ++i) {
            a[i] = (uint8_t)(i + 1);
            b[i] = (uint8_t)(0xf0 + i);
            dst[i] = 0x55;
        }
        SimRng_init(&rng);
        SimRng_set_qrand_seed(&rng, 7);
        genome_combine_plant(NULL, a, b, NULL, dst, &rng);
        CHECK(dst[0] == a[0] && dst[7] == a[7]);
        CHECK(dst[6] == a[6] && dst[8] == a[8]);
        CHECK(dst[9] == 0x55);
    }
    /* Fresh-eyes coverage (least-covered files): SDL keycode
     * normalisation was entirely unexercised, as were the
     * genome picture getters. */
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, 'a') == 'A');
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, '7') == '7');
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, 27) == 0x1b);
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, 1073741903) ==
          0x27); /* SDLK_RIGHT */
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, 1073741882) ==
          0x70); /* SDLK_F1 */
    CHECK(vk_from_backend_key(PlatformBackend_Sdl, 1073741893) ==
          0x7b); /* SDLK_F12 */
    CHECK(vk_from_backend_key(PlatformBackend_Headless, 'a') == 'a');
    {
        static uint8_t proto[1012];
        static uint8_t inner[0x40];
        memset(proto, 0, sizeof proto);
        memset(inner, 0, sizeof inner);
        proto[0x3f1] = 7; /* body group 2, remainder 2 */
        genome_from_body_pict(proto);
        CHECK((proto[0x4c] & 0x0f) == 2);
        CHECK(proto[0x45] == 0x78 && proto[0x44] == 0xa0);
        proto[0x3f0] = 18; /* head: out of table -> filter bit */
        genome_from_head_pict(proto, inner);
        CHECK((inner[0x28] & 0x10) != 0);
        CHECK(!genome_apply_picture(proto, inner, true, 3, 0,
                                    NULL));
        CHECK(!genome_apply_picture(NULL, inner, true, 0, 0,
                                    NULL));
    }
}

int main(void) {
    test_tick_to_frame_exact();
    test_huge_delta_render();
    test_hunt2_lift_fixes();
    test_hunt3_queue_bounds();
    test_hunt3_timer_and_modifiers();
    test_hunt3_audio_sink_guards();
    test_hunt3_sound_player_queue_bounds();
    test_hunt4_shim_lifecycle();
    test_hunt5_data_integrity();
    test_hunt6_dense_churn_bounds();
    test_hunt7_keyboard();
    test_hunt8_mutant_kills();
    printf("session17_bughunt_test: %d checks, %d failures\n", checks,
           failures);
    return failures ? 1 : 0;
}
