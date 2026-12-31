#pragma once

#include "data_types.hpp"

#include <string>
#include <vector>

class SystemMemory;

/**
 * @brief Which of a program's overlays are in RAM.
 *
 * PS1 games load code from the disc over other code, so the same address can
 * hold different functions at different times. A recompiler that knows a game's
 * overlays registers each with a hash of its first bytes. Software flushes the
 * instruction cache after loading code (BIOS A(44h)), and that is when
 * refresh() looks again.
 */
class Overlays {
    public:
    struct Overlay {
        std::string name;
        p_word      address = 0;
        p_word      size    = 0;
        p_word      hash    = 0; ///< hashOf() its contents as loaded
        bool        present = false;
    };

    void add(std::string name, p_word address, p_word size, p_word hash);
    /// Looks at RAM again. True if anything changed.
    bool refresh(const SystemMemory &memory);
    /// Takes them all for absent, as at power-on.
    void forget();

    /// The overlay present at @p address, or null.
    const Overlay *at(p_word address) const;
    const std::vector<Overlay> &all() const {
        return overlays_;
    }

    static p_word hashOf(const SystemMemory &memory, p_word address, p_word size);

    private:
    std::vector<Overlay> overlays_;
};
