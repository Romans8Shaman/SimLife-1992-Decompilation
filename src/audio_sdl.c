/* SDL audio sink; see audio_sdl.h.  SDL is a C API, so the guarded
 * code below is plain C17; it is compiled only with SIMLIFE_HAVE_SDL. */
#include "audio_sdl.h"

#ifdef SIMLIFE_HAVE_SDL
#define SDL_MAIN_HANDLED 1
#if SIMLIFE_SDL_MAJOR >= 3
#include <SDL3/SDL.h>
#else
#include <SDL.h>
#endif
#endif

bool sdl_audio_available(void) {
#ifdef SIMLIFE_HAVE_SDL
    return true;
#else
    return false;
#endif
}

static int sdl_sample_rate(PcmSink *self) {
    return SdlPcmSink_sample_rate((const SdlPcmSink *)self->impl);
}
static int sdl_channels(PcmSink *self) {
    return SdlPcmSink_channels((const SdlPcmSink *)self->impl);
}
static bool sdl_write(PcmSink *self, PcmFrameSpan frames) {
    return SdlPcmSink_write((SdlPcmSink *)self->impl, frames);
}
static void sdl_destroy(PcmSink *self) {
    SdlPcmSink_destroy((SdlPcmSink *)self->impl);
}
static const PcmSinkVTable kSdlPcmSinkVTable = {
    sdl_sample_rate, sdl_channels, sdl_write, sdl_destroy};

void SdlPcmSink_init(SdlPcmSink *self, int sample_rate, int channels,
                     size_t max_queued_frames) {
    self->sink.vtable = &kSdlPcmSinkVTable;
    self->sink.impl = self;
    self->rate_ = sample_rate;
    self->channels_ = channels;
    /* Validate before any arithmetic on the values (hunt 3:
     * sample_rate == INT_MAX overflowed sample_rate * 2, signed
     * UB, before the old check ran) and compute the default cap
     * in size_t. */
    self->max_queued_frames_ =
        max_queued_frames != 0
            ? max_queued_frames
            : (sample_rate > 0 ? (size_t)sample_rate * 2u : 44100u);
    self->frames_written_ = 0;
    self->device_open_ = false;
    self->subsystem_init_ = false;
    sl_string_init(&self->error_);
    self->device_ = 0;
    self->stream_ = NULL;
    if (sample_rate <= 0 || channels <= 0 || channels > 8) {
        sl_string_assign(&self->error_,
                         "invalid sample rate / channel count");
        return;
    }
#ifdef SIMLIFE_HAVE_SDL
    SDL_SetMainReady();
    if (
#if SIMLIFE_SDL_MAJOR >= 3
        !SDL_InitSubSystem(SDL_INIT_AUDIO)
#else
        SDL_InitSubSystem(SDL_INIT_AUDIO) != 0
#endif
    ) {
        sl_string_assign(&self->error_, SDL_GetError());
        return;
    }
    self->subsystem_init_ = true;
#if SIMLIFE_SDL_MAJOR >= 3
    {
        SDL_AudioSpec spec;
        SDL_AudioStream *stream;
        memset(&spec, 0, sizeof spec);
        spec.format = SDL_AUDIO_S16;
        spec.channels = channels;
        spec.freq = sample_rate;
        stream = SDL_OpenAudioDeviceStream(
            SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
        if (stream == NULL) {
            sl_string_assign(&self->error_, SDL_GetError());
            return;
        }
        self->stream_ = stream;
        self->device_ = (uintptr_t)SDL_GetAudioStreamDevice(stream);
        SDL_ResumeAudioStreamDevice(stream);
    }
#else
    {
        SDL_AudioSpec want, have;
        SDL_AudioDeviceID dev;
        memset(&want, 0, sizeof want);
        memset(&have, 0, sizeof have);
        want.freq = sample_rate;
        want.format = AUDIO_S16SYS;
        want.channels = (Uint8)channels;
        want.samples = 1024;
        want.callback = NULL; /* queue mode */
        dev = SDL_OpenAudioDevice(NULL, 0, &want, &have,
                                  SDL_AUDIO_ALLOW_FREQUENCY_CHANGE |
                                      SDL_AUDIO_ALLOW_CHANNELS_CHANGE);
        if (dev == 0) {
            sl_string_assign(&self->error_, SDL_GetError());
            return;
        }
        self->device_ = (uintptr_t)dev;
        self->rate_ = have.freq;
        self->channels_ = have.channels;
        SDL_PauseAudioDevice(dev, 0);
    }
#endif
    self->device_open_ = true;
#else
    (void)max_queued_frames;
    sl_string_assign(&self->error_, "SDL not compiled in");
#endif
}

void SdlPcmSink_free(SdlPcmSink *self) {
    SdlPcmSink_close(self);
    sl_string_free(&self->error_);
}
void SdlPcmSink_destroy(SdlPcmSink *self) {
    if (!self) return;
    SdlPcmSink_free(self);
    free(self);
}
bool SdlPcmSink_ok(const SdlPcmSink *self) { return self->device_open_; }
const char *SdlPcmSink_error(const SdlPcmSink *self) {
    return sl_string_cstr(&self->error_);
}
int SdlPcmSink_sample_rate(const SdlPcmSink *self) { return self->rate_; }
int SdlPcmSink_channels(const SdlPcmSink *self) { return self->channels_; }
size_t SdlPcmSink_frames_written(const SdlPcmSink *self) {
    return self->frames_written_;
}

void SdlPcmSink_close(SdlPcmSink *self) {
#ifdef SIMLIFE_HAVE_SDL
    if (self->device_open_) {
#if SIMLIFE_SDL_MAJOR >= 3
        if (self->stream_ != NULL)
            SDL_DestroyAudioStream((SDL_AudioStream *)self->stream_);
#else
        SDL_CloseAudioDevice((SDL_AudioDeviceID)self->device_);
#endif
        self->device_open_ = false;
        self->stream_ = NULL;
        self->device_ = 0;
    }
    if (self->subsystem_init_) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        self->subsystem_init_ = false;
    }
#else
    (void)self;
#endif
}

bool SdlPcmSink_write(SdlPcmSink *self, PcmFrameSpan frames) {
    size_t n_frames;
    if (!self->device_open_ || self->channels_ <= 0) return false;
    n_frames = frames.size / (size_t)self->channels_;
    if (n_frames == 0) return true;
    /* Overflow-safe cap check (hunt 3): queued + n_frames could
     * wrap size_t, and the byte count below truncated to int --
     * a 2^31+100-frame write was accepted, queued 100 frames and
     * counted 2.1G written.  Reject anything SDL cannot take. */
    if (n_frames > self->max_queued_frames_ ||
        SdlPcmSink_queued_frames(self) >
            self->max_queued_frames_ - n_frames)
        return false;
    if (n_frames > (size_t)INT32_MAX /
                       ((size_t)self->channels_ * sizeof(int16_t)))
        return false;
#ifdef SIMLIFE_HAVE_SDL
    {
        int bytes = (int)(n_frames * (size_t)self->channels_ *
                          sizeof(int16_t));
#if SIMLIFE_SDL_MAJOR >= 3
        if (!SDL_PutAudioStreamData((SDL_AudioStream *)self->stream_,
                                    frames.data, bytes)) {
            sl_string_assign(&self->error_, SDL_GetError());
            return false;
        }
#else
        if (SDL_QueueAudio((SDL_AudioDeviceID)self->device_, frames.data,
                           (Uint32)bytes) != 0) {
            sl_string_assign(&self->error_, SDL_GetError());
            return false;
        }
#endif
    }
    self->frames_written_ += n_frames;
    return true;
#else
    return false;
#endif
}

void SdlPcmSink_clear(SdlPcmSink *self) {
#ifdef SIMLIFE_HAVE_SDL
    if (!self->device_open_) return;
#if SIMLIFE_SDL_MAJOR >= 3
    SDL_ClearAudioStream((SDL_AudioStream *)self->stream_);
#else
    SDL_ClearQueuedAudio((SDL_AudioDeviceID)self->device_);
#endif
#else
    (void)self;
#endif
}

void SdlPcmSink_set_paused(SdlPcmSink *self, bool paused) {
#ifdef SIMLIFE_HAVE_SDL
    if (!self->device_open_) return;
#if SIMLIFE_SDL_MAJOR >= 3
    if (paused)
        SDL_PauseAudioStreamDevice((SDL_AudioStream *)self->stream_);
    else
        SDL_ResumeAudioStreamDevice((SDL_AudioStream *)self->stream_);
#else
    SDL_PauseAudioDevice((SDL_AudioDeviceID)self->device_, paused ? 1 : 0);
#endif
#else
    (void)self;
    (void)paused;
#endif
}

size_t SdlPcmSink_queued_frames(const SdlPcmSink *self) {
#ifdef SIMLIFE_HAVE_SDL
    int bytes;
    if (!self->device_open_ || self->channels_ <= 0) return 0;
#if SIMLIFE_SDL_MAJOR >= 3
    bytes = SDL_GetAudioStreamQueued((SDL_AudioStream *)self->stream_);
#else
    bytes = (int)SDL_GetQueuedAudioSize((SDL_AudioDeviceID)self->device_);
#endif
    if (bytes <= 0) return 0;
    return (size_t)bytes /
           ((size_t)self->channels_ * sizeof(int16_t));
#else
    (void)self;
    return 0;
#endif
}

SdlPcmSink *create_sdl_pcm_sink(int sample_rate, int channels,
                                SlString *error) {
    SdlPcmSink *sink = (SdlPcmSink *)sl_malloc(sizeof *sink);
    SdlPcmSink_init(sink, sample_rate, channels, 0);
    if (!SdlPcmSink_ok(sink)) {
        if (error) sl_string_assign(error, SdlPcmSink_error(sink));
        SdlPcmSink_destroy(sink);
        return NULL;
    }
    return sink;
}
