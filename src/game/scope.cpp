#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>

#include "game/fpsfixes/step.h"
#include "game/pc_guns.h"
#include "game/scope_pictures.h"
#include "game/sharp_hud.h"
#include "xdk/hle.h"

// The sniper scope is a HUD panel: a 480x480 circle between two black bars on the 640x480 view. On a view 240 high
// (two players, top and bottom) its init 0xB5E80 halves the items' height only, so the circle came out twice as wide
// as tall. The circle's width is halved around its middle too, and the bars widen to meet it.
namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kScope = 0x17FF4C;      // the panel's descriptor
constexpr uint32_t kAimsSight = 0x180A74;  // the AIMS-20's, red over the view and a sight on it
constexpr uint32_t kViews = 0x1F661C;
constexpr uint32_t kPlayerView = 0x8DE;  // byte
// view: its size, floats
constexpr uint32_t kViewWidth = 0xF8;
constexpr uint32_t kViewHeight = 0xFC;
constexpr float kFullWidth = 640;
constexpr float kFullHeight = 480;
// HUD slot: its items, in the descriptor's order (circle, left bar, right bar)
constexpr uint32_t kSlotItems = 0x08;
constexpr uint32_t kCircle = 0;
constexpr uint32_t kLeftBar = 1;
constexpr uint32_t kRightBar = 2;
// 2D item: frame pixels, shorts
constexpr uint32_t kItemTexture = 0x0C;
constexpr uint32_t kItemX = 0x24;
constexpr uint32_t kItemTextureSize = 0x28;  // two shorts
constexpr uint32_t kItemW = 0x2C;
constexpr uint32_t kItemTexels = 0x34;       // two shorts, less one: what is shown of it

bool HalvedHeightOnly(uint32_t player) {
    uint32_t view = R32(kViews + G<int8_t>(player + kPlayerView) * 4);
    return view && G<float>(view + kViewHeight) < kFullHeight && G<float>(view + kViewWidth) >= kFullWidth;
}

// A mission without a sniper rifle has no picture of its scope, and the game leaves an item without one out: the other
// guns had only the bars beside it. The scopes drawn in its place need one there, if only the bars' white.
void StandIn(uint32_t circle, uint32_t bar) {
    if (R32(circle + kItemTexture) || !R32(bar + kItemTexture)) return;
    kernel::W32(circle + kItemTexture, R32(bar + kItemTexture));
    kernel::W32(circle + kItemTextureSize, R32(bar + kItemTextureSize));
    // twice the texture each way, as of its own picture: the game draws it in four
    for (uint32_t side : {0u, 2u})
        G<int16_t>(circle + kItemTexels + side) = int16_t(G<uint16_t>(bar + kItemTextureSize + side) * 2 - 1);
}

}  // namespace

// a HUD panel's init (player, slot, descriptor, from), cdecl
X86_EXTERN_FUNC(__imp__sub_000B5E80);
X86_FUNC(sub_000B5E80) {
    uint32_t player = R32(ctx.esp + 4);
    uint32_t slot = R32(ctx.esp + 8);
    uint32_t descriptor = R32(ctx.esp + 12);
    __imp__sub_000B5E80(ctx, base);
    uint32_t items = R32(slot + kSlotItems);
    if (descriptor == kAimsSight) {
        if (uint32_t tint = R32(items)) {
            game::MarkSharp(tint, game::Sharp::Sight);
            game::OwnSight(tint, uint32_t(G<int8_t>(player + kPlayerView)));
        }
        if (uint32_t sight = R32(items + 4)) game::MarkSharp(sight, game::Sharp::Hidden);
    }
    if (descriptor != kScope) return;
    uint32_t circle = R32(items + kCircle * 4);
    if (circle) {
        game::MarkSharp(circle, game::Sharp::Scope);
        game::OwnScope(circle, uint32_t(G<int8_t>(player + kPlayerView)));
    }
    uint32_t beside[] = {R32(items + kLeftBar * 4), R32(items + kRightBar * 4)};
    for (uint32_t bar : beside) {
        if (bar) game::MarkSharp(bar, game::Sharp::ScopeSide);
    }
    if (circle && beside[0]) StandIn(circle, beside[0]);
    game::OwnScopeSides(beside[0], beside[1], uint32_t(G<int8_t>(player + kPlayerView)));
    game::PrepareScope();
    game::GiveScopes();
    if (!HalvedHeightOnly(player)) return;
    uint32_t left = R32(items + kLeftBar * 4);
    uint32_t right = R32(items + kRightBar * 4);
    if (!circle || !left || !right) return;
    int16_t shift = int16_t(G<int16_t>(circle + kItemW) / 4);
    G<int16_t>(circle + kItemX) += shift;
    G<int16_t>(circle + kItemW) -= 2 * shift;
    G<int16_t>(left + kItemW) += shift;
    G<int16_t>(right + kItemX) -= shift;
    G<int16_t>(right + kItemW) += shift;
}

// The zoom's blur. On one player's missions the game mixed half of the last picture into each new one while the zoom
// changed, and for some frames after: two or three whole copies of the view, far apart. The renderer smears the scene
// along the zoom's way instead (gpu::kZooming), before the scope goes over it, from what the zoom was over the last
// moment, so that it looks the same at any frame rate. Matches had none; here each player's view has its own, split
// screen too.
namespace {

using Clock = std::chrono::steady_clock;

constexpr uint32_t kPlayerObjects = 0x1F6654;  // by view
constexpr uint32_t kController = 0xBC, kZoom = 0x860;
constexpr uint32_t kOwnViews = 4;
constexpr float kMoment = 0.03f;  // seconds the blur reaches back

struct ZoomAt {
    Clock::time_point time;
    float zoom = 1;
};

struct Zooms {
    std::array<ZoomAt, 64> at;  // the last ones, at[next - 1] the latest
    size_t next = 0, count = 0;

    const ZoomAt& Before(size_t frames) const { return at[(next + at.size() - 1 - frames) % at.size()]; }

    void Note(float zoom) {
        // the game's own steps are 15 percent in a 60th of a second at most: any more is a scope raised, lowered or changed
        float most = 1 + 0.2f * std::max(G<float>(game::kStepScale), 0.1f);
        if (!(zoom >= 1)) zoom = 1;
        if (count && (zoom > Before(0).zoom * most || zoom * most < Before(0).zoom)) count = 0;
        at[next] = {Clock::now(), zoom};
        next = (next + 1) % at.size();
        count = std::min(count + 1, at.size());
    }

    float Smear() const {
        if (!count) return 1;
        auto then = Clock::now() - std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(kMoment));
        float was = Before(0).zoom;
        for (size_t i = 0; i < count && Before(i).time > then; i++) {
            was = Before(i).zoom;
            if (i + 1 == count || Before(i + 1).time > then) continue;
            float whole = std::chrono::duration<float>(Before(i).time - Before(i + 1).time).count();
            float part = std::chrono::duration<float>(Before(i).time - then).count();
            was += (Before(i + 1).zoom - was) * (whole > 0 ? part / whole : 0);
        }
        float grown = Before(0).zoom / was;
        return std::fabs(grown - 1) < 0.001f ? 1 : grown;
    }
};
std::array<Zooms, kOwnViews> g_zooms;

}  // namespace

float game::ZoomSmear(uint32_t view) {
    if (!view) return 1;
    for (uint32_t i = 0; i < kOwnViews; i++) {
        if (R32(kViews + i * 4) == view) return g_zooms[i].Smear();
    }
    return 1;
}

// The zoom a scope comes up at is the one it was last left at, kept by weapon in the player's own (+0x158, 12 bytes
// apart) and at first the root of the weapon's most. The game keeps it under the record the weapon's rounds are counted
// in: its first mode's. A rifle whose scope is its second mode, as RetroWars' are and the game's own sniper rifle is when
// its first record is lent to another gun, has a first mode with no zoom, and its scope came up at 1 each time. Such a
// one keeps its zoom under its own record, while the zoom is taken and kept.
class OwnZoom {
public:
    explicit OwnZoom(uint32_t player) {
        constexpr uint32_t kWeapon = 0xB8, kInHand = 0x52;
        const uint32_t weapon = player ? R32(player + kWeapon) : 0;
        const int record = weapon ? G<int8_t>(weapon + kInHand) : 0;
        if (record <= 0) return;
        const uint32_t own = kRecords + uint32_t(record) * kRecordSize, first = G<uint16_t>(own + kRoundsIn);
        if (first == uint32_t(record) || G<float>(kRecords + first * kRecordSize + kMost) > 1 || !(G<float>(own + kMost) > 1)) return;
        at_ = own;
        G<uint16_t>(at_ + kRoundsIn) = uint16_t(record);
        first_ = uint16_t(first);
    }
    ~OwnZoom() {
        if (at_) G<uint16_t>(at_ + kRoundsIn) = first_;
    }
    OwnZoom(const OwnZoom&) = delete;
    OwnZoom& operator=(const OwnZoom&) = delete;

private:
    static constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C, kRoundsIn = 0x02, kMost = 0x88;
    uint32_t at_ = 0;
    uint16_t first_ = 0;
};

constexpr uint32_t kWeaponHeld = 0xB8, kAimBits = 0x50, kRecordInHand = 0x52, kZoomTo = 0x864;

bool HoldsRedDot(uint32_t player) {
    const uint32_t weapon = player ? R32(player + kWeaponHeld) : 0;
    return weapon && game::HasRedDot(G<uint8_t>(weapon + kRecordInHand));
}

// The P90 and the minigun have one zoom: the game takes the buttons for more or less of it only from who aims, so for that long this one
// does not.
class FixedZoom {
public:
    explicit FixedZoom(uint32_t player) {
        const uint32_t weapon = HoldsRedDot(player) ? R32(player + kWeaponHeld) : 0;
        if (!weapon || !(G<uint8_t>(weapon + kAimBits) & 1)) return;
        bits_ = weapon + kAimBits;
        G<uint8_t>(bits_) &= uint8_t(~1);
    }
    ~FixedZoom() {
        if (bits_) G<uint8_t>(bits_) |= 1;
    }
    FixedZoom(const FixedZoom&) = delete;
    FixedZoom& operator=(const FixedZoom&) = delete;

private:
    uint32_t bits_ = 0;
};

// the scope comes up (player), cdecl: its zoom as it was left. The game asks an option of the player's for that, and without
// it brings every scope up at 1; no menu shows the option and no profile keeps it, so it is off but for what a checkpoint
// put back. Here it is always on.
X86_EXTERN_FUNC(__imp__sub_000B7100);
X86_FUNC(sub_000B7100) {
    constexpr uint32_t kZoomAsLeft = 0x1FE6D6, kPlayerOptions = 0x158, kIndex = 0x8DE;  // byte, a player's; signed byte
    const uint32_t player = R32(ctx.esp + 4), controller = player ? R32(player + kController) : 0;
    const int index = controller ? G<int8_t>(controller + kIndex) : 0;
    if (index >= 0 && index < int(kOwnViews)) G<uint8_t>(kZoomAsLeft + uint32_t(index) * kPlayerOptions) = 1;
    OwnZoom own(player);
    __imp__sub_000B7100(ctx, base);
    // asked as a gun is drawn too: only aiming brings it nearer
    if (controller && HoldsRedDot(player) && G<uint8_t>(R32(player + kWeaponHeld) + kAimBits) & 1) G<float>(controller + kZoomTo) = game::kRedDotZoom;
}

// a player's zoom each frame (player), cdecl; the share of the last picture stays as it was, so the mix of a flash
// grenade or a blow still shows
X86_EXTERN_FUNC(__imp__sub_000B7190);
X86_FUNC(sub_000B7190) {
    constexpr uint32_t kLastPictureShare = 0x1F667C;  // byte, 0x80 at most; 0xDAC20 takes 16 off it a frame
    uint32_t player = R32(ctx.esp + 4);
    uint8_t share = G<uint8_t>(kLastPictureShare);
    {
        OwnZoom own(player);  // and where it is kept
        FixedZoom fixed(player);
        __imp__sub_000B7190(ctx, base);
    }
    G<uint8_t>(kLastPictureShare) = share;
    if (!player) return;
    for (uint32_t i = 0; i < kOwnViews; i++) {
        if (R32(kPlayerObjects + i * 4) != player) continue;
        uint32_t controller = R32(player + kController);
        if (controller) g_zooms[i].Note(G<float>(controller + kZoom));
        if (controller) game::PrepareCarriedScopes(controller);
        return;
    }
}
