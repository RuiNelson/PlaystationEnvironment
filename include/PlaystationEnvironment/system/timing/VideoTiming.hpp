#pragma once

#include "data_types.hpp"
#include "system/timing/Scheduler.hpp"

#include <functional>

/// The television standard, which sets the frame rate and the video clock.
enum class VideoStandard : p_byte {
    NTSC, ///< 60 Hz
    PAL,  ///< 50 Hz
};

/**
 * @brief Where the television's beam is, and the VBlank that follows from it.
 *
 * Works out lines, dots and blanking from the scheduler's time. The GPU sets
 * the display mode; the counters use it for their dot, HBlank and VBlank
 * inputs. Needs the scheduler's lock.
 *
 * | | video clock | clocks a line | lines a frame |
 * |------|---------------|------|-----|
 * | NTSC | 53.693175 MHz | 3413 | 263 |
 * | PAL  | 53.203425 MHz | 3406 | 314 |
 *
 * Interlaced, a frame here is one field: 263 and 262 lines in turn for NTSC,
 * 313 and 312 for PAL.
 */
class VideoTiming {
    public:
    using Cycles = Scheduler::Cycles;

    /// What the GPU's display commands choose. Defaults are the GPU's at reset.
    struct DisplayMode {
        VideoStandard standard        = VideoStandard::NTSC;
        bool          interlaced      = false;
        unsigned      clocksPerDot    = 10; ///< 10, 8, 7, 5 or 4: 256 to 640 dots wide
        unsigned      horizontalStart = 0x200;
        unsigned      horizontalEnd   = 0x200 + 256 * 10; ///< video clocks in the line; HBlank is outside
        unsigned      verticalStart   = 0x10;
        unsigned      verticalEnd     = 0x100; ///< lines; VBlank is outside

        bool operator==(const DisplayMode &) const = default;
    };

    explicit VideoTiming(Scheduler &scheduler);

    /// Restarts at the top of a frame in the given standard. The scheduler's
    /// time must be where the frame starts.
    void reset(VideoStandard standard);

    const DisplayMode &mode() const {
        return mode_;
    }
    /// Takes effect at once; the beam stays where it is.
    void setMode(const DisplayMode &mode);

    unsigned linesPerFrame() const;
    unsigned clocksPerLine() const {
        return mode_.standard == VideoStandard::NTSC ? 3413 : 3406;
    }
    /// The console's frame rate, in Hz.
    double frameRate() const;

    /// The line and the video clock in it that the beam is at.
    unsigned line() const;
    unsigned clockInLine() const;
    bool     inHBlank() const;
    bool     inVBlank() const;
    /// Interlace: whether this is the second field. False otherwise.
    bool oddField() const {
        return oddField_;
    }

    /// The first time after @p after at which HBlank or VBlank starts or ends,
    /// or the frame does.
    Cycles nextHBlankEdge(Cycles after) const;
    Cycles nextVBlankEdge(Cycles after) const;
    bool   inHBlankAt(Cycles at) const;
    bool   inVBlankAt(Cycles at) const;

    /// Running totals since reset, for counting: dots gone by, and HBlanks begun.
    std::uint64_t dotsUntil(Cycles at) const;
    std::uint64_t hblanksUntil(Cycles at) const;
    /// The time at which hblanksUntil() or dotsUntil() reaches @p count, when
    /// that is within the current frame; otherwise the frame's end.
    Cycles whenHBlanks(std::uint64_t count) const;
    Cycles whenDots(std::uint64_t count) const;

    /// Called as VBlank begins, and before the totals and the frame move on.
    void setVBlankHandler(std::function<void()> handler) {
        onVBlank_ = std::move(handler);
    }
    /// Called before anything that changes how time turns into lines and dots,
    /// so that the counters can count up to now first.
    void setChangeHandler(std::function<void()> handler) {
        onChange_ = std::move(handler);
    }

    private:
    std::uint64_t clockRate() const {
        return mode_.standard == VideoStandard::NTSC ? 53'693'175 : 53'203'425;
    }
    /// Video clocks from the start of the frame to @p at, and back.
    std::uint64_t clocksAt(Cycles at) const;
    Cycles        timeOf(std::uint64_t clocks) const;
    std::uint64_t clocksPerFrame() const {
        return std::uint64_t{linesPerFrame()} * clocksPerLine();
    }
    void scheduleFrame();
    void endFrame();

    Scheduler            &scheduler_;
    DisplayMode           mode_;
    Cycles                frameStart_    = 0;
    std::uint64_t         clockOffset_   = 0; ///< video clocks into the frame at frameStart_
    std::uint64_t         dotsBefore_    = 0; ///< totals at the start of the frame
    std::uint64_t         hblanksBefore_ = 0;
    bool                  oddField_      = false;
    bool                  vblankDone_    = false; ///< this frame's VBlank has begun
    std::function<void()> onVBlank_;
    std::function<void()> onChange_;
};
