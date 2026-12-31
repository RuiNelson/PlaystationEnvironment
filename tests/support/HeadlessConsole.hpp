#pragma once

#include "system/PlaystationEnvironment.hpp"

/// A console with no program, thread or window: the test moves its clock.
class HeadlessConsole final : public PlaystationEnvironment {
    public:
    explicit HeadlessConsole(VideoStandard standard = VideoStandard::NTSC) {
        const auto guard = scheduler().lock();
        videoTiming().reset(standard);
        timers().reset();
        gpu().reset(standard);
    }

    void advance(Scheduler::Cycles cycles) {
        const auto guard = scheduler().lock();
        scheduler().advance(cycles);
    }

    protected:
    void run() override {
    }
};
