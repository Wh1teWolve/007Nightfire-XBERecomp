#include "game/code_page.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <future>
#include <map>
#include <string>
#include <utility>

#include "common/options.h"
#include "common/save_keep.h"
#include "game/menu_widgets.h"
#include "game/terminal_art.h"
#include "kernel/memory.h"

namespace {

using namespace game::widgets;
using namespace game::terminal_art;
using game::KeyPicture;
using kernel::G;
using kernel::R32;
using Clock = std::chrono::steady_clock;

constexpr uint32_t kRecordPage = 0x1BC;
constexpr uint32_t kPage = 0x40000021;
constexpr uint32_t kPageFocus = 0xAC;
constexpr uint32_t kLastWidget = 0x94, kWidgetsAt = 0xA0;  // the first is so many words before the last's
constexpr uint32_t kId = 0x18, kValue = 0x20, kRect = 0x70;  // of a widget
constexpr uint32_t kKeyId = 0x100000BA;   // the ten buttons, their digit their value
constexpr uint32_t kCodeText = 0x10000075;
constexpr int16_t kPanelRect[] = {267, 163, 107, 165};  // the game's box behind them

constexpr uint32_t kCode = 0x1F6570, kKnown = 0x1F6574;  // the lock's four digits, u8: the player has found them out
constexpr uint32_t kShown = 0x1F6575;   // the digits put in so far
constexpr uint32_t kCount = 0x1F657B;   // u8: how many
constexpr int kDigits = 4;

constexpr uint32_t kPadId = 0x10000C40, kLitId = 0x10000C41, kLockId = 0x10000C42, kDigitId = 0x10000C43, kNoteId = 0x10000C47;  // ours

struct Page {
    uint32_t page = 0, pad = 0, lit = 0, lock = 0;
    uint32_t digits[kDigits] = {};
    const KeyPicture* shown[kDigits + 2] = {};  // in the digits, the lit key and the lock
    int count = 0;
    uint32_t note_page = 0, note = 0;
    char noted[kDigits + 1] = {};
    bool away = false;  // the setting went off with the page up
};
Page g_page;
save::Keep g_keep{g_page};
Clock::time_point g_pressed, g_full;

KeyPicture Picture(Image image, int wide, int tall) {
    KeyPicture p = game::MakePicture(int(image.width), int(image.height), std::move(image.px));
    p.width = wide * kUnit, p.height = tall * kUnit;
    return p;
}

std::future<Image>& DrawnPad() {
    static std::future<Image> pad = std::async(std::launch::async, Pad);
    return pad;
}

const KeyPicture* PadPicture() {
    static const KeyPicture p = Picture(DrawnPad().get(), kPadWide, kPadTall);
    return &p;
}
const KeyPicture* KeyOf(int digit, bool down) {
    static std::map<std::pair<int, bool>, KeyPicture> made;
    auto it = made.find({digit, down});
    if (it == made.end()) it = made.emplace(std::pair{digit, down}, Picture(Key(digit, down), kKeyWide, kKeyWide)).first;
    return &it->second;
}
const KeyPicture* DigitOf(char digit, State state) {
    static std::map<std::pair<char, bool>, KeyPicture> made;
    bool wrong = state == State::kWrong;
    auto it = made.find({digit, wrong});
    if (it == made.end()) it = made.emplace(std::pair{digit, wrong}, Picture(Digit(digit, state), kDigitWide, kDigitTall)).first;
    return &it->second;
}
const KeyPicture* LockOf(State state) {
    static std::map<State, KeyPicture> made;
    auto it = made.find(state);
    if (it == made.end()) it = made.emplace(state, Picture(Lock(state), kKeyWide, kKeyWide)).first;
    return &it->second;
}

template <typename F>
void EachWidget(uint32_t page, F f) {
    uint32_t last = R32(page + kLastWidget);
    for (uint32_t w = last ? last - R32(page + kWidgetsAt) * 4 : 0, n = 0; w && n < 100; w = R32(w), n++) f(w, R32(w + kId));
}

// a page opened again is often where the last one was, so only its own list tells whether ours are in it
bool Holds(uint32_t page, uint32_t widget, uint32_t id) {
    bool found = false;
    EachWidget(page, [&](uint32_t w, uint32_t its) { found |= w == widget && its == id; });
    return found;
}

// the game's still pictures, its strip and its text
void ShowGames(X86Context& ctx, uint32_t page, bool shown) {
    EachWidget(page, [&](uint32_t w, uint32_t id) {
        if (id == kPlainId || id == kCodeText) Post(ctx, w, kSetFlags, shown ? kStill : kAway);
    });
}

void Put(X86Context& ctx, int slot, uint32_t widget, const KeyPicture* picture) {
    if (g_page.shown[slot] == picture) return;
    g_page.shown[slot] = picture;
    ShowPicture(ctx, widget, picture);
}

void MakeOurs(X86Context& ctx, uint32_t record, uint32_t page) {
    constexpr int kBehind = 40, kFront = 36;
    constexpr int kFirstDigit = kPadLeft + 15, kEachDigit = 24, kDigitTop = kPadTop + 12;
    Page& p = g_page;
    p = {page, 0, 0, 0, {}, {}, 0, p.note_page, p.note, {p.noted[0], p.noted[1], p.noted[2], p.noted[3]}};
    ShowGames(ctx, page, false);
    p.pad = MakeImage(ctx, record, kPadId, {kPadLeft, kPadTop, kPadWide, kPadTall, kBehind}, PadPicture());
    auto small = [&](uint32_t id, int x, int y, int w, int h) { return MakeImage(ctx, record, id, {x, y, w, h, kFront}, nullptr); };
    p.lit = small(kLitId, kPadLeft, kPadTop, kKeyWide, kKeyWide);
    p.lock = small(kLockId, kPadLeft + PlaceOfKey(1).x, kPadTop + PlaceOfKey(0).y, kKeyWide, kKeyWide);
    for (int i = 0; i < kDigits; i++) p.digits[i] = small(kDigitId + uint32_t(i), kFirstDigit + kEachDigit * i, kDigitTop, kDigitWide, kDigitTall);
    p.count = G<uint8_t>(kCount);
}

// The code, once the player knows it, over the keypad: the game's own message with it waits until the page has closed
// (captions.cpp leaves it out).
void ShowNote(X86Context& ctx, uint32_t record, uint32_t page) {
    Page& p = g_page;
    if (!G<uint8_t>(kKnown) || !G<uint8_t>(kCode)) return;
    const bool there = p.note_page == page && p.note && Holds(page, p.note, kNoteId);
    if (there && std::equal(p.noted, p.noted + kDigits, &G<char>(kCode))) return;
    std::copy_n(&G<char>(kCode), kDigits, p.noted);
    static std::map<std::string, KeyPicture> made;
    auto it = made.find(p.noted);
    if (it == made.end()) it = made.emplace(p.noted, Picture(Note(p.noted), kPadWide, kNoteTall)).first;
    if (there) return ShowPicture(ctx, p.note, &it->second);
    p.note_page = page;
    p.note = MakeImage(ctx, record, kNoteId, {kPadLeft, kPadTop - kNoteTall - 4, kPadWide, kNoteTall, 38}, &it->second);
}

}  // namespace

void game::PrepareCodePage() { DrawnPad(); }

bool game::CodePageBox(uint32_t widget) {
    if (!widget || !Opt().modern_terminals) return false;
    uint32_t id = R32(widget + kId);
    if (id == kKeyId) return true;
    const int16_t* rect = &G<int16_t>(widget + kRect);
    return id == kPlainId && std::equal(rect, rect + 4, kPanelRect);
}

void game::UpdateCodePage(X86Context& ctx, uint32_t record) {
    Page& p = g_page;
    uint32_t page = R32(record + kRecordPage);
    if (!page || R32(page + kId) != kPage) return;
    if (const uint32_t on = R32(page + kPageFocus); on && R32(on + kId) == kKeyId) ShowNote(ctx, record, page);  // the page is made
    bool made = p.page == page && p.pad && Holds(page, p.pad, kPadId);
    if (!Opt().modern_terminals) {
        if (!made || p.away) return;
        p.away = true;
        ShowGames(ctx, page, true);
        for (uint32_t w : {p.pad, p.lit, p.lock, p.digits[0], p.digits[1], p.digits[2], p.digits[3]}) Post(ctx, w, kSetFlags, kAway);
        return;
    }
    uint32_t focus = R32(page + kPageFocus);
    bool key = focus && R32(focus + kId) == kKeyId;
    if (!made || p.away) {
        if (!key) return;  // the game is still making the page
        MakeOurs(ctx, record, page);
    }
    auto since = [now = Clock::now()](Clock::time_point then) { return std::chrono::duration<float>(now - then).count(); };
    auto blinks = [&](float each) { return std::fmod(since({}), each) < each / 2; };
    int count = std::min<int>(G<uint8_t>(kCount), kDigits);
    if (count != p.count) {
        p.count = count;
        g_pressed = g_full = Clock::now();
    }
    // the right code closes the page at once
    constexpr float kWrongAfter = 0.15f, kPress = 0.12f;
    bool wrong = count == kDigits && since(g_full) > kWrongAfter;
    State state = wrong ? State::kWrong : count ? State::kTyping : State::kLocked;
    for (int i = 0; i < kDigits; i++) {
        char digit = i < count ? G<char>(kShown + uint32_t(i)) : i == count && blinks(0.9f) ? '_' : '*';
        Put(ctx, i, p.digits[i], DigitOf(digit, state));
    }
    Put(ctx, kDigits, p.lock, wrong && !blinks(0.3f) ? nullptr : LockOf(state));
    int digit = key ? int(R32(focus + kValue)) : -1;
    if (digit > 9) digit = -1;
    if (digit >= 0) {
        G<int16_t>(p.lit + kRect) = int16_t(kPadLeft + PlaceOfKey(digit).x);
        G<int16_t>(p.lit + kRect + 2) = int16_t(kPadTop + PlaceOfKey(digit).y);
    }
    Put(ctx, kDigits + 1, p.lit, digit < 0 ? nullptr : KeyOf(digit, since(g_pressed) < kPress));
}
