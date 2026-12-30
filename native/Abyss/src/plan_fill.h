// 方案 套用: which of the player's relics come
// closest to a plan, and how each planned line stands (有 / 品阶不足 / 缺少).
// Score: every planned line (line, variant) is matched by at most one line of the relics picked (a line counts once)
// and earns weight(importance) x min(1, value held / value planned); a line without a number earns the whole weight.
// Six relics are picked greedily, then one-for-one swaps run until none helps; the 核心遗物 alone (engine, then 调律).
// 非常规 relics (Core's FlagBad) are never picked; legal 自制 ones are like any other.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include "plan_code.h"
#include "tune_rank.h"

namespace plan {

enum Cover : uint8_t { CoverNone = 0, CoverLow = 1, CoverFull = 2 };   // 缺少 / 品阶不足 / 有
struct Fill {
    uint32_t uid[kSockets] = {};       // the relic picked for each planned socket (0: none)
    uint8_t cover[kSockets][3] = {};   // per planned line
    int lines = 0, full = 0, low = 0;  // planned lines (importance > 0), 有, 品阶不足
};

namespace fill_detail {
inline float LineValue(int line, int grade) {
    if (line < 0 || line >= int(relic_cat_ui::kLines) || grade < 1) return 0;
    return std::fabs(relic_cat_ui::kLine[line].v[std::clamp(grade, 1, 6) - 1]);
}
inline float TuneValue(int t, int step) {
    if (t < 0 || t >= int(relic_cat_ui::kTunes)) return 0;
    const auto& T = relic_cat_ui::kTune[t];
    const int top = T.step > 0 ? int(std::lround((T.hi - T.lo) / T.step)) : 0;
    return std::fabs(T.lo + T.step * float(std::max(tune_rank::Read(t, step, top), 0)));
}
struct Want { int socket, row, line, var; float w, value; };
// lines of the picked relics against the planned ones: the heaviest planned line takes the best line still free
inline float Match(const std::vector<Want>& want, const std::vector<const relic_api::Rec*>& set, std::vector<int>* got = nullptr, std::vector<float>* ratio = nullptr) {
    std::vector<char> used(set.size() * 3, 0);
    float total = 0;
    if (got) got->assign(want.size(), -1);
    if (ratio) ratio->assign(want.size(), 0.f);
    for (size_t k = 0; k < want.size(); ++k) {
        const Want& w = want[k];
        int best = -1; float bestR = 0, bestV = 0;
        for (size_t r = 0; r < set.size(); ++r)
            for (int i = 0; i < 3; ++i) {
                if (used[r * 3 + i] || set[r]->line[i] != w.line || set[r]->var[i] != w.var) continue;
                const float v = LineValue(w.line, set[r]->grade);
                const float q = w.value > 0 ? std::min(1.f, v / w.value) : 1.f;
                // of two that are enough the lower one: the same line may be planned a second time, higher
                if (q > bestR + 1e-4f || (best >= 0 && q > bestR - 1e-4f && v < bestV)) { bestR = q; bestV = v; best = int(r * 3 + i); }
            }
        if (best < 0) continue;
        used[best] = 1;
        total += w.w * bestR;
        if (got) (*got)[k] = best / 3;
        if (ratio) (*ratio)[k] = bestR;
    }
    return total;
}
}  // namespace fill_detail

// owned: every relic the player has (Core's records); keep: what the vessel holds now (uids, kSockets), so equal choices stay put
inline Fill Solve(const Plan& p, const std::vector<relic_api::Rec>& owned, const uint32_t* keep = nullptr) {
    using namespace fill_detail;
    Fill f;
    std::vector<Want> want;
    for (int s = 0; s < kCoreSocket; ++s) {
        const PRelic& r = p.relic[s];
        if (!r.on) continue;
        for (int i = 0; i < 3; ++i) {
            if (r.rec.line[i] < 0 || !r.imp[i]) continue;
            want.push_back({s, i, r.rec.line[i], r.rec.var[i], kImpWeight[r.imp[i] & 3], LineValue(r.rec.line[i], r.rec.grade)});
        }
    }
    std::stable_sort(want.begin(), want.end(), [](const Want& a, const Want& b) { return a.w > b.w; });
    f.lines = int(want.size());
    auto kept = [&](const relic_api::Rec& r) { if (keep) for (int s = 0; s < kSockets; ++s) if (keep[s] == r.uid) return true; return false; };
    std::vector<const relic_api::Rec*> pool, cores;
    for (const auto& r : owned) {
        if (r.flags & relic_api::FlagBad) continue;
        (r.core ? cores : pool).push_back(&r);
    }
    // a relic that adds nothing still breaks a tie: higher 品阶, then the one already in the vessel
    auto tie = [&](const relic_api::Rec* r) { return r->grade * .001f + (kept(*r) ? .0005f : 0.f); };
    std::vector<const relic_api::Rec*> set;
    const int room = [&] { int n = 0; for (int s = 0; s < kCoreSocket; ++s) n += p.relic[s].on; return n; }();
    auto complete = [&] {
        while (int(set.size()) < room) {
            const float base = Match(want, set);
            const relic_api::Rec* best = nullptr; float gain = 1e-4f;
            for (const auto* r : pool) {
                if (std::find(set.begin(), set.end(), r) != set.end()) continue;
                set.push_back(r);
                const float g = Match(want, set) - base + tie(r);
                set.pop_back();
                if (g > gain) { gain = g; best = r; }
            }
            if (!best) break;
            set.push_back(best);
        }
        for (int round = 0; round < 8; ++round) {   // one-for-one swaps
            bool better = false;
            float now = Match(want, set);
            for (size_t i = 0; i < set.size(); ++i)
                for (const auto* r : pool) {
                    if (std::find(set.begin(), set.end(), r) != set.end()) continue;
                    const auto* was = set[i];
                    set[i] = r;
                    const float v = Match(want, set);
                    if (v > now + 1e-4f) { now = v; better = true; } else set[i] = was;
                }
            if (!better) break;
        }
    };
    auto needs = [&](int s) { int n = 0; for (int i = 0; i < 3; ++i) n += p.relic[s].on && p.relic[s].rec.line[i] >= 0 && p.relic[s].imp[i]; return n; };
    auto holds = [&](const relic_api::Rec& r, const PRelic& w) {   // every line that relic of the plan asks for, in any order
        int order[3] = {0, 1, 2};
        do {
            bool all = r.grade >= w.rec.grade;
            for (int i = 0; i < 3; ++i)
                all = all && (w.rec.line[i] < 0 || !w.imp[i] || (r.line[order[i]] == w.rec.line[i] && r.var[order[i]] == w.rec.var[i]));
            if (all) return true;
        } while (std::next_permutation(order, order + 3));
        return false;
    };
    auto copy = [&](const relic_api::Rec& r, const PRelic& w) {   // that very relic: 品阶 and all three lines, in any order
        if (r.grade != w.rec.grade) return false;
        int order[3] = {0, 1, 2};
        do {
            bool all = true;
            for (int i = 0; i < 3; ++i) all = all && r.line[order[i]] == w.rec.line[i] && (w.rec.line[i] < 0 || r.var[order[i]] == w.rec.var[i]);
            if (all) return true;
        } while (std::next_permutation(order, order + 3));
        return false;
    };
    const relic_api::Rec* mine[kCoreSocket] = {};   // the relic that stands for each planned one
    if (!want.empty()) {
        // Copies of the planned relics, then ones of the same 品阶 with the lines asked for, then the lowest higher ones: a higher
        // one taken too early is missing where the plan needs it. Those that ask for most choose first.
        bool have[kCoreSocket] = {};
        for (int pass = 0; pass < 3; ++pass)
            for (int n = 3; n > 0; --n)
                for (int s = 0; s < kCoreSocket; ++s) {
                    if (have[s] || needs(s) != n) continue;
                    const auto& w = p.relic[s];
                    const relic_api::Rec* best = nullptr;
                    for (const auto* r : pool) {
                        if (pass == 0 ? !copy(*r, w) : !holds(*r, w) || (pass == 1 && r->grade != w.rec.grade)) continue;
                        if (std::find(set.begin(), set.end(), r) != set.end()) continue;
                        if (!best || r->grade < best->grade || (r->grade == best->grade && kept(*r) && !kept(*best))) best = r;
                    }
                    if (best) { set.push_back(best); have[s] = true; mine[s] = best; }
                }
        float all = 0;
        for (const Want& w : want) all += w.w;
        if (Match(want, set) < all - 1e-4f) {   // something is missing: the best of both ways, the planned relics when they are alike
            std::vector<const relic_api::Rec*> first;
            first.swap(set);
            complete();
            first.swap(set);
            if (!set.empty()) complete();
            if (set.empty() || Match(want, set) < Match(want, first) - 1e-4f) set.swap(first);
        }
    }
    std::vector<int> got; std::vector<float> ratio;
    Match(want, set, &got, &ratio);
    for (size_t k = 0; k < want.size(); ++k) {
        const uint8_t c = got[k] < 0 ? CoverNone : ratio[k] >= .999f ? CoverFull : CoverLow;
        f.cover[want[k].socket][want[k].row] = c;
        f.full += c == CoverFull; f.low += c == CoverLow;
    }
    // each picked relic goes to the planned socket whose lines it covers most (sockets are all white: this is for the eye).
    //one that holds no planned line goes nowhere, its socket keeps what it has
    std::vector<char> placed(set.size(), 0), useful(set.size(), 0);
    for (size_t k = 0; k < want.size(); ++k) if (got[k] >= 0) useful[size_t(got[k])] = 1;
    for (int s = 0; s < kCoreSocket; ++s)   // the planned ones stay in their places, whatever line of theirs was counted where
        for (size_t r = 0; mine[s] && r < set.size(); ++r) if (set[r] == mine[s]) { placed[r] = 1; f.uid[s] = mine[s]->uid; }
    for (int pass = 0; pass < 2; ++pass)
        for (int s = 0; s < kCoreSocket; ++s) {
            if (!p.relic[s].on || f.uid[s]) continue;
            int best = -1, bestN = pass ? -1 : 0;
            for (size_t r = 0; r < set.size(); ++r) {
                if (placed[r] || !useful[r]) continue;
                int n = 0;
                for (size_t k = 0; k < want.size(); ++k) n += want[k].socket == s && got[k] == int(r);
                if (n > bestN) { bestN = n; best = int(r); }
            }
            if (best >= 0) { placed[best] = 1; f.uid[s] = set[best]->uid; }
        }
    // 核心遗物: the engine first, then its 调律 by importance
    const PRelic& pc = p.relic[kCoreSocket];
    if (pc.on && !cores.empty()) {
        const relic_api::Rec* best = nullptr; float bestV = -1;
        for (const auto* r : cores) {
            float v = tie(r) * .1f;
            if (pc.rec.engine != 0xFF && r->engine != pc.rec.engine) { if (pc.rec.engine != 0xFF) v -= 100; }
            else v += 50;
            for (int i = 0; i < 3; ++i) {
                const int t = pc.rec.tune[i];
                if (t < 0 || !pc.imp[i]) continue;
                for (int j = 0; j < r->grade && j < 3; ++j)
                    if (r->tune[j] == t) { const float want_ = TuneValue(t, pc.rec.step[i]); v += kImpWeight[pc.imp[i] & 3] * (want_ > 0 ? std::min(1.f, TuneValue(t, r->step[j]) / want_) : 1.f); break; }
            }
            if (v > bestV) { bestV = v; best = r; }
        }
        if (best && (pc.rec.engine == 0xFF || best->engine == pc.rec.engine)) {
            f.uid[kCoreSocket] = best->uid;
            for (int i = 0; i < 3; ++i) {
                const int t = pc.rec.tune[i];
                if (t < 0 || !pc.imp[i]) continue;
                ++f.lines;
                uint8_t c = CoverNone;
                for (int j = 0; j < best->grade && j < 3; ++j)
                    if (best->tune[j] == t) { c = TuneValue(t, best->step[j]) + 1e-3f >= TuneValue(t, pc.rec.step[i]) ? CoverFull : CoverLow; break; }
                f.cover[kCoreSocket][i] = c; f.full += c == CoverFull; f.low += c == CoverLow;
            }
        } else for (int i = 0; i < 3; ++i) f.lines += pc.rec.tune[i] >= 0 && pc.imp[i];
    } else if (pc.on) for (int i = 0; i < 3; ++i) f.lines += pc.rec.tune[i] >= 0 && pc.imp[i];
    return f;
}

}  // namespace plan
