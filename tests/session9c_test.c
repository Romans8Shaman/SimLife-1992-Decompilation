/* Session-9 slice C tests: remaining daily hooks lifted
 * (_DrawCrater, menu disaster bodies), autospeciated-species
 * save append round-trip, main-loop menu/tutor/audio wiring
 * dispatching to real actions.  Synthetic checks always run;
 * argv[1] = user-supplied SIMLIFE dir enables the disc
 * autospeciate+save check.  NOTE: not yet in CMakeLists
 * (tests/CMake owned by parallel slice A this session);
 * build manually against simlife_core + win16_shim +
 * simlife_platform, or wire as session9c_test like save_test. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "daily.h"
#include "main_loop.h"
#include "sim_init.h"
#include "world.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(cond, ...)                                       \
    do {                                                       \
        ++g_checks;                                            \
        if (!(cond)) {                                         \
            ++g_failures;                                      \
            printf("FAIL %s:%d ", __FILE__, __LINE__);         \
            printf(__VA_ARGS__);                               \
            printf("\n");                                      \
        }                                                      \
    } while (0)

/* ---- synthetic DailyWorldIO fixture -------------------------- */
typedef struct {
    SimState state;
    SimRng rng;
    WeatherFactors weather;
    uint8_t cell_lo[64 * 64];
    uint8_t pres[64 * 64];
    uint8_t plant_cell[64 * 64];
    uint8_t animal_cell[64 * 64];
    DailyWorldIO io;
    int kills_plant, kills_animal, sounds, songs, dialogs;
    int last_news, last_event;
} Fixture;

static void fx_kill(void *ctx, bool is_animal, int16_t species,
                    int32_t cell) {
    Fixture *f = (Fixture *)ctx;
    (void)species;
    if (is_animal) {
        ++f->kills_animal;
        f->animal_cell[cell] = 0;
    } else {
        ++f->kills_plant;
        f->plant_cell[cell] = 0;
    }
}
static void fx_sound(void *ctx, int16_t code) {
    (void)code;
    ++((Fixture *)ctx)->sounds;
}
static void fx_song(void *ctx, int16_t code) {
    (void)code;
    ++((Fixture *)ctx)->songs;
}
static void fx_dialog(void *ctx, int16_t code) {
    (void)code;
    ++((Fixture *)ctx)->dialogs;
}
static void fx_disaster_over(void *ctx, int16_t news, int16_t event) {
    Fixture *f = (Fixture *)ctx;
    f->last_news = news;
    f->last_event = event;
}

static void fixture_init(Fixture *f, int32_t seed) {
    memset(f, 0, sizeof *f);
    SimState_init(&f->state);
    init_globals(&f->state, &f->rng, NULL, NULL, NULL);
    SimRng_set_qrand_seed(&f->rng, seed);
    WeatherFactors_init(&f->weather);
    DailyWorldIO_init(&f->io);
    f->io.state = &f->state;
    f->io.rng = &f->rng;
    f->io.weather = &f->weather;
    f->io.cell_lo = f->cell_lo;
    f->io.pres = f->pres;
    f->io.plant_cell = f->plant_cell;
    f->io.animal_cell = f->animal_cell;
    f->io.cols = 64;
    f->io.rows = 64;
    f->io.num_cells = 64 * 64;
    f->io.kill_orgot.fn = fx_kill;
    f->io.kill_orgot.ctx = f;
    f->io.play_sound.fn = fx_sound;
    f->io.play_sound.ctx = f;
    f->io.begin_song.fn = fx_song;
    f->io.begin_song.ctx = f;
    f->io.show_disaster_dialog.fn = fx_dialog;
    f->io.show_disaster_dialog.ctx = f;
    f->io.disaster_over.fn = fx_disaster_over;
    f->io.disaster_over.ctx = f;
    f->last_news = -1;
    f->last_event = -1;
}

static void check_crater(void) {
    Fixture a, b;
    int rim = 0, interior = 0, i;
    fixture_init(&a, 12345);
    fixture_init(&b, 12345);
    for (i = 0; i < 64 * 64; ++i) {
        a.plant_cell[i] = b.plant_cell[i] = 0x80 | 0x60;
        a.animal_cell[i] = b.animal_cell[i] = 0x81;
        a.cell_lo[i] = b.cell_lo[i] = 0x40;
    }
    a.state.gWorldSize = b.state.gWorldSize = 0x10;
    draw_crater(&a.io, false);
    draw_crater(&b.io, true); /* argument ignored, as original */
    CHECK(a.sounds == 1, "crater play_sound %d", a.sounds);
    CHECK(memcmp(a.pres, b.pres, sizeof a.pres) == 0,
          "crater deterministic / big ignored");
    CHECK(memcmp(a.cell_lo, b.cell_lo, sizeof a.cell_lo) == 0,
          "crater cell_lo deterministic");
    for (i = 0; i < 64 * 64; ++i) {
        if ((a.pres[i] & 0x78) == 8) ++rim;
        if ((a.pres[i] & 0x78) >= 0x38) ++interior;
    }
    CHECK(rim > 0, "crater rim cells %d", rim);
    CHECK(interior > 0, "crater interior cells %d", interior);
    CHECK(a.kills_plant > 0 && a.kills_animal > 0,
          "crater kills p=%d a=%d", a.kills_plant, a.kills_animal);
    /* Comet path uses the lifted crater when no hook is set. */
    fixture_init(&a, 999);
    a.state.gWorldSize = 0;
    do_comet_strike(&a.io);
    rim = 0;
    for (i = 0; i < 64 * 64; ++i)
        if ((a.pres[i] & 0x78) != 0) ++rim;
    CHECK(rim > 0, "comet crater cells %d", rim);
    CHECK(a.state.gColdWaveInProgress == 1, "comet cold wave");
}

static void check_menu_disaster_bodies(void) {
    Fixture f;
    int i;
    fixture_init(&f, 777);
    f.state.gFloodInProgress = 1;
    f.state.gAutoFloodDisaster = 1;
    daily_end_of_flood(&f.io);
    CHECK(f.state.gEndingFlood == 1 && f.state.gFloodInProgress == 0 &&
              f.state.gAutoFloodDisaster == 0,
          "end_of_flood flags");
    CHECK(f.last_news == 7 && f.last_event == 10,
          "end_of_flood news %d/%d", f.last_news, f.last_event);

    fixture_init(&f, 777);
    f.state.gDroughtInProgress = 1;
    f.state.gAutoDroughtDisaster = 1;
    f.weather.year_rain_factor = 100;
    f.weather.shifted_rain = 10;
    daily_end_of_drought(&f.io);
    CHECK(f.state.gEndingDrought == 1 &&
              f.state.gDroughtInProgress == 0 &&
              f.state.gAutoDroughtDisaster == 0,
          "end_of_drought flags");
    CHECK(f.weather.year_rain_factor == 108 &&
              f.weather.shifted_rain == 11,
          "end_of_drought rain %d/%d", f.weather.year_rain_factor,
          f.weather.shifted_rain);
    CHECK(f.last_news == 8 && f.last_event == 0x2b,
          "end_of_drought news %d/%d", f.last_news, f.last_event);

    /* Dozer: dry land found, song/dialog/history/dir set. */
    fixture_init(&f, 4242);
    f.state.gPoacherInProgress = 1;
    start_dozer(&f.io);
    CHECK(f.state.gPoacherInProgress == 1, "start_dozer stays on");
    CHECK(f.songs == 1 && f.dialogs == 1, "start_dozer song/dialog");
    CHECK(f.state.gDozerDir >= 0 && f.state.gDozerDir < 8,
          "start_dozer dir %d", f.state.gDozerDir);
    CHECK(f.state.gDozerCellnum >= 0 &&
              f.state.gDozerCellnum < 64 * 64,
          "start_dozer cell %d", f.state.gDozerCellnum);
    end_dozer(&f.io);
    CHECK(f.state.gPoacherInProgress == 0 &&
              f.state.gAutoPoacherDisaster == 0,
          "end_dozer flags");
    CHECK(f.last_news == 9 && f.last_event == 0x13,
          "end_dozer news %d/%d", f.last_news, f.last_event);

    /* Dozer: all water -> failure path turns poacher off. */
    fixture_init(&f, 4242);
    for (i = 0; i < 64 * 64; ++i) f.cell_lo[i] = 0x40;
    f.state.gPoacherInProgress = 1;
    start_dozer(&f.io);
    CHECK(f.state.gPoacherInProgress == 0, "start_dozer fail off");
    CHECK(f.last_news == 10 && f.last_event == 0,
          "start_dozer fail news %d/%d", f.last_news, f.last_event);

    /* Extinguish: burning staged plants killed, flags set. */
    fixture_init(&f, 31337);
    f.state.gErosionFactor = 1;
    f.state.gAutoFireDisaster = 1;
    for (i = 0; i < 64 * 64; i += 97) {
        f.pres[i] = 6;
        f.plant_cell[i] = 0x80 | 0x60;
    }
    extinguish_fires(&f.io);
    CHECK(f.kills_plant > 0, "extinguish kills %d", f.kills_plant);
    CHECK(f.state.gAutoFireDisaster == 0 &&
              f.state.gDrawAllMapCells == 1 &&
              f.state.gDrawAllEditTiles == 1,
          "extinguish flags");
    CHECK(f.last_news == 4 && f.last_event == 0x11,
          "extinguish news %d/%d", f.last_news, f.last_event);
}

/* ---- main loop: menu/tutor/audio dispatch -------------------- */
typedef struct {
    int disaster_ids[16];
    int disasters;
    int world_ticks;
    int saves;
    int tutor_msgs;
} LoopCtx;

static void loop_disaster(void *ctx, int id, bool on) {
    LoopCtx *c = (LoopCtx *)ctx;
    if (c->disasters < 16)
        c->disaster_ids[c->disasters] = id | (on ? 0x10000 : 0);
    ++c->disasters;
}
static void loop_tick(void *ctx, int ticks) {
    ((LoopCtx *)ctx)->world_ticks += ticks;
}
static bool loop_save(void *ctx, bool save_as) {
    (void)save_as;
    ++((LoopCtx *)ctx)->saves;
    return true;
}
static void loop_tutor_msg(void *ctx, const TutorState *state) {
    (void)state;
    ++((LoopCtx *)ctx)->tutor_msgs;
}
static bool loop_load_sfx(void *ctx, int index, SlBytes *out,
                          int *out_type) {
    int i;
    (void)ctx;
    (void)index;
    /* Synthetic type-5 DPCM: delta table + packed nibbles. */
    sl_bytes_resize(out, 16 + 64);
    for (i = 0; i < 16; ++i) out->data[i] = (uint8_t)(i - 8);
    for (i = 16; i < 16 + 64; ++i) out->data[i] = 0x88;
    *out_type = 5;
    return true;
}

static void check_main_loop(void) {
    SimState sim;
    SimRng rng;
    MemorySink sink;
    MainLoop loop;
    GameInputHandler input;
    MainLoopHooks hooks;
    InputHooks input_hooks;
    LoopCtx ctx;
    int i, found_id = -1;
    SfxInfo info;

    memset(&ctx, 0, sizeof ctx);
    SimState_init(&sim);
    init_globals(&sim, &rng, NULL, NULL, NULL);
    sim.gSoundOn = 1;
    sim.gAnimalSoundOn = 1;
    sim.gMusicOn = 1;
    MemorySink_init(&sink, 22050, 1);
    MainLoopHooks_init(&hooks);
    hooks.disaster_body.fn = loop_disaster;
    hooks.disaster_body.ctx = &ctx;
    hooks.tick_world.fn = loop_tick;
    hooks.tick_world.ctx = &ctx;
    hooks.save_game.fn = loop_save;
    hooks.save_game.ctx = &ctx;
    hooks.tutor_message.fn = loop_tutor_msg;
    hooks.tutor_message.ctx = &ctx;
    hooks.load_sfx_payload.fn = loop_load_sfx;
    hooks.load_sfx_payload.ctx = &ctx;
    MainLoop_init(&loop, &sim, MemorySink_as_sink(&sink), &hooks);
    MainLoop_make_input_hooks(&loop, &input_hooks);
    GameInputHandler_init(&input, &sim, &input_hooks);
    MainLoop_bind_input(&loop, &input);

    /* Disaster menu command 0xfd51 = plague byte 0x51: flag
     * toggles and the body hook fires, twice (on, off). */
    MainLoop_dispatch_command(&loop, 0xfd51);
    CHECK(sim.gPlagueInProgress == 1, "menu plague on");
    CHECK(ctx.disasters == 1 &&
              ctx.disaster_ids[0] == (0x888 | 0x10000),
          "menu plague body %d", ctx.disasters);
    MainLoop_dispatch_command(&loop, 0xfd51);
    CHECK(sim.gPlagueInProgress == 0, "menu plague off");
    CHECK(ctx.disasters == 2 && ctx.disaster_ids[1] == 0x888,
          "menu plague body off");
    CHECK(loop.stats.do_commands_handled >= 2,
          "do_commands handled %llu",
          (unsigned long long)loop.stats.do_commands_handled);

    /* Speed command + timer frame ticks the world. */
    MainLoop_do_command(&loop, 2);
    for (i = 0; i < 20; ++i)
        MainLoop_on_timer_frame(&loop, 34, true);
    CHECK(ctx.world_ticks > 0, "timer world ticks %d",
          ctx.world_ticks);
    CHECK(loop.stats.frames == 20, "frames %llu",
          (unsigned long long)loop.stats.frames);

    /* Tutor: setup installs state; frames drive the engine. */
    MainLoop_start_tutorial(&loop);
    CHECK(MainLoop_tutor_active(&loop), "tutor active");
    for (i = 0; i < 40; ++i)
        MainLoop_on_timer_frame(&loop, 340, false);
    CHECK(loop.stats.tutor_engine_calls > 0, "tutor engine %llu",
          (unsigned long long)loop.stats.tutor_engine_calls);

    /* Audio: SFX id -> decode -> queue -> PCM sink frames. */
    for (i = 10000; i < 10011 && found_id < 0; ++i)
        if (sfx_info_for_id(i, &info) && info.reachable)
            found_id = i;
    CHECK(found_id >= 0, "reachable sfx id");
    if (found_id >= 0) {
        CHECK(MainLoop_play_sfx_id(&loop, found_id, 0),
              "play sfx %d", found_id);
        for (i = 0; i < 20; ++i)
            MainLoop_on_timer_frame(&loop, 100, false);
        {
            PcmBuffer buf = MemorySink_buffer(&sink);
            CHECK(PcmBuffer_frames(&buf) > 0, "pcm sink frames %zu",
                  PcmBuffer_frames(&buf));
            PcmBuffer_free(&buf);
        }
        CHECK(loop.stats.audio_frames_written > 0,
              "audio frames stat %llu",
              (unsigned long long)loop.stats.audio_frames_written);
    }

    GameInputHandler_free(&input);
    MainLoop_free(&loop);
    MemorySink_free(&sink);
}

/* ---- disc: autospeciate -> save -> reload -------------------- */
static void check_disc_autospeciate_save(const char *dir) {
    char path[1024];
    World w, w2;
    LoadOptions options;
    SlString error;
    SlBytes out;
    size_t plant_before, i;
    int t;

    /* argv may be the SIMLIFE dir or its parent (disc root). */
    snprintf(path, sizeof path, "%s/GAMES/BREMSBIZ.LIF", dir);
    {
        FILE *probe = fopen(path, "rb");
        if (!probe)
            snprintf(path, sizeof path, "%s/SIMLIFE/GAMES/BREMSBIZ.LIF",
                     dir);
        else
            fclose(probe);
    }
    World_init(&w);
    World_init(&w2);
    LoadOptions_init(&options);
    sl_string_init(&error);
    sl_bytes_init(&out);
    if (!load_world(path, &w, &error, &options)) {
        CHECK(0, "load BREMSBIZ: %s", sl_string_cstr(&error));
        goto done;
    }
    plant_before = w.leaf_protos.size;
    w.state.gAutoSpeciateOn = 1;
    for (i = 0; i < w.plant_member_species.size; ++i)
        if (w.plant_member_species.data[i] == 0)
            memset(w.plant_member_model.data + i * 0x26 + 0x1c, 0xff,
                   10);
    for (t = 0; t < 2000 && w.leaf_protos.size <= plant_before; ++t)
        World_run_tick(&w);
    CHECK(w.leaf_protos.size == plant_before + 1,
          "autospeciated plant species %zu -> %zu", plant_before,
          w.leaf_protos.size);
    CHECK(w.plant_records.size == w.leaf_protos.size,
          "live records appended %zu vs protos %zu",
          w.plant_records.size, w.leaf_protos.size);
    CHECK(World_save_lif(&w, &out, NULL, &error),
          "save autospeciated: %s", sl_string_cstr(&error));
    CHECK(load_world_from_lif_bytes(&out, &w2, &error, &options),
          "reload autospeciated: %s", sl_string_cstr(&error));
    CHECK(w2.leaf_protos.size == w.leaf_protos.size,
          "reloaded plant species %zu vs %zu", w2.leaf_protos.size,
          w.leaf_protos.size);
    CHECK(w2.zoo_protos.size == w.zoo_protos.size,
          "reloaded animal species %zu vs %zu", w2.zoo_protos.size,
          w.zoo_protos.size);
    CHECK(World_plant_alive(&w2) == World_plant_alive(&w),
          "reloaded plant alive %zu vs %zu", World_plant_alive(&w2),
          World_plant_alive(&w));
    CHECK(World_animal_alive(&w2) == World_animal_alive(&w),
          "reloaded animal alive %zu vs %zu",
          World_animal_alive(&w2), World_animal_alive(&w));
    /* New species has live members after reload. */
    {
        size_t members = 0;
        for (i = 0; i < w2.plant_member_species.size; ++i)
            if (w2.plant_member_species.data[i] == plant_before &&
                (w2.plant_member_model.data[i * 0x26 + 8] & 1))
                ++members;
        CHECK(members > 0, "new species members after reload %zu",
              members);
    }
    World_run_ticks(&w2, 64); /* reloaded world keeps running */
    CHECK(w2.ticks_run == 64, "reloaded ticks %llu",
          (unsigned long long)w2.ticks_run);
done:
    sl_bytes_free(&out);
    sl_string_free(&error);
    LoadOptions_free(&options);
    World_free(&w2);
    World_free(&w);
}

int main(int argc, char **argv) {
    check_crater();
    check_menu_disaster_bodies();
    check_main_loop();
    if (argc >= 2) check_disc_autospeciate_save(argv[1]);
    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
