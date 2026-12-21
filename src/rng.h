// Random-number generation, lifted from SIMLIFEW.EXE (Ver 1.00z, 1993-04-02).
//
// Evidence (see notes/lifting.md for the full audit trail):
//  * CRT _srand 12:0x18e6 stores its 16-bit argument zero-extended into the
//    32-bit seed at DGROUP:0x3944 (initial file value 1).
//  * CRT _rand  12:0x18fe computes seed = seed * 0x343fd + 0x269ec3
//    (214013 / 2531011, via __aFlmul at 12:0x1c34) and returns
//    (seed >> 16) & 0x7fff.  This is the classic Microsoft C rand().
//  * _QRandom   5:0x0000 wraps _rand and ORs bit 2 of the result into the
//    sign bit (and al,0xfc / shl ax,13 in 16 bits: only bit 2 survives,
//    landing on bit 15), giving a signed 16-bit result.
//  * _QRand     5:0x0014 returns (uint16)n * _rand() / 0x7fff, computed
//    with the 32-bit unsigned helpers __aFulmul/__aFuldiv.
//  * _Random    5:0x0084 is _rand() unchanged; _SRand8 5:0x01f0 is
//    _rand() & 7.
//  * _SetQRandSeed 5:0x0060 calls _srand(low16) and records the full
//    32-bit argument at DGROUP:0x594; _GetQRandSeed 5:0x007a reads it back.
//  * _SetSRandSeed 5:0x003a forwards only the low 16 bits to _srand.
//  * _MakeRandSeed 5:0x004c returns the low 16 bits of CRT _time(&local).
//    _InitGlobals (1:0x15b4) seeds from it at startup, so the seed is
//    time-based, not fixed; _gLoadGameFile (7:0x5edc) re-seeds via
//    _SetQRandSeed when loading, restoring a saved sequence.
//
// Behavioural-oracle confirmation (running the original) is still pending;
// the algorithm above is verified against the binary constants and code
// paths, not yet against a live run.
#ifndef SIMLIFE_RNG_H
#define SIMLIFE_RNG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "c_util.h"

/* Microsoft C runtime rand()/srand() state (DGROUP:0x3944 in the original). */
typedef struct MsCrtRand {
    uint32_t seed_;  /* DGROUP:0x3944 initial value in the file. */
} MsCrtRand;
static inline void MsCrtRand_init(MsCrtRand *self) {
    memset(self, 0, sizeof *self);
    self->seed_ = 1;
}
/* _srand (12:0x18e6): seed = (uint32)(uint16)arg. */
static inline void MsCrtRand_srand(MsCrtRand *self, uint16_t seed) {
    self->seed_ = seed;
}
/* _rand (12:0x18fe): returns 0..0x7fff. */
static inline int16_t MsCrtRand_rand(MsCrtRand *self) {
    self->seed_ = self->seed_ * 214013u + 2531011u;
    return (int16_t)((self->seed_ >> 16) & 0x7fffu);
}
static inline uint32_t MsCrtRand_raw_seed(const MsCrtRand *self) {
    return self->seed_;
}

/* The game's RNG layer (SIMLIFE_MOD, segment 5).  One instance models the
 * original's single global CRT seed plus the recorded QRand seed. */
typedef struct SimRng {
    MsCrtRand crt_;
    int32_t qrand_seed_;  /* DGROUP:0x594 initial value in file. */
} SimRng;
static inline void SimRng_init(SimRng *self) {
    memset(self, 0, sizeof *self);
    MsCrtRand_init(&self->crt_);
    self->qrand_seed_ = 1;
}
/* _SetQRandSeed (5:0x60). */
static inline void SimRng_set_qrand_seed(SimRng *self, int32_t seed) {
    MsCrtRand_srand(&self->crt_, (uint16_t)(seed));
    self->qrand_seed_ = seed;
}
/* _GetQRandSeed (5:0x7a). */
static inline int32_t SimRng_get_qrand_seed(const SimRng *self) {
    return self->qrand_seed_;
}
/* _SetSRandSeed (5:0x3a): only the low 16 bits reach _srand; the
 * recorded QRand seed is NOT updated (verified: no store at 5:0x3a). */
static inline void SimRng_set_srand_seed(SimRng *self, int32_t seed) {
    MsCrtRand_srand(&self->crt_, (uint16_t)(seed));
}
/* _Random (5:0x84): 0..0x7fff. */
static inline int16_t SimRng_random(SimRng *self) {
    return MsCrtRand_rand(&self->crt_);
}
/* _QRandom (5:0x0): signed; sign bit set iff bit 2 of the raw
 * rand() result was set.  Magnitude bits are the raw result. */
static inline int16_t SimRng_q_random(SimRng *self) {
    uint16_t r = (uint16_t)(MsCrtRand_rand(&self->crt_));
    uint16_t mixed = (uint16_t)(r | (uint16_t)((r & 0x0004u) << 13));
    return (int16_t)(mixed);
}
/* _QRand (5:0x14): (uint16)n * rand() / 0x7fff, unsigned 32-bit
 * arithmetic, truncating division.  For n >= 0 the result is in
 * [0, n]; a negative int16 argument is treated as its uint16 value,
 * exactly as the original zero-extends it. */
static inline int32_t SimRng_q_rand(SimRng *self, int16_t n) {
    uint32_t product = (uint32_t)((uint16_t)(n)) *
                       (uint32_t)((uint16_t)(MsCrtRand_rand(&self->crt_)));
    return (int32_t)(product / 0x7fffu);
}
/* _SRand8 (5:0x1f0): 0..7. */
static inline int16_t SimRng_s_rand8(SimRng *self) {
    return (int16_t)(MsCrtRand_rand(&self->crt_) & 7);
}
static inline MsCrtRand *SimRng_crt(SimRng *self) { return &self->crt_; }

/* _MakeRandSeed (5:0x4c) core: low 16 bits of a time_t, sign-extended
 * through the caller's cwd in _InitGlobals.  Split out so tests do not
 * depend on the wall clock. */
static inline int16_t make_rand_seed_from_time(int64_t unix_time) {
    return (int16_t)((uint16_t)(unix_time & 0xffff));
}

/* _MakeRandSeed as the original calls it: CRT _time(). */
int16_t make_rand_seed_now(void);

#endif /* SIMLIFE_RNG_H */
