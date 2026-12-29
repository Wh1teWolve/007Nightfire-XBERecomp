// The knife: see knife.h. Its record is the punch's with the knife's name, damage, reach and mesh, in a weapon number the
// matches leave empty (the missions lend it to the PC guns). The mesh is ours, in a slot of the engine's table far past a
// level's, which a resource of ours names: the game lays the knife about, and has others hold it, as any weapon.
// In first person it is the fists' figure: the left arm is kept out of sight, the right is turned through the knife's
// swing while the figure plays a punch, and the knife is drawn in the right fist.
#define NOMINMAX
#include <windows.h>

#include "game/knife.h"
#include "game/knife_swings.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <unordered_map>
#include <vector>

#include "common/match_slots.h"
#include "common/save_keep.h"
#include "common/translations.h"
#include "core/log.h"
#include "game/bones.h"
#include "game/lan_match.h"
#include "game/pc_fighters.h"
#include "game/pc_guns.h"
#include "game/pc_model.h"
#include "game/weapon_fixes.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;
using bones::M;
using bones::V;

constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C;
uint32_t Record(uint32_t weapon) { return kRecords + weapon * kRecordSize; }
constexpr uint32_t kUnarmed = 0x01;
constexpr uint32_t kP99 = 0x06;  // in its place where there is no knife

// the record's fields
constexpr uint32_t kDamage = 0x0C;   // float
constexpr uint32_t kReach = 0x1C;    // float
constexpr uint32_t kName = 0x38, kBrief = 0x3C;
constexpr uint32_t kPause = 0x40;    // between strikes, 60ths of a second
constexpr uint32_t kWorldMesh = 0x80;
// the first-person figure's model. The punch's is set as a player is made (0xACAB0): a match's 0x50000B0, a mission's
// by its level. The knife is lent before the match's players are made, so the punch's may still be the mission played
// last, which the match has not loaded: given the knife then fails (0x1E6F0, 0xBA5E0 find no model), and one drawing it
// crashes as its figure is made (0xB7DF0, 0x11440 leaves the figure without its animation).
constexpr uint32_t kHandModel = 0xDC, kMatchHands = 0x50000B0;
constexpr uint32_t kStrike = 0xB0, kOtherStrike = 0xB4;  // the figure's animations: the right fist, the left

// what the knife does, against the punch's 5 at 1.75
constexpr float kKnifeDamage = 20;
constexpr float kKnifeReach = 2.1f;
constexpr uint32_t kKnifePause = uint32_t((game::kKnifeSlashTime + game::kKnifeResting) * 60 + 0.5f);  // 60ths

constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kFindResource = 0x6B610;  // (id), what it is loaded as or 0
constexpr uint32_t kMeshes = 0x2A0E68;
constexpr uint32_t kDrawMesh = 0xDDE50;      // (item, matrix, 0)
constexpr uint32_t kMeshResource = 0x02000FF8;  // ours: the missions' PC guns have the four before
constexpr uint32_t kMeshSlot = 0x7F8;           // and their slots the four before
constexpr uint32_t kResourceSize = 0x60;
constexpr uint32_t kText = 0x1000B00;  // past the game's texts and our others: the name, then the short one

// characters
constexpr uint32_t kPlayers = 0x1F6654;  // the four people's objects
constexpr uint32_t kHolder = 0xB8, kOwn = 0xBC, kType = 0xDB;
constexpr uint32_t kInHand = 0x52, kWanted = 0x53;
constexpr uint8_t kComputer = 2, kPlayer = 3;
constexpr uint32_t kBrain = 0x974;  // a computer player's, in its own
constexpr uint32_t kStepTime = 0x17C104;  // float, seconds this frame
constexpr uint32_t kControllerHand = 0x778;  // the first-person figure
constexpr uint32_t kHandState = 0xD0;        // in it: 9 strikes
constexpr int16_t kStriking = 9;
constexpr uint32_t kObjectMatrix = 0x70;     // left, up, forward, position, 16 bytes apart

// the figure's animation and bones
constexpr uint32_t kFigure = 0xB8, kFigureAnimation = 0x7C;
constexpr uint32_t kAnimationId = 0x70, kAnimationFrame = 0x8C, kAnimationFrames = 0xAC;
constexpr uint32_t kInstance = 0x58;
constexpr uint32_t kSkinMade = 8;  // in bones::kMade
constexpr uint32_t kArmSide = 18;  // the root, then a side's 18: upper arm, forearm, hand, the fingers; then a sleeve
constexpr uint32_t kRightArm = 1 + kArmSide, kRightHand = kRightArm + 2, kLeftSleeve = 37;

// The arm's shape at rest, in degrees about the shoulder: to the left (about up), down (about left), turned clockwise
// (about the view's forward), and the wrist turned about the forearm. From that shape the forearm and the hand are
// turned as the strikes of knife_swings.h have them, and the fist moved where they have it.
struct ArmTurn {
    float left, down, roll, wrist;
};
struct Tune {
    float grip[3] = {0, 0, 0};          // the knife turned in the fist: degrees about its own x, y, z
    float at[3] = {0, 0, 0};            // and moved from its middle, in the fist's space (see FistOf)
    float at_retro[3] = {0.03f, 0, 0};  // in the hands of RetroWars's own characters, which are larger: lower
    ArmTurn rest{-10, -30, -10, 20};
    float left_away = 1.0f;             // how far down the left arm goes, out of sight
    float size = 1.6f * 1.22f;          // the model's metres, 22% larger than first set (his ask: it read too small)
    float hold[3] = {-0.05f, 0.1f, 0.9f};   // where the fist is at rest, from the eyes: left, up, ahead (near as a gun's)
    float motion = 1.3f;                // the strikes' moves made this much larger, from their arms to ours
    float lunge_at = 0.3f;              // the part of the slash a lunge holds, drawn back, until it cuts
    float thrust = 0.2f;                // how much further ahead while lunging
    // in others' hands, the knife turned in the hand's own space (degrees about its x, y, z: the gun's left, up and
    // ahead, which it would hold along the barrel): the blade up out of the fist, leaning ahead about 20 degrees
    float held_turn[3] = {-70.0f, 0, 0};
    // and moved, in metres of the hand's space: the gun's place is ahead of the knuckles, the handle goes back and a
    // little down into the closed fist (his word: it floated in front of the fist)
    float held_at[3] = {0, -0.03f, -0.08f};
    // The fist others hold it in. Their hands have a bone for the first finger, one for the other three and one for the
    // thumb, each with one more joint: how far each part turns from straight ahead towards the palm, degrees
    float finger[2] = {75, 172};
    // the thumb's parts: along the hand, towards the palm, towards the first finger's side
    float thumb_way[2][3] = {{0.25f, 0.95f, -0.1f}, {0.75f, -0.05f, -0.65f}};
    float held_in[3] = {-0.012f, 0.024f, 0.0f};  // the handle's middle from between the knuckles, the same three ways
    float held_lean = 12;                // the blade leaning ahead from straight out of the fist, degrees
    uint16_t run = 0x545;  // others' run with it (see RunWithKnife)
    float thumb[3][3] = {{15, 0, -30}, {0, 0, -15}, {}};  // its joints turned about the fist's x, y, z: degrees, from the root out
    float draw_drop = 0.9f;             // taking it out: the fist starts this far below where it rests, out of view
    float draw_back = 0.2f;             // and this much nearer
    float draw_blade[3] = {0.25f, 0.35f, 1.0f};  // with the blade leading, ahead, as it comes up
};
Tune g_tune;

struct Model {
    bool read = false, good = false;
    pcmodel::Model mesh;
    uint32_t resource = 0;  // ours, once made in a level
} g_knife;

bool g_in_play = false;  // the match has it
std::vector<uint8_t> g_own;  // the record as it was before

struct Drawing {
    uint32_t figure = 0, player = 4;
    bool posed = false, drawn = false, inside = false;
    int strike = 0;  // 1 the right's, -1 the left's, 0 none
    float part = 0;
    bool lunging = false;
    float draw = 1;  // how far it is out, 1 once it is up
} g_drawing;

// a player's lunge, and the cut it ends in, played here rather than by the figure's animation
constexpr float kCutTime = game::kKnifeCutTime;
struct Lunged {
    bool on = false;
    float cut = 0;  // seconds of the cut left
    float slash = -1;  // seconds into the slash, played on our clock and slower than the punch: -1 for none
    bool striking = false;  // the figure was, last it was drawn
    float draw = -1;  // seconds into taking it out: -1 once it is up
};
float g_clock = 0;
std::array<Lunged, 4> g_lunged{};

// the right arm's bones as the figure last had them out of a strike, a player's
struct Rest {
    bool seen = false;
    std::array<M, kArmSide> bones{};
};
Rest g_rest[4];

save::Keep g_keep{g_in_play, g_own};

void Read() {
    g_knife.read = true;
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring s = path;
    std::ifstream in(s.substr(0, s.find_last_of(L"\\/") + 1) + L"models\\knife.pcg", std::ios::binary);
    if (!in) return;
    pcmodel::Reader r;
    r.b.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    g_knife.good = r.Word() == 0x31464E4B && pcmodel::ReadModel(r, g_knife.mesh);  // "KNF1"
    LOGR("knife: %s", g_knife.good ? "read" : "models\\knife.pcg is missing or not for this version");
}

uint32_t PlayerOf(uint32_t figure) {
    for (uint32_t i = 0; figure && i < 4; i++) {
        uint32_t player = R32(kPlayers + i * 4), controller = player ? R32(player + kOwn) : 0;
        if (controller && R32(controller + kControllerHand) == figure) return i;
    }
    return 4;
}

int InHand(uint32_t object) {
    uint32_t holder = object ? R32(object + kHolder) : 0;
    return holder ? G<int8_t>(holder + kInHand) : 0;
}

uint32_t Pack(uint32_t object) {  // 12 bytes a weapon: its rounds, a word, then whether it is carried
    uint32_t own = object ? R32(object + kOwn) : 0;
    if (!own) return 0;
    uint8_t type = G<uint8_t>(object + kType);
    if (type == kPlayer) return own + 0x15C;
    uint32_t brain = type == kComputer ? R32(own + kBrain) : 0;
    return brain ? brain + 0x138 : 0;
}
bool Carries(uint32_t pack, uint32_t weapon) { return pack && G<uint8_t>(pack + weapon * 12 + 2) != 0; }

V Row(uint32_t matrix, uint32_t row) { return G<V>(matrix + row * 16); }

// a turn of degrees about a line through pivot
M Turn(V axis, float degrees, V pivot) {
    axis = bones::Unit(axis);
    float a = degrees * 0.01745329f, c = std::cos(a), s = std::sin(a), k = 1 - c;
    auto turned = [&](V v) { return v * c + bones::Cross(axis, v) * s + axis * (bones::Dot(axis, v) * k); };
    M m{{turned({1, 0, 0}), turned({0, 1, 0}), turned({0, 0, 1})}, {}};
    m.t = pivot - bones::Turned(pivot, m);
    return m;
}

// The hole of the right fist, from its fingers' bones: the handle goes through it along the knuckles, the blade out by
// the thumb and the edge the way the fingers close. In it the model's own axes: x across, y the back of the blade, z the
// blade, the handle's middle at its middle. at(bone) is where a bone is.
template <class At>
bool FistOf(uint32_t parents, At at, M& fist, std::array<uint32_t, 3>* thumb_bones = nullptr) {
    const V hand = at(kRightHand);
    // each finger's bones, from the hand out
    std::array<std::array<uint32_t, 3>, 5> fingers{};
    uint32_t count = 0;
    for (uint32_t i = kRightHand + 1; i < kRightArm + kArmSide && count < fingers.size(); i++) {
        if (bones::Parent(parents, i) != kRightHand) continue;
        std::array<uint32_t, 3>& f = fingers[count++];
        f = {i, i, i};
        for (uint32_t j = i + 1, k = 1; j < kRightArm + kArmSide && k < 3; j++)
            if (bones::Parent(parents, j) == f[k - 1]) f[k++] = j;
    }
    if (count != 5) return false;
    // the thumb is the finger whose root is furthest from the others'
    uint32_t thumb = 0;
    float most = -1;
    for (uint32_t a = 0; a < 5; a++) {
        float sum = 0;
        for (uint32_t b = 0; b < 5; b++) sum += bones::Length(at(fingers[a][0]) - at(fingers[b][0]));
        if (sum > most) most = sum, thumb = a;
    }
    if (thumb_bones) *thumb_bones = fingers[thumb];
    // of the four others, the root nearest the thumb's is the first finger's, the furthest the little finger's
    uint32_t first = 5, little = 5;
    float nearest = 1e9f, furthest = -1;
    V middle{};
    for (uint32_t a = 0; a < 5; a++) {
        if (a == thumb) continue;
        const float d = bones::Length(at(fingers[a][0]) - at(fingers[thumb][0]));
        if (d < nearest) nearest = d, first = a;
        if (d > furthest) furthest = d, little = a;
        for (uint32_t b : fingers[a]) middle = middle + at(b) * (1.0f / 12);
    }
    // bones out of place (not numbers) leave no nearest and no furthest: there is no fist to find
    if (first == 5 || little == 5 || first == little) return false;
    const V along = bones::Unit(at(fingers[first][0]) - at(fingers[little][0]));
    V edge = middle - hand;
    edge = bones::Unit(edge - along * bones::Dot(edge, along));
    if (!(bones::Length(along) > 0.5f) || !(bones::Length(edge) > 0.5f)) return false;
    fist.r[2] = along;
    fist.r[1] = edge * -1.0f;
    fist.r[0] = bones::Cross(fist.r[1], fist.r[2]);
    fist.t = middle;
    return true;
}

// a strike's frame, part of it done: both strikes slash; the rest's when there is none
game::KnifePose FrameAt(float part, int strike) {
    using game::KnifePose;
    const KnifePose* frames = strike ? game::kKnifeSlash : game::kKnifeRest;
    const size_t count = strike ? std::size(game::kKnifeSlash) : 1;
    const float at = std::clamp(part, 0.0f, 1.0f) * float(count - 1);
    const size_t i = std::min(size_t(at), count - 1), j = std::min(i + 1, count - 1);
    const float k = at - float(i);
    KnifePose f{};
    for (int n = 0; n < 3; n++) {
        f.at[n] = frames[i].at[n] + (frames[j].at[n] - frames[i].at[n]) * k;
        f.blade[n] = frames[i].blade[n] + (frames[j].blade[n] - frames[i].blade[n]) * k;
        f.edge[n] = frames[i].edge[n] + (frames[j].edge[n] - frames[i].edge[n]) * k;
        f.forearm[n] = frames[i].forearm[n] + (frames[j].forearm[n] - frames[i].forearm[n]) * k;
    }
    return f;
}

// a turn, in the row form of M, that takes the frame from's axes to to's, about pivot
M Onto(const M& from, const M& to, V pivot) {
    auto part = [](V v, int r) { return r == 0 ? v.x : r == 1 ? v.y : v.z; };
    M m{};
    for (int r = 0; r < 3; r++)  // where each of the world's axes goes: its parts along from's axes, along to's
        m.r[r] = to.r[0] * part(from.r[0], r) + to.r[1] * part(from.r[1], r) + to.r[2] * part(from.r[2], r);
    m.t = pivot - bones::Turned(pivot, m);
    return m;
}


// A computer player's animation is picked from a table by what it does (a row) and how it holds its weapon (a column,
// 0x1EDB0 by the weapon: pc_guns.cpp has the knife held as the fists, column 0x18). The fists, and the thrown weapons,
// run as a pistol does, the arm held out ahead: holding the knife, in the matches that have it, they run as the rifles'
// column does: the fists close at the chest, the knife upright in the right. Only the run and the sprint: walking, standing
// and striking stay the fists'.
constexpr uint32_t kAnimationTable = 0x169338, kTableColumns = 0x1B, kFistsColumn = 0x18;
constexpr uint32_t kRunRows[] = {0xDC, 0xE8};  // running, sprinting
std::array<uint16_t, std::size(kRunRows)> g_fists_run{};

uint32_t RunEntry(uint32_t row) { return kAnimationTable + (row * kTableColumns + kFistsColumn) * 4; }

void RunWithKnife(bool knife) {
    for (size_t i = 0; i < std::size(kRunRows); i++) {
        uint16_t& entry = G<uint16_t>(RunEntry(kRunRows[i]));
        if (knife && !g_fists_run[i]) g_fists_run[i] = entry, entry = g_tune.run;
        if (!knife && g_fists_run[i]) entry = g_fists_run[i], g_fists_run[i] = 0;
    }
}

void Restore() {
    if (g_own.size() == kRecordSize) std::memcpy(&G<uint8_t>(Record(game::kKnifeRecord)), g_own.data(), kRecordSize);
    g_own.clear();
    g_in_play = false;
    RunWithKnife(false);
}

}  // namespace

bool game::KnifeHere() {
    if (!g_knife.read) Read();
    return g_knife.good;
}

bool game::KnifeOffered() { return KnifeHere(); }

float game::KnifeClock() { return g_clock; }

bool game::KnifeInPlay() { return g_in_play && R32(kMultiplayer); }

void game::LendKnife(std::span<uint32_t> weapons) {
    Restore();
    if (std::ranges::find(weapons, kKnife) == weapons.end()) return;
    if (!R32(kMultiplayer)) {
        std::ranges::replace(weapons, kKnife, kP99);
        return;
    }
    // without its model it is still given, and looks like the fists it is made from (in hand and on the ground)
    const bool model = KnifeHere();
    uint32_t r = Record(kKnifeRecord);
    const uint8_t* at = &G<uint8_t>(r);
    g_own.assign(at, at + kRecordSize);
    std::memcpy(&G<uint8_t>(r), &G<uint8_t>(Record(kUnarmed)), kRecordSize);
    G<uint16_t>(r) = G<uint16_t>(r + 2) = uint16_t(kKnifeRecord);
    G<float>(r + kDamage) = kKnifeDamage;
    G<float>(r + kReach) = kKnifeReach;
    W32(r + kName, kText);
    W32(r + kBrief, kText + 1);
    W32(r + kPause, kKnifePause);
    W32(r + kHandModel, kMatchHands);
    if (model) W32(r + kWorldMesh, kMeshResource);
    g_in_play = true;
    RunWithKnife(true);
    LOGR("knife: in play as weapon %X%s", kKnifeRecord, model ? "" : ", drawn as the fists for its model is missing");
}

void game::TakeBackKnife() { Restore(); }

uint32_t game::KnifeText(uint32_t id) {
    if (id != kText && id != kText + 1) return 0;
    static uint32_t text = 0;
    if (!text) {
        std::string name = GameText("Knife");
        text = mem::AllocSystem(uint32_t(name.size()) + 1);
        std::memcpy(&G<char>(text), name.c_str(), name.size() + 1);
    }
    return text;
}

uint32_t game::KnifeName() { return kText; }

uint32_t game::KnifeResource(X86Context& ctx, uint32_t id) {
    if (id != kMeshResource || !KnifeHere()) return 0;
    if (g_knife.resource && R32(kMeshes + kMeshSlot * 4) == g_knife.mesh.data) return g_knife.resource;
    if (!pcmodel::Build(ctx, g_knife.mesh, 1)) return 0;
    // another weapon's resource, which ours is like but for its mesh
    uint32_t like = 0;
    for (uint32_t weapon = 2; !like && weapon < kKnifeRecord; weapon++)
        if (uint32_t mesh = R32(Record(weapon) + kWorldMesh); mesh && mesh != kMeshResource)
            like = kernel::CallGuest(ctx, kFindResource, {mesh});
    if (!like) return 0;
    if (!g_knife.resource) g_knife.resource = mem::AllocSystem(kResourceSize);
    for (uint32_t i = 0; i < kResourceSize; i += 4) W32(g_knife.resource + i, R32(like + i));
    W32(g_knife.resource + 4, kMeshSlot);
    W32(kMeshes + kMeshSlot * 4, g_knife.mesh.data);
    return g_knife.resource;
}

void game::FreeKnife(X86Context& ctx) {
    FreeMeshBuffers(ctx, g_knife.mesh.vertex_buffer, g_knife.mesh.index_buffer);
    g_knife.mesh.vertex_buffer = g_knife.mesh.index_buffer = 0;
    g_knife.mesh.tried = false;
    if (R32(kMeshes + kMeshSlot * 4) == g_knife.mesh.data && g_knife.mesh.data) W32(kMeshes + kMeshSlot * 4, 0);
    for (Rest& rest : g_rest) rest.seen = false;
}

void game::ForgetKnifeBuffers() { g_knife.mesh.vertex_buffer = g_knife.mesh.index_buffer = 0; }

bool game::HasKnife(uint32_t object) { return KnifeInPlay() && Carries(Pack(object), kKnifeRecord); }

void game::GiveKnife(X86Context& ctx, uint32_t object) {
    constexpr uint32_t kGive = 0xBA5E0, kGiveComputer = 0x1E6F0;  // (its own, weapon, rounds)
    if (!KnifeInPlay() || !object || HasKnife(object)) return;
    bool player = G<uint8_t>(object + kType) == kPlayer;
    kernel::CallGuest(ctx, player ? kGive : kGiveComputer, {R32(object + kOwn), kKnifeRecord, 1});
}

std::array<bool, match_slots::kAll> g_no_punch{};
struct Held {
    uint32_t who = 0;
    bool knife = false;
};
std::array<Held, match_slots::kAll> g_held{};  // who was in each place, last frame, and whether with the knife in hand

void game::KnifeOutAgain(uint32_t object) {
    for (Held& h : g_held)
        if (h.who == object) h.knife = false;
}

void game::KnifeFrame(X86Context& ctx) {
    constexpr uint32_t kTakeOut = 0x1E470;  // a computer player's (its own, weapon, 0, 1: that one)
    if (!KnifeInPlay()) return;
    const float step = G<float>(kStepTime);
    g_clock += step;
    for (Lunged& l : g_lunged) {
        if (l.slash >= 0 && (l.slash += step) > game::kKnifeSlashTime) l.slash = -1;
        if (l.draw >= 0 && (l.draw += step) > game::kKnifeDrawTime) l.draw = -1;
    }
    const X86Context before = ctx;
    for (uint32_t slot = 0; slot < match_slots::kAll; slot++) {
        uint32_t who = R32(match_slots::kObjects + slot * match_slots::kSize);
        uint32_t pack = Pack(who);
        if (who && game::LanPuppet(who)) {  // another copy plays it: its knife is that copy's
            g_held[slot] = {who, false};
            continue;
        }
        // taken out (from the wheel, a spawn, a gun gone empty): no strike till it is up, a player's brought up
        const bool knife = pack && InHand(who) == int(kKnifeRecord);
        if (knife && !(g_held[slot].who == who && g_held[slot].knife)) {
            game::RestKnife(who, game::kKnifeDrawTime);
            for (uint32_t i = 0; i < 4; i++)
                if (R32(kPlayers + i * 4) == who) g_lunged[i].draw = 0, g_lunged[i].slash = -1, game::KnifeTakenOut(ctx, who);
        }
        g_held[slot] = {who, knife};
        if (!pack) continue;
        if (!Carries(pack, kKnifeRecord)) {  // the punch back once the knife is taken (Gun Game moves on)
            if (g_no_punch[slot]) G<uint8_t>(pack + kUnarmed * 12 + 2) = 1;
            g_no_punch[slot] = false;
            continue;
        }
        G<uint8_t>(pack + kUnarmed * 12 + 2) = 0;  // no punch
        g_no_punch[slot] = true;
        if (InHand(who) != int(kUnarmed)) continue;
        if (G<uint8_t>(who + kType) == kPlayer) G<int8_t>(R32(who + kHolder) + kWanted) = int8_t(kKnifeRecord);
        else kernel::CallGuest(ctx, kTakeOut, {R32(who + kOwn), kKnifeRecord, 0, 1});
    }
    ctx = before;
}

// The figure whose arms were last posed for the knife. While the game is paused it does not pose them again, but its
// bones keep the pose: the knife is drawn in that hand still.
uint32_t g_kept = 0;

void game::BeginKnife(uint32_t figure) {
    g_drawing = {};
    // with RetroWars's looks it is held and swung as its M7 (pc_guns.cpp)
    if (!KnifeInPlay() || !g_knife.good || KnifeLooked()) return void(g_kept = 0);
    uint32_t i = PlayerOf(figure);
    if (i == 4 || InHand(R32(kPlayers + i * 4)) != int(kKnifeRecord)) {
        if (g_kept == figure) g_kept = 0;
        return;
    }
    g_drawing.figure = figure;
    g_drawing.player = i;
    Lunged& l = g_lunged[i];
    g_drawing.draw = l.draw >= 0 ? std::clamp(l.draw / game::kKnifeDrawTime, 0.0f, 1.0f) : 1;
    const bool lunging = game::KnifeLunge(R32(kPlayers + i * 4));
    if (l.on && !lunging) l.cut = kCutTime;
    l.on = lunging;
    if (lunging || l.cut > 0) {
        const Tune& t = g_tune;
        g_drawing.strike = 1;
        g_drawing.lunging = lunging;
        g_drawing.part = lunging ? t.lunge_at : t.lunge_at + (1 - t.lunge_at) * (1 - l.cut / kCutTime);
        if (!lunging) l.cut -= G<float>(kStepTime);
        return;
    }
    // the slash starts with the figure's punch, and plays on: a punch the knife did not make (resting) is no slash
    uint32_t body = R32(figure + kFigure), animation = body ? R32(body + kFigureAnimation) : 0;
    const uint32_t id = animation ? R32(animation + kAnimationId) : 0, r = Record(kKnifeRecord);
    const bool striking = animation && G<int16_t>(figure + kHandState) == kStriking &&
                          (id == R32(r + kStrike) || id == R32(r + kOtherStrike));
    if (striking && !l.striking && l.slash < 0 && l.draw < 0) l.slash = 0;
    l.striking = striking;
    const uint32_t object = R32(kPlayers + i * 4);
    if (l.slash > 0.1f && game::KnifeStruckAt(object) < g_clock - l.slash - 0.1f) l.slash = -1;
    if (l.slash < 0) return;
    g_drawing.strike = 1;
    g_drawing.part = std::clamp(l.slash / game::kKnifeSlashTime, 0.0f, 1.0f);
}

// the knife's strikes in flight, each with its shooter: a round's object is used again once it is gone
struct Struck {
    uint32_t round = 0, shooter = 0;
};
std::array<Struck, 16> g_struck{};
size_t g_next_struck = 0;
constexpr uint32_t kRoundRecord = 0x38, kRoundShooter = 0x24;

bool game::KnifeRound(uint32_t round) {
    uint32_t data = round ? R32(round + kOwn) : 0;
    if (!KnifeInPlay() || !data) return false;
    if (R32(data + kRoundRecord) == Record(kKnifeRecord)) return true;
    if (R32(data + kRoundRecord) != Record(kUnarmed)) return false;
    for (const Struck& s : g_struck)
        if (s.round == round && s.shooter == R32(data + kRoundShooter)) return true;
    return false;
}

uint32_t game::KnifeStrikeRecord(uint32_t record) {
    return KnifeInPlay() && record == Record(kKnifeRecord) ? Record(kUnarmed) : record;
}

void game::KnifeStruck(uint32_t record, uint32_t round) {
    uint32_t data = round ? R32(round + kOwn) : 0;
    if (!KnifeInPlay() || record != Record(kKnifeRecord) || !data) return;
    g_struck[g_next_struck] = {round, R32(data + kRoundShooter)};
    g_next_struck = (g_next_struck + 1) % g_struck.size();
}

bool game::KnifeAim(uint32_t player, float from[3], float way[3]) {
    if (!KnifeInPlay() || InHand(player) != int(kKnifeRecord) || G<uint8_t>(player + kType) != kPlayer) return false;
    uint32_t controller = R32(player + kOwn), figure = controller ? R32(controller + kControllerHand) : 0;
    if (!figure) return false;
    const V at = Row(figure + kObjectMatrix, 3), ahead = bones::Unit(Row(figure + kObjectMatrix, 2));
    from[0] = at.x, from[1] = at.y, from[2] = at.z;
    way[0] = ahead.x, way[1] = ahead.y, way[2] = ahead.z;
    return true;
}

bool game::PersonEyes(uint32_t object, float from[3], float way[3], float right[3], float up[3]) {
    constexpr uint32_t kViews = 0x1F661C;  // one per person, as kPlayers
    constexpr uint32_t kViewPosition = 0xB8, kViewAxes = 0x180;  // right, up, forward, 0x10 apart
    uint32_t view = 0;
    for (uint32_t i = 0; object && i < 4 && !view; i++)
        if (R32(kPlayers + i * 4) == object) view = R32(kViews + i * 4);
    if (!view) return false;
    const V at = G<V>(view + kViewPosition), r = bones::Unit(G<V>(view + kViewAxes)),
            u = bones::Unit(G<V>(view + kViewAxes + 0x10)), ahead = bones::Unit(G<V>(view + kViewAxes + 0x20));
    if (!bones::Finite(at) || !(bones::Length(ahead) > 0.5f) || !(bones::Length(r) > 0.5f) || !(bones::Length(u) > 0.5f))
        return false;
    for (int i = 0; i < 3; i++)
        from[i] = (&at.x)[i], way[i] = (&ahead.x)[i], right[i] = (&r.x)[i], up[i] = (&u.x)[i];
    return true;
}

// The slash's blade crosses the middle of the view near this part of it (between kKnifeSlash's 10th and 11th frames,
// going right and down): where it meets whoever it hits.
constexpr float kCrossPart = 0.47f;

float game::KnifeCutIn(uint32_t object) {
    for (uint32_t i = 0; object && i < 4; i++) {
        if (R32(kPlayers + i * 4) != object || G<uint8_t>(object + kType) != kPlayer) continue;
        const Lunged& l = g_lunged[i];
        const Tune& t = g_tune;
        if (l.on || l.cut > 0) {  // a lunge's cut: from where it is held, part lunge_at, on over kCutTime
            const float done = l.on ? 0 : kCutTime - l.cut;
            return std::max(0.0f, (kCrossPart - t.lunge_at) / (1 - t.lunge_at) * kCutTime - done);
        }
        // the slash starts with the figure's punch, which may be drawn after its round hits
        const float done = std::max(l.slash, 0.0f);
        return std::max(0.0f, kCrossPart * game::kKnifeSlashTime - done);
    }
    return 0;
}

bool game::KnifeAxes(uint32_t object, float right[3], float up[3]) {
    V r{}, u{0, 1, 0};
    uint32_t controller = object && G<uint8_t>(object + kType) == kPlayer ? R32(object + kOwn) : 0;
    uint32_t figure = controller ? R32(controller + kControllerHand) : 0;
    if (figure) {  // the eyes': left, up, ahead
        r = Row(figure + kObjectMatrix, 0) * -1.0f;
        u = Row(figure + kObjectMatrix, 1);
    } else if (object) {
        r = Row(object + kObjectMatrix, 0) * -1.0f;
    }
    r = bones::Unit(r), u = bones::Unit(u);
    if (!(bones::Length(r) > 0.5f) || !(bones::Length(u) > 0.5f) || !bones::Finite(r) || !bones::Finite(u)) return false;
    right[0] = r.x, right[1] = r.y, right[2] = r.z;
    up[0] = u.x, up[1] = u.y, up[2] = u.z;
    return true;
}

void game::EndKnife() { g_drawing = {}; }

bool game::PosesKnifeArms(uint32_t object) { return g_drawing.figure && g_drawing.figure == object; }

void game::PoseKnifeArms(uint32_t instance) {
    uint32_t world = R32(instance + bones::kWorld), figure = g_drawing.figure;
    if (!world || !figure) return;
    auto bone = [&](uint32_t i) { return world + i * bones::kMatrixSize; };
    const V left = bones::Unit(Row(figure + kObjectMatrix, 0)), up = bones::Unit(Row(figure + kObjectMatrix, 1));
    const V ahead = bones::Unit(Row(figure + kObjectMatrix, 2));
    // the left arm out of sight
    const V away = up * -g_tune.left_away;
    for (uint32_t i = 1; i <= kLeftSleeve; i = i == kArmSide ? kLeftSleeve : i + 1) {
        M m = bones::Load(bone(i));
        m.t = m.t + away;
        bones::Store(bone(i), m);
    }
    // the right as at rest, while the figure punches; the rest is kept relative to the eyes
    Rest& rest = g_rest[g_drawing.player];
    M eyes = bones::Load(figure + kObjectMatrix), from_eyes;
    if (bones::Inverse(eyes, from_eyes) && !g_drawing.strike) {
        for (uint32_t i = 0; i < kArmSide; i++) rest.bones[i] = bones::Then(bones::Load(bone(kRightArm + i)), from_eyes);
        rest.seen = true;
    }
    std::array<M, kArmSide> arm;
    for (uint32_t i = 0; i < kArmSide; i++)
        arm[i] = g_drawing.strike && rest.seen ? bones::Then(rest.bones[i], eyes) : bones::Load(bone(kRightArm + i));
    // turned about the shoulder, the forearm twisted at the wrist
    auto posed = [&](const ArmTurn& turn) {
        std::array<M, kArmSide> out = arm;
        const V shoulder = out[0].t;
        const M swing = bones::Then(bones::Then(Turn(up, turn.left, shoulder), Turn(left, turn.down, shoulder)),
                                    Turn(ahead, turn.roll, shoulder));
        for (M& m : out) m = bones::Then(m, swing);
        const V wrist = out[2].t, elbow = out[1].t;
        const M twist = Turn(wrist - elbow, turn.wrist, wrist);
        for (uint32_t i = 2; i < kArmSide; i++) out[i] = bones::Then(out[i], twist);
        return out;
    };
    // where the strike has the fist, from where it is held at rest, its moves made our size
    const Tune& t = g_tune;
    game::KnifePose frame = FrameAt(g_drawing.part, g_drawing.strike);
    const game::KnifePose still = game::kKnifeRest[0];
    const V right = left * -1.0f;
    auto in_view = [&](const float v[3]) { return right * v[0] + up * v[1] + ahead * v[2]; };
    // taking it out: up from below the view, eased to a stop, the blade turning up from ahead
    const float out = 1 - g_drawing.draw, below = out * out * out;
    for (int n = 0; n < 3; n++) frame.blade[n] += (t.draw_blade[n] - frame.blade[n]) * out * out;
    const V hold = eyes.t + left * t.hold[0] + up * (t.hold[1] - t.draw_drop * below) +
                   ahead * (t.hold[2] - t.draw_back * below + (g_drawing.lunging ? t.thrust : 0));
    const float moved[3] = {frame.at[0] - still.at[0], frame.at[1] - still.at[1], frame.at[2] - still.at[2]};
    const V target = hold + in_view(moved) * t.motion;
    // the arm in its shape at rest, from a shoulder kept below the view, turned to reach there
    arm = posed(t.rest);
    const std::array<M, kArmSide> rested = arm;
    const V shoulder = rested[0].t + (hold - rested[2].t);
    for (M& m : arm) m.t = m.t + (shoulder - arm[0].t);
    const V reached = arm[2].t - shoulder, wanted = target - shoulder;
    if (bones::Length(reached) > 1e-3f && bones::Length(wanted) > 1e-3f) {
        const M aim = bones::TurnAbout(bones::Unit(reached), bones::Unit(wanted), shoulder);
        for (M& m : arm) m = bones::Then(m, aim);
    }
    // the forearm, from the elbow, the way the strike has it
    const V elbow = arm[1].t, forearm = arm[2].t - elbow, along = bones::Unit(in_view(frame.forearm));
    if (bones::Length(forearm) > 1e-3f && bones::Length(along) > 0.5f) {
        const M turn = bones::TurnAbout(bones::Unit(forearm), along, elbow);
        for (uint32_t i = 1; i < kArmSide; i++) arm[i] = bones::Then(arm[i], turn);
    }
    // the hand, at the wrist, so that its fist holds the knife the way the strike has it
    constexpr uint32_t kParents = 0x20;
    const uint32_t model = R32(instance + bones::kModel), parents = model ? R32(model + kParents) : 0;
    auto at = [&](uint32_t i) { return arm[i - kRightArm].t; };
    M fist;
    if (parents && FistOf(parents, at, fist)) {
        M wanted_fist{};
        wanted_fist.r[2] = bones::Unit(in_view(frame.blade));
        const V edge = in_view(frame.edge);
        wanted_fist.r[1] = bones::Unit((edge - wanted_fist.r[2] * bones::Dot(edge, wanted_fist.r[2])) * -1.0f);
        wanted_fist.r[0] = bones::Cross(wanted_fist.r[1], wanted_fist.r[2]);
        const M turn = Onto(fist, wanted_fist, arm[2].t);
        for (uint32_t i = 2; i < kArmSide; i++) arm[i] = bones::Then(arm[i], turn);
        std::array<uint32_t, 3> thumb{};
        FistOf(parents, at, fist, &thumb);
        // the thumb, folded flat and sharp over the fists' fingers, laid along the handle
        for (uint32_t joint = 0; joint < 3; joint++)
            for (uint32_t axis = 0; axis < 3; axis++) {
                const M turn = Turn(fist.r[axis], t.thumb[joint][axis], arm[thumb[joint] - kRightArm].t);
                for (uint32_t k = joint; k < 3; k++) arm[thumb[k] - kRightArm] = bones::Then(arm[thumb[k] - kRightArm], turn);
            }
    } else {
        fist.t = arm[2].t;
    }
    // and all of it moved so that the fist is there
    const V short_of = target - fist.t;
    for (M& m : arm) m.t = m.t + short_of;
    for (uint32_t i = 0; i < kArmSide; i++) bones::Store(bone(kRightArm + i), arm[i]);
    W32(instance + bones::kMade, R32(instance + bones::kMade) & ~kSkinMade);
    g_drawing.posed = true;
    g_kept = figure;
}

namespace {

// The hole of the right fist, from its fingers' bones: the handle goes through it along the knuckles, the blade out by
// the thumb and the edge the way the fingers close. In it the model's own axes: x across, y the back of the blade, z the
// blade, the handle's middle at its middle.
bool Fist(uint32_t instance, uint32_t world, M& fist) {
    constexpr uint32_t kParents = 0x20;  // in the model: a byte a bone, its parent in the low 7 bits
    const uint32_t model = R32(instance + bones::kModel), parents = model ? R32(model + kParents) : 0;
    return parents && FistOf(parents, [&](uint32_t i) { return bones::Load(world + i * bones::kMatrixSize).t; }, fist);
}

}  // namespace

void game::DrawKnife(X86Context& ctx, uint32_t item) {
    if (!g_drawing.figure || g_drawing.drawn || g_drawing.inside) return;
    if (!g_drawing.posed && g_kept != g_drawing.figure) return;
    uint32_t mesh = item ? R32(item + 4) : 0;
    uint32_t body = R32(g_drawing.figure + kFigure), world = body ? R32(body + kInstance + bones::kWorld) : 0;
    // made again in each level (FreeKnife let its buffers go at the last one's end, the record kept): drawn with the
    // old ones, the game read a buffer that was gone and crashed
    if (!mesh || !world || !pcmodel::Build(ctx, g_knife.mesh, 1) || !g_knife.mesh.data) return;
    g_drawing.drawn = true;
    const Tune& t = g_tune;
    M hand;
    if (!Fist(body + kInstance, world, hand)) return;
    M grip = bones::Then(bones::Then(Turn({1, 0, 0}, t.grip[0], {}), Turn({0, 1, 0}, t.grip[1], {})),
                         Turn({0, 0, 1}, t.grip[2], {}));
    for (V& r : grip.r) r = r * t.size;
    const game::FighterLook look = game::PcFighterLook(R32(kPlayers + g_drawing.player * 4));
    const bool retro = look != game::FighterLook::None && look != game::FighterLook::Pc &&
                       look != game::FighterLook::Mission;
    const float* at = retro ? t.at_retro : t.at;
    grip.t = {at[0], at[1], at[2]};
    M placed = bones::Then(grip, hand);
    static const uint32_t matrix = mem::AllocSystem(0x40);
    for (uint32_t row = 0; row < 3; row++) {
        G<V>(matrix + row * 16) = placed.r[row];
        G<float>(matrix + row * 16 + 12) = 0;
    }
    G<V>(matrix + 48) = placed.t;
    G<float>(matrix + 60) = 1;
    uint32_t own = R32(kMeshes + mesh * 4);
    W32(kMeshes + mesh * 4, g_knife.mesh.data);
    g_drawing.inside = true;
    const X86Context before = ctx;
    kernel::CallGuest(ctx, kDrawMesh, {item, matrix, 0});
    ctx = before;
    g_drawing.inside = false;
    W32(kMeshes + mesh * 4, own);
}

namespace {
std::unordered_map<uint32_t, M> g_fists;  // where the knife goes in each one's fist, as last posed

// a matrix of ours in place of the game's
uint32_t Placed(uint32_t matrix, const M& held, float size) {
    constexpr uint32_t kRing = 16;
    static const uint32_t ring = mem::AllocSystem(0x40 * kRing);
    static uint32_t next = 0;
    uint32_t out = ring + (next++ % kRing) * 0x40;
    for (uint32_t b = 0; b < 0x40; b += 4) G<uint32_t>(out + b) = G<uint32_t>(matrix + b);
    for (uint32_t i = 0; i < 3; i++) G<V>(out + i * 16) = held.r[i] * size;
    G<V>(out + 48) = held.t;
    return out;
}
}

bool game::HoldsKnife(uint32_t object) {
    if (!object || !KnifeInPlay()) return false;
    const uint8_t type = G<uint8_t>(object + kType);
    return (type == kPlayer || type == kComputer) && InHand(object) == int(kKnifeRecord);
}

// Holding a pistol or nothing, a character's fingers lie open: the knife's holder closes them. Each finger's two parts
// are turned to where a fist has them, whatever the animation did, and the knife's place in it is kept for
// KnifeWorldMatrix.
void game::CloseFist(uint32_t object, uint32_t instance) {
    constexpr uint32_t kHand = 35, kThumb = 36, kFirst = 38, kOthers = 40;  // of the 73, the right's; the next bone is each's second
    const uint32_t world = R32(instance + bones::kWorld);
    if (!world) return;
    auto bone = [&](uint32_t i) { return world + i * bones::kMatrixSize; };
    const V hand = bones::Load(bone(kHand)).t, first = bones::Load(bone(kFirst)).t, others = bones::Load(bone(kOthers)).t;
    const V knuckles = (first + others) * 0.5f;
    const V ahead = bones::Unit(knuckles - hand);
    V side = first - others;
    side = bones::Unit(side - ahead * bones::Dot(side, ahead));
    const V palm = bones::Cross(side, ahead);
    if (!(bones::Length(palm) > 0.9f) || bones::Length(knuckles - hand) > 0.3f) return;  // also bones that are not numbers
    auto close = [&](uint32_t root, V to, V then) {
        M a = bones::Load(bone(root)), b = bones::Load(bone(root + 1)), back;
        const V way = bones::Unit(b.t - a.t);
        if (!bones::Inverse(a, back)) return;
        // a part lies along its bone's first axis, one way in one hand and the other in the other
        const V own{bones::Turned(way, back).x < 0 ? -1.0f : 1.0f, 0, 0};
        M turn = bones::TurnAbout(way, to, a.t);
        a = bones::Then(a, turn), b = bones::Then(b, turn);
        turn = bones::TurnAbout(bones::Unit(bones::Turned(own, b)), then, b.t);
        b = bones::Then(b, turn);
        if (!bones::Finite(a.r[0]) || !bones::Finite(b.r[0]) || !bones::Finite(b.t)) return;
        bones::Store(bone(root), a), bones::Store(bone(root + 1), b);
    };
    auto bent = [&](float degrees) {
        const float a = degrees * 0.01745329f;
        return ahead * std::cos(a) + palm * std::sin(a);
    };
    auto at = [&](const float (&v)[3]) { return ahead * v[0] + palm * v[1] + side * v[2]; };
    const Tune& t = g_tune;
    close(kFirst, bent(t.finger[0]), bent(t.finger[1]));
    close(kOthers, bent(t.finger[0]), bent(t.finger[1]));
    close(kThumb, bones::Unit(at(t.thumb_way[0])), bones::Unit(at(t.thumb_way[1])));
    // the model's axes as in FistOf: the blade out by the thumb, its edge the way the fingers point
    const float lean = t.held_lean * 0.01745329f;
    M fist;
    fist.r[2] = side * std::cos(lean) + ahead * std::sin(lean);
    fist.r[1] = (ahead * std::cos(lean) - side * std::sin(lean)) * -1.0f;
    fist.r[0] = bones::Cross(fist.r[1], fist.r[2]);
    fist.t = knuckles + at(t.held_in);
    if (g_fists.size() > 64) g_fists.clear();
    g_fists[object] = fist;
}

// Others' hands hold a weapon's figure as a gun, along its length: the knife pointed ahead, or down with the arm. It is
// turned in the hand's own space instead, so that it is upright in the fist and turns with the hand: the blade up out of
// the fist and leaning ahead, the edge the way the barrel would point. The hand's axes are made square and of one length
// first, so the knife is never stretched or sheared. One lying about is left as it lies: a held one is by someone.
uint32_t game::KnifeWorldMatrix(uint32_t item, uint32_t matrix) {
    constexpr float kBeside = 0.9f, kAbove = 2.2f;  // a hand from its holder's position, across and up or down
    uint32_t mesh = item && matrix ? R32(item + 4) : 0;
    if (mesh != kMeshSlot || g_drawing.inside || !KnifeInPlay()) return matrix;
    const V at = G<V>(matrix + 48);
    uint32_t holder = 0;
    for (uint32_t slot = 0; slot < match_slots::kAll && !holder; slot++) {
        uint32_t who = R32(match_slots::kObjects + slot * match_slots::kSize);
        if (!who || InHand(who) != int(kKnifeRecord)) continue;
        V d = at - G<V>(who + 0x24);
        if (std::sqrt(d.x * d.x + d.z * d.z) < kBeside && std::abs(d.y) < kAbove) holder = who;
    }
    if (!holder) return matrix;
    const V row[3] = {Row(matrix, 0), Row(matrix, 1), Row(matrix, 2)};
    constexpr float kLarger = 1.22f;  // as in first person: about the grip, the model's middle, so it stays in the fist
    const float size = (bones::Length(row[0]) + bones::Length(row[1]) + bones::Length(row[2])) / 3 * kLarger;
    if (!(size > 0) || !bones::Finite(row[0]) || !bones::Finite(row[1]) || !bones::Finite(row[2])) return matrix;
    constexpr float kInReach = 0.4f;  // of the gun's place, or the fist was another time's
    if (const auto fist = g_fists.find(holder); fist != g_fists.end() && bones::Length(fist->second.t - at) < kInReach)
        return Placed(matrix, fist->second, size);
    // one drawn without a fist: the hand's axes squared: ahead as it is, up made square to it, left square to both on the side the game has it
    const V ahead = bones::Unit(row[2]);
    V up = row[1] - ahead * bones::Dot(row[1], ahead);
    if (!(bones::Length(up) > 1e-4f)) return matrix;
    up = bones::Unit(up);
    V left = bones::Cross(up, ahead);
    if (bones::Dot(left, row[0]) < 0) left = left * -1.0f;  // a mirrored hand stays mirrored, as the game draws its guns
    const M hand{{left, up, ahead}, at};
    const M turn = bones::Then(bones::Then(Turn({0, 0, 1}, g_tune.held_turn[2], {}), Turn({0, 1, 0}, g_tune.held_turn[1], {})),
                               Turn({1, 0, 0}, g_tune.held_turn[0], {}));
    M local = turn;
    local.t = V{g_tune.held_at[0], g_tune.held_at[1], g_tune.held_at[2]};
    const M held = bones::Then(local, hand);
    return Placed(matrix, held, size);
}
