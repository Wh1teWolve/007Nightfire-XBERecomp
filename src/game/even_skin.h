#pragma once
#include <xmmintrin.h>

#include <cstdint>
#include <memory>
#include <vector>

// Delta mush: a fine mesh on the console's few bones creases and dents where they pull it two ways. Its posed points are
// smoothed, and what the same smoothing took off the standing shape is put back in the posed surface's own directions;
// the waist, where a deep bend folds the skin over itself, is relaxed. The normals are the standing ones, turned as the
// finished surface turned. An .xrm carries what it needs after its pictures (ReadBody, xray.cpp).
namespace even {

// four floats at once, the last not used: a pose takes a third of the time it does with three
struct P {
    __m128 v = _mm_setzero_ps();
};

// a bone's matrix: rows and a place
struct Bone {
    P r[3];
    P t;
};

constexpr uint32_t kMostBones = 46;  // the numbers a vertex may name
constexpr uint32_t kVertexWords = 8;  // place 3, normal, colour, picture place 2, bones and share

class Skin {
public:
    // vertices as the body's record has them; the file's part: points, triangles, a point for each vertex (u16), how
    // far each point is evened and relaxed (a byte each), the triangles' points (u16)
    bool Read(const uint8_t* vertices, uint32_t count, const uint8_t* part, size_t size);
    uint32_t vertices() const { return uint32_t(vertex_point_.size()); }
    // kMostBones of them, by the number a vertex holds over 3. Writes the vertices on one bone each, such that the game's own
    // skinning with the same bones puts them where they belong
    void Pose(const Bone* bones, uint32_t* out) const;

private:
    // a part of the body: its points, and the triangles that touch them
    struct Part {
        std::vector<uint16_t> points, triangles;
        std::vector<uint16_t> touched;     // the points of its triangles, more than its own
        std::vector<uint32_t> first, of;   // and the triangles of each of those, in their order: of[first[k]] to of[first[k + 1]]
    };
    struct Work;
    Part PartOf(const std::vector<float>& share, int wider) const;
    void Smooth(std::vector<P>& points, const Part& part, const std::vector<float>& share, int times, bool unit) const;
    void Normals(const std::vector<P>& points, std::vector<P>& o) const;
    void Areas(const std::vector<P>& points, std::vector<float>& o) const;

    std::vector<uint32_t> words_;           // the vertices as they stand
    std::vector<uint16_t> vertex_point_;
    std::vector<P> rest_;
    std::vector<uint8_t> bone_[2];
    std::vector<float> share_;              // of the first bone
    std::vector<float> even_, relax_;       // how far a point is smoothed a round
    Part evened_, waist_;                   // where they are not 0: the head, hands and shoes are skinned as ever
    std::vector<uint16_t> triangles_;
    std::vector<uint32_t> first_;           // a point's neighbours in near_, from first_[i] to first_[i + 1]
    std::vector<float> part_;               // one over their number
    std::vector<uint16_t> near_, toward_;   // toward_: the neighbour its turn is measured by
    std::vector<P> detail_;                 // the standing shape over its smoothed self, in that surface's directions
    std::vector<P> normal_;                 // a vertex's own, in its point's standing directions
    std::vector<P> plain_normal_;           // and as the file has it
    std::vector<float> area_;
};

// Poses on threads of their own while the game goes on. The renderer reads vertices later, and asks for them (Finish)
// first; that does nothing where no pose is on its way. To be asked before the memory is freed or used again too.
// address: the guest's of out, of which 28 bits count, as in a vertex buffer's header
void Start(std::shared_ptr<const Skin> skin, const Bone* bones, uint32_t* out, uint32_t address);
void Finish(uint32_t address);
void FinishAll();

}  // namespace even
