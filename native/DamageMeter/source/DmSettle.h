#pragma once
#include "DmCore.h"
#include "DmNightlordEntry.h"
#include "settle_abi.h"

namespace dm::settle {
using settle_abi::RunV1;
static_assert(offsetof(settle_abi::MateV1, steamId) == 264);
static_assert(sizeof(settle_abi::MateV1) == 272 && sizeof(RunV1) == 1104);

// 7513 可能晚于分阶段的血条收场。只给本机正在打的那一场做标记，避免换图时误标上一场。
inline bool NightlordBar(std::uint32_t map, bool phase, bool bossVisible, std::uint32_t lane, std::uint32_t published) noexcept {
    if (!bossVisible || !lane || lane != published) return false;
    return nlentry::ArenaArea(map) || ((map == 0 || map == UINT32_MAX) && phase);
}

inline FightRecord FinishedBoss(const std::vector<FightRecord>& segment, const FightRecord& boss, bool shot, bool ending) {
    auto last = SegmentSummary(segment,&boss);
    last.resultFight = boss.resultFight || shot || ending;
    return last;
}

inline int Rescues(bool read, const std::vector<LogEvent>& events) noexcept {
    if (!read) return -1;
    int count = 0;
    for (const auto& e : events) if (e.logId == 5005 && e.arg == 5) ++count;
    return count;
}

// 战斗之间也可能离队。只有身份都已确认的名单才能判定离队，读图、收不到统计包不算。
struct Member {
    U64 id = 0;
    bool local = false, present = false, team = false;
    int hero = -1, downs = -1, rescues = -1;
    char name[wire::NameBytes]{};
};
struct State {
    std::uint32_t seq = 0;
    bool haveRoster = false;
    std::vector<Member> members;

    void Observe(const std::vector<Sample>& samples, bool complete) {
        if (complete) {
            haveRoster = true;
            for (auto& m : members) m.present = false;
        }
        for (const auto& s : samples) {
            if (!s.id || (!s.local && !s.inParty)) continue; // Samples 还可能含上一局离队者的尾包
            auto it = std::find_if(members.begin(), members.end(), [&](const Member& m) { return m.id == s.id; });
            auto& m = it == members.end() ? members.emplace_back() : *it;
            m.id = s.id; m.local = s.local; m.present = true; m.team = m.team || s.hasTeam;
            if (s.hero >= 0) m.hero = s.hero;
            if (s.name[0]) CopyName(m.name, sizeof m.name, s.name, sizeof s.name);
        }
    }

    // 战绩和阵容共用这份汇总。与伤害表一样，已结各场加当前场，不再叠加含小怪的实时面板段。
    RunV1 Read(const RunRecord* run, const FightRecord* live) const {
        RunV1 out{};
        out.size = sizeof out; out.seq = seq;
        for (auto& m : out.mates) {
            m.hero = m.downs = m.rescues = -1;
            m.poise = m.aggroMs = -1;
        }
        if (!run || run->serial != seq) return out;
        auto all = live ? SegmentSummary(run->fights, live) : run->Summary();
        for (auto& row : all.rows) {
            if (haveRoster && !row.local) row.inParty = false; // 重连接上的旧场也要核对本局名单
        }
        // 没出手的队员也占一张卡。保留表里的排序，最后单独把本机移到第一位。
        for (const auto& m : members) {
            auto it = std::find_if(all.rows.begin(), all.rows.end(), [&](const Row& r) { return r.id == m.id; });
            const bool missing = it == all.rows.end();
            auto& row = missing ? all.rows.emplace_back() : *it;
            row.id = m.id; row.local = m.local; row.inParty = m.present;
            if (missing) row.team = m.team;
            if (m.hero >= 0) row.hero = m.hero;
            if (m.name[0]) CopyName(row.name, sizeof row.name, m.name, sizeof m.name);
        }
        for (bool local : {true, false}) for (const auto& row : all.rows) {
            if (row.local != local) continue;
            if (out.count == std::size(out.mates)) return out;
            auto& m = out.mates[out.count++];
            m.steamId = row.id;
            CopyName(m.name, sizeof m.name, row.name, sizeof row.name);
            if (row.hero >= 0 && row.hero < 10) m.hero = row.hero;
            m.local = local; m.left = !local && !row.inParty;
            const auto& c = row.delta;
            m.damage = static_cast<double>(c[Damage]); m.taken = static_cast<double>(c[Taken]);
            if (row.team) {
                m.poise = static_cast<double>(c[TeamPoise]); m.aggroMs = static_cast<double>(c[AggroMs]);
            }
            m.kills = static_cast<int>(std::min<U64>(c[Kills], INT32_MAX));
            U64 procs = 0;
            for (int i = 0; i < kAilments; ++i) procs = SaturatingAdd(procs, c[ProcBleed + i]);
            m.procs = static_cast<int>(std::min<U64>(procs, INT32_MAX));
            if (const auto* l = run->LoadoutOf(row.id)) { m.downs = l->downs; m.rescues = l->rescues; }
            for (const auto& p : members) if (p.id == row.id) {
                if (p.downs >= 0) m.downs = p.downs;
                if (p.rescues >= 0) m.rescues = p.rescues;
                break;
            }
        }
        return out;
    }
};
} // namespace dm::settle
