#include "game/holo_table.h"

#include <cstddef>

#include "common/options.h"
#include "game/broken_draws.h"
#include "game/chart_table.h"
#include "game/countdown_screens.h"
#include "game/gadget_body.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kLevel = 0x1F658C, kItemMesh = 4;
constexpr uint32_t kVertexCount = 0x08, kGroupCount = 0x10, kVertices = 0x60, kVertexSize = 28;

// each table's body, then its glass
constexpr game::GadgetBody::Part kParts[4] = {};
enum : size_t { kSquare = 0, kRound = 2 };
constexpr uint32_t kMagic = 0x31544C48;  // "HLT1"
game::GadgetBody g_tables("hologram tables", L"holo_tables.pcg", kMagic, nullptr, kParts);

struct Run {
    uint16_t from, to;  // corners of a mesh: the first and the one after the last
};
// the table's in its room's mesh: all within its outside from the floor up, and none of them of anything else's
constexpr Run kLobbyGone[] = {{34, 47}, {165, 178}, {192, 223}, {234, 250}, {276, 282}, {340, 356}, {2620, 2632},
                              {5080, 5084}, {5490, 5518}, {5526, 5529}, {5848, 5856}, {5881, 5928}, {6409, 6413}};
constexpr Run kFireLobbyGone[] = {{45, 53}, {136, 149}, {180, 211}, {215, 226}, {245, 261}, {274, 290}, {2554, 2566},
                                  {5004, 5008}, {5490, 5518}, {5526, 5529}, {5873, 5925}, {6406, 6410}, {6587, 6591}};

// The level's meshes with a table, by name and size: maps of our own may have these levels' numbers too.
struct Own {
    uint32_t level;
    const char* name;
    uint32_t vertices, groups;
    size_t table;
    std::span<const Run> gone = {};  // with none, the whole mesh is the table
};
constexpr Own kOwn[] = {
    {0x07000009, "security_room_new", 6590, 46, kSquare, kLobbyGone},
    {0x0700000A, "office-N-ob6hologram_generator", 319, 7, kRound},
    {0x07000012, "office-N-ob6hologram_generator", 319, 7, kRound},  // Phoenix Fire's parts
    {0x07000013, "security_room", 6693, 51, kSquare, kFireLobbyGone},
};

const Own* OwnOf(uint32_t record) {
    if (!record) return nullptr;
    const uint32_t level = R32(kLevel);
    for (const Own& o : kOwn)
        if (o.level == level && R32(record + kVertexCount) == o.vertices && R32(record + kGroupCount) == o.groups && game::MeshNamed(record, o.name)) return &o;
    return nullptr;
}

// moves the level's own far down, or back; the lobby lies at -369
void Hide(const Own& own, uint32_t record, bool hidden) {
    constexpr float kDown = 1024;
    if (own.gone.empty()) return;
    const auto height = [&](uint32_t corner) -> float& { return G<float>(record + kVertices + corner * kVertexSize + 4); };
    if ((height(own.gone[0].from) < -kDown) == hidden) return;
    for (const Run& run : own.gone)
        for (uint32_t i = run.from; i < run.to; i++) height(i) += hidden ? -kDown : kDown;
}

bool On() { return game::Opt().modern_terminals && g_tables.Here(); }

}  // namespace

std::span<const uint32_t> game::HoloTable(X86Context& ctx, uint32_t item, uint32_t matrix) {
    const uint32_t record = item ? MeshRecord(R32(item + kItemMesh)) : 0;
    const Own* own = OwnOf(record);
    if (!own) return {};
    static uint32_t draws[1 + 5];  // most: the room, and a table with broken glass
    size_t count = 0;
    if (!own->gone.empty()) draws[count++] = record;
    const size_t before = count;
    if (On()) {
        StartBroken(record);
        count = DrawTable(ctx, g_tables, own->table, own->table + 1, record, matrix, item, draws, count);
    }
    const bool ours = count > before;
    Hide(*own, record, ours);
    if (!ours) return {};
    return {draws, count};
}

bool game::HasHoloTable(uint32_t mesh) { return OwnOf(MeshRecord(mesh)) && On() && BrokenPicturesHere(); }

void game::FreeHoloTable(X86Context& ctx) { g_tables.Free(ctx); }
void game::ForgetHoloTableBuffers() { g_tables.ForgetBuffers(); }
