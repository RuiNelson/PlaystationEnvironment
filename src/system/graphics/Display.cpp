/**
 * @file Display.cpp
 * @brief The host window.
 */

#include "system/graphics/Display.hpp"

#include "Presenter.hpp"
#include "util/Logger.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace {
constexpr int kBaseWidth  = 320;
constexpr int kBaseHeight = 240;
} // namespace

Display::Display(Scheduler &scheduler, Synchronization synchronization, Scaling scaling)
    : scheduler_(scheduler), synchronization_(synchronization), scaling_(scaling) {
}

Display::~Display() {
    close();
}

bool Display::open(const std::string &title) {
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE;
#ifdef __APPLE__
    const char *driver = SDL_GetCurrentVideoDriver();
    const bool  metal  = driver && std::strcmp(driver, "cocoa") == 0;
    if (metal) // the display's real pixels: the system's own 2x would blur the picture
        flags |= SDL_WINDOW_METAL | SDL_WINDOW_HIGH_PIXEL_DENSITY;
#endif
    window_ = SDL_CreateWindow(title.c_str(), kBaseWidth, kBaseHeight, flags);
    if (!window_) {
        Logger::log("[display] no window: %s", SDL_GetError());
        return false;
    }
    fitWindow();
#ifdef __APPLE__
    if (metal)
        presenter_ = createMetalPresenter(window_);
#endif
    if (!presenter_)
        presenter_ = createSDLPresenter(window_);
    if (!presenter_) {
        Logger::log("[display] cannot draw in the window: %s", SDL_GetError());
        close();
        return false;
    }
    Logger::log("[display] presenting through %s", presenter_->name());
    // In front of whatever launched it: macOS does not reliably do that for a
    // process started from a terminal.
    SDL_RaiseWindow(window_);
    updateRefreshRate();
    ready_.store(true, std::memory_order_release);
    return true;
}

void Display::close() {
    ready_.store(false, std::memory_order_release);
    if (!window_)
        return;
    // A picture may still be on its way to this thread.
    while (pending_.load(std::memory_order_acquire))
        SDL_PumpEvents();
    presenter_.reset();
    SDL_DestroyWindow(std::exchange(window_, nullptr));
}

void Display::fitWindow() {
    int scale = scaling_ > 0 ? static_cast<int>(scaling_) : 3;
    if (scaling_ == Integer) {
        SDL_Rect usable{};
        if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable)) {
            int top = 0, left = 0, bottom = 0, right = 0;
            SDL_GetWindowBordersSize(window_, &top, &left, &bottom, &right);
            scale = std::max(1, std::min((usable.w - left - right) / kBaseWidth, (usable.h - top - bottom) / kBaseHeight));
        }
    }
    // macOS does not report the borders, but cuts a window that does not fit
    // with them: go down until the window has the size it was given.
    for (;; --scale) {
        const int width = scale * kBaseWidth, height = scale * kBaseHeight;
        int       gotWidth = width, gotHeight = height;
        SDL_SetWindowSize(window_, width, height);
        SDL_SyncWindow(window_);
        SDL_GetWindowSize(window_, &gotWidth, &gotHeight);
        if (scaling_ != Integer || scale == 1 || (gotWidth == width && gotHeight == height))
            break;
    }
    SDL_SetWindowPosition(window_, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
}

void Display::setFullscreen(bool fullscreen) {
    if (window_)
        SDL_SetWindowFullscreen(window_, fullscreen);
}

bool Display::fullscreen() const {
    return window_ && (SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN) != 0;
}

bool Display::scalingFilterSupported(ScalingFilter filter) const {
    return presenter_ && presenter_->supports(filter);
}

void Display::applyLive(const LiveSettings &settings) {
    setSynchronization(settings.synchronization);
    setIntegerScaling(settings.integerScaling);
    setScalingFilter(settings.scalingFilter);
    struct Call {
        Display *display;
        bool     fullscreen;
    } call{this, settings.fullscreen};
    SDL_RunOnMainThread(
        [](void *userdata) {
            const auto &wanted = *static_cast<Call *>(userdata);
            if (wanted.display->fullscreen() != wanted.fullscreen)
                wanted.display->setFullscreen(wanted.fullscreen);
        },
        &call, true);
}

void Display::updateRefreshRate() {
    const SDL_DisplayMode *mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window_));
    refreshRate_.store(mode ? mode->refresh_rate : 0, std::memory_order_relaxed);
}

double Display::clockFactor(double frameRate) const {
    const float rate = refreshRate_.load(std::memory_order_relaxed);
    if (synchronization() == InternalTimer || rate <= 0 || !ready_.load(std::memory_order_acquire))
        return 1;
    // A console frame in half a refresh. The display then holds the clock at
    // VBlank for the rest of its one, two or three. The margin is for the
    // picture to get to the window: measured at 120 Hz, a tenth is too little
    // and misses refreshes.
    return rate / frameRate * 2;
}

void Display::submit(const GPU &gpu) {
    if (!ready_.load(std::memory_order_acquire) || pending_.load(std::memory_order_acquire))
        return;
    gpu.compose(next_);
    if (overlay_)
        overlay_(next_);
    if (synchronization() != InternalTimer)
        scheduler_.hold(Scheduler::HoldDisplay);
    pending_.store(true, std::memory_order_release);
    if (!SDL_RunOnMainThread(presentCallback, this, false)) {
        pending_.store(false, std::memory_order_release);
        scheduler_.release(Scheduler::HoldDisplay);
    }
}

void Display::presentCallback(void *userdata) {
    static_cast<Display *>(userdata)->present();
}

void Display::present() {
    std::swap(shown_, next_);
    if (presenter_) {
        updateRefreshRate();
        const int times = std::max(1, static_cast<int>(synchronization()));
        for (int i = 0; i < times; ++i)
            presenter_->present(shown_, integerScaling(), scalingFilter());
    }
    pending_.store(false, std::memory_order_release);
    if (scheduler_.held(Scheduler::HoldDisplay)) {
        const auto guard = scheduler_.lock();
        scheduler_.release(Scheduler::HoldDisplay);
    }
}

SDL_FRect Display::place(int outputWidth, int outputHeight, const Picture &picture, bool integerScaling) {
    const float aspect = picture.aspect;
    float       height = std::min(static_cast<float>(outputHeight), static_cast<float>(outputWidth) / aspect);
    if (integerScaling && height >= static_cast<float>(picture.height))
        height = std::floor(height / static_cast<float>(picture.height)) * static_cast<float>(picture.height);
    // On whole pixels, so that no edge is blurred.
    const float width = std::round(height * aspect);
    height            = std::round(height);
    return {std::floor((static_cast<float>(outputWidth) - width) / 2),
            std::floor((static_cast<float>(outputHeight) - height) / 2), width, height};
}

int Display::hybridFactor(float to, int from) {
    // A hair over a whole multiple is that multiple.
    return std::max(1, static_cast<int>(std::ceil(to / static_cast<float>(from) - 1e-3f)));
}
