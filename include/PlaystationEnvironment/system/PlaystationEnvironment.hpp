#pragma once

#include "data_types.hpp"
#include "system/cdrom/CDROM.hpp"
#include "system/cpu/Executable.hpp"
#include "system/controllers/Controllers.hpp"
#include "system/controllers/MemoryCard.hpp"
#include "system/controllers/Pad.hpp"
#include "system/controllers/SerialPort.hpp"
#include "system/cpu/InterruptController.hpp"
#include "system/graphics/Display.hpp"
#include "system/graphics/GPU.hpp"
#include "system/gte/GTE.hpp"
#include "system/mdec/MDEC.hpp"
#include "system/memory/DMA.hpp"
#include "system/memory/SystemMemory.hpp"
#include "system/remote/RemoteAccess.hpp"
#include "system/sound/SPU.hpp"
#include "system/sound/SoundOutput.hpp"
#include "system/timing/Scheduler.hpp"
#include "system/timing/Timers.hpp"
#include "system/timing/VideoTiming.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

/**
 * @file PlaystationEnvironment.hpp
 * @brief Root object that owns a PS1's hardware.
 *
 * The CPU is not emulated. Games are written as **subclasses** of this type and
 * implement run(), which plays the part of the program on the disc.
 *
 * ```cpp
 * class MyGame final : public PlaystationEnvironment {
 *   protected:
 *     void run() override {
 *         while (!shouldQuit()) {
 *             // ... one frame of game work ...
 *             waitForInterrupt(); // returns after vSync()
 *         }
 *     }
 *     void vSync() override { ... } // vertical blank
 * };
 *
 * int main() { MyGame{}.boot(); }
 * ```
 *
 * ## Threads
 *
 *  - boot() opens the window, pumps SDL events and shows the pictures on the
 *    calling (main) thread until run() returns.
 *  - run(), vSync() and onInterrupt() execute on the **CPU thread**.
 *  - The **hardware thread** (Scheduler) keeps the clock and raises interrupts.
 *
 * ## Interrupts
 *
 * An interrupt is handled when the CPU thread calls pace() or
 * waitForInterrupt(), if I_MASK lets it through. At power-on, as the BIOS
 * leaves it, only VBlank is let through; enable the others in I_MASK
 * (1F801074h). Programs recompiled from PS1 code derive from
 * RecompiledEnvironment instead. The display is off, as after a GPU reset, until the game turns
 * it on with GP1(03h). A loop that waits for something in RAM must call pace(), or the
 * interrupt that would change it is never handled.
 *
 * The console's clock stops at each VBlank until the CPU thread handles it,
 * paces or touches a hardware register. Code stopped in a debugger therefore
 * stops the console with it.
 */
class PlaystationEnvironment {
    friend class RemoteAccess;

    public:
    explicit PlaystationEnvironment(Display::Synchronization synchronization = Display::InternalTimer,
                                    Display::Scaling         scaling         = Display::Integer);
    virtual ~PlaystationEnvironment();

    PlaystationEnvironment(const PlaystationEnvironment &)            = delete;
    PlaystationEnvironment &operator=(const PlaystationEnvironment &) = delete;

    /// Powers on, runs run() on the CPU thread and pumps SDL events on the
    /// calling (main) thread. Blocks until run() returns.
    void boot();

    /// Asks for a cold restart and waits until the new run() has started. The
    /// process stays. False if no game is running or time runs out. Not for the
    /// main thread or the CPU thread.
    bool restart(std::uint32_t timeoutMs = 5000);

    /// Asks run() to end, as closing the window does. Any thread.
    void quit();
    /// True once the host wants to quit; run() should then return.
    bool shouldQuit() const {
        return quitRequested_.load(std::memory_order_acquire);
    }

    /// Host time and VBlanks since power-on or the last restart.
    std::uint64_t gameUptimeMilliseconds() const;
    std::uint64_t gameUptimeFrames() const {
        return gameUptimeFrames_.load(std::memory_order_acquire);
    }

    /// The standard the console starts in. The game can change it through the
    /// GPU's display mode. Call before boot().
    void setVideoStandard(VideoStandard standard) {
        videoStandard_ = standard;
    }
    VideoStandard videoStandard() const {
        return videoStandard_;
    }

    // ── Host-only settings ───────────────────────────────────────────────────

    /// Runs the console's clock this many times faster; 1 is normal. Only with
    /// Display::InternalTimer, since otherwise the display sets the pace.
    void setTurboMultiplier(std::uint32_t multiplier) {
        turbo_.store(multiplier == 0 ? 1 : multiplier, std::memory_order_relaxed);
    }
    /// The window's title. Call before boot().
    void setWindowTitle(const std::string &title) {
        windowTitle_ = title;
    }
    /// Starts boot() in fullscreen.
    void setStartFullscreen(bool enabled) {
        startFullscreen_ = enabled;
    }
    /// The restart, capture and Alt/Option hotkeys, on by default. Ctrl+F for
    /// fullscreen and Ctrl+Q to quit always work. Call before boot().
    void setDebugUtilities(bool enabled) {
        debugUtilities_ = enabled;
    }
    /// The TCP port of remoteAccess(), or 0 for none. Call before boot().
    void setRemotePort(std::uint16_t port) {
        remotePort_ = port;
    }
    /// Logs a line about the console once a second.
    void setDebugLog(bool enabled) {
        debugLog_.store(enabled, std::memory_order_relaxed);
    }

    /// Input for handleOptionHotkey(). Keyboard and gamepad have fields of their
    /// own, so that their numbers cannot be confused.
    struct OptionHotkeyCode {
        enum class Source : std::uint8_t { Keyboard, Gamepad };

        Source            source        = Source::Keyboard;
        SDL_Keycode       keyboardKey   = SDLK_UNKNOWN;
        SDL_GamepadButton gamepadButton = SDL_GAMEPAD_BUTTON_INVALID;
        SDL_JoystickID    gamepadId     = 0;
    };

    // ── Subsystems ───────────────────────────────────────────────────────────
    SystemMemory &memory() {
        return memory_;
    }
    Scheduler &scheduler() {
        return scheduler_;
    }
    InterruptController &interrupts() {
        return interrupts_;
    }
    VideoTiming &videoTiming() {
        return videoTiming_;
    }
    Timers &timers() {
        return timers_;
    }
    DMA &dma() {
        return dma_;
    }
    GPU &gpu() {
        return gpu_;
    }
    Display &display() {
        return display_;
    }
    SPU &spu() {
        return spu_;
    }
    /// The disc drive. Needs the scheduler's lock, except for setting it up before boot().
    CDROM &cdrom() {
        return cdrom_;
    }
    /// Puts the disc of a CUE, BIN or ISO file in the drive. Call before boot().
    /// False when it cannot be read.
    bool loadDisc(const std::string &path) {
        auto disc = DiscImage::open(path);
        cdrom_.setDisc(disc);
        return disc != nullptr;
    }
    /// The disc in the drive, to read files from directly; null for none.
    std::shared_ptr<DiscImage> disc() const {
        const auto guard = scheduler_.lock();
        return cdrom_.disc();
    }
    /// The host's loudspeakers.
    SoundOutput &soundOutput() {
        return soundOutput_;
    }
    /// The keyboard and gamepads of the host.
    Controllers &controllers() {
        return controllers_;
    }
    /// What is plugged into controller port 0 or 1. Needs the scheduler's lock.
    Pad &pad(unsigned port) {
        return pads_[port & 1];
    }
    /// Puts a memory card in slot 0 or 1: a raw image of 128 KiB. Without such a file it
    /// is a new card, and the file is made once something is saved on it. Later changes
    /// are written to it about half a second after the last one, and when boot() ends.
    /// False when the file is something else or is in the other slot; the slot is then
    /// empty. Any time, any thread.
    bool insertMemoryCard(unsigned slot, const std::string &path);
    /// Takes the card out, with its file up to date. False when that could not be
    /// written; the card then stays.
    bool removeMemoryCard(unsigned slot);
    /// Writes changes to the files now. False when one could not be written; it is
    /// tried again later.
    bool saveMemoryCards();
    /// The card in slot 0 or 1. Needs the scheduler's lock.
    MemoryCard &memoryCard(unsigned slot) {
        return memoryCards_[slot & 1];
    }
    /// The server for tools and automatic players. It runs while boot() does.
    RemoteAccess &remoteAccess() {
        return remoteAccess_;
    }
    /// Part of the CPU: for the CPU thread only.
    GTE &gte() {
        return gte_;
    }

    protected:
    /// The program. Runs on the CPU thread; its end is the end of boot().
    virtual void run() = 0;

    /// Vertical blank, once a frame.
    virtual void vSync() {
    }
    /// Any other interrupt, already acknowledged in I_STAT. Its device may want
    /// acknowledging too, such as DICR for DMA.
    virtual void onInterrupt(Interrupt source) {
        (void)source;
    }

    /// Handles the pending interrupts: by default each goes to vSync() or
    /// onInterrupt(), VBlank first. Recompiled programs override this to enter
    /// their exception handler. Not called again before it returns.
    virtual void handleInterrupts();
    /// The CPU's own interrupt switch. Recompiled programs override this with
    /// their status register's.
    virtual bool cpuInterruptsEnabled() const {
        return true;
    }

    /// Called at power-on and at every restart, with the hardware reset and not
    /// yet running.
    virtual void onPowerOn() {
    }
    /// Called at a restart, before the hardware is reset.
    virtual void onReset() {
    }

    /// A key or gamepad button pressed with Alt/Option held, for debugging. Called on the main
    /// thread, so guard what it shares with the CPU thread.
    virtual void handleOptionHotkey(OptionHotkeyCode code) {
        (void)code;
    }

    /// Handles what is pending. Cheap when nothing is: call it from any loop,
    /// and in recompiled code at branches.
    void pace() {
        if (attention_.load(std::memory_order_acquire)) [[unlikely]]
            attend();
    }

    /// Makes the next pace() look for something to handle, for when the CPU's
    /// own interrupt switch is turned back on.
    void wakeCPU();

    /// Waits until at least one interrupt has been handled, or the host quits.
    void waitForInterrupt();

    /// Sleeps while the program cannot go on before time has passed. Loops that wait by
    /// themselves use it to tell remote access that the program has nothing to do.
    void rest(std::uint64_t nanoseconds);

    /// Puts all the hardware back to power-on. Only while the clock is stopped;
    /// boot() does it by itself.
    void resetHardware();

    /// Loads a PS-X EXE into RAM. For run(), since a restart clears RAM.
    std::optional<Executable> loadExecutable(const std::string &path) {
        return Executable::load(path, memory_);
    }

    private:
    struct RestartSignal {};

    /// The image file of a memory card.
    struct CardFile {
        std::string                           path;      ///< empty for none
        std::uint64_t                         saved = 0; ///< MemoryCard::changes() that are in it
        std::uint64_t                         seen  = 0;
        std::chrono::steady_clock::time_point since{};   ///< when seen last went up, or saving failed
        bool                                  failed = false;
    };

    // For RemoteAccess, whose thread waits as long as the given function says it may.
    using GoOn = std::function<bool()>;

    bool    waitFor(const std::function<bool()> &done, const GoOn &goOn);
    bool    setLockstep(bool enabled, const GoOn &goOn);
    bool    lockstep() const {
        return lockstep_.load(std::memory_order_acquire);
    }
    bool    stepFrame(const GoOn &goOn);
    void    letCPUFinish(const GoOn &goOn);
    Picture nextPicture(const GoOn &goOn);
    bool    copyGTE(GTE &copy, const GoOn &goOn);
    bool    pressOptionHotkey(OptionHotkeyCode code, const GoOn &goOn);
    void    handleRemoteHotkeys();
    void    serveGTE();

    void powerOn(bool isRestart);
    void powerOff();
    void onVBlank();
    void plugPads();
    bool saveMemoryCard(unsigned slot);
    void saveSettledMemoryCards();
    void updateSpeed();
    void logStatus();
    void handleKey(const SDL_KeyboardEvent &key);
    bool attend();
    void throwIfRestartRequested() const {
        if (restartRequested_.load(std::memory_order_acquire))
            throw RestartSignal{};
    }
    std::uint64_t requestRestart();
    void          reportCPUStarted();
    static int    cpuThreadEntry(void *data);

    // Declaration order is construction order.
    Scheduler           scheduler_;
    SystemMemory        memory_;
    InterruptController interrupts_;
    VideoTiming         videoTiming_;
    Timers              timers_;
    DMA                 dma_;
    GPU                 gpu_;
    Display             display_;
    SPU                 spu_;
    CDROM               cdrom_;
    MDEC                mdec_;
    SoundOutput         soundOutput_;
    GTE                 gte_;
    Controllers         controllers_;
    std::array<Pad, 2>  pads_;
    std::array<MemoryCard, 2> memoryCards_;
    std::array<CardFile, 2>   cardFiles_;
    std::mutex                cardFilesMutex_; ///< taken before the scheduler's lock
    SerialPort          serialPort_;
    double              speed_          = 1; ///< of the clock, against the console's
    std::uint32_t       padsConfigured_ = 0; ///< Controllers::configurationGeneration() they follow

    VideoStandard              videoStandard_ = VideoStandard::NTSC;
    std::atomic<std::uint32_t> turbo_{1};
    std::string                windowTitle_     = "PlayStation";
    bool                       startFullscreen_ = false;
    bool                       debugUtilities_  = true;
    std::atomic<bool>          debugLog_{false};
    std::uint64_t              nextLogNS_ = 0;

    SDL_Thread       *cpuThread_ = nullptr;
    std::atomic<bool> cpuDone_{false};
    std::atomic<bool> quitRequested_{false};
    std::atomic<bool> restartRequested_{false};
    std::atomic<bool> bootRunning_{false};

    /// Something waits for the CPU thread: an interrupt, a held clock or a restart.
    std::atomic<bool>          attention_{false};
    std::atomic<std::uint32_t> wakeGeneration_{0};
    std::atomic<bool>          handlingInterrupts_{false}; ///< only the CPU thread sets it
    std::atomic<bool>          resting_{false};            ///< it waits for an interrupt, or in rest()

    mutable std::mutex                    restartMutex_;
    std::condition_variable               restartCondition_;
    std::uint64_t                         restartRequestedGeneration_ = 0;
    std::uint64_t                         restartStartedGeneration_   = 0;
    std::uint64_t                         restartingGeneration_       = 0;
    std::chrono::steady_clock::time_point gameStartedAt_{std::chrono::steady_clock::now()};
    std::atomic<std::uint64_t>            gameUptimeFrames_{0};

    // Remote access
    std::atomic<std::thread::id>  cpuThreadId_{};
    std::atomic<bool>             lockstep_{false}; ///< the clock stops at every VBlank
    std::mutex                    remoteMutex_;     ///< of what follows; the last lock to take
    std::condition_variable       frameCondition_;  ///< notified at VBlank
    std::mutex                    frameMutex_;      ///< waitFor()'s, for that
    Picture                       picture_;         ///< as asked for, or of the last frame in lockstep
    std::atomic<bool>             pictureWanted_{false};
    std::atomic<bool>             gteWanted_{false};
    GTE                           gteCopy_;
    std::vector<OptionHotkeyCode> hotkeys_; ///< for the main thread
    std::atomic<std::uint32_t>    hotkeysHandled_{0};
    std::uint16_t                 remotePort_ = RemoteAccess::kDefaultPort;
    RemoteAccess                  remoteAccess_{*this}; ///< last, so that it goes first
};
