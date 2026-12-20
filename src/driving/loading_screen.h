#pragma once
#include <cstdint>

namespace driving {

// true while the loading screen draws its frame (loading_screen.cpp)
bool LoadingScreen();
// how many frames the loading screen has drawn: a change says a level was loaded since
uint32_t LoadingFrames();

}  // namespace driving
