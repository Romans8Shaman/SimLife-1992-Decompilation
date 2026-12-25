/* Sound main-loop adoption layer (session 12 slice D).
 *
 * What was already adopted before this slice (verified in tree):
 * main_loop.c owns a SoundPlayer over the caller's PcmSink,
 * advances it per timer frame, MainLoop_play_sfx_id /
 * MainLoop_begin_song_id exist, and main.c selects WavFile/SDL/
 * Null sinks and fills load_song_smf / load_sfx_payload hooks.
 * What was NOT adopted: nothing in the running port ever calls
 * play_sfx_id (engine/daily hooks are no-op/presentation-log in
 * world.c/daily.c), the title song is never started at startup,
 * the 0xfdac song-cycle mapping is wrong (see below), the
 * _PlayResourceSound gate truth table is approximated, and
 * SIMLIFEW.CFG / WIN.INI profile sound settings are unread.
 * This module is the missing layer.  Session 13 adopted it into
 * MainLoop (embedded SoundMain, exact gate, toggles, 0xfdac
 * cycle, advance; notes/session13_sound.md); world.c/daily.c
 * hook installation and the main.c title-song call remain the
 * coordinator's, via the adapters at the end of this header.
 *
 * Original call-site evidence (callgraph.json + Ghidra bodies +
 * loader_view.py immediates; full table in the trigger array
 * below and notes/session12_sound.md):
 *  * _PlayResourceSound(id): 23 direct sites, ids 10000..10010
 *    except 10005 (immediate return in the original).
 *  * _SZ_BeginSong(code, volume): 23 direct sites.  code is
 *    0x2af9+index, index 0..8, gated by _gMusicOn (14:0xb4f6);
 *    index 5 has no WINGALF type-20 record and the MAINWNDPROC
 *    cycle explicitly skips it.  Song index -> type-20 record,
 *    byte-identical to SOUND/ *.MID (md5-verified this session):
 *      0 DEATH  1 EVO  2 ALLDIE  3 MAN  4 PLAGUE
 *      5 (none) 6 TITLE 7 WARN   8 DIE
 *    Title (WINMAIN 11:0xea18, before _ShowIntro) and the
 *    0xfdac cycle and the music-on toggle (_DoCommandB 0x7d8,
 *    only when _gOptionKey != 0) use code 0x2aff (TITLE) /
 *    cycle, volume 0x7e=126; event songs use volume 0x3f=63
 *    (species-extinction DEATH uses 0x3e=62).
 *  * The volume argument is DEAD in this build: _SZ_BeginSong
 *    forwards [bp+8] to _myBeginSong, whose 1,848-byte body
 *    never reads [bp+8] (loader_view grep: only [bp+6], the
 *    song index, twice).  This closes the session-11 open item
 *    "song volume not yet mapped": there is nothing to map.
 *    The layer records the volume for stats/logging and does
 *    not apply it (applying it would be unfaithful).  A port
 *    master gain/mute is provided separately, default unity.
 *  * _SZ_EndSong: 9 sites (comet start, build-world, music-off
 *    toggle, load/save game, load/save species file/set).
 *    _StopSong also called directly on app deactivate
 *    (MAINWNDPROC), which saves and zeroes music/animal/other
 *    flags; activate restores them (no song restart).
 *  * _SZ_ServiceSong/_SZ_PauseSoundSys/_SZ_ResumeSoundSys are
 *    1-byte retf stubs; _SZ_SoundIsDone returns 1.  The 57
 *    ServiceSong sites are faithful no-ops.
 *  * _QBeep is MessageBeep (6 sites): a platform beep hook,
 *    not sampled PCM.
 *  * _ShowIntro (presentation) makes no sound call; the title
 *    song starts before it.  _BagTheTutorial (tutorial
 *    completion) makes no sound call.  _SetupTutorial forces
 *    _gAnimalSoundOn=_gSoundOn=1, each ANDed with can-play-PCM.
 *
 * Gate truth table of _PlayResourceSound (decompiled body,
 * session 12 re-read; sfx_trace.md summary was incomplete):
 *  animal ids {10001,10002,10004,10006}: require animal_on,
 *    then the per-id rate limiter (first 2, then 1/16, 1/128,
 *    1/1024); they play in both other_on branches.
 *  ids {10000,10003,10007}: play when other_on; when other_on
 *    is clear they fall through to the animal branch and play
 *    iff animal_on (rate 0 -> driver default, type 121).
 *  ids {10008,10009,10010}: always fall through to the animal
 *    branch: play iff animal_on, even when other_on is set.
 *  Net: only (other_on=0, animal_on=0) silences everything;
 *  other_on alone silences 10008..10010 and the animal ids.
 *  main_loop.c's current gate (drop only when both are off)
 *  is therefore wrong for animal_off cases; adopt this layer.
 *
 * Config evidence:
 *  * WINMAIN reads WIN.INI [SimLife] via GetProfileInt after
 *    _snd_Install: music/animalsound/othersound (plus
 *    autoscroll/messages/updateall/followselected), defaults =
 *    the then-current globals (music 0 from _InitSomeCommonStuff,
 *    other 1, animal 0 BSS [no init assignment found]), then
 *    mirrors music -> ds:0x2e2c and animal|other -> ds:0x2e2e
 *    (the _myBeginSong/_myBeginSound entry gates), then starts
 *    the title song.  Exit writes the profile back (WriteProfile-
 *    String x7, winmain_map.md).
 *  * SIMLIFEW.CFG (36 B on disc): "Display Mode: ?" /
 *    "Sound Mode: 1".  No reader of the Sound Mode value was
 *    found in the decompiled bodies searched this session, and
 *    oracle attempt a09 (Sound Mode 0) was inconclusive.
 *    sound_mode==0 disabling all sound is therefore a labelled
 *    HYPOTHESIS in this layer, off unless the coordinator
 *    enables cfg_sound_mode_gates.
 *
 * Bring-your-own-data: payloads arrive through hooks (the same
 * shapes main_loop.c already uses).  No audio data in the repo.
 * Deterministic headless verification: drive the explicit clock
 * (advance_ms/flush) into a MemorySink and checksum with
 * pcm_checksum_fnv1a64; no device needed.  C17 only. */
#ifndef SIMLIFE_SOUND_MAIN_H
#define SIMLIFE_SOUND_MAIN_H

#include "c_util.h"
#include "midi.h"
#include "sound.h"

/* --- Song identity -------------------------------------------------- */
enum {
    SOUND_SONG_DEATH = 0,
    SOUND_SONG_EVO = 1,
    SOUND_SONG_ALLDIE = 2,
    SOUND_SONG_MAN = 3,
    SOUND_SONG_PLAGUE = 4,
    SOUND_SONG_MISSING = 5, /* no type-20 record; cycle skips it */
    SOUND_SONG_TITLE = 6,
    SOUND_SONG_WARN = 7,
    SOUND_SONG_DIE = 8,
    SOUND_SONG_COUNT = 9
};
enum {
    SOUND_SZ_CODE_BASE = 0x2af9, /* _SZ_BeginSong code = base+index */
    SOUND_SZ_VOLUME_TITLE = 0x7e,
    SOUND_SZ_VOLUME_EVENT = 0x3f,
    SOUND_SZ_VOLUME_DEATH = 0x3e
};
/* "DEATH"/"EVO"/.../"TITLE"/...; NULL for index 5 and out of range.
 * Names are the SOUND/ *.MID basenames the type-20 records match. */
const char *sound_song_name(int song_index);
/* Raw _SZ_BeginSong code -> index.  The original compare is
 * signed (lea ax,[code-base]; cmp ax,9; jge): index >= 9 is
 * rejected (-1 here), codes below the base pass with a negative
 * index and drop at load -- faithful quirk, pinned in tests. */
int sound_song_index_for_sz_code(int sz_code);
int sound_sz_code_for_song_index(int song_index); /* -1 if invalid */
/* Port code-space adapters (the three incompatible spaces found):
 * daily.c begin_song code k is the Ghidra "+k" offset from 0x2af8,
 * so index = k-1 (plague 5->PLAGUE, heat/flood/etc 8->WARN,
 * dozer 4->MAN, autospeciate 2->EVO); daily play_sound code k is
 * 10006+k (plague/crater/fire/teleport/dozer).  engine_loops.c
 * begin_song passes only the volume (0x3e/0x3f) and has lost the
 * song: no adapter can recover it -- use the explicit helpers
 * sound_song_for_extinction()/sound_song_for_hilite_death(). */
int sound_song_index_for_daily_code(int daily_code);
int sound_sfx_id_for_daily_code(int daily_code); /* -1 if invalid */
int sound_song_for_extinction(bool whole_population_zero);
int sound_song_volume_for_extinction(bool whole_population_zero);
int sound_song_for_hilite_death(void); /* DIE, volume 0x3f */

/* --- SFX identity --------------------------------------------------- */
typedef enum {
    SoundSfx_EditPlace = 10000,   /* _ProcEditEvent x3, _SquirtAnOrgot */
    SoundSfx_Birth = 10001,       /* _DoAnimalGestation, _DoCheats x4 */
    SoundSfx_Kill = 10002,        /* _KillOffOrgotWithCellStuff, _KillOff */
    SoundSfx_EditEvent10003 = 10003, /* _ProcEditEvent 6:0x8ed4 */
    SoundSfx_Mate = 10004,        /* _TryToMateThePair */
    SoundSfx_Unreachable = 10005, /* immediate return in original */
    SoundSfx_PlagueSpread = 10006,/* plague start, tick health, gen. */
    SoundSfx_Crater = 10007,      /* _DrawCrater */
    SoundSfx_Fire = 10008,        /* _StartAFire, _DoFire */
    SoundSfx_Teleport = 10009,    /* _TeleportDisaster, _DoCheats x2 */
    SoundSfx_Dozer = 10010        /* _DoDozer */
} SoundSfxId;
/* Exact _PlayResourceSound gate (before the rate limiter):
 * true = this id can play under these flags.  10005/unknown false. */
bool sound_sfx_gate_allows(int id, bool other_sound_on,
                           bool animal_sound_on);
bool sound_sfx_is_animal_id(int id); /* limiter + animal gate set */

/* --- Trigger table (all direct original call sites) ----------------- */
typedef enum {
    SoundTrigger_Sfx,      /* _PlayResourceSound(id) */
    SoundTrigger_BeginSong,/* _SZ_BeginSong(code, volume) */
    SoundTrigger_EndSong,  /* _SZ_EndSong() */
    SoundTrigger_StopSong, /* _StopSong() direct (deactivate) */
    SoundTrigger_Beep      /* _QBeep() = MessageBeep */
} SoundTriggerKind;
typedef struct {
    SoundTriggerKind kind;
    const char *caller; /* original function name */
    const char *site;   /* seg:off of the call */
    int id;             /* SFX id, or song index (-1 = variable) */
    int volume;         /* BeginSong volume (dead arg, recorded) */
    const char *event;  /* what game event this is */
} SoundTrigger;
const SoundTrigger *sound_trigger_table(size_t *count);
size_t sound_trigger_count_of_kind(SoundTriggerKind kind);

/* --- Config --------------------------------------------------------- */
typedef struct {
    bool music_on;        /* _gMusicOn, default 0 */
    bool animal_sound_on; /* _gAnimalSoundOn, default 0 (BSS) */
    bool other_sound_on;  /* _gSoundOn, default 1 */
    int sound_mode;       /* SIMLIFEW.CFG "Sound Mode", default 1 */
    bool sound_mode_present;
    bool cfg_sound_mode_gates; /* hypothesis, default false */
    int master_gain_q8;   /* port addition: 256 = unity, 0 = mute */
    int timbre_mode;      /* port addition: SynthTimbreMode */
} SoundMainConfig;
void SoundMainConfig_init(SoundMainConfig *self);
/* Parse SIMLIFEW.CFG text ("Sound Mode: N" line; Display Mode is
 * ignored here).  Returns true when a Sound Mode line was found.
 * Malformed/absent leaves the config unchanged. */
bool sound_main_config_parse_cfg(SoundMainConfig *self,
                                 const char *text);
/* Parse WIN.INI-style profile text: [SimLife] music=/animalsound=/
 * othersound= integer values (GetProfileInt semantics: missing key
 * keeps the current value, which is the original's default rule).
 * Returns the number of recognised keys applied. */
int sound_main_config_parse_profile(SoundMainConfig *self,
                                    const char *text);
/* Serialise the three profile keys for exit write-back.
 * Returned string is caller-owned (sl_string_free). */
SlString sound_main_config_profile_text(const SoundMainConfig *self);

/* --- Adoption layer ------------------------------------------------- */
typedef struct {
    bool (*fn)(void *ctx, int song_index, SlBytes *out);
    void *ctx;
} SoundMainLoadSongHook; /* WINGALF type 20 payload (SMF bytes) */
typedef struct {
    bool (*fn)(void *ctx, int wingalf_index, SlBytes *out_payload,
               int *out_type);
    void *ctx;
} SoundMainLoadSfxHook; /* type 51 preferred, else type 5 */
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} SoundMainBeepHook; /* _QBeep / MessageBeep */
typedef struct {
    SoundMainLoadSongHook load_song_smf;
    SoundMainLoadSfxHook load_sfx_payload;
    SoundMainBeepHook beep;
} SoundMainHooks;
void SoundMainHooks_init(SoundMainHooks *self);

typedef struct {
    uint64_t sfx_played, sfx_dropped_gate, sfx_dropped_limiter,
        sfx_dropped_payload;
    uint64_t songs_started, songs_dropped, songs_ended;
    uint64_t beeps;
    int current_song;    /* index or -1 */
    int last_song_volume;/* dead original arg, recorded */
    uint64_t frames_written;
} SoundMainStats;
void SoundMainStats_init(SoundMainStats *self);

typedef struct {
    /* player FIRST, deliberately: MainLoop embeds SoundMain in a
     * union with a SoundPlayer member of the same address, so the
     * pre-session-13 `loop.player` spelling (main.c, mainloop8
     * test) keeps working unchanged.  Do not reorder. */
    SoundPlayer player;      /* music queue, over caller's sink */
    SoundPlayer sfx_player;  /* session 31: SFX queue, mixed with
     * music at advance (was: one FIFO, SFX waited behind song) */
    SoundMainConfig config;
    SoundMainHooks hooks;
    SfxRateLimiter limiter;
    SoundMainStats stats;
    int cycle_code;          /* MAINWNDPROC 0x23ac raw SZ code */
    bool deactivated;
    bool saved_music_on, saved_animal_on, saved_other_on;
    uint64_t advance_remainder; /* sub-frame carry */
    bool mm_sound;           /* _IsMMSound branch for SFX rates */
} SoundMain;
/* sink/hooks/config may be NULL (defaults: unity gain, flags as
 * SoundMainConfig_init).  self must be zeroed or freed. */
void SoundMain_init(SoundMain *self, PcmSink *sink,
                    const SoundMainHooks *hooks,
                    const SoundMainConfig *config);
void SoundMain_free(SoundMain *self);

/* _SZ_BeginSong(code, volume): exact range + music gate; renders
 * the type-20 SMF through the session-11 synth (mono, sink rate,
 * Replace mode) at master gain.  Volume recorded, not applied. */
bool SoundMain_begin_song_sz(SoundMain *self, int sz_code, int volume);
bool SoundMain_begin_song_index(SoundMain *self, int song_index,
                                int volume);
/* WINMAIN startup: TITLE at volume 126 (before _ShowIntro). */
bool SoundMain_begin_title_song(SoundMain *self);
/* MAINWNDPROC 0xfdac cycle, exact: play current raw code at
 * volume 126, increment, skip 0x2afe (index 5), wrap past
 * 0x2b01 to 0x2af9.  Initial cycle_code is 0x2af9 [assumption:
 * DGROUP initial value of 0x23ac not recovered; see notes]. */
bool SoundMain_cycle_next_song(SoundMain *self);
/* _SZ_EndSong/_StopSong: stop the player queue, clear current. */
void SoundMain_end_song(SoundMain *self);
/* _PlayResourceSound(id): exact gate + limiter + decode + queue
 * (Queue mode).  qrand_value is the caller's QRand jitter draw
 * for the rate table (0 = deterministic base rate). */
bool SoundMain_play_sfx_id(SoundMain *self, int id, int qrand_value);
/* Daily/engine adapter entry points (see code-space note above). */
bool SoundMain_daily_begin_song(SoundMain *self, int daily_code);
bool SoundMain_daily_play_sound(SoundMain *self, int daily_code,
                                int qrand_value);
/* _QBeep: counts and forwards to the beep hook (may be unset). */
void SoundMain_beep(SoundMain *self);
/* _DoCommandB toggles 0x7d7/0x7d8/0x801, exact incl. driver
 * capability gates and the _gOptionKey title-restart quirk.
 * Returns the new flag value, or -1 when the toggle was refused
 * (driver/capability absent -> original shows a text record). */
int SoundMain_toggle_animal_sound(SoundMain *self, bool driver_ok,
                                  bool can_play_pcm);
int SoundMain_toggle_other_sound(SoundMain *self, bool driver_ok,
                                 bool can_play_pcm);
int SoundMain_toggle_music(SoundMain *self, bool driver_ok,
                           bool can_play_fm, bool option_key);
/* MAINWNDPROC activate/deactivate: deactivate stops the song and
 * saves+zeroes the three flags; activate restores them and does
 * NOT restart a song. */
void SoundMain_deactivate(SoundMain *self);
void SoundMain_activate(SoundMain *self);
/* _SetupTutorial sound effects: animal=other=1 ANDed with
 * can-play-PCM.  Tutorial completion (_BagTheTutorial) has no
 * sound effect; SoundMain_tutorial_completed is a documented
 * no-op returning false (nothing played). */
void SoundMain_tutorial_setup(SoundMain *self, bool can_play_pcm);
bool SoundMain_tutorial_completed(SoundMain *self);
/* Explicit clock, as SoundPlayer: advance/flush to the sink.
 * Flush + MemorySink + pcm_checksum_fnv1a64 is the deterministic
 * headless verification path. */
size_t SoundMain_advance_ms(SoundMain *self, uint64_t delta_ms);
size_t SoundMain_flush(SoundMain *self);
/* Port master gain/mute (not an original control): 0..512 q8.
 * Muting (0) also stops queued audio, like a mute should. */
void SoundMain_set_master_gain_q8(SoundMain *self, int gain_q8);
/* Ungated SMF render+enqueue (Replace): the port --song CLI path,
 * NOT _SZ_BeginSong (no music gate, no dead volume).  song_id is
 * recorded in stats.current_song (-1 = unknown).  Session 13:
 * MainLoop_begin_song_smf delegates here. */
bool SoundMain_begin_song_smf(SoundMain *self, SoundByteSpan smf_bytes,
                              int song_id);
/* Copies *pcm into the queue (caller keeps ownership). */
bool SoundMain_enqueue_sfx_pcm(SoundMain *self,
                               const PcmBuffer *pcm);
bool SoundMain_enqueue_pcm(SoundMain *self, const PcmBuffer *pcm,
                           SoundPlayMode mode);

/* --- Hook adapters (session 13) -------------------------------------
 * Exact-shape callbacks with ctx = SoundMain*, for the four port
 * code spaces.  The coordinator installs these where the hooks
 * live (world.c/daily.c are outside the sound slice); the caller
 * must sync flags into config first (MainLoop does this on every
 * delegate; a bare SoundMain owner owns its config directly).
 * All adapters pass qrand_value 0: QRand pitch jitter is NOT
 * plumbed (see notes/session13_sound.md) because _QRand 5:0x0014
 * draws from the shared CRT rand stream and drawing it here would
 * change the simulation RNG sequence / BREMSBIZ checksum.  Pitch
 * is therefore the deterministic base rate, a labelled deviation
 * from the original when SFX are audible. */
/* sim_one DisasterHooks.begin_song: raw _SZ_BeginSong code
 * (e.g. 0x2b00 WARN from _StartHeatWave 2:0x5b2f) + volume. */
void SoundMain_begin_song_sz_cb(void *ctx, int16_t sz_code,
                                int16_t volume);
/* engine_loops EngineLoopHooks.begin_song: song INDEX (0..8)
 * + volume (DIE 8/0x3f at _KillOffOrgot 3:0x8ce6; extinction
 * ALLDIE 2/0x3f or DEATH 0/0x3e at 3:0x905d / 3:0x90d5). */
void SoundMain_begin_song_index_cb(void *ctx, int16_t song_index,
                                   int16_t volume);
/* daily DailyWorldIO.begin_song: daily code k = index+1
 * (plague 5, WARN 8, MAN 4, EVO 2); volume 0x3f. */
void SoundMain_daily_begin_song_cb(void *ctx, int16_t daily_code);
/* daily DailyWorldIO.play_sound: daily code k = sfx id-10006
 * (0 plague-spread .. 4 dozer).  qrand 0, see above. */
void SoundMain_daily_play_sound_cb(void *ctx, int16_t daily_code);
/* Generic _PlayResourceSound(id) adapter, qrand 0.  engine_loops
 * has its own LoopSound-typed adapter (engine_loops.h) because
 * that hook's parameter is the LoopSound enum, whose values are
 * exactly these ids. */
void SoundMain_play_sfx_id_cb(void *ctx, int16_t sfx_id);

#endif /* SIMLIFE_SOUND_MAIN_H */
