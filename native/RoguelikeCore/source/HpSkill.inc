// Included inside relic_sys. Only the holder's existing 8972260 node is rebound.
// The built-in 122 filter, hand, category, save and display fields stay intact.
// Keep published row addresses stable even after a re-grant, a death or a map load.
namespace hp_skill {
inline constexpr U32 Card = 8972260u;
inline constexpr size_t Rates[] = {56,60,64,68,476}; // NR sp row, see Abyss gen/nr/curse_fields.h
inline constexpr size_t Text = 924;
struct alignas(16) Row { U8 bytes[1024]; };
inline constexpr int Steps(int hp) noexcept { return hp > 0 ? hp / 200 : 0; }
inline constexpr float Rate(int steps) noexcept { return float(20 + steps) / 20.f; }

// Game update thread only. No shared PARAM edits. One immutable copy per distinct
// strength encountered, including neutral when dropping below the first step.
inline UP Snapshot(UP src, int steps) noexcept {
    static std::unordered_map<int,Row> rows;
    const auto old = rows.find(steps);
    if (old != rows.end()) return reinterpret_cast<UP>(&old->second);
    Row copy{};
    memcpy(&copy, reinterpret_cast<const void*>(src), sizeof copy);
    const float k = Rate(steps);
    for (const size_t at : Rates) memcpy(copy.bytes + at, &k, sizeof k);
    try { return reinterpret_cast<UP>(&rows.emplace(steps, copy).first->second); }
    catch (...) { return 0; }
}
inline void Frame(UP actor) noexcept {
    if (!actor) return;
    __try {
        const UP mgr = Read<UP>(actor + 0x190);
        if (!mgr || Read<UP>(mgr + 0x10) != actor) return;
        U32 guard = 0;
        for (UP n = Read<UP>(mgr + 8); n && ++guard <= 4096; n = Read<UP>(n + 0x38)) {
            if (Read<U32>(n + 8) != Card || (Read<U32>(n + 0x68) & 0x80000003u)) continue;
            const UP row = Read<UP>(n);
            if (!row || Read<U32>(row + Text) != Card) continue;
            const UP mods = Read<UP>(actor + 0x1B8), bm = mods ? Read<UP>(mods) : 0;
            if (!bm || Read<UP>(bm + 8) != actor) return;
            const int hp = Read<int>(bm + 0x144, -1);
            if (hp < 0) return;
            const int steps = Steps(hp);
            if (Read<float>(row + Rates[0]) == Rate(steps)) continue;
            const UP next = Snapshot(row, steps);
            if (next && Read<U32>(n + 8) == Card && Read<UP>(mgr + 0x10) == actor)
                InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(n),
                    reinterpret_cast<void*>(next), reinterpret_cast<void*>(row));
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
}
} // hp_skill
