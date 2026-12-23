#include "game/menu_widgets.h"

#include <cstring>
#include <string_view>
#include <unordered_map>

#include "common/loading_circle.h"
#include "core/log.h"
#include "game/prompts.h"
#include "kernel/memory.h"

namespace {

using kernel::G;

constexpr uint32_t kRecordPage = 0x1BC;
constexpr uint32_t kEventSlots = 0x7C;  // animations played on focus, press and the like
constexpr uint32_t kEventSlotCount = 6;

constexpr uint32_t kRecordMessage = 0x92C40;  // (record, message, a, b)
constexpr uint32_t kPostMessage = 0x72630;    // (widget, message, a, b)
constexpr uint32_t kPageMessage = 0x95820;    // (page, message, a, b)
constexpr uint32_t kMakeWidget = 0x42;
constexpr uint32_t kFinishWidget = 0x51;
constexpr uint32_t kSetImage = 0x24;
constexpr uint32_t kImagePart = 0x2D;  // (left << 16 | top, width - 1 << 16 | height - 1)
constexpr uint32_t kPlainImage = 0x7F7F7FFF;

constexpr uint32_t kDefSize = 0x24;  // a widget's definition, as 0x70D40 reads it
// 0xFF a font, 2 the menus'; 0xFE how it is aligned, 3 centered
constexpr char kLeftStyle[] = "\xFF\x02";
constexpr char kCenteredStyle[] = "\xFF\x02\xFE\x03";
constexpr uint32_t kCenteredAt = kDefSize + 8;
constexpr uint32_t kSizeAt = kCenteredAt + 8;  // a measured text's, two floats
constexpr uint32_t kMeasureText = 0x6A5D0;     // (text, style, size out, scale or 0 for 1, characters or -1)

// the definition, then the two styles
uint32_t Scratch() {
    static const uint32_t at = [] {
        uint32_t memory = mem::AllocSystem(kSizeAt + 8);
        std::memcpy(kernel::HostPtr(memory + kDefSize), kLeftStyle, sizeof kLeftStyle);
        std::memcpy(kernel::HostPtr(memory + kCenteredAt), kCenteredStyle, sizeof kCenteredStyle);
        return memory;
    }();
    return at;
}

}  // namespace

namespace game::widgets {

uint32_t Post(X86Context& ctx, uint32_t widget, uint32_t message, uint32_t a, uint32_t b) {
    return widget ? kernel::CallGuest(ctx, kPostMessage, {widget, message, a, b}) : 0;
}

void Colour(X86Context& ctx, uint32_t widget, uint32_t colour) {
    Post(ctx, widget, kTextColour, colour);
    Post(ctx, widget, kSelectedColour, colour);
}

uint32_t Make(X86Context& ctx, uint32_t record, uint32_t id, Type type, Place p, uint32_t nav, uint32_t part) {
    uint32_t def = Scratch();
    std::memset(kernel::HostPtr(def), 0, kDefSize);
    kernel::W32(def, id);
    kernel::W32(def + 0x04, part);
    G<uint16_t>(def + 0x14) = uint16_t(nav);
    int16_t values[] = {int16_t(p.z), int16_t(p.x), int16_t(p.y), int16_t(p.w), int16_t(p.h)};
    std::memcpy(kernel::HostPtr(def + 0x16), values, sizeof values);
    G<uint8_t>(def + 0x21) = type;
    uint32_t widget = kernel::CallGuest(ctx, kRecordMessage, {record, kMakeWidget, def, 0});
    if (!widget) {
        LOGE("menus: widget %08X was not made", id);
        return 0;
    }
    for (uint32_t i = 0; i < kEventSlotCount; i++) kernel::W32(widget + kEventSlots + i * 4, 0);
    return widget;
}

void Finish(X86Context& ctx, uint32_t record, uint32_t widget) {
    if (!widget) return;
    kernel::CallGuest(ctx, kRecordMessage, {record, kFinishWidget, widget, 0});
    kernel::CallGuest(ctx, kPageMessage, {kernel::R32(record + kRecordPage), kFinishWidget, widget, 1});
}

uint32_t MakeText(X86Context& ctx, uint32_t record, uint32_t id, Place p, uint32_t text, bool centered) {
    uint32_t widget = Make(ctx, record, id, kText, p);
    Colour(ctx, widget, kSand);
    Post(ctx, widget, kSetStyle, Scratch() + (centered ? kCenteredAt : kDefSize));
    Post(ctx, widget, kSetLabel, text);
    Post(ctx, widget, kSetFlags, kStill);
    Finish(ctx, record, widget);
    return widget;
}

void ShowPicture(X86Context& ctx, uint32_t widget, const KeyPicture* picture) {
    uint32_t id = picture ? PictureId(picture) : 0;
    if (id) {
        Post(ctx, widget, kImagePart, 0, uint32_t(picture->width - 1) << 16 | uint32_t(picture->height - 1));
        Post(ctx, widget, kSetImage, id);
    }
    Post(ctx, widget, kSetFlags, id ? kStill : kAway);
}

float TextWidth(X86Context& ctx, uint32_t text) {
    if (!text) return 0;
    G<float>(Scratch() + kSizeAt) = 0;
    kernel::CallGuest(ctx, kMeasureText, {text, Scratch() + kDefSize, Scratch() + kSizeAt, 0, 0xFFFFFFFF});
    return G<float>(Scratch() + kSizeAt);
}

uint32_t MakeImage(X86Context& ctx, uint32_t record, uint32_t id, Place p, const KeyPicture* picture) {
    uint32_t widget = Make(ctx, record, id, kText, p);
    Colour(ctx, widget, kPlainImage);
    Post(ctx, widget, kSetStyle, Scratch() + kDefSize);
    ShowPicture(ctx, widget, picture);
    Finish(ctx, record, widget);
    return widget;
}

}  // namespace game::widgets

namespace {

std::unordered_map<uint32_t, float> g_scales;  // by the text's address
game::TextScaling g_now;

struct Block {
    uint32_t text = 0;
    float scale = 0, x = 0, y = 0;
};
Block g_block;
constexpr size_t kShortestLine = 8;  // a shorter one could be another text's
constexpr size_t kLongestBlock = 0x180;

bool OfBlock(uint32_t text) {
    if (!g_block.text || !text) return false;
    auto read = [](uint32_t at) { return std::string_view(&G<char>(at), strnlen(&G<char>(at), kLongestBlock)); };
    std::string_view line = read(text);
    line = line.substr(0, line.find('\n'));
    return line.size() >= kShortestLine && read(g_block.text).find(line) != std::string_view::npos;
}

}  // namespace

void game::widgets::SetTextScale(uint32_t text, float scale) {
    if (scale > 0 && scale != 1) g_scales[text] = scale;
    else g_scales.erase(text);
}

void game::widgets::SetBlockScale(uint32_t text, float scale, float x, float y) { g_block = {text, scale, x, y}; }

game::TextScaling game::BeginText(uint32_t text) {
    TextScaling before = g_now;
    if (OfBlock(text)) {
        FirstPictureDrawn();
        g_now = {g_block.scale, true, g_block.x, g_block.y};
        return before;
    }
    auto it = g_scales.find(text);
    g_now = {it == g_scales.end() ? 0 : it->second};
    return before;
}

void game::EndText(const TextScaling& before) { g_now = before; }

// 0x69C50 queues each glyph with 0xD93D0, which returns the queue's next record; it then copies its glyph's record,
// set up at 0x1F64B4, into it. The glyph's place and size there: x, y, w, h.
constexpr uint32_t kGlyphQueued = 0x6A14D;  // 0xD93D0's return in 0x69C50
constexpr uint32_t kGlyphX = 0x1F64C4, kGlyphY = 0x1F64C8, kGlyphW = 0x1F64CC, kGlyphH = 0x1F64D0;

X86_EXTERN_FUNC(__imp__sub_000D93D0);
X86_FUNC(sub_000D93D0) {
    game::TextScaling& s = g_now;
    if (s.scale && kernel::R32(ctx.esp) == kGlyphQueued) {
        float& x = G<float>(kGlyphX);
        float& y = G<float>(kGlyphY);
        float& w = G<float>(kGlyphW);
        float& h = G<float>(kGlyphH);
        if (!s.anchored) {
            s.anchored = true;
            s.left = x;
            s.foot = y + h;
        }
        x = s.left + (x - s.left) * s.scale;
        y = s.foot - (s.foot - y) * s.scale;
        w *= s.scale;
        h *= s.scale;
    }
    __imp__sub_000D93D0(ctx, base);
}
