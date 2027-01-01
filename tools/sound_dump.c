/* Headless sound dump CLI (session 11, slice C).
 *
 * Renders user-supplied audio data to a WAV file and prints
 * stats + deterministic checksums, so playback can be verified
 * without an audio device:
 *   sound_dump midi <in.mid> <out.wav> [rate] [channels]
 *   sound_dump sfx  <disc-or-SIMLIFE-dir> <id 10000..10010>
 *                   <out.wav> [type5|type51] [qrand]
 * SFX goes through SoundPlayer -> WavFileSink (the real playback
 * queue/sink path) at 22050 Hz mono; MIDI goes through the
 * GM-family synth (src/synth.h -- labelled timbre approximation,
 * exact timing).  Bring-your-own-data: reads only the paths given,
 * writes only the WAV path given (use /tmp or work/, never the
 * repo, for copyrighted renders).
 */
#include "c_util.h"
#include "midi.h"
#include "sound.h"
#include "synth.h"
#include "ui_draw.h" /* WingalfArchive */

static void usage(void) {
    fprintf(stderr,
            "usage:\n"
            "  sound_dump midi <in.mid> <out.wav> [rate] [channels] [gm|fm|all]\n"
            "  sound_dump sfx <disc-or-SIMLIFE-dir> <id> <out.wav> "
            "[type5|type51] [qrand]\n");
}

static int dump_midi(const char *in_path, const char *out_path, int rate,
                     int channels, int timbre_mode) {
    SlBytes data;
    Smf smf;
    MidiSummary summary;
    SynthOptions options;
    SynthResult rendered;
    SlBytes wav;
    bool ok;
    sl_bytes_init(&data);
    if (!sl_read_file(in_path, &data)) {
        fprintf(stderr, "cannot read %s\n", in_path);
        return 1;
    }
    smf = parse_smf(sound_byte_span_bytes(&data));
    sl_bytes_free(&data);
    if (!smf.ok) {
        fprintf(stderr, "SMF parse failed: %s\n",
                sl_string_cstr(&smf.error));
        Smf_free(&smf);
        return 1;
    }
    summary = summarize(&smf);
    SynthOptions_init(&options);
    options.sample_rate = rate;
    options.channels = channels;
    options.timbre_mode = timbre_mode;
    rendered = synth_render_smf(&smf, &options);
    Smf_free(&smf);
    if (!rendered.ok) {
        fprintf(stderr, "synth failed: %s\n",
                sl_string_cstr(&rendered.error));
        SynthResult_free(&rendered);
        return 1;
    }
    ok = write_wav_pcm16(out_path, &rendered.pcm);
    wav = wav_bytes_pcm16(&rendered.pcm);
    printf("midi %s timbre=%s arrangement=%d format-notes=%zu rendered=%zu filtered=%zu frames=%zu "
           "duration=%.3fs rate=%d channels=%d peak=%d "
           "peak_pre_clip=%d clipped_frames=%zu stolen=%zu "
           "program_changes=%zu control_changes=%zu pitch_bends=%zu "
           "channel_mask=0x%04x family_mask=0x%05x "
           "pcm_checksum=%016llx wav_checksum=%016llx wav_bytes=%zu\n",
           in_path, synth_timbre_mode_name(timbre_mode),
           rendered.arrangement, summary.note_on,
           rendered.notes_rendered, rendered.notes_filtered,
           PcmBuffer_frames(&rendered.pcm), rendered.duration_seconds,
           rate, channels, rendered.peak, rendered.peak_pre_clip,
           rendered.clipped_frames, rendered.notes_stolen,
           rendered.program_changes, rendered.control_changes,
           rendered.pitch_bends, rendered.channel_mask,
           rendered.family_mask,
           (unsigned long long)rendered.checksum,
           (unsigned long long)bytes_checksum_fnv1a64(
               sound_byte_span_bytes(&wav)),
           wav.size);
    sl_bytes_free(&wav);
    SynthResult_free(&rendered);
    if (!ok) {
        fprintf(stderr, "cannot write %s\n", out_path);
        return 1;
    }
    return 0;
}

/* Resolve <dir> or <dir>/SIMLIFE containing WINGALF.DAT. */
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

static int dump_sfx(const char *dir, int id, const char *out_path,
                    int payload_type, int qrand_value) {
    char simlife_dir[4096], dat_path[4096], ndx_path[4096];
    SlBytes dat, ndx;
    WingalfArchive archive;
    SlString error;
    SfxInfo info;
    SlConstByteSpan payload;
    WavFileSink sink;
    SoundPlayer player;
    size_t flushed;
    SlBytes wav;
    bool ok;
    memset(&info, 0, sizeof info);
    if (!sfx_info_for_id(id, &info)) {
        fprintf(stderr, "unknown SFX id %d (want 10000..10010)\n", id);
        return 1;
    }
    if (!info.reachable) {
        fprintf(stderr,
                "SFX id %d is unreachable in the original "
                "(_PlayResourceSound returns immediately); "
                "WINGALF index %d exists but is not played\n",
                id, info.index);
        return 1;
    }
    if (!resolve_simlife_dir(dir, simlife_dir, sizeof simlife_dir)) {
        fprintf(stderr, "WINGALF.DAT not found under %s\n", dir);
        return 1;
    }
    sl_path_join(dat_path, sizeof dat_path, simlife_dir, "WINGALF.DAT");
    sl_path_join(ndx_path, sizeof ndx_path, simlife_dir, "WINGALF.NDX");
    sl_bytes_init(&dat);
    sl_bytes_init(&ndx);
    if (!sl_read_file(dat_path, &dat) || !sl_read_file(ndx_path, &ndx)) {
        fprintf(stderr, "cannot read WINGALF.DAT/NDX\n");
        sl_bytes_free(&dat);
        sl_bytes_free(&ndx);
        return 1;
    }
    WingalfArchive_init(&archive);
    sl_string_init(&error);
    if (!parse_wingalf_archive(
            &dat, sl_const_byte_span(ndx.data, ndx.size), &archive,
            &error)) {
        fprintf(stderr, "WINGALF parse failed: %s\n",
                sl_string_cstr(&error));
        sl_string_free(&error);
        sl_bytes_free(&ndx);
        WingalfArchive_free(&archive);
        return 1;
    }
    sl_string_free(&error);
    sl_bytes_free(&ndx);
    if (!WingalfArchive_find_payload(&archive, info.index, payload_type,
                                     NULL, &payload)) {
        fprintf(stderr, "no WINGALF index %d type %d record\n",
                info.index, payload_type);
        WingalfArchive_free(&archive);
        return 1;
    }
    /* Real playback path: decode -> SoundPlayer queue -> WAV sink. */
    WavFileSink_init(&sink, out_path, 22050, 1);
    SoundPlayer_init(&player, WavFileSink_as_sink(&sink));
    ok = SoundPlayer_enqueue_sfx_id(
        &player, id, payload_type,
        sound_byte_span(payload.data, payload.size), true, qrand_value,
        NULL, SoundPlayMode_Queue);
    flushed = ok ? SoundPlayer_flush(&player) : 0;
    ok = ok && WavFileSink_close(&sink);
    SoundPlayer_free(&player);
    WavFileSink_free(&sink);
    if (payload_type == 5)
        printf("sfx id=%d index=%d type=%d payload_bytes=%zu rate=%d "
               "frames=%zu wav=%s\n",
               id, info.index, payload_type, payload.size,
               sfx_rate_for_id(id, true, qrand_value), flushed,
               out_path);
    else
        printf("sfx id=%d index=%d type=%d payload_bytes=%zu "
               "rate=snd-header frames=%zu wav=%s\n",
               id, info.index, payload_type, payload.size, flushed,
               out_path);
    WingalfArchive_free(&archive);
    if (!ok) {
        fprintf(stderr, "SFX playback/dump failed\n");
        return 1;
    }
    sl_bytes_init(&wav);
    if (sl_read_file(out_path, &wav)) {
        printf("sfx wav_bytes=%zu wav_checksum=%016llx\n", wav.size,
               (unsigned long long)bytes_checksum_fnv1a64(
                   sound_byte_span_bytes(&wav)));
        sl_bytes_free(&wav);
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc >= 4 && strcmp(argv[1], "midi") == 0) {
        int rate = argc > 4 ? atoi(argv[4]) : 22050;
        int channels = argc > 5 ? atoi(argv[5]) : 2;
        int timbre = SynthTimbre_Gm;
        if (argc > 6) {
            if (strcmp(argv[6], "fm") == 0) timbre = SynthTimbre_Fm;
            else if (strcmp(argv[6], "all") == 0)
                timbre = SynthTimbre_All;
            else if (strcmp(argv[6], "gm") != 0) {
                usage();
                return 2;
            }
        }
        return dump_midi(argv[2], argv[3], rate, channels, timbre);
    }
    if (argc >= 5 && strcmp(argv[1], "sfx") == 0) {
        int payload_type = 5;
        int qrand_value = 0;
        if (argc > 5) {
            if (strcmp(argv[5], "type51") == 0) payload_type = 51;
            else if (strcmp(argv[5], "type5") != 0) {
                usage();
                return 2;
            }
        }
        if (argc > 6) qrand_value = atoi(argv[6]);
        return dump_sfx(argv[2], atoi(argv[3]), argv[4], payload_type,
                        qrand_value);
    }
    usage();
    return 2;
}
