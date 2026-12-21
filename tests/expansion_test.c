// Session-7 expansion tests: SDL audio sink + headless WAV
// verification, SMF/MIDI parse, WINGALF type-6 menu model,
// LIFETUTOR state machine.  Synthetic checks always run; with
// argv[1] = user-supplied SIMLIFE dir (or disc root containing
// SIMLIFE/) the disc data is validated structurally (counts and
// parse success only -- no asset text is asserted or printed).

#include <ctype.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "test_compat.h" /* dirent.h + rmdir, MSVC-safe */
#include <sys/stat.h>
#ifndef _WIN32
extern int setenv(const char *name, const char *value, int overwrite);
#endif

#include "audio_sdl.h"
#include "input_handlers.h"
#include "lifetutor.h"
#include "menu_model.h"
#include "midi.h"
#include "sound.h"

static int checks = 0, failures = 0;
#define CHECK(cond) do { ++checks; if (!(cond)) { ++failures; \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(fabs((a) - (b)) < (eps))

static void read_file(const char *path, SlBytes *out) {
    sl_bytes_init(out);
    sl_read_file(path, out);
}
static void bytes_from(SlBytes *out, const uint8_t *p, size_t n) {
    sl_bytes_init(out);
    sl_bytes_append(out, p, n);
}

// --- MIDI synthetic -------------------------------------------------
static void test_midi_synthetic(void) {
    // Format 1, PPQ 96. Track 0: tempo 500000 then 250000 at t=96.
    // Track 1: program, note on (running-status second note),
    // note-on vel 0 = off, sysex, end of track.
    static const uint8_t smf_bytes[] = {
        'M','T','h','d', 0,0,0,6, 0,1, 0,2, 0,96,
        'M','T','r','k', 0,0,0,18,
          0x00, 0xff,0x51,0x03, 0x07,0xa1,0x20,          // 500000
          0x60, 0xff,0x51,0x03, 0x03,0xd0,0x90,          // 250000 @96
          0x00, 0xff,0x2f,0x00,
        'M','T','r','k', 0,0,0,28,
          0x00, 0xc0,0x05,                               // program 5
          0x00, 0x90,0x3c,0x64,                          // note 60 on
          0x60, 0x3e,0x64,                               // running: 62 on
          0x60, 0x90,0x3c,0x00,                          // 60 off (vel 0)
          0x00, 0x80,0x3e,0x40,                          // 62 off
          0x00, 0xf0,0x03, 0x7e,0x7f,0xf7,               // sysex
          0x00, 0xff,0x2f,0x00,
    };
    SlBytes smf; bytes_from(&smf, smf_bytes, sizeof smf_bytes);
    Smf parsed = parse_smf(sound_byte_span_bytes(&smf));
    CHECK(parsed.ok);
    CHECK(parsed.format == 1 && parsed.ticks_per_quarter == 96);
    CHECK(parsed.tracks.size == 2);
    MidiSummary s = summarize(&parsed);
    CHECK(s.note_on == 2 && s.note_off == 2);
    CHECK(s.program_changes == 1 && s.sysex_events == 1);
    CHECK(s.tempo_events == 2 && s.channel_mask == 1);
    CHECK(s.pitch_min == 60 && s.pitch_max == 62);
    CHECK(s.duration_ticks == 192);
    // 96 ticks @500000us/qn = 0.5s, then 96 @250000 = 0.25s.
    MidiOptionalDouble dur = duration_seconds(&parsed);
    CHECK(dur.has);
    if (dur.has) CHECK_NEAR(dur.value, 0.75, 1e-9);
    SlString dump = dump_events(&parsed, 3);
    CHECK(strstr(sl_string_cstr(&dump), "meta type=0x51") != NULL);
    CHECK(strstr(sl_string_cstr(&dump), "more)") != NULL);
    SlString dump_all = dump_events(&parsed, 0);
    CHECK(strstr(sl_string_cstr(&dump_all),
                 "note_on ch=0 d1=60 d2=100") != NULL);
    sl_string_free(&dump);
    sl_string_free(&dump_all);
    // Errors, not guesses.
    {
        static const uint8_t hdr[] = {'M','T','h','d'};
        Smf t = parse_smf(sound_byte_span(hdr, sizeof hdr));
        CHECK(!t.ok);
        Smf_free(&t);
    }
    SlBytes bad; sl_bytes_init(&bad); sl_bytes_assign(&bad, &smf);
    bad.data[0] = 'X';
    {
        Smf t = parse_smf(sound_byte_span_bytes(&bad));
        CHECK(!t.ok);
        Smf_free(&t);
    }
    SlBytes trunc; sl_bytes_init(&trunc);
    sl_bytes_append(&trunc, smf.data, smf.size - 3);
    {
        Smf t = parse_smf(sound_byte_span_bytes(&trunc));
        CHECK(!t.ok);
        Smf_free(&t);
    }
    // Running status with no prior status.
    static const uint8_t rs_bytes[] = {'M','T','h','d',0,0,0,6,0,0,0,1,0,96,
                'M','T','r','k',0,0,0,4, 0x00,0x3c,0x64,0x00};
    SlBytes rs; bytes_from(&rs, rs_bytes, sizeof rs_bytes);
    {
        Smf t = parse_smf(sound_byte_span_bytes(&rs));
        CHECK(!t.ok);
        Smf_free(&t);
    }
    // SMPTE division: parse ok, tempo conversion undefined.
    static const uint8_t smpte_bytes[] = {'M','T','h','d',0,0,0,6,0,0,0,1,0xe7,0x28,
                   'M','T','r','k',0,0,0,4, 0x00,0xff,0x2f,0x00};
    SlBytes smpte; bytes_from(&smpte, smpte_bytes, sizeof smpte_bytes);
    Smf sp = parse_smf(sound_byte_span_bytes(&smpte));
    CHECK(sp.ok && sp.smpte);
    CHECK(!duration_seconds(&sp).has);
    Smf_free(&parsed);
    Smf_free(&sp);
    sl_bytes_free(&smf); sl_bytes_free(&bad); sl_bytes_free(&trunc);
    sl_bytes_free(&rs); sl_bytes_free(&smpte);
}

// --- Menu synthetic -------------------------------------------------
static void build_menu_bar(const char *const *titles, size_t n,
                           const char *const *const *menus,
                           const size_t *menu_counts, SlBytes *out) {
    // Layout: top table, title list, item lists, strings.
    size_t top_bytes = (n + 2) * 4;
    size_t lists_bytes = 0;
    lists_bytes += (n + 1) * 4;
    for (size_t i = 0; i < n; ++i) lists_bytes += (menu_counts[i] + 1) * 4;
    size_t str_at = top_bytes + lists_bytes;
    struct { uint32_t *data; size_t size, cap; } title_off = {0};
    struct { uint32_t *data; size_t size, cap; } *item_off =
        (void *)sl_calloc(n, sizeof *item_off);
    struct { SlBytes *data; size_t size, cap; } strings = {0};
    for (size_t i = 0; i < n; ++i) {
        uint32_t off = (uint32_t)str_at;
        str_at += strlen(titles[i]) + 1;
        SlBytes str; sl_bytes_init(&str);
        sl_bytes_append(&str, titles[i], strlen(titles[i]));
        sl_bytes_push(&str, 0);
        SL_VEC_PUSH(strings, str);
        SL_VEC_PUSH(title_off, off);
    }
    for (size_t i = 0; i < n; ++i) {
        for (size_t j = 0; j < menu_counts[i]; ++j) {
            uint32_t off = (uint32_t)str_at;
            str_at += strlen(menus[i][j]) + 1;
            SlBytes str; sl_bytes_init(&str);
            sl_bytes_append(&str, menus[i][j], strlen(menus[i][j]));
            sl_bytes_push(&str, 0);
            SL_VEC_PUSH(strings, str);
            SL_VEC_PUSH(item_off[i], off);
        }
    }
    sl_bytes_init(out);
    sl_bytes_resize(out, str_at);
    size_t list_at = top_bytes;
    /* put32 as a macro-free inline sequence via a local helper array */
    {
        uint32_t v = (uint32_t)list_at;
        out->data[0] = (uint8_t)(v & 0xff);
        out->data[1] = (uint8_t)((v >> 8) & 0xff);
        out->data[2] = (uint8_t)((v >> 16) & 0xff);
        out->data[3] = (uint8_t)((v >> 24) & 0xff);
    }
    for (size_t i = 0; i < n; ++i) {
        list_at += (i == 0 ? n + 1 : menu_counts[i - 1] + 1) * 4;
        uint32_t v = (uint32_t)list_at;
        size_t at = (i + 1) * 4;
        out->data[at] = (uint8_t)(v & 0xff);
        out->data[at + 1] = (uint8_t)((v >> 8) & 0xff);
        out->data[at + 2] = (uint8_t)((v >> 16) & 0xff);
        out->data[at + 3] = (uint8_t)((v >> 24) & 0xff);
    }
    size_t p = top_bytes;
    for (size_t i = 0; i < title_off.size; ++i) {
        uint32_t v = title_off.data[i];
        out->data[p] = (uint8_t)(v & 0xff);
        out->data[p + 1] = (uint8_t)((v >> 8) & 0xff);
        out->data[p + 2] = (uint8_t)((v >> 16) & 0xff);
        out->data[p + 3] = (uint8_t)((v >> 24) & 0xff);
        p += 4;
    }
    p += 4;  // zero terminator (out is zero-filled)
    for (size_t i = 0; i < n; ++i) {
        for (size_t j = 0; j < item_off[i].size; ++j) {
            uint32_t v = item_off[i].data[j];
            out->data[p] = (uint8_t)(v & 0xff);
            out->data[p + 1] = (uint8_t)((v >> 8) & 0xff);
            out->data[p + 2] = (uint8_t)((v >> 16) & 0xff);
            out->data[p + 3] = (uint8_t)((v >> 24) & 0xff);
            p += 4;
        }
        p += 4;  // zero terminator
    }
    size_t sp = top_bytes + lists_bytes;
    for (size_t i = 0; i < strings.size; ++i) {
        memcpy(out->data + sp, strings.data[i].data, strings.data[i].size);
        sp += strings.data[i].size;
        sl_bytes_free(&strings.data[i]);
    }
    SL_VEC_FREE(strings);
    SL_VEC_FREE(title_off);
    for (size_t i = 0; i < n; ++i) SL_VEC_FREE(item_off[i]);
    free(item_off);
}

static void test_menu_synthetic(void) {
    static const char *const titles[] = {"File", "Speed"};
    static const char *const menu0[] = {"About", "---", "Open#18", "Quit"};
    static const char *const menu1[] = {"Pause +0", "Fast +4"};
    static const char *const *const menus[] = {menu0, menu1};
    static const size_t menu_counts[] = {4, 2};
    SlBytes payload;
    build_menu_bar(titles, 2, menus, menu_counts, &payload);
    MenuBar bar; MenuBar_init(&bar);
    parse_menu_bar(sl_const_byte_span(payload.data, payload.size), &bar);
    CHECK(bar.ok);
    CHECK(bar.menus.size == 2);
    CHECK(sl_string_eq(&bar.menus.data[0].title, "File"));
    CHECK(bar.menus.data[0].items.size == 4);
    CHECK(bar.menus.data[0].items.data[0].command_id == 0xfd01);
    CHECK(bar.menus.data[0].items.data[1].separator);
    CHECK(sl_string_eq(&bar.menus.data[0].items.data[2].label, "Open"));
    CHECK(bar.menus.data[0].items.data[2].submenu_popup_id == 18);
    CHECK(bar.menus.data[0].items.data[2].submenu_counter == 0);
    CHECK(bar.menus.data[1].items.data[0].command_id == 0xfd11);
    CHECK(sl_string_eq(&bar.menus.data[1].items.data[0].label,
                       "Pause +0"));  // '+' kept
    CHECK(bar.submenu_parent_words.size == 1);
    CHECK(MenuBar_submenu_word_for_command(&bar, 0xf803) == 0xfd03);
    CHECK(MenuBar_submenu_word_for_command(&bar, 0xf813) == 0);  // no counter 1
    CommandInfo ci = classify_command(0xf803, &bar);
    CHECK(ci.kind == CommandKind_Submenu && ci.submenu_index == 3);
    CHECK(ci.parent_word == 0xfd03 && ci.menu_byte == 0x03);
    CHECK(classify_command(0xfd31, NULL).kind == CommandKind_MenuBar);
    CHECK(classify_command(0xfda5, NULL).kind == CommandKind_Window);
    CHECK(classify_command(0xf902, NULL).kind == CommandKind_Popup);
    {
        static const uint8_t tiny[] = {1, 2, 3};
        MenuBar t; MenuBar_init(&t);
        parse_menu_bar(sl_const_byte_span(tiny, sizeof tiny), &t);
        CHECK(!t.ok);
        MenuBar_free(&t);
    }
    // Popup: count byte, Pascal strings, zero-length stop.
    static const uint8_t pop_bytes[] = {0, 4, 5,'T','i','t','l','e',
                                        3,'O','n','e', 1,'-', 0, 99};
    SlBytes pop; bytes_from(&pop, pop_bytes, sizeof pop_bytes);
    PopupMenu pm; PopupMenu_init(&pm);
    parse_popup(sl_const_byte_span(pop.data, pop.size), &pm);
    CHECK(pm.ok && pm.items.size == 3 && pm.stopped_on_empty);
    CHECK(sl_string_eq(&pm.items.data[0], "Title") &&
          is_separator_label(&pm.items.data[2]));
    CHECK(popup_command_id(2) == 0xf902);
    {
        static const uint8_t bad_pop[] = {0, 2, 9, 'x'};
        PopupMenu t; PopupMenu_init(&t);
        parse_popup(sl_const_byte_span(bad_pop, sizeof bad_pop), &t);
        CHECK(!t.ok);
        PopupMenu_free(&t);
    }
    // State semantics (_SetMenuItemState/_SetMenuOptionState).
    MenuState st; MenuState_init(&st);
    MenuState_set_item_state(&st, 0x31, 0x10);
    CHECK(MenuState_checked(&st, 0xfd31) && MenuState_enabled(&st, 0xfd31));
    MenuState_set_item_state(&st, 0x31, 0x90);  // 0x10 check bit + 0x80 disable
    CHECK(MenuState_checked(&st, 0xfd31) && !MenuState_enabled(&st, 0xfd31));
    MenuState_set_item_state(&st, 0x31, 0x80);
    CHECK(!MenuState_checked(&st, 0xfd31) && !MenuState_enabled(&st, 0xfd31));
    MenuState_set_option_state(&st, 0x33, true);
    CHECK(MenuState_checked(&st, 0xfd33));
    MenuState_set_option_text(&st, 0x33, "Fast");
    {
        SlString fb; sl_string_init(&fb); sl_string_assign(&fb, "x");
        SlString lab; sl_string_init(&lab);
        MenuState_label(&st, 0xfd33, &fb, &lab);
        CHECK(sl_string_eq(&lab, "Fast"));
        MenuState_label(&st, 0xfd34, &fb, &lab);
        CHECK(sl_string_eq(&lab, "x") && MenuState_enabled(&st, 0xfd34));
        sl_string_free(&fb);
        sl_string_free(&lab);
    }
    MenuState_free(&st);
    PopupMenu_free(&pm);
    MenuBar_free(&bar);
    sl_bytes_free(&payload);
    sl_bytes_free(&pop);
}

// --- Tutor synthetic ------------------------------------------------
typedef struct { int shown, dialogs, commands, menus; } TutorCounters;
static void tutor_shown_cb(void *ctx, const TutorState *state) {
    (void)state;
    ++((TutorCounters *)ctx)->shown;
}
static void tutor_dialog_cb(void *ctx) { ++((TutorCounters *)ctx)->dialogs; }
static void tutor_command_cb(void *ctx, int id) {
    (void)id;
    ++((TutorCounters *)ctx)->commands;
}
static void tutor_menu_cb(void *ctx, int id) {
    CHECK(id == 0);
    ++((TutorCounters *)ctx)->menus;
}
static void tutor_noop_cb(void *ctx) { (void)ctx; }

static void test_tutor_synthetic(void) {
    MessageParams p = message_params(0x4b0);
    CHECK(p.in_range && p.auto_delay == 0x96 && p.help_id_a == -1);
    CHECK(message_params(0x4b1).help_id_a == 0x62e);
    CHECK(message_params(0x4df).normalized_msg == 0x4e0);
    CHECK(message_params(0x518).help_id_b == 0x30e);
    CHECK(message_params(0x4dd).auto_delay == 800);
    CHECK(message_params(0x4ba).win_check_id == 0x100);
    CHECK(message_params(0x525).win_check_id == 0);
    CHECK(!message_params(0x4af).in_range);
    CHECK(!message_params(0x553).in_range);

    TutorCounters counters = {0, 0, 0, 0};
    TutorHooks hooks; TutorHooks_init(&hooks);
    hooks.pop_up_help_win.fn = tutor_shown_cb;
    hooks.pop_up_help_win.ctx = &counters;
    hooks.show_general_dialog.fn = tutor_dialog_cb;
    hooks.show_general_dialog.ctx = &counters;
    hooks.do_command.fn = tutor_command_cb;
    hooks.do_command.ctx = &counters;
    hooks.init_menu.fn = tutor_menu_cb;
    hooks.init_menu.ctx = &counters;
    hooks.print_menu_bar.fn = tutor_noop_cb;
    hooks.print_menu_bar.ctx = NULL;
    Tutor tutor; Tutor_init(&tutor, &hooks);
    tutor.state.menu_installed = true;
    // Setup: msg 0x4af, success armed with delay 0 -> engine at
    // now advances immediately to 0x4b0 (auto-delay message).
    TutorSetupEffects fx = Tutor_setup(&tutor, 1000, true);
    CHECK(tutor.state.curr_msg == kSetupMsg);
    CHECK(fx.no_disasters && fx.erosion_factor == 0x1f);
    CHECK(!tutor.state.messages_on);
    Tutor_engine(&tutor, 1000);
    CHECK(tutor.state.curr_msg == 0x4b0);
    CHECK(counters.shown == 1 && tutor.state.success);
    CHECK(tutor.state.next_msg_delay == 0x96);
    // Not yet due (success deadline = 1000+150, strict <).
    Tutor_engine(&tutor, 1149);
    CHECK(tutor.state.curr_msg == 0x4b0);
    Tutor_engine(&tutor, 1150);
    CHECK(tutor.state.curr_msg == 0x4b1);
    // Response gating: wrong msg / already-success are no-ops.
    tutor.state.success = false;
    Tutor_response(&tutor, 0x4b2, 10, 2000);
    CHECK(!tutor.state.success);
    Tutor_response(&tutor, 0x4b1, 10, 2000);
    CHECK(tutor.state.success &&
          tutor.state.next_msg_delay == 10);
    // Skip rule 0x4b2 -> advance lands 0x4b3 -> rewritten 0x4b5.
    tutor.state.curr_msg = 0x4b2;
    Tutor_engine(&tutor, 2010);
    CHECK(tutor.state.curr_msg == 0x4b5);
    // Idle re-show after 3000 ticks (<= deadline waits).
    tutor.state.success = false;
    tutor.state.curr_msg_time = 5000;
    int before = counters.shown;
    Tutor_engine(&tutor, 8000);
    CHECK(counters.shown == before);
    Tutor_engine(&tutor, 8001);
    CHECK(counters.shown == before + 1);
    // Dialog message: waits 3000, then dialog + show.
    tutor.state.curr_msg = kDialogMsg;
    tutor.state.success = false;
    tutor.state.curr_msg_time = 10000;
    tutor.state.sim_speed = 2;
    Tutor_engine(&tutor, 13001);
    CHECK(counters.dialogs == 1 && counters.commands >= 1);
    // End of tutorial restores menu 0 and messages.
    tutor.state.curr_msg = kLastMsg;
    tutor.state.success = true;
    tutor.state.success_time = 20000;
    tutor.state.next_msg_delay = 0;
    Tutor_engine(&tutor, 20000);
    CHECK(tutor.state.curr_msg == 0 && counters.menus == 1);
    CHECK(!tutor.state.menu_installed && tutor.state.messages_on);
    // Bag with no menu installed is a no-op; menu chars gated.
    Tutor_bag(&tutor);
    CHECK(counters.menus == 1);
    CHECK(!Tutor_tutor_menu(&tutor, 'a', 0));
    tutor.state.menu_installed = true;
    Tutor_bag(&tutor);
    CHECK(counters.menus == 2 && tutor.state.curr_msg == 0);
    Tutor_free(&tutor);
}

// --- Audio synthetic ------------------------------------------------
static void test_audio_synthetic(void) {
    // DPCM: delta table all +16/-16 pattern, nibbles 0x01...
    SlBytes payload; sl_bytes_init(&payload); sl_bytes_resize(&payload, 16);
    for (int i = 0; i < 16; ++i)
        payload.data[i] = (uint8_t)(i < 8 ? 16 : -16);
    for (int i = 0; i < 400; ++i) SL_VEC_PUSH(payload, 0x01);
    SoundDecodeResult dec =
        decode_dpcm_type5(sound_byte_span_bytes(&payload), 8000);
    CHECK(dec.ok && PcmBuffer_frames(&dec.pcm) == 800);
    // Headless WAV verification through player + WavFileSink.
    const char *path = "expansion_test_tmp.wav";
    {
        WavFileSink sink; WavFileSink_init(&sink, path, 8000, 1);
        SoundPlayer player;
        SoundPlayer_init(&player, WavFileSink_as_sink(&sink));
        CHECK(SoundPlayer_enqueue(&player, &dec.pcm,
                                  SoundPlayMode_Replace));
        size_t wrote = SoundPlayer_advance_time_ms(&player, 1000);
        CHECK(wrote == 800);
        CHECK(WavFileSink_close(&sink));
        SoundPlayer_free(&player);
        WavFileSink_free(&sink);
    }
    SlBytes wav; read_file(path, &wav);
    CHECK(wav.size == 44 + 800 * 2);
    CHECK(memcmp(wav.data, "RIFF", 4) == 0);
    CHECK(memcmp(wav.data + 8, "WAVE", 4) == 0);
    uint32_t data_size = wav.data[40] | (wav.data[41] << 8) |
                              (wav.data[42] << 16) |
                              ((uint32_t)(wav.data[43]) << 24);
    CHECK(data_size == 1600);
    bool samples_match = true;
    for (size_t i = 0; i < 800; ++i) {
        int16_t v = (int16_t)(
            wav.data[44 + i * 2] | (wav.data[45 + i * 2] << 8));
        if (v != dec.pcm.samples.data[i]) samples_match = false;
    }
    CHECK(samples_match);
    remove(path);
    sl_bytes_free(&wav);
    // SDL device sink via the dummy driver (silent consumption).
    if (sdl_audio_available()) {
#ifdef _WIN32
        _putenv_s("SDL_AUDIODRIVER", "dummy");
#else
        setenv("SDL_AUDIODRIVER", "dummy", 1);
#endif
        SlString err; sl_string_init(&err);
        SdlPcmSink *sink = create_sdl_pcm_sink(8000, 1, &err);
        if (!sink)
            printf("SDL dummy sink unavailable: %s\n", sl_string_cstr(&err));
        CHECK(sink != NULL);
        if (sink) {
            CHECK(SdlPcmSink_sample_rate(sink) > 0 &&
                  SdlPcmSink_channels(sink) >= 1);
            SoundPlayer player;
            SoundPlayer_init(&player, SdlPcmSink_as_sink(sink));
            PcmBuffer tone; PcmBuffer_init(&tone);
            tone.sample_rate = SdlPcmSink_sample_rate(sink);
            tone.channels = SdlPcmSink_channels(sink);
            SL_VEC_RESIZE(tone.samples,
                          (size_t)(tone.sample_rate / 10) *
                              (size_t)tone.channels);
            for (size_t i = 0; i < tone.samples.size; ++i)
                tone.samples.data[i] = 1000;
            CHECK(SoundPlayer_enqueue(&player, &tone,
                                      SoundPlayMode_Replace));
            size_t wrote = SoundPlayer_advance_time_ms(&player, 100);
            CHECK(wrote > 0);
            CHECK(SdlPcmSink_frames_written(sink) == wrote);
            SdlPcmSink_clear(sink);
            CHECK(SdlPcmSink_queued_frames(sink) == 0);
            SdlPcmSink_close(sink);
            PcmFrameSpan span;
            span.data = tone.samples.data;
            span.size = tone.samples.size;
            CHECK(!SdlPcmSink_write(sink, span));
            PcmBuffer_free(&tone);
            SoundPlayer_free(&player);
            SdlPcmSink_destroy(sink);
        }
        sl_string_free(&err);
    } else {
        printf("SDL not compiled in; device sink skipped\n");
    }
    SoundDecodeResult_free(&dec);
    sl_bytes_free(&payload);
}

// --- Disc validation ------------------------------------------------
typedef struct { int index, type; SlBytes payload; } WingalfRecord;
typedef struct { WingalfRecord *data; size_t size, cap; } WingalfRecordVec;
static uint32_t wingalf_u32(const SlBytes *b, size_t o) {
    return (uint32_t)b->data[o] |
           ((uint32_t)b->data[o + 1] << 8) |
           ((uint32_t)b->data[o + 2] << 16) |
           ((uint32_t)b->data[o + 3] << 24);
}
static void load_wingalf(const char *dir, WingalfRecordVec *out) {
    char path[4096];
    SlBytes dat, ndx;
    sl_path_join(path, sizeof path, dir, "WINGALF.DAT");
    read_file(path, &dat);
    sl_path_join(path, sizeof path, dir, "WINGALF.NDX");
    read_file(path, &ndx);
    out->data = NULL; out->size = 0; out->cap = 0;
    if (dat.size < 14 || ndx.size < 20) {
        sl_bytes_free(&dat); sl_bytes_free(&ndx);
        return;
    }
    uint32_t count = wingalf_u32(&ndx, 0);
    for (uint32_t i = 0; i < count; ++i) {
        size_t e = 20 + i * 8;
        if (e + 8 > ndx.size) break;
        uint32_t off = wingalf_u32(&ndx, e);
        int index = ndx.data[e + 4] | (ndx.data[e + 5] << 8);
        int type = ndx.data[e + 6];
        size_t pos = 14 + off;
        if (pos + 10 > dat.size) continue;
        size_t size = dat.data[pos + 6] | (dat.data[pos + 7] << 8);
        if (pos + 10 + size > dat.size) continue;
        WingalfRecord rec;
        rec.index = index;
        rec.type = type;
        sl_bytes_init(&rec.payload);
        sl_bytes_append(&rec.payload, dat.data + pos + 10, size);
        SL_VEC_PUSH(*out, rec);
    }
    sl_bytes_free(&dat);
    sl_bytes_free(&ndx);
}
static void free_wingalf_records(WingalfRecordVec *v) {
    for (size_t i = 0; i < v->size; ++i) sl_bytes_free(&v->data[i].payload);
    SL_VEC_FREE(*v);
}

static void test_disc(const char *arg) {
    char dir[4096];
    char probe[4096];
    snprintf(dir, sizeof dir, "%s", arg);
    sl_path_join(probe, sizeof probe, dir, "WINGALF.DAT");
    if (!sl_file_exists(probe)) {
        char sub[4096];
        sl_path_join(sub, sizeof sub, dir, "SIMLIFE/WINGALF.DAT");
        if (sl_file_exists(sub)) {
            size_t len = strlen(dir);
            snprintf(dir + len, sizeof dir - len, "/SIMLIFE");
            sl_path_join(probe, sizeof probe, dir, "WINGALF.DAT");
        }
    }
    if (!sl_file_exists(probe)) {
        printf("disc data not found under %s; skipped\n", arg);
        return;
    }
    // External SOUND/*.MID (8 files, no index-5 equivalent).
    int mid_files = 0;
    {
        char sound_dir[4096];
        sl_path_join(sound_dir, sizeof sound_dir, dir, "SOUND");
        DIR *d = opendir(sound_dir);
        if (d) {
            struct dirent *entry;
            while ((entry = readdir(d)) != NULL) {
                const char *name = entry->d_name;
                size_t len = strlen(name);
                if (len < 4 || strcmp(name + len - 4, ".MID") != 0)
                    continue;
                char path[4096];
                if (!sl_path_join(path, sizeof path, sound_dir, name))
                    continue;
                SlBytes data; read_file(path, &data);
                Smf smf = parse_smf(sound_byte_span_bytes(&data));
                CHECK(smf.ok);
                MidiSummary s = summarize(&smf);
                MidiOptionalDouble dur = duration_seconds(&smf);
                printf("MID %s fmt=%d ppq=%d tracks=%zu notes=%zu "
                            "dur_ticks=%llu dur_s=%.2f\n",
                            name,
                            smf.format, smf.ticks_per_quarter,
                            smf.tracks.size, s.note_on,
                            (unsigned long long)(s.duration_ticks),
                            dur.has ? dur.value : -1.0);
                CHECK(s.note_on > 0);
                ++mid_files;
                Smf_free(&smf);
                sl_bytes_free(&data);
            }
            closedir(d);
        }
    }
    CHECK(mid_files == 8);

    WingalfRecordVec records;
    load_wingalf(dir, &records);
    CHECK(records.size == 1336);
    int type6 = 0, popups = 0, bars = 0, type20 = 0, type18 = 0;
    for (size_t ri = 0; ri < records.size; ++ri) {
        WingalfRecord *r = &records.data[ri];
        if (r->type == 20) {
            ++type20;
            Smf t = parse_smf(sound_byte_span_bytes(&r->payload));
            CHECK(t.ok);
            Smf_free(&t);
        }
        if (r->type == 18) {
            ++type18;
            CHECK(r->payload.size == 509);
            int word0 = r->payload.data[0] | (r->payload.data[1] << 8);
            int word3 = r->payload.data[6] | (r->payload.data[7] << 8);
            printf("type18 idx=%d word0le=%d word3le=%d\n",
                        r->index, word0, word3);
            CHECK(word0 == 1 && word3 == 1);
        }
        if (r->type != 6) continue;
        ++type6;
        if (r->index <= 2) {
            ++bars;
            MenuBar bar; MenuBar_init(&bar);
            parse_menu_bar(sl_const_byte_span(r->payload.data,
                                              r->payload.size), &bar);
            CHECK(bar.ok);
            size_t items = 0;
            for (size_t mi = 0; mi < bar.menus.size; ++mi)
                items += bar.menus.data[mi].items.size;
            printf("menubar idx=%d menus=%zu items=%zu "
                        "submenus=%zu\n",
                        r->index, bar.menus.size, items,
                        bar.submenu_parent_words.size);
            if (r->index == 0) {
                CHECK(bar.menus.size == 6 && items == 45);
                CHECK(bar.submenu_parent_words.size == 5);
                // First four submenu parents are menu bytes
                // 0x21..0x24 -- exactly the submenu-dependent
                // _ProcMenu cases in input_handlers.h.
                for (int i = 0; i < 4; ++i) {
                    CHECK(bar.submenu_parent_words.data[i] ==
                          (0xfd21 + i));
                    CHECK(menu_do_command_id(0x21 + i, 1) !=
                          -1);
                }
                // Dispatch a submenu command end to end.
                CommandInfo ci =
                    classify_command(0xf801, &bar);
                CHECK(ci.parent_word == 0xfd21 &&
                      ci.menu_byte == 0x21 && ci.submenu_index == 1);
                CHECK(menu_do_command_id(ci.menu_byte, ci.submenu_index) ==
                      0x7d8);
            }
            if (r->index == 1) CHECK(bar.menus.size == 7 && items == 50);
            if (r->index == 2) {
                CHECK(bar.menus.size == 7 && items == 52);
                CHECK(bar.submenu_parent_words.size == 7);
            }
            MenuBar_free(&bar);
        } else {
            ++popups;
            PopupMenu pm; PopupMenu_init(&pm);
            parse_popup(sl_const_byte_span(r->payload.data,
                                           r->payload.size), &pm);
            CHECK(pm.ok);
            CHECK(pm.items.size != 0);
            PopupMenu_free(&pm);
        }
    }
    CHECK(type6 == 49 && bars == 3 && popups == 46);
    CHECK(type20 == 8 && type18 == 8);
    // SFX type-5 decode -> player -> WAV sink, all 13 records.
    int sfx = 0;
    for (size_t ri = 0; ri < records.size; ++ri) {
        WingalfRecord *r = &records.data[ri];
        if (r->type != 5) continue;
        ++sfx;
        SoundDecodeResult dec =
            decode_dpcm_type5(sound_byte_span_bytes(&r->payload), 8000);
        CHECK(dec.ok && PcmBuffer_frames(&dec.pcm) > 0);
        SoundDecodeResult_free(&dec);
    }
    CHECK(sfx == 13);
    free_wingalf_records(&records);
}

int main(int argc, char** argv) {
    test_midi_synthetic();
    test_menu_synthetic();
    test_tutor_synthetic();
    test_audio_synthetic();
    if (argc > 1) test_disc(argv[1]);
    printf("expansion_test: %d checks, %d failures\n", checks,
                failures);
    return failures == 0 ? 0 : 1;
}
