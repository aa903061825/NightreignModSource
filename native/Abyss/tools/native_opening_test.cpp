// Offline native-opening policy fixture. No game launch or executable writes.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include "abyss_opening_policy.h"
#include <array>
#include <vector>
#include <stdexcept>
#include <cstdio>
#include <tuple>
using namespace abyss_opening_abi;
static unsigned checks=0;
static void Require(bool ok,const char* message){++checks;if(!ok)throw std::runtime_error(message);}
struct FakeInventory {
    struct Item {std::uint32_t packed;int count;};
    std::vector<Item> items;
    std::array<int,50> slots;
    std::vector<std::tuple<std::uint32_t,int,bool,bool,bool>> constructors;
    int accessoryCapacity=4,usableCapacity=6;
    bool failSeed=false,failAccessory=false,failCleanup=false,failSlot=false;
    int seedRemovals=0;
    FakeInventory(){slots.fill(-1);}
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
static void Packet(abyss_opening::Ticket& t,bool mode,int tier,bool hub=true,bool intent=true){
    t.Observe(true,mode,tier,true,hub,intent);t.Observe(true,mode,tier,true,hub,intent);
}
int main(){try{
    using abyss_opening::Populate;using abyss_opening::Ticket;
    for(int tier=0;tier<=64;++tier){
        FakeInventory inv;inv.OriginalCarry();const auto before=inv.slots;
        auto result=Populate(inv,tier);
        Require(result.flags&CleanupVerified,"native cleanup readback");
        Require(inv.Quantity(0)==1&&inv.Quantity(1)==2&&inv.Quantity(2)==1,"original relic carry values unchanged");
        Require(inv.slots[0x20]==before[0x20]&&inv.slots[0x21]==before[0x21]&&inv.slots[0x15]==before[0x15],"original carry slots unchanged");
        Require(!(result.flags&(TalismanAttempted|TalismanDelivered)),"retired opening talisman is never constructed");
        Require(bool(result.flags&SeedDelivered)==(tier>=2),"second tier independently constructs one seed");
        Require(inv.constructors.size()==std::size_t(tier>=2),"exact native constructor count; no hidden replacement grant");
        Require(abyss_opening::CompleteReceipt(result,tier),"seed-only receipt completes every tier");
        for(auto call:inv.constructors){
            auto [packed,count,a,b,c]=call;
            Require(count==1,"exact one opening item");
            if(packed==TalismanPacked)Require(!a&&b&&!c,"accessory constructor options match native CharInit path");
            else Require(packed==SeedPacked&&a&&b&&c,"goods options match native original carry path");
        }
        Require(result.talismanSlot<0&&inv.SlotIndex(0x16)<0,"no accessory slot touched");
        if(tier>=2)Require(result.seedSlot==0x22&&inv.SlotIndex(0x22)==result.seedIndex&&result.seedCount==1,"usable slot and quantity readback");
        Ticket ticket;std::uint64_t serial=0;int captured=-1;
        Require(!ticket.Take(serial,captured),"unknown N bank is closed");
        ticket.Observe(true,tier>0,tier,true,true,true);Require(!ticket.Take(serial,captured),"single torn/transient N sample cannot arm");
        ticket.Observe(true,tier>0,tier,true,true,true);
        ticket.Observe(false,false,0,false,false,true);
        Require(ticket.Take(serial,captured)&&captured==tier,"coherent N captured before loading survives unreadable transition");
        Require(!ticket.Take(serial,captured),"same native initialization cannot repeat opening ticket");
        ticket.Complete(true); // production callback completes before the next poll.
        Packet(ticket,tier>0,tier,false);Require(!ticket.Take(serial,captured),"day change does not regrant");
        Packet(ticket,tier>0,tier,true);Require(!ticket.ReceiptCurrent(serial),"return to hub retires receipt");
        Packet(ticket,false,0,true,false);Packet(ticket,tier>0,tier,true,true);
        Require(ticket.Take(serial,captured)&&captured==tier,"next confirmed departure gets one new native ticket");
    }
    for(int available=0;available<=4;++available){
        FakeInventory inv;inv.OriginalCarry();inv.accessoryCapacity=available;
        for(int n=0;n<available;++n)inv.slots[0x15+n]=2;
        for(int n=0;n<inv.usableCapacity;++n)inv.slots[0x20+n]=0;
        const auto old=inv.slots;auto r=Populate(inv,2);
        Require(r.talismanSlot==-1&&r.seedSlot==-1,"full racks keep gifts in native bag");
        Require((r.flags&(SeedDelivered|TalismanDelivered))==SeedDelivered,"full slots do not lose the seed");
        Require(old==inv.slots,"full slots do not displace originals");
    }
    for(int tier:{0,1,2,5}){
        FakeInventory inv;inv.OriginalCarry();inv.items.push_back({SeedPacked,4});inv.slots[0x22]=3;
        inv.items.push_back({TalismanPacked,1});inv.slots[0x16]=4;
        auto r=Populate(inv,tier);
        Require(inv.seedRemovals==1,"only old owned seed removed at native boundary");
        Require(inv.items[0].count==1&&inv.items[1].count==2&&inv.items[2].count==1,"cleanup does not affect original goods or accessory");
        Require(inv.items[4].count==1&&inv.slots[0x16]==4,"genuine already-held favor never removed or duplicated");
        Require(inv.constructors.size()==std::size_t(tier>=2),"existing native accessory reused without re-construction");
        if(tier==0)Require(inv.Find(SeedPacked)<0,"normal native opening has no stale bonus seed");
        (void)r;
    }
    for(int failure=0;failure<4;++failure){
        FakeInventory inv;inv.OriginalCarry();inv.failSeed=failure==0;inv.failAccessory=failure==1;inv.failCleanup=failure==2;inv.failSlot=failure==3;
        auto r=Populate(inv,2);
        if(failure==0)Require(!(r.flags&SeedDelivered),"seed constructor failure is not a quantity fallback");
        if(failure==1)Require(r.flags&SeedDelivered,"accessory constructor is not used");
        if(failure==2)Require(!(r.flags&CleanupVerified)&&inv.constructors.empty(),"uncertain cleanup stops all additions");
        if(failure==3)Require(r.seedSlot<0&&r.talismanSlot<0&&(r.flags&SeedDelivered),"failed slot assignment is not reported equipped");
    }
    Ticket t;std::uint64_t serial=0;int tier=0;Packet(t,true,2,true,false);
    Require(!t.Take(serial,tier),"host N bank without departure intent cannot grant in hub");
    t.Observe(false,false,0,false,false,true);Require(t.Take(serial,tier)&&tier==2,"intent does not replace coherent N tier");
    t.Complete(true);
    Packet(t,true,5,false,true);Require(!t.Take(serial,tier),"mid-run tier edit cannot duplicate opening");
    Packet(t,false,0,true,false);Require(!t.ReceiptCurrent(serial),"ordinary N disarms old receipt");
#include "native_opening_loading_test.inc"
#include "native_opening_session_test.inc"
    Ticket deferred;std::uint64_t deferredSerial=0;int deferredTier=0;
    Ticket oldAdmission;std::uint64_t oldSerial=0;int oldTier=0;
    Require(oldAdmission.BindSession(1010,2)&&oldAdmission.Take(oldSerial,oldTier),"old admission takes before ledger is ready");
    oldAdmission.Complete(false);
    Require(oldAdmission.used&&oldAdmission.failed&&oldAdmission.passes==1&&!oldAdmission.Take(oldSerial,oldTier),
        "reported flags=3 zero-item old admission is terminal after failed grant");
    Require(deferred.BindSession(1014,2),"verified departure ticket binds");
    for(int retry=0;retry<30;++retry){
        deferred.Observe(false,false,0,false,false,true);
        Require(!deferred.TakeAuthorized(false,deferredSerial,deferredTier)&&!deferred.used&&!deferred.failed&&deferred.passes==0,
            "missing co-op ledger must not consume ticket during loading");
    }
    Require(deferred.TakeAuthorized(true,deferredSerial,deferredTier)&&deferredTier==2&&deferred.passes==1,
        "later verified authority may use original ticket once");
    deferred.Complete(false);
    Require(!deferred.TakeAuthorized(true,deferredSerial,deferredTier),"ambiguous native mutation is terminal");
    deferred.Reset(true);
    Require(!deferred.TakeAuthorized(true,deferredSerial,deferredTier),"reconnect without new authority cannot retry");
    Require(!abyss_opening::CurrentLocalActor(false,0x1000,0x1000)&&
        !abyss_opening::CurrentLocalActor(true,0x1000,0x2000)&&
        abyss_opening::CurrentLocalActor(true,0x1000,0x1000),
        "foreign or unreadable PGD cannot admit local inventory");
    std::printf("{\"status\":\"PASS\",\"checks\":%u,\"tiers\":65,\"originalCarryPreserved\":true,\"nativeConstructAndSlotReadback\":true,\"positiveQuantityCalls\":0,\"gameLaunched\":false}\n",checks);
    return 0;
}catch(const std::exception& e){std::printf("{\"status\":\"FAIL\",\"checks\":%u,\"error\":\"%s\"}\n",checks,e.what());return 1;}}
