#pragma once
// 命运武器, one affix again after each finished stage: Core <-> Abyss. Core says when the panel is
// up and what the weapon has; Abyss draws it, takes the input and sends the choice back.
#include <cstdint>
namespace fate_reroll_abi {
inline constexpr const char* PollName="EldenNR_FateRerollPollV1";
inline constexpr const char* PickName="EldenNR_FateRerollPickV1";
inline constexpr std::uint32_t Back=3u,Skip=4u,NameBytes=192u;   // Back: closed without a choice, the reroll is kept for the next grace; Skip: this one is given up
struct View {
    std::uint32_t size=sizeof(View),version=0;   // version: bumps on every change
    std::uint32_t serial=0,shown=0,left=0;       // this opening of the panel; rerolls left (0 = the last one is done, only its result shows)
    std::uint32_t locked=0;                      // bit = a slot that cannot roll (the weapon's identity affix)
    std::uint32_t rolled=0,rolls=0;              // slot + 1 of the last reroll in this opening, how many there were
    std::uint32_t grade=0;                       // 0..3 white, blue, purple, gold; 4 red
    std::uint32_t affix[3]{};
    char name[3][NameBytes]{};                   // the game's own words, UTF-8; empty = the slot is empty
    std::uint32_t weapon=0,icon=0;               // the weapon's ID and its menu picture (EquipParamWeapon.iconId; 0 = not known)
    char weaponName[NameBytes]{};                // its name without the +N, empty = not known
};
static_assert(sizeof(View)==824);
using Poll=std::uint32_t(__cdecl*)(View* out);                             // 1 = the panel is up now (out filled)
using Pick=std::uint32_t(__cdecl*)(std::uint32_t serial,std::uint32_t slot); // slot 0..2, Back or Skip; 1 = queued
}
