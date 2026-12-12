#include "game/menu_widgets.h"

#include <cstring>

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
constexpr uint32_t kSetStyle = 0x23;
constexpr uint32_t kSetImage = 0x24;
constexpr uint32_t kImagePart = 0x2D;  // (left << 16 | top, width - 1 << 16 | height - 1)
// flags: 1 hidden, 2 not selectable
constexpr uint32_t kStill = 6;
constexpr uint32_t kAway = 7;
constexpr uint32_t kPlainImage = 0x7F7F7FFF;

constexpr uint32_t kDefSize = 0x24;  // a widget's definition, as 0x70D40 reads it
// 0xFF a font, 2 the menus'; 0xFE how it is aligned, 3 centered
constexpr char kLeftStyle[] = "\xFF\x02";
constexpr char kCenteredStyle[] = "\xFF\x02\xFE\x03";
constexpr uint32_t kCenteredAt = kDefSize + 8;

// the definition, then the two styles
uint32_t Scratch() {
    static const uint32_t at = [] {
        uint32_t memory = mem::AllocSystem(kCenteredAt + 8);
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

uint32_t MakeImage(X86Context& ctx, uint32_t record, uint32_t id, Place p, const KeyPicture* picture) {
    uint32_t widget = Make(ctx, record, id, kText, p);
    Colour(ctx, widget, kPlainImage);
    Post(ctx, widget, kSetStyle, Scratch() + kDefSize);
    ShowPicture(ctx, widget, picture);
    Finish(ctx, record, widget);
    return widget;
}

}  // namespace game::widgets
