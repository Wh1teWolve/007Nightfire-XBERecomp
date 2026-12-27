#include "game/frame_draw.h"

#include <algorithm>
#include <cstring>

#include "common/aspect.h"
#include "common/guest_call.h"
#include "game/prompts.h"
#include "kernel/memory.h"

namespace {

using game::Bits;
using kernel::G;

// (x, y, colour, shadow colour, -1, text, style, scale pair or 0, flags, length, width): 640x480 units, y the
// baseline, colours 0xRRGGBBAA with 0x80 full; the glyphs go into the records below. It returns the text's size.
constexpr uint32_t kText = 0x6A340;
constexpr uint32_t kMeasureOnly = 1;  // no glyphs, only the size
constexpr uint32_t kDropShadow = 0x1000;  // the HUD text's shadow colour copy a line down and right
constexpr uint32_t kRecords = 0x29DC00;
constexpr uint32_t kRecordCount = 0x29E810;
constexpr uint32_t kFlushRecords = 0xDE3D0;  // (records, count)
// a record, a sprite the flush queues
constexpr uint32_t kRecordSize = 0x30;
constexpr uint32_t kRecordTexture = 0x0C;  // its slot
constexpr uint32_t kRecordPlace = 0x10;    // floats: x, y, w, h
constexpr uint32_t kRecordPart = 0x20;     // s16, texels: left, top, w, h
constexpr uint32_t kRecordColour = 0x28;   // bytes: red, green, blue, alpha
// the 2D layer's lighting before its items: white ambient, lighting mode 2, no lights
constexpr uint32_t kAmbient = 0xDDF00;
constexpr uint32_t kLightMode = 0xDD930;
constexpr uint32_t kLights = 0xDE610;

// 0xFF then a font from the table at 0x17BD90: 2 the menus', the style a menu widget is made with (0x712E5)
constexpr char kMenuStyle[] = "\xFF\x02";
constexpr uint32_t kUnused = 0xFFFFFFFF;  // as 0xD9410 passes it

// guest memory the game's functions read: the style, the scale pair, a record, the text
constexpr uint32_t kScaleAt = 4;
constexpr uint32_t kRecordAt = 16;
constexpr uint32_t kTextAt = kRecordAt + kRecordSize;
constexpr uint32_t kScratchSize = kTextAt + 160;

struct Size {
    float width;
    float height;
};

uint32_t Scratch() {
    static const uint32_t at = [] {
        uint32_t memory = mem::AllocSystem(kScratchSize);
        std::memcpy(kernel::HostPtr(memory), kMenuStyle, sizeof kMenuStyle);
        return memory;
    }();
    return at;
}

void SetScale(float scale) {
    G<float>(Scratch() + kScaleAt) = scale * game::NarrowShare();
    G<float>(Scratch() + kScaleAt + 4) = scale;
}

// the size when flags is kMeasureOnly
Size Put(X86Context& ctx, uint32_t length, float x, float y, uint32_t colour, uint32_t shadow, uint32_t flags) {
    uint32_t size = kernel::CallGuest(ctx, kText,
                                      {Bits(x), Bits(y), colour, shadow, kUnused, Scratch() + kTextAt, Scratch(),
                                       Scratch() + kScaleAt, flags, length, Bits(0)});
    if (!size) return {};
    return {G<float>(size), G<float>(size + 4)};
}

void Flush(X86Context& ctx) {
    kernel::CallGuest(ctx, kFlushRecords, {kRecords, kernel::R32(kRecordCount)});
    kernel::W32(kRecordCount, 0);
}

}  // namespace

float game::frame::Width() { return 640.0f / NarrowShare(); }

void game::frame::Begin(X86Context& ctx) {
    kernel::CallGuest(ctx, kAmbient, {0xFF, 0xFF, 0xFF, 0xFF});
    kernel::CallGuest(ctx, kLightMode, {2});
    kernel::CallGuest(ctx, kLights, {0, 0, 0, 0, 0});
}

void game::frame::End(X86Context& ctx) { Flush(ctx); }

void game::frame::Text(X86Context& ctx, const std::string& text, float x, float y, float size, uint32_t colour,
                       uint32_t shadow, float widest) {
    uint32_t length = uint32_t(std::min<size_t>(text.size(), kScratchSize - kTextAt - 1));
    std::memcpy(kernel::HostPtr(Scratch() + kTextAt), text.data(), length);
    G<char>(Scratch() + kTextAt + length) = 0;
    SetScale(1.0f);
    Size plain = Put(ctx, length, 0, 0, colour, shadow, kMeasureOnly);
    float share = NarrowShare();
    float scale = plain.height > 0 ? size / plain.height : 1.0f;
    float width = plain.width / share * scale;
    if (widest > 0 && width > widest) scale *= widest / width;
    SetScale(scale);
    Put(ctx, length, x * share, y, colour, shadow, shadow == kNoShadow ? 0 : kDropShadow);
}

float game::frame::TextWidth(X86Context& ctx, const std::string& text, float size) {
    uint32_t length = uint32_t(std::min<size_t>(text.size(), kScratchSize - kTextAt - 1));
    std::memcpy(kernel::HostPtr(Scratch() + kTextAt), text.data(), length);
    G<char>(Scratch() + kTextAt + length) = 0;
    SetScale(1.0f);
    Size plain = Put(ctx, length, 0, 0, 0, kNoShadow, kMeasureOnly);
    return plain.height > 0 ? plain.width / NarrowShare() * size / plain.height : 0;
}

void game::frame::Picture(X86Context& ctx, const KeyPicture* picture, float x, float y, float w, float h,
                          float alpha) {
    uint32_t id = picture ? PictureId(picture) : 0;
    if (!id) return;
    Flush(ctx);  // what it goes over
    uint32_t at = Scratch() + kRecordAt;
    std::memset(kernel::HostPtr(at), 0, kRecordSize);
    kernel::W32(at + kRecordTexture, kernel::R32(KeyTexture(id)));
    float share = NarrowShare();
    const float place[] = {x * share, y, w * share, h};
    std::memcpy(kernel::HostPtr(at + kRecordPlace), place, sizeof place);
    G<int16_t>(at + kRecordPart + 4) = int16_t(picture->width);
    G<int16_t>(at + kRecordPart + 6) = int16_t(picture->height);
    const uint8_t colour[] = {0x80, 0x80, 0x80, uint8_t(std::clamp(alpha, 0.0f, 1.0f) * 255.0f)};
    std::memcpy(kernel::HostPtr(at + kRecordColour), colour, sizeof colour);
    kernel::CallGuest(ctx, kFlushRecords, {at, 1});
}
