#include "game.hpp"

/// Short phrases of notes. They wait in fields, 60 a second; 60 is an instrument's own height, a C.
namespace phrases {

using audio::Note;
constexpr Note kLast = {255, 0, 0, 0};

const Note kFound[]  = {{0, kPluckSound, 62, 100}, {9, kPluckSound, 66, 100}, {9, kPluckSound, 69, 105}, {9, kPluckSound, 74, 115}, {0, kBellSound, 74, 60}, {24, kPluckSound, 73, 80}, {12, kPluckSound, 74, 110}, kLast};
const Note kDanger[] = {{0, kDrumSound, 48, 128}, {0, kFluteSound, 50, 90}, {16, kDrumSound, 48, 90}, {16, kDrumSound, 46, 128}, {0, kFluteSound, 51, 100}, {16, kDrumSound, 48, 90}, {12, kDrumSound, 45, 128},
                        {8, kDrumSound, 45, 100}, {8, kDrumSound, 45, 128}, kLast};
const Note kMagic[]  = {{0, kBellSound, 69, 70}, {8, kBellSound, 73, 75}, {8, kBellSound, 76, 80}, {8, kBellSound, 80, 85}, {8, kBellSound, 81, 95}, {0, kFluteSound, 69, 70}, {30, kBellSound, 88, 60}, {14, kBellSound, 85, 50}, kLast};
const Note kRest[]   = {{0, kPluckSound, 57, 90}, {20, kPluckSound, 64, 80}, {20, kPluckSound, 69, 85}, {20, kPluckSound, 71, 75}, {20, kPluckSound, 64, 75}, {0, kFluteSound, 69, 40}, {30, kPluckSound, 57, 70}, kLast};
const Note kFallen[] = {{0, kFluteSound, 62, 80}, {30, kFluteSound, 58, 80}, {30, kFluteSound, 57, 85}, {0, kPluckSound, 45, 90}, kLast};
const Note kTitle[]  = {{0, kPluckSound, 50, 90}, {18, kPluckSound, 57, 70}, {18, kPluckSound, 62, 80}, {18, kPluckSound, 65, 85}, {0, kFluteSound, 69, 50}, {36, kPluckSound, 64, 75}, {18, kPluckSound, 62, 75}, {18, kPluckSound, 57, 70},
                        {36, kPluckSound, 46, 90}, {0, kFluteSound, 65, 55}, {18, kPluckSound, 53, 70}, {18, kPluckSound, 58, 80}, {18, kPluckSound, 62, 85}, {36, kPluckSound, 61, 75}, {0, kFluteSound, 64, 50}, {18, kPluckSound, 57, 75},
                        {18, kPluckSound, 52, 70}, {36, kPluckSound, 50, 95}, {0, kFluteSound, 62, 55}, kLast};
const Note kEnding[] = {{0, kPluckSound, 50, 90}, {24, kPluckSound, 57, 80}, {24, kPluckSound, 62, 85}, {24, kPluckSound, 66, 90}, {0, kFluteSound, 69, 70}, {48, kPluckSound, 55, 85}, {24, kPluckSound, 62, 80}, {0, kFluteSound, 71, 70},
                        {24, kPluckSound, 67, 85}, {48, kPluckSound, 57, 90}, {0, kFluteSound, 73, 75}, {24, kPluckSound, 64, 85}, {24, kPluckSound, 69, 90}, {48, kPluckSound, 50, 100}, {0, kFluteSound, 74, 80}, {0, kBellSound, 86, 50},
                        {24, kPluckSound, 62, 85}, {24, kPluckSound, 66, 95}, kLast};

const Note kFree[]   = {{0, kPluckSound, 57, 80}, {20, kPluckSound, 61, 75}, {20, kPluckSound, 64, 80}, {0, kFluteSound, 69, 60}, {40, kPluckSound, 62, 75}, {20, kPluckSound, 66, 80}, {0, kFluteSound, 74, 60}, {40, kPluckSound, 61, 75},
                        {20, kPluckSound, 64, 75}, {0, kFluteSound, 73, 55}, {40, kPluckSound, 57, 85}, {0, kBellSound, 81, 45}, kLast};

// Three and three and two eighths in each bar; the last note tells when it begins again.
const Note kFight[] = { // eight bars
    {0, kDrumSound, 36, 99}, {0, kPluckSound, 38, 84}, {0, kFluteSound, 62, 71}, {26, kPluckSound, 38, 56},
    {13, kDrumSound, 43, 71}, {0, kPluckSound, 50, 67}, {26, kPluckSound, 38, 59}, {13, kDrumSound, 43, 84},
    {0, kPluckSound, 45, 68}, {13, kPluckSound, 43, 56}, {13, kDrumSound, 36, 99}, {0, kPluckSound, 38, 84},
    {26, kPluckSound, 38, 56}, {13, kDrumSound, 43, 71}, {0, kPluckSound, 50, 67}, {13, kFluteSound, 65, 71},
    {13, kPluckSound, 38, 59}, {13, kDrumSound, 43, 84}, {0, kPluckSound, 45, 68}, {13, kPluckSound, 44, 56},
    {13, kDrumSound, 36, 99}, {0, kPluckSound, 39, 84}, {0, kFluteSound, 63, 74}, {26, kPluckSound, 39, 56},
    {13, kDrumSound, 43, 71}, {0, kPluckSound, 51, 67}, {26, kPluckSound, 39, 59}, {13, kDrumSound, 43, 84},
    {0, kPluckSound, 46, 68}, {13, kPluckSound, 44, 56}, {13, kDrumSound, 36, 99}, {0, kPluckSound, 36, 84},
    {26, kPluckSound, 36, 56}, {13, kDrumSound, 43, 71}, {0, kPluckSound, 48, 67}, {13, kFluteSound, 60, 71},
    {13, kPluckSound, 36, 59}, {13, kDrumSound, 43, 84}, {0, kPluckSound, 43, 68}, {13, kDrumSound, 46, 78},
    {0, kPluckSound, 42, 56}, {13, kDrumSound, 36, 99}, {0, kPluckSound, 38, 84}, {0, kFluteSound, 62, 74},
    {26, kPluckSound, 38, 56}, {13, kDrumSound, 43, 71}, {0, kPluckSound, 50, 67}, {26, kPluckSound, 38, 59},
    {13, kDrumSound, 43, 84}, {0, kPluckSound, 45, 68}, {13, kPluckSound, 43, 56}, {13, kDrumSound, 36, 99},
    {0, kPluckSound, 38, 84}, {26, kPluckSound, 38, 56}, {13, kDrumSound, 43, 71}, {0, kPluckSound, 50, 67},
    {13, kFluteSound, 69, 74}, {13, kPluckSound, 38, 59}, {13, kDrumSound, 43, 84}, {0, kPluckSound, 45, 68},
    {13, kPluckSound, 44, 56}, {13, kDrumSound, 36, 99}, {0, kPluckSound, 39, 84}, {0, kFluteSound, 67, 78},
    {26, kPluckSound, 39, 56}, {13, kDrumSound, 43, 71}, {0, kPluckSound, 51, 67}, {26, kPluckSound, 39, 59},
    {13, kDrumSound, 43, 84}, {0, kPluckSound, 46, 68}, {13, kPluckSound, 44, 56}, {13, kDrumSound, 36, 99},
    {0, kPluckSound, 36, 84}, {26, kPluckSound, 36, 56}, {13, kDrumSound, 43, 71}, {0, kPluckSound, 48, 67},
    {13, kFluteSound, 61, 81}, {13, kPluckSound, 36, 59}, {13, kDrumSound, 43, 84}, {0, kPluckSound, 43, 68},
    {13, kDrumSound, 46, 78}, {0, kPluckSound, 42, 56}, {255, 13, 0, 0},
};
const Note kFightFaster[] = { // four bars, higher and faster
    {0, kDrumSound, 36, 99}, {0, kPluckSound, 38, 84}, {0, kFluteSound, 67, 74}, {20, kPluckSound, 38, 56},
    {10, kDrumSound, 43, 71}, {0, kPluckSound, 50, 67}, {20, kPluckSound, 38, 59}, {10, kDrumSound, 43, 84},
    {0, kPluckSound, 45, 68}, {10, kPluckSound, 43, 56}, {10, kDrumSound, 36, 99}, {0, kPluckSound, 38, 84},
    {0, kFluteSound, 70, 74}, {20, kPluckSound, 38, 56}, {10, kDrumSound, 43, 71}, {0, kPluckSound, 50, 67},
    {20, kPluckSound, 38, 59}, {10, kDrumSound, 43, 84}, {0, kPluckSound, 45, 68}, {10, kPluckSound, 44, 56},
    {10, kDrumSound, 36, 99}, {0, kPluckSound, 39, 84}, {0, kFluteSound, 68, 78}, {20, kPluckSound, 39, 56},
    {10, kDrumSound, 43, 71}, {0, kPluckSound, 51, 67}, {20, kPluckSound, 39, 59}, {10, kDrumSound, 43, 84},
    {0, kPluckSound, 46, 68}, {10, kPluckSound, 44, 56}, {10, kDrumSound, 36, 99}, {0, kPluckSound, 36, 84},
    {20, kPluckSound, 36, 56}, {10, kDrumSound, 43, 71}, {0, kPluckSound, 48, 67}, {10, kFluteSound, 66, 78},
    {10, kPluckSound, 36, 59}, {10, kDrumSound, 43, 84}, {0, kPluckSound, 43, 68}, {10, kDrumSound, 46, 78},
    {0, kPluckSound, 42, 56}, {255, 10, 0, 0},
};

} // namespace phrases
