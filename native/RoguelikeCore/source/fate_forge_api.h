#pragma once
// 命运武器: NightreignTerrainFavor.dll exports, called by Core on the game update thread (GetProcAddress, optional).
#include <cstdint>
namespace fate_forge {
inline constexpr std::uint32_t Card=8974300u; // ability card; its name is the forge menu's title
struct View {
 std::uint32_t size{sizeof(View)},slot{};
 std::uint32_t handle{},weapon{};          // instance handle, weapon ID with its reinforcement level
 std::uint32_t grade{},red{};              // native quality 0..3 (white, blue, purple, gold); red = cursed weapon
 std::uint32_t affix[3]{};std::uint32_t pad{};
 std::uint64_t serial{};                   // the menu this weapon was forged in
};
static_assert(sizeof(View)==48);
enum Result:std::uint32_t {Unavailable=0,Ok=1,NotFound=2,AlreadyGold=3,NotReinforceable=4,Rejected=5,Locked=6};
// state: the 32-byte native menu state. Returns the menu's serial, 0 when it did not open.
using OpenFn=std::uint32_t(__cdecl*)(void* state);
// Ok once the menu `serial` committed a weapon.
using ResultFn=std::uint32_t(__cdecl*)(View* view);
// The weapon now: by handle, else (find) the one with the same ID and affixes.
using InspectFn=std::uint32_t(__cdecl*)(View* view,std::uint32_t find);
// One quality up (red: straight to gold), affixes with it.
using PromoteFn=std::uint32_t(__cdecl*)(View* view);
// EldenNR_FateRerollV1: roll one affix (slot 0..2) again at the weapon's quality, never the same one; the other two
// stay. Locked = the weapon's identity affix (skin gloves). view as from InspectFn; Ok = the affixes as they are now.
using RerollFn=std::uint32_t(__cdecl*)(View* view,std::uint32_t slot);
}
