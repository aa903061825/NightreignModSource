// Native starting-carry extension: one original call, then native item
// construction and native equipment assignment. Never a delayed quantity grant.
#pragma once
#include "abyss_opening_policy.h"
#include "abyss_player_level.h"
#include "native_opening_contract.h"
#include "deep_night.h"
#include "MinHook.h"
#include "abyss_coop.h"
#include "abyss_durable_opening.h"
#include <Windows.h>
#include <atomic>
#include <mutex>
#include <intrin.h>
namespace abyss_opening {
using Address=std::uintptr_t;
using LogFn=abyss_deepnight::LogFn;
struct NativeInventory {
    Address image=0,inventory=0;
    Address Identity()const{return inventory;}
    template<class F> F Function(Address rva)const {return reinterpret_cast<F>(image+rva);}
    std::uint32_t Packed(int index) const {
        std::uint32_t value=0xffffffffu;
        Function<std::uint32_t*(*)(void*,std::uint32_t*,int)>(abyss_opening_contract::packed)(reinterpret_cast<void*>(inventory),&value,index);
        return value;
    }
    int Quantity(int index)const {return Function<int(*)(void*,int)>(abyss_opening_contract::quantity)(reinterpret_cast<void*>(inventory),index);}
    int Find(std::uint32_t packed)const {
        const int count=Function<int(*)(void*)>(abyss_opening_contract::entryCount)(reinterpret_cast<void*>(inventory+0x1c8));
        if(count<0||count>16384)return -2;
        for(int i=0;i<count;++i)if(Packed(i)==packed&&Quantity(i)>0)return i;
        return -1;
    }
    bool RemoveOwnedSeed()const {
        for(unsigned n=0;n<32;++n){
            const int index=Find(abyss_opening_abi::SeedPacked);
            if(index==-1)return true;if(index<0)return false;
            Function<void(*)(void*,int,unsigned char,unsigned char)>(abyss_opening_contract::remove)(reinterpret_cast<void*>(inventory),index,1,0);
            if(Packed(index)==abyss_opening_abi::SeedPacked&&Quantity(index)>0)return false;
        }
        return false;
    }
    int Add(std::uint32_t packed,int amount,bool fourth,bool fifth,bool sixth)const {
        return Function<int(*)(void*,const std::uint32_t*,int,unsigned char,unsigned char,unsigned char)>(abyss_opening_contract::add)(
            reinterpret_cast<void*>(inventory),&packed,amount,static_cast<unsigned char>(fourth),static_cast<unsigned char>(fifth),static_cast<unsigned char>(sixth));
    }
    int SlotIndex(int slot)const {return Function<int(*)(void*,int)>(abyss_opening_contract::slotIndex)(reinterpret_cast<void*>(inventory),slot);}
    int AccessoryCapacity()const {return Function<int(*)(void*)>(abyss_opening_contract::accessoryCapacity)(reinterpret_cast<void*>(inventory));}
    int EmptyUsableSlot()const {return Function<int(*)(void*)>(abyss_opening_contract::emptyUsable)(reinterpret_cast<void*>(inventory));}
    void EquipUsable(int slot,int index)const {Function<void(*)(void*,int,int)>(abyss_opening_contract::equipUsable)(reinterpret_cast<void*>(inventory),slot,index);}
    void EquipAccessory(int slot,int index)const {Function<void(*)(void*,int,int,unsigned char,unsigned char)>(abyss_opening_contract::equipAccessory)(reinterpret_cast<void*>(inventory),slot,index,0,1);}
};
// No C++ objects requiring unwinding live inside this SEH boundary. A failed
// native call is never automatically repeated, even after partial construction.
inline bool TryPopulate(NativeInventory& inventory,int tier,abyss_opening_abi::Receipt& result,bool firstPass,bool talisman=true,bool seed=true) noexcept {
    __try {result=Populate(inventory,tier,firstPass,talisman,seed);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline bool TryInspect(NativeInventory& inventory,abyss_opening_abi::Receipt& result) noexcept {
    __try {result=InspectReceipt(inventory,result);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
class Runtime {
    std::mutex mutex_;
    Ticket ticket_{};
    ProcessGrantProof grantProof_{};
    LocalGrantProof localProof_{};
    abyss_opening_abi::Receipt receipt_{};
    unsigned rejected_=0,foreignCarry_=0;
    std::uint64_t lastAuditSerial_=0;unsigned lastAuditFlags_=~0u,lastAuditPass_=0;
    // What this process delivered for one departure ticket; a later native
    // inventory rebuild of that same ticket gets exactly these items back.
    struct RestoreProof {
        std::uint32_t token{};std::uint64_t serial{};bool talisman{},seed{};
        bool Matches(std::uint32_t t,std::uint64_t s)const{return token&&token==t&&serial==s&&(talisman||seed);}
    };
    RestoreProof restoreProof_{};
    bool RestoreRebuilt(NativeInventory& inventory,int tier,abyss_opening_abi::Receipt& result,const RestoreProof& proof){
        using namespace abyss_opening_abi;
        if(!TryPopulate(inventory,tier,result,false,proof.talisman,proof.seed)||!TryInspect(inventory,result))return false;
        return (result.flags&CleanupVerified)&&(!proof.talisman||(result.flags&TalismanDelivered))&&(!proof.seed||(result.flags&SeedDelivered));
    }
public:
    using Carry=void(*)(void*);
    Address image=0;
    Carry original=nullptr;
    void(*beforeTake)()=nullptr;
    // NightCurse 出击 picks: runs before the original carry so its relic-style SpEffects are in the live list
    // when 0x673AF0 (2102) and the following 0x673F40 (2105/2128) read it. caller = this call's return address.
    void(*beforeCarry)(void* actor,Address caller)=nullptr;
    bool(*authorizeLocalOriginal)(std::uint32_t,int)=nullptr;
    enum class GrantRoute { Deferred, LocalAuthorizedOriginal, Durable };
    void(*onNativeTake)(std::uint32_t,std::uint64_t,bool)=nullptr; // notification only
    void(*onNativeCarry)(std::uint32_t,std::uint64_t)=nullptr;
    LogFn log=nullptr;
    std::atomic<bool> enabled{false};
#include "abyss_native_opening_grant.inc"
    unsigned recoverSkip_=~0u;
    void RecoverSkipped(unsigned reason,const abyss_coop::State& s){
        if(reason==recoverSkip_)return;recoverSkip_=reason;if(!reason||!log)return;
        static const char* names[]={"","not_playing","no_native_b_or_follow","not_fresh","uncertain_or_suspended","terminal","not_in_roster"};
        log("ABYSS_OPENING_RECOVERY_SKIP|reason=%s|steam=%llu|token=%u|stage=%u|native_live=%u|followed=%u|fresh=%u|retained=%u|roster=%u",
            reason<std::size(names)?names[reason]:"?",s.party.self,s.packet.token,unsigned(s.packet.stage),unsigned(s.nativeLive),unsigned(s.followed),unsigned(s.fresh),unsigned(s.retained),s.packet.rosterCount);
    }
    void Recover(Address data,Address player){
        if(!enabled.load())return;const auto s=abyss_coop::runtime.Read();
        // A member without RevenantFix's native B (Seamless seats 4-6) holds the run on the owner's
        // heartbeat (followed). Requiring nativeLive here meant a deferred opening carry was never
        // recovered for them: no golden seed for the whole run.
        const unsigned skip=s.packet.stage!=abyss_coop::Stage::Playing?1u:!(s.nativeLive||s.followed)?2u:(!s.fresh&&!s.retained)?3u:
            (s.uncertain||s.suspended)?4u:s.terminal?5u:!s.packet.Member(s.party.self)?6u:0u;
        RecoverSkipped(skip,s);if(skip)return;
        const auto local=abyss_player_level::Inspect(image);Address actorData{};
        if(!local.valid||local.data!=data||!abyss_menu::Read(abyss_menu::ReadProcess,nullptr,player+0x5a0,actorData)||actorData!=data)return;
        std::uint64_t serial{};int tier=abyss_curse::Tier(s.packet.layers,s.packet.curse);
        {std::lock_guard<std::mutex> guard(mutex_);
         if(ticket_.inFlight||ticket_.retired)return;
         if(ticket_.ReceiptCurrent(receipt_.serial)&&receipt_.data==data)return;
         if(!ticket_.BindSession(s.packet.token,tier))return;
         ticket_.used=ticket_.sealed=ticket_.inFlight=true;serial=ticket_.serial;++ticket_.passes;}
        NativeInventory inventory{image,data+0x1d8};abyss_opening_abi::Receipt result{};
        const bool complete=GrantDurable(inventory,tier,result,false,true,0,false,GrantRoute::Durable,s.packet.token);
        result.serial=serial;result.data=data;result.player=player;result.tier=unsigned(tier);
        {std::lock_guard<std::mutex> guard(mutex_);if(ticket_.serial==serial){ticket_.Complete(complete);receipt_=result;}}
        if(log)log("ABYSS_OPENING_RECOVERY|steam=%llu|slot=%d|run=%llu|token=%u|complete=%u|flags=%u|native_update_thread=%lu|native_carry_reentry_not_required=1",s.party.self,local.slot,s.packet.run,s.packet.token,unsigned(complete),result.flags,GetCurrentThreadId());
    }
    bool BindSession(std::uint32_t token,int tier){
        bool changed=false,okay=false;std::uint64_t serial=0;
        {std::lock_guard<std::mutex> guard(mutex_);const auto before=ticket_.serial;
         okay=ticket_.BindSession(token,tier);serial=ticket_.serial;changed=before!=serial;
         if(!ticket_.ReceiptCurrent(receipt_.serial))receipt_={};}
        if(changed&&log)log("ABYSS_NATIVE_OPENING_SESSION|pid=%lu|token=%u|serial=%llu|tier=%d|verified_session=1|native_carry_only=1|zero_loading_bank_cannot_downgrade=1",
            GetCurrentProcessId(),token,static_cast<unsigned long long>(serial),tier);
        return okay;
    }
    void RevokeSession(){
        std::lock_guard<std::mutex> guard(mutex_);ticket_.Reset(false);receipt_={};localProof_={};restoreProof_={};
    }
    void Observe(bool readable,bool mode,int tier,bool known,bool hub,bool intent,bool finished=false){
        std::uint64_t before=0,after=0;bool armed=false;
        {std::lock_guard<std::mutex> guard(mutex_);before=ticket_.serial;
         ticket_.Observe(readable,mode,tier,known,hub,intent,finished);after=ticket_.serial;
         armed=ticket_.known&&!ticket_.waitForOff;
         if(!ticket_.ReceiptCurrent(receipt_.serial))receipt_={};}
        if(before!=after&&log)log("ABYSS_NATIVE_OPENING_ARM|serial=%llu|mode=%u|tier=%d|known=%u|hub=%u|intent=%u|armed=%u|source=coherent_N|no_inventory_call",
            static_cast<unsigned long long>(after),unsigned(mode),tier,unsigned(known),unsigned(hub),unsigned(intent),unsigned(armed));
    }
    bool ReadReceipt(Address data,Address player,abyss_opening_abi::Receipt& out){
        abyss_opening_abi::Receipt snapshot{};unsigned pass=0;
        {std::lock_guard<std::mutex> guard(mutex_);
         if(!enabled.load()||!ticket_.sealed||ticket_.inFlight||!ticket_.ReceiptCurrent(receipt_.serial)||receipt_.data!=data)return false;
         snapshot=receipt_;pass=ticket_.passes;}
        // The final local actor can be replaced while retaining its inventory.
        // Rebind only after proving the exact current local PGD on both chains.
        Address actorData=0;const auto local=abyss_player_level::Inspect(image);
        if(!local.valid||local.data!=data||!abyss_menu::Read(abyss_menu::ReadProcess,nullptr,player+0x5a0,actorData)||actorData!=data)return false;
        NativeInventory inventory{image,data+0x1d8};
        if(!TryInspect(inventory,snapshot))return false;
        snapshot.player=player;
        bool report=false;
        {std::lock_guard<std::mutex> guard(mutex_);
         if(ticket_.inFlight||!ticket_.sealed||!ticket_.ReceiptCurrent(snapshot.serial)||ticket_.passes!=pass||receipt_.data!=data)return false;
         report=lastAuditSerial_!=snapshot.serial||lastAuditFlags_!=snapshot.flags||lastAuditPass_!=pass;
         lastAuditSerial_=snapshot.serial;lastAuditFlags_=snapshot.flags;lastAuditPass_=pass;out=snapshot;}
        if(report&&log)log("ABYSS_NATIVE_OPENING_LIVE|serial=%llu|passes=%u|data=%p|actor=%p|seed_index=%d|seed_count=%d|usable_slot=%d|talisman_index=%d|talisman_count=%d|accessory_slot=%d|flags=%u|after_loading=1|read_only=1",
            static_cast<unsigned long long>(snapshot.serial),pass,reinterpret_cast<void*>(data),reinterpret_cast<void*>(player),snapshot.seedIndex,snapshot.seedCount,snapshot.seedSlot,snapshot.talismanIndex,snapshot.talismanCount,snapshot.talismanSlot,snapshot.flags);
        return true;
    }
    void From(void* actor,Address caller){
        if(beforeCarry)beforeCarry(actor,caller);
        // The unmodified engine retains all original relics and carry behavior.
        original(actor);
        if(!enabled.load(std::memory_order_acquire))return;
        const Address player=reinterpret_cast<Address>(actor);
        Address data=0;
        if(caller!=image+abyss_opening_contract::carryCallerReturn){
            // Diagnostic only: this player's own carry reached from another call site gets no opening items.
            if(log&&foreignCarry_<16&&abyss_menu::Read(abyss_menu::ReadProcess,nullptr,player+0x5a0,data)){
                const auto local=abyss_player_level::Inspect(image);
                if(local.valid&&local.data==data){++foreignCarry_;
                    log("ABYSS_NATIVE_OPENING_SKIP|reason=local_carry_from_other_caller|caller_rva=%llx|pinned_rva=%llx|local_slot=%d|original_carry_preserved",
                        static_cast<unsigned long long>(caller-image),static_cast<unsigned long long>(abyss_opening_contract::carryCallerReturn),local.slot);}
            }
            return;
        }
        if(!abyss_menu::Read(abyss_menu::ReadProcess,nullptr,player+0x5a0,data))return;
        const auto local=abyss_player_level::Inspect(image);
        if(!CurrentLocalActor(local.valid,local.data,data)){
            if(log&&rejected_++<12)log("ABYSS_NATIVE_OPENING_SKIP|reason=not_current_local_owner|actor=%p|data=%p|local=%p|valid=%u|original_carry_preserved",
                actor,reinterpret_cast<void*>(data),reinterpret_cast<void*>(local.data),unsigned(local.valid));
            return;
        }
        if(beforeTake)beforeTake();
        std::uint64_t serial=0,expectedSerial=0;std::uint32_t presentationToken=0;int tier=0,expectedTier=0;unsigned pass=0;bool firstPass=false;
        {std::lock_guard<std::mutex> guard(mutex_);expectedSerial=ticket_.serial;expectedTier=ticket_.tier;presentationToken=ticket_.authorityToken;}
        if(presentationToken&&expectedSerial&&onNativeCarry)onNativeCarry(presentationToken,expectedSerial);
        auto route=GrantReady(presentationToken,expectedTier);
        // Map loading runs the native carry again and rebuilds the inventory while
        // room/flag state is unreadable. The same departure was already granted in
        // this process: restore exactly what was delivered instead of losing it.
        bool rebuild=false;
        if(route==GrantRoute::Deferred){
            std::lock_guard<std::mutex> guard(mutex_);
            rebuild=restoreProof_.Matches(presentationToken,expectedSerial);
        }
        if(route==GrantRoute::Deferred&&!rebuild){
            if(log&&rejected_++<32)log("ABYSS_NATIVE_OPENING_DEFER|token=%u|tier=%d|serial=%llu|reason=grant_authority_not_ready|ticket_not_consumed=1|inventory_mutation=0",presentationToken,expectedTier,static_cast<unsigned long long>(expectedSerial));
            return;
        }
        NativeInventory inventory{image,data+0x1d8};abyss_opening_abi::Receipt result{},before{};
        const bool readableBefore=TryInspect(inventory,before);
        if(!readableBefore){
            if(log)log("ABYSS_NATIVE_OPENING_DEFER|token=%u|serial=%llu|reason=inventory_preflight_unreadable|ticket_not_consumed=1|inventory_mutation=0",presentationToken,static_cast<unsigned long long>(expectedSerial));
            return;
        }
        {std::lock_guard<std::mutex> guard(mutex_);firstPass=!ticket_.used;
         if(ticket_.serial!=expectedSerial||ticket_.authorityToken!=presentationToken||ticket_.tier!=expectedTier||!ticket_.TakeAuthorized(true,serial,tier)){
            if(log&&rejected_++<32)log("ABYSS_NATIVE_OPENING_SKIP|actor=%p|data=%p|known=%u|used=%u|sealed=%u|failed=%u|retired=%u|passes=%u|local_slot=%d|original_carry_preserved",
                actor,reinterpret_cast<void*>(data),unsigned(ticket_.known),unsigned(ticket_.used),unsigned(ticket_.sealed),unsigned(ticket_.failed),unsigned(ticket_.retired),ticket_.passes,local.slot);return;}
         pass=ticket_.passes;}
        RestoreProof proof{};
        if(rebuild){std::lock_guard<std::mutex> guard(mutex_);proof=restoreProof_;}
        const bool completed=rebuild?RestoreRebuilt(inventory,tier,result,proof):
            GrantDurable(inventory,tier,result,firstPass,false,serial,true,route,presentationToken);
        if(completed&&!rebuild){std::lock_guard<std::mutex> guard(mutex_);
            restoreProof_={presentationToken,serial,(result.flags&abyss_opening_abi::TalismanDelivered)!=0,(result.flags&abyss_opening_abi::SeedDelivered)!=0};}
        if(rebuild&&log)log("ABYSS_NATIVE_OPENING_REBUILD_RESTORE|token=%u|serial=%llu|talisman=%u|seed=%u|complete=%u|seed_count=%d|talisman_count=%d|room_state_not_required=1",
            presentationToken,static_cast<unsigned long long>(serial),unsigned(proof.talisman),unsigned(proof.seed),unsigned(completed),result.seedCount,result.talismanCount);
        result.serial=serial;result.data=data;result.player=player;result.tier=unsigned(tier);
        if(!completed)result.flags=abyss_opening_abi::NativeConsumed|(tier?abyss_opening_abi::AbyssMode:0u);
        {std::lock_guard<std::mutex> guard(mutex_);if(ticket_.serial==serial){
            ticket_.Complete(completed);
            if(ticket_.ReceiptCurrent(serial))receipt_=result;}}
        if(completed&&onNativeTake&&presentationToken)onNativeTake(presentationToken,serial,firstPass);
        if(log)log("ABYSS_NATIVE_OPENING_PASS|serial=%llu|pass=%u|first=%u|actor=%p|data=%p|seed_before=%d|talisman_before=%d|seed_after=%d|talisman_after=%d|original_called_once=1|native_initialization_only=1|quantity_add=0",
            static_cast<unsigned long long>(serial),pass,unsigned(firstPass),actor,reinterpret_cast<void*>(data),readableBefore?before.seedCount:-1,readableBefore?before.talismanCount:-1,result.seedCount,result.talismanCount);
        if(log){
            log("ABYSS_NATIVE_OPENING_CONSUMED|serial=%llu|tier=%d|actor=%p|data=%p|local_slot=%d|flags=%u|completed=%u|native_carry=673AF0|original_called_once=1|quantity_add=0|ground_drop=0|thread=%lu",
                static_cast<unsigned long long>(serial),tier,actor,reinterpret_cast<void*>(data),local.slot,result.flags,unsigned(completed),GetCurrentThreadId());
            log("ABYSS_NATIVE_OPENING_TALISMAN|serial=%llu|packed=%08x|index=%d|quantity=%d|equipment_slot=%d|delivered=%u|native_constructor=1F05F0|native_slot_setter=1F3430|existing_slots_preserved",
                static_cast<unsigned long long>(serial),abyss_opening_abi::TalismanPacked,result.talismanIndex,result.talismanCount,result.talismanSlot,unsigned((result.flags&abyss_opening_abi::TalismanDelivered)!=0));
            log("ABYSS_NATIVE_OPENING_SEED|serial=%llu|packed=%08x|index=%d|quantity=%d|usable_slot=%d|delivered=%u|native_constructor=1F05F0|native_slot_setter=1F3960|manual_use_only=1",
                static_cast<unsigned long long>(serial),abyss_opening_abi::SeedPacked,result.seedIndex,result.seedCount,result.seedSlot,unsigned((result.flags&abyss_opening_abi::SeedDelivered)!=0));
        }
    }
    bool Install(Address base,LogFn logger);
};
inline Runtime runtime;
inline void CarryDetour(void* actor){runtime.From(actor,reinterpret_cast<Address>(_ReturnAddress()));}
inline bool Runtime::Install(Address base,LogFn logger){
    log=logger;
    wchar_t path[32768]{};std::string hash;
    const DWORD length=GetModuleFileNameW(nullptr,path,32768);
    if(!base||!length||length>=32768||!abyss_deepnight::FileSha256(path,hash)||hash!=abyss_opening_contract::gameSha256){
        if(log)log("ABYSS_NATIVE_OPENING_INSTALL_REJECT|exact_game_sha256_mismatch|original_carry_unchanged");return false;}
    if(!abyss_player_level::GuardGame(base)){
        if(log)log("ABYSS_NATIVE_OPENING_INSTALL_REJECT|local_data_ABI_mismatch|original_carry_unchanged");return false;}
    for(const auto& signature:abyss_opening_contract::signatures){
        std::array<unsigned char,16> current{};
        if(!abyss_menu::ReadProcess(nullptr,base+signature.rva,current.data(),current.size())||current!=signature.bytes){
            if(log)log("ABYSS_NATIVE_OPENING_INSTALL_REJECT|rva=%llx|memory_bytes_changed|no_hook_chaining_assumption",static_cast<unsigned long long>(signature.rva));return false;}
    }
    image=base;auto target=reinterpret_cast<void*>(base+abyss_opening_contract::carry);
    auto status=MH_CreateHook(target,reinterpret_cast<void*>(&CarryDetour),reinterpret_cast<void**>(&original));
    if(status==MH_OK)status=MH_EnableHook(target);
    if(status!=MH_OK){if(log)log("ABYSS_NATIVE_OPENING_INSTALL_REJECT|MinHook=%s",MH_StatusToString(status));return false;}
    enabled.store(true,std::memory_order_release);
    if(log)log("ABYSS_NATIVE_OPENING_INSTALLED|game_sha256=%s|hook=673AF0|Core_5E79F0_untouched|original_relic_carry_preserved|native_opening_not_poll_grant",hash.c_str());
    return true;
}
} // namespace abyss_opening
extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_AbyssOpeningReceiptV1(
    std::uintptr_t data,std::uintptr_t player,abyss_opening_abi::Receipt* output){
    if(!output||output->size!=sizeof(*output)||output->version!=abyss_opening_abi::Version)return 0;
    abyss_opening_abi::Receipt receipt{};
    if(!abyss_opening::runtime.ReadReceipt(data,player,receipt))return 0;
    *output=receipt;return 1;
}
extern "C" __declspec(dllexport) void __cdecl EldenNR_AbyssOpeningRecoveryV1(std::uintptr_t data,std::uintptr_t player){
    abyss_opening::runtime.Recover(data,player);
}
