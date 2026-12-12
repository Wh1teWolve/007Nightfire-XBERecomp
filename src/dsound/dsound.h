#pragma once
#include <mutex>

namespace dsound {

std::recursive_mutex& Lock();  // held while the mixer reads the voices and the guest's samples

}  // namespace dsound
