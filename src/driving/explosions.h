#pragma once
#include <cstdint>

// IMPROVED EXPLOSIONS and EXPLOSION SHAKE in the driving missions (driving/ambient_occlusion.cpp, common/explosion_fx.h)
namespace driving {

void Explode(const float (&at)[3]);  // an explosion goes off (0xB5D50), in the world
void ShakeCamera(uint32_t copy);     // a view's copy of its camera, before it takes its view (0x96EF0)

}  // namespace driving
