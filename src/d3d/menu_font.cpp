// The game's letters drawn from a font file. default.xbe has one typeface, ITC Conduit, on two sheets, capitals 12 and 15
// texels high, and Driving.xbe a lighter cut of it on a third. No enlarging gives such small letters their curves back,
// but the typeface's own file does. It can't come with the source: the player puts a copy, or another font, in
// resources\fonts, and without one the game's letters are only enlarged (sharp_art.cpp). Each letter is made
// to fill the box its own one fills, so words keep their width, and is drawn a little wider, as the game has a bolder cut.
#include "d3d/menu_font.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <system_error>
#include <unordered_map>

#include "app/app.h"
#include "common/resources.h"
#include "core/log.h"
#include "d3d/menu_font_letters.h"

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "imstb_truetype.h"

namespace gpu::sharp {
namespace {

constexpr uint32_t kWhite = 0xFFFFFF;

struct Point {
    float x, y;
};

struct Sheet {
    std::span<const GlyphCell> glyphs;
    float bolder;  // texels its strokes are wider by on each side
};

// the typeface's file, if there is one
class FontFile {
   public:
    static const FontFile* Get() {
        static const FontFile file;
        return file.good_ ? &file : nullptr;
    }

    // a letter's outline, closed lines, y down; empty without one
    std::vector<std::vector<Point>> Outline(char16_t letter) const {
        std::vector<std::vector<Point>> out;
        int glyph = stbtt_FindGlyphIndex(&font_, letter);
        if (!glyph) return out;
        stbtt_vertex* v = nullptr;
        int count = stbtt_GetGlyphShape(&font_, glyph, &v);
        constexpr int kSteps = 10;
        for (int i = 0; i < count; i++) {
            Point to{float(v[i].x), -float(v[i].y)};
            if (v[i].type == STBTT_vmove || out.empty()) {
                out.push_back({to});
                continue;
            }
            Point from = out.back().back(), a{float(v[i].cx), -float(v[i].cy)}, b{float(v[i].cx1), -float(v[i].cy1)};
            if (v[i].type == STBTT_vcurve) {  // as a cubic one
                Point c = a;
                a = {from.x + (c.x - from.x) * 2 / 3, from.y + (c.y - from.y) * 2 / 3};
                b = {to.x + (c.x - to.x) * 2 / 3, to.y + (c.y - to.y) * 2 / 3};
            }
            if (v[i].type != STBTT_vline) {
                for (int k = 1; k < kSteps; k++) {
                    float t = float(k) / kSteps, s = 1 - t;
                    float w[] = {s * s * s, 3 * s * s * t, 3 * s * t * t, t * t * t};
                    out.back().push_back({w[0] * from.x + w[1] * a.x + w[2] * b.x + w[3] * to.x,
                                          w[0] * from.y + w[1] * a.y + w[2] * b.y + w[3] * to.y});
                }
            }
            out.back().push_back(to);
        }
        stbtt_FreeShape(&font_, v);
        return out;
    }

   private:
    FontFile() {
        std::filesystem::path path = Find();
        if (path.empty()) return;
        std::ifstream in(path, std::ios::binary);
        bytes_.assign(std::istreambuf_iterator<char>(in), {});
        constexpr size_t kLeast = 1024;
        int at = bytes_.size() < kLeast ? -1 : stbtt_GetFontOffsetForIndex(bytes_.data(), 0);
        good_ = at >= 0 && stbtt_InitFont(&font_, bytes_.data(), at);
        LOGR("menu font: %s %s", path.filename().string().c_str(), good_ ? "draws the letters" : "can't be read");
    }

    // the game's typeface if it is there, else the first font by name
    static std::filesystem::path Find() {
        std::filesystem::path folder = game::Resource("fonts"), best;
        std::error_code none;
        for (const auto& entry : std::filesystem::directory_iterator(folder, none)) {
            std::wstring ending = entry.path().extension().wstring();
            std::ranges::transform(ending, ending.begin(), std::towlower);
            if (ending != L".otf" && ending != L".ttf") continue;
            if (entry.path().filename() == L"conduit-itc-regular.otf") return entry.path();
            if (best.empty() || entry.path() < best) best = entry.path();
        }
        return best;
    }

    std::vector<uint8_t> bytes_;
    stbtt_fontinfo font_{};
    bool good_ = false;
};

// draws the outline over its cell, made to fill the box the game's own letter fills
void DrawGlyph(const FontFile& file, const GlyphCell& c, float bolder, uint32_t scale, uint32_t width,
               std::vector<uint32_t>& picture) {
    std::vector<std::vector<Point>> lines = file.Outline(c.letter);
    Point low{1e9f, 1e9f}, high{-1e9f, -1e9f};
    for (const std::vector<Point>& line : lines) {
        for (Point p : line) {
            low = {std::min(low.x, p.x), std::min(low.y, p.y)};
            high = {std::max(high.x, p.x), std::max(high.y, p.y)};
        }
    }
    if (low.x >= high.x || low.y >= high.y) return;
    float texel = float(scale), wider = bolder * texel;
    float left = float(c.left) * texel + wider, top = float(c.top) * texel + wider;
    float across = (float(c.right) * texel - wider - left) / (high.x - low.x);
    float down = (float(c.bottom) * texel - wider - top) / (high.y - low.y);
    for (std::vector<Point>& line : lines) {
        for (Point& p : line) p = {left + (p.x - low.x) * across, top + (p.y - low.y) * down};
    }
    uint32_t w = (c.x1 - c.x0) * scale, h = (c.y1 - c.y0) * scale;
    for (uint32_t y = 0; y < h; y++) {
        uint32_t* row = &picture[size_t(c.y0 * scale + y) * width * scale + c.x0 * scale];
        for (uint32_t x = 0; x < w; x++) {
            float px = float(x) + 0.5f, py = float(y) + 0.5f, nearest = 1e9f;
            int turns = 0;
            for (const std::vector<Point>& line : lines) {
                for (size_t i = 0; i < line.size(); i++) {
                    Point a = line[i], b = line[(i + 1) % line.size()];
                    float dx = b.x - a.x, dy = b.y - a.y, ax = px - a.x, ay = py - a.y;
                    float length = dx * dx + dy * dy;
                    float t = length > 0 ? std::clamp((ax * dx + ay * dy) / length, 0.0f, 1.0f) : 0;
                    float ex = ax - dx * t, ey = ay - dy * t;
                    nearest = std::min(nearest, ex * ex + ey * ey);
                    float side = dx * ay - dy * ax;
                    if (a.y <= py && b.y > py && side > 0) turns++;
                    if (a.y > py && b.y <= py && side < 0) turns--;
                }
            }
            float inside = turns ? std::sqrt(nearest) : -std::sqrt(nearest);
            row[x] = uint32_t(std::clamp(inside + wider + 0.5f, 0.0f, 1.0f) * 255 + 0.5f) << 24 | kWhite;
        }
    }
}

// each sheet is known by how much its texels show
const Sheet* Find(const std::vector<uint32_t>& texels) {
    static const std::unordered_map<uint64_t, Sheet> sheets = {
        {0x01F83425189FB432ull, {kMenuGlyphs, 0.25f}},
        {0x97751E0064B68D15ull, {kLargeGlyphs, 0.5f}},
        {0x8D55AF0545CC85FCull, {kDrivingGlyphs, 0.12f}}};
    uint64_t hash = 0xCBF29CE484222325ull;
    for (uint32_t texel : texels) hash = (hash ^ (texel >> 24)) * 0x100000001B3ull;
    auto found = sheets.find(hash);
    return found == sheets.end() ? nullptr : &found->second;
}

}  // namespace

bool DrawLetters(const std::vector<uint32_t>& texels, uint32_t width, uint32_t scale, std::vector<uint32_t>& picture) {
    const FontFile* file = FontFile::Get();
    const Sheet* sheet = file ? Find(texels) : nullptr;
    if (!sheet) return false;
    for (const GlyphCell& c : sheet->glyphs) DrawGlyph(*file, c, sheet->bolder, scale, width, picture);
    return true;
}

}  // namespace gpu::sharp
