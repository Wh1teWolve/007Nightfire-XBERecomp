#include "common/save_keep.h"

namespace {

struct Variable {
    std::function<save::Copy()> take;
    std::function<void(const void*)> put;
    save::Copy first;  // as it was named
};

std::vector<Variable>& Variables() {
    static std::vector<Variable> all;
    return all;
}

}  // namespace

void save::Register(std::function<Copy()> take, std::function<void(const void*)> put) {
    Copy first = take();
    Variables().push_back({std::move(take), std::move(put), std::move(first)});
}

std::vector<save::Copy> save::TakeKept() {
    std::vector<Copy> kept;
    for (const Variable& v : Variables()) kept.push_back(v.take());
    return kept;
}

void save::PutKept(const std::vector<Copy>& kept) {
    auto& all = Variables();
    for (size_t i = 0; i < all.size(); i++) all[i].put(i < kept.size() ? kept[i].get() : all[i].first.get());
}

std::recursive_mutex& save::Gate() {
    static std::recursive_mutex gate;
    return gate;
}
