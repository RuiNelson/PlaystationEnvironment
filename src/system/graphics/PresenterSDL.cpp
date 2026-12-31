/**
 * @file PresenterSDL.cpp
 * @brief Presentation through SDL_Renderer (every platform but macOS, and its fallback).
 */

#include "Presenter.hpp"

#include <algorithm>

namespace {

class SDLPresenter final : public Presenter {
    public:
    SDLPresenter(SDL_Renderer *renderer, SDL_Texture *texture) : renderer_(renderer), texture_(texture) {
    }

    ~SDLPresenter() override {
        SDL_DestroyTexture(intermediate_);
        SDL_DestroyTexture(texture_);
        SDL_DestroyRenderer(renderer_);
    }

    const char *name() const override {
        return "SDL";
    }

    bool supports(Display::ScalingFilter filter) const override {
        return filter != Display::MetalFX;
    }

    void present(const Picture &picture, bool integerScaling, Display::ScalingFilter filter) override {
        int outputWidth = 0, outputHeight = 0;
        if (!SDL_GetRenderOutputSize(renderer_, &outputWidth, &outputHeight) || outputWidth <= 0 || outputHeight <= 0)
            return;
        const SDL_Rect  area{0, 0, picture.width, picture.height};
        const SDL_FRect from{0, 0, static_cast<float>(picture.width), static_cast<float>(picture.height)};
        const SDL_FRect to = Display::place(outputWidth, outputHeight, picture, integerScaling);
        SDL_UpdateTexture(texture_, &area, picture.pixels.data(), picture.width * 4);

        SDL_Texture *whole = nullptr;
        if (filter == Display::Hybrid || filter == Display::MetalFX) {
            const int width  = picture.width * Display::hybridFactor(to.w, picture.width);
            const int height = picture.height * Display::hybridFactor(to.h, picture.height);
            if (width <= maxTextureSize_ && height <= maxTextureSize_)
                whole = intermediate(width, height);
            if (whole) {
                SDL_SetTextureScaleMode(texture_, SDL_SCALEMODE_NEAREST);
                SDL_SetRenderTarget(renderer_, whole);
                SDL_RenderTexture(renderer_, texture_, &from, nullptr);
                SDL_SetRenderTarget(renderer_, nullptr);
            }
        }
        SDL_SetRenderDrawColor(renderer_, 0, 0, 0, SDL_ALPHA_OPAQUE);
        SDL_RenderClear(renderer_);
        if (whole) {
            SDL_RenderTexture(renderer_, whole, nullptr, &to);
        } else {
            SDL_SetTextureScaleMode(texture_, filter == Display::Nearest ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
            SDL_RenderTexture(renderer_, texture_, &from, &to);
        }
        SDL_RenderPresent(renderer_);
    }

    private:
    /// The hybrid pass's target; remade when its size changes. Null when it cannot be made.
    SDL_Texture *intermediate(int width, int height) {
        if (intermediate_ && intermediateWidth_ == width && intermediateHeight_ == height)
            return intermediate_;
        SDL_DestroyTexture(intermediate_);
        intermediate_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_TARGET, width, height);
        intermediateWidth_  = width;
        intermediateHeight_ = height;
        if (intermediate_)
            SDL_SetTextureScaleMode(intermediate_, SDL_SCALEMODE_LINEAR);
        return intermediate_;
    }

    SDL_Renderer *renderer_;
    SDL_Texture  *texture_;
    SDL_Texture  *intermediate_       = nullptr;
    int           intermediateWidth_  = 0;
    int           intermediateHeight_ = 0;
    int           maxTextureSize_     = static_cast<int>(
        SDL_GetNumberProperty(SDL_GetRendererProperties(renderer_), SDL_PROP_RENDERER_MAX_TEXTURE_SIZE_NUMBER, 4096));
};

} // namespace

std::unique_ptr<Presenter> createSDLPresenter(SDL_Window *window) {
    SDL_Renderer *renderer = SDL_CreateRenderer(window, nullptr);
    if (!renderer)
        return nullptr;
    // In every mode, so nothing tears. InternalTimer does not wait for the
    // presenting, so this does not pace it.
    SDL_SetRenderVSync(renderer, 1);
    SDL_Texture *texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING,
                                             Presenter::kMaxWidth, Presenter::kMaxHeight);
    if (!texture) {
        SDL_DestroyRenderer(renderer);
        return nullptr;
    }
    return std::make_unique<SDLPresenter>(renderer, texture);
}
