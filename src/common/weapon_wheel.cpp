#include "common/weapon_wheel.h"

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <string>
#include <vector>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <utility>

#include <imgui.h>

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
    bool gadget = distance < kInnerEdge;
    int slots = Slots(s.items, gadget);
    float slice = kTwoPi / float(slots);
    return {gadget, int(std::floor((Angle(s.x, s.y) + slice / 2.0f) / slice)) % slots};
}

}  // namespace

void Update(bool held, std::vector<Item> items, float dx, float dy) {
    std::lock_guard lock(g_lock);
    State& s = g_state;
    if (held && !s.open) {
        s.x = 0.0f;
        s.y = 0.0f;
    }
    if (!held) {
        int item = s.open ? ItemAt(s.items, s.hovered) : -1;
        if (item >= 0 && s.items[size_t(item)].usable) s.pick = s.items[size_t(item)].record;
        s.open = false;
        s.hovered = {};
        return;
    }
    s.open = true;
    s.items = std::move(items);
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
    float size = ImGui::GetFontSize() * scale;
    ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str());
    dl->AddText(font, size, {at.x - extent.x / 2.0f, at.y - extent.y / 2.0f}, colour, text.c_str());
}

float TextWidth(const std::string& text, float scale) {
    return ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize() * scale, FLT_MAX, 0.0f, text.c_str()).x;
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

// A name inside a width: smaller down to kMinScale, then on two lines at the space nearest the middle, then cut
constexpr float kMinScale = 0.62f;
Label FitName(const std::string& name, float width, float scale) {
    for (float s = scale; s >= kMinScale - 0.001f; s -= 0.04f) {
        if (TextWidth(name, s) <= width) return {{name}, s};
    }
    size_t best = std::string::npos;
    for (size_t i = name.find(' '); i != std::string::npos; i = name.find(' ', i + 1)) {
        if (best == std::string::npos || std::abs(int(i) - int(name.size() / 2)) < std::abs(int(best) - int(name.size() / 2))) best = i;
    }
    if (best != std::string::npos) {
        std::string first = name.substr(0, best);
        std::string second = name.substr(best + 1);
        for (float s = scale; s >= kMinScale - 0.001f; s -= 0.04f) {
            if (TextWidth(first, s) <= width && TextWidth(second, s) <= width) return {{first, second}, s};
        }
        return {{Cut(first, width, kMinScale), Cut(second, width, kMinScale)}, kMinScale};
    }
    return {{Cut(name, width, kMinScale)}, kMinScale};
}
const ImU32 kBack = IM_COL32(16, 14, 12, 150);
const ImU32 kEmpty = IM_COL32(30, 26, 22, 175);
const ImU32 kFilled = IM_COL32(66, 54, 42, 215);
const ImU32 kCurrent = IM_COL32(88, 72, 54, 225);  // the one in hand: lighter than the rest, darker than hovered
const ImU32 kHover = IM_COL32(104, 82, 56, 235);
const ImU32 kEdge = IM_COL32(120, 104, 86, 90);
const ImU32 kHub = IM_COL32(20, 17, 14, 225);
const ImU32 kText = IM_COL32(236, 228, 214, 255);
const ImU32 kSoft = IM_COL32(200, 190, 175, 220);
const ImU32 kDim = IM_COL32(130, 122, 110, 200);
const ImU32 kRimStroke = IM_COL32(214, 168, 92, 235);
const ImU32 kMark = IM_COL32(236, 172, 96, 255);

// Icons, drawn as silhouettes in a square of side size: the kind comes from the name, as the game's text has it
enum class Icon { Melee, Pistol, Rifle, Shotgun, Sniper, Launcher, Grenade, Explosive, Camera, Laser, Stunner, Grapple,
                  Key, Lighter, Phone, Gadget };

bool Has(const std::string& lower, std::initializer_list<const char*> words) {
    for (const char* w : words) {
        if (lower.find(w) != std::string::npos) return true;
    }
    return false;
}

Icon IconFor(const Item& item) {
    std::string n = item.name;
    for (char& ch : n) ch = char(std::tolower(uint8_t(ch)));
    if (item.gadget) {
        if (Has(n, {"camera"})) return Icon::Camera;
        if (Has(n, {"laser"})) return Icon::Laser;
        if (Has(n, {"stun"})) return Icon::Stunner;
        if (Has(n, {"grapple", "grappling"})) return Icon::Grapple;
        if (Has(n, {"key"})) return Icon::Key;
        if (Has(n, {"lighter", "flame"})) return Icon::Lighter;
        if (Has(n, {"phone", "decrypt", "pda", "q-"})) return Icon::Phone;
        if (Has(n, {"dart", "pen"})) return Icon::Laser;
        return Icon::Gadget;
    }
    if (Has(n, {"melee", "unarmed", "fist"})) return Icon::Melee;
    if (Has(n, {"grenade", "flash", "smoke"})) return Icon::Grenade;
    if (Has(n, {"satchel", "charge", "mine", "bomb", "c4"})) return Icon::Explosive;
    if (Has(n, {"sniper", "crossbow", "scope", "covert"})) return Icon::Sniper;
    if (Has(n, {"launcher", "rocket", "at-420", "sentinel", "rpg", "missile"})) return Icon::Launcher;
    if (Has(n, {"shotgun", "frinesi", "special 12"})) return Icon::Shotgun;
    if (Has(n, {"commando", "rifle", "storm", "m9k", "k9", "sr2", "smg", "mp", "assault", "carbine", "m32"}))
        return Icon::Rifle;
    return Icon::Pistol;
}

// a point of the icon's square, -1 to 1 each way
struct Pen {
    ImDrawList* dl;
    ImVec2 c;
    float r;
    ImU32 colour;
    ImVec2 P(float x, float y) const { return {c.x + x * r, c.y + y * r}; }
    void Box(float x0, float y0, float x1, float y1) const { dl->AddRectFilled(P(x0, y0), P(x1, y1), colour); }
    void Quad(float ax, float ay, float bx, float by, float cx, float cy, float dx, float dy) const {
        dl->AddQuadFilled(P(ax, ay), P(bx, by), P(cx, cy), P(dx, dy), colour);
    }
    void Tri(float ax, float ay, float bx, float by, float cx, float cy) const {
        dl->AddTriangleFilled(P(ax, ay), P(bx, by), P(cx, cy), colour);
    }
    void Dot(float x, float y, float radius) const { dl->AddCircleFilled(P(x, y), radius * r, colour, 20); }
    void Ring(float x, float y, float radius, float width) const {
        dl->AddCircle(P(x, y), radius * r, colour, 24, width * r);
    }
    void Line(float x0, float y0, float x1, float y1, float width) const {
        dl->AddLine(P(x0, y0), P(x1, y1), colour, width * r);
    }
};

void DrawIcon(ImDrawList* dl, ImVec2 at, float size, Icon icon, ImU32 colour) {
    Pen p{dl, at, size / 2.0f, colour};
    switch (icon) {
        case Icon::Melee:  // a fist
            p.Box(-0.55f, -0.35f, 0.45f, 0.35f);
            p.Box(-0.45f, 0.35f, 0.25f, 0.7f);
            p.Quad(0.45f, -0.15f, 0.7f, -0.05f, 0.7f, 0.3f, 0.45f, 0.35f);
            break;
        case Icon::Pistol:
            p.Box(-0.8f, -0.45f, 0.75f, -0.12f);                              // slide
            p.Quad(0.15f, -0.12f, 0.6f, -0.12f, 0.75f, 0.6f, 0.32f, 0.6f);   // grip
            p.Box(-0.05f, -0.12f, 0.08f, 0.12f);                              // trigger guard
            break;
        case Icon::Rifle:
            p.Box(-0.95f, -0.22f, 0.55f, -0.02f);                             // barrel and body
            p.Box(-0.35f, -0.35f, 0.15f, -0.22f);                             // sight rail
            p.Quad(-0.15f, -0.02f, 0.05f, -0.02f, 0.05f, 0.55f, -0.12f, 0.55f);  // magazine
            p.Quad(0.25f, -0.02f, 0.45f, -0.02f, 0.5f, 0.35f, 0.32f, 0.35f);     // grip
            p.Quad(0.55f, -0.24f, 0.95f, -0.18f, 0.95f, 0.22f, 0.55f, 0.08f);    // stock
            break;
        case Icon::Shotgun:
            p.Box(-0.95f, -0.2f, 0.45f, -0.06f);
            p.Box(-0.7f, -0.06f, -0.2f, 0.08f);                               // pump
            p.Quad(0.4f, -0.22f, 0.95f, -0.12f, 0.95f, 0.25f, 0.4f, 0.12f);
            break;
        case Icon::Sniper:
            p.Box(-1.0f, -0.1f, 0.5f, 0.02f);
            p.Box(-0.35f, -0.4f, 0.2f, -0.22f);                               // scope
            p.Box(-0.1f, -0.22f, -0.02f, -0.1f);
            p.Quad(0.45f, -0.14f, 0.98f, -0.08f, 0.98f, 0.32f, 0.45f, 0.12f);
            p.Quad(0.18f, 0.02f, 0.32f, 0.02f, 0.38f, 0.36f, 0.24f, 0.36f);
            break;
        case Icon::Launcher:
            p.Box(-0.95f, -0.3f, 0.8f, 0.0f);
            p.Tri(0.8f, -0.38f, 1.0f, -0.15f, 0.8f, 0.08f);
            p.Box(-0.2f, 0.0f, -0.05f, 0.35f);
            p.Box(0.25f, 0.0f, 0.4f, 0.3f);
            p.Box(-0.55f, -0.5f, -0.3f, -0.3f);
            break;
        case Icon::Grenade:
            p.Dot(0.0f, 0.18f, 0.52f);
            p.Box(-0.2f, -0.55f, 0.22f, -0.3f);
            p.Line(0.22f, -0.45f, 0.55f, -0.2f, 0.12f);
            p.Ring(-0.28f, -0.6f, 0.14f, 0.08f);
            break;
        case Icon::Explosive:
            p.Box(-0.75f, -0.35f, 0.75f, 0.5f);
            p.Line(-0.45f, -0.35f, -0.45f, -0.7f, 0.1f);
            p.Line(-0.45f, -0.7f, 0.2f, -0.75f, 0.1f);
            break;
        case Icon::Camera:
            p.Box(-0.8f, -0.4f, 0.8f, 0.5f);
            p.Box(-0.55f, -0.58f, -0.15f, -0.4f);
            p.dl->AddCircleFilled(p.P(0.05f, 0.05f), 0.32f * p.r, IM_COL32(30, 26, 22, 220), 24);
            p.Ring(0.05f, 0.05f, 0.32f, 0.1f);
            break;
        case Icon::Laser:  // a pen and its beam
            p.Quad(-0.95f, 0.15f, 0.25f, -0.18f, 0.32f, 0.0f, -0.88f, 0.33f);
            p.Tri(0.25f, -0.18f, 0.5f, -0.2f, 0.32f, 0.0f);
            p.Line(0.5f, -0.2f, 1.0f, -0.36f, 0.06f);
            break;
        case Icon::Stunner:  // a bolt
            p.Quad(0.15f, -0.95f, 0.45f, -0.95f, 0.1f, -0.05f, -0.25f, -0.05f);
            p.Quad(-0.05f, -0.05f, 0.35f, -0.05f, -0.15f, 0.95f, -0.05f, 0.1f);
            break;
        case Icon::Grapple:  // a hook on a line
            p.Line(0.55f, -0.9f, 0.55f, 0.1f, 0.1f);
            p.dl->PathArcTo(p.P(0.15f, 0.1f), 0.4f * p.r, 0.0f, kPi, 16);
            p.dl->PathStroke(colour, 0, 0.1f * p.r);
            p.Tri(-0.25f, 0.1f, -0.05f, 0.1f, -0.32f, -0.15f);
            break;
        case Icon::Key:
            p.Ring(-0.45f, 0.0f, 0.3f, 0.14f);
            p.Box(-0.15f, -0.07f, 0.9f, 0.07f);
            p.Box(0.55f, 0.07f, 0.68f, 0.32f);
            p.Box(0.78f, 0.07f, 0.9f, 0.25f);
            break;
        case Icon::Lighter:
            p.Box(-0.35f, -0.1f, 0.35f, 0.85f);
            p.Tri(-0.15f, -0.15f, 0.15f, -0.15f, 0.0f, -0.85f);
            break;
        case Icon::Phone:
            p.Box(-0.4f, -0.85f, 0.4f, 0.85f);
            p.dl->AddRectFilled(p.P(-0.28f, -0.65f), p.P(0.28f, 0.35f), IM_COL32(30, 26, 22, 220));
            break;
        case Icon::Gadget:  // a gear
            for (int i = 0; i < 8; i++) {
                float a = kTwoPi * float(i) / 8.0f;
                p.Line(0.0f, 0.0f, 0.85f * std::sin(a), 0.85f * std::cos(a), 0.22f);
            }
            p.Dot(0.0f, 0.0f, 0.62f);
            p.dl->AddCircleFilled(p.P(0.0f, 0.0f), 0.25f * p.r, IM_COL32(30, 26, 22, 220), 16);
            break;
    }
}

void DrawRing(ImDrawList* dl, ImVec2 c, float r0, float r1, const State& s, bool gadget, float h) {
    std::vector<int> ring = Ring(s.items, gadget);
    int slots = Slots(s.items, gadget);
    float slice = kTwoPi / float(slots);
    float gap = h * kGap;
    float thick = r1 - r0;
    // the text keeps to the slot's narrowest width, its inner chord, and an icon above it
    float width = std::min(thick * 1.45f, 2.0f * r0 * std::sin(slice / 2.0f) - gap * 3.0f) * 0.9f;
    float scale = gadget ? 0.82f : 0.9f;
    for (int k = 0; k < slots; k++) {
        float a0 = slice * float(k) - slice / 2.0f;
        float a1 = a0 + slice;
        bool hovered = s.hovered.slot == k && s.hovered.gadget == gadget;
        int index = k < int(ring.size()) ? ring[size_t(k)] : -1;
        bool current = index >= 0 && s.items[size_t(index)].current;
        Sector(dl, c, r0, r1, a0, a1, gap, hovered ? kHover : current ? kCurrent : index >= 0 ? kFilled : kEmpty);
        if (hovered) OuterEdge(dl, c, r1, a0, a1, gap, std::max(1.5f, h * 0.0016f), kRimStroke);
        if (index < 0) continue;
        const Item& item = s.items[size_t(index)];
        float mid = (a0 + a1) / 2.0f;
        ImVec2 centre = At(c, (r0 + r1) / 2.0f, mid);
        ImU32 colour = item.usable ? kText : kDim;
        Label name = FitName(item.name, width, scale);
        float line = ImGui::GetFontSize() * name.scale;
        bool ammo = !item.ammo.empty();
        float ammo_line = ImGui::GetFontSize() * scale * 0.78f;
        float icon = std::min(thick * 0.3f, width * 0.42f);
        float text_height = line * float(name.lines.size()) + (ammo ? ammo_line : 0.0f);
        float total = icon + thick * 0.06f + text_height;
        float top = centre.y - total / 2.0f;
        DrawIcon(dl, {centre.x, top + icon / 2.0f}, icon, IconFor(item), colour);
        float y = top + icon + thick * 0.06f + line / 2.0f;
        for (const std::string& l : name.lines) {
            CentredText(dl, {centre.x, y}, colour, l, name.scale);
            y += line;
        }
        if (ammo) {
            std::string count = Cut(item.ammo, width, scale * 0.78f);
            CentredText(dl, {centre.x, y - line / 2.0f + ammo_line / 2.0f}, item.usable ? kSoft : kDim, count, scale * 0.78f);
        }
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
    ImVec2 c{io.DisplaySize.x / 2.0f, io.DisplaySize.y / 2.0f};
    float h = io.DisplaySize.y;
    dl->AddCircleFilled(c, h * kRim, kBack, 128);
    dl->AddCircle(c, h * kRim, kEdge, 128, 1.5f);
    DrawRing(dl, c, h * kOuterIn, h * kOuterOut, s, false, h);
    DrawRing(dl, c, h * kInnerIn, h * kInnerOut, s, true, h);
    dl->AddCircleFilled(c, h * kHole, kHub, 96);
    dl->AddCircle(c, h * kHole, kEdge, 96, 1.5f);
    float line = ImGui::GetFontSize();
    int item = ItemAt(s.items, s.hovered);
    float hub = h * kHole * 1.6f;  // the text's width in the hub
    if (item >= 0) {
        const Item& i = s.items[size_t(item)];
        Label name = FitName(i.name, hub, 0.95f);
        float name_line = line * name.scale;
        float y = c.y - name_line * float(name.lines.size() - 1) / 2.0f - (i.usable ? 0.0f : line * 0.4f);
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
}

}  // namespace wheel
