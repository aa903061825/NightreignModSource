//遗物：自身异常诅咒「陷入时」的部分。
// 代价（受到损伤时给自己累积）、严霜的诅咒（冻伤期间）、腐败眷属的腐败雾（猩红腐败期间）都是 regulation 里的行，作为原生词条常驻
// （RelicCatalog.generated.h kNat，Compute）。这里每帧看本机玩家身上生效中的节点的 stateInfo：
//   腐败眷属的诅咒 NF-curse-rot-kin  中毒（2）期间：立刻放一轮毒箭（kCursePoisonSpawn，3 支追踪），之后每 8 秒一轮
//   鲜血的诅咒     NF-curse-blood    出血（6）出现：kCurseBleedBuff（20 秒：减伤、强韧、异常状态伤害）
//   深眠的诅咒     NF-curse-sleep    催眠（436）出现：放催眠雾（kCurseSleepSpawn），挂 kCurseSleepRegen（15 秒回血、专注、精力）
//   癫火的诅咒     NF-curse-madness  发狂（437）出现：kCurseHowl（夏博利的嘶吼，40 秒）
// 出血、发狂的行只有 1 秒，NR 玩家的催眠行 0.5 秒，敌人攻击带的出血行最短 0.1 秒：250 ms 的 Tick 会错过，所以每帧看（同 TrigFrame）。
// 同一行没过期又陷入时照原生重新挂（游戏刷新时间）。生成的行都是不同步的放子弹行和同步的增益行，与 RelicPeers 的副本对齐一致。
namespace curse {
inline constexpr std::uint16_t kState[4] = {2, 6, 436, 437};   // 中毒、出血、催眠、发狂
inline constexpr std::uint64_t kVolleyMs = 8000;
enum : U8 { RotKin = 1, Blood = 2, Frost = 4, Sleep = 8, Mad = 16 };   // Want::curse
inline U8 mask = 0;
inline bool was[4]{};
inline std::uint64_t volleyAt = 0;   // 毒箭：下一轮最早的时间
inline unsigned logs = 0;

inline void Reset() noexcept { mask = 0; for (bool& b : was) b = false; volleyAt = 0; }
// 本机玩家身上生效中的节点里有没有这四种状态（同 Present() 的走法）
inline bool States(UP chr, bool* on) noexcept {
    for (int i = 0; i < 4; ++i) on[i] = false;
    __try {
        const UP m = Read<UP>(chr + 0x190); if (!m || Read<UP>(m + 0x10) != chr) return false;
        unsigned guard = 0;
        for (UP node = Read<UP>(m + 8); node && guard < 4096; node = Read<UP>(node + 0x38), ++guard) {
            if (Read<U32>(node + 0x68) & 0x80000003u) continue;
            const UP row = Read<UP>(node); if (!row) continue;
            const std::uint16_t s = Read<std::uint16_t>(row + 0x156);
            for (int i = 0; i < 4; ++i) if (s == kState[i]) on[i] = true;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline void Put(UP chr, U32 id, const char* why) noexcept {
    Apply(chr, id, why, true);
    if (logs < 300) { ++logs; Log("RELIC_CURSE|%s|id=%u|on=%u", why, id, unsigned(Has(chr, id))); }
}
inline void Frame(UP chr, U8 lines, std::uint64_t now) noexcept {
    if (lines != mask) { Log("RELIC_CURSE|lines=%x|was=%x", unsigned(lines), unsigned(mask)); mask = lines; }
    bool on[4]{};
    if (!(lines & (RotKin | Blood | Sleep | Mad)) || !Live(chr) || !States(chr, on)) { for (bool& b : was) b = false; return; }
    if ((lines & RotKin) && on[0] && now >= volleyAt) { Put(chr, relic_cat::kCursePoisonSpawn, "poison_volley"); volleyAt = now + kVolleyMs; }
    if ((lines & Blood) && on[1] && !was[1]) Put(chr, relic_cat::kCurseBleedBuff, "bleed_buff");
    if ((lines & Sleep) && on[2] && !was[2]) { Put(chr, relic_cat::kCurseSleepSpawn, "sleep_mist"); Put(chr, relic_cat::kCurseSleepRegen, "sleep_regen"); }
    if ((lines & Mad) && on[3] && !was[3]) Put(chr, relic_cat::kCurseHowl, "howl");
    for (int i = 0; i < 4; ++i) was[i] = on[i];
}
inline void Off() noexcept { if (mask) Log("RELIC_CURSE|off"); Reset(); }
}  // namespace curse
