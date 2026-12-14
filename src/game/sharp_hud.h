#pragma once
#include <cstdint>

struct X86Context;

// The crosshair, the sniper scope and the mark on a grapple point drawn for the screen's own pixels, in place of small pictures stretched over it,
// the modern radar in place of the game's red one or that one in another colour, the line of health, whose pictures single player has no texture numbers for,
// and the modern health bar in its place.
namespace game {

enum class Sharp : uint8_t { No, Crosshair, Scope, ScopeSide, GrapplePoint, BarFrame, BarHealth, BarArmour, Radar, RadarTinted, RadarDot, ModernBar,
                             Flight, FlightTarget, Samurai, Sight, CameraFrame, CameraSight, GlassesBattery, Silo, SuitHud, EnergyBar, AmmoRounds, Hidden };

void MarkSharp(uint32_t item, Sharp what);  // a 2D item, until it is made anew
void ForgetSharp(uint32_t item);
Sharp SharpItem(uint32_t item);

// what the modern health bar shows, of 1 each
struct BarLevels {
    float health = 0, armour = 0;
};
void MarkModernBar(uint32_t item, const BarLevels& levels);

// the pixels of the target the HUD draws on
struct Screen {
    float w, h;
};
Screen HudScreen();

// a sprite about to be queued, its place on the 640x480 frame after the widescreen's
struct SharpSprite {
    uint32_t item;
    float x, y, w, h;
    uint32_t colour;
};
// false when the game's own picture is to be drawn, with the colour and the place as they are then in sprite
bool DrawSharp(X86Context& ctx, Sharp what, SharpSprite& sprite);
void OwnCrosshair(uint32_t item, uint32_t player);  // whose crosshair it is, for a team's colour
void OwnScopeSides(uint32_t left, uint32_t right, uint32_t player);  // the black beside that scope
void OwnScope(uint32_t item, uint32_t player);      // whose scope it is, whose turning moves what its glass reflects
void OwnSight(uint32_t item, uint32_t player);      // whose view through the AIMS-20's sight the item covers
void EndSharp();  // its sprites are drawn: the next sprite sets its texture again

void PrepareScope();  // begins the scope's picture on a thread, so that raising it does not wait

}  // namespace game
