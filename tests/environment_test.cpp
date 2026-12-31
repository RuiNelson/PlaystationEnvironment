// Lifecycle and interrupts with the real threads running.

#include "support/Check.hpp"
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

class FrameCounter final : public PlaystationEnvironment {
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
    FrameCounter game;
    game.boot();
    CHECK(game.onCPU);
    const double seconds = std::chrono::duration<double>(game.took).count();
    CHECK(seconds > 0.98 && seconds < 1.10); // 60 frames at 59.8 Hz
}

/// Time must not pass on the console while its program is stopped.
class Stopped final : public PlaystationEnvironment {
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

class OtherInterrupts final : public PlaystationEnvironment {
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
class Masked final : public PlaystationEnvironment {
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

class Restarted final : public PlaystationEnvironment {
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

class Endless final : public PlaystationEnvironment {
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
class Keys final : public PlaystationEnvironment {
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

} // namespace

int main() {
    const Watchdog watchdog;
    frameRate();
    Stopped{}.boot();
    {
        OtherInterrupts game;
        game.boot();
        CHECK_EQUAL(game.dma, 1);
    }
    Masked{}.boot();
    restart();
    quitting();
    hotkeys();
}
