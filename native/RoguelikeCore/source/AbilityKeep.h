#pragma once
// Abilities past the 50th save slot, across a reconnect or a restart . The save, the host's copy of a member and the
// slots all hold 50 category-10 rows (see Overflow in KillStackRecovery.h), so a player who came back into the run kept the
// first 50 and lost what was picked later. While a run is live, Core remembers the rows past the 50th; a new character
// object in the same run (map load, reconnect) gets them back by the same rule as a real death, never more copies than
// before. For a restart the list also sits next to the relic run file, under the same run id, hero and 3 h limit.
namespace ability_keep {
using kill_stack::Overflow;
using Owner=ability_roots::Owner;
namespace rs_ = relic_sys::runsave;
inline constexpr U32 Magic=0x314B4241u;   // "ABK1"
inline constexpr std::uint64_t PollMs=500, SettleMs=5000, FullWaitMs=30000, ShrinkMs=15000, WriteMs=5000;
struct File { U32 magic,size,run; U8 hero,pad[3]; std::int64_t savedAt; Overflow list; U32 sum; };
static_assert(std::is_trivially_copyable_v<File>);
struct State {
    Owner owner{}; U8 hero{0xff}; std::uint64_t live{}; U32 run{};
    bool asked{},stored{},dirty{},closed{};
    std::uint64_t at{},due{},shrink{},wrote{};
    unsigned attempts{};
    Overflow keep{},debt{};
};
inline State s{};

inline bool Pool(U32 id) noexcept {
    return pack_v1::EffectOf(id)||training_ground::Has(training_catalog::kAbilities,id)||ability_roots::Slot(id)<ability_roots::slots||
        repeat_choice::BloodRank(id)||quest_master::Rank(id)||echo_release::Rank(id);
}
inline bool Path(wchar_t (&out)[1100]) noexcept {
    wchar_t p[1100]{};if(!rs_::Path(p))return false;
    wchar_t* dot=wcsrchr(p,L'.');if(!dot)return false;*dot=0;
    return swprintf_s(out,L"%s.cards",p)>0;
}
inline U32 Sum(const File& f) noexcept { return relic_sys::peers::Hash(&f,offsetof(File,sum)); }
inline bool Load(File& f) noexcept {
    wchar_t p[1100]{};if(!Path(p))return false;
    const HANDLE h=CreateFileW(p,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(h==INVALID_HANDLE_VALUE)return false;
    DWORD got=0;const BOOL ok=ReadFile(h,&f,sizeof f,&got,nullptr);CloseHandle(h);
    return ok&&got==sizeof f&&f.magic==Magic&&f.size==sizeof f&&f.list.kinds<=Overflow::capacity&&f.sum==Sum(f);
}
inline bool Store(const Overflow& list) noexcept {
    static File f;memset(&f,0,sizeof f);
    f.magic=Magic;f.size=sizeof f;f.run=s.run;f.hero=s.hero;f.savedAt=rs_::Unix();f.list=list;f.list.live={};f.sum=Sum(f);
    wchar_t p[1100]{},t[1110]{};if(!Path(p))return false;swprintf_s(t,L"%s.tmp",p);
    const HANDLE h=CreateFileW(t,GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(h==INVALID_HANDLE_VALUE)return false;
    DWORD put=0;const BOOL ok=WriteFile(h,&f,sizeof f,&put,nullptr);CloseHandle(h);
    return ok&&put==sizeof f&&MoveFileExW(t,p,MOVEFILE_REPLACE_EXISTING);
}
inline void Remove() noexcept { wchar_t p[1100]{};if(Path(p))DeleteFileW(p); }

inline bool Alive(UP player) noexcept {
    const UP h=Read<UP>(Read<UP>(player+0x1B8));
    const int hp=Read<int>(h+0x140,-1),most=Read<int>(h+0x144,-1);
    return h&&Read<UP>(h+8)==player&&hp>0&&most>0&&hp<=most;
}
inline int Used(Owner owner) noexcept {
    std::array<U32,ability_roots::savedCount*2> slots{};
    if(!ability_roots::ReadSaved(owner,slots))return -1;
    int n=0;for(std::size_t i=0;i<slots.size();i+=2)n+=slots[i]<=0x7fffffffu;
    return n;
}
// Rows the relics, talents and equipment put on come back on their own; a changed loadout must not leave them behind.
inline void OnlyPool(Overflow& o) noexcept {
    unsigned n=0;
    for(unsigned i=0;i<o.kinds;++i)if(Pool(o.id[i])){o.id[n]=o.id[i];o.past[n]=o.past[i];o.before[n]=o.before[i];++n;}
    for(unsigned i=n;i<o.kinds;++i){o.id[i]=0;o.past[i]=o.before[i]=0;}
    o.kinds=n;o.live={};
}
inline bool Same(const Overflow& a,const Overflow& b) noexcept {
    return a.kinds==b.kinds&&a.id==b.id&&a.past==b.past&&a.before==b.before;
}
inline bool Fewer(const Overflow& was,const Overflow& is) noexcept {
    for(unsigned i=0;i<was.kinds;++i){const int k=is.Find(was.id[i]);if(k<0||is.past[k]<was.past[i])return true;}
    return false;
}
// One row stands for all tiers of a repeat pick: a tier that is on already wins.
inline bool DropTiers(Owner owner,Overflow& o) noexcept {
    bool on[ability_roots::slots]{};
    if(!kill_stack::Nodes(owner,[&](UP,U32 id,bool gone,bool worn)noexcept{
        const unsigned k=ability_roots::Slot(id);
        if(!gone&&k<ability_roots::slots&&!(worn&&ability_roots::Shared(id)))on[k]=true;}))return false;
    AcquireSRWLockShared(&ability_roots::recoveryLock);
    for(unsigned i=0;i<o.kinds;++i){
        const unsigned k=ability_roots::Slot(o.id[i]);
        if(k<ability_roots::slots&&((k!=ability_roots::bloodSlot&&on[k])||
           (ability_roots::inRun&&ability_roots::choices.blocked[k])))o.past[i]=0;
    }
    ReleaseSRWLockShared(&ability_roots::recoveryLock);
    return true;
}
inline void Tick(UP player,std::uint64_t now,kill_stack::Restore restore) noexcept {
    if(now-s.at<PollMs)return;
    const auto& run=rs_::rs;
    if(!run.live){if(s.live)s=State{};return;}
    if(s.live!=run.liveAt){s=State{};s.live=run.liveAt;}
    s.at=now;
    if(rs_::Ended()){if(!s.closed){Remove();s=State{};s.live=run.liveAt;s.closed=true;}return;}
    if(s.closed||!quest::InExpedition())return;
    const Owner owner=ability_roots::LocalOwner(player);
    const U8 hero=owner.player?Read<U8>(owner.data+0xC7):U8(0xff);
    if(!owner.player||!hero||hero==0xff||!Alive(player))return;
    if(s.hero!=hero||!ability_roots::Same(s.owner,owner)){
        if(s.hero!=hero){s.keep={};s.debt={};}
        if(s.keep.kinds&&!s.debt.kinds)s.debt=s.keep;
        s.owner=owner;s.hero=hero;s.due=now+SettleMs;s.shrink=0;s.attempts=0;
    }
    // Zero while the number is only a temporary one; the owner's can arrive much later.
    if(const U32 id=rs_::PublishedRun();id&&id!=s.run){
        s.run=id;s.dirty=s.keep.kinds!=0;
        static File f;
        if(!s.asked&&Load(f)){
            const std::int64_t age=rs_::Unix()-f.savedAt;
            const bool mine=f.run==id&&f.hero==hero&&age>=0&&age<=rs_::MaxAgeS;
            Log("ABILITY_KEEP_FILE|run=%08x|file=%08x|same=%u|age_s=%lld|kinds=%u",id,f.run,unsigned(mine),age,f.list.kinds);
            if(mine){s.debt=f.list;s.attempts=0;s.stored=true;s.due=std::max(s.due,now+1000);}
        }
        s.asked=true;
    }
    if(now<s.due)return;
    if(s.debt.kinds){
        const int used=Used(owner);
        // The host's copy can still be on its way; what it brings must be counted first.
        if(used<0||(!s.attempts&&used<int(ability_roots::savedCount)&&now-s.due<FullWaitMs))return;
        if(!restore)return;
        kill_stack::Before b{};b.owner=owner;b.map=quest::HubWorldMap();b.hero=hero;
        // Keep the original snapshot until the next stable scan. A second rebuild
        // can happen before then, and even an empty new overflow can supersede it.
        auto request=s.debt;
        if(!DropTiers(owner,request))return;
        Log("ABILITY_KEEP_BACK|run=%08x|used10=%d|kinds=%u|waited_ms=%llu",s.run,used,s.debt.kinds,now-s.due);
        const bool complete=kill_stack::PutBack(b,request,restore);
        if(!complete&&++s.attempts<3){s.due=now+1000;return;}
        for(unsigned i=0;i<request.kinds;++i)   // after the last try too: what did come back is owned again
            if(request.past[i]&&!kill_stack::Missing(request,i))ability_roots::Own(request.id[i],request.before[i]);
        s.keep=s.debt;s.debt={};s.shrink=0;s.due=now+1000;s.attempts=0;
        return;
    }
    Overflow is{};
    if(!kill_stack::Take(owner,is))return;
    OnlyPool(is);
    if(Fewer(s.keep,is)){
        // An effect reset is not a loss. Only a list that stays shorter is taken over.
        if(!s.shrink)s.shrink=now;
        if(now-s.shrink<ShrinkMs)return;
    }
    s.shrink=0;
    if(!Same(s.keep,is)){s.keep=is;s.dirty=true;}
    if(s.dirty&&s.run&&(s.keep.kinds||s.stored)&&now-s.wrote>=WriteMs){
        s.wrote=now;
        if(Store(s.keep)){
            if(!s.stored)Log("ABILITY_KEEP_SAVED|run=%08x|rows=%u|kinds=%u",s.run,s.keep.total,s.keep.kinds);
            s.stored=true;s.dirty=false;
        }
    }
}
void Tick(UP player,std::uint64_t now) noexcept {
    if(now-s.at<PollMs||(!s.live&&!rs_::rs.live))return;
    // The native exact-restore ABI is optional. Only use it after its guarded install.
    const bool ok=Read<UP>(imageBase+kill_stack::playerSlot)==reinterpret_cast<UP>(&kill_stack::Hook);
    Tick(player,now,ok?Fn<kill_stack::Restore>(kill_stack::restoreRva):nullptr);
}
} // namespace ability_keep
