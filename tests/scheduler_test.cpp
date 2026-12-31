#include "support/Check.hpp"
#include "system/timing/Scheduler.hpp"

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using Event  = Scheduler::Event;
using Cycles = Scheduler::Cycles;

namespace {

void order() {
    Scheduler           scheduler;
    std::vector<Cycles> seen;
    scheduler.setHandler(Event::Timer0, [&] { seen.push_back(scheduler.now()); });
    scheduler.setHandler(Event::Timer1, [&] {
        seen.push_back(scheduler.now());
        if (seen.size() < 4)
            scheduler.schedule(Event::Timer1, scheduler.now() + 10); // due within the same advance
    });
    scheduler.schedule(Event::Timer0, 25);
    scheduler.schedule(Event::Timer1, 10);
    scheduler.schedule(Event::Timer2, 5);
    scheduler.cancel(Event::Timer2);
    scheduler.advance(9);
    CHECK(seen.empty());
    scheduler.advance(100);
    CHECK((seen == std::vector<Cycles>{10, 20, 25, 30}));
    CHECK_EQUAL(scheduler.now(), Cycles{109});

    // Late scheduling is carried out at the next opportunity, not in the past.
    scheduler.schedule(Event::Timer0, 50);
    scheduler.advance(1);
    CHECK_EQUAL(seen.back(), Cycles{109});
}

/// The thread carries out events in real time, and holding stops the clock.
void thread() {
    Scheduler           scheduler;
    std::atomic<int>    ticks{0};
    constexpr Cycles    kMillisecond = Scheduler::kClockHz / 1000;
    scheduler.setHandler(Event::Timer0, [&] {
        ++ticks;
        scheduler.schedule(Event::Timer0, scheduler.now() + kMillisecond);
    });
    scheduler.schedule(Event::Timer0, kMillisecond);
    const auto began = std::chrono::steady_clock::now();
    scheduler.start();
    while (ticks < 100)
        std::this_thread::sleep_for(1ms);
    const auto took = std::chrono::steady_clock::now() - began;
    CHECK(took >= 99ms);

    const auto time = [&] {
        const auto guard = scheduler.lock();
        scheduler.sync();
        return scheduler.now();
    };
    {
        const auto guard = scheduler.lock();
        scheduler.hold(Scheduler::HoldInterrupt);
        scheduler.hold(Scheduler::HoldLockstep);
    }
    const Cycles held = time();
    std::this_thread::sleep_for(20ms);
    CHECK_EQUAL(time(), held);
    {
        const auto guard = scheduler.lock();
        scheduler.release(Scheduler::HoldInterrupt);
    }
    CHECK_EQUAL(time(), held); // still held for the other reason
    std::this_thread::sleep_for(100ms);
    {
        const auto guard = scheduler.lock();
        scheduler.release(Scheduler::HoldLockstep);
    }
    // A long hold is not made up for.
    CHECK(time() - held < 60 * kMillisecond);
    const int before = ticks;
    while (ticks == before)
        std::this_thread::sleep_for(1ms);
    scheduler.stop();
    const int after = ticks;
    std::this_thread::sleep_for(10ms);
    CHECK_EQUAL(ticks.load(), after);
}

/// An event scheduled while the thread sleeps towards a later one is on time.
void earlierEventWakesThread() {
    Scheduler         scheduler;
    std::atomic<bool> came{false};
    scheduler.setHandler(Event::Timer0, [&] { came = true; });
    scheduler.schedule(Event::Timer1, Scheduler::kClockHz * 60);
    scheduler.start();
    std::this_thread::sleep_for(5ms);
    {
        const auto guard = scheduler.lock();
        scheduler.sync();
        scheduler.schedule(Event::Timer0, scheduler.now() + Scheduler::kClockHz / 1000);
    }
    const auto limit = std::chrono::steady_clock::now() + 5s;
    while (!came && std::chrono::steady_clock::now() < limit)
        std::this_thread::sleep_for(1ms);
    CHECK(came);
}

void speed() {
    Scheduler scheduler;
    scheduler.setSpeed(10);
    const auto began = std::chrono::steady_clock::now();
    scheduler.start();
    const auto guard = scheduler.lock();
    while (scheduler.now() < Scheduler::kClockHz / 2)
        scheduler.sync();
    // Half a second of console time in a twentieth of a second.
    const auto took = std::chrono::steady_clock::now() - began;
    CHECK(took >= 45ms);
    CHECK(took < 450ms);
}

} // namespace

int main() {
    order();
    thread();
    earlierEventWakesThread();
    speed();
}
