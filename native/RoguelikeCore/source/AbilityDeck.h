#pragma once
// One replaceable local list, supplied by Abyss. Never part of a save, peer message or shared ItemTable.
#include "relic_api.h"
namespace ability_deck {
#include "DeckCards.generated.h"
static_assert([]{
    for(std::size_t i=0;i<std::size(DeckCards);++i){
        if(i&&DeckCards[i-1].id>=DeckCards[i].id)return false;
        for(U32 id:DeckStat)if(DeckCards[i].id==id)return false;
    }
    return true;
}());
inline std::size_t Index(U32 id) noexcept {
    const auto first=std::begin(DeckCards),end=std::end(DeckCards);
    const auto p=std::lower_bound(first,end,id,[](const DeckCard& c,U32 v){return c.id<v;});
    return p!=end&&p->id==id?std::size_t(p-first):std::size(DeckCards);
}
struct List {
    int hero{-1};
    std::array<std::uint64_t,(std::size(DeckCards)+63)/64> bits{};
    bool Removed(U32 id) const noexcept {
        const auto i=Index(id);
        return i<std::size(DeckCards)&&(bits[i/64]>>(i%64)&1u);
    }
    // The shared list names all sixteen stat cards. Others (e.g. blue cards in 混沌) obey ordinary eligibility.
    bool CanOffer(U32 id) const noexcept {
        return !Removed(id)&&!std::binary_search(std::begin(DeckStat),std::end(DeckStat),id);
    }
};
inline SRWLOCK lock=SRWLOCK_INIT;
inline List active{};
inline int Set(const relic_api::Req& q) noexcept {
    if(q.a < -1 || q.a>=relic_api::kHeroes || q.n>std::size(q.uid))return relic_api::Bad;
    List next{};U32 used=0;
    if(q.a>=0)for(U32 k=0;k<q.n;++k){
        const auto i=Index(q.uid[k]);
        if(i==std::size(DeckCards))continue;
        auto& word=next.bits[i/64];const auto mask=std::uint64_t(1)<<(i%64);
        if(!(word&mask)){word|=mask;++used;}
    }
    if(used)next.hero=q.a;
    AcquireSRWLockExclusive(&lock);
    const bool changed=active.hero!=next.hero||active.bits!=next.bits;
    active=next;
    ReleaseSRWLockExclusive(&lock);
    if(changed)Log("ABILITY_DECK|hero=%d|n=%u|used=%u",q.a,q.n,used);
    return relic_api::Ok;
}
inline List For(UP actor,U32 cls) noexcept {
    if(!actor||actor!=LocalPlayer()||!cls||cls>U32(relic_api::kHeroes))return {};
    const UP pg=LocalData();
    if(!pg||Read<U8>(pg+0xC7)!=cls)return {};
    AcquireSRWLockShared(&lock);
    const List copy=active;
    ReleaseSRWLockShared(&lock);
    return copy.hero==int(cls)-1?copy:List{};
}
} // namespace ability_deck
