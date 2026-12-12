// Levels of the PC version in place of an Xbox one. A level is one package: its sounds, models and animations, and as
// its last entry the map. tools/pc_maps/convert.py makes a map in the game's own format from a PC level, for the
// package of the Xbox level it borrows the rest from. The package's loader (0xE04A0) reads the file whole into one
// block of the game's heap, sized by the file's length (0xE2D50): the block is asked for larger here, and the map
// written over the package's own once it is read.
//
// maps\<name>.bin: "NFPM", version, the replaced map's id and size, then the map.

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "core/log.h"
#include "game/pc_maps.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

#include <windows.h>

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kPackage = 0x2ADF74;  // the package read last
constexpr uint32_t kEntries = 0x20;      // u32 size, u8 type, the id as text
constexpr uint32_t kEntrySize = 14;
constexpr uint8_t kMapEntry = 1;

struct Header {
    char magic[4];
    uint32_t version, replaced_id, replaced_size;
};

std::string g_name;
std::vector<uint8_t> g_file;
uint32_t g_extra = 0;  // bytes the package being read is to grow by

std::wstring Path(const std::string& name) {
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring s = path;
    return s.substr(0, s.find_last_of(L"\\/") + 1) + L"maps\\" + std::wstring(name.begin(), name.end()) + L".bin";
}

const Header& Head() { return *reinterpret_cast<const Header*>(g_file.data()); }
uint32_t MapSize() { return uint32_t(g_file.size() - sizeof(Header)); }

bool Read(const std::string& name) {
    std::ifstream in(Path(name), std::ios::binary);
    g_file.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    if (g_file.size() > sizeof(Header) && !std::memcmp(Head().magic, "NFPM", 4) && Head().version == 1) return true;
    LOGR("pc maps: maps\\%s.bin is missing or not a converted map", name.c_str());
    g_file.clear();
    return false;
}

// the package's own map makes way
void Replace() {
    uint32_t package = R32(kPackage), count = package ? R32(package + 4) : 0;
    if (!count) return;
    uint32_t at = kEntries + R32(package);  // its first word leaves out the 32 bytes before the entries
    for (uint32_t i = 0; i + 1 < count; i++) at += R32(package + kEntries + i * kEntrySize);
    uint32_t last = package + kEntries + (count - 1) * kEntrySize;
    if (G<uint8_t>(last + 4) != kMapEntry || R32(last) != Head().replaced_size) {
        LOGR("pc maps: %s is not made for this level", g_name.c_str());
        return;
    }
    std::memcpy(&G<uint8_t>(package + at), g_file.data() + sizeof(Header), MapSize());
    W32(last, MapSize());
    LOGR("pc maps: %s, %u bytes for the level's own %u", g_name.c_str(), MapSize(), Head().replaced_size);
}

}  // namespace

void game::SetPcMap(const std::string& name) { g_name = name; }

// (file name), cdecl: the file's length
X86_EXTERN_FUNC(__imp__sub_000E2D50);
X86_FUNC(sub_000E2D50) {
    __imp__sub_000E2D50(ctx, base);
    if (g_extra && int32_t(ctx.eax) > 0) ctx.eax += g_extra;
}

// (file name), cdecl
X86_EXTERN_FUNC(__imp__sub_000E04A0);
X86_FUNC(sub_000E04A0) {
    bool replace = !g_name.empty() && Read(g_name);
    if (replace && MapSize() > Head().replaced_size) g_extra = MapSize() - Head().replaced_size;
    __imp__sub_000E04A0(ctx, base);
    g_extra = 0;
    if (replace) Replace();
    g_file = {};
}
