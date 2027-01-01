#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <numbers>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "common/options.h"
#include "common/save_keep.h"
#include "common/resources.h"
#include "common/ui_atlas.h"
#include "common/weapon_wheel.h"
#include "core/log.h"
#include "d3d/surfaces.h"
#include "game/laser_sight.h"
#include "game/auto_switch.h"
#include "game/bones.h"
#include "game/exploding_arrows.h"
#include "game/explosions.h"
#include "game/knife.h"
#include "game/weapon_sway.h"
#include "game/loadouts.h"
#include "game/pc_content.h"
#include "game/pc_guns.h"
#include "game/mp9_silencer.h"
#include "game/phone_gadget.h"
#include "game/fpsfixes/step.h"
#include "game/pc_model.h"
#include "game/scope_pictures.h"
#include "game/shaver.h"
#include "game/weapon_fixes.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// The PC version's guns in first person. A console weapon lends its record and the game runs its figure as ever; the
// figure's gun parts are not drawn, and the PC's gun is drawn where the figure stands. The figure's arms, which are the
// character's own, are put on the bones of the PC's hands; a file that doesn't say how has the PC's hands drawn instead.
// Which PC animation shows, and how far in, follows the console animation the figure plays, so reloads, weapon changes
// and shots keep the game's own timing. The mesh is skinned here each draw, into the next of a ring of vertex copies:
// the renderer reads the vertices after the draw is recorded.
// The FAMAS comes from the console's own disc, where it is only a gun on a stand. It is drawn part by part in place of
// the AIMS-20, which holds its magazine behind the grip as well, so its arms and animations are the console's.
// RetroWars's looks are drawn the same way for weapons that stay the game's in all else, by the setting WEAPON MODELS.
namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;
using pcmodel::Layout;
using pcmodel::Model;
using pcmodel::Reader;
using pcmodel::Word;

constexpr uint32_t kPlayerObjects = 0x1F6654;  // the players' objects, 4
constexpr uint32_t kPlayerCharacter = 0xB8;
constexpr uint32_t kPlayerController = 0xBC;
constexpr uint32_t kWeaponInHand = 0x52;     // signed byte, in the character
constexpr uint32_t kSpeed = 0x20;            // in the controller: metres on foot a 60th of a second
constexpr uint32_t kControllerHand = 0x778;  // the first-person figure
constexpr uint32_t kRounds = 0x15C;          // in the controller, by weapon: the clip's rounds a word
constexpr uint32_t kRoundsSize = 12;
constexpr uint32_t kObjectMatrix = 0x70;     // left, up, forward, position, 16 bytes apart
constexpr uint32_t kMatrixSize = 0x40;

// a figure's animation state, at +0x7C of its +0xB8
constexpr uint32_t kFigure = 0xB8;
constexpr uint32_t kFigureAnimation = 0x7C;
constexpr uint32_t kFigureRig = 0x74;
constexpr uint32_t kFigureParts = 0xA0;   // the objects it carries: the console gun
constexpr uint32_t kRigPartCount = 0x29;  // byte
constexpr uint32_t kAnimationId = 0x70;
constexpr uint32_t kAnimationFrame = 0x8C;  // float, from 1
constexpr uint32_t kAnimationSpeed = 0x94;  // float, in 60 frames a second
constexpr uint32_t kAnimationFrames = 0xAC;

// the figure's instance (bones.h): its arms are one mesh, a character's, which every weapon's skeleton starts with
constexpr uint32_t kInstance = 0x58;        // in the +0xB8
constexpr uint32_t kArmsMesh = 0x30;        // in the instance, the character's
constexpr uint32_t kSkeletons = 0x1D7578;
constexpr uint32_t kModelSkeleton = 0x2C;   // byte, in the model
constexpr uint32_t kSkeletonBones = 2;      // byte
constexpr uint32_t kArmBones = 37;          // the root, then 18 a side: upper arm, forearm, hand, the fingers
constexpr uint32_t kArmSide = 18;
constexpr uint32_t kLeftForearm = 2;
constexpr uint32_t kLeftSleeve = 37;        // after them, in every weapon's
constexpr uint32_t kModelRest = 0x24;       // in the model: a matrix a bone, its place the other way round
constexpr uint32_t kSkinMade = 8;           // in bones::kMade

constexpr uint32_t kGameState = 0x1F662C;
constexpr uint32_t kPaused = 0x29;  // byte

constexpr uint32_t kRecords = 0x18CFA0;
constexpr uint32_t kRecordSize = 0x10C;

constexpr uint32_t kRecordWorldMesh = 0x80;
constexpr uint32_t kRecordRange = 0x1C;  // float, metres
constexpr uint32_t kRecordStand = 0xE0;  // where its figure stands from the eyes
constexpr uint32_t kHandState = 0xD0;    // word, in the first-person figure
constexpr int16_t kThrowing = 12;        // a grenade leaves the hand

constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kFindResource = 0x6B610;  // (id), what it is loaded as or 0
constexpr uint32_t kFirstText = 0x1000820;   // past the game's texts and the fighters': a name and a short one each
constexpr uint32_t kExplosiveText = kFirstText - 1;  // the AW50F's rounds
constexpr uint32_t kTableSize = 0x800;

constexpr uint32_t kMeshes = 0x2A0E68;
constexpr uint32_t kTextures = 0x2ABE80;
constexpr uint32_t kVertexBuffers = 0x2DECEC;    // 0x24 apart, the data's address at +4
constexpr uint32_t kDrawMesh = 0xDDE50;

using pcmodel::kVertexSize;
constexpr uint32_t kCopies = 24;      // of the vertices: four players' draws over the frames the renderer may be behind

enum Role {
    kIdle, kIdle2, kIdle3, kFire,  // the second idle of RetroWars's is its walk, which is not played
    kReload, kReloadEmpty, kDraw, kHolster,
    kSpinUp, kSpinDown, kSpin,  // the minigun's barrels
    kRoles
};

struct Bone {
    float m[3][4];
};

// a bone of the console's first-person arms: the PC bone it goes with, and what takes a point from its joint to where
// that bone has it at rest
struct ArmBone {
    uint32_t bone;
    Bone fit;
};

using Pivot = std::array<float, 3>;

struct Sequence {
    uint32_t frames = 0;
    float rate = 0;
    std::vector<Bone> bones;  // a frame's together
};

struct SkinVertex {
    float at[3], normal[3], weight[4];
};

// what is the PC weapon's own in the record of the console weapon that lends itself
struct Traits {
    uint32_t like;  // the record it starts as: another mode of the same weapon may fit better
    const char* name;
    const char* brief;
    uint32_t mode;    // the text under the rounds
    float damage;
    float spread;
    uint32_t burst;
    uint16_t clip;
    uint32_t pause;  // between shots, in 60ths of a second; 0 as the console weapon's
    bool silenced = false;
    float reload = 0;  // seconds, 0 for the console weapon's
    float burst_spread = 0;  // of its second mode, three rounds at a time; 0 without one
    // RetroWars's alone
    float zoom = 1;          // as far as aiming goes, through its scope if it has one
    std::optional<game::ScopeStyle> scope = {};
    bool shells = false;     // loaded one by one, reload the seconds each takes
    float flash = 1;
    float blast = 0;         // metres around where a round hits
    float rocket = 0;        // metres it flies in a 60th of a second
    bool pistol_rounds = false;  // 9 mm, though it is like a rifle otherwise
    bool thrown = false;     // a grenade: its shot is the arm going back, its reload the throw
    std::array<float, 3> sight = {};  // the back of its scope from the eyes, left, up and ahead: raised to the eye before one looks through it
};

// from where the PC has a gun before the eyes to where the console's are: further aside, its muzzle turned in
struct Placing {
    float yaw, pitch;  // degrees, to the left and up, about the eyes
    float move[3];     // then left, up, forward
};

struct Gun {
    const wchar_t* file;
    uint32_t lender;  // the console weapon that lends itself in the multiplayer set, and its place there
    Traits traits;
    Placing placing;
    bool spins = false;
    bool dark = false;    // its pictures are too dark beside the console's guns
    float idle = 1;       // how much of its idle movement is kept
    bool in_parts = false;  // what it has in hand stands in for parts of the console's
    float world_size = 1;   // its figure in others' hands and on the ground is drawn this much of the file's
    float world_shift[3] = {};  // and moved by this, in the console figure's own measure
    uint32_t record = 0;  // the weapon it is now, 0 while not in play
    float stand[3] = {};  // where its figure stands from the eyes, at rest
    bool read = false, good = false;
    Model held, world;  // in the player's hands, and in others' or on the ground
    Model magazine;     // of one in parts, whose gun in hand is without it
    Model slide;        // and its cocking handle, the last group of the gun in hand as well; none in an older file. A rifle's bolt
    Model cap;          // what is behind that bolt, which goes back with it but does not turn
    std::vector<SkinVertex> vertices;
    std::vector<uint8_t> vertex_bones;  // 4 each
    struct Point {
        uint32_t bone;
        float at[3];
    } muzzle{}, shells{};  // where the flash and the spent shells come from, at rest
    uint32_t bones = 0;
    Sequence sequences[kRoles];
    std::vector<Pivot> pivots;  // of each bone at rest: the wrist of its hand, the right one's for the gun
    std::vector<ArmBone> arms;  // the console arms' bones, in their order; none if the file hasn't them
    uint32_t own_groups = 0;    // of the mesh in hand: the gun's, with the PC's sleeves and hands after them
    uint32_t copy = 0;
    uint32_t world_mesh = 0;  // the number of the console mesh its own stands in for
    uint32_t resource = 0;    // ours, while it is in a spare record
};

constexpr uint32_t kAuto = 0x5000006;  // text
constexpr uint32_t kUntilReleased = 0x3E7;
constexpr uint32_t kSemi = 0x500000E;
using Scope = game::ScopeStyle;
struct Extra {
    float reload = 2.667f, zoom = 1;
    std::optional<Scope> scope = {};
    float blast = 0, rocket = 0;
    bool shells = false;
    float flash = 0.3f;  // of the rifles' own flash, which is too large on guns held closer
    std::array<float, 3> sight = {};
    bool pistol_rounds = false;
};
// one that is not automatic has the text of the weapon it is like, a pistol's its own
Gun Retro(const wchar_t* file, uint32_t lender, uint32_t like, const char* name, float damage, float spread, uint32_t pause,
          uint16_t clip, const Extra& extra = {}) {
    const bool automatic = like == 0x19;
    const uint32_t mode = automatic ? kAuto : like == 0x0E || name == std::string_view("Dragunov SVD") ? kSemi : 0;
    Traits t{like, name, name, mode, damage, spread, automatic ? kUntilReleased : 1, clip, pause, false, extra.reload};
    t.zoom = extra.zoom, t.scope = extra.scope, t.shells = extra.shells, t.blast = extra.blast, t.rocket = extra.rocket, t.flash = extra.flash, t.sight = extra.sight, t.pistol_rounds = extra.pistol_rounds;
    return {file, lender, t};
}
Gun Look(const wchar_t* file, const char* name, bool thrown = false, bool in_parts = false) {
    Traits t{};
    t.name = t.brief = name, t.thrown = thrown;
    Gun gun{file, 0, t};
    gun.in_parts = in_parts;
    return gun;
}
constexpr float kSmallFlash = 0.22f;
constexpr std::wstring_view kGrappleFile = L"grapple.pcg";  // ours (tools/gadgets), beside the match knife
constexpr float kMinigunReload = 6;  // s, not 2.5; its sound is made for that
Gun g_guns[] = {
    {L"p90.pcg", 0x14, {0x15, "P90", "P90", kAuto, 3.5f, 18.0f, kUntilReleased, 50, 4},
     {3, 1, {-0.03f, -0.01f, 0.03f}}, false, true, 0.2f, false, 0.8f, {0, -0.055f, 0}},
    {L"mp9s.pcg", 0x12, {0x12, "Ruger MP9 Silenced", "Ruger MP9 Silenced", kAuto, 2.0f, 10.0f, kUntilReleased, 32, 5, true},
     {1, -1, {-0.12f, 0.02f, -0.01f}}, false, false, 1, false, 0.8f},
    {L"minigun.pcg", 0x19, {0x19, "Minigun", "Minigun", kAuto, 3.5f, 24.0f, kUntilReleased, 100, 3, false, kMinigunReload},
     {4, 1, {-0.05f, -0.02f, 0}}, true, false, 1, false, 1, {0, 0.07f, 0}},
    {L"famas.pcg", 0x16, {0x19, "FAMAS", "FAMAS", kAuto, 4.0f, 10.0f, kUntilReleased, 25, 4, false, 0, 6.0f},
     {}, false, false, 1, true},
    // RetroWars's, which tools/retrowars has put before the eyes already. In the order of GUNS in retro_guns.py
    Retro(L"rw_ak47.pcg", 0x16, 0x19, "AK-47", 4.5f, 12, 6, 30),
    Retro(L"rw_m4a1.pcg", 0x16, 0x19, "M4A1", 3.75f, 9, 5, 30),
    Retro(L"rw_g36c.pcg", 0x16, 0x19, "G36C", 3.5f, 11, 5, 30),
    Retro(L"rw_mp5.pcg", 0x12, 0x19, "MP5", 3.0f, 9, 5, 30, {.flash = kSmallFlash, .pistol_rounds = true}),
    Retro(L"rw_mp7.pcg", 0x12, 0x19, "MP7", 2.75f, 10, 4, 40, {.flash = kSmallFlash, .pistol_rounds = true}),
    Retro(L"rw_tmp9.pcg", 0x12, 0x19, "TMP9", 2.25f, 13, 4, 30, {.flash = kSmallFlash, .pistol_rounds = true}),
    Retro(L"rw_winchester.pcg", 0x1C, 0x1C, "Winchester 1300", 3.5f, 58, 50, 8, {.reload = 0.5f, .shells = true}),
    Retro(L"rw_colt.pcg", 0x0E, 0x0E, "Colt", 3.5f, 12, 12, 7, {.flash = 0.6f}),  // held closer than the other pistols: as large as theirs
    Retro(L"rw_m249.pcg", 0x16, 0x19, "M249", 3.0f, 20, 4, 100, {.reload = 3.333f}),
    Retro(L"rw_aug.pcg", 0x16, 0x19, "AUG", 4.0f, 9, 5, 30, {.zoom = 3, .scope = Scope::Aug}),
    Retro(L"rw_l85a1.pcg", 0x16, 0x19, "L85A1", 4.0f, 8, 6, 30, {.zoom = 4, .scope = Scope::L85a1}),
    Retro(L"rw_tar21.pcg", 0x16, 0x19, "TAR-21", 3.75f, 10, 5, 30, {.zoom = 2, .scope = Scope::Tar21}),
    Retro(L"rw_dragunov.pcg", 0x24, 0x1E, "Dragunov SVD", 22, 40, 22, 10, {.zoom = 7, .scope = Scope::Dragunov, .sight = {-0.087f, -0.019f, 0.116f}}),
    Retro(L"rw_aw50f.pcg", 0x1E, 0x1F, "AW50F", 256, 100, 120, 5, {.zoom = 12, .scope = Scope::Aw50f, .blast = 0.55f, .sight = {-0.093f, -0.004f, 0.190f}}),
    Retro(L"rw_rpg7.pcg", 0x2E, 0x2F, "RPG-7", 100, 6, 60, 1, {.reload = 3.333f, .zoom = 4, .scope = Scope::Rpg7, .rocket = 1.0f, .sight = {-0.110f, -0.005f, 0.209f}}),
    Retro(L"rw_xm8.pcg", 0x16, 0x19, "XM8", 3.5f, 8.5f, 5, 30, {.zoom = 3, .scope = Scope::Xm8}),
    // the looks, never lent a record. In the order of LOOKS there
    Look(L"rw_deagle.pcg", "Desert Eagle"),
    Look(L"rw_famas.pcg", "FAMAS"),
    Look(L"rw_p90.pcg", "P90"),
    Look(L"rw_aiaw.pcg", "AI AW", false, true),  // on the arms and animations of the rifle it stands in for
    Look(L"rw_k400.pcg", "K400", true),
    Look(L"rw_smoke.pcg", "Smoke Grenade", true),
    Look(L"rw_flash.pcg", "Flashbang", true),
    Look(L"rw_knife.pcg", "Knife"),  // the M7's animations with the matches' knife; optional, an import before it has none
    Look(kGrappleFile.data(), "Grapple"),  // the grapple of the missions and the matches, which was the phone
};
constexpr size_t kGuns = game::kAllGuns, kLooks = std::size(g_guns) - kGuns;
enum LookOf { kLookDeagle, kLookFamas, kLookP90, kLookAiAw, kLookK400, kLookSmoke, kLookFlash, kLookKnife, kLookGrapple, kLookNone };
static_assert(kLooks == kLookNone);
bool IsLook(const Gun& gun) { return &gun >= g_guns + kGuns; }
// for a gun whose own lender is in the match as itself: loaded in every match, and enough for any set and Gun Game
constexpr uint32_t kOtherLenders[] = {0x16, 0x0E, 0x10, 0x1C, 0x14, 0x12, 0x1E, 0x24};
// the FAMAS needs one with a second mode right after it
constexpr uint32_t kTwoModeLenders[] = {0x16, 0x0E, 0x1C, 0x12, 0x14, 0x1E};
// and for those that these are not enough for, which RetroWars's Gun Game and full loadouts have: records of weapons
// no match has beside them, enough with the others for every gun a match can ask for. They come without a mesh of their own to tell them by, so a gun in one has a resource and a slot of ours.
// The last of all, the missions' Korsakov K5 with its sleeping darts: what the game's tables by weapon say of it is of a
// weapon that does not hurt, so a gun in it borrows its lender's bytes there (LikeLender).
constexpr uint32_t kSleepRecord = 0x43;
constexpr uint32_t kSpareRecords[] = {0x19, 0x22, 0x20, 0x28, 0x26, 0x0C, 0x08, 0x04, 0x02, 0x0A,
                                      0x0F, 0x23, 0x21, 0x29, 0x27, 0x25, 0x09, 0x05, 0x0D, kSleepRecord};
// before the last two, a pistol no match has: second modes, each free while no weapon in the match has it, as a lent record has no other mode. Every
// gun there is beside the console's own takes them (the mixed Gun Game).
constexpr uint32_t kSecondModes[] = {0x0F, 0x23, 0x21, 0x29, 0x27, 0x25, 0x09, 0x05};
bool IsSecondMode(uint32_t record) { return std::ranges::find(kSecondModes, record) != std::end(kSecondModes); }
constexpr uint32_t kTwoModeSpares[] = {0x22, 0x20, 0x28, 0x26, 0x0A, 0x08, 0x04, 0x02};
// A rocket flies only from a launcher's record: the game tells one by its number, 0x2C to 0x31, as it is fired (0x23E63),
// and gives any other round a girth, with which the rocket met its own shooter or the ground at once. The last launcher is a
// mission's alone.
constexpr uint32_t kRocketSpares[] = {0x30};
bool IsSpare(uint32_t record) {
    return std::ranges::find(kSpareRecords, record) != std::end(kSpareRecords) || std::ranges::find(kRocketSpares, record) != std::end(kRocketSpares);
}
constexpr uint32_t kSpareMesh = 0x02000F80;  // the first gun's resource, and the others' after it
constexpr uint32_t kSpareSlot = 0x7C0;       // and their slots of the mesh table, far past a level's

// The guns in the missions: each a weapon of its own beside the console's, in a record the game never hands out there. It
// lends the figure, animations and ammunition of a gun the level has loaded.
struct Lender {
    uint32_t weapon;
    uint32_t mesh;  // the weapon whose mesh the level has for it
};
constexpr Lender kP90Lenders[] = {{0x15, 0x15}, {0x15, 0x14}, {0x12, 0x12}, {0x16, 0x16}, {0x19, 0x19}};
constexpr Lender kMacLenders[] = {{0x12, 0x12}};
constexpr Lender kMinigunLenders[] = {{0x15, 0x15}, {0x15, 0x14}};
constexpr Lender kFamasLenders[] = {{0x19, 0x19}};  // held as the AIMS-20 (mission_hands.h)
// the levels one lies in, and those after them where the player may still have it
constexpr uint32_t kDoubleCross[] = {0x07000001, 0x07000002, 0x07000003, 0x07000004};
constexpr uint32_t kCountdown[] = {0x07000016};
constexpr uint32_t kPhoenixFire[] = {0x07000012, 0x0700004A, 0x07000013};

constexpr uint8_t k9mm = 2, kRifle = 5;  // kinds of ammunition
struct Mission {
    uint32_t record;
    std::span<const Lender> lenders;
    std::span<const uint32_t> levels;  // none: wherever it can be
    uint8_t ammo;  // the P90's: whose rounds in the corner of the screen are enough for its clip
} constexpr kMissions[] = {
    // a Kowloon with a double magazine, which no mission has. Never 0x44, the Korsakov K5 of who earned its upgrade
    // (0xB9BF0): it turned into this gun on the way into a part that has it.
    {0x0D, kP90Lenders, {}, k9mm},
    {0x46, kMacLenders, kDoubleCross, k9mm},
    {0x46, kMinigunLenders, kCountdown, kRifle},  // never in a level with the MAC-10
    {0x22, kFamasLenders, kPhoenixFire, kRifle},  // a sniper rifle's two, which Phoenix Fire hasn't
};
static_assert(std::size(kMissions) == game::kPcGuns);
constexpr size_t kP90 = 0;
constexpr uint32_t kMissionMesh = 0x02000FF0;  // the first gun's resource, and the others' after it
constexpr uint32_t kMissionSlot = 0x7F0;       // and their slots of the mesh table, far past a level's
constexpr uint32_t kResourceSize = 0x60;
struct InMission {
    uint32_t lender = 0;    // 0 while it is not in the level
    uint32_t resource = 0;  // the lender's mesh resource, with our mesh
} g_mission[game::kPcGuns];
uint32_t g_rounds = 0;       // the P90's sheet of rounds, once it was in hand in the level
uint32_t g_game_rounds = 0;  // the one it is made from

// what a player's hands show
struct Hands {
    const Gun* gun = nullptr;
    Role role = kIdle;
    std::vector<Bone> pose, from;
    float walks = 0;  // 1 on the way, 0 standing
    float since = 0;  // seconds in this animation
    float step = 0;   // and since the frame before
    float part = 0;   // of the figure's done
    float raised = 0;  // to the eye, 1 as its scope is looked through
    float spin = 0;   // the minigun's barrels, 1 at full speed
    float turned = 0;  // and their angle, radians
    bool trigger = false;
    int rounds = 0;  // in the clip
    int slash = 0;   // the knife's: which of its three slashes, each strike the next
    Role shown = kIdle;            // and which of its animations is shown,
    float mixing = 1;              // seconds since that changed or a slash began,
    std::vector<Bone> mixed;       // and the pose it goes on from
    float drawn = 0;               // seconds since it was taken out
    bool fresh = false;  // its first frame, on which the game's figure is still the last weapon's: nothing shown
    std::chrono::steady_clock::time_point last;
};
Hands g_hands[4];

bool g_active = false;  // in the match
bool g_triggers[4] = {};  // the players' held down
bool InPlay() { return g_active || game::MissionGuns(); }

enum class Part { kOwn, kGun, kMagazine, kNone, kBolt };

struct Drawing {
    Gun* gun = nullptr;
    uint32_t figure = 0, player = 0;
    bool drawn = false, inside = false;
    bool arms = false;  // the figure's own arms are drawn, on the PC's bones
} g_drawing;

// a part of the rifle look waiting for its case
struct Waiting {
    Part part;
    uint32_t item, mesh, own;
    bones::M at;  // as the console has it
};

void Place(const Placing& p, Bone& bone) {
    constexpr float kDegrees = 57.29578f;
    float cy = std::cos(p.yaw / kDegrees), sy = std::sin(p.yaw / kDegrees);
    float cp = std::cos(p.pitch / kDegrees), sp = std::sin(p.pitch / kDegrees);
    const float turn[3][3] = {{cy, -sy * sp, sy * cp}, {0, cp, sp}, {-sy, -cy * sp, cy * cp}};
    const Bone own = bone;
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 4; c++)
            bone.m[r][c] = turn[r][0] * own.m[0][c] + turn[r][1] * own.m[1][c] + turn[r][2] * own.m[2][c] +
                           (c == 3 ? p.move[r] : 0);
}

// DXT1 pictures made lighter, the dark most of all, but for a red light
void Lighten(std::vector<uint8_t>& dxt) {
    constexpr float kLift = 1.0f;
    auto lighter = [](uint16_t c) {
        float v[3] = {float(c >> 11) / 31, float(c >> 5 & 63) / 63, float(c & 31) / 31};
        float red = std::clamp((v[0] - std::max(v[1], v[2]) - 0.12f) * 3, 0.0f, 1.0f);
        for (float& x : v) x = std::min(x * (1 + kLift * (1 - x) * (1 - x) * (1 - red)), 1.0f);
        return uint16_t(std::lround(v[0] * 31) << 11 | std::lround(v[1] * 63) << 5 | std::lround(v[2] * 31));
    };
    for (size_t at = 0; at + 8 <= dxt.size(); at += 8) {
        uint16_t c[2];
        uint32_t texels;
        std::memcpy(c, &dxt[at], 4), std::memcpy(&texels, &dxt[at + 4], 4);
        bool four = c[0] > c[1];  // colours between the two, or three and a clear one
        c[0] = lighter(c[0]), c[1] = lighter(c[1]);
        if (four && c[0] == c[1]) texels = 0;
        if (four != (c[0] > c[1]) && c[0] != c[1]) {
            std::swap(c[0], c[1]);
            // the first two trade places, and with four the two between them as well
            texels ^= four ? 0x55555555 : ~(texels >> 1) & 0x55555555;
        }
        std::memcpy(&dxt[at], c, 4), std::memcpy(&dxt[at + 4], &texels, 4);
    }
}

// how much of it is strong red
size_t Reds(const std::vector<uint8_t>& dxt) {
    size_t reds = 0;
    for (size_t at = 0; at + 8 <= dxt.size(); at += 8) {
        uint16_t c;
        std::memcpy(&c, &dxt[at], 2);
        reds += (c >> 11) > 18 && (c >> 11) > 2 * std::max(c >> 6 & 31, c & 31);
    }
    return reds;
}

// "PCG3"; the model in hand; its vertices' count, places at rest and weights, and bones; the bone and place of the
// muzzle and of the spent shells; the bone count, the animation count and each: frames, frames a second, every bone's
// matrix by frame, from the place at rest; the model for others' hands and the ground. Then, if it has them, "ARMS", how
// many of the first model's groups are the gun, and the console arms' bones. One in parts has only its models: the gun
// in hand without its magazine, the magazine, the whole and, by itself, the cocking handle; or the bolt and what is
// behind it, then the icon.
void ReadIcon(Reader& r, const Gun& gun) {
    constexpr uint32_t kIcon = 0x4E4F4349;
    constexpr int kIconWidth = 128, kIconHeight = 64;
    if (!gun.good || r.b.size() - r.p < 4 + kIconWidth * kIconHeight / 2 || r.Word() != kIcon) return;
    std::vector<uint8_t> mask;  // 4 bits a pixel, the high ones first
    r.Many(mask, kIconWidth * kIconHeight / 2);
    ui::Picture picture{wheel::GunIcon(int(&gun - g_guns)), kIconWidth, kIconHeight, {}, float(kIconHeight)};
    for (uint8_t two : mask)
        for (uint32_t cover : {two >> 4, two & 15}) picture.bgra.push_back(cover * 17 << 24 | 0xFFFFFF);
    ui::AddPicture(std::move(picture));
}

// the glass of its scope, on one of its pictures; or, for the Desert Eagle, the steel
void AddScope(const Gun& gun) {
    struct {
        std::wstring_view file;
        size_t picture;
        gpu::surfaces::Kind kind;
    } constexpr kScopes[] = {{L"rw_aiaw.pcg", 1, gpu::surfaces::Kind::LensAiAw},
                             {L"rw_aw50f.pcg", 0, gpu::surfaces::Kind::LensAw50f},
                             {L"rw_dragunov.pcg", 0, gpu::surfaces::Kind::LensDragunov},
                             {L"rw_aug.pcg", 0, gpu::surfaces::Kind::LensAug},
                             {L"rw_l85a1.pcg", 2, gpu::surfaces::Kind::LensL85a1},
                             {L"rw_tar21.pcg", 0, gpu::surfaces::Kind::LensTar21},
                             {L"rw_xm8.pcg", 0, gpu::surfaces::Kind::LensXm8},
                             {L"rw_rpg7.pcg", 1, gpu::surfaces::Kind::LensRpg7},
                             {L"rw_p90.pcg", 1, gpu::surfaces::Kind::LensRwP90},
                             {kGrappleFile, 0, gpu::surfaces::Kind::LensGrapple},
                             {L"rw_deagle.pcg", 0, gpu::surfaces::Kind::SteelRwEagle}};  // not a scope: its steel (his ask)
    for (const auto& scope : kScopes) {
        if (!gun.good || gun.file != scope.file || scope.picture >= gun.held.textures.size()) continue;
        const pcmodel::Texture& t = gun.held.textures[scope.picture];
        gpu::surfaces::Add(scope.kind, t.width, t.height, t.dxt.data());
    }
}

void Read(Gun& gun) {
    gun.read = true;
    // the grapple gun is ours: with our other models, beside the game
    std::ifstream in((gun.file == kGrappleFile ? game::Resource("models") : game::Resource("xray")) / gun.file, std::ios::binary);
    if (!in) return;
    Reader r;
    r.b.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    if (r.Word() != 0x33474350) return;
    if (!pcmodel::ReadModel(r, gun.held)) return;
    if (gun.in_parts && IsLook(gun)) {
        gun.good = pcmodel::ReadModel(r, gun.magazine) && pcmodel::ReadModel(r, gun.world) && pcmodel::ReadModel(r, gun.slide) &&
                   pcmodel::ReadModel(r, gun.cap);
        ReadIcon(r, gun);
        AddScope(gun);
        LOGR("pc guns: %ls %s", gun.file, gun.good ? "read" : "is not a gun for this version");
        return;
    }
    if (gun.in_parts) {
        gun.good = pcmodel::ReadModel(r, gun.magazine) && pcmodel::ReadModel(r, gun.world);
        if (gun.good) {
            const pcmodel::Texture& body = gun.held.textures.front();  // the file has it first
            gpu::surfaces::Add(gpu::surfaces::Kind::SteelHeldFamas, body.width, body.height, body.dxt.data());
            if (r.p < r.b.size() && !pcmodel::ReadModel(r, gun.slide)) gun.slide = {};
            if (size_t count = gun.held.textures.size(); !gun.slide.textures.empty() && count > 1) {
                const pcmodel::Texture& sight = gun.held.textures[count - 2];  // before the cocking handle's, the last
                gpu::surfaces::Add(gpu::surfaces::Kind::SteelSight, sight.width, sight.height, sight.dxt.data());
            }
        }
        LOGR("pc guns: %ls %s", gun.file, gun.good ? "read" : "is not a gun for this version");
        return;
    }
    uint32_t count = r.Word();
    r.Many(gun.vertices, count);
    r.Many(gun.vertex_bones, size_t(count) * 4);
    r.Take(&gun.muzzle, sizeof gun.muzzle);
    r.Take(&gun.shells, sizeof gun.shells);
    gun.bones = r.Word();
    uint32_t sequences = r.Word();
    bool whole = sequences == kRoles;
    for (uint32_t q = 0; r.ok && whole && q < kRoles; q++) {
        Sequence& seq = gun.sequences[q];
        seq.frames = r.Word();
        r.Take(&seq.rate, 4);
        r.Many(seq.bones, size_t(seq.frames) * gun.bones);
        whole = seq.frames > 1;
        for (Bone& bone : seq.bones) Place(gun.placing, bone);
        if (q > kIdle3 || gun.idle == 1) continue;
        for (size_t i = gun.bones; i < seq.bones.size(); i++)
            for (int row = 0; row < 3; row++)
                for (int c = 0; c < 4; c++) {
                    float rest = seq.bones[i % gun.bones].m[row][c], &at = seq.bones[i].m[row][c];
                    at = rest + (at - rest) * gun.idle;
                }
    }
    bool bones = gun.muzzle.bone < gun.bones && gun.shells.bone < gun.bones &&
                 std::all_of(gun.vertex_bones.begin(), gun.vertex_bones.end(), [&](uint8_t b) { return b < gun.bones; });
    gun.good = whole && bones && count == Word(gun.held, 8) && pcmodel::ReadModel(r, gun.world);
    constexpr uint32_t kArms = 0x534D5241;
    if (gun.good && r.b.size() - r.p >= 12 && r.Word() == kArms) {
        gun.own_groups = r.Word();
        r.Many(gun.arms, r.Word());
        bool fits = r.ok && gun.arms.size() == kArmBones && gun.own_groups && gun.own_groups <= Word(gun.held, 16) &&
                    std::all_of(gun.arms.begin(), gun.arms.end(), [&](const ArmBone& a) { return a.bone < gun.bones; });
        if (!fits) gun.arms.clear();
    }
    gun.pivots.assign(gun.bones, {});
    if (!gun.arms.empty()) {
        auto wrist = [&](uint32_t side) {
            const auto& fit = gun.arms[side + 3].fit.m;
            return Pivot{fit[0][3], fit[1][3], fit[2][3]};
        };
        gun.pivots.assign(gun.bones, wrist(kArmSide));
        for (uint32_t i = 1; i <= kArmSide; i++) gun.pivots[gun.arms[i].bone] = wrist(0);
    }
    ReadIcon(r, gun);
    AddScope(gun);
    if (gun.good && gun.dark) {
        // the sleeves and hands come after the gun
        size_t own = gun.own_groups ? gun.own_groups : gun.held.textures.size();
        for (size_t i = 0; i < std::min(own, gun.held.textures.size()); i++) Lighten(gun.held.textures[i].dxt);
        auto sight = std::max_element(gun.held.textures.begin(), gun.held.textures.begin() + std::min(own, gun.held.textures.size()),
                                      [](const auto& a, const auto& b) { return Reds(a.dxt) < Reds(b.dxt); });
        if (Reds(sight->dxt) && sight->dxt.size() >= size_t(sight->width) * sight->height / 2)
            gpu::surfaces::Add(gpu::surfaces::Kind::LensP90, sight->width, sight->height, sight->dxt.data());
        for (pcmodel::Texture& t : gun.world.textures) Lighten(t.dxt);
    }
    LOGR("pc guns: %ls %s", gun.file, gun.good ? "read" : "is not a gun for this version");
}

Role RoleOf(uint32_t record, uint32_t animation) {
    struct {
        uint32_t field;
        Role role;
    } const known[] = {{0xA4, kReload}, {0xB0, kFire},  {0xB4, kFire}, {0xC0, kDraw},
                       {0xC4, kHolster}, {0xC8, kIdle2}, {0xCC, kIdle3}};
    if (!animation) return kIdle;
    for (const auto& k : known)
        if (R32(record + k.field) == animation) return k.role;
    return kIdle;
}

// The two mixed, w of b, about a place that goes straight. Their turns are mixed as turns: a mean of the matrices of two far apart is squashed, and a hand
// with it, as in the reloads that go far and back.
Bone Mix(const Bone& a, const Bone& b, float w, const Pivot& about) {
    Bone out;
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 4; c++) out.m[r][c] = a.m[r][c] * (1 - w) + b.m[r][c] * w;
    float trace = 0;  // of the turn from a to b, 1 + 2 cos
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++) trace += a.m[r][c] * b.m[r][c];
    constexpr float kNear = 2.98f;
    auto turns = [](const Bone& bone) {  // a part put out of sight has no size
        float all = 0;
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 3; c++) all += bone.m[r][c] * bone.m[r][c];
        return std::abs(all - 3) < 0.3f;
    };
    if (turns(a) != turns(b)) return w < 0.5f ? a : b;
    if (w <= 0 || w >= 1 || trace > kNear || !turns(a)) return out;
    auto turn = [](const Bone& bone, float (&q)[4]) {
        const auto& m = bone.m;
        const float four[4] = {1 + m[0][0] + m[1][1] + m[2][2], 1 + m[0][0] - m[1][1] - m[2][2],
                               1 - m[0][0] + m[1][1] - m[2][2], 1 - m[0][0] - m[1][1] + m[2][2]};
        const int most = int(std::max_element(four, four + 4) - four);
        const float x = m[2][1] - m[1][2], y = m[0][2] - m[2][0], z = m[1][0] - m[0][1];
        const float xy = m[1][0] + m[0][1], xz = m[0][2] + m[2][0], yz = m[2][1] + m[1][2];
        const float rows[4][4] = {{four[0], x, y, z}, {x, four[1], xy, xz}, {y, xy, four[2], yz}, {z, xz, yz, four[3]}};
        const float size = 0.5f / std::sqrt(std::max(four[most], 1e-6f));
        for (int i = 0; i < 4; i++) q[i] = rows[most][i] * size;
    };
    float qa[4], qb[4], q[4], dot = 0, size = 0;
    turn(a, qa), turn(b, qb);
    for (int i = 0; i < 4; i++) dot += qa[i] * qb[i];
    for (int i = 0; i < 4; i++) q[i] = qa[i] * (1 - w) + qb[i] * (dot < 0 ? -w : w), size += q[i] * q[i];
    size = 1 / std::sqrt(std::max(size, 1e-9f));
    for (float& v : q) v *= size;
    const float s = q[0], x = q[1], y = q[2], z = q[3];
    const float m[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y - s * z), 2 * (x * z + s * y)},
                           {2 * (x * y + s * z), 1 - 2 * (x * x + z * z), 2 * (y * z - s * x)},
                           {2 * (x * z - s * y), 2 * (y * z + s * x), 1 - 2 * (x * x + y * y)}};
    for (int r = 0; r < 3; r++) {
        float place = out.m[r][3];
        for (int c = 0; c < 3; c++) place += (a.m[r][c] * (1 - w) + b.m[r][c] * w - m[r][c]) * about[size_t(c)];
        std::copy_n(m[r], 3, out.m[r]);
        out.m[r][3] = place;
    }
    return out;
}

Bone Then(const Bone& a, const Bone& b) {  // a, then b
    Bone out;
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 4; c++)
            out.m[r][c] = b.m[r][0] * a.m[0][c] + b.m[r][1] * a.m[1][c] + b.m[r][2] * a.m[2][c] + (c == 3 ? b.m[r][3] : 0);
    return out;
}

Bone Back(const Bone& a) {  // of one that only turns and moves
    Bone out;
    for (int r = 0; r < 3; r++) {
        out.m[r][3] = 0;
        for (int c = 0; c < 3; c++) out.m[r][c] = a.m[c][r], out.m[r][3] -= a.m[c][r] * a.m[c][3];
    }
    return out;
}

// Every bone of the two. The fingers are mixed as their hand has them, or some would turn over the other way than it.
void MixAll(const Gun& gun, const Bone* a, const Bone* b, float w, Bone* out) {
    std::array<uint32_t, 2> hands{};
    std::vector<uint8_t> of(gun.bones, 0);  // 1 and 2: the left and the right arm's
    if (!gun.arms.empty())
        for (uint32_t side : {0u, 1u}) {
            hands[side] = gun.arms[side * kArmSide + 3].bone;
            for (uint32_t i = 1; i <= kArmSide; i++) of[gun.arms[side * kArmSide + i].bone] = uint8_t(side + 1);
        }
    std::array<Bone, 2> back_a, back_b, now;
    for (uint32_t side = 0; !gun.arms.empty() && side < 2; side++) {
        const uint32_t hand = hands[side];
        back_a[side] = Back(a[hand]), back_b[side] = Back(b[hand]);
        now[side] = Mix(a[hand], b[hand], w, gun.pivots[hand]);
    }
    for (uint32_t i = 0; i < gun.bones; i++) {
        if (const uint32_t side = of[i] - 1u; side < 2)
            out[i] = Then(Mix(Then(a[i], back_a[side]), Then(b[i], back_b[side]), w, gun.pivots[i]), now[side]);
        else out[i] = Mix(a[i], b[i], w, gun.pivots[i]);
    }
}

void Pose(const Gun& gun, const Sequence& seq, float part, std::vector<Bone>& out) {
    float at = std::clamp(part, 0.0f, 1.0f) * float(seq.frames - 1);
    uint32_t a = uint32_t(at), b = std::min(a + 1, seq.frames - 1);
    float w = at - float(a);
    out.resize(gun.bones);
    const Bone *pa = &seq.bones[size_t(a) * gun.bones], *pb = &seq.bones[size_t(b) * gun.bones];
    MixAll(gun, pa, pb, w, out.data());
}

uint32_t PlayerOf(uint32_t figure);
constexpr uint32_t kViews = 0x1F661C;    // the players'
constexpr uint32_t kViewWorld = 0x108;  // the camera, as an object's matrix

constexpr float kSpinUpTime = game::kSpinUpSeconds;
constexpr float kSpinDownTime = 1.17f;
constexpr float kSlashLonger = 1.1f, kSlashEase = 1.5f;  // the knife's slashes: than RetroWars's, how fast they start
constexpr float kBlend = 0.12f;  // seconds from one animation to the next

// The barrels of a gun that spins, on a bone of their own, at the angle they have come to. The PC's animations each turn
// them at a speed of their own, slower in the shooting than in the ones round it.
void TurnBarrels(const Hands& hands, const Gun& gun, std::vector<Bone>& pose) {
    constexpr uint32_t kBody = 0, kBarrels = 3;
    const Sequence& spin = gun.sequences[kSpin];
    if (spin.frames < 2 || gun.bones <= kBarrels) return;
    const Bone* rest = spin.bones.data();
    const Bone by = Then(Back(rest[kBarrels]), rest[gun.bones + kBarrels]);  // a frame's turn, about the way they point
    const auto& m = by.m;
    const bones::V twice = {m[2][1] - m[1][2], m[0][2] - m[2][0], m[1][0] - m[0][1]}, moved = {m[0][3], m[1][3], m[2][3]};
    const float sine = bones::Length(twice) / 2, cosine = (m[0][0] + m[1][1] + m[2][2] - 1) / 2;
    if (sine < 1e-4f) return;
    const bones::V axis = twice * (0.5f / sine);
    const bones::V middle = (moved + bones::Cross(axis, moved) * ((1 + cosine) / sine)) * 0.5f;  // on the line it turns about
    const float c = std::cos(hands.turned), d = std::sin(hands.turned);
    Bone turn;
    const bones::V sides[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, middle * -1.0f};
    for (int i = 0; i < 4; i++) {
        bones::V to = sides[i] * c + bones::Cross(axis, sides[i]) * d + axis * (bones::Dot(axis, sides[i]) * (1 - c));
        if (i == 3) to = to + middle;
        turn.m[0][i] = to.x, turn.m[1][i] = to.y, turn.m[2][i] = to.z;
    }
    pose[kBarrels] = Then(Then(Then(rest[kBarrels], turn), Back(rest[kBody])), pose[kBody]);
}

// the hands as the figure's animation has them now
void Follow(Hands& hands, const Gun& gun, uint32_t record, uint32_t figure, int rounds, float speed) {
    constexpr float kWalks = 0.015f;  // metres a 60th of a second
    const bool retro = size_t(&gun - g_guns) >= game::kPcGuns;
    uint32_t body = R32(figure + kFigure), animation = body ? R32(body + kFigureAnimation) : 0;
    Role role = animation ? RoleOf(record, R32(animation + kAnimationId)) : kIdle;
    if (gun.traits.thrown && role == kFire && G<int16_t>(figure + kHandState) == kThrowing) role = kReload;
    if (gun.traits.shells && animation) {  // the hand goes for the first shell, and back after the last
        constexpr int16_t kStarts = 5, kEnds = 7;
        int16_t state = G<int16_t>(figure + kHandState);
        if (state == kStarts) role = kSpinUp;
        if (state == kEnds) role = kSpinDown;
    }
    float part = 0;
    if (animation) {
        float frames = float(G<uint16_t>(animation + kAnimationFrames));
        if (frames > 1) part = (G<float>(animation + kAnimationFrame) - 1) / (frames - 1);
    }
    constexpr uint32_t kToScope = 0xB8;
    const uint32_t raising = R32(record + kToScope);  // back down it plays backwards
    hands.raised = animation && raising && R32(animation + kAnimationId) == raising ? std::clamp(part, 0.0f, 1.0f) : 0;
    // the console figure is still when idle; the PC's breathes, by a clock that stops with the game
    auto now = std::chrono::steady_clock::now();
    float step = std::min(std::chrono::duration<float>(now - hands.last).count(), 0.1f);
    hands.last = now;
    hands.step = step;
    uint32_t state = R32(kGameState);
    const bool paused = state && G<uint8_t>(state + kPaused);
    if (!paused) hands.since += step;
    constexpr float kStill = 0.3f;  // seconds to fade the breath out and in
    if (!paused) hands.walks = std::clamp(hands.walks + (speed > kWalks ? step : -step) / kStill, 0.0f, 1.0f);
    hands.rounds = rounds;
    if (gun.spins) {
        bool running = !state || !G<uint8_t>(state + kPaused);
        bool turns = hands.trigger && rounds > 0 && (role <= kFire || role > kHolster);
        if (running) hands.spin = std::clamp(hands.spin + (turns ? step / kSpinUpTime : -step / kSpinDownTime), 0.0f, 1.0f);
        if (role == kDraw || role == kHolster) hands.spin = 0;
        constexpr float kFastest = 21;  // radians a second: a third of a barrel's place in each of 60 frames
        if (running) hands.turned = std::fmod(hands.turned + step * kFastest * hands.spin, 2 * std::numbers::pi_v<float>);
        if (role <= kFire && hands.spin > 0) role = hands.spin == 1 ? kFire : turns ? kSpinUp : kSpinDown;
    }
    // The console's other idles are nothing to RetroWars's. Its own walk is not played: the figure is moved with the steps
    // as every gun of the console's is, and the two together were never in step, less so after each shot and reload. The
    // sniper rifles' second idle is their reload's animation, which is one only while they are loaded.
    if (retro && (role == kIdle2 || role == kIdle3 || (role == kReload && !G<int16_t>(figure + kHandState)))) role = kIdle;
    // RetroWars's FAMAS has no animation for its other mode: the hand goes to the handle over it and back
    constexpr int16_t kChanging = 8;  // the figure's state
    const bool changes = retro && role == kIdle && G<int16_t>(figure + kHandState) == kChanging;
    if (changes) role = kIdle3;
    // a reload from an empty clip works the bolt too
    if (role == kReload && (hands.role == kReload || hands.role == kReloadEmpty)) role = hands.role;
    else if (role == kReload && rounds == 0 && !gun.traits.thrown) role = kReloadEmpty;
    // the knife's slashes, one after another: the second and third are where a gun has its reloads
    const bool knife = &gun == &g_guns[kGuns + kLookKnife];
    if (knife && role == kDraw) role = kIdle;  // the fists' own: the knife has its draw by its own clock
    if (knife && role == kFire && (hands.role != kFire || part < hands.part)) hands.slash = (hands.slash + 1) % 3;
    hands.fresh = hands.gun != &gun;
    if (hands.gun != &gun) {
        hands.from.clear();
        hands.drawn = 0;
        hands.gun = &gun;
        hands.role = role;
        hands.since = 0;
    } else if (hands.role != role) {
        hands.from = (role == kFire && !gun.traits.thrown) || role == kDraw || (gun.traits.thrown && role == kReload) ? std::vector<Bone>{} : hands.pose;
        hands.role = role;
        hands.since = 0;
    }
    // a shot while the last still plays starts over, and goes at the PC's own pace
    if (role == kFire && part < hands.part && !gun.spins) hands.since = 0;
    // the hand has a way to go from one shell in to the next
    if (gun.traits.shells && (role == kReload || role == kReloadEmpty) && part < hands.part) hands.from = hands.pose, hands.since = 0;
    hands.part = part;
    if (role == kFire && !gun.traits.thrown) {
        part = hands.since * gun.sequences[kFire].rate / float(gun.sequences[kFire].frames - 1);
        // RetroWars's own is done by the next shot
        constexpr uint32_t kPause = 0x40;
        if (retro && R32(record + kPause)) part = std::max(part, hands.since * 60 / float(R32(record + kPause)));
    }
    // the grapple gun comes out at its own pace, faster than the phone it was
    if (role == kDraw && &gun == &g_guns[kGuns + kLookGrapple]) part = hands.since * gun.sequences[kDraw].rate / float(gun.sequences[kDraw].frames - 1);
    if (role == kFire && gun.spins) part = std::fmod(part, 1.0f);
    if (role == kSpinUp && gun.spins) part = hands.spin;
    if (role == kSpinDown && gun.spins) part = 1 - hands.spin;
    if (role == kIdle) {
        const Sequence& idle = gun.sequences[kIdle];
        part = std::fmod(hands.since * idle.rate / float(idle.frames - 1), 1.0f);
    }
    Role shown = role;
    if (knife) {
        // the fists it is held as have no draw: it has its own once taken out, and a slash goes fast, then slows, and back
        // to the idle once done
        constexpr float kLonger = kSlashLonger, kEase = kSlashEase;  // than RetroWars's, and how fast it starts
        if (!paused) hands.drawn += step;
        const Sequence& draw = gun.sequences[kDraw];
        const float draws = draw.frames > 1 ? float(draw.frames - 1) / draw.rate : 0;
        if (role == kFire) {
            shown = std::array{kFire, kReload, kSpinDown}[hands.slash];
            // how much of each is the slash: the second's last frames swing the hand up out of the view, where
            // RetroWars is already on its way back to the idle
            constexpr float kEnds[] = {1, 0.8f, 1};
            const Sequence& slash = gun.sequences[shown];
            const float u = hands.since * slash.rate / (float(slash.frames - 1) * kEnds[hands.slash] * kLonger);
            if (u >= 1) shown = kIdle, part = 0;
            else part = (1 - std::pow(1 - u, kEase)) * kEnds[hands.slash];
        } else if (hands.drawn < draws) {
            shown = kDraw, part = hands.drawn / draws;
        }
    }
    // and now and then, idle, its flourish (where the minigun has its spin up)
    constexpr float kFlourishEvery = 11;  // seconds
    if (const Sequence& f = gun.sequences[kSpinUp]; knife && role == kIdle && shown == kIdle && f.frames > 1) {
        const float takes = float(f.frames - 1) / f.rate, at = std::fmod(hands.since, kFlourishEvery) - (kFlourishEvery - takes);
        if (at > 0) shown = kSpinUp, part = at / takes;
    }
    // the knife goes on from wherever its hands are into a slash, the next slash, the flourish and back: RetroWars's own
    // clips start and end far from its idle
    if (knife) {
        constexpr float kInto = 0.12f, kBack = 0.28f;  // seconds
        if ((shown != hands.shown || (role == kFire && hands.since == 0)) && shown != kDraw && !hands.pose.empty())
            hands.mixed = hands.pose, hands.mixing = 0;
        hands.shown = shown;
        if (!paused) hands.mixing += step;
        Pose(gun, gun.sequences[shown], part, hands.pose);
        const float takes = shown == kIdle ? kBack : kInto;
        if (hands.mixed.size() != hands.pose.size() || hands.mixing >= takes) return;
        float w = hands.mixing / takes;
        w = w * w * (3 - 2 * w);
        const std::vector<Bone> to = hands.pose;
        return MixAll(gun, hands.mixed.data(), to.data(), w, hands.pose.data());
    }
    if (changes) {
        constexpr float kAtHandle = 0.78f;  // of the reload, whose end the way there and back is
        const float way = std::sin(std::clamp(hands.part, 0.0f, 1.0f) * std::numbers::pi_v<float>);
        Pose(gun, gun.sequences[kReload], 1 - (1 - kAtHandle) * way, hands.pose);
    } else {
        Pose(gun, gun.sequences[shown], part, hands.pose);
        if (retro && shown == kIdle && hands.walks > 0) {  // no breath on the way, only the steps, as the console's guns
            std::vector<Bone> still;
            Pose(gun, gun.sequences[kIdle], 0, still);
            const std::vector<Bone> breath = hands.pose;
            MixAll(gun, breath.data(), still.data(), hands.walks, hands.pose.data());
        }
    }
    if (hands.from.size() != hands.pose.size() || hands.since >= kBlend) return;
    float w = hands.since / kBlend;
    w = w * w * (3 - 2 * w);
    const std::vector<Bone> to = hands.pose;
    MixAll(gun, hands.from.data(), to.data(), w, hands.pose.data());
}

uint32_t PackNormal(const float n[3]) {
    float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    float s = l > 1e-6f ? 1 / l : 0;
    auto part = [&](float v, float most) { return uint32_t(int32_t(std::lround(std::clamp(v * s, -1.0f, 1.0f) * most))); };
    return (part(n[0], 1023) & 0x7FF) | (part(n[1], 1023) & 0x7FF) << 11 | (part(n[2], 511) & 0x3FF) << 22;
}

void Skin(const Gun& gun, const std::vector<Bone>& pose, uint32_t to) {
    for (size_t i = 0; i < gun.vertices.size(); i++) {
        const SkinVertex& v = gun.vertices[i];
        float at[3] = {}, normal[3] = {};
        for (int k = 0; k < 4; k++) {
            float w = v.weight[k];
            if (w == 0) continue;
            const auto& m = pose[gun.vertex_bones[i * 4 + size_t(k)]].m;
            for (int r = 0; r < 3; r++) {
                at[r] += w * (m[r][0] * v.at[0] + m[r][1] * v.at[1] + m[r][2] * v.at[2] + m[r][3]);
                normal[r] += w * (m[r][0] * v.normal[0] + m[r][1] * v.normal[1] + m[r][2] * v.normal[2]);
            }
        }
        uint8_t* out = &G<uint8_t>(to + uint32_t(i) * kVertexSize);
        uint32_t packed = PackNormal(normal);
        std::memcpy(out, at, 12);
        std::memcpy(out + 12, &packed, 4);
    }
}

// the parts of the AIMS-20 in the player's hands, by their meshes' names: what the FAMAS has there
Part PartOf(uint32_t mesh, bool rifle) {
    constexpr uint32_t kName = 0x2C, kNameSize = 0x20;
    struct Named {
        std::string_view name;
        Part part;
    } constexpr kParts[] = {{"Case", Part::kGun},           {"Magazine2", Part::kMagazine}, {"Magazine", Part::kNone},
                            {"Cockinglever", Part::kNone}, {"Cockinglever1", Part::kNone}, {"Shellejector", Part::kNone}},
      kRifle[] = {{"Case", Part::kGun}, {"Magazine", Part::kMagazine}, {"Bolt", Part::kBolt}, {"Trigger", Part::kNone}};  // the tactical sniper rifle's
    const char* at = &G<char>(R32(kMeshes + mesh * 4) + kName);
    std::string_view name(at, strnlen(at, kNameSize));
    for (const auto& p : rifle ? std::span<const Named>(kRifle) : kParts)
        if (p.name == name) return p.part;
    return Part::kOwn;  // the arms and the trigger
}

uint32_t Record(uint32_t weapon) { return kRecords + weapon * kRecordSize; }

bool LooksHere() {
    for (Gun& gun : std::span(g_guns).subspan(kGuns, kLookKnife)) {
        if (!gun.read) Read(gun);
        if (!gun.good) return false;
    }
    return true;
}

// the look a weapon has in place of its own, null for its own: gun is the one of ours it is, -1 for the console's
Gun* LookFor(uint32_t weapon, int gun) {
    constexpr uint32_t kDesertEagle = 0x10, kTactical = 0x1E, kTacticalLast = 0x23, kFrag = 0x34, kStun = 0x35, kSmoke = 0x36;
    constexpr uint32_t kGrapple = 0x50;  // and the longer one after it
    if (weapon == kGrapple || weapon == kGrapple + 1) {  // whatever the setting: the phone it was is a gadget of its own
        Gun& grapple = g_guns[kGuns + kLookGrapple];
        if (!grapple.read) Read(grapple);
        return grapple.good ? &grapple : nullptr;
    }
    if (!weapon || !game::RetroLooksWanted() || !LooksHere()) return nullptr;
    LookOf look = kLookNone;
    if (gun >= 0) look = gun == int(kP90) ? kLookP90 : gun == int(game::kFamas) ? kLookFamas : kLookNone;
    else if (weapon == kDesertEagle) look = kLookDeagle;
    else if (weapon >= kTactical && weapon <= kTacticalLast) look = kLookAiAw;
    else if (weapon == kFrag) look = kLookK400;
    else if (weapon == kStun) look = kLookFlash;
    else if (weapon == kSmoke) look = kLookSmoke;
    else if (weapon == game::kKnifeRecord && game::KnifeInPlay()) {
        Gun& knife = g_guns[kGuns + kLookKnife];
        if (!knife.read) Read(knife);
        if (knife.good) look = kLookKnife;
    }
    return look == kLookNone ? nullptr : &g_guns[kGuns + look];
}
Gun* LookFor(uint32_t weapon) { return LookFor(weapon, game::PcGunAt(weapon)); }

// The grenades are held and thrown in the console's own hands, which were made for its own: RetroWars's stand in them for
// its body, turned and sized to it (its top at the other's top, its lever on the same side, as thick as the fingers close
// round).
constexpr uint32_t kMeshName = 0x2C, kMeshNameSize = 0x20;
struct Grenade {
    bones::M in_hand;
    float turn = 0;  // then turned about its own upright line, degrees: the smoke's and the flash's markings to the eyes
    float in = 0;    // and moved so far along the hand's z, metres: the fingers over its lever, not through it
    float ring[2] = {0, 0};  // its pin's ring at rest, turned about its x and z from the console's: hanging, radians
    bones::V hangs{};  // where its ring is made smaller about, in the ring's own space: its top, on the pin, if 0
};
constexpr Grenade kGrenades[] = {
    {{{{0.4811f, 0.5824f, -0.8107f}, {-0.3632f, 0.9404f, 0.4601f}, {0.9299f, 0.0659f, 0.5992f}}, {-0.0009f, -0.0032f, -0.0026f}}, 0, 0, {0.5f, 0}},  // the frag: hung from its pin's knob, down below it (his ask)
    {{{{0.7777f, 0.6563f, -0.8692f}, {-0.4766f, 0.9289f, 0.6744f}, {1.0974f, -0.0617f, 0.9088f}}, {-0.0011f, -0.0165f, 0.0046f}}, 200, -0.02f, {-0.2f, 0.6f}},
    {{{{0.8433f, 0.6812f, -1.0074f}, {-0.6541f, 0.8387f, 0.8432f}, {1.3133f, -0.0196f, 1.0668f}}, {-0.0063f, -0.0109f, -0.0039f}}, 200, -0.02f, {-0.2f, 0.6f}},  // the flash: as the smoke (his ask)
};
constexpr float kRingTestX = 0, kRingTestZ = 0;
constexpr float kRingSize = 0.67f;  // of the console's: clear of the grenade's top (his ask)
// the ring's turn about where it hangs: at rest as the grenade has it, and swinging after the view's turn
bones::M RingTurn(uint32_t player, const float (&rest)[2], const bones::V& hangs) {
    // a pendulum: pulled after the weapon's sway (which lags the view's turn), it overshoots and swings back before it
    // settles, under its own weight
    constexpr float kSwings = 90;     // radians the sway's metre pulls it
    constexpr float kStiff = 160;     // its pull back to hanging, per second squared: a swing of about half a second
    constexpr float kDamp = 3.5f;     // how soon it settles, per second
    struct Swing { float at[2] = {}, speed[2] = {}; std::chrono::steady_clock::time_point last{}; };
    static Swing swings[4];
    Swing& w = swings[player < 4 ? player : 0];
    const auto now = std::chrono::steady_clock::now();
    float dt = std::chrono::duration<float>(now - w.last).count();
    w.last = now;
    if (!(dt > 0) || dt > 0.1f) dt = 0;
    float off[2] = {};
    game::WeaponSwayOf(player, off);
    const float pull[2] = {off[1] * kSwings, off[0] * kSwings};
    for (float left = dt; left > 0; left -= 0.005f) {
        const float h = std::min(left, 0.005f);
        for (int k = 0; k < 2; k++) {
            w.speed[k] += (kStiff * (pull[k] - w.at[k]) - kDamp * w.speed[k]) * h;
            w.at[k] = std::clamp(w.at[k] + w.speed[k] * h, -0.9f, 0.9f);
        }
    }
    const float x = rest[0] + kRingTestX + w.at[0];
    const float z = rest[1] + kRingTestZ + w.at[1];
    const float cx = std::cos(x), sx = std::sin(x), cz = std::cos(z), sz = std::sin(z);
    const bones::M about_x{{{1, 0, 0}, {0, cx, sx}, {0, -sx, cx}}, {}}, about_z{{{cz, sz, 0}, {-sz, cz, 0}, {0, 0, 1}}, {}};
    bones::M m = bones::Then(about_z, about_x);
    for (bones::V& row : m.r) row = row * kRingSize;
    m.t = hangs - bones::Turned(hangs, m);  // turned about its top on the pin, and made smaller about hangs
    return m;
}
bool IsRing(std::string_view name) { return name == "Ringpull"; }  // not the pin it hangs from
constexpr float kGrenadeSize = 0.85f;  // across, of what fits the console's hand: thinner to the eye, as tall
bool InGrenadeHand(const Gun& gun) { return &gun >= &g_guns[kGuns + kLookK400] && &gun < &g_guns[kGuns + kLookK400] + std::size(kGrenades); }

// The look of what others hold and what lies on the ground, by its mesh. The console's weapons are looked for in the
// level now and then until it has them.
Gun* LookOfMesh(X86Context& ctx, uint32_t mesh) {
    if (!mesh || !game::RetroLooksWanted() || !LooksHere()) return nullptr;
    if (game::LyingFrag(mesh)) return &g_guns[kGuns + kLookK400];
    constexpr uint32_t kWeapons[] = {0x10, 0x1E, 0x34, 0x35, 0x36};
    static struct {
        uint32_t mesh = 0;
        std::chrono::steady_clock::time_point looked;
    } known[std::size(kWeapons)];
    constexpr auto kAgain = std::chrono::milliseconds(500);
    const auto now = std::chrono::steady_clock::now();
    for (size_t i = 0; i < std::size(kWeapons); i++) {
        if (now - known[i].looked > kAgain) {
            const X86Context before = ctx;
            uint32_t id = R32(Record(kWeapons[i]) + kRecordWorldMesh);
            uint32_t found = id ? kernel::CallGuest(ctx, kFindResource, {id}) : 0;
            ctx = before;
            known[i] = {found ? R32(found + 4) : 0, now};
        }
        // one that is lent has the lender's mesh, and is not the console's weapon now
        if (known[i].mesh == mesh && game::PcGunAt(kWeapons[i]) < 0) return LookFor(kWeapons[i]);
    }
    for (size_t g : {kP90, game::kFamas}) {
        const bool here = g_active ? g_guns[g].record && g_guns[g].world_mesh == mesh : g_mission[g].lender && mesh == kMissionSlot + g;
        if (here) return &g_guns[kGuns + (g == kP90 ? kLookP90 : kLookFamas)];
    }
    return nullptr;
}

// The AIMS-20's hands take hold of a magazine further back than the FAMAS has its own, which would float before them. So
// it moves into them as it leaves the gun, and back as the next one goes in; while it is in the gun, the hand that
// reaches for it goes as much further instead.
struct HeldParts {
    bones::M gun{}, magazine{};  // as last drawn
    bones::M in_figure{};        // the gun, from its figure
    bones::M magazine_in_figure{};  // as it was before it moved into the hand
    bool seen = false;
    bones::V arm{};  // where the left arm was put
    bones::V drift{};  // how far the console's walk and turn have put the parts off the case (the rifle's look)
    // The game draws each part of the rifle as an object of its own, in missions the bolt and the magazine before the
    // case: they wait for this frame's case, or they trailed it by a frame and slid off it as the gun moved and swayed.
    uint32_t case_frame = ~0u, wait_frame = 0;
    Waiting wait[2]{};
    uint32_t waiting = 0;
    float out = 0;               // how far the magazine has gone to the hand, 1 in it
    std::chrono::steady_clock::time_point shot;  // the last one
} g_held_parts[4];
constexpr bones::V kMagazineSeat = {-0.001f, -0.148f, -0.551f};  // in the gun's space (tools/famas)
constexpr bones::V kMagazineToHand = {0, -0.047f, -0.15f};       // in its own
constexpr float kMagazineFree = 0.3f;                            // how far from its seat it is in the hand
constexpr bones::V kMagazineGrip = {0.087f, -0.2f, -0.066f};     // the wrist of the hand that holds it, in its own space
constexpr float kMagazineReach = 0.4f;                           // how far from there the hand starts to go for it
constexpr bones::V kMuzzleShorter = {0, -0.036f, -0.186f};       // from the AIMS-20's muzzle to the FAMAS's

// The AIMS-20 is held at its front, where the FAMAS has but a thin barrel: the left arm goes back to the handguard, and
// is the AIMS-20's again once the hand has let go of it.
constexpr bones::V kLeftHandRest = {0.088f, 0.002f, 0.304f};  // in the gun's space
constexpr bones::V kLeftHandBack = {0.03f, -0.075f, -0.17f};  // and under it
constexpr float kLeftHandFree = 0.25f;  // how far from its rest it has let go
// from the wrist to the elbow: the arm comes up from below, left of the gun, and the hand turns with it in part
constexpr bones::V kLeftArmWay = {0.22f, -0.95f, 0.2f};
constexpr float kLeftHandTurns = 0.25f;

// the cocking handle goes back and forth with a shot, in the time between two of them
constexpr float kSlideBack = 0.018f, kSlideForth = 0.046f;  // seconds
constexpr bones::V kSlideWay = {0, -0.0239f, -0.160f};        // in the gun's space, along its tilted slot

bones::V Turned(const bones::M& m, const bones::V& v) { return m.r[0] * v.x + m.r[1] * v.y + m.r[2] * v.z; }

// about to draw one of them with its matrix, which may move; the magazine comes first
void FollowPart(HeldParts& held, Part part, uint32_t matrix, uint32_t figure) {
    bones::M m = bones::Load(matrix);
    if (part == Part::kGun) {
        held.gun = m;
        bones::M from_figure;
        held.seen = bones::Inverse(bones::Load(figure + kObjectMatrix), from_figure);
        if (held.seen) held.in_figure = bones::Then(m, from_figure);
        bones::V away = held.magazine.t - m.t;
        bones::V at = bones::V{bones::Dot(away, m.r[0]), bones::Dot(away, m.r[1]), bones::Dot(away, m.r[2])} - kMagazineSeat;
        float gone = std::clamp(std::sqrt(bones::Dot(at, at)) / kMagazineFree, 0.0f, 1.0f);
        held.out = gone * gone * (3 - 2 * gone);
    } else if (part == Part::kMagazine) {
        held.magazine = m;
        bones::M from_figure;
        if (bones::Inverse(bones::Load(figure + kObjectMatrix), from_figure)) held.magazine_in_figure = bones::Then(m, from_figure);
        m.t = m.t + Turned(m, kMagazineToHand * held.out);
        bones::Store(matrix, m);
    }
}

// how far back the cocking handle is, 1 at most
float SlideBack(const HeldParts& held) {
    float since = std::chrono::duration<float>(std::chrono::steady_clock::now() - held.shot).count();
    if (since < kSlideBack) return since / kSlideBack;
    return std::max(0.0f, 1 - (since - kSlideBack) / kSlideForth);
}

// the figure's left arm, as just posed, goes back along the gun
void HoldHandguard(HeldParts& held, uint32_t figure, uint32_t instance) {
    uint32_t world = R32(instance + bones::kWorld);
    if (!world || !held.seen) return;
    auto bone = [&](uint32_t i) { return world + i * bones::kMatrixSize; };
    bones::V arm = bones::Load(bone(1)).t;
    if (arm.x == held.arm.x && arm.y == held.arm.y && arm.z == held.arm.z) return;  // there already
    const bones::M gun = bones::Then(held.in_figure, bones::Load(figure + kObjectMatrix));
    bones::V away = bones::Load(bone(kLeftForearm + 1)).t - gun.t;
    bones::V at = bones::V{bones::Dot(away, gun.r[0]), bones::Dot(away, gun.r[1]), bones::Dot(away, gun.r[2])} - kLeftHandRest;
    float holds = 1 - std::clamp(bones::Length(at) / kLeftHandFree, 0.0f, 1.0f);
    holds = holds * holds * (3 - 2 * holds);
    const bones::V wrist = bones::Load(bone(kLeftForearm + 1)).t;
    const bones::M magazine = bones::Then(held.magazine_in_figure, bones::Load(figure + kObjectMatrix));
    bones::V from = wrist - magazine.t;
    bones::V to_grip = bones::V{bones::Dot(from, magazine.r[0]), bones::Dot(from, magazine.r[1]), bones::Dot(from, magazine.r[2])} - kMagazineGrip;
    float grips = 1 - std::clamp(bones::Length(to_grip) / kMagazineReach, 0.0f, 1.0f);
    grips = grips * grips * (3 - 2 * grips) * (1 - held.out);
    const bones::V by = Turned(gun, kLeftHandBack * holds) - Turned(magazine, kMagazineToHand * grips);
    const bones::V elbow = bones::Unit(bones::Load(bone(kLeftForearm)).t - wrist);
    const bones::V way = bones::Unit(Turned(gun, kLeftArmWay));
    const bones::M arm_turn = bones::TurnAbout(elbow, bones::Unit(bones::Mix(elbow, way, holds)), wrist);
    const bones::M hand_turn = bones::TurnAbout(elbow, bones::Unit(bones::Mix(elbow, way, holds * kLeftHandTurns)), wrist);
    for (uint32_t i = 1; i <= kLeftSleeve; i = i == kArmSide ? kLeftSleeve : i + 1) {
        bones::M m = bones::Then(bones::Load(bone(i)), i <= kLeftForearm || i == kLeftSleeve ? arm_turn : hand_turn);
        m.t = m.t + by;
        bones::Store(bone(i), m);
    }
    held.arm = bones::Load(bone(1)).t;
    W32(instance + bones::kMade, R32(instance + bones::kMade) & ~kSkinMade);
}

// the records lent, as they were
struct Lent {
    uint32_t record;
    std::vector<uint8_t> own;
};
std::vector<Lent> g_lent;
save::Keep g_keep{g_mission, g_rounds, g_game_rounds, g_hands, g_active, g_lent};

// what of the guns is the level's: the buffers made for them and the weapons they are
struct OfLevel {
    uint32_t record = 0, world_mesh = 0;
    struct Buffers {
        uint32_t vertex, index;
        bool tried;
    } buffers[5] = {};
};

auto ModelsOf(Gun& gun) {
    return std::array{&gun.held, &gun.magazine, &gun.world, &gun.slide, &gun.cap};
}

const bool g_keep_guns = [] {
    save::Register(
        []() -> save::Copy {
            auto all = std::make_shared<std::array<OfLevel, std::size(g_guns)>>();
            for (size_t g = 0; g < all->size(); g++) {
                OfLevel& o = (*all)[g];
                o.record = g_guns[g].record;
                o.world_mesh = g_guns[g].world_mesh;
                auto models = ModelsOf(g_guns[g]);
                for (size_t i = 0; i < models.size(); i++)
                    o.buffers[i] = {models[i]->vertex_buffer, models[i]->index_buffer, models[i]->tried};
            }
            return all;
        },
        [](const void* kept) {
            const auto& all = *static_cast<const std::array<OfLevel, std::size(g_guns)>*>(kept);
            for (size_t g = 0; g < all.size(); g++) {
                g_guns[g].record = all[g].record;
                g_guns[g].world_mesh = all[g].world_mesh;
                auto models = ModelsOf(g_guns[g]);
                for (size_t i = 0; i < models.size(); i++) {
                    models[i]->vertex_buffer = all[g].buffers[i].vertex;
                    models[i]->index_buffer = all[g].buffers[i].index;
                    models[i]->tried = all[g].buffers[i].tried;
                }
            }
        });
    return true;
}();

// the bytes for one weapon in the game's tables by weapon: how computer players fight with it (two), how others hold it,
// whether it is drawn in their hands, what one it hits does (as exploding_arrows.cpp has them)
constexpr uint32_t kByWeapon[] = {0x429B0, 0x1EB18 - 1, 0x1EE0C - 1, 0xB98F4 - 1, 0x36980 - 1};
std::array<uint8_t, std::size(kByWeapon)> g_sleep_own{};
bool g_sleep_lent = false;
void LikeLender(uint32_t lender) {
    for (size_t t = 0; t < std::size(kByWeapon); t++) {
        uint8_t& how = G<uint8_t>(kByWeapon[t] + kSleepRecord);
        if (!g_sleep_lent) g_sleep_own[t] = how;
        how = G<uint8_t>(kByWeapon[t] + lender);
    }
    g_sleep_lent = true;
}

void TakeBack() {
    if (std::exchange(g_sleep_lent, false))
        for (size_t t = 0; t < std::size(kByWeapon); t++) G<uint8_t>(kByWeapon[t] + kSleepRecord) = g_sleep_own[t];
    for (const Lent& l : std::views::reverse(g_lent)) std::memcpy(&G<uint8_t>(Record(l.record)), l.own.data(), kRecordSize);
    g_lent.clear();
    for (Gun& gun : g_guns) gun.record = 0;
    g_active = false;
    for (InMission& mission : g_mission) mission.lender = 0;
}

// of a record, as it is while not lent
uint32_t OwnWord(uint32_t weapon, uint32_t offset) {
    for (const Lent& l : g_lent)
        if (l.record == weapon) return *reinterpret_cast<const uint32_t*>(l.own.data() + offset);
    return R32(Record(weapon) + offset);
}

// the record becomes the PC weapon's, otherwise as the console weapon it is like
void LendRecord(Gun& gun, uint32_t record, uint32_t like) {
    const Traits& t = gun.traits;
    uint32_t r = Record(record), name = kFirstText + uint32_t(&gun - g_guns) * 2;
    const uint8_t* at = &G<uint8_t>(r);
    g_lent.push_back({record, {at, at + kRecordSize}});
    gun.record = record;
    auto own = std::ranges::find(g_lent, like, &Lent::record);
    if (own != g_lent.end()) std::memcpy(&G<uint8_t>(r), own->own.data(), kRecordSize);
    else std::memcpy(&G<uint8_t>(r), &G<uint8_t>(Record(like)), kRecordSize);
    G<uint16_t>(r) = G<uint16_t>(r + 2) = uint16_t(record);
    W32(r + 4, (R32(r + 4) & 0xFF0000) | 1);  // no other mode
    G<float>(r + 0x0C) = t.damage;
    G<float>(r + 0x24) = t.spread;
    G<uint16_t>(r + 0x28) = uint16_t(t.burst);
    if (t.mode) W32(r + 0x30, t.mode);
    if (t.blast > 0) W32(r + 0x30, kExplosiveText);
    W32(r + 0x38, name);
    W32(r + 0x3C, name + 1);
    // the shot others hear: a number of ours (pc_gun_sounds.cpp). The lender's own number would be shared with that gun
    // wherever it is in play as itself, and the sample swapped for both; so would the FAMAS's, which is the Samurai's too.
    W32(r + 0x60, game::kMissionShot + uint32_t(&gun - g_guns));
    W32(r + 0x68, R32(r + 0x68) & ~game::kAimsThroughScope);  // the SG552's, which only RetroWars's may have
    if (game::IsRetroGun(int(&gun - g_guns))) {
        constexpr uint32_t kBlast = 0x08, kFlies = 0x20, kDoes = 0x70, kBursts = 4, kZoom = 0x88, kAmmo = 0x90, kToScope = 0xB8, kSniper = 0x1E;
        G<float>(r + kZoom) = t.zoom;
        if (t.scope) W32(r + 0x68, R32(r + 0x68) | game::kAimsThroughScope);
        constexpr uint32_t kLaserSight = 8;
        if (t.scope == Scope::Xm8) W32(r + 0x68, R32(r + 0x68) | kLaserSight);
        if (t.blast > 0) G<float>(r + kBlast) = t.blast, W32(r + kDoes, R32(r + kDoes) | kBursts);
        if (t.rocket > 0) G<float>(r + kFlies) = t.rocket;
        if (t.pistol_rounds) G<uint8_t>(r + kAmmo) = k9mm;
        // up to the eye in the time the sniper rifles take, or at once as the guns the console has no animation for
        W32(r + kToScope, t.sight[2] > 0 ? OwnWord(kSniper, kToScope) : 0);
    }
    if (t.pause) W32(r + 0x40, t.pause);
    if (t.silenced) {  // no flash, light or noise, as the console's silenced weapons have it
        W32(r + 0x48, 0);
        W32(r + 0x4C, 0);
        W32(r + 0x50, R32(r + 0x50) & 0xFF);
        W32(r + 0x54, 0);
        W32(r + 0x58, 0);
        W32(r + 0x64, 0);
        W32(r + 0x68, R32(r + 0x68) | 0x880);
    }
    if (&gun == &g_guns[kP90] || &gun == &g_guns[game::kMinigun]) {  // a little nearer as it aims, as the SG 552 at first, whoever lends it; no scope
        constexpr uint32_t kZoom = 0x88, kToScope = 0xB8;
        G<float>(r + kZoom) = game::kRedDotZoom;
        W32(r + kToScope, 0);
    }
    G<uint16_t>(r + 0x92) = t.clip;
    for (uint32_t i = 0; i < 3; i++) gun.stand[i] = G<float>(r + kRecordStand + i * 4);
}

// and the record after it, its second mode: bursts first, then automatic. They are held as the AIMS-20, whose other mode
// loads the magazine behind the grip.
void LendModes(Gun& gun, uint32_t record) {
    constexpr uint32_t kAims = 0x1A, kAimsGrenade = 0x1B, kTwoModes = 0x16, kPlainSight = 0x16;
    constexpr uint32_t kModes = 0x04, kRounds = 0x28, kRounds2 = 0x2C, kModeName = 0x30, kOtherModes = 0x34, kZoom = 0x88;
    constexpr uint32_t kFigure = 0xA0, kReloading = 0xA4, kSpread = 0x24, kToScope = 0xB8;
    const uint32_t mesh = R32(Record(record) + kRecordWorldMesh);
    for (uint32_t mode : {0u, 1u}) {
        uint32_t r = Record(record + mode);
        LendRecord(gun, record + mode, gun.traits.like);
        G<uint16_t>(r + 2) = uint16_t(record);
        W32(r + kModes, OwnWord(kTwoModes + mode, kModes));
        std::memcpy(&G<uint8_t>(r + kFigure), &G<uint8_t>(Record(kAims) + kFigure), kRecordSize - kFigure);
        W32(r + kReloading, R32(Record(kAimsGrenade) + kReloading));
        if (&gun != &g_guns[game::kMinigun]) W32(r + kZoom, OwnWord(kPlainSight, kZoom));  // its own from LendRecord
        W32(r + kToScope, 0);  // the AIMS-20's way up to the eye
        W32(r + kOtherModes, OwnWord(kTwoModes, kOtherModes));
        W32(r + kRecordWorldMesh, mesh);
        if (mode) continue;
        for (uint32_t field : {kRounds, kRounds2, kModeName}) W32(r + field, OwnWord(kTwoModes, field));
        G<float>(r + kSpread) = gun.traits.burst_spread;
    }
    gun.record = record;
}

// the level has the weapon's figure and its animations
bool Loaded(X86Context& ctx, uint32_t weapon) {
    for (uint32_t field : {0xA0u, 0xA4u, 0xB0u, 0xC0u, 0xC4u, 0xC8u, 0xCCu, 0xDCu})
        if (uint32_t id = R32(Record(weapon) + field); id && !kernel::CallGuest(ctx, kFindResource, {id})) return false;
    return true;
}

// the player whose first-person figure this is, 4 if none's
uint32_t PlayerOf(uint32_t figure) {
    for (uint32_t i = 0; figure && i < 4; i++) {
        uint32_t player = R32(kPlayerObjects + i * 4);
        uint32_t controller = player ? R32(player + kPlayerController) : 0;
        if (controller && R32(controller + kControllerHand) == figure) return i;
    }
    return 4;
}

// The eyes' matrix with the figure's sway: the figure's own, moved by where it stands. These guns are made smaller than
// the console's and are held as much closer, which looks the same until the figure moves: its walk, its turn about a point
// behind the eyes as one aims and the way it stays lower as one crouches are made as much smaller.
// the grapple's rope, an object of its own that is always there and hidden but when it is used
constexpr uint32_t kRope = 0x108;  // in the controller
bool RopeOut(uint32_t controller) {
    constexpr uint32_t kFlags = 0xCC, kHidden = 0x10;
    const uint32_t rope = R32(controller + kRope);
    return rope && !(R32(rope + kFlags) & kHidden);
}

// the hook leaves with a puff of smoke, as the gun has no flash
void HookSmoke(uint32_t player, uint32_t controller, uint32_t object);

// The hook on its way and in the wall. The game hides the rope at once when the hook hits what it can't hold: here both
// come back to the gun first.
constexpr uint32_t kHookPlace = 0xF4, kHookFlies = 0x110;  // in the controller: three floats, u8
struct Reeled {
    bool flew = false;
    float left = 0;  // seconds
    bones::V from;
} g_back[4];
constexpr float kBack = 0.35f;

// Its reel lets the rope out as the hook flies and turns the other way as it pulls, then runs on to where one of its
// five holes is at the top again, as it rests.
void TurnReel(Hands& hands, const Gun& gun, uint32_t controller, float step) {
    constexpr uint32_t kState = 0xF4 + 0x18;  // u16, in the controller
    constexpr uint16_t kPulls = 1;
    constexpr float kOut = -24, kIn = 13, kRuns = 0.12f, kSlowest = 2.5f;  // radians a second; seconds to get there
    constexpr float kHole = 2 * std::numbers::pi_v<float> / 5;
    const uint32_t player = uint32_t(&hands - g_hands);
    const bool pulls = G<uint16_t>(controller + kState) == kPulls || g_back[player].left > 0, out = !pulls && RopeOut(controller);
    float& speed = hands.spin;
    if (pulls || out) {
        speed += ((pulls ? kIn : kOut) - speed) * (1 - std::exp(-step / kRuns));
        hands.turned += speed * step;
    } else if (speed != 0) {
        const float way = speed < 0 ? -1.0f : 1.0f;
        speed = way * std::max(std::fabs(speed) * std::exp(-step / (2 * kRuns)), kSlowest);
        const float before = std::floor(way * hands.turned / kHole), after = way * hands.turned + std::fabs(speed) * step;
        const bool there = std::fabs(speed) == kSlowest && std::floor(after / kHole) > before;
        hands.turned = there ? 0 : way * after;
        if (there) speed = 0;
    }
    TurnBarrels(hands, gun, hands.pose);
}

uint32_t EyeMatrix(const Gun& gun, uint32_t figure) {
    constexpr float kRetroSize = 0.41f, kPcSize = 0.62f;  // of the console's
    constexpr float kFar = 3;                            // metres: no eyes of this figure
    // what the console's turn about as one aims, from the eyes: below and before them; and ours, by their hands
    constexpr bones::V kTurns = {0, -0.2f, 0.5f}, kRetroTurns = {0, -0.1f, 0.11f}, kPcTurns = {0, -0.12f, 0.22f};
    static const uint32_t matrix = mem::AllocSystem(kMatrixSize);
    const bool retro = size_t(&gun - g_guns) >= game::kPcGuns;
    for (uint32_t i = 0; i < kMatrixSize; i += 4) W32(matrix + i, R32(figure + kObjectMatrix + i));
    for (uint32_t i = 0; i < 3; i++)
        for (uint32_t axis = 0; axis < 3; axis++)
            G<float>(matrix + 48 + i * 4) -= gun.stand[axis] * G<float>(matrix + axis * 16 + i * 4);
    const uint32_t player = PlayerOf(figure), view = player < 4 ? R32(kViews + player * 4) : 0;
    if (!view) return matrix;
    bones::M m = bones::Load(matrix);
    const bones::M sees = bones::Load(view + kViewWorld);
    const bones::V eyes = sees.t;
    auto turned = [&](const bones::V& at) {  // how far a turn about there moves the eyes' own place
        bones::V by{};
        const float each[] = {at.x, at.y, at.z};
        for (int i = 0; i < 3; i++) by = by + (sees.r[i] - m.r[i]) * each[i];
        return by;
    };
    const bones::V away = m.t - eyes - turned(kTurns);
    if (bones::Length(away) < kFar) m.t = eyes + away * (retro ? kRetroSize : kPcSize) + turned(retro ? kRetroTurns : kPcTurns);
    // the knife swings with the mouse more than the guns: the sway at full, and the blade tipping after it
    if (&gun == &g_guns[kGuns + kLookKnife]) {
        constexpr float kMore = 1.84f, kTips = 10.4f;  // of the sway the figure has, and radians for a metre of it
        float off[2] = {};
        if (game::WeaponSwayOf(player, off)) {
            m.t = m.t + (m.r[0] * off[0] + m.r[1] * off[1]) * (kMore - kRetroSize);  // the place is left and up of the eyes
            const bones::V up = bones::Unit(m.r[1] + m.r[0] * (off[0] * kTips)), ahead = bones::Unit(m.r[2] + m.r[1] * (off[1] * kTips));
            m = bones::Then(m, bones::TurnAbout(m.r[1], up, m.t));
            m = bones::Then(m, bones::TurnAbout(m.r[2], ahead, m.t));
        }
    }
    if (retro) {
        if (const auto& sight = gun.traits.sight; sight[2] > 0 && g_hands[player].raised > 0) {
            constexpr float kNear = 0.07f, kDip = 0.012f, kTilt = 0.10f;  // metres from the eye; low and tilted on the way
            float w = g_hands[player].raised;
            w = w * w * (3 - 2 * w);
            const float way = std::sin(w * std::numbers::pi_v<float>);
            m.t = eyes + (m.t - eyes) * (1 - w) - m.r[0] * (sight[0] * w) - m.r[1] * (sight[1] * w + kDip * way) + m.r[2] * ((kNear - sight[2]) * w);
            const bones::V up = bones::Unit(m.r[1] + m.r[0] * (kTilt * way));
            m = bones::Then(m, bones::TurnAbout(m.r[1], up, eyes));
        }
    }
    bones::Store(matrix, m);
    return matrix;
}

// the hook's bone while the rope is out: at its end, along it. The figure is the first-person model's.
void SendHook(X86Context& ctx, Bone& bone, const Gun& gun, uint32_t controller, uint32_t figure) {
    // in the gun's rest pose (tools/gadgets/make_grapple_gun.py): the hook's tip and which way it points
    constexpr bones::V kTip = {-0.0776f, -0.0516f, 0.5867f}, kPoints = {0.0697f, 0.0523f, 0.9962f};
    constexpr float kLarger = 0.10f, kLargest = 2.6f;  // a metre away: it would be lost to the sight
    float at[3];
    for (uint32_t k = 0; k < 3; k++) at[k] = G<float>(controller + kHookPlace + k * 4);
    game::PlaceForModel(ctx, figure, at);
    bones::M from_eyes;
    if (!bones::Inverse(bones::Load(EyeMatrix(gun, figure)), from_eyes)) return;
    const bones::V place = bones::Turned({at[0], at[1], at[2]}, from_eyes) + from_eyes.t;
    const bones::V muzzle{gun.muzzle.at[0], gun.muzzle.at[1], gun.muzzle.at[2]}, way = place - muzzle;
    const float away = bones::Length(way), size = std::min(1 + away * kLarger, kLargest);
    if (!bones::Finite(place) || away < 0.02f) return;
    const bones::M turn = bones::TurnAbout(kPoints, way * (1 / away), {});
    const bones::V tip = place - bones::Turned(kTip * size, turn);
    for (int c = 0; c < 3; c++) bone.m[0][c] = turn.r[c].x * size, bone.m[1][c] = turn.r[c].y * size, bone.m[2][c] = turn.r[c].z * size;
    bone.m[0][3] = tip.x, bone.m[1][3] = tip.y, bone.m[2][3] = tip.z;
}

bool HasArms(uint32_t figure) {
    uint32_t body = R32(figure + kFigure), instance = body ? body + kInstance : 0;
    uint32_t model = instance ? R32(instance + bones::kModel) : 0;
    if (!model || !R32(instance + kArmsMesh)) return false;
    uint32_t skeleton = R32(kSkeletons + G<uint8_t>(model + kModelSkeleton) * 4u);
    return skeleton && G<uint8_t>(skeleton + kSkeletonBones) > kLeftSleeve;
}

// the sounds that go with an animation's start, and stop with it
void Sound(X86Context& ctx, uint32_t player, size_t gun, Role before, Role now, uint32_t place) {
    if (before == now) return game::MoveGunSound(player, place);
    // shells click in with the console's own clicks, one each (pc_gun_sounds.cpp)
    if (g_guns[gun].traits.shells && (now == kReload || now == kReloadEmpty)) return;
    switch (now) {
        case kReload: return game::StartGunSound(ctx, player, gun, game::GunSound::kReload, place);
        case kReloadEmpty: return game::StartGunSound(ctx, player, gun, game::GunSound::kReloadEmpty, place);
        case kSpinUp: return game::StartGunSound(ctx, player, gun, game::GunSound::kSpinUp, place);
        case kSpinDown: return game::StartGunSound(ctx, player, gun, game::GunSound::kSpinDown, place);
        case kDraw:
        case kHolster: return game::StopGunSound(player);
        default: return;  // a reload's last click may outlast its animation
    }
}

// A copy of the sheet of rounds, where 36 of the 9 mm ones stand at the top and others follow: the gun's 50 need more of
// them below. Its slot in the texture table, or 0.
uint32_t MakeRounds(X86Context& ctx, uint32_t sheet) {
    constexpr uint32_t kWidth = 64, kHeight = 256, kBytes = kWidth * kHeight / 2;  // DXT1
    constexpr uint32_t kRound = kWidth * 4 / 2, kRounds = 36;                      // a row of blocks each
    constexpr uint32_t kOffWidth = 0x0C, kOffHeight = 0x10, kOffNumber = 0x54;     // in a texture's record
    constexpr uint32_t kD3DTextures = 0x2CC400, kD3DTextureSize = 0x24;            // by number
    uint32_t record = R32(kTextures + sheet * 4);
    if (!record || R32(record + kOffWidth) != kWidth || R32(record + kOffHeight) != kHeight) return 0;
    uint32_t texture = R32(kD3DTextures + R32(record + kOffNumber) * kD3DTextureSize);
    if (!texture) return 0;
    const uint8_t* from = &G<uint8_t>(mem::VirtualFromPhysical(R32(texture + 4)));
    std::vector<uint8_t> dxt(from, from + kBytes);
    std::copy_n(from, kBytes - kRounds * kRound, dxt.begin() + kRounds * kRound);
    // the smaller levels a picture here comes with: every other block of the one before
    uint32_t last = 0;
    for (uint32_t w = kWidth / 8, h = kHeight / 8; w; w /= 2, h /= 2) {
        uint32_t level = uint32_t(dxt.size());
        dxt.resize(level + w * h * 8);
        for (uint32_t y = 0; y < h; y++)
            for (uint32_t x = 0; x < w; x++)
                std::memcpy(&dxt[level + (y * w + x) * 8], &dxt[last + (y * 2 * w * 2 + x * 2) * 8], 8);
        last = level;
    }
    return game::MakePictureSlot(ctx, kWidth, kHeight, dxt, record);
}

}  // namespace

namespace {

bool IsPartOf(uint32_t object, uint32_t figure) {
    uint32_t body = figure ? R32(figure + kFigure) : 0;
    uint32_t rig = body ? R32(body + kFigureRig) : 0, parts = rig ? R32(body + kFigureParts) : 0;
    uint32_t count = parts ? G<uint8_t>(rig + kRigPartCount) : 0;
    for (uint32_t k = 0; k < count; k++)
        if (R32(parts + k * 4) == object) return true;
    return false;
}

}  // namespace

bool game::HidesPart(uint32_t object) {
    if (!object) return false;
    for (uint32_t i = 0; i < 4; i++) {
        uint32_t player = R32(kPlayerObjects + i * 4);
        uint32_t controller = player ? R32(player + kPlayerController) : 0;
        if (controller && g_hands[i].gun && IsPartOf(object, R32(controller + kControllerHand))) return true;
    }
    return false;
}

void game::BeginHeldPart(X86Context& ctx, uint32_t object) {
    g_drawing = {};
    if (!object || (!InPlay() && !RetroLooksWanted())) return;
    for (uint32_t i = 0; i < 4; i++) {
        uint32_t player = R32(kPlayerObjects + i * 4), controller = player ? R32(player + kPlayerController) : 0;
        uint32_t character = controller ? R32(player + kPlayerCharacter) : 0;
        int weapon = character ? G<int8_t>(character + kWeaponInHand) : 0;
        Gun* look = weapon > 0 ? LookFor(uint32_t(weapon)) : nullptr;
        if (look && InGrenadeHand(*look)) {
            if (!IsPartOf(object, R32(controller + kControllerHand))) continue;
            if (pcmodel::Build(ctx, look->world, 1)) g_drawing = {look, R32(controller + kControllerHand), i};
            return;
        }
        int at = weapon > 0 ? PcGunAt(uint32_t(weapon)) : -1;
        if (!look && at < 0) continue;
        Gun& gun = look ? *look : g_guns[at];
        if (!gun.in_parts || !IsPartOf(object, R32(controller + kControllerHand))) continue;
        if (pcmodel::Build(ctx, gun.held, 1) && pcmodel::Build(ctx, gun.magazine, 1) &&
            (!look || (pcmodel::Build(ctx, gun.slide, 1) && pcmodel::Build(ctx, gun.cap, 1))))
            g_drawing = {&gun, R32(controller + kControllerHand), i};
        return;
    }
}

void game::BeginHeldGun(X86Context& ctx, uint32_t object) {
    g_drawing = {};
    uint32_t i = PlayerOf(object);
    if (i == 4) return;
    uint32_t player = R32(kPlayerObjects + i * 4), controller = R32(player + kPlayerController);
    int weapon = G<int8_t>(R32(player + kPlayerCharacter) + kWeaponInHand);
    Gun* look = weapon > 0 ? LookFor(uint32_t(weapon)) : nullptr;
    if (look && !look->in_parts) {
        Gun& gun = *look;
        if (InGrenadeHand(gun)) {  // the console's own hands and throw: only the grenade in them is changed, as its part draws
            if (g_hands[i].gun) StopGunSound(i);
            g_hands[i].gun = nullptr;
            return;
        }
        if (!pcmodel::Build(ctx, gun.held, kCopies)) return;
        const uint32_t record = Record(uint32_t(weapon));
        for (uint32_t k = 0; k < 3; k++) gun.stand[k] = G<float>(record + kRecordStand + k * 4);
        Role before = g_hands[i].gun == &gun ? g_hands[i].role : kIdle;
        Follow(g_hands[i], gun, record, object, G<int16_t>(controller + kRounds + uint32_t(weapon) * kRoundsSize), G<float>(controller + kSpeed));
        constexpr uint32_t kHook = 1;  // the grapple gun's bone, as its tool has it
        if (&gun == &g_guns[kGuns + kLookGrapple] && g_hands[i].pose.size() > kHook) {
            g_hands[i].pose[kHook] = g_hands[i].pose[0];  // in the gun till the rope is out, whatever the shot's animation has
            if (RopeOut(controller)) SendHook(ctx, g_hands[i].pose[kHook], gun, controller, object);
        }
        if (&gun == &g_guns[kGuns + kLookGrapple]) {
            const uint32_t state = R32(kGameState);
            TurnReel(g_hands[i], gun, controller, state && G<uint8_t>(state + kPaused) ? 0 : g_hands[i].step);
            HookSmoke(i, controller, object);
            // put away as fast as it comes out: the game waits for the end of its own animation
            constexpr float kAway = 0.3f;  // seconds
            const uint32_t body = R32(object + kFigure), animation = body ? R32(body + kFigureAnimation) : 0;
            constexpr float kSoon = 5;  // the game's animation comes to its shot late: ours kicks at once
            if (animation && g_hands[i].role == kFire) G<float>(animation + kAnimationSpeed) = RopeOut(controller) ? 1.0f : kSoon;
            if (animation && g_hands[i].role == kHolster)
                G<float>(animation + kAnimationSpeed) = float(G<uint16_t>(animation + kAnimationFrames)) / 60 / kAway;
        }
        // the P90's and the FAMAS's sounds are ours as well, the others' the game's
        if (int own = PcGunAt(uint32_t(weapon)); own >= 0) Sound(ctx, i, size_t(own), before, g_hands[i].role, object + kObjectMatrix + 48);
        g_drawing = {&gun, object, i, false, false, !gun.arms.empty() && HasArms(object)};
        return;
    }
    for (Gun& gun : g_guns) {
        if (look) break;  // its parts draw by themselves, and the arms are the game's
        if (weapon <= 0 || PcGunAt(uint32_t(weapon)) != int(&gun - g_guns)) continue;
        if (gun.in_parts) {  // its parts draw by themselves
            g_drawing = {&gun, object, i, false, false, HasArms(object)};
            break;
        }
        if (!pcmodel::Build(ctx, gun.held, kCopies)) return;
        Role before = g_hands[i].gun == &gun ? g_hands[i].role : kIdle;
        constexpr uint32_t kToScope = 0xB8;
        // a level without the sniper rifles' way up to the eye
        if (const uint32_t raise = Record(gun.record) + kToScope; g_hands[i].gun != &gun && R32(raise) && !kernel::CallGuest(ctx, kFindResource, {R32(raise)}))
            W32(raise, 0);
        Follow(g_hands[i], gun, Record(gun.record), object,
               G<int16_t>(controller + kRounds + gun.record * kRoundsSize), G<float>(controller + kSpeed));
        if (gun.spins) TurnBarrels(g_hands[i], gun, g_hands[i].pose);
        Sound(ctx, i, size_t(&gun - g_guns), before, g_hands[i].role, object + kObjectMatrix + 48);
        g_drawing = {&gun, object, i, false, false, !gun.arms.empty() && HasArms(object)};
        return;
    }
    if (g_hands[i].gun) StopGunSound(i);
    g_hands[i].gun = nullptr;
}

bool game::PcGunsInPlay() { return g_active; }

int game::PcGunAt(uint32_t record) {
    for (size_t g = 0; record && g < kGuns; g++)
        if (g_guns[g].record == record || (g_guns[g].in_parts && g_guns[g].record && g_guns[g].record + 1 == record))
            return int(g);
    return -1;
}

bool game::IsFamas(int record) { return record > 0 && PcGunAt(uint32_t(record)) == int(kFamas); }

bool game::PcGunInPlay(size_t gun) { return g_guns[gun].record != 0; }

game::ScopeStyle game::PcGunScope(size_t gun) { return g_guns[gun].traits.scope.value_or(ScopeStyle::Sniper); }

float game::PcGunFlash(size_t gun) { return g_guns[gun].traits.flash; }

bool game::FliesAsRocket(uint32_t record) {
    int gun = PcGunAt(record);
    return gun >= 0 && g_guns[gun].traits.rocket > 0;
}

bool game::BurstsWhereItHits(uint32_t record) {
    int gun = PcGunAt(record);
    return gun >= 0 && g_guns[gun].traits.blast > 0;
}

uint32_t game::PcGunRecord(size_t gun) { return gun < kGuns ? g_guns[gun].record : 0; }

void game::SlowPcGunReload(uint32_t player) {
    constexpr uint32_t kHandState = 0xD0, kRecordReload = 0xA4;
    uint32_t character = player ? R32(player + kPlayerCharacter) : 0;
    uint32_t controller = player ? R32(player + kPlayerController) : 0;
    uint32_t figure = controller ? R32(controller + kControllerHand) : 0;
    if (!character || !figure) return;
    const int16_t state = G<int16_t>(figure + kHandState);
    int record = G<int8_t>(character + kWeaponInHand);
    int gun = record > 0 ? PcGunAt(uint32_t(record)) : -1;
    if (gun < 0) return;
    // The Dragunov fires as the sniper rifle does, whose bolt keeps the hands for two seconds. An automatic gun's hands
    // are kept by the console's animation for half a second after its last shot, and the reload's key did nothing until then.
    const Traits& t = g_guns[gun].traits;
    const uint32_t i = PlayerOf(figure);
    const bool let_go = i < 4 && t.burst == kUntilReleased && !g_triggers[i] && !g_guns[gun].spins && !g_guns[gun].in_parts;
    const bool fires = state == kHandFiring && t.pause && (let_go || (IsRetroGun(gun) && t.burst == 1));
    const float seconds = fires ? float(t.pause) / 60 : state == kHandLoading ? t.reload : 0;
    if (seconds == 0) return;
    uint32_t body = R32(figure + kFigure), animation = body ? R32(body + kFigureAnimation) : 0;
    if (!animation) return;
    if (fires ? RoleOf(Record(uint32_t(record)), R32(animation + kAnimationId)) != kFire
              : R32(animation + kAnimationId) != R32(Record(uint32_t(record)) + kRecordReload)) return;
    G<float>(animation + kAnimationSpeed) = float(G<uint16_t>(animation + kAnimationFrames)) / 60 / seconds;
}

bool game::FamasAt(uint32_t place) {
    if (!g_guns[kFamas].record || !place) return false;
    float nearest = 1e9f;
    bool famas = false;
    for (uint32_t i = 0; i < 4; i++) {
        uint32_t player = R32(kPlayerObjects + i * 4), controller = player ? R32(player + kPlayerController) : 0;
        uint32_t figure = controller ? R32(controller + kControllerHand) : 0;
        if (!figure) continue;
        float away = 0;
        for (uint32_t k = 0; k < 12; k += 4) away += std::abs(G<float>(figure + kObjectMatrix + 48 + k) - G<float>(place + k));
        if (away >= nearest) continue;
        nearest = away;
        int weapon = G<int8_t>(R32(player + kPlayerCharacter) + kWeaponInHand);
        famas = weapon > 0 && PcGunAt(uint32_t(weapon)) == int(kFamas);
    }
    return famas;
}

int game::PcGunChanging(bool up) {
    constexpr uint32_t kChange = 0xD0;  // word, in the first-person figure
    constexpr int kGoingDown = 2, kComingUp = 4;
    for (uint32_t i = 0; i < 4; i++) {
        uint32_t player = R32(kPlayerObjects + i * 4);
        uint32_t controller = player ? R32(player + kPlayerController) : 0;
        uint32_t figure = controller ? R32(controller + kControllerHand) : 0;
        if (!figure || G<int16_t>(figure + kChange) != (up ? kComingUp : kGoingDown)) continue;
        int weapon = G<int8_t>(R32(player + kPlayerCharacter) + kWeaponInHand);
        for (size_t g = 0; g < kGuns; g++)
            if (weapon > 0 && uint32_t(weapon) == g_guns[g].record && !g_guns[g].in_parts) return int(g);
        // the knife has its own draw sounds (pc_gun_sounds.cpp), in either look
        if (up && weapon == int(kKnifeRecord) && KnifeInPlay()) return kKnifeComingUp;
    }
    return -1;
}

uint32_t game::RopeOwner(uint32_t object) {
    for (uint32_t i = 0; i < 4 && object; i++) {
        const uint32_t player = R32(kPlayerObjects + i * 4), controller = player ? R32(player + kPlayerController) : 0;
        if (controller && R32(controller + kRope) == object)
            return RopeOut(controller) && g_hands[i].gun == &g_guns[kGuns + kLookGrapple] ? player : 0;
    }
    return 0;
}

uint32_t game::FlashOwner(uint32_t object) {
    constexpr uint32_t kFlash = 0x804;  // in the controller
    for (uint32_t i = 0; i < 4 && object; i++) {
        const uint32_t player = R32(kPlayerObjects + i * 4), controller = player ? R32(player + kPlayerController) : 0;
        if (!controller || R32(controller + kFlash) != object) continue;
        constexpr int kWatchLaser = 0x4E, kStrongWatchLaser = 0x4F;  // the glow on the watch goes with its beam
        const uint32_t held = R32(player + kPlayerCharacter);
        const int weapon = held ? G<int8_t>(held + kWeaponInHand) : 0;
        return g_hands[i].gun || weapon == kWatchLaser || weapon == kStrongWatchLaser ? R32(controller + kControllerHand) : 0;
    }
    return 0;
}

void game::RopeComesBack(uint32_t player, void (*update)(X86Context&, uint8_t*), X86Context& ctx, uint8_t* base, bool drawn) {
    constexpr uint32_t kState = kHookPlace + 0x18;  // u16: 0 for none
    uint32_t i = 0;
    while (i < 4 && (!player || R32(kPlayerObjects + i * 4) != player)) i++;
    const uint32_t controller = i < 4 ? R32(player + kPlayerController) : 0;
    if (!controller) return update(ctx, base);
    Reeled& back = g_back[i];
    const bool flies = G<uint8_t>(controller + kHookFlies) != 0, ours = g_hands[i].gun == &g_guns[kGuns + kLookGrapple];
    const bones::V now{G<float>(controller + kHookPlace), G<float>(controller + kHookPlace + 4), G<float>(controller + kHookPlace + 8)};
    if (std::exchange(back.flew, flies) && !flies && !G<uint16_t>(controller + kState) && ours) back.left = kBack, back.from = now;
    if (flies || G<uint16_t>(controller + kState) == 1 || !ours) back.left = 0;
    if (back.left <= 0) return update(ctx, base);
    static const uint32_t place = mem::AllocSystem(3 * sizeof(float));
    PlaceGunPoint(R32(controller + kControllerHand), 0, place, 0);
    const bones::V muzzle{G<float>(place), G<float>(place + 4), G<float>(place + 8)};
    const float part = 1 - back.left / kBack;
    const bones::V at = bones::Mix(back.from, muzzle, part * part * 0.97f);
    G<float>(controller + kHookPlace) = at.x, G<float>(controller + kHookPlace + 4) = at.y, G<float>(controller + kHookPlace + 8) = at.z;
    G<uint8_t>(controller + kHookFlies) = 1;  // for the update to show the rope
    update(ctx, base);
    G<uint8_t>(controller + kHookFlies) = 0;
    if (!drawn) back.left -= bones::FrameSeconds();
}

void game::PlaceGunPoint(uint32_t object, uint32_t point, uint32_t position, uint32_t matrix) {
    constexpr uint32_t kShells = 2;  // 0 and 4 are muzzles
    constexpr float kFlashAway = 1.6f;  // the PC's guns are shorter: as far as the console's, or the flash looks too big
    uint32_t i = point <= 4 ? PlayerOf(object) : 4;
    if (i == 4) return;
    uint32_t player = R32(kPlayerObjects + i * 4), character = player ? R32(player + kPlayerCharacter) : 0;
    int weapon = character ? G<int8_t>(character + kWeaponInHand) : 0, at_hand = weapon > 0 ? PcGunAt(uint32_t(weapon)) : -1;
    if (at_hand >= 0 && g_guns[at_hand].in_parts && !LookFor(uint32_t(weapon))) {
        if (point == kShells) return;
        bones::V by = Turned(g_held_parts[i].gun, kMuzzleShorter);
        for (uint32_t to : {position, matrix ? matrix + 48 : 0}) {
            if (!to) continue;
            G<float>(to) += by.x, G<float>(to + 4) += by.y, G<float>(to + 8) += by.z;
        }
        return;
    }
    if (!g_hands[i].gun || g_hands[i].pose.empty()) return;
    const Gun& gun = *g_hands[i].gun;
    // the XM8's laser leaves the round designator beside its scope, along the gun: both of the bone its muzzle is of
    constexpr float kDesignator[3] = {-0.627f, -0.0428f, 0.0004f}, kAlong[3] = {-0.9788f, 0.198f, 0.0525f};
    const bool laser = point == 4 && gun.traits.scope == Scope::Xm8 && CastsLaserSight();
    Gun::Point p = point == kShells ? gun.shells : gun.muzzle;
    if (laser) std::copy_n(kDesignator, 3, &p.at[0]), LaserSightIsOurs();
    const auto& m = g_hands[i].pose[p.bone].m;
    uint32_t eyes = EyeMatrix(gun, object);
    float local[3], at[3];
    for (int r = 0; r < 3; r++) local[r] = m[r][0] * p.at[0] + m[r][1] * p.at[1] + m[r][2] * p.at[2] + m[r][3];
    for (uint32_t k = 0; k < 3; k++) {
        at[k] = G<float>(eyes + 48 + k * 4);
        for (uint32_t axis = 0; axis < 3; axis++) at[k] += local[axis] * G<float>(eyes + axis * 16 + k * 4);
    }
    // on the same line from the camera, not from where the figure stands, which moves with the steps and the aim
    if (const uint32_t view = R32(kViews + i * 4); view && point != kShells && !laser)
        for (uint32_t k = 0; k < 3; k++) {
            const float camera = G<float>(view + kViewWorld + 48 + k * 4);
            at[k] = camera + (at[k] - camera) * kFlashAway;
        }
    for (uint32_t k = 0; k < 3; k++) G<float>(position + k * 4) = at[k];
    if (!matrix) return;
    for (uint32_t k = 0; k < 3; k++) G<float>(matrix + 48 + k * 4) = at[k];
    if (!laser) return;
    for (uint32_t k = 0; k < 3; k++) {
        G<float>(matrix + 32 + k * 4) = 0;
        for (uint32_t axis = 0; axis < 3; axis++)
            G<float>(matrix + 32 + k * 4) += (m[axis][0] * kAlong[0] + m[axis][1] * kAlong[1] + m[axis][2] * kAlong[2]) * G<float>(eyes + axis * 16 + k * 4);
    }
}

namespace {
void HookSmoke(uint32_t player, uint32_t controller, uint32_t object) {
    static bool was_out[4];
    const bool out = RopeOut(controller);
    if (std::exchange(was_out[player], out) || !out) return;
    static const uint32_t place = mem::AllocSystem(3 * sizeof(float));
    game::PlaceGunPoint(object, 0, place, 0);
    const uint32_t eyes = EyeMatrix(*g_hands[player].gun, object);
    game::GunSmoke({G<float>(place), G<float>(place + 4), G<float>(place + 8)},
                   {G<float>(eyes + 32), G<float>(eyes + 36), G<float>(eyes + 40)});
}
}  // namespace

void game::PcGunShot(uint32_t shooter) {
    for (uint32_t i = 0; shooter && i < 4; i++)
        if (R32(kPlayerObjects + i * 4) == shooter) g_held_parts[i].shot = std::chrono::steady_clock::now();
}

bool game::PosesHeldArms(uint32_t object) { return g_drawing.arms && g_drawing.figure == object; }

void game::PoseHeldArms(uint32_t instance) {
    const Gun& gun = *g_drawing.gun;
    if (gun.in_parts) return HoldHandguard(g_held_parts[g_drawing.player], g_drawing.figure, instance);
    const std::vector<Bone>& pose = g_hands[g_drawing.player].pose;
    const bones::M eyes = bones::Load(EyeMatrix(gun, g_drawing.figure));
    uint32_t world = R32(instance + bones::kWorld);
    if (!world || pose.size() != gun.bones) return;
    auto columns = [](const Bone& b) {
        auto column = [&](int c) { return bones::V{b.m[0][c], b.m[1][c], b.m[2][c]}; };
        return bones::M{{column(0), column(1), column(2)}, column(3)};
    };
    std::array<bones::M, kArmBones> placed;
    for (uint32_t i = 0; i < kArmBones; i++)
        placed[i] = bones::Then(bones::Then(columns(gun.arms[i].fit), columns(pose[gun.arms[i].bone])), eyes);
    // the PC's sleeves stay as they are while the hands turn in them, which would wring a wrist: the arm turns as well,
    // about its length, the bones' z
    for (uint32_t side : {0u, kArmSide}) {
        const bones::M fore = placed[side + 2], &hand = placed[side + 3];
        auto along = [&](int f, int h) { return bones::Dot(bones::Unit(fore.r[f]), bones::Unit(hand.r[h])); };
        float turn = std::atan2(along(1, 0) - along(0, 1), along(0, 0) + along(1, 1));
        float c = std::cos(turn), n = std::sin(turn);
        for (uint32_t bone : {side + 1, side + 2}) {
            const bones::V x = placed[bone].r[0], y = placed[bone].r[1];
            placed[bone].r[0] = x * c + y * n;
            placed[bone].r[1] = y * c - x * n;
        }
    }
    // a weapon's first frame: the figure is the last one's, whose arms ours did not fit (the knife after the AW50F
    // showed a whole arm across the view for a frame). Its draw starts out of the view anyway: none of them
    if (g_hands[g_drawing.player].fresh)
        for (bones::M& bone : placed) bone = {{}, eyes.t};
    for (uint32_t i = 0; i < kArmBones; i++) bones::Store(world + i * bones::kMatrixSize, placed[i]);
    // Bond's left sleeve in the missions is partly on a bone of its own, hinged far to the side of the forearm
    uint32_t rest = R32(R32(instance + bones::kModel) + kModelRest);
    bones::M sleeve = placed[kLeftForearm];
    bones::V at = bones::Load(rest + kLeftForearm * bones::kMatrixSize).t -
                  bones::Load(rest + kLeftSleeve * bones::kMatrixSize).t;
    sleeve.t = sleeve.t + sleeve.r[0] * at.x + sleeve.r[1] * at.y + sleeve.r[2] * at.z;
    bones::Store(world + kLeftSleeve * bones::kMatrixSize, sleeve);
    W32(instance + bones::kMade, R32(instance + bones::kMade) & ~kSkinMade);
}

// one part of the rifle look, its case drawn first this frame (held.gun). The console's walk and turn put its bolt and
// magazine centimetres off the case, which its small bolt hides and ours did not: so the bolt is drawn from the case,
// turned about its own line as the console's is and slid back only when turned, as a bolt is; the magazine as far off.
void DrawRiflePart(X86Context& ctx, const Gun& gun, HeldParts& held, const Waiting& p, uint32_t matrix) {
    constexpr float kBoltLine = 0.069f;                 // above the case's
    constexpr float kTurnFrom = 0.7f, kTurned = 1.05f;  // radians: no slide before, all of it after
    constexpr float kSlideMost = 0.16f;                 // metres back
    auto draw = [&](const Model& model) {
        W32(kMeshes + p.mesh * 4, model.data);
        g_drawing.inside = true;
        kernel::CallGuest(ctx, kDrawMesh, {p.item, matrix, 0});
        g_drawing.inside = false;
        W32(kMeshes + p.mesh * 4, p.own);
    };
    const bones::M& at = p.at;
    bones::M m = at;
    bones::V slid{};
    if (p.part == Part::kGun) {
        held.gun = at, held.drift = {};
    } else {
        const bones::M& g = held.gun;
        const bones::V x = bones::Unit(g.r[0]), y = bones::Unit(g.r[1]), z = bones::Unit(g.r[2]);
        if (p.part == Part::kBolt) {
            const float turn = std::atan2(bones::Dot(at.r[0], y), bones::Dot(at.r[0], x));
            const float c = std::cos(turn), n = std::sin(turn);
            float w = std::clamp((std::abs(turn) - kTurnFrom) / (kTurned - kTurnFrom), 0.0f, 1.0f);
            w = w * w * (3 - 2 * w);
            slid = z * (w * std::clamp(bones::Dot(at.t - g.t, z), -kSlideMost, 0.0f));
            const bones::V to = x * (n * kBoltLine) + y * ((1 - c) * kBoltLine) + slid;
            held.drift = at.t - g.t - to;
            m.r[0] = g.r[0] * c + g.r[1] * n, m.r[1] = g.r[1] * c - g.r[0] * n, m.r[2] = g.r[2];
            m.t = g.t + to;
        } else {
            m.t = at.t - held.drift;
        }
    }
    bones::Store(matrix, m);
    draw(p.part == Part::kGun ? gun.held : p.part == Part::kMagazine ? gun.magazine : gun.slide);
    if (p.part == Part::kBolt) {  // what is behind the bolt slides with it and does not turn
        bones::M cap = held.gun;
        cap.t = cap.t + slid;
        bones::Store(matrix, cap);
        draw(gun.cap);
    }
}

// the bolt first, which the magazine is placed from
void DrawWaiting(X86Context& ctx, const Gun& gun, HeldParts& held, uint32_t matrix) {
    const bones::M before = bones::Load(matrix);
    for (bool bolt : {true, false})
        for (uint32_t k = 0; k < held.waiting; k++)
            if ((held.wait[k].part == Part::kBolt) == bolt) DrawRiflePart(ctx, gun, held, held.wait[k], matrix);
    held.waiting = 0;
    bones::Store(matrix, before);
}

void game::EndHeldGun() {
    g_drawing = {};
}

bool game::DrawHeldGun(X86Context& ctx, uint32_t item, uint32_t matrix) {
    if (!g_drawing.gun || g_drawing.inside) return false;
    uint32_t mesh = item ? R32(item + 4) : 0;
    if (InGrenadeHand(*g_drawing.gun)) {
        const Grenade& grenade = kGrenades[g_drawing.gun - g_guns - kGuns - kLookK400];
        const uint32_t own = mesh ? R32(kMeshes + mesh * 4) : 0;
        if (!own) return false;
        const char* at = &G<char>(own + kMeshName);
        const std::string_view name(at, strnlen(at, kMeshNameSize));
        if (name == "Handle") return true;  // the lever, which the other's body has with it; the pin and its ring stay
        if (name != "Frag" && name != "Grenade") {  // the pin's ring swings as the view turns, about where it hangs
            if (!IsRing(name)) return false;
            const bones::M before = bones::Load(matrix);
            bones::Store(matrix, bones::Then(RingTurn(g_drawing.player, grenade.ring, grenade.hangs), before));
            g_drawing.inside = true;
            kernel::CallGuest(ctx, kDrawMesh, {item, matrix, 0});
            g_drawing.inside = false;
            bones::Store(matrix, before);
            return true;
        }
        const bones::M before = bones::Load(matrix);
        const float a = grenade.turn * std::numbers::pi_v<float> / 180, c = std::cos(a), s = std::sin(a);
        const bones::M turned{{{c, 0, -s}, {0, 1, 0}, {s, 0, c}}, {}};
        const float k = kGrenadeSize;
        const bones::M in{{{k, 0, 0}, {0, 1, 0}, {0, 0, k}}, {0, 0, grenade.in}};  // as tall
        bones::Store(matrix, bones::Then(bones::Then(bones::Then(grenade.in_hand, turned), in), before));
        W32(kMeshes + mesh * 4, g_drawing.gun->world.data);
        g_drawing.inside = true;
        kernel::CallGuest(ctx, kDrawMesh, {item, matrix, 0});
        g_drawing.inside = false;
        bones::Store(matrix, before);
        W32(kMeshes + mesh * 4, own);
        return true;
    }
    if (g_drawing.gun->in_parts) {
        const bool rifle = IsLook(*g_drawing.gun);
        Part part = mesh && R32(kMeshes + mesh * 4) ? PartOf(mesh, rifle) : Part::kOwn;
        if (part == Part::kOwn || part == Part::kNone) return part == Part::kNone;
        uint32_t own = R32(kMeshes + mesh * 4);
        Gun& gun = *g_drawing.gun;
        HeldParts& held = g_held_parts[g_drawing.player];
        if (rifle) {
            const bones::M at = bones::Load(matrix);
            const uint32_t frame = R32(game::kFrameCount);
            if (part != Part::kGun && held.case_frame != frame) {
                if (held.waiting && held.wait_frame != frame) DrawWaiting(ctx, gun, held, matrix);  // no case came for them
                held.wait_frame = frame;
                if (held.waiting < std::size(held.wait)) held.wait[held.waiting++] = {part, item, mesh, own, at};
                return true;
            }
            DrawRiflePart(ctx, gun, held, {part, item, mesh, own, at}, matrix);
            if (part == Part::kGun) {
                held.case_frame = frame;
                DrawWaiting(ctx, gun, held, matrix);
            }
            bones::Store(matrix, at);
            return true;
        }
        bool slides = part == Part::kGun && !gun.slide.mesh.empty() && pcmodel::Build(ctx, gun.slide, 1);
        if (part == Part::kGun) W32(gun.held.data + 0x10, Layout(gun.held).groups - slides);
        W32(kMeshes + mesh * 4, part == Part::kGun ? gun.held.data : gun.magazine.data);
        const bones::M before = bones::Load(matrix);
        FollowPart(held, part, matrix, g_drawing.figure);
        g_drawing.inside = true;
        kernel::CallGuest(ctx, kDrawMesh, {item, matrix, 0});
        if (slides) {
            bones::M m = before;
            m.t = m.t + Turned(m, kSlideWay * SlideBack(held));
            bones::Store(matrix, m);
            W32(kMeshes + mesh * 4, gun.slide.data);
            kernel::CallGuest(ctx, kDrawMesh, {item, matrix, 0});
        }
        g_drawing.inside = false;
        bones::Store(matrix, before);
        W32(kMeshes + mesh * 4, own);
        return true;
    }
    if (g_drawing.drawn || !mesh) return !g_drawing.arms;
    g_drawing.drawn = true;
    if (g_hands[g_drawing.player].fresh) return !g_drawing.arms;  // as its arms
    Gun& gun = *g_drawing.gun;
    Layout l(gun.held);
    gun.copy = (gun.copy + 1) % kCopies;
    uint32_t vertices = gun.held.data + l.copies_at + gun.copy * l.copy_size;
    Skin(gun, g_hands[g_drawing.player].pose, vertices);
    W32(kVertexBuffers + gun.held.vertex_buffer * 0x24 + 4, vertices);
    uint32_t own = R32(kMeshes + mesh * 4);
    W32(kMeshes + mesh * 4, gun.held.data);
    W32(gun.held.data + 0x10, g_drawing.arms ? gun.own_groups : l.groups);
    g_drawing.inside = true;
    kernel::CallGuest(ctx, kDrawMesh, {item, EyeMatrix(gun, g_drawing.figure), 0});
    g_drawing.inside = false;
    W32(kMeshes + mesh * 4, own);
    return !g_drawing.arms;  // which the game draws next
}

static Gun* GunOfMesh(X86Context& ctx, uint32_t mesh) {
    if (Gun* look = LookOfMesh(ctx, mesh)) return pcmodel::Build(ctx, look->world, 1) ? look : nullptr;
    if (!g_active || !mesh) return nullptr;
    for (Gun& gun : g_guns) {
        if (!gun.record) continue;
        if (!gun.world_mesh) {
            uint32_t found = kernel::CallGuest(ctx, kFindResource, {R32(Record(gun.record) + kRecordWorldMesh)});
            gun.world_mesh = found ? R32(found + 4) : kTableSize;
        }
        if (gun.world_mesh == mesh && pcmodel::Build(ctx, gun.world, 1)) return &gun;
    }
    return nullptr;
}

uint32_t game::WorldGun(X86Context& ctx, uint32_t mesh) {
    const Gun* gun = GunOfMesh(ctx, mesh);
    return gun ? gun->world.data : 0;
}

namespace game {  // gun_look.h, whose PartOf is a name of ours too
bool DrawingOwnGun();
uint32_t DrawnObject();
}

// The game has every weapon that lies about in a match upright, its origin 0.1 over the floor, so the magazines of most of
// ours stood in it.
uint32_t game::LyingGunMatrix(X86Context& ctx, uint32_t mesh, uint32_t matrix) {
    constexpr uint8_t kPickup = 0x2F;
    constexpr float kRests = 0.1f, kClear = 0.005f, kUpright = 0.5f;
    const uint32_t object = game::DrawnObject();
    if (!R32(kMultiplayer) || !matrix || !object || G<uint8_t>(object + bones::kObjectType) != kPickup || G<float>(matrix + 0x14) < kUpright) return matrix;
    const Gun* gun = GunOfMesh(ctx, mesh);
    if (!gun) return matrix;
    const float up = G<float>(matrix + 0x14);  // its size too
    const float lift = -gun->world.low * up - kRests + kClear;
    if (lift <= 0) return matrix;
    static const uint32_t ring = mem::AllocSystem(0x40 * 64);
    static uint32_t next = 0;
    const uint32_t out = ring + (next++ % 64) * 0x40;
    std::memcpy(&G<uint8_t>(out), &G<uint8_t>(matrix), 0x40);
    G<float>(out + 0x34) += lift;
    return out;
}

// Others' hands hold a gun's figure by its origin, the console's at the top of the grip. The P90's is 0.67 long and 0.31
// high beside the MP5K's 0.60 and 0.25, silencer and all, and has its origin low in the grip, so it rode above the hand;
// the silenced MP9 is 0.66 long beside the MAC-11's 0.45; the minigun's barrels passed under the rifle's left hand.
uint32_t game::WorldGunMatrix(uint32_t item, uint32_t matrix) {
    uint32_t mesh = item && matrix ? R32(item + 4) : 0;
    if (!mesh || game::DrawingOwnGun()) return matrix;
    const Gun* drawn = nullptr;
    for (uint32_t g = 0; g < kGuns; g++) {
        const Gun& gun = g_guns[g];
        if ((g_active && gun.record && gun.world_mesh == mesh) || (g < kPcGuns && g_mission[g].lender && mesh == kMissionSlot + g)) drawn = &gun;
    }
    if (!drawn || (RetroLooksWanted() && (drawn == &g_guns[kP90] || drawn == &g_guns[kFamas]) && LooksHere())) return matrix;
    float size = drawn->world_size, shift[3] = {drawn->world_shift[0], drawn->world_shift[1], drawn->world_shift[2]};
    if (size == 1 && !shift[0] && !shift[1] && !shift[2]) return matrix;
    constexpr uint32_t kMatrixBytes = 0x3C, kRing = 64;
    static const uint32_t ring = mem::AllocSystem(0x40 * kRing);
    static uint32_t next = 0;
    uint32_t out = ring + (next++ % kRing) * 0x40;
    for (uint32_t at = 0; at < kMatrixBytes; at += 4) {
        float v = G<float>(matrix + at);
        G<float>(out + at) = at < 0x30 && at % 16 < 12 ? v * size : v;
    }
    // the figure's own point at shift goes where its origin was: the grip into the hand
    for (uint32_t c = 0; c < 3; c++)
        for (uint32_t r = 0; r < 3; r++) G<float>(out + 0x30 + c * 4) += shift[r] * G<float>(matrix + r * 16 + c * 4);
    return out;
}

uint32_t game::PcGunText(uint32_t id) {
    constexpr uint32_t kTextSize = 0x40;
    if (id == kExplosiveText) {
        static uint32_t text = 0;
        if (!text) strcpy_s(&G<char>(text = mem::AllocSystem(kTextSize)), kTextSize, "Explosive");
        return text;
    }
    if (id < kFirstText || id >= kFirstText + kGuns * 2) return 0;
    static uint32_t texts = 0;
    if (!texts) {
        texts = mem::AllocSystem(uint32_t(kGuns) * 2 * kTextSize);
        for (uint32_t i = 0; i < kGuns * 2; i++) {
            const Traits& t = g_guns[i / 2].traits;
            strcpy_s(&G<char>(texts + i * kTextSize), kTextSize, i % 2 ? t.brief : t.name);
        }
    }
    return texts + (id - kFirstText) * kTextSize;
}

uint32_t game::PcGunName(size_t gun) { return PcGunText(kFirstText + uint32_t(gun) * 2); }

bool game::PcGunsOffered() { return PcContent() & kPcGunsToo; }

bool game::FamasOffered() { return PcContent() & kFamasToo; }

bool game::RetroGunsOffered() { return PcContent() & kRetroGunsToo; }

bool game::PcGunOffered(size_t gun) {
    if (gun == kSilencedMp9Gun && Mp9Here()) return false;  // the console's has the silencer
    return gun == kFamas ? FamasOffered() : IsRetroGun(int(gun)) ? RetroGunsOffered() : PcGunsOffered();
}

bool game::FamasHere() {
    if (!g_guns[kFamas].read) Read(g_guns[kFamas]);
    return g_guns[kFamas].good;
}

bool game::PcGunsHere() {
    for (size_t g = 0; g < kPcGuns; g++) {
        if (g == kFamas) continue;
        if (!g_guns[g].read) Read(g_guns[g]);
        if (!g_guns[g].good) return false;
    }
    return true;
}

bool game::RetroGunsHere() {
    for (Gun& gun : std::span(g_guns).subspan(kPcGuns, kRetroGuns)) {
        if (!gun.read) Read(gun);
        if (!gun.good) return false;
    }
    return true;
}

int game::GunSoundsOf(size_t gun) {
    if ((gun != kP90 && gun != kFamas) || !RetroLooksWanted() || !LooksHere()) return int(gun);
    return int(kGuns) + (gun == kP90 ? kLookP90 : kLookFamas);
}

bool game::RetroGrenades() { return RetroLooksWanted() && LooksHere(); }

bool game::HasRetroLook(uint32_t weapon) { return LookFor(weapon) != nullptr; }
pcmodel::Model* game::AiAwLook(size_t model) {
    if (!RetroLooksWanted() || !LooksHere() || model >= 5) return nullptr;
    return ModelsOf(g_guns[kGuns + kLookAiAw])[model];
}

// the knife's look keeps the knife's own picture
static const Gun* PictureLook(const Gun* look) { return look == &g_guns[kGuns + kLookKnife] ? nullptr : look; }

int game::GunPictureAt(uint32_t record) {
    const Gun* look = PictureLook(LookFor(record));
    return look ? int(look - g_guns) : PcGunAt(record);
}

int game::GunPictureOf(uint32_t weapon) {
    const int gun = weapon >= kPcGun && weapon < kPcGun + kGuns ? int(weapon - kPcGun) : -1;
    const Gun* look = PictureLook(LookFor(weapon, gun));
    return look ? int(look - g_guns) : gun;
}

uint32_t game::OwnWeaponWord(uint32_t weapon, uint32_t offset) { return OwnWord(weapon, offset); }

void game::TakeBackPcGuns() {
    TakeBack();
    TakeBackKnife();
    TakeBackExpBow();
    SilenceMp9(Record(kMp9Silenced));
}

// (weapon): the weapon Bond gets in a mission for one given or picked up, by the upgrades earned. Whoever had completed
// the last mission got the automatic Glock (0x0C) for every Glock 17 of every mission from then on. The Glock stays what
// it is, whatever the codename has kept; Drake's spacesuit is the reward now (pc_fighters.cpp).
X86_EXTERN_FUNC(__imp__sub_000B9BF0);
X86_FUNC(sub_000B9BF0) {
    constexpr uint32_t kGlock = 0x0A, kAutoGlock = 0x0C;
    if (kernel::R32(ctx.esp + 4) == kGlock || (kernel::R32(ctx.esp + 4) == kAutoGlock && game::PcGunAt(kAutoGlock) < 0)) return kernel::Return(ctx, kGlock, 0);
    __imp__sub_000B9BF0(ctx, base);
}

// (player, weapon): the weapon a person in a match gets for one picked up. A player who has earned the better sniper rifle,
// pistol and others of the campaign gets that one instead, by the weapon's number, so the AW50F in the tactical sniper
// rifle's record became the improved rifle itself. One of ours stays itself, and the console's stays plain while its
// better one's record is lent to one of ours. The Glock 17 becomes another too (0x0D), by its number before this.
X86_EXTERN_FUNC(__imp__sub_000B9D40);
X86_FUNC(sub_000B9D40) {
    constexpr uint32_t kGlock = 0x0A, kAutoGlock = 0x0C, kOtherGlock = 0x0D;
    const uint32_t weapon = kernel::R32(ctx.esp + 8);
    __imp__sub_000B9D40(ctx, base);
    if (uint16_t(ctx.eax) == kAutoGlock && game::PcGunAt(kAutoGlock) < 0) ctx.eax = kGlock;  // it is nowhere in the game
    if (game::IsExpBow(uint16_t(weapon))) ctx.eax = weapon;
    if (!g_active) return;
    if (uint16_t(weapon) == kOtherGlock && game::PcGunAt(kGlock) >= 0) ctx.eax = kGlock;
    else if (game::PcGunAt(uint16_t(weapon)) >= 0 || game::PcGunAt(uint16_t(ctx.eax)) >= 0 ||
             (IsSecondMode(uint16_t(ctx.eax) + 1) && game::PcGunAt(uint16_t(ctx.eax) + 1) >= 0))
        ctx.eax = weapon;
}

// (weapon): the stance a computer player in a match takes with it (0x1F370 keeps it in its own +0xBE). The game tells it
// by the weapon's number, so a gun lent a pistol's record was held as a pistol: a lent record is held as its own lender
X86_EXTERN_FUNC(__imp__sub_0001EDB0);
X86_FUNC(sub_0001EDB0) {
    const uint32_t arg = ctx.esp + 4;
    const uint32_t weapon = kernel::R32(arg);
    // the FAMAS's second mode too, the record after its own, which the game would hold as that record's own weapon
    const int gun = game::PcGunAt(uint16_t(weapon));
    if (gun >= 0 && g_active) W32(arg, (weapon & 0xFFFF0000u) | g_guns[gun].lender);
    if (uint16_t(weapon) == game::kKnifeRecord && game::KnifeInPlay()) W32(arg, (weapon & 0xFFFF0000u) | 1);  // the fists'
    if (game::IsExpBow(uint16_t(weapon))) W32(arg, (weapon & 0xFFFF0000u) | game::kBow);
    __imp__sub_0001EDB0(ctx, base);
    W32(arg, weapon);
}

// The grapple has nothing in others' hands, which aimed empty: it is our gun there in a match. It reaches less far there
// than the game's 50 m, half a map: every point has ground to stand on within 17 m.
void game::LendGrapple() {
    constexpr uint32_t kGrapple = 0x50;  // and the longer one after it
    constexpr float kGrappleReach = 22;
    if (std::ranges::find(g_lent, kGrapple, &Lent::record) != g_lent.end()) return;
    const bool ours = LookFor(kGrapple, -1) != nullptr;
    for (const uint32_t record : {kGrapple, kGrapple + 1}) {
        const uint8_t* at = &G<uint8_t>(Record(record));
        g_lent.push_back({record, {at, at + kRecordSize}});
        if (ours) W32(Record(record) + kRecordWorldMesh, kSpareMesh + uint32_t(kGuns) + kLookGrapple);
        if (R32(kMultiplayer)) G<float>(Record(record) + kRecordRange) = kGrappleReach;
    }
}

void game::LendPcGuns(std::span<uint32_t> weapons) {
    if (std::ranges::find(g_lent, kMp9Silenced, &Lent::record) == g_lent.end()) SilenceMp9(Record(kMp9Silenced));
    std::ranges::transform(weapons, weapons.begin(), WithoutPcMp9);
    const std::vector<uint32_t> loadouts = LoadoutConsoleWeapons();
    LendExpBow(weapons);
    auto taken = [&](uint32_t record) {
        uint32_t mesh = R32(Record(record) + kRecordWorldMesh);
        if (IsSpare(record)) mesh = 0;  // it gets one of ours
        for (std::span<const uint32_t> of : {std::span<const uint32_t>(weapons), std::span<const uint32_t>(loadouts)})
            for (uint32_t w : of)
                if (w == record || (IsSecondMode(record) && w == record - 1 && PcGunAt(w) < 0) || (w < kPcGun && mesh && R32(Record(w) + kRecordWorldMesh) == mesh)) return true;
        return std::ranges::any_of(g_guns, [&](const Gun& gun) {
            return gun.record == record || (gun.record && gun.in_parts && gun.record + 1 == record);
        });
    };
    for (size_t n = 0; n < kGuns; n++) {
        const size_t g = n == 0 ? kFamas : n <= kFamas ? n - 1 : n;  // the one with the fewest to choose from first
        Gun& gun = g_guns[g];
        if (!PcGunOffered(g) || std::ranges::find(weapons, kPcGun + uint32_t(g)) == weapons.end()) continue;
        uint32_t record = gun.lender;
        const bool rocket = gun.traits.rocket > 0;
        for (uint32_t other : rocket ? std::span<const uint32_t>() : gun.in_parts ? std::span<const uint32_t>(kTwoModeLenders) : kOtherLenders)
            if (taken(record)) record = other;
        const bool spare = taken(record);
        if (spare)
            for (uint32_t other : rocket ? std::span<const uint32_t>(kRocketSpares) : gun.in_parts ? std::span<const uint32_t>(kTwoModeSpares) : kSpareRecords)
                if (taken(record)) record = other;
        if (taken(record)) {  // never over another weapon
            LOGR("pc guns: no record left for %s", gun.traits.name);
            std::ranges::replace(weapons, kPcGun + uint32_t(g), 0x06u);
            continue;
        }
        // the mesh on the ground tells whose it is, so it stays the lender's
        uint32_t mesh = spare ? kSpareMesh + uint32_t(g) : R32(Record(record) + kRecordWorldMesh);
        if (gun.in_parts) LendModes(gun, record);
        else LendRecord(gun, record, gun.traits.like);
        W32(Record(record) + kRecordWorldMesh, mesh);
        if (gun.in_parts) W32(Record(record + 1) + kRecordWorldMesh, mesh);
        if (record == kSleepRecord) LikeLender(gun.lender);
        std::ranges::replace(weapons, kPcGun + uint32_t(g), record);
        g_active = true;
        LOGR("pc guns: %s in play as weapon %X", gun.traits.name, record);
    }
    LendKnife(weapons);
    LendGrapple();
}

void game::FreePcGuns(X86Context& ctx) {
    for (Gun& gun : g_guns) {
        for (Model* m : ModelsOf(gun)) {
            FreeMeshBuffers(ctx, m->vertex_buffer, m->index_buffer);
            m->vertex_buffer = m->index_buffer = 0;
            m->tried = false;
        }
        gun.world_mesh = 0;
        const uint32_t slot = kMeshes + (kSpareSlot + uint32_t(&gun - g_guns)) * 4;
        if (gun.resource && gun.world.data && R32(slot) == gun.world.data) W32(slot, 0);
    }
    for (Hands& hands : g_hands) hands.gun = nullptr;
    g_rounds = 0;
    if (!MissionGuns()) return;
    for (uint32_t g = 0; g < kPcGuns; g++)
        if (g_mission[g].lender) W32(kMeshes + (kMissionSlot + g) * 4, 0);
    TakeBack();
}

void game::ForgetPcGunBuffers() {
    for (Gun& gun : g_guns)
        for (Model* m : ModelsOf(gun)) m->vertex_buffer = m->index_buffer = 0;
}

namespace {

// the lender whose figure and mesh the level has, and that mesh's resource; null if none
const Lender* LenderOf(X86Context& ctx, size_t gun, uint32_t& resource) {
    constexpr uint32_t kAims = 0x1A, kAimsGrenade = 0x1B, kReloading = 0xA4;  // what LendModes takes of them
    auto loaded = [&](uint32_t id) { return kernel::CallGuest(ctx, kFindResource, {id}) != 0; };
    if (g_guns[gun].in_parts && !(Loaded(ctx, kAims) && loaded(R32(Record(kAimsGrenade) + kReloading)))) return nullptr;
    for (const Lender& lender : kMissions[gun].lenders) {
        resource = kernel::CallGuest(ctx, kFindResource, {R32(Record(lender.mesh) + kRecordWorldMesh)});
        if (resource && Loaded(ctx, lender.weapon)) return &lender;
    }
    return nullptr;
}

}  // namespace

void game::LendMissionGuns(X86Context& ctx) {
    constexpr uint32_t kLevel = 0x1F6588, kShot = 0x60, kAmmo = 0x90;
    TakeBackKnife();  // whose record is one of theirs
    TakeBackExpBow();
    TakeBack();
    SilenceMp9(Record(kMp9Silenced));
    if (R32(kMultiplayer)) return;
    for (uint32_t g = 0; g < kPcGuns; g++) {
        Gun& gun = g_guns[g];
        const Mission& mission = kMissions[g];
        if (g == kSilencedMp9Gun && Mp9Here()) continue;
        if (!mission.levels.empty() && std::ranges::find(mission.levels, R32(kLevel)) == mission.levels.end()) continue;
        if (!gun.read) Read(gun);
        uint32_t theirs = 0, slot = kMissionSlot + g;
        const Lender* lender = gun.good ? LenderOf(ctx, g, theirs) : nullptr;
        if (!lender || R32(kMeshes + slot * 4) || !pcmodel::Build(ctx, gun.world, 1)) continue;
        uint32_t& resource = g_mission[g].resource;
        if (!resource) resource = mem::AllocSystem(kResourceSize);
        for (uint32_t i = 0; i < kResourceSize; i += 4) W32(resource + i, R32(theirs + i));
        W32(resource + 4, slot);
        W32(kMeshes + slot * 4, gun.world.data);
        if (gun.in_parts) LendModes(gun, mission.record);
        else LendRecord(gun, mission.record, lender->weapon);
        if (!gun.in_parts && g != kP90) {  // it aims as in a match, not as the lender
            constexpr uint32_t kZoom = 0x88, kToScope = 0xB8;
            for (uint32_t field : {kZoom, kToScope}) W32(Record(mission.record) + field, OwnWord(gun.traits.like, field));
        }
        if (g == kP90) {  // its own flash, not the lender's: the SG 552's large cross filled the screen this close
            for (uint32_t flash : {0x48u, 0x4Cu}) W32(Record(mission.record) + flash, R32(Record(gun.traits.like) + flash));
        }
        for (uint32_t record : {mission.record, mission.record + gun.in_parts}) {
            W32(Record(record) + kRecordWorldMesh, kMissionMesh + g);
            W32(Record(record) + kShot, kMissionShot + g);
            G<uint8_t>(Record(record) + kAmmo) = mission.ammo;
        }
        g_mission[g].lender = lender->weapon;
        LOGR("pc guns: %s in the mission as weapon %X, like %X", gun.traits.name, mission.record, lender->weapon);
    }
}

bool game::MissionGuns() {
    return std::ranges::any_of(g_mission, [](const InMission& mission) { return mission.lender != 0; });
}

bool game::GrappleGunShown(uint32_t player) {
    constexpr uint32_t kGrapple = 0x50;  // and the longer one after it
    const uint32_t character = player ? R32(player + kPlayerCharacter) : 0;
    const uint32_t held = character ? G<uint8_t>(character + kWeaponInHand) : 0;
    return (held == kGrapple || held == kGrapple + 1) && g_guns[kGuns + kLookGrapple].good;
}

bool game::HasRedDot(uint32_t record) {
    const int gun = record ? PcGunAt(record) : -1;
    return gun == int(kP90) || gun == int(kMinigun);
}

uint32_t game::MissionRecord(size_t gun) { return kMissions[gun].record; }

uint32_t game::MissionGunLender(size_t gun) { return gun < kPcGuns ? g_mission[gun].lender : 0; }

uint32_t game::MissionGunMesh(size_t gun) { return g_mission[gun].resource; }

game::ShotAsLender::ShotAsLender(uint32_t contact) {
    constexpr uint32_t kContactObject = 0x4C, kObjectType = 0xDB, kObjectData = 0xBC, kShotRecord = 0x38;
    constexpr uint8_t kShot = 5;
    if (!contact || R32(kMultiplayer) || !MissionGuns()) return;
    uint32_t shot = R32(contact + kContactObject);
    if (!shot || G<uint8_t>(shot + kObjectType) != kShot) return;
    uint32_t data = R32(shot + kObjectData), r = data ? R32(data + kShotRecord) : 0;
    if (r < kRecords || (r - kRecords) % kRecordSize) return;
    int gun = PcGunAt((r - kRecords) / kRecordSize);
    if (gun < 0 || !MissionGunLender(size_t(gun))) return;
    record = r;
    own = G<uint16_t>(r);
    G<uint16_t>(r) = uint16_t(g_mission[gun].lender);
}

game::ShotAsLender::~ShotAsLender() {
    if (record) G<uint16_t>(record) = own;
}

game::HeldGun game::PcGunHeldBy(uint32_t object) {
    constexpr uint32_t kHandState = 0xD0;  // word, in the first-person figure
    for (uint32_t i = 0; object && i < 4; i++) {
        if (R32(kPlayerObjects + i * 4) != object) continue;
        uint32_t character = R32(object + kPlayerCharacter), controller = R32(object + kPlayerController);
        uint32_t figure = controller ? R32(controller + kControllerHand) : 0;
        int weapon = character ? G<int8_t>(character + kWeaponInHand) : 0;
        const int gun = weapon > 0 ? PcGunAt(uint32_t(weapon)) : -1;
        return {gun, figure ? G<int16_t>(figure + kHandState) : int16_t(0), gun < 0 ? 0 : g_guns[gun].traits.pause};
    }
    return {};
}

void game::ShowPcGunRounds(X86Context& ctx, uint32_t panel, uint32_t player) {
    constexpr uint32_t kItemCount = 0x18, kItems = 8;       // in the panel
    constexpr uint32_t kRoundsLeft = 5, kRoundsOfClip = 6;  // items
    constexpr uint32_t kItemTexture = 0x0C;                 // in an item: a slot of the texture table
    if (R32(kMultiplayer) || G<uint16_t>(panel + kItemCount) <= kRoundsOfClip) return;
    uint32_t character = R32(player + kPlayerCharacter);
    int gun = character && MissionGuns() ? PcGunAt(G<uint8_t>(character + kWeaponInHand)) : -1;
    if (gun >= 0 && g_guns[gun].spins && !game::Opt().ammo_counter) {  // no sheet has that many: the number alone
        constexpr uint32_t kLayer = 0x38;
        for (uint32_t i : {kRoundsLeft, kRoundsOfClip})
            if (uint32_t item = R32(R32(panel + kItems) + i * 4)) G<uint8_t>(item + kLayer) = 0xFF;
    }
    bool held = gun == int(kP90);
    if (!held && !g_rounds) return;
    for (uint32_t i : {kRoundsLeft, kRoundsOfClip}) {
        uint32_t item = R32(R32(panel + kItems) + i * 4), sheet = item ? R32(item + kItemTexture) : 0;
        if (!sheet || sheet >= kTableSize || held == (sheet == g_rounds)) continue;
        if (held && !g_rounds) {
            g_rounds = MakeRounds(ctx, sheet);
            if (!g_rounds) return;
            g_game_rounds = sheet;
        }
        W32(item + kItemTexture, held ? g_rounds : g_game_rounds);
    }
}

// the mesh resource of a gun in a spare record, as the knife has one (knife.cpp): 0 for any other id
uint32_t SpareResource(X86Context& ctx, uint32_t id) {
    const uint32_t g = id - kSpareMesh;
    if (g != kGuns + kLookGrapple && (g >= kGuns || !g_guns[g].record)) return 0;
    Gun& gun = g_guns[g];
    if (!gun.good) return 0;
    const uint32_t slot = kSpareSlot + g;
    if (gun.resource && gun.world.data && R32(kMeshes + slot * 4) == gun.world.data) return gun.resource;
    if (!pcmodel::Build(ctx, gun.world, 1)) return 0;
    constexpr uint32_t kDesertEagle = 0x10;  // loaded in every match; ours is like it but for its mesh
    uint32_t like = kernel::CallGuest(ctx, kFindResource, {R32(Record(kDesertEagle) + kRecordWorldMesh)});
    if (!like) return 0;
    if (!gun.resource) gun.resource = mem::AllocSystem(kResourceSize);
    for (uint32_t i = 0; i < kResourceSize; i += 4) W32(gun.resource + i, R32(like + i));
    W32(gun.resource + 4, slot);
    W32(kMeshes + slot * 4, gun.world.data);
    return gun.resource;
}

// what a resource is loaded as, cdecl (id)
X86_EXTERN_FUNC(__imp__sub_0006B610);
X86_FUNC(sub_0006B610) {
    if (uint32_t knife = game::KnifeResource(ctx, R32(ctx.esp + 4))) return kernel::Return(ctx, knife, 0);
    if (uint32_t spare = SpareResource(ctx, R32(ctx.esp + 4))) return kernel::Return(ctx, spare, 0);
    uint32_t gun = R32(ctx.esp + 4) - kMissionMesh;
    if (gun < game::kPcGuns && g_mission[gun].lender) return kernel::Return(ctx, g_mission[gun].resource, 0);
    __imp__sub_0006B610(ctx, base);
}

// A computer player asks what its weapon allows, cdecl (its thinking, the character first). The pistols, by the number of
// their record, get a second between bursts of a shot or two: not an automatic gun of ours that has borrowed one.
const Gun* ComputerGun(uint32_t thinking) {
    uint32_t object = R32(thinking), character = object ? R32(object + kPlayerCharacter) : 0;
    int gun = character && R32(kMultiplayer) ? game::PcGunAt(G<uint8_t>(character + kWeaponInHand)) : -1;
    return gun >= 0 && g_guns[gun].traits.burst == kUntilReleased ? &g_guns[gun] : nullptr;
}

// the frames until its next shot, of the rate the game runs at
X86_EXTERN_FUNC(__imp__sub_00066E90);
X86_FUNC(sub_00066E90) {
    const Gun* gun = ComputerGun(R32(ctx.esp + 4));
    __imp__sub_00066E90(ctx, base);
    if (gun && gun->traits.pause) ctx.eax = std::max(uint32_t(float(gun->traits.pause) * G<float>(game::kRateOver60) + 0.5f), 1u);
}

// and how many shots its burst has
X86_EXTERN_FUNC(__imp__sub_00066F10);
X86_FUNC(sub_00066F10) {
    constexpr uint32_t kBurst = 3;  // the SG552's, which most of them borrow
    const Gun* gun = ComputerGun(R32(ctx.esp + 4));
    __imp__sub_00066F10(ctx, base);
    if (gun) ctx.eax = std::max(ctx.eax & 0xFFFF, kBurst);
}

// a player gets a weapon, cdecl (its own, weapon, rounds): the first FAMAS or RetroWars gun of a match comes with
// two magazines to spare, or as many rounds as its kind allows
X86_EXTERN_FUNC(__imp__sub_000BA5E0);
X86_FUNC(sub_000BA5E0) {
    if (game::NoShaver(R32(ctx.esp + 8) & 0xFFFF)) return kernel::Return(ctx, ctx.eax & ~0xFFu, 0);  // al: not taken
    constexpr uint32_t kGlock = 0x0A, kAutoGlock = 0x0C;
    if ((R32(ctx.esp + 8) & 0xFFFF) == kAutoGlock && game::PcGunAt(kAutoGlock) < 0) W32(ctx.esp + 8, kGlock);
    constexpr uint32_t kMagazines = 3;
    int gun = R32(kMultiplayer) ? game::PcGunAt(R32(ctx.esp + 8) & 0xFFFF) : -1;
    if (gun == int(game::kFamas) || game::IsRetroGun(gun)) {
        uint32_t rounds = ctx.esp + 12, carried = R32(ctx.esp + 4) + kRounds + g_guns[gun].record * 12;
        if (!G<uint8_t>(carried + 2)) W32(rounds, std::max(R32(rounds) & 0xFFFF, g_guns[gun].traits.clip * kMagazines));
    }
    // the XM29's launcher comes loaded: its mode cannot be chosen without a grenade, and those lie about as a pickup of
    // their own. A player who starts with it gets them from the game right after.
    constexpr uint32_t kAims = 0x1A, kAimsGrenade = 0x1B, kOfSpawn = 0x9D617, kGiveRounds = 0xBA790;  // cdecl (its own, weapon, rounds)
    // a crossbow laid out has two loads, one with exploding arrows more
    if (game::IsExpBow(R32(ctx.esp + 8) & 0xFFFF)) {
        const uint32_t laid = G<uint16_t>(Record(game::kExpBow) + 0x92) * 2u, rounds = ctx.esp + 12;
        if ((R32(rounds) & 0xFFFF) == laid) W32(rounds, laid / 2 + game::kExpBowSpare);
    }
    const uint32_t own = R32(ctx.esp + 4), has = own + kRounds + kAims * 12 + 2;
    const bool first = R32(kMultiplayer) && (R32(ctx.esp + 8) & 0xFFFF) == kAims && R32(ctx.esp) != kOfSpawn && !G<uint8_t>(has);
    {
        game::AutoSwitchRule rule(own);
        __imp__sub_000BA5E0(ctx, base);
    }
    if (!first || !G<uint8_t>(has)) return;
    const X86Context after = ctx;
    kernel::CallGuest(ctx, kGiveRounds, {own, kAimsGrenade, G<uint16_t>(Record(kAimsGrenade) + 0x92)});
    ctx = after;
}

namespace {

// the game stops a burst when the trigger is let go: the FAMAS's goes on to its third round
void HoldBurst(X86Context& ctx, uint16_t player) {
    constexpr ULONGLONG kBurst = 170;  // ms
    static struct {
        bool down = false;
        ULONGLONG since = 0;
    } triggers[4];
    uint32_t figure = R32(kPlayerObjects + player * 4), character = figure ? R32(figure + kPlayerCharacter) : 0;
    int weapon = character ? G<int8_t>(character + kWeaponInHand) : 0;
    uint32_t famas = g_guns[game::kFamas].record;
    auto& trigger = triggers[player];
    bool down = (ctx.eax & 0xFFFF) != 0;
    if (!famas || weapon != int(famas)) {
        trigger = {down, 0};
        return;
    }
    ULONGLONG now = GetTickCount64();
    if (down && !trigger.down) trigger.since = now;
    trigger.down = down;
    if (!down && now - trigger.since < kBurst) ctx.eax = (ctx.eax & 0xFFFF0000) | 1;
}

}  // namespace

void game::HoldFire(X86Context& ctx, uint16_t player, uint32_t action, uint32_t which) {
    constexpr uint32_t kFireAction = 9;
    if (action != kFireAction || player >= 4) return;
    if (PhoneInHand(R32(kPlayerObjects + player * 4))) return void(ctx.eax &= 0xFFFF0000);  // it has nothing to fire
    if (!InPlay()) return;
    Hands& hands = g_hands[player];
    if (which == 1) HoldBurst(ctx, player);
    if (which == 1) g_triggers[player] = (ctx.eax & 0xFFFF) != 0;
    if (!hands.gun || !hands.gun->spins) return;
    // Not drawn of late: the player is at a turret or driving a mini-vehicle, whose own gun fires as the game's does. The
    // minigun stays the weapon in hand all the while, its barrels still.
    constexpr auto kUnseen = std::chrono::milliseconds(250);
    if (std::chrono::steady_clock::now() - hands.last > kUnseen) return;
    if (which == 1) hands.trigger = (ctx.eax & 0xFFFF) != 0;
    if (hands.rounds <= 0) return;
    // the press was before the barrels were ready: it counts for as long as it is held
    ctx.eax = (ctx.eax & 0xFFFF0000) | (hands.spin == 1 && hands.trigger ? 1 : 0);
}

bool game::KnifeLooked() { return LookFor(kKnifeRecord, -1) != nullptr; }

bool game::KnifePoking(uint32_t object) {
    for (uint32_t i = 0; object && i < 4; i++)
        if (R32(kPlayerObjects + i * 4) == object) return g_hands[i].gun == &g_guns[kGuns + kLookKnife] && g_hands[i].slash == 2;
    return false;
}

// how much more than others the weapon in that player's hand sways: RetroWars's grenades in the console's hands as its knife
float game::SwayMore(uint32_t player) {
    const uint32_t object = player < 4 ? R32(kPlayerObjects + player * 4) : 0;
    const uint32_t character = object ? R32(object + kPlayerCharacter) : 0;
    const int weapon = character ? G<int8_t>(character + kWeaponInHand) : 0;
    const Gun* look = weapon > 0 ? LookFor(uint32_t(weapon)) : nullptr;
    return look && InGrenadeHand(*look) ? 1.6f : 1;
}
