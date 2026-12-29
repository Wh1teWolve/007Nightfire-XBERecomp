#pragma once
#include <cstdint>
#include <span>

#include "xdk/hle.h"

namespace game {

// The knife of the multiplayer matches: the M9 Bayonet (third_party/m9_knife, CC BY 4.0), in models\knife.pcg beside
// the exe. To the game it is a weapon record of its own made from the punch's, and its strike is made as a punch's round,
// which kills whoever it hits; at someone a few steps ahead the player lunges first (weapon_fixes.cpp). Whoever has it
// has it in place of the punch, with its own swing drawn in the fists' figure.

// its weapon record in a match, and its number in the weapon sets (weapon_sets.cpp): LendPcGuns (pc_guns.cpp) fills
// the record when a set has it. The matches leave it empty; the missions lend it to the PC guns.
constexpr uint32_t kKnifeRecord = 0x46;
constexpr uint32_t kKnife = kKnifeRecord;
constexpr float kKnifeSlashTime = 0.55f;  // seconds a slash takes, 45% longer than the punch it is played over
constexpr float kKnifeCutTime = 0.5f;     // and the cut a lunge ends in
constexpr float kKnifeResting = 0.2f;      // after either, before the next strike or lunge
constexpr float kKnifeDrawTime = 0.38f;   // taking it out: brought up from below the view, no strike till it is up
float KnifeClock();                       // seconds of play, the pause left out
bool KnifeHere();     // its file is there and good
bool KnifeOffered();  // a match may have it
bool KnifeInPlay();   // this match has it
void LendKnife(std::span<uint32_t> weapons);  // with kKnife among them it is in play
void TakeBackKnife();
uint32_t KnifeText(uint32_t id);  // its name by our id, 0 for any other
uint32_t KnifeName();             // the name's id
uint32_t KnifeResource(X86Context& ctx, uint32_t id);  // the mesh resource it lies about and is held with, 0 for another id
void FreeKnife(X86Context& ctx);  // the level's tables are about to empty
void ForgetKnifeBuffers();        // the engine let every buffer go

// a match's frame: whoever has the knife has no punch, and puts the fists away for it
void KnifeFrame(X86Context& ctx);
void KnifeOutAgain(uint32_t object);  // it comes up from below the view once more (after the bomb)
// a character can strike with the knife, or has nothing else (the modes' rules, bots' brains)
bool HasKnife(uint32_t object);
void GiveKnife(X86Context& ctx, uint32_t object);

// where a player's knife strike starts and goes: from the eyes along the view, since the figure's fist is posed away
// from where the game would take it (a round is made, 0x211F0, weapon_fixes.cpp). False for anyone else.
// a round is the knife's: whoever it hits dies, as with Halo's sword
bool KnifeRound(uint32_t round);
// the knife's strike is made as the fists' round, which the game lets hit, and remembered as the knife's: the record to
// make it with, then the round made
uint32_t KnifeStrikeRecord(uint32_t record);
void KnifeStruck(uint32_t record, uint32_t round);
constexpr float kKnifeKills = 1000;  // the damage of its hit, past any health and armour
bool KnifeAim(uint32_t player, float from[3], float way[3]);
// seconds till the blade of a strike that has just hit reaches the middle of the view, as a player's slash is drawn: 0
// for anyone else
float KnifeCutIn(uint32_t object);
// one of the four people's eyes: their view's place and axes, whatever they hold; false for anyone else (a bot,
// another copy's player)
bool PersonEyes(uint32_t object, float from[3], float way[3], float right[3], float up[3]);
// a striker's right and up: a player's eyes', another's body's (up is then the world's)
bool KnifeAxes(uint32_t object, float right[3], float up[3]);

// first person: round a figure's draw (0x16C20, fov.cpp), its bones just posed (bones.cpp), a mesh of it about to draw
// (0xDDE50, xray.cpp), before the hand's own
void BeginKnife(uint32_t figure);
void EndKnife();
bool PosesKnifeArms(uint32_t object);
void PoseKnifeArms(uint32_t instance);
void DrawKnife(X86Context& ctx, uint32_t item);
// another's right hand, its bones just posed (bones.cpp), closed round the knife it holds
bool HoldsKnife(uint32_t object);
void CloseFist(uint32_t object, uint32_t instance);
uint32_t KnifeWorldMatrix(uint32_t item, uint32_t matrix);  // another's knife, stood up in the hand

}  // namespace game
