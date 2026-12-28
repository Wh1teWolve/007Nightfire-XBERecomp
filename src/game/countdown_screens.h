#pragma once
#include <cstdint>
#include <span>

#include "xdk/hle.h"

namespace game {

// Countdown's screens (models\countdown_screens.pcg, tools/countdown_screens) in place of the level's with MODERN TERMINALS
// on: a page of its own on each, in the monitor room and its twin, the security room, the server room and on the consoles.
// What a screen shows still depends on the level, which has a mesh for each of its states: ours go on those that work and on
// the red one, and its snow stays its own, as does the picture that its cameras send. With the option off, or without the
// file, all is as it was. Shots break them (screen_breaks.h).
// Game thread.

// the records to draw one after another in place of an item's mesh, with its matrix; none for any without our screens
std::span<const uint32_t> CountdownScreens(X86Context& ctx, uint32_t item, uint32_t matrix);
bool HasCountdownScreens(uint32_t mesh);  // a mesh of the level's with a screen that ours are there instead of
void CountdownScreensDrawn();  // after they are drawn, if there were any
// whether a strip of the mesh being drawn is a screen or its glass that ours are there instead of (its first index, its triangles)
bool CountdownLeavesOut(uint32_t first, uint32_t triangles);

void UpdateCountdownScreens();  // once a frame: what moves on them
void FreeCountdownScreens(X86Context& ctx);  // the level's meshes go
void ForgetCountdownScreenBuffers();         // the game let go of all buffers

// what a shot leaves on any screen of ours, pictures of this file's: the cracks' light and dark sides, and a dead glass
enum class BrokenShows { Light, Dark, Dead };
uint16_t BrokenPicture(X86Context& ctx, BrokenShows which);  // its slot, made if it is not yet; 0 without the file
bool BrokenPicturesHere();

}  // namespace game
