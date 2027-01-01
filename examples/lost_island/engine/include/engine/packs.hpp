#pragma once

#include "stream.hpp"

/**
 * Things that belong together and are only needed at some places: the models of the wreck, an animal, the
 * ship. Each pack is a piece of a file, and there is room for some of them at a time. Their numbers go on
 * from file to file.
 *
 *     static constexpr u8 kPlaces[] = {4, 4, 7};
 *     packs::start(files, 2, kPlaces, 3);
 *     packs::want(1u << kSnakePack | 1u << kWreckPack);   // once a step
 *     if (const void *skin = packs::item(kSnakePack, 0)) ...
 */
namespace packs {

/// Reads what is in the files, and makes room: @p places has the size of each place in sectors. There have to be
/// enough for all that is ever wanted at a time.
void start(const char *const *files, u32 count, const u8 *places, u32 placeCount);
/// Which are to be there, a bit for each. Others stay until their place is needed.
void want(u32 packs, stream::Haste haste = stream::Haste::Soon);
/// Whether all of these are there.
bool has(u32 packs);
/// One of the things in a pack; null while it is not there.
const void *item(u32 pack, u32 number);
/// Goes up with every pack that comes or goes.
u32 version();

} // namespace packs
