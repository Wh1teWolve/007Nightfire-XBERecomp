#pragma once
#include <cstdint>

struct X86Context;

// What a player sees through a guided missile, a small helicopter or tank driven by remote, or a Phoenix Ronin aimed
// by it, in place of the game's red, blue and green pictures: a light tint, a thin sight, and a compass, scales and
// readouts that move as the craft does.
namespace game {

struct SharpSprite;

// the panel of either view did its frame: its items are marked for the two below and the craft's place and speed read
void FlightFrame(uint32_t controller, uint32_t slot, bool missile);
// a panel's items are new, and the game leaves them as they are: the Phoenix Ronin's view, the Phoenix Samurai's sight
void RoninPanelMade(uint32_t controller, uint32_t slot);
void SamuraiPanelMade(uint32_t controller, uint32_t slot);
bool DrawFlightView(X86Context& ctx, const SharpSprite& s);    // the whole of it, for one item of the panel
bool DrawFlightTarget(X86Context& ctx, const SharpSprite& s);  // round someone the missile could hit
// the laser rifle's: the game's two long lines and open cross, with the way one looks, the zoom and the charge on them
bool DrawSamuraiSight(X86Context& ctx, const SharpSprite& s);
// the Micro-Camera's: the game's ring made sharp, and what a camera tells round it; its other marks stay the game's
void CameraPanelMade(uint32_t controller, uint32_t slot);
bool DrawCameraSight(X86Context& ctx, const SharpSprite& s);
// the glasses' battery in the camera's look: a panel's three items of it, the first of which draws all
enum class Battery : uint8_t { Console, Drawn, Hidden };
void ShowBattery(uint32_t controller, uint32_t slot, uint32_t first, Battery how);
bool DrawGlassesBattery(X86Context& ctx, const SharpSprite& s);

}  // namespace game
