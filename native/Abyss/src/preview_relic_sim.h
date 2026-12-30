#pragma once
// AbyssPreview only: a stand-in for Core's relic exports (relic_api), so the relic page can be shot without the game.
// A fixed set of relics (with the lines that have no number), a 抽取 that hands out a fixed ten, a settlement of twelve.
#include <cstring>
#include <vector>
#include "relic_api.h"
#include "relic_catalog.generated.h"
#include "tune_rank.h"
#include "relic_custom.generated.h"
#include "tree_share.h"

namespace preview_relic {
using namespace relic_api;
inline std::vector<Rec> recs;
inline Head head{};
inline uint32_t nextUid = 1;
inline int wornSet = 0;   // 1: the copies set
inline int wornEngine = 0, wornTunes = 2, wornTune[3] = {-1, -1, -1};   // the 核心遗物 in the 7th socket (--relic-core E:N[:T:T:T])
inline int dupes = 0;     //  --relic-dupes N: copies of the first N pulls at 品阶 I (one or two each), for 每种留一件
inline int favEvery = 0;  //  --relic-favs N: every N-th list relic 喜爱 (卖出's 喜爱 side)
inline bool recastDemo = false;   // --relic recast…: three relics held from before the 〈武器大类〉 regroup, the newest (重铸)
inline int Line(const char* fid) {
    if (!fid) return -1;
    for (unsigned i = 0; i < relic_cat_ui::kLines; ++i) if (!strcmp(relic_cat_ui::kLine[i].fid, fid)) return int(i);
    return -1;
}
inline Rec Make(int grade, const char* f, const char* v1, const char* v2) {
    Rec r{};
    r.uid = nextUid; r.got = nextUid++; r.grade = uint8_t(grade); r.flags = FlagNew;
    r.line[0] = int16_t(Line(f)); r.line[1] = int16_t(Line(v1)); r.line[2] = int16_t(Line(v2));
    r.colour = r.line[0] >= 0 ? relic_cat_ui::kLine[r.line[0]].colour : 0;
    r.tune[0] = r.tune[1] = r.tune[2] = -1;
    return r;
}
inline int16_t Custom(uint32_t ae) {   // 自制: a game line as Rec.line (-2 - row)
    for (unsigned c = 0; c < relic_custom::kRows; ++c) if (relic_custom::kRow[c].ae == ae) return int16_t(-2 - int(c));
    return -1;
}
inline Rec Made(int colour, const char* f, uint32_t ae1, uint32_t ae2) {   // 非常规自制 (the game's lines never pass the check)
    Rec r = Make(6, f, nullptr, nullptr);
    r.colour = uint8_t(colour); r.flags = FlagMade | FlagBad; r.pad = WhyCustom; r.line[1] = Custom(ae1); r.line[2] = Custom(ae2);
    return r;
}
// the switches (OpLegal). Environment: RELIC_OFF = the teammate's (the owner's); RELIC_HOST=1 this player is a member (the
// room's = RELIC_OFF, Head LegalFollow), RELIC_HOLD=1 in a run (LegalHold)
inline uint8_t gMine = 0;
inline int EnvInt(const char* name) { char b[8]{}; return GetEnvironmentVariableA(name, b, 8) ? atoi(b) : 0; }
inline uint8_t RoomOff() { static const int env = EnvInt("RELIC_OFF") & 3; return uint8_t(env); }
inline bool SimFollow() { static const bool on = EnvInt("RELIC_HOST") != 0; return on; }
inline bool SimHold() { static const bool on = EnvInt("RELIC_HOLD") != 0; return on; }
//  防误卖 (OpGuard): RELIC_GUARD = the owner's byte while RELIC_HOST=1
inline uint8_t gGuard = kGuardDefault;
inline uint8_t RoomGuard() { static const int env = EnvInt("RELIC_GUARD") & 255; return uint8_t(env); }
// the ten a 抽取 gives (pool: a 特色 of the relic's colour + two colourless numbers; one attack number at most, its
// partner a non-attack number or a 特色)
inline std::vector<Rec> Pulls() {
    return {
        Make(1, "NF-6030600", "NF-ultimate-charge-rate", "NF-6610500"),
        Make(1, "NF-shop-more", "NF-6040300", "NF-7012200"),
        Make(1, "NF-7012200", "NF-6610400", "NF-6611400"),
        Make(1, "NF-10001", "NF-6001400", "NF-ultimate-hit-heal"),
        Make(1, "NF-passive-hp", "NF-6003000", "NF-7001000"),
        Make(1, "NF-7150000", "NF-7330000", "NF-7000800"),
        Make(1, "NF-7035700", "NF-7006600", "NF-6610600"),
        Make(1, "NF-three-catalysts-fp", "NF-6611200", "NF-7050100"),
        Make(1, "NF-ultimate-hit-heal", "NF-damage-reduction-all", "NF-rain-damage"),
        Make(1, "NF-pickup-extra", "NF-skill-ultimate-damage", "NF-hit-hp"),
    };
}
// a 核心遗物: engine e with its first n 调律 (mid values)
inline Rec Core(int e, int n) {
    Rec r{};
    r.uid = nextUid; r.got = nextUid++; r.core = 1; r.engine = uint8_t(e); r.grade = uint8_t(n);
    for (int i = 0; i < 3; ++i) { r.line[i] = -1; r.tune[i] = -1; }
    int k = 0;
    for (unsigned t = 0; t < relic_cat_ui::kTunes && k < n; ++t)
        if (relic_cat_ui::kTune[t].engine == e) {
            const auto& T = relic_cat_ui::kTune[t];
            r.tune[k] = int16_t(t); r.step[k] = int16_t(tune_rank::Store(int(t), int(T.step > 0 ? (T.hi - T.lo) / T.step / 2 : 0))); ++k;
        }
    return r;
}
inline void Seed(bool inRun, int settle) {   // settle: how many relics the last run brought
    recs.clear(); head = Head{}; nextUid = 1;
    // three 非常规 (two in the list, one in socket 4) for the red mark and 清理非常规
    const auto pulls = Pulls();
    for (int g = 1; g <= 4; ++g) for (int j = 0; j < int(pulls.size()); ++j) {
        Rec c = pulls[j]; c.uid = nextUid; c.got = nextUid++; c.grade = uint8_t(g);
        c.flags = (g == 2 && (j == 1 || j == 6)) ? FlagBad : 0; c.pad = c.flags ? WhyAttack : WhyOk;
        if (favEvery > 0 && (g * 7 + j) % favEvery == 0) c.flags |= FlagFav;
        recs.push_back(c);
    }
    for (int j = 0; j < dupes && j < int(pulls.size()); ++j)
        for (int n = 0; n < 1 + j % 2; ++n) { Rec c = pulls[j]; c.uid = nextUid; c.got = nextUid++; c.grade = 1; c.flags = 0; c.pad = WhyOk; recs.push_back(c); }
    // what a player at 深渊 9 holds: higher 品阶 relics in the sockets of 送葬者's first vessel, a 核心遗物 in the 7th
    const Rec worn[6] = {Make(5, "NF-outpost-growth", "NF-7006600", "NF-guard-heal"), Make(5, "NF-passive-hp", "NF-6610400", "NF-damage-reduction-all"),
                         Make(4, "NF-6090000", "NF-ultimate-charge-rate", "NF-7330000"), Make(5, "NF-attack-negation", "NF-6611001", "NF-6610500"),
                         Make(4, "NQ-forge-road", "NF-economy", "NF-6040300"), Make(3, "NF-7037600", "NF-ailment-buildup", "NF-6610600")};
    // (--relic sum:...:1): copies of the same lines (三件近战 multiply; 持续恢复血量 on two relics, 绝招命中回血 as a 特色
    // and in a number row: the best 品阶 counts)
    const Rec dup[6] = {Make(5, "NF-passive-hp", "NF-7006600", "NF-6611001"), Make(3, "NF-passive-hp", "NF-7006600", "NF-ultimate-hit-heal"),
                        Make(5, "NF-ultimate-hit-heal", "NF-7006600", "NF-6611001"), Make(5, "NF-6090000", "NF-6001400", "NF-6610400"),
                        Make(4, "NF-7037600", "NF-6001400", "NF-damage-reduction-all"), Make(4, "NF-outpost-growth", "NF-ailment-buildup", "NF-6610600")};
    for (int s = 0; s < 6; ++s) { Rec c = wornSet ? dup[s] : worn[s]; c.flags = !wornSet && s == 3 ? FlagBad : 0; c.pad = c.flags ? WhyGrade : WhyOk; recs.push_back(c); head.equip[9][0][s] = c.uid; }
    Rec core = Core(wornEngine, wornTunes);
    for (int i = 0; i < 3; ++i) if (wornTune[i] >= 0) {   // at the top value
        const auto& T = relic_cat_ui::kTune[wornTune[i]];
        core.tune[i] = int16_t(wornTune[i]); core.step[i] = int16_t(tune_rank::Store(wornTune[i], int(T.step > 0 ? (T.hi - T.lo) / T.step + .5f : 0)));
    }
    recs.push_back(core); head.equip[9][0][6] = core.uid;
    recs.push_back(Core(1, 3)); recs.push_back(Core(2, 1)); recs.push_back(Core(4, 0)); recs.push_back(Core(6, 2));   // 一掷千金 too
    recs.push_back(Made(1, "NF-passive-hp", 8000000, 10001));   // a 自制 one
    {   //  核心遗物 卖出: more of the worn engine (a ★ one, a blank one: neither sells)
        recs.push_back(Core(wornEngine, 3)); recs.push_back(Core(wornEngine, 1));
        Rec f = Core(wornEngine, 3); f.flags = FlagFav; recs.push_back(f);
        recs.push_back(Core(wornEngine, 0));
    }
    {   //  选角: the second vessel half full, the third with two (the cards' sockets, the list a card shows)
        const size_t P = pulls.size();
        for (int s = 0; s < 4 && 2 * P + s < recs.size(); ++s) head.equip[9][1][s] = recs[2 * P + s].uid;
        for (int s = 0; s < 2 && 3 * P + 4 + s < recs.size(); ++s) head.equip[9][2][s] = recs[3 * P + 4 + s].uid;
    }
    head.inRun = inRun ? 1 : 0;
    if (inRun) head.hero = 9;   // 查看: you are the 送葬者
    if (settle > 0) {
        const auto p = Pulls();
        //two 核心遗物 among them (大器晚成 example; 登峰造极 with the longest 调律)
        auto core = [](int e, std::initializer_list<int> tunes) {
            Rec c = Core(e, 0); int k = 0;
            for (int t : tunes) { const auto& T = relic_cat_ui::kTune[t]; c.tune[k] = int16_t(t); c.step[k++] = int16_t(tune_rank::Store(int(t), int(T.step > 0 ? (T.hi - T.lo) / T.step / 2 : 0))); }
            c.grade = uint8_t(k);
            return c;
        };
        for (int i = 0; i < settle && i < 32; ++i) {
            Rec r = i == 3 && settle > 5 ? core(0, {4, 1, 0}) : i == 6 ? core(2, {11, 14, 12}) : p[i % p.size()];
            r.uid = nextUid; r.got = nextUid++; if (!r.core) r.grade = uint8_t(1 + i % 3);
            recs.push_back(r); head.settle[head.settleN++] = r.uid;
        }
        head.settleSeq = 1;
    }
    if (recastDemo) {   // 重铸: Poll's high byte of pad = the lines that may still change (Core: the old 刀剑 / 拳爪 / 软鞭 ones)
        auto old = [&](Rec c, int bits, int v0, int v1) {
            c.uid = nextUid; c.got = nextUid++; c.flags = 0; c.var[0] = uint8_t(v0); c.var[1] = uint8_t(v1); c.pad = uint16_t(bits << kRecastShift);
            recs.push_back(c);
        };
        old(Make(3, "NF-weapon-find-bias", "NF-6610400", "NF-6611400"), 1, 1, 0);   // 更容易找到刀剑类 (9 choices)
        old(Make(5, "NF-7080000", "NF-7330000", "NF-7000800"), 3, 0, 1);            // 三件短兵 + 刀剑类的攻击力: two lines
        old(Make(4, "NF-7150000", "NF-7330000", "NF-7000800"), 2, 0, 0);            // 短兵类的攻击力 (old 拳爪)
    }
    head.seq = 1;
}
// 查看: two teammates (a full 守护者; a 女爵 with four, one failing the check)
inline uint32_t __cdecl Peers(relic_api::Peer* out, uint32_t cap) {
    if (!out || cap < 2) return 0;
    const Rec a[7] = {Make(5, "NF-guard-heal", "NF-7330000", "NF-6611001"), Make(5, "NF-7012300", "NF-damage-reduction-all", "NF-6610400"),
                      Make(4, "NF-knockback-defense", "NF-8220000", "NF-7001000"), Make(4, "NF-7012200", "NF-6002600", "NF-6003000"),
                      Make(3, "NF-kill-heal-team", "NF-6611400", "NF-6610600"), Make(3, "NF-6030600", "NF-ultimate-charge-rate", "NF-7000800"), Core(3, wornTunes)};
    const Rec b[4] = {Make(5, "NF-7035700", "NF-6001500", "NF-knockback-defense"), Make(4, "NF-hit-fp", "NF-6610700", "NF-7006400"),
                      Make(4, "NF-7037600", "NF-6040300", "NF-6610700"), Made(2, "NF-passive-fp", 8000000, 10002)};
    out[0] = {}; out[0].steam = 76561198000000001ull; out[0].seq = 1; out[0].hero = 1; out[0].has = 0x7F;
    for (int s = 0; s < 7; ++s) out[0].rec[s] = a[s];
    out[0].rec[2].flags = FlagMade;   // a 自制 one that passes the check
    out[1] = {}; out[1].steam = 76561198000000002ull; out[1].seq = 1; out[1].hero = 3; out[1].has = 0x0F; out[1].bad = 0x0C; out[1].legal = RoomOff();   /* socket 2 非常规, socket 3 非常规自制 */
    for (int s = 0; s < 4; ++s) out[1].rec[s] = b[s];
    return 2;
}
//  天赋: the two teammates' trees (preview_main fills them), as Core hands them on
inline yongye::Build treeBuild[2];
inline int treeHero[2] = {1, 3}, treePreset[2] = {0, -1};
inline uint32_t __cdecl TreePeers(relic_api::TreePeer* out, uint32_t cap) {
    const uint64_t steam[2] = {76561198000000001ull, 76561198000000002ull};
    uint32_t n = 0;
    for (int i = 0; i < 2 && n < cap; ++i, ++n) {
        out[n] = {}; out[n].steam = steam[i]; out[n].seq = 1;
        out[n].size = tree_share::Pack(treeHero[i], treePreset[i], treeBuild[i], out[n].blob, relic_api::kTreeBlob);
    }
    return n;
}
// 能力值: you and the two teammates; a relic raises your 感应 and the 守护者's 生命力
inline uint32_t __cdecl Stats(relic_api::Stats* out, uint32_t cap) {
    if (!out || cap < 3) return 0;
    const uint16_t base[3][8] = {{14, 12, 13, 12, 15, 10, 11, 12}, {22, 9, 20, 18, 12, 8, 14, 9}, {11, 18, 10, 9, 17, 23, 10, 16}};
    const uint64_t steam[3] = {0, 76561198000000001ull, 76561198000000002ull};
    const uint8_t lv[3] = {9, 12, 7}, hero[3] = {9, 1, 3};
    for (int i = 0; i < 3; ++i) {
        out[i] = {}; out[i].steam = steam[i]; out[i].level = lv[i]; out[i].hero = hero[i];
        for (int k = 0; k < 8; ++k) out[i].base[k] = out[i].total[k] = base[i][k];
    }
    out[0].total[7] += 8; out[1].total[0] += 4;
    return 3;
}
inline uint32_t __cdecl Poll(void* out, uint32_t cap) {
    head.size = sizeof head; head.version = 1; head.count = uint32_t(recs.size()); head.loaded = 1; head.unlocked = 5;
    head.murk = 88445; head.price = 900; head.sigils = 3; head.histN = 0;
    head.legal = uint8_t(gMine | (SimFollow() ? RoomOff() : gMine) << 2 | (SimFollow() ? LegalFollow : 0) | (SimHold() ? LegalHold : 0));
    head.guard = gGuard; head.guardRoom = SimFollow() ? RoomGuard() : gGuard;
    head.guardFlags = uint8_t((SimFollow() ? LegalFollow : 0) | (SimHold() ? LegalHold : 0));
    const uint32_t need = uint32_t(sizeof head + recs.size() * sizeof(Rec));
    if (out && cap >= sizeof head) memcpy(out, &head, sizeof head);
    if (out && cap >= need && !recs.empty()) memcpy(static_cast<char*>(out) + sizeof head, recs.data(), recs.size() * sizeof(Rec));
    return need;
}
inline int32_t __cdecl Request(const Req* q) {
    if (!q) return Bad;
    if (q->op == OpDraw) {
        const auto p = Pulls();
        head.drawN = 0;
        for (int i = 0; i < q->a && i < 10; ++i) { Rec r = p[size_t(i) % p.size()]; r.uid = nextUid; r.got = nextUid++; recs.push_back(r); head.draw[head.drawN++] = r.uid; }
        ++head.drawSeq;
    } else if (q->op == OpSettleSeen) head.settleN = 0;
    else if (q->op == OpRecast) {   // as Core (that line may still change, to a variant it has and not the one it is; then it may not)
        for (auto& r : recs) if (q->n && r.uid == q->uid[0]) {
            const int s = q->a;
            if (s < 0 || s > 2 || !((r.pad >> (kRecastShift + s)) & 1) || r.line[s] < 0 || q->b < 0 || q->b >= relic_cat_ui::kLine[r.line[s]].nvar || q->b == r.var[s]) return Bad;
            r.var[s] = uint8_t(q->b); r.pad = uint16_t(r.pad & ~(1u << (kRecastShift + s)));
        }
    }
    else if (q->op == OpLegal) gMine = uint8_t(q->a & 3);
    else if (q->op == OpGuard) gGuard = uint8_t(q->a);
    else if (q->op == OpVessel && q->a < kHeroes && q->b < kVessels) head.active[q->a] = uint8_t(q->b);   //  选角
    else if (q->op == OpEquip && q->a < kHeroes && q->b < kVessels && q->c < kSlots) {   //  方案 套用到: as Core (a relic moves within the vessel)
        uint32_t* e = head.equip[q->a][q->b]; const uint32_t u = q->n ? q->uid[0] : 0;
        if (u) for (uint32_t k = 0; k < kSlots; ++k) if (k != q->c && e[k] == u) e[k] = 0;
        e[q->c] = u;
    }
    else if (q->op == OpFav) { for (auto& r : recs) for (uint32_t i = 0; i < q->n && i < 100; ++i) if (q->uid[i] == r.uid) r.flags = uint8_t(q->a ? r.flags | FlagFav : r.flags & ~FlagFav); }
    else if (q->op == OpSell) {   // as Core (喜爱, a blank 核心遗物, an equipped one stay)
        auto worn = [&](uint32_t u) { for (auto& h : head.equip) for (auto& v : h) for (uint32_t e : v) if (e == u) return true; return false; };
        auto gone = [&](const Rec& r) {
            if ((r.flags & FlagFav) || (r.core && r.grade == 0) || worn(r.uid)) return false;
            for (uint32_t i = 0; i < q->n && i < 100; ++i) if (q->uid[i] == r.uid) return true;
            return false;
        };
        recs.erase(std::remove_if(recs.begin(), recs.end(), gone), recs.end());
    }
    ++head.seq;
    return Ok;
}
}  // namespace preview_relic
