#include "common/overlay_keys.h"

#include <cfloat>
#include <cmath>

#include <imgui.h>

#include "common/ui_atlas.h"
#include "d3d/button_art.h"
#include "d3d/key_art.h"

namespace overlay_keys {
namespace {

constexpr float kMade = 40;      // tall on a display 1080 high, as made in the atlas
constexpr int kPadSide = 128;    // the controller's pictures, drawn this square before the atlas takes them
constexpr float kLetters = 0.95f;  // the legend's letters, of the keys' height, as the menus' legends
constexpr float kAfterKey = 0.25f, kAfterWords = 0.7f;  // gaps, of the keys' height

struct Made {
    float aspect = 1;  // wide over tall
    bool ok = false;
};

// its picture asked for once; its shape
Made Ask(const std::string& key, bool pad) {
    std::string name = (pad ? "pad:" : "key:") + key;
    static std::vector<std::pair<std::string, Made>> made;
    for (const auto& [n, m] : made)
        if (n == name) return m;
    ui::Picture picture;
    picture.name = name;
    picture.high = kMade;
    if (pad) {
        picture.bgra = gpu::sharp::ButtonPicture(key, kPadSide);
        picture.width = picture.height = picture.bgra.empty() ? 0 : kPadSide;
    } else {
        gpu::key_art::Image image = gpu::key_art::Draw(key);
        picture.width = image.width;
        picture.height = image.height;
        picture.bgra = std::move(image.bgra);
    }
    Made m;
    if (picture.width > 0 && picture.height > 0) {
        m = {float(picture.width) / float(picture.height), true};
        ui::AddPicture(std::move(picture));
    }
    made.emplace_back(name, m);
    return m;
}

}  // namespace

float Width(const std::string& key, bool pad, float high) {
    Made m = Ask(key, pad);
    return m.ok ? high * m.aspect : ui::Width(ui::Letters::Body, key) + high * 0.4f;
}

float Draw(ImDrawList* list, const std::string& key, bool pad, float x, float y, float high) {
    Made m = Ask(key, pad);
    if (!m.ok) {  // no picture for it: its name in a plain box
        float w = Width(key, pad, high);
        list->AddRect({x, y - high / 2}, {x + w, y + high / 2}, IM_COL32_WHITE, high * 0.15f);
        ui::Text(list, ui::Letters::Body, x + w / 2, y, IM_COL32_WHITE, key, ui::Side::Middle);
        return w;
    }
    float w = std::round(high * m.aspect);
    ui::DrawPicture(list, (pad ? "pad:" : "key:") + key, std::round(x), std::round(y - high / 2), w, std::round(high));
    return w;
}

float LegendWidth(const Keys& keys, bool pad, float high) {
    float size = high * kLetters, wide = 0;
    ImFont* font = ui::Font(ui::Letters::Body);
    for (const auto& [key, what] : keys)
        wide += Width(key, pad, high) + high * kAfterKey + (what.empty() ? 0 : font->CalcTextSizeA(size, FLT_MAX, 0, what.c_str()).x + high * kAfterWords);
    return keys.empty() ? 0 : wide - high * kAfterWords;
}

// how far below a text's top the middle of its capitals is
float CapitalsMiddle(ImFont* font, float size) {
    const ImFontGlyph* capital = font->FindGlyph('H');
    return capital ? (capital->Y0 + capital->Y1) / 2 * size / font->FontSize : size / 2;
}

float Legend(ImDrawList* list, const Keys& keys, bool pad, float x, float y, float high, unsigned colour) {
    float size = high * kLetters, from = x;
    ImFont* font = ui::Font(ui::Letters::Body);
    const float top = std::round(y - CapitalsMiddle(font, size));  // the capitals on the keys' middle
    for (const auto& [key, what] : keys) {
        x += Draw(list, key, pad, x, y, high) + high * kAfterKey;
        if (what.empty()) continue;  // another key for the same words
        ImVec2 at{std::round(x), top};
        list->AddText(font, size, {at.x + 1, at.y + 1}, IM_COL32(0, 0, 0, 190), what.c_str());
        list->AddText(font, size, at, colour, what.c_str());
        x += font->CalcTextSizeA(size, FLT_MAX, 0, what.c_str()).x + high * kAfterWords;
    }
    return keys.empty() ? 0 : x - from - high * kAfterWords;
}

}  // namespace overlay_keys
