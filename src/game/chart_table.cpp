#include "game/chart_table.h"

#include "common/options.h"
#include "game/broken_draws.h"
#include "game/countdown_screens.h"
#include "game/gadget_body.h"
#include "game/screen_breaks.h"
#include "kernel/memory.h"

namespace {

using kernel::R32;

constexpr uint32_t kLevel = 0x1F658C, kPhoenixBase = 0x07000026;
constexpr uint32_t kItemMesh = 4;
constexpr uint32_t kVertexCount = 0x08, kGroupCount = 0x10;
// The level's table: its name and its size. Maps of our own have this level's number too.
constexpr char kTable[] = "table";
constexpr uint32_t kTableVertices = 85, kTableGroups = 3, kMagic = 0x32544843;  // "CHT2"

constexpr game::GadgetBody::Part kParts[] = {{.mesh = kTable}, {.mesh = kTable}, {.like = 0}, {}};  // its body, its glass; Countdown's
enum : size_t { kBody, kGlass, kLongBody, kLongGlass };
game::GadgetBody g_table("chart table", L"chart_table.pcg", kMagic, nullptr, kParts);

// the record of a mesh (its number) that ours is there instead of, or 0
uint32_t TableRecord(uint32_t mesh) {
    if (R32(kLevel) != kPhoenixBase || !game::Opt().modern_terminals) return 0;
    const uint32_t record = game::MeshRecord(mesh);
    if (!record || R32(record + kVertexCount) != kTableVertices || R32(record + kGroupCount) != kTableGroups) return 0;
    return game::MeshNamed(record, kTable) && g_table.Here() ? record : 0;
}

}  // namespace

size_t game::DrawTable(X86Context& ctx, GadgetBody& tables, size_t body, size_t glass_part, uint32_t record, uint32_t matrix, uint32_t item, uint32_t* draws, size_t count) {
    const uint32_t made = tables.Made(ctx, body, record), sheet = tables.Made(ctx, glass_part, record);
    if (!made || !sheet) return count;
    draws[count++] = made;
    const Pane glass = PaneOf(tables.Shape(glass_part));
    const size_t screen = SeeScreen(glass, matrix, item);
    const Broken state = StateOf(screen);
    if (state == Broken::No) return draws[count++] = sheet, count;
    if (state == Broken::Cracked)
        if (const uint32_t torn = BrokenRecord(ctx, Torn(screen, glass, glass), Blend::Opaque, tables.PictureSlot(glass_part), count)) draws[count++] = torn;
    return BrokenGlass(ctx, screen, glass, draws, count);
}

std::span<const uint32_t> game::ChartTable(X86Context& ctx, uint32_t item, uint32_t matrix) {
    const uint32_t record = item ? TableRecord(R32(item + kItemMesh)) : 0;
    if (!record) return {};
    static uint32_t draws[2 + 3];  // most: the body, the torn chart and its cracks
    StartBroken(record);
    return {draws, DrawTable(ctx, g_table, kBody, kGlass, record, matrix, item, draws, 0)};
}

size_t game::LongChartTable(X86Context& ctx, uint32_t record, uint32_t matrix, uint32_t item, uint32_t* draws, size_t count) {
    return g_table.Here() ? DrawTable(ctx, g_table, kLongBody, kLongGlass, record, matrix, item, draws, count) : count;
}

bool game::HasChartTable(uint32_t mesh) { return TableRecord(mesh) && BrokenPicturesHere(); }

void game::FreeChartTable(X86Context& ctx) { g_table.Free(ctx); }
void game::ForgetChartTableBuffers() { g_table.ForgetBuffers(); }
