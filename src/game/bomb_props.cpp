// Bomb Defusal's bomb, pliers and defuse kit: see bomb_props.h. The models are ours (tools/gadgets/make_bomb.py, make_defuse_kit.py). In the level the
// bomb is an object of our own, made of the grapple's rope as grapple_ropes.cpp makes its own, so its room, its light and
// whether it is in view are the game's; its mesh is drawn in the rope's place. On the back and in others' hands it is
// drawn with the character. In the hands of a player here the weapon's figure lends its arms: the weapon goes down out of
// the view, its bones are set to bomb_hands.cpp's and its parts are not drawn until the act is over.
#include "game/bomb_props.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string_view>

#include "common/match_slots.h"
#include "common/save_keep.h"
#include "core/log.h"
#include "game/bomb_draw.h"
#include "game/bomb_hands.h"
#include "game/bones.h"
#include "game/fpsfixes/step.h"
#include "game/gadget_body.h"
#include "game/gun_look.h"
#include "game/knife.h"
#include "game/play_clock.h"
#include "game/weapon_sets.h"
#include "game/weapon_sway.h"
#include "kernel/memory.h"

namespace {

using namespace bones;
using game::BombAct;
using kernel::W32;

constexpr uint32_t kMeshes = 0x2A0E68, kDrawMesh = 0xDDE50, kFindResource = 0x6B610;
constexpr uint32_t kViews = 0x1F661C, kPlayers = 0x1F6654, kFirstObject = 0x1DF34C, kNextObject = 0x14, kFirstRoom = 0x1F6674;
constexpr uint32_t kViewWorld = 0x108;
// an object
constexpr uint32_t kOwner = 0x1C, kMatrix = 0x70, kObjectModel = 0xB4, kDrawing = 0xCC, kColour = 0xDC, kCentre = 0x60, kRadius = 0x6C, kScale = 0xC4;
constexpr uint32_t kHidden = 0x10, kInAnyRoom = 0x8000;
constexpr uint32_t kController = 0xBC, kFigure = 0x778, kInstance = 0x58, kInHand = 0x52;
constexpr uint32_t kSkeletons = 0x1D7578, kModelSkeleton = 0x2C, kSkeletonBones = 2;  // bytes, the last two
constexpr uint32_t kArmBones = 37, kLeftForearm = 2, kLeftSleeve = 37, kModelRest = 0x24, kSkinMade = 8, kArmsMesh = 0x30;
constexpr uint32_t kWeapons = 0x18CFA0, kWeaponSize = 0x10C, kWorldMesh = 0x80;

// in the files' order (tools/gadgets/make_bomb.py)
enum : size_t { kBody, kWire, kCutWire = kWire + 3, kFar = kCutWire + 3, kSigns, kLight = kSigns + 12, kLamp, kBombParts };
constexpr auto kBomb = [] {
    std::array<game::GadgetBody::Part, kBombParts> parts{};
    parts.fill({nullptr, false, false, int(kBody)});
    parts[kBody].like = -1;
    for (size_t i = kSigns; i < kBombParts; i++) parts[i].like = int(kSigns);
    parts[kSigns] = {nullptr, false, true};
    return parts;
}();
constexpr game::GadgetBody::Part kPliers[] = {{nullptr}, {nullptr, false, false, 0}};
// the kit's (tools/gadgets/make_defuse_kit.py): two of a kind for the two leads, and at work and found
enum : size_t { kKitBody, kKitScreen, kKitKeys = kKitScreen + 2, kClip, kLead = kClip + 2, kFigure0 = kLead + 2, kFound0 = kFigure0 + 10, kMark = kFound0 + 10, kKitParts = kMark + 2 };
constexpr auto kKit = [] {
    std::array<game::GadgetBody::Part, kKitParts> parts{};
    parts.fill({nullptr, false, true});
    parts[kKitBody] = {nullptr};
    for (size_t i = 0; i < 2; i++) parts[kClip + i] = {nullptr}, parts[kLead + i] = {nullptr, false, false, int(kClip + i)};
    for (size_t i = 1; i < 10; i++) parts[kFigure0 + i].like = int(kFigure0), parts[kFound0 + i].like = int(kFound0);
    return parts;
}();
constexpr uint32_t Magic(const char (&s)[5]) { return uint32_t(s[0]) | uint32_t(s[1]) << 8 | uint32_t(s[2]) << 16 | uint32_t(s[3]) << 24; }
game::GadgetBody g_bomb{"bomb", L"bomb.pcg", Magic("BMB2"), nullptr, kBomb};
game::GadgetBody g_pliers{"pliers", L"pliers.pcg", Magic("PLR1"), nullptr, kPliers};
game::GadgetBody g_kit{"defuse kit", L"defuse_kit.pcg", Magic("DFK1"), nullptr, kKit};
// Demolition's antenna and the radio post beside it at a site, and what the blast leaves of both (make_dish.py,
// make_dish_wreck.py, make_bomb_site.py). All stand where the game's own antenna does.
constexpr uint32_t kAntennaMeshes[] = {0x200064E, 0x200033F};  // the second is Demolition's own copy
constexpr game::GadgetBody::Part kWhole[] = {{nullptr}};
game::GadgetBody g_dish{"antenna", L"dish.pcg", Magic("DSH1"), nullptr, kWhole};
game::GadgetBody g_wreck{"wrecked antenna", L"dish_wreck.pcg", Magic("DSW1"), nullptr, kWhole};
game::GadgetBody g_post{"radio post", L"bomb_site.pcg", Magic("BST1"), nullptr, kWhole};
game::GadgetBody g_post_wreck{"wrecked radio post", L"bomb_site_wreck.pcg", Magic("BSW1"), nullptr, kWhole};
std::optional<std::array<uint32_t, 2>> g_antenna;  // the level's numbers of those meshes, 0 for none, once looked for

struct World {
    bool shown = false, placed = false;
    game::BombPlace place;
    M at = kSame;
    uint32_t object = 0, model = 0;
    std::array<uint8_t, 3> light{};  // its room's
    bool glowed = false;
};
struct Doing {
    BombAct act = BombAct::None;
    float part = 0;
    uint32_t frame = 0;  // it was told last
    float lean = 0;      // how far the figure is down over it
    uint32_t leaned = 0;
    M before = kSame;    // the ground it works on, before the figure
    bool kit = false;    // has a defuse kit
};
// a player's here: what their hands have, and how far that is down out of the view
struct Hands {
    BombAct shown = BombAct::None;
    float part = 0, down = 0;
    uint32_t frame = 0;
    bool kit = false;
    bool redrawn = false;  // the weapon after it is being taken out
    float waits = 0;       // seconds for that
    game::BombHands pose;
    std::optional<M> held;  // where the bomb was in them as the planting began
};
World g_world;
std::array<Doing, match_slots::kAll> g_doing;
Hands g_hands[match_slots::kPeople];
int g_carrier = -1;
std::string g_text;
int g_lights = 0;
bool g_lamp = false;
struct Site {
    uint32_t object = 0;
    bool wrecked = false, post = false;
};
std::array<Site, 2> g_sites{};
save::Keep g_keep{g_world, g_doing, g_hands, g_carrier, g_text, g_lights, g_lamp, g_sites};
const Site* SiteOf(uint32_t object) {
    const auto site = object ? std::ranges::find(g_sites, object, &Site::object) : g_sites.end();
    return site == g_sites.end() ? nullptr : &*site;
}

bool IsAntenna(X86Context& ctx, uint32_t item) {
    if (!g_antenna) {
        const X86Context keep = ctx;
        std::array<uint32_t, 2> found{};
        for (size_t i = 0; i < found.size(); i++)
            if (const uint32_t its = kernel::CallGuest(ctx, kFindResource, {kAntennaMeshes[i]})) found[i] = R32(its + 4);
        ctx = keep;
        g_antenna = found;
    }
    const uint32_t mesh = R32(item + 4);
    return mesh && std::ranges::find(*g_antenna, mesh) != g_antenna->end();
}

uint32_t Object(int slot) { return slot >= 0 && slot < int(match_slots::kAll) ? R32(match_slots::kObjects + uint32_t(slot) * match_slots::kSize) : 0; }
int SlotOf(uint32_t object) {
    for (int i = 0; object && i < int(match_slots::kAll); i++)
        if (Object(i) == object) return i;
    return -1;
}
// the player whose first-person figure this is, 4 for none
uint32_t PlayerOf(uint32_t figure) {
    for (uint32_t i = 0; figure && i < 4; i++) {
        const uint32_t player = R32(kPlayers + i * 4), controller = player ? R32(player + kController) : 0;
        if (controller && R32(controller + kFigure) == figure) return i;
    }
    return 4;
}
uint32_t Frame() { return R32(game::kFrameCount); }
bool Told(const Doing& d) { return d.act != BombAct::None && Frame() - d.frame <= 2; }
bool HasKit(const Doing& d) { return d.kit && d.act == BombAct::Defuse && g_kit.Here(); }
bool Works(const Doing& d) { return Told(d) && (d.act == BombAct::Plant || d.act == BombAct::Defuse); }

// The weapon comes back as any is taken out, with its motion and sound: another one once the game has put this away, out
// of sight, and the same one again by the same step of the game's (0xBCAA0).
enum class Weapon { Waits, Drawn, Rises };
Weapon TakeOutWeapon(uint32_t player, Hands& h, float seconds) {
    constexpr uint32_t kHandWeapon = 0xB8, kWanted = 0x53, kHandState = 0xD0;
    constexpr int16_t kIdle = 0, kPutsAway = 2, kTakesOut = 3, kTakingOut = 4;
    constexpr float kMost = 0.8f;
    const uint32_t who = R32(kPlayers + player * 4), controller = who ? R32(who + kController) : 0;
    const uint32_t figure = controller ? R32(controller + kFigure) : 0, weapon = who ? R32(who + kHandWeapon) : 0;
    if (!figure || !weapon || (h.waits += seconds) > kMost) return Weapon::Rises;
    const bool same = G<uint8_t>(weapon + kWanted) == G<uint8_t>(weapon + kInHand);
    int16_t& state = G<int16_t>(figure + kHandState);
    if (state == kTakingOut && same) return Weapon::Drawn;
    if (!same || (state > kIdle && state <= kTakesOut)) return Weapon::Waits;
    if (state != kIdle || std::exchange(h.redrawn, true)) return Weapon::Rises;  // it has no such motion, or is busy
    if (G<uint8_t>(weapon + kInHand) == game::kKnifeRecord) game::KnifeOutAgain(who);
    state = kTakesOut;
    return Weapon::Waits;
}

// what a player's hands do, once a frame
Hands& Tick(uint32_t player) {
    constexpr float kDown = 0.18f, kUp = 0.24f;  // seconds
    Hands& h = g_hands[player];
    const uint32_t frame = Frame();
    if (h.frame == frame) return h;
    h.frame = frame;
    const int slot = SlotOf(R32(kPlayers + player * 4));
    const Doing none, &d = slot >= 0 ? g_doing[size_t(slot)] : none;
    const BombAct wanted = Told(d) && g_bomb.Here() && g_pliers.Here() ? d.act : BombAct::None;
    const float seconds = std::clamp(G<float>(game::kFrameTime), 0.0f, 0.1f);
    // from the hands to the ground or away from them, without the weapon between
    if (wanted == BombAct::Defuse && h.shown != wanted) h.kit = HasKit(d);
    const bool has = h.shown == BombAct::Hold && (wanted == BombAct::Throw || wanted == BombAct::Plant);
    if (has) {
        h.held.reset();
        if (wanted == BombAct::Plant) h.held = h.pose.bomb;
        h.shown = wanted;
    }
    if (h.shown == wanted) {
        h.down = std::max(0.0f, h.down - seconds / kUp);
        if (wanted != BombAct::None) h.part = d.part, h.down = 0;
    } else if ((h.down += seconds / kDown) >= 1) {
        h.down = 1;
        const Weapon back = wanted == BombAct::None ? TakeOutWeapon(player, h, seconds) : Weapon::Rises;
        if (back == Weapon::Waits) return h;
        h.shown = wanted, h.part = d.part, h.held.reset();
        h.down = wanted == BombAct::None && back == Weapon::Rises ? 1.0f : 0.0f;
        h.redrawn = false, h.waits = 0;
    }
    return h;
}

// still ours: the game frees all of a level's with it
bool Lives() {
    for (uint32_t o = g_world.object ? R32(kFirstObject) : 0; o; o = R32(o + kNextObject))
        if (o == g_world.object) return R32(o + kObjectModel) == g_world.model && !R32(o + kOwner);
    return false;
}

M Placed(const game::BombPlace& p) {
    constexpr float kUnder = 0.0425f;  // the straps', below its axes
    V up = Unit({p.up[0], p.up[1], p.up[2]});
    if (!(Length(up) > 0.5f)) up = kUp;
    const V level = std::fabs(up.x) < 0.9f ? V{1, 0, 0} : V{0, 0, 1};
    const V x = Unit(level - up * Dot(level, up)), y = Cross(up, x);
    const float c = std::cos(p.turn), s = std::sin(p.turn);
    return {{x * c + y * s, y * c - x * s, up}, V{p.at[0], p.at[1], p.at[2]} + up * kUnder};
}

void Put(X86Context& ctx) {
    constexpr uint32_t kMake = 0x2E320, kRopeModel = 0x2000138, kOne = 0x3F800000, kToRoom = 0x21110;
    const X86Context keep = ctx;
    if (!Lives()) {
        g_world.model = kernel::CallGuest(ctx, kFindResource, {kRopeModel});
        g_world.object = g_world.model ? kernel::CallGuest(ctx, kMake, {0, 0, 0, 0, g_world.model, 0, 0, 5, kOne, 0x30, 0xFF, 0xFF, 0xFF}) : 0;
        LOGR("bomb: %s in the level", g_world.object ? "put" : "could not be put");
    }
    ctx = keep;
    if (const uint32_t o = g_world.object) {
        if (std::exchange(g_world.glowed, false))
            for (uint32_t i = 0; i < 3; i++) G<uint8_t>(o + kColour + i) = g_world.light[i];
        Store(o + kMatrix, g_world.at);
        G<V>(o + kPosition) = G<V>(o + kCentre) = g_world.at.t + g_world.at.r[2] * 0.03f;
        G<float>(o + kRadius) = 0.24f;
        G<float>(o + kScale) = 1;
        W32(o + kDrawing, R32(o + kDrawing) & ~(kHidden | kInAnyRoom));
        if (!(kernel::CallGuest(ctx, kToRoom, {o, 0, R32(kFirstRoom)}) & 0xFF)) W32(o + kDrawing, R32(o + kDrawing) | kInAnyRoom);
        static const uint32_t nothing = mem::AllocSystem(0x40);
        game::LightPickup(o, nothing);  // by its room, and to be found in a dark one
        for (uint32_t i = 0; i < 3; i++) g_world.light[i] = G<uint8_t>(o + kColour + i);
        ctx = keep;
    }
    g_world.placed = true;
}

// very slightly, brighter and dimmer in turn, from the light of its room
void Glow() {
    constexpr float kTurn = 2.2f, kLeast = 0.62f, kMost = 0.96f;  // seconds, and of 255: its pictures as they are at a half
    const uint32_t o = g_world.object;
    if (!o || !g_world.placed || !Lives() || (g_world.place.glows <= 0 && !g_world.glowed)) return;
    const double turns = std::chrono::duration<double>(game::PlayNow().time_since_epoch()).count() / kTurn;
    const float light = 255 * (kLeast + (kMost - kLeast) * (0.5f + 0.5f * float(std::sin((turns - std::floor(turns)) * 6.283185307))));
    for (uint32_t i = 0; i < 3; i++) {
        const float room = g_world.light[i];
        G<uint8_t>(o + kColour + i) = uint8_t(std::lerp(room, (std::max)(room, light), g_world.place.glows));
    }
    g_world.glowed = g_world.place.glows > 0;
}

int WiresCut() {
    int cut = 0;
    for (const Doing& d : g_doing)
        if (d.act == BombAct::Defuse && Told(d) && !HasKit(d)) cut = std::max(cut, game::BombWiresCut(d.part));
    return cut;
}

// what the screen has: the figures as they are pressed while it is planted, then what the mode has
struct Screen {
    std::string text;
    int lights;
    bool lamp;
};
Screen Shown() {
    for (const Doing& d : g_doing) {
        if (d.act != BombAct::Plant || !Told(d)) continue;
        const int pressed = game::BombKeysPressed(d.part);
        if (pressed > game::kBombFigures) return {g_text.empty() || g_text.find_first_not_of('-') == std::string::npos ? std::string(game::kBombKeys) : g_text, game::kBombLights, game::BombKeyBeeps(d.part)};
        std::string text(size_t(game::kBombFigures), '-');
        std::copy_n(game::kBombKeys, pressed, text.begin());
        return {text, pressed * game::kBombLights / game::kBombFigures, game::BombKeyBeeps(d.part)};
    }
    return {g_text, g_lights, g_lamp};
}

// ---- drawing ----
constexpr float kBusy = 0.5f;  // of the way down over the bomb

using Drawing = game::BombDraw::Drawing;
Drawing g_drawing;
bool g_inside = false;

struct Meshes {
    Meshes(X86Context& ctx, uint32_t item) : ctx(ctx), item(item), slot(kMeshes + R32(item + 4) * 4), own(R32(slot)) {
        g_inside = true;
    }
    ~Meshes() {
        W32(slot, own);
        g_inside = false;
    }
    void Draw(game::GadgetBody& body, size_t part, const M& at) {
        static const uint32_t like = mem::AllocSystem(0x60), matrix = mem::AllocSystem(0x40);  // like nothing of the game's
        const uint32_t ours = body.Here() ? body.Made(ctx, part, like) : 0;
        if (!ours || !Finite(at.t) || !Finite(at.r[0]) || !Finite(at.r[2])) return;
        Store(matrix, at);
        for (uint32_t r = 0; r < 3; r++) G<float>(matrix + r * 16 + 12) = 0;
        G<float>(matrix + 60) = 1;
        W32(slot, ours);
        const X86Context keep = ctx;
        kernel::CallGuest(ctx, kDrawMesh, {item, matrix, 0});
        ctx = keep;
    }
    X86Context& ctx;
    const uint32_t item, slot, own;
};

void DrawScreen(Meshes& meshes, const M& at) {
    constexpr float kSize = 0.066f, kUpFace = 0.435f, kOut = 0.0883f;     // the face's half width; the screen on it
    constexpr float kApart = 0.1401f, kAcross = 0.475f, kTall = 0.64f;  // five places over all its width, as they are painted on it (make_bomb.py)
    constexpr float kLightsFrom = -0.44f, kLightsApart = 0.1135f, kLightsUp = 0.765f;
    constexpr std::string_view kKnown = "0123456789-:";
    const Screen s = Shown();
    for (size_t n = 0; n < s.text.size(); n++) {
        const float x = (float(n) - float(s.text.size() - 1) / 2) * kApart;
        if (const size_t i = kKnown.find(s.text[n]); i != std::string_view::npos)
            meshes.Draw(g_bomb, kSigns + i, Then({{{kAcross, 0, 0}, {0, kTall, 0}, {0, 0, 1}}, {x * kSize, kUpFace * kSize, kOut}}, at));
    }
    for (int i = 0; i < s.lights; i++)
        meshes.Draw(g_bomb, kLight, Then({{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, {(kLightsFrom + kLightsApart * float(i)) * kSize, kLightsUp * kSize, kOut}}, at));
    if (s.lamp) meshes.Draw(g_bomb, kLamp, at);
}

void DrawBomb(Meshes& meshes, const M& at, bool near_) {
    if (!near_) {
        meshes.Draw(g_bomb, kFar, at);
    } else {
        meshes.Draw(g_bomb, kBody, at);
        const int cut = WiresCut();
        for (int i = 0; i < 3; i++) meshes.Draw(g_bomb, (i < cut ? kCutWire : kWire) + size_t(i), at);
    }
    DrawScreen(meshes, at);
}

// the Decryptor with what it has found by then, and its leads to the clips
void DrawKit(Meshes& meshes, const game::BombHands::Kit& kit, float part) {
    constexpr float kSmall = 0.46f, kApart = 0.0093f, kFiguresUp = 0.0365f, kMarksUp = 0.0165f, kOut = 0.0093f, kOverlaps = 1.05f;
    constexpr int kFigures = game::kBombFigures;
    const int found = game::BombFiguresFound(part);
    meshes.Draw(g_kit, kKitBody, kit.body);
    meshes.Draw(g_kit, kKitScreen + (found == kFigures), kit.body);
    meshes.Draw(g_kit, kKitKeys, kit.body);
    const auto turns = uint32_t(part * game::kKitTakes * 22);
    for (int i = 0; i < kFigures; i++) {
        const bool known = i < found;
        const float x = (float(i) - float(kFigures - 1) / 2) * kApart;
        const uint32_t tries = (turns * 2654435761u + uint32_t(i) * 40503u * (turns + 7)) >> 16;
        meshes.Draw(g_kit, known ? kFound0 + size_t(game::kBombKeys[i] - '0') : kFigure0 + tries % 10,
                    Then({{{kSmall, 0, 0}, {0, kSmall, 0}, {0, 0, 1}}, {x, kFiguresUp, kOut}}, kit.body));
        meshes.Draw(g_kit, kMark + known, Then({{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, {x, kMarksUp, kOut}}, kit.body));
    }
    for (size_t i = 0; i < 2; i++) {
        meshes.Draw(g_kit, kClip + i, kit.clips[i]);
        const auto way = game::BombLead(i, kit.clips[i], kit.body);
        for (size_t k = 0; k + 1 < way.size(); k++) {
            const V along = way[k + 1] - way[k], x = Unit(along);
            const V y = Unit(Cross(std::fabs(x.y) < 0.9f ? kUp : V{1, 0, 0}, x));
            meshes.Draw(g_kit, kLead + i, {{along * kOverlaps, y, Cross(x, y)}, way[k]});
        }
    }
}

float Away(uint32_t view, V at) { return view ? Length(Load(view + kViewWorld).t - at) : 0; }

// The hands' eyes: the camera's, tipped with the figure as it sways and bobs. Half of the figure's own turn and move
// would be the weapon's at its place; the bomb is as near as RetroWars's guns, and moves by the share of theirs.
M Eyes(uint32_t player, uint32_t figure) {
    constexpr float kSways = 0.41f;
    const uint32_t view = R32(kViews + player * 4);
    M eyes = Load(figure + kMatrix);
    if (!view) return eyes;
    const M sees = Load(view + kViewWorld);
    M turned = eyes, by = sees;
    turned.t = by.t = {};
    M m = Between(by, turned, kSways);
    constexpr V kAbout{0, -0.1f, 0.3f};
    m.t = sees.t + Turned(kAbout, sees) - Turned(kAbout, m);
    float off[2] = {};
    if (game::WeaponSwayOf(player, off)) m.t = m.t + sees.r[0] * (off[0] * kSways) + sees.r[1] * (off[1] * kSways);
    return m;
}

void DrawHands(X86Context& ctx, uint32_t item) {
    const Hands& h = g_hands[g_drawing.player];
    const M eyes = Eyes(g_drawing.player, g_drawing.object);
    const int slot = g_drawing.slot;
    Meshes meshes(ctx, item);
    const bool has = h.shown == BombAct::Plant || h.shown == BombAct::Hold || (h.shown == BombAct::Throw && !h.pose.gone);
    if (has || (h.shown == BombAct::Defuse && slot >= 0 && Told(g_doing[size_t(slot)]))) DrawBomb(meshes, Then(h.pose.bomb, eyes), true);
    if (h.pose.pliers)
        for (size_t i : {0u, 1u}) meshes.Draw(g_pliers, i, Then((*h.pose.pliers)[i], eyes));
    if (h.pose.kit) DrawKit(meshes, {Then(h.pose.kit->body, eyes), {Then(h.pose.kit->clips[0], eyes), Then(h.pose.kit->clips[1], eyes)}}, h.part);
}

constexpr uint32_t kHead = 5, kLeftUpper = 19, kRightUpper = 31, kRightPalm = 35;

// a character's back: its axes left, up and ahead by the spine and the shoulders
std::optional<M> Back(uint32_t instance) {
    uint32_t parents = 0;
    const uint32_t world = R32(instance + kWorld);
    if (!world || !Human(instance, parents)) return {};
    auto at = [&](uint32_t i) { return Load(world + i * kMatrixSize).t; };
    const V neck = at(Parent(parents, kHead)), hips = at(0), left = at(kLeftUpper), right = at(kRightUpper);
    const V up = Unit(neck - hips), aside = left - right, x = Unit(aside - up * Dot(aside, up));
    if (!(Length(up) > 0.5f) || !(Length(x) > 0.5f)) return {};
    return M{{x, up, Cross(x, up)}, (left + right) * 0.5f};
}

void DrawOnBack(X86Context& ctx, uint32_t item, uint32_t instance) {
    constexpr V kOn{0, -0.17f, -0.215f};
    const std::optional<M> back = Back(instance);
    if (!back) return;
    const M at{{back->r[0] * -1.0f, back->r[1], back->r[2] * -1.0f}, back->t + Turned(kOn, *back)};
    Meshes meshes(ctx, item);
    DrawBomb(meshes, at, false);
}

}  // namespace

// ---- bomb_props.h ----

void game::ReadyBombProps() {
    g_sites = {};
    LOGR("bomb: %s", g_bomb.Here() && g_pliers.Here() ? "ready" : "its models are missing, nothing of it is drawn");
}

void game::ForgetBombProps() {
    if (Lives()) W32(g_world.object + kDrawing, R32(g_world.object + kDrawing) | kHidden);
    g_world = {};
    g_doing = {};
    for (Hands& h : g_hands) h = {};
    g_carrier = -1;
    g_text.clear();
    g_lights = 0;
    g_lamp = false;
}

bool game::ShowSite(uint32_t object, bool wrecked, bool post) {
    auto site = std::ranges::find(g_sites, object, &Site::object);
    if (site == g_sites.end()) site = std::ranges::find(g_sites, 0u, &Site::object);
    if (!object || site == g_sites.end()) return false;
    *site = {object, wrecked && g_wreck.Here(), post && RadioPostHere()};
    return site->wrecked;
}

bool game::RadioPostHere() { return g_dish.Here() && g_post.Here() && g_post_wreck.Here(); }

void game::ShowBomb(X86Context& ctx, const BombPlace* place) {
    if (!place) {
        if (g_world.shown && Lives()) W32(g_world.object + kDrawing, R32(g_world.object + kDrawing) | kHidden);
        g_world.shown = g_world.placed = false;
        return;
    }
    const BombPlace& was = g_world.place;
    if (!g_world.shown || was.at != place->at || was.up != place->up || was.turn != place->turn) g_world.placed = false;
    g_world.shown = true;
    g_world.place = *place;
    g_world.at = Placed(*place);
    // here and not as a figure is drawn: that spoiled the arms being drawn then, each frame it flew
    if (!g_world.placed && g_bomb.Here()) Put(ctx);
    Glow();
}

void game::CarryBomb(int slot) { g_carrier = slot; }

void game::SetBombScreen(const std::string& text, int lights, bool lamp) {
    g_text = text.substr(0, size_t(game::kBombFigures));
    g_lights = std::clamp(lights, 0, kBombLights);
    g_lamp = lamp;
}

void game::SetBombAct(int slot, BombAct act, float part, bool kit) {
    if (slot < 0 || slot >= int(match_slots::kAll)) return;
    Doing& d = g_doing[size_t(slot)];
    d.act = act, d.part = part, d.frame = Frame(), d.kit = kit;
}

// ---- bomb_draw.h ----

game::BombDraw::BombDraw(X86Context& ctx, uint32_t object, uint32_t view) : before_(g_drawing) {
    g_drawing = {object, view, PlayerOf(object), SlotOf(object)};
    if (g_drawing.player < 4) {
        Hands& h = Tick(g_drawing.player);
        g_drawing.slot = SlotOf(R32(kPlayers + g_drawing.player * 4));
        if (h.shown == BombAct::None) g_drawing.player = 4;
        // the figure may have been posed before the view was turned, and the bomb is drawn by the view as it is now
        const uint32_t instance = R32(object + kHolder) + kInstance;
        if (PosesBombHands(object) && R32(instance + kMade) & kWorldMade) {
            constexpr uint32_t kPose = 0xDD290;
            PoseBombHands(instance);
            const X86Context keep = ctx;
            kernel::CallGuest(ctx, kPose, {object, instance, 1});
            ctx = keep;
        }
    } else if (object && object == g_world.object) {
        skipped_ = !g_world.shown;
        // the one who defuses it has it before their eyes
        for (uint32_t i = 0; i < 4; i++) {
            const int slot = view && view == R32(kViews + i * 4) ? SlotOf(R32(kPlayers + i * 4)) : -1;
            if (slot >= 0 && g_hands[i].shown == BombAct::Defuse && Told(g_doing[size_t(slot)])) skipped_ = true;
        }
    }
}

game::BombDraw::~BombDraw() { g_drawing = before_; }

float game::BombLowers(uint32_t player) {
    constexpr float kFar = 0.5f;
    for (uint32_t i = 0; player && i < 4; i++) {
        if (R32(kPlayers + i * 4) != player) continue;
        const float d = Tick(i).down;
        return d * d * kFar;
    }
    return 0;
}

bool game::BombBusies(uint32_t player) {
    for (uint32_t i = 0; player && i < 4; i++)
        if (R32(kPlayers + i * 4) == player) return Tick(i).shown != BombAct::None || g_hands[i].down > 0;
    return false;
}

bool game::BombHidesWeapon(uint32_t figure) {
    const uint32_t i = PlayerOf(figure);
    return i < 4 && Tick(i).shown != BombAct::None;
}

game::BombParts::BombParts(X86Context& ctx, uint32_t item) : ctx_(ctx), item_(item) {
    Drawing& d = g_drawing;
    if (g_inside || !d.object || !item) return;
    const uint32_t holder = R32(d.object + kHolder), instance = holder ? holder + kInstance : 0;
    const bool first = !d.done;
    if (d.player < 4) {
        d.done = true;
        instead_ = !first || !PosesBombHands(d.object);  // the first is the arms
        if (first) draw_ = Draw::Hands;
        return;
    }
    if (d.object == g_world.object && g_world.shown) {
        d.done = instead_ = true;
        if (first) draw_ = Draw::World;
        return;
    }
    const Site* site = SiteOf(d.object);
    if ((site && site->wrecked) || (g_dish.Here() && IsAntenna(ctx, item))) {
        d.done = instead_ = true;
        if (first) draw_ = Draw::Antenna;
        return;
    }
    if (d.slot < 0 || !instance) return;
    const Doing& doing = g_doing[size_t(d.slot)];
    const bool busy = doing.lean > kBusy, plants = busy && doing.act == BombAct::Plant;
    if (first && (d.slot == g_carrier || plants)) {
        d.done = true;
        draw_ = plants ? Draw::Planted : Draw::Back;
    }
    if (!busy) return;
    // the weapon in that hand gives way to the pliers or the kit
    const uint32_t weapon = G<uint8_t>(holder + kInHand);
    const uint32_t resource = weapon ? R32(kWeapons + weapon * kWeaponSize + kWorldMesh) : 0;
    const X86Context keep = ctx;
    const uint32_t its = resource ? kernel::CallGuest(ctx, kFindResource, {resource}) : 0;
    ctx = keep;
    if (!its || R32(its + 4) != R32(item + 4)) return;
    instead_ = true;
    if (doing.act == BombAct::Defuse) draw_ = Draw::Pliers;
}

// after the mesh of the game's: a figure's skin draws with matrices that a plain mesh before it would replace
game::BombParts::~BombParts() {
    constexpr float kNear = 3.5f;
    if (draw_ == Draw::None) return;
    const Drawing& d = g_drawing;
    const uint32_t holder = R32(d.object + kHolder), instance = holder ? holder + kInstance : 0;
    if (draw_ == Draw::Hands) {
        DrawHands(ctx_, item_);
        return;
    }
    if (draw_ == Draw::Back) {
        DrawOnBack(ctx_, item_, instance);
        return;
    }
    Meshes meshes(ctx_, item_);
    if (draw_ == Draw::World) {
        DrawBomb(meshes, g_world.at, Away(d.view, g_world.at.t) < kNear);
        return;
    }
    if (draw_ == Draw::Antenna) {
        const Site* site = SiteOf(d.object);
        const bool wrecked = site && site->wrecked;
        const M at = Load(d.object + kMatrix);
        meshes.Draw(wrecked ? g_wreck : g_dish, 0, at);
        if (site && site->post) meshes.Draw(wrecked ? g_post_wreck : g_post, 0, at);
        return;
    }
    const Doing& doing = g_doing[size_t(d.slot)];
    if (draw_ == Draw::Planted) {
        DrawBomb(meshes, doing.before, false);
        return;
    }
    const M palm = Load(R32(instance + kWorld) + kRightPalm * kMatrixSize);
    const V ahead = Unit(palm.r[0] * -1.0f), up = Unit(palm.r[2]);
    if (HasKit(doing)) {  // on the palm with its face to theirs, however the wrist is turned, its leads to the bomb before them
        constexpr float kReach = 1.2f;
        const float yaw = G<float>(d.object + kYaw);
        const V before{std::sin(yaw), 0, std::cos(yaw)}, y = Unit(before * 0.8f + kUp * 0.6f), z = Unit(kUp * 0.8f - before * 0.6f), x = Unit(Cross(y, z));
        const M body{{x, y, Cross(x, y)}, palm.t + ahead * 0.06f + z * 0.045f + y * 0.04f};
        if (!g_world.shown || Length(g_world.at.t - body.t) > kReach) {
            for (size_t i : {kKitBody, kKitScreen, kKitKeys}) meshes.Draw(g_kit, i, body);
        } else {
            DrawKit(meshes, {body, {game::KitClipOn(0, g_world.at), game::KitClipOn(1, g_world.at)}}, doing.part);
        }
        return;
    }
    // the pliers in others' hands: along the palm, opening and closing
    const float open = 0.10f + 0.10f * std::sin(doing.part * kDefuseTakes * 5), c = std::cos(open), s = std::sin(open);
    const M at{{ahead, up, Cross(ahead, up)}, palm.t + ahead * 0.17f + palm.r[1] * -0.04f};
    meshes.Draw(g_pliers, 0, Then({{{c, s, 0}, {-s, c, 0}, {0, 0, 1}}, {}}, at));
    meshes.Draw(g_pliers, 1, Then({{{c, -s, 0}, {s, c, 0}, {0, 0, 1}}, {}}, at));
}

bool game::DrawingBombPart() { return g_inside; }

bool game::PosesBombHands(uint32_t figure) {
    if (!BombHidesWeapon(figure)) return false;
    // not the figure of one without arms, or with others than the weapons'
    const uint32_t body = R32(figure + kHolder), instance = body ? body + kInstance : 0, model = instance ? R32(instance + kModel) : 0;
    if (!model || !R32(instance + kArmsMesh)) return false;
    const uint32_t skeleton = R32(kSkeletons + G<uint8_t>(model + kModelSkeleton) * 4u);
    return skeleton && G<uint8_t>(skeleton + kSkeletonBones) > kLeftSleeve;
}

void game::PoseBombHands(uint32_t instance) {
    uint32_t player = 0;
    for (; player < 4; player++) {
        const uint32_t own = R32(kPlayers + player * 4), controller = own ? R32(own + kController) : 0;
        const uint32_t figure = controller ? R32(controller + kFigure) : 0, body = figure ? R32(figure + kHolder) : 0;
        if (body && body + kInstance == instance) break;
    }
    const uint32_t world = R32(instance + kWorld);
    if (player == 4 || !world) return;
    Hands& h = Tick(player);
    const M eyes = Eyes(player, R32(R32(R32(kPlayers + player * 4) + kController) + kFigure));
    h.pose = PoseBombHands(h.shown, h.part, h.kit, h.held ? &*h.held : nullptr);
    std::array<M, kArmBones> placed;
    for (uint32_t i = 0; i < kArmBones; i++) placed[i] = Then(h.pose.arms[i], eyes), Store(world + i * kMatrixSize, placed[i]);
    // Bond's left sleeve in the missions is partly on a bone of its own, hinged far to the side of the forearm
    const uint32_t rest = R32(R32(instance + kModel) + kModelRest);
    M sleeve = placed[kLeftForearm];
    const V at = Load(rest + kLeftForearm * kMatrixSize).t - Load(rest + kLeftSleeve * kMatrixSize).t;
    sleeve.t = sleeve.t + Turned(at, sleeve);
    Store(world + kLeftSleeve * kMatrixSize, sleeve);
    W32(instance + kMade, R32(instance + kMade) & ~kSkinMade);
}

namespace {

// The two bones from a root to an end bent so that the end is at to, the joint between them on the side of toward;
// the end keeps its own turn. b: the character's bones.
void Reach(std::array<M, kBones>& b, uint32_t upper, uint32_t fore, uint32_t end, V to, V toward) {
    const V root = b[upper].t, joint = b[fore].t, tip = b[end].t;
    const float a = Length(joint - root), c = Length(tip - joint);
    V way = to - root;
    const float reach = std::clamp(Length(way), std::fabs(a - c) + 0.01f, a + c - 0.01f);
    if (!(a > 0.01f && c > 0.01f)) return;
    way = Unit(way);
    to = root + way * reach;
    const float along = (a * a - c * c + reach * reach) / (2 * reach);
    const V side = Unit(toward - way * Dot(toward, way)), bent = root + way * along + side * std::sqrt(std::max(a * a - along * along, 0.0f));
    M u = Then(b[upper], TurnAbout(Unit(joint - root), Unit(bent - root), root));
    M f = Then(b[fore], TurnAbout(Unit(tip - joint), Unit(to - bent), joint));
    f.t = bent;
    if (!Finite(u.r[0]) || !Finite(f.r[0]) || !Finite(bent)) return;
    b[upper] = u, b[fore] = f, b[end].t = to;
}

}  // namespace

namespace {
// A computer player is only held where it works, its legs walking on: the figure stays as the first steps had it on
// the average. By slot, as it stands on the object's place, turned with it.
struct Still {
    std::array<M, kBones> bones;
    float seconds = 0;
};
std::array<Still, match_slots::kAll> g_still;

void HoldStill(uint32_t object, Still& still, const Doing& d, float share, std::array<M, kBones>& was) {
    constexpr float kLearns = 0.9f;  // seconds, about a step with each leg
    const float yaw = G<float>(object + kYaw), c = std::cos(yaw), s = std::sin(yaw);
    const V at = G<V>(object + kPosition);
    const M stands{{V{c, 0, -s}, V{0, 1, 0}, V{s, 0, c}}, V{at.x, 0, at.z}};  // its height goes up and down with the steps
    M back;
    if (!Inverse(stands, back)) return;
    if (Works(d) && still.seconds < kLearns) {
        const float now = std::clamp(G<float>(game::kFrameTime), 0.0f, 0.1f);
        const float part = still.seconds > 0 ? now / (still.seconds + now) : 1.0f;
        for (uint32_t i = 0; i < kBones; i++) {
            const M m = Then(was[i], back);
            still.bones[i] = part < 1 ? Between(still.bones[i], m, part) : m;
        }
        still.seconds += std::max(now, 1e-3f);
    }
    if (still.seconds <= 0) return;
    for (uint32_t i = 0; i < kBones; i++) was[i] = Between(was[i], Then(still.bones[i], stands), share);
}

}  // namespace

void game::LeanOverBomb(uint32_t object, uint32_t instance, uint32_t parents) {
    const int slot = SlotOf(object);
    if (slot < 0) return;
    Doing& d = g_doing[size_t(slot)];
    constexpr float kLeans = 4.5f, kRises = 4;  // of the whole way, a second
    if (d.leaned != Frame()) {
        d.leaned = Frame();
        const float seconds = std::clamp(G<float>(kFrameTime), 0.0f, 0.1f);
        if (d.lean <= 0) g_still[size_t(slot)].seconds = 0;
        d.lean = std::clamp(d.lean + (Works(d) ? seconds * kLeans : -seconds * kRises), 0.0f, 1.0f);
    }
    if (d.lean <= 0) return;
    const float share = d.lean * d.lean * (3 - 2 * d.lean);
    constexpr uint32_t kThigh[2] = {49, 53}, kArm[2][3] = {{19, 20, 21}, {31, 32, 35}};  // then shin and foot
    constexpr float kAnkle = 0.10f, kKnee = 0.07f, kLean = 0.46f, kLooksDown = 0.42f;  // metres: the ankle and a knee over the floor; radians
    const uint32_t world = R32(instance + kWorld);
    std::array<M, kBones> was, now;
    for (uint32_t i = 0; i < kBones; i++) was[i] = Load(world + i * kMatrixSize);
    HoldStill(object, g_still[size_t(slot)], d, share, was);
    const float yaw = G<float>(object + kYaw), low = std::min(was[kThigh[0] + 2].t.y, was[kThigh[1] + 2].t.y);
    const V ahead{std::sin(yaw), 0, std::cos(yaw)}, aside{std::cos(yaw), 0, -std::sin(yaw)};
    uint32_t waist = kHead;
    for (uint32_t i = 0; i < kBones && Parent(parents, waist) != 0; i++) {
        waist = Parent(parents, waist);
        if (waist >= kBones) return;
    }
    // down on the right knee: the hips a thigh over the floor and a little ahead of the knee, the back leaning on
    const float thigh = Length(was[kThigh[0] + 1].t - was[kThigh[0]].t), shin = Length(was[kThigh[0] + 2].t - was[kThigh[0] + 1].t);
    const float hang = was[0].t.y - was[kThigh[0]].t.y;  // the legs' root under the hips
    const float down = std::max(0.0f, was[0].t.y - low + kAnkle - kKnee - hang - thigh * 0.97f) * share;
    // the weight moves a little as the hands work
    const float beat = d.part * (d.act == BombAct::Plant ? kPlantTakes : HasKit(d) ? kKitTakes : kDefuseTakes);
    const V moved = kUp * -down - ahead * (0.06f * share) + aside * (0.012f * std::sin(beat * 1.9f) * share);
    const float lean = (kLean + 0.025f * std::sin(beat * 2.6f)) * share;
    const M tip = TurnAbout(kUp, kUp * std::cos(lean) + ahead * std::sin(lean), was[waist].t);
    std::array<bool, kBones> upper{};
    for (uint32_t i = 0; i < kBones; i++) {
        const uint32_t parent = Parent(parents, i);
        upper[i] = i == waist || (i && parent < i && upper[parent]);
        now[i] = upper[i] ? Then(was[i], tip) : was[i];
        now[i].t = now[i].t + moved;
    }
    // the head on down to the hands
    {
        const float nod = kLooksDown * share;
        const M down_to = TurnAbout(ahead, ahead * std::cos(nod) - kUp * std::sin(nod), now[kHead].t);
        std::array<bool, kBones> of_head{};
        for (uint32_t i = 0; i < kBones; i++) {
            const uint32_t parent = Parent(parents, i);
            of_head[i] = i == kHead || (i && parent < i && of_head[parent]);
            if (of_head[i]) now[i] = Then(now[i], down_to);
        }
    }
    const std::array<M, kBones> before = now;
    // One foot flat before the hips with its shin upright, the other behind on its toes with the knee on the floor,
    // wherever a run had them. Which side a leg is on is told by where its root is.
    for (uint32_t leg = 0; leg < 2; leg++) {
        const uint32_t t = kThigh[leg];
        const float side = Dot(now[t].t - now[0].t, aside) < 0 ? -1.0f : 1.0f;
        const bool kneels = leg == 0;
        V to = now[t].t + ahead * (kneels ? 0.05f - shin * 0.97f : thigh * 0.93f) + aside * (side * (kneels ? 0.02f : 0.07f));
        to.y = low + (kneels ? 0.05f : 0.0f);
        Reach(now, t, t + 1, t + 2, Mix(was[t + 2].t, to, share), kneels ? ahead * 0.8f - kUp : ahead + kUp * 0.4f + aside * (side * 0.25f));
        // the foot itself, by the way from the ankle to its toes
        for (uint32_t i = 1; i < kBones; i++) {
            if (Parent(parents, i) != t + 2 || Length(before[i].t - before[t + 2].t) < 0.05f) continue;
            const V toes = Unit(before[i].t - before[t + 2].t);
            const V want = Unit(kneels ? ahead * 0.62f - kUp * 0.78f : ahead * 0.93f - kUp * 0.36f + aside * (side * 0.12f));
            now[t + 2] = Then(now[t + 2], TurnAbout(toes, Unit(Mix(toes, want, share)), now[t + 2].t));
            break;
        }
    }
    // the hands at the bomb, the right one at work
    V floor = G<V>(object + kPosition) + ahead * 0.58f;
    floor.y = low - kAnkle;
    if (g_world.shown && d.act == BombAct::Defuse && Length(g_world.at.t - floor) < 0.9f) floor = g_world.at.t;
    const float busy = std::sin(beat * (d.act == BombAct::Plant ? 11.0f : 4.0f)), turns = std::sin(beat * 2.3f);
    d.before = Placed({{floor.x, floor.y + 0.02f, floor.z}, {0, 1, 0}, yaw + 3.14159265f});
    for (uint32_t side = 0; side < 2; side++) {
        const V to = floor + aside * (side ? -0.10f : 0.17f) + kUp * (side ? 0.24f + 0.018f * busy : 0.19f + 0.006f * turns) + aside * (side ? 0.012f * turns : 0.0f) - ahead * (side ? 0.10f : 0.06f);
        const uint32_t end = kArm[side][2];
        Reach(now, kArm[side][0], kArm[side][1], end, Mix(before[end].t, to, share), aside * (side ? -1.0f : 1.0f) - kUp * 0.4f - ahead * 0.3f);
    }
    // what hangs from those goes with them
    constexpr uint32_t kMoved[] = {49, 50, 51, 53, 54, 55, 19, 20, 21, 31, 32, 35};
    for (uint32_t i = 1; i < kBones; i++) {
        if (std::ranges::find(kMoved, i) != std::end(kMoved)) continue;
        uint32_t p = i;
        for (int steps = 0; p && p < kBones && steps < 12 && std::ranges::find(kMoved, p) == std::end(kMoved); steps++) p = Parent(parents, p);
        M back;
        if (!p || p >= kBones || std::ranges::find(kMoved, p) == std::end(kMoved) || !Inverse(before[p], back)) continue;
        now[i] = Then(before[i], Then(back, now[p]));
    }
    for (uint32_t i = 0; i < kBones; i++)
        if (Finite(now[i].t) && Finite(now[i].r[0]) && Finite(now[i].r[1]) && Finite(now[i].r[2])) Store(world + i * kMatrixSize, now[i]);
}

void game::FreeBombModels(X86Context& ctx) {
    g_bomb.Free(ctx);
    g_pliers.Free(ctx);
    g_kit.Free(ctx), g_wreck.Free(ctx), g_dish.Free(ctx), g_post.Free(ctx), g_post_wreck.Free(ctx), g_antenna.reset();
    ForgetBombProps();
    g_sites = {};  // not as the match ends: they are still in view
}

void game::ForgetBombBuffers() {
    g_bomb.ForgetBuffers();
    g_pliers.ForgetBuffers();
    g_kit.ForgetBuffers(), g_wreck.ForgetBuffers(), g_dish.ForgetBuffers(), g_post.ForgetBuffers(), g_post_wreck.ForgetBuffers();
}
