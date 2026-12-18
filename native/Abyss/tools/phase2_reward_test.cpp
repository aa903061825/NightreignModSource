// Offline boundary fixture: actual production bridge/export, private FIFO and
// run scheduler, with only the native game API replaced by deterministic mocks.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <atomic>
#include <array>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <thread>
#include <vector>
#include "abyss_run_rewards.h"
#include "abyss_golden_seed.h"
#include "abyss_talisman.h"
#include "AbyssRewardPolicy.generated.h"
using UP=std::uintptr_t; using U32=std::uint32_t;
std::atomic<bool> installed{},ready{},faulted{};
std::atomic<UP> readyData{};
std::atomic<int> stoneRequests{};
enum class StoneStage { Idle, Open };
struct {StoneStage stage=StoneStage::Idle;} stone;
static UP fakePlayer=0x10000, fakeData=0x20000;
static U32 fakeSlot=1, fakeMap=0x3c000000;
static std::atomic<unsigned> mapReads{};
static unsigned nativeCalls{}, quantityCalls{}; static DWORD nativeThread{}, quantityThread{};
static int seedCount{};static bool quantityResult=true;
static int talismanCount{};static unsigned talismanQuantityCalls{};static DWORD talismanThread{};
static bool talismanQuantityResult=true, talismanListReady=true;
static U32 lastLot{},lastRole{}; static bool nativeResult=true;
static int createdOverride=-1;static U32 reentrantRun{},reentrantResult{};
static U32(__cdecl* reentrantSeedApi)(U32,U32) noexcept=nullptr;
UP LocalPlayer() noexcept {return fakePlayer;}
UP LocalData() noexcept {return fakeData;}
U32 LocalSlot(UP data) noexcept {return data==fakeData?fakeSlot:0;}
U32 ReadRewardMap() noexcept {++mapReads;return fakeMap;}
void Log(const char*,...) noexcept {}
int Count(UP data,U32 goods) noexcept {return data==fakeData&&goods==abyss::kGoldenSeedGoods?seedCount:-1;}
bool NativeAbyssSeedQuantity(UP data,int amount) noexcept {
    if(data!=fakeData||amount!=-1)return false;++quantityCalls;quantityThread=GetCurrentThreadId();
    if(!quantityResult)return false;seedCount+=amount;return true;
}
namespace abi {
inline constexpr UP inventoryListRva=0x1F29D0,inventoryCountRva=0x1F5170,itemQuantityChangeRva=0x5FDB10;
}
static UP __fastcall TalismanListFixture(void* data){return talismanListReady&&reinterpret_cast<UP>(data)==fakeData+0x1D8?fakeData+0x3A0:0;}
static int __fastcall TalismanCountFixture(void* list,const U32* packed){
    return reinterpret_cast<UP>(list)==fakeData+0x3A0&&*packed==(abyss::kAccessoryCategoryBits|abyss::kOpeningTalisman)?talismanCount:-1;
}
static void __fastcall TalismanQuantityFixture(int category,int id,int amount){
    if(U32(category)!=abyss::kAccessoryCategoryBits||U32(id)!=abyss::kOpeningTalisman||amount!=1)throw std::runtime_error("wrong native accessory arguments");
    ++talismanQuantityCalls;talismanThread=GetCurrentThreadId();if(talismanQuantityResult)++talismanCount;
}
template<class F>F Fn(UP rva){
    if(rva==abi::inventoryListRva)return reinterpret_cast<F>(&TalismanListFixture);
    if(rva==abi::inventoryCountRva)return reinterpret_cast<F>(&TalismanCountFixture);
    if(rva==abi::itemQuantityChangeRva)return reinterpret_cast<F>(&TalismanQuantityFixture);
    throw std::runtime_error("unexpected native inventory endpoint");
}
#include "AbyssTalismanQuantity.h"
bool NativeDebugReward(UP player,U32 lot,U32 role,U32& created) {
    if(player!=fakePlayer||role!=fakeSlot)throw std::runtime_error("foreign native recipient");
    ++nativeCalls;nativeThread=GetCurrentThreadId();lastLot=lot;lastRole=role;
    if(reentrantRun&&reentrantSeedApi)reentrantResult=reentrantSeedApi(1,reentrantRun);
    const auto expected=abyss_core_policy::ChoiceCount(lot);
    created=createdOverride>=0?static_cast<U32>(createdOverride):nativeResult?(expected?expected:1u):0u;return nativeResult;
}
// Only the native creation boundary is mocked here. Packet replacement and its
// exact owner/thread guards run in the compiled Core bundle self-test.
bool NativeAbyssOpeningTalismanReward(UP player,U32 role,U32& created) noexcept {
    return NativeDebugReward(player,24191000u,role,created);
}
static bool beltFull{};static unsigned seedBonuses{},beltsAdded{};
U32 AbyssSeedTalismanBonus(UP player,UP data,U32 role) noexcept {
    if(player!=fakePlayer||data!=fakeData||role!=fakeSlot)return 0u;
    ++seedBonuses;if(!beltFull)++beltsAdded;return (beltFull?0u:1u)|2u;
}
#define ABYSS_OPENING_RECEIPT_FIXTURE
#include "AbyssRewardBridge.h"
static abyss_opening_abi::Receipt fixtureOpening{};
static bool FixtureReadOpening(UP data,UP player,abyss_opening_abi::Receipt& out){
 if(!fixtureOpening.serial||fixtureOpening.data!=data||fixtureOpening.player!=player)return false;out=fixtureOpening;return true;
}
static void FixtureNativeOpening(unsigned tier=2,bool seedOk=true,bool talismanOk=true){
 using namespace abyss_opening_abi;fixtureOpening={};fixtureOpening.serial=1;fixtureOpening.data=fakeData;fixtureOpening.player=fakePlayer;fixtureOpening.tier=tier;
 fixtureOpening.flags=NativeConsumed|abyss_opening_abi::AbyssMode|CleanupVerified;
 if(tier>=1){fixtureOpening.flags|=TalismanAttempted;if(talismanOk){fixtureOpening.flags|=TalismanDelivered;fixtureOpening.talismanIndex=4;fixtureOpening.talismanCount=talismanCount=1;fixtureOpening.talismanSlot=0x15;}}
 if(tier>=2){fixtureOpening.flags|=SeedAttempted;if(seedOk){fixtureOpening.flags|=SeedDelivered;fixtureOpening.seedIndex=5;fixtureOpening.seedCount=seedCount=1;fixtureOpening.seedSlot=0x20;}}
}


static unsigned checks=0;
static void require(bool value,const char* label){++checks;if(!value)throw std::runtime_error(label);}
static U32 code(abyss_reward_abi::Result r){return static_cast<U32>(r);}
static bool activeRedContext(){U32 epoch=0,map=0;return AbyssRedRewardChoiceContext(epoch,map);}
static void clear(){beltFull=false;seedBonuses=beltsAdded=0;fixtureOpening={};abyss_core_bridge::openingReceiptFixture=FixtureReadOpening;abyss_core_bridge::queue.Clear();abyss_core_bridge::seed={};abyss_core_bridge::talisman={};abyss_core_bridge::runContext={};nativeCalls=quantityCalls=talismanQuantityCalls=0;talismanCount=0;talismanQuantityResult=talismanListReady=true;mapReads=0;seedCount=0;quantityResult=nativeResult=true;createdOverride=-1;reentrantRun=reentrantResult=0;fakePlayer=0x10000;fakeData=0x20000;fakeSlot=1;fakeMap=0x3c000000;readyData=fakeData;stone.stage=StoneStage::Idle;stoneRequests=0;}
int main(){try{
    using namespace abyss_reward_abi;
    using namespace abyss_core_policy;
    reentrantSeedApi=EldenNR_AbyssSeedV1;
    clear();
    require(EldenNR_AbyssRewardV1(Purple,1)==code(Result::NotReady),"uninitialized Core rejected");
    require(mapReads==0,"uninitialized Core did not read native map");
    installed=ready=true;
    require(EldenNR_AbyssRewardV1(6999700,1)==code(Result::Invalid),"other F6 lot not exposed by Abyss");
    require(EldenNR_AbyssRewardV1(Purple,4)==code(Result::Invalid),"reason/lot binding");
    require(!Allowed(0)&&!Allowed(6999700),"production allowlist remains closed");
    for(auto lot:Lots)require(Allowed(lot),"all and only reserved reward rows permitted");
    const std::array<std::pair<U32,U32>,4> pairs={{{Purple,1},{DayEnd,2},{DayEnd,3},{LevelUp,4}}};
    for(U32 slot=1;slot<=6;++slot)for(auto pair:pairs){
        clear();fakeSlot=slot;DWORD producerThread=0;U32 result=0;
        std::thread producer([&]{producerThread=GetCurrentThreadId();result=EldenNR_AbyssRewardV1(pair.first,pair.second);});producer.join();
        require(result==code(Result::Queued)&&nativeCalls==0,"export only enqueued, never called factory");
        TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(nativeCalls==1&&nativeThread==GetCurrentThreadId()&&nativeThread!=producerThread,"factory ran on consumer update thread");
        require(lastLot==pair.first&&lastRole==slot,"local recipient and exact lot retained");
        const auto reads=mapReads.load();TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(nativeCalls==1&&mapReads==reads,"empty queue has no factory or map calls");
    }
    for(int change=0;change<5;++change){
        clear();require(EldenNR_AbyssRewardV1(Purple,1)==code(Result::Queued),"identity test enqueued");
        if(change==0)fakePlayer+=8;if(change==1)fakeData+=8;if(change==2)++fakeSlot;if(change==3)++fakeMap;if(change==4)fakeMap=0x0a000000;
        TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(nativeCalls==0&&abyss_core_bridge::queue.Size()==0,"changed world or hub cancelled without reassignment");
    }
    clear();
    for(unsigned i=0;i<128;++i)require(EldenNR_AbyssRewardV1(LevelUp,4)==code(Result::Queued),"bounded FIFO admitted");
    require(EldenNR_AbyssRewardV1(LevelUp,4)==code(Result::QueueFull),"bounded FIFO overflow rejected");
    for(unsigned i=0;i<128;++i)TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
    require(nativeCalls==128&&abyss_core_bridge::queue.Size()==0,"FIFO drains exactly once");
    clear();EldenNR_AbyssRewardV1(Purple,1);stone.stage=StoneStage::Open;
    TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
    require(nativeCalls==0&&abyss_core_bridge::queue.Size()==1,"native stone menu remains authoritative");
    stone.stage=StoneStage::Idle;nativeResult=false;TickAbyssRewards(fakeData,fakePlayer,fakeSlot);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
    require(nativeCalls==1&&abyss_core_bridge::queue.Size()==0,"failed factory is not automatically replayed");
    clear();
    abyss_core_queue::World world{fakePlayer,fakeData,fakeSlot,fakeMap};
    const auto now=GetTickCount64();
    abyss_core_bridge::queue.Push({world,Purple,1,now-61000});TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
    require(nativeCalls==0,"stale queued request expired");
    clear();std::atomic<unsigned> admitted=0,full=0;std::vector<std::thread> producers;
    for(unsigned t=0;t<8;++t)producers.emplace_back([&]{for(unsigned i=0;i<40;++i){const auto r=EldenNR_AbyssRewardV1(LevelUp,4);if(r==code(Result::Queued))++admitted;else if(r==code(Result::QueueFull))++full;}});
    for(auto& p:producers)p.join();
    require(admitted==128&&full==192&&nativeCalls==0,"concurrent producers use bounded admission only");
    for(unsigned i=0;i<admitted;++i)TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
    require(nativeCalls==128,"concurrent admission has no duplicates");

    const abyss::RunRewards::Lots lots{Purple,DayEnd,LevelUp};
    unsigned schedulerChecks=0;
    for(int tier=0;tier<=5;++tier){
        abyss::RunRewards run;std::vector<std::pair<U32,U32>> sent;
        auto submit=[&](U32 lot,U32 reason){require(PairAllowed(lot,reason),"scheduler uses authorized pair");sent.emplace_back(lot,reason);return code(Result::Queued);};
        run.Observe(tier,false,false,1,lots,submit);
        require(sent.empty(),"no orb before the first night boss falls");
        run.Observe(tier,true,false,1,lots,submit);
        require(sent.size()==(tier>=abyss::kDayEndOrbTier?1u:0u),"first night boss gives one day-end orb");
        run.Observe(tier,true,true,1,lots,submit);
        const unsigned days=tier>=abyss::kDayEndOrbTier?2u:0u;
        require(sent.size()==days,"exact rank-gated day rewards");
        for(auto& x:sent)require(x.first==Purple,"day-end reward is a purple orb");
        for(unsigned i=0;i<20;++i)run.Observe(tier,true,true,1,lots,submit);
        require(sent.size()==days,"persistent day markers never duplicate");
        run.Observe(tier,true,true,5,lots,submit);
        const unsigned levels=tier>=abyss::kLevelUpOrbTier?4u:0u;
        require(sent.size()==days+levels,"each increased level creates one admission");
        run.Observe(tier,true,true,-1,lots,submit);run.Observe(tier,true,true,2,lots,submit);run.Observe(tier,true,true,5,lots,submit);
        require(sent.size()==days+levels,"unknown or lower reading cannot duplicate levels");
        run.Reset();sent.clear();run.Observe(tier,false,false,10,lots,submit);run.Observe(tier,false,false,11,lots,submit);
        require(sent.size()==(tier>=abyss::kLevelUpOrbTier?1u:0u),"new run uses fresh baseline, not historic levels");++schedulerChecks;
    }
    abyss::RunRewards delayed;unsigned attempts=0;
    auto unavailable=[&](U32,U32){++attempts;return code(Result::NotReady);};
    delayed.Observe(5,false,false,1,lots,unavailable);delayed.Observe(5,false,false,4,lots,unavailable);
    require(delayed.Queued()==0&&delayed.PendingLevels()==3,"missing/not-ready provider preserves pending events");
    auto accepted=[](U32,U32){return code(Result::Queued);};delayed.Observe(5,false,false,4,lots,accepted);
    require(delayed.Queued()==3&&delayed.PendingLevels()==0,"later admission drains level events once without a spawn ball");
    abyss::RunRewards invalid;unsigned badCalls=0;auto reject=[&](U32,U32){++badCalls;return code(Result::Invalid);};
    invalid.Observe(5,true,true,1,lots,reject);invalid.Observe(5,true,true,8,lots,reject);
    require(invalid.Rejected()&&badCalls==1,"permanent permission mismatch does not flood export");
    for(U32 slot=1;slot<=6;++slot){
        clear();fakeSlot=slot;fakeMap=0x0a000000;seedCount=3;
        require(EldenNR_AbyssSeedV1(1,slot)==code(Result::Queued)&&seedCount==3&&quantityCalls==0,"prepare export only schedules lifecycle without touching native opening");
        require(EldenNR_AbyssSeedV1(2,slot)==code(Result::NotReady),"opening cannot be adopted before lifecycle preparation");
        TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(seedCount==3&&quantityCalls==0,"prepare must not erase a native-opening seed even while map says hub");
        require(EldenNR_AbyssSeedV1(4,slot)==Prepared,"lifecycle prepared status is distinct from scheduling");
        require(EldenNR_AbyssSeedV1(1,slot)==code(Result::Queued),"same-run prepare is idempotent");
        TickAbyssRewards(fakeData,fakePlayer,fakeSlot);require(quantityCalls==0,"same-run prepare never mutates inventory");
        EldenNR_AbyssSeedV1(2,slot);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(seedCount==3&&quantityCalls==0,"without native opening receipt even existing count cannot authorize adoption");
        fakeMap=0x3c000000;FixtureNativeOpening();TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(seedCount==1&&nativeCalls==0,"native-opening receipt is adopted without a ground ball");
        require(EldenNR_AbyssSeedV1(4,slot)==(Prepared|OpeningGranted),"opening receipt requires inventory readback");
        for(unsigned i=0;i<10;++i){EldenNR_AbyssSeedV1(2,slot);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);}
        require(seedCount==1&&quantityCalls==0,"persistent adoption cannot add or duplicate seeds");
        require(EldenNR_AbyssRewardV1(Purple,5)==code(Result::Queued)&&seedCount==1&&nativeCalls==0,"real seed use enters the existing personal queue without debit");
        require(EldenNR_AbyssRewardV1(Purple,5)==code(Result::NotReady),"held/repeated native use cannot duplicate pending request");
        TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(nativeCalls==1&&lastLot==Purple&&lastRole==slot&&seedCount==0&&quantityCalls==1,"successful actual personal creation consumes exactly one seed");
        require(EldenNR_AbyssRewardV1(Purple,5)==code(Result::NotReady),"empty inventory cannot manufacture a reward");
        seedCount=2;nativeResult=false;EldenNR_AbyssRewardV1(Purple,5);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(seedCount==2&&nativeCalls==2,"failed factory retains the seed");
        TickAbyssRewards(fakeData,fakePlayer,fakeSlot);require(nativeCalls==2,"failed factory is not automatically replayed");
        nativeResult=true;EldenNR_AbyssRewardV1(Purple,5);++fakeMap;TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(nativeCalls==2&&seedCount==2,"changed world cancels old use without transferring recipient or debit");
        EldenNR_AbyssSeedV1(3,slot);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(seedCount==2&&(EldenNR_AbyssSeedV1(4,slot)&Ended),"End closes use without erasing a newer native opening; native boundary owns cleanup");
        seedCount=4;EldenNR_AbyssSeedV1(1,slot+10);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(seedCount==4&&EldenNR_AbyssSeedV1(4,slot)==0,"new epoch retires old receipt without an unsafe delayed cleanup");
    }
    clear();EldenNR_AbyssSeedV1(1,99);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);FixtureNativeOpening(2,false);quantityResult=false;
    EldenNR_AbyssSeedV1(2,99);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
    require(seedCount==0&&(EldenNR_AbyssSeedV1(4,99)&SeedFailed),"failed native construction cannot claim a delivered seed");
    require(nativeCalls==0,"seed grant failure cannot fall back to a spawn ball");
    quantityResult=true;seedCount=2;EldenNR_AbyssSeedV1(3,99);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
    require(seedCount==2&&(EldenNR_AbyssSeedV1(4,99)&Ended),"failed opening still permits lifecycle close without delayed deletion");
    for(int failure=0;failure<5;++failure){
        clear();EldenNR_AbyssSeedV1(1,100);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);FixtureNativeOpening();EldenNR_AbyssSeedV1(2,100);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        if(failure==0){nativeResult=false;createdOverride=1;}
        else if(failure==1)quantityResult=false;
        else createdOverride=failure==2?1:failure==3?2:4;
        require(EldenNR_AbyssRewardV1(Purple,5)==code(Result::Queued),"uncertain-result scenario admitted one use");TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(seedCount==1&&(EldenNR_AbyssSeedV1(4,100)&SeedFailed),"partial creation or unverified debit is not silently replayable");
        require(EldenNR_AbyssRewardV1(Purple,5)==code(Result::NotReady)&&nativeCalls==1,"uncertain creation cannot manufacture a duplicate");
    }
    clear();EldenNR_AbyssSeedV1(1,101);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);FixtureNativeOpening();EldenNR_AbyssSeedV1(2,101);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
    EldenNR_AbyssRewardV1(Purple,5);++fakeMap;EldenNR_AbyssRewardV1(LevelUp,4);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
    require(nativeCalls==1&&lastLot==LevelUp&&seedCount==1,"stale seed use dropped while a valid day/level request proceeded");
    require(EldenNR_AbyssRewardV1(Purple,5)==code(Result::Queued),"discarded seed use released its pending-use guard");
    reentrantRun=102;TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
    require(reentrantResult==code(Result::NotReady)&&seedCount==0&&EldenNR_AbyssSeedV1(4,101)==(Prepared|OpeningGranted),"concurrent run transition cannot alter an in-flight creation/debit");
    require(EldenNR_AbyssSeedV1(1,102)==code(Result::Queued),"run transition becomes available after native creation/debit finishes");
    for(U32 slot=1;slot<=6;++slot)for(U32 map:{0xffffffffu,0x3c000000u}){
        clear();fakeSlot=slot;fakeMap=map;
        require(EldenNR_AbyssTalismanV1(1,200)==code(Result::NotReady),"opening needs admitted run lifecycle");
        EldenNR_AbyssSeedV1(1,200);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        EldenNR_AbyssRunContextV1(1,200,1);
        DWORD caller=0;U32 result=0;std::thread producer([&]{caller=GetCurrentThreadId();result=EldenNR_AbyssTalismanV1(1,200);});producer.join();
        require(result==code(Result::Queued)&&talismanCount==0&&talismanQuantityCalls==0,"export queues without mutating inventory");
        require(EldenNR_AbyssTalismanV1(2,200)==TalismanPending,"queue admission is not receipt");
        FixtureNativeOpening(1);
        TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(talismanCount==1&&talismanQuantityCalls==0&&nativeCalls==0,"only native carry creates the item; Core adopts without quantity or ground factory");
        require(EldenNR_AbyssTalismanV1(2,200)==TalismanGranted,"grant status requires immediate inventory readback");
        for(int i=0;i<10;++i){EldenNR_AbyssTalismanV1(1,200);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);}
        require(talismanQuantityCalls==0&&talismanCount==1&&nativeCalls==0,"repeated request cannot duplicate native carry");
        EldenNR_AbyssSeedV1(3,200);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(talismanCount==1&&EldenNR_AbyssTalismanV1(1,200)==code(Result::NotReady),"end preserves accessory and closes old request");
        EldenNR_AbyssSeedV1(1,201);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);EldenNR_AbyssRunContextV1(1,201,1);EldenNR_AbyssTalismanV1(1,201);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(talismanCount==1&&talismanQuantityCalls==0&&EldenNR_AbyssTalismanV1(2,201)==TalismanGranted,"already held favor is kept rather than duplicated");
    }
    for(unsigned cancel=0;cancel<5;++cancel){
        clear();EldenNR_AbyssSeedV1(1,210);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);EldenNR_AbyssTalismanV1(1,210);
        if(cancel==0)EldenNR_AbyssSeedV1(3,210);if(cancel==1)EldenNR_AbyssSeedV1(1,211);
        if(cancel==2){fakeData+=8;readyData=fakeData;}if(cancel==3)fakePlayer+=8;if(cancel==4)++fakeSlot;
        TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(talismanCount==0&&talismanQuantityCalls==0&&EldenNR_AbyssTalismanV1(2,210)==TalismanCancelled,"ended or replaced owner cannot receive old opening request");
    }
    clear();EldenNR_AbyssSeedV1(1,220);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);EldenNR_AbyssTalismanV1(1,220);talismanListReady=false;
    TickAbyssRewards(fakeData,fakePlayer,fakeSlot);require(talismanQuantityCalls==0&&EldenNR_AbyssTalismanV1(2,220)==TalismanPending,"missing native list waits without fake receipt");
    talismanListReady=true;stone.stage=StoneStage::Open;TickAbyssRewards(fakeData,fakePlayer,fakeSlot);require(talismanQuantityCalls==0,"native menu transaction remains authoritative");
    stone.stage=StoneStage::Idle;talismanQuantityResult=false;FixtureNativeOpening(1,true,false);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
    require(talismanQuantityCalls==0&&talismanCount==0&&EldenNR_AbyssTalismanV1(2,220)==TalismanFailed,"unchanged inventory cannot be declared received");
    talismanQuantityResult=true;EldenNR_AbyssTalismanV1(1,220);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
    require(talismanQuantityCalls==0,"uncertain native acquisition has no quantity fallback");
    require(EldenNR_AbyssTalismanV1(1,0)==code(Result::Invalid)&&EldenNR_AbyssTalismanV1(99,220)==code(Result::Invalid),"invalid action and epoch refused");
    clear();EldenNR_AbyssSeedV1(1,230);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
    std::vector<std::thread> talismanProducers;std::atomic<unsigned> talismanAdmissions=0;
    for(int i=0;i<8;++i)talismanProducers.emplace_back([&]{if(EldenNR_AbyssTalismanV1(1,230)==code(Result::Queued))++talismanAdmissions;});
    for(auto& producer:talismanProducers)producer.join();FixtureNativeOpening(1);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
    require(talismanAdmissions==8&&nativeCalls==0&&talismanQuantityCalls==0&&talismanCount==1&&EldenNR_AbyssTalismanV1(2,230)==TalismanGranted,"concurrent opening requests adopt one native item and never construct on Core thread");
    clear();EldenNR_AbyssSeedV1(1,240);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);EldenNR_AbyssTalismanV1(1,240);
    abyss_core_bridge::talisman.submitted=GetTickCount64()-60001;TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
    require(talismanQuantityCalls==0&&EldenNR_AbyssTalismanV1(2,240)==TalismanCancelled,"expired opening grant cannot arrive in another scene");
    for(U32 slot=1;slot<=6;++slot){
        clear();fakeSlot=slot;fakeMap=0xffffffffu;
        require(EldenNR_AbyssRewardV1(LevelUp,4)==code(Result::NotReady),"unknown map without confirmed expedition must remain closed");
        require(EldenNR_AbyssRunContextV1(1,300,5)==code(Result::NotReady),"context cannot precede matching run lifecycle");
        EldenNR_AbyssSeedV1(1,300);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        EldenNR_AbyssSeedV1(2,300);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(seedCount==0,"unknown map without active N cannot grant an opening seed");
        require(EldenNR_AbyssRunContextV1(1,300,5)==code(Result::Queued),"confirmed active N resolves unavailable native map");
        require(activeRedContext(),"ordinary run enables normal-probability red rewards too");
        FixtureNativeOpening();
        if(RedRewardTests){
            EldenNR_AbyssRunContextV1(3,300,RedMinimumTier-1);require(!activeRedContext(),"red test still needs the first difficulty level");
            EldenNR_AbyssRunContextV1(3,300,RedMinimumTier);require(activeRedContext(),"fresh explicit first-level red test context enables native receipts");
            EldenNR_AbyssRunContextV1(3,300,5);require(activeRedContext(),"higher levels keep red receipts");
        }
        TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(seedCount==1&&(EldenNR_AbyssSeedV1(4,300)&OpeningGranted),"native constructor receipt remains adoptable when map getter is unavailable");
        require(EldenNR_AbyssRewardV1(LevelUp,4)==code(Result::Queued),"confirmed unavailable map admits personal level reward");
        TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(nativeCalls==1&&lastRole==slot,"unavailable-map reward uses current local recipient once");
        EldenNR_AbyssRewardV1(LevelUp,4);EldenNR_AbyssRunContextV1(2,300,0);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(nativeCalls==1&&abyss_core_bridge::queue.Size()==0,"unknown/hub/lost N suspension retires queued requests");
        require(EldenNR_AbyssRewardV1(LevelUp,4)==code(Result::NotReady),"suspended context cannot bypass unavailable map");
        EldenNR_AbyssRunContextV1(1,300,5);abyss_core_bridge::runContext.updated=GetTickCount64()-5001;
        require(EldenNR_AbyssRewardV1(LevelUp,4)==code(Result::NotReady),"stale confirmed N heartbeat cannot authorize a later scene");
        require(!activeRedContext(),"stale confirmed context cannot admit red receipts");
        fakeMap=0x0a000000u;
        require(EldenNR_AbyssRunContextV1(1,300,5)==code(Result::NotReady),"native known hub must reject active confirmation");
        fakeMap=0xffffffffu;EldenNR_AbyssRunContextV1(1,300,5);EldenNR_AbyssSeedV1(3,300);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(seedCount==1&&!abyss_core_bridge::runContext.active,"End retires context without deleting a newer native-opening inventory token");
    }
    for(U32 slot=1;slot<=6;++slot){
        clear();fakeSlot=slot;fakeMap=0xffffffffu;
        constexpr U32 epoch=400;constexpr UP source=0x1020860050ull;
        EldenNR_AbyssSeedV1(1,epoch);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        U32 result=EldenNR_AbyssRunContextV1(3,epoch,5);
        U32 confirmed=0,map=0;
        if(!RedRewardTests){
            require(result==code(Result::Invalid)&&!AbyssRedRewardChoiceContext(confirmed,map),"OFF has no red test context");
            result=EldenNR_AbyssRunContextV1(1,epoch,5);
            require(result==code(Result::Queued),"production normal context supports red rewards without test flags");
        }
        require(result==code(Result::Queued)&&AbyssRedRewardChoiceContext(confirmed,map)&&confirmed==epoch&&map==0xffffffffu,"fresh confirmed unknown map can receive a marker");
        require(EldenNR_AbyssRewardV1(RedChoice,6)==code(Result::Invalid),"red receipt cannot be forged through public export");
        require(!AbyssQueueRedRewardChoice(epoch+1,source,RedMarkerGoods,1)&&!AbyssQueueRedRewardChoice(epoch,source,RedMarkerGoods+1,1)&&!AbyssQueueRedRewardChoice(epoch,0u,RedMarkerGoods,1),"foreign run marker or missing source rejected");
        bool admitted=false;DWORD producer=0;
        std::thread receipt([&]{producer=GetCurrentThreadId();admitted=AbyssQueueRedRewardChoice(epoch,source,RedMarkerGoods,1);});receipt.join();
        require(admitted&&nativeCalls==0,"marker receiver only admits request, never factory");
        TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(nativeCalls==1&&lastLot==RedChoice&&lastRole==slot&&nativeThread!=producer,"red private three-choice uses this local player on update");
        TickAbyssRewards(fakeData,fakePlayer,fakeSlot);require(nativeCalls==1,"red request is not automatically replayed");
        abyss_core_bridge::runContext.owner.player+=8;
        require(!AbyssRedRewardChoiceContext(confirmed,map)&&!AbyssQueueRedRewardChoice(epoch,source+1,RedMarkerGoods,2),"changed local owner cannot admit the next enemy");
    }
    // Lv3+: a spent seed also gives a belt (unless the slots are full) and a three-choice talisman orb, once.
    for(U32 tier:{0u,2u,3u,5u})for(bool full:{false,true}){
        clear();fakeMap=0xffffffffu;beltFull=full;constexpr U32 epoch=500;
        EldenNR_AbyssSeedV1(1,epoch);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(EldenNR_AbyssRunContextV1(1,epoch,tier)==code(Result::Queued),"scarab context confirmed");
        FixtureNativeOpening();EldenNR_AbyssSeedV1(2,epoch);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(seedCount==1,"scarab fixture seed adopted");
        require(EldenNR_AbyssRewardV1(Purple,5)==code(Result::Queued),"scarab fixture seed used");
        TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(seedCount==0&&lastLot==Purple,"seed purple orb created and debited first");
        require(seedBonuses==(tier>=SeedScarabTier?1u:0u),"seed talisman bonus only from the third level");
        require(beltsAdded==(tier>=SeedScarabTier&&!full?1u:0u),"belt only when slots are not full");
        for(int i=0;i<5;++i)TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
        require(seedBonuses<=1,"seed talisman bonus never replays");
    }
    clear();fakeMap=0xffffffffu;nativeResult=false;
    EldenNR_AbyssSeedV1(1,510);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);EldenNR_AbyssRunContextV1(1,510,5);
    FixtureNativeOpening();EldenNR_AbyssSeedV1(2,510);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
    EldenNR_AbyssRewardV1(Purple,5);TickAbyssRewards(fakeData,fakePlayer,fakeSlot);
    require(seedCount==1&&seedBonuses==0,"failed seed orb keeps the seed and gives no talisman bonus");
    require(EldenNR_AbyssRunContextV1(1,0,5)==code(Result::Invalid)&&EldenNR_AbyssRunContextV1(9,300,5)==code(Result::Invalid),"invalid context ABI rejected");
    std::printf("{\"status\":\"PASS\",\"checks\":%u,\"rankCases\":%u,\"localSlots\":6,\"goldenSeedSlots\":6,\"unknownMapContextSlots\":6,\"concurrentProducers\":8,\"capacity\":128,\"nativeBoundaryMocked\":true,\"gameLaunched\":false}\n",checks,schedulerChecks);
    return 0;
}catch(const std::exception& e){std::fprintf(stderr,"PHASE2_REWARD_TEST_FAILED checks=%u: %s\n",checks,e.what());return 1;}}
