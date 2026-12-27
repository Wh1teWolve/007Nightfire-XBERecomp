#pragma once
#include <cstdint>
#include <span>
#include <vector>

#include "common/save_keep.h"
#include "game/bones.h"
#include "game/pc_model.h"
#include "xdk/hle.h"

namespace gpu::surfaces {
enum class Kind : uint8_t;
}

namespace game {

// A gadget's body of our own in place of the console's in Bond's hand: a file of models beside the exe (tools/gadgets), a
// part for each of the game's meshes it stands in for. Each lies in that mesh's space, so the hand and how it moves are
// the game's.

struct GadgetPart {
    bool changes = false;
    uint32_t mesh = 0;  // the record to draw in its place, 0 for nothing at all
    uint32_t also = 0;  // and one more over it
};

class GadgetBody {
public:
    static constexpr size_t kMost = 72;
    struct Part {
        const char* mesh;     // the game's that it stands in for, null for one that is drawn over another
        bool screen = false;  // wears the game's texture of the screen
        bool shines = false;  // its texture is a light
        int like = -1;        // it wears that part's texture; its own in the file is nothing
        gpu::surfaces::Kind surface{};       // what its texture is a picture of
    };
    GadgetBody(const char* name, const wchar_t* file, uint32_t magic, const char* screen, std::span<const Part> parts)
        : name_(name), file_(file), magic_(magic), screen_(screen), parts_(parts) {}

    bool Here();  // the file is there and right; read once
    // the model of a part, made for the game's record of the mesh it stands in for; 0 if it could not be
    uint32_t Made(X86Context& ctx, size_t part, uint32_t record);
    uint32_t MadeAlready(size_t part) const { return level_.parts[part].ours; }
    const pcmodel::Model& Shape(size_t part) const { return models_[part]; }  // once Here
    // the slot of its own texture: made if it is not yet, or 0 if it is not
    uint16_t PictureSlot(X86Context& ctx, size_t part) { return Slot(ctx, part); }
    uint16_t PictureSlot(size_t part) const { return level_.parts[part].slot; }
    const bones::Box& Extent(size_t part) const { return extents_[part]; }  // of its shape, once Here
    void Free(X86Context& ctx);  // the level's meshes go
    void ForgetBuffers();        // the game let go of all buffers

private:
    struct Level {
        struct {
            uint32_t record = 0;  // the game's it was made for
            uint32_t ours = 0;
            uint32_t vertex = 0, index = 0;
            uint16_t slot = 0;  // of its texture, once made
        } parts[kMost];
    };
    void Make(X86Context& ctx, size_t part, uint32_t record);
    uint16_t Slot(X86Context& ctx, size_t part);

    const char* name_;
    const wchar_t* file_;
    uint32_t magic_;
    const char* screen_;
    std::span<const Part> parts_;
    bool read_ = false, good_ = false;
    pcmodel::Model models_[kMost];
    bones::Box extents_[kMost];
    Level level_;
    save::Keep keep_{level_};
};

uint32_t MeshRecord(uint32_t mesh);  // of its number, 0 for none
bool MeshNamed(uint32_t record, const char* name);

}  // namespace game
