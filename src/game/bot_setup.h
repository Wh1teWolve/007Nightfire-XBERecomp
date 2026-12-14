#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "xdk/hle.h"

// The computer players as the menus set them up (match_slots::kSetup): how many, who they are, what they can do and
// whose side they are on. A character has skills and a personality of its own; a difficulty moves the skills up or down
// from there, so that a good shot stays better than the others.
namespace game::bots {

enum class Level { Easy, Default, Hard, Other };  // Other: mixed among them, or a bot's skills set one by one
constexpr int kLevels = 3;
enum class Sides { Even, Mi6, Phoenix, Other };

enum Skill { kPersonality, kAccuracy, kAggression, kSpeed, kReaction, kRecovery, kHealth, kSkills };

int Count();
void SetCount(X86Context& ctx, int count);
int Most();

uint32_t Character(int bot);
void ChangeCharacter(X86Context& ctx, int bot, int step);  // to the next one unlocked, with its own personality
void Shuffle(X86Context& ctx);                             // everyone, to ones of their side in a team game
bool Fixed(X86Context& ctx, int bot);  // one of the films' characters, whose skills the game lets nobody set

Level LevelOf(X86Context& ctx, int bot);
void SetLevel(X86Context& ctx, int bot, Level level);
Level LevelOfAll(X86Context& ctx);
void SetLevelOfAll(X86Context& ctx, Level level);  // Other mixes them

int SkillStep(int bot, Skill skill);  // the worst or least is 0
int SkillSteps(Skill skill);
void ChangeSkill(X86Context& ctx, int bot, Skill skill, int step);
void GiveSkillsToAll(X86Context& ctx, int bot);  // not the personality, nor to those that are fixed

bool TeamGame();
bool OnMi6(int bot);
void ChangeSide(X86Context& ctx, int bot);
Sides SidesNow();
void SetSides(X86Context& ctx, Sides sides);
int PeopleOn(bool mi6);
void Settle(X86Context& ctx);  // the sides after the mode, the people or the bots changed

}  // namespace game::bots
