#pragma once
#include <array>
#include <cstddef>
#include <vector>

#include "game/bones.h"
#include "game/pc_model.h"

namespace game {

// The triangles of our own things that lie over a level's (control_room.cpp, sub_pen.cpp), in patches with a box each, for
// where a shot meets them: the game stops it at the level's own shape.
struct ShotShape {
    struct Patch {
        static constexpr size_t kMost = 24;  // triangles
        bones::Box box;
        size_t from, to;
    };
    std::vector<std::array<bones::V, 3>> triangles;
    std::vector<Patch> patches;
};

// a model's; least: only of those with a side as long as that, metres
void AddShape(ShotShape& shape, const pcmodel::Model& m, float least = 0);
void AddQuad(ShotShape& shape, const std::array<bones::V, 4>& corners);  // in the order round it

// the nearest of a shape's surfaces from a place on, within a length; which way it faces
bool Meets(const ShotShape& shape, bones::V from, bones::V way, float& length, bones::V& normal);

bones::V Eye();  // of the view being drawn, in the world

}  // namespace game
