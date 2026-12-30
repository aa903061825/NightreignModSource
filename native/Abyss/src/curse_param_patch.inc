// 深渊 parameter writes, inside ParamPatcher's transaction (same tables, journal and restore).

// Enemies: each correction group's targets take the 深夜 row of the 深渊 strength (深渊 0 = 深夜 3,
// a geometric half step per level, 深渊 4 = 深夜 5; past it HP ×1.05ⁿ, attack ×1.02ⁿ; from 深渊 12 every
// 5 levels poise and ailment resistance +10%), then the class curses (杂鱼不杂 / 头目加班: attack up, damage
// taken down; they no longer add HP; the cut takes the six ailment damage rates too), the day 2 /
// 夜晚头目 / 夜王 factors and 百毒不侵 and 稳如老狗. The
// row adds the class's enemy curses (打了鸡血, 狗急跳墙, 回光返照) through a short fan-out of its own.


// the expedition and clears it in the hub. H keeps its own targeting and category, carries the
// static curses, and on arrival (cycle at t=0) starts a 0.1 s fan-out chain that adds each active
// curse root. Every other row is a reserved placeholder rewritten here from a copy of the vanilla
// row it imitates; restoring the journal makes all of them (and live instances, which read the
// PARAM row) inert again.
#include "gen/nr/curse_fields.h"

namespace {
namespace cf = curse_fields;
constexpr int kCurseRowBase = 12541000, kCurseRowCount = 140;
enum CurseSlot : int {
    kFan0 = 0,                            // 0..15  player fan-out, one per active root
    kAilA = 16, kAilB0 = 17, kAilC0 = 24, // 16, 17..23 chain, 24..30 ailment status rows
    kDrink = 31,                          // 趁你喝药
    kFlaskT = 32, kFlaskRearm = 33, kFlaskWeak = 34, kFlaskPoison = 35, kFlaskSleep = 36,
    kReviveT = 37, kReviveRearm = 38, kReviveDebuff = 39,
    kLowHp = 40, kStamT = 41, kStamSlow = 42, kGlance = 43,
    kLastLegs = 44, kSick0 = 45, kRoll = 47, kDusk = 48, kWinded = 49,   // kSick0..46: 带病上阵 poison, rot
    kAroma0 = 50,                         // 50..52 打了鸡血 shield on 头目 / 精英, one hit each
    kDesperate = 53, kRallyA = 54, kRallyB = 55,
    kFoeFan0 = 56,                        // 56..58 enemy fan-out, started by the correction row
    kAromaSpent = 59,                     // 打了鸡血 used up: the last shield hands over to it
    kSplit0 = 60,                         // 60..104 class copies of shared correction rows, five per split
};
constexpr int kFanMax = 16, kAromaMax = 3, kFoeFanMax = 3;
static_assert(kFan0 + kFanMax <= kAilA && kAilC0 + 7 <= kDrink && kWinded < kAroma0 && kAroma0 + kAromaMax <= kDesperate &&
              kFoeFan0 + kFoeFanMax <= kAromaSpent && kAromaSpent < kSplit0 && kSplit0 + 5 * ParamPatcher::kCurseSplitSets <= kCurseRowCount);
// Vanilla templates (Nightreign SpEffectParam).
constexpr int kTplAilA = 6820000, kTplAilB = 6820001;
// Per ailment: the option, the vanilla status row and its buildup field. The row's own power is
// the 中 text value; other tiers scale it by the same ratio vanilla uses between text and row.
const cf::Field* const kPowerFields[] = {&cf::bloodAttackPower, &cf::poizonAttackPower, &cf::diseaseAttackPower,
    &cf::freezeAttackPower, &cf::sleepAttackPower, &cf::madnessAttackPower, &cf::curseAttackPower};
constexpr int kAilmentOption[] = {abyss_curse::Bleed, abyss_curse::Poison, abyss_curse::Rot, abyss_curse::Frost,
    abyss_curse::Sleep, abyss_curse::Madness, abyss_curse::Death};
constexpr int kAilmentStatus[] = {6820302, 6820002, 6820102, 6820202, 6820502, 6820402, 6820602};
// Buildup per tier as the model shows it (轻 / 中 / 重), and the vanilla 中 text value.
constexpr int kAilmentText[][3] = {{30, 55, 80}, {35, 65, 95}, {30, 55, 80}, {30, 55, 80}, {25, 50, 75}, {25, 50, 75}, {20, 40, 60}};
constexpr int kTplDrink = 6850900, kTplRevive = 6851700, kTplReviveRearm = 6851702, kTplReviveDebuff = 6851703;
constexpr int kTplSleepStatus = 6820502, kTplWeak = 6851200, kTplLowHp = 6810100, kTplGlance = 8821000;
constexpr int kTplResist = 6850200;                           // all seven resistances -80 points
constexpr int kTplSick[] = {6851300, 6851400};                // below 85% HP: poison, rot buildup
constexpr int kTplRoll = 6850700, kTplDusk = 8771000, kTplWinded = 8813100;
constexpr int kTplRallyA = 3512, kTplRallyB = 3513;           // NR's 血泡泪: ends below 20% HP into a 30% heal
// 501000 (the 圣杯瓶 heal, goods 1001) carries state 625: it lands when the drink is swallowed.
// 2352 is the drinking motion itself (趁你喝药's own state), already on when the button is pressed.
constexpr int kStateFlaskHealed = 625;
constexpr int kTplAroma = 503500, kTplAromaAttack = 503501;   // NR 振奋香药: damage taken ×0.1, physical attack ×1.1
//  a removal
// never reaches teammates' copies, an add does, and nothing stopped a used-up enemy from being armed again. The shield rows
// share spCategory 1008, where a new row only replaces one of equal or higher categoryPriority and is refused otherwise
// (exe 0x140510bd0 / 0x140511450): tier k has priority k + 1, the used-up row 0. Every hit steps down by an add and the last
// one adds the used-up row, so the copies follow the owner, and arming again (the correction row added anew) is refused
// once the enemy took a hit. 1008 is otherwise only on players (near death 102180, 8970061 / 8970062).
constexpr int kAromaCategory = 1008;
// The relic bubble's look (vfx 5306 cloned with playCategory 0, regulation). 5306 is playCategory 3 at
// priority 21: any stronger body look on the enemy hid the bubble until it ended.
constexpr int kAromaVfx = 89795416;
constexpr size_t kShopMagnification = 36;                     // SHOP_LINEUP_PARAM_ST.value_Magnification (f32)
constexpr float kInflation[] = {1.15f, 1.30f, 1.50f};
constexpr float kFlaskRearmSeconds = .5f;   // the heal state is one instant, a drink counts once

template<class T> bool PutField(std::vector<uint8_t>& row, const cf::Field& f, T value) {
    if (f.offset + sizeof(T) > row.size()) return false;
    memcpy(row.data() + f.offset, &value, sizeof value);
    return true;
}
bool PutF(std::vector<uint8_t>& row, const cf::Field& f, float v) { return f.kind == cf::Kind::F32 && PutField(row, f, v); }
bool PutI(std::vector<uint8_t>& row, const cf::Field& f, int v) {
    switch (f.kind) {
    case cf::Kind::S32: case cf::Kind::U32: return PutField(row, f, int32_t(v));
    case cf::Kind::U16: return PutField(row, f, uint16_t(v));
    case cf::Kind::S16: return PutField(row, f, int16_t(v));
    case cf::Kind::U8: return PutField(row, f, uint8_t(v));
    case cf::Kind::S8: return PutField(row, f, int8_t(v));
    case cf::Kind::Bit:
        if (f.offset >= row.size()) return false;
        row[f.offset] = uint8_t(v ? row[f.offset] | (1u << f.bit) : row[f.offset] & ~(1u << f.bit));
        return true;
    default: return false;
    }
}
bool GetF(const std::vector<uint8_t>& row, const cf::Field& f, float& v) {
    if (f.kind != cf::Kind::F32 || f.offset + 4 > row.size()) return false;
    memcpy(&v, row.data() + f.offset, 4);
    return std::isfinite(v);
}
bool ScaleF(std::vector<uint8_t>& row, const cf::Field& f, double k) {
    float v = 0;
    if (!GetF(row, f, v)) return false;
    const double n = double(v) * k;
    return std::isfinite(n) && std::abs(n) < 1e30 && PutF(row, f, float(n));
}
const cf::Field* const kCutFields[] = {&cf::slashDamageCutRate, &cf::blowDamageCutRate, &cf::thrustDamageCutRate, &cf::neutralDamageCutRate,
    &cf::magicDamageCutRate, &cf::fireDamageCutRate, &cf::thunderDamageCutRate, &cf::darkDamageCutRate};
const cf::Field* const kRateFields[] = {&cf::physicsAttackRate, &cf::magicAttackRate, &cf::fireAttackRate, &cf::thunderAttackRate, &cf::darkAttackRate};
const cf::Field* const kAilDamageFields[] = {&cf::poisonDamageRate, &cf::diseaseDamageRate, &cf::bloodDamageRate,
    &cf::freezeDamageRate, &cf::sleepDamageRate, &cf::madnessDamageRate};
const cf::Field* const kResistPointFields[] = {&cf::changePoisonResistPoint, &cf::changeDiseaseResistPoint, &cf::changeBloodResistPoint,
    &cf::changeCurseResistPoint, &cf::changeFreezeResistPoint, &cf::changeSleepResistPoint, &cf::changeMadnessResistPoint};
// a u8 percent field (the ailment damage rates) times k, rounded, kept in 0..255
bool ScaleRate(std::vector<uint8_t>& row, const cf::Field& f, double k) {
    if (f.kind != cf::Kind::U8 || f.offset >= row.size() || !std::isfinite(k)) return false;
    return PutI(row, f, int(std::clamp(std::lround(row[f.offset] * k), 0L, 255L)));
}
bool SetAll(std::vector<uint8_t>& row, const cf::Field* const* fields, size_t n, float v) {
    for (size_t i = 0; i < n; ++i) if (!PutF(row, *fields[i], v)) return false;
    return true;
}
// A copy that no longer shows the vanilla icon, text or effect (rows the player never sees).
bool Quiet(std::vector<uint8_t>& row) {
    return PutI(row, cf::iconId, -1) && PutI(row, cf::spEffectTextId_1, -1) && PutI(row, cf::vfxId, -1) &&
        PutI(row, cf::displayIconForPermamentEffect, 0);
}

// Enemy classes by correction group (NR ChaosCorrect group IDs; blocks of ten by tier, checked against
// NpcParam.chaosMatchingCorrectParamId): 普通 = 7700–7729 and 7770–7779 (玛丽丝的水母); 头目和精英 =
// 7740–7749 (野外和监牢头目) and the top regular block 7730–7739 (Omen, banished and Leyndell knights);
// 夜晚头目 = 7750–7759 and 7781 — 头目和精英 and 夜晚头目 take every 头目 curse alike, 夜晚头目 is
// its own class only for the night boss factor; 夜王 = 7760–7769 and the three raid versions.
// 罪人 = 7780 (夜晚入侵者, its own five rows): out of 头目和精英 — no 头目加班,
// 回光返照 or 打了鸡血 on top of its native ×1.5 / ×1.3 rows and its own 罪人 curses; 每个敌人都有的 stays.
enum Foe : int { kTrash, kBoss, kLord, kUnknown, kNight, kSinner };
Foe FoeOf(int group) {
    if ((group >= 7700 && group <= 7729) || (group >= 7770 && group <= 7779)) return kTrash;
    if ((group >= 7750 && group <= 7759) || group == 7781) return kNight;
    if (group >= 7730 && group <= 7749) return kBoss;
    if (group == 7780) return kSinner;
    if ((group >= 7760 && group <= 7769) || group == 98810 || group == 98815 || group == 98820) return kLord;
    return kUnknown;
}
// 夜王觉醒 merged into 头目加班, so 夜王 rows take the 头目 option
int ClassOption(Foe f) { return f == kTrash ? abyss_curse::Trash : f == kBoss || f == kNight || f == kLord ? abyss_curse::Boss : -1; }
// The enemy roots in fan-out order. Each class takes a suffix of this list (头目和精英 ⊃ everyone),
// so one chain serves them all: a class starts at its first root.
struct FoeRoot { int slot; unsigned classes; };
constexpr unsigned kBossFoes = (1u << kBoss) | (1u << kNight);
constexpr unsigned kAllFoes = (1u << kTrash) | kBossFoes | (1u << kLord) | (1u << kUnknown) | (1u << kSinner);
int FoeRoots(const abyss_curse::Spec& c, FoeRoot (&out)[kFoeFanMax]) {
    int n = 0;
    if (c.Tier(abyss_curse::Rally)) out[n++] = {kRallyA, kBossFoes};
    if (const int t = c.Tier(abyss_curse::Aroma)) out[n++] = {kAroma0 + t - 1, kBossFoes};
    if (c.Tier(abyss_curse::Desperate)) out[n++] = {kDesperate, kAllFoes};
    return n;
}
int FoeEntry(const abyss_curse::Spec& c, Foe f) {
    FoeRoot roots[kFoeFanMax];
    const int n = FoeRoots(c, roots);
    for (int k = 0; k < n; ++k) if (roots[k].classes & (1u << f)) return kCurseRowBase + kFoeFan0 + k;
    return -1;
}
}  // namespace

// What needs correction rows of its own: the classes, and the scarabs out of 普通 (same curses, their own HP past 深渊 20).
int ParamPatcher::CurseClass(int group) { return group == shenyuan::kScarabGroup ? 100 : FoeOf(group); }
int ParamPatcher::CurseSplitRow(int set) { return kCurseRowBase + kSplit0 + 5 * set; }

// The enemy row a correction group's targets take at this 深渊 strength (before class curses).
bool ParamPatcher::CurseSource(int group, const int (&ids)[5], std::vector<uint8_t>& out) const {
    const auto& sp = tables_[kSpEffect];
    auto copy = [&](int id, std::vector<uint8_t>& row) {
        row.resize(sp.rowSize);
        const uint8_t* at = sp.Row(id);
        return at && CopyBytes(row.data(), at, sp.rowSize);
    };
    const int s = curse_.Strength();
    const shenyuan::DepthStep d = shenyuan::StepOf(s);
    if (!copy(ids[d.lo], out)) return false;
    if (d.t > 0) {   // half way between two 深夜 rows
        std::vector<uint8_t> hi;
        if (!copy(ids[d.lo + 1], hi)) return false;
        const double t = d.t;
        auto mix = [&](const FloatField& f) {
            double a = 0, b = 0;
            if (!ReadFloat(out.data(), f, a) || !ReadFloat(hi.data(), f, b)) return false;
            const double v = a > 0 && b > 0 ? a * std::pow(b / a, t) : a + (b - a) * t;
            const float x = float(v);
            memcpy(out.data() + f.offset, &x, sizeof x);
            return true;
        };
        bool ok = mix(kHealthField) && mix(kToughnessField) && mix(kSaReceiveField);
        for (const auto& f : kAttackFields) ok = mix(f) && ok;
        for (const auto& f : kResistanceFields) ok = mix(f) && ok;
        return ok;
    }
    if (!d.past) return true;
    const double poise = 1.0 + shenyuan::PoiseBonus(curse_.Level()) / 100.0;   // the full level, past the 深渊 20 cap too
    auto scale = [&](const FloatField& f, double k) {
        double v = 0;
        if (!ReadFloat(out.data(), f, v)) return false;
        const double x = v * k;
        if (!std::isfinite(x) || x > std::numeric_limits<float>::max()) return false;
        const float y = float(x);
        memcpy(out.data() + f.offset, &y, sizeof y);
        return true;
    };
    const shenyuan::Mult k = shenyuan::PastScale(d.past, curse_.Eased());   // levels past 深渊 50 at the eased rates
    const double hp = group == shenyuan::kScarabGroup ? shenyuan::ScarabHp(d.past, curse_.Eased()) : k.hp;
    bool ok = scale(kHealthField, hp) && scale(kToughnessField, 1.0 / poise) && scale(kSaReceiveField, 1.0 / poise);
    for (const auto& f : kAttackFields) ok = scale(f, k.atk) && ok;
    for (size_t i = 0; i < std::size(kResistanceFields); ++i)
        ok = scale(kResistanceFields[i], baseline_.resistanceDirection[i] >= 0 ? poise : 1.0 / poise) && ok;
    return ok;
}

// The class curses and 稳如老狗 on one target row, and the class's enemy fan-out.
bool ParamPatcher::CurseScale(std::vector<uint8_t>& row, int group, bool laterDay) const {
    const Foe cls = FoeOf(group);
    const int opt = ClassOption(cls);
    //  (数值太高会出问题): the class curses no longer raise HP; damage dealt +10% and damage taken -10% a tier
    const int ct = opt >= 0 ? curse_.Tier(opt) : 0;
    double atk = 1.0 + .10 * ct, cut = 1.0 - .10 * ct;
    // from day 2 every enemy, and the night bosses and nightlords always, a little more on top
    auto stage = [&](const shenyuan::Stage& st) { atk *= st.atk; cut *= st.cut; };
    if (laterDay && cls != kUnknown) stage(shenyuan::kLaterDays);
    if (cls == kNight) stage(shenyuan::kNightBoss);
    if (cls == kLord) stage(shenyuan::kNightlord);
    // 稳如老狗: the poise damage the row lets through (saReceiveDamageRate), not the flinch toughness
    const double steady = 1.0 - .15 * curse_.Tier(abyss_curse::Steady);
    auto scale = [&](const FloatField& f, double k) {
        if (k == 1.0) return true;
        double v = 0;
        if (!ReadFloat(row.data(), f, v)) return false;
        const double x = v * k;
        if (!std::isfinite(x) || x > std::numeric_limits<float>::max()) return false;
        const float y = float(x);
        memcpy(row.data() + f.offset, &y, sizeof y);
        return true;
    };
    bool ok = scale(kSaReceiveField, steady);
    for (const auto& f : kAttackFields) ok = scale(f, atk) && ok;
    if (cut != 1.0) for (const cf::Field* f : kCutFields) ok = ScaleF(row, *f, cut) && ok;
    //the same cut on the six ailment damage rates (u8 percent, 100 = as is), and 百毒不侵 on
    // every enemy on top
    const double ail = cut * (1.0 - .10 * curse_.Tier(abyss_curse::Immune));
    if (ail != 1.0) for (const cf::Field* f : kAilDamageFields) ok = ScaleRate(row, *f, ail) && ok;
    // The row starts its class's enemy curses once, on arrival. A row with its own periodic effect
    // keeps it (none of the deep-night rows has one).
    if (const int entry = FoeEntry(curse_, cls); entry >= 0) {
        int32_t cycle = 0;
        memcpy(&cycle, row.data() + cf::cycleOccurrenceSpEffectId.offset, sizeof cycle);
        if (cycle <= 0) ok = ok && PutF(row, cf::motionInterval, 3600.f) && PutI(row, cf::cycleOccurrenceSpEffectId, entry);
    }
    return ok;
}

// 通货膨胀: every lineup row's price multiplier, on ShopLineupParam (found on first use; prices stay
// as they are when it cannot be found, the rest of the run is unaffected).
bool ParamPatcher::ApplyCurseShop() {
    curseShopRows_ = 0;
    const int t = curse_.Tier(abyss_curse::Inflation);
    if (!t) return true;
    if (!tables_[kShopLineup].base) LocateOptional(kShopLineup);
    const auto& shop = tables_[kShopLineup];
    if (!shop.live || !shop.writable) { curseShopMissing_ = true; return true; }
    curseShopMissing_ = false;
    for (int i = 0; i < shop.rows; ++i) {
        uint8_t* row = shop.base + shop.firstData + size_t(i) * shop.rowSize;
        float v = 0;
        if (!CopyBytes(&v, row + kShopMagnification, sizeof v) || !std::isfinite(v) || v <= 0) continue;
        const float n = v * kInflation[t - 1];
        if (!Write(kShopLineup, row + kShopMagnification, &n, sizeof n)) { report_ = "curse: shop price write refused"; return false; }
        ++curseShopRows_;
    }
    return true;
}

// 扶不起: the three revive thresholds (GameSystemCommonParam, 40 / 90 / 240 in vanilla) ×1.25 / 1.5 / 2.
// Found on first use like the shop; without it the run goes on with vanilla reviving.
bool ParamPatcher::ApplyCurseSystem() {
    curseSystemRows_ = 0;
    const int t = curse_.Tier(abyss_curse::HardRevive);
    if (!t) return true;
    if (!tables_[kSystemCommon].base) LocateOptional(kSystemCommon);
    const auto& sys = tables_[kSystemCommon];
    if (!sys.live || !sys.writable || sys.rowSize != cf::kSystemRowSize) { curseSystemMissing_ = true; return true; }
    curseSystemMissing_ = false;
    uint8_t* row = sys.Row(0);
    const double k[] = {1.25, 1.5, 2.0};
    for (size_t offset : cf::kSystemRevive) {
        int32_t v = 0;
        if (!row || !CopyBytes(&v, row + offset, sizeof v) || v <= 0) continue;
        const int32_t n = int32_t(std::lround(v * k[t - 1]));
        if (!Write(kSystemCommon, row + offset, &n, sizeof n)) { report_ = "curse: revive threshold write refused"; return false; }
        curseSystemRows_ = 1;
    }
    return true;
}

// 万人迷: besides the carrier's sight / hearing ×1.3, every NpcThinkParam row
// chases twice as far from home (maxBackhomeDist / backhomeDist / backhomeBattleDist, u16 m) and keeps a lost target twice
// as long (searchTargetLv1 / Lv2ForgetTime, SightTargetForgetTime, SoundTargetForgetTime, MemoryTargetForgetTime, f32 s).
// Offsets from the NR NpcThinkParam.xml at regulation 10350000 (row 228 bytes). Zero stays zero. Found on first use like
// the shop; without it only the sight / hearing part works.
namespace npc_think {
inline constexpr size_t kRowSize = 228;
inline constexpr size_t kForget[] = {20, 24, 32, 72, 160};
inline constexpr size_t kHome[] = {60, 62, 64};
inline constexpr double kChase = 2.0;
}
bool ParamPatcher::ApplyCurseChase() {
    curseThinkRows_ = 0;
    if (!curse_.Tier(abyss_curse::Charm)) return true;
    if (!tables_[kNpcThink].base) LocateOptional(kNpcThink);
    const auto& th = tables_[kNpcThink];
    if (!th.live || !th.writable || th.rowSize != npc_think::kRowSize) { curseThinkMissing_ = true; return true; }
    curseThinkMissing_ = false;
    for (int i = 0; i < th.rows; ++i) {
        uint8_t* row = th.base + th.firstData + size_t(i) * th.rowSize;
        bool any = false;
        for (size_t off : npc_think::kForget) {
            float v = 0;
            if (!CopyBytes(&v, row + off, sizeof v) || !std::isfinite(v) || v <= 0) continue;
            const float n = float(v * npc_think::kChase);
            if (!Write(kNpcThink, row + off, &n, sizeof n)) { report_ = "curse: chase write refused"; return false; }
            any = true;
        }
        for (size_t off : npc_think::kHome) {
            uint16_t v = 0;
            if (!CopyBytes(&v, row + off, sizeof v) || !v) continue;
            const uint16_t n = uint16_t(std::min<long>(65535, std::lround(v * npc_think::kChase)));
            if (n == v) continue;
            if (!Write(kNpcThink, row + off, &n, sizeof n)) { report_ = "curse: chase write refused"; return false; }
            any = true;
        }
        curseThinkRows_ += any ? 1 : 0;
    }
    return true;
}

// Player and enemy rows: H and the roots it fans out, the enemy roots and their fan-out, planned
// whole before anything is written.
bool ParamPatcher::ApplyCursePlayer() {
    if (!curse_.on) return true;
    const auto& sp = tables_[kSpEffect];
    if (!sp.live || !sp.writable || sp.rowSize != cf::kRowSize) { report_ = "curse: SpEffect table unavailable"; return false; }
    struct Planned { uint8_t* at; std::vector<uint8_t> before, bytes; };
    std::vector<Planned> plan;
    auto vanilla = [&](int id, std::vector<uint8_t>& row) {
        row.resize(sp.rowSize);
        const uint8_t* at = sp.Row(id);
        return at && CopyBytes(row.data(), at, sp.rowSize);
    };
    auto stage = [&](int id, std::vector<uint8_t> bytes) {
        uint8_t* at = sp.Row(id);
        Planned p{at, std::vector<uint8_t>(sp.rowSize), std::move(bytes)};
        if (!at || !CopyBytes(p.before.data(), at, sp.rowSize)) return false;
        plan.push_back(std::move(p));
        return true;
    };
    auto id = [](int slot) { return kCurseRowBase + slot; };
    const auto& c = curse_;
    std::vector<int> roots;   // root SpEffect IDs in fan-out order
    std::vector<uint8_t> row;
    bool ok = true;

    // ---- 敏感体质: one shared damage trigger, then each active ailment's status row 0.1 s apart
    std::vector<int> ails;
    for (int k = 0; k < 7; ++k) if (c.Tier(kAilmentOption[k])) ails.push_back(k);
    if (!ails.empty()) {
        ok = ok && vanilla(kTplAilA, row) && PutI(row, cf::replaceSpEffectId, id(kAilB0)) && stage(id(kAilA), row);
        for (size_t j = 0; ok && j < ails.size(); ++j) {
            const int k = ails[j], t = c.Tier(kAilmentOption[k]);
            ok = vanilla(kTplAilB, row) && PutI(row, cf::cycleOccurrenceSpEffectId, id(kAilC0 + int(j))) &&
                PutI(row, cf::replaceSpEffectId, j + 1 < ails.size() ? id(kAilB0 + int(j) + 1) : id(kAilA)) && stage(id(kAilB0 + int(j)), row);
            std::vector<uint8_t> status;
            int32_t power = 0;
            ok = ok && vanilla(kAilmentStatus[k], status) && kPowerFields[k]->offset + 4 <= status.size();
            if (!ok) break;
            memcpy(&power, status.data() + kPowerFields[k]->offset, 4);
            const int scaled = int(std::lround(double(power) * kAilmentText[k][t - 1] / kAilmentText[k][1]));
            ok = power > 0 && PutI(status, *kPowerFields[k], scaled) && stage(id(kAilC0 + int(j)), status);
        }
        roots.push_back(id(kAilA));
    }
    // ---- 趁你喝药: damage taken while drinking (vanilla 6850900 is +45%)
    if (const int t = c.Tier(abyss_curse::DrinkDamage)) {
        const float cut[] = {1.25f, 1.45f, 1.65f};
        ok = ok && vanilla(kTplDrink, row) && SetAll(row, kCutFields, std::size(kCutFields), cut[t - 1]) && stage(id(kDrink), row);
        roots.push_back(id(kDrink));
    }
    // ---- after a drink (药后乏力 5 s, 三分毒 10 s, 昏睡红茶 sleep buildup): the revive trigger's pattern
    // on the heal's own state, so it fires when the flask is swallowed. Each effect adds the next on
    // its arrival (one cycle at t=0, the interval outlasts the row).
    const int sleepTier = c.Tier(abyss_curse::FlaskSleep), weakTier = c.Tier(abyss_curse::FlaskWeak),
        poisonTier = c.Tier(abyss_curse::FlaskPoison);
    if (sleepTier || weakTier || poisonTier) {
        std::vector<int> after;
        if (weakTier) after.push_back(kFlaskWeak);
        if (poisonTier) after.push_back(kFlaskPoison);
        if (sleepTier) after.push_back(kFlaskSleep);
        ok = ok && vanilla(kTplRevive, row) && PutI(row, cf::invocationConditionsStateChange1, kStateFlaskHealed) &&
            PutI(row, cf::cycleOccurrenceSpEffectId, id(after[0])) && PutI(row, cf::replaceSpEffectId, id(kFlaskRearm)) && stage(id(kFlaskT), row);
        ok = ok && vanilla(kTplReviveRearm, row) && PutF(row, cf::effectEndurance, kFlaskRearmSeconds) &&
            PutI(row, cf::replaceSpEffectId, id(kFlaskT)) && stage(id(kFlaskRearm), row);
        for (size_t j = 0; ok && j < after.size(); ++j) {
            const int next = j + 1 < after.size() ? id(after[j + 1]) : -1;
            auto link = [&](float seconds) {
                return PutF(row, cf::motionInterval, next > 0 ? 2 * seconds : 0.f) && PutI(row, cf::cycleOccurrenceSpEffectId, next);
            };
            if (after[j] == kFlaskWeak)
                ok = vanilla(kTplWeak, row) && Quiet(row) && PutF(row, cf::conditionHp, -1.f) && PutF(row, cf::effectEndurance, 5.f) &&
                    SetAll(row, kRateFields, std::size(kRateFields), 1.f - .05f * weakTier) && link(5.f) && stage(id(kFlaskWeak), row);
            else if (after[j] == kFlaskPoison) {
                ok = vanilla(kTplResist, row) && PutF(row, cf::effectEndurance, 10.f) && link(10.f);
                for (const auto* f : kResistPointFields) ok = ok && PutI(row, *f, -40 * poisonTier);
                ok = ok && stage(id(kFlaskPoison), row);
            } else   // the status row is always last and keeps its own cycle
                ok = vanilla(kTplSleepStatus, row) && PutI(row, cf::sleepAttackPower, 40 * sleepTier) && stage(id(kFlaskSleep), row);
        }
        roots.push_back(id(kFlaskT));
    }
    // ---- 元气大伤 / 一蹶不振: vanilla revive debuff (60 s, -25% max HP) at -15 / -25 / -35% max HP
    // and -10 / -20 / -30% damage dealt, one trigger for both
    const int reviveTier = c.Tier(abyss_curse::Revive), slumpTier = c.Tier(abyss_curse::Slump);
    if (reviveTier || slumpTier) {
        const float hp[] = {.85f, .75f, .65f};
        ok = ok && vanilla(kTplRevive, row) && PutI(row, cf::cycleOccurrenceSpEffectId, id(kReviveDebuff)) &&
            PutI(row, cf::replaceSpEffectId, id(kReviveRearm)) && stage(id(kReviveT), row);
        ok = ok && vanilla(kTplReviveRearm, row) && PutI(row, cf::replaceSpEffectId, id(kReviveT)) && stage(id(kReviveRearm), row);
        ok = ok && vanilla(kTplReviveDebuff, row) && PutF(row, cf::maxHpRate, reviveTier ? hp[reviveTier - 1] : 1.f) &&
            SetAll(row, kRateFields, std::size(kRateFields), 1.f - .10f * slumpTier) && (reviveTier || Quiet(row)) && stage(id(kReviveDebuff), row);
        roots.push_back(id(kReviveT));
    }
    // ---- 强弩之末 (越残越脆 merged in): at or below half HP, damage taken +10 / +15 / +20% (the old 越残越脆 row)
    // and damage dealt -10 / -15 / -20% (vanilla 6851200's pattern)
    if (const int t = c.Tier(abyss_curse::LastLegs)) {
        const float cut[] = {1.10f, 1.15f, 1.20f}, rate[] = {.90f, .85f, .80f};
        ok = ok && vanilla(kTplLowHp, row) && PutF(row, cf::conditionHp, 50.f) && SetAll(row, kCutFields, std::size(kCutFields), cut[t - 1]) &&
            stage(id(kLowHp), row);
        roots.push_back(id(kLowHp));
        ok = ok && vanilla(kTplWeak, row) && Quiet(row) && PutF(row, cf::conditionHp, 50.f) &&
            SetAll(row, kRateFields, std::size(kRateFields), rate[t - 1]) && stage(id(kLastLegs), row);
        roots.push_back(id(kLastLegs));
    }
    // 身体被掏空: c0000.hks sees this marker and applies the timed row once per depletion.
    if (c.Tier(abyss_curse::Overdraw)) {
        ok = ok && vanilla(kTplLowHp, row) && SetAll(row, kCutFields, std::size(kCutFields), 1.f) &&
            PutF(row, cf::conditionHp, -1.f) && stage(id(kStamT), row);
        ok = ok && PutF(row, cf::effectEndurance, 2.f) &&
            PutI(row, cf::staminaRecoverChangeSpeed, -20) && stage(id(kStamSlow), row);
        roots.push_back(id(kStamT));
    }
    // ---- 气短: damage taken +5 / +10 / +15% below half stamina (vanilla 8813100 is +10%)
    if (const int t = c.Tier(abyss_curse::Winded)) {
        ok = ok && vanilla(kTplWinded, row) && SetAll(row, kCutFields, std::size(kCutFields), 1.f + .05f * t) && stage(id(kWinded), row);
        roots.push_back(id(kWinded));
    }
    // ---- 滚出破绽: damage taken right after a roll (vanilla 6850700 is +45%; +15 / +30 / +45%)
    if (const int t = c.Tier(abyss_curse::RollOpen)) {
        const float cut[] = {1.15f, 1.30f, 1.45f};
        ok = ok && vanilla(kTplRoll, row) && SetAll(row, kCutFields, std::size(kCutFields), cut[t - 1]) && stage(id(kRoll), row);
        roots.push_back(id(kRoll));
    }
    // ---- 带病上阵 (poison, vanilla 6851300) and 病上加病 (rot, 6851400) while HP is not full (two options)
    for (int k = 0; k < 2; ++k) {
        if (!c.Tier(k ? abyss_curse::RotSick : abyss_curse::Sickly)) continue;
        ok = ok && vanilla(kTplSick[k], row) && stage(id(kSick0 + k), row);
        roots.push_back(id(kSick0 + k));
    }
    // ---- 夜长梦多: the deep-night row as it is (state 2120 raises damage taken towards nightfall)
    if (c.Tier(abyss_curse::Dusk)) {
        ok = ok && vanilla(kTplDusk, row) && stage(id(kDusk), row);
        roots.push_back(id(kDusk));
    }
    // ---- 刮痧: the weapon affix "attacks occasionally graze the target" at 3 / 5 / 8%
    if (const int t = c.Tier(abyss_curse::Graze)) {
        const int chance[] = {3, 5, 8};
        ok = ok && vanilla(kTplGlance, row) && PutI(row, cf::randomChanceValue, chance[t - 1]) && stage(id(kGlance), row);
        roots.push_back(id(kGlance));
    }

    // ---- enemy rows (the correction rows start them; see CurseScale)
    // 打了鸡血: NR's own 振奋香药 made permanent; a hit removes it and adds the next, so tier n blocks n hits.
    if (const int t = c.Tier(abyss_curse::Aroma)) {
        float attack = 1.f;
        ok = ok && vanilla(kTplAromaAttack, row) && GetF(row, cf::physicsAttackRate, attack);
        for (int k = 0; k < t && ok; ++k) {
            ok = vanilla(kTplAroma, row) && PutF(row, cf::effectEndurance, -1.f) && PutI(row, cf::stateInfo, 0) &&
                PutI(row, cf::deleteCriteriaDamage, 12) && PutI(row, cf::replaceSpEffectId, id(k ? kAroma0 + k - 1 : kAromaSpent)) &&
                PutF(row, cf::physicsAttackRate, attack) && PutI(row, cf::iconId, -1) && PutI(row, cf::spEffectTextId_1, -1) &&
                PutI(row, cf::effectTargetSelf, 1) && PutI(row, cf::effectTargetAI, 1) && PutI(row, cf::effectTargetLive, 1) &&
                PutI(row, cf::spCategory, kAromaCategory) && PutI(row, cf::categoryPriority, k + 1) && PutI(row, cf::vfxId, kAromaVfx) &&
                stage(id(kAroma0 + k), row);
        }
        // used up: no look, no numbers, priority 0
        ok = ok && vanilla(kTplAroma, row) && Quiet(row) && SetAll(row, kCutFields, std::size(kCutFields), 1.f) &&
            PutF(row, cf::effectEndurance, -1.f) && PutI(row, cf::stateInfo, 0) && PutI(row, cf::deleteCriteriaDamage, 0) &&
            PutI(row, cf::replaceSpEffectId, -1) && PutI(row, cf::effectTargetSelf, 1) && PutI(row, cf::effectTargetAI, 1) &&
            PutI(row, cf::effectTargetLive, 1) && PutI(row, cf::spCategory, kAromaCategory) && PutI(row, cf::categoryPriority, 0) &&
            stage(id(kAromaSpent), row);
    }
    // 狗急跳墙: attack +10 / +20 / +30% at or below half HP
    if (const int t = c.Tier(abyss_curse::Desperate)) {
        ok = ok && vanilla(kTplWeak, row) && Quiet(row) && PutF(row, cf::conditionHp, 50.f) &&
            SetAll(row, kRateFields, std::size(kRateFields), 1.f + .10f * t) && PutI(row, cf::effectTargetSelf, 1) &&
            PutI(row, cf::effectTargetAI, 1) && PutI(row, cf::effectTargetLive, 1) && stage(id(kDesperate), row);
    }
    // 回光返照 (头目和精英): 血泡泪's pair. A ends the first time HP falls to half and hands over to B, a one-off
    // heal of 10 / 20 / 30%. Neither row is dropped when the enemy idles (isWaitModeDelete).
    if (const int t = c.Tier(abyss_curse::Rally)) {
        ok = ok && vanilla(kTplRallyA, row) && Quiet(row) && PutF(row, cf::effectEndurance, -1.f) && PutF(row, cf::conditionHpRate, 50.f) &&
            PutI(row, cf::replaceSpEffectId, id(kRallyB)) && PutI(row, cf::isWaitModeDelete, 0) && stage(id(kRallyA), row);
        ok = ok && vanilla(kTplRallyB, row) && PutF(row, cf::conditionHp, 51.f) && PutF(row, cf::changeHpRate, -10.f * t) &&
            PutI(row, cf::isWaitModeDelete, 0) && stage(id(kRallyB), row);
    }
    {
        FoeRoot foes[kFoeFanMax];
        const int n = FoeRoots(c, foes);
        for (int k = 0; k < n && ok; ++k)
            ok = vanilla(kTplAilB, row) && PutI(row, cf::cycleOccurrenceSpEffectId, id(foes[k].slot)) &&
                PutI(row, cf::replaceSpEffectId, k + 1 < n ? id(kFoeFan0 + k + 1) : -1) && PutI(row, cf::effectTargetSelf, 1) &&
                PutI(row, cf::effectTargetAI, 1) && PutI(row, cf::effectTargetLive, 1) && stage(id(kFoeFan0 + k), row);
    }
    if (!ok || int(roots.size()) > kFanMax) { report_ = "curse: player row template missing or field outside the row"; return false; }
    // ---- fan-out: each 0.1 s row adds one root on arrival and hands over to the next
    for (size_t j = 0; j < roots.size(); ++j) {
        ok = ok && vanilla(kTplAilB, row) && PutI(row, cf::cycleOccurrenceSpEffectId, roots[j]) &&
            PutI(row, cf::replaceSpEffectId, j + 1 < roots.size() ? id(kFan0 + int(j) + 1) : -1) && stage(id(kFan0 + int(j)), row);
    }
    // ---- H: the static curses and the fan-out on arrival
    std::vector<uint8_t> h;
    ok = ok && vanilla(abyss_curse::kCarrierSpEffect, h);
    // 药石无医 (兑水 merged in): every heal ×0.85 / 0.75 / 0.65, other heals through hpRecoverRate (H's own 其它恢复
    // boost goes) and the flask through changeHpEstusFlaskCorrectRate (vanilla 6840100 is 0.85)
    const double heal[] = {1, .85, .75, .65};
    const int cure = c.Tier(abyss_curse::NoCure);
    ok = ok && PutF(h, cf::hpRecoverRate, float(heal[cure]));
    if (cure) ok = ok && ScaleF(h, cf::changeHpEstusFlaskCorrectRate, heal[cure]);
    if (const int t = c.Tier(abyss_curse::Frail)) for (const auto* f : kResistPointFields) ok = ok && PutI(h, *f, -40 * t);
    if (const int t = c.Tier(abyss_curse::Ailing)) {
        const int rate[] = {115, 125, 140};
        for (const auto* f : kAilDamageFields) ok = ok && PutI(h, *f, rate[t - 1]);
    }
    if (const int t = c.Tier(abyss_curse::Paper)) ok = ok && ScaleF(h, cf::toughnessDamageCutRate, 1.0 + .10 * t);
    if (c.Tier(abyss_curse::Breath)) ok = ok && PutI(h, cf::staminaRecoverChangeSpeed, -7);
    if (c.Tier(abyss_curse::Rusty)) ok = ok && ScaleF(h, cf::characterSkillCooldownReduction, 1.2);
    if (c.Tier(abyss_curse::Charm)) ok = ok && ScaleF(h, cf::sightSearchEnemyRate, 1.3) && ScaleF(h, cf::hearingSearchEnemyRate, 1.3);
    if (const int t = c.Tier(abyss_curse::Weak)) ok = ok && ScaleF(h, cf::maxHpRate, 1.0 - .05 * t);
    if (const int t = c.Tier(abyss_curse::Strain)) ok = ok && ScaleF(h, cf::consumeStaminaRate, 1.0 + .10 * t);
    if (const int t = c.Tier(abyss_curse::Unlucky)) {   // item discovery is additive (vanilla +0.2 = +20%)
        float v = 0;
        ok = ok && GetF(h, cf::itemDropRate, v) && PutF(h, cf::itemDropRate, v - .15f * t);
    }
    if (const int t = c.Tier(abyss_curse::Soaked)) ok = ok && ScaleF(h, cf::rainDamageCorrection, 1.0 + .5 * t);   // ×1.5 / 2 / 2.5 (vanilla deep night ×2)
    if (!roots.empty()) ok = ok && PutF(h, cf::motionInterval, 3600.f) && PutI(h, cf::cycleOccurrenceSpEffectId, id(kFan0));
    ok = ok && stage(abyss_curse::kCarrierSpEffect, h);
    if (!ok) { report_ = "curse: carrier row field outside the row"; return false; }
    for (const auto& p : plan)
        if (!EqualBytes(p.at, p.before.data(), p.before.size()) || !Write(kSpEffect, p.at, p.bytes.data(), p.bytes.size())) {
            report_ = "curse: player row changed before the write"; return false;
        }
    curseRows_ = plan.size();
    return true;
}

// 召唤物强度 (
//SpEffectParam 20109940 is a neutral regulation row (the family's
// depth row 296530 with 1.0 rates: permanent, on self) that the player side's summons wear from NpcParam: the Revenant family
// (137030000 / 143400000 / 149610000 spEffectID5, on top of their native depth rows 296530..) and 灵体布莱泽 (20109910
// spEffectID4). A 深渊 run puts a quarter of the level's enemy strength into it, the 深渊 page's
// (shenyuan::Strength of the run strength, 手动强度 included): maxHpRate 1 + (a - 1) / 4 and the five attack power rates
// 1 + (b - 1) / 4, the fields the enemy strength rows carry; no curses, no day-2 factor. A regulation without the row: nothing.
// The journal puts the row back with every other 深渊 row.
namespace summon_row {
inline constexpr int kId = 20109940;
inline constexpr double kShare = .25;
}
bool ParamPatcher::ApplyCurseSummon() {
    curseSummonHp_ = curseSummonAtk_ = 0;
    uint8_t* row = tables_[kSpEffect].Row(summon_row::kId);
    if (!row) return true;
    const shenyuan::Mult m = shenyuan::Strength(curse_.Strength(), curse_.Eased());
    const float hp = float(1 + summon_row::kShare * (m.hp - 1)), atk = float(1 + summon_row::kShare * (m.atk - 1));
    if (!std::isfinite(hp) || !std::isfinite(atk) || hp < 1 || atk < 1) { report_ = "curse: summon strength out of range"; return false; }
    if (!Write(kSpEffect, row + kHealthField.offset, &hp, sizeof hp)) { report_ = "curse: summon strength write refused"; return false; }
    for (const auto& f : kAttackFields)
        if (!Write(kSpEffect, row + f.offset, &atk, sizeof atk)) { report_ = "curse: summon strength write refused"; return false; }
    curseSummonHp_ = hp; curseSummonAtk_ = atk;
    return true;
}
