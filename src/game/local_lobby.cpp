#include "game/local_lobby.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "common/lan.h"
#include "common/match_slots.h"
#include "common/mouse_keyboard.h"
#include "common/translations.h"
#include "common/ui_atlas.h"
#include "game/bot_setup.h"
#include "game/lan_lobby.h"
#include "game/menu_widgets.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;
namespace slots = match_slots;

constexpr uint32_t kLobbyPage = 0x40000049;
// menu records, one a player
constexpr uint32_t kRecords = 0x25F1D0, kRecordSize = 0x1D8, kRecordPage = 0x1BC, kRecordPort = 0x1CC, kRecordBack = 0x1C8;
constexpr uint32_t kId = 0x18;
// a page's widgets: the first's link, how far the link is into one; a text's label
constexpr uint32_t kPageWidgets = 0x94, kPageLink = 0xA0, kLabel = 0xBC;
constexpr uint32_t kClass = 0x7B, kText = 5, kRect = 0x70;
constexpr int16_t kLegendTop = 415;  // the page's legend of its buttons is the text under its boxes
// a page's messages
constexpr uint32_t kPressed = 0x4B, kOpened = 0x4C, kUpdate = 0x50;
constexpr uint32_t kAsk = 0x75FB0;         // (player, text, value, with a choice, alternate choice)
constexpr uint32_t kTakeAnswer = 0x761A0;  // (0): 0 while none
constexpr uint32_t kReadAction = 0x72E20;  // (port, action, state bits)
constexpr uint32_t kUp = 26, kDown = 27, kLeft = 28, kRight = 29, kStart = 30, kAccept = 31, kBack = 34;
constexpr uint32_t kPressedNow = 4, kOrAgain = 8;
// a controller's state bits by action (1 held, 4 pressed): 0x72E20 takes Start for A and A for Start, so Start is read here
constexpr uint32_t kStates = 0x1FE7D4, kStateBlock = 0x158;

constexpr uint32_t kOptions = 0x26003C, kTeams = 0x20000000;
constexpr uint32_t kJoined = 0x245240, kJoinSize = 0x10;
constexpr int kPlaces = 4;
constexpr uint32_t kBotTeam = 0x0F;  // in a bot's setup record: 1 for MI6
constexpr int kBotKeys = 8;          // a row's key: a person's place, or this and the bot's number
// the health handicaps the character page's slider offers (0x88530), as the player's record keeps them (+0x2C)
constexpr int kHandicaps[] = {-75, -50, -25, 0, 25, 50, 75, 100};

uint32_t g_record = 0, g_page = 0;  // the menu record the page was opened for, and the page
bool g_told = false;                // a message is up
bool g_reading = false;             // our own reads of the keys
bool g_start = false;               // player 1 pressed start this update

// a controller's cursor: player 1's moves over every row, the others' stay on their own
struct Pad {
    int key = -1;     // of the row it is on, -1 none
    int choice = -1;  // -1 while the row's choices are closed
};
std::array<Pad, kPlaces> g_pads;
std::array<bool, kPlaces> g_closing{};  // closed this frame: their keys stay ours to the frame after

bool Teams() { return R32(kOptions) & kTeams; }
uint32_t Record() { return kRecords + g_record * kRecordSize; }
bool Joined(int place) { return G<uint8_t>(kJoined + uint32_t(place) * kJoinSize) != 0; }
// player 1, who set the match up: the record's port, or with any controller's (0xFFFF) the first joined
int Lead() {
    int port = G<uint16_t>(Record() + kRecordPort);
    for (int place = 0; port >= kPlaces && place < kPlaces; place++)
        if (Joined(place)) return place;
    return port;
}
constexpr uint32_t kAnyPort = 0xFFFF;

bool InLobby() {
    if (lan::On() || !g_page) return false;
    uint32_t page = R32(Record() + kRecordPage);
    return page == g_page && R32(page + kId) == kLobbyPage;
}

struct Entry {
    bool bot = false;
    int index = 0;  // a person's place, or the bot's number
    int team = 0;   // 1 for MI6
    int Key() const { return bot ? kBotKeys + index : index; }
};

std::vector<Entry> Listed() {  // the people first, then the bots
    std::vector<Entry> listed;
    for (int place = 0; place < kPlaces; place++)
        if (Joined(place)) listed.push_back({false, place, Teams() && game::bots::PersonOnMi6(place) ? 1 : 0});
    for (int i = 0; i < game::bots::Count(); i++)
        listed.push_back({true, i, Teams() && G<uint8_t>(slots::kSetup + uint32_t(i) * slots::kSetupSize + kBotTeam) ? 1 : 0});
    return listed;
}

int IndexOf(const std::vector<Entry>& listed, int key) {
    for (size_t i = 0; i < listed.size(); i++)
        if (listed[i].Key() == key) return int(i);
    return -1;
}

std::vector<int> Order(const std::vector<Entry>& listed) {  // as drawn: MI6's box, then Phoenix's
    std::vector<int> order;
    for (int team : Teams() ? std::vector<int>{1, 0} : std::vector<int>{-1})
        for (int i = 0; i < int(listed.size()); i++)
            if (team < 0 || listed[i].team == team) order.push_back(i);
    return order;
}

int Handicap(int place) { return int(R32(slots::kHandicaps + uint32_t(place) * slots::kSize)); }

std::string HandicapText(int value) {
    char text[8];
    std::snprintf(text, sizeof text, value < 0 ? "%d" : "+%d", value);
    return text;
}

// what a controller may do to a row: to its own person's anything, player 1 to anyone's and the bots'. Characters are
// chosen before this page (people on the join page, bots on the AI Bots page), so none is changed here.
enum class Act { OtherTeam, Handicap, Remove };
std::vector<Act> Acts(const Entry& e, int pad) {
    std::vector<Act> acts;
    bool own = !e.bot && e.index == pad;
    if (!own && pad != Lead()) return acts;
    if (Teams()) acts.push_back(Act::OtherTeam);
    acts.push_back(e.bot ? Act::Remove : Act::Handicap);
    return acts;
}
bool Stepped(Act act) { return act == Act::Handicap; }  // left and right change it

std::string Label(X86Context& ctx, const Entry& e, Act act) {
    switch (act) {
    case Act::OtherTeam: return game::PanelText(e.team == 1 ? "Move to Phoenix" : "Move to MI6");
    case Act::Handicap: return game::PanelText("Health handicap") + ":  < " + HandicapText(Handicap(e.index)) + " >";
    case Act::Remove: return game::PanelText("Remove bot");
    }
    return {};
}

// does it; true where the choices stay open, as for what left and right step through
bool Do(X86Context& ctx, const Entry& e, Act act, int step) {
    const X86Context before = ctx;
    if (act == Act::OtherTeam && e.bot) game::bots::ChangeSide(ctx, e.index);
    if (act == Act::OtherTeam && !e.bot) game::bots::SetPersonTeam(ctx, e.index, e.team != 1);
    if (act == Act::Remove) game::bots::Remove(ctx, e.index);
    if (act == Act::Handicap) {
        int count = int(std::size(kHandicaps)), at = 3;
        for (int i = 0; i < count; i++)
            if (kHandicaps[i] == Handicap(e.index)) at = i;
        W32(slots::kHandicaps + uint32_t(e.index) * slots::kSize, uint32_t(kHandicaps[std::clamp(at + step, 0, count - 1)]));
    }
    ctx = before;
    return Stepped(act);
}

bool Read(X86Context& ctx, int pad, uint32_t action, uint32_t state = kPressedNow) {
    const X86Context before = ctx;
    g_reading = true;
    bool on = kernel::CallGuest(ctx, kReadAction, {uint32_t(pad), action, state}) & 0xFFFF;
    g_reading = false;
    ctx = before;
    return on;
}

bool StartPressed(int pad) { return G<uint8_t>(kStates + uint32_t(pad) * kStateBlock + kStart) & kPressedNow; }

void Close(int pad) {
    if (g_pads[size_t(pad)].choice >= 0) g_closing[size_t(pad)] = true;
    g_pads[size_t(pad)].choice = -1;
}

uint32_t Text(const std::string& english) {
    static std::map<std::string, uint32_t> texts;
    uint32_t& at = texts[english];
    if (at) return at;
    std::string text = game::GameText(english);
    at = mem::AllocSystem(uint32_t(text.size()) + 1);
    std::memcpy(&G<char>(at), text.c_str(), text.size() + 1);
    return at;
}

void Tell(X86Context& ctx, const char* english) {
    g_told = true;
    const X86Context before = ctx;
    kernel::CallGuest(ctx, kAsk, {g_record, Text(english), 0, 0, 0});
    ctx = before;
}

// why the match cannot start from here: the rules page asked for these, and the lobby can change them since
const char* WhyNot() {
    int sides[2] = {};
    for (const Entry& e : Listed()) sides[e.team]++;
    if (sides[0] + sides[1] < 2) return "A match needs two players. Add a bot on the AI Bots page.";
    return Teams() && (!sides[0] || !sides[1]) ? "Both teams need a player." : nullptr;
}

// The page's legend says A starts the match; here A opens a row's choices and Start starts it (Space on the keyboard,
// prompts.cpp), so its A becomes Start. Again after each update, as the page may set its legend again.
void PutLegend(X86Context& ctx) {
    constexpr uint32_t kLegendSize = 256;
    static const uint32_t ours = mem::AllocSystem(kLegendSize);
    uint32_t widget = R32(g_page + kPageWidgets), label = 0;
    std::string legend;
    for (widget = widget ? widget - R32(g_page + kPageLink) * 4 : 0; widget; widget = R32(widget)) {
        if (G<uint8_t>(widget + kClass) != kText || G<int16_t>(widget + kRect + 2) < kLegendTop) continue;
        label = R32(widget + kLabel);
        if (!label || label == ours) continue;
        legend.assign(&G<char>(label), strnlen(&G<char>(label), kLegendSize - 1));
        if (legend.find("~A") != std::string::npos) break;
    }
    size_t at = widget ? legend.find("~A") : std::string::npos;
    if (at == std::string::npos) return;
    legend[at + 1] = 'S';
    std::memcpy(&G<char>(ours), legend.c_str(), legend.size() + 1);
    const X86Context before = ctx;
    game::widgets::Post(ctx, widget, game::widgets::kSetLabel, ours);
    ctx = before;
}

// player 1's mouse, as in the network's lobby: a click on a row opens its choices, one on a choice does it; a character
// or a handicap steps down on its "<" and up on its ">", and a click on its words only picks it
bool Mouse(X86Context& ctx, const std::vector<Entry>& listed, int pad) {
    Pad& p = g_pads[size_t(pad)];
    int row = IndexOf(listed, p.key), clicked, choice, hovered, over;
    bool right;
    if (scoreboard::TakeClick(clicked, choice, right)) {
        scoreboard::TakeHover(hovered, over);
        if (clicked < 0 || clicked >= int(listed.size())) return Close(pad), true;
        std::vector<Act> acts = Acts(listed[size_t(clicked)], pad);
        if (choice >= 0 && clicked == row && choice < int(acts.size())) {
            p.choice = choice;
            Act act = acts[size_t(choice)];
            int step = scoreboard::ClickStep();
            if (Stepped(act) && !step) return true;
            if (!Do(ctx, listed[size_t(clicked)], act, step ? step : 1)) Close(pad);
            return true;
        }
        if (p.choice >= 0 && clicked == row) return Close(pad), true;  // the row again: closed
        p = {listed[size_t(clicked)].Key(), acts.empty() ? -1 : 0};
        return true;
    }
    if (scoreboard::TakeHover(hovered, over) && hovered >= 0 && hovered < int(listed.size())) {
        if (p.choice < 0 && over < 0) p.key = listed[size_t(hovered)].Key();
        if (p.choice >= 0 && over >= 0 && hovered == row) p.choice = over;
    }
    return false;
}

void Update(X86Context& ctx) {
    g_closing.fill(false);
    if (g_told) {
        const X86Context before = ctx;
        bool answered = kernel::CallGuest(ctx, kTakeAnswer, {0});
        ctx = before;
        if (!answered) return;
        g_told = false;
    }
    std::vector<Entry> listed = Listed();
    std::vector<int> order = Order(listed);
    const int lead = Lead();
    uint32_t back = R32(Record() + kRecordBack);
    for (int pad = 0; pad < kPlaces; pad++) {
        Pad& p = g_pads[size_t(pad)];
        if (!Joined(pad) || order.empty()) {
            p = {};
            continue;
        }
        int row = pad == lead ? IndexOf(listed, p.key) : IndexOf(listed, pad);
        if (row < 0) {  // at first, or its row went: its own
            Close(pad);
            row = IndexOf(listed, pad);
            if (row < 0) row = order[0];
        }
        p.key = listed[size_t(row)].Key();
        if (pad == lead && Mouse(ctx, listed, pad)) continue;
        row = IndexOf(listed, p.key);
        if (row < 0) continue;
        std::vector<Act> acts = Acts(listed[size_t(row)], pad);
        if (p.choice < 0) {
            if (pad == lead) {  // the cursor over every row; Start and B stay the page's (B by the game itself)
                int at = int(std::find(order.begin(), order.end(), row) - order.begin());
                if (at >= int(order.size())) at = 0;
                if (Read(ctx, pad, kUp, kPressedNow | kOrAgain)) at = (std::max)(0, at - 1);
                if (Read(ctx, pad, kDown, kPressedNow | kOrAgain)) at = (std::min)(int(order.size()) - 1, at + 1);
                if (Teams() && (Read(ctx, pad, kLeft) || Read(ctx, pad, kRight))) {  // to the other box
                    int team = listed[size_t(order[size_t(at)])].team;
                    auto other = std::ranges::find_if(order, [&](int i) { return listed[size_t(i)].team != team; });
                    if (other != order.end()) at = int(other - order.begin());
                }
                p.key = listed[size_t(order[size_t(at)])].Key();
                acts = Acts(listed[size_t(order[size_t(at)])], pad);
                if (StartPressed(pad)) g_start = true;
            }
            if (!acts.empty() && Read(ctx, pad, kAccept) && !StartPressed(pad)) p.choice = 0;
            continue;
        }
        if (acts.empty()) {
            Close(pad);
            continue;
        }
        p.choice = (std::min)(p.choice, int(acts.size()) - 1);
        if (Read(ctx, pad, kUp, kPressedNow | kOrAgain)) p.choice = (std::max)(0, p.choice - 1);
        if (Read(ctx, pad, kDown, kPressedNow | kOrAgain)) p.choice = (std::min)(int(acts.size()) - 1, p.choice + 1);
        Act act = acts[size_t(p.choice)];
        const Entry e = listed[size_t(row)];
        if (Stepped(act) && Read(ctx, pad, kLeft, kPressedNow | kOrAgain)) Do(ctx, e, act, -1);
        else if (Stepped(act) && Read(ctx, pad, kRight, kPressedNow | kOrAgain)) Do(ctx, e, act, 1);
        else if (Read(ctx, pad, kAccept) && !StartPressed(pad)) {
            if (!Do(ctx, e, act, 1)) Close(pad);
        } else if ((pad == lead && Read(ctx, pad, back)) || Read(ctx, pad, kBack)) {
            Close(pad);
        }
    }
}

}  // namespace

void game::LocalLobby(X86Context& ctx, uint8_t* base, void (*page)(X86Context&, uint8_t*)) {
    uint32_t message = R32(ctx.esp + 0x10);
    if (message == kOpened) {
        g_record = R32(ctx.esp + 4) & 0xFF;
        g_page = R32(ctx.esp + 8);
        g_pads = {};
        g_told = g_start = false;
        page(ctx, base);
        const X86Context before = ctx;
        LayOutLobby(ctx, g_page);
        PutLegend(ctx);
        ctx = before;
        return;
    }
    if (message == kUpdate && InLobby()) {
        const X86Context before = ctx;
        Update(ctx);
        ctx = before;
        if (std::exchange(g_start, false)) {
            if (const char* why = WhyNot()) {
                Tell(ctx, why);
            } else {
                W32(ctx.esp + 0x10, kPressed);  // started as the page's A would
                return PressLobby(ctx, base, page);
            }
        }
        page(ctx, base);
        LayOutLobby(ctx, g_page);
        PutLegend(ctx);
        ctx = before;
        return;
    }
    // the menu's own press (its A, which the menus send without the key reader): here A opens a row's choices, and the
    // match starts by the lobby's Start above
    if (message == kPressed && InLobby()) return kernel::Return(ctx, 1, 0);
    if (message == kPressed) return PressLobby(ctx, base, page);
    page(ctx, base);
}

std::optional<scoreboard::Board> game::LocalLobbyBoard(X86Context& ctx) {
    if (!InLobby() || g_told) return {};
    scoreboard::Board board;
    board.lobby = true;
    board.teams = Teams();
    board.host = true;
    std::vector<Entry> listed = Listed();
    for (const Entry& e : listed) {
        scoreboard::Row row;
        uint32_t record = slots::kRecords + uint32_t(e.bot ? int(slots::kPeople) + e.index : e.index) * slots::kSize;
        std::string name(&G<char>(record), strnlen(&G<char>(record), e.bot ? 31 : 16));
        if (name.empty()) name = game::PanelText("Player") + " " + std::to_string(e.index + 1);
        row.name = ui::Utf8(name);
        row.character = e.bot ? bots::Character(e.index) : bots::PersonCharacter(e.index);
        row.team = e.team;
        row.bot = e.bot;
        row.own = !e.bot;
        row.key = uint16_t(e.Key());
        if (!e.bot) {
            row.pad = e.index + 1;
            row.handicap = HandicapText(Handicap(e.index));
        }
        board.rows.push_back(std::move(row));
    }
    const int lead = Lead();
    for (int pad = 0; pad < kPlaces; pad++) {
        if (!Joined(pad)) continue;
        const Pad& p = g_pads[size_t(pad)];
        int row = IndexOf(listed, p.key);
        if (row < 0) continue;
        std::vector<std::string> labels;
        for (Act act : Acts(listed[size_t(row)], pad)) labels.push_back(Label(ctx, listed[size_t(row)], act));
        if (pad == lead) {
            board.picked = row;
            board.choices = std::move(labels);
            board.choice = p.choice;
        } else {  // its cursor in its colour, and its choices while open
            board.others.push_back({row, pad + 1, std::move(labels), p.choice});
        }
    }
    return board;
}

bool game::LocalLobbyHolds(uint32_t port, uint32_t action) {
    if (g_reading || g_told || !InLobby()) return false;
    int pad = (port & 0xFFFF) == kAnyPort ? Lead() : int(port & 0xFFFF);
    if (pad < 0 || pad >= kPlaces) return false;
    if (pad != Lead()) return true;  // start and leave are player 1's
    if (g_pads[size_t(pad)].choice >= 0 || g_closing[size_t(pad)]) return true;
    // A opens a row's choices and Start starts through the lobby, which checks the teams first; B stays the page's
    return (action >= kUp && action <= kRight) || action == kAccept || action == kStart;
}

uint32_t game::LocalLobbyPort(uint32_t port) {
    if (g_reading || (port & 0xFFFF) != kAnyPort || !InLobby() || Lead() >= kPlaces) return port;
    return (port & 0xFFFF0000) | uint32_t(Lead());
}
