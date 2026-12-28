#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>

#include "common/resources.h"
#include "core/log.h"
#include "game/mission_hands.h"
#include "game/mp9_silencer.h"
#include "game/pc_guns.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kNext = 0x1F6588;  // the level to load
constexpr uint32_t kLevels[] = {0x07000012, 0x0700004A, 0x07000013};  // Phoenix Fire from its second part on
// and those of the missions on foot without the grapple, whose figure the phone is (phone_gadget.h)
constexpr uint32_t kPhoneless[] = {0x07000001, 0x07000002, 0x07000003, 0x07000004, 0x07000007, 0x07000008, 0x07000015};
// and all without the MP5K's change of its silencer, which is the Ruger MP9's too (mp9_silencer.h), Skyrail among them
constexpr uint32_t kNoChange[] = {0x07000001, 0x07000002, 0x07000003, 0x07000007, 0x07000009, 0x0700000A, 0x0700000B, 0x0700000C,
                                  0x0700000D, 0x07000011, 0x07000012, 0x07000013, 0x0700001B, 0x07000048, 0x0700004A};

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

const File& Phone() {
    static const File file = [] {
        File f;
        if (!Read(f, L"phone_hands.bin")) f = {};
        LOGR("phone: its parts for the levels without them %s", f.parts.empty() ? "are not here" : "read");
        return f;
    }();
    return file;
}

const File& Silencer() {
    static const File file = [] {
        File f;
        if (!Read(f, L"silencer_hands.bin")) f = {};
        LOGR("mp9: its silencer's change for the levels without it %s", f.parts.empty() ? "is not here" : "read");
        return f;
    }();
    return file;
}

// a level's further parts, by AddLevelParts
uint32_t g_level = 0;
File g_parts;

std::vector<const Part*> PartsFor(uint32_t level) {
    std::vector<const Part*> all;
    auto add = [&](const std::vector<Part>& parts) {
        for (const Part& part : parts) all.push_back(&part);
    };
    auto among = [&](const auto& levels) { return std::ranges::find(levels, level) != std::end(levels); };
    if (level && level == g_level) add(g_parts.parts);
    else if (among(kPhoneless)) add(Phone().parts);
    else if (among(kLevels) && game::FamasHere()) add(Hands().parts);
    if (among(kNoChange) && game::Mp9Here()) add(Silencer().parts);
    return all;
}

// a file's part with textures: its header, with the part's own id, then the count of its textures; its parts follow, each
// with a tag: its size, with the tag, and its kind
constexpr uint32_t kHeader = 0x0E000014, kHeaderWithin = 0x40, kTextureKind = 0x18;
constexpr uint32_t kTextureMagic = 0x0654584B;  // "KXT" 6
constexpr uint16_t kReference = 0x4454;         // "TD", after the number of the texture meant, counted from the file's first

template <class F>
void EachTexture(uint32_t data, const Entry& entry, F&& each) {
    uint32_t id = uint32_t(std::strtoul(entry.id, nullptr, 16)), at = data, end = data + entry.size;
    while (at + 8 <= std::min(end, data + kHeaderWithin) && (R32(at) != kHeader || R32(at + 4) != id)) at += 4;
    if (at + 8 > std::min(end, data + kHeaderWithin)) return;
    for (uint32_t size; at + 4 <= end && (size = R32(at) & 0xFFFFFF) >= 4 && size <= end - at; at += size)
        if (R32(at) >> 24 == kTextureKind) each(at + 4);
}

bool Refers(uint32_t texture) { return G<uint16_t>(texture + 2) == kReference; }

// a texture's sizes and name, the same in it and in what refers to it
std::string Kin(uint32_t texture) {
    constexpr uint32_t kSizes = 8, kSizesSize = 12, kName = 0x34, kNameSize = 0x20, kPadding = 64;
    if (!Refers(texture))
        for (uint32_t i = 0; i < kPadding && R32(texture) != kTextureMagic; i += 4) texture += 4;
    const char* name = &G<char>(texture + kName);
    return std::string(&G<char>(texture + kSizes), kSizesSize) + std::string(name, strnlen(name, kNameSize));
}

uint32_t ListSize(size_t entries) { return uint32_t(entries * sizeof(Entry) + kAlign - 1) / kAlign * kAlign; }

}  // namespace

uint32_t game::FamasHandsGrowth() {
    const std::vector<const Part*> parts = PartsFor(R32(kNext));
    uint32_t size = ListSize(parts.size()) + kAlign;
    for (const Part* part : parts) size += part->entry.size;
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
    for (const Part* added : PartsFor(R32(kNext))) {
        const Part& part = *added;
        if (std::ranges::any_of(rows, [&](const Row& r) { return !std::memcmp(r.entry.id, part.entry.id, sizeof r.entry.id); }))
            continue;
        auto last = std::find_if(rows.rbegin(), rows.rend(), [&](const Row& r) { return r.entry.type == part.entry.type; });
        if (last == rows.rend()) {
            LOGR("mission hands: the level has no place for the parts added");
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
    // Parts put in before a level's own move the numbers of its textures up, and what refers to them must follow. Ours refer
    // to textures of the level they are from: the same ones here, or our own first.
    std::vector<uint32_t> now;  // the new numbers of the package's own, by the old
    std::vector<std::string> kin;  // of all until now, nothing for what refers
    uint32_t data = package + kEntries + grown;
    for (const Row& row : rows) {
        uint32_t first = uint32_t(kin.size());
        EachTexture(data, row.entry, [&](uint32_t texture) {
            uint32_t number = uint32_t(kin.size());
            if (!row.ours) now.push_back(number);
            bool refers = Refers(texture);
            std::string own = Kin(texture);
            if (refers && row.ours) {
                auto same = std::ranges::find(kin, own);
                G<uint16_t>(texture) = uint16_t(same == kin.end() ? first : same - kin.begin());
            } else if (refers && G<uint16_t>(texture) < now.size()) {
                G<uint16_t>(texture) = uint16_t(now[G<uint16_t>(texture)]);
            }
            kin.push_back(refers ? std::string() : own);
        });
        data += row.entry.size;
    }
    W32(package, grown);
    W32(package + 4, uint32_t(rows.size()));
    LOGR("mission hands: %u parts added to %08X", uint32_t(rows.size()) - count, R32(kNext));
}

std::span<const game::FamasSound> game::SilencerSounds() { return Silencer().sounds; }
std::span<const game::FamasSound> game::LevelPartSounds() { return g_level ? std::span<const FamasSound>(g_parts.sounds) : std::span<const FamasSound>(); }
std::span<const game::FamasSound> game::PhoneSounds() { return Phone().sounds; }
std::span<const game::FamasSound> game::FamasSounds() { return Hands().sounds; }
