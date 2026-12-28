#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "common/online.h"

#include <winsock2.h>
#include <windows.h>
#include <bcrypt.h>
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
#include <sstream>
#include <thread>

#include "common/options.h"
#include "core/log.h"

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "winhttp.lib")

namespace {

using namespace online;

constexpr const char* kServer = "wss://nightfire-online.wh1tewolf.workers.dev";
constexpr std::string_view kLetters = "BCDFGHJKLMNPQRSTVWXZ";  // a code's, as the server's
constexpr size_t kCodeLength = 8;
// why the server closed a connection
constexpr USHORT kGone = 4000, kFull = 4001, kVersion = 4002, kTaken = 4003;

constexpr int64_t kTryEvery = 200, kTryFor = 15000, kTrySlowly = 3000;  // ms: for a way to an address
constexpr int64_t kCheckEvery = 400, kDeadAfter = 1800;                 // and whether it still is one
constexpr int64_t kAskAddressEvery = 15000, kAskAddressAgain = 500;
constexpr int64_t kForgetAfter = 30000;
constexpr int64_t kTryAfresh = 5000;  // at least between two rounds of tries a PC has another of ours make
constexpr int64_t kPassEvery = 50;    // packets go to the server together, as it counts messages
constexpr size_t kMostLinks = 12, kMostPlaces = 8, kMostQueued = 256, kMostLocal = 5;
constexpr size_t kMostPacket = 1400, kMostTogether = 12000, kMostMessage = 0x4000;
constexpr int64_t kAnnounceEvery = 60000, kAnnounceAgain = 1500, kLookEvery = 8000;
constexpr size_t kMostListed = 100, kMostList = 0x4000;
constexpr int kFirstPort = 1024;  // lower ones are servers', not a game's

// What goes straight to another PC is encrypted and signed with a key that only its two ends have, which went by way of
// the server: nothing else that arrives is listened to.
constexpr uint32_t kSealedMagic = 0x3253464E;  // NFS2
constexpr size_t kKeySize = 32, kTagSize = 16;
using Key = std::array<uint8_t, kKeySize>;
enum class Sealed : uint8_t { Ask = 1, Answer, Packet };
#pragma pack(push, 1)
struct SealedHead {
    uint32_t magic;
    uint64_t token;
    uint64_t count;  // never the same twice with one key
};
#pragma pack(pop)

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
    if (port < kFirstPort || port > 0xFFFF || inet_pton(AF_INET, text.substr(0, colon).c_str(), &a.sin_addr) != 1) return false;
    uint32_t first = ntohl(a.sin_addr.s_addr) >> 24;
    return first != 0 && first != 127 && first < 224;  // one other PC's
}

void FillRandom(void* at, size_t size) {
    if (BCryptGenRandom(nullptr, static_cast<PUCHAR>(at), ULONG(size), BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) std::abort();
}

// AES-256-GCM with one key
class Cipher {
public:
    explicit Cipher(const Key& key) {
        static const BCRYPT_ALG_HANDLE aes = [] {
            BCRYPT_ALG_HANDLE a = nullptr;
            if (BCryptOpenAlgorithmProvider(&a, BCRYPT_AES_ALGORITHM, nullptr, 0) < 0) return BCRYPT_ALG_HANDLE(nullptr);
            auto* mode = reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_GCM));
            BCryptSetProperty(a, BCRYPT_CHAINING_MODE, mode, sizeof BCRYPT_CHAIN_MODE_GCM, 0);
            return a;
        }();
        if (aes) BCryptGenerateSymmetricKey(aes, &key_, nullptr, 0, const_cast<PUCHAR>(key.data()), ULONG(key.size()), 0);
    }
    ~Cipher() {
        if (key_) BCryptDestroyKey(key_);
    }
    Cipher(const Cipher&) = delete;
    Cipher& operator=(const Cipher&) = delete;

    // in place; the tag is written or checked
    bool Run(bool seal, const SealedHead& head, bool by_host, uint8_t* tag, uint8_t* data, size_t size) const {
        std::array<uint8_t, 12> nonce{};  // each end counts for itself
        nonce[0] = by_host;
        std::memcpy(nonce.data() + 4, &head.count, sizeof head.count);
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
        BCRYPT_INIT_AUTH_MODE_INFO(info);
        info.pbNonce = nonce.data();
        info.cbNonce = ULONG(nonce.size());
        info.pbAuthData = reinterpret_cast<PUCHAR>(const_cast<SealedHead*>(&head));
        info.cbAuthData = sizeof head;
        info.pbTag = tag;
        info.cbTag = kTagSize;
        ULONG done = 0;
        auto* run = seal ? BCryptEncrypt : BCryptDecrypt;
        return key_ && run(key_, data, ULONG(size), &info, nullptr, 0, data, ULONG(size), &done, 0) >= 0 && done == size;
    }

private:
    BCRYPT_KEY_HANDLE key_ = nullptr;
};

// the counts that have come, none of which is taken again
class Counts {
public:
    bool IsNew(uint64_t count) const {
        if (count > newest_) return true;
        uint64_t back = newest_ - count;
        return back < 64 && !(seen_ >> back & 1);
    }
    void Take(uint64_t count) {
        if (count > newest_) {
            uint64_t on = count - newest_;
            seen_ = (on < 64 ? seen_ << on : 0) | 1;
            newest_ = count;
        } else {
            seen_ |= uint64_t(1) << (newest_ - count);
        }
    }

private:
    uint64_t newest_ = 0, seen_ = 0;
};

// one of the other PCs
struct Link {
    uint8_t id = 0;        // of its made-up address
    uint8_t number = 0;    // at the server, 0 while it is not connected there
    uint64_t token = 0;    // its name in what goes straight
    Key key{};             // and the secret of its two ends
    std::shared_ptr<const Cipher> cipher;
    // from the time, so that it goes on from there for a PC that was forgotten and comes back with its key
    uint64_t count = uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                                  std::chrono::system_clock::now().time_since_epoch()).count()) << 20;
    Counts counts;
    bool willing = false;  // to be reached directly: only then is it told where this PC is
    sockaddr_in outside{};  // its address on the internet
    std::vector<sockaddr_in> local;  // and on its home network, for when that is ours
    std::string told;      // what it last was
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
    bool Add(const sockaddr_in& a) {
        if (Find(a) || places.size() >= kMostPlaces) return false;
        places.push_back({a});
        return true;
    }
};

struct Packet {
    uint8_t to;  // a guest's number, the host's 0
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
    bool listed = false;
    std::string announced;  // and when
    int64_t announced_at = 0;
    int64_t gone_since = 0;  // a guest's: the server has no host for the room since then
    bool direct = false;  // whether the others may know this PC's address, and it theirs
    std::string code, key, version;
    State state = State::Connecting;
    Problem problem = Problem::None;
    HINTERNET socket = nullptr;  // while connected
    std::deque<std::string> texts;
    std::deque<Packet> packets;
    std::deque<Passed> in;
    std::vector<Link> links;
    uint8_t last_id = 0;                 // given to a link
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
    uint64_t value;
    FillRandom(&value, sizeof value);
    return value;
}

std::string Hex(uint64_t value) {
    char text[17];
    std::snprintf(text, sizeof text, "%016llx", static_cast<unsigned long long>(value));
    return text;
}

std::string Hex(const Key& key) {
    std::string text;
    for (uint8_t b : key) {
        char two[3];
        std::snprintf(two, sizeof two, "%02x", b);
        text += two;
    }
    return text;
}

bool ReadKey(const std::string& text, Key& key) {
    if (text.size() != 2 * kKeySize || text.find_first_not_of("0123456789abcdef") != std::string::npos) return false;
    for (size_t i = 0; i < kKeySize; i++) key[i] = uint8_t(std::strtoul(text.substr(2 * i, 2).c_str(), nullptr, 16));
    return true;
}

// ---- what the PCs tell each other by way of the server ----

void QueueText(Room& r, std::string text) {
    if (!r.socket) return;
    if (r.texts.size() >= kMostQueued) r.texts.pop_front();
    r.texts.push_back(std::move(text));
    r.wake.notify_all();
}

void QueuePacket(Room& r, uint8_t to, const char* data, size_t size) {
    if (!r.socket || !size || size > kMostPacket || r.packets.size() >= kMostQueued) return;  // they may be lost
    r.packets.push_back({to, {data, data + size}});
    if (r.packets.size() == 1) r.wake.notify_all();
}

bool SameIp(const sockaddr_in& a, const sockaddr_in& b) {
    return a.sin_port && b.sin_port && a.sin_addr.s_addr == b.sin_addr.s_addr;
}

// "here", the guest's number to the host, the token, a guest's key, whether this PC may be reached directly, and where:
// only once the other has said it may be too, and on the home network only to one that is behind the same router
void TellWhere(Room& r, Link& l) {
    if (r.hosting && !l.number) return;
    std::string text = "here " + (r.hosting ? std::to_string(l.number) + " " : "") + Hex(l.token);
    if (!r.hosting) text += " " + Hex(l.key);
    text += r.direct ? " direct" : " relay";
    if (r.direct && l.willing)
        for (const sockaddr_in& a : r.here)
            if (!Private(a) || SameIp(l.outside, r.outside)) text += " " + Written(a);
    if (text == l.told) return;
    l.told = text;
    QueueText(r, std::move(text));
}

void TellAllWhere(Room& r) {
    for (Link& l : r.links) TellWhere(r, l);
}

Link* Newcomer(Room& r, uint64_t token, const Key& key) {
    if (r.links.size() >= kMostLinks) {  // in place of one that has gone
        auto gone = std::ranges::find_if(r.links, [](const Link& l) { return !l.number && !l.Live(); });
        if (gone == r.links.end()) return nullptr;
        r.links.erase(gone);
    }
    // not one lately given out: the host may have sent away the copy that had it
    uint8_t id = std::max<uint8_t>(++r.last_id, 1);
    while (r.At(MadeUp(id))) id = std::max<uint8_t>(uint8_t(id + 1), 1);
    r.last_id = id;
    r.links.push_back({});
    Link* l = &r.links.back();
    l->id = id;
    l->token = token;
    l->key = key;
    l->cipher = std::make_shared<Cipher>(key);
    return l;
}

void TryPlaces(Link& l, const std::vector<sockaddr_in>& all) {
    size_t others = size_t(std::ranges::count_if(all, [&](const sockaddr_in& p) { return !l.Find(p); }));
    if (!others) return;
    if (l.places.size() + others > kMostPlaces) {  // a PC that keeps naming new ones is not to have us send everywhere
        if (Clock() - l.since < kTryAfresh) return;
        std::erase_if(l.places, [](const Link::PlaceToTry& p) { return !p.proven; });
    }
    for (const sockaddr_in& p : all) l.Add(p);
    l.since = Clock();
    l.next = 0;
}

// on the home network, when it is behind the same router
void TryLocal(const Room& r, Link& l) {
    if (l.willing && SameIp(l.outside, r.outside)) TryPlaces(l, l.local);
}

void HearWhere(Room& r, std::istringstream& words) {
    int number = 0;
    std::string token_text, key_text, way, place;
    if (r.hosting) words >> number;
    words >> token_text;
    Key key{};
    if (r.hosting) {
        words >> key_text;
        if (number < 1 || number > 0xFF || !ReadKey(key_text, key)) return;
    }
    words >> way;
    uint64_t token = std::strtoull(token_text.c_str(), nullptr, 16);
    if (!token) return;
    Link* l = r.Find(token);
    if (l && r.hosting && l->key != key) return;
    if (!l && r.hosting) l = Newcomer(r, token, key);
    if (!l) return;
    if (r.hosting && l->number != number) {
        if (Link* before = r.Numbered(uint8_t(number))) before->number = 0;
        l->number = uint8_t(number);
        l->told.clear();
    }
    int64_t now = Clock();
    l->used = now;
    l->willing = r.direct && way == "direct";
    if (l->willing) {
        std::vector<sockaddr_in> all;
        sockaddr_in a;
        while (all.size() < kMostPlaces && words >> place)
            if (ReadAddress(place, a)) all.push_back(a);
        auto outside = std::ranges::find_if(all, [](const sockaddr_in& p) { return !Private(p); });
        if (outside != all.end()) l->outside = *outside;
        l->local.clear();
        std::ranges::copy_if(all, std::back_inserter(l->local), Private);
        std::erase_if(all, Private);
        TryPlaces(*l, all);
        TryLocal(r, *l);
    }
    TellWhere(r, *l);
}

void TakeText(Room& r, const std::string& text) {
    std::istringstream words(text);
    std::string what;
    words >> what;
    if (what == "code") {
        std::string code;
        words >> code;
        if (CleanCode(code) != code) return;
        r.code = code;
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
        if (Link* l = number > 0 && number <= 0xFF ? r.Numbered(uint8_t(number)) : nullptr) l->number = 0;
    }
}

// several packets, each after its size; a guest's after its number
void TakePackets(Room& r, const char* data, size_t size) {
    if (r.hosting && !size) return;
    Link* l = r.hosting ? r.Numbered(uint8_t(data[0])) : r.links.data();
    if (!l) return;
    if (r.hosting) data++, size--;
    while (size > 2) {
        uint16_t length;
        std::memcpy(&length, data, sizeof length);
        data += 2, size -= 2;
        if (!length || length > size || length > kMostPacket || r.in.size() >= kMostQueued) return;
        l->used = Clock();
        r.in.push_back({MadeUp(l->id), {data, data + length}});
        data += length, size -= length;
    }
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

struct Server {
    std::wstring host;
    INTERNET_PORT port;
    bool secure;
};
Server TheServer() {
    std::string server = game::Opt().online_server.empty() ? kServer : game::Opt().online_server;
    bool secure = !server.starts_with("ws://");
    size_t name = server.find("://");
    std::string host = name == std::string::npos ? server : server.substr(name + 3);
    INTERNET_PORT port = secure ? 443 : 80;
    if (size_t colon = host.find(':'); colon != std::string::npos) {
        port = INTERNET_PORT(std::atoi(host.c_str() + colon + 1));
        host.resize(colon);
    }
    return {Wide(host), port, secure};
}

HINTERNET OpenSession() {
    HINTERNET session = WinHttpOpen(L"Nightfire", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                    WINHTTP_NO_PROXY_BYPASS, 0);
    WinHttpSetTimeouts(session, 5000, 5000, 5000, 8000);
    return session;
}

// null when the server cannot be reached
HINTERNET Connect(Room& r, HINTERNET session) {
    const Server server = TheServer();
    std::string path = r.hosting ? "/host" : "/join";
    std::string headers;
    {
        std::lock_guard lock(r.lock);
        if (!r.code.empty()) path += "/" + r.code;
        headers = "X-Version: " + r.version + "\r\n" + (r.hosting ? "X-Long-Code: 1\r\nX-Key: " + r.key + "\r\n" : "");
    }
    Handle connection = WinHttpConnect(session, server.host.c_str(), server.port, 0);
    if (!connection) return nullptr;
    Handle request = WinHttpOpenRequest(connection, L"GET", Wide(path).c_str(), nullptr, WINHTTP_NO_REFERER,
                                        WINHTTP_DEFAULT_ACCEPT_TYPES, server.secure ? WINHTTP_FLAG_SECURE : 0);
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
        if (message.size() > kMostMessage) return 0;
        bool text = type == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE;
        if (!text && type != WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE) continue;
        std::lock_guard lock(r.lock);
        if (r.quit) return 0;
        if (text) TakeText(r, {message.begin(), message.end()});
        else TakePackets(r, message.data(), message.size());
        message.clear();
    }
}

// the packets that wait, as many as one message may have: a host's says for each whom it is for (server/src/index.js)
std::vector<char> Together(Room& r) {
    std::vector<char> all;
    if (r.hosting) all.push_back(0);
    while (!r.packets.empty() && all.size() + r.packets.front().bytes.size() + 3 <= kMostTogether) {
        const Packet& p = r.packets.front();
        uint16_t length = uint16_t(p.bytes.size());
        if (r.hosting) all.push_back(char(p.to));
        all.push_back(char(length & 0xFF));
        all.push_back(char(length >> 8));
        all.insert(all.end(), p.bytes.begin(), p.bytes.end());
        r.packets.pop_front();
    }
    return all;
}

void SendQueued(Room& r, HINTERNET socket) {
    std::unique_lock lock(r.lock);
    int64_t next = 0;
    for (;;) {
        auto ended = [&] { return r.quit || r.socket != socket; };
        r.wake.wait(lock, [&] { return !r.texts.empty() || !r.packets.empty() || ended(); });
        if (int64_t wait = next - Clock(); r.texts.empty() && wait > 0)
            r.wake.wait_for(lock, std::chrono::milliseconds(wait), [&] { return !r.texts.empty() || ended(); });
        if (r.socket != socket) return;
        if (r.quit) {  // the server's answer ends Receive
            // the last packet says that this PC leaves
            std::vector<char> last = r.packets.empty() ? std::vector<char>{} : Together(r);
            lock.unlock();
            if (!last.empty())
                WinHttpWebSocketSend(socket, WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE, last.data(), DWORD(last.size()));
            WinHttpWebSocketShutdown(socket, WINHTTP_WEB_SOCKET_SUCCESS_CLOSE_STATUS, nullptr, 0);
            return;
        }
        bool text = !r.texts.empty();
        std::vector<char> bytes;
        if (text) {
            bytes.assign(r.texts.front().begin(), r.texts.front().end());
            r.texts.pop_front();
        } else {
            bytes = Together(r);
            next = Clock() + kPassEvery;
        }
        lock.unlock();
        auto type = text ? WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE : WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE;
        bool sent = WinHttpWebSocketSend(socket, type, bytes.data(), DWORD(bytes.size())) == NO_ERROR;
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
    if (was_ready) {
        // The host's own connection may have dropped too: the server keeps its room a minute, so the guest asks as long.
        // The others may still be reached directly.
        constexpr int64_t kHostAwayFor = 60'000;  // ms
        if (why != kGone) r.gone_since = 0;
        else if (!r.gone_since) r.gone_since = Clock();
        return why != kGone || Clock() - r.gone_since < kHostAwayFor;
    }
    if (why == kGone || why == kFull || why == kVersion) {
        r.state = State::Failed;
        r.problem = why == kGone ? Problem::NoGame : why == kFull ? Problem::Full : Problem::OtherVersion;
        return false;
    }
    return true;
}

void Run(std::shared_ptr<Room> room) {
    Room& r = *room;
    if (r.direct) std::thread([room] { FindQuestioned(*room); }).detach();
    Handle session = OpenSession();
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
                r.texts.clear();
                r.packets.clear();
                r.announced.clear();
                for (Link& l : r.links) l.told.clear();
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
        constexpr int kHostWait = 3;  // s
        wait = failed ? std::min(wait * 2, kLongestWait) : r.gone_since ? kHostWait : 1;
        if (r.wake.wait_for(lock, std::chrono::seconds(wait), [&] { return r.quit; })) return;
    }
}

void Open(bool hosting, const std::string& code, const std::string& version, bool listed = false) {
    Leave();
    auto room = std::make_shared<Room>();
    room->hosting = hosting;
    room->listed = listed;
    room->direct = !listed && !game::Opt().hide_address;  // whoever likes can join a listed one
    room->code = code;
    room->version = version;
    room->key = Hex(Random()) + Hex(Random());
    FillRandom(room->question.data(), room->question.size());
    if (!hosting) {
        Link host;
        host.id = 1;
        host.token = Random() | 1;
        FillRandom(host.key.data(), host.key.size());
        host.cipher = std::make_shared<Cipher>(host.key);
        room->links.push_back(host);
    }
    {
        std::lock_guard lock(g_lock);
        g_room = room;
    }
    std::thread(Run, room).detach();
}

// ---- the list of matches that everyone can join ----

std::string FromLatin1(const std::string& text) {
    std::string utf8;
    for (char ch : text) {
        auto c = uint8_t(ch);
        if (c < 0x80) utf8 += ch;
        else utf8 += {char(0xC0 | c >> 6), char(0x80 | (c & 0x3F))};
    }
    return utf8;
}

std::string ToLatin1(const std::string& utf8) {
    std::string text;
    for (size_t i = 0; i < utf8.size(); i++) {
        auto c = uint8_t(utf8[i]);
        if (c < 0x80) text += char(c);
        else if ((c & 0xFC) == 0xC0 && i + 1 < utf8.size()) text += char((c & 3) << 6 | (uint8_t(utf8[++i]) & 0x3F));
        else text += '?';
    }
    return text;
}

// "games" and how many, then for each its code and what its host said (Announce)
std::vector<lan::Game> ReadList(const std::string& text) {
    std::istringstream lines(text);
    std::string line;
    std::vector<lan::Game> games;
    if (!std::getline(lines, line) || !line.starts_with("games ")) return games;
    while (games.size() < kMostListed && std::getline(lines, line)) {
        std::istringstream words(line);
        lan::Game g;
        lan::About& a = g.about;
        if (!(words >> g.code >> a.players >> a.mode >> a.level >> a.pc_map >> a.pc_content >> a.playing) || words.get() != ' ') continue;
        std::getline(words, g.host);
        g.host = ToLatin1(g.host);
        if (CleanCode(g.code) == g.code && a.players <= match_slots::kMostHumans) games.push_back(std::move(g));
    }
    return games;
}

std::optional<std::string> FetchList(HINTERNET session, const std::string& version) {
    const Server server = TheServer();
    Handle connection = WinHttpConnect(session, server.host.c_str(), server.port, 0);
    if (!connection) return std::nullopt;
    Handle request = WinHttpOpenRequest(connection, L"GET", L"/games", nullptr, WINHTTP_NO_REFERER,
                                        WINHTTP_DEFAULT_ACCEPT_TYPES, server.secure ? WINHTTP_FLAG_SECURE : 0);
    const std::wstring headers = Wide("X-Version: " + version + "\r\n");
    DWORD status = 0, size = sizeof status;
    if (!request || !WinHttpSendRequest(request, headers.c_str(), DWORD(-1), nullptr, 0, 0, 0) ||
        !WinHttpReceiveResponse(request, nullptr) ||
        !WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr) ||
        status != HTTP_STATUS_OK)
        return std::nullopt;
    std::string text;
    char part[2048];
    for (DWORD read = 0; text.size() < kMostList && WinHttpReadData(request, part, sizeof part, &read) && read;) text.append(part, read);
    return text;
}

// its thread holds it too, as a question to the server can outlast the page
struct Looker {
    std::mutex lock;
    std::condition_variable wake;
    bool quit = false;
    std::vector<lan::Game> games;
};
std::shared_ptr<Looker> g_looker;  // the menus' thread's

void LookOn(std::shared_ptr<Looker> l, std::string version) {
    Handle session = OpenSession();
    for (int missed = 0;;) {
        std::optional<std::string> text = FetchList(session, version);
        std::unique_lock lock(l->lock);
        missed = text ? 0 : missed + 1;
        if (missed == 1) LOGR("online: the list of games did not come");
        constexpr int kForgetAfterMissed = 3;
        if (text) l->games = ReadList(*text);
        else if (missed >= kForgetAfterMissed) l->games.clear();
        if (l->wake.wait_for(lock, std::chrono::milliseconds(kLookEvery), [&] { return l->quit; })) return;
    }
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

bool IsAnswer(const Room& r, const uint8_t* data, size_t size, const sockaddr_in& from) {
    return std::ranges::any_of(r.questioned, [&](const sockaddr_in& a) { return Same(a, from); }) && size >= kStunHead && data[0] == 1 && data[1] == 1 && !std::memcmp(data + 8, r.question.data(), r.question.size());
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
    for (Link& l : r.links) TryLocal(r, l);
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

void SendSealed(const Room& r, Link& l, SOCKET s, const sockaddr_in& to, Sealed kind, const char* data = nullptr, size_t size = 0) {
    uint8_t packet[sizeof(SealedHead) + kTagSize + 1 + kMostPacket];
    if (size > kMostPacket) return;
    SealedHead head{kSealedMagic, l.token, ++l.count};
    uint8_t *tag = packet + sizeof head, *inside = tag + kTagSize;
    std::memcpy(packet, &head, sizeof head);
    inside[0] = uint8_t(kind);
    if (size) std::memcpy(inside + 1, data, size);
    if (!l.cipher->Run(true, head, r.hosting, tag, inside, size + 1)) return;
    int whole = int(inside + 1 + size - packet);
    sendto(s, reinterpret_cast<const char*>(packet), whole, 0, reinterpret_cast<const sockaddr*>(&to), sizeof to);
}

// true with a packet for the match, which is left in data
bool TakeSealed(Room& r, SOCKET s, char* data, size_t& size, sockaddr_in& from) {
    constexpr size_t kLeast = sizeof(SealedHead) + kTagSize + 1;
    if (size < kLeast) return false;
    SealedHead head;
    std::memcpy(&head, data, sizeof head);
    Link* l = head.magic == kSealedMagic ? r.Find(head.token) : nullptr;
    if (!l || !l->willing || !l->counts.IsNew(head.count)) return false;
    auto *tag = reinterpret_cast<uint8_t*>(data) + sizeof head, *inside = tag + kTagSize;
    if (!l->cipher->Run(false, head, !r.hosting, tag, inside, size - kLeast + 1)) return false;
    l->counts.Take(head.count);
    l->Add(from);
    Link::PlaceToTry* place = l->Find(from);
    if (!place) return false;
    place->proven = true;
    l->used = Clock();
    Sealed kind = Sealed(inside[0]);
    if (kind == Sealed::Packet) {
        size -= kLeast;
        std::memmove(data, inside + 1, size);
        from = MadeUp(l->id);
        return true;
    }
    if (kind == Sealed::Ask) SendSealed(r, *l, s, from, Sealed::Answer);
    // the first to answer is the quickest
    if (kind == Sealed::Answer && (!l->Live() || Same(l->direct, from))) {
        l->direct = from;
        l->answered = Clock();
    }
    return false;
}

void KeepWay(const Room& r, Link& l, SOCKET s, int64_t now) {
    bool live = l.Live();
    if (live != l.was_live) LOGR("online: %u is reached %s", l.id, live ? "directly" : "through the server");
    if (l.was_live && !live) l.since = now;
    l.was_live = live;
    if (now < l.next) return;
    l.next = now + (live ? kCheckEvery : now - l.since < kTryFor ? kTryEvery : kTrySlowly);
    if (live) return SendSealed(r, l, s, l.direct, Sealed::Ask);
    for (const Link::PlaceToTry& p : l.places) SendSealed(r, l, s, p.address, Sealed::Ask);
}

}  // namespace

void online::Host(const std::string& version, bool listed) { Open(true, "", version, listed); }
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

void online::Announce(const lan::About& a, const std::string& host) {
    auto room = Current();
    if (!room) return;
    Room& r = *room;
    std::lock_guard lock(r.lock);
    if (!r.listed || !r.socket || r.state != State::Ready) return;
    std::ostringstream text;
    const uint32_t map = a.pc_map & lan::kOwnMap ? lan::kSomeOwnMap : a.pc_map;  // the server takes no longer number
    text << "list " << a.players << ' ' << a.mode << ' ' << a.level << ' ' << map << ' ' << a.pc_content << ' ' << a.playing << ' '
         << FromLatin1(host);
    int64_t since = Clock() - r.announced_at;
    if (since < kAnnounceAgain || (text.str() == r.announced && since < kAnnounceEvery)) return;
    r.announced = text.str();
    r.announced_at = Clock();
    QueueText(r, text.str());
}

void online::Look(bool on, const std::string& version) {
    if (on == bool(g_looker)) return;
    if (on) {
        g_looker = std::make_shared<Looker>();
        std::thread(LookOn, g_looker, version).detach();
        return;
    }
    auto l = std::exchange(g_looker, nullptr);
    std::lock_guard lock(l->lock);
    l->quit = true;
    l->wake.notify_all();
}

std::vector<lan::Game> online::Listed() {
    if (!g_looker) return {};
    std::lock_guard lock(g_looker->lock);
    return g_looker->games;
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
    if (r.hosting)
        std::erase_if(r.links, [&](const Link& l) { return !l.number && !l.Live() && now - l.used > kForgetAfter; });
    if (!r.direct) return;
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
    for (Link& l : r.links)
        if (l.willing) KeepWay(r, l, s, now);
}

bool online::Send(SOCKET s, const sockaddr_in& to, const char* data, size_t size) {
    auto room = Current();
    if (!room || ntohl(to.sin_addr.s_addr) > 0xFF) return false;
    std::lock_guard lock(room->lock);
    Link* l = room->At(to);
    if (!l) return true;
    if (l->willing && l->Live()) SendSealed(*room, *l, s, l->direct, Sealed::Packet, data, size);
    else if (!room->hosting || l->number) QueuePacket(*room, l->number, data, size);
    return true;
}

bool online::Sort(SOCKET s, char* data, size_t& size, sockaddr_in& from) {
    auto room = Current();
    if (!room) return false;
    Room& r = *room;
    std::lock_guard lock(r.lock);
    if (!r.direct) return false;
    const auto* bytes = reinterpret_cast<const uint8_t*>(data);
    if (!IsAnswer(r, bytes, size, from)) return TakeSealed(r, s, data, size, from);
    TakeAnswer(r, bytes, size);
    return false;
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
