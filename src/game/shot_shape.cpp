#include "game/shot_shape.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "game/scene_pass.h"
#include "kernel/memory.h"

using bones::V;

namespace {

void Divide(game::ShotShape& shape, size_t first) {
    using Patch = game::ShotShape::Patch;
    for (size_t at = first; at < shape.triangles.size(); at += Patch::kMost) {
        Patch p{{}, at, std::min(at + Patch::kMost, shape.triangles.size())};
        p.box = {shape.triangles[at][0], shape.triangles[at][0]};
        for (size_t i = p.from; i < p.to; i++) {
            for (const V& c : shape.triangles[i]) {
                p.box.low = {std::min(p.box.low.x, c.x), std::min(p.box.low.y, c.y), std::min(p.box.low.z, c.z)};
                p.box.high = {std::max(p.box.high.x, c.x), std::max(p.box.high.y, c.y), std::max(p.box.high.z, c.z)};
            }
        }
        shape.patches.push_back(p);
    }
}

}  // namespace

void game::AddShape(ShotShape& shape, const pcmodel::Model& m, float least) {
    const uint32_t count = pcmodel::Word(m, 8), indices = pcmodel::Word(m, 12);
    const uint8_t* vertices = m.mesh.data() + pcmodel::kHeader;
    const uint8_t* strip = vertices + size_t(count) * pcmodel::kVertexSize + 1;
    const auto corner = [&](uint32_t i) {
        uint16_t n;
        std::memcpy(&n, strip + size_t(i) * 2, sizeof n);
        V p{};
        if (n < count) std::memcpy(&p, vertices + size_t(n) * pcmodel::kVertexSize, sizeof p);
        return p;
    };
    const size_t first = shape.triangles.size();
    for (uint32_t i = 0; i + 2 < indices; i++) {
        const std::array<V, 3> t{corner(i), corner(i + 1), corner(i + 2)};
        if (bones::Length(bones::Cross(t[1] - t[0], t[2] - t[0])) <= 1e-9f) continue;
        if (std::max({bones::Length(t[1] - t[0]), bones::Length(t[2] - t[1]), bones::Length(t[0] - t[2])}) < least) continue;
        shape.triangles.push_back(t);
    }
    Divide(shape, first);
}

void game::AddQuad(ShotShape& shape, const std::array<V, 4>& c) {
    const size_t first = shape.triangles.size();
    shape.triangles.push_back({c[0], c[1], c[2]});
    shape.triangles.push_back({c[0], c[2], c[3]});
    Divide(shape, first);
}

bool game::Meets(const ShotShape& shape, V from, V way, float& length, V& normal) {
    const V to = from + way * length;
    const V low{std::min(from.x, to.x), std::min(from.y, to.y), std::min(from.z, to.z)}, high{std::max(from.x, to.x), std::max(from.y, to.y), std::max(from.z, to.z)};
    bool met = false;
    for (const ShotShape::Patch& p : shape.patches) {
        if (p.box.low.x > high.x || p.box.low.y > high.y || p.box.low.z > high.z || p.box.high.x < low.x || p.box.high.y < low.y || p.box.high.z < low.z) continue;
        for (size_t i = p.from; i < p.to; i++) {
            const auto& t = shape.triangles[i];
            const V a = t[1] - t[0], b = t[2] - t[0], s = from - t[0], h = bones::Cross(way, b), q = bones::Cross(s, a);
            const float d = bones::Dot(a, h);
            if (std::abs(d) < 1e-9f) continue;
            const float u = bones::Dot(s, h) / d, v = bones::Dot(way, q) / d, far = bones::Dot(b, q) / d;
            if (u < 0 || v < 0 || u + v > 1 || far < 0 || far >= length) continue;
            length = far, met = true;
            normal = bones::Unit(bones::Cross(a, b));
            if (bones::Dot(normal, way) > 0) normal = normal * -1.0f;
        }
    }
    return met;
}

V game::Eye() {
    V eye{};  // the camera's rows are the world's as it sees it
    for (uint32_t row = 0; row < 3; row++) {
        const auto at = [&](uint32_t i) { return kernel::G<float>(kCamera + (row * 4 + i) * 4); };
        eye = eye - V{at(0), at(1), at(2)} * at(3);
    }
    return eye;
}
