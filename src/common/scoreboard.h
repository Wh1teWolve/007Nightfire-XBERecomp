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
    enum class Carry : uint8_t { None, Flag, Drive, Key, Crystal, Hill };
    Carry carry = Carry::None;  // what it carries for the mode, or the hill it holds, shown as an icon after its name
    bool bot = false;
    bool own = false;   // plays on this screen
    bool gone = false;  // has left the match
    uint16_t key = 0;   // the lobby's: lan::Key
    bool muted = false;  // its chat is not heard here
    int bars = -1;       // how good its connection is, 1 to 4, -1 none shown
    int pad = 0;          // the local lobby's: whose controller plays it, 1 to 4, 0 for none
    std::string handicap;  // and its health handicap, as "+25", empty for none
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
constexpr uint32_t kDriveIcon = 0x1004;  // the data drive Industrial Espionage's carrier has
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
    // in the lobby anyone may pick a row, and what can be done to the one picked opens under it
    bool host = false;  // may pick
    int picked = -1;  // of rows
    std::vector<std::string> choices;
    int choice = -1;  // -1 while they are closed
    // the local lobby's: what the other players of this PC have open on their own rows, in their controllers' colours
    struct Open {
        int row = -1, pad = 0;
        std::vector<std::string> choices;
        int choice = -1;  // -1 while they are closed: the cursor alone
    };
    std::vector<Open> others;
    std::string hint, hint_right;  // the strip where the network's lobby has its chat
};

void Show(Board board);  // game thread, each frame it is to be there
void Hide();
bool OverPlay();  // it is up while the match goes on
// the room the lobby keeps for the chat at the foot of its boxes, on the display; false without the lobby
struct Area {
    float left, top, right, bottom;
};
bool ChatRoom(Area& area);
// menu units the page's boxes are cut short by for the chat's box under them, 0 without chat
float LobbyChatCut();
int TakeChatScroll(const Area& area);  // the wheel's notches up over the chat there since the last call
// window thread: the wheel turned up (more than 0) or down over the lobby, at this point of the display; true where it
// scrolls a list or the chat, which the menu then does not see
bool Wheel(float x, float y, int notches);
// window thread: a button went down there; true when the lobby took it: the left one on a row picks it, the right one
// opens what can be done to it too, the left one on a choice does it; either beside them closes them
bool Click(float x, float y, bool right);
// game thread: what the last click took, once. row and choice -1 where it was neither, both -1 for beside them
bool TakeClick(int& row, int& choice, bool& right);
// the last click taken was on a choice's "<" (-1), its ">" (1) or elsewhere (0)
int ClickStep();
// window thread: the mouse moved there; game thread: the row or choice it came onto since the last call, once
void Hover(float x, float y);
bool TakeHover(int& row, int& choice);
bool LobbyUp();  // drawn just now: its right button is the lobby's, not the menus' back
bool LocalLobbyUp();  // and it is the local one, without a network: its Start is Space on the keyboard
std::string LobbyHint();  // what the host presses to pick a row, empty for none
void Draw();  // the host's interface frame (app::DrawUi)

}  // namespace scoreboard
