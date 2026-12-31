/**
 * @file SoundOutput.cpp
 * @brief The console's sound on the host's device.
 */

#include "system/sound/SoundOutput.hpp"

#include "util/Logger.hpp"

#include <algorithm>
#include <cmath>

namespace {
constexpr int    kWaiting    = SPU::kSampleRate * 45 / 1000; ///< samples to keep in stock
constexpr double kMostChange = 0.005;                        ///< of the pace: too little to be heard
} // namespace

void SoundOutput::open() {
    if (stream_)
        return;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        Logger::log("[sound] none: %s", SDL_GetError());
        return;
    }
    const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, SPU::kSampleRate};
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!stream_) {
        Logger::log("[sound] no device: %s", SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return;
    }
    gaps_.store(0, std::memory_order_relaxed);
    gain_    = 1;
    ratio_   = 1;
    started_ = false;
    SDL_ResumeAudioStreamDevice(stream_);
}

void SoundOutput::close() {
    if (!stream_)
        return;
    SDL_DestroyAudioStream(stream_);
    stream_ = nullptr;
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

void SoundOutput::putSilence(int samples) {
    const std::vector<StereoSample> silence(static_cast<std::size_t>(samples));
    SDL_PutAudioStreamData(stream_, silence.data(), samples * static_cast<int>(sizeof(StereoSample)));
}

void SoundOutput::play(std::span<const StereoSample> samples, double speed) {
    if (!stream_ || samples.empty())
        return;
    const auto wanted = static_cast<int>(kWaiting * speed);
    int        queued = SDL_GetAudioStreamQueued(stream_) / static_cast<int>(sizeof(StereoSample));
    if (queued > 4 * wanted) { // the device has stopped taking any
        SDL_ClearAudioStream(stream_);
        queued = 0;
    }
    if (queued == 0) { // at the start, or after the console stood still
        if (started_)
            gaps_.fetch_add(1, std::memory_order_relaxed);
        started_ = true;
        putSilence(wanted);
        queued = wanted;
    }
    const double off   = static_cast<double>(queued - wanted) / wanted;
    const double ratio = speed * (1 + std::clamp(off * 2 * kMostChange, -kMostChange, kMostChange));
    if (std::abs(ratio - ratio_) > 0.0005 * ratio_) {
        ratio_ = ratio;
        SDL_SetAudioStreamFrequencyRatio(stream_, static_cast<float>(std::clamp(ratio, 0.01, 100.0)));
    }
    if (const float gain = volume(); gain != gain_) {
        gain_ = gain;
        SDL_SetAudioStreamGain(stream_, gain);
    }
    SDL_PutAudioStreamData(stream_, samples.data(), static_cast<int>(samples.size_bytes()));
}
