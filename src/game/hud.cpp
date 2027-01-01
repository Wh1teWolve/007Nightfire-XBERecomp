#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <climits>
#include <cctype>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>

#include "common/aspect.h"
#include "common/match_slots.h"
#include "common/options.h"
#include "common/save_keep.h"
#include "game/phone_gadget.h"
#include "game/spectate.h"
#include "game/ammo_rounds.h"
#include "game/bomb_mode.h"
#include "game/bones.h"
#include "game/breath_bar.h"
#include "game/crouch_height.h"
#include "game/damage_marker.h"
#include "game/dossier.h"
#include "game/energy_bar.h"
#include "game/fpsfixes/animated_textures.h"
#include "game/health_bar.h"
#include "game/hud_corner.h"
#include "game/hud_marks.h"
#include "game/lan_match.h"
#include "game/loading_hints.h"
#include "game/match_ammo.h"
#include "game/match_clock.h"
#include "game/match_end.h"
#include "game/name_colours.h"
#include "game/pause_dancer.h"
#include "game/pc_guns.h"
#include "game/pc_maps.h"
#include "game/pc_water.h"
#include "game/radar_arrows.h"
#include "game/radar_reveal.h"
#include "game/overview_camera.h"
#include "game/photo_mode.h"
#include "game/flight_view.h"
#include "game/results_screen.h"
#include "game/round_modes.h"
#include "game/scope_pictures.h"
#include "game/sharp_hud.h"
#include "game/space_suit.h"
#include "game/weapon_sets.h"
#include "xdk/hle.h"

// The 2D is laid out on the 640x480 frame, which a wider output shows at its own shape. While a player's view, the
// HUD's or the menus' draws its 2D layer, each sprite keeps its 4:3 shape at its panel's side of the view, with s the
// 4:3 share of the output's width: x' = left + (x - left) * s + anchor * width * (1 - s). A side of a sprite on a side
// of the view stays there and its other side goes where a centered sprite's would, so a full-screen overlay built
// from pieces still covers the view. Markers the HUD places on the world through the view's projection (0xDB230),
// which already fits the wide view, are moved out as far as their panel's placement brings them in, so only their
// width narrows. The grapple's icon is one, placed by the ammo panel on the right; near a side of the view it is no
// overlay piece, so it keeps its shape there.

namespace {

constexpr uint32_t kViews = 0x1F661C;  // one per player, then the other cameras
constexpr uint32_t kViewCount = 11;
constexpr uint32_t kPlayerViews = 5;  // the players, then the cutscene camera (4), which draws the subtitles
constexpr uint32_t kHudView = 5;   // the view id the HUD panels' items carry
constexpr uint32_t kMenuView = 7;  // the menus' items, built by 0x72D10
constexpr uint32_t kLoadingView = 10;  // the loading screen's picture and hint (0xBF9F0)
// byte: a level is loading, 0xBFA60 to 0xDFF90; the frames between file reads (0xDC8A0) draw its dots by themselves
constexpr uint32_t kLoading = 0x2ADF50;
constexpr uint32_t kDotDrawn = 0xDC94D;  // where a dot's sprite returns to
// view: its rectangle on the frame, floats
constexpr uint32_t kViewLeft = 0xDC;
constexpr uint32_t kViewRight = 0xE0;
constexpr uint32_t kViewBottom = 0xE8;

// 2D layer, cdecl (view, items, first, end)
constexpr uint32_t kLayerArgs = 4;
constexpr uint32_t kArgView = 0;
constexpr uint32_t kArgItems = 1;
constexpr uint32_t kArgFirst = 2;
constexpr uint32_t kArgEnd = 3;

// a player's HUD, built by 0xB6AA0 (player, from) unless from's +0xDB is 2 or 0x11
constexpr uint32_t kPlayerHud = 0x770;
constexpr uint32_t kFromKind = 0xDB;
// HUD: panel slots from +8; slot +0 descriptor, +8 its items, then the items the panel adds
constexpr uint32_t kHudSlots = 0x08;
constexpr uint32_t kSlotCount = 22;
constexpr uint32_t kSlotSize = 0x20;
constexpr uint32_t kSlotItems = 0x08;
constexpr uint32_t kSlotItemCount = 0x18;    // ushort
constexpr uint32_t kDescriptorExtra = 0x16;  // ushort

// sprite list, cdecl (records, count): what the 2D layer queued
constexpr uint32_t kRecordSize = 0x30;
constexpr uint32_t kRecordX = 0x10;
constexpr uint32_t kRecordW = 0x18;

// sprite queue, cdecl (x, y, w, h, u, v, uw, vh, colour): frame pixels
constexpr uint32_t kSpriteX = 4;
constexpr uint32_t kSpriteY = 8;
constexpr uint32_t kSpriteW = 0xC;
constexpr uint32_t kSpriteH = 0x10;
constexpr uint32_t kSpriteU = 0x14;
constexpr uint32_t kSpriteUw = 0x1C;
constexpr uint32_t kSpriteColour = 0x24;

constexpr float kFrameMiddleX = 320;
constexpr float kFrameMiddleY = 240;
constexpr uint32_t kFmvFill = 0;
constexpr uint32_t kFmv43 = 1;
// a menu page's background film (page +0xC4) loops (0x93115); the menus stay 4:3, so it does too
constexpr uint32_t kFilmLoops = 8;  // 0xDCCD0's second argument, from the stack pointer
constexpr uint32_t kReplayFilm = 0x4E504C59;  // 0xDCCD0's "NPLY": the film playing again
// films FILL would cut: the EA and MGM logos (any language's, 0xDCCD0 picks it from this id) and the ending
constexpr uint32_t kEaFilm = 0x7370048;
constexpr uint32_t kMgmFilm = 0x7380048;
constexpr uint32_t kEndFilm = 0x73F0048;
// byte: 0xE8CF0 decodes no picture on the call after one that decoded, the console's next 60 Hz frame
constexpr uint32_t kFilmSkipDecode = 0x2FF761;
constexpr std::chrono::duration<double> kConsoleFrame{1.0 / 60};
constexpr uint32_t kSprite = 0xE6790;
constexpr float kFrameWidth = 640;
constexpr float kFrameHeight = 480;
constexpr uint32_t kBlack = 0xFF000000;  // the film's 0xFF808080 is full colour
constexpr float kSlack = 0.5f;
constexpr float kLeft = 0;
constexpr float kCenter = 0.5f;
constexpr float kRight = 1;
constexpr float kAuto = -1;  // the third of the view the item draws in

// HUD panel descriptors placed at a side; the other panels stay in the middle. The multiplayer panels hold their
// pieces anywhere on the screen and place them every frame
struct Panel {
    uint32_t descriptor;
    float anchor;
};
constexpr uint32_t kHealthRing = 0x17FDE8;
constexpr uint32_t kRadarPanel = 0x1806D8;
constexpr uint32_t kActionIcon = 18;  // the ring's item 0xB2B50 shows at the top right: grapple, hang...
constexpr uint32_t kGrappleMarker = 7;  // the ammo panel's item 0xB1F90 puts on the nearest grapple point
constexpr Panel kPanels[] = {{kHealthRing, kLeft},  // health ring
                             {0x17F930, kRight},  // ammo
                             {0x180FBC, kRight},  // ammo, multiplayer
                             {0x181138, kAuto},   // multiplayer health bar
                             {0x181180, kAuto},
                             {0x1812D4, kAuto},
                             {kRadarPanel, kRight},  // multiplayer radar
                             {0x180EC4, kRight}};  // Equinox's missile silos

uint32_t g_view = 0;  // while its 2D layer draws
// while a panel places its markers on the world, its anchor (0xB4760 its targets and 0xB4330 the flare in the middle,
// 0xB1F90 the grapple's icon on the right); kAuto while none does
float g_marker_anchor = kAuto;
bool g_film = false;  // the film player's frame draws
bool g_placed = false;  // sprites drawn from here, already where they belong
bool g_film_43 = false;  // the film playing stays 4:3: a menu page's background, the EA logo or the ending
float g_anchor = kCenter;
bool g_marker = false;  // the run of items is placed on the world
game::Sharp g_sharp = game::Sharp::No;  // the run is one item, drawn at the screen's pixels
uint32_t g_sharp_item = 0;
bool g_sharp_drawn = false;
std::mutex g_lock;
std::unordered_map<uint32_t, float> g_anchors;  // 2D item -> its panel's anchor
// 2D items placed on the world -> the anchor their place was moved out by, which places them in place of their panel's
std::unordered_map<uint32_t, float> g_markers;
// the radar's items -> the anchor of their view's left side, which they take on the left with its setting
std::unordered_map<uint32_t, float> g_radar_left;
save::Keep g_keep{g_anchors, g_markers, g_radar_left};

float AnchorOf(uint32_t item) {
    std::lock_guard<std::mutex> lock(g_lock);
    auto marker = g_markers.find(item);
    if (marker != g_markers.end()) return marker->second;
    if (game::Opt().radar_left)
        if (auto left = g_radar_left.find(item); left != g_radar_left.end()) return left->second;
    auto it = g_anchors.find(item);
    return it == g_anchors.end() ? kCenter : it->second;
}

bool IsMarker(uint32_t item) {
    std::lock_guard<std::mutex> lock(g_lock);
    return g_markers.contains(item);
}

float AnchorAt(uint32_t records, int32_t count) {
    if (count <= 0) return kAuto;
    float lo = kernel::G<float>(records + kRecordX);
    float hi = lo;
    for (int32_t i = 0; i < count; i++) {
        float x = kernel::G<float>(records + i * kRecordSize + kRecordX);
        lo = std::min(lo, x);
        hi = std::max(hi, x + kernel::G<float>(records + i * kRecordSize + kRecordW));
    }
    float left = kernel::G<float>(g_view + kViewLeft);
    float right = kernel::G<float>(g_view + kViewRight);
    float third = (right - left) / 3;
    float middle = (lo + hi) / 2;
    if (middle < left + third) return kLeft;
    return middle > right - third ? kRight : kCenter;
}

float Placed(float x, float anchor, float left, float right) {
    float share = game::NarrowShare();
    return left + (x - left) * share + anchor * (right - left) * (1 - share);
}

// both sides by the anchor, so the sprite keeps its shape
void PlaceBoth(float& x, float& w, float anchor, float left, float right) {
    float end = Placed(x + w, anchor, left, right);
    x = Placed(x, anchor, left, right);
    w = end - x;
}

// a side on a side of the view stays there, and the other goes where a centered sprite's would
void Place(float& x, float& w, float anchor, float left, float right) {
    bool at_left = x <= left + kSlack;
    bool at_right = x + w >= right - kSlack;
    if (at_left || at_right) anchor = kCenter;
    float x1 = at_left ? x : Placed(x, anchor, left, right);
    float x2 = at_right ? x + w : Placed(x + w, anchor, left, right);
    x = x1;
    w = x2 - x1;
}

// the sides beside a picture narrowed to 4:3, where older frames would show: its texture times black, as sprites so
// they keep their place among its draws
void DrawSideBars(X86Context& ctx, float width) {
    g_placed = true;
    for (float left : {0.0f, kFrameWidth - width}) {
        std::array<uint32_t, 9> args = {std::bit_cast<uint32_t>(left), 0, std::bit_cast<uint32_t>(width),
                                        std::bit_cast<uint32_t>(kFrameHeight), 0, 0, 0, 0, kBlack};
        kernel::CallGuest(ctx, kSprite, args.data(), args.size());
    }
    g_placed = false;
}

// a sprite into the 4:3 middle of the frame
void Narrow(X86Context& ctx) {
    float& x = kernel::G<float>(ctx.esp + kSpriteX);
    float& w = kernel::G<float>(ctx.esp + kSpriteW);
    float share = game::NarrowShare();
    x = kFrameMiddleX + (x - kFrameMiddleX) * share;
    w *= share;
}

void NarrowToMiddle(X86Context& ctx) {
    Narrow(ctx);
    DrawSideBars(ctx, (kFrameWidth - kernel::G<float>(ctx.esp + kSpriteW)) / 2);
}

// The film is one 640x480 sprite, which a wider frame would stretch: FILL widens its height with it, so the film
// keeps its shape and fills the screen (the letterbox bars go past the edges) up to 16:9, past which it fills a 16:9
// box in the middle; 4:3 narrows it into the middle.
void PlaceFilm(X86Context& ctx) {
    if (!game::Wide()) return;
    float& y = kernel::G<float>(ctx.esp + kSpriteY);
    float& h = kernel::G<float>(ctx.esp + kSpriteH);
    uint32_t scale = g_film_43 ? kFmv43 : game::Opt().fmv_scale;
    if (scale == kFmvFill) {
        float& x = kernel::G<float>(ctx.esp + kSpriteX);
        float& w = kernel::G<float>(ctx.esp + kSpriteW);
        float box = game::WideBoxWidth();
        float fill = box / game::NarrowShare();
        x = kFrameMiddleX + (x - kFrameMiddleX) * box;
        w *= box;
        y = kFrameMiddleY + (y - kFrameMiddleY) * fill;
        h *= fill;
        if (box < 1) DrawSideBars(ctx, (kFrameWidth - w) / 2);
        return;
    }
    NarrowToMiddle(ctx);
}

// a textured sprite over the whole frame in the menus' view (the title screen's picture) or the loading screen's
bool Background(X86Context& ctx) {
    bool menu = g_view == kernel::R32(kViews + kMenuView * 4);
    bool loading = g_view == kernel::R32(kViews + kLoadingView * 4);
    if (!g_view || !(menu || loading)) return false;
    float x = kernel::G<float>(ctx.esp + kSpriteX);
    float y = kernel::G<float>(ctx.esp + kSpriteY);
    float w = kernel::G<float>(ctx.esp + kSpriteW);
    float h = kernel::G<float>(ctx.esp + kSpriteH);
    bool covers = x <= kSlack && y <= kSlack && w >= kFrameWidth - kSlack && h >= kFrameHeight - kSlack;
    return covers && kernel::G<float>(ctx.esp + kSpriteUw) != 0.0f;
}

// the view's projection, cdecl (point, out x y depth, view index)
constexpr uint32_t kProjectOut = 8;
constexpr uint32_t kProjectView = 0xC;
constexpr uint32_t kViewWidth = 0xF8;

// x from the view's left, where the anchor's placement narrows it back to
void Unnarrow(float& x, uint32_t index, float anchor) {
    uint32_t view = index < kViewCount ? kernel::R32(kViews + index * 4) : 0;
    if (!view) return;
    float width = kernel::G<float>(view + kViewWidth);
    float share = game::NarrowShare();
    x = (x - anchor * width * (1 - share)) / share;
}

void PlaceMarkers(X86Context& ctx, uint8_t* base, void (*panel)(X86Context&, uint8_t*), float anchor) {
    g_marker_anchor = anchor;
    panel(ctx, base);
    g_marker_anchor = kAuto;
}

}  // namespace

X86_EXTERN_FUNC(__imp__sub_000DB230);
X86_FUNC(sub_000DB230) {
    uint32_t out = kernel::R32(ctx.esp + kProjectOut);
    uint32_t index = kernel::G<uint16_t>(ctx.esp + kProjectView);
    __imp__sub_000DB230(ctx, base);
    if (g_marker_anchor != kAuto && game::Wide() && out) Unnarrow(kernel::G<float>(out), index, g_marker_anchor);
}

// manual aim's sight (eax the controller, esi its item): 0xB4B60 places it by the shown sight on the view's width,
// where the shot goes, so it moves out as far as its centered placement brings it in
constexpr uint32_t kControllerPlayer = 0x8DE;
constexpr uint32_t kItemX = 0x24;  // short, view pixels
constexpr uint32_t kItemY = 0x26;
constexpr uint32_t kItemLook = 0x38;  // char, kNotDrawn for none
constexpr uint8_t kNotDrawn = 0xFF;

// The crosshair goes away on Double Cross's civilians and The Exchange's guests. With a gun it is the game's sign not to
// shoot that is left out (sharp_hud.cpp), but with bare hands, the stunner and the like it puts up none (0xB9580).
bool OnCivilian(uint32_t controller) {
    constexpr uint32_t kLevel = 0x1F658C, kMultiplayer = 0x260018, kDoubleCross = 0x07000001, kExchangeEnd = 0x07000008;
    constexpr uint32_t kAimedAt = 0x810, kKind = 0xDB, kData = 0xBC, kSide = 0x44;
    constexpr uint8_t kPerson = 2, kEnemy = 1;
    uint32_t level = kernel::R32(kLevel);
    if (kernel::R32(kMultiplayer) || level < kDoubleCross || level > kExchangeEnd) return false;
    uint32_t aimed = kernel::R32(controller + kAimedAt);
    if (!aimed || kernel::G<uint8_t>(aimed + kKind) != kPerson) return false;
    uint32_t data = kernel::R32(aimed + kData);
    return data && kernel::G<uint8_t>(data + kSide) != kEnemy;
}

X86_EXTERN_FUNC(__imp__sub_000B4B60);
X86_FUNC(sub_000B4B60) {
    uint32_t controller = ctx.eax;
    uint32_t item = ctx.esi;
    // a match's end shows the players from outside, and one who was aiming had the scope over that
    if (controller && game::MatchEndCamera()) game::StopAiming(controller);
    __imp__sub_000B4B60(ctx, base);
    game::LeaveMissileView(controller);
    if (item) {
        game::MarkSharp(item, game::Sharp::Crosshair);
        game::OwnCrosshair(item, uint32_t(kernel::G<int8_t>(controller + kControllerPlayer)));
        if (controller && (OnCivilian(controller) || game::PhoneRaised(kernel::R32(0x1F6654 + 4 * uint32_t(kernel::G<int8_t>(controller + kControllerPlayer)))))) kernel::G<uint8_t>(item + kItemLook) = kNotDrawn;
    }
    if (!item || !game::Wide()) return;
    int16_t& item_x = kernel::G<int16_t>(item + kItemX);
    float x = item_x;
    Unnarrow(x, kernel::G<int8_t>(controller + kControllerPlayer), kCenter);
    item_x = int16_t(std::lround(x));
}

// the HUD's panels that place world markers, cdecl (player, slot, descriptor)
X86_EXTERN_FUNC(__imp__sub_000B4760);
X86_FUNC(sub_000B4760) {
    uint32_t controller = kernel::R32(ctx.esp + 4), slot = kernel::R32(ctx.esp + 8);
    PlaceMarkers(ctx, base, __imp__sub_000B4760, kCenter);
    if (controller && slot) game::FlightFrame(controller, slot, true);
}

// the view from a helicopter or a tank driven by remote, as the missile's
X86_EXTERN_FUNC(__imp__sub_000B3FF0);
X86_FUNC(sub_000B3FF0) {
    uint32_t controller = kernel::R32(ctx.esp + 4), slot = kernel::R32(ctx.esp + 8);
    __imp__sub_000B3FF0(ctx, base);
    if (controller && slot) game::FlightFrame(controller, slot, false);
}

X86_EXTERN_FUNC(__imp__sub_000B4330);
X86_FUNC(sub_000B4330) {
    uint32_t controller = kernel::R32(ctx.esp + 4), slot = kernel::R32(ctx.esp + 8);
    PlaceMarkers(ctx, base, __imp__sub_000B4330, kCenter);
    if (controller && slot) game::SuitFrame(controller, slot);
}

X86_EXTERN_FUNC(__imp__sub_000B1F90);
X86_FUNC(sub_000B1F90) {
    uint32_t slot = kernel::R32(ctx.esp + 8);
    uint32_t player = kernel::R32(ctx.esp + 12);
    PlaceMarkers(ctx, base, __imp__sub_000B1F90, kRight);
    if (slot && player) game::ShowPcGunRounds(ctx, slot, player);
    game::MarkEnergyBar(slot);
    game::MarkAmmoRounds(slot);
    // two players' panels end before it
    bool has = slot && kernel::R16(slot + kSlotItemCount) > kGrappleMarker;
    uint32_t items = has ? kernel::R32(slot + kSlotItems) : 0;
    uint32_t marker = items ? kernel::R32(items + kGrappleMarker * 4) : 0;
    if (!marker) return;
    game::MarkSharp(marker, game::Sharp::GrapplePoint);
    std::lock_guard<std::mutex> lock(g_lock);
    g_markers[marker] = kRight;
}

// The multiplayer names and the assassination target's icon (0xB54D0) are placed on the projected point less half
// their width, from the view's left. Their center moves out as far as a centered placement brings it in.
namespace {

// slot: the items the panel adds, as many as its descriptor's +0x16; a name may be another item next frame
constexpr uint32_t kSlotAdded = 0x04;
constexpr uint32_t kDescriptorAdded = 0x16;
constexpr uint32_t kViewTop = 0xE4, kViewHeight = 0xFC;
constexpr uint32_t kNameHalfWidth = 0x54;  // from the stack pointer at 0xB5A11, the name's item in ecx
constexpr uint32_t kTargetWidth = 0x20;    // from the stack pointer at 0xB5BB9, the target's item in esi
int g_names_view = 0;  // the player whose names 0xB54D0 places
struct Name {
    uint32_t item, object;
    float half;  // its width's, whole
};
std::vector<Name> g_names;  // those it has placed this time

void CenterOnWorld(uint32_t item, float half) {
    if (!item) return;
    int16_t& x = kernel::G<int16_t>(item + kItemX);
    // the panels draw on the whole frame, whichever part of it is the player's view
    float center = kFrameMiddleX + (float(x) + half - kFrameMiddleX) / game::NarrowShare();
    x = int16_t(std::lround(center - half));
    std::lock_guard<std::mutex> lock(g_lock);
    g_markers[item] = kCenter;
}

float Lowered(uint32_t object) {
    constexpr uint32_t kData = 0xBC;
    for (uint32_t i = 0; i < match_slots::kPeople; i++)
        if (object == kernel::R32(match_slots::kObjects + i * match_slots::kSize) && kernel::R32(object + kData))
            return std::clamp(game::CrouchedBy(object), 0.0f, 0.6f);
    return game::LanCrouch(object);
}

uint64_t NowMs() {
    using namespace std::chrono;
    return uint64_t(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

// the head's height without the nods of its walk and shots
float SteadyHead(uint32_t object, float over) {
    struct Steady {
        float over;
        uint64_t at;
    };
    static std::unordered_map<uint32_t, Steady> known;
    constexpr float kTakes = 150, kLong = 1000;  // ms
    uint64_t now = NowMs();
    Steady& s = known.try_emplace(object, Steady{over, now}).first->second;
    float since = float(now - s.at);
    s.over = since > kLong ? over : over + (s.over - over) * std::exp(-since / kTakes);
    s.at = now;
    return s.over;
}

// The game puts a name on the middle of its player, always as large. Here it stands over the head, and gets smaller as
// the player does on the screen.
void NamesOverHeads(X86Context& ctx) {
    constexpr uint32_t kProject = 0xDB230;  // cdecl (place, out, view): out is x, y from the view's bottom, how far ahead
    constexpr uint32_t kPosition = 0x24, kItemScale = 0x3C;
    constexpr float kOverHead = 0.07f;       // metres
    constexpr float kHeadOver = 0.62f;       // the head's top over the middle, where it is not known
    constexpr float kTall = 0.94f;           // over the middle, what the size goes by
    constexpr float kWhole = 60;             // the pixels from the middle to the name at which it has its full size
    constexpr float kLeast = 0.5f, kHigh = 13;  // the least of that size, and the letters' height
    uint32_t view = kernel::R32(kViews + uint32_t(g_names_view) * 4);
    if (!view || g_names.empty()) return;
    static const uint32_t place = mem::AllocSystem(24);
    const X86Context before = ctx;
    auto project = [&](const float (&at)[3], float& x, float& y) {
        std::memcpy(&kernel::G<float>(place), at, sizeof at);
        bool ahead = int16_t(kernel::CallGuest(ctx, kProject, {place, place + 12, uint32_t(g_names_view)})) > 0;
        x = kernel::G<float>(place + 12);
        y = kernel::G<float>(place + 16);
        return ahead;
    };
    for (const Name& n : g_names) {
        float at[3], x, y, middle_x, middle_y;
        std::memcpy(at, &kernel::G<float>(n.object + kPosition), sizeof at);
        bool ahead = project(at, middle_x, middle_y);
        float middle = at[1];
        at[1] = middle + kTall;
        if (!ahead || !project(at, x, y)) continue;
        float scale = std::clamp(std::hypot(x - middle_x, y - middle_y) / kWhole, kLeast, 1.0f);
        at[1] = middle + SteadyHead(n.object, bones::HeadOver(n.object).value_or(kHeadOver - Lowered(n.object))) + kOverHead;
        if (!project(at, x, y)) continue;
        float high = kernel::G<float>(view + kViewHeight);
        y = std::clamp(y, 4.0f, high - kHigh * scale - 2);
        kernel::G<float>(n.item + kItemScale) = kernel::G<float>(n.item + kItemScale + 4) = scale;
        kernel::G<int16_t>(n.item + kItemX) = int16_t(std::lround(kernel::G<float>(view + kViewLeft) + x - n.half * scale));
        kernel::G<int16_t>(n.item + kItemY) = int16_t(std::lround(kernel::G<float>(view + kViewTop) + high - y));
        CenterOnWorld(n.item, n.half * scale);
    }
    ctx = before;
}

// 0xB2750, cdecl (item, player), puts a panel's item within the player's view, off the sides of the screen but not off
// the line between two views, where the panels of both met. The view it goes by is made smaller there.
constexpr float kOffLine = 10;

}  // namespace

namespace {

// The score's panel and the one under it that tells of a kill (0x181180) stand on the right with the radar on the
// left, each item as far from the view's right side as it was from its left. The game places their items each frame,
// in 0xB2750 or by itself in split screen; a text's width is that of the sprites it last drew.
constexpr uint32_t kScorePanel = 0x1812D4, kNoticePanel = 0x181180;
constexpr uint32_t kItemW = 0x2C, kItemH = 0x2E, kItemLayer = 0x38;
constexpr uint8_t kHidden = 0xFF;
constexpr float kTextWidth = 40;  // until it has drawn
struct Mirrored {
    float width = kTextWidth;  // a text's
    int16_t x = INT16_MIN;     // as it was put, not to be put again
};
std::unordered_map<uint32_t, Mirrored> g_mirrored;  // by item
std::array<uint32_t, kPlayerViews> g_score_slots{}, g_notice_slots{};  // each player's, as they were last placed

// one of those, while it is still in the player's HUD: a HUD is freed with its level, and the next one's built later
uint32_t Current(const std::array<uint32_t, kPlayerViews>& slots, uint32_t player) {
    constexpr uint32_t kPeople = 0x1F6654, kOwn = 0xBC;
    uint32_t slot = player < kPlayerViews ? slots[player] : 0, person = slot ? kernel::R32(kPeople + player * 4) : 0;
    uint32_t own = person ? kernel::R32(person + kOwn) : 0, hud = own ? kernel::R32(own + kPlayerHud) : 0;
    return hud && slot >= hud + kHudSlots && slot < hud + kHudSlots + kSlotCount * kSlotSize ? slot : 0;
}

void MirrorItem(uint32_t item, uint32_t view) {
    if (!item || !view) return;
    std::lock_guard<std::mutex> lock(g_lock);
    Mirrored& m = g_mirrored[item];
    int16_t& x = kernel::G<int16_t>(item + kItemX);
    if (x == m.x) return;
    float w = kernel::R16(item + kItemW);
    if (!kernel::R32(item + 0x18)) m.width = w;
    float left = kernel::G<float>(view + kViewLeft), right = kernel::G<float>(view + kViewRight);
    x = int16_t(std::lround(left + right - float(x) - m.width));
    m.x = x;
}

void MirrorSlot(uint32_t slot, uint32_t view) {
    uint32_t items = slot ? kernel::R32(slot + kSlotItems) : 0;
    for (uint32_t i = 0; items && i < kernel::R16(slot + kSlotItemCount); i++) MirrorItem(kernel::R32(items + i * 4), view);
}

// the names the kill feed has, a view's, for the game's notices of kills it hides (QuietKillNotices)
std::array<std::vector<std::string>, kPlayerViews> g_feed_names;

// not drawn, its text and fields left as they are: a notice's text can be the game's own name of a character
std::unordered_map<uint32_t, bool> g_quieted;  // the notices' items this hides
void Quiet(uint32_t index, uint32_t item) {
    constexpr uint32_t kItemText = 0x18;
    constexpr size_t kLongest = 80;
    uint32_t text = kernel::R32(item + kItemText);
    bool kill = false;
    if (text && kernel::G<char>(text)) {
        std::string said(&kernel::G<char>(text), strnlen(&kernel::G<char>(text), kLongest));
        std::lock_guard<std::mutex> lock(g_lock);
        // a name of one letter, Q's, only as a word of its own
        auto has = [&](const std::string& name) {
            auto letter = [&](size_t at) { return at < said.size() && (std::isalnum(uint8_t(said[at])) || uint8_t(said[at]) >= 0x80 || said[at] == '\''); };
            for (size_t at = said.find(name); !name.empty() && at != std::string::npos; at = said.find(name, at + 1))
                if (name.size() > 1 || (!(at && letter(at - 1)) && !letter(at + 1))) return true;
            return false;
        };
        for (const std::string& name : g_feed_names[index]) kill = kill || has(name);
    }
    bool was = g_quieted.contains(item);
    if (kill && !was) game::MarkSharp(item, game::Sharp::Hidden), g_quieted[item] = true;
    if (!kill && was) game::ForgetSharp(item), g_quieted.erase(item);
}

bool InSlot(uint32_t slot, uint32_t item) {
    uint32_t items = slot ? kernel::R32(slot + kSlotItems) : 0;
    for (uint32_t i = 0; items && i < kernel::R16(slot + kSlotItemCount); i++)
        if (kernel::R32(items + i * 4) == item) return true;
    return false;
}

}  // namespace

X86_EXTERN_FUNC(__imp__sub_000B2750);
X86_FUNC(sub_000B2750) {
    uint32_t index = kernel::G<uint16_t>(ctx.esp + 8);
    uint32_t view = index < kPlayerViews ? kernel::R32(kViews + index * 4) : 0;
    if (!view) return __imp__sub_000B2750(ctx, base);
    struct Side {
        uint32_t at;
        float screen, off;
    };
    constexpr Side kSides[] = {{kViewLeft, 0, kOffLine},
                               {kViewRight, kFrameWidth, -kOffLine},
                               {kViewTop, 0, kOffLine},
                               {kViewBottom, kFrameHeight, -kOffLine}};
    float was[4];
    for (int i = 0; i < 4; i++) {
        float& side = kernel::G<float>(view + kSides[i].at);
        was[i] = side;
        if (std::fabs(side - kSides[i].screen) > kSlack) side += kSides[i].off;
    }
    __imp__sub_000B2750(ctx, base);
    for (int i = 0; i < 4; i++) kernel::G<float>(view + kSides[i].at) = was[i];
    uint32_t item = kernel::R32(ctx.esp + 4);
    bool notice = InSlot(Current(g_notice_slots, index), item);
    if (constexpr uint32_t kMatch = 0x260018; notice && kernel::R32(kMatch)) Quiet(index, item);
    if (game::Opt().radar_left && (InSlot(Current(g_score_slots, index), item) || notice)) MirrorItem(item, view);
}

// The multiplayer score, cdecl (controller, slot, from). Its text is the first item, which the game outlines in its
// team's colour, or black without teams; it is always the black one here.
X86_EXTERN_FUNC(__imp__sub_000B5190);
X86_FUNC(sub_000B5190) {
    constexpr uint32_t kItemEdge = 0x14;  // the outline's or the shadow's colour
    constexpr uint32_t kItemFlags = 0x22;
    constexpr uint16_t kOutlined = 0x2000, kShadowed = 0x0020;
    uint32_t controller = kernel::R32(ctx.esp + 4);
    uint32_t slot = kernel::R32(ctx.esp + 8);
    __imp__sub_000B5190(ctx, base);
    uint32_t index = controller ? uint32_t(kernel::G<int8_t>(controller + kControllerPlayer)) : kPlayerViews;
    uint32_t view = index < kPlayerViews ? kernel::R32(kViews + index * 4) : 0;
    uint32_t hud = controller ? kernel::R32(controller + kPlayerHud) : 0;
    if (view && hud) {
        g_score_slots[index] = slot;
        for (uint32_t s = 0; s < kSlotCount; s++)
            if (kernel::R32(hud + kHudSlots + s * kSlotSize) == kNoticePanel) g_notice_slots[index] = hud + kHudSlots + s * kSlotSize;
        if (game::Opt().radar_left) {
            MirrorSlot(slot, view);
            MirrorSlot(g_notice_slots[index], view);
        }
    }
    uint32_t items = slot ? kernel::R32(slot + kSlotItems) : 0;
    uint32_t text = items ? kernel::R32(items) : 0;
    if (!text) return;
    uint16_t& flags = kernel::G<uint16_t>(text + kItemFlags);
    flags = uint16_t((flags & ~kShadowed) | kOutlined);
    kernel::W32(text + kItemEdge, 0x000000FF);  // black
}

game::Corner game::ScoreCorner(uint32_t player) {
    Corner corner;
    corner.right = Opt().radar_left != 0;
    uint32_t slot = Current(g_score_slots, player);
    uint32_t view = player < kPlayerViews ? kernel::R32(kViews + player * 4) : 0;
    uint32_t items = slot ? kernel::R32(slot + kSlotItems) : 0;
    if (!view || !items) return corner;
    float left = kernel::G<float>(view + kViewLeft), right = kernel::G<float>(view + kViewRight);
    // the score's own place is the view's top; a mode's things the panel holds lower down (Industrial Espionage's) are not
    float half = (kernel::G<float>(view + kViewTop) + kernel::G<float>(view + kViewBottom)) / 2;
    float lo = 1e9f, hi = -1e9f, foot = -1e9f;
    std::lock_guard<std::mutex> lock(g_lock);
    for (uint32_t i = 0; i < kernel::R16(slot + kSlotItemCount); i++) {
        uint32_t item = kernel::R32(items + i * 4);
        if (!item || kernel::G<uint8_t>(item + kItemLayer) == kHidden) continue;
        float x = kernel::G<int16_t>(item + kItemX), y = kernel::G<int16_t>(item + kItemY);
        if (y > half || g_quieted.contains(item)) continue;
        float w = kernel::R16(item + kItemW), h = kernel::R16(item + kItemH);
        if (auto m = g_mirrored.find(item); !w && m != g_mirrored.end()) w = m->second.width;
        lo = std::min(lo, x);
        hi = std::max(hi, x + w);
        foot = std::max(foot, y + (h > 0 && h < 120 ? h : 16));
    }
    if (foot < 0) return corner;
    // below the game's notice under the score, while it shows
    constexpr float kNoticeHigh = 14;
    uint32_t notice_slot = Current(g_notice_slots, player);
    uint32_t notices = notice_slot ? kernel::R32(notice_slot + kSlotItems) : 0;
    uint32_t notice = notices ? kernel::R32(notices) : 0;
    // only while it says something the feed does not: its kills' and deaths' are hidden (QuietKillNotices)
    constexpr uint32_t kItemText = 0x18;
    uint32_t said = notice ? kernel::R32(notice + kItemText) : 0;
    if (!said || !kernel::G<char>(said) || g_quieted.contains(notice)) notice = 0;
    float notice_y = notice ? kernel::G<int16_t>(notice + kItemY) : 0;
    if (notice && notice_y > foot - 40 && notice_y < foot + 60) foot = std::max(foot, notice_y + kNoticeHigh);
    float edge = corner.right ? hi : lo;
    if (game::Wide()) edge = Placed(edge, corner.right ? kRight : kLeft, left, right);
    corner.found = true;
    corner.x = edge / kFrameWidth;
    corner.y = (foot + 6) / kFrameHeight;
    return corner;
}

void game::QuietKillNotices(uint32_t player, const std::vector<std::string>& names) {
    if (player >= kPlayerViews) return;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        g_feed_names[player] = names;
    }
    uint32_t slot = Current(g_notice_slots, player), items = slot ? kernel::R32(slot + kSlotItems) : 0;
    for (uint32_t i = 0; items && i < kernel::R16(slot + kSlotItemCount); i++)
        if (uint32_t item = kernel::R32(items + i * 4)) Quiet(player, item);
}

// the multiplayer ammo, cdecl (player, slot, descriptor): the one panel there that does not go through 0xB2750
X86_EXTERN_FUNC(__imp__sub_000B6270);
X86_FUNC(sub_000B6270) {
    uint32_t controller = kernel::R32(ctx.esp + 4);
    uint32_t slot = kernel::R32(ctx.esp + 8);
    __imp__sub_000B6270(ctx, base);
    uint32_t index = uint32_t(kernel::G<int8_t>(controller + kControllerPlayer));
    uint32_t view = index < kPlayerViews ? kernel::R32(kViews + index * 4) : 0;
    uint32_t items = kernel::R32(slot + kSlotItems);
    if (!view || !items) return;
    bool above = kernel::G<float>(view + kViewBottom) < kFrameHeight - kSlack;
    bool beside = kernel::G<float>(view + kViewRight) < kFrameWidth - kSlack;
    for (uint32_t i = 0; i < kernel::R16(slot + kSlotItemCount); i++) {
        uint32_t item = kernel::R32(items + i * 4);
        if (item && above) kernel::G<int16_t>(item + kItemY) -= int16_t(kOffLine);
        if (item && beside) kernel::G<int16_t>(item + kItemX) -= int16_t(kOffLine);
    }
}

namespace {

// The radar's place, kept from when its item was made: its size setting leaves its right and top side there. The game
// puts the others on it by the item's place and size, so this comes before its frame.
struct RadarPlace {
    int16_t x, w, h;
};
std::unordered_map<uint32_t, RadarPlace> g_radars;  // by item

int RadarPercent() { return int(std::clamp(game::Opt().radar_size, game::kMinRadar, game::kMaxRadar)); }

// on the left with its setting, as far from the view's left side as it was from its right
void SizeRadar(uint32_t slot, uint32_t view) {
    uint32_t items = slot ? kernel::R32(slot + kSlotItems) : 0;
    uint32_t radar = items ? kernel::R32(items) : 0;
    if (!radar) return;
    int16_t& x = kernel::G<int16_t>(radar + kItemX);
    int16_t& w = kernel::G<int16_t>(radar + kItemW);
    int16_t& h = kernel::G<int16_t>(radar + kItemH);
    std::lock_guard<std::mutex> lock(g_lock);
    const RadarPlace& own = g_radars.try_emplace(radar, RadarPlace{x, w, h}).first->second;
    w = int16_t(own.w * RadarPercent() / 100);
    h = int16_t(own.h * RadarPercent() / 100);
    x = int16_t(own.x + own.w - w);
    if (game::Opt().radar_left && view) {
        float left = kernel::G<float>(view + kViewLeft), right = kernel::G<float>(view + kViewRight);
        x = int16_t(std::lround(left + (right - float(own.x + own.w))));
    }
}

// where the world's own z is from straight ahead of a player's camera, radians clockwise as seen from above
float WorldTurn(uint32_t player) {
    constexpr uint32_t kCamera = 0x108, kLeftZ = 0x08, kAheadZ = 0x28;  // its place in the world: left, up, ahead
    const uint32_t view = player < kPlayerViews ? kernel::R32(kViews + player * 4) : 0;
    return view ? std::atan2(-kernel::G<float>(view + kCamera + kLeftZ), kernel::G<float>(view + kCamera + kAheadZ)) : 0;
}

// The radar is the slot's own item. The first half of the added ones are the others on it, by kind from 0x1819A0: the
// objectives keep their icons, 8 texels wide, and the players' 4 wide squares become dots.
void MarkRadar(X86Context& ctx, uint32_t slot, uint32_t added, uint32_t count, uint32_t view, uint32_t seen_by, float turn) {
    constexpr uint32_t kItemUw = 0x34;
    constexpr uint32_t kItemVh = 0x36;
    constexpr int16_t kPlayerSquare = 4;
    uint32_t items = slot ? kernel::R32(slot + kSlotItems) : 0;
    uint32_t radar = items ? kernel::R32(items) : 0;
    auto mark = [](uint32_t item, bool on, game::Sharp what) {
        if (!item) return;
        if (on) return game::MarkSharp(item, what);
        if (game::SharpItem(item) == what) game::ForgetSharp(item);
    };
    bool modern = game::Opt().radar != 0;
    bool by_gunfire = game::MatchRadar() == game::RadarMode::Gunfire;
    mark(radar, !modern && game::Opt().radar_colour, game::Sharp::RadarTinted);
    mark(radar, modern, game::Sharp::Radar);
    if (radar && modern) game::TurnRadar(radar, turn);
    for (uint32_t i = 0; added && i < count / 2; i++) {
        uint32_t item = kernel::R32(added + i * 4);
        if (!item) continue;
        for (uint32_t side : {0u, 2u}) {  // across and down: a texel is a pixel at 100%
            int texels = kernel::G<int16_t>(item + kItemUw + side);
            kernel::G<int16_t>(item + kItemW + side) = int16_t(texels * RadarPercent() / 100);
        }
        bool someone = kernel::G<int16_t>(item + kItemUw) == kPlayerSquare;
        // the pips follow the radar's list, entry by entry
        uint32_t entry = match_slots::kRadarList + i * match_slots::kRadarEntry;
        uint8_t& layer = kernel::G<uint8_t>(item + kItemLayer);  // the game's again each frame
        if (by_gunfire && someone && layer != kHidden)
            if (int who = game::RadarSlot(seen_by, entry); who >= 0 && !game::RevealedTo(ctx, seen_by, uint32_t(who))) layer = kHidden;
        int height = someone ? game::RadarHeight(view, seen_by, entry) : 0;
        game::MarkRadarArrow(item, height);
        mark(item, modern && someone, game::Sharp::RadarDot);
        mark(item, !modern && height, game::Sharp::RadarSquare);
        const game::BombMark place = someone ? game::BombMark::None : game::BombRadarMark(entry);
        mark(item, place == game::BombMark::SiteA, game::Sharp::RadarSiteA);
        mark(item, place == game::BombMark::SiteB, game::Sharp::RadarSiteB);
        mark(item, place == game::BombMark::Bomb, game::Sharp::RadarBomb);
        if (someone) game::ColourBlip(seen_by, item);
    }
}

}  // namespace

// who the radar shows, cdecl (?, count): asked for right after the camera's matrix is turned round, by which each one's place is
// brought before it and its distance measured. Aimed up or down it drew those ahead and behind nearer, and someone a
// storey up farther away: here it is made level, so that only where the camera is turned to counts.
X86_EXTERN_FUNC(__imp__sub_0009DA80);
X86_FUNC(sub_0009DA80) {
    constexpr uint32_t kByRadar = 0xB5566, kMatrix = 0x2790E0;  // each axis is a column of it
    if (kernel::R32(ctx.esp) == kByRadar) {
        auto axis = [](uint32_t column) {
            return bones::V{kernel::G<float>(kMatrix + column), kernel::G<float>(kMatrix + 0x10 + column), kernel::G<float>(kMatrix + 0x20 + column)};
        };
        auto set = [](uint32_t column, bones::V v) {
            kernel::G<float>(kMatrix + column) = v.x;
            kernel::G<float>(kMatrix + 0x10 + column) = v.y;
            kernel::G<float>(kMatrix + 0x20 + column) = v.z;
        };
        // from the axis to the side, which stays level and is there even with the camera straight up or down
        const bones::V side = axis(0), up = axis(4), ahead = axis(8), level{side.x, 0, side.z};
        if (const float length = std::sqrt(bones::Dot(level, level)); length > 0.01f) {
            const bones::V right = level * (1 / length);
            const float hand = bones::Dot(bones::Cross(side, up), ahead) < 0 ? -1.0f : 1.0f;
            set(0, right);
            set(4, {});
            set(8, bones::Cross(right, {0, 1, 0}) * hand);
        }
    }
    const bool by_radar = kernel::R32(ctx.esp) == kByRadar;
    const uint32_t seen_by = kernel::R32(ctx.esp + 4);
    __imp__sub_0009DA80(ctx, base);
    if (by_radar && game::BombDefusal()) game::BombRadar(ctx, seen_by);
}

// a player's multiplayer names and radar, cdecl (player, slot, descriptor)
X86_EXTERN_FUNC(__imp__sub_000B54D0);
X86_FUNC(sub_000B54D0) {
    uint32_t controller = kernel::R32(ctx.esp + 4);
    uint32_t slot = kernel::R32(ctx.esp + 8);
    uint32_t descriptor = slot ? kernel::R32(slot) : 0;
    uint32_t added = slot ? kernel::R32(slot + kSlotAdded) : 0;
    uint32_t count = descriptor ? kernel::G<uint16_t>(descriptor + kDescriptorAdded) : 0;
    if (added) {
        std::lock_guard<std::mutex> lock(g_lock);
        for (uint32_t i = 0; i < count; i++) g_markers.erase(kernel::R32(added + i * 4));
    }
    g_names_view = controller ? kernel::G<int8_t>(controller + kControllerPlayer) : 0;
    SizeRadar(slot, uint32_t(g_names_view) < kPlayerViews ? kernel::R32(kViews + uint32_t(g_names_view) * 4) : 0);
    // each profile has its own setting, 0 for no radar; the match's stands in for it
    constexpr uint32_t kOwnRadar = match_slots::kRadars, kProfileSize = match_slots::kSize;
    uint32_t setting = kOwnRadar + uint32_t(g_names_view) * kProfileSize;
    uint32_t own = kernel::R32(setting);
    kernel::W32(setting, game::MatchRadar() != game::RadarMode::Off);
    g_names.clear();
    // one who watches the others has the radar and the names as the one watched sees them
    const bool watching = game::SpectateCamera(uint32_t(g_names_view), true);
    __imp__sub_000B54D0(ctx, base);
    NamesOverHeads(ctx);
    const float turn = WorldTurn(uint32_t(g_names_view));
    if (watching) game::SpectateCamera(uint32_t(g_names_view), false);
    kernel::W32(setting, own);
    // the colours as the one watched has them
    const int watched = watching ? game::SpectatedSlot(uint32_t(g_names_view)) : -1;
    const int seen_by = watched >= 0 ? watched : g_names_view;
    game::ColourNames(uint32_t(seen_by), added, count);
    MarkRadar(ctx, slot, added, count, uint32_t(g_names_view), uint32_t(seen_by), turn);
}

void game::CenterItem(uint32_t item) {
    std::lock_guard<std::mutex> lock(g_lock);
    g_anchors[item] = kCenter;
}

// edi: its player's slot, as the arrays' offset
void NameOnWorld(X86Context& ctx, uint8_t*) {
    g_names.push_back({ctx.ecx, kernel::R32(match_slots::kObjects + ctx.edi), kernel::G<float>(ctx.esp + kNameHalfWidth)});
}

void TargetOnWorld(X86Context& ctx, uint8_t*) {
    CenterOnWorld(ctx.esi, kernel::G<float>(ctx.esp + kTargetWidth) / 2);
}

// a film starts, cdecl (film, loops, volume)
X86_EXTERN_FUNC(__imp__sub_000DCCD0);
X86_FUNC(sub_000DCCD0) {
    uint32_t film = kernel::R32(ctx.esp + 4);
    bool loops = kernel::G<uint8_t>(ctx.esp + kFilmLoops) != 0;
    if (film != kReplayFilm) g_film_43 = loops || film == kEaFilm || film == kMgmFilm || film == kEndFilm;
    __imp__sub_000DCCD0(ctx, base);
}

// the film player's frame
X86_EXTERN_FUNC(__imp__sub_000E8CF0);
X86_FUNC(sub_000E8CF0) {
    using Clock = std::chrono::steady_clock;
    static Clock::time_point decoded;
    // the skip lasts that frame's time only, so a capped frame rate still shows every picture
    uint8_t& skip = kernel::G<uint8_t>(kFilmSkipDecode);
    if (skip && Clock::now() - decoded >= kConsoleFrame) skip = 0;
    g_film = true;
    __imp__sub_000E8CF0(ctx, base);
    g_film = false;
    if (skip) decoded = Clock::now();
}

X86_EXTERN_FUNC(__imp__sub_000B6AA0);
X86_FUNC(sub_000B6AA0) {
    uint32_t player = kernel::R32(ctx.esp + 4);
    uint32_t from = kernel::R32(ctx.esp + 8);
    game::OfferHealthBar();
    // the slots kept from the HUD this one replaces are freed with it: the next level's panels, placed while it is built
    // (0xB2750), looked in them and crashed (Sub Pen, then Phoenix Base)
    if (uint32_t index = uint32_t(kernel::G<int8_t>(player + kControllerPlayer)); index < kPlayerViews) g_score_slots[index] = g_notice_slots[index] = 0;
    __imp__sub_000B6AA0(ctx, base);
    uint8_t kind = from ? kernel::G<uint8_t>(from + kFromKind) : 0;
    uint32_t hud = kind == 0x02 || kind == 0x11 ? 0 : kernel::R32(player + kPlayerHud);
    if (!hud) return;
    game::PlaceHealthBar(hud);
    if (uint32_t index = uint32_t(kernel::G<int8_t>(player + kControllerPlayer)); index < kPlayerViews) game::ForgetRadarHeights(index);
    // the panels draw on the whole frame: the right side of a view on its left half is the frame's middle
    constexpr uint32_t kMultiplayer = 0x260018;
    uint32_t index = uint32_t(kernel::G<int8_t>(player + kControllerPlayer));
    uint32_t view = kernel::R32(kMultiplayer) && index < kPlayerViews ? kernel::R32(kViews + index * 4) : 0;
    float view_right = view ? kernel::G<float>(view + kViewRight) / kFrameWidth : kRight;
    float view_left = view ? kernel::G<float>(view + kViewLeft) / kFrameWidth : kLeft;
    std::lock_guard<std::mutex> lock(g_lock);
    for (uint32_t s = 0; s < kSlotCount; s++) {
        uint32_t slot = hud + kHudSlots + s * kSlotSize;
        uint32_t descriptor = kernel::R32(slot);
        for (const Panel& panel : kPanels) {
            if (panel.descriptor != descriptor) continue;
            uint32_t items = kernel::R32(slot + kSlotItems);
            uint32_t count = kernel::G<uint16_t>(slot + kSlotItemCount);
            count += kernel::G<uint16_t>(descriptor + kDescriptorExtra);
            for (uint32_t i = 0; i < count; i++) {
                uint32_t item = kernel::R32(items + i * 4);
                if (!item) continue;
                bool icon = descriptor == kHealthRing && i == kActionIcon;
                g_anchors[item] = icon || panel.anchor == kRight ? view_right : panel.anchor;
                if (descriptor == kRadarPanel) g_radar_left[item] = view_left;
            }
        }
    }
}

// a new 2D item, eax
X86_EXTERN_FUNC(__imp__sub_000CEC90);
X86_FUNC(sub_000CEC90) {
    __imp__sub_000CEC90(ctx, base);
    std::lock_guard<std::mutex> lock(g_lock);
    g_anchors.erase(ctx.eax);
    g_markers.erase(ctx.eax);
    g_radar_left.erase(ctx.eax);
    g_mirrored.erase(ctx.eax);
    g_radars.erase(ctx.eax);
    g_quieted.erase(ctx.eax);
    game::ForgetSharp(ctx.eax);
}

// The mark on the nearest grapple point in sight, which the game's ammo panel puts up with the grapple in hand (0xB2610) and
// which has no place in the panel of a match: the same rules here. Only within the grapple's reach, in both. With another
// weapon in hand nothing is marked, but one straight ahead is known all the same (GrapplePointAhead).
static std::array<bool, 4> g_point_ahead{};
bool game::GrapplePointAhead(uint32_t index) { return index < g_point_ahead.size() && g_point_ahead[index]; }

static void MarkGrapplePoint(X86Context& ctx, uint32_t index, uint32_t view) {
    constexpr uint32_t kMultiplayer = 0x260018, kObjects = 0x1F6654, kHands = 0xB8, kInHand = 0x52, kKind = 0xDB, kData = 0xBC;
    constexpr uint32_t kFirstThing = 0x1DF34C, kNext = 0x14, kUsed = 0xD8, kPlace = 0x24;
    constexpr uint32_t kProject = 0xDB230;
    constexpr uint32_t kInReach = 0xFF00FF00;
    constexpr uint8_t kGrapple = 0x50, kGrappleToo = 0x51, kPoint = 0x51, kAlive = 3;
    constexpr uint32_t kSlots = 0x15C, kSlotSize = 12, kSlotHas = 2;
    if (index >= 4) return;
    g_point_ahead[index] = false;
    if (!view || !kernel::R32(kMultiplayer)) return;
    uint32_t player = kernel::R32(kObjects + index * 4);
    if (!player || kernel::G<uint8_t>(player + kKind) != kAlive) return;
    uint32_t hands = kernel::R32(player + kHands), controller = kernel::R32(player + kData);
    uint8_t held = hands ? kernel::G<uint8_t>(hands + kInHand) : 0;
    if (!controller) return;
    const bool in_hand = held == kGrapple || held == kGrappleToo;
    if (!in_hand && !kernel::G<uint8_t>(controller + kSlots + kGrapple * kSlotSize + kSlotHas) &&
        !kernel::G<uint8_t>(controller + kSlots + kGrappleToo * kSlotSize + kSlotHas))
        return;
    static const uint32_t out = mem::AllocSystem(16);
    const X86Context before = ctx;
    const float reach = game::GrappleReach();
    float nearest = reach, x = 0, y = 0;
    for (uint32_t thing = kernel::R32(kFirstThing); thing; thing = kernel::R32(thing + kNext)) {
        if (!kernel::G<uint8_t>(thing + kUsed) || kernel::G<uint8_t>(thing + kKind) != kPoint) continue;
        float d[3];
        for (uint32_t i = 0; i < 3; i++) d[i] = kernel::G<float>(thing + kPlace + i * 4) - kernel::G<float>(player + kPlace + i * 4);
        float far = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (far >= nearest || !game::SeesGrapplePoint(ctx, thing, view, player)) continue;
        if (int16_t(kernel::CallGuest(ctx, kProject, {thing + kPlace, out, index})) <= 0) continue;
        nearest = far, x = kernel::G<float>(out), y = kernel::G<float>(out + 4);
    }
    const float wide = kernel::G<float>(view + kViewRight) - kernel::G<float>(view + kViewLeft);
    const float high = std::fabs(kernel::G<float>(view + kViewBottom) - kernel::G<float>(view + kViewTop));
    constexpr float kAheadX = 0.2f, kAheadY = 0.3f;  // of the view, from its middle
    g_point_ahead[index] = nearest < reach && std::fabs(x - wide / 2) < wide * kAheadX && std::fabs(y - high / 2) < high * kAheadY;
    uint32_t like = in_hand && nearest < reach ? game::hud::AnyTexture() : 0;
    if (like) {  // a match has no places to swing from, one may anywhere
        game::PaintGrapplePoint(ctx, like, kernel::G<float>(view + kViewLeft) + x,
                                kernel::G<float>(view + kViewBottom) - y, kInReach);
    }
    ctx = before;
}

// what goes over a player's view or over the HUD once a layer's own items are drawn
static void EndLayer(X86Context& ctx, uint32_t index, uint32_t view, uint32_t items, uint32_t first, uint32_t end) {
    game::DrawUnderwater(ctx, index);
    game::MarkBreathBar(index);
    game::DrawDamageMarker(ctx, index);
    MarkGrapplePoint(ctx, index, view);
    if (index != kHudView) return;
    for (const game::WheelRim& rim : game::WheelRims()) {
        bool here = false;
        for (uint32_t i = first; i < end && !here; i++) here = std::ranges::find(rim.pieces, kernel::R32(items + i * 4)) != rim.pieces.end();
        if (!here) continue;
        float x = rim.x;
        if (game::Wide()) x = Placed(x, AnchorOf(rim.item), kernel::G<float>(view + kViewLeft), kernel::G<float>(view + kViewRight));
        game::DrawWheelRim(ctx, rim.item, x, rim.y, rim.radius, rim.colour);
    }
    for (uint32_t player = 0; player < 4; player++) {
        uint32_t text = game::MatchAmmoText(player), i = first;
        if (!text) continue;
        while (i < end && kernel::R32(items + i * 4) != text) i++;
        if (i >= end) continue;
        float x = kernel::G<int16_t>(text + kItemX);
        if (game::Wide()) x = Placed(x, AnchorOf(text), kernel::G<float>(view + kViewLeft), kernel::G<float>(view + kViewRight));
        game::DrawMatchAmmo(ctx, player, x);
    }
    if (uint32_t clock = game::MatchClockItem()) {
        uint32_t i = first;
        while (i < end && kernel::R32(items + i * 4) != clock) i++;
        if (i >= end) return;
        float x = kernel::G<int16_t>(clock + kItemX);
        if (game::Wide()) x = Placed(x, AnchorOf(clock), kernel::G<float>(view + kViewLeft), kernel::G<float>(view + kViewRight));
        game::DrawMatchClock(ctx, view, x);
    }
}

X86_EXTERN_FUNC(__imp__sub_000D9410);
X86_FUNC(sub_000D9410) {
    game::DrawVisor();
    game::EndScene();  // TAA resolves the scene before a 2D layer goes over it
    uint32_t args[kLayerArgs];
    for (uint32_t i = 0; i < kLayerArgs; i++) args[i] = kernel::R32(ctx.esp + 4 + i * 4);
    uint32_t index = 0;
    while (index < kViewCount && kernel::R32(kViews + index * 4) != args[kArgView]) index++;
    if (game::PhotoActive() || (game::OverviewOn() && index != kMenuView && index != kLoadingView) || (index == kHudView && game::g_hud_hidden)) {
        kernel::Return(ctx, 0, 0);
        return;
    }
    bool narrowed = index < kPlayerViews || index == kHudView || index == kMenuView || index == kLoadingView;
    uint32_t first = args[kArgFirst];
    uint32_t end = args[kArgEnd];
    auto sharp = [&](uint32_t i) { return game::SharpItem(kernel::R32(args[kArgItems] + i * 4)); };
    bool runs = game::Wide();
    for (uint32_t i = first; i < end && !runs; i++) runs = sharp(i) != game::Sharp::No;
    if (!narrowed || !runs || first >= end) {
        __imp__sub_000D9410(ctx, base);
        return EndLayer(ctx, index, args[kArgView], args[kArgItems], first, end);
    }
    // runs of items with one anchor: each call flushes its sprites before it returns
    uint32_t ret = kernel::R32(ctx.esp);
    g_view = args[kArgView];
    for (uint32_t i = first; i < end;) {
        uint32_t item = kernel::R32(args[kArgItems] + i * 4);
        float anchor = AnchorOf(item);
        bool marker = IsMarker(item);
        uint32_t next = i + 1;
        g_sharp = sharp(i);
        g_sharp_item = item;
        g_sharp_drawn = false;
        while (anchor != kAuto && next < end && g_sharp == game::Sharp::No && sharp(next) == game::Sharp::No) {
            uint32_t other = kernel::R32(args[kArgItems] + next * 4);
            if (AnchorOf(other) != anchor || IsMarker(other) != marker) break;
            next++;
        }
        if (i != first) {
            ctx.esp -= 4;  // the previous call's ret took the return address
            kernel::W32(ctx.esp, ret);
        }
        args[kArgFirst] = i;
        args[kArgEnd] = next;
        for (uint32_t a = 0; a < kLayerArgs; a++) kernel::W32(ctx.esp + 4 + a * 4, args[a]);
        g_anchor = anchor;
        g_marker = marker;
        __imp__sub_000D9410(ctx, base);
        if (g_sharp_drawn) {
            game::EndSharp();
        } else if (g_sharp != game::Sharp::No) {
            g_placed = true;  // placed already
            game::AfterSharp(ctx);
            g_placed = false;
        }
        i = next;
    }
    g_view = 0;
    g_marker = false;
    g_sharp = game::Sharp::No;
    EndLayer(ctx, index, args[kArgView], args[kArgItems], first, end);
}

// the score's text and the notice's, drawn in runs of their own as their panels' anchor is auto
static void MeasureScore(uint32_t item, uint32_t records, int32_t count) {
    std::lock_guard<std::mutex> lock(g_lock);
    auto known = g_mirrored.find(item);
    if (known == g_mirrored.end() || !kernel::R32(item + 0x18) || count <= 0) return;
    float lo = 1e9f, hi = -1e9f;
    for (int32_t i = 0; i < count; i++) {
        float x = kernel::G<float>(records + i * kRecordSize + kRecordX);
        lo = std::min(lo, x);
        hi = std::max(hi, x + kernel::G<float>(records + i * kRecordSize + kRecordW));
    }
    if (hi > lo) known->second.width = hi - lo;
}

// an auto item takes its side from the first sprites it flushes; the sprites' animated textures read their own clock
X86_EXTERN_FUNC(__imp__sub_000DE3D0);
X86_FUNC(sub_000DE3D0) {
    game::TextureClock clock;
    if (g_view && g_anchor == kAuto) g_anchor = AnchorAt(kernel::R32(ctx.esp + 4), kernel::G<int16_t>(ctx.esp + 8));
    if (g_view && g_sharp_item) MeasureScore(g_sharp_item, kernel::R32(ctx.esp + 4), kernel::G<int16_t>(ctx.esp + 8));
    __imp__sub_000DE3D0(ctx, base);
}

// the placed sprite, when it is of a sharp item: true once that is drawn in its place, with the return done
static bool DrawnSharp(X86Context& ctx) {
    if (g_sharp == game::Sharp::No) return false;
    float& x = kernel::G<float>(ctx.esp + kSpriteX);
    float& y = kernel::G<float>(ctx.esp + kSpriteY);
    float& w = kernel::G<float>(ctx.esp + kSpriteW);
    float& h = kernel::G<float>(ctx.esp + kSpriteH);
    uint32_t& colour = kernel::G<uint32_t>(ctx.esp + kSpriteColour);
    game::SharpSprite sprite{g_sharp_item, x, y, w, h, colour};
    g_placed = true;
    if (!g_sharp_drawn) g_sharp_drawn = game::DrawSharp(ctx, g_sharp, sprite);
    g_placed = false;
    if (g_sharp_drawn) {
        kernel::Return(ctx, ctx.eax, 0);
        return true;
    }
    x = sprite.x, y = sprite.y, w = sprite.w, h = sprite.h, colour = sprite.colour;
    return false;
}

X86_EXTERN_FUNC(__imp__sub_000E6790);
X86_FUNC(sub_000E6790) {
    if (g_placed) return __imp__sub_000E6790(ctx, base);
    if (kernel::R32(ctx.esp) == kDotDrawn)
        game::PlaceLoadingDot(kernel::G<float>(ctx.esp + kSpriteX), kernel::G<float>(ctx.esp + kSpriteY), kernel::G<float>(ctx.esp + kSpriteW),
                              kernel::G<float>(ctx.esp + kSpriteH));
    if (g_film) PlaceFilm(ctx);
    // the menus and the loading screen stay 4:3, so their full screen picture does too
    if (!g_film && game::Wide() && Background(ctx)) {
        NarrowToMiddle(ctx);
        return __imp__sub_000E6790(ctx, base);
    }
    if (!g_film && !g_view && game::Wide() && kernel::G<uint8_t>(kLoading)) {
        Narrow(ctx);
        return __imp__sub_000E6790(ctx, base);
    }
    if (game::AnimateResults(ctx) || game::DrawDancer(ctx) || game::AnimateWonRewards(ctx) || game::DrawRewardCard(ctx)) return;
    if (!g_view) return __imp__sub_000E6790(ctx, base);
    float left = kernel::G<float>(g_view + kViewLeft);
    float right = kernel::G<float>(g_view + kViewRight);
    float middle = (left + right) / 2;
    float& x = kernel::G<float>(ctx.esp + kSpriteX);
    float& w = kernel::G<float>(ctx.esp + kSpriteW);
    float& u = kernel::G<float>(ctx.esp + kSpriteU);
    float& uw = kernel::G<float>(ctx.esp + kSpriteUw);
    if (g_marker) {
        PlaceBoth(x, w, g_anchor, left, right);
        if (DrawnSharp(ctx)) return;
        return __imp__sub_000E6790(ctx, base);
    }
    if (g_sharp == game::Sharp::Hidden && DrawnSharp(ctx)) return;
    bool at_left = x <= left + kSlack;
    bool at_right = x + w >= right - kSlack;
    // the menus stay 4:3, so a picture at one side of the frame narrows with the rest
    if (at_left != at_right && g_view == kernel::R32(kViews + kMenuView * 4)) {
        PlaceBoth(x, w, kCenter, left, right);
        return __imp__sub_000E6790(ctx, base);
    }
    // a picture from one side past the middle (a band whose ring frames another picture): split there, so the
    // far part narrows with what is drawn over it and the rest still reaches the side
    if (at_left != at_right && x < middle && x + w > middle) {
        uint32_t ret = kernel::R32(ctx.esp);
        float end = x + w;
        float u_end = u + uw;
        float u_middle = u + uw * (middle - x) / w;
        w = middle - x;
        uw = u_middle - u;
        Place(x, w, kCenter, left, right);
        __imp__sub_000E6790(ctx, base);
        ctx.esp -= 4;  // its ret took the return address
        kernel::W32(ctx.esp, ret);
        x = middle;
        w = end - middle;
        u = u_middle;
        uw = u_end - u_middle;
        Place(x, w, kCenter, left, right);
        return __imp__sub_000E6790(ctx, base);
    }
    Place(x, w, g_anchor == kAuto ? kCenter : g_anchor, left, right);
    if (DrawnSharp(ctx)) return;
    __imp__sub_000E6790(ctx, base);
}
