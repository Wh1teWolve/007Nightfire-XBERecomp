#pragma once
#include <string>

#include "xdk/hle.h"

namespace game {

// one line across the upper middle of the screen in a match, for the modes of ours: a new one takes the last one's place
void ShowMatchBanner(X86Context& ctx, const std::string& line, float seconds);
void HideMatchBanner(X86Context& ctx);
void MatchBannerFrame(X86Context& ctx);  // each frame of a match: hides it once its time is up
void ForgetMatchBanner();                // the level has taken it along

}  // namespace game
