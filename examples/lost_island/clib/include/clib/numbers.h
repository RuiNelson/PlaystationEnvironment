#ifndef CLIB_NUMBERS_H
#define CLIB_NUMBERS_H

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Fractions have 12 bits: 4096 is one. A full turn is 4096 too. */

s32 ec_sine(s32 angle);
static inline s32 ec_cosine(s32 angle) { return ec_sine(angle + 1024); }
/** The angle whose sine and cosine are in the proportion y : x, from 0 to 4095. 0 for both 0. */
s32 ec_angle(s32 y, s32 x);
/** The square root, rounded down. */
u32 ec_root(u32 value);

/** Random numbers that are the same every time from the same start. Any start will do. */
typedef struct {
    u32 state;
} ec_random;

void ec_random_start(ec_random *random, u32 start);
u32  ec_random_next(ec_random *random);
/** From 0 to limit - 1; the limit is at most 65536. */
u32  ec_random_below(ec_random *random, u32 limit);

#ifdef __cplusplus
}
#endif
#endif
