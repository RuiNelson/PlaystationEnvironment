#pragma once

#include "system/PlaystationEnvironment.hpp"

/// A console with no program, thread or window: the test moves its clock.
class HeadlessConsole final : public PlaystationEnvironment {
    public:
    explicit HeadlessConsole(VideoStandard standard = VideoStandard::NTSC) {
        setVideoStandard(standard);
        controllers().setConfiguration(ControlsConfigStore::defaults()); // whatever controls.yaml says
        resetHardware();
    }

    void advance(Scheduler::Cycles cycles) {
        const auto guard = scheduler().lock();
        scheduler().advance(cycles);
    }

    void powerCycle() {
        resetHardware();
    }

    protected:
    void run() override {
    }
};
