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
void Remove(X86Context& ctx, int bot);  // those after it move up; it waits past the last, to come back as it was
int Most();

uint32_t Character(int bot);
void ChangeCharacter(X86Context& ctx, int bot, int step);  // to the next one unlocked, with its own personality
void Shuffle(X86Context& ctx);                             // everyone, to ones of their side in a team game
bool Fixed(X86Context& ctx, int bot);  // one of the films' characters, whose skills the game lets nobody set

Level LevelOf(X86Context& ctx, int bot);
void SetLevel(X86Context& ctx, int bot, Level level);
Level LevelOfAll(X86Context& ctx);
void SetLevelOfAll(X86Context& ctx, Level level);  // Other mixes them

// All bots with a player's speed and health, in place of their characters' or those set for them, which are kept. The
// personality and the other skills are theirs either way.
bool AsPlayer();
void SetAsPlayer(bool as_player);
constexpr bool OfBody(int skill) { return skill == kSpeed || skill == kHealth; }

int SkillStep(int bot, Skill skill);  // the worst or least is 0
int SkillSteps(Skill skill);
void ChangeSkill(X86Context& ctx, int bot, Skill skill, int step);
void GiveSkillsToAll(X86Context& ctx, int bot);  // not the personality, nor to those that are fixed

bool TeamGame();
bool OnMi6(int bot);
void ChangeSide(X86Context& ctx, int bot);
void PutOnSide(int bot, bool mi6);  // chosen by hand from then on
Sides SidesNow();
void SetSides(X86Context& ctx, Sides sides);
int PeopleOn(bool mi6);
void Settle(X86Context& ctx);  // the sides after the mode, the people or the bots changed

// the people of this PC, by their place on the join page (0 to 3), as the local lobby changes them
std::string CharacterName(X86Context& ctx, uint32_t character);  // Latin-1, empty for none
uint32_t PersonCharacter(int place);
void ChangePersonCharacter(X86Context& ctx, int place, int step);  // to the next one unlocked; one Bond in a match
bool PersonOnMi6(int place);
void SetPersonTeam(X86Context& ctx, int place, bool mi6);

// While a player's list of characters is filled (0x7F3D0: page, player, MI6 barred, ?). Without teams the game lets one
// person in the match be of MI6 and makes everyone else choose among Phoenix's; all fight all there all the same. This
// offers every character, but Bond in his suits, of whom there is one in a match as with teams.
class OpenList {
public:
    OpenList(X86Context& ctx, uint32_t args);
    ~OpenList();
    OpenList(const OpenList&) = delete;
    OpenList& operator=(const OpenList&) = delete;

private:
    X86Context& ctx_;
    uint32_t args_ = 0;  // 0 with teams: the list as the game has it
    uint32_t barred_ = 0;
    uint8_t owner_ = 0;
    std::vector<uint32_t> turned_;  // MI6's characters made Phoenix's for it
};

}  // namespace game::bots
