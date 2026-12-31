#pragma once

#include "system/graphics/GPU.hpp"
#include "system/timing/Scheduler.hpp"

#include <SDL3/SDL.h>

#include <atomic>
#include <functional>
#include <memory>
#include <string>

class Presenter;

/**
 * @brief The host window, and how the console's pictures get into it.
 *
 * At each VBlank the environment hands over the picture (submit()), which is
 * copied and shown from the SDL main thread. macOS presents through Metal at
 * the display's real pixels, other platforms through SDL_Renderer. Every mode
 * presents in step with the display, so nothing tears.
 *
 * Settings can be made at any time, from any thread. open(), close() and
 * setFullscreen() belong to the main thread.
 */
class Display {
    public:
    /// What sets the pace of the console.
    enum Synchronization : int {
        /// The console's own clock, whatever the monitor. Presenting never
        /// holds it back: on a fixed-refresh monitor a picture is now and then
        /// repeated or dropped.
        InternalTimer = 0,
        VSync         = 1, ///< a frame for each monitor refresh
        VSync2        = 2, ///< a frame for every second refresh
        VSync3        = 3, ///< a frame for every third refresh
    };

    /// The window's first size.
    enum Scaling : int {
        Integer = 0,  ///< the largest multiple of 320×240 that fits the screen
        Fit     = -1, ///< three times
        Scale1x = 1,
        Scale2x = 2,
        Scale3x = 3,
    };

    /// How the picture is scaled to its place in the window.
    enum ScalingFilter : int {
        Nearest  = 0, ///< sharp, with uneven pixels
        Bilinear = 1, ///< even, a little blurred
        Hybrid   = 2, ///< Nearest up to the next whole multiple, then Bilinear down (the default)
        MetalFX  = 3, ///< Apple's spatial upscaler, macOS 13 and newer; drawn as Hybrid elsewhere
    };

    /// What a running game's own settings screen changes.
    struct LiveSettings {
        Synchronization synchronization = InternalTimer;
        bool            integerScaling  = false;
        bool            fullscreen      = false;
        ScalingFilter   scalingFilter   = Hybrid;
    };

    Display(Scheduler &scheduler, Synchronization synchronization, Scaling scaling);
    ~Display();

    Display(const Display &)            = delete;
    Display &operator=(const Display &) = delete;

    /// Creates the window. False, with the reason logged, when there can be none.
    bool open(const std::string &title);
    void close();
    bool isOpen() const {
        return window_ != nullptr;
    }

    void setFullscreen(bool fullscreen);
    bool fullscreen() const;

    void setSynchronization(Synchronization synchronization) {
        synchronization_.store(synchronization, std::memory_order_relaxed);
    }
    Synchronization synchronization() const {
        return synchronization_.load(std::memory_order_relaxed);
    }
    /// Draws the picture only at whole multiples of its lines, with borders.
    /// Its width follows from the television's 4:3, not from its dots.
    void setIntegerScaling(bool enabled) {
        integerScaling_.store(enabled, std::memory_order_relaxed);
    }
    bool integerScaling() const {
        return integerScaling_.load(std::memory_order_relaxed);
    }
    void setScalingFilter(ScalingFilter filter) {
        scalingFilter_.store(filter, std::memory_order_relaxed);
    }
    ScalingFilter scalingFilter() const {
        return scalingFilter_.load(std::memory_order_relaxed);
    }
    /// Whether the open window can draw @p filter itself.
    bool scalingFilterSupported(ScalingFilter filter) const;

    /// Applies @p settings and waits for it. For the game's thread: boot() must
    /// be pumping events on the main one.
    void applyLive(const LiveSettings &settings);

    /// Host UI over each finished picture, such as a pause menu. Called with the
    /// scheduler's lock taken, so it must be quick. VRAM is not touched. Set it
    /// before boot().
    void setOverlay(std::function<void(Picture &)> overlay) {
        overlay_ = std::move(overlay);
    }

    /// Takes the picture at VBlank. Needs the scheduler's lock. A picture that
    /// comes before the last one is on screen is dropped.
    void submit(const GPU &gpu);

    /// How much faster than normal the clock must run for the console to be
    /// ready when the display is; 1 with InternalTimer.
    double clockFactor(double frameRate) const;

    /// The picture on screen. Main thread.
    const Picture &shown() const {
        return shown_;
    }

    /// Where a picture goes in an output of the given size, centred.
    static SDL_FRect place(int outputWidth, int outputHeight, const Picture &picture, bool integerScaling);
    /// Hybrid's whole multiple for @p from texels drawn over @p to pixels.
    static int hybridFactor(float to, int from);

    private:
    void        fitWindow();
    void        present();
    void        updateRefreshRate();
    static void presentCallback(void *userdata);

    Scheduler                     &scheduler_;
    std::atomic<Synchronization>   synchronization_;
    Scaling                        scaling_;
    std::atomic<bool>              integerScaling_{false};
    std::atomic<ScalingFilter>     scalingFilter_{Hybrid};
    std::function<void(Picture &)> overlay_;

    SDL_Window                *window_ = nullptr;
    std::unique_ptr<Presenter> presenter_;
    std::atomic<bool>          ready_{false};     ///< pictures can be submitted
    std::atomic<float>         refreshRate_{0};   ///< of the window's display, in Hz
    std::atomic<bool>          pending_{false};   ///< next_ waits for the main thread
    Picture                    next_;
    Picture                    shown_;
};
