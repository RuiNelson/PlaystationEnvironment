#pragma once

/**
 * What the game needs from the machine. The same game runs on two:
 *
 *  - on a PC, inside PlaystationEnvironment (native/main.cpp);
 *  - on a PlayStation, or an emulator of one, as an ordinary program (ps1/).
 *
 * Both have the same registers at the same addresses. Two things differ. The PC's program
 * does not live in the console's memory, so whatever DMA reads or writes is allocated with
 * allocate() and passed over with flush() and refresh(). And there interrupts are handled
 * where the program lets them in: in breathe() and sleep().
 */

#include <cstddef>
#include <cstdint>

using u8  = std::uint8_t;
using u16 = std::uint16_t;
using u32 = unsigned int; // not long, which some compilers take for uint32_t
using s8  = std::int8_t;
using s16 = std::int16_t;
using s32 = int;

#ifndef __mips__
#include "system/PlaystationEnvironment.hpp"
#endif

/// The game's side: what the machine calls.
namespace game {
void run();                          ///< the whole program
void onInterrupt(unsigned source);   ///< already acknowledged in I_STAT
} // namespace game

namespace hw {

/// Code that runs for every polygon. The console's build keeps it together, so that all of it
/// fits into the CPU's 4 KiB of cache at once.
#ifdef __mips__
#define PELICAN_HOT [[gnu::noinline, gnu::section(".text.hot")]]
#else
#define PELICAN_HOT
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
    kMDEC0      = 0x1F801820,
    kMDEC1      = 0x1F801824,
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

class Machine; // native/main.cpp
extern PlaystationEnvironment *environment;

inline u32  read32(u32 at) { return environment->memory().readWord(at); }
inline u16  read16(u32 at) { return environment->memory().readHalf(at); }
inline u8   read8(u32 at) { return environment->memory().readByte(at); }
inline void write32(u32 at, u32 value) { environment->memory().writeWord(at, value); }
inline void write16(u32 at, u32 value) { environment->memory().writeHalf(at, static_cast<u16>(value)); }
inline void write8(u32 at, u32 value) { environment->memory().writeByte(at, static_cast<u8>(value)); }

u32   address(const void *p);        ///< of allocated memory, for DMA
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

/// Console memory, for good. Everything starts as zeros.
void *allocate(u32 size);
template <typename T>
T *allocate(u32 count) {
    return static_cast<T *>(allocate(count * static_cast<u32>(sizeof(T))));
}
/// How much is taken, and gives back what was taken since.
u32  allocated();
void release(u32 mark);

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

/// Lines of the picture so far, 0 between two: the clock everything is measured with.
inline u32 lines() { return read16(kTimerBase + 0x10); }

#ifdef PELICAN_PROFILE
extern u32 marks[16], stage;
inline void mark(unsigned index) { marks[index] = lines(); stage = index; }
constexpr u32 kSampling = 1u << kTimer0;
#else
constexpr u32 kSampling = 0;
inline void mark(unsigned) {}
#endif

/// What a field cost, in scan lines out of 263. On the console this is measured; on a PC,
/// which has no trouble with either, it is worked out from what was drawn (native/meter.cpp).
struct Load {
    u32 cpu, gpu;
};
Load load(const Load &measured);
#ifdef __mips__
inline void drawn(u32) {}
#else
void drawn(u32 list); ///< this one is being drawn now
#endif

} // namespace hw

/// The coprocessor for geometry, register by register.
namespace gte {

enum Command : u32 {
    kRTPS  = 0x0180001,
    kRTPT  = 0x0280030,
    kNCLIP = 0x1400006,
    kNCCS  = 0x108041B,
    kNCCT  = 0x118043F,
    kDPCS  = 0x0780010,
    kDPCT  = 0x0F8002A,
    kRotate          = 0x0486012, ///< the rotation times V0
    kRotateTranslate = 0x0480012, ///< and the translation added
};

#ifdef __mips__
template <unsigned N> [[gnu::always_inline]] inline void set(u32 value) { asm volatile("mtc2 %0, $%1" :: "r"(value), "i"(N)); }
template <unsigned N> [[gnu::always_inline]] inline u32  get() { u32 value; asm volatile("mfc2 %0, $%1\n\tnop" : "=r"(value) : "i"(N)); return value; }
template <unsigned N> [[gnu::always_inline]] inline void control(u32 value) { asm volatile("ctc2 %0, $%1" :: "r"(value), "i"(N)); }
template <unsigned N> [[gnu::always_inline]] inline void load(const void *from) { asm volatile("lwc2 $%1, %0" :: "m"(*static_cast<const u32 *>(from)), "i"(N)); }
template <unsigned N> [[gnu::always_inline]] inline void store(void *to) { asm volatile("swc2 $%1, %0" : "=m"(*static_cast<u32 *>(to)) : "i"(N)); }
template <u32 C> [[gnu::always_inline]] inline void run() { asm volatile("nop\n\tnop\n\tcop2 %0" :: "i"(C)); }
#else
extern GTE *unit;
template <unsigned N> [[gnu::always_inline]] inline void set(u32 value) { unit->writeData(N, value); }
template <unsigned N> [[gnu::always_inline]] inline u32  get() { return unit->readData(N); }
template <unsigned N> [[gnu::always_inline]] inline void control(u32 value) { unit->writeControl(N, value); }
template <unsigned N> [[gnu::always_inline]] inline void load(const void *from) { unit->writeData(N, *static_cast<const u32 *>(from)); }
template <unsigned N> [[gnu::always_inline]] inline void store(void *to) { *static_cast<u32 *>(to) = unit->readData(N); }
template <u32 C> [[gnu::always_inline]] inline void run() { unit->execute(C); }
#endif

} // namespace gte
