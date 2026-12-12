// The pictures of keyboard keys and mouse buttons, drawn here: a key is a dark cap with its label or an arrow, a mouse
// has the button meant lit, its wheel with an arrow beside it.
#include "d3d/key_art.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string_view>

#include "d3d/strokes.h"

namespace gpu::key_art {
namespace {

using namespace strokes;

constexpr float kHeight = 32;  // units
constexpr int kScale = 4;      // pixels a unit
constexpr Colour kDark{30, 30, 30, 255};
constexpr Colour kSide{78, 78, 78, 255};  // of a cap, under its top
constexpr Colour kEdge{165, 165, 165, 255};
constexpr Colour kWhite{255, 255, 255, 255};

enum class Arrow { None, Up, Down, Left, Right };

struct Label {
    const char* key;
    const char* label;
    Arrow arrow = Arrow::None;
};
constexpr Label kLabels[] = {
    {"UP", "", Arrow::Up}, {"DOWN", "", Arrow::Down}, {"LEFT", "", Arrow::Left}, {"RIGHT", "", Arrow::Right},
    {"BACKSPACE", "BKSP"}, {"CAPSLOCK", "CAPS"}, {"INSERT", "INS"}, {"DELETE", "DEL"}, {"PAGEUP", "PGUP"},
    {"PAGEDOWN", "PGDN"}, {"LALT", "ALT"}, {"RALT", "ALT"}, {"BACKTICK", "`"}, {"MINUS", "-"}, {"EQUALS", "="},
    {"LBRACKET", "["}, {"RBRACKET", "]"}, {"BACKSLASH", "\\"}, {"SEMICOLON", ";"}, {"QUOTE", "'"}, {"COMMA", ","},
    {"PERIOD", "."}, {"SLASH", "/"}, {"NUMPADPLUS", "NUM +"}, {"NUMPADMINUS", "NUM -"}, {"NUMPADSTAR", "NUM *"},
    {"NUMPADSLASH", "NUM /"}, {"NUMPADPERIOD", "NUM ."},
};

Label LabelOf(const std::string& key) {
    for (const Label& l : kLabels) {
        if (key == l.key) return l;
    }
    return {key.c_str(), key.c_str()};
}

void Point(Canvas& c, Arrow arrow, float cx, float cy, float size) {
    std::vector<Pt> corners;
    float long_way = size * 0.5f;
    float half = size * 0.6f;
    switch (arrow) {
        case Arrow::Up: corners = {{cx, cy - long_way}, {cx + half, cy + long_way}, {cx - half, cy + long_way}}; break;
        case Arrow::Down: corners = {{cx, cy + long_way}, {cx - half, cy - long_way}, {cx + half, cy - long_way}}; break;
        case Arrow::Left: corners = {{cx - long_way, cy}, {cx + long_way, cy - half}, {cx + long_way, cy + half}}; break;
        case Arrow::Right: corners = {{cx + long_way, cy}, {cx - long_way, cy + half}, {cx - long_way, cy - half}}; break;
        case Arrow::None: return;
    }
    Area around{cx - size, cy - size, cx + size, cy + size};
    Fill(c, around, kWhite, [&](float x, float y) { return PolygonDistance(x, y, corners); });
}

// a cap seen a little from the front, its side showing under the top; returns the top
Area Cap(Canvas& c, Area a) {
    float size = a.y1 - a.y0;
    float round = size * 0.18f;
    float rim = std::max(1.0f, size * 0.05f);
    Area side{a.x0 + rim, a.y0 + rim, a.x1 - rim, a.y1 - rim};
    Area top{side.x0, side.y0, side.x1, side.y1 - size * 0.1f};
    Fill(c, a, kEdge, [&](float x, float y) { return BoxDistance(x, y, a, round, round); });
    Fill(c, side, kSide, [&](float x, float y) { return BoxDistance(x, y, side, round - rim, round - rim); });
    Fill(c, top, kDark, [&](float x, float y) { return BoxDistance(x, y, top, round - rim, round - rim); });
    return top;
}

void ArrowCap(Canvas& c, Area a, Arrow arrow) {
    Area top = Cap(c, a);
    Point(c, arrow, (top.x0 + top.x1) / 2, (top.y0 + top.y1) / 2, (top.y1 - top.y0) * 0.45f);
}

float LabelHeight(const char* label) { return label[0] && label[1] ? 12.5f : 15.0f; }
float CapWidth(const char* label) {
    constexpr float kBeside = 7;
    return std::max(kHeight - 2, std::ceil(TextWidth(label, LabelHeight(label)) + 2 * kBeside));
}

enum class Button { Left, Right, Middle, WheelUp, WheelDown, Fourth, Fifth };
struct MouseKey {
    const char* key;
    Button button;
};
constexpr MouseKey kMouseKeys[] = {
    {"LMB", Button::Left},          {"RMB", Button::Right},           {"MMB", Button::Middle}, {"WHEEL UP", Button::WheelUp},
    {"WHEEL DOWN", Button::WheelDown}, {"MOUSE4", Button::Fourth}, {"MOUSE5", Button::Fifth},
};

constexpr float kMouseWidth = 24;
constexpr float kArrowWidth = 12;

void Mouse(Canvas& c, float left, Button button) {
    constexpr float kButtons = 14;  // down to here
    Area body{left + 1, 1, left + kMouseWidth - 1, kHeight - 1};
    float round = (body.x1 - body.x0) / 2;
    float middle = (body.x0 + body.x1) / 2;
    Area in{body.x0 + 1.5f, body.y0 + 1.5f, body.x1 - 1.5f, body.y1 - 1.5f};
    auto inside = [&](float x, float y) { return BoxDistance(x, y, in, round - 1.5f, round - 1.5f); };
    Fill(c, body, kEdge, [&](float x, float y) { return BoxDistance(x, y, body, round, round); });
    Fill(c, body, kDark, inside);
    if (button == Button::Left || button == Button::Right) {
        float way = button == Button::Left ? 1.0f : -1.0f;
        Fill(c, body, kWhite, [&](float x, float y) {
            return std::max({inside(x, y) + 0.8f, (x - middle) * way + 1.2f, y - kButtons + 1});
        });
    }
    std::vector<Segment> lines = {{{in.x0, kButtons}, {in.x1, kButtons}}, {{middle, in.y0}, {middle, kButtons}}};
    Fill(c, body, kEdge, [&](float x, float y) { return std::max(inside(x, y), StrokeDistance(x, y, lines, 0.6f)); });
    bool wheel = button == Button::Middle || button == Button::WheelUp || button == Button::WheelDown;
    Area around{middle - 3.2f, 3.8f, middle + 3.2f, 12.2f};
    Area roller{middle - 2, 5, middle + 2, 11};
    Fill(c, around, kDark, [&](float x, float y) { return BoxDistance(x, y, around, 3, 3); });
    Fill(c, roller, wheel ? kWhite : kEdge, [&](float x, float y) { return BoxDistance(x, y, roller, 2, 2); });
    if (button == Button::Fourth) Text(c, "4", middle, 21.5f, 9, 1.8f, kWhite);
    if (button == Button::Fifth) Text(c, "5", middle, 21.5f, 9, 1.8f, kWhite);
    float beside = left + kMouseWidth + kArrowWidth / 2 - 1;
    if (button == Button::WheelUp) Point(c, Arrow::Up, beside, 9, 8);
    if (button == Button::WheelDown) Point(c, Arrow::Down, beside, 9, 8);
}

Canvas Blank(float width) {
    Canvas c;
    c.scale = kScale;
    c.size = int(std::max(width, kHeight)) * kScale;
    c.px.assign(size_t(c.size) * size_t(c.size), {0, 0, 0, 0});
    return c;
}

Image Cut(const Canvas& c, float width) {
    Image out{int(width) * kScale, int(kHeight) * kScale, {}};
    auto channel = [](float v) { return uint32_t(std::clamp(v * 255 + 0.5f, 0.0f, 255.0f)); };
    constexpr uint32_t kClear = uint32_t(kEdge.r) << 16 | uint32_t(kEdge.g) << 8 | kEdge.b;  // what an edge fades into
    for (int y = 0; y < out.height; y++) {
        for (int x = 0; x < out.width; x++) {
            const auto& p = c.px[size_t(y) * size_t(c.size) + size_t(x)];
            float a = p[3];
            out.bgra.push_back(a > 0 ? channel(a) << 24 | channel(p[0] / a) << 16 | channel(p[1] / a) << 8 | channel(p[2] / a)
                                     : kClear);
        }
    }
    return out;
}

Image Pair(Arrow first, Arrow second) {
    constexpr float kCap = 27;
    constexpr float kOver = (kHeight - kCap) / 2;
    float width = std::ceil(2 * kCap + 3);
    Canvas c = Blank(width);
    ArrowCap(c, {1, kOver, kCap, kOver + kCap}, first);
    ArrowCap(c, {kCap + 2, kOver, 2 * kCap + 1, kOver + kCap}, second);
    return Cut(c, width);
}

Image Four() {
    constexpr float kCap = 15;
    constexpr float kWidth = 3 * kCap + 3;
    Canvas c = Blank(kWidth);
    auto cap = [&](int column, int row, Arrow arrow) {
        float x = 1 + float(column) * (kCap + 0.5f);
        float y = 0.5f + float(row) * (kCap + 0.5f);
        ArrowCap(c, {x, y, x + kCap, y + kCap}, arrow);
    };
    cap(1, 0, Arrow::Up);
    cap(0, 1, Arrow::Left);
    cap(1, 1, Arrow::Down);
    cap(2, 1, Arrow::Right);
    return Cut(c, kWidth);
}

}  // namespace

Image Draw(const std::string& key) {
    if (key == kUpDown) return Pair(Arrow::Up, Arrow::Down);
    if (key == kLeftRight) return Pair(Arrow::Left, Arrow::Right);
    if (key == kArrows) return Four();
    for (const MouseKey& m : kMouseKeys) {
        if (key != m.key) continue;
        bool turned = m.button == Button::WheelUp || m.button == Button::WheelDown;
        float width = kMouseWidth + (turned ? kArrowWidth : 0);
        Canvas c = Blank(width);
        Mouse(c, 0, m.button);
        return Cut(c, width);
    }
    std::string numpad;
    constexpr std::string_view kNumpad = "NUMPAD";
    Label label = LabelOf(key);
    if (key.size() == kNumpad.size() + 1 && key.starts_with(kNumpad)) {
        numpad = "NUM " + key.substr(kNumpad.size());
        label.label = numpad.c_str();
    }
    float width = CapWidth(label.label) + 2;
    Canvas c = Blank(width);
    Area cap{1, 1, width - 1, kHeight - 1};
    if (label.arrow != Arrow::None) {
        ArrowCap(c, cap, label.arrow);
        return Cut(c, width);
    }
    Area top = Cap(c, cap);
    float height = LabelHeight(label.label);
    Text(c, label.label, (top.x0 + top.x1) / 2, (top.y0 + top.y1) / 2, height, height * 0.17f, kWhite);
    return Cut(c, width);
}

}  // namespace gpu::key_art
