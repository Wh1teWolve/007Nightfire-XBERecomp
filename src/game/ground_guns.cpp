#include "game/ground_guns.h"

#include <string_view>

#include "common/guest_call.h"
#include "core/log.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMeshes = 0x2A0E68, kTextures = 0x2ABE80, kTableSize = 0x800;
constexpr uint32_t kVertexCount = 0x08, kGroupCount = 0x10, kName = 0x2C, kGroups = 0x54;  // in a mesh's record
constexpr uint32_t kGroupSize = 12;  // its first two bytes the texture
constexpr uint32_t kTextureName = 0x34, kNameLength = 32;

struct Gun {
    std::string_view ground, held;
    uint32_t vertices;  // of the held one, as many guns have a part of that name; in a mission it may be there twice
} constexpr kGuns[] = {
    {"Beamlaser_3rd_LOD0", "Beamlaser", 1946},
    {"Crossbow_3rd_LOD0", "Case", 1629},
    {"Grenade_launcher_3rd_LOD0", "Grenade_launcher", 1309},
};

std::string_view Text(uint32_t at) {
    std::string_view s(&G<char>(at), kNameLength);
    return s.substr(0, s.find('\0'));
}

std::string_view TextureName(uint32_t texture) {
    uint32_t record = texture < kTableSize ? R32(kTextures + texture * 4) : 0;
    return record ? Text(record + kTextureName) : std::string_view();
}

uint32_t HeldMesh(const Gun& gun) {
    for (uint32_t i = 0; i < kTableSize; i++) {
        uint32_t record = R32(kMeshes + i * 4);
        if (!record) continue;
        uint32_t vertices = R32(record + kVertexCount);
        if ((vertices == gun.vertices || vertices == gun.vertices * 2) && Text(record + kName) == gun.held) return record;
    }
    return 0;
}

}  // namespace

void game::MatchGroundGun(uint32_t mesh) {
    uint32_t record = mesh && mesh < kTableSize ? R32(kMeshes + mesh * 4) : 0;
    if (!record) return;
    std::string_view name = Text(record + kName);
    if (!name.ends_with("_3rd_LOD0")) return;
    for (const Gun& gun : kGuns) {
        if (name != gun.ground) continue;
        uint32_t held = HeldMesh(gun);
        if (!held) return;
        uint32_t own = R32(record + kGroups), theirs = R32(held + kGroups), changed = 0;
        for (uint32_t g = 0; g < R32(record + kGroupCount); g++) {
            uint16_t& texture = G<uint16_t>(own + g * kGroupSize);
            std::string_view part = TextureName(texture);
            if (part.empty()) continue;
            for (uint32_t h = 0; h < R32(held + kGroupCount); h++) {
                uint16_t other = G<uint16_t>(theirs + h * kGroupSize);
                if (TextureName(other) != part) continue;
                changed += texture != other;
                texture = other;
                break;
            }
        }
        if (changed) LOGR("ground guns: %u parts of %.*s as in hand", changed, int(name.size()), name.data());
        return;
    }
}
