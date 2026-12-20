#pragma once

#include "xdk/hle.h"

namespace game {

// 3D SOUND (Opt().spatial_sound): the room round the listener and the walls between it and each sound, told to the
// mixer; once a frame, in play
void SpatialSoundFrame(X86Context& ctx);

}  // namespace game
