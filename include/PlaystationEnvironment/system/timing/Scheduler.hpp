#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>

/**
 * @file Scheduler.hpp
 * @brief The console's clock, its event queue and the lock over its hardware.
 *
 * Every timed thing the hardware does (VBlank, a counter reaching its target, a
 * DMA transfer ending) is an Event due at a time counted in CPU clock cycles
 * (33.8688 MHz) since power-on.
 *
 * ## Running
 *
 * After start() the clock follows the host's, times the turbo multiplier. Due
 * events are carried out by whoever comes first: the hardware thread, which
 * sleeps until the next one, or the CPU thread, which catches up (sync())
 * before each hardware register access and so always sees the registers as
 * they are at that moment.
 *
 * hold() stops the clock and release() lets it go on. The environment holds it
 * at VBlank until the CPU thread shows it is running, so a breakpoint freezes
 * the console instead of letting frames pile up.
 *
 * ## By hand
 *
 * Without start() nothing moves until advance(), which needs no thread and
 * gives the same result every time. Tests use this.
 *
 * ## Locking
 *
 * Everything but the atomics needs lock(). The lock also covers the state of
 * every hardware subsystem: event handlers run with it taken, and SystemMemory
 * takes it around each register access.
 */
class Scheduler {
    public:
    using Cycles  = std::uint64_t;
    using Handler = std::function<void()>;
    using Lock    = std::unique_lock<std::recursive_mutex>;

    static constexpr Cycles kClockHz = 33'868'800;

    /// Each event has one slot: scheduling it again moves it.
    enum class Event : std::uint8_t {
        VBlank,
        FrameEnd,
        Timer0,
        Timer1,
        Timer2,
        DMA0,
        DMA1,
        DMA2,
        DMA3,
        DMA4,
        DMA5,
        DMA6,
        SerialByte,
        SerialAcknowledge,
        SPU,
        CDCommand,
        CDLater,
        CDDeliver,
        CDDrive,
        MDEC,
        Count,
    };

    /// Reasons to stop the clock. It runs when there are none.
    enum Hold : std::uint32_t {
        HoldInterrupt = 1u << 0, ///< VBlank has not been noticed by the CPU thread yet
        HoldLockstep  = 1u << 1, ///< remote control steps frame by frame
        HoldDisplay   = 1u << 2, ///< the picture has to be on screen first (Display's VSync modes)
    };

    Scheduler() = default;
    ~Scheduler();

    Scheduler(const Scheduler &)            = delete;
    Scheduler &operator=(const Scheduler &) = delete;

    [[nodiscard]] Lock lock() const {
        return Lock(mutex_);
    }

    /// The time up to which the hardware has been carried out. In a handler,
    /// the time its event was due.
    Cycles now() const {
        return time_;
    }

    void setHandler(Event event, Handler handler);
    /// Makes @p event due at @p at, or at once when that has passed.
    void schedule(Event event, Cycles at);
    void cancel(Event event);
    bool scheduled(Event event) const;

    /// Carries out what is due by now. Does nothing before start().
    void sync();

    /// Moves the clock by hand, whatever holds there are. Only while stopped.
    void advance(Cycles cycles);

    void hold(Hold reason);
    void release(Hold reason);
    /// Whether the clock is held for @p reason. Needs no lock.
    bool held(Hold reason) const {
        return (holds_.load(std::memory_order_acquire) & reason) != 0;
    }

    /// How many times faster than the console the clock runs.
    void setSpeed(double multiplier);

    /// Starts the hardware thread. No effect while running.
    void start();
    /// Stops it; the time stays. Call without the lock.
    void stop();
    bool running() const {
        return running_;
    }

    /// Back to time 0 with nothing scheduled. Only while stopped.
    void reset();

    private:
    using HostClock = std::chrono::steady_clock;

    static constexpr std::size_t kEvents = static_cast<std::size_t>(Event::Count);
    static constexpr Cycles      kNever  = ~Cycles{0};
    /// A host stall longer than this (two frames) is dropped, not caught up with.
    static constexpr Cycles kLongestLag = kClockHz / 30;

    /// kLongestLag, or part of it, at the current speed.
    Cycles lag(double part) const {
        return static_cast<Cycles>(static_cast<double>(kLongestLag) * part * speed_);
    }
    Cycles                clockTime() const;
    void                  anchor();
    HostClock::time_point hostTime(Cycles at) const;
    Cycles                nextDue() const;
    void                  runUntil(Cycles target);
    void                  threadMain();

    mutable std::recursive_mutex mutex_;
    std::condition_variable_any  wake_;
    std::thread                  thread_;
    bool                         running_ = false;
    bool                         inEvent_ = false;
    /// Goes up whenever the thread's idea of the next event may be out of date.
    std::atomic<std::uint32_t> changes_{0};
    std::atomic<std::uint32_t> holds_{0};

    std::array<Handler, kEvents> handlers_;
    std::array<Cycles, kEvents>  due_ = [] {
        std::array<Cycles, kEvents> due{};
        due.fill(kNever);
        return due;
    }();

    Cycles                time_       = 0;
    Cycles                anchorTime_ = 0; ///< the clock was here
    HostClock::time_point anchorHost_{};   ///< at this host time
    double                speed_ = 1;
};
