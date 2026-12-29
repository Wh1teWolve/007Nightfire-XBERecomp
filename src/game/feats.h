#pragma once
#include <cstdint>

// the achievements won by how the game is played, watched as it goes; the missions' and medals' are in
// common/achievements.cpp
namespace game {

void SawContact(uint32_t round);                  // one of player 1's touched a living character, hurt or not
void SawStruck(uint32_t character, uint32_t round);   // the same for anyone's, before the damage
void SawRoundMade(uint32_t round);
void SawBurst(uint32_t what, uint32_t where);     // something went off there, a point
void SawDrawn(uint32_t mesh, uint32_t object);    // a character's mesh is drawn
bool KnockedOut(uint32_t character);               // out of health by a fist, a sleeping dart or a stunner, not dead
void FeatsFrame();                                // once a frame

}  // namespace game
