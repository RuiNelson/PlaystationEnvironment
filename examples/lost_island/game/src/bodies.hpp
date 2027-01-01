#pragma once

// Made by blender/build_assets.py: do not change it here.

namespace beatriz {
inline constexpr char kFile[] = "BEATRIZ.BIN";
enum Joint : unsigned { kHips, kChest, kHead, kArmL, kForeL, kArmR, kForeR, kStick, kLegL, kShinL, kLegR, kShinR, kHair, kCape };
enum Motion : unsigned { kIdle, kWalk, kRun, kStrike1, kStrike2, kStrike3, kRoll, kHurt, kFall, kLie, kRise, kTake, kRest, kCast, kGuard };
/// Those of the scenes with the jaguar, from Body::kBorrowed on.
enum Scene : unsigned { kStartle = 64, kDare, kReady, kLower, kReach };
} // namespace beatriz

namespace crab {
constexpr unsigned kPack = 0; ///< among those of ANIMALS.BIN
enum Joint : unsigned { kShell, kClawL, kClawR, kLegsL, kLegsR };
enum Motion : unsigned { kIdle, kScuttle, kDie };
} // namespace crab

namespace snake {
constexpr unsigned kPack = 1; ///< among those of ANIMALS.BIN
enum Joint : unsigned { kMid, kNeck1, kNeck2, kHead, kTail1, kTail2, kTail3 };
enum Motion : unsigned { kCoil, kSlither, kRear, kLunge, kHurt, kDie };
} // namespace snake

namespace bat {
constexpr unsigned kPack = 2; ///< among those of ANIMALS.BIN
enum Joint : unsigned { kBody, kWingL, kTipL, kWingR, kTipR };
enum Motion : unsigned { kFly, kSwoop, kStunned, kDie };
} // namespace bat

namespace jaguar {
constexpr unsigned kPack = 3; ///< among those of ANIMALS.BIN
enum Joint : unsigned { kHips, kBelly, kChest, kNeck, kHead, kJaw, kForeL, kArmL, kPawL, kForeR, kArmR, kPawR, kHindL, kShinL, kFootL, kHindR, kShinR, kFootR, kTail1, kTail2, kTail3, kSmoke1, kSmoke2 };
enum Motion : unsigned { kIdle, kStalk, kRun, kCrouch, kPounce, kSwipeR, kSwipeL, kScrape, kCrash, kDizzy, kRoar, kHurt, kStagger, kFall, kLie };
/// Those of the scenes with the jaguar, from Body::kBorrowed on.
enum Scene : unsigned { kEmerge = 64, kSnarl, kWake, kWatch, kStand, kWalk, kLookBack };
} // namespace jaguar

constexpr unsigned kScenePack = 4; ///< a MotionBank for her, and one for the jaguar
/// How she wakes on the beach, from Body::kBorrowed on; also a pack.
enum Waking : unsigned { kOnBack = 64, kSitUp };
constexpr unsigned kWakePack = 5;
constexpr unsigned kAnimalPacks = 6;
