#pragma once

#include <cstdint>

// an in-game cutscene's fade to black, from cutscene_fade.cpp
namespace game {

// after a cutscene's step, whether its camera was fading before it
void FadeCutscene(uint32_t cutscene, bool was_fading);
bool CutsceneCameraFades();

// once a frame: lets the black go once the cutscene that asked for it is over
void UpdateCutsceneFade();

}  // namespace game
