// 永夜 level emblem wherever the game draws the Deep Night depth emblem during a 永夜 run
// (HeroSelect rank icon, the map's boss badge, ...). The native grade getter remains 5; only
// the caller-owned image descriptor of depth 5 (image 40207) is re-pointed at 7800120+Lv.
// No shared texture, save, flag or PARAM writes.
#pragma once
#include "abyss_native_menu.h"
#include "abyss_coop_presentation.h"
#include "deep_night.h"
#include "deep_night_contract.h"
#include "native_rank_contract.h"
#include "MinHook.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <intrin.h>

namespace abyss_native_rank {
using Address=std::uintptr_t;
using Factory=void*(*)(void*,unsigned);
struct Descriptor {std::array<unsigned char,64> bytes{};};
inline unsigned ImageId(const Descriptor& d){unsigned id{};std::memcpy(&id,d.bytes.data()+60,4);return id;}
inline bool StoreId(void* output,unsigned id) noexcept {
    __try {std::memcpy(static_cast<unsigned char*>(output)+60,&id,4);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline constexpr unsigned kFirstEmblem=7800120,kLastLevel=11; // MENU_MenuIcon_7800120..7800131, SB_EternalNight_v11r13
inline constexpr unsigned kFirstCurseEmblem=7800150,kLastCurseLevel=73; // 深渊 0..29 SB_Shenyuan_r3, 30..73 SB_Shenyuan_r4
class Runtime {
public:
    Factory original{};
    Address image{};
    abyss_deepnight::LogFn log{};
    std::atomic<bool> enabled{};
    std::atomic<unsigned> shown{},rejected{};
    abyss_presentation::Runtime* presentation=&abyss_presentation::runtime;
    void* From(void* output,unsigned nativeLevel,Address caller,std::uint64_t now){
        void* result=original(output,nativeLevel);
        if(!enabled.load(std::memory_order_acquire))return result;
        const auto view=presentation->Read(now);
        if(!view.token)return result;
        if(caller<image||caller-image>=abyss_menu_contract::gameImageSize)return result;
        const unsigned callerRva=unsigned(caller-image);
        Descriptor descriptor{};
        // 785700 is a 64-byte, caller-owned value factory. Never patch a shared
        // native texture, the factory's input level, or a game-owned row.
        if(nativeLevel!=5||result!=output||!abyss_menu::ReadProcess(nullptr,
            reinterpret_cast<Address>(result),&descriptor,sizeof descriptor)||
            descriptor.bytes[56]!=3||ImageId(descriptor)!=40207){
            rejected.fetch_add(1,std::memory_order_relaxed);
            if(log&&Note(callerRva,false))log("ABYSS_NATIVE_RANK_SKIP|caller=%06X|level=%u|type=%u|image=%u",callerRva,nativeLevel,unsigned(descriptor.bytes[56]),ImageId(descriptor));
            return result;
        }
        const unsigned icon=view.curseLevel>=0?kFirstCurseEmblem+unsigned(std::clamp(view.curseLevel,0,int(kLastCurseLevel))):
            kFirstEmblem+unsigned(std::clamp(view.level,0,int(kLastLevel)));
        if(!StoreId(result,icon)){rejected.fetch_add(1,std::memory_order_relaxed);return result;}
        shown.fetch_add(1,std::memory_order_relaxed);
        if(log&&(Note(callerRva,true)||icon!=lastIcon_.exchange(icon)))
            log("ABYSS_NATIVE_RANK_DISPLAY|token=%u|Lv=%d|shenyuan=%d|native_depth=5|caller=%06X|image_id=%u",view.token,view.level,view.curseLevel,callerRva,icon);
        return result;
    }
    bool Install(Address base,const std::wstring& gamePath,bool assetsReady,abyss_deepnight::LogFn logger);
private:
    // First sighting of each caller (shown or skipped) is logged once.
    std::array<std::atomic<unsigned>,16> seen_{};
    std::atomic<unsigned> lastIcon_{0};
    bool Note(unsigned rva,bool shown){
        const unsigned key=rva|(shown?0x80000000u:0u);
        for(auto& slot:seen_){
            unsigned current=slot.load(std::memory_order_relaxed);
            if(current==key)return false;
            if(!current&&slot.compare_exchange_strong(current,key))return true;
            if(current==key)return false;
        }
        return false;
    }
};
inline Runtime runtime;
__declspec(noinline) inline void* Hook(void* output,unsigned level){
    return runtime.From(output,level,reinterpret_cast<Address>(_ReturnAddress()),GetTickCount64());
}
inline bool Runtime::Install(Address base,const std::wstring& gamePath,bool assetsReady,abyss_deepnight::LogFn logger){
    if(enabled.load())return image==base;
    log=logger;
    std::string hash;
    // Disk identity plus every runtime consumer signature are both necessary.
    if(!assetsReady||!abyss_deepnight::FileSha256(gamePath,hash)||hash!=abyss_deepnight_contract::gameSha256){
        if(log)log("ABYSS_NATIVE_RANK_REJECT|reason=assets_or_exact_game_identity|native_preserved=1");return false;
    }
    IMAGE_DOS_HEADER dos{};IMAGE_NT_HEADERS64 nt{};
    if(!abyss_menu::Read(abyss_menu::ReadProcess,nullptr,base,dos)||dos.e_magic!=IMAGE_DOS_SIGNATURE||dos.e_lfanew<0||dos.e_lfanew>4096||
       !abyss_menu::Read(abyss_menu::ReadProcess,nullptr,base+unsigned(dos.e_lfanew),nt)||nt.Signature!=IMAGE_NT_SIGNATURE||
       nt.FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64||nt.FileHeader.TimeDateStamp!=abyss_menu_contract::gameTimestamp||
       nt.OptionalHeader.SizeOfImage!=abyss_menu_contract::gameImageSize)return false;
    for(const auto& s:abyss_rank_contract::signatures){
        std::array<unsigned char,64> current{};
        if(s.size>current.size()||s.rva>abyss_menu_contract::gameImageSize-s.size||
           !abyss_menu::ReadProcess(nullptr,base+s.rva,current.data(),s.size)||
           std::memcmp(current.data(),s.bytes.data(),s.size))return false;
    }
    image=base;void* target=reinterpret_cast<void*>(base+abyss_rank_contract::factoryRva);
    if(MH_CreateHook(target,reinterpret_cast<void*>(Hook),reinterpret_cast<void**>(&original))!=MH_OK)return false;
    if(MH_EnableHook(target)!=MH_OK){MH_RemoveHook(target);return false;}
    enabled.store(true,std::memory_order_release);
    if(log)log("ABYSS_NATIVE_RANK_INSTALL|factory=00785700|consumers=all_during_eternal_night|emblems=%u-%u|native_depth=5|ordinary_native_unchanged=1",kFirstEmblem,kFirstEmblem+kLastLevel);
    return true;
}
}
