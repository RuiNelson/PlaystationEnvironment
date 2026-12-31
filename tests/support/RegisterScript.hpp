#pragma once

#include "support/HeadlessConsole.hpp"
#include "support/TestDisc.hpp"
#include "system/gte/GTE.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <span>
#include <sstream>
#include <string>
#include <vector>

inline p_word crc32Of(const std::vector<p_half> &halves) {
    p_word crc = ~p_word{0};
    for (const p_half half : halves) {
        for (const p_word byte : {half & 0xFFu, p_word{half} >> 8}) {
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

/// Sound as Beetle puts it out, at 3/4 of the volume, from the first that is not
/// silent on.
class Recording {
    public:
    void add(std::span<const StereoSample> samples) {
        for (const StereoSample sample : samples)
            if (!halves_.empty() || sample != StereoSample{})
                for (const int side : {sample.left, sample.right})
                    halves_.push_back(static_cast<p_half>((side * 3 + 2) >> 2));
    }
    /// The first @p count samples, or as many as there are.
    std::vector<p_half> first(std::size_t count) const {
        return {halves_.begin(), halves_.begin() + static_cast<std::ptrdiff_t>(std::min(halves_.size(), 2 * count))};
    }

    private:
    std::vector<p_half> halves_;
};

/// Moves data to and from sound RAM as tools/beetle/player/player.c does.
template <typename Advance>
class SoundTransfer {
    public:
    SoundTransfer(SystemMemory &memory, const Advance &advance) : memory_(memory), advance_(advance) {
    }
    void write(p_word address, const std::string &hex) {
        const auto attr = static_cast<p_half>(memory_.readHalf(0x1F801DAA) & ~0x30);
        for (std::size_t at = 0; at + 3 < hex.size(); address += 64) {
            mode(attr, 0);
            memory_.writeHalf(0x1F801DA6, static_cast<p_half>(address >> 3));
            for (int i = 0; i < 32 && at + 3 < hex.size(); ++i, at += 4)
                memory_.writeHalf(0x1F801DA8, static_cast<p_half>(std::stoul(hex.substr(at + 2, 2) + hex.substr(at, 2), nullptr, 16)));
            mode(attr, 1);
            while ((memory_.readHalf(0x1F801DAE) & 0x400) != 0)
                advance_(40);
        }
        mode(attr, 0);
    }
    std::vector<p_half> read(p_word address, p_word count) {
        constexpr p_word kBuffer = 0x100000;
        const auto       attr    = static_cast<p_half>(memory_.readHalf(0x1F801DAA) & ~0x30);
        mode(attr, 0);
        memory_.writeHalf(0x1F801DA6, static_cast<p_half>(address >> 3));
        mode(attr, 3);
        memory_.writeWord(0x1F8010F0, memory_.readWord(0x1F8010F0) | 0x00080000);
        memory_.writeWord(0x1F8010C0, kBuffer);
        memory_.writeWord(0x1F8010C4, 0x10 | (count / 32) << 16);
        memory_.writeWord(0x1F8010C8, 0x01000200);
        while ((memory_.readWord(0x1F8010C8) & 0x01000000) != 0)
            advance_(40);
        mode(attr, 0);
        std::vector<p_half> halves(count);
        for (p_word i = 0; i < count; ++i)
            halves[i] = memory_.readHalf(kBuffer + 2 * i);
        return halves;
    }

    private:
    void mode(p_half attr, p_word which) {
        memory_.writeHalf(0x1F801DAA, static_cast<p_half>(attr | which << 4));
        while ((memory_.readHalf(0x1F801DAE) & 0x30u) != which << 4)
            advance_(40);
    }
    SystemMemory  &memory_;
    const Advance &advance_;
};

/// Talks to the disc drive as tools/beetle/player/player.c does.
template <typename Advance>
class DriveTalk {
    public:
    DriveTalk(SystemMemory &memory, const Advance &advance) : memory_(memory), advance_(advance) {
    }
    void command(const std::string &hex) {
        while ((memory_.readByte(kBank) & 0x80) != 0)
            advance_(40);
        memory_.writeByte(kBank, 1);
        memory_.writeByte(kBank + 2, 0x1F);
        memory_.writeByte(kBank, 0);
        for (std::size_t i = 2; i + 1 < hex.size(); i += 2)
            memory_.writeByte(kBank + 2, byte(hex, i));
        memory_.writeByte(kBank + 1, byte(hex, 0));
    }
    /// "INTERRUPT:BYTES", or "-" when none comes for some seconds.
    std::string answer() {
        memory_.writeByte(kBank, 1);
        int patience = 1'000'000;
        while ((memory_.readByte(kBank + 3) & 7) == 0 && --patience != 0)
            advance_(200);
        if (patience == 0)
            return "-";
        std::string text = std::to_string(memory_.readByte(kBank + 3) & 7) + ':';
        for (int i = 0; i < 16 && (memory_.readByte(kBank) & 0x20) != 0; ++i) {
            char digits[3];
            std::snprintf(digits, sizeof digits, "%02X", memory_.readByte(kBank + 1));
            text += digits;
        }
        memory_.writeByte(kBank + 3, 7);
        return text;
    }
    /// @p count sectors from @p time on.
    std::vector<p_half> read(const std::string &mode, const std::string &time, p_word count) {
        constexpr p_word    kBuffer = 0x100000;
        const p_word        words   = (std::stoul(mode, nullptr, 16) & 0x20) != 0 ? 0x249 : 0x200;
        std::vector<p_half> halves;
        memory_.writeWord(0x1F8010F0, memory_.readWord(0x1F8010F0) | 0x8000);
        for (const std::string &each : {"0E" + mode, "02" + time, std::string("06")}) {
            command(each);
            answer();
        }
        for (p_word i = 0; i < count && answer()[0] == '1'; ++i) {
            memory_.writeByte(kBank, 0);
            memory_.writeByte(kBank + 3, 0);
            memory_.writeByte(kBank + 3, 0x80);
            while ((memory_.readByte(kBank) & 0x40) == 0)
                advance_(40);
            memory_.writeWord(0x1F8010B0, kBuffer);
            memory_.writeWord(0x1F8010B4, words);
            memory_.writeWord(0x1F8010B8, 0x11000000);
            while ((memory_.readWord(0x1F8010B8) & 0x01000000) != 0)
                advance_(40);
            for (p_word at = 0; at < words * 4; at += 2)
                halves.push_back(memory_.readHalf(kBuffer + at));
        }
        command("09");
        for (std::string last = answer(); last[0] != '2' && last != "-";)
            last = answer();
        return halves;
    }

    private:
    static constexpr p_word kBank = 0x1F801800;

    static p_byte byte(const std::string &hex, std::size_t at) {
        return static_cast<p_byte>(std::stoul(hex.substr(at, 2), nullptr, 16));
    }
    SystemMemory  &memory_;
    const Advance &advance_;
};

/// Sends the MDEC a command and its data, in bytes, and takes @p wanted words of what
/// comes out, as tools/beetle/player/player.c does.
template <typename Advance>
std::vector<p_half> decodeByDMA(SystemMemory &memory, p_word command, const std::string &hex, p_word wanted,
                                const Advance &advance) {
    constexpr p_word kInput = 0x100000, kOutput = 0x140000;
    const auto       count = static_cast<p_word>(hex.size() / 8);
    for (p_word i = 0; i < count * 4; ++i)
        memory.writeByte(kInput + i, static_cast<p_byte>(std::stoul(hex.substr(2 * i, 2), nullptr, 16)));
    memory.writeWord(0x1F8010F0, memory.readWord(0x1F8010F0) | 0x88);
    memory.writeWord(0x1F801824, 0x60000000);
    memory.writeWord(0x1F801820, command);
    memory.writeWord(0x1F801080, kInput);
    memory.writeWord(0x1F801084, 0x10 | (count / 0x10) << 16);
    memory.writeWord(0x1F801088, 0x01000201);
    if (wanted != 0) {
        memory.writeWord(0x1F801090, kOutput);
        memory.writeWord(0x1F801094, 0x20 | (wanted / 0x20) << 16);
        memory.writeWord(0x1F801098, 0x01000200);
    }
    int        patience = 1'000'000;
    const auto busy     = [&memory] {
        return ((memory.readWord(0x1F801088) | memory.readWord(0x1F801098)) & 0x01000000) != 0 ||
               (memory.readWord(0x1F801824) & 0x20000000) != 0;
    };
    while (busy() && --patience != 0)
        advance(40);
    std::vector<p_half> halves(patience == 0 ? 0 : 2 * wanted);
    for (p_word i = 0; i < halves.size(); ++i)
        halves[i] = memory.readHalf(kOutput + 2 * i);
    return halves;
}

/// Starts the console again with the tests' disc in the drive.
inline void insertTestDisc(HeadlessConsole &console) {
    const auto folder = TestDisc::temporaryFolder();
    console.loadDisc(TestDisc::make(folder));
    std::filesystem::remove_all(folder); // it is open
    console.powerCycle();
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

/// Holds "[button+button|none] [lx,ly,rx,ry]" on the pad in port 0.
inline void hold(PlaystationEnvironment &console, const std::string &buttons, const std::string &sticks) {
    PadState           state;
    std::istringstream names(buttons);
    for (std::string name; std::getline(names, name, '+');)
        for (std::size_t i = 0; i < 16; ++i)
            if (SDL_strcasecmp(controlNames()[i], name.c_str()) == 0)
                state.buttons |= static_cast<p_half>(1u << i);
    if (!sticks.empty()) {
        p_byte *const      axes[] = {&state.leftX, &state.leftY, &state.rightX, &state.rightY};
        std::istringstream values(sticks);
        std::string        value;
        for (p_byte *axis : axes) {
            std::getline(values, value, ',');
            *axis = static_cast<p_byte>((static_cast<int>(std::strtod(value.c_str(), nullptr) * 32767) + 0x8000) >> 8);
        }
    }
    console.controllers().setRemoteState(0, state);
}

/// Puts a digital pad or a DualShock in port 0, and a digital one in port 1. They
/// are there from the next VBlank or resetHardware() on.
inline void plugIn(PlaystationEnvironment &console, bool analog) {
    ControlsConfigStore store = ControlsConfigStore::defaults();
    store.player1.pad         = analog ? PadKind::DualShock : PadKind::Digital;
    store.player2.pad         = PadKind::Digital;
    console.controllers().setConfiguration(store);
}

/// The kernel's way of talking to a pad, as in tools/beetle/player/player.c.
template <typename Advance>
std::string talkToPad(PlaystationEnvironment &console, p_word port, const std::string &bytes, const Advance &advance) {
    SystemMemory &memory = console.memory();
    const auto    select = static_cast<p_half>(0x1003 | port << 13);
    std::string   reply;
    memory.writeHalf(0x1F80104A, 0x40);
    memory.writeHalf(0x1F801048, 0x0D);
    memory.writeHalf(0x1F80104E, 0x88);
    memory.writeHalf(0x1F80104A, select);
    advance(500);
    for (std::size_t i = 0; i + 1 < bytes.size(); i += 2) {
        memory.readByte(0x1F801040);
        memory.writeWord(0x1F801070, ~0x80u);
        memory.writeByte(0x1F801040, static_cast<p_byte>(std::stoul(bytes.substr(i, 2), nullptr, 16)));
        while ((memory.readWord(0x1F801044) & 2) == 0)
            advance(20);
        char text[3];
        std::snprintf(text, sizeof text, "%02X", memory.readByte(0x1F801040));
        reply += text;
        int patience = 2000; // a memory card takes 31000 cycles to find a sector
        while (--patience != 0 && (memory.readWord(0x1F801070) & 0x80) == 0)
            advance(20);
        if (patience == 0)
            break;
        memory.writeHalf(0x1F80104A, select | 0x10);
        advance(200);
    }
    memory.writeHalf(0x1F80104A, 0);
    advance(1000);
    return reply;
}

/**
 * Replays a register script (tools/beetle/record.py describes the format) and
 * compares every read with what Beetle PSX gave. Returns how many differ. With
 * IMAGE_DUMP_DIR set in the environment, images and sound are written there.
 */
inline int replayRegisterScript(HeadlessConsole &console, const std::string &path) {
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

    Recording recording;
    console.spu().setOutput([&recording](std::span<const StereoSample> samples) { recording.add(samples); });
    SoundTransfer sound(memory, advance);
    DriveTalk     drive(memory, advance);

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
        if (name == "plugged") {
            std::string kind, buttons, sticks;
            text >> kind >> buttons >> sticks;
            plugIn(console, kind == "analog");
            advance(Scheduler::kClockHz / 50);
            hold(console, buttons, sticks);
            continue;
        }
        if (name == "pad") {
            std::string port, bytes, equals, expected;
            text >> port >> bytes >> equals >> expected;
            const std::string reply = talkToPad(console, port == "1" ? 1 : 0, bytes, advance);
            if (equals != "=" || reply != expected) {
                std::fprintf(stderr, "%s:%d: the pad answers %s, Beetle's %s\n", path.c_str(), number, reply.c_str(),
                             expected.c_str());
                ++failures;
            }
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
        if (name == "sram") {
            p_word      to = 0;
            std::string bytes;
            text >> to >> bytes;
            sound.write(to, bytes);
            continue;
        }
        if (name == "noise") {
            std::string equals;
            p_word      level = 0;
            text >> equals >> level;
            console.spu().setNoiseLevel(static_cast<p_half>(level));
            memory.writeHalf(0x1F801DAA, 0xC000);
            continue;
        }
        if (name == "card") {
            const auto guard = console.scheduler().lock();
            console.memoryCard(0).insert(MemoryCard::formatted());
            continue;
        }
        if (name == "disc") {
            insertTestDisc(console);
            continue;
        }
        if (name == "cd") {
            std::string bytes, word, expected, answers;
            int         count = 1;
            text >> std::dec >> bytes >> word;
            if (word != "=") {
                count = std::stoi(word);
                text >> word;
            }
            std::getline(text >> std::ws, expected);
            expected.erase(expected.find_last_not_of(" \r") + 1);
            drive.command(bytes);
            for (int i = 0; i < count; ++i)
                answers += (i == 0 ? "" : " ") + drive.answer();
            if (answers != expected) {
                std::fprintf(stderr, "%s:%d: command %s answers %s, Beetle's %s\n", path.c_str(), number, bytes.c_str(),
                             answers.c_str(), expected.c_str());
                ++failures;
            }
            continue;
        }
        if (name == "sread" || name == "listen" || name == "cdread" || name == "mdec") {
            p_word      from = 0, count = 0, expected = 0;
            std::string equals, mode, time, data;
            if (name == "sread" || name == "mdec")
                text >> from;
            else if (name == "cdread")
                text >> mode >> time;
            text >> count;
            if (name == "mdec")
                text >> data;
            if (name != "mdec" || count != 0)
                text >> equals >> expected;
            const std::vector<p_half> halves = name == "mdec"     ? decodeByDMA(memory, from, data, count, advance)
                                               : name == "sread"    ? sound.read(from, count)
                                               : name == "cdread" ? drive.read(mode, time, count)
                                                                  : recording.first(count);
            if (const char *folder = std::getenv("IMAGE_DUMP_DIR")) {
                const auto    slash = path.rfind('/') + 1;
                std::ofstream out(std::string(folder) + '/' + path.substr(slash, path.rfind('.') - slash) + '-' +
                                      std::to_string(number) + ".raw", std::ios::binary);
                out.write(reinterpret_cast<const char *>(halves.data()), static_cast<std::streamsize>(halves.size() * 2));
            }
            if (!text || (crc32Of(halves) != expected && !(name == "mdec" && count == 0))) {
                std::fprintf(stderr, "%s:%d: the %s from Beetle's\n", path.c_str(), number,
                             name == "mdec"     ? "decoded picture differs"
                             : name == "sread"  ? "sound RAM differs"
                             : name == "cdread" ? "sound or data from the disc differs"
                                                : "sound differs");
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
    console.spu().setOutput(nullptr);
    return failures;
}
