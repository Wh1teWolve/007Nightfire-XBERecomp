// The multiplayer levels load characters of their own ("Mp_bond_combat" and so on), cut down from the missions' to
// about half their vertices so that a level can hold all of them. Where a mission has the same character in the same
// clothes, its mesh is drawn instead: read from that mission's file in the game's archives when the multiplayer one is
// registered, and made into a record of the engine's own, with its textures, the first time the character is drawn.
// Hits, shadows and stains keep the multiplayer mesh: the two share their bones and their pose at rest, to a centimetre.
//
// A level's file is a list of items (size, kind, name of 8 characters, from 0x20) whose data follows the list. A
// character's item holds its textures in turn, each a "KXT" record or a "TD" one that names a texture loaded before it,
// then its mesh ("KXE"), whose groups give their textures by their place in that turn. The mesh's bones are the
// skeleton's, in palettes of 0x36 bytes; a vertex names two places in its palette and the first's weight. A mission's
// head has bones for the face that a multiplayer skeleton may not move: those go to the multiplayer mesh's bone nearest
// to where they are.
//
// A player's own arms in first person are one mesh a skin's in multiplayer, whoever they play: where the mission has
// the arms of the character's clothes, with the watch, those are drawn for the player who plays it. The watch's bone
// goes to the nearest of the arms' own, as the face's do.
//
// Some textures are in one level smaller than another level has the same picture (the same name, and the pictures
// compared one by one): each is drawn with the larger, read from the other level's file once the level's are loaded.
#include "game/mission_bodies.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "common/match_slots.h"
#include "common/save_keep.h"
#include "core/log.h"
#include "game/archive.h"
#include "game/pc_guns.h"
#include "gpu/texture.h"
#include "kernel/memory.h"
#include "kernel/snapshot.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kMeshes = 0x2A0E68;       // the loaded meshes' records
constexpr uint32_t kTextures = 0x2ABE80;     // the loaded textures' records
constexpr uint32_t kTextureCount = 0x19480C;
constexpr uint32_t kTableSize = 0x800;
constexpr uint32_t kD3DTextures = 0x2CC400;  // the engine's textures by number, 0x24 apart; its data's address at +4
constexpr uint32_t kMakeTexture = 0xE4400;   // (width, height, format, levels, pixels, flags), a number or 0
constexpr uint32_t kFreeTexture = 0xE4F00;   // (number)
constexpr uint32_t kMakeVertexBuffer = 0xE4680;  // (count, data, skinned, 0)
constexpr uint32_t kMakeIndexBuffer = 0xE4890;   // (count, data)
constexpr uint32_t kVertexBuffers = 0x2DECEC;    // 0x24 apart, its data's address at +4
constexpr uint32_t kBoneConstants = 0x1B5208;   // a palette place's vertex shader constant, less 0x60
constexpr uint32_t kConstantBase = 0x60;
constexpr uint32_t kPalettePlaces = 0x35;

// a texture's record: its size a frame, width, height, kind, levels, flags, type, frames, frame rate, name, numbers
constexpr uint32_t kTextureMagic = 0x0654584B;  // "KXT" 6
constexpr uint32_t kSharedMagic = 0x4454;       // "TD" in the high half, the slot before the texture's in the low
constexpr uint32_t kSharedHead = 0x1800005C;    // the item's word before a "TD" record
constexpr uint32_t kFrameSize = 0x08, kWidth = 0x0C, kHeight = 0x10, kKind = 0x14, kLevels = 0x18, kFlags = 0x1C;
constexpr uint32_t kType = 0x20, kFrames = 0x24, kRate = 0x28, kName = 0x34, kNameSize = 0x20, kNumbers = 0x54;
constexpr uint32_t kMostFrames = 64;

// a mesh's record: 0x60 bytes of head, the vertices, the indices, the groups, the palettes, the face's shapes
constexpr uint32_t kMeshMagic = 0x0645584B;  // "KXE" 6
constexpr uint32_t kVertexCount = 0x08, kIndexCount = 0x0C, kGroupCount = 0x10, kPaletteCount = 0x1C;
constexpr uint32_t kShapeCount = 0x24, kShapeVertices = 0x28, kMeshName = 0x2C;
constexpr uint32_t kVertexBuffer = 0x4C, kIndexBuffer = 0x50, kGroupsAt = 0x54, kPalettesAt = 0x58, kShapesAt = 0x5C;
constexpr uint32_t kHead = 0x60, kVertexSize = 32, kGroupSize = 12, kPaletteSize = 0x36, kNoBone = 0xFF;
constexpr uint32_t kNoSlot = 0xFFFF;

// a level's file
constexpr uint32_t kList = 0x20, kEntrySize = 14, kEntryName = 5, kItemNameSize = 8;
constexpr uint32_t kChunk = 0x100000;  // a file's chunks unpack to a MB each

// a texture of the mission's drawn as a piece of another, of a level file's item: a DXT1 texture, cut by its 4x4 blocks
struct Patch {
    const char* texture = nullptr;  // the mission's
    const char* file = nullptr;
    const char* item = nullptr;
    const char* from = nullptr;  // the texture cut, and where
    uint32_t x = 0, y = 0, width = 0, height = 0;
};

// a multiplayer character and the mission's mesh of it
struct Character {
    const char* multiplayer;
    uint32_t multiplayer_vertices;
    const char* file;     // the mission's, in the archives
    const char* item;     // the character's in it
    const char* mesh;
    uint32_t vertices;
    const char* donor;    // an item of that file with textures the character shares with others, or none
    std::array<std::pair<const char*, const char*>, 3> instead;  // a texture of the mission's drawn as one of the level's
    int outfit = -1;  // for first-person arms: the multiplayer character whose they are; else any
    const char* donor2 = nullptr;  // a second such item
    Patch patches[3] = {};         // textures drawn as pieces of others
    bool watch = true;             // first-person arms: Bond's watch shown
};
constexpr Character kCharacters[] = {
    {"Mp_bond_combat", 1045, "07000001.bin", "01000092", "generic_head_grunt", 1438, nullptr, {}},
    {"Mp_bond_tux", 1109, "07000005.bin", "010000b3", "bond_generic_head_grunt", 1553, nullptr, {}},
    {"Mp_bond_spacesuit", 1298, "07000016.bin", "010001a2", "bond_generic_head_grunt", 1861, nullptr, {}},
    // the mission's suit is black, the level's the same suit in grey
    {"Mp_drake", 864, "0700000b.bin", "01000158", "polySurface3", 1523, nullptr,
     {{{"drakesuita_jacket", "drakesuitb_jacket"}, {"drakesuita_pants", "drakesuitb_pants"},
       {"drakesuita_sleeve", "drakesuitb_sleeve"}}}},
    {"Mp_drake_suit", 907, "07000007.bin", "010000ec", "polySurface3", 1417, "010000b3", {}},
    {"Mp_rook_scarred", 871, "0700000c.bin", "01000179", "polySurface1", 1598, nullptr, {}},
    {"Mp_kiko_combat", 1166, "07000011.bin", "01000164", "polySurface1", 3000, "01000103", {}},
    {"Mp_domanique", 1011, "0700000b.bin", "0100019a", "polySurface1", 1767, "010000c9", {}},
    {"Mp_ninja", 1068, "07000004.bin", "010000a7", "Ninja", 2079, nullptr, {}},
    {"Mp_black_ops", 1069, "0700000b.bin", "01000132", "generic_head_gruntw", 2210, "01000130", {}},
    // the elite commando, whose face the level has a little changed
    {"polySurface1", 1147, "07000014.bin", "010001b8", "polySurface2", 1746, "010001ff",
     {{{"Badasseliteface", "Badasseliteface2"}}}},
    // first-person arms: combat, tux, Drake's suit (the level's is the tux), the space suit
    {"Bond_hands_malewhite", 1014, "07000005.bin", "010001f8", "polySurface1", 1923, nullptr, {}, 0x00},
    {"Bond_hands_malewhite", 1014, "07000007.bin", "01000074", "polySurface1", 1969, nullptr, {}, 0x0C},
    {"Bond_hands_malewhite", 1014, "07000007.bin", "01000074", "polySurface1", 1969, nullptr, {}, 0x0D},
    {"Bond_hands_malewhite", 1014, "0700001b.bin", "010001e8", "spacesuit_hands1", 1608, nullptr, {}, 0x0E},
    // and the mission characters that are fighters of their own (kSkins), in the clothes nearest theirs: the Phoenix
    // pair in the combat ones with their camouflage, the Yakuza and Agent Under Fire's Bond in the suit's with their own
    // jackets' cloth on its sleeve and cuffs (a dinner jacket's have a white shirt cuff); Bond's watch only on him. Kiko
    // keeps the arms of the character she is made as.
#define PHOENIX(n, hands, count)                                                                                       \
    {hands, count, "0700000c.bin", "010001f8", "polySurface1", 1923, nullptr, {}, n, nullptr,                         \
     {{"combat_sleeve2", "0700000c.bin", "010001b0", "newelite_legs", 0, 200, 128, 32}}, false}
#define SUITED(n, hands, count, file, of, coat, x, y, size, watch)                                                     \
    {hands, count, "07000001.bin", "010001e0", "polySurface1", 1977, nullptr, {}, n, nullptr,                         \
     {{"sleeve", file, of, coat, x, y, size, size}, {"suitcuff1", file, of, coat, x, y, size, size},                \
      {"suitcuff2", file, of, coat, x, y, size, size}},                                                               \
     watch}
#define YAKUZA(n, hands, count, coat, of) SUITED(n, hands, count, "07000001.bin", of, coat, 220, 48, 32, false)
// Zoe in her snowsuit: the combat arms, whose gloves are dark as hers, their sleeves the snow guards' white one
#define SNOWSUIT(hands, count)                                                                                         \
    {hands, count, "07000005.bin", "010001f8", "polySurface1", 1923, nullptr, {}, 0x29, nullptr,                      \
     {{"combat_sleeve2", "07000005.bin", "0100005f", "jacket3", 112, 220, 128, 32}}, false}
#define AOF(hands, count) SUITED(0x27, hands, count, "07000007.bin", "0100010e", "bond_tux_coat", 160, 64, 32, true)
    PHOENIX(0x22, "Bond_hands_malewhite", 1014), PHOENIX(0x22, "Bond_hands_maleblack", 1022),
    PHOENIX(0x23, "Bond_hands_malewhite", 1014), PHOENIX(0x23, "Bond_hands_maleblack", 1022),
    YAKUZA(0x24, "Bond_hands_malewhite", 1014, "trenchcoat", "01000217"),
    YAKUZA(0x24, "Bond_hands_maleblack", 1022, "trenchcoat", "01000217"),
    YAKUZA(0x25, "Bond_hands_malewhite", 1014, "trenchcoat_red", "01000096"),
    YAKUZA(0x25, "Bond_hands_maleblack", 1022, "trenchcoat_red", "01000096"),
    AOF("Bond_hands_malewhite", 1014), AOF("Bond_hands_maleblack", 1022),
    // Drake's spacesuit has the sleeves and gloves of the space arms: his own trousers' picture has a piece of theirs
    {"Bond_hands_malewhite", 1014, "0700001b.bin", "010001e8", "spacesuit_hands1", 1608, nullptr, {}, 0x28},
    {"Bond_hands_maleblack", 1022, "0700001b.bin", "010001e8", "spacesuit_hands1", 1608, nullptr, {}, 0x28},
    SNOWSUIT("Bond_hands_femwhite", 1114), SNOWSUIT("Bond_hands_femblack", 1110),
#undef PHOENIX
#undef SUITED
#undef YAKUZA
#undef AOF
#undef SNOWSUIT
};

// Mission characters that are fighters of their own in a match (pc_fighters.cpp), by their skin's number there: each
// drawn in place of the multiplayer character the fighter is made as, for that fighter alone. Their skeletons are its.
constexpr Character kSkins[] = {
    // the Phoenix elite in a red beret, and the Phoenix soldier in a helmet: as the Phoenix soldier
    {"Mp_phoenix_soldier", 899, "0700000c.bin", "010001c7", "polySurface1", 1590, "010001b0", {}, -1, "0100012c"},
    {"Mp_phoenix_soldier", 899, "0700000c.bin", "010001b0", "polySurface1", 1720, "0100012c", {}},
    // the Yakuza in a black trench coat, and in a red one: as the Yakuza in a suit
    {"Mp_yakuza_suit", 1134, "07000001.bin", "0100007a", "polySurface1", 1688, "01000217", {}},
    {"Mp_yakuza_suit", 1134, "07000001.bin", "01000096", "polySurface1", 1721, "01000217", {}},
    // Kiko in her grey suit: as Kiko in combat
    {"Mp_kiko_combat", 1166, "07000001.bin", "010000c9", "polySurface1", 2042, nullptr, {}},
    // the older guest in a dinner jacket at the castle, Agent Under Fire's Bond: as Bond in his
    {"Mp_bond_tux", 1109, "07000007.bin", "0100010e", "generic_head_grunt", 1259, "01000114", {}},
    // Drake in his spacesuit, his face behind the glass: as Drake in his suit
    {"Mp_drake", 864, "0700001b.bin", "010001c2", "polySurface1", 1845, nullptr, {}},
};

// --- the files ----------------------------------------------------------------------------------------------------

struct Item {
    uint32_t at = 0, size = 0;
};

struct File {
    bool read = false;
    game::ArchiveFile archive;
    std::map<std::string, Item> items;
};

// read from the game's files once a session: not part of a saved state
std::map<std::string, File> g_files;
std::map<std::string, std::vector<uint8_t>> g_items;  // by file and item

// so many bytes from the start of a file's unpacked data, empty if they can't be read
std::vector<uint8_t> ReadRange(X86Context& ctx, const game::ArchiveFile& archive, uint32_t at, uint32_t size) {
    std::vector<uint8_t> out(size);
    uint32_t first = at / kChunk, last = (at + size - 1) / kChunk, chunk = 0, got = 0;
    game::UnpackChunks(
        ctx, archive,
        [&](uint32_t i) {
            chunk = i;
            return i >= first && i <= last;
        },
        [&](uint32_t data, uint32_t unpacked) {
            uint32_t from = std::max(at, chunk * kChunk), to = std::min(at + size, chunk * kChunk + unpacked);
            if (from < to) {
                std::memcpy(out.data() + (from - at), &G<uint8_t>(data + (from - chunk * kChunk)), to - from);
                got += to - from;
            }
            return chunk == last;
        });
    if (got != size) out.clear();
    return out;
}

File& FileNamed(X86Context& ctx, const char* name) {
    File& f = g_files[name];
    if (f.read) return f;
    f.read = true;
    if (!game::FindInArchives(name, f.archive)) {
        LOGW("mission bodies: %s is not in the game's files", name);
        return f;
    }
    std::vector<uint8_t> head = ReadRange(ctx, f.archive, 0, 8);
    if (head.empty()) return f;
    uint32_t list, count;
    std::memcpy(&list, head.data(), 4);
    std::memcpy(&count, head.data() + 4, 4);
    if (!count || list != (count * kEntrySize + 31) / 32 * 32) return f;
    std::vector<uint8_t> entries = ReadRange(ctx, f.archive, kList, count * kEntrySize);
    uint32_t at = kList + list;
    for (uint32_t i = 0; i < count && !entries.empty(); i++) {
        const uint8_t* e = entries.data() + i * kEntrySize;
        uint32_t size;
        std::memcpy(&size, e, 4);
        f.items[std::string(reinterpret_cast<const char*>(e + kEntryName), kItemNameSize)] = {at, size};
        at += size;
    }
    return f;
}

const std::vector<uint8_t>& ItemBytes(X86Context& ctx, const char* file, const char* item) {
    std::string key = std::string(file) + "/" + item;
    if (auto found = g_items.find(key); found != g_items.end()) return found->second;
    std::vector<uint8_t>& out = g_items[key];
    File& f = FileNamed(ctx, file);
    if (auto i = f.items.find(item); i != f.items.end()) out = ReadRange(ctx, f.archive, i->second.at, i->second.size);
    if (out.empty()) LOGW("mission bodies: item %s of %s could not be read", item, file);
    return out;
}

uint32_t Word(const std::vector<uint8_t>& b, size_t at) {
    uint32_t v = 0;
    if (at + 4 <= b.size()) std::memcpy(&v, b.data() + at, 4);
    return v;
}

std::string_view NameAt(const std::vector<uint8_t>& b, size_t at, size_t size) {
    if (at + size > b.size()) return {};
    const char* s = reinterpret_cast<const char*>(b.data() + at);
    return {s, strnlen(s, size)};
}

bool PowerOfTwo(uint32_t v) { return v && v <= 4096 && !(v & (v - 1)); }

// a texture record's whole size, 0 if it isn't one
uint32_t TextureSize(const std::vector<uint8_t>& b, size_t at) {
    if (Word(b, at) != kTextureMagic || !PowerOfTwo(Word(b, at + kWidth)) || !PowerOfTwo(Word(b, at + kHeight)))
        return 0;
    uint32_t frames = std::max<uint32_t>(Word(b, at + kFrames), 1), frame = Word(b, at + kFrameSize);
    if (frames > kMostFrames || !frame || frame > 0x1000000) return 0;
    uint32_t size = kNumbers + frames * 4 + frames * frame;
    return at + size <= b.size() ? size : 0;
}

// what an item's mesh draws with, in turn: a texture record's place in the item, or the name of one it shares
struct Use {
    size_t record = 0;
    std::string shared;
};

// the item's mesh of that name and size, and the textures before it
size_t FindMesh(const std::vector<uint8_t>& b, const Character& c, std::vector<Use>& uses) {
    for (size_t at = 0; at + kHead <= b.size(); at += 4) {
        uint32_t w = Word(b, at);
        if (w == kSharedHead && Word(b, at + 4) >> 16 == kSharedMagic) {
            uses.push_back({0, std::string(NameAt(b, at + 4 + kName, kNameSize))});
        } else if (uint32_t size = TextureSize(b, at)) {
            uses.push_back({at, {}});
            at += (size - 4) & ~3u;
        } else if (w == kMeshMagic && NameAt(b, at + kMeshName, 0x20) == c.mesh &&
                   Word(b, at + kVertexCount) == c.vertices) {
            return at;
        }
    }
    return 0;
}

// --- the bodies ---------------------------------------------------------------------------------------------------

// a texture made here, in a slot of the table
struct Made {
    std::string name;
    uint32_t slot = 0, record = 0, data = 0;
    std::array<uint32_t, kMostFrames> numbers{};
    uint32_t frames = 0;
};

struct Body {
    uint32_t mesh = 0, original = 0;
    const Character* who = nullptr;
    uint32_t record = 0;  // 0 until made
    uint32_t vertex_buffer = 0, index_buffer = 0;
    bool tried = false;
    int skin = -1;  // a fighter's skin, drawn for that fighter alone; -1 for anyone who is the character
};

std::vector<Body> g_bodies;
std::vector<Made> g_made;
save::Keep g_keep{g_bodies, g_made};

uint32_t D3DTexture(uint32_t number) { return number && number < kTableSize ? R32(kD3DTextures + number * 0x24) : 0; }

uint32_t FreeSlot() {
    for (uint32_t s = kTableSize - 1; s > R32(kTextureCount) && s > 0; s--)
        if (!R32(kTextures + s * 4)) return s;
    return 0;
}

bool SameName(uint32_t record, std::string_view name) {
    char own[kNameSize + 1] = {};
    std::memcpy(own, &G<char>(record + kName), kNameSize);
    return name == own;
}

// a slot of the level's own textures, or of ours, with that name: of that size if one is given
uint32_t SlotNamed(std::string_view name, uint32_t width = 0, uint32_t height = 0) {
    for (const Made& m : g_made)
        if (m.name == name) return m.slot;
    uint32_t count = std::min(R32(kTextureCount), kTableSize);
    for (uint32_t s = 1; s < count; s++) {
        uint32_t r = R32(kTextures + s * 4);
        if (!r || !R32(r + kNumbers) || !SameName(r, name)) continue;
        uint32_t magic = R32(r);
        if (width && magic == kTextureMagic && (R32(r + kWidth) != width || R32(r + kHeight) != height)) continue;
        return s;
    }
    return 0;
}

void FreeMade(X86Context& ctx, const Made& m) {
    for (uint32_t k = 0; k < m.frames; k++)
        if (m.numbers[k]) kernel::CallGuest(ctx, kFreeTexture, {m.numbers[k]});
    if (m.slot && R32(kTextures + m.slot * 4) == m.record) W32(kTextures + m.slot * 4, 0);
    mem::FreeSystem(m.record);
    mem::FreeSystem(m.data);
}

// a record's texture made as 0xDDF90 makes the level's, in m; false if it can't be
bool MakeFrames(X86Context& ctx, const std::vector<uint8_t>& b, size_t at, Made& m) {
    const std::string& name = m.name;
    uint32_t width = Word(b, at + kWidth), height = Word(b, at + kHeight);
    uint32_t frames = std::max<uint32_t>(Word(b, at + kFrames), 1), frame = Word(b, at + kFrameSize);
    m.record = mem::AllocSystem(kNumbers + kMostFrames * 4);
    m.data = m.record ? mem::AllocSystem(frames * frame, 0x1000) : 0;
    if (!m.data) {
        LOGW("mission bodies: no room for the texture %s", name.c_str());
        if (m.record) mem::FreeSystem(m.record);
        m.record = 0;
        return false;
    }
    std::memset(&G<uint8_t>(m.record), 0, kNumbers + kMostFrames * 4);
    std::memcpy(&G<uint8_t>(m.record), b.data() + at, kNumbers);
    std::memcpy(&G<uint8_t>(m.data), b.data() + at + kNumbers + frames * 4, size_t(frames) * frame);
    uint32_t rate = R32(m.record + kRate);
    W32(m.record + kRate, rate >= 1 && rate < 60 ? 60 / rate : 1);
    if (R32(m.record + kFrames) < 1) W32(m.record + kRate, 1);
    uint32_t type = R32(m.record + kType), kind = R32(m.record + kKind), format;
    if (type == 0)
        format = kind == 4 ? 1 : kind == 8 ? 2 : 0;
    else
        format = type >= 2 && type <= 5 ? type + 2 : 3;
    m.frames = frames;
    for (uint32_t k = 0; k < frames; k++) {
        uint32_t texels = m.data + k * frame;
        uint32_t number = kernel::CallGuest(
            ctx, kMakeTexture, {width, height, format, R32(m.record + kLevels), texels, R32(m.record + kFlags)});
        if (!number) {
            LOGW("mission bodies: the texture %s could not be made", name.c_str());
            FreeMade(ctx, m);
            return false;
        }
        m.numbers[k] = number;
        W32(m.record + kNumbers + k * 4, number);
        W32(D3DTexture(number) + 4, texels);  // the engine keeps 28 bits of the address
        gpu::MarkDirty(D3DTexture(number));
    }
    mem::LeaveOutOfSaves(m.data);
    return true;
}

// the texture of a record in an item, in a slot of its own: its slot, 0 if there is no room
uint32_t MakeTexture(X86Context& ctx, const std::vector<uint8_t>& b, size_t at) {
    std::string name(NameAt(b, at + kName, kNameSize));
    if (uint32_t slot = SlotNamed(name, Word(b, at + kWidth), Word(b, at + kHeight))) return slot;
    uint32_t slot = FreeSlot();
    Made m{name, slot};
    if (!slot) {
        LOGW("mission bodies: no slot for the texture %s", name.c_str());
        return 0;
    }
    if (!MakeFrames(ctx, b, at, m)) return 0;
    W32(kTextures + slot * 4, m.record);
    g_made.push_back(m);
    return slot;
}

// a texture of the donor item, by name; 0 if it hasn't one
uint32_t FromDonor(X86Context& ctx, const Character& c, const std::string& name) {
    for (const char* donor : {c.donor, c.donor2}) {
        if (!donor) continue;
        const std::vector<uint8_t>& d = ItemBytes(ctx, c.file, donor);
        for (size_t at = 0; at + kNumbers <= d.size(); at += 4)
            if (TextureSize(d, at) && NameAt(d, at + kName, kNameSize) == name) return MakeTexture(ctx, d, at);
    }
    return 0;
}

// the piece of another texture a patch draws, in a slot of its own: its slot, 0 if it can't be made
uint32_t MakePatch(X86Context& ctx, const Patch& p) {
    std::string name = std::string(p.texture) + "@" + p.item;  // not the mission's own of that name
    for (const Made& m : g_made)
        if (m.name == name) return m.slot;
    const std::vector<uint8_t>& d = ItemBytes(ctx, p.file, p.item);
    size_t at = 0;
    for (size_t a = 0; a + kNumbers <= d.size() && !at; a += 4)
        if (TextureSize(d, a) && NameAt(d, a + kName, kNameSize) == p.from) at = a;
    uint32_t width = Word(d, at + kWidth), height = Word(d, at + kHeight), kind = Word(d, at + kKind);
    constexpr uint32_t kBlock = 8;  // DXT1's 4x4 texels
    if (!at || kind > 1 || Word(d, at + kType) != 1 || p.x % 4 || p.y % 4 || p.x + p.width > width ||
        p.y + p.height > height || !PowerOfTwo(p.width) || !PowerOfTwo(p.height)) {
        LOGW("mission bodies: no piece of %s for %s", p.from, p.texture);
        return 0;
    }
    uint32_t frame = p.width / 4 * (p.height / 4) * kBlock;
    std::vector<uint8_t> r(kNumbers + 4 + frame);
    std::memcpy(r.data(), d.data() + at, kNumbers);
    auto put = [&](uint32_t where, uint32_t v) { std::memcpy(r.data() + where, &v, 4); };
    put(kFrameSize, frame), put(kWidth, p.width), put(kHeight, p.height), put(kLevels, 1), put(kFrames, 1);
    std::memset(r.data() + kName, 0, kNameSize);
    std::memcpy(r.data() + kName, name.data(), std::min<size_t>(name.size(), kNameSize - 1));
    const uint8_t* texels = d.data() + at + kNumbers + std::max<uint32_t>(Word(d, at + kFrames), 1) * 4;
    for (uint32_t row = 0; row < p.height / 4; row++)
        std::memcpy(r.data() + kNumbers + 4 + row * (p.width / 4) * kBlock,
                    texels + ((p.y / 4 + row) * (width / 4) + p.x / 4) * kBlock, p.width / 4 * kBlock);
    Made m{name};
    if (!(m.slot = FreeSlot()) || !MakeFrames(ctx, r, 0, m)) return 0;
    W32(kTextures + m.slot * 4, m.record);
    g_made.push_back(m);
    return m.slot;
}

// the slot each of the mesh's textures has here
bool Slots(X86Context& ctx, const Character& c, const std::vector<uint8_t>& b, const std::vector<Use>& uses,
           std::vector<uint16_t>& slots) {
    for (const Use& u : uses) {
        std::string name = u.shared.empty() ? std::string(NameAt(b, u.record + kName, kNameSize)) : u.shared;
        uint32_t slot = 0;
        for (const auto& [mission, level] : c.instead)
            if (mission && name == mission) slot = SlotNamed(level);
        for (const Patch& p : c.patches)
            if (p.texture && name == p.texture) slot = MakePatch(ctx, p);
        if (!slot && !u.shared.empty()) slot = SlotNamed(name);
        if (!slot) slot = u.shared.empty() ? MakeTexture(ctx, b, u.record) : FromDonor(ctx, c, name);
        if (!slot) {
            LOGW("mission bodies: %s has no texture %s here", c.multiplayer, name.c_str());
            return false;
        }
        slots.push_back(uint16_t(slot));
    }
    return true;
}

// where the vertices of each of a skeleton's bones are on average, the weights counted
struct Places {
    std::array<double, 256 * 3> sum{};
    std::array<double, 256> weight{};
    bool Has(uint8_t bone) const { return weight[bone] > 0; }
    float At(uint8_t bone, int axis) const { return float(sum[bone * 3 + axis] / weight[bone]); }
};

Places PlacesOf(uint32_t vertices, uint32_t count, uint32_t palette) {
    std::array<int, 256> place{};
    place.fill(-1);
    for (uint32_t k = 0; k < kPalettePlaces; k++) place[(R32(kBoneConstants + k * 4) + kConstantBase) & 0xFF] = int(k);
    Places p;
    auto add = [&](uint32_t v, uint32_t constant, double w) {
        int k = place[constant];
        uint8_t bone = k >= 0 ? G<uint8_t>(palette + uint32_t(k)) : kNoBone;
        if (bone == kNoBone || w <= 0) return;
        for (int axis = 0; axis < 3; axis++) p.sum[bone * 3 + axis] += G<float>(v + axis * 4) * w;
        p.weight[bone] += w;
    };
    for (uint32_t i = 0; i < count; i++) {
        uint32_t v = vertices + i * kVertexSize, bones = R32(v + 28);
        double w = double(bones >> 16) / 65535.0;
        add(v, bones & 0xFF, w);
        add(v, bones >> 8 & 0xFF, 1 - w);
    }
    return p;
}

// the mission's bones that the multiplayer mesh doesn't use put to the nearest of its own. The first-person arms' left
// sleeve has a bone of its own in the missions, hinged on the forearm, whose vertices lie nearest the hand on average: put
// to the hand, the cuff turned with the wrist and tore from the arm in a reload. It goes with the forearm.
void FitBones(uint32_t record, uint32_t original, bool arms) {
    constexpr uint8_t kLeftForearm = 2, kLeftSleeve = 37;
    uint32_t palette = R32(record + kPalettesAt), theirs = R32(original + kPalettesAt);
    std::vector<uint8_t> own;
    for (uint32_t k = 0; k < kPaletteSize && G<uint8_t>(theirs + k) != kNoBone; k++) own.push_back(G<uint8_t>(theirs + k));
    if (own.empty()) return;
    Places mine = PlacesOf(record + kHead, R32(record + kVertexCount), palette);
    Places them = PlacesOf(original + kHead, R32(original + kVertexCount), theirs);
    for (uint32_t k = 0; k < kPaletteSize; k++) {
        uint8_t& bone = G<uint8_t>(palette + k);
        if (bone == kNoBone) break;
        if (std::find(own.begin(), own.end(), bone) != own.end()) continue;
        if (arms && bone == kLeftSleeve && std::find(own.begin(), own.end(), kLeftForearm) != own.end()) {
            bone = kLeftForearm;
            continue;
        }
        uint8_t best = own[0];
        float nearest = INFINITY;
        for (uint8_t o : own) {
            if (!mine.Has(bone) || !them.Has(o)) continue;
            float d = 0;
            for (int axis = 0; axis < 3; axis++) d += std::pow(mine.At(bone, axis) - them.At(o, axis), 2.0f);
            if (d < nearest) nearest = d, best = o;
        }
        bone = best;
    }
}

void Build(X86Context& ctx, Body& body) {
    body.tried = true;
    const Character& c = *body.who;
    const std::vector<uint8_t>& b = ItemBytes(ctx, c.file, c.item);
    std::vector<Use> uses;
    size_t at = b.empty() ? 0 : FindMesh(b, c, uses);
    if (!at) {
        LOGW("mission bodies: %s's mesh is not in item %s", c.multiplayer, c.item);
        return;
    }
    uint32_t count = Word(b, at + kVertexCount), indices = Word(b, at + kIndexCount);
    uint32_t groups = Word(b, at + kGroupCount), palettes = Word(b, at + kPaletteCount);
    if (palettes != 1 || R32(body.original + kPaletteCount) != 1) return;  // as all of them have
    uint32_t index_at = kHead + count * kVertexSize + 3, groups_at = index_at + indices * 2 + 3;
    uint32_t size = groups_at + groups * kGroupSize + palettes * kPaletteSize;
    std::vector<uint16_t> slots;
    if (at + size > b.size() || !Slots(ctx, c, b, uses, slots)) return;
    uint32_t r = mem::AllocSystem(size, 0x1000);
    if (!r) return;
    std::memcpy(&G<uint8_t>(r), b.data() + at, size);
    // Bond's watch left off arms not his: its groups' triangles made empty
    uint32_t first = 0;  // a group's first index, in turn
    for (uint32_t g = 0; g < groups; g++) {
        uint32_t group = r + groups_at + g * kGroupSize, length = R32(group + 4) + 2;
        uint16_t slot = G<uint16_t>(group);
        std::string_view name = slot < uses.size() ? (uses[slot].shared.empty()
                                                          ? NameAt(b, uses[slot].record + kName, kNameSize)
                                                          : std::string_view(uses[slot].shared))
                                                   : std::string_view();
        bool watch = name.starts_with("Watch") || name == "Metal_Tile_Sil";
        if (!c.watch && watch && first + length <= indices) {
            uint16_t same = G<uint16_t>(r + index_at + first * 2);
            for (uint32_t k = 0; k < length; k++) G<uint16_t>(r + index_at + (first + k) * 2) = same;
        }
        first += length;
    }
    for (uint32_t g = 0; g < groups; g++) {
        for (uint32_t half = 0; half < 2; half++) {
            uint16_t& slot = G<uint16_t>(r + groups_at + g * kGroupSize + half * 2);
            slot = slot == kNoSlot || slot >= slots.size() ? 0 : slots[slot];
        }
    }
    W32(r + kGroupsAt, r + groups_at);
    W32(r + kPalettesAt, r + groups_at + groups * kGroupSize);
    W32(r + kShapesAt, 0);  // the multiplayer skeleton has no face to move
    W32(r + kShapeCount, 0);
    W32(r + kShapeVertices, 0);
    FitBones(r, body.original, c.outfit >= 0);
    body.vertex_buffer = kernel::CallGuest(ctx, kMakeVertexBuffer, {count, r + kHead, 1, 0});
    body.index_buffer = kernel::CallGuest(ctx, kMakeIndexBuffer, {indices, r + index_at});
    if (!body.vertex_buffer || !body.index_buffer) {
        LOGW("mission bodies: no buffers for %s", c.multiplayer);
        game::FreeMeshBuffers(ctx, body.vertex_buffer, body.index_buffer);
        body.vertex_buffer = body.index_buffer = 0;
        mem::FreeSystem(r);
        return;
    }
    W32(kVertexBuffers + body.vertex_buffer * 0x24 + 4, r + kHead);  // the engine keeps 28 bits of it
    W32(r + kVertexBuffer, body.vertex_buffer);
    W32(r + kIndexBuffer, body.index_buffer);
    mem::LeaveOutOfSaves(r);
    body.record = r;
    LOGR("mission bodies: %s drawn as the mission's %s, %u vertices for %u", c.multiplayer, c.mesh, count,
         R32(body.original + kVertexCount));
}

// --- the larger textures -----------------------------------------------------------------------------------------

// a texture some levels have at a smaller size, and where its larger copy is: the record's place in an item, its size
struct Larger {
    const char* name;
    uint32_t width, height;
    const char* file;
    const char* item;
    uint32_t at, size, larger_width, larger_height;
};
constexpr Larger kLarger[] = {
    {"CERAMICTHIN_receptionpot", 32, 32, "0700000a.bin", "010000a0", 0x169FD8, 0xB7F, 64, 64},
    {"CERAMICTHIN_receptionwhiteshine", 32, 32, "07000002.bin", "01000094", 0xF39E0, 0xB7F, 64, 64},
    {"CERAMICTHIN_whitereceptionpot", 32, 32, "0700000a.bin", "010000a0", 0x169454, 0xB7F, 64, 64},
    {"METALTHIN_PlateA", 32, 32, "07000001.bin", "010000cf", 0x8D70, 0xB7F, 64, 64},
    {"METALTHIN_chromedulled", 64, 64, "07000016.bin", "0100016f", 0xA0634, 0x2B7F, 128, 128},
    {"METALTHIN_silvershine", 32, 32, "07000027.bin", "010000ff", 0x36BE0, 0xB7F, 64, 64},
    {"MetalPlate", 64, 64, "0700000c.bin", "01000172", 0x1218C, 0x1627, 128, 64},
    {"Metal_Tile", 64, 32, "07000005.bin", "010000e1", 0xAD00, 0x1627, 128, 64},
    {"SNOW_snow", 64, 64, "07000029.bin", "0100013c", 0x150D0, 0x2B7F, 128, 128},
    {"STONE_MARBLE02", 128, 128, "0700000b.bin", "0100009e", 0x452B4, 0x2AB7F, 512, 512},
    {"STONE_MARBLE02", 256, 256, "0700000b.bin", "0100009e", 0x452B4, 0x2AB7F, 512, 512},
    {"bond_tux_coat", 256, 128, "07000007.bin", "0100010e", 0x8370, 0xAB7F, 256, 256},
    {"female_hand", 64, 64, "0700000c.bin", "0100015e", 0x1E96C, 0x2B7F, 128, 128},
    {"refmapalpha_red", 16, 16, "07000001.bin", "01000096", 0xAD28, 0x627, 32, 32},
    {"snow_SNOW", 64, 64, "07000006.bin", "010000ef", 0x4968, 0x2B7F, 128, 128},
    {"snow_SNOW_", 64, 64, "07000024.bin", "010000fa", 0x8A20, 0x2B7F, 128, 128},
};

// a level's texture drawn with a larger one: the record keeps the number of ours in place of its own
struct Upgrade {
    uint32_t record = 0, own = 0;
    Made made;
};
std::vector<Upgrade> g_upgrades;
save::Keep g_keep_upgrades{g_upgrades};
std::map<std::string, std::vector<uint8_t>> g_larger;  // the records read, by file and place: not part of a saved state

// every texture record, the shared ones too, that has the number one has another
void Renumber(uint32_t from, uint32_t to) {
    if (!from || from == to) return;
    uint32_t count = std::min(R32(kTextureCount), kTableSize);
    for (uint32_t s = 1; s < count; s++) {
        uint32_t r = R32(kTextures + s * 4);
        if (!r || r == 0xFFFFFFFF || (R32(r) != kTextureMagic && R32(r) >> 16 != kSharedMagic)) continue;
        uint32_t frames = std::min<uint32_t>(std::max<uint32_t>(R32(r + kFrames), 1), kMostFrames);
        for (uint32_t k = 0; k < frames; k++)
            if (R32(r + kNumbers + k * 4) == from) W32(r + kNumbers + k * 4, to);
    }
}

const std::vector<uint8_t>& LargerBytes(X86Context& ctx, const Larger& l) {
    std::string key = std::string(l.file) + "/" + l.item + "/" + std::to_string(l.at);
    if (auto found = g_larger.find(key); found != g_larger.end()) return found->second;
    std::vector<uint8_t>& out = g_larger[key];
    File& f = FileNamed(ctx, l.file);
    if (auto i = f.items.find(l.item); i != f.items.end() && l.at + l.size <= i->second.size)
        out = ReadRange(ctx, f.archive, i->second.at + l.at, l.size);
    bool fits = TextureSize(out, 0) == l.size && NameAt(out, kName, kNameSize) == l.name &&
                Word(out, kWidth) == l.larger_width && Word(out, kHeight) == l.larger_height && Word(out, kFrames) <= 1;
    if (!fits) {
        if (!out.empty()) LOGW("mission bodies: %s of %s is not the texture %s", l.item, l.file, l.name);
        out.clear();
    }
    return out;
}

// the level's textures in the slots from first, each with a larger copy drawn with that
void Enlarge(X86Context& ctx, uint32_t first) {
    uint32_t count = std::min(R32(kTextureCount), kTableSize);
    for (uint32_t s = std::max<uint32_t>(first, 1); s < count; s++) {
        uint32_t r = R32(kTextures + s * 4);
        if (!r || r == 0xFFFFFFFF || R32(r) != kTextureMagic || R32(r + kFrames) > 1) continue;
        for (const Larger& l : kLarger) {
            if (R32(r + kWidth) != l.width || R32(r + kHeight) != l.height || !SameName(r, l.name)) continue;
            if (std::any_of(g_upgrades.begin(), g_upgrades.end(), [&](const Upgrade& u) { return u.record == r; })) break;
            const std::vector<uint8_t>& b = LargerBytes(ctx, l);
            Upgrade u{r, R32(r + kNumbers), {l.name}};
            if (b.empty() || !u.own || !MakeFrames(ctx, b, 0, u.made)) break;
            Renumber(u.own, u.made.numbers[0]);
            LOGR("mission bodies: %s drawn at %ux%u for %ux%u", l.name, l.larger_width, l.larger_height, l.width,
                 l.height);
            g_upgrades.push_back(u);
            break;
        }
    }
}

// --- the bodies drawn ---------------------------------------------------------------------------------------------

int g_outfit = -1;  // the character of the player whose first-person figure is drawn, else -1

Body* Find(uint32_t mesh) {
    for (Body& b : g_bodies)
        if (b.skin < 0 && b.mesh == mesh && R32(kMeshes + mesh * 4) == b.original &&
            (b.who->outfit < 0 || b.who->outfit == g_outfit))
            return &b;
    return nullptr;
}

Body* FindSkin(uint32_t mesh, int skin) {
    if (skin < 0 || mesh >= kTableSize) return nullptr;
    for (Body& b : g_bodies)
        if (b.skin == skin && b.mesh == mesh && R32(kMeshes + mesh * 4) == b.original) return &b;
    return nullptr;
}

}  // namespace

void game::NoteMissionMesh(X86Context& ctx, uint32_t mesh, uint32_t record) {
    if (!mesh || mesh >= kTableSize || !record || R32(record) != kMeshMagic) return;
    char name[0x21] = {};
    std::memcpy(name, &G<char>(record + kMeshName), 0x20);
    for (const Character& c : kCharacters) {
        if (std::strcmp(name, c.multiplayer) || R32(record + kVertexCount) != c.multiplayer_vertices) continue;
        g_bodies.push_back({mesh, record, &c});
        if (c.outfit >= 0 && !game::CharacterWorn(uint32_t(c.outfit))) continue;  // arms no one here wears
        ItemBytes(ctx, c.file, c.item);  // while the level loads, not when it is first drawn
        if (c.donor) ItemBytes(ctx, c.file, c.donor);
        for (const Patch& p : c.patches)
            if (p.item) ItemBytes(ctx, p.file, p.item);
    }
    for (int skin = 0; skin < int(std::size(kSkins)); skin++) {
        const Character& c = kSkins[skin];
        if (std::strcmp(name, c.multiplayer) || R32(record + kVertexCount) != c.multiplayer_vertices) continue;
        if (game::MissionSkinWorn(skin)) {  // read now rather than when first drawn
            ItemBytes(ctx, c.file, c.item);
            for (const char* donor : {c.donor, c.donor2})
                if (donor) ItemBytes(ctx, c.file, donor);
        }
        Body b{mesh, record, &c};
        b.skin = skin;
        g_bodies.push_back(b);
    }
}

uint32_t game::MissionSkin(X86Context& ctx, uint32_t mesh, int skin) {
    Body* b = FindSkin(mesh, skin);
    if (!b) return 0;
    if (!b->tried) Build(ctx, *b);
    return b->record;
}

bool game::HasMissionSkin(uint32_t mesh, int skin) {
    const Body* b = FindSkin(mesh, skin);
    return b && b->record;
}

void game::DrawingFigure(uint32_t object) {
    constexpr uint32_t kPlayers = 0x1F6654, kController = 0xBC, kFigure = 0x778;
    g_outfit = -1;
    for (uint32_t i = 0; object && i < match_slots::kPeople; i++) {
        uint32_t player = R32(kPlayers + i * 4), controller = player ? R32(player + kController) : 0;
        if (controller && R32(controller + kFigure) == object)
            g_outfit = int(R32(match_slots::kCharacters + i * match_slots::kSize));
    }
}

int game::FirstPersonCharacter() { return g_outfit; }

void game::FetchMissionFigure(X86Context& ctx, const char* file, const char* item) { ItemBytes(ctx, file, item); }

bool game::ReadMissionFigure(X86Context& ctx, const char* file, const char* item, const char* mesh, uint32_t vertices, MissionFigure& out) {
    const Character c{mesh, 0, file, item, mesh, vertices, nullptr, {}};
    const std::vector<uint8_t>& b = ItemBytes(ctx, file, item);
    std::vector<Use> uses;
    const size_t at = b.empty() ? 0 : FindMesh(b, c, uses);
    if (!at || Word(b, at + kPaletteCount) != 1) return false;
    const size_t size = kHead + size_t(vertices) * kVertexSize + 3 + size_t(Word(b, at + kIndexCount)) * 2 + 3 +
                        size_t(Word(b, at + kGroupCount)) * kGroupSize + kPaletteSize;
    if (at + size > b.size()) return false;
    out.mesh.assign(b.begin() + std::ptrdiff_t(at), b.begin() + std::ptrdiff_t(at + size));
    out.slots.clear();
    return Slots(ctx, c, b, uses, out.slots);
}

uint32_t game::MissionBody(X86Context& ctx, uint32_t mesh) {
    Body* b = mesh < kTableSize ? Find(mesh) : nullptr;
    if (!b) return 0;
    if (!b->tried) Build(ctx, *b);
    return b->record;
}

bool game::HasMissionBody(uint32_t mesh) {
    const Body* b = mesh < kTableSize ? Find(mesh) : nullptr;
    return b && b->record;
}

// the records go with their buffers, and stay unmade until the next level
void game::ForgetMissionBuffers() {
    for (Body& b : g_bodies) {
        if (b.record) mem::FreeSystem(b.record);
        b.record = b.vertex_buffer = b.index_buffer = 0;
        b.tried = true;
    }
    for (Made& m : g_made) m.numbers.fill(0);
    for (Upgrade& u : g_upgrades) {
        Renumber(u.made.numbers[0], u.own);
        u.made.numbers.fill(0);
    }
}

void game::FreeMissionBodies(X86Context& ctx) {
    for (const Body& b : g_bodies) {
        game::FreeMeshBuffers(ctx, b.vertex_buffer, b.index_buffer);
        if (b.record) mem::FreeSystem(b.record);
    }
    g_bodies.clear();
    for (const Made& m : g_made) FreeMade(ctx, m);
    g_made.clear();
    for (const Upgrade& u : g_upgrades) {
        Renumber(u.made.numbers[0], u.own);
        FreeMade(ctx, u.made);
    }
    g_upgrades.clear();
}

// a level's set of textures loaded (cdecl, the set)
X86_EXTERN_FUNC(__imp__sub_000DDF90);
X86_FUNC(sub_000DDF90) {
    uint32_t first = R32(kTextureCount);
    __imp__sub_000DDF90(ctx, base);
    X86Context after = ctx;
    Enlarge(ctx, first);
    ctx = after;
}
