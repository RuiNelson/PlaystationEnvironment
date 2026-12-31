#pragma once

#include "support/TestDisc.hpp"

#include <cmath>
#include <numbers>

/**
 * A video for tests in the format of most games: a .STR file whose pictures are
 * compressed as "BS version 2", with XA sound in every eighth sector. Drawn here, and
 * always the same.
 *
 * 320 by 240, for a disc at double speed: seven sectors of picture and one of sound a
 * frame, which makes 18.75 frames and 37800 samples a second.
 */
namespace TestVideo {

constexpr int kWidth = 320, kHeight = 240, kFrames = 80, kGroup = 8, kSectors = kFrames * kGroup;
constexpr std::size_t kPayload = 2016; ///< of a picture sector, after its header

struct Colour {
    float r, g, b;
};

/// A sky that changes colour, a sun that moves across it, and hard edges below.
inline Colour pixelAt(int frame, int x, int y) {
    const float  time = static_cast<float>(frame) / kFrames;
    const float  down = static_cast<float>(y) / kHeight;
    const double dx = x - (20 + 280 * time), dy = y - (150 - 100 * std::sin(time * std::numbers::pi));
    if (dx * dx + dy * dy < 30 * 30)
        return {255, 230, 90};
    if (y >= 180) {
        const bool light = ((x + frame * 3) / 20 + (y - 180) / 20) % 2 == 0;
        return light ? Colour{60, 150, 60} : Colour{20, 70, 40};
    }
    return {200 * time + 40 * down, 60 + 100 * down, 220 - 120 * time};
}

/// Bits go out from the top of halfwords, which are little-endian.
class BitWriter {
    public:
    std::vector<p_byte> bytes;

    void put(p_word value, unsigned count) {
        for (unsigned i = count; i-- != 0;) {
            if (used_ % 16 == 0)
                bytes.insert(bytes.end(), 2, 0);
            if ((value >> i & 1) != 0)
                bytes[bytes.size() - (used_ % 16 < 8 ? 1 : 2)] |= static_cast<p_byte>(0x80 >> (used_ % 8));
            ++used_;
        }
    }

    private:
    std::size_t used_ = 0;
};

/// The Huffman codes for a run of zeros and the value after it, before the sign bit.
struct Code {
    p_word bits;
    unsigned length;
    std::vector<p_half> meanings; ///< by the bits that follow
};

inline const std::vector<Code> &codes() {
    static const std::vector<Code> all = {
        {0b11, 2, {0x0001}},
        {0b011, 3, {0x0401}},
        {0b010, 3, {0x0002, 0x0801}},
        {0b0011, 4, {0x1001, 0x0C01}},
        {0b00101, 5, {0x0003}},
        {0b00100, 5, {0x3401, 0x0006, 0x3001, 0x2C01, 0x0C02, 0x0403, 0x0005, 0x2801}},
        {0b0001, 4, {0x1C01, 0x1801, 0x0402, 0x1401}},
        {0b00001, 5, {0x0802, 0x2401, 0x0004, 0x2001}},
        {0b0000001, 7, {0x4001, 0x1402, 0x0007, 0x0803, 0x0404, 0x3C01, 0x3801, 0x1002}},
        {0b00000001, 8, {0x000B, 0x2002, 0x1003, 0x000A, 0x0804, 0x1C02, 0x5401, 0x5001,
                         0x0009, 0x4C01, 0x4801, 0x0405, 0x0C03, 0x0008, 0x1802, 0x4401}},
        {0b000000001, 9, {0x2802, 0x2402, 0x1403, 0x0C04, 0x0805, 0x0407, 0x0406, 0x000F,
                          0x000E, 0x000D, 0x000C, 0x6801, 0x6401, 0x6001, 0x5C01, 0x5801}},
        {0b0000000001, 10, {0x001F, 0x001E, 0x001D, 0x001C, 0x001B, 0x001A, 0x0019, 0x0018,
                            0x0017, 0x0016, 0x0015, 0x0014, 0x0013, 0x0012, 0x0011, 0x0010}},
        {0b00000000001, 11, {0x0028, 0x0027, 0x0026, 0x0025, 0x0024, 0x0023, 0x0022, 0x0021,
                             0x0020, 0x040E, 0x040D, 0x040C, 0x040B, 0x040A, 0x0409, 0x0408}},
        {0b000000000001, 12, {0x0412, 0x0411, 0x0410, 0x040F, 0x1803, 0x4002, 0x3C02, 0x3802,
                              0x3402, 0x3002, 0x2C02, 0x7C01, 0x7801, 0x7401, 0x7001, 0x6C01}},
    };
    return all;
}

inline void putCoefficient(BitWriter &out, int run, int level) {
    const auto wanted = static_cast<p_half>(run << 10 | std::abs(level));
    for (const Code &code : codes())
        for (std::size_t i = 0; std::abs(level) < 0x200 && i < code.meanings.size(); ++i)
            if (code.meanings[i] == wanted) {
                out.put(code.bits, code.length);
                out.put(static_cast<p_word>(i), static_cast<unsigned>(std::bit_width(code.meanings.size()) - 1));
                out.put(level < 0 ? 1 : 0, 1);
                return;
            }
    out.put(0b000001, 6);
    out.put(static_cast<p_word>(run) << 10 | (static_cast<p_word>(level) & 0x3FF), 16);
}

using Samples = std::array<float, 64>; ///< -128 to 127

/// One block, as the console's own libraries expect it. Counts the halfwords that come
/// out of decompressing it.
inline void putBlock(BitWriter &out, const Samples &samples, int quantisation, std::size_t &halfwords) {
    // MPEG-1's, but for the first one: what the libraries load.
    static constexpr std::array<int, 64> kTable = {
        2,  16, 19, 22, 26, 27, 29, 34, 16, 16, 22, 24, 27, 29, 34, 37, 19, 22, 26, 27, 29, 34,
        34, 38, 22, 22, 26, 27, 29, 34, 37, 40, 22, 26, 27, 29, 32, 35, 40, 48, 26, 27, 29, 32,
        35, 40, 48, 58, 26, 27, 29, 34, 38, 46, 56, 69, 27, 29, 35, 38, 46, 56, 69, 83};
    static const auto kCosine = [] {
        std::array<std::array<float, 8>, 8> table{};
        for (std::size_t u = 0; u < 8; ++u)
            for (std::size_t x = 0; x < 8; ++x)
                table[u][x] = static_cast<float>((u == 0 ? std::sqrt(0.125) : 0.5) *
                                                 std::cos((2 * static_cast<double>(x) + 1) * static_cast<double>(u) * std::numbers::pi / 16));
        return table;
    }();
    static const auto kZigZag = [] {
        std::array<std::size_t, 64> order{};
        std::size_t                 at = 0;
        for (int sum = 0; sum < 15; ++sum)
            for (int i = 0; i <= sum; ++i) {
                const int y = sum % 2 == 0 ? sum - i : i, x = sum - y;
                if (x < 8 && y < 8)
                    order[at++] = static_cast<std::size_t>(y * 8 + x);
            }
        return order;
    }();
    Samples half{}, frequency{};
    for (std::size_t y = 0; y < 8; ++y)
        for (std::size_t u = 0; u < 8; ++u)
            for (std::size_t x = 0; x < 8; ++x)
                half[y * 8 + u] += samples[y * 8 + x] * kCosine[u][x];
    for (std::size_t v = 0; v < 8; ++v)
        for (std::size_t u = 0; u < 8; ++u)
            for (std::size_t y = 0; y < 8; ++y)
                frequency[v * 8 + u] += half[y * 8 + u] * kCosine[v][y];

    const auto limited = [](float value) { return std::clamp(static_cast<int>(std::lround(value)), -510, 510); };
    out.put(static_cast<p_word>(limited(frequency[0] / 2)) & 0x3FF, 10);
    halfwords += 2;
    int run = 0;
    for (std::size_t i = 1; i < 64; ++i) {
        const std::size_t place = kZigZag[i];
        const int         level = limited(frequency[place] * 8 / static_cast<float>(kTable[place] * quantisation));
        if (level == 0) {
            ++run;
            continue;
        }
        putCoefficient(out, run, level);
        ++halfwords;
        run = 0;
    }
    out.put(0b10, 2);
}

/// A picture in BS format, version 2.
inline std::vector<p_byte> compress(int frame, int quantisation) {
    BitWriter   out;
    std::size_t halfwords = 0;
    for (int left = 0; left < kWidth; left += 16) // down the columns
        for (int top = 0; top < kHeight; top += 16) {
            std::array<Samples, 6> blocks{}; // Cr, Cb, Y1 to Y4
            for (int y = 0; y < 16; ++y)
                for (int x = 0; x < 16; ++x) {
                    const Colour colour = pixelAt(frame, left + x, top + y);
                    const float  light  = 0.299f * colour.r + 0.587f * colour.g + 0.114f * colour.b;
                    const auto   coarse = static_cast<std::size_t>(y / 2 * 8 + x / 2);
                    blocks[0][coarse] += (colour.r - light) / 1.402f / 4;
                    blocks[1][coarse] += (colour.b - light) / 1.772f / 4;
                    blocks[static_cast<std::size_t>(2 + y / 8 * 2 + x / 8)][static_cast<std::size_t>(y % 8 * 8 + x % 8)] = light - 128;
                }
            for (const Samples &block : blocks)
                putBlock(out, block, quantisation, halfwords);
        }
    out.put(0b0111111111, 10); // the end of the picture
    const auto          words = static_cast<p_word>((halfwords / 2 + 1 + 31) / 32 * 32);
    std::vector<p_byte> all   = {static_cast<p_byte>(words), static_cast<p_byte>(words >> 8), 0x00, 0x38,
                                 static_cast<p_byte>(quantisation), 0, 2, 0};
    all.insert(all.end(), out.bytes.begin(), out.bytes.end());
    all.resize((all.size() + 3) & ~std::size_t{3});
    return all;
}

/// The best quality that fits into a frame's sectors.
inline std::vector<p_byte> picture(int frame) {
    for (int quantisation = 1;; ++quantisation)
        if (auto bytes = compress(frame, quantisation); bytes.size() <= kPayload * (kGroup - 1))
            return bytes;
}

inline double soundAt(int sample, bool right) {
    // A note a quarter of a second, an octave higher on the right, dying away.
    static constexpr std::array<double, 8> kNotes = {262, 330, 392, 523, 392, 330, 294, 247};
    const double time  = sample / 37800.0;
    const double since = std::fmod(time, 0.25);
    const double pitch = kNotes[static_cast<std::size_t>(time * 4) % kNotes.size()] * (right ? 2 : 1);
    return 9000 * std::exp(-since * 9) * std::sin(2 * std::numbers::pi * pitch * time);
}

/// Stereo at 37800 Hz in 4 bits, with the first filter only, which leaves nothing to round.
inline TestDisc::Sector soundSector(int number, int index, bool last) {
    TestDisc::Sector sector = TestDisc::blank(number, {1, 0, static_cast<p_byte>(last ? 0xE4 : 0x64), 0x01});
    int              sample = index * 18 * 4 * 28;
    for (std::size_t portion = 0; portion < 18; ++portion, sample += 4 * 28) {
        p_byte *const at = &sector[24 + 128 * portion];
        for (std::size_t unit = 0; unit < 8; ++unit) {
            std::array<int, 28> values{};
            int                 most = 0;
            for (int i = 0; i < 28; ++i) {
                values[static_cast<std::size_t>(i)] =
                    static_cast<int>(soundAt(sample + static_cast<int>(unit / 2) * 28 + i, unit % 2 != 0));
                most = std::max(most, std::abs(values[static_cast<std::size_t>(i)]));
            }
            int shift = 0; // a step is 4096 >> shift
            while (shift < 12 && most <= 7 * (4096 >> (shift + 1)))
                ++shift;
            at[(unit & 4) * 2 + (unit & 3)] = at[(unit & 4) * 2 + (unit & 3) + 4] = static_cast<p_byte>(shift);
            for (std::size_t i = 0; i < 28; ++i) {
                const long level = std::clamp(std::lround(values[i] / static_cast<double>(4096 >> shift)), -8L, 7L);
                at[16 + 4 * i + unit / 2] |= static_cast<p_byte>((level & 0xF) << (unit % 2 * 4));
            }
        }
    }
    return sector;
}

/// All of it, as sectors that start at @p first on a disc.
inline std::vector<TestDisc::Sector> make(int first = 0) {
    std::vector<TestDisc::Sector> sectors;
    for (int frame = 0; frame < kFrames; ++frame) {
        std::vector<p_byte> bytes = picture(frame);
        const auto          size  = static_cast<p_word>(bytes.size());
        bytes.resize(kPayload * (kGroup - 1));
        for (int part = 0; part < kGroup - 1; ++part) {
            TestDisc::Sector sector = TestDisc::blank(first + static_cast<int>(sectors.size()), {1, 0, 0x48, 0});
            const auto       put    = [&sector](std::size_t at, p_word value, std::size_t count) {
                for (std::size_t i = 0; i < count; ++i)
                    sector[24 + at + i] = static_cast<p_byte>(value >> (8 * i));
            };
            put(0x00, 0x80010160, 4);
            put(0x04, static_cast<p_word>(part), 2);
            put(0x06, kGroup - 1, 2);
            put(0x08, static_cast<p_word>(frame) + 1, 4);
            put(0x0C, size, 4);
            put(0x10, kWidth, 2);
            put(0x12, kHeight, 2);
            std::copy_n(bytes.begin(), 8, sector.begin() + 24 + 0x14);
            std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(kPayload) * part, kPayload, sector.begin() + 24 + 0x20);
            TestDisc::checksum(sector, 16, 2072);
            sectors.push_back(sector);
        }
        sectors.push_back(soundSector(first + static_cast<int>(sectors.size()), frame, frame + 1 == kFrames));
    }
    return sectors;
}

} // namespace TestVideo
