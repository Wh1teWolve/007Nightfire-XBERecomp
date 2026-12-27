#include "game/vest_size.h"

#include "game/bones.h"
#include "game/gadget_body.h"
#include "kernel/memory.h"

namespace {

constexpr float kWide = 0.56f;  // metres, as one for a grown man is

struct Vest {
    uint32_t level;  // 0 any other
    const char* mesh;
    float wide, low;  // metres: how wide the game's is, and its lowest point from its middle
};
constexpr Vest kVests[] = {{0x0700000C, "PICKUP_BodyArmourHeavy", 1.268f, -0.0139f}, {0x0700000D, "PICKUP_BodyArmourHeavy", 1.347f, -0.1134f},
                           {0x07000016, "PICKUP_BodyArmourHeavy", 0.951f, -0.0801f}, {0, "PICKUP_BodyArmourHeavy", 0.793f, -0.0667f},
                           {0, "oPickUp_BodyArmour", 0.793f, 0.0f},                  {0, "PICKUP_BodyArmourLight", 0.779f, -0.0018f},
                           {0, "oPickUp_BodyArmourLight", 0.779f, -0.0018f}};
constexpr uint32_t kVertices = 8, kHeavyVertices = 448, kLightVertices = 484;

}  // namespace

uint32_t game::VestMatrix(uint32_t mesh, uint32_t matrix) {
    constexpr uint32_t kLevel = 0x1F658C;
    const uint32_t record = MeshRecord(mesh), count = record ? kernel::R32(record + kVertices) : 0;
    if (count != kHeavyVertices && count != kLightVertices) return matrix;
    for (const Vest& vest : kVests) {
        if ((vest.level && vest.level != kernel::R32(kLevel)) || !MeshNamed(record, vest.mesh)) continue;
        const float size = kWide / vest.wide;
        bones::M m = bones::Load(matrix);
        m.t = m.t + m.r[1] * (vest.low * (1 - size));  // its lowest point stays where it is
        for (auto& row : m.r) row = row * size;
        static const uint32_t smaller = mem::AllocSystem(bones::kMatrixSize + 4);
        bones::Store(smaller, m);
        return smaller;
    }
    return matrix;
}
