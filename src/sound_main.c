/* See sound_main.h for provenance and evidence labels. */
#include "sound_main.h"
#include "engine_loops.h" /* LoopSound adapter (session 13) */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --- Song identity -------------------------------------------------- */
const char *sound_song_name(int song_index) {
    static const char *const names[SOUND_SONG_COUNT] = {
        "DEATH", "EVO", "ALLDIE", "MAN", "PLAGUE",
        NULL, "TITLE", "WARN", "DIE"};
    if (song_index < 0 || song_index >= SOUND_SONG_COUNT) return NULL;
    return names[song_index];
}
int sound_song_index_for_sz_code(int sz_code) {
    /* _SZ_BeginSong disassembly: lea ax,[code-0x2af9]; cmp ax,9;
     * jge reject -- a SIGNED compare, so codes below the base pass
     * the gate with a negative index and fail later in
     * _db_LoadObject.  Faithful form: reject only index >= 9;
     * negative indices are returned as-is and drop at load.
     * Session-19 hunt 5: compute in int64 -- sz_code = INT_MIN overflowed
     * the int subtraction; the saturated negative index drops at
     * load exactly like any other below-base code. */
    int64_t index = (int64_t)sz_code - SOUND_SZ_CODE_BASE;
    if (index >= SOUND_SONG_COUNT) return -1;
    if (index < -2147483647LL - 1) index = -2147483647LL - 1;
    return (int)index;
}
int sound_sz_code_for_song_index(int song_index) {
    if (song_index < 0 || song_index >= SOUND_SONG_COUNT) return -1;
    return SOUND_SZ_CODE_BASE + song_index;
}
int sound_song_index_for_daily_code(int daily_code) {
    /* Range-check before subtracting: daily_code = INT_MIN
     * overflowed daily_code - 1 (session-19 hunt 5). */
    if (daily_code < 1 || daily_code > SOUND_SONG_COUNT) return -1;
    return daily_code - 1;
}
int sound_sfx_id_for_daily_code(int daily_code) {
    if (daily_code < 0 || daily_code > 4) return -1;
    return 10006 + daily_code;
}
int sound_song_for_extinction(bool whole_population_zero) {
    return whole_population_zero ? SOUND_SONG_ALLDIE : SOUND_SONG_DEATH;
}
int sound_song_volume_for_extinction(bool whole_population_zero) {
    return whole_population_zero ? SOUND_SZ_VOLUME_EVENT
                                 : SOUND_SZ_VOLUME_DEATH;
}
int sound_song_for_hilite_death(void) { return SOUND_SONG_DIE; }

/* --- SFX gates ------------------------------------------------------ */
bool sound_sfx_is_animal_id(int id) {
    return id == 10001 || id == 10002 || id == 10004 || id == 10006;
}
bool sound_sfx_gate_allows(int id, bool other_sound_on,
                           bool animal_sound_on) {
    if (id < 10000 || id > 10010 || id == 10005) return false;
    if (sound_sfx_is_animal_id(id)) return animal_sound_on;
    if (id == 10008 || id == 10009 || id == 10010)
        return animal_sound_on; /* fall through to animal branch */
    /* 10000/10003/10007: other branch, else animal fallthrough. */
    return other_sound_on || animal_sound_on;
}

/* --- Trigger table -------------------------------------------------- */
/* Every direct call site from notes/callgraph.json (23 SFX +
 * 23 BeginSong + 9 EndSong + 1 direct StopSong + 6 QBeep = 62).
 * Immediates from Ghidra bodies cross-checked with loader_view.py
 * push immediates (ProcEditEvent/DoCheats sites, where Ghidra
 * dropped the argument).  Song id -1 = variable (cycle) or
 * conditional pair (extinction: ALLDIE/63 or DEATH/62). */
static const SoundTrigger kTriggers[] = {
    /* _PlayResourceSound: 23 sites */
    {SoundTrigger_Sfx, "_DrawCrater", "2:0x02f5", 10007, 0, "comet crater drawn"},
    {SoundTrigger_Sfx, "_StartAFire", "2:0x3bb5", 10008, 0, "fire started (cells lit)"},
    {SoundTrigger_Sfx, "_DoFire", "2:0x3c03", 10008, 0, "fire step, (Random&0x7f)<2"},
    {SoundTrigger_Sfx, "_StartThePlague", "2:0x4a73", 10006, 0, "plague start, music off only"},
    {SoundTrigger_Sfx, "_TeleportDisaster", "2:0x4f75", 10009, 0, "teleport disaster"},
    {SoundTrigger_Sfx, "_DoDozer", "2:0x55bc", 10010, 0, "dozer step, (Random&0x7f)==0"},
    {SoundTrigger_Sfx, "_GenerateDisaster", "2:0x5e2b", 10006, 0, "generated plague, music off only"},
    {SoundTrigger_Sfx, "_ComputeTickHealth", "2:0xb7e0", 10006, 0, "plague/STD spread to neighbour"},
    {SoundTrigger_Sfx, "_DoAnimalGestation", "3:0x4218", 10001, 0, "birth (gestation complete)"},
    {SoundTrigger_Sfx, "_TryToMateThePair", "3:0x4d3b", 10004, 0, "mating accepted"},
    {SoundTrigger_Sfx, "_KillOffOrgotWithCellStuff", "3:0x8e75", 10002, 0, "animal killed (sound arg set)"},
    {SoundTrigger_Sfx, "_ProcEditEvent", "6:0x8b7d", 10000, 0, "edit-window placement"},
    {SoundTrigger_Sfx, "_ProcEditEvent", "6:0x8e37", 10000, 0, "edit-window placement"},
    {SoundTrigger_Sfx, "_ProcEditEvent", "6:0x8ed4", 10003, 0, "edit-window event (clone path)"},
    {SoundTrigger_Sfx, "_ProcEditEvent", "6:0x9e77", 10000, 0, "edit-window placement"},
    {SoundTrigger_Sfx, "_SquirtAnOrgot", "6:0xc470", 10000, 0, "orgot squirted into world"},
    {SoundTrigger_Sfx, "_KillOff", "9:0x1c48", 10002, 0, "kill-off (reaper) with sound flag"},
    {SoundTrigger_Sfx, "_DoCheats", "11:0xf2fb", 10001, 0, "cheat 0x13 about dialog"},
    {SoundTrigger_Sfx, "_DoCheats", "11:0xf319", 10001, 0, "cheat 0x16 about dialog"},
    {SoundTrigger_Sfx, "_DoCheats", "11:0xf3ef", 10009, 0, "cheat toggle on"},
    {SoundTrigger_Sfx, "_DoCheats", "11:0xf4a4", 10009, 0, "cheat toggle on"},
    {SoundTrigger_Sfx, "_DoCheats", "11:0xf4d3", 10001, 0, "cheat 0x32/0x33 about dialog"},
    {SoundTrigger_Sfx, "_DoCheats", "11:0xf4e7", 10001, 0, "cheat 0x34/0x35 about dialog"},
    /* _SZ_BeginSong: 23 sites (id = song index) */
    {SoundTrigger_BeginSong, "_DoCometStrike", "2:0x0247", SOUND_SONG_WARN, 0x3f, "comet strike"},
    {SoundTrigger_BeginSong, "_StartDrought", "2:0x2408", SOUND_SONG_WARN, 0x3f, "drought start"},
    {SoundTrigger_BeginSong, "_StartFlood", "2:0x3016", SOUND_SONG_WARN, 0x3f, "flood start"},
    {SoundTrigger_BeginSong, "_StartThePlague", "2:0x4a64", SOUND_SONG_PLAGUE, 0x3f, "plague start, music on"},
    {SoundTrigger_BeginSong, "_StartTheSTD", "2:0x4c96", SOUND_SONG_PLAGUE, 0x3f, "STD start"},
    {SoundTrigger_BeginSong, "_StartDozer", "2:0x54c9", SOUND_SONG_MAN, 0x3f, "dozer/poacher start"},
    {SoundTrigger_BeginSong, "_StartHeatWave", "2:0x5b2f", SOUND_SONG_WARN, 0x3f, "heat wave start"},
    {SoundTrigger_BeginSong, "_StartColdWave", "2:0x5b6b", SOUND_SONG_WARN, 0x3f, "cold wave start"},
    {SoundTrigger_BeginSong, "_GenerateDisaster", "2:0x5e1b", SOUND_SONG_PLAGUE, 0x3f, "generated plague, music on"},
    {SoundTrigger_BeginSong, "_GenerateDisaster", "2:0x5f97", SOUND_SONG_PLAGUE, 0x3f, "generated STD"},
    {SoundTrigger_BeginSong, "_GenerateDisaster", "2:0x6092", SOUND_SONG_WARN, 0x3f, "generated heat wave"},
    {SoundTrigger_BeginSong, "_GenerateDisaster", "2:0x6106", SOUND_SONG_WARN, 0x3f, "generated cold wave"},
    {SoundTrigger_BeginSong, "_GenerateDisaster", "2:0x63ea", SOUND_SONG_WARN, 0x3f, "generated flood"},
    {SoundTrigger_BeginSong, "_GenerateDisaster", "2:0x6698", SOUND_SONG_WARN, 0x3f, "generated drought"},
    {SoundTrigger_BeginSong, "_GenerateDisaster", "2:0x68c7", SOUND_SONG_MAN, 0x3f, "generated dozer"},
    {SoundTrigger_BeginSong, "_KillOffOrgot", "3:0x8ce6", SOUND_SONG_DIE, 0x3f, "hilited orgot died (not smitten)"},
    {SoundTrigger_BeginSong, "_KillOffOrgotWithCellStuff", "3:0x905d", -1, 0x3f, "plant species extinct: ALLDIE/63 if pop 0 else DEATH/62"},
    {SoundTrigger_BeginSong, "_KillOffOrgotWithCellStuff", "3:0x90d5", -1, 0x3f, "animal species extinct: ALLDIE/63 if pop 0 else DEATH/62"},
    {SoundTrigger_BeginSong, "_AutoSpeciateAnimal", "4:0x7700", SOUND_SONG_EVO, 0x3f, "animal autospeciation"},
    {SoundTrigger_BeginSong, "_AutoSpeciatePlant", "4:0x7c82", SOUND_SONG_EVO, 0x3f, "plant autospeciation"},
    {SoundTrigger_BeginSong, "_DoCommandB", "5:0xe84c", SOUND_SONG_TITLE, 0x7e, "music toggled on, _gOptionKey!=0 only"},
    {SoundTrigger_BeginSong, "MAINWNDPROC", "11:0xdb1e", -1, 0x7e, "0xfdac song cycle (skips index 5)"},
    {SoundTrigger_BeginSong, "WINMAIN", "11:0xea18", SOUND_SONG_TITLE, 0x7e, "startup title, before _ShowIntro"},
    /* _SZ_EndSong: 9 sites */
    {SoundTrigger_EndSong, "_DoCometStrike", "2:0x0006", -1, 0, "comet: stop current song first"},
    {SoundTrigger_EndSong, "_BuildAWorld", "3:0xad01", -1, 0, "build-a-world start"},
    {SoundTrigger_EndSong, "_DoCommandB", "5:0xe82b", -1, 0, "music toggled off"},
    {SoundTrigger_EndSong, "_gLoadSpeciesFile", "7:0x22d4", -1, 0, "load species file"},
    {SoundTrigger_EndSong, "_gLoadSpeciesSet", "7:0x252c", -1, 0, "load species set"},
    {SoundTrigger_EndSong, "_gSaveSpeciesFile", "7:0x28c0", -1, 0, "save species file"},
    {SoundTrigger_EndSong, "_gSaveSpeciesSet", "7:0x2c4e", -1, 0, "save species set"},
    {SoundTrigger_EndSong, "_gLoadGameFile", "7:0x5aef", -1, 0, "load game"},
    {SoundTrigger_EndSong, "_gSaveGameFile", "7:0x6a74", -1, 0, "save game"},
    /* Direct _StopSong + _QBeep */
    {SoundTrigger_StopSong, "MAINWNDPROC", "11:0xd44a", -1, 0, "app deactivate (flags saved+zeroed)"},
    {SoundTrigger_Beep, "_AutoSpeciatePlant", "4:0x7bb4", -1, 0x14, "autospeciate plant beep"},
    {SoundTrigger_Beep, "_Dawdle", "5:0xe3e0", -1, 0x14, "auto-pause beep"},
    {SoundTrigger_Beep, "_ProcEditEvent", "6:0x94e6", -1, 0, "edit error beep"},
    {SoundTrigger_Beep, "_ProcEditEvent", "6:0x9fc6", -1, 0, "edit error beep"},
    {SoundTrigger_Beep, "_DoCheats", "11:0xf367", -1, 0x14, "cheat toggle off beep"},
    {SoundTrigger_Beep, "_DoCheats", "11:0xf4ae", -1, 0x14, "cheat toggle off beep"},
};
const SoundTrigger *sound_trigger_table(size_t *count) {
    if (count) *count = sizeof kTriggers / sizeof kTriggers[0];
    return kTriggers;
}
size_t sound_trigger_count_of_kind(SoundTriggerKind kind) {
    size_t n = 0, total = 0;
    const SoundTrigger *t = sound_trigger_table(&total);
    for (size_t i = 0; i < total; ++i)
        if (t[i].kind == kind) ++n;
    return n;
}

/* --- Config --------------------------------------------------------- */
void SoundMainConfig_init(SoundMainConfig *self) {
    memset(self, 0, sizeof *self);
    self->music_on = false;       /* _InitSomeCommonStuff @0x8 */
    self->animal_sound_on = false;/* BSS, no init assignment found */
    self->other_sound_on = true;  /* _InitSomeCommonStuff @0x92 */
    self->sound_mode = 1;
    self->master_gain_q8 = 256;
}
/* Hunt 5 config-parser hardening.  The pre-fix parsers:
 *  - compared strtol's end pointer against colon+1 / eq+1 even
 *    though strtol started after skipped spaces, so
 *    "Sound Mode:   x" parsed as mode 0 (present!) and
 *    "music=   x" applied music=0 -- malformed values silently
 *    became zero, the one value that can silence everything;
 *  - searched for ':' with strchr across line boundaries, so
 *    "Sound Mode\nDisplay: 0" took the next line's value, and
 *    skip_space crossed newlines, so "music\n=1" applied;
 *  - accepted key prefixes ("Sound ModeXYZ: 0");
 *  - cast strtol's clamped long to int (implementation-defined
 *    wrap: a huge Sound Mode became -1);
 *  - rescanned the remaining text per line (strchr for ':' /
 *    skip_space over blank lines), quadratic on a crafted CFG
 *    of repeated "Sound Mode" lines or blank lines.
 * The parsers below are line-bounded and linear: spaces/tabs/CR
 * are skipped within a line only, the key must be followed by
 * the separator on the same line, a value must actually parse,
 * and the result is clamped to int range.  Well-formed disc /
 * profile text parses exactly as before. */
static const char *skip_inline_space(const char *p, const char *line_end) {
    while (p < line_end && (*p == ' ' || *p == '\t' || *p == '\r'))
        ++p;
    return p;
}
static bool starts_with_ci(const char *p, const char *line_end,
                           const char *word) {
    while (*word) {
        if (p >= line_end ||
            sl_ascii_tolower((unsigned char)*p) !=
                sl_ascii_tolower((unsigned char)*word))
            return false;
        ++p;
        ++word;
    }
    return true;
}
/* Parse an integer at [p, line_end) after inline spaces.  The
 * text is NUL-terminated and line_end points at '\n' or the NUL,
 * so strtol cannot run past the line's value token into a later
 * line's digits without an intervening non-digit... except a
 * value split as "1\n2", where strtol stops at the newline.
 * Returns false when no digits are present. */
static bool parse_line_int(const char *p, const char *line_end,
                           long *out) {
    const char *start = skip_inline_space(p, line_end);
    char *end = NULL;
    long v;
    if (start >= line_end) return false;
    /* strtol would skip other whitespace (\v, \f, even the
     * newline) and could take digits from the next line. */
    if (!((*start >= '0' && *start <= '9') || *start == '+' ||
          *start == '-'))
        return false;
    v = strtol(start, &end, 10);
    if (end == start) return false;
    *out = v;
    return true;
}
bool sound_main_config_parse_cfg(SoundMainConfig *self,
                                 const char *text) {
    if (!self || !text) return false;
    const char *p = text;
    while (*p) {
        const char *nl = strchr(p, '\n');
        const char *line_end = nl ? nl : p + strlen(p);
        const char *line = skip_inline_space(p, line_end);
        if (starts_with_ci(line, line_end, "Sound Mode")) {
            const char *q =
                skip_inline_space(line + 10, line_end);
            long v;
            if (q < line_end && *q == ':' &&
                parse_line_int(q + 1, line_end, &v)) {
                if (v > 2147483647L) v = 2147483647L;
                if (v < -2147483647L - 1) v = -2147483647L - 1;
                self->sound_mode = (int)v;
                self->sound_mode_present = true;
                return true;
            }
        }
        if (!nl) break;
        p = nl + 1;
    }
    return false;
}
int sound_main_config_parse_profile(SoundMainConfig *self,
                                    const char *text) {
    if (!self || !text) return 0;
    int applied = 0;
    bool in_simlife = false;
    const char *p = text;
    while (*p) {
        const char *nl = strchr(p, '\n');
        const char *line_end = nl ? nl : p + strlen(p);
        const char *line = skip_inline_space(p, line_end);
        if (line < line_end && *line == '[') {
            const char *q;
            in_simlife = false;
            if (starts_with_ci(line + 1, line_end, "SimLife]")) {
                q = skip_inline_space(line + 9, line_end);
                /* Only trailing space / a ';' comment may follow
                 * the section header. */
                in_simlife = q >= line_end || *q == ';';
            }
        } else if (in_simlife) {
            static const struct {
                const char *key;
                size_t offset;
            } keys[3] = {{"music", offsetof(SoundMainConfig, music_on)},
                         {"animalsound",
                          offsetof(SoundMainConfig, animal_sound_on)},
                         {"othersound",
                          offsetof(SoundMainConfig, other_sound_on)}};
            for (int i = 0; i < 3; ++i) {
                size_t klen = strlen(keys[i].key);
                if (starts_with_ci(line, line_end, keys[i].key)) {
                    const char *eq =
                        skip_inline_space(line + klen, line_end);
                    long v;
                    if (eq < line_end && *eq == '=' &&
                        parse_line_int(eq + 1, line_end, &v)) {
                        bool *field =
                            (bool *)((char *)self + keys[i].offset);
                        *field = v != 0;
                        ++applied;
                    }
                }
            }
        }
        if (!nl) break;
        p = nl + 1;
    }
    return applied;
}
SlString sound_main_config_profile_text(const SoundMainConfig *self) {
    SlString out;
    char buf[128];
    sl_string_init(&out);
    if (!self) return out;
    snprintf(buf, sizeof buf,
             "[SimLife]\nmusic=%d\nanimalsound=%d\nothersound=%d\n",
             self->music_on ? 1 : 0, self->animal_sound_on ? 1 : 0,
             self->other_sound_on ? 1 : 0);
    sl_string_assign(&out, buf);
    return out;
}

/* --- Adoption layer ------------------------------------------------- */
void SoundMainHooks_init(SoundMainHooks *self) {
    memset(self, 0, sizeof *self);
}
void SoundMainStats_init(SoundMainStats *self) {
    memset(self, 0, sizeof *self);
    self->current_song = -1;
    self->last_song_volume = -1;
}
void SoundMain_init(SoundMain *self, PcmSink *sink,
                    const SoundMainHooks *hooks,
                    const SoundMainConfig *config) {
    memset(self, 0, sizeof *self);
    if (config) {
        self->config = *config;
    } else {
        SoundMainConfig_init(&self->config);
    }
    if (hooks) {
        self->hooks = *hooks;
    } else {
        SoundMainHooks_init(&self->hooks);
    }
    SoundPlayer_init(&self->player, sink);
    SoundPlayer_init(&self->sfx_player, sink);
    SfxRateLimiter_init(&self->limiter);
    SoundMainStats_init(&self->stats);
    self->cycle_code = SOUND_SZ_CODE_BASE;
    self->mm_sound = true;
}
void SoundMain_free(SoundMain *self) {
    SoundPlayer_free(&self->player);
    SoundPlayer_free(&self->sfx_player);
    SfxRateLimiter_free(&self->limiter);
    SoundMainHooks_init(&self->hooks);
    SoundMainStats_init(&self->stats);
}
static bool sound_main_cfg_silences(const SoundMain *self) {
    return self->config.cfg_sound_mode_gates &&
           self->config.sound_mode_present &&
           self->config.sound_mode == 0;
}
/* Effective master gain: the setter clamps to 0..512, but the
 * config struct is public, so clamp again at use -- a directly
 * assigned INT_MAX overflowed 6000 * gain in begin_song and
 * sample * gain in scale_pcm (session-19 hunt 5). */
static int effective_gain_q8(const SoundMain *self) {
    int g = self->config.master_gain_q8;
    if (g < 0) g = 0;
    if (g > 512) g = 512;
    return g;
}
static void scale_pcm(PcmBuffer *pcm, int gain_q8) {
    if (gain_q8 < 0) gain_q8 = 0;
    if (gain_q8 > 512) gain_q8 = 512;
    if (gain_q8 == 256) return;
    for (size_t i = 0; i < pcm->samples.size; ++i) {
        int32_t v = (int32_t)((int64_t)pcm->samples.data[i] * gain_q8 /
                              256);
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        pcm->samples.data[i] = (int16_t)v;
    }
}
bool SoundMain_begin_song_index(SoundMain *self, int song_index,
                                int volume) {
    self->stats.last_song_volume = volume; /* dead arg, recorded */
    if (!self->config.music_on || sound_main_cfg_silences(self) ||
        !self->player.sink_ ||
        song_index < 0 || song_index >= SOUND_SONG_COUNT ||
        song_index == SOUND_SONG_MISSING ||
        !self->hooks.load_song_smf.fn) {
        ++self->stats.songs_dropped;
        return false;
    }
    SlBytes bytes;
    sl_bytes_init(&bytes);
    if (!self->hooks.load_song_smf.fn(self->hooks.load_song_smf.ctx,
                                      song_index, &bytes)) {
        sl_bytes_free(&bytes);
        ++self->stats.songs_dropped;
        return false;
    }
    Smf smf = parse_smf(sound_byte_span(bytes.data, bytes.size));
    sl_bytes_free(&bytes);
    MidiRenderOptions options;
    MidiRenderOptions_init(&options);
    options.sample_rate = PcmSink_sample_rate(self->player.sink_);
    if (options.sample_rate <= 0) options.sample_rate = 22050;
    /* Master gain only; the original volume arg is dead (header). */
    options.note_amplitude =
        6000 * effective_gain_q8(self) / 256;
    options.timbre_mode = self->config.timbre_mode;
    MidiRenderResult rendered = render_smf_to_pcm(&smf, &options);
    Smf_free(&smf);
    const bool ok = rendered.ok &&
                    SoundPlayer_enqueue(&self->player, &rendered.pcm,
                                        SoundPlayMode_Replace);
    MidiRenderResult_free(&rendered);
    if (!ok) {
        ++self->stats.songs_dropped;
        return false;
    }
    ++self->stats.songs_started;
    self->stats.current_song = song_index;
    return true;
}
bool SoundMain_begin_song_sz(SoundMain *self, int sz_code, int volume) {
    int index = sound_song_index_for_sz_code(sz_code);
    /* Compare without subtracting (INT_MIN overflowed, hunt 5);
     * below-base codes fall through with a negative index and
     * drop in begin_song_index, as the original drops at load. */
    if (sz_code > SOUND_SZ_CODE_BASE + SOUND_SONG_DIE) {
        self->stats.last_song_volume = volume;
        ++self->stats.songs_dropped;
        return false;
    }
    return SoundMain_begin_song_index(self, index, volume);
}
bool SoundMain_begin_title_song(SoundMain *self) {
    return SoundMain_begin_song_index(self, SOUND_SONG_TITLE,
                                      SOUND_SZ_VOLUME_TITLE);
}
bool SoundMain_cycle_next_song(SoundMain *self) {
    int code;
    /* cycle_code is internal state (init + this function), but it
     * is a public field: INT_MAX overflowed the increment below
     * (session-19 hunt 5).  Normalise anything outside the resting range
     * (base..base+8, never the skipped index 5) back to base. */
    if (self->cycle_code < SOUND_SZ_CODE_BASE ||
        self->cycle_code > SOUND_SZ_CODE_BASE + SOUND_SONG_DIE ||
        self->cycle_code == SOUND_SZ_CODE_BASE + SOUND_SONG_MISSING)
        self->cycle_code = SOUND_SZ_CODE_BASE;
    code = self->cycle_code;
    self->cycle_code += 1;
    if (self->cycle_code == SOUND_SZ_CODE_BASE + SOUND_SONG_MISSING)
        self->cycle_code += 1; /* skip index 5: no record */
    if (self->cycle_code > SOUND_SZ_CODE_BASE + SOUND_SONG_DIE)
        self->cycle_code = SOUND_SZ_CODE_BASE;
    return SoundMain_begin_song_sz(self, code, SOUND_SZ_VOLUME_TITLE);
}
void SoundMain_end_song(SoundMain *self) {
    SoundPlayer_stop(&self->player);
    self->stats.current_song = -1;
    ++self->stats.songs_ended;
}
bool SoundMain_play_sfx_id(SoundMain *self, int id, int qrand_value) {
    if (sound_main_cfg_silences(self) ||
        !sound_sfx_gate_allows(id, self->config.other_sound_on,
                               self->config.animal_sound_on)) {
        ++self->stats.sfx_dropped_gate;
        return false;
    }
    if (!SfxRateLimiter_should_play(&self->limiter, id)) {
        ++self->stats.sfx_dropped_limiter;
        return false;
    }
    SfxInfo info;
    memset(&info, 0, sizeof info);
    if (!sfx_info_for_id(id, &info) || !info.reachable ||
        !self->player.sink_ || !self->hooks.load_sfx_payload.fn) {
        ++self->stats.sfx_dropped_payload;
        return false;
    }
    SlBytes payload;
    sl_bytes_init(&payload);
    int payload_type = 0;
    if (!self->hooks.load_sfx_payload.fn(
            self->hooks.load_sfx_payload.ctx, info.index, &payload,
            &payload_type)) {
        sl_bytes_free(&payload);
        ++self->stats.sfx_dropped_payload;
        return false;
    }
    SoundDecodeResult decoded;
    SoundDecodeResult_init(&decoded);
    bool have = true;
    if (payload_type == 5) {
        int rate = sfx_rate_for_id(id, self->mm_sound, qrand_value);
        if (rate <= 0) rate = kDefaultRate;
        decoded = decode_dpcm_type5(
            sound_byte_span(payload.data, payload.size), rate);
    } else if (payload_type == 51) {
        decoded = decode_snd_type51(
            sound_byte_span(payload.data, payload.size));
    } else {
        have = false;
    }
    sl_bytes_free(&payload);
    if (have && decoded.ok)
        scale_pcm(&decoded.pcm, effective_gain_q8(self));
    const bool ok = have && decoded.ok &&
                    SoundPlayer_enqueue(&self->sfx_player, &decoded.pcm,
                                        SoundPlayMode_Queue);
    SoundDecodeResult_free(&decoded);
    if (!ok) {
        ++self->stats.sfx_dropped_payload;
        return false;
    }
    ++self->stats.sfx_played;
    return true;
}
bool SoundMain_daily_begin_song(SoundMain *self, int daily_code) {
    int index = sound_song_index_for_daily_code(daily_code);
    if (index < 0) {
        ++self->stats.songs_dropped;
        return false;
    }
    return SoundMain_begin_song_index(self, index,
                                      SOUND_SZ_VOLUME_EVENT);
}
bool SoundMain_daily_play_sound(SoundMain *self, int daily_code,
                                int qrand_value) {
    int id = sound_sfx_id_for_daily_code(daily_code);
    if (id < 0) {
        ++self->stats.sfx_dropped_gate;
        return false;
    }
    return SoundMain_play_sfx_id(self, id, qrand_value);
}
void SoundMain_beep(SoundMain *self) {
    ++self->stats.beeps;
    if (self->hooks.beep.fn) self->hooks.beep.fn(self->hooks.beep.ctx);
}
int SoundMain_toggle_animal_sound(SoundMain *self, bool driver_ok,
                                  bool can_play_pcm) {
    if (!driver_ok || !can_play_pcm) return -1;
    self->config.animal_sound_on = !self->config.animal_sound_on;
    return self->config.animal_sound_on ? 1 : 0;
}
int SoundMain_toggle_other_sound(SoundMain *self, bool driver_ok,
                                 bool can_play_pcm) {
    if (!driver_ok || !can_play_pcm) return -1;
    self->config.other_sound_on = !self->config.other_sound_on;
    return self->config.other_sound_on ? 1 : 0;
}
int SoundMain_toggle_music(SoundMain *self, bool driver_ok,
                           bool can_play_fm, bool option_key) {
    if (!driver_ok || !can_play_fm) return -1;
    self->config.music_on = !self->config.music_on;
    if (!self->config.music_on) {
        /* _SZ_ResumeSoundSys(); _SZ_EndSong(); _SZ_PauseSoundSys();
         * (resume/pause are retf stubs). */
        SoundMain_end_song(self);
    } else if (option_key) {
        /* Exact quirk: title restarts only with _gOptionKey set. */
        SoundMain_begin_title_song(self);
    }
    return self->config.music_on ? 1 : 0;
}
void SoundMain_deactivate(SoundMain *self) {
    SoundMain_end_song(self); /* _StopSong */
    SoundPlayer_stop(&self->sfx_player);
    if (!self->deactivated) {
        self->saved_music_on = self->config.music_on;
        self->saved_animal_on = self->config.animal_sound_on;
        self->saved_other_on = self->config.other_sound_on;
    }
    self->config.music_on = false;
    self->config.animal_sound_on = false;
    self->config.other_sound_on = false;
    self->deactivated = true;
}
void SoundMain_activate(SoundMain *self) {
    if (!self->deactivated) return;
    self->config.music_on = self->saved_music_on;
    self->config.animal_sound_on = self->saved_animal_on;
    self->config.other_sound_on = self->saved_other_on;
    self->deactivated = false;
    /* Original does not restart a song on activate. */
}
void SoundMain_tutorial_setup(SoundMain *self, bool can_play_pcm) {
    self->config.animal_sound_on = can_play_pcm;
    self->config.other_sound_on = can_play_pcm;
}
bool SoundMain_tutorial_completed(SoundMain *self) {
    (void)self;
    return false; /* _BagTheTutorial: no sound call */
}
/* Session 31: music and SFX are separate queues mixed at
 * advance, as the original's MIDI + sampled paths were. */
static size_t sound_main_mix_frames(SoundMain *self, size_t due) {
    PcmSink *sink = self->player.sink_;
    if (!sink || due == 0) return 0;
    int channels = PcmSink_channels(sink);
    if (channels < 1 || channels > 8) return 0;
    size_t written = 0;
    while (due > 0) {
        int16_t buf[4096];
        size_t chunk = due < 512 ? due : 512;
        memset(buf, 0, chunk * (size_t)channels * sizeof *buf);
        size_t a = SoundPlayer_pull_mix(&self->player, buf, chunk);
        size_t b = SoundPlayer_pull_mix(&self->sfx_player, buf, chunk);
        size_t n = a > b ? a : b;
        if (n == 0) break;
        PcmFrameSpan span = { buf, n * (size_t)channels };
        if (!PcmSink_write(sink, span)) break;
        written += n;
        due -= n;
        if (n < chunk) break;
    }
    self->stats.frames_written += written;
    return written;
}
size_t SoundMain_advance_ms(SoundMain *self, uint64_t delta_ms) {
    if (!self->player.sink_ || delta_ms == 0) return 0;
    uint64_t rate = (uint64_t)PcmSink_sample_rate(self->player.sink_);
    if (rate == 0) return 0;
    uint64_t units = delta_ms > (UINT64_MAX - self->advance_remainder) / rate
                         ? UINT64_MAX
                         : self->advance_remainder + delta_ms * rate;
    uint64_t due = units / 1000;
    self->advance_remainder = units % 1000;
    size_t queued = SoundPlayer_queued_frames(&self->player);
    size_t sq = SoundPlayer_queued_frames(&self->sfx_player);
    if (sq > queued) queued = sq;
    if (due > queued) due = queued;
    return sound_main_mix_frames(self, (size_t)due);
}
size_t SoundMain_flush(SoundMain *self) {
    size_t queued = SoundPlayer_queued_frames(&self->player);
    size_t sq = SoundPlayer_queued_frames(&self->sfx_player);
    if (sq > queued) queued = sq;
    return sound_main_mix_frames(self, queued);
}
void SoundMain_set_master_gain_q8(SoundMain *self, int gain_q8) {
    if (gain_q8 < 0) gain_q8 = 0;
    if (gain_q8 > 512) gain_q8 = 512;
    self->config.master_gain_q8 = gain_q8;
    if (gain_q8 == 0) {
        SoundMain_end_song(self);
        SoundPlayer_stop(&self->sfx_player);
    }
}

bool SoundMain_begin_song_smf(SoundMain *self, SoundByteSpan smf_bytes,
                              int song_id) {
    if (!self->player.sink_) {
        ++self->stats.songs_dropped;
        return false;
    }
    Smf smf = parse_smf(sound_byte_span(smf_bytes.data, smf_bytes.size));
    MidiRenderOptions options;
    MidiRenderOptions_init(&options);
    options.sample_rate = PcmSink_sample_rate(self->player.sink_);
    if (options.sample_rate <= 0) options.sample_rate = 22050;
    options.note_amplitude = 6000 * effective_gain_q8(self) / 256;
    options.timbre_mode = self->config.timbre_mode;
    MidiRenderResult rendered = render_smf_to_pcm(&smf, &options);
    Smf_free(&smf);
    const bool ok = rendered.ok &&
                    SoundPlayer_enqueue(&self->player, &rendered.pcm,
                                        SoundPlayMode_Replace);
    MidiRenderResult_free(&rendered);
    if (!ok) {
        ++self->stats.songs_dropped;
        return false;
    }
    ++self->stats.songs_started;
    self->stats.current_song = song_id;
    return true;
}
bool SoundMain_enqueue_sfx_pcm(SoundMain *self,
                               const PcmBuffer *pcm) {
    if (!self->sfx_player.sink_) return false;
    return SoundPlayer_enqueue(&self->sfx_player, pcm,
                               SoundPlayMode_Queue);
}
bool SoundMain_enqueue_pcm(SoundMain *self, const PcmBuffer *pcm,
                           SoundPlayMode mode) {
    if (!self->player.sink_) return false;
    return SoundPlayer_enqueue(&self->player, pcm, mode);
}

/* --- Hook adapters (session 13; see header) ------------------------- */
void SoundMain_begin_song_sz_cb(void *ctx, int16_t sz_code,
                                int16_t volume) {
    SoundMain_begin_song_sz((SoundMain *)ctx, sz_code, volume);
}
void SoundMain_begin_song_index_cb(void *ctx, int16_t song_index,
                                   int16_t volume) {
    SoundMain_begin_song_index((SoundMain *)ctx, song_index, volume);
}
void SoundMain_daily_begin_song_cb(void *ctx, int16_t daily_code) {
    SoundMain_daily_begin_song((SoundMain *)ctx, daily_code);
}
void SoundMain_daily_play_sound_cb(void *ctx, int16_t daily_code) {
    SoundMain_daily_play_sound((SoundMain *)ctx, daily_code, 0);
}
void SoundMain_play_sfx_id_cb(void *ctx, int16_t sfx_id) {
    SoundMain_play_sfx_id((SoundMain *)ctx, sfx_id, 0);
}

void engine_loop_sound_adapter(void *ctx, LoopSound sound) {
    /* Defined here, not engine_loops.c: simlife_core must not
     * depend on this win16_shim layer.  ctx = SoundMain*;
     * LoopSound values are the SFX ids; qrand 0 (see header). */
    SoundMain_play_sfx_id((SoundMain *)ctx, (int)sound, 0);
}
