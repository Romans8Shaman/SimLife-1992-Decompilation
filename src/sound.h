/* Sampled-sound decoding for the SimLife port (session 4).
 *
 * Formats (evidence in notes/sfx_trace.md, notes/shim_backend.md):
 *  * WINGALF type 5  -- 4-bit DPCM, decoded in-house by the original:
 *    16 signed delta-table bytes, then packed nibbles (high first)
 *    added to an accumulator starting at 0x80, yielding unsigned
 *    8-bit PCM.  [verified from decoder code]
 *  * WINGALF type 51 -- Mac Sound Manager `snd`-like resources handed
 *    to Maxis DSOUND.DLL.  Format-1 / format-2 heads, one
 *    bufferCmd/soundCmd with the data-offset flag (0x8051 / 0x8050),
 *    then a standard SoundHeader (22 bytes) + unsigned 8-bit samples.
 *    [hypothesis in sfx_trace.md; header fields re-validated against
 *    the supplied disc in session 4 -- see notes/shim_backend.md]
 *
 * Bring-your-own-data: this module only decodes buffers the caller
 * loaded from the user's own copy.  No sample data lives in the repo.
 * Platform-neutral C17; no audio device access here -- a backend
 * (SDL/Win32) consumes PcmBuffer through the PcmSink vtable below.
 *
 * C conversion notes: structs returned by value (SoundDecodeResult,
 * PcmBuffer, SlBytes) transfer ownership to the caller, who frees
 * them with the matching *_free / sl_bytes_free.  Every *_init must
 * be paired with *_free; freeing a zero-initialised struct is safe.
 * C++ default arguments are gone: pass them explicitly (rates,
 * channel counts, play mode).
 */
#ifndef SIMLIFE_SOUND_H
#define SIMLIFE_SOUND_H

#include "c_util.h"

/* was std::span<const uint8_t> */
typedef struct {
    const uint8_t *data;
    size_t size;
} SoundByteSpan;
static inline SoundByteSpan sound_byte_span(const uint8_t *data,
                                            size_t size) {
    SoundByteSpan s;
    s.data = data;
    s.size = size;
    return s;
}
static inline SoundByteSpan sound_byte_span_bytes(const SlBytes *b) {
    return sound_byte_span(b->data, b->size);
}
/* was std::span<const int16_t>; size counts interleaved samples,
 * not frames (frames = size / channels), as with the C++ span. */
typedef struct {
    const int16_t *data;
    size_t size;
} PcmFrameSpan;

/* Interleaved signed 16-bit PCM. */
typedef struct {
    int16_t *data;
    size_t size, cap;
} PcmSampleVec;
typedef struct {
    int sample_rate; /* Hz, rounded from rate_fixed when present */
    int channels;
    PcmSampleVec samples; /* frames * channels */
} PcmBuffer;
void PcmBuffer_init(PcmBuffer *self);
void PcmBuffer_free(PcmBuffer *self);
/* Deep copy; dst must be initialised (its old contents are freed). */
void PcmBuffer_assign(PcmBuffer *dst, const PcmBuffer *src);
static inline size_t PcmBuffer_frames(const PcmBuffer *self) {
    return self->channels > 0 ? self->samples.size / (size_t)self->channels
                              : 0;
}

typedef struct {
    bool ok;
    SlString error; /* set when !ok */
    PcmBuffer pcm;
    /* Exact unsigned-8-bit sample stream for 8-bit sources (type 5
     * always; type 51 standard header).  Empty for 16-bit sources. */
    SlBytes u8;
    uint32_t rate_fixed; /* 16.16 Fixed rate if the format carries
                          * one (type 51), else sample_rate << 16 */
    size_t trailing_bytes; /* bytes after the declared samples */
    bool offset_corrected; /* type 51: command offset did not point
                            * at a valid header and the standard
                            * position was used */
} SoundDecodeResult;
void SoundDecodeResult_init(SoundDecodeResult *self);
void SoundDecodeResult_free(SoundDecodeResult *self);

/* Default playback rate used by the original driver branches when the
 * caller passes rate 0 (sfx_trace.md: rate 0 replaced by 0x1000). */
enum { kDefaultRate = 0x1000 };

/* Type 5 DPCM.  `rate` is the caller-supplied playback rate (the
 * format itself carries none); 0 means kDefaultRate.
 * PCM16 conversion: (u8 - 128) << 8, so 0x80 silence maps to 0. */
SoundDecodeResult decode_dpcm_type5(SoundByteSpan payload, int rate);

/* Type 51 Mac `snd`-like.  Supports format 1 and 2 resources with a
 * single sampled-sound command and a standard (encode 0x00) or
 * extended (encode 0xFE, 8/16-bit) SoundHeader.  Compressed headers
 * (encode 0xFF) and multi-command resources are reported as errors,
 * not guessed at.  8-bit samples are unsigned (0x80 = silence),
 * 16-bit samples are big-endian signed, per Sound Manager convention
 * and consistent with the disc data (means ~128 for 8-bit). */
SoundDecodeResult decode_snd_type51(SoundByteSpan payload);

/* RIFF/WAVE serialisation for verification (the original MMSYSTEM
 * branch likewise built an in-memory WAVE: PCM, mono, 8-bit).
 * Returned SlBytes is caller-owned (sl_bytes_free). */
SlBytes wav_bytes_pcm16(const PcmBuffer *pcm);
SlBytes wav_bytes_u8(SoundByteSpan u8, int sample_rate, int channels);
bool write_wav_pcm16(const char *path, const PcmBuffer *pcm);
bool write_wav_u8(const char *path, SoundByteSpan u8, int sample_rate,
                  int channels);

/* Deterministic FNV-1a 64 checksums for headless verification
 * (session 11): pcm covers sample_rate + channels (LE u32s) then
 * every sample as LE int16, so format changes change the checksum;
 * bytes covers the raw byte stream (e.g. a whole WAV file).  These
 * pin rendered output without storing copyrighted audio in the repo. */
uint64_t pcm_checksum_fnv1a64(const PcmBuffer *pcm);
uint64_t bytes_checksum_fnv1a64(SoundByteSpan bytes);

/* _PlayResourceSound ID map (sfx_trace.md, verified): WINGALF index
 * = ID - 9984; `type` is the (unused-in-_myBeginSound) third argument;
 * `base_rate` is the fixed part of the MMSYSTEM-branch rate argument
 * (0 = caller passes 0, driver substitutes kDefaultRate); the actual
 * rate adds QRand jitter for IDs 10000/10002/10003/10004, so this is
 * documentation, not a playback prescription.  ID 10005 returns
 * immediately in the original and is marked unreachable. */
typedef struct {
    int id;
    int index;     /* WINGALF index (type 5 and type 51) */
    int type;      /* _myBeginSound type argument, 121-126 */
    int base_rate; /* see above */
    bool reachable;
} SfxInfo;
bool sfx_info_for_id(int id, SfxInfo *out);

/* --- Session 5: device-output abstraction ---------------------------
 * The original had three driver branches (DSOUND PlaySound, SBPro
 * vocPlayMemUnFormat, MMSYSTEM sndPlaySound async -- sfx_trace.md).
 * The port seam is a PCM sink: a real SDL/Win32 backend implements
 * write(); headless runs use MemorySink/WavFileSink so playback is
 * deterministic and inspectable without an audio device.
 *
 * C form of the former virtual class: each concrete sink embeds a
 * PcmSink as its first member, sets sink.vtable to a static table
 * and sink.impl to itself.  Callers use the PcmSink_* dispatchers.
 * Heap sinks (the *_create functions) are released with
 * PcmSink_destroy(), which runs vtable->destroy (freeing the impl
 * and the PcmSink allocation, which is the concrete struct).
 * Stack sinks use *_init / *_free and must NOT be PcmSink_destroy()ed;
 * their vtable destroy entry is still provided but only valid for
 * heap instances (it frees the allocation). */
typedef struct PcmSink PcmSink;
typedef struct {
    int (*sample_rate)(PcmSink *self);
    int (*channels)(PcmSink *self);
    /* Consume interleaved PCM16 frames; false = device error. */
    bool (*write)(PcmSink *self, PcmFrameSpan frames);
    void (*destroy)(PcmSink *self); /* heap instances only */
} PcmSinkVTable;
struct PcmSink {
    const PcmSinkVTable *vtable;
    void *impl; /* concrete sink struct (== the PcmSink address) */
};
int PcmSink_sample_rate(PcmSink *self);
int PcmSink_channels(PcmSink *self);
bool PcmSink_write(PcmSink *self, PcmFrameSpan frames);
void PcmSink_destroy(PcmSink *self); /* NULL-safe */

typedef struct {
    PcmSink sink;
    int rate_, channels_;
    size_t frames_written_;
} NullSink;
void NullSink_init(NullSink *self, int rate, int channels);
void NullSink_free(NullSink *self);
PcmSink *NullSink_create(int rate, int channels); /* heap, or NULL */
static inline PcmSink *NullSink_as_sink(NullSink *self) {
    return &self->sink;
}
int NullSink_sample_rate(const NullSink *self);
int NullSink_channels(const NullSink *self);
bool NullSink_write(NullSink *self, PcmFrameSpan frames);
size_t NullSink_frames_written(const NullSink *self);

/* Collects everything written (tests / headless verification). */
typedef struct {
    PcmSink sink;
    int rate_, channels_;
    PcmSampleVec samples_;
} MemorySink;
void MemorySink_init(MemorySink *self, int rate, int channels);
void MemorySink_free(MemorySink *self);
PcmSink *MemorySink_create(int rate, int channels);
static inline PcmSink *MemorySink_as_sink(MemorySink *self) {
    return &self->sink;
}
int MemorySink_sample_rate(const MemorySink *self);
int MemorySink_channels(const MemorySink *self);
bool MemorySink_write(MemorySink *self, PcmFrameSpan frames);
/* Caller-owned copy (PcmBuffer_free). */
PcmBuffer MemorySink_buffer(const MemorySink *self);
void MemorySink_clear(MemorySink *self);

/* Headless WAV dump: appends PCM16 to a file, header sizes patched
 * on WavFileSink_close() (also from WavFileSink_free).  This is the
 * deterministic "what would have played" artefact for oracle-free
 * verification. */
typedef struct {
    PcmSink sink;
    SlString path_;
    /* Streamed to a temp sibling and renamed over path_ only
     * on a fully successful close, so a disk-full mid-stream
     * cannot truncate an existing WAV (session 23 item 7).
     * Any write failure is latched in error_: close then
     * fails and discards the temp file instead of patching a
     * header that claims frames never written. */
    SlTempSibling tmp_;
    SlString error_;
    int rate_, channels_;
    void *file_; /* FILE*, kept out of the header */
    size_t frames_;
    bool closed_ok_;
} WavFileSink;
void WavFileSink_init(WavFileSink *self, const char *path, int rate,
                      int channels);
void WavFileSink_free(WavFileSink *self); /* closes, as the dtor did */
PcmSink *WavFileSink_create(const char *path, int rate, int channels);
static inline PcmSink *WavFileSink_as_sink(WavFileSink *self) {
    return &self->sink;
}
int WavFileSink_sample_rate(const WavFileSink *self);
int WavFileSink_channels(const WavFileSink *self);
bool WavFileSink_write(WavFileSink *self, PcmFrameSpan frames);
bool WavFileSink_close(WavFileSink *self); /* patch header; idempotent */
bool WavFileSink_ok(const WavFileSink *self);
/* OS reason for the latched failure, "" when none. */
const char *WavFileSink_error(const WavFileSink *self);
size_t WavFileSink_frames_written(const WavFileSink *self);

/* Linear resample + channel remix to the sink format.  Port
 * approximation: the original drivers played samples at their
 * native rate, so exact 1:1 needs a sink at the source rate (the
 * player below can be configured that way per sound).
 * Returned buffer is caller-owned. */
PcmBuffer convert_pcm(const PcmBuffer *in, int out_rate, int out_channels);

/* Playback queue with explicit-clock (timer) semantics mirroring
 * the original's async sndPlaySound: enqueue() in Replace mode
 * stops the current sound (MMSYSTEM behaviour); Queue mode appends.
 * advance_time_ms() is called from the platform timer and writes
 * exactly the frames that elapsed to the sink -- no threads, fully
 * deterministic under the headless/manual clock. */
typedef enum {
    SoundPlayMode_Replace,
    SoundPlayMode_Queue
} SoundPlayMode;
typedef struct {
    PcmBuffer *data;
    size_t size, cap;
} PcmBufferVec;
typedef struct {
    PcmSink *sink_;       /* not owned */
    PcmBufferVec queue_;  /* already in sink format; [queue_head_..]
                           * are live (was std::deque pop_front) */
    size_t queue_head_;
    size_t offset_;     /* frames into queue_.data[queue_head_] */
    uint64_t remainder_; /* sub-frame time carry (rate units) */
    uint64_t played_;
} SoundPlayer;
void SoundPlayer_init(SoundPlayer *self, PcmSink *sink);
void SoundPlayer_free(SoundPlayer *self); /* sink is not freed */
/* Copies *pcm (converting rate/channels); the caller keeps
 * ownership and must free it, mirroring the C++ by-value parameter
 * called with an lvalue. */
bool SoundPlayer_enqueue(SoundPlayer *self, const PcmBuffer *pcm,
                         SoundPlayMode mode);
/* Returns frames written to the sink during this advance. */
size_t SoundPlayer_advance_time_ms(SoundPlayer *self, uint64_t delta_ms);
void SoundPlayer_stop(SoundPlayer *self);
bool SoundPlayer_playing(const SoundPlayer *self);
size_t SoundPlayer_queued_frames(const SoundPlayer *self);
uint64_t SoundPlayer_total_frames_played(const SoundPlayer *self);
/* Drain the queue to the sink immediately (headless WAV dump /
 * test harness): advances the explicit clock until empty and
 * returns frames written.  Deterministic; the sink sees exactly
 * the queued frames, in order. */
size_t SoundPlayer_flush(SoundPlayer *self);
/* Session 31: pull up to frames into out (channels interleaved),
 * ADDING with saturation (mixing); returns frames pulled.
 * Caller zeroes out first for a clean mix. */
size_t SoundPlayer_pull_mix(SoundPlayer *self, int16_t *out,
                            size_t frames);

/* _PlayResourceSound animal-ID rate limiting, verified from
 * disassembly (sfx_trace.md): per-ID counter, first two calls
 * always play, then 1-in-16, 1-in-128, 1-in-1024.  IDs outside
 * 10001/10002/10004/10006 are not gated by this counter. */
typedef struct {
    int id;
    int count;
} SfxCountEntry;
typedef struct {
    SfxCountEntry *data;
    size_t size, cap;
} SfxCountVec;
typedef struct {
    SfxCountVec counts_;
} SfxRateLimiter;
void SfxRateLimiter_init(SfxRateLimiter *self);
void SfxRateLimiter_free(SfxRateLimiter *self);
bool SfxRateLimiter_should_play(SfxRateLimiter *self, int id);
void SfxRateLimiter_reset(SfxRateLimiter *self);
int SfxRateLimiter_count_for(const SfxRateLimiter *self, int id);
/* Playback rate for an SFX id.  `qrand_value` is the caller's
 * QRand(n) result (jitter ranges in sfx_trace.md); mm_sound selects
 * the MMSYSTEM branch rates vs the small SBPro/DSOUND values.
 * Returns 0 for unreachable/unknown ids (10005 returns immediately
 * in the original). */
int sfx_rate_for_id(int id, bool mm_sound, int qrand_value);

/* Session 11: one-call SFX playback path, the headless-verifiable
 * form of _PlayResourceSound (sfx_trace.md): looks up id
 * 10000..10010 (10005 is unreachable in the original and returns
 * false here even though WINGALF index 21 exists), optionally
 * applies the animal-ID rate limiter (limiter may be NULL), decodes
 * the caller-loaded WINGALF payload (payload_type 5 = DPCM at the
 * id's rate for mm_sound/qrand_value, 51 = snd at its header rate),
 * and enqueues through the player -> sink path (converting to the
 * sink format).  False = dropped (unknown/unreachable id, limiter,
 * bad payload type, decode failure, empty PCM).  The caller keeps
 * ownership of the payload.  main_loop.c currently inlines the
 * equivalent steps; this is the shared, tested form. */
bool SoundPlayer_enqueue_sfx_id(SoundPlayer *self, int id,
                                int payload_type, SoundByteSpan payload,
                                bool mm_sound, int qrand_value,
                                SfxRateLimiter *limiter,
                                SoundPlayMode mode);

/* Legacy SOUND voice notes (PC-speaker/MIDI path) rendered to PCM.
 * value is a MIDI note number (0 = rest, hypothesis from
 * _ProcessMidiCommand usage); length is in 1/32-note units at
 * `tempo_bpm` quarter-notes/minute and cdots adds dotted-note
 * extension (each dot adds half the previous value) -- both
 * labelled hypothesis, configurable, oracle-unverified.  Square
 * wave at modest amplitude, mono.  Returned buffer is caller-owned. */
typedef struct {
    int voice, value, length, cdots;
} VoiceNoteSpec;
typedef struct {
    const VoiceNoteSpec *data;
    size_t size;
} VoiceNoteSpecSpan;
PcmBuffer voice_notes_to_pcm(VoiceNoteSpecSpan notes, int sample_rate,
                             int tempo_bpm);

#endif /* SIMLIFE_SOUND_H */
