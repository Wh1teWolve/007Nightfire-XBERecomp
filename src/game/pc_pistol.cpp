// The PC version's P99 in place of the console's. Both are the same gun in the same parts, so each part of the console's
// in the player's hands lends its place to the PC's: the arms, the animations, the silencer going on and off and the
// game's own timing all stay. The laser under the barrel, which the PC's has not, is the console's, as dark as
// the gun; the gold gun's stays the game's own, and its silencer is the plain one's, gilded here. The whole guns have none on either, and the magazine's catch is left out.
#include "game/pc_pistol.h"

#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

#include "common/options.h"
#include "common/resources.h"
#include "common/save_keep.h"
#include "core/log.h"
#include "d3d/surfaces.h"
#include "game/pc_guns.h"
#include "game/pc_model.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using pcmodel::Model;

constexpr uint32_t kMeshes = 0x2A0E68;
constexpr uint32_t kTextures = 0x2ABE80;
constexpr uint32_t kTableSize = 0x800;
constexpr uint32_t kMeshVertices = 8;  // in a mesh's record
constexpr uint32_t kMeshGroups = 0x54;
constexpr uint32_t kMeshName = 0x2C;
constexpr uint32_t kTextureName = 0x34;
constexpr size_t kNameSize = 0x20;

// the console's gun in the hand: its meshes follow each other in the table. In a mission each has its vertices twice,
// for a pass of shine.
struct Part {
    const char* name;
    uint32_t vertices, in_match;
    int ours;  // of the file's meshes, -1 for none
};
constexpr int kNone = -1, kLaser = 8;
constexpr Part kParts[] = {{"Grip", 1580, 790, 0},   {"Slide", 1006, 503, 1}, {"Switch", 218, 74, kNone},
                           {"Trigger", 108, 54, 2},  {"Clip", 146, 73, 3},    {"Suppressor", 66, 66, 4},
                           {"LaserSight", 404, 202, kLaser}};
constexpr int kHandParts = 5;
// whole guns, which others hold and which lie on the ground
constexpr Part kWhole[] = {{"Handgun_3rd_LOD0", 844, 844, 5}, {"P99s_3rd_LOD0", 914, 914, 6}, {"NIS_P99", 844, 844, 7}};
constexpr int kMeshCount = 9;

enum Texture { kGun, kSilencer, kGoldGun, kLaserFirst, kTextureCount = kLaserFirst + 4,
               kGoldSilencer = kTextureCount };  // made here, after the file's

struct File {
    bool read = false, good = false;
    std::vector<pcmodel::Texture> textures;
    Model meshes[kMeshCount];
    Model gold[kHandParts];
} g_file;

// what a mesh of the level is
struct Is {
    enum { kOther, kPart, kHidden } what = kOther;
    int ours = kNone;
    bool gold = false;
};

struct Buffers {
    uint32_t vertex = 0, index = 0;
    bool tried = false;
};

struct Level {
    std::unordered_map<uint32_t, Is> known;  // by the mesh's record
    std::vector<uint16_t> slots;
    bool tried_slots = false;
    Buffers buffers[kMeshCount + kHandParts];
} g_level;
save::Keep g_keep{g_level};

Model& ModelAt(int i) { return i < kMeshCount ? g_file.meshes[i] : g_file.gold[i - kMeshCount]; }

// A dark DXT1 picture in gold, its light and dark spread out from brown to pale yellow as the gold gun's are: only the
// two colours of each block change, and with them those between.
pcmodel::Texture Gilded(pcmodel::Texture t) {
    constexpr float kWhite = 60;  // as light as the silencer gets, but for its edge
    constexpr float kAt[] = {0, 0.4f, 0.75f, 1};
    constexpr float kRamp[][3] = {{40, 24, 4}, {150, 102, 24}, {214, 164, 56}, {255, 226, 140}};
    auto gild = [&](uint16_t c) {
        float grey = 0.299f * float(c >> 11) * 255 / 31 + 0.587f * float(c >> 5 & 63) * 255 / 63 + 0.114f * float(c & 31) * 255 / 31;
        float light = std::pow(std::min(grey / kWhite, 1.0f), 0.7f);
        int i = light < kAt[1] ? 0 : light < kAt[2] ? 1 : 2;
        float share = (light - kAt[i]) / (kAt[i + 1] - kAt[i]);
        auto level = [&](int channel, float most) {
            float v = kRamp[i][channel] + (kRamp[i + 1][channel] - kRamp[i][channel]) * share;
            return uint16_t(std::lround(v / 255 * most));
        };
        return uint16_t(level(0, 31) << 11 | level(1, 63) << 5 | level(2, 31));
    };
    for (size_t at = 0; at + 8 <= t.dxt.size(); at += 8) {
        uint16_t colours[2];
        uint32_t picks;
        std::memcpy(colours, &t.dxt[at], 4);
        std::memcpy(&picks, &t.dxt[at + 4], 4);
        bool four = colours[0] > colours[1];  // the order of the two says how many colours the block has
        for (uint16_t& c : colours) c = gild(c);
        if (four && colours[0] == colours[1]) {
            picks = 0;
        } else if (four != (colours[0] > colours[1])) {
            std::swap(colours[0], colours[1]);
            picks ^= four ? 0x55555555 : ~(picks >> 1) & 0x55555555;  // of three colours only the two ends change places
        }
        if (!four) {  // the fourth is black then, for which the darker end does: it is the first now
            uint32_t black = picks & picks >> 1 & 0x55555555;
            picks &= ~(black * 3);
        }
        std::memcpy(&t.dxt[at], colours, 4);
        std::memcpy(&t.dxt[at + 4], &picks, 4);
    }
    return t;
}

// "PCP1"; the textures: the gun, the silencer, the gun in gold, the laser's four; then the meshes, whose groups name
// their texture
void Read() {
    g_file.read = true;
    std::ifstream in(game::Resource("xray") / "p99.pcp", std::ios::binary);
    if (!in) return;
    pcmodel::Reader r;
    r.b.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    constexpr uint32_t kMagic = 0x31504350;
    bool good = r.Word() == kMagic && r.Word() == kTextureCount;
    for (int t = 0; good && t < kTextureCount; t++) g_file.textures.push_back(pcmodel::ReadTexture(r));
    good = good && r.Word() == kMeshCount;
    for (int i = 0; good && i < kMeshCount; i++) good = pcmodel::ReadMesh(r, g_file.meshes[i]);
    g_file.good = good && r.ok;
    if (g_file.good) {
        g_file.textures.push_back(Gilded(g_file.textures[kSilencer]));
        using gpu::surfaces::Kind;
        constexpr std::pair<int, Kind> kKinds[] = {
            {kGun, Kind::SteelPcP99}, {kSilencer, Kind::Steel}, {kGoldGun, Kind::Gold}, {kGoldSilencer, Kind::Gold}};
        for (auto [i, kind] : kKinds) {
            const pcmodel::Texture& t = g_file.textures[size_t(i)];
            if (t.dxt.size() >= size_t(t.width) * t.height / 2) {
                gpu::surfaces::Add(kind, t.width, t.height, t.dxt.data());
            }
        }
    }
    for (int i = 0; i < kHandParts; i++) g_file.gold[i].mesh = g_file.meshes[i].mesh;
    LOGR("pc pistol: p99.pcp %s", g_file.good ? "read" : "is not for this version");
}

std::string_view Name(uint32_t at) {
    const char* name = &G<char>(at);
    return {name, strnlen(name, kNameSize)};
}

bool Fits(uint32_t record, const Part& part) {
    uint32_t count = record ? R32(record + kMeshVertices) : 0;
    return count && (count == part.vertices || count == part.in_match) && Name(record + kMeshName) == part.name;
}

bool Gold(uint32_t grip) {
    uint32_t groups = R32(grip + kMeshGroups), slot = groups ? G<uint16_t>(groups) : 0;
    uint32_t texture = slot && slot < kTableSize ? R32(kTextures + slot * 4) : 0;
    if (!texture) return false;
    std::string name(Name(texture + kTextureName));
    std::ranges::transform(name, name.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return name.find("gold") != std::string::npos;
}

Is Look(uint32_t mesh, uint32_t record) {
    for (const Part& whole : kWhole)
        if (Fits(record, whole)) return {Is::kPart, whole.ours};
    for (uint32_t i = 0; i < std::size(kParts) && i < mesh; i++) {
        if (!Fits(record, kParts[i])) continue;
        uint32_t first = mesh - i;
        if (first + std::size(kParts) > kTableSize) return {};
        for (uint32_t k = 0; k < std::size(kParts); k++)
            if (!Fits(R32(kMeshes + (first + k) * 4), kParts[k])) return {};
        bool gold = Gold(R32(kMeshes + first * 4));
        if (gold && kParts[i].ours == kLaser) return {};
        return {kParts[i].ours == kNone ? Is::kHidden : Is::kPart, kParts[i].ours, gold};
    }
    return {};
}

uint32_t Built(X86Context& ctx, int i) {
    Level& level = g_level;
    if (!level.tried_slots) {
        level.tried_slots = true;
        level.slots = pcmodel::MakeSlots(ctx, g_file.textures);
    }
    if (level.slots.empty()) return 0;
    Model& m = ModelAt(i);
    Buffers& b = level.buffers[i];
    if (!b.tried) {
        pcmodel::Layout l(m);
        std::vector<uint16_t> slots;
        size_t table = pcmodel::kHeader + size_t(l.count) * pcmodel::kVertexSize + 1 + size_t(l.indices) * 2 + 3;
        for (uint32_t g = 0; g < l.groups; g++) {
            uint32_t texture = m.mesh[table + g * 12];
            if (i >= kMeshCount) texture = texture == kSilencer ? kGoldSilencer : texture == kGun ? kGoldGun : texture;
            if (texture >= level.slots.size()) return 0;
            slots.push_back(level.slots[texture]);
        }
        m.tried = false;
        pcmodel::Build(ctx, m, 1, slots);
        b = {m.vertex_buffer, m.index_buffer, true};
    }
    return b.vertex && b.index ? m.data : 0;
}

}  // namespace

game::PistolPart game::PcPistolPart(X86Context& ctx, uint32_t mesh) {
    if (!Opt().pc_pistol || !mesh || mesh >= kTableSize) return {};
    if (!g_file.read) Read();
    uint32_t record = g_file.good ? R32(kMeshes + mesh * 4) : 0;
    if (!record) return {};
    auto [it, fresh] = g_level.known.try_emplace(record);
    if (fresh) it->second = Look(mesh, record);
    const Is is = it->second;
    switch (is.what) {
        case Is::kOther: return {};
        case Is::kHidden: return {true, 0};
        case Is::kPart: break;
    }
    uint32_t ours = Built(ctx, is.gold ? kMeshCount + is.ours : is.ours);
    if (!ours) return {};
    return {true, ours};
}

void game::FreePcPistol(X86Context& ctx) {
    for (const Buffers& b : g_level.buffers) FreeMeshBuffers(ctx, b.vertex, b.index);
    g_level = {};
}

void game::ForgetPcPistolBuffers() {
    for (Buffers& b : g_level.buffers) b.vertex = b.index = 0;
}
