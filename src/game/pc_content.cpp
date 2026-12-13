#include "game/pc_content.h"

#include "common/lan.h"
#include "common/match_slots.h"
#include "common/options.h"
#include "game/pc_fighters.h"
#include "game/pc_guns.h"
#include "game/pc_maps.h"
#include "game/weapon_sets.h"
#include "kernel/memory.h"

uint32_t game::PcContentHere() {
    static const uint32_t here = (PcFightersHere() ? kPcFighters : 0) | (PcGunsHere() ? kPcGunsToo : 0) |
                                 (FamasHere() ? kFamasToo : 0) | PcMapsHere() * kPcMaps;
    return here;
}

uint32_t game::PcContent() {
    if (lan::Hosting()) return PcContentHere() & (Opt().host_pc_content ? ~0u : kFamasToo);
    lan::Rules rules;
    return lan::Guest() && lan::HostRules(rules) ? PcContentHere() & rules.pc_content : PcContentHere();
}

void game::KeepToPcContent() {
    using kernel::G;
    constexpr uint32_t kJoined = 0x245240, kJoinSize = 0x10, kJoinCharacter = 8;
    constexpr uint32_t kBots = match_slots::kSetup + match_slots::kSetupCharacter;
    uint32_t may = PcContent();
    if (!(may & kPcFighters)) {
        for (uint32_t i = 0; i < match_slots::kPeople; i++) {
            uint32_t& character = G<uint32_t>(kJoined + i * kJoinSize + kJoinCharacter);
            character = PcFighterStandIn(character);
        }
        for (uint32_t i = 0; i < match_slots::kComputers; i++) {
            uint8_t& character = G<uint8_t>(kBots + i * match_slots::kSetupSize);
            character = uint8_t(PcFighterStandIn(character));
        }
    }
    if (uint32_t map = PcMapNumber(); map && !(may & kPcMaps << (map - 1))) SetPcMap("");
    if (!(may & kPcGunsToo)) DropPcWeaponSet();
}
