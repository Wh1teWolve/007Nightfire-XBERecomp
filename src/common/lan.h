#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "common/match_slots.h"

// A match over the local network. One copy of the game hosts and the others join it, each playing its own players: the
// host passes everyone's places, hits and deaths on to all. From 007 Nightfire Remastered's LAN play (MIT,
// third_party/nightfire_remastered). Any thread may call these; what they mean in the game is src/game/lan_match.cpp's.
namespace lan {

constexpr int kMostPlayers = match_slots::kAll;  // of a match, the computer's too
constexpr uint32_t kOptionsSize = 0x40;

struct Body {
    float at[3];
    float yaw;
    float pitch;   // 1 straight up
    float crouch;  // metres the eyes are lowered
    uint16_t posture;  // the host's own computer player's, 0 for a person
    uint8_t weapon;
    uint8_t alive;
};

// a person's grapple hook on its way or in the wall, told with the bodies while it is
struct Hook {
    uint8_t peer, local;
    uint8_t pad[2];
    float at[3];
};

struct Player {
    uint8_t peer;   // the copy, 0 the host
    uint8_t local;  // the player there; the host's computer players by their place in its match, from 4
    uint8_t character;
    uint8_t team;  // 1 the first
    char name[16];
};

// A map of the players' own goes by a number made from its files with this bit (game/pc_maps.h), the others by their place
// in the list. The online list takes three digits at most: there it is only that it is one.
constexpr uint32_t kOwnMap = 0x80000000, kSomeOwnMap = 999;

// how the host has set up the match
struct Rules {
    uint8_t options[kOptionsSize];  // the game's own block
    uint32_t pc_map;                // 0 none, kOwnMap
    uint32_t weapon_set;
    std::array<uint32_t, 6> weapons;  // for the sets the game keeps as Random, the last 0 but for Custom
    uint32_t radar;  // game::RadarMode
    uint32_t auto_switch;
    uint32_t gun_game;    // the mode, which the options have as Arena: 1, 2 with RetroWars's weapons, 3 with all; 4 to 6 the same of Sharpshooter
    uint32_t turn;        // Sharpshooter's seconds a weapon
    uint32_t round_mode;  // Infection 1, One in the Chamber 2, Bomb Defusal 3 (game::RoundMode), on Team Arena and Arena
    uint32_t pc_content;  // what everyone must have of it, by game::PcContent's bits
    uint32_t map_weapons;    // weapons lie about the map
    uint32_t loadouts_on;    // the players pick what they spawn with (game::LoadoutRules)
    uint32_t loadout_count;  // 1 to 5
    std::array<uint32_t, 10> loadouts;  // two weapons each, Custom's numbers; the first pair 0 for the set's own
    uint32_t random_seed;    // what Randomize gives (game/random_weapons.h) and which places have a medic box come from this
    uint32_t supplies;       // game::Supplies
};

// a match the host has started: who plays stays as it was then
struct Match {
    uint32_t number = 0;  // from 1, 0 none yet
    Rules rules{};
    std::vector<Player> players;
};

// the points as the host counts them, the players' in the match's order
struct Scores {
    float team[2];
    float player[kMostPlayers];
    // the rounds of Infection and One in the Chamber (game::RoundShare): who is infected and who is out by the
    // players' order, why the last round ended, and who stood last in it (kNobody for none)
    uint8_t round, phase, why, why_player;
    uint32_t infected, out;
    int16_t kills[kMostPlayers], deaths[kMostPlayers];  // kNotCounted: not there any more
    // Bomb Defusal's (game::BombShare): the bomb, who carries it and who works at it by the players' order
    uint8_t bomb_is, bomb_carrier, bomb_actor, bomb_act, bomb_part, bomb_site, bomb_winner, bomb_quick;
    float bomb_left, bomb_turn, bomb_at[3];
    uint8_t over;  // the match has ended for the host: 1 by points, 2 by time
};
constexpr int16_t kNotCounted = -32768;

// The modes' things, flags, dishes, blueprints, targets and GoldenEye's halves, as the host has them: theirs go for all (game/lan_match.cpp).
// By their place in the game's list of them, which every copy fills in the same order from the map.
constexpr uint16_t kNoOne = 0xFFFF;  // for a Key
constexpr size_t kMostThings = 40;
struct Thing {
    uint8_t index;  // in the game's list, below 64
    uint8_t kind, team;
    uint8_t pad;
    int16_t state;    // a target's: its health
    uint16_t holder;  // who carries or holds it, kNoOne for nobody
    uint32_t taken;   // how often it was brought home; a target's end: 1 blown up, 2 held to the end of the time
    float at[3];
};
struct Objectives {
    uint16_t target = kNoOne, assassin = kNoOne;  // Assassination's; GoldenEye's target is the one its strike is on
    std::vector<Thing> things;
};
struct Touch {  // a guest's player touches one, which only the host may act on
    uint8_t peer, local, index;  // index | kTouchDelivers: a blueprint brought to its place there
};
constexpr uint8_t kTouchDelivers = 0x40;

// The doors of a converted map and what its buttons move, as the host has them: theirs go for all (game/pc_maps.cpp). By
// their place in the game's list of doors, which every copy fills in the same order from the map.
constexpr size_t kMostDoors = 64;
struct Door {
    uint8_t index;  // below 64
    uint8_t state;  // the game's bits, kDoorBack with them when it goes back or went so last
    uint16_t phase;  // how far along its track, of 65535
};
constexpr uint8_t kDoorBack = 0x80;
struct DoorUse {  // a guest's player uses one, or presses the button it is
    uint8_t peer, local, index;
    uint8_t opens;  // it has gone that way there
};
constexpr uint8_t kNobody = 0xFF;

// The remote controlled tanks and helicopters (game/lan_vehicles.cpp), by their place in the game's list of them, which
// every copy fills in the same order from the map. The copy that drives one tells the host of it, and the host tells all
// of every one. Copies from before take no notice.
constexpr size_t kMostVehicles = 8;
struct Vehicle {
    enum State : uint8_t { Idle, Driven, Gone };
    uint8_t index;
    uint8_t state;
    uint8_t peer, local;  // its driver, kNobody for none
    uint32_t time;        // the host's clock where it was there
    float at[3];
    int16_t up[3], ahead[3];  // of 32767
    float turret_turn, turret_tilt;
};

enum class Kind : uint8_t { Hit = 1, Death, Shot, VehicleHit, Break, Plate, Bomb, Medic, Gun };
struct Event {
    uint32_t id;
    Kind kind;
    uint8_t origin;  // the copy that sent it
    uint8_t victim_peer, victim_local;
    uint8_t by_peer, by_local;  // kNobody for a fall
    uint16_t weapon;
    uint32_t time;      // the host's clock
    uint8_t data[0x40];  // a hit's record; a shot's origin, direction and sound; a vehicle's place in the list and the damage; what
                         // breaks: the match and its place in the list (game/lan_breaks.cpp), victim_ who broke it and by_ whose copy tells; a
                         // plate stood on: the match and the channel it sets (game/pc_maps.cpp); a medic box taken: the match and where,
                         // victim_ by whom (game/medic_box.cpp); a gun laid or taken in Bomb Defusal (game/bomb_guns.cpp)
};

constexpr uint32_t kGunGame = 1000;  // for a mode, which the game itself has as Arena
constexpr uint32_t kInfection = 1001, kOneInTheChamber = 1002, kSharpshooter = 1003, kBombDefusal = 1004;  // Team Arena and Arena to the game

struct About {  // a match, for who may want to join it
    uint32_t players = 0;     // people
    uint32_t mode = 0, level = 0, pc_map = 0;  // as the game's block and Rules have them, 0 not chosen yet
    uint32_t pc_content = 0;  // Rules'
    uint32_t playing = 0;
};
struct Game {  // found on the network, or with a code in the online list
    std::string host, map;  // the map's name only from the network
    About about;
    uint32_t ip = 0;
    uint16_t port = 0;
    std::string code;
};

constexpr uint16_t Key(uint8_t peer, uint8_t local) { return uint16_t(peer << 8 | local); }
constexpr uint16_t Key(const Player& p) { return Key(p.peer, p.local); }

bool On();
bool Hosting();
inline bool Guest() { return On() && !Hosting(); }
uint8_t Me();      // this copy's number
bool Connected();  // a guest: the host has answered lately
int64_t Clock();   // the host's, ms
uint32_t SessionCount();  // how many have begun here: with each the clock is another and the matches count from one again
void Host();
void Join(uint32_t ip, uint16_t port);
// the same over the internet, with a code for the others to join by (src/common/online.h)
void HostOnline(bool listed);  // where everyone finds it, and then no PC is told where this one is
void JoinOnline(const std::string& code);
bool Online();
void Leave();
// the host's say over who plays: a copy sent away, and not let back in while it hosts (online it can still come back
// with the code, as another address); a player put on the other team,
// which its copy takes on (src/game/lan_lobby.cpp)
void Kick(uint8_t peer);
void MoveTeam(uint16_t key, uint8_t team);  // team as Player has it
bool Kicked();  // a guest's: sent away, until it joins again
bool LeftOut();  // a guest's: for a while now the host has had no room for the people here
int Trip(uint8_t peer);  // ms from that copy to the host and back, -1 unknown or the host's own

void Search(bool on);
std::vector<Game> Games();  // those of the network first

// what this copy tells the others, kept up by the game each frame
// a guest's extra content (game/pc_content.h) and its own maps by their kOwnMap numbers, told to the host; and whether
// every guest has told of all of that, or of that map
void SetContent(uint32_t content, const std::vector<uint32_t>& maps);
bool GuestsHave(uint32_t content);
bool GuestsHaveMap(uint32_t map);
void SetPlayers(const std::vector<Player>& players);  // the host's computer players with its own
void SetBodies(const std::vector<std::pair<uint8_t, Body>>& bodies, const std::vector<Hook>& hooks);  // by their place here, none outside a match
void SetRules(const Rules& rules, const std::string& map);
void StartMatch(const Rules& rules);
void SetMatchTime(float played, float limit);
void SetBack();  // the host is past the last match's results, back on the pages a match is set up on
void SetScores(const Scores& scores);
void SetObjectives(const Objectives& objectives);  // the host's
void SetDoors(const std::vector<Door>& doors);  // the host's
void UseDoor(uint8_t local, uint8_t index, bool opens);  // a guest's, told until the host must have it
void SetTouches(const std::vector<Touch>& touches);  // a guest's, those of this frame
void SetVehicles(const std::vector<Vehicle>& vehicles);  // the host's all, a guest's own

// what the others told
std::vector<Player> Players();  // everyone's, in the host's order
bool HostRules(Rules& rules);   // a guest's, false until they came
Match LastMatch();
uint32_t HostBack();  // a guest's: the number of the match the host has come back from, 0 none
bool MatchTime(float& played, float& limit);
bool HostScores(Scores& scores);  // false unless they came lately
bool HostObjectives(Objectives& objectives);  // a guest's, the same
bool HostDoors(std::vector<Door>& doors, float& ago);  // a guest's, false unless they came lately; seconds since they were so
std::vector<DoorUse> DoorUses();  // the host's: what the guests' players used since it last asked, each once
std::vector<Touch> Touches();  // the host's: the guests' players touching things lately
std::vector<Vehicle> Vehicles();  // a guest's: the host's; the host's: those of the guests; none that is old news
bool HasLeft(uint8_t peer);
// where a player is drawn now: a little in the past, so that there is a later place to move towards; ago is in ms
bool Where(uint16_t key, int64_t ago, Body& body);
bool HookOf(uint16_t key, float at[3]);  // false when it is not out
int64_t Behind(uint16_t key);  // how far in the past that is, ms
void Forget(uint16_t key);

void Send(Event event);
std::vector<Event> TakeEvents();

// Text chat. What is said goes to the host, who passes it on: a team's to the copies that play for it alone, by the
// teams as they were when the match began. Copies from before chat was there take no notice of it.
constexpr size_t kMostChat = 120;  // letters
struct Said {
    Player who;
    bool team;         // to the team only
    std::string text;  // Latin-1, only letters that can be shown
};
// the letters of it that may be shown, as many as may be sent
std::string CleanChat(std::string_view text);
bool TeamsPlay();  // there are teams, in the match or the one set up
bool Say(uint8_t local, bool team, const std::string& text);  // false when it can't be, or too much was said at once
std::vector<Said> TakeSaid();  // our own too
bool TakeChatLost();           // something we said did not arrive

void TellApart(std::vector<Player>& players);  // those of one name: "Bond", then "Bond 2"

}  // namespace lan
