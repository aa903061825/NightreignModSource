#pragma once
#include "ResolveHitObserverAbi.generated.h"
#include "ResolveHitObserverPolicy.h"
#include "IroneyePoisonBurst.h"
#include "IroneyeTripleDamage.h"

// Included by RewardModule.cpp after the unchanged, reproduced core source.
// No MinHook, external DLL, meter queue, network message or HP write is used.
namespace resolve_observer {
namespace policy=resolve_observer_policy;
namespace contract=resolve_observer_abi;
using Address=std::uintptr_t;
using Apply=void(__fastcall*)(Address,Address,Address);
inline std::atomic<bool> active{false},legacyNotice{false};
inline Address base{};
inline Apply originalOwned{},originalDirect{};
inline void* retainedRelay{};

inline bool Pointer(Address p) noexcept {return p>=0x10000&&p<0x0000800000000000ULL;}
template<class T> inline bool SafeRead(Address address,T& value) noexcept {
    if(!Pointer(address)||address>0x00007fffffffffffULL-sizeof(T))return false;
    __try {value=*reinterpret_cast<const T*>(address);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline bool SameBytes(Address address,const void* expected,std::size_t length) noexcept {
    if(!Pointer(address)||!expected||length>512)return false;
    __try {return std::memcmp(reinterpret_cast<const void*>(address),expected,length)==0;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline bool Actor(Address actor,Address& handle,bool playerOnly=false) noexcept {
    Address vt{};
    return Pointer(actor)&&SafeRead(actor,vt)&&
        (vt==base+0x2C307F8||(!playerOnly&&vt==base+0x2C18120))&&
        SafeRead(actor+8,handle)&&handle!=0;
}
inline policy::Owner ReadOwner() noexcept {
    policy::Owner owner{};Address world{},candidate{};
    if(!SafeRead(base+0x3C0F0A8,world)||!Pointer(world)||
       !SafeRead(world+0x174E8,owner.player)||!Actor(owner.player,owner.playerHandle,true))return {};
    (void)SafeRead(world+0x174F0,candidate);
    if(Pointer(candidate)&&Actor(candidate,owner.bodyHandle))owner.body=candidate;
    else {owner.body=owner.player;owner.bodyHandle=owner.playerHandle;}
    owner.valid=true;return owner;
}
inline policy::Victim ReadVictim(Address module) noexcept {
    policy::Victim victim{};Address vt{},registry{},owner{};
    if(!Pointer(module)||!SafeRead(module+8,victim.actor)||!Pointer(victim.actor)||
       !SafeRead(victim.actor,vt)||vt!=base+0x2C18120||
       !SafeRead(victim.actor+8,victim.handle)||!victim.handle)return victim;
    victim.enemy=true;
    if(!SafeRead(victim.actor+0x1B8,registry)||!Pointer(registry)||
       !SafeRead(registry,victim.data)||!Pointer(victim.data)||
       !SafeRead(victim.data,vt)||vt!=base+0x2C10B88||
       !SafeRead(victim.data+8,owner)||owner!=victim.actor)return victim;
    victim.valid=SafeRead(victim.data+0x140,victim.hp)&&
        SafeRead(victim.data+0x144,victim.maximum)&&victim.maximum>0&&
        victim.maximum<100000000&&victim.hp<=victim.maximum;
    return victim;
}
#ifdef NATIVE_SELFTEST
inline bool captureTestNotifications{};
inline unsigned testNotifications{};
inline Address testNotificationPlayer{};
inline unsigned testNotificationFlags{};
#endif
inline void Notify(Address player,unsigned attack,unsigned domain,unsigned flags,std::uint64_t at) noexcept {
#ifdef NATIVE_SELFTEST
    if(captureTestNotifications){++testNotifications;testNotificationPlayer=player;testNotificationFlags=flags;return;}
#endif
    resolve_hit::Observe(player,attack,domain,flags,at);
}
inline void Complete(policy::Evidence& evidence,Address module,std::uint64_t at,const ironeye_poison::Context& poison,const recluse_tree::HitResidueSnap& recluseSnap) noexcept {
    evidence.after=ReadVictim(module);evidence.ownerAfter=ReadOwner();
    evidence.hitReadable=Pointer(evidence.hitData)&&
        SafeRead(evidence.hitData+0x40,evidence.attack)&&SafeRead(evidence.hitData+0x44,evidence.domain);
    recluse_tree::OnDamageAfter(recluseSnap,evidence.attacker,evidence.before.hp,evidence.after.hp,evidence.hitReadable?evidence.attack:0u,at);
    ironeye_poison::Complete(poison,evidence,at);
    const auto decision=policy::Decide(evidence);
    if(decision.eligible)Notify(decision.player,evidence.attack,evidence.domain,decision.flags,at);
    if(decision.eligible)quest::Observe(evidence.attack,evidence.domain,evidence.before.hp,evidence.after.hp);   // 任务: kills and bow hits
    if(decision.eligible){std::uint8_t tf=0;if(Pointer(evidence.hitData)&&SafeRead(evidence.hitData+0x121,tf)&&tf==2u)quest::jiahao::OnCritHit(decision.player,evidence.attack,at);}
    if(decision.eligible)recluse_latent::ObserveHit(decision.player,evidence.after.actor,evidence.after.handle,evidence.attack,evidence.domain,at);
}
inline void Invoke(Apply original,Address module,Address attacker,Address hitData) {
    // Trivial stack objects permit SEH finally without swallowing native faults.
    policy::Evidence evidence{};const auto at=GetTickCount64();
    const bool armed=active.load(std::memory_order_acquire);
    if(armed){evidence.before=ReadVictim(module);evidence.ownerBefore=ReadOwner();
        evidence.attacker=attacker;evidence.hitData=hitData;}
    const auto poison=armed?ironeye_poison::Capture(attacker,hitData):ironeye_poison::Context{};
    recluse_tree::HitResidueSnap recluseSnap{};
    if(armed)recluse_tree::OnDamageBefore(recluseSnap,module,attacker);
    ironeye_triple::Frame frame{};ironeye_triple::Enter(frame,module,attacker,hitData);
    __try {original(module,attacker,hitData);evidence.returnedNormally=true;}
    __finally {
        if(armed)recluse_tree::OnDamageLeave(recluseSnap);
        if(armed&&evidence.returnedNormally&&!AbnormalTermination())Complete(evidence,module,at,poison,recluseSnap);
        ironeye_triple::Exit(frame);
    }
}
inline void __fastcall Owned(Address module,Address attacker,Address hitData){Invoke(originalOwned,module,attacker,hitData);}
inline void __fastcall Direct(Address module,Address attacker,Address hitData){Invoke(originalDirect,module,attacker,hitData);}
inline void Legacy(Address player,unsigned attack,unsigned domain,unsigned flags,std::uint64_t at) noexcept {
    if(policy::ForwardLegacy(active.load(std::memory_order_acquire))){Notify(player,attack,domain,flags,at);return;}
    if(!legacyNotice.exchange(true,std::memory_order_relaxed))
        Log("RESOLVE_HIT_LEGACY_IGNORED|observer_active=1|no_duplicate_notifications");
}
inline bool ImageGuard() noexcept {
    __try {
        const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if(!Pointer(base)||dos->e_magic!=IMAGE_DOS_SIGNATURE||dos->e_lfanew<0||dos->e_lfanew>0x100000)return false;
        const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(base+static_cast<Address>(dos->e_lfanew));
        return nt->Signature==IMAGE_NT_SIGNATURE&&nt->FileHeader.Machine==IMAGE_FILE_MACHINE_AMD64&&
            nt->OptionalHeader.Magic==IMAGE_NT_OPTIONAL_HDR64_MAGIC&&
            nt->FileHeader.TimeDateStamp==contract::Timestamp&&nt->OptionalHeader.SizeOfImage==contract::ImageSize;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline bool SlotGuard(const contract::Slot& slot) noexcept {
    Address value{},col{};
    return slot.rva==slot.vtable+static_cast<Address>(slot.index)*8&&
        SafeRead(base+slot.rva,value)&&value==base+slot.target&&
        SafeRead(base+slot.vtable-8,col)&&col==base+slot.col&&
        SameBytes(col,slot.colBytes.data(),slot.colBytes.size())&&
        SameBytes(base+slot.type+16,slot.name,std::strlen(slot.name)+1);
}
struct WriteResult {bool changed{},protectionRestored{};};
inline WriteResult ComparePointer(Address location,Address expected,Address replacement) noexcept {
    WriteResult result{};if((location&7u)||!Pointer(location))return result;
    DWORD protection{};
    if(!VirtualProtect(reinterpret_cast<void*>(location),sizeof(Address),PAGE_READWRITE,&protection))return result;
    const auto observed=InterlockedCompareExchangePointer(reinterpret_cast<void*volatile*>(location),
        reinterpret_cast<void*>(replacement),reinterpret_cast<void*>(expected));
    result.changed=reinterpret_cast<Address>(observed)==expected;
    DWORD ignored{};result.protectionRestored=VirtualProtect(reinterpret_cast<void*>(location),sizeof(Address),protection,&ignored)!=FALSE;
    return result;
}
inline WriteResult CompareTail(Address location,const std::array<unsigned char,8>& expected,
                               const std::array<unsigned char,8>& replacement) noexcept {
    WriteResult result{};if((location&7u)||!Pointer(location))return result;
    LONG64 before{},after{};std::memcpy(&before,expected.data(),sizeof before);std::memcpy(&after,replacement.data(),sizeof after);
    DWORD protection{};
    if(!VirtualProtect(reinterpret_cast<void*>(location),8,PAGE_EXECUTE_READWRITE,&protection))return result;
    result.changed=InterlockedCompareExchange64(reinterpret_cast<volatile LONG64*>(location),after,before)==before;
    if(result.changed)(void)FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(location),8);
    DWORD ignored{};result.protectionRestored=VirtualProtect(reinterpret_cast<void*>(location),8,protection,&ignored)!=FALSE;
    return result;
}
inline bool Reject(const char* reason) noexcept {
    Log("RESOLVE_HIT_OBSERVER_REJECTED|reason=%s|legacy_export_retained=1",reason);return false;
}
inline bool Install() noexcept {
    base=reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    if(!ImageGuard())return Reject("unsupported_game_image");
    // Function entries may already be MinHook targets owned by the unchanged meter.
    // Interior ABI contexts and RTTI-backed dispatch slots are the guards instead.
    if(!SameBytes(base+0x437909,contract::HitIdentityBytes.data(),contract::HitIdentityBytes.size())||
       !SameBytes(base+0x43792a,contract::LookupBytes.data(),contract::LookupBytes.size()))return Reject("hit_data_abi");
    for(const auto& slot:contract::Slots)if(!SlotGuard(slot))return Reject("vtable_owner_or_original_pointer");
    if(!SameBytes(base+contract::TailRva,contract::TailBytes.data(),contract::TailBytes.size()))return Reject("tail_owner_or_original_bytes");
    originalOwned=reinterpret_cast<Apply>(base+contract::OwnedRva);
    originalDirect=reinterpret_cast<Apply>(base+contract::DirectRva);
    auto* relay=static_cast<unsigned char*>(NearMemory(base,contract::ImageSize));
    if(!relay)return Reject("near_relay_allocation");
    const auto relayAddress=reinterpret_cast<Address>(relay);
    const auto distance=static_cast<std::int64_t>(relayAddress)-static_cast<std::int64_t>(base+contract::TailRva+5);
    if(distance<INT32_MIN||distance>INT32_MAX){VirtualFree(relay,0,MEM_RELEASE);return Reject("relay_out_of_branch_range");}
    const unsigned char jump[]={0xFF,0x25,0,0,0,0};std::memcpy(relay,jump,sizeof jump);
    const Address target=reinterpret_cast<Address>(&Owned);std::memcpy(relay+6,&target,sizeof target);
    DWORD prior{};if(!VirtualProtect(relay,0x10000,PAGE_EXECUTE_READ,&prior)){VirtualFree(relay,0,MEM_RELEASE);return Reject("relay_execute_protection");}
    if(!FlushInstructionCache(GetCurrentProcess(),relay,14)){VirtualFree(relay,0,MEM_RELEASE);return Reject("relay_instruction_flush");}
    // Keep a published relay for the pinned module lifetime, even after rollback.
    // A concurrently entered wrapper must never return through freed code.
    retainedRelay=relay;
    auto newTail=contract::TailBytes;newTail[0]=0xE9;
    const auto relative=static_cast<std::int32_t>(distance);std::memcpy(newTail.data()+1,&relative,sizeof relative);
    std::array<bool,5> changed{};bool tailChanged=false;const char* failure=nullptr;
    const auto tail=CompareTail(base+contract::TailRva,contract::TailBytes,newTail);
    tailChanged=tail.changed;
    if(!tail.changed||!tail.protectionRestored)failure="tail_compare_exchange_or_protection";
    if(!failure)for(std::size_t i=0;i<contract::Slots.size();++i){
        const auto& slot=contract::Slots[i];
        const Address hook=slot.target==contract::OwnedRva?reinterpret_cast<Address>(&Owned):reinterpret_cast<Address>(&Direct);
        const auto result=ComparePointer(base+slot.rva,base+slot.target,hook);changed[i]=result.changed;
        if(!result.changed||!result.protectionRestored){failure="slot_compare_exchange_or_protection";break;}
    }
    if(failure){
        bool rollback=true;
        for(std::size_t i=contract::Slots.size();i-->0;)if(changed[i]){
            const auto& slot=contract::Slots[i];const Address hook=slot.target==contract::OwnedRva?reinterpret_cast<Address>(&Owned):reinterpret_cast<Address>(&Direct);
            const auto result=ComparePointer(base+slot.rva,hook,base+slot.target);rollback=rollback&&result.changed&&result.protectionRestored;
        }
        if(tailChanged){const auto result=CompareTail(base+contract::TailRva,newTail,contract::TailBytes);rollback=rollback&&result.changed&&result.protectionRestored;}
        Log("RESOLVE_HIT_OBSERVER_ROLLBACK|complete=%d|inactive_wrappers_only=1",rollback?1:0);
        return Reject(failure);
    }
    active.store(true,std::memory_order_release);
    Log("RESOLVE_HIT_OBSERVER_ACTIVE|vtable_slots=5|tail_sites=1|provider_independent=1");return true;
}
}
