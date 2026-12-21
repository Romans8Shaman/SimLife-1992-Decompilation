/* SDL audio-device PCM sink (session 7): the first real device
 * output backend for SoundPlayer (session 5 added the PcmSink seam
 * + Memory/WavFile headless sinks; session 6 installed SDL2 and
 * proved the SDL window backend).
 *
 * Compiled into simlife_platform, which is where CMake links SDL
 * (SIMLIFE_HAVE_SDL / SIMLIFE_SDL_MAJOR, same guards as
 * platform.c).  Without SDL, sdl_audio_available() is false and
 * create_sdl_pcm_sink() returns NULL; headless sinks remain.
 *
 * Behaviour:
 *  * Opens the default playback device, S16 interleaved, via
 *    SDL_OpenAudioDevice + SDL_QueueAudio (SDL2) or an
 *    SDL_AudioStream bound to the default device (SDL3).  No
 *    callback thread touches game state: write() queues frames
 *    the SoundPlayer's explicit clock has already released, so
 *    headless/manual-clock determinism is unchanged; the device
 *    consumes asynchronously from there.
 *  * If the device grants a different rate/channel count (SDL2
 *    ALLOW_FREQUENCY/CHANNELS_CHANGE), sample_rate()/channels()
 *    report the obtained format and SoundPlayer converts to it.
 *    SDL3 streams convert internally, so the requested format is
 *    reported.
 *  * write() refuses (returns false) once more than
 *    max_queued_frames are queued, bounding latency/memory if the
 *    producer outruns the device; clear() drops queued audio
 *    (the Replace-mode stop the original's sndPlaySound did).
 *  * SDL subsystem lifetime: the sink SDL_InitSubSystem(AUDIO)s
 *    and QuitSubSystems on close.  The SDL window backend calls
 *    SDL_Quit() in its destructor, so close the sink before
 *    destroying an SDL Platform (documented ordering, main.c
 *    integration is the coordinator's).
 *  * Headless verification: with SDL_AUDIODRIVER=dummy the device
 *    opens and consumes silently; tests/expansion_test uses that
 *    plus WavFileSink byte checks.  Dummy-driver consumption
 *    timing is not sample-exact and is not claimed as such.
 *
 * C form: SdlPcmSink embeds PcmSink first (see sound.h); heap
 * instances from create_sdl_pcm_sink() are released with
 * PcmSink_destroy(SdlPcmSink_as_sink(sink)) or SdlPcmSink_destroy().
 * Stack instances use SdlPcmSink_init / SdlPcmSink_free.
 */
#ifndef SIMLIFE_AUDIO_SDL_H
#define SIMLIFE_AUDIO_SDL_H

#include "c_util.h"
#include "sound.h"

bool sdl_audio_available(void);

typedef struct {
    PcmSink sink;
    int rate_, channels_;
    size_t max_queued_frames_;
    size_t frames_written_;
    bool device_open_;
    bool subsystem_init_;
    SlString error_;
    /* SDL_AudioDeviceID (SDL2) / SDL_AudioStream* (SDL3), kept
     * opaque so this header needs no SDL include. */
    uintptr_t device_;
    void *stream_;
} SdlPcmSink;
/* Opens the device immediately; check SdlPcmSink_ok / _error.
 * max_queued_frames 0 = default (2 seconds at sample_rate). */
void SdlPcmSink_init(SdlPcmSink *self, int sample_rate, int channels,
                     size_t max_queued_frames);
void SdlPcmSink_free(SdlPcmSink *self); /* closes, as the dtor did */
void SdlPcmSink_destroy(SdlPcmSink *self); /* heap only, NULL-safe */
static inline PcmSink *SdlPcmSink_as_sink(SdlPcmSink *self) {
    return &self->sink;
}
bool SdlPcmSink_ok(const SdlPcmSink *self);
const char *SdlPcmSink_error(const SdlPcmSink *self);
int SdlPcmSink_sample_rate(const SdlPcmSink *self);
int SdlPcmSink_channels(const SdlPcmSink *self);
bool SdlPcmSink_write(SdlPcmSink *self, PcmFrameSpan frames);
void SdlPcmSink_clear(SdlPcmSink *self); /* drop queued, keep open */
void SdlPcmSink_set_paused(SdlPcmSink *self, bool paused);
size_t SdlPcmSink_queued_frames(const SdlPcmSink *self);
size_t SdlPcmSink_frames_written(const SdlPcmSink *self);
void SdlPcmSink_close(SdlPcmSink *self); /* idempotent */

/* NULL when SDL was not compiled in or the device failed to open
 * (error filled when non-NULL; caller-owned SlString contents --
 * initialise it first, sl_string_free when done). */
SdlPcmSink *create_sdl_pcm_sink(int sample_rate, int channels,
                                SlString *error);

#endif /* SIMLIFE_AUDIO_SDL_H */
