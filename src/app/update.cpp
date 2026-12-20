// update.h. github.com/.../releases/latest sends one on to the newest release's page, whose address ends in its tag,
// "enhanced-1.6"; .../releases/latest/download/update.txt to that release's update.txt on GitHub's file servers.
#include "app/update.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <functional>
#include <future>
#include <string_view>
#include <thread>

#include "common/version.h"
#include "core/log.h"

#pragma comment(lib, "winhttp")
#pragma comment(lib, "bcrypt")

const wchar_t* const update::kPage = L"https://github.com/Wh1teWolve/007Nightfire-XBERecomp/releases/latest";

namespace update {

namespace {

namespace fs = std::filesystem;

constexpr std::string_view kTag = "/releases/tag/enhanced-";
constexpr auto kPatience = std::chrono::milliseconds(2000);  // the start is held up no longer than this
constexpr uint64_t kLeast = 1 << 20, kMost = 2ull << 30;     // what a release's zip can weigh
constexpr size_t kManifestMost = 256 << 10;

// where the releases are: GitHub, or a loopback address for tests
struct Source {
    std::wstring host = L"github.com";
    INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
    bool secure = true;
    std::wstring base = L"/Wh1teWolve/007Nightfire-XBERecomp/releases/";  // what the paths below follow
};

std::future<std::optional<Release>> g_answer;

struct Handle {
    HINTERNET h = nullptr;
    ~Handle() {
        if (h) WinHttpCloseHandle(h);
    }
    operator HINTERNET() const { return h; }
};

const Source& Where() {
    static const Source source = [] {
        Source s;
        constexpr std::wstring_view kSwitch = L"--update-test=";
        std::wstring_view line = GetCommandLineW();
        size_t at = line.find(kSwitch);
        if (at == std::wstring_view::npos) return s;
        std::wstring url(line.substr(at + kSwitch.size()));
        url = url.substr(0, url.find_first_of(L" \t\""));
        URL_COMPONENTS parts{sizeof(parts)};
        wchar_t host[256] = {}, path[1024] = {};
        parts.lpszHostName = host, parts.dwHostNameLength = 256, parts.lpszUrlPath = path, parts.dwUrlPathLength = 1024;
        bool cracked = WinHttpCrackUrl(url.c_str(), 0, 0, &parts);
        std::wstring_view name = host;
        if (!cracked || parts.nScheme != INTERNET_SCHEME_HTTP ||
            (name != L"127.0.0.1" && name != L"localhost" && name != L"[::1]")) {
            LOGE("Update: %ls is not a loopback address, the test switch is left out", url.c_str());
            return s;
        }
        s = {host, parts.nPort, false, path};
        if (!s.base.ends_with(L'/')) s.base += L'/';
        LOGR("Update: test releases from %ls", url.c_str());
        return s;
    }();
    return source;
}

// a host the answers may come from, after any redirect
bool Allowed(const Source& s, std::wstring_view host) {
    if (!s.secure) return host == s.host;
    return host == L"github.com" || (host.size() > 21 && host.ends_with(L".githubusercontent.com"));
}

// "1.3.1" as its numbers; none when there is anything else in it
std::optional<std::array<int, 4>> Numbers(std::string_view text) {
    std::array<int, 4> out{};
    size_t at = 0;
    bool digit = false;
    for (char c : text) {
        if (c >= '0' && c <= '9' && out[at] < 100000) out[at] = out[at] * 10 + (c - '0'), digit = true;
        else if (c == '.' && digit && at + 1 < out.size()) at++, digit = false;
        else return std::nullopt;
    }
    return digit ? std::optional(out) : std::nullopt;
}

std::wstring Wide(std::string_view text) { return std::wstring(text.begin(), text.end()); }

// A GET of base + path, following redirects to allowed hosts over HTTPS only; each part of the answer goes to take, which
// returns false to stop. The HTTP status, 0 when there was no answer, and why in that case.
DWORD Get(const std::wstring& path, DWORD patience_ms, const std::function<bool(const char*, size_t, uint64_t)>& take,
          std::wstring& why) {
    const Source& s = Where();
    Handle session{WinHttpOpen(L"Nightfire", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session) return why = L"The network could not be used.", 0;
    WinHttpSetTimeouts(session, int(patience_ms), int(patience_ms), int(patience_ms), int(patience_ms));
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(session, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof policy);
    Handle connection{WinHttpConnect(session, s.host.c_str(), s.port, 0)};
    std::wstring full = s.base + path;
    Handle request{connection ? WinHttpOpenRequest(connection, L"GET", full.c_str(), nullptr, WINHTTP_NO_REFERER,
                                                   WINHTTP_DEFAULT_ACCEPT_TYPES, s.secure ? WINHTTP_FLAG_SECURE : 0)
                              : nullptr};
    if (!request || !WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) ||
        !WinHttpReceiveResponse(request, nullptr)) {
        why = L"GitHub could not be reached (" + std::to_wstring(GetLastError()) + L").";
        return 0;
    }
    wchar_t url[2048] = {};
    DWORD size = sizeof url;
    URL_COMPONENTS parts{sizeof(parts)};
    wchar_t host[256] = {};
    parts.lpszHostName = host, parts.dwHostNameLength = 256;
    if (!WinHttpQueryOption(request, WINHTTP_OPTION_URL, url, &size) || !WinHttpCrackUrl(url, 0, 0, &parts) ||
        parts.nScheme != (s.secure ? INTERNET_SCHEME_HTTPS : INTERNET_SCHEME_HTTP) || !Allowed(s, host)) {
        LOGE("Update: refused an answer from %ls", url);
        why = L"The answer came from somewhere other than GitHub.";
        return 0;
    }
    DWORD status = 0;
    size = sizeof status;
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                        WINHTTP_NO_HEADER_INDEX);
    if (status != 200) return status;
    wchar_t length[32] = {};
    size = sizeof length;
    uint64_t announced = WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, length, &size,
                                             WINHTTP_NO_HEADER_INDEX)
                             ? _wcstoui64(length, nullptr, 10)
                             : 0;
    std::vector<char> part(1 << 16);
    for (DWORD got = 0;;) {
        if (!WinHttpReadData(request, part.data(), DWORD(part.size()), &got)) {
            why = L"The download broke off (" + std::to_wstring(GetLastError()) + L").";
            return 0;
        }
        if (!got) break;
        if (!take(part.data(), got, announced)) return 0;
    }
    return status;
}

std::string Lower(std::string text) {
    for (char& c : text) c = char(c >= 'A' && c <= 'Z' ? c + 32 : c);
    return text;
}

// update.txt's lines; none when one is missing or not as it should be
std::optional<Release> Parse(const std::string& text) {
    Release r;
    r.installable = true;
    std::string file;
    for (size_t at = 0, end; at < text.size(); at = end + 1) {
        end = std::min(text.find('\n', at), text.size());
        std::string line = text.substr(at, end - at);
        if (line.ends_with('\r')) line.pop_back();
        size_t is = line.find('=');
        if (is == std::string::npos) continue;
        std::string key = line.substr(0, is), value = line.substr(is + 1);
        if (key == "version") r.version = value;
        else if (key == "file") file = value;
        else if (key == "size") r.size = std::strtoull(value.c_str(), nullptr, 10);
        else if (key == "sha256") r.sha256 = Lower(value);
    }
    bool hex = r.sha256.size() == 64 && r.sha256.find_first_not_of("0123456789abcdef") == std::string::npos;
    if (!Numbers(r.version) || file != kZipName || r.size < kLeast || r.size > kMost || !hex) {
        LOGE("Update: the release's update.txt is not as it should be");
        return std::nullopt;
    }
    return r;
}

// the newest release's version from where releases/latest sends one, as releases before update.txt are found
std::string Tag() {
    const Source& s = Where();
    Handle session{WinHttpOpen(L"Nightfire", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session) return {};
    WinHttpSetTimeouts(session, 4000, 4000, 4000, 4000);
    Handle connection{WinHttpConnect(session, s.host.c_str(), s.port, 0)};
    if (!connection) return {};
    std::wstring path = s.base + L"latest";
    Handle request{WinHttpOpenRequest(connection, L"HEAD", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                      s.secure ? WINHTTP_FLAG_SECURE : 0)};
    DWORD stay = WINHTTP_DISABLE_REDIRECTS;
    wchar_t where[512];
    DWORD size = sizeof where;
    if (!request || !WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &stay, sizeof stay) ||
        !WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(request, nullptr) ||
        !WinHttpQueryHeaders(request, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, where, &size, WINHTTP_NO_HEADER_INDEX))
        return {};
    std::string address;
    for (const wchar_t* c = where; *c; c++) address += *c < 128 ? char(*c) : '?';
    size_t tag = address.find(kTag);
    return tag == std::string::npos ? std::string() : address.substr(tag + kTag.size());
}

std::optional<Release> Ask() {
    std::string text;
    std::wstring why;
    DWORD status = Get(L"latest/download/update.txt", 4000, [&](const char* data, size_t n, uint64_t) {
        text.append(data, n);
        return text.size() <= kManifestMost;
    }, why);
    if (status == 200) return Parse(text);
    if (status != 404) {
        LOGR("Update: no answer (%lu) %ls", status, why.c_str());
        return std::nullopt;
    }
    Release r;  // a release made before update.txt
    r.version = Tag();
    return r.version.empty() ? std::nullopt : std::optional(r);
}

// SHA-256 with Windows' own
class Sha256 {
public:
    Sha256() {
        if (BCryptOpenAlgorithmProvider(&algorithm_, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0)
            BCryptCreateHash(algorithm_, &hash_, nullptr, 0, nullptr, 0, 0);
    }
    ~Sha256() {
        if (hash_) BCryptDestroyHash(hash_);
        if (algorithm_) BCryptCloseAlgorithmProvider(algorithm_, 0);
    }
    void Add(const char* data, size_t n) {
        if (hash_) BCryptHashData(hash_, PUCHAR(data), ULONG(n), 0);
    }
    std::string Hex() {
        std::array<unsigned char, 32> out{};
        if (!hash_ || BCryptFinishHash(hash_, out.data(), ULONG(out.size()), 0) != 0) return {};
        std::string text;
        char two[3];
        for (unsigned char b : out) std::snprintf(two, sizeof two, "%02x", b), text += two;
        return text;
    }

private:
    BCRYPT_ALG_HANDLE algorithm_ = nullptr;
    BCRYPT_HASH_HANDLE hash_ = nullptr;
};

}  // namespace

std::wstring PageOf(const std::string& version) {
    return L"https://github.com/Wh1teWolve/007Nightfire-XBERecomp/releases/tag/enhanced-" + Wide(version);
}

void Look() {
    if (g_answer.valid()) return;
    std::promise<std::optional<Release>> promise;
    g_answer = promise.get_future();
    std::thread([p = std::move(promise)]() mutable { p.set_value(Ask()); }).detach();
}

std::optional<Release> Newer() {
    if (!g_answer.valid() || g_answer.wait_for(kPatience) != std::future_status::ready) return std::nullopt;
    std::optional<Release> newest = g_answer.get();
    auto theirs = newest ? Numbers(newest->version) : std::nullopt, ours = Numbers(kEnhancedVersion);
    LOGR("Update: this is %s, the newest is %s%s", kEnhancedVersion, theirs ? newest->version.c_str() : "not known",
         newest && newest->installable ? "" : ", without update.txt");
    if (!theirs || !ours || *theirs <= *ours) return std::nullopt;
    return newest;
}

std::wstring Download(const Release& release, const fs::path& to, std::atomic<uint64_t>& done, const std::atomic<bool>& cancel) {
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    fs::path part = to;
    part += L".part";
    std::wstring why;
    Sha256 sha;
    DWORD status = 0;
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        if (!out) return L"The update could not be written to " + to.parent_path().wstring() + L".";
        done = 0;
        std::wstring path = L"download/enhanced-" + Wide(release.version) + L"/" + Wide(kZipName);
        status = Get(path, 30000, [&](const char* data, size_t n, uint64_t announced) {
            if (cancel) return false;
            if ((announced && announced != release.size) || done + n > release.size) {
                why = L"The download is larger than the release says.";
                return false;
            }
            out.write(data, std::streamsize(n));
            sha.Add(data, n);
            done += n;
            if (!out) why = L"The update could not be written. Is the drive full?";
            return bool(out);
        }, why);
    }
    if (status == 200 && done != release.size) why = L"The download ended early.";
    else if (status == 200 && sha.Hex() != release.sha256) why = L"The download is not the file the release lists: its SHA-256 differs.";
    else if (status != 200 && why.empty()) why = cancel ? L"" : L"GitHub answered " + std::to_wstring(status) + L".";
    if (cancel && status != 200) why = L"Stopped.";
    if (!why.empty()) {
        fs::remove(part, ec);
        LOGE("Update: download of %s failed: %ls", release.version.c_str(), why.c_str());
        return why;
    }
    fs::rename(part, to, ec);
    if (ec) return L"The update could not be written to " + to.parent_path().wstring() + L".";
    LOGR("Update: downloaded %s, %llu bytes, SHA-256 as listed", release.version.c_str(), (unsigned long long)done.load());
    return {};
}

}  // namespace update
