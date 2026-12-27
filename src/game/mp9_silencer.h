#pragma once
#include <cstdint>
#include <optional>

#include "game/bones.h"

struct X86Context;

namespace game {

// The Ruger MP9 (record 0x12) and the PC version's silenced one are one gun here: its other mode (0x13), the console's
// single shots, is the silencer, screwed on and off by the left hand, as the MP5K has it. Its model is weapon_models.h's:
// a copy without models\mp9.pcg keeps the console's modes and the PC's second gun.
constexpr uint32_t kMp9 = 0x12, kMp9Silenced = 0x13;
constexpr uint32_t kSilencedMp9Gun = 1;  // the PC's, by its number (pc_guns.cpp)

bool Mp9Here();  // the model is
// the weapon a match or a loadout has for one asked for: the PC's silenced MP9 is this one
uint32_t WithoutPcMp9(uint32_t weapon);
void ForgetMp9Changes();  // the level goes, and the hands that were at it
void SilenceMp9(uint32_t record);  // 0x13's becomes the silenced mode, once; not while it is lent

void Mp9Frame(X86Context& ctx, uint32_t player);  // each frame of the first-person weapon (0xBCAA0)
bool PosesMp9Hand(uint32_t object);  // a first-person figure that holds it, at rest or at the change
void PoseMp9Hand(uint32_t instance);

// what of a gun is being drawn (gun_look.h): the silencer's place from the gun's own, none while it is off
std::optional<bones::M> Mp9SilencerAt(const bones::M& gun);

// a sound of a player's figure as it fires: the silenced one's shot has another number
uint32_t Mp9Sound(uint32_t object, uint32_t id);

}  // namespace game
