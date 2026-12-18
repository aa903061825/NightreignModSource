#pragma once
// Included inside terrain. Only six forge-menu CALL sites use these wrappers.
// Do not change global rarity, weapon PARAM rows, the native quota or portable menus.
using EligibilityFn=bool(__fastcall*)(const void*);
using DisplayGradeFn=U8(__fastcall*)(const void*);
using BaseGradeFn=bool(__fastcall*)(U8*,const U32*);
using GenerateFn=UP(__fastcall*)(const void*,void*);
EligibilityFn originalEligibility{};
DisplayGradeFn originalDisplayGrade{};
BaseGradeFn originalBaseGrade{};
GenerateFn originalGenerate{};
using ReinforceableFn=bool(*)(U32);
ReinforceableFn originalReinforceable{};
struct NativeWeaponParam {U32 id{},pad{};UP row{};U32 base{},pad2{},reinforceId{},pad3{};UP reinforceRow{};U32 version{},pad4{};};
static_assert(sizeof(NativeWeaponParam)==0x30&&offsetof(NativeWeaponParam,reinforceRow)==0x20);
bool NativeReinforceable(U32 weapon) noexcept {
 __try {NativeWeaponParam wrapped{};
  reinterpret_cast<UP(__fastcall*)(NativeWeaponParam*,int)>(image+0xea7fc0)(&wrapped,static_cast<int>(weapon));
  return wrapped.row&&reinterpret_cast<bool(__fastcall*)(NativeWeaponParam*)>(image+0xea8300)(&wrapped);
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}

struct ReforgeTarget {U32 oldWeapon{},newWeapon{};U8 displayGrade{},baseGrade{};};

bool MapForgeMenuContext() noexcept {
 if(!active.load(std::memory_order_acquire))return false;
 const UP player=LocalPlayer(),data=LocalData();
 if(!player||!data)return false;
 // List construction can run inside the native Open, before its token is returned.
 if(openingSource.serial&&openingSource.player==player&&openingSource.data==data)return true;
 const Token live=LiveToken();
 AcquireSRWLockShared(&sourceLock);const bool ok=SameToken(source,live);ReleaseSRWLockShared(&sourceLock);
 return ok;
}
bool BoundReforgeContext(UP item) noexcept {
 if(!active.load(std::memory_order_acquire)||!item)return false;
 AcquireSRWLockShared(&bindingLock);const Bound bound=bindings.Peek(item);ReleaseSRWLockShared(&bindingLock);
 if(!bound.captured)return false;
 const UP player=LocalPlayer(),data=LocalData();
 const U32 slot=Read<U32>(item+0x50,0xffffffffu),weapon=Read<U32>(item+0x54,0xffffffffu);
 U32 handle{};
 return player&&data&&SelectedHandle(data,slot,handle)&&BoundOwner(bound,player,data,slot,weapon,handle);
}
bool ProposeReforgeTarget(UP item,ReforgeTarget& proposal) noexcept {
 // Native displayed red (9) is NOT a reinforcement level. 6A4C00 returns the
 // underlying quality from the exact weapon ID without consulting curse flags.
 // Native ordinary forge computes target = oldID + (3 - underlyingQuality).
 proposal={};
 if(!item||!originalDisplayGrade||!originalBaseGrade)return false;
 const U32 oldWeapon=Read<U32>(item+0x54,0xffffffffu);
 if(!Weapon(oldWeapon))return false;
 __try {
  const U8 display=originalDisplayGrade(reinterpret_cast<const void*>(item));
  if(display!=3u&&display!=9u)return false;
  U8 underlying=0xffu;
  if(!originalBaseGrade(&underlying,&oldWeapon)||underlying>3u)return false;
  // Preserve the native reinforceability check for red lower-grade weapons.
  // Gold reforge is the intentional exception: no higher level is requested.
  if(underlying<3u&&(!originalReinforceable||!originalReinforceable(oldWeapon)))return false;
  const U32 target=oldWeapon+3u-underlying;
  if(target<oldWeapon||target-target%100u!=oldWeapon-oldWeapon%100u||!Weapon(target))return false;
  U8 finalGrade=0xffu;
  if(!originalBaseGrade(&finalGrade,&target)||finalGrade!=3u)return false;
  proposal={oldWeapon,target,display,underlying};return true;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool __fastcall EligibilityHook(const void* item) {
 // Keep all native base/item filters and ordinary upgrade behavior. Only the
 // exact annotated map-forge view may reforge already-gold or cursed weapons.
 const bool normal=originalEligibility(item);
 if(normal||!MapForgeMenuContext())return normal;
 ReforgeTarget target{};
 const bool extra=ProposeReforgeTarget(reinterpret_cast<UP>(item),target);
 if(extra){static std::atomic<unsigned> reports{};
  if(reports.fetch_add(1)<24)Log("FORGE_TARGET_ALLOWED|old=%u|target=%u|display=%u|base=%u|map_forge_only=1",target.oldWeapon,target.newWeapon,target.displayGrade,target.baseGrade);
 }
 return extra;
}
bool UpdateReforgePreview(UP destination,const ReforgeTarget& target) noexcept {
 // The native generator first constructs/copies a complete UiItem. For gold/red
 // its >=3 guard returns that unchanged copy. Modify only the copied item ID,
 // and the matching embedded DTO's ID/curse bits when it is actually present.
 // Do not memcpy an owning UiItem or alter the live inventory during a preview.
 if(!destination)return false;
 __try {
  const U32 current=Read<U32>(destination+0x54,0xffffffffu);
  if(current!=target.oldWeapon&&current!=target.newWeapon)return false;
  const U32 cached=Read<U32>(destination+0xb0,0xffffffffu);
  if(cached==target.oldWeapon||cached==target.newWeapon){
   *reinterpret_cast<U32*>(destination+0xb0)=target.newWeapon;
   *reinterpret_cast<U8*>(destination+0xce)=static_cast<U8>(Read<U8>(destination+0xce)&~3u);
  }
  *reinterpret_cast<U32*>(destination+0x54)=target.newWeapon;
  return true;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
UP __fastcall GenerateHook(const void* item,void* out) {
 const UP input=reinterpret_cast<UP>(item),output=reinterpret_cast<UP>(out);
 ReforgeTarget target{};
 const bool extra=input!=output&&(MapForgeMenuContext()||BoundReforgeContext(input))&&ProposeReforgeTarget(input,target);
 const UP result=originalGenerate(item,out); // Native construction/copy exactly once.
 if(extra){
  const bool updated=result==output&&UpdateReforgePreview(output,target);
  static std::atomic<unsigned> reports{};
  if(reports.fetch_add(1)<32)Log("FORGE_TARGET_RESULT|old=%u|new=%u|display=%u|base=%u|updated=%u|native_construction_preserved=1|no_inventory_write=1",target.oldWeapon,target.newWeapon,target.displayGrade,target.baseGrade,static_cast<U32>(updated));
 }
 return result;
}
