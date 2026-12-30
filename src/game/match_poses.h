#pragma once
#include <cstdint>

struct X86Context;

// How the others in a match look as they move: people and computer players alike, here and on another PC. Look only:
// where they are, how fast they go and what hits them stay as they were.
namespace game {

// round the update of a character's actions (0x35CB0): one that sets off walks before it runs, and walks backwards
class MatchSteps {
public:
    explicit MatchSteps(uint32_t pair);  // its object and its data
    void After(X86Context& ctx);         // the update is done

private:
    uint32_t pair_ = 0, data_ = 0, run_ = 0, walk_ = 0;
    bool walks_ = false, stops_ = false;
};

// a character's bones as just posed: the gun up as it fires on the move, and a jump
bool PosedInMatch(uint32_t object);
void PoseInMatch(X86Context& ctx, uint32_t object, uint32_t instance, uint32_t parents);

bool ClimbsInMatch(uint32_t object);  // on a ladder or a rope, as last posed

// a round was made (0x211F0), 0 for none, from a place
void MatchRound(uint32_t round, uint32_t shooter, uint32_t record, uint32_t origin);

// a bullet of someone's own gun in a match, which leaves a streak whoever fires it
bool LeavesStreak(uint32_t round);

// while an object is drawn in a view: a round flies from its shooter's gun, not from their eyes, for all but the shooter
class FromMuzzle {
public:
    FromMuzzle(X86Context& ctx, uint32_t object, uint32_t view);
    ~FromMuzzle();
    bool Skipped() const { return skipped_; }  // the shooter sees no streak from their own eyes
    FromMuzzle(const FromMuzzle&) = delete;
    FromMuzzle& operator=(const FromMuzzle&) = delete;

private:
    uint32_t object_ = 0;
    bool skipped_ = false;
    float was_[19];
};

}  // namespace game
