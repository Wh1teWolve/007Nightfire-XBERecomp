#pragma once
#include <cstdint>

#include "xdk/hle.h"

namespace game::gadget_art {
struct Moment;
}

// Bond's phone, a gadget of its own in the missions: its screen has the mission's objectives and a map of the enemies
// near, and aiming brings it up to the eyes. The grapple it was is a gun now (models\grapple.pcg, pc_guns.cpp).
namespace game {

constexpr uint32_t kPhoneRecord = 0x49;  // of the weapon records, which the game leaves empty

void PhoneFrame(X86Context& ctx, uint32_t player);  // the player's first-person weapon was updated (0xBCAA0)
void PhoneInMatches(bool there);  // the matches have it as well, if their level has the grapple: to try it
bool PhoneInHand(uint32_t player);
bool PhoneIsOut(uint32_t player);  // in hand, and neither being taken out nor put away
bool HasPhone(uint32_t player);  // in hand or not, and alive to hear it
bool PhoneRaised(uint32_t player);  // it is on its way to the eyes or there
void FillPhone(gadget_art::Moment& moment);  // what its screen shows now, as PhoneFrame has it

// round the game's next weapon and next gadget (0xBA280): the phone among the gadgets, whose steps would pass it by
class PhoneStep {
public:
    PhoneStep(uint32_t player, int step, bool gadgets);
    ~PhoneStep();
    PhoneStep(const PhoneStep&) = delete;
    PhoneStep& operator=(const PhoneStep&) = delete;

private:
    uint32_t character_ = 0, controller_ = 0;
    int step_;
    bool gadgets_;
    uint8_t held_ = 0, was_before_ = 0;
};

void SeePhone(uint32_t item, uint32_t matrix);  // a mesh draws (0xDDE50): where the phone's screen is
// true while it is in the hand: angle, which its figure is drawn with, gets narrower, or the fingers round it would be
// seen from so near that they hid the rest
bool PhoneNarrows(uint32_t player, float& angle);
// moves the camera (0x2FF16C) for the draws of its figure, so that the phone is held where its screen can be read, and
// aiming brings it up to the eyes. tall is the tangent
// of half the angle it is drawn with, wide the same across. False until it was seen once
bool PhoneView(uint32_t index, float camera[16], float tall, float wide);
// the bones of the hands' figure were made (0xDD290): the hand is turned and moved, its shape
// kept, to hold our wider phone lower down: the fingers' tips short of the keys, the thumb upright along its right side
bool PosesPhoneHand(uint32_t object);
void PosePhoneHand(uint32_t instance);

uint32_t PhoneText(uint32_t id);  // its name, 0 for any other id

}  // namespace game
