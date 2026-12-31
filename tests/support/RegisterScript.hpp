#pragma once

#include "support/HeadlessConsole.hpp"
#include "system/gte/GTE.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

inline p_word crc32Of(const std::vector<p_half> &pixels) {
    p_word crc = ~p_word{0};
    for (const p_half pixel : pixels) {
        for (const p_word byte : {pixel & 0xFFu, p_word{pixel} >> 8}) {
            crc ^= byte;
            for (int bit = 0; bit < 8; ++bit)
                crc = crc >> 1 ^ ((crc & 1) != 0 ? 0xEDB88320u : 0u);
        }
    }
    return ~crc;
}

/// The colours record.py --dump uses, so that the two can be compared.
inline void writePPM(const std::string &path, p_word width, const std::vector<p_half> &pixels) {
    std::ofstream out(path, std::ios::binary);
    out << "P6 " << width << ' ' << pixels.size() / width << " 255\n";
    for (const p_half pixel : pixels)
        for (const int channel : {(pixel & 31) * 8 + (pixel >> 15), (pixel >> 5 & 31) * 8, (pixel >> 10 & 31) * 8})
            out.put(static_cast<char>(channel));
}

/// The register states tools/beetle/player/player.c makes up for a GTE command,
/// and its hash of the results. What came out is appended to @p all if given.
inline p_word hashOfGTE(p_word command, p_word seed, p_word count, std::vector<p_word> *all = nullptr) {
    p_word     state = 0;
    const auto next  = [&state] {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    };
    const auto value = [&next]() -> p_word {
        static constexpr p_word kExtremes[8] = {0,          0xFFFFFFFF, 0x7FFFFFFF, 0x80000000,
                                                0x7FFF7FFF, 0x80008000, 0x00010001, 0x10001000};
        const p_word            random       = next();
        switch (next() >> 29) {
            case 0:
            case 1:  return random;
            case 2:
            case 3:  return static_cast<p_word>(static_cast<std::int32_t>(random) >> 19);
            case 4:  return static_cast<p_word>(static_cast<std::int32_t>(random) >> 12);
            case 5:  return random & 0x03FF03FF;
            case 6:  return random & 0x1FFF1FFF;
            default: return kExtremes[random >> 29];
        }
    };
    GTE    gte;
    p_word hash = 2166136261u;
    for (; count != 0; --count, ++seed) {
        state = seed * 2654435761u | 1;
        p_word from[64];
        for (p_word &word : from)
            word = value();
        for (unsigned i = 0; i < 32; ++i)
            gte.writeControl(i, from[32 + i]);
        for (unsigned i = 0; i < 32; ++i)
            gte.writeData(i, from[i]);
        if (command != 0)
            gte.execute(command);
        for (unsigned i = 0; i < 64; ++i) {
            const p_word result = i < 32 ? gte.readData(i) : gte.readControl(i - 32);
            hash                = (hash ^ result) * 16777619u;
            if (all)
                all->push_back(result);
        }
    }
    return hash;
}

/**
 * Replays a register script (tools/beetle/record.py describes the format) and
 * compares every read with what Beetle PSX gave. Returns how many differ. With
 * IMAGE_DUMP_DIR set in the environment, images are written there.
 */
inline int replayRegisterScript(PlaystationEnvironment &console, const std::string &path) {
    // About what the player on the PS1 side spends on an operation.
    constexpr Scheduler::Cycles kOperation = 40;
    const auto                  advance    = [&console](Scheduler::Cycles cycles) {
        const auto guard = console.scheduler().lock();
        console.scheduler().advance(cycles);
    };
    std::ifstream file(path);
    if (!file) {
        std::fprintf(stderr, "cannot open %s\n", path.c_str());
        return 1;
    }
    SystemMemory &memory = console.memory();
    const auto    read   = [&memory](const std::string &width, p_word address) -> p_word {
        return width == "8" ? memory.readByte(address) : width == "16" ? memory.readHalf(address) : memory.readWord(address);
    };

    int         failures = 0;
    int         number   = 0;
    std::string line;
    while (std::getline(file, line)) {
        ++number;
        std::istringstream text(line.substr(0, line.find('#')));
        text >> std::hex;
        std::string name;
        if (!(text >> name))
            continue;
        advance(kOperation);
        if (name == "wait") {
            Scheduler::Cycles cycles = 0;
            text >> cycles;
            advance(cycles);
            continue;
        }
        if (name == "gp0") {
            for (p_word word = 0; text >> word;)
                memory.writeWord(0x1F801810, word);
            continue;
        }
        if (name == "gte") {
            p_word      command = 0, seed = 0, count = 0, expected = 0;
            std::string equals;
            text >> command >> seed >> count >> equals >> expected;
            if (!text || hashOfGTE(command, seed, count) != expected) {
                std::fprintf(stderr, "%s:%d: GTE command %07X differs from Beetle's\n", path.c_str(), number,
                             static_cast<unsigned>(command));
                ++failures;
            }
            continue;
        }
        if (name == "image") {
            p_word      x = 0, y = 0, width = 0, height = 0, expected = 0;
            std::string equals;
            text >> x >> y >> width >> height >> equals >> expected;
            memory.writeWord(0x1F801810, 0xC0000000);
            memory.writeWord(0x1F801810, y << 16 | x);
            memory.writeWord(0x1F801810, height << 16 | width);
            std::vector<p_half> pixels;
            while (pixels.size() < std::size_t{width} * height) {
                const p_word pair = memory.readWord(0x1F801810);
                pixels.push_back(static_cast<p_half>(pair));
                pixels.push_back(static_cast<p_half>(pair >> 16));
            }
            if (const char *folder = std::getenv("IMAGE_DUMP_DIR")) {
                const auto slash = path.rfind('/') + 1;
                writePPM(std::string(folder) + '/' + path.substr(slash, path.rfind('.') - slash) + '-' +
                             std::to_string(number) + ".ppm",
                         width, pixels);
            }
            if (!text || crc32Of(pixels) != expected) {
                std::fprintf(stderr, "%s:%d: the image differs from Beetle's\n", path.c_str(), number);
                ++failures;
            }
            continue;
        }
        p_word address = 0;
        text >> address;
        if (name == "until") {
            p_word mask = 0, value = 0;
            text >> mask >> value;
            int turns = 0;
            while ((memory.readWord(address) & mask) != value && ++turns < 1'000'000)
                advance(kOperation);
            if (turns == 1'000'000) {
                std::fprintf(stderr, "%s:%d: never came true\n", path.c_str(), number);
                return failures + 1;
            }
            continue;
        }
        const std::string width = name.substr(1);
        if (name[0] == 'w') {
            p_word value = 0;
            text >> value;
            if (width == "8")
                memory.writeByte(address, static_cast<p_byte>(value));
            else if (width == "16")
                memory.writeHalf(address, static_cast<p_half>(value));
            else
                memory.writeWord(address, value);
            continue;
        }
        p_word      mask = 0xFFFFFFFF, within = 0, expected = 0;
        bool        recorded = false;
        std::string word;
        while (text >> word) {
            if (word == "mask")
                text >> mask;
            else if (word == "within")
                text >> within;
            else if (word == "=")
                recorded = static_cast<bool>(text >> expected);
        }
        const p_word actual = read(width, address) & mask;
        const auto   off    = std::llabs(std::int64_t{actual} - std::int64_t{expected});
        if (!recorded || off > within) {
            std::fprintf(stderr, "%s:%d: %08X reads %X, Beetle gave %X\n", path.c_str(), number,
                         static_cast<unsigned>(address), static_cast<unsigned>(actual),
                         static_cast<unsigned>(expected));
            ++failures;
        }
    }
    return failures;
}
