#define NOMINMAX
#include <windows.h>
#include <algorithm>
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
// A loaded texture keeps its "KXT" record in memory: the name at +0x34, and at +0x54 the D3D texture the loader
// (0xDDF90) made over the pixels that follow. The pixels are written over in place and the texture marked for
// upload again; turning x-ray off puts the saved pixels back.
namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kViews = 0x1F661C;     // a view each player, its vision mode a word at +0x206
constexpr uint32_t kVisionMode = 0x206;
constexpr uint32_t kPlayerView = 0x8DE;   // byte, in the player
constexpr uint32_t kBattery = 0x8B0;      // float, in the player: the glasses' charge left
constexpr uint32_t kHud = 0x770;          // in the player; the infrared panel's shown byte at +0x204, made at +0x207
constexpr uint32_t kInfraredShown = 0x204;
constexpr uint32_t kInfraredMade = 0x207;
constexpr uint32_t kInfraredTime = 0x202;
constexpr uint32_t kActionStates = 0x1FE7D4;  // player 1's action state bytes, 0x158 apart
constexpr uint32_t kPlayerStates = 0x158;
constexpr uint32_t kVisionAction = 13;
constexpr uint8_t kPressed = 4;
constexpr uint16_t kInfrared = 2;
constexpr uint16_t kXray = 3;

constexpr uint32_t kRecordMagic = 0x0654584B;  // "KXT" 6
constexpr uint32_t kRecordName = 0x34;
constexpr uint32_t kRecordTexture = 0x54;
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

std::vector<Swap> g_swaps;
std::vector<Applied> g_applied;
bool g_loaded = false;

std::wstring Folder() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring s = path;
    return s.substr(0, s.find_last_of(L"\\/") + 1) + L"xray\\";
}

// xray\<texture>.xry: "XRY1", width, height, then DXT1 levels down to 1x1
void Load() {
    g_loaded = true;
    WIN32_FIND_DATAW f;
    std::wstring dir = Folder();
    HANDLE h = FindFirstFileW((dir + L"*.xry").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) {
        LOGI("xray: no textures in xray\\ (tools/xray/make_xray.py makes them from the PC disc)");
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
    LOGI("xray: %u textures", unsigned(g_swaps.size()));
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
                uint32_t texture = R32(record + kRecordTexture);
                if (!gpu::Describe(texture, d) || d.format != kDxt1 || d.width != s.width || d.height != s.height) {
                    LOGI("xray: %s is not a %ux%u DXT1 texture here", name, s.width, s.height);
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
    LOGI("xray: on, %u textures swapped", unsigned(g_applied.size()));
}

// only where the texture is still the one swapped: a level loaded since has put others there
void Restore() {
    for (const Applied& a : g_applied) {
        const Swap& s = g_swaps[a.swap];
        if (std::strncmp(&G<char>(a.record + kRecordName), s.name.c_str(), kNameSize) ||
            std::memcmp(&G<uint8_t>(a.data), s.dxt.data(), a.saved.size()))
            continue;
        std::memcpy(&G<uint8_t>(a.data), a.saved.data(), a.saved.size());
        gpu::MarkDirty(R32(a.record + kRecordTexture));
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
    if (on && g_applied.empty())
        Apply();
    else if (!on && !g_applied.empty())
        Restore();
}

// the infrared panel each frame (player, panel), cdecl: its screen tint, for x-ray too in a colour of its own
X86_EXTERN_FUNC(__imp__sub_000B3EE0);
X86_FUNC(sub_000B3EE0) {
    uint32_t player = R32(ctx.esp + 4);
    uint32_t panel = R32(ctx.esp + 8);
    uint32_t view = player ? View(player) : 0;
    bool xray = view && G<uint16_t>(view + kVisionMode) == kXray;
    if (xray) G<uint16_t>(view + kVisionMode) = kInfrared;
    __imp__sub_000B3EE0(ctx, base);
    if (!xray) return;
    G<uint16_t>(view + kVisionMode) = kXray;
    uint32_t items = R32(panel + 8);
    uint32_t item = items ? R32(items) : 0;
    if (item) G<uint32_t>(item + 0x10) = (G<uint32_t>(item + 0x10) & 0xFF) | 0x60B0FF00;
}
