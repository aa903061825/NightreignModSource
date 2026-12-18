// Exact production GrantDurable method, frozen in snapshot/GrantDurable.inc.
// Only native inventory and transport are replaced with offline fixtures.
#include "abyss_coop_v6.h"
#include "abyss_opening_policy.h"
#include "abyss_durable_opening.h"
#include <iostream>
#include <vector>
#include <tuple>
#include <stdexcept>
using namespace abyss_opening_abi;
static void Require(bool okay,const char* message){if(!okay)throw std::runtime_error(message);}
struct FakeInventory {
    struct Item {std::uint32_t packed;int count;};
    std::vector<Item> items;
    std::array<int,50> slots;
    std::vector<std::tuple<std::uint32_t,int,bool,bool,bool>> constructors;
    int accessoryCapacity=4,usableCapacity=6;
    bool failSeed=false,failAccessory=false,failCleanup=false,failSlot=false;
    int seedRemovals=0;
    FakeInventory(){slots.fill(-1);}
    std::uintptr_t Identity()const{return reinterpret_cast<std::uintptr_t>(this);}
    int Find(std::uint32_t p)const {for(std::size_t n=0;n<items.size();++n)if(items[n].packed==p&&items[n].count>0)return int(n);return -1;}
    bool RemoveOwnedSeed(){
        if(failCleanup)return false;
        for(std::size_t n=0;n<items.size();++n)if(items[n].packed==SeedPacked&&items[n].count>0){
            items[n].count=0;++seedRemovals;for(auto& slot:slots)if(slot==int(n))slot=-1;
        }
        return true;
    }
    int Add(std::uint32_t p,int n,bool a,bool b,bool c){
        constructors.emplace_back(p,n,a,b,c);
        if((p==SeedPacked&&failSeed)||(p==TalismanPacked&&failAccessory))return -1;
        items.push_back({p,n});return int(items.size()-1);
    }
    std::uint32_t Packed(int n)const {return n>=0&&n<int(items.size())&&items[n].count?items[n].packed:0xffffffffu;}
    int Quantity(int n)const {return n>=0&&n<int(items.size())?items[n].count:0;}
    int SlotIndex(int n)const {return slots.at(n);}
    int AccessoryCapacity()const {return accessoryCapacity;}
    int EmptyUsableSlot()const {for(int n=0;n<usableCapacity;++n)if(slots[0x20+n]<0)return 0x20+n;return -1;}
    void EquipUsable(int s,int n){Require(s>=0x20&&s<=0x31,"usable slot type");Require(slots[s]<0,"usable existing slot not overwritten");if(!failSlot)slots[s]=n;}
    void EquipAccessory(int s,int n){Require(s>=0x15&&s<=0x18,"accessory slot type");Require(slots[s]<0,"accessory existing slot not overwritten");if(!failSlot)slots[s]=n;}
    void OriginalCarry(){
        // Model the unmodified original key + fire-pot grants and an original
        // equipped talisman, to detect displacement by the independent bonus.
        items.push_back({0x40000000u|8000u,1});slots[0x20]=int(items.size()-1);
        items.push_back({0x40000000u|300u,2});slots[0x21]=int(items.size()-1);
        items.push_back({0x20000000u|1100u,1});slots[0x15]=int(items.size()-1);
    }
};
using namespace abyss_coop;
static Id selfId=20,ownerId=10;static int partyCount=3;static std::string wire;
static std::array<Id,6> members{10,20,30,0,0,0};
static Id Self(void*){return selfId;}static Id Owner(void*,Id){return ownerId;}
static int Count(void*,Id room){return room==100||room==200?partyCount:0;}
static Id Member(void*,Id,int i){return i>=0&&i<partyCount?members[i]:0;}
static const char* Data(void*,Id,const char*){return wire.c_str();}
static bool SetData(void*,Id,const char*,const char*){return true;}
static const char* MemberData(void*,Id,Id,const char*){return "";}
static void SetMemberData(void*,Id,const char*,const char*){}
static std::uint32_t transportNative=1;
static bool Transport(abyss_reconnect::Snapshot& s){s.self=selfId;s.owner=ownerId;s.master=s.savedMaster=100;s.expedition=200;s.nativeLive=transportNative;return true;}
static Api ApiForTest(){Api a;a.matchmaking=a.user=&members;a.self=Self;a.owner=Owner;a.count=Count;a.member=Member;a.data=Data;a.setData=SetData;a.memberData=MemberData;a.setMemberData=SetMemberData;a.transport=Transport;return a;}
static Packet Initial(){Packet p;p.lobby=p.master=100;p.expedition=200;p.owner=p.origin=10;p.run=4400;p.token=123;p.sequence=1;p.stage=Stage::Playing;p.roster=members;p.rosterCount=3;return p;}

using NativeInventory=FakeInventory;
namespace abyss_player_level { struct Observation{int slot=2;}; inline Observation Inspect(std::uintptr_t){return {};} }
static bool TryPopulate(NativeInventory& inventory,int tier,Receipt& result,bool firstPass,bool talisman=true,bool seed=true){
 try{result=abyss_opening::Populate(inventory,tier,firstPass,talisman,seed);return true;}catch(...){return false;}
}
static bool TryInspect(NativeInventory& inventory,Receipt& result){result=abyss_opening::InspectReceipt(inventory,result);return true;}
struct GrantHarness {
 enum class GrantRoute { Deferred, LocalAuthorizedOriginal, Durable };
 abyss_opening::ProcessGrantProof grantProof_{};
 abyss_opening::LocalGrantProof localProof_{};
 static bool CompleteReceipt(const Receipt& r,int tier){return abyss_opening::CompleteReceipt(r,tier);}
 std::uintptr_t image=0;
 void(*log)(const char*,...)=nullptr;
 bool(*authorizeLocalOriginal)(std::uint32_t,int)=nullptr;
#include "abyss_native_opening_grant.inc"
};
static abyss_opening::LocalOriginalLease localLease{};
static bool PermitLocalOriginal(std::uint32_t token,int tier){return localLease.Permits(token,tier);}
int wmain(int argc,wchar_t** argv){try{
 if(argc!=2)return 2;
 runStore.Configure(std::filesystem::path(argv[1])/(L"ledger-"+std::to_wstring(GetCurrentProcessId())));
 Require(runStore.Ready(),"Review ledger unavailable");
 runtime.AttachForTest(ApiForTest());auto p=Initial();p.layers[0]=25;p.stage=Stage::Departing;p.lobby=p.expedition;
 Require(abyss::ValidLayers(p.layers)&&abyss::DifficultyLevel(p.layers)==2,"Invalid fixture layers");
 wire=Encode(p);runtime.Pump(GetTickCount64());p.sequence++;wire=Encode(p);runtime.Pump(GetTickCount64());
 Require(runtime.Read().fresh,"No verified fixture packet");
 GrantHarness h;NativeInventory first;first.OriginalCarry();Receipt r1;
 h.authorizeLocalOriginal=PermitLocalOriginal;
 Require(h.GrantReady(123,2)==GrantHarness::GrantRoute::Durable,"verified cooperative award route");
 Require(h.GrantReady(124,2)==GrantHarness::GrantRoute::Deferred,"wrong co-op token cannot become solo");
 Require(h.GrantReady(123,0)==GrantHarness::GrantRoute::Deferred,"ordinary mode cannot receive Abyss bonus");
 bool a=h.GrantDurable(first,2,r1,true,false,77,true);
 bool firstSeed=first.Find(SeedPacked)>=0,firstTalisman=first.Find(TalismanPacked)>=0;
 // Game initialization can replace the provisional inventory before gameplay.
 NativeInventory second;second.OriginalCarry();Receipt r2;
 bool b=h.GrantDurable(second,2,r2,false,false,77,true);
 bool secondSeed=second.Find(SeedPacked)>=0,secondTalisman=second.Find(TalismanPacked)>=0;
 bool missing=a&&firstSeed&&(firstTalisman||!abyss_opening::kOpeningTalisman)&&(!secondSeed||(!secondTalisman&&abyss_opening::kOpeningTalisman));

 Require(!missing&&a&&b,"positive final generation delivery failed");
 auto additions=second.constructors.size();Receipt unchanged;
 Require(h.GrantDurable(second,2,unchanged,false,false,77,true)&&second.constructors.size()==additions,"unchanged inventory duplicated Add");
 NativeInventory wrongTicket;wrongTicket.OriginalCarry();Receipt wrongReceipt;
 Require(!h.GrantDurable(wrongTicket,2,wrongReceipt,false,false,78,true)&&wrongTicket.Find(SeedPacked)<0,"proof escaped native ticket");
 GrantHarness restarted;NativeInventory emptyAfterRestart;emptyAfterRestart.OriginalCarry();Receipt restartReceipt;
 Require(!restarted.GrantDurable(emptyAfterRestart,2,restartReceipt,false,false,77,true)&&emptyAfterRestart.Find(SeedPacked)<0,"proof escaped process-local harness");
 p.stage=Stage::Playing;p.sequence++;p.lobby=200;wire=Encode(p);runtime.Pump(GetTickCount64());p.sequence++;wire=Encode(p);runtime.Pump(GetTickCount64());
 Require(runtime.Read().fresh,"Playing positive setup failed");
 second.items[second.Find(SeedPacked)].count=0;Receipt consumed;
 Require(!h.GrantDurable(second,2,consumed,false,true,77,true)&&second.Find(SeedPacked)<0,"consumed seed refilled on recovery");
 NativeInventory unclaimed;unclaimed.OriginalCarry();Receipt recoveredReceipt;
 selfId=30;runtime.ResetForTest();runtime.AttachForTest(ApiForTest());p.sequence++;wire=Encode(p);runtime.Pump(GetTickCount64());p.sequence++;wire=Encode(p);runtime.Pump(GetTickCount64());
 Require(runtime.Read().fresh,"unclaimed member setup failed");GrantHarness neverClaimed;
 Require(neverClaimed.GrantDurable(unclaimed,2,recoveredReceipt,false,true)&&unclaimed.Find(SeedPacked)>=0,"unclaimed member not recovered");
 wire.clear();partyCount=1;ownerId=selfId=40;members={40,0,0,0,0,0};
 runtime.ResetForTest();runtime.AttachForTest(ApiForTest());runtime.Pump(GetTickCount64());
 localLease.hostToken=localLease.publishedToken=123;localLease.committedTier=localLease.networkTier=2;
 localLease.sessionAllowed=localLease.localHost=localLease.ownerReadable=localLease.sessionReadable=true;
 localLease.networkReadable=localLease.networkMode=localLease.layersMatch=localLease.patchApplied=true;
 localLease.armingAttempted=localLease.acceptedCurrentCommit=true;
 Require(runtime.Read().party.GetRole()==Role::Solo&&h.GrantReady(123,2)==GrantHarness::GrantRoute::LocalAuthorizedOriginal,"verified one-member lobby takes local original lease route");
 partyCount=2;members={40,0,0,0,0,0};runtime.ResetForTest();runtime.AttachForTest(ApiForTest());runtime.Pump(GetTickCount64());
 localLease.remotePending=true;
 Require(runtime.Read().party.GetRole()==Role::Unknown&&h.GrantReady(123,2)==GrantHarness::GrantRoute::Deferred,"unknown multiplayer transition with remote evidence cannot take local route");
 localLease.remotePending=false;
 runtime.ResetForTest();
 Require(!runtime.Read().party.Valid()&&!runtime.Read().packet.token&&h.GrantReady(123,2)==GrantHarness::GrantRoute::LocalAuthorizedOriginal,
     "actual no-lobby owned original carry must not defer forever");
 NativeInventory localFirst;localFirst.OriginalCarry();Receipt localFirstReceipt;
 Require(h.GrantDurable(localFirst,2,localFirstReceipt,true,false,88,true,GrantHarness::GrantRoute::LocalAuthorizedOriginal,123)&&
     localFirst.Find(SeedPacked)>=0&&(localFirst.Find(TalismanPacked)>=0)==abyss_opening::kOpeningTalisman,"local original carry must construct and read back once");
 const auto localAdditions=localFirst.constructors.size();Receipt localRepeatReceipt;
 Require(h.GrantDurable(localFirst,2,localRepeatReceipt,false,false,88,true,GrantHarness::GrantRoute::LocalAuthorizedOriginal,123)&&
     localFirst.constructors.size()==localAdditions,"same native inventory generation must be read-only");
 NativeInventory localRebuilt;localRebuilt.OriginalCarry();Receipt localRebuildReceipt;
 Require(h.GrantDurable(localRebuilt,2,localRebuildReceipt,false,false,88,true,GrantHarness::GrantRoute::LocalAuthorizedOriginal,123)&&
     localRebuilt.Find(SeedPacked)>=0&&(localRebuilt.Find(TalismanPacked)>=0)==abyss_opening::kOpeningTalisman,"proven preworld replacement generation rebuilds lost items");
 NativeInventory wrongLocalRun;wrongLocalRun.OriginalCarry();Receipt wrongLocalReceipt;
 Require(!h.GrantDurable(wrongLocalRun,2,wrongLocalReceipt,false,false,89,true,GrantHarness::GrantRoute::LocalAuthorizedOriginal,123)&&
     wrongLocalRun.constructors.empty(),"reconnect or wrong local ticket cannot replay a grant");
 // The seed can only be used in the world; an in-world callback never refills it. Before the world
 // exists, a missing seed in the same generation was wiped by the native carry and is restored once.
 localRebuilt.items[localRebuilt.Find(SeedPacked)].count=0;const auto rebuiltAdditions=localRebuilt.constructors.size();Receipt spentLocalReceipt;
 Require(!h.GrantDurable(localRebuilt,2,spentLocalReceipt,false,false,88,false,GrantHarness::GrantRoute::LocalAuthorizedOriginal,123)&&
     localRebuilt.constructors.size()==rebuiltAdditions,"spent seed in the world cannot be refilled");
 Require(h.GrantDurable(localRebuilt,2,spentLocalReceipt,false,false,88,true,GrantHarness::GrantRoute::LocalAuthorizedOriginal,123)&&
     localRebuilt.constructors.size()==rebuiltAdditions+1&&localRebuilt.Find(SeedPacked)>=0,"pre-world carry wipe restores the seed once");
 Require(h.GrantDurable(localRebuilt,2,spentLocalReceipt,false,false,88,true,GrantHarness::GrantRoute::LocalAuthorizedOriginal,123)&&
     localRebuilt.constructors.size()==rebuiltAdditions+1,"restored generation is read-only afterwards");
 const auto validLease=localLease;
 localLease.sessionAllowed=false;Require(h.GrantReady(123,2)==GrantHarness::GrantRoute::Deferred,"revoked Core lease denied");localLease=validLease;
 localLease.localHost=false;Require(h.GrantReady(123,2)==GrantHarness::GrantRoute::Deferred,"foreign local owner denied");localLease=validLease;
 localLease.ownerReadable=false;Require(h.GrantReady(123,2)==GrantHarness::GrantRoute::Deferred,"unreadable local owner denied");localLease=validLease;
 localLease.publishedToken=124;Require(h.GrantReady(123,2)==GrantHarness::GrantRoute::Deferred,"owner-bound session token mismatch denied");localLease=validLease;
 localLease.sessionReadable=false;Require(h.GrantReady(123,2)==GrantHarness::GrantRoute::Deferred,"unreadable session flags denied");localLease=validLease;
 localLease.networkMode=false;Require(h.GrantReady(123,2)==GrantHarness::GrantRoute::Deferred,"ordinary network mode denied");localLease=validLease;
 localLease.layersMatch=false;Require(h.GrantReady(123,2)==GrantHarness::GrantRoute::Deferred,"network layer mismatch denied");localLease=validLease;
 localLease.patchApplied=false;Require(h.GrantReady(123,2)==GrantHarness::GrantRoute::Deferred,"unapplied local effects denied");localLease=validLease;
 localLease.acceptedCurrentCommit=false;Require(h.GrantReady(123,2)==GrantHarness::GrantRoute::Deferred,"unaccepted native departure denied");localLease=validLease;
 localLease.remoteToken=456;Require(h.GrantReady(123,2)==GrantHarness::GrantRoute::Deferred,"remote token denied");localLease=validLease;
 localLease.client=true;Require(h.GrantReady(123,2)==GrantHarness::GrantRoute::Deferred,"client route denied");localLease=validLease;
 localLease.remotePending=true;Require(h.GrantReady(123,2)==GrantHarness::GrantRoute::Deferred,"unknown remote transition denied");localLease=validLease;
 localLease.revoked=true;Require(h.GrantReady(123,2)==GrantHarness::GrantRoute::Deferred,"revoke denied");localLease=validLease;
 Require(h.GrantReady(124,2)==GrantHarness::GrantRoute::Deferred&&h.GrantReady(123,0)==GrantHarness::GrantRoute::Deferred,
     "wrong token and ordinary mode denied without metadata");
 wire.clear();selfId=50;ownerId=51;partyCount=2;members={51,50,0,0,0,0};
 runtime.ResetForTest();runtime.AttachForTest(ApiForTest());runtime.Pump(GetTickCount64());
 Require(runtime.Read().party.GetRole()==Role::Client&&h.GrantReady(123,2)==GrantHarness::GrantRoute::Deferred,
     "known client cannot take local original route");
 selfId=20;ownerId=10;partyCount=3;members={10,20,30,0,0,0};p=Initial();p.layers[0]=25;p.stage=Stage::Departing;p.lobby=p.expedition;
 wire=Encode(p);runtime.ResetForTest();runtime.AttachForTest(ApiForTest());runtime.Pump(GetTickCount64());
 p.sequence++;wire=Encode(p);runtime.Pump(GetTickCount64());
 Require(runtime.Read().packet.token==123,"foreign packet transition fixture did not bind");
 runtime.ObserveNativeStart(123);
 partyCount=2;members={20,0,0,0,0,0};runtime.Pump(GetTickCount64());
 Require(h.GrantReady(123,2)==GrantHarness::GrantRoute::Deferred,"unknown transition retaining foreign packet cannot downgrade");
 // Seamless seat 4 without RevenantFix native B: armed in the hub, then holds the run on the owner's
 // heartbeat (FollowProof). A deferred opening carry must still be recoverable in play; recovery used
 // to require nativeLive, so such a seat never got its golden seed.
 {
  transportNative=0;selfId=60;ownerId=10;partyCount=4;members={10,20,30,60,0,0};
  Packet f=Initial();f.layers[0]=25;f.token=321;f.run=5500;f.stage=Stage::Armed;f.expedition=0;f.roster=members;f.rosterCount=4;
  const auto now=[]{return GetTickCount64();};
  wire=Encode(f);runtime.ResetForTest();runtime.AttachForTest(ApiForTest());runtime.Pump(now());
  f.sequence++;wire=Encode(f);runtime.Pump(now());
  Require(runtime.Read().fresh&&runtime.Read().packet.token==321,"seat 4 hub proposal not fresh");
  runtime.Acknowledge(runtime.Read().packet,true);
  f.sequence++;wire=Encode(f);runtime.Pump(now());
  f.stage=Stage::Playing;f.expedition=200;f.sequence++;wire=Encode(f);runtime.Pump(now());
  f.sequence++;wire=Encode(f);runtime.Pump(now());
  const auto s4=runtime.Read();
  Require(s4.followed&&!s4.nativeLive&&s4.fresh&&s4.packet.stage==Stage::Playing,"seat 4 does not follow the owner in play");
  GrantHarness seat4;NativeInventory seat4Inventory;seat4Inventory.OriginalCarry();Receipt seat4Receipt;
  Require(seat4.GrantDurable(seat4Inventory,2,seat4Receipt,false,true)&&seat4Inventory.Find(SeedPacked)>=0,"seat 4 follower: deferred opening not recovered");
  const auto seat4Additions=seat4Inventory.constructors.size();Receipt seat4Again;
  (void)seat4.GrantDurable(seat4Inventory,2,seat4Again,false,true);
  Require(seat4Inventory.constructors.size()==seat4Additions&&seat4Inventory.Quantity(seat4Inventory.Find(SeedPacked))==1,"seat 4 recovery replayed");
  seat4Inventory.items[seat4Inventory.Find(SeedPacked)].count=0;Receipt seat4Spent;
  Require(!seat4.GrantDurable(seat4Inventory,2,seat4Spent,false,true)&&seat4Inventory.Find(SeedPacked)<0&&seat4Inventory.constructors.size()==seat4Additions,"seat 4 spent seed refilled");
  // Never armed in the hub: a run first seen in play still needs native proof, so nothing is granted.
  selfId=61;members={10,20,30,61,0,0};f.roster=members;f.run=5600;f.token=654;f.sequence=1;
  wire=Encode(f);runtime.ResetForTest();runtime.AttachForTest(ApiForTest());runtime.Pump(now());
  f.sequence++;wire=Encode(f);runtime.Pump(now());
  GrantHarness stranger;NativeInventory strangerInventory;strangerInventory.OriginalCarry();Receipt strangerReceipt;
  Require(!runtime.Read().followed&&!stranger.GrantDurable(strangerInventory,2,strangerReceipt,false,true)&&strangerInventory.Find(SeedPacked)<0,"unarmed seat recovered without proof");
  transportNative=1;
 }
 std::cout<<"seat4_follower_recovered=1 unarmed_seat_denied=1\n";
 std::cout<<"unchanged_inventory_no_add=1 wrong_ticket_denied=1 process_local_proof_only=1 consumed_not_refilled=1 missing_claim_recovered=1\n";
 std::cout<<"initialization_generation_items_lost="<<missing<<" first_complete="<<a<<" second_complete="<<b
 <<" first_seed="<<firstSeed<<" first_talisman="<<firstTalisman<<" final_seed="<<secondSeed<<" final_talisman="<<secondTalisman
 <<" real_store=1 exact_grant_method=1 gameplay_executed=0\n";
 return missing?1:0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 2;}}
