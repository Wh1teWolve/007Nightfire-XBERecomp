#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "common/online.h"

#include <winsock2.h>
#include <windows.h>
#include <winhttp.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <random>
#include <sstream>
#include <thread>

#include "common/options.h"
#include "core/log.h"

#pragma comment(lib, "winhttp.lib")

namespace {

using namespace online;

constexpr const char* kServer = "wss://nightfire-online.wh1tewolf.workers.dev";
constexpr std::string_view kLetters = "BCDFGHJKLMNPQRSTVWXZ";  // a code's, as the server's
constexpr size_t kCodeLength = 6;
// why the server closed a connection
constexpr USHORT kGone = 4000, kFull = 4001, kVersion = 4002, kTaken = 4003;

constexpr int64_t kTryEvery = 200, kTryFor = 15000, kTrySlowly = 3000;  // ms: for a way to an address
constexpr int64_t kCheckEvery = 400, kDeadAfter = 1800;                 // and whether it still is one
constexpr int64_t kAskAddressEvery = 15000, kAskAddressAgain = 500;
constexpr int64_t kForgetAfter = 30000;
constexpr size_t kMostLinks = 24, kMostPlaces = 12, kMostQueued = 256, kMostLocal = 5;
constexpr uint32_t kPunchMagic = 0x3150464E;  // NFP1

enum class PunchKind : uint32_t { Ask = 1, Answer };
struct Punch {
    uint32_t magic;
    PunchKind kind;
    uint64_t token;
};

int64_t Clock() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

bool Same(const sockaddr_in& a, const sockaddr_in& b) {
    return a.sin_addr.s_addr == b.sin_addr.s_addr && a.sin_port == b.sin_port;
}

// 0.0.0.n, which no packet comes from
sockaddr_in MadeUp(uint8_t link) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(link);
    return a;
}

// a home network's, or this PC's
bool Private(const sockaddr_in& a) {
    uint32_t ip = ntohl(a.sin_addr.s_addr);
    return ip >> 24 == 10 || ip >> 24 == 127 || ip >> 20 == 0xAC1 || ip >> 16 == 0xC0A8 || ip >> 16 == 0xA9FE;
}

std::string Written(const sockaddr_in& a) {
    char ip[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, &a.sin_addr, ip, sizeof ip);
    return std::string(ip) + ":" + std::to_string(ntohs(a.sin_port));
}

bool ReadAddress(const std::string& text, sockaddr_in& a) {
    size_t colon = text.find(':');
    if (colon == std::string::npos || text.size() - colon > 6) return false;
    int port = std::atoi(text.c_str() + colon + 1);
    a = {};
    a.sin_family = AF_INET;
    a.sin_port = htons(uint16_t(port));
    if (port < 1 || port > 0xFFFF || inet_pton(AF_INET, text.substr(0, colon).c_str(), &a.sin_addr) != 1) return false;
    uint32_t first = ntohl(a.sin_addr.s_addr) >> 24;
    return first != 0 && first < 224;  // one PC's
}

// one of the other PCs
struct Link {
    uint8_t id = 0;        // of its made-up address
    uint8_t number = 0;    // at the server, 0 while it is not connected there
    uint64_t token = 0;    // known to its two ends only
    struct PlaceToTry {
        sockaddr_in address;
        bool proven = false;  // it has come from there with the token
    };
    std::vector<PlaceToTry> places;
    sockaddr_in direct{};
    int64_t answered = 0;  // when direct last was
    int64_t since = 0;     // when the places last changed
    int64_t next = 0;
    int64_t used = 0;
    bool was_live = false;

    bool Live() const { return answered && Clock() - answered < kDeadAfter; }
    PlaceToTry* Find(const sockaddr_in& a) {
        auto found = std::ranges::find_if(places, [&](const PlaceToTry& p) { return ::Same(p.address, a); });
        return found == places.end() ? nullptr : &*found;
    }
    void Add(const sockaddr_in& a) {
        if (!Find(a) && places.size() < kMostPlaces) places.push_back({a});
    }
};

struct Message {
    bool text;
    std::vector<char> bytes;
};
struct Passed {
    sockaddr_in from;
    std::vector<char> bytes;
};

// All of one room. Its threads hold it too, as a call to the server can outlast the match.
struct Room {
    std::mutex lock;
    std::condition_variable wake;
    bool quit = false;
    bool hosting = false;
    std::string code, key, version;
    State state = State::Connecting;
    Problem problem = Problem::None;
    HINTERNET socket = nullptr;  // while connected
    std::deque<Message> out;
    std::deque<Passed> in;
    std::vector<Link> links;
    std::vector<sockaddr_in> here;       // where this PC can be reached
    std::vector<sockaddr_in> questioned;  // who can tell this PC's address on the internet
    size_t questions = 0;                 // put before there was an answer
    std::array<uint8_t, 12> question{};
    sockaddr_in outside{};
    uint16_t port = 0;  // the socket's
    int64_t next_question = 0;

    Link* Find(uint64_t token) { return At([&](const Link& l) { return l.token == token; }); }
    Link* Numbered(uint8_t n) { return At([&](const Link& l) { return n && l.number == n; }); }
    Link* At(const sockaddr_in& a) {
        return At([&](const Link& l) { return Same(MadeUp(l.id), a); });
    }
    template <class F>
        requires std::predicate<F, const Link&>
    Link* At(F is) {
        auto found = std::ranges::find_if(links, is);
        return found == links.end() ? nullptr : &*found;
    }
};
std::mutex g_lock;  // of the pointer
std::shared_ptr<Room> g_room;

std::shared_ptr<Room> Current() {
    std::lock_guard lock(g_lock);
    return g_room;
}

uint64_t Random() {
    static std::random_device source;
    return uint64_t(source()) << 32 | source();
}

std::string Hex(uint64_t value) {
    char text[17];
    std::snprintf(text, sizeof text, "%016llx", static_cast<unsigned long long>(value));
    return text;
}

// ---- what the PCs tell each other by way of the server ----

void Queue(Room& r, bool text, std::vector<char> bytes) {
    if (!r.socket) return;
    if (r.out.size() >= kMostQueued) {
        if (!text) return;  // packets may be lost
        r.out.pop_front();
    }
    r.out.push_back({text, std::move(bytes)});
    r.wake.notify_all();
}

void TellWhere(Room& r, const Link& l) {
    if (r.hosting && !l.number) return;
    std::string text = "here " + (r.hosting ? std::to_string(l.number) + " " : "") + Hex(l.token);
    for (const sockaddr_in& a : r.here) text += " " + Written(a);
    Queue(r, true, {text.begin(), text.end()});
}

void TellAllWhere(Room& r) {
    for (const Link& l : r.links) TellWhere(r, l);
}

// "here", the guest's number to the host, its token and its addresses
void HearWhere(Room& r, std::istringstream& words) {
    int number = 0;
    std::string token_text, place;
    if (r.hosting) words >> number;
    words >> token_text;
    uint64_t token = std::strtoull(token_text.c_str(), nullptr, 16);
    if (!token || number < 0 || number > 0xFF) return;
    Link* l = r.Find(token);
    if (!l) {
        if (!r.hosting || r.links.size() >= kMostLinks) return;
        uint8_t id = 1;
        while (r.At(MadeUp(id))) id++;
        r.links.push_back({});
        l = &r.links.back();
        l->id = id;
        l->token = token;
    }
    if (r.hosting) l->number = uint8_t(number);
    l->used = l->since = Clock();
    l->next = 0;
    std::erase_if(l->places, [](const Link::PlaceToTry& p) { return !p.proven; });
    sockaddr_in a;
    while (words >> place)
        if (ReadAddress(place, a)) l->Add(a);
    if (r.hosting) TellWhere(r, *l);
}

void TakeText(Room& r, const std::string& text) {
    std::istringstream words(text);
    std::string what;
    words >> what;
    if (what == "code") {
        words >> r.code;
        r.state = State::Ready;
        LOGR("online: the room is open");
    } else if (what == "joined") {
        r.state = State::Ready;
        LOGR("online: in the room");
        TellAllWhere(r);
    } else if (what == "here") {
        HearWhere(r, words);
    } else if (what == "gone") {
        int number = 0;
        words >> number;
        if (Link* l = r.Numbered(uint8_t(number))) l->number = 0;
    }
}

void TakePacket(Room& r, const char* data, size_t size) {
    if (size < 2 || r.in.size() >= kMostQueued) return;
    Link* l = r.hosting ? r.Numbered(uint8_t(data[0])) : r.links.data();
    if (!l) return;
    l->used = Clock();
    if (r.hosting) data++, size--;
    r.in.push_back({MadeUp(l->id), {data, data + size}});
}

// ---- the connection to the server ----

struct Handle {
    HINTERNET h = nullptr;
    Handle(HINTERNET from) : h(from) {}
    ~Handle() {
        if (h) WinHttpCloseHandle(h);
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    operator HINTERNET() const { return h; }
};

std::wstring Wide(const std::string& ascii) { return {ascii.begin(), ascii.end()}; }

// null when the server cannot be reached
HINTERNET Connect(Room& r, HINTERNET session) {
    std::string server = game::Opt().online_server.empty() ? kServer : game::Opt().online_server;
    bool secure = !server.starts_with("ws://");
    std::string path = r.hosting ? "/host" : "/join";
    std::string headers;
    {
        std::lock_guard lock(r.lock);
        if (!r.code.empty()) path += "/" + r.code;
        headers = "X-Version: " + r.version + "\r\n" + (r.hosting ? "X-Key: " + r.key + "\r\n" : "");
    }
    size_t name = server.find("://");
    std::string host = name == std::string::npos ? server : server.substr(name + 3);
    INTERNET_PORT port = secure ? 443 : 80;
    if (size_t colon = host.find(':'); colon != std::string::npos) {
        port = INTERNET_PORT(std::atoi(host.c_str() + colon + 1));
        host.resize(colon);
    }
    Handle connection = WinHttpConnect(session, Wide(host).c_str(), port, 0);
    if (!connection) return nullptr;
    Handle request = WinHttpOpenRequest(connection, L"GET", Wide(path).c_str(), nullptr, WINHTTP_NO_REFERER,
                                        WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0);
    DWORD status = 0, size = sizeof status;
    if (!request || !WinHttpSetOption(request, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0) ||
        !WinHttpSendRequest(request, Wide(headers).c_str(), DWORD(-1), nullptr, 0, 0, 0) ||
        !WinHttpReceiveResponse(request, nullptr) ||
        !WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size,
                             nullptr) ||
        status != HTTP_STATUS_SWITCH_PROTOCOLS) {
        LOGR("online: the server did not answer (status %lu, error %lu)", status, GetLastError());
        return nullptr;
    }
    HINTERNET socket = WinHttpWebSocketCompleteUpgrade(request, 0);
    DWORD never = 0;
    if (socket) WinHttpSetOption(socket, WINHTTP_OPTION_RECEIVE_TIMEOUT, &never, sizeof never);
    return socket;
}

// why the server ended it, 0 when the connection was lost
USHORT Receive(Room& r, HINTERNET socket) {
    std::vector<char> message;
    char part[2048];
    for (;;) {
        DWORD size = 0;
        WINHTTP_WEB_SOCKET_BUFFER_TYPE type;
        if (WinHttpWebSocketReceive(socket, part, sizeof part, &size, &type) != NO_ERROR) return 0;
        if (type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) {
            USHORT why = 0;
            DWORD read = 0;
            WinHttpWebSocketQueryCloseStatus(socket, &why, nullptr, 0, &read);
            return why;
        }
        message.insert(message.end(), part, part + size);
        if (message.size() > 0x4000) return 0;
        bool text = type == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE;
        if (!text && type != WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE) continue;
        std::lock_guard lock(r.lock);
        if (r.quit) return 0;
        if (text) TakeText(r, {message.begin(), message.end()});
        else TakePacket(r, message.data(), message.size());
        message.clear();
    }
}

void SendQueued(Room& r, HINTERNET socket) {
    std::unique_lock lock(r.lock);
    for (;;) {
        r.wake.wait(lock, [&] { return !r.out.empty() || r.quit || r.socket != socket; });
        if (r.socket != socket) return;
        if (r.quit) {  // the server's answer ends Receive
            lock.unlock();
            WinHttpWebSocketShutdown(socket, WINHTTP_WEB_SOCKET_SUCCESS_CLOSE_STATUS, nullptr, 0);
            return;
        }
        Message m = std::move(r.out.front());
        r.out.pop_front();
        lock.unlock();
        auto type = m.text ? WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE : WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE;
        bool sent = WinHttpWebSocketSend(socket, type, m.bytes.data(), DWORD(m.bytes.size())) == NO_ERROR;
        lock.lock();
        if (!sent) return;
    }
}

void FindQuestioned(Room& r) {
    constexpr std::pair<const char*, const char*> kServers[] = {{"stun.cloudflare.com", "3478"}, {"stun.l.google.com", "19302"}};
    for (auto [name, port] : kServers) {
        addrinfo want{}, *found = nullptr;
        want.ai_family = AF_INET;
        want.ai_socktype = SOCK_DGRAM;
        if (getaddrinfo(name, port, &want, &found) != 0) continue;
        std::lock_guard lock(r.lock);
        r.questioned.push_back(*reinterpret_cast<const sockaddr_in*>(found->ai_addr));
        freeaddrinfo(found);
    }
}

// false when there is no use in trying again
bool TryAgain(Room& r, USHORT why) {
    bool was_ready = r.state == State::Ready;
    if (r.hosting && why == kTaken && !was_ready) {
        r.code.clear();
        return true;
    }
    if (was_ready && why != kGone) return true;
    if (was_ready) return false;  // the others may still be reached directly
    if (why == kGone || why == kFull || why == kVersion) {
        r.state = State::Failed;
        r.problem = why == kGone ? Problem::NoGame : why == kFull ? Problem::Full : Problem::OtherVersion;
        return false;
    }
    return true;
}

void Run(std::shared_ptr<Room> room) {
    Room& r = *room;
    std::thread([room] { FindQuestioned(*room); }).detach();
    Handle session = WinHttpOpen(L"Nightfire", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                 WINHTTP_NO_PROXY_BYPASS, 0);
    WinHttpSetTimeouts(session, 5000, 5000, 5000, 8000);
    constexpr int kTries = 2;       // before it is said to be unreachable
    constexpr int kLongestWait = 15;  // s
    int wait = 1, failed = 0;
    for (;;) {
        USHORT why = 0;
        if (Handle socket = Connect(r, session); socket) {
            failed = 0;
            {
                std::lock_guard lock(r.lock);
                if (r.quit) return;
                r.out.clear();
                r.socket = socket;
            }
            std::thread sender([&] { SendQueued(r, socket); });
            why = Receive(r, socket);
            {
                std::lock_guard lock(r.lock);
                r.socket = nullptr;
                r.wake.notify_all();
            }
            sender.join();
            LOGR("online: the connection to the server ended (%u)", why);
        } else {
            failed++;
        }
        std::unique_lock lock(r.lock);
        if (r.quit) return;
        if (!TryAgain(r, why)) return;
        if (r.state != State::Ready && failed >= kTries) {
            r.state = State::Failed;
            r.problem = Problem::Unreachable;
            return;
        }
        wait = failed ? std::min(wait * 2, kLongestWait) : 1;
        if (r.wake.wait_for(lock, std::chrono::seconds(wait), [&] { return r.quit; })) return;
    }
}

void Open(bool hosting, const std::string& code, const std::string& version) {
    Leave();
    auto room = std::make_shared<Room>();
    room->hosting = hosting;
    room->code = code;
    room->version = version;
    room->key = Hex(Random()) + Hex(Random());
    for (uint8_t& b : room->question) b = uint8_t(Random());
    if (!hosting) {
        Link host;
        host.id = 1;
        host.token = Random() | 1;
        room->links.push_back(host);
    }
    {
        std::lock_guard lock(g_lock);
        g_room = room;
    }
    std::thread(Run, room).detach();
}

// ---- this PC's address on the internet, asked of a STUN server (RFC 8489) ----

constexpr uint32_t kCookie = 0x2112A442;
constexpr size_t kStunHead = 20;

void AskAddress(Room& r, SOCKET s) {
    uint8_t ask[kStunHead] = {0, 1, 0, 0, 0x21, 0x12, 0xA4, 0x42};
    std::memcpy(ask + 8, r.question.data(), r.question.size());
    if (r.questioned.empty()) return;
    // the next one when the first does not answer; then the same, as a router may give each way out its own port
    constexpr size_t kTriesEach = 4;
    const sockaddr_in& to = r.questioned[r.questions / kTriesEach % r.questioned.size()];
    if (!r.outside.sin_port) r.questions++;
    sendto(s, reinterpret_cast<const char*>(ask), sizeof ask, 0, reinterpret_cast<const sockaddr*>(&to), sizeof to);
}

bool IsAnswer(const Room& r, const uint8_t* data, size_t size) {
    return size >= kStunHead && data[0] == 1 && data[1] == 1 && !std::memcmp(data + 8, r.question.data(), r.question.size());
}

void UpdateHere(Room& r) {
    std::vector<sockaddr_in> here;
    if (r.outside.sin_port) here.push_back(r.outside);
    char name[256] = {};
    addrinfo want{}, *found = nullptr;
    want.ai_family = AF_INET;
    want.ai_socktype = SOCK_DGRAM;
    if (gethostname(name, sizeof name) == 0 && getaddrinfo(name, nullptr, &want, &found) == 0) {
        for (const addrinfo* i = found; i && here.size() <= kMostLocal; i = i->ai_next) {
            sockaddr_in a = *reinterpret_cast<const sockaddr_in*>(i->ai_addr);
            a.sin_port = htons(r.port);
            here.push_back(a);
        }
        freeaddrinfo(found);
    }
    if (std::ranges::equal(here, r.here, Same)) return;
    r.here = std::move(here);
    TellAllWhere(r);
}

void TakeAnswer(Room& r, const uint8_t* data, size_t size) {
    constexpr uint16_t kXorMapped = 0x0020;
    for (size_t at = kStunHead; at + 4 <= size;) {
        uint16_t type = uint16_t(data[at] << 8 | data[at + 1]), length = uint16_t(data[at + 2] << 8 | data[at + 3]);
        const uint8_t* value = data + at + 4;
        at += 4 + (size_t(length) + 3) / 4 * 4;
        if (type != kXorMapped || length < 8 || at > size || value[1] != 1) continue;
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(uint16_t((value[2] << 8 | value[3]) ^ (kCookie >> 16)));
        uint32_t ip;
        std::memcpy(&ip, value + 4, sizeof ip);
        a.sin_addr.s_addr = ip ^ htonl(kCookie);
        r.next_question = Clock() + kAskAddressEvery;
        if (Same(a, r.outside)) return;
        r.outside = a;
        LOGR("online: this PC's address is known");
        return UpdateHere(r);
    }
}

// ---- the ways between the PCs ----

void SendPunch(SOCKET s, PunchKind kind, uint64_t token, const sockaddr_in& to) {
    Punch p{kPunchMagic, kind, token};
    sendto(s, reinterpret_cast<const char*>(&p), sizeof p, 0, reinterpret_cast<const sockaddr*>(&to), sizeof to);
}

void TakePunch(Room& r, SOCKET s, const Punch& p, const sockaddr_in& from) {
    Link* l = r.Find(p.token);
    if (!l) return;
    l->Add(from);
    Link::PlaceToTry* place = l->Find(from);
    if (!place) return;
    place->proven = true;
    if (p.kind == PunchKind::Ask) return SendPunch(s, PunchKind::Answer, p.token, from);
    if (l->Live() && !Same(l->direct, from)) return;  // the first to answer is the quickest
    l->direct = from;
    l->answered = l->used = Clock();
}

void KeepWay(Link& l, SOCKET s, int64_t now) {
    bool live = l.Live();
    if (live != l.was_live) LOGR("online: %u is reached %s", l.id, live ? "directly" : "through the server");
    if (l.was_live && !live) l.since = now;
    l.was_live = live;
    if (now < l.next) return;
    l.next = now + (live ? kCheckEvery : now - l.since < kTryFor ? kTryEvery : kTrySlowly);
    if (live) return SendPunch(s, PunchKind::Ask, l.token, l.direct);
    for (const Link::PlaceToTry& p : l.places) SendPunch(s, PunchKind::Ask, l.token, p.address);
}

}  // namespace

void online::Host(const std::string& version) { Open(true, "", version); }
void online::Join(const std::string& code, const std::string& version) { Open(false, code, version); }

void online::Leave() {
    std::shared_ptr<Room> room;
    {
        std::lock_guard lock(g_lock);
        room = std::exchange(g_room, nullptr);
    }
    if (!room) return;
    std::lock_guard lock(room->lock);
    room->quit = true;
    room->wake.notify_all();
}

bool online::On() { return Current() != nullptr; }

State online::Now() {
    auto r = Current();
    if (!r) return State::Off;
    std::lock_guard lock(r->lock);
    return r->state;
}

Problem online::Why() {
    auto r = Current();
    if (!r) return Problem::None;
    std::lock_guard lock(r->lock);
    return r->problem;
}

std::string online::Code() {
    auto r = Current();
    if (!r) return {};
    std::lock_guard lock(r->lock);
    return r->code;
}

std::optional<std::string> online::CleanCode(const std::string& typed) {
    std::string code;
    for (char c : typed) {
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
        if (kLetters.find(c) != std::string_view::npos) code += c;
        else if (c != ' ' && c != '-' && c != '\r' && c != '\n') return std::nullopt;
    }
    return code.size() == kCodeLength ? std::optional(code) : std::nullopt;
}

sockaddr_in online::HostAddress() { return MadeUp(1); }

void online::Tick(SOCKET s) {
    auto room = Current();
    if (!room) return;
    Room& r = *room;
    std::lock_guard lock(r.lock);
    int64_t now = Clock();
    if (!r.port) {
        sockaddr_in own{};
        int length = sizeof own;
        if (getsockname(s, reinterpret_cast<sockaddr*>(&own), &length) == 0) r.port = ntohs(own.sin_port);
        UpdateHere(r);
    }
    if (now >= r.next_question) {
        r.next_question = now + kAskAddressAgain;
        AskAddress(r, s);
    }
    for (Link& l : r.links) KeepWay(l, s, now);
    if (r.hosting)
        std::erase_if(r.links, [&](const Link& l) { return !l.number && !l.Live() && now - l.used > kForgetAfter; });
}

bool online::Send(SOCKET s, const sockaddr_in& to, const char* data, size_t size) {
    auto room = Current();
    if (!room || ntohl(to.sin_addr.s_addr) > 0xFF) return false;
    std::lock_guard lock(room->lock);
    Link* l = room->At(to);
    if (!l) return true;
    if (l->Live()) {
        sendto(s, data, int(size), 0, reinterpret_cast<const sockaddr*>(&l->direct), sizeof l->direct);
        return true;
    }
    std::vector<char> bytes;
    if (room->hosting) {
        if (!l->number) return true;
        bytes.push_back(char(l->number));
    }
    bytes.insert(bytes.end(), data, data + size);
    Queue(*room, false, std::move(bytes));
    return true;
}

bool online::Sort(SOCKET s, const char* data, size_t size, sockaddr_in& from) {
    auto room = Current();
    if (!room) return true;
    Room& r = *room;
    std::lock_guard lock(r.lock);
    const auto* bytes = reinterpret_cast<const uint8_t*>(data);
    if (IsAnswer(r, bytes, size)) {
        TakeAnswer(r, bytes, size);
        return false;
    }
    Punch p{};
    if (size == sizeof p) std::memcpy(&p, data, sizeof p);
    if (p.magic == kPunchMagic) {
        TakePunch(r, s, p, from);
        return false;
    }
    for (Link& l : r.links) {
        const Link::PlaceToTry* place = l.Find(from);
        if (!place || !place->proven) continue;
        l.used = Clock();
        from = MadeUp(l.id);
        return true;
    }
    return r.hosting && Private(from);  // from the host's own network
}

bool online::TakePassed(std::vector<char>& data, sockaddr_in& from) {
    auto room = Current();
    if (!room) return false;
    std::lock_guard lock(room->lock);
    if (room->in.empty()) return false;
    data = std::move(room->in.front().bytes);
    from = room->in.front().from;
    room->in.pop_front();
    return true;
}
