#pragma once
#include <cstdint>
#include <utility>

#include "game/blood_pictures.h"

namespace game {

// what a gun shows while one looks through its scope; the sniper rifle's is the game's own
enum class ScopeStyle : uint8_t {
    Sniper, Winter, Crossbow, Rifle, Grenade, Rocket, Sentinel, Aims,
    Aw50f, Dragunov, Aug, L85a1, Tar21, Rpg7, Xm8,  // RetroWars's guns
};

ScopeStyle StyleOfScope(uint32_t weapon);  // by its record
bool HasScope(uint32_t weapon);            // by its record: raising it looks through a scope

// its marks' color, full at half as a sprite's is
uint32_t ScopeColour(ScopeStyle style);

// Our own scopes, with side pixels from the middle to the top of the view. The picture holds the glass and is laid over
// the scene: alpha is how much it hides, grey how much of the marks' color is in it. Black goes round it.
// what is round its glass: how much of the scene it hides, and how much of its color it has, of 1
std::pair<float, float> ScopeSurround(ScopeStyle style);
uint32_t ScopeExtent(ScopeStyle style, uint32_t side);  // pixels the picture is wide and high, even
float ScopeGlassSize(ScopeStyle style);                    // of its glass, in sniper rifle's; 0 for a screen
float ScopeZoomRadius(ScopeStyle style);  // of the zoom's scale, on the black beside the glass
Picture DrawStyledScope(ScopeStyle style, uint32_t side);

// of a weapon's record: aiming shows its scope, hides the gun and keeps the sight in the middle
constexpr uint32_t kAimsThroughScope = 0x40;
bool LooksThroughScope(uint32_t player);
// the scoped SG552 and the launchers are aimed with as the sniper rifles are, through their scopes
void GiveScopes();
// the crosshair was placed, which shows the scope: not while the player flies a guided missile, nor its zoom
void LeaveMissileView(uint32_t controller);
// its player aims no longer, as the game has it for one who dies: no scope, no zoom
void StopAiming(uint32_t controller);
// how many times as large a player's view shows things as a moment ago, while its zoom changes; else 1
float ZoomSmear(uint32_t view);

}  // namespace game
