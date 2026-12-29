// See bomb_announce.h. The lines are sounds\announcer\*.wav beside the exe, made by tools/announcer/make_announcer.py.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#include <xaudio2.h>
#pragma comment(lib, "xaudio2.lib")

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <future>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "core/log.h"
#include "game/bomb_announce.h"
#include "kernel/kernel.h"

namespace {

using game::Said;

constexpr uint32_t kEffectsVolume = 0x182A98;  // 0 to 100, the player's
constexpr uint32_t kRate = 24000;

constexpr const wchar_t* kFiles[size_t(Said::kCount)] = {
    L"planted", L"defused_mi6", L"defused_phoenix", L"phoenix_wins", L"mi6_wins", L"half_time", L"match_point",
};

std::array<std::vector<int16_t>, size_t(Said::kCount)> g_sounds;

WAVEFORMATEX Format() {
    WAVEFORMATEX f{};
    f.wFormatTag = WAVE_FORMAT_PCM;
    f.nChannels = 1;
    f.nSamplesPerSec = kRate;
    f.wBitsPerSample = 16;
    f.nBlockAlign = 2;
    f.nAvgBytesPerSec = kRate * 2;
    return f;
}

// a file as the tool writes it, 16-bit mono at kRate; empty when it is another or not there
std::vector<int16_t> Read(const std::wstring& file) {
    std::ifstream in(file, std::ios::binary);
    const std::vector<char> w((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (w.size() < 12 || std::memcmp(w.data(), "RIFF", 4) || std::memcmp(w.data() + 8, "WAVE", 4)) return {};
    bool ours = false;
    for (size_t p = 12; p + 8 <= w.size();) {
        uint32_t size = 0;
        std::memcpy(&size, w.data() + p + 4, 4);
        if (size > w.size() - p - 8) break;
        const char* body = w.data() + p + 8;
        if (!std::memcmp(w.data() + p, "fmt ", 4) && size >= 16) {
            const WAVEFORMATEX want = Format();
            ours = !std::memcmp(body, &want, 16);
        } else if (!std::memcmp(w.data() + p, "data", 4) && ours) {
            std::vector<int16_t> s(size / 2);
            if (!s.empty()) std::memcpy(s.data(), body, s.size() * 2);
            return s;
        }
        p += 8 + size_t(size) + (size & 1);
    }
    return {};
}

// on a thread of its own, as it takes longer than a frame; null if it can't be
IXAudio2SourceVoice* Open() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IXAudio2* audio = nullptr;
    IXAudio2MasteringVoice* master = nullptr;
    IXAudio2SourceVoice* made = nullptr;
    const WAVEFORMATEX format = Format();
    if (SUCCEEDED(XAudio2Create(&audio, 0, XAUDIO2_DEFAULT_PROCESSOR)) && SUCCEEDED(audio->CreateMasteringVoice(&master)) &&
        SUCCEEDED(audio->CreateSourceVoice(&made, &format)) && SUCCEEDED(made->Start()))
        return made;
    LOGR("announcer: no XAudio2");
    if (audio) audio->Release();
    return nullptr;
}
std::shared_future<IXAudio2SourceVoice*> g_voice;
bool g_spoke = false;

}  // namespace

void game::ReadyAnnouncer() {
    if (!g_voice.valid() || (g_voice.wait_for(std::chrono::seconds(0)) == std::future_status::ready && !g_voice.get()))
        g_voice = std::async(std::launch::async, Open).share();  // again each match while there is no device
    static bool once = false;
    if (std::exchange(once, true)) return;
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    const std::wstring exe = path, folder = exe.substr(0, exe.find_last_of(L"\\/") + 1) + L"sounds\\announcer\\";
    size_t found = 0;
    for (size_t i = 0; i < g_sounds.size(); i++) {
        g_sounds[i] = Read(folder + kFiles[i] + L".wav");
        found += !g_sounds[i].empty();
    }
    LOGR("announcer: %zu of %zu lines read", found, g_sounds.size());
}

void game::Announce(Said what) {
    if (what >= Said::kCount || g_sounds[size_t(what)].empty() || !g_voice.valid()) return;
    IXAudio2SourceVoice* voice = g_voice.get();
    if (!voice) return;
    g_spoke = true;
    const std::vector<int16_t>& s = g_sounds[size_t(what)];
    voice->Stop();
    voice->FlushSourceBuffers();
    voice->SetVolume(float((std::min)(kernel::R32(kEffectsVolume), 100u)) / 100);
    XAUDIO2_BUFFER buffer{};
    buffer.Flags = XAUDIO2_END_OF_STREAM;
    buffer.AudioBytes = UINT32(s.size() * sizeof s[0]);
    buffer.pAudioData = reinterpret_cast<const BYTE*>(s.data());
    voice->SubmitSourceBuffer(&buffer);
    voice->Start();
    LOGR("announcer: says %d", int(what));
}

void game::HushAnnouncer() {
    if (!std::exchange(g_spoke, false)) return;
    if (IXAudio2SourceVoice* voice = g_voice.get()) voice->Stop(), voice->FlushSourceBuffers();
}
