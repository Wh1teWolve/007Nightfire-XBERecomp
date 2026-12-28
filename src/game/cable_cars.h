#pragma once
#include <cstdint>

struct X86Context;

namespace game {

// Skyrail's cable cars in a match over the network. They are moved by a scene that goes round by the clock of the copy
// it plays on, from when that copy had loaded the level, and a copy that was held up lost that time for good. Here the
// scene goes by the host's clock on every copy, so all have the cars at the same place, those who come late too.

// a frame of a scene (cutscene_actors.cpp), run by step (cdecl: the scene); false if it is none of those
bool KeepCarTime(X86Context& ctx, uint32_t scene, void (*step)(X86Context&, uint8_t*), uint8_t* base);

// whether one who is there rides in a car, and how fast it goes, in metres a second
bool RidesCar(const float (&at)[3], float (&speed)[3]);

}  // namespace game
