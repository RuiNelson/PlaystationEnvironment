#pragma once

#include "system/sound/SPU.hpp"

#include <SDL3/SDL.h>

#include <atomic>
#include <span>
#include <vector>

/**
 * @brief Plays the console's sound on the host's default device.
 *
 * The console's clock and the sound device's are never quite the same, so the
 * sound is played very slightly faster or slower to keep about 45 ms of it
 * waiting. When the console runs faster than normal the sound does too.
 */
class SoundOutput {
    public:
    SoundOutput() = default;
    ~SoundOutput() {
        close();
    }
    SoundOutput(const SoundOutput &)            = delete;
    SoundOutput &operator=(const SoundOutput &) = delete;

    /// Main thread, with the console's clock stopped. Without a device there is
    /// just no sound.
    void open();
    void close();

    /// 0 is silence and 1, the default, the console's own. Any thread.
    void setVolume(float volume) {
        volume_.store(volume < 0 ? 0 : volume, std::memory_order_relaxed);
    }
    float volume() const {
        return volume_.load(std::memory_order_relaxed);
    }

    /// Adds sound that the console made at @p speed times its normal pace.
    void play(std::span<const StereoSample> samples, double speed);

    /// How often it ran out of sound, since open(). Any thread.
    unsigned gaps() const {
        return gaps_.load(std::memory_order_relaxed);
    }

    private:
    void putSilence(int samples);

    SDL_AudioStream      *stream_ = nullptr;
    std::atomic<float>    volume_{1};
    std::atomic<unsigned> gaps_{0};
    float                 gain_    = 1; ///< as the stream has it
    double                ratio_   = 1;
    bool                  started_ = false;
};
