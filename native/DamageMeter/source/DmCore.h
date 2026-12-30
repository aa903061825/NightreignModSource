// 伤害统计核心逻辑：计数、联机帧、队友计数表、战斗边界。纯逻辑，不碰游戏，单元测试直接用。

// 同步模型：每个人只统计自己（自己的命中、自己受到的伤害），把“开机以来的累计值”定时发给队友。
// 累计值只增不减，丢包、乱序、重复都不要紧（只认最新序号）。
// 战斗分“场”（lane）：每人随帧报告自己此刻在哪场——本机 Boss 血条的名字 ID，没有血条就是 0（小怪）。
// 每人两次累计之间的增量记到他上一次报告的那场；各场各自按“没动静”开始、结束。
// 所以有人打 Boss、有人在别处清小怪时，Boss 那场只有打 Boss 的人，各台电脑算出的数字一致，不需要房主裁决。
#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>
#include "DmTextKey.h"
#include "DmDetail.h"
#include "DmPowers.h"
#include <memory>
#include <vector>

namespace dm {
using U64 = std::uint64_t;

// ---------------------------------------------------------------- 计数项
enum Stat : int {
    Damage,   // 对敌人造成的实际扣血（含召唤物、持续伤害）
    Taken,    // 自己受到的伤害
    Poise,    // 保留的旧协议槽：新实现恒为 0，不统计个人削韧
    Breaks,   // 保留的旧协议槽：新实现恒为 0，不统计个人破韧
    Kills,    // 最后一击
    Hits,     // 造成伤害的次数
    Phys, Magic, Fire, Light, Holy,   // 能确认属性的部分；其余算“未分类”
    Summon,   // 其中召唤物造成的
    Dot,      // 其中持续伤害
    // 异常：积累值（打出去的）和触发次数。顺序 = 出血、冻伤、中毒、腐败、睡眠、发狂、咒死
    BuildBleed, BuildFrost, BuildPoison, BuildRot, BuildSleep, BuildMadness, BuildDeath,
    ProcBleed, ProcFrost, ProcPoison, ProcRot, ProcSleep, ProcMadness, ProcDeath,
    Unattr,   // 本机看到、但说不清是谁打的（只显示一个人的，见 FightRecord::unattributed）
    // 团队数据（起）：不进 DMS1 帧（旧版见到保留槽非零会整帧丢掉），单独走 DMT1 小帧，见 team_wire
    TeamPoise,   // 本机命中实际削掉的韧性（OwnedApply 前后 SuperArmor+0x10 之差，负的部分不算）
    TeamBreaks,  // 本机命中使敌人破韧状态（SuperArmor+0x20）0→1 的次数
    AggroMs,     // 本机是 Boss 首要敌对目标的时间（工作线程每 200ms 读一次 AI 目标表）
    StatCount
};
constexpr int kWireStats = Unattr + 1;              // DMS1 帧、DMH1 版本 1 里的项数
constexpr int kTeamStats = StatCount - kWireStats;
constexpr int kAilments = 7;
constexpr const char* kAilmentName[kAilments] = {TK("出血"), TK("冻伤"), TK("中毒"), TK("腐败"), TK("睡眠"), TK("发狂"), TK("咒死")};   // shown via T()
// 技艺伤害：跳字单独一条、数字下面写名字（像异常爆发）。1 = 女爵重演的重放，2 = 铁之眼的标记被打破（记给挂标记的人），
// 3 = 致命一击附带的最大生命值伤害（Core 加在同一下里，从那一下的数字里拆出来跳）
enum Skill : std::uint8_t { SkillNone, SkillRestage, SkillMark, SkillCrit, kSkills };
constexpr const char* kSkillName[kSkills] = {"", TK("重演"), TK("破标"), TK("致命")};   // shown via T()
// 一下命中实际扣了 amount，其中附带的那份：先算原本的伤害 raw，超出的才是附带的 extra（打死时扣不满，附带的可能是 0）
inline std::uint32_t CritShareOf(std::uint32_t amount, std::uint32_t raw, std::uint32_t extra) noexcept { return raw && amount > raw ? std::min(amount - raw, extra) : 0; }
struct Counters {
    std::array<U64, StatCount> v{};
    U64& operator[](int i) noexcept { return v[static_cast<std::size_t>(i)]; }
    U64 operator[](int i) const noexcept { return v[static_cast<std::size_t>(i)]; }
    bool operator==(const Counters& o) const noexcept { return v == o.v; }
    bool operator!=(const Counters& o) const noexcept { return v != o.v; }
};
inline bool ReservedStat(int stat) noexcept { return stat == Poise || stat == Breaks; }
inline U64 SaturatingAdd(U64 a, U64 b) noexcept { return b > UINT64_MAX - a ? UINT64_MAX : a + b; }
inline void ClearReserved(Counters& c) noexcept { c[Poise] = c[Breaks] = 0; }
// Copies complete UTF-8 scalar values only; control characters and malformed bytes are omitted.
inline void CopyName(char* out, std::size_t capacity, const char* source, std::size_t available) noexcept {
    if (!out || capacity == 0) return;
    std::size_t n = 0;
    if (source) for (std::size_t i = 0; i < available && source[i];) {
        const auto c = static_cast<unsigned char>(source[i]);
        const unsigned width = c < 0x80 ? 1U : c >= 0xC2 && c <= 0xDF ? 2U : c >= 0xE0 && c <= 0xEF ? 3U : c >= 0xF0 && c <= 0xF4 ? 4U : 0U;
        bool valid = width != 0 && i + width <= available;
        for (unsigned j = 1; valid && j < width; ++j) valid = (static_cast<unsigned char>(source[i+j]) & 0xC0) == 0x80;
        if (valid && width >= 3) {
            const auto second = static_cast<unsigned char>(source[i+1]);
            valid = !(c == 0xE0 && second < 0xA0) && !(c == 0xED && second >= 0xA0)
                && !(c == 0xF0 && second < 0x90) && !(c == 0xF4 && second >= 0x90);
        }
        if (!valid) { ++i; continue; }
        if (c < 32 || c == 127) { i += width; continue; }
        if (n + width >= capacity) break;
        for (unsigned j = 0; j < width; ++j) out[n++] = source[i+j];
        i += width;
    }
    out[n] = 0;
}
inline Counters Sub(const Counters& a, const Counters& b) noexcept {
    Counters r; for (int i = 0; i < StatCount; ++i) r[i] = !ReservedStat(i) && a[i] >= b[i] ? a[i] - b[i] : 0; return r;
}
inline Counters Add(const Counters& a, const Counters& b) noexcept {
    Counters r; for (int i = 0; i < StatCount; ++i) r[i] = ReservedStat(i) ? 0 : SaturatingAdd(a[i], b[i]); return r;
}
// 引起“有动静”的项：伤害、承伤、削韧、异常积累。未归属不算（环境伤害不该单独开一场）。
inline bool Activity(const Counters& now, const Counters& before) noexcept {
    if (now[Damage] > before[Damage] || now[Taken] > before[Taken]) return true;
    for (int i = BuildBleed; i < BuildBleed + kAilments; ++i) if (now[i] > before[i]) return true;
    return false;
}

// 旧版队友（版本 2 的帧）不报自己在哪场：跟本机同一场算（就是旧版的算法）
constexpr std::uint32_t kLaneFollow = UINT32_MAX;

// ---------------------------------------------------------------- 联机帧（小端，定长）
namespace wire {
constexpr std::uint32_t Magic = 0x31534D44U;   // "DMS1"
// 版本 3在版本 2 后面加 4 字节“在哪场”+ 4 字节保留；两个版本都收
constexpr std::uint16_t Version = 3, VersionV2 = 2;
constexpr std::size_t NameBytes = 48;
constexpr std::size_t BytesV2 = 32 + NameBytes + 8 + kWireStats * 8 * 2, Bytes = BytesV2 + 8;
constexpr std::uint32_t FlagFight = 1;          // 发送方此刻在战斗中，selfBaseline 有效
struct Frame {
    U64 sender = 0, nonce = 0, sequence = 0;
    std::uint32_t flags = 0, fightAgeMs = 0;
    std::int32_t hero = -1;
    std::uint32_t lane = 0;                     // Boss 血条名字 ID，0 = 小怪；版本 2 的帧读成 kLaneFollow
    char name[NameBytes]{};
    Counters total{}, selfBaseline{};
};
inline bool Individual(U64 id) noexcept {
    return ((id >> 56) & 255) == 1 && ((id >> 52) & 15) == 1 && ((id >> 32) & 0xFFFFF) == 1 && static_cast<std::uint32_t>(id) != 0;
}
inline void Put(std::uint8_t* p, U64 v, unsigned n) noexcept { for (unsigned i = 0; i < n; ++i) p[i] = static_cast<std::uint8_t>(v >> (i * 8)); }
inline U64 Get(const std::uint8_t* p, unsigned n) noexcept { U64 v = 0; for (unsigned i = 0; i < n; ++i) v |= static_cast<U64>(p[i]) << (i * 8); return v; }
using Buffer = std::array<std::uint8_t, Bytes>;
inline Buffer Encode(const Frame& f) noexcept {
    Buffer b{}; std::uint8_t* p = b.data();
    Put(p, Magic, 4); Put(p + 4, Version, 2); Put(p + 6, static_cast<U64>(Bytes), 2);
    Put(p + 8, f.sender, 8); Put(p + 16, f.nonce, 8); Put(p + 24, f.sequence, 8);
    CopyName(reinterpret_cast<char*>(p + 32), NameBytes, f.name, NameBytes);
    std::uint8_t* q = p + 32 + NameBytes;
    Put(q, f.flags, 2); Put(q + 2, static_cast<std::uint16_t>(static_cast<std::int16_t>(f.hero)), 2); Put(q + 4, f.fightAgeMs, 4);
    q += 8;
    for (int i = 0; i < kWireStats; ++i) Put(q + i * 8, ReservedStat(i) ? 0 : f.total[i], 8);
    q += kWireStats * 8;
    for (int i = 0; i < kWireStats; ++i) Put(q + i * 8, (f.flags & FlagFight) && !ReservedStat(i) ? f.selfBaseline[i] : 0, 8);
    Put(p + BytesV2, f.lane, 4);
    return b;
}
inline bool Decode(const void* data, std::size_t size, Frame& out) noexcept {
    if (!data || (size != Bytes && size != BytesV2)) return false;
    const auto* p = static_cast<const std::uint8_t*>(data);
    const U64 version = size == Bytes ? Version : VersionV2;
    if (Get(p, 4) != Magic || Get(p + 4, 2) != version || Get(p + 6, 2) != size) return false;
    Frame f;
    f.lane = size == Bytes ? static_cast<std::uint32_t>(Get(p + BytesV2, 4)) : kLaneFollow;
    if (size == Bytes && (f.lane == kLaneFollow || Get(p + BytesV2 + 4, 4))) return false;
    f.sender = Get(p + 8, 8); f.nonce = Get(p + 16, 8); f.sequence = Get(p + 24, 8);
    CopyName(f.name, NameBytes, reinterpret_cast<const char*>(p + 32), NameBytes);
    const std::uint8_t* q = p + 32 + NameBytes;
    f.flags = static_cast<std::uint32_t>(Get(q, 2)); f.hero = static_cast<std::int16_t>(Get(q + 2, 2)); f.fightAgeMs = static_cast<std::uint32_t>(Get(q + 4, 4));
    q += 8;
    for (int i = 0; i < kWireStats; ++i) f.total[i] = Get(q + i * 8, 8);
    q += kWireStats * 8;
    for (int i = 0; i < kWireStats; ++i) f.selfBaseline[i] = Get(q + i * 8, 8);
    if (!Individual(f.sender) || !f.nonce || !f.sequence || (f.flags & ~FlagFight) || f.hero < -1 || f.hero > 31) return false;
    if (f.flags & FlagFight) { for (int i = 0; i < kWireStats; ++i) if (f.selfBaseline[i] > f.total[i]) return false; }
    else if (f.selfBaseline != Counters{}) return false;
    if (f.total[Poise] || f.total[Breaks] || f.selfBaseline[Poise] || f.selfBaseline[Breaks]) return false;
    out = f; return true;
}
}

// 团队数据帧（DMT1，）：和 DMS1 同一频道、同一纪元（nonce）和序号，紧跟在 DMS1 后面发。
// 只带 kTeamStats 项的累计和本场基线；88 字节，旧版按长度直接丢（不是统计帧、回声或结算信息的长度）。
namespace team_wire {
constexpr std::uint32_t Magic = 0x31544D44U;   // "DMT1"
constexpr std::uint16_t Version = 1;
constexpr std::size_t Bytes = 32 + kTeamStats * 8 * 2 + 8;
struct Frame {
    U64 sender = 0, nonce = 0, sequence = 0;
    std::uint32_t flags = 0;   // wire::FlagFight：baseline 有效
    std::array<U64, kTeamStats> total{}, baseline{};
};
using Buffer = std::array<std::uint8_t, Bytes>;
inline Buffer Encode(const Frame& f) noexcept {
    Buffer b{}; std::uint8_t* p = b.data();
    wire::Put(p, Magic, 4); wire::Put(p + 4, Version, 2); wire::Put(p + 6, static_cast<U64>(Bytes), 2);
    wire::Put(p + 8, f.sender, 8); wire::Put(p + 16, f.nonce, 8); wire::Put(p + 24, f.sequence, 8);
    for (int i = 0; i < kTeamStats; ++i) {
        wire::Put(p + 32 + i * 8, f.total[static_cast<std::size_t>(i)], 8);
        wire::Put(p + 32 + (kTeamStats + i) * 8, (f.flags & wire::FlagFight) ? f.baseline[static_cast<std::size_t>(i)] : 0, 8);
    }
    wire::Put(p + 32 + kTeamStats * 16, f.flags, 4);
    return b;
}
inline bool Decode(const void* data, std::size_t size, Frame& out) noexcept {
    if (!data || size != Bytes) return false;
    const auto* p = static_cast<const std::uint8_t*>(data);
    if (wire::Get(p, 4) != Magic || wire::Get(p + 4, 2) != Version || wire::Get(p + 6, 2) != Bytes) return false;
    Frame f;
    f.sender = wire::Get(p + 8, 8); f.nonce = wire::Get(p + 16, 8); f.sequence = wire::Get(p + 24, 8);
    for (int i = 0; i < kTeamStats; ++i) {
        f.total[static_cast<std::size_t>(i)] = wire::Get(p + 32 + i * 8, 8);
        f.baseline[static_cast<std::size_t>(i)] = wire::Get(p + 32 + (kTeamStats + i) * 8, 8);
    }
    f.flags = static_cast<std::uint32_t>(wire::Get(p + 32 + kTeamStats * 16, 4));
    if (!wire::Individual(f.sender) || !f.nonce || !f.sequence || (f.flags & ~wire::FlagFight) || wire::Get(p + 36 + kTeamStats * 16, 4)) return false;
    for (int i = 0; i < kTeamStats; ++i) if (f.baseline[static_cast<std::size_t>(i)] > f.total[static_cast<std::size_t>(i)]) return false;
    out = f; return true;
}
}

// ---------------------------------------------------------------- 队友累计表
// 每位队友一个“纪元”（对方 DLL 每次启动换一个 nonce，累计从 0 重来）：换纪元时把旧纪元的最后值
// 加进偏移，对外始终是只增不减的累计值。
struct Peer {
    U64 id = 0, nonce = 0, sequence = 0, lastAt = 0;
    Counters offset{}, last{}, baseline{};
    std::array<U64, 4> retired{}; // monotone retired-nonce filter; never reopen an older epoch
    bool Retired(U64 value) const noexcept {
        value ^= value >> 33; value *= 0xff51afd7ed558ccdULL; value ^= value >> 33;
        const auto a = unsigned(value & 255), b = unsigned((value >> 17) & 255);
        return (retired[a/64] & (1ULL << (a%64))) && (retired[b/64] & (1ULL << (b%64)));
    }
    void Retire(U64 value) noexcept {
        value ^= value >> 33; value *= 0xff51afd7ed558ccdULL; value ^= value >> 33;
        const auto a = unsigned(value & 255), b = unsigned((value >> 17) & 255);
        retired[a/64] |= 1ULL << (a%64); retired[b/64] |= 1ULL << (b%64);
    }
    bool fight = false; std::uint32_t fightAgeMs = 0;
    std::uint32_t lane = kLaneFollow;
    // 上次交给 FightTracker 以来他换过场：换场前那一帧的累计和场（几帧一起到时也按帧切分，见 PeerSamples）
    struct Mark { Counters total{}; std::uint32_t lane = 0; };
    std::array<Mark, 8> trail{}; std::size_t trailCount = 0; bool seen = false, justChanged = false;
    std::int32_t hero = -1;
    char name[wire::NameBytes]{};
    U64 teamSequence = 0; bool team = false;   // 收到过 DMT1（装了带团队数据的新版）
    Counters Effective() const noexcept { return Add(offset, last); }
    Counters EffectiveBaseline() const noexcept { return Add(offset, baseline); }
};
enum class Accept { Ok, Duplicate, NotMember, Malformed, Full, SelfFrame };
class PeerTable {
public:
    static constexpr std::size_t Capacity = 16;
    std::array<Peer, Capacity> peers{};
    U64 accepted = 0, rejected = 0, epochs = 0;
    Peer* Find(U64 id) noexcept { for (auto& p : peers) if (p.id == id) return &p; return nullptr; }
    const Peer* Find(U64 id) const noexcept { for (const auto& p : peers) if (p.id == id) return &p; return nullptr; }
    // transportSender 是传输层看到的发送者；必须和帧里的一致，且是本局（或本局曾经的）队员。
    Accept Receive(U64 self, U64 transportSender, const wire::Frame& f, bool member, U64 now) noexcept {
        if (!wire::Individual(f.sender) || !f.nonce || !f.sequence || f.total[Poise] || f.total[Breaks]) { ++rejected; return Accept::Malformed; }
        if (transportSender != f.sender) { ++rejected; return Accept::Malformed; }
        if (f.sender == self) { ++rejected; return Accept::SelfFrame; }
        Peer* p = Find(f.sender);
        if (!member && !p) { ++rejected; return Accept::NotMember; }
        if (!p) {
            for (auto& slot : peers) if (!slot.id) { p = &slot; break; }
            if (!p) { // 满了就挤掉最久没消息的
                p = &*std::min_element(peers.begin(), peers.end(), [](const Peer& a, const Peer& b) { return a.lastAt < b.lastAt; });
                *p = Peer{};
            }
            p->id = f.sender;
        }
        if (p->nonce != f.nonce) {
            if (p->Retired(f.nonce)) return Accept::Duplicate;
            if (p->nonce) { p->Retire(p->nonce); p->offset = Add(p->offset, p->last); ++epochs; }
            p->nonce = f.nonce; p->sequence = 0; p->teamSequence = 0; p->last = Counters{};
        } else if (f.sequence <= p->sequence) { return Accept::Duplicate; }
        p->sequence = f.sequence; p->lastAt = now;
        // 换场那一帧前后两帧都留记号：换场前的最后一帧、换场的那一帧（它的增量按“回到 0 算刚才那场”分）
        const bool changing = p->seen && f.lane != p->lane;
        if ((changing || p->justChanged) && p->trailCount < p->trail.size()) p->trail[p->trailCount++] = {p->Effective(), p->lane};
        p->seen = true; p->justChanged = changing;
        // 同一纪元里不该变小；万一变小（对方被改坏）就保持旧值，不让总数倒退。
        for (int i = 0; i < kWireStats; ++i) p->last[i] = std::max(p->last[i], f.total[i]);
        p->fight = (f.flags & wire::FlagFight) != 0; p->fightAgeMs = f.fightAgeMs;
        const Counters keep = p->baseline;   // 团队项的基线由 DMT1 给
        p->baseline = p->fight ? f.selfBaseline : Counters{};
        if (p->fight) for (int i = kWireStats; i < StatCount; ++i) p->baseline[i] = keep[i];
        p->lane = f.lane;
        p->hero = f.hero;
        std::memcpy(p->name, f.name, sizeof p->name); p->name[sizeof p->name - 1] = 0;
        ++accepted; return Accept::Ok;
    }
    // DMT1：只认已经收到同一纪元 DMS1 的队友（DMS1 先发；没对上的丢掉，下一份累计会带上）
    Accept ReceiveTeam(U64 self, U64 transportSender, const team_wire::Frame& f) noexcept {
        if (!wire::Individual(f.sender) || !f.nonce || !f.sequence || transportSender != f.sender) { ++rejected; return Accept::Malformed; }
        if (f.sender == self) { ++rejected; return Accept::SelfFrame; }
        Peer* p = Find(f.sender);
        if (!p || p->nonce != f.nonce) return Accept::NotMember;
        if (f.sequence <= p->teamSequence) return Accept::Duplicate;
        p->teamSequence = f.sequence; p->team = true;
        for (int i = 0; i < kTeamStats; ++i) {
            U64& last = p->last[kWireStats + i];
            last = std::max(last, f.total[static_cast<std::size_t>(i)]);
            p->baseline[kWireStats + i] = p->fight && (f.flags & wire::FlagFight) ? std::min(f.baseline[static_cast<std::size_t>(i)], last) : 0;
        }
        return Accept::Ok;
    }
    void Clear() noexcept { peers = {}; }
};

// ---------------------------------------------------------------- 战斗边界
struct Sample {          // 每次 Update 时全队的累计值（本机的也是发出去的那份，各台电脑看到的是同一串值）
    U64 id = 0;
    Counters total{};
    bool local = false, inParty = false;
    bool hintFight = false; Counters hintBaseline{}; std::uint32_t hintAgeMs = 0;   // 对方自己报告的“本场基线”，中途才看见他时用
    bool hasTotals = true; // a verified roster row is not a received zero counter snapshot
    bool hasTeam = false;  // 带团队数据（本机新版，或收到过他的 DMT1）
    std::uint32_t lane = kLaneFollow;   // 他报告的在哪场；本机和旧版队友跟 Update 的 localLane
    std::int32_t hero = -1;
    char name[wire::NameBytes]{};
};
// 一位队友交给 FightTracker 的累计：上次以来换过场的，先按换场前那一帧各给一份，最后是最新的一份
inline void PeerSamples(Peer& p, const Sample& current, std::vector<Sample>& out) {
    for (std::size_t i = 0; i < p.trailCount; ++i) { Sample s = current; s.total = p.trail[i].total; s.lane = p.trail[i].lane; out.push_back(s); }
    p.trailCount = 0;
    out.push_back(current);
}
struct Row {
    U64 id = 0; bool local = false, inParty = false;
    bool synced = true;   // false = 这场一次也没收到过他的统计（没装新版、没连上），伤害一栏不能当 0 看
    bool team = false;    // 有团队数据（削韧、仇恨）；旧版队友没有，那几栏不能当 0 看
    std::int32_t hero = -1; char name[wire::NameBytes]{};
    Counters delta{};
};
struct FightRecord {
    std::uint32_t serial = 0;
    std::uint32_t lane = 0;       // 哪场：Boss 血条名字 ID，0 = 小怪（只在内存里，不存盘）
    U64 startMs = 0, endMs = 0;   // endMs = 最后一次有动静的时刻
    bool boss = false;
    std::uint32_t bossMaxHp = 0;
    char bossName[wire::NameBytes]{};   // Boss 血条上的名字（拿不到时为空）
    U64 unattributed = 0;
    std::vector<Row> rows;        // 按伤害从高到低
    bool resultFight = false;     // 夜王场或本局收尾，只供弹表判断，不进战绩和联机帧
    std::shared_ptr<const detail::Fight> split;   // 本机伤害的明细（DmDetail.h）；只写进战绩 JSON，读回来的旧局没有
    U64 TotalDamage() const noexcept { U64 t = 0; for (const auto& r : rows) t += r.delta[Damage]; return t; }
    U64 DurationMs() const noexcept { return endMs > startMs ? endMs - startMs : 0; }
    bool HasLocal() const noexcept { for (const auto& r : rows) if (r.local) return true; return false; }
};
struct FightConfig {
    U64 idleMs = 10000;          // 小怪场：这么久没动静就算打完
    U64 bossQuietMs = 2500;      // Boss 场：谁都没有这条血条以后，再这么久没动静就结算（不必等满 idleMs）
    U64 bossHoldMs = 90000;      // Boss 场：还有人亮着血条时，没动静最多撑这么久
    U64 minDamage = 1;           // 少于这个总伤害的不记一场（例如只挨了一下打）
};
enum class EndReason { Idle, Boss, World, Manual };

// 战斗按“场”分开记：每人此刻在哪场由他自己报告（Boss 血条名字 ID，没有血条 = 0 小怪场）。
// 一个人两次累计之间的增量：现在在 Boss 场就记到这个 Boss 场（亮血条那一下的伤害算 Boss 的），
// 现在回到 0 就记到他刚才那场（打死 Boss 那一下算 Boss 的）。所以几个人分头打不同的 Boss、有人清小怪时，各场互不掺。
class FightTracker {
public:
    FightConfig config;
    bool Active() const noexcept { for (const auto& l : lanes_) if (l.active) return true; return false; }
    // 面板显示的那场：本机所在的那场；它没在打时取正在打的 Boss 场（队友在别处打 Boss）
    bool FocusActive() const noexcept { return Focus() != nullptr; }
    bool BossSeen() const noexcept { const Lane* f = Focus(); return f && f->key; }
    U64 StartMs() const noexcept { U64 s = 0; for (const auto& l : lanes_) if (l.active && (!s || l.start < s)) s = l.start; return s; }
    std::uint32_t Serial() const noexcept { return serial_; }            // 最近开场的那场
    std::uint32_t SerialLane() const noexcept { return serialLane_; }
    std::uint32_t LocalLane() const noexcept { return localLane_; }

    // localLane：本机此刻在哪场（Boss 血条名字 ID，0 = 小怪）；bossMaxHp 记到本机那场
    // split：和本机这次的累计同一拍切下来的明细，记进同一场；用完清空（没场可记时和零头一起丢）
    void Update(U64 now, const std::vector<Sample>& samples, std::uint32_t localLane, std::uint32_t bossMaxHp, bool nightlordBar = false, detail::Detail* split = nullptr) {
        localLane_ = localLane == kLaneFollow ? 0 : localLane;
        struct Change { std::size_t known; std::uint32_t lane; Counters delta; bool activity; };
        std::vector<Change> changes; changes.reserve(samples.size());
        for (const auto& s : samples) {
            const std::uint32_t lane = s.local || s.lane == kLaneFollow ? localLane_ : s.lane;
            std::size_t i = Index(s.id);
            const bool firstTotals = s.hasTotals && (i == known_.size() || !known_[i].hasTotals);
            if (i == known_.size()) { Add(s); known_[i].lane = lane; }
            Known& k = known_[i];
            Refresh(k, s);
            const std::uint32_t was = k.lane; k.lane = lane;
            if (!s.hasTotals) continue;
            if (firstTotals) {
                // 第一次收到累计：本场基线来自本人，不把收到前的终身累计算进本场
                k.hasTotals = true; k.last = s.total;
                if (!s.hintFight) continue;
                const Counters base = Clamp(s.hintBaseline, s.total);
                if (!Activity(s.total, base)) continue;
                Lane& l = Open(lane, now, std::min<U64>(s.hintAgeMs, 86400000));
                Credit(l, k.id, Sub(s.total, base)); l.lastActivity = now;
                continue;
            }
            changes.push_back({i, lane ? lane : was, Sub(s.total, k.last), Activity(s.total, k.last)});
            k.last = s.total;
        }
        // 有动静的场开场；有人亮着血条的 Boss 场也开场
        for (const auto& c : changes) if (c.activity) Open(c.lane, now, 0).lastActivity = now;
        for (const auto& k : known_) if (k.lane && (k.local || k.inParty)) (void)Open(k.lane, now, 0);
        // 增量记账：没开场的场里的零头（没动静）丢掉，和旧版一样；在场的人这场没出手也列出
        for (const auto& c : changes) if (Lane* l = ActiveLane(c.lane)) {
            Credit(*l, known_[c.known].id, c.delta);
            if (split && known_[c.known].local) { l->split.Merge(*split); split->Clear(); }
        }
        if (split) split->Clear();
        for (const auto& k : known_) if (k.local || k.inParty) if (Lane* l = ActiveLane(k.lane)) Credit(*l, k.id, Counters{});
        if (localLane_) if (Lane* l = ActiveLane(localLane_)) {
            l->bossMaxHp = std::max(l->bossMaxHp, bossMaxHp);
            l->nightlord = l->nightlord || nightlordBar;
        }
        for (auto& l : lanes_) {
            if (!l.active) continue;
            const U64 from = l.lastActivity ? l.lastActivity : l.start, quiet = now > from ? now - from : 0;
            if (!l.key) { if (quiet >= config.idleMs) Finish(l, EndReason::Idle); continue; }
            bool present = false;
            for (const auto& k : known_) if (k.lane == l.key && (k.local || k.inParty)) present = true;
            if (present) { l.emptySince = 0; if (quiet >= config.bossHoldMs) Finish(l, EndReason::Idle); continue; }
            if (!l.emptySince) l.emptySince = now;
            if (now - l.emptySince >= config.bossQuietMs && quiet >= config.bossQuietMs) Finish(l, EndReason::Boss);
        }
        lanes_.erase(std::remove_if(lanes_.begin(), lanes_.end(), [](const Lane& l) { return !l.active && l.key; }), lanes_.end());
    }
    void WorldChanged() noexcept { for (auto& l : lanes_) if (l.active) Finish(l, EndReason::World); }
    // 这场见过的 Boss 血条名字，按出现先后用“、”连起来；放不下的不再加
    void NoteBossName(std::uint32_t lane, const char* name) noexcept {
        Lane* l = lane ? ActiveLane(lane) : nullptr;
        if (!l || !name || !name[0]) return;
        char* names = l->bossName;
        const std::size_t used = std::strlen(names), add = std::strlen(name);
        for (const char* at = std::strstr(names, name); at; at = std::strstr(at + 1, name))
            if ((at == names || (at - names >= 3 && std::strncmp(at - 3, "、", 3) == 0)) && (at[add] == 0 || std::strncmp(at + add, "、", 3) == 0)) return;   // i18n-ignore: join mark (BossLabel)
        if (!used) { CopyName(names, sizeof l->bossName, name, add); return; }
        if (used + 3 + add >= sizeof l->bossName) return;
        std::memcpy(names + used, "、", 3);   /* i18n-ignore: join mark */ std::memcpy(names + used + 3, name, add); names[used + 3 + add] = 0;
    }
    void NoteBossName(const char* name) noexcept { NoteBossName(localLane_, name); }
    // 这场 Boss 血条底下的身体（多部位、换阶段都算）；打完时用来把 Boss 本体和旁边的小怪分开
    void NoteBossBody(std::uint32_t lane, U64 handle) {
        Lane* l = lane ? ActiveLane(lane) : nullptr;
        if (!l || !handle || l->bodies.size() >= 64) return;
        for (const U64 b : l->bodies) if (detail::SameBody(b, handle)) return;
        l->bodies.push_back(handle);
    }
    // 正在打的 Boss 场（本机开始亮血条时，血条里有其中哪场的 ID 就并进那场）
    std::vector<std::uint32_t> ActiveBossLanes() const {
        std::vector<std::uint32_t> out;
        for (const auto& l : lanes_) if (l.active && l.key) out.push_back(l.key);
        return out;
    }
    // 正在打、还没有名字的 Boss 场（本机没亮这条血条，名字要按 ID 查）
    std::vector<std::uint32_t> UnnamedBossLanes() const {
        std::vector<std::uint32_t> out;
        for (const auto& l : lanes_) if (l.active && l.key && !l.bossName[0]) out.push_back(l.key);
        return out;
    }
    // 手动清：各场丢掉，不结算。之后的动静算新的一场。
    void Discard() noexcept { finished_.clear(); for (auto& l : lanes_) Reset(l); }
    bool TakeFinished(FightRecord& out, EndReason& why) noexcept {
        if (finished_.empty()) return false;
        out = std::move(finished_.front().record); why = finished_.front().why; finished_.erase(finished_.begin()); return true;
    }
    // 实时面板：显示的那场的数字；没在打时为空。
    void Live(FightRecord& out, U64 now) const {
        out = FightRecord{};
        if (const Lane* f = Focus()) Build(*f, out, now);
    }
    // 发给队友的“本场基线”：id 这人所在那场开场时的累计（中途才看见他的电脑用）
    bool Hint(U64 id, U64 now, Counters& baseline, U64& age) const noexcept {
        baseline = {}; age = 0;
        const Known* k = FindKnown(id);
        const Lane* l = k ? ActiveLane(k->lane) : nullptr;
        if (!l) return false;
        Counters mine{};
        for (const auto& a : l->acc) if (a.id == id) mine = a.delta;
        baseline = Sub(k->last, mine); age = now > l->start ? now - l->start : 0;
        return true;
    }
    std::size_t KnownCount() const noexcept { return known_.size(); }
    void ForgetAbsent() {
        if (!Active()) known_.erase(std::remove_if(known_.begin(), known_.end(), [](const Known& k) { return !k.inParty; }), known_.end());
    }

private:
    struct Known {
        U64 id = 0; Counters last{};
        std::uint32_t lane = 0;
        bool local = false, inParty = false, hasTotals = false, team = false; std::int32_t hero = -1; char name[wire::NameBytes]{};
    };
    struct Share { U64 id = 0; Counters delta{}; };
    struct Lane {
        std::uint32_t key = 0, serial = 0, bossMaxHp = 0;
        bool active = false, nightlord = false;
        U64 start = 0, lastActivity = 0, emptySince = 0;
        char bossName[wire::NameBytes]{};
        std::vector<Share> acc;   // 这场每人的增量（在场就有一行）
        detail::Detail split; std::vector<U64> bodies;   // 本机的明细、Boss 血条底下的身体
    };
    struct Done { FightRecord record; EndReason why = EndReason::Idle; };
    std::vector<Known> known_;
    std::vector<Lane> lanes_;
    std::vector<Done> finished_;
    std::uint32_t serial_ = 0, serialLane_ = 0, localLane_ = 0;

    static Counters Clamp(const Counters& baseline, const Counters& total) noexcept {
        Counters r; for (int i = 0; i < StatCount; ++i) r[i] = std::min(baseline[i], total[i]); return r;
    }
    std::size_t Index(U64 id) const noexcept { std::size_t i = 0; while (i < known_.size() && known_[i].id != id) ++i; return i; }
    const Known* FindKnown(U64 id) const noexcept { const auto i = Index(id); return i < known_.size() ? &known_[i] : nullptr; }
    void Add(const Sample& s) { known_.push_back(Known{}); known_.back().id = s.id; Refresh(known_.back(), s); }
    static void Refresh(Known& k, const Sample& s) noexcept {
        k.local = s.local; k.inParty = s.inParty; k.team = k.team || s.hasTeam;
        if (s.hero >= 0) k.hero = s.hero;
        if (s.name[0]) { std::memcpy(k.name, s.name, sizeof k.name); k.name[sizeof k.name - 1] = 0; }
    }
    Lane* ActiveLane(std::uint32_t key) noexcept { for (auto& l : lanes_) if (l.active && l.key == key) return &l; return nullptr; }
    const Lane* ActiveLane(std::uint32_t key) const noexcept { for (const auto& l : lanes_) if (l.active && l.key == key) return &l; return nullptr; }
    const Lane* Focus() const noexcept {
        if (const Lane* mine = ActiveLane(localLane_)) return mine;
        const Lane* best = nullptr;
        for (const auto& l : lanes_) if (l.active && l.key && (!best || std::max(l.lastActivity, l.start) > std::max(best->lastActivity, best->start))) best = &l;
        return best;
    }
    // 开场（已开就原样返回）；backdate = 对方报告的本场已经打了多久
    Lane& Open(std::uint32_t key, U64 now, U64 backdate) {
        Lane* l = nullptr;
        for (auto& x : lanes_) if (x.key == key) { l = &x; break; }
        if (!l) { lanes_.push_back(Lane{}); l = &lanes_.back(); l->key = key; }
        if (!l->active) {
            Reset(*l); l->active = true; l->start = now - std::min(now, backdate); l->serial = ++serial_; serialLane_ = key;
        }
        return *l;
    }
    static void Reset(Lane& l) noexcept { l.active = l.nightlord = false; l.lastActivity = l.emptySince = 0; l.bossMaxHp = 0; l.bossName[0] = 0; l.acc.clear(); l.split.Clear(); l.bodies.clear(); }
    static void Credit(Lane& l, U64 id, const Counters& delta) {
        for (auto& a : l.acc) if (a.id == id) { a.delta = dm::Add(a.delta, delta); return; }
        l.acc.push_back({id, delta});
    }
    void Build(const Lane& l, FightRecord& out, U64 now) const {
        out.serial = l.serial; out.lane = l.key; out.startMs = l.start;
        out.endMs = now; out.boss = l.key != 0; out.bossMaxHp = l.bossMaxHp;
        out.resultFight = l.nightlord;
        std::memcpy(out.bossName, l.bossName, sizeof out.bossName);
        U64 leader = 0, leaderUnattr = 0;
        for (const auto& a : l.acc) {
            const Known* k = FindKnown(a.id);
            if (!k) continue;
            const Counters& d = a.delta;
            const bool any = d[Damage] || d[Taken] || d[Unattr];
            if (!k->inParty && !any) continue;      // 不在队里、这场也没出手的不列
            Row r; r.id = k->id; r.local = k->local; r.inParty = k->inParty; r.hero = k->hero; r.delta = d;
            r.synced = k->local || k->hasTotals; r.team = k->team;
            std::memcpy(r.name, k->name, sizeof r.name);
            out.rows.push_back(r);
            // 未归属只取一个人（ID 最小的）的：同一份持续伤害可能好几台电脑都看到，不能相加。
            if (!leader || k->id < leader) { leader = k->id; leaderUnattr = d[Unattr]; }
        }
        out.unattributed = leaderUnattr;
        std::stable_sort(out.rows.begin(), out.rows.end(), [](const Row& a, const Row& b) {
            if (a.delta[Damage] != b.delta[Damage]) return a.delta[Damage] > b.delta[Damage];
            if (a.local != b.local) return a.local;
            return a.id < b.id;
        });
    }
    void Finish(Lane& l, EndReason why) {
        const U64 end = l.lastActivity ? l.lastActivity : l.start;
        FightRecord r; Build(l, r, end); r.endMs = end;
        if (!l.split.Empty()) {
            auto split = std::make_shared<detail::Fight>();
            split->bossKnown = l.key && !l.bodies.empty(); if (split->bossKnown) split->boss = l.split.On(l.bodies);
            split->all = std::move(l.split); r.split = std::move(split);
        }
        Reset(l);
        if (r.TotalDamage() < std::max<U64>(1, config.minDamage)) return;
        finished_.push_back({std::move(r), why});
    }
};

// ---------------------------------------------------------------- 一局（一次出征，从出发到结束）
// 一局 = 若干场战斗。局的开始、结束由宿主告诉（进出征地图、结算画面）；没收到开始就打起来时自动开一局。
// 全局数字是各场相加，所以和战斗一样各台电脑一致。
// ---------------------------------------------------------------- 结算信息（游戏结算画面用的那套数据）
// 每人：装备、等级、路线。本机自己读（不受人数限制），队友的由队友发来；没发来的用游戏原生的 3 个结算槽位补。
// 路线是结算地图的坐标（游戏已换算好），不是世界坐标。读不到的都留空，战绩照常写。
struct WeaponSnap {
    std::uint32_t id = UINT32_MAX;                              // 带类别位的物品 ID；武器高 4 位为 0；无效 = 0xFFFFFFFF
    std::array<std::int32_t, 5> effects{-1, -1, -1, -1, -1};   // AttachEffectParam（词条）
    std::array<std::uint8_t, 2> extra{};                      // 实例 +0x34/+0x35，另一条词条的编号，含义未全证
    std::int32_t value = -1;                                  // 结算画面武器旁的数值（游戏 0x1408B8260 为界面算的，E+0x48）；本机实时读不到时 -1
    bool Valid() const noexcept { return id != UINT32_MAX && id != 0; }
};
// 遗物：EquipParamAntique ID（去掉类别位）+ 三条效果和各自配对的不利效果（深夜遗物；AttachEffectParam，-1 = 空）
struct RelicSnap {
    std::uint32_t id = 0;
    std::array<std::int32_t, 3> effects{-1, -1, -1}, curses{-1, -1, -1};
    bool Valid() const noexcept { return id != 0; }
};
// 这局装的六格遗物（前三普通、后三深夜）和献器（AntiqueStandParam ID；-1 = 证明不了是哪个，比如游戏结算槽位补的）
struct RelicLoadout {
    std::int32_t vessel = -1;
    std::array<RelicSnap, 6> slots{};
    bool Valid() const noexcept { if (vessel > 0) return true; for (const auto& s : slots) if (s.Valid()) return true; return false; }
};
// 原样拼进战绩的 JSON（遗物、天赋树、诅咒；天赋树是队友发来的）必须正好是一个完整的对象：严格按 JSON 语法走一遍
// （字符串转义、合法 UTF-8、数字、true/false/null、括号配对），对象之外不能再有别的字符，否则队友能在 "}" 后面接字段改别人的战绩。
// 只认空格作空白、不收控制字符（和以前一样），最多嵌套 32 层。
inline bool JsonObjectOk(const std::string& s) noexcept {
    const auto* p = reinterpret_cast<const unsigned char*>(s.data());
    const std::size_t n = s.size();
    constexpr unsigned kMaxDepth = 32;
    std::size_t i = 0;
    std::uint64_t objects = 0;   // 第 k 位 = 第 k+1 层是对象（否则是数组）
    unsigned depth = 0;
    const auto space = [&] { while (i < n && p[i] == ' ') ++i; };
    const auto digit = [&] { return i < n && p[i] >= '0' && p[i] <= '9'; };
    const auto hex = [](unsigned char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); };
    const auto text = [&] {   // p[i] == '"'
        for (++i; i < n;) {
            const unsigned char c = p[i];
            if (c == '"') { ++i; return true; }
            if (c < 0x20) return false;
            if (c == '\\') {
                if (++i >= n) return false;
                const unsigned char e = p[i];
                if (e == 'u') { if (n - i < 5 || !hex(p[i+1]) || !hex(p[i+2]) || !hex(p[i+3]) || !hex(p[i+4])) return false; i += 5; continue; }
                if (e != '"' && e != '\\' && e != '/' && e != 'b' && e != 'f' && e != 'n' && e != 'r' && e != 't') return false;
                ++i; continue;
            }
            if (c < 0x80) { ++i; continue; }
            std::size_t len; std::uint32_t cp;
            if (c >= 0xC2 && c <= 0xDF) { len = 2; cp = c & 0x1Fu; }
            else if (c >= 0xE0 && c <= 0xEF) { len = 3; cp = c & 0x0Fu; }
            else if (c >= 0xF0 && c <= 0xF4) { len = 4; cp = c & 0x07u; }
            else return false;
            if (n - i < len) return false;
            for (std::size_t k = 1; k < len; ++k) { if ((p[i+k] & 0xC0) != 0x80) return false; cp = (cp << 6) | (p[i+k] & 0x3Fu); }
            if ((len == 3 && (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF))) || (len == 4 && (cp < 0x10000 || cp > 0x10FFFF))) return false;
            i += len;
        }
        return false;
    };
    const auto key = [&] { space(); if (i >= n || p[i] != '"' || !text()) return false; space(); if (i >= n || p[i] != ':') return false; ++i; return true; };
    if (n == 0 || p[0] != '{') return false;
    for (;;) {
        // 一个值
        space();
        if (i >= n) return false;
        const unsigned char c = p[i];
        if (c == '{' || c == '[') {
            if (depth >= kMaxDepth) return false;
            objects = (objects << 1) | (c == '{' ? 1u : 0u); ++depth; ++i; space();
            if (i < n && p[i] == (c == '{' ? '}' : ']')) { ++i; --depth; objects >>= 1; }
            else if (c == '{') { if (!key()) return false; continue; }
            else continue;
        } else if (c == '"') { if (!text()) return false; }
        else if (c == 't') { if (n - i < 4 || std::memcmp(p + i, "true", 4) != 0) return false; i += 4; }
        else if (c == 'f') { if (n - i < 5 || std::memcmp(p + i, "false", 5) != 0) return false; i += 5; }
        else if (c == 'n') { if (n - i < 4 || std::memcmp(p + i, "null", 4) != 0) return false; i += 4; }
        else if (c == '-' || (c >= '0' && c <= '9')) {
            if (c == '-') ++i;
            if (i < n && p[i] == '0') ++i;
            else if (i < n && p[i] >= '1' && p[i] <= '9') { while (digit()) ++i; }
            else return false;
            if (i < n && p[i] == '.') { ++i; if (!digit()) return false; while (digit()) ++i; }
            if (i < n && (p[i] == 'e' || p[i] == 'E')) { ++i; if (i < n && (p[i] == '+' || p[i] == '-')) ++i; if (!digit()) return false; while (digit()) ++i; }
        } else return false;
        // 值后面：逗号接下一个、或者收括号；最外层收完就必须到头
        for (;;) {
            space();
            if (depth == 0) return i == n;
            if (i >= n) return false;
            const bool object = objects & 1u;
            if (p[i] == ',') { ++i; if (object && !key()) return false; break; }
            if (p[i] == (object ? '}' : ']')) { ++i; --depth; objects >>= 1; continue; }
            return false;
        }
    }
}
// 遗物大改后：原生六格空着，遗物由 Abyss 按人给成 JSON（{"v":2,...}，词条文字和数值是当时版本的）。
// 只收像样的：v2 开头、不太长、是一个完整的 JSON 对象（JsonObjectOk）
inline bool RelicsV2Ok(const std::string& s) noexcept {
    if (s.size() < 16 || s.size() > 32768 || s.compare(0,7,"{\"v\":2,") != 0 || s.back() != '}') return false;
    return JsonObjectOk(s);
}
// 这局各人的遗物（id 0 = 本机，其余是 Steam ID）：读到新的就换，读不到的沿用这局上次读到的（出发后换不了遗物）
inline void KeepRelicsV2(std::vector<std::pair<U64,std::string>>& kept,U64 id,std::string json) {
    if (!RelicsV2Ok(json)) return;
    for (auto& k : kept) if (k.first == id) { k.second = std::move(json); return; }
    if (kept.size() < 8) kept.emplace_back(id,std::move(json));
}
inline const std::string* RelicsV2Of(const std::vector<std::pair<U64,std::string>>& kept,U64 id) noexcept {
    for (const auto& k : kept) if (k.first == id) return &k.second;
    return nullptr;
}
// 天赋树：Abyss 给的本机英雄天赋树 JSON（{"v":1,"h":英雄,...}，EldenNR_TreeRecordV1；节点、文字是当时版本的），
// 队友的随 DMV1 发来。只收像样的：v1 开头、不太长、是一个完整的 JSON 对象（JsonObjectOk）
constexpr std::size_t kTreeBytes = 24576;
inline bool TreeOk(const std::string& s) noexcept {
    if (s.size() < 16 || s.size() > kTreeBytes || s.compare(0,11,"{\"v\":1,\"h\":") != 0 || s.back() != '}') return false;
    return JsonObjectOk(s);
}
// 深渊的本局诅咒：Abyss 的 EldenNR_RunCursesV1（{"v":1,"lv":等级,...,"list":[...]}）。只收像样的：
// v1 开头、不太长（全开 51 项约 6 KB）、是一个完整的 JSON 对象（JsonObjectOk）
constexpr std::size_t kCursesBytes = 16384;
inline bool CursesOk(const std::string& s) noexcept {
    if (s.size() < 16 || s.size() > kCursesBytes || s.compare(0,12,"{\"v\":1,\"lv\":") != 0 || s.back() != '}') return false;
    return JsonObjectOk(s);
}
struct RoutePoint { std::uint32_t ms = 0; float x = 0, y = 0; };
enum class LoadoutSource : std::uint8_t { None, Self, Peer, Native };
struct Loadout {
    U64 id = 0;                                   // Steam ID，和 Row.id 对应
    std::int32_t level = -1;
    std::array<WeaponSnap, 6> weapons{};          // 装配槽 0..5：偶数左手、奇数右手（艾尔登法环 ChrAsm 的顺序）
    std::array<std::int32_t, 4> accessories{-1, -1, -1, -1};
    std::array<std::uint32_t, 7> stats{};         // 结算画面那几格原始数值（P+0x2C、P+0x30..0x44），含义未全证
    bool statsValid = false;
    std::int32_t downs = -1;                      // 本局倒地次数（各人自己数的；-1 = 不知道，比如对方没装新版）
    std::int32_t rescues = -1;                    // 本局救起队友次数（各人自己的结算日志 5005；-1 = 不知道）
    RelicLoadout relics;                          // 各人自己读的；游戏结算槽位里没有遗物
    std::string powers;                           // 潜在能力，Abyss 的中文快照，仅写战绩
    std::string relicsV2;                         // 遗物大改后的遗物：Abyss 给的 JSON 对象（EldenNR_RelicRecordV1），原样写进战绩；空 = 没有，写上面的旧遗物
    std::string tree;                             // 天赋树：Abyss 给的 JSON 对象（EldenNR_TreeRecordV1），原样写进战绩；空 = 没有
    LoadoutSource source = LoadoutSource::None;
    std::vector<RoutePoint> route;
};
constexpr std::size_t kRoutePoints = 720;         // 写进战绩、发给队友的路线最多这么多点
// 按时间均匀抽点，首尾保留
inline std::vector<RoutePoint> ThinRoute(const std::vector<RoutePoint>& all, std::size_t cap = kRoutePoints) {
    if (all.size() <= cap || cap < 2) return all;
    std::vector<RoutePoint> out; out.reserve(cap);
    for (std::size_t i = 0; i < cap; ++i) out.push_back(all[(i * (all.size() - 1) + (cap - 1) / 2) / (cap - 1)]);
    out.back() = all.back();
    return out;
}
struct PhaseSpan { std::uint8_t a = 0, b = 0; float value = 0, x = 0, y = 0; std::uint32_t startMs = 0, endMs = 0; };
struct LogEvent { std::uint32_t ms = 0; std::int32_t logId = 0; std::uint8_t arg = 0; std::uint32_t aux = 0; float x = 0, y = 0; };
// 结算地图换算（本机）：地图号 + 换算参数原值，以后对地图底图用
struct MapContext {
    std::uint32_t raw = 0;
    std::uint8_t tileX = 0, tileZ = 0;
    float originX = 0, originZ = 0, offsetX = 0, offsetY = 0, scale = 0;
    bool valid = false;
};

enum class RunOutcome : std::uint8_t { Unknown, Victory, Defeat, Left };
// 战绩和续记共用同一套有向去重规则。上限按联机表的 16 个位置算。
struct Kudo {
    U64 from = 0, to = 0;
    bool Valid() const noexcept { return from != to && wire::Individual(from) && wire::Individual(to); }
    bool operator==(const Kudo&) const = default;
};
constexpr std::size_t kKudosMembers = 16, kMaxKudos = kKudosMembers * (kKudosMembers - 1);
inline bool AddKudo(std::vector<Kudo>& list, Kudo pair) {
    if (!pair.Valid() || list.size() >= kMaxKudos || std::find(list.begin(), list.end(), pair) != list.end()) return false;
    list.push_back(pair);
    return true;
}
struct RunRecord {
    std::uint32_t serial = 0;
    U64 startMs = 0, endMs = 0;       // 本机时钟（开机以来毫秒）
    std::int64_t wallStart = 0;       // 开始时的本地时间（秒），历史里显示日期用
    RunOutcome outcome = RunOutcome::Unknown;
    bool finished = false;
    U64 expedition = 0;               // 这次出征的 Steam 房间（重连回来不变，认“同一局”用）；0 = 不知道。不进 .dmh
    // 这局的模式和难度（永夜模块 EldenNR_RunModeV1）：bits 0..3 模式 1 普通 2 深夜 3 永夜 4 深渊，8..15 等级，
    // bit 16 勇敢举动；0 = 不知道（没有永夜模块、旧版）。只写进战绩 JSON，不进 .dmh
    std::uint32_t mode = 0;
    // 深渊的本局诅咒（永夜模块 EldenNR_RunCursesV1）：Abyss 给的 JSON 对象原样（名字、说明、点数是当时版本的），
    // 写进战绩的 "curses"；空 = 不是深渊或旧版。不进 .dmh
    std::string curses;
    std::vector<FightRecord> fights;  // 按时间先后
    // 结算信息：只写进战绩 JSON（不进 .dmh 历史）
    std::vector<Kudo> kudos;
    // 这局的 MVP：结算页亮出的那位，没开结算页时是房主定的；0 = 评过、没有。没值 = 没定过，启动器自己算
    std::optional<U64> mvp;
    std::vector<Loadout> loadouts;
    std::vector<PhaseSpan> phases;
    std::vector<LogEvent> events;
    MapContext map;
    const Loadout* LoadoutOf(U64 id) const noexcept { for (const auto& l : loadouts) if (l.id == id) return &l; return nullptr; }
    U64 DurationMs() const noexcept { return endMs > startMs ? endMs - startMs : 0; }
    int BossCount() const noexcept { int n = 0; for (const auto& f : fights) n += f.boss ? 1 : 0; return n; }
    // 全局：每人各场相加。时长 = 各场战斗时长之和（秒伤按真正在打的时间算）。
    FightRecord Summary() const {
        FightRecord out; out.serial = serial; out.startMs = 0;
        U64 combat = 0;
        for (const auto& f : fights) {
            combat += f.DurationMs(); out.unattributed += f.unattributed; out.boss = out.boss || f.boss;
            out.bossMaxHp = std::max(out.bossMaxHp, f.bossMaxHp);
            for (const auto& r : f.rows) {
                Row* m = nullptr; for (auto& x : out.rows) if (x.id == r.id) { m = &x; break; }
                if (!m) { out.rows.push_back(r); continue; }
                m->delta = Add(m->delta, r.delta);
                m->local = m->local || r.local; m->inParty = r.inParty;     // 以最近一场为准
                m->synced = m->synced || r.synced; m->team = m->team || r.team;
                if (r.hero >= 0) m->hero = r.hero;
                if (r.name[0]) std::memcpy(m->name, r.name, sizeof m->name);
            }
        }
        out.endMs = combat;
        std::stable_sort(out.rows.begin(), out.rows.end(), [](const Row& a, const Row& b) {
            if (a.delta[Damage] != b.delta[Damage]) return a.delta[Damage] > b.delta[Damage];
            if (a.local != b.local) return a.local;
            return a.id < b.id;
        });
        return out;
    }
};
// 按 Steam ID 接上潜在能力。即使没有队友装备包或原生槽位（第 4～6 人），也能单独记这份。
inline void AttachPowers(RunRecord& run, const PowerList& lists, U64 self) {
    if (lists.empty()) return;
    for (const auto& row : run.Summary().rows) {
        const bool mine = row.local || (self && row.id == self);
        if (!mine && !row.id) continue;
        const auto* json = PowersOf(lists, mine ? 0 : row.id);
        if (!json || !PowersOk(*json)) continue;
        auto it = std::find_if(run.loadouts.begin(), run.loadouts.end(), [&](const auto& l) { return l.id == row.id; });
        if (it == run.loadouts.end()) {
            auto& l = run.loadouts.emplace_back();
            l.id = row.id; l.powers = *json;
        } else it->powers = *json;
    }
}
// 实时面板的一段：上一场 Boss 战打完以来打完的各场 + 正在打的这场（可无），每人相加，时长 = 各场战斗时长之和。
// 小怪战打完不清零（队里有人还在打就一直往上加），Boss 战打完才清。
inline FightRecord SegmentSummary(const std::vector<FightRecord>& finished, const FightRecord* current) {
    RunRecord joined; joined.fights = finished;
    if (current && !current->rows.empty()) joined.fights.push_back(*current);
    FightRecord out = joined.Summary();
    out.serial = static_cast<std::uint32_t>(finished.size() + (current ? 1 : 0));
    out.boss = current && current->boss;
    if (current) std::memcpy(out.bossName, current->bossName, sizeof out.bossName);
    return out;
}
class RunTracker {
public:
    void SeedSerial(std::uint32_t latest) noexcept { serial_ = std::max(serial_, latest); }
    bool InRun() const noexcept { return active_; }
    const RunRecord& Current() const noexcept { return cur_; }
    // 进出征地图。上一局还开着（没收到结束）就先收掉。
    void Begin(U64 now, std::int64_t wall) {
        if (active_) End(now, RunOutcome::Unknown);
        cur_ = RunRecord{}; cur_.serial = ++serial_; cur_.startMs = now; cur_.wallStart = wall; active_ = true;
    }
    void AddFight(const FightRecord& f, std::int64_t wall) {
        if (!active_) Begin(f.startMs, wall);
        cur_.fights.push_back(f);
        if (cur_.fights.size() > kMaxFights) cur_.fights.erase(cur_.fights.begin());
    }
    // 一局结束：没打过的局不记。
    void End(U64 now, RunOutcome outcome) {
        if (!active_) return;
        active_ = false; cur_.endMs = std::max(now, cur_.startMs); cur_.outcome = outcome; cur_.finished = true;
        if (cur_.fights.empty()) return;
        finished_ = std::move(cur_); pending_ = true; cur_ = RunRecord{};
    }
    bool TakeFinished(RunRecord& out) { if (!pending_) return false; out = std::move(finished_); finished_ = RunRecord{}; pending_ = false; return true; }
    void NoteKudo(Kudo pair) { if (active_) AddKudo(cur_.kudos, pair); }
    void NoteMvp(U64 id) noexcept { if (active_) cur_.mvp = id; }
    void SetExpedition(U64 id) noexcept { if (active_ && !cur_.expedition) cur_.expedition = id; }
    // 永夜模块每秒报一次。永夜／深渊（3、4）一旦报过就不让深夜／普通盖掉：开局读图时成员的永夜还没接上、
    // 结算回圆桌前永夜已经收摊，那几秒它照的是深夜的选择
    void SetMode(std::uint32_t mode) noexcept {
        if (!active_ || !mode) return;
        const auto rank = [](std::uint32_t m) { return (m & 15U) >= 3 ? 2 : m ? 1 : 0; };
        if (rank(mode) >= rank(cur_.mode)) cur_.mode = mode;
    }
    // 深渊的本局诅咒：和 SetMode 同一处每秒报一次；空的（局末永夜收摊、旧版）不盖掉已记下的
    void SetCurses(std::string json) {
        if (active_ && CursesOk(json) && json != cur_.curses) cur_.curses = std::move(json);
    }
    // 重连回同一次出征：上次没分出胜负就断开的那局接到这局前面（局号、开始时间用上次的，战斗按先后接上）。
    // fromDisk = 上次是从 .dmh 读回来的（游戏重开过）：startMs 是 0、各场时间相对开局，按真实时间差换到本机时钟。
    void Adopt(RunRecord previous, U64 now, std::int64_t wallNow, bool fromDisk) {
        if (!active_) return;
        if (fromDisk) {
            const U64 elapsed = wallNow > previous.wallStart && previous.wallStart > 0 ? static_cast<U64>(wallNow - previous.wallStart) * 1000 : 0;
            const U64 start = std::min(cur_.startMs, now > elapsed ? now - elapsed : 0);
            for (auto& f : previous.fights) { f.startMs += start; f.endMs += start; }
            previous.startMs = start;
        }
        cur_.serial = previous.serial; cur_.wallStart = previous.wallStart; cur_.startMs = std::min(cur_.startMs, previous.startMs);
        if (!cur_.expedition) cur_.expedition = previous.expedition;
        if (!cur_.mode) cur_.mode = previous.mode;
        if (cur_.curses.empty()) cur_.curses = std::move(previous.curses);
        for (const auto pair : cur_.kudos) AddKudo(previous.kudos, pair);
        cur_.kudos = std::move(previous.kudos);
        previous.fights.insert(previous.fights.end(), cur_.fights.begin(), cur_.fights.end());
        cur_.fights = std::move(previous.fights);
        while (cur_.fights.size() > kMaxFights) cur_.fights.erase(cur_.fights.begin());
    }
    static constexpr std::size_t kMaxFights = 200;
private:
    RunRecord cur_{}, finished_{};
    bool active_ = false, pending_ = false;
    std::uint32_t serial_ = 0;
};

// 断线续记的小记录（DamageMeter.resume）：出征中、没分出胜负就离开时记下是哪局、哪次出征、最后什么时候还在。
// 游戏关掉重开后，回到同一次出征（房间相同、30 分钟内）就把 .dmh 里那局接着记。
struct ResumeNote {
    // 保留 DMRESUME1 首行；其后每人一行，Steam ID + 空格 + 单行 JSON。仍以出征号和 .dmh 的局号、开始时间认同一局。
    PowerList powers;
    std::vector<Kudo> kudos;   // K <from> <to>，旧记录没有这一行
    static constexpr std::size_t kMaxBytes = 256 + kPowerPlayers * (kPowersBytes + 22) + kMaxKudos * 44;
    std::uint32_t serial = 0; std::int64_t wallStart = 0, lastWall = 0; U64 expedition = 0;
    static constexpr std::int64_t kWindowSeconds = 1800;
    bool Valid() const noexcept { return serial && wallStart > 0 && lastWall > 0 && expedition; }
    bool Matches(const RunRecord& r) const noexcept { return r.serial == serial && r.wallStart == wallStart; }
    bool Fresh(std::int64_t wallNow) const noexcept { return Valid() && wallNow >= lastWall && wallNow - lastWall <= kWindowSeconds; }
    std::string Encode() const {
        char b[160]; std::snprintf(b, sizeof b, "DMRESUME1 %u %lld %llu %lld\n", serial, static_cast<long long>(wallStart), static_cast<unsigned long long>(expedition), static_cast<long long>(lastWall));
        std::string text = b;
        for (const auto& [steam, json] : powers)
            if (PowersOk(json)) text += std::to_string(steam) + ' ' + json + '\n';
        for (const auto pair : kudos)
            text += "K " + std::to_string(pair.from) + ' ' + std::to_string(pair.to) + '\n';
        return text;
    }
    static bool Decode(const std::string& text, ResumeNote& out) {
        out = {}; unsigned serial = 0; long long start = 0, last = 0; unsigned long long expedition = 0; char tail = 0;
        const auto header = text.find('\n');
        if (text.size() > kMaxBytes || std::min(header, text.size()) > 256 || sscanf_s(text.c_str(), "DMRESUME1 %u %lld %llu %lld%c", &serial, &start, &expedition, &last, &tail, 1u) < 4) return false;
        out.serial = serial; out.wallStart = start; out.expedition = expedition; out.lastWall = last;
        if (!out.Valid()) { out = {}; return false; }
        std::size_t at = header;
        while (at != std::string::npos && at + 1 < text.size()) {
            ++at;
            const auto end = text.find('\n', at);
            if (end == std::string::npos) return false;
            const auto stop = text.data() + end;
            if (text.compare(at, 2, "K ") == 0) {
                Kudo pair;
                const auto from = std::from_chars(text.data() + at + 2, stop, pair.from);
                if (from.ec != std::errc{} || from.ptr == stop || *from.ptr != ' ') return false;
                const auto to = std::from_chars(from.ptr + 1, stop, pair.to);
                if (to.ec != std::errc{} || to.ptr != stop || !AddKudo(out.kudos, pair)) return false;
                at = end;
                continue;
            }
            if (out.powers.size() >= kPowerPlayers) return false;
            U64 id = 0;
            const auto key = std::from_chars(text.data() + at, stop, id);
            if (key.ec != std::errc{} || key.ptr == stop || *key.ptr != ' ' || PowersOf(out.powers, id)) return false;
            std::string json(key.ptr + 1, stop);
            if (!PowersOk(json)) return false;
            out.powers.emplace_back(id, std::move(json));
            at = end;
        }
        return true;
    }
};

// 历史存盘：最近若干局，定长小端二进制。读不懂（版本不对、截断）就当没有。
namespace history {
constexpr std::uint32_t Magic = 0x31484D44U;   // "DMH1"
// 版本 2每行多存团队三项、行标志位 8 = 有团队数据；版本 1 照读（团队项为 0）
constexpr std::uint16_t Version = 2, VersionV1 = 1;
inline void PutU(std::vector<std::uint8_t>& b, U64 v, int n) { for (int i = 0; i < n; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i))); }
struct Reader {
    const std::uint8_t* p; std::size_t n, at = 0; bool ok = true;
    U64 U(int k) { if (!ok || at + std::size_t(k) > n) { ok = false; return 0; } U64 v = 0; for (int i = 0; i < k; ++i) v |= U64(p[at + std::size_t(i)]) << (8 * i); at += std::size_t(k); return v; }
    void Bytes(void* dst, std::size_t k) { if (!ok || at + k > n) { ok = false; return; } std::memcpy(dst, p + at, k); at += k; }
};
inline std::vector<std::uint8_t> Save(const std::vector<RunRecord>& runs) {
    std::vector<std::uint8_t> b;
    PutU(b, Magic, 4); PutU(b, Version, 2); PutU(b, StatCount, 2); PutU(b, runs.size(), 4);
    for (const auto& r : runs) {
        PutU(b, r.serial, 4); PutU(b, r.DurationMs(), 8); PutU(b, static_cast<U64>(r.wallStart), 8); PutU(b, static_cast<U64>(r.outcome), 1);
        PutU(b, r.fights.size(), 4);
        for (const auto& f : r.fights) {
            PutU(b, f.startMs >= r.startMs ? f.startMs - r.startMs : 0, 8); PutU(b, f.DurationMs(), 8); PutU(b, f.boss ? 1 : 0, 1); PutU(b, f.bossMaxHp, 4); PutU(b, f.unattributed, 8);
            b.insert(b.end(), f.bossName, f.bossName + sizeof f.bossName);
            PutU(b, f.rows.size(), 2);
            for (const auto& row : f.rows) {
                PutU(b, row.id, 8); PutU(b, (row.local ? 1 : 0) | (row.inParty ? 2 : 0) | (row.synced ? 0 : 4) | (row.team ? 8 : 0), 1); PutU(b, static_cast<std::uint32_t>(row.hero), 4);
                b.insert(b.end(), row.name, row.name + sizeof row.name);
                for (int i = 0; i < StatCount; ++i) PutU(b, ReservedStat(i) ? 0 : row.delta[i], 8);
            }
        }
    }
    return b;
}
inline bool Load(const std::uint8_t* data, std::size_t size, std::vector<RunRecord>& out) {
    out.clear();
    if (!data || size < 12 || size > 32 * 1024 * 1024) return false;
    std::vector<RunRecord> parsed;
    Reader r{data, size};
    if (r.U(4) != Magic) return false;
    const U64 version = r.U(2), stats = r.U(2);
    if (!((version == Version && stats == StatCount) || (version == VersionV1 && stats == kWireStats))) return false;
    const U64 count = r.U(4);
    if (!r.ok || count > 1000) return false;
    for (U64 i = 0; i < count && r.ok; ++i) {
        RunRecord run; run.serial = static_cast<std::uint32_t>(r.U(4)); run.startMs = 0; run.endMs = r.U(8);
        run.wallStart = static_cast<std::int64_t>(r.U(8)); const U64 oc = r.U(1); run.outcome = oc <= 3 ? static_cast<RunOutcome>(oc) : RunOutcome::Unknown; run.finished = true;
        const U64 fights = r.U(4); if (fights > RunTracker::kMaxFights) return false;
        for (U64 j = 0; j < fights && r.ok; ++j) {
            FightRecord f; f.serial = static_cast<std::uint32_t>(j + 1); f.startMs = r.U(8); f.endMs = f.startMs + r.U(8); f.boss = r.U(1) != 0;
            f.bossMaxHp = static_cast<std::uint32_t>(r.U(4)); f.unattributed = r.U(8);
            r.Bytes(f.bossName, sizeof f.bossName); f.bossName[sizeof f.bossName - 1] = 0;
            const U64 rows = r.U(2); if (rows > 64) return false;
            for (U64 k = 0; k < rows && r.ok; ++k) {
                Row row; row.id = r.U(8); const U64 fl = r.U(1); row.local = fl & 1; row.inParty = (fl & 2) != 0; row.synced = (fl & 4) == 0; row.team = (fl & 8) != 0; row.hero = static_cast<std::int32_t>(static_cast<std::uint32_t>(r.U(4)));
                r.Bytes(row.name, sizeof row.name); row.name[sizeof row.name - 1] = 0;
                for (int s = 0; s < static_cast<int>(stats); ++s) row.delta[s] = r.U(8);
                ClearReserved(row.delta);
                f.rows.push_back(row);
            }
            run.fights.push_back(std::move(f));
        }
        parsed.push_back(std::move(run));
    }
    if (!r.ok || r.at != size) return false;
    out = std::move(parsed);
    return true;
}
}

// 合并后的数字从 from 滚到 to：t = 距合并多久 / 滚动时长，先快后慢
inline U64 RollingAmount(U64 from, U64 to, float t) noexcept {
    if (t >= 1.0f || from >= to) return to;
    if (t < 0.0f) t = 0.0f;
    const float k = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
    return from + static_cast<U64>(static_cast<double>(to - from) * k);
}

// ---------------------------------------------------------------- 跳字缓存（只管显示，不影响统计）
// 伤害缓存：同一个敌人在 windowMs 内连续挨打，合成一个数字（累加、记下第几下）。合并时数字一直显示，数值从旧值滚到新值，
// 字号轻轻鼓一下，不重新淡入、不跳回原位（持续伤害跳得快时，每下重弹会一闪一闪）。
// 异常积累：每打一下跳一个百分比；同一敌人同一异常在短时间内连打，原地刷新。积满触发单独一条，带触发伤害（知道的话）。
// 异常伤害（游戏按异常状态结算的扣血：出血、冻伤爆发，中毒、腐败每跳）：先挂到刚触发的爆发上，挂不上就是异常颜色的小数字；
// 同一敌人同一异常只要数字还在屏幕上，后面每跳都累加进去。
struct PopupEntry {
    U64 id = 0, target = 0, amount = 0;
    std::uint32_t hits = 0;
    U64 lastMs = 0;                 // 最后一次刷新（从这里算多久后淡出）
    U64 bornMs = 0;                 // 第一次出现（淡入、弹一下、往上飘都从这里算；合并不改它）
    U64 fromAmount = 0;             // 合并那一刻屏幕上显示的数值，之后 kRollMs 内滚到 amount
    std::uint32_t gapMs = 0;        // 合并时距上一下多久（越密鼓得越小）；0 = 还没合并过
    bool kill = false, summon = false;
    int ailment = -1; float build = 0; bool proc = false;
    bool dot = false;               // ailment ≥ 0 时：这条是异常伤害数字（amount = 累计，hits = 合了几跳）
    int skill = SkillNone;          // > 0：技艺伤害数字（ailment 仍是 -1；amount = 累计，hits = 合了几段）
};
class PopupCache {
public:
    static constexpr std::size_t kMax = 48;
    static constexpr U64 kDamageLife = 1300, kStatusLife = 1100, kProcLife = 1700, kStatusMerge = 450, kProcDamageWindow = 400;
    static constexpr U64 kDotLife = 1500, kDotMerge = kDotLife, kProcAttachWindow = 800;
    static constexpr U64 kRollMs = 200;
    // 重演一次重放分很多段、几秒内陆续扣：还没消失就都并进同一条（同一位置不会叠两条）；最后一段之后 kSkillLife 消失
    static constexpr U64 kSkillLife = 1800, kSkillMerge = kSkillLife;
    // 合并时屏幕上正显示的数值（上一次滚动可能还没滚完）
    static U64 Shown(const PopupEntry& e, U64 now) { return e.gapMs ? RollingAmount(e.fromAmount, e.amount, float(now - e.lastMs) / float(kRollMs)) : e.amount; }
    static void Merge(PopupEntry& e, U64 amount, U64 now) {
        e.fromAmount = Shown(e, now); e.gapMs = std::uint32_t(std::clamp<U64>(now - e.lastMs, 1, 60000));
        e.amount = SaturatingAdd(e.amount, amount); ++e.hits; e.lastMs = now;
    }
    void Damage(U64 target, U64 amount, bool kill, bool summon, U64 now, U64 windowMs) {
        if (windowMs) for (auto& e : list_) {
            if (e.ailment >= 0 || e.skill || e.target != target || e.kill || e.summon != summon || now < e.lastMs || now - e.lastMs > windowMs) continue;
            Merge(e, amount, now); e.kill = kill; return;
        }
        PopupEntry e; e.id = ++next_; e.target = target; e.amount = amount; e.hits = 1; e.lastMs = now; e.kill = kill; e.summon = summon;
        Push(e);
    }
    void Status(U64 target, int ailment, float build, bool proc, U64 now) {
        if (ailment < 0 || ailment >= kAilments) return;
        if (!proc) for (auto& e : list_) {
            if (e.ailment != ailment || e.proc || e.dot || e.target != target || now < e.lastMs || now - e.lastMs > kStatusMerge) continue;
            e.build = build; e.lastMs = now; return;
        }
        // 异常伤害有时比触发先到（同一下里先结算）：刚冒出来的那一跳并进爆发
        if (proc) for (auto& e : list_) {
            if (!e.dot || e.ailment != ailment || e.target != target || e.hits != 1 || now < e.lastMs || now - e.lastMs > kProcDamageWindow) continue;
            e.dot = false; e.proc = true; e.build = 1.0f; e.lastMs = now; return;
        }
        PopupEntry e; e.id = ++next_; e.target = target; e.ailment = ailment; e.build = proc ? 1.0f : build; e.proc = proc; e.lastMs = now;
        Push(e);
    }
    // 技艺伤害：同一个敌人同一种技艺、离上一段不到 kSkillMerge 的并进去（数值滚动、字号轻鼓，不重新淡入）
    void SkillDamage(U64 target, int skill, U64 amount, bool kill, bool summon, U64 now) {
        if (skill <= SkillNone || skill >= kSkills || !amount) return;
        for (auto& e : list_) {
            if (e.skill != skill || e.target != target || now < e.lastMs || now - e.lastMs > kSkillMerge) continue;
            Merge(e, amount, now); e.kill = e.kill || kill; return;
        }
        PopupEntry e; e.id = ++next_; e.target = target; e.skill = skill; e.amount = amount; e.hits = 1; e.lastMs = now; e.kill = kill; e.summon = summon;
        Push(e);
    }
    // 一跳异常伤害：挂到 kProcAttachWindow 内同目标同异常的爆发上；否则并进还没消失的同目标同种异常伤害数字；都没有就新起一条
    void AilmentDamage(U64 target, int ailment, U64 amount, U64 now) {
        if (ailment < 0 || ailment >= kAilments || !amount) return;
        for (auto it = list_.rbegin(); it != list_.rend(); ++it)
            if (it->proc && it->ailment == ailment && it->target == target && now >= it->lastMs && now - it->lastMs <= kProcAttachWindow) { it->amount = SaturatingAdd(it->amount, amount); return; }
        for (auto& e : list_) {
            if (!e.dot || e.ailment != ailment || e.target != target || now < e.lastMs || now - e.lastMs > kDotMerge) continue;
            Merge(e, amount, now); return;
        }
        PopupEntry e; e.id = ++next_; e.target = target; e.ailment = ailment; e.amount = amount; e.hits = 1; e.dot = true; e.lastMs = now;
        Push(e);
    }
    // 触发后紧跟着结算的那一下异常伤害（出血、冻伤等），挂到刚触发的那条上
    bool ProcDamage(U64 target, int ailment, U64 amount, U64 now) {
        for (auto it = list_.rbegin(); it != list_.rend(); ++it)
            if (it->proc && it->ailment == ailment && it->target == target && now >= it->lastMs && now - it->lastMs <= kProcDamageWindow) { it->amount = SaturatingAdd(it->amount, amount); return true; }
        return false;
    }
    void Expire(U64 now, U64 damageRetentionMs = kDamageLife) {
        list_.erase(std::remove_if(list_.begin(), list_.end(), [&](const PopupEntry& e) { return now >= e.lastMs && now - e.lastMs > (e.ailment < 0 && !e.skill ? std::max(kDamageLife, damageRetentionMs) : Life(e)); }), list_.end());
    }
    void Clear() { list_.clear(); }
    const std::vector<PopupEntry>& Entries() const { return list_; }
    static U64 Life(const PopupEntry& e) { return e.skill ? kSkillLife : e.ailment < 0 ? kDamageLife : e.proc ? kProcLife : e.dot ? kDotLife : kStatusLife; }
private:
    void Push(PopupEntry e) { if (!e.bornMs) e.bornMs = e.lastMs; if (list_.size() >= kMax) list_.erase(list_.begin()); list_.push_back(e); }
    std::vector<PopupEntry> list_;
    U64 next_ = 0;
};

// ---------------------------------------------------------------- 显示用的小工具
// 12345 → "12,345"；超过一百万显示 "1.23M"。
inline void FormatNumber(U64 v, char* out, std::size_t size) noexcept {
    if (!out || !size) return;
    if (v >= 100000000ULL) { std::snprintf(out, size, "%.1fM", static_cast<double>(v) / 1e6); return; }
    if (v >= 10000000ULL) { std::snprintf(out, size, "%.2fM", static_cast<double>(v) / 1e6); return; }
    char digits[32]; const int n = std::snprintf(digits, sizeof digits, "%llu", static_cast<unsigned long long>(v));
    std::size_t o = 0;
    for (int i = 0; i < n && o + 1 < size; ++i) {
        if (i && (n - i) % 3 == 0 && o + 1 < size) out[o++] = ',';
        if (o + 1 < size) out[o++] = digits[i];
    }
    out[o] = 0;
}
inline void FormatDuration(U64 ms, char* out, std::size_t size) noexcept {
    const U64 s = ms / 1000;
    if (s >= 3600) std::snprintf(out, size, "%llu:%02llu:%02llu", s / 3600, (s / 60) % 60, s % 60);
    else std::snprintf(out, size, "%llu:%02llu", s / 60, s % 60);
}
inline U64 PerSecond(U64 amount, U64 ms) noexcept { return ms < 1000 ? amount : amount * 1000 / ms; }
}
