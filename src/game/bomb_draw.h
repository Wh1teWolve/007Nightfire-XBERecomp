#pragma once
#include <cstdint>

#include "xdk/hle.h"

// Where the bomb and the pliers (bomb_props.h) join the game's draws and poses.
namespace game {

// round a draw of an object in a view (fov.cpp): a character, a first-person figure or anything else
class BombDraw {
public:
    struct Drawing {
        uint32_t object = 0, view = 0, player = 4;  // the player whose hands' figure it is, 4 for none
        int slot = -1;                              // the fighter's
        bool done = false;                          // ours went with an earlier mesh of it
    };
    BombDraw(X86Context& ctx, uint32_t object, uint32_t view);
    ~BombDraw();
    BombDraw(const BombDraw&) = delete;
    BombDraw& operator=(const BombDraw&) = delete;
    bool Skipped() const { return skipped_; }  // not drawn at all here

private:
    const Drawing before_;  // one draws inside of another
    bool skipped_ = false;
};
// how far below its place the weapon of this player is drawn as it is put away or taken out, metres; 0 as it is
float BombLowers(uint32_t player);
bool BombBusies(uint32_t player);       // while the weapon is away or on its way
bool BombHidesWeapon(uint32_t figure);  // while a first-person figure's hands have the bomb or the pliers
// round a draw of a mesh (0xDDE50, xray.cpp): what is ours comes after it, or in its place
class BombParts {
public:
    BombParts(X86Context& ctx, uint32_t item);
    ~BombParts();
    BombParts(const BombParts&) = delete;
    BombParts& operator=(const BombParts&) = delete;
    bool Instead() const { return instead_; }

private:
    enum class Draw : uint8_t { None, Hands, World, Back, Planted, Pliers, Antenna };
    X86Context& ctx_;
    const uint32_t item_;
    Draw draw_ = Draw::None;
    bool instead_ = false;
};

bool DrawingBombPart();  // one of ours, with nothing to change

bool PosesBombHands(uint32_t figure);  // bones.cpp
void PoseBombHands(uint32_t instance);
void LeanOverBomb(uint32_t object, uint32_t instance, uint32_t parents);  // a character's bones as just posed

void FreeBombModels(X86Context& ctx);
void ForgetBombBuffers();

}  // namespace game
