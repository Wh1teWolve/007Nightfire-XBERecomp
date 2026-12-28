#pragma once
#include <cstdint>

#include "common/lan.h"
#include "xdk/hle.h"

// The remote controlled tanks and helicopters of a match over the network. The copy whose player drives one moves it,
// counts its damage and decides when it blows up; the host does so for those nobody drives. The others show it where it
// is there.
namespace game {

void ShareVehicles(X86Context& ctx);  // each frame of a match
void ForgetLanVehicles();
// a vehicle's own frame (0x26F50): its controls, its way, its parts and its sound. One of another copy goes where it is there
void VehicleFrame(X86Context& ctx, uint8_t* base, uint32_t vehicle, void (*original)(X86Context&, uint8_t*));
void TakeVehicleHit(const lan::Event& hit);  // told by the copy whose shot it was
uint32_t LanVehicleOf(uint32_t character);   // the vehicle another copy's player drives, 0 for none
uint16_t LanVehicleSound(uint32_t vehicle, uint32_t weapon);  // of its shot

}  // namespace game
