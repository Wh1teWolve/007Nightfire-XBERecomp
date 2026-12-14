#pragma once
#include <cstdint>

struct X86Context;

namespace game {

bool Cold();  // where breath shows
void NoteFace(uint32_t object, uint32_t instance);  // a figure as just posed
void ForgetFace(uint32_t object);  // the game frees it
void BreatheInTheCold(X86Context& ctx);  // once a frame, after the objects' updates
// a particle's address is another's now; one about to move
void ForgetCloud(uint32_t particle);
void SlowCloud(uint32_t particle);

}  // namespace game
