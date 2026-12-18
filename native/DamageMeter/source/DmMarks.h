#pragma once
// 铁之眼破标的伤害归挂标者。
// 挂标请求 0x488840（标记模块, 部位, 攻击者句柄*, 秒数）只有两处调用（exe 1.3.3.0 静态核对）：
//   - 0x43D260：本机命中带标记的攻击（AtkParam 600000110）时，攻击者 = 本机打出这一下的人；
//   - 0x520510：敌人主人收到队友的挂标请求（消息 0x7D 第 0 种），攻击者 = 那个队友。
// 别的电脑上的标记由主人广播（0x7D 第 1 种）直接调 0x4886A0 建出来，不经过 0x488840——
// 所以本机没记成「本机挂的」就不是本机的。标记已经在的时候再挂只延长时间（0x4886A0 取较长的剩余时间），
// 算最早挂上的那个人；本机没记录的在挂标记（别人挂的、本机看不到请求）按别人的算。
#include <algorithm>
#include <array>
#include <cstdint>

namespace dm::marks {
using U64 = std::uint64_t;
enum class Placer : std::uint8_t { None, Local, Foreign };
// 标记时长：节点 +0xC 浮点秒，每帧减 dt（0x488AD0）；请求里的秒数读不到时按游戏默认 30 秒（0x43D260 里的 0x1E）
constexpr U64 kSlackMs = 1500;
constexpr std::int32_t kDefaultSeconds = 30, kMaxSeconds = 600;
inline U64 HoldMs(std::int32_t seconds) noexcept {
    if (seconds <= 0 || seconds > kMaxSeconds) seconds = kDefaultSeconds;
    return static_cast<U64>(seconds) * 1000 + kSlackMs;
}
struct Mark {
    U64 actor = 0, handle = 0, until = 0;
    std::uint8_t part = 0;
    Placer placer = Placer::None;
    bool summon = false;
};
template<std::size_t N> class Table {
    std::array<Mark,N> list_{};
    static bool Same(const Mark& m,U64 actor,U64 handle,std::uint8_t part) noexcept { return m.actor && m.actor == actor && m.handle == handle && m.part == part; }
public:
    // live：请求这一刻敌人身上这个部位已经有没破的标记（只会延长时间）
    void Note(U64 actor,U64 handle,std::uint8_t part,Placer placer,bool summon,bool live,std::int32_t seconds,U64 now) noexcept {
        if (!actor || placer == Placer::None) return;
        const U64 until = now + HoldMs(seconds);
        for (auto& m : list_) {
            if (!Same(m,actor,handle,part)) continue;
            if (live && now <= m.until) { m.until = std::max(m.until,until); return; }   // 还挂着：仍算原来挂的人
            m = {actor,handle,until,part,live ? Placer::Foreign : placer,live ? false : summon};
            return;
        }
        Mark* slot = nullptr;
        for (auto& m : list_) if (!m.actor || now > m.until) { slot = &m; break; }
        if (!slot) slot = &*std::min_element(list_.begin(),list_.end(),[](const Mark& a,const Mark& b) { return a.until < b.until; });
        *slot = {actor,handle,until,part,live ? Placer::Foreign : placer,live ? false : summon};
    }
    Mark Find(U64 actor,U64 handle,std::uint8_t part,U64 now) const noexcept {
        for (const auto& m : list_) if (Same(m,actor,handle,part) && now <= m.until) return m;
        return {};
    }
    void Erase(U64 actor,U64 handle,std::uint8_t part) noexcept {
        for (auto& m : list_) if (Same(m,actor,handle,part)) m = {};
    }
};
}
