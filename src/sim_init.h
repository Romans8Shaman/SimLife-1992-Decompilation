#ifndef SIMLIFE_SIM_INIT_H
#define SIMLIFE_SIM_INIT_H

// SIMINIT_MOD (segment 1) lifted functions.  All take the provisional
// SimState explicitly instead of touching segment-14 globals.
// Original signatures are all void(void) far-C unless noted.


#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "c_util.h"
#include "rng.h"
#include "sim_state.h"


// _RecordHistory (10:0xd7ec) callback shape as called from
// _SetDifficulty: three 16-bit arguments (0xff, 0xff, 0x2c).
typedef struct {
    void (*fn)(void *ctx, int16_t, int16_t, int16_t);
    void *ctx;
} RecordHistoryFn;

void init_some_common_stuff(SimState *s);        // 1:0x0000
void init_map_layer_sels(SimState *s);           // 1:0x0586
void init_sim(SimState *s);                      // 1:0x05ec
void initialize_dither_maps(SimState *s);        // 1:0x06ba
void initialize_move_weight_array(SimState *s);  // 1:0x0746
void initialize_direction_bit_table(SimState *s);// 1:0x077e
void initialize_laws_of_physics(SimState *s);    // 1:0x07ae
typedef struct {
    int16_t (*fn)(void *ctx);
    void *ctx;
} PhysicsHooksGetPercentDaylightFn;
typedef struct {
    int16_t (*fn)(void *ctx, int16_t, int16_t);
    void *ctx;
} PhysicsHooksGetRainTempFactorFn;
typedef struct PhysicsHooks {
    PhysicsHooksGetPercentDaylightFn get_percent_daylight;  // 5:0x582
    // _GetRainTempFactor (5:0x64e): (var, peak) byte arguments.
    PhysicsHooksGetRainTempFactorFn get_rain_temp_factor;
} PhysicsHooks;
static inline void PhysicsHooks_init(PhysicsHooks *self) {
    memset(self, 0, sizeof *self);
}
void make_physics_consistent(SimState *s, const PhysicsHooks *hooks);  // 1:0x08ec
void turn_off_disasters(SimState *s);            // 1:0x112e
uint8_t get_num_ones_char(uint8_t v); // 5:0x04fc (helper)
void build_num_ones_table(SimState *s);          // 1:0x11a2
void set_difficulty(SimState *s, const RecordHistoryFn *record_history);
                                                 // 1:0x11c2
void erase_history(SimState *s);                 // 1:0x1590
typedef struct {
    void (*fn)(void *ctx, int);
    void *ctx;
} ShowSplashWindowFn;
typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} AllocAMapFn;
void init_globals(SimState *s, SimRng *rng,
                  const RecordHistoryFn *record_history,
                  const ShowSplashWindowFn *show_splash_window,
                  const AllocAMapFn *alloc_a_map);
                                                 // 1:0x15b4

#endif /* SIMLIFE_SIM_INIT_H */
