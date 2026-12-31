#ifndef CLIB_TYPES_H
#define CLIB_TYPES_H

/** Whole numbers by their size. The console has no others: there is no floating point here. */

#include <stddef.h>
#include <stdint.h>

typedef uint8_t      u8;
typedef uint16_t     u16;
typedef unsigned int u32; /* not long, which some compilers take for uint32_t */
typedef int8_t       s8;
typedef int16_t      s16;
typedef int          s32;

#endif
