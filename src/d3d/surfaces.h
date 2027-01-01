#pragma once
#include <cstdint>

#include "d3d/backend_common.h"

// What a level's textures are pictures of, for the surface pass (surface_hlsl.h): looked up once for each texture in a
// list of the game's own (surface_list.inc). Drawn into the scene's stencil beside the character mark.
namespace gpu::surfaces {

// Numbers for good: the shader store and the starter set keep them (backend_common.cpp's RecipeHead). A new kind takes
// the next one after the last, wherever it stands.
enum class Kind : uint8_t {
    None = 0,
    Water = 1,
    Ice = 2,
    Polished = 3,
    Snow = 4,
    Ground = 5,
    Stone = 6,
    Metal = 7,  // the last three bits of stencil hold
    Flake = 8,  // the game draws one of these two while it snows or rains
    Ripple = 9,
    Gold = 10,  // of a gun: its shader mirrors the scene (gold_hlsl.h)
    Glass = 11,  // of a sniper scope: the marker its reflection is drawn with (glass_hlsl.h)
    // a gun's texture with the glass of its scope painted on it, in a place of its own each (glass::kLenses)
    Lens = 12,
    LensAims = 13,
    LensSniper = 14,
    LensRifle = 15,
    LensRocket = 16,
    LensGrenade = 17,
    LensP90 = 18,  // the PC version's P90, whose red sight shines by itself (Add)
    Steel = 19,  // of a gun: its shader adds a faint mirror of the scene (gold_hlsl.h)
    SteelBomb = 20,  // of the laser tripbomb: all of the mirror, whatever the guns' share
    SteelPpk = 21,  // from here on whole guns in one texture, with plastic parts (gold.cpp)
    SteelP99 = 22,
    SteelGlock = 23,
    SteelMac = 24,
    SteelMp5 = 25,
    SteelFamas = 26,
    SteelSpas = 27,
    SteelEagle = 28,
    SteelMgl = 29,
    SteelSniper = 30,
    SteelPc = 31,
    SteelHeldFamas = 32,  // the FAMAS one carries, with lighter black parts than the one on a stand (Add)
    SteelSight = 33,  // its rear sight and lit edges (Add)
    SteelPcP99 = 34,  // one of our own files' (Add)
    Pane = 35,  // clear glass of a level, where it is see-through: its shader mirrors the scene faintly (gold_hlsl.h)
    SkyStars = 36,  // of the space mission (sky.h)
    SkySun = 37,
    SkyEarth = 38,
    LakeIce = 39,  // of the driving missions: mirrors the scene (ice_hlsl.h)
    TiledGround = 40,  // of a RetroWars map: its ground beside the fine picture laid all over it (paint.h)
    Glow = 41,     // of a model of ours that shines by itself, whatever the light (glass.cpp): game/data_drive.cpp's strip
    LensAiAw = 42,  // of RetroWars's scopes (Add), as the Lens ones
    LensAw50f = 43,
    LensDragunov = 44,
    LensAug = 45,
    LensL85a1 = 46,
    LensTar21 = 47,
    LensRpg7 = 48,
    LensXm8 = 49,
    LensRwP90 = 50,  // RetroWars's P90, whose red dot shines as the PC one's (Add)
    LensGrapple = 51,  // the grapple gun's (Add), as the Lens ones
    SteelRwEagle = 52,  // RetroWars's Desert Eagle, steel as the game's guns (Add)
    SteelSg = 53,  // the arctic SG 552 of our own (Add)
    LensSg = 54,   // and the one with a scope, as the Lens ones
    LensBow = 55,  // and the crossbow's and the grenade launcher's
    LensMgl = 56,
    LensLauncher = 57,  // and the two rocket launchers' (Add), a picture each
    SteelOwn = 58,  // the MP9 and the SPAS-12 of our own (Add), a picture each, their plastic told by its place (gold_hlsl.h)
    LensXm = 59,   // and the AIMS-20's red eyepiece
    LensMinigun = 60,  // the PC version's minigun, steel with a red dot as its P90's
    SunsetLeft = 61,  // Phoenix Fire's sky either side of its sun (sky.h)
    SunsetRight = 62,
    IslandSkyA = 63,  // the layers of the sky in Island Infiltration's three parts, each with its sun (sky.h)
    IslandSkyB = 64,
    IslandSkyC = 65,
    IslandSea = 66,  // its rivers and the sea that goes along with its sky: water to the passes
    IslandSeaFar = 67,  // the flat sheet past its coast, drawn after the sea pass, which takes its place
    Shade = 68,  // a painted shadow laid over a floor or wall: blended, it leaves what is under it its depth and its mark
};

// a texture's, kept beside it and emptied with its new bytes
struct Found {
    bool known = false;
    Kind kind = Kind::None;
    uint8_t bound = 0;  // other on one level (surfaces.cpp): kSubPenTunnel's matte, the pens' water
};

// a gun's texture that one of our own files brings (game/pc_pistol.cpp), one of a kind, two of Gold and four of Glow: Gold, Steel, SteelHeldFamas,
// SteelSight, SteelPcP99
// LensP90, LensGrapple, SteelSg, LensSg, LensBow, LensMgl, LensXm, two of LensLauncher and of SteelOwn or one of RetroWars's; or Glow. DXT1, the largest level first
void Add(Kind kind, uint32_t width, uint32_t height, const uint8_t* dxt);

Kind Of(Found& found, const TextureDesc& d, const uint32_t* palette);

// what was drawn at stage 0: the surfaces since the last pass, and lately the snow and rain
class Seen {
public:
    void Saw(Kind kind, uint64_t present);
    // the pass's settings (surface_hlsl.h's more) with the flakes and the wetness brought down to how much it snows and
    // rains; whether it has anything to draw
    bool Work(float* more, uint64_t present);
    bool Drew(Kind kind);  // whether it was drawn since this was last asked

private:
    float Share(int which, uint64_t present);
    uint64_t kinds_ = 0;  // a bit each
    uint64_t seen_[2] = {};
    uint64_t eased_[2] = {};
    float share_[2] = {};
};

// a light with the water's picture, not water: every vertex of the draw all but clear
bool OnlySheen(uint32_t kind, const Assembled& a);
// whether a draw of this kind is counted for WaterSight
bool CountsWater(uint32_t kind);
// whether the sea pass has painted where this draw goes, which would cover it
bool UnderSea(uint32_t kind);

// Whether any of the water a level draws can be seen, from a count of its pixels a few frames old: a level draws the
// water behind its walls too, and its passes cost the same for none of it.
class WaterSight {
public:
    bool Drawn(uint64_t present);  // at each water draw: whether it gets its passes
    void Counted(bool any);        // a water draw's pixels, once the GPU has them

private:
    uint64_t drawn_ = 0;
    uint64_t seen_ = 0;
};

}  // namespace gpu::surfaces
