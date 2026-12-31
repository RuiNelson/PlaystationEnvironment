#pragma once

#include "data_types.hpp"
#include "system/memory/IODevice.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <functional>
#include <memory>
#include <span>
#include <unordered_set>
#include <vector>

class Scheduler;

/**
 * @file SystemMemory.hpp
 * @brief The PS1's address space: RAM, scratchpad and hardware registers.
 *
 * | Physical address      | What is there                                      |
 * |-----------------------|----------------------------------------------------|
 * | 00000000h – 007FFFFFh | 2 MiB of RAM, four times over                      |
 * | 1F000000h – 1F7FFFFFh | expansion region 1: nothing plugged in, all ones   |
 * | 1F800000h – 1F8003FFh | 1 KiB scratchpad                                   |
 * | 1F801000h – 1F803FFFh | hardware registers (mapDevice())                   |
 * | 1FC00000h – 1FC7FFFFh | BIOS ROM: none, reads as zero                      |
 *
 * The same physical memory shows at 00000000h (KUSEG), 80000000h (KSEG0) and
 * A0000000h (KSEG1). Values are little-endian. A word is 32 bits.
 *
 * Threading: RAM and the scratchpad are accessed with relaxed atomics, so any
 * thread may read or write them without a lock. Register accesses take the
 * scheduler's lock and bring the hardware up to date first.
 *
 * On the console a misaligned access is a CPU exception. Here it works, byte by
 * byte, and is logged once per address, because it is a bug that a real console
 * would not forgive.
 */
class SystemMemory {
    public:
    static constexpr p_word kRAMSize        = 0x00200000;
    static constexpr p_word kRAMWindow      = 0x00800000;
    static constexpr p_word kScratchpadBase = 0x1F800000;
    static constexpr p_word kScratchpadSize = 0x400;
    static constexpr p_word kIOBase         = 0x1F801000;
    static constexpr p_word kIOEnd          = 0x1F804000;

    explicit SystemMemory(Scheduler &scheduler);
    ~SystemMemory();

    SystemMemory(const SystemMemory &)            = delete;
    SystemMemory &operator=(const SystemMemory &) = delete;

    /// Clears RAM, the scratchpad and the memory-control registers.
    void reset();

    p_byte readByte(p_word address) {
        return read<p_byte>(address);
    }
    p_half readHalf(p_word address) {
        return read<p_half>(address);
    }
    p_word readWord(p_word address) {
        return read<p_word>(address);
    }
    void writeByte(p_word address, p_byte value) {
        write<p_byte>(address, value);
    }
    void writeHalf(p_word address, p_half value) {
        write<p_half>(address, value);
    }
    void writeWord(p_word address, p_word value) {
        write<p_word>(address, value);
    }

    /// Copies between a host buffer and RAM or the scratchpad. Bytes outside
    /// them read as zero and are not written: registers are never touched.
    void copyToBuffer(p_word address, std::span<p_byte> destination) const;
    void writeFromBuffer(p_word address, std::span<const p_byte> source);

    /// RAM word @p address (mirrors and segments allowed), for DMA. The low two
    /// bits are ignored, as the DMA controller does.
    p_word loadRAMWord(p_word address) const {
        return std::atomic_ref<p_word>(reinterpret_cast<p_word &>(ram_[address & (kRAMSize - 4)]))
            .load(std::memory_order_relaxed);
    }
    void storeRAMWord(p_word address, p_word value) {
        std::atomic_ref<p_word>(reinterpret_cast<p_word &>(ram_[address & (kRAMSize - 4)]))
            .store(value, std::memory_order_relaxed);
    }

    /// Routes the registers from @p base (physical) on to @p device. Later
    /// mappings win where they overlap. Call before anything runs.
    void mapDevice(p_word base, p_word size, IODevice &device);

    /// Called on every register access, with the lock taken, before it happens.
    void setAccessHook(std::function<void()> hook) {
        accessHook_ = std::move(hook);
    }

    private:
    static_assert(std::atomic_ref<p_byte>::is_always_lock_free && std::atomic_ref<p_half>::is_always_lock_free &&
                      std::atomic_ref<p_word>::is_always_lock_free,
                  "SystemMemory requires lock-free atomics");

    /// The host byte behind @p address, or null when it is not plain memory.
    p_byte *plain(p_word address) const {
        const p_word physical = address & 0x1FFFFFFF;
        if (address < 0xC0000000) [[likely]] {
            if (physical < kRAMWindow) [[likely]]
                return &ram_[physical & (kRAMSize - 1)];
            if (physical - kScratchpadBase < kScratchpadSize)
                return &scratchpad_[physical - kScratchpadBase];
        }
        return nullptr;
    }

    template <typename T>
    T read(p_word address) {
        if ((address & (sizeof(T) - 1)) == 0) [[likely]] {
            if (p_byte *at = plain(address)) [[likely]]
                return std::atomic_ref<T>(*reinterpret_cast<T *>(at)).load(std::memory_order_relaxed);
            return static_cast<T>(readOther(address, sizeof(T)));
        }
        return static_cast<T>(readMisaligned(address, sizeof(T)));
    }

    template <typename T>
    void write(p_word address, T value) {
        if ((address & (sizeof(T) - 1)) == 0) [[likely]] {
            if (p_byte *at = plain(address)) [[likely]]
                std::atomic_ref<T>(*reinterpret_cast<T *>(at)).store(value, std::memory_order_relaxed);
            else
                writeOther(address, value, sizeof(T));
            return;
        }
        writeMisaligned(address, value, sizeof(T));
    }

    p_word readOther(p_word address, unsigned width);
    void   writeOther(p_word address, p_word value, unsigned width);
    p_word readMisaligned(p_word address, unsigned width);
    void   writeMisaligned(p_word address, p_word value, unsigned width);
    void   reportOnce(const char *what, p_word address, unsigned width);

    struct Mapping {
        p_word    base;
        p_word    size;
        IODevice *device;
    };

    /// Memory and bus configuration (1F801000h, 1F801060h, FFFE0130h): kept so
    /// that they read back, with no effect here.
    class MemoryControl final : public IODevice {
        public:
        void   reset();
        p_word readRegister(p_word address, unsigned width) override;
        void   writeRegister(p_word address, p_word value, unsigned width) override;

        p_word cacheControl = 0;

        private:
        std::array<p_word, 10> registers_{};
    };

    IODevice *deviceAt(p_word physical) const;

    Scheduler                 &scheduler_;
    std::unique_ptr<p_word[]>  storage_; ///< RAM, then the scratchpad
    p_byte                    *ram_;
    p_byte                    *scratchpad_;
    MemoryControl              memoryControl_;
    std::vector<Mapping>       mappings_;
    std::function<void()>      accessHook_;
    std::unordered_set<p_word> reported_; ///< addresses reportOnce() has named
};
