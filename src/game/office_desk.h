#pragma once
#include <cstdint>
#include <span>

#include "xdk/hle.h"

namespace game {

// The computers on the desks of Night Shift's offices, and of Phoenix Fire in the same building, ours (models\office_desk.pcg,
// tools/office_desk) in place of the level's with MODERN TERMINALS on: a flat monitor, a keyboard and a mouse, on some desks
// grey and on the others dark, always the same ones. The level's own are moved out of sight in their meshes, and back with the
// option off; their screens stay, and break as they did (map_monitors.h). Game thread.

// the records to draw one after another in place of an item's mesh, with its matrix: those there are without us (none for the
// mesh alone), and the desk's; the same ones for any mesh but such a desk's
std::span<const uint32_t> OfficeDesk(X86Context& ctx, uint32_t item, std::span<const uint32_t> without);
void FreeOfficeDesks(X86Context& ctx);  // the level's meshes go
void ForgetOfficeDeskBuffers();         // the game let go of all buffers

}  // namespace game
