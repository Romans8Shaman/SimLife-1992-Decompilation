/* Deterministic GM-family MIDI synth; see synth.h for the evidence
 * limits (original timbre came from the Win16 MIDI mapper / SBPro
 * driver and is not recoverable; this is a labelled approximation
 * with exact timing and deterministic integer rendering). */
#include "synth.h"

/* ---- tables ------------------------------------------------------ */

/* Millihertz per MIDI pitch, A440 equal temperament, rounded. */
static const int kFreqMillihz[128] = {
    8176,8662,9177,9723,10301,10913,11562,12250,
    12978,13750,14568,15434,16352,17324,18354,19445,
    20602,21827,23125,24500,25957,27500,29135,30868,
    32703,34648,36708,38891,41203,43654,46249,48999,
    51913,55000,58270,61735,65406,69296,73416,77782,
    82407,87307,92499,97999,103826,110000,116541,123471,
    130813,138591,146832,155563,164814,174614,184997,195998,
    207652,220000,233082,246942,261626,277183,293665,311127,
    329628,349228,369994,391995,415305,440000,466164,493883,
    523251,554365,587330,622254,659255,698456,739989,783991,
    830609,880000,932328,987767,1046502,1108731,1174659,1244508,
    1318510,1396913,1479978,1567982,1661219,1760000,1864655,1975533,
    2093005,2217461,2349318,2489016,2637020,2793826,2959955,3135963,
    3322438,3520000,3729310,3951066,4186009,4434922,4698636,4978032,
    5274041,5587652,5919911,6271927,6644875,7040000,7458620,7902133,
    8372018,8869844,9397273,9956063,10548082,11175303,11839822,12543854};

/* 2^(k/12) in Q16 for k = -24..24 (pitch-bend integer semitones). */
static const int kSemitoneQ16[49] = {
    16384,17358,18390,19484,20643,21870,23170,24548,26008,27554,
    29193,30929,32768,34716,36781,38968,41285,43740,46341,49097,
    52016,55109,58386,61858,65536,69433,73562,77936,82570,87480,
    92682,98193,104032,110218,116772,123715,131072,138866,147123,
    155872,165140,174960,185364,196386,208064,220436,233544,247431,
    262144};
/* 2^(f/12) in Q16 for f = 0, 1/8, ..., 1 semitone (bend fraction). */
static const int kBendFracQ16[9] = {65536,66011,66489,66971,67456,
                                    67945,68438,68933,69433};

typedef struct {
    int attack_ms, decay_ms, sustain_q8, release_ms, filter_alpha_q8;
} FamilyParams;
/* Indexed by SynthFamily.  Percussive families sustain near zero
 * (piano/guitar/ethnic ring down while held); sustained families
 * (organ/strings/brass/reed/pipe) hold.  Approximation, not data. */
static const FamilyParams kFamily[SynthFamily_Count] = {
    {2, 1200, 12, 120, 180},   /* piano */
    {1, 800, 0, 80, 210},      /* chromatic percussion */
    {8, 50, 230, 80, 220},     /* organ */
    {2, 900, 20, 100, 170},    /* guitar */
    {5, 300, 170, 80, 120},    /* bass */
    {80, 200, 200, 180, 90},   /* strings */
    {60, 200, 210, 200, 100},  /* ensemble */
    {35, 150, 190, 120, 140},  /* brass */
    {25, 120, 210, 100, 160},  /* reed */
    {30, 100, 220, 120, 255},  /* pipe */
    {10, 150, 200, 100, 190},  /* synth lead */
    {150, 400, 190, 300, 80},  /* synth pad */
    {50, 600, 80, 300, 110},   /* synth fx */
    {2, 700, 10, 100, 180},    /* ethnic */
    {1, 400, 0, 60, 200},      /* percussive */
    {5, 500, 40, 200, 150},    /* sound fx */
    {1, 200, 0, 40, 255},      /* percussion (per-drum decay below) */
};
static const char *const kFamilyName[SynthFamily_Count] = {
    "piano", "chromatic-percussion", "organ", "guitar", "bass",
    "strings", "ensemble", "brass", "reed", "pipe", "synth-lead",
    "synth-pad", "synth-fx", "ethnic", "percussive", "sound-fx",
    "percussion"};

int synth_family_for_program(int program) {
    if (program < 0) program = 0;
    if (program > 127) program = 127;
    return program / 8;
}
const char *synth_family_name(int family) {
    if (family < 0 || family >= SynthFamily_Count) return "unknown";
    return kFamilyName[family];
}
int synth_note_frequency_millihz(int pitch) {
    if (pitch < 0) pitch = 0;
    if (pitch > 127) pitch = 127;
    return kFreqMillihz[pitch];
}
void SynthOptions_init(SynthOptions *self) {
    self->sample_rate = 22050;
    self->channels = 2;
    self->max_seconds = 0.0;
    self->tail_ms = 250;
    self->master_gain_q8 = 96; /* session 20: single arrangement */
    self->max_voices = 64;
    self->timbre_mode = SynthTimbre_Gm;
}
const char *synth_timbre_mode_name(int mode) {
    switch (mode) {
        case SynthTimbre_Fm: return "fm";
        case SynthTimbre_All: return "all";
        default: return "gm";
    }
}
void SynthResult_init(SynthResult *self) {
    memset(self, 0, sizeof *self);
    sl_string_init(&self->error);
    PcmBuffer_init(&self->pcm);
}
void SynthResult_free(SynthResult *self) {
    sl_string_free(&self->error);
    PcmBuffer_free(&self->pcm);
    SynthResult_init(self);
}

/* ---- tempo map: tick -> frame, integer only ---------------------- */

typedef struct {
    uint64_t tick;
    uint32_t usec; /* microseconds per quarter note */
    size_t seq;
    /* Prefix state at this entry's tick, before it applies:
     * exact cumulative frames (quotient + rem/denom) of all spans
     * before the tick.  Built by tempo_prefix_build (session-19 hunt 5). */
    uint64_t cum_frames;
    uint64_t cum_rem;
} TempoEntry;
typedef struct {
    TempoEntry *data;
    size_t size, cap;
} TempoVec;
static int tempo_cmp(const void *a, const void *b) {
    const TempoEntry *ta = (const TempoEntry *)a;
    const TempoEntry *tb = (const TempoEntry *)b;
    if (ta->tick != tb->tick) return ta->tick < tb->tick ? -1 : 1;
    if (ta->seq != tb->seq) return ta->seq < tb->seq ? -1 : 1;
    return 0;
}

/* Saturation cap for frame counts: far beyond any renderable song
 * (2^60 frames at 192 kHz is ~190,000 years), low enough that
 * frames * channels can never wrap size_t on 64-bit hosts. */
#define SYNTH_FRAME_SAT (UINT64_MAX / 16u)

/* Exact (a * b) / denom with remainder, quotient saturated at
 * SYNTH_FRAME_SAT.  Base-2^16 limbs keep every intermediate in
 * uint64 (denom = tpq * 1e6 < 2^35 here, so the division step
 * (rem << 16) | limb stays < 2^51); no __int128, so MSVC builds
 * the same code.  Session 17 hunt 1: the previous chunked loop
 * (1e5 ticks per iteration, called per event) took >30 s on a
 * 14 KB crafted SMF with maximum delta-times. */
static uint64_t mul_div_mod_sat(uint64_t a, uint64_t b, uint64_t denom,
                                uint64_t *rem_out) {
    uint64_t prod[8] = {0};
    uint64_t quot = 0, rem = 0;
    int i, j;
    for (i = 0; i < 4; ++i) {
        uint64_t carry = 0;
        for (j = 0; j < 4; ++j) {
            uint64_t cur = prod[i + j] +
                           ((a >> (16 * i)) & 0xffffu) *
                               ((b >> (16 * j)) & 0xffffu) +
                           carry;
            prod[i + j] = cur & 0xffffu;
            carry = cur >> 16;
        }
        prod[i + 4] += carry;
    }
    for (i = 7; i >= 0; --i) {
        uint64_t cur = (rem << 16) | prod[i];
        uint64_t q = cur / denom;
        rem = cur % denom;
        if (quot > (SYNTH_FRAME_SAT - q) / 65536u)
            quot = SYNTH_FRAME_SAT;
        else
            quot = quot * 65536u + q;
    }
    *rem_out = rem;
    return quot;
}

static uint64_t frame_add_sat(uint64_t a, uint64_t b) {
    return a >= SYNTH_FRAME_SAT - b ? SYNTH_FRAME_SAT : a + b;
}

/* One exact span: add delta_ticks at usec to (frames, rem/denom). */
static void tempo_span_add(uint64_t delta, uint32_t usec, int rate,
                           uint64_t denom, uint64_t *frames,
                           uint64_t *rem) {
    uint64_t span_rem, span_frames;
    if (delta == 0) return;
    span_frames = mul_div_mod_sat(delta, (uint64_t)usec * (uint64_t)rate,
                                  denom, &span_rem);
    *rem += span_rem;
    span_frames = frame_add_sat(span_frames, *rem / denom);
    *rem %= denom;
    *frames = frame_add_sat(*frames, span_frames);
}

/* Session 19 hunt 5: build the prefix state once, in O(tempos).
 * tick_to_frame used to re-walk the whole tempo map for every
 * merged event, so a crafted SMF with N tempo metas interleaved
 * with N notes cost O(N^2) span divisions (20k+20k events did not
 * finish in 10 s under ASan; 5k+5k took 8 s).  Semantics are the
 * pre-fix ones exactly: a tempo applies to the span after its
 * tick, same-tick tempos last-wins, tick-0 tempos apply from the
 * start, the exact remainder is carried across spans and the
 * final frame count rounds to nearest. */
static void tempo_prefix_build(TempoVec *tempos, int tpq, int rate) {
    const uint64_t denom = (uint64_t)tpq * 1000000u;
    uint64_t frames = 0, rem = 0, cur = 0;
    uint32_t usec = 500000; /* 120 BPM default */
    size_t i;
    for (i = 0; i < tempos->size; ++i) {
        TempoEntry *e = &tempos->data[i];
        if (e->tick > cur)
            tempo_span_add(e->tick - cur, usec, rate, denom, &frames,
                           &rem);
        e->cum_frames = frames;
        e->cum_rem = rem;
        cur = e->tick;
        usec = e->usec;
    }
}

/* frames = round(sum over spans of delta_ticks * usec * rate /
 * (ticks_per_quarter * 1e6)), remainder carried exactly across
 * spans; saturates at SYNTH_FRAME_SAT instead of wrapping.
 * Requires tempo_prefix_build first; O(log tempos) per query. */
static uint64_t tick_to_frame(const TempoVec *tempos, int tpq, int rate,
                              uint64_t tick) {
    const uint64_t denom = (uint64_t)tpq * 1000000u;
    uint64_t frames = 0, rem = 0, cur = 0;
    uint32_t usec = 500000;
    size_t lo = 0, hi = tempos->size;
    if (tick == 0) return 0;
    /* Last tempo strictly before the target (a tempo exactly at
     * the target does not affect the span before it).  That entry
     * is the last at its tick, so its usec is the one in effect
     * for the final span and its prefix state is the cumulative
     * exact frame count up to its tick. */
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (tempos->data[mid].tick < tick)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (lo > 0) {
        const TempoEntry *e = &tempos->data[lo - 1];
        frames = e->cum_frames;
        rem = e->cum_rem;
        cur = e->tick;
        usec = e->usec;
    }
    tempo_span_add(tick - cur, usec, rate, denom, &frames, &rem);
    if (rem * 2 >= denom) frames += 1; /* round to nearest */
    return frames;
}

/* ---- merged events ------------------------------------------------ */

typedef struct {
    uint64_t tick;
    uint64_t frame;
    size_t track, index;
    const MidiEvent *ev;
} MergedEvent;
typedef struct {
    MergedEvent *data;
    size_t size, cap;
} MergedVec;
static int merged_cmp(const void *a, const void *b) {
    const MergedEvent *ma = (const MergedEvent *)a;
    const MergedEvent *mb = (const MergedEvent *)b;
    if (ma->tick != mb->tick) return ma->tick < mb->tick ? -1 : 1;
    if (ma->track != mb->track) return ma->track < mb->track ? -1 : 1;
    if (ma->index != mb->index) return ma->index < mb->index ? -1 : 1;
    return 0;
}

/* ---- voices -------------------------------------------------------- */

enum { kEnvAttack, kEnvDecay, kEnvSustain, kEnvRelease };
typedef struct {
    bool active, releasing, pedal_held;
    int channel, pitch, program, family;
    uint32_t phase, phase2;      /* Q32 cycles */
    uint32_t base_step;          /* phase increment per frame */
    uint32_t noise;              /* xorshift32 state, never 0 */
    int32_t prev_noise;
    int32_t filter_state;
    int32_t env;                 /* 0..65536 */
    int env_stage;
    int32_t attack_inc, decay_inc, release_inc, sustain_level;
    int velocity_gain_q8;
    uint64_t start_frame;
    int drum_decay_frames;       /* percussion only */
    uint32_t mod_phase;          /* FM modulator phase (session 20) */
    int32_t mod_env;             /* FM index envelope 0..65536 */
    int32_t mod_decay_inc, mod_sustain;
    int32_t prev_wave;           /* FM feedback */
    uint32_t lfo_phase;          /* per-voice vibrato */
    int filter_alpha_q8;
} Voice;

typedef struct {
    int program, volume, expression, pan, modulation;
    int bend;          /* 0..16383, centre 8192 */
    int bend_range;    /* semitones, RPN 0, default 2 */
    int rpn_msb, rpn_lsb;
    bool sustain_pedal;
    int bend_factor_q16; /* cached from bend + range */
    int gain_q8;         /* cached volume*expression */
    int pan_l_q8, pan_r_q8;
    uint32_t lfo_phase;
} Channel;

static int bend_factor_q16(int bend, int range_semitones) {
    /* Semitones in Q8: (bend-8192)/8192 * range. */
    int semis_q8 = (bend - 8192) * range_semitones * 256 / 8192;
    int whole, frac_q8, idx, frac_rem;
    int64_t factor;
    if (semis_q8 < -24 * 256) semis_q8 = -24 * 256;
    if (semis_q8 > 24 * 256) semis_q8 = 24 * 256;
    whole = semis_q8 / 256;
    frac_q8 = semis_q8 - whole * 256;
    if (frac_q8 < 0) { /* floor, so frac is 0..255 */
        whole -= 1;
        frac_q8 += 256;
    }
    if (whole < -24) { whole = -24; frac_q8 = 0; }
    if (whole > 23) { whole = 23; frac_q8 = 255; }
    idx = frac_q8 / 32;       /* 1/8-semitone steps */
    frac_rem = frac_q8 % 32;
    factor = kBendFracQ16[idx] +
             (kBendFracQ16[idx + 1] - kBendFracQ16[idx]) * frac_rem / 32;
    factor = factor * kSemitoneQ16[whole + 24] / 65536;
    return (int)factor;
}
static void channel_refresh(Channel *ch) {
    ch->bend_factor_q16 = bend_factor_q16(ch->bend, ch->bend_range);
    ch->gain_q8 = ch->volume * ch->expression * 256 / (127 * 127);
    ch->pan_l_q8 = ch->pan <= 64 ? 256 : (127 - ch->pan) * 256 / 63;
    ch->pan_r_q8 = ch->pan >= 64 ? 256 : ch->pan * 256 / 64;
}

/* Triangle in Q15 from Q32 phase: -32768..32766. */
static int32_t wave_triangle(uint32_t phase) {
    uint32_t frac = phase >> 16; /* 0..65535 */
    return frac < 32768 ? (int32_t)(frac * 2) - 32768
                        : 98304 - (int32_t)(frac * 2);
}
/* Parabolic sine approximation from the triangle; error < ~2%. */
static int32_t wave_sine(uint32_t phase) {
    int32_t tri = wave_triangle(phase);
    int32_t a = tri < 0 ? -tri : tri;
    return tri * (65536 - a) / 32768;
}
static int32_t wave_saw(uint32_t phase) {
    return (int32_t)(phase >> 16) - 32768;
}
static int32_t wave_square(uint32_t phase) {
    return phase < 0x80000000u ? 24000 : -24000;
}
static int32_t noise_next(Voice *v) {
    uint32_t x = v->noise;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    v->noise = x ? x : 0x9e3779b9u;
    return (int32_t)(x >> 16) - 32768;
}

/* ---- per-program voice parameters (session 20) -------------------
 * Envelope/filter from the family table, waveform mix and FM
 * parameters per program.  Programs the disc songs actually use
 * (1, 32, 42, 43, 45, 48, 49, 50, 52, 56, 58, 63, 75, 99 -- see
 * notes/session20_timbre.md) have hand-set recipes; other
 * programs take their family recipe with a small deterministic
 * variation.  All values are synthesis parameters chosen to
 * approximate period GM wavetable / OPL FM voices; none are
 * recovered data.  Mix weights are Q8-ish relative levels. */
typedef struct {
    int attack_ms, decay_ms, sustain_q8, release_ms, filter_q8;
    int saw, square, sine, h2, h3, h4; /* GM harmonic mix */
    int detune;   /* detuned second oscillator level (saw/tri) */
    int noise;    /* breath/bow noise level */
    int vib;      /* delayed vibrato depth, 0..255 */
    int fm_ratio_q8;  /* modulator:carrier ratio, Q8 */
    int fm_index_q8;  /* peak FM index beta, Q8 (256 = 1.0) */
    int fm_sustain_q8;/* index sustain fraction of peak, Q8 */
    int fm_decay_ms;
    int fm_feedback;  /* 0..255 */
} ProgParams;

static ProgParams program_params(int program, int family) {
    const FamilyParams *fp = &kFamily[family];
    ProgParams pp;
    memset(&pp, 0, sizeof pp);
    pp.attack_ms = fp->attack_ms;
    pp.decay_ms = fp->decay_ms;
    pp.sustain_q8 = fp->sustain_q8;
    pp.release_ms = fp->release_ms;
    pp.filter_q8 = fp->filter_alpha_q8;
    pp.sine = 160;
    pp.fm_ratio_q8 = 256;
    pp.fm_index_q8 = 512;
    pp.fm_sustain_q8 = 64;
    pp.fm_decay_ms = 400;
    switch (family) {
        case SynthFamily_Piano:
            pp.sine = 200; pp.h2 = 90; pp.h3 = 40; pp.h4 = 16;
            pp.fm_ratio_q8 = 256; pp.fm_index_q8 = 640;
            pp.fm_sustain_q8 = 24; pp.fm_decay_ms = 900; break;
        case SynthFamily_ChromaticPercussion:
            pp.sine = 220; pp.h4 = 70;
            pp.fm_ratio_q8 = 1024; pp.fm_index_q8 = 512;
            pp.fm_sustain_q8 = 16; pp.fm_decay_ms = 500; break;
        case SynthFamily_Organ:
            pp.sine = 200; pp.h2 = 70; pp.h3 = 60; pp.square = 30;
            pp.fm_index_q8 = 256; pp.fm_sustain_q8 = 200;
            pp.fm_decay_ms = 100; break;
        case SynthFamily_Guitar:
            pp.saw = 120; pp.sine = 140; pp.h2 = 40;
            pp.fm_index_q8 = 640; pp.fm_sustain_q8 = 24;
            pp.fm_decay_ms = 600; break;
        case SynthFamily_Bass:
            pp.sine = 220; pp.h2 = 60; pp.saw = 40;
            pp.fm_index_q8 = 700; pp.fm_sustain_q8 = 90;
            pp.fm_decay_ms = 250; pp.fm_feedback = 90; break;
        case SynthFamily_Strings:
            pp.saw = 170; pp.detune = 150; pp.vib = 90;
            pp.fm_ratio_q8 = 512; pp.fm_index_q8 = 420;
            pp.fm_sustain_q8 = 170; pp.fm_decay_ms = 600; break;
        case SynthFamily_Ensemble:
            pp.saw = 150; pp.detune = 140; pp.sine = 70; pp.vib = 70;
            pp.fm_ratio_q8 = 512; pp.fm_index_q8 = 400;
            pp.fm_sustain_q8 = 180; pp.fm_decay_ms = 600; break;
        case SynthFamily_Brass:
            pp.saw = 190; pp.square = 60; pp.h2 = 40; pp.vib = 60;
            pp.fm_index_q8 = 900; pp.fm_sustain_q8 = 150;
            pp.fm_decay_ms = 300; pp.fm_feedback = 70; break;
        case SynthFamily_Reed:
            pp.square = 170; pp.sine = 90; pp.h3 = 50; pp.vib = 80;
            pp.fm_ratio_q8 = 768; pp.fm_index_q8 = 560;
            pp.fm_sustain_q8 = 170; pp.fm_decay_ms = 350; break;
        case SynthFamily_Pipe:
            pp.sine = 230; pp.h2 = 26; pp.noise = 22; pp.vib = 100;
            pp.fm_index_q8 = 300; pp.fm_sustain_q8 = 190;
            pp.fm_decay_ms = 250; break;
        case SynthFamily_SynthLead:
            pp.square = 150; pp.saw = 90; pp.vib = 80;
            pp.fm_index_q8 = 800; pp.fm_sustain_q8 = 160;
            pp.fm_decay_ms = 300; pp.fm_feedback = 60; break;
        case SynthFamily_SynthPad:
            pp.sine = 140; pp.detune = 120; pp.saw = 50;
            pp.fm_ratio_q8 = 512; pp.fm_index_q8 = 380;
            pp.fm_sustain_q8 = 190; pp.fm_decay_ms = 800; break;
        case SynthFamily_SynthFx:
            pp.sine = 180; pp.h3 = 60; pp.detune = 60;
            pp.fm_ratio_q8 = 384; pp.fm_index_q8 = 900;
            pp.fm_sustain_q8 = 120; pp.fm_decay_ms = 900; break;
        case SynthFamily_Ethnic:
            pp.sine = 190; pp.h2 = 70;
            pp.fm_ratio_q8 = 768; pp.fm_index_q8 = 600;
            pp.fm_sustain_q8 = 24; pp.fm_decay_ms = 500; break;
        case SynthFamily_Percussive:
            pp.sine = 200; pp.h3 = 90;
            pp.fm_ratio_q8 = 896; pp.fm_index_q8 = 700;
            pp.fm_sustain_q8 = 12; pp.fm_decay_ms = 350; break;
        default: /* sound fx */
            pp.noise = 120; pp.sine = 100;
            pp.fm_ratio_q8 = 640; pp.fm_index_q8 = 1000;
            pp.fm_sustain_q8 = 80; pp.fm_decay_ms = 600; break;
    }
    /* Hand-set recipes for the programs on the disc. */
    switch (program) {
        case 1: /* bright acoustic piano */
            pp.attack_ms = 2; pp.decay_ms = 1600; pp.sustain_q8 = 8;
            pp.filter_q8 = 210; pp.sine = 190; pp.h2 = 110;
            pp.h3 = 55; pp.h4 = 24; pp.noise = 14;
            pp.fm_index_q8 = 760; pp.fm_decay_ms = 1100; break;
        case 32: /* acoustic bass: round, fingered */
            pp.attack_ms = 6; pp.decay_ms = 420; pp.sustain_q8 = 150;
            pp.filter_q8 = 95; pp.sine = 235; pp.h2 = 52; pp.saw = 26;
            pp.noise = 10; pp.fm_index_q8 = 640; pp.fm_decay_ms = 300;
            break;
        case 42: /* cello */
            pp.attack_ms = 70; pp.decay_ms = 250; pp.sustain_q8 = 205;
            pp.release_ms = 160; pp.filter_q8 = 105; pp.saw = 185;
            pp.detune = 70; pp.sine = 55; pp.noise = 12; pp.vib = 120;
            pp.fm_index_q8 = 460; break;
        case 43: /* contrabass */
            pp.attack_ms = 55; pp.sustain_q8 = 200; pp.filter_q8 = 78;
            pp.saw = 150; pp.detune = 55; pp.sine = 90; pp.vib = 70;
            pp.fm_index_q8 = 400; break;
        case 45: /* pizzicato strings: plucked, fast decay */
            pp.attack_ms = 2; pp.decay_ms = 380; pp.sustain_q8 = 0;
            pp.release_ms = 70; pp.filter_q8 = 150; pp.sine = 180;
            pp.h2 = 85; pp.saw = 45; pp.detune = 0; pp.vib = 0;
            pp.fm_index_q8 = 720; pp.fm_sustain_q8 = 14;
            pp.fm_decay_ms = 320; break;
        case 48: /* string ensemble 1 */
            pp.attack_ms = 85; pp.sustain_q8 = 212; pp.release_ms = 220;
            pp.filter_q8 = 96; pp.saw = 165; pp.detune = 155;
            pp.sine = 45; pp.vib = 85; break;
        case 49: /* string ensemble 2: slower, softer */
            pp.attack_ms = 160; pp.sustain_q8 = 205; pp.release_ms = 280;
            pp.filter_q8 = 82; pp.saw = 150; pp.detune = 165;
            pp.sine = 65; pp.vib = 75; break;
        case 50: /* synth strings 1: brighter, chorus-y */
            pp.attack_ms = 60; pp.sustain_q8 = 210; pp.filter_q8 = 125;
            pp.saw = 175; pp.detune = 175; pp.square = 25; pp.vib = 55;
            break;
        case 52: /* choir aahs: formant-ish, breathy */
            pp.attack_ms = 120; pp.sustain_q8 = 208; pp.release_ms = 260;
            pp.filter_q8 = 88; pp.saw = 105; pp.detune = 120;
            pp.sine = 120; pp.h2 = 55; pp.noise = 16; pp.vib = 65;
            pp.fm_ratio_q8 = 512; pp.fm_index_q8 = 360; break;
        case 56: /* trumpet: bright attack settling */
            pp.attack_ms = 28; pp.decay_ms = 180; pp.sustain_q8 = 192;
            pp.release_ms = 110; pp.filter_q8 = 175; pp.saw = 205;
            pp.square = 45; pp.h2 = 55; pp.vib = 85;
            pp.fm_index_q8 = 1020; pp.fm_decay_ms = 260; break;
        case 58: /* tuba: dark, round */
            pp.attack_ms = 45; pp.sustain_q8 = 198; pp.filter_q8 = 82;
            pp.saw = 130; pp.sine = 130; pp.square = 30; pp.vib = 45;
            pp.fm_index_q8 = 620; break;
        case 63: /* synth brass 2 */
            pp.attack_ms = 40; pp.sustain_q8 = 200; pp.filter_q8 = 140;
            pp.saw = 180; pp.detune = 110; pp.square = 55; pp.vib = 50;
            pp.fm_index_q8 = 880; break;
        case 75: /* pan flute: breathy sine */
            pp.attack_ms = 45; pp.sustain_q8 = 205; pp.release_ms = 130;
            pp.filter_q8 = 200; pp.sine = 235; pp.h2 = 18;
            pp.noise = 42; pp.vib = 115;
            pp.fm_index_q8 = 340; pp.fm_sustain_q8 = 170; break;
        case 99: /* FX 4 (atmosphere): slow evolving pad */
            pp.attack_ms = 220; pp.decay_ms = 900; pp.sustain_q8 = 150;
            pp.release_ms = 420; pp.filter_q8 = 92; pp.sine = 170;
            pp.h3 = 75; pp.detune = 95; pp.vib = 40;
            pp.fm_ratio_q8 = 384; pp.fm_index_q8 = 980;
            pp.fm_decay_ms = 1400; break;
        default: break;
    }
    return pp;
}

/* GM wavetable-style voice: harmonic mix + detuned second
 * oscillator + breath/bow noise, normalised by total weight. */
static int32_t voice_wave_gm(Voice *v, const ProgParams *pp) {
    uint32_t p = v->phase;
    int64_t acc = 0;
    int total = pp->saw + pp->square + pp->sine + pp->h2 + pp->h3 +
                pp->h4 + pp->detune + pp->noise;
    if (pp->saw) acc += (int64_t)wave_saw(p) * pp->saw;
    if (pp->square) acc += (int64_t)wave_square(p) * pp->square;
    if (pp->sine) acc += (int64_t)wave_sine(p) * pp->sine;
    if (pp->h2) acc += (int64_t)wave_sine(p * 2u) * pp->h2;
    if (pp->h3) acc += (int64_t)wave_sine(p * 3u) * pp->h3;
    if (pp->h4) acc += (int64_t)wave_sine(p * 4u) * pp->h4;
    if (pp->detune) acc += (int64_t)wave_saw(v->phase2) * pp->detune;
    if (pp->noise) acc += (int64_t)noise_next(v) * pp->noise;
    if (total < 1) total = 1;
    /* Scale so a full mix peaks near the old family recipes. */
    return (int32_t)(acc * 256 / (total * 256));
}

/* OPL-style two-operator FM voice: sine carrier phase-modulated
 * by a sine modulator whose index follows its own decay envelope;
 * optional modulator feedback for brass/bass bite.  Integer only:
 * phase deviation in Q32 cycles = sin(mod) * beta / (2*pi). */
static int32_t voice_wave_fm(Voice *v, const ProgParams *pp) {
    int32_t beta_q8 = (int32_t)((int64_t)pp->fm_index_q8 * v->mod_env /
                                65536);
    int32_t mod_in = wave_sine(v->mod_phase);
    int64_t dev;
    int32_t out;
    if (pp->fm_feedback)
        mod_in += v->prev_wave * pp->fm_feedback / 512;
    dev = (int64_t)mod_in * beta_q8 * 683565275LL / (32768LL * 256);
    out = wave_sine(v->phase + (uint32_t)dev);
    /* A little detuned carrier for ensemble/choir width, as SB
     * drivers commonly paired FM voices. */
    if (pp->detune >= 100)
        out = (out * 3 + wave_sine(v->phase2 + (uint32_t)dev)) / 4;
    if (pp->noise >= 30) /* pan-flute breath through the FM voice */
        out = (out * 6 + noise_next(v)) / 7;
    v->prev_wave = out;
    return out;
}

/* GM drum recipes by note number [approximation].  env already
 * shapes the decay; this only picks tone/noise content. */
static int32_t drum_wave(Voice *v, uint64_t frame) {
    int note = v->pitch;
    int32_t noise = noise_next(v);
    int32_t hp = (noise - v->prev_noise) / 2; /* crude highpass */
    v->prev_noise = noise;
    if (note == 35 || note == 36) { /* kick: low sine + click */
        int32_t click = frame - v->start_frame < 64 ? noise / 3 : 0;
        return wave_sine(v->phase) * 3 / 4 + click;
    }
    if (note == 38 || note == 40) /* snare */
        return noise / 2 + wave_sine(v->phase) / 2;
    if (note == 42 || note == 44 || note == 46 || note == 49 ||
        note == 52 || note == 55 || note == 57) /* hats/cymbals */
        return hp;
    if (note == 51 || note == 53 || note == 59) /* ride/bell */
        return hp / 2 + wave_sine(v->phase * 3u) / 3;
    if (note == 39) /* clap */
        return noise * 2 / 3;
    if (note >= 41 && note <= 50) /* toms + side stick family */
        return wave_sine(v->phase) * 3 / 4 + noise / 6;
    return noise / 2 + wave_sine(v->phase) / 3;
}
static int drum_decay_ms(int note) {
    switch (note) {
        case 35: case 36: return 180;
        case 37: return 50;
        case 38: case 40: return 120;
        case 39: return 150;
        case 42: return 50;
        case 44: return 70;
        case 46: return 300;
        case 49: case 57: return 1200;
        case 51: case 59: return 800;
        case 52: return 900;
        case 53: return 600;
        case 55: return 400;
        default: return (note >= 41 && note <= 50) ? 250 : 150;
    }
}

static int32_t soft_clip(int64_t x, bool *clipped) {
    const int64_t thr = 26000, head = 6767;
    int64_t a = x < 0 ? -x : x;
    int64_t y;
    *clipped = a > 32767;
    if (a <= thr) return (int32_t)x;
    y = thr + (a - thr) * head / (head + (a - thr));
    return (int32_t)(x < 0 ? -y : y);
}

static SynthResult synth_fail(const char *msg) {
    SynthResult r;
    SynthResult_init(&r);
    sl_string_assign(&r.error, msg);
    return r;
}


/* Schroeder reverb (GM mode only; OPL FM had none, and a 1993 GM
 * module applied reverb by default).  Four feedback combs into
 * two series allpasses per channel, integer delay lines scaled
 * from the classic 44.1 kHz lengths.  Deterministic. */
typedef struct {
    int32_t *buf;
    size_t len, pos;
    int32_t feedback_q8; /* combs only */
    int32_t lp;          /* comb damping state */
} DelayLine;
typedef struct {
    DelayLine comb[2][4];
    DelayLine ap[2][2];
    bool ok;
} Reverb;
static bool delay_init(DelayLine *d, size_t len, int feedback_q8) {
    d->buf = (int32_t *)sl_calloc(len, sizeof *d->buf);
    d->len = len;
    d->pos = 0;
    d->feedback_q8 = feedback_q8;
    d->lp = 0;
    return d->buf != NULL;
}
static void reverb_init(Reverb *r, int sample_rate) {
    static const int kComb[4] = {1557, 1617, 1491, 1422};
    static const int kAp[2] = {225, 556};
    int c, i;
    memset(r, 0, sizeof *r);
    r->ok = true;
    for (c = 0; c < 2; ++c) {
        for (i = 0; i < 4; ++i) {
            size_t len = (size_t)((int64_t)kComb[i] * sample_rate /
                                  44100) + (c ? 23 : 0);
            if (len < 8) len = 8;
            if (!delay_init(&r->comb[c][i], len, 184)) r->ok = false;
        }
        for (i = 0; i < 2; ++i) {
            size_t len = (size_t)((int64_t)kAp[i] * sample_rate /
                                  44100) + (c ? 11 : 0);
            if (len < 4) len = 4;
            if (!delay_init(&r->ap[c][i], len, 0)) r->ok = false;
        }
    }
}
static void reverb_free(Reverb *r) {
    int c, i;
    for (c = 0; c < 2; ++c) {
        for (i = 0; i < 4; ++i) free(r->comb[c][i].buf);
        for (i = 0; i < 2; ++i) free(r->ap[c][i].buf);
    }
}
static int32_t reverb_process(Reverb *r, int chan, int32_t in) {
    int64_t acc = 0;
    int i;
    int32_t x;
    if (!r->ok) return 0;
    for (i = 0; i < 4; ++i) {
        DelayLine *d = &r->comb[chan][i];
        int32_t out = d->buf[d->pos];
        /* Damped feedback: one-pole lowpass in the loop. */
        d->lp += (out - d->lp) * 96 / 256;
        d->buf[d->pos] = in + (int32_t)((int64_t)d->lp *
                                        d->feedback_q8 / 256);
        d->pos = (d->pos + 1) % d->len;
        acc += out;
    }
    x = (int32_t)(acc / 4);
    for (i = 0; i < 2; ++i) {
        DelayLine *d = &r->ap[chan][i];
        int32_t delayed = d->buf[d->pos];
        int32_t y = delayed - x / 2;
        d->buf[d->pos] = x + delayed / 2;
        d->pos = (d->pos + 1) % d->len;
        x = y;
    }
    return x;
}

SynthResult synth_render_smf(const Smf *smf, const SynthOptions *options) {
    SynthResult result;
    TempoVec tempos;
    MergedVec merged;
    Channel channels[16];
    Voice *voices;
    uint64_t duration_frames, total_frames, cap_frames = 0;
    size_t ti, ei, mi;
    int ci;
    bool capped = false;

    SynthResult_init(&result);
    if (!smf->ok) {
        sl_string_assign(&result.error, "cannot render unparsed SMF: ");
        sl_string_append(&result.error, sl_string_cstr(&smf->error));
        return result;
    }
    if (smf->smpte || smf->ticks_per_quarter <= 0)
        return synth_fail("SMPTE division: no tempo conversion defined");
    if (options->sample_rate < 1000 || options->sample_rate > 192000)
        return synth_fail("sample_rate out of range 1000..192000");
    if (options->channels != 1 && options->channels != 2)
        return synth_fail("channels must be 1 or 2");
    if (options->max_voices < 1 || options->max_voices > 128)
        return synth_fail("max_voices out of range 1..128");
    if (options->master_gain_q8 < 0 || options->master_gain_q8 > 4096)
        return synth_fail("master_gain_q8 out of range 0..4096");
    if (options->timbre_mode < SynthTimbre_Gm ||
        options->timbre_mode > SynthTimbre_All)
        return synth_fail("timbre_mode out of range");
    if (options->tail_ms < 0 || options->tail_ms > 10000)
        return synth_fail("tail_ms out of range 0..10000");
    /* NaN compares false against everything, so it used to slip
     * past the cap test below and render uncapped; a negative cap
     * did the same (session-19 hunt 5).  +inf stays a valid "no cap". */
    if (options->max_seconds < 0.0 ||
        options->max_seconds != options->max_seconds)
        return synth_fail("max_seconds must be >= 0 (0 = whole song)");

    /* Tempo map + merged events. */
    SL_VEC_INIT(tempos);
    SL_VEC_INIT(merged);
    {
        uint64_t max_tick = 0;
        for (ti = 0; ti < smf->tracks.size; ++ti) {
            const MidiTrack *t = &smf->tracks.data[ti];
            if (t->end_tick > max_tick) max_tick = t->end_tick;
            for (ei = 0; ei < t->events.size; ++ei) {
                const MidiEvent *e = &t->events.data[ei];
                MergedEvent m;
                if (e->kind == MidiEventKind_Meta && e->data1 == 0x51 &&
                    e->bytes.size == 3) {
                    uint32_t usec = ((uint32_t)e->bytes.data[0] << 16) |
                                    ((uint32_t)e->bytes.data[1] << 8) |
                                    e->bytes.data[2];
                    if (usec > 0) {
                        TempoEntry entry = {0};
                        entry.tick = e->tick;
                        entry.usec = usec;
                        entry.seq = tempos.size;
                        SL_VEC_PUSH(tempos, entry);
                    }
                }
                m.tick = e->tick;
                m.frame = 0;
                m.track = ti;
                m.index = ei;
                m.ev = e;
                SL_VEC_PUSH(merged, m);
            }
        }
        if (tempos.size > 1)
            qsort(tempos.data, tempos.size, sizeof *tempos.data, tempo_cmp);
        tempo_prefix_build(&tempos, smf->ticks_per_quarter,
                           options->sample_rate);
        if (merged.size > 1)
            qsort(merged.data, merged.size, sizeof *merged.data, merged_cmp);
        for (mi = 0; mi < merged.size; ++mi)
            merged.data[mi].frame =
                tick_to_frame(&tempos, smf->ticks_per_quarter,
                              options->sample_rate, merged.data[mi].tick);
        duration_frames =
            tick_to_frame(&tempos, smf->ticks_per_quarter,
                          options->sample_rate, max_tick);
    }
    SL_VEC_FREE(tempos);

    /* MPC dual-arrangement detection (session 20): note-ons on
     * both Extended channels 1-10 (0-9) and Base channels 13-16
     * (12-15), with no melodic use of channels 5-9/11-12 (4-8,
     * 10-11 zero-based) and every Base melodic channel paired
     * with a sounding Extended channel 12 below it, means the
     * mapper would have filtered one set.  Generic 16-channel
     * files fail these tests and play all channels.  Select per
     * timbre mode. */
    {
        size_t notes_ch[16] = {0};
        bool other_melodic = false, paired = true, has_base = false;
        int c;
        for (mi = 0; mi < merged.size; ++mi) {
            const MidiEvent *e = merged.data[mi].ev;
            if (e->kind == MidiEventKind_NoteOn && e->data2 > 0 &&
                e->channel >= 0 && e->channel <= 15) {
                ++notes_ch[e->channel];
                if ((e->channel >= 4 && e->channel <= 8) ||
                    e->channel == 10 || e->channel == 11)
                    other_melodic = true;
            }
        }
        for (c = 12; c <= 14; ++c) {
            if (notes_ch[c] > 0) {
                has_base = true;
                if (notes_ch[c - 12] == 0) paired = false;
            }
        }
        result.arrangement = 0;
        if (has_base && paired && !other_melodic &&
            (notes_ch[0] + notes_ch[1] + notes_ch[2] + notes_ch[3]) > 0 &&
            options->timbre_mode != SynthTimbre_All)
            result.arrangement =
                options->timbre_mode == SynthTimbre_Fm ? 2 : 1;
    }

    total_frames = frame_add_sat(
        duration_frames, (unsigned long long)options->tail_ms *
                             (unsigned long long)options->sample_rate / 1000u);
    if (options->max_seconds > 0.0) {
        cap_frames = options->max_seconds > 1e12
                         ? SYNTH_FRAME_SAT
                         : (uint64_t)(options->max_seconds *
                                          (double)options->sample_rate +
                                      0.5);
        if (cap_frames < total_frames) {
            total_frames = cap_frames;
            capped = true;
        }
    }
    (void)capped;
    /* Crafted delta-times can declare a duration no buffer can
     * hold; fail cleanly instead of aborting in the allocator or
     * wrapping the size computation (session 17 hunt 1).  2^31
     * samples is ~13.5 hours of mono at 44.1 kHz -- no disc song
     * is within orders of magnitude.  (Session-19 hunt 5: the cap counts
     * samples, not frames, so a stereo render just under the old
     * frame cap no longer asks the allocator for 8 GiB.)  A capped
     * render never reaches this: the cap wins above. */
    if (total_frames >
        ((uint64_t)1 << 31) / (uint64_t)options->channels) {
        SL_VEC_FREE(merged);
        return synth_fail("song duration too large to render");
    }

    for (ci = 0; ci < 16; ++ci) {
        Channel *ch = &channels[ci];
        memset(ch, 0, sizeof *ch);
        ch->program = 0;
        ch->volume = 100;
        ch->expression = 127;
        ch->pan = 64;
        ch->bend = 8192;
        ch->bend_range = 2;
        ch->rpn_msb = 127;
        ch->rpn_lsb = 127;
        channel_refresh(ch);
    }
    voices = (Voice *)sl_calloc((size_t)options->max_voices, sizeof *voices);
    {
        Reverb reverb;
        bool use_reverb = options->timbre_mode == SynthTimbre_Gm;
        if (use_reverb) reverb_init(&reverb, options->sample_rate);
        else memset(&reverb, 0, sizeof reverb);

    result.pcm.sample_rate = options->sample_rate;
    result.pcm.channels = options->channels;
    SL_VEC_RESIZE(result.pcm.samples,
                  (size_t)total_frames * (size_t)options->channels);

    mi = 0;
    {
        uint64_t frame;
        int vib_factor_q16[16];
        for (frame = 0; frame < total_frames; ++frame) {
            int64_t mix_l = 0, mix_r = 0;
            int vi;
            /* Events due at or before this frame, in merged order. */
            while (mi < merged.size && merged.data[mi].frame <= frame) {
                const MidiEvent *e = merged.data[mi].ev;
                ++mi;
                if (e->channel < 0 || e->channel > 15) continue;
                if (result.arrangement == 1 && e->channel > 9) {
                    if (e->kind == MidiEventKind_NoteOn && e->data2 > 0)
                        ++result.notes_filtered;
                    continue;
                }
                if (result.arrangement == 2 && e->channel < 12) {
                    if (e->kind == MidiEventKind_NoteOn && e->data2 > 0)
                        ++result.notes_filtered;
                    continue;
                }
                {
                    Channel *ch = &channels[e->channel];
                    /* The parser guarantees 7-bit data, but Smf is a
                     * public struct: a programmatic event with
                     * data1/data2 = INT_MAX overflowed the velocity
                     * square and the channel gain product (session-19 hunt 5).
                     * Clamp once here; parsed songs are unchanged. */
                    const int d1 = sl_min_i(127, sl_max_i(0, e->data1));
                    const int d2 = sl_min_i(127, sl_max_i(0, e->data2));
                    switch (e->kind) {
                        case MidiEventKind_ProgramChange:
                            ch->program = d1 & 0x7f;
                            ++result.program_changes;
                            break;
                        case MidiEventKind_PitchBend:
                            ch->bend = (d2 << 7) | d1;
                            channel_refresh(ch);
                            ++result.pitch_bends;
                            break;
                        case MidiEventKind_ControlChange: {
                            int cc = d1, val = d2;
                            ++result.control_changes;
                            switch (cc) {
                                case 1: ch->modulation = val; break;
                                case 7: ch->volume = val; break;
                                case 10: ch->pan = val; break;
                                case 11: ch->expression = val; break;
                                case 64: {
                                    bool down = val >= 64;
                                    if (ch->sustain_pedal && !down) {
                                        for (vi = 0;
                                             vi < options->max_voices;
                                             ++vi) {
                                            Voice *v = &voices[vi];
                                            if (v->active && v->pedal_held &&
                                                v->channel == e->channel) {
                                                v->pedal_held = false;
                                                v->releasing = true;
                                                v->env_stage = kEnvRelease;
                                            }
                                        }
                                    }
                                    ch->sustain_pedal = down;
                                    break;
                                }
                                case 100: ch->rpn_lsb = val; break;
                                case 101: ch->rpn_msb = val; break;
                                case 6: /* data entry: bend range */
                                    if (ch->rpn_msb == 0 &&
                                        ch->rpn_lsb == 0) {
                                        ch->bend_range =
                                            sl_min_i(24, sl_max_i(0, val));
                                    }
                                    break;
                                case 120: /* all sound off */
                                    for (vi = 0; vi < options->max_voices;
                                         ++vi)
                                        if (voices[vi].channel ==
                                            e->channel)
                                            voices[vi].active = false;
                                    break;
                                case 121: /* reset controllers */
                                    ch->modulation = 0;
                                    ch->expression = 127;
                                    ch->pan = 64;
                                    ch->bend = 8192;
                                    ch->sustain_pedal = false;
                                    /* Session-19 hunt 5: resetting the pedal
                                     * without releasing pedal-held
                                     * voices stuck them at sustain
                                     * forever -- a later CC64-up saw
                                     * sustain_pedal already false and
                                     * released nothing.  Release them
                                     * exactly as a pedal-up does. */
                                    for (vi = 0;
                                         vi < options->max_voices;
                                         ++vi) {
                                        Voice *v = &voices[vi];
                                        if (v->active && v->pedal_held &&
                                            v->channel == e->channel) {
                                            v->pedal_held = false;
                                            v->releasing = true;
                                            v->env_stage = kEnvRelease;
                                        }
                                    }
                                    break;
                                case 123: /* all notes off */
                                    for (vi = 0; vi < options->max_voices;
                                         ++vi) {
                                        Voice *v = &voices[vi];
                                        if (v->active &&
                                            v->channel == e->channel &&
                                            !v->releasing) {
                                            v->pedal_held = false;
                                            v->releasing = true;
                                            v->env_stage = kEnvRelease;
                                        }
                                    }
                                    break;
                                default: break;
                            }
                            channel_refresh(ch);
                            break;
                        }
                        case MidiEventKind_NoteOn:
                            if (d2 > 0) {
                                Voice *v = NULL;
                                int family =
                                    (e->channel == 9 ||
                                     (result.arrangement == 2 &&
                                      e->channel == 15))
                                        ? SynthFamily_Percussion
                                        : synth_family_for_program(
                                              ch->program);
                                ProgParams pp = program_params(
                                    ch->program, family);
                                const FamilyParams *fp = &kFamily[family];
                                (void)fp;
                                int attack_frames, decay_frames,
                                    release_frames;
                                for (vi = 0; vi < options->max_voices;
                                     ++vi)
                                    if (!voices[vi].active) {
                                        v = &voices[vi];
                                        break;
                                    }
                                if (!v) {
                                    /* Steal: releasing+quietest first,
                                     * else oldest; ties by slot. */
                                    int best = 0;
                                    for (vi = 1; vi < options->max_voices;
                                         ++vi) {
                                        Voice *cand = &voices[vi];
                                        Voice *cur = &voices[best];
                                        if (cand->releasing &&
                                            !cur->releasing)
                                            best = vi;
                                        else if (cand->releasing ==
                                                     cur->releasing &&
                                                 cand->releasing &&
                                                 cand->env < cur->env)
                                            best = vi;
                                        else if (cand->releasing ==
                                                     cur->releasing &&
                                                 !cand->releasing &&
                                                 cand->start_frame <
                                                     cur->start_frame)
                                            best = vi;
                                    }
                                    v = &voices[best];
                                    ++result.notes_stolen;
                                }
                                memset(v, 0, sizeof *v);
                                v->active = true;
                                v->channel = e->channel;
                                v->pitch = d1;
                                v->program = ch->program;
                                v->family = family;
                                v->start_frame = frame;
                                /* Phase step: freq_millihz/1000 cycles
                                 * per second -> Q32 per frame. */
                                v->base_step = (uint32_t)(
                                    (uint64_t)(uint32_t)
                                        synth_note_frequency_millihz(
                                            d1) *
                                    4294967296ull /
                                    ((unsigned long long)options->sample_rate *
                                     1000ull));
                                if (family == SynthFamily_Percussion) {
                                    /* Drum tone pitch: kick/tom/snare
                                     * bodies sit below the GM note. */
                                    if (d1 == 35 || d1 == 36)
                                        v->base_step /= 4;
                                    else if (d1 == 38 ||
                                             d1 == 40)
                                        v->base_step /= 2;
                                }
                                v->noise = 0x9e3779b9u ^
                                           ((uint32_t)d1 << 16) ^
                                           ((uint32_t)e->channel << 8) ^
                                           (uint32_t)ch->program;
                                if (!v->noise) v->noise = 0x1234567u;
                                v->velocity_gain_q8 =
                                    d2 * d2 * 256 /
                                    (127 * 127);
                                if (v->velocity_gain_q8 < 1)
                                    v->velocity_gain_q8 = 1;
                                attack_frames = sl_max_i(
                                    1, pp.attack_ms *
                                           options->sample_rate / 1000);
                                decay_frames = sl_max_i(
                                    1, (family == SynthFamily_Percussion
                                            ? drum_decay_ms(d1)
                                            : pp.decay_ms) *
                                           options->sample_rate / 1000);
                                release_frames = sl_max_i(
                                    1, pp.release_ms *
                                           options->sample_rate / 1000);
                                v->sustain_level =
                                    pp.sustain_q8 * 65536 / 256;
                                /* FM index envelope + filter
                                 * brightness from velocity. */
                                v->mod_env = 65536;
                                v->mod_sustain =
                                    pp.fm_sustain_q8 * 65536 / 256;
                                {
                                    int mod_frames = sl_max_i(
                                        1, pp.fm_decay_ms *
                                               options->sample_rate /
                                               1000);
                                    v->mod_decay_inc =
                                        (65536 - v->mod_sustain) /
                                        mod_frames;
                                    if (v->mod_decay_inc < 1)
                                        v->mod_decay_inc = 1;
                                }
                                v->filter_alpha_q8 = sl_min_i(
                                    255, pp.filter_q8 + d2 / 5);
                                v->attack_inc = 65536 / attack_frames;
                                if (v->attack_inc < 1) v->attack_inc = 1;
                                v->decay_inc =
                                    (65536 - v->sustain_level) /
                                    decay_frames;
                                if (v->decay_inc < 1) v->decay_inc = 1;
                                v->release_inc = 65536 / release_frames;
                                if (v->release_inc < 1)
                                    v->release_inc = 1;
                                v->env_stage = kEnvAttack;
                                v->drum_decay_frames = decay_frames;
                                ++result.notes_rendered;
                                result.channel_mask =
                                    (uint16_t)(result.channel_mask |
                                               (1u << e->channel));
                                result.family_mask |= 1u << family;
                                if (ch->program < 64)
                                    result.program_mask_lo |=
                                        1ull << ch->program;
                                else
                                    result.program_mask_hi |=
                                        1ull << (ch->program - 64);
                                break;
                            }
                            /* velocity 0 = note off, fall through.
                             * Session 47: kept as a comment --
                             * [[fallthrough]] is C23, this tree
                             * is C17/-Wpedantic and MSVC is not
                             * available here to verify its
                             * spelling; gcc recognises this form,
                             * clang -Wimplicit-fallthrough does
                             * not (accepted, documented). */
                            /* fallthrough */
                        case MidiEventKind_NoteOff: {
                            Voice *oldest = NULL;
                            for (vi = 0; vi < options->max_voices; ++vi) {
                                Voice *v = &voices[vi];
                                if (v->active && !v->releasing &&
                                    !v->pedal_held &&
                                    v->channel == e->channel &&
                                    v->pitch == d1 &&
                                    (!oldest ||
                                     v->start_frame <
                                         oldest->start_frame))
                                    oldest = v;
                            }
                            if (oldest) {
                                if (ch->sustain_pedal &&
                                    oldest->family !=
                                        SynthFamily_Percussion) {
                                    oldest->pedal_held = true;
                                } else {
                                    oldest->releasing = true;
                                    oldest->env_stage = kEnvRelease;
                                    /* Release from current level in
                                     * roughly release_ms. */
                                    if (oldest->env > 0) {
                                        int rel_frames = sl_max_i(
                                            1, program_params(
                                                   oldest->program,
                                                   oldest->family)
                                                       .release_ms *
                                                   options->sample_rate /
                                                   1000);
                                        oldest->release_inc =
                                            oldest->env / rel_frames;
                                        if (oldest->release_inc < 1)
                                            oldest->release_inc = 1;
                                    }
                                }
                            }
                            break;
                        }
                        default: break;
                    }
                }
            }

            /* Vibrato factors per channel (5 Hz LFO, depth from
             * CC1, max about +-0.5 semitone) [approximation]. */
            for (ci = 0; ci < 16; ++ci) {
                Channel *ch = &channels[ci];
                vib_factor_q16[ci] = 65536;
                if (ch->modulation > 0) {
                    int32_t lfo = wave_triangle(ch->lfo_phase);
                    vib_factor_q16[ci] +=
                        (int)((int64_t)lfo * ch->modulation * 1920 /
                              (32768 * 127));
                    ch->lfo_phase += (uint32_t)(
                        5ull * 4294967296ull /
                        (unsigned long long)options->sample_rate);
                }
            }

            for (vi = 0; vi < options->max_voices; ++vi) {
                Voice *v = &voices[vi];
                Channel *ch;
                int32_t wave, sample;
                int64_t contrib;
                uint32_t step;
                if (!v->active) continue;
                ch = &channels[v->channel];
                /* Envelope advance. */
                switch (v->env_stage) {
                    case kEnvAttack:
                        v->env += v->attack_inc;
                        if (v->env >= 65536) {
                            v->env = 65536;
                            v->env_stage = kEnvDecay;
                        }
                        break;
                    case kEnvDecay:
                        v->env -= v->decay_inc;
                        if (v->env <= v->sustain_level) {
                            v->env = v->sustain_level;
                            v->env_stage =
                                v->sustain_level > 0 ? kEnvSustain
                                                     : kEnvRelease;
                            if (v->env == 0) v->active = false;
                        }
                        break;
                    case kEnvRelease:
                        v->env -= v->release_inc;
                        if (v->env <= 0) {
                            v->env = 0;
                            v->active = false;
                        }
                        break;
                    default: break; /* sustain */
                }
                if (!v->active) continue;
                {
                    ProgParams pp = program_params(v->program,
                                                   v->family);
                    wave = v->family == SynthFamily_Percussion
                               ? drum_wave(v, frame)
                               : options->timbre_mode == SynthTimbre_Fm
                                     ? voice_wave_fm(v, &pp)
                                     : voice_wave_gm(v, &pp);
                    /* FM index envelope decay. */
                    if (v->mod_env > v->mod_sustain) {
                        v->mod_env -= v->mod_decay_inc;
                        if (v->mod_env < v->mod_sustain)
                            v->mod_env = v->mod_sustain;
                    }
                }
                /* One-pole lowpass, per-program cutoff. */
                {
                    int alpha = v->filter_alpha_q8;
                    if (alpha < 255)
                        v->filter_state +=
                            (int32_t)((int64_t)alpha *
                                      (wave - v->filter_state) / 256);
                    else
                        v->filter_state = wave;
                    wave = v->filter_state;
                }
                sample = (int32_t)((int64_t)wave * v->env / 65536);
                contrib = (int64_t)sample * v->velocity_gain_q8 / 256;
                contrib = contrib * ch->gain_q8 / 256;
                contrib = contrib * options->master_gain_q8 / 256;
                if (options->channels == 2) {
                    mix_l += contrib * ch->pan_l_q8 / 256;
                    mix_r += contrib * ch->pan_r_q8 / 256;
                } else {
                    mix_l += contrib;
                }
                step = (uint32_t)((uint64_t)v->base_step *
                                  (uint32_t)ch->bend_factor_q16 / 65536u);
                step = (uint32_t)((uint64_t)step *
                                  (uint32_t)vib_factor_q16[v->channel] /
                                  65536u);
                /* Delayed per-program vibrato (strings/choir/
                 * flute/trumpet): ramps in after ~300 ms, depth
                 * up to ~+-35 cents at full pp.vib. */
                {
                    ProgParams pp = program_params(v->program,
                                                   v->family);
                    uint64_t age = frame - v->start_frame;
                    uint64_t delay = (unsigned long long)options->sample_rate *
                                     3 / 10;
                    if (pp.vib > 0 && age > delay &&
                        v->family != SynthFamily_Percussion) {
                        uint64_t ramp = age - delay;
                        int depth = pp.vib;
                        int32_t lfo;
                        if (ramp < (unsigned long long)options->sample_rate / 2)
                            depth = (int)((int64_t)depth * (int64_t)ramp /
                                          (options->sample_rate / 2));
                        lfo = wave_triangle(v->lfo_phase);
                        step = (uint32_t)((int64_t)step +
                                          (int64_t)step * lfo * depth /
                                              (32768LL * 256 * 48));
                        v->lfo_phase += (uint32_t)(
                            55ull * 4294967296ull /
                            (10ull * (unsigned long long)options->sample_rate));
                    }
                    v->mod_phase += (uint32_t)(
                        (uint64_t)step * (uint32_t)pp.fm_ratio_q8 /
                        256u);
                }
                v->phase += step;
                v->phase2 += step + step / 432; /* +4 cents approx */
            }

            if (use_reverb) {
                /* Wet level ~16% of the dry mix, scaled by master
                 * gain already applied to the voices. */
                mix_l += reverb_process(&reverb, 0,
                                        (int32_t)(mix_l / 6)) / 6;
                if (options->channels == 2)
                    mix_r += reverb_process(&reverb, 1,
                                            (int32_t)(mix_r / 6)) / 6;
            }
            {
                bool clip_l = false, clip_r = false;
                int32_t out_l = soft_clip(mix_l, &clip_l);
                int64_t pre = mix_l < 0 ? -mix_l : mix_l;
                size_t base = (size_t)frame * (size_t)options->channels;
                if (options->channels == 2) {
                    int32_t out_r = soft_clip(mix_r, &clip_r);
                    int64_t pre_r = mix_r < 0 ? -mix_r : mix_r;
                    if (pre_r > pre) pre = pre_r;
                    result.pcm.samples.data[base] = (int16_t)out_l;
                    result.pcm.samples.data[base + 1] = (int16_t)out_r;
                    if (out_r < 0) out_r = -out_r;
                    if (out_r > result.peak) result.peak = out_r;
                } else {
                    result.pcm.samples.data[base] = (int16_t)out_l;
                }
                if (clip_l || clip_r) ++result.clipped_frames;
                if (pre > result.peak_pre_clip)
                    result.peak_pre_clip =
                        pre > 2000000000 ? 2000000000 : (int)pre;
                if (out_l < 0) out_l = -out_l;
                if (out_l > result.peak) result.peak = out_l;
            }
        }
    }
        if (use_reverb) reverb_free(&reverb);
    }
    free(voices);
    SL_VEC_FREE(merged);
    result.duration_seconds =
        (double)total_frames / (double)options->sample_rate;
    result.checksum = pcm_checksum_fnv1a64(&result.pcm);
    result.ok = true;
    return result;
}
