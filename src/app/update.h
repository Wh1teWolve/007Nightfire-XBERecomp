#pragma once
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// Whether GitHub has a newer release than this one, and its zip. Nothing is sent but the requests for the files.
//
// The release's update.txt (tools/make_release.py writes it) names its version and the zip's size and SHA-256. It is
// read from releases/latest/download/update.txt, the zip from that tag's download, both from github.com and the GitHub
// file servers it sends on to over HTTPS. A release without one is found as before, from
// where releases/latest sends one, and can only be opened in the browser.
//
// For tests, --update-test=http://127.0.0.1:PORT/ on the command line reads those paths from that address instead: only a
// loopback one is taken.
namespace update {

extern const wchar_t* const kPage;  // the newest release's
std::wstring PageOf(const std::string& version);  // that release's page, with what is new
inline constexpr char kZipName[] = "007Nightfire-XBERecomp.zip";

struct Release {
    std::string version;
    uint64_t size = 0;
    std::string sha256;              // in lower case hex
    bool installable = false;        // it has an update.txt; otherwise only the version is known
};

void Look();                     // asks, on a thread of its own
std::optional<Release> Newer();  // the newer one; none when there is none or no answer comes soon

// The release's zip into that file, which only stays when its size and SHA-256 are the release's. done counts the
// bytes; cancel stops it. Empty, or what went wrong.
std::wstring Download(const Release& release, const std::filesystem::path& to, std::atomic<uint64_t>& done,
                      const std::atomic<bool>& cancel);

}  // namespace update
