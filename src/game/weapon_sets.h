#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

#include "game/radar_reveal.h"
#include "xdk/hle.h"

namespace game {

// More weapon sets for matches, PC Weapons, RetroWars's three and Custom, which the game keeps as Random, and any of them edited

// a menu's widget takes a message (0x72820 as tell: page, widget, message, value, value; pc_fighters.cpp): the rows of
// the weapon sets have ours before Random
void TellWeaponSets(X86Context& ctx, uint8_t* base, void (*tell)(X86Context&, uint8_t*));

// the line that explains a menu's chosen value (0x959E0, exit_menu.cpp), from a table that knows the console's sets only
bool ExplainWeaponSet(X86Context& ctx, uint32_t page);

// each frame on the menus' page: Up and Down through its rows, a set's weapons changed on their cards, the loadouts
// added, opened and removed, and a line of keys below for the one selected
void UpdateWeaponSetKeys(X86Context& ctx, uint32_t record, uint32_t page, bool input);
bool ShowsWeaponSets(uint32_t record);  // the page is the one these menus are on
void LeaveWeaponSetPage();              // it was left just now: its overlay goes at once
bool IsWeaponSetKeys(std::string_view text);  // that line: its ~Y stands for the reload key
bool WeaponSetHolds(uint32_t action);         // a menu key (0x72E20's) the page takes for itself, not the game's
// the mouse over the page's cards, at x, y of the page: its arrows and its wheel change one at once; true when taken
bool PointAtLoadouts(X86Context& ctx, uint32_t page, int x, int y, bool click);

bool WeaponSetButton(uint32_t id);  // a choice row of the page with no arrows of its own: the cards, a loadout, Add Loadout

// the multiplayer options name the Player Mods page Weapons and Loadout: its name and description, 0 for other texts
uint32_t LoadoutText(uint32_t id);

// the Game Rules page has Friendly Fire, Location Damage, Team ID, the radar, the weapon auto switch and Health and Armor as rows of
// ours: a record's message (0x92C40), before it for a page gone back from, after it for one opened; from is its caller
void RulesPageMessage(X86Context& ctx, uint32_t record, uint32_t message, uint32_t a, uint32_t from);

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

bool SetStartsRandom();  // the match's set has Randomize as its starting weapon

// the radar, the same for everyone in a match (radar_reveal.h): chosen on the Game Rules page, or by a LAN match's host
RadarMode OwnMatchRadar();                          // as chosen here
void SetMatchRadar(std::optional<RadarMode> mode);  // the host's, none without
RadarMode MatchRadar();

// and whether they take out a better weapon as they pick it up (auto_switch.cpp), chosen the same way; off at first
bool OwnMatchAutoSwitch();                        // as chosen here
void SetMatchAutoSwitch(std::optional<bool> on);  // the host's, none without
bool MatchAutoSwitch();

// for a LAN match, whose weapons everyone has from the host
using MatchWeapons = std::array<uint32_t, 6>;  // the last 0 but for Custom
uint32_t MatchWeaponSet();  // which of those the game keeps as Random
void SetMatchWeaponSet(uint32_t set);
void NewMatchWeaponSets();  // a match begins: the menus are made anew after it
void DropPcWeaponSet();  // PC Weapons chosen where a match can't have them: Random again
void DropRetroWeaponSet();  // the same for RetroWars's
MatchWeapons PickMatchWeapons(X86Context& ctx);      // what Random would have for the next match
void GiveMatchWeapons(const MatchWeapons* weapons);  // in place of what it would have, null no more

}  // namespace game
