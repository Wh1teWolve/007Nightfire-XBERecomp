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

inline constexpr float kPlantTakes = 3.2f, kDefuseTakes = 10, kKitTakes = 5;  // seconds the motions are made for
// when in them a wire is cut, and with a kit when a clip is on its wire and when a figure is found; heard then too
inline constexpr float kWireCutAt[] = {2.90f, 5.90f, 8.90f}, kClipAt[] = {1.35f, 2.25f}, kFoundAt[] = {3.15f, 3.45f, 3.75f, 4.05f, 4.35f};

// held: where the bomb was in the hands as the planting began, if it was in them
BombHands PoseBombHands(BombAct act, float part, bool kit = false,
                        const bones::M* held = nullptr);
int BombWiresCut(float part);                    // of the three, by how far the defusing is
bool BombKeyBeeps(float part);                   // one of them has just been pressed
int BombKeysPressed(float part);                 // by how far the planting is: five figures, then the red key
inline constexpr char kBombKeys[] = "41968";
inline constexpr int kBombFigures = int(sizeof kBombKeys) - 1;
int BombFiguresFound(float part);                // of those, by how far the kit is
// a lead of the kit, from its clip to its socket in the Decryptor
inline constexpr size_t kLeadPoints = 13;
std::array<bones::V, kLeadPoints> BombLead(size_t which, const bones::M& clip, const bones::M& body);
bones::M KitClipOn(size_t which, const bones::M& bomb);  // where a clip has its wire

}  // namespace game
