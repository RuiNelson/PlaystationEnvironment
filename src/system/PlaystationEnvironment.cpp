/**
 * @file PlaystationEnvironment.cpp
 * @brief Root environment: lifecycle, threads and interrupt delivery.
 */

#include "system/PlaystationEnvironment.hpp"

#include "system/graphics/Capture.hpp"
#include "util/Logger.hpp"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

PlaystationEnvironment::PlaystationEnvironment(Display::Synchronization synchronization, Display::Scaling scaling)
    : memory_(scheduler_), videoTiming_(scheduler_), timers_(scheduler_, videoTiming_, interrupts_),
      dma_(scheduler_, memory_, interrupts_), gpu_(videoTiming_, interrupts_),
      display_(scheduler_, synchronization, scaling), spu_(scheduler_, interrupts_),
      cdrom_(scheduler_, interrupts_), mdec_(scheduler_, dma_),
      pads_{Pad([this] { return controllers_.state(0); }), Pad([this] { return controllers_.state(1); })},
      serialPort_(scheduler_, interrupts_) {
    memory_.mapDevice(InterruptController::kBase, InterruptController::kSize, interrupts_);
    memory_.mapDevice(Timers::kBase, Timers::kSize, timers_);
    memory_.mapDevice(DMA::kBase, DMA::kSize, dma_);
    memory_.mapDevice(GPU::kBase, GPU::kSize, gpu_);
    dma_.setDevice(DMA::Channel::GPU, &gpu_);
    memory_.mapDevice(SPU::kBase, SPU::kSize, spu_);
    dma_.setDevice(DMA::Channel::SPU, &spu_);
    memory_.mapDevice(CDROM::kBase, CDROM::kSize, cdrom_);
    dma_.setDevice(DMA::Channel::CDROM, &cdrom_);
    memory_.mapDevice(MDEC::kBase, MDEC::kSize, mdec_);
    dma_.setDevice(DMA::Channel::MDECIn, &mdec_);
    dma_.setDevice(DMA::Channel::MDECOut, &mdec_);
    spu_.setDiscInput([this] { return cdrom_.nextSound(); });
    cdrom_.setSoundHook([this] { spu_.update(); });
    spu_.setOutput([this](std::span<const StereoSample> samples) { soundOutput_.play(samples, speed_); });
    memory_.mapDevice(SerialPort::kBase, SerialPort::kSize, serialPort_);
    for (unsigned port = 0; port < 2; ++port) {
        serialPort_.attach(port, pads_[port]);
        serialPort_.attach(port, memoryCards_[port]);
        pads_[port].setMotorHandler([this, port](bool small, p_byte large) { controllers_.rumble(port, small, large); });
    }
    // A register access shows that the CPU thread is not stopped at VBlank.
    memory_.setAccessHook([this] {
        if (scheduler_.held(Scheduler::HoldInterrupt) && cpuThreadId_.load() == std::this_thread::get_id())
            scheduler_.release(Scheduler::HoldInterrupt);
    });
    interrupts_.setPendingHandler([this] { wakeCPU(); });
    videoTiming_.setVBlankHandler([this] { onVBlank(); });
}

PlaystationEnvironment::~PlaystationEnvironment() {
    if (cpuThread_)
        SDL_WaitThread(cpuThread_, nullptr);
    powerOff();
    saveMemoryCards();
}

// ── Lifecycle ────────────────────────────────────────────────────────────────

void PlaystationEnvironment::boot() {
    quitRequested_.store(false, std::memory_order_release);
    restartRequested_.store(false, std::memory_order_release);
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
        Logger::log("[PSE] no video: %s", SDL_GetError());
    else if (display_.open(windowTitle_) && startFullscreen_)
        display_.setFullscreen(true);
    bool cursorWasVisible = true;
    controllers_.open();
    soundOutput_.open();
    bootRunning_.store(true, std::memory_order_release);
    powerOn(false);
    remoteAccess_.start(remotePort_);

    for (bool runAgain = true; runAgain;) {
        cpuDone_.store(false, std::memory_order_release);
        cpuThread_ = SDL_CreateThread(cpuThreadEntry, "CPU", this);
        if (!cpuThread_) {
            Logger::log("[PSE] could not create the CPU thread: %s", SDL_GetError());
            break;
        }

        constexpr std::uint64_t kPatienceMs = 500;
        std::uint64_t           quitAt      = 0;
        while (!cpuDone_.load(std::memory_order_acquire)) {
            SDL_Event event;
            controllers_.update();
            saveSettledMemoryCards();
            handleRemoteHotkeys();
            if (SDL_WaitEventTimeout(&event, 2)) {
                switch (event.type) {
                    case SDL_EVENT_QUIT:     quit(); break;
                    case SDL_EVENT_KEY_DOWN: handleKey(event.key); break;
                    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
                        if (debugUtilities_ && (SDL_GetModState() & SDL_KMOD_ALT) != 0)
                            handleOptionHotkey(OptionHotkeyCode{
                                .source        = OptionHotkeyCode::Source::Gamepad,
                                .gamepadButton = static_cast<SDL_GamepadButton>(event.gbutton.button),
                                .gamepadId     = event.gbutton.which,
                            });
                        break;
                    case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
                        cursorWasVisible = SDL_CursorVisible();
                        SDL_HideCursor();
                        break;
                    case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
                        if (cursorWasVisible)
                            SDL_ShowCursor();
                        break;
                    default: break;
                }
            }
            if (!shouldQuit())
                continue;
            if (quitAt == 0)
                quitAt = SDL_GetTicks();
            if (SDL_GetTicks() - quitAt > kPatienceMs) {
                // run() does not look at shouldQuit(), as a recompiled main
                // loop will not. Its thread cannot be stopped from outside, and
                // returning from main() with it running would destroy the
                // hardware under it, so end the process here.
                saveMemoryCards();
                Logger::flush();
                std::_Exit(0);
            }
        }
        SDL_WaitThread(cpuThread_, nullptr);
        cpuThread_ = nullptr;

        runAgain = false;
        if (!shouldQuit()) {
            const std::lock_guard guard(restartMutex_);
            if (restartRequested_.exchange(false, std::memory_order_acq_rel)) {
                restartingGeneration_ = restartRequestedGeneration_;
                runAgain              = true;
            }
        }
        if (runAgain) {
            powerOff();
            powerOn(true);
        }
    }

    {
        // Remote access may be waiting for a restart.
        const std::lock_guard guard(restartMutex_);
        bootRunning_.store(false, std::memory_order_release);
    }
    restartCondition_.notify_all();
    remoteAccess_.stop();
    powerOff();
    saveMemoryCards();
    soundOutput_.close();
    controllers_.close();
    display_.close();
    if (cursorWasVisible)
        SDL_ShowCursor();
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

void PlaystationEnvironment::powerOn(bool isRestart) {
    {
        const std::lock_guard guard(restartMutex_);
        gameStartedAt_ = std::chrono::steady_clock::now();
    }
    gameUptimeFrames_.store(0, std::memory_order_release);
    if (isRestart)
        onReset();
    resetHardware();
    onPowerOn();
    updateSpeed();
    scheduler_.start();
}

void PlaystationEnvironment::resetHardware() {
    scheduler_.reset();
    const auto guard = scheduler_.lock();
    memory_.reset();
    interrupts_.reset();
    videoTiming_.reset(videoStandard_);
    timers_.reset();
    dma_.reset();
    gpu_.reset(videoStandard_);
    gte_.reset();
    spu_.reset();
    cdrom_.setRegion(videoStandard_ == VideoStandard::PAL ? 'E' : 'A');
    cdrom_.reset();
    mdec_.reset();
    serialPort_.reset();
    controllers_.clearRemoteState();
    controllers_.advanceFrame(0);
    plugPads();
    for (MemoryCard &card : memoryCards_)
        card.reset();
    interrupts_.setMask(interruptBit(Interrupt::VBlank));
    attention_.store(false, std::memory_order_release);
    handlingInterrupts_ = false;
    lockstep_           = false;
    resting_            = false;
}

void PlaystationEnvironment::powerOff() {
    scheduler_.stop();
}

void PlaystationEnvironment::handleKey(const SDL_KeyboardEvent &key) {
    if (key.repeat)
        return;
    /// The first PREFIX_NNN.png that does not exist yet.
    const auto save = [](Image image, const char *prefix) {
        char path[64];
        for (int number = 0; number < 1000; ++number) {
            std::snprintf(path, sizeof path, "%s_%03d.png", prefix, number);
            if (!std::filesystem::exists(path)) {
                image.printToPNG(path);
                Logger::log("[capture] %s", path);
                return;
            }
        }
    };
    if ((key.mod & SDL_KMOD_CTRL) != 0) {
        switch (key.key) {
#ifndef __PROSPERO__ // the console's one output is always fullscreen
            case SDLK_F: display_.setFullscreen(!display_.fullscreen()); return;
#endif
            case SDLK_Q: quit(); return;
            default: break;
        }
        if (!debugUtilities_)
            return;
        switch (key.key) {
            case SDLK_R: requestRestart(); break;
            case SDLK_P: save(pictureImage(display_.shown()), "screenshot"); break;
            case SDLK_S: {
                const Image image = [this] {
                    const auto guard = scheduler_.lock();
                    return vramImage(gpu_);
                }();
                save(image, "vram");
                break;
            }
            default: break;
        }
    } else if (debugUtilities_ && (key.mod & SDL_KMOD_ALT) != 0 && key.key != SDLK_LALT && key.key != SDLK_RALT) {
        handleOptionHotkey(OptionHotkeyCode{.source = OptionHotkeyCode::Source::Keyboard, .keyboardKey = key.key});
    }
}

void PlaystationEnvironment::quit() {
    quitRequested_.store(true, std::memory_order_release);
    wakeCPU();
}

std::uint64_t PlaystationEnvironment::requestRestart() {
    std::uint64_t generation = 0;
    {
        const std::lock_guard guard(restartMutex_);
        if (!bootRunning_.load(std::memory_order_acquire) || shouldQuit())
            return 0;
        if (!restartRequested_.exchange(true, std::memory_order_acq_rel))
            ++restartRequestedGeneration_;
        generation = restartRequestedGeneration_;
    }
    wakeCPU();
    return generation;
}

bool PlaystationEnvironment::restart(std::uint32_t timeoutMs) {
    const std::uint64_t generation = requestRestart();
    if (generation == 0)
        return false;
    std::unique_lock guard(restartMutex_);
    restartCondition_.wait_for(guard, std::chrono::milliseconds(timeoutMs), [&] {
        return restartStartedGeneration_ >= generation || !bootRunning_.load(std::memory_order_acquire);
    });
    return restartStartedGeneration_ >= generation;
}

void PlaystationEnvironment::reportCPUStarted() {
    const std::lock_guard guard(restartMutex_);
    if (restartingGeneration_ != 0) {
        restartStartedGeneration_ = std::max(restartStartedGeneration_, restartingGeneration_);
        restartingGeneration_     = 0;
        restartCondition_.notify_all();
    }
}

int PlaystationEnvironment::cpuThreadEntry(void *data) {
    auto *self         = static_cast<PlaystationEnvironment *>(data);
    self->cpuThreadId_ = std::this_thread::get_id();
    self->reportCPUStarted();
    try {
        self->run();
    } catch (const RestartSignal &) {
        // boot() waits for this thread before it resets anything.
    }
    self->cpuDone_.store(true, std::memory_order_release);
    return 0;
}

std::uint64_t PlaystationEnvironment::gameUptimeMilliseconds() const {
    const std::lock_guard guard(restartMutex_);
    const auto            elapsed = std::chrono::steady_clock::now() - gameStartedAt_;
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count());
}

// ── Interrupts ───────────────────────────────────────────────────────────────

void PlaystationEnvironment::wakeCPU() {
    attention_.store(true, std::memory_order_release);
    wakeGeneration_.fetch_add(1, std::memory_order_release);
    wakeGeneration_.notify_all();
}

void PlaystationEnvironment::onVBlank() {
    gameUptimeFrames_.fetch_add(1, std::memory_order_release);
    if (scheduler_.running() && interrupts_.enabled(Interrupt::VBlank))
        scheduler_.hold(Scheduler::HoldInterrupt);
    interrupts_.raise(Interrupt::VBlank);
    // Also when the last one is still pending: the clock is held again.
    wakeCPU();
    updateSpeed();
    controllers_.advanceFrame(gameUptimeFrames());
    if (controllers_.configurationGeneration() != padsConfigured_)
        plugPads();
    for (unsigned port = 0; port < 2; ++port) {
        if (controllers_.takeAnalogPress(port))
            pads_[port].pressAnalog();
        controllers_.setStickAsDirections(port, !pads_[port].analog());
    }
    display_.submit(gpu_);
    if (lockstep() || pictureWanted_.load(std::memory_order_acquire)) {
        const std::lock_guard guard(remoteMutex_);
        gpu_.compose(picture_);
        pictureWanted_.store(false, std::memory_order_release);
    }
    if (lockstep())
        scheduler_.hold(Scheduler::HoldLockstep);
    frameCondition_.notify_all();
    if (debugLog_.load(std::memory_order_relaxed) && SDL_GetTicksNS() >= nextLogNS_)
        logStatus();
}

/// Pads as the configuration has them, just plugged in.
void PlaystationEnvironment::plugPads() {
    padsConfigured_                 = controllers_.configurationGeneration();
    const ControlsConfigStore store = controllers_.configuration();
    for (unsigned port = 0; port < 2; ++port) {
        const PlayerConfiguration &player = port == 0 ? store.player1 : store.player2;
        pads_[port].setKind(player.pad);
        pads_[port].reset();
        if (player.analogAtStart)
            pads_[port].pressAnalog();
    }
}

// ── Memory cards ─────────────────────────────────────────────────────────────

bool PlaystationEnvironment::insertMemoryCard(unsigned slot, const std::string &path) {
    if (!removeMemoryCard(slot))
        return false;
    slot &= 1;
    const std::lock_guard guard(cardFilesMutex_);
    std::error_code       error;
    const auto            canonical = [&error](const std::string &name) { return std::filesystem::weakly_canonical(name, error); };
    if (const std::string &other = cardFiles_[slot ^ 1].path; !other.empty() && canonical(other) == canonical(path)) {
        Logger::log("[card] %s is in the other slot", path.c_str());
        return false;
    }
    auto image = MemoryCard::load(path);
    if (!image) {
        if (std::filesystem::exists(path, error) || error) {
            Logger::log("[card] %s is not a memory card image of 128 KiB, or cannot be read", path.c_str());
            return false;
        }
        image = MemoryCard::formatted();
    }
    const auto lock = scheduler_.lock();
    memoryCards_[slot].insert(std::move(*image));
    const std::uint64_t changes = memoryCards_[slot].changes();
    cardFiles_[slot]            = CardFile{.path = path, .saved = changes, .seen = changes};
    return true;
}

bool PlaystationEnvironment::removeMemoryCard(unsigned slot) {
    slot &= 1;
    const std::lock_guard guard(cardFilesMutex_);
    MemoryCard           &card = memoryCards_[slot];
    MemoryCard::Image     image;
    {
        const auto lock = scheduler_.lock();
        if (!cardFiles_[slot].path.empty() && card.changes() != cardFiles_[slot].saved)
            image = card.image();
        card.remove(); // so that no more is saved on it
    }
    if (!image.empty() && !MemoryCard::save(cardFiles_[slot].path, image)) {
        Logger::log("[card] cannot write %s; the card stays in", cardFiles_[slot].path.c_str());
        const auto lock = scheduler_.lock();
        card.insert(std::move(image));
        return false;
    }
    cardFiles_[slot] = {};
    return true;
}

/// Writes one if it has changed. Needs cardFilesMutex_, and not the scheduler's lock:
/// the console goes on while the file is written.
bool PlaystationEnvironment::saveMemoryCard(unsigned slot) {
    CardFile &file = cardFiles_[slot];
    if (file.path.empty() || memoryCards_[slot].changes() == file.saved)
        return true;
    MemoryCard::Image image;
    std::uint64_t     changes = 0;
    {
        const auto lock = scheduler_.lock();
        image           = memoryCards_[slot].image();
        changes         = memoryCards_[slot].changes();
    }
    if (MemoryCard::save(file.path, image)) {
        file.saved  = changes;
        file.failed = false;
        return true;
    }
    if (!file.failed)
        Logger::log("[card] cannot write %s; trying again", file.path.c_str());
    file.failed = true;
    file.since  = std::chrono::steady_clock::now();
    return false;
}

bool PlaystationEnvironment::saveMemoryCards() {
    const std::lock_guard guard(cardFilesMutex_);
    const bool            first = saveMemoryCard(0), second = saveMemoryCard(1);
    return first && second;
}

/// Saves the cards that nothing has been written to for a moment, so that a file has
/// all of what a program saves or nothing of it.
void PlaystationEnvironment::saveSettledMemoryCards() {
    using namespace std::chrono_literals;
    const std::unique_lock guard(cardFilesMutex_, std::try_to_lock);
    if (!guard)
        return;
    for (unsigned slot = 0; slot < 2; ++slot) {
        CardFile           &file    = cardFiles_[slot];
        const std::uint64_t changes = memoryCards_[slot].changes();
        if (file.path.empty() || changes == file.saved)
            continue;
        const auto now = std::chrono::steady_clock::now();
        if (changes != file.seen) {
            file.seen  = changes;
            file.since = now;
        } else if (now - file.since >= (file.failed ? 5000ms : 500ms)) {
            saveMemoryCard(slot);
        }
    }
}

void PlaystationEnvironment::updateSpeed() {
    const bool timer = display_.synchronization() == Display::InternalTimer;
    speed_ = timer ? turbo_.load(std::memory_order_relaxed) : display_.clockFactor(videoTiming_.frameRate());
    scheduler_.setSpeed(speed_);
}

void PlaystationEnvironment::logStatus() {
    nextLogNS_                  = SDL_GetTicksNS() + 1'000'000'000;
    const GPU::DisplayArea area = gpu_.displayArea();
    Logger::log("[PSE] t=%llus frame=%llu I_STAT=%03X I_MASK=%03X GPUSTAT=%08X display=%u,%u %ux%u%s",
                static_cast<unsigned long long>(gameUptimeMilliseconds() / 1000),
                static_cast<unsigned long long>(gameUptimeFrames()), static_cast<unsigned>(interrupts_.status()),
                static_cast<unsigned>(interrupts_.mask()), static_cast<unsigned>(gpu_.status()), area.x, area.y,
                area.width, area.height, area.enabled ? "" : " off");
}

bool PlaystationEnvironment::attend() {
    attention_.store(false, std::memory_order_release);
    throwIfRestartRequested();
    serveGTE();
    if (scheduler_.held(Scheduler::HoldInterrupt)) {
        const auto guard = scheduler_.lock();
        scheduler_.release(Scheduler::HoldInterrupt);
    }
    if (interrupts_.pending() == 0 || handlingInterrupts_)
        return false;
    if (!cpuInterruptsEnabled()) {
        attention_.store(true, std::memory_order_release); // look again next time
        return false;
    }
    handlingInterrupts_ = true;
    struct Reset { // also when a restart leaves the handler by exception
        std::atomic<bool> &flag;
        ~Reset() {
            flag = false;
        }
    } reset{handlingInterrupts_};
    handleInterrupts();
    // One that arrived, or that the handler was in the way of, meanwhile.
    if (interrupts_.pending() != 0)
        attention_.store(true, std::memory_order_release);
    return true;
}

void PlaystationEnvironment::handleInterrupts() {
    while (const p_word pending = interrupts_.pending()) {
        const auto source = static_cast<Interrupt>(std::countr_zero(pending));
        {
            const auto guard = scheduler_.lock();
            interrupts_.acknowledge(source);
        }
        if (source == Interrupt::VBlank)
            vSync();
        else
            onInterrupt(source);
    }
}

void PlaystationEnvironment::waitForInterrupt() {
    for (;;) {
        const std::uint32_t seen = wakeGeneration_.load(std::memory_order_acquire);
        if (attend() || shouldQuit())
            return;
        resting_.store(true, std::memory_order_release);
        wakeGeneration_.wait(seen, std::memory_order_acquire);
        resting_.store(false, std::memory_order_release);
    }
}

void PlaystationEnvironment::rest(std::uint64_t nanoseconds) {
    resting_.store(true, std::memory_order_release);
    SDL_DelayNS(nanoseconds);
    resting_.store(false, std::memory_order_release);
}

// ── For remote access ────────────────────────────────────────────────────────

/// Waits until @p done, looking again at every VBlank and about once a millisecond.
/// False when it may not go on.
bool PlaystationEnvironment::waitFor(const std::function<bool()> &done, const GoOn &goOn) {
    // Only for the condition's sake: a VBlank missed is made up for. But it has to be the
    // same one each time, or macOS now and then refuses to wait.
    std::unique_lock guard(frameMutex_);
    while (!done()) {
        if (!goOn())
            return false;
        frameCondition_.wait_for(guard, std::chrono::milliseconds(1));
    }
    return true;
}

/// With it on the console stops at each VBlank, and stepFrame() lets it go on to the
/// next one. Returns once it has stopped.
bool PlaystationEnvironment::setLockstep(bool enabled, const GoOn &goOn) {
    lockstep_.store(enabled, std::memory_order_release);
    if (enabled && waitFor([this] { return scheduler_.held(Scheduler::HoldLockstep); }, goOn)) {
        letCPUFinish(goOn);
        return true;
    }
    lockstep_.store(false, std::memory_order_release);
    const auto lock = scheduler_.lock();
    scheduler_.release(Scheduler::HoldLockstep);
    return !enabled;
}

bool PlaystationEnvironment::stepFrame(const GoOn &goOn) {
    const std::uint64_t frame = gameUptimeFrames();
    {
        const auto lock = scheduler_.lock();
        scheduler_.release(Scheduler::HoldLockstep);
    }
    if (!waitFor([&] { return gameUptimeFrames() != frame && scheduler_.held(Scheduler::HoldLockstep); }, goOn))
        return false;
    letCPUFinish(goOn);
    return true;
}

/// With the clock stopped at VBlank, waits until the program has handled that and has
/// done what it can. A program that waits in a loop of its own cannot be told from one
/// that is working, so it gets a moment.
void PlaystationEnvironment::letCPUFinish(const GoOn &goOn) {
    using Clock = std::chrono::steady_clock;
    // With its interrupts off, the program will not handle the VBlank at all for now.
    const auto patience = Clock::now() + std::chrono::milliseconds(500);
    waitFor([&] {
        return (interrupts_.pending() == 0 && !attention_.load() && !handlingInterrupts_.load()) || Clock::now() >= patience;
    }, goOn);
    const auto moment = Clock::now() + std::chrono::milliseconds(10);
    waitFor([&] { return (resting_.load() && !attention_.load()) || Clock::now() >= moment; }, goOn);
}

/// What the television shows from the next VBlank on; in lockstep, from the last one.
Picture PlaystationEnvironment::nextPicture(const GoOn &goOn) {
    const bool stopped = scheduler_.held(Scheduler::HoldLockstep);
    if (!stopped) {
        pictureWanted_.store(true, std::memory_order_release);
        if (!waitFor([this] { return !pictureWanted_.load(std::memory_order_acquire); }, goOn)) {
            // No VBlank comes, for example at a breakpoint.
            const auto            lock = scheduler_.lock();
            const std::lock_guard guard(remoteMutex_);
            gpu_.compose(picture_);
        }
    }
    const std::lock_guard guard(remoteMutex_);
    return picture_;
}

/// The GTE belongs to the CPU thread, which copies it when it next calls pace().
bool PlaystationEnvironment::copyGTE(GTE &copy, const GoOn &goOn) {
    gteWanted_.store(true, std::memory_order_release);
    wakeCPU();
    if (!waitFor([this] { return !gteWanted_.load(std::memory_order_acquire); }, goOn))
        return false;
    const std::lock_guard guard(remoteMutex_);
    copy = gteCopy_;
    return true;
}

void PlaystationEnvironment::serveGTE() {
    if (!gteWanted_.load(std::memory_order_acquire))
        return;
    const std::lock_guard guard(remoteMutex_);
    gteCopy_ = gte_;
    gteWanted_.store(false, std::memory_order_release);
}

bool PlaystationEnvironment::pressOptionHotkey(OptionHotkeyCode code, const GoOn &goOn) {
    const std::uint32_t handled = hotkeysHandled_.load(std::memory_order_acquire);
    {
        const std::lock_guard guard(remoteMutex_);
        hotkeys_.push_back(code);
    }
    return waitFor([&] { return hotkeysHandled_.load(std::memory_order_acquire) != handled; }, goOn);
}

void PlaystationEnvironment::handleRemoteHotkeys() {
    std::vector<OptionHotkeyCode> codes;
    {
        const std::lock_guard guard(remoteMutex_);
        codes.swap(hotkeys_);
    }
    for (const OptionHotkeyCode &code : codes) {
        if (debugUtilities_)
            handleOptionHotkey(code);
        hotkeysHandled_.fetch_add(1, std::memory_order_release);
    }
}
