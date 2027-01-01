#pragma once
// 命运武器: opening the menu, its title, the volcano's once-per-run flag, and the promotions outside any menu.
using QuotaFn=void(__fastcall*)(void*,const U32*,bool,const void*,bool,bool);
using TitleFn=UP(__fastcall*)(void*,U32);
using TextFn=UP(__fastcall*)(void*,U32,U32,const wchar_t*); // out, FMG binder ID, text ID, fallback
using ReplaceFn=void(__fastcall*)(void*,U32,U32);           // PlayerGameData+1D8, inventory slot, weapon ID (merchant path)
struct NativeWrapper {U32 handle{},pad{};UP object{};U32 item{0xffffffffu},pad2{};};
using WrapFn=UP(__fastcall*)(NativeWrapper*,const U32*);
QuotaFn originalQuota{};TitleFn originalTitle{};TextFn nativeText{};ReplaceFn nativeReplace{};WrapFn nativeWrap{};
inline constexpr U32 QuotaFlag=9194u,BuffNames=51u; // t701006000's once-per-run flag; PermanentBuffName.fmg
inline constexpr U64 FateTitleMs=10000;
bool FateMenu() noexcept {
 const Forge context=MenuContext();if(context!=Forge::None)return context==Forge::Fate;
 const U64 at=fateOpenedAt.load();return at&&GetTickCount64()-at<FateTitleMs; // the view is built before its token is live
}
// 98264B: the volcano is used up only by a forge in the volcano.
void __fastcall QuotaHook(void* manager,const U32* flag,bool on,const void* detail,bool a,bool b) {
 if(active.load(std::memory_order_acquire)&&on&&Read<U32>(reinterpret_cast<UP>(flag))==QuotaFlag&&(MenuContext()==Forge::Fate||fateCommitted.load())){
  Log("FATE_QUOTA_KEPT|flag=%u",QuotaFlag);return;
 }
 originalQuota(manager,flag,on,detail,a,b);
}
// 981EC4: 「强化至传说级（仅限一次）」 is wrong for the card's menu; the card's own name instead, in the game's language.
UP __fastcall TitleHook(void* out,U32 id) {
 if(!active.load(std::memory_order_acquire)||!FateMenu())return originalTitle(out,id);
 nativeText(out,BuffNames,fate_forge::Card,reinterpret_cast<const wchar_t*>(image+0x2c39a68));return reinterpret_cast<UP>(out);
}
U32 FateOpen(void* state) noexcept {
 const UP player=LocalPlayer(),data=LocalData();
 if(!active.load(std::memory_order_acquire)||!state||!player||!data)return 0;
 AcquireSRWLockExclusive(&sourceLock);source={};ReleaseSRWLockExclusive(&sourceLock);
 ForgetFateMenu();fateOpenedAt=GetTickCount64();
 const Token previous=openingSource;openingSource={0,0,player,data,1,true};
 originalOpen(state);
 openingSource=previous;
 const Token token{Read<UP>(reinterpret_cast<UP>(state)),Read<UP>(reinterpret_cast<UP>(state)+8),player,data,++sequence,true};
 if(!token.view){ForgetFateMenu();return 0;}
 AcquireSRWLockExclusive(&sourceLock);source=token;ReleaseSRWLockExclusive(&sourceLock);
 Log("FATE_OPEN|serial=%llu|view=%p|cookie=%p",token.serial,reinterpret_cast<void*>(token.view),reinterpret_cast<void*>(token.cookie));
 return static_cast<U32>(token.serial);
}
U32 NativeGrade(U32 weapon) noexcept { // 0..3, else 0xff
 __try {U8 grade=0xffu;return originalBaseGrade&&originalBaseGrade(&grade,&weapon)&&grade<=3u?grade:0xffu;}__except(EXCEPTION_EXECUTE_HANDLER){return 0xffu;}
}
void ArmFate(Selection& plan,void* oldItem,void* newItem) noexcept {
 plan.fate=true;plan.base=Weapon(plan.oldWeapon);plan.grade=NativeGrade(plan.oldWeapon);
 if(plan.grade<=3u&&plan.newWeapon!=plan.oldWeapon){ // the result item must be the weapon itself, whatever built it
  UpdateReforgePreview(reinterpret_cast<UP>(newItem),{plan.oldWeapon,plan.oldWeapon,0,static_cast<U8>(plan.grade),true});
  plan.newWeapon=Read<U32>(reinterpret_cast<UP>(newItem)+0x54,0xffffffffu);
 }
 plan.armed=plan.armed&&plan.grade<=3u&&plan.base&&plan.newWeapon==plan.oldWeapon;
 if(!plan.armed)Log("FATE_REJECT|serial=%llu|old=%u|new=%u|grade=%u|item=%p",plan.serial,plan.oldWeapon,plan.newWeapon,plan.grade,oldItem);
}
UP FateInstance(U32 handle) noexcept {
 __try {if(!nativeWrap||!handle||handle==0xffffffffu)return 0;NativeWrapper w{};nativeWrap(&w,&handle);return w.object;}__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
U32 FateSlots(UP data) noexcept {return (std::min)(Read<U32>(data+0x1d8+0x1c8+8),20000u);}
bool FateSlot(UP data,U32 handle,U32& slot) noexcept {
 static U32 last{};U32 found{};
 if(SelectedHandle(data,last,found)&&found==handle){slot=last;return true;}
 for(U32 i=0,n=FateSlots(data);i<n;++i)if(SelectedHandle(data,i,found)&&found==handle){slot=last=i;return true;}
 return false;
}
bool FateDescribe(U32 handle,fate_forge::View& v) noexcept {
 const UP object=FateInstance(handle);const U32 weapon=Read<U32>(object+0xc,0xffffffffu);
 if(!object||(weapon&0xf0000000u))return false;
 const U32 grade=NativeGrade(weapon);if(grade>3u)return false;
 v.handle=handle;v.weapon=weapon;v.grade=grade;v.red=(Read<U8>(object+0x36)&3u)?1u:0u;
 for(U32 i=0;i<3;++i)v.affix[i]=Read<U32>(object+0x20+4u*i,0xffffffffu);
 return true;
}
U32 FateInspect(fate_forge::View& v,bool find) noexcept {
 const UP data=LocalData();if(!active.load(std::memory_order_acquire)||!data)return fate_forge::Unavailable;
 U32 slot{};fate_forge::View now=v;
 if(FateSlot(data,v.handle,slot)&&FateDescribe(v.handle,now)&&now.weapon-now.weapon%100u==v.weapon-v.weapon%100u){now.slot=slot;v=now;return fate_forge::Ok;}
 if(!find)return fate_forge::NotFound;
 // Dropped and picked up again, or a rejoin: the same weapon comes back under another handle.
 for(U32 i=0,n=FateSlots(data);i<n;++i){U32 handle{};
  if(!SelectedHandle(data,i,handle)||((handle>>28)&7u))continue; // weapons only
  now=v;if(!FateDescribe(handle,now)||now.weapon!=v.weapon||memcmp(now.affix,v.affix,sizeof now.affix))continue;
  now.slot=i;v=now;Log("FATE_FOUND_AGAIN|handle=%u|slot=%u|weapon=%u",handle,i,now.weapon);return fate_forge::Ok;
 }
 return fate_forge::NotFound;
}
bool FateReinforceable(U32 weapon) noexcept {
 __try {return originalReinforceable&&originalReinforceable(weapon);}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
U32 FatePromote(fate_forge::View& v) noexcept {
 if(!active.load(std::memory_order_acquire)||selected||!nativeReplace)return fate_forge::Unavailable;
 fate_forge::View now=v;if(const U32 seen=FateInspect(now,false);seen!=fate_forge::Ok)return seen;
 if(now.grade>=3u&&!now.red){v=now;return fate_forge::AlreadyGold;}
 const U32 want=now.red?3u:now.grade+1u;
 Selection plan{};plan.fate=plan.promote=true;plan.player=LocalPlayer();plan.data=LocalData();plan.serial=v.serial;
 plan.handle=now.handle;plan.oldWeapon=now.weapon;plan.grade=now.grade;plan.newWeapon=now.weapon+(want-now.grade);
 if((want!=now.grade&&!FateReinforceable(plan.oldWeapon))||NativeGrade(plan.newWeapon)!=want)return fate_forge::NotReinforceable;
 plan.armed=plan.player&&plan.data;if(!plan.armed)return fate_forge::Unavailable;
 // The merchant's native instance replace: ChangeHook writes the affixes before its rebuild, and it does the inventory
 // refresh and the multiplayer update itself.
 {Scope scope(&plan);nativeReplace(reinterpret_cast<void*>(plan.data+0x1d8),now.slot,plan.newWeapon);}
 if(!plan.written){Log("FATE_REJECT|promote|handle=%u|old=%u|new=%u",plan.handle,plan.oldWeapon,plan.newWeapon);return fate_forge::Rejected;}
 return FateInspect(v,false)==fate_forge::Ok&&v.grade==want&&!v.red?fate_forge::Ok:fate_forge::Rejected;
}
U32 FateReroll(fate_forge::View& v,U32 slot) noexcept {
 if(!active.load(std::memory_order_acquire)||selected||!nativeReplace||slot>2u)return fate_forge::Unavailable;
 fate_forge::View now=v;if(const U32 seen=FateInspect(now,false);seen!=fate_forge::Ok)return seen;
 if(KeptAffix(now.affix[slot]))return fate_forge::Locked;
 Selection plan{};plan.fate=true;plan.single=slot+1u;plan.player=LocalPlayer();plan.data=LocalData();plan.serial=v.serial;
 plan.handle=now.handle;plan.oldWeapon=plan.newWeapon=now.weapon;plan.grade=now.grade;plan.base=Weapon(now.weapon);
 plan.armed=plan.player&&plan.data&&plan.base&&BCryptGenRandom(nullptr,reinterpret_cast<PUCHAR>(&plan.seed),sizeof plan.seed,BCRYPT_USE_SYSTEM_PREFERRED_RNG)>=0;
 if(!plan.armed)return fate_forge::Unavailable;
 {Scope scope(&plan);nativeReplace(reinterpret_cast<void*>(plan.data+0x1d8),now.slot,plan.newWeapon);} // the promotion's path, same weapon ID
 if(!plan.written||!plan.filled){Log("FATE_REJECT|reroll|handle=%u|weapon=%u|slot=%u|fill_ok=%u",plan.handle,plan.oldWeapon,slot,static_cast<U32>(plan.filled));return fate_forge::Rejected;}
 const U32 was=now.affix[slot];
 return FateInspect(v,false)==fate_forge::Ok&&v.affix[slot]!=was?fate_forge::Ok:fate_forge::Rejected;
}
U32 SwitchPoll(forge_switch_abi::View& v) noexcept {
 const Forge context=MenuContext();if(context==Forge::None)return 0;
 AcquireSRWLockShared(&sourceLock);const U64 serial=source.serial;ReleaseSRWLockShared(&sourceLock);
 if(!serial)return 0;v.serial=static_cast<U32>(serial);v.on=SwitchOn(serial)?1u:0u;v.fate=context==Forge::Fate?1u:0u;return 1;
}
U32 SwitchSet(U32 serial,bool on) noexcept {
 forge_switch_abi::View v{};if(!SwitchPoll(v)||v.serial!=serial)return 0;
 AcquireSRWLockShared(&sourceLock);const U64 full=source.serial;ReleaseSRWLockShared(&sourceLock);
 if(static_cast<U32>(full)!=serial)return 0;
 switchedOn.store(on?full:0,std::memory_order_release);Log("FORGE_SWITCH|serial=%llu|on=%u",full,static_cast<U32>(on));return 1;
}
U32 FateForged(fate_forge::View& v) noexcept {
 AcquireSRWLockShared(&fateLock);const FateRecord r=fateForged;ReleaseSRWLockShared(&fateLock);
 if(!r.serial||static_cast<U32>(r.serial)!=static_cast<U32>(v.serial))return fate_forge::NotFound;
 v.handle=r.handle;v.weapon=r.weapon;v.grade=r.grade;v.red=r.red;memcpy(v.affix,r.affix.data(),sizeof v.affix);return fate_forge::Ok;
}
