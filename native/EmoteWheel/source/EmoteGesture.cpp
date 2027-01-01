#include "EmoteApi.h"
#include "EmoteMods.h"
#include "NativeContract.generated.h"
#include <atomic>
#include <mutex>
#include <cstring>
namespace ew {
namespace {
using U64=std::uint64_t;
using UpdateFn=void(__fastcall*)(void*);
using MenuGestureFn=void(__fastcall*)(void*);
U64 gameBase=0;std::atomic<bool> compatible{false},installed{false};
UpdateFn previousUpdate=nullptr;
std::mutex requestLock;
struct Target {U64 world=0,actor=0,handle=0;};
struct Pending {Target target{};int gesture=-1;U64 at=0;};
Pending pending{};
std::atomic<U64> dispatched{0};
bool Pointer(U64 p) noexcept {return p>=0x10000&&p<0x0000800000000000ULL&&(p&7)==0;}
template<class T>bool Read(U64 at,T& value) noexcept {__try{if(!at)return false;std::memcpy(&value,reinterpret_cast<void*>(at),sizeof(value));return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
bool EqualBytes(U64 at,const unsigned char* data,std::size_t n) noexcept {__try{return std::memcmp(reinterpret_cast<void*>(at),data,n)==0;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
bool TargetNow(Target& t) noexcept {
    U64 overrideActor=0,vt=0;
    if(!compatible.load()||!Read(gameBase+0x3C0F0A8,t.world)||!Pointer(t.world)||!Read(t.world+0x174E8,t.actor)||!Pointer(t.actor)||!Read(t.world+0x174F0,overrideActor))return false;
    // A transformed enemy body has its own controller; never put player gestures on it.
    if(overrideActor&&overrideActor!=t.actor)return false;
    if(!Read(t.actor,vt)||vt!=gameBase+0x2C307F8||!Read(t.actor+8,t.handle)||!t.handle)return false;
    U64 again=0;return Read(gameBase+0x3C0F0A8,again)&&again==t.world;
}
bool Same(const Target& a,const Target& b) noexcept {return a.world==b.world&&a.actor==b.actor&&a.handle==b.handle;}
// The game's own gesture-menu command object only needs the GestureParam row
// at +0x10. The original command then resolves the local player, checks that
// it is driven by the pad manipulator and calls the original setter; the
// manipulator turns it into ARM_GESTURE on its next update, exactly as when the
// player picks a gesture from the menu.
struct alignas(16) MenuGestureCommand {void* vtable=nullptr;U64 reserved=0;int gesture=-1;int pad=0;U64 tail[3]{};}; // 48 bytes, no implicit padding
bool Dispatch(int gesture) noexcept {
    MenuGestureCommand command{};command.gesture=gesture;
    __try{reinterpret_cast<MenuGestureFn>(gameBase+ew_abi::MenuGestureCommandRva)(&command);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
void ProcessGesture() noexcept {
    Pending p{};{std::lock_guard<std::mutex> guard(requestLock);if(pending.gesture<0)return;p=pending;pending={};}
    const U64 now=GetTickCount64();
    if(now<p.at||now-p.at>1000){Trace("GESTURE_EXPIRED","id=%d|age_ms=%llu|native_dispatch=0",p.gesture,now>=p.at?now-p.at:0);return;}
    Target current{};
    if(!TargetNow(current)||!Same(current,p.target)){Trace("GESTURE_REJECTED","id=%d|reason=local_actor_or_world_changed|native_dispatch=0",p.gesture);return;}
    const bool ok=Dispatch(p.gesture);
    if(ok)dispatched.fetch_add(1);
    Trace(ok?"GESTURE_DISPATCHED":"GESTURE_FAILED","id=%d|actor=0x%llX|handle=0x%llX|path=menu_gesture_command|anim=a000_%06d",p.gesture,current.actor,current.handle,80000+p.gesture*10);
}
// Mods' effect triggers (EmoteMods.cpp): the same moment and the same body as a gesture would use.
void ProcessEffects() noexcept {Target t{};if(mods::WantsEffects()&&TargetNow(t))mods::Effects(t.actor,t.handle,GetTickCount64());}
void __fastcall Update(void* task){previousUpdate(task);ProcessGesture();ProcessEffects();}
U64 firstHookCheck=0;
}
bool InitializeGesture() noexcept {
    gameBase=reinterpret_cast<U64>(GetModuleHandleW(nullptr));IMAGE_DOS_HEADER dos{};IMAGE_NT_HEADERS64 nt{};
    const bool valid=Read(gameBase,dos)&&dos.e_magic==IMAGE_DOS_SIGNATURE&&dos.e_lfanew>0&&dos.e_lfanew<0x100000&&Read(gameBase+dos.e_lfanew,nt)&&nt.Signature==IMAGE_NT_SIGNATURE&&nt.FileHeader.Machine==IMAGE_FILE_MACHINE_AMD64&&nt.FileHeader.TimeDateStamp==ew_abi::Timestamp&&nt.OptionalHeader.SizeOfImage==ew_abi::ImageSize;
    if(!valid){Trace("GESTURE_DISABLED","reason=unsupported_game_identity");return false;}
    compatible=EqualBytes(gameBase+ew_abi::MenuGestureCommandRva,ew_abi::MenuGestureCommandBytes,sizeof(ew_abi::MenuGestureCommandBytes))&&
        EqualBytes(gameBase+ew_abi::GestureSetterRva,ew_abi::GestureSetterBytes,sizeof(ew_abi::GestureSetterBytes))&&
        EqualBytes(gameBase+ew_abi::GestureConsumeReadRva,ew_abi::GestureConsumeReadBytes,sizeof(ew_abi::GestureConsumeReadBytes))&&
        EqualBytes(gameBase+ew_abi::GestureConsumeArmRva,ew_abi::GestureConsumeArmBytes,sizeof(ew_abi::GestureConsumeArmBytes))&&
        EqualBytes(gameBase+ew_abi::MenuTaskRva,ew_abi::MenuTaskBytes,sizeof(ew_abi::MenuTaskBytes));
    Trace(compatible?"GESTURE_ABI_READY":"GESTURE_DISABLED","path=menu_gesture_command|menu=0x%X|setter=0x%X|consumer=0x%X",ew_abi::MenuGestureCommandRva,ew_abi::GestureSetterRva,ew_abi::GestureConsumeReadRva);return compatible;
}
void MaintainGestureHook() noexcept {
    if(!compatible||installed)return;
    static U64 next=0;const U64 now=GetTickCount64();if(now<next)return;next=now+500;
    if(!firstHookCheck)firstHookCheck=now;
    const U64 slot=gameBase+0x2C3ACE0;U64 current=0;if(!Read(slot,current))return;
    const auto core=GetModuleHandleW(L"NightreignRoguelikeCore.dll");
    const bool original=current==gameBase+ew_abi::MenuTaskRva;
    // Normally chain after RoguelikeCore's own hook of this update. Without the
    // Core (or if it never installs), take the original slot after 30 s.
    HMODULE owner=nullptr;
    const bool coreOwned=!original&&core&&GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(current),&owner)&&owner==core;
    if(!coreOwned&&!(original&&now-firstHookCheck>=30000))return;
    previousUpdate=reinterpret_cast<UpdateFn>(current);DWORD old=0;
    if(!VirtualProtect(reinterpret_cast<void*>(slot),sizeof(void*),PAGE_READWRITE,&old))return;
    void* previous=InterlockedCompareExchangePointer(reinterpret_cast<void*volatile*>(slot),reinterpret_cast<void*>(&Update),reinterpret_cast<void*>(current));DWORD ignored=0;VirtualProtect(reinterpret_cast<void*>(slot),sizeof(void*),old,&ignored);
    if(previous==reinterpret_cast<void*>(current)){installed=true;Trace("GESTURE_CALLBACK_READY","previous_owner=%s|original_update_preserved=1|slot=0x2C3ACE0",coreOwned?"RoguelikeCore":"original");}
}
bool GestureReady() noexcept {return installed.load();}
U64 GesturesDispatched() noexcept {return dispatched.load();}
bool QueueGesture(int gesture) noexcept {
    Target target{};if(!GestureReady()||!TargetNow(target)){Trace("GESTURE_REJECTED","id=%d|reason=not_ready_or_not_local_player_body|native_dispatch=0",gesture);return false;}
    std::lock_guard<std::mutex> guard(requestLock);if(pending.gesture>=0)return false;
    pending={target,gesture,GetTickCount64()};Trace("GESTURE_QUEUED","id=%d|actor=0x%llX|handle=0x%llX",gesture,target.actor,target.handle);return true;
}
}
