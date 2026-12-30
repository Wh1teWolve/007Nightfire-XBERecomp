#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <vector>

#include "common/save_keep.h"
#include "common/resources.h"
#include "core/log.h"
#include "game/mission_hands.h"
#include "game/explosive_rounds.h"
#include "game/knife.h"
#include "game/mp9_silencer.h"
#include "game/pc_guns.h"
#include "game/pc_lines.h"
#include "game/phone_gadget.h"
#include "game/wall_hook.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// The PC guns' own sounds. The game plays the console gun's sounds as ever, with their level, place and echo; only the
// samples are the PC's. The console's reload is a few clicks timed to its own animation: they are silent, and the PC's
// reload plays whole from its start, as the minigun's barrels do.
// A sound is taken for one of ours where it is asked for (0xCB8C0), by who asks: the first-person figure's events by the
// gun that player holds, others' shots by a number of ours in the record. Never by the console sound's number alone: the
// lender, or another gun of its figure, may be in play as itself (Gun Game has nearly all of them), and its shot has the
// same number. The game even picks the first-person shot by the weapon's number in hand (0x17EB7: the M9K's 0xFA is 0x1FB
// in record 0x14), so a gun lent another record than the one it was made for plays another.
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
constexpr uint32_t kSilencedShot = 0x1FB;    // the MP5K's
constexpr uint32_t kOfAnimation = 0x1810D;  // who asks for an animation's sound (0x17E75), the object it plays for in esi
constexpr uint32_t kLevel = 0x42C80000;  // 100.0f
constexpr uint32_t kAimsShot = 0x40D;     // in the player's hands, where the FAMAS is held as the AIMS-20
constexpr uint32_t kFamasShot = 0x422;    // of the one on a stand, whose place ours takes (tools/famas/make_hands.py)
constexpr uint32_t kHeldSg552Shot = 0x004;  // the SG 552's in first person, which plays a mission's FAMAS shot
// the AIMS-20's reload, which the FAMAS borrows, is a laser rifle's: the SG 552's goes with it, the magazine out, in and
// the bolt
constexpr uint32_t kFamasClicks[][2] = {{0x409, 0x058}, {0x408, 0x059}, {0x405, 0x05A}};

constexpr uint32_t kRaise = 0x282, kLower = 0x283;  // any gun's
constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kPlayers = 4;
constexpr size_t kGuns = 3;  // the FAMAS has the console's
static_assert(kGuns == game::kFamas);
constexpr uint32_t kSniperShot = 0x41F;  // the sniper rifle's, heard from 200 m where the others' end at 50
constexpr uint32_t kRetroShot = 0x430, kRetroReload = 0x058;  // RetroWars's play as these, in every match

// the console sounds the PC's stand in for
struct Ids {
    uint32_t shot;       // in others' hands in a match: the lender's own, which every match has loaded
    uint32_t reload[4];  // of the figure's reload, silent; the first lends itself to ours
} constexpr kIds[kGuns] = {
    {0x427, {0x206, 0x208, 0x207, 0x205}},
    {0x426, {0x054, 0x055, 0x056, 0x057}},
    {0x430, {0x058, 0x059, 0x05A, 0x053}},
};

// a gun's in a mission, by the weapon that lends it its figure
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
    bool steady = false;  // the same each time it is heard
    bool full = false;    // steady, and as loud as any
};
std::vector<Sample> g_samples[game::kAllGuns + game::kRetroLooks][size_t(game::GunSound::kCount)];  // none of the FAMAS
bool g_good = false;
struct FamasSample {
    uint32_t id;
    Sample sample;
};
std::vector<FamasSample> g_famas;  // its own shot (mission_hands.h)
Sample g_silenced{};  // the MP9's silenced shot in the missions, the MP5K's (mission_hands.h)
std::vector<FamasSample> g_silencer;  // it goes on and off (mission_hands.h)
std::vector<FamasSample> g_phone;  // its opening and closing, and the grapple's (mission_hands.h)
std::vector<FamasSample> g_parts;  // those of a level's further parts (mission_hands.h)
// the match knife's own, from sounds\knife beside the exe, which the build copies from
// third_party/knife_sounds (Pixabay's). Any missing leaves the game's own sound where it would play.
struct KnifeSamples {
    std::vector<Sample> draws;  // one at random as it is taken out
    Sample slash{}, stab{};     // a strike that hits someone: the poke of the RetroWars look's is a stab
    Sample swish{};             // one that hits no one, with the game's own swing
};
KnifeSamples g_knife;
Sample g_none{};  // silence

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
bool g_ours = false;  // a sound we ask for ourselves
save::Keep g_keep{g_samples, g_good, g_famas, g_silenced, g_silencer, g_phone, g_parts, g_knife, g_none, g_waiting, g_read};

uint32_t Keep(const uint8_t* from, uint32_t size) {
    uint32_t to = mem::AllocContiguous(size, 0, 0xFFFFFFFF, 4);
    if (to) std::memcpy(&G<uint8_t>(to), from, size);
    return to;
}

// "PCS1"; each gun's sounds by kind: a count and each: rate, size, ADPCM
bool ReadGuns(const wchar_t* file, std::span<std::vector<Sample>[size_t(game::GunSound::kCount)]> guns) {
    std::ifstream in(game::Resource("xray") / file, std::ios::binary);
    if (!in) return false;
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
    if (word() != 0x31534350) return false;
    for (auto& gun : guns)
        for (auto& kind : gun)
            for (uint32_t n = word(); ok && n; n--) {
                uint32_t rate = word(), size = word();
                if (!ok || !size || size > b.size() - p) return false;
                uint32_t data = Keep(b.data() + p, size);
                if (!data) return false;
                kind.push_back({data, size, rate});
                p += size;
            }
    LOGR("pc guns: %ls %s", file, ok ? "read" : "is cut short");
    return ok;
}

constexpr int kIndex[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
constexpr int kSteps[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107,
    118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876,
    963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
    5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086,
    29794, 32767};

// samples as the console's ADPCM: blocks of 65, the first whole, 4 bits for each of the others
// (tools/retrowars/retro_gun_sounds.py encode)
Sample Encode(std::vector<int> x, uint32_t rate) {
    if (x.empty() || !rate) return {};
    x.resize(x.size() + (64 - x.size() % 64) % 64 + 1, 0);
    std::vector<uint8_t> out;
    int index = 0;
    for (size_t start = 0; start + 1 < x.size(); start += 64) {
        int at = x[start];
        out.push_back(uint8_t(at & 0xFF)), out.push_back(uint8_t(at >> 8 & 0xFF)), out.push_back(uint8_t(index)), out.push_back(0);
        uint8_t low = 0;
        for (size_t k = 0; k < 64; k++) {
            const int v = x[start + 1 + k], step = kSteps[index];
            int away = std::abs(v - at), nibble = v < at ? 8 : 0, move = step >> 3;
            for (auto [bit, part] : {std::pair{4, step}, {2, step >> 1}, {1, step >> 2}})
                if (away >= part) nibble |= bit, away -= part, move += part;
            at = std::clamp(nibble & 8 ? at - move : at + move, -32768, 32767);
            index = std::clamp(index + kIndex[nibble & 7], 0, 88);
            if (k % 2 == 0) low = uint8_t(nibble);
            else out.push_back(uint8_t(low | nibble << 4));
        }
    }
    const uint32_t data = Keep(out.data(), uint32_t(out.size()));
    return data ? Sample{data, uint32_t(out.size()), rate} : Sample{};
}

// and back
std::vector<int> Decode(const Sample& s) {
    std::vector<int> x;
    for (uint32_t p = 0; p + 36 <= s.size; p += 36) {
        int at = G<int16_t>(s.data + p), index = std::clamp<int>(G<uint8_t>(s.data + p + 2), 0, 88);
        x.push_back(at);
        for (uint32_t k = 0; k < 64; k++) {
            const int nibble = G<uint8_t>(s.data + p + 4 + k / 2) >> (k % 2 * 4) & 15, step = kSteps[index];
            const int move = (step >> 3) + (nibble & 4 ? step : 0) + (nibble & 2 ? step >> 1 : 0) + (nibble & 1 ? step >> 2 : 0);
            at = std::clamp(nibble & 8 ? at - move : at + move, -32768, 32767);
            index = std::clamp(index + kIndex[nibble & 7], 0, 88);
            if (k < 63) x.push_back(at);  // the last is the next block's first
        }
    }
    return x;
}

// mono 16 bit RIFF WAVE
Sample ReadWav(const std::wstring& file) {
    std::ifstream in(file, std::ios::binary);
    std::vector<uint8_t> w((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (w.size() < 12 || std::memcmp(w.data(), "RIFF", 4) || std::memcmp(w.data() + 8, "WAVE", 4)) return {};
    uint32_t rate = 0, channels = 0, bits = 0;
    std::vector<int> x;
    for (size_t p = 12; p + 8 <= w.size();) {
        uint32_t size = 0;
        std::memcpy(&size, w.data() + p + 4, 4);
        const uint8_t* body = w.data() + p + 8;
        if (size > w.size() - p - 8) break;
        if (!std::memcmp(w.data() + p, "fmt ", 4) && size >= 16) {
            channels = body[2] | body[3] << 8;
            std::memcpy(&rate, body + 4, 4);
            bits = body[14] | body[15] << 8;
        } else if (!std::memcmp(w.data() + p, "data", 4) && channels == 1 && bits == 16) {
            for (uint32_t i = 0; i + 1 < size; i += 2) x.push_back(int16_t(body[i] | body[i + 1] << 8));
        }
        p += 8 + size + (size & 1);
    }
    return Encode(std::move(x), rate);
}

void ReadKnife() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    const std::wstring s = path, folder = s.substr(0, s.find_last_of(L"\\/") + 1) + L"sounds\\knife\\";
    for (const wchar_t* name : {L"draw-03.wav"})
        if (Sample draw = ReadWav(folder + name); draw.data) g_knife.draws.push_back(draw);
    g_knife.slash = ReadWav(folder + L"slash.wav");
    g_knife.stab = ReadWav(folder + L"stab-1.wav");
    g_knife.swish = ReadWav(folder + L"swish.wav");
    LOGR("knife sounds: %zu draws%s%s%s", g_knife.draws.size(), g_knife.slash.data ? ", slash" : "", g_knife.stab.data ? ", stab" : "",
         g_knife.swish.data ? ", swish" : "");
}

void Read() {
    if (g_read) return;
    g_read = true;
    ReadKnife();
    for (const game::FamasSound& sound : game::FamasSounds())
        if (uint32_t data = Keep(sound.data.data(), uint32_t(sound.data.size())))
            g_famas.push_back({sound.id, {data, uint32_t(sound.data.size()), sound.rate}});
    for (const game::FamasSound& sound : game::SilencerSounds()) {
        const uint32_t data = Keep(sound.data.data(), uint32_t(sound.data.size()));
        const Sample kept{data, uint32_t(sound.data.size()), sound.rate};
        if (data && sound.id == kSilencedShot) g_silenced = kept;
        else if (data) g_silencer.push_back({sound.id, kept});
    }
    for (const game::FamasSound& sound : game::PhoneSounds())
        if (uint32_t data = Keep(sound.data.data(), uint32_t(sound.data.size())))
            g_phone.push_back({sound.id, {data, uint32_t(sound.data.size()), sound.rate}});
    const bool pc = ReadGuns(L"pc_guns.snd", std::span(g_samples).first(kGuns));
    // the looks' come last; a file without them is an older one
    const bool retro = game::RetroGunsHere() && (ReadGuns(L"rw_guns.snd", std::span(g_samples).subspan(game::kPcGuns)) ||
                                                 !g_samples[game::kAllGuns - 1][size_t(game::GunSound::kShot)].empty());
    g_good = pc || retro;
}

const Sample* Pick(size_t gun, game::GunSound kind) {
    static uint32_t turn = 0;
    if (size_t look = size_t(game::GunSoundsOf(gun)); !g_samples[look][size_t(kind)].empty()) gun = look;
    const auto& of = g_samples[gun][size_t(kind)];
    return of.empty() ? nullptr : &of[turn++ % of.size()];
}

// the console's own shot that one of RetroWars's guns has, as others hear it, or 0: the MP5K's, the SPAS-12's, the
// Glock 17's for the Colt
uint32_t ConsoleShot(size_t gun) {
    constexpr size_t kMp5 = game::kPcGuns + 3, kWinchester = game::kPcGuns + 6, kColt = game::kPcGuns + 7;
    return gun == kMp5 ? 0x427 : gun == kWinchester ? 0x42F : gun == kColt ? 0x41A : 0;
}

const Sample* Silence() {
    const uint8_t quiet[36 * 4] = {};
    if (!g_none.data) g_none = {Keep(quiet, sizeof quiet), sizeof quiet, 32000};
    return g_none.data ? &g_none : nullptr;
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
        if (gun == game::kKnifeComingUp) {
            // ours play as it is taken out (KnifeTakenOut); without them the look's is the silenced MP9's (his pick):
            // RetroWars has none for drawing a knife
            constexpr size_t kSilencedMp9 = 1;
            if (!g_knife.draws.empty()) return Silence();
            return game::KnifeLooked() ? Pick(kSilencedMp9, kDraw) : nullptr;
        }
        return gun < 0 ? nullptr : Pick(size_t(gun), id == kRaise ? kDraw : kHolster);
    }
    return nullptr;  // the others are taken where they are asked for
}

// the request while it is still that sound's: one that ended may serve another
uint32_t Request(const Asked& asked) {
    for (uint32_t r = asked.request ? R32(kAsking) : 0; r; r = R32(r + 4))
        if (r == asked.request) return R32(r + kAskedId) == asked.id ? r : 0;
    return 0;
}

// the knife's strikes of late, each till its swing sounds: whether it hit someone, and the game's sounds of the hit
struct Strike {
    uint32_t shooter = 0;
    ULONGLONG at = 0;
    bool hit = false;
};
std::array<Strike, 8> g_strikes{};
constexpr ULONGLONG kStrikeSounds = 400;  // ms: the swing and the hit sound in the frame its round is made
constexpr uint32_t kSwing = 0x142;        // the fists', from their figure's animation
constexpr uint32_t kFlesh[] = {0x8B, 0x3B3, 0x3B5};  // a punch that lands, from where a round hits (0x37486)
constexpr uint32_t kOfHit = 0x37486;

Strike* StrikeBy(uint32_t shooter) {
    for (Strike& s : g_strikes)
        if (s.shooter == shooter && GetTickCount64() - s.at < kStrikeSounds) return &s;
    return nullptr;
}

// the knife's latest strike near where a punch lands
Strike* StrikeNear(uint32_t place) {
    constexpr float kNear = 4;  // m: the lunge brings the striker to the one it strikes
    Strike* latest = nullptr;
    for (Strike& s : g_strikes) {
        if (!s.shooter || GetTickCount64() - s.at >= kStrikeSounds || (latest && latest->at > s.at)) continue;
        float d = 0;
        for (uint32_t i = 0; i < 3; i++) d += (G<float>(s.shooter + 0x24 + i * 4) - G<float>(place + i * 4)) * (G<float>(s.shooter + 0x24 + i * 4) - G<float>(place + i * 4));
        if (d < kNear * kNear) latest = &s;
    }
    return latest;
}

// a sound of the knife's: the game's own swing, with ours on a miss; the punch's landing, as ours. True if done.
bool KnifeSound(X86Context& ctx, uint32_t from, uint32_t id, uint32_t place) {
    if (!game::KnifeInPlay()) return false;
    Read();
    if (from == kOfHit && std::ranges::find(kFlesh, id) != std::end(kFlesh)) {
        Strike* s = place ? StrikeNear(place) : nullptr;
        if (!s) return false;
        const Sample* own = s->hit ? Silence() : game::KnifePoking(s->shooter) && g_knife.stab.data ? &g_knife.stab : g_knife.slash.data ? &g_knife.slash : nullptr;
        s->hit = true;
        if (own) g_waiting.push_back({kOthers, id, own, GetTickCount64()});
        return true;
    }
    if (from != kOfAnimation || id != kSwing || !g_knife.swish.data) return false;
    Strike* s = StrikeBy(ctx.esi);
    if (!s || s->hit) return false;
    s->shooter = 0;
    // the swish asked for first, as the swing's number, and the swing then as itself: the two start together
    g_waiting.push_back({kOthers, kSwing, &g_knife.swish, GetTickCount64()});
    const X86Context before = ctx;
    g_ours = true;
    kernel::CallGuest(ctx, kPlayAt, {kSwing, place, kLevel, kLevel, 0, 0, 0, 0});
    g_ours = false;
    ctx = before;
    g_waiting.push_back({kOthers, kSwing, nullptr, GetTickCount64()});
    return true;
}

}  // namespace

void game::KnifeTakenOut(X86Context& ctx, uint32_t player) {
    Read();
    if (g_knife.draws.empty() || !player) return;
    static uint32_t turn = 0;
    turn += 1 + uint32_t(GetTickCount64() % 3);  // one or the other at random
    // played as the fists' swing, which every match has loaded
    g_waiting.push_back({kOthers, kSwing, &g_knife.draws[turn % g_knife.draws.size()], GetTickCount64()});
    const X86Context before = ctx;
    g_ours = true;
    kernel::CallGuest(ctx, kPlayAt, {kSwing, player + 0x24, kLevel, kLevel, 0, 0, 0, 0});
    g_ours = false;
    ctx = before;
}

void game::KnifeStrikeMade(uint32_t shooter) {
    if (!shooter) return;
    Strike* s = &g_strikes[0];
    for (Strike& k : g_strikes)
        if (k.shooter == shooter || k.at < s->at) s = &k;
    *s = {shooter, GetTickCount64(), false};
}

void game::StopGunSound(uint32_t player) {
    if (uint32_t request = Request(g_asked[player])) G<uint8_t>(request + kAskedState) = 2;
    g_asked[player] = {};
}

void game::MoveGunSound(uint32_t player, uint32_t place) {
    uint32_t request = Request(g_asked[player]);
    for (uint32_t i = 0; request && i < 12; i += 4) W32(request + kAskedPlace + i, R32(place + i));
}

void game::PlayOthersGunSound(X86Context& ctx, size_t gun, GunSound kind, uint32_t place) {
    Read();
    const Sample* sample = g_good ? Pick(gun, kind) : nullptr;
    if (!sample) return;
    const uint32_t id = gun >= kGuns ? kRetroReload : kIds[gun].reload[0];
    g_waiting.push_back({kOthers, id, sample, GetTickCount64()});
    const X86Context before = ctx;
    g_ours = true;
    kernel::CallGuest(ctx, kPlayAt, {id, place, kLevel, kLevel, 0, 0, 0, 0});
    g_ours = false;
    ctx = before;
}

void game::PlayTakenOut(X86Context& ctx, uint32_t place) {
    const X86Context before = ctx;
    g_ours = true;
    kernel::CallGuest(ctx, kPlayAt, {kRaise, place, kLevel, kLevel, 0, 0, 0, 0});
    g_ours = false;
    ctx = before;
}

void game::PlayShopSound(X86Context& ctx, ShopSound sound) {
    constexpr uint32_t kPlayEverywhere = 0xCB940;  // cdecl (sound, level, 0, 0)
    static Sample no;
    static save::Keep keep{no};
    if (sound == ShopSound::Refuses && !no.data) {  // two short low tones
        constexpr uint32_t kHz = 22050;
        constexpr float kEach = 0.075f, kApart = 0.105f, kCircle = 6.2831853f;
        std::vector<int> x(size_t((kApart + kEach) * kHz));
        for (size_t i = 0; i < x.size(); i++) {
            const float t = float(i) / kHz, at = t < kApart ? t : t - kApart, w = kCircle * 165 * at;
            const float fade = std::max(0.0f, (std::min)({at * 250, (kEach - at) * 120, 1.0f}));
            x[i] = int((std::sin(w) + 0.45f * std::sin(w * 2) + 0.3f * std::sin(w * 3)) * fade * 11000);
        }
        no = Encode(std::move(x), kHz);
        no.steady = true;
    }
    if (sound == ShopSound::Refuses) {
        if (!no.data) return;
        g_waiting.push_back({kOthers, kRaise, &no, GetTickCount64()});
    }
    const X86Context before = ctx;
    kernel::CallGuest(ctx, kPlayEverywhere, {sound == ShopSound::Returns ? kLower : kRaise, kLevel, 0, 0});
    ctx = before;
}

void game::PlayBombSound(X86Context& ctx, BombSound sound, uint32_t place) {
    static Sample made[3];
    static save::Keep keep{made};
    Sample& sample = made[size_t(sound)];
    if (!sample.data) {
        constexpr uint32_t kHz = 22050;
        const float seconds = sound == BombSound::Beep ? 0.11f : sound == BombSound::Key ? 0.05f : 0.09f;
        std::vector<int> x(size_t(seconds * kHz));
        uint32_t noise = 0x1234567;
        for (size_t i = 0; i < x.size(); i++) {
            const float t = float(i) / kHz, fade = (std::min)({t * 400, (seconds - t) * 90, 1.0f});
            float v = 0;
            if (sound == BombSound::Cut) {  // two blades meet
                noise = noise * 1664525 + 1013904223;
                v = (float(noise >> 16) / 32768 - 1) * std::exp(-t * 70) + 0.5f * std::sin(t * 6.2831853f * 3400) * std::exp(-t * 45);
            } else {  // a small piezo: its tone and the odd ones above it
                const float w = t * 6.2831853f * (sound == BombSound::Beep ? 1150.0f : 1500.0f);
                v = 0.75f * std::sin(w) + 0.2f * std::sin(w * 3);
            }
            x[i] = int(std::clamp(v * fade, -1.0f, 1.0f) * (sound == BombSound::Beep ? 13000 : 26000));
        }
        sample = Encode(std::move(x), kHz);
        sample.steady = true;
    }
    if (!sample.data) return;
    // played as the fists' swing, which every match has loaded
    g_waiting.push_back({kOthers, kSwing, &sample, GetTickCount64()});
    const X86Context before = ctx;
    g_ours = true;
    const uint32_t request = kernel::CallGuest(ctx, kPlayAt, {kSwing, place, kLevel, kLevel, 0, 0, 0, 0});
    g_ours = false;
    ctx = before;
    if (request && sound == BombSound::Beep) {  // from the bomb, and lost a room or two away from it
        constexpr uint32_t kFullWithin = 0x30, kHeardWithin = 0x34;
        G<float>(request + kFullWithin) = 1.5f, G<float>(request + kHeardWithin) = 22;
    }
}

void game::PlayPhoneNotice(X86Context& ctx) {
    constexpr uint32_t kTone = 0xFFFFE, kPlayEverywhere = 0xCB940;  // tools/famas/make_hands.py; cdecl (sound, level, 0, 0)
    static Sample notice;  // both in one: of two asked for at once with the same number the game plays the last alone
    static save::Keep keep{notice};
    Read();
    if (!notice.data) {
        // the radio's tone, which is all but lost under a level's music as it is; then a small motor that rattles, from
        // when the tone is heard: its first part is all but silent
        constexpr uint32_t kHz = 22050;
        constexpr float kLate = 0.2f, kLong = 0.17f, kTurns = 205, kRattle = 29, kBuzz = 0.5f, kCircle = 6.2831853f;
        constexpr float kLouder = 6, kFull = 32767;
        const auto tone = std::ranges::find(g_phone, kTone, &FamasSample::id);
        std::vector<int> x;
        if (tone != g_phone.end() && tone->sample.rate == kHz) x = Decode(tone->sample);
        x.resize(std::max(x.size(), size_t((kLate + kLong) * kHz)));
        uint32_t noise = 0x1234567;
        for (size_t i = 0; i < x.size(); i++) {
            float v = std::tanh(float(x[i]) * kLouder / kFull);
            const float t = float(i) / kHz - kLate;
            if (t >= 0 && t < kLong) {
                const float fade = std::max(0.0f, (std::min)({t * 50, (kLong - t) * 25, 1.0f}));
                const float w = kCircle * kTurns * (t - 0.012f * (1 - std::exp(-t * 25)));  // it spins up
                const float knock = 0.75f - 0.25f * std::cos(kCircle * kRattle * t);
                noise = noise * 1664525 + 1013904223;
                const float dry = (float(noise >> 16) / 32768 - 1) * std::pow(std::max(0.0f, std::sin(w)), 4.0f);
                const float hum = std::sin(w) + 0.6f * std::sin(w * 2 + 0.6f) + 0.45f * std::sin(w * 3) + 0.3f * std::sin(w * 5 + 1);
                v += (std::tanh(1.3f * hum) + 0.15f * dry) * knock * fade * kBuzz;
            }
            x[i] = int(std::clamp(v, -1.0f, 1.0f) * kFull);
        }
        notice = Encode(std::move(x), kHz);
        notice.steady = notice.full = true;
    }
    if (!notice.data) return;
    const X86Context before = ctx;
    g_waiting.push_back({kOthers, kRaise, &notice, GetTickCount64()});  // which every mission has loaded
    constexpr uint32_t kOwnLoudness = 0x38;  // the lender's, 1 for the loudest
    if (const uint32_t request = kernel::CallGuest(ctx, kPlayEverywhere, {kRaise, kLevel, 0, 0})) G<float>(request + kOwnLoudness) = 1;
    ctx = before;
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
    uint32_t id = MissionGuns() ? MissionIds(gun).reload[0] : gun >= kGuns ? kRetroReload : kIds[gun].reload[0];
    std::erase_if(g_waiting, [&](const Waiting& w) { return w.player == player; });  // one the game never started
    g_waiting.push_back({player, id, sample, GetTickCount64()});
    const X86Context before = ctx;
    g_ours = true;
    g_asked[player] = {kernel::CallGuest(ctx, kPlayAt, {id, place, kLevel, kLevel, 0, 0, 0, 0}), id};
    g_ours = false;
    ctx = before;
}

namespace {

// the FAMAS's reload, also while another PC gun silences the sounds it has (InPlaceOf)
uint32_t FamasClick(uint32_t id) {
    // RetroWars's plays whole from the start
    const Sample* silence = Pick(game::kFamas, game::GunSound::kReload) ? Silence() : nullptr;
    for (const auto& [borrowed, own] : kFamasClicks)
        if (id == borrowed) return g_waiting.push_back({kOthers, own, silence, GetTickCount64()}), own;
    return id;
}

// the FAMAS's shot in a match, in anyone's hands
uint32_t FamasShot() {
    Read();
    if (const Sample* look = Pick(game::kFamas, game::GunSound::kShot))
        return g_waiting.push_back({kOthers, kFamasShot, look, GetTickCount64()}), kFamasShot;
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
        if ((sample = Pick(game::kFamas, game::GunSound::kShot))) return;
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
        if (id == kAimsShot) like = kHeldSg552Shot, famas(kFamasShot);
        else return FamasClick(id);
    }
    if (!like) return id;
    if (sample) g_waiting.push_back({kOthers, like, sample, GetTickCount64()});
    return like;
}

// a sound of a first-person figure's animation, asked for by the player's object: while that player holds one of ours, the
// lender's shot is ours, but for those of ConsoleShot, and its reload silent. True if taken.
// The MP5's figure is the SG 552's, whose shot is 0x004, or 0x604 by the weapon's number in hand (0x17FC6): it gets the
// MP5K's, the one without its silencer. The Colt's is the .357's, whose shot is 0x1E1, or 0x602: it gets the Glock 17's.
bool HandSound(uint32_t object, uint32_t& id) {
    const game::HeldGun held = game::PcGunHeldBy(object);
    if (held.gun < 0 || held.gun == int(game::kFamas) || id == kRaise || id == kLower) return false;
    const size_t gun = size_t(held.gun);
    const bool retro = game::IsRetroGun(held.gun);
    const Ids& ids = game::MissionGuns() ? MissionIds(gun) : kIds[retro ? 0 : gun];
    const Sample* sample = nullptr;
    // the lender's bolt or pump after a shot is no second one: a rifle worked by hand keeps the sound, any other has it in
    // its shot
    static uint32_t shooter = 0;
    static ULONGLONG shot = 0;
    const ULONGLONG now = GetTickCount64();
    const bool after = retro && held.state == game::kHandFiring && shooter == object && now - shot < held.pause * 1000 * 4 / (60 * 5);
    constexpr uint32_t kByHand = 50;  // the pause of one, at the least
    if (after && held.pause >= kByHand) return false;
    if (after) {
        sample = Silence();
    } else if (held.state == game::kHandFiring) {
        shooter = object, shot = now;
        if (ConsoleShot(gun)) {  // the lender's animation has it, or one to change for it
            constexpr uint32_t kSg552Shots[] = {0x004, 0x604}, kMp5kShot = 0x0FA;
            constexpr uint32_t kEagleShots[] = {0x1E1, 0x602}, kGlockShot = 0x1F7;
            if (std::ranges::find(kSg552Shots, id) != std::end(kSg552Shots)) id = kMp5kShot;
            if (std::ranges::find(kEagleShots, id) != std::end(kEagleShots)) id = kGlockShot;
            return false;
        }
        Read();
        sample = g_good ? Pick(gun, game::GunSound::kShot) : nullptr;
    } else if (retro ? held.state == game::kHandLoading && !g_samples[gun][size_t(game::GunSound::kReload)].empty() : std::find(std::begin(ids.reload), std::end(ids.reload), id) != std::end(ids.reload)) {
        constexpr size_t kWinchester = game::kPcGuns + 6;  // each shell has a click, where RetroWars's hand puts it in
        sample = gun == kWinchester ? Pick(gun, game::GunSound::kReload) : Silence();
    }
    if (!sample) return false;
    g_waiting.push_back({kOthers, id, sample, GetTickCount64()});
    return true;
}

// a shot of ours in others' hands in a match: by our number in the record, played as the lender's
uint32_t MatchSound(uint32_t id) {
    const uint32_t gun = id - game::kMissionShot;
    if (gun >= game::kAllGuns || !game::PcGunInPlay(gun)) return id;
    if (gun == game::kFamas) return FamasShot();
    if (const uint32_t own = ConsoleShot(gun)) return own;
    constexpr size_t kDragunov = game::kPcGuns + 12, kAw50f = game::kPcGuns + 13;
    const uint32_t like = gun == kDragunov || gun == kAw50f ? kSniperShot : game::IsRetroGun(int(gun)) ? kRetroShot : kIds[gun].shot;
    Read();
    if (const Sample* sample = g_good ? Pick(gun, game::GunSound::kShot) : nullptr)
        g_waiting.push_back({kOthers, like, sample, GetTickCount64()});
    return like;
}

}  // namespace

namespace {

// Sounds of a first-person figure's animations that go on by themselves, as the Samurai's hum: the animation that puts the
// gun down stops them, which who dies with it in hand never plays.
struct Humming {
    uint32_t object;
    Asked asked;
};
std::vector<Humming> g_humming;

bool GoesOn(uint32_t id) {
    constexpr uint32_t kSounds = 0x182B80, kSoundSize = 24, kGoesOn = 0x14, kSoundCount = 0x60D;
    return id < kSoundCount && G<uint8_t>(kSounds + id * kSoundSize + kGoesOn);
}

bool LivingPlayer(uint32_t object) {
    constexpr uint32_t kPlayerObjects = 0x1F6654, kType = 0xDB, kPerson = 3;
    for (uint32_t i = 0; i < kPlayers; i++)
        if (object && R32(kPlayerObjects + i * 4) == object) return G<uint8_t>(object + kType) == kPerson;
    return false;
}

void AskFor(X86Context& ctx, uint8_t* base);

}  // namespace

void game::HandSoundsFrame() {
    std::erase_if(g_humming, [](const Humming& h) {
        const uint32_t request = Request(h.asked);
        if (request && LivingPlayer(h.object)) return false;
        if (request) G<uint8_t>(request + kAskedState) = 2;
        return true;
    });
}

// a sound is asked for by number: a match's FAMAS has its own shot and reload
X86_EXTERN_FUNC(__imp__sub_000CB8C0);
X86_FUNC(sub_000CB8C0) {
    if (R32(ctx.esp) == kOfAnimation) {
        const uint32_t asked = R32(ctx.esp + 4), given = game::Mp9Sound(ctx.esi, asked);
        W32(ctx.esp + 4, given);
        if (given != asked && !R32(kMultiplayer)) {
            // the pistol's, which every mission has, holds the place of the MP5K's
            Read();
            if (g_silenced.data) g_waiting.push_back({kOthers, given, &g_silenced, GetTickCount64()});
            return __imp__sub_000CB8C0(ctx, base);
        }
    }
    const uint32_t object = R32(ctx.esp) == kOfAnimation ? ctx.esi : 0, id = R32(ctx.esp + 4) & kIdMask;
    AskFor(ctx, base);
    if (object && ctx.eax && GoesOn(id) && LivingPlayer(object)) g_humming.push_back({object, {ctx.eax, R32(ctx.eax + kAskedId)}});
}

namespace {

// The phone's figure is the grapple's too, and its animations open and close a phone: not with our gun in the hand. The
// phone itself has the sounds of its own file, as any gun's raise, for some levels (The Exchange's third part) lack them.
bool PhoneSound(uint32_t object, uint32_t& id) {
    constexpr uint32_t kOpens = 0x5CA, kCloses = 0x5CB, kNoSound = 0xFFFF;
    if ((id != kOpens && id != kCloses) || !LivingPlayer(object)) return false;
    if (game::GrappleGunShown(object)) return id = kNoSound, true;
    if (!game::PhoneInHand(object)) return false;
    Read();
    for (const FamasSample& own : g_phone) {
        if (own.id != id) continue;
        id = kRaise;
        g_waiting.push_back({kOthers, kRaise, &own.sample, GetTickCount64()});
        return true;
    }
    return false;
}

// the MP9's silencer goes on or off with the MP5K's animation, whose sounds the missions without that gun lack
bool SilencerSound(uint32_t object, uint32_t& id) {
    if (R32(kMultiplayer) || !LivingPlayer(object)) return false;
    Read();
    const auto own = std::ranges::find(g_silencer, id, &FamasSample::id);
    if (own == g_silencer.end()) return false;
    id = kRaise;
    g_waiting.push_back({kOthers, kRaise, &own->sample, GetTickCount64()});
    return true;
}

// the grapple's shot and its hook where it hits, which The Exchange lacks as its grapple point is ours (wall_hook.h)
bool GrappleSound(uint32_t& id) {
    constexpr uint32_t kShot = 0x1F5, kHits = 0x28D, kLevelNow = 0x1F6588;
    if ((id != kShot && id != kHits) || R32(kLevelNow) != game::kWallHookLevel || R32(kMultiplayer)) return false;
    Read();
    const auto own = std::ranges::find(g_phone, id, &FamasSample::id);
    if (own == g_phone.end()) return false;
    id = kRaise;
    g_waiting.push_back({kOthers, kRaise, &own->sample, GetTickCount64()});
    return true;
}

// what the animations of a level's further parts ask for, which that level lacks as it lacked them: played as the phone's
bool PartSound(uint32_t object, uint32_t& id) {
    const std::span<const game::FamasSound> sounds = game::LevelPartSounds();
    if (std::ranges::find(sounds, id, &game::FamasSound::id) == sounds.end() || !LivingPlayer(object)) return false;
    if (g_parts.empty())
        for (const game::FamasSound& sound : sounds)
            if (const uint32_t data = Keep(sound.data.data(), uint32_t(sound.data.size())))
                g_parts.push_back({sound.id, {data, uint32_t(sound.data.size()), sound.rate}});
    const auto kept = std::ranges::find(g_parts, id, &FamasSample::id);
    if (kept == g_parts.end()) return false;
    id = kRaise;
    g_waiting.push_back({kOthers, kRaise, &kept->sample, GetTickCount64()});
    return true;
}

void AskFor(X86Context& ctx, uint8_t* base) {
    constexpr uint32_t kBounce = 0x51C, kOfBounce = 0x21F87;  // a grenade's, by who asks
    constexpr size_t kExplosive = game::kPcGuns + 13, kGrenade = game::kAllGuns + 4;  // the AW50F, the K400
    const Sample* pop = g_read ? Pick(kExplosive, game::GunSound::kSpinUp) : nullptr;
    if (game::QuietPop(R32(ctx.esp), ctx.esp + 4, pop != nullptr) && pop) {
        g_waiting.push_back({kOthers, R32(ctx.esp + 4), pop, GetTickCount64()});
        return __imp__sub_000CB8C0(ctx, base);
    }
    if (R32(ctx.esp + 4) == kBounce && R32(ctx.esp) == kOfBounce && game::RetroGrenades()) {
        Read();
        // it rolls out in a dozen small ones, each a whole sound
        static ULONGLONG last = 0;
        constexpr ULONGLONG kApart = 140;
        const ULONGLONG now = GetTickCount64();
        const bool soon = now - last < kApart;
        if (!soon) last = now;
        if (const Sample* bounce = soon ? Silence() : Pick(kGrenade, game::GunSound::kShot)) g_waiting.push_back({kOthers, kBounce, bounce, GetTickCount64()});
        return __imp__sub_000CB8C0(ctx, base);
    }
    const uint32_t from = R32(ctx.esp);
    if (from == kOfAnimation && (PhoneSound(ctx.esi, G<uint32_t>(ctx.esp + 4)) || PartSound(ctx.esi, G<uint32_t>(ctx.esp + 4)) ||
                                  SilencerSound(ctx.esi, G<uint32_t>(ctx.esp + 4)))) return __imp__sub_000CB8C0(ctx, base);
    if (!g_ours && GrappleSound(G<uint32_t>(ctx.esp + 4))) return __imp__sub_000CB8C0(ctx, base);
    if (!g_ours && KnifeSound(ctx, from, R32(ctx.esp + 4), R32(ctx.esp + 8))) return __imp__sub_000CB8C0(ctx, base);
    if (g_ours || (!game::PcGunsInPlay() && !game::MissionGuns())) return __imp__sub_000CB8C0(ctx, base);
    uint32_t id = R32(ctx.esp + 4);
    const uint32_t place = R32(ctx.esp + 8);
    const size_t waiting = g_waiting.size();
    const bool taken = from == kOfAnimation && HandSound(ctx.esi, id);
    uint32_t now = id;
    if (taken) {
    } else if (game::MissionGuns()) now = MissionSound(id, place);
    else if (game::FamasAt(place)) now = id == kAimsShot ? FamasShot() : FamasClick(id);
    else now = MatchSound(id);
    // the console's own sound, of a number one of ours waits to play as: it keeps its place, for the sounds start in turn
    if (g_waiting.size() == waiting && std::ranges::any_of(g_waiting, [&](const Waiting& w) { return w.id == now; }))
        g_waiting.push_back({kOthers, now, nullptr, GetTickCount64()});
    W32(ctx.esp + 4, now);
    __imp__sub_000CB8C0(ctx, base);
}

}  // namespace

// One of the game's sounds that every match has loaded is a whoosh, then metal slammed shut and ringing on: only that part.
namespace {
constexpr uint32_t kSlam = 0x14C;
ULONGLONG g_clang = 0;  // when it was asked for, 0 once it plays
}  // namespace

void game::PlayClang(X86Context& ctx, uint32_t place) {
    g_clang = GetTickCount64();
    g_ours = true;
    kernel::CallGuest(ctx, kPlayAt, {kSlam, place, kLevel, kLevel, 0, 0, 0, 0});
    g_ours = false;
}

// a sound starts, cdecl (what to play: the sample's number first; bank, sound, layer)
X86_EXTERN_FUNC(__imp__sub_000C9E20);
X86_FUNC(sub_000C9E20) {
    uint32_t what = R32(ctx.esp + 4), bank = R32(ctx.esp + 8), sound = R32(ctx.esp + 12);
    if (g_clang && int32_t(R32(what)) >= 0 && (R32(sound + kSoundId) & kIdMask) == kSlam) {
        constexpr uint32_t kBlock = 36, kFrom = 180 * kBlock, kFor = 480 * kBlock;  // 0.52 and 1.4 s of its 2.4
        const uint32_t row = R32(kBanks + bank * kRowSize) + R32(what) * kRowSize, data = R32(row + kRowData), size = R32(row + kRowData + 4);
        const bool late = GetTickCount64() - g_clang > 300;
        g_clang = 0;
        if (late || R32(row + kRowFormat) != 1 || size < kFrom + kFor) return __imp__sub_000C9E20(ctx, base);
        W32(row + kRowData, data + kFrom), W32(row + kRowData + 4, kFor);
        __imp__sub_000C9E20(ctx, base);
        W32(row + kRowData, data), W32(row + kRowData + 4, size);
        return;
    }
    const game::SpokenSample spoken = game::SpokenAsSample(R32(sound + kSoundId) & kIdMask);
    if ((!spoken.data && g_waiting.empty() && !game::PcGunsInPlay() && !game::MissionGuns() && !game::RetroGrenades() && !game::KnifeInPlay()) || int32_t(R32(what)) < 0) return __imp__sub_000C9E20(ctx, base);
    Read();
    const Sample line{spoken.data, spoken.size, spoken.rate};
    const Sample* sample = line.data ? &line : g_good || !g_famas.empty() || !g_waiting.empty() || game::KnifeInPlay() ? InPlaceOf(R32(sound + kSoundId) & kIdMask) : nullptr;
    if (!sample) return __imp__sub_000C9E20(ctx, base);
    uint32_t row = R32(kBanks + bank * kRowSize) + R32(what) * kRowSize;
    uint32_t own[kRowSize / 4];
    for (uint32_t i = 0; i < std::size(own); i++) own[i] = R32(row + i * 4);
    W32(row, 0);  // plays once
    W32(row + kRowData, sample->data);
    W32(row + kRowData + 4, sample->size);
    W32(row + kRowData + 8, sample->rate);
    W32(row + kRowFormat, 1);
    // the lender's pitch, loudness and side differ from one time to the next; the bomb's are the same each time
    constexpr uint32_t kLook[] = {0x04, 0x08, 0x0C, 0x10, 0x14, 0x18}, kDiffers[] = {0x08, 0x10, 0x18};
    uint32_t looks[std::size(kLook)];
    static uint32_t steady[std::size(kLook)];
    static bool known = false;
    for (size_t i = 0; i < std::size(kLook); i++) looks[i] = R32(what + kLook[i]);
    if (sample->steady) {
        if (!std::exchange(known, true)) std::copy_n(looks, std::size(kLook), steady);
        for (size_t i = 0; i < std::size(kLook); i++) W32(what + kLook[i], steady[i]);
        for (uint32_t at : kDiffers) W32(what + at, 0);
        constexpr uint32_t kLoudness = 0x0C, kLoudest = 100;
        if (sample->full) W32(what + kLoudness, kLoudest);
    }
    __imp__sub_000C9E20(ctx, base);
    for (size_t i = 0; i < std::size(kLook); i++) W32(what + kLook[i], looks[i]);
    for (uint32_t i = 0; i < std::size(own); i++) W32(row + i * 4, own[i]);
}
