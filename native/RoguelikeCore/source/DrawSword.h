#pragma once
// One local expedition, across respawns, day changes and map transitions.
// The reward selector reads the same snapshot for all rows in one generation.
//  the machine that kills an enemy rolls the orbs of the whole room, and only the owner's machine
// has its counts. Each Core therefore sends whether its own player qualifies (RelicPeers StatsMsg pad[1]); an older Core sends 0.
namespace relic_sys::peers { bool RecipientSword(UP actor) noexcept; }
namespace draw_sword {
constexpr U32 Card=8975700, Flag=19531800;
struct Totals {
    std::uint64_t ranged{},total{},hits{};
    bool Qualified() const noexcept {return hits>=30 && total && ranged*5>=total*2;}
};
inline SRWLOCK lock=SRWLOCK_INIT;
inline Totals totals{};
inline U32 epoch=1;
inline bool hub=false;
inline void Transition(bool inHub) noexcept {
    AcquireSRWLockExclusive(&lock);
    if(hub!=inHub){hub=inHub;totals={};++epoch;}
    ReleaseSRWLockExclusive(&lock);
}
inline Totals Snapshot(U32* run=nullptr) noexcept {
    AcquireSRWLockShared(&lock);
    const auto result=totals;
    if(run)*run=hub?0:epoch;
    ReleaseSRWLockShared(&lock);
    return result;
}
struct Contact {U32 run{},amount{};bool ranged{};};
inline void Record(Contact c) noexcept {
    if(!c.run||!c.amount)return;
    AcquireSRWLockExclusive(&lock);
    if(!hub&&c.run==epoch){
        totals.total+=c.amount;
        if(c.ranged){totals.ranged+=c.amount;++totals.hits;}
    }
    ReleaseSRWLockExclusive(&lock);
}
struct Verdict {
    UP actor{};Totals count{};bool local{},held{},pending{},mate{};   // mate: a teammate whose Core says it qualifies
    bool Allowed() const noexcept {return !held&&!pending&&(local?count.Qualified():mate);}
};
inline void Report(const Verdict& v,U32 lot,U32 slot) noexcept {
    Log("DRAW_SWORD_ROLL|lot=%u|slot=%u|local=%u|ranged=%llu|total=%llu|hits=%llu|held=%u|pending=%u|mate=%u|allow=%u",
        lot,slot,unsigned(v.local),v.count.ranged,v.count.total,v.count.hits,unsigned(v.held),unsigned(v.pending),unsigned(v.mate),unsigned(v.Allowed()));
}
}
