/**
 * @file PlaystationEnvironment.cpp
 * @brief Root environment: lifecycle, threads and interrupt delivery.
 */

#include "system/PlaystationEnvironment.hpp"

#include "util/Logger.hpp"

#include <algorithm>
#include <bit>
#include <cstdlib>

PlaystationEnvironment::PlaystationEnvironment()
    : memory_(scheduler_), videoTiming_(scheduler_), timers_(scheduler_, videoTiming_, interrupts_),
      dma_(scheduler_, memory_, interrupts_) {
    memory_.mapDevice(InterruptController::kBase, InterruptController::kSize, interrupts_);
    memory_.mapDevice(Timers::kBase, Timers::kSize, timers_);
    memory_.mapDevice(DMA::kBase, DMA::kSize, dma_);
    // A register access shows that the CPU thread is not stopped at VBlank.
    memory_.setAccessHook([this] { scheduler_.release(Scheduler::HoldInterrupt); });
    interrupts_.setPendingHandler([this] { wakeCPU(); });
    videoTiming_.setVBlankHandler([this] { onVBlank(); });
}

PlaystationEnvironment::~PlaystationEnvironment() {
    if (cpuThread_)
        SDL_WaitThread(cpuThread_, nullptr);
    powerOff();
}

// ── Lifecycle ────────────────────────────────────────────────────────────────

void PlaystationEnvironment::boot() {
    quitRequested_.store(false, std::memory_order_release);
    restartRequested_.store(false, std::memory_order_release);
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
        Logger::log("[PSE] no video: %s", SDL_GetError());
    bootRunning_.store(true, std::memory_order_release);
    powerOn(false);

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
            if (SDL_WaitEventTimeout(&event, 2) && event.type == SDL_EVENT_QUIT)
                quit();
            if (!shouldQuit())
                continue;
            if (quitAt == 0)
                quitAt = SDL_GetTicks();
            if (SDL_GetTicks() - quitAt > kPatienceMs) {
                // run() does not look at shouldQuit(), as a recompiled main
                // loop will not. Its thread cannot be stopped from outside, and
                // returning from main() with it running would destroy the
                // hardware under it, so end the process here.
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

    powerOff();
    {
        const std::lock_guard guard(restartMutex_);
        bootRunning_.store(false, std::memory_order_release);
    }
    restartCondition_.notify_all();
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
    scheduler_.reset();
    {
        const auto guard = scheduler_.lock();
        memory_.reset();
        interrupts_.reset();
        videoTiming_.reset(videoStandard_);
        timers_.reset();
        dma_.reset();
        interrupts_.setMask(interruptBit(Interrupt::VBlank));
    }
    attention_.store(false, std::memory_order_release);
    handlingInterrupts_ = false;
    onPowerOn();
    scheduler_.start();
}

void PlaystationEnvironment::powerOff() {
    scheduler_.stop();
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
    auto *self = static_cast<PlaystationEnvironment *>(data);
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
}

bool PlaystationEnvironment::attend() {
    attention_.store(false, std::memory_order_release);
    throwIfRestartRequested();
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
        bool &flag;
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
        wakeGeneration_.wait(seen, std::memory_order_acquire);
    }
}
