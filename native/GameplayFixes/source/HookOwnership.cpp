#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "HookOwnership.h"

namespace gameplay_hooks {
namespace {
struct Hook {LPVOID target{};unsigned owner{};bool queued{},desired{};};
SRWLOCK mutex=SRWLOCK_INIT;
Hook hooks[128]{};
bool started{},owners[ModuleCount]{};
unsigned starts{};
struct Lock {Lock() noexcept{AcquireSRWLockExclusive(&mutex);}~Lock(){ReleaseSRWLockExclusive(&mutex);}Lock(const Lock&)=delete;Lock& operator=(const Lock&)=delete;};
bool Valid(unsigned owner) noexcept{return owner<ModuleCount;}
Hook* Find(LPVOID target) noexcept{for(auto& h:hooks)if(h.target==target)return &h;return nullptr;}
MH_STATUS Ready(unsigned owner) noexcept{return Valid(owner)&&started&&owners[owner]?MH_OK:MH_ERROR_NOT_INITIALIZED;}
MH_STATUS Change(Hook& hook,bool enabled) noexcept {
    const auto result=enabled ? ::MH_EnableHook(hook.target) : ::MH_DisableHook(hook.target);
    if(result==MH_OK)hook.queued=false;
    return result;
}
}
MH_STATUS Initialize(unsigned owner) noexcept {
    Lock lock;if(!Valid(owner))return MH_ERROR_NOT_INITIALIZED;
    if(!started){++starts;const auto result=::MH_Initialize();
        if(result!=MH_OK&&result!=MH_ERROR_ALREADY_INITIALIZED)return result;started=true;}
    owners[owner]=true;return MH_OK;
}
MH_STATUS Create(unsigned owner,LPVOID target,LPVOID detour,LPVOID* original) noexcept {
    Lock lock;if(Ready(owner)!=MH_OK)return MH_ERROR_NOT_INITIALIZED;
    if(!target)return MH_ERROR_NOT_EXECUTABLE;
    if(Find(target))return MH_ERROR_ALREADY_CREATED;
    Hook* free=nullptr;for(auto& h:hooks)if(!h.target){free=&h;break;}
    if(!free)return MH_ERROR_MEMORY_ALLOC;
    const auto result=::MH_CreateHook(target,detour,original);
    if(result==MH_OK)*free={target,owner,false,false};return result;
}
MH_STATUS CreateApi(unsigned owner,LPCWSTR module,LPCSTR name,LPVOID detour,LPVOID* original,LPVOID* target) noexcept {
    HMODULE loaded=GetModuleHandleW(module);if(!loaded)return MH_ERROR_MODULE_NOT_FOUND;
    auto address=reinterpret_cast<LPVOID>(GetProcAddress(loaded,name));if(!address)return MH_ERROR_FUNCTION_NOT_FOUND;
    if(target)*target=address;return Create(owner,address,detour,original);
}
MH_STATUS Remove(unsigned owner,LPVOID target) noexcept {
    Lock lock;if(Ready(owner)!=MH_OK)return MH_ERROR_NOT_INITIALIZED;
    MH_STATUS status=MH_OK;bool found=false;
    for(auto& h:hooks)if(h.target&&h.owner==owner&&(target==MH_ALL_HOOKS||h.target==target)){
        found=true;const auto result=::MH_RemoveHook(h.target);
        if(result==MH_OK)h={};else if(status==MH_OK)status=result;
    }
    return !found&&target!=MH_ALL_HOOKS?MH_ERROR_NOT_CREATED:status;
}
MH_STATUS Enable(unsigned owner,LPVOID target,bool enabled) noexcept {
    Lock lock;if(Ready(owner)!=MH_OK)return MH_ERROR_NOT_INITIALIZED;
    MH_STATUS status=MH_OK;bool found=false;
    for(auto& h:hooks)if(h.target&&h.owner==owner&&(target==MH_ALL_HOOKS||h.target==target)){
        found=true;const auto result=Change(h,enabled);
        // MH_ALL_HOOKS treats already-correct hooks as successful, like MinHook.
        const bool noop=target==MH_ALL_HOOKS&&((enabled&&result==MH_ERROR_ENABLED)||(!enabled&&result==MH_ERROR_DISABLED));
        if(result!=MH_OK&&!noop&&status==MH_OK)status=result;
    }
    return !found&&target!=MH_ALL_HOOKS?MH_ERROR_NOT_CREATED:status;
}
MH_STATUS Queue(unsigned owner,LPVOID target,bool enabled) noexcept {
    Lock lock;if(Ready(owner)!=MH_OK)return MH_ERROR_NOT_INITIALIZED;bool found=false;
    for(auto& h:hooks)if(h.target&&h.owner==owner&&(target==MH_ALL_HOOKS||h.target==target)){h.queued=true;h.desired=enabled;found=true;}
    return !found&&target!=MH_ALL_HOOKS?MH_ERROR_NOT_CREATED:MH_OK;
}
MH_STATUS ApplyQueued(unsigned owner) noexcept {
    Lock lock;if(Ready(owner)!=MH_OK)return MH_ERROR_NOT_INITIALIZED;
    MH_STATUS status=MH_OK;
    for(auto& h:hooks)if(h.target&&h.owner==owner&&h.queued){
        const auto result=Change(h,h.desired);
        const bool noop=(h.desired&&result==MH_ERROR_ENABLED)||(!h.desired&&result==MH_ERROR_DISABLED);
        if(result==MH_OK||noop)h.queued=false;else if(status==MH_OK)status=result;
    }
    return status;
}
MH_STATUS Uninitialize(unsigned owner) noexcept {
    Lock lock;if(Ready(owner)!=MH_OK)return MH_ERROR_NOT_INITIALIZED;
    MH_STATUS status=MH_OK;
    for(auto& h:hooks)if(h.target&&h.owner==owner){
        const auto result=::MH_RemoveHook(h.target);
        if(result==MH_OK)h={};else if(status==MH_OK)status=result;
    }
    if(status==MH_OK)owners[owner]=false;
    // Deliberately NEVER call ::MH_Uninitialize. The merged DLL is pinned;
    // another module may still use the common allocator, trampolines or hooks.
    return status;
}
std::size_t Count(unsigned owner) noexcept{Lock lock;std::size_t count=0;for(const auto& h:hooks)if(h.target&&h.owner==owner)++count;return count;}
unsigned InitializeCalls() noexcept{Lock lock;return starts;}
}
