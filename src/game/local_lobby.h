#pragma once
#include <cstdint>
#include <optional>

#include "common/scoreboard.h"
#include "xdk/hle.h"

// The game's page of who is to play (0x40000049) for a match of this PC's own, with no network: drawn as the network's
// lobby is (scoreboard.cpp's DrawLobby), with the people of this PC and the bots in line in one table, or in MI6's and
// Phoenix's, and a strip of hints under them where the network's has its chat. Each controller here has a cursor of its
// own, in its colour: player 1, who set the match up, picks any row (arrows or the mouse) and starts (A or Start; Enter
// or Space on the keyboard, as in the network's lobby) or leaves; the others stay on their own rows. X (the menu_x key,
// X on the keyboard) or a click opens a row's choices, as online; the other players' A opens their own too, as they start
// nothing. The choices: its team, a person's health handicap, and for player 1 a bot's removal. The game's rules hold:
// one Bond, both teams to start.
namespace game {

// that page's message while no network session is on (lan_lobby.cpp passes it on)
void LocalLobby(X86Context& ctx, uint8_t* base, void (*page)(X86Context&, uint8_t*));
std::optional<scoreboard::Board> LocalLobbyBoard(X86Context& ctx);  // while that page is up
// the menu's key (0x72E20's port and action) is the lobby's: the other controllers' always, player 1's arrows, A,
// Start and X and, while its choices are open, all its keys
bool LocalLobbyHolds(uint32_t port, uint32_t action);
// the port to read for one the menu asks: the page reads any controller's (0xFFFF), which there is player 1's alone
uint32_t LocalLobbyPort(uint32_t port);
bool LocalLobbyOffers();  // the row player 1 is on has choices for X to open, for the page's line of keys

}  // namespace game
