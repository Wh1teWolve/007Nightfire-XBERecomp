// Sixteen players in a match instead of ten, and more widgets in the menus than the game looks through. The arrays of its players go to match_slots.h's places, and what
// goes through them goes on to the last. Each change names an instruction by its address, which xbe_recomp writes over
// the line it makes of it; one that is translated into several functions is changed in all.
#include "common/code_patches.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <string_view>
#include <vector>

#include "common/match_slots.h"

namespace code_patches {

namespace {

namespace fs = std::filesystem;
namespace slots = match_slots;

struct Patch {
    uint32_t at;
    std::string from, to;  // in the instruction's line; without from, to goes before the line
    bool after = false;    // or after it
};

std::string Hex(uint32_t value) {
    char text[16];
    std::snprintf(text, sizeof text, "0x%Xu", value);
    return text;
}

// the arrays' old places, anywhere in the code
struct Move {
    uint32_t low, high, by;
};
constexpr Move kMoves[] = {
    {slots::kGameRecords, slots::kGameRecords + slots::kGameSlots * slots::kSize, slots::kRecords - slots::kGameRecords},
    {slots::kGameScores, slots::kGameScores + slots::kGameSlots * slots::kSize, slots::kScores - slots::kGameScores},
    {slots::kGameSetup, slots::kGameSetup + slots::kGameComputers * slots::kSetupSize, slots::kSetup - slots::kGameSetup},
    {slots::kGameRadarList, slots::kGameRadarListEnd, slots::kRadarList - slots::kGameRadarList},
};
constexpr size_t kMoved = 353 + 29;  // instructions that name one; the radar's list's are the 29
// the start of a match clears them with what lies behind them, which goes on
constexpr uint32_t kClears[] = {0x197F4, 0x19800, 0x9CB28, 0x9CB34};

std::vector<Patch> MakePatches() {
    std::vector<Patch> all;
    auto swap = [&](std::initializer_list<uint32_t> places, uint32_t from, uint32_t to) {
        for (uint32_t at : places) all.push_back({at, Hex(from), Hex(to)});
    };
    constexpr uint32_t kMore = (slots::kAll - slots::kGameSlots) * slots::kSize;
    auto ends = [&](const Move& m, std::initializer_list<std::pair<uint32_t, uint32_t>> places) {
        for (auto [at, end] : places) all.push_back({at, Hex(end), Hex(end + m.by + kMore)});
    };

    // the ends of loops over everyone
    ends(kMoves[0], {{0xA1639, 0x260038}});
    ends(kMoves[1], {{0x1DB5D, 0x262930}, {0x1A6D7, 0x262934}, {0x1DBED, 0x262934}, {0x1DEC4, 0x262934},
                     {0x37FCC, 0x262934}, {0x9E6B7, 0x262934}, {0x9E8E1, 0x262934}, {0x3801B, 0x26293E}});
    swap({0x1994B, 0x1A720, 0x6AF83, 0x99EE9, 0x9C8D9, 0x9C98B, 0x9CC19, 0x9CDD5, 0x9CE08, 0x9CEBE, 0x9CFC5, 0x9D48B,
          0x9D160, 0x9D20C, 0x9ECA5, 0xA2B69, 0xA2BD4, 0xB5BCA}, slots::kGameSlots, slots::kAll);
    swap({0x1A8CB, 0x1C222, 0x9FACC, 0x9FF4C}, slots::kGameSlots * slots::kSize, slots::kAll * slots::kSize);
    // and over the computer players, or those the menus set up; the last is the number of rows in their list
    constexpr uint32_t kGameComputers = slots::kGameComputers;
    swap({0xA27AA, 0xA27AF, 0xA2B32, 0xA8850}, kGameComputers, slots::kComputers);
    swap({0x75EE9, 0x8A883}, kGameComputers, slots::kMenuComputers);
    swap({0x4E6C5}, kGameComputers * slots::kSize, slots::kComputers * slots::kSize);
    // one's own page counts them from 1
    for (uint32_t of : {slots::kSetupCharacter, slots::kSetupCharacter - 2})
        all.push_back({of == slots::kSetupCharacter ? 0x8A951u : 0x8A8EAu, Hex(slots::kGameSetup - slots::kSetupSize + of),
                       Hex(slots::kSetup - slots::kSetupSize + of)});
    // who the two are until the player chooses
    auto chosen = [](uint32_t bot, uint32_t character) {
        uint32_t at = slots::kSetup + bot * slots::kSetupSize + slots::kSetupCharacter;
        return "X86_MEM8(" + Hex(at) + ") = " + Hex(character) + ";";
    };
    all.push_back({0x88EEA, "", "{ " + chosen(6, 4) + " " + chosen(7, 5) + " }", true});

    auto clear = [](uint32_t at, uint32_t size, const std::string& from = "") {
        return "for (uint32_t i = 0; i < " + Hex(size) + "; i += 4u) X86_MEM32(" + from + Hex(at) + " + i) = 0;";
    };
    all.push_back({0x197F9, "", clear(slots::kRecords, slots::kAll * slots::kSize), true});
    all.push_back({0x19805, "", clear(slots::kScores, slots::kAll * slots::kSize), true});
    all.push_back({0x9CB2D, "", clear(slots::kScores, slots::kAll * slots::kSize), true});

    // a computer player's brain, longer by what it sees of each of the others
    constexpr uint32_t kGameBrains = 0x1D98E0, kSights = 0x88, kFarther = slots::kSights - kSights;
    swap({0x1B18B}, slots::kGameBrainSize, slots::kBrainSize);
    swap({0x1B191}, kGameBrains, slots::kBrains);
    swap({0x1B1B3}, slots::kGameBrainSize / 4, slots::kBrainSize / 4);
    swap({0x1A4B1, 0x1E077, 0x1E2B9, 0x1AE7F, 0x607C6, 0x6089D, 0x63E58, 0x63FAF, 0x6617C}, kSights, kSights + kFarther);
    swap({0x1A897}, kSights + 4, kSights + 4 + kFarther);
    swap({0x1A73A, 0x1A88D, 0x1A8A3, 0x1DB14, 0x1DB82, 0x1DE3C, 0x1E06E, 0x37DE3, 0x63E4E}, kSights + 0xC, kSights + 0xC + kFarther);
    swap({0x1AE7A}, slots::kGameSlots * 4, slots::kAll * 4);
    swap({0x380ED}, kSights / 16 + 1, (kSights + kFarther) / 16 + 1);
    // the nearest one in sight, gone through without a loop
    all.push_back({0x1DC90, "",
                   "{ float best = X86_MEMF32(0x15D41Cu); for (uint32_t i = 0; i < " + Hex(slots::kAll) + "; i++) { "
                   "uint32_t sight = ctx.esi + " + Hex(slots::kSights) + " + i * 0x10u; uint8_t seen = X86_MEM8(sight + 0xCu); "
                   "float far = X86_MEMF32(sight + 4u); if ((seen & 0xAu) == 2u && far < best) { best = far; "
                   "X86_MEM8(ctx.esp + 0x13u) = (uint8_t)i; } } } goto loc_0001DF4D;"});

    // whom to fight: how good each is, and the best of those left, gone through without a loop
    const std::string aim = Hex(slots::kAims), aim_seen = Hex(slots::kAimsSeen);
    all.push_back({0x37DF6, "ctx.esp + ctx.edi * 4u + 0x4Cu", aim + " + ctx.edi * 4u"});
    all.push_back({0x37FF5, "ctx.esp + ctx.edi * 4u + 0x4Cu", aim + " + ctx.edi * 4u"});
    all.push_back({0x37DFE, "ctx.esp + ctx.edi + 0x7Cu", aim_seen + " + ctx.edi"});
    all.push_back({0x37F55, "ctx.esp + ctx.edi + 0x84u", aim_seen + " + ctx.edi"});
    all.push_back({0x38080, "ctx.esp + ctx.ecx + 0x7Cu", aim_seen + " + ctx.ecx"});
    all.push_back({0x38138, "",
                   "{ X86_MEM32(" + aim + " + ctx.ecx * 4u) = 0x491C4000u; float best = X86_MEMF32(0x15D41Cu); uint32_t who = 0xFFFFFFFFu; "
                   "for (uint32_t i = 0; i < " + Hex(slots::kAll) + "; i++) { float aim = X86_MEMF32(" + aim + " + i * 4u); "
                   "if (aim < best) { best = aim; who = i; } } X86_MEM32(ctx.esp + 0x10u) = who; ctx.eax = who; ctx.ecx = who; } "
                   "if (ctx.eax == 0xFFFFFFFFu) goto loc_00038285; goto loc_0003826D;"});

    // when a computer player may go for a thing again; 0x1C550 is also given the flags and such of the team games, whose
    // records have room for six that nothing reads
    const std::string waits = Hex(slots::kWaits), things = Hex(slots::kThings), size = Hex(slots::kWaitsSize);
    all.push_back({0x1C598, "ctx.ecx + ctx.eax * 4u + 0x3Cu",
                   "ctx.ecx - " + things + " < " + Hex(slots::kThingCount * slots::kThingSize) + " ? " + waits + " + (ctx.ecx - " + things +
                       ") / " + Hex(slots::kThingSize) + " * " + size + " + ctx.eax * 4u : ctx.ecx + (ctx.eax < 6u ? ctx.eax : 5u) * 4u + 0x3Cu"});
    swap({0x1D320, 0x9E855}, slots::kThings + slots::kGameWaits, slots::kWaits);
    swap({0x1D5C8, 0x9E867}, slots::kThingSize, slots::kWaitsSize);
    all.push_back({0x9DEDD, "ctx.esi", waits + " + (ctx.esi - " + Hex(slots::kThings + slots::kGameWaits) + ") / " + Hex(slots::kThingSize) + " * " + size});
    swap({0x9DEDF}, kGameComputers, slots::kComputers);
    all.push_back({0x9DE93, "", clear(slots::kWaits, slots::kWaitsSize, "ctx.esi * " + size + " + "), true});
    all.push_back({0x9CB4A, "", clear(slots::kWaits, slots::kThingCount * slots::kWaitsSize), true});

    // the results page puts everyone in order
    const std::string score = Hex(slots::kRanks), slot = Hex(slots::kRanks + 4);
    for (uint32_t at : {0x8B8E7, 0x8B917}) all.push_back({at, "ctx.esp + ctx.esi + 0x28u", slot + " + ctx.esi"});
    for (uint32_t at : {0x8B8F8, 0x8B928}) all.push_back({at, "ctx.esp + ctx.esi + 0x20u", score + " + ctx.esi"});
    all.push_back({0x8B93D, "ctx.esp + 0x28u", Hex(slots::kRanks + 8)});
    all.push_back({0x8B97B, "ctx.esp + ctx.esi * 8u + 0x20u", score + " + ctx.esi * 8u"});
    all.push_back({0x8B97F, "ctx.esp + ctx.esi * 8u + 0x18u", Hex(slots::kRanks - 8) + " + ctx.esi * 8u"});
    all.push_back({0x8BA74, "ctx.esp + ctx.esi * 8u + 0x6Cu", slot + " + ctx.esi * 8u"});
    all.push_back({0x8BBC9, "ctx.esp + ctx.esi * 8u + 0x48u", slot + " + ctx.esi * 8u"});
    all.push_back({0x8BD58, "ctx.esp + 0x14u", score});
    all.push_back({0x8BD5C, "ctx.esp + 0x1Cu", Hex(slots::kRanks + 8)});
    all.push_back({0x8BD7E, "ctx.esp + 0x18u", slot});

    // one of a team to follow, from a list of them
    const std::string mates = Hex(slots::kMates);
    all.push_back({0x9C9F7, "ctx.esp + ctx.edx * 4u + 0x10u", mates + " + ctx.edx * 4u"});
    all.push_back({0x9CA1A, "ctx.esp + ctx.eax * 4u + 0x14u", mates + " + ctx.eax * 4u"});
    // where to appear when someone is near each of the places: the one farthest from all of them
    all.push_back({0x9D572, "",
                   "if (!X86_MEM32(ctx.esp + 0x14u)) { float best = -1; for (uint32_t i = X86_MEM32(ctx.esp + 0x2Cu); "
                   "i < X86_MEM32(ctx.esp + 0x28u); i++) { uint32_t place = 0x261D58u + i * 0x1Cu; if (!X86_MEM16(place + 0x18u)) continue; "
                   "float nearest = 1e9f; for (uint32_t s = 0; s < " + Hex(slots::kAll) + "; s++) { "
                   "uint32_t who = X86_MEM32(" + Hex(slots::kObjects) + " + s * " + Hex(slots::kSize) + "); "
                   "if (!who || who == X86_MEM32(ctx.esp + 0x138u)) continue; float far = 0; for (uint32_t a = 0; a < 12u; a += 4u) { "
                   "float d = X86_MEMF32(who + 0x24u + a) - X86_MEMF32(place + a); far += d * d; } if (far < nearest) nearest = far; } "
                   "if (nearest > best) { best = nearest; ctx.ebx = i; } } ctx.eax = ctx.ebx; goto loc_0009D59C; }"});

    // a message to a menu's widget gives up after 1000 of them on all the pages shown so far, which our own pages go past:
    // the pages shown after that stayed without their pictures, or the game crashed for want of a widget
    swap({0x72862, 0x72884, 0x72931, 0x7299A, 0x72A21}, 0x3E8, 0x100000);

    // the radar: everyone on it, not the first ten (its list is moved, above), and no more dots than the half of the
    // items that is the radar's
    swap({0x9DAB6}, slots::kGameSlots, slots::kAll);
    all.push_back({0xB55A6, "", "if ((uint16_t)ctx.esi >= X86_MEM16(ctx.ecx + 0x16u) / 2u) goto loc_000B57A2;"});

    // a computer player's nearest route point (0x48390) tries every point nearby, nearest first, and walks a line to each
    // across the level's boundary lines (0x441D0). Where none can be reached it tried them all, over and over: on the
    // PC's Fort Knox, with its many points, the game ran at half speed for seconds at a time. Past sixteen it stops, as
    // when all of them fail.
    all.push_back({0x484D9, "", "static uint32_t nearest_tries; nearest_tries = 0;"});
    all.push_back({0x484E0, "", "if (++nearest_tries > 16u) goto loc_000485FA;"});

    // names over the players' heads: no more than the panel has lines for
    all.push_back({0xB59D4, "",
                   "if ((uint16_t)ctx.esi >= X86_MEM16(X86_MEM32(X86_MEM32(ctx.esp + 0x50u)) + 0x16u)) goto loc_000B5AA4;"});

    // a text's dark copies round it (0x6A340 lays it out again with flag 8 and the shadow's colour) leave out its
    // buttons' and keys' pictures, as it does when it only measures (flag 1): a picture keeps its own colours, so the
    // copies were the picture again, faded, a stroke round it
    all.push_back({0x69DFD, "(uint32_t)(0x1u)", "(uint32_t)(0x9u)"});
    return all;
}

// the address of a line that names an instruction, 0 for another
uint32_t AddressOf(std::string_view line) {
    size_t start = line.find_first_not_of(" \t");
    if (start == line.npos || line.substr(start, 3) != "// " || line.size() < start + 12 || line[start + 11] != ' ') return 0;
    uint32_t at = 0;
    for (char c : line.substr(start + 3, 8)) {
        uint32_t digit = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 16;
        if (digit > 15) return 0;
        at = at * 16 + digit;
    }
    return at;
}

bool MoveArrays(std::string& line) {
    bool moved = false;
    for (size_t at = line.find("0x"); at != line.npos; at = line.find("0x", at + 2)) {
        size_t end = line.find_first_not_of("0123456789ABCDEF", at + 2);
        if (end == line.npos || line[end] != 'u' || end - at != 8) continue;
        uint32_t value = uint32_t(std::stoul(line.substr(at + 2, end - at - 2), nullptr, 16));
        for (const Move& m : kMoves) {
            if (value < m.low || value >= m.high) continue;
            line.replace(at, end + 1 - at, Hex(value + m.by));
            moved = true;
            break;
        }
    }
    return moved;
}

class Patcher {
public:
    Patcher() {
        for (Patch& p : MakePatches()) patches_.emplace(p.at, std::move(p));
    }

    bool Change(std::string& text) {
        std::string out;
        out.reserve(text.size() + text.size() / 16);
        uint32_t at = 0;  // of the instruction the next line is
        for (size_t from = 0; from < text.size();) {
            size_t end = text.find('\n', from);
            end = end == text.npos ? text.size() : end + 1;
            std::string_view line(text.data() + from, end - from);
            from = end;
            if (at && !ChangeLine(at, line, out)) return false;
            if (!at) out += line;
            at = AddressOf(line);
        }
        text = std::move(out);
        return true;
    }

    std::string Missing() const {
        if (!why_.empty()) return why_;
        for (const auto& [at, p] : patches_)
            if (!done_.count(at)) return "no instruction at " + Hex(at);
        if (moved_.size() != kMoved) return std::to_string(moved_.size()) + " instructions name the players' arrays";
        return {};
    }

private:
    bool ChangeLine(uint32_t at, std::string_view line, std::string& out) {
        std::string text(line);
        for (auto [p, last] = patches_.equal_range(at); p != last; ++p) {
            const Patch& patch = p->second;
            if (patch.from.empty()) {
                text = patch.after ? text + "\t" + patch.to + "\n" : "\t" + patch.to + "\n" + text;
            } else {
                size_t place = text.find(patch.from);
                if (place == text.npos) {
                    why_ = "another instruction at " + Hex(at);
                    return false;
                }
                text.replace(place, patch.from.size(), patch.to);
            }
            done_.insert(at);
        }
        bool clears = std::find(std::begin(kClears), std::end(kClears), at) != std::end(kClears);
        if (!clears && MoveArrays(text)) moved_.insert(at);
        out += text;
        return true;
    }

    std::multimap<uint32_t, Patch> patches_;
    std::set<uint32_t> done_, moved_;
    std::string why_;
};

bool Read(const fs::path& path, std::string& text) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    text.assign(std::istreambuf_iterator<char>(f), {});
    return !f.bad();
}

}  // namespace

bool Has(const std::string& xbe) { return xbe == "default.xbe"; }

bool Apply(const std::string& xbe, const fs::path& from, const fs::path& to, std::string& why) {
    if (!Has(xbe)) return true;
    Patcher patcher;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(from, ec)) {
        std::string name = entry.path().filename().string(), text, there;
        bool code = name.starts_with("x86_recomp.") && name.ends_with(".cpp");
        bool made = code || name.ends_with(".cpp") || name.ends_with(".h") || name.ends_with(".def");
        if (!made || (!code && from == to)) continue;
        if (!Read(entry.path(), text)) {
            why = "could not read " + name;
            return false;
        }
        if (code && !patcher.Change(text)) break;
        // one that is the same keeps its time, and what was compiled of it
        if (Read(to / name, there) && there == text) continue;
        std::ofstream f(to / name, std::ios::binary);
        f.write(text.data(), std::streamsize(text.size()));
        if (!f.flush()) {
            why = "could not write " + name;
            return false;
        }
    }
    if (ec) why = "could not read " + from.string();
    else why = patcher.Missing();
    return why.empty();
}

}  // namespace code_patches
