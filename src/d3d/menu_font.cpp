// The game's letters drawn from a font file. default.xbe has one typeface, ITC Conduit, on two sheets, capitals 12 and 15
// texels high, and Driving.xbe a lighter cut of it on a third. No enlarging gives such small letters their curves back,
// but the typeface's own file does. It can't come with the source: the player puts a copy, or another font, in
// resources\fonts, and without one the game's letters are only enlarged (sharp_art.cpp). Each letter is made
// to fill the box its own one fills, so words keep their width, and is drawn a little wider, as the game has a bolder cut.
//
// The slanted letters of the menus' titles are sharp with title-letters.txt in the fonts folder, which doesn't come with
// the source either. Its lines are "shape", outlines, upright, in texels from their own top:
//   l x y r ..      a filled outline, its corners rounded by r
//   h x y r ..      a hole in the one before it
// and "cell", where one stands on the sheet: its shape's number, x y w h, and the shape's place in the cell. A letter
// with an accent takes two.
#include "d3d/menu_font.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <numbers>
#include <span>
#include <sstream>
#include <string>
#include <system_error>
#include <thread>
#include <unordered_map>

#include "app/app.h"
#include "common/resources.h"
#include "core/log.h"
#include "d3d/menu_font_letters.h"
#include "gpu/shaders.h"

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "imstb_truetype.h"

namespace gpu::sharp {
namespace {

constexpr uint32_t kWhite = 0xFFFFFF;
constexpr uint64_t kTitleSheet = 0x5B62778505093C40ull;  // HashShown of the titles' sheet

struct Point {
    float x, y;
};

struct Shape {
    char kind;
    std::vector<float> v;
};

struct Sheet {
    std::span<const GlyphCell> glyphs;
    float bolder;  // texels its strokes are wider by on each side
};

std::vector<Shape> Read(const char* text) {
    std::vector<Shape> out;
    while (*text) {
        if (*text == ' ') {
            text++;
        } else if (std::isalpha(uint8_t(*text))) {
            out.push_back({*text++, {}});
        } else {
            char* end;
            float value = std::strtof(text, &end);
            if (end == text || out.empty()) break;
            out.back().v.push_back(value);
            text = end;
        }
    }
    return out;
}

// the points with an arc of its own radius in place of each corner, smaller where a side is too short for it
std::vector<Point> Rounded(const std::vector<Point>& p, const std::vector<float>& radii, bool closed) {
    constexpr int kSteps = 12;
    constexpr float kEnd = 0.2f;  // what stays straight at the ends
    constexpr float kPi = std::numbers::pi_v<float>;
    std::vector<Point> out;
    size_t n = p.size();
    for (size_t i = 0; i < n; i++) {
        float r = radii[i];
        if (r <= 0 || (!closed && (i == 0 || i == n - 1))) {
            out.push_back(p[i]);
            continue;
        }
        Point a = p[(i + n - 1) % n], b = p[i], c = p[(i + 1) % n];
        float ul = std::hypot(a.x - b.x, a.y - b.y), vl = std::hypot(c.x - b.x, c.y - b.y);
        Point u{(a.x - b.x) / ul, (a.y - b.y) / ul}, v{(c.x - b.x) / vl, (c.y - b.y) / vl};
        float half = std::acos(std::clamp(u.x * v.x + u.y * v.y, -1.0f, 1.0f)) / 2;
        if (half > kPi / 2 - 0.02f) {
            out.push_back(b);
            continue;
        }
        float before = closed || i > 1 ? ul / 2 : ul - kEnd, after = closed || i + 2 < n ? vl / 2 : vl - kEnd;
        float cut = std::min({r / std::tan(half), before, after});
        float radius = cut * std::tan(half);
        Point m{u.x + v.x, u.y + v.y};
        float away = radius / std::sin(half) / std::hypot(m.x, m.y);
        Point o{b.x + m.x * away, b.y + m.y * away};
        float from = std::atan2(b.y + u.y * cut - o.y, b.x + u.x * cut - o.x);
        float turn = std::remainder(std::atan2(b.y + v.y * cut - o.y, b.x + v.x * cut - o.x) - from, 2 * kPi);
        for (int k = 0; k <= kSteps; k++) {
            float at = from + turn * float(k) / kSteps;
            out.push_back({o.x + radius * std::cos(at), o.y + radius * std::sin(at)});
        }
    }
    return out;
}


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

    // the game's typeface if it is there, else the first font by name
    static std::filesystem::path Path() {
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

   private:
    FontFile() {
        std::filesystem::path path = Path();
        if (path.empty()) return;
        std::ifstream in(path, std::ios::binary);
        bytes_.assign(std::istreambuf_iterator<char>(in), {});
        constexpr size_t kLeast = 1024;
        int at = bytes_.size() < kLeast ? -1 : stbtt_GetFontOffsetForIndex(bytes_.data(), 0);
        good_ = at >= 0 && stbtt_InitFont(&font_, bytes_.data(), at);
        LOGR("menu font: %s %s", path.filename().string().c_str(), good_ ? "draws the letters" : "can't be read");
    }

    std::vector<uint8_t> bytes_;
    stbtt_fontinfo font_{};
    bool good_ = false;
};

using Lines = std::vector<std::vector<Point>>;  // closed

// how far inside the lines a point is, below 0 outside
float Inside(const Lines& lines, Point p) {
    float nearest = 1e9f;
    int turns = 0;
    for (const std::vector<Point>& line : lines) {
        for (size_t i = 0; i < line.size(); i++) {
            Point a = line[i], b = line[(i + 1) % line.size()];
            float dx = b.x - a.x, dy = b.y - a.y, ax = p.x - a.x, ay = p.y - a.y;
            float length = dx * dx + dy * dy;
            float t = length > 0 ? std::clamp((ax * dx + ay * dy) / length, 0.0f, 1.0f) : 0;
            float ex = ax - dx * t, ey = ay - dy * t;
            nearest = std::min(nearest, ex * ex + ey * ey);
            float side = dx * ay - dy * ax;
            if (a.y <= p.y && b.y > p.y && side > 0) turns++;
            if (a.y > p.y && b.y <= p.y && side < 0) turns--;
        }
    }
    return turns ? std::sqrt(nearest) : -std::sqrt(nearest);
}

uint32_t Shown(float inside) { return uint32_t(std::clamp(inside + 0.5f, 0.0f, 1.0f) * 255 + 0.5f) << 24 | kWhite; }

// draws the outline over its cell, made to fill the box the game's own letter fills
void DrawGlyph(const FontFile& file, const GlyphCell& c, float bolder, uint32_t scale, uint32_t width,
               std::vector<uint32_t>& picture) {
    Lines lines = file.Outline(c.letter);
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
            row[x] = Shown(Inside(lines, {float(x) + 0.5f, float(y) + 0.5f}) + wider);
        }
    }
}

struct TitleCell {
    uint32_t shape, x, y, w, h;
    int32_t across, down;
};

// the titles' letters, if their file is there
struct TitleFile {
    std::vector<std::vector<Shape>> shapes;
    std::vector<TitleCell> cells;

    static const TitleFile* Get() {
        static const TitleFile file = Load();
        return file.cells.empty() ? nullptr : &file;
    }

   private:
    static TitleFile Load() {
        constexpr uint32_t kWidth = 512, kHeight = 128;  // the sheet's
        TitleFile file;
        std::ifstream in(game::Resource("fonts/title-letters.txt"));
        if (!in) return file;
        for (std::string line; std::getline(in, line);) {
            std::istringstream words(line);
            std::string kind;
            words >> kind;
            if (kind == "shape") file.shapes.push_back(Read(line.c_str() + line.find(kind) + kind.size()));
            if (kind != "cell") continue;
            TitleCell c;
            bool good = bool(words >> c.shape >> c.x >> c.y >> c.w >> c.h >> c.across >> c.down);
            good = good && c.shape < file.shapes.size() && c.x < kWidth && c.y < kHeight && c.w <= kWidth - c.x && c.h <= kHeight - c.y;
            if (!good) {
                LOGR("menu font: title-letters.txt can't be read");
                return {};
            }
            file.cells.push_back(c);
        }
        LOGR("menu font: title-letters.txt draws the titles, %zu letters", file.cells.size());
        return file;
    }
};

// each(i) for all below count, letters that have their cells to themselves
template <class Each>
void OnThreads(size_t count, Each each) {
    std::atomic<size_t> next = 0;
    auto work = [&] {
        for (size_t i = next++; i < count; i = next++) each(i);
    };
    std::vector<std::thread> threads;
    for (uint32_t n = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 8u); n > 1; n--) threads.emplace_back(work);
    work();
    for (std::thread& t : threads) t.join();
}

// clears each letter's cell of the titles' sheet and draws its shapes there, slanted
void DrawTitles(const TitleFile& file, uint32_t scale, uint32_t width, std::vector<uint32_t>& picture) {
    constexpr float kSlant = 0.25f;
    float texel = float(scale);
    auto each = [&](const TitleCell& c, auto visit) {
        for (uint32_t y = 0; y < c.h * scale; y++) {
            uint32_t* row = &picture[size_t(c.y * scale + y) * width * scale + c.x * scale];
            for (uint32_t x = 0; x < c.w * scale; x++) visit(row[x], Point{float(x) + 0.5f, float(y) + 0.5f});
        }
    };
    for (const TitleCell& c : file.cells) each(c, [](uint32_t& px, Point) { px = kWhite; });
    std::map<std::pair<uint32_t, uint32_t>, std::vector<const TitleCell*>> places;  // an accent shares its letter's
    for (const TitleCell& c : file.cells) places[{c.x, c.y}].push_back(&c);
    std::vector<std::vector<const TitleCell*>> apart;
    for (auto& [at, cells] : places) apart.push_back(std::move(cells));
    auto draw = [&](const TitleCell& c) {
        std::vector<Lines> parts;  // an outline and its holes each
        for (const Shape& s : file.shapes[c.shape]) {
            std::vector<Point> corners;
            std::vector<float> radii;
            for (size_t i = 0; i + 2 < s.v.size(); i += 3) {
                corners.push_back({s.v[i], s.v[i + 1]});
                radii.push_back(s.v[i + 2]);
            }
            std::vector<Point> line = Rounded(corners, radii, true);
            for (Point& p : line) {
                p = {(p.x - kSlant * p.y + float(c.across)) * texel, (p.y + float(c.down)) * texel};
            }
            if (s.kind == 'l' || parts.empty()) parts.emplace_back();
            parts.back().push_back(std::move(line));
        }
        for (const Lines& part : parts) {
            each(c, [&](uint32_t& px, Point p) { px = std::max(px, Shown(Inside(part, p))); });
        }
    };
    OnThreads(apart.size(), [&](size_t i) {
        for (const TitleCell* c : apart[i]) draw(*c);
    });
}

// a sheet is known by how much its texels show
uint64_t HashShown(const std::vector<uint32_t>& texels) {
    uint64_t hash = 0xCBF29CE484222325ull;
    for (uint32_t texel : texels) hash = (hash ^ (texel >> 24)) * 0x100000001B3ull;
    return hash;
}

const Sheet* Find(const std::vector<uint32_t>& texels) {
    static const std::unordered_map<uint64_t, Sheet> sheets = {
        {0x01F83425189FB432ull, {kMenuGlyphs, 0.25f}},
        {0x97751E0064B68D15ull, {kLargeGlyphs, 0.5f}},
        {0x8D55AF0545CC85FCull, {kDrivingGlyphs, 0.12f}}};
    auto found = sheets.find(HashShown(texels));
    return found == sheets.end() ? nullptr : &found->second;
}

}  // namespace

bool KnownLetters(const std::vector<uint32_t>& texels) {
    return (FontFile::Get() && Find(texels)) || TitleLetters(texels);
}

uint64_t LettersVersion() {
    static const uint64_t version = [] {
        constexpr uint32_t kDrawing = 1;  // raised when the letters are drawn another way from the same shapes
        uint64_t h = Hash(&kDrawing, sizeof(kDrawing));
        auto add = [&](const auto&... cells) { ((h = Hash(cells, sizeof(cells), h)), ...); };
        add(kMenuGlyphs, kLargeGlyphs, kDrivingGlyphs);
        for (const std::filesystem::path& file : {FontFile::Path(), game::Resource("fonts/title-letters.txt")}) {
            std::ifstream in(file, std::ios::binary);
            std::string bytes{std::istreambuf_iterator<char>(in), {}};
            h = Hash(bytes.data(), bytes.size(), h);
        }
        return h;
    }();
    return version;
}

bool TitleLetters(const std::vector<uint32_t>& texels) { return HashShown(texels) == kTitleSheet && TitleFile::Get(); }

bool DrawLetters(const std::vector<uint32_t>& texels, uint32_t width, uint32_t scale, std::vector<uint32_t>& picture) {
    if (TitleLetters(texels)) {
        DrawTitles(*TitleFile::Get(), scale, width, picture);
        return true;
    }
    const FontFile* file = FontFile::Get();
    const Sheet* sheet = file ? Find(texels) : nullptr;
    if (!sheet) return false;
    OnThreads(sheet->glyphs.size(), [&](size_t i) {
        DrawGlyph(*file, sheet->glyphs[i], sheet->bolder, scale, width, picture);
    });
    return true;
}

}  // namespace gpu::sharp
