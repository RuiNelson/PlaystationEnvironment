#pragma once

#include <bit>
#include <cstdint>

/**
 * @file data_types.hpp
 * @brief The PS1's data widths, under the names its own documentation uses.
 *
 * A word is 32 bits on the R3000A. MegaDriveEnvironment's m_word is 16, after
 * the 68000, so take care when moving code between the two.
 */
using p_byte = std::uint8_t;  ///< 8 bits
using p_half = std::uint16_t; ///< 16 bits
using p_word = std::uint32_t; ///< 32 bits

/// RAM holds the console's little-endian bytes and is read directly.
static_assert(std::endian::native == std::endian::little, "a little-endian host is required");
