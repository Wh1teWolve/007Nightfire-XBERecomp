// Shot impacts. A shot's contact (0x21A00) goes to the hit effects (0x70430: contact, shot, flags, scale), which for
// a bullet (flags bit 1) makes the surface's puffs (0x6FFB0) from the material table (0x15D798, a 0x88 byte entry a
// material, its kind the contact's +0x44 low six bits). An entry's +0x20 holds three particles of 0x1C bytes, made by
// 0xCD140 as its argument order has them: the dust that drifts off the wall (kind 9, made along the surface's normal,
// on walls only), the smoke that hangs (kind 10) and the flash (kind 5). Most materials have only the flash, and a
// character is hit as NONE, which has nothing.
//
// IMPACT EFFECTS gives every solid material dust and smoke in its colour and sizes the dust and smoke by IMPACT SIZE.
// BLOOD fills the unused LAST entry (22) with red mist, smoke and a red flash, and a bullet's contact with a character
// (object type 2) is made as that material for the call. HIT SOUND plays a short tick on the host when player 1's
// shot hits a character, hitmarker.wav beside the exe in place of the built in one.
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
#include <iterator>
#include <vector>

#include "common/guest_call.h"
#include "game/bodies.h"
#include "common/options.h"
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

constexpr uint32_t kSmokeSprite = 0x2000039;
// the explosions' dark smoke: its material blends over what is behind it, where kSmokeSprite's adds light, which no
// colour could make look like blood
constexpr uint32_t kBloodSprite = 0x200001F;
constexpr uint32_t kLit = 0x800;  // +0xCC: the object's colour is multiplied by the light where it is (0xD9900)
constexpr uint32_t kDustKind = 9;
constexpr uint32_t kSmokeKind = 10;

// the contact
constexpr uint32_t kContactMaterial = 0x44;  // byte, low six bits
constexpr uint8_t kMaterialBits = 0x3F;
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
constexpr uint32_t kMaterialSound = 0x40;   // its +0x14 sound, 0xFFFF for LAST as for NONE
constexpr uint32_t kPlayer1 = 0x1F6654;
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

// Strong, opaque red. A colour's bytes run to 0xFF (the stock flashes are 0xFFFFFFFF); the flash slot is a third
// puff, as a flash draws added light, which turns red into pink on a bright wall.
constexpr Particle kBloodParticles[] = {
    {kBloodSprite, kDustKind, 0x5E0806FF, 0x30040280, 0.02f, 0.045f, 12, 1, 0},
    {kBloodSprite, kSmokeKind, 0x4A0605D0, 0x20030200, 0.025f, 0.06f, 10, 0, 0},
    {kBloodSprite, kDustKind, 0x660907FF, 0x30040280, 0.022f, 0.05f, 7, 0, 1},
};

// The spray: droplets of the falling kinds out of the far side of the body and a few back towards the shooter. The
// spawn (0xCD140) takes a velocity in units a second; the world's Y is up.
constexpr uint32_t kSpawn = 0xCD140;  // cdecl (room, position, velocity, 0, start, end, sprite, kind, colour, end colour, life)
constexpr uint32_t kContactNormal = 0x10;    // towards the shooter
constexpr uint32_t kContactPosition = 0x38;
constexpr uint32_t kContactRoom = 0x48;
// kind 0 slows and falls, as the stock sparks (0x68EFB, sizes 0.05 to 0.2); kind 7 rises as smoke
constexpr uint32_t kDropKind = 0;
constexpr uint32_t kEndAlpha = 0xA0;  // still mostly solid as they go: a fade to nothing read as see-through
constexpr uint32_t kDropColour = 0x640806FF;
constexpr uint32_t kMistColour = 0x4A0605D0;
constexpr int kExitDrops = 14;
constexpr int kBackDrops = 3;
constexpr int kExitMists = 1;
constexpr float kExitSpeed = 7.0f;
constexpr float kBackSpeed = 3.0f;
constexpr float kSpread = 1.6f;
constexpr float kLift = 1.2f;
constexpr float kDropStart = 0.022f;
constexpr float kDropEnd = 0.012f;
constexpr uint16_t kDropLife = 20;
constexpr float kMistStart = 0.03f;
constexpr float kMistEnd = 0.07f;
constexpr uint16_t kMistLife = 12;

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
    bool blood = false;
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
    if (!g_table.latched) {
        std::memcpy(g_table.stock.data(), kernel::HostPtr(kMaterials), kTableSize);
        g_table.latched = true;
    } else if (g_table.effects == effects && g_table.size == size && g_table.blood == o.blood) {
        return;
    }
    g_table.effects = effects;
    g_table.size = size;
    g_table.blood = o.blood;
    std::memcpy(kernel::HostPtr(kMaterials), g_table.stock.data(), kTableSize);
    if (o.blood) {
        for (uint32_t slot = 0; slot < std::size(kBloodParticles); slot++) {
            Write(ParticleAt(kBlood, slot), kBloodParticles[slot]);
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
    float scale = float(size) / 100.0f;
    for (uint32_t m = 0; m < kMaterialCount; m++) {
        if (m == kBlood) continue;  // blood keeps its size: IMPACT SIZE is the surfaces'
        for (uint32_t slot : {kDust, kSmoke}) {
            uint32_t at = ParticleAt(m, slot);
            if (R32(at + kSprite)) Scale(at, scale);
        }
    }
}

// Hit sound: a 50 ms tick, or hitmarker.wav beside the exe.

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
    wchar_t path[MAX_PATH] = {};
    DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring file(path, length);
    file = file.substr(0, file.find_last_of(L"\\/") + 1) + L"hitmarker.wav";
    std::ifstream in(file, std::ios::binary);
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
    static bool tried = false;
    if (tried) return v.audio ? &v : nullptr;
    tried = true;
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

void PlayHitSound() {
    HitVoice* v = OpenHitVoice();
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

uint32_t g_seed = 0x9E3779B9u;
float Random() {  // -1 to 1
    g_seed = g_seed * 1664525u + 1013904223u;
    return float(g_seed >> 8) / float(1u << 23) - 1.0f;
}

struct Vec {
    float x, y, z;
};

void Spawn(X86Context& ctx, uint32_t room, const Vec& at, const Vec& velocity, uint32_t kind, uint32_t colour,
           float start, float end, uint16_t life) {
    static const uint32_t scratch = mem::AllocSystem(sizeof(Vec) * 2);
    std::memcpy(kernel::HostPtr(scratch), &at, sizeof(Vec));
    std::memcpy(kernel::HostPtr(scratch + sizeof(Vec)), &velocity, sizeof(Vec));
    uint32_t particle = kernel::CallGuest(ctx, kSpawn,
                      {room, scratch, scratch + uint32_t(sizeof(Vec)), 0, game::Bits(start),
                       game::Bits(end), kBloodSprite, kind, colour, (colour & 0xFFFFFF00u) | kEndAlpha, life});
    if (particle) G<uint32_t>(particle + kObjectFlags) |= kLit;
}

// n points back towards the shooter
void Spray(X86Context& ctx, uint32_t room, Vec at, Vec n) {
    for (int i = 0; i < kExitDrops + kBackDrops; i++) {
        bool exit = i < kExitDrops;
        float speed = (exit ? -kExitSpeed : kBackSpeed) * (0.6f + 0.4f * std::abs(Random()));
        Vec v{n.x * speed + Random() * kSpread, n.y * speed + Random() * kSpread + kLift,
              n.z * speed + Random() * kSpread};
        float size = 0.7f + 0.3f * std::abs(Random());
        Spawn(ctx, room, at, v, kDropKind, kDropColour, kDropStart * size, kDropEnd * size, kDropLife);
    }
    for (int i = 0; i < kExitMists; i++) {
        float speed = -kExitSpeed * 0.25f * float(i + 1);
        Vec v{n.x * speed + Random() * 0.3f, n.y * speed + Random() * 0.3f, n.z * speed + Random() * 0.3f};
        Spawn(ctx, room, at, v, kDropKind, kMistColour, kMistStart, kMistEnd, kMistLife);
    }
}

bool HitsCharacter(uint32_t contact) {
    uint32_t object = R32(contact + kContactObject);
    return object && G<uint8_t>(object + kObjectType) == kCharacter;
}

bool ShotByPlayer1(uint32_t shot) {
    uint32_t player = R32(kPlayer1);
    uint32_t data = shot ? R32(shot + kObjectData) : 0;
    return player && data && R32(data + kShooter) == player;
}

// a gadget's shot, as the stunner's: its weapon record (+0x38 in the shot's data) is past the weapons
bool GadgetShot(uint32_t shot) {
    uint32_t data = shot ? R32(shot + kObjectData) : 0;
    uint32_t record = data ? R32(data + kShotRecord) : 0;
    return record && G<uint8_t>(record + kRecordBase) >= kFirstGadget;
}

}  // namespace

namespace game {
void NpcLogHit(uint32_t object, uint32_t shot);  // TEMPORARY, npc_log.cpp
}

// a bullet's flash on a character it hurt (eax the shot's data, edx the contact, esi the character): white, drawn
// over the blood
X86_EXTERN_FUNC(__imp__sub_00036430);
X86_FUNC(sub_00036430) {
    if (game::Opt().blood) {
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
    ApplyTable();
    const game::Options& o = game::Opt();
    bool character = contact && HitsCharacter(contact);
    bool bleeds = character && o.blood && (flags & kBullet);
    // a body the shot passed through on its way to what it hit: the game gives bodies no contacts, so the hit is
    // moved onto the body, where it enters, and bleeds there instead of marking what was behind
    float at[3], dir[3];
    bool through = !character && contact && o.blood && (flags & kBullet) && game::ShotThroughBody(shot, contact, at, dir);
    Vec position{}, normal{};
    if (through) {
        position = G<Vec>(contact + kContactPosition);
        normal = G<Vec>(contact + kContactNormal);
        G<Vec>(contact + kContactPosition) = {at[0], at[1], at[2]};
        G<Vec>(contact + kContactNormal) = {-dir[0], -dir[1], -dir[2]};
    }
    uint8_t material = contact ? G<uint8_t>(contact + kContactMaterial) : 0;
    if (contact && (flags & kBullet)) {
        uint32_t object = R32(contact + kContactObject);
        if (object && (G<uint8_t>(object + kObjectType) == kCharacter || G<uint8_t>(object + kObjectType) == 0x11)) {
            game::NpcLogHit(object, shot);
        }
    }
    if (bleeds || through) {
        G<uint8_t>(contact + kContactMaterial) = uint8_t((material & ~kMaterialBits) | kBlood);
        kernel::W32(ctx.esp + 12, flags & ~(kDebrisAndSound | kMaterialSound));
    }
    __imp__sub_00070430(ctx, base);
    if (bleeds || through) {
        uint32_t eax = ctx.eax;
        Spray(ctx, R32(contact + kContactRoom), G<Vec>(contact + kContactPosition), G<Vec>(contact + kContactNormal));
        ctx.eax = eax;
        G<uint8_t>(contact + kContactMaterial) = material;
        kernel::W32(ctx.esp + 12, flags);
    }
    if (through) {
        G<Vec>(contact + kContactPosition) = position;
        G<Vec>(contact + kContactNormal) = normal;
    }    // not on a body: its death marks it (0x20) a frame after the killing shot
    uint32_t object = contact ? R32(contact + kContactObject) : 0;
    bool body = object && (R32(object + kObjectFlags) & kDeadFlag);
    if (character && !body && o.hit_sound && ShotByPlayer1(shot) && !GadgetShot(shot)) PlayHitSound();
}
