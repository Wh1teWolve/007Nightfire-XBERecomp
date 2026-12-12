// Blood. The game has no blood sprite: its smoke (0x2000039) is drawn by adding light and the explosions' dark smoke
// (0x200001F) by taking it away, so no colour makes either look like blood. The blood is therefore made of the game's
// particles (0xCD140, which keeps their room, life and place in the draw order) but moved, lit and drawn here.
//
// A particle is an object of type 0x0E, its update 0xCD560 and its draw 0xDA750 (object, view), which turns its mesh
// to the view and draws it (0xDDE50). The mesh's material sets the texture (0xE4950), the blend (0xE5060: 0 over what
// is behind by alpha, 1 added, 2 taken away) and the alpha test's reference (0xE5650). For blood those three are
// answered with the blood's own texture, 0 and 1, and the mesh is drawn along the drop's path on screen, longer the
// faster it goes. The colour is the room's light (+0xDC, which 0x21110 fills) on the blood's red.
#include "game/blood.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

#include "common/guest_call.h"
#include "game/fpsfixes/step.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMakeParticle = 0xCD140;  // cdecl (room, position, velocity, 0, start, end, sprite, kind, colour,
                                             // end colour, life)
constexpr uint32_t kSprite = 0x2000039;
constexpr uint32_t kStill = 2;  // the kind the game only ages
constexpr uint32_t kWhite = 0xFFFFFFFF;

// the particle object
constexpr uint32_t kPosition = 0x24;
constexpr uint32_t kDrawnPosition = 0xA0;
constexpr uint32_t kMesh = 0xB4;
constexpr uint32_t kMeshArgument = 0xC8;
constexpr uint32_t kFlags = 0xCC;
constexpr uint32_t kHidden = 0x10;
constexpr uint32_t kState = 0xDA;  // byte
constexpr uint8_t kRemove = 1;     // freed on the next frame
constexpr uint32_t kType = 0xDB;   // byte
constexpr uint8_t kParticle = 0x0E;
constexpr uint32_t kLight = 0xDC;  // three bytes

constexpr uint32_t kViewAxes = 0x180;       // in the view: its right, up and forward, 0x10 apart
constexpr uint32_t kDrawMesh = 0xDDE50;     // cdecl (mesh, matrix, 0xC8's)
constexpr uint32_t kSetColour = 0xDDF00;    // cdecl (alpha, red, green, blue)
constexpr uint32_t kSetTexture = 0xE4950;   // cdecl (texture)
constexpr uint32_t kSetBlend = 0xE5060;     // cdecl (blend)
constexpr uint32_t kSetAlphaRef = 0xE5650;  // cdecl (reference)
constexpr uint32_t kTextureSet = 0x2C6F84;  // what each last set
constexpr uint32_t kBlendSet = 0x2C6F90;
constexpr uint32_t kAlphaRefSet = 0x2C6FA0;
constexpr uint32_t kDeviceSetTexture = 0x103EB0;  // D3DDevice_SetTexture (stage, texture)
constexpr uint32_t kBlendOver = 0;
constexpr uint32_t kLowAlphaRef = 1;
constexpr uint32_t kNone = 0xFFFFFFFF;

struct Vec {
    float x, y, z;
};
Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec operator*(Vec a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

uint32_t g_seed = 0x9E3779B9u;
float Unit() {  // 0 to 1
    g_seed = g_seed * 1664525u + 1013904223u;
    return float(g_seed >> 8) / float(1u << 24);
}
float Signed() { return Unit() * 2.0f - 1.0f; }
float Between(float a, float b) { return a + (b - a) * Unit(); }

// The look. Sizes are in metres, speeds in metres a second, lives in sixtieths.

constexpr float kGravity = 9.8f;
constexpr Vec kRed{150.0f, 8.0f, 6.0f};  // in full light
constexpr float kLeastLight = 0.32f;     // of it, so blood in a dark room still shows against black
constexpr float kMeshHalf = 1.0f;        // the sprite's mesh, from its middle to its edge

enum Picture { kDropPicture, kBurstPicture, kBurstPicture2, kPictures };

struct Blood {
    Vec velocity;
    float drag;     // a second
    float gravity;  // m/s2
    float start, end;  // half width
    float trail;    // seconds of its path a drop is long
    float life;
    float age;
    float roll;     // bursts
    float shade;
    Picture picture;
};
std::unordered_map<uint32_t, Blood> g_blood;  // by particle

// pictures: alpha the shape, with a hard wet edge, and grey the light on it

using Texels = std::vector<uint32_t>;

float Smooth(float a, float b, float x) {
    float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

uint32_t Texel(float alpha, float grey) {
    uint32_t a = uint32_t(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
    uint32_t g = uint32_t(std::clamp(grey, 0.0f, 1.0f) * 255.0f);
    return a << 24 | g << 16 | g << 8 | g;
}

// a drop in flight, its head at the top and its tail thinning out behind
Texels DropTexels(uint32_t w, uint32_t h) {
    Texels out(w * h);
    for (uint32_t y = 0; y < h; y++) {
        for (uint32_t x = 0; x < w; x++) {
            float u = (float(x) + 0.5f) / float(w) * 2.0f - 1.0f;
            float v = (float(y) + 0.5f) / float(h);
            constexpr float kHead = 0.2f;
            float half = v < kHead ? std::sqrt(std::max(0.0f, 1.0f - (1.0f - v / kHead) * (1.0f - v / kHead)))
                                   : std::pow(1.0f - (v - kHead) / (1.0f - kHead), 0.8f);
            half *= 0.8f * (1.0f + 0.12f * std::sin(v * 23.0f));
            float edge = half > 0.02f ? std::abs(u + 0.06f * std::sin(v * 9.0f)) / half : 2.0f;
            float alpha = 1.0f - Smooth(0.7f, 1.0f, edge);
            if (v < 0.02f || v > 0.98f) alpha = 0.0f;
            out[y * w + x] = Texel(alpha, 0.62f + 0.3f * (1.0f - edge));
        }
    }
    return out;
}

// a splash seen from in front: a small torn middle, threads and spatter
Texels BurstTexels(uint32_t size, uint32_t seed) {
    uint32_t kept = g_seed;
    g_seed = seed;
    struct Blob {
        float x, y, r;
    };
    std::vector<Blob> blobs;
    constexpr float kTurn = 6.2831853f;
    for (int i = 0; i < 12; i++) {
        float a = Unit() * kTurn, d = Between(0.0f, 0.2f);
        blobs.push_back({std::cos(a) * d, std::sin(a) * d, Between(0.03f, 0.075f)});
    }
    // threads thrown outwards, broken into beads as they thin
    for (int i = 0; i < 34; i++) {
        float a = Unit() * kTurn, from = Between(0.08f, 0.35f), r = Between(0.012f, 0.032f);
        float reach = from + Between(0.12f, 0.6f) * Unit() + 0.05f;
        for (float d = from; d < std::min(reach, 0.93f); d += r * 0.8f) {
            float t = (d - from) / (reach - from);
            float bead = 0.75f + 0.45f * std::sin(d * 60.0f + a * 7.0f);
            blobs.push_back({std::cos(a) * d, std::sin(a) * d, r * (1.0f - 0.6f * t) * bead});
        }
    }
    for (int i = 0; i < 170; i++) {  // spatter, finer and sparser outwards
        float a = Unit() * kTurn, d = 0.12f + 0.82f * Unit() * Unit();
        blobs.push_back({std::cos(a) * d, std::sin(a) * d, Between(0.008f, 0.026f) * (1.15f - d * 0.6f)});
    }
    Texels out(size * size);
    for (uint32_t y = 0; y < size; y++) {
        for (uint32_t x = 0; x < size; x++) {
            float u = (float(x) + 0.5f) / float(size) * 2.0f - 1.0f;
            float v = (float(y) + 0.5f) / float(size) * 2.0f - 1.0f;
            float field = 0.0f;
            for (const Blob& b : blobs) {
                float d2 = ((u - b.x) * (u - b.x) + (v - b.y) * (v - b.y)) / (b.r * b.r);
                if (d2 < 4.0f) field += (1.0f - d2 / 4.0f) * (1.0f - d2 / 4.0f);
            }
            float alpha = Smooth(0.42f, 0.72f, field);
            if (u * u + v * v > 0.96f) alpha = 0.0f;
            // thin at its edge, dark where it is thick, with a broken sheen
            float sheen = 0.5f + 0.5f * std::sin(u * 17.0f + 3.0f * std::sin(v * 11.0f)) * std::sin(v * 19.0f);
            out[y * size + x] = Texel(alpha, 0.92f - 0.3f * Smooth(0.6f, 2.6f, field) + 0.14f * sheen * sheen);
        }
    }
    g_seed = kept;
    return out;
}

// half the size, the grey weighed by alpha
Texels Halve(const Texels& in, uint32_t w, uint32_t h) {
    uint32_t ow = std::max(w / 2, 1u), oh = std::max(h / 2, 1u);
    Texels out(ow * oh);
    for (uint32_t y = 0; y < oh; y++) {
        for (uint32_t x = 0; x < ow; x++) {
            uint32_t alpha = 0, grey = 0, plain = 0;
            for (uint32_t i = 0; i < 4; i++) {
                uint32_t t = in[std::min(y * 2 + i / 2, h - 1) * w + std::min(x * 2 + i % 2, w - 1)];
                alpha += t >> 24;
                grey += (t >> 24) * (t & 0xFF);
                plain += t & 0xFF;
            }
            uint32_t g = alpha ? grey / alpha : plain / 4;
            out[y * ow + x] = alpha / 4 << 24 | g << 16 | g << 8 | g;
        }
    }
    return out;
}

// where the console keeps a texel: the bits of x and y interleaved, x first, the longer side's last bits on top
uint32_t Swizzled(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    uint32_t out = 0;
    int bit = 0;
    for (uint32_t b = 1; b < w || b < h; b <<= 1) {
        if (b < w) out |= (x & b ? 1u : 0u) << bit++;
        if (b < h) out |= (y & b ? 1u : 0u) << bit++;
    }
    return out;
}

uint32_t Log2(uint32_t v) {
    uint32_t n = 0;
    while (v >>= 1) n++;
    return n;
}

// a D3DTexture of the console's: Common, Data, Lock, Format, Size
uint32_t MakeTexture(Texels texels, uint32_t w, uint32_t h) {
    constexpr uint32_t kOwnedTexture = 0x00040001;  // a texture, one reference
    constexpr uint32_t kArgb2D = 0x00000629;        // A8R8G8B8, two dimensions
    constexpr uint32_t kPageSize = 0x1000;
    uint32_t levels = Log2(std::max(w, h)) + 1;
    uint32_t bytes = 0;
    for (uint32_t l = 0; l < levels; l++) bytes += std::max(w >> l, 1u) * std::max(h >> l, 1u) * 4;
    uint32_t data = mem::AllocContiguous(bytes, 0, 0xFFFFFFFF, kPageSize);
    if (!data) return 0;
    uint32_t header = mem::AllocSystem(20);
    kernel::W32(header, kOwnedTexture);
    kernel::W32(header + 4, mem::PhysicalFromVirtual(data));
    kernel::W32(header + 8, 0);
    kernel::W32(header + 12, kArgb2D | levels << 16 | Log2(w) << 20 | Log2(h) << 24);
    kernel::W32(header + 16, 0);
    uint32_t at = data;
    for (uint32_t l = 0; l < levels; l++) {
        for (uint32_t y = 0; y < h; y++) {
            for (uint32_t x = 0; x < w; x++) kernel::W32(at + Swizzled(x, y, w, h) * 4, texels[y * w + x]);
        }
        at += w * h * 4;
        texels = Halve(texels, w, h);
        w = std::max(w / 2, 1u);
        h = std::max(h / 2, 1u);
    }
    return header;
}

uint32_t TextureOf(Picture picture) {
    static const std::array<uint32_t, kPictures> textures = {
        MakeTexture(DropTexels(32, 128), 32, 128),
        MakeTexture(BurstTexels(256, 0x1234567u), 256, 256),
        MakeTexture(BurstTexels(256, 0x89ABCDEu), 256, 256),
    };
    return textures[picture];
}

// what the material asked for while blood is drawn
struct Drawing {
    uint32_t texture = 0;  // the blood's, 0 when none is drawn
    uint32_t blend = kNone;
    uint32_t alpha_ref = kNone;
};
Drawing g_drawing;

void Spawn(X86Context& ctx, uint32_t room, Vec at, const Blood& blood) {
    static const uint32_t scratch = mem::AllocSystem(sizeof(Vec) * 2);
    G<Vec>(scratch) = at;
    G<Vec>(scratch + uint32_t(sizeof(Vec))) = {0.0f, 0.0f, 0.0f};
    uint32_t size = game::Bits(blood.end / kMeshHalf);
    uint32_t particle =
        kernel::CallGuest(ctx, kMakeParticle,
                          {room, scratch, scratch + uint32_t(sizeof(Vec)), 0, size, size, kSprite, kStill, kWhite,
                           kWhite, uint32_t(blood.life)});
    if (particle) g_blood[particle] = blood;
}

void SpawnBurst(X86Context& ctx, uint32_t room, Vec at, Vec velocity, float end, float life) {
    Spawn(ctx, room, at,
          {.velocity = velocity, .drag = 7.0f, .gravity = 2.0f, .start = end * 0.3f, .end = end, .trail = 0.0f,
           .life = life, .age = 0.0f, .roll = Unit() * 6.2831853f, .shade = Between(0.75f, 0.95f),
           .picture = Unit() < 0.5f ? kBurstPicture : kBurstPicture2});
}

void SpawnDrops(X86Context& ctx, uint32_t room, Vec at, Vec along, int count, float slow, float fast, float spread,
                float lift) {
    for (int i = 0; i < count; i++) {
        float speed = Between(slow, fast);
        Vec aside{Signed(), Signed(), Signed()};
        float width = 0.004f + 0.008f * Unit() * Unit();
        Spawn(ctx, room, at,
              {.velocity = along * speed + aside * (spread * speed) + Vec{0.0f, lift * Unit(), 0.0f}, .drag = 2.2f,
               .gravity = kGravity, .start = width, .end = width * 0.6f, .trail = 0.022f, .life = Between(14.0f, 26.0f),
               .age = 0.0f, .roll = 0.0f, .shade = Between(0.7f, 1.0f), .picture = kDropPicture});
    }
}

void DrawBlood(X86Context& ctx, uint32_t object, uint32_t view, const Blood& b) {
    uint32_t texture = TextureOf(b.picture);
    if (!texture) return;
    Vec right = G<Vec>(view + kViewAxes);
    Vec up = G<Vec>(view + kViewAxes + 0x10);
    Vec forward = G<Vec>(view + kViewAxes + 0x20);
    float t = std::clamp(b.age / b.life, 0.0f, 1.0f);
    // out at once, then slower
    float width = b.start + (b.end - b.start) * (1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t));
    float length = width;
    float c = std::cos(b.roll), s = std::sin(b.roll);
    if (b.trail > 0.0f) {
        float x = Dot(b.velocity, right), y = Dot(b.velocity, up);
        float speed = std::sqrt(x * x + y * y);
        if (speed > 1e-3f) {
            c = y / speed;
            s = -x / speed;
        }
        length = width + speed * b.trail * 0.5f;
    }
    Vec across = (right * c + up * s) * (width / kMeshHalf);
    Vec along = (up * c + right * -s) * (length / kMeshHalf);
    static const uint32_t matrix = mem::AllocSystem(0x40);
    G<Vec>(matrix) = across;
    G<Vec>(matrix + 0x10) = along;
    G<Vec>(matrix + 0x20) = forward * (width / kMeshHalf);
    G<Vec>(matrix + 0x30) = G<Vec>(object + kDrawnPosition);

    float alpha = 1.0f - Smooth(0.7f, 1.0f, t);
    // how bright the room is, not its tint: a blue night would leave the red black
    float light = float(G<uint8_t>(object + kLight) + G<uint8_t>(object + kLight + 1) + G<uint8_t>(object + kLight + 2));
    Vec lit = kRed * (std::max(light / (3.0f * 255.0f), kLeastLight) * b.shade);
    kernel::CallGuest(ctx, kSetColour,
                      {uint32_t(alpha * 255.0f), uint32_t(lit.x), uint32_t(lit.y), uint32_t(lit.z)});

    uint32_t blend = R32(kBlendSet), alpha_ref = R32(kAlphaRefSet);
    kernel::CallGuest(ctx, kSetBlend, {kBlendOver});
    kernel::CallGuest(ctx, kSetAlphaRef, {kLowAlphaRef});
    g_drawing = {.texture = texture};
    kernel::CallGuest(ctx, kDrawMesh, {R32(object + kMesh), matrix, R32(object + kMeshArgument)});
    Drawing asked = g_drawing;
    g_drawing = {};
    // the next draws find what this mesh's material would have left
    kernel::CallGuest(ctx, kSetBlend, {asked.blend != kNone ? asked.blend : blend});
    kernel::CallGuest(ctx, kSetAlphaRef, {asked.alpha_ref != kNone ? asked.alpha_ref : alpha_ref});
    kernel::W32(kTextureSet, kNone);
}

}  // namespace

void game::SprayBlood(X86Context& ctx, uint32_t room, const float at[3], const float n[3], bool body) {
    constexpr size_t kPlenty = 110;  // on screen at once: a shotgun's pellets share them
    if (!room) return;
    // a level's start frees the last one's particles and counts its frames from 1
    static uint32_t last_frame = 0;
    uint32_t frame = R32(game::kFrameCount);
    if (frame < last_frame) g_blood.clear();
    last_frame = frame;
    Vec p{at[0], at[1], at[2]}, out{n[0], n[1], n[2]};
    int share = g_blood.size() > kPlenty ? 3 : 1;
    SpawnBurst(ctx, room, p + out * 0.04f, out * 1.6f, Between(0.13f, 0.18f), 9.0f);
    if (body) {
        SpawnDrops(ctx, room, p, out, 18 / share, 1.5f, 5.5f, 0.4f, 0.6f);
        return;
    }
    SpawnDrops(ctx, room, p, out, 12 / share, 1.5f, 5.5f, 0.55f, 1.0f);
    Vec in = out * -1.0f;
    SpawnBurst(ctx, room, p + in * 0.3f, in * 3.0f, Between(0.17f, 0.23f), 11.0f);
    SpawnDrops(ctx, room, p + in * 0.25f, in, 11 / share, 3.5f, 9.0f, 0.3f, 1.0f);
}

// makes a particle: whatever was at its address is gone
X86_EXTERN_FUNC(__imp__sub_000CD140);
X86_FUNC(sub_000CD140) {
    __imp__sub_000CD140(ctx, base);
    if (!g_blood.empty()) g_blood.erase(ctx.eax);
}

// a particle's update, cdecl (object)
X86_EXTERN_FUNC(__imp__sub_000CD560);
X86_FUNC(sub_000CD560) {
    uint32_t object = R32(ctx.esp + 4);
    __imp__sub_000CD560(ctx, base);
    auto it = g_blood.find(object);
    if (it == g_blood.end()) return;
    Blood& b = it->second;
    float dt = G<float>(game::kFrameTime);
    b.age += G<float>(game::kStepScale);
    if (b.age >= b.life) {
        G<uint32_t>(object + kFlags) |= kHidden;
        G<uint8_t>(object + kState) |= kRemove;
        g_blood.erase(it);
        return;
    }
    b.velocity = b.velocity * std::exp(-b.drag * dt);
    b.velocity.y -= b.gravity * dt;
    G<Vec>(object + kPosition) = G<Vec>(object + kPosition) + b.velocity * dt;
}

bool game::DrawBloodParticle(X86Context& ctx, uint32_t object, uint32_t view) {
    if (g_blood.empty()) return false;
    auto it = g_blood.find(object);
    if (it == g_blood.end() || G<uint8_t>(object + kType) != kParticle) return false;
    DrawBlood(ctx, object, view, it->second);
    return true;
}

X86_EXTERN_FUNC(__imp__sub_000E4950);
X86_FUNC(sub_000E4950) {
    __imp__sub_000E4950(ctx, base);
    if (g_drawing.texture) kernel::CallGuest(ctx, kDeviceSetTexture, {0, g_drawing.texture});
}

X86_EXTERN_FUNC(__imp__sub_000E5060);
X86_FUNC(sub_000E5060) {
    if (g_drawing.texture) {
        g_drawing.blend = R32(ctx.esp + 4);
        kernel::Return(ctx, ctx.eax, 0);
        return;
    }
    __imp__sub_000E5060(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_000E5650);
X86_FUNC(sub_000E5650) {
    if (g_drawing.texture) {
        g_drawing.alpha_ref = R32(ctx.esp + 4);
        kernel::Return(ctx, ctx.eax, 0);
        return;
    }
    __imp__sub_000E5650(ctx, base);
}
