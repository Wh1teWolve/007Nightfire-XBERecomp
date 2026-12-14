#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

#include "xdk/hle.h"

namespace game {

// Two more weapon sets for matches, PC Weapons and Custom, which the game keeps as Random, and any of them edited

// a menu's widget takes a message (0x72820 as tell: page, widget, message, value, value; pc_fighters.cpp): the rows of
// the weapon sets have ours before Random
void TellWeaponSets(X86Context& ctx, uint8_t* base, void (*tell)(X86Context&, uint8_t*));

// the line that explains a menu's chosen value (0x959E0, exit_menu.cpp), from a table that knows the console's sets only
bool ExplainWeaponSet(X86Context& ctx, uint32_t page);

// each frame on the menus' page: with the sets' row selected, the action key opens the set's weapons to change and the
// reload key undoes that (X and Y on a controller), and a line below the rows names both
void UpdateWeaponSetKeys(X86Context& ctx, uint32_t record, uint32_t page, bool input);
bool IsWeaponSetKeys(std::string_view text);  // that line: its ~X and ~Y stand for those keys

// the set's name where the page before a match asks for Random's, 0 for the game's own
uint32_t WeaponSetText(uint32_t id, uint32_t from);

// Custom has a weapon more than the game's sets: a row for it on the Player Mods page, made as the loader finishes the
// page's last (exit_menu.cpp), and places in the level, whose records (pc_gun_places.cpp) are changed while they are read
void AddSixthRow(X86Context& ctx, uint32_t record, uint32_t finished);
uint32_t ModsRowDefinition(uint32_t record, uint32_t def);  // what to make a widget from: that page's rows sit higher
void ShareWeaponPlaces(uint32_t list, uint32_t size);
void PutBackWeaponPlaces();
void LayMoreWeapons(X86Context& ctx);  // on spots the level does not have, after it

// a pickup in a match and what it has of its own, each frame
void LightPickup(uint32_t pickup, uint32_t own);

// a weapon's name as the rows have it, a PC gun by its own number
uint32_t MatchWeaponName(X86Context& ctx, uint32_t weapon);

// the radar, on or off for everyone in a match: chosen on the Player Mods page, or by a LAN match's host
bool MatchRadar();                           // as chosen here
void SetMatchRadar(std::optional<bool> on);  // the host's, none without
bool RadarShown();

// and whether they take out a better weapon as they pick it up (auto_switch.cpp), chosen the same way; off at first
bool OwnMatchAutoSwitch();                        // as chosen here
void SetMatchAutoSwitch(std::optional<bool> on);  // the host's, none without
bool MatchAutoSwitch();

// for a LAN match, whose weapons everyone has from the host
using MatchWeapons = std::array<uint32_t, 6>;  // the last 0 but for Custom
uint32_t MatchWeaponSet();  // which of those the game keeps as Random
void SetMatchWeaponSet(uint32_t set);
void DropPcWeaponSet();  // PC Weapons chosen where a match can't have them: Random again
MatchWeapons PickMatchWeapons(X86Context& ctx);      // what Random would have for the next match
void GiveMatchWeapons(const MatchWeapons* weapons);  // in place of what it would have, null no more

}  // namespace game
