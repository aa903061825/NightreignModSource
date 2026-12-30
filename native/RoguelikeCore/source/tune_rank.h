#pragma once
// The same raw step can mean two different values. Leave all v70 records intact.
// Only the seven resized tunes store new rolls as 64 + ordinal (fits plan's byte).
namespace tune_rank {
constexpr int LegacyTop(int t) noexcept {
    switch (t) {
    case 14: case 29: case 38: return 15;
    case 17: return 9;
    case 18: case 28: return 7;
    case 36: return 10;
    default: return 0;
    }
}
constexpr int Tag = 64;
constexpr int Store(int t, int ordinal) noexcept {
    return LegacyTop(t) && ordinal >= 0 ? Tag + ordinal : ordinal;
}
constexpr bool Legal(int t, int raw, int top) noexcept {
    const int old = LegacyTop(t);
    return raw >= 0 && (old ? (raw <= old || (raw >= Tag && raw <= Tag + top)) : raw <= top);
}
constexpr int Read(int t, int raw, int top) noexcept {
    const int old = LegacyTop(t);
    if (!old || raw < 0) return raw;
    if (raw >= Tag) return raw - Tag;
    return (raw * top + old / 2) / old;
}
} // namespace tune_rank
