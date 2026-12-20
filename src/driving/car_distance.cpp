#include <algorithm>
#include <cmath>

#include "d3d/occlusion.h"
#include "driving/loading_screen.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// Cars far off. The game draws the other cars only to 0.3 of the far plane, with a coarser model past each of their
// assemblies' distances, so they swap models as they come close and appear from nowhere 120 m away. Here a car is
// always its nearest model, is drawn out to the far plane itself, and fades in over the last part of that, in a dither.
namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kVehicles = 0x234E40;  // pointers to the first and past the last of a list, the player's first
constexpr uint32_t kVehiclesEnd = 0x234E44;
constexpr uint32_t kVehicleDrawn = 0x4C;  // its drawn object, as the scene's list (0x1F2590) gives it
constexpr uint32_t kView = 0x1F2C80;
constexpr uint32_t kViewX = 0x50, kViewZ = 0x58, kViewFar = 0x68;
constexpr uint32_t kPartFlags = 0x0C;
constexpr uint32_t kPartNearest = 0x08;  // the picker (0x7DD50) takes the assembly's first model
constexpr float kFadeShare = 0.2f;       // of the far plane: the cars fade in over its last fifth

constexpr int kMostCars = 32;  // more than a mission puts in view at once
struct Seen {
    uint32_t drawn;
    float shown;
    uint32_t when;  // the visit it was last written in, so the longest unseen gives its place up
};
Seen g_seen[kMostCars];
int g_seen_count = 0;
uint32_t g_visits = 0;
uint32_t g_loads = 0;  // the loading screen's frames when it was last cleared

bool IsCar(uint32_t drawn) {
    if (!drawn || drawn == 0xFFFFFFFF) return false;
    uint32_t list = R32(kVehicles), end = R32(kVehiclesEnd);
    if (!list || end <= list || end - list > 4 * 256) return false;
    for (uint32_t at = list; at < end; at += 4)
        if (uint32_t v = R32(at); v && R32(v + kVehicleDrawn) == drawn) return true;
    return false;
}

// a car's share shown, as the scene's walk last measured it; whole for a car it has not
float ShownOf(uint32_t drawn) {
    for (int i = 0; i < g_seen_count; ++i)
        if (g_seen[i].drawn == drawn) return g_seen[i].shown;
    return 1.0f;
}

void Measured(uint32_t drawn, float shown) {
    if (g_loads != driving::LoadingFrames()) {  // a level loaded: its objects are new, whatever their addresses
        g_loads = driving::LoadingFrames();
        g_seen_count = 0;
    }
    int at = 0;
    while (at < g_seen_count && g_seen[at].drawn != drawn) ++at;
    if (at == g_seen_count) {
        if (g_seen_count < kMostCars) ++g_seen_count;
        else at = int(std::min_element(g_seen, g_seen + kMostCars, [](const Seen& a, const Seen& b) { return a.when < b.when; }) - g_seen);
    }
    g_seen[at] = {drawn, shown, ++g_visits};
}

}  // namespace

// The scene's next object (cdecl: sphere, ?, distance-tested, share of the far plane), each written; -1 past the last
X86_EXTERN_FUNC(__imp__sub_0008D860);
X86_FUNC(sub_0008D860) {
    uint32_t sphere = R32(ctx.esp + 4), share = R32(ctx.esp + 0x10);
    __imp__sub_0008D860(ctx, base);
    if (!IsCar(ctx.eax)) return;
    W32(share, 0x3F800000);  // 1.0f: the far plane, as the world's
    float far = G<float>(kView + kViewFar);
    float x = G<float>(sphere) - G<float>(kView + kViewX), z = G<float>(sphere + 8) - G<float>(kView + kViewZ);
    float edge = std::sqrt(x * x + z * z) - G<float>(sphere + 0xC);
    Measured(ctx.eax, far > 0 ? std::clamp((far - edge) / (far * kFadeShare), 0.0f, 1.0f) : 1.0f);
}

// Draws a part of an assembly by distance (edx part, edi assembly; stack: matrix, distance, drawn object or 0)
X86_EXTERN_FUNC(__imp__sub_0007DD50);
X86_FUNC(sub_0007DD50) {
    uint32_t drawn = R32(ctx.esp + 0xC);
    if (!IsCar(drawn)) return __imp__sub_0007DD50(ctx, base);
    uint32_t part = ctx.edx, flags = R32(part + kPartFlags);
    float shown = ShownOf(drawn);
    W32(part + kPartFlags, flags | kPartNearest);
    if (shown < 1.0f) d3d::FadeDraws(shown);
    __imp__sub_0007DD50(ctx, base);
    if (shown < 1.0f) d3d::FadeDraws(1.0f);
    W32(part + kPartFlags, flags);
}
