#pragma once

#include "machine.hpp"

/**
 * One small file on the memory card in slot 1. It is written and read a sector at a time between
 * readings of the pad, while the game goes on:
 *
 *     card::save(&progress, sizeof progress);
 *     ... at every step: if (card::news() == card::News::Saved) ...
 */
namespace card {

constexpr u32 kMost = 124; ///< bytes

/// How it went. All but Idle and Busy are told once.
enum class News : u8 { Idle, Busy, Saved, Loaded, Empty, NoCard, Full, Unformatted, Failed };

/// Its name on the card, and the title that the console shows: capital letters and spaces, 16 at most.
void name(const char *file, const char *title);

void save(const void *what, u32 size);
void load();
News news();
/// Copies what was loaded.
void take(void *to, u32 size);

} // namespace card
