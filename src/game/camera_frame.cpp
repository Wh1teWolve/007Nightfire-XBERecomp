// The frame round the Micro-Camera's view as the PC version has it: black above and below a wide opening with its
// corners cut, open at the sides. The camera's marks are drawn over it, the ring in their middle by flight_view.cpp.
// It goes with the scopes' setting.
#include "game/camera_frame.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <map>
#include <mutex>

#include "common/options.h"
#include "common/save_keep.h"
#include "game/blood_texture.h"
#include "game/flight_view.h"
#include "game/hud_marks.h"
#include "game/silo_panel.h"

namespace {

using game::Picture;

std::mutex g_lock;
std::array<uint32_t, 4> g_items{};   // each player's
std::map<int, uint32_t> g_textures;  // by the view's shape, its width in hundredths of its height
save::Keep g_keep{g_items, g_textures};

constexpr uint32_t kWidth = 1024, kHeight = 512;

// the opening's upper right edge, in halves of the view's height from its middle; wide is half the width
Picture MakeFrame(float wide) {
    constexpr float kTop = 0.815f, kShelf = 0.683f, kSide = 0.618f;
    constexpr float kTopShare = 0.387f;  // of the width, its level part
    constexpr float kSlope = 0.222f, kCorner = 0.073f;
    constexpr float kSoft = 0.012f;  // either side of the edge
    struct Point {
        float x, y;
    };
    float top = wide * kTopShare;
    const Point edge[] = {{-1, kTop}, {top, kTop}, {top + kSlope, kShelf}, {wide - kCorner, kShelf}, {wide, kSide},
                          {wide + kCorner, kSide - (kShelf - kSide)}};
    Picture p;
    p.width = kWidth, p.height = kHeight;
    p.alpha.assign(size_t(kWidth) * kHeight, 0);
    p.grey = p.alpha;
    for (uint32_t row = 0; row < kHeight; row++) {
        for (uint32_t column = 0; column < kWidth; column++) {
            float x = std::fabs((float(column) + 0.5f) / kWidth * 2 - 1) * wide;
            float y = std::fabs((float(row) + 0.5f) / kHeight * 2 - 1);
            float nearest = 10;
            bool outside = false;
            for (size_t i = 0; i + 1 < std::size(edge); i++) {
                Point a = edge[i], b = edge[i + 1];
                float dx = b.x - a.x, dy = b.y - a.y;
                float t = std::clamp(((x - a.x) * dx + (y - a.y) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
                nearest = std::min(nearest, std::hypot(x - a.x - t * dx, y - a.y - t * dy));
                if (x >= a.x && x < b.x) outside = y > a.y + (x - a.x) / dx * dy;
            }
            float out = std::clamp((outside ? nearest : -nearest) / kSoft / 2 + 0.5f, 0.0f, 1.0f);
            p.alpha[size_t(row) * kWidth + column] = uint8_t(std::lround(out * out * (3 - 2 * out) * 255));
        }
    }
    return p;
}

uint32_t FrameFor(float wide) {
    int shape = int(std::lround(wide * 100));
    auto [it, added] = g_textures.try_emplace(shape, 0);
    if (!it->second) it->second = game::MakeGreyTexture(MakeFrame(wide));
    return it->second;
}

}  // namespace

// a HUD panel's plain init (player, slot, descriptor, from), cdecl
X86_EXTERN_FUNC(__imp__sub_000B5C30);
X86_FUNC(sub_000B5C30) {
    constexpr uint32_t kCameraView = 0x1800F4;  // the Micro-Camera's panel: a tint, the frame, then its marks
    constexpr uint32_t kSilos = 0x180EC4;       // Equinox's missiles
    constexpr uint32_t kRonin = 0x180B98;       // the view of a Phoenix Ronin
    constexpr uint32_t kSamurai = 0x180CC0;     // the sight of a Phoenix Samurai
    constexpr uint32_t kSlotItems = 8, kFrame = 1, kPlayerView = 0x8DE;
    uint32_t player = kernel::R32(ctx.esp + 4), slot = kernel::R32(ctx.esp + 8), panel = kernel::R32(ctx.esp + 12);
    __imp__sub_000B5C30(ctx, base);
    if (panel == kSilos) game::SiloPanelMade(slot);
    if (panel == kRonin) game::RoninPanelMade(player, slot);
    if (panel == kSamurai) game::SamuraiPanelMade(player, slot);
    if (panel != kCameraView) return;
    game::CameraPanelMade(player, slot);
    uint32_t frame = kernel::R32(kernel::R32(slot + kSlotItems) + kFrame * 4);
    if (!frame) return;
    game::MarkSharp(frame, game::Sharp::CameraFrame);
    uint32_t index = uint32_t(kernel::G<int8_t>(player + kPlayerView));
    std::lock_guard<std::mutex> lock(g_lock);
    if (index < g_items.size()) g_items[index] = frame;
}

bool game::DrawCameraFrame(X86Context& ctx, const SharpSprite& s) {
    if (!Opt().scope_glass) return false;
    uint32_t view = 0;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        for (uint32_t i = 0; i < g_items.size(); i++) {
            if (g_items[i] == s.item) view = kernel::R32(hud::kViews + i * 4);
        }
    }
    if (!view) return false;
    hud::Painter p(ctx, s.item, view, 0);
    if (!p.Ready()) return false;
    uint32_t texture = FrameFor(p.HalfWide() / p.HalfHigh());
    if (!texture) return false;
    p.Use(texture), p.Cover(kWidth, 0);
    return true;
}
