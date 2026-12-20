#pragma once
#include <cstdint>
#include <mutex>
#include <vector>

namespace dsound {

std::recursive_mutex& Lock();  // held while the mixer reads the voices and the guest's samples

// 3D SOUND (game::Opt().spatial_sound), from the game's thread; false while it is off. The listener and the playing
// 3D voices placed in the world, as the game gave them to DirectSound (the world's z turned round)
struct Source {
    uint32_t id;
    float pos[3];
};
bool Sources(float listener[3], std::vector<Source>& out);
// a voice heard through a wall: 0 clear to 1 fully behind one, eased in over about a tenth of a second
void SetOcclusion(uint32_t voice, float amount);
// the room round the listener: indoor 0 in the open to 1 enclosed, size its reach in metres (the reverb's length);
// size 0 no room (the menus): no reverb
void SetRoom(float indoor, float size);
// an explosion heard, 0 far to 1 close: in 5.1 the low end of the mix goes to the subwoofer for a moment too
void Boom(float strength);

}  // namespace dsound
