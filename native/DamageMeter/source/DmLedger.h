#pragma once
#include "DmGame.h"
#include <algorithm>
#include <array>
#include <utility>

namespace dm {
// Worker-owned accumulation. Popup filtering never changes lifetime counters.

// 异常积累有两条来源：钩子（近战，命中前后读，准确）和工作线程轮询（法术、弹体的积累不在命中函数里写）。
// 轮询看到的变化先和钩子报过的、别人那台同步过来的（Synced）抵掉，剩下的只有在本机前后 kClaimMs 内打中过这个敌人时才算自己的，否则不认。
// （以前没有 Synced，队友打出的积累和触发经网络同步到本机，本机 350ms 内也打中过就算成本机的；异常流队友很明显）
// 异常持续伤害的施加者常常对不上玩家（叠层中毒、腐败由抗性模块施加）：这一跳按异常记下，
// 这个敌人身上这种异常最近一次触发是本机打出的，就算本机的；否则进未归属。
class Ledger {
    struct Candidate { U64 target = 0, amount = 0, at = 0; bool used = false; };
    struct Change { U64 target = 0, at = 0; int ailment = -1; std::uint32_t buildup = 0, procs = 0; float fraction = 0; };
    struct ProcOwner { U64 target = 0, at = 0; int ailment = -1; bool local = false; };
    struct Deferred { U64 target = 0, at = 0, amount = 0; int ailment = -1; };
    struct Hit { U64 target = 0, at = 0; };
    std::array<Candidate,32> candidates_{};
    std::size_t nextCandidate_ = 0;
    std::array<Change,64> reported_{}, pending_{}, synced_{};
    std::array<ProcOwner,64> owners_{};
    std::array<Deferred,64> deferred_{};
    std::array<Hit,32> hits_{};   // 本机最后一次直接打中某个敌人的时刻
    static U64 Gap(U64 a,U64 b) noexcept { return a > b ? a - b : b - a; }
    // 空位优先，满了挤掉最旧的
    template<class T,std::size_t N> static T& Slot(std::array<T,N>& list) noexcept {
        for (auto& x : list) if (!x.target) return x;
        return *std::min_element(list.begin(),list.end(),[](const T& a,const T& b) { return a.at < b.at; });
    }
    void Add(int stat,U64 amount) noexcept { total[stat] = SaturatingAdd(total[stat],amount); }
    bool HitNear(U64 target,U64 at) const noexcept {
        for (const auto& h : hits_) if (h.target == target && Gap(h.at,at) <= kClaimMs) return true;
        return false;
    }
    void NoteProc(U64 target,int ailment,bool local,U64 now) noexcept {
        for (auto& o : owners_) if (o.target == target && o.ailment == ailment) { o.local = local; o.at = now; return; }
        Slot(owners_) = {target,now,ailment,local};
    }
    bool LocalProc(U64 target,int ailment,U64 now) const noexcept {
        for (const auto& o : owners_) if (o.target == target && o.ailment == ailment) return o.local && now >= o.at && now - o.at <= kHoldMs[ailment];
        return false;
    }
    // 本机的一次积累／触发：记数、跳百分比或爆发、记下这次触发是本机的
    void Credit(U64 target,int ailment,std::uint32_t buildup,std::uint32_t procs,float fraction,const ui::Settings& settings,U64 now) {
        Add(BuildBleed+ailment,buildup); Add(ProcBleed+ailment,procs); split.Proc(target,ailment,procs);
        if (procs) NoteProc(target,ailment,true,now);
        if (settings.statusPopups) popups.Status(target,ailment,fraction,procs != 0,now);
    }
    void CreditDot(U64 target,int ailment,U64 amount,const ui::Settings& settings,U64 now) {
        Add(Damage,amount); Add(Dot,amount); split.Dot(target,amount); ++dotClaims;
        if (settings.statusPopups) popups.AilmentDamage(target,ailment,amount,now);
    }
    // a 减去 list 里能抵掉的部分（同目标同异常、时间相近）
    static void Cancel(Change& a,std::array<Change,64>& list) noexcept {
        for (auto& b : list) {
            if (!b.target || b.target != a.target || b.ailment != a.ailment || Gap(a.at,b.at) > kCancelMs) continue;
            const auto build = std::min(a.buildup,b.buildup), procs = std::min(a.procs,b.procs);
            a.buildup -= build; b.buildup -= build; a.procs -= procs; b.procs -= procs;
            if (!b.buildup && !b.procs) b = {};
            if (!a.buildup && !a.procs) return;
        }
    }
public:
    static constexpr U64 kClaimMs = 350, kCancelMs = 600, kSettleMs = 80, kPendingMs = 450, kDeferMs = 450;
    // 一次触发后这种异常的伤害还算谁的：出血、冻伤等是一下的爆发；中毒、腐败、咒死按叠层持续时间（中毒 80 秒、腐败 30 秒）留余量
    static constexpr U64 kHoldMs[kAilments] = {3000, 3000, 90000, 45000, 3000, 3000, 35000};
    Counters total;
    detail::Detail split;   // total 的本机伤害、触发按来源和目标分开的那份；每次发布累计时整份取走
    PopupCache popups;
    U64 procLinks = 0, procAmbiguous = 0, polledClaims = 0, polledDropped = 0, dotClaims = 0, dotUnclaimed = 0, syncedChanges = 0;
    void Apply(const game::Event& event,const ui::Settings& settings,U64 now) {
        auto add = [&](int stat,U64 amount) { Add(stat,amount); };
        if (event.kind == game::EventKind::Incoming) { add(Taken,event.amount); return; }
        if (event.kind == game::EventKind::Synced) {
            // 别人的积累／触发：抵掉已经在等的轮询变化，剩下的留着抵之后的；触发记成别人的（之后这种异常的伤害不算本机）
            for (int i = 0; i < kAilments; ++i) {
                const auto& status = event.status[static_cast<std::size_t>(i)];
                if (!status.valid) continue;
                ++syncedChanges;
                if (status.procs) NoteProc(event.target,i,false,now);
                Change theirs{event.target,now,i,status.buildup,status.procs,status.fraction};
                Cancel(theirs,pending_);
                if (theirs.buildup || theirs.procs) Slot(synced_) = theirs;
            }
            return;
        }
        if (event.kind == game::EventKind::Unattributed) {
            U64 plain = event.amount;
            for (int i = 0; i < kAilments; ++i) {
                const U64 part = std::min<U64>(event.ailmentDamage[static_cast<std::size_t>(i)],plain);
                if (!part) continue;
                plain -= part;
                if (LocalProc(event.target,i,now)) { CreditDot(event.target,i,part,settings,now); continue; }
                Slot(deferred_) = {event.target,now,part,i};   // 触发可能还在轮询里没认领：等一会儿再定
            }
            add(Unattr,plain); return;
        }
        if (event.direct && event.amount) {
            Hit* hit = nullptr;
            for (auto& h : hits_) if (h.target == event.target) { hit = &h; break; }
            if (!hit) hit = &Slot(hits_);
            *hit = {event.target,now};
        }
        add(Damage,event.amount);
        if (event.dot) split.Dot(event.target,event.amount);
        else split.Hit(event.target,event.summon ? detail::SummonHit : event.skill ? detail::Art : event.source,event.attack,event.weapon,event.amount,event.direct);
        if (event.direct && event.amount) add(Hits,1);
        add(TeamPoise,event.poise);
        if (event.broke) add(TeamBreaks,1);
        if (event.kill) add(Kills,1);
        if (event.summon) add(Summon,event.amount);
        if (event.dot) add(Dot,event.amount);
        for (int i = 0; i < 5; ++i) add(Phys+i,event.types[static_cast<std::size_t>(i)]);
        // 异常结算的那部分单独跳异常颜色的数字，剩下的才进普通伤害数字
        U64 plain = event.amount;
        for (int i = 0; i < kAilments; ++i) {
            const U64 part = std::min<U64>(event.ailmentDamage[static_cast<std::size_t>(i)],plain);
            if (!part) continue;
            plain -= part;
            if (settings.statusPopups) popups.AilmentDamage(event.target,i,part,now);
        }
        // 致命一击附带的最大生命值伤害拆出来单独跳，这一下打死了就把「击杀」写在它旁边
        const U64 share = event.skill ? 0 : std::min<U64>(event.critShare,plain);
        if (share && settings.popups) {
            popups.SkillDamage(event.target,SkillCrit,share,event.kill,event.summon,now);
            if (plain > share) popups.Damage(event.target,plain - share,false,event.summon,now,ui::Settings::kMergeMs[std::clamp(settings.popupMerge,0,3)]);
        }
        // 技艺伤害（重演的重放、破标）单独一条带名字，不和普通伤害合并，也不当异常爆发的伤害候选
        else if (settings.popups && plain && event.skill) popups.SkillDamage(event.target,event.skill,plain,event.kill,event.summon,now);
        else if (settings.popups && plain) popups.Damage(event.target,plain,event.kill,event.summon,now,ui::Settings::kMergeMs[std::clamp(settings.popupMerge,0,3)]);
        if (event.secondary && event.amount && !event.skill) candidates_[nextCandidate_++ % candidates_.size()] = {event.target,event.amount,now,false};
        for (int i = 0; i < kAilments; ++i) {
            const auto& status = event.status[static_cast<std::size_t>(i)];
            if (!status.valid) continue;
            Credit(event.target,i,status.buildup,status.procs,status.fraction,settings,now);
            // 轮询也会看到这次变化：先抵掉已经在等的，剩下的留着抵之后的
            Change mine{event.target,now,i,status.buildup,status.procs,status.fraction};
            Cancel(mine,pending_);
            if (mine.buildup || mine.procs) Slot(reported_) = mine;
        }
        ClearReserved(total);
    }
    void AddAggro(U64 ms) noexcept { Add(AggroMs,ms); }
    void Observe(const game::ResistObservation& o,U64 now) {
        if (o.ailment < 0 || o.ailment >= kAilments) return;
        Change seen{o.target,now,o.ailment,o.buildup,o.procs,o.fraction};
        Cancel(seen,reported_);
        if (seen.buildup || seen.procs) Cancel(seen,synced_);
        if (!seen.procs && seen.buildup <= 2) return;   // 钩子和轮询之间的自然衰减零头
        Slot(pending_) = seen;
    }
    void Tick(U64 now,const ui::Settings& settings) {
        for (auto& c : pending_) {
            if (!c.target || now < c.at || now - c.at < kSettleMs) continue;
            if (HitNear(c.target,c.at)) { Credit(c.target,c.ailment,c.buildup,c.procs,c.fraction,settings,now); ++polledClaims; c = {}; continue; }
            if (now - c.at < kPendingMs) continue;
            if (c.procs) NoteProc(c.target,c.ailment,false,now);   // 别人（或说不清）的触发：之后这种异常的伤害不算本机
            ++polledDropped; c = {};
        }
        for (auto& c : reported_) if (c.target && (now < c.at || now - c.at > kCancelMs)) c = {};
        for (auto& c : synced_) if (c.target && (now < c.at || now - c.at > kCancelMs)) c = {};
        for (auto& d : deferred_) {
            if (!d.target) continue;
            if (LocalProc(d.target,d.ailment,now)) { CreditDot(d.target,d.ailment,d.amount,settings,now); d = {}; continue; }
            if (now >= d.at && now - d.at < kDeferMs) continue;
            Add(Unattr,d.amount); ++dotUnclaimed; d = {};
        }
        ClearReserved(total);
        // Secondary native damage and ResistModule changes may enqueue in either
        // order due to nesting. Wait one worker interval, then associate only one
        // candidate with exactly one bleed/frost proc. Ambiguity leaves a name-only burst.
        for (auto& candidate : candidates_) {
            if (!candidate.target || candidate.used || now < candidate.at || now - candidate.at < 50) continue;
            if (now - candidate.at > PopupCache::kProcDamageWindow) { candidate = {}; continue; }
            int ailment = -1; U64 procAt = 0; unsigned matches = 0, damageMatches = 0;
            for (const auto& popup : popups.Entries()) if (popup.target == candidate.target && popup.proc && popup.amount == 0 && (popup.ailment == 0 || popup.ailment == 1) &&
                now >= popup.lastMs && now - popup.lastMs <= PopupCache::kProcDamageWindow) {
                ++matches; ailment = popup.ailment; procAt = popup.lastMs;
            }
            if (!matches) continue;
            for (const auto& other : candidates_) if (other.target == candidate.target && !other.used && now >= other.at && now - other.at <= PopupCache::kProcDamageWindow) ++damageMatches;
            if (matches == 1 && damageMatches == 1 && popups.ProcDamage(candidate.target,ailment,candidate.amount,std::max(now,procAt))) ++procLinks;
            else {
                ++procAmbiguous;
                for (auto& other : candidates_) if (other.target == candidate.target && now >= other.at && now - other.at <= PopupCache::kProcDamageWindow) other.used = true;
            }
            candidate.used = true;
        }
        popups.Expire(now,ui::Settings::kMergeMs[std::clamp(settings.popupMerge,0,3)]);
    }
    void ClearDisplay() { popups.Clear(); candidates_ = {}; }
};
}
