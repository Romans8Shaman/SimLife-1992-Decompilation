/* SMF parser; see midi.h for provenance and scope. */
#include "midi.h"
#include "synth.h"

void MidiEvent_init(MidiEvent *self) {
    self->tick = 0;
    self->delta = 0;
    self->kind = MidiEventKind_Meta;
    self->channel = -1;
    self->data1 = 0;
    self->data2 = 0;
    sl_bytes_init(&self->bytes);
}
void MidiEvent_free(MidiEvent *self) { sl_bytes_free(&self->bytes); }
void MidiTrack_init(MidiTrack *self) {
    SL_VEC_INIT(self->events);
    self->end_tick = 0;
}
void MidiTrack_free(MidiTrack *self) {
    size_t i;
    for (i = 0; i < self->events.size; ++i)
        MidiEvent_free(&self->events.data[i]);
    SL_VEC_FREE(self->events);
    self->end_tick = 0;
}
void Smf_init(Smf *self) {
    self->ok = false;
    sl_string_init(&self->error);
    self->format = 0;
    self->division = 0;
    self->smpte = false;
    self->ticks_per_quarter = 0;
    SL_VEC_INIT(self->tracks);
    self->trailing_bytes = 0;
}
void Smf_free(Smf *self) {
    size_t i;
    sl_string_free(&self->error);
    for (i = 0; i < self->tracks.size; ++i)
        MidiTrack_free(&self->tracks.data[i]);
    SL_VEC_FREE(self->tracks);
    self->ok = false;
    self->format = 0;
    self->division = 0;
    self->smpte = false;
    self->ticks_per_quarter = 0;
    self->trailing_bytes = 0;
}
void MidiRenderOptions_init(MidiRenderOptions *self) {
    self->sample_rate = 22050;
    self->max_seconds = 0.0;
    self->note_amplitude = 6000;
    self->timbre_mode = 0; /* SynthTimbre_Gm */
}
void MidiRenderResult_init(MidiRenderResult *self) {
    self->ok = false;
    sl_string_init(&self->error);
    PcmBuffer_init(&self->pcm);
    self->notes_rendered = 0;
    self->duration_seconds = 0.0;
}
void MidiRenderResult_free(MidiRenderResult *self) {
    sl_string_free(&self->error);
    PcmBuffer_free(&self->pcm);
    self->ok = false;
    self->notes_rendered = 0;
    self->duration_seconds = 0.0;
}

static uint16_t be16(SoundByteSpan d, size_t o) {
    return (uint16_t)((d.data[o] << 8) | d.data[o + 1]);
}
static uint32_t be32(SoundByteSpan d, size_t o) {
    return ((uint32_t)d.data[o] << 24) | ((uint32_t)d.data[o + 1] << 16) |
           ((uint32_t)d.data[o + 2] << 8) | (uint32_t)d.data[o + 3];
}
static bool tag_is(SoundByteSpan d, size_t o, const char *tag) {
    return o + 4 <= d.size && d.data[o] == (uint8_t)tag[0] &&
           d.data[o + 1] == (uint8_t)tag[1] &&
           d.data[o + 2] == (uint8_t)tag[2] &&
           d.data[o + 3] == (uint8_t)tag[3];
}

/* VLQ at pos within [pos, end); advances pos.  Max 4 bytes (28-bit)
 * per the SMF spec. */
static bool read_vlq(SoundByteSpan d, size_t *pos, size_t end,
                     uint32_t *out) {
    uint32_t value = 0;
    int i;
    for (i = 0; i < 4; ++i) {
        uint8_t b;
        if (*pos >= end) return false;
        b = d.data[(*pos)++];
        value = (value << 7) | (b & 0x7f);
        if ((b & 0x80) == 0) {
            *out = value;
            return true;
        }
    }
    return false; /* overlong VLQ */
}

/* Takes ownership of *smf (re-initialised empty), sets the error. */
static Smf fail(Smf *smf, const char *msg) {
    Smf out;
    smf->ok = false;
    sl_string_assign(&smf->error, msg);
    out = *smf;
    Smf_init(smf);
    return out;
}

Smf parse_smf(SoundByteSpan d) {
    Smf smf;
    uint32_t header_len;
    int ntrks;
    size_t pos;
    Smf_init(&smf);
    if (d.size < 14 || !tag_is(d, 0, "MThd"))
        return fail(&smf, "missing MThd header");
    header_len = be32(d, 4);
    if (header_len < 6 || (size_t)header_len > d.size - 8)
        return fail(&smf, "bad MThd length");
    smf.format = be16(d, 8);
    ntrks = be16(d, 10);
    smf.division = be16(d, 12);
    if (smf.format > 2) return fail(&smf, "unknown SMF format");
    if (ntrks == 0) return fail(&smf, "zero tracks");
    if (smf.division == 0) return fail(&smf, "zero division");
    smf.smpte = (smf.division & 0x8000) != 0;
    smf.ticks_per_quarter = smf.smpte ? 0 : smf.division;

    pos = 8 + header_len;
    while ((int)smf.tracks.size < ntrks) {
        uint32_t chunk_len;
        size_t chunk_end, p;
        MidiTrack track;
        uint64_t tick = 0;
        int running_status = 0;
        const char *err = NULL;
        if (pos + 8 > d.size) return fail(&smf, "missing MTrk chunk");
        chunk_len = be32(d, pos + 4);
        /* Session-19 hunt 5: compare before adding, so pos+8+chunk_len cannot
         * wrap size_t on a 32-bit host. */
        if ((size_t)chunk_len > d.size - (pos + 8))
            return fail(&smf, "chunk overruns file");
        chunk_end = pos + 8 + chunk_len;
        if (!tag_is(d, pos, "MTrk")) { /* unknown chunk: skip */
            pos = chunk_end;
            continue;
        }
        MidiTrack_init(&track);
        p = pos + 8;
        while (p < chunk_end && !err) {
            uint32_t delta = 0;
            MidiEvent ev;
            uint8_t status;
            if (!read_vlq(d, &p, chunk_end, &delta)) {
                err = "bad delta-time VLQ";
                break;
            }
            tick += delta;
            if (p >= chunk_end) {
                err = "truncated event";
                break;
            }
            MidiEvent_init(&ev);
            ev.tick = tick;
            ev.delta = delta;
            status = d.data[p];
            if (status < 0x80) {
                if (running_status == 0) {
                    MidiEvent_free(&ev);
                    err = "running status with no prior status";
                    break;
                }
                status = (uint8_t)running_status;
            } else {
                ++p;
                /* Meta/sysex cancel running status (SMF spec). */
                running_status = status < 0xf0 ? status : 0;
            }
            if (status == 0xff) { /* meta */
                uint32_t len = 0;
                if (p >= chunk_end) {
                    MidiEvent_free(&ev);
                    err = "truncated meta";
                    break;
                }
                ev.kind = MidiEventKind_Meta;
                ev.data1 = d.data[p++];
                if (!read_vlq(d, &p, chunk_end, &len) ||
                    (size_t)len > chunk_end - p) {
                    MidiEvent_free(&ev);
                    err = "bad meta length";
                    break;
                }
                sl_bytes_append(&ev.bytes, d.data + p, len);
                p += len;
            } else if (status == 0xf0 || status == 0xf7) {
                uint32_t len = 0;
                ev.kind = status == 0xf0 ? MidiEventKind_SysEx
                                         : MidiEventKind_SysExEscape;
                if (!read_vlq(d, &p, chunk_end, &len) ||
                    (size_t)len > chunk_end - p) {
                    MidiEvent_free(&ev);
                    err = "bad sysex length";
                    break;
                }
                sl_bytes_append(&ev.bytes, d.data + p, len);
                p += len;
            } else if (status >= 0x80 && status < 0xf0) {
                int hi = status & 0xf0;
                int ndata = (hi == 0xc0 || hi == 0xd0) ? 1 : 2;
                ev.channel = status & 0x0f;
                if (p + (size_t)ndata > chunk_end) {
                    MidiEvent_free(&ev);
                    err = "truncated channel event";
                    break;
                }
                ev.data1 = d.data[p];
                ev.data2 = ndata == 2 ? d.data[p + 1] : 0;
                if (ev.data1 >= 0x80 || ev.data2 >= 0x80) {
                    MidiEvent_free(&ev);
                    err = "data byte >= 0x80";
                    break;
                }
                p += (size_t)ndata;
                switch (hi) {
                    case 0x80: ev.kind = MidiEventKind_NoteOff; break;
                    case 0x90: ev.kind = MidiEventKind_NoteOn; break;
                    case 0xa0: ev.kind = MidiEventKind_PolyAftertouch; break;
                    case 0xb0: ev.kind = MidiEventKind_ControlChange; break;
                    case 0xc0: ev.kind = MidiEventKind_ProgramChange; break;
                    case 0xd0: ev.kind = MidiEventKind_ChannelAftertouch; break;
                    default: ev.kind = MidiEventKind_PitchBend; break;
                }
            } else {
                MidiEvent_free(&ev);
                err = "unsupported status byte";
                break;
            }
            SL_VEC_PUSH(track.events, ev);
        }
        if (err) {
            MidiTrack_free(&track);
            return fail(&smf, err);
        }
        track.end_tick = tick;
        SL_VEC_PUSH(smf.tracks, track);
        pos = chunk_end;
    }
    smf.trailing_bytes = d.size - pos;
    smf.ok = true;
    return smf;
}

MidiSummary summarize(const Smf *smf) {
    MidiSummary s;
    size_t ti, ei;
    memset(&s, 0, sizeof s);
    s.pitch_min = -1;
    s.pitch_max = -1;
    for (ti = 0; ti < smf->tracks.size; ++ti) {
        const MidiTrack *t = &smf->tracks.data[ti];
        if (t->end_tick > s.duration_ticks)
            s.duration_ticks = t->end_tick;
        for (ei = 0; ei < t->events.size; ++ei) {
            const MidiEvent *e = &t->events.data[ei];
            ++s.events;
            if (e->channel >= 0 && e->channel < 16)
                s.channel_mask =
                    (uint16_t)(s.channel_mask | (1u << e->channel));
            switch (e->kind) {
                case MidiEventKind_NoteOn:
                    if (e->data2 > 0) {
                        ++s.note_on;
                        if (s.pitch_min < 0 || e->data1 < s.pitch_min)
                            s.pitch_min = e->data1;
                        s.pitch_max = sl_max_i(s.pitch_max, e->data1);
                    } else {
                        ++s.note_off;
                    }
                    break;
                case MidiEventKind_NoteOff: ++s.note_off; break;
                case MidiEventKind_ProgramChange: ++s.program_changes; break;
                case MidiEventKind_ControlChange: ++s.control_changes; break;
                case MidiEventKind_Meta:
                    ++s.meta_events;
                    if (e->data1 == 0x51) ++s.tempo_events;
                    break;
                case MidiEventKind_SysEx:
                case MidiEventKind_SysExEscape: ++s.sysex_events; break;
                default: break;
            }
        }
    }
    return s;
}

typedef struct {
    uint64_t tick;
    uint32_t usec;
    size_t seq; /* stable-sort tiebreak: collection (track) order */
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

MidiOptionalDouble tick_to_seconds(const Smf *smf, uint64_t tick) {
    MidiOptionalDouble out;
    TempoVec tempos;
    double seconds = 0.0;
    uint64_t cur = 0;
    uint32_t usec_per_quarter = 500000; /* 120 BPM default */
    size_t ti, ei, i;
    out.has = false;
    out.value = 0.0;
    if (!smf->ok || smf->smpte || smf->ticks_per_quarter <= 0) return out;
    /* Collect (tick, usec-per-quarter) in track order; stable sort
     * by tick so same-tick events keep that order (last wins below
     * because its span starts at the same tick with zero length
     * contribution from the earlier one). */
    SL_VEC_INIT(tempos);
    for (ti = 0; ti < smf->tracks.size; ++ti) {
        const MidiTrack *t = &smf->tracks.data[ti];
        for (ei = 0; ei < t->events.size; ++ei) {
            const MidiEvent *e = &t->events.data[ei];
            if (e->kind == MidiEventKind_Meta && e->data1 == 0x51 &&
                e->bytes.size == 3) {
                uint32_t usec = ((uint32_t)e->bytes.data[0] << 16) |
                                ((uint32_t)e->bytes.data[1] << 8) |
                                e->bytes.data[2];
                if (usec > 0) {
                    TempoEntry entry;
                    entry.tick = e->tick;
                    entry.usec = usec;
                    entry.seq = tempos.size;
                    SL_VEC_PUSH(tempos, entry);
                }
            }
        }
    }
    if (tempos.size > 1)
        qsort(tempos.data, tempos.size, sizeof *tempos.data, tempo_cmp);
    for (i = 0; i < tempos.size; ++i) {
        uint64_t at = tempos.data[i].tick;
        if (at >= tick) break;
        seconds += (double)(at - cur) * usec_per_quarter /
                   smf->ticks_per_quarter / 1e6;
        cur = at;
        usec_per_quarter = tempos.data[i].usec;
    }
    SL_VEC_FREE(tempos);
    seconds += (double)(tick - cur) * usec_per_quarter /
               smf->ticks_per_quarter / 1e6;
    out.has = true;
    out.value = seconds;
    return out;
}

MidiOptionalDouble duration_seconds(const Smf *smf) {
    MidiOptionalDouble out;
    out.has = false;
    out.value = 0.0;
    if (!smf->ok) return out;
    return tick_to_seconds(smf, summarize(smf).duration_ticks);
}

const char *event_kind_name(MidiEventKind kind) {
    switch (kind) {
        case MidiEventKind_NoteOff: return "note_off";
        case MidiEventKind_NoteOn: return "note_on";
        case MidiEventKind_PolyAftertouch: return "poly_aftertouch";
        case MidiEventKind_ControlChange: return "control_change";
        case MidiEventKind_ProgramChange: return "program_change";
        case MidiEventKind_ChannelAftertouch: return "channel_aftertouch";
        case MidiEventKind_PitchBend: return "pitch_bend";
        case MidiEventKind_Meta: return "meta";
        case MidiEventKind_SysEx: return "sysex";
        case MidiEventKind_SysExEscape: return "sysex_escape";
    }
    return "unknown";
}

SlString dump_events(const Smf *smf, size_t max_lines) {
    SlString out;
    size_t lines = 0;
    size_t total = 0;
    size_t ti, ei;
    char buf[192];
    sl_string_init(&out);
    for (ti = 0; ti < smf->tracks.size; ++ti)
        total += smf->tracks.data[ti].events.size;
    for (ti = 0; ti < smf->tracks.size; ++ti) {
        const MidiTrack *t = &smf->tracks.data[ti];
        for (ei = 0; ei < t->events.size; ++ei) {
            const MidiEvent *e = &t->events.data[ei];
            if (max_lines != 0 && lines >= max_lines) {
                snprintf(buf, sizeof buf, "... (%zu more)\n", total - lines);
                sl_string_append(&out, buf);
                return out;
            }
            if (e->kind == MidiEventKind_Meta)
                snprintf(buf, sizeof buf,
                         "t=%llu trk=%zu meta type=0x%02x len=%zu\n",
                         (unsigned long long)e->tick, ti, e->data1,
                         e->bytes.size);
            else if (e->channel >= 0)
                snprintf(buf, sizeof buf,
                         "t=%llu trk=%zu %s ch=%d d1=%d d2=%d\n",
                         (unsigned long long)e->tick, ti,
                         event_kind_name(e->kind), e->channel, e->data1,
                         e->data2);
            else
                snprintf(buf, sizeof buf, "t=%llu trk=%zu %s len=%zu\n",
                         (unsigned long long)e->tick, ti,
                         event_kind_name(e->kind), e->bytes.size);
            sl_string_append(&out, buf);
            ++lines;
        }
    }
    return out;
}

/* --- Note-event synth: session 8 minimal renderer, replaced
 * session 11 by the GM-family synth in synth.c (see synth.h for
 * design + evidence limits).  This wrapper preserves the session-8
 * API/semantics main_loop.c and tests rely on: mono PCM at
 * options.sample_rate, exact song duration (no release tail),
 * max_seconds cap rounded to the nearest frame, and
 * note_amplitude as the peak of one velocity-127 note. */
MidiRenderResult render_smf_to_pcm(const Smf *smf,
                                   const MidiRenderOptions *options) {
    MidiRenderResult result;
    SynthOptions synth_options;
    SynthResult rendered;
    MidiRenderResult_init(&result);
    if (options->sample_rate <= 0) {
        sl_string_assign(&result.error, "sample_rate must be positive");
        return result;
    }
    SynthOptions_init(&synth_options);
    synth_options.sample_rate = options->sample_rate;
    synth_options.channels = 1;
    synth_options.max_seconds = options->max_seconds;
    synth_options.tail_ms = 0;
    synth_options.timbre_mode = options->timbre_mode;
    /* master_gain_q8 256 ~= full scale for one loud note.
     * Session-19 hunt 5: compute in int64 -- note_amplitude = INT_MAX
     * overflowed the int product before the clamp could run. */
    {
        int64_t gain = (int64_t)options->note_amplitude * 256 / 32767;
        if (gain < 0) gain = 0;
        if (gain > 4096) gain = 4096;
        synth_options.master_gain_q8 = (int)gain;
    }
    rendered = synth_render_smf(smf, &synth_options);
    if (!rendered.ok) {
        sl_string_assign(&result.error, sl_string_cstr(&rendered.error));
        SynthResult_free(&rendered);
        return result;
    }
    result.pcm = rendered.pcm;
    PcmBuffer_init(&rendered.pcm); /* ownership moved */
    result.notes_rendered = rendered.notes_rendered;
    result.duration_seconds = rendered.duration_seconds;
    result.ok = true;
    SynthResult_free(&rendered);
    return result;
}
