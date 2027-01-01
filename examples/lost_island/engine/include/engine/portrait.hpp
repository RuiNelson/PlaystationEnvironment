#pragma once

#include "draw.hpp"

/**
 * Somebody from very near, in some three thousand polygons, for a shot in which nothing else is drawn. They are made and lit as
 * everybody in the game is: colours, and the sun of the hour. The shape is a pack, which comes from the disc while the shot
 * before is shown.
 *
 *     portrait::begin(pack);                         // wants(): for packs::want(), once a step
 *     if (portrait::ready()) ...
 *     portrait::draw(shot, expression);              // once a picture
 *     portrait::end();                               // its memory is free again
 */
namespace portrait {

enum Change : u32 { kHalf, kShut, kWide, kSmile, kBrows, kKnit, kTurn, kNod, kChanges };

/// How much of each, of 4096. The lids have one number: 0 is calm, 4096 shut, less than 0 wide open.
struct Expression {
    s32 lids, smile, brows, knit;
    s32 turn, nod;     ///< of the head: to her left, and back
    s32 lookX, lookY;  ///< of the eyes: angles to her left, and up
};
/// The camera above her: how far, how far around her, and where its middle is.
struct Shot {
    s32 away;          ///< 4096 is 1.25 m, through a lens that is four times as long as the game's
    s32 around, over;  ///< angles
    s32 x, y;          ///< to her left and up, in 4096ths of a metre
};

void begin(u32 pack);
bool active();
/// The pack, as a bit, from begin() to end().
u32  wants();
/// Whether it is there, with the texture of the hair in image.hpp's place. To be asked with each picture of the shot before.
bool ready();
/// She lies on her back: the camera looks straight down, and the top of the picture is at @p heading.
void draw(const Shot &shot, const Expression &expression, s32 heading);
void end();

} // namespace portrait
