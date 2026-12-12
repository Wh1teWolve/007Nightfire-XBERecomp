#pragma once
#include <cstdint>

// the achievements won by how the game is played, watched as it goes; the missions' and medals' are in
// common/achievements.cpp
namespace game {

void SawHit(uint32_t character, uint32_t round);  // a character is about to be hurt by a round
void SawContact(uint32_t round);                  // one of player 1's touched a living character, hurt or not
void FeatsFrame();                                // once a frame

}  // namespace game
