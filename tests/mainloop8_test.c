/* Session-8 slice C tests: menus/tutor/audio wired into the main
 * loop (src/main_loop.h) + MIDI note-event rendering to PCM.
 *
 * Synthetic checks always run: a synthetic menu bar, synthetic SMF
 * and synthetic SFX payload drive MainLoop exactly as main.c
 * does (dispatch_command -> GameInputHandler -> on_menu_event ->
 * do_command; on_timer_frame -> dawdle pacing + tutor engine +
 * sound queue -> MemorySink).  With argv[1] = user-supplied
 * SIMLIFE dir, the disc WINGALF menu bars / songs / SFX are run
 * through the same paths structurally (counts only, no asset text
 * asserted or printed).
 *
 * Reinstated session 9 (notes/session9_quarantine.md): converted
 * from the quarantined C++ original.  Two test bugs fixed, no
 * coverage removed: the synthetic SMF MTrk length was 39 for a
 * 35-byte track (parse failed, wav was empty, and the unchecked
 * memcmp on its null data segfaulted -- the quarantine crash);
 * and the tutor-response check now waits for a message that is
 * actually waiting for the player, because _TutorResponse is a
 * documented no-op while an auto-advance is already armed. */
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "input_handlers.h"
#include "main_loop.h"
#include "menu_model.h"
#include "midi.h"
#include "sim_state.h"
#include "sound.h"

static int checks = 0, failures = 0;
#define CHECK(cond) do { ++checks; if (!(cond)) { ++failures; \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); } } while (0)

typedef struct { int *data; size_t size, cap; } IntVec;

static void put32(SlBytes *out, size_t at, uint32_t v) {
    out->data[at] = (uint8_t)(v & 0xff);
    out->data[at + 1] = (uint8_t)((v >> 8) & 0xff);
    out->data[at + 2] = (uint8_t)((v >> 16) & 0xff);
    out->data[at + 3] = (uint8_t)((v >> 24) & 0xff);
}

/* Minimal menu-bar payload builder (same layout as
 * expansion_test.c): top table, title list, item lists, strings.
 * out must be initialised; it is replaced. */
static void build_menu_bar(const char *const *titles, size_t n,
                           const char *const *const *menus,
                           const size_t *menu_counts, SlBytes *out) {
    size_t top_bytes = (n + 2) * 4;
    size_t lists_bytes = (n + 1) * 4;
    for (size_t i = 0; i < n; ++i)
        lists_bytes += (menu_counts[i] + 1) * 4;
    size_t str_at = top_bytes + lists_bytes;
    struct { uint32_t *data; size_t size, cap; } title_off = {0};
    struct { uint32_t *data; size_t size, cap; } *item_off =
        (void *)sl_calloc(n, sizeof *item_off);
    struct { SlBytes *data; size_t size, cap; } strings = {0};
    for (size_t i = 0; i < n; ++i) {
        uint32_t off = (uint32_t)str_at;
        str_at += strlen(titles[i]) + 1;
        SlBytes str; sl_bytes_init(&str);
        sl_bytes_append(&str, titles[i], strlen(titles[i]));
        sl_bytes_push(&str, 0);
        SL_VEC_PUSH(strings, str);
        SL_VEC_PUSH(title_off, off);
    }
    for (size_t i = 0; i < n; ++i) {
        for (size_t j = 0; j < menu_counts[i]; ++j) {
            uint32_t off = (uint32_t)str_at;
            str_at += strlen(menus[i][j]) + 1;
            SlBytes str; sl_bytes_init(&str);
            sl_bytes_append(&str, menus[i][j], strlen(menus[i][j]));
            sl_bytes_push(&str, 0);
            SL_VEC_PUSH(strings, str);
            SL_VEC_PUSH(item_off[i], off);
        }
    }
    sl_bytes_clear(out);
    sl_bytes_resize(out, str_at);
    size_t list_at = top_bytes;
    put32(out, 0, (uint32_t)list_at);
    for (size_t i = 0; i < n; ++i)
        put32(out, list_at + i * 4, title_off.data[i]);
    list_at += (n + 1) * 4;
    for (size_t m = 0; m < n; ++m) {
        put32(out, (m + 1) * 4, (uint32_t)list_at);
        for (size_t i = 0; i < menu_counts[m]; ++i)
            put32(out, list_at + i * 4, item_off[m].data[i]);
        list_at += (menu_counts[m] + 1) * 4;
    }
    size_t at = top_bytes + lists_bytes;
    for (size_t i = 0; i < strings.size; ++i) {
        memcpy(out->data + at, strings.data[i].data, strings.data[i].size);
        at += strings.data[i].size;
        sl_bytes_free(&strings.data[i]);
    }
    SL_VEC_FREE(strings);
    SL_VEC_FREE(title_off);
    for (size_t i = 0; i < n; ++i) SL_VEC_FREE(item_off[i]);
    free(item_off);
}

/* Synthetic SMF: PPQ 96, tempo 500000, notes 60 (0..96) and
 * 64+67 chord (96..192).  Duration 1.0 s.  Track is 35 bytes
 * (7 tempo + 6*4 notes + 4 end-of-track); the quarantined C++
 * original declared 39, which made the strict parser reject it. */
static void synthetic_smf(SlBytes *out) {
    static const uint8_t bytes[] = {
        'M','T','h','d', 0,0,0,6, 0,0, 0,1, 0,96,
        'M','T','r','k', 0,0,0,35,
          0x00, 0xff,0x51,0x03, 0x07,0xa1,0x20,
          0x00, 0x90,0x3c,0x64,              /* 60 on @0 */
          0x60, 0x80,0x3c,0x40,              /* 60 off @96 */
          0x00, 0x90,0x40,0x64,              /* 64 on @96 */
          0x00, 0x90,0x43,0x64,              /* 67 on @96 */
          0x60, 0x80,0x40,0x40,              /* 64 off @192 */
          0x00, 0x80,0x43,0x40,              /* 67 off @192 */
          0x00, 0xff,0x2f,0x00,
    };
    sl_bytes_clear(out);
    sl_bytes_append(out, bytes, sizeof bytes);
}

/* Synthetic type-5 DPCM payload: delta table + packed nibbles. */
static void synthetic_dpcm(SlBytes *out) {
    sl_bytes_clear(out);
    sl_bytes_resize(out, 16);
    for (int i = 0; i < 16; ++i)
        out->data[i] = (uint8_t)(i - 8);
    for (int i = 0; i < 64; ++i) sl_bytes_push(out, 0x88);
}

typedef struct {
    SimState sim;
    MemorySink sink;
    IntVec disaster_bodies;   /* id | (on ? 0x10000 : 0) */
    IntVec unrouted;
    IntVec tutor_msgs;
    int world_ticks;
    int saves;
    MainLoop loop;
    GameInputHandler input;
} Fixture;

static void fx_tick_world(void *ctx, int ticks) {
    ((Fixture *)ctx)->world_ticks += ticks;
}
static bool fx_save_game(void *ctx, bool save_as) {
    (void)save_as;
    ++((Fixture *)ctx)->saves;
    return true;
}
static void fx_disaster_body(void *ctx, int id, bool on) {
    Fixture *f = (Fixture *)ctx;
    int v = id | (on ? 0x10000 : 0);
    SL_VEC_PUSH(f->disaster_bodies, v);
}
static void fx_unrouted(void *ctx, int id) {
    Fixture *f = (Fixture *)ctx;
    SL_VEC_PUSH(f->unrouted, id);
}
static void fx_tutor_message(void *ctx, const TutorState *s) {
    Fixture *f = (Fixture *)ctx;
    int v = s->curr_msg;
    SL_VEC_PUSH(f->tutor_msgs, v);
}
static bool fx_load_menu_bar(void *ctx, int menu_id, MenuBar *out) {
    (void)ctx;
    /* 6 menus like the real bar; Simulation (menu 2) has
     * '#' submenus at bytes 0x21..0x24, Speed is menu 3,
     * Disasters menu 5. */
    static const char *const titles6[] = {
        "File", "Edit", "Simulation", "Speed", "Windows", "Disasters"};
    static const char *const titles7[] = {
        "File", "Edit", "Simulation", "Speed", "Windows", "Disasters",
        "Tutor"};
    static const char *const menu0[] = {
        "About", "-", "New", "Open", "Save", "SaveAs", "-", "Cleanup"};
    static const char *menu2[0x25];
    static const char *menu3[7];
    static const char *menu5[0x0d];
    static const char *const menu6[] = {"x"};
    static bool filled = false;
    if (!filled) {
        for (size_t i = 0; i < 0x25; ++i) menu2[i] = "x";
        menu2[0] = "Options#10";    /* byte 0x21 */
        menu2[1] = "Species#11";    /* byte 0x22 */
        menu2[2] = "Difficulty#12"; /* byte 0x23 */
        menu2[3] = "World#13";      /* byte 0x24 */
        for (size_t i = 0; i < 7; ++i) menu3[i] = "x";
        for (size_t i = 0; i < 0x0d; ++i) menu5[i] = "x";
        filled = true;
    }
    const char *const *const menus[] = {
        menu0, NULL, menu2, menu3, NULL, menu5, menu6};
    const size_t counts[] = {8, 0, 0x25, 7, 0, 0x0d, 1};
    const size_t n = menu_id == 1 ? 7 : 6;
    SlBytes payload; sl_bytes_init(&payload);
    build_menu_bar(menu_id == 1 ? titles7 : titles6, n, menus, counts,
                   &payload);
    parse_menu_bar(sl_const_byte_span(payload.data, payload.size), out);
    sl_bytes_free(&payload);
    return out->ok;
}
static bool fx_load_song(void *ctx, int song_id, SlBytes *out) {
    (void)ctx;
    if (song_id == 5) return false;  /* no index 5 */
    synthetic_smf(out);
    return true;
}
static bool fx_load_sfx(void *ctx, int index, SlBytes *out_payload,
                        int *out_type) {
    (void)ctx; (void)index;
    synthetic_dpcm(out_payload);
    *out_type = 5;
    return true;
}

static void fixture_init(Fixture *f) {
    memset(f, 0, sizeof *f);
    SimState_init(&f->sim);
    MemorySink_init(&f->sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    hooks.tick_world.fn = fx_tick_world; hooks.tick_world.ctx = f;
    hooks.save_game.fn = fx_save_game; hooks.save_game.ctx = f;
    hooks.disaster_body.fn = fx_disaster_body;
    hooks.disaster_body.ctx = f;
    hooks.do_command_unrouted.fn = fx_unrouted;
    hooks.do_command_unrouted.ctx = f;
    hooks.tutor_message.fn = fx_tutor_message;
    hooks.tutor_message.ctx = f;
    hooks.load_menu_bar.fn = fx_load_menu_bar;
    hooks.load_menu_bar.ctx = f;
    hooks.load_song_smf.fn = fx_load_song; hooks.load_song_smf.ctx = f;
    hooks.load_sfx_payload.fn = fx_load_sfx;
    hooks.load_sfx_payload.ctx = f;
    MainLoop_init(&f->loop, &f->sim, MemorySink_as_sink(&f->sink),
                  &hooks);
    InputHooks input_hooks;
    MainLoop_make_input_hooks(&f->loop, &input_hooks);
    GameInputHandler_init(&f->input, &f->sim, &input_hooks);
    MainLoop_bind_input(&f->loop, &f->input);
    f->sim.gSoundOn = 1;
    f->sim.gAnimalSoundOn = 1;
    f->sim.gMusicOn = 1;
    f->sim.gDifficultyLevel = 0x842;
}
static void fixture_free(Fixture *f) {
    GameInputHandler_free(&f->input);
    MainLoop_free(&f->loop);
    MemorySink_free(&f->sink);
    SL_VEC_FREE(f->disaster_bodies);
    SL_VEC_FREE(f->unrouted);
    SL_VEC_FREE(f->tutor_msgs);
}

static void test_menu_dispatch(void) {
    Fixture f; fixture_init(&f);
    CHECK(MainLoop_install_menu_bar(&f.loop, 0));
    CHECK(MainLoop_menu_bar(&f.loop) != NULL);
    CHECK(MainLoop_menu_bar(&f.loop)->menus.size == 6);
    CHECK(MainLoop_menu_bar(&f.loop)->submenu_parent_words.size == 4);
    CHECK(MainLoop_menu_bar(&f.loop)->submenu_parent_words.data[0] ==
          0xfd21);

    /* Speed menu: deterministic state change + checked marks. */
    CHECK(f.input.state.sim_speed == 2);
    MainLoop_dispatch_command(&f.loop, 0xfd35);  /* speed 3 */
    CHECK(f.input.state.sim_speed == 3);
    CHECK(MenuState_checked(&f.loop.menu_state, 0xfd35));
    CHECK(!MenuState_checked(&f.loop.menu_state, 0xfd34));
    MainLoop_dispatch_command(&f.loop, 0xfd31);  /* pause toggle */
    CHECK(f.input.state.sim_speed == 0);
    CHECK(f.input.state.saved_sim_speed == 3);
    CHECK(MenuState_checked(&f.loop.menu_state, 0xfd31));
    MainLoop_dispatch_command(&f.loop, 0xfd31);  /* resume */
    CHECK(f.input.state.sim_speed == 3);

    /* Save menu action reaches the hook. */
    MainLoop_dispatch_command(&f.loop, 0xfd05);
    CHECK(f.saves == 1);

    /* Disasters menu (bytes 0x51..): heat on/off, no-disasters. */
    MainLoop_dispatch_command(&f.loop, 0xfd53);  /* heat wave toggle */
    CHECK(f.sim.gHeatWaveInProgress == 1);
    CHECK(MenuState_checked(&f.loop.menu_state, 0xfd53));
    CHECK(f.disaster_bodies.size == 1);
    CHECK(f.disaster_bodies.data[0] == (0x884 | 0x10000));
    MainLoop_dispatch_command(&f.loop, 0xfd53);
    CHECK(f.sim.gHeatWaveInProgress == 0);
    CHECK(f.disaster_bodies.data[1] == 0x884);
    MainLoop_dispatch_command(&f.loop, 0xfd51);  /* plague */
    CHECK(f.sim.gPlagueInProgress == 1);
    CHECK(f.sim.gPlagueOrSTDInProgress == 1);
    MainLoop_dispatch_command(&f.loop, 0xfd5c);  /* no disasters gate */
    CHECK(f.sim.gNoDisasters == 1);
    CHECK(MenuState_checked(&f.loop.menu_state, 0xfd5c));

    /* Submenu command: counter 2 = Difficulty parent 0xfd23,
     * popup index 1 -> _DoCommand 0x842 (already current: no-op
     * handled), index 2 -> 0x7fc difficulty change. */
    MainLoop_dispatch_command(&f.loop, 0xf821);
    CHECK(f.sim.gDifficultyLevel == 0x842);
    MainLoop_dispatch_command(&f.loop, 0xf822);
    CHECK(f.sim.gDifficultyLevel == 0x7fc);
    /* Submenu counter 0 = Options parent 0xfd21, index 1 ->
     * _DoCommand 0x7d8 music toggle. */
    CHECK(f.sim.gMusicOn == 1);
    MainLoop_dispatch_command(&f.loop, 0xf801);
    CHECK(f.sim.gMusicOn == 0);
    MainLoop_dispatch_command(&f.loop, 0xf801);
    CHECK(f.sim.gMusicOn == 1);

    /* Window command 0xfdac = next song -> song 0 starts. */
    MainLoop_dispatch_command(&f.loop, 0xfdac);
    CHECK(f.loop.stats.songs_started == 1);
    CHECK(f.loop.stats.current_song == 0);
    CHECK(SoundPlayer_queued_frames(&f.loop.player) > 0);

    /* Unrouted _DoCommand is counted, not guessed. */
    size_t before = f.unrouted.size;
    CHECK(!MainLoop_do_command(&f.loop, 0x1234));
    CHECK(f.unrouted.size == before + 1);
    /* _DoCommand 0..4 speed semantics. */
    CHECK(MainLoop_do_command(&f.loop, 4));
    CHECK(f.input.state.sim_speed == 4);
    CHECK(MainLoop_do_command(&f.loop, 0));
    CHECK(f.input.state.sim_speed == 0);
    CHECK(MainLoop_do_command(&f.loop, 0));  /* resume to saved */
    CHECK(f.input.state.sim_speed == 4);
    fixture_free(&f);
}

static void test_dawdle_ticking(void) {
    Fixture f; fixture_init(&f);
    MainLoop_install_menu_bar(&f.loop, 0);
    /* Paused: frames service but never tick. */
    MainLoop_dispatch_command(&f.loop, 0xfd31);
    for (int i = 0; i < 100; ++i)
        MainLoop_on_timer_frame(&f.loop, 34, true);
    CHECK(f.world_ticks == 0);
    /* Speed 3 (no gate): ticks flow, capped at 4 per frame. */
    MainLoop_dispatch_command(&f.loop, 0xfd35);
    int before = f.world_ticks;
    for (int i = 0; i < 100; ++i)
        MainLoop_on_timer_frame(&f.loop, 34, true);
    CHECK(f.world_ticks > before);
    CHECK(f.world_ticks - before <= 400);
    /* Headless mode (tick_world_enabled=false): no world ticks
     * even at speed 4 -- the checksum-preservation contract. */
    MainLoop_dispatch_command(&f.loop, 0xfd36);
    before = f.world_ticks;
    for (int i = 0; i < 100; ++i)
        MainLoop_on_timer_frame(&f.loop, 34, false);
    CHECK(f.world_ticks == before);
    CHECK(f.loop.stats.frames == 300);
    fixture_free(&f);
}

static void test_tutor_progression(void) {
    Fixture f; fixture_init(&f);
    MainLoop_install_menu_bar(&f.loop, 0);
    TutorSetupEffects fx = MainLoop_start_tutorial(&f.loop);
    CHECK(fx.no_disasters);
    CHECK(f.sim.gNoDisasters == 1);
    CHECK(f.sim.gErosionFactor == 0x1f);
    CHECK(f.loop.menu_bar_id == 1);  /* tutorial bar installed */
    CHECK(f.loop.tutor.state.menu_installed);
    CHECK(f.loop.tutor.state.curr_msg == kSetupMsg);
    /* _SetupTutorial fired do_command(0x842) and do_command(3):
     * speed is now 3 (exact _DoCommandB semantics). */
    CHECK(f.input.state.sim_speed == 3);
    /* Drive frames: setup message auto-advances to kFirstMsg and
     * a help window message is shown. */
    for (int i = 0; i < 10 && f.tutor_msgs.size == 0; ++i)
        MainLoop_on_timer_frame(&f.loop, 34, false);
    CHECK(f.tutor_msgs.size > 0);
    CHECK(f.loop.tutor.state.curr_msg >= kFirstMsg);
    int first_msg = f.loop.tutor.state.curr_msg;
    /* Advance far past the auto-delay (0x96 ticks = 8250 ms for
     * the early messages): the tutor must move on. */
    for (int i = 0; i < 400; ++i)
        MainLoop_on_timer_frame(&f.loop, 34, false);
    CHECK(f.loop.tutor.state.curr_msg > first_msg);
    CHECK(f.loop.stats.tutor_messages >= 2);
    CHECK(f.loop.stats.tutor_engine_calls > 400);
    /* Player response path.  _TutorResponse is a no-op while an
     * auto-advance is already armed (success set by
     * _ShowTutorMessage; lifetutor.h), so first drive to a
     * message that is actually waiting for the player, then arm
     * success for it and see it advance.  (The quarantined
     * original responded to whatever message was current after
     * 400 frames -- an auto-advance one -- and expected it to
     * move within 5 frames.) */
    for (int i = 0; i < 5000 && MainLoop_tutor_active(&f.loop) &&
                    f.loop.tutor.state.success; ++i)
        MainLoop_on_timer_frame(&f.loop, 34, false);
    CHECK(MainLoop_tutor_active(&f.loop) &&
          !f.loop.tutor.state.success);
    int msg = f.loop.tutor.state.curr_msg;
    MainLoop_tutor_response(&f.loop, msg, 0);
    for (int i = 0; i < 5; ++i)
        MainLoop_on_timer_frame(&f.loop, 34, false);
    CHECK(f.loop.tutor.state.curr_msg != msg ||
          !MainLoop_tutor_active(&f.loop));
    /* Bagging restores menu 0. */
    Tutor_bag(&f.loop.tutor);
    CHECK(f.loop.menu_bar_id == 0);
    CHECK(!MainLoop_tutor_active(&f.loop));
    fixture_free(&f);
}

static void test_audio_path(void) {
    Fixture f; fixture_init(&f);
    /* SFX: decode -> queue -> sink on timer frames. */
    CHECK(MainLoop_play_sfx_id(&f.loop, 10000, 0));
    CHECK(f.loop.stats.sfx_played == 1);
    CHECK(SoundPlayer_queued_frames(&f.loop.sound.sfx_player) > 0);
    size_t queued = SoundPlayer_queued_frames(&f.loop.sound.sfx_player);
    for (int i = 0; i < 200 && SoundPlayer_playing(&f.loop.sound.sfx_player); ++i)
        MainLoop_on_timer_frame(&f.loop, 34, false);
    CHECK(!SoundPlayer_playing(&f.loop.sound.sfx_player));
    PcmBuffer played_sfx = MemorySink_buffer(&f.sink);
    CHECK(PcmBuffer_frames(&played_sfx) == queued);
    PcmBuffer_free(&played_sfx);
    CHECK(f.loop.stats.audio_frames_written == queued);
    /* Unreachable id and sound-off gating drop, counted. */
    CHECK(!MainLoop_play_sfx_id(&f.loop, 10005, 0));
    f.sim.gSoundOn = 0;
    f.sim.gAnimalSoundOn = 0;
    CHECK(!MainLoop_play_sfx_id(&f.loop, 10000, 0));
    CHECK(f.loop.stats.sfx_dropped == 2);
    f.sim.gSoundOn = 1;

    /* Song: SMF -> rendered PCM -> sink; deterministic bytes. */
    CHECK(MainLoop_begin_song_id(&f.loop, 0));
    CHECK(!MainLoop_begin_song_id(&f.loop, 5));   /* no index 5 */
    CHECK(!MainLoop_begin_song_id(&f.loop, 9));   /* out of range */
    size_t song_frames = SoundPlayer_queued_frames(&f.loop.player);
    CHECK(song_frames == 22050);       /* 1.0 s at sink rate */
    MemorySink_clear(&f.sink);
    for (int i = 0; i < 100 && SoundPlayer_playing(&f.loop.player); ++i)
        MainLoop_on_timer_frame(&f.loop, 34, false);
    PcmBuffer played = MemorySink_buffer(&f.sink);
    CHECK(PcmBuffer_frames(&played) == song_frames);
    /* Non-silent, and the first note region differs from the chord
     * region (different pitches actually rendered). */
    long energy_first = 0, energy_second = 0;
    for (size_t i = 0; i < played.samples.size / 2; ++i)
        energy_first += labs(played.samples.data[i]);
    for (size_t i = played.samples.size / 2; i < played.samples.size; ++i)
        energy_second += labs(played.samples.data[i]);
    CHECK(energy_first > 0);
    CHECK(energy_second > energy_first);  /* two notes vs one */
    PcmBuffer_free(&played);

    /* Renderer determinism + WAV artefact bytes. */
    SlBytes smf_bytes; sl_bytes_init(&smf_bytes);
    synthetic_smf(&smf_bytes);
    Smf smf = parse_smf(sound_byte_span_bytes(&smf_bytes));
    CHECK(smf.ok);
    MidiRenderOptions options;
    MidiRenderOptions_init(&options);
    MidiRenderResult r1 = render_smf_to_pcm(&smf, &options);
    MidiRenderResult r2 = render_smf_to_pcm(&smf, &options);
    CHECK(r1.ok && r2.ok);
    CHECK(r1.notes_rendered == 3);
    CHECK(r1.pcm.samples.size == r2.pcm.samples.size &&
          (r1.pcm.samples.size == 0 ||
           memcmp(r1.pcm.samples.data, r2.pcm.samples.data,
                  r1.pcm.samples.size * sizeof(int16_t)) == 0));
    CHECK(fabs(r1.duration_seconds - 1.0) < 0.01);
    SlBytes wav = wav_bytes_pcm16(&r1.pcm);
    CHECK(wav.size == 44 + r1.pcm.samples.size * 2);
    /* Guarded: the quarantined original memcmp'd wav.data()
     * unconditionally, which segfaulted on the empty wav its
     * broken SMF produced. */
    CHECK(wav.size >= 4 && memcmp(wav.data, "RIFF", 4) == 0);
    sl_bytes_free(&wav);
    /* Cap + error paths.  0.25 s at 22050 Hz is 5512.5 frames;
     * the renderer rounds to nearest (5513), it does not
     * truncate -- the quarantined original expected 22050/4. */
    MidiRenderOptions capped;
    MidiRenderOptions_init(&capped);
    capped.max_seconds = 0.25;
    MidiRenderResult rc = render_smf_to_pcm(&smf, &capped);
    CHECK(rc.ok && PcmBuffer_frames(&rc.pcm) == 5513);
    MidiRenderResult_free(&rc);
    Smf bad; Smf_init(&bad);
    MidiRenderResult rb = render_smf_to_pcm(&bad, &options);
    CHECK(!rb.ok);
    MidiRenderResult_free(&rb);
    Smf_free(&bad);
    MidiRenderResult_free(&r1);
    MidiRenderResult_free(&r2);
    Smf_free(&smf);
    sl_bytes_free(&smf_bytes);
    /* Music-off gate. */
    f.sim.gMusicOn = 0;
    CHECK(!MainLoop_begin_song_id(&f.loop, 0));
    fixture_free(&f);
}

typedef struct {
    int index, type;
    SlBytes payload;
} WingalfRecord;
typedef struct {
    WingalfRecord *data;
    size_t size, cap;
} WingalfRecordVec;

static uint32_t rd32(const SlBytes *b, size_t o) {
    return (uint32_t)b->data[o] |
           ((uint32_t)b->data[o + 1] << 8) |
           ((uint32_t)b->data[o + 2] << 16) |
           ((uint32_t)b->data[o + 3] << 24);
}
static void load_wingalf(const char *dir, WingalfRecordVec *out) {
    char path[1024];
    SlBytes dat, ndx;
    sl_bytes_init(&dat); sl_bytes_init(&ndx);
    if (sl_path_join(path, sizeof path, dir, "WINGALF.DAT"))
        sl_read_file(path, &dat);
    if (sl_path_join(path, sizeof path, dir, "WINGALF.NDX"))
        sl_read_file(path, &ndx);
    if (dat.size >= 14 && ndx.size >= 20) {
        uint32_t count = rd32(&ndx, 0);
        for (uint32_t i = 0; i < count; ++i) {
            size_t e = 20 + (size_t)i * 8;
            if (e + 8 > ndx.size) break;
            uint32_t off = rd32(&ndx, e);
            int index = ndx.data[e + 4] | (ndx.data[e + 5] << 8);
            int type = ndx.data[e + 6];
            size_t pos = 14 + off;
            if (pos + 10 > dat.size) continue;
            size_t size = dat.data[pos + 6] | (dat.data[pos + 7] << 8);
            if (pos + 10 + size > dat.size) continue;
            WingalfRecord r;
            r.index = index;
            r.type = type;
            sl_bytes_init(&r.payload);
            sl_bytes_append(&r.payload, dat.data + pos + 10, size);
            SL_VEC_PUSH(*out, r);
        }
    }
    sl_bytes_free(&dat);
    sl_bytes_free(&ndx);
}

typedef struct {
    WingalfRecordVec records;
    int world_ticks;
} DiscCtx;

static bool disc_load_menu_bar(void *ctx, int menu_id, MenuBar *out) {
    DiscCtx *d = (DiscCtx *)ctx;
    for (size_t i = 0; i < d->records.size; ++i) {
        WingalfRecord *r = &d->records.data[i];
        if (r->type == 6 && r->index == menu_id) {
            parse_menu_bar(
                sl_const_byte_span(r->payload.data, r->payload.size),
                out);
            return out->ok;
        }
    }
    return false;
}
static bool disc_load_song(void *ctx, int song_id, SlBytes *out) {
    DiscCtx *d = (DiscCtx *)ctx;
    for (size_t i = 0; i < d->records.size; ++i) {
        WingalfRecord *r = &d->records.data[i];
        if (r->type == 20 && r->index == song_id) {
            sl_bytes_assign(out, &r->payload);
            return true;
        }
    }
    return false;
}
static bool disc_load_sfx(void *ctx, int index, SlBytes *out_payload,
                          int *out_type) {
    DiscCtx *d = (DiscCtx *)ctx;
    static const int types[] = {51, 5};
    for (size_t t = 0; t < 2; ++t)
        for (size_t i = 0; i < d->records.size; ++i) {
            WingalfRecord *r = &d->records.data[i];
            if (r->type == types[t] && r->index == index) {
                sl_bytes_assign(out_payload, &r->payload);
                *out_type = types[t];
                return true;
            }
        }
    return false;
}
static void disc_tick_world(void *ctx, int ticks) {
    ((DiscCtx *)ctx)->world_ticks += ticks;
}

static void test_disc(const char *arg) {
    char dir[1024], probe[1024];
    snprintf(dir, sizeof dir, "%s", arg);
    if (sl_path_join(probe, sizeof probe, dir, "WINGALF.DAT") &&
        !sl_file_exists(probe)) {
        char sub[1024];
        if (sl_path_join(sub, sizeof sub, dir, "SIMLIFE/WINGALF.DAT") &&
            sl_file_exists(sub))
            snprintf(dir, sizeof dir, "%s/SIMLIFE", arg);
    }
    if (!sl_path_join(probe, sizeof probe, dir, "WINGALF.DAT") ||
        !sl_file_exists(probe)) {
        printf("disc data not found under %s; skipped\n", arg);
        return;
    }
    DiscCtx d;
    memset(&d, 0, sizeof d);
    load_wingalf(dir, &d.records);
    CHECK(d.records.size == 1336);

    SimState sim; SimState_init(&sim);
    sim.gSoundOn = 1;
    sim.gAnimalSoundOn = 1;
    sim.gMusicOn = 1;
    sim.gDifficultyLevel = 0x842;
    MemorySink sink; MemorySink_init(&sink, 22050, 1);
    MainLoopHooks hooks;
    MainLoopHooks_init(&hooks);
    hooks.load_menu_bar.fn = disc_load_menu_bar;
    hooks.load_menu_bar.ctx = &d;
    hooks.load_song_smf.fn = disc_load_song;
    hooks.load_song_smf.ctx = &d;
    hooks.load_sfx_payload.fn = disc_load_sfx;
    hooks.load_sfx_payload.ctx = &d;
    hooks.tick_world.fn = disc_tick_world;
    hooks.tick_world.ctx = &d;
    MainLoop loop;
    MainLoop_init(&loop, &sim, MemorySink_as_sink(&sink), &hooks);
    InputHooks input_hooks;
    MainLoop_make_input_hooks(&loop, &input_hooks);
    GameInputHandler input;
    GameInputHandler_init(&input, &sim, &input_hooks);
    MainLoop_bind_input(&loop, &input);

    /* Real menu bar 0 + submenu dispatch into difficulty. */
    CHECK(MainLoop_install_menu_bar(&loop, 0));
    CHECK(MainLoop_menu_bar(&loop)->menus.size == 6);
    MainLoop_dispatch_command(&loop, 0xfd35);
    CHECK(input.state.sim_speed == 3);
    MainLoop_dispatch_command(&loop, 0xf822);  /* difficulty idx 2 */
    CHECK(sim.gDifficultyLevel == 0x7fc);
    MainLoop_dispatch_command(&loop, 0xf821);  /* back to 0x842 */
    CHECK(sim.gDifficultyLevel == 0x842);
    /* Real disasters menu byte. */
    MainLoop_dispatch_command(&loop, 0xfd53);
    CHECK(sim.gHeatWaveInProgress == 1);
    MainLoop_dispatch_command(&loop, 0xfd53);
    CHECK(sim.gHeatWaveInProgress == 0);

    /* Every real song renders to non-silent PCM and plays to sink. */
    int songs = 0;
    for (int id = 0; id <= 8; ++id) {
        if (id == 5) {
            CHECK(!MainLoop_begin_song_id(&loop, id));
            continue;
        }
        CHECK(MainLoop_begin_song_id(&loop, id));
        size_t frames = SoundPlayer_queued_frames(&loop.player);
        CHECK(frames > 22050);  /* longer than a second */
        long energy = 0;
        MemorySink_clear(&sink);
        for (int i = 0; i < 20000 && SoundPlayer_playing(&loop.player);
             ++i)
            MainLoop_on_timer_frame(&loop, 34, false);
        PcmBuffer played = MemorySink_buffer(&sink);
        for (size_t i = 0; i < played.samples.size; ++i)
            energy += labs(played.samples.data[i]);
        PcmBuffer_free(&played);
        CHECK(energy > 0);
        printf("song %d frames=%zu energy=%ld\n", id, frames, energy);
        ++songs;
    }
    CHECK(songs == 8);

    /* Real SFX ids decode and queue (10005 unreachable). */
    for (int id = 10000; id <= 10010; ++id) {
        bool ok = MainLoop_play_sfx_id(&loop, id, 0);
        CHECK(ok == (id != 10005));
    }
    CHECK(loop.stats.sfx_played == 10);

    /* Tutor against real menu bars 1 -> 0. */
    MainLoop_start_tutorial(&loop);
    CHECK(loop.menu_bar_id == 1);
    CHECK(MainLoop_menu_bar(&loop)->menus.size == 7);
    for (int i = 0; i < 400; ++i)
        MainLoop_on_timer_frame(&loop, 34, false);
    CHECK(loop.stats.tutor_messages >= 1);
    Tutor_bag(&loop.tutor);
    CHECK(loop.menu_bar_id == 0);

    GameInputHandler_free(&input);
    MainLoop_free(&loop);
    MemorySink_free(&sink);
    for (size_t i = 0; i < d.records.size; ++i)
        sl_bytes_free(&d.records.data[i].payload);
    SL_VEC_FREE(d.records);
}

int main(int argc, char **argv) {
    test_menu_dispatch();
    test_dawdle_ticking();
    test_tutor_progression();
    test_audio_path();
    if (argc > 1) test_disc(argv[1]);
    printf("mainloop8_test: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
