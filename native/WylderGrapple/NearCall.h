#pragma once
#include <Windows.h>
#include <cstdint>
#include <cstring>
extern "C" {
#include "../common/minhook/src/buffer.h"
}
// A narrow original CALL, changed with one aligned CAS. The common callee
// remains byte-identical for the shared test Core's independent ABI guard.
struct GrappleNearCall {
    void* site{};void* relay{};
    LONG64 before{},after{};
    bool installed{};
    bool Install(void* at,const unsigned char* expected,void* target) noexcept {
        if(site||!at||!expected||!target||(reinterpret_cast<std::uintptr_t>(at)&7)||expected[0]!=0xe8)return false;
        LONG64 original{};std::memcpy(&original,expected,8);
        __try{if(std::memcmp(at,expected,8))return false;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
        void* thunk=AllocateBuffer(at);if(!thunk)return false;
        const auto difference=reinterpret_cast<std::intptr_t>(thunk)-reinterpret_cast<std::intptr_t>(at)-5;
        if(difference<INT32_MIN||difference>INT32_MAX){FreeBuffer(thunk);return false;}
        const unsigned char jump[]={0xff,0x25,0,0,0,0};std::memcpy(thunk,jump,6);std::memcpy(static_cast<unsigned char*>(thunk)+6,&target,8);
        FlushInstructionCache(GetCurrentProcess(),thunk,14);
        unsigned char replacement[8]{};std::memcpy(replacement,expected,8);
        const auto relative=static_cast<std::int32_t>(difference);std::memcpy(replacement+1,&relative,4);
        LONG64 changed{};std::memcpy(&changed,replacement,8);DWORD protection{},unused{};
        if(!VirtualProtect(at,8,PAGE_EXECUTE_READWRITE,&protection)){FreeBuffer(thunk);return false;}
        const bool owned=InterlockedCompareExchange64(static_cast<volatile LONG64*>(at),changed,original)==original;
        VirtualProtect(at,8,protection,&unused);FlushInstructionCache(GetCurrentProcess(),at,8);
        if(!owned){FreeBuffer(thunk);return false;}
        site=at;relay=thunk;before=original;after=changed;installed=true;return true;
    }
    bool Restore() noexcept {
        if(!installed||!site)return false;
        DWORD protection{},unused{};if(!VirtualProtect(site,8,PAGE_EXECUTE_READWRITE,&protection))return false;
        const bool owned=InterlockedCompareExchange64(static_cast<volatile LONG64*>(site),before,after)==after;
        VirtualProtect(site,8,protection,&unused);FlushInstructionCache(GetCurrentProcess(),site,8);
        if(owned){installed=false;FreeBuffer(relay);site=relay=nullptr;}
        return owned;
    }
};
