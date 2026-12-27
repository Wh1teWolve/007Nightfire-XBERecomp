#pragma once
#include <cstdint>
#include <string>

#include "common/key_pictures.h"
#include "xdk/hle.h"

// Text and pictures put over the finished frame, in units of one 480 high whose shapes stay 4:3 on a wide screen.
namespace game::frame {

constexpr float kHeight = 480;
float Width();  // of the whole frame, 640 on a 4:3 output

// what is drawn goes between these, in the game's end of a frame
void Begin(X86Context& ctx);
void End(X86Context& ctx);

// in the menus' font: y the baseline, size the height of its letters, the colours 0xRRGGBBAA. No wider than widest,
// for which it is made smaller; 0 for any width
constexpr uint32_t kNoShadow = 0;
void Text(X86Context& ctx, const std::string& text, float x, float y, float size, uint32_t colour,
          uint32_t shadow = kNoShadow, float widest = 0);
float TextWidth(X86Context& ctx, const std::string& text, float size);  // as Text shows it
void Picture(X86Context& ctx, const KeyPicture* picture, float x, float y, float w, float h, float alpha);

}  // namespace game::frame
