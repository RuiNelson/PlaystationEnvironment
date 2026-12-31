#pragma once

#include "data_types.hpp"

#include <optional>
#include <span>
#include <string>

class SystemMemory;

/// What a PS-X EXE's header says about the program in it.
struct Executable {
    p_word entry       = 0; ///< first instruction
    p_word globals     = 0; ///< initial gp
    p_word stack       = 0; ///< initial sp and fp; 0 to keep the current one
    p_word textAddress = 0;
    p_word textSize    = 0;
    p_word bssAddress  = 0; ///< cleared on loading
    p_word bssSize     = 0;

    /// Copies the program at @p path into RAM and clears its BSS. Logs why and
    /// leaves RAM alone when the file cannot be read or is not a whole PS-X EXE.
    static std::optional<Executable> load(const std::string &path, SystemMemory &memory);
    /// The same for a file that has been read already; @p name is for the log.
    static std::optional<Executable> load(std::span<const p_byte> file, const std::string &name, SystemMemory &memory);
};
