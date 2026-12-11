#include "common/weapon_wheel.h"

#include <algorithm>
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

void CentredText(ImDrawList* dl, ImVec2 at, ImU32 colour, const std::string& text, float scale = 1.0f) {
    ImFont* font = ImGui::GetFont();
    float size = ImGui::GetFontSize() * scale;
    ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str());
    dl->AddText(font, size, {at.x - extent.x / 2.0f, at.y - extent.y / 2.0f}, colour, text.c_str());
}

// spaced out, as the hub's title
std::string Spaced(const std::string& text) {
    std::string out;
    for (char ch : text) {
        if (!out.empty()) out += ' ';
        out += ch;
    }
    return out;
}

// the text fitted to a width, shortened with dots
std::string Fit(const std::string& text, float width, float scale) {
    ImFont* font = ImGui::GetFont();
    float size = ImGui::GetFontSize() * scale;
    if (font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str()).x <= width) return text;
    std::string cut = text;
    while (cut.size() > 1) {
        cut.pop_back();
        if (font->CalcTextSizeA(size, FLT_MAX, 0.0f, (cut + "..").c_str()).x <= width) return cut + "..";
    }
    return cut;
}

const ImU32 kBack = IM_COL32(16, 14, 12, 150);
const ImU32 kEmpty = IM_COL32(30, 26, 22, 175);
const ImU32 kFilled = IM_COL32(66, 54, 42, 215);
const ImU32 kHover = IM_COL32(104, 82, 56, 235);
const ImU32 kEdge = IM_COL32(120, 104, 86, 90);
const ImU32 kHub = IM_COL32(20, 17, 14, 225);
const ImU32 kText = IM_COL32(236, 228, 214, 255);
const ImU32 kSoft = IM_COL32(200, 190, 175, 220);
const ImU32 kDim = IM_COL32(130, 122, 110, 200);
const ImU32 kMark = IM_COL32(236, 172, 96, 255);

void Diamond(ImDrawList* dl, ImVec2 at, float r, ImU32 colour) {
    dl->AddQuadFilled({at.x, at.y - r}, {at.x + r, at.y}, {at.x, at.y + r}, {at.x - r, at.y}, colour);
}

void DrawRing(ImDrawList* dl, ImVec2 c, float r0, float r1, const State& s, bool gadget, float h) {
    std::vector<int> ring = Ring(s.items, gadget);
    int slots = Slots(s.items, gadget);
    float slice = kTwoPi / float(slots);
    float gap = h * kGap;
    float scale = gadget ? 0.82f : 0.9f;
    for (int k = 0; k < slots; k++) {
        float a0 = slice * float(k) - slice / 2.0f;
        float a1 = a0 + slice;
        bool hovered = s.hovered.slot == k && s.hovered.gadget == gadget;
        int index = k < int(ring.size()) ? ring[size_t(k)] : -1;
        Sector(dl, c, r0, r1, a0, a1, gap, hovered ? kHover : index >= 0 ? kFilled : kEmpty);
        if (index < 0) continue;
        const Item& item = s.items[size_t(index)];
        float mid = (a0 + a1) / 2.0f;
        ImVec2 label = At(c, (r0 + r1) / 2.0f, mid);
        float width = std::min((r1 - r0) * 1.5f, 2.0f * (r0 + r1) / 2.0f * std::sin(slice / 2.0f) * 0.92f);
        ImU32 colour = item.usable ? kText : kDim;
        float line = ImGui::GetFontSize() * scale;
        bool ammo = !item.ammo.empty();
        CentredText(dl, {label.x, label.y - (ammo ? line * 0.45f : 0.0f)}, colour, Fit(item.name, width, scale), scale);
        if (ammo) CentredText(dl, {label.x, label.y + line * 0.6f}, item.usable ? kSoft : kDim, item.ammo, scale * 0.8f);
        if (item.current) Diamond(dl, At(c, r1 - (r1 - r0) * 0.13f, a1 - slice * 0.16f), h * 0.0055f, kMark);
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
    CentredText(dl, {c.x, c.y - line * 1.0f}, kDim, Spaced("WEAPONS"), 0.6f);
    int item = ItemAt(s.items, s.hovered);
    if (item >= 0) {
        const Item& i = s.items[size_t(item)];
        CentredText(dl, {c.x, c.y + line * 0.1f}, i.usable ? kText : kDim, Fit(i.name, h * kHole * 1.8f, 0.9f), 0.9f);
        if (!i.usable) CentredText(dl, {c.x, c.y + line * 1.0f}, kDim, "No ammo", 0.7f);
    } else {
        CentredText(dl, {c.x, c.y + line * 0.1f}, kSoft, s.hovered.slot >= 0 ? "Empty" : "", 0.9f);
    }
    // the pointer, where the mouse has moved it
    ImVec2 pointer{c.x + s.x / kReach * h * kOuterOut, c.y + s.y / kReach * h * kOuterOut};
    dl->AddCircleFilled(pointer, h * 0.006f, kMark);
    std::string hint = "Release " + (key.empty() ? std::string("the key") : key) + " to choose";
    CentredText(dl, {c.x, c.y + h * kRim + line * 1.1f}, kSoft, hint, 0.8f);
}

}  // namespace wheel
