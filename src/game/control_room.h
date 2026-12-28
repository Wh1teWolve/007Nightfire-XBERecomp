#pragma once
#include <array>
#include <cstdint>
#include <span>

#include "game/bones.h"
#include "xdk/hle.h"

namespace game {

// Phoenix Base's control room, ours (models\control_room.pcg and control_room_screens.pcg, tools/control_room) in place of
// the level's with MODERN TERMINALS on: its six consoles and three chairs; the lamps under its desk, the desk's top and
// the recesses in the wall, laid over the room's own mesh; the map's other blue lamps in the same housing, instead of
// what the level paints on its walls; and a page of its own on each screen. And the warning stripes on the jetties' ends (jetty_stripes.pcg), whatever the option, where jetties.cpp has
// made those longer. The level's own meshes stay as they are, so with the option off, or without the files, the rest is
// as it was; what stops players and shots always is. Shots break the screens (screen_breaks.h).
// The same for Countdown's third part (tools/control_room/countdown.py), whose control room is nearly the same one, and the
// two rooms under its shuttles; there the level's own consoles are part of its meshes and are moved out of sight.
// Game thread.

// the records to draw one after another in place of an item's mesh, with its matrix; none for any but the room's
std::span<const uint32_t> ControlRoom(X86Context& ctx, uint32_t item, uint32_t matrix);
bool HasControlRoomScreens(uint32_t mesh);  // a mesh of the level's with a screen that ours are there instead of
void ControlRoomDrawn();  // after they are drawn, if there were any
// whether a strip of the mesh being drawn is one that our lamps are there instead of (its first index, its triangles)
bool ControlRoomLeavesOut(uint32_t first, uint32_t triangles);

// Where a shot on its way meets what we have over the mesh it hit (0 for the room): the game stops it at the level's
// own shape, up to 7 cm behind. at and normal are where it was stopped, and where our surface is if that is so.
bool OnControlRoom(uint32_t thing, bones::V from, bones::V way, float length, bones::V& at, bones::V& normal);

void UpdateControlRoom();  // once a frame: what moves on the screens
void FreeControlRoom(X86Context& ctx);  // the level's meshes go
void ForgetControlRoomBuffers();        // the game let go of all buffers

}  // namespace game
