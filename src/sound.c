/* Sampled-sound decoding -- see sound.h and notes/shim_backend.md. */
#include "sound.h"

void PcmBuffer_init(PcmBuffer *self) {
    self->sample_rate = 0;
    self->channels = 1;
    SL_VEC_INIT(self->samples);
}
void PcmBuffer_free(PcmBuffer *self) {
    SL_VEC_FREE(self->samples);
    self->sample_rate = 0;
    self->channels = 1;
}
void PcmBuffer_assign(PcmBuffer *dst, const PcmBuffer *src) {
    if (dst == src) return;
    dst->sample_rate = src->sample_rate;
    dst->channels = src->channels;
    SL_VEC_ASSIGN(dst->samples, src->samples);
}
void SoundDecodeResult_init(SoundDecodeResult *self) {
    self->ok = false;
    sl_string_init(&self->error);
    PcmBuffer_init(&self->pcm);
    sl_bytes_init(&self->u8);
    self->rate_fixed = 0;
    self->trailing_bytes = 0;
    self->offset_corrected = false;
}
void SoundDecodeResult_free(SoundDecodeResult *self) {
    sl_string_free(&self->error);
    PcmBuffer_free(&self->pcm);
    sl_bytes_free(&self->u8);
    self->ok = false;
    self->rate_fixed = 0;
    self->trailing_bytes = 0;
    self->offset_corrected = false;
}

static uint16_t be16(const uint8_t *p) {
    return (uint16_t)((p[0] << 8) | p[1]);
}
static uint32_t be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}
static int16_t pcm16_from_u8(uint8_t v) {
    return (int16_t)(((int)v - 128) * 256);
}
static SoundDecodeResult fail(const char *msg) {
    SoundDecodeResult r;
    SoundDecodeResult_init(&r);
    sl_string_assign(&r.error, msg);
    return r;
}

static void put_u16le(SlBytes *out, uint16_t v) {
    sl_bytes_push(out, (uint8_t)(v & 0xff));
    sl_bytes_push(out, (uint8_t)(v >> 8));
}
static void put_u32le(SlBytes *out, uint32_t v) {
    int i;
    for (i = 0; i < 4; ++i) sl_bytes_push(out, (uint8_t)(v >> (8 * i)));
}
static void put_tag(SlBytes *out, const char *tag) {
    int i;
    for (i = 0; i < 4; ++i) sl_bytes_push(out, (uint8_t)tag[i]);
}
static SlBytes wav_wrap(int channels, int rate, int bits,
                        const uint8_t *data, size_t data_bytes) {
    SlBytes out;
    uint16_t block_align;
    sl_bytes_init(&out);
    /* Session-19 hunt 5: channels/rate = INT_MAX overflowed the block-align
     * and byte-rate products.  The port's sinks are 1..8 channels
     * at <=192 kHz (audio_sdl.c validates the same bounds); a WAV
     * header also cannot describe >4 GiB of data.  Reject rather
     * than wrap: callers already treat empty as failure. */
    if (channels < 1 || channels > 8 || rate < 1 || rate > 192000 ||
        data_bytes > (size_t)0xfffffff0u)
        return out;
    block_align = (uint16_t)(channels * (bits / 8));
    put_tag(&out, "RIFF");
    put_u32le(&out, (uint32_t)(36 + data_bytes));
    put_tag(&out, "WAVE");
    put_tag(&out, "fmt ");
    put_u32le(&out, 16);
    put_u16le(&out, 1); /* PCM */
    put_u16le(&out, (uint16_t)channels);
    put_u32le(&out, (uint32_t)rate);
    put_u32le(&out, (uint32_t)(rate * block_align));
    put_u16le(&out, block_align);
    put_u16le(&out, (uint16_t)bits);
    put_tag(&out, "data");
    put_u32le(&out, (uint32_t)data_bytes);
    sl_bytes_append(&out, data, data_bytes);
    if (data_bytes & 1) sl_bytes_push(&out, 0); /* RIFF word alignment */
    return out;
}
static bool write_bytes(const char *path, const SlBytes *bytes) {
    if (bytes->size == 0) return false;
    /* Atomic: a disk-full must not truncate an existing WAV. */
    return sl_write_file_atomic(path, bytes->data, bytes->size);
}

/* Parsed standard/extended SoundHeader fields we need. */
typedef struct {
    uint32_t length; /* samples (std) -- bytes at 8-bit */
    uint32_t rate_fixed;
    uint32_t loop_start, loop_end;
    int encode;
    int base_freq;
    int channels;
    int sample_bits;
    size_t data_offset; /* from resource start */
    uint32_t frames;    /* extended header only */
} SndHeader;

static bool parse_snd_header(SoundByteSpan p, size_t off, SndHeader *h,
                             SlString *err) {
    const uint8_t *q;
    if (off + 22 > p.size) {
        sl_string_assign(err, "sound header truncated");
        return false;
    }
    q = p.data + off;
    /* q+0 samplePtr: 0 in resources; a nonzero value would be a stale
     * Mac pointer, not usable -- the disc data has 0 here. */
    h->length = be32(q + 4);
    h->rate_fixed = be32(q + 8);
    h->loop_start = be32(q + 12);
    h->loop_end = be32(q + 16);
    h->encode = q[20];
    h->base_freq = q[21];
    h->data_offset = off + 22;
    if (h->encode == 0x00) { /* standard header, mono 8-bit */
        h->channels = 1;
        h->sample_bits = 8;
        h->frames = h->length;
        return true;
    }
    if (h->encode == 0xfe) { /* extended header */
        /* Layout after the 22-byte common part: numFrames u32,
         * AIFFSampleRate 80-bit, markerChunk ptr, instrumentChunk
         * ptr, AESRecording u32, sampleSize u16, futureUse1-4 u32 x4.
         * Channels/samplePtr share the first fields differently:
         * samplePtr u32, numChannels u32, rate, loops, encode, base. */
        if (off + 64 > p.size) {
            sl_string_assign(err, "extended sound header truncated");
            return false;
        }
        h->channels = (int)be32(q + 4);
        h->frames = be32(q + 22);
        h->sample_bits = be16(q + 48);
        h->data_offset = off + 64;
        if (h->channels < 1 || h->channels > 2 ||
            (h->sample_bits != 8 && h->sample_bits != 16)) {
            sl_string_assign(
                err, "extended sound header: unsupported channels/bits");
            return false;
        }
        return true;
    }
    if (h->encode == 0xff) {
        sl_string_assign(err,
                         "compressed sound header (encode 0xff) not supported");
        return false;
    }
    sl_string_assign(err, "unknown sound header encode byte");
    return false;
}

/* A header candidate is plausible when its declared sample bytes fit
 * in the resource (allowing a few trailing bytes, as on disc) and
 * the rate/encode fields are sane.  Used to detect the one disc
 * resource whose command offset does not point at its header. */
static bool header_plausible(SoundByteSpan p, size_t off) {
    SndHeader h;
    SlString err;
    bool ok;
    memset(&h, 0, sizeof h);
    h.channels = 1;
    h.sample_bits = 8;
    sl_string_init(&err);
    ok = parse_snd_header(p, off, &h, &err);
    sl_string_free(&err);
    if (!ok) return false;
    if (h.rate_fixed == 0) return false;
    /* uint64: frames*channels*bytes can wrap size_t on 32-bit. */
    {
        uint64_t need64 = (uint64_t)h.frames * (uint64_t)h.channels *
                          (uint64_t)(h.sample_bits / 8);
        return need64 > 0 &&
               (uint64_t)h.data_offset + need64 <= (uint64_t)p.size;
    }
}

SoundDecodeResult decode_dpcm_type5(SoundByteSpan payload, int rate) {
    SoundDecodeResult r;
    int acc = 0x80;
    size_t i;
    if (payload.size < 16)
        return fail("type5 payload shorter than 16-byte delta table");
    SoundDecodeResult_init(&r);
    r.ok = true;
    r.pcm.sample_rate = rate > 0 ? rate : kDefaultRate;
    r.pcm.channels = 1;
    /* Saturate: rate > 65535 used to wrap the 16.16 field. */
    r.rate_fixed = r.pcm.sample_rate > 65535
                       ? 0xffffffffu
                       : (uint32_t)r.pcm.sample_rate << 16;
    SL_VEC_RESERVE(r.u8, (payload.size - 16) * 2);
    for (i = 16; i < payload.size; ++i) {
        int s;
        for (s = 0; s < 2; ++s) { /* high nibble first */
            int shift = s == 0 ? 4 : 0;
            int nib = (payload.data[i] >> shift) & 0x0f;
            int delta = (int8_t)payload.data[nib];
            acc = (acc + delta) & 0xff;
            sl_bytes_push(&r.u8, (uint8_t)acc);
        }
    }
    SL_VEC_RESERVE(r.pcm.samples, r.u8.size);
    for (i = 0; i < r.u8.size; ++i)
        SL_VEC_PUSH(r.pcm.samples, pcm16_from_u8(r.u8.data[i]));
    return r;
}

SoundDecodeResult decode_snd_type51(SoundByteSpan p) {
    int format, cmd;
    size_t cmd_off = 0;
    size_t standard_header_off = 0;
    int32_t param2;
    SoundDecodeResult r;
    size_t header_off, bytes_per_frame, need, i;
    SndHeader h;
    SlString err;
    const uint8_t *data;
    if (p.size < 14) return fail("type51 payload too short");
    format = be16(p.data);
    if (format == 1) {
        /* format u16, numDataFormats u16, {dataFormat u16,
         * initOption u32}*, numCommands u16, commands... */
        int nfmt = be16(p.data + 2);
        int ncmd;
        cmd_off = 4 + (size_t)nfmt * 6;
        if (cmd_off + 2 > p.size) return fail("format1 head truncated");
        ncmd = be16(p.data + cmd_off);
        if (ncmd != 1) return fail("format1: expected exactly 1 command");
        cmd_off += 2;
        standard_header_off = cmd_off + 8;
    } else if (format == 2) {
        /* format u16, refCount i16, numCommands u16, commands... */
        int ncmd = be16(p.data + 4);
        if (ncmd != 1) return fail("format2: expected exactly 1 command");
        cmd_off = 6;
        standard_header_off = cmd_off + 8;
    } else {
        return fail("type51: not a format-1/format-2 snd resource");
    }
    if (cmd_off + 8 > p.size) return fail("sound command truncated");
    cmd = be16(p.data + cmd_off);
    param2 = (int32_t)be32(p.data + cmd_off + 4);
    /* bufferCmd 0x51 / soundCmd 0x50, each with 0x8000 data-offset flag. */
    if (cmd != 0x8050 && cmd != 0x8051)
        return fail("type51: command is not soundCmd/bufferCmd+offset");
    if (param2 < 0) return fail("type51: negative header offset");

    SoundDecodeResult_init(&r);
    header_off = (size_t)param2;
    if (!header_plausible(p, header_off)) {
        /* Disc evidence: index 17 (format 2) carries param2=20 while
         * its valid header sits at the standard offset 14 -- a
         * converter bug in the original data, preserved here as a
         * flagged correction rather than a hard failure. */
        if (header_plausible(p, standard_header_off)) {
            header_off = standard_header_off;
            r.offset_corrected = true;
        } else {
            SoundDecodeResult_free(&r);
            return fail("type51: no plausible sound header at command "
                        "offset or standard position");
        }
    }
    memset(&h, 0, sizeof h);
    h.channels = 1;
    h.sample_bits = 8;
    sl_string_init(&err);
    if (!parse_snd_header(p, header_off, &h, &err)) {
        SoundDecodeResult out = fail(sl_string_cstr(&err));
        sl_string_free(&err);
        SoundDecodeResult_free(&r);
        return out;
    }
    sl_string_free(&err);
    bytes_per_frame = (size_t)h.channels * (size_t)(h.sample_bits / 8);
    if ((uint64_t)h.frames * (uint64_t)bytes_per_frame >
        (uint64_t)p.size) {
        SoundDecodeResult_free(&r);
        return fail("type51: declared samples run past end of resource");
    }
    need = (size_t)h.frames * bytes_per_frame;
    if (h.data_offset + need > p.size) {
        SoundDecodeResult_free(&r);
        return fail("type51: declared samples run past end of resource");
    }

    r.ok = true;
    r.rate_fixed = h.rate_fixed;
    /* Session-19 hunt 5: (rate_fixed + 0x8000) wrapped in uint32, so a
     * crafted rate near 0xffffffff decoded at rate 0; a tiny
     * rate_fixed also rounded to 0.  Round in uint64 and keep
     * the PCM rate >= 1 (rate_fixed stays exact). */
    r.pcm.sample_rate =
        (int)(((uint64_t)h.rate_fixed + 0x8000u) >> 16);
    if (r.pcm.sample_rate < 1) r.pcm.sample_rate = 1;
    r.pcm.channels = h.channels;
    r.trailing_bytes = p.size - (h.data_offset + need);
    data = p.data + h.data_offset;
    if (h.sample_bits == 8) {
        sl_bytes_append(&r.u8, data, need);
        SL_VEC_RESERVE(r.pcm.samples, need);
        for (i = 0; i < r.u8.size; ++i)
            SL_VEC_PUSH(r.pcm.samples, pcm16_from_u8(r.u8.data[i]));
    } else { /* 16-bit big-endian signed */
        SL_VEC_RESERVE(r.pcm.samples, need / 2);
        for (i = 0; i + 1 < need; i += 2)
            SL_VEC_PUSH(r.pcm.samples, (int16_t)be16(data + i));
    }
    return r;
}

SlBytes wav_bytes_pcm16(const PcmBuffer *pcm) {
    SlBytes data, out;
    size_t i;
    sl_bytes_init(&data);
    SL_VEC_RESERVE(data, pcm->samples.size * 2);
    for (i = 0; i < pcm->samples.size; ++i)
        put_u16le(&data, (uint16_t)pcm->samples.data[i]);
    out = wav_wrap(pcm->channels, pcm->sample_rate, 16, data.data,
                   data.size);
    sl_bytes_free(&data);
    return out;
}
SlBytes wav_bytes_u8(SoundByteSpan u8, int sample_rate, int channels) {
    return wav_wrap(channels, sample_rate, 8, u8.data, u8.size);
}
bool write_wav_pcm16(const char *path, const PcmBuffer *pcm) {
    SlBytes bytes = wav_bytes_pcm16(pcm);
    bool ok = write_bytes(path, &bytes);
    sl_bytes_free(&bytes);
    return ok;
}
bool write_wav_u8(const char *path, SoundByteSpan u8, int sample_rate,
                  int channels) {
    SlBytes bytes = wav_bytes_u8(u8, sample_rate, channels);
    bool ok = write_bytes(path, &bytes);
    sl_bytes_free(&bytes);
    return ok;
}

uint64_t bytes_checksum_fnv1a64(SoundByteSpan bytes) {
    uint64_t hash = 14695981039346656037ull; /* FNV offset basis */
    size_t i;
    for (i = 0; i < bytes.size; ++i) {
        hash ^= bytes.data[i];
        hash *= 1099511628211ull; /* FNV prime */
    }
    return hash;
}
uint64_t pcm_checksum_fnv1a64(const PcmBuffer *pcm) {
    uint64_t hash = 14695981039346656037ull;
    uint32_t fields[2];
    size_t i;
    int f, b;
    fields[0] = (uint32_t)pcm->sample_rate;
    fields[1] = (uint32_t)pcm->channels;
    for (f = 0; f < 2; ++f)
        for (b = 0; b < 4; ++b) {
            hash ^= (fields[f] >> (8 * b)) & 0xffu;
            hash *= 1099511628211ull;
        }
    for (i = 0; i < pcm->samples.size; ++i) {
        uint16_t v = (uint16_t)pcm->samples.data[i];
        hash ^= v & 0xffu;
        hash *= 1099511628211ull;
        hash ^= v >> 8;
        hash *= 1099511628211ull;
    }
    return hash;
}

bool sfx_info_for_id(int id, SfxInfo *out) {
    /* sfx_trace.md table: id, type, MMSYSTEM base rate (0 = default). */
    static const struct {
        int id, type, base;
    } kTable[] = {
        {10000, 121, 0x1000}, {10001, 126, 0},      {10002, 123, 0x1200},
        {10003, 121, 0x1600}, {10004, 125, 0x1000}, {10005, 0, 0},
        {10006, 124, 0},      {10007, 122, 0},      {10008, 121, 0},
        {10009, 121, 0},      {10010, 121, 0},
    };
    size_t i;
    for (i = 0; i < sizeof kTable / sizeof kTable[0]; ++i) {
        if (kTable[i].id != id) continue;
        if (out) {
            out->id = id;
            out->index = id - 9984;
            out->type = kTable[i].type;
            out->base_rate = kTable[i].base;
            out->reachable = id != 10005;
        }
        return true;
    }
    return false;
}

/* --- session 5: sinks, player, rate limiter, voice notes --- */
static int16_t clamp16(int v) {
    return (int16_t)sl_max_i(-32768, sl_min_i(32767, v));
}

int PcmSink_sample_rate(PcmSink *self) {
    return self ? self->vtable->sample_rate(self) : 0;
}
int PcmSink_channels(PcmSink *self) {
    return self ? self->vtable->channels(self) : 0;
}
bool PcmSink_write(PcmSink *self, PcmFrameSpan frames) {
    return self ? self->vtable->write(self, frames) : false;
}
void PcmSink_destroy(PcmSink *self) {
    if (self) self->vtable->destroy(self);
}

/* NullSink */
static int null_sample_rate(PcmSink *self) {
    return NullSink_sample_rate((const NullSink *)self->impl);
}
static int null_channels(PcmSink *self) {
    return NullSink_channels((const NullSink *)self->impl);
}
static bool null_write(PcmSink *self, PcmFrameSpan frames) {
    return NullSink_write((NullSink *)self->impl, frames);
}
static void null_destroy(PcmSink *self) {
    NullSink_free((NullSink *)self->impl);
    free(self->impl);
}
static const PcmSinkVTable kNullSinkVTable = {
    null_sample_rate, null_channels, null_write, null_destroy};
void NullSink_init(NullSink *self, int rate, int channels) {
    self->sink.vtable = &kNullSinkVTable;
    self->sink.impl = self;
    self->rate_ = rate;
    self->channels_ = channels;
    self->frames_written_ = 0;
}
void NullSink_free(NullSink *self) { (void)self; }
PcmSink *NullSink_create(int rate, int channels) {
    NullSink *self = (NullSink *)sl_malloc(sizeof *self);
    NullSink_init(self, rate, channels);
    return &self->sink;
}
int NullSink_sample_rate(const NullSink *self) { return self->rate_; }
int NullSink_channels(const NullSink *self) { return self->channels_; }
bool NullSink_write(NullSink *self, PcmFrameSpan frames) {
    self->frames_written_ +=
        self->channels_ > 0 ? frames.size / (size_t)self->channels_ : 0;
    return true;
}
size_t NullSink_frames_written(const NullSink *self) {
    return self->frames_written_;
}

/* MemorySink */
static int memory_sample_rate(PcmSink *self) {
    return MemorySink_sample_rate((const MemorySink *)self->impl);
}
static int memory_channels(PcmSink *self) {
    return MemorySink_channels((const MemorySink *)self->impl);
}
static bool memory_write(PcmSink *self, PcmFrameSpan frames) {
    return MemorySink_write((MemorySink *)self->impl, frames);
}
static void memory_destroy(PcmSink *self) {
    MemorySink_free((MemorySink *)self->impl);
    free(self->impl);
}
static const PcmSinkVTable kMemorySinkVTable = {
    memory_sample_rate, memory_channels, memory_write, memory_destroy};
void MemorySink_init(MemorySink *self, int rate, int channels) {
    self->sink.vtable = &kMemorySinkVTable;
    self->sink.impl = self;
    self->rate_ = rate;
    self->channels_ = channels;
    SL_VEC_INIT(self->samples_);
}
void MemorySink_free(MemorySink *self) { SL_VEC_FREE(self->samples_); }
PcmSink *MemorySink_create(int rate, int channels) {
    MemorySink *self = (MemorySink *)sl_malloc(sizeof *self);
    MemorySink_init(self, rate, channels);
    return &self->sink;
}
int MemorySink_sample_rate(const MemorySink *self) { return self->rate_; }
int MemorySink_channels(const MemorySink *self) { return self->channels_; }
bool MemorySink_write(MemorySink *self, PcmFrameSpan frames) {
    SL_VEC_RESERVE(self->samples_, self->samples_.size + frames.size);
    if (frames.size)
        memcpy(self->samples_.data + self->samples_.size, frames.data,
               frames.size * sizeof *frames.data);
    self->samples_.size += frames.size;
    return true;
}
PcmBuffer MemorySink_buffer(const MemorySink *self) {
    PcmBuffer b;
    PcmBuffer_init(&b);
    b.sample_rate = self->rate_;
    b.channels = self->channels_;
    SL_VEC_ASSIGN(b.samples, self->samples_);
    return b;
}
void MemorySink_clear(MemorySink *self) { SL_VEC_CLEAR(self->samples_); }

/* WavFileSink */
static int wav_sample_rate(PcmSink *self) {
    return WavFileSink_sample_rate((const WavFileSink *)self->impl);
}
static int wav_channels(PcmSink *self) {
    return WavFileSink_channels((const WavFileSink *)self->impl);
}
static bool wav_write(PcmSink *self, PcmFrameSpan frames) {
    return WavFileSink_write((WavFileSink *)self->impl, frames);
}
static void wav_destroy(PcmSink *self) {
    WavFileSink_free((WavFileSink *)self->impl);
    free(self->impl);
}
static const PcmSinkVTable kWavFileSinkVTable = {
    wav_sample_rate, wav_channels, wav_write, wav_destroy};
void WavFileSink_init(WavFileSink *self, const char *path, int rate,
                      int channels) {
    FILE *f;
    PcmBuffer empty;
    SlBytes header;
    self->sink.vtable = &kWavFileSinkVTable;
    self->sink.impl = self;
    sl_string_init(&self->path_);
    sl_string_assign(&self->path_, path);
    sl_temp_sibling_init(&self->tmp_);
    sl_string_init(&self->error_);
    self->rate_ = rate;
    self->channels_ = channels;
    self->file_ = NULL;
    self->frames_ = 0;
    self->closed_ok_ = false;
    if (rate < 1 || rate > 192000 || channels < 1 || channels > 8) {
        /* hunt 5: INT_MAX channels overflowed wav_wrap */
        sl_io_error(&self->error_,
                    "cannot write WAV (invalid format)", path, 0);
        return;
    }
    /* Temp sibling, not path itself: opening "wb" truncated
     * an existing WAV before the first frame was written. */
    f = sl_temp_sibling_open(path, &self->tmp_, &self->error_);
    if (!f) return;
    /* Placeholder header (44 bytes), sizes patched in close(). */
    PcmBuffer_init(&empty);
    empty.sample_rate = rate;
    empty.channels = channels;
    header = wav_bytes_pcm16(&empty);
    PcmBuffer_free(&empty);
    if (fwrite(header.data, 1, header.size, f) != header.size ||
        fflush(f) != 0) {
        sl_io_error(&self->error_, "failed writing WAV", path,
                    errno);
        sl_bytes_free(&header);
        fclose(f);
        sl_temp_sibling_discard(&self->tmp_);
        return;
    }
    sl_bytes_free(&header);
    self->file_ = f;
}
void WavFileSink_free(WavFileSink *self) {
    WavFileSink_close(self);
    sl_string_free(&self->path_);
    sl_temp_sibling_free(&self->tmp_);
    sl_string_free(&self->error_);
}
PcmSink *WavFileSink_create(const char *path, int rate, int channels) {
    WavFileSink *self = (WavFileSink *)sl_malloc(sizeof *self);
    WavFileSink_init(self, path, rate, channels);
    return &self->sink;
}
int WavFileSink_sample_rate(const WavFileSink *self) { return self->rate_; }
int WavFileSink_channels(const WavFileSink *self) { return self->channels_; }
bool WavFileSink_write(WavFileSink *self, PcmFrameSpan frames) {
    SlBytes bytes;
    FILE *f;
    size_t i;
    /* A latched failure stays failed: appending after a
     * partial chunk would misalign every later sample, and
     * the header must never claim unwritten frames. */
    if (!self->file_ || !sl_string_empty(&self->error_))
        return false;
    sl_bytes_init(&bytes);
    SL_VEC_RESERVE(bytes, frames.size * 2);
    for (i = 0; i < frames.size; ++i)
        put_u16le(&bytes, (uint16_t)frames.data[i]);
    f = (FILE *)self->file_;
    if (bytes.size > 0 &&
        fwrite(bytes.data, 1, bytes.size, f) != bytes.size) {
        sl_io_error(&self->error_, "failed writing WAV",
                    sl_string_cstr(&self->path_), errno);
        sl_bytes_free(&bytes);
        return false;
    }
    sl_bytes_free(&bytes);
    self->frames_ += self->channels_ > 0
                         ? frames.size / (size_t)self->channels_
                         : 0;
    return true;
}
static bool store32(FILE *f, uint32_t v) {
    uint8_t buf[4];
    int i;
    for (i = 0; i < 4; ++i) buf[i] = (uint8_t)(v >> (8 * i));
    return fwrite(buf, 1, 4, f) == 4;
}
bool WavFileSink_close(WavFileSink *self) {
    FILE *f;
    uint32_t data_bytes;
    bool ok;
    if (!self->file_) return self->closed_ok_;
    f = (FILE *)self->file_;
    self->file_ = NULL;
    {
        uint64_t db = (uint64_t)self->frames_ *
                      (uint64_t)(self->channels_ > 0 ? self->channels_ : 0) *
                      2u;
        if (db > 0xfffffff0u &&
            sl_string_empty(&self->error_))
            sl_io_error(&self->error_,
                        "failed writing WAV (exceeds RIFF size "
                        "limit)",
                        sl_string_cstr(&self->path_), 0);
        data_bytes = db > 0xfffffff0u ? 0xfffffff0u : (uint32_t)db;
    }
    ok = sl_string_empty(&self->error_);
    if (ok) {
        ok = fseek(f, 4, SEEK_SET) == 0;
        ok = ok && store32(f, 36 + data_bytes); /* RIFF size */
        ok = ok && fseek(f, 40, SEEK_SET) == 0;
        ok = ok && store32(f, data_bytes); /* data chunk size */
        if (ok) {
            int sync_err = sl_temp_stream_sync(f);
            if (sync_err != 0) {
                errno = sync_err;
                ok = false;
            }
        }
        if (!ok)
            sl_io_error(&self->error_, "failed writing WAV",
                        sl_string_cstr(&self->path_), errno);
    }
    if (fclose(f) != 0 && ok) {
        sl_io_error(&self->error_, "failed writing WAV",
                    sl_string_cstr(&self->path_), errno);
        ok = false;
    }
    if (ok)
        ok = sl_temp_sibling_commit(
            &self->tmp_, sl_string_cstr(&self->path_),
            &self->error_);
    if (!ok) sl_temp_sibling_discard(&self->tmp_);
    self->closed_ok_ = ok;
    return ok;
}
bool WavFileSink_ok(const WavFileSink *self) {
    return (self->file_ != NULL &&
            sl_string_empty(&self->error_)) ||
           self->closed_ok_;
}
const char *WavFileSink_error(const WavFileSink *self) {
    return sl_string_cstr(&self->error_);
}
size_t WavFileSink_frames_written(const WavFileSink *self) {
    return self->frames_;
}

static int convert_sample_at(const PcmBuffer *in, size_t frame, int ch) {
    int src_ch = sl_min_i(ch, in->channels - 1);
    if (in->channels == 1) src_ch = 0;
    return in->samples.data[frame * (size_t)in->channels + (size_t)src_ch];
}
PcmBuffer convert_pcm(const PcmBuffer *in, int out_rate, int out_channels) {
    PcmBuffer out;
    size_t in_frames, out_frames, i;
    PcmBuffer_init(&out);
    out.sample_rate = out_rate;
    out.channels = out_channels;
    /* Session-19 hunt 5: out_rate/out_channels = INT_MAX (e.g. a sink built
     * with absurd format) asked the allocator for gigabytes and
     * aborted in sl_oom instead of failing.  Bound formats to the
     * port's sink range (1..8 ch, <=192 kHz, as audio_sdl.c) and
     * the output to 2^31 samples, like the synth cap; an empty
     * buffer is the existing failure signal. */
    if (in->sample_rate < 1 || in->sample_rate > 192000 ||
        in->channels < 1 || in->channels > 8 || out_rate < 1 ||
        out_rate > 192000 || out_channels < 1 || out_channels > 8 ||
        PcmBuffer_frames(in) == 0)
        return out;
    in_frames = PcmBuffer_frames(in);
    {
        uint64_t of = ((uint64_t)in_frames * (uint64_t)out_rate +
                       (uint64_t)in->sample_rate / 2) /
                      (uint64_t)in->sample_rate;
        if (of == 0) of = 1;
        if (of > ((uint64_t)1 << 31) / (uint64_t)out_channels)
            return out;
        out_frames = (size_t)of;
    }
    SL_VEC_RESIZE(out.samples, out_frames * (size_t)out_channels);
    for (i = 0; i < out_frames; ++i) {
        /* Position in input frames, fixed-point 16.16, computed
         * as quotient+remainder so (i << 16) * rate cannot
         * overflow uint64 at the output cap (session-19 hunt 5); the result
         * is bit-identical to the old formula. */
        uint64_t scaled = (uint64_t)i * (uint64_t)in->sample_rate;
        size_t f0 = (size_t)(scaled / (uint64_t)out_rate);
        size_t f1 = sl_min_sz(f0 + 1, in_frames - 1);
        int frac = (int)((scaled % (uint64_t)out_rate) * 65536u /
                         (uint64_t)out_rate);
        int ch;
        for (ch = 0; ch < out_channels; ++ch) {
            int v;
            /* int64 product: |a1-a0| can reach 131070 (stereo sum)
             * and frac 65535, so the int product overflowed
             * (signed-overflow UB, exposed session 9 by the
             * reinstated mainloop8 disc SFX under UBSan).  The
             * interpolated value is the mathematically intended
             * one; previously overflowing samples wrapped. */
            if (in->channels == 2 && out_channels == 1) {
                int a0 = convert_sample_at(in, f0, 0) +
                         convert_sample_at(in, f0, 1);
                int a1 = convert_sample_at(in, f1, 0) +
                         convert_sample_at(in, f1, 1);
                v = (a0 + (int)(((int64_t)(a1 - a0) * frac) >> 16)) / 2;
            } else {
                int a0 = convert_sample_at(in, f0, ch);
                int a1 = convert_sample_at(in, f1, ch);
                v = a0 + (int)(((int64_t)(a1 - a0) * frac) >> 16);
            }
            out.samples.data[i * (size_t)out_channels + (size_t)ch] =
                clamp16(v);
        }
    }
    return out;
}

void SoundPlayer_init(SoundPlayer *self, PcmSink *sink) {
    self->sink_ = sink;
    SL_VEC_INIT(self->queue_);
    self->queue_head_ = 0;
    self->offset_ = 0;
    self->remainder_ = 0;
    self->played_ = 0;
}
static void player_clear_queue(SoundPlayer *self) {
    size_t i;
    for (i = 0; i < self->queue_.size; ++i)
        PcmBuffer_free(&self->queue_.data[i]);
    SL_VEC_CLEAR(self->queue_);
    self->queue_head_ = 0;
}
void SoundPlayer_free(SoundPlayer *self) {
    player_clear_queue(self);
    SL_VEC_FREE(self->queue_);
    self->sink_ = NULL;
}
bool SoundPlayer_enqueue(SoundPlayer *self, const PcmBuffer *pcm,
                         SoundPlayMode mode) {
    PcmBuffer converted;
    bool ok;
    if (!self->sink_ || PcmBuffer_frames(pcm) == 0 ||
        pcm->sample_rate <= 0)
        return false;
    converted = convert_pcm(pcm, PcmSink_sample_rate(self->sink_),
                            PcmSink_channels(self->sink_));
    if (PcmBuffer_frames(&converted) == 0) {
        PcmBuffer_free(&converted);
        return false;
    }
    if (mode == SoundPlayMode_Replace) {
        player_clear_queue(self);
        self->offset_ = 0;
        self->remainder_ = 0;
    } else if (SoundPlayer_queued_frames(self) +
                   PcmBuffer_frames(&converted) >
               (size_t)16 * 1024 * 1024) {
        /* Session-19 hunt 5: Queue mode was unbounded, so an SFX event flood
         * (the non-animal ids have no rate limiter) grew the queue
         * until the allocator aborted.  16M frames is ~12 minutes
         * at 22050 Hz -- orders beyond any song+SFX backlog the
         * frame loop can legitimately hold; excess drops. */
        PcmBuffer_free(&converted);
        return false;
    }
    /* Compact consumed prefix so the vector cannot grow unbounded.
     * Hunt 3: the fully-drained case alone is not enough -- while
     * music plays continuously the queue never empties, so every
     * enqueue appended a slot forever.  Move live entries down
     * once the consumed prefix is worth moving (entries before
     * queue_head_ were freed and re-initialised by advance). */
    if (self->queue_head_ == self->queue_.size && self->queue_head_ > 0) {
        player_clear_queue(self);
    } else if (self->queue_head_ >= 32) {
        size_t live = self->queue_.size - self->queue_head_;
        memmove(self->queue_.data,
                self->queue_.data + self->queue_head_,
                live * sizeof *self->queue_.data);
        self->queue_.size = live;
        self->queue_head_ = 0;
    }
    SL_VEC_PUSH(self->queue_, converted);
    ok = true;
    return ok;
}
size_t SoundPlayer_queued_frames(const SoundPlayer *self) {
    size_t n = 0, i;
    for (i = self->queue_head_; i < self->queue_.size; ++i)
        n += PcmBuffer_frames(&self->queue_.data[i]);
    return n >= self->offset_ ? n - self->offset_ : 0;
}
bool SoundPlayer_playing(const SoundPlayer *self) {
    return self->queue_head_ < self->queue_.size;
}
void SoundPlayer_stop(SoundPlayer *self) {
    player_clear_queue(self);
    self->offset_ = 0;
}
uint64_t SoundPlayer_total_frames_played(const SoundPlayer *self) {
    return self->played_;
}
size_t SoundPlayer_advance_time_ms(SoundPlayer *self, uint64_t delta_ms) {
    uint64_t due_units;
    size_t due, written = 0;
    int channels;
    if (!SoundPlayer_playing(self) || delta_ms == 0 || !self->sink_)
        return 0;
    channels = PcmSink_channels(self->sink_);
    if (channels < 1 || channels > 8) return 0;
    /* Frames due, with sub-frame carry so repeated small advances
     * do not drift (remainder_ is in rate*ms units).  Session-19 hunt 5:
     * delta_ms = UINT64_MAX wrapped the product; saturate, and
     * cap due at what is queued (the idle remainder resets when
     * the queue drains, so capping changes nothing audible). */
    {
        uint64_t rate = (uint64_t)PcmSink_sample_rate(self->sink_);
        if (rate == 0) return 0;
        due_units = delta_ms > (UINT64_MAX - self->remainder_) / rate
                        ? UINT64_MAX
                        : self->remainder_ + delta_ms * rate;
    }
    due = (size_t)(due_units / 1000);
    self->remainder_ = due_units % 1000;
    {
        size_t queued = SoundPlayer_queued_frames(self);
        if (due > queued) due = queued;
    }
    while (due > 0 && SoundPlayer_playing(self)) {
        PcmBuffer *front = &self->queue_.data[self->queue_head_];
        size_t avail = PcmBuffer_frames(front) - self->offset_;
        size_t take = sl_min_sz(due, avail);
        PcmFrameSpan chunk;
        chunk.data =
            front->samples.data + self->offset_ * (size_t)channels;
        chunk.size = take * (size_t)channels;
        if (!PcmSink_write(self->sink_, chunk)) break;
        written += take;
        self->played_ += take;
        due -= take;
        self->offset_ += take;
        if (self->offset_ >= PcmBuffer_frames(front)) {
            PcmBuffer_free(front);
            PcmBuffer_init(front);
            self->queue_head_++;
            self->offset_ = 0;
        }
    }
    if (!SoundPlayer_playing(self)) {
        self->remainder_ = 0; /* idle time does not bank */
        player_clear_queue(self);
    }
    return written;
}

size_t SoundPlayer_pull_mix(SoundPlayer *self, int16_t *out,
                            size_t frames) {
    if (!out || !self->sink_) return 0;
    int channels = PcmSink_channels(self->sink_);
    if (channels < 1 || channels > 8) return 0;
    size_t done = 0;
    while (done < frames && SoundPlayer_playing(self)) {
        PcmBuffer *front = &self->queue_.data[self->queue_head_];
        size_t avail = PcmBuffer_frames(front) - self->offset_;
        size_t take = sl_min_sz(frames - done, avail);
        for (size_t i = 0; i < take * (size_t)channels; ++i) {
            int32_t v = (int32_t)out[done * (size_t)channels + i] +
                front->samples.data[self->offset_ *
                                    (size_t)channels + i];
            if (v > 32767) v = 32767;
            if (v < -32768) v = -32768;
            out[done * (size_t)channels + i] = (int16_t)v;
        }
        done += take;
        self->played_ += take;
        self->offset_ += take;
        if (self->offset_ >= PcmBuffer_frames(front)) {
            PcmBuffer_free(front);
            PcmBuffer_init(front);
            self->queue_head_++;
            self->offset_ = 0;
        }
    }
    if (!SoundPlayer_playing(self)) {
        self->remainder_ = 0;
        player_clear_queue(self);
    }
    return done;
}
size_t SoundPlayer_flush(SoundPlayer *self) {
    size_t total = 0;
    while (SoundPlayer_playing(self)) {
        /* 60 s of clock per step; advance writes only what is
         * queued and idle remainder does not bank.  A sink write
         * failure stops the drain instead of spinning. */
        size_t wrote = SoundPlayer_advance_time_ms(self, 60000);
        if (wrote == 0) break;
        total += wrote;
    }
    return total;
}

void SfxRateLimiter_init(SfxRateLimiter *self) {
    SL_VEC_INIT(self->counts_);
}
void SfxRateLimiter_free(SfxRateLimiter *self) {
    SL_VEC_FREE(self->counts_);
}
bool SfxRateLimiter_should_play(SfxRateLimiter *self, int id) {
    int *slot = NULL;
    size_t i;
    int count;
    if (id != 10001 && id != 10002 && id != 10004 && id != 10006)
        return true; /* not gated by the animal counter */
    for (i = 0; i < self->counts_.size; ++i)
        if (self->counts_.data[i].id == id)
            slot = &self->counts_.data[i].count;
    if (!slot) {
        SfxCountEntry entry;
        entry.id = id;
        entry.count = 0;
        SL_VEC_PUSH(self->counts_, entry);
        slot = &self->counts_.data[self->counts_.size - 1].count;
    }
    /* Session-19 hunt 5: the counter is int; after 2^31-1 gated calls the
     * increment was signed-overflow UB.  Wrap to just below a
     * 1024 boundary so this call plays and the 1-in-1024 cadence
     * continues. */
    if (*slot >= 0x7fffffff) *slot = 0x3ff;
    count = ++*slot;
    /* Verified gating (sfx_trace.md), in the original's order. */
    if (count > 0x100 && (count & 0x3ff)) return false;
    if (count > 0x10 && (count & 0x7f)) return false;
    if (count > 2 && (count & 0xf)) return false;
    return true;
}
void SfxRateLimiter_reset(SfxRateLimiter *self) {
    SL_VEC_CLEAR(self->counts_);
}
int SfxRateLimiter_count_for(const SfxRateLimiter *self, int id) {
    size_t i;
    for (i = 0; i < self->counts_.size; ++i)
        if (self->counts_.data[i].id == id)
            return self->counts_.data[i].count;
    return 0;
}

int sfx_rate_for_id(int id, bool mm_sound, int qrand_value) {
    /* sfx_trace.md rate table.  Jitter: QRand(0x400) for
     * 10000/10002/10003, QRand(0x300) for 10004 (MM branch);
     * QRand(6)/QRand(4) on the small-rate branch.  Session-19 hunt 5: the
     * caller contract is a small QRand draw, but qrand_value =
     * INT_MAX overflowed the addition; compute in int64 and clamp
     * to a playable rate, preserving <=0 for the callers' fallback
     * when a hugely negative jitter would take the rate under. */
    int64_t base;
    switch (id) {
        case 10000:
            base = mm_sound ? 0x1000 : 0x36;
            break;
        case 10002:
            base = mm_sound ? 0x1200 : 0x39;
            break;
        case 10003:
            base = mm_sound ? 0x1600 : 0x3f;
            break;
        case 10004:
            base = mm_sound ? 0x1000 : 0x36;
            break;
        case 10001:
        case 10006:
        case 10007:
        case 10008:
        case 10009:
        case 10010:
            return kDefaultRate; /* caller passes 0, driver substitutes */
        default:
            return 0; /* 10005 unreachable, others unknown */
    }
    {
        int64_t rate = base + (int64_t)qrand_value;
        if (rate < -1) rate = -1;
        if (rate > 192000) rate = 192000;
        return (int)rate;
    }
}

bool SoundPlayer_enqueue_sfx_id(SoundPlayer *self, int id,
                                int payload_type, SoundByteSpan payload,
                                bool mm_sound, int qrand_value,
                                SfxRateLimiter *limiter,
                                SoundPlayMode mode) {
    SfxInfo info;
    SoundDecodeResult decoded;
    bool ok;
    memset(&info, 0, sizeof info);
    if (!sfx_info_for_id(id, &info) || !info.reachable) return false;
    if (limiter && !SfxRateLimiter_should_play(limiter, id))
        return false;
    if (payload_type == 5) {
        int rate = sfx_rate_for_id(id, mm_sound, qrand_value);
        if (rate <= 0) rate = info.base_rate > 0 ? info.base_rate
                                                 : kDefaultRate;
        decoded = decode_dpcm_type5(payload, rate);
    } else if (payload_type == 51) {
        decoded = decode_snd_type51(payload);
    } else {
        return false;
    }
    ok = decoded.ok &&
         SoundPlayer_enqueue(self, &decoded.pcm, mode);
    SoundDecodeResult_free(&decoded);
    return ok;
}

PcmBuffer voice_notes_to_pcm(VoiceNoteSpecSpan notes, int sample_rate,
                             int tempo_bpm) {
    PcmBuffer out;
    size_t ni;
    PcmBuffer_init(&out);
    out.sample_rate = sample_rate;
    out.channels = 1;
    if (sample_rate < 1 || sample_rate > 192000 || tempo_bpm <= 0)
        return out;
    /* length unit = 1/32 note; a quarter note (8 units) lasts
     * 60/tempo seconds, so one unit = 60/(tempo*8) seconds. */
    for (ni = 0; ni < notes.size; ++ni) {
        const VoiceNoteSpec *n = &notes.data[ni];
        /* Session-19 hunt 5: length < 0 cast to a huge size_t frame count
         * (allocator abort), cdots = INT_MAX looped ~forever
         * halving a double that underflowed to 0, and a huge
         * length/rate asked for gigabytes.  Clamp length/cdots
         * (64 dots is exact in double: further terms cannot move
         * the rounded frame count) and fail empty past the same
         * 2^31-sample cap as the synth/convert paths. */
        double units = n->length > 0 ? (double)n->length : 0.0;
        double add = units;
        double freq, frames_d;
        int semis, i;
        int cdots = n->cdots < 0 ? 0 : (n->cdots > 64 ? 64 : n->cdots);
        size_t frames, fi;
        for (i = 0; i < cdots; ++i) {
            add *= 0.5;
            units += add;
        }
        frames_d = units * 60.0 * sample_rate / (tempo_bpm * 8.0) + 0.5;
        if (!(frames_d >= 0.0) ||
            frames_d > (double)(((uint64_t)1 << 31) - out.samples.size)) {
            PcmBuffer_free(&out);
            PcmBuffer_init(&out);
            out.sample_rate = sample_rate;
            out.channels = 1;
            return out;
        }
        frames = (size_t)frames_d;
        if (n->value <= 0 || n->value > 127) {
            size_t old = out.samples.size;
            SL_VEC_RESIZE(out.samples, old + frames);
            /* resize zero-fills the new samples (silence) */
            continue;
        }
        /* MIDI note -> frequency, square wave, phase continuous
         * within the note (PC-speaker timbre approximation). */
        freq = 440.0;
        semis = n->value - 69;
        while (semis > 0) {
            freq *= 1.0594630943592953;
            --semis;
        }
        while (semis < 0) {
            freq /= 1.0594630943592953;
            ++semis;
        }
        for (fi = 0; fi < frames; ++fi) {
            double phase = (double)fi * freq / sample_rate;
            double frac = phase - (uint64_t)phase;
            SL_VEC_PUSH(out.samples, (int16_t)(frac < 0.5 ? 6000 : -6000));
        }
    }
    return out;
}
