#include "game/even_skin.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>

#include "d3d/late_vertices.h"

namespace even {
namespace {

constexpr int kEvenRounds = 6, kRelaxRounds = 24, kNormalRounds = 3, kSpreadRounds = 4;
constexpr float kStep = 0.6f;  // of the way to its neighbours' middle, a round
constexpr float kLeastShare = 1.0f / 256;
constexpr float kSqueezed = 0.12f, kCrushed = 0.45f;  // of its area lost: where relaxing starts, and is full

P At(float x, float y, float z) { return {_mm_setr_ps(x, y, z, 0)}; }
P At(const uint32_t* w) {
    float f[3];
    std::memcpy(f, w, sizeof f);
    return At(f[0], f[1], f[2]);
}
void Put(P a, float (&f)[4]) { _mm_storeu_ps(f, a.v); }
P operator+(P a, P b) { return {_mm_add_ps(a.v, b.v)}; }
P operator-(P a, P b) { return {_mm_sub_ps(a.v, b.v)}; }
P operator*(P a, float k) { return {_mm_mul_ps(a.v, _mm_set1_ps(k))}; }
__m128 Sum(__m128 m) {
    const __m128 y = _mm_shuffle_ps(m, m, 0x55), z = _mm_movehl_ps(m, m);
    return _mm_add_ss(_mm_add_ss(m, y), z);
}
float Dot(P a, P b) { return _mm_cvtss_f32(Sum(_mm_mul_ps(a.v, b.v))); }
P Cross(P a, P b) {
    const __m128 a1 = _mm_shuffle_ps(a.v, a.v, 0xC9), b1 = _mm_shuffle_ps(b.v, b.v, 0xC9);
    const __m128 c = _mm_sub_ps(_mm_mul_ps(a.v, b1), _mm_mul_ps(a1, b.v));
    return {_mm_shuffle_ps(c, c, 0xC9)};
}
float Length(P a) { return _mm_cvtss_f32(_mm_sqrt_ss(Sum(_mm_mul_ps(a.v, a.v)))); }
P Unit(P a) { return a * (1 / (Length(a) + 1e-12f)); }
P Weighed(P x, P y, P z, P by) {
    return P{_mm_mul_ps(x.v, _mm_shuffle_ps(by.v, by.v, 0x00))} + P{_mm_mul_ps(y.v, _mm_shuffle_ps(by.v, by.v, 0x55))} +
           P{_mm_mul_ps(z.v, _mm_shuffle_ps(by.v, by.v, 0xAA))};
}
P Turned(P v, const Bone& b) { return Weighed(b.r[0], b.r[1], b.r[2], v); }

// a point's directions: its normal, towards a neighbour, and across
struct Frame {
    P n, t, b;
};
Frame FrameOf(P at, P toward, P n) {
    P t = toward - at;
    t = Unit(t - n * Dot(t, n));
    return {n, t, Cross(n, t)};
}
P Into(const Frame& f, P v) { return At(Dot(f.n, v), Dot(f.t, v), Dot(f.b, v)); }
P OutOf(const Frame& f, P v) { return Weighed(f.n, f.t, f.b, v); }

// x 11 bits, y 11, z 10, signed
P Unpack(uint32_t w) {
    return At(float(int32_t(w << 21) >> 21) / 1023, float(int32_t(w << 10) >> 21) / 1023, float(int32_t(w) >> 22) / 511);
}
uint32_t Pack(P n) {
    const __m128 one = _mm_set1_ps(1);
    const __m128 most = _mm_setr_ps(1023, 1023, 511, 0);
    float f[4];
    _mm_storeu_ps(f, _mm_mul_ps(_mm_max_ps(_mm_min_ps(n.v, one), _mm_sub_ps(_mm_setzero_ps(), one)), most));
    auto part = [](float v) { return uint32_t(_mm_cvtss_si32(_mm_set_ss(v))); };  // to the nearest
    return (part(f[0]) & 0x7FF) | (part(f[1]) & 0x7FF) << 11 | (part(f[2]) & 0x3FF) << 22;
}

bool Inverse(const Bone& b, Bone& out) {
    const P c0 = Cross(b.r[1], b.r[2]), c1 = Cross(b.r[2], b.r[0]), c2 = Cross(b.r[0], b.r[1]);
    const float d = Dot(b.r[0], c0);
    if (std::fabs(d) < 1e-9f) return false;
    __m128 r0 = _mm_mul_ps(c0.v, _mm_set1_ps(1 / d)), r1 = _mm_mul_ps(c1.v, _mm_set1_ps(1 / d));
    __m128 r2 = _mm_mul_ps(c2.v, _mm_set1_ps(1 / d)), r3 = _mm_setzero_ps();
    _MM_TRANSPOSE4_PS(r0, r1, r2, r3);
    out.r[0].v = r0, out.r[1].v = r1, out.r[2].v = r2;
    out.t = {};
    return true;
}

}  // namespace

// kept from pose to pose, so that none waits for memory
struct Skin::Work {
    std::vector<P> posed, shape, n, to, faces;
    std::vector<float> skinned_area, area, loose, next, sizes;
    std::vector<uint16_t> moved;
    std::vector<Frame> frames;
    static Work& Get() {
        thread_local Work work;
        return work;
    }
};

bool Skin::Read(const uint8_t* vertices, uint32_t count, const uint8_t* part, size_t size) {
    uint32_t head[2];
    if (size < sizeof head) return false;
    std::memcpy(head, part, sizeof head);
    const size_t points = head[0], triangles = head[1];
    if (!points || points > 0xFFFF || triangles > 0xFFFFF || size != sizeof head + count * 2 + points * 2 + triangles * 6) return false;
    part += sizeof head;
    words_.resize(size_t(count) * kVertexWords);
    std::memcpy(words_.data(), vertices, words_.size() * 4);
    vertex_point_.resize(count);
    std::memcpy(vertex_point_.data(), part, count * 2);
    part += count * 2;
    even_.resize(points), relax_.resize(points);
    for (size_t i = 0; i < points; i++) even_[i] = part[i * 2] * kStep / 255, relax_[i] = part[i * 2 + 1] * kStep / 255;
    part += points * 2;
    triangles_.resize(triangles * 3);
    std::memcpy(triangles_.data(), part, triangles * 6);
    for (uint16_t p : vertex_point_) if (p >= points) return false;
    for (uint16_t p : triangles_) if (p >= points) return false;

    rest_.resize(points), share_.resize(points);
    for (auto& b : bone_) b.resize(points);
    std::vector<bool> seen(points);
    for (uint32_t v = 0; v < count; v++) {
        const uint16_t p = vertex_point_[v];
        if (seen[p]) continue;
        seen[p] = true;
        const uint32_t* w = &words_[size_t(v) * kVertexWords];
        rest_[p] = At(w);
        bone_[0][p] = uint8_t((w[7] & 0xFF) / 3), bone_[1][p] = uint8_t((w[7] >> 8 & 0xFF) / 3);
        share_[p] = float(w[7] >> 16) / 65535;
        if (bone_[0][p] >= kMostBones || bone_[1][p] >= kMostBones) return false;
    }
    if (std::find(seen.begin(), seen.end(), false) != seen.end()) return false;

    std::vector<uint32_t> pairs;
    pairs.reserve(triangles * 6);
    for (size_t t = 0; t < triangles_.size(); t += 3)
        for (int k = 0; k < 3; k++) {
            const uint32_t a = triangles_[t + size_t(k)], b = triangles_[t + size_t((k + 1) % 3)];
            pairs.push_back(a << 16 | b), pairs.push_back(b << 16 | a);
        }
    std::sort(pairs.begin(), pairs.end());
    pairs.erase(std::unique(pairs.begin(), pairs.end()), pairs.end());
    first_.assign(points + 1, 0);
    for (uint32_t pair : pairs) first_[(pair >> 16) + 1]++, near_.push_back(uint16_t(pair));
    for (size_t i = 0; i < points; i++) first_[i + 1] += first_[i];
    part_.resize(points);
    for (size_t i = 0; i < points; i++) part_[i] = 1.0f / float((std::max)(first_[i + 1] - first_[i], 1u));
    toward_.resize(points);
    for (size_t i = 0; i < points; i++) {
        float most = 0;
        toward_[i] = uint16_t(i);
        for (uint32_t n = first_[i]; n < first_[i + 1]; n++) {
            const P d = rest_[near_[n]] - rest_[i];
            if (Dot(d, d) > most) most = Dot(d, d), toward_[i] = near_[n];
        }
    }

    evened_ = PartOf(even_, 0);
    waist_ = PartOf(relax_, 4);  // what is squeezed beside it spreads into it
    std::vector<P> low = rest_;
    Smooth(low, evened_, even_, kEvenRounds, false);
    std::vector<P> n(points);
    Normals(low, n);
    detail_.resize(points);
    for (uint16_t i : evened_.points) detail_[i] = Into(FrameOf(low[i], low[toward_[i]], n[i]), rest_[i] - low[i]);
    area_.resize(points);
    Areas(rest_, area_);
    Normals(rest_, n);
    Smooth(n, evened_, even_, kNormalRounds, true);
    normal_.resize(count), plain_normal_.resize(count);
    for (uint32_t v = 0; v < count; v++) {
        const uint16_t p = vertex_point_[v];
        plain_normal_[v] = Unpack(words_[size_t(v) * kVertexWords + 3]);
        normal_[v] = Into(FrameOf(rest_[p], rest_[toward_[p]], n[p]), plain_normal_[v]);
    }
    return true;
}

Skin::Part Skin::PartOf(const std::vector<float>& share, int wider) const {
    std::vector<uint8_t> in(rest_.size());
    for (size_t i = 0; i < in.size(); i++) in[i] = share[i] > 0;
    for (int w = 0; w < wider; w++) {
        const std::vector<uint8_t> was = in;
        for (size_t i = 0; i < in.size(); i++)
            for (uint32_t n = first_[i]; n < first_[i + 1]; n++) in[i] |= was[near_[n]];
    }
    Part part;
    for (size_t i = 0; i < in.size(); i++) if (in[i]) part.points.push_back(uint16_t(i));
    for (size_t t = 0; t < triangles_.size(); t += 3)
        if (in[triangles_[t]] || in[triangles_[t + 1]] || in[triangles_[t + 2]])
            part.triangles.insert(part.triangles.end(), &triangles_[t], &triangles_[t] + 3);
    std::vector<uint32_t> times(in.size() + 1);
    for (uint16_t p : part.triangles) times[p]++;
    std::vector<uint32_t> at(in.size());
    part.first.push_back(0);
    for (size_t i = 0; i < in.size(); i++)
        if (times[i]) at[i] = part.first.back(), part.touched.push_back(uint16_t(i)), part.first.push_back(at[i] + times[i]);
    part.of.resize(part.triangles.size());
    for (size_t t = 0; t < part.triangles.size(); t++) part.of[at[part.triangles[t]]++] = uint32_t(t / 3);
    return part;
}

void Skin::Smooth(std::vector<P>& points, const Part& part, const std::vector<float>& share, int times, bool unit) const {
    Work& work = Work::Get();
    std::vector<uint16_t>& moved = work.moved;
    moved.clear();
    for (uint16_t i : part.points) if (share[i] > 0) moved.push_back(i);
    if (moved.empty()) return;
    work.to = points;
    P* from = points.data();
    P* to = work.to.data();
    for (int round = 0; round < times; round++, std::swap(from, to))
        for (uint16_t i : moved) {
            P sum;
            for (uint32_t n = first_[i]; n < first_[i + 1]; n++) sum = sum + from[near_[n]];
            const P p = from[i] + (sum * part_[i] - from[i]) * share[i];
            to[i] = unit ? Unit(p) : p;
        }
    if (times % 2) points.swap(work.to);
}

// right for the evened points, which alone are asked for
void Skin::Normals(const std::vector<P>& points, std::vector<P>& o) const {
    std::vector<P>& faces = Work::Get().faces;
    faces.resize(evened_.triangles.size() / 3);
    for (size_t t = 0; t < faces.size(); t++) {
        const P a = points[evened_.triangles[t * 3]];
        faces[t] = Cross(points[evened_.triangles[t * 3 + 1]] - a, points[evened_.triangles[t * 3 + 2]] - a);
    }
    for (size_t k = 0; k < evened_.touched.size(); k++) {
        const uint16_t i = evened_.touched[k];
        P sum;
        for (uint32_t t = evened_.first[k]; t < evened_.first[k + 1]; t++) sum = sum + faces[evened_.of[t]];
        o[i] = even_[i] > 0 ? Unit(sum) : sum;
    }
}

// and these for the waist's
void Skin::Areas(const std::vector<P>& points, std::vector<float>& o) const {
    std::vector<float>& sizes = Work::Get().sizes;
    sizes.resize(waist_.triangles.size() / 3);
    for (size_t t = 0; t < sizes.size(); t++) {
        const P a = points[waist_.triangles[t * 3]];
        sizes[t] = Length(Cross(points[waist_.triangles[t * 3 + 1]] - a, points[waist_.triangles[t * 3 + 2]] - a));
    }
    for (size_t k = 0; k < waist_.touched.size(); k++) {
        float sum = 0;
        for (uint32_t t = waist_.first[k]; t < waist_.first[k + 1]; t++) sum += sizes[waist_.of[t]];
        o[waist_.touched[k]] = sum;
    }
}

void Skin::Pose(const Bone* bones, uint32_t* out) const {
    const size_t points = rest_.size();
    const P middle = bones[0].t;  // near her: far from the level's middle a float has few digits left for her skin
    std::vector<Bone> near_bones(bones, bones + kMostBones), back(kMostBones);
    std::vector<bool> usable(kMostBones);
    for (uint32_t b = 0; b < kMostBones; b++) near_bones[b].t = bones[b].t - middle, usable[b] = Inverse(bones[b], back[b]);

    Work& work = Work::Get();
    std::vector<P>&posed = work.posed, &shape = work.shape, &n = work.n;
    posed.resize(points), shape.resize(points);
    n.assign(points, P{});
    for (size_t i = 0; i < points; i++) {
        const Bone& a = near_bones[bone_[0][i]];
        const Bone& b = near_bones[bone_[1][i]];
        posed[i] = (Turned(rest_[i], a) + a.t) * share_[i] + (Turned(rest_[i], b) + b.t) * (1 - share_[i]);
    }
    std::vector<float>&skinned_area = work.skinned_area, &area = work.area;
    skinned_area.resize(points), area.resize(points);
    Areas(posed, skinned_area);
    Smooth(posed, evened_, even_, kEvenRounds, false);
    Normals(posed, n);
    for (size_t i = 0; i < points; i++)
        shape[i] = even_[i] > 0 ? posed[i] + OutOf(FrameOf(posed[i], posed[toward_[i]], n[i]), detail_[i]) : posed[i];

    Areas(shape, area);
    std::vector<float>&loose = work.loose, &next = work.next;
    loose.assign(points, 0), next.assign(points, 0);
    for (uint16_t i : waist_.points) {
        const float lost = 1 - (std::min)(area[i], skinned_area[i]) / (std::max)(area_[i], 1e-12f);
        const float t = std::clamp((lost - kSqueezed) / (kCrushed - kSqueezed), 0.0f, 1.0f);
        loose[i] = t * t * (3 - 2 * t);
    }
    for (int round = 0; round < kSpreadRounds * 2; round++) {
        for (size_t m = 0; m < waist_.points.size(); m++) {
            const uint16_t i = waist_.points[m];
            float sum = 0;
            for (uint32_t k = first_[i]; k < first_[i + 1]; k++) sum += loose[near_[k]];
            sum *= part_[i];
            next[i] = round < kSpreadRounds ? (std::max)(loose[i], sum) : sum;
        }
        loose.swap(next);
    }
    // a share too small to see is none: most of her stands still here, and such tiny numbers are slow to work with
    for (uint16_t i : waist_.points) loose[i] = loose[i] * relax_[i] > kLeastShare ? loose[i] * relax_[i] : 0;
    Smooth(shape, waist_, loose, kRelaxRounds, false);

    Normals(shape, n);
    Smooth(n, evened_, even_, kNormalRounds, true);
    std::vector<Frame>& frames = work.frames;
    frames.resize(points);
    for (size_t m = 0; m < evened_.points.size(); m++) {
        const uint16_t i = evened_.points[m];
        frames[i] = FrameOf(shape[i], shape[toward_[i]], n[i]);
    }
    std::memcpy(out, words_.data(), words_.size() * 4);
    for (size_t v = 0; v < vertex_point_.size(); v++) {
        const uint16_t p = vertex_point_[v];
        const uint8_t first = bone_[0][p], second = bone_[1][p];
        const float full = even_[p] / kStep;
        if (full <= 0) continue;  // the head, hands and shoes stay on their own two bones
        const P own = Turned(plain_normal_[v], bones[first]) * share_[p] + Turned(plain_normal_[v], bones[second]) * (1 - share_[p]);
        const P normal = Unit(OutOf(frames[p], normal_[v]) * full + Unit(own) * (1 - full));
        const uint8_t on = share_[p] >= 0.5f ? first : second;
        if (!usable[on]) continue;  // the vertex stays on its own two bones
        const P place = Turned(shape[p] - near_bones[on].t, back[on]);
        uint32_t* w = out + v * kVertexWords;
        float f[4];
        Put(place, f);
        std::memcpy(w, f, sizeof(float) * 3);
        w[3] = Pack(Unit(Turned(normal, back[on])));
        w[7] = uint32_t(on) * 3 * 0x101 | 0xFFFF0000;
    }
}

namespace {

constexpr uint32_t kAddress = 0x0FFFFFFF;

struct Job {
    std::shared_ptr<const Skin> skin;
    std::vector<Bone> bones;
    uint32_t* out = nullptr;
    uint32_t address = 0;
    unsigned control = 0;  // how the caller rounds
    bool taken = false;
    void Do() const {
        const unsigned own = _mm_getcsr();
        _mm_setcsr(control);
        skin->Pose(bones.data(), out);
        _mm_setcsr(own);
    }
};

struct Jobs {
    std::mutex m;
    std::condition_variable came, went;
    std::deque<std::shared_ptr<Job>> list;  // those not done
    std::atomic<uint32_t> count{0};

    static Jobs& Get() {
        static Jobs* jobs = new Jobs;  // never taken down: its threads sleep until the game is gone
        return *jobs;
    }
    Jobs() {
        const int threads = std::clamp(int(std::thread::hardware_concurrency()) / 2 - 1, 1, 3);
        for (int i = 0; i < threads; i++)
            std::thread([this] {
                std::unique_lock lock(m);
                for (;;) {
                    if (auto job = Next()) Do(job, lock);
                    else came.wait(lock);
                }
            }).detach();
    }
    std::shared_ptr<Job> Next() const {
        for (const auto& job : list) if (!job->taken) return job;
        return nullptr;
    }
    void Do(std::shared_ptr<Job> job, std::unique_lock<std::mutex>& lock) {
        job->taken = true;
        lock.unlock();
        job->Do();
        lock.lock();
        list.erase(std::find(list.begin(), list.end(), job));
        count.store(uint32_t(list.size()), std::memory_order_release);
        went.notify_all();
    }
    // done here when no thread has begun it
    void Finish(const std::shared_ptr<Job>& job, std::unique_lock<std::mutex>& lock) {
        if (!job->taken) return Do(job, lock);
        went.wait(lock, [&] { return std::find(list.begin(), list.end(), job) == list.end(); });
    }
};

}  // namespace

void Start(std::shared_ptr<const Skin> skin, const Bone* bones, uint32_t* out, uint32_t address) {
    auto job = std::make_shared<Job>();
    job->skin = std::move(skin);
    job->bones.assign(bones, bones + kMostBones);
    job->out = out;
    job->address = address & kAddress;
    job->control = _mm_getcsr();
    Jobs& jobs = Jobs::Get();
    gpu::g_finish_vertices.store(Finish, std::memory_order_release);
    {
        std::lock_guard lock(jobs.m);
        jobs.list.push_back(std::move(job));
        jobs.count.store(uint32_t(jobs.list.size()), std::memory_order_release);
    }
    jobs.came.notify_one();
}

void Finish(uint32_t address) {
    Jobs& jobs = Jobs::Get();
    if (!jobs.count.load(std::memory_order_acquire)) return;
    std::unique_lock lock(jobs.m);
    const auto at = std::find_if(jobs.list.begin(), jobs.list.end(), [&](const auto& job) { return job->address == (address & kAddress); });
    if (at != jobs.list.end()) jobs.Finish(std::shared_ptr<Job>(*at), lock);
}

void FinishAll() {
    Jobs& jobs = Jobs::Get();
    std::unique_lock lock(jobs.m);
    while (!jobs.list.empty()) jobs.Finish(std::shared_ptr<Job>(jobs.list.front()), lock);
}

}  // namespace even
