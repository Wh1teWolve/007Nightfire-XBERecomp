// Draws Sub Pen's two screen atlases to raw files (u32 width, u32 height, BGRA texels), with their table (screens.txt),
// for the offline sheets of tools/subpen_screens/screens.py. Built by build_dump.cmd.
#define _CRT_SECURE_NO_WARNINGS
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "game/terminal_art.h"
using namespace game::terminal_art;

static void Save(const std::string& n, const Image& im) {
    FILE* f = std::fopen(n.c_str(), "wb");
    if (!f) return;
    std::fwrite(&im.width, 4, 1, f);
    std::fwrite(&im.height, 4, 1, f);
    std::fwrite(im.px.data(), 4, im.px.size(), f);
    std::fclose(f);
}

int main(int argc, char** argv) {
    std::string out = argc > 1 ? argv[1] : ".";
    Scene s;
    s.time = argc > 2 ? std::atof(argv[2]) : 12.3;
    s.hour = 21, s.minute = 7;
    Save(out + "/atlas_blue.raw", Mi6PenAtlas(s));
    Save(out + "/atlas_red.raw", PhoenixPenAtlas(s));
    FILE* f = std::fopen((out + "/screens.txt").c_str(), "w");
    std::fprintf(f, "atlas %u %u\n", kPenAtlas, kPenAtlas);
    for (const PenRegion& r : kPenRegions) std::fprintf(f, "region %s %d %d %d %d\n", r.name, r.x, r.y, r.w, r.h);
    for (const PenScreen& p : kPenScreens) std::fprintf(f, "screen %s %u %s\n", p.model, p.first, kPenRegions[size_t(p.panel)].name);
    std::fclose(f);
}
