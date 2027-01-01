#pragma once

/**
 * The machine: registers, interrupts, DMA, memory and time. The same game runs on two:
 *
 *  - on a PC, inside PlaystationEnvironment (native/);
 *  - on a PlayStation, or an emulator of one, as an ordinary program (ps1/).
 *
 * Both have the same registers at the same addresses. Two things differ. The PC's program does not
 * live in the console's memory, so whatever DMA reads or writes is allocated with allocate() and
 * passed over with flush() and refresh(). And there interrupts are handled where the program lets
 * them in: in breathe() and sleep().
 */

#include "clib/types.h"

#ifndef __mips__
#include "system/PlaystationEnvironment.hpp"
#endif

/// The whole program, which the topmost layer supplies.
namespace program {
void run();
}

namespace hw {

/// Code that runs for every polygon. The console's build keeps it together, so that all of it
/// fits into the CPU's 4 KiB of cache at once.
#ifdef __mips__
#define HW_HOT [[gnu::noinline, gnu::section(".text.hot")]]
#else
#define HW_HOT
#endif

enum Source : unsigned { kVBlank = 0, kGPU = 1, kDisc = 2, kDMA = 3, kTimer0 = 4, kTimer1 = 5, kTimer2 = 6, kPads = 7, kSPU = 9 };

enum Register : u32 {
    kPadData    = 0x1F801040,
    kPadStatus  = 0x1F801044,
    kPadMode    = 0x1F801048,
    kPadControl = 0x1F80104A,
    kPadBaud    = 0x1F80104E,
    kIStat      = 0x1F801070,
    kIMask      = 0x1F801074,
    kDMABase    = 0x1F801080, ///< 16 bytes a channel: address, blocks, control
    kDPCR       = 0x1F8010F0,
    kDICR       = 0x1F8010F4,
    kTimerBase  = 0x1F801100, ///< 16 bytes each: value, mode, target
    kDrive      = 0x1F801800,
    kGP0        = 0x1F801810,
    kGP1        = 0x1F801814,
    kSoundBase  = 0x1F801C00,
};

#ifdef __mips__

inline u32  read32(u32 at) { return *reinterpret_cast<volatile u32 *>(at); }
inline u16  read16(u32 at) { return *reinterpret_cast<volatile u16 *>(at); }
inline u8   read8(u32 at) { return *reinterpret_cast<volatile u8 *>(at); }
inline void write32(u32 at, u32 value) { *reinterpret_cast<volatile u32 *>(at) = value; }
inline void write16(u32 at, u32 value) { *reinterpret_cast<volatile u16 *>(at) = static_cast<u16>(value); }
inline void write8(u32 at, u32 value) { *reinterpret_cast<volatile u8 *>(at) = static_cast<u8>(value); }

inline u32  address(const void *p) { return reinterpret_cast<u32>(p) & 0x00FFFFFF; }
inline void flush(const void *, u32) {}
inline void refresh(void *, u32) { asm volatile("" ::: "memory"); }
inline void breathe() { asm volatile("" ::: "memory"); }
inline void sleep() { asm volatile("" ::: "memory"); }

/// 1 KiB inside the CPU, without waiting. For whoever is drawing.
inline u32 *scratchpad() { return reinterpret_cast<u32 *>(0x1F800000); }

constexpr bool kConsole = true;

#else

extern PlaystationEnvironment *environment;

inline u32  read32(u32 at) { return environment->memory().readWord(at); }
inline u16  read16(u32 at) { return environment->memory().readHalf(at); }
inline u8   read8(u32 at) { return environment->memory().readByte(at); }
inline void write32(u32 at, u32 value) { environment->memory().writeWord(at, value); }
inline void write16(u32 at, u32 value) { environment->memory().writeHalf(at, static_cast<u16>(value)); }
inline void write8(u32 at, u32 value) { environment->memory().writeByte(at, static_cast<u8>(value)); }

u32   address(const void *p);         ///< of allocated memory, for DMA
void  flush(const void *p, u32 size); ///< before DMA reads it
void  refresh(void *p, u32 size);     ///< after DMA wrote it
void  breathe();                      ///< in every loop that waits
void  sleep();                        ///< until an interrupt has been handled
u32  *scratchpad();

constexpr bool kConsole = false;

#endif

/// Keeps interrupts out while it exists.
#ifdef __mips__
class Quiet {
    public:
    Quiet() {
        asm volatile("mfc0 %0, $12\n\tnop" : "=r"(before_));
        asm volatile("mtc0 %0, $12\n\tnop\n\tnop" :: "r"(before_ & ~1u) : "memory");
    }
    ~Quiet() { asm volatile("mtc0 %0, $12\n\tnop" :: "r"(before_) : "memory"); }

    private:
    u32 before_;
};
#else
struct Quiet {
    ~Quiet() {}
};
#endif

/// Sets up every device. First of all.
void start();

/// Something to be called at every VBlank, by the interrupt: keep it short.
void atVBlank(void (*what)());

/// For the machine: an interrupt that is already acknowledged in I_STAT.
void onInterrupt(unsigned source);

// ── Memory ──────────────────────────────────────────────────────────────────

/// Console memory, for good, or until release(). Everything starts as zeros. Without enough of it
/// the program stops.
void *allocate(u32 size);
template <typename T>
T *allocate(u32 count) {
    return static_cast<T *>(allocate(count * static_cast<u32>(sizeof(T))));
}
/// How much is taken; release() gives back what was taken since.
u32  allocated();
void release(u32 mark);
/// Bytes that are left.
u32 unallocated();

// ── DMA ─────────────────────────────────────────────────────────────────────

enum Channel : unsigned { kToGPU = 2, kFromDisc = 3, kToSPU = 4, kClear = 6 };

inline u32  dma(unsigned channel, u32 offset) { return kDMABase + channel * 16 + offset; }
inline bool dmaBusy(unsigned channel) { return (read32(dma(channel, 8)) & 1u << 24) != 0; }
inline void startDMA(unsigned channel, u32 at, u32 blocks, u32 control) {
    write32(dma(channel, 0), at);
    write32(dma(channel, 4), blocks);
    write32(dma(channel, 8), control);
}
inline void waitDMA(unsigned channel) {
    while (dmaBusy(channel))
        breathe();
}

// ── Time ────────────────────────────────────────────────────────────────────

constexpr u32 kLinesPerField = 263;

/// Lines of the television so far, going round at 65536: the clock that everything is measured with.
inline u32 lines() { return read16(kTimerBase + 0x10); }

/// What a picture cost, in lines; two fields have 526.
struct Load {
    u32 cpu, gpu;
};
/// What was worked on for a picture. A PC has no trouble with it, so the cost for a console is
/// worked out from this and from what was drawn (native/meter.cpp). On the console it is measured.
struct Work {
    u32 points, faces, careful, other; ///< other: in cycles
};
#ifdef __mips__
inline Load load(const Load &measured, const Work &) { return measured; }
inline void drawn(u32) {}
#else
Load load(const Load &measured, const Work &work);
void drawn(u32 list); ///< this one is being drawn now
#endif

/// For tests: the game has come to its end by itself, in a state with this checksum. The PC's program ends
/// with it; on the console it is left at 801FFF88h, after a mark, and how many pictures there were and fields
/// that they came too late.
#ifdef __mips__
inline void finished(u32 checksum, u32 pictures, u32 late) {
    write32(0x801FFF90, pictures);
    write32(0x801FFF94, late);
    write32(0x801FFF8C, checksum);
    write32(0x801FFF88, 0x454E4421);
}
inline void note(s32, s32, s32, s32, s32, s32) {}
inline void stepped(u32) {}
/// Leaves a table for whoever looks into the console's memory: its address at 801FFF98h.
inline void leave(const void *table) { write32(0x801FFF98, address(table)); }
#else
void finished(u32 checksum, u32 pictures, u32 late);
/// Six numbers for the log, with --trace.
void note(s32 a, s32 b, s32 c, s32 d, s32 e, s32 f);
/// The game has come to this step, for --steps.
void stepped(u32 step);
void leave(const void *table);
#endif

/// Numbers to look at something in particular, 0 at first: from the PC's command line (--set 0=5), or from
/// sixteen words in a file SETTINGS.BIN on a disc made for a test.
constexpr u32 kSettings = 16;
s32  setting(u32 which);
void setSettings(const s32 *all);

} // namespace hw
