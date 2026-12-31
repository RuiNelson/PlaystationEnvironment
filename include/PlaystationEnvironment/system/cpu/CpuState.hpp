#pragma once

#include "data_types.hpp"

#include <array>

/// The registers of a recompiled program's R3000A. Hand-written games have no
/// use for them. Belongs to the CPU thread.
struct CpuState {
    /// General registers by the names of the calling convention.
    enum Register : unsigned {
        Zero, AT, V0, V1, A0, A1, A2, A3, T0, T1, T2, T3, T4, T5, T6, T7,
        S0, S1, S2, S3, S4, S5, S6, S7, T8, T9, K0, K1, GP, SP, FP, RA,
    };

    /// Bits of the status register.
    enum Status : p_word {
        InterruptsEnabled = 1u << 0,
        HardwareInterrupt = 1u << 10, ///< lets I_STAT & I_MASK through
        Coprocessor2      = 1u << 30, ///< the GTE may be used
    };

    std::array<p_word, 32> r{}; ///< r[0] must stay 0
    p_word                 hi     = 0;
    p_word                 lo     = 0;
    p_word                 pc     = 0; ///< where to go on, when that is not where one was
    p_word                 status = 0; ///< COP0 r12
    p_word                 cause  = 0; ///< COP0 r13
    p_word                 epc    = 0; ///< COP0 r14

    bool interruptsEnabled() const {
        constexpr p_word kBoth = InterruptsEnabled | HardwareInterrupt;
        return (status & kBoth) == kBoth;
    }
};
