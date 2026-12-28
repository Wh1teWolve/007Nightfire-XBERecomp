#pragma once
#include <array>
#include <cstdint>
#include <string>

#include "common/match_slots.h"
#include "game/xray.h"
#include "xdk/hle.h"

namespace game {

// Gun Game, one more multiplayer mode: everyone goes through the same weapons in the same order, a kill a weapon, and
// the first to get one with the last wins. To the game it is Arena, with the points as the place in that order.

bool GunGame();  // the mode chosen, or the match's
void SetGunGame(bool on);
// Sharpshooter, another: Arena, where everyone has the same weapon, and all change to another together every so many seconds. Which
// ones and in what order is drawn for each match, from the weapons Gun Game would go through but those without a trigger to
// pull. The time the match has been played tells the weapon, on every copy of a LAN match alike.
bool Sharpshooter();
void SetSharpshooter(bool on);
constexpr uint32_t kLeastTurn = 10, kMostTurn = 120;  // seconds a weapon, by tens
uint32_t SharpshooterTurn();  // 90 unless chosen otherwise on the Weapons and Loadout page
void SetSharpshooterTurn(uint32_t seconds);
// Gun Game goes through RetroWars's weapons instead, and ends with the knife, or through the best of all of them: chosen on the
// Weapons and Loadout page, where the match may have them
enum class GunGameSet : uint32_t { Nightfire, RetroWars, Mixed };
bool GunGameRetroOffered();
GunGameSet GunGameGuns();
void SetGunGameGuns(GunGameSet set);
void ArmGunGame();                 // a match's weapons are picked (0xA8030, weapon_sets.cpp)
void GunGameFrame(X86Context& ctx);  // gives those who went up or down their weapon

// round whatever counts a death: the points go up or down by one, never below none, and the last only with the last weapon.
// In a LAN match they are the host's to count.
class GunGameCount {
public:
    GunGameCount();
    ~GunGameCount();
    GunGameCount(const GunGameCount&) = delete;
    GunGameCount& operator=(const GunGameCount&) = delete;

private:
    bool on_;
    std::array<float, match_slots::kAll> before_{};
};
bool GrappleOut(uint32_t player);  // a person's grapple is in hand, or on its way there
float GunGameLost(int slot);  // the points its last death by its own doing took

// the points to win, in place of those chosen for the other modes, while it lasts
class GunGameLimit {
public:
    GunGameLimit();
    ~GunGameLimit();
    GunGameLimit(const GunGameLimit&) = delete;
    GunGameLimit& operator=(const GunGameLimit&) = delete;

private:
    bool on_;
    uint32_t chosen_ = 0;
};

std::string GunGameWeapon(X86Context& ctx, uint32_t slot);  // the name of the one a player is at, UTF-8

// the menus' part: our texts by their id, 0 for any other; the mode's row (0x7CF70, pc_fighters.cpp), 0 for any other;
uint32_t GunGameText(uint32_t id);
constexpr uint32_t kGunGamePicture = 0x3000E00;  // past the game's pictures and our others
constexpr const char* kGunGamePictureName = "gun_game";
constexpr uint32_t kSharpshooterPicture = 0x3000E03;  // after the round modes'
constexpr const char* kSharpshooterPictureName = "sharpshooter";
XrayPicture SharpshooterPicture();
XrayPicture GunGamePicture();
uint32_t GunGameHostPicture();  // the game's own that it goes by, and without it
uint32_t GunGameRow(uint32_t rows, uint32_t mode);
// the list of modes with ours in it: put on the row of the one chosen (0x759D0 as place, false for another list), and its
// messages (0x87460 as tell; both pc_maps.cpp)
bool PlaceModeList(X86Context& ctx, uint8_t* base, void (*place)(X86Context&, uint8_t*));
void ModeList(X86Context& ctx, uint8_t* base, void (*tell)(X86Context&, uint8_t*));
// the options' row of points (0x72820 as tell) has only ours; true if it was one of that row's messages
bool TellGunGamePoints(X86Context& ctx);

}  // namespace game
