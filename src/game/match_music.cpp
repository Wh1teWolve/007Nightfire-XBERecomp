// A match's music. The game starts a level's music from its table (0x181CD0, a row a level: the level, its music's
// number, where in it to start, then what single player changes to) with 0xCA5E0 (number, start), and only the menus
// call it otherwise, for their own theme. The music's number is any of the game's sixteen pieces (MFXINFO.MXI lists
// them), so a match can have another piece than its map's, or the player's own: a file of custom_music\ beside the exe,
// which Media Foundation reads and an XAudio2 of our own plays, round and round, while the game's music goes on unheard
// (0xC9030 and 0xC62A0 set its level from the music volume, which is 0 to them meanwhile). The converted maps are all
// the game's Phoenix Base to it, and have one at random when the map's own is asked for.
//
// The Game Rules page (0x40000014, its handler 0x89B20) has two rows of ours below its time and score limits: MATCH
// MUSIC, and SONG while a chosen one is asked for, which opens a page with every song, made as cheats_screen.cpp makes
// its own.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mmreg.h>
#include <objbase.h>
#include <xaudio2.h>
#pragma comment(lib, "xaudio2.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")

#include "game/match_music.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <mutex>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "app/app.h"
#include "common/options.h"
#include "common/save_keep.h"
#include "common/translations.h"
#include "core/log.h"
#include "game/menu_images.h"
#include "game/menu_scrollbar.h"
#include "game/menu_widgets.h"
#include "game/panel_art.h"
#include "game/pc_maps.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;
using namespace game::widgets;

// the game's music
constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kLevel = 0x1F658C;           // the level there is
constexpr uint32_t kMenusLevel = 0x07000048;
constexpr uint32_t kMusicVolume = 0x182A88;     // 0 to 100, the player's
constexpr uint32_t kMusicFade = 0x182A9C;       // 0 to 10000, as the game fades its music in and out
constexpr uint32_t kFadeFull = 10000;
constexpr uint32_t kLevelMusicReturn = 0xCA70E;  // 0xCA5E0 called for a level's music, from 0xCA620
constexpr uint32_t kMenuTheme = 0x27;
constexpr float kOwnGain = 0.6f;  // a song of the player's own against the game's pieces, mastered quieter

enum Mode : uint32_t { kMapsOwn, kRandom, kChosen, kModes };

// the game's pieces, by the levels that have them: a multiplayer map's row (0x17C6A0) and a mission's (0x17C580) and
// its part, for the name; where to start is the multiplayer map's, else the mission's. 0x18 at 0 is
// a second of silence, round and round until its mission changes it, so it starts where the other mission with it does
struct Track {
    uint32_t music, start;
    int map, mission, part;
};
constexpr Track kTracks[] = {
    {0x0F, 0x00, -1, 1, 1},   {0x10, 0x02, 2, 1, 2},   {0x11, 0x00, -1, 1, 3},  {0x12, 0x04, 7, 1, 4},
    {0x13, 0x00, -1, 4, 1},   {0x14, 0x00, -1, 4, 2},  {0x15, 0x00, -1, 4, 3},  {0x16, 0x04, 3, 4, 4},
    {0x17, 0x00, -1, 5, 1},   {0x18, 0x12, -1, 5, 2},  {0x19, 0x00, 0, -1, 0},  {0x1E, 0x00, 4, 7, 3},
    {0x22, 0x0C, 6, 10, 3},   {0x23, 0x00, 5, 11, 0},  {0x24, 0x18, 1, 6, 1},   {kMenuTheme, 0x00, -1, -1, 0},
};
constexpr uint32_t kMissions = 0x17C580, kMaps = 0x17C6A0, kRowSize = 0x18, kRowName = 4;
constexpr uint32_t kTextOf = 0x6D460;  // (id, 0)

struct Song {
    std::string key;   // as the settings keep it
    std::string name;  // as the page shows it
    const Track* track = nullptr;
    std::filesystem::path file;  // the player's own
};

constexpr char kFolder[] = "custom_music";
constexpr std::wstring_view kExtensions[] = {L".mp3", L".wav", L".wma", L".m4a", L".aac", L".flac", L".ogg"};

std::filesystem::path Folder() {
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    return std::filesystem::path(path).parent_path() / kFolder;
}

std::string Narrow(const std::wstring& wide) {
    int size = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), int(wide.size()), nullptr, 0, nullptr, nullptr);
    std::string out(size_t(std::max(size, 0)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), int(wide.size()), out.data(), size, nullptr, nullptr);
    return out;
}

std::string GuestText(X86Context& ctx, uint32_t id) {
    uint32_t at = id ? kernel::CallGuest(ctx, kTextOf, {id, 0}) : 0;
    return at ? std::string(&G<char>(at), strnlen(&G<char>(at), 200)) : std::string();
}

std::string TrackName(X86Context& ctx, const Track& t) {
    if (t.music == kMenuTheme) return game::GameText("Main Menu");
    std::string mission;
    if (t.mission >= 0) {
        mission = GuestText(ctx, R32(kMissions + uint32_t(t.mission) * kRowSize + kRowName));
        if (t.part) mission += " " + std::to_string(t.part);
    }
    if (t.map < 0) return mission;
    std::string map = GuestText(ctx, R32(kMaps + uint32_t(t.map) * kRowSize + kRowName));
    return mission.empty() ? map : map + " (" + mission + ")";
}

// the game's pieces, then the player's files by name; the files are looked for again each time the list is shown
std::vector<Song> g_songs;

void ListSongs(X86Context& ctx) {
    std::vector<Song> songs;
    for (const Track& t : kTracks) songs.push_back({"track:" + std::to_string(t.music), TrackName(ctx, t), &t, {}});
    std::vector<Song> own;
    std::error_code error;
    std::filesystem::path folder = Folder();
    if (!std::filesystem::exists(folder, error)) std::filesystem::create_directories(folder, error);
    for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
        if (!entry.is_regular_file(error)) continue;
        std::wstring ext = entry.path().extension().wstring();
        std::ranges::transform(ext, ext.begin(), ::towlower);
        if (std::ranges::find(kExtensions, ext) == std::end(kExtensions)) continue;
        own.push_back({"file:" + Narrow(entry.path().filename().wstring()), Narrow(entry.path().stem().wstring()), nullptr,
                       entry.path()});
    }
    std::ranges::sort(own, {}, &Song::name);
    songs.insert(songs.end(), own.begin(), own.end());
    g_songs = std::move(songs);
}

int FindSong(std::string_view key) {
    for (size_t i = 0; i < g_songs.size(); i++)
        if (g_songs[i].key == key) return int(i);
    return -1;
}

std::mt19937& Dice() {
    static std::mt19937 dice{std::random_device{}()};
    return dice;
}

// Not drawn, only chosen by hand: the main menu's, which is sung, and Double Cross's with their Japanese instruments
bool Drawn(const Song& s) {
    constexpr uint32_t kLeftOut[] = {0x13, 0x14, 0x15, 0x16, kMenuTheme};
    return !s.track || std::ranges::find(kLeftOut, s.track->music) == std::end(kLeftOut);
}

int RandomSong(bool own_only, int other_than) {
    std::vector<int> from;
    for (size_t i = 0; i < g_songs.size(); i++)
        if (Drawn(g_songs[i]) && (!own_only || !g_songs[i].track) && int(i) != other_than) from.push_back(int(i));
    if (from.empty()) return other_than;
    return from[std::uniform_int_distribution<size_t>(0, from.size() - 1)(Dice())];
}

// Playing the player's own: a thread reads the file and keeps a few buffers queued on the voice

struct Player {
    std::thread thread;
    std::atomic<bool> stop{false};
    std::atomic<bool> held{false};
    std::atomic<bool> gave_up{false};  // none of the songs can be played
    std::atomic<float> volume{0.0f};
};
Player* g_player = nullptr;
uint32_t g_own_level = 0;  // the level the player's own song plays in

IXAudio2* Engine() {
    static IXAudio2* engine = [] {
        IXAudio2* audio = nullptr;
        IXAudio2MasteringVoice* master = nullptr;
        if (FAILED(XAudio2Create(&audio, 0, XAUDIO2_DEFAULT_PROCESSOR)) || FAILED(audio->CreateMasteringVoice(&master))) {
            LOGR("match music: no XAudio2");
            return static_cast<IXAudio2*>(nullptr);
        }
        return audio;
    }();
    return engine;
}

template <class T>
void Drop(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

IMFSourceReader* OpenReader(const std::filesystem::path& file, WAVEFORMATEX** format) {
    IMFSourceReader* reader = nullptr;
    IMFMediaType* wanted = nullptr;
    IMFMediaType* got = nullptr;
    UINT32 size = 0;
    bool ok = SUCCEEDED(MFCreateSourceReaderFromURL(file.c_str(), nullptr, &reader)) &&
              SUCCEEDED(reader->SetStreamSelection(DWORD(MF_SOURCE_READER_ALL_STREAMS), FALSE)) &&
              SUCCEEDED(reader->SetStreamSelection(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE)) &&
              SUCCEEDED(MFCreateMediaType(&wanted)) && SUCCEEDED(wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio)) &&
              SUCCEEDED(wanted->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM)) &&
              SUCCEEDED(wanted->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16)) &&
              SUCCEEDED(reader->SetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, wanted)) &&
              SUCCEEDED(reader->GetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), &got)) &&
              SUCCEEDED(MFCreateWaveFormatExFromMFMediaType(got, format, &size));
    Drop(wanted);
    Drop(got);
    if (!ok) Drop(reader);
    return reader;
}

// plays the songs in turn, from the first: the one chosen again and again, or one at random after another
void Play(Player* p, std::vector<std::filesystem::path> files, bool shuffle) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    MFStartup(MF_VERSION, MFSTARTUP_LITE);
    constexpr size_t kBuffers = 16;  // a few tenths of a second, as a sample is a frame or two of the file
    constexpr uint32_t kQueued = kBuffers - 1;
    std::array<std::vector<uint8_t>, kBuffers> buffers;
    std::mt19937 dice{std::random_device{}()};
    size_t next = 0, file = 0;
    int failed_in_a_row = 0;
    while (!p->stop && failed_in_a_row < int(files.size())) {
        WAVEFORMATEX* format = nullptr;
        IMFSourceReader* reader = OpenReader(files[file], &format);
        IXAudio2SourceVoice* voice = nullptr;
        if (!reader || !Engine() || FAILED(Engine()->CreateSourceVoice(&voice, format))) {
            LOGR("match music: cannot play %s", Narrow(files[file].filename().wstring()).c_str());
            failed_in_a_row++;
        } else {
            LOGR("match music: playing %s", Narrow(files[file].filename().wstring()).c_str());
            failed_in_a_row++;  // until some of it is read
            bool running = false, ended = false;
            while (!p->stop) {
                bool held = p->held || game::FocusPaused();  // the game's thread waits then
                voice->SetVolume(p->volume);
                XAUDIO2_VOICE_STATE state{};
                voice->GetState(&state);
                if (held && running) voice->Stop();
                if (!held && !running && state.BuffersQueued) voice->Start();
                running = !held && (running || state.BuffersQueued);
                if (ended && !state.BuffersQueued) break;
                if (ended || state.BuffersQueued >= kQueued) {
                    Sleep(10);
                    continue;
                }
                DWORD flags = 0;
                LONGLONG at = 0;
                IMFSample* sample = nullptr;
                if (FAILED(reader->ReadSample(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, nullptr, &flags, &at, &sample)) ||
                    (flags & MF_SOURCE_READERF_ENDOFSTREAM)) {
                    Drop(sample);
                    ended = true;
                    continue;
                }
                IMFMediaBuffer* contiguous = nullptr;
                BYTE* data = nullptr;
                DWORD length = 0;
                if (sample && SUCCEEDED(sample->ConvertToContiguousBuffer(&contiguous)) &&
                    SUCCEEDED(contiguous->Lock(&data, nullptr, &length))) {
                    std::vector<uint8_t>& b = buffers[next];
                    b.assign(data, data + length);
                    contiguous->Unlock();
                    XAUDIO2_BUFFER buffer{};
                    buffer.AudioBytes = uint32_t(b.size());
                    buffer.pAudioData = b.data();
                    if (!b.empty() && SUCCEEDED(voice->SubmitSourceBuffer(&buffer))) next = (next + 1) % kBuffers, failed_in_a_row = 0;
                }
                Drop(contiguous);
                Drop(sample);
            }
        }
        if (voice) {
            voice->Stop();
            voice->FlushSourceBuffers();
            voice->DestroyVoice();
        }
        if (format) CoTaskMemFree(format);
        Drop(reader);
        if (shuffle && files.size() > 1) {
            size_t was = file;
            while (file == was) file = std::uniform_int_distribution<size_t>(0, files.size() - 1)(dice);
        } else {
            file = (file + 1) % files.size();
        }
    }
    p->gave_up = !p->stop;
    MFShutdown();
    CoUninitialize();
}

void StopOwn() {
    if (!g_player) return;
    g_player->stop = true;
    if (g_player->thread.joinable()) g_player->thread.join();
    delete g_player;
    g_player = nullptr;
    LOGR("match music: own song stopped");
}

// the one chosen first; at random the others follow in any order
void StartOwn(int first, bool shuffle) {
    StopOwn();
    std::vector<std::filesystem::path> files = {g_songs[size_t(first)].file};
    if (shuffle)
        for (const Song& s : g_songs)
            if (!s.track && s.file != files[0]) files.push_back(s.file);
    g_player = new Player;
    g_player->held = true;
    g_player->thread = std::thread(Play, g_player, std::move(files), shuffle);
    g_own_level = R32(kLevel);
}

// the player's for a match, which has one of its own once it is set
bool g_faded_out = false;
float g_faded = 1;  // the share of its volume that is heard

uint32_t Volume() {
    uint32_t own = game::Opt().match_music_volume;
    bool match = R32(kMultiplayer) && R32(kLevel) != kMenusLevel;
    if (!match) return R32(kMusicVolume);
    return uint32_t(float(std::min(own <= 100 ? own : R32(kMusicVolume), 100u)) * g_faded + 0.5f);
}

void Fade() {
    constexpr float kOut = 2.5f, kIn = 3.0f, kLongest = 0.1f;  // seconds
    using Clock = std::chrono::steady_clock;
    static Clock::time_point last = Clock::now();
    const Clock::time_point now = Clock::now();
    const float step = std::min(std::chrono::duration<float>(now - last).count(), kLongest);
    last = now;
    if (!R32(kMultiplayer) || R32(kLevel) == kMenusLevel) g_faded_out = false, g_faded = 1;
    if (game::FocusPaused()) return;
    g_faded = std::clamp(g_faded + (g_faded_out ? -step / kOut : step / kIn), 0.0f, 1.0f);
}

float OwnVolume() {
    float music = float(std::min(Volume(), 100u)) / 100.0f;
    float fade = float(std::min(R32(kMusicFade), kFadeFull)) / float(kFadeFull);
    return music * music * fade * kOwnGain;
}

// the game's music at the match's volume, and unheard while ours plays: its level is set from the music volume in these two
template <void (*Original)(X86Context&, uint8_t*)>
void Muted(X86Context& ctx, uint8_t* base) {
    uint32_t volume = R32(kMusicVolume);
    W32(kMusicVolume, g_player ? 0 : Volume());
    Original(ctx, base);
    W32(kMusicVolume, volume);
}

}  // namespace

X86_EXTERN_FUNC(__imp__sub_000C9030);
X86_FUNC(sub_000C9030) { Muted<__imp__sub_000C9030>(ctx, base); }

X86_EXTERN_FUNC(__imp__sub_000C62A0);
X86_FUNC(sub_000C62A0) { Muted<__imp__sub_000C62A0>(ctx, base); }

// a level's music, or the menus' theme, cdecl (music, start)
X86_EXTERN_FUNC(__imp__sub_000CA5E0);
X86_FUNC(sub_000CA5E0) {
    bool match = R32(ctx.esp) == kLevelMusicReturn && R32(kMultiplayer);
    if (!match) {
        StopOwn();
        return __imp__sub_000CA5E0(ctx, base);
    }
    const X86Context before = ctx;
    ListSongs(ctx);
    ctx = before;
    const game::Options& o = game::Opt();
    bool converted = game::PcMapNumber() != 0;
    int song = -1;
    if (o.match_music == kChosen) song = FindSong(o.match_song);
    if (o.match_music == kRandom || (o.match_music == kChosen && song < 0) || (o.match_music == kMapsOwn && converted))
        song = RandomSong(false, -1);
    if (song < 0) {
        StopOwn();
        return __imp__sub_000CA5E0(ctx, base);
    }
    const Song& s = g_songs[size_t(song)];
    LOGR("match music: %s", s.key.c_str());
    if (s.track) {
        StopOwn();
        W32(ctx.esp + 4, s.track->music);
        W32(ctx.esp + 8, s.track->start);
    } else {
        StartOwn(song, o.match_music == kRandom || o.match_music == kMapsOwn);
    }
    __imp__sub_000CA5E0(ctx, base);
}

void game::FadeMatchMusic(bool out) {
    if (std::exchange(g_faded_out, out) != out) LOGR("match music: %s", out ? "fades out" : "comes back");
}

void game::MatchMusicFrame() {
    Fade();
    if (!g_player) return;
    // the game's own piece plays unheard meanwhile, and is heard again without ours
    if (!R32(kMultiplayer) || R32(kLevel) != g_own_level || g_player->gave_up) return StopOwn();
    g_player->volume = OwnVolume();
    g_player->held = game::FocusPaused();
}

// The Game Rules page's rows, and the songs' page

namespace {

constexpr uint32_t kRulesPage = 0x40000014;
constexpr uint32_t kTimeWidget = 0x10000008, kScoreWidget = 0x100000F6;  // the page's own rows
constexpr uint32_t kModeWidget = 0x10000A70, kSongWidget = 0x10000A71;    // ours
constexpr uint32_t kSongsPage = 0x40000075;  // past the game's own, achievements', cheats', LAN's, bots' and driving's
constexpr uint32_t kListId = 0x10000A72;

// menu records and pages
constexpr uint32_t kRecords = 0x25F1D0, kRecordSize = 0x1D8;
constexpr uint32_t kRecordPages = 0x98;  // the first page's link, which is at the page's +0xA4
constexpr uint32_t kRecordPage = 0x1BC;
constexpr uint32_t kPageLink = 0xA4;
constexpr uint32_t kPageFocus = 0xAC;
constexpr uint32_t kPageNav = 0xC0;  // 2 up and down
constexpr uint32_t kPageMovie = 0xC4;
constexpr uint32_t kSubPageMovie = 0x07350048;
constexpr uint32_t kId = 0x18;
constexpr uint32_t kParent = 0x0C;
constexpr uint32_t kClass = 0x7B;  // byte
constexpr uint8_t kLabelClass = 5, kSelectorClass = 9;
constexpr uint32_t kFirstChild = 0x94, kChildLink = 0xA0;
constexpr uint32_t kRect = 0x70;  // s16: x, y, width, height
// guest functions and messages
constexpr uint32_t kRecordMessage = 0x92C40;  // (record, message, a, b)
constexpr uint32_t kTellWidget = 0x72820;     // (player, id, message, a, b)
constexpr uint32_t kMakePage = 0x43;
constexpr uint32_t kShowPage = 0x44;
constexpr uint32_t kQuietly = 0x19;
constexpr uint32_t kGoBack = 0x5F;
constexpr uint32_t kFocus = 0x22;  // 0, widget
constexpr uint32_t kOpened = 0x4C, kConfirmed = 0x4B;
constexpr uint32_t kAddRow = 0x10, kClearRows = 0x17, kSelect = 0x1E, kSelected = 0x35;
constexpr uint32_t kSetCell = 0x19, kColumnWidth = 0x28, kRowHeight = 0x75, kSelectRow = 0x1D, kSelectedRow = 0x34;
constexpr uint32_t kListLoops = 0x26C, kListWraps = 0x569, kListRowHeight = 0x530, kListTop = 0x534;
constexpr uint32_t kDescriptionLine = 0x25FC18;

constexpr uint32_t kLogo = 0x0300016D;
constexpr uint32_t kWhite = 0x7F7F7FFF, kGold = 0x7F6234FF;
constexpr uint32_t kChosenColour = 0x73330FC0;  // a selected row's, as the game's pages have it

// layout of the songs' page, 640x480, as the cheats' have theirs
constexpr int kRows = 10, kRowTall = 27, kRowsAt = 4;
constexpr int kListX = 50, kListY = 76, kListW = 540, kListH = kRowsAt + kRows * kRowTall + 4;
constexpr int kCardX = kListX, kCardW = kListW - 20, kCardH = kRowTall - 3;
constexpr int kBarW = 10, kBarX = kListX + kListW - 13, kBarY = kListY + 18, kBarH = kListH - 36;
constexpr int kTextTall = 17, kTextAt = 2;
constexpr int kNameX = 62, kNameW = 380, kKindX = 446, kKindW = 110;

// what the rows show until the page is confirmed, and backing out forgets
struct Rules {
    uint32_t mode = kMapsOwn;
    std::string song;
};
Rules g_rules;
bool g_back_from_songs = false;  // the songs' page went back to Game Rules
bool g_focus_song = false;

constexpr uint32_t kMaxText = 200;
enum Slot { kTitleText, kSubtitleText, kLegendText, kCellText, kModeLabel, kSongLabel, kSongText, kModeTexts,
            kNames = kModeTexts + kModes, kKinds = kNames + kRows, kHelp = kKinds + kRows, kSlots = kHelp + 3 };

uint32_t PutText(int slot, const std::string& text) {
    static const uint32_t base = mem::AllocSystem(kMaxText * kSlots);
    uint32_t at = base + uint32_t(slot) * kMaxText;
    size_t length = std::min<size_t>(text.size(), kMaxText - 1);
    std::memcpy(kernel::HostPtr(at), text.data(), length);
    G<char>(at + uint32_t(length)) = 0;
    return at;
}

template <class F>
void EachChild(uint32_t page, F each) {
    uint32_t first = R32(page + kFirstChild);
    for (uint32_t w = first ? first - R32(page + kChildLink) * 4 : 0; w; w = R32(w))
        if (!each(w)) return;
}

uint32_t Child(uint32_t page, uint32_t id, uint8_t kind) {
    uint32_t found = 0;
    EachChild(page, [&](uint32_t w) {
        if (R32(w + kId) == id && G<uint8_t>(w + kClass) == kind) found = w;
        return !found;
    });
    return found;
}

struct Box {
    int x, y, w, h;
};
Box BoxOf(uint32_t widget) {
    return {G<int16_t>(widget + kRect), G<int16_t>(widget + kRect + 2), G<int16_t>(widget + kRect + 4),
            G<int16_t>(widget + kRect + 6)};
}

uint32_t PlayerOf(uint32_t record) { return (record - kRecords) / kRecordSize; }

std::string SongName(std::string_view key) {
    int song = FindSong(key);
    return song >= 0 ? g_songs[size_t(song)].name : game::GameText("None");
}

// the rows below the page's own, as far apart as those
void MakeRows(X86Context& ctx, uint32_t record, uint32_t page) {
    uint32_t time = Child(page, kTimeWidget, kSelectorClass), score = Child(page, kScoreWidget, kSelectorClass);
    if (!time || !score || Child(page, kModeWidget, kSelectorClass)) return;
    Box a = BoxOf(time), b = BoxOf(score);
    int pitch = std::abs(a.y - b.y);
    if (pitch < 16 || pitch > 64) pitch = 32;
    // below the lowest row the page has: the game's two, or those weapon_sets.cpp adds under them
    uint32_t lowest = a.y > b.y ? time : score;
    EachChild(page, [&](uint32_t w) {
        uint32_t id = R32(w + kId);
        if (G<uint8_t>(w + kClass) == kSelectorClass && id != kModeWidget && id != kSongWidget && BoxOf(w).y > BoxOf(lowest).y)
            lowest = w;
        return true;
    });
    Box choice = BoxOf(lowest);
    uint32_t own_label = Child(page, R32(lowest + kId), kLabelClass);
    Box label = own_label ? BoxOf(own_label) : Box{54, choice.y, choice.x - 54 - 40, choice.h};
    static constexpr char kRowStyle[] = "\xFF\x03", kChoiceStyle[] = "\xFF\x03\xFE\x03";
    static const uint32_t styles = [] {
        uint32_t at = mem::AllocSystem(sizeof kRowStyle + sizeof kChoiceStyle);
        std::memcpy(&G<char>(at), kRowStyle, sizeof kRowStyle);
        std::memcpy(&G<char>(at + sizeof kRowStyle), kChoiceStyle, sizeof kChoiceStyle);
        return at;
    }();
    constexpr uint32_t kMoves = 3;  // left and right change it
    int row = 1;
    for (uint32_t id : {kModeWidget, kSongWidget}) {
        for (bool is_choice : {false, true}) {
            Box at = is_choice ? choice : label;
            Place place{at.x, at.y + pitch * row, at.w, at.h, is_choice ? 25 : 26};
            uint32_t w = Make(ctx, record, id, is_choice ? Type::kSelector : Type::kText, place, is_choice ? kMoves : 0);
            Post(ctx, w, kSetStyle, is_choice ? styles + uint32_t(sizeof kRowStyle) : styles);
            Post(ctx, w, kTextColour, kSand);
            Post(ctx, w, kSelectedColour, kChosenColour);
            if (!is_choice) Post(ctx, w, kSetLabel, PutText(id == kModeWidget ? kModeLabel : kSongLabel,
                                                            game::GameText(id == kModeWidget ? "Match Music" : "Song")));
            Finish(ctx, record, w);
        }
        row++;
    }
    LOGR("match music: rows made at %d and %d", choice.y + pitch, choice.y + 2 * pitch);
}

// a long name cut to what the row's box holds in the large letters, the whole of it on the songs' page
std::string RowName(std::string name) {
    constexpr size_t kFits = 19;
    if (name.size() <= kFits) return name;
    size_t cut = kFits - 3;
    while (cut && (uint8_t(name[cut]) & 0xC0) == 0x80) cut--;  // not inside a letter of a file's name
    return name.substr(0, cut) + "...";
}

void ShowRow(X86Context& ctx, uint32_t page, uint32_t id, bool shown) {
    Post(ctx, Child(page, id, kLabelClass), kSetFlags, shown ? kStill : kAway);
    Post(ctx, Child(page, id, kSelectorClass), kSetFlags, shown ? kSelectable : kAway);
}

void ShowRows(X86Context& ctx, uint32_t player, uint32_t page) {
    static constexpr const char* kModeNames[] = {"Map Specific", "Random", "Specific"};
    kernel::CallGuest(ctx, kTellWidget, {player, kModeWidget, kClearRows, 0, 0});
    for (uint32_t m = 0; m < kModes; m++)
        kernel::CallGuest(ctx, kTellWidget, {player, kModeWidget, kAddRow, PutText(kModeTexts + int(m), game::GameText(kModeNames[m])), m});
    kernel::CallGuest(ctx, kTellWidget, {player, kModeWidget, kSelect, g_rules.mode, 0});
    kernel::CallGuest(ctx, kTellWidget, {player, kSongWidget, kClearRows, 0, 0});
    kernel::CallGuest(ctx, kTellWidget, {player, kSongWidget, kAddRow, PutText(kSongText, RowName(SongName(g_rules.song))), 0});
    kernel::CallGuest(ctx, kTellWidget, {player, kSongWidget, kSelect, 0, 0});
    ShowRow(ctx, page, kModeWidget, true);
    ShowRow(ctx, page, kSongWidget, g_rules.mode == kChosen);
}

void OpenSongs(X86Context& ctx, uint32_t record);

}  // namespace

// the Game Rules page's handler, cdecl (player, page, page id, message, a, b)
X86_EXTERN_FUNC(__imp__sub_00089B20);
X86_FUNC(sub_00089B20) {
    uint32_t player = R32(ctx.esp + 4), page = R32(ctx.esp + 8), message = R32(ctx.esp + 16);
    uint32_t record = kRecords + (player & 0xFF) * kRecordSize;
    const X86Context before = ctx;
    if (message == kOpened) {
        __imp__sub_00089B20(ctx, base);
        const X86Context after = ctx;
        ListSongs(ctx);
        if (!std::exchange(g_back_from_songs, false)) g_rules = {game::Opt().match_music % kModes, game::Opt().match_song};
        else g_focus_song = true;
        if (R32(record + kRecordPage) == page) MakeRows(ctx, record, page);
        ShowRows(ctx, player, page);
        ctx = after;
        return;
    }
    if (message == kConfirmed) {
        uint32_t focus = R32(page + kPageFocus);
        uint32_t mode = kernel::CallGuest(ctx, kTellWidget, {player, kModeWidget, kSelected, 0, 0});
        if (mode < kModes) g_rules.mode = mode;
        if (focus && R32(focus + kId) == kSongWidget && g_rules.mode == kChosen) {
            // what the page's own rows have so far, as the page shows them again when the songs' page goes back
            W32(0x260038, kernel::CallGuest(ctx, kTellWidget, {player, kTimeWidget, kSelected, 0, 0}));
            W32(0x260034, kernel::CallGuest(ctx, kTellWidget, {player, kScoreWidget, kSelected, 0, 0}));
            OpenSongs(ctx, record);
            ctx = before;
            return kernel::Return(ctx, 1, 0);
        }
        game::Opt().match_music = g_rules.mode;
        if (g_rules.mode == kChosen) game::Opt().match_song = g_rules.song;
        app::Save();
        ctx = before;
    }
    __imp__sub_00089B20(ctx, base);
}

bool game::ExplainMatchMusic(X86Context& ctx, uint32_t page) {
    uint32_t line = R32(kDescriptionLine), focus = line && page ? R32(page + kPageFocus) : 0;
    if (!focus || R32(page + kId) != kRulesPage) return false;
    uint32_t id = R32(focus + kId);
    if (id != kModeWidget && id != kSongWidget) return false;
    std::string text = id == kSongWidget ? "Press to choose from every song." : "The music the match plays.";
    if (id == kModeWidget) {
        uint32_t mode = kernel::CallGuest(ctx, 0x72630, {focus, kSelected, 0, 0});
        if (mode == kMapsOwn) text = "Each map's own music. Maps from the PC version and your own have one at random.";
        if (mode == kRandom) text = "A song at random, the game's or one of yours from the custom_music folder.";
        if (mode == kChosen) text = "The song you choose below.";
    }
    const X86Context before = ctx;
    kernel::CallGuest(ctx, 0x72630, {line, kSetLabel, PutText(kHelp, game::GameText(text)), 0});
    ctx = before;
    return true;
}

// The songs' page

namespace {

struct Screen {
    uint32_t page = 0;
    uint32_t list = 0;
    uint32_t legend = 0;
    uint32_t cards[kRows] = {};
    uint32_t names[kRows] = {}, kinds[kRows] = {};
    uint32_t selected_card = 0;
    int frames = 0;
    game::ScrollBar bar;
    int selected = -1;
    int top = -1;
    int count = 0;
};
Screen g_screen;
save::Keep g_keep{g_screen, g_rules, g_back_from_songs, g_focus_song};

uint32_t Find(uint32_t record) {
    uint32_t link = R32(record + kRecordPages);
    if (!link) return 0;
    for (uint32_t page = link - R32(record + kRecordPages + 0xC) * 4; page;) {
        if (R32(page + kId) == kSongsPage) return page;
        uint32_t next = R32(page + kPageLink);
        page = next ? next - kPageLink : 0;
    }
    return 0;
}

int CardY(int row) { return kListY + kRowsAt + row * kRowTall + (kRowTall - kCardH) / 2; }

bool Build(X86Context& ctx, uint32_t record) {
    uint32_t from_id = R32(R32(record + kRecordPage) + kId);
    uint32_t page = kernel::CallGuest(ctx, kRecordMessage, {record, kMakePage, kSongsPage, 0});
    if (!page) return false;
    W32(page + kPageMovie, kSubPageMovie);
    Finish(ctx, record, Make(ctx, record, kSongsPage, kRegion, {0, 0, 640, 480, 0}, 0));
    Screen s;
    s.page = page;
    MakeText(ctx, record, kPlainId, {50, 34, 376, 17, 26}, PutText(kTitleText, game::GameText("Match Music")), false);
    std::string where = game::GameText("The game's music, then yours from custom_music");
    MakeText(ctx, record, kPlainId, {50, 51, 376, 17, 26}, PutText(kSubtitleText, where), false);
    std::string legend = "~V " + game::GameText("Scroll") + "  ~A " + game::GameText("Choose") + "  ~B " + game::GameText("Back");
    s.legend = MakeText(ctx, record, kPlainId, {50, 419, 540, 21, 26}, PutText(kLegendText, legend), true);
    MakeImage(ctx, record, kPlainId, {434, 34, 156, 43, 26}, game::MenuImage(kLogo));
    for (int i = 0; i < kRows; i++)
        s.cards[i] = MakeImage(ctx, record, kPlainId, {kCardX, CardY(i), kCardW, kCardH, 41}, game::RowCard(kCardW, kCardH, false));
    s.selected_card = MakeImage(ctx, record, kPlainId, {kCardX, CardY(0), kCardW, kCardH, 40}, game::SelectedOutline(kCardW, kCardH));
    s.count = int(std::max<size_t>(g_songs.size(), 1));
    s.bar.Make(ctx, record, kBarX, kBarY, kBarW, kBarH, kRows, s.count);
    s.list = Make(ctx, record, kListId, kList, {kListX, kListY, kListW, kListH, 25}, 3, 1);
    Post(ctx, s.list, kColumnWidth, 0, 100);
    Colour(ctx, s.list, kSand);
    Post(ctx, s.list, kSetFlags, kSelectable);
    Finish(ctx, record, s.list);
    for (int i = 0; i < kRows; i++) {
        int y = CardY(i) + kTextAt;
        s.names[i] = MakeText(ctx, record, kPlainId, {kNameX, y, kNameW, kTextTall, 24}, PutText(kNames + i, " "), false);
        s.kinds[i] = MakeText(ctx, record, kPlainId, {kKindX, y, kKindW, kTextTall, 24}, PutText(kKinds + i, " "), true);
    }
    W32(page + kPageNav, 2);
    W32(page + kPageFocus, s.list);
    g_screen = std::move(s);
    kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, from_id, kQuietly});
    return true;
}

void Fill(X86Context& ctx) {
    Screen& s = g_screen;
    s.selected = s.top = -1;
    s.frames = 0;
    G<uint8_t>(s.list + kListWraps) = 0;
    Post(ctx, s.list, kRowHeight, 100);
    float line = G<float>(s.list + kListRowHeight);
    if (line > 0) Post(ctx, s.list, kRowHeight, uint32_t(float(kRowTall) / line * 100.0f + 0.5f));
    Post(ctx, s.list, kClearRows);
    for (size_t i = 0; i < g_songs.size(); i++) {
        uint32_t row = Post(ctx, s.list, kAddRow);
        Post(ctx, s.list, kSetCell, row << 16, PutText(kCellText, " "));
    }
    int chosen = std::max(FindSong(g_rules.song), 0);
    W32(s.list + kListTop, uint32_t(std::clamp(chosen - kRows / 2, 0, std::max(int(g_songs.size()) - kRows, 0))));
    Post(ctx, s.list, kSelectRow, uint32_t(chosen));
    G<uint8_t>(s.list + kListLoops) = 1;
}

void ShowSongRows(X86Context& ctx, int top) {
    Screen& s = g_screen;
    s.top = top;
    s.bar.Show(top);
    for (int i = 0; i < kRows; i++) {
        int row = top + i;
        bool shown = row >= 0 && row < int(g_songs.size());
        bool chosen = shown && g_songs[size_t(row)].key == g_rules.song;
        ShowPicture(ctx, s.cards[i], shown ? game::RowCard(kCardW, kCardH, chosen) : nullptr);
        std::string kind = !shown ? " " : g_songs[size_t(row)].track ? game::GameText("Original") : game::GameText("Your own");
        Post(ctx, s.names[i], kSetLabel, PutText(kNames + i, shown ? g_songs[size_t(row)].name : " "));
        Post(ctx, s.kinds[i], kSetLabel, PutText(kKinds + i, kind));
        uint32_t colour = row == s.selected ? kWhite : chosen ? kGold : kSand;
        for (uint32_t text : {s.names[i], s.kinds[i]}) Colour(ctx, text, colour);
    }
}

void OpenSongs(X86Context& ctx, uint32_t record) {
    g_back_from_songs = true;  // chosen or not, Game Rules keeps what it had
    game::LoadMenuImages(ctx, {kLogo});
    ListSongs(ctx);
    uint32_t page = Find(record);
    // a page's rows are counted as it is made: one made for fewer songs is made again
    if ((!page || page != g_screen.page || g_screen.count != int(std::max<size_t>(g_songs.size(), 1))) && !Build(ctx, record)) return;
    Fill(ctx);
    kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, kSongsPage, 0});
}

}  // namespace

void game::UpdateMatchMusic(X86Context& ctx, uint32_t record, bool input) {
    uint32_t page = R32(record + kRecordPage);
    uint32_t id = page ? R32(page + kId) : 0;
    if (id == kRulesPage) {
        uint32_t player = PlayerOf(record);
        const X86Context before = ctx;
        if (!Child(page, kModeWidget, kSelectorClass)) {  // when the page was not the record's as it opened
            MakeRows(ctx, record, page);
            if (Child(page, kModeWidget, kSelectorClass)) ShowRows(ctx, player, page);
        }
        uint32_t mode = kernel::CallGuest(ctx, kTellWidget, {player, kModeWidget, kSelected, 0, 0});
        if (mode < kModes && mode != g_rules.mode) {
            g_rules.mode = mode;
            ShowRow(ctx, page, kSongWidget, mode == kChosen);
        }
        if (g_focus_song) {
            g_focus_song = false;
            if (uint32_t song = Child(page, kSongWidget, kSelectorClass)) kernel::CallGuest(ctx, kRecordMessage, {record, kFocus, 0, song});
        }
        ctx = before;
        return;
    }
    Screen& s = g_screen;
    if (id != kSongsPage || page != s.page) return;
    int selected = int(Post(ctx, s.list, kSelectedRow));
    if (selected != s.selected && selected >= 0 && selected < int(g_songs.size())) {
        s.selected = selected;
        s.top = -1;
    }
    constexpr int kUpBy = 45;  // while a page comes up its texts go to the colours they were made with
    bool coming = s.frames <= kUpBy && s.frames++ % 5 == 0;
    int top = int(R32(s.list + kListTop));
    if (top != s.top || coming) ShowSongRows(ctx, top);
    G<int16_t>(s.selected_card + kRect + 2) = int16_t(CardY(std::clamp(selected - top, 0, kRows - 1)));
    (void)input;
}

void game::PickMatchSong(X86Context& ctx, uint32_t page, uint32_t widget) {
    const Screen& s = g_screen;
    if (page != s.page || widget != s.list || R32(page + kId) != kSongsPage) return;
    int selected = int(Post(ctx, s.list, kSelectedRow));
    if (selected < 0 || selected >= int(g_songs.size())) return;
    g_rules.song = g_songs[size_t(selected)].key;
    LOGR("match music: %s chosen", g_rules.song.c_str());
    kernel::CallGuest(ctx, kRecordMessage, {R32(page + kParent), kGoBack, 0, 0});
}

bool game::PointAtMusicBar(X86Context& ctx, uint32_t page, int x, int y, bool down, bool click) {
    Screen& s = g_screen;
    if (!page || page != s.page || R32(page + kId) != kSongsPage) return false;
    return s.bar.Point(ctx, s.list, x, y, down, click);
}

bool game::MusicList(uint32_t widget) { return widget && widget == g_screen.list && R32(widget + kId) == kListId; }
