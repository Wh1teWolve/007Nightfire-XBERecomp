#include "common/ui_atlas.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <mutex>
#include <utility>

#include <imgui.h>

#include "app/app.h"
#include "common/captions.h"
#include "common/resources.h"
#include "common/weapon_wheel.h"
#include "core/log.h"

namespace ui {
namespace {

constexpr float kLines = 1080;  // the sizes are for a display this high
constexpr std::array<float, 6> kSizes = {20, 26, 54, 0, 32.5f, 81};  // 0 is an option
constexpr float kFaceSide = 44;
constexpr uint32_t kLeastHeight = 360;
constexpr ImWchar kLatin[] = {0x20, 0xFF, 0x2026, 0x2026, 0};
constexpr ImWchar kPlain[] = {0x20, 0x7E, 0};
constexpr ImWchar kCapitals[] = {0x20, 0x5A, 0xA1, 0xA1, 0xBF, 0xDF, 0};

std::atomic<bool> g_wanted{false}, g_new_faces{false};
std::mutex g_lock;
std::vector<Face> g_faces;  // as the game has them
std::vector<Picture> g_pictures;

// the renderer's
uint32_t g_height = 0;  // the atlas is made for, 0 while it has only ImGui's letters
uint32_t g_asked = 0;   // a height that has just come: the window may still be dragged
int g_asked_for = 0;
float g_subtitles = 0;  // the size of theirs
std::array<ImFont*, kSizes.size()> g_fonts{};
std::map<uint32_t, int> g_rects;  // by character
// the lobby's portraits show a face's middle zoomed in (DrawFaceMiddle), larger than the face's own rect has it: a copy
// of each face as large as they need, though never past the picture's own pixels, so they are drawn from it once
std::map<uint32_t, int> g_middle_rects;  // by character
constexpr float kMiddleSide = 94;  // on a display 1080 high: the lobby's 30 of 480 across, from 0.72 of the face
std::map<std::string, int> g_picture_rects;  // by name
int g_face_side = 0;

// the menus' own typeface where it is, else one of Windows'
std::filesystem::path Typeface() {
    const wchar_t* windows = _wgetenv(L"WINDIR");
    const std::filesystem::path fonts = std::filesystem::path(windows ? windows : L"C:\\Windows") / "Fonts";
    std::error_code none;
    for (const std::filesystem::path& path :
         {game::Resource("fonts/conduit-itc-regular.otf"), fonts / "bahnschrift.ttf", fonts / "segoeui.ttf"})
        if (std::filesystem::is_regular_file(path, none)) return path;
    return {};
}

void AddLetters(ImFontAtlas* atlas, float unit) {
    std::filesystem::path path = Typeface();
    g_subtitles = captions::SubtitleSize();
    for (size_t i = 0; i < kSizes.size(); i++) {
        float size = std::round((kSizes[i] ? kSizes[i] : g_subtitles) * unit);
        const ImWchar* range = i == size_t(Letters::Large) ? kPlain : i == size_t(Letters::Banner) ? kCapitals : kLatin;
        g_fonts[i] = path.empty() ? nullptr : atlas->AddFontFromFileTTF(path.string().c_str(), size, nullptr, range);
        if (g_fonts[i]) continue;
        ImFontConfig plain;
        plain.SizePixels = size;
        g_fonts[i] = atlas->AddFontDefault(&plain);
    }
}

// the mean of what a pixel covers, or between the nearest where it is enlarged; weighed by alpha
uint32_t Sample(const uint32_t* bgra, int w, int h, float x, float y, float step) {
    float sum[4] = {};
    float all = 0;
    float reach = std::max(step, 1.0f) / 2;
    auto part = [&](float middle, int at) {
        float from = std::max(middle - reach, float(at)), to = std::min(middle + reach, float(at) + 1);
        return std::max(0.0f, to - from);
    };
    for (int v = int(std::floor(y - reach)); float(v) < y + reach; v++)
        for (int u = int(std::floor(x - reach)); float(u) < x + reach; u++) {
            float weight = part(x, u) * part(y, v);
            uint32_t c = bgra[size_t(std::clamp(v, 0, h - 1)) * size_t(w) + size_t(std::clamp(u, 0, w - 1))];
            float alpha = float(c >> 24) / 255 * weight;
            all += weight;
            sum[3] += alpha;
            for (int k = 0; k < 3; k++) sum[k] += float(c >> (16 - 8 * k) & 0xFF) * alpha;  // red first
        }
    if (sum[3] <= 0 || all <= 0) return 0;
    auto byte = [](float value) { return uint32_t(std::lround(std::clamp(value, 0.0f, 255.0f))); };
    return IM_COL32(byte(sum[0] / sum[3]), byte(sum[1] / sum[3]), byte(sum[2] / sum[3]), byte(sum[3] / all * 255));
}

void FillFaces(ImFontAtlas* atlas) {
    unsigned char* bytes = nullptr;
    int width = 0, height = 0;
    atlas->GetTexDataAsRGBA32(&bytes, &width, &height);
    auto* pixels = reinterpret_cast<uint32_t*>(bytes);
    std::lock_guard lock(g_lock);
    for (const Face& face : g_faces) {
        for (const auto* rects : {&g_rects, &g_middle_rects}) {
            auto found = rects->find(face.character);
            const ImFontAtlasCustomRect* rect = found == rects->end() ? nullptr : atlas->GetCustomRectByIndex(found->second);
            if (!rect || !rect->IsPacked()) continue;
            float step = float(face.side) / float(rect->Width);
            for (int y = 0; y < rect->Height; y++)
                for (int x = 0; x < rect->Width; x++)
                    pixels[(rect->Y + y) * width + rect->X + x] =
                        Sample(face.bgra.data(), int(face.side), int(face.side), (float(x) + 0.5f) * step, (float(y) + 0.5f) * step, step);
        }
    }
    for (const Picture& picture : g_pictures) {
        auto found = g_picture_rects.find(picture.name);
        const ImFontAtlasCustomRect* rect = found == g_picture_rects.end() ? nullptr : atlas->GetCustomRectByIndex(found->second);
        if (!rect || !rect->IsPacked()) continue;
        float step = float(picture.height) / float(rect->Height);
        for (int y = 0; y < rect->Height; y++)
            for (int x = 0; x < rect->Width; x++)
                pixels[(rect->Y + y) * width + rect->X + x] =
                    Sample(picture.bgra.data(), picture.width, picture.height, (float(x) + 0.5f) * step, (float(y) + 0.5f) * step, step);
    }
}

}  // namespace

void Want() { g_wanted = true; }

void SetFaces(std::vector<Face> faces) {
    std::erase_if(faces, [](const Face& f) { return !f.side || f.bgra.size() != size_t(f.side) * f.side; });
    std::lock_guard lock(g_lock);
    g_faces = std::move(faces);
    g_new_faces = true;
    g_wanted = true;
}

void AddPicture(Picture picture) {
    if (picture.width <= 0 || picture.height <= 0 || picture.bgra.size() != size_t(picture.width) * size_t(picture.height)) return;
    std::lock_guard lock(g_lock);
    for (const Picture& p : g_pictures)
        if (p.name == picture.name) return;
    g_pictures.push_back(std::move(picture));
    g_new_faces = true;
    g_wanted = true;
}

bool HasPicture(const std::string& name) {
    std::lock_guard lock(g_lock);
    return std::any_of(g_pictures.begin(), g_pictures.end(), [&](const Picture& p) { return p.name == name; });
}

bool HasFaces() {
    std::lock_guard lock(g_lock);
    return !g_faces.empty();
}

void Prepare() {
    g_asked = g_height;
    if (g_height) return Remake(g_height);  // another renderer takes the window
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    atlas->Clear();
    atlas->AddFontDefault();
    wheel::ReserveIcons(atlas);
    if (atlas->Build()) wheel::FillIcons(atlas);
}

bool Stale(uint32_t height) {
    constexpr int kSteady = 20;  // frames
    if (!g_wanted || height < kLeastHeight) return false;
    if (!g_height || g_new_faces || g_subtitles != captions::SubtitleSize()) return true;
    if (height != std::exchange(g_asked, height)) g_asked_for = 0;
    return height != g_height && ++g_asked_for > kSteady;
}

void Remake(uint32_t height) {
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    atlas->Clear();
    float unit = float(height) / kLines;
    atlas->AddFontDefault();  // first: the settings panel's
    AddLetters(atlas, unit);
    wheel::ReserveIcons(atlas);
    g_rects.clear();
    g_middle_rects.clear();
    g_new_faces = false;
    g_face_side = int(std::lround(kFaceSide * unit));
    {
        std::lock_guard lock(g_lock);
        for (const Face& face : g_faces) {
            int side = int(std::lround(face.shown * unit));
            g_rects[face.character] = atlas->AddCustomRectRegular(side, side);
            int middle = (std::min)(int(face.side), int(std::lround(kMiddleSide * unit)));
            if (middle > side) g_middle_rects[face.character] = atlas->AddCustomRectRegular(middle, middle);
        }
        g_picture_rects.clear();
        for (const Picture& picture : g_pictures) {
            int tall = int(std::lround(picture.high * unit));
            int wide = int(std::lround(float(tall) * float(picture.width) / float(picture.height)));
            g_picture_rects[picture.name] = atlas->AddCustomRectRegular((std::max)(wide, 1), (std::max)(tall, 1));
        }
    }
    g_height = g_asked = height;
    if (!atlas->Build()) return LOGE("interface: the letters could not be made");
    wheel::FillIcons(atlas);
    FillFaces(atlas);
    LOGR("interface: letters for %u lines, %zu faces, %d x %d", height, g_rects.size(), atlas->TexWidth, atlas->TexHeight);
}

bool Ready() { return g_height && g_fonts[0]; }
float Unit() { return ImGui::GetIO().DisplaySize.y / kLines; }
ImFont* Font(Letters letters) { return g_fonts[size_t(letters)]; }

ImVec2 Centred(ImFont* font, float size, const char* text, ImVec2 middle) {
    const float scale = size / font->FontSize;
    float x = 0, left = 1e9f, right = -1e9f, top = 1e9f, bottom = -1e9f;
    for (const char* c = text; *c; c++) {
        const ImFontGlyph* g = font->FindGlyph(ImWchar(uint8_t(*c)));
        if (!g) continue;
        left = (std::min)(left, x + g->X0), right = (std::max)(right, x + g->X1);
        top = (std::min)(top, g->Y0), bottom = (std::max)(bottom, g->Y1);
        x += g->AdvanceX;
    }
    if (left > right) return middle;
    return {std::round(middle.x - (left + right) / 2 * scale), std::round(middle.y - (top + bottom) / 2 * scale)};
}

// while the window is dragged the letters are stretched to it
float Size(Letters letters) {
    float made = Font(letters)->FontSize;
    return uint32_t(ImGui::GetIO().DisplaySize.y) == g_height ? made : made * ImGui::GetIO().DisplaySize.y / float(g_height);
}

float Width(Letters letters, std::string_view text) {
    return Font(letters)->CalcTextSizeA(Size(letters), FLT_MAX, 0, text.data(), text.data() + text.size()).x;
}

void Text(ImDrawList* list, Letters letters, float x, float y, uint32_t colour, std::string_view text, Side side, float shadow) {
    if (text.empty()) return;
    float size = Size(letters);
    if (side != Side::Left) x -= Width(letters, text) / (side == Side::Middle ? 2.0f : 1.0f);
    ImVec2 at{std::round(x), std::round(y - size / 2)};
    const char* end = text.data() + text.size();
    if (shadow > 0) {
        uint32_t dark = IM_COL32(0, 0, 0, (colour >> IM_COL32_A_SHIFT & 0xFF) * 3 / 4);
        list->AddText(Font(letters), size, {at.x + shadow, at.y + shadow}, dark, text.data(), end);
    }
    list->AddText(Font(letters), size, at, colour, text.data(), end);
}

std::string Cut(Letters letters, const std::string& text, float width) {
    if (Width(letters, text) <= width) return text;
    std::string cut = text;
    while (!cut.empty()) {
        do cut.pop_back();
        while (!cut.empty() && (uint8_t(cut.back()) & 0x80) && (uint8_t(text[cut.size()]) & 0xC0) == 0x80);
        if (Width(letters, cut + "...") <= width) return cut + "...";
    }
    return cut;
}

float FaceSide() { return float(g_face_side); }

bool DrawFace(ImDrawList* list, uint32_t character, float x, float y, uint32_t tint, float side) {
    auto found = g_rects.find(character);
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    const ImFontAtlasCustomRect* rect = found == g_rects.end() ? nullptr : atlas->GetCustomRectByIndex(found->second);
    if (!rect || !rect->IsPacked()) return false;
    ImVec2 from, to;
    atlas->CalcCustomRectUV(rect, &from, &to);
    ImVec2 at{std::round(x), std::round(y)};
    list->AddImage(atlas->TexID, at, {at.x + std::round(side), at.y + std::round(side)}, from, to, tint);
    return true;
}

bool DrawPicture(ImDrawList* list, const std::string& name, float x, float y, float wide, float tall, uint32_t tint) {
    auto found = g_picture_rects.find(name);
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    const ImFontAtlasCustomRect* rect = found == g_picture_rects.end() ? nullptr : atlas->GetCustomRectByIndex(found->second);
    if (!rect || !rect->IsPacked()) return false;
    ImVec2 from, to;
    atlas->CalcCustomRectUV(rect, &from, &to);
    list->AddImage(atlas->TexID, {x, y}, {x + wide, y + tall}, from, to, tint);
    return true;
}

bool DrawFaceMiddle(ImDrawList* list, uint32_t character, float x, float y, float wide, float tall, uint32_t tint, float part) {
    auto index = [&]() -> int {
        if (auto m = g_middle_rects.find(character); m != g_middle_rects.end()) return m->second;
        auto f = g_rects.find(character);
        return f == g_rects.end() ? -1 : f->second;
    }();
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    const ImFontAtlasCustomRect* rect = index < 0 ? nullptr : atlas->GetCustomRectByIndex(index);
    if (!rect || !rect->IsPacked() || wide <= 0 || tall <= 0) return false;
    ImVec2 from, to;
    atlas->CalcCustomRectUV(rect, &from, &to);
    // part of the face's side across the box's longer side, the other side in the box's proportion
    float across = part * std::min(1.0f, wide / tall), down = part * std::min(1.0f, tall / wide);
    ImVec2 middle{(from.x + to.x) / 2, (from.y + to.y) / 2}, half{(to.x - from.x) * across / 2, (to.y - from.y) * down / 2};
    ImVec2 at{std::round(x), std::round(y)};
    list->AddImage(atlas->TexID, at, {at.x + std::round(wide), at.y + std::round(tall)}, {middle.x - half.x, middle.y - half.y},
                   {middle.x + half.x, middle.y + half.y}, tint);
    return true;
}

// Windows' signs of 0x80 to 0x9F, which the game's texts have too (its subtitles' apostrophes are 0x92), are not
// Latin-1's: plain ones instead, which all the faces have
std::string PlainSigns(std::string_view text) {
    std::string out;
    for (char ch : text) switch (uint8_t(ch)) {
        case 0x82: out += ','; break;
        case 0x84: case 0x93: case 0x94: out += '"'; break;
        case 0x85: out += "..."; break;
        case 0x8B: case 0x91: case 0x92: case 0x9B: out += '\''; break;
        case 0x8C: out += "OE"; break;
        case 0x95: out += '\xB7'; break;
        case 0x96: case 0x97: out += '-'; break;
        case 0x9C: out += "oe"; break;
        default:
            if (uint8_t(ch) < 0x80 || uint8_t(ch) >= 0xA0) out += ch;
    }
    return out;
}

std::string Utf8(std::string_view latin1) {
    std::string out;
    for (char ch : PlainSigns(latin1)) {
        auto c = uint8_t(ch);
        if (c < 0x80) {
            out += ch;
        } else {
            out += char(0xC0 | c >> 6);
            out += char(0x80 | (c & 0x3F));
        }
    }
    return out;
}

}  // namespace ui
