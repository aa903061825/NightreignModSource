#pragma once
// 夜王房预载本体。窗口、频率、去重和输出均只依赖传入的样本、时钟和 sink。
#include "DmNightlordEntry.h"
#include "DmNightlordTargets.h"
#include "DmBossBodyTrace.h"
#include <vector>

namespace dm::nllord {
using U64 = unsigned long long;
struct Body {
    std::size_t index = 0;  // kIds 中的查询键，未必和槽里现在的 +214 相同
    U64 chr = 0, slot = 0;
    std::uint32_t stored = 0, npc = 0;
    int hp = 0, maximum = 0, enabled = -1, backread = -1, own = -1, group = -1, pick = -1;
    bool hpOk = false, npcOk = false, storedOk = false, relOk = false;
    bool idle = false, alive = false, alert = false, changed = false, skipped = false;
    bossbody::Vec rel;
    float distance = -1;

    // 604224 divss -> 59b34e ucomiss/jp/jne。0/0 无序，不能算倒下。
    bool Down() const noexcept { return pick == 1 && hpOk && hp == 0 && maximum != 0; }
    bool SameExceptControl(const Body& b) const noexcept {
        // 坐标随状态带出，单纯走动不产生新行。
        return hpOk == b.hpOk && hp == b.hp && maximum == b.maximum && enabled == b.enabled &&
            backread == b.backread && group == b.group && pick == b.pick &&
            npcOk == b.npcOk && npc == b.npc && storedOk == b.storedOk && stored == b.stored;
    }
};
struct Frame {
    static constexpr unsigned kCapacity = 256;   // 先留全部 162 个树命中，再补同 ID 的其它槽
    std::array<Body,kCapacity> bodies{};
    std::array<unsigned,kCapacity> copies{}, first{};
    unsigned count = 0;
    bool partial = false;

    void Clear() noexcept { count = 0; copies.fill(0); partial = false; }
    const Body* Find(std::size_t index,U64 chr) const noexcept {
        if (!copies[index]) return nullptr;
        for (unsigned i = first[index]; i < count; ++i) {
            const auto& b = bodies[i];
            if (b.index == index && b.chr == chr) return &b;
            if (copies[index] == 1) break;
        }
        return nullptr;
    }
    void Add(const Body& b) noexcept {
        if (count == kCapacity) { partial = true; return; }
        if (!copies[b.index]++) first[b.index] = count;
        bodies[count++] = b;
    }
};
inline void Format(char* line,std::size_t size,std::uint32_t id,const char* why,const Body& b,unsigned copies,bool alert = false) noexcept {
    bossbody::Text t(line,size);
    t.Add("%s why=%s id=%u chr=%llx pick=%d n=%u",alert ? "NL_LORD_DOWN_EARLY" : "NL_LORD",why,id,b.chr,b.pick,copies);
    if (!b.storedOk) t.Add(" stored=?");
    else if (b.stored != id) t.Add(" stored=%u",b.stored);
    if (b.npcOk) t.Add(" npc=%u",b.npc); else t.Add(" npc=?");
    if (b.hpOk) t.Add(" hp=%d/%d",b.hp,b.maximum); else t.Add(" hp=?");
    t.Add(" en=%d br=%d own=%d grp=%d",b.enabled,b.backread,b.own,b.group);
    t.Vector("rel",b.relOk,b.rel);
    if (b.distance >= 0) t.Add(" dist=%.1f",double(b.distance)); else t.Add(" dist=?");
    if (alert) t.Add(" alive=%u",b.alive ? 1u : 0u);
}

template<const auto& Targets> class TrackerFor {
    static_assert(Targets.size() <= Frame::kCapacity);
public:
    static constexpr U64 kInterval = 1000, kTail = 15000;
    static constexpr unsigned kControlLimit = 8;
    // 常规行封顶后，仍给每个 ID 单独留一次早倒，给两个旗标各留一整份快照。
    static constexpr unsigned kChanges = 320, kMaxLines = kChanges + unsigned(Targets.size()) + 2*(1+Frame::kCapacity) + 1;
    using Phase = nlentry::Tracker::Phase;
    bool Active() const noexcept { return active_; }

    // now 是工作线程毫秒时钟，clock 返回纳秒。旗标夹在两拍之间时用下一次合法采样，记录偏差。
    template<class Read,class Control,class Clock,class Sink>
    void Tick(Phase before,Phase after,U64 now,const nlentry::Sample& s,Read&& read,Control&& control,Clock&& clock,Sink&& sink) {
        if (after == Phase::Open && before != Phase::Open) {
            stats_ = {}; flags_[0] = {}; flags_[1] = {};
            for (auto& h : history_) h = {};
            frames_[last_].Clear(); begin_ = now; active_ = true;
        }
        if (!active_) return;
        const bool expired = flags_[1].seen && now - flags_[1].at >= kTail;
        // settled / timeout 同一拍可能先有 NL_FLAG 才有 NL_END。回圆桌的旗标不属于该局。
        if (!expired && !s.roundtable && s.flagsValid) {
            for (unsigned i = 0; i < 2; ++i)
                if (!flags_[i].seen && (s.day & (1u << (10+i)))) flags_[i] = {true,true,now};
        }
        if (after != Phase::Open || expired) {
            // NL_END 或 15 秒期限到了不再读。特别短的窗口仍交出最近一拍，lag_ms 为负。
            if (flags_[0].pending || flags_[1].pending) {
                const U64 start = clock();
                Snapshots(frames_[sample_],stats_.last,sink);
                stats_.total += clock() - start;
            }
            Finish(now,after == Phase::Open ? "7511+15s" : "NL_END",sink);
            active_ = false;
            return;
        }
        if (stats_.samples && now - stats_.last < kInterval) return;
        const U64 start = clock();
        sample_ = 1-last_;
        auto& next = frames_[sample_];
        next.Clear();
        read(next);
        Classify(next,frames_[last_],s.flagsValid && !flags_[0].seen);
        Controls(next,frames_[last_],control);
        if (stats_.samples) stats_.gap = std::min(stats_.gap,now - stats_.last);
        ++stats_.samples; stats_.last = now;
        if (next.partial) ++stats_.partial;
        Observe(next,frames_[last_],sink);
        Snapshots(next,now,sink);
        // 整拍不可读不能伪造一批消失再重现。
        if (!next.partial || next.count) last_ = sample_;
        const U64 spent = clock() - start;
        stats_.total += spent; stats_.peak = std::max(stats_.peak,spent);
    }

private:
    struct Flag { bool seen = false, pending = false; U64 at = 0; } flags_[2];
    struct Stats {
        U64 last = 0, gap = ~0ULL, total = 0, peak = 0;
        U64 controls = 0, maxControls = 0;
        unsigned samples = 0, partial = 0, lines = 0, changes = 0, dropped = 0;
    } stats_;
    bool active_ = false;
    U64 begin_ = 0;
    unsigned last_ = 0, sample_ = 0; // 比较基准、最近一次实际采样（即便整拍不可读）
    Frame frames_[2];
    // 初始血量按 ID 锚定第一次看到的本体。活过与否按 (ID, ChrIns) 分开，
    // 即使消失后回来也保留。只有换本体或重号且读到过正血量才需要额外存储。
    struct History {
        U64 first = 0;
        int hp = 0, maximum = 0;
        bool hpOk = false, alive = false, alerted = false;
        std::vector<U64> othersAlive;
        void Visit(Body& b) {
            if (!first) first = b.chr;
            const bool positive = b.hpOk && b.hp > 0;
            if (first == b.chr) {
                if (!hpOk && b.hpOk) { hp = b.hp; maximum = b.maximum; hpOk = true; }
                alive |= positive;
                b.alive = alive;
            } else {
                b.alive = std::find(othersAlive.begin(),othersAlive.end(),b.chr) != othersAlive.end();
                if (positive && !b.alive) { othersAlive.push_back(b.chr); b.alive = true; }
            }
        }
    };
    std::array<History,Targets.size()> history_{};

    void Classify(Frame& f,const Frame& prev,bool beforeGate) {
        for (unsigned j = 0; j < f.count; ++j) {
            auto& b = f.bodies[j];
            const auto i = b.index;
            auto& h = history_[i];
            h.Visit(b);
            const bool candidate = Targets[i]/1000 == 19018;
            b.idle = candidate && f.copies[i] == 1 && b.pick == 1 && b.storedOk && b.stored == Targets[i] &&
                b.enabled == 0 && b.chr == h.first && b.hpOk && b.hp == h.hp && b.maximum == h.maximum;
            b.alert = beforeGate && !h.alerted && b.Down() && (!candidate || b.alive || b.enabled == 1);
            if (b.alert) h.alerted = true;
            const auto* old = prev.Find(i,b.chr);
            // 恢复初始值或重新禁用的这一拍也要留明细，之后继续计数。
            b.changed = b.idle ? (prev.copies[i] && (!old || !old->idle)) :
                (!old || f.copies[i] != prev.copies[i] || !b.SameExceptControl(*old));
        }
    }

    template<class Control> void Controls(Frame& f,const Frame& prev,Control& control) {
        // 每拍共用一份预算。早倒优先，其次变化，再跟踪其余明细的归属变化。
        // 快照复用本拍结果，关窗补快照也不能再调用游戏。
        const U64 start = stats_.controls;
        unsigned attempts = 0;
        for (unsigned pass = 0; pass < 3; ++pass) {
            for (unsigned j = 0; j < f.count; ++j) {
                auto& b = f.bodies[j];
                if (!b.slot || (b.idle && !b.changed && !b.alert)) continue;
                if ((b.alert ? 0u : b.changed ? 1u : 2u) != pass) continue;
                if (attempts >= kControlLimit) { b.own = -1; b.skipped = true; continue; }
                ++attempts;
                b.own = control(b,stats_.controls);
                const auto* old = prev.Find(b.index,b.chr);
                if (old && !old->skipped && b.own != old->own) b.changed = true;
            }
        }
        stats_.maxControls = std::max(stats_.maxControls,stats_.controls-start);
    }

    template<class Sink> void Change(const char* line,Sink& sink) {
        if (stats_.changes >= kChanges) { ++stats_.dropped; return; }
        ++stats_.changes; ++stats_.lines; sink(line);
    }
    struct IdleCount {
        unsigned count = 0, picked = 0, ready = 0, full = 0, zero = 0, other = 0;
        bool operator==(const IdleCount&) const = default;
    };
    static IdleCount Count(const Frame& f) noexcept {
        IdleCount idle;
        for (unsigned j = 0; j < f.count; ++j) {
            const auto& b = f.bodies[j];
            if (b.idle) {
                ++idle.count;
                if (b.pick == 1) ++idle.picked;
                if (b.backread == 1) ++idle.ready;
                if (b.maximum > 0 && b.hp == b.maximum) ++idle.full;
                else if (b.maximum > 0 && b.hp == 0) ++idle.zero;
                else ++idle.other;  // 含 0/0、最大血量为 0、过量及其它原始值
            }
        }
        return idle;
    }
    template<class Sink> void Observe(const Frame& f,const Frame& prev,Sink& sink) {
        char line[384];
        const bool snap = flags_[0].pending || flags_[1].pending;
        for (unsigned j = 0; j < f.count; ++j) {
            const auto& b = f.bodies[j];
            const auto i = b.index;
            const auto n = f.copies[i];
            const auto* old = prev.Find(i,b.chr);
            const char* why = old ? "state" : "new";
            if (b.alert) {
                Format(line,sizeof line,Targets[i],"pre7510",b,n,true);
                ++stats_.lines; sink(line);
            }
            if (!b.changed || (snap && !b.idle)) continue;
            Format(line,sizeof line,Targets[i],why,b,n);
            Change(line,sink);
        }
        if (f.partial) return;
        for (unsigned j = 0; j < prev.count; ++j) {
            const auto& b = prev.bodies[j];
            if (b.idle || f.Find(b.index,b.chr)) continue;
            Format(line,sizeof line,Targets[b.index],"gone",b,prev.copies[b.index]);
            Change(line,sink);
        }
        const auto idle = Count(f);
        if (!snap && idle != Count(prev)) {
            std::snprintf(line,sizeof line,"NL_LORD_IDLE idle=%u picked=%u ready=%u full=%u zero=%u other=%u",
                idle.count,idle.picked,idle.ready,idle.full,idle.zero,idle.other);
            Change(line,sink);
        }
    }
    template<class Sink> void Snapshots(const Frame& f,U64 now,Sink& sink) {
        for (unsigned i = 0; i < 2; ++i) {
            auto& flag = flags_[i];
            if (!flag.pending) continue;
            flag.pending = false;
            char line[384];
            const auto idle = Count(f);
            std::snprintf(line,sizeof line,"NL_LORD_SNAP flag=%u lag_ms=%lld bodies=%u idle=%u picked=%u ready=%u partial=%u full=%u zero=%u other=%u",
                7510+i,static_cast<long long>(now)-static_cast<long long>(flag.at),f.count,idle.count,idle.picked,idle.ready,
                f.partial ? 1u : 0u,idle.full,idle.zero,idle.other);
            ++stats_.lines; sink(line);
            for (unsigned j = 0; j < f.count; ++j) {
                const auto& b = f.bodies[j];
                if (b.idle) continue;
                Format(line,sizeof line,Targets[b.index],i ? "7511" : "7510",b,f.copies[b.index]);
                ++stats_.lines; sink(line);
            }
        }
    }
    template<class Sink> void Finish(U64 now,const char* reason,Sink& sink) {
        char line[384];
        std::snprintf(line,sizeof line,"NL_LORD_COST end=%s window_ms=%llu probes=%u last_ms=%llu min_gap_ms=%llu cpu_us=%llu max_us=%llu lines=%u dropped=%u partial=%u controls=%llu max_controls=%llu",
            reason,now-begin_,stats_.samples,stats_.last-begin_,stats_.samples > 1 ? stats_.gap : 0ULL,
            stats_.total/1000,stats_.peak/1000,stats_.lines+1,stats_.dropped,stats_.partial,stats_.controls,stats_.maxControls);
        sink(line);
    }
};
using Tracker = TrackerFor<kIds>;
}
