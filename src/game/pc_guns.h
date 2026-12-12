#pragma once
#include <cstdint>
#include <vector>

#include "xdk/hle.h"

namespace game {

// The PC version's guns in the player's hands: xray\<name>.pcg holds one with the PC's hands and animations

// round a character's draw (0x16C20, fov.cpp): while its first-person model carries one of them, the gun draws in
// place of the console's hands and parts
void BeginHeldGun(X86Context& ctx, uint32_t object);
void EndHeldGun();

// a point of a figure (0x13070, fov.cpp): where the gun that stands in has its muzzle or sheds its shells
void PlaceGunPoint(uint32_t object, uint32_t point, uint32_t position, uint32_t matrix);

bool HidesPart(uint32_t object);  // a part of the console gun one of them stands in for

bool DrawHeldGun(X86Context& ctx, uint32_t item);  // a mesh about to draw (0xDDE50, xray.cpp); true if it must not

// the mesh to draw for a console gun's in others' hands or on the ground while a PC gun stands in for it, else 0
uint32_t WorldGun(X86Context& ctx, uint32_t mesh);

// the text by one of our ids, or asked for at an address where ours belongs, 0 for the game's own
uint32_t PcGunTextAt(uint32_t id, uint32_t from);

// a menu's widget takes a message (0x72820 as tell: page, widget, message, value, value; pc_fighters.cpp): the weapon
// sets have one more row, which the game keeps as Random
void TellWeaponSets(X86Context& ctx, uint8_t* base, void (*tell)(X86Context&, uint8_t*));

// the line that explains a menu's chosen value (0x959E0, exit_menu.cpp), from a table that knows the console's sets only
bool ExplainWeaponSet(X86Context& ctx, uint32_t page);

// a player's action was read (0x6C9A0, keyboard.cpp): the minigun fires once its barrels are up to speed
void HoldFire(X86Context& ctx, uint16_t player, uint32_t action, uint32_t which);

// their sounds (pc_gun_sounds.cpp), from xray\pc_guns.snd
enum class GunSound { kShot, kReload, kReloadEmpty, kDraw, kHolster, kSpinUp, kSpinDown, kCount };
void StartGunSound(X86Context& ctx, uint32_t player, size_t gun, GunSound kind,
                   uint32_t place);  // in place of that player's last
void MoveGunSound(uint32_t player, uint32_t place);
void StopGunSound(uint32_t player);
bool PcGunsInPlay();
int PcGunAt(uint32_t record);  // the PC gun a weapon record is now, in a match or a mission; -1 if none
int PcGunChanging(bool up);  // the PC gun a player is raising, or putting away; -1 if none

// the P90 in a mission, beside the console's weapons (pc_gun_places.cpp puts it there)
constexpr uint32_t kMissionGun = 0x44;     // its record
constexpr uint32_t kMissionShot = 0x0FF1;  // its shot, a sound of ours
uint32_t LendMissionGun(X86Context& ctx);  // the level is loaded: its mesh's resource, 0 if the level cannot have it
uint32_t MissionGunLender();               // the console weapon whose figure and sounds it uses, 0 while it is not there
bool MissionGunInHand();

// the figure's bones have just been posed for its draw: its arms go where the PC's hands are
bool PosesHeldArms(uint32_t object);
void PoseHeldArms(uint32_t instance);

void FreePcGuns(X86Context& ctx);  // the level's tables are about to empty
void ForgetPcGunBuffers();         // the engine let every buffer go

// from xray.cpp: the slot in the engine's table of textures of a DXT1 picture, like the record of a loaded one
uint32_t MakePictureSlot(X86Context& ctx, uint32_t width, uint32_t height, const std::vector<uint8_t>& dxt,
                         uint32_t like);
void FreeMeshBuffers(X86Context& ctx, uint32_t vertex_buffer, uint32_t index_buffer);

}  // namespace game
