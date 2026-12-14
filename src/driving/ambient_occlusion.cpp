// Reflections on ice, ambient occlusion and contact shadows go in once a view's opaque passes are drawn (0x8CFA0): the
// sky, the world's opaque lists, the cars and the people are lit and in the depth buffer, and the world's alpha list
// (0xC8370), the effects and the HUD land on top.
#include <array>
#include <cstdint>

#include "common/heat_haze.h"
#include "common/options.h"
#include "d3d/occlusion.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

// the view (esi at 0x8D04A): its camera, whose projection 0xE46D0 makes at +0x40, D3DX's row layout
constexpr uint32_t kViewCamera = 0x18;
constexpr uint32_t kCameraProjection = 0x40;
constexpr uint32_t kScaleX = 0;
constexpr uint32_t kScaleY = 5;
constexpr uint32_t kCentreX = 8;
constexpr uint32_t kCentreY = 9;
constexpr uint32_t kDepthScale = 10;  // far / (far - near)
constexpr uint32_t kWFromZ = 11;      // 1: clip w is view z
constexpr uint32_t kDepthOffset = 14;  // its negative times near
constexpr uint32_t kWConst = 15;
constexpr uint32_t kCameraView = 0x80;  // world to view, the same layout

// the fog render states 0xE7950 to 0xE7A20 write into D3D_RenderState (0x175628), by D3DRS index 92 to 95
constexpr uint32_t kFogEnable = 0x175798;
constexpr uint32_t kFogTableMode = 0x17579C;
constexpr uint32_t kFogStart = 0x1757A0;
constexpr uint32_t kFogEnd = 0x1757A4;
constexpr uint32_t kFogLinear = 3;  // D3DFOG_LINEAR

using Params = std::array<float, gpu::kOcclusionMostParams>;

struct Fog {
    float slope = 0;
    float offset = 0;
    float on = 0;
};

float Projection(uint32_t camera, uint32_t i) { return G<float>(camera + kCameraProjection + i * 4); }

bool Perspective(uint32_t camera) {
    bool w_is_z = Projection(camera, kWFromZ) == 1.0f && Projection(camera, kWConst) == 0.0f;
    return w_is_z && Projection(camera, kScaleX) != 0 && Projection(camera, kScaleY) != 0;
}

// the linear fog over view z; other modes are left out
Fog LinearFog() {
    float start = G<float>(kFogStart);
    float end = G<float>(kFogEnd);
    bool linear = R32(kFogEnable) && R32(kFogTableMode) == kFogLinear && end > start;
    if (!linear) return {};
    return {1 / (end - start), start / (end - start), 1.0f};
}

Params BaseParams(uint32_t camera) {
    Fog fog = LinearFog();
    return {
        1 / Projection(camera, kScaleX), 1 / Projection(camera, kScaleY), Projection(camera, kCentreX),
        Projection(camera, kCentreY), Projection(camera, kDepthOffset), Projection(camera, kDepthScale), fog.slope,
        -fog.offset, fog.on, 0, 1.0f};
}

void ApplyOcclusion(uint32_t camera) {
    Params p = BaseParams(camera);
    p[9] = game::Opt().ambient_occlusion == 1 ? gpu::kAoSsao : gpu::kAoGtao;
    d3d::Occlusion(p.data(), gpu::kOcclusionRects);
}

void ApplyContactShadows(uint32_t camera) {
    Params p = BaseParams(camera);
    p[9] = gpu::kAoContact;
    // the world's up in the view: the matrix's second row
    for (uint32_t i = 0; i < 3; i++) p[gpu::kOcclusionParams + i] = G<float>(camera + kCameraView + (4 + i) * 4);
    d3d::Occlusion(p.data(), gpu::kOcclusionRects + 1);
}

uint32_t g_camera = 0;  // the view's being drawn

// the game's own camera looks down -z: its clip w is the negative of view z
bool LooksBack(uint32_t camera) {
    return Projection(camera, kWFromZ) == -1.0f && Projection(camera, kWConst) == 0.0f && Projection(camera, kScaleX) != 0 &&
        Projection(camera, kScaleY) != 0;
}

// ahead is +z, as the passes have it
void ToView(const float (&world)[3], float* out) {
    auto row = [](uint32_t r, uint32_t c) { return G<float>(g_camera + kCameraView + (r * 4 + c) * 4); };
    for (uint32_t c = 0; c < 3; c++) out[c] = world[0] * row(0, c) + world[1] * row(1, c) + world[2] * row(2, c) + row(3, c);
    if (LooksBack(g_camera)) out[2] = -out[2];
}

// for the passes that take either camera
Params EitherParams(uint32_t camera) {
    Params p = BaseParams(camera);
    if (LooksBack(camera)) {
        for (uint32_t i : {2, 3, 5}) p[i] = -p[i];  // the centre and the depth scale go with view z
    }
    return p;
}

void ApplyHeat(uint32_t camera) {
    g_camera = camera;
    game::ApplyHaze(EitherParams(camera), -1, ToView);
}

// the lakes' and rivers' ice mirrors the scene
void ApplyIce(uint32_t camera) {
    Params p = EitherParams(camera);
    p[9] = gpu::kAoIce;
    // the view to the world: each row a world axis in the view, then the eye's place along it
    float ahead = LooksBack(camera) ? -1.0f : 1.0f;
    for (uint32_t axis = 0; axis < 3; axis++) {
        float* row = &p[gpu::kOcclusionParams + axis * 4];
        row[3] = 0;
        for (uint32_t c = 0; c < 3; c++) {
            float turn = G<float>(camera + kCameraView + (axis * 4 + c) * 4);
            row[c] = c == 2 ? turn * ahead : turn;
            row[3] -= turn * G<float>(camera + kCameraView + (12 + c) * 4);
        }
    }
    d3d::Occlusion(p.data(), gpu::kOcclusionRects + 3);
}

}  // namespace

// an explosion goes off, thiscall with seven arguments: its kind first, its place's address fourth
X86_EXTERN_FUNC(__imp__sub_000B5D50);
X86_FUNC(sub_000B5D50) {
    constexpr uint32_t kPlace = 0x10;
    constexpr float kRadius = 4;
    if (uint32_t at = R32(ctx.esp + kPlace)) game::AddHeat({G<float>(at), G<float>(at + 4), G<float>(at + 8)}, kRadius);
    __imp__sub_000B5D50(ctx, base);
}

// at 0x8D04A, after the cars and people and before the world's alpha list; the view in esi
void DrivingAmbientOcclusion(X86Context& ctx, uint8_t*) {
    uint32_t camera = R32(ctx.esi + kViewCamera);
    if (!camera) return;
    if (LooksBack(camera) || Perspective(camera)) {
        if (game::Opt().shiny_cars) ApplyIce(camera);
        if (game::Opt().heat_haze) ApplyHeat(camera);
    }
    if (!Perspective(camera)) return;
    if (game::Opt().ambient_occlusion) ApplyOcclusion(camera);
    if (game::Opt().contact_shadows) ApplyContactShadows(camera);
}
