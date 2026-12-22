#pragma once
#include <cstdint>

struct X86Context;

namespace game {

bool PutOffBurst(uint32_t arguments);  // a burst (0x690A0) asked for with these: true if it goes off a moment later instead
void BurnFuses(X86Context& ctx);       // once a step of a match
bool Popping();                        // the burst going off now is one of those
// a sound is asked for (0xCB8C0) by the call that returns there: whether it is the explosion's of one of those, which is
// made soft unless it has a sound of its own
bool QuietPop(uint32_t from, uint32_t arguments, bool own);

}  // namespace game
