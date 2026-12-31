#pragma once

// Made by blender/build_assets.py: do not change it here.

namespace beatriz {
inline constexpr char kFile[] = "BEATRIZ.BIN";
enum Joint : unsigned { kHips, kChest, kHead, kArmL, kForeL, kArmR, kForeR, kStick, kLegL, kShinL, kLegR, kShinR, kHair, kCape };
enum Motion : unsigned { kIdle, kWalk, kRun };
} // namespace beatriz
