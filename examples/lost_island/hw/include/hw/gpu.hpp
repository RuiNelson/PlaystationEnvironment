#pragma once

#include "machine.hpp"

/**
 * Pictures of 320x240, 30 a second. There are two in VRAM: one is seen while the other is drawn.
 * Commands go into a list in the console's memory, sorted by an ordering table: polygons in a high
 * slot are drawn first, so slot 0 is the nearest.
 *
 *     gpu::List &list = gpu::open(0x00E0C8A0);
 *     u32 *const p = gpu::add(4, slot);   // four words, without the one that links them
 *     ...
 *     gpu::submit();
 *
 * There are two lists as well: while the GPU draws one, the CPU makes the next. submit() and open()
 * wait when either is not done yet, and so hold the game to its speed.
 */
namespace gpu {

constexpr s32 kWidth = 320, kHeight = 240;
/// VRAM to the right of the two pictures, for textures: from here on, 704 by 512.
constexpr u32 kFreeX = 320;

struct List {
    u32 *table;     ///< the ordering table
    u32 *at, *end;  ///< where the next command goes, and what it must not reach
};

/// How large the ordering table and each list may become, in words.
void start(u32 slots, u32 words);

/// Begins a picture, all of it in one colour (0xBBGGRR).
List &open(u32 color);
/// Hands it to the GPU.
void submit();

/// The one that is being made.
extern List *list;

/// Room for a command in a slot; words without the first.
[[gnu::always_inline]] inline u32 *add(u32 words, u32 slot) {
    u32 *const p      = list->at;
    p[0]              = list->table[slot] | words << 24;
    list->table[slot] = hw::address(p);
    list->at          = p + words + 1;
    return p + 1;
}
/// Whether there is no room left for another @p words.
inline bool full(u32 words = 0) { return list->at + words >= list->end; }

/**
 * A small ordering table within the list, for something whose polygons need a finer order among
 * themselves than the large one has: a person. All of it takes one slot of the large one.
 */
u32 *nest(u32 slots, u32 slot);

/// Pixels of 16 bits from allocated memory to VRAM. The width times the height is a multiple of 32.
void upload(const void *pixels, u32 x, u32 y, u32 width, u32 height);

/// The picture on the television, or black.
void show(bool on);

u32      field();     ///< since the start, 60 a second
void     nextField(); ///< waits for it
u32      shown();     ///< pictures so far
u32      late();      ///< fields that a picture came too late, all in all
/// Of the last picture. The CPU's part is all that was done since the one before, but for waiting.
hw::Load load(const hw::Work &work);

/// For the machine's interrupts.
void onVBlank();
void onDrawn();

} // namespace gpu
