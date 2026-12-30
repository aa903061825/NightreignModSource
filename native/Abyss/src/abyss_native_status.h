// Deep Night presentation for the reserved entrance. The list row and the detail use
// the game's own ChaosMatch frames (wide row field, rank emblem, gauge and points);
// only the four rank values and the emblem image are 永夜's. No PARAM or flag writes.
#pragma once
#include "abyss_native_entry.h"
#include "abyss_rank.h"
#include "deep_night.h"
#include <cstdio>

namespace abyss_status_contract {
// 9EF20A asks the model getter for the hovered row and loads 02_221_ChaosMatch_Status
// when its ID is 100. 8DB570 binds a list row (frame 16 for ID 100, BossIcon hidden); its four
// state clips (BG/BossBG/SubCursor/Cursor) get their frame through 792620 at 8DB633..8DB657.
// Our 02_200_matching.gfx adds frame 17 (永夜 field MENU_MenuIcon_7800102) to those clips.
// 8DAF40 answers the detail's data keys; 13100..13104 are the ChaosMatch rank keys.
inline constexpr std::uint32_t statusGetterCallerRva=0x9EF20D;
inline constexpr std::uint32_t rowBindRva=0x8DB570,rowFrameRva=0x792620;
inline constexpr std::uint32_t rowFrameCallers[]={0x8DB638,0x8DB643,0x8DB651,0x8DB65C};
inline constexpr int deepNightRowFrame=16,eternalRowFrame=17,curseRowFrame=18;   // 18: 深渊 (MENU_MenuIcon_7800142)
inline constexpr std::uint32_t providerRva=0x8DAF40,valueRva=0x8FBCF0,dashRva=0x82B530;
// 9EF288 sets the ChaosMatch sub-layout through 9FF990(dialog+0x2010,..), then 9EF294 marks the
// target Deep Night; 9EF30C is the next getter call (detail bind) of the same function.
inline constexpr std::uint32_t statusLayoutRva=0x9FF990,markSiteRva=0x9EF28D,afterStatusCallerRva=0x9EF30F;
inline constexpr std::uint32_t statusWidgetOffset=0x2010;
inline constexpr int keyGauge=13100,keyPoints=13101,keyNext=13102,keyEmblem=13103,keyMaxRate=13104;
inline constexpr unsigned firstEmblemId=7800110; // Ⅰ..Ⅹ, SB_EternalNight_v11r12
inline constexpr unsigned firstCurseEmblemId=7800150,lastCurseLevel=73; // 深渊 0..29 SB_Shenyuan_r3, 30..73 SB_Shenyuan_r4
inline constexpr abyss_menu_contract::Signature signatures[]={
{0x9EF20Au,16u,{0xff,0x50,0x28,0xc7,0x44,0x24,0x28,0x0b,0x00,0x00,0x00,0xc6,0x44,0x24,0x2c,0x02}},
{0x9EF22Eu,8u,{0x83,0x78,0x10,0x64,0x75,0x69,0x48,0x8d}},
{0x8DB570u,32u,{0x48,0x89,0x5c,0x24,0x18,0x48,0x89,0x54,0x24,0x10,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x8d,0xac,0x24,0xb0,0xfe,0xff,0xff,0x48,0x81,0xec}},
{0x8DB611u,16u,{0x83,0x7e,0x10,0x64,0x75,0x07,0xbb,0x10,0x00,0x00,0x00,0xeb,0x0c,0xb8,0x0b,0x00}},
{0x8DB62Au,50u,{0x8b,0xd3,0x48,0x8d,0x8d,0x08,0x01,0x00,0x00,0xe8,0xe8,0x6f,0xeb,0xff,0x8b,0xd3,0x48,0x8d,0x4d,0xe8,0xe8,0xdd,0x6f,0xeb,0xff,
 0x8b,0xd3,0x48,0x8d,0x8d,0xa8,0x00,0x00,0x00,0xe8,0xcf,0x6f,0xeb,0xff,0x8b,0xd3,0x48,0x8d,0x4d,0x48,0xe8,0xc4,0x6f,0xeb,0xff}},
{0x792620u,16u,{0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0x09,0x8b,0xfa,0x48}},
{0x8DAF40u,32u,{0x48,0x89,0x54,0x24,0x10,0x55,0x53,0x56,0x57,0x41,0x54,0x41,0x56,0x41,0x57,0x48,0x8d,0x6c,0x24,0xc0,0x48,0x81,0xec,0x40,0x01,0x00,0x00,0x45,0x8b,0xf0,0x48,0x8b}},
{0x8DAF79u,16u,{0x41,0x8d,0x80,0x38,0xcd,0xff,0xff,0x83,0xf8,0x68,0x0f,0x87,0x10,0x05,0x00,0x00}},
{0x8DB33Cu,16u,{0x48,0x8b,0x0d,0x65,0x93,0x32,0x03,0x48,0x85,0xc9,0x0f,0x84,0x3d,0x01,0x00,0x00}},
{0x8DB3D3u,16u,{0x41,0xb8,0x10,0x27,0x00,0x00,0xe9,0xf7,0xfc,0xff,0xff,0x48,0x8b,0x0d,0xc3,0x92}},
{0x8FBCF0u,32u,{0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x4c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0x89,0x11,0x33,0xff,0x48,0x89,0x79,0x08,0x44,0x89,0x41,0x10,0xc7,0x41}},
{0x82B530u,5u,{0xe9,0x28,0x9d,0x64,0x06}},
{0x9FF990u,12u,{0x48,0x81,0xc1,0xe0,0x00,0x00,0x00,0xe9,0x14,0x6b,0x08,0x00}},
{0x9EF28Du,16u,{0x48,0x8b,0x86,0xc0,0x0f,0x00,0x00,0xc6,0x80,0xc5,0x01,0x00,0x00,0x01,0xeb,0x67}},
{0x9EF304u,16u,{0x48,0x8b,0x03,0x8b,0xd7,0x48,0x8b,0xcb,0xff,0x50,0x28,0x48,0x8b,0xd0,0x48,0x8d}},
};
}

namespace abyss_status {
using abyss_menu::Address;
using abyss_entry::Row;
struct Values {int gauge=0,points=0,next=abyss_rank::kPointsPerLevel;unsigned emblem=abyss_status_contract::firstEmblemId;};
// Same tiers as the settings screen: Ⅰ..Ⅸ by 10000 points, Ⅹ (永夜漫步者) at 99999.
inline Values Compute(std::uint64_t points,bool walker){
    Values v{};
    const int tier=abyss_rank::Tier(points,walker),level=abyss_rank::Level(points);
    v.emblem=abyss_status_contract::firstEmblemId+unsigned(std::clamp(tier,0,9));
    v.points=int(std::min<std::uint64_t>(points,99999));
    v.next=abyss_rank::LevelCeil(level);
    const int floor=abyss_rank::LevelFloor(level),span=std::max(1,v.next-floor);
    v.gauge=tier>=abyss_rank::kWalkerTier?10000:
        int(std::clamp<std::int64_t>((std::int64_t(std::min<std::uint64_t>(points,99999))-floor)*10000/span,0,10000));
    return v;
}
// 深渊's row: its best clear. Emblem = that 深渊 level; gauge = the way through it to the next level.
inline Values ComputeCurse(int best){
    Values v{};
    const int total=std::max(0,best),level=total/100;
    v.emblem=abyss_status_contract::firstCurseEmblemId+unsigned(std::clamp(level,0,int(abyss_status_contract::lastCurseLevel)));
    v.points=std::min(total,99999);v.next=(level+1)*100;v.gauge=(total%100)*100;
    return v;
}

class Runtime {
public:
    using RowBind=void(*)(const Row*,void*);
    using SetFrame=void(*)(void*,int);
    using Provider=void*(*)(const Row*,void*,int);
    using SetValue=void*(*)(void*,int,int,int);
    using Dash=void*(*)(void*,int);
    Address image=0;
    std::atomic<bool> enabled{false};
    std::atomic<std::uint64_t> points{0};
    std::atomic<bool> walker{false};
    std::atomic<unsigned> rows{0},values{0},rowFrames{0};
    std::atomic<bool> eternalRowFrame{false}; // our 02_200_matching.gfx (frame 17) is in the package
    std::atomic<bool> curseRowFrame{false};   // and its frame 18 (深渊)
    std::atomic<int> curseBest{-1};           // 深渊's best cleared total (-1 = none)
    // The party's chosen expedition is 永夜. It departs through 深夜's ID 100, so the
    // native chosen-row look lands on 深夜; while this is set it moves to our row.
    // Row bytes written by the list refresh (9EFC40-9EFE20) and read by 8DB570:
    // 0x21 ✓ (Selected), 0x22 Lock, 0x23 row Grayout (dim text), 0x24 BossIcon Grayout,
    // 0x27 New (shown only without ✓). The refresh greys 深夜 whenever another target is chosen.
    std::atomic<bool> partyEternal{false};
    std::atomic<bool> partyCurse{false};   // the chosen row is 深渊 (3001), not 永夜: only that row takes the ✓
    std::atomic<unsigned> checksMoved{0};
    static constexpr std::size_t kSelectedMark=0x21,kLockMark=0x22,kGrayout=0x23,kIconGrayout=0x24,kNewMark=0x27;
    bool Enabled()const{return enabled.load(std::memory_order_acquire);}
    void Publish(std::uint64_t p,bool w,int best=-1){points.store(p,std::memory_order_relaxed);walker.store(w,std::memory_order_relaxed);curseBest.store(best,std::memory_order_relaxed);}

    void RowFrom(const Row* row,void* widget){
        Row copy{};
        if(!Enabled()||!abyss_menu::ReadProcess(nullptr,reinterpret_cast<Address>(row),&copy,sizeof copy)){rowBind_(row,widget);return;}
        const bool party=partyEternal.load(std::memory_order_relaxed);
        if(!party)chosenLook_.store(0,std::memory_order_relaxed);
        if(!abyss_entry::Custom(abyss_entry::Id(copy))){
            if(party&&abyss_entry::Id(copy)==100&&copy.bytes[kSelectedMark]){
                chosenLook_.store(kChosenKnown|copy.bytes[kLockMark]|copy.bytes[kGrayout]<<8|copy.bytes[kIconGrayout]<<16,std::memory_order_relaxed);
                Row plain=copy;plain.bytes[kSelectedMark]=plain.bytes[kLockMark]=plain.bytes[kNewMark]=0;plain.bytes[kGrayout]=1;
                rowBind_(&plain,widget);
                checksMoved.fetch_add(1,std::memory_order_relaxed);return;
            }
            rowBind_(row,widget);return;
        }
        // The binder takes the Deep Night branch (wide field, BossIcon hidden) and reads the row
        // only during this call; SetFrameFrom moves the four state clips on to our frame 17.
        Row shadow=copy;abyss_entry::SetId(shadow,100);
        // 深夜's chosen look as the game gave it (it binds first), else the plain chosen look; the other custom row keeps its own
        if(party&&(abyss_entry::Id(copy)==abyss_menu::kCurseMenuId)==partyCurse.load(std::memory_order_relaxed)){
            const unsigned look=chosenLook_.load(std::memory_order_relaxed);
            shadow.bytes[kSelectedMark]=1;
            if(look&kChosenKnown)shadow.bytes[kLockMark]=look&0xff;
            shadow.bytes[kGrayout]=look>>8&0xff;shadow.bytes[kIconGrayout]=look>>16&0xff;
        }
        bindingCurse_=abyss_entry::Id(copy)==abyss_menu::kCurseMenuId;
        bindingRow_=true;rowBind_(&shadow,widget);bindingRow_=false;bindingCurse_=false;
        rows.fetch_add(1,std::memory_order_relaxed);
    }
    void SetFrameFrom(void* clip,int frame,Address caller){
        using namespace abyss_status_contract;
        const int ours=!bindingRow_||frame!=deepNightRowFrame?0:
            bindingCurse_&&curseRowFrame.load(std::memory_order_relaxed)?curseRowFrame_:
            eternalRowFrame.load(std::memory_order_relaxed)?eternalRowFrame_:0;
        if(ours)for(const auto rva:rowFrameCallers)if(caller==image+rva){frame=ours;rowFrames.fetch_add(1,std::memory_order_relaxed);break;}
        setFrame_(clip,frame);
    }
    void* ProviderFrom(const Row* row,void* out,int key){
        using namespace abyss_status_contract;
        if(!Enabled()||key<keyGauge||key>keyMaxRate)return provider_(row,out,key);
        Row copy{};
        if(!abyss_menu::ReadProcess(nullptr,reinterpret_cast<Address>(row),&copy,sizeof copy)||
           !abyss_entry::Custom(abyss_entry::Id(copy)))return provider_(row,out,key);
        if(key==keyMaxRate)return dash_(out,key);
        const Values v=abyss_entry::Id(copy)==abyss_menu::kCurseMenuId?ComputeCurse(curseBest.load(std::memory_order_relaxed)):
            Compute(points.load(std::memory_order_relaxed),walker.load(std::memory_order_relaxed));
        const int value=key==keyGauge?v.gauge:key==keyPoints?v.points:key==keyNext?v.next:int(v.emblem);
        values.fetch_add(1,std::memory_order_relaxed);
        return setValue_(out,key,value,-1);
    }
    // Our row took the ChaosMatch branch: remember the dialog so its Deep Night mark is cleared.
    void* StatusLayoutFrom(void* widget,void* layout,Address caller){
        void* result=statusLayout_(widget,layout);
        if(Enabled()&&caller==image+abyss_status_contract::markSiteRva&&
           abyss_entry::runtime.statusShadowed.load(std::memory_order_acquire))
            abyss_entry::runtime.statusMarkOwner.store(reinterpret_cast<Address>(widget)-abyss_status_contract::statusWidgetOffset,std::memory_order_release);
        return result;
    }
    bool Install(Address base,abyss_deepnight::LogFn log);
private:
    using StatusLayout=void*(*)(void*,void*);
    StatusLayout statusLayout_=nullptr;
    static constexpr int eternalRowFrame_=abyss_status_contract::eternalRowFrame,curseRowFrame_=abyss_status_contract::curseRowFrame;
    RowBind rowBind_=nullptr;SetFrame setFrame_=nullptr;Provider provider_=nullptr;
    SetValue setValue_=nullptr;Dash dash_=nullptr;
    static inline thread_local bool bindingRow_=false,bindingCurse_=false;
    static constexpr unsigned kChosenKnown=1u<<24;
    std::atomic<unsigned> chosenLook_{0}; // 深夜's Lock | Grayout<<8 | IconGrayout<<16 while it carried the ✓
};
inline Runtime runtime;
__declspec(noinline) inline void HookRowBind(const Row* row,void* widget){runtime.RowFrom(row,widget);}
__declspec(noinline) inline void HookSetFrame(void* clip,int frame){
    runtime.SetFrameFrom(clip,frame,reinterpret_cast<Address>(_ReturnAddress()));
}
__declspec(noinline) inline void* HookProvider(const Row* row,void* out,int key){return runtime.ProviderFrom(row,out,key);}
__declspec(noinline) inline void* HookStatusLayout(void* widget,void* layout){
    return runtime.StatusLayoutFrom(widget,layout,reinterpret_cast<Address>(_ReturnAddress()));
}

inline bool Runtime::Install(Address base,abyss_deepnight::LogFn log){
    using namespace abyss_status_contract;
    if(Enabled())return image==base;
    if(!abyss_entry::runtime.Enabled()||abyss_entry::runtime.image!=base)return false;
    for(const auto& sig:signatures){
        std::array<unsigned char,64> current{};
        if(sig.size>current.size()||sig.rva>abyss_menu_contract::gameImageSize-sig.size||
           !abyss_menu::ReadProcess(nullptr,base+sig.rva,current.data(),sig.size)||
           std::memcmp(current.data(),sig.bytes.data(),sig.size)){
            if(log)log("ABYSS_NATIVE_STATUS_REJECT|signature=%06X|native_preserved=1",sig.rva);
            return false;
        }
    }
    image=base;
    setValue_=reinterpret_cast<SetValue>(base+valueRva);
    dash_=reinterpret_cast<Dash>(base+dashRva);
    struct Hook {std::uint32_t rva;void* detour;void** original;};
    const Hook hooks[]={
        {rowBindRva,reinterpret_cast<void*>(HookRowBind),reinterpret_cast<void**>(&rowBind_)},
        {rowFrameRva,reinterpret_cast<void*>(HookSetFrame),reinterpret_cast<void**>(&setFrame_)},
        {providerRva,reinterpret_cast<void*>(HookProvider),reinterpret_cast<void**>(&provider_)},
        {statusLayoutRva,reinterpret_cast<void*>(HookStatusLayout),reinterpret_cast<void**>(&statusLayout_)}};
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
        if(log)log("ABYSS_NATIVE_STATUS_REJECT|reason=hook|native_preserved=1");
        return false;
    }
    // The hovered-row status selection is the only extra getter caller shadowed to 100.
    abyss_entry::runtime.afterStatusCaller.store(base+afterStatusCallerRva,std::memory_order_release);
    abyss_entry::runtime.statusCaller.store(base+statusGetterCallerRva,std::memory_order_release);
    enabled.store(true,std::memory_order_release);
    if(log)log("ABYSS_NATIVE_STATUS_INSTALL|status=02_221_ChaosMatch_Status|row_frame=%d|row_icon=hidden|keys=13100-13104|emblems=%u-%u|deep_night_mark=cleared_after_9EF294",
        eternalRowFrame.load()?eternalRowFrame_:deepNightRowFrame,firstEmblemId,firstEmblemId+9);
    return true;
}
} // namespace abyss_status
