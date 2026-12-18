#pragma once
#include <cstdint>
#include <cstring>
// Optional, process-local notification after the owned lifecycle admitted a
// private enemy DOT. No game hook, packet, saved effect, or enemy pointer cache.
namespace fate_enemy_interop {
inline constexpr char AppliedExport[]="EldenNR_FateEnemyAilmentAppliedV1";
inline constexpr char StockReceivedExport[]="EldenNR_AilmentVicinityReceivedV1";
inline constexpr std::uintptr_t EnemyVtableRva=0x2C18120;
inline constexpr std::uintptr_t PlayerVtableRva=0x2C307F8;
inline constexpr std::size_t OriginalTeamOffset=0x74;
inline constexpr unsigned char HostileNpcTeam=6;
inline constexpr std::uintptr_t OriginalTeamGetterRva=0x3D1BA0;
inline constexpr unsigned char OriginalTeamGetterBytes[]={0x0F,0xB6,0x41,0x74,0x88,0x02,0x48,0x8B,0xC2,0xC3};
// Supported NR's original-team getter (RVA 0x3D1BA0) reads ChrIns+0x74.
// Invading c0000 NPCs retain PlayerIns for their actions and independent data,
// but team 6 admits them to the enemy-only ailment lifecycle and notifications.
// Friendly PlayerIns, ordinary players and unknown objects retain their routes.
enum class ActorClass {Unknown,Player,Enemy};
inline ActorClass Classify(std::uintptr_t base,const void* actor) noexcept {
 if(!base||!actor)return ActorClass::Unknown;
 __try {
  std::uintptr_t vtable{};std::memcpy(&vtable,actor,sizeof(vtable));
  if(vtable==base+EnemyVtableRva)return ActorClass::Enemy;
  if(vtable!=base+PlayerVtableRva)return ActorClass::Unknown;
  unsigned char team{};std::memcpy(&team,static_cast<const unsigned char*>(actor)+OriginalTeamOffset,sizeof(team));
  return team==HostileNpcTeam?ActorClass::Enemy:ActorClass::Player;
 } __except(1) {return ActorClass::Unknown;}
}
using AppliedFn=std::uint32_t(__cdecl*)(std::uintptr_t,void*,std::uint32_t);
}
