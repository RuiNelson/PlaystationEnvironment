/**
 * @file DMA.cpp
 * @brief The DMA controller.
 */

#include "system/memory/DMA.hpp"

#include "util/Logger.hpp"

#include <algorithm>
#include <vector>

namespace {

constexpr unsigned kOrderingTable = static_cast<unsigned>(DMA::Channel::OrderingTable);

constexpr p_word kControlBits      = 0x71770703;
constexpr p_word kOTCControlBits   = 0x51000000;
constexpr p_word kInterruptBits    = 0x00FF803F; ///< plain bits of DICR
constexpr p_word kInterruptFlags   = 0x7F000000; ///< cleared by writing 1
constexpr p_word kInterruptForce   = 1u << 15;
constexpr p_word kInterruptMaster  = 1u << 23;
constexpr p_word kListEnd          = 0x00FFFFFF;
/// A list this long goes round in a circle: RAM has no room for more nodes.
constexpr p_word kMostListNodes = SystemMemory::kRAMSize / 4;

constexpr p_word countOf(p_word field) {
    return field == 0 ? 0x10000 : field;
}

} // namespace

DMA::DMA(Scheduler &scheduler, SystemMemory &memory, InterruptController &interrupts)
    : scheduler_(scheduler), memory_(memory), interrupts_(interrupts) {
    for (unsigned index = 0; index < channels_.size(); ++index)
        scheduler_.setHandler(event(index), [this, index] { finish(index); });
    reset();
}

void DMA::reset() {
    for (unsigned index = 0; index < channels_.size(); ++index) {
        DMADevice *const device = channels_[index].device;
        channels_[index]        = ChannelState{};
        channels_[index].device = device;
        scheduler_.cancel(event(index));
    }
    channels_[kOrderingTable].control = Backwards;

    enables_   = 0x07654321;
    interrupt_ = 0;
    master_    = false;
}

void DMA::setDevice(Channel channel, DMADevice *device) {
    channels_[static_cast<unsigned>(channel)].device = device;
}

bool DMA::busy(Channel channel) const {
    return (channels_[static_cast<unsigned>(channel)].control & Busy) != 0;
}

void DMA::resume(Channel channel) {
    const unsigned index = static_cast<unsigned>(channel);
    if (channels_[index].started) {
        if (!scheduler_.scheduled(event(index)))
            moveBlocks(index);
    } else {
        tryStart(index);
    }
}

void DMA::tryStart(unsigned index) {
    ChannelState &channel = channels_[index];
    const p_word  sync    = channel.control >> SyncModeShift & 3;
    const bool    enabled = (enables_ >> (4 * index + 3) & 1) != 0;
    if (channel.started || !enabled || (channel.control & Busy) == 0)
        return;
    if (sync == 0 && (channel.control & Trigger) == 0)
        return;

    channel.started = true;
    channel.control &= ~p_word{Trigger};
    channel.next = channel.address;
    if (index == kOrderingTable) {
        clearOrderingTable(index);
    } else if (sync == 2) {
        moveList(index);
    } else {
        channel.left = sync == 0 ? 1 : countOf(channel.blocks >> 16);
        moveBlocks(index);
    }
}

void DMA::clearOrderingTable(unsigned index) {
    ChannelState &channel = channels_[index];
    const p_word  count   = countOf(channel.blocks & 0xFFFF);
    p_word        address = channel.address & (SystemMemory::kRAMSize - 4);
    for (p_word i = 1; i < count; ++i) {
        const p_word before = (address - 4) & (SystemMemory::kRAMSize - 4);
        memory_.storeRAMWord(address, before);
        address = before;
    }
    memory_.storeRAMWord(address, kListEnd);
    finishAfter(index, count);
}

void DMA::moveBlocks(unsigned index) {
    ChannelState &channel  = channels_[index];
    const bool    toDevice = (channel.control & FromRAM) != 0;
    const p_word  step     = (channel.control & Backwards) != 0 ? p_word(-4) : 4;
    const p_word  size     = countOf(channel.blocks & 0xFFFF);
    const bool    inBlocks = (channel.control >> SyncModeShift & 3) != 0;

    std::vector<p_word> words(size);
    std::vector<int>    offsets;
    std::uint64_t       moved = 0;
    while (channel.left != 0) {
        if (channel.device && !channel.device->dmaReady(toDevice)) {
            if (inBlocks) { // so that software can see how far it is
                channel.address = channel.next & 0x00FFFFFF;
                channel.blocks  = (channel.blocks & 0xFFFF) | channel.left << 16;
            }
            return; // until resume()
        }
        if (toDevice) {
            for (p_word &word : words) {
                word = memory_.loadRAMWord(channel.next);
                channel.next += step;
            }
            if (channel.device)
                channel.device->dmaWrite(words);
        } else {
            std::ranges::fill(words, 0);
            offsets.assign(size, 0);
            if (channel.device) {
                channel.device->dmaOrder(offsets);
                channel.device->dmaRead(words);
            }
            for (p_word i = 0; i < size; ++i) {
                memory_.storeRAMWord(channel.next + static_cast<p_word>(offsets[i] * 4), words[i]);
                channel.next += step;
            }
        }
        moved += size;
        --channel.left;
    }
    if (inBlocks) {
        channel.address = channel.next & 0x00FFFFFF;
        channel.blocks &= 0xFFFF;
    }
    finishAfter(index, moved * (channel.device ? channel.device->dmaCyclesPerWord() : 1));
}

void DMA::moveList(unsigned index) {
    ChannelState       &channel = channels_[index];
    std::vector<p_word> words;
    std::uint64_t       moved = 0;
    p_word              node  = channel.address;
    p_word              nodes = 0;
    // The end is any address with bit 23 set; software writes FFFFFFh.
    while ((node & 0x00800000) == 0) {
        if (++nodes > kMostListNodes) {
            Logger::log("[dma] channel %u: linked list from %06X never ends; stopped", index,
                        static_cast<unsigned>(channel.address));
            node = kListEnd;
            break;
        }
        const p_word header = memory_.loadRAMWord(node);
        const p_word size   = header >> 24;
        if (size != 0) {
            words.resize(size);
            for (p_word i = 0; i < size; ++i)
                words[i] = memory_.loadRAMWord(node + 4 + 4 * i);
            if (channel.device)
                channel.device->dmaWrite(words);
        }
        moved += size + 1;
        node = header & 0x00FFFFFF;
    }
    channel.address = node;
    finishAfter(index, moved * (channel.device ? channel.device->dmaCyclesPerWord() : 1));
}

void DMA::finishAfter(unsigned index, std::uint64_t cycles) {
    scheduler_.schedule(event(index), scheduler_.now() + std::max<std::uint64_t>(cycles, 1));
}

void DMA::finish(unsigned index) {
    ChannelState &channel = channels_[index];
    channel.started       = false;
    channel.control &= ~p_word{Busy};
    if ((interrupt_ >> (16 + index) & 1) != 0)
        interrupt_ |= p_word{1} << (24 + index);
    updateInterrupt();
}

void DMA::updateInterrupt() {
    const bool before  = master_;
    const bool channel = (interrupt_ >> 24 & interrupt_ >> 16 & 0x7F) != 0;
    master_ = (interrupt_ & kInterruptForce) != 0 || ((interrupt_ & kInterruptMaster) != 0 && channel);
    if (master_ && !before)
        interrupts_.raise(Interrupt::DMA);
}

p_word DMA::readRegister(p_word address, unsigned) {
    p_word         value = 0;
    const unsigned index = (address - kBase) / 0x10;
    const p_word   which = address & 0xC;
    if (index < channels_.size()) {
        const ChannelState &channel = channels_[index];
        value                       = which == 0 ? channel.address : which == 4 ? channel.blocks : channel.control;
    } else if (which == 0) {
        value = enables_;
    } else if (which == 4) {
        value = interrupt_ | (master_ ? 1u << 31 : 0u);
    }
    return value >> (8 * (address & 3));
}

void DMA::writeRegister(p_word address, p_word value, unsigned) {
    value <<= 8 * (address & 3);
    const unsigned index = (address - kBase) / 0x10;
    const p_word   which = address & 0xC;
    if (index < channels_.size()) {
        ChannelState &channel = channels_[index];
        if (which == 0) {
            channel.address = value & 0x00FFFFFF;
        } else if (which == 4) {
            channel.blocks = value;
        } else {
            // One whose data has moved, but whose time is not over: the device is done
            // sooner than on the console, and software may have seen that and go on.
            if (channel.started && scheduler_.scheduled(event(index)) && (value & Busy) != 0)
                finish(index);
            channel.control = index == kOrderingTable ? (value & kOTCControlBits) | Backwards : value & kControlBits;
            if ((channel.control & Busy) == 0) { // stops one under way
                channel.started = false;
                scheduler_.cancel(event(index));
            }
            tryStart(index);
        }
    } else if (which == 0) {
        enables_ = value;
        for (unsigned i = 0; i < channels_.size(); ++i)
            tryStart(i);
    } else if (which == 4) {
        interrupt_ = (value & kInterruptBits) | (interrupt_ & kInterruptFlags & ~value);
        updateInterrupt();
    }
}
