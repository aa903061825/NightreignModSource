#pragma once
// Boss 本体状态记录。
// 夜王连战第二只（永暗艾德雷）出场约 20 秒后两台电脑都打不到它，诊断里只有血量和仇恨，看不出本体在哪、归哪台电脑控制。
// 这里每条 Boss 血条每秒读一次本体（读法在 DmBossBodyRead.h），两台电脑的日志按时间一对，就能看出是不是两边都在跑它、
// 位置有没有分叉、哪个标志什么时候变了。只读，不改任何东西。
// 写什么：
//   BOSS_BODY 整行：血条第一次亮（new）；控制／AI／操纵器／同步键／会话变了（state，同条至少隔 0.9 秒）；
//                   标志字节变了（flags，同条夜王至少隔 5 秒、别的 Boss 30 秒，变化攒到时间到再记）。
//   BOSS_POS 短行：其余时间夜王每 2 秒、别的 Boss 每 10 秒一行（控制、AI、血量、相对出生点的位置、离本机角色的距离）。
// 每条血条、整个进程都有行数上限，防止某个标志每帧在变时刷屏（诊断包只带 DamageMeter.log 最后 1 MB）。
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace dm::bossbody {
struct Vec { float x = 0, y = 0, z = 0; };
inline bool Usable(const Vec& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) && std::fabs(v.x) < 1e6f && std::fabs(v.y) < 1e6f && std::fabs(v.z) < 1e6f;
}
constexpr std::uint32_t kUnreadable = 0xFFFFFFFFu;
struct Sample {
    std::uint64_t now = 0, handle = 0;          // handle = 血条记的敌人句柄
    std::uint32_t lane = 0;                     // 血条名字 ID（同 BOSS_HP 的 lane）
    std::uint32_t hp = 0, maximum = 0;
    std::uint32_t keyLo = kUnreadable, keyHi = kUnreadable;   // 同步键 ChrIns+0x78/+0x7C；组 = (keyHi>>11)&0x7F
    int own = -1;            // 游戏 0x3d42a0：1 这台电脑控制它、0 别的电脑（不在联机会话里也是 0）、-1 没法问、-2 挂在别的角色上（没跟）
    int session = -1;        // 联机会话状态 [0x3C21EC8]+0xC（3 = 联机中）
    int localGroup = -1;     // 本机的同步组 [[WorldChrMan+0x9910]+0x120]+3（同步键的组等于它 = 本机的）
    int ai = -1;             // [ChrIns+0x60]+0xF0 bit 0x20
    std::uint32_t manipulator = kUnreadable;   // ChrIns+0x5A0 指向的对象的 vtable RVA；0 = 空
    bool posValid = false, placeValid = false, meValid = false;
    Vec pos, place, me;      // 本体位置、出生点（ChrIns+0x80）、本机角色位置，都是本机的局部坐标
    bool flagsValid = false;
    std::array<std::uint8_t,16> f1f0{};         // ChrIns+0x1F0..0x1FF
    std::array<std::uint8_t,32> f540{};         // ChrIns+0x540..0x55F
};
inline bool Nightlord(std::uint32_t lane) noexcept { return lane / 1000000u == 907u; }
inline int KeyGroup(const Sample& s) noexcept { return s.keyHi == kUnreadable ? -1 : static_cast<int>((s.keyHi >> 11) & 0x7F); }

class Text {
public:
    Text(char* out,std::size_t size) noexcept : out_(out), size_(size) { if (out_ && size_) out_[0] = 0; }
    void Add(const char* format,...) noexcept {
        if (!out_ || used_ + 1 >= size_) return;
        va_list args; va_start(args,format);
        const int n = std::vsnprintf(out_ + used_,size_ - used_,format,args);
        va_end(args);
        if (n > 0) used_ = std::min(size_ - 1,used_ + static_cast<std::size_t>(n));
    }
    void Vector(const char* name,bool valid,const Vec& v) noexcept {
        if (valid && Usable(v)) Add(" %s=%.1f,%.1f,%.1f",name,double(v.x),double(v.y),double(v.z));
        else Add(" %s=?",name);
    }
    template<std::size_t N> void Hex(const char* name,bool valid,const std::array<std::uint8_t,N>& bytes) noexcept {
        if (!valid) { Add(" %s=?",name); return; }
        Add(" %s=",name);
        for (const auto b : bytes) Add("%02x",static_cast<unsigned>(b));
    }
    int Size() const noexcept { return static_cast<int>(used_); }
private:
    char* out_; std::size_t size_; std::size_t used_ = 0;
};
inline bool Relative(const Sample& s,Vec& out) noexcept {
    if (!s.posValid || !s.placeValid || !Usable(s.pos) || !Usable(s.place)) return false;
    out = {s.pos.x - s.place.x,s.pos.y - s.place.y,s.pos.z - s.place.z};
    return true;
}
inline bool Distance(const Sample& s,float& out) noexcept {
    if (!s.posValid || !s.meValid || !Usable(s.pos) || !Usable(s.me)) return false;
    const float dx = s.pos.x - s.me.x, dy = s.pos.y - s.me.y, dz = s.pos.z - s.me.z;
    out = std::sqrt(dx*dx + dy*dy + dz*dz);
    return std::isfinite(out);
}
inline void Manipulator(Text& t,const Sample& s) noexcept {
    if (s.manipulator == kUnreadable) t.Add(" man=?"); else t.Add(" man=%x",s.manipulator);
}
// 整行（不含时间戳）；返回写入的字节数
inline int Format(char* out,std::size_t size,unsigned slot,const char* why,const Sample& s) noexcept {
    Text t(out,size);
    t.Add("BOSS_BODY slot=%u why=%s lane=%u handle=%llx",slot,why,s.lane,static_cast<unsigned long long>(s.handle));
    if (s.keyLo == kUnreadable && s.keyHi == kUnreadable) t.Add(" key=?"); else t.Add(" key=%08x:%08x",s.keyLo,s.keyHi);
    t.Add(" grp=%d/%d sess=%d own=%d ai=%d",KeyGroup(s),s.localGroup,s.session,s.own,s.ai);
    Manipulator(t,s);
    t.Add(" hp=%u/%u",s.hp,s.maximum);
    t.Vector("pos",s.posValid,s.pos); t.Vector("at",s.placeValid,s.place);
    Vec rel; t.Vector("rel",Relative(s,rel),rel);
    t.Vector("me",s.meValid,s.me);
    float distance = 0; if (Distance(s,distance)) t.Add(" dist=%.1f",double(distance)); else t.Add(" dist=?");
    t.Hex("f1f0",s.flagsValid,s.f1f0); t.Hex("f540",s.flagsValid,s.f540);
    return t.Size();
}
// 短行：两台电脑对位置用（相对出生点、离本机角色的距离都不受各自局部坐标原点影响）
inline int FormatPos(char* out,std::size_t size,unsigned slot,const Sample& s) noexcept {
    Text t(out,size);
    t.Add("BOSS_POS slot=%u lane=%u own=%d ai=%d hp=%u",slot,s.lane,s.own,s.ai,s.hp);
    Vec rel; t.Vector("rel",Relative(s,rel),rel);
    float distance = 0; if (Distance(s,distance)) t.Add(" dist=%.1f",double(distance)); else t.Add(" dist=?");
    return t.Size();
}
inline std::uint64_t Mix(std::uint64_t h,std::uint64_t v) noexcept { return (h ^ v) * 0x100000001b3ull; }
inline std::uint64_t StateKey(const Sample& s) noexcept {
    std::uint64_t h = 0xcbf29ce484222325ull;
    h = Mix(h,static_cast<std::uint32_t>(s.own)); h = Mix(h,static_cast<std::uint32_t>(s.ai)); h = Mix(h,s.manipulator);
    h = Mix(h,s.keyLo); h = Mix(h,s.keyHi); h = Mix(h,static_cast<std::uint32_t>(s.session)); h = Mix(h,static_cast<std::uint32_t>(s.localGroup));
    return h;
}
inline std::uint64_t FlagsKey(const Sample& s) noexcept {
    std::uint64_t h = 0xcbf29ce484222325ull;
    for (const auto b : s.f1f0) h = Mix(h,b);
    for (const auto b : s.f540) h = Mix(h,b);
    return h;
}
class Tracker {
public:
    static constexpr unsigned kSlots = 3;
    static constexpr std::uint64_t kSampleMs = 1000;            // 每条血条每秒读一次本体
    static constexpr std::uint64_t kStateGapMs = 900;
    static constexpr std::uint64_t kNightlordFlagGapMs = 5000, kFlagGapMs = 30000;
    static constexpr std::uint64_t kNightlordPosMs = 2000, kPosMs = 10000;
    // 每条血条：夜王整行 300／短行 900（一场 15 分钟够用），别的 Boss 40／90；整个进程 3000／8000
    static constexpr unsigned kNightlordFull = 300, kNightlordPos = 900, kFull = 40, kPos = 90;
    static constexpr unsigned kProcessFull = 3000, kProcessPos = 8000;
    template<class Sink> void Observe(unsigned slot,const Sample& s,Sink&& sink) noexcept {
        if (slot >= kSlots || !s.handle) return;
        auto& t = slots_[slot];
        const bool nightlord = Nightlord(s.lane);
        const std::uint64_t state = StateKey(s), flags = s.flagsValid ? FlagsKey(s) : 0;
        const char* why = nullptr;
        if (t.handle != s.handle) { t = {}; t.handle = s.handle; why = "new"; }
        else if (state != t.state) { if (s.now - t.fullAt >= kStateGapMs) why = "state"; }
        else if (s.flagsValid && flags != t.flags && s.now - t.fullAt >= (nightlord ? kNightlordFlagGapMs : kFlagGapMs)) why = "flags";
        char line[500];
        if (why) {
            t.state = state; if (s.flagsValid) t.flags = flags;
            const unsigned cap = nightlord ? kNightlordFull : kFull;
            if (t.full < cap && full_ < kProcessFull) {   // 整行用完了：这条血条只剩短行
                t.fullAt = t.posAt = s.now; ++t.full; ++full_;
                if (t.full == cap) {
                    std::snprintf(line,sizeof line,"BOSS_BODY_LIMIT slot=%u handle=%llx lines=%u (rest of this bar: BOSS_POS only)",slot,static_cast<unsigned long long>(s.handle),t.full);
                    sink(static_cast<const char*>(line)); return;
                }
                if (full_ == kProcessFull) { sink("BOSS_BODY_LIMIT process (rest of this process: BOSS_POS only)"); return; }
                if (Format(line,sizeof line,slot,why,s) > 0) sink(static_cast<const char*>(line));
                return;
            }
        }
        if (s.now - t.posAt < (nightlord ? kNightlordPosMs : kPosMs)) return;
        t.posAt = s.now;
        if (t.pos >= (nightlord ? kNightlordPos : kPos) || pos_ >= kProcessPos) return;
        ++t.pos; ++pos_;
        if (pos_ == kProcessPos) { sink("BOSS_POS_LIMIT process (rest of this process not logged)"); return; }
        if (FormatPos(line,sizeof line,slot,s) > 0) sink(static_cast<const char*>(line));
    }
    unsigned Lines() const noexcept { return full_ + pos_; }
    bool Knows(unsigned slot,std::uint64_t handle) const noexcept { return slot < kSlots && handle && slots_[slot].handle == handle; }
private:
    struct Slot { std::uint64_t handle = 0, state = 0, flags = 0, fullAt = 0, posAt = 0; unsigned full = 0, pos = 0; };
    std::array<Slot,kSlots> slots_{};
    unsigned full_ = 0, pos_ = 0;
};
}
