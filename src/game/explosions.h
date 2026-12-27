#pragma once
#include <array>
#include <cstdint>

#include "xdk/hle.h"

// IMPROVED EXPLOSIONS (game::Opt().explosions) and EXPLOSION SHAKE (game::Opt().explosion_shake) in the missions on foot:
// what explosions throw and leave is common/explosion_fx.h; here where they go off, the rays round them and the views.
namespace game {

// an explosion (0x690A0): what went off, its place in the world, its radius (metres); true if it went off under water
bool Explode(X86Context& ctx, uint32_t owner, const float (&at)[3], float radius, bool pop = false);
// once a frame, before the scene is drawn: the game's own show of an explosion under water a moment ago, its fire,
// smoke, flash and bits, kept hidden while it lasts; the water thrown up stands for it
void HideUnderWaterBlasts();
// whether a light here is the one the game made for an explosion under water a moment ago, which lights nothing
bool UnderWaterBlastLight(const float (&at)[3]);
// a sprite about to be made (0xCD140's arguments off esp): true when it is the game's fire or smoke, which it then
// stands for with its own; HideSprite makes the sprite made invisible
bool TakeSprite(X86Context& ctx);
// each frame (keyboard.cpp): the smoke grenades' clouds go on four times as long
void SmokeFrame(X86Context& ctx);
void HideSprite(uint32_t sprite);
// while a hit's flash is made, which has the fireball's picture: it stays the spark the game draws
void HitFlash(bool making);
// the smoke a rocket has left between two places (0xCD140's sprites without IMPROVED EXPLOSIONS); room: its object's
void RocketSmoke(X86Context& ctx, uint32_t room, const float (&from)[3], const float (&to)[3]);
// the puff of gas a barrel lets out with a hook or the like, its end at from
void GunSmoke(const float (&from)[3], const float (&way)[3]);
// a computer player's round is made (0x211F0) with this weapon record, from this place (three floats): in Chain Reaction
// its snipers' flashes are seen from afar
void SniperFlash(uint32_t record, uint32_t origin);
// a view's, in its camera: the particles after its additive list, the scorch marks after its opaque list
void DrawExplosions();
void DrawScorches();
// the camera a local player's view is about to be drawn from (0xDD950), shaken near an explosion; put back after
bool ShakeCamera(uint32_t view, std::array<float, 15>& saved);
void UnshakeCamera(uint32_t view, const std::array<float, 15>& saved);

}  // namespace game
