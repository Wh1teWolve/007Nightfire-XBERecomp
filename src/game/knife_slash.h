#pragma once
#include <cstdint>

struct X86Context;

namespace game {

// The knife's round (shot) hit struck at contact (0x70430's): blood sprays and is flung from along the cut where the
// blade met the body, the way the blade went (as a player's swing goes across the view: right and down), as the blade
// gets there in a player's own swing. Everyone sees it, bots' strikes too.
void KnifeCut(X86Context& ctx, uint32_t shot, uint32_t contact, uint32_t struck);
void UpdateKnifeCuts(X86Context& ctx);  // once a frame

}  // namespace game
