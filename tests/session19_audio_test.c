/* Session 19 bughunt 5: audio path.
 *
 * Attack surface: SMF parse + synth render (src/midi.c, src/synth.c),
 * WINGALF type-5 DPCM / type-51 snd decode, SFX gate + rate limiter,
 * song cycle / begin-end / dead volume arg, CFG + profile config,
 * SoundPlayer queue/advance, convert_pcm, WAV serialisation and the
 * PC-speaker voice-note renderer (src/sound.c, src/sound_main.c).
 *
 * With a disc dir argv (work/disc or work/disc/SIMLIFE):
 *   - all 8 SOUND .MID files double-rendered at the session-11 settings
 *     (22050 Hz stereo, 250 ms tail), checksum-pinned to the
 *     session-11 table, DC/peak/notes checked;
 *   - every WINGALF type-5 (13) and type-51 (11) record decoded
 *     twice, checksum-equal;
 *   - seeded byte-flip/truncation mutations of every disc MIDI and
 *     every SFX record, rendered/decoded capped.
 * Synthetic cases always run: structured absurd SMFs (tempo/time-sig
 * extremes, tempo/note/sysex/CC floods, running-status abuse,
 * pitch-bend/RPN/CC extremes, stuck notes and pedal incl. the
 * CC121 pedal-release regression), seeded mutations of a rich
 * synthetic SMF, malformed CFG/profile text and floods, gate truth
 * table x music flag, limiter saturation, cycle wrap/skip and
 * corrupted cycle state, begin/end nesting, dead-volume extremes,
 * queue-cap flood, absurd sink/convert/WAV/voice-note formats.
 * Invariants on every render: peak field == recomputed peak,
 * samples inside soft-clip range, clipped_frames consistent,
 * notes_rendered <= parsed note-ons, checksum field == recomputed,
 * determinism on a subset (all cases in long mode).
 *
 * Timbre remains the labelled GM-family approximation (session 11 /
 * session 18) and QRand pitch jitter remains unplumbed (session 13);
 * neither is asserted here.  No disc audio is stored: checksums and
 * counts only, payloads loaded at runtime.
 *
 * Env gating (ctest stays short):
 *   SIMLIFE_AUDIO_LONG=1   ~25x mutation/flood counts
 *   SIMLIFE_AUDIO_SEED=N   mutation seed (default 19)
 * A failure prints the case label/id; the CMake TIMEOUT property is
 * the per-test hang guard (the hunt itself ran cases under an
 * external per-case timeout; see notes/session19_bughunt5.md).
 */
#include "c_util.h"
#include "midi.h"
#include "sound.h"
#include "sound_main.h"
#include "synth.h"
#include "ui_draw.h" /* WingalfArchive */

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks = 0, g_failures = 0;
static long g_midi_cases = 0, g_midi_parse_ok = 0, g_sfx_cases = 0;
static int g_long = 0;
#define CHECK(cond, ...)                                                \
    do {                                                                \
        ++g_checks;                                                     \
        if (!(cond)) {                                                  \
            ++g_failures;                                               \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                 \
            printf(__VA_ARGS__);                                        \
            printf("\n");                                               \
        }                                                               \
    } while (0)

/* ---- seeded RNG (xorshift64*) ------------------------------------ */
typedef struct { uint64_t s; } Rng;
static uint64_t rng_next(Rng *r) {
    uint64_t x = r->s ? r->s : 0x9e3779b97f4a7c15ULL;
    x ^= x >> 12; x ^= x << 25; x ^= x >> 27;
    r->s = x;
    return x * 0x2545f4914f6cdd1dULL;
}
static int rng_below(Rng *r, int n) {
    return n <= 1 ? 0 : (int)(rng_next(r) % (uint64_t)n);
}

/* ---- SMF byte builder -------------------------------------------- */
static void put_be16(SlBytes *b, unsigned v) {
    sl_bytes_push(b, (uint8_t)(v >> 8));
    sl_bytes_push(b, (uint8_t)v);
}
static void put_be32(SlBytes *b, uint32_t v) {
    int i;
    for (i = 3; i >= 0; --i) sl_bytes_push(b, (uint8_t)(v >> (8 * i)));
}
static void put_vlq(SlBytes *b, uint32_t v) {
    uint8_t tmp[4];
    int n = 0, i;
    tmp[n++] = (uint8_t)(v & 0x7f);
    v >>= 7;
    while (v) {
        tmp[n++] = (uint8_t)(0x80 | (v & 0x7f));
        v >>= 7;
    }
    for (i = n - 1; i >= 0; --i) sl_bytes_push(b, tmp[i]);
}
static void tb_delta(SlBytes *t, uint32_t delta) { put_vlq(t, delta); }
static void tb_raw(SlBytes *t, const uint8_t *p, size_t n) {
    sl_bytes_append(t, p, n);
}
static void tb_note(SlBytes *t, uint32_t delta, int on, int ch, int pitch,
                    int vel) {
    tb_delta(t, delta);
    sl_bytes_push(t, (uint8_t)((on ? 0x90 : 0x80) | ch));
    sl_bytes_push(t, (uint8_t)pitch);
    sl_bytes_push(t, (uint8_t)vel);
}
static void tb_cc(SlBytes *t, uint32_t delta, int ch, int cc, int val) {
    tb_delta(t, delta);
    sl_bytes_push(t, (uint8_t)(0xb0 | ch));
    sl_bytes_push(t, (uint8_t)cc);
    sl_bytes_push(t, (uint8_t)val);
}
static void tb_program(SlBytes *t, uint32_t delta, int ch, int prog) {
    tb_delta(t, delta);
    sl_bytes_push(t, (uint8_t)(0xc0 | ch));
    sl_bytes_push(t, (uint8_t)prog);
}
static void tb_bend(SlBytes *t, uint32_t delta, int ch, int bend14) {
    tb_delta(t, delta);
    sl_bytes_push(t, (uint8_t)(0xe0 | ch));
    sl_bytes_push(t, (uint8_t)(bend14 & 0x7f));
    sl_bytes_push(t, (uint8_t)((bend14 >> 7) & 0x7f));
}
static void tb_meta(SlBytes *t, uint32_t delta, int type,
                    const uint8_t *p, size_t n) {
    tb_delta(t, delta);
    sl_bytes_push(t, 0xff);
    sl_bytes_push(t, (uint8_t)type);
    put_vlq(t, (uint32_t)n);
    if (n) sl_bytes_append(t, p, n);
}
static void tb_tempo(SlBytes *t, uint32_t delta, uint32_t usec) {
    uint8_t p[3] = {(uint8_t)(usec >> 16), (uint8_t)(usec >> 8),
                    (uint8_t)usec};
    tb_meta(t, delta, 0x51, p, 3);
}
static void tb_eot(SlBytes *t, uint32_t delta) {
    tb_meta(t, delta, 0x2f, NULL, 0);
}
/* Wrap one track body in MThd+MTrk.  Caller frees. */
static SlBytes make_smf(const SlBytes *track, int format, int division) {
    SlBytes out;
    sl_bytes_init(&out);
    sl_bytes_append(&out, "MThd", 4);
    put_be32(&out, 6);
    put_be16(&out, (unsigned)format);
    put_be16(&out, 1);
    put_be16(&out, (unsigned)division);
    sl_bytes_append(&out, "MTrk", 4);
    put_be32(&out, (uint32_t)track->size);
    sl_bytes_append(&out, track->data, track->size);
    return out;
}

/* ---- render invariants ------------------------------------------- */
static void check_pcm_invariants(const PcmBuffer *pcm, const char *label,
                                 long id) {
    size_t i;
    int peak = 0;
    long out_of_range = 0;
    for (i = 0; i < pcm->samples.size; ++i) {
        int v = pcm->samples.data[i];
        /* Soft clip asymptote is inside int16: never -32768. */
        if (v < -32767 || v > 32767) ++out_of_range;
        if (v < 0) v = -v;
        if (v > peak) peak = v;
    }
    CHECK(out_of_range == 0, "%s %ld %ld samples out of range", label,
          id, out_of_range);
    CHECK(pcm->channels == 1 || pcm->channels == 2,
          "%s %ld channels %d", label, id, pcm->channels);
}
static void check_synth_invariants(const SynthResult *r, const char *label,
                                   long id) {
    size_t i;
    int peak = 0;
    if (!r->ok) {
        CHECK(sl_string_cstr(&r->error)[0] != '\0',
              "%s %ld error empty", label, id);
        return;
    }
    check_pcm_invariants(&r->pcm, label, id);
    for (i = 0; i < r->pcm.samples.size; ++i) {
        int v = r->pcm.samples.data[i];
        if (v < 0) v = -v;
        if (v > peak) peak = v;
    }
    CHECK(r->peak == peak, "%s %ld peak %d recomputed %d", label, id,
          r->peak, peak);
    CHECK(r->checksum == pcm_checksum_fnv1a64(&r->pcm),
          "%s %ld checksum field", label, id);
    if (r->peak_pre_clip <= 32767)
        CHECK(r->clipped_frames == 0, "%s %ld clipped %zu pre %d", label,
              id, r->clipped_frames, r->peak_pre_clip);
    CHECK(r->duration_seconds >= 0.0 && r->duration_seconds < 1e9,
          "%s %ld duration %g", label, id, r->duration_seconds);
}

/* Parse + capped render of arbitrary bytes; the mutation workhorse.
 * Returns true when the SMF parsed. */
static bool render_bytes_capped(const uint8_t *data, size_t size,
                                const char *label, long id, int variant) {
    static const int gains[4] = {64, 256, 4096, 0};
    static const int voices[3] = {64, 1, 128};
    Smf smf = parse_smf(sound_byte_span(data, size));
    ++g_midi_cases;
    if (!smf.ok) {
        CHECK(sl_string_cstr(&smf.error)[0] != '\0',
              "%s %ld parse error empty", label, id);
        Smf_free(&smf);
        return false;
    }
    ++g_midi_parse_ok;
    {
        MidiSummary summary = summarize(&smf);
        MidiOptionalDouble dur = duration_seconds(&smf);
        SlString dump = dump_events(&smf, 4);
        SynthOptions o;
        SynthResult r;
        CHECK(summary.channel_mask ==
                  (uint16_t)(summary.channel_mask & 0xffff),
              "%s %ld mask", label, id);
        if (dur.has)
            CHECK(dur.value >= 0.0, "%s %ld dur %g", label, id, dur.value);
        sl_string_free(&dump);
        SynthOptions_init(&o);
        o.sample_rate = 8000;
        o.channels = (variant % 5 == 4) ? 2 : 1;
        o.max_seconds = 0.05;
        o.tail_ms = (variant % 3 == 2) ? 10 : 0;
        o.master_gain_q8 = gains[variant & 3];
        o.max_voices = voices[variant % 3];
        r = synth_render_smf(&smf, &o);
        check_synth_invariants(&r, label, id);
        if (r.ok) {
            CHECK(PcmBuffer_frames(&r.pcm) <= 400,
                  "%s %ld cap frames %zu", label, id,
                  PcmBuffer_frames(&r.pcm));
            CHECK(r.notes_rendered <= summary.note_on,
                  "%s %ld notes %zu > %zu", label, id, r.notes_rendered,
                  summary.note_on);
            if (g_long || id % 16 == 0) {
                SynthResult r2 = synth_render_smf(&smf, &o);
                CHECK(r2.ok && r2.checksum == r.checksum,
                      "%s %ld determinism", label, id);
                SynthResult_free(&r2);
            }
        }
        SynthResult_free(&r);
    }
    Smf_free(&smf);
    return true;
}

/* Mutate a copy: 1-8 byte flips, or truncation, or 0x00/0xff sets. */
static void mutate_and_render(const uint8_t *data, size_t size, Rng *rng,
                              const char *label, long id) {
    SlBytes copy;
    int mode, i, flips;
    sl_bytes_init(&copy);
    sl_bytes_append(&copy, data, size);
    mode = rng_below(rng, 4);
    if (mode == 0 && copy.size > 1) {
        copy.size = (size_t)rng_below(rng, (int)copy.size);
    } else {
        flips = 1 + rng_below(rng, 8);
        for (i = 0; i < flips && copy.size > 0; ++i) {
            size_t pos = (size_t)rng_below(rng, (int)copy.size);
            if (mode == 1)
                copy.data[pos] ^= (uint8_t)(1 + rng_below(rng, 255));
            else if (mode == 2)
                copy.data[pos] = rng_below(rng, 2) ? 0xff : 0x00;
            else {
                /* Low-7-bit flips in the track body: keeps the
                 * status/data class of most bytes, so far more
                 * mutants reach the synth instead of dying in the
                 * parser (the other modes cover parser rejection). */
                size_t lo = copy.size > 22 ? 22 : 0;
                pos = lo + (size_t)rng_below(rng, (int)(copy.size - lo));
                copy.data[pos] ^= (uint8_t)(1 + rng_below(rng, 127));
            }
        }
    }
    render_bytes_capped(copy.data, copy.size, label, id, (int)id);
    sl_bytes_free(&copy);
}

/* ---- structured absurd SMFs -------------------------------------- */
static int64_t pcm_energy(const PcmBuffer *pcm, size_t first, size_t frames) {
    int64_t sum = 0;
    size_t i;
    for (i = 0; i < frames; ++i) {
        size_t idx = (first + i) * (size_t)pcm->channels;
        if (idx >= pcm->samples.size) break;
        sum += llabs((long long)pcm->samples.data[idx]);
    }
    return sum;
}
/* Render a one-track body uncapped, mono 8000 Hz, no tail. */
static SynthResult render_track(const SlBytes *track, int division) {
    SlBytes smf_bytes = make_smf(track, 0, division);
    Smf smf = parse_smf(sound_byte_span_bytes(&smf_bytes));
    SynthOptions o;
    SynthResult r;
    SynthOptions_init(&o);
    o.sample_rate = 8000;
    o.channels = 1;
    o.tail_ms = 0;
    o.master_gain_q8 = 256;
    r = synth_render_smf(&smf, &o);
    Smf_free(&smf);
    sl_bytes_free(&smf_bytes);
    return r;
}

static void test_structured_smf(void) {
    long id = 0;
    /* Tempo extremes: 0 (ignored), 1, max, same-tick stack,
     * tempo exactly at note/end, absurd time/key signatures. */
    {
        static const uint32_t tempos[] = {0, 1, 2, 1000, 500000,
                                          0xffffff, 0x800000};
        size_t i;
        for (i = 0; i < sizeof tempos / sizeof tempos[0]; ++i) {
            SlBytes t, smf;
            sl_bytes_init(&t);
            tb_tempo(&t, 0, tempos[i]);
            tb_note(&t, 0, 1, 0, 60, 100);
            tb_note(&t, 480, 0, 0, 60, 64);
            tb_eot(&t, 0);
            smf = make_smf(&t, 0, 480);
            render_bytes_capped(smf.data, smf.size, "tempo", id++, 1);
            sl_bytes_free(&smf);
            sl_bytes_free(&t);
        }
    }
    {
        SlBytes t, smf;
        uint8_t tsig[4] = {0, 255, 255, 255};
        uint8_t ksig[2] = {0x7f, 0x7f};
        int i;
        sl_bytes_init(&t);
        tb_meta(&t, 0, 0x58, tsig, 4); /* time sig 0 / 2^255 */
        tb_meta(&t, 0, 0x59, ksig, 2);
        for (i = 0; i < 50; ++i) tb_tempo(&t, 0, 1000 + (uint32_t)i);
        tb_note(&t, 0, 1, 0, 69, 127);
        tb_tempo(&t, 480, 0xffffff); /* at the note-off tick */
        tb_note(&t, 0, 0, 0, 69, 64);
        tb_eot(&t, 480);
        smf = make_smf(&t, 1, 480);
        render_bytes_capped(smf.data, smf.size, "tempo-stack", id++, 1);
        sl_bytes_free(&smf);
        sl_bytes_free(&t);
    }
    /* Divisions: PPQ 1 / 32767, SMPTE (parse ok, render error),
     * format 2, zero tracks via header lie handled by mutation. */
    {
        static const int divisions[] = {1, 24, 480, 32767,
                                        0x8000, 0xe728, 0xffff};
        size_t i;
        for (i = 0; i < sizeof divisions / sizeof divisions[0]; ++i) {
            SlBytes t, smf;
            sl_bytes_init(&t);
            tb_note(&t, 0, 1, 0, 60, 100);
            tb_note(&t, 96, 0, 0, 60, 64);
            tb_eot(&t, 0);
            smf = make_smf(&t, i == 0 ? 2 : 0, divisions[i]);
            render_bytes_capped(smf.data, smf.size, "division", id++, 1);
            sl_bytes_free(&smf);
            sl_bytes_free(&t);
        }
    }
    /* Running-status abuse: valid run, run after meta (cancelled:
     * parse error), run after sysex (error), run with no prior
     * (error), data byte >= 0x80 (error), overlong VLQ (error),
     * unsupported status 0xf1/0xf8 (error), truncated events. */
    {
        static const uint8_t valid_run[] = {0, 0x90, 60, 100, 0, 62, 100,
                                            0x83, 0x60, 0x80, 60, 64,
                                            0, 62, 64};
        static const uint8_t run_after_meta[] = {
            0, 0x90, 60, 100, 0, 0xff, 0x01, 1, 'x', 0, 62, 100};
        static const uint8_t run_after_sysex[] = {
            0, 0x90, 60, 100, 0, 0xf0, 2, 0x7e, 0x7f, 0, 62, 100};
        static const uint8_t run_no_prior[] = {0, 60, 100};
        static const uint8_t data_hi[] = {0, 0x90, 60, 0x80};
        static const uint8_t vlq_long[] = {0x81, 0x81, 0x81, 0x81, 0x01,
                                           0x90, 60, 100};
        static const uint8_t status_f1[] = {0, 0xf1, 0x00};
        static const uint8_t status_f8[] = {0, 0xf8};
        static const uint8_t trunc_note[] = {0, 0x90, 60};
        static const uint8_t trunc_meta[] = {0, 0xff, 0x51, 3, 0x07};
        static const uint8_t trunc_sysex[] = {0, 0xf0, 0x7f, 1, 2};
        static const struct {
            const uint8_t *p;
            size_t n;
            int parse_ok;
        } cases[] = {
            {valid_run, sizeof valid_run, 1},
            {run_after_meta, sizeof run_after_meta, 0},
            {run_after_sysex, sizeof run_after_sysex, 0},
            {run_no_prior, sizeof run_no_prior, 0},
            {data_hi, sizeof data_hi, 0},
            {vlq_long, sizeof vlq_long, 0},
            {status_f1, sizeof status_f1, 0},
            {status_f8, sizeof status_f8, 0},
            {trunc_note, sizeof trunc_note, 0},
            {trunc_meta, sizeof trunc_meta, 0},
            {trunc_sysex, sizeof trunc_sysex, 0},
        };
        size_t i;
        for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
            SlBytes t, smf;
            bool ok;
            sl_bytes_init(&t);
            tb_raw(&t, cases[i].p, cases[i].n);
            tb_eot(&t, 0);
            smf = make_smf(&t, 0, 480);
            ok = render_bytes_capped(smf.data, smf.size, "running", id++,
                                     1);
            CHECK(ok == (cases[i].parse_ok != 0),
                  "running case %zu parse %d want %d", i, ok,
                  cases[i].parse_ok);
            sl_bytes_free(&smf);
            sl_bytes_free(&t);
        }
        /* Every truncation of a valid SMF. */
        {
            SlBytes t, smf;
            size_t cut;
            sl_bytes_init(&t);
            tb_raw(&t, valid_run, sizeof valid_run);
            tb_eot(&t, 0);
            smf = make_smf(&t, 0, 480);
            for (cut = 0; cut < smf.size; ++cut)
                render_bytes_capped(smf.data, cut, "trunc", id++, 1);
            sl_bytes_free(&smf);
            sl_bytes_free(&t);
        }
    }
    /* Sysex / meta floods + huge sysex payload. */
    {
        SlBytes t, smf;
        uint8_t payload[64];
        int i;
        memset(payload, 0x7f, sizeof payload);
        sl_bytes_init(&t);
        for (i = 0; i < 2000; ++i) {
            tb_delta(&t, 0);
            sl_bytes_push(&t, (i & 1) ? 0xf7 : 0xf0);
            put_vlq(&t, sizeof payload);
            tb_raw(&t, payload, sizeof payload);
            tb_meta(&t, 0, 0x01, payload, 8);
        }
        tb_note(&t, 0, 1, 0, 60, 100);
        tb_eot(&t, 480);
        smf = make_smf(&t, 0, 480);
        CHECK(render_bytes_capped(smf.data, smf.size, "sysex-flood",
                                  id++, 1),
              "sysex flood parses");
        sl_bytes_free(&smf);
        sl_bytes_free(&t);
    }
    /* Tempo flood (hunt-5 quadratic regression): N tempo metas
     * interleaved with N notes, capped render.  Pre-fix this was
     * O(N^2) span divisions (20k did not finish in 10 s ASan). */
    {
        SlBytes t, smf;
        int i, n = g_long ? 100000 : 20000;
        sl_bytes_init(&t);
        for (i = 0; i < n; ++i) {
            tb_tempo(&t, 0, 500000);
            tb_note(&t, 1, 1, 0, 60, 1);
        }
        tb_eot(&t, 0);
        smf = make_smf(&t, 1, 480);
        CHECK(render_bytes_capped(smf.data, smf.size, "tempo-flood",
                                  id++, 1),
              "tempo flood parses");
        printf("tempo flood events=%d\n", 2 * n);
        sl_bytes_free(&smf);
        sl_bytes_free(&t);
    }
    /* Huge note count at one tick: stealing counted exactly. */
    {
        SlBytes t;
        SynthResult r;
        int i, n = g_long ? 200000 : 20000;
        sl_bytes_init(&t);
        for (i = 0; i < n; ++i)
            tb_note(&t, 0, 1, i % 16, i % 128, 127);
        tb_eot(&t, 480);
        {
            SlBytes smf = make_smf(&t, 0, 480);
            Smf parsed = parse_smf(sound_byte_span_bytes(&smf));
            SynthOptions o;
            SynthOptions_init(&o);
            o.sample_rate = 8000;
            o.channels = 1;
            o.tail_ms = 0;
            o.max_seconds = 0.05;
            o.max_voices = 128;
            o.master_gain_q8 = 4096;
            r = synth_render_smf(&parsed, &o);
            check_synth_invariants(&r, "note-flood", id);
            CHECK(r.ok && r.notes_rendered == (size_t)n,
                  "note flood rendered %zu want %d", r.notes_rendered, n);
            CHECK(r.notes_stolen == (size_t)(n - 128),
                  "note flood stolen %zu", r.notes_stolen);
            CHECK(r.clipped_frames > 0, "note flood clips (soft)");
            SynthResult_free(&r);
            Smf_free(&parsed);
            sl_bytes_free(&smf);
        }
        printf("note flood notes=%d\n", n);
        sl_bytes_free(&t);
        ++id;
    }
    /* All programs / all drum notes / all CCs at extremes,
     * pitch-bend + RPN range extremes. */
    {
        SlBytes t, smf;
        int i;
        sl_bytes_init(&t);
        for (i = 0; i < 128; ++i) {
            tb_program(&t, 0, i % 16, i);
            tb_note(&t, 0, 1, i % 16, i, 127);
            tb_note(&t, 0, 1, 9, i, 127); /* every drum note */
        }
        for (i = 0; i < 128; ++i) {
            tb_cc(&t, 0, i % 16, i, 0);
            tb_cc(&t, 0, i % 16, i, 127);
        }
        tb_cc(&t, 0, 0, 101, 0);
        tb_cc(&t, 0, 0, 100, 0);
        tb_cc(&t, 0, 0, 6, 127); /* bend range clamp 24 */
        tb_bend(&t, 0, 0, 16383);
        tb_bend(&t, 0, 0, 0);
        tb_cc(&t, 0, 0, 6, 0); /* range 0 */
        tb_bend(&t, 0, 0, 16383);
        tb_eot(&t, 960);
        smf = make_smf(&t, 0, 480);
        render_bytes_capped(smf.data, smf.size, "extremes", id++, 2);
        sl_bytes_free(&smf);
        sl_bytes_free(&t);
    }
    /* Stuck notes / pedal: pedal-held organ sustains; CC64-up and
     * CC121 both release it (CC121 is the hunt-5 regression: it
     * used to reset the pedal flag but leave voices pedal-held
     * at sustain forever).  All-notes-off / all-sound-off too. */
    {
        int variant;
        int64_t tail_energy[4];
        for (variant = 0; variant < 4; ++variant) {
            SlBytes t;
            SynthResult r;
            sl_bytes_init(&t);
            tb_program(&t, 0, 0, 16); /* organ: sustains */
            tb_cc(&t, 0, 0, 64, 127); /* pedal down */
            tb_note(&t, 0, 1, 0, 69, 127);
            tb_note(&t, 480, 0, 0, 69, 64); /* pedal-held */
            if (variant == 1) tb_cc(&t, 0, 0, 64, 0);
            if (variant == 2) tb_cc(&t, 0, 0, 121, 0);
            if (variant == 3) tb_cc(&t, 0, 0, 123, 0);
            tb_eot(&t, 1920);
            r = render_track(&t, 480);
            check_synth_invariants(&r, "pedal", variant);
            CHECK(r.ok, "pedal variant %d renders", variant);
            /* Last 0.25 s of the 2.5 s render. */
            tail_energy[variant] =
                pcm_energy(&r.pcm, PcmBuffer_frames(&r.pcm) - 2000, 2000);
            SynthResult_free(&r);
            sl_bytes_free(&t);
        }
        printf("pedal tail energy held=%lld cc64up=%lld cc121=%lld "
               "cc123=%lld\n",
               (long long)tail_energy[0], (long long)tail_energy[1],
               (long long)tail_energy[2], (long long)tail_energy[3]);
        CHECK(tail_energy[0] > 1000000, "pedal-held sustains");
        CHECK(tail_energy[1] < tail_energy[0] / 20, "cc64-up releases");
        CHECK(tail_energy[2] < tail_energy[0] / 20,
              "cc121 releases pedal-held (hunt5)");
        CHECK(tail_energy[3] < tail_energy[0] / 20, "cc123 releases");
    }
    /* Note-on/off mismatch, velocity-0 offs, retrigger same pitch
     * under pedal, open notes at track end. */
    {
        SlBytes t, smf;
        sl_bytes_init(&t);
        tb_note(&t, 0, 0, 0, 60, 64);   /* off with no on */
        tb_note(&t, 0, 1, 0, 60, 0);    /* velocity 0 */
        tb_cc(&t, 0, 0, 64, 127);
        tb_note(&t, 0, 1, 0, 60, 100);
        tb_note(&t, 120, 0, 0, 60, 64); /* pedal-held */
        tb_note(&t, 0, 1, 0, 60, 100);  /* retrigger */
        tb_note(&t, 120, 0, 0, 60, 64);
        tb_cc(&t, 0, 0, 64, 0);
        tb_note(&t, 0, 1, 3, 0, 127);   /* lowest pitch, left open */
        tb_note(&t, 0, 1, 3, 127, 127); /* highest, left open */
        tb_eot(&t, 480);
        smf = make_smf(&t, 0, 480);
        render_bytes_capped(smf.data, smf.size, "mismatch", id++, 1);
        sl_bytes_free(&smf);
        sl_bytes_free(&t);
    }
    /* Max delta-times: duration saturates / fails cleanly uncapped,
     * renders capped. */
    {
        SlBytes t, smf;
        sl_bytes_init(&t);
        tb_note(&t, 0x0fffffffu, 1, 0, 60, 100);
        tb_note(&t, 0x0fffffffu, 0, 0, 60, 64);
        tb_eot(&t, 0x0fffffffu);
        smf = make_smf(&t, 0, 1);
        render_bytes_capped(smf.data, smf.size, "max-delta", id++, 1);
        {
            Smf parsed = parse_smf(sound_byte_span_bytes(&smf));
            SynthOptions o;
            SynthResult r;
            SynthOptions_init(&o);
            r = synth_render_smf(&parsed, &o); /* uncapped: too large */
            CHECK(!r.ok, "max-delta uncapped fails cleanly");
            SynthResult_free(&r);
            Smf_free(&parsed);
        }
        sl_bytes_free(&smf);
        sl_bytes_free(&t);
    }
    printf("structured smf cases=%ld\n", id);
}

/* Rich synthetic SMF used as the mutation base. */
static SlBytes rich_smf(void) {
    SlBytes t;
    int i;
    sl_bytes_init(&t);
    tb_tempo(&t, 0, 400000);
    tb_program(&t, 0, 0, 48);
    tb_program(&t, 0, 1, 32);
    tb_cc(&t, 0, 0, 7, 100);
    tb_cc(&t, 0, 0, 10, 32);
    tb_cc(&t, 0, 0, 64, 127);
    for (i = 0; i < 32; ++i) {
        tb_note(&t, i ? 60 : 0, 1, i % 4, 48 + (i * 7) % 36, 90);
        if (i % 8 == 4) tb_bend(&t, 0, 0, 12000);
        if (i % 8 == 6) tb_cc(&t, 0, 0, 1, 80);
    }
    tb_cc(&t, 120, 0, 64, 0);
    tb_tempo(&t, 0, 600000);
    for (i = 0; i < 16; ++i) tb_note(&t, 30, 0, i % 4, 48 + (i * 7) % 36, 64);
    {
        uint8_t sx[5] = {0x7e, 0x7f, 9, 1, 0xf7};
        tb_delta(&t, 0);
        sl_bytes_push(&t, 0xf0);
        put_vlq(&t, sizeof sx);
        tb_raw(&t, sx, sizeof sx);
    }
    tb_eot(&t, 240);
    {
        SlBytes smf = make_smf(&t, 1, 480);
        sl_bytes_free(&t);
        return smf;
    }
}

static void test_synthetic_mutations(Rng *rng) {
    SlBytes base = rich_smf();
    long i, n = g_long ? 50000 : 2000;
    render_bytes_capped(base.data, base.size, "rich-base", 0, 1);
    for (i = 0; i < n; ++i)
        mutate_and_render(base.data, base.size, rng, "rich-mut", i);
    /* Random garbage with a valid header + declared track. */
    for (i = 0; i < n / 4; ++i) {
        SlBytes t, smf;
        int j, len = rng_below(rng, 300);
        sl_bytes_init(&t);
        for (j = 0; j < len; ++j)
            sl_bytes_push(&t, (uint8_t)rng_below(rng, 256));
        smf = make_smf(&t, rng_below(rng, 3), 1 + rng_below(rng, 960));
        render_bytes_capped(smf.data, smf.size, "garbage", i, (int)i);
        sl_bytes_free(&smf);
        sl_bytes_free(&t);
    }
    printf("synthetic mutations=%ld garbage=%ld\n", n, n / 4);
    sl_bytes_free(&base);
}

/* Synth options + programmatic Smf extremes (public struct). */
static void test_synth_options(void) {
    SlBytes track, bytes;
    Smf smf;
    sl_bytes_init(&track);
    tb_note(&track, 0, 1, 0, 69, 100);
    tb_note(&track, 480, 0, 0, 69, 64);
    tb_eot(&track, 0);
    bytes = make_smf(&track, 0, 480);
    smf = parse_smf(sound_byte_span_bytes(&bytes));
    CHECK(smf.ok, "options base parses");
    {
        static const struct {
            int rate, ch, gain, voices, tail;
            double maxsec;
            int ok;
        } cases[] = {
            {22050, 1, 64, 64, 0, 0, 1},     {999, 1, 64, 64, 0, 0, 0},
            {192001, 1, 64, 64, 0, 0, 0},    {22050, 0, 64, 64, 0, 0, 0},
            {22050, 3, 64, 64, 0, 0, 0},     {22050, 1, -1, 64, 0, 0, 0},
            {22050, 1, 4097, 64, 0, 0, 0},   {22050, 1, 64, 0, 0, 0, 0},
            {22050, 1, 64, 129, 0, 0, 0},    {22050, 1, 64, 64, -1, 0, 0},
            {22050, 1, 64, 64, 10001, 0, 0}, {22050, 1, 64, 64, 0, -1, 0},
            {1000, 2, 4096, 128, 10000, 0.01, 1},
            {192000, 2, 0, 1, 0, 0.001, 1},
        };
        size_t i;
        for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
            SynthOptions o;
            SynthResult r;
            SynthOptions_init(&o);
            o.sample_rate = cases[i].rate;
            o.channels = cases[i].ch;
            o.master_gain_q8 = cases[i].gain;
            o.max_voices = cases[i].voices;
            o.tail_ms = cases[i].tail;
            o.max_seconds = cases[i].maxsec;
            r = synth_render_smf(&smf, &o);
            CHECK(r.ok == (cases[i].ok != 0), "options case %zu ok %d", i,
                  r.ok);
            check_synth_invariants(&r, "options", (long)i);
            SynthResult_free(&r);
        }
        /* NaN cap must error, +inf is "no cap" (hunt 5). */
        {
            SynthOptions o;
            SynthResult r;
            SynthOptions_init(&o);
            o.max_seconds = NAN;
            r = synth_render_smf(&smf, &o);
            CHECK(!r.ok, "max_seconds NaN rejected");
            SynthResult_free(&r);
            o.max_seconds = INFINITY;
            o.tail_ms = 0;
            r = synth_render_smf(&smf, &o);
            CHECK(r.ok && PcmBuffer_frames(&r.pcm) == 11025,
                  "max_seconds inf uncapped frames %zu",
                  PcmBuffer_frames(&r.pcm));
            SynthResult_free(&r);
        }
    }
    /* render_smf_to_pcm amplitude extremes (INT_MAX overflowed). */
    {
        static const int amps[] = {INT_MIN, -1, 0, 1, 6000, 32767,
                                   INT_MAX};
        size_t i;
        for (i = 0; i < sizeof amps / sizeof amps[0]; ++i) {
            MidiRenderOptions o;
            MidiRenderResult r;
            MidiRenderOptions_init(&o);
            o.note_amplitude = amps[i];
            r = render_smf_to_pcm(&smf, &o);
            CHECK(r.ok, "amplitude %d renders", amps[i]);
            check_pcm_invariants(&r.pcm, "amplitude", (long)i);
            MidiRenderResult_free(&r);
        }
    }
    Smf_free(&smf);
    sl_bytes_free(&bytes);
    sl_bytes_free(&track);

    /* Programmatic events outside parser guarantees. */
    {
        Smf s;
        MidiTrack t;
        MidiEvent e;
        SynthOptions o;
        SynthResult r;
        MidiSummary summary;
        Smf_init(&s);
        s.ok = true;
        s.division = 480;
        s.ticks_per_quarter = 480;
        MidiTrack_init(&t);
        MidiEvent_init(&e);
        e.kind = MidiEventKind_ControlChange;
        e.channel = 0; e.data1 = 7; e.data2 = INT_MAX; e.tick = 0;
        SL_VEC_PUSH(t.events, e);
        MidiEvent_init(&e);
        e.kind = MidiEventKind_NoteOn;
        e.channel = 100; e.data1 = INT_MAX; e.data2 = INT_MAX; e.tick = 0;
        SL_VEC_PUSH(t.events, e);
        MidiEvent_init(&e);
        e.kind = MidiEventKind_NoteOn;
        e.channel = 0; e.data1 = INT_MIN; e.data2 = INT_MAX; e.tick = 0;
        SL_VEC_PUSH(t.events, e);
        MidiEvent_init(&e);
        e.kind = MidiEventKind_PitchBend;
        e.channel = 0; e.data1 = INT_MAX; e.data2 = INT_MIN; e.tick = 0;
        SL_VEC_PUSH(t.events, e);
        t.end_tick = 480;
        SL_VEC_PUSH(s.tracks, t);
        summary = summarize(&s); /* channel 100 shift was UB */
        CHECK(summary.events == 4, "programmatic summary");
        SynthOptions_init(&o);
        o.channels = 1;
        o.tail_ms = 0;
        r = synth_render_smf(&s, &o);
        check_synth_invariants(&r, "programmatic", 0);
        CHECK(r.ok && r.peak <= 32767, "programmatic peak %d", r.peak);
        SynthResult_free(&r);
        Smf_free(&s);
    }
}

/* ---- SFX decode -------------------------------------------------- */
static void check_decode_invariants(const SoundDecodeResult *r, int type,
                                    size_t payload_size, const char *label,
                                    long id) {
    ++g_sfx_cases;
    if (!r->ok) {
        CHECK(sl_string_cstr(&r->error)[0] != '\0',
              "%s %ld decode error empty", label, id);
        return;
    }
    CHECK(r->pcm.sample_rate >= 1, "%s %ld rate %d", label, id,
          r->pcm.sample_rate);
    CHECK(r->pcm.channels >= 1 && r->pcm.channels <= 2,
          "%s %ld channels %d", label, id, r->pcm.channels);
    CHECK(r->pcm.samples.size ==
              PcmBuffer_frames(&r->pcm) * (size_t)r->pcm.channels,
          "%s %ld samples/frames", label, id);
    CHECK(r->trailing_bytes <= payload_size, "%s %ld trailing", label,
          id);
    if (type == 5) {
        CHECK(r->u8.size == r->pcm.samples.size, "%s %ld dpcm u8",
              label, id);
        if (payload_size >= 16)
            CHECK(r->u8.size == (payload_size - 16) * 2,
                  "%s %ld dpcm size %zu payload %zu", label, id,
                  r->u8.size, payload_size);
    }
}
static void decode_mutated(const uint8_t *data, size_t size, int type,
                           Rng *rng, const char *label, long id) {
    SlBytes copy;
    SoundDecodeResult r;
    int mode, i, flips;
    sl_bytes_init(&copy);
    sl_bytes_append(&copy, data, size);
    mode = rng_below(rng, 4);
    if (mode == 0 && copy.size > 1) {
        copy.size = (size_t)rng_below(rng, (int)copy.size);
    } else {
        flips = 1 + rng_below(rng, 8);
        for (i = 0; i < flips && copy.size > 0; ++i) {
            size_t pos = (size_t)rng_below(rng, (int)copy.size);
            copy.data[pos] = mode == 1
                                 ? (uint8_t)(copy.data[pos] ^
                                             (1 + rng_below(rng, 255)))
                                 : (uint8_t)rng_below(rng, 256);
        }
    }
    r = type == 5 ? decode_dpcm_type5(sound_byte_span_bytes(&copy), 4096)
                  : decode_snd_type51(sound_byte_span_bytes(&copy));
    check_decode_invariants(&r, type, copy.size, label, id);
    if (r.ok && (g_long || id % 8 == 0)) {
        SoundDecodeResult r2 =
            type == 5
                ? decode_dpcm_type5(sound_byte_span_bytes(&copy), 4096)
                : decode_snd_type51(sound_byte_span_bytes(&copy));
        CHECK(r2.ok &&
                  pcm_checksum_fnv1a64(&r2.pcm) ==
                      pcm_checksum_fnv1a64(&r.pcm),
              "%s %ld decode determinism", label, id);
        SoundDecodeResult_free(&r2);
    }
    SoundDecodeResult_free(&r);
    sl_bytes_free(&copy);
}

/* Synthetic snd builders. */
static SlBytes make_snd_standard(int format, uint32_t frames,
                                 uint32_t rate_fixed, int encode) {
    SlBytes b;
    uint32_t i;
    sl_bytes_init(&b);
    if (format == 1) {
        put_be16(&b, 1);
        put_be16(&b, 1);      /* one data format */
        put_be16(&b, 0);
        put_be32(&b, 0);      /* init option */
        put_be16(&b, 1);      /* one command */
    } else {
        put_be16(&b, 2);
        put_be16(&b, 0);      /* refCount */
        put_be16(&b, 1);
    }
    put_be16(&b, 0x8051);
    put_be16(&b, 0);
    put_be32(&b, format == 1 ? 20 : 14); /* header offset */
    put_be32(&b, 0);                     /* samplePtr */
    put_be32(&b, frames);
    put_be32(&b, rate_fixed);
    put_be32(&b, 0);
    put_be32(&b, 0);
    sl_bytes_push(&b, (uint8_t)encode);
    sl_bytes_push(&b, 60);
    for (i = 0; i < frames && i < 4096; ++i)
        sl_bytes_push(&b, (uint8_t)(0x80 + (i % 32) - 16));
    return b;
}
static SlBytes make_snd_extended(uint32_t channels, uint32_t frames,
                                 uint16_t bits) {
    SlBytes b;
    size_t header_at;
    uint32_t i;
    sl_bytes_init(&b);
    put_be16(&b, 2);
    put_be16(&b, 0);
    put_be16(&b, 1);
    put_be16(&b, 0x8050);
    put_be16(&b, 0);
    put_be32(&b, 14);
    header_at = b.size;
    put_be32(&b, 0);        /* samplePtr */
    put_be32(&b, channels); /* numChannels (length field) */
    put_be32(&b, 22050u << 16);
    put_be32(&b, 0);
    put_be32(&b, 0);
    sl_bytes_push(&b, 0xfe);
    sl_bytes_push(&b, 60);
    put_be32(&b, frames); /* numFrames at +22 */
    while (b.size < header_at + 48) sl_bytes_push(&b, 0);
    put_be16(&b, bits); /* sampleSize at +48 */
    while (b.size < header_at + 64) sl_bytes_push(&b, 0);
    for (i = 0; i < frames * (channels <= 2 ? channels : 1) *
                        (bits == 16 ? 2u : 1u) &&
                i < 8192;
         ++i)
        sl_bytes_push(&b, (uint8_t)(i * 37));
    return b;
}

static void test_sfx_synthetic(Rng *rng) {
    /* DPCM extremes. */
    {
        static const int rates[] = {INT_MIN, -1, 0, 1, 4096, 65536,
                                    INT_MAX};
        size_t i;
        uint8_t payload[16 + 256];
        memset(payload, 0x7f, 16); /* delta table +127 */
        memset(payload + 16, 0xff, 256);
        for (i = 0; i < sizeof rates / sizeof rates[0]; ++i) {
            SoundDecodeResult r = decode_dpcm_type5(
                sound_byte_span(payload, sizeof payload), rates[i]);
            check_decode_invariants(&r, 5, sizeof payload, "dpcm-rate",
                                    (long)i);
            CHECK(r.ok, "dpcm rate %d ok", rates[i]);
            SoundDecodeResult_free(&r);
        }
        memset(payload, 0x80, sizeof payload); /* delta -128, nibble 8 */
        {
            SoundDecodeResult r = decode_dpcm_type5(
                sound_byte_span(payload, sizeof payload), 4096);
            CHECK(r.ok && r.u8.size == 512, "dpcm -128 table");
            SoundDecodeResult_free(&r);
        }
        for (i = 0; i < 17; ++i) {
            SoundDecodeResult r = decode_dpcm_type5(
                sound_byte_span(payload, i), 4096);
            check_decode_invariants(&r, 5, i, "dpcm-short", (long)i);
            CHECK(r.ok == (i >= 16), "dpcm short %zu ok %d", i, r.ok);
            SoundDecodeResult_free(&r);
        }
    }
    /* snd standard/extended extremes + every prefix truncation. */
    {
        struct {
            SlBytes bytes;
            int ok;
            const char *name;
        } cases[16];
        int n = 0, i;
        cases[n].bytes = make_snd_standard(2, 256, 22050u << 16, 0);
        cases[n].ok = 1; cases[n++].name = "std-fmt2";
        cases[n].bytes = make_snd_standard(1, 256, 11025u << 16, 0);
        cases[n].ok = 1; cases[n++].name = "std-fmt1";
        cases[n].bytes = make_snd_standard(2, 4, 0xffffffffu, 0);
        cases[n].ok = 1; cases[n++].name = "rate-max";
        cases[n].bytes = make_snd_standard(2, 4, 1, 0);
        cases[n].ok = 1; cases[n++].name = "rate-tiny";
        cases[n].bytes = make_snd_standard(2, 0, 22050u << 16, 0);
        cases[n].ok = 0; cases[n++].name = "zero-frames";
        cases[n].bytes = make_snd_standard(2, 0xffffffffu, 22050u << 16, 0);
        cases[n].ok = 0; cases[n++].name = "frames-huge";
        cases[n].bytes = make_snd_standard(2, 256, 0, 0);
        cases[n].ok = 0; cases[n++].name = "rate-zero";
        cases[n].bytes = make_snd_standard(2, 256, 22050u << 16, 0xff);
        cases[n].ok = 0; cases[n++].name = "compressed";
        cases[n].bytes = make_snd_standard(2, 256, 22050u << 16, 0x42);
        cases[n].ok = 0; cases[n++].name = "encode-unknown";
        cases[n].bytes = make_snd_extended(2, 128, 16);
        cases[n].ok = 1; cases[n++].name = "ext-16-stereo";
        cases[n].bytes = make_snd_extended(1, 128, 8);
        cases[n].ok = 1; cases[n++].name = "ext-8-mono";
        cases[n].bytes = make_snd_extended(0, 128, 16);
        cases[n].ok = 0; cases[n++].name = "ext-ch0";
        cases[n].bytes = make_snd_extended(3, 128, 16);
        cases[n].ok = 0; cases[n++].name = "ext-ch3";
        cases[n].bytes = make_snd_extended(0xffffffffu, 128, 16);
        cases[n].ok = 0; cases[n++].name = "ext-ch-huge";
        cases[n].bytes = make_snd_extended(2, 128, 24);
        cases[n].ok = 0; cases[n++].name = "ext-bits24";
        cases[n].bytes = make_snd_extended(2, 0xffffffffu, 16);
        cases[n].ok = 0; cases[n++].name = "ext-frames-huge";
        for (i = 0; i < n; ++i) {
            SoundDecodeResult r =
                decode_snd_type51(sound_byte_span_bytes(&cases[i].bytes));
            check_decode_invariants(&r, 51, cases[i].bytes.size,
                                    cases[i].name, i);
            CHECK(r.ok == (cases[i].ok != 0), "snd %s ok %d want %d",
                  cases[i].name, r.ok, cases[i].ok);
            if (strcmp(cases[i].name, "rate-max") == 0)
                CHECK(r.pcm.sample_rate == 65536,
                      "snd rate-max rounds to 65536 not 0 (hunt5): %d",
                      r.pcm.sample_rate);
            if (strcmp(cases[i].name, "rate-tiny") == 0)
                CHECK(r.pcm.sample_rate == 1, "snd rate-tiny clamps 1");
            SoundDecodeResult_free(&r);
            /* Prefix truncations of the valid ones. */
            if (cases[i].ok) {
                size_t cut;
                for (cut = 0; cut < cases[i].bytes.size; cut += 7) {
                    SoundDecodeResult pr = decode_snd_type51(
                        sound_byte_span(cases[i].bytes.data, cut));
                    check_decode_invariants(&pr, 51, cut, "snd-prefix",
                                            (long)cut);
                    SoundDecodeResult_free(&pr);
                }
            }
            sl_bytes_free(&cases[i].bytes);
        }
    }
    /* Mutations of synthetic payloads. */
    {
        SlBytes snd = make_snd_standard(2, 512, 22050u << 16, 0);
        uint8_t dpcm[16 + 512];
        long i, n = g_long ? 5000 : 400;
        memset(dpcm, 0x11, 16);
        for (i = 0; i < 512; ++i) dpcm[16 + i] = (uint8_t)(i * 29);
        for (i = 0; i < n; ++i) {
            decode_mutated(snd.data, snd.size, 51, rng, "snd-mut", i);
            decode_mutated(dpcm, sizeof dpcm, 5, rng, "dpcm-mut", i);
        }
        sl_bytes_free(&snd);
    }
}

/* ---- disc -------------------------------------------------------- */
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

static void test_disc_midis(const char *simlife_dir, Rng *rng) {
    /* Session-20 pins (timbre fix: MPC Extended arrangement only,
     * per-program GM voices + reverb, gain 96): 22050 Hz stereo +
     * 250 ms tail.  Notes = rendered (half the file's note-ons;
     * the Base duplicate is filtered).  Session-11 pins were
     * ALLDIE 346/3e255e0b30f61947 etc. -- both arrangements. */
    static const struct {
        const char *name;
        size_t notes;
        uint64_t checksum;
    } songs[8] = {
        {"ALLDIE.MID", 173, 0xfd61090d3b7ac87eULL},
        {"DEATH.MID", 11, 0xd90382e7a15d7b57ULL},
        {"DIE.MID", 55, 0xeb07a350eded7df3ULL},
        {"EVO.MID", 110, 0xa3fca0e9be7367ceULL},
        {"MAN.MID", 150, 0xe3e3df43b68fdc02ULL},
        {"PLAGUE.MID", 48, 0xbae107aa4f2decb4ULL},
        {"TITLE.MID", 259, 0x50a544d31cdffa5bULL},
        {"WARN.MID", 54, 0x462454abbcb0e982ULL},
    };
    int i;
    long mut_per = g_long ? 1000 : 40;
    for (i = 0; i < 8; ++i) {
        char sound_dir[8192], path[16384];
        SlBytes data;
        Smf smf;
        SynthOptions o;
        SynthResult r1, r2;
        long m;
        sl_path_join(sound_dir, sizeof sound_dir, simlife_dir, "SOUND");
        sl_path_join(path, sizeof path, sound_dir, songs[i].name);
        sl_bytes_init(&data);
        CHECK(sl_read_file(path, &data), "disc read %s", songs[i].name);
        smf = parse_smf(sound_byte_span_bytes(&data));
        CHECK(smf.ok, "disc parse %s", songs[i].name);
        SynthOptions_init(&o); /* 22050 stereo, 250 ms tail, gain 96 */
        r1 = synth_render_smf(&smf, &o);
        r2 = synth_render_smf(&smf, &o); /* double-render identical */
        check_synth_invariants(&r1, songs[i].name, i);
        CHECK(r1.ok && r2.ok && r1.checksum == r2.checksum,
              "%s double-render", songs[i].name);
        CHECK(r1.checksum == songs[i].checksum,
              "%s checksum %016llx pin %016llx", songs[i].name,
              (unsigned long long)r1.checksum,
              (unsigned long long)songs[i].checksum);
        CHECK(r1.notes_rendered == songs[i].notes, "%s notes %zu",
              songs[i].name, r1.notes_rendered);
        CHECK(r1.clipped_frames == 0 && r1.notes_stolen == 0,
              "%s no clip/steal at default gain", songs[i].name);
        {
            /* DC offset sanity over the whole song. */
            int64_t sum = 0;
            size_t k;
            double mean;
            for (k = 0; k < r1.pcm.samples.size; ++k)
                sum += r1.pcm.samples.data[k];
            mean = r1.pcm.samples.size
                       ? (double)sum / (double)r1.pcm.samples.size
                       : 0.0;
            CHECK(fabs(mean) < 200.0, "%s DC mean %.2f", songs[i].name,
                  mean);
            printf("MID %s notes=%zu frames=%zu peak=%d dc=%.2f "
                   "checksum=%016llx\n",
                   songs[i].name, r1.notes_rendered,
                   PcmBuffer_frames(&r1.pcm), r1.peak, mean,
                   (unsigned long long)r1.checksum);
        }
        SynthResult_free(&r1);
        SynthResult_free(&r2);
        Smf_free(&smf);
        for (m = 0; m < mut_per; ++m)
            mutate_and_render(data.data, data.size, rng, songs[i].name,
                              m);
        sl_bytes_free(&data);
    }
    printf("disc midi mutations=%ld\n", mut_per * 8);
}

static void test_disc_sfx(const char *simlife_dir, Rng *rng) {
    char dat_path[8192], ndx_path[8192];
    SlBytes dat, ndx;
    WingalfArchive archive;
    SlString error;
    size_t i;
    int type5 = 0, type51 = 0, type20 = 0, type50 = 0;
    long mut_per = g_long ? 400 : 16;
    sl_path_join(dat_path, sizeof dat_path, simlife_dir, "WINGALF.DAT");
    sl_path_join(ndx_path, sizeof ndx_path, simlife_dir, "WINGALF.NDX");
    sl_bytes_init(&dat);
    sl_bytes_init(&ndx);
    CHECK(sl_read_file(dat_path, &dat), "read WINGALF.DAT");
    CHECK(sl_read_file(ndx_path, &ndx), "read WINGALF.NDX");
    WingalfArchive_init(&archive);
    sl_string_init(&error);
    CHECK(parse_wingalf_archive(&dat,
                                sl_const_byte_span(ndx.data, ndx.size),
                                &archive, &error),
          "parse WINGALF: %s", sl_string_cstr(&error));
    sl_string_free(&error);
    sl_bytes_free(&ndx);
    for (i = 0; i < archive.records.size; ++i) {
        const ArchiveRecord *rec = &archive.records.data[i];
        SlConstByteSpan payload;
        SoundDecodeResult r1, r2;
        long m;
        if (rec->type == 20 || rec->type == 50) {
            /* Song records: type 20 is byte-identical to the
             * SOUND .MID files (session 12); type 50 is the
             * PC-speaker arrangement, also SMF.  Both must parse
             * and render deterministically (capped here). */
            SlConstByteSpan song = WingalfArchive_payload(&archive, rec);
            if (rec->type == 20) ++type20; else ++type50;
            CHECK(render_bytes_capped(song.data, song.size,
                                      rec->type == 20 ? "type20"
                                                      : "type50",
                                      rec->index, 1),
                  "wingalf song idx %d type %d parses", rec->index,
                  rec->type);
            continue;
        }
        if (rec->type != 5 && rec->type != 51) continue;
        if (rec->type == 5) ++type5; else ++type51;
        payload = WingalfArchive_payload(&archive, rec);
        r1 = rec->type == 5
                 ? decode_dpcm_type5(
                       sound_byte_span(payload.data, payload.size), 4096)
                 : decode_snd_type51(
                       sound_byte_span(payload.data, payload.size));
        r2 = rec->type == 5
                 ? decode_dpcm_type5(
                       sound_byte_span(payload.data, payload.size), 4096)
                 : decode_snd_type51(
                       sound_byte_span(payload.data, payload.size));
        check_decode_invariants(&r1, rec->type, payload.size, "disc-sfx",
                                rec->index);
        CHECK(r1.ok && r2.ok, "disc sfx idx %d type %d decodes",
              rec->index, rec->type);
        CHECK(pcm_checksum_fnv1a64(&r1.pcm) ==
                  pcm_checksum_fnv1a64(&r2.pcm),
              "disc sfx idx %d type %d double-decode", rec->index,
              rec->type);
        printf("SFX idx=%d type=%d payload=%zu frames=%zu rate=%d "
               "checksum=%016llx\n",
               rec->index, rec->type, payload.size,
               PcmBuffer_frames(&r1.pcm), r1.pcm.sample_rate,
               (unsigned long long)pcm_checksum_fnv1a64(&r1.pcm));
        SoundDecodeResult_free(&r1);
        SoundDecodeResult_free(&r2);
        for (m = 0; m < mut_per; ++m)
            decode_mutated(payload.data, payload.size, rec->type, rng,
                           "disc-sfx-mut", m);
    }
    CHECK(type5 == 13, "WINGALF type5 records %d want 13", type5);
    CHECK(type51 == 11, "WINGALF type51 records %d want 11", type51);
    CHECK(type20 == 8, "WINGALF type20 records %d want 8", type20);
    CHECK(type50 == 8, "WINGALF type50 records %d want 8", type50);
    printf("disc sfx records type5=%d type51=%d type20=%d type50=%d "
           "mutations=%ld\n",
           type5, type51, type20, type50, mut_per * (type5 + type51));
    WingalfArchive_free(&archive);
}

/* ---- gate / limiter / SoundMain ---------------------------------- */
static const uint8_t kSmfBytes[] = {
    'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 0x01, 0xe0,
    'M', 'T', 'r', 'k', 0, 0, 0, 13,
    0x00, 0x90, 60, 100, 0x83, 0x60, 0x80, 60, 64,
    0x00, 0xff, 0x2f, 0x00};
static uint8_t kDpcmBytes[16 + 256];
typedef struct {
    int song_requests[64];
    int song_count;
    bool fail_song, fail_sfx;
    int sfx_type;
} Fixture;
static bool hook_song(void *ctx, int index, SlBytes *out) {
    Fixture *f = (Fixture *)ctx;
    if (f->song_count < 64) f->song_requests[f->song_count] = index;
    ++f->song_count;
    if (f->fail_song || index < 0 || index > 8 || index == 5)
        return false;
    sl_bytes_assign(out, &(SlBytes){(uint8_t *)kSmfBytes,
                                    sizeof kSmfBytes, sizeof kSmfBytes});
    return true;
}
static bool hook_sfx(void *ctx, int index, SlBytes *out, int *type) {
    Fixture *f = (Fixture *)ctx;
    if (f->fail_sfx || index < 16 || index > 26) return false;
    sl_bytes_assign(out, &(SlBytes){kDpcmBytes, sizeof kDpcmBytes,
                                    sizeof kDpcmBytes});
    *type = f->sfx_type ? f->sfx_type : 5;
    return true;
}
static void fixture_init(Fixture *f, MemorySink *sink, SoundMain *sm,
                         SoundMainConfig *cfg) {
    SoundMainHooks hooks;
    memset(f, 0, sizeof *f);
    MemorySink_init(sink, 22050, 1);
    SoundMainHooks_init(&hooks);
    hooks.load_song_smf.fn = hook_song;
    hooks.load_song_smf.ctx = f;
    hooks.load_sfx_payload.fn = hook_sfx;
    hooks.load_sfx_payload.ctx = f;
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
    CHECK(flushed == PcmBuffer_frames(&buf), "flush frames");
    PcmBuffer_free(&buf);
    MemorySink_clear(sink);
    return sum;
}

static void test_gate_and_limiter(void) {
    int music, other, animal, id;
    /* Truth table x music flag (music must not gate SFX). */
    for (music = 0; music < 2; ++music)
        for (other = 0; other < 2; ++other)
            for (animal = 0; animal < 2; ++animal) {
                Fixture f;
                MemorySink sink;
                SoundMain sm;
                SoundMainConfig cfg;
                SoundMainConfig_init(&cfg);
                cfg.music_on = music != 0;
                cfg.other_sound_on = other != 0;
                cfg.animal_sound_on = animal != 0;
                fixture_init(&f, &sink, &sm, &cfg);
                for (id = 9999; id <= 10011; ++id) {
                    bool want = sound_sfx_gate_allows(id, other != 0,
                                                      animal != 0);
                    bool got;
                    SfxRateLimiter_reset(&sm.limiter);
                    got = SoundMain_play_sfx_id(&sm, id, 0);
                    CHECK(got == want,
                          "gate music=%d other=%d animal=%d id=%d "
                          "got %d want %d",
                          music, other, animal, id, got, want);
                }
                SoundMain_flush(&sm);
                SoundMain_free(&sm);
                MemorySink_free(&sink);
            }
    /* Limiter saturation: exact play counts over a flood. */
    {
        SfxRateLimiter limiter;
        int plays[16];
        int nplays = 0, i;
        static const int want[] = {1, 2, 16, 128, 256, 1024, 2048};
        SfxRateLimiter_init(&limiter);
        for (i = 1; i <= 3000; ++i)
            if (SfxRateLimiter_should_play(&limiter, 10001) &&
                nplays < 16)
                plays[nplays++] = i;
        CHECK(nplays == 7, "limiter plays %d in 3000", nplays);
        for (i = 0; i < nplays && i < 7; ++i)
            CHECK(plays[i] == want[i], "limiter play %d at %d want %d",
                  i, plays[i], want[i]);
        CHECK(SfxRateLimiter_count_for(&limiter, 10001) == 3000,
              "limiter count");
        /* Independent per id; non-animal ids never gated. */
        CHECK(SfxRateLimiter_should_play(&limiter, 10002), "limiter id2");
        for (i = 0; i < 10000; ++i)
            CHECK(SfxRateLimiter_should_play(&limiter, 10000),
                  "limiter ungated");
        CHECK(SfxRateLimiter_count_for(&limiter, 10000) == 0,
              "limiter ungated not counted");
        SfxRateLimiter_reset(&limiter);
        CHECK(SfxRateLimiter_should_play(&limiter, 10001),
              "limiter reset plays");
        /* Counter at INT_MAX wraps instead of overflowing (hunt 5). */
        {
            SfxCountEntry entry;
            entry.id = 10004;
            entry.count = INT_MAX;
            SL_VEC_PUSH(limiter.counts_, entry);
            CHECK(SfxRateLimiter_should_play(&limiter, 10004),
                  "limiter INT_MAX wrap plays");
            CHECK(SfxRateLimiter_count_for(&limiter, 10004) == 1024,
                  "limiter wrap count %d",
                  SfxRateLimiter_count_for(&limiter, 10004));
        }
        SfxRateLimiter_free(&limiter);
    }
    /* sfx_rate_for_id jitter extremes (QRand stays unplumbed in the
     * port; this only pins the arithmetic guard). */
    CHECK(sfx_rate_for_id(10000, true, 0) == 0x1000, "rate base");
    CHECK(sfx_rate_for_id(10000, true, INT_MAX) == 192000,
          "rate qrand max clamps");
    CHECK(sfx_rate_for_id(10000, true, INT_MIN) == -1,
          "rate qrand min fallback sign");
    CHECK(sfx_rate_for_id(10005, true, INT_MAX) == 0, "rate 10005");
    CHECK(sfx_rate_for_id(9999, true, 0) == 0, "rate unknown");
}

static void test_sound_main_flow(void) {
    Fixture f;
    MemorySink sink;
    SoundMain sm;
    SoundMainConfig cfg;
    size_t frames = 0;
    uint64_t sum_a, sum_b;
    int i;
    SoundMainConfig_init(&cfg);
    cfg.music_on = true;
    cfg.animal_sound_on = true;
    fixture_init(&f, &sink, &sm, &cfg);

    /* Cycle: exact skip-5/wrap sequence over 3 wraps. */
    {
        static const int want[8] = {0, 1, 2, 3, 4, 6, 7, 8};
        for (i = 0; i < 24; ++i) {
            CHECK(SoundMain_cycle_next_song(&sm), "cycle %d starts", i);
            CHECK(sm.stats.current_song == want[i % 8],
                  "cycle %d song %d want %d", i, sm.stats.current_song,
                  want[i % 8]);
            SoundMain_flush(&sm);
            MemorySink_clear(&sink);
        }
    }
    /* Cycle with music off: dropped but still advances (the
     * original handler increments, _SZ_BeginSong gates). */
    sm.config.music_on = false;
    {
        int before = sm.cycle_code;
        CHECK(!SoundMain_cycle_next_song(&sm), "cycle music off drops");
        CHECK(sm.cycle_code != before, "cycle music off advances");
    }
    sm.config.music_on = true;
    /* Corrupted cycle state normalises to base (hunt 5). */
    {
        static const int bad[] = {INT_MAX, INT_MIN, 0, -5,
                                  SOUND_SZ_CODE_BASE + 5,
                                  SOUND_SZ_CODE_BASE + 100};
        size_t k;
        for (k = 0; k < sizeof bad / sizeof bad[0]; ++k) {
            sm.cycle_code = bad[k];
            CHECK(SoundMain_cycle_next_song(&sm),
                  "cycle corrupted %d recovers", bad[k]);
            CHECK(sm.stats.current_song == 0,
                  "cycle corrupted %d -> song 0", bad[k]);
            CHECK(sm.cycle_code == SOUND_SZ_CODE_BASE + 1,
                  "cycle corrupted %d next code", bad[k]);
            SoundMain_flush(&sm);
            MemorySink_clear(&sink);
        }
    }
    /* Begin/end nesting + dead volume at extremes. */
    CHECK(SoundMain_begin_song_index(&sm, SOUND_SONG_WARN, INT_MIN),
          "begin vol INT_MIN");
    sum_a = flush_checksum(&sm, &sink, &frames);
    CHECK(frames > 0, "begin frames");
    CHECK(SoundMain_begin_song_index(&sm, SOUND_SONG_WARN, INT_MAX),
          "begin vol INT_MAX (dead arg)");
    sum_b = flush_checksum(&sm, &sink, NULL);
    CHECK(sum_a == sum_b, "volume arg is dead at extremes");
    CHECK(sm.stats.last_song_volume == INT_MAX, "volume recorded");
    SoundMain_end_song(&sm);
    SoundMain_end_song(&sm); /* nested end: idempotent, counted */
    CHECK(sm.stats.current_song == -1, "end clears current");
    CHECK(SoundPlayer_queued_frames(&sm.player) == 0, "end drains");
    CHECK(SoundMain_begin_title_song(&sm), "begin after ends");
    CHECK(sm.stats.current_song == SOUND_SONG_TITLE, "title current");
    SoundMain_flush(&sm);
    MemorySink_clear(&sink);
    /* Missing / out-of-range / raw-code extremes drop cleanly. */
    CHECK(!SoundMain_begin_song_index(&sm, 5, 63), "song 5 missing");
    CHECK(!SoundMain_begin_song_index(&sm, -1, 63), "song -1");
    CHECK(!SoundMain_begin_song_index(&sm, 9, 63), "song 9");
    CHECK(!SoundMain_begin_song_sz(&sm, INT_MIN, 63), "sz INT_MIN");
    CHECK(!SoundMain_begin_song_sz(&sm, INT_MAX, 63), "sz INT_MAX");
    CHECK(!SoundMain_begin_song_sz(&sm, 0, 63), "sz 0 below base");
    CHECK(sound_song_index_for_sz_code(INT_MIN) == INT_MIN,
          "sz index saturates");
    CHECK(sound_song_index_for_daily_code(INT_MIN) == -1,
          "daily INT_MIN");
    CHECK(sound_song_index_for_daily_code(INT_MAX) == -1,
          "daily INT_MAX");
    CHECK(!SoundMain_daily_begin_song(&sm, INT_MIN), "daily begin min");
    CHECK(!SoundMain_daily_play_sound(&sm, INT_MAX, 0), "daily sfx max");
    /* Hook failure drops. */
    f.fail_song = true;
    CHECK(!SoundMain_begin_title_song(&sm), "hook fail song");
    f.fail_song = false;
    f.fail_sfx = true;
    SfxRateLimiter_reset(&sm.limiter);
    CHECK(!SoundMain_play_sfx_id(&sm, 10001, 0), "hook fail sfx");
    f.fail_sfx = false;
    f.sfx_type = 99;
    CHECK(!SoundMain_play_sfx_id(&sm, 10000, 0), "sfx bad payload type");
    f.sfx_type = 51; /* DPCM bytes as snd: decode error or ok, no crash */
    (void)SoundMain_play_sfx_id(&sm, 10000, 0);
    f.sfx_type = 5;
    SoundMain_flush(&sm);
    MemorySink_clear(&sink);
    /* Directly-assigned absurd master gain clamps at use (hunt 5). */
    sm.config.master_gain_q8 = 512;
    CHECK(SoundMain_begin_title_song(&sm), "gain 512 begin");
    sum_a = flush_checksum(&sm, &sink, NULL);
    sm.config.master_gain_q8 = INT_MAX;
    CHECK(SoundMain_begin_title_song(&sm), "gain INT_MAX begin");
    sum_b = flush_checksum(&sm, &sink, NULL);
    CHECK(sum_a == sum_b, "gain INT_MAX == gain 512");
    sm.config.master_gain_q8 = INT_MIN;
    CHECK(SoundMain_begin_title_song(&sm), "gain INT_MIN begin");
    sum_b = flush_checksum(&sm, &sink, &frames);
    CHECK(frames > 0, "gain INT_MIN still queues (silence)");
    sm.config.master_gain_q8 = 256;
    /* SFX scale path with absurd gain. */
    sm.config.master_gain_q8 = INT_MAX;
    CHECK(SoundMain_play_sfx_id(&sm, 10000, INT_MAX),
          "sfx gain/qrand extremes play");
    SoundMain_flush(&sm);
    MemorySink_clear(&sink);
    sm.config.master_gain_q8 = 256;
    /* Toggles: driver/capability refusal, option-key quirk. */
    CHECK(SoundMain_toggle_animal_sound(&sm, false, true) == -1,
          "toggle no driver refused");
    CHECK(SoundMain_toggle_animal_sound(&sm, true, false) == -1,
          "toggle no pcm refused");
    CHECK(sm.config.animal_sound_on, "refused toggle keeps flag");
    CHECK(SoundMain_toggle_music(&sm, true, true, false) == 0,
          "music off toggle");
    CHECK(sm.stats.current_song == -1, "music off ends song");
    CHECK(SoundMain_toggle_music(&sm, true, true, false) == 1,
          "music on, no option key");
    CHECK(sm.stats.current_song == -1,
          "music on without option key: no title (quirk)");
    CHECK(SoundMain_toggle_music(&sm, true, true, true) == 0,
          "music off again");
    CHECK(SoundMain_toggle_music(&sm, true, true, true) == 1,
          "music on with option key");
    CHECK(sm.stats.current_song == SOUND_SONG_TITLE,
          "option key restarts title");
    SoundMain_flush(&sm);
    MemorySink_clear(&sink);
    /* Deactivate/activate nesting. */
    SoundMain_deactivate(&sm);
    CHECK(!sm.config.music_on && !sm.config.animal_sound_on &&
              !sm.config.other_sound_on,
          "deactivate zeroes flags");
    SoundMain_deactivate(&sm); /* second must not overwrite saved */
    SoundMain_activate(&sm);
    CHECK(sm.config.music_on && sm.config.animal_sound_on,
          "activate restores saved flags");
    SoundMain_activate(&sm); /* no-op */
    CHECK(sm.config.music_on, "double activate no-op");
    /* Tutorial setup/completion. */
    SoundMain_tutorial_setup(&sm, false);
    CHECK(!sm.config.animal_sound_on && !sm.config.other_sound_on,
          "tutorial setup no-pcm forces off");
    SoundMain_tutorial_setup(&sm, true);
    CHECK(sm.config.animal_sound_on && sm.config.other_sound_on,
          "tutorial setup pcm forces on");
    CHECK(!SoundMain_tutorial_completed(&sm),
          "tutorial completion silent");
    SoundMain_free(&sm);
    MemorySink_free(&sink);
}

/* ---- config ------------------------------------------------------ */
static void test_config(void) {
    SoundMainConfig cfg;
    /* Well-formed disc text. */
    SoundMainConfig_init(&cfg);
    CHECK(sound_main_config_parse_cfg(
              &cfg, "Display Mode: ?\nSound Mode: 1\n"),
          "cfg disc text");
    CHECK(cfg.sound_mode == 1 && cfg.sound_mode_present, "cfg mode 1");
    /* Malformed values must not become 0 (hunt 5). */
    {
        static const char *bad[] = {
            "Sound Mode:   x\n",   "Sound Mode:\n",
            "Sound Mode\nDisplay: 0\n", "Sound ModeXYZ: 0\n",
            "Sound Mode 0\n",      "Sound Mode: + x\n",
            "Sound Mode: \v\n0\n", "Display Mode: 0\n",
            "",                    "Sound Mode",
        };
        size_t i;
        for (i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
            SoundMainConfig_init(&cfg);
            CHECK(!sound_main_config_parse_cfg(&cfg, bad[i]),
                  "cfg malformed %zu rejected", i);
            CHECK(cfg.sound_mode == 1 && !cfg.sound_mode_present,
                  "cfg malformed %zu unchanged", i);
        }
    }
    /* Values: signs, huge (clamped, not wrapped), trailing junk. */
    SoundMainConfig_init(&cfg);
    CHECK(sound_main_config_parse_cfg(&cfg, "sound mode:0\r\n"),
          "cfg case-insensitive 0");
    CHECK(cfg.sound_mode == 0, "cfg mode 0");
    CHECK(sound_main_config_parse_cfg(
              &cfg, "Sound Mode: 99999999999999999999999\n"),
          "cfg huge parses");
    CHECK(cfg.sound_mode == INT_MAX, "cfg huge clamps INT_MAX %d",
          cfg.sound_mode);
    CHECK(sound_main_config_parse_cfg(
              &cfg, "Sound Mode: -99999999999999999999999\n"),
          "cfg huge negative parses");
    CHECK(cfg.sound_mode == INT_MIN, "cfg huge negative clamps");
    CHECK(!sound_main_config_parse_cfg(NULL, "Sound Mode: 0\n"),
          "cfg NULL self");
    CHECK(!sound_main_config_parse_cfg(&cfg, NULL), "cfg NULL text");
    /* Profile malformed values / sections. */
    {
        static const char *bad[] = {
            "[SimLife]\nmusic=   x\n",
            "[SimLife]\nmusic\n=1\n",
            "[SimLife]\nmusicfoo=1\n",
            "[SimLife]junk\nmusic=1\n",
            "[Other]\nmusic=1\n",
            "music=1\n",
            "[SimLife]\nmusic=\v\n1\n",
            "[SimLife\nmusic=1\n",
        };
        size_t i;
        for (i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
            SoundMainConfig_init(&cfg);
            CHECK(sound_main_config_parse_profile(&cfg, bad[i]) == 0,
                  "profile malformed %zu applies 0", i);
            CHECK(!cfg.music_on, "profile malformed %zu unchanged", i);
        }
    }
    SoundMainConfig_init(&cfg);
    CHECK(sound_main_config_parse_profile(
              &cfg, "[SimLife] ; comment\nmusic = -5\n"
                    "animalsound=99999999999999999999\nothersound=0\n"
                    "[Other]\nmusic=0\n") == 3,
          "profile values apply");
    CHECK(cfg.music_on && cfg.animal_sound_on && !cfg.other_sound_on,
          "profile values");
    CHECK(sound_main_config_parse_profile(NULL, "[SimLife]\n") == 0,
          "profile NULL self");
    {
        SlString text = sound_main_config_profile_text(NULL);
        CHECK(sl_string_empty(&text), "profile text NULL empty");
        sl_string_free(&text);
        text = sound_main_config_profile_text(&cfg);
        {
            SoundMainConfig cfg2;
            SoundMainConfig_init(&cfg2);
            CHECK(sound_main_config_parse_profile(
                      &cfg2, sl_string_cstr(&text)) == 3,
                  "profile roundtrip");
            CHECK(cfg2.music_on == cfg.music_on &&
                      cfg2.animal_sound_on == cfg.animal_sound_on &&
                      cfg2.other_sound_on == cfg.other_sound_on,
                  "profile roundtrip values");
        }
        sl_string_free(&text);
    }
    /* Floods: linear-time parsers (quadratic pre-fix).  Completion
     * under the test timeout is the assertion; counts pin results. */
    {
        SlBytes text;
        int i;
        sl_bytes_init(&text);
        for (i = 0; i < 50000; ++i)
            sl_bytes_append(&text, "Sound Mode\n", 11);
        sl_bytes_push(&text, 0);
        SoundMainConfig_init(&cfg);
        CHECK(!sound_main_config_parse_cfg(&cfg, (const char *)text.data),
              "cfg flood no colon");
        sl_bytes_free(&text);
        sl_bytes_init(&text);
        sl_bytes_append(&text, "[SimLife]\n", 10);
        for (i = 0; i < 200000; ++i) sl_bytes_push(&text, '\n');
        sl_bytes_append(&text, "music=1\n", 9);
        sl_bytes_push(&text, 0);
        SoundMainConfig_init(&cfg);
        CHECK(sound_main_config_parse_profile(
                  &cfg, (const char *)text.data) == 1 &&
                  cfg.music_on,
              "profile blank-line flood");
        sl_bytes_free(&text);
        printf("config floods done\n");
    }
}

/* ---- player / convert / wav / voice notes ------------------------ */
typedef struct {
    PcmSink sink;
    int rate, channels;
    bool fail_writes;
    size_t frames;
} FakeSink;
static int fake_rate(PcmSink *s) { return ((FakeSink *)s->impl)->rate; }
static int fake_channels(PcmSink *s) {
    return ((FakeSink *)s->impl)->channels;
}
static bool fake_write(PcmSink *s, PcmFrameSpan frames) {
    FakeSink *f = (FakeSink *)s->impl;
    if (f->fail_writes) return false;
    f->frames += f->channels > 0 ? frames.size / (size_t)f->channels : 0;
    return true;
}
static void fake_destroy(PcmSink *s) { (void)s; }
static const PcmSinkVTable kFakeVTable = {fake_rate, fake_channels,
                                          fake_write, fake_destroy};
static void fake_sink_init(FakeSink *f, int rate, int channels) {
    memset(f, 0, sizeof *f);
    f->sink.vtable = &kFakeVTable;
    f->sink.impl = f;
    f->rate = rate;
    f->channels = channels;
}
static PcmBuffer make_pcm(int rate, int channels, size_t frames, int amp) {
    PcmBuffer b;
    size_t i;
    PcmBuffer_init(&b);
    b.sample_rate = rate;
    b.channels = channels;
    SL_VEC_RESIZE(b.samples, frames * (size_t)channels);
    for (i = 0; i < b.samples.size; ++i)
        b.samples.data[i] = (int16_t)(amp ? amp : (int)(i % 2000) - 1000);
    return b;
}

static void test_player(void) {
    /* Remainder exactness: 1000 x 1 ms at 22050 Hz = 22050 frames. */
    {
        MemorySink sink;
        SoundPlayer player;
        PcmBuffer b = make_pcm(22050, 1, 44100, 0);
        size_t total = 0;
        int i;
        MemorySink_init(&sink, 22050, 1);
        SoundPlayer_init(&player, MemorySink_as_sink(&sink));
        CHECK(SoundPlayer_enqueue(&player, &b, SoundPlayMode_Queue),
              "player enqueue");
        for (i = 0; i < 1000; ++i)
            total += SoundPlayer_advance_time_ms(&player, 1);
        CHECK(total == 22050, "advance remainder total %zu", total);
        CHECK(SoundPlayer_queued_frames(&player) == 22050,
              "advance queued left");
        /* Huge delta saturates and drains (hunt 5). */
        CHECK(SoundPlayer_advance_time_ms(&player, UINT64_MAX) == 22050,
              "advance UINT64_MAX drains");
        CHECK(!SoundPlayer_playing(&player), "advance drained stops");
        CHECK(SoundPlayer_advance_time_ms(&player, UINT64_MAX) == 0,
              "advance idle huge");
        PcmBuffer_free(&b);
        SoundPlayer_free(&player);
        MemorySink_free(&sink);
    }
    /* Replace vs Queue, stop, failing sink flush terminates. */
    {
        FakeSink fake;
        SoundPlayer player;
        PcmBuffer a = make_pcm(8000, 1, 8000, 100);
        PcmBuffer b = make_pcm(8000, 1, 4000, 200);
        fake_sink_init(&fake, 8000, 1);
        SoundPlayer_init(&player, &fake.sink);
        CHECK(SoundPlayer_enqueue(&player, &a, SoundPlayMode_Queue),
              "queue a");
        CHECK(SoundPlayer_enqueue(&player, &b, SoundPlayMode_Queue),
              "queue b");
        CHECK(SoundPlayer_queued_frames(&player) == 12000, "queue sum");
        CHECK(SoundPlayer_enqueue(&player, &b, SoundPlayMode_Replace),
              "replace");
        CHECK(SoundPlayer_queued_frames(&player) == 4000,
              "replace clears");
        fake.fail_writes = true;
        CHECK(SoundPlayer_flush(&player) == 0,
              "flush failing sink terminates");
        CHECK(SoundPlayer_queued_frames(&player) == 4000,
              "flush failure keeps queue");
        fake.fail_writes = false;
        CHECK(SoundPlayer_flush(&player) == 4000, "flush recovers");
        SoundPlayer_stop(&player);
        CHECK(!SoundPlayer_playing(&player), "stop");
        PcmBuffer_free(&a);
        PcmBuffer_free(&b);
        SoundPlayer_free(&player);
    }
    /* NULL / absurd-format sinks drop instead of crashing. */
    {
        SoundPlayer player;
        PcmBuffer b = make_pcm(8000, 1, 800, 100);
        SoundPlayer_init(&player, NULL);
        CHECK(!SoundPlayer_enqueue(&player, &b, SoundPlayMode_Queue),
              "enqueue NULL sink");
        CHECK(SoundPlayer_flush(&player) == 0, "flush NULL sink");
        SoundPlayer_free(&player);
        {
            static const int formats[][2] = {
                {0, 1}, {-1, 1}, {INT_MAX, 1}, {8000, 0},
                {8000, -1}, {8000, INT_MAX}, {192001, 2}, {8000, 9},
            };
            size_t i;
            for (i = 0; i < sizeof formats / sizeof formats[0]; ++i) {
                FakeSink fake;
                fake_sink_init(&fake, formats[i][0], formats[i][1]);
                SoundPlayer_init(&player, &fake.sink);
                CHECK(!SoundPlayer_enqueue(&player, &b,
                                           SoundPlayMode_Queue),
                      "enqueue absurd sink %d/%d", formats[i][0],
                      formats[i][1]);
                SoundPlayer_free(&player);
            }
        }
        PcmBuffer_free(&b);
    }
    /* Queue-cap flood: excess drops, queued stays bounded. */
    {
        MemorySink sink;
        SoundPlayer player;
        PcmBuffer b = make_pcm(22050, 1, 1u << 20, 10);
        int accepted = 0, i;
        MemorySink_init(&sink, 22050, 1);
        SoundPlayer_init(&player, MemorySink_as_sink(&sink));
        for (i = 0; i < 64; ++i) {
            if (!SoundPlayer_enqueue(&player, &b, SoundPlayMode_Queue))
                break;
            ++accepted;
        }
        printf("queue flood accepted=%d queued=%zu\n", accepted,
               SoundPlayer_queued_frames(&player));
        CHECK(accepted == 16, "queue cap accepted %d want 16", accepted);
        CHECK(SoundPlayer_queued_frames(&player) ==
                  (size_t)16 * 1024 * 1024,
              "queue cap bound");
        SoundPlayer_stop(&player);
        CHECK(SoundPlayer_enqueue(&player, &b, SoundPlayMode_Queue),
              "queue after stop accepts");
        PcmBuffer_free(&b);
        SoundPlayer_free(&player);
        MemorySink_free(&sink);
    }
    /* Enqueue SFX id path extremes. */
    {
        MemorySink sink;
        SoundPlayer player;
        MemorySink_init(&sink, 22050, 1);
        SoundPlayer_init(&player, MemorySink_as_sink(&sink));
        CHECK(SoundPlayer_enqueue_sfx_id(
                  &player, 10000, 5,
                  sound_byte_span(kDpcmBytes, sizeof kDpcmBytes), true,
                  INT_MAX, NULL, SoundPlayMode_Queue),
              "enqueue sfx qrand INT_MAX");
        CHECK(SoundPlayer_enqueue_sfx_id(
                  &player, 10002, 5,
                  sound_byte_span(kDpcmBytes, sizeof kDpcmBytes), false,
                  INT_MIN, NULL, SoundPlayMode_Queue),
              "enqueue sfx qrand INT_MIN");
        CHECK(!SoundPlayer_enqueue_sfx_id(
                  &player, 10005, 5,
                  sound_byte_span(kDpcmBytes, sizeof kDpcmBytes), true, 0,
                  NULL, SoundPlayMode_Queue),
              "enqueue sfx 10005 unreachable");
        CHECK(SoundPlayer_flush(&player) > 0, "enqueue sfx flush");
        SoundPlayer_free(&player);
        MemorySink_free(&sink);
    }
}

static void test_convert_wav_voice(void) {
    /* convert_pcm exactness + extremes. */
    {
        PcmBuffer in = make_pcm(8000, 1, 8000, 0);
        PcmBuffer same = convert_pcm(&in, 8000, 1);
        PcmBuffer up = convert_pcm(&in, 22050, 2);
        PcmBuffer down = convert_pcm(&in, 1000, 1);
        CHECK(PcmBuffer_frames(&same) == 8000 &&
                  pcm_checksum_fnv1a64(&same) ==
                      pcm_checksum_fnv1a64(&in),
              "convert identity");
        CHECK(PcmBuffer_frames(&up) == 22050, "convert up frames %zu",
              PcmBuffer_frames(&up));
        CHECK(PcmBuffer_frames(&down) == 1000, "convert down frames");
        PcmBuffer_free(&same);
        PcmBuffer_free(&up);
        PcmBuffer_free(&down);
        {
            static const int bad[][2] = {
                {0, 1}, {-8000, 1}, {INT_MAX, 1}, {8000, 0},
                {8000, -1}, {8000, INT_MAX}, {192001, 1}, {8000, 9},
            };
            size_t i;
            for (i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
                PcmBuffer out = convert_pcm(&in, bad[i][0], bad[i][1]);
                CHECK(PcmBuffer_frames(&out) == 0,
                      "convert absurd %d/%d empty", bad[i][0], bad[i][1]);
                PcmBuffer_free(&out);
            }
        }
        /* Stereo extremes to mono: no overflow, clamped. */
        {
            PcmBuffer st;
            PcmBuffer mono;
            PcmBuffer_init(&st);
            st.sample_rate = 8000;
            st.channels = 2;
            SL_VEC_PUSH(st.samples, (int16_t)32767);
            SL_VEC_PUSH(st.samples, (int16_t)32767);
            SL_VEC_PUSH(st.samples, (int16_t)-32768);
            SL_VEC_PUSH(st.samples, (int16_t)-32768);
            mono = convert_pcm(&st, 8000, 1);
            CHECK(PcmBuffer_frames(&mono) == 2 &&
                      mono.samples.data[0] == 32767 &&
                      mono.samples.data[1] == -32768,
                  "convert stereo extremes");
            PcmBuffer_free(&st);
            PcmBuffer_free(&mono);
        }
        PcmBuffer_free(&in);
    }
    /* WAV serialisation extremes. */
    {
        PcmBuffer b = make_pcm(22050, 1, 100, 500);
        SlBytes wav = wav_bytes_pcm16(&b);
        CHECK(wav.size == 44 + 200, "wav size %zu", wav.size);
        CHECK(memcmp(wav.data, "RIFF", 4) == 0 &&
                  memcmp(wav.data + 8, "WAVE", 4) == 0,
              "wav header");
        sl_bytes_free(&wav);
        b.sample_rate = INT_MAX;
        wav = wav_bytes_pcm16(&b);
        CHECK(wav.size == 0, "wav rate INT_MAX rejected");
        sl_bytes_free(&wav);
        b.sample_rate = 22050;
        b.channels = INT_MAX;
        wav = wav_bytes_pcm16(&b);
        CHECK(wav.size == 0, "wav channels INT_MAX rejected");
        sl_bytes_free(&wav);
        PcmBuffer_free(&b);
        {
            uint8_t u8[4] = {0, 128, 255, 64};
            SlBytes w = wav_bytes_u8(sound_byte_span(u8, 4), INT_MAX, 1);
            CHECK(w.size == 0, "wav u8 rate INT_MAX rejected");
            sl_bytes_free(&w);
            w = wav_bytes_u8(sound_byte_span(u8, 4), 8000, 1);
            CHECK(w.size == 44 + 4, "wav u8 size");
            sl_bytes_free(&w);
        }
        /* WavFileSink absurd format: no file, write fails. */
        {
            WavFileSink sink;
            int16_t s[2] = {1, 2};
            PcmFrameSpan span;
            span.data = s;
            span.size = 2;
            WavFileSink_init(&sink, "session19_audio_tmp.wav", 22050,
                             INT_MAX);
            CHECK(!WavFileSink_ok(&sink), "wav sink absurd not ok");
            CHECK(!WavFileSink_write(&sink, span),
                  "wav sink absurd write fails");
            WavFileSink_free(&sink);
            remove("session19_audio_tmp.wav");
        }
    }
    /* Voice notes extremes (cdots hang / negative length abort). */
    {
        static const VoiceNoteSpec cases[] = {
            {1, 69, 8, 0},        {1, 69, 8, INT_MAX},
            {1, 69, -8, 0},       {1, 69, INT_MAX, 0},
            {1, 0, 8, 1},         {1, 127, 8, -3},
            {1, -5, 8, 0},        {1, 69, 0, 0},
        };
        size_t i;
        for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
            VoiceNoteSpecSpan span;
            PcmBuffer p;
            span.data = &cases[i];
            span.size = 1;
            p = voice_notes_to_pcm(span, 8000, 120);
            check_pcm_invariants(&p, "voice", (long)i);
            if (cases[i].length == INT_MAX)
                CHECK(PcmBuffer_frames(&p) == 0,
                      "voice huge length fails empty");
            if (cases[i].length < 0)
                CHECK(PcmBuffer_frames(&p) == 0, "voice negative length");
            if (cases[i].cdots == INT_MAX)
                CHECK(PcmBuffer_frames(&p) == 8000,
                      "voice cdots INT_MAX frames %zu",
                      PcmBuffer_frames(&p));
            PcmBuffer_free(&p);
        }
        {
            VoiceNoteSpec note = {1, 69, 8, 0};
            VoiceNoteSpecSpan span;
            PcmBuffer p;
            span.data = &note;
            span.size = 1;
            p = voice_notes_to_pcm(span, INT_MAX, 120);
            CHECK(PcmBuffer_frames(&p) == 0, "voice rate INT_MAX empty");
            PcmBuffer_free(&p);
            p = voice_notes_to_pcm(span, 8000, INT_MAX);
            CHECK(PcmBuffer_frames(&p) == 0, "voice tempo INT_MAX");
            PcmBuffer_free(&p);
            p = voice_notes_to_pcm(span, 8000, 0);
            CHECK(PcmBuffer_frames(&p) == 0, "voice tempo 0");
            PcmBuffer_free(&p);
        }
    }
}

int main(int argc, char **argv) {
    Rng rng;
    const char *long_env = getenv("SIMLIFE_AUDIO_LONG");
    const char *seed_env = getenv("SIMLIFE_AUDIO_SEED");
    int i;
    g_long = long_env && long_env[0] && strcmp(long_env, "0") != 0;
    rng.s = seed_env ? strtoull(seed_env, NULL, 10) : 19;
    if (!rng.s) rng.s = 19;
    for (i = 0; i < 16; ++i) kDpcmBytes[i] = (uint8_t)(i * 3 - 20);
    for (i = 16; i < (int)sizeof kDpcmBytes; ++i)
        kDpcmBytes[i] = (uint8_t)(i * 41);

    test_structured_smf();
    test_synthetic_mutations(&rng);
    test_synth_options();
    test_sfx_synthetic(&rng);
    test_gate_and_limiter();
    test_sound_main_flow();
    test_config();
    test_player();
    test_convert_wav_voice();
    if (argc > 1) {
        char dir[4096];
        if (resolve_simlife_dir(argv[1], dir, sizeof dir)) {
            test_disc_midis(dir, &rng);
            test_disc_sfx(dir, &rng);
        } else {
            printf("disc data not found under %s; skipped\n", argv[1]);
        }
    }
    printf("session19_audio_test: %d checks, %d failures "
           "(midi cases=%ld parse_ok=%ld, sfx decode cases=%ld, "
           "long=%d)\n",
           g_checks, g_failures, g_midi_cases, g_midi_parse_ok,
           g_sfx_cases, g_long);
    return g_failures == 0 ? 0 : 1;
}
