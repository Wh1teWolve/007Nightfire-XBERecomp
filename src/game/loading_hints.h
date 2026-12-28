#pragma once

namespace game {

// one of the loading screen's dots, as the game places it, to where the driving missions have it (loading_hints.cpp)
void PlaceLoadingDot(float& x, float& y, float& w, float& h);

// the loading screen is put up: it stays at least a while from now (loading_wait.cpp)
void LoadingScreenUp();
bool LoadingScreen();  // it is up, the level loading

}  // namespace game
