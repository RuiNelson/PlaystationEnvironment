#pragma once

#include "draw.hpp"

/**
 * Somebody with a skeleton. advance() goes on with the movement, once a step, and draw() shows it.
 *
 *     Body body;
 *     body.start(skin);
 *     body.play(kWalk);
 *     body.advance(4096);
 *     body.draw(place, heading);
 */
class Body {
    public:
    static constexpr u32 kJoints = 24;

    struct Turn {
        s16 x, y, z;
    };
    struct Pose {
        s16  place[3]; ///< of the first piece; 1024 a metre
        Turn turns[kJoints];
    };

    void start(const Skin *skin);

    /// Goes over to a movement within so many ticks. Nothing happens when it plays already, unless @p again.
    void play(u32 motion, u32 ticks = 5, bool again = false);
    /// Goes on by a tick, or by more or less of it; 4096 is one.
    void advance(s32 ticks = kOne);

    u32  playing() const { return motion_; }
    bool ended() const { return ended_; }        ///< of a movement that does not repeat
    s32  tick() const { return time_ >> 12; }    ///< since it began, or began again

    /// Turns a piece further than the movement does, until it is changed.
    void lean(u32 joint, const Turn &turn) { extra_[joint] = turn; }

    /// @p flash: how much of a colour covers its own, 0 to 4096.
    void draw(const Vector &place, s32 heading, s32 size = kOne, u32 color = 0, s32 flash = 0);

    /// Where a piece was drawn last, with a point of it (1024 a metre), in the world.
    Vector reach(u32 joint, const Vector &point) const;

    const Skin &skin() const { return *skin_; }

    private:
    void sample(Pose &pose) const;

    const Skin *skin_ = nullptr;
    u32         motion_ = 0;
    s32         time_ = 0;
    bool        ended_ = false;
    s32         fade_ = 0, fadeStep_ = 0; ///< how much of the pose before is left
    Pose        before_{}, now_{};
    Turn        extra_[kJoints]{};
    Matrix      worlds_[kJoints]{}; ///< of the pieces, and their places from its own
    Vector      places_[kJoints]{};
    Vector      place_{};
};
