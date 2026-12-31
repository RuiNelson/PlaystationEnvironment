#include "support/Check.hpp"
#include "support/HeadlessConsole.hpp"

#include <cmath>
#include <vector>

namespace {

using Cycles = Scheduler::Cycles;

struct Rig {
    Scheduler           scheduler;
    VideoTiming         video{scheduler};
    std::vector<Cycles> vblanks;

    explicit Rig(VideoStandard standard) {
        video.setVBlankHandler([this] { vblanks.push_back(scheduler.now()); });
        video.reset(standard);
    }
};

void frameRates() {
    for (const auto &[standard, interlaced, rate] :
         {std::tuple{VideoStandard::NTSC, false, 59.817}, std::tuple{VideoStandard::NTSC, true, 59.931},
          std::tuple{VideoStandard::PAL, false, 49.747}, std::tuple{VideoStandard::PAL, true, 49.986}}) {
        Rig  rig(standard);
        auto mode       = rig.video.mode();
        mode.interlaced = interlaced;
        rig.video.setMode(mode);
        CHECK(std::abs(rig.video.frameRate() - rate) < 0.001);
        rig.scheduler.advance(Scheduler::kClockHz * 10);
        const double measured = static_cast<double>(rig.vblanks.size() - 1) * Scheduler::kClockHz /
                                static_cast<double>(rig.vblanks.back() - rig.vblanks.front());
        CHECK(std::abs(measured - rate) < 0.002);
    }
}

void beam() {
    Rig            rig(VideoStandard::NTSC);
    auto          &video = rig.video;
    std::uint64_t  hblanks = 0;
    unsigned       lastLine = 0;
    bool           wasBlank = true;
    for (int i = 0; i < 40'000; ++i) { // over two frames, 32 cycles at a time
        rig.scheduler.advance(32);
        CHECK(video.line() < 263);
        CHECK(video.clockInLine() < 3413);
        CHECK(video.line() == lastLine || video.line() == lastLine + 1 || video.line() == 0);
        CHECK_EQUAL(video.inVBlank(), video.line() < 16 || video.line() >= 256);
        const bool blank = video.inHBlank();
        if (blank && !wasBlank)
            ++hblanks;
        wasBlank = blank;
        lastLine = video.line();
        CHECK_EQUAL(video.hblanksUntil(rig.scheduler.now()), hblanks);
        const Cycles edge = video.nextHBlankEdge(rig.scheduler.now());
        CHECK(edge > rig.scheduler.now());
        CHECK(edge - rig.scheduler.now() < 2200);
        CHECK(video.inHBlankAt(edge) != blank || video.line() == 262); // or the frame's end
    }
}

/// Changing the mode in the middle of a frame moves neither the beam nor the totals.
void changingMode() {
    Rig   rig(VideoStandard::NTSC);
    auto &video = rig.video;
    rig.scheduler.advance(300'000);
    const Cycles now     = rig.scheduler.now();
    const auto   line    = video.line();
    const auto   dots    = video.dotsUntil(now);
    const auto   hblanks = video.hblanksUntil(now);
    auto         mode    = video.mode();
    mode.clocksPerDot    = 4;
    mode.horizontalEnd   = mode.horizontalStart + 2560;
    mode.standard        = VideoStandard::PAL;
    video.setMode(mode);
    CHECK_EQUAL(video.line(), line);
    CHECK_EQUAL(video.dotsUntil(now), dots);
    CHECK_EQUAL(video.hblanksUntil(now), hblanks);
    CHECK_EQUAL(video.linesPerFrame(), 314u);

    // A display range off the screen does not take VBlank away.
    mode.verticalStart = 500;
    mode.verticalEnd   = 600;
    video.setMode(mode);
    rig.vblanks.clear();
    rig.scheduler.advance(Scheduler::kClockHz);
    CHECK(rig.vblanks.size() == 49 || rig.vblanks.size() == 50);
}

/// VBlank moved to a line already gone by still comes, once.
void vblankMovedIntoThePast() {
    Rig   rig(VideoStandard::NTSC);
    auto &video = rig.video;
    while (video.line() < 200)
        rig.scheduler.advance(1000);
    CHECK(rig.vblanks.empty());
    auto mode        = video.mode();
    mode.verticalEnd = 180;
    video.setMode(mode);
    rig.scheduler.advance(1000);
    CHECK_EQUAL(rig.vblanks.size(), std::size_t{1});
    while (video.line() >= 200)
        rig.scheduler.advance(1000);
    CHECK_EQUAL(rig.vblanks.size(), std::size_t{1});
}

} // namespace

int main() {
    frameRates();
    beam();
    changingMode();
    vblankMovedIntoThePast();
}
