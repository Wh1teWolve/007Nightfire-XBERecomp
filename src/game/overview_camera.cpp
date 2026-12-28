// The camera over the map between the rounds of Bomb Defusal: the people's views are this one only while the frame's
// views draw (0xDAC20), as photo mode's, with the first person guns left out.
#include "game/overview_camera.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kViews = 0x1F661C, kViewRoom = 0x04, kViewZoom = 0xF4, kViewAngle = 0x104;
constexpr uint32_t kViewWorld = 0x108, kViewWorldCopy = 0x180;
constexpr uint32_t kRoomAt = 0x20C30, kScene = 0x1F6674;
constexpr uint32_t kPlayers = 0x1F6654, kOwn = 0xBC, kGun = 0x778, kFlags = 0xCC, kHidden = 0x10;
constexpr int kMatrixFloats = 16;

struct V {
    float x = 0, y = 0, z = 0;
};
V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V operator*(V a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float Dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V Cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V Unit(V a) {
    float length = std::sqrt(Dot(a, a));
    return length > 1e-6f ? a * (1 / length) : V{0, 0, 1};
}
constexpr V kUp{0, 1, 0};

bool g_on = false;
game::Overview g_camera;

constexpr uint32_t kPeople = 4;
struct Kept {
    uint32_t view = 0, room = 0, gun = 0, gun_flags = 0;
    float zoom = 1, angle = 1;
    float world[kMatrixFloats] = {}, copy[kMatrixFloats] = {};
};
std::array<Kept, kPeople> g_kept;

uint32_t RoomAt(X86Context& ctx, V at) {
    static const uint32_t scratch = mem::AllocSystem(sizeof(V));
    G<V>(scratch) = at;
    const X86Context before = ctx;
    uint32_t room = kernel::CallGuest(ctx, kRoomAt, {scratch, R32(kScene)});
    ctx = before;
    return room;
}

}  // namespace

void game::SetOverview(const Overview* camera) {
    g_on = camera != nullptr;
    if (camera) g_camera = *camera;
}

bool game::OverviewOn() { return g_on; }

static void Before(X86Context& ctx, uint32_t player) {
    Kept& k = g_kept[player];
    k.view = 0;
    const uint32_t view = R32(kViews + player * 4);
    if (!g_on || !view) return;
    k.view = view;
    k.room = R32(view + kViewRoom);
    k.zoom = G<float>(view + kViewZoom);
    k.angle = G<float>(view + kViewAngle);
    std::memcpy(k.world, kernel::HostPtr(view + kViewWorld), sizeof k.world);
    std::memcpy(k.copy, kernel::HostPtr(view + kViewWorldCopy), sizeof k.copy);
    const V at{g_camera.at[0], g_camera.at[1], g_camera.at[2]};
    const V forward = Unit(V{g_camera.to[0], g_camera.to[1], g_camera.to[2]} - at);
    // its axes: the signs of the game's own, which turn the view's picture as the game wants it
    const V old_right{k.world[0], k.world[1], k.world[2]}, old_up{k.world[4], k.world[5], k.world[6]};
    const V old_forward = Unit({k.world[8], k.world[9], k.world[10]});
    const V old_across = Unit(Cross(kUp, old_forward));
    const float right_sign = Dot(old_right, old_across) < 0 ? -1.0f : 1.0f;
    const float up_sign = Dot(old_up, Cross(old_forward, old_across)) < 0 ? -1.0f : 1.0f;
    const V across = Unit(Cross(kUp, forward));
    const V rows[4] = {across * right_sign, Unit(Cross(forward, across)) * up_sign, forward, at};
    float m[kMatrixFloats];
    std::memcpy(m, k.world, sizeof m);  // the fourth column stays
    for (int r = 0; r < 4; r++) m[r * 4] = rows[r].x, m[r * 4 + 1] = rows[r].y, m[r * 4 + 2] = rows[r].z;
    std::memcpy(kernel::HostPtr(view + kViewWorld), m, sizeof m);
    std::memcpy(kernel::HostPtr(view + kViewWorldCopy), m, sizeof m);
    G<float>(view + kViewZoom) = 1.0f;
    G<float>(view + kViewAngle) = g_camera.angle / 57.29578f;
    if (uint32_t room = RoomAt(ctx, at)) kernel::W32(view + kViewRoom, room);
    const uint32_t object = R32(kPlayers + player * 4), controller = object ? R32(object + kOwn) : 0;
    k.gun = controller ? R32(controller + kGun) : 0;
    if (k.gun) {
        k.gun_flags = R32(k.gun + kFlags);
        kernel::W32(k.gun + kFlags, k.gun_flags | kHidden);
    }
}

void game::OverviewBeforeViews(X86Context& ctx) {
    for (uint32_t i = 0; i < kPeople; i++) Before(ctx, i);
}

static void After(Kept& k) {
    const uint32_t view = k.view;
    if (!view) return;
    k.view = 0;
    std::memcpy(kernel::HostPtr(view + kViewWorld), k.world, sizeof k.world);
    std::memcpy(kernel::HostPtr(view + kViewWorldCopy), k.copy, sizeof k.copy);
    G<float>(view + kViewZoom) = k.zoom;
    G<float>(view + kViewAngle) = k.angle;
    kernel::W32(view + kViewRoom, k.room);
    if (k.gun) kernel::W32(k.gun + kFlags, k.gun_flags);
}

void game::OverviewAfterViews() {
    for (Kept& k : g_kept) After(k);
}
