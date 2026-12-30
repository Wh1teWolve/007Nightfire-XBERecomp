#pragma once
#include <string>

namespace game {

// one line across the upper middle of the screen in a match, for the modes of ours: a new one takes the last one's place
void ShowMatchBanner(const std::string& line, float seconds);
void HideMatchBanner();
void MatchBannerFrame();  // each frame of a match: hides it once its time is up

}  // namespace game
