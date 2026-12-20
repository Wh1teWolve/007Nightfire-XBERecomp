// The loading screen's OBJECTIVE and HINT lines, which the PS2 and GameCube versions show. The Xbox version still picks
// them: 0xBEDF0 gives the picture for a level, its first objective and a hint, half the time one of the level's own and
// else a general one, or for a match one about matches. 0xBFA60, which puts the loading screen up, then drops both texts
// and writes only LOADING, under the picture's line. Here they are written there, and LOADING and the dots go where the
// driving missions' loading screens have them: above the line, the dots at its left and LOADING up to the gold curve.
#include "game/loading_hints.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "common/save_keep.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kStringText = 0x6D460;   // (text id, 0): its text
constexpr uint32_t kMeasureText = 0x6A5D0;  // (text, style, size out, scale or 0 for 1, characters or -1)
constexpr uint32_t kMakeItem = 0xCEDD0;     // (view group): an item of the 2D layer
constexpr uint32_t kPlaceItem = 0xCEC40;    // (item, layer, x, y, picture or 0, colour)
constexpr uint32_t kSetText = 0xCEBF0;      // (item, text, style, 0); the item keeps both pointers
constexpr uint32_t kPlaceX = 0xC;           // kPlaceItem's x and y, from the stack pointer
constexpr uint32_t kPlaceY = 0x10;

constexpr uint32_t kLoadingGroup = 0x63;
constexpr uint32_t kLoadingText = 0x3C1;       // "LOADING"
constexpr uint32_t kLoadingStyle = 0x15EB18;  // its font, centred on its x
constexpr uint32_t kObjectiveLabel = 0x768;  // "OBJECTIVE"; a hint's text begins with its label
// Equinox's own hints: 0xBF580 stores the one picked where the objective goes next, so it never came out
constexpr uint32_t kEquinox = 0x0700001B;
constexpr uint32_t kEquinoxHints = 0x1000108, kEquinoxHintCount = 9;

constexpr uint32_t kColour = 0x7D6D59FF;  // LOADING's, and the one the second kGold goes back to
constexpr char kGold = '\xBA';            // in a text: gold from here, the next one ends it
constexpr char kStyle[] = "\xFF\x02\xFE\x01";  // LOADING's font, from the left

// on the 640x480 frame, as driving.xbe has them
constexpr float kLoadingRight = 382;
constexpr uint32_t kLoadingY = 348;
constexpr float kDotLeft = 31.5f, kDotTop = 331.5f, kDotStep = 21.1f, kDotSize = 13;
// the dots' sprites as the game places them (0xDC8A0): the first one's x and the way to the next
constexpr float kOldDotLeft = 140, kOldDotStep = 22;

// and the texts, as the PS2 version has them
constexpr uint32_t kLeft = 35;
constexpr float kWidth = 570;
constexpr uint32_t kFirstY = 376;
constexpr uint32_t kLineHeight = 20;

constexpr size_t kMaxLines = 5;
constexpr size_t kMaxLine = 256;
// guest memory: the style, a size, the lines
constexpr uint32_t kSizeAt = 8;
constexpr uint32_t kLinesAt = 16;

bool g_starting = false;  // 0xBFA60 runs
std::array<std::string, 2> g_texts;  // the objective and the hint of the screen being put up

uint32_t Scratch() {
    static const uint32_t at = [] {
        uint32_t memory = mem::AllocSystem(uint32_t(kLinesAt + kMaxLines * kMaxLine));
        std::memcpy(kernel::HostPtr(memory), kStyle, sizeof kStyle);
        return memory;
    }();
    return at;
}

uint32_t LineAt(size_t line) { return Scratch() + uint32_t(kLinesAt + line * kMaxLine); }

void Write(size_t line, const std::string& text) {
    size_t length = std::min(text.size(), kMaxLine - 1);
    std::memcpy(kernel::HostPtr(LineAt(line)), text.data(), length);
    G<char>(LineAt(line) + uint32_t(length)) = 0;
}

float WidthOf(X86Context& ctx, uint32_t text, uint32_t style) {
    kernel::CallGuest(ctx, kMeasureText, {text, style, Scratch() + kSizeAt, 0, 0xFFFFFFFF});
    return G<float>(Scratch() + kSizeAt);
}

std::string TextAt(uint32_t text) {
    if (!text) return {};
    const char* host = static_cast<const char*>(kernel::HostPtr(text));
    return std::string(host, strnlen(host, kMaxLines * kMaxLine));
}

// some languages' texts have a line break or a second space after the label
std::vector<std::string> Words(const std::string& text) {
    std::vector<std::string> words;
    size_t at = 0;
    while ((at = text.find_first_not_of(" \n\r\t", at)) != text.npos) {
        size_t end = std::min(text.find_first_of(" \n\r\t", at), text.size());
        words.push_back(text.substr(at, end - at));
        at = end;
    }
    return words;
}

// the text from this line on, its first word the label; the line after it
size_t Wrap(X86Context& ctx, const std::string& text, size_t line) {
    std::vector<std::string> words = Words(text);
    if (words.size() < 2) return line;
    std::string written = kGold + words[0] + kGold;
    for (size_t i = 1; i < words.size() && line < kMaxLines; i++) {
        std::string longer = written.empty() ? words[i] : written + " " + words[i];
        Write(line, longer);
        if (!written.empty() && WidthOf(ctx, LineAt(line), Scratch()) > kWidth) {
            Write(line++, written);
            longer = words[i];
        }
        written = longer;
    }
    if (line < kMaxLines) Write(line++, written);
    return line;
}

void AddLines(X86Context& ctx) {
    size_t lines = 0;
    for (const std::string& text : g_texts) lines = Wrap(ctx, text, lines);
    for (size_t i = 0; i < lines; i++) {
        uint32_t item = kernel::CallGuest(ctx, kMakeItem, {kLoadingGroup});
        if (!item) return;
        kernel::CallGuest(ctx, kPlaceItem, {item, 0, kLeft, uint32_t(kFirstY + i * kLineHeight), 0, kColour});
        kernel::CallGuest(ctx, kSetText, {item, LineAt(i), Scratch(), 0});
    }
}

std::string EquinoxHint(X86Context& ctx) {
    static std::mt19937 dice{std::random_device{}()};
    if (dice() % 2) return {};
    return TextAt(kernel::CallGuest(ctx, kStringText, {kEquinoxHints + uint32_t(dice() % kEquinoxHintCount), 0}));
}

}  // namespace

void game::PlaceLoadingDot(float& x, float& y, float& w, float& h) {
    x = kDotLeft + (x - kOldDotLeft) / kOldDotStep * kDotStep;
    y = kDotTop;
    w = h = kDotSize;
}

// a level's loading picture, eax the level, ecx where its objective goes and esi where its hint does, 0 for none
X86_EXTERN_FUNC(__imp__sub_000BEDF0);
X86_FUNC(sub_000BEDF0) {
    uint32_t level = ctx.eax, objective = ctx.ecx, hint = ctx.esi;
    __imp__sub_000BEDF0(ctx, base);
    if (!g_starting || !objective || !hint) return;
    X86Context after = ctx;
    std::string goal = TextAt(R32(objective));
    if (!goal.empty()) g_texts[0] = TextAt(kernel::CallGuest(ctx, kStringText, {kObjectiveLabel, 0})) + " " + goal;
    g_texts[1] = TextAt(R32(hint));
    if (level == kEquinox) {
        std::string own = EquinoxHint(ctx);
        if (!own.empty()) g_texts[1] = own;
    }
    ctx = after;
}

X86_EXTERN_FUNC(__imp__sub_000CEC40);
X86_FUNC(sub_000CEC40) {
    // A match for three people fills the screen's empty quarter with the 007 logo (0x252E0), stretched from its small
    // picture. Nothing else clears that quarter, so the logo's picture stays but drawn black: the quarter is left black.
    constexpr uint32_t kLogoQuarter = 0x2531F, kColour = 0x18, kBlack = 0x000000FF;
    if (R32(ctx.esp) == kLogoQuarter) kernel::W32(ctx.esp + kColour, kBlack);
    if (!g_starting) return __imp__sub_000CEC40(ctx, base);
    // LOADING, the only item 0xBFA60 places
    g_starting = false;
    X86Context before = ctx;
    AddLines(ctx);
    uint32_t loading = kernel::CallGuest(ctx, kStringText, {kLoadingText, 0});
    float width = loading ? WidthOf(ctx, loading, kLoadingStyle) : 0;
    ctx = before;
    if (width > 0) kernel::W32(ctx.esp + kPlaceX, uint32_t(std::lround(kLoadingRight - width / 2)));
    kernel::W32(ctx.esp + kPlaceY, kLoadingY);
    __imp__sub_000CEC40(ctx, base);
}

// puts the loading screen up, (): four frames of it, then only its dots are drawn
X86_EXTERN_FUNC(__imp__sub_000BFA60);
X86_FUNC(sub_000BFA60) {
    g_texts = {};
    g_starting = true;
    game::LoadingScreenUp();
    __imp__sub_000BFA60(ctx, base);
    g_starting = false;
}
