#include "support/Check.hpp"
#include "support/HeadlessConsole.hpp"

#include <array>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

namespace {

void segmentsAndMirrors() {
    HeadlessConsole console;
    auto           &memory = console.memory();
    memory.writeWord(0x801FFFFC, 0x11223344);
    for (const p_word address : {0x001FFFFCu, 0xA01FFFFCu, 0x007FFFFCu, 0x805FFFFCu})
        CHECK_EQUAL(memory.readWord(address), 0x11223344u);
    CHECK_EQUAL(memory.readByte(0x801FFFFC), 0x44);
    CHECK_EQUAL(memory.readHalf(0x801FFFFE), 0x1122);

    // Nothing plugged into the expansion port, no BIOS, and no RAM past 8 MiB.
    CHECK_EQUAL(memory.readWord(0x1F000084), 0xFFFFFFFFu);
    CHECK_EQUAL(memory.readByte(0xBF000084), 0xFF);
    CHECK_EQUAL(memory.readWord(0xBFC00000), 0u);
    memory.writeWord(0x00800000, 1);
    CHECK_EQUAL(memory.readWord(0x80000000), 0u);
}

void misaligned() {
    HeadlessConsole console;
    auto           &memory = console.memory();
    memory.writeWord(0x80001001, 0xAABBCCDD);
    CHECK_EQUAL(memory.readByte(0x80001001), 0xDD);
    CHECK_EQUAL(memory.readByte(0x80001004), 0xAA);
    CHECK_EQUAL(memory.readWord(0x80001001), 0xAABBCCDDu);
    CHECK_EQUAL(memory.readHalf(0x80001003), 0xAABB);
}

void buffers() {
    HeadlessConsole                 console;
    auto                           &memory = console.memory();
    const std::array<p_byte, 5>     in{1, 2, 3, 4, 5};
    std::array<p_byte, 5>           out{};
    memory.writeFromBuffer(0x80002001, in);
    memory.copyToBuffer(0xA0002001, out);
    CHECK(in == out);

    // The last bytes of the scratchpad, then registers, which are left alone.
    memory.writeFromBuffer(0x1F8003FE, in);
    memory.copyToBuffer(0x1F8003FE, out);
    CHECK((out == std::array<p_byte, 5>{1, 2, 0, 0, 0}));
}

void memoryControl() {
    HeadlessConsole console;
    auto           &memory = console.memory();
    memory.writeWord(0x1F801020, 0x1325);
    CHECK_EQUAL(memory.readWord(0x1F801020), 0x1325u);
    CHECK_EQUAL(memory.readWord(0x1F801060), 0xB88u);
    memory.writeWord(0xFFFE0130, 0x804);
    CHECK_EQUAL(memory.readWord(0xFFFE0130), 0x804u);
}

/// Narrow writes next to each other must not undo one another.
void neighbouringWritesFromTwoThreads() {
    HeadlessConsole console;
    auto           &memory = console.memory();
    const auto      count  = [&memory](p_word address) {
        for (int i = 0; i < 200'000; ++i)
            memory.writeByte(address, static_cast<p_byte>(memory.readByte(address) + 1));
    };
    std::thread other(count, 0x80003000);
    count(0x80003001);
    other.join();
    CHECK_EQUAL(memory.readByte(0x80003000), static_cast<p_byte>(200'000));
    CHECK_EQUAL(memory.readByte(0x80003001), static_cast<p_byte>(200'000));
}

void executables() {
    const auto          path = std::filesystem::temp_directory_path() / "playstation_environment_memory_test.exe";
    std::vector<p_byte> file(0x800 + 8);
    const auto          put = [&file](std::size_t offset, p_word value) { std::memcpy(&file[offset], &value, 4); };
    std::memcpy(file.data(), "PS-X EXE", 8);
    put(0x10, 0x80010004);
    put(0x14, 0x80018000);
    put(0x18, 0x80010000);
    put(0x1C, 8);
    put(0x28, 0x80020000);
    put(0x2C, 4);
    put(0x30, 0x801FFF00);
    put(0x34, 0xF0);
    put(0x800, 0xDEADBEEF);
    put(0x804, 0x12345678);
    const auto save = [&](std::size_t size) {
        std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char *>(file.data()),
                                                    static_cast<std::streamsize>(size));
    };

    HeadlessConsole console;
    auto           &memory = console.memory();
    memory.writeWord(0x80020000, 0xFFFFFFFF);
    save(file.size());
    const auto program = Executable::load(path.string(), memory);
    CHECK(program.has_value());
    CHECK_EQUAL(program->entry, 0x80010004u);
    CHECK_EQUAL(program->globals, 0x80018000u);
    CHECK_EQUAL(program->stack, 0x801FFFF0u);
    CHECK_EQUAL(memory.readWord(0x80010000), 0xDEADBEEFu);
    CHECK_EQUAL(memory.readWord(0x80010004), 0x12345678u);
    CHECK_EQUAL(memory.readWord(0x80020000), 0u);

    save(file.size() - 4); // cut short
    CHECK(!Executable::load(path.string(), memory));
    put(0x18, 0x801FFFFC); // past the end of RAM
    save(file.size());
    CHECK(!Executable::load(path.string(), memory));
    file[0] = 'X';
    save(file.size());
    CHECK(!Executable::load(path.string(), memory));
    std::filesystem::remove(path);
    CHECK(!Executable::load(path.string(), memory));
}

} // namespace

int main() {
    segmentsAndMirrors();
    misaligned();
    buffers();
    memoryControl();
    neighbouringWritesFromTwoThreads();
    executables();
}
