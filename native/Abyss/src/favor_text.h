#pragma once
// 地图恩惠 : Core run_record packs them as 0xE << 28 | PermanentBuffParam row (abyss_record_api.h kFavorCategory).
// Simplified Chinese from PermanentBuffName / Info via SpEffect.spEffectTextId_1. Key by PermanentBuffParam row, never by
// display name. Rows not listed here keep the sender-independent View name and have no text.
// Used by 战绩's export (power_record.h) and the 记录 page's tip (relic_view_record.inc).
#include <cstdint>

namespace favor_text {
struct Text { std::uint32_t id; const char* name; const char* info; };
inline constexpr Text kFavors[] = {
    {1u, "黑夜的恩惠", "加快绝招量表的自然累积速度"},
    {3u, "腐败森林的恩惠", "不会受到猩红腐败影响，提升血量上限\n受到损伤时，能通过攻击恢复部分血量\n提升对陷入猩红腐败的敌人造成的损伤"},
    {4u, "山顶的恩惠", "冻伤量表的累积与冻伤的损伤减半\n周围人物陷入异常状态冻伤时，提升攻击力\n攻击命中时，能累积敌人的冻伤量表"},
    {5u, "受黑夜所伤，永不愈合的伤痕", "增加受到的损伤"},
    {10u, "山顶的恩惠", "冻伤量表的累积与冻伤的损伤减半\n周围人物陷入异常状态冻伤时，提升攻击力\n攻击命中时，能累积敌人的冻伤量表"},
    {13u, "大空洞的恩惠", "让结晶的诅咒气息失效\n圣杯瓶数量归零时，能累积绝招量表"},
    {14u, "衰弱的腐败森林的恩惠", "提升血量上限\n受到损伤时，能通过攻击恢复部分血量"},
    {4110700u, "“塔之镇”贝瑞特的恩惠", "在生死关头时能回避危机，化身神兽舞狮唤起风暴\n经过一段时间，或触碰赐福后能再次发动"},
    {8970000u, "赐福王的余威", "根据新发现的赐福数量，提升攻击力"},
    {8970010u, "智慧的汇集", "攻击时，偶尔能夺取大量卢恩"},
    {8970020u, "融合的生命", "使用圣杯瓶时，也会恢复专注值"},
    {8970030u, "恶魔的添翼", "根据持有卢恩的多寡，提升攻击力"},
    {8970040u, "冷冽海市蜃楼", "在生死关头时，能隐藏自己的身影\n短暂时间内，让所有攻击失效"},
    {8970050u, "野兽的“猎捕”", "连续攻击时，恢复包含我方人物的精力\n并提升精力恢复速度"},
    {8970060u, "安定世界的力量", "在濒死时，偶尔能自行脱险\n受到救援时，会提升攻击力"},
};
inline const Text* Find(std::uint32_t id) noexcept {
    for (const auto& f : kFavors) if (f.id == id) return &f;
    return nullptr;
}
}  // namespace favor_text
