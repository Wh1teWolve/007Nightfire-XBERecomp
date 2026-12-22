#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>

#include "common/resources.h"
#include "core/log.h"
#include "game/mission_hands.h"
#include "game/pc_guns.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kNext = 0x1F6588;  // the level to load
constexpr uint32_t kLevels[] = {0x07000012, 0x0700004A, 0x07000013};  // Phoenix Fire from its second part on

// a package: the size of its list, the entry count; at 0x20 the list, filled up to 32 bytes, then every entry's data
constexpr uint32_t kEntries = 0x20, kAlign = 32;
#pragma pack(push, 1)
struct Entry {
    uint32_t size;
    uint8_t type;
    char id[9];
};
#pragma pack(pop)
static_assert(sizeof(Entry) == 14);

struct Part {
    Entry entry;
    std::vector<uint8_t> data;
};
struct File {
    std::vector<Part> parts;
    std::vector<game::FamasSound> sounds;
};

// "NFH1"; the parts' count, their entries, then their data; the sounds' count and each: id, rate, size, data
bool Read(File& file, const std::wstring& name) {
    std::ifstream in(game::Resource("xray") / name, std::ios::binary);
    std::vector<uint8_t> b((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    size_t p = 0;
    auto take = [&](void* to, size_t n) {
        if (n > b.size() - p) return false;
        std::memcpy(to, b.data() + p, n);
        p += n;
        return true;
    };
    auto bytes = [&](std::vector<uint8_t>& to, size_t n) {
        if (n > b.size() - p) return false;
        to.assign(b.begin() + ptrdiff_t(p), b.begin() + ptrdiff_t(p + n));
        p += n;
        return true;
    };
    uint32_t magic = 0, count = 0;
    if (!take(&magic, 4) || magic != 0x3148464E || !take(&count, 4) || count > b.size() / sizeof(Entry)) return false;
    file.parts.resize(count);
    for (Part& part : file.parts)
        if (!take(&part.entry, sizeof(Entry))) return false;
    for (Part& part : file.parts)
        if (part.entry.size % kAlign || !bytes(part.data, part.entry.size)) return false;
    if (!take(&count, 4) || count > b.size() / 12) return false;
    file.sounds.resize(count);
    for (game::FamasSound& sound : file.sounds) {
        uint32_t size = 0;
        if (!take(&sound.id, 4) || !take(&sound.rate, 4) || !take(&size, 4) || !bytes(sound.data, size)) return false;
    }
    return true;
}

const File& Hands() {
    static const File file = [] {
        File f;
        if (!Read(f, L"famas_hands.bin")) f = {};
        LOGR("pc guns: the FAMAS's hands for the missions %s", f.parts.empty() ? "are not here" : "read");
        return f;
    }();
    return file;
}

// a level's further parts, by AddLevelParts
uint32_t g_level = 0;
File g_parts;

const std::vector<Part>& PartsFor(uint32_t level) {
    static const std::vector<Part> none;
    if (level && level == g_level) return g_parts.parts;
    return std::ranges::find(kLevels, level) != std::end(kLevels) && game::FamasHere() ? Hands().parts : none;
}

uint32_t ListSize(size_t entries) { return uint32_t(entries * sizeof(Entry) + kAlign - 1) / kAlign * kAlign; }

}  // namespace

uint32_t game::FamasHandsGrowth() {
    const std::vector<Part>& parts = PartsFor(R32(kNext));
    uint32_t size = ListSize(parts.size()) + kAlign;
    for (const Part& part : parts) size += part.entry.size;
    return parts.empty() ? 0 : size;
}

void game::AddLevelParts(const wchar_t* file, uint32_t level) {
    g_level = 0;
    if (level && Read(g_parts = {}, file)) g_level = level;
}

void game::AddFamasHands(uint32_t package) {
    uint32_t count = package ? R32(package + 4) : 0, list = package ? R32(package) : 0;
    if (!count || list != ListSize(count)) return;
    const Entry* own = &G<Entry>(package + kEntries);
    // the parts' order: an own one's number, or ours, which go after the last of their type
    struct Row {
        Entry entry;
        uint32_t from;  // its data now, in the package
        const Part* ours;
    };
    std::vector<Row> rows;
    uint32_t at = package + kEntries + list;
    for (uint32_t i = 0; i < count; at += own[i++].size) rows.push_back({own[i], at, nullptr});
    for (const Part& part : PartsFor(R32(kNext))) {
        if (std::ranges::any_of(rows, [&](const Row& r) { return !std::memcmp(r.entry.id, part.entry.id, sizeof r.entry.id); }))
            continue;
        auto last = std::find_if(rows.rbegin(), rows.rend(), [&](const Row& r) { return r.entry.type == part.entry.type; });
        if (last == rows.rend()) {
            LOGR("pc guns: the level has no place for the parts added");
            return;
        }
        rows.insert(last.base(), {part.entry, 0, &part});
    }
    uint32_t grown = ListSize(rows.size()), end = package + kEntries + grown;
    for (const Row& row : rows) end += row.entry.size;
    // from the last on, as each moves up
    for (auto row = rows.rbegin(); row != rows.rend(); ++row) {
        end -= row->entry.size;
        if (row->ours) std::memcpy(&G<uint8_t>(end), row->ours->data.data(), row->entry.size);
        else std::memmove(&G<uint8_t>(end), &G<uint8_t>(row->from), row->entry.size);
    }
    std::memset(&G<uint8_t>(package + kEntries), 0, grown);
    for (size_t i = 0; i < rows.size(); i++) G<Entry>(package + kEntries + uint32_t(i * sizeof(Entry))) = rows[i].entry;
    W32(package, grown);
    W32(package + 4, uint32_t(rows.size()));
    LOGR("pc guns: %u parts added to %08X", uint32_t(rows.size()) - count, R32(kNext));
}

std::span<const game::FamasSound> game::FamasSounds() { return Hands().sounds; }
