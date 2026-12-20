#pragma once
#include <cstdint>
#include <mutex>

// What the game code hands the renderer past the title's own calls: TAA's scene, sent as Clears so it keeps its
// place among the draws on the render thread
namespace gpu {

constexpr uint32_t kClearSceneView = 0x10000000;  // no D3DCLEAR flag: the rects hold a SceneView
constexpr uint32_t kClearSceneEnd = 0x08000000;   // no rects
constexpr uint32_t kClearVision = 0x04000000;     // the rects hold a Vision

// A view seen through the glasses: its viewport, the way it looks (radians) and which of kBlitHlsl's looks it gets.
// While a scope zooms, how many times as large the scene is as a moment ago is in place of the turn.
enum VisionKind : int { kXrayFilm = 2, kNightVision = 3, kInfraredVision = 4, kZooming = 5, kXrayLens = 6 };
struct Vision {
    float x, y, w, h;
    float turn, pitch;
    float seconds;
    float kind;
};
constexpr uint32_t kVisionRects = sizeof(Vision) / 16;
static_assert(sizeof(Vision) % 16 == 0);

// A view the scene is drawn through, under the viewport just set. Rows of 4: a world point's clip position is
// projection * camera * point, and the draws' clip coordinates are clip_scale times it.
struct SceneView {
    float projection[16];
    float camera[16];
    float clip_scale;
    uint32_t id;  // the same view each frame
    uint32_t lamp;  // where the light on a gun's scope comes from, as game::ScopeLight packs it
    uint32_t unused;
};
constexpr uint32_t kSceneViewRects = sizeof(SceneView) / 16;
static_assert(sizeof(SceneView) % 16 == 0);

}  // namespace gpu

namespace d3d {

// TAA over a view of the frame's scene: the first begins it, and its draws are jittered from here
void SceneBegin(const gpu::SceneView& v);
// the scene is drawn: TAA resolves it before the 2D goes over it
void SceneEnd();
// the bound target all black: the game leaves the last picture where its world has nothing to draw
void ClearPicture();
// the viewport just set is seen through the glasses once VisionApply says the scene is drawn
void VisionView(gpu::VisionKind kind, float turn, float pitch);
void VisionApply();
// every draw sent so far is done and has read what it needs of the guest's memory
void Settle();
std::recursive_mutex& Lock();
// While set, sees and may change the vertices of each DrawVerticesUP before they are drawn: (primitive, count, their guest
// address, stride). The game's sprites are drawn so, as quads (game/dossier.cpp tilts its reward card this way).
using VertexEdit = void (*)(uint32_t prim, uint32_t count, uint32_t vertices, uint32_t stride);
void EditUpVertices(VertexEdit edit);  // null for none

}  // namespace d3d
