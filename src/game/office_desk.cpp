// Each desk has a mesh of its own, made the first time it is in view from the file's pieces: set where the level has them, and
// lit as the level's were, by the colours of those that lie nearest and face the same way.
#define NOMINMAX
#include <windows.h>

#include "game/office_desk.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "common/options.h"
#include "common/save_keep.h"
#include "core/log.h"
#include "game/bones.h"
#include "game/gadget_body.h"
#include "game/pc_guns.h"
#include "game/pc_model.h"
#include "kernel/memory.h"

namespace {

using bones::V;
using kernel::G;
using kernel::R32;

constexpr uint32_t kLevel = 0x1F658C, kNightShift = 0x0700000A, kPhoenixFire = 0x07000012, kLobby = 0x07000009, kLobbyFire = 0x07000013, kItemMesh = 4;
constexpr uint32_t kVertexCount = 0x08, kGroupCount = 0x10, kFlags = 0x20, kNameEnd = 0x4C, kVertices = 0x60;

struct Run {
    uint16_t from, to;  // corners of a mesh: the first and the one after the last
};
struct Place {
    float turn, x, z;
};
enum Colour : uint8_t { kGrey, kDark, kColours };
struct Desk {
    uint32_t level;
    const char* name;
    uint32_t vertices, groups;
    size_t place;
    Colour colour;
    size_t cord;
    float top, screen;  // heights: the desk's, and what the monitor's screen is measured from
    float size;         // of the keyboard, the mouse and the cord
    struct {
        float wide, high;
    } screen_size;  // of the monitor: three desks' had another, smaller glass
    Place monitor_at, keyboard_at, mouse_at;
    std::span<const Run> gone;
    bool mouse = true;
};
#include "game/office_desk.inc"

// ---- the file

enum Piece : size_t { kMonitor, kKeyboard, kMouse, kFirstCord, kPieces = kFirstCord + 5 };

struct File {
    bool good = false;
    pcmodel::Model pieces[kPieces];
    std::vector<pcmodel::Texture> pictures;  // by colour
};

const File& TheFile() {
    static File& file = *new File;
    static bool read = false;
    if (read) return file;
    read = true;
    constexpr uint32_t kMagic = 0x314B444F;  // "ODK1"
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    const std::wstring exe = path;
    std::ifstream in(exe.substr(0, exe.find_last_of(L"\\/") + 1) + L"models\\office_desk.pcg", std::ios::binary);
    pcmodel::Reader r;
    if (in) r.b.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    file.good = r.Word() == kMagic;
    for (pcmodel::Model& piece : file.pieces) file.good = file.good && pcmodel::ReadMesh(r, piece) && pcmodel::Word(piece, 16) == 1;
    for (size_t i = 0; file.good && i < kColours; i++) file.pictures.push_back(pcmodel::ReadTexture(r));
    file.good = file.good && r.ok;
    LOGR("office desks: %s", file.good ? "read" : "their file in models is missing or not for this version");
    return file;
}

// ---- a desk's mesh

struct Corner {
    V at;
    uint32_t normal, colour;
    float u, v;
};
static_assert(sizeof(Corner) == pcmodel::kVertexSize);

// packed in 11, 11 and 10 bits
V Unpacked(uint32_t n) { return {float(int32_t(n << 21) >> 21) / 1023, float(int32_t(n << 10) >> 21) / 1023, float(int32_t(n) >> 22) / 511}; }
uint32_t Packed(V n) {
    const auto part = [](float f, float most, uint32_t mask) { return uint32_t(int32_t(std::lround(std::clamp(f, -1.0f, 1.0f) * most))) & mask; };
    return part(n.x, 1023, 0x7FF) | part(n.y, 1023, 0x7FF) << 11 | part(n.z, 511, 0x3FF) << 22;
}

V Turned(V p, float turn) {
    const float c = std::cos(turn), s = std::sin(turn);
    return {p.x * c + p.z * s, p.y, p.z * c - p.x * s};
}

constexpr float kDown = 1024;  // how far the level's own go
float& HeightOf(uint32_t record, uint32_t corner) { return G<Corner>(record + kVertices + corner * uint32_t(sizeof(Corner))).at.y; }
bool Hidden(const Desk& desk, uint32_t record) { return HeightOf(record, desk.gone[0].from) < -kDown / 2; }

struct Lit {
    V at, normal, colour;
};
std::vector<Lit> LitAs(const Desk& desk, uint32_t record) {
    std::vector<Lit> lit;
    const float back = Hidden(desk, record) ? kDown : 0;
    for (const Run& run : desk.gone) {
        for (uint32_t i = run.from; i < run.to; i++) {
            const Corner& c = G<Corner>(record + kVertices + i * uint32_t(sizeof(Corner)));
            lit.push_back({c.at + V{0, back, 0}, Unpacked(c.normal), {float(c.colour >> 16 & 0xFF), float(c.colour >> 8 & 0xFF), float(c.colour & 0xFF)}});
        }
    }
    return lit;
}

uint32_t LightAt(const std::vector<Lit>& lit, V at, V normal, Colour of) {
    constexpr float kNear = 0.03f;  // closer than this none counts for more
    V sum{};
    float all = 0;
    for (const Lit& l : lit) {
        const V apart = l.at - at;
        const float faces = std::max(bones::Dot(l.normal, normal) + 0.2f, 0.02f), away = bones::Dot(apart, apart) + kNear * kNear;
        const float share = faces * faces / (away * away);
        sum = sum + l.colour * share, all += share;
    }
    if (all <= 0) return 0xFF808080;
    // Most of the rooms' light is blue, and grey under it no longer grey: it has that much of its colour. The dark ones
    // stay to be seen where there is little of it.
    constexpr float kColour = 0.3f, kFull = 128, kDarkCurve = 0.75f;
    const V light = sum * (1 / all);
    const float bright = (light.x + light.y + light.z) / 3;
    const float more = of == kDark && bright > 0 && bright < kFull ? std::pow(bright / kFull, kDarkCurve - 1) : 1;
    const auto part = [&](float f) { return uint32_t(std::clamp((bright + (f - bright) * kColour) * more, 0.0f, 255.0f)); };
    return 0xFF000000 | part(light.x) << 16 | part(light.y) << 8 | part(light.z);
}

// the desk's pieces as one mesh of the engine's, a group each
std::vector<uint8_t> MeshOf(const Desk& desk, uint32_t record) {
    const std::vector<Lit> lit = LitAs(desk, record);
    std::vector<Corner> corners;
    std::vector<uint16_t> strip;
    std::vector<uint8_t> groups;
    uint32_t count = 0;
    for (const size_t n : {size_t(kMonitor), size_t(kKeyboard), size_t(kMouse), kFirstCord + desk.cord}) {
        if (n >= kMouse && !desk.mouse) continue;
        const pcmodel::Model& piece = TheFile().pieces[n];
        const Place& place = n == kMonitor ? desk.monitor_at : n == kKeyboard ? desk.keyboard_at : desk.mouse_at;
        const uint32_t vertices = pcmodel::Word(piece, 8), indices = pcmodel::Word(piece, 12), first = uint32_t(corners.size());
        const uint8_t* from = piece.mesh.data() + pcmodel::kHeader;
        corners.resize(first + vertices);
        std::memcpy(&corners[first], from, size_t(vertices) * sizeof(Corner));
        for (Corner& c : std::span(corners).subspan(first)) {
            constexpr float kFoot = 0.0155f;  // up to here it stands on the desk, however high the screen is
            const float floor = n == kMonitor && c.at.y > kFoot ? desk.screen : desk.top;
            const V normal = Turned(Unpacked(c.normal), place.turn);
            const V sized = n == kMonitor ? V{c.at.x * desk.screen_size.wide, c.at.y * desk.screen_size.high, c.at.z * desk.screen_size.high} : c.at * desk.size;
            c.at = Turned(sized, place.turn) + V{place.x, floor, place.z};
            c.normal = Packed(normal), c.colour = LightAt(lit, c.at, normal, desk.colour);
        }
        const uint8_t* own = from + size_t(vertices) * sizeof(Corner) + 1;
        for (uint32_t i = 0; i < indices; i++) {
            uint16_t index;
            std::memcpy(&index, own + size_t(i) * 2, sizeof index);
            strip.push_back(uint16_t(first + index));
        }
        const uint8_t* group = own + size_t(indices) * 2 + 3;
        groups.insert(groups.end(), group, group + 12);
        count++;
    }
    const uint32_t head[] = {pcmodel::Word(TheFile().pieces[0], 0), 0, uint32_t(corners.size()), uint32_t(strip.size()), count};
    std::vector<uint8_t> mesh(pcmodel::kHeader + corners.size() * sizeof(Corner) + 1 + strip.size() * 2 + 3 + groups.size());
    uint8_t* to = mesh.data();
    std::memcpy(to, head, sizeof head);
    std::memcpy(to += pcmodel::kHeader, corners.data(), corners.size() * sizeof(Corner));
    std::memcpy(to += corners.size() * sizeof(Corner) + 1, strip.data(), strip.size() * 2);
    std::memcpy(to + strip.size() * 2 + 3, groups.data(), groups.size());
    return mesh;
}

// ---- those of the level

struct Level {
    struct {
        uint32_t record = 0;  // the level's it was made for
        uint32_t ours = 0;    // 0 if it could not be
        uint32_t vertex = 0, index = 0;
    } desks[kPlaces];
    uint16_t slots[kColours] = {};
} g_level;
save::Keep g_keep{g_level};

uint32_t Made(X86Context& ctx, const Desk& desk, uint32_t record) {
    auto& made = g_level.desks[desk.place];
    if (made.record == record) return made.ours;
    const X86Context before = ctx;
    if (made.vertex || made.index) game::FreeMeshBuffers(ctx, made.vertex, made.index);
    made = {.record = record};
    uint16_t& slot = g_level.slots[desk.colour];
    if (!slot)
        if (const std::vector<uint16_t> slots = pcmodel::MakeSlots(ctx, {TheFile().pictures[desk.colour]}); !slots.empty()) slot = slots[0];
    if (slot) {
        static pcmodel::Model models[kPlaces];  // whose memory is theirs for good: a desk is as large in either level
        pcmodel::Model& m = models[desk.place];
        m.mesh = MeshOf(desk, record);
        m.tried = false, m.vertex_buffer = m.index_buffer = 0;
        const std::vector<uint16_t> slots(pcmodel::Word(m, 16), slot);
        const bool good = pcmodel::Build(ctx, m, 1, slots);
        made.vertex = m.vertex_buffer, made.index = m.index_buffer;
        if (good) {
            made.ours = m.data;
            std::memcpy(&G<uint8_t>(m.data + kFlags), &G<uint8_t>(record + kFlags), kNameEnd - kFlags);
        }
        m.mesh = {};
    }
    ctx = before;
    return made.ours;
}

const Desk* DeskOf(uint32_t record) {
    if (!record) return nullptr;
    const uint32_t level = R32(kLevel), vertices = R32(record + kVertexCount), groups = R32(record + kGroupCount);
    if (level != kNightShift && level != kPhoenixFire && level != kLobby && level != kLobbyFire) return nullptr;
    for (const Desk& d : kDesks)
        if (d.level == level && d.vertices == vertices && d.groups == groups && game::MeshNamed(record, d.name)) return &d;
    return nullptr;
}

void Hide(const Desk& desk, uint32_t record, bool hidden) {
    if (Hidden(desk, record) == hidden) return;
    for (const Run& run : desk.gone)
        for (uint32_t i = run.from; i < run.to; i++) HeightOf(record, i) += hidden ? -kDown : kDown;
}

}  // namespace

std::span<const uint32_t> game::OfficeDesk(X86Context& ctx, uint32_t item, std::span<const uint32_t> without) {
    const uint32_t record = item ? MeshRecord(R32(item + kItemMesh)) : 0;
    const Desk* desk = DeskOf(record);
    if (!desk) return without;
    const uint32_t ours = Opt().modern_terminals && TheFile().good ? Made(ctx, *desk, record) : 0;
    Hide(*desk, record, ours != 0);
    if (!ours) return without;
    static std::vector<uint32_t> draws;
    draws.assign(without.begin(), without.end());
    if (draws.empty()) draws.push_back(record);
    draws.push_back(ours);
    return draws;
}

void game::FreeOfficeDesks(X86Context& ctx) {
    for (const auto& desk : g_level.desks)
        if (desk.vertex || desk.index) FreeMeshBuffers(ctx, desk.vertex, desk.index);
    g_level = {};
}

void game::ForgetOfficeDeskBuffers() {
    for (auto& desk : g_level.desks) desk.vertex = desk.index = 0;
}
