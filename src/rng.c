#include "rng.h"

#include <time.h>


int16_t make_rand_seed_now(void) {
    // _MakeRandSeed (5:0x4c): _time(&local); return (int16)local.
    return make_rand_seed_from_time((int64_t)(time(NULL)));
}

