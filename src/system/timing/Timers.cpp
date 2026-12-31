/**
 * @file Timers.cpp
 * @brief The root counters.
 */

#include "system/timing/Timers.hpp"

#include <algorithm>

namespace {
constexpr p_word kEnd = 0xFFFF;
}

Timers::Timers(Scheduler &scheduler, VideoTiming &video, InterruptController &interrupts)
    : scheduler_(scheduler), video_(video), interrupts_(interrupts) {
    for (unsigned index = 0; index < 3; ++index)
        scheduler_.setHandler(event(index), [this, index] {
            update(index);
            scheduleNext(index);
        });
    video_.setChangeHandler([this] { catchUp(); });
}

void Timers::reset() {
    for (unsigned index = 0; index < 3; ++index) {
        counters_[index]       = Counter{};
        counters_[index].time  = scheduler_.now();
        counters_[index].ticks = ticksAt(source(index), scheduler_.now());
        scheduler_.cancel(event(index));
    }
}

Timers::Source Timers::source(unsigned index) const {
    const p_word select = counters_[index].mode >> SourceShift & 3;
    if (index == 2)
        return select >= 2 ? Source::ClockEighth : Source::Clock;
    if ((select & 1) == 0)
        return Source::Clock;
    return index == 0 ? Source::Dots : Source::HBlanks;
}

std::uint64_t Timers::ticksAt(Source source, Cycles at) const {
    switch (source) {
        case Source::Clock:       return at;
        case Source::ClockEighth: return at / 8;
        case Source::Dots:        return video_.dotsUntil(at);
        case Source::HBlanks:     return video_.hblanksUntil(at);
    }
    return 0;
}

Timers::Cycles Timers::whenTicks(Source source, std::uint64_t ticks) const {
    switch (source) {
        case Source::Clock:       return ticks;
        case Source::ClockEighth: return ticks * 8;
        case Source::Dots:        return video_.whenDots(ticks);
        case Source::HBlanks:     return video_.whenHBlanks(ticks);
    }
    return 0;
}

bool Timers::usesBlank(unsigned index) const {
    return index != 2 && (counters_[index].mode & SyncEnable) != 0;
}

bool Timers::stopped(unsigned index, Cycles at) const {
    const Counter &counter = counters_[index];
    if ((counter.mode & SyncEnable) == 0)
        return false;
    const p_word sync = counter.mode >> SyncModeShift & 3;
    if (index == 2)
        return sync == 0 || sync == 3;
    const bool blank = index == 0 ? video_.inHBlankAt(at) : video_.inVBlankAt(at);
    switch (sync) {
        case 0:  return blank;
        case 1:  return false;
        case 2:  return !blank;
        default: return !counter.freed;
    }
}

void Timers::reached(unsigned index, p_word flag, p_word enable) {
    Counter &counter = counters_[index];
    counter.mode |= flag;
    if ((counter.mode & enable) == 0 || (counter.fired && (counter.mode & Repeat) == 0))
        return;
    counter.fired = true;
    if ((counter.mode & Toggle) != 0) {
        counter.mode ^= NoInterrupt;
        if ((counter.mode & NoInterrupt) != 0)
            return; // only falling asks for an interrupt
    }
    // Without toggle the bit only pulses low, too briefly to be read.
    interrupts_.raise(static_cast<Interrupt>(static_cast<unsigned>(Interrupt::Timer0) + index));
}

void Timers::count(unsigned index, std::uint64_t ticks) {
    Counter &counter = counters_[index];
    while (ticks != 0 && !stuck(counter)) {
        const bool   resets    = (counter.mode & ResetAtTarget) != 0;
        const bool   toTarget  = counter.value < counter.target;
        const p_word next      = toTarget ? counter.target : kEnd;
        // From FFFF the next tick goes back to 0.
        if (counter.value == kEnd) {
            counter.value = 0;
            --ticks;
            if (counter.target == 0)
                reached(index, ReachedTarget, InterruptAtTarget);
            continue;
        }
        const std::uint64_t distance = next - counter.value;
        if (ticks < distance) {
            counter.value += static_cast<p_word>(ticks);
            return;
        }
        ticks -= distance;
        counter.value = next;
        if (next == counter.target) {
            reached(index, ReachedTarget, InterruptAtTarget);
            if (resets)
                counter.value = 0;
        }
        if (next == kEnd)
            reached(index, ReachedEnd, InterruptAtEnd);

        // Nothing but the flags can still change over whole turns when no
        // interrupt is asked for: skip them.
        if (resets && toTarget && counter.value == 0 && (counter.mode & (InterruptAtTarget | InterruptAtEnd)) == 0)
            ticks %= std::max<p_word>(counter.target, 1);
    }
}

void Timers::countUntil(unsigned index, Cycles at) {
    Counter            &counter = counters_[index];
    const std::uint64_t ticks   = ticksAt(source(index), at);
    // Rounding at a frame's end can take a dot away from the running total.
    if (static_cast<std::int64_t>(ticks - counter.ticks) > 0) {
        if (!stopped(index, counter.time))
            count(index, ticks - counter.ticks);
        counter.ticks = ticks;
    }
    // Standing on its target, the counter keeps reaching it: reading the flag
    // away does not last.
    if (at > counter.time && counter.value == counter.target && (stuck(counter) || stopped(index, at)))
        counter.mode |= ReachedTarget;
    counter.time = at;
}

void Timers::update(unsigned index) {
    Counter     &counter = counters_[index];
    const Cycles now     = scheduler_.now();
    if (!usesBlank(index)) {
        countUntil(index, now);
        return;
    }
    // Between two edges of the blank nothing changes but the count.
    while (counter.time < now) {
        const Cycles edge = index == 0 ? video_.nextHBlankEdge(counter.time) : video_.nextVBlankEdge(counter.time);
        const Cycles to   = std::min(edge, now);
        const bool   was  = index == 0 ? video_.inHBlankAt(counter.time) : video_.inVBlankAt(counter.time);
        countUntil(index, to);
        const bool is = index == 0 ? video_.inHBlankAt(to) : video_.inVBlankAt(to);
        if (is && !was) {
            const p_word sync = counter.mode >> SyncModeShift & 3;
            if (sync == 1 || sync == 2)
                counter.value = 0;
            counter.freed = true;
        }
    }
}

void Timers::scheduleNext(unsigned index) {
    const Counter &counter = counters_[index];
    const bool     again   = (counter.mode & Repeat) != 0 || !counter.fired;
    p_word         ticks   = ~p_word{0};
    if (again && (counter.mode & InterruptAtTarget) != 0) {
        const bool ahead = counter.value < counter.target;
        // Past the target, or at it, it comes round again after FFFF.
        ticks = ahead ? counter.target - counter.value : kEnd + 1 - counter.value + counter.target;
    }
    if (again && (counter.mode & InterruptAtEnd) != 0)
        ticks = std::min(ticks, counter.value < kEnd ? kEnd - counter.value : kEnd + 1);
    if (ticks == ~p_word{0} || stuck(counter) || (index == 2 && stopped(index, counter.time))) {
        scheduler_.cancel(event(index));
        return;
    }
    const Source from = source(index);
    Cycles       at   = std::max(whenTicks(from, counter.ticks + std::max<p_word>(ticks, 1)), counter.time + 1);
    // A blank may stop or restart it before then: look again when one does.
    if (usesBlank(index))
        at = std::min(at, index == 0 ? video_.nextHBlankEdge(counter.time) : video_.nextVBlankEdge(counter.time));
    scheduler_.schedule(event(index), at);
}

void Timers::catchUp() {
    for (unsigned index = 0; index < 3; ++index)
        update(index);
    // The times worked out so far no longer hold: work them out again once the
    // video timing has changed.
    for (unsigned index = 0; index < 3; ++index)
        if (scheduler_.scheduled(event(index)))
            scheduler_.schedule(event(index), scheduler_.now());
}

p_word Timers::readRegister(p_word address, unsigned) {
    const unsigned index  = (address - kBase) / 0x10;
    const p_word   offset = address & 0xC;
    Counter       &counter = counters_[index];
    update(index);
    p_word value = 0;
    if (offset == 0) {
        value = counter.value;
    } else if (offset == 4) {
        value = counter.mode;
        counter.mode &= ~(ReachedTarget | ReachedEnd);
    } else if (offset == 8) {
        value = counter.target;
    }
    return value >> (8 * (address & 3));
}

void Timers::writeRegister(p_word address, p_word value, unsigned) {
    const unsigned index   = (address - kBase) / 0x10;
    const p_word   offset  = address & 0xC;
    Counter       &counter = counters_[index];
    value                  = value << (8 * (address & 3)) & 0xFFFF;
    update(index);
    bool apart = counter.value != counter.target;
    if (offset == 0) {
        counter.value = value;
        counter.fired = false;
    } else if (offset == 4) {
        counter.mode  = (counter.mode & (ReachedTarget | ReachedEnd)) | (value & 0x3FF) | NoInterrupt;
        counter.value = 0;
        counter.fired = false;
        counter.freed = false;
        counter.ticks = ticksAt(source(index), scheduler_.now());
        apart         = true; // starting again on the target counts as reaching it
    } else if (offset == 8) {
        counter.target = value;
    }
    if (apart && counter.value == counter.target)
        reached(index, ReachedTarget, InterruptAtTarget);
    scheduleNext(index);
}
