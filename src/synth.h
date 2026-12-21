/* Deterministic software MIDI synth (session 11, slice C).
 *
 * Evidence limits, stated plainly: the original music path handed
 * SMF data to the Win16 MCI / MIDI mapper or the SBPro musPlayMemMidi
 * driver (notes/sfx_trace.md, src/midi.h).  The resulting timbre
 * depended on the user's 1990s sound card and driver and is NOT
 * recoverable from SIMLIFEW.EXE; no exact-timbre or 1:1 claim is
 * made here.  What this module does claim:
 *  - exact event timing: ticks are converted to sample frames with
 *    integer arithmetic over the SMF tempo map (meta 0x51, default
 *    500000 us/quarter), rounded to the nearest frame;
 *  - exact channel/program/controller semantics as far as they are
 *    implemented below (program change selects a General MIDI
 *    program family; CC1/7/10/11/64, RPN pitch-bend range,
 *    CC120/121/123 and 14-bit pitch bend affect sounding voices);
 *  - deterministic output: integer phase accumulators, integer
 *    envelopes/filters and a seeded integer noise source; no libm
 *    transcendentals, no floating point in the render loop (the
 *    only double is options.max_seconds, converted once to a frame
 *    count).  Same Smf + options -> identical PCM bytes on every
 *    platform, which the tests pin by FNV-1a checksum.
 *
 * Timbre (session 20): the disc songs are Multimedia PC (MPC)
 * authoring-standard files -- the same arrangement duplicated on
 * Extended-synth channels 1-10 and Base-synth (FM) channels
 * 13-16, which the Win16 MIDI mapper filtered to one set
 * depending on the installed card.  Rendering both sets at once
 * (pre-session-20 behaviour) doubled every note; the synth now
 * selects one arrangement.  Two period timbre modes:
 *  - SynthTimbre_Gm: Extended arrangement, per-program
 *    wavetable-style voices (harmonic recipes, detuned second
 *    oscillator, breath/formant noise where the program calls
 *    for it) plus a modest Schroeder reverb, approximating a
 *    1993 GM wavetable module (Sound Canvas class).
 *  - SynthTimbre_Fm: Base arrangement, two-operator FM voices
 *    with per-program modulator ratio/index envelopes,
 *    approximating the OPL2/OPL3 FM of a Sound Blaster/AdLib --
 *    the most common 1993 setup.  No reverb (the chip had none).
 * Both are parameter synthesis, not samples, and neither is a
 * chip/module emulation; exact timbre remains unrecoverable.
 * Files without the MPC dual arrangement render all channels in
 * either mode (only the voice recipe differs).
 *
 * Bring-your-own-data: renders Smf structures the caller parsed
 * from the user's own copy.  No song/sample data lives in the repo.
 */
#ifndef SIMLIFE_SYNTH_H
#define SIMLIFE_SYNTH_H

#include "c_util.h"
#include "midi.h"  /* Smf, MidiEvent */
#include "sound.h" /* PcmBuffer */

/* GM program families (program 0..127 -> family program/8), plus
 * channel-9 percussion as family 16. */
typedef enum {
    SynthFamily_Piano = 0,
    SynthFamily_ChromaticPercussion,
    SynthFamily_Organ,
    SynthFamily_Guitar,
    SynthFamily_Bass,
    SynthFamily_Strings,
    SynthFamily_Ensemble,
    SynthFamily_Brass,
    SynthFamily_Reed,
    SynthFamily_Pipe,
    SynthFamily_SynthLead,
    SynthFamily_SynthPad,
    SynthFamily_SynthFx,
    SynthFamily_Ethnic,
    SynthFamily_Percussive,
    SynthFamily_SoundFx,
    SynthFamily_Percussion, /* channel 9, any program */
    SynthFamily_Count
} SynthFamily;
int synth_family_for_program(int program); /* 0..15, clamped */
const char *synth_family_name(int family);
/* Equal-temperament A440 frequency in millihertz (integer table). */
int synth_note_frequency_millihz(int pitch); /* pitch clamped 0..127 */

typedef enum {
    SynthTimbre_Gm = 0, /* Extended arrangement, wavetable-style */
    SynthTimbre_Fm = 1, /* Base arrangement, OPL-style 2-op FM */
    SynthTimbre_All = 2 /* legacy: every channel, GM voices */
} SynthTimbreMode;
const char *synth_timbre_mode_name(int mode);

typedef struct {
    int sample_rate;    /* Hz, 1000..192000 */
    int channels;       /* 1 (mono, pan ignored) or 2 (stereo) */
    double max_seconds; /* 0 = whole song; else hard frame cap,
                         * rounded to nearest frame, no tail past it */
    int tail_ms;        /* release tail appended after song end
                         * (uncapped renders only) */
    int master_gain_q8; /* 256 = one full-velocity/full-volume note
                         * peaks near full scale before soft clip */
    int max_voices;     /* polyphony cap, 1..128; excess note-ons
                         * steal deterministically (releasing/quiet
                         * first, then oldest) */
    int timbre_mode;    /* SynthTimbreMode; default Gm */
} SynthOptions;
/* Defaults: 22050 Hz stereo, no cap, 250 ms tail, gain 96 (a single
 * loud note peaks ~3/8 scale so chords have headroom), 64 voices. */
void SynthOptions_init(SynthOptions *self);

typedef struct {
    bool ok;
    SlString error; /* set when !ok */
    PcmBuffer pcm;  /* interleaved, options rate/channels */
    size_t notes_rendered;   /* note-ons started inside the render */
    size_t notes_filtered;   /* note-ons in the unselected MPC
                              * arrangement (session 20) */
    int arrangement;         /* 0 = all channels, 1 = Extended
                              * (ch 1-10), 2 = Base (ch 13-16) */
    size_t notes_stolen;     /* voices stolen by the polyphony cap */
    size_t program_changes;
    size_t control_changes;
    size_t pitch_bends;
    size_t clipped_frames;   /* frames whose pre-clip mix exceeded
                              * int16 range (soft-clipped, not wrapped) */
    int peak;                /* post-clip peak, 0..32767 */
    int peak_pre_clip;       /* pre-clip peak (can exceed 32767) */
    uint16_t channel_mask;   /* channels that sounded a note */
    uint32_t family_mask;    /* bit per SynthFamily that sounded */
    uint64_t program_mask_lo; /* programs 0..63 that sounded */
    uint64_t program_mask_hi; /* programs 64..127 that sounded */
    uint64_t checksum;        /* pcm_checksum_fnv1a64(&pcm) */
    double duration_seconds;  /* frames / sample_rate */
} SynthResult;
void SynthResult_init(SynthResult *self);
void SynthResult_free(SynthResult *self);

/* Render a parsed SMF.  Format 0/1 (all tracks merged by tick,
 * ties by track then event order); format 2 tracks are merged the
 * same way [approximation: the disc songs are format 0/1 -- see
 * notes/session11_sound.md].  SMPTE division is an error (the
 * parser defines no tempo conversion for it).  Notes still open at
 * a track's end tick are released there; the tail lets releases
 * ring out.  Returned result is caller-owned. */
SynthResult synth_render_smf(const Smf *smf, const SynthOptions *options);

#endif /* SIMLIFE_SYNTH_H */
