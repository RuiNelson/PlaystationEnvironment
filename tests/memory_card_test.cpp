// Memory cards beyond the script recorded on Beetle PSX (card.regs): the command it
// does not have, timing, and the image files.

#include "support/Check.hpp"
#include "support/HeadlessConsole.hpp"
#include "support/TestDisc.hpp"
#include "support/Offline.hpp"

#include <SDL3/SDL.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

namespace {

const std::filesystem::path kFolder = TestDisc::temporaryFolder();

/// Sends bytes to a card, and gives its answers and how long it took for each.
struct Talk {
    std::vector<p_byte>            data;
    std::vector<Scheduler::Cycles> delays;
    bool                           asksForMore = true;

    Talk(MemoryCard &card, const std::vector<p_byte> &bytes) {
        card.select(true);
        for (const p_byte byte : bytes) {
            const SerialDevice::Reply reply = card.exchange(byte);
            data.push_back(reply.data);
            delays.push_back(reply.delay);
            asksForMore = reply.acknowledge;
            if (!asksForMore)
                break;
        }
        card.select(false);
    }
};

void size() {
    MemoryCard card;
    CHECK((Talk(card, {0x81, 'S'}).data == std::vector<p_byte>{0xFF})); // no card
    card.insert(MemoryCard::formatted());
    const Talk talk(card, std::vector<p_byte>{0x81, 'S', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
    CHECK((talk.data == std::vector<p_byte>{0xFF, 0x08, 0x5A, 0x5D, 0x5C, 0x5D, 0x04, 0x00, 0x00, 0x80}));
    CHECK(!talk.asksForMore);
}

/// A Sony card takes its time to find a sector, only when reading.
void seeking() {
    MemoryCard card;
    card.insert(MemoryCard::formatted());
    for (const p_byte command : {'R', 'W'}) {
        const Talk talk(card, {0x81, command, 0, 0, 0, 1, 0, 0, 0});
        for (std::size_t i = 0; i < talk.delays.size(); ++i)
            CHECK_EQUAL(talk.delays[i] > 30'000, command == 'R' && i == 6);
    }
}

void contents() {
    MemoryCard card;
    card.insert(MemoryCard::formatted());
    CHECK_EQUAL(card.image().size(), 0x20000u);
    for (unsigned i = 0; i < 36; ++i)
        CHECK(MemoryCard::sealed(card.readSector(i)));
    CHECK(card.fresh());
    MemoryCard::Sector sector = card.readSector(100);
    card.writeSector(100, sector);
    CHECK_EQUAL(card.changes(), 0u); // the same as before
    CHECK(!card.fresh());
    sector[5] = 1;
    card.writeSector(100, sector);
    CHECK_EQUAL(card.changes(), 1u);
    card.reset();
    CHECK(card.fresh());
    CHECK_EQUAL(card.readSector(100)[5], 1);
}

void write(PlaystationEnvironment &console, unsigned slot, unsigned number, p_byte value) {
    MemoryCard::Sector sector;
    sector.fill(value);
    const auto guard = console.scheduler().lock();
    console.memoryCard(slot).writeSector(number, sector);
}

p_byte inFile(const std::filesystem::path &path, unsigned number) {
    const auto image = MemoryCard::load(path.string());
    CHECK(image.has_value());
    return (*image)[number * MemoryCard::kSectorSize + 7];
}

void files() {
    const auto one = kFolder / "one.mcr", two = kFolder / "two.mcr", link = kFolder / "link.mcr";
    {
        HeadlessConsole console;
        CHECK(console.insertMemoryCard(0, one.string()));
        CHECK(console.saveMemoryCards());
        CHECK(!std::filesystem::exists(one)); // nothing on it yet
        write(console, 0, 200, 0x11);
        CHECK(!std::filesystem::exists(one));
        CHECK(console.saveMemoryCards());
        CHECK_EQUAL(inFile(one, 200), 0x11);

        CHECK(!console.insertMemoryCard(1, one.string()));
        CHECK(!console.insertMemoryCard(1, (kFolder / "." / "one.mcr").string()));
        CHECK(!console.memoryCard(1).inserted());
        CHECK(console.insertMemoryCard(1, two.string()));

        // Another card: the first one's file gets what was not yet saved.
        write(console, 0, 200, 0x22);
        CHECK(console.insertMemoryCard(0, (kFolder / "three.mcr").string()));
        CHECK_EQUAL(inFile(one, 200), 0x22);
        CHECK(console.memoryCard(0).fresh());
        CHECK_EQUAL(console.memoryCard(0).readSector(200)[7], 0);
        write(console, 1, 300, 0x33);
        // Restarting the console does not lose anything.
        console.powerCycle();
        CHECK_EQUAL(console.memoryCard(1).readSector(300)[7], 0x33);
    }
    CHECK_EQUAL(inFile(two, 300), 0x33); // saved in the end
    CHECK(!std::filesystem::exists(kFolder / "three.mcr"));

    // Files that are something else stay as they are.
    const auto other = kFolder / "other.txt";
    std::ofstream(other) << "important";
    HeadlessConsole console;
    CHECK(!console.insertMemoryCard(0, other.string()));
    CHECK(!console.insertMemoryCard(0, kFolder.string()));
    CHECK(!console.memoryCard(0).inserted());
    CHECK_EQUAL(std::filesystem::file_size(other), 9u);

#ifndef _WIN32
    // A link stays one.
    std::filesystem::create_symlink(one, link);
    CHECK(console.insertMemoryCard(0, link.string()));
    write(console, 0, 200, 0x44);
    CHECK(console.saveMemoryCards());
    CHECK(std::filesystem::is_symlink(link));
    CHECK_EQUAL(inFile(one, 200), 0x44);
#endif

    // Where nothing can be written the card stays in, with what is on it.
    CHECK(console.insertMemoryCard(0, (kFolder / "nowhere" / "card.mcr").string()));
    write(console, 0, 200, 0x55);
    CHECK(!console.saveMemoryCards());
    CHECK(!console.removeMemoryCard(0));
    CHECK_EQUAL(console.memoryCard(0).readSector(200)[7], 0x55);
    std::filesystem::create_directory(kFolder / "nowhere");
    CHECK(console.removeMemoryCard(0));
    CHECK(!console.memoryCard(0).inserted());
    CHECK_EQUAL(inFile(kFolder / "nowhere" / "card.mcr", 200), 0x55);
    for (const auto &entry : std::filesystem::directory_iterator(kFolder))
        CHECK(entry.path().extension() != ".new");
}

/// While a game runs, files are written a moment after the last change.
class Saving final : public Offline<> {
    public:
    std::filesystem::path path = kFolder / "running.mcr";

    protected:
    void run() override {
        const auto began = std::chrono::steady_clock::now();
        for (p_byte i = 1; i <= 8; ++i) { // for 0.8 s, never quiet for long
            write(*this, 0, 100, i);
            std::this_thread::sleep_for(100ms);
        }
        if (std::chrono::steady_clock::now() - began < 1200ms) // or the host was too busy to tell
            CHECK(!std::filesystem::exists(path));
        for (int i = 0; i < 100 && !std::filesystem::exists(path); ++i)
            std::this_thread::sleep_for(50ms);
        CHECK_EQUAL(inFile(path, 100), 8);
        write(*this, 0, 101, 9); // just before the end
    }
};

void whileRunning() {
    Saving game;
    CHECK(game.insertMemoryCard(0, game.path.string()));
    game.boot();
    CHECK_EQUAL(inFile(game.path, 101), 9);
}

} // namespace

int main() {
    std::filesystem::create_directories(kFolder);
    size();
    seeking();
    contents();
    files();
    whileRunning();
    std::filesystem::remove_all(kFolder);
}
