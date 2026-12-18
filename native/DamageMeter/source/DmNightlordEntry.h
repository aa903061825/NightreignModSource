#pragma once
// 夜王入场专用记录 NightlordEntry.log（三人推门后房主一人卡读条）。
// 只在第三天门口（m12）到夜王场地站稳这一段写：旗标变化、地图切换、HUD 有无（= 是否已在游戏画面里），
// 7510（入场过场已开始）之后 HUD 久不出现就每 15 秒记一次现场（旗标、地图、各队友连接）。一局几十行。
// 第三天到门口（m12，或 7521–7523／7510／9052 任一）开始记；7520 第一夜就开着，不算。
// 旗标：7500–7531（白天／夜王入场段）、7550 本机已开始入场过场（事件补丁 m12 12002990）、
// 7551 本机跳过了推门拉回（common 1290）、7594（永夜 7510 镜像）、9052（到达门口）。
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace dm::nlentry {
using U64 = unsigned long long;

constexpr std::uint32_t kExtra7550 = 1, kExtra7551 = 2, kExtra7594 = 4, kExtra9052 = 8;
constexpr U64 kHudOffMs = 1000;        // HUD 这么久没画才算没了（加载、过场）；一帧卡顿不算
constexpr U64 kHudOnMs = 300;
constexpr U64 kStuckAfterMs = 90000;   // 7510 后 HUD 一直没出现这么久，开始记现场（正常入场过场约 55 秒＋读图）
constexpr U64 kStuckEveryMs = 15000;
constexpr unsigned kStuckLines = 40;
constexpr U64 kSettleMs = 60000;       // 夜王场地 HUD 连续这么久，算进去了，收尾
constexpr U64 kWindowMs = 20 * 60000;

struct Sample {
    U64 now = 0;
    bool flagsValid = false, has9 = false;
    std::uint32_t day = 0;     // bit i = 7500+i
    std::uint32_t extra = 0;   // kExtra*
    bool mapValid = false;     // 读到了地图（加载中读不到）
    std::uint32_t mapRaw = 0xFFFFFFFFu, mapFamily = 0xFFFFFFFFu;
    bool roundtable = false;
    U64 hudAge = ~0ULL;        // 距 HUD 上次更新的毫秒
};

inline bool ArenaArea(std::uint32_t raw) noexcept {
    const std::uint32_t area = raw >> 24;
    return raw != 0xFFFFFFFFu && (area == 0x13 || area == 0x10 || area == 0x12);
}
inline bool GateArea(std::uint32_t raw) noexcept { return raw != 0xFFFFFFFFu && (raw >> 24) == 0x0C; }

// 纯逻辑：写什么由 Sink(const char*) 决定（游戏里写文件，测试里收集）
class Tracker {
public:
    enum class Phase { Idle, Open, Closed };
    Phase phase = Phase::Idle;

    // 7510 后 HUD 一直没出现够久，该记一行现场了（调用方拼好队友连接情况再调 Stuck）
    bool StuckDue(U64 now) const noexcept {
        if (phase != Phase::Open || !t7510 || hudOn || stuckLines >= kStuckLines) return false;
        const U64 since = hudOffAt > t7510 ? hudOffAt : t7510;
        return now >= since + kStuckAfterMs && now >= nextStuck;
    }
    template<class Sink> void Stuck(U64 now,const char* peers,Sink&& sink) {
        char line[900];
        const U64 since = hudOffAt > t7510 ? hudOffAt : t7510;
        std::snprintf(line,sizeof line,"NL_STUCK n=%u since_7510_ms=%llu hud_off_ms=%llu map=0x%08X valid=%u day=0x%08X extra=0x%X peers=%s",
            stuckLines + 1,now - t7510,now - since,last.mapRaw,last.mapValid ? 1U : 0U,last.day,last.extra,peers && *peers ? peers : "-");
        sink(line);
        ++stuckLines; nextStuck = now + kStuckEveryMs;
        if (stuckLines == kStuckLines) sink("NL_STUCK_CAP lines stop here; window stays open");
    }

    template<class Sink> void Tick(const Sample& s,Sink&& sink) {
        char line[512];
        if (s.roundtable) {
            if (phase == Phase::Open) Close(s.now,"roundtable",sink);
            phase = Phase::Idle; return;
        }
        if (phase == Phase::Closed) return;
        const bool hudNow = s.hudAge <= kHudOnMs ? true : s.hudAge >= kHudOffMs ? false : hudOn;
        if (phase == Phase::Idle) {
            const bool gate = s.mapValid && GateArea(s.mapRaw);
            const bool flag = s.flagsValid && ((s.day >> 21) & 0x7 || (s.extra & kExtra9052) || (s.day >> 10) & 1);
            if (!gate && !flag) return;
            phase = Phase::Open; openedAt = s.now; t7510 = 0; stuckLines = 0; nextStuck = 0; settledFrom = 0;
            hudOn = hudNow; hudOffAt = hudNow ? 0 : s.now; hudOnAt = hudNow ? s.now : 0; last = s;
            std::snprintf(line,sizeof line,"NL_BEGIN reason=%s map=0x%08X family=0x%08X valid=%u hud=%u flags=%u day=0x%08X extra=0x%X has9052=%u",
                gate ? "gate_map" : "flag",s.mapRaw,s.mapFamily,s.mapValid ? 1U : 0U,hudOn ? 1U : 0U,s.flagsValid ? 1U : 0U,s.day,s.extra,s.has9 ? 1U : 0U);
            sink(line);
            if (s.flagsValid && (s.day >> 10) & 1) t7510 = s.now;
            return;
        }
        // Open
        if (s.flagsValid) {
            if (last.flagsValid) {
                for (unsigned i = 0; i < 32; ++i) {
                    const unsigned was = (last.day >> i) & 1, now = (s.day >> i) & 1;
                    if (was == now) continue;
                    std::snprintf(line,sizeof line,"NL_FLAG flag=%u value=%u map=0x%08X hud=%u",7500 + i,now,s.mapValid ? s.mapRaw : 0xFFFFFFFFu,hudNow ? 1U : 0U);
                    sink(line);
                }
                static constexpr struct { std::uint32_t bit, flag; } extras[]{{kExtra7550,7550},{kExtra7551,7551},{kExtra7594,7594},{kExtra9052,9052}};
                for (const auto& e : extras) {
                    const unsigned was = (last.extra & e.bit) ? 1 : 0, now = (s.extra & e.bit) ? 1 : 0;
                    if (was == now) continue;
                    std::snprintf(line,sizeof line,"NL_FLAG flag=%u value=%u map=0x%08X hud=%u",e.flag,now,s.mapValid ? s.mapRaw : 0xFFFFFFFFu,hudNow ? 1U : 0U);
                    sink(line);
                }
            } else {
                std::snprintf(line,sizeof line,"NL_FLAGS_READABLE day=0x%08X extra=0x%X",s.day,s.extra);
                sink(line);
            }
            if (!t7510 && (s.day >> 10) & 1) t7510 = s.now;
        }
        if (s.mapValid != last.mapValid || (s.mapValid && (s.mapRaw >> 24) != (last.mapRaw >> 24))) {
            std::snprintf(line,sizeof line,"NL_MAP raw=0x%08X family=0x%08X valid=%u hud=%u",s.mapRaw,s.mapFamily,s.mapValid ? 1U : 0U,hudNow ? 1U : 0U);
            sink(line);
        }
        if (hudNow != hudOn) {
            std::snprintf(line,sizeof line,"NL_HUD on=%u was_ms=%llu map=0x%08X",hudNow ? 1U : 0U,s.now - (hudOn ? hudOnAt : hudOffAt),s.mapValid ? s.mapRaw : 0xFFFFFFFFu);
            sink(line);
            hudOn = hudNow;
            if (hudOn) hudOnAt = s.now; else hudOffAt = s.now;
        }
        const Sample previous = last;
        last = s;
        if (!s.flagsValid) { last.flagsValid = previous.flagsValid; last.day = previous.day; last.extra = previous.extra; }
        if (!s.mapValid) { last.mapRaw = previous.mapRaw; last.mapFamily = previous.mapFamily; last.mapValid = false; }
        if (hudOn && s.mapValid && ArenaArea(s.mapRaw)) {
            if (!settledFrom) settledFrom = s.now;
            if (s.now - settledFrom >= kSettleMs) { Close(s.now,"settled",sink); return; }
        } else settledFrom = 0;
        if (s.now - openedAt >= kWindowMs) Close(s.now,"window_timeout",sink);
    }

private:
    U64 openedAt = 0, t7510 = 0, hudOffAt = 0, hudOnAt = 0, nextStuck = 0, settledFrom = 0;
    unsigned stuckLines = 0;
    bool hudOn = false;
    Sample last;
    template<class Sink> void Close(U64 now,const char* reason,Sink&& sink) {
        char line[256];
        std::snprintf(line,sizeof line,"NL_END reason=%s open_ms=%llu since_7510_ms=%llu stuck_lines=%u map=0x%08X day=0x%08X extra=0x%X",
            reason,now - openedAt,t7510 ? now - t7510 : 0ULL,stuckLines,last.mapRaw,last.day,last.extra);
        sink(line);
        phase = Phase::Closed;
    }
};
}
