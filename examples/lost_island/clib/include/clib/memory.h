#ifndef CLIB_MEMORY_H
#define CLIB_MEMORY_H

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The four that the compiler itself calls. On a PC they are the system's; the console's build
 * brings its own (src/memory.c).
 */
void *memcpy(void *to, const void *from, size_t size);
void *memmove(void *to, const void *from, size_t size);
void *memset(void *to, int value, size_t size);
int   memcmp(const void *a, const void *b, size_t size);

/**
 * Memory that is handed out in order and given back all at once, down to a mark:
 *
 *     const u32 mark = ec_arena_mark(&arena);
 *     ... ec_arena_take(&arena, 100) ...
 *     ec_arena_release(&arena, mark);
 */
typedef struct {
    u8 *base;
    u32 size, used;
    u32 most; /**< that has been used at any time */
} ec_arena;

void ec_arena_start(ec_arena *arena, void *base, u32 size);
/** Zeroed, and at a multiple of 16 from the base. NULL when there is not enough left. */
void *ec_arena_take(ec_arena *arena, u32 size);

static inline u32  ec_arena_mark(const ec_arena *arena) { return arena->used; }
static inline void ec_arena_release(ec_arena *arena, u32 mark) { arena->used = mark; }
static inline u32  ec_arena_left(const ec_arena *arena) { return arena->size - arena->used; }

#ifdef __cplusplus
}
#endif
#endif
