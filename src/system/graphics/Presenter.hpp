#pragma once

#include "system/graphics/Display.hpp"

#include <SDL3/SDL.h>

#include <memory>

/**
 * @file Presenter.hpp
 * @brief Puts finished pictures in the window (source-tree only).
 *
 * macOS presents through Metal directly, so that MetalFX can be used; other
 * platforms, and macOS without Metal (the tests' `dummy` video driver), through
 * SDL_Renderer. Main thread only.
 */
class Presenter {
    public:
    /// The largest picture there is, and the size of the textures for it.
    static constexpr int kMaxWidth  = 1024;
    static constexpr int kMaxHeight = 640;

    virtual ~Presenter() = default;

    /// Short name for the log.
    virtual const char *name() const = 0;
    /// Fixed after creation.
    virtual bool supports(Display::ScalingFilter filter) const = 0;
    /// Draws @p picture where Display::place() puts it, black around it, and
    /// presents in step with the display. May wait for it.
    virtual void present(const Picture &picture, bool integerScaling, Display::ScalingFilter filter) = 0;
};

/// Null when the renderer or its texture cannot be created.
std::unique_ptr<Presenter> createSDLPresenter(SDL_Window *window);

#ifdef __APPLE__
/// For a window with SDL_WINDOW_METAL; null when Metal is unavailable.
std::unique_ptr<Presenter> createMetalPresenter(SDL_Window *window);
#endif
