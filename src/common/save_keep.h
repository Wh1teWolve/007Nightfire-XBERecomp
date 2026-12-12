#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <type_traits>
#include <vector>

// Host variables that belong to a saved state: what a hook remembers by a guest address, a count or a texture of the
// game's is wrong once the guest's memory is put back, so it goes back with it. A file names its own once:
//   save::Keep g_keep{g_feet, g_shots};
// A state is only taken and put back on the game's thread, between two frames.
namespace save {

using Copy = std::shared_ptr<const void>;

void Register(std::function<Copy()> take, std::function<void(const void*)> put);

// every variable, in the order they were named
std::vector<Copy> TakeKept();
void PutKept(const std::vector<Copy>& kept);  // one first named since gets the value it was named with

// held by host threads while they run guest code or write guest memory
std::recursive_mutex& Gate();

template <class T>
void Assign(T& to, const T& from) {
    if constexpr (std::is_array_v<T>) {
        for (size_t i = 0; i < std::extent_v<T>; i++) Assign(to[i], from[i]);
    } else {
        to = from;
    }
}

struct Keep {
    template <class... T>
    explicit Keep(T&... variables) {
        (One(variables), ...);
    }

private:
    template <class T>
    static void One(T& variable) {
        struct Box {
            T value{};
        };
        Register(
            [&variable]() -> Copy {
                auto box = std::make_shared<Box>();
                Assign(box->value, variable);
                return box;
            },
            [&variable](const void* box) { Assign(variable, static_cast<const Box*>(box)->value); });
    }
};

}  // namespace save

// Guest memory of the host's own (texts, scratch, textures a hook made): its addresses sit in host variables for good,
// so it stays allocated whatever state is put back. src/game, src/driving and src/common get it for mem::AllocSystem (CMakeLists).
#ifndef AllocSystem
namespace mem {
uint32_t AllocHost(uint32_t size, uint32_t align = 16);
}
#endif
