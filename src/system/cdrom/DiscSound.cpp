/**
 * @file DiscSound.cpp
 * @brief Audio tracks and XA-ADPCM.
 */

#include "system/cdrom/DiscSound.hpp"

#include <algorithm>

namespace {

constexpr std::size_t kTaps = 25;

/// From 37800 to 44100 Hz: seven samples come out for six, each with a filter of its
/// own. The numbers are those of psx-spx's zigzag interpolation, in order.
constexpr std::array<std::array<std::int16_t, kTaps>, 7> kFilters = {{
    {0, -0x0005, 0x0011, -0x0023, 0x0046, -0x0017, -0x0044, 0x015B, -0x0347, 0x080E, -0x1249, 0x3C07, 0x53E0,
     -0x16FA, 0x0AFA, -0x0548, 0x027B, -0x00EB, 0x001A, 0x002B, -0x0023, 0x0010, -0x0008, 0x0002, 0},
    {0, -0x0002, 0x000A, -0x0022, 0x0041, -0x0054, 0x0034, 0x0009, -0x010A, 0x0400, -0x0A78, 0x234C, 0x6794,
     -0x1780, 0x0BCD, -0x0623, 0x0350, -0x016D, 0x006B, 0x000A, -0x0010, 0x0011, -0x0008, 0x0003, -0x0001},
    {-0x0002, 0, 0x0003, -0x0013, 0x003C, -0x004B, 0x00A2, -0x00E3, 0x0132, -0x0043, -0x0267, 0x0C9D, 0x74BB,
     -0x11B4, 0x09B8, -0x05BF, 0x0372, -0x01A8, 0x00A6, -0x001B, 0x0005, 0x0006, -0x0008, 0x0003, -0x0001},
    {-0x0001, 0x0003, -0x0002, -0x0005, 0x001F, -0x004A, 0x00B3, -0x0192, 0x02B1, -0x039E, 0x04F8, -0x05A6, 0x7939,
     -0x05A6, 0x04F8, -0x039E, 0x02B1, -0x0192, 0x00B3, -0x004A, 0x001F, -0x0005, -0x0002, 0x0003, -0x0001},
    {-0x0001, 0x0003, -0x0008, 0x0006, 0x0005, -0x001B, 0x00A6, -0x01A8, 0x0372, -0x05BF, 0x09B8, -0x11B4, 0x74BB,
     0x0C9D, -0x0267, -0x0043, 0x0132, -0x00E3, 0x00A2, -0x004B, 0x003C, -0x0013, 0x0003, 0, -0x0002},
    {-0x0001, 0x0003, -0x0008, 0x0011, -0x0010, 0x000A, 0x006B, -0x016D, 0x0350, -0x0623, 0x0BCD, -0x1780, 0x6794,
     0x234C, -0x0A78, 0x0400, -0x010A, 0x0009, 0x0034, -0x0054, 0x0041, -0x0022, 0x000A, -0x0002, 0},
    {0, 0x0002, -0x0008, 0x0010, -0x0023, 0x002B, 0x001A, -0x00EB, 0x027B, -0x0548, 0x0AFA, -0x16FA, 0x53E0,
     0x3C07, -0x1249, 0x080E, -0x0347, 0x015B, -0x0044, -0x0017, 0x0046, -0x0023, 0x0011, -0x0005, 0},
}};

constexpr std::int16_t saturate(int value) {
    return static_cast<std::int16_t>(std::clamp(value, -0x8000, 0x7FFF));
}

} // namespace

void DiscSound::reset() {
    clear();
    volume_ = {0x80, 0, 0x80, 0};
    muted_ = xaMuted_ = false;
}

void DiscSound::clear() {
    waiting_.clear();
    at_      = 0;
    history_ = {};
    recent_  = {};
    recentAt_ = phase_ = 0;
}

void DiscSound::addAudio(const DiscImage::Sector &sector, bool fast) {
    if (waiting_.size() >= kMostChunks)
        return;
    Chunk chunk{{}, fast ? 14u : 7u};
    chunk.samples.reserve(sector.size() / 4);
    for (std::size_t i = 0; i < sector.size(); i += 4)
        chunk.samples.push_back({static_cast<std::int16_t>(sector[i] | sector[i + 1] << 8),
                                 static_cast<std::int16_t>(sector[i + 2] | sector[i + 3] << 8)});
    waiting_.push_back(std::move(chunk));
}

/// 28 samples from a sound group's @p block.
void DiscSound::decode(const p_byte *portion, unsigned block, bool wide, unsigned side,
                       std::array<std::int16_t, 28> &to) {
    static constexpr int kPrevious[4] = {0, 60, 115, 98}, kBefore[4] = {0, 0, -52, -55};
    const p_byte         header = portion[4 + (block & 3) + (block & 4) * 2];
    const unsigned       filter = header >> 4 & 3;
    const int            shift  = (header & 0xF) > 12 ? 9 : header & 0xF;
    auto                &old    = history_[side];
    for (std::size_t i = 0; i < to.size(); ++i) {
        const p_byte *const word = portion + 16 + 4 * i;
        const auto          raw  = static_cast<std::int16_t>(wide ? word[block] << 8 : word[block / 2] >> (block % 2 * 4) << 12);
        const int           sample =
            saturate((raw >> shift) + ((old[0] * kPrevious[filter] + old[1] * kBefore[filter] + 32) >> 6));
        old   = {sample, old[0]};
        to[i] = static_cast<std::int16_t>(sample);
    }
}

void DiscSound::addXA(const DiscImage::Sector &sector) {
    if (waiting_.size() >= kMostChunks)
        return;
    const p_byte   coding = sector[19];
    const bool     stereo = (coding & 3) == 1, wide = (coding >> 4 & 3) == 1;
    const unsigned blocks = wide ? 4 : 8;
    Chunk          chunk{{}, (coding >> 2 & 3) == 1 ? 3u : 6u};
    for (unsigned portion = 0; portion < 18; ++portion) {
        const p_byte *const          at = &sector[24 + 128 * portion];
        std::array<std::int16_t, 28> left, right;
        for (unsigned block = 0; block < blocks; block += stereo ? 2 : 1) {
            decode(at, block, wide, 0, left);
            if (stereo)
                decode(at, block + 1, wide, 1, right);
            for (std::size_t i = 0; i < left.size(); ++i)
                chunk.samples.push_back({left[i], stereo ? right[i] : left[i]});
        }
    }
    waiting_.push_back(std::move(chunk));
}

StereoSample DiscSound::take() {
    if (waiting_.empty())
        return {};
    const StereoSample sample = waiting_.front().samples[at_++];
    if (at_ == waiting_.front().samples.size()) {
        waiting_.pop_front();
        at_ = 0;
    }
    return sample;
}

StereoSample DiscSound::next() {
    if (waiting_.empty())
        return {};
    const unsigned step = waiting_.front().step;
    StereoSample   sample;
    if (step >= 7) {
        for (unsigned i = 0; i < step; i += 7)
            sample = take();
    } else {
        std::array<int, 2> sums{};
        for (std::size_t side = 0; side < 2; ++side)
            for (std::size_t i = 0; i < kTaps; ++i)
                sums[side] += kFilters[phase_][i] * recent_[side][(recentAt_ + 32 - kTaps + i) % 32];
        sample = {saturate(sums[0] >> 15), saturate(sums[1] >> 15)};
        phase_ += step;
        if (phase_ >= 7) {
            phase_ -= 7;
            const StereoSample in = take();
            recent_[0][recentAt_] = in.left;
            recent_[1][recentAt_] = in.right;
            recentAt_             = (recentAt_ + 1) % 32;
        }
        if (xaMuted_)
            return {};
    }
    if (muted_)
        return {};
    return {saturate((sample.left * volume_[0] >> 7) + (sample.right * volume_[3] >> 7)),
            saturate((sample.left * volume_[1] >> 7) + (sample.right * volume_[2] >> 7))};
}
