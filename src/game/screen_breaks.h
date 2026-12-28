#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "game/bones.h"
#include "game/pc_model.h"
#include "xdk/hle.h"

namespace game {

// Screens that shots break (countdown_screens.cpp, control_room.cpp, chart_table.cpp, holo_table.cpp and map_monitors.cpp have them so, broken_draws.h draws them):
// cracks where one was hit and a picture that tears, flickers and dims, then dark glass, with sparks and the sound of a window. Only what is seen of them: the level's things
// never know. Each is told by the place of its glass in the level, so those that share a mesh break one by one, and one
// that the level gives another state stays as broken as it was. Game thread.

// a glass or a part of one: its corners as one faces it, from the upper left clockwise, and its vertices' packed normal
struct Pane {
    std::array<bones::V, 4> corners;
    std::array<float, 4> picture;  // the part of its picture on it: left, top, right, bottom
    uint32_t normal = 0, colour = 0;
};
Pane PaneOf(const pcmodel::Model& quad);

// one layer of a broken screen, to be written into a record's vertices
struct BrokenLayer {
    static constexpr size_t kQuads = 18, kVertices = kQuads * 4;
    struct Vertex {
        bones::V at;
        uint32_t normal, colour;
        float u, v;
    };
    static_assert(sizeof(Vertex) == 28);
    std::vector<Vertex> vertices;  // four a quad: lower left, upper left, lower right, upper right
};

enum class Broken { No, Cracked, Dead };

// A screen drawn: remembered, with its place in the level (its pane's own space, that space's matrix, 0 for none) and the
// item drawn, whose mesh the level changes with its state. Its number, for the others below, until the next is drawn.
// last: what its number was before. always: it is a screen whatever mesh its item has.
size_t SeeScreen(const Pane& glass, uint32_t matrix, uint32_t item, size_t last = size_t(-1), bool always = false);
Broken StateOf(size_t screen);  // for a moment after it dies its picture is still there

// a layer of a cracked screen's picture: torn and dimmed; of is the screen's own glass
BrokenLayer Torn(size_t screen, const Pane& of, const Pane& layer);
bool Tears(size_t screen);  // now: there is more static
// all cracks, over the glass, from the picture with four of them; bright: 1 as drawn
BrokenLayer Cracks(size_t screen, const Pane& of, float over, float bright);
BrokenLayer Whole(const Pane& layer, float over);

// A bullet's contact: true if it was a screen of ours that is remembered.
bool ScreenShot(X86Context& ctx, bones::V at, bones::V facing, uint32_t room, bool heavy);
// whether a shot met a screen that is always one, a little before or past where it was stopped: maps from elsewhere stop
// shots at a box round what stands there. Where, and which way the glass faces.
bool ScreenOnLine(bones::V from, bones::V way, float length, bones::V& at, bones::V& facing);
// one that was broken on another copy of the match, by its middle: so many hits, the last there on the glass. One that is
// not known yet is so once it is.
void ScreenBrokenElsewhere(X86Context& ctx, bones::V middle, int hits, float u, float v);
void ScreensBlasted(X86Context& ctx, const float (&at)[3], float radius);  // an explosion

}  // namespace game
