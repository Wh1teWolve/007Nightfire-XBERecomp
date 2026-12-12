#include "game/options_label.h"

#include <algorithm>
#include <cstring>
#include <string>

#include "common/menu.h"
#include "common/mouse_keyboard.h"
#include "common/translations.h"
#include "game/menu_widgets.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using namespace game::widgets;

constexpr uint32_t kMainMenuId = 0x40000002;
constexpr uint32_t kPageWidgets = 0x94;
constexpr uint32_t kPageLink = 0xA0;  // dwords from a widget's start to its link
constexpr uint32_t kId = 0x18;
constexpr uint32_t kLabelId = 0x10000A20;

// the row the menu's button legend is on, left of it; 640x480
constexpr int kLeft = 50, kTop = 419, kWidth = 160, kHeight = 21;
constexpr int kDepth = 26;
constexpr uint32_t kPointedAt = 0x7F7F7FFF;
constexpr uint32_t kMaxText = 64;

// a button's code in the text, whose picture is the key's in this one (prompts.cpp)
constexpr char kKeyCode[] = "~S ";

uint32_t g_label = 0;  // on the page as it is now
bool g_pointed = false;
std::string g_text;

uint32_t Find(uint32_t page) {
    uint32_t w = R32(page + kPageWidgets);
    if (w) w -= R32(page + kPageLink) * 4;
    while (w && R32(w + kId) != kLabelId) w = R32(w);
    return w;
}

std::string Text() {
    std::string text = game::GameText("Options");
    return input::FirstKey("settings_panel").empty() ? text : kKeyCode + text;
}

uint32_t PutText(const std::string& text) {
    static const uint32_t at = mem::AllocSystem(kMaxText);
    size_t length = std::min<size_t>(text.size(), kMaxText - 1);
    std::memcpy(kernel::HostPtr(at), text.data(), length);
    G<char>(at + uint32_t(length)) = 0;
    return at;
}

}  // namespace

void game::MakeOptionsLabel(X86Context& ctx, uint32_t record) {
    g_text = Text();
    MakeText(ctx, record, kLabelId, {kLeft, kTop, kWidth, kHeight, kDepth}, PutText(g_text), false);
    g_pointed = false;
}

void game::UpdateOptionsLabel(X86Context& ctx, uint32_t page) {
    if (R32(page + kId) != kMainMenuId) return;
    g_label = Find(page);
    std::string text = Text();
    if (!g_label || text == g_text) return;
    g_text = text;
    Post(ctx, g_label, kSetLabel, PutText(text));
}

bool game::IsOptionsLabel(std::string_view text) { return text.starts_with(kKeyCode) && text == g_text; }

bool game::PointAtOptionsLabel(X86Context& ctx, uint32_t page, int x, int y, bool click) {
    if (R32(page + kId) != kMainMenuId || !g_label) return false;
    bool over = x >= kLeft && x < kLeft + kWidth && y >= kTop && y < kTop + kHeight;
    if (over != g_pointed) Colour(ctx, g_label, over ? kPointedAt : kSand);
    g_pointed = over;
    if (over && click && !app::MenuOpen()) app::ToggleMenu();
    return over;
}
