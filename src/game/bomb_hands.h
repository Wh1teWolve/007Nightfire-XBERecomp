#pragma once
#include <array>
#include <optional>

#include "game/bomb_props.h"
#include "game/bones.h"

// How Bond's hands plant and defuse the bomb: everything in the eyes' space, x left, y up, z ahead, metres.
// The motions and the grips are our own, the grips found by the distance of the hand's skin from the bomb and the pliers.
namespace game {

struct BombHands {
    std::array<bones::M, 37> arms;  // the first-person arms' bones, the root first, to their size
    bones::M bomb;
    std::optional<std::array<bones::M, 2>> pliers;  // its halves
};

inline constexpr float kPlantTakes = 3.2f, kDefuseTakes = 7;  // seconds the motions are made for

// ground: where the bomb to defuse lies, from which it comes nearer
BombHands PoseBombHands(BombAct act, float part, const bones::M& ground);
int BombWiresCut(float part);                    // of the three, by how far the defusing is
int BombKeysPressed(float part);                 // by how far the planting is: four figures, then the red key
inline constexpr char kBombKeys[] = "4196";

}  // namespace game
