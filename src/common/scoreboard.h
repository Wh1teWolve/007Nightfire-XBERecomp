#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "common/weapon_wheel.h"

// Multiplayer's scoreboard, shown over the game while its key is held: nothing in the game stops for it. The game side
// (src/game/scoreboard.cpp) says who plays and how they stand, this side draws it over the frame.
namespace scoreboard {

struct Row {
    std::string name;  // UTF-8
    uint32_t character = 0;
    int team = -1;  // 0 and 1, -1 for none
    int rank = 0;   // from 1, the same for equals
    int score = 0, kills = 0, deaths = 0;
    std::string mark;    // what it does for the mode now: carries the flag, stands on the hill
    bool bot = false;
    bool own = false;   // plays on this screen
    bool gone = false;  // has left the match
};
// what a player of this screen did in the match, under its results
struct Own {
    std::string name;
    int accuracy = -1;  // percent, -1 without a shot
    int streak = 0;     // the most kills without a death between them
    wheel::Item weapon;  // the one it killed most with, without a name for none
};
struct Team {
    std::string name;
    int score = 0;
    std::string note;  // how its side of the mode stands
};
constexpr uint32_t kEmblems = 0x1000;  // the teams' pictures among the faces, Phoenix then MI6
constexpr uint32_t kKillsIcon = 0x1002, kDeathsIcon = 0x1003;  // and the HUD's, in white
struct Board {
    std::string mode, map, time;  // time is empty without a limit
    bool teams = false;
    Team team[2];
    int first = 1;  // the team that comes first: that of the player here
    std::string points;  // the name of what the mode counts besides kills, empty for none
    std::vector<Row> rows;  // the best first
    std::vector<Own> own;  // the results' only
    bool results = false;  // the match is over, and this is in place of the columns of the game's own results page
    bool lobby = false;    // none of that yet: only who is to play, in place of the lists of the lobby's page
};

void Show(Board board);  // game thread, each frame it is to be there
void Hide();
bool OverPlay();  // it is up while the match goes on
// the room the lobby keeps for the chat at the foot of its boxes, on the display; false without the lobby
struct Area {
    float left, top, right, bottom;
};
bool ChatRoom(Area& area);
void Draw();  // the host's interface frame (app::DrawUi)

}  // namespace scoreboard
