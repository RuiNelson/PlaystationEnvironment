#pragma once

#include "data_types.hpp"
#include "system/memory/IODevice.hpp"

#include <atomic>
#include <functional>

/// The console's interrupt sources, by their bit in I_STAT and I_MASK.
enum class Interrupt : p_byte {
    VBlank     = 0,
    GPU        = 1,
    CDROM      = 2,
    DMA        = 3,
    Timer0     = 4,
    Timer1     = 5,
    Timer2     = 6,
    Controller = 7, ///< controller and memory card byte received
    Serial     = 8,
    SPU        = 9,
    Lightpen   = 10,
};

inline constexpr unsigned kInterruptCount = 11;

constexpr p_word interruptBit(Interrupt source) {
    return p_word{1} << static_cast<unsigned>(source);
}

/**
 * @brief I_STAT and I_MASK (1F801070h, 1F801074h).
 *
 * Sources set their I_STAT bit; software clears it by writing it as 0. The CPU
 * sees an interrupt while any bit is set in both registers. pending() may be
 * read from any thread; the rest needs the scheduler's lock.
 */
class InterruptController final : public IODevice {
    public:
    static constexpr p_word kBase = 0x1F801070;
    static constexpr p_word kSize = 8;

    void raise(Interrupt source);
    /// Clears one I_STAT bit, as writing it as 0 does.
    void acknowledge(Interrupt source);

    p_word status() const {
        return status_;
    }
    p_word mask() const {
        return mask_;
    }
    void setMask(p_word mask);
    bool enabled(Interrupt source) const {
        return (mask_ & interruptBit(source)) != 0;
    }

    /// I_STAT & I_MASK. Any thread.
    p_word pending() const {
        return pending_.load(std::memory_order_acquire);
    }

    /// Called, with the lock taken, whenever an enabled interrupt arrives.
    void setPendingHandler(std::function<void()> handler) {
        onPending_ = std::move(handler);
    }

    void reset();

    p_word readRegister(p_word address, unsigned width) override;
    void   writeRegister(p_word address, p_word value, unsigned width) override;

    private:
    static constexpr p_word kSources = (1u << kInterruptCount) - 1;

    void update();

    p_word                status_ = 0;
    p_word                mask_   = 0;
    std::atomic<p_word>   pending_{0};
    std::function<void()> onPending_;
};
