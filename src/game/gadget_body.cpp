// Bodies of our own for the gadgets in Bond's hand: see gadget_body.h.
#define NOMINMAX
#include <windows.h>

#include "game/gadget_body.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>

#include "core/log.h"
#include "d3d/surfaces.h"
#include "game/drawn_texture.h"
#include "game/pc_guns.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMeshes = 0x2A0E68, kMeshCount = 0x800;
constexpr uint32_t kFlags = 0x20, kName = 0x2C, kNameEnd = 0x4C, kGroupCount = 0x10, kGroups = 0x54, kGroupSize = 12;

bool Named(uint32_t number, const char* texture) {
    return number < game::kTextureRecordCount && game::TextureNamed(R32(game::kTextureRecords + number * 4), texture);
}

// the number of the screen's texture: one the game's part has, or where it is in the level
bool ScreenSlot(uint32_t record, const char* texture, uint16_t& slot) {
    const uint32_t groups = R32(record + kGroups), count = R32(record + kGroupCount);
    for (uint32_t i = 0; groups && i < count; i++)
        if (Named(G<uint16_t>(groups + i * kGroupSize), texture)) return slot = G<uint16_t>(groups + i * kGroupSize), true;
    for (uint32_t i = 0; i < game::kTextureRecordCount; i++)
        if (Named(i, texture)) return slot = uint16_t(i), true;
    return false;
}

bones::Box ExtentOf(const pcmodel::Model& m) {
    bones::Box box;
    for (uint32_t i = 0, count = pcmodel::Word(m, 8); i < count; i++) {
        bones::V p;
        std::memcpy(&p, m.mesh.data() + pcmodel::kHeader + size_t(i) * pcmodel::kVertexSize, sizeof p);
        if (!i) box = {p, p};
        box.low = {std::min(box.low.x, p.x), std::min(box.low.y, p.y), std::min(box.low.z, p.z)};
        box.high = {std::max(box.high.x, p.x), std::max(box.high.y, p.y), std::max(box.high.z, p.z)};
    }
    return box;
}

}  // namespace

uint32_t game::MeshRecord(uint32_t mesh) { return mesh && mesh < kMeshCount ? R32(kMeshes + mesh * 4) : 0; }

bool game::MeshNamed(uint32_t record, const char* name) { return !std::strncmp(&G<char>(record + kName), name, kNameEnd - kName); }

bool game::GadgetBody::Here() {
    if (read_) return good_;
    read_ = true;
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    const std::wstring s = path;
    std::ifstream in(s.substr(0, s.find_last_of(L"\\/") + 1) + L"models\\" + file_, std::ios::binary);
    pcmodel::Reader r;
    if (in) r.b.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    bool good = r.Word() == magic_;
    for (size_t i = 0; i < parts_.size(); i++) good = good && pcmodel::ReadModel(r, models_[i]);
    for (size_t i = 0; good && i < parts_.size(); i++) {
        extents_[i] = ExtentOf(models_[i]);
        using gpu::surfaces::Kind;
        const Kind kind = parts_[i].shines ? Kind::Glow : parts_[i].surface;
        if (kind == Kind::None) continue;
        const pcmodel::Texture& t = models_[i].textures[0];
        gpu::surfaces::Add(kind, t.width, t.height, t.dxt.data());
    }
    LOGR("%s: %s", name_, good ? "read" : "its file in models is missing or not for this version");
    return good_ = good;
}

uint16_t game::GadgetBody::Slot(X86Context& ctx, size_t i) {
    uint16_t& slot = level_.parts[i].slot;
    if (!slot)
        if (const std::vector<uint16_t> made = pcmodel::MakeSlots(ctx, models_[i].textures); !made.empty()) slot = made[0];
    return slot;
}

namespace {

// ours as the game's is
void DrawnAs(uint32_t ours, uint32_t record) {
    std::memcpy(&G<uint8_t>(ours + kFlags), &G<uint8_t>(record + kFlags), kNameEnd - kFlags);
}

}  // namespace

void game::GadgetBody::Make(X86Context& ctx, size_t i, uint32_t record) {
    pcmodel::Model& m = models_[i];
    auto& part = level_.parts[i];
    part = {.record = record, .slot = part.slot};
    m.tried = false, m.vertex_buffer = m.index_buffer = 0;
    std::vector<uint16_t> slots(1);
    if (parts_[i].screen) {
        if (!ScreenSlot(record, screen_, slots[0])) return;
    } else {
        slots[0] = Slot(ctx, parts_[i].like < 0 ? i : size_t(parts_[i].like));
        if (!slots[0]) return;
    }
    const bool made = pcmodel::Build(ctx, m, 1, slots);
    part.vertex = m.vertex_buffer, part.index = m.index_buffer;
    if (!made) return;
    part.ours = m.data;
    DrawnAs(m.data, record);
}

uint32_t game::GadgetBody::Made(X86Context& ctx, size_t i, uint32_t record) {
    auto& part = level_.parts[i];
    if (part.record && part.record != record && !parts_[i].screen) {
        // two of the game's have this one, and may be in view together: the MP5K's with its silencer and without
        part.record = record;
        if (part.ours) DrawnAs(part.ours, record);
    } else if (part.record != record) {
        const X86Context before = ctx;
        if (part.vertex || part.index) FreeMeshBuffers(ctx, part.vertex, part.index);
        Make(ctx, i, record);
        ctx = before;
    }
    return level_.parts[i].ours;
}

void game::GadgetBody::Free(X86Context& ctx) {
    for (const auto& part : level_.parts)
        if (part.vertex || part.index) FreeMeshBuffers(ctx, part.vertex, part.index);
    level_ = {};
}

void game::GadgetBody::ForgetBuffers() {
    for (auto& part : level_.parts) part.vertex = part.index = 0;
}
