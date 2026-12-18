// 全队暂停（F7「对局」页）：谁按都行，全队一起停、一起继续，单人也能用。
// 冻结本身由 GameplayFixes 做（SetWorldPause 租约：工作线程每拍续一次，停续 3 秒游戏自己恢复）；
// 这里只管「现在该不该停、是谁按的」，并和队友对齐。纯逻辑，单元测试直接用。
//
// 对齐：每次改动 epoch 加一，作者记改的人。收到的状态 epoch 更大（相同时作者 Steam ID 更大）才采纳，
// 所以两个人同时按，各台电脑最后都落在同一个结果上。状态一直在发：刚改完立即发、之后 3 秒内每 500ms 一次，
// 暂停期间每 500ms 一次（中途进来、丢了一包的人也会停下），平时每 2 秒一次（大家的 epoch 保持一致）。
// 不认识这种包的旧版伤害统计只会把它当坏包扔掉。
//
// 暂停缩圈（F7「对局」页第二行）走同一套对齐，只是包头换成 DMR1：游戏照常跑，只停夜晚推进（缩圈）。
// 停缩圈本身是无缝联机自带的「房主 F4」，由房主那台的伤害统计替它按一下（DmNrscKey.h），别人只发状态、显示横幅。
#pragma once
#include <cstddef>
#include <cstdint>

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
// 两种暂停：0 全队暂停（DMQ1），1 暂停缩圈（DMR1）。长度、格式、对齐规则都一样，只看包头分
enum Kind : int { World = 0, Shrink = 1, Kinds = 2 };
inline constexpr std::uint32_t MagicOf[Kinds] = {Magic, 0x31524D44};   // "DMQ1"、"DMR1"
inline constexpr std::size_t Bytes = 64;             // 和其它几种包的长度都不撞（48、56+、104+、288..9104）
inline constexpr U64 BurstMs = 3000, BurstEveryMs = 500, HeldEveryMs = 500, IdleEveryMs = 2000;
inline constexpr U64 AuthorGoneMs = 3000;            // 暂停的人离队这么久，剩下的人自动继续
enum Reason : std::uint8_t { Pressed = 0, AuthorLeft = 1, Left = 2 };
inline const char* ReasonName(std::uint8_t r) { return r == Pressed ? "pressed" : r == AuthorLeft ? "author_left" : r == Left ? "left" : "?"; }

struct Packet {
    bool paused = false;
    std::uint8_t reason = Pressed;
    std::uint32_t heldMs = 0;          // 发送时这次暂停已经停了多久（没停为 0）
    U64 sender = 0, nonce = 0, epoch = 0, author = 0;
};
namespace detail {
inline void Put(std::uint8_t* p, U64 v, unsigned n) { for (unsigned i = 0; i < n; ++i) p[i] = static_cast<std::uint8_t>(v >> (i * 8)); }
inline U64 Get(const std::uint8_t* p, unsigned n) { U64 v = 0; for (unsigned i = 0; i < n; ++i) v |= U64(p[i]) << (i * 8); return v; }
}
// 0 magic | 4 版本 1 | 6 长度 64 | 8 暂停 0/1 | 9 原因 | 10 保留 0 | 12 已停毫秒 | 16 发送方 | 24 发送方 nonce | 32 epoch | 40 作者 | 48..63 保留 0
inline void Encode(const Packet& p, std::uint8_t (&out)[Bytes], int kind = World) {
    using namespace detail;
    for (auto& b : out) b = 0;
    Put(out, MagicOf[kind == Shrink ? Shrink : World], 4); Put(out + 4, 1, 2); Put(out + 6, Bytes, 2);
    out[8] = p.paused ? 1 : 0; out[9] = p.reason;
    Put(out + 12, p.heldMs, 4); Put(out + 16, p.sender, 8); Put(out + 24, p.nonce, 8); Put(out + 32, p.epoch, 8); Put(out + 40, p.author, 8);
}
// 64 字节的包是哪种暂停；都不是返回 -1
inline int KindOf(const void* data, std::size_t size) {
    if (!data || size != Bytes) return -1;
    const U64 m = detail::Get(static_cast<const std::uint8_t*>(data), 4);
    return m == MagicOf[World] ? World : m == MagicOf[Shrink] ? Shrink : -1;
}
inline bool Decode(const void* data, std::size_t size, Packet& p, int kind = World) {
    using namespace detail;
    if (!data || size != Bytes) return false;
    const auto* b = static_cast<const std::uint8_t*>(data);
    if (Get(b, 4) != MagicOf[kind == Shrink ? Shrink : World] || Get(b + 4, 2) != 1 || Get(b + 6, 2) != Bytes || b[8] > 1 || Get(b + 10, 2) != 0) return false;
    for (std::size_t i = 48; i < Bytes; ++i) if (b[i]) return false;
    p.paused = b[8] == 1; p.reason = b[9];
    p.heldMs = static_cast<std::uint32_t>(Get(b + 12, 4)); p.sender = Get(b + 16, 8); p.nonce = Get(b + 24, 8);
    p.epoch = Get(b + 32, 8); p.author = Get(b + 40, 8);
    return p.sender && p.nonce && p.epoch && p.author && p.reason <= Left;
}

// 别的 DLL 要的全队暂停（深渊「本局诅咒」打开时）：want 1 = 没人停时停下，0 = 只放开本机按的那次（别人按的不动）。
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
    std::uint8_t reason = Pressed;
    U64 epoch = 0, author = 0;
    U64 since = 0;                     // 本机毫秒：这次暂停从什么时候算起（队友发来的按它已停多久往前推）
};
// b 比 a 新
inline bool Newer(U64 epochA, U64 authorA, U64 epochB, U64 authorB) { return epochB > epochA || (epochB == epochA && authorB > authorA); }

class Sync {
    State s_;
    U64 burstUntil_ = 0, nextSend_ = 0;
    void Changed(U64 now) { burstUntil_ = now + BurstMs; nextSend_ = 0; }
public:
    const State& Current() const { return s_; }
    // 本机改：暂停／继续。和现在一样就不动，返回 false
    bool Set(bool paused, U64 self, U64 now, std::uint8_t reason = Pressed) {
        if (paused == s_.paused) return false;
        s_.paused = paused; s_.reason = reason; ++s_.epoch; s_.author = self ? self : 1; s_.since = now;
        Changed(now);
        return true;
    }
    // 收到队友的状态：比现在新才采纳。返回暂停／继续变了没有（只是 epoch 变了也采纳，返回 false）
    bool Receive(const Packet& p, U64 now) {
        if (!Newer(s_.epoch, s_.author, p.epoch, p.author)) return false;
        const bool changed = p.paused != s_.paused;
        s_.epoch = p.epoch; s_.author = p.author;
        if (changed) {
            s_.paused = p.paused; s_.reason = p.reason;
            s_.since = p.paused && p.heldMs < now ? now - p.heldMs : now;
            Changed(now);
        }
        return changed;
    }
    // 离开出征（回圆桌、断线）：本机不再停，不告诉别人（还在出征里的队友照旧）
    bool Leave(U64 now) {
        if (!s_.paused) return false;
        s_.paused = false; s_.reason = Left; s_.since = now;
        return true;
    }
    // 这一拍要不要把当前状态发出去
    bool Due(U64 now) {
        if (now < nextSend_) return false;
        nextSend_ = now + (now < burstUntil_ ? BurstEveryMs : s_.paused ? HeldEveryMs : IdleEveryMs);
        return s_.epoch != 0;   // 从没改过就不用发
    }
    Packet Make(U64 self, U64 nonce, U64 now) const {
        Packet p; p.paused = s_.paused; p.reason = s_.reason; p.sender = self; p.nonce = nonce; p.epoch = s_.epoch; p.author = s_.author;
        const U64 held = s_.paused && now >= s_.since ? now - s_.since : 0;
        p.heldMs = held > 0xFFFFFFFFull ? 0xFFFFFFFFu : static_cast<std::uint32_t>(held);
        return p;
    }
};
}
