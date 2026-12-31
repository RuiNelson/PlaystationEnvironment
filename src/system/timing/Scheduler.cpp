/**
 * @file Scheduler.cpp
 * @brief The console's clock and event queue.
 */

#include "system/timing/Scheduler.hpp"

#include <algorithm>
#include <cassert>

Scheduler::~Scheduler() {
    stop();
}

void Scheduler::setHandler(Event event, Handler handler) {
    handlers_[static_cast<std::size_t>(event)] = std::move(handler);
}

void Scheduler::schedule(Event event, Cycles at) {
    due_[static_cast<std::size_t>(event)] = std::max(at, time_);
    changes_.fetch_add(1, std::memory_order_release);
    if (running_ && !inEvent_)
        wake_.notify_all();
}

void Scheduler::cancel(Event event) {
    due_[static_cast<std::size_t>(event)] = kNever;
}

bool Scheduler::scheduled(Event event) const {
    return due_[static_cast<std::size_t>(event)] != kNever;
}

Scheduler::Cycles Scheduler::nextDue() const {
    return *std::ranges::min_element(due_);
}

void Scheduler::anchor() {
    anchorTime_ = time_;
    anchorHost_ = HostClock::now();
}

Scheduler::Cycles Scheduler::clockTime() const {
    using Seconds         = std::chrono::duration<double>;
    const double elapsed  = std::chrono::duration_cast<Seconds>(HostClock::now() - anchorHost_).count();
    return anchorTime_ + static_cast<Cycles>(elapsed * static_cast<double>(kClockHz) * speed_);
}

Scheduler::HostClock::time_point Scheduler::hostTime(Cycles at) const {
    if (at <= anchorTime_)
        return anchorHost_;
    const std::chrono::duration<double> after(static_cast<double>(at - anchorTime_) /
                                              (static_cast<double>(kClockHz) * speed_));
    // Rounded up, so that the event is due once this time has come.
    return anchorHost_ + std::chrono::ceil<HostClock::duration>(after);
}

void Scheduler::runUntil(Cycles target) {
    inEvent_ = true;
    for (;;) {
        const auto next = std::ranges::min_element(due_);
        if (*next > target) {
            time_ = std::max(time_, target);
            break;
        }
        time_ = std::max(time_, *next);
        *next = kNever;
        if (const auto &handler = handlers_[static_cast<std::size_t>(next - due_.begin())])
            handler();
        if (running_ && holds_.load(std::memory_order_relaxed) != 0)
            break; // the clock stops at the event that held it
    }
    inEvent_ = false;
}

void Scheduler::sync() {
    if (!running_ || inEvent_ || holds_.load(std::memory_order_relaxed) != 0)
        return;
    Cycles target = clockTime();
    if (target > time_ + lag(1)) {
        anchor();
        target = time_;
    }
    runUntil(target);
}

void Scheduler::advance(Cycles cycles) {
    assert(!running_);
    runUntil(time_ + cycles);
}

void Scheduler::hold(Hold reason) {
    holds_.fetch_or(reason, std::memory_order_acq_rel);
}

void Scheduler::release(Hold reason) {
    const auto before = holds_.fetch_and(~std::uint32_t{reason}, std::memory_order_acq_rel);
    if ((before & reason) != 0 && reason == HoldDisplay)
        anchor(); // the display sets the pace: time starts again from here
    if (before != reason || !running_)
        return; // was not held for this, or still is for something else
    // A short hold is made up for, which keeps the frame rate exact: the CPU
    // thread always takes a moment to notice VBlank. A long one is left out.
    if (clockTime() > time_ + lag(0.5))
        anchor();
    changes_.fetch_add(1, std::memory_order_release);
    wake_.notify_all();
}

void Scheduler::setSpeed(double multiplier) {
    const auto guard = lock();
    if (multiplier == speed_ || multiplier <= 0)
        return;
    sync();
    speed_ = multiplier;
    if (running_) {
        anchor();
        changes_.fetch_add(1, std::memory_order_release);
        wake_.notify_all();
    }
}

void Scheduler::start() {
    const auto guard = lock();
    if (running_)
        return;
    running_ = true;
    anchor();
    thread_ = std::thread([this] { threadMain(); });
}

void Scheduler::stop() {
    {
        const auto guard = lock();
        running_ = false;
        changes_.fetch_add(1, std::memory_order_release);
        wake_.notify_all();
    }
    if (thread_.joinable())
        thread_.join();
}

void Scheduler::reset() {
    const auto guard = lock();
    assert(!running_);
    due_.fill(kNever);
    holds_.store(0, std::memory_order_release);
    time_ = 0;
}

void Scheduler::threadMain() {
    using namespace std::chrono_literals;
    // Hosts wake a sleeping thread late by about this much, so the last stretch
    // before an event is spent awake.
    constexpr auto kAwake = 200us;

    auto guard = lock();
    while (running_) {
        sync();
        const Cycles next = nextDue();
        if (holds_.load(std::memory_order_relaxed) != 0 || next == kNever) {
            wake_.wait(guard);
            continue;
        }
        const auto at        = hostTime(next);
        const auto remaining = at - HostClock::now();
        if (remaining > kAwake) {
            wake_.wait_for(guard, remaining - kAwake);
            continue;
        }
        const auto seen = changes_.load(std::memory_order_acquire);
        guard.unlock();
        while (HostClock::now() < at && changes_.load(std::memory_order_acquire) == seen)
            std::this_thread::yield();
        guard.lock();
    }
}
