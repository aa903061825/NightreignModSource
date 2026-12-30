#pragma once
// 隐士 (Hero 6 / Recluse) 夜咒天赋树 定稿原生层:
// 1. 魔女的水镜 (1262927): 起手 0.3s 窗口 1262960 -> EnhancedPredicate (0x3D3C80 callers) + DeletePass (0x43CBB6) 免疫本次伤害并保留护盾；弹反成功 1262961 弹出 1 枚原生属性痕。
// 2. 纯粹元素 (1262928) & 魔女契约 (1262917): ResolveHitObserver + NetSetResidue (0x4E56CC) + CocktailAbsorb (0x413BE9) 追踪敌方属性痕归属，过滤未结契队友干扰（保留队友受击痕）；双人自动结契／三人技艺结契，收结契痕双方专注 +8 并为结契队友武器附魔 8s（P2P type 12 同步）。
// 3. 留痕 (1262903) / 满溢元素 (1262916) / 元素之境 (1262919) / 赐福生痕 (1262925): CocktailClear (0x413C56) 与原生三槽 [cocktailMod+0x10..0x12] 直接读写，保持原生三球 HUD 与最新属性痕 (1262944..1262947) 实时同步；赐福生痕精确返还 20% 专注。
// 4. 深红烙印 (7034301): Soulblood Song 回复钩子 (0x43E373/8F/CC) 对延长烙印 (706101 / 1263629) 统一放大全队回血与回蓝 +25%。
// 5. 鲜血咏唱 (1262936): SpellFP 检查 (0x6D15B1 + 7 HUD sites) 与扣蓝 (0x384A86 / 0x48F633) 转为消耗 3 倍血量代替专注、AddStamina 尾跳 (0x4261D6) 把扣精力换成等量扣血（均保底 1 HP），血量低于 35% 自动结束；选了此节点自己的鲜血烙印恢复 -90%。
// 6. 苦修 (1262929) & 血棘爆发 (1262930): SpEffectMpTick (0x3DAE81) 降低异常专注损失 -20%（血棘爆发触发发狂时完全免除扣蓝）；每帧扫描本机玩家异常 stateInfo (6/260/2/5/437/436) 触发 6m 血棘波（CD 12s，不挂烙印）与四色异变。
namespace mirror_return {
inline bool DeferOrb(UP, std::uint64_t, const player_clone::Step&, const sinner_native::Position&, const sinner_native::Position&) noexcept;
}
namespace recluse_tree {
namespace SN = sinner_native;
namespace C = sinner_invasion::coop;

// ---- Node markers (matching reg/make_ops.py & Abyss trees.py) ----
inline constexpr U32 kNodeFeather = 1262901u;
inline constexpr U32 kNodeEcho = 1262903u;
inline constexpr U32 kNodeChase = 1262904u;
inline constexpr U32 kNodeRevive = 1262912u;
inline constexpr U32 kNodeOverflow = 1262916u;
inline constexpr U32 kNodePact = 1262917u;
inline constexpr U32 kNodeCorrupt = 1262922u;
inline constexpr U32 kNodePhantom = 1262923u;
inline constexpr U32 kNodeBless = 1262925u;
inline constexpr U32 kNodeMirror = 1262927u;
inline constexpr U32 kNodePure = 1262928u;
inline constexpr U32 kNodeAgony = 1262929u;
inline constexpr U32 kNodeBrush = 1262932u;
inline constexpr U32 kBrushCommit = 1262933u, kBrushFx = 1262995u, kBrushRecovery = 1262996u;
inline constexpr U32 kBrushBits[] = {1262935u,1262937u,1262938u,1262939u,1262942u};
inline constexpr U32 kNodeThorn = 1262930u;
inline constexpr U32 kNodeReap = 1262934u;
inline constexpr U32 kNodeBloodChant = 1262936u;
inline constexpr U32 kNodeMirrorBurst = 1262905u;   // 碎镜余波 (魔女的水镜之下)
inline constexpr U32 kNodeStill = 1263875u;         // 止水 (free, 魔女的水镜之下): a mirror trigger casts no Magic Cocktail
inline constexpr U32 kNodeBrand = 7034301u;

// ---- Signals & runtime rows ----
inline constexpr U32 kLatestElemBase = 1262943u;    // +1..+4 => 1262944..1262947 (Magic/Fire/Lightning/Holy)
inline constexpr U32 kSpellHitWatch = 1262950u;
inline constexpr U32 kSpellHitPulse = 1262951u;
inline constexpr U32 kPhantomClearSig = 1262952u;
inline constexpr U32 kCocktailTagAllySig = 1262953u;
inline constexpr U32 kMirrorWin = 1262960u;
inline constexpr U32 kMirrorSuccess = 1262961u;
inline constexpr U32 kMirrorUltGauge = 1262962u;
inline constexpr U32 kMirrorFpGain = 1262963u;
inline constexpr U32 kMirrorGrace = 1262964u;
inline constexpr U32 kPactBindReq = 1262965u;
inline constexpr U32 kAbsorbFromAllySig = 1262966u;
inline constexpr U32 kBrandKillSig = 1262967u;
inline constexpr U32 kOverflowFillSig = 1262968u;
inline constexpr U32 kVowRefundSig = 1262969u;
inline constexpr U32 kAbsorbFromEnemySig = 1262970u;
inline constexpr U32 kPushElemBase = 1262970u;      // +1..+4 => 1262971..1262974
inline constexpr U32 kPactVfxPulse = 1262975u;
inline constexpr U32 kOverflowRefillSig = 1262976u;

inline constexpr U32 kFeatherStackBuff = 1263501u;  // spCategory=10, dex+15, iconId=20207 (1..4 copies)
inline constexpr U32 kFeatherAdd1Sig = 1263502u;
inline constexpr U32 kFeatherAdd2Sig = 1263503u;
inline constexpr U32 kFeatherRefreshSig = 1263504u;
inline constexpr U32 kFeatherSkillSig = 1263523u;  // local dispatch, never a spell cast
inline constexpr U32 kChaseCostBuff = 1263505u;
inline constexpr U32 kChaseFireMag = 1263510u;
inline constexpr U32 kChaseFireFire = 1263511u;
inline constexpr U32 kChaseFireThun = 1263512u;
inline constexpr U32 kChaseFireHoly = 1263513u;

inline constexpr U32 kPactFp = 1263520u;
inline constexpr U32 kPactEnchantBase = 1263524u;   // +1..+4 => 1263525..1263528
inline constexpr U32 kMirrorBurstFire = 1263536u;
// 碎镜余波: 水镜回报弹出的原生槽 (1 魔 2 火 3 雷 4 圣) -> 腰腹 4m 属性爆炸; 雷/圣/火另发 4m 我方脉冲;
// 爆炸命中 (Atk 1263510..13) 的敌人由 OnDamageAfter 挂上同属性痕
inline constexpr std::array<U32, 4> kMirrorElemBurst{1263507u, 1263508u, 1263509u, 1263514u};
inline constexpr U32 kMirrorBurstStaminaPulse = 1263515u;   // 我方精力恢复 +20 8 秒 (1263521)
inline constexpr U32 kMirrorBurstStaminaBuff = 1263521u;    // 碎镜余波 雷 我方精力恢复增益行
inline constexpr U32 kMirrorBurstHealPulse = 1263518u;      // 我方回血 15% (1263522)
inline constexpr U32 kMirrorBurstCleansePulse = 1263529u;   // 火: 4m 我方净化异常 (1263530)
inline constexpr U32 kMirrorBurstAtk0 = 1263510u;           // +0..+3 = 魔火雷圣
inline constexpr U32 kReviveDualHeal = 1263609u;    // 双方清异常 + 12% 回血 + +10 专注

// 污浊混成 per-cocktail frequency-tuned status buildup SpEffects (Low / Med / High)
inline constexpr U32 kCorruptFrostLow = 1263612u;
inline constexpr U32 kCorruptBleedLow = 1263613u;
inline constexpr U32 kCorruptDeathLow = 1263614u;
inline constexpr U32 kCorruptPoisonLow = 1263615u;
inline constexpr U32 kCorruptFrostMed = 1263631u;
inline constexpr U32 kCorruptBleedMed = 1263632u;
inline constexpr U32 kCorruptDeathMed = 1263633u;
inline constexpr U32 kCorruptPoisonMed = 1263634u;
inline constexpr U32 kCorruptFrostHigh = 1263636u;
inline constexpr U32 kCorruptBleedHigh = 1263637u;
inline constexpr U32 kCorruptDeathHigh = 1263638u;
inline constexpr U32 kCorruptPoisonHigh = 1263639u;

inline constexpr U32 kBrandLongUlt = 706101u;
inline constexpr U32 kAgonyRequest = 1263627u, kAgonyLongRequest = 1263630u;
inline constexpr U32 kBrandAgony = 1263628u;
inline constexpr U32 kBrandLongAgony = 1263629u;
inline constexpr U32 kBloodChantBuff = 1263669u;

inline constexpr int kBloodChantEndPct = 35;
inline constexpr int kBloodChantHpPerFp = 3;
inline constexpr int kBloodChantHpPerStamina = 2;   // 精力不够的部分 x2 扣血
inline constexpr int kBloodChantStaminaFloor = 1;   // 先扣到剩 1 点精力（0 精力时原生不让行动）
inline constexpr float kBloodChantBrandMult = 0.1f;
inline constexpr float kBrandEnhancedMult = 1.25f;
//连咏 (选)
inline constexpr std::uint64_t kFeatherIdleMs = 3000u;
inline constexpr std::uint64_t kFeatherSkillCdMs = 3000u;
inline constexpr std::uint64_t kFeatherDecayStepMs = 2000u;
inline constexpr U32 kThornWaveFire = 1263675u;
inline constexpr U32 kThornImpaleFire = 1263680u;
inline constexpr U32 kThornFrostBuff = 1263681u;
inline constexpr U32 kThornPoisonBuff = 1263682u;
inline constexpr U32 kThornMadFp = 1263683u;

// ---- True c0000 player-appearance clone (◆魔女幻步 1262923, PlayerClone.h) ----
inline constexpr U32 kCloneNpcParam = 1263500u;
inline constexpr U32 kCloneThinkParam = 1263500u;
inline constexpr U32 kCloneProtectSp = 1263641u;
inline constexpr U32 kCloneCastFallback = 906560100u; // a906_560100 (a526_045010 clean cast)
inline constexpr U32 kCloneCastFallback2 = 526045010u;
inline constexpr player_clone::Kit kCloneKit{
    kCloneNpcParam, kCloneThinkParam,
    kCloneProtectSp,
    295000u,    // PhantomParam 200 translucent spirit look
    295190u,    // vfx 57050 camouflage (invisible while parked)
    20109900u,  // Revenant summon mist 461301
    20109901u,  // Revenant recall mist 461311 -> 295130..295139 -> 295190
    295130u, 295139u,
    50600u,
    kCloneCastFallback, kCloneCastFallback2,
    1750u,
    150u,                                // fade 0.15 s after the last hit
    player_clone::kSourceTechnique,      // cocktail bullets carry the technique weapon's attack power
    "RECLUSE", 0, 0.f, mirror_return::DeferOrb};
// 虚拟混合魔法 (HKS EldenNRRecluseFireCocktail): SpEffect 1263646+i is only a signal; Core casts Magic kVirtualCocktailMagic[i]
// slot 0 from the player's dmy 95 with the technique weapon as the source, i.e. the native cocktail's own shot.
inline constexpr U32 kVirtualCocktailSig0 = 1263646u;
inline constexpr int kVirtualCocktailN = 13;
inline constexpr std::array<U32, kVirtualCocktailN> kVirtualCocktailMagic{
    8000u, 8001u, 8002u, 8010u, 8011u, 8012u, 8013u, 8014u, 8015u, 8020u, 8021u, 8022u, 8023u};
inline constexpr int kVirtualCocktailDmy = 95;
inline constexpr std::uint64_t kCloneLookBackMs = 80u;   // stand and face where the player was just before the evade

// 14 cocktail casts (kind = index; native animation 5XX045010 -> a906_5600(80+kind) without its own bullets/effects).
// Times (ms) and dmys are the native events: CastHighlightedMagic source 3 = technique weapon (5000 + dmy).
// spell shots go through the native magic shot (Magic id + refId slot = TAE Type 64 byte 8), so the hits carry
//the cocktail's Magic tags (16/136) like a real cast (BehaviorParam shots lacked them).
// The two native melee-type hits (火雷 dash 81110, 魔雷 blade 81310: Magic refCategory 0) are private bullets cast
// from private Magic rows (copies of 8011/8013, refId1 -> bullet); Type 2 judges 7000003xx stay BehaviorParam shots.
inline constexpr U32 kCloneMagicDashFireball = 1263590u;   // Magic = 8011, refId1 -> bullet 1263586 (atk 81110)
inline constexpr U32 kCloneMagicBladeSlash = 1263591u;     // Magic = 8013, refId1 -> bullet 1263587 (atk 81310)
// native 魔火圣 is a continuous cast (a536 Type 64 FireContinuously over
// 1.433..3.733 s: one 3-bullet fan every Bullet.shootInterval 0.3 s, ~8 volleys per slot) and its bullets
// follow the shooter's dmy (FollowType 4 + isSyncBulletCulcDumypolyPos), i.e. the player, not the clone. The clone casts a
// private copy of 8021 whose refId1/2 are the same bullets without following (1263588/1263589), every 0.3 s.
inline constexpr U32 kCloneMagicHolyFlame = 1263592u;     // Magic = 8021, refId1/2 -> bullets 1263588/1263589 (no follow)
//GF's 元素超载 only knows the native cocktail bullets, and the
// clone's 魔火圣 shoots private no-follow copies, so a clone breath stayed the native 3-way fan. With 元素超载 the clone casts
// a private Magic whose slots are no-follow copies of GF's ring rows (1263650/1263651 = 9795030/9795031 with FollowType 0),
// GF's x0.7 partner Cold Storm (9795064 root, 9795065 field; GF still enlarges them for 7A) and a no-follow copy of its
// storm carrier (1263652 = 9795026: four more fields 1.333 s apart where the clone stood). No ring guard: the player
// is not the one breathing. 7A ring sizes are not covered, like the clone's plain breath.
inline constexpr U32 kOverloadCard = 8972243u;              // 【隐士】元素超载 (RecluseLatent.h kCardOverload)
inline constexpr U32 kCloneMagicHolyFlameOverload = 1263593u;   // Magic = 1263592, refId1..5 -> 1263650/1263651/9795064/9795065/1263652
namespace PC = player_clone;
inline constexpr U8 B_ = PC::kStepBullet, S_ = PC::kStepEffect, M_ = PC::kStepMagic;
inline constexpr std::array<PC::Script, 14> kPhantomScripts{{
    /* 0 纯火   */ {906560080u, 1867, 1, {{1133, M_, 5001, 8000u, 0, 0}}},
    /* 1 纯魔   */ {906560081u, 1433, 1, {{967, M_, 5002, 8001u, 0, 0}}},
    /* 2 纯雷   */ {906560082u, 1367, 2, {{1100, M_, 5900, 8002u, 0, 0}, {1100, S_, -1, 1800200u, 0}}},
    /* 3 纯圣   */ {906560083u, 1033, 2, {{567, S_, -1, 1800300u, 0}, {567, S_, -1, 7034204u, 0}}},
    /* 4 魔火   */ {906560084u, 1967, 2, {{1167, M_, 5001, 8010u, 0, 0}, {1167, M_, 5001, 8010u, 0, 1}}},
    /* 5 火雷   */ {906560085u, 2000, 2, {{600, M_, 5085, kCloneMagicDashFireball, 0, 0}, {1367, M_, 5900, 8011u, 0, 0}}},
    /* 6 火圣   */ {906560086u, 2500, 4, {{1233, M_, 5001, 8012u, 0, 0}, {1233, M_, 5001, 8012u, 0, 1},
                                        {1233, M_, 5001, 8012u, 0, 2}, {1233, B_, 5001, 700000301u, 0}}},
    /* 7 魔雷   */ {906560087u, 1467, 2, {{533, M_, 5080, 8013u, 0, 0}, {533, M_, 5001, kCloneMagicBladeSlash, 1.2f, 0}}},
    /* 8 魔圣   */ {906560088u, 2500, 2, {{1233, M_, 5085, 8014u, 0, 0}, {1233, B_, 5085, 700000302u, 0}}},
    /* 9 雷圣   */ {906560089u, 2333, 2, {{933, S_, -1, 1801500u, 0}, {933, S_, -1, 7034207u, 0}}},
    /* 10 魔火雷 */ {906560090u, 3833, 2, {{1100, M_, 5845, 8020u, 0, 0}, {333, M_, 5007, 8020u, 0, 1}}},   // + 元素超载 probe
    /* 11 魔火圣 */ {906560091u, 4433, 16, {{1433, M_, 5007, kCloneMagicHolyFlame, 0, 0}, {1433, M_, 5007, kCloneMagicHolyFlame, 0, 1},
                                          {1733, M_, 5007, kCloneMagicHolyFlame, 0, 0}, {1733, M_, 5007, kCloneMagicHolyFlame, 0, 1},
                                          {2033, M_, 5007, kCloneMagicHolyFlame, 0, 0}, {2033, M_, 5007, kCloneMagicHolyFlame, 0, 1},
                                          {2333, M_, 5007, kCloneMagicHolyFlame, 0, 0}, {2333, M_, 5007, kCloneMagicHolyFlame, 0, 1},
                                          {2633, M_, 5007, kCloneMagicHolyFlame, 0, 0}, {2633, M_, 5007, kCloneMagicHolyFlame, 0, 1},
                                          {2933, M_, 5007, kCloneMagicHolyFlame, 0, 0}, {2933, M_, 5007, kCloneMagicHolyFlame, 0, 1},
                                          {3233, M_, 5007, kCloneMagicHolyFlame, 0, 0}, {3233, M_, 5007, kCloneMagicHolyFlame, 0, 1},
                                          {3533, M_, 5007, kCloneMagicHolyFlame, 0, 0}, {3533, M_, 5007, kCloneMagicHolyFlame, 0, 1}}},
    /* 12 火雷圣 */ {906560092u, 2533, 1, {{500, M_, 5007, 8022u, 0, 0}}},
    /* 13 魔雷圣 */ {906560093u, 7667, 11, {{1100, M_, 5250, 8023u, 0, 0},
                                          {1233, M_, 5250, 8023u, 0, 1}, {2567, M_, 5250, 8023u, 0, 1},
                                          {3900, M_, 250, 8023u, 0, 1}, {5233, M_, 250, 8023u, 0, 1}, {6567, M_, 250, 8023u, 0, 1},
                                          {1267, B_, 5007, 700000303u, 0}, {2600, B_, 5007, 700000303u, 0}, {3933, B_, 5007, 700000303u, 0},
                                          {5267, B_, 5007, 700000303u, 0}, {6600, B_, 5007, 700000303u, 0}}},
}};
inline constexpr bool PhantomScriptsFit() noexcept {
    for (std::size_t k = 0; k < kPhantomScripts.size(); ++k) {
        const auto& s = kPhantomScripts[k];
        if (s.action != 906560080u + k || s.stepN < 1 || s.stepN > PC::kMaxSteps) return false;
        for (int i = 0; i < s.stepN; ++i) {
            const auto& st = s.steps[i];
            if (st.ms > s.fadeAtMs || !st.id || (st.kind != B_ && st.kind != S_ && st.kind != M_) ||
                ((st.kind == B_ || st.kind == M_) && st.dmy < 0) || (st.kind == M_ && st.slot > 9)) return false;
        }
    }
    return true;
}
static_assert(PhantomScriptsFit(), "phantom scripts: action ids, step counts, times before the fade");
// 魔火圣 with 元素超载 (same action and timing as kPhantomScripts[11]; storm parts at the first volley).
inline constexpr PC::Script kPhantomHolyFlameOverload{906560091u, 4433, 19, {
    {1433, M_, 5007, kCloneMagicHolyFlameOverload, 0, 0}, {1433, M_, 5007, kCloneMagicHolyFlameOverload, 0, 1},
    {1733, M_, 5007, kCloneMagicHolyFlameOverload, 0, 0}, {1733, M_, 5007, kCloneMagicHolyFlameOverload, 0, 1},
    {2033, M_, 5007, kCloneMagicHolyFlameOverload, 0, 0}, {2033, M_, 5007, kCloneMagicHolyFlameOverload, 0, 1},
    {2333, M_, 5007, kCloneMagicHolyFlameOverload, 0, 0}, {2333, M_, 5007, kCloneMagicHolyFlameOverload, 0, 1},
    {2633, M_, 5007, kCloneMagicHolyFlameOverload, 0, 0}, {2633, M_, 5007, kCloneMagicHolyFlameOverload, 0, 1},
    {2933, M_, 5007, kCloneMagicHolyFlameOverload, 0, 0}, {2933, M_, 5007, kCloneMagicHolyFlameOverload, 0, 1},
    {3233, M_, 5007, kCloneMagicHolyFlameOverload, 0, 0}, {3233, M_, 5007, kCloneMagicHolyFlameOverload, 0, 1},
    {3533, M_, 5007, kCloneMagicHolyFlameOverload, 0, 0}, {3533, M_, 5007, kCloneMagicHolyFlameOverload, 0, 1},
    {1433, M_, 5007, kCloneMagicHolyFlameOverload, 0, 2}, {1433, M_, 5007, kCloneMagicHolyFlameOverload, 0, 3},
    {1433, M_, 5007, kCloneMagicHolyFlameOverload, 0, 4}}};
inline bool HasActiveEffect(UP chr, U32 id) noexcept;
inline const PC::Script* PhantomScriptFor(U8 kind, UP player) noexcept {
    if (kind >= kPhantomScripts.size()) return nullptr;
    if (kind == 11 && HasActiveEffect(player, kOverloadCard)) return &kPhantomHolyFlameOverload;
    return &kPhantomScripts[kind];
}

// TAE 1009 consumes the three slots at the first release, not
// at the end of the action. The 8020 probe is earlier than the release.
// Rebase only the remaining events, leaving the immutable full scripts alone.
inline PC::Script RemainingCast(const PC::Script& sc, U32 elapsed) noexcept {
    PC::Script tail{};
    tail.action = sc.action;
    tail.fadeAtMs = sc.fadeAtMs;  // FadeAtMs uses the last remaining event + the kit's normal tail.
    for (int i = 0; i < sc.stepN; ++i) {
        if (sc.steps[i].ms <= elapsed) continue;
        auto& next = tail.steps[tail.stepN++];
        next = sc.steps[i];
        next.ms = static_cast<std::uint16_t>(next.ms - elapsed);
    }
    return tail;
}
inline PC::Script g_localTail{};

inline constexpr U8 kPeerMsgType = 12u;
inline constexpr U8 kSubPactReward = 1u;
inline constexpr U8 kSubResidueHit = 2u;
inline constexpr U8 kSubReviveDualHeal = 3u;
inline constexpr U8 kSubApplyAllyResidue = 4u;
inline constexpr U8 kSubPhantomCast = 5u;

// ---- Hook RVAs & exact original bytes (NR 9545e873) ----
struct CallSite { UP rva; std::array<U8, 5> bytes; };
inline constexpr std::array<CallSite, 6> kEnhancedPredSites{{
    {0x4317A5u, {0xE8, 0xD6, 0x24, 0xFA, 0xFF}},
    {0x431A73u, {0xE8, 0x08, 0x22, 0xFA, 0xFF}},
    {0x437304u, {0xE8, 0x77, 0xC9, 0xF9, 0xFF}},
    {0x438763u, {0xE8, 0x18, 0xB5, 0xF9, 0xFF}},
    {0x43D337u, {0xE8, 0x44, 0x69, 0xF9, 0xFF}},
    {0x43D4D3u, {0xE8, 0xA8, 0x67, 0xF9, 0xFF}},
}};
inline constexpr CallSite kDeletePassSite{0x43CBB6u, {0xE8, 0x75, 0x81, 0x0C, 0x00}};
inline constexpr CallSite kBrandHasSiSite{0x43E373u, {0xE8, 0xA8, 0xAA, 0x0C, 0x00}};
inline constexpr std::array<CallSite, 2> kBrandGetPcpSites{{
    {0x43E38Fu, {0xE8, 0xBC, 0x32, 0xA4, 0x00}},
    {0x43E3CCu, {0xE8, 0x7F, 0x32, 0xA4, 0x00}},
}};
inline constexpr std::array<CallSite, 8> kFpCheckSites{{
    {0x6D15B1u, {0xE8, 0x0A, 0x49, 0xFF, 0xFF}},
    {0x7CCC16u, {0xE8, 0xA5, 0x92, 0xEF, 0xFF}},
    {0x7CCC46u, {0xE8, 0x75, 0x92, 0xEF, 0xFF}},
    {0x7CD2D1u, {0xE8, 0xEA, 0x8B, 0xEF, 0xFF}},
    {0x7CD306u, {0xE8, 0xB5, 0x8B, 0xEF, 0xFF}},
    {0x7CD8F1u, {0xE8, 0xCA, 0x85, 0xEF, 0xFF}},
    {0x7CDA78u, {0xE8, 0x43, 0x84, 0xEF, 0xFF}},
    {0x7CDC2Eu, {0xE8, 0x8D, 0x82, 0xEF, 0xFF}},
}};
inline constexpr std::array<CallSite, 2> kSpellAddFpSites{{
    {0x384A86u, {0xE8, 0x35, 0x17, 0x0A, 0x00}},
    {0x48F633u, {0xE8, 0x88, 0x6B, 0xF9, 0xFF}},
}};
inline constexpr CallSite kSpMpTickSite{0x3DAE81u, {0xE8, 0xDA, 0xC5, 0x12, 0x00}};
inline constexpr CallSite kCocktailAbsorbSite{0x413BE9u, {0xE8, 0x92, 0x78, 0x04, 0x00}};
inline constexpr CallSite kCocktailClearSite{0x413C56u, {0xE8, 0xA5, 0x8A, 0x04, 0x00}};
inline constexpr UP kNetSetResidueRva = 0x4E56CCu;
inline constexpr std::array<U8, 6> kNetSetResidueBytes{0xFF, 0x90, 0x88, 0x01, 0x00, 0x00};
// 0x430180 maps [r13+0x4F] 10..13 to 1..4 and calls victim vt+0x188.
// ApplyDamage, replay and network share the same hit record. +0x10 is the victim. 0x4304CC..528 resolves
// the attacker at +0x18 (chr+0x78) with 0x519140. Core's chr+8 handles use a different resolver (0x518F30).
inline constexpr UP kApplyHitSite = 0x4398CAu;
inline constexpr UP kHitChrRva = 0x519140u;
inline constexpr std::array<U8, 14> kHitChrBytes{0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x54,0x24,0x10,0x56,0x57,0x41,0x56};
// 0x430180: mov rax,rsp ... lea rbp,[rax-0x228]. The relay reads the return address of this frame.
inline constexpr std::array<U8, 25> kHitFrameBytes{
    0x48,0x8B,0xC4,0x48,0x89,0x58,0x18,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x8D,0xA8,0xD8,0xFD,0xFF,0xFF};
inline constexpr UP kDmgResidueRva = 0x430EE4u;
inline constexpr std::array<U8, 7> kDmgResidueBytes{0x41, 0xFF, 0x90, 0x88, 0x01, 0x00, 0x00};
inline constexpr std::array<U8, 6> kDmgResidueBefore{0x4C, 0x8B, 0x00, 0x48, 0x8B, 0xC8};   // 0x430EDE mov r8,[rax] ; mov rcx,rax

inline constexpr std::array<U8, 16> kFnEnhancedPredBytes{0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0x01, 0x48, 0x8B, 0xD9, 0xFF, 0x90, 0x78, 0x01};
inline constexpr std::array<U8, 16> kFnDeletePassBytes{0x0F, 0x57, 0xC0, 0x0F, 0x2F, 0xC8, 0x0F, 0x86, 0xBB, 0x00, 0x00, 0x00, 0x48, 0x8B, 0x51, 0x08};
inline constexpr std::array<U8, 16> kFnHasStateInfoBytes{0x44, 0x0F, 0xB7, 0xD2, 0x4C, 0x8B, 0xD9, 0x66, 0x45, 0x85, 0xD2, 0x48, 0xB8, 0x89, 0x88, 0x88};
inline constexpr std::array<U8, 16> kFnGetPcpBytes{0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0xF9, 0x33, 0xDB, 0x48};
inline constexpr std::array<U8, 16> kFnGetSpellFpBytes{0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48};
inline constexpr std::array<U8, 16> kFnAddHpBytes{0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57};
// AddStamina 0x4261D0 = add edx,[rcx+0x15C]; jmp SetStamina 0x427F00 (rcx dataMod, edx new value, r8b flag)
inline constexpr UP kAddStaminaJmpRva = 0x4261D6u;
inline constexpr std::array<U8, 11> kFnAddStaminaBytes{0x03, 0x91, 0x5C, 0x01, 0x00, 0x00, 0xE9, 0x25, 0x1D, 0x00, 0x00};
inline constexpr std::array<U8, 16> kFnSetStaminaBytes{0x48, 0x89, 0x5C, 0x24, 0x08, 0x89, 0x54, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x8B, 0xFA};
inline constexpr std::array<U8, 16> kFnAddFpBytes{0x03, 0x91, 0x50, 0x01, 0x00, 0x00, 0xE9, 0x85, 0x1C, 0x00, 0x00, 0x90, 0x7F, 0xC9, 0xA6, 0x59};
inline constexpr std::array<U8, 16> kFnSpMpTickBytes{0x4C, 0x8B, 0xDC, 0x53, 0x56, 0x57, 0x48, 0x81, 0xEC, 0xC0, 0x00, 0x00, 0x00, 0x48, 0x8B, 0x59};
inline constexpr std::array<U8, 16> kFnAbsorbBytes{0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C, 0x24, 0x18, 0x48, 0x89, 0x74, 0x24, 0x20, 0x57};
inline constexpr std::array<U8, 16> kFnClearBytes{0x66, 0xC7, 0x41, 0x10, 0x00, 0x00, 0xC6, 0x41, 0x12, 0x00, 0xC3, 0x90, 0x80, 0x48, 0xFF, 0xC0};

// ---- Function pointer types ----
struct ParamView { UP row{}; };
using EnhancedPredFn = bool(__fastcall*)(void*);
using DeletePassFn = void(__fastcall*)(void*, float, U8, U8, U8);
using HasStateInfoFn = bool(__fastcall*)(void*, int);
using GetPcpFn = ParamView*(__fastcall*)(ParamView*);
using GetSpellFpFn = int(__fastcall*)(void*, void*, U8);
using AddHpFn = void(__fastcall*)(void*, int, U32, U32, float, float, U8);
using AddFpFn = void(__fastcall*)(void*, int);
using SpMpTickFn = void(__fastcall*)(void*, int, int*);
using AbsorbFn = U8(__fastcall*)(void*);
using ClearFn = void(__fastcall*)(void*);
using SetResidueFn = void(__fastcall*)(void*, U8);
using SetStaminaFn = void(__fastcall*)(void*, int, U8);

inline EnhancedPredFn origEnhancedPred{};
inline DeletePassFn origDeletePass{};
inline HasStateInfoFn origHasStateInfo{};
inline GetPcpFn origGetPcp{};
inline GetSpellFpFn origGetSpellFp{};
inline AddHpFn origAddHp{};
inline AddFpFn origAddFp{};
inline SpMpTickFn origSpMpTick{};
inline AbsorbFn origAbsorb{};
inline ClearFn origClear{};
inline SetStaminaFn origSetStamina{};

inline std::atomic<bool> hooksReady{false};

// ---- P2P messages (RelicPeers channel 19825, type 12) ----
#pragma pack(push, 1)
struct PeerMsg {
    relic_sys::peers::Head h;
    U8 sub;
    U8 elem;
    U8 pad[2];
    std::uint64_t targetSteam;
    std::uint64_t enemyHandle;
};
#pragma pack(pop)
static_assert(sizeof(PeerMsg) == 48);

// ---- Enemy residue ownership tracking (纯粹元素 + 魔女契约) ----
enum class ResOwner : U8 { Unknown = 0, Self = 1, Pact = 2, Other = 3 };
struct ResEntry {
    std::uint64_t handle{};
    U8 elem{};
    ResOwner owner{ResOwner::Unknown};
    std::uint64_t atMs{};
};
inline constexpr std::size_t kResCap = 64;
inline SRWLOCK g_resLock = SRWLOCK_INIT;
inline std::array<ResEntry, kResCap> g_resTable{};

inline void RecordEnemyResidue(std::uint64_t handle, U8 elem, ResOwner owner, std::uint64_t now) noexcept {
    if (!handle) return;
    AcquireSRWLockExclusive(&g_resLock);
    std::size_t slot = kResCap, oldest = 0;
    std::uint64_t oldestAt = ~std::uint64_t{0};
    for (std::size_t i = 0; i < kResCap; ++i) {
        if (g_resTable[i].handle == handle) { slot = i; break; }
        if (!g_resTable[i].handle && slot == kResCap) slot = i;
        if (g_resTable[i].atMs < oldestAt) { oldestAt = g_resTable[i].atMs; oldest = i; }
    }
    if (slot == kResCap) slot = oldest;
    g_resTable[slot] = {handle, elem, owner, now};
    ReleaseSRWLockExclusive(&g_resLock);
}

inline ResEntry LookupEnemyResidue(std::uint64_t handle) noexcept {
    ResEntry out{};
    if (!handle) return out;
    AcquireSRWLockShared(&g_resLock);
    for (const auto& e : g_resTable) {
        if (e.handle == handle) { out = e; break; }
    }
    ReleaseSRWLockShared(&g_resLock);
    return out;
}

inline void ClearEnemyResidue(std::uint64_t handle) noexcept {
    if (!handle) return;
    AcquireSRWLockExclusive(&g_resLock);
    for (auto& e : g_resTable) if (e.handle == handle) e = {};
    ReleaseSRWLockExclusive(&g_resLock);
}

//  纯粹元素＋魔女契约 (3+ party): the enemy owner's chr sync packet (0x4E56CC) often brings the bound teammate's residue before
// that teammate's kSubResidueHit says whose it is, so the filter dropped it for good. Dropped marks wait here kHeldResMs; the
// bound teammate's message for the same enemy + element puts it on (PeerTake).
struct HeldResidue { std::uint64_t handle{}; U8 elem{}; std::uint64_t atMs{}; };
inline constexpr std::size_t kHeldResCap = 16;
inline constexpr std::uint64_t kHeldResMs = 1500u;
inline std::array<HeldResidue, kHeldResCap> g_heldRes{};

inline void HoldFilteredResidue(std::uint64_t handle, U8 elem, std::uint64_t now) noexcept {
    if (!handle || elem < 1u || elem > 4u) return;
    AcquireSRWLockExclusive(&g_resLock);
    std::size_t slot = 0;
    for (std::size_t i = 0; i < kHeldResCap; ++i) {
        if (g_heldRes[i].handle == handle) { slot = i; break; }
        if (g_heldRes[i].atMs < g_heldRes[slot].atMs) slot = i;
    }
    g_heldRes[slot] = {handle, elem, now};
    ReleaseSRWLockExclusive(&g_resLock);
}

inline bool TakeHeldResidue(std::uint64_t handle, U8 elem, std::uint64_t now) noexcept {
    if (!handle) return false;
    bool hit = false;
    AcquireSRWLockExclusive(&g_resLock);
    for (auto& h : g_heldRes) {
        if (h.handle != handle) continue;
        hit = h.elem == elem && now >= h.atMs && now - h.atMs <= kHeldResMs;
        h = {};
        break;
    }
    ReleaseSRWLockExclusive(&g_resLock);
    return hit;
}

//  diagnostics for 纯粹元素 / 魔女契约 (co-op only; nothing was logged on these paths). Each kind is capped.
struct DiagCaps { std::atomic<U32> net{}, hit{}, hitSelf{}, peer{}, absorb{}, pact{}, scan{}, dmg{}, dmgSelf{}; };
inline DiagCaps g_diag{};
inline bool DiagOk(std::atomic<U32>& c, U32 cap) noexcept { return c.fetch_add(1, std::memory_order_relaxed) < cap; }

// ---- Outbox for P2P sends (drained by PeerTick on RelicPeers cadence) ----
struct OutPkt { U8 sub{}, elem{}; std::uint64_t targetSteam{}, enemyHandle{}; };
inline SRWLOCK g_pktLock = SRWLOCK_INIT;
inline std::array<OutPkt, 24> g_outPkts{};
inline U32 g_outPktN{};
inline U32 g_peerSeq{};

inline void QueuePkt(U8 sub, U8 elem, std::uint64_t targetSteam, std::uint64_t enemyHandle) noexcept {
    AcquireSRWLockExclusive(&g_pktLock);
    if (g_outPktN < g_outPkts.size()) g_outPkts[g_outPktN++] = {sub, elem, targetSteam, enemyHandle};
    ReleaseSRWLockExclusive(&g_pktLock);
}

// ---- Runtime state (game thread) ----
struct State {
    UP boundPlayer{};
    int boundHero{-1};
    UP pactActor{};
    std::uint64_t pactHandle{};
    std::uint64_t pactSteam{};
    U32 lastTeammateCount{};
    std::uint64_t lastPactScanMs{};
    U8 lastClearedCombo[3]{1, 2, 3};
    std::uint64_t cocktailCommitMs{};
    std::uint64_t agonyTarget{};
    UP agonyWorld{};
    U8 lastCocktailTagElem{4};
    U8 latestElemShown{};
    bool prevMirrorSuccess{};
    bool prevOverflowFill{};
    bool prevOverflowRefill{};
    bool prevPhantomClear{};
    std::uint64_t mirrorCocktailAt{};
    std::uint16_t prevVirtualCocktail{};   // bit i = signal 1263646+i seen last tick
    bool prevCocktailTagAlly{};
    bool prevVowRefund{};
    bool prevPactBind{};
    bool prevBrush{};
    bool prevPush[4]{};
    // 连咏 Core-synced spCategory=10 HUD stack manager + 元素追击 on-hit CD
    int featherStacks{};
    std::uint64_t featherUntilMs{};      // next decay at 3/5/7/9 s after cast, accepted skill or residue
    bool prevFeatherAdd1{};
    bool prevFeatherAdd2{};
    bool prevFeatherRefresh{};
    bool prevFeatherSkill{};
    std::uint64_t featherSkillReadyMs{};
    bool prevSpellHitPulse{};
    std::uint64_t chaseCdUntil{};
    U8 chaseCocktailElem{};   // 混合魔法施放 (原生清槽) 时的末枚属性, 下一 Tick 发追击
    std::uint64_t mirrorRewardCdUntil{};
    U32 mirrorBurstHitLogs{};
    U8 mirrorAllyCheckElem{};
    std::uint64_t mirrorAllyCheckAtMs{};
    int mirrorAllyCheckHpBefore{};
    // 血棘爆发 per-frame ailment scanner (split 苦修 absorb self-bleed vs Ult/enemy ailments)
    bool prevAilment[6]{};               // 6=bleed, 260=frost, 2=poison, 5=rot, 437=madness, 436=sleep
    std::uint64_t agonySelfBleedUntilMs{};
    std::uint64_t thornWaveCdUntil{};
    std::uint64_t thornMutCdUntil[4]{};  // 0=bleed, 1=frost, 2=poison/rot, 3=madness
    std::uint64_t lastLogs{};
    U32 lastFieldTile{};
    std::uint64_t playerBoundAtMs{};
};
inline State g_st{};

// ---- True c0000 player-appearance clone pool (local preloaded + up to 2 coop peer clones; PlayerClone.h) ----
inline PC::Slot g_localClone{};
inline std::array<PC::Slot, 2> g_peerClones{};
struct PendingPeerCast { std::uint64_t steam{}; U8 kind{}; float yaw{}; U32 elapsed{}; };
inline std::array<PC::Script, g_peerClones.size()> g_peerTails{};
inline std::array<PendingPeerCast, 4> g_pendingPeerCasts{};
inline U32 g_pendingPeerCastN{};
inline PC::Trail g_playerTrail{};

// A field tile or its interior overlay can change every few steps. They share the
// same expedition, unlike m12, the arenas, or the two zones on the hub map.
struct CloneScene {
    UP world{}, player{};
    U32 map{};
    int hero{-1}, day{};
    bool nonCombat{}, toPrep{}, toHub{};
    bool Open() const noexcept {
        if (!world || !player || hero < 0 || nonCombat) return false;
        if (map == lottery::kHubMap) return true; // 9621 off: training ground
        if (toHub) return false;
        if (sinner_invasion::FieldArea(map)) return !toPrep && day > 0 && day < 3;
        return sinner_invasion::LordArea(map);
    }
    bool Changed(const CloneScene& prev) const noexcept {
        const bool field = sinner_invasion::FieldArea(map) && sinner_invasion::FieldArea(prev.map);
        return world != prev.world || player != prev.player || hero != prev.hero ||
               (map != prev.map && !field) || day != prev.day || Open() != prev.Open();
    }
};
inline CloneScene g_scene{};

inline void FlushCloneCasts() noexcept {
    g_pendingPeerCastN = 0;
    g_playerTrail.Clear();
    AcquireSRWLockExclusive(&g_pktLock);
    U32 kept = 0;
    for (U32 i = 0; i < g_outPktN; ++i)
        if (g_outPkts[i].sub != kSubPhantomCast) g_outPkts[kept++] = g_outPkts[i];
    g_outPktN = kept;
    ReleaseSRWLockExclusive(&g_pktLock);
}

inline void ApplyCloneScene(const CloneScene& next) noexcept;
inline void WatchClones(UP player) noexcept {
    CloneScene next{};
    next.world = SN::World();
    next.player = player; // zero during pointer loss / the existing 1500 ms rebind gate
    next.map = quest::HubWorldMap(); // no reward-map fallback during unload
    if (player && next.world) {
        next.hero = relic_sys::Hero();
        next.nonCombat = HasActiveEffect(player, 9621u);
        if (sinner_invasion::FieldArea(next.map)) {
            // 9052 was already set on the old m60 in the failing runs. Do not
            // wait for 7510 (the door from m12 to the lord, much later).
            next.toPrep = reward_eligibility::PhaseFlag(9052u) != 0;
            next.day = reward_eligibility::PhaseFlag(7594u) ? 3 : reward_eligibility::PhaseFlag(7593u) ? 2 :
                       reward_eligibility::PhaseFlag(7592u) ? 1 : 0;
        }
        if (sinner_invasion::StageArea(next.map))
            next.toHub = reward_eligibility::PhaseFlag(lottery::kHubFlag) != 0 || ReadRewardMap() == lottery::kHubMap;
    }
    ApplyCloneScene(next);
}

inline void ApplyCloneScene(const CloneScene& next) noexcept {
    const bool changed = next.Changed(g_scene);
    if (changed) {
        static U32 events{};
        if (events < 128u) {
            ++events;
            Log("RECLUSE_CLONE_SCENE|pid=%lu|was=%08x|map=%08x|day=%d|hero=%d|ready=%u|safe=%u|9052=%u|hub=%u|open=%u|phase=%u|peers=%u|queued=%u",
                GetCurrentProcessId(), g_scene.map, next.map, next.day, next.hero, unsigned(next.player != 0), unsigned(next.nonCombat),
                unsigned(next.toPrep), unsigned(next.toHub), unsigned(next.Open()), unsigned(g_localClone.phase),
                unsigned(g_peerClones[0].actor != 0) + unsigned(g_peerClones[1].actor != 0), g_pendingPeerCastN);
        }
        FlushCloneCasts();
        g_st.mirrorCocktailAt = 0;
        if (!next.player || next.world != g_scene.world || !sinner_invasion::FieldArea(next.map)) g_st.lastFieldTile = 0;
    }
    const auto retire = [&](PC::Slot& c) {
        if (!changed && c.phase != PC::Phase::Retiring) return;
        if (PC::Destroy(kCloneKit, c, next.world, changed ? "scene" : "retry")) c = {};
    };
    retire(g_localClone);
    for (auto& c : g_peerClones) retire(c);
    g_scene = next;
}

// ---- Safe engine readers ----
inline UP CocktailMod(UP chr) noexcept {
    if (!chr) return 0;
    __try {
        const UP mods = Read<UP>(chr + 0x1B8);
        if (!mods) return 0;
        const UP cm = Read<UP>(mods + 0x180);
        return (cm && Read<UP>(cm + 8) == chr) ? cm : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

inline U8 ReadSlot(UP cm, int idx) noexcept {
    if (!cm || idx < 0 || idx > 2) return 0;
    return Read<U8>(cm + 0x10 + static_cast<UP>(idx), 0);
}

inline void WriteSlot(UP cm, int idx, U8 val) noexcept {
    if (!cm || idx < 0 || idx > 2) return;
    __try { *reinterpret_cast<volatile U8*>(cm + 0x10 + static_cast<UP>(idx)) = val; }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
}

inline int CocktailCount(UP cm) noexcept {
    if (!cm) return 0;
    int n = 0;
    for (int i = 0; i < 3; ++i) if (ReadSlot(cm, i) != 0) ++n;
    return n;
}

inline U8 LatestCocktailElem(UP cm) noexcept {
    if (!cm) return 0;
    for (int i = 2; i >= 0; --i) {
        const U8 v = ReadSlot(cm, i);
        if (v >= 1 && v <= 4) return v;
    }
    return 0;
}

inline U8 PopOneSlot(UP cm) noexcept {
    if (!cm) return 0;
    for (int i = 2; i >= 0; --i) {
        const U8 v = ReadSlot(cm, i);
        if (v != 0) { WriteSlot(cm, i, 0); return v; }
    }
    return 0;
}

// 拂痕. 0..2 = zero-based ordinal at key-down (preserve a later append).
// If HKS had more residues than the HUD, reconcile its survivors directly:
// 3 = empty, 4..7 = singleton, 8..23 = ordered pair, low two bits first.
// Never invoke absorb, cocktail clear, chase, echo or mirror reward hooks.
inline bool BrushSlots(UP cm, U32 arg) noexcept {
    if (!cm || arg > 23u) return false;
    if (arg < 3u) {
        const U32 n = static_cast<U32>(CocktailCount(cm));
        if (arg >= n) return false;
        if (arg + 1u == n) return PopOneSlot(cm) != 0 && CocktailCount(cm) == static_cast<int>(n - 1u);
        U32 ordinal = 0;
        for (int i = 0; i < 3; ++i) {
            if (!ReadSlot(cm, i) || ordinal++ != arg) continue;
            for (int j = i; j < 2; ++j) WriteSlot(cm, j, ReadSlot(cm, j + 1));
            WriteSlot(cm, 2, 0);
            return CocktailCount(cm) == static_cast<int>(n - 1u);
        }
        return false;
    }
    const U8 first = static_cast<U8>(arg >= 4u ? 1u + (arg & 3u) : 0u);
    const U8 second = static_cast<U8>(arg >= 8u ? 1u + ((arg - 8u) >> 2) : 0u);
    WriteSlot(cm, 0, first);
    WriteSlot(cm, 1, second);
    WriteSlot(cm, 2, 0);
    return ReadSlot(cm, 0) == first && ReadSlot(cm, 1) == second && !ReadSlot(cm, 2);
}
template<class Apply>
inline bool BrushAndRecover(UP player, UP cm, U32 arg, Apply apply) noexcept {
    if (!player || !BrushSlots(cm, arg)) return false;
    apply(player, kBrushFx, "recluse_brush");
    apply(player, kBrushRecovery, "recluse_brush_recovery");
    return true;
}
inline bool BrushEdge(bool& prev, bool request, bool eligible) noexcept {
    const bool fire = !prev && request && eligible;
    prev = request;
    return fire;
}

inline void PushSlot(UP cm, U8 elem) noexcept {
    if (!cm || elem < 1 || elem > 4) return;
    for (int i = 0; i < 3; ++i) {
        if (ReadSlot(cm, i) == 0) { WriteSlot(cm, i, elem); return; }
    }
    WriteSlot(cm, 0, ReadSlot(cm, 1));
    WriteSlot(cm, 1, ReadSlot(cm, 2));
    WriteSlot(cm, 2, elem);
}

// Only the staggered overflow pulses use this path. The colour picked in HKS
// may already exist in the native slots. Never rotate a full combo or change
// normal absorption and the exact combo restored on a branded kill.
inline void PushOverflow(UP cm, U8 elem, U32 draw) noexcept {
    if (!cm || elem < 1 || elem > 4) return;
    bool has[5]{};
    int empty = -1;
    for (int i = 0; i < 3; ++i) {
        const U8 v = ReadSlot(cm, i);
        if (v == 0 && empty < 0) empty = i;
        if (v >= 1 && v <= 4) has[v] = true;
    }
    if (empty < 0) return;
    if (has[elem]) {
        U8 freeColours[4]{};
        U32 count = 0;
        for (U8 e = 1; e <= 4; ++e) if (!has[e]) freeColours[count++] = e;
        elem = freeColours[draw % count];
    }
    WriteSlot(cm, empty, elem);
}

inline void FillEmptyHetero(UP cm) noexcept {
    if (!cm) return;
    bool has[5]{};
    for (int i = 0; i < 3; ++i) {
        const U8 v = ReadSlot(cm, i);
        if (v >= 1 && v <= 4) has[v] = true;
    }
    static constexpr U8 kOrder[4] = {4, 1, 2, 3};
    for (int i = 0; i < 3; ++i) {
        if (ReadSlot(cm, i) != 0) continue;
        U8 pick = 1;
        for (U8 e : kOrder) { if (!has[e]) { pick = e; break; } }
        has[pick] = true;
        WriteSlot(cm, i, pick);
    }
}

inline U8 NextUnheldHeteroElem(UP cm) noexcept {
    bool has[5]{};
    U8 last = 0;
    if (cm) {
        for (int i = 0; i < 3; ++i) {
            const U8 v = ReadSlot(cm, i);
            if (v >= 1 && v <= 4) { has[v] = true; last = v; }
        }
    }
    static constexpr U8 kOrder[4] = {4, 1, 2, 3};
    for (U8 e : kOrder) if (!has[e]) return e;
    return static_cast<U8>((last % 4u) + 1u);
}

// Slots (1 魔 2 火 3 雷 4 圣) -> phantom script kind (kPhantomScripts order).
inline constexpr U8 LookupPhantomCocktail(U8 e0, U8 e1, U8 e2) noexcept {
    int m = 0, f = 0, l = 0, h = 0;
    const U8 arr[3] = {e0, e1, e2};
    for (U8 v : arr) {
        if (v == 1u) ++m;
        else if (v == 2u) ++f;
        else if (v == 3u) ++l;
        else if (v == 4u) ++h;
    }
    if (f == 3) return 0;
    if (m == 3) return 1;
    if (l == 3) return 2;
    if (h == 3) return 3;
    if (m > 0 && f > 0 && l == 0 && h == 0) return 4;
    if (f > 0 && l > 0 && m == 0 && h == 0) return 5;
    if (f > 0 && h > 0 && m == 0 && l == 0) return 6;
    if (m > 0 && l > 0 && f == 0 && h == 0) return 7;
    if (m > 0 && h > 0 && f == 0 && l == 0) return 8;
    if (l > 0 && h > 0 && m == 0 && f == 0) return 9;
    if (m > 0 && f > 0 && l > 0) return 10;
    if (m > 0 && f > 0 && h > 0) return 11;
    if (f > 0 && l > 0 && h > 0) return 12;
    return 13;
}

inline U8 ClearSlotsForPhantom(UP cm, bool keepLast) noexcept {
    U8 combo[3] = {g_st.lastClearedCombo[0], g_st.lastClearedCombo[1], g_st.lastClearedCombo[2]};
    if (cm) {
        U8 saved[3]{};
        U8 lastElem = 0;
        for (int i = 0; i < 3; ++i) {
            saved[i] = ReadSlot(cm, i);
            if (saved[i] >= 1 && saved[i] <= 4) lastElem = saved[i];
        }
        if (saved[0] && saved[1] && saved[2]) {
            combo[0] = saved[0]; combo[1] = saved[1]; combo[2] = saved[2];
            g_st.lastClearedCombo[0] = saved[0];
            g_st.lastClearedCombo[1] = saved[1];
            g_st.lastClearedCombo[2] = saved[2];
            if (lastElem >= 1 && lastElem <= 4) g_st.lastCocktailTagElem = lastElem;
            if (lastElem >= 1 && lastElem <= 4) g_st.chaseCocktailElem = lastElem;   // 元素追击
            WriteSlot(cm, 0, keepLast ? lastElem : 0);
            WriteSlot(cm, 1, 0);
            WriteSlot(cm, 2, 0);
        }
    }
    if (combo[0] < 1 || combo[0] > 4) combo[0] = 1;
    if (combo[1] < 1 || combo[1] > 4) combo[1] = 2;
    if (combo[2] < 1 || combo[2] > 4) combo[2] = 3;
    return LookupPhantomCocktail(combo[0], combo[1], combo[2]);
}

// Per-cocktail frequency-tuned 污浊混成 status buildup lookup (by exact AtkParam_Pc 80000..82311)
struct CorruptHitSpec { U32 frost{}, bleed{}, death{}, poison{}; };
inline constexpr CorruptHitSpec LookupCocktailCorrupt(U32 atkId) noexcept {
    switch (atkId) {
        // Pure Fire (火)
        case 80000u: return {0, kCorruptBleedHigh, 0, 0};
        case 80002u: return {0, kCorruptBleedLow, 0, 0};
        // Pure Magic (魔)
        case 80100u: return {kCorruptFrostHigh, 0, 0, 0};
        case 80101u: return {kCorruptFrostMed, 0, 0, 0};
        // Pure Lightning (雷)
        case 80200u: return {0, 0, kCorruptDeathHigh, 0};
        case 80201u: return {0, 0, kCorruptDeathLow, 0};
        // Magic + Fire (魔火)
        case 81000u: return {kCorruptFrostLow, kCorruptBleedLow, 0, 0};
        case 81005u: return {kCorruptFrostHigh, kCorruptBleedHigh, 0, 0};
        // Fire + Lightning (火雷)
        case 81100u: return {0, kCorruptBleedHigh, kCorruptDeathHigh, 0};
        case 81110u: return {0, kCorruptBleedMed, kCorruptDeathMed, 0};
        // Magic + Lightning (魔雷)
        case 81300u:
        case 81310u: return {kCorruptFrostHigh, 0, kCorruptDeathHigh, 0};
        // Magic + Fire + Lightning (魔火雷)
        case 82000u: return {kCorruptFrostHigh, kCorruptBleedHigh, kCorruptDeathHigh, 0};
        case 82010u:
        case 82011u:
        case 82012u: return {kCorruptFrostLow, kCorruptBleedLow, kCorruptDeathLow, 0};
        // Magic + Fire + Holy (魔火圣)
        case 82100u: return {kCorruptFrostLow, kCorruptBleedLow, 0, kCorruptPoisonLow};
        // Fire + Lightning + Holy (火雷圣)
        case 82200u: return {0, kCorruptBleedHigh, kCorruptDeathHigh, kCorruptPoisonHigh};
        case 82201u: return {0, kCorruptBleedMed, kCorruptDeathMed, kCorruptPoisonMed};
        case 82202u:
        case 82210u: return {0, kCorruptBleedLow, kCorruptDeathLow, kCorruptPoisonLow};
        // Magic + Lightning + Holy (魔雷圣)
        case 82300u:
        case 82310u: return {kCorruptFrostLow, 0, kCorruptDeathLow, kCorruptPoisonLow};
        default: return {};
    }
}

inline bool IsCocktailAtkId(U32 atkId) noexcept {
    return atkId >= 80000u && atkId <= 82315u && atkId != 81500u && atkId != 81510u && atkId != 82311u;
}

inline void SetActorResidue(UP actor, U8 elem) noexcept {
    if (!actor || elem > 4u) return;
    __try {
        const UP vt = Read<UP>(actor);
        if (!vt) return;
        const auto fn = Read<SetResidueFn>(vt + 0x188);
        if (fn) fn(reinterpret_cast<void*>(actor), elem);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

inline void TagNearbyTeammatesResidue(UP player, U8 elem, bool overwriteExisting) noexcept {
    if (!player || elem < 1u || elem > 4u) return;
    const UP world = SN::World();
    if (!world || !SN::RosterAbi()) return;
    const SN::Position myPos = SN::CurrentPoint(player);
    if (!SN::Finite(myPos)) return;
    UP mates[6]{};
    const U32 n = SN::Teammates(world, mates, 6);
    for (U32 i = 0; i < n; ++i) {
        const UP a = mates[i];
        if (!a) continue;
        const SN::Position mp = SN::CurrentPoint(a);
        if (!SN::Finite(mp)) continue;
        const float dx = mp.x - myPos.x, dy = mp.y - myPos.y, dz = mp.z - myPos.z;
        if (dx * dx + dy * dy + dz * dz > 225.0f) continue; // 15m radius
        const U8 cur = Read<U8>(a + 0x23C, 0);
        if (!overwriteExisting && cur >= 1u && cur <= 4u) continue;
        SetActorResidue(a, elem);
        const std::uint64_t st = SN::SteamOf(a);
        if (st) QueuePkt(kSubApplyAllyResidue, elem, st, 0);
    }
}

inline UP LocalBattleMod(UP player) noexcept {
    if (!player) return 0;
    const UP mods = Read<UP>(player + 0x1B8);
    const UP bm = mods ? Read<UP>(mods) : 0;
    return (bm && Read<UP>(bm + 8) == player) ? bm : 0;
}

inline bool ReadHp(UP player, int& hp, int& maxHp) noexcept {
    hp = 0; maxHp = 0;
    const UP bm = LocalBattleMod(player);
    if (!bm) return false;
    hp = Read<int>(bm + 0x140, -1);
    maxHp = Read<int>(bm + 0x144, -1);
    return hp >= 0 && maxHp > 0 && maxHp < 100000000;
}

inline bool HasActiveEffect(UP chr, U32 id) noexcept {
    if (!chr) return false;
    return relic_sys::Has(chr, id);
}

inline bool HasActiveStateInfo(UP chr, std::uint16_t si) noexcept {
    if (!chr) return false;
    __try {
        const UP m = Read<UP>(chr + 0x190);
        if (!m || Read<UP>(m + 0x10) != chr) return false;
        unsigned guard = 0;
        for (UP node = Read<UP>(m + 8); node && guard < 4096; node = Read<UP>(node + 0x38), ++guard) {
            if (Read<U32>(node + 0x68) & 0x80000003u) continue;
            const UP row = Read<UP>(node);
            if (row && Read<std::uint16_t>(row + 0x156) == si) return true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return false;
}

inline bool HasEnhancedBrandOnMgr(UP spMgr) noexcept {
    if (!spMgr) return false;
    __try {
        unsigned guard = 0;
        for (UP node = Read<UP>(spMgr + 8); node && guard < 4096; node = Read<UP>(node + 0x38), ++guard) {
            if (Read<U32>(node + 0x68) & 0x80000003u) continue;
            const U32 id = Read<U32>(node + 8);
            if (id == kBrandLongUlt || id == kBrandLongAgony) return true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return false;
}

inline void ApplyLocal(UP chr, U32 id, const char* why) noexcept {
    if (!chr) return;
    relic_sys::Apply(chr, id, why, true);
}

inline void RemoveLocal(UP chr, U32 id, const char* why) noexcept {
    if (!chr) return;
    relic_sys::Remove(chr, id, why, true);
}


// 施法时发 (不再等命中). elemHint 1..4 = 混合魔法已清掉的末枚属性, 0 = 当前原生槽最新一枚.
inline void FireElementalChase(UP player, std::uint64_t now, U8 elemHint, const char* why) noexcept {
    if (!player || now < g_st.chaseCdUntil) return;
    if (!HasActiveEffect(player, kNodeChase) || g_st.featherStacks < 4) return;
    U8 latest = elemHint;
    if (latest < 1u || latest > 4u) latest = LatestCocktailElem(CocktailMod(player));
    U32 fireSp = kChaseFireMag;
    if (latest == 2u) fireSp = kChaseFireFire;
    else if (latest == 3u) fireSp = kChaseFireThun;
    else if (latest == 4u) fireSp = kChaseFireHoly;
    // the shot carries the focus cost of this spell; elemHint is only set for a Magic Cocktail, which costs none
    const int fp = recluse_chase::NoteShot(latest, elemHint == 0, now);
    ApplyLocal(player, fireSp, "elem_chase_cast");
    g_st.chaseCdUntil = now + 3000u;
    Log("RECLUSE_CHASE|why=%s|elem=%u|sp=%u|fp=%d", why, unsigned(latest), fireSp, fp);
}

// the mirror has no cooldown, but this guard was 4 s,
// so a second mirror within 4 s skipped the pop, the grace and so the HKS blink.
// It only has to stop one trigger paying twice (the native path applies 1262961 itself, whose edge comes back next frame).
inline constexpr std::uint64_t kMirrorDedupeMs = 400u;
// Both parry and success-edge callbacks feed this gate. Only the owner starts a burst.
// The native BehaviorParam_PC shot supplies the spell kind, AtkParam_Pc supplies the tags.
// The replicated bullet already carries the hit. Never recast it on a peer or multiply it here.
inline constexpr bool CanRewardMirror(UP player, UP local, std::uint64_t now, std::uint64_t until) noexcept {
    return player && player == local && now >= until;
}
// HKS EldenNRRecluseSkillDispatch casts the cocktail whenever the skill press finds three residues, and opens the window on that
// same press, so three residues at the window's rising edge = the mirror guards a cocktail cast. A trigger in it pops nothing and
// applies the 魔女幻步 signal (kPhantomClearSig): the phantom block in Tick clears the three slots (留痕 keeps the last) and the
// clone casts the cocktail where the player stood while the player blinks away. 碎镜余波 still bursts, with the residue a pop
// would have taken (the newest slot).
// HKS EldenNRRecluseMirrorSpend keeps its residue table the same way (s.mirrorCocktailT, set on the same press).
inline constexpr std::uint64_t kMirrorCocktailHoldMs = 1000u;   // window 340 ms + guard settle 100 ms + native parry 150 ms
inline bool g_mirrorWinPrev{};
inline bool g_mirrorWinCocktail{};
inline std::uint64_t g_mirrorWinEdgeMs{};
inline void NoteMirrorWindow(UP player, std::uint64_t now) noexcept {
    const bool win = HasActiveEffect(player, kMirrorWin);
    if (win && !g_mirrorWinPrev) {
        g_mirrorWinCocktail = CocktailCount(CocktailMod(player)) >= 3;
        g_mirrorWinEdgeMs = now;
    }
    g_mirrorWinPrev = win;
}
inline bool MirrorInCocktail(UP cm, std::uint64_t now) noexcept {
    return g_mirrorWinCocktail && g_mirrorWinEdgeMs && now <= g_mirrorWinEdgeMs + kMirrorCocktailHoldMs && CocktailCount(cm) >= 3;
}
// 碎镜余波 bursts with it, and nothing is cast. HKS EldenNRRecluseMirrorSpend keeps the first two in its table.
inline constexpr bool MirrorCasts(bool inCocktail, bool still) noexcept { return inCocktail && !still; }
inline void TriggerWaterMirrorReward(UP player, std::uint64_t now, bool fromNativeParry) noexcept {
    if (!CanRewardMirror(player, LocalPlayer(), now, g_st.mirrorRewardCdUntil)) return;
    const UP cm = CocktailMod(player);
    if (!cm || CocktailCount(cm) < 1) return;
    g_st.mirrorRewardCdUntil = now + kMirrorDedupeMs;
    const bool full = MirrorInCocktail(cm, now);
    const bool cocktail = MirrorCasts(full, HasActiveEffect(player, kNodeStill));
    const U8 elem = cocktail ? LatestCocktailElem(cm) : PopOneSlot(cm);
    g_st.mirrorCocktailAt = cocktail && fromNativeParry ? now : 0;
    if (cocktail) {
        g_mirrorWinCocktail = false;
        ApplyLocal(player, kPhantomClearSig, "mirror_cocktail");
        Log("RECLUSE_MIRROR_COCKTAIL|native=%u", unsigned(fromNativeParry));
    } else if (full) {
        g_mirrorWinCocktail = false;
        Log("RECLUSE_MIRROR_STILL|native=%u|spent=%u|left=%d", unsigned(fromNativeParry), unsigned(elem), CocktailCount(cm));
    }
    // 碎镜余波: 所耗属性痕在腰腹 4m 炸开 (两条路径都在这里弹槽, 元素以原生槽为准)
    if (elem >= 1u && elem <= 4u && HasActiveEffect(player, kNodeMirrorBurst)) {
        const U32 burstSp = kMirrorElemBurst[elem - 1u];
        ApplyLocal(player, burstSp, "mirror_elem_burst");
        if (elem == 3u) ApplyLocal(player, kMirrorBurstStaminaPulse, "mirror_burst_stamina");
        if (elem == 4u) ApplyLocal(player, kMirrorBurstHealPulse, "mirror_burst_heal");
        if (elem == 2u) ApplyLocal(player, kMirrorBurstCleansePulse, "mirror_burst_cleanse");
        if (elem == 2u || elem == 3u || elem == 4u) {
            int hp = 0, maxHp = 0;
            (void)ReadHp(player, hp, maxHp);
            g_st.mirrorAllyCheckElem = elem;
            g_st.mirrorAllyCheckAtMs = now + 180u;
            g_st.mirrorAllyCheckHpBefore = hp;
        }
        Log("RECLUSE_MIRROR_BURST|elem=%u|native=%u|sp=%u|atk=%u", unsigned(elem), unsigned(fromNativeParry),
            burstSp, kMirrorBurstAtk0 + elem - 1u);
    }
    if (fromNativeParry) {
        RemoveLocal(player, kMirrorWin, "mirror_native_parry_clear");
        ApplyLocal(player, kMirrorUltGauge, "mirror_native_parry_ult");
        ApplyLocal(player, kMirrorFpGain, "mirror_native_parry_fp");
        ApplyLocal(player, kMirrorBurstFire, "mirror_native_parry_burst");
        ApplyLocal(player, kMirrorGrace, "mirror_native_parry_grace");
    }
}

// HKS opens the native auto-parry
// layer (AddAutoParryBlend -> a534_049980, the 雷圣 parry frames) with the window 1262960. A parryable hit is parried natively
// (0x43ED80 -> NotifyParrySuccess 0x436FB0) before any damage reaches EnhancedPredicate, so the mirror never sees it; GF counts
// the local player's parries (export GetLocalParryCount, also used by 嘉豪之路). A count step while the window is open (or
// 150 ms after it) pays the mirror reward here and applies 1262961 (光幕) + 1262964 (宽限); HKS blinks on that grace edge.
using ParryCountFn = long(__cdecl*)();
inline ParryCountFn g_parryFn{};
inline std::uint64_t g_parryLookupAt{};
inline long g_parrySeen{-1};
inline std::uint64_t g_mirrorWinSeenUntil{};
inline long LocalParryCount(std::uint64_t now) noexcept {
    if (!g_parryFn && now >= g_parryLookupAt) {
        g_parryLookupAt = now + 5000u;
        if (const HMODULE m = GetModuleHandleW(L"NightreignGameplayFixes.dll"))
            g_parryFn = reinterpret_cast<ParryCountFn>(GetProcAddress(m, "GetLocalParryCount"));
        Log("RECLUSE_MIRROR_PARRY_SOURCE|found=%u", g_parryFn ? 1u : 0u);
    }
    if (!g_parryFn) return -1;
    __try { return g_parryFn(); } __except (EXCEPTION_EXECUTE_HANDLER) { g_parryFn = nullptr; return -1; }
}
inline void WatchMirrorParry(UP player, std::uint64_t now) noexcept {
    NoteMirrorWindow(player, now);
    const bool win = HasActiveEffect(player, kMirrorWin);
    if (win) g_mirrorWinSeenUntil = now + 150u;
    const bool armed = now <= g_mirrorWinSeenUntil;
    // follow the count every frame, armed or not, so a parry in the window's first frame (HKS opens it and the hit
    // lands before Core first sees 1262960) still counts; steps outside the window only move the baseline
    const long n = LocalParryCount(now);
    if (n < 0) return;
    const long before = g_parrySeen;
    g_parrySeen = n;
    if (!armed || before < 0 || n <= before) return;
    const bool payable = now >= g_st.mirrorRewardCdUntil;
    Log("RECLUSE_MIRROR_NATIVE_PARRY|count=%ld|win=%u|paid=%u", n, unsigned(win), unsigned(payable));
    if (!payable) return;
    TriggerWaterMirrorReward(player, now, true);
    ApplyLocal(player, kMirrorSuccess, "mirror_native_parry_flash");
}

struct FeatherStep {
    bool dirty;
    bool wantChase4;
    bool spellChase;
    U8 cocktailChase;
};

inline FeatherStep StepFeather(State& st, std::uint64_t now, bool enabled, bool chase,
                               bool add1, bool add2, bool refresh, bool skill) noexcept {
    const bool one = add1 && !st.prevFeatherAdd1;
    const bool two = add2 && !st.prevFeatherAdd2;
    const bool collect = refresh && !st.prevFeatherRefresh;
    const bool useSkill = enabled && skill && !st.prevFeatherSkill && now >= st.featherSkillReadyMs;
    // Track even a denied edge so a held pulse cannot become a new cast when the cooldown ends.
    if (!enabled) st.featherSkillReadyMs = 0;
    else if (useSkill) st.featherSkillReadyMs = now + kFeatherSkillCdMs;
    st.prevFeatherAdd1 = add1;
    st.prevFeatherAdd2 = add2;
    st.prevFeatherRefresh = refresh;
    st.prevFeatherSkill = skill;
    const bool castEdge = one || two;
    const int gain = (two ? 2 : one ? 1 : 0) + (useSkill ? 1 : 0);
    bool dirty = false;
    if (!enabled) {
        dirty = st.featherStacks != 0;
        st.featherStacks = 0;
        st.featherUntilMs = 0;
    } else if (gain || (collect && st.featherStacks)) {
        st.featherStacks = std::min(4, st.featherStacks + gain);
        st.featherUntilMs = now + kFeatherIdleMs;
        dirty = true;
    } else {
        while (st.featherStacks > 0 && now >= st.featherUntilMs) {
            --st.featherStacks;
            st.featherUntilMs = st.featherStacks ? st.featherUntilMs + kFeatherDecayStepMs : 0;
            dirty = true;
        }
    }
    const bool full = chase && st.featherStacks >= 4;
    const U8 elem = st.chaseCocktailElem;
    st.chaseCocktailElem = 0;
    return {dirty, full, full && castEdge, full && !castEdge ? elem : U8{0}};
}

inline void SyncFeatherCopies(UP player, int wantStacks) noexcept {
    if (!player) return;
    if (wantStacks < 0) wantStacks = 0;
    if (wantStacks > 4) wantStacks = 4;
    for (int i = 0; i < 8 && HasActiveEffect(player, kFeatherStackBuff); ++i) {
        __try { (void)SN::RemoveEffect(player, kFeatherStackBuff); }
        __except (EXCEPTION_EXECUTE_HANDLER) { break; }
    }
    for (int i = 0; i < wantStacks; ++i) {
        __try { SN::ApplyHere(player, kFeatherStackBuff); }
        __except (EXCEPTION_EXECUTE_HANDLER) { break; }
    }
}

// ---- 1. 魔女的水镜 (Node 4) ----
inline bool IsWaterMirrorProtected(UP chr) noexcept {
    const UP me = LocalPlayer();
    if (!chr || chr != me) return false;
    if (HasActiveEffect(chr, kMirrorGrace)) return true;
    if (!HasActiveEffect(chr, kMirrorWin)) return false;
    const UP cm = CocktailMod(chr);
    return cm && CocktailCount(cm) >= 1;
}

//  女武神技艺弹反 (first done in
//  on the shared test Core only, never merged): the Executor's Valkyrie skill (a375 571025)
// counter window 718050 (TAE 0-0.333 s, 99.9 % cut) took the countered hit as a normal unguarded hit, so the HP path ran
// the delete-on-damage pass (泡泡盾 89795416-18 are deleteCriteriaDamage 12 = gone unless guarded) and the 受到攻击时
// lines fired. Same answer as the water mirror: the local player in the window skips the hit like the Undertaker's
// auto-dodge (env 421 IsEnhancedTranceHit; c0000.hks ExecDamage takes it as the counter), and the delete pass keeps
// every row for any other route. The predicate is asked before the red 安定 void roll (0x14043D579), so that no longer
// eats the counter either.
inline constexpr U32 kValkyrieWin = 718050u;
inline constexpr U32 kValkyrieCut = 707099u;   // the whole skill action (0-1.033 s, 45 % cut)
inline constexpr std::array<U32, 3> kBubbleLayers{89795416u, 89795417u, 89795418u};
inline std::atomic<U32> g_valkyrieLines{};
inline std::atomic<std::uint64_t> g_valkyrieSkipAt{};
inline bool IsValkyrieCounterHit(UP chr) noexcept {
    return chr && chr == LocalPlayer() && HasActiveEffect(chr, kValkyrieWin);
}
// diag: a bubble layer used up by a hit during the skill action but outside the window (that hit is a normal hit by design)
inline void ValkyrieSpentProbe(UP chr, float dmg, U8 guarded) noexcept {
    if (!chr || chr != LocalPlayer() || g_valkyrieLines.load(std::memory_order_relaxed) >= 200u) return;
    const U32 ids[5] = {kValkyrieCut, 707000u, kBubbleLayers[0], kBubbleLayers[1], kBubbleLayers[2]};
    U8 on[5]{};
    if (!relic_sys::Present(chr, ids, 5, on, nullptr) || !(on[2] || on[3] || on[4])) return;
    // only observe. Do not restore a bubble that really absorbed damage.
    static std::atomic<U32> bubbleLines{};
    if (DiagOk(bubbleLines, 48u))
        Log("BUBBLE_DELETE_CHECK|anim=%d|dmg=%.2f|guarded=%u|layers=%u%u%u",sinner_invasion::AnimNewest(chr),
            static_cast<double>(dmg),unsigned(guarded),unsigned(on[2]),unsigned(on[3]),unsigned(on[4]));
    if (!on[0]) return;
    if (DiagOk(g_valkyrieLines, 200u))
        Log("VALKYRIE_BUBBLE_OUTSIDE_WINDOW|dmg=%.1f|guarded=%u|stance=%u", static_cast<double>(dmg), unsigned(guarded), unsigned(on[1]));
}

inline bool __fastcall HookEnhancedPred(void* chr) {
    if (IsWaterMirrorProtected(reinterpret_cast<UP>(chr))) return true;
    if (IsValkyrieCounterHit(reinterpret_cast<UP>(chr))) {
        const std::uint64_t now = GetTickCount64();   // one hit asks several times
        if (now - g_valkyrieSkipAt.exchange(now, std::memory_order_relaxed) > 300u && DiagOk(g_valkyrieLines, 200u))
            Log("VALKYRIE_COUNTER_SKIP");
        return true;
    }
    return origEnhancedPred ? origEnhancedPred(chr) : false;
}

inline void __fastcall HookDeletePass(void* spEffectMgr, float dmg, U8 a, U8 b, U8 c) {
    if (spEffectMgr) {
        const UP chr = Read<UP>(reinterpret_cast<UP>(spEffectMgr) + 0x10);
        if (IsWaterMirrorProtected(chr)) return;
        if (IsValkyrieCounterHit(chr)) {
            if (DiagOk(g_valkyrieLines, 200u)) Log("VALKYRIE_SHIELD_KEEP|dmg=%.1f|guarded=%u", static_cast<double>(dmg), unsigned(c));
            return;
        }
        if (!c) ValkyrieSpentProbe(chr, dmg, c);
    }
    if (origDeletePass) origDeletePass(spEffectMgr, dmg, a, b, c);
}

// ---- 2. 深红烙印 (Node 12): +25% HP & FP recovery on enhanced brands ----
// 鲜血咏唱代价: 选了 1262936 自己的鲜血烙印恢复 x0.1. 0x43D260 只在本机玩家打中带烙印 (stateInfo 0x260) 的敌人时
//结算 (0x3D4180 守卫), 恢复加给攻击者 = 本机玩家, 所以这里看本机玩家的节点就是「仅自己」
inline thread_local float tl_brandMult = 1.0f;
inline thread_local std::array<U8, 0x140> tl_pcpCopy{};

inline float BrandRecoveryMult(bool enhanced, bool chantPicked) noexcept {
    return (enhanced ? kBrandEnhancedMult : 1.0f) * (chantPicked ? kBloodChantBrandMult : 1.0f);
}

inline bool __fastcall HookBrandHasSi(void* spEffectMgr, int stateInfo) {
    const bool has = origHasStateInfo ? origHasStateInfo(spEffectMgr, stateInfo) : false;
    float mult = 1.0f;
    if (has && stateInfo == 0x260) {
        const UP me = LocalPlayer();
        mult = BrandRecoveryMult(HasEnhancedBrandOnMgr(reinterpret_cast<UP>(spEffectMgr)), me && HasActiveEffect(me, kNodeBloodChant));
    }
    tl_brandMult = mult;
    if (stateInfo == 608 && spEffectMgr) {
        const UP victim = Read<UP>(reinterpret_cast<UP>(spEffectMgr) + 0x10);
        const U32 npc = victim ? SN::NpcRow(victim) : 0;
        static std::atomic<U32> gaelLines{};
        if ((npc == 62000000u || npc == 62000001u) && DiagOk(gaelLines, 48))
            Log("RECLUSE_GAEL_BRAND|npc=%u|h=%llx|si608=%u|mult=%.3f", npc,
                Read<std::uint64_t>(victim + 8), unsigned(has), double(mult));
    }
    return has;
}

inline ParamView* __fastcall HookBrandGetPcp(ParamView* out) {
    ParamView* res = origGetPcp ? origGetPcp(out) : out;
    if (tl_brandMult == 1.0f || !res || !res->row) return res;
    __try {
        memcpy(tl_pcpCopy.data(), reinterpret_cast<const void*>(res->row), tl_pcpCopy.size());
        float hpPct = 0.0f, fpPct = 0.0f;
        memcpy(&hpPct, tl_pcpCopy.data() + 0x12C, 4);
        memcpy(&fpPct, tl_pcpCopy.data() + 0x130, 4);
        hpPct *= tl_brandMult;
        fpPct *= tl_brandMult;
        memcpy(tl_pcpCopy.data() + 0x12C, &hpPct, 4);
        memcpy(tl_pcpCopy.data() + 0x130, &fpPct, 4);
        res->row = reinterpret_cast<UP>(tl_pcpCopy.data());
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return res;
}

// ---- 3. 鲜血咏唱 (Node 14) + 赐福生痕 (Node 25) 20% FP refund ----
inline bool IsBloodChantReady(UP player) noexcept {
    if (!player || !HasActiveEffect(player, kBloodChantBuff)) return false;
    int hp = 0, maxHp = 0;
    return ReadHp(player, hp, maxHp) && hp > 0 && (static_cast<std::int64_t>(hp) * 100 >= static_cast<std::int64_t>(maxHp) * kBloodChantEndPct);
}

inline void EndBloodChantIfLow(UP me, const char* why) noexcept {
    int hp = 0, maxHp = 0;
    if (!ReadHp(me, hp, maxHp) || static_cast<std::int64_t>(hp) * 100 < static_cast<std::int64_t>(maxHp) * kBloodChantEndPct) {
        RemoveLocal(me, kBloodChantBuff, why);
    }
}

//咏唱中先用专注值, 专注值不够时才放行施法, 缺的部分在扣蓝时 x3 扣血
inline int ReadFp(UP player) noexcept {
    const UP bm = LocalBattleMod(player);
    return bm ? std::max(0, Read<int>(bm + 0x150, 0)) : 0;
}

//  元素追击: 0x6D12A0 is reached only from HKS env IsMagicUseable (PlayerIns vt+0x2F8). ExecMagic asks it with loop flag 0 right
// before the cast, the held-cast states with 1, so the last flag-0 answer is this spell's own cost (before 鲜血咏唱 waives it below).
inline constexpr UP kCastCheckRet = 0x6D15B6u;

inline int __fastcall HookGetSpellFp(void* magicView, void* spEffectMgr, U8 isCharged) {
    const UP ret = reinterpret_cast<UP>(_ReturnAddress()) - imageBase;   // reached by a jump: the native caller
    const int cost = origGetSpellFp ? origGetSpellFp(magicView, spEffectMgr, isCharged) : 0;
    if (spEffectMgr && ret == kCastCheckRet && !isCharged) {
        const UP chr = Read<UP>(reinterpret_cast<UP>(spEffectMgr) + 0x10);
        if (chr && chr == LocalPlayer()) recluse_chase::NoteCost(cost, GetTickCount64());
    }
    if (spEffectMgr && cost > 0) {
        const UP chr = Read<UP>(reinterpret_cast<UP>(spEffectMgr) + 0x10);
        const UP me = LocalPlayer();
        if (chr && chr == me && IsBloodChantReady(me) && ReadFp(me) < cost) return 0;
    }
    return cost;
}

inline std::atomic<U32> g_chantFpLines{};

inline void __fastcall HookSpellAddFp(void* dataMod, int delta) {
    const UP me = LocalPlayer();
    const UP bm = LocalBattleMod(me);
    if (bm && reinterpret_cast<UP>(dataMod) == bm && delta < 0) {
        // 赐福生痕: 精确返还本次施法 20% 专注值
        if (HasActiveEffect(me, kVowRefundSig)) {
            RemoveLocal(me, kVowRefundSig, "vow_refund_consume");
            const int refund = ((-delta) * 20 + 50) / 100;
            delta = std::min(0, delta + refund);
        }
        // 鲜血咏唱: 先扣专注值, 不够的部分 x3 扣血 (保底 1 HP)
        if (delta < 0 && IsBloodChantReady(me)) {
            const int fp = ReadFp(me);
            const int shortFp = -delta - std::min(-delta, fp);
            int hp = 0, maxHp = 0;
            if (shortFp > 0 && ReadHp(me, hp, maxHp) && hp > 1 && origAddHp) {
                const std::int64_t want = static_cast<std::int64_t>(shortFp) * kBloodChantHpPerFp;
                const int spend = static_cast<int>(std::min<std::int64_t>(want, hp - 1));
                if (spend > 0) origAddHp(dataMod, -spend, 0, 0, 0.0f, 1.0f, 1);
                if (DiagOk(g_chantFpLines, 60u)) Log("RECLUSE_BLOOD_CHANT_FP|cost=%d|fp=%d|hp=%d", -delta, fp, spend);
                delta += shortFp;
                EndBloodChantIfLow(me, "blood_chant_low_hp");
                if (delta == 0) return;
            }
        }
    }
    if (origAddFp) origAddFp(dataMod, delta);
}

// 鲜血咏唱 精力 1:1 扣血: 1263669 不再 consumeStaminaRate 0, 攻击／翻滚／施法／防御扣精力都经 AddStamina 尾跳到这里;
// 咏唱中本机玩家要减少的精力改扣等量血量 (保底 1 HP), 精力不动; 回复与其它角色照常交给原生 SetStamina
// 魔女的水镜: the hit settle takes a guarded hit's stamina damage with AddStamina(-[info+0x284], 1)
// at 0x14043C56F (computed in the 0x43B0F5 guard branch through chr vt+0x358). Inside the window / grace that call keeps the local
// player's stamina, whatever the guard; any other stamina loss there is logged once per caller (diagnostic).
inline constexpr UP kHitGuardStaminaRet = 0x43C574u;
inline std::atomic<U32> g_mirrorStamLines{};
inline UP g_mirrorStamOtherRet[8]{};
inline bool MirrorKeepsStamina(UP dm, int value, UP ret) noexcept {
    const int cur = Read<int>(dm + 0x15C, value);
    if (value >= cur) return false;
    const UP me = LocalPlayer();
    if (!me || dm != LocalBattleMod(me) || !IsWaterMirrorProtected(me)) return false;
    const UP rva = ret - imageBase;
    if (rva == kHitGuardStaminaRet) {
        if (DiagOk(g_mirrorStamLines, 120u)) Log("RECLUSE_MIRROR_GUARD_STAMINA|kept=%d|cur=%d", cur - value, cur);
        return true;
    }
    for (UP& seen : g_mirrorStamOtherRet) {
        if (seen == rva) break;
        if (!seen) {
            seen = rva;
            Log("RECLUSE_MIRROR_STAMINA_OTHER|ret=%llX|delta=%d|cur=%d", static_cast<unsigned long long>(rva), value - cur, cur);
            break;
        }
    }
    return false;
}

//咏唱中先扣精力到剩 kBloodChantStaminaFloor, 不够的部分 x2 扣血 (保底 1 HP);
// AddStamina 不截断就尾跳, 所以 cur - value 是这一下的整笔消耗
inline std::atomic<U32> g_chantStamLines{};

inline void __fastcall HookAddStaminaTail(void* dataMod, int value, U8 flag) {
    const UP dm = reinterpret_cast<UP>(dataMod);
    if (dm && MirrorKeepsStamina(dm, value, reinterpret_cast<UP>(_ReturnAddress()))) return;   // reached by jumps: the native caller
    if (dm && origAddHp) {
        const int cur = Read<int>(dm + 0x15C, value);
        if (value < cur) {
            const UP me = LocalPlayer();
            if (me && dm == LocalBattleMod(me) && IsBloodChantReady(me)) {
                const int cost = cur - value;
                const int fromStam = std::max(0, std::min(cost, cur - kBloodChantStaminaFloor));
                const int shortSt = cost - fromStam;
                int hp = 0, maxHp = 0;
                if (shortSt > 0 && ReadHp(me, hp, maxHp) && hp > 1) {
                    const std::int64_t want = static_cast<std::int64_t>(shortSt) * kBloodChantHpPerStamina;
                    const int spend = static_cast<int>(std::min<std::int64_t>(want, hp - 1));
                    if (spend > 0) origAddHp(dataMod, -spend, 0, 0, 0.0f, 1.0f, 1);
                    if (DiagOk(g_chantStamLines, 60u)) Log("RECLUSE_BLOOD_CHANT_STAMINA|cost=%d|st=%d|hp=%d", cost, cur, spend);
                    EndBloodChantIfLow(me, "blood_chant_low_hp_stamina");
                    if (fromStam == 0) return;
                    value = cur - fromStam;
                }
            }
        }
    }
    if (origSetStamina) origSetStamina(dataMod, value, flag);
}

// ---- 4. 苦修 (Node 16) -20% 异常扣蓝 & 血棘爆发 (Node 17) 发狂免除扣蓝 ----
inline bool IsAilmentStateInfo(std::uint16_t si) noexcept {
    return si == 2u || si == 5u || si == 6u || si == 260u || si == 436u || si == 437u;
}

inline int ComputeAilmentMpRefund(UP spMgr, int maxMp, bool hasAgony, bool hasThorn) noexcept {
    if (!spMgr || (!hasAgony && !hasThorn)) return 0;
    float madDrain = 0.0f, otherDrain = 0.0f;
    __try {
        unsigned guard = 0;
        for (UP node = Read<UP>(spMgr + 8); node && guard < 4096; node = Read<UP>(node + 0x38), ++guard) {
            const U32 flags = Read<U32>(node + 0x68);
            if ((flags & 0x800C0003u) != 0 || (flags & 4u) == 0) continue;
            const UP row = Read<UP>(node);
            if (!row) continue;
            const std::uint16_t si = Read<std::uint16_t>(row + 0x156);
            if (!IsAilmentStateInfo(si)) continue;
            const float mpRate = Read<float>(row + 0xA4, 0.0f);
            const int mpPt = Read<int>(row + 0xA8, 0);
            float drain = 0.0f;
            if (mpRate > 0.0f) drain += static_cast<float>(maxMp) * (mpRate * 0.01f);
            if (mpPt > 0) drain += static_cast<float>(mpPt);
            if (drain <= 0.0f) continue;
            if (si == 437u) madDrain += drain;
            else otherDrain += drain;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    float saved = 0.0f;
    if (hasThorn && madDrain > 0.0f) saved += madDrain;
    else if (hasAgony && madDrain > 0.0f) saved += madDrain * 0.20f;
    if (hasAgony && otherDrain > 0.0f) saved += otherDrain * 0.20f;
    return static_cast<int>(std::lround(saved));
}

inline void __fastcall HookSpMpTick(void* spEffectMgr, int maxMp, int* outPair) {
    int refund = 0;
    const UP mgr = reinterpret_cast<UP>(spEffectMgr);
    const UP me = LocalPlayer();
    if (mgr && me && Read<UP>(mgr + 0x10) == me) {
        const bool agony = HasActiveEffect(me, kNodeAgony);
        const bool thorn = HasActiveEffect(me, kNodeThorn);
        if (agony || thorn) refund = ComputeAilmentMpRefund(mgr, maxMp, agony, thorn);
    }
    if (origSpMpTick) origSpMpTick(spEffectMgr, maxMp, outPair);
    if (refund > 0 && outPair && outPair[0] < 0) {
        const int add = std::min(refund, -outPair[0]);
        outPair[0] += add;
    }
}

// ---- 5. 魔女契约奖励分发 (both local & coop P2P) ----
inline void GrantPactReward(UP localPlayer, U8 elem) noexcept {
    if (!localPlayer || elem < 1 || elem > 4) return;
    if (DiagOk(g_diag.pact, 200))
        Log("RECLUSE_PACT_GRANT|elem=%u|steam=%llx|actor=%p", unsigned(elem), g_st.pactSteam, reinterpret_cast<void*>(g_st.pactActor));
    ApplyLocal(localPlayer, kPactFp, "pact_self_fp");
    if (g_st.pactSteam) {
        QueuePkt(kSubPactReward, elem, g_st.pactSteam, 0);
    }
    // Also apply visual weapon enchant directly on our copy of the pacted teammate for instant feedback
    if (g_st.pactActor) {
        const UP world = SN::World();
        if (world && SN::Resolve(world, g_st.pactHandle) == g_st.pactActor) {
            __try { SN::ApplyHere(g_st.pactActor, kPactEnchantBase + elem); }
            __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
    }
}

// ---- 6. CocktailAbsorb (0x413BE9) & CocktailClear (0x413C56) ----
inline U8 __fastcall HookCocktailAbsorb(void* cocktailMod) {
    const UP cm = reinterpret_cast<UP>(cocktailMod);
    const UP me = LocalPlayer();
    const bool isLocal = cm && me && Read<UP>(cm + 8) == me;
    if (!isLocal) return origAbsorb ? origAbsorb(cocktailMod) : 0;

    // Snapshot teammate residues + tracked enemy residues before absorption
    const UP world = SN::World();
    UP mates[6]{};
    U8 mateResBefore[6]{};
    U32 mateN = 0;
    if (world) {
        mateN = SN::Teammates(world, mates, 6);
        for (U32 i = 0; i < mateN; ++i) mateResBefore[i] = Read<U8>(mates[i] + 0x23C, 0);
    }
    // 0x45B547 uses the current lock first. cm+0x40 is the unlocked fallback.
    const auto locked = PC::LocalLockHandle();
    const std::uint64_t candHandle = locked ? locked : Read<std::uint64_t>(cm + 0x40, ~std::uint64_t{0});
    const UP candActor = (world && static_cast<U32>(candHandle) != 0xFFFFFFFFu) ? SN::Resolve(world, candHandle) : 0;
    const U8 candResBefore = candActor ? Read<U8>(candActor + 0x23C, 0) : 0;

    // Also snapshot tracked enemies from our ownership table
    struct TrackedSnap { std::uint64_t handle; UP actor; U8 before; ResOwner owner; };
    std::array<TrackedSnap, kResCap> snaps{};
    std::size_t snapN = 0;
    if (world) {
        AcquireSRWLockShared(&g_resLock);
        for (const auto& e : g_resTable) {
            if (!e.handle || !e.elem) continue;
            const UP act = SN::Resolve(world, e.handle);
            if (!act) continue;
            const U8 cur = Read<U8>(act + 0x23C, 0);
            if (cur != 0 && snapN < kResCap)
                snaps[snapN++] = {e.handle, act, cur, e.elem == cur ? e.owner : ResOwner::Unknown};
        }
        ReleaseSRWLockShared(&g_resLock);
    }

    const U8 elem = origAbsorb ? origAbsorb(cocktailMod) : 0;
    if (elem < 1 || elem > 4) return elem;

    // Identify whether absorbed from a teammate or an enemy
    UP absorbedAlly = 0;
    for (U32 i = 0; i < mateN; ++i) {
        if (mateResBefore[i] == elem && Read<U8>(mates[i] + 0x23C, 0) == 0) {
            absorbedAlly = mates[i];
            break;
        }
    }
    if (absorbedAlly) {
        ApplyLocal(me, kAbsorbFromAllySig, "absorb_from_ally");
        // ◆复苏之光 (1262912): 无光柱，吸队友痕双方清异常 + 双方回血 12% + 双方专注 +10
        if (HasActiveEffect(me, kNodeRevive)) {
            ApplyLocal(me, kReviveDualHeal, "revive_dual_self");
            __try { SN::ApplyHere(absorbedAlly, kReviveDualHeal); }
            __except (EXCEPTION_EXECUTE_HANDLER) {}
            const std::uint64_t allySteam = SN::SteamOf(absorbedAlly);
            if (allySteam) QueuePkt(kSubReviveDualHeal, 0, allySteam, 0);
        }
        const bool pactMate = HasActiveEffect(me, kNodePact) && g_st.pactActor && absorbedAlly == g_st.pactActor;
        if (DiagOk(g_diag.absorb, 200))
            Log("RECLUSE_ABSORB|src=ally|elem=%u|steam=%llx|pact=%d|bound=%d", unsigned(elem), SN::SteamOf(absorbedAlly),
                HasActiveEffect(me, kNodePact) ? 1 : 0, pactMate ? 1 : 0);
        if (pactMate) {
            GrantPactReward(me, elem);
        }
    } else {
        ResOwner owner = ResOwner::Unknown;
        std::uint64_t consumedHandle = 0;
        if (candActor && candResBefore == elem && Read<U8>(candActor + 0x23C, 0) == 0) {
            consumedHandle = candHandle;
            const auto e = LookupEnemyResidue(candHandle);
            if (e.elem == elem) owner = e.owner;
        } else {
            for (std::size_t i = 0; i < snapN; ++i) {
                if (snaps[i].before == elem && Read<U8>(snaps[i].actor + 0x23C, 0) == 0) {
                    consumedHandle = snaps[i].handle;
                    owner = snaps[i].owner;
                    break;
                }
            }
        }
        if (consumedHandle) ClearEnemyResidue(consumedHandle);
        // the original HKS hp/cooldown gate issues one local request.
        // Keep the witnessed handle, never the pointer or a fresh target search.
        if (HasActiveEffect(me, kNodeAgony)) {
            g_st.agonySelfBleedUntilMs = GetTickCount64() + 1800u;
            g_st.agonyTarget = consumedHandle;
            g_st.agonyWorld = world;
        }
        ApplyLocal(me, kAbsorbFromEnemySig, "absorb_from_enemy");
        if (DiagOk(g_diag.absorb, 200))
            Log("RECLUSE_ABSORB|src=enemy|elem=%u|h=%llx|owner=%u|pure=%d|pact=%d|mates=%u", unsigned(elem), consumedHandle,
                unsigned(owner), HasActiveEffect(me, kNodePure) ? 1 : 0, HasActiveEffect(me, kNodePact) ? 1 : 0, mateN);
        if (HasActiveEffect(me, kNodePact) && owner == ResOwner::Pact) {
            GrantPactReward(me, elem);
        }
    }
    return elem;
}

inline constexpr U32 AgonyBrand(bool normal, bool extended) noexcept {
    return extended ? kBrandLongAgony : normal ? kBrandAgony : 0u;
}

inline void TickAgony(UP player, UP world) noexcept {
    if (!g_st.agonyWorld) return;
    const U32 brand = AgonyBrand(HasActiveEffect(player, kAgonyRequest), HasActiveEffect(player, kAgonyLongRequest));
    const bool valid = world == g_st.agonyWorld && HasActiveEffect(player, kAbsorbFromEnemySig) &&
                       HasActiveEffect(player, kNodeAgony);
    if (valid && !brand) return;
    const auto handle = g_st.agonyTarget;
    g_st.agonyTarget = 0;
    g_st.agonyWorld = 0;
    if (!valid || !brand) return;
    bool found = false, sourced = false, applied = false;
    __try {
        const UP actor = handle ? SN::Resolve(world, handle) : 0;
        int hp = 0, maxHp = 0;
        if (actor && Read<UP>(actor) == imageBase + SN::EnemyVtable && Read<std::uint64_t>(actor + 8) == handle &&
            ReadHp(actor, hp, maxHp) && hp > 0) {
            found = true;
            // put on as this player's hit, else a session drops it on enemies another machine controls
            sourced = SN::ApplyFrom(actor, brand, player);
            applied = HasActiveEffect(actor, brand);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    static std::atomic<U32> lines{};
    if (DiagOk(lines, 48))
        Log("RECLUSE_AGONY|h=%llx|brand=%u|found=%u|sourced=%u|active=%u", handle, brand, unsigned(found), unsigned(sourced),
            unsigned(applied));
}

inline void __fastcall HookCocktailClear(void* cocktailMod) {
    const UP cm = reinterpret_cast<UP>(cocktailMod);
    const UP me = LocalPlayer();
    const bool isLocal = cm && me && Read<UP>(cm + 8) == me;
    U8 saved[3]{};
    U8 lastElem = 0;
    if (isLocal) {
        for (int i = 0; i < 3; ++i) {
            saved[i] = ReadSlot(cm, i);
            if (saved[i] >= 1 && saved[i] <= 4) lastElem = saved[i];
        }
        if (saved[0] && saved[1] && saved[2]) {
            g_st.cocktailCommitMs = GetTickCount64();
            g_st.lastClearedCombo[0] = saved[0];
            g_st.lastClearedCombo[1] = saved[1];
            g_st.lastClearedCombo[2] = saved[2];
        }
        if (lastElem >= 1 && lastElem <= 4) g_st.lastCocktailTagElem = lastElem;
        if (lastElem >= 1 && lastElem <= 4) g_st.chaseCocktailElem = lastElem;   // 元素追击: 混合魔法施放时发
    }
    if (origClear) origClear(cocktailMod);
    // 留痕 (1262903): 施展混合魔法后保留最后 1 枚属性痕（直接写回原生槽 0！）
    if (isLocal && lastElem >= 1 && lastElem <= 4 && HasActiveEffect(me, kNodeEcho)) {
        WriteSlot(cm, 0, lastElem);
    }
}

// ---- 7. 纯粹元素 (Node 9): enemy residue filter (damage writes + network unpack 0x4E56CC) ----
inline bool TwoPlayerPact(bool pact) noexcept {
    return pact && g_st.lastTeammateCount == 1;  // roster count is available even before SteamOf succeeds
}

// Field enemies use EnemyIns. Invading sinners use PlayerIns with a sinner
// NpcParam row. Real allies and phantoms must retain the native ally route.
inline bool ResidueEnemy(UP chr) noexcept {
    if (!chr) return false;
    const UP vt = Read<UP>(chr);
    return vt == imageBase + SN::EnemyVtable ||
           (vt == imageBase + SN::PlayerVtable && sinner_blight::IsSinner(SN::NpcRow(chr)));
}

inline bool ShouldFilterEnemyNetResidue(UP chr, U8 elem) noexcept {
    if (!chr || elem == 0) return false;
    if (!ResidueEnemy(chr)) return false; // Teammates always allowed!
    const UP me = LocalPlayer();
    if (!me || !HasActiveEffect(me, kNodePure)) return false;
    // In 2-player auto-pact with 魔女契约, the only teammate IS pacted -> allow their residues too
    if (TwoPlayerPact(HasActiveEffect(me, kNodePact))) return false;
    const std::uint64_t handle = Read<std::uint64_t>(chr + 8, 0);
    if (!handle) return false;
    const ResEntry e = LookupEnemyResidue(handle);
    const std::uint64_t now = GetTickCount64();
    if (e.handle == handle && e.elem == elem && now >= e.atMs && now - e.atMs <= 2000) {
        if (e.owner == ResOwner::Self) return false;
        if (e.owner == ResOwner::Pact && HasActiveEffect(me, kNodePact)) return false;
    }
    return true;
}

inline void __fastcall HookNetSetResidue(void* chr, U8 elem) {
    const UP p = reinterpret_cast<UP>(chr);
    if (elem == 0 && p) {
        ClearEnemyResidue(Read<std::uint64_t>(p + 8, 0));
    } else if (ShouldFilterEnemyNetResidue(p, elem)) {
        const std::uint64_t h = Read<std::uint64_t>(p + 8, 0), now = GetTickCount64();
        const UP me = LocalPlayer();
        const bool hold = me && HasActiveEffect(me, kNodePact) && g_st.pactSteam != 0;
        if (hold) HoldFilteredResidue(h, elem, now);
        if (DiagOk(g_diag.net, 300)) {
            const ResEntry e = LookupEnemyResidue(h);
            Log("RECLUSE_PURE_NET|h=%llx|elem=%u|filtered=1|held=%d|known=%u/%u|age=%llu", h, unsigned(elem), hold ? 1 : 0,
                unsigned(e.elem), unsigned(e.owner), e.handle ? now - e.atMs : 0ull);
        }
        return;
    } else if (p && elem >= 1u && elem <= 4u && ResidueEnemy(p)) {
        const UP me = LocalPlayer();
        if (me && HasActiveEffect(me, kNodePure) && DiagOk(g_diag.net, 300)) {
            const std::uint64_t h = Read<std::uint64_t>(p + 8, 0);
            const ResEntry e = LookupEnemyResidue(h);
            Log("RECLUSE_PURE_NET|h=%llx|elem=%u|filtered=0|known=%u/%u|pact=%d|mates=%u", h, unsigned(elem), unsigned(e.elem),
                unsigned(e.owner), HasActiveEffect(me, kNodePact) ? 1 : 0, g_st.lastTeammateCount);
        }
    }
    if (!p) return;
    __try {
        const UP vt = Read<UP>(p);
        if (!vt) return;
        const auto fn = Read<SetResidueFn>(vt + 0x188);
        if (fn) fn(chr, elem);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// Each observer invocation owns its frame, including nested ApplyDamage and exceptional exits.
struct ShotSource { UP pair{}, victim{}; std::uint64_t owner{}; };
inline thread_local ShotSource tl_shot{};
struct HitResidueSnap {
    UP victim{}, attacker{};
    std::uint64_t shotOwner{};
    U8 nativeElem{};
    std::uint64_t handle{};
    U8 prevElem{}, acceptedElem{};
    int invaderHp{};
    bool enemy{};
    ResOwner acceptedOwner{};
    HitResidueSnap* outer{};
};
inline thread_local HitResidueSnap* tl_apply{};
using HitChrFn = UP(__fastcall*)(UP, std::uint64_t*);
struct DamageSource {
    std::uint64_t key{};
    UP actor{};
    HitResidueSnap* apply{};
};

inline DamageSource DamageAttacker(UP info, UP site, UP victim, UP me, UP pactActor, UP world, HitChrFn resolve) noexcept {
    constexpr auto invalid = ~std::uint64_t{0};
    DamageSource src{};
    src.key = info ? Read<std::uint64_t>(info + 0x18, invalid) : invalid;
    if (site == kApplyHitSite && tl_apply && tl_apply->victim == victim) {
        src.apply = tl_apply;
        src.actor = tl_apply->attacker;
        // 0x33C218: BulletIns+0xB0 is a character handle (chr+8), not the
        // network key (chr+0x78). Never borrow it on queue/network replays.
        const auto h = tl_apply->shotOwner;
        if (!src.actor && h && static_cast<U32>(h) != 0xFFFFFFFFu) {
            if (me && Read<std::uint64_t>(me + 8) == h) src.actor = me;
            else if (pactActor && Read<std::uint64_t>(pactActor + 8) == h) src.actor = pactActor;
            else if (world) {
                __try {
                    const UP a = SN::Resolve(world, h);
                    if (a && Read<std::uint64_t>(a + 8) == h) src.actor = a;
                } __except (EXCEPTION_EXECUTE_HANDLER) {}
            }
        }
    }
    if (src.actor || (src.key >> 32) == 0xFFFFFFFFu) return src;  // 0x4E7BD0 validity check
    // Match the full local key even if the world lookup is temporarily unavailable. The native resolver
    // takes a by-value copy via RDX and can also match network player IDs by group and slot.
    if (src.key && me && src.key == Read<std::uint64_t>(me + 0x78, invalid)) src.actor = me;
    else if (world && resolve) {
        auto key = src.key;
        __try { src.actor = resolve(world, &key); }
        __except (EXCEPTION_EXECUTE_HANDLER) { src.actor = 0; }
    }
    if (!src.actor && src.key && pactActor && src.key == Read<std::uint64_t>(pactActor + 0x78, invalid)) src.actor = pactActor;
    return src;
}

inline ResOwner DamageOwner(UP actor, UP me, std::uint64_t pactHandle) noexcept {
    if (!actor) return ResOwner::Unknown;
    if (actor == me) return ResOwner::Self;
    if (pactHandle && Read<std::uint64_t>(actor + 8, 0) == pactHandle) return ResOwner::Pact;
    return ResOwner::Other;
}

// A hit record may outlive the character lookup. 0x460870 -> 0x3864A0
// reads these three summon keys, including their generation, before 0x519140.
// Check the owner and module again, as in DmGame::CollectBuddies.
inline bool ResidueKey(std::uint64_t key) noexcept { return key && (key >> 32) != 0xFFFFFFFFu; }
inline bool BuddyKey(UP player, std::uint64_t key) noexcept {
    if (!player || !ResidueKey(key)) return false;
    const UP modules = Read<UP>(player + 0x1B8);
    if (!modules) return false;
    for (const UP off : {0x160u, 0x100u}) {
        const UP mod = Read<UP>(modules + off);
        if (!mod || Read<UP>(mod) != imageBase + 0x2C13618u || Read<UP>(mod + 8) != player) continue;
        const UP list = Read<UP>(mod + 0x10);
        if (!list) continue;
        for (UP i = 0; i < 3; ++i) {
            const UP ref = list + 0x10 + i * 0x60;
            if (Read<std::uint64_t>(ref) == key && Read<UP>(mod + 0x10) == list &&
                Read<UP>(mod + 8) == player && Read<std::uint64_t>(ref) == key) return true;
        }
        break;
    }
    return false;
}
inline bool OwnCloneKey(const PC::Slot& clone, UP me, UP actor, std::uint64_t key) noexcept {
    return me && clone.bulletOwner == me && clone.actor && (!actor || actor == clone.actor) &&
        clone.handle && Read<std::uint64_t>(clone.actor + 8) == clone.handle &&
        (actor || (ResidueKey(key) && Read<std::uint64_t>(clone.actor + 0x78) == key));
}
inline ResOwner RosterOwner(std::uint64_t key, UP me, std::uint64_t pactHandle, const UP* mates, U32 n) noexcept {
    if (!ResidueKey(key)) return ResOwner::Unknown;
    for (U32 i = 0; i < n; ++i) {
        const UP mate = mates[i];
        if (!mate || mate == me) continue;
        const auto h = Read<std::uint64_t>(mate + 8);
        if (h && (Read<std::uint64_t>(mate + 0x78) == key || BuddyKey(mate, key)) &&
            Read<std::uint64_t>(mate + 8) == h) return h == pactHandle ? ResOwner::Pact : ResOwner::Other;
    }
    return ResOwner::Unknown;
}
inline ResOwner SourceOwner(const DamageSource& src, UP me, UP pactActor, std::uint64_t pactHandle, UP world) noexcept {
    const UP actor = src.actor;
    const auto direct = DamageOwner(actor, me, pactHandle);
    if (!me || direct == ResOwner::Self || direct == ResOwner::Pact) return direct;
    const auto key = actor ? Read<std::uint64_t>(actor + 0x78) : src.key;
    if (OwnCloneKey(g_localClone, me, actor, key)) return ResOwner::Self;
    if (!ResidueKey(key) || (actor && Read<UP>(actor) == imageBase + SN::PlayerVtable)) return direct;
    if (BuddyKey(me, key)) return ResOwner::Self;
    if (pactActor && pactHandle && Read<std::uint64_t>(pactActor + 8) == pactHandle &&
        BuddyKey(pactActor, key)) return ResOwner::Pact;
    // Cold path only. Never infer ownership from spell ID, proximity or last hit.
    if (!actor && world && SN::RosterAbi()) {
        UP mates[6]{};
        const U32 n = SN::Teammates(world, mates, 6);
        return RosterOwner(key, me, pactHandle, mates, n);
    }
    return direct;
}

enum class DmgResidue : U8 { Native = 0, Self = 1, Pact = 2, Filter = 3 };
inline DmgResidue JudgeDamageResidue(bool enemyVictim, bool pure, bool pact, bool twoPlayerPact, ResOwner owner) noexcept {
    // No reliable identity: preserve the native write, without claiming or broadcasting a self hit.
    if (!enemyVictim || !pure || owner == ResOwner::Unknown) return DmgResidue::Native;
    if (owner == ResOwner::Self) return DmgResidue::Self;
    if (pact && twoPlayerPact) return DmgResidue::Native;
    if (pact && owner == ResOwner::Pact) return DmgResidue::Pact;
    return DmgResidue::Filter;
}
inline std::atomic<U32> g_dmgResidueFiltered{};

inline void TrackDamageResidue(std::uint64_t h, U8 elem, ResOwner owner, std::uint64_t now) noexcept {
    if (!h || (owner != ResOwner::Self && owner != ResOwner::Pact)) return;
    RecordEnemyResidue(h, elem, owner, now);
    if (owner == ResOwner::Self) QueuePkt(kSubResidueHit, elem, 0, h);
}

inline void AcceptDamageResidue(HitResidueSnap* apply, std::uint64_t h, U8 elem, ResOwner owner) noexcept {
    if (apply) {  // OnDamageAfter records and sends once, using this hit's owner.
        apply->acceptedElem = elem;
        apply->acceptedOwner = owner;
    } else {
        TrackDamageResidue(h, elem, owner, GetTickCount64());
    }
}

inline void __fastcall HookDamageResidue(void* chr, U8 elem, UP info, UP callerReturn) {
    const UP p = reinterpret_cast<UP>(chr);
    bool filtered = false;
    __try {
        if (p && elem >= 1u && elem <= 4u && ResidueEnemy(p)) {
            const UP me = LocalPlayer();
            const bool pure = me && HasActiveEffect(me, kNodePure);
            const UP site = callerReturn - imageBase - 5u;
            if (!pure && site == kApplyHitSite && tl_apply && tl_apply->victim == p)
                tl_apply->nativeElem = elem;  // repeated genuine writes still tell a pact partner
            if (pure) {
                const auto src = DamageAttacker(info, site, p, me, g_st.pactActor, SN::World(), Fn<HitChrFn>(kHitChrRva));
                const ResOwner owner = SourceOwner(src, me, g_st.pactActor, g_st.pactHandle, SN::World());
                const bool pact = HasActiveEffect(me, kNodePact);
                const DmgResidue v = JudgeDamageResidue(true, true, pact, TwoPlayerPact(pact), owner);
                const std::uint64_t h = Read<std::uint64_t>(p + 8, 0);
                filtered = v == DmgResidue::Filter;
                if (filtered) g_dmgResidueFiltered.fetch_add(1, std::memory_order_relaxed);
                else AcceptDamageResidue(src.apply, h, elem, owner);
                if (DiagOk(v == DmgResidue::Self ? g_diag.dmgSelf : g_diag.dmg, v == DmgResidue::Self ? 40u : 300u)) {
                    const auto att = src.actor ? Read<std::uint64_t>(src.actor + 8, 0) : 0;
                    Log("RECLUSE_PURE_DMG|h=%llx|elem=%u|att=%llx|me=%llx|pact=%llx|v=%u|apply=%d|applyAtt=%llx|prev=%u|site=%llx|key=%llx|known=%d",
                        h, unsigned(elem), att, Read<std::uint64_t>(me + 8, 0), g_st.pactHandle, unsigned(v), src.apply ? 1 : 0,
                        src.apply && src.apply->attacker ? att : 0ull, unsigned(Read<U8>(p + 0x23C, 0)), site, src.key, src.actor ? 1 : 0);
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { filtered = false; }
    if (filtered || !p) return;
    __try {
        const UP vt = Read<UP>(p);
        if (!vt) return;
        const auto fn = Read<SetResidueFn>(vt + 0x188);
        if (fn) fn(chr, elem);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// Called from ResolveHitObserver::Invoke around original ChrDamageModule::ApplyDamage
inline void OnDamageBefore(HitResidueSnap& s, UP module, UP attacker, UP hitData = 0) noexcept {
    s.outer = tl_apply;
    tl_apply = &s;
    s.attacker = attacker;
    if (!module) return;
    const UP victim = Read<UP>(module + 8);
    if (!ResidueEnemy(victim)) return;
    // ResolveHitObserver::ReadVictim deliberately excludes PlayerIns from
    // shared reward accounting. Read their pre-hit HP only for this tree.
    if (Read<UP>(victim) == imageBase + SN::PlayerVtable) {
        int cap = 0;
        if (!ReadHp(victim, s.invaderHp, cap) || s.invaderHp <= 0) return;
    }
    s.victim = victim;
    if (!attacker && hitData && hitData == tl_shot.pair && victim == tl_shot.victim) s.shotOwner = tl_shot.owner;
    s.handle = Read<std::uint64_t>(victim + 8, 0);
    s.prevElem = Read<U8>(victim + 0x23C, 0);
    s.enemy = s.handle != 0;
}

inline void OnDamageLeave(const HitResidueSnap& s) noexcept { tl_apply = s.outer; }

inline constexpr bool WroteResidue(const HitResidueSnap& s, U8 elem) noexcept {
    return elem >= 1 && elem <= 4 && (elem != s.prevElem || elem == s.acceptedElem || elem == s.nativeElem);
}

inline void OnDamageAfter(const HitResidueSnap& snap, UP attacker, int hpBefore, int hpAfter, U32 atkId, std::uint64_t now) noexcept {
    if (!snap.enemy || !snap.victim) return;
    if (snap.invaderHp > 0) {
        if (Read<std::uint64_t>(snap.victim + 8, 0) != snap.handle || !ResidueEnemy(snap.victim)) return;
        hpBefore = snap.invaderHp;
    }
    const UP me = LocalPlayer();
    // ◆污浊混成 (1262922): 按 14 种混合魔法 AtkParam_Pc 命中频率直接累积对应异常量表（零额外子弹/冗余特效）
    if (me && attacker == me && hpBefore > 0 && HasActiveEffect(me, kNodeCorrupt)) {
        const CorruptHitSpec sp = LookupCocktailCorrupt(atkId);
        auto applyAilment = [&](U32 sid) {
            if (!sid) return;
            __try { (void)SN::ApplyFrom(snap.victim, sid, me); }   // as my hit (see SN::ApplyFrom)
            __except (EXCEPTION_EXECUTE_HANDLER) {}
        };
        applyAilment(sp.frost);
        applyAilment(sp.bleed);
        applyAilment(sp.death);
        applyAilment(sp.poison);
    }
    // ◆元素追击 (1262904): 改为施法时发 (Tick: 连咏加层信号 / HookCocktailClear), 命中不再触发
    // 碎镜余波: 爆炸 (Atk 1263510..13 = 魔火雷圣) 命中的敌人挂上同属性痕, 下面照常记为自己的痕
    if (me && attacker == me && hpBefore > 0 && atkId >= kMirrorBurstAtk0 && atkId < kMirrorBurstAtk0 + 4u) {
        const U8 burstElem = static_cast<U8>(atkId - kMirrorBurstAtk0 + 1u);
        SetActorResidue(snap.victim, burstElem);
        if (g_st.mirrorBurstHitLogs < 64u) {
            ++g_st.mirrorBurstHitLogs;
            const U8 resAfter = Read<U8>(snap.victim + 0x23C, 0);
            Log("RECLUSE_MIRROR_BURST_HIT|atk=%u|elem=%u|hp=%d->%d|res=%u",
                atkId, unsigned(burstElem), hpBefore, hpAfter, unsigned(resAfter));
        }
    }
    const U8 newElem = Read<U8>(snap.victim + 0x23C, 0);
    // An unrelated hit must not claim the previous mark, send it to a partner
    // or renew the 2s net exception. Death/brand checks below are independent.
    if (WroteResidue(snap, newElem)) {
        const bool accepted = newElem == snap.acceptedElem;
        const bool pure = me && HasActiveEffect(me, kNodePure);
        const ResOwner owner = accepted ? snap.acceptedOwner :
            SourceOwner({0, attacker, nullptr}, me, g_st.pactActor, g_st.pactHandle, 0);
        const bool pact = pure && HasActiveEffect(me, kNodePact);
        const bool restore = !accepted && JudgeDamageResidue(true, pure, pact, TwoPlayerPact(pact), owner) == DmgResidue::Filter;

        if (newElem != snap.prevElem && DiagOk(owner == ResOwner::Self ? g_diag.hitSelf : g_diag.hit, owner == ResOwner::Self ? 60u : 300u)) {
            Log("RECLUSE_RES_HIT|h=%llx|elem=%u|prev=%u|owner=%u|pure=%d|restore=%d|atk=%u", snap.handle, unsigned(newElem),
                unsigned(snap.prevElem), unsigned(owner), pure ? 1 : 0, restore ? 1 : 0, atkId);
        }
        if (restore) {
            __try { *reinterpret_cast<volatile U8*>(snap.victim + 0x23C) = snap.prevElem; }
            __except (EXCEPTION_EXECUTE_HANDLER) {}
        } else TrackDamageResidue(snap.handle, newElem, owner, now);
    }
    // 血印蔓延 / 满溢元素: detect death of any enemy wearing Fresh Blood Brand (stateInfo 608)
    if (me && hpBefore > 0 && hpAfter <= 0 && (HasActiveEffect(me, kNodeReap) || HasActiveEffect(me, kNodeOverflow))) {
        if (HasActiveStateInfo(snap.victim, 608u)) {
            ApplyLocal(me, kBrandKillSig, "brand_enemy_died");
        }
    }
}

// ---- 8. RelicPeers P2P handler (type 12) ----
inline bool PeerTake(std::uint64_t from, const U8* buf, int n) noexcept {
    if (n != int(sizeof(PeerMsg))) return false;
    PeerMsg m{};
    memcpy(&m, buf, sizeof m);
    if (m.h.type != kPeerMsgType) return false;
    const UP me = LocalPlayer();
    if (m.sub == kSubPactReward) {
        if (m.targetSteam == C::party.self && me && m.elem >= 1 && m.elem <= 4) {
            ApplyLocal(me, kPactFp, "pact_peer_fp");
            ApplyLocal(me, kPactEnchantBase + m.elem, "pact_peer_enchant");
            Log("RECLUSE_PACT_RECV|from=%llx|elem=%u", from, unsigned(m.elem));
        } else if (DiagOk(g_diag.pact, 200)) {
            Log("RECLUSE_PACT_RECV_SKIP|from=%llx|target=%llx|self=%llx|me=%d|elem=%u", from, m.targetSteam, C::party.self,
                me ? 1 : 0, unsigned(m.elem));
        }
        return true;
    }
    if (m.sub == kSubResidueHit && m.enemyHandle && m.elem >= 1 && m.elem <= 4) {
        const ResOwner ow = (g_st.pactSteam && from == g_st.pactSteam) ? ResOwner::Pact : ResOwner::Other;
        const std::uint64_t now = GetTickCount64();
        // A foreign notification describes their hit, not the mark on our
        // enemy. In Pure mode it must not relabel the player's retained mark.
        if (!me || !HasActiveEffect(me, kNodePure) || ow == ResOwner::Pact)
            RecordEnemyResidue(m.enemyHandle, m.elem, ow, now);
        int put = -1;   // -1 nothing held, 0 held but already on / gone, 1 put on
        if (ow == ResOwner::Pact && TakeHeldResidue(m.enemyHandle, m.elem, now)) {
            put = 0;
            const UP world = SN::World();
            const UP a = world ? SN::Resolve(world, m.enemyHandle) : 0;
            if (ResidueEnemy(a) && Read<U8>(a + 0x23C, 0) != m.elem) {
                SetActorResidue(a, m.elem);
                put = 1;
            }
        }
        if (DiagOk(g_diag.peer, 200))
            Log("RECLUSE_RES_PEER|from=%llx|h=%llx|elem=%u|owner=%u|held=%d", from, m.enemyHandle, unsigned(m.elem), unsigned(ow), put);
        return true;
    }
    if (m.sub == kSubReviveDualHeal) {
        if (m.targetSteam == C::party.self && me) {
            ApplyLocal(me, kReviveDualHeal, "revive_dual_peer");
        }
        return true;
    }
    if (m.sub == kSubApplyAllyResidue) {
        if (m.targetSteam == C::party.self && me && m.elem >= 1 && m.elem <= 4) {
            SetActorResidue(me, m.elem);
        }
        return true;
    }
    if (m.sub == kSubPhantomCast && from && from != C::party.self) {
        if (!g_scene.Open()) return true;
        // elem = kind + 1 (0 = sender: plain cast), enemyHandle low 32 bits = yaw (positions never travel)
        const U32 yawBits = static_cast<U32>(m.enemyHandle);
        float yaw = 0.0f;
        memcpy(&yaw, &yawBits, 4);
        if (g_pendingPeerCastN < g_pendingPeerCasts.size()) {
            const U32 elapsed = static_cast<U32>(m.enemyHandle >> 32);
            g_pendingPeerCasts[g_pendingPeerCastN++] = {from, m.elem, std::isfinite(yaw) && std::fabs(yaw) < 10.0f ? yaw : NAN,
                                                       elapsed <= 12000u ? elapsed : 0u};
        }
        return true;
    }
    return false;
}

inline void PeerTick(const C::PartyV1& p, ULONGLONG now) noexcept {
    (void)now;
    std::array<OutPkt, 24> batch{};
    U32 count = 0;
    AcquireSRWLockExclusive(&g_pktLock);
    count = g_outPktN;
    for (U32 i = 0; i < count; ++i) batch[i] = g_outPkts[i];
    g_outPktN = 0;
    ReleaseSRWLockExclusive(&g_pktLock);
    if (!count) return;
    for (U32 i = 0; i < count; ++i) {
        PeerMsg m{};
        m.h = relic_sys::peers::Make(static_cast<relic_sys::peers::Type>(kPeerMsgType), p, ++g_peerSeq);
        m.sub = batch[i].sub;
        m.elem = batch[i].elem;
        m.targetSteam = batch[i].targetSteam;
        m.enemyHandle = batch[i].enemyHandle;
        if ((m.sub == kSubPactReward || m.sub == kSubReviveDualHeal || m.sub == kSubApplyAllyResidue) && m.targetSteam) {
            (void)relic_sys::peers::s.net.Send(m.targetSteam, &m, sizeof m);
        } else {
            relic_sys::peers::SendAll(p, &m, sizeof m);
        }
    }
}

// ---- 9. Per-frame Tick (called from LocalRewardForge::TickImpl) ----
inline void UpdatePactTarget(UP player, bool manualReq, std::uint64_t now) noexcept {
    if (!HasActiveEffect(player, kNodePact)) {
        g_st.pactActor = 0; g_st.pactHandle = 0; g_st.pactSteam = 0; g_st.lastTeammateCount = 0;
        return;
    }
    if (!manualReq && now - g_st.lastPactScanMs < 250) return;
    g_st.lastPactScanMs = now;
    const UP world = SN::World();
    if (!world) return;
    if (!SN::RosterAbi()) {
        static bool noted = false;
        if (!noted) { noted = true; Log("RECLUSE_PACT_NO_ROSTER"); }
        return;
    }
    UP mates[6]{};
    const U32 n = SN::Teammates(world, mates, 6);
    if (n != g_st.lastTeammateCount && DiagOk(g_diag.scan, 100))
        Log("RECLUSE_PACT_SCAN|mates=%u|was=%u|steam0=%llx|self=%llx", n, g_st.lastTeammateCount, n ? SN::SteamOf(mates[0]) : 0ull,
            C::party.self);
    g_st.lastTeammateCount = n;
    if (n == 0) { g_st.pactActor = 0; g_st.pactHandle = 0; g_st.pactSteam = 0; return; }
    // 双人自动结契
    if (n == 1) {
        const UP a = mates[0];
        if (a != g_st.pactActor) {
            g_st.pactActor = a;
            g_st.pactHandle = Read<std::uint64_t>(a + 8, 0);
            g_st.pactSteam = SN::SteamOf(a);
            Log("RECLUSE_PACT_AUTO|actor=%p|steam=%llx", reinterpret_cast<void*>(a), g_st.pactSteam);
        }
        return;
    }
    // 三人手动结契: pick nearest teammate within 20m in front cone when skill is used
    if (manualReq) {
        const SN::Position myPos = SN::CurrentPoint(player);
        const float yaw = SN::Yaw(player);
        const float fx = std::sin(yaw), fz = std::cos(yaw);
        UP best = 0; float bestScore = 1e9f;
        for (U32 i = 0; i < n; ++i) {
            const SN::Position mp = SN::CurrentPoint(mates[i]);
            if (!SN::Finite(myPos) || !SN::Finite(mp)) continue;
            const float dx = mp.x - myPos.x, dy = mp.y - myPos.y, dz = mp.z - myPos.z;
            const float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 > 400.0f || d2 < 0.01f) continue; // 20m max
            const float d = std::sqrt(d2);
            const float dot = (dx * fx + dz * fz) / d;
            if (dot < 0.35f) continue;
            const float score = d / std::max(0.35f, dot);
            if (score < bestScore) { bestScore = score; best = mates[i]; }
        }
        if (best) {
            g_st.pactActor = best;
            g_st.pactHandle = Read<std::uint64_t>(best + 8, 0);
            g_st.pactSteam = SN::SteamOf(best);
            ApplyLocal(player, kPactVfxPulse, "pact_manual_bind");
            Log("RECLUSE_PACT_MANUAL|actor=%p|steam=%llx", reinterpret_cast<void*>(best), g_st.pactSteam);
        } else if (DiagOk(g_diag.scan, 100)) {
            Log("RECLUSE_PACT_MANUAL_MISS|mates=%u", n);
        }
    } else if (g_st.pactActor) {
        if (SN::Resolve(world, g_st.pactHandle) != g_st.pactActor) {
            g_st.pactActor = 0; g_st.pactHandle = 0; g_st.pactSteam = 0;
        }
    }
}

inline void TickThornBloom(UP player, std::uint64_t now) noexcept {
    static constexpr std::uint16_t kSi[6] = {6u, 260u, 2u, 5u, 437u, 436u};
    if (!HasActiveEffect(player, kNodeThorn)) {
        for (bool& b : g_st.prevAilment) b = false;
        return;
    }
    int hp = 0, maxHp = 0;
    if (!ReadHp(player, hp, maxHp) || hp <= 0) {
        for (bool& b : g_st.prevAilment) b = false;
        return;
    }
    bool cur[6]{};
    __try {
        const UP m = Read<UP>(player + 0x190);
        if (!m || Read<UP>(m + 0x10) != player) return;
        unsigned guard = 0;
        for (UP node = Read<UP>(m + 8); node && guard < 4096; node = Read<UP>(node + 0x38), ++guard) {
            if (Read<U32>(node + 0x68) & 0x80000003u) continue;
            const UP row = Read<UP>(node);
            if (!row) continue;
            const std::uint16_t s = Read<std::uint16_t>(row + 0x156);
            for (int i = 0; i < 6; ++i) if (s == kSi[i]) cur[i] = true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return; }

    bool anyEdge = false;
    bool nonBleedEdge = false;
    for (int i = 0; i < 6; ++i) {
        if (cur[i] && !g_st.prevAilment[i]) {
            anyEdge = true;
            if (i != 0) nonBleedEdge = true;
        }
    }
    if (anyEdge) {
        // 苦修吸敌引血时仅在被吸目标脚下爆单发血棘贯刺，不震开 6m 范围血棘波；血祭绝招或敌人施加任意异常时震开完整 6m 血棘波 + 异变
        const bool fromAgonyAbsorb = (cur[0] && !g_st.prevAilment[0]) && !nonBleedEdge && (now <= g_st.agonySelfBleedUntilMs);
        if (fromAgonyAbsorb) {
            g_st.agonySelfBleedUntilMs = 0;
            if (now >= g_st.thornMutCdUntil[0]) {
                ApplyLocal(player, kThornImpaleFire, "thorn_agony_target_impale");
                g_st.thornMutCdUntil[0] = now + 4000u;
            }
        } else {
            if (now >= g_st.thornWaveCdUntil) {
                ApplyLocal(player, kThornWaveFire, "thorn_wave_6m");
                g_st.thornWaveCdUntil = now + 12000u;
            }
            // {血} 出血 -> 目标脚下血棘贯刺
            if (cur[0] && !g_st.prevAilment[0] && now >= g_st.thornMutCdUntil[0]) {
                ApplyLocal(player, kThornImpaleFire, "thorn_bleed_impale");
                g_st.thornMutCdUntil[0] = now + 4000u;
            }
            // {冻} 冻伤 -> 受击伤害 -15% 8s
            if (cur[1] && !g_st.prevAilment[1] && now >= g_st.thornMutCdUntil[1]) {
                ApplyLocal(player, kThornFrostBuff, "thorn_frost_cut");
                g_st.thornMutCdUntil[1] = now + 4000u;
            }
            // {毒} 中毒/腐败 -> 每秒专注 +3 8s
            if (((cur[2] && !g_st.prevAilment[2]) || (cur[3] && !g_st.prevAilment[3])) && now >= g_st.thornMutCdUntil[2]) {
                ApplyLocal(player, kThornPoisonBuff, "thorn_poison_fp");
                g_st.thornMutCdUntil[2] = now + 4000u;
            }
            // {狂} 发狂 -> 回专注 +30 (免除扣蓝已在 HookSpMpTick 处理)
            if (cur[4] && !g_st.prevAilment[4] && now >= g_st.thornMutCdUntil[3]) {
                ApplyLocal(player, kThornMadFp, "thorn_madness_fp");
                g_st.thornMutCdUntil[3] = now + 4000u;
            }
        }
    }
    for (int i = 0; i < 6; ++i) g_st.prevAilment[i] = cur[i];
}

inline void Tick(UP player, std::uint64_t now) noexcept {
    const UP world = SN::World();
    if (!player) return; // WatchClones already handled the missing owner
    const int curHero = relic_sys::Hero();
    if (player != g_st.boundPlayer || curHero != g_st.boundHero) {
        g_st = State{};
        g_st.boundPlayer = player;
        g_st.boundHero = curHero;
        g_st.playerBoundAtMs = now;
    }
    const U32 curMap = g_scene.map;
    const bool clonesOpen = g_scene.Open() && world == g_scene.world && player == g_scene.player && curHero == g_scene.hero;
    if (sinner_invasion::FieldTile(curMap)) g_st.lastFieldTile = curMap;
    const auto& invasion = sinner_invasion::state;
    const U32 tile = !g_st.lastFieldTile && invasion.player == player && invasion.world == world &&
                     sinner_invasion::FieldArea(invasion.lastMap) ? invasion.fieldTile : g_st.lastFieldTile;
    const U32 cloneMap = sinner_invasion::MakeMap(curMap, tile);
    if (clonesOpen) g_playerTrail.Push(now, player);
    // 1. 鲜血咏唱: auto-end immediately if HP < 35% MaxHP (20% -> 35%)
    if (HasActiveEffect(player, kBloodChantBuff)) EndBloodChantIfLow(player, "blood_chant_tick_end");
    int curHp = 0, curMaxHp = 0;
    const bool playerAlive = ReadHp(player, curHp, curMaxHp) && curHp > 0;
    const bool sinnerTeamActive = ((sinner_invasion::state.curse & 0x200u) != 0u) && ((sinner_invasion::state.curse & 3u) != 0u);
    const bool keepLocalParked = clonesOpen && playerAlive && (curHero == 6) && HasActiveEffect(player, kNodePhantom) && !sinnerTeamActive;
    // 1b. 虚拟混合魔法: cast the cocktail's own shot on the signal's rising edge (the SpEffect row fires nothing itself)
    {
        std::uint16_t on = 0;
        for (int i = 0; i < kVirtualCocktailN; ++i)
            if (HasActiveEffect(player, kVirtualCocktailSig0 + static_cast<U32>(i))) on |= static_cast<std::uint16_t>(1u << i);
        const std::uint16_t rise = static_cast<std::uint16_t>(on & ~g_st.prevVirtualCocktail);
        g_st.prevVirtualCocktail = on;
        for (int i = 0; rise && i < kVirtualCocktailN; ++i) {
            if (!(rise & (1u << i))) continue;
            SN::Position pos{}, rot{};
            const int via = PC::SourcePose(player, kVirtualCocktailDmy, pos, rot);
            PC::ShotInfo si{};
            const U32 magic = kVirtualCocktailMagic[static_cast<std::size_t>(i)];
            const bool ok = via >= 0 && PC::EmitMagicAsPlayer(player, magic, 0, pos, rot, PC::kSourceTechnique, &si);
            Log("RECLUSE_VIRTUAL_COCKTAIL|i=%d|mg=%u|via=%d|ok=%u|src=%d|wep=%d|magic=%d|bullet=%d|stat=%.2f,%.2f,%.2f,%.2f", i,
                magic, via, unsigned(ok), si.src, si.weapon, si.magic, si.bullet,
                double(si.stat[0]), double(si.stat[1]), double(si.stat[2]), double(si.stat[3]));
        }
    }
    // 2. Native cocktail slot operations requested by HKS signals
    const UP cm = CocktailMod(player);
    if (cm) {
        TickAgony(player, world);
        if (HasActiveEffect(player, kNodeMirror)) WatchMirrorParry(player, now);
        const bool mSuc = HasActiveEffect(player, kMirrorSuccess);
        if (mSuc && !g_st.prevMirrorSuccess) TriggerWaterMirrorReward(player, now, false);
        g_st.prevMirrorSuccess = mSuc;
        if (g_st.mirrorAllyCheckElem && now >= g_st.mirrorAllyCheckAtMs) {
            int hpNow = 0, maxHpNow = 0;
            (void)ReadHp(player, hpNow, maxHpNow);
            const bool hasStam = HasActiveEffect(player, kMirrorBurstStaminaBuff);
            Log("RECLUSE_MIRROR_ALLY_CHECK|elem=%u|stam=%u|hp=%d->%d",
                unsigned(g_st.mirrorAllyCheckElem), unsigned(hasStam), g_st.mirrorAllyCheckHpBefore, hpNow);
            g_st.mirrorAllyCheckElem = 0;
            g_st.mirrorAllyCheckAtMs = 0;
        }

        const bool phClr = HasActiveEffect(player, kPhantomClearSig);
        if (phClr && !g_st.prevPhantomClear && clonesOpen) {
            const bool late = CocktailCount(cm) < 3 && g_st.cocktailCommitMs && now >= g_st.cocktailCommitMs &&
                              now - g_st.cocktailCommitMs <= 12000u;
            const U8 kind = ClearSlotsForPhantom(cm, HasActiveEffect(player, kNodeEcho));
            SN::Position at{};
            float yaw = 0.0f;
            if (!g_playerTrail.At(now > kCloneLookBackMs ? now - kCloneLookBackMs : 0, at, yaw)) {
                at = SN::CurrentPoint(player);
                yaw = SN::Yaw(player);
            }
            const PC::Script* script = PhantomScriptFor(kind, player);
            const bool overload = script == &kPhantomHolyFlameOverload;
            U32 elapsed = 0;
            if (late && script) {
                elapsed = script->steps[0].ms + static_cast<U32>(now - g_st.cocktailCommitMs);
                g_localTail = RemainingCast(*script, elapsed);
                script = &g_localTail;
            }
            g_st.cocktailCommitMs = 0;
            if (script && PC::AimCocktailCast(*script)) (void)PC::FaceLockedEnemy(at, yaw, true);
            const bool shown = PC::Cast(kCloneKit, g_localClone, world, player, 0, player, script, at, yaw,
                                        keepLocalParked, cloneMap, now);
            U32 yawBits = 0;
            memcpy(&yawBits, &yaw, 4);
            QueuePkt(kSubPhantomCast, static_cast<U8>(kind + 1u), 0, (std::uint64_t{elapsed} << 32) | yawBits);
            Log("RECLUSE_PHANTOM_CAST|kind=%u|act=%u|clone=%u|overload=%u|map=%08X|cloneMap=%08X|elapsed=%u|steps=%u",
                unsigned(kind), kPhantomScripts[kind].action, unsigned(shown), unsigned(overload), curMap, cloneMap,
                elapsed, script ? unsigned(script->stepN) : 0u);
        }
        g_st.prevPhantomClear = phClr;

        const bool tagAlly = HasActiveEffect(player, kCocktailTagAllySig);
        if (tagAlly && !g_st.prevCocktailTagAlly && HasActiveEffect(player, kNodeRevive)) {
            U8 elem = g_st.lastCocktailTagElem;
            if (elem < 1u || elem > 4u) elem = LatestCocktailElem(cm);
            if (elem < 1u || elem > 4u) elem = 4u;
            TagNearbyTeammatesResidue(player, elem, false);
        }
        g_st.prevCocktailTagAlly = tagAlly;

        // 赐福生痕 (1262925): 辅助法术直接为周围 15m 内我方队友挂上未持有的异色属性痕（不再直接写入自己槽位）
        const bool vowSig = HasActiveEffect(player, kVowRefundSig);
        if (vowSig && !g_st.prevVowRefund && HasActiveEffect(player, kNodeBless)) {
            TagNearbyTeammatesResidue(player, NextUnheldHeteroElem(cm), true);
        }
        g_st.prevVowRefund = vowSig;

        const bool oFill = HasActiveEffect(player, kOverflowFillSig);
        if (oFill && !g_st.prevOverflowFill) FillEmptyHetero(cm);
        g_st.prevOverflowFill = oFill;

        const bool oRefill = HasActiveEffect(player, kOverflowRefillSig);
        if (oRefill && !g_st.prevOverflowRefill) {
            for (int i = 0; i < 3; ++i) WriteSlot(cm, i, g_st.lastClearedCombo[i]);
        }
        g_st.prevOverflowRefill = oRefill;

        for (int e = 1; e <= 4; ++e) {
            const bool p = HasActiveEffect(player, kPushElemBase + static_cast<U32>(e));
            if (p && !g_st.prevPush[e - 1]) PushOverflow(cm, static_cast<U8>(e), static_cast<U32>(now));
            g_st.prevPush[e - 1] = p;
        }

        const bool brush = curHero == 6 && HasActiveEffect(player, kBrushCommit);
        if (BrushEdge(g_st.prevBrush, brush, brush && playerAlive && HasActiveEffect(player, kNodeBrush) &&
                      !mSuc && !HasActiveEffect(player, kMirrorGrace))) {
            U32 arg = 0u, bit = 1u;
            for (const U32 id : kBrushBits) {
                if (HasActiveEffect(player, id)) arg |= bit;
                bit <<= 1;
            }
            BrushAndRecover(player, cm, arg, ApplyLocal);
        }

        // Sync ground-truth latest native affinity residue to HKS markers 1262944..1262947
        const U8 latest = LatestCocktailElem(cm);
        if (latest != g_st.latestElemShown) {
            if (g_st.latestElemShown >= 1 && g_st.latestElemShown <= 4) {
                RemoveLocal(player, kLatestElemBase + g_st.latestElemShown, "recluse_latest_clear");
            }
            if (latest >= 1 && latest <= 4) {
                ApplyLocal(player, kLatestElemBase + latest, "recluse_latest_set");
            }
            g_st.latestElemShown = latest;
        }
    }
    // 2b. 连咏 (1262901) Core-managed spCategory=10 HUD stack copies (1..4) + ◆元素追击 (1262904) on-spell-hit
    {
        int hp = 0, maxHp = 0;
        const bool alive = ReadHp(player, hp, maxHp) && hp > 0;
        const bool hasFeather = alive && HasActiveEffect(player, kNodeFeather);
        const auto step = StepFeather(g_st, now, hasFeather, alive && HasActiveEffect(player, kNodeChase),
            HasActiveEffect(player, kFeatherAdd1Sig), HasActiveEffect(player, kFeatherAdd2Sig),
            HasActiveEffect(player, kFeatherRefreshSig), HasActiveEffect(player, kFeatherSkillSig));
        if (step.dirty) SyncFeatherCopies(player, g_st.featherStacks);
        const bool wantChase4 = step.wantChase4;
        const bool hasCost = HasActiveEffect(player, kChaseCostBuff);
        if (wantChase4 && !hasCost) ApplyLocal(player, kChaseCostBuff, "chase_cost_on");
        else if (!wantChase4 && hasCost) RemoveLocal(player, kChaseCostBuff, "chase_cost_off");

        // ◆元素追击: 施法时发 (CD 3s); 法术在加层之后判断, 第 4 层那一发也算
        if (step.spellChase) FireElementalChase(player, now, 0, "spell_cast");
        else if (step.cocktailChase) FireElementalChase(player, now, step.cocktailChase, "cocktail_cast");
    }
    // 3. 魔女契约 target update (auto 2p + manual 3p)
    const bool bindReq = HasActiveEffect(player, kPactBindReq);
    UpdatePactTarget(player, bindReq && !g_st.prevPactBind, now);
    g_st.prevPactBind = bindReq;

    // 4. 血棘爆发 per-frame ailment scanner
    TickThornBloom(player, now);

    // 5. True c0000 player-appearance clone pool (local + coop peers; peers only play the action)
    if (!clonesOpen) { g_pendingPeerCastN = 0; return; }
    PC::Tick(kCloneKit, g_localClone, world, player, keepLocalParked, cloneMap, now);
    if (g_pendingPeerCastN > 0 && world && SN::RosterAbi()) {
        UP mates[6]{};
        const U32 mateN = SN::Teammates(world, mates, 6);
        for (U32 k = 0; k < g_pendingPeerCastN; ++k) {
            const PendingPeerCast pend = g_pendingPeerCasts[k];
            UP mateActor = 0;
            for (U32 i = 0; i < mateN; ++i) {
                if (SN::SteamOf(mates[i]) == pend.steam) { mateActor = mates[i]; break; }
            }
            if (!mateActor) continue;
            const SN::Position at = SN::CurrentPoint(mateActor);
            if (!SN::Finite(at)) continue;
            const float yaw = std::isfinite(pend.yaw) ? pend.yaw : SN::Yaw(mateActor);
            const PC::Script* sc = (pend.kind >= 1u && static_cast<std::size_t>(pend.kind) <= kPhantomScripts.size()) ? &kPhantomScripts[pend.kind - 1u] : nullptr;
            PC::Slot* slot = nullptr;
            for (auto& pc : g_peerClones) { if (pc.ownerSteam == pend.steam) { slot = &pc; break; } }
            if (!slot) for (auto& pc : g_peerClones) { if (!pc.actor) { slot = &pc; break; } }
            if (!slot) slot = &g_peerClones[0];
            if (sc && pend.elapsed) {
                auto& tail = g_peerTails[static_cast<std::size_t>(slot - g_peerClones.data())];
                tail = RemainingCast(*sc, pend.elapsed);
                sc = &tail;
            }
            (void)PC::Cast(kCloneKit, *slot, world, mateActor, pend.steam, 0, sc, at, yaw, false, cloneMap, now);
        }
        g_pendingPeerCastN = 0;
    }
    for (auto& pc : g_peerClones) {
        if (pc.actor) PC::Tick(kCloneKit, pc, world, player, false, cloneMap, now);
    }
}

// ---- 10. Install hooks (own NearMemory page, optional & non-blocking) ----
inline bool Prepare(std::vector<Patch>& patches) {
    // Verify all target function prologues first
    if (!ExactGuard(0x3D3C80u, kFnEnhancedPredBytes.data(), 16) ||
        !ExactGuard(0x504D30u, kFnDeletePassBytes.data(), 16) ||
        !ExactGuard(0x508E20u, kFnHasStateInfoBytes.data(), 16) ||
        !ExactGuard(0xE81650u, kFnGetPcpBytes.data(), 16) ||
        !ExactGuard(0x6C5EC0u, kFnGetSpellFpBytes.data(), 16) ||
        !ExactGuard(0x426130u, kFnAddHpBytes.data(), 16) ||
        !ExactGuard(0x4261C0u, kFnAddFpBytes.data(), 16) ||
        !ExactGuard(0x507460u, kFnSpMpTickBytes.data(), 16) ||
        !ExactGuard(0x45B480u, kFnAbsorbBytes.data(), 16) ||
        !ExactGuard(0x45C700u, kFnClearBytes.data(), 16)) {
        Log("RECLUSE_TREE_REJECT|target_prologue_ABI");
        return false;
    }
    for (const auto& s : kEnhancedPredSites) if (!ExactGuard(s.rva, s.bytes.data(), 5)) { Log("RECLUSE_TREE_REJECT|site=%X", U32(s.rva)); return false; }
    if (!ExactGuard(kDeletePassSite.rva, kDeletePassSite.bytes.data(), 5)) { Log("RECLUSE_TREE_REJECT|delete_pass"); return false; }
    if (!ExactGuard(kBrandHasSiSite.rva, kBrandHasSiSite.bytes.data(), 5)) { Log("RECLUSE_TREE_REJECT|brand_si"); return false; }
    for (const auto& s : kBrandGetPcpSites) if (!ExactGuard(s.rva, s.bytes.data(), 5)) { Log("RECLUSE_TREE_REJECT|brand_pcp=%X", U32(s.rva)); return false; }
    for (const auto& s : kFpCheckSites) if (!ExactGuard(s.rva, s.bytes.data(), 5)) { Log("RECLUSE_TREE_REJECT|fp_check=%X", U32(s.rva)); return false; }
    for (const auto& s : kSpellAddFpSites) if (!ExactGuard(s.rva, s.bytes.data(), 5)) { Log("RECLUSE_TREE_REJECT|add_fp=%X", U32(s.rva)); return false; }
    if (!ExactGuard(kSpMpTickSite.rva, kSpMpTickSite.bytes.data(), 5)) { Log("RECLUSE_TREE_REJECT|sp_mp_tick"); return false; }
    if (!ExactGuard(kCocktailAbsorbSite.rva, kCocktailAbsorbSite.bytes.data(), 5)) { Log("RECLUSE_TREE_REJECT|absorb"); return false; }
    if (!ExactGuard(kCocktailClearSite.rva, kCocktailClearSite.bytes.data(), 5)) { Log("RECLUSE_TREE_REJECT|clear"); return false; }
    if (!ExactGuard(kNetSetResidueRva, kNetSetResidueBytes.data(), 6)) { Log("RECLUSE_TREE_REJECT|net_residue"); return false; }
    if (!ExactGuard(0x430180u, kHitFrameBytes.data(), kHitFrameBytes.size()) ||
        !ExactGuard(kHitChrRva, kHitChrBytes.data(), kHitChrBytes.size()) ||
        !ExactGuard(kDmgResidueRva - kDmgResidueBefore.size(), kDmgResidueBefore.data(), kDmgResidueBefore.size()) ||
        !ExactGuard(kDmgResidueRva, kDmgResidueBytes.data(), kDmgResidueBytes.size())) { Log("RECLUSE_TREE_REJECT|dmg_residue"); return false; }

    const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(imageBase);
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(imageBase + dos->e_lfanew);
    U8* page = static_cast<U8*>(NearMemory(imageBase, nt->OptionalHeader.SizeOfImage));
    if (!page) { Log("RECLUSE_TREE_REJECT|near_memory"); return false; }
    const UP pageBase = reinterpret_cast<UP>(page);

    origEnhancedPred = Fn<EnhancedPredFn>(0x3D3C80u);
    origDeletePass = Fn<DeletePassFn>(0x504D30u);
    origHasStateInfo = Fn<HasStateInfoFn>(0x508E20u);
    origGetPcp = Fn<GetPcpFn>(0xE81650u);
    origGetSpellFp = Fn<GetSpellFpFn>(0x6C5EC0u);
    origAddHp = Fn<AddHpFn>(0x426130u);
    origAddFp = Fn<AddFpFn>(0x4261C0u);
    origSpMpTick = Fn<SpMpTickFn>(0x507460u);
    origAbsorb = Fn<AbsorbFn>(0x45B480u);
    origClear = Fn<ClearFn>(0x45C700u);
    // optional - another module owning AddStamina only costs 鲜血咏唱 its stamina->HP conversion
    const bool stamOk = ExactGuard(0x4261D0u, kFnAddStaminaBytes.data(), kFnAddStaminaBytes.size()) &&
                        ExactGuard(0x427F00u, kFnSetStaminaBytes.data(), kFnSetStaminaBytes.size());
    if (stamOk) origSetStamina = Fn<SetStaminaFn>(0x427F00u);

    std::size_t off = 0;
    auto emitRelay = [&](UP fnAddr) -> UP {
        Code c; c.absolute(fnAddr);
        if (off + c.b.size() > 0x1000u) return 0;
        const UP dst = pageBase + off;
        memcpy(page + off, c.b.data(), c.b.size());
        off += 0x20u;
        return dst;
    };
    std::vector<Patch> local;
    auto addCall = [&](UP rva, const U8* origBytes, std::size_t len, UP relay) -> bool {
        if (!relay) return false;
        auto p = JumpPatch(imageBase + rva, origBytes, len, relay);
        if (!p.address) return false;
        p.after[0] = 0xE8;
        local.push_back(p);
        return true;
    };

    const UP rEnh = emitRelay(reinterpret_cast<UP>(&HookEnhancedPred));
    const UP rDel = emitRelay(reinterpret_cast<UP>(&HookDeletePass));
    const UP rBrSi = emitRelay(reinterpret_cast<UP>(&HookBrandHasSi));
    const UP rBrPcp = emitRelay(reinterpret_cast<UP>(&HookBrandGetPcp));
    const UP rFpChk = emitRelay(reinterpret_cast<UP>(&HookGetSpellFp));
    const UP rAddFp = emitRelay(reinterpret_cast<UP>(&HookSpellAddFp));
    const UP rMpTick = emitRelay(reinterpret_cast<UP>(&HookSpMpTick));
    const UP rAbs = emitRelay(reinterpret_cast<UP>(&HookCocktailAbsorb));
    const UP rClr = emitRelay(reinterpret_cast<UP>(&HookCocktailClear));
    const UP rNet = emitRelay(reinterpret_cast<UP>(&HookNetSetResidue));
    // = hit info, = return VA of 0x430180. Only 0x4398CA may borrow the observer's attacker.
    UP rDmg = 0;
    {
        Code c; c.bytes({0x4D, 0x8B, 0xC5, 0x4C, 0x8B, 0x8D, 0x28, 0x02, 0x00, 0x00});
        c.absolute(reinterpret_cast<UP>(&HookDamageResidue));
        if (off + c.b.size() <= 0x1000u) {
            rDmg = pageBase + off;
            memcpy(page + off, c.b.data(), c.b.size());
            off += 0x20u;
        }
    }
    const UP rStam = stamOk ? emitRelay(reinterpret_cast<UP>(&HookAddStaminaTail)) : 0;

    bool ok = true;
    for (const auto& s : kEnhancedPredSites) ok = ok && addCall(s.rva, s.bytes.data(), 5, rEnh);
    ok = ok && addCall(kDeletePassSite.rva, kDeletePassSite.bytes.data(), 5, rDel);
    ok = ok && addCall(kBrandHasSiSite.rva, kBrandHasSiSite.bytes.data(), 5, rBrSi);
    for (const auto& s : kBrandGetPcpSites) ok = ok && addCall(s.rva, s.bytes.data(), 5, rBrPcp);
    for (const auto& s : kFpCheckSites) ok = ok && addCall(s.rva, s.bytes.data(), 5, rFpChk);
    for (const auto& s : kSpellAddFpSites) ok = ok && addCall(s.rva, s.bytes.data(), 5, rAddFp);
    ok = ok && addCall(kSpMpTickSite.rva, kSpMpTickSite.bytes.data(), 5, rMpTick);
    ok = ok && addCall(kCocktailAbsorbSite.rva, kCocktailAbsorbSite.bytes.data(), 5, rAbs);
    ok = ok && addCall(kCocktailClearSite.rva, kCocktailClearSite.bytes.data(), 5, rClr);
    ok = ok && addCall(kNetSetResidueRva, kNetSetResidueBytes.data(), 6, rNet);
    ok = ok && addCall(kDmgResidueRva, kDmgResidueBytes.data(), kDmgResidueBytes.size(), rDmg);
    bool stamHooked = false;
    if (ok && rStam) {
        auto sp = JumpPatch(imageBase + kAddStaminaJmpRva, kFnAddStaminaBytes.data() + 6, 5, rStam);   // stays a jmp (tail call)
        if (sp.address) { local.push_back(sp); stamHooked = true; }
    }
    if (!stamHooked) Log("RECLUSE_TREE_STAMINA_HOOK_SKIP|guard=%u", unsigned(stamOk));

    DWORD oldProt{};
    if (!ok || !VirtualProtect(page, 0x10000, PAGE_EXECUTE_READ, &oldProt)) {
        VirtualFree(page, 0, MEM_RELEASE);
        Log("RECLUSE_TREE_REJECT|patch_or_protect");
        return false;
    }
    FlushInstructionCache(GetCurrentProcess(), page, off);
    patches.insert(patches.end(), local.begin(), local.end());
    hooksReady.store(true, std::memory_order_release);
    Log("RECLUSE_TREE_PREPARED|hooks=%zu", local.size());
    return true;
}

#ifdef NATIVE_SELFTEST
inline int DamageResidueFixtures() {
    using D = DmgResidue;
    using O = ResOwner;
    static_assert(kDmgResidueBytes.size() == 7 && kDmgResidueRva == 0x430EE4u);
    // Real offsets, distinct +8 handles and +78 keys. All keys share their low DWORD.
    std::array<UP, 0x240 / 8> self{}, mate{}, other{}, enemy{};
    const UP me = reinterpret_cast<UP>(self.data()), bound = reinterpret_cast<UP>(mate.data());
    const UP peer = reinterpret_cast<UP>(other.data()), target = reinterpret_cast<UP>(enemy.data());
    self[1] = 0xFFFFFFFF10000000ull;  self[15] = 0x180000000001ull;
    mate[1] = self[1] + 1;          mate[15] = 0x180100000001ull;
    other[1] = self[1] + 2;         other[15] = 0x180200000001ull;
    enemy[0] = imageBase + SN::EnemyVtable;
    enemy[1] = 0xFFFFFFFF11000003ull; enemy[15] = 0x200300000001ull;
    const UP actors[]{me, bound, peer, target};
    const HitChrFn lookup = [](UP world, std::uint64_t* key) -> UP {
        const auto list = reinterpret_cast<const UP*>(world);
        for (int i = 0; i < 4; ++i) if (*key == Read<UP>(list[i] + 0x78)) return list[i];
        return *key == 0x180000000002ull ? list[0] : 0; // network key resolved to the local player
    };
    std::array<UP, 0x60 / 8> hit{};
    hit[2] = enemy[15]; // +10 is always the victim
    const auto source = [&](UP site, UP key) {
        hit[3] = key;
        return DamageAttacker(reinterpret_cast<UP>(hit.data()), site, target, me, bound, reinterpret_cast<UP>(actors), lookup);
    };
    const auto judge = [&](const DamageSource& src, bool pact, bool duo) {
        return JudgeDamageResidue(true, true, pact, duo, DamageOwner(src.actor, me, mate[1]));
    };
    if (JudgeDamageResidue(false, true, false, false, O::Other) != D::Native) return 360;
    if (JudgeDamageResidue(true, false, false, false, O::Other) != D::Native) return 361;
    const UP module[]{0, target};
    const UP mod = reinterpret_cast<UP>(module);
    {
        std::array<UP, 0x240 / 8> inv{};
        std::array<UP, 0x150 / 8> battle{};
        const UP addr = reinterpret_cast<UP>(inv.data());
        const UP handle = reinterpret_cast<UP>(battle.data());
        const UP modules[]{handle};
        inv[0] = imageBase + SN::PlayerVtable;
        inv[1] = enemy[1] + 1;
        inv[0x1b8 / 8] = reinterpret_cast<UP>(modules);
        battle[1] = addr;
        battle[0x140 / 8] = (UP(1000) << 32) | 500;
        for (const U32 row : {0u, 1263500u, 600029999u, 600031110u, 600040000u}) {
            inv[SN::NpcRowOffset / 8] = row;
            HitResidueSnap s{};
            OnDamageBefore(s, handle, me);
            OnDamageLeave(s);
            const bool wanted = row == 600031110u;
            if (s.enemy != wanted || s.invaderHp != (wanted ? 500 : 0)) return 408;
        }
        if (!ResidueEnemy(target) || LookupCocktailCorrupt(82310u).death != 1263614u) return 409;
    }
    const auto queued = g_outPktN;
    for (const UP site : {0x4398CAu, 0x44A15Cu, 0x51F65Fu}) {
        // Replay/network must ignore even an active, same-victim ApplyDamage frame from somebody else.
        const bool direct = site == 0x4398CAu;
        HitResidueSnap frame{};
        OnDamageBefore(frame, mod, direct ? me : peer);
        const auto src = source(site, direct ? ~UP{0} : self[15]);
        OnDamageLeave(frame);
        if (src.actor != me || src.apply != (direct ? &frame : nullptr) ||
            judge(src, false, false) != D::Self || judge(src, true, false) != D::Self || judge(src, true, true) != D::Self) return 362;
        AcceptDamageResidue(src.apply, enemy[1], 2, DamageOwner(src.actor, me, mate[1]));
        if (direct) {
            if (g_outPktN != queued || frame.acceptedElem != 2 || frame.acceptedOwner != O::Self) return 373;
            reinterpret_cast<U8*>(enemy.data())[0x23C] = 2;
            OnDamageAfter(frame, me, 0, 0, 0, GetTickCount64());
        }
        const auto record = LookupEnemyResidue(enemy[1]);
        if (record.elem != 2 || record.owner != O::Self || g_outPktN != queued + 1 ||
            g_outPkts[queued].sub != kSubResidueHit || g_outPkts[queued].enemyHandle != enemy[1]) return 374;
        ClearEnemyResidue(enemy[1]);
        g_outPktN = queued;
        if (judge(source(site, self[15]), false, false) != D::Self) return 375;  // no observer
        if (judge(source(site, mate[15]), false, false) != D::Filter) return 363;
        if (judge(source(site, mate[15]), true, false) != D::Pact) return 364;
        if (judge(source(site, other[15]), true, false) != D::Filter) return 365;
        if (judge(source(site, other[15]), true, true) != D::Native) return 366;
        if (judge(source(site, ~UP{0}), false, false) != D::Native || judge(source(site, 0x9999u), true, false) != D::Native) return 367;
        if (JudgeDamageResidue(true, true, true, false, DamageOwner(bound, me, 0)) != D::Filter) return 368;
    }
    if (judge(source(0x51F65Fu, 0x180000000002ull), false, false) != D::Self) return 369;
    HitResidueSnap outer{}, inner{};
    OnDamageBefore(outer, mod, me);
    OnDamageBefore(inner, mod, peer);
    const auto nested = source(kApplyHitSite, self[15]);
    OnDamageLeave(inner);
    const auto resumed = source(kApplyHitSite, other[15]);
    OnDamageLeave(outer);
    if (nested.actor != peer || resumed.actor != me || tl_apply) return 376;
    {
        // Last child of a multi-generation bullet, no attacker pointer or key.
        constexpr UP pair = 0xA101;
        const auto saved = tl_shot;
        tl_shot = {pair, target, self[1]};
        HitResidueSnap shot{}, unrelated{};
        OnDamageBefore(shot, mod, 0, pair);
        const auto mine = source(kApplyHitSite, ~UP{0});
        const auto replay = source(0x51F65Fu, ~UP{0});
        OnDamageBefore(unrelated, mod, 0, pair + 1);
        const auto child = source(kApplyHitSite, ~UP{0});
        OnDamageLeave(unrelated); OnDamageLeave(shot);
        tl_shot = {pair, target, mate[1]};
        shot = {};
        OnDamageBefore(shot, mod, 0, pair);
        const auto theirs = source(kApplyHitSite, ~UP{0});
        OnDamageLeave(shot); tl_shot = saved;
        if (mine.actor != me || replay.actor || child.actor || judge(theirs,false,false) != D::Filter ||
            judge(theirs,true,false) != D::Pact || tl_apply) return 483;
        UP modules[48]{}, buddy[3]{imageBase + 0x2C13618u, me, 0}, family[40]{};
        buddy[2] = reinterpret_cast<UP>(family);
        modules[0x160 / 8] = reinterpret_cast<UP>(buddy);
        self[0x1B8 / 8] = reinterpret_cast<UP>(modules);
        family[0xD0 / 8] = enemy[15];
        if (SourceOwner({0,target,nullptr},me,bound,mate[1],0) != O::Self ||
            SourceOwner({enemy[15],0,nullptr},me,bound,mate[1],0) != O::Self ||
            BuddyKey(me, other[15]) || BuddyKey(me, ~UP{0})) return 484;
        self[0x1B8 / 8] = 0; buddy[1] = bound; mate[0x1B8 / 8] = reinterpret_cast<UP>(modules);
        const UP peers[]{bound, peer};
        if (SourceOwner({enemy[15],0,nullptr},me,bound,mate[1],0) != O::Pact ||
            RosterOwner(enemy[15],me,0,peers,2) != O::Other || RosterOwner(other[15],me,mate[1],peers,2) != O::Other ||
            RosterOwner(0x9999,me,mate[1],peers,2) != O::Unknown) return 485;
        mate[0x1B8 / 8] = 0;
        PC::Slot clone{}; clone.actor = target; clone.handle = enemy[1]; clone.bulletOwner = me;
        if (!OwnCloneKey(clone,me,0,enemy[15]) || OwnCloneKey(clone,peer,target,0)) return 486;
        ++clone.handle;
        if (OwnCloneKey(clone,me,target,0)) return 487;
        HitResidueSnap same{};
        same.prevElem = 2;
        if (WroteResidue(same,2) || !WroteResidue(same,3)) return 488;
        same.nativeElem = 2;
        if (!WroteResidue(same,2)) return 489;
        same.nativeElem = 0; same.acceptedElem = 2;
        if (!WroteResidue(same,2)) return 490;
        puts("RECLUSE_PROJECTILE_PASS|same_hit|nested|replay|clone|buddy|other|pact|unknown|unrelated_hit");
    }
    return 0;
}

inline int Fixtures() {
    // Exercise the game-thread boundary with no native manager calls.
    {
        CloneScene hub{1, 2, lottery::kHubMap, 6, 0, true};
        CloneScene field{1, 2, 0x3c2d2400u, 6, 1};
        CloneScene training = hub; training.nonCombat = false;
        if (hub.Open() || !training.Open() || !training.Changed(hub) || !hub.Changed(training) ||
            !field.Changed(hub) || !field.Open()) return 370;
        CloneScene next = field; next.map = 0x1e1e150du;
        if (next.Changed(field)) return 371;
        next.day = 2;
        if (!next.Changed(field) || !next.Open()) return 372;
        ApplyCloneScene(next);
        g_localClone.phase = PC::Phase::Orphan; g_localClone.script = &kPhantomScripts[0];
        g_localClone.nextSpawnTryMs = 123; g_localClone.parkProbe = true;
        g_peerClones[0].phase = PC::Phase::Casting; g_peerClones[1].phase = PC::Phase::Fading;
        g_pendingPeerCastN = 1; g_playerTrail.n = 1;
        QueuePkt(kSubPhantomCast, 1, 0, 0); QueuePkt(kSubPactReward, 1, 123, 0);
        next.toPrep = true;
        ApplyCloneScene(next);
        if (g_scene.Open() || g_localClone.script || g_localClone.phase != PC::Phase::None ||
            g_localClone.nextSpawnTryMs || g_localClone.parkProbe || g_pendingPeerCastN || g_playerTrail.n ||
            g_peerClones[0].phase != PC::Phase::None || g_peerClones[1].phase != PC::Phase::None ||
            g_outPktN != 1 || g_outPkts[0].sub != kSubPactReward) return 373;
        g_outPktN = 0;
        next.toPrep = false; next.map = 0x0c000000u;
        if (next.Open()) return 374;
        next.map = 0x13000000u; next.day = 0;
        if (!next.Open() || !next.Changed(g_scene) || !hub.Changed(next)) return 375;
        next.toHub = true;
        if (next.Open()) return 376;
        g_localClone = PC::Slot{PC::Phase::Parked, 1, 3, 4};
        ApplyCloneScene({});
        if (g_localClone.phase != PC::Phase::Retiring || g_localClone.handle != 4 || g_scene.Open()) return 377;
        next = field; next.world = 5;
        ApplyCloneScene(next);
        if (g_localClone.actor || !g_scene.Open() || g_localClone.nextSpawnTryMs) return 378;
        ApplyCloneScene({});
        puts("RECLUSE_CLONE_SCENE_SELFTEST_PASS|training|field_overlay|day|9052|m12|lord|hub|queues|owner_gap");
    }
    if (const int failure = DamageResidueFixtures()) {
        std::printf("RECLUSE_PURE_DMG_SELFTEST_FAIL|case=%d\n", failure);
        return failure;
    }
    puts("RECLUSE_PURE_DMG_SELFTEST_PASS|apply=4398ca|queue=44a15c|network=51f65f|self_once|pact|filter|duo|unknown_native|nested");
    // 1. Native 3-slot manipulation (PopOneSlot, PushSlot, FillEmptyHetero, LatestCocktailElem)
    std::array<U8, 0x48> fakeCm{};
    const UP cm = reinterpret_cast<UP>(fakeCm.data());
    if (CocktailCount(cm) != 0 || LatestCocktailElem(cm) != 0) return 301;
    {
        bool prev = false;
        if (BrushEdge(prev, true, false) || BrushEdge(prev, true, true) || BrushEdge(prev, false, true) ||
            !BrushEdge(prev, true, true) || BrushEdge(prev, true, true)) return 391;
        if (BrushSlots(cm, 0) || BrushSlots(cm, 24)) return 392;
        PushSlot(cm, 1); PushSlot(cm, 3); PushSlot(cm, 3);
        if (!BrushSlots(cm, 2) || CocktailCount(cm) != 2 || LatestCocktailElem(cm) != 3) return 393;
        if (!BrushSlots(cm, 1) || CocktailCount(cm) != 1 || LatestCocktailElem(cm) != 1) return 394;
        if (!BrushSlots(cm, 0) || CocktailCount(cm) || LatestCocktailElem(cm)) return 395;
        for (U32 a = 1; a <= 4; ++a) for (U32 b = 1; b <= 4; ++b) {
            if (!BrushSlots(cm, 8 + a - 1 + 4 * (b - 1)) || ReadSlot(cm, 0) != a ||
                LatestCocktailElem(cm) != b || CocktailCount(cm) != 2) return 396;
            PushSlot(cm, 4); // added after the key went down on b
            if (!BrushSlots(cm, 1) || ReadSlot(cm, 0) != a || ReadSlot(cm, 1) != 4 || ReadSlot(cm, 2)) return 397;
            if (!BrushSlots(cm, 3 + a) || CocktailCount(cm) != 1 || LatestCocktailElem(cm) != a) return 398;
            if (!BrushSlots(cm, 3) || CocktailCount(cm) || LatestCocktailElem(cm)) return 399;
        }
        const UP owner = reinterpret_cast<UP>(&prev);
        unsigned effects = 0, heals = 0, invalid = 0;
        const auto record = [&](UP who, U32 id, const char*) noexcept {
            if (who != owner) ++invalid;
            if (id == 1262995u) ++effects;
            else if (id == 1262996u) ++heals;
            else ++invalid;
        };
        if (BrushAndRecover(owner, cm, 0, record) || BrushAndRecover(owner, 0, 3, record) ||
            BrushAndRecover(owner, cm, 24, record) || heals || effects || invalid) return 400;
        PushSlot(cm, 2);
        if (BrushAndRecover(owner, cm, 1, record) || heals || effects || invalid || CocktailCount(cm) != 1) return 401;
        if (!BrushAndRecover(owner, cm, 0, record) || heals != 1 || effects != 1 || invalid || CocktailCount(cm)) return 402;
        if (BrushAndRecover(owner, cm, 0, record) || heals != 1 || effects != 1 || invalid) return 403;
        if (!BrushAndRecover(owner, cm, 12, record) || heals != 2 || effects != 2 || invalid ||
            ReadSlot(cm, 0) != 1 || ReadSlot(cm, 1) != 2 || ReadSlot(cm, 2)) return 404;
        if (!BrushSlots(cm, 3)) return 405;
        puts("RECLUSE_BRUSH_SELFTEST_PASS|edge|last_3_2_1|append|virtual_16|latest|empty|owner_only|fx_recovery_once|reject_no_reward");
    }
    PushSlot(cm, 2);
    PushOverflow(cm, 2, 1);
    PushOverflow(cm, 2, 0);
    PushOverflow(cm, 4, 0);
    if (ReadSlot(cm, 0) != 2 || ReadSlot(cm, 1) != 3 || ReadSlot(cm, 2) != 1) return 406;
    if (!BrushSlots(cm, 3)) return 407;
    PushSlot(cm, 2); // Fire
    if (CocktailCount(cm) != 1 || LatestCocktailElem(cm) != 2) return 302;
    FillEmptyHetero(cm); // Should add Holy(4) and Magic(1)
    if (CocktailCount(cm) != 3 || ReadSlot(cm, 0) != 2 || ReadSlot(cm, 1) != 4 || ReadSlot(cm, 2) != 1) return 303;
    if (LatestCocktailElem(cm) != 1) return 304;
    if (PopOneSlot(cm) != 1 || CocktailCount(cm) != 2 || LatestCocktailElem(cm) != 4) return 305;
    PushSlot(cm, 3); PushSlot(cm, 1); // full -> shifts left
    if (ReadSlot(cm, 0) != 4 || ReadSlot(cm, 1) != 3 || ReadSlot(cm, 2) != 1) return 306;

    // 2. Soulblood Song +25% PlayerCommonParam scaling without mutating source row
    std::array<U8, 0x140> fakePcp{};
    const float baseHp = 40.0f, baseFp = 8.0f;
    memcpy(fakePcp.data() + 0x12C, &baseHp, 4);
    memcpy(fakePcp.data() + 0x130, &baseFp, 4);
    const auto savedGetPcp = origGetPcp;
    static UP s_fakeRow = reinterpret_cast<UP>(fakePcp.data());
    origGetPcp = [](ParamView* out) -> ParamView* { out->row = s_fakeRow; return out; };
    ParamView pv{};
    tl_brandMult = BrandRecoveryMult(true, false);
    HookBrandGetPcp(&pv);
    float gotHp = 0.0f, gotFp = 0.0f, origHpAfter = 0.0f;
    memcpy(&gotHp, reinterpret_cast<const void*>(pv.row + 0x12C), 4);
    memcpy(&gotFp, reinterpret_cast<const void*>(pv.row + 0x130), 4);
    memcpy(&origHpAfter, fakePcp.data() + 0x12C, 4);
    // 鲜血咏唱 picked -> x0.1 (stacked on the enhanced x1.25)
    ParamView pv2{};
    tl_brandMult = BrandRecoveryMult(true, true);
    HookBrandGetPcp(&pv2);
    float got2Hp = 0.0f, got2Fp = 0.0f;
    memcpy(&got2Hp, reinterpret_cast<const void*>(pv2.row + 0x12C), 4);
    memcpy(&got2Fp, reinterpret_cast<const void*>(pv2.row + 0x130), 4);
    ParamView pv3{};
    tl_brandMult = BrandRecoveryMult(false, false);
    HookBrandGetPcp(&pv3);
    tl_brandMult = 1.0f;
    origGetPcp = savedGetPcp;
    if (std::fabs(gotHp - 50.0f) > 0.01f || std::fabs(gotFp - 10.0f) > 0.01f || std::fabs(origHpAfter - 40.0f) > 0.01f) return 307;
    if (std::fabs(got2Hp - 5.0f) > 0.01f || std::fabs(got2Fp - 1.0f) > 0.01f || pv3.row != s_fakeRow) return 310;

    // 3. Enemy residue ownership table
    RecordEnemyResidue(0x1001u, 2, ResOwner::Self, 5000u);
    RecordEnemyResidue(0x1002u, 3, ResOwner::Pact, 5000u);
    const auto e1 = LookupEnemyResidue(0x1001u);
    const auto e2 = LookupEnemyResidue(0x1002u);
    if (e1.elem != 2 || e1.owner != ResOwner::Self || e2.elem != 3 || e2.owner != ResOwner::Pact) return 308;
    ClearEnemyResidue(0x1001u);
    ClearEnemyResidue(0x1002u);
    if (LookupEnemyResidue(0x1001u).handle != 0) return 309;
    //  held residues: taken once, only with the same element, only within kHeldResMs
    HoldFilteredResidue(0x2001u, 2, 1000u);
    HoldFilteredResidue(0x2002u, 3, 1000u);
    if (TakeHeldResidue(0x2001u, 3, 1200u)) return 340;
    HoldFilteredResidue(0x2001u, 2, 1000u);
    if (!TakeHeldResidue(0x2001u, 2, 1200u) || TakeHeldResidue(0x2001u, 2, 1300u)) return 341;
    if (TakeHeldResidue(0x2002u, 3, 1000u + kHeldResMs + 1u)) return 342;
    for (std::size_t i = 0; i < kHeldResCap + 4; ++i) HoldFilteredResidue(0x3000u + i, 1, 2000u + i);
    if (!TakeHeldResidue(0x3000u + kHeldResCap + 3, 1, 2100u) || TakeHeldResidue(0x3000u, 1, 2100u)) return 343;
    g_heldRes = {};

    // 4. Ailment MP refund calculation (Madness 100% under ThornBloom, 20% under Agony)
    std::array<U8, 0x200> fakeRow{};
    std::array<U8, 0x80> fakeNode{};
    std::array<U8, 0x20> fakeMgr{};
    const std::uint16_t siMad = 437u;
    const float mpRate = 10.0f;
    const int mpPt = 30;
    memcpy(fakeRow.data() + 0x156, &siMad, 2);
    memcpy(fakeRow.data() + 0xA4, &mpRate, 4);
    memcpy(fakeRow.data() + 0xA8, &mpPt, 4);
    const UP rowAddr = reinterpret_cast<UP>(fakeRow.data());
    const U32 flagsTick = 4u;
    memcpy(fakeNode.data(), &rowAddr, 8);
    memcpy(fakeNode.data() + 0x68, &flagsTick, 4);
    const UP nodeAddr = reinterpret_cast<UP>(fakeNode.data());
    memcpy(fakeMgr.data() + 8, &nodeAddr, 8);
    // maxMp = 200 -> drain = 20 + 30 = 50
    const int rAgonyOnly = ComputeAilmentMpRefund(reinterpret_cast<UP>(fakeMgr.data()), 200, true, false);
    const int rThorn = ComputeAilmentMpRefund(reinterpret_cast<UP>(fakeMgr.data()), 200, true, true);
    if (rAgonyOnly != 10 || rThorn != 50) return 310;

    // 5. 污浊混成 per-cocktail frequency table + ClearSlotsForPhantom (with/without 留痕) + NextUnheldHeteroElem
    const auto cNuke = LookupCocktailCorrupt(82200u); // Fire+Lightning+Holy Strike (High)
    if (cNuke.frost != 0 || cNuke.bleed != kCorruptBleedHigh || cNuke.death != kCorruptDeathHigh || cNuke.poison != kCorruptPoisonHigh) return 311;
    const auto cBeam = LookupCocktailCorrupt(82100u); // Magic+Fire+Holy Breath (Low)
    if (cBeam.frost != kCorruptFrostLow || cBeam.bleed != kCorruptBleedLow || cBeam.death != 0 || cBeam.poison != kCorruptPoisonLow) return 312;
    const auto cMed = LookupCocktailCorrupt(81110u);  // Fire+Lightning Fireball (Med)
    if (cMed.bleed != kCorruptBleedMed || cMed.death != kCorruptDeathMed || cMed.frost != 0 || cMed.poison != 0) return 313;
    const auto cNone = LookupCocktailCorrupt(81500u); // Lightning Parry (no status)
    if (cNone.frost || cNone.bleed || cNone.death || cNone.poison) return 314;
    WriteSlot(cm, 0, 1); WriteSlot(cm, 1, 2); WriteSlot(cm, 2, 3);
    const U8 pk1 = ClearSlotsForPhantom(cm, true);  // 留痕 ON -> keep 3 in slot 0, Mag+Fire+Thun -> 魔火雷 (10)
    if (CocktailCount(cm) != 1 || ReadSlot(cm, 0) != 3 || pk1 != 10u) return 315;
    if (NextUnheldHeteroElem(cm) != 4) return 316;
    WriteSlot(cm, 0, 2); WriteSlot(cm, 1, 2); WriteSlot(cm, 2, 2);
    const U8 pk2 = ClearSlotsForPhantom(cm, false); // 留痕 OFF -> empty, Fire3 -> 纯火 (0)
    if (CocktailCount(cm) != 0 || pk2 != 0u) return 317;
    if (LookupPhantomCocktail(4, 4, 4) != 3u || LookupPhantomCocktail(3, 4, 3) != 9u || LookupPhantomCocktail(1, 3, 4) != 13u ||
        LookupPhantomCocktail(1, 2, 4) != 11u || LookupPhantomCocktail(2, 3, 4) != 12u || LookupPhantomCocktail(1, 1, 3) != 7u) return 320;
    {   // a mirror trigger is a cocktail one only with three slots at the window edge and still three now, within the hold
        const bool keepC = g_mirrorWinCocktail; const std::uint64_t keepE = g_mirrorWinEdgeMs;
        WriteSlot(cm, 0, 1); WriteSlot(cm, 1, 2); WriteSlot(cm, 2, 4);
        g_mirrorWinCocktail = true; g_mirrorWinEdgeMs = 5000u;
        if (!MirrorInCocktail(cm, 5440u) || MirrorInCocktail(cm, 6001u)) return 370;
        if (!MirrorCasts(true, false) || MirrorCasts(true, true) || MirrorCasts(false, false)) return 463;
        if (PopOneSlot(cm) != 4u || CocktailCount(cm) != 2 || ReadSlot(cm, 0) != 1 || ReadSlot(cm, 1) != 2) return 464;   // 止水
        if (MirrorInCocktail(cm, 5100u)) return 371;
        WriteSlot(cm, 2, 4); g_mirrorWinCocktail = false;
        if (MirrorInCocktail(cm, 5100u)) return 372;
        WriteSlot(cm, 0, 0); WriteSlot(cm, 1, 0); WriteSlot(cm, 2, 0);
        g_mirrorWinCocktail = keepC; g_mirrorWinEdgeMs = keepE;
    }

    {
        float yaw = -1.f;
        const SN::Position at{3.f, 1.f, 1.f, 1.f};
        if (!PC::FacePoint(at, {6.f, 8.f, 1.f, 1.f}, yaw) || std::fabs(std::sin(yaw) - 1.f) > .0001f ||
            PC::FacePoint(at, at, yaw) || PC::FacePoint(at, {NAN, 0.f, 0.f, 1.f}, yaw)) return 383;
        if (AgonyBrand(false, false) || AgonyBrand(true, false) != 1263628u || AgonyBrand(false, true) != 1263629u) return 384;
        // Each 1009 release: no replay of simultaneous magic, buffs, melee or probe.
        for (const auto& sc : kPhantomScripts) {
            const U32 commit = sc.steps[0].ms;
            const auto tail = RemainingCast(sc, commit);
            if (tail.action != sc.action) return 385;
            int n = 0;
            for (int i = 0; i < sc.stepN; ++i) {
                const auto& src = sc.steps[i];
                if (src.ms <= commit) continue;
                if (n >= tail.stepN || tail.steps[n].id != src.id || tail.steps[n].slot != src.slot ||
                    tail.steps[n].ms + commit != src.ms) return 386;
                ++n;
            }
            if (tail.stepN != n || RemainingCast(sc, sc.fadeAtMs).stepN) return 387;
        }
        const auto dash = RemainingCast(kPhantomScripts[5], 1000);
        const auto ring = RemainingCast(kPhantomHolyFlameOverload, 1733);
        if (dash.stepN != 1 || dash.steps[0].ms != 367 || ring.stepN != 12 || ring.steps[0].ms != 300 ||
            RemainingCast(kPhantomScripts[10], 1100).stepN || RemainingCast(kPhantomScripts[13], 2600).stepN != 6) return 388;
    }
    // 6. PlayerClone look hash, ChrAsm handle preservation, script runner, trail, PeerMsg wire size
    U8 asm1[0x130]{}, asm2[0x130]{};
    asm2[0x10] = 0x55;
    std::int32_t eff1[4]{10000, 10100, 10200, 10300};
    std::int32_t eff2[4]{20000, 10100, 10200, 10300};
    const std::uint32_t h1 = PC::HashLook(asm1, eff1, 0, 1.0f);
    const std::uint32_t h2 = PC::HashLook(asm1, eff2, 0, 1.0f);
    const std::uint32_t h3 = PC::HashLook(asm2, eff1, 0, 1.0f);
    const std::uint32_t h4 = PC::HashLook(asm1, eff1, 1, 1.0f);
    if (!h1 || h1 == h2 || h1 == h3 || h1 == h4) return 318;
    // CopyChrAsmVisualPod never touches [0x00..0x07] or the ref-counted CSItemHandles [0x1C..0x9B]
    U8 srcPod[0x130], dstPod[0x130];
    memset(srcPod, 0xAA, sizeof srcPod);
    memset(dstPod, 0x55, sizeof dstPod);
    PC::CopyChrAsmVisualPod(reinterpret_cast<UP>(dstPod), srcPod);
    for (std::size_t i = 0; i < 0x130u; ++i) {
        const bool inPod1 = (i >= PC::kChrAsmPod1Off && i < PC::kChrAsmPod1Off + PC::kChrAsmPod1Len);
        const bool inPod2 = (i >= PC::kChrAsmPod2Off && i < PC::kChrAsmPod2Off + PC::kChrAsmPod2Len);
        const U8 want = (inPod1 || inPod2) ? 0xAAu : 0x55u;
        if (dstPod[i] != want) return 319;
    }
    static_assert(PC::kChrAsmPod1Off + PC::kChrAsmPod1Len == 0x1Cu && PC::kChrAsmPod2Off == 0x9Cu);
    // the phantom keeps the technique weapon and the armor, but none of the owner's five talismans
    {
        U8 worn[0x130];
        memset(worn, 0x11, sizeof worn);
        PC::CloneHands(worn, 0);
        for (std::size_t i = 0xB4u; i < 0x130u; ++i)
            if (worn[i] != (i >= 0xF0u && i < 0x104u ? 0xFFu : 0x11u)) return 389;
        static_assert(PC::kTalismanOff + 4u * PC::kTalismanSlots <= PC::kChrAsmPod2Off + PC::kChrAsmPod2Len);
    }
    static_assert(sizeof(PeerMsg) == 48 && kCloneNpcParam == 1263500u && kCloneThinkParam == 1263500u && kCloneProtectSp == 1263641u);
    // Script runner: steps fire once each, in time; done only after the last step and the fade time (no owner = no effect).
    {
        PC::Slot t{};
        t.script = &kPhantomScripts[13];
        t.castAtMs = 1000u;
        if (PC::RunSteps(kCloneKit, t, 1200u) || t.stepsDone) return 321;            // waits for the action (450 ms)
        t.actAtMs = 1000u;
        if (PC::RunSteps(kCloneKit, t, 2100u) || t.stepsDone != 1u) return 322;      // 1100 ms: the first bolt only
        if (PC::RunSteps(kCloneKit, t, 2300u) || t.stepsDone != 0x43u) return 323;   // +1233 storm, +1267 ice
        if (PC::RunSteps(kCloneKit, t, 7700u) || t.stepsDone != 0x7FFu) return 324;  // all 11 (last at 6600)
        if (!PC::RunSteps(kCloneKit, t, 7750u)) return 325;                          // fade 150 ms after the last
        if (t.emitted) return 326;
    }
    // Fade right after the last step; effect-only scripts too; never later than the script's own end.
    if (PC::FadeAtMs(kCloneKit, kPhantomScripts[13]) != 6750u || PC::FadeAtMs(kCloneKit, kPhantomScripts[3]) != 717u ||
        PC::FadeAtMs(kCloneKit, kPhantomScripts[0]) != 1283u) return 328;
    static_assert(kCloneKit.bulletSource == PC::kSourceTechnique && PC::kSourceNone == 16);
    static_assert(kVirtualCocktailSig0 + kVirtualCocktailN - 1 == 1263658u && kVirtualCocktailMagic[12] == 8023u);
    // every spell shot names a cocktail Magic (8000..8023 or the two private copies) and a slot that row fills
    // (checked against the regulation by reg/check_magic_shots.py); virtual cocktails = slot 0 of the same rows.
    {
        int magicSteps = 0, behaviorSteps = 0;
        for (const auto& sc : kPhantomScripts)
            for (int i = 0; i < sc.stepN; ++i) {
                const auto& st = sc.steps[i];
                if (st.kind == M_) {
                    ++magicSteps;
                    const bool known = (st.id >= 8000u && st.id <= 8023u) || st.id == kCloneMagicDashFireball || st.id == kCloneMagicBladeSlash ||
                                       st.id == kCloneMagicHolyFlame;
                    if (!known || st.slot > 2 || ((st.id == kCloneMagicDashFireball || st.id == kCloneMagicBladeSlash) && st.slot != 0) ||
                        (st.id == kCloneMagicHolyFlame && st.slot > 1)) return 329;
                } else if (st.kind == B_) {
                    ++behaviorSteps;
                    if (st.id < 700000301u || st.id > 700000303u) return 330;   // only the native Type 2 judges stay behaviour shots
                }
            }
        if (magicSteps != 38 || behaviorSteps != 7) return 331;
        for (int i = 0; i < kVirtualCocktailN; ++i)
            if (kVirtualCocktailMagic[static_cast<std::size_t>(i)] != kPhantomScripts[i < 3 ? i : i + 1].steps[0].id &&
                !(i == 4 || i == 8 || i == 10)) return 332;
        // 魔火圣 clone = the native continuous cast, one volley per slot every 0.3 s from 1.433 s while < 3.733 s
        const auto& hf = kPhantomScripts[11];
        if (hf.stepN != 16) return 333;
        for (int i = 0; i < hf.stepN; ++i)
            if (hf.steps[i].id != kCloneMagicHolyFlame || hf.steps[i].slot != (i & 1) || hf.steps[i].ms != 1433 + 300 * (i / 2) ||
                hf.steps[i].ms >= 3733) return 333;
        if (PC::FadeAtMs(kCloneKit, hf) != 3683u) return 333;
        // the 魔火雷 probe = a535's frame-10 RefId2 event; 魔火圣 + 元素超载 = same volleys + storm slots 2..4 once
        constexpr bool face[14]{true,true,false,false,true,true,false,true,false,false,true,true,true,false};
        constexpr int aimed[14]{1,1,0,0,2,0,0,2,0,0,2,16,1,0};
        for (unsigned kind = 0; kind < 14; ++kind) {
            const auto& sc = kPhantomScripts[kind];
            int shots = 0;
            for (int j = 0; j < sc.stepN; ++j) shots += PC::AimCocktailStep(sc.steps[j]) ? 1 : 0;
            if (face[kind] != PC::AimCocktailCast(sc) || aimed[kind] != shots) return 481;
        }
        if (PC::AimCocktailCast(kPhantomHolyFlameOverload) ||
            PC::AimCocktailCast(RemainingCast(kPhantomScripts[12], 501u))) return 482;
        puts("RECLUSE_AIM_PASS|14_casts|both_slots|overload_ring|spent_tail");
        const auto& gf = kPhantomScripts[10];
        if (gf.stepN != 2 || gf.steps[1].id != 8020u || gf.steps[1].slot != 1 || gf.steps[1].ms != 333 || gf.steps[1].dmy != 5007) return 334;
        const auto& ov = kPhantomHolyFlameOverload;
        if (ov.action != hf.action || ov.fadeAtMs != hf.fadeAtMs || ov.stepN != 19 || ov.stepN > PC::kMaxSteps) return 334;
        for (int i = 0; i < ov.stepN; ++i) {
            const auto& st = ov.steps[i];
            if (st.kind != M_ || st.id != kCloneMagicHolyFlameOverload || st.dmy != 5007) return 334;
            if (i < 16 && (st.slot != hf.steps[i].slot || st.ms != hf.steps[i].ms)) return 334;
            if (i >= 16 && (st.slot != i - 14 || st.ms != 1433)) return 334;
        }
        if (PC::FadeAtMs(kCloneKit, ov) != 3683u) return 334;
    }
    {
        PC::Trail tr{};
        SN::Position p{};
        float y = 0.0f;
        if (tr.At(100u, p, y)) return 327;
    }
    // the reward guard only dedupes one trigger (window 340 ms + grace 180 ms apart from the next skill start)
    static_assert(kMirrorDedupeMs >= 200u && kMirrorDedupeMs <= 600u, "mirror reward guard is a dedupe, not a cooldown");
    static_assert(!CanRewardMirror(0, 0, 1000, 0) && !CanRewardMirror(2, 1, 1000, 0));
    static_assert(CanRewardMirror(1, 1, 1000, 0) && !CanRewardMirror(1, 1, 1016, 1000 + kMirrorDedupeMs)
                  && CanRewardMirror(1, 1, 1000 + kMirrorDedupeMs, 1000 + kMirrorDedupeMs));
    static_assert(kBloodChantEndPct == 35 && kBloodChantHpPerFp == 3 && kBloodChantHpPerStamina == 2 && kBloodChantStaminaFloor == 1);
    static_assert(kFeatherIdleMs == 3000u && kFeatherSkillCdMs == 3000u && kFeatherDecayStepMs == 2000u && kFeatherSkillSig == 1263523u);
    {
        State fs{};
        auto advance = [&](std::uint64_t ms, U32 sig = 0, bool enabled = true, bool chase = true) {
            return StepFeather(fs, ms, enabled, chase, sig == kFeatherAdd1Sig, sig == kFeatherAdd2Sig,
                               sig == kFeatherRefreshSig, sig == kFeatherSkillSig);
        };
        if (advance(0, kFeatherRefreshSig).dirty || fs.featherStacks) return 421;
        if (advance(100, kFeatherAdd1Sig).wantChase4 || fs.featherStacks != 1) return 422;
        auto result = advance(3000, kFeatherSkillSig);
        if (result.spellChase || result.cocktailChase || fs.featherStacks != 2 || fs.featherUntilMs != 6000) return 423;
        if (advance(3100, kFeatherSkillSig).dirty || fs.featherStacks != 2 || fs.featherUntilMs != 6000) return 424;
        // HKS keeps the previous sorcery across a skill, so this incantation sends +2.
        result = advance(3500, kFeatherAdd2Sig);
        if (!result.spellChase || !result.wantChase4 || fs.featherStacks != 4) return 425;
        if (advance(5500, kFeatherSkillSig).dirty || fs.featherUntilMs != 6500 || fs.featherSkillReadyMs != 6000) return 426;
        advance(5800);
        result = advance(6000, kFeatherSkillSig);
        if (!result.dirty || !result.wantChase4 || result.spellChase || result.cocktailChase ||
            fs.featherStacks != 4 || fs.featherUntilMs != 9000 || fs.featherSkillReadyMs != 9000) return 427;
        if (!advance(8500,kFeatherRefreshSig).dirty || fs.featherStacks != 4 || fs.featherUntilMs != 11500) return 428;
        fs.chaseCocktailElem = 3;
        result = advance(9000, kFeatherSkillSig);
        if (result.spellChase || result.cocktailChase != 3 || advance(9010).cocktailChase) return 429;
        if (!advance(11999,kFeatherRefreshSig).dirty || fs.featherStacks != 4 || fs.featherUntilMs != 14999) return 430;
        for (int n = 0; n < 4; ++n) {
            const auto due = 14999u + static_cast<U32>(n) * 2000u;
            if (advance(due - 1).dirty || fs.featherStacks != 4 - n) return 431;
            result = advance(due);
            if (!result.dirty || result.wantChase4 || fs.featherStacks != 3 - n) return 432;
        }
        if (fs.featherUntilMs || advance(22000, kFeatherRefreshSig).dirty) return 433;
        if (advance(23000, kFeatherSkillSig).spellChase || fs.featherStacks != 1) return 434;
        if (!advance(24000, 0, false).dirty || fs.featherStacks || fs.featherUntilMs || fs.featherSkillReadyMs) return 435;
        if (advance(25000, kFeatherSkillSig, false).dirty || fs.featherStacks || fs.featherSkillReadyMs) return 436;
        advance(26000, kFeatherAdd2Sig);
        advance(27000, kFeatherAdd1Sig);
        result = advance(28000, kFeatherSkillSig);
        if (!result.wantChase4 || result.spellChase || result.cocktailChase || fs.featherStacks != 4) return 437;
        if (advance(29000,kFeatherAdd1Sig,true,false).spellChase || fs.featherStacks != 4) return 438;
        advance(30000, 0, false);
        advance(31000, kFeatherSkillSig);
        advance(31500);
        if (advance(32000,kFeatherSkillSig).dirty || fs.featherStacks != 1 || fs.featherUntilMs != 34000) return 439;
        if (!advance(32500,kFeatherRefreshSig).dirty || fs.featherStacks != 1 ||
            fs.featherUntilMs != 35500 || fs.featherSkillReadyMs != 34000) return 440;
        if (advance(33999,kFeatherSkillSig).dirty || fs.featherUntilMs != 35500 || fs.featherStacks != 1) return 441;
        if (advance(34000,kFeatherSkillSig).dirty || fs.featherStacks != 1) return 442;
        advance(34300);
        if (!advance(34500,kFeatherSkillSig).dirty || fs.featherStacks != 2 || fs.featherUntilMs != 37500) return 443;
        advance(35000);
        if (!advance(37500,kFeatherSkillSig).dirty || fs.featherStacks != 3 || fs.featherUntilMs != 40500) return 444;
        advance(38000);
        if (!StepFeather(fs,39000,true,true,false,false,true,true).dirty || fs.featherStacks != 3 ||
            fs.featherUntilMs != 42000 || fs.featherSkillReadyMs != 40500) return 445;
        if (advance(41999).dirty || !advance(42000).dirty || fs.featherStacks != 2) return 446;
        puts("RECLUSE_FEATHER_SELFTEST_PASS|spell_skill_alt=1+1+2|cap_refresh|no_skill_chase|cocktail_once|collect_only_refresh|decay=3000,5000,7000,9000|node_off|skill_cd_2999_3000|held_no_retrigger|refresh_during_cd");
    }
    static_assert(kMirrorElemBurst == std::array<U32, 4>{1263507u, 1263508u, 1263509u, 1263514u} && kMirrorBurstAtk0 == 1263510u);
    static_assert(kMirrorBurstStaminaPulse == 1263515u && kMirrorBurstHealPulse == 1263518u);
    static_assert(kMirrorBurstCleansePulse == 1263529u && kMirrorBurstStaminaBuff == 1263521u && kChaseFireMag == 1263510u);
    static_assert(kAddStaminaJmpRva == 0x4261D0u + 6u && kFnAddStaminaBytes[6] == 0xE9);
    static_assert(kCastCheckRet == kFpCheckSites[0].rva + 5u);
    {
        using namespace recluse_chase;
        NoteCost(24, 100000);
        if (NoteShot(2u, true, 100016) != 24 || HitFp(AtkFire, 100900) != 24 || HitFp(1263510u, 100900) != 0) return 460;
        if (NoteShot(3u, false, 103100) != 0 || HitFp(AtkThunder, 104000) != 0) return 461;
        if (NoteShot(1u, true, 106200) != 0) return 462;   // a stale cost is not reused
        shots = {}; castFp = 0; castAt = 0;
        puts("RECLUSE_CHASE_FP_SELFTEST_PASS|permille_per_fp=20|no_cap|cocktail_plain|blade_overlap|stale_cost");
    }
    static_assert(kHitGuardStaminaRet == 0x43C56Fu + 5u && kMirrorCocktailHoldMs >= 600u && kPhantomClearSig == 1262952u);

    puts("RECLUSE_TREE_SELFTEST_PASS|slots|soulblood_25pct|residue_owner|ailment_mp_refund|r21v2_corrupt_phantom|r21v6_clone_kit_scripts|r21v7_shot_source_fade|r21v8_magic_shots|r21v9_holy_flame_volleys|r21v10_mirror_dedupe|r21v11_chant_stamina_burst|1212_mirror_cocktail_stamina|r4_fire_aim|r4_remaining_cast|r4_agony");
    return 0;
}
#endif
} // namespace recluse_tree
