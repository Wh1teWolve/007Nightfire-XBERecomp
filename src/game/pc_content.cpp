#include "game/pc_content.h"

#include "common/lan.h"
#include "common/match_slots.h"
#include "common/options.h"
#include "game/lan_match.h"
#include "game/pc_fighters.h"
#include "game/pc_guns.h"
#include "game/pc_maps.h"
#include "game/weapon_sets.h"
#include "kernel/memory.h"

uint32_t game::PcContentHere() {
    static const uint32_t here = (PcFightersHere() ? kPcFighters : 0) | (SnowFighterHere() ? kPcSnow : 0) | (PcGunsHere() ? kPcGunsToo : 0) |
                                 (FamasHere() ? kFamasToo : 0) | (RetroGunsHere() ? kRetroGunsToo : 0) | (RetroFightersHere() ? kRetroFighters : 0) |
                                 (RetroMapsHere() ? kRetroMaps : 0) | (PcMapHere(kRetroOwnMapNumber) ? kRetroOwnMap : 0) | RetroMadeAs() * kRetroMade | PcMapsHere() * kPcMaps;
    return here;
}

uint32_t game::PcContent() {
    if (lan::Hosting()) {
        uint32_t retro = kRetroParts | kRetroMadeMask | (PcMapNumber() == kRetroOwnMapNumber ? kRetroOwnMap : 0);
        // the FAMAS only when every guest has it: without it a guest's weapons would be other ones. Not changed in a match
        static bool famas = true, snow = true;
        if (!LanMatchOn()) famas = lan::GuestsHave(kFamasToo), snow = lan::GuestsHave(kPcSnow);
        return PcContentHere() & ((famas ? kFamasToo : 0) | (snow && Opt().host_pc_content ? kPcSnow : 0) | (Opt().host_pc_content ? kAllOfPc : 0) | (Opt().host_retrowars && RetroWarsWhole() ? retro : 0));
    }
    lan::Rules rules;
    return lan::Guest() && lan::HostRules(rules) ? PcContentHere() & rules.pc_content : PcContentHere();
}

bool game::RetroWarsWhole() { return (PcContentHere() & kRetroParts) == kRetroParts && (PcContentHere() & kRetroMadeMask); }

game::Missing game::MissingOf(uint32_t asked) {
    Missing out;
    uint32_t lacks = asked & ~PcContentHere();
    out.pc = lacks & kAllOfPc;
    if (asked & kRetroParts) {
        out.retro = lacks & kRetroParts;
        out.retro_other = !out.retro && (asked & kRetroMadeMask) != (PcContentHere() & kRetroMadeMask);
        out.retro_map = !out.retro && !out.retro_other && (lacks & kRetroOwnMap);
    }
    return out;
}

void game::KeepToPcContent() {
    using kernel::G;
    constexpr uint32_t kJoined = 0x245240, kJoinSize = 0x10, kJoinCharacter = 8;
    constexpr uint32_t kBots = match_slots::kSetup + match_slots::kSetupCharacter;
    uint32_t may = PcContent();
    for (uint32_t i = 0; i < match_slots::kPeople; i++) {
        uint32_t& character = G<uint32_t>(kJoined + i * kJoinSize + kJoinCharacter);
        character = PcFighterStandIn(character);
    }
    for (uint32_t i = 0; i < match_slots::kComputers; i++) {
        uint8_t& character = G<uint8_t>(kBots + i * match_slots::kSetupSize);
        character = uint8_t(PcFighterStandIn(character));
    }
    if (uint32_t map = PcMapNumber(); map && !PcMapAllowed(map)) SetPcMap("");
    if (!(may & kPcGunsToo)) DropPcWeaponSet();
    DropRetroWeaponSet();
}

bool game::RetroLooksWanted() { return Opt().retro_looks; }
