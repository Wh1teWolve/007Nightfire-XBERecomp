// The game's panel 0xB3A10 (controller data, slot, player) shows its items while the data's flags (+0x858) have 0x10,
// which 0xACF50 sets under water and while the player hangs by his hands (posture 6): item 0 is the frame with its - and +
// ends, item 1 the light in it, cut 28 + 200 x share texels long from the picture, item 2 the hand shown while he hangs.
// The share is the air (+0x850, of 100) or, hanging, 100 less the grip used (+0x85C), which grows as he hangs (0xAFD10) and lets
// him go at 100. The frame's item stands for all of our bar and the light's is hidden; the hand stays the game's picture,
// moved beside our bar.
#include "game/breath_bar.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <string>
#include <unordered_map>

#include "common/mission_notice.h"
#include "common/save_keep.h"
#include "game/hud_marks.h"
#include "game/sharp_hud.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kPanel = 0xB3A10;
constexpr uint32_t kPlayerObjects = 0x1F6654, kPlayers = 4;
constexpr uint32_t kData = 0xBC, kPosture = 0xD2;  // the object's
constexpr int16_t kHanging = 6;
constexpr uint32_t kHud = 0x770, kAir = 0x850, kGripUsed = 0x85C;  // the controller data's
constexpr uint32_t kGoggles = 0x206;  // a view's lens: from 1 to 3 the goggles' battery shows (0xB3DA0, 0xB3EE0)
// the HUD's slots
constexpr uint32_t kSlots = 8, kSlotSize = 32, kSlotCount = 22, kSlotItems = 0x08, kSlotItemCount = 0x18;
constexpr uint32_t kBreathSlot = 5;
constexpr uint32_t kDescribedBy = 8;  // words of a slot's description, the panel's among them
constexpr uint32_t kFrame = 0, kLight = 1, kHand = 2;
constexpr float kFull = 100;

struct Owner {
    uint32_t object = 0, data = 0, player = 0, frame = 0;
    float hand_right = 0, middle = 0;  // where the hand goes, on the 640x480 frame, once the bar is drawn
    bool placed = false;
};
std::mutex g_lock;
std::unordered_map<uint32_t, Owner> g_bars;  // by the frame's item
std::unordered_map<uint32_t, uint32_t> g_hands;  // the hand's item, to its frame's
save::Keep g_keep{g_bars, g_hands};

// colours at half, as a sprite's are
constexpr uint32_t kAirColour = 0x3C6F78, kGripColour = 0x3C7355, kLow = 0x7F5514, kOut = 0x7F2A23, kGrey = 0x6C7074;


bool IsPanel(uint32_t description) {
    for (uint32_t i = 0; i < kDescribedBy; i++)
        if (R32(description + i * 4) == kPanel) return true;
    return false;
}

}  // namespace

// The HUD is built (0xB6AA0) from a table of descriptions, by slot: this slot is empty in the matches', whose maps have
// the panel's pictures all the same.
void game::BreathBarInMatches() {
    constexpr uint32_t kMissionPanels = 0x180EE0, kMatchPanels = 0x1812F0;
    uint32_t panel = R32(kMissionPanels + kBreathSlot * 4), theirs = kMatchPanels + kBreathSlot * 4;
    if (!R32(theirs) && IsPanel(panel)) kernel::W32(theirs, panel);
}

// The game shows the panel to who swims or hangs (0xACF80), not to who stands on the bottom and runs out of air as fast.
void game::ShowBreathBar(uint32_t controller) {
    constexpr uint32_t kMatch = 0x260018, kFlags = 0x858, kUnderWater = 0x10, kSlotShown = 0x1C, kSlotMade = 0x1F;
    uint32_t hud = controller && R32(kMatch) ? R32(controller + kHud) : 0;
    if (!hud || !(R32(controller + kFlags) & kUnderWater)) return;
    uint32_t slot = hud + kSlots + kBreathSlot * kSlotSize;
    if (G<uint8_t>(slot + kSlotMade)) G<uint8_t>(slot + kSlotShown) = 1;
}

void game::MarkBreathBar(uint32_t player) {
    uint32_t object = player < kPlayers ? R32(kPlayerObjects + player * 4) : 0;
    uint32_t data = object ? R32(object + kData) : 0, hud = data ? R32(data + kHud) : 0;
    if (!hud) return;
    for (uint32_t i = 0; i < kSlotCount; i++) {
        uint32_t slot = hud + kSlots + i * kSlotSize, description = R32(slot);
        if (!description || G<uint16_t>(slot + kSlotItemCount) <= kHand || !IsPanel(description)) continue;
        uint32_t items = R32(slot + kSlotItems);
        uint32_t frame = items ? R32(items + kFrame * 4) : 0, light = items ? R32(items + kLight * 4) : 0;
        uint32_t hand = items ? R32(items + kHand * 4) : 0;
        if (!frame || !light) return;
        {
            std::lock_guard<std::mutex> lock(g_lock);
            Owner& o = g_bars[frame];
            o.object = object, o.data = data, o.player = player, o.frame = frame;
            if (hand) g_hands[hand] = frame;
        }
        MarkSharp(frame, Sharp::BreathBar);
        MarkSharp(light, Sharp::Hidden);
        if (hand) MarkSharp(hand, Sharp::BreathHand);
        return;
    }
}

// 36 fine cells between two thin brackets, lit from the middle out: as the share drops they go out from both ends
bool game::DrawBreathBar(X86Context& ctx, SharpSprite& s) {
    Owner owner;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        auto it = g_bars.find(s.item);
        if (it == g_bars.end()) return false;
        owner = it->second;
    }
    if (R32(kPlayerObjects + owner.player * 4) != owner.object || R32(owner.object + kData) != owner.data) return false;
    uint32_t view = R32(hud::kViews + owner.player * 4);
    if (!view) return false;
    bool hanging = G<int16_t>(owner.object + kPosture) == kHanging;
    float share = std::clamp((hanging ? kFull - G<float>(owner.data + kGripUsed) : G<float>(owner.data + kAir)) / kFull, 0.0f, 1.0f);
    uint32_t colour = share < 1.0f / 6 ? kOut : share < 1.0f / 3 ? kLow : hanging ? kGripColour : kAirColour;

    hud::Painter p(ctx, s.item, view, kGrey);
    if (!p.Ready()) return false;
    p.UseMarks();
    // the goggles' battery shows where the bar is (the game draws the two there): under it, then
    constexpr float kBelowBattery = 18;  // of the 640x480 frame
    float middle = s.y + s.h / 2 + (G<uint16_t>(view + kGoggles) - 1u < 3u ? kBelowBattery : 0);
    // units of the painter, as the goggles' battery (flight_view.cpp)
    constexpr int kCells = 36;
    constexpr float kApart = 0.01125f, kEnd = 0.0075f, kTall = 0.011f, kLip = 0.006f;
    constexpr float kDim = 0.2f, kLit = 0.75f, kBracket = 0.7f;
    constexpr float kUnderBox = 0.055f, kUnderBattery = 0.075f;  // below a message's box
    const float under = mission_notice::Reaches() * 2 - 1 + kUnderBox + (G<uint16_t>(view + kGoggles) - 1u < 3u ? kUnderBattery : 0);
    float x = p.X(s.x + s.w / 2), y = std::max(p.Y(middle), under), m = float(kCells - 1) / 2;
    for (int i = 0; i < kCells; i++) {
        float lit = std::clamp(share * kCells / 2 - (std::abs(float(i) - m) - 0.5f), 0.0f, 1.0f);
        float at = x + (float(i) - m) * kApart;
        p.Colour(kGrey);
        p.Draw(hud::kCell, at, y, kDim * (1 - lit));
        if (lit > 0) p.Colour(colour), p.Draw(hud::kCell, at, y, (kDim + kLit) * lit);
    }
    float half = m * kApart + kEnd, line = std::max(1.0f, std::round(p.Unit() * 0.0027f)) / p.Unit();
    p.Colour(kGrey);
    for (float side : {-1.0f, 1.0f}) {
        float edge = x + side * half, inner = edge - side * kLip;
        p.Bar(std::min(edge, edge - side * line), std::max(edge, edge - side * line), y - kTall, 2 * kTall, kBracket);
        p.Bar(std::min(edge, inner), std::max(edge, inner), y - kTall, line, kBracket);
        p.Bar(std::min(edge, inner), std::max(edge, inner), y + kTall - line, line, kBracket);
    }
    // the hand's place: left of the bracket, by the bracket's height again
    Screen screen = HudScreen();
    float per_frame = p.Unit() / (screen.w / hud::kFrameWidth);  // frame units a painter unit
    std::lock_guard<std::mutex> lock(g_lock);
    Owner& o = g_bars[s.item];
    o.hand_right = s.x + s.w / 2 - (half + 2 * kTall) * per_frame, o.middle = middle, o.placed = true;
    return true;
}

bool game::PlaceBreathHand(SharpSprite& s) {
    std::lock_guard<std::mutex> lock(g_lock);
    auto hand = g_hands.find(s.item);
    if (hand == g_hands.end()) return false;
    auto bar = g_bars.find(hand->second);
    if (bar == g_bars.end() || !bar->second.placed) return false;
    s.x = bar->second.hand_right - s.w, s.y = bar->second.middle - s.h / 2;
    return false;  // the game draws it there
}
