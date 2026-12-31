#include "clib/memory.h"

#ifdef __mips__

/* Aligned words where possible: a byte costs the console as much as a word. */

void *memcpy(void *to, const void *from, size_t size) {
    u8       *t = to;
    const u8 *f = from;
    if ((((uintptr_t)t | (uintptr_t)f) & 3) == 0) {
        u32       *tw = (u32 *)t;
        const u32 *fw = (const u32 *)f;
        for (; size >= 16; size -= 16, tw += 4, fw += 4) {
            const u32 a = fw[0], b = fw[1], c = fw[2], d = fw[3];
            tw[0] = a;
            tw[1] = b;
            tw[2] = c;
            tw[3] = d;
        }
        for (; size >= 4; size -= 4)
            *tw++ = *fw++;
        t = (u8 *)tw;
        f = (const u8 *)fw;
    }
    while (size-- != 0)
        *t++ = *f++;
    return to;
}

void *memmove(void *to, const void *from, size_t size) {
    u8       *t = to;
    const u8 *f = from;
    if (t <= f || t >= f + size)
        return memcpy(to, from, size);
    while (size-- != 0)
        t[size] = f[size];
    return to;
}

void *memset(void *to, int value, size_t size) {
    u8       *t    = to;
    const u32 word = (u32)(value & 255) * 0x01010101u;
    for (; size != 0 && ((uintptr_t)t & 3) != 0; --size)
        *t++ = (u8)value;
    for (; size >= 4; size -= 4, t += 4)
        *(u32 *)t = word;
    while (size-- != 0)
        *t++ = (u8)value;
    return to;
}

int memcmp(const void *a, const void *b, size_t size) {
    const u8 *x = a, *y = b;
    for (; size != 0; --size, ++x, ++y)
        if (*x != *y)
            return *x - *y;
    return 0;
}

#endif

void ec_arena_start(ec_arena *arena, void *base, u32 size) {
    arena->base = base;
    arena->size = size;
    arena->used = arena->most = 0;
}

void *ec_arena_take(ec_arena *arena, u32 size) {
    const u32 whole = (size + 15) & ~15u;
    if (whole < size || whole > arena->size - arena->used)
        return NULL;
    u8 *const at = arena->base + arena->used;
    arena->used += whole;
    if (arena->used > arena->most)
        arena->most = arena->used;
    return memset(at, 0, whole);
}
