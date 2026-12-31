#include "film.hpp"

#include "disc.hpp"
#include "maths.hpp"
#include "ports.hpp"
#include "system.hpp"

namespace film {

namespace {

constexpr u32 kFilmBlocks = 20 * 15 * 6;
constexpr u16 kEnd = 0xFE00;

/// Unpacks "BS" pictures into what the MDEC takes.
class Unpacker {
    public:
    void begin(const u8 *picture) {
        const u16 *const head = reinterpret_cast<const u16 *>(picture);
        quality_              = static_cast<u32>(head[2]) << 10;
        next_                 = head + 4;
        bits_                 = static_cast<u32>(next_[0]) << 16 | next_[1];
        next_ += 2;
        left_ = 32;
    }
    u16 *unpack(u16 *to, u32 blocks);

    private:
    u32        quality_ = 0;
    const u16 *next_    = nullptr;
    u32        bits_    = 0;
    s32        left_    = 0; ///< bits that count, from the top; more than 16
};

struct State {
    u32 *longCodes, *shortCodes; ///< length << 16 | what it means
    u16 *codes;
    u32 *pixels;
} state;

// The code words: after a prefix, some bits choose the meaning, and the last is the sign.
struct Prefix {
    u8  bits, length, choices;
    u16 meanings[16];
};
constexpr Prefix kPrefixes[] = {
    {3, 2, 1, {0x0001}},
    {3, 3, 1, {0x0401}},
    {2, 3, 2, {0x0002, 0x0801}},
    {3, 4, 2, {0x1001, 0x0C01}},
    {5, 5, 1, {0x0003}},
    {4, 5, 8, {0x3401, 0x0006, 0x3001, 0x2C01, 0x0C02, 0x0403, 0x0005, 0x2801}},
    {1, 4, 4, {0x1C01, 0x1801, 0x0402, 0x1401}},
    {1, 5, 4, {0x0802, 0x2401, 0x0004, 0x2001}},
    {1, 7, 8, {0x4001, 0x1402, 0x0007, 0x0803, 0x0404, 0x3C01, 0x3801, 0x1002}},
    {1, 8, 16, {0x000B, 0x2002, 0x1003, 0x000A, 0x0804, 0x1C02, 0x5401, 0x5001, 0x0009, 0x4C01, 0x4801, 0x0405, 0x0C03, 0x0008, 0x1802, 0x4401}},
    {1, 9, 16, {0x2802, 0x2402, 0x1403, 0x0C04, 0x0805, 0x0407, 0x0406, 0x000F, 0x000E, 0x000D, 0x000C, 0x6801, 0x6401, 0x6001, 0x5C01, 0x5801}},
    {1, 10, 16, {0x001F, 0x001E, 0x001D, 0x001C, 0x001B, 0x001A, 0x0019, 0x0018, 0x0017, 0x0016, 0x0015, 0x0014, 0x0013, 0x0012, 0x0011, 0x0010}},
    {1, 11, 16, {0x0028, 0x0027, 0x0026, 0x0025, 0x0024, 0x0023, 0x0022, 0x0021, 0x0020, 0x040E, 0x040D, 0x040C, 0x040B, 0x040A, 0x0409, 0x0408}},
    {1, 12, 16, {0x0412, 0x0411, 0x0410, 0x040F, 0x1803, 0x4002, 0x3C02, 0x3802, 0x3402, 0x3002, 0x2C02, 0x7C01, 0x7801, 0x7401, 0x7001, 0x6C01}},
};
constexpr u32 kEscape = 6u << 16;

void makeTables() {
    // Words that do not begin with eight zeros are told apart by 13 bits, the others by the 9 after those.
    const auto put = [](u32 bits, u32 length, u32 meaning) {
        const u32 word = bits << (17 - length); // 17 bits, from the top
        if (word >> 9 != 0)
            for (u32 i = 0; i < 1u << (length < 13 ? 13 - length : 0); ++i)
                state.longCodes[(word >> 4) + i] = length << 16 | meaning;
        else
            for (u32 i = 0; i < 1u << (17 - length); ++i)
                state.shortCodes[(word & 0x1FF) + i] = length << 16 | meaning;
    };
    for (const Prefix &prefix : kPrefixes) {
        u32 extra = 0;
        while (1u << extra != prefix.choices)
            ++extra;
        for (u32 i = 0; i < prefix.choices; ++i) {
            const u32 word = (static_cast<u32>(prefix.bits) << extra | i) << 1, meaning = prefix.meanings[i];
            put(word, prefix.length + extra + 1, meaning);
            put(word | 1, prefix.length + extra + 1, (meaning & 0xFC00) | (-meaning & 0x3FF));
        }
    }
    put(2, 2, kEnd);
    for (u32 i = 0; i < 1u << 7; ++i)
        state.longCodes[(1u << 7) + i] = kEscape;
}

u16 *Unpacker::unpack(u16 *to, u32 blocks) {
    const u32 *const longCodes  = state.longCodes;
    const u32 *const shortCodes = state.shortCodes;
    u32              bits       = bits_;
    s32              left       = left_;
    const u16       *next       = next_;
    const auto       drop       = [&](u32 count) {
        bits <<= count;
        left -= static_cast<s32>(count);
        if (left <= 16) {
            bits |= static_cast<u32>(*next++) << (16 - left);
            left += 16;
        }
    };
    for (; blocks != 0; --blocks) {
        *to++ = static_cast<u16>(quality_ | bits >> 22);
        drop(10);
        for (;;) {
            const u32 code = bits >> 24 != 0 ? longCodes[bits >> 19] : shortCodes[bits >> 15 & 0x1FF];
            if (code == 0) // no such word: a sector was lost. The picture will show it.
                return to;
            drop(code >> 16);
            if (code == kEscape) {
                *to++ = static_cast<u16>(bits >> 16);
                drop(16);
                continue;
            }
            *to++ = static_cast<u16>(code);
            if ((code & 0xFFFF) == kEnd)
                break;
        }
    }
    bits_ = bits;
    left_ = left;
    next_ = next;
    return to;
}

/// Sends what has been unpacked to the MDEC, which begins at once.
void decode(u16 *end, u32 command) {
    while ((end - state.codes) % 64 != 0)
        *end++ = kEnd;
    const u32 words = static_cast<u32>(end - state.codes) / 2;
    hw::flush(state.codes, words * 4);
    hw::write32(hw::kMDEC0, command | words);
    hw::startDMA(0, hw::address(state.codes), (words / 32) << 16 | 32, 0x01000201);
}
void receive(u32 *to, u32 words) { hw::startDMA(1, hw::address(to), (words / 32) << 16 | 32, 0x01000200); }

// What Sony's libraries load: MPEG's table but for its first number, and the cosines.
constexpr u8 kQuantisation[64] = {2,  16, 16, 19, 16, 19, 22, 22, 22, 22, 22, 22, 26, 24, 26, 27, 27, 27, 26, 26, 26, 26,
                                  27, 27, 27, 29, 29, 29, 34, 34, 34, 29, 29, 29, 27, 27, 29, 29, 32, 32, 34, 34, 37, 38,
                                  37, 35, 35, 34, 35, 38, 38, 40, 40, 40, 48, 48, 46, 46, 56, 56, 58, 69, 69, 83};
struct Cosines {
    s16 values[64];
    consteval Cosines() : values() {
        for (int u = 0; u < 8; ++u)
            for (int x = 0; x < 8; ++x) {
                double angle = ((2 * x + 1) * u % 32) * 3.14159265358979323846 / 16 + 3.14159265358979323846 / 2;
                while (angle > 3.14159265358979323846)
                    angle -= 2 * 3.14159265358979323846;
                const double value = ::detail::sine(angle) * 32768 * (u == 0 ? 0.70710678118654752 : 1);
                const int    whole = static_cast<int>(value);
                values[u * 8 + x]  = static_cast<s16>(value < whole ? whole - 1 : whole);
            }
    }
};
constexpr Cosines kCosines;

} // namespace

void start() {
    state            = {};
    state.longCodes  = hw::allocate<u32>(8192);
    state.shortCodes = hw::allocate<u32>(512);
    makeTables();
    hw::write32(hw::kMDEC1, 0x80000000);
    hw::write32(hw::kMDEC1, 0x60000000);
    const auto byte = [](u32 i) { return static_cast<u32>(kQuantisation[i & 63]); };
    hw::write32(hw::kMDEC0, 0x40000001);
    for (u32 i = 0; i < 128; i += 4)
        hw::write32(hw::kMDEC0, byte(i) | byte(i + 1) << 8 | byte(i + 2) << 16 | byte(i + 3) << 24);
    hw::write32(hw::kMDEC0, 0x60000000);
    for (u32 i = 0; i < 64; i += 2)
        hw::write32(hw::kMDEC0, static_cast<u16>(kCosines.values[i]) | static_cast<u32>(static_cast<u16>(kCosines.values[i + 1])) << 16);
}

void playOpening() {
    const u32 mark = hw::allocated();
    state.codes    = hw::allocate<u16>(80 * 1024);
    state.pixels   = hw::allocate<u32>(2 * 24 * 240 / 2);
    if (!disc::beginFilm("OPENING.STR")) {
        hw::release(mark);
        return;
    }
    constexpr u32 kStrip = 24 * 240 / 2;
    u32           began = 0, y = 0;
    for (;;) {
        u32       number  = 0;
        const u8 *picture = disc::picture(&number);
        if ((ports::read().pressed & (ports::kStart | ports::kCross)) != 0 || (!picture && disc::ended()))
            break;
        if (!picture) {
            hw::breathe();
            continue;
        }
        Unpacker unpacker;
        unpacker.begin(picture);
        u16 *at = state.codes;
        for (u32 column = 0; column < 20; ++column) {
            at = unpacker.unpack(at, kFilmBlocks / 20);
            hw::breathe();
        }
        disc::nextPicture();
        y = 240 - y;
        decode(at, 0x30000000);
        receive(state.pixels, kStrip);
        for (u32 column = 0; column < 20; ++column) {
            // One strip on its way to VRAM while the next is made.
            hw::waitDMA(1);
            u32 *const strip = state.pixels + (column & 1) * kStrip;
            hw::refresh(strip, kStrip * 4);
            if (column + 1 < 20)
                receive(state.pixels + (~column & 1) * kStrip, kStrip);
            hw::flush(strip, kStrip * 4);
            video::upload(strip, column * 24, y, 24, 240);
        }
        // 18.75 a second, which is 3.2 fields
        if (began == 0)
            began = video::field() + 3 - (number - 1) * 16 / 5;
        while (static_cast<s32>(began + (number - 1) * 16 / 5 - video::field()) > 0)
            hw::sleep();
        video::showFilm(y);
    }
    disc::stop();
    video::showNothing();
    hw::release(mark);
}

} // namespace film
