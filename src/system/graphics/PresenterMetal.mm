/**
 * @file PresenterMetal.mm
 * @brief Presentation through Metal on macOS: a CAMetalLayer on the SDL window.
 *
 * The low-power GPU unless SDL's hint says otherwise, a drawable that SDL's
 * Metal view keeps at the window's size in the display's real pixels (the
 * window has SDL_WINDOW_HIGH_PIXEL_DENSITY), display sync on, and up to three
 * frames in flight. Hybrid takes two passes; MetalFX uses its spatial scaler.
 */

#include "Presenter.hpp"

#include "util/Logger.hpp"

#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#import <QuartzCore/CAMetalLayer.h>

#include <algorithm>
#include <cmath>

namespace {

constexpr const char *kShaderSource = R"metal(
#include <metal_stdlib>
using namespace metal;

struct Source {
    float2 size;        // the part to draw, in texels
    float2 textureSize; // the whole texture, in texels
};

struct Corner {
    float4 position [[position]];
    float2 texel;
};

// A quad over the viewport, as a triangle strip.
vertex Corner corner(uint id [[vertex_id]], constant Source &source [[buffer(0)]]) {
    const float2 at = float2(float(id & 1u), float(id >> 1u));
    Corner out;
    out.position = float4(at.x * 2.0 - 1.0, 1.0 - at.y * 2.0, 0.0, 1.0);
    out.texel    = at * source.size;
    return out;
}

// Kept to the drawn part's texel centres, so that bilinear sampling never reads past its edge.
fragment float4 pixel(Corner in [[stage_in]],
                      texture2d<float> picture [[texture(0)]],
                      sampler picker [[sampler(0)]],
                      constant Source &source [[buffer(0)]]) {
    const float2 texel = clamp(in.texel, float2(0.5), source.size - 0.5);
    return float4(picture.sample(picker, texel / source.textureSize).rgb, 1.0);
}
)metal";

constexpr int kFramesInFlight = 3;
constexpr int kMaxTextureSize = 16384; // every Mac GPU Metal supports

struct SourceUniforms {
    float size[2];
    float textureSize[2];
};

class MetalPresenter final : public Presenter {
    public:
    ~MetalPresenter() override {
        // Let the GPU finish with the textures before they go.
        if (inFlight_) {
            for (int i = 0; i < kFramesInFlight; ++i)
                dispatch_semaphore_wait(inFlight_, DISPATCH_TIME_FOREVER);
            for (int i = 0; i < kFramesInFlight; ++i)
                dispatch_semaphore_signal(inFlight_);
        }
        layer_ = nil;
        if (view_)
            SDL_Metal_DestroyView(view_);
    }

    const char *name() const override {
        return "Metal";
    }

    bool init(SDL_Window *window) {
        @autoreleasepool {
            device_ = pickDevice();
            if (device_ == nil)
                return false;
            view_ = SDL_Metal_CreateView(window);
            if (!view_)
                return false;
            layer_ = (__bridge CAMetalLayer *)SDL_Metal_GetLayer(view_);
            if (layer_ == nil)
                return false;
            layer_.device             = device_;
            layer_.pixelFormat        = MTLPixelFormatBGRA8Unorm;
            layer_.framebufferOnly    = YES;
            layer_.displaySyncEnabled = YES; // in every mode, so nothing tears

            queue_ = [device_ newCommandQueue];
            if (queue_ == nil)
                return false;

            NSError        *error   = nil;
            id<MTLLibrary>  library = [device_ newLibraryWithSource:@(kShaderSource) options:nil error:&error];
            if (library != nil) {
                MTLRenderPipelineDescriptor *pipeline   = [[MTLRenderPipelineDescriptor alloc] init];
                pipeline.vertexFunction                  = [library newFunctionWithName:@"corner"];
                pipeline.fragmentFunction                = [library newFunctionWithName:@"pixel"];
                pipeline.colorAttachments[0].pixelFormat = layer_.pixelFormat;
                pipeline_ = [device_ newRenderPipelineStateWithDescriptor:pipeline error:&error];
            }
            if (pipeline_ == nil) {
                Logger::log("[display] Metal shaders failed: %s",
                            error ? error.localizedDescription.UTF8String : "unknown error");
                return false;
            }
            nearest_ = makeSampler(MTLSamplerMinMagFilterNearest);
            linear_  = makeSampler(MTLSamplerMinMagFilterLinear);

            MTLTextureDescriptor *picture =
                [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                   width:kMaxWidth
                                                                  height:kMaxHeight
                                                               mipmapped:NO];
            picture.usage = MTLTextureUsageShaderRead;
            for (auto &texture : pictures_) {
                texture = [device_ newTextureWithDescriptor:picture];
                if (texture == nil)
                    return false;
            }
            if (@available(macOS 13.0, *))
                metalFXSupported_ = [MTLFXSpatialScalerDescriptor supportsDevice:device_];
        }
        inFlight_ = dispatch_semaphore_create(kFramesInFlight);
        return true;
    }

    bool supports(Display::ScalingFilter filter) const override {
        return filter != Display::MetalFX || metalFXSupported_;
    }

    void present(const Picture &picture, bool integerScaling, Display::ScalingFilter filter) override {
        @autoreleasepool {
            const CGSize size         = layer_.drawableSize;
            const int    outputWidth  = static_cast<int>(size.width);
            const int    outputHeight = static_cast<int>(size.height);
            if (outputWidth <= 0 || outputHeight <= 0)
                return;

            dispatch_semaphore_wait(inFlight_, DISPATCH_TIME_FOREVER);
            id<MTLTexture> texture = pictures_[slot_];
            slot_                  = (slot_ + 1) % kFramesInFlight;
            [texture replaceRegion:MTLRegionMake2D(0, 0, static_cast<NSUInteger>(picture.width),
                                                   static_cast<NSUInteger>(picture.height))
                       mipmapLevel:0
                         withBytes:picture.pixels.data()
                       bytesPerRow:static_cast<NSUInteger>(picture.width) * 4];

            const SDL_FRect      to       = Display::place(outputWidth, outputHeight, picture, integerScaling);
            id<MTLCommandBuffer> commands = [queue_ commandBuffer];
            const Scaled         scaled   = scale(commands, texture, picture, to, filter);
            id<CAMetalDrawable>  drawable = [layer_ nextDrawable];
            if (drawable != nil) {
                const MTLClearColor black = MTLClearColorMake(0, 0, 0, 1);
                draw(commands, drawable.texture, &black, scaled.place, scaled.source, scaled.width, scaled.height,
                     scaled.linear);
                [commands presentDrawable:drawable];
            }
            dispatch_semaphore_t inFlight = inFlight_;
            [commands addCompletedHandler:^(id<MTLCommandBuffer>) {
              dispatch_semaphore_signal(inFlight);
            }];
            [commands commit];
        }
    }

    private:
    /// What the last pass draws, and where.
    struct Scaled {
        id<MTLTexture> source;
        int            width;
        int            height;
        bool           linear;
        MTLViewport    place;
    };

    /// Encodes the passes @p filter needs before the last one.
    Scaled scale(id<MTLCommandBuffer>   commands,
                 id<MTLTexture>         texture,
                 const Picture         &picture,
                 const SDL_FRect       &to,
                 Display::ScalingFilter filter) {
        Scaled result{texture, picture.width, picture.height, filter == Display::Bilinear,
                      MTLViewport{to.x, to.y, to.w, to.h, 0, 1}};
        if (filter == Display::MetalFX && metalFXSupported_) {
            if (@available(macOS 13.0, *)) {
                const int      width    = std::max(1, static_cast<int>(std::lround(to.w)));
                const int      height   = std::max(1, static_cast<int>(std::lround(to.h)));
                id<MTLTexture> upscaled = metalFX(commands, texture, picture, width, height);
                if (upscaled != nil) // already the size it is drawn at
                    return {upscaled, width, height, false, MTLViewport{to.x, to.y, double(width), double(height), 0, 1}};
            }
        }
        if (filter == Display::Hybrid || filter == Display::MetalFX) {
            const int width  = std::min(picture.width * Display::hybridFactor(to.w, picture.width), kMaxTextureSize);
            const int height = std::min(picture.height * Display::hybridFactor(to.h, picture.height), kMaxTextureSize);
            id<MTLTexture> whole = scratch(hybrid_, width, height, MTLTextureUsageRenderTarget);
            if (whole != nil) {
                draw(commands, whole, nullptr, MTLViewport{0, 0, double(width), double(height), 0, 1}, texture,
                     picture.width, picture.height, false);
                result.source = whole;
                result.width  = width;
                result.height = height;
                result.linear = true;
            }
        }
        return result;
    }

    /// One pass: the top left width×height of @p source into @p place of @p target, cleared first when given a colour.
    void draw(id<MTLCommandBuffer> commands,
              id<MTLTexture>       target,
              const MTLClearColor *clear,
              MTLViewport          place,
              id<MTLTexture>       source,
              int                  width,
              int                  height,
              bool                 linear) {
        MTLRenderPassDescriptor *pass        = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture     = target;
        pass.colorAttachments[0].loadAction  = clear ? MTLLoadActionClear : MTLLoadActionDontCare;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        if (clear)
            pass.colorAttachments[0].clearColor = *clear;
        const SourceUniforms uniforms{{float(width), float(height)}, {float(source.width), float(source.height)}};
        id<MTLRenderCommandEncoder> encoder = [commands renderCommandEncoderWithDescriptor:pass];
        [encoder setViewport:place];
        [encoder setRenderPipelineState:pipeline_];
        [encoder setVertexBytes:&uniforms length:sizeof uniforms atIndex:0];
        [encoder setFragmentBytes:&uniforms length:sizeof uniforms atIndex:0];
        [encoder setFragmentTexture:source atIndex:0];
        [encoder setFragmentSamplerState:(linear ? linear_ : nearest_) atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
        [encoder endEncoding];
    }

    /// A GPU-only texture in @p slot, remade when its size changes. One serves
    /// every frame in flight, since the GPU keeps their passes in order.
    id<MTLTexture> scratch(id<MTLTexture> __strong &slot, int width, int height, MTLTextureUsage usage) {
        if (slot != nil && static_cast<int>(slot.width) == width && static_cast<int>(slot.height) == height)
            return slot;
        MTLTextureDescriptor *descriptor =
            [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                               width:static_cast<NSUInteger>(width)
                                                              height:static_cast<NSUInteger>(height)
                                                           mipmapped:NO];
        descriptor.usage       = usage | MTLTextureUsageShaderRead;
        descriptor.storageMode = MTLStorageModePrivate;
        slot                   = [device_ newTextureWithDescriptor:descriptor];
        return slot;
    }

    /// MetalFX's upscale of the picture; nil when it cannot be made.
    id<MTLTexture> metalFX(id<MTLCommandBuffer> commands, id<MTLTexture> texture, const Picture &picture, int width,
                           int height) API_AVAILABLE(macos(13.0)) {
        id<MTLFXSpatialScaler> scaler = scaler_;
        if (scaler == nil || static_cast<int>(scaler.outputWidth) != width ||
            static_cast<int>(scaler.outputHeight) != height) {
            MTLFXSpatialScalerDescriptor *descriptor = [[MTLFXSpatialScalerDescriptor alloc] init];
            descriptor.inputWidth          = kMaxWidth; // the texture; the picture in it varies
            descriptor.inputHeight         = kMaxHeight;
            descriptor.outputWidth         = static_cast<NSUInteger>(width);
            descriptor.outputHeight        = static_cast<NSUInteger>(height);
            descriptor.colorTextureFormat  = MTLPixelFormatBGRA8Unorm;
            descriptor.outputTextureFormat = MTLPixelFormatBGRA8Unorm;
            descriptor.colorProcessingMode = MTLFXSpatialScalerColorProcessingModePerceptual;
            scaler                         = [descriptor newSpatialScalerWithDevice:device_];
            if (scaler == nil || (scaler.colorTextureUsage & ~texture.usage) != 0) {
                Logger::log("[display] MetalFX cannot scale %dx%d to %dx%d", picture.width, picture.height, width, height);
                scaler_           = nil;
                metalFXSupported_ = false; // do not try again for every picture
                return nil;
            }
            scaler_ = scaler;
        }
        id<MTLTexture> output = scratch(upscaled_, width, height, scaler.outputTextureUsage);
        if (output == nil)
            return nil;
        scaler.colorTexture       = texture;
        scaler.outputTexture      = output;
        scaler.inputContentWidth  = static_cast<NSUInteger>(picture.width);
        scaler.inputContentHeight = static_cast<NSUInteger>(picture.height);
        [scaler encodeToCommandBuffer:commands];
        return output;
    }

    static id<MTLDevice> pickDevice() {
        // As SDL's own renderer: the integrated GPU of a Mac with two, so as not to wake the other.
        if (SDL_GetHintBoolean(SDL_HINT_RENDER_METAL_PREFER_LOW_POWER_DEVICE, true)) {
            for (id<MTLDevice> device in MTLCopyAllDevices()) {
                if (device.isLowPower)
                    return device;
            }
        }
        return MTLCreateSystemDefaultDevice();
    }

    id<MTLSamplerState> makeSampler(MTLSamplerMinMagFilter filter) {
        MTLSamplerDescriptor *sampler = [[MTLSamplerDescriptor alloc] init];
        sampler.minFilter             = filter;
        sampler.magFilter             = filter;
        sampler.sAddressMode          = MTLSamplerAddressModeClampToEdge;
        sampler.tAddressMode          = MTLSamplerAddressModeClampToEdge;
        return [device_ newSamplerStateWithDescriptor:sampler];
    }

    SDL_MetalView              view_ = nullptr;
    id<MTLDevice>              device_;
    CAMetalLayer              *layer_;
    id<MTLCommandQueue>        queue_;
    id<MTLRenderPipelineState> pipeline_;
    id<MTLSamplerState>        nearest_;
    id<MTLSamplerState>        linear_;
    id<MTLTexture>             pictures_[kFramesInFlight];
    id<MTLTexture>             hybrid_;
    id<MTLTexture>             upscaled_;
    id                         scaler_; // id<MTLFXSpatialScaler>, macOS 13
    bool                       metalFXSupported_ = false;
    int                        slot_             = 0;
    dispatch_semaphore_t       inFlight_;
};

} // namespace

std::unique_ptr<Presenter> createMetalPresenter(SDL_Window *window) {
    auto presenter = std::make_unique<MetalPresenter>();
    if (!presenter->init(window))
        return nullptr;
    return presenter;
}
