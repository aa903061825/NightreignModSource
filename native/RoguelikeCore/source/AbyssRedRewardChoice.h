#pragma once
#include "abyss_red_v11_contract.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include "abyss_golden_seed.h"

// Only the game-created record carrying this exclusive, reserved item can
// schedule a reward. Neither polling, visibility queries nor item use can.
U32 AbyssRedRewardChoiceMarkerGoods() noexcept;
bool AbyssRedRewardChoiceContext(U32& epoch, U32& map) noexcept;
bool AbyssQueueRedRewardChoice(U32 epoch, UP source, U32 markerGoods, U32 identity) noexcept;
namespace abyss_red_choice {
inline constexpr U32 MarkerGoods=abyss::kRedRewardMarkerGoods;
inline constexpr U32 GoodsBits=0x40000000u;
static_assert(MarkerGoods>0 && MarkerGoods<0x7fffffu);
// Sources received from the game's/NRSC's serialization are opaque handles.
// The recorded NPC source 1e1e011a1100000a has nibble 1: using that nibble as
// A player/enemy discriminator can reject genuine red kills.
constexpr bool ValidSource(UP source) noexcept {
    return source && U32(source)!=0xffffffffu;
}
struct Record {
    U32 count{},packed{},quantity{},header{},identity{},map{};
    UP source{},next{},previous{};
    std::uint16_t flags{};
    U32 index{};
};
constexpr bool Marker(const Record& r,U32 goods) noexcept {
    return goods==MarkerGoods && r.count==1u && r.quantity==1u &&
        r.packed==(GoodsBits|MarkerGoods) && ValidSource(r.source) &&
        r.identity && r.identity!=0xffffffffu;
}
// Every consumer checks identity even if the remaining marker is malformed.
// The original visual flags, group links, index and source are not rewritten.
inline bool IsMarkerIdentityRecord(UP record) noexcept {
    return record && AbyssRedRewardChoiceMarkerGoods()==MarkerGoods &&
        Read<U32>(record+0x28)==(GoodsBits|MarkerGoods);
}
inline bool IsMarkerPayload(UP payload) noexcept {
    return payload>=0x20u && IsMarkerIdentityRecord(payload-0x20u);
}
inline Record ReadRecord(UP record) noexcept {
    return {Read<U8>(record+0x20),Read<U32>(record+0x28),Read<std::uint16_t>(record+0x70),
        Read<U32>(record+0x78),Read<U32>(record+0x7c),Read<U32>(record+0x94),
        Read<UP>(record+0x80),Read<UP>(record+0x10),Read<UP>(record+0x18),
        Read<std::uint16_t>(record+0xca),Read<U8>(record+0xc9)};
}
enum class Admission:U32 {New,Duplicate,Full,Invalid};
template<std::size_t Capacity=4096> struct Dedup {
    struct Key {UP source{};U32 goods{},run{};};
    std::array<Key,Capacity> entries{};
    std::size_t count{};
    Admission Admit(U32 run,UP source,U32 goods) noexcept {
        if(!run||!ValidSource(source)||goods!=MarkerGoods)return Admission::Invalid;
        for(std::size_t i=0;i<count;++i)
            if(entries[i].run==run&&entries[i].source==source&&entries[i].goods==goods)return Admission::Duplicate;
        if(count==Capacity)return Admission::Full;
        entries[count++]={source,goods,run};return Admission::New;
    }
};
inline Dedup<> receipts;
inline SRWLOCK receiptLock=SRWLOCK_INIT;
inline std::atomic<unsigned> reports{};
inline constexpr U32 VisibilityRva=0x580802u,PickupRva=0x5754e3u;
inline constexpr std::array<U8,5> VisibilityBytes={0xe8,0x09,0x24,0xff,0xff};
inline constexpr std::array<U8,5> PickupBytes={0xe8,0x28,0xd7,0xff,0xff};
}

bool TryReceiveAbyssRedRewardChoice(UP manager,UP added) noexcept {
    using namespace abyss_red_choice;
    if(!IsMarkerIdentityRecord(added))return false;
    const auto record=ReadRecord(added);
    if(!manager||!Marker(record,AbyssRedRewardChoiceMarkerGoods())){
        if(reports.fetch_add(1)<128)Log("ABYSS_RED_MARKER_RECEIPT_REJECT|identity=%08x|source=%llx|count=%u|quantity=%u|packed=%08x|header=%08x|index=%u|flags=%04x|invalid_dedicated_item|never_draw_or_pickup",
            record.identity,static_cast<unsigned long long>(record.source),record.count,record.quantity,record.packed,record.header,record.index,record.flags);
        return true;
    }
    U32 epoch=0,map=0xffffffffu;
    if(!AbyssRedRewardChoiceContext(epoch,map))return true;
    AcquireSRWLockExclusive(&receiptLock);
    const auto admitted=receipts.Admit(epoch,record.source,MarkerGoods);
    ReleaseSRWLockExclusive(&receiptLock);
    const bool queued=admitted==Admission::New&&AbyssQueueRedRewardChoice(epoch,record.source,MarkerGoods,record.identity);
    if(admitted!=Admission::Duplicate||reports.fetch_add(1)<128)
        Log("ABYSS_RED_MARKER_RECEIPT|run=%u|source=%llx|identity=%08x|marker_goods=%u|local_map=%08x|admission=%u|queued=%u|native_serialized_source_untouched|hidden_transport|factory_on_update_only",
            epoch,static_cast<unsigned long long>(record.source),record.identity,MarkerGoods,map,U32(admitted),U32(queued));
    return true;
}
void __fastcall AbyssRedRewardRendererHook(void* record){
 if(abyss_red_choice::IsMarkerIdentityRecord(reinterpret_cast<UP>(record)))return;
 Fn<void(__fastcall*)(void*)>(0x572220)(record);
}
bool __fastcall AbyssRedRewardVisibilityHook(void* payload){
    if(abyss_red_choice::IsMarkerPayload(reinterpret_cast<UP>(payload)))return false;
    return Fn<bool(__fastcall*)(void*)>(0x572c10u)(payload);
}
template<class Guard,class FactoryProvider>
bool AbyssRedRewardChoiceGuards(Guard guard,FactoryProvider provider) noexcept {
 for(const auto& site:abyss_red_v11::predicate)if(!guard(site.rva,site.bytes.data(),site.bytes.size()))return false;
 for(const auto& site:abyss_red_v11::renderer)if(!guard(site.rva,site.bytes.data(),site.bytes.size()))return false;

    using namespace abyss_red_choice;
    return provider()&&guard(VisibilityRva,VisibilityBytes.data(),VisibilityBytes.size())&&
        guard(PickupRva,PickupBytes.data(),PickupBytes.size());
}
template<class Require> unsigned AbyssRedRewardChoiceFixtures(Require& require){
    using namespace abyss_red_choice;
    unsigned checks=0;auto check=[&](bool ok,const char* name){++checks;require(ok,name);};
    constexpr UP recordedSource=0x1e1e011a1100000aull;
    const Record actualShape{1,GoodsBits|MarkerGoods,1,18,0x48000005u,0xffffffffu,
        recordedSource,0x20000,0x30000,0x40c0,1};
    check(Marker(actualShape,MarkerGoods),"observed_v10_npc_source_and_native_visual_flags_are_not_rejected");
    // Native owner selectors and visibility bits belong to the game. Receiving
    // the marker cannot depend on a private rewrite of either owner selector.
    for(U32 owner=1;owner<=6;++owner)for(U32 recipient=1;recipient<=6;++recipient)
        for(U32 bits:{0u,0x40u,0x4000u,0x4040u}){
            auto r=actualShape;r.flags=static_cast<std::uint16_t>((owner<<7)|(recipient<<9)|bits);
            const Record before=r;
            check(Marker(r,MarkerGoods),"native_owner_selector_and_visual_bits_preserved");
            check(std::memcmp(&r,&before,sizeof r)==0,"receipt_classification_does_not_rewrite_native_record");
        }
    for(U32 index:{0u,1u,2u,255u}){
        auto r=actualShape;r.index=index;check(Marker(r,MarkerGoods),"native_record_index_not_a_transport_identity");
    }
    for(unsigned k=0;k<8;++k){
        auto bad=actualShape;
        if(k==0)bad.packed^=1;if(k==1)bad.count=0;if(k==2)bad.count=2;
        if(k==3)bad.quantity=0;if(k==4)bad.quantity=2;if(k==5)bad.source=0;
        if(k==6)bad.identity=0;if(k==7)bad.source=0xffffffffu;
        check(!Marker(bad,MarkerGoods),"wrong_item_or_malformed_receipt_cannot_enqueue");
    }
    check(!Marker(actualShape,MarkerGoods+1),"unreserved_goods_rejected");
    std::array<Dedup<16>,6> clients{};
    for(auto& client:clients){
        for(unsigned copy=0;copy<6;++copy)
            check(client.Admit(9,recordedSource,MarkerGoods)==(copy?Admission::Duplicate:Admission::New),"native_shared_event_yields_one_personal_request");
        check(client.Admit(9,recordedSource+1,MarkerGoods)==Admission::New,"distinct_serialized_enemy_source");
        check(client.Admit(10,recordedSource,MarkerGoods)==Admission::New,"run_epoch_is_part_of_receipt_key");
    }
    Dedup<1> full;
    check(full.Admit(1,recordedSource,MarkerGoods)==Admission::New,"first_marker");
    check(full.Admit(1,recordedSource+1,MarkerGoods)==Admission::Full,"full_ledger_does_not_evict");
    check(full.Admit(1,recordedSource,MarkerGoods)==Admission::Duplicate,"full_ledger_preserves_dedup");
    check(full.Admit(0,recordedSource,MarkerGoods)==Admission::Invalid,"unconfirmed_run_rejected");
    return checks;
}
