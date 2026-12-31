// Lifecycle and interrupts with the real threads running.

#include "support/Check.hpp"
#include "support/TestDisc.hpp"
#include "support/Offline.hpp"
#include "system/PlaystationEnvironment.hpp"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <thread>

using namespace std::chrono_literals;

namespace {

/// Ends the test when something that should happen does not.
class Watchdog {
    public:
    Watchdog() : thread_([this] {
        for (int i = 0; i < 300 && !done_; ++i)
            std::this_thread::sleep_for(100ms);
        if (!done_) {
            std::cerr << "stuck\n";
            std::_Exit(1);
        }
    }) {
    }
    ~Watchdog() {
        done_ = true;
        thread_.join();
    }

    private:
    std::atomic<bool> done_{false};
    std::thread       thread_;
};

class FrameCounter final : public Offline<> {
    public:
    std::chrono::steady_clock::duration took{};
    int                                 frames  = 0;
    bool                                onCPU   = true;

    protected:
    void run() override {
        cpu_ = std::this_thread::get_id();
        waitForInterrupt();
        const auto began = std::chrono::steady_clock::now();
        const int  first = frames;
        while (frames < first + 60)
            waitForInterrupt();
        took = std::chrono::steady_clock::now() - began;
        CHECK(gameUptimeFrames() >= 61);
        CHECK(gameUptimeMilliseconds() >= 1000);
    }
    void vSync() override {
        ++frames;
        onCPU = onCPU && std::this_thread::get_id() == cpu_;
    }

    private:
    std::thread::id cpu_;
};

void frameRate() {
    // 60 frames at 59.8 Hz. Never faster; slower only while the host is too busy, which it
    // is not every time.
    double seconds = 0;
    for (int attempt = 0; attempt < 5 && (attempt == 0 || seconds >= 1.10); ++attempt) {
        FrameCounter game;
        game.boot();
        CHECK(game.onCPU);
        seconds = std::chrono::duration<double>(game.took).count();
        CHECK(seconds > 0.98);
    }
    CHECK(seconds < 1.10);
}

/// Time must not pass on the console while its program is stopped.
class Stopped final : public Offline<> {
    protected:
    void run() override {
        waitForInterrupt();
        const auto before = gameUptimeFrames();
        std::this_thread::sleep_for(300ms); // as at a breakpoint
        CHECK(gameUptimeFrames() <= before + 1);
        // Reading a register is enough to go on, without pace().
        const auto stopped = gameUptimeFrames();
        while (gameUptimeFrames() < stopped + 3)
            memory().readWord(0x1F801070);
    }
};

class OtherInterrupts final : public Offline<> {
    public:
    int  timers = 0;
    int  dma    = 0;
    bool nested = false;

    protected:
    void run() override {
        memory().writeWord(0x1F801074, 0x48); // counter 2 and DMA, no VBlank
        memory().writeWord(0x1F801128, 10'000);
        memory().writeWord(0x1F801124, 0x58);
        while (timers < 20)
            waitForInterrupt();
        memory().writeWord(0x1F801124, 0);
        memory().writeWord(0x1F8010F0, 0x08000000);
        memory().writeWord(0x1F8010F4, 0x00C00000);
        memory().writeWord(0x1F8010E0, 0x1000);
        memory().writeWord(0x1F8010E4, 16);
        memory().writeWord(0x1F8010E8, 0x11000002);
        while (dma == 0) // a busy wait, with nothing but pace()
            pace();
    }
    void vSync() override {
        CHECK(false);
    }
    void onInterrupt(Interrupt source) override {
        CHECK(!inside_);
        inside_ = true;
        pace(); // must not come back in here
        if (source == Interrupt::Timer2)
            ++timers;
        else if (source == Interrupt::DMA)
            ++dma;
        inside_ = false;
    }

    private:
    bool inside_ = false;
};

/// The CPU's own switch holds interrupts back without losing them.
class Masked final : public Offline<> {
    public:
    int frames = 0;

    protected:
    void run() override {
        const auto until = [this](std::uint64_t frame) {
            while (gameUptimeFrames() < frame)
                pace();
        };
        enabled_ = false;
        until(3);
        CHECK_EQUAL(frames, 0);
        enabled_ = true;
        pace();
        CHECK_EQUAL(frames, 1);
    }
    void vSync() override {
        ++frames;
    }
    bool cpuInterruptsEnabled() const override {
        return enabled_;
    }

    private:
    bool enabled_ = true;
};

class Restarted final : public Offline<> {
    public:
    std::atomic<int> runs{0};
    int              resets = 0;
    int              powers = 0;

    protected:
    void run() override {
        CHECK_EQUAL(memory().readWord(0x80010000), 0u);
        memory().writeWord(0x80010000, 1);
        if (++runs == 3)
            return;
        while (!shouldQuit()) // the restart leaves this by exception
            waitForInterrupt();
        CHECK(false);
    }
    void onReset() override {
        ++resets;
    }
    void onPowerOn() override {
        ++powers;
    }
};

void restart() {
    Restarted game;
    CHECK(!game.restart(10)); // nothing is running
    std::thread other([&game] {
        while (game.runs < 1)
            std::this_thread::sleep_for(1ms);
        CHECK(game.restart());
        while (game.runs < 2)
            std::this_thread::sleep_for(1ms);
        CHECK(game.restart());
    });
    game.boot();
    other.join();
    CHECK_EQUAL(game.runs.load(), 3);
    CHECK_EQUAL(game.resets, 2);
    CHECK_EQUAL(game.powers, 3);
}

class Endless final : public Offline<> {
    public:
    std::atomic<bool> started{false};

    protected:
    void run() override {
        started = true;
        while (!shouldQuit())
            waitForInterrupt();
    }
};

void quitting() {
    Endless     game;
    std::thread other([&game] {
        while (!game.started)
            std::this_thread::sleep_for(1ms);
        game.quit();
    });
    game.boot();
    other.join();
}

/// Keys as SDL would deliver them: captures, the debug hook, restart and quit.
class Keys final : public Offline<> {
    public:
    std::atomic<int> runs{0};
    std::atomic<int> hotkeys{0};

    protected:
    void run() override {
        const auto until = [this](const auto &condition) {
            while (!condition())
                waitForInterrupt();
        };
        if (++runs == 1) {
            waitForInterrupt();
            waitForInterrupt();
            press(SDLK_P, SDL_KMOD_LCTRL);
            press(SDLK_S, SDL_KMOD_LCTRL);
            until([] { return std::filesystem::exists("screenshot_000.png") && std::filesystem::exists("vram_000.png"); });
            press(SDLK_X, SDL_KMOD_LALT);
            until([this] { return hotkeys == 1; });
            press(SDLK_R, SDL_KMOD_LCTRL);
            until([] { return false; });
        }
        press(SDLK_Q, SDL_KMOD_LCTRL);
        until([this] { return shouldQuit(); });
    }
    void handleOptionHotkey(OptionHotkeyCode code) override {
        CHECK(code.source == OptionHotkeyCode::Source::Keyboard);
        CHECK(code.keyboardKey == SDLK_X);
        ++hotkeys;
    }

    private:
    static void press(SDL_Keycode key, SDL_Keymod modifier) {
        SDL_Event event{};
        event.type    = SDL_EVENT_KEY_DOWN;
        event.key.key = key;
        event.key.mod = modifier;
        CHECK(SDL_PushEvent(&event));
    }
};

void hotkeys() {
    std::filesystem::remove("screenshot_000.png");
    std::filesystem::remove("vram_000.png");
    Keys game;
    game.boot();
    CHECK_EQUAL(game.runs.load(), 2);
    CHECK_EQUAL(game.hotkeys.load(), 1);
    CHECK(std::filesystem::file_size("vram_000.png") > 100);
}

/// Reads from a disc by its interrupts, while an audio track is read for the
/// loudspeakers and the pads and the display go on.
class DiscGame final : public Offline<> {
    public:
    int         sectors = 0;
    int         reports = 0;
    std::string failure;

    protected:
    static constexpr p_word kDrive = 0x1F801800;

    void send(std::initializer_list<p_byte> command) {
        answered_ = 0;
        memory().writeByte(kDrive, 0);
        for (const p_byte *byte = command.begin() + 1; byte != command.end(); ++byte)
            memory().writeByte(kDrive + 2, *byte);
        memory().writeByte(kDrive + 1, *command.begin());
    }
    bool wait(unsigned interrupt) {
        for (int i = 0; i < 300 && answered_ != interrupt && failure.empty(); ++i)
            waitForInterrupt();
        if (answered_ != interrupt)
            failure = failure.empty() ? "no answer" : failure;
        return failure.empty();
    }
    void onInterrupt(Interrupt source) override {
        if (source != Interrupt::CDROM)
            return;
        memory().writeByte(kDrive, 1);
        const unsigned interrupt = memory().readByte(kDrive + 3) & 7;
        if (interrupt == 5)
            failure = "error";
        if (interrupt == 1 && reading_) {
            memory().writeByte(kDrive, 0);
            memory().writeByte(kDrive + 3, 0x80);
            const p_word at = static_cast<p_word>(sectors++) * 2048;
            memory().writeWord(0x1F8010B0, 0x00100000 + at);
            memory().writeWord(0x1F8010B4, 512);
            memory().writeWord(0x1F8010B8, 0x11000000);
            while ((memory().readWord(0x1F8010B8) & 0x01000000) != 0) {
            }
            for (p_word i = 0; at + i < 5000 && i < 2048; ++i)
                if (memory().readByte(0x80100000 + at + i) != TestDisc::numberAt(at + i))
                    failure = "wrong data";
            memory().writeByte(kDrive, 1);
        } else if (interrupt == 1) {
            ++reports;
        }
        answered_ = interrupt;
        memory().writeByte(kDrive + 3, 7);
    }
    void run() override {
        const auto image = disc();
        if (image->readFile("NUMBERS.BIN")->size() != 5000)
            failure = "no file";
        memory().writeWord(0x1F801074, 0x5);
        memory().writeWord(0x1F8010F0, 0x8000);
        memory().writeByte(kDrive, 1);
        memory().writeByte(kDrive + 2, 0x1F);
        send({0x0E, 0x80});
        if (!wait(3))
            return;
        send({0x02, 0x00, 0x02, 0x25});
        if (!wait(3))
            return;
        reading_ = true;
        send({0x06});
        while (sectors < 3 && wait(1))
            answered_ = 0;
        reading_ = false;
        send({0x09});
        if (!wait(2))
            return;
        memory().writeHalf(0x1F801D80, 0x0100); // hardly to be heard
        memory().writeHalf(0x1F801DB0, 0x0100);
        memory().writeHalf(0x1F801DAA, 0xC001);
        send({0x0E, 0x04});
        if (!wait(3))
            return;
        send({0x03, 0x03});
        while (reports < 5 && failure.empty())
            waitForInterrupt();
    }

    private:
    std::atomic<unsigned> answered_{0};
    std::atomic<bool>     reading_{false};
};

void discGame() {
    const auto folder = TestDisc::temporaryFolder();
    DiscGame   game;
    CHECK(!game.loadDisc((folder / "none.cue").string()));
    CHECK(game.loadDisc(TestDisc::make(folder)));
    std::filesystem::remove_all(folder);
    // So the drive waits for each sector to be taken. A console does not, and on a busy
    // host one could be missed.
    game.cdrom().setFastLoading(2);
    game.boot();
    if (!game.failure.empty())
        std::cerr << game.failure << '\n';
    CHECK(game.failure.empty());
    CHECK(game.sectors >= 3);
    CHECK(game.reports >= 5);
}

} // namespace

/// Plays pictures as a video player does, each part asked for in the interrupt that
/// ends the one before.
class PictureDecoder final : public Offline<> {
    public:
    static constexpr p_word kParts = 10, kPictures = 5;
    p_word                  parts  = 0;

    protected:
    void run() override {
        constexpr p_word kInput = 0x100000, kWords = 32 * 15; // grey blocks of 15 bits, 4 of 6 with pixels
        for (p_word i = 0; i < kWords; ++i)
            memory().writeWord(0x80000000 + kInput + 4 * i, 0xFE000000);
        memory().writeWord(0x1F801074, memory().readWord(0x1F801074) | 8);
        memory().writeWord(0x1F8010F0, 0x88);
        memory().writeWord(0x1F8010F4, 0x00820000);
        for (p_word picture = 1; picture <= kPictures; ++picture) {
            memory().writeWord(0x1F801824, 0x80000000);
            memory().writeWord(0x1F801824, 0x60000000);
            memory().writeWord(0x1F801820, 0x38000000 | kWords);
            memory().writeWord(0x1F801080, kInput);
            memory().writeWord(0x1F801084, kWords / 32 << 16 | 32);
            memory().writeWord(0x1F801088, 0x01000201);
            next();
            while (parts < picture * kParts)
                waitForInterrupt();
            CHECK_EQUAL(memory().readWord(0x1F801824) >> 29, 4u);
            CHECK_EQUAL(memory().readWord(0x80000000 + kOutput + 4 * (kParts * kPart * 32 - 1)), 0x42104210u);
        }
    }
    void onInterrupt(Interrupt source) override {
        if (source != Interrupt::DMA)
            return Offline::onInterrupt(source);
        memory().writeWord(0x1F8010F4, 0x02820000);
        if (++parts % kParts != 0)
            next();
    }

    private:
    static constexpr p_word kOutput = 0x140000, kPart = 32; // blocks of 32 words

    void next() {
        memory().writeWord(0x1F801090, kOutput + parts % kParts * kPart * 128);
        memory().writeWord(0x1F801094, kPart << 16 | 32);
        memory().writeWord(0x1F801098, 0x01000200);
    }
};

int main() {
    const Watchdog watchdog;
    discGame();
    frameRate();
    Stopped{}.boot();
    {
        OtherInterrupts game;
        game.boot();
        CHECK_EQUAL(game.dma, 1);
    }
    Masked{}.boot();
    {
        PictureDecoder game;
        game.boot();
        CHECK_EQUAL(game.parts, PictureDecoder::kParts * PictureDecoder::kPictures);
    }
    restart();
    quitting();
    hotkeys();
}
