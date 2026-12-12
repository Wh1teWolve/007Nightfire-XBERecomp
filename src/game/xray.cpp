#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <bit>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "core/log.h"
#include "gpu/texture.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// The PC version's x-ray glasses, back as a third vision mode. On the console, Back cycles the glasses through off,
// night vision (1) and infrared (2); 0xB4EC0 runs it for a player each frame. Here infrared steps on to x-ray (3) and
// x-ray back to off. While it is on, some characters' clothes textures show what the PC version showed instead: the
// PC's own underwear textures where its characters share the console's art (Kiko's party dress, Alura's combat
// outfit), as DXT1 files in xray\ beside nightfire.exe that tools/xray/make_xray.py makes from the player's own PC
// disc. They are the game's art, so they are not in git.
//
// A loaded texture keeps its "KXT" record in memory: the name at +0x34, and at +0x54 the number of the texture the
// loader (0xDDF90) made over the pixels that follow, in the engine's table of D3D textures (0x2CC400). The pixels are written over in place and
// the texture marked for upload again; turning x-ray off puts the saved pixels back.
//
// Where the console's clothes hide no body (the party girls' floor-length gowns), x-ray draws another mesh instead:
// the console character with the PC's underwear body in place of the gown, skinned to the console skeleton, from
// xray\*.xrm (the same tool makes them). A mesh record ("KXE") is matched by its vertices when the loader (0xDE220)
// registers it; the swap is then built in contiguous memory beside it with the game's own vertex and index buffer
// calls, and drawn in place of the original (0xDDE50) while x-ray is on. Its new textures get records of their own in
// free slots at the top of the texture table. Level loads (0xE02E0) and the buffer reset (0xE7370) let them go.
//
// The castle's guards are the PC's skeletons with a pistol under the jacket. The pistol is a group of its own, left
// out once the guard has a weapon in hand.
namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kViews = 0x1F661C;     // a view each player, its vision mode a word at +0x206
constexpr uint32_t kVisionMode = 0x206;
constexpr uint32_t kPlayerView = 0x8DE;   // byte, in the player
constexpr uint32_t kBattery = 0x8B0;      // float, in the player: the glasses' charge left
constexpr uint32_t kHud = 0x770;          // in the player; the infrared panel's shown byte at +0x204, made at +0x207
constexpr uint32_t kInfraredShown = 0x204;
constexpr uint32_t kInfraredMade = 0x207;
constexpr uint32_t kInfraredTime = 0x202;
constexpr uint32_t kPanelShown = 0x1C;  // byte, in a panel
constexpr uint32_t kActionStates = 0x1FE7D4;  // player 1's action state bytes, 0x158 apart
constexpr uint32_t kPlayerStates = 0x158;
constexpr uint32_t kVisionAction = 13;
constexpr uint8_t kPressed = 4;
constexpr uint16_t kInfrared = 2;
constexpr uint16_t kXray = 3;

constexpr uint32_t kRecordMagic = 0x0654584B;  // "KXT" 6
constexpr uint32_t kRecordName = 0x34;
constexpr uint32_t kRecordTexture = 0x54;
constexpr uint32_t kD3DTextures = 0x2CC400;  // the engine's textures by number, 0x24 apart
constexpr uint32_t kNameSize = 0x20;
constexpr uint32_t kDxt1 = 0x0C;

struct Swap {
    std::string name;          // the console texture
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> dxt;  // its x-ray pixels, every level
};

struct Applied {
    uint32_t record, data;
    size_t swap;
    std::vector<uint8_t> saved;
};

// a mesh to draw instead in x-ray, as xray\<name>.xrm holds it
struct MeshSwap {
    uint32_t vertices = 0, indices = 0, hash = 0;  // the console mesh it replaces
    std::vector<uint8_t> record;                   // header, vertices, indices and group table, as the loader reads
    std::vector<int16_t> group_texture;            // a group's texture: -1 the original's, else one of these
    struct Texture {
        uint32_t like_group = 0;  // the group whose texture it has the size and format of
        uint32_t width = 0, height = 0;
        std::vector<uint8_t> dxt;
    };
    std::vector<Texture> textures;
    int holstered = -1;  // the group that is a hidden weapon
};

struct Built {
    uint32_t mesh, original, record, memory, size;
    uint32_t vertex_buffer, index_buffer;
    std::vector<uint32_t> slots;     // its textures' records' table slots
    std::vector<uint32_t> textures;  // and their numbers in the engine's table
    uint32_t holstered = 0;          // the hidden weapon's entry in the group table
    uint32_t holstered_count = 0;    // and its triangles
};

constexpr uint32_t kCharacter = 0xB8;       // in an object: its weapon in hand a signed byte at +0x52
constexpr uint32_t kWeaponInHand = 0x52;
constexpr int kUnarmed = 1;

constexpr uint32_t kMeshMagic = 0x0645584B;  // "KXE" 6
constexpr uint32_t kMeshes = 0x2A0E68;      // the loaded meshes' records
constexpr uint32_t kTextures = 0x2ABE80;    // the loaded textures' records
constexpr uint32_t kTextureCount = 0x19480C;
constexpr uint32_t kTableSize = 0x800;
constexpr uint32_t kMakeVertexBuffer = 0xE4680;  // (count, data, skinned, 0)
constexpr uint32_t kMakeIndexBuffer = 0xE4890;   // (count, data)
constexpr uint32_t kMakeTexture = 0xE4400;       // (width, height, format, levels, pixels, 0), a number or 0
constexpr uint32_t kFreeTexture = 0xE4F00;       // (number)
constexpr uint32_t kMakeDxt1 = 3;
constexpr uint32_t kFreeVertexBuffer = 0xE64C0;  // (buffer)
constexpr uint32_t kRelease = 0x1050B0;          // a D3D resource, stdcall
constexpr uint32_t kIndexBuffers = 0x2F0CF8;     // 0x1C apart; the resource first, its size at +8
constexpr uint32_t kIndexBufferBytes = 0x2C6FD8;
constexpr uint32_t kVertexSize = 32;

// the D3D texture a number stands for
uint32_t D3DTexture(uint32_t number) { return number && number < kTableSize ? R32(kD3DTextures + number * 0x24) : 0; }

std::vector<Swap> g_swaps;
std::vector<MeshSwap> g_meshes;
std::vector<Built> g_built;
bool g_on = false;
uint32_t g_drawn = 0;  // the character being drawn
std::vector<Applied> g_applied;
bool g_loaded = false;

std::wstring Folder() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring s = path;
    return s.substr(0, s.find_last_of(L"\\/") + 1) + L"xray\\";
}

// xray\<texture>.xry: "XRY1", width, height, then DXT1 levels down to 1x1
void LoadMeshes();

void Load() {
    g_loaded = true;
    LoadMeshes();
    WIN32_FIND_DATAW f;
    std::wstring dir = Folder();
    HANDLE h = FindFirstFileW((dir + L"*.xry").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) {
        LOGR("xray: no textures in xray\\ (tools/xray/make_xray.py makes them from the PC disc)");
        return;
    }
    do {
        std::ifstream in(dir + f.cFileName, std::ios::binary);
        std::vector<uint8_t> b((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (b.size() < 12 || std::memcmp(b.data(), "XRY1", 4)) continue;
        Swap s;
        std::memcpy(&s.width, b.data() + 4, 4);
        std::memcpy(&s.height, b.data() + 8, 4);
        s.dxt.assign(b.begin() + 12, b.end());
        std::wstring n = f.cFileName;
        n.resize(n.size() - 4);
        s.name.assign(n.begin(), n.end());
        g_swaps.push_back(std::move(s));
    } while (FindNextFileW(h, &f));
    FindClose(h);
    LOGR("xray: %u textures", unsigned(g_swaps.size()));
}

uint32_t Hash(const uint8_t* p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}

// xray\<name>.xrm: "XRM1", vertices, indices, hash of the console mesh; the record's size and bytes; the group count
// and each group's texture (i16, -1 the original's); the texture count and each: like_group, width, height, size, DXT1;
// then, if it has one, the hidden weapon's group, whose strip starts with an empty triangle
void LoadMeshes() {
    WIN32_FIND_DATAW f;
    std::wstring dir = Folder();
    HANDLE h = FindFirstFileW((dir + L"*.xrm").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        std::ifstream in(dir + f.cFileName, std::ios::binary);
        std::vector<uint8_t> b((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        size_t p = 0;
        auto u32 = [&](uint32_t& v) {
            if (p + 4 > b.size()) return false;
            std::memcpy(&v, b.data() + p, 4);
            p += 4;
            return true;
        };
        auto bytes = [&](std::vector<uint8_t>& v, uint32_t n) {
            if (p + n > b.size()) return false;
            v.assign(b.begin() + p, b.begin() + p + n);
            p += n;
            return true;
        };
        MeshSwap m;
        uint32_t magic, size, groups, textures;
        bool ok = u32(magic) && magic == 0x314D5258 && u32(m.vertices) && u32(m.indices) && u32(m.hash) && u32(size) &&
                  bytes(m.record, size) && u32(groups);
        for (uint32_t g = 0; ok && g < groups; g++) {
            uint32_t t;
            ok = u32(t);
            m.group_texture.push_back(int16_t(t));
        }
        ok = ok && u32(textures);
        for (uint32_t t = 0; ok && t < textures; t++) {
            MeshSwap::Texture x;
            ok = u32(x.like_group) && u32(x.width) && u32(x.height) && u32(size) && bytes(x.dxt, size);
            m.textures.push_back(std::move(x));
        }
        uint32_t holstered;
        if (ok && u32(holstered) && holstered < groups) m.holstered = int(holstered);
        if (ok && m.record.size() >= 0x60)
            g_meshes.push_back(std::move(m));
        else
            LOGR("xray: %ls is not a mesh file", f.cFileName);
    } while (FindNextFileW(h, &f));
    FindClose(h);
    LOGR("xray: %u meshes", unsigned(g_meshes.size()));
}

const MeshSwap* MatchMesh(uint32_t record) {
    if (!record || R32(record) != kMeshMagic) return nullptr;
    uint32_t vertices = R32(record + 8), indices = R32(record + 12);
    for (const MeshSwap& m : g_meshes)
        if (m.vertices == vertices && m.indices == indices &&
            m.hash == Hash(&G<uint8_t>(record + 0x60), size_t(vertices) * kVertexSize))
            return &m;
    return nullptr;
}

uint32_t FreeSlot() {
    for (uint32_t s = kTableSize - 1; s > R32(kTextureCount) && s > 0; s--)
        if (!R32(kTextures + s * 4)) return s;
    return 0;
}

// the swap for a mesh just loaded as number mesh from original, built beside it
void Build(X86Context& ctx, const MeshSwap& m, uint32_t mesh, uint32_t original) {
    uint32_t groups = R32(original + 0x10);
    uint32_t table = R32(original + 0x54);
    if (m.group_texture.size() != groups) return;
    for (int16_t t : m.group_texture)
        if (t >= int(m.textures.size())) return;
    uint32_t count, indices;
    std::memcpy(&count, m.record.data() + 8, 4);
    std::memcpy(&indices, m.record.data() + 12, 4);
    // the textures' records and D3D headers after the mesh, their pixels after those, 256 aligned
    size_t at = (m.record.size() + 255) & ~size_t(255);
    size_t heads = at;
    at += m.textures.size() * 0x80;
    std::vector<size_t> pixels;
    for (const auto& t : m.textures) {
        pixels.push_back(at);
        at = (at + t.dxt.size() + 255) & ~size_t(255);
    }
    uint32_t memory = mem::AllocContiguous(uint32_t(at), 0, 0xFFFFFFFF, 0x1000);
    if (!memory) {
        LOGR("xray: no memory for a mesh");
        return;
    }
    std::memcpy(&G<uint8_t>(memory), m.record.data(), m.record.size());
    Built b{mesh, original, memory, memory, uint32_t(at), 0, 0, {}, {}};
    for (size_t i = 0; i < m.textures.size(); i++) {
        const auto& t = m.textures[i];
        uint32_t like = R32(kTextures + G<uint16_t>(table + t.like_group * 12) * 4);
        uint32_t slot = FreeSlot();
        // the record copied from one of the mesh's own; levels down to 4 pixels, as the game's textures have
        uint32_t record = memory + uint32_t(heads + i * 0x80), data = memory + uint32_t(pixels[i]);
        uint32_t levels = std::max(std::bit_width(std::min(t.width, t.height)), 3) - 2;
        std::memcpy(&G<uint8_t>(data), t.dxt.data(), t.dxt.size());
        uint32_t number = like && slot ? kernel::CallGuest(ctx, kMakeTexture, {t.width, t.height, kMakeDxt1, levels, data, 0}) : 0;
        if (!number) {
            LOGR("xray: no room for a mesh's texture");
            for (uint32_t s : b.slots) W32(kTextures + s * 4, 0);
            for (uint32_t n : b.textures) kernel::CallGuest(ctx, kFreeTexture, {n});
            mem::FreeContiguous(memory);
            return;
        }
        std::memcpy(&G<uint8_t>(record), &G<uint8_t>(like), 0x54);
        W32(record + 0x24, 1);  // one picture
        W32(record + 0x28, 1);
        W32(record + kRecordTexture, number);
        gpu::MarkDirty(D3DTexture(number));
        b.textures.push_back(number);
        W32(kTextures + slot * 4, record);
        b.slots.push_back(slot);
    }
    uint32_t r = memory;
    W32(r + 0x4C, kernel::CallGuest(ctx, kMakeVertexBuffer, {count, r + 0x60, 1, 0}));
    uint32_t index_data = r + 0x60 + count * kVertexSize + 3;
    W32(r + 0x50, kernel::CallGuest(ctx, kMakeIndexBuffer, {indices, index_data}));
    uint32_t mine = index_data + indices * 2 + 3;
    W32(r + 0x54, mine);
    W32(r + 0x58, R32(original + 0x58));  // the bone palettes and face shapes stay the original's
    W32(r + 0x5C, R32(original + 0x5C));
    for (uint32_t g = 0; g < groups; g++) {
        int16_t t = m.group_texture[g];
        G<uint16_t>(mine + g * 12) = t < 0 ? G<uint16_t>(table + g * 12) : uint16_t(b.slots[t]);
        G<uint16_t>(mine + g * 12 + 2) = G<uint16_t>(table + g * 12 + 2);
    }
    if (m.holstered >= 0) {
        b.holstered = mine + m.holstered * 12;
        b.holstered_count = R32(b.holstered + 4);
    }
    b.vertex_buffer = R32(r + 0x4C);
    b.index_buffer = R32(r + 0x50);
    g_built.push_back(std::move(b));
    LOGR("xray: mesh %u has an x-ray body", mesh);
}

void FreeBuilt(X86Context& ctx) {
    for (const Built& b : g_built) {
        if (b.vertex_buffer) kernel::CallGuest(ctx, kFreeVertexBuffer, {b.vertex_buffer});
        if (b.index_buffer) {
            uint32_t slot = kIndexBuffers + b.index_buffer * 0x1C;
            if (R32(slot)) kernel::CallGuest(ctx, kRelease, {R32(slot)});
            W32(kIndexBufferBytes, R32(kIndexBufferBytes) - R32(slot + 8));
            W32(slot, 0);
            W32(slot + 8, 0);
        }
        for (uint32_t n : b.textures) kernel::CallGuest(ctx, kFreeTexture, {n});
        for (uint32_t s : b.slots)
            if (R32(kTextures + s * 4) - b.memory < b.size) W32(kTextures + s * 4, 0);
        mem::FreeContiguous(b.memory);
    }
    g_built.clear();
}

// the loaded records named as a swap, found in contiguous memory where the loader puts them
void Apply() {
    if (!g_loaded) Load();
    if (g_swaps.empty()) return;
    for (uint32_t va = mem::kContiguousBase; va < mem::kContiguousBase + mem::kPhysicalSize; va += mem::kPage) {
        if (!mem::IsCommitted(va)) continue;
        const uint8_t* page = &G<uint8_t>(va);
        for (uint32_t o = 0; o + 4 <= mem::kPage; o += 4) {
            uint32_t magic;
            std::memcpy(&magic, page + o, 4);
            if (magic != kRecordMagic) continue;
            uint32_t record = va + o;
            if (record + kRecordTexture + 4 > mem::kContiguousBase + mem::kPhysicalSize) continue;
            char name[kNameSize + 1] = {};
            std::memcpy(name, &G<char>(record + kRecordName), kNameSize);
            for (size_t i = 0; i < g_swaps.size(); i++) {
                const Swap& s = g_swaps[i];
                if (s.name != name) continue;
                gpu::TextureDesc d;
                uint32_t texture = D3DTexture(R32(record + kRecordTexture));
                if (!gpu::Describe(texture, d) || d.format != kDxt1 || d.width != s.width || d.height != s.height) {
                    LOGR("xray: %s is not a %ux%u DXT1 texture here", name, s.width, s.height);
                    break;
                }
                size_t size = std::min<size_t>(gpu::TotalSize(d), s.dxt.size());
                Applied a{record, d.data, i, std::vector<uint8_t>(size)};
                std::memcpy(a.saved.data(), &G<uint8_t>(d.data), size);
                std::memcpy(&G<uint8_t>(d.data), s.dxt.data(), size);
                gpu::MarkDirty(texture);
                g_applied.push_back(std::move(a));
                break;
            }
        }
    }
    LOGR("xray: on, %u textures swapped", unsigned(g_applied.size()));
}

// only where the texture is still the one swapped: a level loaded since has put others there
void Restore() {
    for (const Applied& a : g_applied) {
        const Swap& s = g_swaps[a.swap];
        if (std::strncmp(&G<char>(a.record + kRecordName), s.name.c_str(), kNameSize) ||
            std::memcmp(&G<uint8_t>(a.data), s.dxt.data(), a.saved.size()))
            continue;
        std::memcpy(&G<uint8_t>(a.data), a.saved.data(), a.saved.size());
        gpu::MarkDirty(D3DTexture(R32(a.record + kRecordTexture)));
    }
    g_applied.clear();
}

uint32_t View(uint32_t player) { return R32(kViews + G<int8_t>(player + kPlayerView) * 4); }

// the infrared panel (its tint and the charge meter) stands in for x-ray's own
void ShowPanel(uint32_t player, bool shown) {
    uint32_t hud = R32(player + kHud);
    if (!hud || !G<uint8_t>(hud + kInfraredMade)) return;
    G<uint8_t>(hud + kInfraredShown) = shown;
    G<uint16_t>(hud + kInfraredTime) = 0;
}

bool VisionPressed(uint32_t player) {
    int8_t index = G<int8_t>(player + kPlayerView);
    return index >= 0 && (G<uint8_t>(kActionStates + index * kPlayerStates + kVisionAction) & kPressed);
}

}  // namespace

// a player's glasses each frame, the player in eax: Back steps the vision mode on, the charge runs down while one is on
X86_EXTERN_FUNC(__imp__sub_000B4EC0);
X86_FUNC(sub_000B4EC0) {
    uint32_t player = ctx.eax;
    uint32_t view = player ? View(player) : 0;
    uint16_t before = view ? G<uint16_t>(view + kVisionMode) : 0;
    bool pressed = view && VisionPressed(player);
    __imp__sub_000B4EC0(ctx, base);
    if (!view) return;
    uint16_t& mode = G<uint16_t>(view + kVisionMode);
    if (before == kInfrared && mode == 0 && pressed) {
        mode = kXray;
        ShowPanel(player, true);
    } else if (before == kXray && (pressed || G<float>(player + kBattery) <= 0)) {
        mode = 0;
        ShowPanel(player, false);
    }
    bool on = mode == kXray;
    g_on = on;
    if (on && g_applied.empty())
        Apply();
    else if (!on && !g_applied.empty())
        Restore();
}

// A glasses panel's full-screen layers are toned down to this much of the game's. Its items are at +8, an item's
// colour at +0x10 with the alpha in the low byte.
constexpr float kFilter = 0.6f;

void SetLayer(uint32_t panel, int i, float alpha) {
    uint32_t items = R32(panel + 8), item = items ? R32(items + i * 4) : 0;
    if (item) W32(item + 0x10, (R32(item + 0x10) & ~0xFFu) | uint32_t(alpha + 0.5f));
}

// the noise: its alpha is drawn anew each frame the game isn't paused
void SoftenNoise(uint32_t panel) {
    uint32_t items = R32(panel + 8), item = items ? R32(items) : 0;
    if (item && !G<uint8_t>(R32(0x1F662C) + 0x29)) SetLayer(panel, 0, float(R32(item + 0x10) & 0xFF) * kFilter);
}

// the night vision panel each frame (player, panel), cdecl: noise, a white layer added, red and blue taken away
X86_EXTERN_FUNC(__imp__sub_000B3DA0);
X86_FUNC(sub_000B3DA0) {
    uint32_t panel = R32(ctx.esp + 8);
    __imp__sub_000B3DA0(ctx, base);
    if (!G<uint8_t>(panel + kPanelShown)) return;
    SoftenNoise(panel);
    SetLayer(panel, 1, 0x7F * kFilter);
    // this blend pays no heed to alpha, and 0x7F is already all of a colour
    uint32_t taken = uint32_t(0x7F * kFilter), item = R32(R32(panel + 8) + 8);
    W32(item + 0x10, taken << 24 | taken << 8 | 0xFF);
}

// the infrared panel each frame (player, panel), cdecl: noise and a blue layer added. X-ray borrows it for the charge
// bar, with neither, so its bodies are seen as they are
X86_EXTERN_FUNC(__imp__sub_000B3EE0);
X86_FUNC(sub_000B3EE0) {
    uint32_t player = R32(ctx.esp + 4);
    uint32_t panel = R32(ctx.esp + 8);
    uint32_t view = player ? View(player) : 0;
    bool xray = view && G<uint16_t>(view + kVisionMode) == kXray;
    if (xray) G<uint16_t>(view + kVisionMode) = kInfrared;
    __imp__sub_000B3EE0(ctx, base);
    if (xray) G<uint16_t>(view + kVisionMode) = kXray;
    if (!G<uint8_t>(panel + kPanelShown)) return;
    if (xray)
        SetLayer(panel, 0, 0);
    else
        SoftenNoise(panel);
    SetLayer(panel, 1, xray ? 0 : 0xFF * kFilter);
}

// a mesh record loaded (cdecl, a load item whose +4 holds the record, and on return the mesh's number)
X86_EXTERN_FUNC(__imp__sub_000DE220);
X86_FUNC(sub_000DE220) {
    if (!g_loaded) Load();
    uint32_t item = R32(ctx.esp + 4);
    uint32_t record = item ? R32(item + 4) : 0;
    const MeshSwap* m = g_meshes.empty() ? nullptr : MatchMesh(record);
    __imp__sub_000DE220(ctx, base);
    uint32_t mesh = item ? R32(item + 4) : 0;
    if (m && mesh && R32(kMeshes + mesh * 4) == record) Build(ctx, *m, mesh, record);
}

// a character's mesh drawn (mesh, matrix, object, bones)
X86_EXTERN_FUNC(__imp__sub_000E0960);
X86_FUNC(sub_000E0960) {
    g_drawn = R32(ctx.esp + 12);
    __imp__sub_000E0960(ctx, base);
    g_drawn = 0;
}

// a mesh drawn, its number at +4 of the object (esi): the x-ray one in its place while x-ray is on
X86_EXTERN_FUNC(__imp__sub_000DDE50);
X86_FUNC(sub_000DDE50) {
    if (!g_on || g_built.empty()) {
        __imp__sub_000DDE50(ctx, base);
        return;
    }
    uint32_t character = g_drawn ? R32(g_drawn + kCharacter) : 0;
    bool armed = character && G<int8_t>(character + kWeaponInHand) > kUnarmed;
    for (const Built& b : g_built) {
        if (R32(kMeshes + b.mesh * 4) != b.original) continue;
        W32(kMeshes + b.mesh * 4, b.record);
        if (b.holstered) W32(b.holstered + 4, armed ? 1 : b.holstered_count);
    }
    __imp__sub_000DDE50(ctx, base);
    for (const Built& b : g_built)
        if (R32(kMeshes + b.mesh * 4) == b.record) W32(kMeshes + b.mesh * 4, b.original);
}

// every texture, vertex and index buffer let go: the swaps' with them
X86_EXTERN_FUNC(__imp__sub_000E7370);
X86_FUNC(sub_000E7370) {
    __imp__sub_000E7370(ctx, base);
    for (Built& b : g_built) {
        b.vertex_buffer = b.index_buffer = 0;
        b.textures.clear();
    }
}

// the mesh and texture tables emptied for a level
X86_EXTERN_FUNC(__imp__sub_000E02E0);
X86_FUNC(sub_000E02E0) {
    FreeBuilt(ctx);
    __imp__sub_000E02E0(ctx, base);
}
