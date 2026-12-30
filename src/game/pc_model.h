#pragma once
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

#include "xdk/hle.h"

// A mesh of the PC version's in one of our files, as the engine draws its own: for pc_guns.cpp and pc_pistol.cpp
namespace pcmodel {

inline constexpr uint32_t kHeader = 0x60;
inline constexpr uint32_t kVertexSize = 28;  // position, packed normal, colour, texture coordinates

struct Texture {
    uint32_t width, height;
    std::vector<uint8_t> dxt;
};

// a mesh of the file, and where it is in the level
struct Model {
    std::vector<uint8_t> mesh;
    std::vector<Texture> textures;
    uint32_t data = 0;  // its record, indices and copies of its vertices
    uint32_t vertex_buffer = 0, index_buffer = 0;
    bool tried = false;
    float low = 0;  // its lowest point, metres from its origin
};

struct Reader {
    std::vector<uint8_t> b;
    size_t p = 0;
    bool ok = true;

    bool Take(void* to, size_t n) {
        if (!ok || n > b.size() - p) return ok = false;
        std::memcpy(to, b.data() + p, n);
        p += n;
        return true;
    }
    uint32_t Word() {
        uint32_t v = 0;
        Take(&v, 4);
        return v;
    }
    template <class T>
    void Many(std::vector<T>& v, size_t n) {
        if (!ok || n > (b.size() - p) / sizeof(T)) {
            ok = false;
            return;
        }
        v.resize(n);
        Take(v.data(), n * sizeof(T));
    }
};

Texture ReadTexture(Reader& r);            // width, height, size, DXT1
bool ReadMesh(Reader& r, Model& m);        // the mesh record's size and bytes; true if they fit
bool ReadModel(Reader& r, Model& m);       // the mesh; the texture count and each, one a group
uint32_t Word(const Model& m, uint32_t at);  // of the mesh record

// where the parts of a model are in its memory
struct Layout {
    uint32_t count, indices, groups, table_at, copies_at, copy_size;
    explicit Layout(const Model& m);
};

// slots in the engine's table of textures, empty if one could not be made
std::vector<uint16_t> MakeSlots(X86Context& ctx, const std::vector<Texture>& textures);
// once a level: makes the model's buffers, with so many copies of its vertices. slots: of its groups' textures.
bool Build(X86Context& ctx, Model& m, uint32_t copies, std::span<const uint16_t> slots);
bool Build(X86Context& ctx, Model& m, uint32_t copies);  // and its own textures

}  // namespace pcmodel
