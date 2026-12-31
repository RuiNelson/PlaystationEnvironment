#pragma once

#include "data_types.hpp"
#include "system/cpu/InterruptController.hpp"
#include "system/memory/IODevice.hpp"
#include "system/timing/Scheduler.hpp"
#include "system/timing/VideoTiming.hpp"

#include <array>

/**
 * @brief The three 16-bit root counters (1F801100h, 1F801110h, 1F801120h).
 *
 * | Counter | Counts                          | Held or restarted by |
 * |---------|---------------------------------|----------------------|
 * | 0       | CPU clocks, or dots             | HBlank               |
 * | 1       | CPU clocks, or HBlanks          | VBlank               |
 * | 2       | CPU clocks, or every eighth one | nothing: can only be stopped |
 *
 * Each has a value (+0), a mode (+4) and a target (+8). Counting is worked out
 * when a register is read or an interrupt is due, not tick by tick.
 * Needs the scheduler's lock.
 */
class Timers final : public IODevice {
    public:
    static constexpr p_word kBase = 0x1F801100;
    static constexpr p_word kSize = 0x30;

    /// Bits of the mode register.
    enum Mode : p_word {
        SyncEnable        = 1u << 0,
        SyncModeShift     = 1,
        ResetAtTarget     = 1u << 3,
        InterruptAtTarget = 1u << 4,
        InterruptAtEnd    = 1u << 5,
        Repeat            = 1u << 6,
        Toggle            = 1u << 7,
        SourceShift       = 8,
        NoInterrupt       = 1u << 10, ///< low while the counter asks for an interrupt
        ReachedTarget     = 1u << 11,
        ReachedEnd        = 1u << 12,
    };

    Timers(Scheduler &scheduler, VideoTiming &video, InterruptController &interrupts);

    void reset();

    p_word readRegister(p_word address, unsigned width) override;
    void   writeRegister(p_word address, p_word value, unsigned width) override;

    /// Counts everything up to now. The video timing calls this before it changes.
    void catchUp();

    private:
    using Cycles = Scheduler::Cycles;

    enum class Source { Clock, ClockEighth, Dots, HBlanks };

    struct Counter {
        p_word        value  = 0;
        p_word        mode   = NoInterrupt;
        p_word        target = 0;
        Cycles        time   = 0; ///< counted up to here
        std::uint64_t ticks  = 0; ///< the source's total at that time
        bool          fired  = false; ///< one-shot: has interrupted since the mode or the value was written
        bool          freed  = false; ///< sync mode 3: the blank it waited for has come
    };

    /// Going back to 0 at a target of 0, it never leaves.
    static bool stuck(const Counter &counter) {
        return (counter.mode & ResetAtTarget) != 0 && counter.target == 0 && counter.value == 0;
    }

    Source        source(unsigned index) const;
    std::uint64_t ticksAt(Source source, Cycles at) const;
    Cycles        whenTicks(Source source, std::uint64_t ticks) const;
    bool          usesBlank(unsigned index) const;
    bool          stopped(unsigned index, Cycles at) const;

    void update(unsigned index);
    void countUntil(unsigned index, Cycles at);
    void count(unsigned index, std::uint64_t ticks);
    void reached(unsigned index, p_word flag, p_word enable);
    void scheduleNext(unsigned index);

    static Scheduler::Event event(unsigned index) {
        return static_cast<Scheduler::Event>(static_cast<unsigned>(Scheduler::Event::Timer0) + index);
    }

    Scheduler             &scheduler_;
    VideoTiming           &video_;
    InterruptController   &interrupts_;
    std::array<Counter, 3> counters_;
};
