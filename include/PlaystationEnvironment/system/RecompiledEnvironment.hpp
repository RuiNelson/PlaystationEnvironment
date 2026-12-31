#pragma once

#include "system/PlaystationEnvironment.hpp"
#include "system/bios/Bios.hpp"
#include "system/cpu/CpuState.hpp"
#include "system/cpu/Overlays.hpp"

#include <array>
#include <string>
#include <unordered_set>

/**
 * @brief The environment for programs recompiled from PS1 machine code.
 *
 * Adds what such code needs and a hand-written game does not: the CPU's
 * registers, the kernel, and help with code that is reached through pointers.
 *
 * A host implements runProgram(), usually by loading an EXE with start() and
 * calling the recompiled entry point, and callProgram(), which runs the
 * recompiled function at an address. Generated code
 *
 *  - calls pace() at least at backward branches,
 *  - sends jumps to an address that Bios::isEntry() accepts to bios().call(),
 *    and syscall instructions to bios().syscall(), then goes on as they say,
 *  - reports jumps to an address it has no code for with
 *    reportUnhandledDispatch().
 */
class RecompiledEnvironment : public PlaystationEnvironment {
    friend class Bios;

    public:
    using PlaystationEnvironment::PlaystationEnvironment;

    CpuState &cpu() {
        return cpu_;
    }
    Bios &bios() {
        return bios_;
    }
    Overlays &overlays() {
        return overlays_;
    }

    /// With a file set, reportUnhandledDispatch() adds the address to it and
    /// ends the process with status 42, so that a loop around the recompiler can
    /// feed the address back to it. Without one it aborts.
    void setAuxAddrFile(const std::string &path) {
        auxAddrFile_ = path;
    }
    /// With a file set, confirmSpeculative() adds each address reached to it.
    void setConfirmedFile(const std::string &path) {
        confirmedFile_ = path;
    }

    protected:
    /// The program. Runs on the CPU thread.
    virtual void runProgram() = 0;
    /// Runs the program's function at @p address, with its arguments in cpu(),
    /// until it returns. The kernel uses it for event handlers and callbacks. An
    /// exception must be let through: that is how ReturnFromException leaves.
    virtual void callProgram(p_word address) = 0;
    /// Lets a moment pass and handles interrupts while the kernel waits, for
    /// example in WaitEvent.
    virtual void idle() {
        pace();
        SDL_DelayNS(50'000);
    }
    /// The program ended itself, or crashed (@p code is negative).
    virtual void onExit(int code);
    /// The instruction cache was flushed and other overlays are in RAM now.
    virtual void onOverlaysChanged() {
    }
    /// Prints more about the program to stderr when a jump goes nowhere.
    virtual void dumpProgramState() {
    }

    /// Loads a PS-X EXE and sets the registers the BIOS would start it with.
    /// False when it cannot be loaded.
    bool start(const std::string &path);
    /// The same for the program that the disc in the drive starts with, which its
    /// SYSTEM.CNF names, or else PSX.EXE.
    bool startDisc();

    /// Records the function being entered, for reports. Cheap.
    void traceEnter(p_word address) {
        trace_[tracePosition_++ % trace_.size()] = address;
    }
    /// Called at the start of code that the recompiler only supposes to be code.
    void confirmSpeculative(p_word address);
    [[noreturn]] void reportUnhandledDispatch(p_word address);

    /// These four are the environment's own. A host that overrides them must
    /// call them.
    void onPowerOn() override;
    void run() override;
    void handleInterrupts() override;
    bool cpuInterruptsEnabled() const override {
        return cpu_.interruptsEnabled();
    }

    private:
    /// Leaves the program from anywhere inside it.
    struct ProgramExit {};
    [[noreturn]] void exitProgram(int code);
    void              flushCache();
    bool              begin(const std::optional<Executable> &program, p_word stack);

    CpuState cpu_;
    Overlays overlays_;
    Bios     bios_{*this};

    std::string                auxAddrFile_;
    std::string                confirmedFile_;
    std::unordered_set<p_word> confirmed_;
    std::array<p_word, 16>     trace_{};
    unsigned                   tracePosition_ = 0;
};
