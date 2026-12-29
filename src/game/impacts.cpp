// Shot impacts. A shot's contact (0x21A00) goes to the hit effects (0x70430: contact, shot, flags, scale), which for
// a bullet (flags bit 1) makes the surface's puffs (0x6FFB0) from the material table (0x15D798, a 0x88 byte entry a
// material, its kind the contact's +0x44 low six bits). An entry's +0x20 holds three particles of 0x1C bytes, made by
// 0xCD140 as its argument order has them: the dust that drifts off the wall (kind 9, made along the surface's normal,
// on walls only), the smoke that hangs (kind 10) and the flash (kind 5). Most materials have only the flash, and a
// character is hit as NONE, which has nothing.
//
// Water: the console's (WATER, 13, and 14, the same) makes a small ring and a spray of drops (its +0x74 effect) and its
// sound. Deep water on the converted PC maps is the game's own, a room's water level (+0x80), which shots pass through
// to the floor: where a bullet crosses it the water's own effects are made, and the floor under it is hit with no puff
// or sound. Over the game's own, a splash of ours (common/explosion_fx.cpp): drops, mist and rings spreading over the
// water. An explosion on water or a little under it (SplashBlast) makes them larger. All
// are made in a multiplayer match too, as IMPACT EFFECTS off leaves the rest out.
//
// IMPACT EFFECTS gives every solid material dust and smoke in its colour and sizes them, and the flash less, by IMPACT
// SIZE; with IMPROVED EXPLOSIONS snow sprays flakes in place of its puff.
// BLOOD makes a bullet's contact with a character (object type 2) as the unused LAST entry (22), which has nothing,
// for the call, and sprays blood (blood.cpp) in its place. HIT SOUND plays, on the host when player 1's
// shot hits a character, hitmarker.wav: the build's own, or one the player put beside the exe or in resources.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#include <objbase.h>
#include <xaudio2.h>
#pragma comment(lib, "xaudio2.lib")
#pragma comment(lib, "ole32.lib")

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <future>
#include <iterator>
#include <optional>
#include <vector>

#include "common/explosion_fx.h"
#include "common/guest_call.h"
#include "game/exploding_arrows.h"
#include "game/mission_tally.h"
#include "game/blood.h"
#include "game/bones.h"
#include "game/character_hit.h"
#include "game/control_room.h"
#include "game/explosions.h"
#include "game/feats.h"
#include "game/impacts.h"
#include "game/knife.h"
#include "game/knife_slash.h"
#include "game/match_stats.h"
#include "game/pc_guns.h"
#include "game/pc_maps.h"
#include "game/screen_breaks.h"
#include "game/stains.h"
#include "game/sub_pen.h"
#include "common/options.h"
#include "common/resources.h"
#include "core/log.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

// the material table
constexpr uint32_t kMaterials = 0x15D798;
constexpr uint32_t kMaterialSize = 0x88;
constexpr uint32_t kMaterialCount = 23;  // NONE up to LAST
constexpr uint32_t kTableSize = kMaterialSize * kMaterialCount;
constexpr uint32_t kParticles = 0x20;
constexpr uint32_t kParticleSize = 0x1C;
// a particle
constexpr uint32_t kSprite = 0x00;
constexpr uint32_t kKind = 0x04;
constexpr uint32_t kColour = 0x08;  // RGBA, 0x7F full
constexpr uint32_t kEndColour = 0x0C;
constexpr uint32_t kStartSize = 0x10;
constexpr uint32_t kEndSize = 0x14;
constexpr uint32_t kLife = 0x18;         // u16 frames
constexpr uint32_t kAlongNormal = 0x1A;  // byte: made along the normal, on walls only
constexpr uint32_t kAtPoint = 0x1B;      // byte: at the contact itself, not off the surface
constexpr uint32_t kDust = 0;
constexpr uint32_t kSmoke = 1;
constexpr uint32_t kFlash = 2;
constexpr float kBigger = 1.75f;  // IMPACT SIZE's 100% over the stock size

constexpr uint32_t kSmokeSprite = 0x2000039;
constexpr uint32_t kDustKind = 9;
constexpr uint32_t kSmokeKind = 10;

// the contact
constexpr uint32_t kContactMaterial = 0x44;  // byte, low six bits
constexpr uint8_t kMaterialBits = 0x3F;
constexpr uint32_t kContactRoom = 0x48;    // the room hit, 0 if a thing was
constexpr uint32_t kContactObject = 0x4C;  // what was hit
constexpr uint32_t kObjectType = 0xDB;     // byte
constexpr uint8_t kCharacter = 2;
constexpr uint32_t kObjectData = 0xBC;
constexpr uint32_t kObjectFlags = 0xCC;
constexpr uint32_t kDeadFlag = 0x20;  // a character's death sets it
constexpr uint32_t kShotRecord = 0x38;  // in the shot's data: its weapon record
constexpr uint32_t kRecordBase = 0x02;
constexpr uint8_t kFirstGadget = 0x4A;
constexpr uint32_t kShooter = 0x24;  // in the shot's data
constexpr uint32_t kBullet = 1;      // the flags' puff bit
constexpr uint32_t kDebrisAndSound = 0x20;  // the material's debris and its +0x84 sound; LAST has neither
constexpr uint32_t kFootstep = 2, kFootprint = 4 | 8;  // the left's or the right's print
constexpr uint32_t kMaterialSound = 0x40;   // its +0x14 sound, 0xFFFF for LAST as for NONE
constexpr uint32_t kPlayer1 = 0x1F6654;
constexpr uint32_t kMultiplayer = 0x260018;  // not 0 in a match
constexpr uint8_t kSnow = 12;
constexpr uint32_t kBits = 0x74;  // the model, speed and number of the bits that fly off, and the effect (0xC) at the end
constexpr uint8_t kStone = 10;
// EARTH's effect throws lumps of dark gravel and SAND's and GRAVEL's bright spots, which is made for the game's own dark
// soil: a converted map has these for pale sand, yards and walls, where they looked like black clumps
constexpr uint8_t kLoose[] = {8, 9, 11};
constexpr uint8_t kBlood = 22;  // LAST, which no surface uses

constexpr uint8_t kWater = 13, kWaterToo = 14;
constexpr uint32_t kRoomWater = 0x80;  // float, -500 for none
constexpr float kNoWater = -499;
constexpr uint32_t kHitEffects = 0x70430;
constexpr uint32_t kContactSize = 0x80;
constexpr uint32_t kObjectPosition = 0x24;

struct Particle {
    uint32_t sprite;
    uint32_t kind;
    uint32_t colour;
    uint32_t end_colour;
    float start_size;
    float end_size;
    uint16_t life;
    uint8_t along_normal;
    uint8_t at_point;
};

// STONE's dust and smoke, which the added ones copy in their material's colour; the smoke spreads on floors too
constexpr float kDustStart = 0.005f;
constexpr float kDustEnd = 0.02f;
constexpr uint16_t kDustLife = 32;
constexpr float kSmokeStart = 0.025f;
constexpr float kSmokeEnd = 0.15f;
constexpr uint16_t kSmokeLife = 42;

struct Dust {
    uint8_t material;
    uint32_t colour;  // the dust's; the smoke is darker
};
constexpr Dust kAddedDust[] = {
    {2, 0x7A7A707F},   // PAPER
    {3, 0x6A55407F},   // WOODTHIN
    {4, 0x6A55407F},   // WOODTHICK
    {5, 0x6060607F},   // METALTHIN
    {6, 0x6060607F},   // METALTHICK
    {7, 0x5A5A387F},   // GRASS
    {8, 0x5C4A367F},   // EARTH
    {9, 0x8A7A587F},   // SAND
    {11, 0x6A64587F},  // GRAVEL
    {15, 0x7A7F7F7F},  // ICE
    {16, 0x7A7A7A7F},  // GLASS
    {19, 0x4A5A307F},  // FOLLAGE
    {21, 0x7F7F7F7F},  // GENERIC
};

// SNOW's own hit is a few specks of a puff, gone in a quarter of a second, and its bits (model 0x2000220, left off by
// their +0x82) are glowing lumps. With IMPROVED EXPLOSIONS drawn, a shot into snow sprays flakes of ours (fx::Spray)
// in place of the puff, which a floor cut off along its edge.
constexpr uint8_t kSnowMaterial = 12;

constexpr uint32_t kContactNormal = 0x10;  // towards the shooter
constexpr uint32_t kContactPosition = 0x38;
constexpr uint32_t kObjectRoom = 0x20;

uint32_t Darker(uint32_t rgba) {
    uint32_t out = rgba & 0xFF;
    for (int shift = 8; shift < 32; shift += 8) out |= ((rgba >> shift & 0xFF) * 5 / 8) << shift;
    return out;
}

uint32_t ParticleAt(uint32_t material, uint32_t slot) {
    return kMaterials + material * kMaterialSize + kParticles + slot * kParticleSize;
}

void Write(uint32_t at, const Particle& p) {
    kernel::W32(at + kSprite, p.sprite);
    kernel::W32(at + kKind, p.kind);
    kernel::W32(at + kColour, p.colour);
    kernel::W32(at + kEndColour, p.end_colour);
    G<float>(at + kStartSize) = p.start_size;
    G<float>(at + kEndSize) = p.end_size;
    G<uint16_t>(at + kLife) = p.life;
    G<uint8_t>(at + kAlongNormal) = p.along_normal;
    G<uint8_t>(at + kAtPoint) = p.at_point;
}

// the table as the game has it, and what it was last made for
struct Table {
    bool latched = false;
    std::array<uint8_t, kTableSize> stock{};
    bool effects = false;
    uint32_t size = 0;
    bool converted = false;  // for a converted map
    bool spray = false;      // snow's own spray in place of its puff
};
Table g_table;

void Scale(uint32_t at, float scale) {
    G<float>(at + kStartSize) *= scale;
    G<float>(at + kEndSize) *= scale;
}

// the table for the settings, from the stock one
void ApplyTable() {
    const game::Options& o = game::Opt();
    bool effects = o.impact_effects;
    uint32_t size = std::clamp<uint32_t>(o.impact_size, game::kMinImpactSize, game::kMaxImpactSize);
    bool converted = game::PcMapNumber() != 0;
    bool spray = effects && o.explosions;
    if (!g_table.latched) {
        std::memcpy(g_table.stock.data(), kernel::HostPtr(kMaterials), kTableSize);
        g_table.latched = true;
    } else if (g_table.effects == effects && g_table.size == size && g_table.converted == converted &&
               g_table.spray == spray) {
        return;
    }
    g_table.effects = effects;
    g_table.size = size;
    g_table.converted = converted;
    g_table.spray = spray;
    std::memcpy(kernel::HostPtr(kMaterials), g_table.stock.data(), kTableSize);
    if (converted) {
        for (uint8_t m : kLoose) {
            std::memcpy(kernel::HostPtr(kMaterials + m * kMaterialSize + kBits),
                        g_table.stock.data() + kStone * kMaterialSize + kBits, kMaterialSize - kBits);
        }
    }
    if (!effects) return;
    if (spray) Write(ParticleAt(kSnowMaterial, kSmoke), {});
    for (const Dust& d : kAddedDust) {
        if (!R32(ParticleAt(d.material, kDust))) {
            Write(ParticleAt(d.material, kDust),
                  {kSmokeSprite, kDustKind, d.colour, 0, kDustStart, kDustEnd, kDustLife, 1, 0});
        }
        if (!R32(ParticleAt(d.material, kSmoke))) {
            Write(ParticleAt(d.material, kSmoke),
                  {kSmokeSprite, kSmokeKind, Darker(d.colour), 0, kSmokeStart, kSmokeEnd, kSmokeLife, 0, 0});
        }
    }
    constexpr float kFlashGrowth = 0.6f;  // the flash grows with the rest, less
    float scale = float(size) / 100.0f * kBigger;
    for (uint32_t m = 0; m < kMaterialCount; m++) {
        for (uint32_t slot : {kDust, kSmoke}) {
            uint32_t at = ParticleAt(m, slot);
            if (R32(at + kSprite)) Scale(at, scale);
        }
        uint32_t flash = ParticleAt(m, kFlash);
        if (R32(flash + kSprite)) Scale(flash, 1.0f + (scale - 1.0f) * kFlashGrowth);
    }
}

// Hit sound: hitmarker.wav beside the exe, the build's own (third_party/hitmarker) or one the player put there in its
// place; without one there is no sound.

std::vector<uint8_t> LoadHitSound() {
    std::ifstream in(game::Resource("hitmarker.wav"), std::ios::binary);
    if (in) {
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (bytes.size() > 44) {
            LOGR("impacts: hit sound from hitmarker.wav");
            return bytes;
        }
    }
    return {};
}

constexpr float kHitVolume = 2.5f;  // over the game's gunfire

// The sound plays through an XAudio2 of its own, in the game's audio session: PlaySound goes by Windows' system
// sounds, which can be muted on their own.
struct HitVoice {
    IXAudio2* audio = nullptr;
    std::array<IXAudio2SourceVoice*, 4> voices{};  // a few, so quick hits overlap
    size_t next = 0;
    std::vector<uint8_t> wav;
    WAVEFORMATEX format{};
    const uint8_t* samples = nullptr;
    uint32_t bytes = 0;
};

// the fmt and data chunks of a RIFF WAVE
bool ParseWav(HitVoice& v) {
    const std::vector<uint8_t>& w = v.wav;
    if (w.size() < 12 || std::memcmp(w.data(), "RIFF", 4) || std::memcmp(w.data() + 8, "WAVE", 4)) return false;
    bool format = false;
    for (size_t at = 12; at + 8 <= w.size();) {
        uint32_t size = 0;
        std::memcpy(&size, w.data() + at + 4, 4);
        const uint8_t* body = w.data() + at + 8;
        if (at + 8 + size > w.size()) size = uint32_t(w.size() - at - 8);
        if (!std::memcmp(w.data() + at, "fmt ", 4) && size >= 16) {
            std::memcpy(&v.format, body, 16);
            v.format.cbSize = 0;
            format = true;
        } else if (!std::memcmp(w.data() + at, "data", 4)) {
            v.samples = body;
            v.bytes = size;
        }
        at += 8 + size + (size & 1);
    }
    return format && v.samples && v.bytes && v.format.wFormatTag == WAVE_FORMAT_PCM;
}

HitVoice* OpenHitVoice() {
    static HitVoice v;
    v.wav = LoadHitSound();
    if (v.wav.empty()) return nullptr;  // no file, no sound
    if (!ParseWav(v)) {
        LOGR("impacts: hitmarker.wav is not 16 bit PCM, no hit sound");
        return nullptr;
    }
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IXAudio2MasteringVoice* master = nullptr;
    if (FAILED(XAudio2Create(&v.audio, 0, XAUDIO2_DEFAULT_PROCESSOR)) ||
        FAILED(v.audio->CreateMasteringVoice(&master))) {
        LOGR("impacts: no XAudio2 for the hit sound");
        v.audio = nullptr;
        return nullptr;
    }
    for (IXAudio2SourceVoice*& voice : v.voices) {
        if (FAILED(v.audio->CreateSourceVoice(&voice, &v.format))) voice = nullptr;
        if (voice) voice->SetVolume(kHitVolume);
    }
    return &v;
}

// opened on a thread, as it takes longer than a frame; null if it can't be
const std::shared_future<HitVoice*>& HitVoiceToCome() {
    static const std::shared_future<HitVoice*> voice = std::async(std::launch::async, OpenHitVoice).share();
    return voice;
}

void PlayHitSound() {
    HitVoice* v = HitVoiceToCome().get();
    if (!v) return;
    IXAudio2SourceVoice* voice = v->voices[v->next];
    v->next = (v->next + 1) % v->voices.size();
    if (!voice) return;
    voice->Stop();
    voice->FlushSourceBuffers();
    constexpr uint32_t kEffectsVolume = 0x182A98;  // 0 to 100, the player's
    voice->SetVolume(kHitVolume * float((std::min)(kernel::R32(kEffectsVolume), 100u)) / 100);
    XAUDIO2_BUFFER buffer{};
    buffer.AudioBytes = v->bytes;
    buffer.pAudioData = v->samples;
    buffer.Flags = XAUDIO2_END_OF_STREAM;
    voice->SubmitSourceBuffer(&buffer);
    voice->Start();
}

struct Vec {
    float x, y, z;
};

bool HitsCharacter(uint32_t contact) {
    uint32_t object = R32(contact + kContactObject);
    return object && game::IsCharacter(object);
}

bool ShotByPlayer1(uint32_t shot) {
    uint32_t player = R32(kPlayer1);
    uint32_t data = shot ? R32(shot + kObjectData) : 0;
    return player && data && R32(data + kShooter) == player;
}

// a gadget's, as the stunner's: the weapon record is past the weapons. The Phoenix Ronin's (0x52) is among them but
// fires bullets, as do the turrets' and the mini-vehicles' guns past the last gadget.
bool GadgetRecord(uint32_t record) {
    constexpr uint8_t kLastGadget = 0x5E, kRonin = 0x52;
    uint8_t base = record ? G<uint8_t>(record + kRecordBase) : 0;
    return base >= kFirstGadget && base <= kLastGadget && base != kRonin;
}

// draws no blood: a gadget, or the Korsakov K5 with its sleeping darts and its upgrade
bool Bloodless(uint32_t record) {
    constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C, kKorsakov[] = {0x43, 0x44};
    for (uint32_t dart : kKorsakov)
        if (record == kRecords + dart * kRecordSize) return game::PcGunAt(dart) < 0 && !game::IsExpBow(dart);
    return GadgetRecord(record);
}

// How hard a laser's shot shoves a body, of a bullet's push; 0 for any other weapon. Their hits don't come as a bullet's:
// the Phoenix Samurai's, plain and overcharged, and those of the laser guns on a mount, a round of theirs each 60th of a second.
float LaserShove(uint32_t record) {
    constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C, kSamurai[] = {0x32, 0x33}, kMounted[] = {0x67, 0x70};
    const auto one_of = [&](const auto& lasers) { return std::ranges::any_of(lasers, [&](uint32_t laser) { return record == kRecords + laser * kRecordSize; }); };
    return one_of(kSamurai) ? 2.0f : one_of(kMounted) ? 1.0f : 0.0f;
}

uint32_t RecordOf(uint32_t shot) {
    uint32_t data = shot ? R32(shot + kObjectData) : 0;
    return data ? R32(data + kShotRecord) : 0;
}

bool GadgetShot(uint32_t shot) { return GadgetRecord(RecordOf(shot)); }

// a shot that breaks glass: a gun's, not a gadget's, a fist or a blade, nor what a launcher or a hand throws, which bursts
constexpr uint32_t kRecordDamage = 0x0C;  // float
constexpr float kHeavy = 30;  // the sniper rifles, the crossbow and up; a pistol has 2 to 10
constexpr uint8_t kGlass = 16;
bool Breaks(uint32_t shot) {
    constexpr uint8_t kUnarmed = 0x01, kFirstThrown = 0x2A, kLastThrown = 0x3B, kMinigun = 0x33;
    const uint32_t record = RecordOf(shot);
    const uint8_t base = record ? G<uint8_t>(record + kRecordBase) : 0;
    if (!record || base <= kUnarmed || game::KnifeRound(shot) || GadgetRecord(record)) return false;
    return base < kFirstThrown || base > kLastThrown || base == kMinigun;
}

// A grenade touches whoever it lies against frame after frame: one hit, until it has been off them a while. The bullets
// have objects that are used again at once, and each is a hit of its own.
bool TouchesStill(uint32_t shot, uint32_t struck) {
    constexpr uint8_t kFirstLauncher = 0x2A, kLastGrenade = 0x3B;
    constexpr uint64_t kApart = 2000;  // ms
    const uint32_t record = RecordOf(shot);
    const uint8_t base = record ? G<uint8_t>(record + kRecordBase) : 0;
    if (base < kFirstLauncher || base > kLastGrenade) return false;
    struct Touch { uint32_t shot, struck; uint64_t at; };
    static std::array<Touch, 8> touches{};
    const uint64_t now = GetTickCount64();
    auto found = std::ranges::find_if(touches, [&](const Touch& t) { return t.shot == shot && t.struck == struck; });
    if (found == touches.end()) found = std::ranges::min_element(touches, {}, &Touch::at);
    const bool still = found->shot == shot && found->struck == struck && now - found->at < kApart;
    *found = {shot, struck, now};
    return still;
}

bool IsWater(uint8_t material) {
    material &= kMaterialBits;
    return material == kWater || material == kWaterToo;
}

float WaterLevel(uint32_t room) {
    return room >= 0x10000 ? G<float>(room + kRoomWater) : -500.0f;
}

// the water's own hit effects at a place on it, made by the game as for a bullet's hit there; without its puffs, only
// its spray and sound
bool g_water_effects = false;  // they are being made: the hit effects (0x70430) add no splash of ours, the caller has

void WaterEffects(X86Context& ctx, uint32_t room, const Vec& at, uint32_t shot, float scale, bool puffs = true) {
    static const uint32_t contact = mem::AllocSystem(kContactSize);
    for (uint32_t i = 0; i < kContactSize; i += 4) kernel::W32(contact + i, 0);
    G<Vec>(contact + kContactNormal) = {0, 1, 0};
    G<Vec>(contact + kContactPosition) = at;
    G<uint8_t>(contact + kContactMaterial) = kWater;
    kernel::W32(contact + kContactRoom, room);
    uint32_t flags = (puffs ? kBullet : 0) | kDebrisAndSound | kMaterialSound;
    g_water_effects = true;
    kernel::CallGuest(ctx, kHitEffects, {contact, shot, flags, std::bit_cast<uint32_t>(scale)});
    g_water_effects = false;
}

// a bullet that went into a converted map's deep water: its effects where it met the water, and nothing more under it
bool ShotIntoWater(X86Context& ctx, uint32_t contact, uint32_t shot, float scale) {
    float from[3], way[3], length;
    if (!game::ShotLine(shot, contact, from, way, length) || !(way[1] < 0)) return false;
    Vec hit = G<Vec>(contact + kContactPosition);
    uint32_t room = R32(contact + kContactRoom);
    if (room < 0x10000) room = bones::RoomAt(ctx, bones::V{hit.x, hit.y, hit.z});
    float level = WaterLevel(room);
    if (!(level > kNoWater) || from[1] <= level || hit.y >= level - 0.01f) return false;
    float t = (level - from[1]) / way[1];
    Vec at{from[0] + way[0] * t, level, from[2] + way[2] * t};
    WaterEffects(ctx, room, at, shot, scale);
    fx::Splash({at.x, at.y, at.z}, 1);
    return true;
}

}  // namespace

float game::SplashBlast(X86Context& ctx, uint32_t owner, const float (&at)[3], float radius) {
    constexpr float kUnder = 0.5f;  // of its reach: how deep under the water one throws it up whole
    constexpr float kOver = 0.35f;  // and how high over it
    constexpr float kDeep = 1.5f;   // and how deep one that sank to the bottom first, less the deeper
    constexpr float kDeepest = 8.0f;  // m: under the water at least this deep, one is in it whatever its reach
    if (!(radius > 0)) return kNoSplash;
    bones::V c{at[0], at[1], at[2]};
    if (!bones::Finite(c)) return kNoSplash;
    uint32_t room = owner >= 0x10000 ? R32(owner + bones::kRoom) : 0;
    if (room < 0x10000) room = bones::RoomAt(ctx, c);
    if (room < 0x10000) return kNoSplash;
    float level = WaterLevel(room);
    Vec middle{};
    float deep = 0;  // under the water, metres; over it less than 0
    float deepest = std::max(radius * kDeep, kDeepest);
    if (level > kNoWater && c.y < level + radius * kOver && c.y > level - deepest) {
        middle = {c.x, level, c.z};
        deep = level - c.y;
    } else {
        // the console's water is a surface of its own, one of the room's furnishings, met from above alone: under the
        // blast, or over one that sank, looked for from above it down to it
        auto water = [&](bones::V from, bones::V to) {
            bones::Hit h = bones::RayFrom(ctx, room, from, to, 0);
            return h.met && IsWater(h.material) ? std::optional<bones::V>(h.at) : std::nullopt;
        };
        bones::V from = c + bones::V{0, 0.3f, 0};
        std::optional<bones::V> met = water(from, from - bones::V{0, radius * kOver + 0.3f, 0});
        if (!met) met = water(c + bones::V{0, deepest, 0}, c);
        if (!met) met = water(c, c + bones::V{0, deepest, 0});
        // one that sank against a wall under its lip (Phoenix Base's pool): straight above it is the lip, so the
        // water is looked for from above a little way off it, round it, for the open water beside it
        constexpr float kAside[] = {0.75f, 1.5f};
        constexpr int kWays = 8;
        for (float aside : kAside) {
            for (int i = 0; i < kWays && !met; i++) {
                float a = float(i) / kWays * 6.2831853f;
                bones::V p = c + bones::V{std::cos(a) * aside, 0, std::sin(a) * aside};
                met = water(p + bones::V{0, deepest, 0}, p);
            }
        }
        if (!met) return kNoSplash;
        middle = {met->x, met->y, met->z};
        deep = met->y - c.y;
    }
    float under = std::clamp((deep - radius * kUnder) / (radius * (kDeep - kUnder)), 0.0f, 1.0f);
    // one in the water throws up a great column of it, the one over it a splash
    float size = deep >= kInWater ? std::clamp(radius * 0.9f, 4.0f, 7.0f) * (1 - 0.35f * under)
                                  : std::clamp(radius * 0.6f, 2.5f, 4.0f);
    // not the puffs: the ring they make, grown to a blast's size, is a flat glare over the water
    // the game's spray grown past 4 is sheets over the screen
    WaterEffects(ctx, room, middle, 0, std::min(size, 4.0f), false);
    fx::Splash({middle.x, middle.y, middle.z}, size);
    return deep;
}

void game::PrepareHitSound() {
    if (Opt().hit_sound) HitVoiceToCome();
}

// a bullet's flash on a character it hurt (eax the shot's data, edx the contact, esi the character): white, drawn
// over the blood
X86_EXTERN_FUNC(__imp__sub_00036430);
X86_FUNC(sub_00036430) {
    if (game::Opt().blood && !Bloodless(R32(ctx.eax + kShotRecord))) {
        kernel::Return(ctx, ctx.eax, 0);
        return;
    }
    game::HitFlash(true);
    __imp__sub_00036430(ctx, base);
    game::HitFlash(false);
}

// the hit effects, cdecl (contact, shot, flags, scale)
X86_EXTERN_FUNC(__imp__sub_00070430);
X86_FUNC(sub_00070430) {
    uint32_t contact = R32(ctx.esp + 4);
    uint32_t shot = R32(ctx.esp + 8);
    uint32_t flags = R32(ctx.esp + 12);
    if (uint32_t wall = game::PcMapWallRoom(contact)) kernel::W32(contact + kContactRoom, wall);
    if (contact) game::PcMapMarked(R32(contact + kContactRoom));
    ApplyTable();
    const game::Options& o = game::Opt();
    bool character = contact && HitsCharacter(contact);
    // only a bullet's shot is one: a footstep has the character who took it there
    bool blood = o.blood && (flags & kBullet) && !Bloodless(RecordOf(shot));
    bool bleeds = character && blood;
    // a body the shot passed through on its way to what it hit: the game gives bodies no contacts, so the hit is
    // moved onto the body, where it enters, and bleeds there instead of marking what was behind
    game::Wound wound{};
    uint32_t struck = character ? R32(contact + kContactObject) : 0;
    bool ragdolls = o.ragdolls != 0;
    const float laser = ragdolls ? LaserShove(RecordOf(shot)) : 0;
    bool through = !character && contact && (blood || ragdolls) && ((flags & kBullet) || laser > 0) &&
                   game::ShotThroughBody(ctx, shot, contact, wound, struck);
    if (through && ragdolls) game::ShoveBody(struck, wound.at, wound.shot, laser > 0 ? laser : 1);
    through = through && blood;
    Vec position{}, normal{};
    if (through) {
        position = G<Vec>(contact + kContactPosition);
        normal = G<Vec>(contact + kContactNormal);
        G<Vec>(contact + kContactPosition) = {wound.at[0], wound.at[1], wound.at[2]};
        G<Vec>(contact + kContactNormal) = {wound.normal[0], wound.normal[1], wound.normal[2]};
    }
    if (!character && !through && !(flags & kFootstep) && game::PcMapUnseenWall(contact)) return kernel::Return(ctx, ctx.eax, 0);
    uint8_t material = contact ? G<uint8_t>(contact + kContactMaterial) : 0;
    // on the console's water, a splash of ours over the game's own ring
    if (!character && (flags & kBullet) && IsWater(material) && !g_water_effects) {
        Vec at = G<Vec>(contact + kContactPosition);
        fx::Splash({at.x, at.y, at.z}, 1);
    }
    // into deep water: the water splashes, the floor under it takes the shot quietly
    if (!character && !through && (flags & kBullet) && !IsWater(material) &&
        ShotIntoWater(ctx, contact, shot, std::bit_cast<float>(R32(ctx.esp + 16)))) {
        kernel::W32(ctx.esp + 12, flags & ~(kBullet | kDebrisAndSound | kMaterialSound));
    }
    if (bleeds || through) {
        G<uint8_t>(contact + kContactMaterial) = uint8_t((material & ~kMaterialBits) | kBlood);
        kernel::W32(ctx.esp + 12, flags & ~(kDebrisAndSound | kMaterialSound));
    }
    // Phoenix Base's control room and Sub Pen's have surfaces of ours a little over the level's own: the mark goes on them. So it does on a
    // monitor that a map stops shots a little before or past.
    bool raised = false;
    if (contact && !character && !through && (flags & kBullet)) {
        bones::V at, facing;
        float from[3], way[3], length;
        raised = game::ShotLine(shot, contact, from, way, length) &&
                 (game::OnControlRoom(R32(contact + kContactObject), {from[0], from[1], from[2]}, {way[0], way[1], way[2]}, length, at, facing) ||
                  game::OnSubPen(R32(contact + kContactObject), {from[0], from[1], from[2]}, {way[0], way[1], way[2]}, length, at, facing));
        if (!raised && Breaks(shot))
            raised = game::ShotLine(shot, contact, from, way, length) &&
                     game::ScreenOnLine({from[0], from[1], from[2]}, {way[0], way[1], way[2]}, length, at, facing);
        if (raised) {
            position = G<Vec>(contact + kContactPosition);
            normal = G<Vec>(contact + kContactNormal);
            G<Vec>(contact + kContactPosition) = {at.x, at.y, at.z};
            G<Vec>(contact + kContactNormal) = {facing.x, facing.y, facing.z};
        }
    }
    // a screen of ours that breaks: hit as glass, whatever the level's own is made of
    bool screen = false;
    if (contact && !character && !through && (flags & kBullet) && Breaks(shot)) {
        const Vec at = G<Vec>(contact + kContactPosition), facing = G<Vec>(contact + kContactNormal);
        const uint32_t record = RecordOf(shot);
        const X86Context before = ctx;
        screen = game::ScreenShot(ctx, {at.x, at.y, at.z}, {facing.x, facing.y, facing.z}, R32(contact + kContactRoom),
                                  record && G<float>(record + kRecordDamage) >= kHeavy);
        ctx = before;
        if (screen) G<uint8_t>(contact + kContactMaterial) = uint8_t((material & ~kMaterialBits) | kGlass);
    }
    // the snow's own prints (feet.cpp) are in place of the game's
    if (o.snow && (flags & kFootstep) && (material & kMaterialBits) == kSnow) {
        kernel::W32(ctx.esp + 12, flags & ~kFootprint);
    }
    // the game leaves the puffs and the marks out of a multiplayer match, which the console had no time for
    uint32_t multiplayer = R32(kMultiplayer);
    if (o.impact_effects || IsWater(material)) kernel::W32(kMultiplayer, 0);
    __imp__sub_00070430(ctx, base);
    kernel::W32(kMultiplayer, multiplayer);
    if (screen) G<uint8_t>(contact + kContactMaterial) = material;
    if (bleeds || through) {
        uint32_t eax = ctx.eax;
        if (bleeds) wound = game::WoundOf(ctx, shot, contact, struck);
        game::SprayBlood(ctx, R32(struck + kObjectRoom), wound, struck);
        game::StainCharacter(ctx, struck, wound);
        ctx.eax = eax;
        G<uint8_t>(contact + kContactMaterial) = material;
        kernel::W32(ctx.esp + 12, flags);
    }
    // the knife's strike is the fists' round, which makes no blood of its own: it bleeds where the blade cut
    if (character && o.blood && game::KnifeRound(shot)) {
        const X86Context after = ctx;
        game::KnifeCut(ctx, shot, contact, struck);
        ctx = after;
    }
    if (through || raised) {
        G<Vec>(contact + kContactPosition) = position;
        G<Vec>(contact + kContactNormal) = normal;
    }
    if (g_table.spray && (flags & kBullet) && !bleeds && !through && (material & kMaterialBits) == kSnowMaterial) {
        Vec at = G<Vec>(contact + kContactPosition), facing = G<Vec>(contact + kContactNormal);
        fx::Spray({at.x, at.y, at.z}, {facing.x, facing.y, facing.z});
    }
    // not on a body: its death marks it (0x20) a frame after the killing shot
    uint32_t object = contact ? R32(contact + kContactObject) : 0;
    bool body = object && (R32(object + kObjectFlags) & kDeadFlag);
    if (character && !body) game::StatsContact(shot, object, contact);
    if (character && !body) game::SawStruck(object, shot);
    if (character && !body && ShotByPlayer1(shot)) game::SawContact(shot);
    if (character && !body && ShotByPlayer1(shot)) game::HeadContact(shot, object, contact);
    if (character && !body && o.hit_sound && ShotByPlayer1(shot) && !GadgetShot(shot) && !TouchesStill(shot, object)) PlayHitSound();
}
