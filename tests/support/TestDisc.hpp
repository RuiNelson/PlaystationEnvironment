#pragma once

#include "system/cdrom/DiscImage.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <string_view>
#include <vector>

/**
 * A disc for tests, made up here and always the same, so that Beetle PSX and
 * this library can be given the same one (tools/beetle/record.py).
 *
 *   sector    0  "Licensed by" America, volume descriptors, directories
 *            24  SYSTEM.CNF
 *            25  NUMBERS.BIN, 5000 bytes
 *            28  DATA\INNER.DAT, 100 bytes
 *            40  SOUND.XA: 256 sectors, eight streams interleaved (XAStream)
 *           300  PSX.EXE, 300 sectors, whatever program is given
 *           750  track 2, sound: two seconds of index 0, three of index 1
 *          1125  track 3, sound: one second and two
 *          1350  end
 */
namespace TestDisc {

constexpr int kNumbers = 25, kInner = 28, kSound = 40, kSoundSectors = 256, kProgram = 300, kProgramSectors = 300;
constexpr int kTrack2 = 750, kTrack2Start = 900, kTrack3 = 1125, kTrack3Start = 1200, kEnd = 1350;

constexpr std::string_view kBoot = "BOOT = cdrom:\\PSX.EXE;1\r\nTCB = 4\r\nEVENT = 10\r\nSTACK = 801FFF00\r\n";

/// Bytes that look random but are the same every time.
class Noise {
    public:
    explicit Noise(p_word seed) : state_(seed * 2654435761u | 1) {
    }
    p_word word() {
        state_ ^= state_ << 13;
        state_ ^= state_ >> 17;
        state_ ^= state_ << 5;
        return state_;
    }
    p_byte byte() {
        return static_cast<p_byte>(word() >> 13);
    }

    private:
    p_word state_;
};

inline p_byte numberAt(p_word offset) {
    return static_cast<p_byte>(offset * 7 + (offset >> 8));
}

/// The streams of SOUND.XA, file 1. The even channels use only the first filter,
/// which leaves nothing to round.
struct XAStream {
    p_byte channel, coding;
};
constexpr std::array<XAStream, 6> kStreams = {{{0, 0x01}, {1, 0x01}, {2, 0x00}, {3, 0x05}, {4, 0x04}, {5, 0x11}}};
/// Which stream each of eight sectors belongs to; -1 is data.
constexpr std::array<int, 8> kInterleave = {0, 1, 2, 5, 3, 4, -1, 5};
/// Streams that need fewer sectors than their place gives them: one in this many.
constexpr std::array<int, 6> kEvery = {1, 1, 2, 2, 4, 1};

using Sector = DiscImage::Sector;

inline void checksum(Sector &sector, std::size_t from, std::size_t to) {
    p_word sum = 0;
    for (std::size_t i = from; i < to; ++i) {
        sum ^= sector[i];
        for (int bit = 0; bit < 8; ++bit)
            sum = sum >> 1 ^ ((sum & 1) != 0 ? 0xD8018001u : 0u);
    }
    for (std::size_t i = 0; i < 4; ++i)
        sector[to + i] = static_cast<p_byte>(sum >> (8 * i));
}

inline Sector blank(int number, std::array<p_byte, 4> subheader) {
    Sector sector{};
    std::fill(sector.begin() + 1, sector.begin() + 11, p_byte{0xFF});
    const DiscTime time = DiscImage::timeOf(number);
    sector[12]          = time.minute;
    sector[13]          = time.second;
    sector[14]          = time.sector;
    sector[15]          = 2;
    std::ranges::copy(subheader, sector.begin() + 16);
    std::ranges::copy(subheader, sector.begin() + 20);
    return sector;
}

inline Sector xaSector(int number) {
    const int index  = number - kSound;
    const int group  = index / 8;
    const int stream = kInterleave[static_cast<std::size_t>(index % 8)];
    if (stream < 0) {
        Sector sector = blank(number, {1, 6, 0x48, 0});
        for (std::size_t i = 0; i < 2048; ++i)
            sector[24 + i] = static_cast<p_byte>(i + static_cast<std::size_t>(group));
        checksum(sector, 16, 2072);
        return sector;
    }
    if (group % kEvery[static_cast<std::size_t>(stream)] != 0)
        return blank(number, {1, 0xFF, 0x64, 0x01}); // unused, as some games mark it
    const XAStream &about  = kStreams[static_cast<std::size_t>(stream)];
    const auto      last   = static_cast<p_byte>(index + 8 >= kSoundSectors ? 0x80 : 0);
    Sector          sector = blank(number, {1, about.channel, static_cast<p_byte>(0x64 | last), about.coding});
    Noise           noise(static_cast<p_word>(number));
    for (std::size_t portion = 0; portion < 18; ++portion) {
        p_byte *const at = &sector[24 + 128 * portion];
        for (std::size_t i = 0; i < 8; ++i) {
            const auto filter = about.channel % 2 == 0 ? 0 : noise.word() % 4;
            const auto shift  = (about.coding & 0x10) != 0 ? noise.word() % 9 : 2 + noise.word() % 11;
            const auto header = static_cast<p_byte>(filter << 4 | shift);
            at[(i & 4) * 2 + (i & 3)] = at[(i & 4) * 2 + (i & 3) + 4] = header;
        }
        for (std::size_t i = 16; i < 128; ++i)
            at[i] = noise.byte();
    }
    return sector;
}

inline Sector audioSector(int number) {
    Sector sector{};
    if (number < kTrack2Start || (number >= kTrack3 && number < kTrack3Start))
        return sector;
    Noise noise(static_cast<p_word>(number));
    for (p_byte &byte : sector)
        byte = noise.byte();
    return sector;
}

/// A folder of its own for each test, which has to remove it.
inline std::filesystem::path temporaryFolder() {
    std::random_device random;
    return std::filesystem::temp_directory_path() / ("pse-test-" + std::to_string(random()) + std::to_string(random()));
}

/// Writes NAME.cue and NAME.bin to @p folder and gives the first one's path.
inline std::string make(const std::filesystem::path &folder, const std::string &name = "test",
                        const std::vector<p_byte> &program = {}) {
    std::vector<std::vector<p_byte>> data(kTrack2, std::vector<p_byte>(2048));
    const auto                       put = [&data](int sector, std::size_t at, std::string_view text) {
        std::ranges::copy(text, data[static_cast<std::size_t>(sector)].begin() + static_cast<std::ptrdiff_t>(at));
    };
    const auto both32 = [&data](int sector, std::size_t at, p_word value) {
        for (std::size_t i = 0; i < 4; ++i)
            data[static_cast<std::size_t>(sector)][at + i] = data[static_cast<std::size_t>(sector)][at + 7 - i] =
                static_cast<p_byte>(value >> (8 * i));
    };
    const auto record = [&](int sector, std::size_t at, std::string_view file, int start, p_word size, bool directory) {
        // After the name come the attributes that CD-XA discs have, but for the root.
        auto             &to     = data[static_cast<std::size_t>(sector)];
        const std::size_t extra  = (33 + file.size() + 1) & ~std::size_t{1};
        const std::size_t length = sector == 16 ? extra : extra + 14;
        const bool        sound  = file.starts_with("SOUND");
        to[at]                   = static_cast<p_byte>(length);
        if (sector != 16) {
            to[at + extra + 4] = directory ? 0x8D : sound ? 0x3D : 0x0D;
            to[at + extra + 5] = 0x55;
            put(sector, at + extra + 6, "XA");
            to[at + extra + 8] = sound ? 1 : 0;
        }
        both32(sector, at + 2, static_cast<p_word>(start));
        both32(sector, at + 10, size);
        to[at + 25] = directory ? 2 : 0;
        to[at + 28] = to[at + 31] = 1;
        to[at + 32]               = static_cast<p_byte>(file.size());
        put(sector, at + 33, file);
        return at + length;
    };
    using namespace std::string_view_literals;
    put(4, 0, "          Licensed  by          Sony Computer Entertainment Amer  ica ");
    data[16][0] = 1;
    put(16, 1, "CD001\1");
    put(16, 8, "PLAYSTATION                     TESTDISC                        ");
    both32(16, 0x50, kTrack2);
    data[16][0x78] = data[16][0x7B] = data[16][0x7C] = data[16][0x7F] = 1;
    data[16][0x81] = data[16][0x82] = 8;
    both32(16, 0x84, 24);
    data[16][0x8C] = 18;
    data[16][0x90] = 19;
    data[16][0x97] = 20;
    data[16][0x9B] = 21;
    record(16, 0x9C, "\0"sv, 22, 2048, true);
    put(16, 0x400, "CD-XA001");
    data[17][0] = 0xFF;
    put(17, 1, "CD001\1");
    for (const int table : {18, 19, 20, 21}) {
        auto             &to  = data[static_cast<std::size_t>(table)];
        const std::size_t low = table < 20 ? 0 : 3, half = table < 20 ? 0 : 1;
        to[0]         = 1;
        to[2 + low]   = 22;
        to[6 + half]  = 1;
        to[10]        = 4;
        to[12 + low]  = 23;
        to[16 + half] = 1;
        put(table, 18, "DATA");
    }
    std::size_t at = record(22, 0, "\0"sv, 22, 2048, true);
    at             = record(22, at, "\1"sv, 22, 2048, true);
    at             = record(22, at, "DATA", 23, 2048, true);
    at             = record(22, at, "NUMBERS.BIN;1", kNumbers, 5000, false);
    at             = record(22, at, "PSX.EXE;1", kProgram, kProgramSectors * 2048, false);
    at             = record(22, at, "SOUND.XA;1", kSound, kSoundSectors * 2048, false);
    record(22, at, "SYSTEM.CNF;1", 24, static_cast<p_word>(kBoot.size()), false);
    at = record(23, 0, "\0"sv, 23, 2048, true);
    at = record(23, at, "\1"sv, 22, 2048, true);
    record(23, at, "INNER.DAT;1", kInner, 100, false);
    put(24, 0, kBoot);
    for (p_word i = 0; i < 5000; ++i)
        data[static_cast<std::size_t>(kNumbers) + i / 2048][i % 2048] = numberAt(i);
    for (p_word i = 0; i < 100; ++i)
        data[kInner][i] = static_cast<p_byte>(0xA0 ^ i);
    for (std::size_t i = 0; i < program.size() && i < kProgramSectors * 2048; ++i)
        data[static_cast<std::size_t>(kProgram) + i / 2048][i % 2048] = program[i];

    std::filesystem::create_directories(folder);
    std::ofstream bin(folder / (name + ".bin"), std::ios::binary);
    for (int number = 0; number < kEnd; ++number) {
        Sector sector;
        if (number >= kTrack2) {
            sector = audioSector(number);
        } else if (number >= kSound && number < kSound + kSoundSectors) {
            sector = xaSector(number);
        } else {
            sector = blank(number, {0, 0, 0x08, 0});
            std::ranges::copy(data[static_cast<std::size_t>(number)], sector.begin() + 24);
            checksum(sector, 16, 2072);
        }
        bin.write(reinterpret_cast<const char *>(sector.data()), sector.size());
    }
    const auto    cuePath = folder / (name + ".cue");
    std::ofstream cue(cuePath);
    cue << "FILE \"" << name << ".bin\" BINARY\n"
        << "  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n"
        << "  TRACK 02 AUDIO\n    INDEX 00 00:10:00\n    INDEX 01 00:12:00\n"
        << "  TRACK 03 AUDIO\n    INDEX 00 00:15:00\n    INDEX 01 00:16:00\n";
    return cuePath.string();
}

} // namespace TestDisc
