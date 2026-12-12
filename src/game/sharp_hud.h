#pragma once
#include <cstdint>

struct X86Context;

// The crosshair, the sniper scope and the mark on a grapple point drawn for the screen's own pixels, in place of small pictures stretched over it,
// the modern radar in place of the game's red one or that one in another colour, and the line of health, whose pictures single player has no texture numbers for.
namespace game {

enum class Sharp : uint8_t { No, Crosshair, Scope, GrapplePoint, BarFrame, BarHealth, BarArmour, Radar, RadarTinted, RadarDot };

void MarkSharp(uint32_t item, Sharp what);  // a 2D item, until it is made anew
void ForgetSharp(uint32_t item);
Sharp SharpItem(uint32_t item);

// a sprite about to be queued, its place on the 640x480 frame after the widescreen's
struct SharpSprite {
    uint32_t item;
    float x, y, w, h;
    uint32_t colour;
};
// false when the game's own picture is to be drawn, with the colour and the place as they are then in sprite
bool DrawSharp(X86Context& ctx, Sharp what, SharpSprite& sprite);
void OwnCrosshair(uint32_t item, uint32_t player);  // whose crosshair it is, for a team's colour
void EndSharp();  // its sprites are drawn: the next sprite sets its texture again

void PrepareScope();  // begins the scope's picture on a thread, so that raising it does not wait

}  // namespace game
