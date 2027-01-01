#pragma once
#include <cstdint>

struct X86Context;

// The crosshair, the sniper scope and the mark on a grapple point drawn for the screen's own pixels, in place of small pictures stretched over it,
// the modern radar in place of the game's red one or that one in another colour, the line of health, whose pictures single player has no texture numbers for,
// and the modern health bar in its place.
namespace game {

enum class Sharp : uint8_t { No, Crosshair, Scope, ScopeSide, GrapplePoint, BarFrame, BarHealth, BarArmour, Radar, RadarTinted, RadarDot, RadarSquare, RadarSiteA, RadarSiteB, RadarBomb, ModernBar,
                             Flight, FlightTarget, Samurai, Sight, CameraFrame, CameraSight, GlassesBattery, Silo, SuitHud, EnergyBar, AmmoRounds, Hidden, BreathBar, BreathHand };

void MarkSharp(uint32_t item, Sharp what);  // a 2D item, until it is made anew
void ForgetSharp(uint32_t item);
Sharp SharpItem(uint32_t item);

// what the modern health bar shows, of 1 each
struct BarLevels {
    float health = 0, armour = 0;
};
void MarkModernBar(uint32_t item, const BarLevels& levels);

void TurnRadar(uint32_t item, float turn);  // the modern radar's marks round its rim, radians clockwise
void CenterItem(uint32_t item);  // it keeps to the middle of its view, not to its panel's side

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
// a thin sharp ring round the health wheel: its middle and radius on the 640x480 frame, after the widescreen's
void DrawWheelRim(X86Context& ctx, uint32_t item, float x, float y, float radius, uint32_t colour);  // RGBA, 0x80 whole
// the mark on a grapple point, its middle on the 640x480 frame; like: an item whose texture is the queue's
void PaintGrapplePoint(X86Context& ctx, uint32_t like, float x, float y, uint32_t colour);
void EndSharp();  // its sprites are drawn: the next sprite sets its texture again
void AfterSharp(X86Context& ctx);  // the game drew a marked item itself: what goes over it

// as a level starts: lets the last level's scope pictures go
void PrepareScope();
// each frame for a player (controller): begins on a thread the picture of each scope of the guns he carries, once each,
// so that raising one does not wait; the other scopes are not made
void PrepareCarriedScopes(uint32_t controller);

}  // namespace game
