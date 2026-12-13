#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "d3d/backend_common.h"
#include "d3d/occlusion.h"
#include "d3d/surfaces.h"

// Gold guns as polished metal: their draws mirror the scene drawn so far (gold_hlsl.h) instead of showing a yellow
// texture. The other guns' steel keeps its texture and adds a fainter mirror.
// A level's panes of glass go the same way. The setting REFLECTIONS.
namespace gpu::gold {

constexpr int kRoomStage = 3;  // the texture stage, unused by the guns, that holds the copy of the scene

// the shaders of a draw that Guns::Metal took
std::string VertexHlsl(std::string s);
std::string PixelHlsl(std::string s, uint32_t metal);

// whether the draw is of the kind the shaders fit: a gun's program, with the stage for the scene's copy free
bool Fits(const State& s, const Assembled& a);

class Guns {
public:
    // how much of the steel's mirror the draws from here on get, in percent: 0 leaves it out; from
    // bit 8 on a d3d::Detail (d3d::SteelShare)
    void SteelShare(uint32_t value) { steel_share_ = value & 0xFF, detail_ = value >> 8; }
    void OwnGun(bool on) { own_gun_ = on; }  // d3d::OwnGun
    // of a draw of a gun's gold or steel, or a pane of glass: the surfaces::Kind, and steel's share from bit 8 on, its
    // detail from bit 16 on; or 0
    uint32_t Metal(const State& s, const Assembled& a, uint32_t surface, uint32_t count, uint64_t present);
    // the game's own shine, drawn again over the gold Metal took: grey, so it is left out
    bool OwnShine(const State& s, uint32_t count, uint64_t present) const;
    // whether a player's own gun starts with this draw: the scene is copied before it, for all of the gun to mirror
    bool StartsGun(const State& s, uint64_t present) const;
    // whether the copy of the scene is of another frame or view, or much was drawn since
    bool NeedsRoom(const State& s, uint64_t present);

private:
    std::vector<uint64_t> drawn_;  // this frame's gold, by their meshes
    uint64_t drawn_present_ = 0;
    uint32_t steel_share_ = d3d::kSteelShare;
    uint32_t detail_ = 0;
    uint64_t room_draws_ = 0;  // drawn since the copy of the scene, when the last draw's metal is worth another
    struct Room {
        uint64_t present = UINT64_MAX;
        uint64_t draws = 0;
        uint32_t target = 0;
        uint32_t x = 0;
        uint32_t y = 0;
        bool SameView(const Room& r) const {
            return present == r.present && target == r.target && x == r.x && y == r.y;
        }
    } room_;
    Room gun_room_;  // the last one copied for a player's own gun
    bool own_gun_ = false;
    static Room Now(const State& s, uint64_t present);
};

}  // namespace gpu::gold
