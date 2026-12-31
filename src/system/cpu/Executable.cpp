/**
 * @file Executable.cpp
 * @brief PS-X EXE loading.
 */

#include "system/cpu/Executable.hpp"

#include "system/memory/SystemMemory.hpp"
#include "util/Logger.hpp"

#include <cstring>
#include <fstream>
#include <iterator>
#include <span>
#include <vector>

namespace {

constexpr std::size_t kHeaderSize = 0x800;

/// Whether [address, address + size) lies in one run of RAM.
bool inRAM(p_word address, p_word size) {
    const p_word physical = address & 0x1FFFFFFF;
    return physical < SystemMemory::kRAMSize && size <= SystemMemory::kRAMSize - physical;
}

} // namespace

std::optional<Executable> Executable::load(const std::string &path, SystemMemory &memory) {
    std::ifstream       in(path, std::ios::binary);
    std::vector<p_byte> file{std::istreambuf_iterator<char>(in), {}};
    if (!in.is_open() || in.bad()) {
        Logger::log("[exe] cannot read %s", path.c_str());
        return std::nullopt;
    }
    return load(file, path, memory);
}

std::optional<Executable> Executable::load(std::span<const p_byte> file, const std::string &path, SystemMemory &memory) {
    if (file.size() < kHeaderSize || std::memcmp(file.data(), "PS-X EXE", 8) != 0) {
        Logger::log("[exe] %s is not a PS-X EXE", path.c_str());
        return std::nullopt;
    }
    const auto field = [file](std::size_t offset) {
        p_word value;
        std::memcpy(&value, file.data() + offset, sizeof value);
        return value;
    };
    Executable program;
    program.entry       = field(0x10);
    program.globals     = field(0x14);
    program.textAddress = field(0x18);
    program.textSize    = field(0x1C);
    program.bssAddress  = field(0x28);
    program.bssSize     = field(0x2C);
    const p_word stack  = field(0x30);
    program.stack       = stack == 0 ? 0 : stack + field(0x34);

    if (program.textSize > file.size() - kHeaderSize) {
        Logger::log("[exe] %s is cut short", path.c_str());
        return std::nullopt;
    }
    if (!inRAM(program.textAddress, program.textSize) ||
        (program.bssSize != 0 && !inRAM(program.bssAddress, program.bssSize))) {
        Logger::log("[exe] %s does not fit in RAM", path.c_str());
        return std::nullopt;
    }
    memory.writeFromBuffer(program.textAddress, file.subspan(kHeaderSize, program.textSize));
    for (p_word offset = 0; offset < program.bssSize; ++offset)
        memory.writeByte(program.bssAddress + offset, 0);
    return program;
}
