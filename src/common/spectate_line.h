#pragma once
#include <string>

// The line at the bottom while one who is out watches the others (src/game/spectate.cpp): whom, and the keys that go to
// the one before or after, drawn as keys; small and see-through, over the frame.
namespace spectate_line {

struct Shown {
    std::string name;   // UTF-8
    std::string left;   // the keys' names as input::FirstKey gives them; empty on a controller
    std::string right;
    bool pad = false;  // the left stick switches
};

// game thread
void Show(Shown shown);
void Hide();

void Draw();  // the host's interface frame (app::DrawUi)

}  // namespace spectate_line
