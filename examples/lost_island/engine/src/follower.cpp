#include "engine/follower.hpp"

#include "engine/world.hpp"

void Follower::start(const Vector &whom, s32 heading) {
    look_    = {whom.x, whom.y - height, whom.z};
    heading_ = heading;
    down_    = 170;
    away_    = away;
    place();
}

void Follower::follow(const Vector &whom, s32 heading, const Wish &wish, const Vector *target) {
    if (target) {
        // From behind them, so that both are in the picture.
        const s32 goal = ::heading(*target - whom) + 130;
        heading_ += turn(heading_, goal) / 8;
        down_ += (210 - down_) / 8;
    } else {
        heading_ += wish.around;
        if (wish.behind)
            heading_ += turn(heading_, heading) / 4;
        else if (wish.around == 0)
            heading_ += times(wish.moving, 14);
        down_ = limit(down_ + wish.down, -130, 620);
    }
    heading_ &= 4095;
    // It comes along at once on the map, and more slowly up and down.
    look_.x += (whom.x - look_.x) / 2;
    look_.z += (whom.z - look_.z) / 2;
    look_.y += (whom.y - height - look_.y) / 5;
    place();
}

void Follower::place() {
    const auto at = [&](s32 far) {
        const s32 flat = times(far, ec_cosine(down_));
        const Vector back = ahead(heading_, flat);
        return Vector{look_.x - back.x, look_.y - times(far, ec_sine(down_)), look_.z - back.z};
    };
    const s32 room = most(times(away, world::clear(look_, at(away))), kMetre);
    away_          = room < away_ ? room : approach(away_, room, kMetre / 12);
    Vector where   = at(away_);
    // Not under water, and not in the ground.
    const s32 lowest = least(world::height(where.x, where.z), 0) - kMetre * 2 / 5;
    where.y          = least(where.y, lowest);
    camera_.at       = where;
    world::show(look_);
    camera_.heading  = heading_ & 4095;
    const s32 flat   = length(look_.x - where.x, look_.z - where.z);
    camera_.down     = turn(0, ec_angle(look_.y - where.y, flat));
}
