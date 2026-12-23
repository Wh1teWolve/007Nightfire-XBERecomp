#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include "game/prompts.h"
#include "game/menu_widgets.h"
#include "common/key_pictures.h"
#include "common/mouse_keyboard.h"
#include "common/options.h"
#include "common/save_keep.h"
#include "common/translations.h"
#include "game/lan_lobby.h"
#include "game/main_menu.h"
#include "game/match_end.h"
#include "game/options_label.h"
#include "game/weapon_sets.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// PC prompts: while the keyboard and mouse play, the button legends show pictures of the keys. The game draws a button
// as "~" and a code inside its text (0x69C50 lays out and measures text) from a table of pictures, whose entries are
// swapped for the keys' while such a text is laid out. The controller layout in the pause menu keeps its buttons: its
// lines hold one code each, legends several apart or "Press ~". Elsewhere in the menus a legend can be one button
// first, as the stats screen's "~B Back". The title screen's line is a legend too.
namespace {

using kernel::G;

// 0x69C50's stack: the text, then the number of characters to lay out, below 0 for all
constexpr uint32_t kTextArg = 0x14;
constexpr uint32_t kCountArg = 0x20;
constexpr uint32_t kMaxText = 512;
constexpr uint32_t kScratchSize = kMaxText * 2;

constexpr char kGlyph = '~';

constexpr uint32_t kStringText = 0x6D460;  // (string id, 0, 0): its text
constexpr uint32_t kTitleLine = 0x2FB;     // the title screen's line, set by its page handler 0x854C0
constexpr char kStartWord[] = "START";
constexpr char kStartButton[] = "~A";  // the page's full screen text 0x10000196 takes A: ENTER

// the popup QUIT asks with takes B as no, which its legend leaves out
constexpr char kQuitLegend[] = "Press ~A";
constexpr char kQuitCancel[] = " or ~B to cancel";

// the key doing a button's work in the menus (src/common/mouse_keyboard.cpp); empty keeps the button
std::string MenuKey(char code) {
    switch (code) {
        case 'A':
            return "ENTER";
        case 'B':
            return "ESC";
        case 'V':
            return gpu::key_art::kUpDown;
        case 'H':
            return gpu::key_art::kLeftRight;
        case 'W':
            return gpu::key_art::kArrows;
        case 'X':
            return input::FirstKey("menu_x");
        case 'Y':
            return input::FirstKey("menu_y");
        case 'S':
            return input::FirstKey("pause");
        default:
            return {};
    }
}

struct Key {
    char code;
    std::string name;
};

std::vector<Key> MenuKeys(std::string_view text) {
    std::vector<Key> keys;
    for (size_t i = 0; i + 1 < text.size(); i++) {
        if (text[i] == kGlyph) keys.push_back({text[i + 1], MenuKey(text[i + 1])});
    }
    return keys;
}

// the codes' pictures, 23 of them: a code, the texture's id, its place and size there, and the size shown
constexpr uint32_t kPictures = 0x17BDC0;
constexpr uint32_t kPictureCount = 23;
constexpr uint32_t kPictureSize = 0x18;
constexpr uint32_t kPictureId = 0x04;
constexpr uint32_t kPicturePlace = 0x0C;  // s16 each: left, top, width, height, then the width and height shown
constexpr int16_t kShownHeight = 20;

// the game's textures: a slot's record by its id (0x6B500), the record by its slot, the D3DTexture by the record's number
constexpr uint32_t kRecords = 0x2ABE80;
constexpr uint32_t kD3DTextures = 0x2CC400;
constexpr uint32_t kD3DTextureSize = 0x24;
constexpr uint32_t kTableSize = 0x800;
constexpr uint32_t kRecordSize = 0x80;
constexpr uint32_t kRecordFrames = 0x24;
constexpr uint32_t kRecordFrameTime = 0x28;
constexpr uint32_t kRecordNumber = 0x54;
constexpr uint32_t kFound = 0x10;        // what 0x6B500 returns: the slot, the width and the height
constexpr uint32_t kOurIds = 0xF7E50000;  // of no texture of the game's

struct Texture {
    std::string key;  // empty for a picture that is no key's
    const game::KeyPicture* picture = nullptr;
    uint32_t record = 0;  // and after it what 0x6B500 returns
    uint32_t slot = 0;
    uint32_t number = 0;
};
std::vector<Texture> g_textures;  // by id, less kOurIds
save::Keep g_keep{g_textures};

uint32_t D3DEntry(uint32_t number) { return kD3DTextures + number * kD3DTextureSize; }

// the last free one, away from the game's own which come from the start
template <typename Address>
uint32_t FreeEntry(const Address& address) {
    for (uint32_t i = kTableSize - 1; i > 0; i--) {
        if (!kernel::R32(address(i))) return i;
    }
    return 0;
}

// puts the key's texture in the game's tables, again if a level took it out
bool Install(Texture& t) {
    const game::KeyPicture& picture = *t.picture;
    if (!picture.texture) return false;
    if (!t.record) t.record = mem::AllocSystem(kRecordSize + kFound);
    if (!t.record) return false;
    if (!t.number || kernel::R32(D3DEntry(t.number)) != picture.texture) {
        t.number = FreeEntry(D3DEntry);
        if (!t.number) return false;
        uint32_t entry = D3DEntry(t.number);
        constexpr uint32_t kSize = 0x04;
        constexpr uint32_t kLocked = 0x08;  // not the game's to free
        kernel::W32(entry, picture.texture);
        G<uint16_t>(entry + kSize) = uint16_t(picture.texture_width);
        G<uint16_t>(entry + kSize + 2) = uint16_t(picture.texture_height);
        G<uint16_t>(entry + kLocked) = 1;
    }
    auto record_of = [](uint32_t slot) { return kRecords + slot * 4; };
    if (!t.slot || kernel::R32(record_of(t.slot)) != t.record) {
        t.slot = FreeEntry(record_of);
        if (!t.slot) return false;
        kernel::W32(record_of(t.slot), t.record);
    }
    std::memset(kernel::HostPtr(t.record), 0, kRecordSize + kFound);
    kernel::W32(t.record + kRecordFrames, 1);
    kernel::W32(t.record + kRecordFrameTime, 1);
    kernel::W32(t.record + kRecordNumber, t.number);
    uint32_t found = t.record + kRecordSize;
    kernel::W32(found, t.slot);
    G<uint16_t>(found + 4) = uint16_t(picture.texture_width);
    G<uint16_t>(found + 6) = uint16_t(picture.texture_height);
    return true;
}

// the picture's id, 0 if it can't be shown
uint32_t IdOf(const std::string& key, const game::KeyPicture* picture) {
    auto same = [&](const Texture& t) { return t.picture == picture; };
    auto it = std::find_if(g_textures.begin(), g_textures.end(), same);
    if (it == g_textures.end()) it = g_textures.insert(g_textures.end(), {.key = key, .picture = picture});
    return Install(*it) ? kOurIds + uint32_t(it - g_textures.begin()) : 0;
}

// the keys' pictures in the place of their buttons' while it is in scope
class ShownKeys {
public:
    explicit ShownKeys(const std::vector<Key>& keys) {
        for (const Key& key : keys) {
            if (key.name.empty()) continue;
            for (uint32_t i = 0; i < kPictureCount; i++) {
                uint32_t at = kPictures + i * kPictureSize;
                if (G<char>(at) == key.code) Swap(at, key.name);
            }
        }
    }
    ~ShownKeys() {
        for (size_t i = was_.size(); i-- > 0;) std::memcpy(kernel::HostPtr(was_[i].at), was_[i].bytes.data(), kPictureSize);
    }
    ShownKeys(const ShownKeys&) = delete;
    ShownKeys& operator=(const ShownKeys&) = delete;

private:
    struct Entry {
        uint32_t at;
        std::array<uint8_t, kPictureSize> bytes;
    };
    void Swap(uint32_t at, const std::string& name) {
        const game::KeyPicture& picture = game::KeyPictureOf(name);
        uint32_t id = IdOf(name, &picture);
        if (!id) return;
        Entry was{at, {}};
        std::memcpy(was.bytes.data(), kernel::HostPtr(at), kPictureSize);
        was_.push_back(was);
        kernel::W32(at + kPictureId, id);
        const int16_t place[] = {0, 0, int16_t(picture.width), int16_t(picture.height),
                                 int16_t(picture.Width(kShownHeight) + 0.5f), kShownHeight};
        std::memcpy(kernel::HostPtr(at + kPicturePlace), place, sizeof(place));
    }
    std::vector<Entry> was_;
};

// With today's Xbox pictures (src/d3d/button_art.cpp) the triggers are shown as wide as the bumpers, and Menu and View
// from boxes as A's at A's size; the console's were tall triggers and wider Start and Back pictures
void TrueSizes() {
    constexpr uint32_t kAtlas = 0x03000075;  // the buttons' texture
    struct Size {
        char code;
        int16_t ours[6], stock[6];
    };
    static const Size sizes[] = {{'L', {52, 48, 14, 23, 17, 20}, {52, 48, 14, 23, 13, 20}},
                                 {'R', {70, 48, 14, 23, 17, 20}, {70, 48, 14, 23, 13, 20}},
                                 {'S', {5, 23, 17, 22, 17, 20}, {1, 24, 25, 22, 25, 22}},
                                 {'T', {32, 23, 17, 22, 17, 20}, {29, 24, 25, 22, 25, 22}}};
    bool modern = game::Opt().xbox_buttons;
    for (uint32_t i = 0; i < kPictureCount; i++) {
        uint32_t at = kPictures + i * kPictureSize;
        if (kernel::R32(at + kPictureId) != kAtlas) continue;
        for (const Size& size : sizes) {
            if (G<char>(at) == size.code) std::memcpy(kernel::HostPtr(at + kPicturePlace), modern ? size.ours : size.stock, sizeof(size.ours));
        }
    }
}

bool Legend(std::string_view text) {
    if (text.rfind("Press ~", 0) == 0 || text.find("  ~") != text.npos) return true;
    size_t buttons = size_t(std::count(text.begin(), text.end(), kGlyph));
    bool button_first = text.size() > 3 && text[0] == kGlyph && text[2] == ' ';
    if (button_first && buttons > 1) return true;  // the other languages space their legends once
    if (game::QuestionAsked() && buttons > 0) return true;  // its "Press ~A" in any language
    return button_first && !game::PauseMenuUp();
}

std::string_view GuestText(uint32_t at) {
    if (!at) return {};
    const char* text = static_cast<const char*>(kernel::HostPtr(at));
    return {text, strnlen(text, kMaxText)};
}

size_t FindStartWord(std::string_view text) {
    auto same = [](char a, char b) { return std::toupper(uint8_t(a)) == b; };
    auto at = std::search(text.begin(), text.end(), std::begin(kStartWord), std::end(kStartWord) - 1, same);
    return at == text.end() ? text.npos : size_t(at - text.begin());
}

// the title line, or the part of it shown so far, with START as the A button
bool TitleLine(X86Context& ctx, std::string_view text, std::string& line, int& count) {
    if (text.empty()) return false;
    std::string_view stock = GuestText(kernel::CallGuest(ctx, kStringText, {kTitleLine, 0, 0}));
    if (!stock.starts_with(text)) return false;
    line = std::string(text);
    size_t word = FindStartWord(line);
    if (word == line.npos || line.find(kGlyph) != line.npos) return true;
    line.replace(word, sizeof(kStartWord) - 1, kStartButton);
    // a button counts as one character
    int shrink = int(sizeof(kStartWord) - sizeof(kStartButton)) + 1;
    if (count > int(word)) count = std::max(int(word) + 1, count - shrink);
    return true;
}

// QUIT's and the cheats' warning's legend with B to cancel, or empty; the other languages get B and the word
std::string QuitLegend(std::string_view text, int& count) {
    bool legend = text.find("~A") != text.npos && text.find("~B") == text.npos;
    if (!game::QuestionAsked() || !legend) return {};
    std::string cancel = text.starts_with(kQuitLegend) ? kQuitCancel : "  ~B " + game::GameText("Cancel");
    if (count >= int(text.size())) count = int(text.size() + cancel.size());
    return std::string(text) + cancel;
}

// the pause's question has both a back button and the pause key's Continue, which is the same key here and goes back too
// (keyboard.cpp); empty for other texts
std::string OneWayBack(std::string_view text, int& count) {
    size_t resume = text.find("~S");
    bool both = resume != text.npos && resume > 0 && text.find("~B") != text.npos;
    if (!both || !input::CursorShown() || MenuKey('S') != MenuKey('B') || !game::PauseMenuUp()) return {};
    size_t from = text.find_last_not_of(' ', resume - 1) + 1;
    size_t next = text.find(kGlyph, resume + 1);
    std::string rest(text.substr(0, from));
    if (next != text.npos) rest += "  " + std::string(text.substr(next));
    if (count >= int(text.size())) count = int(rest.size());
    return rest;
}

// the lobby's line of keys with the one that opens the picked player's options, before Back; empty for other texts
std::string LobbyKeys(std::string_view text, int& count) {
    size_t back = text.find("~B");
    if (back == text.npos || back == 0 || text.find("~X") != text.npos || !game::LobbyOffers()) return {};
    std::string line(text);
    line.insert(back, "~X " + game::GameText("Options") + "  ");
    if (count >= int(text.size())) count = int(line.size());
    return line;
}

void SetText(X86Context& ctx, const std::string& text, int count) {
    static const uint32_t scratch = mem::AllocSystem(kScratchSize);
    size_t length = std::min<size_t>(text.size(), kScratchSize - 1);
    std::memcpy(kernel::HostPtr(scratch), text.data(), length);
    G<char>(scratch + uint32_t(length)) = 0;
    kernel::W32(ctx.esp + kTextArg, scratch);
    kernel::W32(ctx.esp + kCountArg, uint32_t(count));
}

}  // namespace

uint32_t game::KeyTexture(uint32_t id) {
    uint32_t ours = id - kOurIds;
    return ours < g_textures.size() ? g_textures[ours].record + kRecordSize : 0;
}

uint32_t game::PictureId(const KeyPicture* picture) { return IdOf({}, picture); }

char game::LegendButtonAt(X86Context& ctx, uint32_t widget, int x) {
    // a text widget's text: given, or the string of its id; its style a code string, 0xFE then how it is aligned
    constexpr uint32_t kRect = 0x70, kStyle = 0xC0, kStringId = 0xF0, kGiven = 0xF4;
    constexpr uint32_t kNoStringId = 0xFFFFFFFF;
    constexpr uint8_t kAlign = 0xFE, kCentered = 3, kRight = 2;
    constexpr uint32_t kMeasureText = 0x6A5D0;  // (text, style, size out, scale or 0 for 1, characters or -1)
    uint32_t id = kernel::R32(widget + kStringId);
    uint32_t at = id != kNoStringId ? kernel::CallGuest(ctx, kStringText, {id, 0, 0}) : kernel::R32(widget + kGiven);
    std::string_view label = GuestText(at);
    if (game::IsOptionsLabel(label)) return 0;  // its ~S is the panel's key, and a click on it opens the panel
    int count = -1;
    std::string shown(label);
    if (std::string quit = QuitLegend(shown, count); !quit.empty()) shown = quit;
    if (std::string back = OneWayBack(shown, count); !back.empty()) shown = back;
    if (std::string keys = LobbyKeys(shown, count); !keys.empty()) shown = keys;
    if (shown.find(kGlyph) == shown.npos || !Legend(shown)) return 0;
    uint32_t style = kernel::R32(widget + kStyle);
    uint8_t align = 0;
    for (uint32_t i = 0; style && i < 16 && G<uint8_t>(style + i); i += 2)
        if (G<uint8_t>(style + i) == kAlign) align = G<uint8_t>(style + i + 1);
    // laid out as 0x69C50 lays it out, with the keys' pictures: n characters, a button one
    static const uint32_t scratch = mem::AllocSystem(kScratchSize + 8);
    size_t length = std::min<size_t>(shown.size(), kScratchSize - 1);
    std::memcpy(kernel::HostPtr(scratch), shown.data(), length);
    G<char>(scratch + uint32_t(length)) = 0;
    uint32_t size = scratch + kScratchSize;
    auto width = [&](size_t upto) {
        int n = int(upto) - int(std::count(shown.begin(), shown.begin() + std::min(upto, length), kGlyph));
        G<float>(size) = 0;
        kernel::CallGuest(ctx, kMeasureText, {scratch, style, size, 0, upto >= length ? 0xFFFFFFFFu : uint32_t(n)});
        return G<float>(size);
    };
    float wide = width(length);
    if (wide <= 0) return 0;
    float left = float(G<int16_t>(widget + kRect));
    float room = float(G<int16_t>(widget + kRect + 4));
    if (align == kCentered) left += (room - wide) / 2;
    else if (align == kRight) left += room - wide;
    if (float(x) < left || float(x) >= left + wide) return 0;
    char part = 0;
    for (size_t b = shown.find(kGlyph); b != shown.npos && b + 1 < length; b = shown.find(kGlyph, b + 1)) {
        float from = left;
        if (b) {
            size_t gap = shown.find_last_not_of(' ', b - 1) + 1;
            from = left + (width(gap) + width(b)) / 2;
        }
        if (float(x) >= from) part = shown[b + 1];
    }
    return part;
}

X86_EXTERN_FUNC(__imp__sub_00069C50);
X86_FUNC(sub_00069C50) {
    game::TextScaling scaling = game::BeginText(kernel::R32(ctx.esp + kTextArg));
    std::string_view text = GuestText(kernel::R32(ctx.esp + kTextArg));
    int count = int(kernel::R32(ctx.esp + kCountArg));
    std::string changed;
    bool title = input::KeyboardActive() && TitleLine(ctx, text, changed, count);
    if (title) text = changed;
    std::string quit = QuitLegend(text, count);
    if (!quit.empty()) text = changed = quit;
    std::string back = OneWayBack(text, count);
    if (!back.empty()) text = changed = back;
    std::string lobby = LobbyKeys(text, count);
    if (!lobby.empty()) text = changed = lobby;
    if (!changed.empty()) SetText(ctx, changed, count);
    std::vector<Key> keys;
    bool match_end = game::MatchEndWaits() && input::KeyboardActive();
    if (title || match_end || (input::CursorShown() && Legend(text))) keys = MenuKeys(text);
    if (game::IsOptionsLabel(text)) keys = {{'S', input::FirstKey("settings_panel")}};
    if (input::CursorShown() && game::IsWeaponSetKeys(text)) {  // the menu's own keys, and the reload key for ~Y
        keys = MenuKeys(text);
        for (Key& key : keys)
            if (key.code == 'Y') key.name = input::FirstKey("reload");
    }
    TrueSizes();
    ShownKeys shown(keys);
    __imp__sub_00069C50(ctx, base);
    game::EndText(scaling);
}
