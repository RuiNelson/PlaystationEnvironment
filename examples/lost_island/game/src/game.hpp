#pragma once

#include "bodies.hpp"
#include "places.hpp"
#include "sounds.hpp"
#include "tuning.hpp"

#include "engine/body.hpp"
#include "engine/follower.hpp"
#include "engine/image.hpp"
#include "engine/packs.hpp"
#include "engine/sparks.hpp"
#include "engine/text.hpp"
#include "engine/world.hpp"

/// What all parts of the game share.

// ── What the player does ────────────────────────────────────────────────────

struct Input {
    s32 x, z;          ///< -127 to 127: right and ahead, as the camera sees it
    s32 around, down;  ///< of the camera
    u16 held, pressed;
};

namespace player {
void start();
/// Reads the controller, or asks the robot.
void read();
extern Input input;
inline bool pressed(u32 button) { return (input.pressed & button) != 0; }
inline bool held(u32 button) { return (input.held & button) != 0; }
/// Something that plays the game from beginning to end by itself, for tests. It sees what a player sees.
bool robot();
void think(Input &input); ///< the robot's
} // namespace player

// ── Maria Beatriz ───────────────────────────────────────────────────────────

struct Girl {
    enum Act : u8 { Free, Strike, Roll, Hurt, Fallen, Cast, Take, Still };

    Vector place, before; ///< before: at the last step
    s32    heading;
    s32    falling;       ///< down, a step
    Act    act;
    u32    ticks;         ///< of what she does
    u32    blow;          ///< which of the three strikes
    bool   again;         ///< another one is wanted
    u32    safe;          ///< steps in which nothing can hurt her
    s32    health, magic;
    s32    target;        ///< the creature she watches, or -1
    Vector slide;         ///< from a blow, a step
    Body   body;

    void start(const Vector &at, s32 heading);
    void step();
    void draw();
    void hurt(s32 leaves, const Vector &from);
    bool ready() const { return act == Free; }
    /// Bends down for something, and may do nothing meanwhile.
    void take();
};
extern Girl girl;

/// Goes a step, along what is too steep, too deep or solid and not through it.
bool go(Vector &place, const Vector &step, s32 radius, s32 deepest);

// ── Animals ─────────────────────────────────────────────────────────────────

enum class Animal : u8 { None, Crab, Snake, Bat, Jaguar };

struct Creature {
    Animal animal;
    u8     state;
    u8     spawn;     ///< its number among those of the island
    u32    ticks;     ///< in this state
    s32    health;
    Vector place, home;
    s32    heading, turned; ///< turned: which way round it circles
    s32    height;    ///< above the ground, of what flies
    Vector way;       ///< a step, in the middle of a leap
    u32    blow;      ///< the last strike that hit it
    u32    flash;     ///< steps
    u32    solid;     ///< steps that the shadow can be hurt, or that an animal is dazzled
    bool   struck;    ///< it has hit her in this leap already
    Body   body;
};

namespace creatures {
constexpr u32 kMost = 8;
extern Creature all[kMost];

void start();
void step();
void draw();
/// Brings back all that were beaten.
void revive();
void clear();
/// Her stick, with a number for each strike so that it hits everybody once. How many it hit.
u32 strike(const Vector &from, s32 heading, s32 reach, s32 power, u32 blow);
void dazzle(const Vector &from, s32 reach);
/// Somebody dangerous to watch, near and rather ahead: a number, or -1.
s32 nearest(const Vector &from, s32 heading, s32 reach);
bool dangerous(const Creature &creature);
/// The packs of the animals that live near, and of those that may come any moment.
u32 packsNear();
u32 packsNeeded();
Creature *appear(Animal animal, const Vector &at, s32 heading);
/// Another state, whose movement begins now.
void become(Creature &c, u8 state, u32 motion, u32 blend = 4);
/// The jaguar, when it is there. Then there is no other animal.
Creature *jaguar();
} // namespace creatures

/// The shadow jaguar, which is fought in the ravine.
namespace jaguarFight {
/// What it is about to do, for whoever has to get out of the way.
enum class Threat : u8 { None, Leap, Charge, Wave, Swipe, Open };

/// It stands there and waits. Everybody else is gone.
Creature *call(const Vector &at, s32 heading);
/// The fight begins.
void begin();
void step(Creature &c);
void draw(Creature &c);
/// Her stick has hit it: whether that hurt it.
bool struck(Creature &c, s32 power);
void lit(Creature &c);
Threat threat();
s32    wave();       ///< how far the roar's wave has come, or -1
u32    phase();      ///< 0 to 2
bool   beaten();
bool   hidden();     ///< in the ground
/// Its colours: those of a shadow, or its own; or those in which the light breaks out of it.
enum Look : u32 { kOwn, kShadow, kBreaking, kStruck };
void show(Creature &c, Look look, s32 sunk = 0);
/// Its coat goes to VRAM once it is there. Once a step.
void prepare();
/// It is left alone, for another time.
void leave();
} // namespace jaguarFight

/// She wakes on the beach: seen from above, then her face from very near, and then she gets up.
namespace awakening {
/// False when the player has left it out.
void play();
/// While only her face is shown, nothing else is drawn.
bool alone();
/// What has to come from the disc for the next shot, without waiting for it; and what has to be there now.
u32  packsNear();
u32  packsNeeded();
/// Once a picture, after draw::begin().
void draw();
} // namespace awakening

/// The two scenes in the ravine: it comes out of the ground, and it is set free.
namespace ravine {
void meet();
void free();
bool playing();
void draw();
} // namespace ravine

// ── Magic and things to use ─────────────────────────────────────────────────

namespace magic {
void start();
void step();
void draw();
void light(const Vector &from); ///< the flash
bool shining();
/// The nearest fireflies that are there now.
bool fireflies(Vector &at);
} // namespace magic

namespace spots {
void start();
/// What can be used here, if anything; and uses it when the player wants.
void step();
void draw();
/// The nearest fruit there is to eat, nearer than that.
bool fruit(Vector &at, s32 reach);
/// The amber and the flowers in this light.
void shine(const Vector &from, s32 reach);
} // namespace spots

// ── The story ───────────────────────────────────────────────────────────────

/// What is kept on the memory card.
struct Progress {
    enum Flag : u32 { kStick = 1, kLight = 2, kOpen = 4, kJaguar = 8, kEnded = 16, kAmber1 = 32, kAmber2 = 64, kAmber3 = 128, kSnakeSeen = 256, kGate = 512, kTrunk = 1024, kHollow = 2048,
                      kBarrier = 4096, kRavine = 8192, kLockTold = 16384, kSeen = 32768 };
    u32 version;
    u32 flags;
    s32 leaves;       ///< at most
    u32 spring;       ///< where she rested last: 0 nowhere, else its number
    u32 hour;
    u32 steps;        ///< that were played

    bool has(u32 flag) const { return (flags & flag) != 0; }
    void set(u32 flag) { flags |= flag; }
};
extern Progress progress;

namespace story {
void newGame();
void resume(); ///< from what is saved
void step();
/// She has no leaves left.
void fallen();
void opening();
void rest(u32 spring);
void drawScene(); ///< what only a scene has
u32  packsNeeded();
} // namespace story

namespace hours {
enum Hour : u32 { kStorm, kMorning, kAfternoon, kDusk, kNight, kDawn, kHours };
/// Goes over to it within so many steps; 0 is at once.
void turn(u32 hour, u32 steps);
void step();
bool dark(); ///< fireflies are about
u32  now();
} // namespace hours

namespace ambience {
void step();
void quiet();
}

/// Words at the bottom of the picture.
namespace talk {
void say(const char *text, u32 steps = 120);
void step();
void draw();
void clear();
bool silent();
} // namespace talk

namespace hud {
void prompt(const char *text); ///< for this step
void draw();
} // namespace hud

namespace menu {
/// The title, with what is chosen: a new game, or true to go on with the saved one.
bool title();
/// False when the player wants to leave the game.
bool pause();
} // namespace menu

// ── One step of all ─────────────────────────────────────────────────────────

namespace game {
extern Follower  follower;
extern ec_random dice;
extern u32       steps;   ///< since the start
extern u32       frozen;  ///< steps for which a hard blow holds everything still
extern bool      meters;
extern s32       dim;     ///< how much is taken from the picture, up to 255; less than 0 adds white
extern u32       quake;   ///< steps for which the ground shakes

/// Comes to a place from far away: waits until the disc has given what is there.
void arriveAt(const Vector &place);
/// Everything moves on by a step. With @p scene the player has no say in it.
void step(bool scene = false);
/// Shows it, through the camera behind her or another one.
void show(const draw::Camera *camera = nullptr, bool plain = false);
/// Steps and pictures of a scene; the camera is asked for at each. Ends early with Start, when it may.
bool scene(u32 steps, draw::Camera (*camera)(u32 step), bool maySkip = true);
/// Darker or brighter, up to @p to, within so many pictures.
void fade(s32 to, u32 steps, draw::Camera (*camera)(u32 step) = nullptr);
/// Looks around everywhere where one can go, and leaves what each picture cost: see tools/survey.py.
void survey(u32 hour);
/// For tests: what came from the disc, where the game had to wait for it, and what was missing.
void reportStreaming();
/// A number that depends on the state of everything, to compare two machines.
u32 checksum();
} // namespace game
