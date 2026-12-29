#include "game/lan_lobby.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "common/chat.h"
#include "game/bot_setup.h"
#include "common/lan.h"
#include "common/match_slots.h"
#include "common/online.h"
#include "common/scoreboard.h"
#include "common/translations.h"
#include "common/ui_atlas.h"
#include "core/log.h"
#include "game/lan_match.h"
#include "game/lan_screen.h"
#include "game/local_lobby.h"
#include "game/menu_widgets.h"
#include "game/pc_maps.h"
#include "game/random_weapons.h"
#include "game/weapon_sets.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kMainMenu = 0x40000002, kModePage = 0x4000001A, kCharacterPage = 0x40000051;
constexpr uint32_t kOptionsPage = 0x40000012, kLobbyPage = 0x40000049;

// menu records, one a player
constexpr uint32_t kRecords = 0x25F1D0, kRecordSize = 0x1D8, kRecordCount = 4;
constexpr uint32_t kRecordPage = 0x1BC;  // the page shown
constexpr uint32_t kId = 0x18;
constexpr uint32_t kTellRecord = 0x92C40;  // (record, message, a, b)
constexpr uint32_t kShowPage = 0x44;
// a page's messages
constexpr uint32_t kPressed = 0x4B, kOpened = 0x4C, kUpdate = 0x50;
constexpr uint32_t kAsk = 0x75FB0;         // (player, text, value, with a choice, alternate choice)
constexpr uint32_t kTakeAnswer = 0x761A0;  // (0): 0 while none

constexpr uint32_t kOptions = 0x26003C, kTeams = 0x20000000;
constexpr uint32_t kHumans = 0x260044, kTimeLimit = 0x260038, kNoLimit = 0xFFFFFFFF, kMinute = 60;
constexpr uint32_t kJoined = 0x245240, kJoinSize = 0x10;
constexpr uint32_t kPorts = 4;
constexpr uint32_t kNames = match_slots::kRecords, kSlotSize = match_slots::kSize, kNameSize = 16;

constexpr uint32_t kJoinPage = 0x40000019;  // the multiplayer screen: four places, each player joins one
constexpr DWORD kLostFor = 5000, kAwayFor = 500;  // ms

uint32_t g_player = 0, g_page = 0;  // the lobby's, as it was opened
std::string g_shown;                // what it shows, to fill it again when that changes
bool g_refill = false;
bool g_told = false;       // a message is up
uint32_t g_played = 0;     // the host's match last started here
DWORD g_connected = 0;     // when the host was last there
uint32_t g_minutes = 0;    // the time limit of the match last started, until it is put back
DWORD g_there = 0;         // and when a page of the session was last shown
bool g_asked = false;      // that message asks whether to leave
bool g_leave = false;      // and the answer was yes
uint32_t g_backs = 0;      // the menus of a host who is asked so on the way back out of the pages before the lobby
bool g_mapless = false;    // the host's map is not here
uint32_t g_told_map = 0;   // which was said of this one
bool g_kick_told = false;  // a guest the host sent away has been told

// What can be done to a player: one row is always picked, at first one's own; the arrows move the pick and the mouse
// picks the row it comes onto. X or the right button opens what can be done to it, A or the left button does the one
// chosen, B or X closes them. The page has none of the menu's arrows meanwhile, and while they are open none of its
// keys, through to the frame after they close.
struct Pick {
    int key = -1;      // lan::Key of the row picked, -1 none
    int choice = -1;   // -1 while what can be done is closed
};
Pick g_pick;
bool g_reading = false;   // our own reads of the keys
bool g_closing = false;   // left this frame
constexpr uint32_t kReadAction = 0x72E20, kRecordPort = 0x1CC, kRecordBack = 0x1C8;  // (port, action, state bits)
constexpr uint32_t kUp = 26, kDown = 27, kLeft = 28, kRight = 29, kAccept = 31, kX = 33, kBack = 34, kPressedNow = 4, kOrAgain = 8;

// The lobby's A turns the time limit's minutes into seconds, which the results' page needs to play again. The menus take
// them for minutes: the match after ran sixty times as long.
void PutMinutesBack() {
    uint32_t minutes = std::exchange(g_minutes, 0);
    if (minutes && R32(kTimeLimit) == minutes * kMinute) W32(kTimeLimit, minutes);
}

void Press(X86Context& ctx, uint8_t* base, void (*page)(X86Context&, uint8_t*)) {
    uint32_t minutes = R32(kTimeLimit);
    page(ctx, base);
    if (minutes != kNoLimit && R32(kTimeLimit) == minutes * kMinute) g_minutes = minutes;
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

bool Teams() { return R32(kOptions) & kTeams; }

uint32_t ShownPage(uint32_t record) {
    uint32_t page = R32(record + kRecordPage);
    return page ? R32(page + kId) : 0;
}

// the page before the one shown, 0 for none: where the back key goes
uint32_t PageBefore(uint32_t record) {
    constexpr uint32_t kPagesBefore = 0xA8, kHowMany = 0x04;  // u16
    const uint32_t pages = R32(record + kPagesBefore), count = G<uint16_t>(record + kPagesBefore + kHowMany);
    const uint32_t entry = pages && count ? R32(pages + (count - 1) * 4) : 0, page = entry ? R32(entry) : 0;
    return page ? R32(page + kId) : 0;
}

bool InLobby() { return g_page && ShownPage(kRecords + g_player * kRecordSize) == kLobbyPage; }

// with a choice, though there is none: without one it takes no key and never closes
void Tell(X86Context& ctx, const char* english) {
    g_told = true;
    kernel::CallGuest(ctx, kTakeAnswer, {0});  // one left from a message nobody waited for
    kernel::CallGuest(ctx, kAsk, {g_player, Text(english), 0, 1, 0});
}

// The back key in the lobby. A guest has no page to go back to, nor a host whose match just ended: both leave the game,
// once asked. Any other host goes back to the game's settings, as the page does by itself.
bool BackLeaves() {
    constexpr uint32_t kPagesBefore = 0xA8, kHowMany = 0x04;  // u16
    return lan::Guest() || !G<uint16_t>(kRecords + g_player * kRecordSize + kPagesBefore + kHowMany);
}

void AskToLeave(X86Context& ctx) {
    const X86Context before = ctx;
    g_told = g_asked = true;
    kernel::CallGuest(ctx, kTakeAnswer, {0});
    kernel::CallGuest(ctx, kAsk, {g_player, Text(lan::Guest() ? "Leave this game?" : "Leave and end this game for everyone?"), 0, 1, 0});
    ctx = before;
}

std::string Shown() {
    std::string all;
    for (const lan::Player& p : lan::Players()) all.append(reinterpret_cast<const char*>(&p), sizeof p);
    lan::Rules rules;
    if (lan::Guest() && lan::HostRules(rules)) all.append(reinterpret_cast<const char*>(&rules), sizeof rules);
    return all;
}

void NameOwn(const std::vector<lan::Player>& players) {
    uint8_t local = 0;
    for (uint32_t port = 0; port < kPorts; port++) {
        if (!G<uint8_t>(kJoined + port * kJoinSize)) continue;
        for (const lan::Player& p : players) {
            if (lan::Key(p) != lan::Key(lan::Me(), local)) continue;
            std::memcpy(&G<char>(kNames + port * kSlotSize), p.name, kNameSize);
        }
        local++;
    }
}

// the page is the game's for who plays here; everyone is listed over it (LanLobbyBoard)
void Fill(X86Context& ctx, uint8_t* base, void (*page)(X86Context&, uint8_t*)) {
    std::vector<lan::Player> players = lan::Players();
    const X86Context before = ctx;
    lan::Rules rules;
    if (lan::Guest() && lan::HostRules(rules)) {
        bool taken = game::TakeLanRules(rules);  // nor is it before the host has chosen a map
        // told by the lobby's next update: asked while the page opens, the message lost its keys to it and never closed
        // once for a map: the page opens anew as the message closes
        const bool missing = !taken && rules.pc_map && !game::PcMapHere(rules.pc_map);
        g_mapless = missing && g_told_map != rules.pc_map;
        if (!missing) g_told_map = 0;
        game::ShowLanBots(players);
    }
    ctx = before;
    g_shown = Shown();
    NameOwn(players);
    page(ctx, base);
}

const char* WhyNot() {
    size_t everyone = 0, first = 0;
    for (const lan::Player& p : lan::Players()) {
        everyone++;
        first += p.team == 1;
    }
    if (everyone < 2) return "Waiting for another player to join.";
    return Teams() && (!first || first == everyone) ? "Both teams need a player." : nullptr;
}

bool StartAsHost(X86Context& ctx) {
    if (const char* why = WhyNot()) {
        Tell(ctx, why);
        return false;
    }
    lan::Rules rules = game::LanRules();
    rules.weapons = game::PickMatchWeapons(ctx);
    rules.random_seed = game::NewRandomSeed();
    lan::StartMatch(rules);
    game::SetUpLanMatch(lan::LastMatch());
    return true;
}

// the host has started a match with us in it
bool StartAsGuest() {
    lan::Match match = lan::LastMatch();
    if (match.number < g_played) g_played = 0;  // the host left and hosts anew, counting from the start
    bool with_us = false;
    for (const lan::Player& p : match.players) with_us |= p.peer == lan::Me();
    if (match.number == g_played || !with_us) return false;
    g_played = match.number;
    if (!game::TakeLanRules(match.rules)) return false;
    game::SetUpLanMatch(match);
    return true;
}

// the host's, for the others to join by
uint32_t CodeNote() {
    constexpr uint32_t kSize = 64;
    static const uint32_t at = mem::AllocSystem(kSize);
    std::string note = lan::Hosting() && lan::Online() ? game::GameText("Code:") + " " + online::Code() : " ";
    std::snprintf(&G<char>(at), kSize, "%s", note.c_str());
    return at;
}

void ToMainMenu(X86Context& ctx) {
    const X86Context before = ctx;
    kernel::CallGuest(ctx, kTellRecord, {kRecords + g_player * kRecordSize, kShowPage, kMainMenu, 0});
    ctx = before;
}

// After a match its pages are made anew, and a guest, whose menus skip the host's pages, could see one that was never put
// away drawn over the one shown: the options' wheel over the choice of the character. Whatever is not shown goes.
void PutAwayOthers() {
    constexpr uint32_t kPages = 0x98, kPagesLink = 0xA4, kNextPage = 0xA4, kState = 0x78, kHidden = 0x7A;
    constexpr uint32_t kLeavingPage = 0x1C0, kPageUnder = 0x1C4;
    if (!lan::Guest()) return;
    for (uint32_t i = 0; i < kRecordCount; i++) {
        const uint32_t record = kRecords + i * kRecordSize, shown = R32(record + kRecordPage);
        const uint32_t id = shown ? R32(shown + kId) : 0;
        if (id != kJoinPage && id != kCharacterPage && id != kLobbyPage) continue;
        uint32_t page = R32(record + kPages);
        if (page) page -= R32(record + kPagesLink) * 4;
        for (int n = 0; page && n < 200; n++) {
            const uint32_t which = R32(page + kId);
            const bool hosts = which == kOptionsPage || which == kModePage;
            const bool kept = page == shown || (!hosts && (page == R32(record + kLeavingPage) || page == R32(record + kPageUnder)));
            if (!kept && !G<uint8_t>(page + kHidden)) {
                LOGR("lan: page %08X was still drawn under %08X", which, id);
                G<uint8_t>(page + kHidden) = 1;
                G<uint16_t>(page + kState) = 0;
            }
            const uint32_t next = R32(page + kNextPage);
            page = next ? next - kNextPage : 0;
        }
    }
}

// the session ends on the pages it is begun from
bool Away() {
    bool away = true;
    for (uint32_t i = 0; i < kRecordCount; i++) {
        uint32_t id = ShownPage(kRecords + i * kRecordSize);
        away &= !id || id == kMainMenu || id == game::kLanPage;
    }
    if (!away) g_there = GetTickCount();
    return GetTickCount() - g_there > kAwayFor;
}

// the host is past the results: a guest still on them goes along to the lobby (FollowHost)
void TellBack() {
    constexpr DWORD kSettled = 500;  // ms: the pages are made anew after a match
    static DWORD since = 0;
    const uint32_t id = ShownPage(kRecords + g_player * kRecordSize);
    if (id != kModePage && id != kOptionsPage && id != kCharacterPage && id != kLobbyPage) since = 0;
    else if (!since) since = GetTickCount() | 1;
    else if (GetTickCount() - since > kSettled) lan::SetBack();
}

void ResultsToLobby(X86Context& ctx, uint32_t record) {
    constexpr uint32_t kLeaveResults = 0x7EB30, kForgetBack = 1;
    kernel::CallGuest(ctx, kLeaveResults, {});
    kernel::CallGuest(ctx, kTellRecord, {record, kShowPage, kLobbyPage, kForgetBack});
}

void FollowHost(X86Context& ctx) {
    constexpr uint32_t kResultsPage = 0x40000033;
    constexpr DWORD kSeen = 700;  // ms the page is up before
    static DWORD since = 0;
    uint32_t record = kRecords;
    while (record < kRecords + kRecordCount * kRecordSize && ShownPage(record) != kResultsPage) record += kRecordSize;
    if (record == kRecords + kRecordCount * kRecordSize) {
        since = 0;
    } else if (!since) {
        since = GetTickCount() | 1;
    } else if (GetTickCount() - since > kSeen && game::LanHostBack()) {
        LOGR("lan: to the lobby with the host");
        since = 0;
        const X86Context before = ctx;
        ResultsToLobby(ctx, record);
        ctx = before;
    }
}

}  // namespace

// a guest's A starts nothing, as the lobby says it does
void game::PutLanNote(X86Context& ctx, uint32_t record, uint32_t page) {
    using namespace game::widgets;
    constexpr uint32_t kNoteId = 0x10000A51, kPageWidgets = 0x94, kPageLink = 0xA0;
    constexpr Place kNoteAt = {50, 441, 540, 21, 26};  // below the buttons, whose words are longer in some languages
    uint32_t widget = R32(page + kPageWidgets);
    if (widget) widget -= R32(page + kPageLink) * 4;
    while (widget && R32(widget + kId) != kNoteId) widget = R32(widget);
    uint32_t note = lan::Guest() && R32(page + kId) == kLobbyPage ? Text("Waiting for the host...") : CodeNote();
    if (widget) {
        Post(ctx, widget, kSetLabel, note);
    } else if (R32(page + kPageWidgets) && G<char>(note)) {  // the first on a page would be its root
        MakeText(ctx, record, kNoteId, kNoteAt, note, true);
    }
}

namespace {

std::vector<lan::Player> Listed() {  // the people first, then the bots, as the board has them
    std::vector<lan::Player> all = lan::Players(), listed;
    for (bool bots : {false, true})
        for (const lan::Player& p : all)
            if ((p.local >= match_slots::kPeople) == bots) listed.push_back(p);
    return listed;
}

// the host's over anyone, anyone's over who it hears
enum class Act { OtherTeam, RemoveBot, Kick, Mute };
std::vector<std::pair<Act, std::string>> Acts(const lan::Player& p) {
    std::vector<std::pair<Act, std::string>> acts;
    bool host = lan::Hosting(), bot = p.local >= match_slots::kPeople, other = p.peer != lan::Me();
    if (host && Teams()) acts.push_back({Act::OtherTeam, game::PanelText(p.team == 1 ? "Move to Phoenix" : "Move to MI6")});
    if (host && bot && !other) acts.push_back({Act::RemoveBot, game::PanelText("Remove bot")});
    if (!bot && other) acts.push_back({Act::Mute, game::PanelText(chat::Muted(lan::Key(p)) ? "Unmute" : "Mute")});
    if (host && !bot && other) acts.push_back({Act::Kick, game::PanelText("Kick")});
    return acts;
}

int IndexOf(const std::vector<lan::Player>& listed, int key) {
    for (size_t i = 0; i < listed.size(); i++)
        if (lan::Key(listed[i]) == key) return int(i);
    return -1;
}

std::vector<int> Order(const std::vector<lan::Player>& listed) {  // as drawn: MI6's box, then Phoenix's
    std::vector<int> order;
    for (int team : Teams() ? std::vector<int>{1, 0} : std::vector<int>{-1})
        for (int i = 0; i < int(listed.size()); i++)
            if (team < 0 || listed[i].team == team) order.push_back(i);
    return order;
}

void Do(X86Context& ctx, const lan::Player& p, Act act) {
    if (act == Act::Kick) return lan::Kick(p.peer);
    if (act == Act::Mute) return chat::Mute(lan::Key(p), !chat::Muted(lan::Key(p)));
    if (act == Act::RemoveBot) {
        const X86Context before = ctx;
        game::bots::Remove(ctx, p.local - match_slots::kPeople);
        ctx = before;
        return;
    }
    uint8_t team = p.team == 1 ? 0 : 1;
    LOGR("lan: %.16s to team %u", p.name, team);
    if (p.peer == lan::Me()) return game::SetLanTeam(p.local, team);
    lan::MoveTeam(lan::Key(p), team);
}

bool Read(X86Context& ctx, uint32_t action, uint32_t state = kPressedNow) {
    const X86Context before = ctx;
    uint32_t record = kRecords + g_player * kRecordSize;
    g_reading = true;
    bool on = kernel::CallGuest(ctx, kReadAction, {G<uint16_t>(record + kRecordPort), action, state}) & 0xFFFF;
    g_reading = false;
    ctx = before;
    return on;
}

void Close() {
    if (g_pick.choice >= 0) g_closing = true;
    g_pick.choice = -1;
}

int OwnRow(const std::vector<lan::Player>& listed, const std::vector<int>& order) {
    for (int i : order)
        if (listed[i].peer == lan::Me() && listed[i].local == 0) return i;
    return order.empty() ? -1 : order[0];
}

void HostPicks(X86Context& ctx) {
    std::vector<lan::Player> listed = Listed();
    std::vector<int> order = Order(listed);
    int row = IndexOf(listed, g_pick.key);
    const uint32_t back = R32(kRecords + g_player * kRecordSize + kRecordBack);
    const bool leaves = !g_told && !chat::Typing() && g_pick.choice < 0 && BackLeaves();
    if (leaves && (Read(ctx, back) || Read(ctx, kBack))) return AskToLeave(ctx);  // also with nobody listed yet
    if (order.empty()) return Close(), void(g_pick.key = -1);
    if (row < 0) {
        Close();
        row = OwnRow(listed, order);
        g_pick.key = lan::Key(listed[row]);
    }
    if (g_told || chat::Typing()) return Close();
    int clicked, choice, hovered, over;
    bool right;
    if (scoreboard::TakeClick(clicked, choice, right)) {
        scoreboard::TakeHover(hovered, over);
        if (clicked < 0 || clicked >= int(listed.size())) return Close();
        auto acts = Acts(listed[clicked]);
        if (choice >= 0 && clicked == row && choice < int(acts.size())) {
            Do(ctx, listed[clicked], acts[choice].first);
            return Close();
        }
        if (g_pick.choice >= 0 && !right) return Close();  // beside the choices
        g_pick = {lan::Key(listed[clicked]), right && !acts.empty() ? 0 : -1};
        return;
    }
    if (scoreboard::TakeHover(hovered, over) && hovered >= 0 && hovered < int(listed.size())) {
        if (g_pick.choice < 0 && over < 0) g_pick.key = lan::Key(listed[hovered]);
        if (g_pick.choice >= 0 && over >= 0 && hovered == row) g_pick.choice = over;
        row = IndexOf(listed, g_pick.key);
    }
    auto acts = Acts(listed[row]);
    if (g_pick.choice < 0) {  // A stays the page's: start
        int at = int(std::find(order.begin(), order.end(), row) - order.begin());
        if (Read(ctx, kUp, kPressedNow | kOrAgain)) at = (std::max)(0, at - 1);
        if (Read(ctx, kDown, kPressedNow | kOrAgain)) at = (std::min)(int(order.size()) - 1, at + 1);
        if (Teams() && (Read(ctx, kLeft) || Read(ctx, kRight))) {  // to the other box
            auto other = std::ranges::find_if(order, [&](int i) { return listed[i].team != listed[order[at]].team; });
            if (other != order.end()) at = int(other - order.begin());
        }
        g_pick.key = lan::Key(listed[order[at]]);
        if (Read(ctx, kX) && !Acts(listed[order[at]]).empty()) g_pick.choice = 0;
        return;
    }
    if (Read(ctx, kUp, kPressedNow | kOrAgain)) g_pick.choice = (std::max)(0, g_pick.choice - 1);
    if (Read(ctx, kDown, kPressedNow | kOrAgain)) g_pick.choice = (std::min)(int(acts.size()) - 1, g_pick.choice + 1);
    if (Read(ctx, kAccept) && g_pick.choice < int(acts.size())) {
        Do(ctx, listed[row], acts[g_pick.choice].first);
        Close();
    } else if (Read(ctx, back) || Read(ctx, kBack) || Read(ctx, kX)) {
        Close();
    }
}

}  // namespace

bool game::LobbyOffers() {
    if (!lan::On()) return LocalLobbyOffers();
    if (g_told || !InLobby()) return false;
    std::vector<lan::Player> listed = Listed();
    int row = IndexOf(listed, g_pick.key);
    return row >= 0 && !Acts(listed[row]).empty();
}

bool game::LanLobbyAsks() { return g_asked; }

// The session is there from the network page on: the back key from the first page after it would end it unasked.
bool game::HostKeepsGame(X86Context& ctx, uint32_t record) {
    if (!lan::Hosting() || PageBefore(record) != kLanPage) return false;
    if (g_told) return true;
    g_player = (record - kRecords) / kRecordSize;
    g_backs = record;
    AskToLeave(ctx);
    return true;
}

bool game::LanLobbyHolds(uint32_t port, uint32_t action) {
    if (g_reading || !lan::On() || g_told || chat::Typing() || !InLobby()) return false;
    constexpr uint16_t kAnyPort = 0xFFFF;  // the menus then ask each one
    const uint16_t own = G<uint16_t>(kRecords + g_player * kRecordSize + kRecordPort);
    if (own != kAnyPort && (port & 0xFFFF) != own) return false;  // another player's
    if (g_pick.choice >= 0 || g_closing) return true;
    if (BackLeaves() && (action == kBack || action == R32(kRecords + g_player * kRecordSize + kRecordBack))) return true;
    return g_pick.key >= 0 && action >= kUp && action <= kRight;
}

std::optional<scoreboard::Board> game::LanLobbyBoard() {
    if (!lan::On() || g_told || !InLobby()) return {};
    scoreboard::Board board;
    board.lobby = true;
    board.teams = Teams();
    board.host = true;
    std::vector<lan::Player> listed = Listed();
    for (const lan::Player& p : listed) {
        bool bot = p.local >= match_slots::kPeople;
        scoreboard::Row row;
        row.name = ui::Utf8({p.name, strnlen(p.name, sizeof p.name)});
        row.character = p.character;
        row.team = p.team == 1;
        row.bot = bot;
        row.own = !bot && p.peer == lan::Me();
        row.key = lan::Key(p);
        row.muted = !bot && chat::Muted(row.key);
        if (int trip = bot ? -1 : lan::Trip(p.peer); trip >= 0)  // copies over the network, as a phone's signal
            row.bars = trip < 60 ? 4 : trip < 120 ? 3 : trip < 200 ? 2 : 1;
        board.rows.push_back(std::move(row));
    }
    board.picked = IndexOf(listed, g_pick.key);
    if (board.picked >= 0) {
        for (auto& [act, label] : Acts(listed[board.picked])) board.choices.push_back(label);
        board.choice = g_pick.choice;
    }
    return board;
}

void game::PressLobby(X86Context& ctx, uint8_t* base, void (*page)(X86Context&, uint8_t*)) { Press(ctx, base, page); }

// the page's own boxes stay, under our rows (scoreboard.cpp's DrawLobby): cut short for the chat's box under them, and
// for everyone for themselves the left one goes across both. Their own rows, faces and bots' bar go. Again on each
// update, as the game shows its widgets again as it fills them.
void game::LayOutLobby(X86Context& ctx, uint32_t page) {
    constexpr uint32_t kFirstChild = 0x94, kChildLink = 0xA0, kRect = 0x70, kClass = 0x7B, kRegion = 13;
    constexpr int kTop = 162, kBottom = 412, kTitles = 171, kMiddle = 320, kAcross = 273;  // the right box is 273 on
    const X86Context before = ctx;
    const bool teams = Teams();
    const int cut = int(scoreboard::LobbyChatCut());
    uint32_t first = page ? R32(page + kFirstChild) : 0;
    for (uint32_t w = first ? first - R32(page + kChildLink) * 4 : 0; w; w = R32(w)) {
        int16_t x = G<int16_t>(w + kRect), y = G<int16_t>(w + kRect + 2);
        int16_t& wide = G<int16_t>(w + kRect + 4);
        int16_t& high = G<int16_t>(w + kRect + 6);
        if (G<uint8_t>(w + kClass) == kRegion || y < kTop || y + high > kBottom) continue;
        bool frame = y < kTitles, right = x > kMiddle;
        if (frame && high > 100) high = int16_t((y < 166 ? 411 : 409) - y - cut);  // the outline or the box itself
        if (frame && !right) wide = int16_t(teams ? (wide > 300 ? wide - kAcross : wide) : (wide < 300 ? wide + kAcross : wide));
        // the titles and the boxes' fill are ours (scoreboard.cpp's DrawLobby), lighter, for the dancer behind
        bool fill = high > 100;  // the box and its framed backing
        bool shown = frame && (teams || !right) && high != 16 && !fill;
        game::widgets::Post(ctx, w, game::widgets::kSetFlags, shown ? game::widgets::kStill : game::widgets::kAway);
    }
    ctx = before;
}

void game::LanLobby(X86Context& ctx, uint8_t* base, void (*page)(X86Context&, uint8_t*)) {
    uint32_t message = R32(ctx.esp + 0x10);
    if (message == kOpened) PutMinutesBack();
    if (!lan::On()) return LocalLobby(ctx, base, page);  // a match of this PC's own: local_lobby.cpp
    const X86Context before = ctx;
    if (message == kOpened) {
        g_refill = true;  // once it is shown
        g_player = R32(ctx.esp + 4) & 0xFF;
        g_page = R32(ctx.esp + 8);
        Fill(ctx, base, page);
        return LayOutLobby(ctx, g_page);
    }
    if (message == kUpdate) {
        if (const uint32_t answer = g_told ? kernel::CallGuest(ctx, kTakeAnswer, {0}) : 0) {
            constexpr uint32_t kAnswerYes = 3;
            g_told = false;
            g_leave = std::exchange(g_asked, false) && answer == kAnswerYes;
        }
        ctx = before;
        if (g_mapless && !g_told && InLobby()) {
            g_mapless = false;
            if (lan::Rules rules; lan::HostRules(rules)) g_told_map = rules.pc_map;
            Tell(ctx, g_told_map & lan::kOwnMap ? "The host's custom map is not here, or its files are not the same."
                                                : "You are missing the PC maps. Add the PC version's files to play them.");
            ctx = before;
        }
        HostPicks(ctx);
        ctx = before;
        g_refill |= Shown() != g_shown;
        if (lan::Guest() && StartAsGuest()) W32(ctx.esp + 0x10, kPressed);
    }
    if (message == kPressed && lan::Guest()) return kernel::Return(ctx, 1, 0);
    if (message == kPressed) {
        bool starts = StartAsHost(ctx);
        ctx = before;
        if (!starts) return kernel::Return(ctx, 1, 0);
    }
    if (R32(ctx.esp + 0x10) == kPressed) return Press(ctx, base, page);
    page(ctx, base);
    if (message == kUpdate) LayOutLobby(ctx, g_page);
}

void game::LanLobbyFrame(X86Context& ctx) {
    for (uint32_t i = 0; g_minutes && i < kRecordCount; i++) {
        uint32_t page = R32(kRecords + i * kRecordSize + kRecordPage);
        if (page && (R32(page + kId) == kModePage || R32(page + kId) == kOptionsPage)) PutMinutesBack();
    }
    if (!lan::On()) {
        g_page = 0;
        g_told = g_asked = g_leave = false;
        g_backs = 0;
        g_told_map = 0;
        g_played = 0;
        g_connected = 0;
        g_there = GetTickCount();
        return;
    }
    if (LanMatchOn()) {  // begun with a message up, which went with the pages unanswered
        g_told = g_asked = g_leave = false;
        g_backs = 0;
        return;
    }
    if (LanJoining()) {
        g_there = GetTickCount();
        return;
    }
    if (g_backs && g_asked) {
        constexpr uint32_t kAnswerYes = 3, kGoBack = 0x5F;
        const X86Context before = ctx;
        if (const uint32_t answer = kernel::CallGuest(ctx, kTakeAnswer, {0})) {
            const uint32_t record = std::exchange(g_backs, 0);
            g_told = g_asked = false;
            if (answer == kAnswerYes) {
                LOGR("lan: the host went back and ended the game");
                lan::Leave();
                kernel::CallGuest(ctx, kTellRecord, {record, kGoBack, 0, 0});
            }
        }
        ctx = before;
        if (!lan::On()) return;
    }
    if (std::exchange(g_leave, false)) {
        LOGR("lan: left from the lobby");
        lan::Leave();
        return ToMainMenu(ctx);
    }
    if (Away()) return lan::Leave();
    PutAwayOthers();
    if (lan::Hosting()) TellBack();
    else FollowHost(ctx);
    g_closing = false;
    if (!InLobby()) g_pick = {};
    if (bool full = !lan::Kicked() && lan::LeftOut(); full || lan::Kicked()) {  // told on the lobby, and gone once that is answered
        if (!g_kick_told && InLobby() && !g_told) {
            const X86Context before = ctx;
            Tell(ctx, full ? "That game is full." : "The host removed you from the game.");
            ctx = before;
            g_kick_told = true;
        }
        if (g_kick_told && g_told) return;
        g_kick_told = false;
        lan::Leave();
        return ToMainMenu(ctx);
    }
    DWORD now = GetTickCount();
    if (lan::Connected() || !g_connected) g_connected = now;
    if (now - g_connected > kLostFor) {
        LOGR("lan: the host is gone");
        lan::Leave();
        return ToMainMenu(ctx);
    }
    if (!g_refill || !InLobby()) return;
    g_refill = false;
    const X86Context before = ctx;
    PutLanNote(ctx, kRecords + g_player * kRecordSize, g_page);
    kernel::CallGuest(ctx, 0x891E0, {g_player, g_page, kLobbyPage, kOpened, 0, 0});
    ctx = before;
}

uint32_t game::LanPage(uint32_t id) {
    if (!lan::Guest()) return id;
    lan::Rules rules;
    if (id == kModePage && lan::HostRules(rules)) TakeLanRules(rules);  // that page asks for a team too, if there are
    return id == kModePage ? kCharacterPage : id == kOptionsPage ? kLobbyPage : id;
}

// the results' page after a match, cdecl (player, page, id, message, a, b). Its Y plays the match again at once, which
// for a session is the lobby's to start. Its A goes back to the scenario page, which a guest sees as the character page
// with the host's options page over it (its rows and legend drawn on the agents): a guest goes back to the lobby too.
X86_EXTERN_FUNC(__imp__sub_0008BDD0);
X86_FUNC(sub_0008BDD0) {
    constexpr uint32_t kAgain = 0x5D;
    uint32_t message = R32(ctx.esp + 0x10);
    bool to_lobby = message == kAgain || (message == kPressed && lan::Guest());
    if (!lan::On() || !to_lobby) return __imp__sub_0008BDD0(ctx, base);
    uint32_t record = kRecords + (R32(ctx.esp + 4) & 0xFF) * kRecordSize;
    const X86Context before = ctx;
    ResultsToLobby(ctx, record);
    ctx = before;
    kernel::Return(ctx, 1, 0);
}

// the options page before it, cdecl (player, page, id, message, a, b). Its A wants enough players and both teams, which
// are still to come here: the lobby asks for them.
X86_EXTERN_FUNC(__imp__sub_00088EA0);
X86_FUNC(sub_00088EA0) {
    if (!lan::Hosting() || R32(ctx.esp + 0x10) != kPressed) return __imp__sub_00088EA0(ctx, base);
    constexpr uint32_t kCountBots = 0x75DD0;                      // puts those set up together
    constexpr uint32_t kTell = 0x72630, kAskRow = 0x40;           // (widget, message, a, b)
    uint32_t record = kRecords + (R32(ctx.esp + 4) & 0xFF) * kRecordSize;
    const X86Context before = ctx;
    bool goes_on = !(kernel::CallGuest(ctx, kTell, {R32(ctx.esp + 8), kAskRow, 0, 0}) & 0xFF);  // the first row
    ctx = before;
    if (!goes_on) return __imp__sub_00088EA0(ctx, base);
    kernel::CallGuest(ctx, kCountBots, {});
    uint32_t humans = 0;
    for (uint32_t port = 0; port < kPorts; port++) humans += G<uint8_t>(kJoined + port * kJoinSize) != 0;
    W32(kHumans, humans);
    kernel::CallGuest(ctx, kTellRecord, {record, kShowPage, kLobbyPage, 0});
    ctx = before;
    kernel::Return(ctx, 1, 0);
}
