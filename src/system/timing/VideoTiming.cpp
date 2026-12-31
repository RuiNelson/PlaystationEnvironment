/**
 * @file VideoTiming.cpp
 * @brief The television beam: lines, dots, HBlank and VBlank.
 */

#include "system/timing/VideoTiming.hpp"

#include <algorithm>

VideoTiming::VideoTiming(Scheduler &scheduler) : scheduler_(scheduler) {
    scheduler_.setHandler(Scheduler::Event::VBlank, [this] {
        vblankDone_ = true;
        if (onVBlank_)
            onVBlank_();
    });
    scheduler_.setHandler(Scheduler::Event::FrameEnd, [this] { endFrame(); });
}

void VideoTiming::reset(VideoStandard standard) {
    mode_          = DisplayMode{};
    mode_.standard = standard;
    frameStart_    = scheduler_.now();
    clockOffset_   = 0;
    dotsBefore_    = 0;
    hblanksBefore_ = 0;
    oddField_      = false;
    vblankDone_    = false;
    scheduleFrame();
}

void VideoTiming::setMode(const DisplayMode &wanted) {
    DisplayMode mode = wanted;
    mode.clocksPerDot = std::max(mode.clocksPerDot, 1u);
    // A range that is empty or off the frame would mean no blanking at all.
    const DisplayMode defaults;
    if (mode.horizontalStart >= mode.horizontalEnd || mode.horizontalEnd >= 3400) {
        mode.horizontalStart = defaults.horizontalStart;
        mode.horizontalEnd   = defaults.horizontalEnd;
    }
    const unsigned lines = mode.standard == VideoStandard::NTSC ? 262 : 312;
    if (mode.verticalStart >= mode.verticalEnd || mode.verticalEnd >= lines) {
        mode.verticalStart = defaults.verticalStart;
        mode.verticalEnd   = defaults.verticalEnd;
    }
    if (mode == mode_)
        return;

    if (onChange_)
        onChange_();
    const Cycles        now     = scheduler_.now();
    const std::uint64_t dots    = dotsUntil(now);
    const std::uint64_t hblanks = hblanksUntil(now);
    const unsigned      atLine  = line();
    const unsigned      atClock = clockInLine();

    mode_ = mode;
    if (!mode_.interlaced)
        oddField_ = false;
    frameStart_  = now;
    clockOffset_ = std::uint64_t{std::min(atLine, linesPerFrame() - 1)} * clocksPerLine() +
                   std::min(atClock, clocksPerLine() - 1);
    // The totals go on from where they were (modulo 2^64, which is all that
    // counting differences needs).
    dotsBefore_ += dots - dotsUntil(now);
    hblanksBefore_ += hblanks - hblanksUntil(now);
    scheduleFrame();
}

unsigned VideoTiming::linesPerFrame() const {
    if (mode_.interlaced)
        return (mode_.standard == VideoStandard::NTSC ? 263 : 313) - (oddField_ ? 1 : 0);
    return mode_.standard == VideoStandard::NTSC ? 263 : 314;
}

double VideoTiming::frameRate() const {
    const double lines = !mode_.interlaced                        ? linesPerFrame()
                         : mode_.standard == VideoStandard::NTSC ? 262.5
                                                                 : 312.5;
    return static_cast<double>(clockRate()) / (lines * clocksPerLine());
}

std::uint64_t VideoTiming::clocksAt(Cycles at) const {
    return clockOffset_ + (at - frameStart_) * clockRate() / Scheduler::kClockHz;
}

VideoTiming::Cycles VideoTiming::timeOf(std::uint64_t clocks) const {
    if (clocks <= clockOffset_)
        return frameStart_;
    return frameStart_ + ((clocks - clockOffset_) * Scheduler::kClockHz + clockRate() - 1) / clockRate();
}

unsigned VideoTiming::line() const {
    return static_cast<unsigned>(clocksAt(scheduler_.now()) / clocksPerLine());
}

unsigned VideoTiming::clockInLine() const {
    return static_cast<unsigned>(clocksAt(scheduler_.now()) % clocksPerLine());
}

bool VideoTiming::inHBlank() const {
    return inHBlankAt(scheduler_.now());
}

bool VideoTiming::inVBlank() const {
    return inVBlankAt(scheduler_.now());
}

bool VideoTiming::inHBlankAt(Cycles at) const {
    const std::uint64_t clock = clocksAt(at) % clocksPerLine();
    return clock < mode_.horizontalStart || clock >= mode_.horizontalEnd;
}

bool VideoTiming::inVBlankAt(Cycles at) const {
    const std::uint64_t line = clocksAt(at) / clocksPerLine();
    return line < mode_.verticalStart || line >= mode_.verticalEnd;
}

VideoTiming::Cycles VideoTiming::nextHBlankEdge(Cycles after) const {
    const std::uint64_t lineStart = clocksAt(after) / clocksPerLine() * clocksPerLine();
    const Cycles        end       = timeOf(clocksPerFrame());
    for (const std::uint64_t clock : {lineStart + mode_.horizontalStart, lineStart + mode_.horizontalEnd,
                                      lineStart + clocksPerLine() + mode_.horizontalStart}) {
        if (const Cycles at = timeOf(clock); at > after)
            return std::max(after + 1, std::min(at, end));
    }
    return after + 1;
}

VideoTiming::Cycles VideoTiming::nextVBlankEdge(Cycles after) const {
    for (const unsigned line : {mode_.verticalStart, mode_.verticalEnd})
        if (const Cycles at = timeOf(std::uint64_t{line} * clocksPerLine()); at > after)
            return at;
    return std::max(after + 1, timeOf(clocksPerFrame()));
}

std::uint64_t VideoTiming::dotsUntil(Cycles at) const {
    return dotsBefore_ + clocksAt(at) / mode_.clocksPerDot;
}

std::uint64_t VideoTiming::hblanksUntil(Cycles at) const {
    const std::uint64_t clocks = clocksAt(at);
    return hblanksBefore_ + clocks / clocksPerLine() +
           (clocks % clocksPerLine() >= mode_.horizontalEnd ? 1 : 0);
}

VideoTiming::Cycles VideoTiming::whenHBlanks(std::uint64_t count) const {
    const std::uint64_t inFrame = count - hblanksBefore_;
    if (inFrame == 0)
        return frameStart_;
    if (inFrame > linesPerFrame())
        return timeOf(clocksPerFrame());
    return timeOf((inFrame - 1) * clocksPerLine() + mode_.horizontalEnd);
}

VideoTiming::Cycles VideoTiming::whenDots(std::uint64_t count) const {
    const std::uint64_t clocks = (count - dotsBefore_) * mode_.clocksPerDot;
    return timeOf(std::min(clocks, clocksPerFrame()));
}

void VideoTiming::scheduleFrame() {
    if (vblankDone_)
        scheduler_.cancel(Scheduler::Event::VBlank);
    else
        scheduler_.schedule(Scheduler::Event::VBlank, timeOf(std::uint64_t{mode_.verticalEnd} * clocksPerLine()));
    scheduler_.schedule(Scheduler::Event::FrameEnd, timeOf(clocksPerFrame()));
}

void VideoTiming::endFrame() {
    if (onChange_)
        onChange_();
    const Cycles        now    = scheduler_.now();
    const std::uint64_t frame  = clocksPerFrame();
    const std::uint64_t clocks = clocksAt(now);
    dotsBefore_ += frame / mode_.clocksPerDot;
    hblanksBefore_ += linesPerFrame();
    // Rounding may leave the beam a clock or two into the next frame.
    clockOffset_ = clocks > frame ? clocks - frame : 0;
    frameStart_  = now;
    oddField_    = mode_.interlaced && !oddField_;
    vblankDone_  = false;
    scheduleFrame();
}
