// Native list entrance; only the reserved row is consumed by Abyss.
#pragma once
#include "abyss_native_menu.h"
#include "native_entry_contract.h"
#include "MinHook.h"
#include <atomic>
#include <iterator>
#include <intrin.h>

namespace abyss_entry {
using abyss_menu::Address;
struct alignas(8) Row { unsigned char bytes[40]{}; };
static_assert(sizeof(Row)==abyss_menu_contract::rowStride);
inline int Id(const Row& r){int id=-1;std::memcpy(&id,r.bytes+16,4);return id;}
inline void SetId(Row& r,int id){std::memcpy(r.bytes+16,&id,4);}
// 永夜 (3000) and 深渊 (3001) are both custom rows; the game sees them as the 深夜 row.
inline bool Custom(int id){return id==abyss_entry_contract::menuId||id==abyss_menu::kCurseMenuId;}
struct Bindings {
    using Append=void(*)(void*,const Row*);
    using Getter=Row*(*)(void*,int);
    using Metadata=Address(*)(void*,int,int,unsigned char);
    using Confirm=void(*)(void*);
    using Construct=Row*(*)(Row*,int,unsigned char,unsigned char);
    using Destroy=void(*)(Row*);
    Append append=nullptr;Getter getter=nullptr;Metadata metadata=nullptr;
    Confirm confirm=nullptr;Construct construct=nullptr;Destroy destroy=nullptr;
};

inline bool ClearDeepNightMark(Address dialog){
    Address settings=0;
    if(!abyss_menu::ReadProcess(nullptr,dialog+0xFC0,&settings,sizeof settings)||!settings)return false;
    const unsigned char zero=0;SIZE_T written=0;
    return WriteProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(settings+0x1C5),&zero,1,&written)&&written==1;
}
class Runtime {
public:
    Address image=0;
    Bindings original{};
    std::atomic<bool> enabled{false};
    std::atomic<unsigned> added{0},opened{0},filtered{0},missingParam{0},curseAdded{0};
    std::atomic<bool> uiOwnsInput{false};
    std::atomic<Address> statusCaller{0}; // set by abyss_status once its ChaosMatch frames are pinned
    // The ChaosMatch branch also marks the hovered target as Deep Night ([[dialog+0xFC0]+0x1C5]=1),
    // which the confirm path reads. abyss_status records the dialog when that branch ran for our
    // row; the next getter call of the same function (afterStatusCaller) clears the mark.
    std::atomic<bool> statusShadowed{false};
    std::atomic<Address> afterStatusCaller{0},statusMarkOwner{0};
    std::atomic<unsigned> marksCleared{0},markClearFailed{0};
    void(*ordinaryPicked)(Address dialog,int id)=nullptr;
    // Just after the settings screen hands the list back, a confirm on our row is not a new press:
    // the list is not even readable to the player yet, and it would reopen the screen.
    std::atomic<ULONGLONG> settleUntil{0};
    void(*confirmSeen)(Address dialog,bool dropped)=nullptr;
    bool Enabled()const{return enabled.load(std::memory_order_acquire);}
    bool Pending()const{
        const auto at=requestAt_.load(std::memory_order_acquire);
        return request_.load(std::memory_order_acquire)&&at&&GetTickCount64()-at<2000;
    }

    // The boundary is the existing append call immediately before model binding.
    // Construction, copying, capacity growth and destruction stay game-owned.
    void AppendFrom(void* model,const Row* row,Address caller){
        original.append(model,row);
        if(!Enabled()||caller!=image+abyss_entry_contract::appendCallerRva)return;
        Row incoming{};
        if(!abyss_menu::ReadProcess(nullptr,reinterpret_cast<Address>(row),&incoming,sizeof incoming)||Id(incoming)!=100)return;
        std::array<Address,5> m{};
        if(!Model(model,m))return;
        bool have[2]{};
        for(Address p=m[2];p<m[3];p+=sizeof(Row)){
            int id=-1;if(!abyss_menu::Read(abyss_menu::ReadProcess,nullptr,p+16,id))return;
            if(id==abyss_entry_contract::menuId)have[0]=true;
            if(id==abyss_menu::kCurseMenuId)have[1]=true;
        }
        // 深渊 follows 永夜 and only exists when its own PARAM row does (older regulations lack it).
        const int wanted[2]={abyss_entry_contract::menuId,abyss_menu::kCurseMenuId};
        for(int i=0;i<2;++i){
            if(have[i])continue;
            Row extra{};original.construct(&extra,wanted[i],0,0);
            Address param=0;std::memcpy(&param,extra.bytes+24,sizeof param);
            const bool real=Id(extra)==wanted[i]&&param;
            if(real){
                original.append(model,&extra);added.fetch_add(1,std::memory_order_relaxed);
                if(i==1)curseAdded.fetch_add(1,std::memory_order_relaxed);
            }else if(i==0)missingParam.fetch_add(1,std::memory_order_relaxed);
            original.destroy(&extra);
            if(i==0&&!real)break;
        }
    }

    Row* GetFrom(void* model,int index,Address caller){
        Row* row=original.getter(model,index);
        if(!Enabled())return row;
        const Address status=statusCaller.load(std::memory_order_acquire),after=afterStatusCaller.load(std::memory_order_acquire);
        if(after&&caller==after){
            if(const Address owner=statusMarkOwner.exchange(0,std::memory_order_acq_rel))
                (ClearDeepNightMark(owner)?marksCleared:markClearFailed).fetch_add(1,std::memory_order_relaxed);
            return row;
        }
        const bool atStatus=status&&caller==status;
        if(caller!=image+abyss_entry_contract::getterCallerRva&&!atStatus)return row;
        Row copy{};
        const bool ours=abyss_menu::ReadProcess(nullptr,reinterpret_cast<Address>(row),&copy,sizeof copy)&&Custom(Id(copy));
        if(atStatus)statusShadowed.store(ours,std::memory_order_release);
        if(!ours)return row;
        // 9E8B10 reads only the ID, and skips ID100; 9EF20A reads only the ID to pick
        // the ChaosMatch status layout. Do not mutate the live row.
        thread_local Row shadow{};shadow=copy;SetId(shadow,100);
        filtered.fetch_add(1,std::memory_order_relaxed);return &shadow;
    }

    Address MetadataFrom(void* manager,int id,int value,unsigned char status,Address caller){
        // Cursor-change bookkeeping indexes the game's fixed target registry.
        // The entrance has no target record; leave all real IDs untouched.
        if(Enabled()&&caller==image+abyss_entry_contract::metadataCallerRva&&Custom(id))return 0;
        return original.metadata(manager,id,value,status);
    }

    void ConfirmFrom(void* dialog){
        // Suppress ALL native selection confirmations while the own modal has
        // the input lease, not only when the underlying hover still says3000.
        if(Enabled()&&uiOwnsInput.load(std::memory_order_acquire))return;
        auto s=abyss_menu::Inspect(image,reinterpret_cast<Address>(dialog),abyss_menu::ReadProcess,nullptr,abyss_entry_contract::menuId);
        // Picking any other row is the player's new choice; 永夜 steps aside before the game sees it.
        if(Enabled()&&s.readable&&s.selectedId>=0&&s.selectedId!=abyss_entry_contract::menuId&&ordinaryPicked)
            ordinaryPicked(reinterpret_cast<Address>(dialog),s.selectedId);
        if(!Enabled()||!s.readable||s.selectedId!=abyss_entry_contract::menuId){original.confirm(dialog);return;}
        // A custom entrance must never reach native expedition selection, even
        // when a stale list or missing Deep Night target prevents opening it.
        const bool settling=GetTickCount64()<settleUntil.load(std::memory_order_acquire);
        if(confirmSeen)confirmSeen(reinterpret_cast<Address>(dialog),settling);
        if(!s.confirmed()||uiOwnsInput.load(std::memory_order_acquire)||Pending()||settling)return;
        requestCurse_.store(s.curseSelected,std::memory_order_release);
        requestAt_.store(GetTickCount64(),std::memory_order_release);
        request_.store(reinterpret_cast<Address>(dialog),std::memory_order_release);
    }

    // A party member's press on our row reaches the native ready callback instead of ConfirmFrom
    // (abyss_departure::HookConfirm); it asks for the same screen, in the room's teammate mode.
    bool RequestMember(Address dialog){
        if(!Enabled()||!dialog||uiOwnsInput.load(std::memory_order_acquire)||Pending())return false;
        auto s=abyss_menu::Inspect(image,dialog,abyss_menu::ReadProcess,nullptr,abyss_entry_contract::menuId);
        if(!s.confirmed()||s.selectedId!=abyss_entry_contract::menuId)return false;
        const bool settling=GetTickCount64()<settleUntil.load(std::memory_order_acquire);
        if(confirmSeen)confirmSeen(dialog,settling);
        if(settling)return false;
        requestCurse_.store(s.curseSelected,std::memory_order_release);
        requestAt_.store(GetTickCount64(),std::memory_order_release);
        request_.store(dialog,std::memory_order_release);
        return true;
    }
    Address Requested()const{return request_.load(std::memory_order_acquire);}

    bool Consume(void* dialog){
        const Address wanted=request_.exchange(0,std::memory_order_acq_rel);
        if(!wanted||wanted!=reinterpret_cast<Address>(dialog)||GetTickCount64()-requestAt_.load(std::memory_order_acquire)>=2000)return false;
        auto s=abyss_menu::Inspect(image,wanted,abyss_menu::ReadProcess,nullptr,abyss_entry_contract::menuId);
        if(!Enabled()||!s.confirmed()||s.selectedId!=abyss_entry_contract::menuId)return false;
        // The row pressed decides the screen; a hover that moved since then does not.
        consumedCurse_.store(requestCurse_.load(std::memory_order_acquire),std::memory_order_release);
        opened.fetch_add(1,std::memory_order_relaxed);return true;
    }
    // Whether the last consumed press was on the 深渊 row.
    bool ConsumedCurse()const{return consumedCurse_.load(std::memory_order_acquire);}

    bool Install(Address base);
private:
    std::atomic<Address> request_{0};
    std::atomic<bool> requestCurse_{false},consumedCurse_{false};
    std::atomic<ULONGLONG> requestAt_{0};
    bool Model(void* model,std::array<Address,5>& m){
        return abyss_menu::ReadProcess(nullptr,reinterpret_cast<Address>(model),m.data(),sizeof m)&&
            m[0]==image+abyss_menu_contract::modelVtableRva&&m[2]&&m[3]>=m[2]&&m[4]>=m[3]&&
            (m[3]-m[2])%sizeof(Row)==0&&(m[3]-m[2])/sizeof(Row)<=64&&m[4]-m[2]<=1024*1024;
    }
};
inline Runtime runtime;
__declspec(noinline) inline void HookAppend(void* model,const Row* row){runtime.AppendFrom(model,row,reinterpret_cast<Address>(_ReturnAddress()));}
__declspec(noinline) inline Row* HookGetter(void* model,int index){return runtime.GetFrom(model,index,reinterpret_cast<Address>(_ReturnAddress()));}
__declspec(noinline) inline Address HookMetadata(void* manager,int id,int value,unsigned char status){return runtime.MetadataFrom(manager,id,value,status,reinterpret_cast<Address>(_ReturnAddress()));}
__declspec(noinline) inline void HookConfirm(void* dialog){runtime.ConfirmFrom(dialog);}

inline bool Runtime::Install(Address base){
    if(Enabled())return image==base;
    if(!abyss_menu::GuardGame(base))return false;
    for(const auto& sig:abyss_entry_contract::signatures){
        std::array<unsigned char,64> current{};
        if(sig.size>current.size()||!abyss_menu::ReadProcess(nullptr,base+sig.rva,current.data(),sig.size)||
           std::memcmp(current.data(),sig.bytes.data(),sig.size))return false;
    }
    image=base;
    original.construct=reinterpret_cast<Bindings::Construct>(base+abyss_entry_contract::constructRva);
    original.destroy=reinterpret_cast<Bindings::Destroy>(base+abyss_entry_contract::destroyRva);
    struct Hook {std::uint32_t rva;void* detour;void** original;};
    const Hook hooks[]={
        {abyss_entry_contract::appendRva,reinterpret_cast<void*>(HookAppend),reinterpret_cast<void**>(&original.append)},
        {abyss_entry_contract::getterRva,reinterpret_cast<void*>(HookGetter),reinterpret_cast<void**>(&original.getter)},
        {abyss_entry_contract::metadataRva,reinterpret_cast<void*>(HookMetadata),reinterpret_cast<void**>(&original.metadata)},
        {abyss_entry_contract::confirmRva,reinterpret_cast<void*>(HookConfirm),reinterpret_cast<void**>(&original.confirm)}};
    unsigned made=0;
    for(const auto& h:hooks){
        if(MH_CreateHook(reinterpret_cast<void*>(base+h.rva),h.detour,h.original)!=MH_OK)break;
        ++made;
    }
    bool ok=made==std::size(hooks);
    if(ok)for(const auto& h:hooks)if(MH_QueueEnableHook(reinterpret_cast<void*>(base+h.rva))!=MH_OK)ok=false;
    if(ok)ok=MH_ApplyQueued()==MH_OK;
    if(!ok){
        for(unsigned i=0;i<made;++i)MH_QueueDisableHook(reinterpret_cast<void*>(base+hooks[i].rva));
        MH_ApplyQueued();
        for(unsigned i=0;i<made;++i)MH_RemoveHook(reinterpret_cast<void*>(base+hooks[i].rva));
        return false;
    }
    enabled.store(true,std::memory_order_release);return true;
}
} // namespace abyss_entry
