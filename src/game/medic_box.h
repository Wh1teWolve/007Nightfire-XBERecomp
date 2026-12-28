#pragma once
#include <cstdint>
#include <optional>
#include <span>

#include "common/lan.h"
#include "game/weapon_models.h"
#include "xdk/hle.h"

// The medic box, a match's pickup: half of full health to whoever is hurt, never past full (models\medic_box.pcg,
// tools/gadgets/make_medic_box.py). The Game Rules page's Health and Armor says whether armor, boxes or both lie on a
// map, on the places the map has for armor; one with none gets a box near its middle. To the game a box is armor that
// lies there, so computer players go for it, it turns and it comes back as armor does.
namespace game {

enum class Supplies : uint32_t { Armor, Health, Both };  // as it goes over the network

Supplies OwnMatchSupplies();  // as chosen here, kept
void SetOwnMatchSupplies(Supplies supplies);
void SetMatchSupplies(std::optional<Supplies> supplies);  // a LAN host's, none without
Supplies MatchSupplies();

// A match's level comes, its things' records read (pc_gun_places.cpp): what lies on each place, the same on every copy
// of a match over the network. Then the box of a map without armor, once its other things are there.
void PlanMedicBoxes(X86Context& ctx, uint32_t list, uint32_t size);
void LayMedicBox(X86Context& ctx);
// a pickup is to be laid (0xA7380, weapon_sets.cpp), what it is and where: false for one that stays away. Then as it lies.
bool MayLaySupplies(uint32_t what, uint32_t at);
void LaidSupplies(uint32_t what, uint32_t at, uint32_t pickup);

float MedicBoxGlow();  // how bright they all are now, up to 1
bool IsMedicBox(uint32_t object);
// someone is at a pickup (0xA7710, auto_switch.cpp), its own data with it: true for a box, taken or not
bool TouchMedicBox(X86Context& ctx, uint32_t pickup, uint32_t own, uint32_t who);
void TakeMedicEvent(X86Context& ctx, const lan::Event& event);  // one was taken on another copy
// the box and the light of its sign in place of the mesh the game draws there (weapon_models.cpp): how many, none without its file
size_t DrawMedicBox(X86Context& ctx, uint32_t item, uint32_t record, uint32_t matrix, WeaponDraw* draws);
void FreeMedicBox(X86Context& ctx);  // the level's mesh goes
void ForgetMedicBuffers();           // the game let go of all buffers

}  // namespace game
