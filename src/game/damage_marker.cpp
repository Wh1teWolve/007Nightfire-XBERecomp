// The view's edge turns red on the side of who hit the player: the top for one ahead, the bottom for one behind, and
// the corners between. It comes and goes softly and goes round as the player turns. It stands in for the game's own red
// edges, which know four sides and come on at once; those stay for what has no direction, as a fall.
#include "game/damage_marker.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <tuple>

#include "common/guest_call.h"
#include "common/options.h"
#include "common/save_keep.h"
#include "game/blood_texture.h"
#include "game/hud_marks.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using namespace game::hud;
using game::Picture;
using kernel::G;
using kernel::R32;
using Clock = std::chrono::steady_clock;

constexpr uint32_t kPlayers = 4, kPlayerObjects = 0x1F6654, kPaused = 0x1F65D0;
constexpr uint32_t kObjectPosition = 0x24, kObjectData = 0xBC;
constexpr uint32_t kHealthLeft = 0x824, kArmourLeft = 0x840;  // of the controller
constexpr uint32_t kViewMatrix = 0x144;                       // the world's axes to the view's, a row each
constexpr uint32_t kRemoteCraft = 0x808;

// what touched the player
constexpr uint32_t kContactWay = 0x2C, kContactObject = 0x4C;
constexpr uint32_t kObjectType = 0xDB, kShooter = 0x24;
constexpr uint8_t kAlive = 3, kShot = 5;

constexpr uint32_t kGlowSides = 0x8F7, kGlowLeft = 0x8F8;  // of the controller, bytes: the game's own red edges

constexpr uint32_t kSide = 64;                  // texels of the glow's picture, which covers the view
constexpr float kInner = 0.5f, kOuter = 1.08f;  // where it begins and is full, of the way from the middle to the edge
constexpr float kNarrow = 2.5f;                 // the power that keeps it to its side
constexpr float kAlpha = 0.62f;
constexpr uint32_t kRed = 0x5C0505;  // 0x7F is full
constexpr float kComes = 0.12f, kHolds = 0.2f, kFades = 1.1f;  // seconds
constexpr float kWeakest = 0.6f, kHeavy = 20;                  // of the light, and the health lost that has all of it
constexpr float kTurns = 12;                                   // how fast it follows a burst's next hit, a second
constexpr float kSameWay = 0.7f;                               // the cosine: a burst has one glow

struct Hit {
    float way[2] = {}, to[2] = {};  // to who did it, on the world's x and z: where it shows, and the last hit's
    float level = 0, strength = 0, hold = 0;
    bool Over() const { return level <= 0 && hold <= 0; }
};
struct Marks {
    uint32_t object = 0;
    std::array<Hit, 4> hits;
    Clock::time_point last;
};
std::array<Marks, kPlayers> g_marks;
std::array<uint32_t, kPlayers> g_textures;
save::Keep g_keep{g_marks, g_textures};

float Smooth(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

// The queue divides by the size of the texture it was last told of, and a 2D item has that of its own: one for the
// marks, with any texture there is set as the last
uint32_t AnyTexture() {
    constexpr uint32_t kTextures = 0x2CC400, kTextureSize = 0x24, kMostTextures = 0x400;
    constexpr uint32_t kSizes = 4, kInTexels = 0x0A;  // two words each
    constexpr uint32_t kTextureSet = 0x2C6F84, kItemSizes = 0x28;
    for (uint32_t i = 1; i < kMostTextures; i++) {
        uint32_t at = kTextures + i * kTextureSize;
        if (!R32(at) || !G<uint16_t>(at + kSizes) || !G<uint16_t>(at + kSizes + 2) || G<uint16_t>(at + kInTexels)) continue;
        kernel::W32(kTextureSet, i);
        return at + kSizes - kItemSizes;
    }
    return 0;
}

float Left(uint32_t controller) { return G<float>(controller + kHealthLeft) + G<float>(controller + kArmourLeft); }

// from the player to who did it, or against the way the hit went where no one is known to have
bool WayOf(uint32_t object, uint32_t contact, float (&way)[2]) {
    uint32_t from = R32(contact + kContactObject);
    if (from && G<uint8_t>(from + kObjectType) == kShot) {
        uint32_t data = R32(from + kObjectData), shooter = data ? R32(data + kShooter) : 0;
        if (shooter == object) return false;
        if (shooter) from = shooter;
    }
    for (int i = 0; i < 2; i++) {
        uint32_t axis = uint32_t(i) * 8;
        way[i] = from ? G<float>(from + kObjectPosition + axis) - G<float>(object + kObjectPosition + axis)
                      : -G<float>(contact + kContactWay + axis);
    }
    float length = std::hypot(way[0], way[1]);
    if (length < 0.05f) return false;
    way[0] /= length, way[1] /= length;
    return true;
}

void Remember(uint32_t player, uint32_t object, const float (&way)[2], float lost) {
    Marks& m = g_marks[player];
    if (m.object != object) m = {}, m.object = object;
    Hit* hit = &m.hits[0];
    for (Hit& h : m.hits) {
        if (!h.Over() && h.to[0] * way[0] + h.to[1] * way[1] > kSameWay) {
            hit = &h;
            break;
        }
        if (h.level < hit->level) hit = &h;
    }
    bool same = !hit->Over() && hit->to[0] * way[0] + hit->to[1] * way[1] > kSameWay;
    if (!same) *hit = {{way[0], way[1]}};
    hit->to[0] = way[0], hit->to[1] = way[1], hit->hold = kComes + kHolds;
    hit->strength = std::max(hit->strength, kWeakest + (1 - kWeakest) * std::min(lost / kHeavy, 1.0f));
}

void Advance(Hit& h, float passed) {
    for (int i = 0; i < 2; i++) h.way[i] += (h.to[i] - h.way[i]) * std::min(passed * kTurns, 1.0f);
    h.level = std::clamp(h.level + (h.hold > 0 ? passed / kComes : -passed / kFades), 0.0f, 1.0f);
    h.hold = std::max(h.hold - passed, 0.0f);
}

// how the light falls over the view, whatever its shape: an edge each side, and the corners half way round
Picture Glow(const Marks& m, uint32_t view) {
    Picture p;
    p.width = p.height = kSide;
    p.alpha.resize(size_t(kSide) * kSide);
    p.grey.assign(p.alpha.size(), 255);
    struct Light {
        float x, y, strength;
    };
    std::array<Light, std::tuple_size_v<decltype(m.hits)>> lights;
    size_t count = 0;
    for (const Hit& h : m.hits) {
        float side = 0, ahead = 0;  // the view's x goes to the left
        for (uint32_t i = 0; i < 2; i++) {
            side -= G<float>(view + kViewMatrix + i * 32) * h.way[i];
            ahead += G<float>(view + kViewMatrix + 8 + i * 32) * h.way[i];
        }
        float length = std::hypot(side, ahead);
        if (h.level > 0 && length > 0) lights[count++] = {side / length, -ahead / length, h.strength * Smooth(h.level)};
    }
    for (uint32_t i = 0; i < p.alpha.size(); i++) {
        float x = float(i % kSide) / (kSide - 1) * 2 - 1, y = float(i / kSide) / (kSide - 1) * 2 - 1;
        float out = std::sqrt(std::sqrt(x * x * x * x + y * y * y * y));
        float edge = Smooth((out - kInner) / (kOuter - kInner)), length = std::hypot(x, y), dark = 1;
        if (edge <= 0) continue;
        for (size_t k = 0; k < count; k++) {
            float near = (1 + (x * lights[k].x + y * lights[k].y) / length) / 2;
            dark *= 1 - edge * std::pow(near, kNarrow) * lights[k].strength;
        }
        p.alpha[i] = uint8_t(std::lround((1 - dark) * 255));
    }
    return p;
}

}  // namespace

// what touched a player, cdecl (object, controller, contact)
X86_EXTERN_FUNC(__imp__sub_000ADD00);
X86_FUNC(sub_000ADD00) {
    uint32_t object = R32(ctx.esp + 4), controller = R32(ctx.esp + 8), contact = R32(ctx.esp + 12);
    uint32_t player = 0;
    while (player < kPlayers && R32(kPlayerObjects + player * 4) != object) player++;
    if (!game::Opt().damage_marker || player == kPlayers || !object || !controller || !contact) {
        return __imp__sub_000ADD00(ctx, base);
    }
    float way[2], before = Left(controller);
    uint8_t sides = G<uint8_t>(controller + kGlowSides), left = G<uint8_t>(controller + kGlowLeft);
    bool known = WayOf(object, contact, way);  // the shot may be gone afterwards
    __imp__sub_000ADD00(ctx, base);
    float lost = before - Left(controller);
    if (!known || lost <= 0) return;
    Remember(player, object, way, lost);
    G<uint8_t>(controller + kGlowSides) = sides, G<uint8_t>(controller + kGlowLeft) = left;
}

void game::DrawDamageMarker(X86Context& ctx, uint32_t player) {
    if (!Opt().damage_marker || player >= kPlayers) return;
    Marks& m = g_marks[player];
    Clock::time_point now = Clock::now();
    float passed = std::min(std::chrono::duration<float>(now - m.last).count(), 0.1f);
    m.last = now;
    if (std::all_of(m.hits.begin(), m.hits.end(), [](const Hit& h) { return h.Over(); })) return;
    uint32_t object = R32(kPlayerObjects + player * 4);
    // a level that ends leaves its freed player there for a moment
    bool alive = object && object == m.object && G<uint8_t>(object + kObjectType) == kAlive;
    uint32_t controller = alive ? R32(object + kObjectData) : 0;
    if (!controller || G<float>(controller + kHealthLeft) <= 0) {
        m = {};
        return;
    }
    uint32_t view = R32(kViews + player * 4);
    if (G<uint8_t>(kPaused) || R32(controller + kRemoteCraft) || !view) return;
    uint32_t item = AnyTexture();
    if (!item) return;
    X86Context before = ctx;
    {
        for (Hit& h : m.hits) Advance(h, passed);
        uint32_t& texture = g_textures[player];
        if (texture) {
            game::FillGreyTexture(texture, Glow(m, view));
        } else {
            texture = game::MakeGreyTexture(Glow(m, view));
        }
        if (texture) {
            Painter p(ctx, item, view, kRed);
            p.Use(texture);
            p.FadeAll(kAlpha);
            p.Cover(kSide, kRed, 0.5f);
        }
    }
    EndSharp();
    ctx = before;
}
