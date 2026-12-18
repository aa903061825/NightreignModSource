// UI sounds from the game's own menu bank. The game posts every sound through the
// exported AK::SoundEngine::PostEvent(ID); its menu sounds share one game object.
// The cursor/decide/back events are learned from what the native expedition list
// itself plays, then replayed for our screen. While our screen owns input, the
// learned cursor event and anything on the menu object are dropped so the list
// behind it stays silent.
#pragma once
#include <Windows.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>
#include "MinHook.h"

namespace abyss_sound {
using PostEventFn=std::uint32_t(*)(std::uint32_t,std::uint64_t,std::uint32_t,void*,void*,std::uint32_t,void*,std::uint32_t);
inline constexpr char kPostEventExport[]=
    "?PostEvent@SoundEngine@AK@@YAKK_KKP6AXW4AkCallbackType@@PEAUAkCallbackInfo@@@ZPEAXKPEAUAkExternalSourceInfo@@K@Z";
using RegisterFn=std::uint32_t(*)(std::uint64_t,const char*);
using ActiveFn=bool(*)(std::uint64_t);
inline constexpr char kRegisterExport[]="?RegisterGameObj@SoundEngine@AK@@YA?AW4AKRESULT@@_KPEBD@Z";
inline constexpr char kActiveExport[]="?GetIsGameObjectActive@Query@SoundEngine@AK@@YA_N_K@Z";
using ListenersFn=std::uint32_t(*)(std::uint64_t,std::uint64_t*,std::uint32_t&);
using ListenerPosFn=std::uint32_t(*)(std::uint64_t,float*);
using SetPosFn=std::uint32_t(*)(std::uint64_t,const float*);
using SetListenersFn=std::uint32_t(*)(std::uint64_t,const std::uint64_t*,std::uint32_t);
inline constexpr char kListenersExport[]="?GetListeners@Query@SoundEngine@AK@@YA?AW4AKRESULT@@_KPEA_KAEAK@Z";
inline constexpr char kListenerPosExport[]="?GetListenerPosition@Query@SoundEngine@AK@@YA?AW4AKRESULT@@_KAEAVAkTransform@@@Z";
inline constexpr char kSetPosExport[]="?SetPosition@SoundEngine@AK@@YA?AW4AKRESULT@@_KAEBVAkTransform@@@Z";
inline constexpr char kSetListenersExport[]="?SetListeners@SoundEngine@AK@@YA?AW4AKRESULT@@_KPEB_KK@Z";
// The game's menu sounds, resolved in cs_main.bnk (frontend family): Play_f000000000 cursor, Play_f000000100 decide,
// Play_f000001010 back. The first ini defaults 70534832/70534833 are WwiseSilence events the game posts beside them.
inline constexpr std::uint32_t kMenuCursor=2124782976u,kMenuDecide=2225595785u,kMenuBack=4231856760u;
inline constexpr std::uint64_t kOwnObject=0xE1DE4E52AB550001ull;   // our UI emitter, registered on first use
enum class Kind:std::uint8_t {Cursor,Decide,Back,Count};
inline const char* KindName(Kind k){return k==Kind::Cursor?"cursor":k==Kind::Decide?"decide":"back";}
using LogFn=void(*)(const char*,...);

class Runtime {
public:
    std::atomic<std::uint64_t> muted{0},played{0};
    bool Ready()const{return original_!=nullptr;}

    std::uint32_t From(std::uint32_t id,std::uint64_t object,std::uint32_t flags,void* callback,void* cookie,
                       std::uint32_t externals,void* sources,std::uint32_t playing){
        if(observe_.load(std::memory_order_relaxed)){
            const std::uint32_t slot=head_.fetch_add(1,std::memory_order_relaxed)%kRing;
            ring_[slot].at.store(0,std::memory_order_relaxed);
            ring_[slot].id.store(id,std::memory_order_relaxed);
            ring_[slot].object.store(object,std::memory_order_relaxed);
            ring_[slot].at.store(GetTickCount64(),std::memory_order_release);
        }
        // Any native menu cursor / decide sound names the live menu object. Learning it only at the
        // expedition list left it stale (or unset) after a map load: the 命运轮盘 at the last-day
        // merchant played nothing. The shop's own sounds refresh it right before the panel opens.
        if(object&&id&&(id==cursorId_.load(std::memory_order_relaxed)||id==decideId_.load(std::memory_order_relaxed)))
            object_.store(object,std::memory_order_relaxed);
        if(muting_.load(std::memory_order_relaxed)){
            const std::uint64_t menu=object_.load(std::memory_order_relaxed);
            if((menu&&object==menu)||id==cursorId_.load(std::memory_order_relaxed)){
                muted.fetch_add(1,std::memory_order_relaxed);return 0;
            }
        }
        return original_(id,object,flags,callback,cookie,externals,sources,playing);
    }

    bool Install(const std::wstring& ini,LogFn log){
        log_=log;ini_=ini;
        HMODULE game=GetModuleHandleW(nullptr);
        void* target=game?reinterpret_cast<void*>(GetProcAddress(game,kPostEventExport)):nullptr;
        if(!target){if(log_)log_("ABYSS_UI_SOUND|ready=0|reason=no_PostEvent_export");return false;}
        if(MH_CreateHook(target,reinterpret_cast<void*>(&Hook),reinterpret_cast<void**>(&original_))!=MH_OK||
           MH_EnableHook(target)!=MH_OK){original_=nullptr;if(log_)log_("ABYSS_UI_SOUND|ready=0|reason=hook");return false;}
        for(int k=0;k<int(Kind::Count);++k){
            wchar_t key[16];swprintf_s(key,L"%hs_id",KindName(Kind(k)));
            ids_[k]=GetPrivateProfileIntW(L"Sound",key,0,ini_.c_str());
        }
        // Learned ids (timing around list moves) often caught other sounds: creatures, map ambience, silence.
        // The resolved ones are used unless the ini asks for its own (custom_ids=1).
        if(!GetPrivateProfileIntW(L"Sound",L"custom_ids",0,ini_.c_str())){
            ids_[int(Kind::Cursor)]=kMenuCursor;ids_[int(Kind::Decide)]=kMenuDecide;ids_[int(Kind::Back)]=kMenuBack;fixed_=true;
        }
        register_=reinterpret_cast<RegisterFn>(GetProcAddress(game,kRegisterExport));
        active_=reinterpret_cast<ActiveFn>(GetProcAddress(game,kActiveExport));
        listeners_=reinterpret_cast<ListenersFn>(GetProcAddress(game,kListenersExport));
        listenerPos_=reinterpret_cast<ListenerPosFn>(GetProcAddress(game,kListenerPosExport));
        setPos_=reinterpret_cast<SetPosFn>(GetProcAddress(game,kSetPosExport));
        setListeners_=reinterpret_cast<SetListenersFn>(GetProcAddress(game,kSetListenersExport));
        cursorId_=ids_[int(Kind::Cursor)];decideId_=ids_[int(Kind::Decide)];
        traceLeft_=GetPrivateProfileIntW(L"Sound",L"trace_lines",300,ini_.c_str());
        if(log_)log_("ABYSS_UI_SOUND|ready=1|cursor=%u|decide=%u|back=%u|source=%s|trace=%d",ids_[0],ids_[1],ids_[2],fixed_?"resolved":"ini",traceLeft_);
        return true;
    }

    // Render thread, once per frame. `listing`: the native list is the screen (our UI
    // closed); `moved`: its selection changed this frame; `mute`: our screen is on top.
    void Frame(bool listing,bool moved,bool mute){
        const ULONGLONG now=GetTickCount64();
        if(listing&&!listing_)lastMove_=now;
        listing_=listing;
        if(listing&&moved){if(!pendingMove_)pendingMove_=now;lastMove_=now;}
        // The list posts its cursor sound in the same game update as the move, a frame or
        // two either side of when the present sees the new selection.
        if(pendingMove_&&now-pendingMove_>=kAfter){Score(pendingMove_-kBefore,pendingMove_+kAfter,+1);pendingMove_=0;}
        else if(listing&&now-lastMove_>1500&&now-lastQuiet_>=250){Score(now-250,now,-1);lastQuiet_=now;}
        if(pendingLearn_!=Kind::Count&&now-learnAt_>=kAfter){Learn(pendingLearn_,learnAt_);pendingLearn_=Kind::Count;}
        observe_.store(listing||pendingMove_||pendingLearn_!=Kind::Count,std::memory_order_relaxed);
        muting_.store(mute,std::memory_order_relaxed);
        Trace(now);
    }
    // The native list confirmed our row (decide) or closed without a departure (back).
    void NativeConfirmed(){Arm(Kind::Decide);}
    void NativeClosed(){Arm(Kind::Back);}

    void Play(Kind kind){
        if(!original_)return;
        std::uint32_t id=ids_[int(kind)];
        if(!id)id=ids_[int(Kind::Cursor)];
        // The menu's objects come and go with its rows (a cursor sound is posted on a new one almost every
        // time), so a learned object is used only while Wwise still has it; otherwise our own object.
        std::uint64_t object=object_.load(std::memory_order_relaxed);
        if(object&&active_&&active_(object))Borrow(object);
        else object=Own();
        if(!id||!object)return;
        // The trampoline bypasses our mute: this is our own screen's sound.
        original_(id,object,0,nullptr,nullptr,0,nullptr,0);
        played.fetch_add(1,std::memory_order_relaxed);
    }
private:
    static constexpr std::uint32_t kRing=64;
    static constexpr ULONGLONG kBefore=150,kAfter=200;
    struct Slot {std::atomic<std::uint32_t> id{0};std::atomic<std::uint64_t> object{0};std::atomic<ULONGLONG> at{0};};
    struct Event {std::uint32_t id=0;std::uint64_t object=0;ULONGLONG at=0;};
    struct Candidate {std::uint32_t id=0;std::uint64_t object=0;int score=0;};
    std::array<Slot,kRing> ring_{};
    std::atomic<std::uint32_t> head_{0},cursorId_{0},decideId_{0};
    std::atomic<bool> observe_{false},muting_{false};
    std::atomic<std::uint64_t> object_{0};
    PostEventFn original_=nullptr;
    RegisterFn register_=nullptr;
    ActiveFn active_=nullptr;
    ListenersFn listeners_=nullptr;ListenerPosFn listenerPos_=nullptr;SetPosFn setPos_=nullptr;SetListenersFn setListeners_=nullptr;
    std::uint64_t listener_=0;
    bool owned_=false,ownTried_=false,placeLogged_=false,fixed_=false;
    std::uint64_t Own(){
        if(!ownTried_&&register_){
            ownTried_=true;
            const std::uint32_t r=register_(kOwnObject,"EldenNR_AbyssUI");
            owned_=r==1;   // AK_Success
            if(log_)log_("ABYSS_UI_SOUND_OBJECT|own=%llx|result=%u",static_cast<unsigned long long>(kOwnObject),r);
        }
        if(owned_)Place();
        return owned_?kOwnObject:0;
    }
    // The menu sounds attenuate with distance: our object stands where the listener is, on the listener the
    // game gives new objects, or else the one a live menu object was heard by.
    void Place(){
        std::uint64_t ids[4]{};std::uint32_t n=4;std::uint64_t l=0;
        if(listeners_&&listeners_(kOwnObject,ids,n)==1&&n)l=ids[0];
        else if(listener_&&setListeners_&&setListeners_(kOwnObject,&listener_,1)==1)l=listener_;
        alignas(16) float t[16]{};   // AkTransform: position, front, top
        const bool placed=l&&listenerPos_&&setPos_&&listenerPos_(l,t)==1&&setPos_(kOwnObject,t)==1;
        if(!placeLogged_&&log_){placeLogged_=true;
            log_("ABYSS_UI_SOUND_PLACE|listener=%llx|own_listeners=%u|placed=%u|pos=%.1f,%.1f,%.1f",static_cast<unsigned long long>(l),n,unsigned(placed),t[0],t[1],t[2]);}
    }
    void Borrow(std::uint64_t object){
        std::uint64_t ids[4]{};std::uint32_t n=4;
        if(listeners_&&listeners_(object,ids,n)==1&&n)listener_=ids[0];
    }
    std::uint32_t ids_[int(Kind::Count)]{};
    std::array<Candidate,16> candidates_{};
    bool listing_=false;
    ULONGLONG pendingMove_=0,lastMove_=0,lastQuiet_=0,learnAt_=0;
    std::uint32_t tracedHead_=0;
    Kind pendingLearn_=Kind::Count;
    int traceLeft_=0;
    std::wstring ini_;LogFn log_=nullptr;
    static std::uint32_t Hook(std::uint32_t,std::uint64_t,std::uint32_t,void*,void*,std::uint32_t,void*,std::uint32_t);

    template<class F> void Each(ULONGLONG from,ULONGLONG to,F f){
        for(auto& s:ring_){
            const ULONGLONG at=s.at.load(std::memory_order_acquire);
            if(!at||at<from||at>to)continue;
            f(Event{s.id.load(std::memory_order_relaxed),s.object.load(std::memory_order_relaxed),at});
        }
    }
    void Arm(Kind kind){pendingLearn_=kind;learnAt_=GetTickCount64();observe_.store(true,std::memory_order_relaxed);}
    // Closest non-cursor event to the confirm/close, preferring the menu object.
    void Learn(Kind kind,ULONGLONG at){
        const std::uint64_t menu=object_.load(std::memory_order_relaxed);
        Event best{};ULONGLONG bestGap=~0ull;bool bestMenu=false;
        Each(at-400,at+kAfter,[&](const Event& e){
            if(e.id==ids_[int(Kind::Cursor)]||(kind==Kind::Back&&e.id==ids_[int(Kind::Decide)]))return;
            const bool onMenu=menu&&e.object==menu;
            const ULONGLONG gap=e.at>at?e.at-at:at-e.at;
            if((onMenu&&!bestMenu)||(onMenu==bestMenu&&gap<bestGap)){best=e;bestGap=gap;bestMenu=onMenu;}
        });
        if(!best.id||best.id==ids_[int(kind)])return;
        if(!menu)object_.store(best.object,std::memory_order_relaxed);
        Store(kind,best.id);
    }
    // Event IDs posted around native cursor moves gain a point; IDs heard while the
    // list sits still lose one, so ambience never wins.
    void Score(ULONGLONG from,ULONGLONG to,int delta){
        std::array<Event,16> seen{};std::size_t count=0;
        Each(from,to,[&](const Event& e){
            for(std::size_t i=0;i<count;++i)if(seen[i].id==e.id){seen[i].object=e.object;return;}
            if(count<seen.size())seen[count++]=e;
        });
        for(std::size_t i=0;i<count;++i){
            const auto& e=seen[i];
            // A known cursor ID only refreshes the menu object for this session.
            if(delta>0&&e.id==ids_[int(Kind::Cursor)]){object_.store(e.object,std::memory_order_relaxed);continue;}
            Candidate* slot=nullptr;
            for(auto& k:candidates_)if(k.id==e.id){slot=&k;break;}
            if(!slot){if(delta<0)continue;for(auto& k:candidates_)if(!slot||k.score<slot->score)slot=&k;*slot={e.id,e.object,0};}
            slot->score+=delta;slot->object=e.object;
            if(slot->score>=3){
                object_.store(slot->object,std::memory_order_relaxed);
                if(!fixed_)cursorId_.store(slot->id,std::memory_order_relaxed);
                Store(Kind::Cursor,slot->id);
                candidates_={};
                return;
            }
        }
    }
    void Store(Kind kind,std::uint32_t id){
        if(fixed_)return;
        ids_[int(kind)]=id;
        if(kind==Kind::Decide)decideId_.store(id,std::memory_order_relaxed);
        wchar_t key[16],value[16];swprintf_s(key,L"%hs_id",KindName(kind));swprintf_s(value,L"%u",id);
        WritePrivateProfileStringW(L"Sound",key,value,ini_.c_str());
        if(log_)log_("ABYSS_UI_SOUND_LEARN|kind=%s|id=%u|object=%llu",KindName(kind),id,
                     static_cast<unsigned long long>(object_.load(std::memory_order_relaxed)));
    }
    // Bounded log of what the game posted while we watched, for picking IDs by hand.
    void Trace(ULONGLONG now){
        const std::uint32_t head=head_.load(std::memory_order_acquire);
        if(traceLeft_<=0||!log_){tracedHead_=head;return;}
        if(head-tracedHead_>kRing)tracedHead_=head-kRing;
        for(;tracedHead_!=head&&traceLeft_>0;++tracedHead_){
            const auto& s=ring_[tracedHead_%kRing];
            const ULONGLONG at=s.at.load(std::memory_order_acquire);
            if(!at||at>now)break; // still being written; next frame
            --traceLeft_;
            log_("ABYSS_UI_SOUND_SEEN|id=%u|object=%llu|t=%llu|listing=%u",s.id.load(std::memory_order_relaxed),
                 static_cast<unsigned long long>(s.object.load(std::memory_order_relaxed)),static_cast<unsigned long long>(at),unsigned(listing_));
        }
    }
};
inline Runtime runtime;
inline std::uint32_t Runtime::Hook(std::uint32_t id,std::uint64_t object,std::uint32_t flags,void* callback,void* cookie,
                                   std::uint32_t externals,void* sources,std::uint32_t playing){
    return runtime.From(id,object,flags,callback,cookie,externals,sources,playing);
}
} // namespace abyss_sound
