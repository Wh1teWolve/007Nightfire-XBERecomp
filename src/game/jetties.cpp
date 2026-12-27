// Phoenix Base's two jetties, which reach out from the decks towards the bridge that hangs over the pit: Tighter
// Movement's quicker jumps carry the player a fifth less far, and the console's jump from them no longer reached the
// bridge. Both are made longer by the same length, their rails left as they are. The jetties' last stretch, from the
// rails' end to the edge, is a piece of its own in the room's mesh and in its collision: its far corners are moved
// out where they lie in the level's file, before the loader reads it, and their place in the picture with them, so that
// the rivets and the floor's scuffs go on at the same size. They keep the light they had at the edge.
#include "game/jetties.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <vector>

#include "core/log.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

// metres. The bridge's ends are at x 10.88 and 22.86, as high as the jetties, whose edges are at 5.52 and 27.93: gaps of
// 5.36 and 5.07 m, now 3.61 and 3.32 m. A run is 6 m/s and a jump on the level takes 0.62 s (the console's 0.8): 3.7 m
constexpr float kLonger = 1.75f;
constexpr float kMiddle = 16.0f;  // x: the jetty below it reaches out along +x, the other along -x
constexpr float kNear = 0.002f;   // metres off a corner may be and still be the one looked for

float Way(float x) { return x < kMiddle ? 1.0f : -1.0f; }

// ---- the room's mesh, the chunk's words after its header as in level_additions.cpp

constexpr uint32_t kMeshMagic = 0x0645584B;  // "KXE", 6
constexpr uint32_t kMeshVertices = 0x08, kMeshName = 0x2C, kMeshData = 0x60;
constexpr uint32_t kVertexSize = 28, kVertexU = 20, kVertexV = 24;
const char kRoom[] = "stealthship";
constexpr uint32_t kRoomVertices = 7857;

// a corner by its number in the mesh: where it is, its place in the picture, and how far that goes on a metre out
struct Corner {
    uint16_t number;
    float x, u, v, u_out, v_out;
};
constexpr Corner kCorners[] = {
    // the one at the lower x: the floor, the underside, the end
    {677, 5.5159f, -0.1763f, 7.7929f, 0, -0.2363f},
    {679, 5.5159f, -1.5080f, 7.7929f, 0, -0.2363f},
    {546, 5.4917f, 0, 1, 0, 0.2412f},
    {548, 5.4917f, 0.9990f, 1, 0, 0.2412f},
    {2769, 5.5159f, 0.5300f, -0.0020f, 0, 0},
    {2770, 5.5159f, 5.3805f, -0.0020f, 0, 0},
    {2771, 5.4917f, 0.5351f, 0.9980f, 0, 0},
    {2772, 5.4917f, 5.3826f, 0.9980f, 0, 0},
    // its side at z 5.45, whose rivets ran askew near the edge: set straight, as they are along the rest of it
    {2819, 5.5159f, 5.9420f, 0.0111f, 0.9788f, 0},
    {2820, 5.4917f, 5.9183f, 1.0111f, 0.9788f, 0},
    // its side at z 0.39
    {2854, 5.4917f, 5.8396f, 1.0111f, 0.9596f, 0},
    {2855, 5.5159f, 5.8628f, 0.0111f, 0.9596f, 0},
    // the one at the higher x: the floor, the underside, the end, the sides at z 5.47 and 0.25
    {1068, 27.9346f, -0.1702f, 2.4907f, 0, 0.2365f},
    {1069, 27.9346f, -1.5461f, 2.4907f, 0, 0.2365f},
    {536, 27.9587f, 0, 1, 0, 0.2396f},
    {538, 27.9587f, 0.9990f, 1, 0, 0.2396f},
    {2805, 27.9346f, 3.9984f, 0, 0, 0},
    {2806, 27.9346f, 0, 0, 0, 0},
    {2807, 27.9587f, 4.0000f, 1, 0, 0},
    {2808, 27.9587f, 0.0041f, 1, 0, 0},
    {2798, 27.9346f, 2.9399f, 0.0117f, -0.9594f, 0},
    {2804, 27.9587f, 2.9631f, 1.0117f, -0.9594f, 0},
    {2826, 27.9587f, 2.9631f, 1.0117f, -0.9594f, 0},
    {2828, 27.9346f, 2.9399f, 0.0117f, -0.9594f, 0},
};
// a corner of the side at z 5.45 that stays, at the rails' end: only its place in the picture is set straight
constexpr uint16_t kAskew = 2821;
constexpr float kAskewV = 0.0111f;

void LengthenSeen(uint32_t mesh) {
    if (R32(mesh) != kMeshMagic || R32(mesh + kMeshVertices) != kRoomVertices) return;
    if (std::memcmp(&G<char>(mesh + kMeshName), kRoom, sizeof kRoom)) return;
    auto vertex = [&](uint16_t number) { return mesh + kMeshData + number * kVertexSize; };
    for (const Corner& c : kCorners)
        if (std::abs(G<float>(vertex(c.number)) - c.x) > kNear) return;
    for (const Corner& c : kCorners) {
        const uint32_t at = vertex(c.number);
        G<float>(at) += Way(c.x) * kLonger;
        G<float>(at + kVertexU) = c.u + c.u_out * kLonger;
        G<float>(at + kVertexV) = c.v + c.v_out * kLonger;
    }
    G<float>(vertex(kAskew) + kVertexV) = kAskewV;
    LOGR("jetties: %.2f m longer as seen", kLonger);
}

// ---- the room's collision: a head, blocks of 16-bit words, a tree of boxes, the triangles. A box without boxes in it (a
// leaf) has triangles, whose corners and planes are places in its block, in its own steps from its own middle

constexpr uint32_t kNodes = 0x08, kTriangles = 0x0A, kBlocks = 0x0C, kData = 0x20;  // from the chunk's header word
constexpr uint16_t kRoomNodes = 119, kRoomTriangles = 5161, kRoomBlocks = 1228;
constexpr uint32_t kBlockSize = 64, kNodeSize = 48, kTriangleSize = 8;
// a box: its low corner, the boxes in it (or -1 and its first triangle), its high corner, the triangle after its last,
// its block, its middle and step
constexpr uint32_t kLow = 0x00, kLeft = 0x0C, kRight = 0x0E, kHigh = 0x10, kLast = 0x1C, kBlock = 0x1E, kCentre = 0x20, kUnit = 0x2C;
constexpr float kPlaneUnit = 6.103888e-5f;

// the leaf each jetty is in, and where in its block the four corners of its end are: x of the floor's, then the underside's
struct End {
    uint16_t leaf, floor[2], under[2];
    float floor_x, under_x;
};
constexpr End kEnds[] = {{46, {225, 228}, {192, 195}, 5.5159f, 5.4917f}, {49, {0, 15}, {9, 18}, 27.9346f, 27.9587f}};

void LengthenSolid(uint32_t chunk) {
    if (R32(chunk + 4) != 5 || G<uint16_t>(chunk + kNodes) != kRoomNodes || G<uint16_t>(chunk + kTriangles) != kRoomTriangles ||
        R32(chunk + kBlocks) != kRoomBlocks)
        return;
    const uint32_t blocks = chunk + kData, nodes = blocks + kRoomBlocks * kBlockSize, triangles = nodes + kRoomNodes * kNodeSize;
    auto node = [&](uint32_t n) { return nodes + n * kNodeSize; };
    auto words = [&](const End& e) { return blocks + (G<uint16_t>(node(e.leaf) + kBlock) & 0x7FFF) * kBlockSize; };
    auto is_at = [&](const End& e, uint16_t place, float x) {
        const uint32_t leaf = node(e.leaf);
        return std::abs(G<int16_t>(words(e) + place * 2) * G<float>(leaf + kUnit) + G<float>(leaf + kCentre) - x) <= kNear;
    };
    for (const End& e : kEnds) {
        if (G<int16_t>(node(e.leaf) + kLeft) >= 0) return;
        for (int i = 0; i < 2; i++)
            if (!is_at(e, e.floor[i], e.floor_x) || !is_at(e, e.under[i], e.under_x)) return;
    }
    for (const End& e : kEnds) {
        const uint32_t leaf = node(e.leaf), block = words(e);
        const float unit = G<float>(leaf + kUnit), out = Way(e.floor_x) * kLonger;
        const uint16_t corners[] = {e.floor[0], e.floor[1], e.under[0], e.under[1]};
        for (uint16_t c : corners) G<int16_t>(block + c * 2) += int16_t(std::lround(out / unit));
        // the planes of the triangles that have moved: the end's go out with it, the sides', which lean a hair, stay on
        // the corners that did not move. A plane two triangles share is moved once
        std::vector<uint16_t> moved;
        for (uint32_t t = G<uint16_t>(leaf + kRight); t < G<uint16_t>(leaf + kLast); t++) {
            const uint32_t row = triangles + t * kTriangleSize;
            const uint16_t plane = G<uint16_t>(row + 6);
            bool all = true;
            for (int i = 0; i < 3; i++) all &= std::ranges::find(corners, G<uint16_t>(row + i * 2)) != std::end(corners);
            if (!all || std::ranges::find(moved, plane) != moved.end()) continue;
            moved.push_back(plane);
            const uint32_t at = block + plane * 2;
            const float off = std::bit_cast<float>(uint32_t(G<uint16_t>(at + 6)) | uint32_t(G<uint16_t>(at + 8)) << 16);
            const uint32_t now = std::bit_cast<uint32_t>(off - G<int16_t>(at) * kPlaneUnit * out);
            G<uint16_t>(at + 6) = uint16_t(now), G<uint16_t>(at + 8) = uint16_t(now >> 16);
        }
        // the leaf's box and those it is in
        for (uint32_t n = e.leaf;;) {
            float& side = G<float>(node(n) + (out > 0 ? kHigh : kLow));
            const float edge = e.floor_x + out;
            side = out > 0 ? std::max(side, edge) : std::min(side, edge);
            uint32_t in = 0;
            while (in < kRoomNodes && (G<int16_t>(node(in) + kLeft) < 0 ||
                                       (G<uint16_t>(node(in) + kLeft) != n && G<uint16_t>(node(in) + kRight) != n)))
                in++;
            if (in == kRoomNodes) break;
            n = in;
        }
    }
    LOGR("jetties: %.2f m longer to stand on", kLonger);
}

}  // namespace

void game::LengthenJetties(uint32_t chunk) {
    const uint32_t type = R32(chunk) >> 24;
    if (type == 0x2E) LengthenSolid(chunk);
    if (type == 0x0D) LengthenSeen(chunk + 4);
}
