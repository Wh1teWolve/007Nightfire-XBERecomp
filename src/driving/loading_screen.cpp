#include "driving/loading_screen.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "common/aspect.h"
#include "common/guest_call.h"
#include "common/save_keep.h"
#include "core/log.h"
#include "d3d/shader_store.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// The loading screen (0xE28A0, a timer callback while a mission loads) draws its picture's pieces and its dots as
// sprites on the 640x480 frame (0x75F60), which a widescreen output stretches. They keep their 4:3 shape in the
// middle of the frame instead. The game has the pictures a second time, squeezed for a widescreen television, and
// takes those (0x599F0) when the output is wide: in the 4:3 middle the plain ones have the right shape.
//
// The PS2 and GameCube versions write the mission's objective and a hint under the picture. This one still reads them
// with the picture (0xE2390), the objective's string and one of the hints' by chance, then writes only LOADING; they
// are written here. Island Infiltration's second and third parts have no list of their own and take the first's.
namespace {

using kernel::G;

constexpr float kFrameMiddle = 320.0f;
// the sprite's arguments, cdecl (x, y, width, height, ...)
constexpr uint32_t kSpriteX = 4;
constexpr uint32_t kSpriteWidth = 0xC;

constexpr uint32_t kDisplay = 0x1EBFF4;  // pointer
constexpr uint32_t kWide = 0x4C;         // byte
constexpr uint32_t kTextReady = 0x6C;    // not 0 once the screen may draw its picture and text

constexpr uint32_t kMission = 0x244084;        // its track's name
constexpr uint32_t kFirstIslandList = 0x18DCEC;  // "data\\loading\\junglea_mis13a.ini"
constexpr std::string_view kIslandParts[] = {"jungleb_mis13b", "junglec_mis13c"};

constexpr uint32_t kState = 0x23F574;
constexpr uint32_t kShown = 2;
constexpr uint32_t kFont = 0x23F578;       // pointer
constexpr uint32_t kObjective = 0x23F584;  // string ids
constexpr uint32_t kHint = 0x23F58C;
constexpr uint32_t kObjectiveLabel = 335;  // "OBJECTIVE:"
constexpr uint32_t kHintLabel = 336;       // "HINT:"
constexpr uint32_t kFontColour = 0x20;
constexpr uint32_t kStringText = 0xE3AF0;  // (string id): its text, 0 for none
constexpr uint32_t kDrawText = 0x1073A0;   // (font, x, y, format)
constexpr uint32_t kFontsColour = 0x75C40;  // (ARGB): as a font has it
constexpr uint32_t kMeasure = 0x107B30;    // (font, text, left, top, right and bottom out, each 0 for none)

// on the 640x480 frame, where default.xbe's loading screen has them (src/game/loading_hints.cpp)
constexpr float kLeft = 35;
constexpr float kRight = 605;
constexpr float kFirstY = 361;
constexpr float kLineHeight = 20;
constexpr float kLabelGap = 7;
constexpr uint32_t kGold = 0xFFFFC832;  // ARGB
constexpr size_t kMaxLines = 5;
constexpr size_t kMaxText = 256;
constexpr uint32_t kMeasured = kMaxText;  // in the scratch memory, after the text

bool g_loading = false;
uint32_t g_loading_frames = 0;

// A mission now loads in a moment: its loading screen stays up at least kLeast. 0xE2B70 starts the timer that draws its
// frames while the mission loads, 0xE2B90 stops it once the mission is in; that timer runs on the game's own thread, so
// until then its frames are drawn here, as often as a screen's. Only the first load waits so: this image runs for one
// mission, and what it loads after that is a next section of it or a retry.
using Clock = std::chrono::steady_clock;
constexpr auto kLeast = std::chrono::milliseconds(2500);
constexpr auto kFrame = std::chrono::microseconds(16667);
constexpr uint32_t kLoadingFrame = 0xE28A0;  // ()
Clock::time_point g_up;
bool g_loaded = false;  // the mission, once
save::Keep g_keep{g_loaded};

struct Line {
    std::string label;  // gold, only on a text's first line
    std::string text;
    float text_x;
};

uint32_t Scratch() {
    static const uint32_t at = mem::AllocSystem(uint32_t(kMaxText + sizeof(float)));
    return at;
}

uint32_t Written(const std::string& text) {
    size_t length = std::min(text.size(), kMaxText - 1);
    std::memcpy(kernel::HostPtr(Scratch()), text.data(), length);
    G<char>(Scratch() + uint32_t(length)) = 0;
    return Scratch();
}

std::string StringText(X86Context& ctx, uint32_t id) {
    uint32_t text = id ? kernel::CallGuest(ctx, kStringText, {id}) : 0;
    return text ? std::string(&G<char>(text), strnlen(&G<char>(text), kMaxText)) : std::string();
}

float WidthOf(X86Context& ctx, const std::string& text) {
    uint32_t right = Scratch() + kMeasured;
    kernel::CallGuest(ctx, kMeasure, {kernel::R32(kFont), Written(text), 0, 0, right, 0});
    return G<float>(right);
}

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

void Wrap(X86Context& ctx, uint32_t label_id, uint32_t text_id, std::vector<Line>& lines) {
    std::vector<std::string> words = Words(StringText(ctx, text_id));
    if (words.empty()) return;
    std::string label = StringText(ctx, label_id);
    label.erase(label.find_last_not_of(" :") + 1);  // the on foot missions' labels have no colon
    Line line{label, "", kLeft + WidthOf(ctx, label) + kLabelGap};
    for (const std::string& word : words) {
        std::string longer = line.text.empty() ? word : line.text + " " + word;
        if (!line.text.empty() && line.text_x + WidthOf(ctx, longer) > kRight) {
            lines.push_back(line);
            line = {"", word, kLeft};
        } else {
            line.text = longer;
        }
    }
    lines.push_back(line);
}

void Draw(X86Context& ctx, const std::string& text, float x, float y) {
    std::string format;  // the draw formats its text
    for (char c : text) format.append(c == '%' ? 2 : 1, c);
    kernel::CallGuest(ctx, kDrawText, {kernel::R32(kFont), game::Bits(x), game::Bits(y), Written(format)});
}

void DrawTexts(X86Context& ctx) {
    std::vector<Line> lines;
    Wrap(ctx, kObjectiveLabel, kernel::R32(kObjective), lines);
    Wrap(ctx, kHintLabel, kernel::R32(kHint), lines);
    if (lines.size() > kMaxLines) lines.resize(kMaxLines);
    uint32_t colour = kernel::R32(kFont) + kFontColour;
    uint32_t loading = kernel::R32(colour);  // LOADING's
    uint32_t gold = kernel::CallGuest(ctx, kFontsColour, {kGold});
    float y = kFirstY;
    for (const Line& line : lines) {
        if (!line.label.empty()) {
            kernel::W32(colour, gold);
            Draw(ctx, line.label, kLeft, y);
            kernel::W32(colour, loading);
        }
        Draw(ctx, line.text, line.text_x, y);
        y += kLineHeight;
    }
}

}  // namespace

bool driving::LoadingScreen() { return g_loading; }
uint32_t driving::LoadingFrames() { return g_loading_frames; }

// the loading screen's frame
X86_EXTERN_FUNC(__imp__sub_000E28A0);
X86_FUNC(sub_000E28A0) {
    g_loading = true;
    ++g_loading_frames;
    __imp__sub_000E28A0(ctx, base);
    g_loading = false;
}

// ends the 2D drawing, thiscall; the loading screen's frame calls it once everything is drawn
X86_EXTERN_FUNC(__imp__sub_000E49A0);
X86_FUNC(sub_000E49A0) {
    uint32_t display = kernel::R32(kDisplay);
    if (g_loading && kernel::R32(kState) == kShown && display && kernel::R32(display + kTextReady)) {
        X86Context before = ctx;
        DrawTexts(ctx);
        ctx = before;
    }
    __imp__sub_000E49A0(ctx, base);
}

// reads a picture and its list of texts, (picture, list)
X86_EXTERN_FUNC(__imp__sub_000E2390);
X86_FUNC(sub_000E2390) {
    constexpr uint32_t kList = 8;
    std::string_view mission(&G<char>(kMission));
    if (std::ranges::find(kIslandParts, mission) != std::end(kIslandParts)) kernel::W32(ctx.esp + kList, kFirstIslandList);
    __imp__sub_000E2390(ctx, base);
}

// a sprite
X86_EXTERN_FUNC(__imp__sub_00075F60);
X86_FUNC(sub_00075F60) {
    if (g_loading && game::Wide()) {
        float share = game::NarrowShare();
        float& x = G<float>(ctx.esp + kSpriteX);
        x = kFrameMiddle + (x - kFrameMiddle) * share;
        G<float>(ctx.esp + kSpriteWidth) *= share;
    }
    __imp__sub_00075F60(ctx, base);
}

// picks the mission's picture
X86_EXTERN_FUNC(__imp__sub_000599F0);
X86_FUNC(sub_000599F0) {
    uint32_t display = kernel::R32(kDisplay);
    if (!display) return __imp__sub_000599F0(ctx, base);
    uint8_t wide = G<uint8_t>(display + kWide);
    G<uint8_t>(display + kWide) = 0;
    __imp__sub_000599F0(ctx, base);
    G<uint8_t>(display + kWide) = wide;
}

// starts the timer that draws the loading screen, ()
X86_EXTERN_FUNC(__imp__sub_000E2B70);
X86_FUNC(sub_000E2B70) {
    g_up = Clock::now();
    __imp__sub_000E2B70(ctx, base);
}

// stops it, the mission loaded, ()
X86_EXTERN_FUNC(__imp__sub_000E2B90);
X86_FUNC(sub_000E2B90) {
    X86Context before = ctx;
    // and while shaders for it are being made, so that none is at its first show
    for (auto next = Clock::now(); (!g_loaded && next - g_up < kLeast) || gpu::store::Making(); next += kFrame) {
        kernel::CallGuest(ctx, kLoadingFrame, {});
        std::this_thread::sleep_until(next + kFrame);
    }
    LOGI("loading: %s", g_loaded ? "a further section, or a retry" : "the mission");
    g_loaded = true;
    ctx = before;
    __imp__sub_000E2B90(ctx, base);
}
