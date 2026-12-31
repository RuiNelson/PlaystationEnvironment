/**
 * @file RecompiledEnvironment.cpp
 * @brief Running recompiled programs.
 */

#include "system/RecompiledEnvironment.hpp"

#include "util/Logger.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace {

/// Whether a line of @p path starts with @p address. Lines are "8001ABCD name".
bool fileHasAddress(const std::string &path, p_word address, const std::string &overlay) {
    std::ifstream in(path);
    std::string   line;
    char          wanted[16];
    std::snprintf(wanted, sizeof wanted, "%08X", static_cast<unsigned>(address));
    while (std::getline(in, line))
        if (line == wanted + overlay)
            return true;
    return false;
}

} // namespace

void RecompiledEnvironment::onPowerOn() {
    cpu_ = CpuState{};
    overlays_.forget();
    trace_.fill(0);
    tracePosition_ = 0;
    bios_.reset();
}

void RecompiledEnvironment::run() {
    try {
        runProgram();
    } catch (const ProgramExit &) {
        // onExit() has been told.
    }
}

void RecompiledEnvironment::exitProgram(int code) {
    onExit(code);
    throw ProgramExit{};
}

void RecompiledEnvironment::onExit(int code) {
    Logger::log("[PSE] the program ended with code %d", code);
}

void RecompiledEnvironment::handleInterrupts() {
    bios_.handleInterrupt();
}

bool RecompiledEnvironment::start(const std::string &path) {
    const auto program = loadExecutable(path);
    if (!program)
        return false;
    constexpr p_word kUsualStack = 0x801FFFF0;
    cpu_.pc                      = program->entry;
    cpu_.r[CpuState::GP]         = program->globals;
    cpu_.r[CpuState::SP]         = program->stack != 0 ? program->stack : kUsualStack;
    cpu_.r[CpuState::FP]         = cpu_.r[CpuState::SP];
    cpu_.r[CpuState::A0]         = 1; // as the BIOS passes argc and argv
    cpu_.r[CpuState::A1]         = 0;
    cpu_.status = CpuState::Coprocessor2 | CpuState::HardwareInterrupt | CpuState::InterruptsEnabled;
    flushCache();
    return true;
}

void RecompiledEnvironment::flushCache() {
    if (overlays_.refresh(memory()))
        onOverlaysChanged();
}

void RecompiledEnvironment::confirmSpeculative(p_word address) {
    if (confirmedFile_.empty() || !confirmed_.insert(address).second)
        return;
    const Overlays::Overlay *overlay = overlays_.at(address);
    const std::string        suffix  = overlay ? " " + overlay->name : "";
    if (fileHasAddress(confirmedFile_, address, suffix))
        return;
    if (std::FILE *out = std::fopen(confirmedFile_.c_str(), "a")) {
        std::fprintf(out, "%08X%s\n", static_cast<unsigned>(address), suffix.c_str());
        std::fclose(out);
    }
}

void RecompiledEnvironment::reportUnhandledDispatch(p_word address) {
    Logger::flush();
    const Overlays::Overlay *overlay = overlays_.at(address);
    const std::string        suffix  = overlay ? " " + overlay->name : "";
    std::fprintf(stderr, "[dispatch] no code for %08X%s\n[dispatch] entered before it:",
                 static_cast<unsigned>(address), suffix.c_str());
    for (unsigned i = tracePosition_ - std::min<unsigned>(tracePosition_, trace_.size()); i != tracePosition_; ++i)
        std::fprintf(stderr, " %08X", static_cast<unsigned>(trace_[i % trace_.size()]));
    std::fputc('\n', stderr);
    for (unsigned i = 0; i < 32; ++i)
        std::fprintf(stderr, "r%-2u=%08X%s", i, static_cast<unsigned>(cpu_.r[i]), i % 8 == 7 ? "\n" : " ");
    dumpProgramState();

    if (auxAddrFile_.empty())
        std::abort();
    // Not code at all, or seen before: feeding it to the recompiler would not
    // help, and the loop around it would never end.
    const p_word physical = address & 0x1FFFFFFF;
    if ((address & 3) != 0 || physical < 0x500 || physical >= SystemMemory::kRAMSize) {
        std::fprintf(stderr, "[dispatch] not a place for code; not recorded\n");
        std::_Exit(44);
    }
    if (fileHasAddress(auxAddrFile_, address, suffix)) {
        std::fprintf(stderr, "[dispatch] already in %s, which did not help; stopping\n", auxAddrFile_.c_str());
        std::_Exit(43);
    }
    if (std::FILE *out = std::fopen(auxAddrFile_.c_str(), "a")) {
        std::fprintf(out, "%08X%s\n", static_cast<unsigned>(address), suffix.c_str());
        std::fclose(out);
        std::_Exit(42);
    }
    std::fprintf(stderr, "[dispatch] cannot write %s\n", auxAddrFile_.c_str());
    std::abort();
}
