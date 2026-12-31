#pragma once

#include "draw.hpp"

/// The camera behind somebody. It turns as the player wants, comes along by itself, and keeps off
/// the ground and out of hills.
class Follower {
    public:
    /// Begins behind a place, at once.
    void start(const Vector &whom, s32 heading);

    struct Wish {
        s32 around, down;       ///< how fast to turn, in angles a step
        bool behind;            ///< go behind their back now
        s32  moving;            ///< how fast they walk to the side of the picture, -4096 to 4096: it turns along a little
    };
    /// Once a step. @p target, when there is one, stays in the picture.
    void follow(const Vector &whom, s32 heading, const Wish &wish, const Vector *target = nullptr);

    const draw::Camera &camera() const { return camera_; }
    s32                 heading() const { return camera_.heading; }

    s32 away = 4 * kMetre;       ///< how far it is
    s32 height = kMetre * 5 / 4; ///< of what it looks at, above their feet

    private:
    void place();

    draw::Camera camera_{};
    Vector       look_{};    ///< at this
    s32          heading_ = 0, down_ = 200, away_ = 0;
};
