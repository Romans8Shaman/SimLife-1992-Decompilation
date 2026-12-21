/* Standard MIDI File (SMF) parsing for the SimLife port (session 7).
 *
 * Why: the original's music path (_myBeginSong, 11:0x8xxx) plays
 * WINGALF type-20 records -- byte-identical to the external
 * SOUND/ *.MID files (notes/sfx_trace.md) -- through MCI
 * (mciSendCommand, "%ssound\%s.mid") or the SBPro musPlayMemMidi
 * driver, with type-50 records as the PC-speaker arrangement
 * (_DoPCSpeakerSong/_ProcessMidiCommand).  This module parses SMF
 * exactly (events, tempo map, duration); session 8 adds a minimal
 * note-event-to-PCM renderer (bottom of this header) so songs can
 * play through the PCM sink path.  It is not a GM/FM emulation and
 * claims no timbre fidelity.  No sample/song data lives in the
 * repo (bring-your-own-data).
 *
 * Song selection in the original [verified from decompiled bodies]:
 * _SZ_BeginSong(id, volume) accepts id-0x2af9 < 9 (unsigned), i.e.
 * song ids 0..8, gated by a sound-on global, and forwards to
 * _myBeginSong(song, volume).  _myBeginSong loads the WINGALF
 * type-18 record for the song (8 x 509 B fixed records) and reads
 * _FlipWord(word 0) and _FlipWord(word 3) -- both are 0x0100 on
 * the supplied disc (stored little-endian 1; the first 14 words
 * are mostly 1, a channel table of some kind [open]).  The
 * word-3 value is a transpose/shift (0x100 normalised to 0 when
 * the DGROUP song-table entry at 0xa7a is < 9, in which case that
 * table entry replaces the word-0 value as the record index
 * played).  Type-20/50 records exist for indices 0,1,2,3,4,6,7,8
 * -- no index 5.  The rest of the type-18 record (strings at
 * +28/+60 and a 10-byte-stride string table at +369) is not yet
 * decoded [open].
 *
 * C conversion: Smf / MidiRenderResult / SlString returned by value
 * transfer ownership (Smf_free / MidiRenderResult_free /
 * sl_string_free).  std::optional<double> is MidiOptionalDouble.
 */
#ifndef SIMLIFE_MIDI_H
#define SIMLIFE_MIDI_H

#include "c_util.h"
#include "sound.h" /* PcmBuffer for the note-event renderer */

typedef enum {
    MidiEventKind_NoteOff,
    MidiEventKind_NoteOn,
    MidiEventKind_PolyAftertouch,
    MidiEventKind_ControlChange,
    MidiEventKind_ProgramChange,
    MidiEventKind_ChannelAftertouch,
    MidiEventKind_PitchBend,
    MidiEventKind_Meta,
    MidiEventKind_SysEx,
    MidiEventKind_SysExEscape
} MidiEventKind;

typedef struct {
    uint64_t tick;      /* absolute tick within its track */
    uint32_t delta;     /* delta-time as stored */
    MidiEventKind kind;
    int channel;        /* 0..15, -1 for meta/sysex */
    int data1;          /* note / controller / program / meta type */
    int data2;          /* velocity / value (0 if 1-byte msg) */
    SlBytes bytes;      /* meta / sysex payload */
} MidiEvent;
void MidiEvent_init(MidiEvent *self);
void MidiEvent_free(MidiEvent *self);

typedef struct {
    MidiEvent *data;
    size_t size, cap;
} MidiEventVec;
typedef struct {
    MidiEventVec events;
    uint64_t end_tick; /* tick of last event (incl. EndOfTrack) */
} MidiTrack;
void MidiTrack_init(MidiTrack *self);
void MidiTrack_free(MidiTrack *self);

typedef struct {
    MidiTrack *data;
    size_t size, cap;
} MidiTrackVec;
typedef struct {
    bool ok;
    SlString error; /* set when !ok */
    int format;     /* 0, 1 or 2 */
    int division;   /* raw u16: PPQ if bit15 clear */
    bool smpte;
    int ticks_per_quarter; /* PPQ only (0 for SMPTE) */
    MidiTrackVec tracks;
    size_t trailing_bytes; /* bytes after the last MTrk chunk */
} Smf;
void Smf_init(Smf *self);
void Smf_free(Smf *self);

/* Strict SMF parse: MThd/MTrk chunks, VLQ delta-times (max 4 bytes
 * per spec), running status (cancelled by meta/sysex, per spec),
 * meta and F0/F7 sysex events.  Structural problems (bad magic,
 * truncated chunk/event, data byte >= 0x80, overlong VLQ) are
 * errors, not guesses.  Unknown chunk types between tracks are
 * skipped by length, as the spec requires. */
Smf parse_smf(SoundByteSpan data);

typedef struct {
    size_t events;
    size_t note_on;  /* NoteOn with velocity > 0 */
    size_t note_off; /* NoteOff + NoteOn velocity 0 */
    size_t program_changes;
    size_t control_changes;
    size_t meta_events;
    size_t sysex_events;
    uint16_t channel_mask; /* bit per channel with any event */
    int pitch_min, pitch_max; /* over NoteOn vel>0 */
    uint64_t duration_ticks;  /* max track end_tick */
    int tempo_events;         /* meta 0x51 count */
} MidiSummary;
MidiSummary summarize(const Smf *smf);

typedef struct {
    bool has;
    double value;
} MidiOptionalDouble;
/* Tempo map (meta 0x51, microseconds per quarter note; default
 * 500000 = 120 BPM before the first tempo event).  For format 1
 * the map is merged from all tracks (in practice track 0); events
 * at the same tick apply in track order, last wins for the span
 * that follows.  Returns has=false for SMPTE division (no tempo
 * conversion defined here) or a non-ok Smf. */
MidiOptionalDouble tick_to_seconds(const Smf *smf, uint64_t tick);
MidiOptionalDouble duration_seconds(const Smf *smf);

/* Human-readable event dump, one line per event:
 *   t=<tick> trk=<n> note_on ch=<c> note=<n> vel=<v>
 * Bounded by max_lines (0 = all); a final "... (N more)" line is
 * appended when truncated.  For tests/debugging, not UI.
 * Returned string is caller-owned. */
SlString dump_events(const Smf *smf, size_t max_lines);

const char *event_kind_name(MidiEventKind kind);

/* --- Note-event synth (session 8 API, session 11 engine) ----------
 * Renders parsed note events to mono PCM16 through the GM-family
 * synth in src/synth.h (program families, controllers, pitch bend,
 * sustain pedal, channel-9 percussion; exact integer timing;
 * deterministic).  Timbre is a labelled approximation: the
 * original used the Win16 MIDI mapper / SBPro driver, whose sound
 * is not recoverable from the binary -- see synth.h.  This wrapper
 * keeps the session-8 semantics: mono, exact duration (no tail),
 * max_seconds cap rounded to the nearest frame. */
typedef struct {
    int sample_rate;
    /* Cap the render length (0 = whole song).  Notes starting past
     * the cap are dropped; sounding notes are truncated. */
    double max_seconds;
    /* Peak amplitude of one velocity-127 note before summing. */
    int note_amplitude;
    int timbre_mode; /* SynthTimbreMode (synth.h), default Gm */
} MidiRenderOptions;
/* Sets the former C++ defaults: 22050 Hz, no cap, amplitude 6000. */
void MidiRenderOptions_init(MidiRenderOptions *self);
typedef struct {
    bool ok;
    SlString error;  /* set when !ok */
    PcmBuffer pcm;   /* mono, options.sample_rate */
    size_t notes_rendered;
    double duration_seconds; /* of the rendered buffer */
} MidiRenderResult;
void MidiRenderResult_init(MidiRenderResult *self);
void MidiRenderResult_free(MidiRenderResult *self);
MidiRenderResult render_smf_to_pcm(const Smf *smf,
                                   const MidiRenderOptions *options);

#endif /* SIMLIFE_MIDI_H */
