#pragma once
#include <cstdint>

struct X86Context;

// What the driving missions' HUD has besides the game's own: a speed beside the health ring, a radar in the cars, a
// depth scale round the submarine's aiming ring, the remote torpedo's readouts and the armoured jeep's. Each is drawn after the piece of the
// HUD it sits with, in the same box of the screen.
namespace driving {

bool PlayerInSub();  // mouse.cpp: the player's submarine ran its physics just now

void DrawHealthRim(X86Context& ctx);  // round the health ring
// at an image's draw (0xD69A0, thiscall on the HUD's renderer): where the health ring's border goes, for its rim
void NoteImage(uint32_t renderer, uint32_t image, int32_t x, int32_t y);
void DrawSpeed(X86Context& ctx);
void DrawRadar(X86Context& ctx);
void DrawDepth(X86Context& ctx);
// a picture of the weapon beside its name
void DrawWeaponIcon(X86Context& ctx);
// its missiles, its torpedoes or its machine gun's belt
void DrawVehicleAmmo(X86Context& ctx);
// the armoured jeep's
void DrawJeepCompass(X86Context& ctx);
// the game's panel is drawn in between; its frame is drawn again finer
void DrawTorpedo(X86Context& ctx, uint32_t hud, void (*panel)(X86Context&, uint8_t*), uint8_t* base);

// the HUD's every frame: counts the Aston Martin's crashes for an achievement
void WatchCrashes(X86Context& ctx);
// an achievement just unlocked, right of the screen under the radar
void DrawUnlockNotice(X86Context& ctx);

}  // namespace driving
