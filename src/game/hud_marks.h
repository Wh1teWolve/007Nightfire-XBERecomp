#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <string_view>

#include "common/guest_call.h"
#include "game/sharp_hud.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// Thin marks and letters drawn over a player's view at the screen's own pixels, for the views through a missile or a
// remote vehicle and for the zoom's scale in a scope.
namespace game::hud {

// The pictures are all in one texture for a size of the view: white marks with a soft dark edge to read on snow.

inline constexpr float kCapital = 0.037f, kSmall = 0.028f;  // the text's heights, in halves of the view's height
inline constexpr float kLarger = 1.3f;                      // in a view that is a part of the screen
inline constexpr std::string_view kLetters = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ-+.:/%";

enum Mark : uint8_t {
    kSolid,       // a piece of plain light
    kSight,       // the missile's and the tank's: a dot, four ticks and a broken ring
    kHover,       // the helicopter's: a dot and wings
    kChevron,     // pointing left
    kRung,        // of the pitch ladder, left half, its tip down
    kHorizon,     // left half
    kTickUpright,
    kTickUprightLong,
    kTickLevel,
    kTickLevelLong,
    kCaretUp,
    kCaretRight,
    kCorner,  // of a frame, top left
    kCell,    // of the range's bar
    kLamp,
    kPoint,  // smaller
    kRing,   // round a lamp
    kRoof,   // the Phoenix Ronin's sight: the top of its eight-sided frame
    kLevel,  // and the line in it
    kMarks
};
inline constexpr size_t kLetterSets = 2, kPieces = kMarks + kLetterSets * kLetters.size();

struct Piece {
    float x = 0, y = 0, w = 0, h = 0;  // texels
    float mid_x = 0, mid_y = 0;        // the point of it that is placed
};

struct Atlas {
    uint32_t texture = 0;
    uint32_t side = 0;
    std::array<Piece, kPieces> pieces;
};
// the marks for a view with so many pixels in half its height, made the first time
const Atlas& AtlasFor(int unit, bool large);

// The queue divides by the size of the texture it was last told of, and a 2D item has that of its own: one for the
// marks, with any texture there is set as the last
uint32_t AnyTexture();

inline constexpr float kFrameWidth = 640, kFrameHeight = 480;
inline constexpr uint32_t kViews = 0x1F661C;  // a player's each
// its sides on the frame
inline constexpr uint32_t kViewLeft = 0xDC, kViewRight = 0xE0, kViewTop = 0xE4, kViewBottom = 0xE8;

// draws pieces over a player's view; places are halves of its height from its middle, down positive
class Painter {
public:
    Painter(X86Context& ctx, uint32_t item, uint32_t view, uint32_t colour)
        : ctx_(ctx), item_(item), screen_(HudScreen()), colour_(colour) {
        sx_ = screen_.w / kFrameWidth, sy_ = screen_.h / kFrameHeight;
        left_ = kernel::G<float>(view + kViewLeft) * sx_, right_ = kernel::G<float>(view + kViewRight) * sx_;
        top_ = kernel::G<float>(view + kViewTop) * sy_, bottom_ = kernel::G<float>(view + kViewBottom) * sy_;
        mid_x_ = std::round((left_ + right_) / 2), mid_y_ = std::round((top_ + bottom_) / 2);
        constexpr float kNarrowest = 1.1f;  // what is drawn reaches as far to the sides
        unit_ = std::min((bottom_ - top_) / 2, (right_ - left_) / 2 / kNarrowest);
        blend_ = kernel::R32(kBlendNow);
        kernel::CallGuest(ctx_, kFlush, {});
        kernel::CallGuest(ctx_, kBlend, {0});
        constexpr float kPart = 0.75f;
        bool large = unit_ < screen_.h / 2 * kPart;
        if (large) letters_ = kLarger;
        atlas_ = &AtlasFor(int(std::lround(unit_)), large);
    }
    ~Painter() {
        kernel::CallGuest(ctx_, kFlush, {});
        kernel::CallGuest(ctx_, kBlend, {blend_});
    }
    Painter(const Painter&) = delete;
    Painter& operator=(const Painter&) = delete;

    bool Ready() const { return atlas_->texture != 0; }
    float Unit() const { return unit_; }  // pixels
    float HalfWide() const { return (right_ - left_) / 2 / unit_; }
    float HalfHigh() const { return (bottom_ - top_) / 2 / unit_; }
    float Units(float of_frame) const { return of_frame * sy_ / unit_; }  // a length on the frame
    float X(float frame_x) const { return (frame_x * sx_ - mid_x_) / unit_; }
    float Y(float frame_y) const { return (frame_y * sy_ - mid_y_) / unit_; }
    float Small() const { return kSmall * letters_; }  // the text's heights
    float Capital() const { return kCapital * letters_; }
    // the letters of a view that is a part of the screen, in any view
    void LargeLetters() { letters_ = kLarger, atlas_ = &AtlasFor(int(std::lround(unit_)), true); }
    void FadeAll(float alpha) { fade_ = alpha; }
    void Colour(uint32_t colour) { colour_ = colour; }
    void Shift(float x, float y) {  // what is drawn from here on, by whole pixels
        shift_x_ = std::round(x * unit_), shift_y_ = std::round(y * unit_);
    }

    void Use(uint32_t texture) {
        kernel::CallGuest(ctx_, kFlush, {});
        kernel::CallGuest(ctx_, kSetTexture, {0, texture});
    }
    void UseMarks() { Use(atlas_->texture); }

    // a picture over the whole view, but for so many texels at its edges
    void Cover(uint32_t texels, uint32_t colour, float inset = 0) {
        float t = float(texels), part = t - 2 * inset;
        Put(left_, top_, right_ - left_, bottom_ - top_, inset, inset, part, part, t, colour, 1);
    }
    void Tint(uint32_t colour, float alpha) { Plain(top_, bottom_ - top_, colour, alpha); }
    // a piece of plain light
    void Bar(float x0, float x1, float y, float high, float alpha) {
        float from = std::max(std::round(mid_x_ + x0 * unit_), left_);
        float to = std::min(std::round(mid_x_ + x1 * unit_), right_);
        if (to <= from) return;
        const Piece& p = atlas_->pieces[kSolid];
        Put(from, std::round(mid_y_ + y * unit_), to - from, std::round(high * unit_), p.x + p.mid_x, p.y + p.mid_y, 1,
            1, float(atlas_->side), colour_, alpha);
    }
    // a level band of light across the view
    void Band(float y, float high, float alpha) {
        float from = std::max(mid_y_ + y * unit_, top_), to = std::min(mid_y_ + (y + high) * unit_, bottom_);
        if (to > from) Plain(from, to - from, colour_, alpha);
    }

    void Draw(size_t piece, float x, float y, float alpha = 1, bool flip_x = false, bool flip_y = false) {
        const Piece& p = atlas_->pieces[piece];
        float mid_x = flip_x ? p.w - p.mid_x : p.mid_x, mid_y = flip_y ? p.h - p.mid_y : p.mid_y;
        Put(mid_x_ + shift_x_ + x * unit_ - mid_x, mid_y_ + shift_y_ + y * unit_ - mid_y, p.w, p.h, flip_x ? p.x + p.w : p.x,
            flip_y ? p.y + p.h : p.y, flip_x ? -p.w : p.w, flip_y ? -p.h : p.h, float(atlas_->side), colour_, alpha);
    }

    // a piece of another picture, for which Use is called first
    void DrawFrom(const Piece& p, float wide, float high, float x, float y, uint32_t colour, float alpha, bool flip) {
        Put(mid_x_ + x * unit_ - (flip ? p.w - p.mid_x : p.mid_x), mid_y_ + y * unit_ - p.mid_y, p.w, p.h,
            flip ? p.x + p.w : p.x, p.y, flip ? -p.w : p.w, p.h, wide, colour, alpha, high);
    }

    // side -1: it begins at x, 0: its middle is there, 1: it ends there; y is its top
    void Text(std::string_view text, float x, float y, int side, bool small = true, float alpha = 1) {
        float step = (small ? Small() : Capital()) * 0.95f;
        float wide = float(text.size()) * step - step * 0.3f;
        x -= side < 0 ? 0 : side ? wide : wide / 2;
        for (char c : text) {
            size_t i = kLetters.find(c);
            // on whole pixels, where a letter is sharpest
            if (i != kLetters.npos) {
                Draw(kMarks + (small ? kLetters.size() : 0) + i, std::round(x * unit_) / unit_,
                     std::round(y * unit_) / unit_, alpha);
            }
            x += step;
        }
    }

private:
    static constexpr uint32_t kSetTexture = 0x103EB0;  // D3DDevice_SetTexture (stage, texture)
    static constexpr uint32_t kSprite = 0xE6790;       // cdecl (x, y, w, h, u, v, uw, vh, colour)
    static constexpr uint32_t kBlend = 0xE5060;        // cdecl (mode), 0 over what is there
    static constexpr uint32_t kFlush = 0xE6030, kBlendNow = 0x2C6F90;

    void Plain(float y, float h, uint32_t colour, float alpha) {
        const Piece& p = atlas_->pieces[kSolid];
        Put(left_, y, right_ - left_, h, p.x + p.mid_x, p.y + p.mid_y, 1, 1, float(atlas_->side), colour, alpha);
    }

    void Put(float x, float y, float w, float h, float u, float v, float uw, float vh, float side, uint32_t colour,
             float alpha, float side_y = 0) {
        constexpr float kShift = 0.03125f;  // what the queue takes from positions (0xE6030)
        constexpr uint32_t kItemW = 0x28, kItemH = 0x2A;
        uint32_t a = uint32_t(std::lround(std::clamp(alpha * fade_, 0.0f, 1.0f) * 255));
        if (!a) return;
        // the queue divides by the size of the game's texture
        float su = float(kernel::G<uint16_t>(item_ + kItemW)) / side;
        float sv = float(kernel::G<uint16_t>(item_ + kItemH)) / (side_y > 0 ? side_y : side);
        kernel::CallGuest(ctx_, kSprite,
                          {Bits(x / sx_ + kShift), Bits(y / sy_ + kShift), Bits(w / sx_), Bits(h / sy_), Bits(u * su),
                           Bits(v * sv), Bits(uw * su), Bits(vh * sv), a << 24 | colour});
        constexpr int kMost = 64;
        if (++queued_ % kMost == 0) kernel::CallGuest(ctx_, kFlush, {});
    }

    X86Context& ctx_;
    uint32_t item_;
    Screen screen_;
    uint32_t colour_;
    float sx_, sy_, left_, right_, top_, bottom_, mid_x_, mid_y_, unit_;
    float fade_ = 1, letters_ = 1, shift_x_ = 0, shift_y_ = 0;
    uint32_t blend_ = 0;
    int queued_ = 0;
    const Atlas* atlas_ = nullptr;
};

}  // namespace game::hud
