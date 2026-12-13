#include "driving/weapon_icons.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace {

struct Point {
    float x, y;
};

enum Kind {
    kShape,  // a polygon's corners
    kDisc,   // middle, then radii
    kRing,   // middle, radius and half its width, then the degrees it is open by at each end from straight right, 180 for none
};

struct Part {
    Kind kind;
    std::vector<Point> points;
    bool cut = false;  // taken out of the parts before it
};

struct Icon {
    float wide;
    std::vector<Part> parts;
};

Part Box(float left, float top, float right, float bottom, bool cut = false) {
    return {kShape, {{left, top}, {right, top}, {right, bottom}, {left, bottom}}, cut};
}
Part Disc(float x, float y, float rx, float ry) { return {kDisc, {{x, y}, {rx, ry}}}; }
Part Ring(float x, float y, float radius, float half, float degrees = 180) {
    return {kRing, {{x, y}, {radius, half}, {degrees, 0}}};
}

bool In(const Part& part, Point p) {
    const std::vector<Point>& c = part.points;
    if (part.kind == kShape) {
        bool in = false;
        for (size_t i = 0, j = c.size() - 1; i < c.size(); j = i++) {
            if ((c[i].y > p.y) != (c[j].y > p.y) && p.x < c[i].x + (c[j].x - c[i].x) * (p.y - c[i].y) / (c[j].y - c[i].y)) in = !in;
        }
        return in;
    }
    float dx = p.x - c[0].x, dy = p.y - c[0].y;
    if (part.kind == kDisc) return std::hypot(dx / c[1].x, dy / c[1].y) <= 1;
    return std::fabs(std::hypot(dx, dy) - c[1].x) <= c[1].y && std::fabs(std::atan2(dy, dx)) * 57.29578f <= c[2].x;
}

std::vector<Part> Rays(Point middle, float from, float to, float half, int count) {
    std::vector<Part> rays;
    for (int i = 0; i < count; i++) {
        float a = 6.2831853f * float(i) / float(count), c = std::cos(a), s = std::sin(a);
        auto at = [&](float along, float across) { return Point{middle.x + along * c - across * s, middle.y + along * s + across * c}; };
        rays.push_back({kShape, {at(from, -half), at(to, -half * 0.6f), at(to, half * 0.6f), at(from, half)}});
    }
    return rays;
}

std::vector<Part> Torpedo() {
    return {Box(13, 9, 47, 19), Disc(47, 14, 7, 5), {kShape, {{13, 9}, {13, 19}, {6, 16}, {6, 12}}},
            {kShape, {{7, 5}, {11, 5}, {16, 9}, {16, 19}, {11, 23}, {7, 23}}}, Box(2, 8, 4, 20), Box(4, 13, 6, 15), Box(41, 8, 42.6f, 20, true)};
}

std::vector<Part> Rocket() {
    return {Box(13, 10.5f, 42, 17.5f), {kShape, {{43.6f, 10.5f}, {50, 11.5f}, {57, 14}, {50, 16.5f}, {43.6f, 17.5f}}},
            {kShape, {{6, 4}, {12, 4}, {20, 10.5f}, {20, 17.5f}, {12, 24}, {6, 24}, {10, 17.5f}, {10, 10.5f}}}};
}

const Icon kNone = {0, {}};

Icon MakeIcon(uint32_t weapon) {
    auto and_more = [](std::vector<Part> parts, std::vector<Part> more) {
        parts.insert(parts.end(), more.begin(), more.end());
        return parts;
    };
    switch (weapon) {
        case 0:   // machine guns: the vehicle's, the snowmobile's, the ultralight's and the last craft's
        case 24:
        case 27:
        case 29:
            return {62, {Box(12, 8, 34, 16), Box(34, 10.5f, 55, 13.5f), Box(54, 9.5f, 61, 14.5f), Box(3, 9, 12, 11.5f), Box(3, 9, 6, 17),
                         Box(36, 8.8f, 47, 15.2f), Box(38.5f, 8, 40, 16, true), Box(42.5f, 8, 44, 16, true), Box(27, 5, 30, 8),
                         Box(13, 17.5f, 21, 24), {kShape, {{25, 16}, {31, 16}, {39, 27}, {35.5f, 27}, {28, 18.5f}, {23.5f, 27}, {20, 27}}}}};
        case 16:  // cannon
            return {60, {Box(8, 7, 26, 18), Box(26, 9, 50, 16), Box(50, 7.5f, 59, 17.5f), Box(53.7f, 7, 55.3f, 18, true),
                         {kShape, {{12, 18}, {23, 18}, {29, 26}, {6, 26}}}}};
        case 1:  // rockets
        case 25:
        case 28:
        case 30: return {58, Rocket()};
        case 31: return {66, and_more(Rocket(), {Ring(48, 14, 13, 1.1f, 38), Ring(48, 14, 17, 1.1f, 38)})};
        case 2:  // missile
            return {62, {Box(9, 11, 47, 17), {kShape, {{48.6f, 11}, {61, 14}, {48.6f, 17}}},
                         {kShape, {{5, 5}, {10, 5}, {17, 11}, {17, 17}, {10, 23}, {5, 23}, {8, 17}, {8, 11}}},
                         {kShape, {{30, 6}, {33, 6}, {40, 11}, {40, 17}, {33, 22}, {30, 22}, {32, 17}, {32, 11}}}}};
        case 21: return {54, Torpedo()};
        case 22: return {66, and_more(Torpedo(), {Ring(46, 14, 14, 1.1f, 38), Ring(46, 14, 18, 1.1f, 38)})};
        case 4:  // mines
        case 5:
        case 6:
        case 7: return {28, and_more(Rays({14, 14}, 6, 13, 1.6f, 8), {Disc(14, 14, 8.5f, 8.5f)})};
        case 20:  // a charge to drop
            return {32, {Box(3, 6, 29, 22), Box(9, 6, 10.8f, 22, true), Box(21.2f, 6, 23, 22, true), Box(1, 4.5f, 4, 23.5f), Box(28, 4.5f, 31, 23.5f)}};
        case 19:  // grenade
            return {26, {Disc(12, 17.5f, 8.5f, 9.5f), Box(8.5f, 3, 15.5f, 8.5f), Box(2, 13.5f, 22, 14.8f, true), Box(2, 19.5f, 22, 20.8f, true),
                         Box(8.2f, 9, 9.5f, 28, true), Box(14.5f, 9, 15.8f, 28, true),
                         {kShape, {{15.5f, 3}, {19, 3}, {24.5f, 9}, {24.5f, 16}, {22.3f, 16}, {22.3f, 10}, {18, 5.5f}, {15.5f, 5.5f}}}}};
        case 23:  // handgun
            return {34, {Box(3, 5, 32, 11), Box(5, 11, 27, 13.5f), {kShape, {{5, 13}, {13.5f, 13}, {10.5f, 26}, {2.5f, 26}}},
                         {kShape, {{13, 13}, {21.5f, 13}, {21.5f, 18}, {19.5f, 20}, {12, 20}, {12.4f, 18.2f}, {18.6f, 18.2f}, {19.6f, 17}, {19.6f, 13.5f}, {13, 13.5f}}}}};
        case 26:  // sniper rifle
            return {66, {Box(33, 12, 64, 14), Box(60, 11, 65, 15), Box(15, 11, 34, 16), {kShape, {{1, 12}, {16, 11.5f}, {16, 15.5f}, {9, 17}, {7, 20.5f}, {1, 20.5f}}},
                         Box(15, 5, 31, 8), Box(12.5f, 4.2f, 16, 8.8f), Box(30, 4.2f, 34, 8.8f), Box(19, 8, 21, 11), Box(26, 8, 28, 11),
                         {kShape, {{16, 16}, {20, 16}, {18.5f, 23}, {14, 23}}}, Box(24, 16, 29, 20.5f)}};
        case 10:  // oil
            return {22, {Disc(11, 18.5f, 8, 8), {kShape, {{11, 2}, {18.2f, 15}, {3.8f, 15}}}}};
        case 11:  // smoke
            return {40, {Disc(9, 18, 7, 7), Disc(19, 11, 9, 9), Disc(30, 16.5f, 8.5f, 8.5f), Box(9, 16, 30, 25)}};
        case 13:  // laser
            return {60, and_more({Box(2, 9, 16, 19), Box(16, 11.5f, 19, 16.5f), Box(21, 13, 46, 15), Disc(50, 14, 2.6f, 2.6f)}, Rays({50, 14}, 4.5f, 9.5f, 1, 8))};
        case 14:  // pulse
            return {28, {Disc(14, 14, 3.2f, 3.2f), Ring(14, 14, 7.5f, 1.2f), Ring(14, 14, 12, 1.2f)}};
        case 3:  // boost
            return {34, {{kShape, {{3, 4}, {8, 4}, {16, 14}, {8, 24}, {3, 24}, {11, 14}}}, {kShape, {{17, 4}, {22, 4}, {30, 14}, {22, 24}, {17, 24}, {25, 14}}}}};
        default: return kNone;
    }
}

constexpr uint32_t kWeapons = 32;

const Icon& IconOf(uint32_t weapon) {
    static const std::vector<Icon> icons = [] {
        std::vector<Icon> made;
        for (uint32_t i = 0; i < kWeapons; i++) made.push_back(MakeIcon(i));
        return made;
    }();
    return weapon < kWeapons ? icons[weapon] : kNone;
}

}  // namespace

float driving::IconWidth(uint32_t weapon) { return IconOf(weapon).wide; }

float driving::IconAt(uint32_t weapon, float x, float y, float side) {
    constexpr int kSamples = 5;
    int covered = 0;
    for (int i = 0; i < kSamples * kSamples; i++) {
        Point at{x + side * ((float(i % kSamples) + 0.5f) / kSamples - 0.5f), y + side * ((float(i / kSamples) + 0.5f) / kSamples - 0.5f)};
        bool in = false;
        for (const Part& part : IconOf(weapon).parts) {
            if (In(part, at)) in = !part.cut;
        }
        covered += in;
    }
    return float(covered) / (kSamples * kSamples);
}
