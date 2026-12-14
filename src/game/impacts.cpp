// Shot impacts. A shot's contact (0x21A00) goes to the hit effects (0x70430: contact, shot, flags, scale), which for
// a bullet (flags bit 1) makes the surface's puffs (0x6FFB0) from the material table (0x15D798, a 0x88 byte entry a
// material, its kind the contact's +0x44 low six bits). An entry's +0x20 holds three particles of 0x1C bytes, made by
// 0xCD140 as its argument order has them: the dust that drifts off the wall (kind 9, made along the surface's normal,
// on walls only), the smoke that hangs (kind 10) and the flash (kind 5). Most materials have only the flash, and a
// character is hit as NONE, which has nothing.
//
// IMPACT EFFECTS gives every solid material dust and smoke in its colour and sizes them, and the flash less, by IMPACT SIZE.
// BLOOD makes a bullet's contact with a character (object type 2) as the unused LAST entry (22), which has nothing,
// for the call, and sprays blood (blood.cpp) in its place. HIT SOUND plays a short tick on the host when player 1's
// shot hits a character, resources\hitmarker.wav in place of the built in one.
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
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <future>
#include <iterator>
#include <vector>

#include "common/guest_call.h"
#include "game/blood.h"
#include "game/bones.h"
#include "game/character_hit.h"
#include "game/feats.h"
#include "game/impacts.h"
#include "game/match_stats.h"
#include "game/pc_guns.h"
#include "game/pc_maps.h"
#include "game/stains.h"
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
    if (!g_table.latched) {
        std::memcpy(g_table.stock.data(), kernel::HostPtr(kMaterials), kTableSize);
        g_table.latched = true;
    } else if (g_table.effects == effects && g_table.size == size && g_table.converted == converted) {
        return;
    }
    g_table.effects = effects;
    g_table.size = size;
    g_table.converted = converted;
    std::memcpy(kernel::HostPtr(kMaterials), g_table.stock.data(), kTableSize);
    if (converted) {
        for (uint8_t m : kLoose) {
            std::memcpy(kernel::HostPtr(kMaterials + m * kMaterialSize + kBits),
                        g_table.stock.data() + kStone * kMaterialSize + kBits, kMaterialSize - kBits);
        }
    }
    if (!effects) return;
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

// Hit sound: a 50 ms tick, or resources\hitmarker.wav.

constexpr uint32_t kRate = 44100;
constexpr double kTickSeconds = 0.05;
constexpr double kTickHz = 1900.0;
constexpr double kDecaySeconds = 0.012;
constexpr double kTickVolume = 0.45;

void PutU32(std::vector<uint8_t>& out, uint32_t v) {
    for (int i = 0; i < 4; i++) out.push_back(uint8_t(v >> (i * 8)));
}
void PutU16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(uint8_t(v));
    out.push_back(uint8_t(v >> 8));
}

std::vector<uint8_t> Tick() {
    uint32_t frames = uint32_t(kRate * kTickSeconds);
    std::vector<uint8_t> wav;
    wav.insert(wav.end(), {'R', 'I', 'F', 'F'});
    PutU32(wav, 36 + frames * 2);
    wav.insert(wav.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
    PutU32(wav, 16);
    PutU16(wav, 1);  // PCM
    PutU16(wav, 1);  // mono
    PutU32(wav, kRate);
    PutU32(wav, kRate * 2);
    PutU16(wav, 2);
    PutU16(wav, 16);
    wav.insert(wav.end(), {'d', 'a', 't', 'a'});
    PutU32(wav, frames * 2);
    constexpr double kTwoPi = 6.283185307179586;
    for (uint32_t i = 0; i < frames; i++) {
        double t = double(i) / kRate;
        double tone = std::sin(kTwoPi * kTickHz * t) + 0.35 * std::sin(kTwoPi * kTickHz * 2.0 * t);
        double v = tone / 1.35 * std::exp(-t / kDecaySeconds) * kTickVolume;
        PutU16(wav, uint16_t(int16_t(std::lround(std::clamp(v, -1.0, 1.0) * 32767.0))));
    }
    return wav;
}

std::vector<uint8_t> LoadHitSound() {
    std::ifstream in(game::Resource("hitmarker.wav"), std::ios::binary);
    if (in) {
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (bytes.size() > 44) {
            LOGR("impacts: hit sound from hitmarker.wav");
            return bytes;
        }
    }
    return Tick();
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
    if (!ParseWav(v)) {
        LOGR("impacts: hit sound file is not 16 bit PCM, using the tick");
        v.wav = Tick();
        if (!ParseWav(v)) return nullptr;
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

// a gadget's, as the stunner's: the weapon record is past the weapons
bool GadgetRecord(uint32_t record) { return record && G<uint8_t>(record + kRecordBase) >= kFirstGadget; }

// draws no blood: a gadget, or the Korsakov K5 with its sleeping darts, whose second record a PC gun may have
bool Bloodless(uint32_t record) {
    constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C, kKorsakov[] = {0x43, 0x44};
    for (uint32_t dart : kKorsakov)
        if (record == kRecords + dart * kRecordSize) return game::PcGunAt(dart) < 0;
    return GadgetRecord(record);
}

uint32_t RecordOf(uint32_t shot) {
    uint32_t data = shot ? R32(shot + kObjectData) : 0;
    return data ? R32(data + kShotRecord) : 0;
}

bool GadgetShot(uint32_t shot) { return GadgetRecord(RecordOf(shot)); }

}  // namespace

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
    __imp__sub_00036430(ctx, base);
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
    bool through = !character && contact && (blood || ragdolls) && (flags & kBullet) &&
                   game::ShotThroughBody(ctx, shot, contact, wound, struck);
    if (through && ragdolls) game::ShoveBody(struck, wound.at, wound.shot);
    through = through && blood;
    Vec position{}, normal{};
    if (through) {
        position = G<Vec>(contact + kContactPosition);
        normal = G<Vec>(contact + kContactNormal);
        G<Vec>(contact + kContactPosition) = {wound.at[0], wound.at[1], wound.at[2]};
        G<Vec>(contact + kContactNormal) = {wound.normal[0], wound.normal[1], wound.normal[2]};
    }
    uint8_t material = contact ? G<uint8_t>(contact + kContactMaterial) : 0;
    if (bleeds || through) {
        G<uint8_t>(contact + kContactMaterial) = uint8_t((material & ~kMaterialBits) | kBlood);
        kernel::W32(ctx.esp + 12, flags & ~(kDebrisAndSound | kMaterialSound));
    }
    // the snow's own prints (feet.cpp) are in place of the game's
    if (o.snow && (flags & kFootstep) && (material & kMaterialBits) == kSnow) {
        kernel::W32(ctx.esp + 12, flags & ~kFootprint);
    }
    // the game leaves the puffs and the marks out of a multiplayer match, which the console had no time for
    uint32_t multiplayer = R32(kMultiplayer);
    if (o.impact_effects) kernel::W32(kMultiplayer, 0);
    __imp__sub_00070430(ctx, base);
    kernel::W32(kMultiplayer, multiplayer);
    if (bleeds || through) {
        uint32_t eax = ctx.eax;
        if (bleeds) wound = game::WoundOf(ctx, shot, contact, struck);
        game::SprayBlood(ctx, R32(struck + kObjectRoom), wound, struck);
        game::StainCharacter(ctx, struck, wound);
        ctx.eax = eax;
        G<uint8_t>(contact + kContactMaterial) = material;
        kernel::W32(ctx.esp + 12, flags);
    }
    if (through) {
        G<Vec>(contact + kContactPosition) = position;
        G<Vec>(contact + kContactNormal) = normal;
    }
    // not on a body: its death marks it (0x20) a frame after the killing shot
    uint32_t object = contact ? R32(contact + kContactObject) : 0;
    bool body = object && (R32(object + kObjectFlags) & kDeadFlag);
    if (character && !body) game::StatsContact(shot, object);
    if (character && !body && ShotByPlayer1(shot)) game::SawContact(shot);
    if (character && !body && o.hit_sound && ShotByPlayer1(shot) && !GadgetShot(shot)) PlayHitSound();
}
