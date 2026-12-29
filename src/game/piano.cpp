// The library's grand piano (The Exchange, level 07000007, OBJECT_GrandPiano at 102.6 44.2 -87.4, its stool on the
// keyboard side). The action button within reach of it plays one of the tunes in piano.txt beside the exe, picked at
// random; another press does nothing until the tune has ended. A tune is put together from recorded notes of a
// concert grand, sounds\piano\*.wav (the Salamander Grand Piano by Alexander Holm, CC-BY 3.0): eight keys a minor
// third apart, each other key played from the nearest one a semitone up or down. A key sounds until the tune's next
// step and then its damper falls, as a pianist's finger lets go. The tune plays through an XAudio2 of its own, as the
// hit sound does (impacts.cpp), held while a menu or cutscene is up and quieter the further away Bond is. While a tune
// plays the level's music is turned down, and up again after, by the game's own way of lowering it under a voice.
//
// piano.txt: `tune NAME` starts a tune, `step SECONDS` is how long one step lasts, and then notes, each
// `KEY:STEPS[:LOUDNESS]`: KEY as E4, F#4 or Bb3 (keys joined by + sound together), STEPS until the next note,
// LOUDNESS in percent (100 if left out). `-:STEPS` is a rest; # starts a comment. The file is read again on every
// press, so a tune can be changed while the game runs.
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
#include <random>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "common/mouse_keyboard.h"
#include "common/options.h"
#include "core/log.h"
#include "game/piano.h"
#include "kernel/kernel.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kLevel = 0x1F658C;
constexpr uint32_t kLibraryLevel = 0x07000007;
constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kCutscene = 0x1F6678;  // nonzero while one runs
constexpr uint32_t kPlayer = 0x1F6654;
constexpr uint32_t kPosition = 0x24;  // an object's x, y, z
constexpr uint32_t kType = 0xDB;
constexpr uint8_t kAlive = 3;

// the controller's reload and action value (game/keyboard.cpp): a byte of state bits, 1 held
constexpr uint32_t kPlayer1States = 0x1FE7D4;
constexpr uint32_t kReloadAction = 14;
constexpr uint8_t kHeld = 1;

// menu records (game/keyboard.cpp): one is up while its kind is nonzero
constexpr uint32_t kRecords = 0x25F1D0;
constexpr uint32_t kRecordSize = 0x1D8;
constexpr uint32_t kRecordCount = 5;
constexpr uint32_t kRecordKind = 0x1B4;

// the piano's box in the level (x and z), and the floor it stands on
constexpr float kLeft = 100.78f, kRight = 104.45f, kNear = -89.30f, kFar = -85.41f;
constexpr float kCentreX = 102.61f, kCentreZ = -87.35f;
constexpr float kFloor = 43.0f;
constexpr float kReach = 1.3f;                        // from the box's side, across the floor
constexpr float kBelow = 1.0f, kAbove = 3.5f;         // Bond's position against the floor
constexpr float kLoudest = 0.9f, kFullUntil = 3.0f;   // the voice's volume, and how near it is at full
constexpr float kQuietest = 0.12f;

// The game lowers its music under a voice: each frame 0xC8D00 eases the level (0 to 100) toward the one wanted, down
// in about a sixth of the way a frame, up in a fifteenth, and wants 100 again once the hold since its start is over.
constexpr uint32_t kEffectsVolume = 0x182A98;  // 0 to 100, the player's
constexpr uint32_t kMusicWanted = 0x182A90;
constexpr uint32_t kMusicHold = 0x182A8C;   // milliseconds
constexpr uint32_t kHoldOn = 0x7FFFFFFF;    // never over, while a tune plays
constexpr uint32_t kMusicDucked = 40;

// Notes

constexpr uint32_t kRate = 44100;

// the recorded keys, by MIDI number (60 middle C)
struct Recording {
    const wchar_t* file;
    int key;
};
constexpr Recording kRecorded[] = {{L"Ds3", 51}, {L"Fs3", 54}, {L"Ds4", 63}, {L"Fs4", 66},
                                   {L"A4", 69},  {L"C5", 72},  {L"Ds5", 75}, {L"Fs5", 78}};
constexpr size_t kRecordedCount = std::size(kRecorded);
constexpr double kDamper = 0.09;    // seconds the sound takes to fall by e once the key is up
constexpr double kOverlap = 0.03;   // a key stays down this long into the next step, as legato playing does
constexpr double kEnd = 0.5;        // after the last note's steps the sound fades out over this
constexpr double kLead = 0.08;      // silence before the first note

std::wstring ExeFolder() {
    wchar_t path[MAX_PATH] = {};
    DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring file(path, length);
    return file.substr(0, file.find_last_of(L"\\/") + 1);
}

// a 16 bit stereo 44.1 kHz RIFF WAVE's frames, as floats, left and right in turn; empty if it is not one
std::vector<float> LoadWav(const std::wstring& file) {
    std::ifstream in(file, std::ios::binary);
    std::vector<uint8_t> w((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (w.size() < 12 || std::memcmp(w.data(), "RIFF", 4) || std::memcmp(w.data() + 8, "WAVE", 4)) return {};
    uint16_t channels = 0, bits = 0;
    uint32_t rate = 0;
    for (size_t at = 12; at + 8 <= w.size();) {
        uint32_t size = 0;
        std::memcpy(&size, w.data() + at + 4, 4);
        const uint8_t* body = w.data() + at + 8;
        size = uint32_t(std::min<size_t>(size, w.size() - at - 8));
        if (!std::memcmp(w.data() + at, "fmt ", 4) && size >= 16) {
            std::memcpy(&channels, body + 2, 2);
            std::memcpy(&rate, body + 4, 4);
            std::memcpy(&bits, body + 14, 2);
        } else if (!std::memcmp(w.data() + at, "data", 4)) {
            if (channels != 2 || bits != 16 || rate != kRate) return {};
            std::vector<float> out(size / 2);
            for (size_t i = 0; i < out.size(); i++) {
                int16_t s;
                std::memcpy(&s, body + i * 2, 2);
                out[i] = s / 32768.0f;
            }
            return out;
        }
        at += 8 + size + (size & 1);
    }
    return {};
}

struct Strike {
    int key;
    double start, held, loud;  // seconds, seconds, 0 to 1 and more
};

struct Tune {
    std::string name;
    std::vector<Strike> strikes;
    double length = 0;  // seconds, the fade included
};

// -1 if it is not a key: a letter A to G, any # or b, an octave number
int KeyOf(const std::string& text) {
    constexpr int kSteps[] = {9, 11, 0, 2, 4, 5, 7};  // A B C D E F G from C
    if (text.empty() || std::toupper(uint8_t(text[0])) < 'A' || std::toupper(uint8_t(text[0])) > 'G') return -1;
    int key = kSteps[std::toupper(uint8_t(text[0])) - 'A'];
    size_t at = 1;
    for (; at < text.size() && (text[at] == '#' || text[at] == 'b'); at++) key += text[at] == '#' ? 1 : -1;
    if (at >= text.size()) return -1;
    char* end = nullptr;
    long octave = std::strtol(text.c_str() + at, &end, 10);
    if (*end || octave < 0 || octave > 8) return -1;
    return int(octave + 1) * 12 + key;
}

constexpr const char* kDefaultTunes = R"(# The library piano's tunes (The Exchange). One is picked at random on each press.
# tune NAME starts a tune; step SECONDS is the length of one step.
# A note is KEY:STEPS[:LOUDNESS]: KEY like E4, F#4 or Bb3 (keys joined by + sound together), STEPS until the
# next note, LOUDNESS in percent (100 if left out). -:STEPS is a rest. Read again on every press.

tune classic
step 0.1
E3+E4:3.6:90 G3+G4:6.2:95 D#4+D#5:3:100 D4+D5:9.8:105 G3+G4:3.4:90 A#3+A#4:4:95 B3+B4:16:110

tune vamp
step 0.17
E3+E4:2:95 F#3+F#4:1:80 F#3+F#4:1:80 F#3+F#4:2:90 F#3+F#4:4:95 E3+E4:2:88 E3+E4:2:85 E3+E4:2:85
E3+E4:2:95 G3+G4:1:80 G3+G4:1:85 G3+G4:2:95 G3+G4:4:105 F#3+F#4:2:88 F#3+F#4:10:92
)";

std::vector<Tune> ParseTunes(const std::string& text) {
    std::vector<Tune> tunes;
    std::istringstream lines(text);
    std::string line;
    double step = 0.2, at = kLead;
    auto finish = [&] {
        if (!tunes.empty()) tunes.back().length = at + kEnd;
    };
    while (std::getline(lines, line)) {
        line = line.substr(0, line.find('#') == 0 ? 0 : line.find(" #"));
        std::istringstream words(line);
        std::string word;
        while (words >> word) {
            if (word == "tune") {
                finish();
                tunes.push_back({});
                words >> std::ws;
                std::getline(words, tunes.back().name);
                at = kLead;
                break;
            }
            if (word == "step") {
                words >> step;
                step = std::clamp(step, 0.02, 2.0);
                continue;
            }
            if (tunes.empty()) tunes.push_back({"tune", {}, 0});
            std::vector<std::string> parts;
            std::istringstream fields(word);
            for (std::string f; std::getline(fields, f, ':');) parts.push_back(f);
            double steps = parts.size() > 1 ? std::atof(parts[1].c_str()) : 1.0;
            double loud = parts.size() > 2 ? std::atof(parts[2].c_str()) / 100.0 : 1.0;
            steps = std::clamp(steps, 0.0, 64.0);
            std::istringstream keys(parts[0]);
            for (std::string k; std::getline(keys, k, '+');) {
                int key = KeyOf(k);
                if (key >= 0) tunes.back().strikes.push_back({key, at, steps * step, std::clamp(loud, 0.0, 2.0)});
            }
            at += steps * step;
        }
    }
    finish();
    std::erase_if(tunes, [](const Tune& t) { return t.strikes.empty(); });
    return tunes;
}

std::vector<Tune> ReadTunes(const std::wstring& folder) {
    std::ifstream in(folder + L"piano.txt", std::ios::binary);
    if (!in) {
        std::ofstream out(folder + L"piano.txt", std::ios::binary);
        out << kDefaultTunes;
        return ParseTunes(kDefaultTunes);
    }
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::vector<Tune> tunes = ParseTunes(text);
    return tunes.empty() ? ParseTunes(kDefaultTunes) : tunes;
}

// a tune's 16 bit stereo frames, each key from the nearest recording
std::vector<int16_t> Compose(const Tune& tune, const std::array<std::vector<float>, kRecordedCount>& notes) {
    size_t frames = size_t(tune.length * kRate);
    std::vector<float> mix(frames * 2, 0.0f);
    for (const Strike& s : tune.strikes) {
        size_t best = 0;
        for (size_t r = 1; r < kRecordedCount; r++)
            if (std::abs(kRecorded[r].key - s.key) < std::abs(kRecorded[best].key - s.key)) best = r;
        const std::vector<float>& note = notes[best];
        if (note.empty()) continue;
        double ratio = std::pow(2.0, (s.key - kRecorded[best].key) / 12.0);
        size_t first = size_t(s.start * kRate);
        double up = s.held + kOverlap;  // seconds after the strike
        double fall = std::exp(-1.0 / (kDamper * kRate));
        double damper = 1.0;
        size_t length = note.size() / 2;
        for (size_t i = 0; first + i < frames; i++) {
            double t = double(i) / kRate;
            if (t > up) {
                damper *= fall;
                if (damper < 1e-4) break;
            }
            double pos = i * ratio;
            size_t at = size_t(pos);
            if (at + 1 >= length) break;
            float f = float(pos - double(at));
            float g = float(s.loud * damper);
            for (int c = 0; c < 2; c++) {
                float a = note[at * 2 + c], b = note[(at + 1) * 2 + c];
                mix[(first + i) * 2 + c] += (a + (b - a) * f) * g;
            }
        }
    }
    // after the last note's steps everything fades out, and the loudest moment is set a little under full
    size_t fade = size_t(kEnd * kRate);
    for (size_t i = 0; i < fade && i < frames; i++) {
        float g = float(i) / float(fade);
        mix[(frames - 1 - i) * 2] *= g;
        mix[(frames - 1 - i) * 2 + 1] *= g;
    }
    float peak = 1e-6f;
    for (float v : mix) peak = std::max(peak, std::abs(v));
    float to = 0.85f / peak;
    std::vector<int16_t> out(mix.size());
    for (size_t i = 0; i < mix.size(); i++)
        out[i] = int16_t(std::lround(std::clamp(mix[i] * to, -1.0f, 1.0f) * 32767.0f));
    return out;
}

// Playing

struct Piano {
    IXAudio2* audio = nullptr;
    IXAudio2SourceVoice* voice = nullptr;
    std::array<std::vector<float>, kRecordedCount> notes;
    std::wstring folder;
    std::vector<int16_t> playing;  // the tune the voice reads
};

Piano* OpenPiano() {
    static Piano p;
    p.folder = ExeFolder();
    size_t found = 0;
    for (size_t r = 0; r < kRecordedCount; r++) {
        p.notes[r] = LoadWav(p.folder + L"sounds\\piano\\" + kRecorded[r].file + L".wav");
        found += !p.notes[r].empty();
    }
    if (!found) {
        LOGR("piano: no notes in sounds\\piano");
        return nullptr;
    }
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IXAudio2MasteringVoice* master = nullptr;
    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 2;
    format.nSamplesPerSec = kRate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = 4;
    format.nAvgBytesPerSec = kRate * 4;
    if (FAILED(XAudio2Create(&p.audio, 0, XAUDIO2_DEFAULT_PROCESSOR)) ||
        FAILED(p.audio->CreateMasteringVoice(&master)) || FAILED(p.audio->CreateSourceVoice(&p.voice, &format))) {
        LOGR("piano: no XAudio2");
        return nullptr;
    }
    LOGR("piano: %zu of %zu notes", found, kRecordedCount);
    return &p;
}

// opened on a thread the first time Bond is in the library's level
const std::shared_future<Piano*>& PianoToCome() {
    static const std::shared_future<Piano*> piano = std::async(std::launch::async, OpenPiano).share();
    return piano;
}

template <typename T>
bool Ready(const T& f) {
    return f.valid() && f.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

// a tune picked at random from piano.txt, put together on a thread
std::vector<int16_t> NextTune(Piano* p) {
    static std::mt19937 rng{std::random_device{}()};
    std::vector<Tune> tunes = ReadTunes(p->folder);
    const Tune& tune = tunes[std::uniform_int_distribution<size_t>(0, tunes.size() - 1)(rng)];
    LOGR("piano: %s", tune.name.c_str());
    return Compose(tune, p->notes);
}

// the music down while a tune is to come or plays, and let up after it
void Duck(bool on) {
    if (on) {
        W32(kMusicWanted, std::min(R32(kMusicWanted), kMusicDucked));
        W32(kMusicHold, kHoldOn);
    } else if (R32(kMusicHold) == kHoldOn) {  // no one else holds it so: a quick load may bring it back long after the tune
        W32(kMusicHold, 0);
    }
}

bool MenuUp() {
    for (uint32_t k = 0; k < kRecordCount; k++)
        if (R32(kRecords + k * kRecordSize + kRecordKind)) return true;
    return false;
}

bool Playing(Piano& p) {
    XAUDIO2_VOICE_STATE st;
    p.voice->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
    return st.BuffersQueued > 0;
}

void Silence(Piano& p) {
    p.voice->Stop();
    p.voice->FlushSourceBuffers();
}

// the action button held, on the keyboard or player 1's controller
bool ActionHeld() {
    if (input::KeyboardPlayer() == 0 && (input::ActionKey() & kHeld)) return true;
    return G<uint8_t>(kPlayer1States + kReloadAction) & kHeld;
}

}  // namespace

static bool g_submitted = false;     // a tune is with the voice
static bool g_held_by_menu = false;

static void HoldPiano(bool hold) {  // while the game waits for its window
    if (!g_submitted || g_held_by_menu) return;
    IXAudio2SourceVoice* voice = PianoToCome().get()->voice;
    if (hold) voice->Stop();
    else voice->Start();
}

void game::PianoFrame() {
    static bool was_held = true;  // a press already down on arriving counts only once let go
    static bool started = false;  // a tune is being put together, playing, or held by a menu
    bool &submitted = g_submitted, &held_by_menu = g_held_by_menu;
    game::g_hold_sounds = HoldPiano;
    static std::future<std::vector<int16_t>> coming;
    uint32_t player = R32(kPlayer);
    bool here = R32(kLevel) == kLibraryLevel && !R32(kMultiplayer) && player && G<uint8_t>(player + kType) == kAlive;
    Piano* piano = nullptr;
    if (here || started) {
        const std::shared_future<Piano*>& f = PianoToCome();
        if (Ready(f)) piano = f.get();
    }
    if (!piano) {
        if (!started) Duck(false);
        was_held = true;
        return;
    }
    if (!here) {
        if (Ready(coming)) coming.get();
        if (coming.valid()) return;  // let the thread finish first
        if (started) Silence(*piano);
        started = submitted = held_by_menu = false;
        Duck(false);
        was_held = true;
        return;
    }
    bool menu = MenuUp() || R32(kCutscene);
    if (started && !submitted && Ready(coming)) {
        piano->playing = coming.get();
        XAUDIO2_BUFFER buffer{};
        buffer.AudioBytes = uint32_t(piano->playing.size() * sizeof(int16_t));
        buffer.pAudioData = reinterpret_cast<const BYTE*>(piano->playing.data());
        buffer.Flags = XAUDIO2_END_OF_STREAM;
        Silence(*piano);
        if (SUCCEEDED(piano->voice->SubmitSourceBuffer(&buffer))) {
            submitted = true;
            held_by_menu = menu;
            if (!menu) piano->voice->Start();
        } else {
            started = false;
        }
    }
    if (submitted && menu != held_by_menu) {
        held_by_menu = menu;
        if (menu) piano->voice->Stop();
        else piano->voice->Start();
    }
    if (submitted && !held_by_menu && !Playing(*piano)) started = submitted = false;
    Duck(started);

    float x = G<float>(player + kPosition), y = G<float>(player + kPosition + 4), z = G<float>(player + kPosition + 8);
    float dx = std::max({kLeft - x, 0.0f, x - kRight}), dz = std::max({kNear - z, 0.0f, z - kFar});
    bool within = std::hypot(dx, dz) <= kReach && y >= kFloor - kBelow && y <= kFloor + kAbove;
    float d = std::hypot(x - kCentreX, z - kCentreZ);
    const float set = float(std::min(R32(kEffectsVolume), 100u)) / 100;
    piano->voice->SetVolume(std::clamp(kLoudest * kFullUntil / std::max(d, kFullUntil), kQuietest, kLoudest) * set);

    bool held = ActionHeld();
    bool pressed = held && !was_held;
    was_held = held;
    if (!pressed || !within || menu || started) return;
    coming = std::async(std::launch::async, NextTune, piano);
    started = true;
    submitted = false;
    Duck(true);
}
