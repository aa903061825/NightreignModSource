// 全队暂停 谁按都行，全队一起停、一起继续，单人也能用。
// 冻结本身由 GameplayFixes 做（SetWorldPause 租约：工作线程每拍续一次，停续 3 秒游戏自己恢复）；
// 这里只管「现在该不该停、是谁按的」，并和队友对齐。纯逻辑，单元测试直接用。

// 对齐：每次改动 epoch 加一，作者记改的人。收到的状态 epoch 更大（相同时作者 Steam ID 更大）才采纳，
// 所以两个人同时按，各台电脑最后都落在同一个结果上。状态一直在发：刚改完立即发、之后 3 秒内每 500ms 一次，
// 暂停期间每 500ms 一次（中途进来、丢了一包的人也会停下），平时每 2 秒一次（大家的 epoch 保持一致）。
// 不认识这种包的旧版伤害统计只会把它当坏包扔掉。

// 暂停缩圈 走同一套对齐，只是包头换成 DMR1：游戏照常跑，只停夜晚推进（缩圈）。
// 缩圈速度（第三行）也走这套，包头 DMX1（DMV1 是天赋树，收包时先判它）：保留的两字节放档位（DmShrinkSpeed.h，0 = 原速），「暂停」= 不是原速。
// 房主定规则。暂停和调速都由各机的 Keeper 执行，不再切换无缝的 F4。
#pragma once
#include <cstddef>
#include <cstdint>
#include "DmShrinkSpeed.h"

namespace dm::pause {
using U64 = std::uint64_t;
// Measured by the worker even if a paused game does not dispatch any Core updates.
struct InvasionClock {
    U64 last{}, elapsed{};
    bool held{};
    U64 Sample(U64 now, bool world, bool shrink) noexcept {
        if (held && now > last) elapsed += now - last;
        last = now; held = world || shrink;
        return (elapsed << 1) | U64(held);
    }
};
inline constexpr std::uint32_t Magic = 0x31514D44;   // "DMQ1"
// 0 全队暂停（DMQ1），1 暂停缩圈（DMR1），2 缩圈速度（DMX1）。长度、格式、对齐规则都一样，只看包头分
enum Kind : int { World = 0, Shrink = 1, Speed = 2, Kinds = 3 };
inline constexpr std::uint32_t MagicOf[Kinds] = {Magic, 0x31524D44, 0x31584D44};   // "DMQ1"、"DMR1"、"DMX1"
inline constexpr int Clamp(int kind) { return kind == Shrink || kind == Speed ? kind : World; }
inline constexpr std::size_t Bytes = 64;             // 和其它几种包的长度都不撞（48、56+、104+、288..9104）
inline constexpr U64 BurstMs = 3000, BurstEveryMs = 500, HeldEveryMs = 500, IdleEveryMs = 2000;
inline constexpr U64 AwayMs = 2000;   // 缩圈速度：离开出征多久才算重新进来
inline constexpr U64 AuthorGoneMs = 3000;            // 暂停的人离队这么久，剩下的人自动继续
// Ruled：房主（单人时就是自己）关了「允许调整缩圈」，房主那台替大家恢复
enum Reason : std::uint8_t { Pressed = 0, AuthorLeft = 1, Left = 2, Ruled = 3 };
inline const char* ReasonName(std::uint8_t r) { return r == Pressed ? "pressed" : r == AuthorLeft ? "author_left" : r == Left ? "left" : r == Ruled ? "ruled" : "?"; }

struct Packet {
    bool paused = false;
    std::uint8_t reason = Pressed;
    int value = 0;                     // 只有缩圈速度用：档位，0 = 原速
    std::uint32_t heldMs = 0;          // 发送时这次暂停已经停了多久（没停为 0）
    U64 sender = 0, nonce = 0, epoch = 0, author = 0, expedition = 0;
};
namespace detail {
inline void Put(std::uint8_t* p, U64 v, unsigned n) { for (unsigned i = 0; i < n; ++i) p[i] = static_cast<std::uint8_t>(v >> (i * 8)); }
inline U64 Get(const std::uint8_t* p, unsigned n) { U64 v = 0; for (unsigned i = 0; i < n; ++i) v |= U64(p[i]) << (i * 8); return v; }
}
// 0 magic | 4 版本 1 | 6 长度 64 | 8 暂停 0/1 | 9 原因 | 10 档位（缩圈速度，int16；别的为 0） | 12 已停毫秒 | 16 发送方 | 24 发送方 nonce | 32 epoch | 40 作者 | 48..55 缩圈远征号，56..63 保留 0
inline void Encode(const Packet& p, std::uint8_t (&out)[Bytes], int kind = World) {
    using namespace detail;
    for (auto& b : out) b = 0;
    Put(out, MagicOf[Clamp(kind)], 4); Put(out + 4, 1, 2); Put(out + 6, Bytes, 2);
    out[8] = p.paused ? 1 : 0; out[9] = p.reason;
    if (kind == Speed) Put(out + 10, U64(std::uint16_t(std::int16_t(p.value))), 2);
    Put(out + 12, p.heldMs, 4); Put(out + 16, p.sender, 8); Put(out + 24, p.nonce, 8); Put(out + 32, p.epoch, 8); Put(out + 40, p.author, 8);
    if (kind == Shrink || kind == Speed) Put(out + 48,p.expedition,8);
}
// 64 字节的包是哪种暂停；都不是返回 -1
inline int KindOf(const void* data, std::size_t size) {
    if (!data || size != Bytes) return -1;
    const U64 m = detail::Get(static_cast<const std::uint8_t*>(data), 4);
    return m == MagicOf[World] ? World : m == MagicOf[Shrink] ? Shrink : m == MagicOf[Speed] ? Speed : -1;
}
inline bool Decode(const void* data, std::size_t size, Packet& p, int kind = World) {
    using namespace detail;
    if (!data || size != Bytes) return false;
    const auto* b = static_cast<const std::uint8_t*>(data);
    if (Get(b, 4) != MagicOf[Clamp(kind)] || Get(b + 4, 2) != 1 || Get(b + 6, 2) != Bytes || b[8] > 1) return false;
    p.value = std::int16_t(std::uint16_t(Get(b + 10, 2)));
    if (kind == Speed ? !speed::Valid(p.value) || (p.value != 0) != (b[8] == 1) : p.value != 0) return false;
    for (std::size_t i = (kind == Shrink || kind == Speed) ? 56 : 48; i < Bytes; ++i) if (b[i]) return false;
    p.expedition = kind == Shrink || kind == Speed ? Get(b + 48,8) : 0;
    p.paused = b[8] == 1; p.reason = b[9];
    p.heldMs = static_cast<std::uint32_t>(Get(b + 12, 4)); p.sender = Get(b + 16, 8); p.nonce = Get(b + 24, 8);
    p.epoch = Get(b + 32, 8); p.author = Get(b + 40, 8);
    return p.sender && p.nonce && p.epoch && p.author && p.reason <= Ruled;
}

// 单人、房主用自己的；队员用房主的（房主那台每 2 秒发一次、改了立即连发 3 秒），队员那行只显示、改不了。
// 房主的规则没收到（刚进房）或 6 秒没再收到时，队员先用自己的。
// 真正管住的是房主：关着时有人停了缩圈或调了速度，房主那台替大家恢复（Ruled）。
inline constexpr std::uint32_t RuleMagic = 0x31414D44;   // "DMA1"，长度同暂停包（64）
inline constexpr U64 RuleEveryMs = 2000, RuleBurstMs = 3000, RuleBurstEveryMs = 500, RuleStaleMs = 6000;
struct RulePacket { bool allow = false; U64 sender = 0, nonce = 0; };
inline bool IsRule(const void* data, std::size_t size) {
    return data && size == Bytes && detail::Get(static_cast<const std::uint8_t*>(data), 4) == RuleMagic;
}
// 0 magic | 4 版本 1 | 6 长度 64 | 8 允许 0/1 | 9..15 保留 0 | 16 发送方 | 24 发送方 nonce | 32..63 保留 0
inline void EncodeRule(const RulePacket& p, std::uint8_t (&out)[Bytes]) {
    using namespace detail;
    for (auto& b : out) b = 0;
    Put(out, RuleMagic, 4); Put(out + 4, 1, 2); Put(out + 6, Bytes, 2);
    out[8] = p.allow ? 1 : 0;
    Put(out + 16, p.sender, 8); Put(out + 24, p.nonce, 8);
}
inline bool DecodeRule(const void* data, std::size_t size, RulePacket& p) {
    using namespace detail;
    if (!IsRule(data, size)) return false;
    const auto* b = static_cast<const std::uint8_t*>(data);
    if (Get(b + 4, 2) != 1 || Get(b + 6, 2) != Bytes || b[8] > 1) return false;
    for (std::size_t i = 9; i < 16; ++i) if (b[i]) return false;
    for (std::size_t i = 32; i < Bytes; ++i) if (b[i]) return false;
    p.allow = b[8] == 1; p.sender = Get(b + 16, 8); p.nonce = Get(b + 24, 8);
    return p.sender && p.nonce;
}
// 现在的规则。role：1 本机是房主或单人，0 别人是房主，-1 说不准；own：本机的设置；host：房主发来的（-1 没收到或已过时）。
// ruled = 用的是房主的（队员那行只显示）；locked = 联机出征途中已锁定（不再变化、F7 隐藏这一行），回圆桌解锁
struct Rule { bool allow = false, ruled = false, locked = false; int role = -1;
    bool known = true;
    bool CanChange() const { return known && role >= 0 && allow; } };
inline Rule RoomRule(int role, bool own, int host) {
    Rule r; r.role = role;
    if (role == 0 && host >= 0) { r.allow = host == 1; r.ruled = true; }
    else r.allow = own;
    return r;
}
// 联机进出征后立即锁定，队友掉线、过图加载、房主迁移都不解锁，直到回圆桌。队员重连进场还没收到房主首包时先隐藏，等首包定下
class RuleTracker {
    bool locked_ = false, settled_ = false, allow_ = false, ruled_ = false;
public:
    Rule Update(int role, bool own, int host, bool coop, bool atRoundtable, bool inMission) {
        if (atRoundtable) { locked_ = settled_ = allow_ = ruled_ = false; return RoomRule(role, own, host); }
        if (!locked_ && inMission && coop) locked_ = true;
        if (!locked_) return RoomRule(role, own, host);
        if (!settled_) {
            if (role == 1) { allow_ = own; ruled_ = false; settled_ = true; }
            else if (role == 0 && host >= 0) { allow_ = host == 1; ruled_ = true; settled_ = true; }
        }
        if (settled_) { Rule r; r.allow = allow_; r.ruled = ruled_; r.locked = true; r.role = role; return r; }
        Rule r = RoomRule(role, own, host); r.locked = true; r.known = false;
        return r;
    }
};

// 别的 DLL 要的全队暂停 want 1 = 没人停时停下，0 = 只放开本机按的那次（别人按的不动）。
// 返回这一拍要不要切换。canPause：GF 有暂停、本机不在圆桌
inline bool ExternalToggle(int want, bool paused, bool mine, bool canPause) {
    if (want == 1) return !paused && canPause;
    if (want == 0) return paused && mine;
    return false;
}
// 给别的 DLL 看的状态：-1 这里停不了（没有 GF 暂停、在圆桌），0 在跑，1 本机按的，2 别人按的
inline int PublicState(bool canPause, bool paused, bool mine) { return !canPause ? -1 : !paused ? 0 : mine ? 1 : 2; }

struct State {
    bool paused = false;
    int value = 0;                     // 缩圈速度的档位（paused = 不是 0）
    std::uint8_t reason = Pressed;
    U64 epoch = 0, author = 0;
    U64 since = 0;                     // 本机毫秒：这次暂停从什么时候算起（队友发来的按它已停多久往前推）
};
// b 比 a 新
inline bool Newer(U64 epochA, U64 authorA, U64 epochB, U64 authorB) { return epochB > epochA || (epochB == epochA && authorB > authorA); }

class Sync {
    State s_;
    U64 expedition_ = 0;
    bool unscopedRemote_ = false;
    U64 burstUntil_ = 0, nextSend_ = 0;
    bool in_ = false, away_ = false; U64 outAt_ = 0;   // 只有缩圈速度用（Field）；两种暂停一直是初值
    void Changed(U64 now) { burstUntil_ = now + BurstMs; nextSend_ = 0; }
public:
    const State& Current() const { return s_; }
    // Called BEFORE receiving or broadcasting. A load gap is not a new run.
    // Clearing both author and epoch on a real exit allows identical heartbeats
    // from the remaining team to restore the state on rejoin.
    void RingField(bool field, bool left, U64 expedition = 0) {
        // The worker retains the last non-zero id during an identity gap.
        // A different known expedition must never inherit the old epoch.
        // Do not stamp an unverified remote heartbeat with our first real id.
        // Genuine same-trip heartbeats will be sent again with the id attached.
        if (expedition && (unscopedRemote_ || (expedition_ && expedition != expedition_))) left = true;
        if (left) unscopedRemote_ = false;
        if (left || expedition) expedition_ = expedition;
        if (left) {
            s_ = {}; s_.reason = Left; burstUntil_ = nextSend_ = 0;
        }
        if (field && away_) nextSend_ = 0;
        away_ = !field;
    }
    bool Away() const { return away_; }
    // 本机改：暂停／继续。和现在一样就不动，返回 false
    bool Set(bool paused, U64 self, U64 now, std::uint8_t reason = Pressed, int value = 0) {
        if (paused == s_.paused && value == s_.value) return false;
        // A departure or a rule enforcing normal speed only supersedes
        // the remote state it cleared. Only an explicit press is a new local choice.
        if (reason == Pressed) unscopedRemote_ = false;
        s_.paused = paused; s_.value = value; s_.reason = reason; ++s_.epoch; s_.author = self ? self : 1; s_.since = now;
        Changed(now);
        return true;
    }
    // 收到队友的状态：比现在新才采纳。返回暂停／继续变了没有（只是 epoch 变了也采纳，返回 false）
    bool Receive(const Packet& p, U64 now) {
        if (away_ || p.expedition != expedition_ || !Newer(s_.epoch, s_.author, p.epoch, p.author)) return false;
        const bool changed = p.paused != s_.paused || p.value != s_.value;
        unscopedRemote_ = !p.expedition;
        s_.epoch = p.epoch; s_.author = p.author;
        if (changed) {
            s_.paused = p.paused; s_.value = p.value; s_.reason = p.reason;
            s_.since = p.paused && p.heldMs < now ? now - p.heldMs : now;
            Changed(now);
        }
        return changed;
    }
    // 离开出征（回圆桌、断线）：本机不再停，不告诉别人（还在出征里的队友照旧）
    // 缩圈速度会挂一整局，掉线重连、中途加入的人不能拿自己的旧状态盖掉全队。每拍告诉一次在不在出征里：
    // 进来时是原速就忘掉以前的 epoch —— 0 不会发出去，队友发来的都比它新，谁按了也从 1 算起；不在出征里不发
    void Field(bool in, U64 now) {
        if (!in) { if (in_) outAt_ = now; in_ = false; away_ = true; return; }
        if (!in_ && !s_.paused && (s_.reason == Left || !outAt_ || now - outAt_ >= AwayMs)) s_.epoch = s_.author = 0;
        in_ = true; away_ = false;
    }
    // 缩圈速度的作者离队够久了：还有别人在就全队改回原速；只剩本机（多半是本机掉线）只改自己，回来再听队友的
    // Only a confirmed expedition host or remaining peers may supersede the
    // departed author's epoch. An isolated guest clears its local copy only.
    void RingAuthorGone(U64 self,U64 now,bool alone,bool liveOwner) {
        Gone(self,now,alone && !liveOwner);
    }
    void Gone(U64 self, U64 now, bool alone) {
        if (!alone) Set(false, self, now, AuthorLeft);
        else if (Leave(now, AuthorLeft)) s_.epoch = s_.author = 0;
    }
    bool Leave(U64 now, std::uint8_t reason = Left) {
        if (!s_.paused) return false;
        s_.paused = false; s_.value = 0; s_.reason = reason; s_.since = now;
        return true;
    }
    // 这一拍要不要把当前状态发出去
    bool Due(U64 now) {
        if (away_ || now < nextSend_) return false;
        nextSend_ = now + (now < burstUntil_ ? BurstEveryMs : s_.paused ? HeldEveryMs : IdleEveryMs);
        return s_.epoch != 0;   // 从没改过就不用发
    }
    Packet Make(U64 self, U64 nonce, U64 now) const {
        Packet p; p.expedition = expedition_; p.paused = s_.paused; p.value = s_.value; p.reason = s_.reason; p.sender = self; p.nonce = nonce; p.epoch = s_.epoch; p.author = s_.author;
        const U64 held = s_.paused && now >= s_.since ? now - s_.since : 0;
        p.heldMs = held > 0xFFFFFFFFull ? 0xFFFFFFFFu : static_cast<std::uint32_t>(held);
        return p;
    }
};
}
