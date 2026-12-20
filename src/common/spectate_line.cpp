#include "common/spectate_line.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <imgui.h>

#include "common/overlay_keys.h"
#include "common/translations.h"
#include "common/ui_atlas.h"

namespace spectate_line {
namespace {

using ui::Letters;

// on a display 1080 high; only the box behind is see-through
constexpr float kFromBottom = 150;  // the line's middle above the display's bottom
constexpr float kKeyHigh = 26, kCorner = 4, kGap = 8, kBackPad = 12, kBackHigh = 36;
constexpr ImU32 kBack = IM_COL32(16, 14, 12, 110);
constexpr ImU32 kWords = IM_COL32(220, 212, 198, 255);
constexpr ImU32 kName = IM_COL32(236, 196, 92, 255);

std::mutex g_lock;
std::optional<Shown> g_shown;
std::chrono::steady_clock::time_point g_said;  // the game says it each frame: once it stops, the line goes
constexpr float kStale = 0.5f;  // seconds

struct Piece {
    enum Kind { Words, Key } kind;
    std::string text;
    ImU32 colour = kWords;
};

}  // namespace

void Show(Shown shown) {
    ui::Want();
    std::lock_guard lock(g_lock);
    g_shown = std::move(shown);
    g_said = std::chrono::steady_clock::now();
}

void Hide() {
    std::lock_guard lock(g_lock);
    g_shown.reset();
}

void Draw() {
    std::optional<Shown> shown;
    {
        std::lock_guard lock(g_lock);
        if (std::chrono::duration<float>(std::chrono::steady_clock::now() - g_said).count() < kStale) shown = g_shown;
    }
    if (!shown || !ui::Ready()) return;
    std::vector<Piece> pieces{{Piece::Words, game::PanelText("Watching")}, {Piece::Words, shown->name, kName}};
    const bool pad = shown->pad || shown->left.empty() || shown->right.empty();
    if (pad) {
        pieces.push_back({Piece::Key, "LS"});  // the left stick, either way
    } else {
        pieces.push_back({Piece::Key, shown->left});
        pieces.push_back({Piece::Key, shown->right});
    }
    pieces.push_back({Piece::Words, game::PanelText("to switch")});
    const float unit = ui::Unit();
    auto wide = [&](const Piece& p) {
        if (p.kind == Piece::Key) return overlay_keys::Width(p.text, pad, kKeyHigh * unit);
        return ui::Width(Letters::Small, p.text);
    };
    float all = 0;
    for (size_t i = 0; i < pieces.size(); i++) all += wide(pieces[i]) + (i ? kGap * unit : 0);
    ImDrawList* list = ImGui::GetForegroundDrawList();
    ImVec2 display = ImGui::GetIO().DisplaySize;
    float middle = std::round(display.y - kFromBottom * unit), x = std::round((display.x - all) / 2);
    float margin = kBackPad * unit, high = kBackHigh * unit;
    list->AddRectFilled({x - margin, middle - high / 2}, {x + all + margin, middle + high / 2}, kBack, kCorner * unit);
    for (const Piece& p : pieces) {
        if (p.kind == Piece::Key) overlay_keys::Draw(list, p.text, pad, x, middle, kKeyHigh * unit);
        else ui::Text(list, Letters::Small, x, middle, p.colour, p.text, ui::Side::Left, 1);
        x += wide(p) + kGap * unit;
    }
}

}  // namespace spectate_line
