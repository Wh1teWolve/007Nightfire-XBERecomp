#include "common/pc_wording.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>

#include "core/log.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"

// The games' texts name the console and its parts: they read as on PC instead. The weapons take their real guns' names. A text that names it gets a copy in
// guest memory once, which its lookup returns while the text stays the same.
namespace {

struct Swap {
    const char* from;
    const char* to;
};
// the longer names first
constexpr Swap kSwaps[] = {
    {"Xbox Hard Disk", "hard drive"},  {"Xbox hard disk", "hard drive"},  {"XBOX HARD DISK", "HARD DRIVE"},
    {"Xbox Controller", "controller"}, {"Xbox controller", "controller"}, {"XBOX CONTROLLER", "CONTROLLER"},
    {"Xbox Console", "PC"},            {"Xbox console", "PC"},            {"XBOX CONSOLE", "PC"},
    {"Xbox Dashboard", "desktop"},     {"Xbox dashboard", "desktop"},     {"XBOX DASHBOARD", "DESKTOP"},
    {"Xbox", "PC"},                    {"XBox", "PC"},                    {"XBOX", "PC"},
};
// the weapons go by the real guns they were drawn from: a long name wherever it stands, a short one (the HUD's) only
// as the whole text, since words like "Storm" turn up in the story too. The dossier, the hints and the weapons' own
// records each spell some of them their own way, and so does each language (the texts are in Latin-1).
constexpr Swap kGunNames[] = {
    // two guns: the silver one takes the .357 rounds
    {"Raptor Magnum .50", "Desert Eagle .50"},
    {"Magnum Raptor .50", "Desert Eagle .50"},
    {"Raptor Magnum", "Desert Eagle .357"},  {"Magnum Raptor", "Desert Eagle .357"},
    {".50 Raptor", ".50 Desert Eagle"},      {"Wolfram PP7", "Walther PPK"},
    {"Wolfram P2K", "Walther P99"},          {"PP7", "PPK"},
    {"P2K", "P99"},                          {"Kowloon Type 40", "Glock 17"},
    {"Kowloon type 40", "Glock 17"},         {"Kowloon Typ 40", "Glock 17"},
    {"Kowloon Tipo 40", "Glock 17"},         {"Kowloon tipo 40", "Glock 17"},
    {"Deutsche M9K", "MP5K"},                {"M9K Alemana", "MP5K"},
    {"Storm M32", "Ruger MP9"},                 {"Sturm M32", "Ruger MP9"},
    {"SG5 Commando", "SG 552"},              {"FA1 Clarion", "FAMAS"},
    {"AIMS-20", "XM-29"},
    {"Militek Mark 6 MGL", "Milkor MGL"},    {"Militek MGL", "Milkor MGL"},
    {"MGL Militek", "Milkor MGL"},  // the French texts'
    {"Winter Tactical Sniper", "Tactical Sniper"},  // the English and Swedish texts'; the others are translated
    {"Frinesi Special A3", "SPAS-12"},       {"Frinesi Spezial A3", "SPAS-12"},
    {"Frinesi Auto 12", "SPAS-12"},          {"Frinesi auto 12", "SPAS-12"},
    {"Frinesi Automatic 12", "SPAS-12"},     {"Frinesi Automatic-12", "SPAS-12"},
    {"Frinesi Automatique 12", "SPAS-12"},   {"Frinesi Automatik 12", "SPAS-12"},
    {"Fragmentation Grenade", "Frag Grenade"},  // as the HUD has it, short enough for the lists
    {"Bond Space Suit", "Bond Spacesuit"},  // the rewards' English name of him, as the character's own
    {"Frinesi automatico 12", "SPAS-12"},    {"Frinesi Autom\xE1tica 12", "SPAS-12"},
};
constexpr Swap kShortGunNames[] = {
    {"Raptor", "Desert Eagle .357"}, {"Raptor .50", "Desert Eagle .50"}, {"K-40", "Glock 17"},
    {"M9K", "MP5K"},
    {"Storm", "Ruger MP9"},        {"SG5", "SG 552"},                  {"Auto 12", "SPAS-12"},
    {"Frinesi ", "SPAS-12"},  // the Dutch dossier's
};
// what Y does on a match's results, the only legend with the word
constexpr Swap kRematch[] = {
    {"~Y Replay", "~Y Rematch"},          {"~Y Rejouer", "~Y Revanche"},   {"~Y Wiederholung", "~Y Revanche"},
    {"~Y Rigioca", "~Y Rivincita"},       {"~Y Repetici\xF3n", "~Y Revancha"}, {"~Y Herhalen", "~Y Revanche"},
    {"~Y Spela igen", "~Y Returmatch"},
};
constexpr size_t kMaxText = 1024;

struct Copy {
    std::string text;  // the text it was made from
    uint32_t at;
};
std::mutex g_lock;
std::unordered_map<uint32_t, Copy> g_copies;  // by the text's address

bool NamesConsole(std::string_view text) {
    constexpr std::string_view kName = "xbox";
    auto same = [](char a, char b) { return std::tolower(uint8_t(a)) == b; };
    return std::search(text.begin(), text.end(), kName.begin(), kName.end(), same) != text.end();
}

const Swap* ShortGunName(std::string_view text) {
    for (const Swap& swap : kShortGunNames)
        if (text == swap.from) return &swap;
    return nullptr;
}

bool NamesGun(std::string_view text) {
    if (ShortGunName(text)) return true;
    for (const Swap& swap : kGunNames)
        if (text.find(swap.from) != text.npos) return true;
    return false;
}

const Swap* Rematch(std::string_view text) {
    for (const Swap& swap : kRematch)
        if (text.ends_with(swap.from)) return &swap;
    return nullptr;
}

bool StartsSentence(const std::string& text, size_t at) {
    if (at == 0) return true;
    size_t before = text.find_last_not_of(' ', at - 1);
    if (before == text.npos) return true;
    char c = text[before];
    return c == '.' || c == '!' || c == '?' || c == '\n';
}

std::string Swapped(std::string text) {
    if (const Swap* gun = ShortGunName(text)) return gun->to;
    if (const Swap* rematch = Rematch(text)) return text.substr(0, text.size() - std::strlen(rematch->from)) + rematch->to;
    for (const Swap& swap : kGunNames) {
        size_t to = std::strlen(swap.to);
        for (size_t at = text.find(swap.from); at != text.npos; at = text.find(swap.from, at + to))
            text.replace(at, std::strlen(swap.from), swap.to);
    }
    if (!NamesConsole(text)) return text;
    for (const Swap& swap : kSwaps) {
        size_t from = std::strlen(swap.from);
        size_t to = std::strlen(swap.to);
        for (size_t at = text.find(swap.from); at != text.npos; at = text.find(swap.from, at + to)) {
            text.replace(at, from, swap.to);
            if (StartsSentence(text, at)) text[at] = char(std::toupper(uint8_t(text[at])));
        }
    }
    return text;
}

}  // namespace

uint32_t game::PcWording(uint32_t text) {
    if (!text) return text;
    const char* host = static_cast<const char*>(kernel::HostPtr(text));
    std::string_view view(host, strnlen(host, kMaxText));
    if (!NamesConsole(view) && !NamesGun(view) && !Rematch(view)) return text;
    std::lock_guard lock(g_lock);
    auto it = g_copies.find(text);
    if (it != g_copies.end() && it->second.text == view) return it->second.at;
    std::string swapped = Swapped(std::string(view));
    uint32_t at = mem::AllocSystem(uint32_t(swapped.size() + 1));
    std::memcpy(kernel::HostPtr(at), swapped.c_str(), swapped.size() + 1);
    if (NamesGun(view)) LOGR("wording: \"%.*s\" reads \"%s\"", int(std::min<size_t>(view.size(), 60)), view.data(), swapped.c_str());
    g_copies[text] = {std::string(view), at};
    return at;
}
