#pragma once
#include <cstdint>
#include <string>
#include <unordered_set>

#include "gpu/state.h"

// The light on a RetroWars map's walls: one picture for the whole map (tools/retrowars/retro_light.py), beside the map's
// file. A wall it lies on has a picture of its own whose name begins with kName and, for its corners' colours, their places
// in the light's: the game has no second picture on a wall to keep them for.
namespace gpu::wall_light {

constexpr char kName[] = "lit_";  // tools/pc_maps/convert.py's LIT

// on the game's thread, all three
void Load(const std::wstring& file);  // a level's, or none
bool Loaded();
void SetWalls(std::unordered_set<uint32_t> textures);  // the D3D textures that are such walls' own

uint32_t At(float across, float down);  // the light at a place in the picture, as a corner's colour
// what is drawn next is no wall, whatever its picture: its corners' colours are colours
void NoWall(bool so);

// Round a draw, on the game's thread: puts the light's picture on stage 3 if what is drawn is such a wall.
class Lay {
public:
    explicit Lay(State& s);
    ~Lay();
    Lay(const Lay&) = delete;
    Lay& operator=(const Lay&) = delete;

private:
    State* on_ = nullptr;
    uint32_t texture_ = 0;
    decltype(State::tss)::value_type stage_{};
};

bool On(const State& s);  // Lay put it there
std::string VertexHlsl(std::string s);
std::string PixelHlsl(std::string s);

}  // namespace gpu::wall_light
