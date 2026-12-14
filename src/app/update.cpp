// github.com/.../releases/latest sends one on to the newest release's page, whose address ends in its tag, "enhanced-1.3".
#include "app/update.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>

#include <array>
#include <chrono>
#include <future>
#include <optional>
#include <thread>

#include "common/version.h"
#include "core/log.h"

#pragma comment(lib, "winhttp")

const wchar_t* const update::kPage = L"https://github.com/Wh1teWolve/007Nightfire-XBERecomp/releases/latest";

namespace {

constexpr wchar_t kHost[] = L"github.com", kPath[] = L"/Wh1teWolve/007Nightfire-XBERecomp/releases/latest";
constexpr std::string_view kTag = "/releases/tag/enhanced-";
constexpr auto kPatience = std::chrono::milliseconds(2000);  // the start is held up no longer than this

std::future<std::string> g_answer;

struct Handle {
    HINTERNET h;
    ~Handle() {
        if (h) WinHttpCloseHandle(h);
    }
    operator HINTERNET() const { return h; }
};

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

// the newest release's version, empty without an answer
std::string Ask() {
    Handle session{WinHttpOpen(L"Nightfire", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session) return {};
    WinHttpSetTimeouts(session, 4000, 4000, 4000, 4000);
    Handle connection{WinHttpConnect(session, kHost, INTERNET_DEFAULT_HTTPS_PORT, 0)};
    if (!connection) return {};
    Handle request{WinHttpOpenRequest(connection, L"HEAD", kPath, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)};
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

}  // namespace

void update::Look() {
    if (g_answer.valid()) return;
    std::promise<std::string> promise;
    g_answer = promise.get_future();
    std::thread([p = std::move(promise)]() mutable { p.set_value(Ask()); }).detach();
}

std::string update::Newer() {
    if (!g_answer.valid() || g_answer.wait_for(kPatience) != std::future_status::ready) return {};
    std::string newest = g_answer.get();
    auto theirs = Numbers(newest), ours = Numbers(kEnhancedVersion);
    LOGR("Update: this is %s, the newest is %s", kEnhancedVersion, theirs ? newest.c_str() : "not known");
    return theirs && ours && *theirs > *ours ? newest : std::string();
}
