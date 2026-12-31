#pragma once

#include "support/HeadlessConsole.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

/**
 * Replays a register script (tools/beetle/record.py describes the format) and
 * compares every read with what Beetle PSX gave. Returns how many differ.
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
