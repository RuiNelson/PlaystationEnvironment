// Puts the game's disc together: every file of a folder, and the program for the console.
//
//   lost_island_make_disc ASSETS OUTPUT_FOLDER [--program FILE.bin]
//   lost_island_make_disc --listen FOLDER
//
// The program is the game as machine code for the console, for address 80010000h; the disc then
// starts by itself. --listen only writes the sounds to a folder, as WAV files.

#include "make_sounds.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace {

using Byte   = std::uint8_t;
using Bytes  = std::vector<Byte>;
using Sector = std::array<Byte, 2352>;

// ── Sectors ─────────────────────────────────────────────────────────────────

Byte decimal(int value) { return static_cast<Byte>(value / 10 * 16 + value % 10); }

void checksum(Sector &sector, std::size_t from, std::size_t to) {
    std::uint32_t sum = 0;
    for (std::size_t i = from; i < to; ++i) {
        sum ^= sector[i];
        for (int bit = 0; bit < 8; ++bit)
            sum = sum >> 1 ^ ((sum & 1) != 0 ? 0xD8018001u : 0u);
    }
    for (std::size_t i = 0; i < 4; ++i)
        sector[to + i] = static_cast<Byte>(sum >> (8 * i));
}

/// The codes by which a drive repairs what it cannot read: ECMA-130's, over bytes as a field of 256
/// numbers. Each of `lines` ways through the data gets two bytes, one `lines` after the other.
void repairCodes(Sector &sector, std::size_t lines, std::size_t length, std::size_t apart, std::size_t step, std::size_t to) {
    static const auto kPowers = [] { // of 2
        std::array<Byte, 510> powers{};
        for (unsigned i = 0, value = 1; i < 510; ++i, value = value << 1 ^ (value >= 128 ? 0x11Du : 0u))
            powers[i] = static_cast<Byte>(value);
        return powers;
    }();
    static const auto kLogarithms = [] {
        std::array<std::size_t, 256> logarithms{};
        for (std::size_t i = 0; i < 255; ++i)
            logarithms[kPowers[i]] = i;
        return logarithms;
    }();
    const auto times = [](Byte value, std::size_t power) { return value == 0 ? Byte{0} : kPowers[kLogarithms[value] + power]; };
    for (std::size_t line = 0; line < lines; ++line) {
        // With the two bytes p and q at its end, the line's sum is 0, and so is the sum with the
        // last byte taken once, the one before it twice, the next four times and so on.
        Byte sum = 0, weighted = 0;
        for (std::size_t i = 0; i < length; ++i) {
            const Byte value = sector[12 + (line / 2 * apart + line % 2 + i * step) % (lines * length)];
            sum ^= value;
            weighted ^= times(value, length + 1 - i);
        }
        const Byte p              = times(sum ^ weighted, 255 - kLogarithms[3]);
        sector[to + line]         = p;
        sector[to + line + lines] = sum ^ p;
    }
}
void addRepairCodes(Sector &sector) {
    // The sector's place on the disc does not count in mode 2.
    std::array<Byte, 4> place;
    std::copy_n(sector.begin() + 12, 4, place.begin());
    std::fill_n(sector.begin() + 12, 4, Byte{0});
    repairCodes(sector, 86, 24, 2, 86, 2076);
    repairCodes(sector, 52, 43, 86, 88, 2248);
    std::ranges::copy(place, sector.begin() + 12);
}

/// Mode 2; its place on the disc is filled in later.
Sector makeSector(std::array<Byte, 4> kind) {
    Sector sector{};
    std::fill(sector.begin() + 1, sector.begin() + 11, Byte{0xFF});
    sector[15] = 2;
    std::ranges::copy(kind, sector.begin() + 16);
    std::ranges::copy(kind, sector.begin() + 20);
    return sector;
}
Sector dataSector(const Byte *data, std::size_t size, std::array<Byte, 4> kind = {0, 0, 0x08, 0}) {
    Sector sector = makeSector(kind);
    std::copy_n(data, std::min<std::size_t>(size, 2048), sector.begin() + 24);
    checksum(sector, 16, 2072);
    addRepairCodes(sector);
    return sector;
}
void put(Bytes &to, std::size_t at, std::uint32_t value, std::size_t count = 4) {
    for (std::size_t i = 0; i < count; ++i)
        to[at + i] = static_cast<Byte>(value >> (8 * i));
}

// ── Files ──────────────────────────────────────────────────────────────────

struct File {
    std::string         name;
    std::size_t         size = 0; ///< in bytes
    std::vector<Sector> sectors;
};

File plain(std::string name, const Bytes &data) {
    File file{std::move(name), data.size(), {}};
    for (std::size_t at = 0; at < data.size(); at += 2048)
        file.sectors.push_back(dataSector(&data[at], data.size() - at));
    return file;
}

bool writeDisc(const std::filesystem::path &folder, std::vector<File> &files) {
    std::ranges::sort(files, {}, &File::name);
    std::vector<Sector> disc(24, dataSector(nullptr, 0));
    std::vector<Bytes>  tables(24, Bytes(2048));
    std::size_t         next = 24;
    std::size_t         at   = 0;
    const auto          both = [&](Bytes &to, std::size_t where, std::uint32_t value) {
        for (std::size_t i = 0; i < 4; ++i)
            to[where + i] = to[where + 7 - i] = static_cast<Byte>(value >> (8 * i));
    };
    const auto record = [&](Bytes &to, std::size_t where, std::string_view name, std::size_t start, std::size_t size, bool directory, bool plainRoot) {
        const std::size_t extra = (33 + name.size() + 1) & ~std::size_t{1}, length = plainRoot ? extra : extra + 14;
        to[where] = static_cast<Byte>(length);
        both(to, where + 2, static_cast<std::uint32_t>(start));
        both(to, where + 10, static_cast<std::uint32_t>(size));
        to[where + 18] = 126, to[where + 19] = 12, to[where + 20] = 31;
        to[where + 25] = directory ? 2 : 0;
        to[where + 28] = to[where + 31] = 1;
        to[where + 32]                  = static_cast<Byte>(name.size());
        std::ranges::copy(name, to.begin() + static_cast<long>(where) + 33);
        if (!plainRoot) {
            Byte *const more = &to[where + extra];
            more[4] = directory ? 0x8D : 0x0D, more[5] = 0x55, more[6] = 'X', more[7] = 'A';
        }
        return where + length;
    };
    using namespace std::string_view_literals;
    Bytes &root = tables[22];
    at          = record(root, 0, "\0"sv, 22, 2048, true, false);
    at          = record(root, at, "\1"sv, 22, 2048, true, false);
    for (const File &file : files) {
        at = record(root, at, file.name + ";1", next, file.size, false, false);
        next += file.sectors.size();
    }
    const std::size_t end = next + 150;
    Bytes            &volume = tables[16];
    volume[0]                = 1;
    std::fill(volume.begin() + 8, volume.begin() + 72, Byte{' '});
    for (const auto &[where, text] : {std::pair{std::size_t{1}, "CD001\1"sv}, {8, "PLAYSTATION"sv}, {40, "LOSTISLAND"sv}, {0x400, "CD-XA001"sv}})
        std::ranges::copy(text, volume.begin() + static_cast<long>(where));
    both(volume, 0x50, static_cast<std::uint32_t>(end));
    volume[0x78] = volume[0x7B] = volume[0x7C] = volume[0x7F] = 1;
    volume[0x81] = volume[0x82] = 8;
    both(volume, 0x84, 10);
    volume[0x8C] = 18, volume[0x90] = 19, volume[0x97] = 20, volume[0x9B] = 21;
    record(volume, 0x9C, "\0"sv, 22, 2048, true, true);
    volume[0x371] = 1;
    tables[17][0] = 0xFF;
    std::ranges::copy("CD001\1"sv, tables[17].begin() + 1);
    for (const std::size_t table : {18, 19, 20, 21}) {
        tables[table][0]                          = 1;
        tables[table][table < 20 ? 2 : 5]         = 22;
        tables[table][table < 20 ? 6 : 7]         = 1;
    }
    // The line by which a console tells its region.
    std::ranges::copy("          Licensed  by          Sony Computer Entertainment Amer  ica "sv, tables[4].begin());
    for (std::size_t i = 0; i < 24; ++i)
        disc[i] = dataSector(tables[i].data(), 2048);
    for (const File &file : files)
        disc.insert(disc.end(), file.sectors.begin(), file.sectors.end());
    disc.resize(end, dataSector(nullptr, 0));
    for (std::size_t i = 0; i < disc.size(); ++i) {
        const int time = static_cast<int>(i) + 150;
        disc[i][12] = decimal(time / 4500), disc[i][13] = decimal(time / 75 % 60), disc[i][14] = decimal(time % 75);
    }
    std::filesystem::create_directories(folder);
    std::ofstream bin(folder / "lost_island.bin", std::ios::binary);
    bin.write(reinterpret_cast<const char *>(disc.data()), static_cast<long>(disc.size() * sizeof(Sector)));
    std::ofstream cue(folder / "lost_island.cue");
    cue << "FILE \"lost_island.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n";
    bin.close();
    cue.close();
    return bin && cue;
}

/// The console's kind of program file.
Bytes makeProgram(Bytes code) {
    code.resize((code.size() + 2047) / 2048 * 2048);
    Bytes program(2048);
    std::ranges::copy(std::string_view("PS-X EXE"), program.begin());
    put(program, 0x10, 0x80010000);
    put(program, 0x18, 0x80010000);
    put(program, 0x1C, static_cast<std::uint32_t>(code.size()));
    put(program, 0x30, 0x801FFFF0);
    program.insert(program.end(), code.begin(), code.end());
    return program;
}

} // namespace

int main(int argc, char **argv) {
    if (argc == 3 && std::string_view(argv[1]) == "--listen") {
        std::filesystem::create_directories(argv[2]);
        return makeSounds(argv[2]).empty() ? 1 : 0;
    }
    if (argc != 3 && !(argc == 5 && std::string_view(argv[3]) == "--program")) {
        std::fprintf(stderr, "usage: %s ASSETS OUTPUT_FOLDER [--program FILE.bin]\n", argv[0]);
        return 2;
    }
    bool       right = true;
    const auto load  = [&](const std::filesystem::path &path) {
        std::ifstream in(path, std::ios::binary);
        Bytes         data(std::istreambuf_iterator<char>(in), {});
        if (data.empty()) {
            std::fprintf(stderr, "cannot read %s\n", path.string().c_str());
            right = false;
            data.resize(8);
        }
        return data;
    };
    std::vector<File> files;
    for (const auto &entry : std::filesystem::directory_iterator(argv[1])) {
        const std::string name = entry.path().filename().string();
        // The console's names: capital letters, 8 of them and 3 at most.
        if (entry.is_regular_file() && name.size() <= 12 && name[0] != '.' && std::ranges::none_of(name, [](char c) { return c >= 'a' && c <= 'z'; }))
            files.push_back(plain(name, load(entry.path())));
    }
    const Bytes sounds = makeSounds();
    if (sounds.empty())
        return 1;
    files.push_back(plain("SOUND.BIN", sounds));
    if (argc == 5) {
        files.push_back(plain("PSX.EXE", makeProgram(load(argv[4]))));
        constexpr std::string_view kBoot = "BOOT = cdrom:\\PSX.EXE;1\r\nTCB = 4\r\nEVENT = 10\r\nSTACK = 801FFF00\r\n";
        files.push_back(plain("SYSTEM.CNF", Bytes(kBoot.begin(), kBoot.end())));
    }
    if (!right || !writeDisc(argv[2], files)) {
        std::fprintf(stderr, "no disc made\n");
        return 1;
    }
}
