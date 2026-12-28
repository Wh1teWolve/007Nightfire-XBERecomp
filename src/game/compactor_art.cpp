#include "game/compactor_art.h"

namespace {

using namespace game::paint;

constexpr int kSide = 32, kFine = 16;  // units are the texels of the game's picture

Light Mix(Light a, Light b, float k) { return {a.r + (b.r - a.r) * k, a.g + (b.g - a.g) * k, a.b + (b.b - a.b) * k}; }

constexpr Light Rgb(uint32_t c) { return {float(c >> 16 & 0xFF) / 255, float(c >> 8 & 0xFF) / 255, float(c & 0xFF) / 255}; }

// soft unevenness, 0 to 1, of spots about one unit wide
float Spots(float x, float y, uint32_t seed) {
    const float fx = std::floor(x), fy = std::floor(y), u = Ease(x - fx), v = Ease(y - fy);
    auto at = [&](float ax, float ay) { return Chance(uint32_t(int(ax) + 512) * 1031 + seed, uint32_t(int(ay) + 512)); };
    const float top = at(fx, fy) + (at(fx + 1, fy) - at(fx, fy)) * u, bottom = at(fx, fy + 1) + (at(fx + 1, fy + 1) - at(fx, fy + 1)) * u;
    return top + (bottom - top) * v;
}
float Wear(float x, float y, uint32_t seed) {
    return 0.5f * Spots(x, y, seed) + 0.3f * Spots(x * 2.3f, y * 2.3f, seed + 7) + 0.2f * Spots(x * 6.1f, y * 6.1f, seed + 13);
}

float Triangle(float x, float y, Pt a, Pt b, Pt c) {
    float d = -1e9f;
    const Pt at[] = {a, b, c, a};
    for (int i = 0; i < 3; i++) {
        const float ex = at[i + 1].x - at[i].x, ey = at[i + 1].y - at[i].y, l = std::hypot(ex, ey);
        d = std::max(d, ((x - at[i].x) * ey - (y - at[i].y) * ex) / l);
    }
    return d;
}

float Scratches(float x, float y, const std::vector<Segment>& lines, float half) {
    float k = 0;
    for (const Segment& l : lines) k = std::max(k, Edge(ToSegment(x, y, l) - half) * Ease(1.4f * Spots(x * 1.7f, y * 1.7f, 91)));
    return k;
}

std::vector<Segment> Scratched(Area a, int count, float longest, uint32_t seed) {
    std::vector<Segment> lines;
    for (int i = 0; i < count; i++) {
        const uint32_t n = seed + uint32_t(i) * 5;
        const float x = a.x0 + (a.x1 - a.x0) * Chance(n, 1), y = a.y0 + (a.y1 - a.y0) * Chance(n, 2);
        const float way = 0.5f + 2.2f * Chance(n, 3), l = longest * (0.3f + 0.7f * Chance(n, 4));
        lines.push_back({{x, y}, {x + std::cos(way) * l, y + std::sin(way) * l}});
    }
    return lines;
}

}  // namespace

game::paint::Image game::CompactorFront() {
    constexpr Area kFace{2, 2, 30, 30}, kPlate{4, 4, 19, 19}, kLabel{20.05f, 11.1f, 29, 16}, kStripes{2.3f, 21, 29.7f, 28};
    constexpr float kX = 11.4f, kY = 11.2f, kCollar = 5.6f, kButton = 4.75f;
    const std::vector<Segment> plate_marks = Scratched(kPlate, 16, 4, 300), face_marks = Scratched(kFace, 14, 5, 700),
                               edge_marks = Scratched({0, 0, 32, 32}, 30, 3, 900);
    const std::vector<Segment> word = gpu::strokes::TextStrokes("ON", (kLabel.x0 + kLabel.x1) / 2, (kLabel.y0 + kLabel.y1) / 2 + 0.05f, 2.9f);
    Screen s(kSide, kSide, kFine);
    for (int v = 0; v < s.h; v++) {
        for (int u = 0; u < s.w; u++) {
            const float x = (float(u) + 0.5f) / kFine, y = (float(v) + 0.5f) / kFine;
            const float wear = Wear(x, y, 3), grain = Chance(uint32_t(u) + 11, uint32_t(v)) - 0.5f;

            // the metal round it, lit from the upper left, its edge bevelled in to the dark face
            const float shade = Clamp((x * 0.55f + y * 0.45f) / 32);
            Light c = Mix(Rgb(0x9B9C9B), Rgb(0x464846), Ease(shade * 1.25f));
            c = c * (0.8f + 0.4f * wear + 0.05f * grain);
            c = Mix(c, Rgb(0xB9BBB8), 0.5f * Scratches(x, y, edge_marks, 0.02f));
            const float in = -BoxDistance(x, y, {0, 0, 32, 32}, 0);
            c = Mix(c, Mix(Rgb(0x40403F), Rgb(0x343533), shade) * (0.85f + 0.3f * wear), Ease((in - 0.8f) / 0.35f));

            // the face: black paint, rubbed grey here and there
            const float face = BoxDistance(x, y, kFace, 0.35f);
            Light black = Rgb(0x110E11) * (0.75f + 0.5f * wear + 0.12f * grain);
            black = Mix(black, Rgb(0x3A393B), 0.7f * Scratches(x, y, face_marks, 0.025f) + 0.35f * Ease((wear - 0.68f) * 6));
            c = Mix(c, black, Edge(face));

            // the stripes, paint that has come off in chips
            const float stripes = BoxDistance(x, y, kStripes, 0);
            if (stripes < 0.5f) {
                const float along = x + 0.74f * (y - 28) - 3.9f, near = along - 6.65f * std::clamp(std::round(along / 6.65f), 0.0f, 3.0f);
                const float band = (std::fabs(near) - 1.15f) * 0.8f;
                const float chips = Ease((Wear(x * 1.6f, y * 1.6f, 41) - 0.63f) * 14);
                const Light yellow = Mix(Rgb(0xB59B04), Rgb(0x8A7500), wear) * (0.94f + 0.1f * grain);
                c = Mix(c, Rgb(0x050506), 0.8f * Edge(stripes));
                c = Mix(c, yellow, Edge(std::max(band, stripes)) * (1 - 0.85f * chips));
            }

            // the button's plate: bare steel, a bright upper left edge and a shadow at the other
            const float plate = BoxDistance(x, y, kPlate, 0.3f);
            c = Mix(c, Rgb(0x030303), 0.7f * Ease(1 - BoxDistance(x - 0.35f, y - 0.4f, kPlate, 0.4f) / 0.7f));
            if (plate < 0.5f) {
                Light steel = Mix(Rgb(0x7C7E7B), Rgb(0x3A3937), Ease(Clamp(((x - 4) * 0.62f + (y - 4) * 0.38f) / 15)));
                steel = steel * (0.84f + 0.3f * wear + 0.06f * (Spots(x * 0.9f, y * 15, 57) - 0.5f) + 0.05f * grain);
                steel = Mix(steel, Rgb(0xA3A6A3), 0.55f * Scratches(x, y, plate_marks, 0.022f));
                const float edge = Clamp(1 + plate / 0.55f);
                const bool lit = std::min(x - kPlate.x0, y - kPlate.y0) < std::min(kPlate.x1 - x, kPlate.y1 - y);
                steel = Mix(steel, lit ? Rgb(0x93A5A3) : Rgb(0x242424), 0.85f * edge);
                for (float sx : {5.35f, 17.65f})
                    for (float sy : {5.35f, 17.65f}) {  // a screw at each corner
                        const float d = std::hypot(x - sx, y - sy);
                        steel = Mix(steel, Rgb(0x1C1C1C), 0.7f * Edge(d - 0.62f));
                        steel = Mix(steel, Mix(Rgb(0x9A9C9A), Rgb(0x4C4C4B), Clamp(0.5f + (x - sx + y - sy))), Edge(d - 0.5f));
                        const float turn = 0.6f + sx * 1.3f + sy * 0.7f, slot = std::fabs((x - sx) * std::sin(turn) - (y - sy) * std::cos(turn));
                        steel = Mix(steel, Rgb(0x151515), Edge(std::max(slot - 0.08f, d - 0.45f)));
                    }
                c = Mix(c, steel, Edge(plate));
            }

            // the button in its collar, with its shadow below on the right
            const float away = std::hypot(x - kX, y - kY);
            c = Mix(c, Rgb(0x0C0A0A), 0.6f * Ease(1 - (std::hypot(x - kX - 0.7f, y - kY - 0.9f) - kCollar + 0.4f) / 1.5f) * Edge(plate));
            const float side = Clamp(0.5f + ((x - kX) * 0.6f + (y - kY) * 0.8f) / (2 * kCollar));
            c = Mix(c, Mix(Rgb(0x8E6A67), Rgb(0x2C1513), side) * (0.85f + 0.3f * wear), Edge(away - kCollar));
            c = Mix(c, Rgb(0x180303), Edge(away - kButton - 0.22f));
            if (away < kButton + 0.5f) {
                const float rim = away / kButton;
                Light red = Mix(Rgb(0xB00202), Rgb(0x540202), Ease(side * 1.15f));
                red = Mix(red, Rgb(0x6A0000), 0.55f * Ease(1 - away / 2.6f));  // hollowed by thumbs
                red = Mix(red, Mix(Rgb(0xC92A1E), Rgb(0x2E0000), Ease((side - 0.2f) / 0.6f)), 0.7f * Ease((rim - 0.8f) / 0.2f));
                red = red * (0.86f + 0.28f * wear + 0.04f * grain);
                const float shine = std::hypot((x - kX + 2.1f) * 0.8f + (y - kY + 2.3f) * 0.5f, ((y - kY + 2.3f) * 0.8f - (x - kX + 2.1f) * 0.5f) * 1.9f);
                red = Mix(red, Rgb(0xE86A58), 0.6f * Ease(1 - shine / 1.5f));
                c = Mix(c, red, Edge(away - kButton));
            }

            // the arrow at the button
            const float arrow = Triangle(x, y, {20.2f, 6.6f}, {24, 3.5f}, {24, 9.7f});
            if (arrow < 0.5f) c = Mix(c, Mix(Rgb(0xAA9002), Rgb(0x877200), wear) * (0.95f + 0.08f * grain), Edge(arrow) * (1 - 0.8f * Ease((Wear(x * 2, y * 2, 77) - 0.66f) * 14)));

            // the label, whose word is hardly to be read in the game's
            const float label = BoxDistance(x, y, kLabel, 0.25f);
            if (label < 0.5f) {
                Light paper = Mix(Rgb(0xA8957C), Rgb(0x8A7A69), Wear(x * 0.8f, y * 0.8f, 23)) * (0.95f + 0.07f * grain);
                paper = Mix(paper, Rgb(0x4A4035), 0.5f * Clamp(1 + label / 0.4f));
                float ink = 1e9f;
                for (const Segment& l : word) ink = std::min(ink, ToSegment(x, y, l));
                paper = Mix(paper, Rgb(0x2B2622), Edge(ink - 0.3f) * (0.95f - 0.7f * Ease((Wear(x * 2.4f, y * 2.4f, 61) - 0.6f) * 9)));
                c = Mix(c, paper, Edge(label));
            }
            s.px[size_t(v) * s.w + u] = c;
        }
    }
    Image image{uint32_t(s.w), uint32_t(s.h), {}};
    image.px.reserve(s.px.size());
    auto byte = [](float v) { return uint32_t(std::lround(Clamp(v) * 255)); };
    for (const Light& p : s.px) image.px.push_back(0xFF000000 | byte(p.r) << 16 | byte(p.g) << 8 | byte(p.b));
    return image;
}
