/**
 * @file Overlays.cpp
 * @brief Tracking of code loaded over other code.
 */

#include "system/cpu/Overlays.hpp"

#include "system/memory/SystemMemory.hpp"

#include <utility>

void Overlays::add(std::string name, p_word address, p_word size, p_word hash) {
    overlays_.push_back({std::move(name), address & 0x1FFFFFFF, size, hash, false});
}

bool Overlays::refresh(const SystemMemory &memory) {
    bool changed = false;
    for (Overlay &overlay : overlays_) {
        const bool present = hashOf(memory, overlay.address, overlay.size) == overlay.hash;
        changed            = changed || present != overlay.present;
        overlay.present    = present;
    }
    return changed;
}

void Overlays::forget() {
    for (Overlay &overlay : overlays_)
        overlay.present = false;
}

const Overlays::Overlay *Overlays::at(p_word address) const {
    const p_word physical = address & 0x1FFFFFFF;
    for (const Overlay &overlay : overlays_)
        if (overlay.present && physical - overlay.address < overlay.size)
            return &overlay;
    return nullptr;
}

p_word Overlays::hashOf(const SystemMemory &memory, p_word address, p_word size) {
    p_word hash = 2166136261u; // FNV-1a over words
    for (p_word offset = 0; offset < size; offset += 4)
        hash = (hash ^ memory.loadRAMWord(address + offset)) * 16777619u;
    return hash;
}
