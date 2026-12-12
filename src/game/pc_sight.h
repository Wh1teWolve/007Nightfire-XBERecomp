#pragma once

#include <cstdint>
#include <string>

namespace game {

// Takes the list of what can be seen from where of the PC version's map that is being loaded, or none for an empty path.
void LoadPcSight(const std::wstring& path);

// Leaves out what cannot be seen from a view that is about to be drawn.
void SeeFrom(uint32_t view);

}  // namespace game
