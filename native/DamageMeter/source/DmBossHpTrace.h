#pragma once
// Boss 血条血量记录（半血条排查）。
// 敌人的当前血量由房主同步，最大血量却是每台电脑自己算的（基础血量 × 身上各效果的 maxHpRate），
// 所以某台电脑倍率算多了，它的血条一见面就只有一截。这里给每条 Boss 血条记本机算出来的数，
// 拿两台电脑的诊断一对就知道是谁的哪个效果不一样。只读，不改任何东西。
// 什么时候写一行 BOSS_HP：血条第一次亮（new）、亮后约 5 秒再记一次（settle，这时房主的血量已同步过来）、
// 最大血量／带倍率的效果变了（max／eff，同一条血条两行至少隔 2 秒，变化攒到时间到再记）。
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace dm::bosshp {
struct Effect { std::int32_t id = 0; float rate = 1.0f; };
constexpr std::size_t kEffects = 12;   // 一行最多列 12 个，多的只算进 product 和 total
struct Sample {
    std::uint64_t now = 0, handle = 0;          // handle = 血条记的敌人句柄
    std::uint32_t lane = 0;                     // 血条名字 ID（同 FIGHT 的 lane）
    std::uint32_t hp = 0, maximum = 0;          // 本机读到的当前、最大血量（ChrDataModule +0x140/+0x144）
    std::int32_t bar = 0;                       // 血条界面记的最大值（FeMan 血条 +0x24）
    std::array<Effect,kEffects> effects{};
    std::size_t count = 0, total = 0;           // 列出的、带倍率（maxHpRate ≠ 1）的效果总数
    float product = 1.0f;                       // 所有带倍率效果的 maxHpRate 连乘
    bool effectsValid = false;                  // 效果链表完整走完
};
inline std::uint64_t Signature(const Sample& s) noexcept {
    std::uint64_t h = 0xcbf29ce484222325ull;
    auto mix = [&h](std::uint64_t v) { h = (h ^ v) * 0x100000001b3ull; };
    mix(s.effectsValid ? 1 : 0); mix(s.total);
    for (std::size_t i = 0; i < s.count && i < kEffects; ++i) {
        std::uint32_t bits = 0; std::memcpy(&bits,&s.effects[i].rate,sizeof bits);
        mix(static_cast<std::uint32_t>(s.effects[i].id)); mix(bits);
    }
    return h;
}
// 一行文字（不含时间戳）；返回写入的字节数
inline int Format(char* out,std::size_t size,unsigned slot,const char* reason,const Sample& s) noexcept {
    if (!out || !size) return 0;
    const double ratio = s.maximum ? double(s.hp) / double(s.maximum) : 0.0;
    // 游戏只存算好的最大血量（0x428780 从数值表写 +0x144），没有基础血量字段；最大血量 ÷ 倍率连乘 = 不算这些效果时的血量
    const double implied = s.effectsValid && std::isfinite(s.product) && s.product > 1e-3f ? double(s.maximum) / double(s.product) : 0.0;
    int n = std::snprintf(out,size,"BOSS_HP slot=%u reason=%s lane=%u handle=%llx hp=%u max=%u bar=%d ratio=%.3f prod=%.4f base~=%.0f n=%zu eff=",
        slot,reason,s.lane,static_cast<unsigned long long>(s.handle),s.hp,s.maximum,s.bar,ratio,double(s.product),implied,s.total);
    if (n < 0 || static_cast<std::size_t>(n) >= size) return n < 0 ? 0 : static_cast<int>(size - 1);
    if (!s.effectsValid) n += std::snprintf(out + n,size - static_cast<std::size_t>(n),"?");
    else if (!s.count) n += std::snprintf(out + n,size - static_cast<std::size_t>(n),"-");
    for (std::size_t i = 0; s.effectsValid && i < s.count && i < kEffects && static_cast<std::size_t>(n) < size; ++i)
        n += std::snprintf(out + n,size - static_cast<std::size_t>(n),"%s%d:%.4f",i ? "," : "",s.effects[i].id,double(s.effects[i].rate));
    if (s.effectsValid && s.total > s.count && static_cast<std::size_t>(n) < size)
        n += std::snprintf(out + n,size - static_cast<std::size_t>(n),",+%zu",s.total - s.count);
    return static_cast<std::size_t>(n) < size ? n : static_cast<int>(size - 1);
}
class Tracker {
public:
    static constexpr unsigned kSlots = 3;
    static constexpr unsigned kLinesPerProcess = 600;   // 一局十几条血条，几十行；防异常刷屏
    static constexpr std::uint64_t kGapMs = 2000, kSettleMs = 5000;
    template<class Sink> void Observe(unsigned slot,const Sample& s,Sink&& sink) noexcept {
        if (slot >= kSlots || !s.handle || !s.maximum) return;
        auto& t = slots_[slot];
        const std::uint64_t signature = Signature(s);
        const char* reason = nullptr;
        if (t.handle != s.handle) {
            t = {}; t.handle = s.handle; t.firstAt = s.now; reason = "new";
        } else {
            if (s.maximum != t.maximum) t.pending = "max";
            else if (signature != t.signature && !t.pending) t.pending = "eff";
            if (t.pending && s.now - t.lastAt >= kGapMs) reason = t.pending;
            else if (!t.settled && s.now - t.firstAt >= kSettleMs && s.now - t.lastAt >= kGapMs) reason = "settle";
        }
        if (!reason) return;
        if (reason[0] == 's' || s.now - t.firstAt >= kSettleMs) t.settled = true;
        t.maximum = s.maximum; t.signature = signature; t.lastAt = s.now; t.pending = nullptr;
        if (lines_ >= kLinesPerProcess) return;
        if (++lines_ == kLinesPerProcess) { sink("BOSS_HP_LIMIT lines=600 (rest of this process not logged)"); return; }
        char line[480];
        if (Format(line,sizeof line,slot,reason,s) > 0) sink(static_cast<const char*>(line));
    }
    unsigned Lines() const noexcept { return lines_; }
    // 这条血条已经记过（读效果链表半路失败时，记过的就等下一拍重读，没记过的照样先记一行 eff=?）
    bool Knows(unsigned slot,std::uint64_t handle) const noexcept { return slot < kSlots && handle && slots_[slot].handle == handle; }
private:
    struct Slot { std::uint64_t handle = 0, signature = 0, firstAt = 0, lastAt = 0; std::uint32_t maximum = 0; const char* pending = nullptr; bool settled = false; };
    std::array<Slot,kSlots> slots_{};
    unsigned lines_ = 0;
};
}
