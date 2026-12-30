// Inside ability_reroll. A rule can own one quote, never the native record or view.
// Even a private orb has to pass Window, ReadGroup, the item views and identity checks.
namespace ext {
struct Ticket { U32 owner{}; ENR_Orb orb{}; ENR_Rule rule{}; };
inline ENR_Orb Context(UP menu,U32 id,const Roll& r,U32 seed) noexcept {
    ENR_Orb o{};o.size=sizeof o;o.dialog=id;o.menu=menu;o.lot=r.g.lot;o.count=r.g.count;
    o.run=pack_v1::lastRun.load();o.freeLeft=Left();o.paid=save::PaidRolls();
    o.left=o.freeLeft;o.price=Paid(o.left)?Price(o.paid):0;
    o.source=Read<UP>(r.g.nodes[0]+0x80);o.seed=seed;o.mask=r.cards;o.standard=!r.nonstandard;
    for(U32 i=0;i<o.count;++i){o.nodes[i]=r.g.nodes[i];o.ids[i]=r.ids[i];o.items[i]=r.slots[i].old;}
    return o;
}
inline int Call(U32 owner,U32 phase,const ENR_Orb& orb,ENR_Rule& rule) noexcept {
    ENR_Orb copy=orb;copy.phase=phase;
    const int answer=pack_v1::Invoke(owner-1,pack_v1::Roll,"reroll",pack_v1::slots[owner-1].desc.reroll,&copy,&rule);
    if(answer<0||!pack_v1::Enabled(owner))return ENR_DENY;
    if(answer>ENR_DENY||rule.size!=sizeof rule){pack_v1::Disable(owner-1,"reroll_result");return ENR_DENY;}
    return answer;
}
inline const char* Quote(UP menu,U32 id,const Roll& r,U32 seed,bool open,Ticket& t) noexcept {
    const auto o=Context(menu,id,r,seed);
    const U32 mask=pack_v1::rolls.load();
    if(open)for(U32 i=0;i<pack_v1::MaxPacks;++i)if(mask&(1u<<i)){
        ENR_Rule notice{sizeof notice,o.left,o.price};
        (void)Call(i+1,ENR_OPEN,o,notice);
    }
    for(U32 i=0;i<pack_v1::MaxPacks;++i)if((mask&(1u<<i))&&pack_v1::Enabled(i+1)){
        ENR_Rule q{sizeof q,o.left,o.price};
        const int how=Call(i+1,ENR_CHECK,o,q);
        if(how==ENR_PASS)continue;
        if(how!=ENR_TAKE)return "pack_denied";
        if(q.ownBudget>1||q.replace>1||q.price>INT32_MAX||q.left==save::Waiting||
           (q.left&&q.price)||(!q.ownBudget&&q.left!=o.freeLeft))return "pack_quote";
        if(r.nonstandard&&!q.replace)return "nonstandard_or_missing_pool";
        if(r.nonstandard){
            bool mine=false;
            for(U32 j=0;j<o.count;++j)if(const auto* p=pack_v1::Item(o.items[j])){
                if(p->owner!=i)return "pack_foreign_orb";
                mine=true;
            }
            if(!mine)return "pack_foreign_orb";
        }
        t.owner=i+1;t.orb=o;t.rule=q;t.orb.left=q.left;t.orb.price=q.price;
        return !q.left&&!q.price?"pack_spent":nullptr;
    }
    return r.nonstandard?"nonstandard_or_missing_pool":nullptr;
}
inline bool Selectable(const Ticket& t,const Roll& r,U32 i,U32 next) noexcept {
    const auto* p=pack_v1::Item(next);
    if(!p||p->owner+1!=t.owner||next==r.slots[i].old)return false;
    if(p->v.heroes){
        const U32 hero=Read<U8>(LocalData()+0xC7);
        if(!hero||hero>10||!(p->v.heroes&(1u<<hero)))return false;
    }
    return (p->v.flags&ENR_REPEAT)||(!reward_eligibility::Has(r.g.me.player,p->v.effect)&&
        !reward_eligibility::pending_rewards::Holds(next));
}
inline const char* Propose(Ticket& t,Roll& r) noexcept {
    auto& o=t.orb;auto q=t.rule;
    if(Call(t.owner,ENR_PLAN,o,q)!=ENR_TAKE)return "pack_no_plan";
    if(!t.rule.replace)return nullptr;
    namespace pending=reward_eligibility::pending_rewards;
    const auto previous=pending::state;
    __try {
        pending::Collect(r.g.me.player,r.g.nodes,r.g.count);
        if(!pending::state.active||pending::state.count>=pending::capacity)return "pending_scan";
        U32 clean=0;
        for(U32 i=0;i<o.count;++i){
            if(!(o.mask&(1u<<i))||!Selectable(t,r,i,q.next[i]))return "pack_candidate";
            for(U32 j=0;j<i;++j)if(q.next[i]==q.next[j])return "pack_duplicate";
            o.next[i]=r.best.items[i]=q.next[i];++r.best.score;
            if(!once::Drawback(q.next[i]))++clean;
        }
        return clean?nullptr:"pack_all_negative";
    } __finally {pending::state=previous;}
}
inline bool Confirm(const Ticket& t,const Roll& check,const Roll& r) noexcept {
    Ticket fresh{};
    const auto& o=t.orb;
    if(Quote(o.menu,o.dialog,check,o.seed,false,fresh)||fresh.owner!=t.owner||
       fresh.orb.source!=o.source||fresh.orb.run!=o.run||fresh.orb.freeLeft!=o.freeLeft||fresh.orb.paid!=o.paid||
       fresh.rule.price!=t.rule.price||fresh.rule.left!=t.rule.left||
       fresh.rule.ownBudget!=t.rule.ownBudget||fresh.rule.replace!=t.rule.replace)return false;
    for(U32 i=0;i<o.count;++i){
        if(o.nodes[i]!=check.g.nodes[i]||o.ids[i]!=check.ids[i]||o.items[i]!=check.slots[i].old||o.next[i]!=r.After(i))return false;
        if(t.rule.replace){
            const auto* p=pack_v1::Item(o.next[i]);
            if(!p||p->owner+1!=t.owner)return false;
        }
    }
    auto q=t.rule;
    return Call(t.owner,ENR_COMMIT,o,q)==ENR_TAKE;
}
inline bool Spend(const Ticket& t) noexcept {
    auto q=t.rule;
    return pack_v1::Enabled(t.owner)&&t.orb.run==pack_v1::lastRun.load()&&Call(t.owner,ENR_SPEND,t.orb,q)==ENR_TAKE;
}
}
