#pragma once
#include <string>

// Whether GitHub has a newer release than this one. Nothing is sent but the question.
namespace update {

extern const wchar_t* const kPage;  // the newest release's

void Look();  // asks, on a thread of its own
std::string Newer();  // its version, empty when there is none or no answer comes soon

}  // namespace update
