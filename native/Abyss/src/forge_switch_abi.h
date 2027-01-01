#pragma once
// 重随已有词条: NightreignTerrainFavor.dll <-> Abyss. A switch on the volcano's and 命运武器's forge menu: off (every
// menu starts so) keeps the weapon's affixes and fills the free slots, on rolls all three again. Abyss draws it and reads the key.
#include <cstdint>
namespace forge_switch_abi {
inline constexpr const char* PollName="EldenNR_ForgeSwitchPollV1";
inline constexpr const char* SetName="EldenNR_ForgeSwitchSetV1";
struct View {std::uint32_t size=sizeof(View),serial=0,on=0,fate=0;}; // serial: this opening of the menu; fate: opened by the card
static_assert(sizeof(View)==16);
using Poll=std::uint32_t(__cdecl*)(View* out);                        // 1 = one of the two menus is up now
using Set=std::uint32_t(__cdecl*)(std::uint32_t serial,std::uint32_t on); // 1 = taken (the menu `serial` is still up)
}
