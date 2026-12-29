#pragma once
#include <cstdint>
#include <optional>

#include "common/scoreboard.h"
#include "xdk/hle.h"

// The pages before a match, while a session over the local network is on: the game's own page of who plays is the
// lobby, where the host starts the match for everyone.
namespace game {

// that page takes a message (0x891E0 as page: player, page, id, message, ...)
void LanLobby(X86Context& ctx, uint8_t* base, void (*page)(X86Context&, uint8_t*));
void LanLobbyFrame(X86Context& ctx);  // each frame, the menus not in an update
std::optional<scoreboard::Board> LanLobbyBoard();  // everyone who is to play, while that page is up
void PutLanNote(X86Context& ctx, uint32_t record, uint32_t page);  // an online match's code, or that a guest waits
uint32_t LanPage(uint32_t id);  // the page to show for one asked for: a guest chooses its character, no match
// the menu's key (0x72E20's port and action) is the lobby's player options', not the page's: the arrows of the port
// the lobby is picking a player on
bool LanLobbyHolds(uint32_t port, uint32_t action);
bool LanLobbyAsks();  // whether to leave the game: its question is up
bool HostKeepsGame(X86Context& ctx, uint32_t record);  // the back key would end the host's game: asked first, and true
bool LobbyOffers();  // the row picked has choices for X to open, in this lobby or a local match's
// both lobbies': the page's own boxes cut and widened for our rows, its own rows hidden (after each of its updates)
void LayOutLobby(X86Context& ctx, uint32_t page);
void PressLobby(X86Context& ctx, uint8_t* base, void (*page)(X86Context&, uint8_t*));  // its start, minutes kept

}  // namespace game
