#pragma once
#include <cstdint>

#include "common/key_pictures.h"
#include "xdk/hle.h"

// Widgets made and put on the page a menu record shows, as the menu loader (0x93960) makes those in the menus' file:
// from a definition, then sent their properties and finished.
namespace game::widgets {

enum Type : uint8_t { kText = 5, kList = 6, kSelector = 9, kRegion = 13 };  // a text can show a picture instead

struct Place {
    int x, y, w, h;
    int z;  // the lower in front
};

// messages of any widget
constexpr uint32_t kSetLabel = 0x18;
constexpr uint32_t kTextColour = 0x1B;
constexpr uint32_t kSelectedColour = 0x1C;
constexpr uint32_t kOutline = 0x62;  // 0: no dark copies around a text or a list's rows
constexpr uint32_t kSetFlags = 0x2B;
constexpr uint32_t kSelectable = 4, kStill = 6, kAway = 7;  // not to be selected, and hidden too
constexpr uint32_t kSetStyle = 0x23;

constexpr uint32_t kPlainId = 0x10000001;  // the file's still texts and images
constexpr uint32_t kSand = 0x645A49FF;     // what the loader makes of the file's text colour

uint32_t Post(X86Context& ctx, uint32_t widget, uint32_t message, uint32_t a = 0, uint32_t b = 0);
void Colour(X86Context& ctx, uint32_t widget, uint32_t colour);  // selected or not

// not finished yet, for its own messages to go before; 0 when there was no room
uint32_t Make(X86Context& ctx, uint32_t record, uint32_t id, Type type, Place p, uint32_t nav = 0, uint32_t part = 0);
void Finish(X86Context& ctx, uint32_t record, uint32_t widget);

// whole ones, not to be selected; text is in guest memory and stays the caller's
uint32_t MakeText(X86Context& ctx, uint32_t record, uint32_t id, Place p, uint32_t text, bool centered);
uint32_t MakeImage(X86Context& ctx, uint32_t record, uint32_t id, Place p, const KeyPicture* picture);
void ShowPicture(X86Context& ctx, uint32_t widget, const KeyPicture* picture);  // null for none

}  // namespace game::widgets
