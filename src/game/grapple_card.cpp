#include "game/grapple_card.h"

#include "game/drawn_texture.h"
#include "game/paint.h"

namespace {

using namespace game::paint;

constexpr const char* kName = "640_grapple_icon";
constexpr uint32_t kSide = 256;
constexpr float kFine = float(kSide) / 64;  // units are the texels of the game's picture

using Shape = std::vector<Pt>;

constexpr Pt kMiddle{30.5f, 28.6f};  // the hook's own 0, 0 on the card

Shape Box(float half, float y0, float y1) { return {{-half, y0}, {half, y0}, {half, y1}, {-half, y1}}; }

// a bend from a to c, drawn towards b
void Bend(Shape& s, Pt a, Pt b, Pt c) {
    constexpr int kSteps = 12;
    for (int i = 0; i <= kSteps; i++) {
        const float t = float(i) / kSteps, k0 = (1 - t) * (1 - t), k1 = 2 * t * (1 - t), k2 = t * t;
        s.push_back({k0 * a.x + k1 * b.x + k2 * c.x, k0 * a.y + k1 * b.y + k2 * c.y});
    }
}

Shape Barb(float side) {
    Shape s;
    Bend(s, {1.2f * side, -14}, {9 * side, -6}, {12.5f * side, 6});
    s.push_back({12.7f * side, 6.6f});
    Bend(s, {9.6f * side, 2.6f}, {6.5f * side, -2}, {1.2f * side, -6});
    return s;
}

std::vector<Segment> Lines(const Shape& s, bool closed) {
    constexpr float kSize = .9f;
    auto on = [](Pt p) { return Pt{kMiddle.x + p.x * kSize, kMiddle.y + p.y * kSize}; };
    std::vector<Segment> out;
    for (size_t i = 0; i + (closed ? 0 : 1) < s.size(); i++) out.push_back({on(s[i]), on(s[(i + 1) % s.size()])});
    return out;
}

// how far x, y is from the lines, less than 0 inside of them
float Away(float x, float y, const std::vector<Segment>& lines, bool closed) {
    float d = 1e9f;
    bool inside = false;
    for (const Segment& l : lines) {
        d = std::min(d, ToSegment(x, y, l));
        if (closed && (l.a.y > y) != (l.b.y > y) && x < l.a.x + (l.b.x - l.a.x) * (y - l.a.y) / (l.b.y - l.a.y)) inside = !inside;
    }
    return inside ? -d : d;
}

float Covers(float distance) { return Clamp(0.5f - distance * kFine); }

Image Card() {
    constexpr float kLine = 1.55f, kCord = 3.4f, kCore = 0.9f, kPale[] = {226, 198, 158}, kDark[] = {20, 18, 12};
    const Shape shapes[] = {Barb(1), Barb(-1), Box(1.9f, -4, 12),                                    // the shaft
                            {{0, -27}, {3.1f, -15}, {2.2f, -10}, {-2.2f, -10}, {-3.1f, -15}},       // the point
                            Box(3.4f, -10.5f, -4), Box(3.8f, 11, 16), Box(2.4f, 16, 20)};           // the barbs' collar, the tail's
    std::vector<std::vector<Segment>> parts;
    for (const Shape& s : shapes) parts.push_back(Lines(s, true));
    Shape rope;  // slack, and on out of the card
    for (int i = 0; i <= 40; i++) rope.push_back({4.2f * std::sin(float(i) * .1785f), 20 + float(i) * .425f});
    const std::vector<Segment> cord = Lines(rope, false);

    t_fine = kFine;
    Image out{kSide, kSide, std::vector<uint32_t>(size_t(kSide) * kSide)};
    for (uint32_t v = 0; v < kSide; v++) {
        for (uint32_t u = 0; u < kSide; u++) {
            const float x = (float(u) + 0.5f) / kFine, y = (float(v) + 0.5f) / kFine;
            const float inner = Covers(BoxDistance(x, y, {11, 2, 50, 62}, 1.6f)), frame = Covers(BoxDistance(x, y, {9.1f, 0.1f, 51.9f, 63.9f}, 3.2f)) - inner;
            const float to_cord = Away(x, y, cord, false);
            float solid = Covers(to_cord - kCord / 2), pale = solid * (1 - Covers(to_cord - kCore / 2));
            for (const std::vector<Segment>& part : parts) {
                const float d = Away(x, y, part, true), line = Covers(std::fabs(d) - kLine / 2), fill = Covers(d);
                pale = std::max(pale * (1 - fill), line);
                solid = std::max(solid, std::max(fill, line));
            }
            const float shine = 0.78f + 0.22f * (1 - std::fabs(y - 32) / 32);  // the frame is brightest halfway down
            float alpha = std::max(inner * (0.5f * (1 - solid) + solid), frame);
            uint32_t pixel = uint32_t(std::lround(Clamp(alpha) * 255)) << 24;
            for (int c = 0; c < 3; c++) {
                float value = kDark[c] * (1 - solid) * (1 - pale) + kPale[c] * pale;
                value = value * (1 - frame) + kPale[c] * shine * frame;
                if (inner <= 0) value = kPale[c] * shine;  // no dark edge round it
                pixel |= uint32_t(std::lround(std::clamp(value, 0.0f, 255.0f))) << (16 - c * 8);
            }
            out.px[size_t(v) * kSide + u] = pixel;
        }
    }
    return out;
}

}  // namespace

void game::GrappleCardFrame() {
    static FoundTexture found;
    static OwnPixels pixels;
    static uint32_t frame = 0;
    if (!StillThere(found, kName)) {
        found = {};
        if (frame++ % 32 || !FindTexture(found, kName)) return;
    }
    if (!pixels.data) {
        if (!MakePixels(pixels, kSide, kSide)) return;
        PutPixels(pixels, found, Texels(Card()));
    }
    PointTexture(found, pixels, true);  // nothing once it is so
}
