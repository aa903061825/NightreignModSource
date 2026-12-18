// 联机延迟／丢包：Steam 给每个队友的会话读数（ISteamNetworkingMessages，无缝联机自己发包用的就是它）。
// 工作线程每秒每人读一次；界面只画最后一次读数，贴在游戏左侧队友面板的名字那一行。
// 每两个人之间各有一条会话，所以一对人互相断开时，两边屏幕上都会写「断开」，其他人照常。
// 纯逻辑（读数换算、分级、面板几何），单元测试直接用。
#pragma once
#include <windows.h>
#include <cstdint>
#include "DmTextKey.h"

namespace dm::link {
// ESteamNetworkingConnectionState（SDK steamnetworkingtypes.h）
enum : int { None = 0, Connecting = 1, FindingRoute = 2, Connected = 3, ClosedByPeer = 4, ProblemLocal = 5, Unread = -1 };

#pragma pack(push, 1)
struct Identity {   // SteamNetworkingIdentity，SteamID 形式
    std::int32_t type = 16, size = 8;
    std::uint64_t steam = 0;
    std::uint8_t reserved[120]{};
};
#pragma pack(pop)
static_assert(sizeof(Identity) == 136);
// SteamNetConnectionRealTimeStatus_t 只读前四个字段；缓冲比 SDK 的 120 字节大，新版 Steam 多写也不会越界
struct RealTime {
    std::int32_t state;
    std::int32_t ping;          // 平滑后的往返毫秒；<0 = 还没测
    float qualityLocal;         // 1 - 丢包 - 乱序，本机收队友的包；<0 = 不知道
    float qualityRemote;        // 同上，队友收本机的包
    std::uint8_t rest[240];
};
using SessionInfo = int(__cdecl*)(void* self, const Identity* who, void* info, RealTime* status);

struct Reading {
    int state = Unread;
    int ping = -1;                    // 毫秒
    float lossIn = -1, lossOut = -1;  // 0..1；<0 = 不知道
    bool Measured() const { return state != Unread; }
    bool Up() const { return state == Connected; }
    // 收、发两个方向里更差的那个，整数百分比；-1 = 不知道
    int LossPercent() const {
        const float l = lossIn > lossOut ? lossIn : lossOut;
        if (l < 0) return -1;
        const int p = int(l * 100.0f + 0.5f);
        return p < 0 ? 0 : p > 100 ? 100 : p;
    }
};
inline float Loss(float quality) { return quality < 0 || quality > 1.0001f ? -1.0f : quality >= 1 ? 0.0f : 1.0f - quality; }

// 读一次。坏掉或不认识的 Steam 网络对象只会让读数保持“没读到”。
inline Reading Measure(SessionInfo fn, void* iface, std::uint64_t steam) noexcept {
    Reading r;
    if (!fn || !iface || !steam) return r;
    Identity who; who.steam = steam;
    RealTime s{}; s.ping = -1; s.qualityLocal = s.qualityRemote = -1;
    int state = Unread;
    __try { state = fn(iface, &who, nullptr, &s); } __except (EXCEPTION_EXECUTE_HANDLER) { return r; }
    if (state < None || state > ProblemLocal) return r;
    r.state = state;
    if (state == Connected) {
        r.ping = s.ping >= 0 && s.ping < 60000 ? s.ping : -1;
        r.lossIn = Loss(s.qualityLocal); r.lossOut = Loss(s.qualityRemote);
    }
    return r;
}

// 分级：0 好、1 一般、2 卡、3 很差
inline int PingTier(int ping) { return ping < 0 ? 1 : ping <= 80 ? 0 : ping <= 150 ? 1 : ping <= 250 ? 2 : 3; }
inline int LossTier(int percent) { return percent < 0 ? 1 : percent < 2 ? 0 : percent < 8 ? 2 : 3; }
inline int Tier(const Reading& r) {
    if (!r.Measured()) return 1;
    if (!r.Up()) return r.state == Connecting || r.state == FindingRoute ? 2 : 3;
    const int a = PingTier(r.ping), b = LossTier(r.LossPercent());
    return a > b ? a : b;
}
// 没连上时写的字（连上或没读到时为空）
inline const char* StateWord(const Reading& r) {
    switch (r.state) {
    case None: return TK("未连接");
    case Connecting: case FindingRoute: return TK("连接中");
    case ClosedByPeer: case ProblemLocal: return TK("断开");
    default: return "";
    }
}
// 丢包到 2% 才写出来，平时只写延迟
inline bool ShowLoss(const Reading& r) { return r.Up() && r.LossPercent() >= 2; }

// 局域网（ELDENNR_LAN_MODE=esl）下模拟器的会话读数是假的：不管通不通都是「已连接、10ms、不丢包」，
// 对方关了游戏、重开后单向丢消息也一样（用随包 gbe 双开实测）。所以局域网下自己量：
// 每秒给每个队友发一个回声，两条路都发。延迟只看 Steam 消息那条的回音（无缝和出征同步点走的就是它）；
// 旧版 P2P 那条只说明「对方装了会回声的版本、人还在」，这时 Steam 消息那条 3 秒没回音就算断开。
// 不认识回声的旧版伤害统计只会把它当坏包扔掉；从没收到过对方回声时不显示。
inline constexpr std::uint32_t EchoMagic = 0x31504D44;   // "DMP1"
inline constexpr std::size_t EchoBytes = 48;
inline constexpr std::uint64_t EchoEveryMs = 1000, EchoFreshMs = 3000, EchoStartMs = 5000;
// 两边工作线程 20ms 一拍：回声在对方那里平均多等 10ms、回来再多等 10ms，读数里扣掉
inline constexpr int EchoTickMs = 20;
enum : std::uint8_t { EchoPing = 1, EchoPong = 2 };
enum : std::uint8_t { EchoMessages = 0, EchoLegacy = 1 };
struct EchoPacket {
    std::uint8_t kind = 0, lane = 0;
    std::uint32_t seq = 0;
    std::uint64_t sender = 0, nonce = 0, target = 0, stamp = 0;   // stamp：发起方的微秒钟，回音原样带回
};
namespace echo_detail {
inline void Put(std::uint8_t* p, std::uint64_t v, unsigned n) { for (unsigned i = 0; i < n; ++i) p[i] = static_cast<std::uint8_t>(v >> (i * 8)); }
inline std::uint64_t Get(const std::uint8_t* p, unsigned n) { std::uint64_t v = 0; for (unsigned i = 0; i < n; ++i) v |= std::uint64_t(p[i]) << (i * 8); return v; }
}
// 0 magic | 4 版本 1 | 6 长度 48 | 8 种类 | 9 路 | 10 保留 0 | 12 序号 | 16 发送方 | 24 发送方 nonce | 32 收方 | 40 stamp
inline void EncodeEcho(const EchoPacket& e, std::uint8_t (&out)[EchoBytes]) {
    using namespace echo_detail;
    for (auto& b : out) b = 0;
    Put(out, EchoMagic, 4); Put(out + 4, 1, 2); Put(out + 6, EchoBytes, 2);
    out[8] = e.kind; out[9] = e.lane;
    Put(out + 12, e.seq, 4); Put(out + 16, e.sender, 8); Put(out + 24, e.nonce, 8); Put(out + 32, e.target, 8); Put(out + 40, e.stamp, 8);
}
inline bool DecodeEcho(const void* data, std::size_t size, EchoPacket& e) {
    using namespace echo_detail;
    if (!data || size != EchoBytes) return false;
    const auto* p = static_cast<const std::uint8_t*>(data);
    if (Get(p, 4) != EchoMagic || Get(p + 4, 2) != 1 || Get(p + 6, 2) != EchoBytes || Get(p + 10, 2) != 0) return false;
    e.kind = p[8]; e.lane = p[9];
    e.seq = static_cast<std::uint32_t>(Get(p + 12, 4)); e.sender = Get(p + 16, 8); e.nonce = Get(p + 24, 8);
    e.target = Get(p + 32, 8); e.stamp = Get(p + 40, 8);
    return (e.kind == EchoPing || e.kind == EchoPong) && (e.lane == EchoMessages || e.lane == EchoLegacy) &&
           e.seq && e.sender && e.nonce && e.target && e.sender != e.target;
}
// 一个队友的回声记录。时间都是毫秒（GetTickCount64），stamp 是微秒
class Echo {
    struct Sent { std::uint32_t seq = 0; std::uint64_t stamp = 0; };
    Sent sent_[8]{};
    int rtt_[5]{};               // 最近 5 次往返（毫秒，未扣拍子）
    int count_ = 0, next_ = 0;
    std::uint32_t seq_ = 0;
    std::uint64_t first_ = 0, heard_ = 0, pong_ = 0, due_ = 0;
public:
    bool Due(std::uint64_t now) const { return now >= due_; }
    // 记下一次 Steam 消息那条的回声，返回序号（两条路用同一个序号）
    std::uint32_t Ping(std::uint64_t now, std::uint64_t stampUs) {
        if (!++seq_) seq_ = 1;
        sent_[seq_ % 8] = {seq_, stampUs};
        due_ = now + EchoEveryMs;
        if (!first_) first_ = now;
        return seq_;
    }
    // 收到对方的任何回声包（哪条路都算）
    void Heard(std::uint64_t now) { heard_ = now; }
    // Steam 消息那条的回音：必须是本机最近发出的那一个（序号和 stamp 都对上），一个只认一次
    bool Pong(std::uint32_t seq, std::uint64_t stampUs, std::uint64_t nowUs, std::uint64_t now) {
        Sent& s = sent_[seq % 8];
        if (!seq || s.seq != seq || s.stamp != stampUs || nowUs < stampUs) return false;
        const std::uint64_t us = nowUs - stampUs;
        s = {};
        if (us > EchoFreshMs * 4000) return false;
        rtt_[next_] = int((us + 500) / 1000); next_ = (next_ + 1) % 5; if (count_ < 5) ++count_;
        pong_ = now; heard_ = now;
        return true;
    }
    int Ping() const {   // 最近几次的中位数扣掉拍子；还没有读数 -1
        if (!count_) return -1;
        int v[5]; for (int i = 0; i < count_; ++i) v[i] = rtt_[i];
        for (int i = 1; i < count_; ++i) for (int j = i; j > 0 && v[j] < v[j - 1]; --j) { const int t = v[j]; v[j] = v[j - 1]; v[j - 1] = t; }
        const int m = count_ % 2 ? v[count_ / 2] : (v[count_ / 2 - 1] + v[count_ / 2]) / 2;
        return m - EchoTickMs < 1 ? 1 : m - EchoTickMs;
    }
    Reading Read(std::uint64_t now) const {
        Reading r;
        if (!heard_) return r;   // 对方从没回过声：旧版或根本没连上，不显示
        // 模拟器走 TCP，丢的包只会表现成变慢或断开，所以连着时丢包记 0（不写丢包，延迟好就是绿的）
        if (pong_ && now >= pong_ && now - pong_ <= EchoFreshMs) { r.state = Connected; r.ping = Ping(); r.lossIn = r.lossOut = 0; return r; }
        r.state = !pong_ && (!first_ || now < first_ || now - first_ < EchoStartMs) ? Connecting : ProblemLocal;
        return r;
    }
};

// 游戏左侧队友面板（menu/01_000_fe.gfx 根上的 RemotePCTag0..5，1920×1080 原生画布）：
// 第 k 个显示中的面板原点 (52, 162 + 94k)；名字框左上 +(102,4)、字高 18，字的中线约在 +17；
// 血条底图 +(104,32)，右端约 +310。游戏按槽位顺序给在用的面板依次排位，有人走了后面的往上补。
struct PanelGeometry { float nameX = 0, lineY = 0, barRight = 0; };
inline constexpr int PanelRows = 6;
inline PanelGeometry Panel(int rank) {
    const float y = 162.0f + 94.0f * float(rank);
    return {52.0f + 102.0f, y + 17.0f, 52.0f + 310.0f};
}
}
