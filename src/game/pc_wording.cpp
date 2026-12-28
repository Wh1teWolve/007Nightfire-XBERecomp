#include "common/pc_wording.h"
#include "game/custom_layout.h"
#include "game/dossier.h"
#include "game/exploding_arrows.h"
#include "game/gun_game.h"
#include "game/round_modes.h"
#include "game/knife.h"
#include "game/pc_fighters.h"
#include "game/pc_guns.h"
#include "game/pc_maps.h"
#include "game/phone_gadget.h"
#include "game/weapon_sets.h"
#include "xdk/hle.h"

// a text by its id, cdecl (id, ...): see src/common/pc_wording.cpp
X86_EXTERN_FUNC(__imp__sub_0006D460);
X86_FUNC(sub_0006D460) {
    uint32_t id = kernel::R32(ctx.esp + 4), from = kernel::R32(ctx.esp);
    __imp__sub_0006D460(ctx, base);
    ctx.eax = game::PcWording(ctx.eax);
    if (uint32_t custom = game::CustomLayoutText(id)) ctx.eax = custom;
    if (uint32_t gun = game::PcGunText(id)) ctx.eax = gun;
    if (uint32_t knife = game::KnifeText(id)) ctx.eax = knife;
    if (uint32_t bow = game::ExpBowText(id)) ctx.eax = bow;
    if (uint32_t phone = game::PhoneText(id)) ctx.eax = phone;
    if (uint32_t set = game::WeaponSetText(id, from)) ctx.eax = set;
    if (uint32_t fighter = game::PcFighterText(id)) ctx.eax = fighter;
    if (uint32_t map = game::PcMapText(id)) ctx.eax = map;
    if (uint32_t weapon = game::DossierText(id)) ctx.eax = weapon;
    if (uint32_t mode = game::GunGameText(id)) ctx.eax = mode;
    if (uint32_t mode = game::RoundModeText(id)) ctx.eax = mode;
    if (uint32_t loadout = game::LoadoutText(id)) ctx.eax = loadout;
}
