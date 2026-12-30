#pragma once
// 1.3.3.0 CS::PrivateItemChoiceDialog, registered after the native detail action.
// The dialog owns copies of the callbacks.
//  v3  Abyss draws the control on the dialog (emblem, 刷新, the count), so the
// native guide is never displayed. Its input check runs in the dialog's input update (78E250) every
// frame the dialog takes input: it publishes the state for Abyss, and a native key 211 press (4 / L3,
// the player's own binding) or Abyss's click arms the native action, so Press still runs where the
// game runs key-guide actions (menu thread).
namespace ability_reroll {
namespace once = reward_eligibility::once;
namespace save = relic_sys::runsave;
using merchant_sell::NativeFn;
using merchant_sell::Impl;
using merchant_sell::MenuItem;
constexpr UP Site=0x9C668B, Register=0x78CB90, Guide=0x7A9520, Label=0x79FB60;
constexpr UP Build=0x8B9780, Copy=0x8B7820, Assign=0x8B7FC0, Grid=0x784460, Focus=0x7843F0, Detail=0x9C9670, Compare=0x9C9730;
constexpr UP DialogVt=0x2C5B020, ViewVt=0x2C5AF90, GridVt=0x2C38200, StringCtor=0x110C20;
constexpr UP KeyVt=0x2C398D8, KeyCheck=0x7A8620; // 7A9520's input functor {vt, key, trigger}; slot 2 = pressed
constexpr int Key=0xD3, TextId=98988621;
constexpr UP View(UP menu,U32 i) noexcept {return menu+0x1778+0x118*i;}
inline bool SameCard(U32 word,U32 id) noexcept {
    if (word==(once::Bits|id)) return true;
    const int f=personal_tier::Family(id);
    return f>=0 && (word>>28)==(once::Bits>>28) && personal_tier::Family(word&0x0FFFFFFFu)==f;
}
#include "RerollEquipment.inc"
struct Roll {
    once::Group g{};
    once::Slot slots[3]{};
    once::Plan best{};
    gear::Changes equipment{};
    U32 ids[3]{}, serial[3]{}, packed[3]{}, cards{};
    bool nonstandard{};
    U32 After(U32 i) const noexcept {
        if (equipment.changed&(1u<<i)) return equipment.next[i].id;
        return best.items[i]?best.items[i]:slots[i].old;
    }
};
inline bool Window(UP m,U32 id) noexcept {
    return m && Read<UP>(m)==imageBase+DialogVt && Read<UP>(m+0xE20)==imageBase+GridVt &&
        Read<U32>(m+0xDE8)==id && !Read<U8>(m+0xDEC) && !Read<U8>(m+0x5A0);
}
inline U32 Left() noexcept {return quest::atHub.load()?save::HubLeft():save::rerollLeft.load();}
// 一掷千金 resets the price each run. With no
// charge left a roll costs Price(the paid rolls so far), any number of times. The charges always go first. The run's engine is read once at the start (eng::cur); at the hub
// (训练场 orbs) it is the 核心遗物 worn now, paid from the same balance.
inline constexpr U32 kPaidRunes=10000, kPaidStep=1000, Poor=0x80000000u;
inline U32 Price(U32 paid) noexcept {return kPaidRunes+kPaidStep*std::min<U32>(paid,100000u);}   // stays below INT_MAX
inline bool Paid(U32 left) noexcept {
    namespace eng=relic_sys::eng;
    if (left) return false;   // charges, or save::Waiting
    if (quest::atHub.load()) {relic_sys::Shared l;return eng::ReadCore(relic_sys::Hero()).e==eng::Gamble;}
    return eng::on.load(std::memory_order_acquire) && eng::cur.e==eng::Gamble;
}
#include "PackReroll.inc"
inline const char* Inspect(UP m,U32 id,Roll& r,bool allowPack=false) noexcept {
    if (!Window(m,id)) return "inactive_dialog";
    const UP mgr=Read<UP>(imageBase+reward_eligibility::pending_rewards::itemManager);
    const UP selected=mgr?Fn<UP(__fastcall*)(UP,U32)>(private_menu_abi::lookupRva)(mgr,id):0;
    if (!selected) return "missing_record";
    if (abyss_red_choice::IsMarkerIdentityRecord(selected)) return "red_marker";
    auto& g=r.g;
    //  this dialog is open on `selected`, so the orb is this player's, as in
    // once::BeforeMenu. Without it a client never got 刷新 on an orb from an enemy the host killed.
    if (!once::ReadGroup(mgr,selected,g,true)) return "ownership_or_chain";
    //  v2: solo enemy/boss drops are Core private groups too (LOCAL_NATIVE_DROP, e.g. 6210000).
    // Only the choice-service lots are curated; every card must still come from a known standard pool.
    r.nonstandard=!g.network && IsLocalRewardLot(g.lot);
    if(r.nonstandard&&!allowPack)return "private_choice";
    if (!g.count || Read<UP>(m+0x1AC8)!=g.count) return "view_count";
    for (U32 i=0;i<g.count;++i) {
        const UP n=g.nodes[i], v=View(m,i);
        r.ids[i]=Read<U32>(n+0x78); r.serial[i]=Read<U32>(n+0x7C);
        if (abyss_red_choice::IsMarkerIdentityRecord(n)) return "red_marker";
        r.packed[i]=Read<U32>(n+0x28);
        if (Read<UP>(v)!=imageBase+ViewVt || Read<U32>(v+8)!=r.ids[i]) return "view_changed";
        // The ability slots alone enable the action. Only an actual press runs the
        // equipment generator, never the per-frame UI probe.
        const U32 item=once::Goods(n);
        r.slots[i].old=item?item:r.packed[i];
        if (item<8000000u || item>=10000000u || Read<U8>(n+0x20)!=1 || Read<std::uint16_t>(n+0x70)!=1) continue;
        if (!SameCard(Read<U32>(v+0x64),item)) return "view_changed";
        const U32 pool=once::Known(n,g.me.player,g.me.slot);
        if (pool ? !once::Standard(pool) : !g.network) {
            if(!allowPack)return "nonstandard_or_missing_pool";
            r.nonstandard=true;
        }
        r.cards|=1u<<i;
    }
    if(r.nonstandard)for(U32 i=0;i<g.count;++i)
        if(!(r.cards&(1u<<i))||!pack_v1::KnownOption(r.slots[i].old))return "nonstandard_or_missing_pool";
    return r.cards?nullptr:"not_ability";
}
inline const char* Plan(UP m,U32 id,Roll& r,U32 salt) noexcept {
    if (const auto* why=Inspect(m,id,r)) return why;
    namespace re=reward_eligibility;
    auto* flags=reinterpret_cast<void*>(Read<UP>(imageBase+quest_odds::FlagManRva));
    if (!flags||!re::originalFlag||!quest_odds::Abi()) return "table_or_flags_unavailable";
    const UP prev=re::recipient; const U32 lot=re::generationLot;
    const auto pending=re::pending_rewards::state; auto* parent=once::draw;
    once::Draw scope{}; scope.site=once::Menu;
    const auto& g=r.g; const U32 cls=Read<U8>(LocalData()+0xC7);
    __try {
        re::recipient=g.me.player; re::generationLot=g.lot; once::draw=&scope;
        re::pending_rewards::Collect(g.me.player,g.nodes,g.count);
        if (!re::pending_rewards::state.active || re::pending_rewards::state.count>=re::pending_rewards::capacity) return "pending_scan";
        for (U32 i=0;i<g.count;++i) {
            if (!(r.cards&(1u<<i))) continue;
            once::Options(g,i,flags,cls,r.slots[i],true,salt);
            // A fixed goods row (e.g. 6420000) need not belong to any table.
            if (!r.slots[i].reason && !g.network) return "unproven_pool";
        }
        once::Match(r.slots,g.count,0,{},r.best);
        once::KeepOneClean(g,flags,cls,r.slots,r.best,true,salt);
        once::ApplyDeck(g,flags,cls,r.slots,r.best,true,salt);
    } __finally {re::recipient=prev;re::generationLot=lot;once::draw=parent;re::pending_rewards::state=pending;}
    if (!r.best.score) return "pool_exhausted";
    for (U32 i=0;i<g.count;++i) for (U32 j=0;j<i;++j)
        if ((r.cards&(1u<<i)) && (r.cards&(1u<<j)) && r.After(i)==r.After(j)) return "unresolved_duplicate";
    return nullptr;
}
inline const char* PackPlan(UP m,U32 id,Roll& r,U32 seed,ext::Ticket& ticket) noexcept {
    if(const char* why=Inspect(m,id,r,true))return why;
    if(const char* why=ext::Quote(m,id,r,seed,false,ticket))return why;
    if(ticket.owner){
        if(const char* why=ext::Propose(ticket,r))return why;
        if(ticket.rule.replace)return nullptr;
    }
    if(!ticket.owner&&(Left()==save::Waiting||(!Left()&&!Paid(0))))return "exhausted";
    r=Roll{};
    return Plan(m,id,r,seed);
}
inline bool Swap(UP n,U32 from,U32 to) noexcept {
    const LONG expected=LONG(once::Bits|from);
    return InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(n+0x28),LONG(once::Bits|to),expected)==expected;
}
inline bool Identity(const Roll& r,U32 i) noexcept {
    const UP n=r.g.nodes[i];
    return Read<U32>(n+0x78)==r.ids[i] && Read<U32>(n+0x7C)==r.serial[i] && once::Lot(n)==r.g.lot &&
        LocalPlayer()==r.g.me.player && LocalSlot(LocalData())==r.g.me.slot && once::Ours(r.g,n);
}
using ItemFn=void*(__fastcall*)(void*,const void*);
using RefreshFn=void(__fastcall*)(UP);
inline void Destroy(MenuItem& item) noexcept {
    Fn<void(__fastcall*)(void*,void*)>(merchant_sell::DestroyItemsRva)(item.b,item.b+sizeof item.b);
}
inline void Redraw(UP m) noexcept {
    // Same final two paints as 9C5DFA..9C5E0C: grid and selected proxy.
    const UP grid=m+0xE20;
    Fn<RefreshFn>(Grid)(grid);
    const int index=Read<int>(grid+0xD4,-1);
    if (index>=0 && UP(index)<Read<UP>(m+0x1AC8))
        Fn<void(__fastcall*)(UP,int)>(Focus)(grid,index);
    Fn<RefreshFn>(Detail)(m);
    Fn<RefreshFn>(Compare)(m);
}
inline bool Pay(U32 price,int& before,int& after) noexcept;
inline void Refund(U32 price) noexcept;
// price 0: one of the `left` charges; else that many runes, `paid` such rolls before it.
inline const char* Commit(UP m,U32 id,const Roll& r,U32 left,U32 price,U32 paid,int& before,int& after,const ext::Ticket* ticket=nullptr) noexcept {
    // Preserve each ChoiceViewItem and its handle. Use native value operations for
    // the owned vectors inside MenuGaItem. Never memcpy or re-construct over a live item.
    alignas(16) MenuItem old[3]{}, next[3]{};
    U32 words=0, saved=0, built=0, assigned=0;
    bool done=false, taken=false;
    __try {
        Roll check{};
        if (Inspect(m,id,check,ticket&&ticket->rule.replace) || check.g.count!=r.g.count) return "stale";
        if(ticket&&!ext::Confirm(*ticket,check,r))return "pack_changed";
        for (U32 i=0;i<r.g.count;++i) {
            const UP n=r.g.nodes[i];
            if (n!=check.g.nodes[i] || !Identity(r,i) || check.packed[i]!=r.packed[i]) return "record_changed";
            const U32 bit=1u<<i;
            if (r.equipment.changed&bit) {
                const UP view=View(m,i)+0x10;
                if (!gear::Matches(view,r.ids[i],r.equipment.origin[i].last)) return "equipment_view_changed";
                Fn<ItemFn>(Copy)(old[i].b,reinterpret_cast<void*>(view));saved|=bit;
                if (!gear::Replace(n,r.equipment,i,false)) return "equipment_record_changed";
                words|=bit;
                Fn<void*(__fastcall*)(void*,U32)>(Build)(next[i].b,r.ids[i]);built|=bit;
                if (!gear::Matches(reinterpret_cast<UP>(next[i].b),r.ids[i],r.equipment.next[i])) return "equipment_build_failed";
                continue;
            }
            if (!r.best.items[i]) continue;
            Fn<ItemFn>(Copy)(old[i].b,reinterpret_cast<void*>(View(m,i)+0x10)); saved|=1u<<i;
            if (!Swap(n,r.slots[i].old,r.After(i))) return "record_changed";
            words|=1u<<i;
            // Mine() can use the tag as proof for folded 4-6 player ownership.
            // Transfer it before the next check. Rollback makes the old tag match again.
            auto tag=once::Identity(n,r.g.me.player,r.g.me.slot);
            tag.pool=r.slots[i].pool;tag.poolMask=r.slots[i].poolMask;
            if (tag.item!=r.After(i) || tag.serial!=r.serial[i]) return "record_changed";
            once::Remember(tag);
            Fn<void*(__fastcall*)(void*,U32)>(Build)(next[i].b,r.ids[i]); built|=1u<<i;
            if (!SameCard(Read<U32>(reinterpret_cast<UP>(next[i].b)+0x54),r.After(i))) return "item_copy_failed";
        }
        if (!Window(m,id)) return "dialog_closed";
        for (U32 i=0;i<r.g.count;++i) {
            const UP v=View(m,i);
            const bool weapon=(r.equipment.changed&(1u<<i))!=0;
            const U32 word=weapon?r.After(i):r.best.items[i]?(once::Bits|r.After(i)):r.packed[i];
            if (weapon && !gear::Current(r.g.nodes[i],r.equipment,i,true)) return "equipment_record_changed";
            if (!Identity(r,i) || Read<U32>(r.g.nodes[i]+0x28)!=word || Read<U32>(v+8)!=r.ids[i]) return "record_changed";
            if (!(built&(1u<<i))) continue;
            assigned|=1u<<i;
            Fn<ItemFn>(Assign)(reinterpret_cast<void*>(v+0x10),next[i].b);
            if (weapon ? !gear::Matches(v+0x10,r.ids[i],r.equipment.next[i])
                       : !SameCard(Read<U32>(v+0x64),r.After(i))) return "assignment_failed";
        }
        if (price) {
            if (!Pay(price,before,after)) return "no_runes";
            taken=true;
        }
        if (ticket&&ticket->rule.ownBudget ? !ext::Spend(*ticket) : !save::SpendReroll(left,paid)) return "save_or_run_changed";
        done=true;
        gear::Accept(r.equipment,r.ids);
    } __finally {
        if (taken && !done) Refund(price);
        for (U32 i=0;i<r.g.count;++i) {
            const U32 bit=1u<<i;
            if (!done) {
                if ((words&bit) && (!Identity(r,i)||((r.equipment.changed&bit)?
                    !gear::Replace(r.g.nodes[i],r.equipment,i,true):!Swap(r.g.nodes[i],r.After(i),r.slots[i].old))))
                    Log("ABILITY_REROLL_UNDO_MISS|id=%08X",r.ids[i]);
                if ((assigned&bit) && Window(m,id) && Read<U32>(View(m,i)+8)==r.ids[i])
                    Fn<ItemFn>(Assign)(reinterpret_cast<void*>(View(m,i)+0x10),old[i].b);
            }
            if (built&bit) Destroy(next[i]);
            if (saved&bit) Destroy(old[i]);
        }
    }
    return nullptr;
}
inline const char* Source(const once::Group& g) noexcept {return g.object?"object":g.network?"enemy":"private";}
inline void Skip(U32 id,const char* why,U32 lot=0) noexcept {
    Log("ABILITY_REROLL_SKIP|id=%08X|lot=%u|why=%s",id,lot,why);
}
// What the ownership check saw, for a dialog it still refuses.
inline void SkipOwner(U32 id) noexcept {
    const UP mgr=Read<UP>(imageBase+reward_eligibility::pending_rewards::itemManager);
    const UP n=mgr?Fn<UP(__fastcall*)(UP,U32)>(private_menu_abi::lookupRva)(mgr,id):0;
    if (n) Log("ABILITY_REROLL_OWNER|id=%08X|type=%u|flags=%04X|owner=%u|variant=%u|slot=%u|goods=%u|src=%llX",id,Read<U32>(n+0x78)&31u,
        U32(Read<std::uint16_t>(n+0xCA)),once::Owner(n),object_choice_split::Variant(n),LocalSlot(LocalData()),once::Goods(n),
        static_cast<unsigned long long>(Read<UP>(n+0x80)));
}
// The balance is lowered only from the value just read: other threads credit runes to it.
inline bool Pay(U32 price,int& before,int& after) noexcept {
    before=after=-1;
    const UP data=LocalData();
    if (!data) return false;
    __try {
        auto* balance=reinterpret_cast<volatile LONG*>(data+::lottery::kRuneOffset);
        for (;;) {
            const LONG have=*balance;
            before=after=int(have);
            if (have<LONG(price)) return false;
            if (InterlockedCompareExchange(balance,have-LONG(price),have)!=have) continue;
            after=int(have-LONG(price));return true;
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}
inline void Refund(U32 price) noexcept {
    const UP data=LocalData();
    __try {if (data) InterlockedExchangeAdd(reinterpret_cast<volatile LONG*>(data+::lottery::kRuneOffset),LONG(price));}
    __except(EXCEPTION_EXECUTE_HANDLER) {Log("ABILITY_REROLL_REFUND_MISS|price=%u",price);}
}
// Abyss's view (= Abyss ability_reroll_abi::View). Written on the menu thread, read by Abyss's render thread.
namespace ui {
struct View {U32 size, version, shown, left, cards, dialog, rolls, price;};   // price: 0 = a charge; runes, | Poor when short
static_assert(sizeof(View)==32);
inline SRWLOCK lock=SRWLOCK_INIT;
inline View v{sizeof(View)};
inline std::atomic<std::uint64_t> seenAt{0};   // the last input check (GetTickCount64)
inline std::atomic<U32> want{0};     // the dialog handle Abyss's click was for
inline std::atomic<std::uint64_t> wantAt{0};
inline U32 armed=0;                  // menu thread: Input said pressed, Enabled answers the same pass
inline void Publish(U32 dialog,bool can,U32 left,U32 cards,U32 price) noexcept {
    AcquireSRWLockExclusive(&lock);
    if (v.shown!=U32(can)||v.left!=left||v.cards!=cards||v.dialog!=dialog||v.price!=price) {
        v.shown=can; v.left=left; v.cards=cards; v.dialog=dialog; v.price=price; ++v.version;
    }
    ReleaseSRWLockExclusive(&lock);
    seenAt.store(GetTickCount64(),std::memory_order_release);
}
inline void Rolled() noexcept {AcquireSRWLockExclusive(&lock);++v.rolls;++v.version;ReleaseSRWLockExclusive(&lock);}
} // namespace ui
// What a probe's answer stands for: the charges left, or (paid) the rolls so far. 0 = no roll.
inline int ProbeKey(U32 left) noexcept {
    if (left==save::Waiting) return 0;
    return left?int(left):Paid(left)?int(0x10000u+(ui::v.rolls&0xFFFFu)):0;
}
struct Charge { U32 left,price; };
// Called every frame while a card menu is open. A full pack plan searches the pools and calls the pack, so its answer
// is kept for a moment. Only the button reads it: TryRoll always plans again and Commit re-checks everything.
struct Probed { UP dlg{}; U32 handle{}, generation{}, left{}; ULONGLONG until{}; bool can{}, owned{}; Charge quote{}; };
inline thread_local Probed probed{};
inline constexpr ULONGLONG ProbeMs=200;
inline bool __fastcall Probe(Impl* self,Charge* quote=nullptr) noexcept {
    // Reuse the in-place callback's integer payload (price): +N enabled, -N hidden.
    // The game owns this copy. Probe at most once per displayed count. Input always
    // re-reads the list, all flags and the other pending rewards before any edit.
    __try {
        if(pack_v1::rolls.load()){
            const ULONGLONG now=GetTickCount64();const U32 gen=pack_v1::Generation(),left=Left();
            auto& k=probed;
            if(k.dlg!=self->dlg||k.handle!=self->handle||k.generation!=gen||k.left!=left||now>=k.until){
                if(!Window(self->dlg,self->handle))return false;
                Roll r{};ext::Ticket result{};
                const char* why=PackPlan(self->dlg,self->handle,r,1,result);
                k={self->dlg,self->handle,gen,left,now+ProbeMs,!why,result.owner!=0,{result.rule.left,result.rule.price}};
            }
            if(quote&&k.owned)*quote=k.quote;
            return k.can;
        }
        const int key=ProbeKey(Left());
        if (!key || !Window(self->dlg,self->handle)) return false;
        if (self->price==0 || std::abs(self->price)!=key) {
            Roll r{};
            const char* why=Plan(self->dlg,self->handle,r,1);
            self->price=why?-key:key;
            if (why) Skip(self->handle,why,r.g.lot);
        }
        return self->price>0;
    } __except(EXCEPTION_EXECUTE_HANDLER) {Skip(self->handle,"probe_fault");self->price=-ProbeKey(Left());return false;}
}
struct NativeKey {UP vt; int key; U8 trigger, pad[3];};
inline bool __fastcall Input(Impl* self,void* arg) noexcept {
    bool can=false, pressed=false, poor=false;
    __try {
        Charge quote{0,~0u};can=Probe(self,&quote);
        const U32 left=quote.price!=~0u?quote.left:Left();
        const U32 price=can?(quote.price!=~0u?quote.price:Paid(left)?Price(save::PaidRolls()):0):0;
        poor=price&&::lottery::Runes(LocalData())<int(price);
        ui::Publish(self->handle,can,left==save::Waiting?0:left,U32(Read<UP>(self->dlg+0x1AC8)),price|(poor?Poor:0));
        NativeKey k{imageBase+KeyVt,Key,1,{}};
        pressed=Fn<bool(__fastcall*)(void*,void*)>(KeyCheck)(&k,arg);
        if (const U32 w=ui::want.exchange(0); w) {
            if (w==self->handle && GetTickCount64()-ui::wantAt.load()<1000) pressed=true;
            else Skip(w,"stale_click");
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) {Skip(self->handle,"input_fault");return false;}
    if (!pressed) return false;
    if (!can||poor) {Skip(self->handle,can?"no_runes":"pressed_unavailable");return false;}
    ui::armed=self->handle;
    return true;
}
inline bool __fastcall Enabled(Impl* self) noexcept {
    // 78DB50 asks to draw the guide: never. 78E250 asks right after Input said pressed: the same pass.
    if (ui::armed!=self->handle) return false;
    ui::armed=0;
    return Probe(self);
}
inline const char* TryRoll(UP m,U32 id) noexcept {
    probed={};   // the cards or the charges are about to change
    U32 left=Left(),paid=save::PaidRolls(),price=Paid(left)?Price(paid):0;
    const bool extended=pack_v1::rolls.load()!=0;
    if (!extended&&(left==save::Waiting || (!left && !price))) return left?"run_pending":"exhausted";
    LARGE_INTEGER t{}; QueryPerformanceCounter(&t);
    U32 salt=t.LowPart^(left*0x9E3779B9u)^id;
    salt=(salt^(salt>>16))*0x7feb352du; salt=(salt^(salt>>15))*0x846ca68bu;
    Roll r{};ext::Ticket ticket{};
    if (const char* why=extended?PackPlan(m,id,r,salt^(salt>>16),ticket):Plan(m,id,r,salt^(salt>>16))) return why;
    if(ticket.owner){left=ticket.rule.left;price=ticket.rule.price;paid=ticket.orb.paid;}
    if(!ticket.rule.replace)gear::PrepareRoll(m,r.g,r.cards,r.packed,salt,r.equipment);
    if(ticket.owner)for(U32 i=0;i<r.g.count;++i)ticket.orb.next[i]=r.After(i);
    int before=0,after=0;
    if (const char* why=Commit(m,id,r,left,price,paid,before,after,ticket.owner?&ticket:nullptr)) return why;
    char weapons[512]{};gear::Describe(r.equipment,weapons);
    const auto* s=r.slots;
    Log("ABILITY_REROLL|id=%08X|source=%s|lot=%u|slot=%u|1=%u->%u/pool=%u/mask=%X|2=%u->%u/pool=%u/mask=%X|3=%u->%u/pool=%u/mask=%X|left=%u%s",
        id,Source(r.g),r.g.lot,r.g.me.slot,s[0].old,r.After(0),s[0].pool,s[0].poolMask,
        s[1].old,r.After(1),s[1].pool,s[1].poolMask,s[2].old,r.After(2),s[2].pool,s[2].poolMask,price?0u:left-1,weapons);
    if (price) Log("ABILITY_REROLL_PAID|id=%08X|price=%u|runes=%d->%d|n=%u",id,price,before,after,paid+1);
    Redraw(m);
    ui::Rolled();
    return nullptr;
}
inline void __fastcall Press(Impl* self) noexcept {
    __try {
        if (const auto* why=TryRoll(self->dlg,self->handle)) Skip(self->handle,why);
    } __except(EXCEPTION_EXECUTE_HANDLER) {Skip(self->handle,"native_fault");}
}
// KeyGuideString return by hidden output pointer (7A88D0). The static native
// factory 7A9610 delegates to 7A9520. Use that overload with a live label.
inline void Format(wchar_t (&buf)[48],const wchar_t* pattern,U32 n) noexcept {
    const auto len=pattern?wcsnlen_s(pattern,32):0;
    if (len>=2 && len<32 && pattern[len-1]==L'N' && pattern[len-2]==L' ')
        swprintf_s(buf,L"%.*ls%u",int(len-1),pattern,n);
    else swprintf_s(buf,L"Reroll %u",n);
}
inline void* __fastcall Render(Impl*,void* out) noexcept {
    const UP repo=Read<UP>(imageBase+0x3C246A8);
    const UP raw=repo?Fn<merchant_sell::MsgFn>(merchant_sell::MsgGetRva)(repo,200,TextId,0):0;
    wchar_t buf[48]{};
    Format(buf,reinterpret_cast<const wchar_t*>(raw),Left());
    // Same owned text form as 7AB79B..7AB7BD, copied by the native KeyGuideString ctor.
    merchant_sell::Text text{};
    Fn<void*(__fastcall*)(void*,UP,const wchar_t*)>(StringCtor)(text.b+8,Read<UP>(imageBase+0x3C2DA78),buf);
    *reinterpret_cast<UP*>(text.b+0x38)=~UP(0);
    Fn<void*(__fastcall*)(void*,int,bool,void*,bool)>(Label)(out,Key,false,text.b,true);
    merchant_sell::DropText(text);
    return out;
}
template<auto Callback> inline void Make(NativeFn& f,UP m,U32 id) noexcept {
    using namespace merchant_sell;
    static const void* const vt[]={reinterpret_cast<const void*>(&ImplCopy),reinterpret_cast<const void*>(&ImplMove),
        reinterpret_cast<const void*>(Callback),reinterpret_cast<const void*>(&ImplType),
        reinterpret_cast<const void*>(&ImplDelete),reinterpret_cast<const void*>(&ImplGet)};
    InitFn(f,vt,m,id);
}
using RegisterFn=void(__fastcall*)(UP,void*,void*,void*);
inline void __fastcall Hook(UP m,void* item,void* press,void* enabled) {
    Fn<RegisterFn>(Register)(m,item,press,enabled);
    const U32 id=Read<U32>(m+0xDE8);
    __try {
        Roll r{};
        const bool extended=pack_v1::rolls.load()!=0;
        if (const char* why=Inspect(m,id,r,extended)) {
            Skip(id,why,r.g.lot);
            if (!strcmp(why,"ownership_or_chain")) SkipOwner(id);
            return;
        }
        ext::Ticket ticket{};
        if(extended)if(const char* why=ext::Quote(m,id,r,0,true,ticket)){Skip(id,why,r.g.lot);return;}
        const U32 left=ticket.owner?ticket.rule.left:Left();
        if (!left && !(ticket.owner?ticket.rule.price!=0:Paid(left))) {Skip(id,"exhausted",r.g.lot);return;}
        if (left==save::Waiting) Skip(id,"run_pending",r.g.lot);
        // Register even during restore. Enabled stays false until the run is identified.
        NativeFn pair[2]{}, label{}, action{}, can{};
        Make<Render>(label,m,id); Make<Press>(action,m,id); Make<Enabled>(can,m,id);
        const U8 trigger=1;
        Fn<void*(__fastcall*)(void*,int,const U8*,NativeFn*)>(Guide)(pair,Key,&trigger,&label);
        merchant_sell::ResetFn(pair[0]); Make<Input>(pair[0],m,id);   // v3: our input check wraps the native one
        Fn<RegisterFn>(Register)(m,pair,&action,&can);
        merchant_sell::ResetFn(pair[1]); merchant_sell::ResetFn(pair[0]);
    } __except(EXCEPTION_EXECUTE_HANDLER) {Skip(id,"guide_fault");}
}
constexpr U8 call[]={0xE8,0x00,0x65,0xDC,0xFF};
struct Guard {UP rva; U8 n,b[12];};
constexpr Guard guards[]={
    {0x9C6050,10,{0x48,0x89,0x5C,0x24,0x18,0x55,0x56,0x57,0x41,0x54}},
    {0x9C61C9,5,{0xE8,0x92,0xFC,0xFF,0xFF}},
    {0x9C712A,5,{0xE8,0x51,0x26,0xEF,0xFF}},
    {Register,9,{0x40,0x55,0x53,0x56,0x57,0x41,0x56,0x41,0x57}},
    {Guide,5,{0xE9,0xD9,0x06,0x98,0xFF}},
    {Label,10,{0x48,0x89,0x5C,0x24,0x10,0x48,0x89,0x6C,0x24,0x18}},
    {merchant_sell::MsgGetRva,5,{0xE9,0xD0,0x38,0x07,0x01}},
    {StringCtor,10,{0x48,0x89,0x5C,0x24,0x10,0x48,0x89,0x6C,0x24,0x18}},
    {merchant_sell::StrDtorRva,11,{0x48,0x8D,0x05,0xC1,0x93,0xA8,0,0x48,0x89,0x01,0xC3}},
    {Build,10,{0x48,0x89,0x5C,0x24,0x10,0x48,0x89,0x74,0x24,0x18}},
    {Copy,10,{0x48,0x89,0x5C,0x24,0x18,0x48,0x89,0x74,0x24,0x20}},
    {Assign,5,{0xE9,0xBC,0x77,0x8C,0x01}},
    {merchant_sell::DestroyItemsRva,10,{0x48,0x3B,0xCA,0x74,0x7A,0x48,0x89,0x4C,0x24,0x08}},
    {Grid,6,{0x40,0x53,0x48,0x83,0xEC,0x60}},
    {Focus,5,{0xE9,0x30,0xB9,0xBA,0x00}},
    {0x781A50,7,{0x8B,0x81,0xD4,0,0,0,0xC3}},
    {Detail,5,{0xE9,0x67,0x60,0xC2,0x06}},
    {Compare,5,{0xE9,0x12,0x44,0x10,0x05}},
    {KeyCheck,5,{0xE9,0xB0,0xDA,0xF5,0x00}}
};
// RestoredLegendaryStones.dll (MMV) MinHooks 8B7FC0 for its own stone. It usually installs after Core; when Core comes later (3 of 44
// player packages, 2 launches here) the bytes are its jump, and the whole feature stayed off for that session. Core only
// calls the function, and calls through that hook in every other session, so its jump is as good as the original bytes.
inline bool HookedBy(UP rva,HMODULE owner) noexcept {
    if (!owner) return false;
    UP at=imageBase+rva;
    for (int hop=0;hop<4;++hop) {
        if (Read<U8>(at)==0xE9) at=at+5+std::int64_t(Read<int>(at+1));
        else if (Read<std::uint16_t>(at)==0x25FF) at=Read<UP>(at+6+std::int64_t(Read<int>(at+2)));
        else return false;
        HMODULE in{};
        if (at && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(at),&in) && in==owner) return true;
    }
    return false;
}
constexpr UP Relay=0xFFA0, End=0xFFB0; // after AllKnowingOath. Core protects + flushes the entire 64K page.
inline bool Prepare(U8* memory,UP start,std::vector<Patch>& patches) {
    for (const auto& g:guards) if (!ExactGuard(g.rva,g.b,g.n)) {
        if (g.rva==Assign && HookedBy(Assign,GetModuleHandleW(L"RestoredLegendaryStones.dll"))) {Log("ABILITY_REROLL_THROUGH|guard=%llX|by=stones",static_cast<unsigned long long>(g.rva));continue;}
        Log("ABILITY_REROLL_DISABLED|guard=%llX",static_cast<unsigned long long>(g.rva));return false;
    }
    if (Read<UP>(imageBase+KeyVt+0x10)!=imageBase+KeyCheck) {Log("ABILITY_REROLL_DISABLED|key_vt");return false;}
    if (!ExactGuard(Site,call,sizeof call)||!std::all_of(memory+Relay,memory+End,[](U8 b){return !b;})) {
        Log("ABILITY_REROLL_DISABLED|call_or_relay");return false;
    }
    Code c; c.absolute(reinterpret_cast<UP>(&Hook));
    auto p=JumpPatch(imageBase+Site,call,sizeof call,start+Relay);
    if (!p.address||c.b.size()>End-Relay) {Log("ABILITY_REROLL_DISABLED|range");return false;}
    memcpy(memory+Relay,c.b.data(),c.b.size());p.after[0]=0xE8;patches.push_back(p);
    Log("ABILITY_REROLL_READY|call=9C668B|key=D3|ui=abyss");
    return true;
}
} // namespace ability_reroll

// Abyss ( v3): the control's state. 1 = the dialog took input in the last 250 ms (out filled); 0 = none / wrong size.
extern "C" __declspec(dllexport) U32 __cdecl EldenNR_AbilityRerollPollV1(ability_reroll::ui::View* out) noexcept {
    namespace ui=ability_reroll::ui;
    if (!out||out->size!=sizeof(ui::View)) return 0;
    AcquireSRWLockShared(&ui::lock);
    const U32 size=out->size; *out=ui::v; out->size=size;
    ReleaseSRWLockShared(&ui::lock);
    const std::uint64_t seen=ui::seenAt.load(std::memory_order_acquire);
    return seen && GetTickCount64()-seen<250 ? 1u : 0u;
}
// Abyss: a click on the control for dialog `dialog` (View::dialog); the dialog's next input check takes it.
extern "C" __declspec(dllexport) U32 __cdecl EldenNR_AbilityRerollPressV1(U32 dialog) noexcept {
    namespace ui=ability_reroll::ui;
    if (!dialog) return 0;
    ui::wantAt.store(GetTickCount64()); ui::want.store(dialog);
    Log("ABILITY_REROLL_CLICK|id=%08X",dialog);
    return 1;
}
