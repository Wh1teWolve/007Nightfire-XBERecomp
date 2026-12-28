#pragma once
#include <cstdint>
#include <span>

#include "game/bones.h"

namespace game {

// Twelve of the game's weapons in shapes of our own (models\sg552.pcg, sg552_arctic.pcg, delta_repeater.pcg, spas12.pcg,
// mgl.pcg, mp9.pcg, mp5k.pcg, scorpion.pcg, sentinel.pcg, xm29.pcg, timed_charge.pcg; tools/gadgets/make_weapons.py; proximity_grenade.pcg,
// make_proximity_grenade.py): the SG 552 with its scope, the white silenced one,
// the crossbow, the shotgun, the grenade launcher, the Ruger MP9, the MP5K, the two rocket
// launchers (one plain, one with a guidance computer), the AIMS-20, the satchel charge and the proximity grenade, in the player's hands, others'
// and on the ground, in missions and matches. The game's hands, movements and play stay, but for the MP9's second mode
// (mp9_silencer.h). The charge's figures and row of lights show the seconds left, the AIMS-20's six lights its grenades. A copy without a file keeps the game's.
// The missions' wall keypads (keypad_model.h) are drawn from here too.
// The crossbow's exploding arrows (exploding_arrows.h) have a head of their own over it, delta_repeater_exp.pcg.

struct WeaponDraw {
    uint32_t mesh = 0;  // the record to draw in the mesh's place
    bones::M at;
};
// what to draw in place of a mesh with its matrix (0xDDE50, xray.cpp), item what the game has it loaded as; false for what
// is not theirs. One that lies about has its lowest point where the game's has it, or on the floor if that is under it.
bool WeaponModel(X86Context& ctx, uint32_t item, uint32_t mesh, uint32_t matrix, std::span<const WeaponDraw>& draws);
bool LauncherModelsHere();  // else a band tells the two apart (gun_look.h)
bool Mp9ModelHere();  // mp9.pcg's, whose silencer is mp9_silencer.h's
bool OwnAims();  // the AIMS-20 is ours
// a character with the MP5K, whose left hand the aiming pose, a rifle's, holds out past the end of the gun
bool HoldsMp5k(uint32_t object);
void GripMp5k(uint32_t instance);  // the arm is bent back to the grip the hand has at the hip (bones.cpp)
void FreeWeaponModels(X86Context& ctx);  // the level's meshes go
void ForgetWeaponBuffers();              // the game let go of all buffers

}  // namespace game
