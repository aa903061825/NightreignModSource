// 结算信息的网络消息（DMR1）：每人结算时把自己的装备、等级、路线发给队友（游戏原生只存 3 人）。
// 和 DMS1 统计帧同一个频道、同一套可靠发送；旧版 DLL 按长度不符直接丢弃。纯逻辑，单元测试直接用。
// 版本 2加遗物。
#pragma once
#include <cmath>
#include <vector>
#include "DmCore.h"

// 天赋树（DMV1，）：结算时把本机的天赋树 JSON 发给队友，跟 DMR1 同时发。单独一种消息：旧版 DLL 认不出就丢掉，
// 不连累 DMR1。头 32 字节：标记、版本、总长、JSON 字节数、发送者、nonce，后面是 JSON（不带 0 结尾）
namespace dm::tree_wire {
constexpr std::uint32_t Magic = 0x31564D44U;   // "DMV1"
constexpr std::uint16_t Version = 1;
constexpr std::size_t Header = 32, MinimumBytes = Header + 16, MaximumBytes = Header + kTreeBytes;
struct Message { U64 sender = 0, nonce = 0; std::string json; };
inline std::vector<std::uint8_t> Encode(U64 sender, U64 nonce, const std::string& json) {
    if (!TreeOk(json)) return {};
    std::vector<std::uint8_t> b(Header + json.size());
    std::uint8_t* p = b.data();
    wire::Put(p, Magic, 4); wire::Put(p + 4, Version, 2); wire::Put(p + 8, b.size(), 4); wire::Put(p + 12, json.size(), 4);
    wire::Put(p + 16, sender, 8); wire::Put(p + 24, nonce, 8);
    std::memcpy(p + Header, json.data(), json.size());
    return b;
}
inline bool Is(const void* data, std::size_t size) noexcept {
    return data && size >= MinimumBytes && size <= MaximumBytes && wire::Get(static_cast<const std::uint8_t*>(data), 4) == Magic;
}
inline bool Decode(const void* data, std::size_t size, Message& out) {
    if (!Is(data, size)) return false;
    const auto* p = static_cast<const std::uint8_t*>(data);
    if (wire::Get(p + 4, 2) != Version || wire::Get(p + 8, 4) != size || Header + wire::Get(p + 12, 4) != size) return false;
    Message m;
    m.sender = wire::Get(p + 16, 8); m.nonce = wire::Get(p + 24, 8);
    if (!wire::Individual(m.sender) || !m.nonce) return false;
    m.json.assign(reinterpret_cast<const char*>(p + Header), size - Header);
    if (!TreeOk(m.json)) return false;
    out = std::move(m); return true;
}
}

namespace dm::loadout_wire {
constexpr std::uint32_t Magic = 0x31524D44U;   // "DMR1"
// 版本 2 在版本 1 的头部后面加遗物：288 献器 ID，292 起 6 格 × 28 字节（遗物 ID、3 条效果、3 条不利效果），460..463 保留。
// 收的时候两个版本都认（948db947 / 22964605 发的是版本 1，读成没有遗物）。
constexpr std::uint16_t Version = 2, VersionV1 = 1;
constexpr std::size_t HeaderV1 = 288, Header = 464, PointBytes = 12, WeaponBytes = 32, RelicBytes = 28;   // 40 起 6 把武器，232 饰品，248 数值，276 倒地次数+1（0 = 不知道，旧版发来的就是 0），280 救人次数+1（同上，），284..287 保留
constexpr std::size_t MinimumBytes = HeaderV1, MaximumBytes = Header + kRoutePoints * PointBytes;
struct Message { U64 sender = 0, nonce = 0; Loadout loadout; };

inline void PutF(std::uint8_t* p, float v) noexcept { std::uint32_t u; std::memcpy(&u, &v, 4); wire::Put(p, u, 4); }
inline float GetF(const std::uint8_t* p) noexcept { const auto u = static_cast<std::uint32_t>(wire::Get(p, 4)); float v; std::memcpy(&v, &u, 4); return v; }
inline std::vector<std::uint8_t> Encode(U64 sender, U64 nonce, const Loadout& l) {
    const auto route = ThinRoute(l.route);
    std::vector<std::uint8_t> b(Header + route.size() * PointBytes);
    std::uint8_t* p = b.data();
    wire::Put(p, Magic, 4); wire::Put(p + 4, Version, 2); wire::Put(p + 8, b.size(), 4); wire::Put(p + 12, route.size(), 2);
    wire::Put(p + 16, sender, 8); wire::Put(p + 24, nonce, 8);
    wire::Put(p + 32, static_cast<std::uint32_t>(l.level), 4); wire::Put(p + 36, l.statsValid ? 1 : 0, 4);
    for (std::size_t i = 0; i < l.weapons.size(); ++i) {
        std::uint8_t* w = p + 40 + i * WeaponBytes; const auto& x = l.weapons[i];
        wire::Put(w, x.id, 4);
        for (std::size_t k = 0; k < 5; ++k) wire::Put(w + 4 + k * 4, static_cast<std::uint32_t>(x.effects[k]), 4);
        w[24] = x.extra[0]; w[25] = x.extra[1]; wire::Put(w + 28, static_cast<std::uint32_t>(x.value), 4);
    }
    for (std::size_t i = 0; i < 4; ++i) wire::Put(p + 232 + i * 4, static_cast<std::uint32_t>(l.accessories[i]), 4);
    for (std::size_t i = 0; i < 7; ++i) wire::Put(p + 248 + i * 4, l.statsValid ? l.stats[i] : 0, 4);
    wire::Put(p + 276, l.downs >= 0 && l.downs < 1000 ? l.downs + 1 : 0, 4);
    wire::Put(p + 280, l.rescues >= 0 && l.rescues < 1000 ? l.rescues + 1 : 0, 4);
    wire::Put(p + 288, static_cast<std::uint32_t>(l.relics.vessel > 0 ? l.relics.vessel : -1), 4);
    for (std::size_t i = 0; i < l.relics.slots.size(); ++i) {
        std::uint8_t* r = p + 292 + i * RelicBytes; const auto& x = l.relics.slots[i];
        wire::Put(r, x.id, 4);
        for (std::size_t k = 0; k < 3; ++k) { wire::Put(r + 4 + k * 4, static_cast<std::uint32_t>(x.effects[k]), 4); wire::Put(r + 16 + k * 4, static_cast<std::uint32_t>(x.curses[k]), 4); }
    }
    for (std::size_t i = 0; i < route.size(); ++i) {
        std::uint8_t* q = p + Header + i * PointBytes;
        wire::Put(q, route[i].ms, 4); PutF(q + 4, route[i].x); PutF(q + 8, route[i].y);
    }
    return b;
}
inline bool Decode(const void* data, std::size_t size, Message& out) {
    if (!data || size < MinimumBytes || size > MaximumBytes) return false;
    const auto* p = static_cast<const std::uint8_t*>(data);
    const auto points = static_cast<std::size_t>(wire::Get(p + 12, 2));
    const auto version = wire::Get(p + 4, 2);
    const std::size_t header = version == Version ? Header : version == VersionV1 ? HeaderV1 : 0;
    if (!header || wire::Get(p, 4) != Magic || wire::Get(p + 8, 4) != size || points > kRoutePoints ||
        size != header + points * PointBytes) return false;
    Message m;
    m.sender = wire::Get(p + 16, 8); m.nonce = wire::Get(p + 24, 8);
    if (!wire::Individual(m.sender) || !m.nonce) return false;
    auto& l = m.loadout;
    l.id = m.sender; l.source = LoadoutSource::Peer;
    l.level = static_cast<std::int32_t>(wire::Get(p + 32, 4));
    l.statsValid = wire::Get(p + 36, 4) == 1;
    if (l.level < -1 || l.level > 999) return false;
    for (std::size_t i = 0; i < l.weapons.size(); ++i) {
        const std::uint8_t* w = p + 40 + i * WeaponBytes; auto& x = l.weapons[i];
        x.id = static_cast<std::uint32_t>(wire::Get(w, 4));
        for (std::size_t k = 0; k < 5; ++k) x.effects[k] = static_cast<std::int32_t>(wire::Get(w + 4 + k * 4, 4));
        x.extra = {w[24], w[25]}; x.value = static_cast<std::int32_t>(wire::Get(w + 28, 4));
    }
    for (std::size_t i = 0; i < 4; ++i) l.accessories[i] = static_cast<std::int32_t>(wire::Get(p + 232 + i * 4, 4));
    for (std::size_t i = 0; i < 7; ++i) l.stats[i] = static_cast<std::uint32_t>(wire::Get(p + 248 + i * 4, 4));
    const auto downs = wire::Get(p + 276, 4);
    if (downs > 1000) return false;
    l.downs = downs ? static_cast<std::int32_t>(downs) - 1 : -1;
    const auto rescues = wire::Get(p + 280, 4);
    if (rescues > 1000) return false;
    l.rescues = rescues ? static_cast<std::int32_t>(rescues) - 1 : -1;
    if (header == Header) {
        const auto vessel = static_cast<std::int32_t>(wire::Get(p + 288, 4));
        if (vessel <= 0 && vessel != -1) return false;   // -1 = 证明不了是哪个献器
        l.relics.vessel = vessel;
        for (std::size_t i = 0; i < l.relics.slots.size(); ++i) {
            const std::uint8_t* r = p + 292 + i * RelicBytes; auto& x = l.relics.slots[i];
            x.id = static_cast<std::uint32_t>(wire::Get(r, 4));
            if (x.id >> 28) return false;   // 只收去掉类别位的 EquipParamAntique ID
            for (std::size_t k = 0; k < 3; ++k) { x.effects[k] = static_cast<std::int32_t>(wire::Get(r + 4 + k * 4, 4)); x.curses[k] = static_cast<std::int32_t>(wire::Get(r + 16 + k * 4, 4)); }
        }
    }
    l.route.resize(points);
    for (std::size_t i = 0; i < points; ++i) {
        const std::uint8_t* q = p + header + i * PointBytes;
        auto& r = l.route[i];
        r.ms = static_cast<std::uint32_t>(wire::Get(q, 4)); r.x = GetF(q + 4); r.y = GetF(q + 8);
        if (!std::isfinite(r.x) || !std::isfinite(r.y) || std::fabs(r.x) > 1e7f || std::fabs(r.y) > 1e7f || (i && r.ms < l.route[i - 1].ms)) return false;
    }
    out = std::move(m); return true;
}
}
