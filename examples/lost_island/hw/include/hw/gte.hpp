#pragma once

#include "machine.hpp"

/// The coprocessor for geometry, register by register.
namespace gte {

enum Command : u32 {
    kRTPS            = 0x0180001,
    kRTPT            = 0x0280030,
    kNCLIP           = 0x1400006,
    kNCCS            = 0x108041B,
    kNCCT            = 0x118043F,
    kDPCS            = 0x0780010,
    kDPCT            = 0x0F8002A,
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
