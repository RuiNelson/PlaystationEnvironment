#ifndef CLIB_TEXT_H
#define CLIB_TEXT_H

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

u32  ec_length(const char *text);
/** 0 when both are the same, else less or more than 0 as strcmp(). */
s32  ec_compare(const char *a, const char *b);
/** Copies as much as fits into @p size bytes, always with a 0 at the end. Returns the length. */
u32  ec_copy(char *to, const char *from, u32 size);

/**
 * snprintf() with %d %u %x %s %c and %%, a width, and zeros in front ("%04x"). Writes at most
 * @p size bytes, the 0 at the end among them, and returns the length that was written.
 */
#ifdef __GNUC__
__attribute__((format(printf, 3, 4)))
#endif
u32 ec_format(char *to, u32 size, const char *format, ...);

#ifdef __cplusplus
}
#endif
#endif
