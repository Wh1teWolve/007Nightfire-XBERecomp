#include "game/chart_table.h"

#include "common/options.h"
#include "game/gadget_body.h"
#include "kernel/memory.h"

namespace {

using kernel::R32;

constexpr uint32_t kLevel = 0x1F658C, kPhoenixBase = 0x07000026;
constexpr uint32_t kVertexCount = 0x08, kGroupCount = 0x10;
// The level's table: its name and its size. Maps of our own have this level's number too.
constexpr char kTable[] = "table";
constexpr uint32_t kTableVertices = 85, kTableGroups = 3, kMagic = 0x31544843;  // "CHT1"

constexpr game::GadgetBody::Part kParts[] = {{.mesh = kTable}, {.mesh = kTable}};  // its body, its glass
game::GadgetBody g_table("chart table", L"chart_table.pcg", kMagic, nullptr, kParts);

}  // namespace

std::array<uint32_t, 2> game::ChartTable(X86Context& ctx, uint32_t mesh) {
    if (R32(kLevel) != kPhoenixBase || !Opt().modern_terminals) return {};
    const uint32_t record = MeshRecord(mesh);
    if (!record || R32(record + kVertexCount) != kTableVertices || R32(record + kGroupCount) != kTableGroups) return {};
    if (!MeshNamed(record, kTable) || !g_table.Here()) return {};
    const uint32_t body = g_table.Made(ctx, 0, record), glass = g_table.Made(ctx, 1, record);
    if (!body || !glass) return {};
    return {body, glass};
}

void game::FreeChartTable(X86Context& ctx) { g_table.Free(ctx); }
void game::ForgetChartTableBuffers() { g_table.ForgetBuffers(); }
