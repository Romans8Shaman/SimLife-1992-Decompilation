/* Session 11 slice C: GM-family MIDI synth + SFX playback path.
 * Synthetic tests always run; with a disc-dir argv (work/disc or
 * work/disc/SIMLIFE) the 8 SOUND .MID files files are rendered and the
 * WINGALF SFX ids 10000..10010 are played through
 * SoundPlayer -> MemorySink/WavFileSink, printing frames/durations/
 * checksums only (no copyrighted audio is stored). */
#include "c_util.h"
#include "midi.h"
#include "sound.h"
#include "synth.h"
#include "ui_draw.h"

#include "test_compat.h" /* dirent.h + rmdir, MSVC-safe */
#include <math.h>

static int checks = 0, failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        ++checks;                                                       \
        if (!(cond)) {                                                  \
            ++failures;                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
        }                                                               \
    } while (0)

/* ---- synthetic SMF builder (one track, PPQ 480) ------------------- */
typedef struct { Smf smf; } Builder;
static void builder_init(Builder *b) {
    MidiTrack track;
    Smf_init(&b->smf);
    b->smf.ok = true;
    b->smf.format = 0;
    b->smf.division = 480;
    b->smf.ticks_per_quarter = 480;
    MidiTrack_init(&track);
    SL_VEC_PUSH(b->smf.tracks, track);
}
static void builder_event(Builder *b, uint64_t tick, MidiEventKind kind,
                          int channel, int d1, int d2) {
    MidiEvent e;
    MidiEvent_init(&e);
    e.tick = tick;
    e.kind = kind;
    e.channel = channel;
    e.data1 = d1;
    e.data2 = d2;
    SL_VEC_PUSH(b->smf.tracks.data[0].events, e);
    if (tick > b->smf.tracks.data[0].end_tick)
        b->smf.tracks.data[0].end_tick = tick;
}
static void builder_tempo(Builder *b, uint64_t tick, uint32_t usec) {
    MidiEvent e;
    MidiEvent_init(&e);
    e.tick = tick;
    e.kind = MidiEventKind_Meta;
    e.channel = -1;
    e.data1 = 0x51;
    sl_bytes_push(&e.bytes, (uint8_t)(usec >> 16));
    sl_bytes_push(&e.bytes, (uint8_t)(usec >> 8));
    sl_bytes_push(&e.bytes, (uint8_t)usec);
    SL_VEC_PUSH(b->smf.tracks.data[0].events, e);
    if (tick > b->smf.tracks.data[0].end_tick)
        b->smf.tracks.data[0].end_tick = tick;
}
static void builder_note(Builder *b, uint64_t start, uint64_t end,
                         int channel, int pitch, int velocity) {
    builder_event(b, start, MidiEventKind_NoteOn, channel, pitch,
                  velocity);
    builder_event(b, end, MidiEventKind_NoteOff, channel, pitch, 64);
}
static SynthResult render_mono(Builder *b) {
    SynthOptions o;
    SynthOptions_init(&o);
    o.channels = 1;
    o.tail_ms = 0;
    return synth_render_smf(&b->smf, &o);
}
static int64_t energy(const PcmBuffer *pcm, size_t first_frame,
                      size_t frames, int channel) {
    int64_t sum = 0;
    size_t i;
    for (i = 0; i < frames; ++i) {
        size_t idx = (first_frame + i) * (size_t)pcm->channels +
                     (size_t)channel;
        if (idx >= pcm->samples.size) break;
        sum += llabs((long long)pcm->samples.data[idx]);
    }
    return sum;
}
static int zero_crossings(const PcmBuffer *pcm, size_t first,
                          size_t frames) {
    int count = 0, prev = 0;
    size_t i;
    for (i = 0; i < frames; ++i) {
        size_t idx = (first + i) * (size_t)pcm->channels;
        int v;
        if (idx >= pcm->samples.size) break;
        v = pcm->samples.data[idx];
        if ((prev < 0 && v >= 0) || (prev > 0 && v <= 0)) ++count;
        if (v != 0) prev = v;
    }
    return count;
}

static void test_families_and_determinism(void) {
    Builder b;
    SynthResult r1, r2;
    CHECK(synth_family_for_program(0) == SynthFamily_Piano);
    CHECK(synth_family_for_program(7) == SynthFamily_Piano);
    CHECK(synth_family_for_program(40) == SynthFamily_Strings);
    CHECK(synth_family_for_program(127) == SynthFamily_SoundFx);
    CHECK(strcmp(synth_family_name(SynthFamily_Percussion),
                 "percussion") == 0);
    CHECK(synth_note_frequency_millihz(69) == 440000);
    CHECK(synth_note_frequency_millihz(60) == 261626);

    /* Chord across two channels/programs, 1 s at default tempo. */
    builder_init(&b);
    builder_event(&b, 0, MidiEventKind_ProgramChange, 0, 0, 0);
    builder_event(&b, 0, MidiEventKind_ProgramChange, 1, 48, 0);
    builder_note(&b, 0, 960, 0, 60, 100);
    builder_note(&b, 0, 960, 0, 64, 100);
    builder_note(&b, 480, 960, 1, 67, 90);
    r1 = render_mono(&b);
    r2 = render_mono(&b);
    CHECK(r1.ok && r2.ok);
    CHECK(PcmBuffer_frames(&r1.pcm) == 22050); /* 960 ticks = 1.0 s */
    CHECK(r1.notes_rendered == 3);
    CHECK(r1.program_changes == 2);
    CHECK(r1.channel_mask == 0x3);
    CHECK((r1.family_mask & (1u << SynthFamily_Piano)) != 0);
    CHECK((r1.family_mask & (1u << SynthFamily_Ensemble)) != 0);
    CHECK((r1.program_mask_lo & 1ull) != 0);
    CHECK((r1.program_mask_lo & (1ull << 48)) != 0);
    CHECK(r1.peak > 0 && r1.peak <= 32767);
    CHECK(r1.checksum == r2.checksum);
    CHECK(r1.checksum == pcm_checksum_fnv1a64(&r1.pcm));
    CHECK(r1.pcm.samples.size == r2.pcm.samples.size &&
          memcmp(r1.pcm.samples.data, r2.pcm.samples.data,
                 r1.pcm.samples.size * sizeof(int16_t)) == 0);
    /* Second half has the extra strings note: more energy. */
    CHECK(energy(&r1.pcm, 11025, 11025, 0) >
          energy(&r1.pcm, 0, 11025, 0) / 2);
    SynthResult_free(&r1);
    SynthResult_free(&r2);
    Smf_free(&b.smf);
}

static void test_timing_and_tempo(void) {
    Builder b;
    SynthResult r;
    /* Note starting at tick 480 (0.5 s): silence before it. */
    builder_init(&b);
    builder_note(&b, 480, 960, 0, 69, 127);
    r = render_mono(&b);
    CHECK(r.ok && PcmBuffer_frames(&r.pcm) == 22050);
    CHECK(energy(&r.pcm, 0, 11025, 0) == 0);
    CHECK(energy(&r.pcm, 11025, 11025, 0) > 0);
    SynthResult_free(&r);
    Smf_free(&b.smf);

    /* Tempo 250000 us/quarter from tick 0 halves the duration. */
    builder_init(&b);
    builder_tempo(&b, 0, 250000);
    builder_note(&b, 0, 960, 0, 69, 127);
    r = render_mono(&b);
    CHECK(r.ok && PcmBuffer_frames(&r.pcm) == 11025);
    SynthResult_free(&r);
    Smf_free(&b.smf);

    /* Mid-song tempo change: 480 ticks at 500k (0.5 s) then
     * 480 ticks at 250k (0.25 s) = 0.75 s; a tempo event exactly
     * at the end tick must not change the span before it. */
    builder_init(&b);
    builder_tempo(&b, 480, 250000);
    builder_tempo(&b, 960, 100000);
    builder_note(&b, 0, 960, 0, 69, 127);
    r = render_mono(&b);
    CHECK(r.ok && PcmBuffer_frames(&r.pcm) == 16538); /* 0.75*22050=.5 */
    SynthResult_free(&r);
    Smf_free(&b.smf);

    /* Cap: exact rounded frame count, later notes dropped. */
    builder_init(&b);
    builder_note(&b, 0, 960, 0, 60, 100);
    builder_note(&b, 960, 1920, 0, 62, 100);
    {
        SynthOptions o;
        SynthOptions_init(&o);
        o.channels = 1;
        o.max_seconds = 0.25;
        r = synth_render_smf(&b.smf, &o);
        CHECK(r.ok && PcmBuffer_frames(&r.pcm) == 5513);
        CHECK(r.notes_rendered == 1);
        SynthResult_free(&r);
    }
    Smf_free(&b.smf);
}

static SynthResult render_one_note_program(int program, int channel) {
    Builder b;
    SynthResult r;
    builder_init(&b);
    builder_event(&b, 0, MidiEventKind_ProgramChange, channel, program,
                  0);
    builder_note(&b, 0, 960, channel, 69, 127);
    r = render_mono(&b);
    Smf_free(&b.smf);
    return r;
}

static void test_timbre_controllers(void) {
    SynthResult piano = render_one_note_program(0, 0);
    SynthResult strings = render_one_note_program(40, 0);
    SynthResult pipe = render_one_note_program(73, 0);
    SynthResult drum = render_one_note_program(0, 9);
    CHECK(piano.ok && strings.ok && pipe.ok && drum.ok);
    /* Different families render differently; percussion too. */
    CHECK(piano.checksum != strings.checksum);
    CHECK(piano.checksum != pipe.checksum);
    CHECK(piano.checksum != drum.checksum);
    CHECK((drum.family_mask & (1u << SynthFamily_Percussion)) != 0);
    /* Strings attack (80 ms) is slower than piano (2 ms). */
    CHECK(energy(&strings.pcm, 0, 220, 0) <
          energy(&piano.pcm, 0, 220, 0));
    SynthResult_free(&piano);
    SynthResult_free(&strings);
    SynthResult_free(&pipe);
    SynthResult_free(&drum);

    /* Pitch bend +2 semitones raises zero-crossing rate. */
    {
        Builder b;
        SynthResult plain, bent;
        builder_init(&b);
        builder_note(&b, 0, 960, 0, 69, 127);
        plain = render_mono(&b);
        Smf_free(&b.smf);
        builder_init(&b);
        builder_event(&b, 0, MidiEventKind_PitchBend, 0, 127, 127);
        builder_note(&b, 0, 960, 0, 69, 127);
        bent = render_mono(&b);
        Smf_free(&b.smf);
        CHECK(plain.ok && bent.ok && bent.pitch_bends == 1);
        CHECK(zero_crossings(&bent.pcm, 2205, 19845) >
              zero_crossings(&plain.pcm, 2205, 19845));
        SynthResult_free(&plain);
        SynthResult_free(&bent);
    }
    /* Channel volume CC7 scales peak down. */
    {
        Builder b;
        SynthResult loud, quiet;
        builder_init(&b);
        builder_note(&b, 0, 960, 0, 69, 127);
        loud = render_mono(&b);
        Smf_free(&b.smf);
        builder_init(&b);
        builder_event(&b, 0, MidiEventKind_ControlChange, 0, 7, 20);
        builder_note(&b, 0, 960, 0, 69, 127);
        quiet = render_mono(&b);
        Smf_free(&b.smf);
        CHECK(loud.ok && quiet.ok && quiet.control_changes == 1);
        CHECK(quiet.peak > 0 && quiet.peak < loud.peak / 2);
        SynthResult_free(&loud);
        SynthResult_free(&quiet);
    }
    /* Pan hard left: right channel exactly silent in stereo. */
    {
        Builder b;
        SynthOptions o;
        SynthResult r;
        builder_init(&b);
        builder_event(&b, 0, MidiEventKind_ControlChange, 0, 10, 0);
        builder_note(&b, 0, 960, 0, 69, 127);
        SynthOptions_init(&o);
        o.tail_ms = 0;
        r = synth_render_smf(&b.smf, &o);
        Smf_free(&b.smf);
        CHECK(r.ok && r.pcm.channels == 2);
        CHECK(energy(&r.pcm, 0, PcmBuffer_frames(&r.pcm), 0) > 0);
        CHECK(energy(&r.pcm, 0, PcmBuffer_frames(&r.pcm), 1) == 0);
        SynthResult_free(&r);
    }
    /* Sustain pedal holds a note past its note-off. */
    {
        Builder b;
        SynthResult plain, pedalled;
        builder_init(&b);
        builder_note(&b, 0, 240, 0, 69, 127); /* off at 0.25 s */
        builder_event(&b, 960, MidiEventKind_Meta, -1, 0x2f, 0);
        plain = render_mono(&b);
        Smf_free(&b.smf);
        builder_init(&b);
        builder_event(&b, 0, MidiEventKind_ControlChange, 0, 64, 127);
        builder_note(&b, 0, 240, 0, 69, 127);
        builder_event(&b, 720, MidiEventKind_ControlChange, 0, 64, 0);
        builder_event(&b, 960, MidiEventKind_Meta, -1, 0x2f, 0);
        pedalled = render_mono(&b);
        Smf_free(&b.smf);
        CHECK(plain.ok && pedalled.ok);
        /* 0.5..0.7 s window: pedal note still sounding. */
        CHECK(energy(&pedalled.pcm, 11025, 4410, 0) >
              energy(&plain.pcm, 11025, 4410, 0) * 4);
        SynthResult_free(&plain);
        SynthResult_free(&pedalled);
    }
}

static void test_clipping_and_errors(void) {
    Builder b;
    SynthOptions o;
    SynthResult r1, r2;
    int ch, pitch;
    /* 16 channels x 8 pitches at full velocity, full gain:
     * pre-clip mix far exceeds int16; output must soft-clip,
     * never wrap, and stay deterministic. */
    builder_init(&b);
    for (ch = 0; ch < 16; ++ch)
        for (pitch = 48; pitch < 56; ++pitch)
            builder_note(&b, 0, 960, ch, pitch, 127);
    SynthOptions_init(&o);
    o.channels = 1;
    o.tail_ms = 0;
    o.master_gain_q8 = 256;
    o.max_voices = 128;
    r1 = synth_render_smf(&b.smf, &o);
    r2 = synth_render_smf(&b.smf, &o);
    Smf_free(&b.smf);
    CHECK(r1.ok && r2.ok);
    CHECK(r1.notes_rendered == 128);
    CHECK(r1.peak_pre_clip > 32767);
    CHECK(r1.clipped_frames > 0);
    CHECK(r1.peak <= 32767);
    CHECK(r1.checksum == r2.checksum);
    SynthResult_free(&r1);
    SynthResult_free(&r2);

    /* Voice stealing is bounded and counted. */
    builder_init(&b);
    for (pitch = 40; pitch < 80; ++pitch)
        builder_note(&b, 0, 960, 0, pitch, 100);
    SynthOptions_init(&o);
    o.channels = 1;
    o.tail_ms = 0;
    o.max_voices = 8;
    r1 = synth_render_smf(&b.smf, &o);
    Smf_free(&b.smf);
    CHECK(r1.ok && r1.notes_rendered == 40 && r1.notes_stolen == 32);
    CHECK(r1.peak <= 32767);
    SynthResult_free(&r1);

    /* Errors, not guesses. */
    {
        Smf bad;
        SynthOptions oo;
        SynthResult rb;
        Smf_init(&bad);
        SynthOptions_init(&oo);
        rb = synth_render_smf(&bad, &oo);
        CHECK(!rb.ok);
        SynthResult_free(&rb);
        bad.ok = true;
        bad.smpte = true;
        rb = synth_render_smf(&bad, &oo);
        CHECK(!rb.ok);
        SynthResult_free(&rb);
        Smf_free(&bad);
        builder_init(&b);
        builder_note(&b, 0, 960, 0, 69, 127);
        oo.channels = 3;
        rb = synth_render_smf(&b.smf, &oo);
        CHECK(!rb.ok);
        SynthResult_free(&rb);
        oo.channels = 2;
        oo.sample_rate = 10;
        rb = synth_render_smf(&b.smf, &oo);
        CHECK(!rb.ok);
        SynthResult_free(&rb);
        Smf_free(&b.smf);
    }
}

/* Synthetic type-5 DPCM payload: delta table + packed nibbles. */
static void make_dpcm_payload(SlBytes *out) {
    static const uint8_t payload[] = {
        0, 5, 20, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 246, /* -10 */
        0x12, 0x21, 0x0f, 0xff, 0x11, 0x22, 0x12, 0x21};
    sl_bytes_init(out);
    sl_bytes_append(out, payload, sizeof payload);
}
/* Synthetic format-2 type-51 snd payload (shape from shim_test). */
static void make_snd_payload(SlBytes *out) {
    static const uint8_t payload[] = {
        0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x80, 0x50,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x0e,
        0, 0, 0, 0, 0, 0, 0, 8,
        0x2b, 0x77, 0x00, 0x00,
        0, 0, 0, 0, 0, 0, 0, 8,
        0x00, 60,
        0x80, 0xff, 0x00, 0x40, 0xc0, 0x80, 0x60, 0xa0};
    sl_bytes_init(out);
    sl_bytes_append(out, payload, sizeof payload);
}

static void test_sfx_path_synthetic(void) {
    SlBytes dpcm, snd;
    MemorySink sink;
    SoundPlayer player;
    PcmBuffer played;
    SfxRateLimiter limiter;
    size_t flushed;
    int i;
    make_dpcm_payload(&dpcm);
    make_snd_payload(&snd);

    MemorySink_init(&sink, 22050, 1);
    SoundPlayer_init(&player, MemorySink_as_sink(&sink));
    /* ID 10000 type5 + ID 10001 type51 through queue -> sink. */
    CHECK(SoundPlayer_enqueue_sfx_id(
        &player, 10000, 5, sound_byte_span_bytes(&dpcm), true, 0, NULL,
        SoundPlayMode_Queue));
    CHECK(SoundPlayer_enqueue_sfx_id(
        &player, 10001, 51, sound_byte_span_bytes(&snd), true, 0, NULL,
        SoundPlayMode_Queue));
    /* 10005 unreachable, unknown id, bad payload type: dropped. */
    CHECK(!SoundPlayer_enqueue_sfx_id(
        &player, 10005, 5, sound_byte_span_bytes(&dpcm), true, 0, NULL,
        SoundPlayMode_Queue));
    CHECK(!SoundPlayer_enqueue_sfx_id(
        &player, 9999, 5, sound_byte_span_bytes(&dpcm), true, 0, NULL,
        SoundPlayMode_Queue));
    CHECK(!SoundPlayer_enqueue_sfx_id(
        &player, 10000, 99, sound_byte_span_bytes(&dpcm), true, 0, NULL,
        SoundPlayMode_Queue));
    flushed = SoundPlayer_flush(&player);
    played = MemorySink_buffer(&sink);
    CHECK(flushed == PcmBuffer_frames(&played));
    CHECK(flushed > 0);
    CHECK(energy(&played, 0, PcmBuffer_frames(&played), 0) > 0);
    printf("sfx synthetic frames=%zu pcm_checksum=%016llx\n", flushed,
           (unsigned long long)pcm_checksum_fnv1a64(&played));
    PcmBuffer_free(&played);
    SoundPlayer_free(&player);
    MemorySink_free(&sink);

    /* Rate limiter gates animal id 10001: first two play, then
     * 1-in-16 (verified table in sfx_trace.md). */
    SfxRateLimiter_init(&limiter);
    MemorySink_init(&sink, 22050, 1);
    SoundPlayer_init(&player, MemorySink_as_sink(&sink));
    {
        int accepted = 0;
        for (i = 0; i < 16; ++i)
            if (SoundPlayer_enqueue_sfx_id(
                    &player, 10001, 5, sound_byte_span_bytes(&dpcm),
                    true, 0, &limiter, SoundPlayMode_Queue))
                ++accepted;
        CHECK(accepted == 3); /* counts 1, 2, 16 */
        CHECK(SfxRateLimiter_count_for(&limiter, 10001) == 16);
    }
    SoundPlayer_flush(&player);
    SoundPlayer_free(&player);
    MemorySink_free(&sink);
    SfxRateLimiter_free(&limiter);

    /* WAV dump through the player: file bytes equal the in-memory
     * serialisation of what the sink received. */
    {
        const char *path = "synth_test_tmp.wav";
        WavFileSink wav_sink;
        SlBytes file_bytes, want;
        MemorySink mem;
        SoundPlayer p2;
        PcmBuffer buf;
        WavFileSink_init(&wav_sink, path, 22050, 1);
        SoundPlayer_init(&player, WavFileSink_as_sink(&wav_sink));
        CHECK(SoundPlayer_enqueue_sfx_id(
            &player, 10002, 5, sound_byte_span_bytes(&dpcm), true, 0,
            NULL, SoundPlayMode_Queue));
        flushed = SoundPlayer_flush(&player);
        CHECK(WavFileSink_close(&wav_sink));
        CHECK(WavFileSink_frames_written(&wav_sink) == flushed);
        SoundPlayer_free(&player);
        WavFileSink_free(&wav_sink);

        MemorySink_init(&mem, 22050, 1);
        SoundPlayer_init(&p2, MemorySink_as_sink(&mem));
        CHECK(SoundPlayer_enqueue_sfx_id(
            &p2, 10002, 5, sound_byte_span_bytes(&dpcm), true, 0, NULL,
            SoundPlayMode_Queue));
        SoundPlayer_flush(&p2);
        buf = MemorySink_buffer(&mem);
        want = wav_bytes_pcm16(&buf);
        sl_bytes_init(&file_bytes);
        CHECK(sl_read_file(path, &file_bytes));
        CHECK(file_bytes.size == want.size &&
              memcmp(file_bytes.data, want.data, want.size) == 0);
        CHECK(bytes_checksum_fnv1a64(
                  sound_byte_span_bytes(&file_bytes)) ==
              bytes_checksum_fnv1a64(sound_byte_span_bytes(&want)));
        sl_bytes_free(&file_bytes);
        sl_bytes_free(&want);
        PcmBuffer_free(&buf);
        SoundPlayer_free(&p2);
        MemorySink_free(&mem);
        remove(path);
    }
    sl_bytes_free(&dpcm);
    sl_bytes_free(&snd);
}

/* ---- disc data ----------------------------------------------------- */

static bool resolve_simlife_dir(const char *dir, char *out, size_t cap) {
    char probe[4096];
    if (sl_path_join(probe, sizeof probe, dir, "WINGALF.DAT") &&
        sl_file_exists(probe)) {
        snprintf(out, cap, "%s", dir);
        return true;
    }
    if (sl_path_join(out, cap, dir, "SIMLIFE") &&
        sl_path_join(probe, sizeof probe, out, "WINGALF.DAT") &&
        sl_file_exists(probe))
        return true;
    return false;
}
static int name_cmp(const void *a, const void *b) {
    return strcmp((const char *)a, (const char *)b);
}

static void test_disc(const char *arg) {
    char dir[4096], sound_dir[8192];
    char names[32][64];
    int n_names = 0, i;
    DIR *d;
    struct dirent *entry;
    if (!resolve_simlife_dir(arg, dir, sizeof dir)) {
        printf("disc data not found under %s; skipped\n", arg);
        return;
    }
    /* All 8 SOUND .MID files rendered stereo 22050 Hz + 250 ms tail. */
    sl_path_join(sound_dir, sizeof sound_dir, dir, "SOUND");
    d = opendir(sound_dir);
    CHECK(d != NULL);
    if (!d) return;
    while ((entry = readdir(d)) != NULL) {
        size_t len = strlen(entry->d_name);
        if (len < 4 || strcmp(entry->d_name + len - 4, ".MID") != 0)
            continue;
        if (n_names < 32) {
            snprintf(names[n_names], sizeof names[0], "%.63s",
                     entry->d_name);
            ++n_names;
        }
    }
    closedir(d);
    qsort(names, (size_t)n_names, sizeof names[0], name_cmp);
    CHECK(n_names == 8);
    for (i = 0; i < n_names; ++i) {
        char path[16384];
        SlBytes data;
        Smf smf;
        MidiSummary summary;
        MidiOptionalDouble dur;
        SynthOptions o;
        SynthResult r;
        sl_path_join(path, sizeof path, sound_dir, names[i]);
        sl_bytes_init(&data);
        CHECK(sl_read_file(path, &data));
        smf = parse_smf(sound_byte_span_bytes(&data));
        sl_bytes_free(&data);
        CHECK(smf.ok);
        if (!smf.ok) { Smf_free(&smf); continue; }
        summary = summarize(&smf);
        dur = duration_seconds(&smf);
        SynthOptions_init(&o); /* 22050 stereo, 250 ms tail */
        r = synth_render_smf(&smf, &o);
        CHECK(r.ok);
        /* Session 20: MPC dual arrangement -- one set rendered,
         * the duplicate filtered; total still the parser count. */
        CHECK(r.arrangement == 1);
        CHECK(r.notes_rendered + r.notes_filtered ==
              summary.note_on);
        CHECK(r.notes_filtered > 0);
        CHECK(r.peak > 0 && r.peak <= 32767);
        /* Frames = song duration (integer tempo map) + tail,
         * agreeing with the parser's double duration to <2 frames. */
        {
            double want = (dur.has ? dur.value : 0.0) * 22050.0 +
                          250.0 * 22050.0 / 1000.0;
            double got = (double)PcmBuffer_frames(&r.pcm);
            CHECK(fabs(got - want) < 2.0);
        }
        printf("MID %s fmt=%d ppq=%d tracks=%zu notes=%zu "
               "dur_s=%.3f frames=%zu peak=%d peak_pre=%d clipped=%zu "
               "stolen=%zu channels=0x%04x families=0x%05x "
               "pcm_checksum=%016llx\n",
               names[i], smf.format, smf.ticks_per_quarter,
               smf.tracks.size, summary.note_on,
               dur.has ? dur.value : -1.0, PcmBuffer_frames(&r.pcm),
               r.peak, r.peak_pre_clip, r.clipped_frames,
               r.notes_stolen, r.channel_mask, r.family_mask,
               (unsigned long long)r.checksum);
        if (strcmp(names[i], "TITLE.MID") == 0) {
            SynthResult r2 = synth_render_smf(&smf, &o);
            CHECK(summary.note_on == 518);
            CHECK(dur.has && fabs(dur.value - 76.6) < 0.2);
            CHECK(r2.ok && r2.checksum == r.checksum);
            SynthResult_free(&r2);
        }
        SynthResult_free(&r);
        Smf_free(&smf);
    }

    /* SFX ids 10000..10010, both payload classes, through
     * SoundPlayer -> MemorySink at 22050 Hz mono. */
    {
        char dat_path[8192], ndx_path[8192];
        SlBytes dat, ndx;
        WingalfArchive archive;
        SlString error;
        int id, type;
        sl_path_join(dat_path, sizeof dat_path, dir, "WINGALF.DAT");
        sl_path_join(ndx_path, sizeof ndx_path, dir, "WINGALF.NDX");
        sl_bytes_init(&dat);
        sl_bytes_init(&ndx);
        CHECK(sl_read_file(dat_path, &dat));
        CHECK(sl_read_file(ndx_path, &ndx));
        WingalfArchive_init(&archive);
        sl_string_init(&error);
        CHECK(parse_wingalf_archive(
            &dat, sl_const_byte_span(ndx.data, ndx.size), &archive,
            &error));
        sl_string_free(&error);
        sl_bytes_free(&ndx);
        for (id = 10000; id <= 10010; ++id) {
            SfxInfo info;
            memset(&info, 0, sizeof info);
            CHECK(sfx_info_for_id(id, &info));
            CHECK(info.index == id - 9984);
            for (type = 5; type <= 51; type += 46) {
                SlConstByteSpan payload = {NULL, 0};
                MemorySink sink;
                SoundPlayer player;
                PcmBuffer played;
                SlBytes wav;
                size_t flushed;
                bool ok;
                CHECK(WingalfArchive_find_payload(&archive, info.index,
                                                  type, NULL, &payload));
                MemorySink_init(&sink, 22050, 1);
                SoundPlayer_init(&player, MemorySink_as_sink(&sink));
                ok = SoundPlayer_enqueue_sfx_id(
                    &player, id, type,
                    sound_byte_span(payload.data, payload.size), true, 0,
                    NULL, SoundPlayMode_Queue);
                if (id == 10005) {
                    CHECK(!info.reachable);
                    CHECK(!ok); /* unreachable, payload exists */
                } else {
                    CHECK(ok);
                }
                flushed = SoundPlayer_flush(&player);
                played = MemorySink_buffer(&sink);
                wav = wav_bytes_pcm16(&played);
                printf("SFX id=%d index=%d type=%d payload=%zu "
                       "frames=%zu pcm_checksum=%016llx "
                       "wav_checksum=%016llx\n",
                       id, info.index, type, payload.size, flushed,
                       (unsigned long long)pcm_checksum_fnv1a64(&played),
                       (unsigned long long)bytes_checksum_fnv1a64(
                           sound_byte_span_bytes(&wav)));
                if (id != 10005) CHECK(flushed > 0);
                sl_bytes_free(&wav);
                PcmBuffer_free(&played);
                SoundPlayer_free(&player);
                MemorySink_free(&sink);
            }
        }
        WingalfArchive_free(&archive);
    }
}

/* Session 20: MPC dual-arrangement selection + FM timbre mode. */
static void test_timbre_modes(void) {
    Builder b;
    SynthOptions o;
    SynthResult gm, fm, all, single;
    int ch;
    /* Same two notes on Extended ch 1-2 and Base ch 13-14. */
    builder_init(&b);
    for (ch = 0; ch < 2; ++ch) {
        builder_event(&b, 0, MidiEventKind_ProgramChange, ch, 48, 0);
        builder_event(&b, 0, MidiEventKind_ProgramChange, ch + 12,
                      48, 0);
        builder_note(&b, 0, 960, ch, 60 + ch * 4, 100);
        builder_note(&b, 0, 960, ch + 12, 60 + ch * 4, 100);
    }
    SynthOptions_init(&o);
    o.channels = 2;
    o.tail_ms = 100;
    gm = synth_render_smf(&b.smf, &o);
    o.timbre_mode = SynthTimbre_Fm;
    fm = synth_render_smf(&b.smf, &o);
    o.timbre_mode = SynthTimbre_All;
    all = synth_render_smf(&b.smf, &o);
    Smf_free(&b.smf);
    CHECK(gm.ok && gm.arrangement == 1);
    CHECK(gm.notes_rendered == 2 && gm.notes_filtered == 2);
    CHECK(gm.channel_mask == 0x0003);
    CHECK(fm.ok && fm.arrangement == 2);
    CHECK(fm.notes_rendered == 2 && fm.notes_filtered == 2);
    CHECK(fm.channel_mask == 0x3000);
    CHECK(all.ok && all.arrangement == 0);
    CHECK(all.notes_rendered == 4 && all.notes_filtered == 0);
    /* FM and GM voices differ; doubled legacy is louder. */
    CHECK(gm.checksum != fm.checksum);
    CHECK(all.peak > gm.peak);
    CHECK(gm.peak > 0 && fm.peak > 0);
    SynthResult_free(&gm);
    SynthResult_free(&fm);
    SynthResult_free(&all);
    /* Single-arrangement file (melodic ch 5 + ch 13): no filter. */
    builder_init(&b);
    builder_note(&b, 0, 960, 4, 60, 100);
    builder_note(&b, 0, 960, 12, 64, 100);
    SynthOptions_init(&o);
    o.channels = 1;
    o.tail_ms = 0;
    single = synth_render_smf(&b.smf, &o);
    Smf_free(&b.smf);
    CHECK(single.ok && single.arrangement == 0);
    CHECK(single.notes_rendered == 2 && single.notes_filtered == 0);
    SynthResult_free(&single);
    /* Bad timbre mode is an error. */
    builder_init(&b);
    builder_note(&b, 0, 960, 0, 60, 100);
    SynthOptions_init(&o);
    o.timbre_mode = 99;
    single = synth_render_smf(&b.smf, &o);
    Smf_free(&b.smf);
    CHECK(!single.ok);
    SynthResult_free(&single);
}

int main(int argc, char **argv) {
    test_families_and_determinism();
    test_timing_and_tempo();
    test_timbre_controllers();
    test_clipping_and_errors();
    test_timbre_modes();
    test_sfx_path_synthetic();
    if (argc > 1) test_disc(argv[1]);
    printf("synth_test: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
