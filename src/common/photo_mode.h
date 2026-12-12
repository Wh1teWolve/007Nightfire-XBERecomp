#pragma once
#include <array>
#include <string>
#include <vector>

// Photo mode: the game paused, its HUD and menus gone and the camera free (src/game/photo_mode.cpp). Driving.xbe has
// none.
namespace game {

struct PhotoPanel {
    struct Line {
        std::string label;
        std::string value;
    };
    std::vector<Line> lines;
    int selected = 0;
    std::vector<std::string> help;
    bool folded = false;  // the player put it away
};

bool HasPhotoMode();       // each image's
void RequestPhotoMode();   // the key's or the pause menu's, from any thread: starts it, or ends it
bool PhotoPanelToShow(PhotoPanel& panel);  // false while photo mode is off
// the photo's exposure and look as rows of a colour matrix, false when the picture stays as it is
bool PhotoColour(std::array<float, 9>& m);

}  // namespace game
