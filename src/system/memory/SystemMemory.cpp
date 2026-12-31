/**
 * @file SystemMemory.cpp
 * @brief RAM, scratchpad and register routing.
 */

#include "system/memory/SystemMemory.hpp"

#include "system/timing/Scheduler.hpp"
#include "util/Logger.hpp"

#include <algorithm>
#include <ranges>

namespace {

constexpr p_word kCacheControl = 0xFFFE0130;
constexpr p_word kExpansion1   = 0x1F000000;
constexpr p_word kBIOSBase     = 0x1FC00000;
constexpr p_word kBIOSSize     = 0x00080000;

constexpr p_word widthMask(unsigned width) {
    return width == 4 ? 0xFFFFFFFF : (p_word{1} << (8 * width)) - 1;
}

} // namespace

SystemMemory::SystemMemory(Scheduler &scheduler)
    : scheduler_(scheduler), storage_(std::make_unique<p_word[]>((kRAMSize + kScratchpadSize) / 4)),
      ram_(reinterpret_cast<p_byte *>(storage_.get())), scratchpad_(ram_ + kRAMSize) {
    mapDevice(0x1F801000, 0x24, memoryControl_);
    mapDevice(0x1F801060, 0x04, memoryControl_);
    reset();
}

SystemMemory::~SystemMemory() = default;

void SystemMemory::reset() {
    for (p_word address = 0; address < kRAMSize; address += 4)
        storeRAMWord(address, 0);
    for (p_word offset = 0; offset < kScratchpadSize; offset += 4)
        writeWord(kScratchpadBase + offset, 0);
    memoryControl_.reset();
}

void SystemMemory::copyToBuffer(p_word address, std::span<p_byte> destination) const {
    for (p_byte &byte : destination) {
        p_byte *at = plain(address++);
        byte       = at ? std::atomic_ref<p_byte>(*at).load(std::memory_order_relaxed) : p_byte{0};
    }
}

void SystemMemory::writeFromBuffer(p_word address, std::span<const p_byte> source) {
    for (const p_byte byte : source)
        if (p_byte *at = plain(address++))
            std::atomic_ref<p_byte>(*at).store(byte, std::memory_order_relaxed);
}

void SystemMemory::mapDevice(p_word base, p_word size, IODevice &device) {
    mappings_.push_back({base, size, &device});
}

IODevice *SystemMemory::deviceAt(p_word physical) const {
    for (const auto &mapping : mappings_ | std::views::reverse)
        if (physical - mapping.base < mapping.size)
            return mapping.device;
    return nullptr;
}

p_word SystemMemory::readOther(p_word address, unsigned width) {
    const auto   guard    = scheduler_.lock();
    const p_word physical = address & 0x1FFFFFFF;
    if (address >= 0xC0000000) {
        if (address == kCacheControl)
            return memoryControl_.cacheControl;
    } else if (physical >= kIOBase && physical < kIOEnd) {
        scheduler_.sync();
        if (accessHook_)
            accessHook_();
        if (IODevice *device = deviceAt(physical))
            return device->readRegister(physical, width) & widthMask(width);
        reportOnce("read of a register that is not there", address, width);
        return 0;
    } else if (physical >= kExpansion1 && physical < kScratchpadBase) {
        return widthMask(width);
    } else if (physical - kBIOSBase < kBIOSSize) {
        return 0;
    }
    reportOnce("read outside memory", address, width);
    return widthMask(width);
}

void SystemMemory::writeOther(p_word address, p_word value, unsigned width) {
    const auto   guard    = scheduler_.lock();
    const p_word physical = address & 0x1FFFFFFF;
    if (address >= 0xC0000000) {
        if (address == kCacheControl) {
            memoryControl_.cacheControl = value;
            return;
        }
    } else if (physical >= kIOBase && physical < kIOEnd) {
        scheduler_.sync();
        if (accessHook_)
            accessHook_();
        if (IODevice *device = deviceAt(physical))
            device->writeRegister(physical, value, width);
        else
            reportOnce("write to a register that is not there", address, width);
        return;
    } else if ((physical >= kExpansion1 && physical < kScratchpadBase) || physical - kBIOSBase < kBIOSSize) {
        return;
    }
    reportOnce("write outside memory", address, width);
}

p_word SystemMemory::readMisaligned(p_word address, unsigned width) {
    reportOnce("misaligned read", address, width);
    p_word value = 0;
    for (unsigned i = 0; i < width; ++i)
        value |= p_word{readByte(address + i)} << (8 * i);
    return value;
}

void SystemMemory::writeMisaligned(p_word address, p_word value, unsigned width) {
    reportOnce("misaligned write", address, width);
    for (unsigned i = 0; i < width; ++i)
        writeByte(address + i, static_cast<p_byte>(value >> (8 * i)));
}

void SystemMemory::reportOnce(const char *what, p_word address, unsigned width) {
    const auto guard = scheduler_.lock();
    // A program lost in the address space would otherwise fill the log.
    constexpr std::size_t kMostReports = 256;
    if (reported_.size() < kMostReports && reported_.insert(address).second)
        Logger::log("[memory] %s: %08X, %u bits", what, static_cast<unsigned>(address), 8 * width);
}

void SystemMemory::MemoryControl::reset() {
    // What the BIOS leaves behind.
    registers_ = {0x1F000000, 0x1F802000, 0x0013243F, 0x00003022, 0x0013243F,
                  0x200931E1, 0x00020843, 0x00070777, 0x00031125, 0x00000B88};
    cacheControl = 0x0001E988;
}

p_word SystemMemory::MemoryControl::readRegister(p_word address, unsigned) {
    const std::size_t index = address >= 0x1F801060 ? 9 : (address - kIOBase) / 4;
    return registers_[index] >> (8 * (address & 3));
}

void SystemMemory::MemoryControl::writeRegister(p_word address, p_word value, unsigned) {
    const std::size_t index = address >= 0x1F801060 ? 9 : (address - kIOBase) / 4;
    registers_[index]       = value << (8 * (address & 3));
}
