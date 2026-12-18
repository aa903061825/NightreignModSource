#pragma once
// 查看 / 选角: a hero's
// 天赋树 as Core carries it to the room (relic_api TreeShare / TreePeers). Core never reads it; only Abyss does.
//   Head (12 bytes), then n x Item: the hero's slots holding points, as offsets from HeroFrom(hero).
// A teammate on another tree layout (version, slot count or the nodes' names differ) is shown as 版本不同, never read.
#include <cstdint>
#include <cstring>
#include "relic_api.h"
#include "yongye_model.h"

namespace tree_share {
#pragma pack(push, 1)
struct Head { std::uint8_t fmt, hero, preset, n; std::uint16_t version, slots; std::uint32_t sig; };   // preset: 0xFF none
struct Item { std::uint16_t slot; std::uint64_t v; };
#pragma pack(pop)
static_assert(sizeof(Head) == 12 && sizeof(Item) == 10);
inline constexpr std::uint8_t kFmt = 1;

inline std::uint32_t Sig() {   // the layout: every node's name in slot order, each hero's first slot
    static const std::uint32_t s = [] {
        std::uint32_t h = 2166136261u;
        auto mix = [&](const char* p) { for (; p && *p; ++p) h = (h ^ std::uint8_t(*p)) * 16777619u; h = (h ^ 0xFFu) * 16777619u; };
        for (int id = 0; id < yongye::kSlotTotal; ++id) mix(yongye::kDefs[id].name);
        for (int k = 0; k <= yongye::kHeroCount; ++k) h = (h ^ std::uint32_t(yongye::kHeroFrom[k])) * 16777619u;
        return h;
    }();
    return s;
}
// bytes written (0: nothing to send)
inline std::uint32_t Pack(int hero, int preset, const yongye::Build& b, std::uint8_t* out, std::uint32_t cap) {
    using namespace yongye;
    if (hero < 0 || hero >= kHeroCount || cap < sizeof(Head)) return 0;
    Head h{kFmt, std::uint8_t(hero), std::uint8_t(preset >= 0 && preset < kPresets ? preset : 0xFF), 0, std::uint16_t(kTreeVersion),
           std::uint16_t(kSlotTotal), Sig()};
    std::uint32_t at = sizeof h;
    for (int j = HeroFrom(hero); j < HeroTo(hero); ++j) {
        if (!b.v[j]) continue;
        if (at + sizeof(Item) > cap || h.n == 255) return 0;
        const Item it{std::uint16_t(j - HeroFrom(hero)), b.v[j]};
        memcpy(out + at, &it, sizeof it); at += sizeof it; ++h.n;
    }
    memcpy(out, &h, sizeof h);
    return at;
}
enum class Got { None, Ok, Other };   // Other: another layout, or not a build this tree takes
inline Got Unpack(const std::uint8_t* p, std::uint32_t size, int& hero, int& preset, yongye::Build& b) {
    using namespace yongye;
    if (!p || size < sizeof(Head)) return Got::None;
    Head h; memcpy(&h, p, sizeof h);
    if (h.fmt != kFmt || h.version != kTreeVersion || h.slots != kSlotTotal || h.sig != Sig() || h.hero >= kHeroCount) return Got::Other;
    if (size != sizeof h + h.n * sizeof(Item)) return Got::Other;
    b = Build{};
    for (int i = 0; i < h.n; ++i) {
        Item it; memcpy(&it, p + sizeof h + i * sizeof(Item), sizeof it);
        const int j = HeroFrom(h.hero) + it.slot;
        if (j >= HeroTo(h.hero)) return Got::Other;
        b.v[j] = it.v;
    }
    if (!ValidShape(b, h.hero)) return Got::Other;   // drawn from kChoices / kDefs: nothing out of range gets there
    hero = h.hero; preset = h.preset == 0xFF ? -1 : h.preset;
    return Got::Ok;
}
}  // namespace tree_share
