#pragma once
#include <cstdint>

#include "xdk/hle.h"

// The dossier's weapons, with those the game left out of it and those this version adds.
namespace game {

uint32_t DossierText(uint32_t id);  // the text by one of our ids, 0 for the game's own
// a weapon's picture: a file from xray\ (tools/dossier), null for any other id; and the game's picture without it
const char* DossierPicture(uint32_t id);
uint32_t DossierHostPicture(uint32_t id);

// The codename page's list has the Dossier right after Secret Unlocks: while the game's own handler of that list runs,
// the row it reads past ours is one less (exit_menu.cpp's widget message hook)
void ShiftCodenameRow(uint32_t widget, uint32_t message, uint32_t& row);
bool CodenameListPlace(X86Context& ctx);  // 0x759D0 is to put that list on a row: our rows given in place of the game's

// Records and Rewards laid over the game's pages: made and kept up each frame one of them takes input
void UpdateDossierPages(X86Context& ctx, uint32_t record, uint32_t page);
bool DrawRewardCard(X86Context& ctx);  // a sprite about to be queued (hud.cpp): the reward card's is drawn tilted
bool AnimateWonRewards(X86Context& ctx);  // and the rows of the Rewards page after a mission come in one by one
// the mouse at x, y of the page, for the card to lean toward: -1 or 1 over the mission row's left or right arrow
int PointAtDossier(uint32_t page, int x, int y);
void DossierPointerGone();

// Two of the game's medal rewards have another's picture in its table (0x17F478): Island Infiltration's platinum Bond
// Tux has plain Bond's, Countdown's silver Explosive Scenery the laser watch of its gold. Put right in the table, for
// the game's pages and ours alike; each level start (level_start.cpp), as nothing else writes there
void FixRewardPictures();

}  // namespace game
