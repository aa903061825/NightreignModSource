//遗物：
// (NF-7330000) 左手或右手当前那把武器属于词条的大类时，挂 kClassStamRow + n - 1
// （6850600 的复制：consumeStaminaRate 0.95／0.90／0.85，saveCategory -1，不同步），n = 带着这个大类的件数，最多 kClassStamN；
// 两只手属于不同大类时取件数多的那边，同一时间只挂一行。换武器、卸下遗物就换行或撤掉。
// 武器类型 = EquipParamWeapon wepType（raw，和大类攻击行的 triggerOnWepType 同一种数），由 recluse_latent::ActiveHandWeaponType 读。
// 局内在 250 ms 那一段跑（世界活了 3 秒后），圆桌跟 Hub() 一起跑（hubWant）；死亡会清掉这行，站起来（HP > 0）再挂。
namespace stam {
static_assert(kClassStamVars <= 8, "Want::stamCopies holds 8 classes");
inline U32 on = 0;                    // the row Core keeps on (0: none)
inline int lastR = -2, lastL = -2;    // the hands' weapon types last logged
inline U8 lastN = 0xFF;
inline U32 logs = 0;
inline std::uint64_t at = 0;
inline void Reset() noexcept { on = 0; lastR = lastL = -2; lastN = 0xFF; at = 0; }
inline U8 Copies(const Want& w, int type) noexcept {   // copies of the class that holds raw wepType `type`
    if (type < 0) return 0;
    for (U32 v = 0; v < kClassStamVars; ++v) {
        const Range& s = kClassStamSet[v];
        for (U32 k = 0; k < s.n; ++k) if (kClassStamTypes[s.off + k] == static_cast<U32>(type)) return w.stamCopies[v];
    }
    return 0;
}
inline void Off(UP chr, const char* why) noexcept {
    U32 ids[kClassStamN]; U8 have[kClassStamN]{};
    for (U32 k = 0; k < kClassStamN; ++k) ids[k] = kClassStamRow + k;
    if (chr && Present(chr, ids, kClassStamN, have, nullptr)) for (U32 k = 0; k < kClassStamN; ++k) if (have[k]) Remove(chr, ids[k], why, true);
    if (on && logs < 400) { ++logs; Log("RELIC_CLASS_STAMINA|off|why=%s", why); }
    Reset();
}
inline void Poll(UP chr, const Want& w, std::uint64_t now) noexcept {
    if (now - at < 200) return; at = now;
    bool any = false; for (U32 v = 0; v < kClassStamVars; ++v) any |= w.stamCopies[v] != 0;
    if (!any) { if (on || lastN != 0xFF) Off(chr, "unequipped"); return; }
    const int r = recluse_latent::ActiveHandWeaponType(chr, true), l = recluse_latent::ActiveHandWeaponType(chr, false);
    U8 n = std::max(Copies(w, r), Copies(w, l)); if (n > kClassStamN) n = static_cast<U8>(kClassStamN);
    const U32 want = n ? kClassStamRow + n - 1 : 0;
    if (r != lastR || l != lastL || n != lastN) {
        if (logs < 400) { ++logs; Log("RELIC_CLASS_STAMINA|right=%d|left=%d|copies=%u|row=%u|was=%u", r, l, unsigned(n), want, on); }
        lastR = r; lastL = l; lastN = n;
    }
    U32 ids[kClassStamN]; U8 have[kClassStamN]{};
    for (U32 k = 0; k < kClassStamN; ++k) ids[k] = kClassStamRow + k;
    if (!Present(chr, ids, kClassStamN, have, nullptr)) return;
    for (U32 k = 0; k < kClassStamN; ++k) if (have[k] && ids[k] != want) Remove(chr, ids[k], "class_stamina_switch", true);   // another weapon / fewer copies
    on = want;
    if (!want || Hp(chr) <= 0) return;   // dead / down / loading: back on once standing
    if (!have[n - 1]) Apply(chr, want, "class_stamina", true);
}
}  // namespace stam
