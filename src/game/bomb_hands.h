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
    bool gone = false;  // it has left the hands
    std::optional<std::array<bones::M, 2>> pliers;  // its halves
    // with a kit: the Decryptor, and the clips of its two leads
    struct Kit {
        bones::M body;
        std::array<bones::M, 2> clips;
    };
    std::optional<Kit> kit;
};

inline constexpr float kPlantTakes = 3.2f, kDefuseTakes = 7, kKitTakes = 3.5f;  // seconds the motions are made for

// held: where the bomb was in the hands as the planting began, if it was in them
// ground: where the bomb to defuse lies, from which it comes nearer
BombHands PoseBombHands(BombAct act, float part, const bones::M& ground, bool kit = false,
                        const bones::M* held = nullptr);
int BombWiresCut(float part);                    // of the three, by how far the defusing is
int BombKeysPressed(float part);                 // by how far the planting is: four figures, then the red key
inline constexpr char kBombKeys[] = "4196";
int BombFiguresFound(float part);                // of those, by how far the kit is
// a lead of the kit, from its clip to its socket in the Decryptor
inline constexpr size_t kLeadPoints = 13;
std::array<bones::V, kLeadPoints> BombLead(size_t which, const bones::M& clip, const bones::M& body);
bones::M KitClipOn(size_t which, const bones::M& bomb);  // where a clip has its wire

}  // namespace game
