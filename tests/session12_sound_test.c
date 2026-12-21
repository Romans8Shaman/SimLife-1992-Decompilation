/* Session 12 slice D: sound main-loop adoption layer.
 * Synthetic tests always run; optional argv = disc dir
 * (work/disc or work/disc/SIMLIFE) adds: TITLE song through
 * SoundMain_begin_title_song -> flush -> MemorySink checksum
 * (deterministic, double-run identical), all 8 song indices via
 * SOUND/ *.MID names, and SFX ids through the exact gate with
 * WINGALF payloads.  No audio data is stored; checksums only. */
#include "c_util.h"
#include "sound_main.h"
#include "ui_draw.h" /* WingalfArchive (disc SFX payloads) */

#include <stdio.h>
#include <string.h>

static int checks = 0, failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        ++checks;                                                       \
        if (!(cond)) {                                                  \
            ++failures;                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
        }                                                               \
    } while (0)

/* Minimal format-0 SMF: one note, PPQ 480, default tempo.
 * MThd + MTrk(note on 60 vel 100, delta 480, note off, EOT). */
static const uint8_t kSmf[] = {
    'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 0x01, 0xe0,
    'M', 'T', 'r', 'k', 0, 0, 0, 13,
    0x00, 0x90, 60, 100,
    0x83, 0x60, 0x80, 60, 64,
    0x00, 0xff, 0x2f, 0x00};
/* Synthetic type-5 DPCM: delta table + packed nibbles. */
static uint8_t kDpcm[16 + 64];

typedef struct {
    int song_requests[16];
    int song_count;
    const uint8_t *smf;
    size_t smf_size;
    bool fail_song;
} Fixture;
static bool hook_song(void *ctx, int index, SlBytes *out) {
    Fixture *f = (Fixture *)ctx;
    if (f->song_count < 16) f->song_requests[f->song_count] = index;
    ++f->song_count;
    if (f->fail_song || index < 0 || index > 8 || index == 5)
        return false;
    sl_bytes_assign(out, &(SlBytes){(uint8_t *)f->smf, f->smf_size,
                                    f->smf_size});
    return true;
}
static bool hook_sfx(void *ctx, int index, SlBytes *out, int *type) {
    (void)ctx;
    if (index < 16 || index > 26) return false;
    sl_bytes_assign(out, &(SlBytes){kDpcm, sizeof kDpcm, sizeof kDpcm});
    *type = 5;
    return true;
}
static int beep_count = 0;
static void hook_beep(void *ctx) {
    (void)ctx;
    ++beep_count;
}
static void fixture_init(Fixture *f, MemorySink *sink, SoundMain *sm,
                         SoundMainConfig *cfg) {
    SoundMainHooks hooks;
    memset(f, 0, sizeof *f);
    f->smf = kSmf;
    f->smf_size = sizeof kSmf;
    MemorySink_init(sink, 22050, 1);
    SoundMainHooks_init(&hooks);
    hooks.load_song_smf.fn = hook_song;
    hooks.load_song_smf.ctx = f;
    hooks.load_sfx_payload.fn = hook_sfx;
    hooks.load_sfx_payload.ctx = f;
    hooks.beep.fn = hook_beep;
    SoundMain_init(sm, MemorySink_as_sink(sink), &hooks, cfg);
}
static uint64_t flush_checksum(SoundMain *sm, MemorySink *sink,
                               size_t *frames) {
    PcmBuffer buf;
    uint64_t sum;
    size_t flushed = SoundMain_flush(sm);
    buf = MemorySink_buffer(sink);
    sum = pcm_checksum_fnv1a64(&buf);
    if (frames) *frames = flushed;
    CHECK(flushed == PcmBuffer_frames(&buf));
    PcmBuffer_free(&buf);
    MemorySink_clear(sink);
    return sum;
}

static void test_identity_and_triggers(void) {
    size_t total = 0;
    const SoundTrigger *t = sound_trigger_table(&total);
    CHECK(total == 62);
    CHECK(sound_trigger_count_of_kind(SoundTrigger_Sfx) == 23);
    CHECK(sound_trigger_count_of_kind(SoundTrigger_BeginSong) == 23);
    CHECK(sound_trigger_count_of_kind(SoundTrigger_EndSong) == 9);
    CHECK(sound_trigger_count_of_kind(SoundTrigger_StopSong) == 1);
    CHECK(sound_trigger_count_of_kind(SoundTrigger_Beep) == 6);
    for (size_t i = 0; i < total; ++i) {
        CHECK(t[i].caller != NULL && t[i].site != NULL);
        if (t[i].kind == SoundTrigger_Sfx)
            CHECK(t[i].id >= 10000 && t[i].id <= 10010 &&
                  t[i].id != 10005);
        if (t[i].kind == SoundTrigger_BeginSong && t[i].id >= 0)
            CHECK(t[i].id != SOUND_SONG_MISSING);
    }
    CHECK(strcmp(sound_song_name(0), "DEATH") == 0);
    CHECK(strcmp(sound_song_name(6), "TITLE") == 0);
    CHECK(strcmp(sound_song_name(8), "DIE") == 0);
    CHECK(sound_song_name(5) == NULL);
    CHECK(sound_song_name(9) == NULL && sound_song_name(-1) == NULL);
    CHECK(sound_song_index_for_sz_code(0x2af9) == 0);
    CHECK(sound_song_index_for_sz_code(0x2aff) == 6);
    CHECK(sound_song_index_for_sz_code(0x2b01) == 8);
    CHECK(sound_song_index_for_sz_code(0x2b02) == -1);
    /* Signed-compare quirk: below-base codes pass with negative
     * index and drop at load (faithful, see header). */
    CHECK(sound_song_index_for_sz_code(0) == -0x2af9);
    CHECK(sound_sz_code_for_song_index(6) == 0x2aff);
    CHECK(sound_sz_code_for_song_index(5) == 0x2afe);
    CHECK(sound_song_index_for_daily_code(5) == SOUND_SONG_PLAGUE);
    CHECK(sound_song_index_for_daily_code(8) == SOUND_SONG_WARN);
    CHECK(sound_song_index_for_daily_code(4) == SOUND_SONG_MAN);
    CHECK(sound_song_index_for_daily_code(2) == SOUND_SONG_EVO);
    CHECK(sound_song_index_for_daily_code(0) == -1);
    CHECK(sound_sfx_id_for_daily_code(0) == 10006);
    CHECK(sound_sfx_id_for_daily_code(4) == 10010);
    CHECK(sound_sfx_id_for_daily_code(5) == -1);
    CHECK(sound_song_for_extinction(true) == SOUND_SONG_ALLDIE);
    CHECK(sound_song_for_extinction(false) == SOUND_SONG_DEATH);
    CHECK(sound_song_volume_for_extinction(false) == 0x3e);
    CHECK(sound_song_for_hilite_death() == SOUND_SONG_DIE);
}

static void test_gate_truth_table(void) {
    /* other=0, animal=0: everything silent. */
    for (int id = 10000; id <= 10010; ++id)
        CHECK(!sound_sfx_gate_allows(id, false, false));
    /* other=1, animal=0: only 10000/10003/10007. */
    for (int id = 10000; id <= 10010; ++id) {
        bool want = id == 10000 || id == 10003 || id == 10007;
        CHECK(sound_sfx_gate_allows(id, true, false) == want);
    }
    /* animal=1 (either other): all except 10005. */
    for (int id = 10000; id <= 10010; ++id) {
        CHECK(sound_sfx_gate_allows(id, false, true) == (id != 10005));
        CHECK(sound_sfx_gate_allows(id, true, true) == (id != 10005));
    }
    CHECK(!sound_sfx_gate_allows(9999, true, true));
    CHECK(!sound_sfx_gate_allows(10011, true, true));
}

static void test_config(void) {
    SoundMainConfig cfg;
    SoundMainConfig_init(&cfg);
    CHECK(!cfg.music_on && !cfg.animal_sound_on && cfg.other_sound_on);
    CHECK(cfg.sound_mode == 1 && !cfg.sound_mode_present);
    CHECK(sound_main_config_parse_cfg(
        &cfg, "Display Mode: ?\nSound Mode: 1\n"));
    CHECK(cfg.sound_mode == 1 && cfg.sound_mode_present);
    CHECK(sound_main_config_parse_cfg(&cfg, "Sound Mode: 0\r\n"));
    CHECK(cfg.sound_mode == 0);
    CHECK(!sound_main_config_parse_cfg(&cfg, "Display Mode: ?\n"));
    CHECK(cfg.sound_mode == 0); /* unchanged */
    CHECK(sound_main_config_parse_profile(
              &cfg, "[SimLife]\nmusic=1\nanimalsound=1\n"
                    "othersound=0\nautoscroll=1\n[Other]\nmusic=0\n") ==
          3);
    CHECK(cfg.music_on && cfg.animal_sound_on && !cfg.other_sound_on);
    /* Missing keys keep current values (GetProfileInt default). */
    CHECK(sound_main_config_parse_profile(&cfg, "[SimLife]\n") == 0);
    CHECK(cfg.music_on);
    {
        SlString text = sound_main_config_profile_text(&cfg);
        SoundMainConfig cfg2;
        SoundMainConfig_init(&cfg2);
        CHECK(sound_main_config_parse_profile(
                  &cfg2, sl_string_cstr(&text)) == 3);
        CHECK(cfg2.music_on && cfg2.animal_sound_on &&
              !cfg2.other_sound_on);
        sl_string_free(&text);
    }
}

static void test_adoption_flow(void) {
    Fixture f;
    MemorySink sink;
    SoundMain sm;
    SoundMainConfig cfg;
    size_t frames = 0;
    uint64_t sum1, sum2;
    SoundMainConfig_init(&cfg);
    cfg.music_on = true;
    cfg.animal_sound_on = true;
    fixture_init(&f, &sink, &sm, &cfg);

    /* Title at startup, deterministic flush checksum, twice. */
    CHECK(SoundMain_begin_title_song(&sm));
    CHECK(sm.stats.current_song == SOUND_SONG_TITLE);
    CHECK(sm.stats.last_song_volume == 126);
    sum1 = flush_checksum(&sm, &sink, &frames);
    CHECK(frames > 0);
    CHECK(SoundMain_begin_title_song(&sm));
    sum2 = flush_checksum(&sm, &sink, NULL);
    CHECK(sum1 == sum2);
    printf("synthetic title frames=%zu checksum=%016llx\n", frames,
           (unsigned long long)sum1);

    /* Volume arg is dead: 63 vs 126 render identically. */
    CHECK(SoundMain_begin_song_index(&sm, SOUND_SONG_WARN, 63));
    sum1 = flush_checksum(&sm, &sink, NULL);
    CHECK(SoundMain_begin_song_index(&sm, SOUND_SONG_WARN, 126));
    sum2 = flush_checksum(&sm, &sink, NULL);
    CHECK(sum1 == sum2);

    /* Master gain does scale; mute stops the queue. */
    SoundMain_set_master_gain_q8(&sm, 128);
    CHECK(SoundMain_begin_song_index(&sm, SOUND_SONG_WARN, 63));
    sum2 = flush_checksum(&sm, &sink, NULL);
    CHECK(sum1 != sum2);
    SoundMain_set_master_gain_q8(&sm, 256);
    CHECK(SoundMain_begin_song_index(&sm, SOUND_SONG_WARN, 63));
    SoundMain_set_master_gain_q8(&sm, 0);
    CHECK(sm.stats.current_song == -1);
    CHECK(SoundPlayer_queued_frames(&sm.player) == 0);
    SoundMain_set_master_gain_q8(&sm, 256);

    /* Music gate, missing index, out-of-range SZ code. */
    sm.config.music_on = false;
    CHECK(!SoundMain_begin_title_song(&sm));
    sm.config.music_on = true;
    CHECK(!SoundMain_begin_song_index(&sm, SOUND_SONG_MISSING, 63));
    CHECK(!SoundMain_begin_song_sz(&sm, 0x2b02, 63));
    CHECK(!SoundMain_begin_song_sz(&sm, 0, 63)); /* negative index */

    /* Cycle: 0,1,2,3,4,6,7,8,0 (skips 5, wraps). */
    {
        static const int want[9] = {0, 1, 2, 3, 4, 6, 7, 8, 0};
        f.song_count = 0;
        for (int i = 0; i < 9; ++i) {
            CHECK(SoundMain_cycle_next_song(&sm));
            CHECK(f.song_requests[i] == want[i]);
            SoundMain_flush(&sm);
            MemorySink_clear(&sink);
        }
    }

    /* SFX through exact gate + limiter. */
    CHECK(SoundMain_play_sfx_id(&sm, 10000, 0));
    CHECK(!SoundMain_play_sfx_id(&sm, 10005, 0));
    sm.config.animal_sound_on = false; /* other still on */
    CHECK(SoundMain_play_sfx_id(&sm, 10000, 0));
    CHECK(!SoundMain_play_sfx_id(&sm, 10008, 0)); /* animal branch */
    CHECK(!SoundMain_play_sfx_id(&sm, 10001, 0));
    sm.config.other_sound_on = false;
    sm.config.animal_sound_on = true; /* fallthrough plays 10000 */
    CHECK(SoundMain_play_sfx_id(&sm, 10000, 0));
    CHECK(SoundMain_play_sfx_id(&sm, 10008, 0));
    sum1 = flush_checksum(&sm, &sink, &frames);
    CHECK(frames > 0);
    printf("synthetic sfx frames=%zu checksum=%016llx\n", frames,
           (unsigned long long)sum1);
    /* Limiter: birth id plays 1,2 then 1-in-16. */
    {
        int played = 0;
        for (int i = 0; i < 32; ++i)
            if (SoundMain_play_sfx_id(&sm, 10001, 0)) ++played;
        CHECK(played == 3); /* counts 1,2,16 */
        SoundMain_flush(&sm);
        MemorySink_clear(&sink);
    }
    /* Daily adapters. */
    CHECK(SoundMain_daily_begin_song(&sm, 5)); /* PLAGUE */
    CHECK(sm.stats.current_song == SOUND_SONG_PLAGUE);
    SoundMain_flush(&sm);
    MemorySink_clear(&sink);
    CHECK(SoundMain_daily_play_sound(&sm, 1, 0)); /* crater 10007 */
    SoundMain_flush(&sm);
    MemorySink_clear(&sink);

    /* Beep hook, toggles, deactivate/activate, tutorial. */
    beep_count = 0;
    SoundMain_beep(&sm);
    CHECK(beep_count == 1 && sm.stats.beeps == 1);
    CHECK(SoundMain_toggle_music(&sm, false, true, false) == -1);
    CHECK(SoundMain_toggle_music(&sm, true, false, false) == -1);
    CHECK(SoundMain_toggle_music(&sm, true, true, false) == 0);
    CHECK(sm.stats.current_song == -1); /* EndSong on toggle off */
    f.song_count = 0;
    CHECK(SoundMain_toggle_music(&sm, true, true, false) == 1);
    CHECK(f.song_count == 0); /* no restart without option key */
    CHECK(SoundMain_toggle_music(&sm, true, true, true) == 0);
    CHECK(SoundMain_toggle_music(&sm, true, true, true) == 1);
    CHECK(f.song_count == 1 && f.song_requests[0] == SOUND_SONG_TITLE);
    SoundMain_flush(&sm);
    MemorySink_clear(&sink);
    SoundMain_deactivate(&sm);
    CHECK(!sm.config.music_on && !sm.config.animal_sound_on &&
          !sm.config.other_sound_on);
    CHECK(!SoundMain_play_sfx_id(&sm, 10000, 0));
    SoundMain_activate(&sm);
    CHECK(sm.config.music_on && sm.config.animal_sound_on);
    CHECK(sm.stats.current_song == -1); /* no restart on activate */
    SoundMain_tutorial_setup(&sm, true);
    CHECK(sm.config.animal_sound_on && sm.config.other_sound_on);
    SoundMain_tutorial_setup(&sm, false);
    CHECK(!sm.config.animal_sound_on && !sm.config.other_sound_on);
    CHECK(!SoundMain_tutorial_completed(&sm));
    SoundMain_free(&sm);
    MemorySink_free(&sink);
}

static bool resolve_dir(const char *arg, char *out, size_t cap) {
    char probe[8192];
    if (sl_path_join(probe, sizeof probe, arg, "WINGALF.DAT") &&
        sl_file_exists(probe)) {
        snprintf(out, cap, "%s", arg);
        return true;
    }
    if (sl_path_join(out, cap, arg, "SIMLIFE") &&
        sl_path_join(probe, sizeof probe, out, "WINGALF.DAT") &&
        sl_file_exists(probe))
        return true;
    return false;
}

typedef struct {
    char dir[4096];
    WingalfArchive archive;
    bool have_archive;
} DiscFixture;
static bool disc_song(void *ctx, int index, SlBytes *out) {
    DiscFixture *d = (DiscFixture *)ctx;
    const char *name = sound_song_name(index);
    char path[8192], file[64];
    if (!name) return false;
    snprintf(file, sizeof file, "SOUND/%s.MID", name);
    return sl_path_join(path, sizeof path, d->dir, file) &&
           sl_read_file(path, out);
}
static bool disc_sfx(void *ctx, int index, SlBytes *out, int *type) {
    DiscFixture *d = (DiscFixture *)ctx;
    SlConstByteSpan payload = {NULL, 0};
    if (!d->have_archive) return false;
    if (WingalfArchive_find_payload(&d->archive, index, 51, NULL,
                                    &payload)) {
        *type = 51;
    } else if (WingalfArchive_find_payload(&d->archive, index, 5,
                                           NULL, &payload)) {
        *type = 5;
    } else {
        return false;
    }
    sl_bytes_assign(out, &(SlBytes){(uint8_t *)payload.data,
                                    payload.size, payload.size});
    return true;
}
static void test_disc(const char *arg) {
    DiscFixture d;
    MemorySink sink;
    SoundMain sm;
    SoundMainConfig cfg;
    SoundMainHooks hooks;
    SlBytes dat, ndx;
    char path[8192];
    size_t frames = 0;
    uint64_t sum1, sum2;
    memset(&d, 0, sizeof d);
    if (!resolve_dir(arg, d.dir, sizeof d.dir)) {
        printf("disc data not found under %s; skipped\n", arg);
        return;
    }
    sl_bytes_init(&dat);
    sl_bytes_init(&ndx);
    WingalfArchive_init(&d.archive);
    if (sl_path_join(path, sizeof path, d.dir, "WINGALF.DAT") &&
        sl_read_file(path, &dat) &&
        sl_path_join(path, sizeof path, d.dir, "WINGALF.NDX") &&
        sl_read_file(path, &ndx)) {
        SlString error;
        sl_string_init(&error);
        d.have_archive = parse_wingalf_archive(
            &dat, sl_const_byte_span(ndx.data, ndx.size), &d.archive,
            &error);
        sl_string_free(&error);
    }
    sl_bytes_free(&dat);
    sl_bytes_free(&ndx);
    CHECK(d.have_archive);

    SoundMainConfig_init(&cfg);
    cfg.music_on = true;
    cfg.animal_sound_on = true;
    cfg.other_sound_on = true;
    MemorySink_init(&sink, 22050, 1);
    SoundMainHooks_init(&hooks);
    hooks.load_song_smf.fn = disc_song;
    hooks.load_song_smf.ctx = &d;
    hooks.load_sfx_payload.fn = disc_sfx;
    hooks.load_sfx_payload.ctx = &d;
    SoundMain_init(&sm, MemorySink_as_sink(&sink), &hooks, &cfg);

    /* Title through the adoption layer: mono 22050, exact song
     * duration (no tail in render_smf_to_pcm), deterministic. */
    CHECK(SoundMain_begin_title_song(&sm));
    sum1 = flush_checksum(&sm, &sink, &frames);
    CHECK(SoundMain_begin_title_song(&sm));
    sum2 = flush_checksum(&sm, &sink, NULL);
    CHECK(sum1 == sum2);
    printf("disc TITLE via SoundMain frames=%zu checksum=%016llx\n",
           frames, (unsigned long long)sum1);
    /* Every song index starts; 5 drops. */
    for (int i = 0; i < SOUND_SONG_COUNT; ++i) {
        bool ok = SoundMain_begin_song_index(&sm, i, 63);
        CHECK(ok == (i != SOUND_SONG_MISSING));
        SoundMain_flush(&sm);
        MemorySink_clear(&sink);
    }
    /* Every SFX id through the gate; 10005 drops. */
    for (int id = 10000; id <= 10010; ++id) {
        bool ok = SoundMain_play_sfx_id(&sm, id, 0);
        CHECK(ok == (id != 10005));
        size_t flushed = SoundMain_flush(&sm);
        if (id != 10005) CHECK(flushed > 0);
        MemorySink_clear(&sink);
    }
    SoundMain_free(&sm);
    MemorySink_free(&sink);
    WingalfArchive_free(&d.archive);
}


/* --- Session 13: MainLoop plumbing, cycle, engine/sim_one hooks --- */
#include "engine_loops.h"
#include "input_handlers.h"
#include "main_loop.h"
#include "sim_one.h"
#include "sim_state.h"

typedef struct {
    SimState sim;
    MemorySink sink;
    Fixture fx; /* song/sfx payload hooks */
    MainLoop loop;
    GameInputHandler input;
    int beeps;
} LoopFixture;
static void loop_beep(void *ctx) { ++((LoopFixture *)ctx)->beeps; }
static void loop_fixture_init(LoopFixture *f) {
    MainLoopHooks hooks;
    InputHooks input_hooks;
    memset(f, 0, sizeof *f);
    SimState_init(&f->sim);
    MemorySink_init(&f->sink, 22050, 1);
    memset(&f->fx, 0, sizeof f->fx);
    f->fx.smf = kSmf;
    f->fx.smf_size = sizeof kSmf;
    MainLoopHooks_init(&hooks);
    hooks.load_song_smf.fn = hook_song;
    hooks.load_song_smf.ctx = &f->fx;
    hooks.load_sfx_payload.fn = hook_sfx;
    hooks.load_sfx_payload.ctx = &f->fx;
    hooks.beep.fn = loop_beep;
    hooks.beep.ctx = f;
    MainLoop_init(&f->loop, &f->sim, MemorySink_as_sink(&f->sink),
                  &hooks);
    MainLoop_make_input_hooks(&f->loop, &input_hooks);
    GameInputHandler_init(&f->input, &f->sim, &input_hooks);
    MainLoop_bind_input(&f->loop, &f->input);
}
static void loop_fixture_free(LoopFixture *f) {
    GameInputHandler_free(&f->input);
    MainLoop_free(&f->loop);
    MemorySink_free(&f->sink);
}
static void loop_flush_clear(LoopFixture *f) {
    SoundMain_flush(&f->loop.sound);
    MemorySink_clear(&f->sink);
}

static void test_mainloop_gate_and_limiter(void) {
    LoopFixture f;
    loop_fixture_init(&f);
    /* Exact gate truth table through MainLoop, flags set on sim
     * AFTER init (delegate sync).  Regression: other=1,animal=0
     * must silence 10001/10002/10004/10006/10008/10009/10010 --
     * the old both-off gate played them. */
    for (int other = 0; other <= 1; ++other) {
        for (int animal = 0; animal <= 1; ++animal) {
            int played = 0, dropped = 0;
            f.sim.gSoundOn = (int16_t)other;
            f.sim.gAnimalSoundOn = (int16_t)animal;
            for (int id = 10000; id <= 10010; ++id) {
                bool ok = MainLoop_play_sfx_id(&f.loop, id, 0);
                CHECK(ok == sound_sfx_gate_allows(id, other != 0,
                                                  animal != 0));
                if (ok) ++played; else ++dropped;
                loop_flush_clear(&f);
            }
            CHECK(f.loop.sound.config.other_sound_on == (other != 0));
            CHECK(f.loop.sound.config.animal_sound_on == (animal != 0));
            (void)played; (void)dropped;
        }
    }
    CHECK(f.loop.stats.sfx_played == f.loop.sound.stats.sfx_played);
    CHECK(f.loop.stats.sfx_dropped ==
          f.loop.sound.stats.sfx_dropped_gate +
              f.loop.sound.stats.sfx_dropped_limiter +
              f.loop.sound.stats.sfx_dropped_payload);
    /* Limiter through MainLoop: 10001 plays at counts 1, 2, 16
     * in 40 tries (then 128), the rest limiter-dropped. */
    {
        LoopFixture g;
        int played = 0;
        loop_fixture_init(&g);
        g.sim.gSoundOn = 1;
        g.sim.gAnimalSoundOn = 1;
        for (int i = 0; i < 40; ++i) {
            if (MainLoop_play_sfx_id(&g.loop, 10001, 0)) ++played;
            loop_flush_clear(&g);
        }
        CHECK(played == 3);
        CHECK(g.loop.sound.stats.sfx_dropped_limiter == 37);
        CHECK(g.loop.stats.sfx_played == 3);
        /* Non-animal id is not limiter-gated. */
        for (int i = 0; i < 5; ++i) {
            CHECK(MainLoop_play_sfx_id(&g.loop, 10000, 0));
            loop_flush_clear(&g);
        }
        loop_fixture_free(&g);
    }
    loop_fixture_free(&f);
}

static void test_mainloop_cycle_toggles_title(void) {
    LoopFixture f;
    static const int want_cycle[10] = {0, 1, 2, 3, 4, 6, 7, 8, 0, 1};
    loop_fixture_init(&f);
    f.sim.gMusicOn = 1;
    f.sim.gSoundOn = 1;
    f.sim.gAnimalSoundOn = 1;
    /* player alias: same object through both spellings. */
    CHECK(&f.loop.player == &f.loop.sound.player);
    /* Title API (main.c call): TITLE/126. */
    CHECK(MainLoop_begin_title_song(&f.loop));
    CHECK(f.fx.song_requests[0] == SOUND_SONG_TITLE);
    CHECK(f.loop.sound.stats.last_song_volume == 126);
    CHECK(f.loop.stats.current_song == SOUND_SONG_TITLE);
    CHECK(SoundPlayer_queued_frames(&f.loop.player) > 0);
    CHECK(SoundPlayer_queued_frames(&f.loop.player) ==
          SoundPlayer_queued_frames(&f.loop.sound.player));
    loop_flush_clear(&f);
    /* 0xfdac cycle via dispatch: raw-code skip 5, wrap after 8. */
    f.fx.song_count = 0;
    for (int i = 0; i < 10; ++i) {
        MainLoop_dispatch_command(&f.loop, 0xfdac);
        CHECK(f.fx.song_requests[i] == want_cycle[i]);
        CHECK(f.loop.stats.current_song == want_cycle[i]);
        CHECK(f.loop.sound.stats.last_song_volume == 126);
        loop_flush_clear(&f);
    }
    CHECK(f.loop.sound.cycle_code == 0x2afb); /* next: index 2 */
    CHECK(f.input.state.song_index == 0x2afb); /* mirror agrees */
    /* Music toggle quirk: option key clear -> no title restart. */
    {
        int before = f.fx.song_count;
        uint64_t started = f.loop.stats.songs_started;
        f.sim.gOptionKey = 0;
        CHECK(MainLoop_do_command(&f.loop, 0x7d8));
        CHECK(f.sim.gMusicOn == 0 && !f.loop.sound.config.music_on);
        CHECK(f.loop.stats.current_song == -1); /* EndSong */
        CHECK(MainLoop_do_command(&f.loop, 0x7d8));
        CHECK(f.sim.gMusicOn == 1 && f.loop.sound.config.music_on);
        CHECK(f.fx.song_count == before);
        CHECK(f.loop.stats.songs_started == started);
        /* Option key set -> title restarts on music-on. */
        f.sim.gOptionKey = 1;
        CHECK(MainLoop_do_command(&f.loop, 0x7d8));
        CHECK(MainLoop_do_command(&f.loop, 0x7d8));
        CHECK(f.fx.song_count == before + 1);
        CHECK(f.fx.song_requests[before] == SOUND_SONG_TITLE);
        loop_flush_clear(&f);
    }
    /* Animal/other toggles flip sim + config together. */
    CHECK(MainLoop_do_command(&f.loop, 0x7d7));
    CHECK(f.sim.gAnimalSoundOn == 0 &&
          !f.loop.sound.config.animal_sound_on);
    CHECK(MainLoop_do_command(&f.loop, 0x801));
    CHECK(f.sim.gSoundOn == 0 && !f.loop.sound.config.other_sound_on);
    CHECK(MainLoop_do_command(&f.loop, 0x7d7));
    CHECK(MainLoop_do_command(&f.loop, 0x801));
    CHECK(f.sim.gAnimalSoundOn == 1 && f.sim.gSoundOn == 1);
    /* Advance via timer frame reaches the sink + stats. */
    CHECK(MainLoop_begin_title_song(&f.loop));
    MainLoop_on_timer_frame(&f.loop, 34, false);
    CHECK(f.loop.stats.audio_frames_written > 0);
    CHECK(f.loop.stats.audio_frames_written ==
          f.loop.sound.stats.frames_written);
    loop_flush_clear(&f);
    /* Beep + deactivate/activate (flags saved/zeroed/restored,
     * no restart). */
    MainLoop_beep(&f.loop);
    CHECK(f.beeps == 1 && f.loop.sound.stats.beeps == 1);
    {
        int before = f.fx.song_count;
        MainLoop_sound_deactivate(&f.loop);
        CHECK(f.sim.gMusicOn == 0 && f.sim.gAnimalSoundOn == 0 &&
              f.sim.gSoundOn == 0);
        CHECK(!MainLoop_play_sfx_id(&f.loop, 10000, 0));
        MainLoop_sound_activate(&f.loop);
        CHECK(f.sim.gMusicOn == 1 && f.sim.gAnimalSoundOn == 1 &&
              f.sim.gSoundOn == 1);
        CHECK(f.fx.song_count == before); /* no restart */
    }
    loop_fixture_free(&f);
    /* No sink: toggles refused, flags unchanged, handled. */
    {
        SimState sim;
        MainLoop loop;
        SimState_init(&sim);
        sim.gMusicOn = 1;
        sim.gSoundOn = 1;
        MainLoop_init(&loop, &sim, NULL, NULL);
        CHECK(MainLoop_do_command(&loop, 0x7d8));
        CHECK(sim.gMusicOn == 1);
        CHECK(MainLoop_do_command(&loop, 0x7d7));
        CHECK(sim.gAnimalSoundOn == 0);
        CHECK(!MainLoop_begin_title_song(&loop)); /* no sink/hook */
        CHECK(!MainLoop_play_sfx_id(&loop, 10000, 0));
        MainLoop_free(&loop);
    }
}

static void test_mainloop_config_and_daily(void) {
    LoopFixture f;
    loop_fixture_init(&f);
    /* Profile apply writes sim flags; missing keys keep values. */
    CHECK(MainLoop_sound_apply_profile_text(
              &f.loop,
              "[SimLife]\nmusic=1\nanimalsound=1\nothersound=0\n") == 3);
    CHECK(f.sim.gMusicOn == 1 && f.sim.gAnimalSoundOn == 1 &&
          f.sim.gSoundOn == 0);
    CHECK(MainLoop_sound_apply_profile_text(&f.loop, "[SimLife]\n") == 0);
    CHECK(f.sim.gMusicOn == 1);
    {
        SlString text = MainLoop_sound_profile_text(&f.loop);
        CHECK(strstr(sl_string_cstr(&text), "music=1") != NULL);
        CHECK(strstr(sl_string_cstr(&text), "othersound=0") != NULL);
        sl_string_free(&text);
    }
    /* CFG Sound Mode 0: hypothesis gate off by default... */
    CHECK(MainLoop_sound_apply_cfg_text(&f.loop, "Sound Mode: 0\n"));
    CHECK(MainLoop_play_sfx_id(&f.loop, 10001, 0)); /* animal on */
    loop_flush_clear(&f);
    /* ...and silences everything only when explicitly enabled. */
    MainLoop_sound_set_cfg_gates(&f.loop, true);
    CHECK(!MainLoop_play_sfx_id(&f.loop, 10001, 0));
    CHECK(!MainLoop_begin_title_song(&f.loop));
    MainLoop_sound_set_cfg_gates(&f.loop, false);
    CHECK(MainLoop_begin_title_song(&f.loop));
    loop_flush_clear(&f);
    /* Daily adapters through MainLoop. */
    f.fx.song_count = 0;
    CHECK(MainLoop_daily_begin_song(&f.loop, 5)); /* PLAGUE */
    CHECK(f.fx.song_requests[0] == SOUND_SONG_PLAGUE);
    CHECK(f.loop.sound.stats.last_song_volume == 0x3f);
    loop_flush_clear(&f);
    CHECK(!MainLoop_daily_begin_song(&f.loop, 0));
    f.sim.gSoundOn = 1;
    f.sim.gAnimalSoundOn = 0;
    CHECK(MainLoop_daily_play_sound(&f.loop, 1));  /* crater 10007 */
    loop_flush_clear(&f);
    CHECK(!MainLoop_daily_play_sound(&f.loop, 0)); /* 10006: animal */
    f.sim.gAnimalSoundOn = 1;
    CHECK(MainLoop_daily_play_sound(&f.loop, 0));
    loop_flush_clear(&f);
    CHECK(!MainLoop_daily_play_sound(&f.loop, 9));
    /* Raw SZ + index delegates (sim_one / engine shapes). */
    CHECK(MainLoop_begin_song_sz(&f.loop, 0x2b00, 0x3f)); /* WARN */
    CHECK(f.loop.stats.current_song == SOUND_SONG_WARN);
    loop_flush_clear(&f);
    CHECK(MainLoop_begin_song_index(&f.loop, SOUND_SONG_DIE, 0x3f));
    CHECK(f.loop.stats.current_song == SOUND_SONG_DIE);
    loop_flush_clear(&f);
    loop_fixture_free(&f);
}

typedef struct {
    int song_index[8], volume[8], songs;
    int sfx[8], sfx_count;
} EngineRec;
static void rec_begin_song(void *ctx, int16_t song_index,
                           int16_t volume) {
    EngineRec *r = (EngineRec *)ctx;
    if (r->songs < 8) {
        r->song_index[r->songs] = song_index;
        r->volume[r->songs] = volume;
    }
    ++r->songs;
}
static void rec_play_sound(void *ctx, LoopSound sound) {
    EngineRec *r = (EngineRec *)ctx;
    if (r->sfx_count < 8) r->sfx[r->sfx_count] = (int)sound;
    ++r->sfx_count;
}
static void put_i32(uint8_t *p, size_t off, int32_t v) {
    memcpy(p + off, &v, sizeof v);
}

static void test_engine_and_sim_one_hooks(void) {
    EngineRec rec;
    EngineLoopHooks h;
    EngineLoopState s;
    uint8_t proto[1012];
    uint8_t member[0x26];
    uint8_t pres[256], lo[256], pc[256], ac[256], trail[256];
    CellLayers layers;
    CHECK(LoopSound_kBirth == 10001);
    CHECK(LoopSound_kKill == 10002);
    CHECK(LoopSound_kPlagueSpread == 10006);
    memset(&rec, 0, sizeof rec);
    EngineLoopHooks_init(&h);
    h.begin_song.fn = rec_begin_song;
    h.begin_song.ctx = &rec;
    h.play_sound.fn = rec_play_sound;
    h.play_sound.ctx = &rec;
    memset(pres, 0, sizeof pres);
    memset(lo, 0, sizeof lo);
    memset(pc, 0, sizeof pc);
    memset(ac, 0, sizeof ac);
    memset(trail, 0, sizeof trail);
    CellLayers_init(&layers);
    layers.pres.p = pres; layers.pres.n = sizeof pres;
    layers.cell_lo.p = lo; layers.cell_lo.n = sizeof lo;
    layers.plant_cell.p = pc; layers.plant_cell.n = sizeof pc;
    layers.animal_cell.p = ac; layers.animal_cell.n = sizeof ac;
    layers.trail.p = trail; layers.trail.n = sizeof trail;

    /* DIE: hilited orgot death, not smitten (3:0x8ce6). */
    EngineLoopState_init(&s);
    s.cols_exp = 4;
    s.animal_population = 2;
    s.world_population = 2;
    memset(proto, 0, sizeof proto);
    put_i32(proto, 4, 2);
    memset(member, 0, sizeof member);
    member[8] = 1;
    s.hilite_orgot = member;
    s.smitten = 0;
    kill_off_orgot(&s, proto, member, false, &h);
    CHECK(rec.songs == 1);
    CHECK(rec.song_index[0] == SOUND_SONG_DIE && rec.volume[0] == 0x3f);
    /* Smitten hilite death: no DIE song. */
    member[8] = 1;
    s.smitten = 1;
    kill_off_orgot(&s, proto, member, false, &h);
    CHECK(rec.songs == 1);
    s.hilite_orgot = NULL;
    s.smitten = 0;

    /* kKill 10002 + extinction DEATH 0/0x3e (animal pop remains). */
    EngineLoopState_init(&s);
    s.cols_exp = 4;
    s.show_extinction = 1;
    s.selected_scenario = 0;
    s.animal_population = 2;
    s.world_population = 2;
    memset(proto, 0, sizeof proto);
    put_i32(proto, 4, 1); /* species pop -> 0 on kill */
    memset(member, 0, sizeof member);
    member[8] = 1;
    kill_off_orgot_with_cell_stuff(&s, proto, member, 37, false,
                                   &layers, NULL, 0, &h, true, true);
    CHECK(rec.sfx_count == 1 && rec.sfx[0] == 10002);
    CHECK(rec.songs == 2);
    CHECK(rec.song_index[1] == SOUND_SONG_DEATH && rec.volume[1] == 0x3e);
    /* Extinction ALLDIE 2/0x3f (whole animal population zero). */
    EngineLoopState_init(&s);
    s.cols_exp = 4;
    s.show_extinction = 1;
    s.animal_population = 1;
    s.world_population = 1;
    memset(proto, 0, sizeof proto);
    put_i32(proto, 4, 1);
    memset(member, 0, sizeof member);
    member[8] = 1;
    kill_off_orgot_with_cell_stuff(&s, proto, member, 37, false,
                                   &layers, NULL, 0, &h, true, false);
    CHECK(rec.sfx_count == 1); /* sound arg clear: no kKill */
    CHECK(rec.songs == 3);
    CHECK(rec.song_index[2] == SOUND_SONG_ALLDIE &&
          rec.volume[2] == 0x3f);
    /* Scenario 5: extinction song excluded. */
    EngineLoopState_init(&s);
    s.cols_exp = 4;
    s.show_extinction = 1;
    s.selected_scenario = 5;
    s.animal_population = 1;
    s.world_population = 1;
    memset(proto, 0, sizeof proto);
    put_i32(proto, 4, 1);
    memset(member, 0, sizeof member);
    member[8] = 1;
    kill_off_orgot_with_cell_stuff(&s, proto, member, 37, false,
                                   &layers, NULL, 0, &h, true, true);
    CHECK(rec.songs == 3);
    CHECK(rec.sfx_count == 2 && rec.sfx[1] == 10002);
    /* Plant extinction ALLDIE; no kill SFX on the plant path. */
    EngineLoopState_init(&s);
    s.cols_exp = 4;
    s.show_extinction = 1;
    s.plant_population = 1;
    s.world_population = 1;
    memset(proto, 0, sizeof proto);
    put_i32(proto, 4, 1);
    put_i32(proto, 8, 1); /* seed count -> 0 (seed cell) */
    memset(member, 0, sizeof member);
    member[8] = 1;
    kill_off_orgot_with_cell_stuff(&s, proto, member, 37, true,
                                   &layers, NULL, 0, &h, true, true);
    CHECK(rec.songs == 4);
    CHECK(rec.song_index[3] == SOUND_SONG_ALLDIE &&
          rec.volume[3] == 0x3f);
    CHECK(rec.sfx_count == 2);

    /* Adapters with ctx = SoundMain* (coordinator installs). */
    {
        Fixture fx;
        MemorySink sink;
        SoundMain sm;
        SoundMainConfig cfg;
        SoundMainConfig_init(&cfg);
        cfg.music_on = true;
        cfg.animal_sound_on = true;
        cfg.other_sound_on = true;
        fixture_init(&fx, &sink, &sm, &cfg);
        engine_loop_sound_adapter(&sm, LoopSound_kKill);
        CHECK(sm.stats.sfx_played == 1);
        SoundMain_flush(&sm);
        MemorySink_clear(&sink);
        SoundMain_begin_song_index_cb(&sm, SOUND_SONG_DIE, 0x3f);
        CHECK(sm.stats.current_song == SOUND_SONG_DIE);
        SoundMain_flush(&sm);
        MemorySink_clear(&sink);
        SoundMain_begin_song_sz_cb(&sm, 0x2b00, 0x3f); /* WARN */
        CHECK(sm.stats.current_song == SOUND_SONG_WARN);
        SoundMain_flush(&sm);
        MemorySink_clear(&sink);
        SoundMain_daily_begin_song_cb(&sm, 8); /* WARN */
        CHECK(sm.stats.current_song == SOUND_SONG_WARN);
        SoundMain_flush(&sm);
        MemorySink_clear(&sink);
        SoundMain_daily_play_sound_cb(&sm, 4); /* dozer 10010 */
        CHECK(sm.stats.sfx_played == 2);
        SoundMain_flush(&sm);
        MemorySink_clear(&sink);
        SoundMain_play_sfx_id_cb(&sm, 10000);
        CHECK(sm.stats.sfx_played == 3);
        SoundMain_flush(&sm);
        SoundMain_free(&sm);
        MemorySink_free(&sink);
    }
    /* sim_one raw codes unchanged: WARN 0x2b00/0x3f both waves. */
    {
        DisasterState ds;
        DisasterHooks dh;
        EngineRec r2;
        memset(&r2, 0, sizeof r2);
        DisasterState_init(&ds);
        DisasterHooks_init(&dh);
        dh.begin_song.fn = rec_begin_song;
        dh.begin_song.ctx = &r2;
        start_heat_wave(&ds, &dh);
        start_cold_wave(&ds, &dh);
        CHECK(r2.songs == 2);
        CHECK(r2.song_index[0] == 0x2b00 && r2.volume[0] == 0x3f);
        CHECK(r2.song_index[1] == 0x2b00 && r2.volume[1] == 0x3f);
        CHECK(sound_song_index_for_sz_code(r2.song_index[0]) ==
              SOUND_SONG_WARN);
    }
}

int main(int argc, char **argv) {
    for (size_t i = 0; i < sizeof kDpcm; ++i)
        kDpcm[i] = (uint8_t)(i * 37u + 11u);
    test_identity_and_triggers();
    test_gate_truth_table();
    test_config();
    test_adoption_flow();
    test_mainloop_gate_and_limiter();
    test_mainloop_cycle_toggles_title();
    test_mainloop_config_and_daily();
    test_engine_and_sim_one_hooks();
    if (argc > 1) test_disc(argv[1]);
    printf("session12_sound_test: %d checks, %d failures\n", checks,
           failures);
    return failures == 0 ? 0 : 1;
}
