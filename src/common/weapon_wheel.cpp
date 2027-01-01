#include "common/weapon_wheel.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <initializer_list>
#include <string>
#include <vector>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <utility>

#include <imgui.h>

#include "common/resources.h"
#include "common/ui_atlas.h"
#include "common/wheel_icons.h"
#include "common/bomb_icons.h"
#include "common/knife_icon.h"  // ours: drawn from the knife's model, whichever icons the others have
#include "common/remote_icon.h"  // ours too: the Phoenix Ronin's remote

// Each ring has a fixed number of slots, the items filling them clockwise from the top and the rest drawn empty, so
// the wheel keeps its shape however much the player carries; a ring with more items than slots grows to fit.
namespace wheel {
namespace {

constexpr float kPi = 3.14159265f;
constexpr float kTwoPi = 2.0f * kPi;
constexpr int kWeaponSlots = 8;
constexpr int kGadgetSlots = 6;
// the pointer, in mouse counts from the middle: it stops at the outer edge, and the rings split it by distance
constexpr float kReach = 260.0f;
constexpr float kDeadZone = 0.31f;  // of the reach: nothing pointed at, the hub
constexpr float kInnerEdge = 0.63f;  // inside it the gadgets, outside the weapons, where the rings meet
constexpr double kShownSeconds = 0.15;  // the wheel is drawn while the game updated it this recently
// the wheel's size, in the display's height
constexpr float kHole = 0.105f;
constexpr float kInnerIn = 0.112f;
constexpr float kInnerOut = 0.205f;
constexpr float kOuterIn = 0.214f;
constexpr float kOuterOut = 0.335f;
constexpr float kRim = 0.345f;
constexpr float kGap = 0.004f;  // between slots, as a width
constexpr int kArcSteps = 96;   // a full circle's quads

struct Slot {
    bool gadget = false;
    int slot = -1;  // -1 for none
};

struct State {
    bool open = false;
    std::vector<Item> items;
    View view;
    bool gadgets = true;  // the gadget ring is there, else the hub fills its place
    float x = 0.0f;  // the pointer, counts right and down
    float y = 0.0f;
    Slot hovered;
    int pick = -1;
    std::chrono::steady_clock::time_point updated{};
};
std::mutex g_lock;
State g_state;

// the ring's items in order, as indices in items
std::vector<int> Ring(const std::vector<Item>& items, bool gadget) {
    std::vector<int> ring;
    for (int i = 0; i < int(items.size()); i++) {
        if (items[i].gadget == gadget) ring.push_back(i);
    }
    return ring;
}

int Slots(const std::vector<Item>& items, bool gadget) {
    return std::max(gadget ? kGadgetSlots : kWeaponSlots, int(Ring(items, gadget).size()));
}

// more than its slots
bool Crowded(const std::vector<Item>& items, bool gadget) {
    return int(Ring(items, gadget).size()) > (gadget ? kGadgetSlots : kWeaponSlots);
}

// the item in a slot, -1 for an empty one
int ItemAt(const std::vector<Item>& items, Slot s) {
    if (s.slot < 0) return -1;
    std::vector<int> ring = Ring(items, s.gadget);
    return s.slot < int(ring.size()) ? ring[size_t(s.slot)] : -1;
}

// clockwise from the top
float Angle(float x, float y) {
    float a = std::atan2(x, -y);
    return a < 0.0f ? a + kTwoPi : a;
}

Slot Hovered(const State& s) {
    float distance = std::hypot(s.x, s.y) / kReach;
    if (distance < kDeadZone) return {};
    bool gadget = s.gadgets && distance < kInnerEdge;
    int slots = Slots(s.items, gadget);
    float slice = kTwoPi / float(slots);
    return {gadget, int(std::floor((Angle(s.x, s.y) + slice / 2.0f) / slice)) % slots};
}

}  // namespace

void Update(bool held, std::vector<Item> items, bool gadgets, float dx, float dy, const View& view) {
    std::lock_guard lock(g_lock);
    State& s = g_state;
    if (held && !s.open) {
        s.x = 0.0f;
        s.y = 0.0f;
    }
    if (!held) {
        // let go of in a menu or as the level ended: nothing is picked, in this level or the next
        constexpr std::chrono::milliseconds kStale(400);
        bool now = std::chrono::steady_clock::now() - s.updated < kStale;
        int item = s.open && now ? ItemAt(s.items, s.hovered) : -1;
        if (item >= 0 && s.items[size_t(item)].usable) s.pick = s.items[size_t(item)].record;
        s.open = false;
        s.hovered = {};
        return;
    }
    s.open = true;
    s.items = std::move(items);
    s.gadgets = gadgets;
    s.view = view;
    s.x += dx;
    s.y += dy;
    float distance = std::hypot(s.x, s.y);
    if (distance > kReach) {
        s.x *= kReach / distance;
        s.y *= kReach / distance;
    }
    s.hovered = Hovered(s);
    s.updated = std::chrono::steady_clock::now();
}

bool IsOpen() {
    std::lock_guard lock(g_lock);
    return g_state.open;
}

int TakePick() {
    std::lock_guard lock(g_lock);
    return std::exchange(g_state.pick, -1);
}

namespace {

float g_letters = 1.0f;  // the text's size in the view drawn, smaller in split screen
float LetterSize() { return ImGui::GetFontSize() * g_letters; }

ImVec2 At(ImVec2 c, float r, float a) { return {c.x + r * std::sin(a), c.y - r * std::cos(a)}; }

// an annular sector as quads, which are convex as the fill wants; gap is a width in pixels taken off each side, so
// the space between slots is as wide at the rim as at the hub
void Sector(ImDrawList* dl, ImVec2 c, float r0, float r1, float a0, float a1, float gap, ImU32 colour) {
    float g0 = gap / 2.0f / r0;
    float g1 = gap / 2.0f / r1;
    int steps = std::max(2, int(std::ceil((a1 - a0) / kTwoPi * kArcSteps)));
    for (int i = 0; i < steps; i++) {
        float t0 = float(i) / float(steps);
        float t1 = float(i + 1) / float(steps);
        float in0 = (a0 + g0) + (a1 - a0 - 2.0f * g0) * t0;
        float in1 = (a0 + g0) + (a1 - a0 - 2.0f * g0) * t1;
        float out0 = (a0 + g1) + (a1 - a0 - 2.0f * g1) * t0;
        float out1 = (a0 + g1) + (a1 - a0 - 2.0f * g1) * t1;
        dl->AddQuadFilled(At(c, r0, in0), At(c, r1, out0), At(c, r1, out1), At(c, r0, in1), colour);
    }
}

// a thin line along a slot's outer edge, inside it
void OuterEdge(ImDrawList* dl, ImVec2 c, float r1, float a0, float a1, float gap, float width, ImU32 colour) {
    float r = r1 - width / 2.0f;
    float g = gap / 2.0f / r1;
    int steps = std::max(2, int(std::ceil((a1 - a0) / kTwoPi * kArcSteps)));
    for (int i = 0; i <= steps; i++) {
        float a = (a0 + g) + (a1 - a0 - 2.0f * g) * float(i) / float(steps);
        dl->PathLineTo(At(c, r, a));
    }
    dl->PathStroke(colour, 0, width);
}

void CentredText(ImDrawList* dl, ImVec2 at, ImU32 colour, const std::string& text, float scale = 1.0f) {
    ImFont* font = ImGui::GetFont();
    float size = LetterSize() * scale;
    ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str());
    dl->AddText(font, size, {at.x - extent.x / 2.0f, at.y - extent.y / 2.0f}, colour, text.c_str());
}

float TextWidth(const std::string& text, float scale) {
    return ImGui::GetFont()->CalcTextSizeA(LetterSize() * scale, FLT_MAX, 0.0f, text.c_str()).x;
}

// the text cut to a width, ending in dots
std::string Cut(const std::string& text, float width, float scale) {
    if (TextWidth(text, scale) <= width) return text;
    std::string cut = text;
    while (cut.size() > 1) {
        cut.pop_back();
        while (!cut.empty() && cut.back() == ' ') cut.pop_back();
        if (TextWidth(cut + "..", scale) <= width) return cut + "..";
    }
    return cut;
}

struct Label {
    std::vector<std::string> lines;
    float scale = 1.0f;
};

// the text parted at the space or behind the hyphen nearest its middle, the second part empty without either
std::pair<std::string, std::string> Halves(const std::string& text) {
    size_t best = std::string::npos;
    const auto off = [&](size_t i) { return std::abs(int(i) - int(text.size() / 2)); };
    for (size_t i = text.find_first_of(" -"); i != std::string::npos; i = text.find_first_of(" -", i + 1))
        if (i > 0 && i + 1 < text.size() && (best == std::string::npos || off(i) < off(best))) best = i;
    if (best == std::string::npos) return {text, {}};
    return {text.substr(0, best + (text[best] == '-')), text.substr(best + 1)};
}

// A name inside a width: on two lines at the space nearest the middle where one is too long, then smaller down to
// kMinScale, then cut
constexpr float kMinScale = 0.62f;
Label FitName(const std::string& name, float width, float scale) {
    if (TextWidth(name, scale) <= width) return {{name}, scale};
    const auto [first, second] = Halves(name);
    if (!second.empty()) {
        for (float s = scale; s >= kMinScale - 0.001f; s -= 0.04f) {
            if (TextWidth(first, s) <= width && TextWidth(second, s) <= width) return {{first, second}, s};
        }
        return {{Cut(first, width, kMinScale), Cut(second, width, kMinScale)}, kMinScale};
    }
    for (float s = scale; s >= kMinScale - 0.001f; s -= 0.04f) {
        if (TextWidth(name, s) <= width) return {{name}, s};
    }
    return {{Cut(name, width, kMinScale)}, kMinScale};
}
const ImU32 kBack = IM_COL32(16, 14, 12, 150);
const ImU32 kEmpty = IM_COL32(26, 22, 18, 170);
const ImU32 kFilled = IM_COL32(48, 39, 30, 205);
const ImU32 kCurrent = IM_COL32(84, 66, 46, 220);  // the one in hand: lighter than the rest, darker than hovered
const ImU32 kHover = IM_COL32(178, 128, 60, 230);
const ImU32 kEdge = IM_COL32(120, 104, 86, 90);
const ImU32 kHub = IM_COL32(20, 17, 14, 225);
const ImU32 kText = IM_COL32(236, 228, 214, 255);
const ImU32 kSoft = IM_COL32(200, 190, 175, 220);
const ImU32 kDim = IM_COL32(130, 122, 110, 200);
const ImU32 kRimStroke = IM_COL32(244, 198, 112, 255);
const ImU32 kMark = IM_COL32(236, 172, 96, 255);

// Icons: game-icons.net masks (src/common/wheel_icons.h), or ones drawn from the game's models on the player's PC
// (resources\wheel_icons.bin, tools/wheel_icons/game), in the font atlas, so they draw as the text does. The kind comes from the item's name, as the game's text has it.
constexpr int kKnifeIcon = wheel_icons::kCount;  // after theirs
constexpr int kRemoteIcon = kKnifeIcon + 1;
constexpr int kPairIcon = kRemoteIcon + 1;       // two Glocks, made of the one
constexpr int kBombIcon = kPairIcon + 1;         // Bomb Defusal's, as bomb_icons has them
constexpr int kLastIcon = kBombIcon + bomb_icons::kCount - 1;
constexpr int kRoninRemote = 0x53;  // the Phoenix Ronin's second record, its remote; the first (0x52) is the case
std::array<int, kLastIcon + 1> g_rects{};
bool g_icons = false;

bool Has(const std::string& lower, std::initializer_list<const char*> words) {
    for (const char* w : words) {
        if (lower.find(w) != std::string::npos) return true;
    }
    return false;
}

int IconFor(const Item& item) {
    using namespace wheel_icons;
    std::string n = item.name;
    for (char& ch : n) ch = char(std::tolower(uint8_t(ch)));
    // every language's spelling, as the game's text tables have it (English, French, German, Italian, Spanish,
    // Dutch, Swedish); the order matters where one word is in two names
    if (item.gadget) {
        if (Has(n, {"ronin"})) return item.record == kRoninRemote ? kRemoteIcon : kSuitcase;  // past the weapons' records
        if (Has(n, {"camera", "kamera", "appareil photo", "cámara"})) return kCamera;
        if (Has(n, {"laser", "láser", "watch"})) return kWatch;
        if (Has(n, {"stun", "tazer", "taser", "schock", "stordit", "aturdidor", "detonador", "schoks"})) return kCarKey;
        if (Has(n, {"grapple", "grappling", "grappin", "nterhake", "rampino", "gancho", "garfio", "grijphaak"}))
            return kGrapple;
        if (Has(n, {"decrypt", "card", "codeur", "dechiffr", "decript", "descodific", "decod", "dekrypt"})) return kCard;
        if (Has(n, {"lighter"})) return kLighter;
        if (Has(n, {"phone", "pda"})) return kPhone;
        if (Has(n, {"dart", "pen", "stylo", "stift", "bolígrafo"})) return kPen;
        if (Has(n, {"shaver", "rasoi", "rasierer", "maquinilla", "scheerapparaat", "verblinding", "rakapparat"}))
            return kShaver;
        if (Has(n, {"worm", "virus", "wurm"})) return kWorm;
        if (Has(n, {"spec", "glasses", "vision", "goggle", "lunettes", "brille", "occhiali", "gafas", "bril", "glasö"}))
            return kSpecs;
        if (Has(n, {"key"})) return kKey;
        return kGear;
    }
    // a weapon's firing modes are records of their own: the pistols' second has the silencer on, the M9K's first
    // does. The SG5 is two weapons of one name, the second with a sight.
    const bool silenced = item.silenced;
    constexpr int kPcGuns[] = {kP90, kMp9Silenced, kMinigun};
    if (item.pc_gun >= 0 && item.pc_gun < int(std::size(kPcGuns))) return kPcGuns[item.pc_gun];
    if (item.knife) return kKnifeIcon;
    if (item.scoped) return kRifle;
    if (Has(n, {"melee", "unarmed", "fist", "corps à corps", "nahkampf", "corpo a corpo", "cuerpo a cuerpo", "närstrid"})) return kMelee;
    if (Has(n, {"golden gun", "d'or", "goldener colt", "d'oro", "de oro", "gyllene"})) return kGoldenGun;
    if (Has(n, {"hat", "oddjob", "chapeau"})) return kHat;
    if (Has(n, {"q-pen", "penna", "stylo", "q-stift", "bolígrafo"})) return kPen;  // the Q-Pen is among the weapons' records
    if (Has(n, {"ronin"})) return kSuitcase;
    if (Has(n, {"samurai"})) return kSamurai;
    if (Has(n, {"repeater", "crossbow", "armbrust", "kruisboog"})) return kCrossbow;
    if (Has(n, {"aims", "xm-29"})) return kAims;
    if (Has(n, {"korsakov", "k5", "flare"})) return kDart;
    if (Has(n, {"mgl", "grenade launcher"})) return kMgl;
    if (Has(n, {"torpedo", "torpill", "silur", "torped", "bazooka"})) return kTorpedo;
    if (Has(n, {"tripbomb", "laser", "láser", "trampa", "kontakt bombe"})) return kTripbomb;
    if (Has(n, {"satchel", "charge", "sac à dos", "rucksack", "cartera", "zware", "buntladd"})) return kExplosive;
    if (Has(n, {"mine", "mina", "mijn"})) return kMine;
    if (Has(n, {"flash", "stun", "smoke", "étourd", "betäub", "stordent", "detonadora", "flits", "chock", "fumig",
                "rauch", "fumogen", "humo", "rook", "rök"}))
        return kFlash;
    if (Has(n, {"grenade", "granat", "granad", "granaa", "splitter"})) return kGrenade;
    if (Has(n, {"bomb", "c4"})) return kExplosive;
    if (Has(n, {"covert", "furtif", "verdeckt", "mimetico", "camuflado", "covertura", "sneeuw"})) return kCovertSniper;
    if (Has(n, {"sniper", "scope", "scharfsch", "präzision", "fucile di prec", "francotirador"})) return kSniper;
    if (Has(n, {"launcher", "rocket", "at-420", "sentinel", "at-600", "scorpion", "missile"})) return kLauncher;
    if (Has(n, {"shotgun", "frinesi", "auto 12", "automatik 12", "spas"})) return kShotgun;
    if (Has(n, {"commando", "sg5", "sg 552", "bullpup"})) return kBullpup;
    if (Has(n, {"storm", "sturm", "m32", "ruger", "uzi", "mac"})) return kUzi;  // Ruger MP9: the Storm M32 by its PC name
    if (Has(n, {"m9k", "smg", "mp5"})) return silenced ? kSmgSilenced : kSmg;
    if (Has(n, {"famas"})) return kFamas;
    if (Has(n, {"rifle", "assault", "carbine"})) return kRifle;
    if (Has(n, {"p2k", "p99"})) return silenced ? kP99Silenced : kP99;
    if (Has(n, {"kowloon", "type 40", "k-40", "glock"})) return kGlock;
    if (Has(n, {"raptor", "magnum", "eagle", "mustang"})) return kMagnum;
    return silenced ? kPistolSilenced : kPistol;
}

// size is its height: a mask is wider than high, for the long guns
void DrawIcon(ImDrawList* dl, ImVec2 at, float size, int icon, ImU32 colour) {
    if (!g_icons) return;
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    const ImFontAtlasCustomRect* rect = atlas->GetCustomRectByIndex(g_rects[size_t(icon)]);
    if (!rect) return;
    ImVec2 uv0, uv1;
    atlas->CalcCustomRectUV(rect, &uv0, &uv1);
    // half a texel in: the atlas has the icons side by side, and the next one's edge showed as a line
    uv0.x += atlas->TexUvScale.x / 2, uv0.y += atlas->TexUvScale.y / 2;
    uv1.x -= atlas->TexUvScale.x / 2, uv1.y -= atlas->TexUvScale.y / 2;
    float half = size / 2.0f;
    float across = half * float(wheel_icons::kWidth) / float(wheel_icons::kHeight);
    dl->AddImage(atlas->TexID, {at.x - across, at.y - half}, {at.x + across, at.y + half}, uv0, uv1, colour);
}

// a die turned a little, its face the icon's colour with the pips dark
void Die(ImDrawList* dl, ImVec2 at, float side, float turn, std::initializer_list<ImVec2> pips, ImU32 colour) {
    const float c = std::cos(turn), s = std::sin(turn), half = side / 2, round = side * 0.2f, rim = side * 0.09f;
    auto place = [&](float x, float y) { return ImVec2{at.x + x * c - y * s, at.y + x * s + y * c}; };
    const ImU32 dark = IM_COL32(24, 13, 6, colour >> IM_COL32_A_SHIFT & 0xFF);
    auto face = [&](float by, ImU32 of) {
        const float in = half - round;
        const ImVec2 corners[] = {{in, in}, {-in, in}, {-in, -in}, {in, -in}};
        for (int i = 0; i < 4; i++) dl->PathArcTo(place(corners[i].x, corners[i].y), round + by, turn + float(i) * kTwoPi / 4, turn + float(i + 1) * kTwoPi / 4, 8);
        dl->PathFillConvex(of);
    };
    face(rim, dark);  // parts it from the one behind
    face(0, colour);
    for (const ImVec2& pip : pips) dl->AddCircleFilled(place(pip.x * side, pip.y * side), side * 0.095f, dark, 12);
}

void Dice(ImDrawList* dl, ImVec2 at, float size, ImU32 colour) {
    constexpr float kOff = 0.25f;
    Die(dl, {at.x + size * 0.36f, at.y - size * 0.12f}, size * 0.6f, 0.3f, {{-kOff, -kOff}, {0, 0}, {kOff, kOff}}, colour);
    Die(dl, {at.x - size * 0.24f, at.y + size * 0.08f}, size * 0.7f, -0.2f, {{-kOff, -kOff}, {kOff, -kOff}, {0, 0}, {-kOff, kOff}, {kOff, kOff}}, colour);
}

void DrawIcon(ImDrawList* dl, ImVec2 at, float size, const Item& item, ImU32 colour) {
    if (item.gadget && item.pc_gun >= 0) return DrawIcon(dl, at, size, wheel_icons::kGrappleGun, colour);
    if (item.bomb == bomb_icons::kKit) return DrawIcon(dl, at, size, wheel_icons::kCard, colour);  // the Decryptor
    if (item.bomb >= 0) return DrawIcon(dl, at, size, kBombIcon + item.bomb, colour);
    if (item.phone) return DrawIcon(dl, at, size, wheel_icons::kPhone, colour);
    if (item.random) return Dice(dl, at, size, colour);
    if (item.pc_gun >= 0 && item.name == "P90") size *= 1.35f;  // the P90, short as it is, looked smaller than all the others
    const float across = size * float(wheel_icons::kWidth) / float(wheel_icons::kHeight);
    if (item.pc_gun >= 0 && ui::DrawPicture(dl, GunIcon(item.pc_gun), at.x - across / 2, at.y - size / 2, across, size, colour)) return;
    if (!item.pair) return DrawIcon(dl, at, size, IconFor(item), colour);
    DrawIcon(dl, at, size, kPairIcon, colour);
}

// a slot's shape, for the text in it
struct Room {
    ImVec2 c;
    float r0, r1, mid, half;  // the angle of its middle, and from there to its sides
    float edge;               // kept free, in pixels

    // whether a line of text centred at a place is inside it whole
    bool Holds(ImVec2 at, float wide, float high) const {
        const float x = at.x - c.x, y = at.y - c.y, dx = wide / 2, dy = high / 2;
        for (float sx : {-dx, dx}) for (float sy : {-dy, dy}) {
            const float px = x + sx, py = y + sy, r = std::hypot(px, py);
            if (r > r1 - edge) return false;
            const float along = px * std::sin(mid) - py * std::cos(mid), across = px * std::cos(mid) + py * std::sin(mid);
            // how far inside the slot's sides, which run from the hub's middle
            if (along * std::sin(half) - std::abs(across) * std::cos(half) < edge) return false;
        }
        return std::hypot(std::max(std::abs(x) - dx, 0.0f), std::max(std::abs(y) - dy, 0.0f)) >= r0 + edge;
    }
};

// what an item's slot has under its icon
struct Texts {
    Label name;
    std::string ammo;
    float ammo_scale = 0;
    bool fits = false;
    ImVec2 moved{};  // the icon and the text, from the slot's middle
};

// Whether an icon is inside the slot whole. Its picture is twice as wide as high: a rifle is as wide but low, a pistol
// less wide, a grenade narrow and high.
bool HoldsIcon(const Room& room, ImVec2 at, float icon) {
    return room.Holds(at, icon * 2.0f, icon * 0.4f) && room.Holds(at, icon * 1.4f, icon * 0.7f) && room.Holds(at, icon * 0.7f, icon);
}

// how far an icon and its text may be moved in the slot, the shortest way first
std::vector<ImVec2> Moves(float most) {
    constexpr int kSteps = 5;
    std::vector<ImVec2> moves;
    for (int y = -kSteps; y <= kSteps; y++)
        for (int x = -kSteps; x <= kSteps; x++) moves.push_back({most * float(x) / kSteps, most * float(y) / kSteps});
    std::ranges::stable_sort(moves, {}, [](const ImVec2& m) { return m.x * m.x + m.y * m.y; });
    return moves;
}

// The icon with the text under it, in the slot's middle or a little beside it; the text as large as it is whole there: the
// name on one line, or two where that would be much smaller or push the icon out of the slot, the ammo without what is spare where both don't fit.
Texts FitTexts(const Room& room, ImVec2 middle, float icon, float space, const Item& item, bool with_name, float scale, float move, bool icon_too = false) {
    constexpr float kSmallest = 0.5f, kReadable = 0.7f, kOneLine = 0.85f, kStep = 0.04f, kAmmo = 0.78f, kLetters = 0.8f;  // a line's height without its leading
    std::vector<std::vector<std::string>> ways{{}};
    if (with_name) {
        const auto [first, second] = Halves(item.name);
        ways = {{item.name}};
        if (!second.empty()) ways.push_back({first, second});
    }
    const std::string loaded = item.ammo.substr(0, item.ammo.find(' '));
    const std::vector<ImVec2> moves = move > 0 ? Moves(move) : std::vector<ImVec2>{{}};
    Texts last;
    std::vector<std::pair<float, std::vector<std::string>>> tries;
    if (ways.size() > 1)
        for (float s = scale; s >= scale * kOneLine; s -= kStep) tries.push_back({s, ways[0]});
    for (float s = scale; s >= kSmallest; s -= kStep)
        for (const auto& lines : ways) tries.push_back({s, lines});
    for (const std::string& ammo : {item.ammo, loaded})
        for (const auto& [s, lines] : tries) {
            if (ammo.size() > loaded.size() && s < kReadable) continue;
            const float line = LetterSize() * s, ammo_line = ammo.empty() ? 0.0f : line * kAmmo;
            const float top = icon + space - (icon + space + line * float(lines.size()) + ammo_line) / 2;
            const float ammo_wide = ammo.empty() ? 0.0f : TextWidth(ammo, s * kAmmo);
            std::vector<float> wide;
            for (const std::string& l : lines) wide.push_back(TextWidth(l, s));
            for (const ImVec2& by : moves) {
                const float x = middle.x + by.x;
                float y = middle.y + by.y + top;
                bool fits = !icon_too || HoldsIcon(room, {x, y - space - icon / 2}, icon);
                for (float w : wide) {
                    fits = fits && room.Holds({x, y + line / 2}, w, line * kLetters);
                    y += line;
                }
                if (!ammo.empty()) fits = fits && room.Holds({x, y + ammo_line / 2}, ammo_wide, ammo_line * kLetters);
                last = {{lines, s}, ammo, s * kAmmo, fits, fits ? by : ImVec2{}};
                if (fits) return last;
            }
        }
    return last;
}

void DrawRing(ImDrawList* dl, ImVec2 c, float r0, float r1, const State& s, bool gadget, float h) {
    std::vector<int> ring = Ring(s.items, gadget);
    int slots = Slots(s.items, gadget);
    float slice = kTwoPi / float(slots);
    float gap = h * kGap;
    float thick = r1 - r0;
    // an icon with the text under it; the narrowest width of the slot, its inner chord, measures the icon
    const float width = std::min(thick * 1.45f, 2.0f * r0 * std::sin(slice / 2.0f) - gap * 3.0f) * (gadget ? 0.9f : 0.8f);
    const float scale = gadget ? 0.82f : 0.9f, space = thick * 0.06f;
    constexpr float kWide = float(wheel_icons::kWidth) / float(wheel_icons::kHeight);
    const float across = (r0 + r1) * std::sin(slice / 2.0f) - gap * 3.0f;
    const bool crowded = Crowded(s.items, gadget);
    const auto room = [&](int k) { return Room{c, r0, r1, slice * float(k), slice / 2.0f, gap * 1.2f}; };
    const auto middle = [&](int k) { return At(c, (r0 + r1) / 2.0f, slice * float(k)); };
    const float small_icon = std::min(thick * 0.4f, width * 0.55f);
    // a gadget always has its name; a crowded ring of weapons keeps its icons and ammo where a name can't be read whole,
    // and the hub has the pointed one's
    bool names = true;
    for (int k = 0; g_icons && !gadget && crowded && k < int(ring.size()); k++)
        names = names && FitTexts(room(k), middle(k), small_icon, space, s.items[size_t(ring[size_t(k)])], true, scale, 0).fits;
    const float icon = !names ? std::min(thick * 0.5f, across / kWide) : gadget && crowded ? std::min(thick * 0.36f, across * 0.5f) : small_icon;
    for (int k = 0; k < slots; k++) {
        float a0 = slice * float(k) - slice / 2.0f;
        float a1 = a0 + slice;
        bool hovered = s.hovered.slot == k && s.hovered.gadget == gadget;
        int index = k < int(ring.size()) ? ring[size_t(k)] : -1;
        bool current = index >= 0 && s.items[size_t(index)].current;
        Sector(dl, c, r0, r1, a0, a1, gap, hovered ? kHover : current ? kCurrent : index >= 0 ? kFilled : kEmpty);
        if (hovered) OuterEdge(dl, c, r1, a0, a1, gap, std::max(3.0f, h * 0.0036f), kRimStroke);
        if (index < 0) continue;
        const Item& item = s.items[size_t(index)];
        const ImU32 colour = item.usable ? kText : kDim;
        const float move = gadget || !crowded ? thick * 0.22f : 0;
        Texts text = FitTexts(room(k), middle(k), icon, space, item, names, scale, move, move > 0);
        if (!text.fits) text = FitTexts(room(k), middle(k), icon, space, item, names, scale, move);
        const ImVec2 centre{middle(k).x + text.moved.x, middle(k).y + text.moved.y};
        const float line = LetterSize() * text.name.scale, ammo_line = text.ammo.empty() ? 0.0f : LetterSize() * text.ammo_scale;
        float y = centre.y - (icon + space + line * float(text.name.lines.size()) + ammo_line) / 2.0f;
        DrawIcon(dl, {centre.x, y + icon / 2.0f}, icon, item, colour);
        y += icon + space;
        for (const std::string& l : text.name.lines) {
            CentredText(dl, {centre.x, y + line / 2.0f}, colour, l, text.name.scale);
            y += line;
        }
        if (ammo_line > 0) CentredText(dl, {centre.x, y + ammo_line / 2.0f}, item.usable ? kSoft : kDim, text.ammo, text.ammo_scale);
    }
}
}  // namespace

void Draw(const std::string& key) {
    State s;
    {
        std::lock_guard lock(g_lock);
        s = g_state;
    }
    if (!s.open) return;
    if (std::chrono::steady_clock::now() - s.updated > std::chrono::duration<double>(kShownSeconds)) return;
    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 from{s.view.left * io.DisplaySize.x, s.view.top * io.DisplaySize.y};
    const ImVec2 to{s.view.right * io.DisplaySize.x, s.view.bottom * io.DisplaySize.y};
    ImVec2 c{(from.x + to.x) / 2.0f, (from.y + to.y) / 2.0f};
    // The height the wheel is measured by. In split screen it fills more of the player's view than of a whole screen, up
    // to the hint under it, and stays inside it.
    float h = io.DisplaySize.y;
    if (to.x - from.x < io.DisplaySize.x * 0.99f || to.y - from.y < h * 0.99f) {
        constexpr float kFill = 1.2f, kAcross = 2.0f * kRim + 0.04f;
        h = std::min({h, (to.y - from.y) * kFill, (to.x - from.x) / kAcross});
    }
    constexpr float kSmallestLetters = 0.88f;
    g_letters = std::max(h / io.DisplaySize.y, kSmallestLetters);
    dl->PushClipRect(from, to, true);
    dl->AddCircleFilled(c, h * kRim, kBack, 128);
    dl->AddCircle(c, h * kRim, kEdge, 128, 1.5f);
    DrawRing(dl, c, h * kOuterIn, h * kOuterOut, s, false, h);
    if (s.gadgets) DrawRing(dl, c, h * kInnerIn, h * kInnerOut, s, true, h);
    float hole = h * (s.gadgets ? kHole : kInnerOut);
    dl->AddCircleFilled(c, hole, kHub, 96);
    dl->AddCircle(c, hole, kEdge, 96, 1.5f);
    float line = LetterSize();
    int item = ItemAt(s.items, s.hovered);
    float hub = hole * 1.6f;  // the text's width in the hub
    if (item >= 0) {
        const Item& i = s.items[size_t(item)];
        Label name = FitName(i.name, hub, 0.95f);
        float name_line = line * name.scale;
        float y = c.y - name_line * float(name.lines.size() - 1) / 2.0f - (!i.usable ? line * 0.4f : 0.0f);
        for (const std::string& l : name.lines) {
            CentredText(dl, {c.x, y}, i.usable ? kText : kDim, l, name.scale);
            y += name_line;
        }
        if (!i.usable) CentredText(dl, {c.x, y + line * 0.1f}, kDim, "No ammo", 0.7f);
    } else if (s.hovered.slot >= 0) {
        CentredText(dl, c, kSoft, "Empty", 0.9f);
    }
    // the pointer, where the mouse has moved it
    ImVec2 pointer{c.x + s.x / kReach * h * kOuterOut, c.y + s.y / kReach * h * kOuterOut};
    dl->AddCircleFilled(pointer, h * 0.006f, kMark);
    std::string hint = "Release " + (key.empty() ? std::string("the key") : key) + " to choose";
    CentredText(dl, {c.x, c.y + h * kRim + line * 1.1f}, kSoft, hint, 0.8f);
    dl->PopClipRect();
}

namespace {

constexpr int kPairFine = 2;  // times the others' pixels: its two are smaller

// Two Glocks, one behind the other: the farther ends a little before the nearer, with nothing between them.
void FillPair(unsigned char* to, int pitch) {
    constexpr int kW = wheel_icons::kWidth * kPairFine, kH = wheel_icons::kHeight * kPairFine;
    constexpr float kEach = 0.8f, kAside = 0.17f * kH, kUp = 0.13f * kH;
    constexpr int kGap = kH * 48 / 1000;
    const uint8_t* mask = wheel_icons::kMasks[wheel_icons::kGlock];
    const auto pixel = [&](int x, int y) {
        if (x < 0 || y < 0 || x >= wheel_icons::kWidth || y >= wheel_icons::kHeight) return 0.0f;
        const int at = y * wheel_icons::kWidth + x;
        return float(((at & 1) ? (mask[at / 2] & 0x0F) : (mask[at / 2] >> 4)) * 17);
    };
    const auto glock = [&](int x, int y, float way) {  // way: 1 the farther, -1 the nearer
        const float u = ((float(x) + 0.5f - kW / 2.0f - way * kAside) / kEach + kW / 2.0f) / kPairFine - 0.5f;
        const float v = ((float(y) + 0.5f - kH / 2.0f + way * kUp) / kEach + kH / 2.0f) / kPairFine - 0.5f;
        const int x0 = int(std::floor(u)), y0 = int(std::floor(v));
        const float a = u - float(x0), b = v - float(y0);
        return (pixel(x0, y0) * (1 - a) + pixel(x0 + 1, y0) * a) * (1 - b) + (pixel(x0, y0 + 1) * (1 - a) + pixel(x0 + 1, y0 + 1) * a) * b;
    };
    for (int y = 0; y < kH; y++) {
        for (int x = 0; x < kW; x++) {
            float kept = glock(x, y, 1);
            for (int dy = -kGap; dy <= kGap && kept > 0; dy++) {
                for (int dx = -kGap; dx <= kGap; dx++) {
                    if (dx * dx + dy * dy <= kGap * kGap) kept = std::min(kept, 255 - 3 * glock(x + dx, y + dy, -1));  // its shades are not gaps
                }
            }
            to[y * pitch + x] = uint8_t(std::clamp(std::max(kept, glock(x, y, -1)), 0.0f, 255.0f));
        }
    }
}

}  // namespace

void ReserveIcons(ImFontAtlas* atlas) {
    g_icons = false;
    for (int i = 0; i <= kLastIcon; i++) {
        const int fine = i == kPairIcon ? kPairFine : 1;
        g_rects[size_t(i)] = atlas->AddCustomRectRegular(wheel_icons::kWidth * fine, wheel_icons::kHeight * fine);
    }
}

namespace {

// the file's mask of each icon, null where it has none: "NFWI", width, height, count, then names and masks
struct OwnIcons {
    std::vector<uint8_t> file;
    std::array<const uint8_t*, wheel_icons::kCount> masks{};

    OwnIcons() {
        using namespace wheel_icons;
        static_assert(kNames[kCount - 1] != nullptr, "an icon has no name");
        constexpr size_t kHead = 16, kName = 24, kEntry = kName + sizeof(kMasks[0]);
        std::ifstream f(game::Resource("wheel_icons.bin"), std::ios::binary);
        file.assign(std::istreambuf_iterator<char>(f), {});
        uint32_t head[4] = {};
        if (file.size() < kHead) return;
        std::memcpy(head, file.data(), kHead);
        if (std::memcmp(file.data(), "NFWI", 4) || head[1] != kWidth || head[2] != kHeight) return;
        for (size_t i = 0; i < head[3] && kHead + (i + 1) * kEntry <= file.size(); i++) {
            const uint8_t* entry = &file[kHead + i * kEntry];
            for (int k = 0; k < kCount; k++)
                if (!std::strncmp(reinterpret_cast<const char*>(entry), kNames[k], kName)) masks[size_t(k)] = entry + kName;
        }
    }
};

}  // namespace

void FillIcons(ImFontAtlas* atlas) {
    static const OwnIcons own;
    unsigned char* pixels = nullptr;
    int width = 0, height = 0;
    atlas->GetTexDataAsAlpha8(&pixels, &width, &height);
    static_assert(sizeof knife_icon::kMask == sizeof wheel_icons::kMasks[0]);
    static_assert(sizeof remote_icon::kMask == sizeof wheel_icons::kMasks[0]);
    for (int i = 0; i <= kLastIcon; i++) {
        const ImFontAtlasCustomRect* rect = atlas->GetCustomRectByIndex(g_rects[size_t(i)]);
        if (!rect || !rect->IsPacked()) return;
        if (i == kPairIcon) {
            FillPair(pixels + rect->Y * width + rect->X, width);
            continue;
        }
        const uint8_t* mask = i >= kBombIcon      ? bomb_icons::kMasks[i - kBombIcon]
                              : i == kKnifeIcon  ? knife_icon::kMask
                              : i == kRemoteIcon ? remote_icon::kMask
                              : own.masks[size_t(i)] ? own.masks[size_t(i)]
                                                     : wheel_icons::kMasks[i];
        for (int y = 0; y < wheel_icons::kHeight; y++) {
            for (int x = 0; x < wheel_icons::kWidth; x++) {
                int at = y * wheel_icons::kWidth + x;
                uint8_t nibble = (at & 1) ? (mask[at / 2] & 0x0F) : (mask[at / 2] >> 4);
                pixels[(rect->Y + y) * width + rect->X + x] = uint8_t(nibble * 17);
            }
        }
    }
    g_icons = true;
}

std::string GunIcon(int pc_gun) { return "gun:" + std::to_string(pc_gun); }

float IconWidth(float high) { return high * float(wheel_icons::kWidth) / float(wheel_icons::kHeight); }

void DrawItemIcon(ImDrawList* list, float x, float y, float high, const Item& item, uint32_t colour) {
    DrawIcon(list, {x + IconWidth(high) / 2, y}, high, item, colour);
}

}  // namespace wheel
