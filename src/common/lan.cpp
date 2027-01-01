// The network side of a LAN match, over the internet too (online.h): one UDP socket and its thread. Places go 30 times
// a second and may be lost, and so may shots; hits and deaths are sent again until they are acknowledged. Each place carries the
// host's clock, which the guests keep from pings, and each player is drawn as far in the past as their packets need to
// arrive in time.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>

#include "common/lan.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <thread>

#include "common/online.h"
#include "common/options.h"
#include "core/log.h"

#pragma comment(lib, "iphlpapi.lib")

namespace {

using namespace lan;

constexpr uint32_t kMagic = 0x544C464E;  // NFLT: NFL and the version: copies of another do not meet
constexpr uint16_t kPort = 27788;
constexpr int64_t kThingsEvery = 50, kTouchKept = 250, kHookKept = 400;  // ms
constexpr int64_t kDoorsEvery = 50, kDoorsAtRest = 400, kDoorsLate = 1500, kUseTold = 1500;  // ms
constexpr size_t kMostUses = 16;
constexpr int64_t kVehiclesEvery = 33, kVehicleKept = 600;  // ms
constexpr int64_t kBodiesEvery = 33, kListsEvery = 400, kPingEvery = 500, kHelloEvery = 500, kQueryEvery = 1000;  // ms
constexpr int64_t kGone = 5000, kHostQuiet = 2500, kGameGone = 3500;
constexpr int64_t kResend = 120, kResendOnline = 250, kGiveUp = 4800;  // less than until a copy is gone
constexpr float kLeastDelay = 60, kMostDelay = 350;
constexpr int64_t kMostGuess = 250;  // past the newest place
constexpr size_t kKeptPlaces = 32;
constexpr int kMostPeers = match_slots::kMostHumans - 1;
constexpr uint32_t kMostSeen = 4096;
constexpr size_t kMostPacket = 1400;
// what others send may be anything: no more of it is kept or passed on than a match can need
constexpr uint8_t kFirstComputer = match_slots::kPeople, kLocals = match_slots::kAll;  // a copy's places: its people's, then the host's computer players'
constexpr uint8_t kCharacters = 0x1D + 2 + 3 + 6 + 2, kLastNumber = 250;  // the game's, Q and Zoe, RetroWars's, then
// the mission characters, and Drake and Zoe in their suits (game/pc_fighters.cpp)
constexpr float kFar = 5000;  // metres
constexpr size_t kMostArrived = 2048, kMostWaiting = 4096, kMostTracks = 64, kMostGames = 32;
constexpr double kPacketsEachSecond = 1200, kEventsEachSecond = 300, kShotsEachSecond = 400;
constexpr double kChatEachSecond = 1, kChatAtOnce = 4;  // of one copy's
constexpr double kPassedEachSecond = 8, kPassedAtOnce = 24;  // of all the others', from the host
constexpr size_t kMostChatWaiting = 8, kMostSaid = 64;

enum class Type : uint8_t { Hello = 1, Welcome, Bodies, Ping, Pong, Players, Lobby, Match, Event, Ack, Query, Answer, Bye, Chat, ChatAck, Kick, Things, Touches, Doors, DoorUses, Vehicles };

struct Header {
    uint32_t magic;
    Type type;
    uint8_t peer, count, pad;
    uint32_t time;
};
struct Entry {
    uint8_t peer, local;
    uint16_t pad;
    uint32_t time;
    Body body;
};
// said by a player, numbered by the copy it comes from here: the one who said it, or the host
struct ChatLine {
    uint32_t series;  // of the sender's session
    uint32_t number;  // from 1
    uint8_t peer, local, team, size;
    char text[kMostChat];
};
struct ChatAck {
    uint32_t series, number;
};
struct Answer {
    char host[24];
    char map[32];
    uint32_t players;
    About about;  // copies from before 2026-12-14 leave it out
};
struct ThingsHead {
    uint32_t match;
    uint16_t target, assassin;
};
struct UseTold {
    uint32_t match, number;  // from 1, in the order they were done
    DoorUse use;
};
struct VehiclesHead {
    uint32_t match;
};
struct MatchHead {
    uint32_t number;
    float played, limit;
    Scores scores;
    Rules rules;
};

int64_t Now() {
    using namespace std::chrono;
    static const steady_clock::time_point start = steady_clock::now();
    return duration_cast<milliseconds>(steady_clock::now() - start).count();
}

struct Place {
    int64_t time;
    Body body;
};
struct Track {
    std::deque<Place> places;
    float lag = 50, jitter = 15;
    float delay = 100;
};
// so many a second, twice that at once unless told
class Allowance {
public:
    explicit Allowance(double each_second, double at_once = 0)
        : rate_(each_second), most_(at_once > 0 ? at_once : 2 * each_second), left_(most_) {}
    bool Take() {
        int64_t now = Now();
        left_ = std::min(most_, left_ + double(now - last_) * rate_ / 1000);
        last_ = now;
        if (left_ < 1) return false;
        left_--;
        return true;
    }

private:
    double rate_, most_, left_;
    int64_t last_ = Now();
};
// what was said on its way to one copy, a line at a time so that they come in order and once
struct ChatWay {
    std::deque<ChatLine> out;
    int64_t next = 0, until = 0;  // of the first
    uint32_t series = 0, taken = 0;  // what came from there last
    Allowance allowed{kChatEachSecond, kChatAtOnce};
};
struct Peer {
    sockaddr_in address{};
    Allowance packets{kPacketsEachSecond}, events{kEventsEachSecond}, shots{kShotsEachSecond};
    ChatWay chat;
    int64_t heard = 0;
    std::vector<Player> players;
    int trip = -1;  // ms there and back, as the guest last measured it, -1 not yet
    uint32_t content = 0;  // its extra content, 0 until it tells
    std::vector<uint32_t> maps;  // and its own maps
    uint32_t uses = 0;     // the last door use taken from it
};
struct Unacknowledged {
    Event event;
    sockaddr_in to;
    int64_t next, until;
};

std::atomic<uint32_t> g_content = 0;  // this copy's extra content
std::vector<uint32_t> g_maps;         // and its own maps, under g_lock

// all of a session, under g_lock
struct Session {
    SOCKET socket = INVALID_SOCKET;
    sockaddr_in host{};
    int64_t host_heard = 0;
    std::string map;
    Rules rules{};
    Scores scores{};
    Objectives objectives;
    int64_t objectives_heard = -kGone, objectives_heard_time = 0;
    std::vector<Touch> touches;                         // a guest's, to send
    std::vector<std::pair<Touch, int64_t>> touched;     // the host's, and when heard
    std::vector<Door> doors;
    int64_t doors_moved = 0;                            // the host's: when they last did
    int64_t doors_heard = -kGone, doors_time = 0;       // a guest's
    std::vector<DoorUse> used;                          // the host's, not asked for yet
    std::deque<std::pair<UseTold, int64_t>> uses;       // a guest's, and until when it tells them
    uint32_t next_use = 0;
    std::vector<Vehicle> vehicles;                      // to send
    struct HeardVehicle {
        Vehicle vehicle;
        uint8_t from;
        uint32_t match;
        int64_t when;
    };
    std::vector<HeardVehicle> heard_vehicles;
    bool has_rules = false;
    std::vector<Player> mine, everyone;
    std::vector<std::pair<uint8_t, Body>> bodies;
    std::vector<Hook> hooks;                            // this copy's
    std::vector<std::pair<Hook, int64_t>> heard_hooks;  // and when
    std::map<uint8_t, Peer> peers;  // the host's
    std::set<uint8_t> left;
    std::map<uint16_t, Entry> latest;  // the host's, to pass on
    std::map<uint16_t, Track> tracks;
    Match match;
    float played = 0, limit = 0;
    uint32_t back = 0;  // the match the host has come back from
    int64_t match_heard = -kGone;
    std::vector<Event> arrived;
    std::set<uint32_t> seen;
    std::deque<uint32_t> seen_order;
    std::vector<Unacknowledged> waiting;
    uint32_t next_event = 0;
    ChatWay chat;  // a guest's, with the host
    Allowance own_chat{kChatEachSecond, kChatAtOnce};
    uint32_t chat_series = 0, next_chat = 0;
    std::vector<Said> said;
    bool chat_lost = false;
    bool tell_now = false;
    std::map<uint16_t, uint8_t> moves;          // the host's: players it has put on the other team, until they say so too
    std::vector<sockaddr_in> removed;           // the host's: copies it sent away, not let back in
    int trip = -1;                              // a guest's to the host, ms
    std::map<uint8_t, int> trips;               // a guest's: each copy's to the host, as the host passed them on
};
std::mutex g_lock;
Session g_session;
std::thread g_thread;
std::atomic<bool> g_on{false}, g_hosting{false}, g_online{false}, g_quit{false};
std::atomic<int> g_me{-1};
std::atomic<uint32_t> g_sessions{0};
std::atomic<int64_t> g_ahead{0};  // the host's clock over ours
std::atomic<bool> g_kicked{false};  // a guest's: the host sent it away

struct Finder {
    std::atomic<bool> quit{false};
    std::thread thread;
    std::mutex lock;
    std::vector<std::pair<Game, int64_t>> games;  // and when last heard
};
Finder g_finder;

bool StartSockets() {
    static const bool started = [] {
        WSADATA data;
        return WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }();
    return started;
}

// on this network: a home's address, or one that a network of this PC reaches without a router, as a VPN's
bool Nearby(const sockaddr_in& a) {
    uint32_t ip = ntohl(a.sin_addr.s_addr);
    if (ip >> 24 == 10 || ip >> 24 == 127 || ip >> 20 == 0xAC1 || ip >> 16 == 0xC0A8 || ip >> 16 == 0xA9FE || ip >> 22 == 0x191)
        return true;
    static std::mutex lock;
    static std::map<uint32_t, std::pair<bool, int64_t>> known;  // asking Windows for each packet would take long
    std::lock_guard hold(lock);
    constexpr int64_t kKeep = 30000;
    if (auto found = known.find(ip); found != known.end() && Now() - found->second.second < kKeep) return found->second.first;
    constexpr ULONG kFlags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    ULONG size = 32768;
    std::vector<uint64_t> room(size / 8);
    auto* adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(room.data());
    bool near_us = false;
    if (GetAdaptersAddresses(AF_INET, kFlags, nullptr, adapters, &size) == NO_ERROR)
        for (auto* i = adapters; i; i = i->Next)
            for (auto* u = i->FirstUnicastAddress; u; u = u->Next) {
                uint32_t own = ntohl(reinterpret_cast<const sockaddr_in*>(u->Address.lpSockaddr)->sin_addr.s_addr);
                uint32_t bits = std::min<uint32_t>(u->OnLinkPrefixLength, 32);
                near_us |= bits && (own ^ ip) >> (32 - bits) == 0;
            }
    if (known.size() > 256) known.clear();
    known[ip] = {near_us, Now()};
    return near_us;
}

// alone: only this PC reaches it, for a match whose packets all go by way of the server
SOCKET OpenSocket(uint16_t port, bool alone = false) {
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return s;
    sockaddr_in here{};
    here.sin_family = AF_INET;
    here.sin_port = htons(port);
    if (alone) here.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    u_long nonblocking = 1;
    BOOL exclusive = TRUE;
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive), sizeof exclusive);
    if (bind(s, reinterpret_cast<sockaddr*>(&here), sizeof here) == 0 && ioctlsocket(s, FIONBIO, &nonblocking) == 0)
        return s;
    closesocket(s);
    return INVALID_SOCKET;
}

bool Same(const sockaddr_in& a, const sockaddr_in& b) {
    return a.sin_addr.s_addr == b.sin_addr.s_addr && a.sin_port == b.sin_port;
}

// a packet put together
class Packet {
public:
    Packet(Type type, int64_t time, size_t count = 0) {
        Add(Header{kMagic, type, uint8_t(std::max(0, g_me.load())), uint8_t(count), 0, uint32_t(time)});
    }
    template <class T>
    void Add(const T& value) {
        const auto* bytes = reinterpret_cast<const char*>(&value);
        bytes_.insert(bytes_.end(), bytes, bytes + sizeof value);
    }
    void SendTo(SOCKET s, const sockaddr_in& to) const {
        if (bytes_.size() > kMostPacket) return;
        if (g_online) online::Send(s, to, bytes_.data(), bytes_.size());
        else sendto(s, bytes_.data(), int(bytes_.size()), 0, reinterpret_cast<const sockaddr*>(&to), sizeof to);
    }

private:
    std::vector<char> bytes_;
};

// and one taken apart: what is not there comes out zero and spoils it
class Reader {
public:
    Reader(const char* data, size_t size) : at_(data), left_(size) {}
    template <class T>
    T Take() {
        T value{};
        if (left_ < sizeof value) {
            good_ = false;
            return value;
        }
        std::memcpy(&value, at_, sizeof value);
        at_ += sizeof value;
        left_ -= sizeof value;
        return value;
    }
    template <class T>
    std::vector<T> TakeAll(size_t count) {
        std::vector<T> all;
        for (size_t i = 0; i < count && good_; i++) all.push_back(Take<T>());
        return good_ ? all : std::vector<T>{};
    }
    bool Good() const { return good_; }

private:
    const char* at_;
    size_t left_;
    bool good_ = true;
};

// a name the game's font has, without what its texts read as a button or a format
template <size_t N>
void CleanText(char (&text)[N]) {
    text[N - 1] = 0;
    for (char* c = text; *c; c++) {
        auto code = uint8_t(*c);
        constexpr uint8_t kFirstAccented = 0xA0;
        if (code < ' ' || (code >= '~' && code < kFirstAccented) || *c == '%' || *c == '\\') *c = '?';
    }
}

// those of one list; none of them when one is not sound
std::vector<Player> TakePlayers(Reader& in, size_t count, uint8_t locals) {
    if (count > size_t(kMostPlayers)) return {};
    std::vector<Player> players = in.TakeAll<Player>(count);
    for (size_t i = 0; i < players.size(); i++) {
        Player& p = players[i];
        bool again = std::any_of(players.begin(), players.begin() + i, [&](const Player& o) { return Key(o) == Key(p); });
        if (again || p.local >= locals || p.character >= kCharacters) return {};
        p.team = p.team == 1;
        CleanText(p.name);
    }
    return players;
}

// the host's players, the guests', then the host's computer players, as many as a match may have
std::vector<Player> Everyone(const Session& s) {
    // each copy has room for all but one of them besides its own
    static_assert(match_slots::kMostInMatch - 1 <= match_slots::kComputers);
    std::vector<Player> all;
    for (const Player& p : s.mine)
        if (p.local < kFirstComputer) all.push_back(p);
    for (const auto& [number, peer] : s.peers) {
        if (all.size() + peer.players.size() > match_slots::kMostHumans) continue;
        all.insert(all.end(), peer.players.begin(), peer.players.end());
    }
    for (const Player& p : s.mine)
        if (p.local >= kFirstComputer && all.size() < match_slots::kMostInMatch) all.push_back(p);
    for (Player& p : all)
        if (auto move = s.moves.find(Key(p)); move != s.moves.end()) p.team = move->second;
    TellApart(all);
    return all;
}

int64_t Resend() { return g_online ? kResendOnline : kResend; }

// what the game can take, whoever sent it
bool Sound(const Body& b) {
    for (float at : b.at)
        if (!(std::abs(at) < kFar)) return false;
    constexpr uint16_t kPostures = 0x77;
    return b.posture < kPostures && std::abs(b.yaw) < 100 && std::abs(b.pitch) <= 1 && b.crouch >= 0 && b.crouch <= 1;
}

// after the bodies, where copies from before take no notice of them: all that are out of the copy that tells
void TakeHooks(Session& s, const Header& h, Reader& in) {
    const std::vector<Hook> hooks = in.TakeAll<Hook>(std::min<size_t>(in.Take<uint8_t>(), kLocals));
    std::erase_if(s.heard_hooks, [&](const auto& o) { return !g_hosting || o.first.peer == h.peer; });
    for (Hook hook : hooks) {
        if (g_hosting) hook.peer = h.peer;
        const bool sound = std::ranges::all_of(hook.at, [](float at) { return std::abs(at) < kFar; });
        if (sound && hook.local < kFirstComputer && hook.peer != uint8_t(g_me.load())) s.heard_hooks.push_back({hook, Now()});
    }
}

void KeepPlace(Session& s, const Entry& e) {
    if (e.peer == uint8_t(g_me.load()) || !Sound(e.body)) return;
    if (!s.tracks.count(Key(e.peer, e.local)) && s.tracks.size() >= kMostTracks) return;
    Track& t = s.tracks[Key(e.peer, e.local)];
    if (!t.places.empty() && int64_t(e.time) <= t.places.back().time) {
        constexpr int64_t kClockSetBack = 1500;  // ms: its clock was put right, and it would stand still until it catches up
        if (t.places.back().time - int64_t(e.time) < kClockSetBack) return;
        t.places.clear();
    }
    t.places.push_back({int64_t(e.time), e.body});
    if (t.places.size() > kKeptPlaces) t.places.pop_front();
    float lag = float(Now() + g_ahead - int64_t(e.time));
    if (lag < -100 || lag > 2000) return;
    t.jitter += (std::abs(lag - t.lag) - t.jitter) / 16;
    t.lag += (lag - t.lag) / 16;
    float wanted = std::clamp(t.lag + 3 * t.jitter + float(kBodiesEvery), kLeastDelay, kMostDelay);
    t.delay += std::clamp(wanted - t.delay, -1.5f, 1.5f);
}

uint32_t IdOf(const Event& e) { return uint32_t(e.origin) << 24 | (e.id & 0xFFFFFF); }

void Post(Session& s, const Event& e, const sockaddr_in& to) {
    Packet packet(Type::Event, Now());
    packet.Add(e);
    packet.SendTo(s.socket, to);
    // A shot is only seen and heard, and there can be hundreds a second with computer players: sent again and again they
    // would crowd out the hits and the places over a slow connection.
    if (e.kind == Kind::Shot) return;
    if (s.waiting.size() >= kMostWaiting) s.waiting.erase(s.waiting.begin());
    s.waiting.push_back({e, to, Now() + Resend(), Now() + kGiveUp});
}

// to everyone but the copy it came from
void Spread(Session& s, const Event& e) {
    if (!g_hosting) return Post(s, e, s.host);
    for (const auto& [number, peer] : s.peers)
        if (number != e.origin) Post(s, e, peer.address);
}

void SendAgain(Session& s) {
    int64_t now = Now();
    std::erase_if(s.waiting, [&](const Unacknowledged& w) { return now >= w.until; });
    for (Unacknowledged& w : s.waiting) {
        if (now < w.next) continue;
        Packet packet(Type::Event, now);
        packet.Add(w.event);
        packet.SendTo(s.socket, w.to);
        w.next = now + Resend();
    }
}

// one the sender can have made: its own players' shots and hits, and their deaths
bool Own(const Event& e) {
    auto place = [](uint8_t peer, uint8_t local) { return local < kLocals || (peer == kNobody && local == kNobody); };
    if (!place(e.victim_peer, e.victim_local) || !place(e.by_peer, e.by_local)) return false;
    if (e.kind == Kind::Death) return e.victim_peer == e.origin;
    return (e.kind == Kind::Hit || e.kind == Kind::Shot || e.kind == Kind::VehicleHit || e.kind == Kind::Break || e.kind == Kind::Plate || e.kind == Kind::Bomb || e.kind == Kind::Medic || e.kind == Kind::Gun) && e.by_peer == e.origin;
}

void TakeEvent(Session& s, const Event& e, const sockaddr_in& from) {
    if (!Own(e) || s.arrived.size() >= (e.kind == Kind::Shot ? kMostArrived / 2 : kMostArrived)) return;
    if (e.kind != Kind::Shot) {
        Packet ack(Type::Ack, Now());
        ack.Add(IdOf(e));
        ack.SendTo(s.socket, from);
    }
    if (!s.seen.insert(IdOf(e)).second) return;
    s.seen_order.push_back(IdOf(e));
    if (s.seen_order.size() > kMostSeen) {
        s.seen.erase(s.seen_order.front());
        s.seen_order.pop_front();
    }
    s.arrived.push_back(e);
    if (g_hosting) Spread(s, e);
}

// the match is on: who plays, and for whom, is as it was when it began
bool Running(const Session& s) { return s.match.number && !(s.limit > 0 && s.played >= s.limit); }

// who may speak and be spoken to: those of the match, then those who came since
std::vector<Player> Present(const Session& s) {
    std::vector<Player> now = g_hosting ? Everyone(s) : s.everyone;
    if (!Running(s)) return now;
    std::vector<Player> all = s.match.players;
    for (const Player& p : now)
        if (std::ranges::none_of(s.match.players, [&](const Player& o) { return Key(o) == Key(p); })) all.push_back(p);
    return all;
}

bool HasTeams(const Session& s) {
    constexpr size_t kModeAt = 0xC;  // in the game's block
    constexpr uint32_t kTeamModes = 0x20000000;
    uint32_t mode;
    std::memcpy(&mode, (Running(s) ? s.match.rules : s.rules).options + kModeAt, sizeof mode);
    return mode & kTeamModes;
}

bool PlaysFor(const std::vector<Player>& players, uint8_t peer, uint8_t team) {
    return std::ranges::any_of(players, [&](const Player& p) { return p.peer == peer && p.local < kFirstComputer && p.team == team; });
}

void PutOut(Session& s, ChatWay& way, ChatLine line) {
    if (way.out.size() >= kMostChatWaiting) return;
    line.series = s.chat_series;
    line.number = ++s.next_chat;
    if (way.out.empty()) {
        way.next = 0;
        way.until = Now() + kGiveUp;
    }
    way.out.push_back(line);
}

// said by one of those present, to those it is meant for; nothing in it is taken on trust
void PassOn(Session& s, uint8_t peer, uint8_t local, bool team, const std::string& text) {
    std::vector<Player> players = Present(s);
    auto who = std::ranges::find_if(players, [&](const Player& p) { return p.peer == peer && p.local == local; });
    if (who == players.end() || local >= kFirstComputer || text.empty()) return;
    team = team && HasTeams(s);
    ChatLine line{0, 0, peer, local, team, uint8_t(text.size()), {}};
    std::memcpy(line.text, text.data(), text.size());
    for (auto& [number, other] : s.peers)
        if (number != peer && (!team || PlaysFor(players, number, who->team))) PutOut(s, other.chat, line);
    bool ours = peer == 0 || !team || PlaysFor(players, 0, who->team);
    if (ours && s.said.size() < kMostSaid) s.said.push_back({*who, team, text});
}

// false when it is not sound or comes too fast, and is to come again
bool TakeChat(Session& s, ChatWay& way, Reader& in, const sockaddr_in& from, ChatLine& line) {
    line = in.Take<ChatLine>();
    if (!in.Good() || line.size > kMostChat || !line.number) return false;
    bool again = line.series == way.series && line.number <= way.taken;
    if (!again && !way.allowed.Take()) return false;
    Packet ack(Type::ChatAck, Now());
    ack.Add(ChatAck{line.series, line.number});
    ack.SendTo(s.socket, from);
    if (again) return false;
    way.series = line.series;
    way.taken = line.number;
    return true;
}

void TakeChatAck(ChatWay& way, Reader& in) {
    ChatAck ack = in.Take<ChatAck>();
    if (!in.Good() || way.out.empty() || way.out.front().series != ack.series || way.out.front().number != ack.number) return;
    way.out.pop_front();
    way.next = 0;
    way.until = Now() + kGiveUp;
}

// true when one was given up
bool SendChat(Session& s, ChatWay& way, const sockaddr_in& to) {
    int64_t now = Now();
    if (way.out.empty() || now < way.next) return false;
    bool lost = now >= way.until;
    if (lost) {
        way.out.pop_front();
        way.until = now + kGiveUp;
        if (way.out.empty()) return true;
    }
    Packet packet(Type::Chat, now);
    packet.Add(way.out.front());
    packet.SendTo(s.socket, to);
    way.next = now + Resend();
    return lost;
}

void Drop(Session& s, uint8_t number) {
    LOGR("lan: guest %u left", number);
    s.peers.erase(number);
    s.left.insert(number);
    std::erase_if(s.latest, [&](const auto& l) { return l.first >> 8 == number; });
    s.tell_now = true;
}

void Welcome(Session& s, const sockaddr_in& from) {
    if (std::ranges::any_of(s.removed, [&](const sockaddr_in& r) {
            // on a LAN by the PC alone, as a new try comes from another port; online the address is its link's
            return g_online ? Same(r, from) : r.sin_addr.s_addr == from.sin_addr.s_addr;
        })) {
        Packet(Type::Kick, Now()).SendTo(s.socket, from);
        return;
    }
    uint8_t number = 0;
    for (const auto& [n, peer] : s.peers)
        if (Same(peer.address, from)) number = n;
    if (!number) {
        if (s.peers.size() >= kMostPeers) return;
        // a number is not given again: the one who had it may still be in the match as left
        auto free = [&] {
            uint8_t n = 1;
            while (n <= kLastNumber && (s.peers.count(n) || s.left.count(n))) n++;
            return n;
        };
        number = free();
        if (number > kLastNumber) {  // all given out: those of the match alone are kept
            s.left.clear();
            for (const Player& p : s.match.players) s.left.insert(p.peer);
            s.seen.clear();
            s.seen_order.clear();
            number = free();
        }
        LOGR("lan: guest %u joined", number);
        s.peers[number].address = from;
    }
    s.peers[number].heard = Now();
    Packet packet(Type::Welcome, Now());
    packet.Add(number);
    packet.SendTo(s.socket, from);
    s.tell_now = true;
}

About AboutMatch(const Session& s) {
    constexpr size_t kMapAt = 0x10, kModeAt = 0xC;  // in the game's block
    const Rules& rules = Running(s) ? s.match.rules : s.rules;
    About about;
    std::memcpy(&about.level, rules.options + kMapAt, sizeof about.level);
    std::memcpy(&about.mode, rules.options + kModeAt, sizeof about.mode);
    if (rules.gun_game) about.mode = rules.gun_game > 3 ? kSharpshooter : kGunGame;
    if (rules.round_mode == 1 || rules.round_mode == 2) about.mode = kGunGame + rules.round_mode;
    if (rules.round_mode == 3) about.mode = kBombDefusal;
    about.pc_map = rules.pc_map;
    about.pc_content = rules.pc_content;
    about.playing = Running(s);
    for (const Player& p : Everyone(s)) about.players += p.local < kFirstComputer;
    about.players = std::max(about.players, 1u);  // a host still to press start
    return about;
}

void TellHostInfo(Session& s, const sockaddr_in& to) {
    Answer answer{};
    char name[MAX_COMPUTERNAME_LENGTH + 1] = "NightFire";
    wchar_t wide[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD size = MAX_COMPUTERNAME_LENGTH + 1;
    if (GetComputerNameW(wide, &size)) {  // a byte a letter, as the players' names, whatever the program's code page
        for (DWORD i = 0; i < size; i++) name[i] = wide[i] < 0x100 ? char(wide[i]) : '?';
        name[size] = 0;
    }
    strncpy_s(answer.host, name, _TRUNCATE);
    strncpy_s(answer.map, s.map.c_str(), _TRUNCATE);
    answer.about = AboutMatch(s);
    answer.players = answer.about.players;
    Packet packet(Type::Answer, Now());
    packet.Add(answer);
    packet.SendTo(s.socket, to);
}

// from the host, or a guest's own
void TakeVehicles(Session& s, const Header& h, Reader& in) {
    const VehiclesHead head = in.Take<VehiclesHead>();
    const std::vector<Vehicle> vehicles = in.TakeAll<Vehicle>(std::min<size_t>(h.count, kMostVehicles));
    if (!in.Good() || !s.match.number || head.match != s.match.number) return;
    const uint8_t from = g_hosting ? h.peer : 0;
    for (Vehicle v : vehicles) {
        const bool sound = std::ranges::all_of(v.at, [](float at) { return std::isfinite(at) && std::abs(at) < kFar; }) &&
                           std::abs(v.turret_turn) < 100 && std::abs(v.turret_tilt) < 100;
        if (!sound || v.index >= kMostVehicles || v.state > Vehicle::Gone) continue;
        if (g_hosting && (v.state == Vehicle::Idle || v.local >= kFirstComputer)) continue;
        if (g_hosting) v.peer = from;
        auto old = std::ranges::find_if(s.heard_vehicles, [&](const auto& o) { return o.from == from && o.vehicle.index == v.index; });
        constexpr int64_t kClockSetBack = 1500;  // ms, as KeepPlace has it
        if (old == s.heard_vehicles.end()) s.heard_vehicles.push_back({v, from, head.match, Now()});
        else if (const int64_t back = int64_t(old->vehicle.time) - int64_t(v.time); old->match != head.match || back <= 0 || back > kClockSetBack)
            *old = {v, from, head.match, Now()};
    }
}

Packet VehiclesPacket(const Session& s) {
    Packet packet(Type::Vehicles, Now(), s.vehicles.size());
    packet.Add(VehiclesHead{s.match.number});
    for (const Vehicle& v : s.vehicles) packet.Add(v);
    return packet;
}

void HostTakes(Session& s, const Header& h, Reader& in, const sockaddr_in& from) {
    if (h.type == Type::Query) return g_online ? void() : TellHostInfo(s, from);  // it has this PC's name
    if (h.type == Type::Hello) return Welcome(s, from);
    auto found = s.peers.find(h.peer);
    if (found == s.peers.end() || !Same(found->second.address, from) || !found->second.packets.Take()) return;
    Peer& peer = found->second;
    peer.heard = Now();
    if (h.type == Type::Bye) return Drop(s, h.peer);
    if (h.type == Type::Ping) {
        uint16_t trip = in.Take<uint16_t>();  // none from a copy from before
        if (in.Good()) peer.trip = trip == 0xFFFF ? -1 : int(trip);
        Packet packet(Type::Pong, Now());
        packet.Add(h.time);
        packet.SendTo(s.socket, from);
    } else if (h.type == Type::Players) {
        std::vector<Player> players = TakePlayers(in, h.count, kFirstComputer);
        for (Player& p : players) p.peer = h.peer;
        s.tell_now |= players.size() != peer.players.size();
        for (const Player& p : players)  // it has taken the team it was put on
            if (auto move = s.moves.find(Key(p)); move != s.moves.end() && move->second == p.team) s.moves.erase(move);
        peer.players = std::move(players);
        uint32_t content = in.Take<uint32_t>();  // none from a copy from before
        peer.content = in.Good() ? content : 0;
        uint8_t maps = in.Take<uint8_t>();  // nor these
        peer.maps = in.TakeAll<uint32_t>(maps);
    } else if (h.type == Type::Bodies) {
        for (Entry e : in.TakeAll<Entry>(h.count)) {
            e.peer = h.peer;
            if (e.local >= kFirstComputer || !Sound(e.body)) continue;
            int64_t behind = Now() - int64_t(e.time);
            if (behind < -50 || behind > 2000) e.time = uint32_t(Now());
            KeepPlace(s, e);
            s.latest[Key(e.peer, e.local)] = e;
        }
        TakeHooks(s, h, in);
    } else if (h.type == Type::Touches) {
        for (Touch t : in.TakeAll<Touch>(std::min<size_t>(h.count, kMostThings))) {
            t.peer = h.peer;
            if (t.local >= kFirstComputer || (t.index & ~kTouchDelivers) >= 64) continue;
            std::erase_if(s.touched, [&](const auto& o) { return o.first.local == t.local && o.first.peer == t.peer && o.first.index == t.index; });
            if (s.touched.size() < 4 * kMostThings) s.touched.push_back({t, Now()});
        }
    } else if (h.type == Type::DoorUses) {
        for (UseTold t : in.TakeAll<UseTold>(std::min<size_t>(h.count, kMostUses))) {
            if (t.number <= peer.uses) continue;
            peer.uses = t.number;
            t.use.peer = h.peer;
            if (t.match == s.match.number && t.use.local < kFirstComputer && t.use.index < kMostDoors && s.used.size() < kMostDoors)
                s.used.push_back(t.use);
        }
    } else if (h.type == Type::Vehicles) {
        TakeVehicles(s, h, in);
    } else if (h.type == Type::Chat) {
        ChatLine line;
        if (TakeChat(s, peer.chat, in, from, line)) PassOn(s, h.peer, line.local, line.team, CleanChat({line.text, line.size}));
    } else if (h.type == Type::ChatAck) {
        TakeChatAck(peer.chat, in);
    }
}

void GuestTakes(Session& s, const Header& h, Reader& in, const sockaddr_in& from) {
    if (!Same(from, s.host)) return;
    s.host_heard = Now();
    if (h.type == Type::Welcome) {
        uint8_t number = in.Take<uint8_t>();
        if (!in.Good() || !number || number > kLastNumber || g_me == number) return;
        g_me = number;
        g_ahead = int64_t(h.time) - Now();
        s.tell_now = true;
        LOGR("lan: joined the host as guest %u", number);
    } else if (h.type == Type::Pong) {
        int64_t sent = in.Take<uint32_t>(), trip = Now() - sent;
        if (!in.Good() || trip < 0 || trip > 2000) return;
        s.trip = s.trip < 0 ? int(trip) : (s.trip * 3 + int(trip)) / 4;
        int64_t ahead = int64_t(h.time) - (sent + trip / 2);
        g_ahead = std::abs(ahead - g_ahead) > 200 ? ahead : g_ahead + (ahead - g_ahead) / 8;
    } else if (h.type == Type::Lobby) {
        Rules rules = in.Take<Rules>();
        std::vector<Player> players = TakePlayers(in, h.count, kLocals);
        if (!in.Good() || players.size() != h.count) return;
        s.rules = rules;
        s.has_rules = true;
        s.everyone = std::move(players);
        uint8_t count = in.Take<uint8_t>();
        std::map<uint8_t, int> trips;
        for (uint8_t i = 0; i < count && in.Good(); i++) {
            uint8_t number = in.Take<uint8_t>();
            uint16_t trip = in.Take<uint16_t>();
            if (in.Good()) trips[number] = trip == 0xFFFF ? -1 : int(trip);
        }
        if (in.Good()) s.trips = std::move(trips);
        const uint32_t back = in.Take<uint32_t>();  // a host from before does not tell it
        s.back = in.Good() ? back : 0;
    } else if (h.type == Type::Match) {
        MatchHead head = in.Take<MatchHead>();
        std::vector<Player> players = TakePlayers(in, h.count, kLocals);
        auto sound = [](float value) { return std::isfinite(value) && std::abs(value) < 1e6f; };
        bool fine = std::isfinite(head.played) && std::isfinite(head.limit);
        fine &= std::ranges::all_of(head.scores.team, sound) && std::ranges::all_of(head.scores.player, sound);
        fine &= head.scores.round <= 61 && head.scores.phase <= 3 && head.scores.why <= 10 && head.scores.over <= 2;
        fine &= head.scores.bomb_is <= 5 && head.scores.bomb_act <= 2 && head.scores.bomb_winner <= 2 && sound(head.scores.bomb_left) && sound(head.scores.bomb_turn);
        fine &= std::ranges::all_of(head.scores.bomb_at, sound);
        fine &= head.scores.why_player < kMostPlayers || head.scores.why_player == kNobody;
        if (!in.Good() || players.size() != h.count || !fine) return;
        s.scores = head.scores;
        if (head.number != s.match.number) s.doors.clear(), s.doors_heard = -kGone;
        s.match = {head.number, head.rules, std::move(players)};
        s.played = head.played;
        s.limit = head.limit;
        s.match_heard = Now();
    } else if (h.type == Type::Bodies) {
        for (const Entry& e : in.TakeAll<Entry>(h.count))
            if (e.local < kLocals) KeepPlace(s, e);
        TakeHooks(s, h, in);
    } else if (h.type == Type::Things) {
        ThingsHead head = in.Take<ThingsHead>();
        std::vector<Thing> things = in.TakeAll<Thing>(std::min<size_t>(h.count, kMostThings));
        auto sound = [](const Thing& t) {
            return t.index < 64 && std::ranges::all_of(t.at, [](float v) { return std::isfinite(v) && std::abs(v) < kFar; });
        };
        if (!in.Good() || things.size() != h.count || head.match != s.match.number || !std::ranges::all_of(things, sound)) return;
        if (int64_t(h.time) < s.objectives_heard_time) return;  // an older one, come late
        s.objectives_heard_time = int64_t(h.time);
        s.objectives = {head.target, head.assassin, std::move(things)};
        s.objectives_heard = Now();
    } else if (h.type == Type::Doors) {
        uint32_t match = in.Take<uint32_t>();
        std::vector<Door> doors = in.TakeAll<Door>(std::min<size_t>(h.count, kMostDoors));
        if (!in.Good() || doors.size() != h.count || match != s.match.number || int64_t(h.time) < s.doors_time) return;
        s.doors_time = int64_t(h.time);
        s.doors = std::move(doors);
        s.doors_heard = Now();
    } else if (h.type == Type::Vehicles) {
        TakeVehicles(s, h, in);
    } else if (h.type == Type::Chat) {
        ChatLine line;
        if (!TakeChat(s, s.chat, in, from, line)) return;
        std::vector<Player> players = Present(s);
        auto who = std::ranges::find_if(players, [&](const Player& p) { return p.peer == line.peer && p.local == line.local; });
        std::string text = CleanChat({line.text, line.size});
        if (who != players.end() && line.peer != g_me && !text.empty() && s.said.size() < kMostSaid)
            s.said.push_back({*who, line.team != 0, text});
    } else if (h.type == Type::ChatAck) {
        TakeChatAck(s.chat, in);
    } else if (h.type == Type::Kick) {
        if (!g_kicked) LOGR("lan: the host sent us away");
        g_kicked = true;
    }
}

void Take(Session& s, const char* data, size_t size, const sockaddr_in& from) {
    Reader in(data, size);
    Header h = in.Take<Header>();
    if (!in.Good() || h.magic != kMagic) return;
    if (h.type == Type::Event) {
        Event e = in.Take<Event>();
        auto peer = s.peers.find(e.origin);
        bool known = g_hosting ? peer != s.peers.end() && Same(peer->second.address, from) : Same(from, s.host);
        // what comes too fast is not acknowledged, and comes again
        if (in.Good() && known && (!g_hosting || (e.kind == Kind::Shot ? peer->second.shots : peer->second.events).Take())) TakeEvent(s, e, from);
    } else if (h.type == Type::Ack) {
        uint32_t id = in.Take<uint32_t>();
        std::erase_if(s.waiting, [&](const Unacknowledged& w) { return IdOf(w.event) == id && Same(w.to, from); });
    } else if (g_hosting) {
        HostTakes(s, h, in, from);
    } else {
        GuestTakes(s, h, in, from);
    }
}

void Receive(Session& s) {
    if (g_online) {
        online::Tick(s.socket);
        std::vector<char> passed;
        sockaddr_in from{};
        while (online::TakePassed(passed, from)) Take(s, passed.data(), passed.size(), from);
    }
    char data[kMostPacket + 64];  // a sealed one is longer
    int most = 2000;              // at once, so that a flood does not hold the game
    while (most--) {
        sockaddr_in from{};
        int length = sizeof from;
        int size = recvfrom(s.socket, data, sizeof data, 0, reinterpret_cast<sockaddr*>(&from), &length);
        // a copy that has gone makes the next read fail, and so does a packet too long, but not those after it
        if (size < 0 && (WSAGetLastError() == WSAECONNRESET || WSAGetLastError() == WSAEMSGSIZE)) continue;
        if (size < 0) return;
        size_t length_inside = size_t(size);
        if (g_online ? !online::Sort(s.socket, data, length_inside, from) : g_hosting && !Nearby(from)) continue;
        Take(s, data, length_inside, from);
    }
}

std::vector<Entry> MyBodies(const Session& s) {
    std::vector<Entry> all;
    for (const auto& [local, body] : s.bodies) all.push_back({uint8_t(g_me.load()), local, 0, uint32_t(Clock()), body});
    return all;
}

Packet BodiesPacket(const Session& s, const std::vector<Entry>& entries) {
    Packet packet(Type::Bodies, Now(), entries.size());
    for (const Entry& e : entries) packet.Add(e);
    std::vector<Hook> hooks = s.hooks;
    for (Hook& hook : hooks) hook.peer = uint8_t(g_me.load());
    for (const auto& [hook, when] : s.heard_hooks)
        if (g_hosting && Now() - when < kHookKept) hooks.push_back(hook);
    packet.Add(uint8_t(hooks.size()));
    for (const Hook& hook : hooks) packet.Add(hook);
    return packet;
}

Packet LobbyPacket(const Session& s) {
    std::vector<Player> all = Everyone(s);
    Packet packet(Type::Lobby, Now(), all.size());
    packet.Add(s.rules);
    for (const Player& p : all) packet.Add(p);
    // after them, which copies from before take no notice of: each guest's time to here and back
    packet.Add(uint8_t(s.peers.size()));
    for (const auto& [number, peer] : s.peers) {
        packet.Add(number);
        packet.Add(uint16_t(std::clamp(peer.trip, -1, 0xFFFE) & 0xFFFF));
    }
    packet.Add(s.back);
    return packet;
}

Packet MatchPacket(const Session& s) {
    Packet packet(Type::Match, Now(), s.match.players.size());
    packet.Add(MatchHead{s.match.number, s.played, s.limit, s.scores, s.match.rules});
    for (const Player& p : s.match.players) packet.Add(p);
    return packet;
}

class Every {
public:
    explicit Every(int64_t ms) : ms_(ms) {}
    bool Due(bool now = false) {
        if (!now && Now() < next_) return false;
        next_ = Now() + ms_;
        return true;
    }

private:
    int64_t ms_, next_ = 0;
};

void HostTells(Session& s, Every& bodies, Every& lists) {
    static Every things(kThingsEvery);
    const Objectives& o = s.objectives;
    if (Running(s) && (!o.things.empty() || o.target != kNoOne) && things.Due()) {
        Packet packet(Type::Things, Now(), s.objectives.things.size());
        packet.Add(ThingsHead{s.match.number, s.objectives.target, s.objectives.assassin});
        for (const Thing& t : s.objectives.things) packet.Add(t);
        for (const auto& [number, peer] : s.peers) packet.SendTo(s.socket, peer.address);
    }
    static Every doors(kDoorsEvery), doors_at_rest(kDoorsAtRest);
    if (Running(s) && !s.doors.empty() && (Now() - s.doors_moved < 3 * kDoorsEvery ? doors : doors_at_rest).Due()) {
        Packet packet(Type::Doors, Now(), s.doors.size());
        packet.Add(s.match.number);
        for (const Door& d : s.doors) packet.Add(d);
        for (const auto& [number, peer] : s.peers) packet.SendTo(s.socket, peer.address);
    }
    static Every vehicles(kVehiclesEvery);
    if (Running(s) && !s.vehicles.empty() && vehicles.Due()) {
        Packet packet = VehiclesPacket(s);
        for (const auto& [number, peer] : s.peers) packet.SendTo(s.socket, peer.address);
    }
    for (auto it = s.peers.begin(); it != s.peers.end();) {
        auto peer = it++;
        if (Now() - peer->second.heard > kGone) Drop(s, peer->first);
    }
    for (auto& [number, peer] : s.peers) SendChat(s, peer.chat, peer.address);
    if (bodies.Due()) {
        std::vector<Entry> all = MyBodies(s);
        for (const auto& [key, entry] : s.latest) all.push_back(entry);
        Packet packet = BodiesPacket(s, all);
        for (const auto& [number, peer] : s.peers) packet.SendTo(s.socket, peer.address);
    }
    if (!lists.Due(s.tell_now)) return;
    s.tell_now = false;
    if (g_online && !s.mine.empty()) online::Announce(AboutMatch(s), s.mine.front().name);
    Packet lobby = LobbyPacket(s), match = MatchPacket(s);
    for (const auto& [number, peer] : s.peers) {
        lobby.SendTo(s.socket, peer.address);
        if (s.match.number) match.SendTo(s.socket, peer.address);
    }
}

void GuestTells(Session& s, Every& bodies, Every& lists, Every& pings) {
    static Every hellos(kHelloEvery);
    if (g_me < 0) {
        if (hellos.Due()) Packet(Type::Hello, Now()).SendTo(s.socket, s.host);
        return;
    }
    if (Now() - s.host_heard > kHostQuiet && hellos.Due()) Packet(Type::Hello, Now()).SendTo(s.socket, s.host);
    s.chat_lost |= SendChat(s, s.chat, s.host);
    if (bodies.Due()) BodiesPacket(s, MyBodies(s)).SendTo(s.socket, s.host);
    static Every touches(kThingsEvery);
    if (!s.touches.empty() && touches.Due()) {
        Packet packet(Type::Touches, Now(), s.touches.size());
        for (const Touch& t : s.touches) packet.Add(t);
        packet.SendTo(s.socket, s.host);
    }
    static Every uses(kDoorsEvery);
    while (!s.uses.empty() && Now() > s.uses.front().second) s.uses.pop_front();
    if (!s.uses.empty() && uses.Due()) {
        Packet packet(Type::DoorUses, Now(), s.uses.size());
        for (const auto& [use, until] : s.uses) packet.Add(use);
        packet.SendTo(s.socket, s.host);
    }
    static Every vehicles(kVehiclesEvery);
    if (!s.vehicles.empty() && vehicles.Due()) VehiclesPacket(s).SendTo(s.socket, s.host);
    if (pings.Due()) {
        Packet ping(Type::Ping, Now());
        ping.Add(uint16_t(s.trip < 0 ? 0xFFFF : std::min(s.trip, 0xFFFE)));
        ping.SendTo(s.socket, s.host);
    }
    if (!lists.Due(s.tell_now)) return;
    s.tell_now = false;
    Packet packet(Type::Players, Now(), s.mine.size());
    for (const Player& p : s.mine) packet.Add(p);
    packet.Add(g_content.load());  // after them, which copies from before take no notice of
    packet.Add(uint8_t(g_maps.size()));
    for (uint32_t map : g_maps) packet.Add(map);
    packet.SendTo(s.socket, s.host);
}

void Run() {
    Every bodies(kBodiesEvery), lists(kListsEvery), pings(kPingEvery);
    while (!g_quit) {
        {
            std::lock_guard lock(g_lock);
            Receive(g_session);
            SendAgain(g_session);
            if (g_hosting) HostTells(g_session, bodies, lists);
            else GuestTells(g_session, bodies, lists, pings);
        }
        Sleep(2);
    }
}

void Open(bool host, uint32_t ip, uint16_t port, bool over_internet = false) {
    Leave();
    if (!StartSockets()) return;
    // online no one needs to find this PC by its port
    SOCKET s = over_internet ? OpenSocket(0, game::Opt().hide_address) : OpenSocket(host ? kPort : 0);
    if (s == INVALID_SOCKET) {
        LOGE("lan: UDP port %u could not be opened (%d)", host ? kPort : 0, WSAGetLastError());
        return;
    }
    {
        std::lock_guard lock(g_lock);
        g_session = {};
        g_session.socket = s;
        g_session.host.sin_family = AF_INET;
        g_session.host.sin_addr.s_addr = ip;
        g_session.host.sin_port = htons(port);
        g_session.host_heard = Now();
        g_session.chat_series = std::random_device{}();
        // from anywhere: the others may still know the events of the copy that had this one's number before
        g_session.next_event = g_session.chat_series & 0x7FFFFF;
        g_session.chat.allowed = Allowance(kPassedEachSecond, kPassedAtOnce);
    }
    g_hosting = host;
    g_online = over_internet;
    g_me = host ? 0 : -1;
    g_ahead = 0;
    g_sessions++;
    g_quit = false;
    g_on = true;
    g_thread = std::thread(Run);
    LOGR("lan: %s", host ? "hosting" : "joining");
}

// the places around a time, by how far it is between them
Body Between(const Body& a, const Body& b, float part) {
    constexpr float kTurn = 6.2831853f;
    Body out = part < 0.5f ? a : b;
    for (int i = 0; i < 3; i++) out.at[i] = a.at[i] + (b.at[i] - a.at[i]) * part;
    out.yaw = a.yaw + std::remainder(b.yaw - a.yaw, kTurn) * part;
    out.pitch = a.pitch + (b.pitch - a.pitch) * part;
    out.crouch = a.crouch + (b.crouch - a.crouch) * part;
    return out;
}

bool FarApart(const Body& a, const Body& b) {
    constexpr float kJump = 3;  // metres between two places: put somewhere else
    return std::hypot(a.at[0] - b.at[0], a.at[1] - b.at[1], a.at[2] - b.at[2]) > kJump;
}

// the PCs asked: all on this network, this one, and the address in the settings
std::vector<uint32_t> Asked() {
    std::vector<uint32_t> all = {htonl(INADDR_BROADCAST), htonl(INADDR_LOOPBACK)};
    in_addr own{};
    if (inet_pton(AF_INET, game::Opt().lan_address.c_str(), &own) == 1) all.push_back(own.s_addr);
    return all;
}

void Hear(SOCKET s) {
    char data[256];
    sockaddr_in from{};
    int length = sizeof from;
    int size;
    while ((size = recvfrom(s, data, sizeof data, 0, reinterpret_cast<sockaddr*>(&from), &length)) > 0) {
        Reader in(data, size_t(size));
        Header h = in.Take<Header>();
        // what an older copy leaves out is zero
        std::memset(data + size, 0, sizeof data - size_t(size));
        in = Reader(data + sizeof h, sizeof(Answer));
        Answer answer = in.Take<Answer>();
        if (size_t(size) < sizeof h + offsetof(Answer, about) || h.magic != kMagic || h.type != Type::Answer) continue;
        CleanText(answer.host);
        CleanText(answer.map);
        answer.about.players = std::min<uint32_t>(answer.players, match_slots::kMostHumans);
        Game game{answer.host, answer.map, answer.about, from.sin_addr.s_addr, ntohs(from.sin_port), ""};
        std::lock_guard lock(g_finder.lock);
        // this PC answers from two addresses
        auto known = std::ranges::find_if(g_finder.games, [&](const auto& g) { return g.first.host == game.host; });
        if (known == g_finder.games.end()) {
            if (g_finder.games.size() >= kMostGames) continue;
            LOGR("lan: found a game");
            g_finder.games.push_back({game, Now()});
            continue;
        }
        game.ip = known->first.ip;
        *known = {game, Now()};
    }
}

void Find() {
    SOCKET s = OpenSocket(0);
    if (s == INVALID_SOCKET) return;
    BOOL yes = TRUE;
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&yes), sizeof yes);
    Every queries(kQueryEvery);
    while (!g_finder.quit) {
        if (queries.Due()) {
            sockaddr_in to{};
            to.sin_family = AF_INET;
            to.sin_port = htons(kPort);
            for (uint32_t ip : Asked()) {
                to.sin_addr.s_addr = ip;
                Packet(Type::Query, Now()).SendTo(s, to);
            }
        }
        Hear(s);
        {
            std::lock_guard lock(g_finder.lock);
            std::erase_if(g_finder.games, [](const auto& g) { return Now() - g.second > kGameGone; });
        }
        Sleep(20);
    }
    closesocket(s);
}

}  // namespace

bool lan::On() { return g_on; }
bool lan::Online() { return g_on && g_online; }
bool lan::Hosting() { return g_on && g_hosting; }
uint8_t lan::Me() { return uint8_t(std::max(0, g_me.load())); }
int64_t lan::Clock() { return Now() + g_ahead; }
uint32_t lan::SessionCount() { return g_sessions; }

bool lan::Connected() {
    std::lock_guard lock(g_lock);
    return g_on && g_me >= 0 && (g_hosting || Now() - g_session.host_heard < kGone);
}

void lan::Host() { Open(true, 0, 0); }
void lan::Join(uint32_t ip, uint16_t port) {
    g_kicked = false;
    Open(false, ip, port);
}

bool lan::Kicked() { return g_kicked; }

bool lan::LeftOut() {
    constexpr int64_t kLongEnough = 4000;  // ms; the first lists come before our players are known there
    static int64_t since = 0;
    bool out = false;
    if (Guest() && Connected()) {
        std::lock_guard hold(g_lock);
        auto person = [](const Player& p) { return p.local < kFirstComputer; };
        out = !g_session.everyone.empty() && std::ranges::any_of(g_session.mine, person) &&
              std::ranges::none_of(g_session.everyone, [](const Player& p) { return p.peer == g_me; });
    }
    if (!out) since = 0;
    else if (!since) since = Now();
    return since && Now() - since > kLongEnough;
}

int lan::Trip(uint8_t peer) {
    std::lock_guard lock(g_lock);
    if (!g_on || peer == 0) return -1;
    if (g_hosting) {
        auto found = g_session.peers.find(peer);
        return found == g_session.peers.end() ? -1 : found->second.trip;
    }
    if (peer == g_me) return g_session.trip;
    auto found = g_session.trips.find(peer);
    return found == g_session.trips.end() ? -1 : found->second;
}

void lan::Kick(uint8_t peer) {
    std::lock_guard lock(g_lock);
    auto found = g_session.peers.find(peer);
    if (!g_hosting || found == g_session.peers.end()) return;
    sockaddr_in to = found->second.address;
    for (int i = 0; i < 3; i++) Packet(Type::Kick, Now()).SendTo(g_session.socket, to);  // a lost one is sent again at its next hello
    g_session.removed.push_back(to);
    LOGR("lan: sent guest %u away", peer);
    Drop(g_session, peer);
}

void lan::MoveTeam(uint16_t key, uint8_t team) {
    std::lock_guard lock(g_lock);
    if (!g_hosting) return;
    g_session.moves[key] = team;
    g_session.tell_now = true;
}

// copies of another version do not meet: the server tells them so
void lan::HostOnline(bool listed) {
    Open(true, 0, 0, true);
    if (g_on) online::Host(std::to_string(kMagic), listed);
}

void lan::JoinOnline(const std::string& code) {
    g_kicked = false;
    sockaddr_in host = online::HostAddress();
    Open(false, host.sin_addr.s_addr, ntohs(host.sin_port), true);
    if (g_on) online::Join(code, std::to_string(kMagic));
}

void lan::Leave() {
    if (!g_on) return;
    g_quit = true;
    g_thread.join();
    std::lock_guard lock(g_lock);
    if (!g_hosting) Packet(Type::Bye, Now()).SendTo(g_session.socket, g_session.host);
    closesocket(g_session.socket);
    online::Leave();
    g_session = {};
    g_on = g_online = false;
    g_hosting = false;
    g_me = -1;
    LOGR("lan: left");
}

void lan::Search(bool on) {
    online::Look(on, std::to_string(kMagic));
    if (on == g_finder.thread.joinable()) return;
    if (on) {
        if (!StartSockets()) return;
        g_finder.quit = false;
        g_finder.thread = std::thread(Find);
        return;
    }
    g_finder.quit = true;
    g_finder.thread.join();
    g_finder.games.clear();
}

std::vector<Game> lan::Games() {
    std::lock_guard lock(g_finder.lock);
    std::vector<Game> games;
    for (const auto& [game, heard] : g_finder.games) games.push_back(game);
    for (Game& game : online::Listed()) {
        char name[sizeof(Player::name)];
        strncpy_s(name, game.host.c_str(), _TRUNCATE);
        CleanText(name);
        game.host = name;
        games.push_back(std::move(game));
    }
    return games;
}

void lan::SetContent(uint32_t content, const std::vector<uint32_t>& maps) {
    constexpr size_t kMostMaps = 60;
    g_content = content;
    std::lock_guard lock(g_lock);
    g_maps.assign(maps.begin(), maps.begin() + std::min(maps.size(), kMostMaps));
}

bool lan::GuestsHave(uint32_t content) {
    std::lock_guard lock(g_lock);
    return std::ranges::all_of(g_session.peers, [&](const auto& p) { return (p.second.content & content) == content; });
}

bool lan::GuestsHaveMap(uint32_t map) {
    std::lock_guard lock(g_lock);
    return std::ranges::all_of(g_session.peers, [&](const auto& p) { return std::ranges::find(p.second.maps, map) != p.second.maps.end(); });
}

void lan::SetPlayers(const std::vector<Player>& players) {
    std::lock_guard lock(g_lock);
    g_session.tell_now |= players.size() != g_session.mine.size() ||
                          (!players.empty() && std::memcmp(players.data(), g_session.mine.data(), players.size() * sizeof(Player)));
    g_session.mine = players;
}

void lan::SetBodies(const std::vector<std::pair<uint8_t, Body>>& bodies, const std::vector<Hook>& hooks) {
    std::lock_guard lock(g_lock);
    g_session.bodies = bodies;
    g_session.hooks = hooks;
}

void lan::SetRules(const Rules& rules, const std::string& map) {
    std::lock_guard lock(g_lock);
    g_session.rules = rules;
    g_session.map = map;
}

void lan::StartMatch(const Rules& rules) {
    std::lock_guard lock(g_lock);
    g_session.match = {g_session.match.number + 1, rules, Everyone(g_session)};
    g_session.played = g_session.limit = 0;
    g_session.scores = {};
    g_session.objectives = {};
    g_session.doors.clear();
    g_session.used.clear();
    g_session.touched.clear();
    g_session.left.clear();
    g_session.latest.clear();
    g_session.tell_now = true;
}

void lan::SetMatchTime(float played, float limit) {
    std::lock_guard lock(g_lock);
    g_session.played = played;
    g_session.limit = limit;
}

std::vector<Player> lan::Players() {
    std::lock_guard lock(g_lock);
    return g_hosting ? Everyone(g_session) : g_session.everyone;
}

bool lan::HostRules(Rules& rules) {
    std::lock_guard lock(g_lock);
    rules = g_session.rules;
    return g_session.has_rules;
}

Match lan::LastMatch() {
    std::lock_guard lock(g_lock);
    return g_session.match;
}

void lan::SetBack() {
    std::lock_guard lock(g_lock);
    if (g_session.back == g_session.match.number) return;
    g_session.back = g_session.match.number;
    g_session.tell_now = true;
}

uint32_t lan::HostBack() {
    std::lock_guard lock(g_lock);
    return g_session.back;
}

bool lan::MatchTime(float& played, float& limit) {
    std::lock_guard lock(g_lock);
    int64_t since = Now() - g_session.match_heard;
    played = g_session.played + float(since) / 1000;
    limit = g_session.limit;
    return limit > 0 && since < 2 * kListsEvery;
}

void lan::SetScores(const Scores& scores) {
    std::lock_guard lock(g_lock);
    g_session.scores = scores;
}

bool lan::HostScores(Scores& scores) {
    std::lock_guard lock(g_lock);
    scores = g_session.scores;
    return g_session.match.number && Now() - g_session.match_heard < 2 * kListsEvery;
}

void lan::SetObjectives(const Objectives& objectives) {
    std::lock_guard lock(g_lock);
    g_session.objectives = objectives;
    if (g_session.objectives.things.size() > kMostThings) g_session.objectives.things.resize(kMostThings);
}

void lan::SetDoors(const std::vector<Door>& doors) {
    std::lock_guard lock(g_lock);
    auto same = [](const Door& a, const Door& b) { return a.index == b.index && a.state == b.state && a.phase == b.phase; };
    if (!std::ranges::equal(doors, g_session.doors, same)) g_session.doors_moved = Now();
    g_session.doors = doors;
    if (g_session.doors.size() > kMostDoors) g_session.doors.resize(kMostDoors);
}

void lan::UseDoor(uint8_t local, uint8_t index, bool opens) {
    std::lock_guard lock(g_lock);
    UseTold told{g_session.match.number, ++g_session.next_use, {Me(), local, index, opens}};
    g_session.uses.push_back({told, Now() + kUseTold});
    if (g_session.uses.size() > kMostUses) g_session.uses.pop_front();
}

bool lan::HostDoors(std::vector<Door>& doors, float& ago) {
    std::lock_guard lock(g_lock);
    doors = g_session.doors;
    ago = std::clamp(float(Clock() - g_session.doors_time) / 1000, 0.0f, float(kDoorsLate) / 1000);
    return g_session.match.number && Now() - g_session.doors_heard < kDoorsLate;
}

std::vector<DoorUse> lan::DoorUses() {
    std::lock_guard lock(g_lock);
    return std::exchange(g_session.used, {});
}

void lan::SetTouches(const std::vector<Touch>& touches) {
    std::lock_guard lock(g_lock);
    g_session.touches = touches;
    if (g_session.touches.size() > kMostThings) g_session.touches.resize(kMostThings);
}

void lan::SetVehicles(const std::vector<Vehicle>& vehicles) {
    std::lock_guard lock(g_lock);
    g_session.vehicles = vehicles;
    if (g_session.vehicles.size() > kMostVehicles) g_session.vehicles.resize(kMostVehicles);
}

std::vector<Vehicle> lan::Vehicles() {
    std::lock_guard lock(g_lock);
    std::erase_if(g_session.heard_vehicles, [](const auto& v) { return v.match != g_session.match.number || Now() - v.when > kVehicleKept; });
    std::vector<Vehicle> all;
    for (const auto& v : g_session.heard_vehicles) all.push_back(v.vehicle);
    return all;
}

bool lan::HostObjectives(Objectives& objectives) {
    std::lock_guard lock(g_lock);
    objectives = g_session.objectives;
    return g_session.match.number && Now() - g_session.objectives_heard < 2 * kListsEvery;
}

std::vector<Touch> lan::Touches() {
    std::lock_guard lock(g_lock);
    std::erase_if(g_session.touched, [](const auto& t) { return Now() - t.second > kTouchKept; });
    std::vector<Touch> all;
    for (const auto& [t, when] : g_session.touched) all.push_back(t);
    return all;
}

bool lan::HasLeft(uint8_t peer) {
    std::lock_guard lock(g_lock);
    if (g_hosting) return peer && !g_session.peers.count(peer);
    return peer && std::ranges::none_of(g_session.everyone, [&](const Player& p) { return p.peer == peer; });
}

bool lan::Where(uint16_t key, int64_t ago, Body& body) {
    std::lock_guard lock(g_lock);
    auto found = g_session.tracks.find(key);
    if (found == g_session.tracks.end() || found->second.places.empty()) return false;
    const Track& t = found->second;
    int64_t time = Clock() - int64_t(t.delay) - ago;
    const std::deque<Place>& p = t.places;
    size_t after = 0;
    while (after < p.size() && p[after].time < time) after++;
    if (after == 0 || p.size() < 2) {
        body = (after == 0 ? p.front() : p.back()).body;
        return true;
    }
    size_t to = std::min(after, p.size() - 1);
    const Place &a = p[to - 1], &b = p[to];
    if (FarApart(a.body, b.body)) {
        body = time < b.time ? a.body : b.body;
        return true;
    }
    // past the newest place it goes on as it went, for a moment
    float part = float(std::min(time, b.time + kMostGuess) - a.time) / float(std::max<int64_t>(1, b.time - a.time));
    body = Between(a.body, b.body, part);
    return true;
}

bool lan::HookOf(uint16_t key, float at[3]) {
    std::lock_guard lock(g_lock);
    for (const auto& [hook, when] : g_session.heard_hooks)
        if (Key(hook.peer, hook.local) == key && Now() - when < kHookKept) return std::memcpy(at, hook.at, sizeof hook.at), true;
    return false;
}

int64_t lan::Behind(uint16_t key) {
    std::lock_guard lock(g_lock);
    auto found = g_session.tracks.find(key);
    return found == g_session.tracks.end() ? 0 : int64_t(found->second.delay);
}

void lan::Forget(uint16_t key) {
    std::lock_guard lock(g_lock);
    g_session.tracks.erase(key);
    g_session.latest.erase(key);
}

void lan::Send(Event event) {
    std::lock_guard lock(g_lock);
    event.origin = Me();
    event.id = ++g_session.next_event;
    event.time = uint32_t(Clock());
    Spread(g_session, event);
}

std::vector<Event> lan::TakeEvents() {
    std::lock_guard lock(g_lock);
    return std::exchange(g_session.arrived, {});
}

std::string lan::CleanChat(std::string_view text) {
    constexpr uint8_t kFirstAccented = 0xA1, kSoftHyphen = 0xAD;
    std::string clean;
    for (char ch : text) {
        auto c = uint8_t(ch);
        bool shown = (c >= ' ' && c <= '~') || (c >= kFirstAccented && c != kSoftHyphen);
        if (!shown || clean.size() >= kMostChat) continue;
        if (c == ' ' && (clean.empty() || clean.back() == ' ')) continue;
        clean += ch;
    }
    while (!clean.empty() && clean.back() == ' ') clean.pop_back();
    return clean;
}

bool lan::TeamsPlay() {
    std::lock_guard lock(g_lock);
    return g_on && HasTeams(g_session);
}

bool lan::Say(uint8_t local, bool team, const std::string& text) {
    std::lock_guard lock(g_lock);
    Session& s = g_session;
    std::string clean = CleanChat(text);
    if (!g_on || g_me < 0 || clean.empty() || !s.own_chat.Take()) return false;
    if (g_hosting) {
        PassOn(s, 0, local, team, clean);
        return true;
    }
    std::vector<Player> players = Present(s);
    auto who = std::ranges::find_if(players, [&](const Player& p) { return p.peer == g_me && p.local == local; });
    if (who == players.end() || s.chat.out.size() >= kMostChatWaiting) return false;
    team = team && HasTeams(s);
    ChatLine line{0, 0, who->peer, local, team, uint8_t(clean.size()), {}};
    std::memcpy(line.text, clean.data(), clean.size());
    PutOut(s, s.chat, line);
    s.said.push_back({*who, team, clean});
    return true;
}

std::vector<Said> lan::TakeSaid() {
    std::lock_guard lock(g_lock);
    return std::exchange(g_session.said, {});
}

bool lan::TakeChatLost() {
    std::lock_guard lock(g_lock);
    return std::exchange(g_session.chat_lost, false);
}

void lan::TellApart(std::vector<Player>& players) {
    for (size_t i = 0; i < players.size(); i++) {
        std::string name = players[i].name;
        auto taken = [&](const std::string& n) {
            return std::any_of(players.begin(), players.begin() + i, [&](const Player& p) { return n == p.name; });
        };
        std::string shown = name;
        for (int n = 2; taken(shown); n++) shown = name.substr(0, sizeof(Player::name) - 4) + " " + std::to_string(n);
        strncpy_s(players[i].name, shown.c_str(), _TRUNCATE);
    }
}
