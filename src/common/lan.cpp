// The network side of a LAN match, over the internet too (online.h): one UDP socket and its thread. Places go 30 times
// a second and may be lost; hits, shots and deaths are sent again until they are acknowledged. Each place carries the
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

#include "common/lan.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#include "common/online.h"
#include "common/options.h"
#include "core/log.h"

namespace {

using namespace lan;

constexpr uint32_t kMagic = 0x334C464E;  // NFL and the version: copies of another do not meet
constexpr uint16_t kPort = 27788;
constexpr int64_t kBodiesEvery = 33, kListsEvery = 400, kPingEvery = 500, kHelloEvery = 500, kQueryEvery = 1000;  // ms
constexpr int64_t kGone = 5000, kHostQuiet = 2500, kGameGone = 3500;
constexpr int64_t kResend = 120, kResendOnline = 250, kGiveUp = 4800;  // less than until a copy is gone
constexpr float kLeastDelay = 60, kMostDelay = 350;
constexpr int64_t kMostGuess = 250;  // past the newest place
constexpr size_t kKeptPlaces = 32;
constexpr int kMostPeers = 6;
constexpr uint32_t kMostSeen = 4096;
constexpr size_t kMostPacket = 1400;

enum class Type : uint8_t { Hello = 1, Welcome, Bodies, Ping, Pong, Players, Lobby, Match, Event, Ack, Query, Answer, Bye };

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
struct Answer {
    char host[24];
    char map[32];
    uint32_t players;
};
struct MatchHead {
    uint32_t number;
    float played, limit;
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
struct Peer {
    sockaddr_in address{};
    int64_t heard = 0;
    std::vector<Player> players;
};
struct Unacknowledged {
    Event event;
    sockaddr_in to;
    int64_t next, until;
};

// all of a session, under g_lock
struct Session {
    SOCKET socket = INVALID_SOCKET;
    sockaddr_in host{};
    int64_t host_heard = 0;
    std::string map;
    Rules rules{};
    bool has_rules = false;
    std::vector<Player> mine, everyone;
    std::vector<std::pair<uint8_t, Body>> bodies;
    std::map<uint8_t, Peer> peers;  // the host's
    std::set<uint8_t> left;
    std::map<uint16_t, Entry> latest;  // the host's, to pass on
    std::map<uint16_t, Track> tracks;
    Match match;
    float played = 0, limit = 0;
    int64_t match_heard = -kGone;
    std::vector<Event> arrived;
    std::set<uint32_t> seen;
    std::deque<uint32_t> seen_order;
    std::vector<Unacknowledged> waiting;
    uint32_t next_event = 0;
    bool tell_now = false;
};
std::mutex g_lock;
Session g_session;
std::thread g_thread;
std::atomic<bool> g_on{false}, g_hosting{false}, g_online{false}, g_quit{false};
std::atomic<int> g_me{-1};
std::atomic<int64_t> g_ahead{0};  // the host's clock over ours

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

SOCKET OpenSocket(uint16_t port) {
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return s;
    sockaddr_in here{};
    here.sin_family = AF_INET;
    here.sin_port = htons(port);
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
        if (!g_online || !online::Send(s, to, bytes_.data(), bytes_.size()))
            sendto(s, bytes_.data(), int(bytes_.size()), 0, reinterpret_cast<const sockaddr*>(&to), sizeof to);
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

std::vector<Player> TakePlayers(Reader& in, size_t count) {
    std::vector<Player> players = in.TakeAll<Player>(count);
    for (Player& p : players) p.name[sizeof p.name - 1] = 0;
    return players;
}

// "Bond", then "Bond 2"
void TellApart(std::vector<Player>& players) {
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

// the host's players, the guests', then the host's computer players, as many as each copy has room for
std::vector<Player> Everyone(const Session& s) {
    constexpr uint8_t kFirstComputer = 4;
    constexpr size_t kMostOthers = 6;  // the game's places for bots
    std::vector<Player> all;
    for (const Player& p : s.mine)
        if (p.local < kFirstComputer) all.push_back(p);
    size_t fewest = all.size();  // of one copy's own
    for (const auto& [number, peer] : s.peers) {
        size_t own = peer.players.size();
        if (!own || all.size() + own - std::min(fewest, own) > kMostOthers) continue;
        fewest = std::min(fewest, own);
        all.insert(all.end(), peer.players.begin(), peer.players.end());
    }
    for (const Player& p : s.mine)
        if (p.local >= kFirstComputer && all.size() - fewest < kMostOthers) all.push_back(p);
    TellApart(all);
    return all;
}

int64_t Resend() { return g_online ? kResendOnline : kResend; }

// what the game can take, whoever sent it
bool Sound(const Body& b) {
    constexpr float kFar = 5000;  // metres
    for (float at : b.at)
        if (!(std::abs(at) < kFar)) return false;
    constexpr uint16_t kPostures = 0x77;
    return b.posture < kPostures && std::abs(b.yaw) < 100 && std::abs(b.pitch) <= 1 && b.crouch >= 0 && b.crouch <= 1;
}

void KeepPlace(Session& s, const Entry& e) {
    if (e.peer == uint8_t(g_me.load()) || !Sound(e.body)) return;
    Track& t = s.tracks[Key(e.peer, e.local)];
    if (!t.places.empty() && int64_t(e.time) <= t.places.back().time) return;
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

void TakeEvent(Session& s, const Event& e, const sockaddr_in& from) {
    Packet ack(Type::Ack, Now());
    ack.Add(IdOf(e));
    ack.SendTo(s.socket, from);
    if (!s.seen.insert(IdOf(e)).second) return;
    s.seen_order.push_back(IdOf(e));
    if (s.seen_order.size() > kMostSeen) {
        s.seen.erase(s.seen_order.front());
        s.seen_order.pop_front();
    }
    s.arrived.push_back(e);
    if (g_hosting) Spread(s, e);
}

void Drop(Session& s, uint8_t number) {
    LOGR("lan: guest %u left", number);
    s.peers.erase(number);
    s.left.insert(number);
    std::erase_if(s.latest, [&](const auto& l) { return l.first >> 8 == number; });
    s.tell_now = true;
}

void Welcome(Session& s, const sockaddr_in& from) {
    uint8_t number = 0;
    for (const auto& [n, peer] : s.peers)
        if (Same(peer.address, from)) number = n;
    if (!number) {
        if (s.peers.size() >= kMostPeers) return;
        // a number is not given again: the one who had it may still be in the match as left
        number = 1;
        while (s.peers.count(number) || s.left.count(number)) number++;
        LOGR("lan: guest %u joined", number);
        s.peers[number].address = from;
    }
    s.peers[number].heard = Now();
    Packet packet(Type::Welcome, Now());
    packet.Add(number);
    packet.SendTo(s.socket, from);
    s.tell_now = true;
}

void TellHostInfo(Session& s, const sockaddr_in& to) {
    Answer answer{};
    char name[MAX_COMPUTERNAME_LENGTH + 1] = "NightFire";
    DWORD size = sizeof name;
    GetComputerNameA(name, &size);
    strncpy_s(answer.host, name, _TRUNCATE);
    strncpy_s(answer.map, s.map.c_str(), _TRUNCATE);
    for (const Player& p : Everyone(s)) answer.players += p.local < 4;
    Packet packet(Type::Answer, Now());
    packet.Add(answer);
    packet.SendTo(s.socket, to);
}

void HostTakes(Session& s, const Header& h, Reader& in, const sockaddr_in& from) {
    if (h.type == Type::Query) return TellHostInfo(s, from);
    if (h.type == Type::Hello) return Welcome(s, from);
    auto found = s.peers.find(h.peer);
    if (found == s.peers.end() || !Same(found->second.address, from)) return;
    Peer& peer = found->second;
    peer.heard = Now();
    if (h.type == Type::Bye) return Drop(s, h.peer);
    if (h.type == Type::Ping) {
        Packet packet(Type::Pong, Now());
        packet.Add(h.time);
        packet.SendTo(s.socket, from);
    } else if (h.type == Type::Players) {
        std::vector<Player> players = TakePlayers(in, std::min<size_t>(h.count, 4));
        for (Player& p : players) p.peer = h.peer;
        s.tell_now |= players.size() != peer.players.size();
        peer.players = std::move(players);
    } else if (h.type == Type::Bodies) {
        for (Entry e : in.TakeAll<Entry>(h.count)) {
            e.peer = h.peer;
            int64_t behind = Now() - int64_t(e.time);
            if (behind < -50 || behind > 2000) e.time = uint32_t(Now());
            KeepPlace(s, e);
            s.latest[Key(e.peer, e.local)] = e;
        }
    }
}

void GuestTakes(Session& s, const Header& h, Reader& in, const sockaddr_in& from) {
    if (!Same(from, s.host)) return;
    s.host_heard = Now();
    if (h.type == Type::Welcome) {
        uint8_t number = in.Take<uint8_t>();
        if (!in.Good() || g_me == number) return;
        g_me = number;
        g_ahead = int64_t(h.time) - Now();
        s.tell_now = true;
        LOGR("lan: joined the host as guest %u", number);
    } else if (h.type == Type::Pong) {
        int64_t sent = in.Take<uint32_t>(), trip = Now() - sent;
        if (!in.Good() || trip < 0 || trip > 2000) return;
        int64_t ahead = int64_t(h.time) - (sent + trip / 2);
        g_ahead = std::abs(ahead - g_ahead) > 200 ? ahead : g_ahead + (ahead - g_ahead) / 8;
    } else if (h.type == Type::Lobby) {
        Rules rules = in.Take<Rules>();
        std::vector<Player> players = TakePlayers(in, h.count);
        if (!in.Good()) return;
        s.rules = rules;
        s.has_rules = true;
        s.everyone = std::move(players);
    } else if (h.type == Type::Match) {
        MatchHead head = in.Take<MatchHead>();
        std::vector<Player> players = TakePlayers(in, h.count);
        if (!in.Good()) return;
        s.match = {head.number, head.rules, std::move(players)};
        s.played = head.played;
        s.limit = head.limit;
        s.match_heard = Now();
    } else if (h.type == Type::Bodies) {
        for (const Entry& e : in.TakeAll<Entry>(h.count)) KeepPlace(s, e);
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
        if (in.Good() && known) TakeEvent(s, e, from);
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
    char data[kMostPacket];
    for (;;) {
        sockaddr_in from{};
        int length = sizeof from;
        int size = recvfrom(s.socket, data, sizeof data, 0, reinterpret_cast<sockaddr*>(&from), &length);
        // a copy that has gone makes the next read fail, not those after it
        if (size < 0 && WSAGetLastError() == WSAECONNRESET) continue;
        if (size < 0) return;
        if (g_online && !online::Sort(s.socket, data, size_t(size), from)) continue;
        Take(s, data, size_t(size), from);
    }
}

std::vector<Entry> MyBodies(const Session& s) {
    std::vector<Entry> all;
    for (const auto& [local, body] : s.bodies) all.push_back({uint8_t(g_me.load()), local, 0, uint32_t(Clock()), body});
    return all;
}

Packet BodiesPacket(const std::vector<Entry>& entries) {
    Packet packet(Type::Bodies, Now(), entries.size());
    for (const Entry& e : entries) packet.Add(e);
    return packet;
}

Packet LobbyPacket(const Session& s) {
    std::vector<Player> all = Everyone(s);
    Packet packet(Type::Lobby, Now(), all.size());
    packet.Add(s.rules);
    for (const Player& p : all) packet.Add(p);
    return packet;
}

Packet MatchPacket(const Session& s) {
    Packet packet(Type::Match, Now(), s.match.players.size());
    packet.Add(MatchHead{s.match.number, s.played, s.limit, s.match.rules});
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
    for (auto it = s.peers.begin(); it != s.peers.end();) {
        auto peer = it++;
        if (Now() - peer->second.heard > kGone) Drop(s, peer->first);
    }
    if (bodies.Due()) {
        std::vector<Entry> all = MyBodies(s);
        for (const auto& [key, entry] : s.latest) all.push_back(entry);
        Packet packet = BodiesPacket(all);
        for (const auto& [number, peer] : s.peers) packet.SendTo(s.socket, peer.address);
    }
    if (!lists.Due(s.tell_now)) return;
    s.tell_now = false;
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
    if (bodies.Due()) BodiesPacket(MyBodies(s)).SendTo(s.socket, s.host);
    if (pings.Due()) Packet(Type::Ping, Now()).SendTo(s.socket, s.host);
    if (!lists.Due(s.tell_now)) return;
    s.tell_now = false;
    Packet packet(Type::Players, Now(), s.mine.size());
    for (const Player& p : s.mine) packet.Add(p);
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
    SOCKET s = OpenSocket(host ? kPort : 0);
    if (s == INVALID_SOCKET && over_internet) s = OpenSocket(0);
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
    }
    g_hosting = host;
    g_online = over_internet;
    g_me = host ? 0 : -1;
    g_ahead = 0;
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
        Answer answer = in.Take<Answer>();
        if (!in.Good() || h.magic != kMagic || h.type != Type::Answer) continue;
        answer.host[sizeof answer.host - 1] = answer.map[sizeof answer.map - 1] = 0;
        Game game{answer.host, answer.map, answer.players, from.sin_addr.s_addr, ntohs(from.sin_port)};
        std::lock_guard lock(g_finder.lock);
        // this PC answers from two addresses
        auto known = std::ranges::find_if(g_finder.games, [&](const auto& g) { return g.first.host == game.host; });
        if (known == g_finder.games.end()) {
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

bool lan::Connected() {
    std::lock_guard lock(g_lock);
    return g_on && g_me >= 0 && (g_hosting || Now() - g_session.host_heard < kGone);
}

void lan::Host() { Open(true, 0, 0); }
void lan::Join(uint32_t ip, uint16_t port) { Open(false, ip, port); }

// copies of another version do not meet: the server tells them so
void lan::HostOnline() {
    Open(true, 0, 0, true);
    if (g_on) online::Host(std::to_string(kMagic));
}

void lan::JoinOnline(const std::string& code) {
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
    return games;
}

void lan::SetPlayers(const std::vector<Player>& players) {
    std::lock_guard lock(g_lock);
    g_session.tell_now |= players.size() != g_session.mine.size() ||
                          (!players.empty() && std::memcmp(players.data(), g_session.mine.data(), players.size() * sizeof(Player)));
    g_session.mine = players;
}

void lan::SetBodies(const std::vector<std::pair<uint8_t, Body>>& bodies) {
    std::lock_guard lock(g_lock);
    g_session.bodies = bodies;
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

bool lan::MatchTime(float& played, float& limit) {
    std::lock_guard lock(g_lock);
    int64_t since = Now() - g_session.match_heard;
    played = g_session.played + float(since) / 1000;
    limit = g_session.limit;
    return limit > 0 && since < 2 * kListsEvery;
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
