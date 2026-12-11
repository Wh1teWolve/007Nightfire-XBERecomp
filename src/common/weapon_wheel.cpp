#include "common/weapon_wheel.h"

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <utility>

#include <imgui.h>

namespace wheel {
namespace {

constexpr float kPi = 3.14159265f;
constexpr float kTwoPi = 2.0f * kPi;
// the pointer, in mouse counts from the middle: it stops at the outer edge, and the rings split it by distance
constexpr float kReach = 260.0f;
constexpr float kDeadZone = 0.22f;  // of the reach: nothing pointed at
constexpr float kInnerEdge = 0.58f;  // inside it the gadgets, outside the weapons
constexpr double kShownSeconds = 0.15;  // the wheel is drawn while the game updated it this recently
// the wheel's size, in the display's height
constexpr float kHole = 0.085f;
constexpr float kMiddle = 0.185f;
constexpr float kOuter = 0.30f;
constexpr int kArcSteps = 48;  // a full circle's quads

struct State {
    bool open = false;
    std::vector<Item> items;
    float x = 0.0f;  // the pointer, counts right and down
    float y = 0.0f;
    int hovered = -1;  // index in items
    int pick = -1;
    std::chrono::steady_clock::time_point updated{};
};
std::mutex g_lock;
State g_state;

bool Gadgets(const std::vector<Item>& items) {
    return std::any_of(items.begin(), items.end(), [](const Item& i) { return i.gadget; });
}
bool Weapons(const std::vector<Item>& items) {
    return std::any_of(items.begin(), items.end(), [](const Item& i) { return !i.gadget; });
}

// the ring's items in order, as indices in items
std::vector<int> Ring(const std::vector<Item>& items, bool gadget) {
    std::vector<int> ring;
    for (int i = 0; i < int(items.size()); i++) {
        if (items[i].gadget == gadget) ring.push_back(i);
    }
    return ring;
}

// clockwise from the top
float Angle(float x, float y) {
    float a = std::atan2(x, -y);
    return a < 0.0f ? a + kTwoPi : a;
}

int Hovered(const State& s) {
    float distance = std::hypot(s.x, s.y) / kReach;
    if (distance < kDeadZone || s.items.empty()) return -1;
    bool gadget = distance < kInnerEdge;
    if (gadget && !Gadgets(s.items)) gadget = false;
    if (!gadget && !Weapons(s.items)) gadget = true;
    std::vector<int> ring = Ring(s.items, gadget);
    float slice = kTwoPi / float(ring.size());
    int slot = int(std::floor((Angle(s.x, s.y) + slice / 2.0f) / slice)) % int(ring.size());
    return ring[size_t(slot)];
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
        if (s.open && s.hovered >= 0 && s.hovered < int(s.items.size()) && s.items[size_t(s.hovered)].usable) {
            s.pick = s.items[size_t(s.hovered)].record;
        }
        s.open = false;
        s.hovered = -1;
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

// an annular sector as quads, which are convex as the fill wants
void Sector(ImDrawList* dl, ImVec2 c, float r0, float r1, float a0, float a1, ImU32 colour) {
    int steps = std::max(1, int(std::ceil((a1 - a0) / kTwoPi * kArcSteps)));
    float step = (a1 - a0) / float(steps);
    for (int i = 0; i < steps; i++) {
        float b0 = a0 + step * float(i);
        float b1 = b0 + step;
        dl->AddQuadFilled(At(c, r0, b0), At(c, r1, b0), At(c, r1, b1), At(c, r0, b1), colour);
    }
}

void CentredText(ImDrawList* dl, ImVec2 at, ImU32 colour, const std::string& text, float scale = 1.0f) {
    ImFont* font = ImGui::GetFont();
    float size = ImGui::GetFontSize() * scale;
    ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str());
    dl->AddText(font, size, {at.x - extent.x / 2.0f, at.y - extent.y / 2.0f}, colour, text.c_str());
}

const ImU32 kBack = IM_COL32(24, 20, 16, 200);
const ImU32 kSlice = IM_COL32(52, 44, 34, 215);
const ImU32 kHover = IM_COL32(120, 92, 52, 235);
const ImU32 kLine = IM_COL32(10, 8, 6, 230);
const ImU32 kText = IM_COL32(235, 228, 215, 255);
const ImU32 kDim = IM_COL32(140, 132, 120, 200);
const ImU32 kGold = IM_COL32(240, 184, 64, 255);

void DrawRing(ImDrawList* dl, ImVec2 c, float r0, float r1, const State& s, const std::vector<int>& ring) {
    if (ring.empty()) {
        Sector(dl, c, r0, r1, 0.0f, kTwoPi, kBack);
        return;
    }
    float slice = kTwoPi / float(ring.size());
    for (size_t k = 0; k < ring.size(); k++) {
        const Item& item = s.items[size_t(ring[k])];
        float a0 = slice * float(k) - slice / 2.0f;
        float a1 = a0 + slice;
        Sector(dl, c, r0, r1, a0, a1, ring[k] == s.hovered ? kHover : kSlice);
        if (ring.size() > 1) dl->AddLine(At(c, r0, a0), At(c, r1, a0), kLine, 2.0f);
        float mid = (a0 + a1) / 2.0f;
        ImVec2 label = At(c, (r0 + r1) / 2.0f, mid);
        ImU32 colour = item.usable ? kText : kDim;
        float scale = ring.size() > 8 ? 0.8f : 1.0f;
        CentredText(dl, {label.x, label.y - ImGui::GetFontSize() * 0.35f * scale}, colour, item.name, scale);
        if (!item.ammo.empty()) {
            CentredText(dl, {label.x, label.y + ImGui::GetFontSize() * 0.6f * scale}, colour, item.ammo, 0.8f * scale);
        }
        if (item.current) dl->AddCircleFilled(At(c, r1 - (r1 - r0) * 0.1f, mid), (r1 - r0) * 0.04f, kGold);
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
    float hole = h * kHole;
    float middle = h * kMiddle;
    float outer = h * kOuter;
    DrawRing(dl, c, middle, outer, s, Ring(s.items, false));
    DrawRing(dl, c, hole, middle, s, Ring(s.items, true));
    dl->AddCircle(c, outer, kLine, 96, 3.0f);
    dl->AddCircle(c, middle, kLine, 96, 3.0f);
    dl->AddCircleFilled(c, hole, IM_COL32(12, 10, 8, 230), 64);
    dl->AddCircle(c, hole, kLine, 64, 3.0f);
    if (s.hovered >= 0) {
        const Item& item = s.items[size_t(s.hovered)];
        CentredText(dl, {c.x, c.y - ImGui::GetFontSize() * 0.4f}, item.usable ? kGold : kDim, item.name, 0.9f);
        CentredText(dl, {c.x, c.y + ImGui::GetFontSize() * 0.6f}, kText, item.usable ? item.ammo : "NO AMMO", 0.75f);
    } else {
        CentredText(dl, c, kDim, "WEAPONS", 0.8f);
    }
    // the pointer, where the mouse has moved it
    ImVec2 pointer{c.x + s.x / kReach * outer, c.y + s.y / kReach * outer};
    dl->AddCircleFilled(pointer, h * 0.006f, kGold);
    std::string hint = "Release " + (key.empty() ? std::string("the key") : key) + " to choose";
    CentredText(dl, {c.x, c.y + outer + ImGui::GetFontSize() * 1.2f}, kText, hint, 0.85f);
}

}  // namespace wheel
