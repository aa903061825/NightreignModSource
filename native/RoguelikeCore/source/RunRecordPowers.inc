// Index tables once on the existing 250 ms relic tick. Only copy ids, never retain game pointers.
struct Card { U32 effect, goods; U8 tier; const char* name; U32 message{}; };
#include "RunRecordCards.generated.h"
// Runtime indexes are immutable after publication. The snapshot is a name and ABI fallback only.
inline constexpr U32 kMaxCards=8192;
inline Card byGoods[kMaxCards]{};
inline const Card* byEffect[kMaxCards]{};
inline std::atomic<U32> cardCount{};
inline const Card* Previous(U32 id) noexcept {
    auto p=std::lower_bound(std::begin(cards),std::end(cards),id,[](const Card& a,U32 e){return a.effect<e;});
    return p!=std::end(cards) && p->effect==id ? p : nullptr;
}
// Filled at registration before the corresponding slot is published.
inline Card externalCards[pack_v1::MaxCards]{};
inline const Card* ByEffect(U32 id) noexcept {
    if(pack_v1::Generation())if(const auto* p=pack_v1::byEffect.Get<&ENR_Affix::effect>(id))
        return pack_v1::Live(p)?&externalCards[p->record]:nullptr;
    const U32 n=cardCount.load(std::memory_order_acquire);
    if (!n) return Previous(id);
    if (id<byEffect[0]->effect || id>byEffect[n-1]->effect) return nullptr;
    auto p=std::lower_bound(byEffect,byEffect+n,id,[](const Card* a,U32 e){return a->effect<e;});
    return p!=byEffect+n && (*p)->effect==id ? *p : nullptr;
}
inline const Card* ByItem(U32 item) noexcept {
    if ((item>>28)!=4) return nullptr;
    const U32 id=item&0x0fffffffu, n=cardCount.load(std::memory_order_acquire);
    if(pack_v1::Generation())if(const auto* ext=pack_v1::byItem.Get<&ENR_Affix::item>(id))
        return pack_v1::Live(ext)?&externalCards[ext->record]:nullptr;
    if (n) {
        const auto p=std::lower_bound(byGoods,byGoods+n,id,[](const Card& a,U32 g){return a.goods<g;});
        return p!=byGoods+n && p->goods==id ? p : nullptr;
    }
    for (const auto& c:cards) if (c.goods==id) return &c;
    return nullptr;
}
struct Favor { U32 id, effect, text; };
inline Favor favors[1024]{};
inline std::atomic<U32> favorCount{};
inline U32 FavorText(U32 id) noexcept {
    const U32 n=favorCount.load(std::memory_order_acquire);
    for (U32 i=0;i<n;++i) if (favors[i].id==id) return favors[i].text;
    return 0;
}
inline U32 FavorItem(U32 effect) noexcept {
    const U32 n=favorCount.load(std::memory_order_acquire);
    for (U32 i=0;i<n;++i) if (favors[i].effect==effect) return kFavor|favors[i].id;
    return 0;
}
namespace param {
namespace cam=quest::jiahao::cam;
inline bool Layout() noexcept {
    // E9E680 repository stride / bounds, E91D81 sorted directory and E91DD2 row format,
    // status page PermanentBuff text, plus the three UTF-16 names in the repo slot registry.
    constexpr U8 slot[]={0x48,0x63,0xD2,0x48,0x8D,0x04,0xD2,0x44,0x3B,0x84,0xC1,0x80,0,0,0};
    constexpr U8 dir[]={0x4C,0x63,0x52,0xF0,0x49,0x83,0xC2,0x0F,0x49,0x83,0xE2,0xF0,0x4C,0x03,0xD2,0x44,0x8B,0xDB,0x44,0x8B,0x42,0xF4};
    constexpr U8 row[]={0x44,0x0F,0xB6,0x4A,0x2D,0x41,0x8B,0xC9,0x83,0xE1,0x7F};
    constexpr U8 wide[]={0xF6,0x42,0x2E,0x02,0x74,0xF0,0x48,0x8B,0x5C,0xC2,0x48};
    constexpr U8 tid[]={0x8B,0x90,0x9C,0x03,0,0};
    const auto name=[](UP rva,const wchar_t* str,UP tag,U32 index) {
        return ExactGuard(rva,reinterpret_cast<const U8*>(str),(wcslen(str)+1)*sizeof(wchar_t)) &&
               ExactGuard(tag+8,reinterpret_cast<const U8*>(&index),sizeof index);
    };
    __try {
        return ExactGuard(0xE91D46,cam::GetterBytes.data(),cam::GetterBytes.size()) &&
            ExactGuard(0xE91D62,cam::ChainBytes.data(),cam::ChainBytes.size()) &&
            ExactGuard(0xE9E688,slot,sizeof slot) && ExactGuard(0xE91D81,dir,sizeof dir) &&
            ExactGuard(0xE91DD2,row,sizeof row) && ExactGuard(0xE91E04,wide,sizeof wide) && ExactGuard(0x9002F3,tid,sizeof tid) &&
            name(0x2CAED88,L"EquipParamGoods",0x39B3C70,3) && name(0x2CAEF00,L"SpEffectParam",0x39B3D30,15) &&
            name(0x2CB16B8,L"PermanentBuffParam",0x39B4A20,222);
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
struct Table {
    UP file{}, ids{};
    U32 count{}, bytes{};
    bool Open(UP repo, U32 slot) noexcept {
        const UP at=repo+slot*0x48ull;
        if (!Read<U32>(at+0x80)) return false;
        const UP cap=Read<UP>(at+0x88);
        const UP inner=cap ? Read<UP>(cap+0x80) : 0;
        file=inner ? Read<UP>(inner+0x80) : 0;
        if (file<0x10000 || file>0x00007FFF00000000ull) return false;
        bytes=Read<U32>(file-0x10); count=Read<U32>(file-12);
        if (!count || count>65535 || bytes<0x40 || bytes>0x10000000 || count!=Read<std::uint16_t>(file+10)) return false;
        ids=file+((bytes+15u)&~15u);
        return true;
    }
    U32 Id(U32 i) const noexcept { return Read<U32>(ids+8ull*i,~0u); }
    UP At(U32 i, U32 size) const noexcept {
        if (i>=count) return 0;
        const U32 index=Read<U32>(ids+8ull*i+4,~0u);
        if (index>=count) return 0;
        const UP p=cam::RowAt(file,index);
        return p>=file+0x30 && p<=file+bytes && size<=file+bytes-p ? p : 0;
    }
    // Training catalog rule for saveCategory -1: the actual Goods PARAM row name.
    bool Transient(U32 i) const noexcept {
        if (i>=count) return false;
        const U32 index=Read<U32>(ids+8ull*i+4,~0u);
        if (index>=count) return false;
        const U8 format=Read<U8>(file+0x2D),flags=Read<U8>(file+0x2E);
        const U8 mode=format&0x7f;
        if (mode<2 || mode>5) return false;
        const bool wide=(mode==4 || (mode==5 && (format&0x80))) && (flags&2);
        const UP at=(mode==2?0x30ull:0x40ull)+(wide?24ull:12ull)*index+(wide?16ull:8ull);
        if (at+8>bytes) return false;
        const UP off=wide ? Read<UP>(file+at) : Read<U32>(file+at);
        if (!off || off>=bytes) return false;
        const bool unicode=(flags&1)!=0;
        char name[256]{};
        for (U32 j=0;j<sizeof name;++j) {
            const UP pos=off+UP(j)*(unicode?2u:1u);
            if (pos+(unicode?2u:1u)>bytes) return false;
            const unsigned ch=unicode ? Read<std::uint16_t>(file+pos,0xffff) : Read<U8>(file+pos,0xff);
            if (!ch) return !strncmp(name,"[Permanent Buff",15) && !strstr(name,"Internal");
            name[j]=ch<128?char(ch):'?';
        }
        return false;
    }
    U32 Find(U32 id) const noexcept {
        U32 lo=0, hi=count;
        while (lo<hi) { U32 mid=(lo+hi)/2; if (Id(mid)<id) lo=mid+1; else hi=mid; }
        return lo<count && Id(lo)==id ? lo : count;
    }
};
inline bool IsFavor(bool carrier, int save, int text) noexcept {
    return !carrier && save==7 && text>0; // Map state only. Require an actual FMG name before insertion.
}
inline bool Build(const Table& goods,const Table& perm,const Table& sp) noexcept {
    if (perm.count>8192 || goods.count>32768 || cardCount.load() || favorCount.load()) return false;
    bool used[8192]{};
    U32 linked=0,n=0,nc=0;
    for (U32 i=0;i<goods.count;++i) {
        const UP p=goods.At(i,0x79); if (!p) return false;
        if (Read<U8>(p+0x3E)!=11) continue;
        const U32 k=perm.Find(Read<U32>(p+0x54,~0u));
        if (k==perm.count) continue;
        used[k]=true; ++linked;
        const UP b=perm.At(k,4); if (!b) return false;
        const U32 effect=Read<U32>(b,~0u),id=goods.Id(i);
        const UP s=sp.At(sp.Find(effect),0x3A0);
        if (!s || !id || id>0x0fffffffu || !effect || effect==~0u) continue;
        const int save=Read<std::int8_t>(s+0x141,-2);
        if (save!=10 && !(save==-1 && goods.Transient(i))) continue;
        if (nc==kMaxCards) return false;
        const int text=Read<int>(s+0x39C,-1);
        const Card* old=Previous(effect);
        byGoods[nc]={effect,id,std::min<U8>(Read<U8>(p+0x78),3),
                     old && old->goods==id ? old->name : nullptr,text>0?U32(text):0};
        byEffect[nc]=byGoods+nc; ++nc;
    }
    if (!linked) return false;
    std::sort(byEffect,byEffect+nc,[](const Card* a,const Card* b) {
        return a->effect==b->effect ? a->goods<b->goods : a->effect<b->effect;
    });
    for (U32 i=0;i<perm.count;++i) {
        if (used[i]) continue;
        const U32 id=perm.Id(i); if (!id || id>0x0FFFFFFFu) continue;
        const UP p=perm.At(i,4); if (!p) return false;
        const U32 effect=Read<U32>(p,~0u);
        const UP s=sp.At(sp.Find(effect),0x3A0); if (!s) continue;
        const int text=Read<int>(s+0x39C,-1);
        if (!IsFavor(used[i],Read<std::int8_t>(s+0x141,-1),text)) continue;
        if (n>=std::size(favors)) return false;
        favors[n++]={id,effect,U32(text)};  // sorted by row id: shared effect (4/10) resolves to 4
    }
    if (!n && !nc) return false;
    cardCount.store(nc,std::memory_order_release);
    favorCount.store(n,std::memory_order_release);
    Log("RUN_RECORD_FAVORS|goods=%u|perm=%u|linked=%u|cards=%u|eligible=%u",goods.count,perm.count,linked,nc,n);
    return true;
}
inline void Ensure(ULONGLONG now) noexcept {  // game thread only
    static int state=-1;
    static ULONGLONG retry=0;
    if (cardCount.load() || favorCount.load() || !state || now<retry) return;
    if (state<0) { state=Layout()?1:0; if (!state) { Log("RUN_RECORD_FAVORS_OFF|layout"); return; } }
    retry=now+5000;
    const UP repo=Read<UP>(imageBase+cam::RepoRva);
    Table goods{},perm{},sp{};
    if (!repo || !goods.Open(repo,3) || !perm.Open(repo,222) || !sp.Open(repo,15)) return;
    if (!Build(goods,perm,sp)) { state=0; Log("RUN_RECORD_FAVORS_OFF|table"); }
}
}  // namespace param
// A reconnected player's pre-existing effects are ownership, not grants.
enum class Origin { Pending, Fresh, Restored };
inline Origin RunOrigin(const relic_sys::runsave::State& rs) noexcept {
    if (rs.have && !rs.decided) return Origin::Pending;
    return rs.restored ? Origin::Restored : Origin::Fresh;
}
inline std::atomic<bool> collecting{};
inline ULONGLONG nextScan{};
inline UP lastActor{};
struct Early { U32 item, count; U8 from; };
inline Early early[kRows]{}, initial[4096]{};
inline U32 earlyN{}, initialN{}, published{}, initialAt{};
inline std::uint16_t startSec{};
inline U8 startDay{};
inline void ResetPowers() noexcept {
    live.store(false); collecting.store(true); earlyN=initialN=published=initialAt=0;
    nextScan=0; lastActor=0;
}
inline bool EffectsAbi() noexcept {
    static const bool ok=[]() noexcept {
        constexpr U8 local[]={0x48,0x8B,0x0D,0x9E,0x4E,0x69,0x03,0x48,0x8B,0x89,0xE8,0x74,0x01,0};
        __try {
            constexpr U8 owner[]={0x48,0x8B,0x8E,0x90,0x01,0,0};
            return ExactGuard(0x3407AC,owner,sizeof owner) && ExactGuard(0x57A203,local,sizeof local) &&
                ExactGuard(selection_abi::hasEffectRva,selection_abi::hasEffectBytes.data(),selection_abi::hasEffectBytes.size());
        } __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
    }();
    return ok;
}
inline bool Text(U32 item,char (&text)[kNameBytes]) noexcept {
    const auto* c=ByItem(item);
    if (!(c && pack_v1::Item(c->goods)) && Name(item,text) && (!c || !strchr(text,'?'))) return true;
    if (!c) return false;
    if (c->message && Name(item,text,c->message) && !strchr(text,'?')) return true;
    if (!c->name) return false;
    std::size_t n=std::min<std::size_t>(strlen(c->name),kNameBytes-1);
    while (n && (static_cast<unsigned char>(c->name[n]) & 0xC0)==0x80) --n;
    memcpy(text,c->name,n); text[n]=0;
    return n!=0;
}
inline U32 Recorded(U32 item) noexcept { // lock held
    U32 count=0;
    for (U32 i=0;i<v.rows;++i) if (v.row[i].kind==KindPower && v.row[i].item==item) count+=v.row[i].count;
    return count;
}
inline U32 InitialIndex(U32 item) noexcept {
    U32 i=0;
    while (i<initialN && initial[i].item!=item) ++i;
    return i;
}
inline void RememberInitial(U32 item,U32 count) noexcept { // lock held, 0 = maintenance only
    const U32 i=InitialIndex(item);
    if (i==initialN) {
        if (initialN==std::size(initial)) { Pressure("initial",item); return; }
        initial[initialN++]={item,count};
    } else if (i>=published && initial[i].count) initial[i].count=std::max(initial[i].count,count);
}
inline void Capture(U32 item,U32 count) noexcept {
    AcquireSRWLockExclusive(&lock);
    const U32 picked=Recorded(item);
    if (count>picked) RememberInitial(item,count-picked);
    ReleaseSRWLockExclusive(&lock);
}
// The guarded Goods lookup + GoodsName stays usable without the new repository layout.
inline bool MessageAbi() noexcept {
#ifdef NATIVE_SELFTEST
    if (fixtureName) return true;
#endif
    static const bool ok=[]() noexcept {
        __try {
            return ExactGuard(kRepoLoadRva,kRepoLoadBytes.data(),kRepoLoadBytes.size()) &&
                   ExactGuard(kMsgGetRva,kMsgGetBytes.data(),kMsgGetBytes.size());
        } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
    }();
    return ok;
}
inline bool FallbackTier(U32 item,U8& tier) noexcept {
#ifdef NATIVE_SELFTEST
    if (fixtureName) return fixtureGoods && fixtureGoods(item,tier);
#endif
    __try {
        if (!ExactGuard(personal_tier::lookupRva,personal_tier::lookupBytes.data(),personal_tier::lookupBytes.size())) return false;
        U8 kind=KindItem; bool ammo=false;
        return Describe(item,kind,tier,ammo) && kind==KindPower;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// Not picked: the effect was already there, or something hung it. relic_sys::st.want is what the tree and the relics hang now.
inline U8 HungBy(U32 item) noexcept {
    const Card* card=ByItem(item);
    const int by=card ? relic_sys::WantFrom(relic_sys::st.want,card->effect) : 0;
    return by==1 ? FromTree : by==2 ? FromRelic : FromOther;
}
inline void Grant(U32 item,U32 count,bool choice,bool opening=false,U8 from=FromNone) noexcept {
    if (!count || !collecting.load()) return;
    const bool favor=(item>>28)==kFavorCategory;
    if (!favor && (item>>28)!=4) return;
    const bool increment=choice && !favor;
    if (!from) from=choice ? FromPick : HungBy(item);
    AcquireSRWLockExclusive(&lock);
    if (!collecting.load()) { ReleaseSRWLockExclusive(&lock); return; }
    if (!Recording()) {
        if (!increment) {
            bool picked=false;
            for (U32 i=0;i<earlyN;++i) if (early[i].item==item) { picked=true; break; }
            if (!picked) RememberInitial(item,count);
        } else if (earlyN<kRows) early[earlyN++]={item,count,from};
        else Pressure("early_choice",item);
        ReleaseSRWLockExclusive(&lock); return;
    }
    const U32 serial=v.serial;
    if (!opening && !increment && (InitialIndex(item)<initialN || Recorded(item))) {
        ReleaseSRWLockExclusive(&lock); return;
    }
    ReleaseSRWLockExclusive(&lock);
    U8 tier=0;
    if (!favor) {
        if (const Card* card=ByItem(item)) tier=card->tier;
        else if (!increment || cardCount.load() || !FallbackTier(item,tier)) return;
    }
    char text[kNameBytes]{};
    if (!MessageAbi() || !Text(item,text)) return;
    AcquireSRWLockExclusive(&lock);
    if (serial==v.serial && Recording() &&
        (opening || increment || (InitialIndex(item)==initialN && !Recorded(item)))) {
        const auto name=Intern(text,item,true);
        Row r=MakeRow(item,int(count),KindPower,tier,false,name);
        r.from=from;
        if (opening) { r.sec=startSec; r.day=startDay; }
        if (name!=0xFFFF && Append(r,opening?&initialAt:nullptr) && lines.fetch_add(1)<600)
            Log("RUN_RECORD|got|%s|item=%08x|n=%u|sec=%u|day=%u|from=%u",opening?"opening":increment?"power":"installed",item,count,unsigned(r.sec),unsigned(r.day),unsigned(from));
    }
    ReleaseSRWLockExclusive(&lock);
}
void Power(U32 item,int count,bool linked) noexcept {
    if (count>0 && (item>>28)==4) Grant(item,U32(count),true,false,linked?FromCard:FromPick);
}
inline U32 InstalledItem(U32 effect) noexcept {
    if (const auto* c=ByEffect(effect)) return kGoods|c->goods;
    return FavorItem(effect);
}
inline bool Companion(U32 current,U32 other) noexcept {
    const int p=personal_tier::Family(current),r=repeat_choice::Family(current);
    return (p>=0 && p==personal_tier::Family(other)) || (r>=0 && r==repeat_choice::Family(other));
}
inline void Installed(UP actor,U32 item,U32 effect) noexcept {
    if (InChoice(actor,item,effect)) return;
    const bool linked=choiceTop && choiceTop->actor==actor;
    if ((item>>28)==4 && ((postChoice && !linked) || (linked && Companion(choiceTop->effect,effect)))) {
        // A later scan must not promote a companion root into an extra acquisition.
        AcquireSRWLockExclusive(&lock);
        RememberInitial(item,0);
        ReleaseSRWLockExclusive(&lock);
        return;
    }
    Grant(item,1,linked,false,linked?FromCard:FromNone);
}
void Applied(UP actor,U32 effect) noexcept {
    if (!collecting.load(std::memory_order_relaxed) || !actor) return;
    const U32 item=InstalledItem(effect);
    if (!item || InChoice(actor,item,effect) || !EffectsAbi() || actor!=LocalPlayer()) return;
    if (HasAbility(actor,effect)) Installed(actor,item,effect);
}
// Snapshot only the local list, never one native query per catalogue entry. Keep the
// ids off the game list before doing any FMG lookup or taking the record lock.
inline bool Snapshot(UP actor,U32 (&items)[4096],U32& n) noexcept {
    n=0;
    __try {
        const UP m=Read<UP>(actor+0x190);
        if (!m || Read<UP>(m+0x10)!=actor) return false;
        const UP head=Read<UP>(m+8);
        UP node=head;
        for (U32 j=0;node && j<4096;++j) {
            if (node<0x10000 || node>0x00007fffffffff80ull) return false;
            const U32 id=*reinterpret_cast<const U32*>(node+8);
            if (!(*reinterpret_cast<const U32*>(node+0x68)&0x80000003u)) {
                const U32 item=InstalledItem(id);
                if (item && !InChoice(actor,item,id)) items[n++]=item;
            }
            node=*reinterpret_cast<const UP*>(node+0x38);
        }
        return !node && m==Read<UP>(actor+0x190) && head==Read<UP>(m+8);
    } __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}
inline void Observe(const U32* items,U32 n,bool opening) noexcept {
    for (U32 i=0;i<n;++i) {
        if (!opening) { Grant(items[i],1,false); continue; }
        U32 count=1;
        if ((items[i]>>28)==4) for (U32 j=0;j<i;++j) if (items[j]==items[i]) ++count;
        Capture(items[i],count);
    }
}
inline void Scan(UP actor,ULONGLONG now) noexcept {
    if (actor==lastActor && now<nextScan) return;
    nextScan=now+1000;
    if (!actor || !EffectsAbi() || actor!=LocalPlayer() || !MessageAbi()) return;
    param::Ensure(now);
    U32 items[4096],n=0;
    if (Snapshot(actor,items,n) && actor==LocalPlayer()) {
        Observe(items,n,!lastActor);
        lastActor=actor;
    }
}
inline void Start() noexcept {
    if (Recording()) return;
    AcquireSRWLockExclusive(&lock);
    collecting.store(true);
    const U32 n=earlyN;
    earlyN=0;
    startSec=static_cast<std::uint16_t>(std::min<U32>(clock.load(),0xFFFF));
    startDay=static_cast<U8>(day.load());
    live.store(true);
    ReleaseSRWLockExclusive(&lock);
    for (U32 i=0;i<n;++i) Grant(early[i].item,early[i].count,true,false,early[i].from);
    Log("RUN_RECORD_LIVE|serial=%u|sec=%u|day=%d|early=%u",v.serial,clock.load(),day.load()+1,n);
}
inline void ResolveOpening(Origin origin) noexcept {
    if (origin==Origin::Pending) return;
    for (;;) {
        AcquireSRWLockExclusive(&lock);
        if (published>=initialN) { ReleaseSRWLockExclusive(&lock); return; }
        const Early row=initial[published++];
        ReleaseSRWLockExclusive(&lock);
        if (origin==Origin::Fresh && row.count) Grant(row.item,row.count,false,true);
    }
}
