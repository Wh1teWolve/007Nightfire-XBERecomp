#pragma once
// The pieces a level's file is made of, for the models we add to one: a model is a collision chunk, a mesh and a closing
// one (its box and name), each with a header word, its type (top byte) and size.
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace game::chunks {

constexpr uint8_t kCollision = 0x2E, kMesh = 0x0D, kClosing = 0x04;
constexpr uint8_t kWood = 3, kMetal = 5;  // what a collision triangle is made of

inline void Put32(std::vector<uint8_t>& out, uint32_t v) { out.insert(out.end(), {uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24)}); }
inline void Put16(std::vector<uint8_t>& out, uint16_t v) { out.insert(out.end(), {uint8_t(v), uint8_t(v >> 8)}); }
inline void PutF(std::vector<uint8_t>& out, float v) { uint32_t u; std::memcpy(&u, &v, 4); Put32(out, u); }
// ends the chunk that starts there: filled up to a word, then its header
inline void Chunk(std::vector<uint8_t>& out, size_t start, uint8_t type) {
    while ((out.size() - start) & 3) out.push_back(0xFF);
    const uint32_t word = (uint32_t(type) << 24) | uint32_t(out.size() - start);
    std::memcpy(out.data() + start, &word, 4);
}

// a solid box, as the level's collision chunks are: one leaf, its corners and faces' planes in 16-bit steps of 1/16384 m
// from its middle, a triangle's corners and plane given as where in those they start
inline void Collision(std::vector<uint8_t>& out, const float lo[3], const float hi[3], uint8_t material) {
    const size_t start = out.size();
    Put32(out, 0);
    float mid[3];
    for (int i = 0; i < 3; i++) mid[i] = (lo[i] + hi[i]) / 2;
    std::vector<int16_t> shorts;
    for (int c = 0; c < 8; c++)  // corner c: x from bit 0, y bit 1, z bit 2
        for (int i = 0; i < 3; i++) shorts.push_back(int16_t(std::lround(((c >> i & 1 ? hi : lo)[i] - mid[i]) * 16384)));
    // faces: normal axis and side, corners going round so that the turn of the first three faces out
    struct Face { int axis, side, c[4]; };
    constexpr Face kFaces[] = {{0, -1, {0, 4, 6, 2}}, {0, 1, {1, 3, 7, 5}}, {1, -1, {0, 1, 5, 4}},
                               {1, 1, {2, 6, 7, 3}}, {2, -1, {0, 2, 3, 1}}, {2, 1, {4, 5, 7, 6}}};
    std::vector<uint16_t> rows;
    for (const Face& f : kFaces) {
        const uint16_t plane = uint16_t(shorts.size());
        for (int i = 0; i < 3; i++) shorts.push_back(i == f.axis ? int16_t(16384 * f.side) : 0);
        const float d = -(f.side > 0 ? hi : lo)[f.axis] * f.side;
        uint32_t bits;
        std::memcpy(&bits, &d, 4);
        shorts.push_back(int16_t(bits & 0xFFFF)), shorts.push_back(int16_t(bits >> 16));
        for (const int* t : {&f.c[0], &f.c[1]}) {
            const int a = f.c[0], b = t == &f.c[0] ? f.c[1] : f.c[2], c = t == &f.c[0] ? f.c[2] : f.c[3];
            rows.insert(rows.end(), {uint16_t(a * 3), uint16_t(b * 3), uint16_t(c * 3), plane});
        }
    }
    const uint32_t triangles = uint32_t(rows.size() / 4), blocks = uint32_t((shorts.size() * 2 + 63) / 64);
    shorts.resize(blocks * 32, 0);
    Put32(out, 5), Put16(out, 1), Put16(out, uint16_t(triangles)), Put32(out, blocks);
    Put32(out, blocks * 64 + 48 + triangles * 8 + 16), Put32(out, 0), Put32(out, 0), Put32(out, 0);
    for (int16_t s : shorts) Put16(out, uint16_t(s));
    for (int i = 0; i < 3; i++) PutF(out, lo[i]);
    Put16(out, uint16_t(0x8000 | blocks)), Put16(out, 0);
    for (int i = 0; i < 3; i++) PutF(out, hi[i]);
    Put16(out, uint16_t(triangles)), Put16(out, 0);
    for (int i = 0; i < 3; i++) PutF(out, mid[i]);
    PutF(out, 1.0f / 16384);
    for (uint16_t r : rows) Put16(out, r);
    for (uint32_t i = 0; i < triangles; i++) out.push_back(material);
    Chunk(out, start, kCollision);
}

}  // namespace game::chunks
