#pragma once
#include "common/key_pictures.h"

// The small pictures of the page that lists the matches to join, drawn once each.
namespace game {

const KeyPicture* PlaceIcon(bool online);  // a globe, or PCs wired together
const KeyPicture* PcBadge(bool here);      // PC, golden where what it asks for is installed, else grey with a stroke through it
const KeyPicture* RetroBadge(bool here);   // RW, the same
constexpr int kBadgeWide = 22, kBadgeTall = 14;  // the shape it is drawn for, in the menus' units
const KeyPicture* ChoiceArrow(bool right);
const KeyPicture* ScrollArrow(bool down);

}  // namespace game
