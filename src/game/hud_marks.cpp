#include "game/hud_marks.h"

#include <map>
#include <utility>
#include <vector>

#include "common/save_keep.h"
#include "game/blood_texture.h"

namespace {

using namespace game::hud;
using kernel::G;
using kernel::R32;
using game::Picture;

constexpr float kDegrees = 57.29578f;

// strokes on a grid 4 wide and 6 high, corners cut: runs of points, each its column and row
constexpr std::string_view kStrokes[] = {
    "10 30 41 45 36 16 05 01 10", "11 20 26", "01 10 30 41 42 06 46", "01 10 30 41 42 33 44 45 36 16 05|13 33",
    "36 30 04 44", "40 00 03 33 44 45 36 06", "30 10 01 05 16 36 45 44 33 03", "00 40 16",
    "10 30 41 42 33 44 45 36 16 05 04 13 02 01 10|13 33", "43 13 02 01 10 30 41 45 36 16",
    "06 02 20 42 46|04 44", "06 00 30 41 42 33 44 45 36 06|03 33", "41 30 10 01 05 16 36 45",
    "06 00 30 41 45 36 06", "40 00 06 46|03 33", "40 00 06|03 33", "41 30 10 01 05 16 36 45 43 23",
    "00 06|40 46|03 43", "20 26", "40 45 36 16 05", "00 06|40 03 46", "00 06 46", "06 00 23 40 46", "06 00 46 40",
    "10 30 41 45 36 16 05 01 10", "06 00 30 41 42 33 03", "10 30 41 45 36 16 05 01 10|34 46",
    "06 00 30 41 42 33 03|23 46", "41 30 10 01 02 13 33 44 45 36 16 05", "00 40|20 26", "00 05 16 36 45 40",
    "00 26 40", "00 16 23 36 40", "00 46|40 06", "00 23 40|23 26", "00 40 06 46", "13 33", "13 33|22 24", "26 26",
    "22 22|25 25", "40 06", "40 06|01 01|45 45"};
static_assert(std::size(kStrokes) == kLetters.size());

std::map<std::pair<int, bool>, Atlas> g_atlases;  // by half the view's height in pixels, and its letters' size
save::Keep g_keep{g_atlases};

class Press {
public:
    Press(float unit, bool large)
        : unit_(unit), side_(std::bit_ceil(uint32_t(std::ceil(unit * (large ? 2.1f : 1.7f))))) {
        light_.assign(size_t(side_) * side_, 0);
        dark_ = light_;
    }

    // room for a mark reaching left, up, right and down of its point, in halves of the view's height
    void Begin(size_t piece, float left, float up, float right, float down) {
        int border = int(std::ceil(Shadow())) + 2;
        int l = int(std::ceil(left * unit_)) + border, u = int(std::ceil(up * unit_)) + border;
        int w = l + int(std::ceil(right * unit_)) + border, h = u + int(std::ceil(down * unit_)) + border;
        if (x_ + w > int(side_)) x_ = 0, y_ += row_, row_ = 0;
        at_ = {float(x_), float(y_), float(w), float(h), float(l), float(u)};
        made_.pieces[piece] = at_;
        x_ += w, row_ = std::max(row_, h);
    }

    void Line(float x0, float y0, float x1, float y1, float width = kThin) {
        float half = std::max(width * unit_, 1.4f) / 2, ox = at_.x + at_.mid_x, oy = at_.y + at_.mid_y;
        x0 = ox + x0 * unit_, x1 = ox + x1 * unit_, y0 = oy + y0 * unit_, y1 = oy + y1 * unit_;
        float dx = x1 - x0, dy = y1 - y0, length = dx * dx + dy * dy;
        Each([&](float x, float y) {
            float t = length > 0 ? std::clamp(((x - x0) * dx + (y - y0) * dy) / length, 0.0f, 1.0f) : 0;
            return half - std::hypot(x - x0 - t * dx, y - y0 - t * dy);
        });
    }

    // the parts of a ring within so many degrees of the diagonals
    void Ring(float radius, float degrees) {
        float half = std::max(kThin * unit_, 1.4f) / 2, r = radius * unit_;
        float ox = at_.x + at_.mid_x, oy = at_.y + at_.mid_y;
        Each([&](float x, float y) {
            float dx = std::fabs(x - ox), dy = std::fabs(y - oy), d = std::hypot(dx, dy);
            float off = std::fabs(std::atan2(dy, dx) * kDegrees - 45);
            return std::min(half - std::fabs(d - r), (degrees - off) / kDegrees * d);
        });
    }

    void Dot(float radius) { Line(0, 0, 0, 0, radius * 2); }

    void Letter(size_t piece, std::string_view strokes, float tall) {
        float cell = tall / 6, width = std::max(tall * 0.125f, 0.0036f);
        Begin(piece, 0, 0, cell * 4, tall);
        while (!strokes.empty()) {
            std::string_view run = strokes.substr(0, strokes.find('|'));
            strokes.remove_prefix(std::min(strokes.size(), run.size() + 1));
            for (size_t i = 0; i + 4 < run.size(); i += 3) {
                auto at = [&](size_t k) { return float(run[k] - '0') * cell; };
                Line(at(i), at(i + 1), at(i + 3), at(i + 4), width);
            }
        }
    }

    void Fill() {
        Each([this](float, float) { return Shadow(); });
    }

    Atlas Finish() {
        Picture p;
        p.width = p.height = side_;
        p.alpha.resize(light_.size()), p.grey.resize(light_.size());
        for (size_t i = 0; i < light_.size(); i++) {
            float l = light_[i], hidden = l + dark_[i] * (1 - l);
            p.alpha[i] = uint8_t(std::lround(hidden * 255));
            p.grey[i] = hidden > 0 ? uint8_t(std::lround(l / hidden * 255)) : 255;
        }
        made_.side = side_;
        if (y_ + row_ <= int(side_)) made_.texture = game::MakeGreyTexture(std::move(p));
        return made_;
    }

private:
    static constexpr float kThin = 0.0038f;

    float Shadow() const { return std::max(0.008f * unit_, 2.0f); }

    template <class Inside>
    void Each(Inside inside) {
        constexpr float kDark = 0.55f;
        // the piece's own pixels but the outermost, which its neighbours' would blend into
        int x1 = std::min(int(at_.x + at_.w), int(side_)) - 1, y1 = std::min(int(at_.y + at_.h), int(side_)) - 1;
        for (int y = int(at_.y) + 1; y < y1; y++) {
            for (int x = int(at_.x) + 1; x < x1; x++) {
                float d = inside(float(x) + 0.5f, float(y) + 0.5f);
                float shade = std::clamp(1 + d / Shadow(), 0.0f, 1.0f);
                size_t i = size_t(y) * side_ + size_t(x);
                light_[i] = std::max(light_[i], std::clamp(d + 0.5f, 0.0f, 1.0f));
                dark_[i] = std::max(dark_[i], kDark * shade * shade);
            }
        }
    }

    float unit_;
    uint32_t side_;
    int x_ = 0, y_ = 0, row_ = 0;
    Piece at_;
    Atlas made_;
    std::vector<float> light_, dark_;
};

Atlas MakeAtlas(int unit, bool large) {
    Press p{float(unit), large};
    p.Begin(kSight, 0.15f, 0.15f, 0.15f, 0.15f);
    p.Dot(0.004f), p.Ring(0.075f, 24);
    for (float s : {-1.0f, 1.0f}) p.Line(s * 0.1f, 0, s * 0.145f, 0), p.Line(0, s * 0.1f, 0, s * 0.145f);
    p.Begin(kRung, 0.32f, 0.01f, 0, 0.03f);
    p.Line(-0.3f, 0, -0.2f, 0), p.Line(-0.2f, 0, -0.2f, 0.018f);
    p.Begin(kHorizon, 0.5f, 0.01f, 0, 0.01f), p.Line(-0.48f, 0, -0.2f, 0);
    p.Begin(kHover, 0.16f, 0.04f, 0.16f, 0.05f);
    p.Dot(0.004f);
    for (float s : {-1.0f, 1.0f}) p.Line(s * 0.15f, 0, s * 0.06f, 0), p.Line(s * 0.06f, 0, s * 0.03f, 0.035f);
    p.Begin(kChevron, 0.03f, 0.05f, 0.03f, 0.05f);
    p.Line(0.018f, -0.042f, -0.018f, 0, 0.005f), p.Line(-0.018f, 0, 0.018f, 0.042f, 0.005f);
    p.Begin(kCorner, 0.01f, 0.01f, 0.1f, 0.06f), p.Line(0, 0, 0.09f, 0), p.Line(0, 0, 0, 0.05f);
    p.Begin(kTickUpright, 0.005f, 0.02f, 0.005f, 0), p.Line(0, -0.013f, 0, 0);
    p.Begin(kTickUprightLong, 0.005f, 0.03f, 0.005f, 0), p.Line(0, -0.025f, 0, 0);
    p.Begin(kTickLevel, 0.02f, 0.005f, 0, 0.005f), p.Line(-0.013f, 0, 0, 0);
    p.Begin(kTickLevelLong, 0.035f, 0.005f, 0, 0.005f), p.Line(-0.028f, 0, 0, 0);
    p.Begin(kCaretUp, 0.02f, 0, 0.02f, 0.025f);
    p.Line(-0.013f, 0.016f, 0, 0), p.Line(0, 0, 0.013f, 0.016f);
    p.Begin(kCaretRight, 0.025f, 0.02f, 0, 0.02f);
    p.Line(-0.016f, -0.013f, 0, 0), p.Line(0, 0, -0.016f, 0.013f);
    p.Begin(kCell, 0.005f, 0.01f, 0.005f, 0.01f), p.Line(0, -0.007f, 0, 0.007f, 0.006f);
    p.Begin(kLamp, 0.01f, 0.01f, 0.01f, 0.01f), p.Dot(0.007f);
    p.Begin(kPoint, 0.01f, 0.01f, 0.01f, 0.01f), p.Dot(0.0042f);
    p.Begin(kRing, 0.02f, 0.02f, 0.02f, 0.02f), p.Ring(0.015f, 45);
    p.Begin(kRoof, 0.12f, 0.08f, 0.12f, 0), p.Line(-0.067f, -0.067f, 0.067f, -0.067f, 0.006f);
    for (float s : {-1.0f, 1.0f}) p.Line(s * 0.067f, -0.067f, s * 0.11f, -0.036f, 0.006f);
    p.Begin(kLevel, 0.07f, 0.01f, 0.07f, 0.01f), p.Dot(0.004f);
    for (float s : {-1.0f, 1.0f}) p.Line(s * 0.06f, 0, s * 0.016f, 0);
    p.Begin(kSolid, 0.01f, 0.01f, 0.01f, 0.01f), p.Fill();
    for (size_t set = 0; set < kLetterSets; set++) {
        for (size_t i = 0; i < kLetters.size(); i++) {
            p.Letter(kMarks + set * kLetters.size() + i, kStrokes[i], (set ? kSmall : kCapital) * (large ? kLarger : 1));
        }
    }
    return p.Finish();
}

}  // namespace

const game::hud::Atlas& game::hud::AtlasFor(int unit, bool large) {
    std::pair size{unit, large};
    auto it = g_atlases.find(size);
    if (it == g_atlases.end()) it = g_atlases.emplace(size, MakeAtlas(unit, large)).first;
    return it->second;
}

uint32_t game::hud::AnyTexture() {
    constexpr uint32_t kTextures = 0x2CC400, kTextureSize = 0x24, kMostTextures = 0x400;
    constexpr uint32_t kSizes = 4, kInTexels = 0x0A;  // two words each
    constexpr uint32_t kTextureSet = 0x2C6F84, kItemSizes = 0x28;
    for (uint32_t i = 1; i < kMostTextures; i++) {
        uint32_t at = kTextures + i * kTextureSize;
        if (!R32(at) || !G<uint16_t>(at + kSizes) || !G<uint16_t>(at + kSizes + 2) || G<uint16_t>(at + kInTexels)) continue;
        kernel::W32(kTextureSet, i);
        return at + kSizes - kItemSizes;
    }
    return 0;
}
