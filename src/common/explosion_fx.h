#pragma once
#include <array>
#include <cstdint>

#include "d3d/occlusion.h"

// What an explosion throws and leaves, for both the missions on foot (game/explosions.cpp) and the driving missions
// (driving/explosions.cpp), which tell it where explosions go off, how the game's clock goes and how their views see
// the world. IMPROVED EXPLOSIONS (game::Opt().explosions): fire, smoke, sparks, chips of debris and a ring of dust,
// drawn by each view over its scene (d3d/particles_hlsl.h); on foot the scorch marks they leave on the floor.
// EXPLOSION SHAKE (game::Opt().explosion_shake): a light shake of the views near one.
namespace fx {

using Params = std::array<float, gpu::kOcclusionMostParams>;
// a world place (w 1) or direction (w 0) in the view being drawn: x right, y up, z ahead
using ToView = void (*)(const float (&world)[3], float w, float* out);

// what rays found round an explosion: sparks and chips bounce off it, smoke spreads under the ceiling
struct Room {
    float floor = -1e9f;
    float ceiling = 1e9f;
    std::array<float, 8> wall{1e9f, 1e9f, 1e9f, 1e9f, 1e9f, 1e9f, 1e9f, 1e9f};  // how far each way, round from +x toward +z
    bool floor_known = false;
    float floor_normal[3] = {0, 1, 0};  // the floor's under the explosion, a scorch lies along it
    // the floor's heights on a square of places kGroundStep apart about the explosion, row by row from -x -z; -1e9 where
    // a ray met none. Without them (ground_known false) all that falls lands on the flat floor under it
    static constexpr int kGround = 9;
    static constexpr float kGroundStep = 1.0f;
    std::array<float, kGround * kGround> ground{};
    bool ground_known = false;
};

void Clear();                // a new level
void Step(float seconds);    // the game's time since the last step; nothing moves while it is paused
float Clock();               // seconds of play stepped so far

// an explosion of a radius (metres); scorch: it leaves a mark where the floor is near; grow: all it throws that many
// times as big, as many and as fast (the driving missions' cars' and rockets', seen from further off); close: its fire,
// smoke and chips, which fill the view of an eye near it, that many times as big and as fast, fewer too, while its
// sparks stay all there
void Burst(const float (&at)[3], float radius, const Room& room, bool scorch, float grow = 1, float close = 1, float brief = 1);
// a bullet's hit in snow (normal the surface's): flakes kicked up off it that fall back and settle, and a little powder
void Spray(const float (&at)[3], const float (&normal)[3]);
// a shot's or an explosion's splash on water whose surface is at at[1] (size 1 a bullet's, up to 7 a blast's in it): a
// column of it thrown up with a crown round its foot, drops that fall back into it, a little mist, and waves spreading
// over it. Drawn whatever IMPROVED EXPLOSIONS is
void Splash(const float (&at)[3], float size);
// one of the game's fire or smoke sprites that gave way: a flame or a puff of ours in its place now and then
void Puff(const float (&at)[3], float size, bool smoke);
// gas let out of a barrel, whose end is at at and which points along way: a short jet of it and the smoke it leaves,
// drifting on a little. Drawn whatever IMPROVED EXPLOSIONS is
void GunSmoke(const float (&at)[3], const float (&way)[3]);
// a screen or the like that dies: a short burst of sparks out of its glass (normal its way out) and a wisp of smoke. Drawn
// whatever IMPROVED EXPLOSIONS is
void Sparks(const float (&at)[3], const float (&normal)[3]);
// the flash of a rifle fired far off, at its muzzle: seen from any distance, not from near by. Drawn whatever
// IMPROVED EXPLOSIONS is
void FarFlash(const float (&at)[3]);
// put out the fire, smoke and sparks begun this moment within radius of at: the game's fire for an explosion that
// turned out to be under water, made (Puff) before it went off
void Douse(const float (&at)[3], float radius);

// VOLUMETRIC SMOKE: a smoke grenade's puff at at (the can), each lasting puff_seconds: they gather into one cloud that
// grows while the can puffs and thins out once the last puff is done; steps: how finely each view steps through it
void SmokeCloud(const float (&at)[3], float puff_seconds, int steps);

void Draw(Params base, ToView to_view);          // after a view's additive effects
void DrawScorches(Params base, ToView to_view);  // after a view's opaque scene

// an explosion that shakes the views near it
void Jolt(const float (&at)[3], float radius);

// how strong an explosion's light on what is near is, 0 to 1, this many seconds after it: up over a tenth of a second
// and down with its fire, slowly at the end
constexpr float kBlastLightSeconds = 1.8f;
float BlastLight(float seconds);
// how near an eye is to explosions that just went off, 0 to 1, for the shake and the bass
float Closeness(const float (&eye)[3]);
// the turn (radians: about the view's up, right and ahead) that shakes a view at eye now; false for none
bool Shake(const float (&eye)[3], float (&turn)[3]);

}  // namespace fx
