#pragma once
#include "MinHook.h"
#include <cstddef>
namespace gameplay_hooks {
enum Module : unsigned { Ailment=0, Demon=1, MindBridge=2, Recall=3, Entity=4, Weapon=5, Effects=6, Homing=7, CharacterIcons=8, Behavior=9, Parry=10, ArrowOffset=11, Dodge=12, WeaponPopup=13, CastGuard=14, TeamRoleDraw=15, AccumDecay=16, AspectGuard=17, AncientStone=18, InstantDodge=19, JamaisVu=20, ScholarLink=21, DownedThrow=22, HudBar=23, HeroEnchant=24, ModuleCount=25 };
MH_STATUS Initialize(unsigned owner) noexcept;
MH_STATUS Uninitialize(unsigned owner) noexcept;
MH_STATUS Create(unsigned owner,LPVOID target,LPVOID detour,LPVOID* original) noexcept;
MH_STATUS CreateApi(unsigned owner,LPCWSTR module,LPCSTR name,LPVOID detour,LPVOID* original,LPVOID* target) noexcept;
MH_STATUS Remove(unsigned owner,LPVOID target) noexcept;
MH_STATUS Enable(unsigned owner,LPVOID target,bool enabled) noexcept;
MH_STATUS Queue(unsigned owner,LPVOID target,bool enabled) noexcept;
MH_STATUS ApplyQueued(unsigned owner) noexcept;
std::size_t Count(unsigned owner) noexcept;
unsigned InitializeCalls() noexcept;
}
