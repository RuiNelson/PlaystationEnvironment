#pragma once

#include "data_types.hpp"

/**
 * @brief Hardware reached through the I/O registers (see SystemMemory::mapDevice).
 *
 * Addresses are physical (1F80xxxxh). @p width is 1, 2 or 4 bytes; a read
 * returns its value in the low bits. Called with the scheduler's lock taken
 * and the hardware up to date.
 */
class IODevice {
    public:
    virtual ~IODevice() = default;

    virtual p_word readRegister(p_word address, unsigned width)                = 0;
    virtual void   writeRegister(p_word address, p_word value, unsigned width) = 0;
};
