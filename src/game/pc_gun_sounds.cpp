#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "common/save_keep.h"
#include "common/resources.h"
#include "core/log.h"
#include "game/mission_hands.h"
#include "game/pc_guns.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// The PC guns' own sounds. The game plays the console gun's sounds as ever, with their level, place and echo; only the
// samples are the PC's. The console's reload is a few clicks timed to its own animation: they are silent, and the PC's
// reload plays whole from its start, as the minigun's barrels do.
namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kBanks = 0x279518;   // the loaded banks' tables of samples, 0x24 apart
constexpr uint32_t kRowSize = 0x24;     // of both
constexpr uint32_t kRowData = 4;        // then its size and rate
constexpr uint32_t kRowFormat = 0x14;   // 1: mono ADPCM
constexpr uint32_t kSoundId = 8;        // in the playing sound
constexpr uint32_t kIdMask = 0xFFFFF;
constexpr uint32_t kPlayAt = 0xCB8C0;  // (id, place, level, reach, 0, pitch, 0, 0): what asks for the sound
constexpr uint32_t kAsking = 0x29A134;   // the first of the list of those, the next at +4
constexpr uint32_t kAskedPlace = 8;
constexpr uint32_t kAskedId = 0x24;
constexpr uint32_t kAskedState = 0x40;  // byte, 2: to stop
constexpr uint32_t kLevel = 0x42C80000;  // 100.0f
constexpr uint32_t kAimsShot = 0x40D;     // in the player's hands, where the FAMAS is held as the AIMS-20
constexpr uint32_t kFamasShot = 0x422;    // of the one on a stand, whose place ours takes (tools/famas/make_hands.py)
// the AIMS-20's reload, which the FAMAS borrows, is a laser rifle's: the SG 552's goes with it, the magazine out, in and
// the bolt
constexpr uint32_t kFamasClicks[][2] = {{0x409, 0x058}, {0x408, 0x059}, {0x405, 0x05A}};

constexpr uint32_t kRaise = 0x282, kLower = 0x283;  // any gun's
constexpr uint32_t kPlayers = 4;
constexpr size_t kGuns = 3;  // the FAMAS has the console's
static_assert(kGuns == game::kFamas);

// the console sounds the PC's stand in for
struct Ids {
    uint32_t shots[2];   // in the player's hands, and in others'
    uint32_t reload[4];  // the first lends itself to ours
} constexpr kIds[kGuns] = {
    {{0x1FB, 0x427}, {0x206, 0x208, 0x207, 0x205}},
    {{0x003, 0x426}, {0x054, 0x055, 0x056, 0x057}},
    {{0x004, 0x430}, {0x058, 0x059, 0x05A, 0x053}},
};

// a gun's in a mission, by the weapon that lends it its figure; only the player's are ever replaced by number
const Ids& MissionIds(size_t gun) {
    switch (game::MissionGunLender(gun)) {
        case 0x12: return kIds[1];
        case 0x16:
        case 0x19: return kIds[2];
        default: return kIds[0];
    }
}

// the shot the game has loaded for that weapon, in others' hands
uint32_t MissionShotLike(size_t gun) {
    constexpr uint32_t kRecordShot = 0x18D000, kRecordSize = 0x10C;
    return G<uint16_t>(kRecordShot + game::MissionGunLender(gun) * kRecordSize);
}

struct Sample {
    uint32_t data, size, rate;
};
std::vector<Sample> g_samples[kGuns][size_t(game::GunSound::kCount)];
bool g_good = false;
struct FamasSample {
    uint32_t id;
    Sample sample;
};
std::vector<FamasSample> g_famas;  // its own shot (mission_hands.h)

struct Asked {
    uint32_t request = 0, id = 0;
} g_asked[kPlayers];
// our sounds asked for, which the game has yet to start
struct Waiting {
    uint32_t player, id;  // kOthers for a shot or a click of a mission's gun
    const Sample* sample;  // null for its own
    ULONGLONG asked;
};
constexpr uint32_t kOthers = kPlayers;
constexpr ULONGLONG kLongestWait = 100;  // ms, for a shot: the game drops some
std::vector<Waiting> g_waiting;
bool g_read = false;  // the file
save::Keep g_keep{g_samples, g_good, g_famas, g_waiting, g_read};

uint32_t Keep(const uint8_t* from, uint32_t size) {
    uint32_t to = mem::AllocContiguous(size, 0, 0xFFFFFFFF, 4);
    if (to) std::memcpy(&G<uint8_t>(to), from, size);
    return to;
}

// "PCS1"; each gun's sounds by kind: a count and each: rate, size, ADPCM
void Read() {
    if (g_read) return;
    g_read = true;
    for (const game::FamasSound& sound : game::FamasSounds())
        if (uint32_t data = Keep(sound.data.data(), uint32_t(sound.data.size())))
            g_famas.push_back({sound.id, {data, uint32_t(sound.data.size()), sound.rate}});
    std::ifstream in(game::Resource("xray") / "pc_guns.snd", std::ios::binary);
    std::vector<uint8_t> b((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    size_t p = 0;
    bool ok = true;
    auto word = [&] {
        uint32_t v = 0;
        if (b.size() - p < 4) return ok = false, v;
        std::memcpy(&v, b.data() + p, 4);
        p += 4;
        return v;
    };
    if (word() != 0x31534350) return;
    for (auto& gun : g_samples)
        for (auto& kind : gun)
            for (uint32_t n = word(); ok && n; n--) {
                uint32_t rate = word(), size = word();
                if (!ok || !size || size > b.size() - p) return;
                uint32_t data = Keep(b.data() + p, size);
                if (!data) return;
                kind.push_back({data, size, rate});
                p += size;
            }
    g_good = ok;
    LOGR("pc guns: sounds %s", ok ? "read" : "are cut short");
}

const Sample* Pick(size_t gun, game::GunSound kind) {
    static uint32_t turn = 0;
    const auto& of = g_samples[gun][size_t(kind)];
    return of.empty() ? nullptr : &of[turn++ % of.size()];
}

const Sample* Silence() {
    static const Sample none = [] {
        const uint8_t quiet[36 * 4] = {};
        return Sample{Keep(quiet, sizeof quiet), sizeof quiet, 32000};
    }();
    return none.data ? &none : nullptr;
}

// what plays in place of a console sound, null for itself
const Sample* InPlaceOf(uint32_t id) {
    using enum game::GunSound;
    ULONGLONG now = GetTickCount64();
    std::erase_if(g_waiting, [&](const Waiting& w) { return w.player == kOthers && now - w.asked > kLongestWait; });
    auto waits = std::find_if(g_waiting.begin(), g_waiting.end(), [&](const Waiting& w) { return w.id == id; });
    if (waits != g_waiting.end()) {
        const Sample* sample = waits->sample;
        g_waiting.erase(waits);
        return sample;
    }
    if (id == kRaise || id == kLower) {
        int gun = game::PcGunChanging(id == kRaise);
        return gun < 0 ? nullptr : Pick(size_t(gun), id == kRaise ? kDraw : kHolster);
    }
    if (game::MissionGuns()) {
        int gun = game::MissionGunInHand();
        if (gun < 0 || gun == int(game::kFamas)) return nullptr;
        const Ids& ids = MissionIds(size_t(gun));
        if (id == ids.shots[0]) return Pick(size_t(gun), kShot);
        bool reload = std::find(std::begin(ids.reload), std::end(ids.reload), id) != std::end(ids.reload);
        return reload ? Silence() : nullptr;
    }
    for (size_t i = 0; i < kGuns; i++) {
        if (!game::PcGunInPlay(i)) continue;
        if (std::find(std::begin(kIds[i].shots), std::end(kIds[i].shots), id) != std::end(kIds[i].shots))
            return Pick(i, kShot);
        if (std::find(std::begin(kIds[i].reload), std::end(kIds[i].reload), id) != std::end(kIds[i].reload))
            return Silence();
    }
    return nullptr;
}

// the request while it is still that sound's: one that ended may serve another
uint32_t Request(const Asked& asked) {
    for (uint32_t r = asked.request ? R32(kAsking) : 0; r; r = R32(r + 4))
        if (r == asked.request) return R32(r + kAskedId) == asked.id ? r : 0;
    return 0;
}

}  // namespace

void game::StopGunSound(uint32_t player) {
    if (uint32_t request = Request(g_asked[player])) G<uint8_t>(request + kAskedState) = 2;
    g_asked[player] = {};
}

void game::MoveGunSound(uint32_t player, uint32_t place) {
    uint32_t request = Request(g_asked[player]);
    for (uint32_t i = 0; request && i < 12; i += 4) W32(request + kAskedPlace + i, R32(place + i));
}

void game::StartGunSound(X86Context& ctx, uint32_t player, size_t gun, GunSound kind, uint32_t place) {
    StopGunSound(player);
    Read();
    const Sample* sample = g_good ? Pick(gun, kind) : nullptr;
    if (!sample) return;
    if (kind == GunSound::kSpinUp) {  // a sound shorter than the barrels' spin is played slower, to last as long
        static Sample slow;
        constexpr float kSamplesABlock = 64, kBytesABlock = 36;  // mono ADPCM
        float seconds = sample->rate ? float(sample->size) / kBytesABlock * kSamplesABlock / float(sample->rate) : 0;
        slow = *sample;
        if (seconds > 0 && seconds < kSpinUpSeconds) slow.rate = uint32_t(float(sample->rate) * seconds / kSpinUpSeconds);
        sample = &slow;
    }
    uint32_t id = (MissionGuns() ? MissionIds(gun) : kIds[gun]).reload[0];
    std::erase_if(g_waiting, [&](const Waiting& w) { return w.player == player; });  // one the game never started
    g_waiting.push_back({player, id, sample, GetTickCount64()});
    const X86Context before = ctx;
    g_asked[player] = {kernel::CallGuest(ctx, kPlayAt, {id, place, kLevel, kLevel, 0, 0, 0, 0}), id};
    ctx = before;
}

namespace {

// the FAMAS's reload, also while another PC gun silences the sounds it has (InPlaceOf)
uint32_t FamasClick(uint32_t id) {
    for (const auto& [borrowed, own] : kFamasClicks)
        if (id == borrowed) return g_waiting.push_back({kOthers, own, nullptr, GetTickCount64()}), own;
    return id;
}

// the FAMAS's shot in a match, in anyone's hands
uint32_t FamasShot() {
    Read();
    for (const FamasSample& own : g_famas)
        if (own.id == kFamasShot) g_waiting.push_back({kOthers, kFamasShot, &own.sample, GetTickCount64()});
    return kFamasShot;
}

// a sound of a mission's gun by our number, or of the FAMAS's that the level lacks: the number of one it has, which
// plays with our sample; otherwise the number as it is
uint32_t MissionSound(uint32_t id, uint32_t place) {
    uint32_t like = 0;
    const Sample* sample = nullptr;
    auto famas = [&](uint32_t which) {
        for (const FamasSample& own : g_famas)
            if (own.id == which) sample = &own.sample;
    };
    Read();
    uint32_t gun = id - game::kMissionShot;
    if (gun < game::kPcGuns && game::MissionGunLender(gun)) {
        like = MissionShotLike(gun);
        if (gun == game::kFamas) famas(kFamasShot);
        else if (g_good) sample = Pick(gun, game::GunSound::kShot);
    } else if (game::MissionGunLender(game::kFamas) && game::FamasAt(place)) {
        if (id == kAimsShot) like = kIds[2].shots[0], famas(kFamasShot);
        else return FamasClick(id);
    }
    if (!like) return id;
    if (sample) g_waiting.push_back({kOthers, like, sample, GetTickCount64()});
    return like;
}

}  // namespace

// a sound is asked for by number: a match's FAMAS has its own shot and reload
X86_EXTERN_FUNC(__imp__sub_000CB8C0);
X86_FUNC(sub_000CB8C0) {
    constexpr uint32_t kOfRound = 0x215F5;  // the call by who makes the rounds of carried guns; a stand's gun has its own
    constexpr uint32_t kOfComputer = 0x67BC4;  // a computer player's shot (0x677F0), whose rounds are made without one
    const uint32_t from = R32(ctx.esp);
    if (game::MissionGuns()) W32(ctx.esp + 4, MissionSound(R32(ctx.esp + 4), R32(ctx.esp + 8)));
    else if (uint32_t id = R32(ctx.esp + 4); id == kFamasShot && (from == kOfRound || from == kOfComputer) && game::PcGunInPlay(game::kFamas)) FamasShot();
    else if (game::FamasAt(R32(ctx.esp + 8))) W32(ctx.esp + 4, id == kAimsShot ? FamasShot() : FamasClick(id));
    __imp__sub_000CB8C0(ctx, base);
}

// a sound starts, cdecl (what to play: the sample's number first; bank, sound, layer)
X86_EXTERN_FUNC(__imp__sub_000C9E20);
X86_FUNC(sub_000C9E20) {
    uint32_t what = R32(ctx.esp + 4), bank = R32(ctx.esp + 8), sound = R32(ctx.esp + 12);
    if ((!game::PcGunsInPlay() && !game::MissionGuns()) || int32_t(R32(what)) < 0) return __imp__sub_000C9E20(ctx, base);
    Read();
    const Sample* sample = g_good || !g_famas.empty() ? InPlaceOf(R32(sound + kSoundId) & kIdMask) : nullptr;
    if (!sample) return __imp__sub_000C9E20(ctx, base);
    uint32_t row = R32(kBanks + bank * kRowSize) + R32(what) * kRowSize;
    uint32_t own[kRowSize / 4];
    for (uint32_t i = 0; i < std::size(own); i++) own[i] = R32(row + i * 4);
    W32(row, 0);  // plays once
    W32(row + kRowData, sample->data);
    W32(row + kRowData + 4, sample->size);
    W32(row + kRowData + 8, sample->rate);
    W32(row + kRowFormat, 1);
    __imp__sub_000C9E20(ctx, base);
    for (uint32_t i = 0; i < std::size(own); i++) W32(row + i * 4, own[i]);
}
