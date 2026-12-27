#include "common/notice_pictures.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <system_error>

#include "app/app.h"
#include "core/log.h"

// The file: a mark, how many there are, then of each its hash, width, height and texels.
namespace {

constexpr uint32_t kMark = 0x3150434E;  // "NCP1"
constexpr uint32_t kMost = 256, kLargest = 512;

std::filesystem::path File() { return app::ExeDir() / "shadercache" / "notice-pictures.bin"; }

template <class T>
bool Take(std::ifstream& in, T* to, size_t count) {
    return bool(in.read(reinterpret_cast<char*>(to), std::streamsize(count * sizeof(T))));
}

// each picture until the visitor has what it wants; its texels are read by the visitor or passed over
template <class Visit>
void Each(Visit visit) {
    std::ifstream in(File(), std::ios::binary);
    uint32_t head[2];
    if (!in || !Take(in, head, 2) || head[0] != kMark || head[1] > kMost) return;
    for (uint32_t i = 0; i < head[1]; i++) {
        uint32_t picture[3];
        if (!Take(in, picture, 3) || !picture[1] || !picture[2] || picture[1] > kLargest || picture[2] > kLargest) return;
        const size_t texels = size_t(picture[1]) * picture[2];
        const std::streampos next = in.tellg() + std::streamoff(texels * 4);
        if (visit(in, picture[0], picture[1], picture[2])) return;
        in.seekg(next);
    }
}

}  // namespace

bool game::NoticePicturesKept(const std::vector<uint32_t>& images) {
    std::vector<uint32_t> kept;
    Each([&](std::ifstream&, uint32_t image, uint32_t, uint32_t) { return kept.push_back(image), false; });
    return std::ranges::all_of(images, [&](uint32_t image) { return std::ranges::find(kept, image) != kept.end(); });
}

void game::KeepNoticePictures(const std::vector<NoticePicture>& pictures) {
    std::error_code ec;
    std::filesystem::create_directories(File().parent_path(), ec);
    std::filesystem::path part = File();
    part += ".part";
    {
        std::ofstream out(part, std::ios::binary);
        auto put = [&](const uint32_t* from, size_t count) { out.write(reinterpret_cast<const char*>(from), std::streamsize(count * 4)); };
        const uint32_t head[] = {kMark, uint32_t(pictures.size())};
        put(head, 2);
        for (const NoticePicture& p : pictures) {
            const uint32_t picture[] = {p.image, p.width, p.height};
            put(picture, 3);
            put(p.bgra.data(), p.bgra.size());
        }
        if (!out) return LOGW("notice pictures: not written");
    }
    std::filesystem::rename(part, File(), ec);
    LOGR("notice pictures: %zu kept for the driving missions", pictures.size());
}

game::NoticePicture game::ReadNoticePicture(uint32_t image) {
    NoticePicture found;
    Each([&](std::ifstream& in, uint32_t hash, uint32_t width, uint32_t height) {
        if (hash != image) return false;
        std::vector<uint32_t> texels(size_t(width) * height);
        if (Take(in, texels.data(), texels.size())) found = {hash, width, height, std::move(texels)};
        return true;
    });
    return found;
}
