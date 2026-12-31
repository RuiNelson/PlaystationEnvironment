#pragma once

#include "data_types.hpp"
#include "system/cdrom/DiscImage.hpp"
#include "system/sound/SPU.hpp"

#include <array>
#include <deque>
#include <vector>

/**
 * @brief What the disc drive puts out as sound: audio tracks, and XA-ADPCM, which
 *        it decodes and converts to 44.1 kHz.
 */
class DiscSound {
    public:
    void reset();
    /// Forgets the sound that is waiting.
    void clear();

    /// Adds a sector of an audio track; @p fast at double speed.
    void addAudio(const DiscImage::Sector &sector, bool fast);
    /// Adds a sector of XA-ADPCM.
    void addXA(const DiscImage::Sector &sector);
    bool playingXA() const {
        return !waiting_.empty() && waiting_.front().step < 7;
    }

    /// The next of 44100 samples a second.
    StereoSample next();

    /// How much of each side goes to each, 80h for all of it: left to left, left to
    /// right, right to right, right to left.
    void setVolume(const std::array<p_byte, 4> &volume) {
        volume_ = volume;
    }
    void setMuted(bool muted) {
        muted_ = muted;
    }
    void setXAMuted(bool muted) {
        xaMuted_ = muted;
    }

    private:
    struct Chunk {
        std::vector<StereoSample> samples;
        unsigned                  step; ///< samples for each that is put out, in 1/7
    };
    /// More than this is not kept: software plays sectors faster than they sound.
    static constexpr std::size_t kMostChunks = 3;

    StereoSample take();
    void         decode(const p_byte *portion, unsigned block, bool wide, unsigned side,
                        std::array<std::int16_t, 28> &to);

    std::deque<Chunk>                          waiting_;
    std::size_t                                at_ = 0; ///< in the first one
    std::array<std::array<int, 2>, 2>          history_{};
    std::array<std::array<std::int16_t, 32>, 2> recent_{}; ///< a ring, for the conversion
    unsigned                                   recentAt_ = 0;
    unsigned                                   phase_    = 0;
    std::array<p_byte, 4>                      volume_{0x80, 0, 0x80, 0};
    bool                                       muted_   = false;
    bool                                       xaMuted_ = false;
};
