#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

#include "xdk/hle.h"

// A character's bones, for feet.cpp and ragdoll.cpp. The object's instance (+0xB8, +0x58 in) has a world matrix a bone
// (+0x40), which 0xDD290 makes; the human skeleton has 73, its pelvis first. From 007 Nightfire Remastered (MIT,
// third_party/nightfire_remastered).
namespace bones {

using kernel::G;
using kernel::R32;

// objects
inline constexpr uint32_t kRoom = 0x20;
inline constexpr uint32_t kPosition = 0x24;  // a character's middle
inline constexpr uint32_t kYaw = 0x40;
inline constexpr uint32_t kHolder = 0xB8;
inline constexpr uint32_t kObjectData = 0xBC;
inline constexpr uint32_t kObjectType = 0xDB;
inline constexpr uint8_t kCharacter = 2;  // an NPC or a bot
inline constexpr uint8_t kPlayer = 3;
inline constexpr uint32_t kHealth = 0x90;  // float, in the character's data
inline constexpr uint32_t kPlayerHealth = 0x824;  // float, in a player's
// the instance
inline constexpr uint32_t kModel = 0x1C;
inline constexpr uint32_t kWorld = 0x40;
inline constexpr uint32_t kMade = 0x50;
inline constexpr uint32_t kWorldMade = 4;  // its bit in kMade, this frame's

inline constexpr uint32_t kBones = 73;
inline constexpr uint32_t kMatrixSize = 0x3C;
inline constexpr uint32_t kNoParent = 0x7F;

struct V {
    float x = 0;
    float y = 0;
    float z = 0;
};
inline V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V operator*(V a, float k) { return {a.x * k, a.y * k, a.z * k}; }
inline float Dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V Cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float Length(V a) { return std::sqrt(Dot(a, a)); }
inline V Unit(V a) {
    float l = Length(a);
    return l > 1e-9f ? a * (1 / l) : V{};
}
inline V Mix(V a, V b, float t) { return a + (b - a) * t; }
inline bool Finite(V a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }
inline constexpr V kUp{0, 1, 0};

// a world matrix: a point p goes to p.x r0 + p.y r1 + p.z r2 + t
struct M {
    V r[3];
    V t;
};
inline constexpr M kSame{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, {}};
inline V Turned(V v, const M& m) { return m.r[0] * v.x + m.r[1] * v.y + m.r[2] * v.z; }

// what a shape takes up in its own space
struct Box {
    V low, high;
};
// how far below its place its lowest corner is with a matrix, as a height
inline float Lowest(const Box& b, const M& m) {
    return (std::min)(b.low.x * m.r[0].y, b.high.x * m.r[0].y) + (std::min)(b.low.y * m.r[1].y, b.high.y * m.r[1].y) +
           (std::min)(b.low.z * m.r[2].y, b.high.z * m.r[2].y);
}

M Load(uint32_t at);
void Store(uint32_t at, const M& m);
M Then(const M& a, const M& b);  // a, then b
bool Inverse(const M& m, M& out);
M Between(const M& a, const M& b, float part);  // the short way from a to b
// the turn about pivot that takes unit a to unit b the short way
M TurnAbout(V a, V b, V pivot);

// where a line from a to b first meets the level or an object but this one
struct Hit {
    bool met = false;
    V at;
    V normal = kUp;
    uint32_t on = 0;  // the object met, none for the level itself
    uint8_t material = 0;  // none for a level's invisible lid and its sky
};
inline constexpr uint32_t kFloorPasses = 0x0C;  // a player's floor
inline constexpr uint32_t kLevelOnly = 0x90;    // past objects and the rooms' furnishings
Hit Ray(X86Context& ctx, uint32_t object, V a, V b, uint32_t passes = kFloorPasses);
// the same from a room of the level, past no object
Hit RayFrom(X86Context& ctx, uint32_t room, V a, V b, uint32_t passes);
// the room of the level a place is in, 0 for none
uint32_t RoomAt(X86Context& ctx, V at);

// true for an instance with the human skeleton; parents has a byte a bone, kNoParent in its low 7 bits for none
bool Human(uint32_t instance, uint32_t& parents);
inline uint32_t Parent(uint32_t parents, uint32_t bone) { return G<uint8_t>(parents + bone) & 0x7Fu; }

// how far the top of a character's head was over its middle as last drawn; none when that is a while ago
std::optional<float> HeadOver(uint32_t object);

// seconds of play this frame, none while the game is paused
float FrameSeconds();

}  // namespace bones

namespace game {

// a character's bones as just posed, for each to change; BodyFalls is true for a body it laid
void LeaveFootprints(X86Context& ctx, uint32_t object, uint32_t instance);
void FeetOnGround(X86Context& ctx, uint32_t object, uint32_t instance, uint32_t parents);
// the height of the floor a cutscene walks this character on where the level has a step it forgot (cutscene_actors.cpp)
std::optional<float> CutsceneFloor(uint32_t object);
bool BodyFalls(X86Context& ctx, uint32_t object, uint32_t instance, uint32_t parents);
// whether a body has to be posed again this frame: the game stops making the bones of one that has lain for a while
bool BodyMoves(uint32_t object);
// a bullet that went into a body at a place, its way (unit)
void ShoveBody(uint32_t object, const float at[3], const float way[3], float strength = 1);
// an explosion, for the bodies lying in its reach and those who die of it
void BlastBodies(X86Context& ctx, const float at[3], float radius);
void ForgetRagdoll(uint32_t object);  // the game frees it
// at becomes where a body laid here is; left alone for any other
void BodyPlace(uint32_t object, float at[3]);

}  // namespace game
