// Disc images, and what of the drive Beetle PSX's recordings do not show.

#include "support/Check.hpp"
#include "support/RegisterScript.hpp"
#include "util/Logger.hpp"

#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace {

const std::filesystem::path kFolder = TestDisc::temporaryFolder();

void write(const std::string &name, const std::string &contents) {
    std::ofstream(kFolder / name, std::ios::binary) << contents;
}

// ── Images ───────────────────────────────────────────────────────────────────

void fileSystem() {
    const auto disc = DiscImage::open(TestDisc::make(kFolder));
    CHECK(disc != nullptr);
    CHECK_EQUAL(disc->region(), 'A');
    CHECK_EQUAL(disc->tracks().size(), 3u);
    CHECK_EQUAL(disc->leadOut(), TestDisc::kEnd);
    CHECK_EQUAL(disc->tracks()[1].start, TestDisc::kTrack2Start);
    CHECK_EQUAL(disc->tracks()[1].pregap, TestDisc::kTrack2);

    CHECK_EQUAL(disc->list("").size(), 5u);
    CHECK_EQUAL(disc->list("DATA").size(), 1u);
    CHECK(disc->list("NUMBERS.BIN").empty());
    CHECK(disc->find("\\DATA\\INNER.DAT;1")->sector == TestDisc::kInner);
    CHECK(disc->find("data/inner.dat")->size == 100);
    CHECK(disc->find("DATA")->directory);
    CHECK(!disc->find("DATA\\NOTHING.DAT"));
    CHECK(!disc->find("NUMBERS.BIN\\X"));
    CHECK(disc->find("NUMBER?.BIN").has_value());
    const auto contents = disc->readFile("NUMBERS.BIN");
    CHECK_EQUAL(contents->size(), 5000u);
    for (p_word i = 0; i < 5000; ++i)
        CHECK_EQUAL((*contents)[i], TestDisc::numberAt(i));
    CHECK(!disc->readFile("DATA"));

    CHECK(DiscImage::matches("A?C*", "ABCDE.F"));
    CHECK(!DiscImage::matches("ABC", "ABCD"));
    CHECK(!DiscImage::matches("ABCD", "ABC"));
}

void positions() {
    const auto disc = DiscImage::open(TestDisc::make(kFolder));
    const auto same = [](const DiscImage::Position &at, unsigned track, unsigned index, DiscTime inTrack, DiscTime onDisc) {
        return at.track == track && at.index == index && at.inTrack == inTrack && at.onDisc == onDisc;
    };
    CHECK(same(disc->position(0), 1, 1, {0, 0, 0}, {0, 2, 0}));
    CHECK(same(disc->position(749), 1, 1, {0, 9, 0x74}, {0, 0x11, 0x74}));
    CHECK(same(disc->position(750), 2, 0, {0, 2, 0}, {0, 0x12, 0})); // counts down to the start
    CHECK(same(disc->position(899), 2, 0, {0, 0, 1}, {0, 0x13, 0x74}));
    CHECK(same(disc->position(900), 2, 1, {0, 0, 0}, {0, 0x14, 0}));
    CHECK_EQUAL(disc->position(1350).track, 0u);
    CHECK_EQUAL(DiscImage::sectorOf({0x01, 0x02, 0x03}), 62 * 75 + 3 - 150);
    CHECK(DiscImage::timeOf(4353) == (DiscTime{0x01, 0x00, 0x03}));
    DiscImage::Sector sector;
    CHECK(!disc->read(-1, sector));
    CHECK(!disc->read(TestDisc::kEnd, sector));
}

/// Other ways to store a disc: data alone, a file for each track, WAVs, gaps that no
/// file holds.
void formats() {
    const auto  original = DiscImage::open(TestDisc::make(kFolder));
    std::string data, whole;
    for (int number = 0; number < 400; ++number) {
        DiscImage::Sector sector;
        original->read(number, sector);
        whole.append(reinterpret_cast<const char *>(sector.data()), sector.size());
        data.append(reinterpret_cast<const char *>(&sector[24]), 2048);
    }
    write("data.iso", data);
    const auto iso = DiscImage::open((kFolder / "data.iso").string());
    CHECK_EQUAL(iso->leadOut(), 400);
    CHECK(iso->readFile("NUMBERS.BIN") == original->readFile("NUMBERS.BIN"));
    DiscImage::Sector sector;
    iso->read(200, sector);
    CHECK_EQUAL(sector[13], 0x04u); // 00:04:50, made up
    CHECK_EQUAL(sector[14], 0x50u);
    CHECK_EQUAL(sector[18], 0x08u);
    write("whole.bin", whole);
    CHECK_EQUAL(DiscImage::open((kFolder / "whole.bin").string())->leadOut(), 400);

    std::string sound(2352 * 10, '\x11'), wav = "RIFF....WAVEfmt ";
    const auto  number = [&wav](p_word value, int bytes) {
        for (int i = 0; i < bytes; ++i)
            wav += static_cast<char>(value >> (8 * i));
    };
    number(16, 4), number(1, 2), number(2, 2), number(44100, 4), number(176400, 4), number(4, 2), number(16, 2);
    wav += "LIST";
    number(3, 4);
    wav += "abc";
    wav += '\0'; // to an even length
    wav += "data";
    number(static_cast<p_word>(sound.size()), 4);
    write("two.wav", wav + sound);
    write("three.bin", std::string(2352 * 5, '\x22'));
    write("many.cue", "REM something\r\nFILE \"data.iso\" BINARY\r\n  TRACK 01 MODE2/2048\r\n    INDEX 01 00:00:00\r\n"
                      "FILE two.wav WAVE\r\n  TRACK 02 AUDIO\r\n    PREGAP 00:02:00\r\n    INDEX 01 00:00:00\r\n"
                      "FILE three.bin BINARY\r\n  TRACK 03 AUDIO\r\n    INDEX 00 00:00:00\r\n    INDEX 01 00:00:02\r\n");
    const auto many = DiscImage::open((kFolder / "many.cue").string());
    CHECK_EQUAL(many->tracks().size(), 3u);
    CHECK_EQUAL(many->tracks()[1].pregap, 400);
    CHECK_EQUAL(many->tracks()[1].start, 550);
    CHECK_EQUAL(many->tracks()[2].pregap, 560);
    CHECK_EQUAL(many->tracks()[2].start, 562);
    CHECK_EQUAL(many->leadOut(), 565);
    CHECK(many->read(500, sector));
    CHECK_EQUAL(sector[100], 0u);
    many->read(550, sector);
    CHECK_EQUAL(sector[0], 0x11u);
    many->read(559, sector);
    CHECK_EQUAL(sector[2351], 0x11u);
    many->read(560, sector);
    CHECK_EQUAL(sector[0], 0x22u);

    // Mistakes
    write("bad1.cue", "FILE \"nothing.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n");
    write("bad2.cue", "FILE \"three.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:10:00\n");
    write("bad3.cue", "  TRACK 01 MODE2/2352\n");
    write("bad4.cue", "");
    write("bad5.cue", "FILE \"three.bin\" BINARY\n  TRACK 01 MODE9/1\n    INDEX 01 00:00:00\n");
    write("bad6.cue", "FILE \"three.bin\" WAVE\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\n");
    for (const char *name : {"bad1.cue", "bad2.cue", "bad3.cue", "bad4.cue", "bad5.cue", "bad6.cue", "three.bin", "none.cue"})
        CHECK(DiscImage::open((kFolder / name).string()) == nullptr);
}

// ── The drive ────────────────────────────────────────────────────────────────

struct Rig {
    HeadlessConsole                        console;
    SystemMemory                          &memory  = console.memory();
    std::function<void(Scheduler::Cycles)> advance = [this](Scheduler::Cycles cycles) { console.advance(cycles); };
    DriveTalk<std::function<void(Scheduler::Cycles)>> drive{memory, advance};

    Rig() {
        insertTestDisc(console);
    }
    std::string command(const std::string &bytes, int answers = 1) {
        drive.command(bytes);
        std::string text;
        for (int i = 0; i < answers; ++i)
            text += (i == 0 ? "" : " ") + drive.answer();
        return text;
    }
    CDROM &cdrom() {
        return console.cdrom();
    }
    /// The interrupt that is waiting, without acknowledging it.
    unsigned waiting() {
        memory.writeByte(0x1F801800, 1);
        return memory.readByte(0x1F801803) & 7;
    }
    /// The first bytes of the sector announced last.
    std::string header(unsigned count = 4) {
        memory.writeByte(0x1F801800, 0);
        memory.writeByte(0x1F801803, 0);
        memory.writeByte(0x1F801803, 0x80);
        std::string text;
        for (unsigned i = 0; i < count; ++i) {
            char digits[3];
            std::snprintf(digits, sizeof digits, "%02X", memory.readByte(0x1F801802));
            text += digits;
        }
        return text;
    }
};

constexpr Scheduler::Cycles kSecond = Scheduler::kClockHz;

/// Software that is late gets the oldest sector and the newest.
void lostSectors() {
    Rig rig;
    rig.command("0EA0");
    rig.command("02000200");
    rig.command("06");
    CHECK(rig.drive.answer() == "1:22");
    CHECK(rig.header() == "00020002");
    rig.console.advance(kSecond / 150 * 5 + 1000);
    CHECK(rig.drive.answer() == "1:22");
    CHECK(rig.header() == "00020102");
    CHECK(rig.drive.answer() == "1:22");
    CHECK(rig.header() == "00020502");
    CHECK(rig.drive.answer() == "1:22");
    CHECK(rig.header() == "00020602");
    // GetlocL knows the newest. The command is before the next sector.
    CHECK(rig.command("10") == "3:0002060200000800");
    CHECK(rig.command("09", 2) == "3:22 2:02");
    // Without another Setloc the last one comes again.
    rig.command("06");
    CHECK(rig.drive.answer() == "1:22");
    CHECK(rig.header() == "00020602");
}

/// The data port, byte by byte and in halfwords, and past the end of a sector.
void dataPort() {
    Rig rig;
    rig.command("0E80");
    rig.command("02000225"); // NUMBERS.BIN
    rig.command("06");
    rig.drive.answer();
    CHECK(rig.header(3) == "00070E");
    CHECK_EQUAL(rig.memory.readHalf(0x1F801802), 0x1C15u);
    CHECK_EQUAL(rig.memory.readByte(0x1F801800) & 0x40, 0x40u);
    for (int i = 5; i < 2048; ++i)
        rig.memory.readByte(0x1F801802);
    CHECK_EQUAL(rig.memory.readByte(0x1F801800) & 0x40, 0u);
    CHECK_EQUAL(rig.memory.readByte(0x1F801802), TestDisc::numberAt(2040));
    CHECK_EQUAL(rig.memory.readByte(0x1F801802), TestDisc::numberAt(2040));
    // The status register four times over
    const p_word status = rig.memory.readByte(0x1F801800);
    CHECK_EQUAL(rig.memory.readWord(0x1F801800), status * 0x01010101);
}

/// The answer goes on with zeros, and starts again after 16 bytes.
void answers() {
    Rig rig;
    rig.drive.command("0F");
    while (rig.waiting() == 0)
        rig.console.advance(1000);
    const p_byte wanted[] = {0x02, 0x20, 0, 0, 0};
    for (int round = 0; round < 2; ++round)
        for (int i = 0; i < 16; ++i)
            CHECK_EQUAL(rig.memory.readByte(0x1F801801), i < 5 ? wanted[i] : 0);
    // A command sent meanwhile waits for the acknowledgement.
    rig.drive.command("13");
    rig.console.advance(kSecond / 10);
    CHECK_EQUAL(rig.waiting(), 3u);
    CHECK_EQUAL(rig.memory.readByte(0x1F801800) & 0x80, 0x80u);
    rig.memory.writeByte(0x1F801803, 7);
    CHECK_EQUAL(rig.waiting(), 0u);
    CHECK(rig.drive.answer() == "3:020103");
}

/// The interrupt goes to the CPU only through the mask.
void interruptMask() {
    Rig        rig;
    const auto raised = [&rig] { return (rig.memory.readWord(0x1F801070) & 4) != 0; };
    rig.drive.command("01");
    rig.memory.writeByte(0x1F801800, 1);
    rig.memory.writeByte(0x1F801802, 0x18);
    rig.console.advance(kSecond / 100);
    CHECK_EQUAL(rig.waiting(), 3u);
    CHECK(!raised());
    rig.memory.writeByte(0x1F801802, 0x1F);
    CHECK(raised());
    rig.memory.writeByte(0x1F801800, 0);
    CHECK_EQUAL(rig.memory.readByte(0x1F801803), 0xFFu);
}

/// With the filter on, real-time sound that is not played is not delivered either.
void filter() {
    Rig rig;
    rig.command("0EA8");
    rig.command("02000240");
    rig.command("06");
    for (const char *wanted : {"00024602", "00025402", "00026202"}) {
        CHECK(rig.drive.answer() == "1:22");
        CHECK(rig.header() == wanted);
    }
}

void reportsAndPauses() {
    Rig rig;
    rig.command("0E06"); // report, and pause at the end of the track
    rig.command("0303");
    rig.command("02001900");
    rig.command("03");
    std::string text = rig.drive.answer();
    CHECK(text.starts_with("1:820301"));
    CHECK_EQUAL(text.size(), 2u + 16);
    // From track 2 to its end
    rig.command("02001674");
    rig.command("03");
    while (text[0] == '1' || text[0] == '3')
        text = rig.drive.answer();
    CHECK(text == "4:82");
    CHECK(rig.command("01") == "3:02");
    // And to the end of the disc, where the motor stops
    rig.command("0E00");
    rig.command("02001970");
    CHECK(rig.command("03", 2) == "3:02 4:00");
}

void whereItIs() {
    Rig rig;
    rig.command("02001430"); // 30 sectors into track 2
    CHECK(rig.command("16", 2) == "3:02 2:02");
    for (int i = 0; i < 10; ++i) { // it stays in the eight sectors before
        const std::string text = rig.command("11");
        CHECK(text.starts_with("3:02010000") && text.substr(12, 4) == "0014");
        const unsigned sector = fromBCD(static_cast<p_byte>(std::stoul(text.substr(16, 2), nullptr, 16)));
        CHECK(sector >= 22 && sector < 30);
    }
    // Seeking data where there is none
    rig.command("02001430");
    CHECK(rig.command("15", 2) == "3:02 5:0404");
    CHECK(rig.command("01") == "3:00");
    // And past the end
    rig.command("02300000");
    CHECK(rig.command("16", 2) == "3:00 5:0404");
}

void lid() {
    Rig rig;
    rig.command("02000200");
    rig.command("06");
    rig.drive.answer();
    {
        const auto guard = rig.console.scheduler().lock();
        rig.cdrom().openLid();
    }
    CHECK(rig.drive.answer() == "5:1108");
    CHECK(rig.command("01") == "3:10");
    CHECK(rig.command("06") == "5:1180");
    CHECK(rig.command("1A") == "5:1180");
    {
        const auto guard = rig.console.scheduler().lock();
        rig.cdrom().closeLid(DiscImage::open((kFolder / "data.iso").string()));
    }
    CHECK(rig.command("13").starts_with("5:")); // it starts to turn first
    rig.console.advance(3 * kSecond);
    CHECK(rig.command("01") == "3:12"); // for the last time
    CHECK(rig.command("01") == "3:02");
    CHECK(rig.command("13") == "3:020101");
}

void noDisc() {
    Rig rig;
    rig.cdrom().setDisc(nullptr);
    rig.console.powerCycle();
    CHECK(rig.command("01") == "3:00");
    CHECK(rig.command("06") == "5:0180");
    CHECK(rig.command("0A", 2) == "3:00 2:00");
}

void fastLoading() {
    const auto time = [](unsigned factor) {
        Rig rig;
        rig.cdrom().setFastLoading(factor);
        const auto start = rig.console.scheduler().now();
        const auto data  = rig.drive.read("80", "000240", 100);
        CHECK_EQUAL(data.size(), 100u * 1024);
        const auto took = rig.console.scheduler().now() - start;
        const auto slow = Rig().drive.read("80", "000240", 100);
        CHECK(data == slow); // and nothing is lost
        return static_cast<double>(took) / kSecond;
    };
    const double normal = time(1), fast = time(8);
    CHECK(normal > 0.66 && normal < 1.2);
    CHECK(fast < normal / 3);
}

/// Pausing silences it at once, and muting and the volume work on what is heard.
void sound() {
    Rig       rig;
    int       loud = 0;
    Recording all;
    rig.console.spu().setOutput([&loud](std::span<const StereoSample> samples) {
        for (const StereoSample sample : samples)
            loud += sample != StereoSample{} ? 1 : 0;
    });
    const auto heard = [&] {
        rig.memory.readHalf(0x1F801DAE);
        return std::exchange(loud, 0);
    };
    for (const auto &[address, value] : std::initializer_list<std::pair<p_word, p_half>>{
             {0x1F801D80, 0x3FFF}, {0x1F801D82, 0x3FFF}, {0x1F801DB0, 0x7FFF}, {0x1F801DB2, 0x7FFF}, {0x1F801DAA, 0xC001}})
        rig.memory.writeHalf(address, value);
    rig.command("0302");
    rig.console.advance(kSecond);
    CHECK(heard() > 20000);
    rig.command("0B");
    heard();
    rig.console.advance(kSecond / 10);
    CHECK_EQUAL(heard(), 0);
    rig.command("0C");
    rig.console.advance(kSecond / 10);
    CHECK(heard() > 4000);
    // What has been read plays on after Pause: up to a sector, 588 samples.
    rig.command("09");
    heard();
    rig.console.advance(kSecond / 10);
    CHECK(heard() <= 588);
    rig.console.advance(kSecond / 10);
    CHECK_EQUAL(heard(), 0);
}

} // namespace

int main() {
    std::filesystem::create_directories(kFolder);
    fileSystem();
    positions();
    formats();
    lostSectors();
    dataPort();
    answers();
    interruptMask();
    filter();
    reportsAndPauses();
    whereItIs();
    lid();
    noDisc();
    fastLoading();
    sound();
    std::filesystem::remove_all(kFolder);
}
