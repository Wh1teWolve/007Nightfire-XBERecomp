#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "app/app.h"
#include "common/options.h"
#include "common/resources.h"
#include "common/save_keep.h"
#include "core/log.h"
#include "d3d/late_vertices.h"
#include "game/even_skin.h"
#include "game/feats.h"
#include "game/flight_view.h"
#include "game/gun_game.h"
#include "game/pc_maps.h"
#include "game/round_modes.h"
#include "game/gun_look.h"
#include "game/knife.h"
#include "game/flash_turn.h"
#include "game/gloves.h"
#include "game/mission_bodies.h"
#include "game/pc_fighters.h"
#include "game/covert_silencer.h"
#include "game/chart_table.h"
#include "game/bomb_draw.h"
#include "game/broken_draws.h"
#include "game/control_room.h"
#include "game/countdown_screens.h"
#include "game/holo_table.h"
#include "game/map_monitors.h"
#include "game/office_desk.h"
#include "game/pc_props.h"
#include "game/data_drive.h"
#include "game/drawn_texture.h"
#include "game/glock.h"
#include "game/ground_guns.h"
#include "game/lorry_driver.h"
#include "game/pc_guns.h"
#include "game/phone_gadget.h"
#include "game/phone_model.h"
#include "game/decryptor_model.h"
#include "game/gadget_screens.h"
#include "game/pc_pistol.h"
#include "game/scene_pass.h"
#include "game/space_suit.h"
#include "game/sub_pen.h"
#include "game/weapon_fixes.h"
#include "game/weapon_holds.h"
#include "game/weapon_models.h"
#include "game/xray.h"
#include "game/guest_mouth.h"
#include "game/medic_box.h"
#include "game/space_laser.h"
#include "game/vest_size.h"
#include "gpu/texture.h"
#include "kernel/memory.h"
#include "kernel/ram.h"
#include "kernel/snapshot.h"
#include "xdk/hle.h"

// The PC version's x-ray glasses, back as a third vision mode. On the console, Back cycles the glasses through off,
// night vision (1) and infrared (2); 0xB4EC0 runs it for a player each frame. Here infrared steps on to x-ray (3) and
// x-ray back to off. While it is on, some characters' clothes textures show what the PC version showed instead: the
// PC's own underwear textures where its characters share the console's art (Kiko's party dress, Alura's combat
// outfit), as DXT1 files in resources\xray that tools/pc_content/make.py makes from the player's own PC
// disc. They are the game's art, so they are not in git.
//
// A loaded texture keeps its "KXT" record in memory: the name at +0x34, and at +0x54 the number of the texture the
// loader (0xDDF90) made over the pixels that follow, in the engine's table of D3D textures (0x2CC400). The pixels are written over in place and
// the texture marked for upload again; turning x-ray off puts the saved pixels back.
//
// xray\*.xrm are whole bodies from the PC's models, fitted and skinned to a console character's skeleton (tools/pc_content
// makes them). A mesh record ("KXE") is matched by its vertices when the loader (0xDE220) registers it; the bodies the
// settings call for are then built in memory outside the console's 64 MB, with the game's own vertex, index and texture
// calls, and drawn in place of the original (0xDDE50). A rounded body (kRounded) is the console's own mesh cut finer,
// its corners where they were, with the mesh's own pictures: x-ray's texture swap shows on it as on the original. One
// that carries a part for even_skin.h is evened out in each pose it is drawn in. Their textures get records of their own in free slots at the top
// of the texture table. Level loads (0xE02E0) and the buffer reset (0xE7370) let them go.
//
// CHARACTER MODELS picks who is drawn: the console's characters or the PC's. In x-ray the women wear the PC's underwear
// body; the others go see-through over the PC's skeleton, and a guard's hidden pistol shows until a weapon is in hand.
// Numpad 9 (Options::swap_bodies) puts the women in theirs anywhere, with neither the glasses nor the film: in play and in
// cutscenes, until it is pressed again; in a multiplayer match it does nothing. A woman is one with a body in underwear (kXboxXray, kPcXray):
// the men have only bones, which that key leaves alone.
namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kViews = 0x1F661C;     // a view each player, its vision mode a word at +0x206
constexpr uint32_t kVisionMode = 0x206;
constexpr uint32_t kMatch = 0x260018;  // not 0 in a multiplayer match: there everyone stays as they are
constexpr uint32_t kPlayerView = 0x8DE;   // byte, in the player
constexpr uint32_t kBattery = 0x8B0;      // float, in the player: the glasses' charge left
constexpr uint32_t kHud = 0x770;          // in the player; the infrared panel's shown byte at +0x204, made at +0x207
constexpr uint32_t kInfraredShown = 0x204;
constexpr uint32_t kInfraredMade = 0x207;
constexpr uint32_t kInfraredTime = 0x202;
constexpr uint32_t kPanelShown = 0x1C;  // byte, in a panel
constexpr uint32_t kActionStates = 0x1FE7D4;  // player 1's action state bytes, 0x158 apart
constexpr uint32_t kPlayerStates = 0x158;
constexpr uint32_t kVisionAction = 13;
constexpr uint8_t kPressed = 4;
constexpr uint16_t kNight = 1;
constexpr uint16_t kInfrared = 2;
constexpr uint16_t kXray = 3;

constexpr uint32_t kRecordMagic = 0x0654584B;  // "KXT" 6
constexpr uint32_t kRecordName = 0x34;
constexpr uint32_t kRecordTexture = 0x54;
constexpr uint32_t kD3DTextures = 0x2CC400;  // the engine's textures by number, 0x24 apart
constexpr uint32_t kNameSize = 0x20;
constexpr uint32_t kDxt1 = 0x0C;

struct Swap {
    std::string name;          // the console texture
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> dxt;  // its x-ray pixels, every level
};

struct Applied {
    uint32_t record, data;
    size_t swap;
    std::vector<uint8_t> saved;
};

// what a body from the PC is for
enum Use : uint32_t {
    kXboxXray,    // the console character in the PC's underwear
    kGuardBones,  // the skeleton of one who hides a weapon
    kHiddenGun,
    kPcBody,
    kPcXray,  // the PC character in underwear
    kBones,   // the skeleton of one who hides nothing
    kFighter,  // another character altogether, for those in multiplayer who chose them (pc_fighters.cpp)
    kSniper,
    kMedic,
    kEngineer,
    kSnow,  // the PC version's Zoe in her snowsuit, on the mesh its other Zoe has
    kRounded,  // the console character's own mesh with more triangles, rounded, in its own pictures
    kUses,
};

// the files for one console mesh
struct Model {
    uint32_t vertices = 0, indices = 0, hash = 0;
    std::wstring files[kUses];
};

// What carries a point of the straps, buckles and pockets worn over the clothes. A vertex follows two of the skeleton's
// bones, but a triangle of the clothes up to six between its corners, so nothing skinned as the clothes are stays on them.
// The gear's bones are the clothes' own triangles instead, and for a stiff piece the turn of eight spots around it; they
// are made each time it is drawn (WearGear). The gear itself is kept as it is worn standing.
constexpr uint32_t kWornBones = 50;  // the most in a group: a palette has 53 places
struct WornBone {
    struct Spot {
        uint32_t corner[3];
        float share[3];
        float height;  // over the middle of the eight, standing
    };
    bones::V from[3], at;   // out of the standing triangle's or piece's own space, and its place
    bool stiff = false;
    float side = 1;         // which way a stiff piece faces
    uint32_t corner[3]{};   // a triangle's, of the console's vertices
    std::array<Spot, 8> spots{};
};

// a body as its file holds it
struct Body {
    std::vector<uint8_t> record;         // header, vertices, indices and group table, as the loader reads
    std::vector<int32_t> group_texture;  // a group's texture: -1 the original's, else one of these
    uint32_t worn = 0;                   // the last groups, worn over the clothes: straps and pockets (kWorn)
    std::vector<std::vector<WornBone>> worn_bones;  // of each of those
    struct Texture {
        uint32_t width = 0, height = 0;
        std::vector<uint8_t> dxt;
        bool plain = false;  // A8R8G8B8 as the console keeps it, not DXT1
    };
    std::vector<Texture> textures;
    std::vector<uint8_t> even;  // what even_skin.h needs, in a file that has it
};

struct Built {
    uint32_t record = 0;  // 0 not built
    // its last groups, each with a header of its own on the same vertices, and its own index buffer: the engine counts a
    // mesh's groups from the first index
    struct Worn {
        uint32_t record = 0, index_buffer = 0;
        std::vector<WornBone> bones;
    };
    std::vector<Worn> worn;
    uint32_t vertex_buffer = 0, index_buffer = 0;
    uint32_t shapes = 0, shape_data = 0;  // of a face: the first of their buffers
    bool tried = false;
    // a body evened out in each pose (even_skin.h): the vertices of the latest poses, each kept until the frames that
    // draw it are done
    struct Pose {
        uint32_t vertices = 0, hash = 0, frame = 0;
    };
    std::shared_ptr<const even::Skin> skin;
    mutable std::vector<Pose> poses;
};

// the pose each block of vertices really holds, by address: a loaded state's poses are as old as it is, the blocks are not
std::unordered_map<uint32_t, uint32_t> g_block_poses;

// a console mesh in the level that has bodies
struct Loaded {
    uint32_t mesh, original;
    const Model* model;
    Built built[kUses];
};

// a picture in the engine's tables, shared by the bodies that use it
struct Picture {
    uint32_t hash, size;
    uint32_t record, data;
    uint32_t slot;    // its record's, in the table of textures
    uint32_t number;  // its D3D texture's
};

constexpr uint32_t kCharacter = 0xB8;       // in an object: its weapon in hand a signed byte at +0x52
constexpr uint32_t kWeaponInHand = 0x52;
constexpr int kUnarmed = 1;

constexpr uint32_t kMeshMagic = 0x0645584B;  // "KXE" 6
constexpr uint32_t kMeshes = 0x2A0E68;      // the loaded meshes' records
constexpr uint32_t kTextures = 0x2ABE80;    // the loaded textures' records
constexpr uint32_t kTextureCount = 0x19480C;
constexpr uint32_t kTableSize = 0x800;
constexpr uint32_t kMakeVertexBuffer = 0xE4680;  // (count, data, skinned, 0)
constexpr uint32_t kMakeIndexBuffer = 0xE4890;   // (count, data)
constexpr uint32_t kMakeTexture = 0xE4400;       // (width, height, format, levels, pixels, 0), a number or 0
constexpr uint32_t kFreeTexture = 0xE4F00;       // (number)
constexpr uint32_t kMakeDxt1 = 3, kMakeA8R8G8B8 = 2;
constexpr uint32_t kFreeVertexBuffer = 0xE64C0;  // (buffer)
constexpr uint32_t kRelease = 0x1050B0;          // a D3D resource, stdcall
constexpr uint32_t kIndexBuffers = 0x2F0CF8;     // 0x1C apart; the resource first, its size at +8
constexpr uint32_t kIndexBufferBytes = 0x2C6FD8;
constexpr uint32_t kVertexSize = 32;
constexpr uint32_t kVertexBuffers = 0x2DECEC;  // 0x24 apart, a D3D vertex buffer first, its data's address at +4

constexpr uint32_t kSetColour = 0xDDF00;  // (alpha, red, green, blue)
constexpr uint32_t kColour = 0x2ADF2C;    // what it last set, a byte each
constexpr uint32_t kSetBlend = 0xE5060;
constexpr uint32_t kBlendSet = 0x2C6F90;
constexpr uint32_t kSetAlphaRef = 0xE5650;
constexpr uint32_t kAlphaRefSet = 0x2C6FA0;
constexpr uint32_t kLowAlphaRef = 1;
constexpr uint32_t kViewPosition = 0xB8;  // three floats, in a view
constexpr uint32_t kPosition = 0x24;      // three floats, in an object
constexpr float kSeeThrough = 0.56f;      // a body's alpha over its skeleton
constexpr uint32_t kBoneLight = 0x40;      // a skeleton's light on x-ray film, whatever the room's
constexpr uint32_t kGunLight = 0xFF;      // and a hidden gun's: metal is the whitest
constexpr uint32_t kActiveSkin = 0x2ADF28;  // the bones' matrices for what is drawn
constexpr uint32_t kBoneConstants = 0x1B5208, kConstantBase = 0x60, kPalettePlaces = 0x35;  // as in mission_bodies.cpp
constexpr float kWornPull = 0.006f;       // how far straps and pockets are: they move as the cloth does, and only touch it
constexpr float kGunPull = 0.6f;          // how far a gun under clothes is drawn towards the eye, in metres

// the D3D texture a number stands for
uint32_t D3DTexture(uint32_t number) { return number && number < kTableSize ? R32(kD3DTextures + number * 0x24) : 0; }

std::vector<Swap> g_swaps;
std::vector<Model> g_models;
std::vector<Loaded> g_meshes;
std::vector<Picture> g_pictures;
uint32_t g_gun_matrix = 0;
bool g_see_through = false;  // a see-through body is being drawn
bool g_on = false;       // the bodies are swapped in: through the glasses, or by Numpad 9
bool g_goggles = false;  // x-ray through the glasses, out of a multiplayer match
bool g_look = false;     // with the glasses' skeletons and hidden guns
uint32_t g_drawn = 0;  // the character being drawn
std::set<uint32_t> g_drawn_as_pc;  // those of the level who were given a body of the PC version
std::vector<Applied> g_applied;
bool g_swapped = false;  // since x-ray came on: once, as a level with nothing to swap would scan memory each frame
bool g_loaded = false;
bool g_pc_built = false;   // the bodies g_meshes were built for: the PC version's
bool g_pc_known = false;
save::Keep g_keep{g_pc_built, g_pc_known, g_swaps, g_models, g_meshes, g_pictures, g_gun_matrix, g_on, g_goggles, g_look, g_applied, g_swapped, g_loaded};

std::wstring Folder() {
    static const std::wstring folder = game::Resource("xray").wstring() + L"\\";
    return folder;
}

// a map's picture is beside the map (PcMapPicture): those in ..\maps\ are the PC version's, which may be in the resources
// folder, and the rest are beside the exe wherever xray is
std::filesystem::path PictureFile(std::string_view name) {
    constexpr std::string_view kBeside = "..\\", kMaps = "..\\maps\\";
    auto file = [&](size_t from) { return std::wstring(name.begin() + from, name.end()) + L".xrp"; };
    if (name.starts_with(kMaps)) return game::Resource("maps") / file(kMaps.size());
    if (name.starts_with(kBeside)) return app::ExeDir() / file(kBeside.size());
    return Folder() + file(0);
}

// without the PC version's files the glasses have the console's two modes alone
bool HasFiles() {
    static const bool has = [] {
        WIN32_FIND_DATAW f;
        HANDLE h = FindFirstFileW((Folder() + L"*.xr?").c_str(), &f);
        if (h == INVALID_HANDLE_VALUE) return false;
        FindClose(h);
        return true;
    }();
    return has;
}

// xray\<texture>.xry: "XRY1", width, height, then DXT1 levels down to 1x1
void LoadMeshes();

void Load() {
    g_loaded = true;
    LoadMeshes();
    WIN32_FIND_DATAW f;
    std::wstring dir = Folder();
    HANDLE h = FindFirstFileW((dir + L"*.xry").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) {
        LOGR("xray: no textures in xray\\ (tools/pc_content makes them from the PC disc)");
        return;
    }
    do {
        std::ifstream in(dir + f.cFileName, std::ios::binary);
        std::vector<uint8_t> b((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (b.size() < 12 || std::memcmp(b.data(), "XRY1", 4)) continue;
        Swap s;
        std::memcpy(&s.width, b.data() + 4, 4);
        std::memcpy(&s.height, b.data() + 8, 4);
        s.dxt.assign(b.begin() + 12, b.end());
        std::wstring n = f.cFileName;
        n.resize(n.size() - 4);
        s.name.assign(n.begin(), n.end());
        g_swaps.push_back(std::move(s));
    } while (FindNextFileW(h, &f));
    FindClose(h);
    LOGR("xray: %u textures", unsigned(g_swaps.size()));
}

uint32_t Hash(const uint8_t* p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}

// xray\<name>.xrm: "XRM2", what it is for, then the vertices, indices and hash of the console mesh it is made for;
// the record's size and bytes; the group count and each group's texture (-1 the original's); the texture count and
// each: width, height, size, DXT1. Only the first part is read here.
void LoadMeshes() {
    WIN32_FIND_DATAW f;
    std::wstring dir = Folder();
    HANDLE h = FindFirstFileW((dir + L"*.xrm").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return;
    unsigned count = 0;
    do {
        std::ifstream in(dir + f.cFileName, std::ios::binary);
        uint32_t head[5] = {};
        in.read(reinterpret_cast<char*>(head), sizeof head);
        if (head[0] != 0x324D5258 || head[1] >= kUses) {
            LOGR("xray: %ls is not a body for this version", f.cFileName);
            continue;
        }
        auto m = std::find_if(g_models.begin(), g_models.end(), [&](const Model& x) {
            return x.vertices == head[2] && x.indices == head[3] && x.hash == head[4];
        });
        if (m == g_models.end()) m = g_models.insert(m, Model{head[2], head[3], head[4], {}});
        m->files[head[1]] = dir + f.cFileName;
        count++;
    } while (FindNextFileW(h, &f));
    FindClose(h);
    LOGR("xray: %u bodies for %u characters", count, unsigned(g_models.size()));
}

bool ReadBody(const std::wstring& path, Body& body) {
    std::ifstream in(path, std::ios::binary);
    std::vector<uint8_t> b((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    size_t p = 20;
    auto u32 = [&](uint32_t& v) {
        if (p + 4 > b.size()) return false;
        std::memcpy(&v, b.data() + p, 4);
        p += 4;
        return true;
    };
    auto bytes = [&](std::vector<uint8_t>& v) {
        uint32_t n;
        if (!u32(n) || n > b.size() - p) return false;
        v.assign(b.begin() + std::ptrdiff_t(p), b.begin() + std::ptrdiff_t(p + n));
        p += n;
        return true;
    };
    uint32_t groups, textures;
    bool ok = bytes(body.record) && body.record.size() >= 0x60 && u32(groups);
    for (uint32_t g = 0; ok && g < groups; g++) {
        uint32_t t;
        ok = u32(t);
        // set beside the texture's number: the group is worn, and so are all after it
        constexpr uint32_t kWorn = 0x100;
        const bool worn = t < 0x80000000 && (t & kWorn);
        if (body.worn && !worn) return false;
        if (worn) body.worn++, t &= ~kWorn;
        body.group_texture.push_back(int32_t(t));
    }
    ok = ok && u32(textures);
    for (uint32_t t = 0; ok && t < textures; t++) {
        Body::Texture x;
        ok = u32(x.width) && u32(x.height) && bytes(x.dxt);
        body.textures.push_back(std::move(x));
    }
    if (!ok) return false;
    if (!body.worn) {
        constexpr uint32_t kEven = 0x4E455645;  // "EVEN"
        uint32_t more = 0;
        return !u32(more) || more != kEven || bytes(body.even);
    }
    // "WORN", then for each worn group the count of its bones and them
    auto floats = [&](float* to, uint32_t n) {
        bool all = true;
        for (uint32_t i = 0; all && i < n; i++) {
            uint32_t v;
            all = u32(v);
            if (all) to[i] = std::bit_cast<float>(v);
        }
        return all;
    };
    uint32_t magic, parts, vertices;
    std::memcpy(&vertices, body.record.data() + 8, 4);
    if (!u32(magic) || magic != 0x4E524F57 || !u32(parts) || parts != body.worn) return false;
    for (uint32_t i = 0; i < parts; i++) {
        uint32_t n;
        if (!u32(n) || n > kWornBones) return false;
        auto& list = body.worn_bones.emplace_back(n);
        for (WornBone& w : list) {
            uint32_t kind;
            if (!u32(kind)) return false;
            w.stiff = kind == 1;
            auto corners = [&](uint32_t* c) { return u32(c[0]) && u32(c[1]) && u32(c[2]) && std::max({c[0], c[1], c[2]}) < vertices; };
            if (w.stiff ? !floats(&w.side, 1) : !corners(w.corner)) return false;
            if (!floats(&w.from[0].x, 9) || !floats(&w.at.x, 3)) return false;
            if (w.stiff)
                for (auto& spot : w.spots)
                    if (!corners(spot.corner) || !floats(spot.share, 3) || !floats(&spot.height, 1)) return false;
        }
    }
    return true;
}

const Model* MatchMesh(uint32_t record) {
    if (!record || R32(record) != kMeshMagic) return nullptr;
    uint32_t vertices = R32(record + 8), indices = R32(record + 12), hash = 0;
    for (const Model& m : g_models) {
        if (m.vertices != vertices || m.indices != indices) continue;
        if (!hash) hash = Hash(&G<uint8_t>(record + 0x60), size_t(vertices) * kVertexSize);
        if (m.hash == hash) return &m;
    }
    return nullptr;
}

uint32_t FreeSlot() {
    for (uint32_t s = kTableSize - 1; s > R32(kTextureCount) && s > 0; s--)
        if (!R32(kTextures + s * 4)) return s;
    return 0;
}

// the table slot of a picture's record, made if no body has it yet; 0 if there is no room. like is a record to copy
uint32_t PictureSlot(X86Context& ctx, const Body::Texture& t, uint32_t like) {
    constexpr uint32_t kRecordSize = 0x80;
    uint32_t hash = Hash(t.dxt.data(), t.dxt.size()), size = uint32_t(t.dxt.size());
    for (const Picture& p : g_pictures)
        if (p.hash == hash && p.size == size) return p.slot;
    uint32_t slot = FreeSlot();
    uint32_t data = slot ? mem::AllocSystem(size, 0x1000) : 0;
    uint32_t record = data ? mem::AllocSystem(kRecordSize) : 0;
    // levels down to 4 pixels, as the game's textures have
    uint32_t levels = uint32_t(std::max(std::bit_width(std::min(t.width, t.height)), 3) - 2);
    if (record) std::memcpy(&G<uint8_t>(data), t.dxt.data(), size);
    uint32_t number = record ? kernel::CallGuest(ctx, kMakeTexture, {t.width, t.height, t.plain ? kMakeA8R8G8B8 : kMakeDxt1, levels, data, 0}) : 0;
    if (!number) {
        LOGR("xray: no room for a body's texture");
        if (data) mem::FreeSystem(data);
        if (record) mem::FreeSystem(record);
        return 0;
    }
    // the engine keeps 28 bits of the address
    W32(D3DTexture(number) + 4, data);
    gpu::MarkDirty(D3DTexture(number));
    std::memset(&G<uint8_t>(record), 0, kRecordSize);
    std::memcpy(&G<uint8_t>(record), &G<uint8_t>(like), kRecordTexture);
    W32(record + 0x24, 1);  // one picture
    W32(record + 0x28, 1);
    W32(record + kRecordTexture, number);
    W32(kTextures + slot * 4, record);
    g_pictures.push_back({hash, size, record, data, slot, number});
    return slot;
}

// The gear's bones as the clothes are now, over the first of the skeleton's; the skeleton's own are put back after.
struct WearGear {
    uint32_t skin;
    uint32_t count;
    std::array<uint8_t, kWornBones * bones::kMatrixSize> own;

    WearGear(uint32_t record, const std::vector<WornBone>& list) : skin(R32(kActiveSkin)), count(skin ? uint32_t(list.size()) : 0) {
        if (!count) return;
        std::memcpy(own.data(), &G<uint8_t>(skin), count * bones::kMatrixSize);
        std::array<uint8_t, 256> bone{};
        const uint32_t palette = R32(record + 0x58);
        for (uint32_t k = 0; k < kPalettePlaces; k++) bone[(R32(kBoneConstants + k * 4) + kConstantBase) & 0xFF] = G<uint8_t>(palette + k);
        std::array<bones::M, bones::kBones> matrix;
        for (uint32_t i = 0; i < bones::kBones; i++) matrix[i] = bones::Load(skin + i * bones::kMatrixSize);
        auto place = [&](uint32_t vertex) {
            const uint32_t v = record + 0x60 + vertex * kVertexSize, shares = R32(v + 28);
            const float first = float(shares >> 16) / 65535;
            const bones::V p = G<bones::V>(v);
            auto by = [&](uint32_t constant) {
                const uint8_t b = bone[constant];
                return b < bones::kBones ? bones::Turned(p, matrix[b]) + matrix[b].t : p;
            };
            return bones::Mix(by(shares >> 8 & 0xFF), by(shares & 0xFF), first);
        };
        for (uint32_t i = 0; i < count; i++) {
            const WornBone& w = list[i];
            bones::M now;
            if (w.stiff) {
                std::array<bones::V, 8> spot;
                bones::V middle, x, y;
                for (uint32_t k = 0; k < 8; k++) {
                    for (uint32_t c = 0; c < 3; c++) spot[k] = spot[k] + place(w.spots[k].corner[c]) * w.spots[k].share[c];
                    middle = middle + spot[k] * 0.125f;
                }
                // row by row around it, the middle left out
                constexpr float kAcross[8] = {-1, -1, -1, 0, 0, 1, 1, 1}, kAlong[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
                for (uint32_t k = 0; k < 8; k++) {
                    x = x + (spot[k] - middle) * kAcross[k];
                    y = y + (spot[k] - middle) * kAlong[k];
                }
                // square again, the skew shared between both ways
                x = bones::Unit(x), y = bones::Unit(y);
                const bones::V sum = bones::Unit(x + y), rest = bones::Unit(x - y);
                now.r[0] = bones::Unit(sum + rest), now.r[1] = bones::Unit(sum - rest);
                now.r[2] = bones::Cross(now.r[0], now.r[1]) * w.side;
                float out = 0;  // as far as the clothes have come out under it
                for (uint32_t k = 0; k < 8; k++) out = std::max(out, bones::Dot(spot[k] - middle, now.r[2]) - w.spots[k].height);
                now.t = middle + now.r[2] * out;
            } else {
                now.t = place(w.corner[0]);
                now.r[0] = place(w.corner[1]) - now.t, now.r[1] = place(w.corner[2]) - now.t;
                now.r[2] = bones::Unit(bones::Cross(now.r[0], now.r[1]));
            }
            bones::M m;
            for (uint32_t k = 0; k < 3; k++) m.r[k] = bones::Turned(w.from[k], now);
            m.t = now.t - bones::Turned(w.at, m);
            bones::Store(skin + i * bones::kMatrixSize, m);
        }
    }
    ~WearGear() {
        if (count) std::memcpy(&G<uint8_t>(skin), own.data(), count * bones::kMatrixSize);
    }
    WearGear(const WearGear&) = delete;
    WearGear& operator=(const WearGear&) = delete;
};

// The PC version's guest at The Exchange's party speaks with the face shapes of the woman she stands in for: each vertex
// of her face goes as that face's do beside it (guest_mouth.h). The groups with such vertices are marked as having shapes.
void GiveMouth(X86Context& ctx, const Loaded& l, Built& b, uint32_t r) {
    constexpr uint32_t kGroups = 0x10, kShapes = 0x24, kShaped = 0x28, kGroupList = 0x54, kFirstShape = 0x5C;
    constexpr uint32_t kBuffer = 0x24, kData = 0x20;  // of a buffer
    constexpr uint8_t kHasShapes = 1;
    const uint32_t count = R32(r + 8), first = R32(l.original + kFirstShape), shapes = R32(l.original + kShapes);
    if (count != guest_mouth::kVertices || !first || !shapes || R32(l.original + kShaped) != guest_mouth::kShaped) return;
    float sum[3] = {};
    std::vector<bool> moves(count);
    for (const auto& f : guest_mouth::kFollows) {
        for (uint32_t i = 0; i < 3; i++) sum[i] += G<float>(r + 0x60 + f.vertex * kVertexSize + i * 4);
        moves[f.vertex] = true;
    }
    for (uint32_t i = 0; i < 3; i++)
        if (std::fabs(sum[i] - guest_mouth::kSum[i]) > 0.05f) return LOGR("xray: the party's guest is not the one known, her mouth stays shut");
    const uint32_t size = count * 3 * sizeof(int16_t), data = mem::AllocSystem(size * shapes, 0x1000);
    if (!data) return;
    std::memset(&G<uint8_t>(data), 0, size * shapes);
    for (uint32_t s = 0; s < shapes; s++) {
        const uint32_t theirs = R32(kVertexBuffers + (first + s) * kBuffer + kData);
        for (const auto& f : guest_mouth::kFollows)
            for (uint32_t i = 0; i < 3; i++) {
                float way = 0;
                for (uint32_t k = 0; k < 3; k++) way += float(G<int16_t>(theirs + (f.of[k] * 3u + i) * 2)) * float(f.part[k]) / 1000;
                G<int16_t>(data + s * size + (f.vertex * 3u + i) * 2) = int16_t(std::lround(way));
            }
    }
    b.shape_data = data;
    b.shapes = kernel::CallGuest(ctx, kMakeVertexBuffer, {count, data, 0, shapes});
    if (!b.shapes) return LOGR("xray: no buffers for a face's shapes");
    for (uint32_t s = 0; s < shapes; s++) W32(kVertexBuffers + (b.shapes + s) * kBuffer + 4, data + s * size);
    W32(r + kShapes, shapes);
    W32(r + kShaped, count);
    W32(r + kFirstShape, b.shapes);
    // the engine has moved the strips up to a whole word
    uint32_t at = r + 0x60 + count * kVertexSize + 4, group = R32(r + kGroupList);
    for (uint32_t g = 0; g < R32(r + kGroups); g++, group += 12) {
        const uint32_t indices = R32(group + 4) + 2;
        bool face = false;
        for (uint32_t i = 0; i < indices && !face; i++) {
            const uint16_t v = G<uint16_t>(at + i * 2);
            face = v < count && moves[v];
        }
        at += indices * 2;
        if (face) G<uint8_t>(group + 8) |= kHasShapes;
        else G<uint8_t>(group + 8) &= uint8_t(~kHasShapes);
        G<uint8_t>(group + 10) |= kHasShapes;  // said anew for each
    }
    LOGR("xray: the party's guest has %u face shapes", shapes);
}

bool GuestMesh(const Loaded& l);

void Build(X86Context& ctx, Loaded& l, Use use) {
    Built& b = l.built[use];
    if (b.tried || l.model->files[use].empty()) return;
    b.tried = true;
    Body body;
    if (!ReadBody(l.model->files[use], body)) {
        LOGR("xray: %ls is cut short", l.model->files[use].c_str());
        return;
    }
    uint32_t count, indices, groups;
    std::memcpy(&count, body.record.data() + 8, 4);
    std::memcpy(&indices, body.record.data() + 12, 4);
    std::memcpy(&groups, body.record.data() + 16, 4);
    if (body.group_texture.size() != groups) return;
    // a multiplayer character drawn with the mission's mesh of it is rounded from that one: its pictures, its bones
    const uint32_t mission = use == kRounded ? game::MissionBody(ctx, l.mesh) : 0, from = mission ? mission : l.original;
    if (use == kRounded && !mission && l.model->files[use].find(L"_match.") != std::wstring::npos) return;  // made for that mesh alone
    uint32_t table = R32(from + 0x54), table_groups = R32(from + 0x10);
    uint32_t like = R32(kTextures + G<uint16_t>(table) * 4);
    std::vector<uint16_t> slots;
    for (const auto& t : body.textures) {
        uint32_t slot = like ? PictureSlot(ctx, t, like) : 0;
        if (!slot) return;
        slots.push_back(uint16_t(slot));
    }
    uint32_t r = mem::AllocSystem(uint32_t(body.record.size()), 0x1000);
    if (!r) return;
    std::memcpy(&G<uint8_t>(r), body.record.data(), body.record.size());
    b.vertex_buffer = kernel::CallGuest(ctx, kMakeVertexBuffer, {count, r + 0x60, 1, 0});
    uint32_t index_data = r + 0x60 + count * kVertexSize + 3;
    b.index_buffer = kernel::CallGuest(ctx, kMakeIndexBuffer, {indices, index_data});
    if (!b.vertex_buffer || !b.index_buffer) {
        LOGR("xray: no buffers for a body");
        return;
    }
    W32(kVertexBuffers + b.vertex_buffer * 0x24 + 4, r + 0x60);  // the engine keeps 28 bits of it
    W32(r + 0x4C, b.vertex_buffer);
    W32(r + 0x50, b.index_buffer);
    uint32_t mine = index_data + indices * 2 + 3;
    W32(r + 0x54, mine);
    W32(r + 0x58, R32(from + 0x58));  // the bone palettes and face shapes stay the original's
    W32(r + 0x5C, use == kXboxXray ? R32(l.original + 0x5C) : 0);
    for (uint32_t g = 0; g < groups; g++) {
        int32_t t = body.group_texture[g];
        if (t >= int32_t(slots.size()) || (t < 0 && g >= table_groups)) return;
        G<uint16_t>(mine + g * 12) = t < 0 ? G<uint16_t>(table + g * 12) : slots[size_t(t)];
        G<uint16_t>(mine + g * 12 + 2) = t < 0 ? G<uint16_t>(table + g * 12 + 2) : uint16_t(0xFFFF);
        // a group the file marks as cycling pictures (0x04 in its flags) takes them from the texture its second word
        // names (0xDD4C0 divides the clock by its +0x28); with a picture of ours, or a texture that is not there,
        // there is none, and the game read the empty slot 0xFFFF (Dominique's party dress, The Exchange)
        constexpr uint32_t kGroupFlags = 10;
        constexpr uint8_t kCycles = 0x04;
        uint8_t& flags = G<uint8_t>(mine + g * 12 + kGroupFlags);
        uint32_t cycle = G<uint16_t>(mine + g * 12 + 2);
        if ((flags & kCycles) && (cycle >= kTableSize || !R32(kTextures + cycle * 4))) flags &= uint8_t(~kCycles);
        // a group with a picture of ours is skin: drawn solid and into the depth, whatever the console's group in its
        // place did. The flags say which states a group sets (0x02 the blend, 0x20 the depth write), the byte at +8 to
        // what (0xDD4C0). The woman in red at The Exchange (dominique_party.xray) kept her dress's additive, depthless
        // sheen on her arms and torso, and was see-through with Numpad 9 on in the library cutscene
        constexpr uint32_t kGroupStates = 8;
        constexpr uint8_t kSetsBlend = 0x02, kSetsDepthWrite = 0x20, kBlendBits = 0x06, kDepthWrite = 0x20;
        if (t >= 0) {
            uint8_t& states = G<uint8_t>(mine + g * 12 + kGroupStates);
            states = uint8_t((states & ~kBlendBits) | kDepthWrite);
            flags |= kSetsBlend | kSetsDepthWrite;
        }
    }
    if (!body.even.empty()) {
        auto skin = std::make_shared<even::Skin>();
        if (skin->Read(&G<uint8_t>(r + 0x60), count, body.even.data(), body.even.size())) b.skin = std::move(skin);
        else LOGR("xray: %ls has no use for its last part", l.model->files[use].c_str());
    }
    if (body.worn && body.worn < groups) {
        constexpr uint32_t kHeader = 0x60, kPalette = 0x36;
        uint32_t first = 0;  // strips, each two longer than its triangles
        for (uint32_t g = 0; g < groups; g++) {
            const uint32_t at = mine + g * 12, length = R32(at + 4) + 2;
            if (g >= groups - body.worn && first + length <= indices) {
                const uint32_t part = g - (groups - body.worn);
                Built::Worn worn;
                const uint32_t w = mem::AllocSystem(kHeader + kPalette + 2 + length * 2);
                if (!w) break;
                const uint32_t strip = w + kHeader + kPalette + 2;
                // from the file: the engine has moved those in the record to a whole word
                std::memcpy(&G<uint8_t>(strip), body.record.data() + (index_data - r) + first * 2, length * 2);
                worn.index_buffer = kernel::CallGuest(ctx, kMakeIndexBuffer, {length, strip});
                if (!worn.index_buffer) {
                    mem::FreeSystem(w);
                    break;
                }
                std::memcpy(&G<uint8_t>(w), &G<uint8_t>(r), kHeader);
                worn.bones = std::move(body.worn_bones[part]);
                // its bones are put at the front of the skeleton's while it is drawn
                for (uint32_t k = 0; k < kPalette; k++) G<uint8_t>(w + kHeader + k) = k < worn.bones.size() ? uint8_t(k) : uint8_t(0xFF);
                G<uint8_t>(at + 11) = 1;  // a group sends the header's palette only where this says so, a body's first
                W32(w + 0x0C, length);
                W32(w + 0x10, 1);
                W32(w + 0x50, worn.index_buffer);
                W32(w + 0x54, at);
                W32(w + 0x58, w + kHeader);
                worn.record = w;
                b.worn.push_back(std::move(worn));
            }
            first += length;
        }
        W32(r + 0x10, groups - body.worn);
    }
    if (use == kPcBody && GuestMesh(l)) GiveMouth(ctx, l, b, r);
    b.record = r;
}

uint32_t g_frames = 0;  // ours: the game's own count holds another number while meshes are drawn (fpsfixes/animated_textures.cpp)

// points an evened body's vertex buffer at its vertices in the pose about to be drawn: made once a pose, for a view, a
// shadow and a reflection alike. Out of room, the body is drawn as it stands in the file, by its bones alone.
void PoseEven(const Built& b, uint32_t skin, uint32_t palette) {
    constexpr uint32_t kFramesDrawn = 4, kMostPoses = 96;  // sixteen of her in a match
    // the numbers a vertex names its bones by are places in the vertex shader's constants. 19 and 32 to 41 hold other
    // things, and the palette, a skeleton bone each, runs on without them
    constexpr uint32_t kSkinned = even::kMostBones, kTaken = 19, kTakenFrom = 32, kTakenTo = 41;
    if (!b.vertex_buffer) return;
    const uint32_t data = kVertexBuffers + b.vertex_buffer * 0x24 + 4;
    W32(data, b.record + 0x60);
    gpu::SetPosed(data - 4);
    if (!skin || !palette) return;
    even::Bone posed[kSkinned];
    float plain[kSkinned][12] = {};
    for (uint32_t i = 0, entry = 0; i < kSkinned; i++) {
        if (i == kTaken || (i >= kTakenFrom && i <= kTakenTo)) continue;
        const uint32_t bone = G<uint8_t>(palette + entry++);
        if (bone >= bones::kBones) return;
        const uint32_t at = skin + bone * bones::kMatrixSize;
        for (uint32_t row = 0; row < 4; row++) {
            for (uint32_t k = 0; k < 3; k++) plain[i][row * 3 + k] = G<float>(at + row * 0x10 + k * 4);
            const float* f = &plain[i][row * 3];
            (row < 3 ? posed[i].r[row] : posed[i].t).v = _mm_setr_ps(f[0], f[1], f[2], 0);
        }
    }
    const uint32_t frame = g_frames, hash = Hash(reinterpret_cast<const uint8_t*>(plain), sizeof plain);
    Built::Pose* use = nullptr;
    for (Built::Pose& p : b.poses) {
        if (p.hash == hash && p.vertices && g_block_poses[p.vertices] == hash) {
            p.frame = frame;
            W32(data, p.vertices);
            return;
        }
        if (frame - p.frame > kFramesDrawn && (!use || frame - p.frame > frame - use->frame)) use = &p;
    }
    if (!use) {
        if (b.poses.size() >= kMostPoses) return;
        const uint32_t vertices = mem::AllocSystem(b.skin->vertices() * kVertexSize, 0x1000);
        if (!vertices) return;
        mem::LeaveOutOfSaves(vertices);  // written by threads of ours, for the renderer alone
        b.poses.push_back({vertices});
        use = &b.poses.back();
    }
    even::Finish(use->vertices);  // the pose before, had nothing drawn it
    even::Start(b.skin, posed, &G<uint32_t>(use->vertices), use->vertices);
    use->hash = g_block_poses[use->vertices] = hash, use->frame = frame;
    W32(data, use->vertices);
}

// Four women make up the two dozen of The Exchange's party. One of the seven in the silver dress, of three in
// the marble hall Kiko shows Bond into, with no part in anything, is drawn as the PC version's guest in her place, whatever CHARACTER
// MODELS says: the blonde in the short black dress, who is at this party there. Without the PC's files she stays.
constexpr uint32_t kLevelNow = 0x1F6588, kParty = 0x07000007;
constexpr uint32_t kGuestVertices = 1541, kGuestIndices = 3482;
bool GuestMesh(const Loaded& l) {
    return R32(kLevelNow) == kParty && !R32(kMatch) && l.model->vertices == kGuestVertices && l.model->indices == kGuestIndices;
}
uint32_t g_guest = 0;  // her object, once drawn: she may be put elsewhere later
save::Keep g_keep_guest{g_guest};
bool TheGuest(const Loaded& l, uint32_t object) {
    constexpr uint32_t kGuard = 0xBC, kWho = 0xC4, kHome = 0x520;  // an object's mind; who it is, and where it was put
    constexpr uint32_t kSilverDress = 0x05000022;
    constexpr float kHomeX = 61.24f, kHomeZ = -44.01f, kNear = 0.3f;
    if (!object || !GuestMesh(l)) return false;
    if (g_guest) return object == g_guest;
    const uint32_t mind = R32(object + kGuard);
    if (!mind || R32(mind + kWho) != kSilverDress || std::fabs(G<float>(mind + kHome) - kHomeX) > kNear ||
        std::fabs(G<float>(mind + kHome + 8) - kHomeZ) > kNear)
        return false;
    g_guest = object;
    LOGR("xray: the PC version's guest at the party");
    return true;
}

// the bodies the settings call for
void BuildWanted(X86Context& ctx, Loaded& l) {
    for (Use use : {kGuardBones, kBones, kHiddenGun, kFighter, kSniper, kMedic, kEngineer, kSnow}) Build(ctx, l, use);
    if (GuestMesh(l)) Build(ctx, l, kPcBody), Build(ctx, l, kPcXray);
    // a match's waits for its first draw, as the mission mesh it is made from has its pictures only then; a mission's is
    // made now, or each load of a save from before that draw would make it again
    if (!R32(kMatch)) Build(ctx, l, kRounded);
    if (game::Opt().pc_characters) {
        Build(ctx, l, kPcBody);
        Build(ctx, l, kPcXray);
    } else {
        Build(ctx, l, kXboxXray);
        if (l.model->files[kXboxXray].empty()) Build(ctx, l, kPcXray);  // what she wears instead (Undressed)
    }
}

void FreeBodies(X86Context& ctx) {
    even::FinishAll();
    for (const Loaded& l : g_meshes) {
        for (const Built& b : l.built) {
            game::FreeMeshBuffers(ctx, b.vertex_buffer, b.index_buffer);
            if (b.shapes) kernel::CallGuest(ctx, kFreeVertexBuffer, {b.shapes});  // with those after it
            if (b.shape_data) mem::FreeSystem(b.shape_data);
            if (b.record) mem::FreeSystem(b.record);
            for (const Built::Pose& p : b.poses) mem::FreeSystem(p.vertices);
            for (const Built::Worn& worn : b.worn) {
                game::FreeMeshBuffers(ctx, 0, worn.index_buffer);
                mem::FreeSystem(worn.record);
            }
        }
    }
    g_meshes.clear();
    g_drawn_as_pc.clear();
    g_guest = 0;
    for (const Picture& p : g_pictures) {
        if (p.number) kernel::CallGuest(ctx, kFreeTexture, {p.number});
        if (R32(kTextures + p.slot * 4) == p.record) W32(kTextures + p.slot * 4, 0);
        mem::FreeSystem(p.record);
        mem::FreeSystem(p.data);
    }
    g_pictures.clear();
}

// the loaded records named as a swap, found in contiguous memory where the loader puts them
void Apply() {
    if (!g_loaded) Load();
    if (g_swaps.empty()) return;
    for (uint32_t va = mem::kContiguousBase; va < mem::kContiguousBase + mem::kRam; va += mem::kPage) {
        if (!mem::IsCommitted(va)) continue;
        const uint8_t* page = &G<uint8_t>(va);
        for (uint32_t o = 0; o + 4 <= mem::kPage; o += 4) {
            uint32_t magic;
            std::memcpy(&magic, page + o, 4);
            if (magic != kRecordMagic) continue;
            uint32_t record = va + o;
            if (record + kRecordTexture + 4 > mem::kContiguousBase + mem::kRam) continue;
            char name[kNameSize + 1] = {};
            std::memcpy(name, &G<char>(record + kRecordName), kNameSize);
            for (size_t i = 0; i < g_swaps.size(); i++) {
                const Swap& s = g_swaps[i];
                if (s.name != name) continue;
                gpu::TextureDesc d;
                uint32_t texture = D3DTexture(R32(record + kRecordTexture));
                if (!gpu::Describe(texture, d) || d.format != kDxt1 || d.width != s.width || d.height != s.height) {
                    LOGR("xray: %s is not a %ux%u DXT1 texture here", name, s.width, s.height);
                    break;
                }
                size_t size = std::min<size_t>(gpu::TotalSize(d), s.dxt.size());
                Applied a{record, d.data, i, std::vector<uint8_t>(size)};
                std::memcpy(a.saved.data(), &G<uint8_t>(d.data), size);
                std::memcpy(&G<uint8_t>(d.data), s.dxt.data(), size);
                gpu::MarkDirty(texture);
                g_applied.push_back(std::move(a));
                break;
            }
        }
    }
    LOGR("xray: on, %u textures swapped", unsigned(g_applied.size()));
}

// only where the texture is still the one swapped: a level loaded since has put others there
void Restore() {
    for (const Applied& a : g_applied) {
        const Swap& s = g_swaps[a.swap];
        if (std::strncmp(&G<char>(a.record + kRecordName), s.name.c_str(), kNameSize) ||
            std::memcmp(&G<uint8_t>(a.data), s.dxt.data(), a.saved.size()))
            continue;
        std::memcpy(&G<uint8_t>(a.data), a.saved.data(), a.saved.size());
        gpu::MarkDirty(D3DTexture(R32(a.record + kRecordTexture)));
    }
    g_applied.clear();
}

uint32_t View(uint32_t player) { return R32(kViews + G<int8_t>(player + kPlayerView) * 4); }

// the infrared panel (its tint and the charge meter) stands in for x-ray's own
void ShowPanel(uint32_t player, bool shown) {
    uint32_t hud = R32(player + kHud);
    if (!hud || !G<uint8_t>(hud + kInfraredMade)) return;
    G<uint8_t>(hud + kInfraredShown) = shown;
    G<uint16_t>(hud + kInfraredTime) = 0;
}

bool VisionPressed(uint32_t player) {
    int8_t index = G<int8_t>(player + kPlayerView);
    return index >= 0 && (G<uint8_t>(kActionStates + index * kPlayerStates + kVisionAction) & kPressed);
}

}  // namespace

namespace {
void ColdGlows();
}  // namespace

// a player's glasses each frame, the player in eax: Back steps the vision mode on. Night vision and infrared run the
// battery down, in 45 seconds and not the game's 30; under x-ray it fills up as with the glasses off
X86_EXTERN_FUNC(__imp__sub_000B4EC0);
X86_FUNC(sub_000B4EC0) {
    ColdGlows();
    uint32_t player = ctx.eax;
    uint32_t view = player ? View(player) : 0;
    uint16_t before = view ? G<uint16_t>(view + kVisionMode) : 0;
    bool pressed = view && VisionPressed(player);
    float charge = player ? G<float>(player + kBattery) : 0;
    // the game takes no press of it from one who aims; through the Micro-Camera it does here
    constexpr uint32_t kObjects = 0x1F6654, kWeapon = 0x52, kAims = 0x50, kCamera = 0x54;
    uint32_t object = view ? R32(kObjects + G<int8_t>(player + kPlayerView) * 4) : 0;
    uint32_t held = object ? R32(object + kCharacter) : 0;
    uint8_t aims = held && G<uint8_t>(held + kWeapon) == kCamera ? G<uint8_t>(held + kAims) & 1 : 0;
    if (aims) G<uint8_t>(held + kAims) &= uint8_t(~1);
    __imp__sub_000B4EC0(ctx, base);
    if (aims) G<uint8_t>(held + kAims) |= aims;
    if (!view) return;
    uint16_t& mode = G<uint16_t>(view + kVisionMode);
    if (before == kInfrared && mode == 0 && pressed && HasFiles()) {
        mode = kXray;
        ShowPanel(player, true);
    } else if (before == kXray && pressed) {
        mode = 0;
        ShowPanel(player, false);
    }
    constexpr float kFull = 1800, kConsoleSeconds = 30, kSeconds = 45, kRefill = 3;  // the game's refill, times its drain
    float& left = G<float>(player + kBattery);
    if (float taken = charge - left; taken > 0 && mode)
        left = mode == kXray ? std::min(charge + kRefill * taken, kFull) : left + taken * (1 - kConsoleSeconds / kSeconds);
    if (!std::exchange(g_pc_known, true)) g_pc_built = game::Opt().pc_characters;
    if (g_pc_built != game::Opt().pc_characters) {
        g_pc_built = !g_pc_built;
        for (Loaded& l : g_meshes) BuildWanted(ctx, l);
    }
    g_goggles = mode == kXray && !R32(kMatch);
}

// The bodies swapped in or back: by the glasses, which have no say in a cutscene, or by Numpad 9. The key stays on from
// level to level, so the textures are swapped again once a level's have loaded.
void game::XrayFrame() {
    g_frames++;
    constexpr uint32_t kCutscene = 0x1F6678;  // not 0 while one runs
    constexpr uint32_t kSettled = 30;         // frames with as many textures as before: the level has loaded
    static uint32_t count = 0, settling = 0;
    static bool swap = false;
    bool match = R32(kMatch) != 0;
    if (match)
        Opt().swap_bodies = swap;  // a press there is taken back
    else
        swap = Opt().swap_bodies;
    g_look = g_goggles && !R32(kCutscene);
    g_on = g_look || (swap && !match);
    if (uint32_t now = R32(kTextureCount); now != count) {
        count = now;
        settling = kSettled;
    }
    bool loaded = settling && --settling == 0;
    if (g_on == g_swapped && !(g_on && loaded)) return;
    if (g_swapped) Restore();
    g_swapped = g_on;
    if (g_on) Apply();
}

namespace {

// How warm characters are to the infrared glasses: 1 alive and near, less far off and once dead. The game lights the
// bones of each with red glows, gone 10 meters away; here they reach kWarmReach, and the body itself is red. The glows'
// object is not brought up to date every frame (not while its room is out of sight, it seems), so the body's warmth is
// read when it is drawn, from the glows' record of it, and not from the glows' last update.
struct Warm {
    uint32_t object = 0, data = 0, frame = 0, glows = 0;
    std::array<uint32_t, 16> bones{};  // the glows' record as it was then: its bones' glows, the first word aside
};
constexpr float kWarmReach = 80;
constexpr uint32_t kWarmth = 0x40;  // in the glows' record (+0xBC of their object), whose first word is the character
constexpr float kWarmest = 256;
std::array<Warm, 64> g_warm;
save::Keep g_keep_warm{g_warm};

constexpr uint32_t kGameFrame = 0x1F65B4;  // counts them

float Away(uint32_t view, uint32_t object) {
    float away = 0;
    for (uint32_t i = 0; i < 3; i++) {
        float d = G<float>(view + kViewPosition + i * 4) - G<float>(object + kPosition + i * 4);
        away += d * d;
    }
    return std::sqrt(away);
}

float Heat(float warmth, float away) {
    return std::clamp(warmth, 0.0f, 1.0f) * std::clamp(1 - away / kWarmReach, 0.0f, 1.0f);
}

float HeatOf(uint32_t object) {
    constexpr uint32_t kOld = 60 * 60;  // frames: a level's records are long gone by then
    uint32_t view = R32(kViews);
    if (!object || !view || G<uint16_t>(view + kVisionMode) != kInfrared) return 0;
    for (const Warm& w : g_warm) {
        if (w.object != object || R32(kGameFrame) - w.frame > kOld || R32(w.data) != object) continue;
        return Heat(float(G<int16_t>(w.data + kWarmth)) / kWarmest, Away(view, object));
    }
    return 0;
}

// the colour the game draws with made warm while one lives
class WarmColour {
public:
    WarmColour(X86Context& ctx, float heat) : ctx_(ctx), heat_(heat) {
        if (heat_ <= 0) return;
        for (uint32_t i = 0; i < 4; i++) colour_[i] = G<uint8_t>(kColour + i);
        constexpr float kGreen = 0.25f, kBlue = 0.12f;  // of them left
        auto toward = [&](uint32_t of, float to) { return uint32_t(float(of) + (to - float(of)) * heat_); };
        Set({colour_[0], toward(colour_[1], 255), toward(colour_[2], float(colour_[2]) * kGreen),
             toward(colour_[3], float(colour_[3]) * kBlue)});
    }
    ~WarmColour() {
        if (heat_ > 0) Set({colour_[0], colour_[1], colour_[2], colour_[3]});
    }
    WarmColour(const WarmColour&) = delete;
    WarmColour& operator=(const WarmColour&) = delete;

private:
    void Set(std::initializer_list<uint32_t> colour) {
        const X86Context before = ctx_;
        kernel::CallGuest(ctx_, kSetColour, colour);
        ctx_ = before;
    }
    X86Context& ctx_;
    float heat_;
    uint32_t colour_[4] = {};
};

}  // namespace

namespace {

constexpr uint32_t kGlows = 16, kHolds = 0xBC, kGlowAlpha = 0xE2;

// Where a character's glows are, after the game brought them up to date (first: their object, data: what it holds).
// The game puts each bone's glow there by its matrix alone, and leaves its place where it was made: what is drawn was
// then left out whenever that old place was out of the view. The bones' matrices are made as the character is drawn: one
// not drawn of late (a player who came back at a spawn point and is out of sight there) still has them where it lay, and
// the glows lit there show heat where nobody is. heat: their light, or below 0 to keep the game's.
void PlaceGlows(uint32_t first, uint32_t data, uint32_t object, float heat) {
    constexpr uint32_t kGreenBlue = 0xE0;
    constexpr uint32_t kMatrix = 0x70, kMatrixAt = 0x30;  // in a glow: where it is drawn
    constexpr float kBrightest = 128;
    constexpr float kBody = 2.5f;  // the farthest a bone's glow is from the character's place, lying down
    for (uint32_t i = 0; i < kGlows; i++) {
        uint32_t glow = i ? R32(data + i * 4) : first;
        if (!glow) continue;
        bool there = true;
        if (i) {
            float apart = 0;
            for (uint32_t k = 0; k < 3; k++) {
                float at = G<float>(glow + kMatrix + kMatrixAt + k * 4);
                G<float>(glow + kPosition + k * 4) = at;
                float d = at - G<float>(object + kPosition + k * 4);
                apart += d * d;
            }
            there = apart < kBody * kBody;
        }
        if (heat >= 0) {
            G<uint8_t>(glow + kGlowAlpha) = uint8_t(heat * kBrightest);
            G<uint8_t>(glow + kGreenBlue) = 0x30, G<uint8_t>(glow + kGreenBlue + 1) = 0x14;
        }
        if (!there) G<uint8_t>(glow + kGlowAlpha) = 0;
    }
    Warm* oldest = &g_warm[0];
    uint32_t frame = R32(kGameFrame);
    for (Warm& w : g_warm) {
        if (w.object == object) {
            oldest = &w;
            break;
        }
        if (frame - w.frame > frame - oldest->frame) oldest = &w;
    }
    *oldest = {object, data, frame, first};
    for (uint32_t i = 1; i < kGlows; i++) oldest->bones[i] = R32(data + i * 4);
}

}  // namespace

// a character's glows each frame, cdecl (their object): +0xBC holds the character, the glows and how warm it still is.
// They show through the infrared glasses and the AIMS-20's thermal sight.
X86_EXTERN_FUNC(__imp__sub_000CE5E0);
X86_FUNC(sub_000CE5E0) {
    constexpr uint32_t kFlags = 0xCC, kHidden = 0x10;
    constexpr float kNear = 6;  // the glows' places and sizes are the game's up to here
    uint32_t first = R32(ctx.esp + 4), data = R32(first + kHolds), view = R32(kViews);
    uint32_t object = data ? R32(data) : 0;
    if (!object) return __imp__sub_000CE5E0(ctx, base);
    // it takes one off the warmth of who has no health left, each frame until they are cold: not of who is only knocked out
    constexpr uint32_t kObjectFlags = 0xDA, kGone = 1;
    constexpr uint32_t kStill = 0x1DF99C;  // set, it takes nothing off
    if (!R32(kStill) && !(G<uint8_t>(object + kObjectFlags) & kGone) && game::KnockedOut(object)) W32(data + kWarmth, R32(data + kWarmth) + 1);
    if (!view || G<uint16_t>(view + kVisionMode) != kInfrared) {
        __imp__sub_000CE5E0(ctx, base);
        return PlaceGlows(first, data, object, -1);
    }
    float eye[3], from[3], away = 0;
    for (uint32_t i = 0; i < 3; i++) {
        eye[i] = G<float>(view + kViewPosition + i * 4);
        from[i] = eye[i] - G<float>(object + kPosition + i * 4);
        away += from[i] * from[i];
    }
    away = std::sqrt(away);
    // past 10 meters the game hides them, so its eye comes nearer for as long as it asks
    if (away > kNear) {
        for (uint32_t i = 0; i < 3; i++)
            G<float>(view + kViewPosition + i * 4) = eye[i] - from[i] * (1 - kNear / away);
    }
    __imp__sub_000CE5E0(ctx, base);
    for (uint32_t i = 0; i < 3; i++) G<float>(view + kViewPosition + i * 4) = eye[i];
    float warmth = float(G<int16_t>(data + kWarmth)) / kWarmest;
    bool cold = warmth <= 0 || G<uint32_t>(first + kFlags) & kHidden;
    PlaceGlows(first, data, object, cold ? -1 : Heat(warmth, away));
}

namespace {

// Glows the game no longer brings up to date (their room out of sight, or their character gone) keep the light they
// last had where they last were, which the scope's and the glasses' infrared show far further off than the game's 10
// meters: at a body that was taken away, or where a player was before coming back. Out with them; once a frame.
// A character taken away (a guard gone to a ragdoll) can leave its glows' record freed with its first words still
// there and the heap's own words after them (0x110 once: a write to 0x1F2 that crashed the game), so the record must
// hold the very glows it held when they were last lit, each still among the game's objects. All of them can be freed
// with their words as they were: a byte cleared in one then fell into whatever had taken its place, once a pointer (a
// crash in a match), once a block's size (a crash in Chain Reaction).
void ColdGlows() {
    static uint32_t swept = 0;
    uint32_t frame = R32(kGameFrame);
    if (frame == swept) return;
    swept = frame;
    // in the game's list of objects: the one before it leads to it (0x2D080 clears a freed one's word for that)
    auto there = [](uint32_t at) {
        constexpr uint32_t kNext = 0x14, kBefore = 0x18, kListHead = 0x1DF338;
        auto in_memory = [](uint32_t a) { return a - mem::kContiguousBase < mem::kRam - mem::kPage; };
        if (!in_memory(at)) return false;
        uint32_t before = R32(at + kBefore);
        return (before == kListHead || in_memory(before)) && R32(before + kNext) == at;
    };
    for (Warm& w : g_warm) {
        if (!w.glows || frame - w.frame < 2) continue;
        bool same = there(w.glows) && R32(w.glows + kHolds) == w.data && R32(w.data) == w.object;
        for (uint32_t i = 1; same && i < kGlows; i++) {
            uint32_t glow = R32(w.data + i * 4);
            same = glow == w.bones[i] && (!glow || there(glow));
        }
        if (same) {
            for (uint32_t i = 0; i < kGlows; i++)
                if (uint32_t glow = i ? w.bones[i] : w.glows) G<uint8_t>(glow + kGlowAlpha) = 0;
        }
        w.glows = 0;  // until it is brought up to date again
    }
}

}  // namespace

// A glasses panel's full-screen layers are toned down to this much of the game's. Its items are at +8, an item's
// colour at +0x10 with the alpha in the low byte.
constexpr float kFilter = 0.6f;

void SetLayer(uint32_t panel, int i, float alpha) {
    uint32_t items = R32(panel + 8), item = items ? R32(items + i * 4) : 0;
    if (item) W32(item + 0x10, (R32(item + 0x10) & ~0xFFu) | uint32_t(alpha + 0.5f));
}

// the noise: its alpha is drawn anew each frame the game isn't paused
void SoftenNoise(uint32_t panel) {
    if (game::Opt().better_goggles) return SetLayer(panel, 0, 0);  // the renderer's grain stands in for it
    uint32_t items = R32(panel + 8), item = items ? R32(items) : 0;
    if (item && !G<uint8_t>(R32(0x1F662C) + 0x29)) SetLayer(panel, 0, float(R32(item + 0x10) & 0xFF) * kFilter);
}

// the night vision panel each frame (player, panel), cdecl: noise, a white layer added, red and blue taken away
X86_EXTERN_FUNC(__imp__sub_000B3DA0);
X86_FUNC(sub_000B3DA0) {
    uint32_t panel = R32(ctx.esp + 8);
    __imp__sub_000B3DA0(ctx, base);
    if (!G<uint8_t>(panel + kPanelShown)) return;
    constexpr uint32_t kBatteryItems = 3;
    game::ShowBattery(R32(ctx.esp + 4), panel, kBatteryItems,
                      game::Opt().better_goggles ? game::Battery::Drawn : game::Battery::Console);
    SoftenNoise(panel);
    SetLayer(panel, 1, game::Opt().better_goggles ? 0 : 0x7F * kFilter);
    // this blend pays no heed to alpha, and 0x7F is already all of a colour
    uint32_t taken = uint32_t(0x7F * kFilter), item = R32(R32(panel + 8) + 8);
    W32(item + 0x10, taken << 24 | taken << 8 | 0xFF);
}

// the infrared panel each frame (player, panel), cdecl: noise and a blue layer added. X-ray borrows it for the charge
// bar, with neither: its filter is the renderer's, over the scene alone (d3d::VisionApply)
X86_EXTERN_FUNC(__imp__sub_000B3EE0);
X86_FUNC(sub_000B3EE0) {
    uint32_t player = R32(ctx.esp + 4);
    uint32_t panel = R32(ctx.esp + 8);
    uint32_t view = player ? View(player) : 0;
    bool xray = view && G<uint16_t>(view + kVisionMode) == kXray;
    if (xray) G<uint16_t>(view + kVisionMode) = kInfrared;
    __imp__sub_000B3EE0(ctx, base);
    if (xray) G<uint16_t>(view + kVisionMode) = kXray;
    if (!G<uint8_t>(panel + kPanelShown)) return;
    constexpr uint32_t kBatteryItems = 2;
    game::ShowBattery(player, panel, kBatteryItems,
                      game::Opt().better_goggles ? game::Battery::Drawn : game::Battery::Console);
    if (xray)
        SetLayer(panel, 0, 0);
    else
        SoftenNoise(panel);
    SetLayer(panel, 1, xray || game::Opt().better_goggles ? 0 : 0xFF * kFilter);
}

// The console's women have a line round the neck: the head's edge and the body's share their places, but not the way they
// face, up to 20 degrees apart (the party's guest in the grey dress at The Exchange), so the light jumps there. Points of
// the neck at one place get one normal. Before the game makes the mesh's vertex buffer, and after its match by hash.
static void SmoothNeck(uint32_t record) {
    constexpr float kLow = 0.46f, kHigh = 0.56f, kWide = 0.08f, kSame = 0.0002f, kAlike = 0.8f;
    constexpr uint32_t kNormal = 12;  // packed, 11, 11 and 10 bits
    struct Point {
        uint32_t at;
        float p[3], n[3];
    };
    std::vector<Point> points;
    uint32_t vertices = R32(record + 8);
    for (uint32_t i = 0; i < vertices; i++) {
        uint32_t at = record + 0x60 + i * uint32_t(kVertexSize);
        Point v{at, {G<float>(at), G<float>(at + 4), G<float>(at + 8)}, {}};
        if (v.p[1] < kLow || v.p[1] > kHigh || std::abs(v.p[0]) > kWide) continue;
        int32_t packed = int32_t(R32(at + kNormal));
        v.n[0] = float(packed << 21 >> 21) / 1023.0f;
        v.n[1] = float(packed << 10 >> 21) / 1023.0f;
        v.n[2] = float(packed >> 22) / 511.0f;
        points.push_back(v);
    }
    for (const Point& a : points) {
        float sum[3] = {};
        bool differs = false;
        for (const Point& b : points) {
            if (std::abs(a.p[0] - b.p[0]) > kSame || std::abs(a.p[1] - b.p[1]) > kSame || std::abs(a.p[2] - b.p[2]) > kSame) continue;
            float alike = a.n[0] * b.n[0] + a.n[1] * b.n[1] + a.n[2] * b.n[2];
            if (alike < kAlike) continue;
            differs |= alike < 0.999f;
            for (int i = 0; i < 3; i++) sum[i] += b.n[i];
        }
        float length = std::sqrt(sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2]);
        if (!differs || length < 0.001f) continue;
        auto bits = [&](int i, float scale, uint32_t mask) { return uint32_t(int32_t(std::lround(sum[i] / length * scale))) & mask; };
        W32(a.at + kNormal, bits(0, 1023, 0x7FF) | bits(1, 1023, 0x7FF) << 11 | bits(2, 511, 0x3FF) << 22);
    }
}

// Dominique's blue dress hands over from the chest's bone to the back's within four centimetres, right under the breast,
// and shears there when she leans or turns (the party on the stairs at The Exchange). Here it does so along the whole of
// the ribs, as in her x-ray body, which the setup makes (tools/pc_content/bodies/ribs.py). Before the game makes the
// mesh's vertex buffer.
static void EaseRibs(uint32_t record) {
    constexpr uint32_t kShares = 28;  // two bones, a byte each, and the first one's share in the upper 16 bits
    constexpr uint32_t kBelly = 6, kBack = 9, kChest = 12, kUpper = 21;
    constexpr float kLow = 0.18f, kFront = 0.31f, kBehind = 0.39f;  // where the chest takes over, and has taken over
    constexpr float kJoined = 0.78f;  // how far the belly's own way from bone to bone has got at kLow
    auto smooth = [](float t) { t = std::clamp(t, 0.0f, 1.0f); return t * t * (3 - 2 * t); };
    uint32_t vertices = R32(record + 8);
    for (uint32_t i = 0; i < vertices; i++) {
        uint32_t at = record + 0x60 + i * uint32_t(kVertexSize);
        float x = G<float>(at), y = G<float>(at + 4), z = G<float>(at + 8);
        if (y <= kLow - 0.01f || y >= kBehind) continue;
        uint32_t packed = R32(at + kShares);
        float first = float(packed >> 16) / 65535.0f;
        auto share = [&](uint32_t bone) {
            return ((packed & 0xFF) == bone ? first : 0) + ((packed >> 8 & 0xFF) == bone ? 1 - first : 0);
        };
        float upper = share(kUpper);
        if (share(kBelly) + share(kBack) + share(kChest) + upper < 0.995f) continue;
        float old = share(kBack) + 2 * (share(kChest) + upper);  // 0 the belly, 1 the back, 2 the chest
        float behind = smooth((std::atan2(std::abs(x), z) * 57.29578f - 70) / 40);
        float high = kFront + (kBehind - kFront) * behind;
        float along = std::clamp((y - kLow) / (high - kLow), 0.0f, 1.0f);
        float way = old + (kJoined + (2 - kJoined) * along - old) * smooth((y - kLow + 0.01f) / 0.025f);
        upper *= smooth((y - high) / 0.025f);
        uint32_t a = kChest, b = kUpper;
        float part = 1 - upper;
        if (way < 1)
            a = kBack, b = kBelly, part = way;
        else if (way < 1.999f || upper <= 0)
            b = kBack, part = way - 1;
        W32(at + kShares, uint32_t(std::lround(std::clamp(part, 0.0f, 1.0f) * 65535)) << 16 | b << 8 | a);
    }
}

// a mesh record loaded (cdecl, a load item whose +4 holds the record, and on return the mesh's number)
X86_EXTERN_FUNC(__imp__sub_000DE220);
X86_FUNC(sub_000DE220) {
    if (!g_loaded) Load();
    uint32_t item = R32(ctx.esp + 4);
    uint32_t record = item ? R32(item + 4) : 0;
    const Model* m = g_models.empty() ? nullptr : MatchMesh(record);
    // the bath girl's stays as it is
    if (m && !m->files[kXboxXray].empty() && m->files[kXboxXray].find(L"bathgirl") == std::wstring::npos) SmoothNeck(record);
    if (m) {
        std::wstring name = m->files[kXboxXray].substr(m->files[kXboxXray].find_last_of(L'\\') + 1);
        if (name == L"dominique.xray.xrm" || name == L"dominique_b.xray.xrm") EaseRibs(record);
    }
    __imp__sub_000DE220(ctx, base);
    uint32_t mesh = item ? R32(item + 4) : 0;
    if (mesh && R32(kMeshes + mesh * 4) == record) game::NoteMissionMesh(ctx, mesh, record), game::NoteLorry(ctx, record);
    if (!m && mesh && HasFiles() && R32(kMeshes + mesh * 4) == record && R32(record) == kMeshMagic) {
        // a character without bodies stays as it is under x-ray: which ones, for the x-ray maker
        constexpr uint32_t kSkinned = 0x1C, kFewest = 500;
        uint32_t vertices = R32(record + 8);
        if (R32(record + kSkinned) == 1 && vertices >= kFewest)
            LOGR("xray: mesh %u has no bodies (%u vertices, %u indices, %08x)", mesh, vertices, R32(record + 12),
                 Hash(&G<uint8_t>(record + 0x60), size_t(vertices) * kVertexSize));
    }
    if (!m || !mesh || R32(kMeshes + mesh * 4) != record) return;
    g_meshes.push_back({mesh, record, m, {}});
    BuildWanted(ctx, g_meshes.back());
    std::wstring name = m->files[kPcBody].empty() ? m->files[kXboxXray] : m->files[kPcBody];
    LOGR("xray: mesh %u is %ls, %u textures so far", mesh, name.substr(name.find_last_of(L'\\') + 1).c_str(),
         unsigned(g_pictures.size()));
}

uint32_t game::MakePictureSlot(X86Context& ctx, uint32_t width, uint32_t height, const std::vector<uint8_t>& dxt,
                               uint32_t like) {
    return PictureSlot(ctx, {width, height, dxt}, like);
}

void game::FreeMeshBuffers(X86Context& ctx, uint32_t vertex_buffer, uint32_t index_buffer) {
    if (vertex_buffer) kernel::CallGuest(ctx, kFreeVertexBuffer, {vertex_buffer});
    if (!index_buffer) return;
    uint32_t slot = kIndexBuffers + index_buffer * 0x1C;
    if (R32(slot)) kernel::CallGuest(ctx, kRelease, {R32(slot)});
    W32(kIndexBufferBytes, R32(kIndexBufferBytes) - R32(slot + 8));
    W32(slot, 0);
    W32(slot + 8, 0);
}

bool game::HasXrayFile(const char* name) {
    std::wstring path = Folder() + std::wstring(name, name + std::strlen(name));
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

// xray\<name>.xrp: "XRP1", width, height, size, then DXT1 levels down to 4 pixels; or "XRP2", width, height, size, then
// A8R8G8B8 texels row by row, uncompressed (tools/dossier), whose levels are made here
game::XrayPicture game::ReadXrayPicture(const char* name) {
    constexpr uint32_t kDxt = 0x31505258, kPlain = 0x32505258;
    std::ifstream in(PictureFile(name), std::ios::binary);
    uint32_t head[4] = {};
    in.read(reinterpret_cast<char*>(head), sizeof head);
    if (!in || (head[0] != kDxt && head[0] != kPlain) || head[3] > 0x100000) return {};
    if (head[0] == kPlain) {
        uint32_t width = head[1], height = head[2];
        if (!std::has_single_bit(width) || !std::has_single_bit(height) || head[3] != width * height * 4) return {};
        paint::Image image{width, height, std::vector<uint32_t>(size_t(width) * height)};
        in.read(reinterpret_cast<char*>(image.px.data()), head[3]);
        if (!in) return {};
        std::vector<uint32_t> texels = Texels(std::move(image));
        auto* from = reinterpret_cast<const uint8_t*>(texels.data());
        return {width, height, {from, from + texels.size() * 4}, true};
    }
    XrayPicture picture{head[1], head[2], std::vector<uint8_t>(head[3])};
    in.read(reinterpret_cast<char*>(picture.dxt.data()), head[3]);
    return in ? picture : XrayPicture{};
}

std::vector<uint32_t> game::ReadXrayPixels(const char* name, uint32_t& width, uint32_t& height) {
    constexpr uint32_t kPlain = 0x32505258;
    std::ifstream in(PictureFile(name), std::ios::binary);
    uint32_t head[4] = {};
    in.read(reinterpret_cast<char*>(head), sizeof head);
    if (!in || head[0] != kPlain || !head[1] || !head[2] || head[1] > 1024 || head[2] > 1024 || head[3] != head[1] * head[2] * 4)
        return {};
    std::vector<uint32_t> pixels(size_t(head[1]) * head[2]);
    in.read(reinterpret_cast<char*>(pixels.data()), head[3]);
    if (!in) return {};
    width = head[1], height = head[2];
    return pixels;
}

uint32_t game::PictureFromFile(X86Context& ctx, const char* name, uint32_t like) {
    static std::unordered_map<std::string, Body::Texture> files;
    auto [it, fresh] = files.try_emplace(name);
    Body::Texture& t = it->second;
    if (fresh) {
        XrayPicture read;
        if (std::string_view(name) == kGunGamePictureName) read = GunGamePicture();
        else if (std::string_view(name) == kSharpshooterPictureName) read = SharpshooterPicture();
        else if (!RoundModePicture(name, read)) read = ReadXrayPicture(name);
        t.width = read.width;
        t.height = read.height;
        t.dxt = std::move(read.dxt);
        t.plain = read.plain;
    }
    uint32_t record = like && like < kTableSize ? R32(kTextures + like * 4) : 0;
    uint32_t slot = t.dxt.empty() || !record ? 0 : PictureSlot(ctx, t, record);
    for (const Picture& p : g_pictures)
        if (p.slot == slot) return p.number ? slot : 0;
    return 0;
}

uint32_t game::AlphaReference(uint32_t asked) {
    return g_see_through ? uint32_t(float(asked) * kSeeThrough) + kLowAlphaRef : asked;
}

gpu::VisionKind game::VisionOf(uint32_t view) {
    switch (G<uint16_t>(view + kVisionMode)) {
        case kXray:
            return Opt().better_goggles ? gpu::kXrayLens : gpu::kXrayFilm;  // the film, through the others' lens
        case kNight: return Opt().better_goggles ? gpu::kNightVision : gpu::VisionKind{};
        case kInfrared: return Opt().better_goggles ? gpu::kInfraredVision : gpu::VisionKind{};
        default: return {};
    }
}

void game::SetDrawnCharacter(uint32_t object) { g_drawn = object; }

bool game::DrawnAsPc(uint32_t object) {
    return (Opt().pc_characters || (object && object == g_guest)) && g_drawn_as_pc.contains(object);
}
void game::ForgetDrawnAsPc(uint32_t object) {
    g_drawn_as_pc.erase(object);
    if (object == g_guest) g_guest = 0;
}

X86_EXTERN_FUNC(__imp__sub_000DDE50);

namespace {

// the matrix with the scene shrunk about the eye, so the drawn thing keeps its place on screen but comes before its
// wearer's clothes in depth
uint32_t PulledMatrix(uint32_t matrix, uint32_t object, float pull) {
    if (!g_gun_matrix) g_gun_matrix = mem::AllocSystem(64);
    uint32_t view = R32(kViews);
    float eye[3], away = 0;
    for (uint32_t i = 0; i < 3; i++) {
        eye[i] = G<float>(view + kViewPosition + i * 4);
        float d = G<float>(object + kPosition + i * 4) - eye[i];
        away += d * d;
    }
    float scale = 1 - pull / std::max(std::sqrt(away), 2 * pull);
    for (uint32_t row = 0; row < 4; row++) {
        for (uint32_t i = 0; i < 4; i++) {
            float v = G<float>(matrix + row * 16 + i * 4);
            if (i < 3) v = v * scale + (row == 3 ? eye[i] * (1 - scale) : 0);
            G<float>(g_gun_matrix + row * 16 + i * 4) = v;
        }
    }
    return g_gun_matrix;
}

uint32_t g_hand_owner = 0;

uint32_t FighterBody(const Loaded& mesh, uint32_t object) {
    switch (game::PcFighterLook(object)) {
        case game::FighterLook::Pc: return mesh.built[kFighter].record;
        case game::FighterLook::Sniper: return mesh.built[kSniper].record;
        case game::FighterLook::Medic: return mesh.built[kMedic].record;
        case game::FighterLook::Engineer: return mesh.built[kEngineer].record;
        case game::FighterLook::Snow: return mesh.built[kSnow].record;
        default: return 0;
    }
}

Loaded* Find(uint32_t mesh) {
    for (Loaded& l : g_meshes)
        if (l.mesh == mesh && R32(kMeshes + mesh * 4) == l.original) return &l;
    return nullptr;
}

bool g_as_loaded = false;  // the console's mesh draws whatever the settings

// the body a woman wears under x-ray: with the console's characters, the PC's where she has none of the console's own
// (Kiko's combat suits: the PC's Kiko is the console's art)
uint32_t Undressed(const Loaded& l, bool pc) {
    uint32_t own = l.built[pc ? kPcXray : kXboxXray].record;
    return own || pc ? own : l.built[kPcXray].record;
}

}  // namespace

uint32_t game::SetFirstPersonFighter(uint32_t object) {
    uint32_t previous = g_hand_owner;
    g_hand_owner = object;
    return previous;
}

void game::DrawStainedMesh(X86Context& ctx, uint32_t mesh, uint32_t object, uint32_t matrix) {
    constexpr float kStainPull = 0.05f;  // the two bodies' skins are about this far apart
    // than the console's mesh, drawn over it
    bool other = HasMissionBody(R32(mesh + 4)) || HasMissionSkin(R32(mesh + 4), PcFighterSkin(object));
    if (const Loaded* l = Find(R32(mesh + 4))) {
        bool pc = Opt().pc_characters || (l->built[kPcBody].record && TheGuest(*l, object));
        bool fighter = FighterBody(*l, object) != 0;
        if (!fighter && g_on && Undressed(*l, pc)) return;
        other = other || fighter || (pc && l->built[kPcBody].record) || l->built[kRounded].record;  // its skin lies a little over the console's
    }
    if (other) matrix = PulledMatrix(matrix, object, kStainPull);
    g_as_loaded = true;
    kernel::CallGuest(ctx, 0xDDE50, {mesh, matrix, 0});
    g_as_loaded = false;
}

// a mesh drawn (cdecl: an item with the mesh's number at +4, its matrix): what the settings and x-ray make of it
X86_FUNC(sub_000DDE50) {
    if (game::DrawingBombPart()) return __imp__sub_000DDE50(ctx, base);
    const game::BombParts bomb(ctx, R32(ctx.esp + 4));
    if (bomb.Instead()) return kernel::Return(ctx, ctx.eax, 0);
    game::SawModel(kernel::R32(ctx.esp + 4), kernel::R32(ctx.esp + 8));
    game::SeePhone(kernel::R32(ctx.esp + 4), kernel::R32(ctx.esp + 8));
    uint32_t item = R32(ctx.esp + 4), mesh = item ? R32(item + 4) : 0;
    if (item) game::SeaAfterSky(mesh);
    if (item && game::PcMapHides(mesh)) return kernel::Return(ctx, ctx.eax, 0);
    if (game::HoldSpaceLaser(item, R32(ctx.esp + 8))) return kernel::Return(ctx, ctx.eax, 0);
    game::PosePcProp(ctx, item);
    std::span<const uint32_t> room = game::ControlRoom(ctx, item, R32(ctx.esp + 8));
    if (room.empty()) room = game::ChartTable(ctx, item, R32(ctx.esp + 8));
    if (room.empty()) room = game::HoloTable(ctx, item, R32(ctx.esp + 8));
    if (room.empty()) room = game::CountdownScreens(ctx, item, R32(ctx.esp + 8));
    if (room.empty()) room = game::SpaceLaser(ctx, item, R32(ctx.esp + 8));
    if (room.empty()) {
        const std::span<const uint32_t> consoles = game::SubPen(ctx, item);
        room = game::MapMonitors(ctx, item, R32(ctx.esp + 8), consoles);
        if (room.empty()) room = consoles;
    }
    room = game::OfficeDesk(ctx, item, room);
    if (!room.empty()) {
        const uint32_t own = R32(kMeshes + mesh * 4);
        const X86Context before = ctx;
        const uint32_t back = R32(before.esp), at = R32(before.esp + 8);
        for (size_t i = 0; i < room.size(); i++) {
            const uint32_t part = room[i];
            ctx = before;
            game::BrokenPart(i);
            W32(before.esp, back);
            W32(before.esp + 4, item);
            W32(before.esp + 8, at);
            W32(kMeshes + mesh * 4, part);
            __imp__sub_000DDE50(ctx, base);
        }
        W32(kMeshes + mesh * 4, own);
        game::ControlRoomDrawn();
        game::CountdownScreensDrawn();
        game::BrokenDrawn();
        return;
    }
    // the lorry's driver over it, as warm as a guard
    if (const bool infrared = R32(kViews) && G<uint16_t>(R32(kViews) + kVisionMode) == kInfrared; const uint32_t driver = game::LorryDriver(ctx, mesh, infrared)) {
        const uint32_t own = R32(kMeshes + mesh * 4);
        const X86Context before = ctx;
        const uint32_t back = R32(before.esp), at = R32(before.esp + 8);
        __imp__sub_000DDE50(ctx, base);
        const X86Context after = ctx;
        float away = 0;
        for (uint32_t i = 0; infrared && i < 3; i++) {
            const float d = G<float>(R32(kViews) + kViewPosition + i * 4) - G<float>(at + 0x30 + i * 4);
            away += d * d;
        }
        {
            ctx = before;
            WarmColour warm(ctx, infrared ? Heat(1, std::sqrt(away)) : 0);
            W32(before.esp, back);
            W32(before.esp + 4, item);
            W32(before.esp + 8, at);
            W32(kMeshes + mesh * 4, driver);
            __imp__sub_000DDE50(ctx, base);
            W32(kMeshes + mesh * 4, own);
        }
        ctx = after;
        return;
    }
    // weapons and boxes with models of ours: whether it was one
    auto draw_model = [&] {
        std::span<const game::WeaponDraw> draws;
        if (!game::WeaponModel(ctx, item, mesh, R32(ctx.esp + 8), draws)) return false;
        const uint32_t own = R32(kMeshes + mesh * 4);
        const X86Context before = ctx;
        const uint32_t back = R32(before.esp), at = R32(before.esp + 8);
        const bones::M was = bones::Load(at);
        uint32_t eax = ctx.eax;
        for (const game::WeaponDraw& d : draws) {
            ctx = before;
            W32(before.esp, back);
            W32(before.esp + 4, item);
            W32(before.esp + 8, at);
            bones::Store(at, d.at);
            W32(kMeshes + mesh * 4, d.mesh);
            __imp__sub_000DDE50(ctx, base);
            eax = ctx.eax;
        }
        bones::Store(at, was);
        W32(kMeshes + mesh * 4, own);
        if (draws.empty()) kernel::Return(ctx, eax, 0);
        return true;
    };
    // before all that goes by the mesh: a medic box may lie with that of a gun of ours (AnyMesh, medic_box.cpp)
    if (game::IsMedicBox(game::DrawnObject()) && draw_model()) return;
    static bool second = false;
    if (const uint32_t at = second ? 0 : game::SecondPistol(item, R32(ctx.esp + 8))) {
        const X86Context before = ctx;
        second = true;
        kernel::CallGuest(ctx, 0xDDE50, {item, at, 0});
        second = false;
        ctx = before;
    }
    W32(ctx.esp + 8, game::HeldMatrix(item, R32(ctx.esp + 8)));
    W32(ctx.esp + 8, game::GunLightMatrix(item, R32(ctx.esp + 8)));
    W32(ctx.esp + 8, game::FlashMatrix(mesh, R32(ctx.esp + 8)));
    W32(ctx.esp + 8, game::VestMatrix(mesh, R32(ctx.esp + 8)));
    W32(ctx.esp + 8, game::FragMatrix(ctx, item, R32(ctx.esp + 8)));
    W32(ctx.esp + 8, game::WorldGunMatrix(item, R32(ctx.esp + 8)));
    W32(ctx.esp + 8, game::LyingGunMatrix(ctx, mesh, R32(ctx.esp + 8)));
    W32(ctx.esp + 8, game::KnifeWorldMatrix(item, R32(ctx.esp + 8)));
    game::DrawKnife(ctx, item);
    if (game::DrawHeldGun(ctx, item, R32(ctx.esp + 8))) {
        kernel::Return(ctx, ctx.eax, 0);
        return;
    }
    const game::Gloves gloves(ctx, mesh);
    Loaded* l = g_as_loaded ? nullptr : Find(mesh);
    game::MatchGroundGun(mesh);
    if (uint32_t drive = game::DataDrive(ctx, mesh)) {
        uint32_t own = R32(kMeshes + mesh * 4);
        W32(kMeshes + mesh * 4, drive);
        W32(ctx.esp + 8, game::DataDriveMatrix(R32(ctx.esp + 8)));
        uint32_t esp = ctx.esp, back = R32(esp);
        __imp__sub_000DDE50(ctx, base);
        if (uint32_t halo = game::DataDriveHalo()) {  // its glow, drawn again over it as the game's own was
            uint32_t eax = ctx.eax;
            ctx.esp = esp;
            W32(esp, back);
            W32(esp + 4, item);
            W32(esp + 8, game::DataDriveHaloMatrix());
            W32(kMeshes + mesh * 4, halo);
            __imp__sub_000DDE50(ctx, base);
            ctx.eax = eax;
        }
        W32(kMeshes + mesh * 4, own);
        return;
    }
    if (uint32_t gun = game::WorldGun(ctx, mesh)) {
        uint32_t own = R32(kMeshes + mesh * 4);
        W32(kMeshes + mesh * 4, gun);
        __imp__sub_000DDE50(ctx, base);
        W32(kMeshes + mesh * 4, own);
        return;
    }
    if (game::HoldCovertBolt(mesh, item, R32(ctx.esp + 8))) {  // drawn after the rifle, as RetroWars's
        kernel::Return(ctx, ctx.eax, 0);
        return;
    }
    if (uint32_t rifle = game::CovertRifle(ctx, mesh)) {
        uint32_t own = R32(kMeshes + mesh * 4);
        uint32_t esp = ctx.esp, back = R32(esp), matrix = R32(esp + 8);
        W32(kMeshes + mesh * 4, rifle);
        __imp__sub_000DDE50(ctx, base);
        if (uint32_t scope = game::CovertScope(ctx)) {  // RetroWars's in place of its own, with the same matrix
            uint32_t eax = ctx.eax;
            ctx.esp = esp;
            W32(esp, back);
            W32(esp + 4, item);
            W32(esp + 8, matrix);
            W32(kMeshes + mesh * 4, scope);
            __imp__sub_000DDE50(ctx, base);
            ctx.eax = eax;
        }
        W32(kMeshes + mesh * 4, own);
        const std::vector<game::CovertPart> parts = game::CovertBolt(ctx, matrix);
        if (!parts.empty()) {
            const uint32_t eax = ctx.eax;
            const bones::M before = bones::Load(matrix);
            for (const game::CovertPart& part : parts) {
                const uint32_t its = R32(kMeshes + part.mesh * 4);
                bones::Store(matrix, part.at);
                ctx.esp = esp;
                W32(esp, back);
                W32(esp + 4, part.item);
                W32(esp + 8, matrix);
                W32(kMeshes + part.mesh * 4, part.record);
                __imp__sub_000DDE50(ctx, base);
                W32(kMeshes + part.mesh * 4, its);
            }
            bones::Store(matrix, before);
            ctx.eax = eax;
        }
        return;
    }
    if (uint32_t glock = game::GlockPart(ctx, mesh)) {
        uint32_t own = R32(kMeshes + mesh * 4);
        W32(kMeshes + mesh * 4, glock);
        __imp__sub_000DDE50(ctx, base);
        W32(kMeshes + mesh * 4, own);
        return;
    }
    if (game::PistolPart part = game::PcPistolPart(ctx, mesh); part.changes) {
        if (!part.mesh) return kernel::Return(ctx, ctx.eax, 0);
        uint32_t own = R32(kMeshes + mesh * 4);
        W32(kMeshes + mesh * 4, part.mesh);
        __imp__sub_000DDE50(ctx, base);
        W32(kMeshes + mesh * 4, own);
        return;
    }
    if (draw_model()) return;
    const bool phone = game::PhoneInHand(R32(0x1F6654));
    if (phone || game::DecryptorInHand(R32(0x1F6654))) {
        if (const game::GadgetPart part = phone ? game::PhoneBody(ctx, mesh) : game::DecryptorBody(ctx, mesh); part.changes) {
            if (!part.mesh) return kernel::Return(ctx, ctx.eax, 0);
            const uint32_t own = R32(kMeshes + mesh * 4);
            const X86Context before = ctx;
            const uint32_t back = R32(before.esp), at = R32(before.esp + 8);
            W32(kMeshes + mesh * 4, part.mesh);
            __imp__sub_000DDE50(ctx, base);
            if (part.also) {
                const uint32_t eax = ctx.eax;
                ctx = before;
                W32(before.esp, back);
                W32(before.esp + 4, item);
                W32(before.esp + 8, at);
                W32(kMeshes + mesh * 4, part.also);
                __imp__sub_000DDE50(ctx, base);
                ctx.eax = eax;
            }
            W32(kMeshes + mesh * 4, own);
            return;
        }
    }
    WarmColour warm(ctx, g_drawn ? HeatOf(g_drawn) : 0);
    // a multiplayer character with the mission's finer mesh of it
    uint32_t mission = g_as_loaded ? 0 : game::MissionBody(ctx, mesh);
    // or a mission character a fighter of the match wears in its place
    uint32_t skin = g_as_loaded ? 0 : game::MissionSkin(ctx, mesh, game::PcFighterSkin(g_drawn));
    if (skin) mission = skin;
    if (l) Build(ctx, *l, kRounded);  // here, as a mission's mesh finds its pictures only once the level is loaded
    if (!l) {
        uint32_t own = R32(kMeshes + mesh * 4);
        if (mission) W32(kMeshes + mesh * 4, mission);
        __imp__sub_000DDE50(ctx, base);
        W32(kMeshes + mesh * 4, own);
        return;
    }
    const X86Context before = ctx;
    uint32_t matrix = R32(before.esp + 8);
    const Built& evened = l->built[kRounded];
    auto draw = [&](uint32_t record, uint32_t at) {
        constexpr uint32_t kSkinNow = 0x2ADF28;  // the bones of the draw
        if (evened.skin && record == evened.record) PoseEven(evened, R32(kSkinNow), R32(l->original + 0x58));
        ctx = before;
        W32(kMeshes + mesh * 4, record);
        W32(before.esp + 4, item);
        W32(before.esp + 8, at);
        __imp__sub_000DDE50(ctx, base);
        W32(kMeshes + mesh * 4, l->original);
    };
    const char* name = &G<char>(l->original + 0x2C);
    bool hands = std::string_view(name, 11) == "Bond_hands_";
    if (uint32_t body = skin ? skin : FighterBody(*l, hands ? g_hand_owner : g_drawn)) {
        draw(body, matrix);
        return;
    }
    bool pc = game::Opt().pc_characters || (l->built[kPcBody].record && TheGuest(*l, g_drawn));
    const uint32_t rounded = l->built[kRounded].record;
    uint32_t body = pc && l->built[kPcBody].record ? l->built[kPcBody].record : rounded ? rounded : mission ? mission : l->original;
    if (g_drawn && pc && l->built[kPcBody].record) g_drawn_as_pc.insert(g_drawn);
    auto dress = [&] {
        draw(body, matrix);
        if (body != rounded) return;
        for (const Built::Worn& worn : l->built[kRounded].worn) {
            const WearGear wear(rounded, worn.bones);
            if (wear.count) draw(worn.record, g_drawn ? PulledMatrix(matrix, g_drawn, kWornPull) : matrix);
        }
    };
    if (!g_on) {
        dress();
        return;
    }
    if (uint32_t undressed = Undressed(*l, pc)) {
        draw(undressed, matrix);
        return;
    }
    uint32_t character = g_drawn ? R32(g_drawn + kCharacter) : 0;
    bool armed = !character || G<int8_t>(character + kWeaponInHand) > kUnarmed;
    uint32_t gun = armed ? 0 : l->built[kHiddenGun].record;
    uint32_t bones = l->built[kGuardBones].record ? l->built[kGuardBones].record : l->built[kBones].record;
    if (!g_look || !bones) {
        dress();
        if (gun && g_look) draw(gun, PulledMatrix(matrix, g_drawn, kGunPull));
        return;
    }
    uint32_t colour[4], blend = R32(kBlendSet), reference = R32(kAlphaRefSet);
    for (uint32_t i = 0; i < 4; i++) colour[i] = G<uint8_t>(kColour + i);
    kernel::CallGuest(ctx, kSetColour, {colour[0], kBoneLight, kBoneLight, kBoneLight});
    draw(bones, matrix);
    if (gun) {
        kernel::CallGuest(ctx, kSetColour, {colour[0], kGunLight, kGunLight, kGunLight});
        draw(gun, matrix);
    }
    kernel::CallGuest(ctx, kSetColour, {uint32_t(float(colour[0]) * kSeeThrough), colour[1], colour[2], colour[3]});
    g_see_through = true;
    dress();
    g_see_through = false;
    const X86Context after = ctx;
    kernel::CallGuest(ctx, kSetColour, {colour[0], colour[1], colour[2], colour[3]});
    kernel::CallGuest(ctx, kSetBlend, {blend});
    kernel::CallGuest(ctx, kSetAlphaRef, {reference});
    ctx = after;
}

// every texture, vertex and index buffer let go: the bodies' with them
X86_EXTERN_FUNC(__imp__sub_000E7370);
X86_FUNC(sub_000E7370) {
    __imp__sub_000E7370(ctx, base);
    for (Loaded& l : g_meshes)
        for (Built& b : l.built) {
            b.vertex_buffer = b.index_buffer = b.shapes = 0;
            for (Built::Worn& worn : b.worn) worn.index_buffer = 0;
        }
    for (Picture& p : g_pictures) p.number = 0;
    game::ForgetMissionBuffers();
    game::ForgetPcGunBuffers();
    game::ForgetKnifeBuffers();
    game::ForgetPcPistolBuffers();
    game::ForgetCovertRifleBuffers();
    game::ForgetGlockBuffers();
    game::ForgetDataDriveBuffers();
    game::ForgetPhoneBuffers();
    game::ForgetChartTableBuffers();
    game::ForgetHoloTableBuffers();
    game::ForgetOfficeDeskBuffers();
    game::ForgetSubPenBuffers();
    game::ForgetControlRoomBuffers();
    game::ForgetSpaceLaserBuffers();
    game::ForgetCountdownScreenBuffers();
    game::ForgetBrokenBuffers();
    game::ForgetLorryDriverBuffers();
    game::ForgetDecryptorBuffers();
    game::ForgetWeaponBuffers();
    game::ForgetBombBuffers();
}

// the mesh and texture tables emptied for a level
X86_EXTERN_FUNC(__imp__sub_000E02E0);
X86_FUNC(sub_000E02E0) {
    game::FreePcGuns(ctx);
    game::FreeKnife(ctx);
    game::ForgetFragMesh();
    game::ForgetKnifeFights();
    game::FreePcPistol(ctx);
    game::FreeCovertRifle(ctx);
    game::FreeDataDrive(ctx);
    game::FreePhoneBody(ctx);
    game::FreeChartTable(ctx);
    game::FreeHoloTable(ctx);
    game::FreeOfficeDesks(ctx);
    game::FreeSubPen(ctx);
    game::FreeControlRoom(ctx);
    game::FreeSpaceLaser(ctx);
    game::FreeCountdownScreens(ctx);
    game::FreeBroken(ctx);
    game::ForgetMapMonitors();
    game::FreeLorryDriver(ctx);
    game::FreeDecryptorBody(ctx);
    game::FreeWeaponModels(ctx);
    game::FreeBombModels(ctx);
    game::StartGlock(ctx);
    game::ForgetFootprints();
    FreeBodies(ctx);
    game::FreeMissionBodies(ctx);
    __imp__sub_000E02E0(ctx, base);
}
