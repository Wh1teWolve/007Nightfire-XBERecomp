#include "game/pc_model.h"

#include "common/save_keep.h"
#include "game/pc_guns.h"
#include "kernel/memory.h"

namespace pcmodel {

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kTextures = 0x2ABE80;
constexpr uint32_t kTableSize = 0x800;
constexpr uint32_t kVertexBuffers = 0x2DECEC;    // 0x24 apart, the data's address at +4
constexpr uint32_t kMakeVertexBuffer = 0xE4680;  // (count, data, skinned, 0)
constexpr uint32_t kMakeIndexBuffer = 0xE4890;   // (count, data)
constexpr uint32_t kGroupSize = 12;

uint32_t AnyTexture() {
    for (uint32_t i = 1; i < kTableSize; i++)
        if (uint32_t record = R32(kTextures + i * 4)) return record;
    return 0;
}

}  // namespace

Texture ReadTexture(Reader& r) {
    Texture t{r.Word(), r.Word(), {}};
    r.Many(t.dxt, r.Word());
    return t;
}

bool ReadMesh(Reader& r, Model& m) {
    r.Many(m.mesh, r.Word());
    uint32_t head[5] = {};
    if (m.mesh.size() >= kHeader) std::memcpy(head, m.mesh.data(), sizeof head);
    return r.ok && head[2] && m.mesh.size() >= kHeader + size_t(head[2]) * kVertexSize + size_t(head[3]) * 2 +
                                                   size_t(head[4]) * kGroupSize;
}

bool ReadModel(Reader& r, Model& m) {
    bool good = ReadMesh(r, m);
    uint32_t textures = r.Word();
    for (uint32_t t = 0; r.ok && t < textures; t++) m.textures.push_back(ReadTexture(r));
    return good && r.ok && Word(m, 16) == textures;
}

uint32_t Word(const Model& m, uint32_t at) {
    uint32_t v;
    std::memcpy(&v, m.mesh.data() + at, 4);
    return v;
}

Layout::Layout(const Model& m) : count(Word(m, 8)), indices(Word(m, 12)), groups(Word(m, 16)) {
    table_at = (kHeader + indices * 2 + 3) & ~3u;
    copies_at = (table_at + groups * kGroupSize + 15) & ~15u;
    copy_size = (count * kVertexSize + 15) & ~15u;
}

std::vector<uint16_t> MakeSlots(X86Context& ctx, const std::vector<Texture>& textures) {
    std::vector<uint16_t> slots;
    uint32_t like = AnyTexture();
    for (const Texture& t : textures) {
        uint32_t slot = like ? game::MakePictureSlot(ctx, t.width, t.height, t.dxt, like) : 0;
        if (!slot) return {};
        slots.push_back(uint16_t(slot));
    }
    return slots;
}

bool Build(X86Context& ctx, Model& m, uint32_t copies, std::span<const uint16_t> slots) {
    if (m.tried) return m.vertex_buffer && m.index_buffer;
    m.tried = true;
    Layout l(m);
    if (slots.size() < l.groups) return false;
    if (!m.data) m.data = mem::AllocSystem(l.copies_at + l.copy_size * copies, 0x1000);
    uint32_t r = m.data;
    if (!r) return false;
    const uint8_t* from = m.mesh.data();
    size_t file_indices = kHeader + size_t(l.count) * kVertexSize + 1;
    for (uint32_t i = 0; i < l.count; i++) {
        float y;
        std::memcpy(&y, from + kHeader + size_t(i) * kVertexSize + 4, 4);
        m.low = (std::min)(m.low, y);
    }
    std::memcpy(&G<uint8_t>(r), from, kHeader);
    std::memcpy(&G<uint8_t>(r + kHeader), from + file_indices, l.indices * 2);
    std::memcpy(&G<uint8_t>(r + l.table_at), from + file_indices + l.indices * 2 + 3, l.groups * kGroupSize);
    for (uint32_t i = 0; i < copies; i++)
        std::memcpy(&G<uint8_t>(r + l.copies_at + i * l.copy_size), from + kHeader, l.count * kVertexSize);
    m.vertex_buffer = kernel::CallGuest(ctx, kMakeVertexBuffer, {l.count, r + l.copies_at, 0, 0});
    m.index_buffer = kernel::CallGuest(ctx, kMakeIndexBuffer, {l.indices, r + kHeader});
    if (!m.vertex_buffer || !m.index_buffer) return false;
    W32(kVertexBuffers + m.vertex_buffer * 0x24 + 4, r + l.copies_at);  // the engine keeps 28 bits of it
    W32(r + 0x4C, m.vertex_buffer);
    W32(r + 0x50, m.index_buffer);
    W32(r + 0x54, r + l.table_at);
    W32(r + 0x58, 0);
    W32(r + 0x5C, 0);
    for (uint32_t g = 0; g < l.groups; g++) {
        const uint32_t group = r + l.table_at + g * kGroupSize;
        G<uint16_t>(group) = slots[g];
        // a group that goes by a second picture (0xDD4C0) does without where that is not there: the game reads it unasked
        constexpr uint32_t kSecond = 2, kGroupFlags = 10;
        constexpr uint8_t kHasSecond = 0x04;
        const uint16_t second = G<uint16_t>(group + kSecond);
        if (second >= kTableSize || !R32(kTextures + second * 4)) G<uint8_t>(group + kGroupFlags) &= uint8_t(~kHasSecond);
    }
    return true;
}

bool Build(X86Context& ctx, Model& m, uint32_t copies) {
    if (m.tried) return m.vertex_buffer && m.index_buffer;
    return Build(ctx, m, copies, MakeSlots(ctx, m.textures));
}

}  // namespace pcmodel
