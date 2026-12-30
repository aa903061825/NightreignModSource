#pragma once
#include "../api/PackHost.h"
#include <cmath>
namespace pack_v1 {
constexpr U32 MaxPacks=16, MaxCards=1024, MaxQuests=32, MaxFonts=16;
struct Card {
    ENR_Affix v{};
    U32 owner{},record{};
    char name[160]{}, info[2048]{}, group[160]{}, level[64]{};
    U32 also[4]{};
};
struct Font { ENR_Font v{}; char file[1024]{}; };
struct Slot {
    ENR_Pack desc{};
    char key[64]{};
    Card* cards{};
    Font fonts[MaxFonts]{};
    U32 ids[MaxQuests]{};
    std::uint64_t fingerprint{};
};
inline Slot slots[MaxPacks]{};
inline SRWLOCK registration=SRWLOCK_INIT;
inline U32 used{}, cardTotal{};
inline std::atomic<U32> active{}, generation{}, lastHero{}, lastRun{}, rolls{};
inline thread_local U32 dispatchSlot{};
inline thread_local const ENR_Frame* dispatchFrame{};
inline U32 __cdecl Enabled(U32 id) noexcept {
    return id && id<=MaxPacks && (active.load(std::memory_order_acquire)&(1u<<(id-1))) ? 1u:0u;
}
inline U32 __cdecl Generation() noexcept {return generation.load(std::memory_order_acquire);}
inline void Disable(U32 index,const char* what,U32 code=0) noexcept {
    const U32 bit=1u<<index;
    if(active.fetch_and(~bit)&bit) {
        rolls.fetch_and(~bit);
        generation.fetch_add(1);
        Log("PACK_DISABLED|pack=%s|callback=%s|code=%08X",slots[index].key,what,code);
#ifdef NATIVE_SELFTEST
        printf("PACK_DISABLED|pack=%s|callback=%s|code=%08X\n",slots[index].key,what,code);
#endif
    }
}
// No registration lock is held across a callback. Never call the same callback recursively.
inline thread_local U32 calling[6]{};
enum Channel:U32 { Frame, Hit, Effect, Roll, Quest, Hp };
template<class F,class... Args>
__declspec(noinline) int Invoke(U32 index,Channel channel,const char* what,F fn,Args... args) noexcept {
    const U32 bit=1u<<index;
    if(!fn || !Enabled(index+1) || (calling[channel]&bit))return 0;
    int ret=-1; U32 error=0;
    calling[channel]|=bit;
    __try {ret=fn(slots[index].desc.user,args...);}
    __except(EXCEPTION_EXECUTE_HANDLER){error=GetExceptionCode();}
    calling[channel]&=~bit;
    if(ret<0 || error) { Disable(index,what,error);return -1; }
    return ret;
}
struct Index {
    static constexpr U32 N=2048;
    std::atomic<const Card*> buckets[N]{};
    static U32 Start(U32 id) noexcept { return (id*2654435761u)>>(32-11); }
    template<U32 ENR_Affix::*Field>
    const Card* Get(U32 id) const noexcept {
        for(U32 n=Start(id);;n=(n+1)&(N-1)) {
            const Card* p=buckets[n].load(std::memory_order_acquire);
            if(!p || p->v.*Field==id)return p;
        }
    }
    void Add(U32 id,Card* v) noexcept {
        U32 n=Start(id);while(buckets[n].load())n=(n+1)&(N-1);
        buckets[n].store(v,std::memory_order_release);
    }
};
inline Index byItem{},byEffect{},byFlag{};
inline const Card* Live(const Card* p) noexcept {return p&&Enabled(p->owner+1)?p:nullptr;}
inline const Card* Item(U32 id) noexcept {return active.load()?Live(byItem.Get<&ENR_Affix::item>(id)):nullptr;}
inline const Card* EffectOf(U32 id) noexcept {return active.load()?Live(byEffect.Get<&ENR_Affix::effect>(id)):nullptr;}
inline const Card* Flag(U32 id) noexcept {return generation.load() && id ? byFlag.Get<&ENR_Affix::flag>(id):nullptr;}
inline bool Training(U32 id) noexcept {
    const Card* p=EffectOf(id);
    return p && !(p->v.flags&ENR_HIDE_TRAINING);
}
inline bool Allowed(const Card& p,bool valid,U32 hero,bool compatible,bool owned,bool pending) noexcept {
    const auto& v=p.v;
    return valid && compatible && Enabled(p.owner+1) && !(v.flags&ENR_AUTO_ONLY)
        && (!v.heroes || (hero>=1 && hero<=10 && (v.heroes&(1u<<hero))))
        && ((v.flags&ENR_REPEAT)||(!owned&&!pending));
}
bool Remote(UP actor,U32 owner) noexcept;
bool KnownOption(U32 item) noexcept;
void Tick() noexcept;

// Before/after share one token per pack per invocation, even when another pack registers mid-hit.
struct Pair { U32 seen; std::uint64_t token[MaxPacks]; };
inline void Observe(Pair& pair,Channel channel,ENR_Event event) noexcept {
    U32 mask=event.phase==ENR_BEFORE?active.load():pair.seen;
    for(U32 k=0;mask;++k,mask>>=1)if((mask&1u)&&!(calling[channel]&(1u<<k))) {
        const auto& d=slots[k].desc;const auto fn=channel==Hit?d.hit:d.effect;
        if(!fn)continue;
        auto copy=event;
        if(event.phase==ENR_BEFORE){pair.seen|=1u<<k;pair.token[k]=0;}
        (void)Invoke(k,channel,channel==Hit?"hit":"effect",fn,&copy,&pair.token[k]);
    }
}
template<class Native>
__declspec(noinline) void HitCall(Native original,UP module,UP attacker,UP hit,bool a4,bool a5,bool a6) {
    Pair pair{}; ENR_Event event{sizeof event,ENR_BEFORE,0,0,module,attacker,hit,U32(a4),U32(a5),U32(a6),0};
    Observe(pair,Hit,event);
    __try {original(module,attacker,hit,a4,a5,a6);event.completed=1;}
    __finally {event.phase=ENR_AFTER;Observe(pair,Hit,event);}
}
inline thread_local Pair effects[32]{};
inline U32 BeginEffect(unsigned depth,UP actor,U32 effect,U8 opt) noexcept {
    if(!depth || depth>std::size(effects))return 0;
    auto& pair=effects[depth-1];pair.seen=0;
    Observe(pair,Effect,{sizeof(ENR_Event),ENR_BEFORE,0,effect,actor,0,0,0,0,0,opt});
    return pair.seen ? depth<<8 : 0u;
}
inline void EndEffect(U32 token,UP actor,U32 effect,U8 opt,U8 completed) noexcept {
    const U32 n=token>>8;
    if(n&&n<=std::size(effects))Observe(effects[n-1],Effect,{sizeof(ENR_Event),ENR_AFTER,completed,effect,actor,0,0,0,0,0,opt});
}
} // namespace pack_v1
