#include "game/data_drive.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <string_view>
#include <vector>

#include "common/save_keep.h"
#include "core/log.h"
#include "d3d/surfaces.h"
#include "game/pc_guns.h"
#include "game/pc_model.h"
#include "game/play_clock.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;
using pcmodel::kHeader;
using pcmodel::kVertexSize;

constexpr uint32_t kMeshes = 0x2A0E68, kTableSize = 0x800;
constexpr uint32_t kCount = 0x08, kIndexCount = 0x0C, kGroupCount = 0x10, kTriangleCount = 0x14, kName = 0x2C;
constexpr uint32_t kGroupSize = 12;
constexpr std::string_view kPickup = "Esponage-Blueprint";
constexpr uint32_t kPickupCount = 110, kPickupIndices = 127, kPickupGroups = 2;

// the case as the HUD's icon draws it, a square with round corners and its top right one cut off: its sides in the
// icon's units (the case spans 0.3 to 15.7 of them, y down) and in metres, how deep, and where it stands (the game's
// picture spans 0.16 to 1.36 up)
constexpr float kIconFrom = 0.3f, kIconSpan = 15.4f, kRound = 2.6f, kCut = 3.4f;  // the top right corner cut off
constexpr float kSide = 0.50f, kDeep = 0.07f, kMiddle = 0.76f;
constexpr float kBevel = 0.4f;    // the faces' edges bevelled, in the icon's units, as far in as down
constexpr float kRaised = 0.008f; // the block stands this far off the face, in metres
// the connector's pins along the bottom edge, in the icon's units across: the first's left, each one's width and the
// step to the next; how far they stand out below and how deep they are, in metres
constexpr int kPins = 9;
constexpr float kPinFrom = 3.6f, kPinWide = 0.5f, kPinStep = 1.0f, kPinOut = 0.012f, kPinDeep = 0.036f;
// the block, as the icon's pale one: across, its top and the round of its top corners, down to the bevel at the bottom
constexpr float kBlockLeft = 3.0f, kBlockRight = 13.0f, kBlockTop = 8.6f, kBlockRound = 1.2f, kBottom = 15.7f - kBevel;
constexpr uint32_t kCaseColour = 0xFF808080, kLightColour = 0xFF808080;
// turning and rising
constexpr float kTurn = 1.6f;                     // radians a second
constexpr float kBob = 0.04f, kBobSpeed = 2.2f;   // metres, radians a second
constexpr float kApart = 0.7f;                    // each one turns a little out of step with the others, by its place
// the glow: how far out it reaches past the case (the icon's units), its colour where it starts, its group's flags (as
// the game's own glow round the disc has), and its pulse: how much it grows and how fast
constexpr float kGlowOut = 3.6f;
constexpr uint32_t kGlowColour = 0x50FFC850, kGlowFlags = 0x1E8;
constexpr float kPulse = 0.10f, kPulseSpeed = 3.0f;  // a share of its size, radians a second

float AcrossOf(float x) { return (x - 8) / kIconSpan * kSide; }
float UpOf(float y) { return kMiddle + (8 - y) / kIconSpan * kSide; }

// Pictures

constexpr uint32_t kCaseSide = 128, kLightSide = 16;

struct Rgb {
    float r, g, b;
};

Rgb Mix(Rgb a, Rgb b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }

uint32_t Noise(uint32_t x) {
    x = (x ^ 61u) ^ (x >> 16);
    x *= 9u;
    x ^= x >> 4;
    x *= 0x27D4EB2Du;
    return x ^ (x >> 15);
}

// signed distance to a box with round corners; below 0 inside
float Box(float x, float y, float x0, float y0, float x1, float y1, float round) {
    float qx = std::fabs(x - (x0 + x1) / 2) - ((x1 - x0) / 2 - round);
    float qy = std::fabs(y - (y0 + y1) / 2) - ((y1 - y0) / 2 - round);
    return std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - round;
}

// the case's face, in the icon's units: gold brushed across, a darker rim, darker below, and the light's dark bed
Rgb CaseAt(float x, float y, uint32_t row) {
    const Rgb rim{122, 88, 30}, top{224, 180, 86}, bottom{176, 130, 46}, bed{38, 32, 22};
    float brushed = float(Noise(row) % 13) - 6;
    Rgb face = Mix(top, bottom, std::clamp((y - 1) / 14, 0.0f, 1.0f));
    face = {face.r + brushed, face.g + brushed, face.b + brushed * 0.6f};
    auto cover = [](float d) { return std::clamp(0.5f - d / 0.12f, 0.0f, 1.0f); };
    auto corner = [&](float out, float cut) { return std::max(out, ((x - y) - (16 - cut)) / std::sqrt(2.0f)); };
    float body = corner(Box(x, y, kIconFrom, kIconFrom, kIconFrom + kIconSpan, kIconFrom + kIconSpan, kRound), kCut);
    Rgb c = Mix(rim, face, cover(corner(Box(x, y, 1.1f, 1.1f, 14.9f, 14.9f, 1.9f), kCut + 1.1f)));
    return Mix(c, bed, cover(std::max(Box(x, y, kBlockLeft - 0.3f, kBlockTop - 0.3f, kBlockRight + 0.3f, 20, kBlockRound + 0.3f), body)));
}

// the block's darker gold, lighter at its edges as the icon's pale block is
Rgb LightAt(float across) {
    float middle = 1 - std::fabs(across * 2 - 1);
    return Mix(Rgb{206, 152, 58}, Rgb{150, 106, 34}, std::min(middle * 4, 1.0f));
}

uint16_t To565(Rgb c) {
    auto bits = [](float v, int count) { return uint16_t(std::clamp(std::lround(v / 255 * float((1 << count) - 1)), 0L, long((1 << count) - 1))); };
    return uint16_t(bits(c.r, 5) << 11 | bits(c.g, 6) << 5 | bits(c.b, 5));
}

Rgb From565(uint16_t v) {
    return {float(v >> 11) * 255 / 31, float(v >> 5 & 63) * 255 / 63, float(v & 31) * 255 / 31};
}

// DXT1 of a picture, then of each half sized one down to 4 texels across
std::vector<uint8_t> Dxt1(std::vector<Rgb> px, uint32_t side) {
    std::vector<uint8_t> out;
    for (uint32_t s = side;; s /= 2) {
        for (uint32_t by = 0; by < s; by += 4) {
            for (uint32_t bx = 0; bx < s; bx += 4) {
                Rgb block[16];
                for (uint32_t i = 0; i < 16; i++) block[i] = px[(by + i / 4) * s + bx + i % 4];
                auto luma = [](Rgb c) { return c.r * 0.299f + c.g * 0.587f + c.b * 0.114f; };
                auto [lo, hi] = std::minmax_element(block, block + 16, [&](Rgb a, Rgb b) { return luma(a) < luma(b); });
                uint16_t c0 = To565(*hi), c1 = To565(*lo);
                if (c0 < c1) std::swap(c0, c1);
                Rgb a = From565(c0), b = From565(c1);
                Rgb palette[4] = {a, b, Mix(a, b, 1.0f / 3), Mix(a, b, 2.0f / 3)};
                uint32_t bits = 0;
                for (uint32_t i = 0; i < 16 && c0 != c1; i++) {
                    float best = 1e9f;
                    for (uint32_t k = 0; k < 4; k++) {
                        float dr = block[i].r - palette[k].r, dg = block[i].g - palette[k].g, db = block[i].b - palette[k].b;
                        float d = dr * dr + dg * dg + db * db;
                        if (d < best) {
                            best = d;
                            bits = (bits & ~(3u << (2 * i))) | k << (2 * i);
                        }
                    }
                }
                uint8_t bytes[8];
                std::memcpy(bytes, &c0, 2);
                std::memcpy(bytes + 2, &c1, 2);
                std::memcpy(bytes + 4, &bits, 4);
                out.insert(out.end(), bytes, bytes + 8);
            }
        }
        if (s <= 4) return out;
        std::vector<Rgb> half(size_t(s / 2) * (s / 2));
        for (uint32_t y = 0; y < s / 2; y++)
            for (uint32_t x = 0; x < s / 2; x++) {
                Rgb sum{0, 0, 0};
                for (uint32_t k = 0; k < 4; k++) {
                    Rgb c = px[(y * 2 + k / 2) * s + x * 2 + k % 2];
                    sum = {sum.r + c.r / 4, sum.g + c.g / 4, sum.b + c.b / 4};
                }
                half[y * (s / 2) + x] = sum;
            }
        px = std::move(half);
    }
}

pcmodel::Texture CasePicture() {
    std::vector<Rgb> px(size_t(kCaseSide) * kCaseSide);
    constexpr int kSamples = 3;  // a side, for smooth edges
    for (uint32_t y = 0; y < kCaseSide; y++)
        for (uint32_t x = 0; x < kCaseSide; x++) {
            Rgb sum{0, 0, 0};
            for (int s = 0; s < kSamples * kSamples; s++) {
                float fx = kIconFrom + (float(x) + (float(s % kSamples) + 0.5f) / kSamples) / kCaseSide * kIconSpan;
                float fy = kIconFrom + (float(y) + (float(s / kSamples) + 0.5f) / kSamples) / kCaseSide * kIconSpan;
                Rgb c = CaseAt(fx, fy, y);
                sum = {sum.r + c.r, sum.g + c.g, sum.b + c.b};
            }
            constexpr float kAll = kSamples * kSamples;
            px[y * kCaseSide + x] = {sum.r / kAll, sum.g / kAll, sum.b / kAll};
        }
    return {kCaseSide, kCaseSide, Dxt1(std::move(px), kCaseSide)};
}

pcmodel::Texture LightPicture() {
    std::vector<Rgb> px(size_t(kLightSide) * kLightSide);
    for (uint32_t y = 0; y < kLightSide; y++)
        for (uint32_t x = 0; x < kLightSide; x++) px[y * kLightSide + x] = LightAt((float(x) + 0.5f) / kLightSide);
    return {kLightSide, kLightSide, Dxt1(std::move(px), kLightSide)};
}

// Shape

struct Corner {
    float at[3];
    float out[3];  // the face's normal
    float u, v;
    uint32_t colour = 0;  // its own, over its group's
};

// the game's normals point into the model; 11, 11 and 10 bits
uint32_t Pack(const float (&n)[3]) {
    auto bits = [](float v, int count) { return uint32_t(std::lround(-v * float((1 << (count - 1)) - 1))) & ((1u << count) - 1); };
    return bits(n[0], 11) | bits(n[1], 11) << 11 | bits(n[2], 10) << 22;
}

struct Part {
    std::vector<Corner> corners;
    std::vector<std::array<uint16_t, 3>> triangles;

    // a flat face of four corners in turn round it, either way
    void Quad(const Corner& a, const Corner& b, const Corner& c, const Corner& d) {
        auto at = uint16_t(corners.size());
        corners.insert(corners.end(), {a, b, c, d});
        triangles.push_back({at, uint16_t(at + 1), uint16_t(at + 2)});
        triangles.push_back({at, uint16_t(at + 2), uint16_t(at + 3)});
    }
    void Fan(const std::vector<Corner>& round) {
        auto at = uint16_t(corners.size());
        corners.insert(corners.end(), round.begin(), round.end());
        for (uint16_t i = 1; i + 1 < round.size(); i++) triangles.push_back({at, uint16_t(at + i), uint16_t(at + i + 1)});
    }
};

// a round cornered outline in the icon's units, in turn round it; the bottom corners square when asked
std::vector<std::array<float, 2>> Outline(float x0, float y0, float x1, float y1, float round, bool square_bottom) {
    constexpr int kSteps = 8;
    constexpr float kQuarter = 1.5707963f;
    std::vector<std::array<float, 2>> out;
    const float centres[4][2] = {{x0 + round, y0 + round}, {x0 + round, y1 - round}, {x1 - round, y1 - round}, {x1 - round, y0 + round}};
    const float starts[4] = {kQuarter, 2 * kQuarter, 3 * kQuarter, 0};  // y down: top left, bottom left, bottom right, top right
    for (int k = 0; k < 4; k++) {
        if (square_bottom && (k == 1 || k == 2)) {
            out.push_back({k == 1 ? x0 : x1, y1});
            continue;
        }
        for (int i = 0; i <= kSteps; i++) {
            float t = starts[k] + kQuarter * float(i) / kSteps;
            out.push_back({centres[k][0] + round * std::cos(t), centres[k][1] - round * std::sin(t)});
        }
    }
    return out;
}

// the outline less what lies past the top right corner's cut (x - y above 16 - kCut), in turn round it as before
std::vector<std::array<float, 2>> Cut(const std::vector<std::array<float, 2>>& round) {
    std::vector<std::array<float, 2>> out;
    auto past = [](const std::array<float, 2>& q) { return q[0] - q[1] - (16 - kCut); };
    for (size_t i = 0; i < round.size(); i++) {
        const auto& s = round[i];
        const auto& e = round[(i + 1) % round.size()];
        if (past(s) <= 0) out.push_back(s);
        if ((past(s) <= 0) != (past(e) <= 0)) {
            float t = past(s) / (past(s) - past(e));
            out.push_back({s[0] + (e[0] - s[0]) * t, s[1] + (e[1] - s[1]) * t});
        }
    }
    return out;
}

// an outline in the icon's units drawn in by this much all round, corner by corner
std::vector<std::array<float, 2>> Inset(const std::vector<std::array<float, 2>>& round, float by) {
    float cx = 0, cy = 0;
    for (const auto& q : round) cx += q[0] / float(round.size()), cy += q[1] / float(round.size());
    auto outward = [&](const std::array<float, 2>& s, const std::array<float, 2>& e) {
        float nx = e[1] - s[1], ny = -(e[0] - s[0]), len = std::hypot(nx, ny);
        if (len <= 0) return std::array<float, 2>{0, 0};
        nx /= len, ny /= len;
        if (nx * ((s[0] + e[0]) / 2 - cx) + ny * ((s[1] + e[1]) / 2 - cy) < 0) nx = -nx, ny = -ny;
        return std::array<float, 2>{nx, ny};
    };
    std::vector<std::array<float, 2>> out;
    const size_t n = round.size();
    for (size_t i = 0; i < n; i++) {
        auto a = outward(round[(i + n - 1) % n], round[i]), b = outward(round[i], round[(i + 1) % n]);
        float mx = a[0] + b[0], my = a[1] + b[1], dot = 1 + a[0] * b[0] + a[1] * b[1];
        if (dot < 0.1f) dot = 1, mx = b[0], my = b[1];
        out.push_back({round[i][0] - mx / dot * by, round[i][1] - my / dot * by});
    }
    return out;
}

float Metres(float icon) { return icon / kIconSpan * kSide; }

// a prism of an outline's: its two ends' outlines (in the icon's units) and depths, the band between them; the
// normals leaning out by how far the band goes in
void Band(Part& p, const std::vector<std::array<float, 2>>& from, float z0, const std::vector<std::array<float, 2>>& to, float z1,
          float u, float v) {
    const size_t n = from.size();
    for (size_t i = 0; i < n; i++) {
        size_t k = (i + 1) % n;
        float sx = AcrossOf(from[i][0]), sy = UpOf(from[i][1]), ex = AcrossOf(from[k][0]), ey = UpOf(from[k][1]);
        float nx = ey - sy, ny = -(ex - sx), len = std::hypot(nx, ny);
        if (len <= 0) continue;
        nx /= len, ny /= len;
        if (nx * (sx + ex) + ny * (sy + ey - 2 * kMiddle) < 0) nx = -nx, ny = -ny;
        float in = std::hypot(AcrossOf(to[i][0]) - sx, UpOf(to[i][1]) - sy), along = std::fabs(z1 - z0);
        float nz = in > 0 ? (z1 > z0 ? 1.0f : -1.0f) * in / std::hypot(in, along) : 0, flat = std::sqrt(1 - nz * nz);
        auto corner = [&](const std::array<float, 2>& q, float z) { return Corner{{AcrossOf(q[0]), UpOf(q[1]), z}, {nx * flat, ny * flat, nz}, u, v}; };
        p.Quad(corner(from[i], z0), corner(from[k], z0), corner(to[k], z1), corner(to[i], z1));
    }
}

// The case: its front and its back (the front seen through it), each with a bevel round it, and its edge all round,
// a patch of the rim
Part CaseShape() {
    const float b = kDeep / 2, inner = b - Metres(kBevel);
    const auto round = Cut(Outline(kIconFrom, kIconFrom, kIconFrom + kIconSpan, kIconFrom + kIconSpan, kRound, false));
    const auto face = Inset(round, kBevel);
    const float rim_u = 0.4f / kIconSpan, rim_v = 0.5f;
    Part p;
    for (float side : {1.0f, -1.0f}) {
        std::vector<Corner> cap;
        for (const auto& q : face)
            cap.push_back({{AcrossOf(q[0]), UpOf(q[1]), side * b}, {0, 0, side}, (q[0] - kIconFrom) / kIconSpan, (q[1] - kIconFrom) / kIconSpan});
        p.Fan(cap);
        Band(p, round, side * inner, face, side * b, rim_u, rim_v);
    }
    Band(p, round, inner, round, -inner, rim_u, rim_v);
    return p;
}

// the block: the icon's pale block raised off the front and the back, and the pins below, in a darker gold that shines a little by itself
Part LightShape() {
    const auto block = Outline(kBlockLeft, kBlockTop, kBlockRight, kBottom, kBlockRound, true);
    const float b = kDeep / 2;
    Part p;
    for (float side : {1.0f, -1.0f}) {
        std::vector<Corner> cap;
        for (const auto& q : block)
            cap.push_back({{AcrossOf(q[0]), UpOf(q[1]), side * (b + kRaised)}, {0, 0, side}, (q[0] - kBlockLeft) / (kBlockRight - kBlockLeft), 0.5f});
        p.Fan(cap);
        Band(p, block, side * (b - 0.002f), block, side * (b + kRaised), 0.02f, 0.5f);
    }
    // the pins: a box each, standing out of the bottom edge, its top inside the case
    const float top = UpOf(15.7f) + 0.004f, low = UpOf(15.7f) - kPinOut, z = kPinDeep / 2;
    for (int k = 0; k < kPins; k++) {
        float x0 = AcrossOf(kPinFrom + k * kPinStep), x1 = AcrossOf(kPinFrom + k * kPinStep + kPinWide);
        auto corner = [&](float x, float y, float zz, float nx, float ny, float nz) { return Corner{{x, y, zz}, {nx, ny, nz}, 0.02f, 0.5f}; };
        for (float side : {1.0f, -1.0f}) {
            p.Quad(corner(x0, low, side * z, 0, 0, side), corner(x1, low, side * z, 0, 0, side), corner(x1, top, side * z, 0, 0, side),
                   corner(x0, top, side * z, 0, 0, side));
            float x = side > 0 ? x1 : x0;
            p.Quad(corner(x, low, z, side, 0, 0), corner(x, low, -z, side, 0, 0), corner(x, top, -z, side, 0, 0), corner(x, top, z, side, 0, 0));
        }
        p.Quad(corner(x0, low, z, 0, -1, 0), corner(x1, low, z, 0, -1, 0), corner(x1, low, -z, 0, -1, 0), corner(x0, low, -z, 0, -1, 0));
    }
    return p;
}

// the glow: a ring in the case's middle from its edge outwards, its colour fading to nothing at the outside, both
// ways round so it shows from either side
Part GlowShape() {
    const auto round = Cut(Outline(kIconFrom, kIconFrom, kIconFrom + kIconSpan, kIconFrom + kIconSpan, kRound, false));
    const auto out = Inset(round, -kGlowOut);
    const uint32_t clear = kGlowColour & 0x00FFFFFF;
    Part p;
    const size_t n = round.size();
    for (float side : {1.0f, -1.0f}) {
        for (size_t i = 0; i < n; i++) {
            size_t k = (i + 1) % n;
            auto corner = [&](const std::array<float, 2>& q, uint32_t colour) {
                return Corner{{AcrossOf(q[0]), UpOf(q[1]), 0}, {0, 0, side}, 0.5f, 0.5f, colour};
            };
            p.Quad(corner(round[i], kGlowColour), corner(round[k], kGlowColour), corner(out[k], clear), corner(out[i], clear));
        }
    }
    return p;
}

pcmodel::Texture WhitePicture() {
    std::vector<Rgb> px(16, Rgb{255, 255, 255});
    return {4, 4, Dxt1(std::move(px), 4)};
}

// one strip of separate triangles, each starting at an even place, which faces the way its corners' stored normals do
std::vector<uint16_t> StripOf(const Part& p, uint16_t first) {
    std::vector<uint16_t> out;
    for (std::array<uint16_t, 3> t : p.triangles) {
        const Corner &a = p.corners[t[0]], &b = p.corners[t[1]], &c = p.corners[t[2]];
        float e1[3], e2[3];
        for (int k = 0; k < 3; k++) e1[k] = b.at[k] - a.at[k], e2[k] = c.at[k] - a.at[k];
        float cross[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
        // the stored normal points in: so must the even triangle's turn
        if (cross[0] * a.out[0] + cross[1] * a.out[1] + cross[2] * a.out[2] > 0) std::swap(t[1], t[2]);
        for (uint16_t& i : t) i = uint16_t(i + first);
        if (!out.empty()) {
            out.push_back(out.back());
            out.push_back(t[0]);
            if (out.size() % 2) out.push_back(t[0]);
        }
        out.insert(out.end(), t.begin(), t.end());
    }
    return out;
}

// the mesh as a file of ours has it: the pickup's own header with our counts, the case's group and the light's
struct Group {
    Part part;
    uint32_t colour, flags;
};

std::vector<uint8_t> MeshBytes(uint32_t record, const std::vector<Group>& parts) {
    std::vector<uint8_t> vertices, strips, groups;
    uint32_t count = 0, triangles = 0;
    for (size_t g = 0; g < parts.size(); g++) {
        for (const Corner& c : parts[g].part.corners) {
            uint8_t v[kVertexSize];
            uint32_t normal = Pack(c.out);
            std::memcpy(v, c.at, 12);
            std::memcpy(v + 12, &normal, 4);
            std::memcpy(v + 16, c.colour ? &c.colour : &parts[g].colour, 4);
            std::memcpy(v + 20, &c.u, 4);
            std::memcpy(v + 24, &c.v, 4);
            vertices.insert(vertices.end(), v, v + kVertexSize);
        }
        std::vector<uint16_t> strip = StripOf(parts[g].part, uint16_t(count));
        count += uint32_t(parts[g].part.corners.size());
        strips.insert(strips.end(), (const uint8_t*)strip.data(), (const uint8_t*)(strip.data() + strip.size()));
        uint32_t entry[3] = {0xFFFF0000u, uint32_t(strip.size()) - 2, parts[g].flags | (g ? 0 : 0x007B0000u)};  // slot 0, then as ours have
        groups.insert(groups.end(), (const uint8_t*)entry, (const uint8_t*)entry + kGroupSize);
        triangles += uint32_t(strip.size()) - 2;
    }
    std::vector<uint8_t> mesh(kHeader);
    std::memcpy(mesh.data(), &G<uint8_t>(record), kHeader);
    uint32_t sizes[] = {count, uint32_t(strips.size() / 2), uint32_t(parts.size()), triangles};
    std::memcpy(&mesh[kCount], sizes, sizeof sizes);
    mesh.insert(mesh.end(), vertices.begin(), vertices.end());
    mesh.resize(mesh.size() + 1);  // as in our files
    mesh.insert(mesh.end(), strips.begin(), strips.end());
    mesh.resize(mesh.size() + 3);
    mesh.insert(mesh.end(), groups.begin(), groups.end());
    return mesh;
}

bool IsPickup(uint32_t record) {
    return R32(record + kCount) == kPickupCount && R32(record + kIndexCount) == kPickupIndices &&
           R32(record + kGroupCount) == kPickupGroups && std::string_view(&G<char>(record + kName)) == kPickup;
}

pcmodel::Model g_model, g_glow_model;
struct Level {
    uint32_t record = 0;  // the mesh looked at
    uint32_t ours = 0;
    uint32_t vertex = 0, index = 0;
    uint32_t glow = 0, glow_vertex = 0, glow_index = 0;
} g_level;
uint32_t g_matrix = 0, g_glow_matrix = 0;
float g_pulse = 1;
save::Keep g_keep{g_level, g_matrix, g_glow_matrix, g_pulse};

}  // namespace

uint32_t game::DataDrive(X86Context& ctx, uint32_t mesh) {
    uint32_t record = mesh && mesh < kTableSize ? R32(kMeshes + mesh * 4) : 0;
    if (!record) return 0;
    if (g_level.record == record) return g_level.vertex && g_level.index ? g_level.ours : 0;
    if (!IsPickup(record)) return 0;
    FreeDataDrive(ctx);
    g_level.record = record;
    if (g_model.mesh.empty()) {
        g_model.mesh = MeshBytes(record, {{CaseShape(), kCaseColour, 0x1E0}, {LightShape(), kLightColour, 0x1E0}});
        g_glow_model.mesh = MeshBytes(record, {{GlowShape(), kGlowColour, kGlowFlags}});
        g_glow_model.textures = {WhitePicture()};
        g_model.textures = {CasePicture(), LightPicture()};
        const pcmodel::Texture& light = g_model.textures[1];
        gpu::surfaces::Add(gpu::surfaces::Kind::Glow, light.width, light.height, light.dxt.data());
    }
    g_model.tried = false;
    pcmodel::Build(ctx, g_model, 1);
    g_level.ours = g_model.data;
    g_level.vertex = g_model.vertex_buffer;
    g_level.index = g_model.index_buffer;
    g_glow_model.tried = false;
    pcmodel::Build(ctx, g_glow_model, 1);
    g_level.glow = g_glow_model.data;
    g_level.glow_vertex = g_glow_model.vertex_buffer;
    g_level.glow_index = g_glow_model.index_buffer;
    LOGR("data drive: %s", g_level.vertex && g_level.index ? "in place of the disc" : "not made");
    return g_level.vertex && g_level.index ? g_level.ours : 0;
}

uint32_t game::DataDriveMatrix(uint32_t matrix) {
    using Clock = std::chrono::steady_clock;
    static const Clock::time_point start = game::PlayNow();
    if (!g_matrix) g_matrix = mem::AllocSystem(64);
    if (!g_matrix || !matrix) return matrix;
    float m[4][4];
    std::memcpy(m, &G<float>(matrix), sizeof m);
    float t = std::chrono::duration<float>(game::PlayNow() - start).count();
    float turn = std::fmod(t * kTurn, 6.2831853f) + (m[3][0] + m[3][2]) * kApart;
    g_pulse = 1 + kPulse * std::sin(std::fmod(t * kPulseSpeed, 6.2831853f));
    float cs = std::cos(turn), sn = std::sin(turn), rise = kBob * std::sin(std::fmod(t * kBobSpeed, 6.2831853f) + turn);
    float out[4][4];
    for (int i = 0; i < 4; i++) {
        out[0][i] = m[0][i] * cs - m[2][i] * sn;  // turned about its own upright, row 1
        out[1][i] = m[1][i];
        out[2][i] = m[0][i] * sn + m[2][i] * cs;
        out[3][i] = m[3][i] + (i < 3 ? m[1][i] * rise : 0);
    }
    std::memcpy(&G<float>(g_matrix), out, sizeof out);
    return g_matrix;
}

uint32_t game::DataDriveHalo() { return g_level.glow_vertex && g_level.glow_index && g_matrix ? g_level.glow : 0; }

uint32_t game::DataDriveHaloMatrix() {
    if (!g_glow_matrix) g_glow_matrix = mem::AllocSystem(64);
    if (!g_glow_matrix) return g_matrix;
    float m[4][4];
    std::memcpy(m, &G<float>(g_matrix), sizeof m);
    for (int i = 0; i < 3; i++) {
        m[3][i] += m[1][i] * kMiddle * (1 - g_pulse);  // about its middle
        m[0][i] *= g_pulse;
        m[1][i] *= g_pulse;
    }
    std::memcpy(&G<float>(g_glow_matrix), m, sizeof m);
    return g_glow_matrix;
}

void game::FreeDataDrive(X86Context& ctx) {
    if (g_level.vertex || g_level.index) FreeMeshBuffers(ctx, g_level.vertex, g_level.index);
    if (g_level.glow_vertex || g_level.glow_index) FreeMeshBuffers(ctx, g_level.glow_vertex, g_level.glow_index);
    g_level = {};
}

void game::ForgetDataDriveBuffers() { g_level.vertex = g_level.index = g_level.glow_vertex = g_level.glow_index = 0; }
