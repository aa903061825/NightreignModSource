// Opening-only inventory policy. No game pointers, timers, quantity writes or
// reward factory calls; the native callback and offline fixture use this code.
#pragma once
#include "abyss_opening_abi.h"
#include <algorithm>
namespace abyss_opening {
// A departure owns one stable serial, but may initialize several inventory
// generations before play starts. N is a published flag bank, not a generation
// counter: the temporary zero bank during map loading must not retire receipts.
struct Ticket {
    std::uint64_t serial=0;
    std::uint32_t authorityToken=0;
    unsigned stable=0,passes=0,outsideStable=0,hubStable=0;
    int candidateTier=0,tier=0;
    bool candidateMode=false,mode=false,known=false,used=false,intent=false;
    bool sawOutside=false,waitForOff=false,inFlight=false,sealed=false,failed=false,retired=false;
    void Reset(bool requireOff){
        ++serial;authorityToken=0;known=used=inFlight=sealed=failed=retired=false;
        stable=passes=outsideStable=hubStable=0;sawOutside=false;waitForOff=requireOff;
    }
    // Called only after fresh session/owner validation, never from saved flags alone.
    bool BindSession(std::uint32_t token,int level){
        if(!token||level<0||level>64)return false;
        if(authorityToken==token){intent=true;return known&&mode&&!retired&&!failed;}
        if(inFlight)return false;
        Reset(false);authorityToken=token;known=mode=candidateMode=intent=true;
        tier=candidateTier=level;stable=3;return true;
    }
    void Observe(bool readable,bool networkMode,int networkTier,bool observationKnown,bool hub,bool departureIntent,bool finished=false) {
        if(inFlight)return; // Observe the next poll after the native transaction ends.
        intent=departureIntent||authorityToken!=0;
        if(observationKnown){
            if(hub){hubStable=std::min(2u,hubStable+1);outsideStable=0;
                if(sawOutside&&hubStable>=2)Reset(true);
            }else{hubStable=0;outsideStable=std::min(2u,outsideStable+1);
                if(outsideStable>=2){sawOutside=true;sealed=true;}
            }
        }
        if(finished&&(used||sawOutside)){sealed=true;retired=true;}
        // Explicit host cancellation in the hub is different from an unreadable
        // or briefly zero N bank while the committed departure is loading.
        if(used&&mode&&!sawOutside&&observationKnown&&hub&&!intent)Reset(true);
        // Once consumed, the exact tier/receipt survives N off/on and live edits.
        // Once outside, no late initializer or death can replenish a used seed.
        if(authorityToken||(used&&mode)||sealed||retired)return;
        if(!readable){stable=0;return;}
        if(networkTier<0||networkTier>64){stable=0;return;}
        if(stable&&candidateMode==networkMode&&candidateTier==networkTier)stable=std::min(3u,stable+1);
        else{candidateMode=networkMode;candidateTier=networkTier;stable=1;}
        if(stable<2)return;
        if(waitForOff){if(networkMode)return;waitForOff=false;}
        if(!known||mode!=networkMode){++serial;used=false;passes=0;failed=false;known=true;mode=networkMode;}
        if(!used)tier=networkMode?networkTier:0;
    }
    bool Take(std::uint64_t& outSerial,int& outTier){
        if(!known||waitForOff||sealed||retired||failed||inFlight||(mode&&!intent))return false;
        if(used&&!mode)return false;
        inFlight=true;used=true;++passes;outSerial=serial;outTier=mode?tier:0;return true;
    }
    bool TakeAuthorized(bool grantReady,std::uint64_t& outSerial,int& outTier){
        return grantReady&&Take(outSerial,outTier);
    }
    void Complete(bool success){inFlight=false;if(!success)failed=true;}
    bool ReceiptCurrent(std::uint64_t value)const{return known&&used&&!waitForOff&&!retired&&value==serial;}
};

struct LocalOriginalLease {
    std::uint32_t hostToken{},publishedToken{},remoteToken{};
    int committedTier{},networkTier{};
    bool sessionAllowed{},localHost{},ownerReadable{},sessionReadable{},networkReadable{},networkMode{},layersMatch{};
    bool patchApplied{},armingAttempted{},acceptedCurrentCommit{},client{},remotePending{},revoked{};
    bool Permits(std::uint32_t token,int tier) const {
        return token&&tier>=1&&hostToken==token&&publishedToken==token&&committedTier==tier&&networkTier==tier&&
            sessionAllowed&&localHost&&ownerReadable&&sessionReadable&&networkReadable&&networkMode&&layersMatch&&
            patchApplied&&armingAttempted&&acceptedCurrentCommit&&!client&&!remoteToken&&!remotePending&&!revoked;
    }
};

inline bool CurrentLocalActor(bool valid,std::uintptr_t localData,std::uintptr_t actorData){
    return valid&&localData&&actorData==localData;
}

struct LocalGrantProof {
    std::uint32_t token{};
    std::uint64_t serial{};
    std::uintptr_t inventory{};
    abyss_opening_abi::Receipt receipt{};
    bool Matches(std::uint32_t expectedToken,std::uint64_t expectedSerial) const {
        return token&&token==expectedToken&&serial==expectedSerial;
    }
};

// 黄金树恩惠 (accessory 1040) was the Lv1 opening reward previously; the opening now carries only
// the golden seed (Lv2+). The talisman path stays for receipts of older runs but never grants.
inline constexpr bool kOpeningTalisman=false;
inline constexpr int kOpeningSeedTier=2;

inline bool LiveOpeningObservation(bool readable,bool hub,bool confirmed,bool day1,bool day2,bool day3){
    return readable&&(hub||(confirmed&&(day1||day2||day3)));
}

// Inventory implements the exact native constructor, item getter and slot
// setters. The original carry function has ALREADY run, unchanged, before this.
template<class Inventory>
abyss_opening_abi::Receipt Populate(Inventory& inventory,int tier,bool firstPass=true,bool allowTalisman=true,bool allowSeed=true){
    using namespace abyss_opening_abi;
    Receipt result{};result.flags=NativeConsumed;result.tier=static_cast<unsigned>(std::max(0,tier));
    if(tier>0)result.flags|=abyss_opening_abi::AbyssMode;
    // Only our independent Goods ID is removable here. Native removal also
    // clears its equipped slot; never remove a real relic or real accessory.
    if(firstPass&&!inventory.RemoveOwnedSeed())return result;
    result.flags|=CleanupVerified;
    if(kOpeningTalisman&&tier>=1&&allowTalisman){
        result.flags|=TalismanAttempted;
        int index=inventory.Find(TalismanPacked);
        if(index==-1)index=inventory.Add(TalismanPacked,1,false,true,false);
        result.talismanIndex=index;
        if(index>=0&&inventory.Packed(index)==TalismanPacked&&inventory.Quantity(index)>0){
            result.talismanCount=inventory.Quantity(index);
            const int capacity=std::clamp(inventory.AccessoryCapacity(),0,4);
            int slot=-1;
            for(int n=0;n<capacity;++n){
                const int nativeSlot=0x15+n;
                const int equipped=inventory.SlotIndex(nativeSlot);
                if(equipped==index){slot=nativeSlot;break;}
            }
            if(slot<0){
                for(int n=0;n<capacity;++n){
                    const int nativeSlot=0x15+n;
                    if(inventory.SlotIndex(nativeSlot)<0){
                        inventory.EquipAccessory(nativeSlot,index);
                        if(inventory.SlotIndex(nativeSlot)==index)slot=nativeSlot;
                        break;
                    }
                }
            }
            result.talismanSlot=slot;
            // A full accessory rack leaves the native registered item in the
            // bag; it never displaces a relic or an already-equipped talisman.
            if(inventory.Packed(index)==TalismanPacked&&inventory.Quantity(index)>0)
                result.flags|=TalismanDelivered;
        }
    }
    if(tier>=kOpeningSeedTier&&allowSeed){
        result.flags|=SeedAttempted;
        int index=inventory.Find(SeedPacked);
        if(index==-1)index=inventory.Add(SeedPacked,1,true,true,true);
        result.seedIndex=index;
        if(index>=0&&inventory.Packed(index)==SeedPacked&&inventory.Quantity(index)==1){
            result.seedCount=1;
            int slot=-1;
            for(int n=0x20;n<=0x31;++n)if(inventory.SlotIndex(n)==index){slot=n;result.seedSlot=n;break;}
            if(slot<0)slot=inventory.EmptyUsableSlot();
            if(result.seedSlot<0&&slot>=0x20&&slot<=0x31&&inventory.SlotIndex(slot)<0){
                inventory.EquipUsable(slot,index);
                if(inventory.SlotIndex(slot)==index)result.seedSlot=slot;
            }
            // It remains a usable bag item when the quick rack is full.
            if(inventory.Packed(index)==SeedPacked&&inventory.Quantity(index)==1)
                result.flags|=SeedDelivered;
        }
    }
    return result;
}
// Read the live native inventory again, independently of the constructor's
// immediate result. This function has no write/constructor/removal operations.
template<class Inventory>
abyss_opening_abi::Receipt InspectReceipt(Inventory& inventory,abyss_opening_abi::Receipt result){
    using namespace abyss_opening_abi;
    result.flags&=~(SeedDelivered|TalismanDelivered);
    result.seedIndex=inventory.Find(SeedPacked);result.talismanIndex=inventory.Find(TalismanPacked);
    result.seedCount=result.seedIndex>=0?inventory.Quantity(result.seedIndex):0;
    result.talismanCount=result.talismanIndex>=0?inventory.Quantity(result.talismanIndex):0;
    result.seedSlot=result.talismanSlot=-1;
    if(result.seedIndex>=0){
        for(int n=0x20;n<=0x31;++n)if(inventory.SlotIndex(n)==result.seedIndex){result.seedSlot=n;break;}
        if((result.flags&SeedAttempted)&&result.seedCount==1&&inventory.Packed(result.seedIndex)==SeedPacked)result.flags|=SeedDelivered;
    }
    if(result.talismanIndex>=0){
        for(int n=0x15;n<=0x18;++n)if(inventory.SlotIndex(n)==result.talismanIndex){result.talismanSlot=n;break;}
        if((result.flags&TalismanAttempted)&&result.talismanCount>0&&inventory.Packed(result.talismanIndex)==TalismanPacked)result.flags|=TalismanDelivered;
    }
    return result;
}
inline bool CompleteReceipt(const abyss_opening_abi::Receipt& r,int tier){
    using namespace abyss_opening_abi;
    return (r.flags&CleanupVerified)&&(!kOpeningTalisman||tier<1||(r.flags&TalismanDelivered))&&(tier<kOpeningSeedTier||(r.flags&SeedDelivered));
}
} // namespace abyss_opening
