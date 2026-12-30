// 深渊 PARAM transaction on a real SpEffectParam (the staged regulation, curse slots present):
// every option alone and a full board apply, write the carrier and its rows, and restore byte-exact.
// Also: shop prices, revive thresholds, the shield chain, the class copies of shared correction rows
// (a night boss no longer reads the rat's row) and the after-drink trigger state.
#include <windows.h>
#include "param_patch.h"
#include "curse_fields.h"
#include "abyss_coop_protocol.h"
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>
using Bytes = std::vector<uint8_t>;
namespace cf = curse_fields;
static int checks = 0;
static void Check(bool ok, const std::string& text) { ++checks; if (!ok) throw std::runtime_error(text); }
static Bytes Load(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) throw std::runtime_error("cannot read " + p.string());
    return Bytes(std::istreambuf_iterator<char>(f), {});
}
struct Memory {
    uint8_t* p = nullptr; size_t n = 0;
    explicit Memory(const Bytes& b) : n(b.size()) { p = (uint8_t*)VirtualAlloc(nullptr, n, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); memcpy(p, b.data(), n); }
    ~Memory() { VirtualFree(p, 0, MEM_RELEASE); }
    std::span<uint8_t> Span() { return {p, n}; }
    bool Equals(const Bytes& b) const { return n == b.size() && !memcmp(p, b.data(), n); }
};
struct Entry { int32_t id; uint32_t pad; uint64_t data, name; };
static const uint8_t* Row(const Memory& m, int id) {
    const uint16_t count = *reinterpret_cast<const uint16_t*>(m.p + 10);
    for (int i = 0; i < count; ++i) { Entry e; memcpy(&e, m.p + 64 + i * sizeof(Entry), sizeof e); if (e.id == id) return m.p + e.data; }
    return nullptr;
}
template <class T> static T Get(const uint8_t* row, const cf::Field& f) { T v; memcpy(&v, row + f.offset, sizeof v); return v; }
// physicsAttackPowerRate (schema_fields.h kAttackFields[0], offset 72), the field the class curses scale
static float AtkRate(const uint8_t* row) { float v; memcpy(&v, row + 72, sizeof v); return v; }
//  万人迷: raw-test has no NpcThinkParam, so a table of its shape (228-byte rows, the NR type string); every 7th row
// has no home distance (zero stays zero).
static constexpr size_t kThinkForget[] = {20, 24, 32, 72, 160}, kThinkHome[] = {60, 62, 64};
static Bytes ThinkTable(int rows) {
    const size_t dir = 0x40 + size_t(rows) * sizeof(Entry), first = (dir + 15) / 16 * 16, rowSize = 228, type = first + size_t(rows) * rowSize;
    const char name[] = "NPC_THINK_PARAM_ST";
    Bytes b(type + sizeof name + 7, 0);
    const uint32_t names = uint32_t(type);
    memcpy(b.data(), &names, 4);
    const uint16_t count = uint16_t(rows);
    memcpy(b.data() + 0xA, &count, 2);
    const uint64_t typeAt = type;
    memcpy(b.data() + 0x10, &typeAt, 8);
    for (int i = 0; i < rows; ++i) {
        const Entry e{1000 + i, 0, first + size_t(i) * rowSize, 0};
        memcpy(b.data() + 0x40 + size_t(i) * sizeof e, &e, sizeof e);
        uint8_t* r = b.data() + first + size_t(i) * rowSize;
        const float forget[] = {5, 8, 600, 3, 150};
        for (int k = 0; k < 5; ++k) memcpy(r + kThinkForget[k], &forget[k], 4);
        const uint16_t home[] = {uint16_t(i % 7 ? 40 + i : 0), uint16_t(i % 7 ? 30 : 0), uint16_t(i % 7 ? 60000 : 0)};
        for (int k = 0; k < 3; ++k) memcpy(r + kThinkHome[k], &home[k], 2);
    }
    memcpy(b.data() + type, name, sizeof name);
    return b;
}

int wmain(int argc, wchar_t** argv) {
    try {
        Check(argc == 2, "usage: AbyssCurseParamTests <raw dir with SpEffect, ChaosMatchingCorrect, ShopLineup and GameSystemCommon PARAMs>");
        const std::filesystem::path dir = argv[1];
        const Bytes sp0 = Load(dir / L"SpEffectParam.param"), corr0 = Load(dir / L"ChaosMatchingCorrectParam.param"), shop0 = Load(dir / L"ShopLineupParam.param"),
            sys0 = Load(dir / L"GameSystemCommonParam.param"), think0 = ThinkTable(120);
        Memory sp(sp0), corr(corr0), shop(shop0), sys(sys0), think(think0);
        ParamPatcher patch;
        Check(patch.AttachForTest(sp.Span(), corr.Span()), patch.Report());
        Check(patch.AttachShopForTest(shop.Span()), "ShopLineupParam not accepted");
        Check(patch.AttachSystemForTest(sys.Span()), "GameSystemCommonParam not accepted");
        Check(patch.AttachThinkForTest(think.Span()), "NpcThinkParam-shaped table not accepted");
        for (int s = 0; s < 140; ++s) Check(Row(sp, 12541000 + s) != nullptr, "curse slot missing from the staged regulation");
        auto target = [&](int group, int depth) { int id = 0; memcpy(&id, Row(corr, group) + abyss::kCorrectFieldOffsets[depth], 4); return id; };
        auto cycleOf = [&](int id) { const uint8_t* r = Row(sp, id); return r ? Get<int32_t>(r, cf::cycleOccurrenceSpEffectId) : -1; };
        const uint8_t* carrier = Row(sp, abyss_curse::kCarrierSpEffect);
        Check(carrier != nullptr, "carrier row missing");
        const float flask0 = Get<float>(carrier, cf::changeHpEstusFlaskCorrectRate);
        auto run = [&](const shenyuan::Tiers& tiers, const std::string& name) {
            abyss_curse::Spec spec{}; spec.on = true; spec.tiers = tiers;
            patch.SetCurse(spec);
            Check(patch.Apply(abyss_curse::DerivedLayers(tiers), false), name + ": " + patch.Report());
            {   // 药石无医 (兑水 merged in): every heal ×0.85 / 0.75 / 0.65
                const double heal[] = {1, .85, .75, .65};
                const int t = tiers[abyss_curse::NoCure];
                Check(Get<float>(carrier, cf::hpRecoverRate) == float(heal[t]), name + ": carrier heal rate wrong");
                Check(Get<float>(carrier, cf::changeHpEstusFlaskCorrectRate) == float(double(flask0) * heal[t]), name + ": carrier flask rate wrong");
            }
            if (const int t = tiers[abyss_curse::LastLegs]) {   // 强弩之末 (越残越脆 merged in)
                const float cut[] = {1.10f, 1.15f, 1.20f}, rate[] = {.90f, .85f, .80f};
                Check(Get<float>(Row(sp, 12541040), cf::slashDamageCutRate) == cut[t - 1], name + ": low-HP damage taken wrong");
                Check(Get<float>(Row(sp, 12541044), cf::physicsAttackRate) == rate[t - 1], name + ": low-HP damage dealt wrong");
            }
            if (tiers[abyss_curse::Overdraw]) {
                const auto* marker = Row(sp, 12541041);
                const auto* slow = Row(sp, 12541042);
                Check(Get<float>(marker, cf::effectEndurance) == -1.f && cycleOf(12541041) == -1 &&
                    Get<int32_t>(marker, cf::staminaRecoverChangeSpeed) == 0, name + ": overdraw marker must stay passive");
                Check(Get<float>(slow, cf::effectEndurance) == 2.f && Get<int32_t>(slow, cf::staminaRecoverChangeSpeed) == -20 &&
                    cycleOf(12541042) == -1 && Get<int32_t>(slow, cf::replaceSpEffectId) == -1, name + ": overdraw slow must expire");
                Check(Get<float>(marker, cf::conditionHp) == -1.f && Get<float>(slow, cf::conditionHp) == -1.f &&
                    Get<float>(slow, cf::conditionStamina) == -1.f, name + ": overdraw must work independently of HP");
                bool linked = false;
                for (int i = 0; i < 16; ++i) linked |= cycleOf(12541000 + i) == 12541041;
                Check(linked, name + ": overdraw marker missing from fan-out");
            }
            const size_t rows = patch.CurseRows(), shopRows = patch.CurseShopRows();
            Check((tiers[abyss_curse::Inflation] > 0) == (shopRows > 0), name + ": shop prices not matching 通货膨胀");
            if (shopRows) {   // row 2000 is one of the lineup's own rows (×1 in vanilla)
                const float want[] = {1.15f, 1.30f, 1.50f};
                float m = 0; memcpy(&m, Row(shop, 2000) + 36, 4);
                Check(m == want[tiers[abyss_curse::Inflation] - 1], name + ": price multiplier wrong");
            }
            Check((tiers[abyss_curse::Charm] > 0) == (patch.CurseThinkRows() == 120), name + ": chase rows not matching 万人迷");
            if (tiers[abyss_curse::Charm]) {   // forget times and home distances ×2; zero stays, u16 caps at 65535
                const uint8_t* r1 = Row(think, 1001);
                const uint8_t* r7 = Row(think, 1007);
                float f = 0; uint16_t h = 0;
                memcpy(&f, r1 + kThinkForget[2], 4); Check(f == 1200.f, name + ": sight forget time not doubled");
                memcpy(&f, r1 + kThinkForget[4], 4); Check(f == 300.f, name + ": memory forget time not doubled");
                memcpy(&h, r1 + kThinkHome[0], 2); Check(h == 82, name + ": max home distance not doubled");
                memcpy(&h, r1 + kThinkHome[2], 2); Check(h == 65535, name + ": home distance not capped");
                memcpy(&h, r7 + kThinkHome[1], 2); Check(h == 0, name + ": a zero home distance moved");
            }
            if (const int t = tiers[abyss_curse::HardRevive]) {   // 40 / 90 / 240 in vanilla
                const int want[3][3] = {{50, 113, 300}, {60, 135, 360}, {80, 180, 480}};
                for (int k = 0; k < 3; ++k) {
                    int32_t v = 0; memcpy(&v, Row(sys, 0) + cf::kSystemRevive[k], 4);
                    Check(v == want[t - 1][k], name + ": revive threshold wrong");
                }
            }
            if (const int a = tiers[abyss_curse::Aroma]) {   // the top shield row blocks a hit and hands down
                const int topId = 12541050 + a - 1;
                const uint8_t* top = Row(sp, topId);
                Check(Get<float>(top, cf::slashDamageCutRate) < .2f && Get<int32_t>(top, cf::replaceSpEffectId) == (a > 1 ? topId - 1 : 12541059), name + ": shield chain wrong");
                // one way down in spCategory 1008 (tier k = priority k + 1), category-0 bubble, ends on the used-up row
                for (int k = a - 1; k >= 0; --k) {
                    const uint8_t* r = Row(sp, 12541050 + k);
                    Check(Get<int16_t>(r, cf::spCategory) == 1008 && Get<uint8_t>(r, cf::categoryPriority) == k + 1 &&
                          Get<int32_t>(r, cf::vfxId) == 89795416 && Get<float>(r, cf::effectEndurance) < 0 &&
                          Get<int32_t>(r, cf::replaceSpEffectId) == (k ? 12541050 + k - 1 : 12541059), name + ": shield step " + std::to_string(k) + " wrong");
                }
                const uint8_t* spent = Row(sp, 12541059);
                Check(Get<int16_t>(spent, cf::spCategory) == 1008 && Get<uint8_t>(spent, cf::categoryPriority) == 0 &&
                      Get<int32_t>(spent, cf::vfxId) == -1 && Get<int32_t>(spent, cf::iconId) == -1 && Get<int32_t>(spent, cf::replaceSpEffectId) == -1 &&
                      Get<float>(spent, cf::slashDamageCutRate) == 1.f && Get<float>(spent, cf::darkDamageCutRate) == 1.f &&
                      Get<float>(spent, cf::physicsAttackRate) == 1.f && Get<float>(spent, cf::effectEndurance) < 0, name + ": used-up shield row wrong");
                // 头目和精英 (7740 / 7730 own rows, 7735 / 7745 on one copy of the shared x5 rows) and 夜晚头目 (7755 on a
                // copy of its own since) reach it through the enemy fan-out; 普通 (7700, 7705) and 夜王 (7760) never do.
                auto reaches = [&](int group) {
                    for (int fan = cycleOf(target(group, 0)), n = 0; fan > 0 && n < 4; fan = Get<int32_t>(Row(sp, fan), cf::replaceSpEffectId), ++n)
                        if (cycleOf(fan) == topId) return true;
                    return false;
                };
                for (int g : {7740, 7745, 7755, 7730, 7735}) Check(reaches(g), name + ": group " + std::to_string(g) + " has no shield");
                for (int g : {7700, 7705, 7760}) Check(!reaches(g), name + ": group " + std::to_string(g) + " got the shield");
                Check(!reaches(7780), name + ": 罪人 (7780) got the 头目 shield");
                Check(target(7745, 0) != target(7705, 0) && target(7755, 0) != target(7745, 0) && target(7755, 0) != target(7705, 0) &&
                      target(7735, 0) == target(7745, 0), name + ": shared x5 rows not split by class");
            }
            if (tiers[abyss_curse::Boss] && !tiers[abyss_curse::Trash]) {   // a night boss on the shared x5 rows gets 头目加班, the rat beside it does not
                for (int g : {7755, 7735}) {   // both read the rat's x5 rows in vanilla, so the same base value
                    const uint8_t *boss = Row(sp, target(g, 2)), *rat = Row(sp, target(7705, 2));
                    const bool night = g == 7755;   // the night boss factor on top (×0.9 taken, ×1.05 dealt)
                    const float k = (1.f - .10f * tiers[abyss_curse::Boss]) * (night ? .9f : 1.f), a = (1.f + .10f * tiers[abyss_curse::Boss]) * (night ? 1.05f : 1.f);
                    // damage taken ×0.9 / 0.8 / 0.7 and attack ×1.1 / 1.2 / 1.3, HP left at the level's
                    Check(Get<float>(boss, cf::maxHpRate) == Get<float>(rat, cf::maxHpRate), name + ": 头目加班 still raises HP on group " + std::to_string(g));
                    Check(std::abs(Get<float>(boss, cf::slashDamageCutRate) - Get<float>(rat, cf::slashDamageCutRate) * k) < 1e-4f &&
                          std::abs(Get<float>(boss, cf::darkDamageCutRate) - Get<float>(rat, cf::darkDamageCutRate) * k) < 1e-4f,
                        name + ": 头目加班 damage cut missed group " + std::to_string(g));
                    Check(std::abs(AtkRate(boss) - AtkRate(rat) * a) < 1e-3f,
                        name + ": 头目加班 attack missed group " + std::to_string(g));
                }
            }
            if (tiers[abyss_curse::FlaskSleep] || tiers[abyss_curse::FlaskWeak] || tiers[abyss_curse::FlaskPoison])
                Check(Get<int32_t>(Row(sp, 12541032), cf::invocationConditionsStateChange1) == 625, name + ": flask curse not on the swallow");
            Check(patch.Apply(abyss_curse::DerivedLayers(tiers), true), name + " (later day): " + patch.Report());
            Check(patch.CurseRows() == rows, name + ": repeated apply changed the curse rows");
            patch.Restore();
            Check(sp.Equals(sp0) && corr.Equals(corr0) && shop.Equals(shop0) && sys.Equals(sys0) && think.Equals(think0), name + ": restore was not byte-exact");
            return rows;
        };
        for (int i = 0; i < shenyuan::kOptionCount; ++i) {
            shenyuan::Tiers t{};
            t[i] = shenyuan::kOptions[i].tiers;
            if (!shenyuan::Unlocked(t, i)) t[shenyuan::kOptions[i].req] = shenyuan::kOptions[shenyuan::kOptions[i].req].tiers;
            shenyuan::DropLocked(t);
            const size_t rows = run(t, shenyuan::kOptions[i].name);
            std::cout << "option " << i << " rows=" << rows << "\n";
        }
        shenyuan::Tiers all{};
        for (int i = 0; i < shenyuan::kOptionCount; ++i) all[i] = shenyuan::kOptions[i].tiers;
        // 杂鱼不杂 on 普通, 头目加班 on 头目 and (merged) 夜王 rows: one tier at 深渊 0 against an empty board at
        // 深渊 0 (same strength), damage taken ×0.9, attack ×1.1, HP unchanged
        {
            struct Sample { float hp, cut, atk; };
            auto sample = [&](const shenyuan::Tiers& t, int group) {
                abyss_curse::Spec spec{}; spec.on = true; spec.tiers = t;
                patch.SetCurse(spec);
                Check(patch.Apply(abyss_curse::DerivedLayers(t), false), "class sample: " + patch.Report());
                const uint8_t* r = Row(sp, target(group, 0));
                const Sample s{Get<float>(r, cf::maxHpRate), Get<float>(r, cf::slashDamageCutRate), AtkRate(r)};
                patch.Restore();
                return s;
            };
            for (const auto& [opt, group] : {std::pair{abyss_curse::Trash, 7700}, {abyss_curse::Boss, 7740}, {abyss_curse::Boss, 7760}}) {
                shenyuan::Tiers t{};
                t[opt] = 1;
                Check(shenyuan::Level(shenyuan::Total(t)) == 0, "class sample left 深渊 0");
                const Sample a = sample({}, group), b = sample(t, group);
                Check(b.hp == a.hp && std::abs(b.cut - a.cut * .9f) < 1e-4f && std::abs(b.atk - a.atk * 1.1f) < 1e-3f,
                    "class curse on group " + std::to_string(group) + " wrong");
            }
            {   //  罪人 (7780) is out of 头目和精英, 头目加班 leaves its row as it is
                shenyuan::Tiers t{};
                t[abyss_curse::Boss] = 1;
                const Sample a = sample({}, 7780), b = sample(t, 7780);
                Check(b.hp == a.hp && b.cut == a.cut && b.atk == a.atk, "头目加班 still on 罪人 (7780)");
            }
            Check(!shenyuan::Shown(abyss_curse::Lord), "夜王觉醒 still shown");
        }
        //  strength curve: 深渊 0 / 2 / 4 = 深夜 3 / 4 / 5, half steps between, then HP ×1.05 / attack ×1.02 a level
        {
            using shenyuan::kDepth;
            auto same = [](shenyuan::Mult a, shenyuan::Mult b) { return std::abs(a.hp - b.hp) < 1e-9 && std::abs(a.atk - b.atk) < 1e-9; };
            Check(same(shenyuan::Strength(0), kDepth[2]) && same(shenyuan::Strength(2), kDepth[3]) && same(shenyuan::Strength(4), kDepth[4]), "strength anchors");
            Check(shenyuan::DeepAnchor(0) == 3 && shenyuan::DeepAnchor(2) == 4 && shenyuan::DeepAnchor(4) == 5 && !shenyuan::DeepAnchor(1) && !shenyuan::DeepAnchor(5), "deep anchors");
            const auto m1 = shenyuan::Strength(1);
            Check(std::abs(m1.hp - std::sqrt(kDepth[2].hp * kDepth[3].hp)) < 1e-9 && std::abs(m1.atk - std::sqrt(kDepth[2].atk * kDepth[3].atk)) < 1e-9, "half step");
            const auto m14 = shenyuan::Strength(14);
            Check(std::abs(m14.hp - kDepth[4].hp * std::pow(1.05, 10)) < 1e-9 && std::abs(m14.atk - kDepth[4].atk * std::pow(1.02, 10)) < 1e-9, "past 深夜 5");
            Check(shenyuan::PoiseBonus(11) == 0 && shenyuan::PoiseBonus(12) == 10 && shenyuan::PoiseBonus(17) == 20, "poise steps as before");
            // the level's strength stops at 深渊 20; a full board is deeper but its enemies are 深渊 20's
            const auto m20 = shenyuan::Strength(20);
            Check(std::abs(m20.hp - kDepth[4].hp * std::pow(1.05, 16)) < 1e-9 && std::abs(m20.atk - kDepth[4].atk * std::pow(1.02, 16)) < 1e-9, "深渊 20");
            Check(same(shenyuan::Strength(shenyuan::StrengthTier(21)), m20) && same(shenyuan::Strength(shenyuan::StrengthTier(46)), m20) &&
                shenyuan::PoiseBonus(46) == 70, "strength stops at 深渊 20, poise goes on");
            //  仇家上门 30 a tier + 30 on the first (Option::first); two tiers (轻 / 重), a saved 3 reads as 重
            //  仇家上门 is 轻 alone (one tier, 60), 重 is 连夜追杀 (30, needs 仇家上门); a saved 2 / 3 reads as both
            using abyss_curse::Feud; using abyss_curse::FeudNight;
            Check(shenyuan::kOptions[Feud].tiers == 1 && shenyuan::OptionPoints(Feud, 0) == 0 && shenyuan::OptionPoints(Feud, 1) == 60 &&
                shenyuan::OptionPoints(Feud, 2) == 60 && shenyuan::kOptions[FeudNight].tiers == 1 && shenyuan::OptionPoints(FeudNight, 1) == 30 &&
                shenyuan::kOptions[FeudNight].req == Feud && shenyuan::kOptions[FeudNight].group == shenyuan::Group::Sinner, "仇家上门 60 + 连夜追杀 30");
            {
                std::string digits(shenyuan::kOptionCount, '0');
                for (char c : {'2', '3'}) {
                    digits[Feud] = c;
                    const auto t = shenyuan::TiersFromDigits(digits.c_str());
                    Check(t[Feud] == 1 && t[FeudNight] == 1 && shenyuan::Total(t) == 90, "saved 仇家上门 2 / 3 reads as 仇家上门 + 连夜追杀");
                }
                digits[Feud] = '1';
                Check(shenyuan::TiersFromDigits(digits.c_str())[FeudNight] == 0, "仇家上门 1 turned 连夜追杀 on");
                digits[Feud] = '0'; digits[FeudNight] = '1';
                Check(shenyuan::Total(shenyuan::TiersFromDigits(digits.c_str())) == 0, "连夜追杀 without 仇家上门 kept");
                std::string old(shenyuan::kOptionCount - 1, '0'); old[Feud] = '2';   // a 57-digit save from before
                Check(shenyuan::TiersFromDigits(old.c_str())[FeudNight] == 1, "a 57-digit save lost 连夜追杀");
            }
            abyss_curse::Spec all{}; all.on = true;
            for (int i = 0; i < shenyuan::kOptionCount; ++i) all.tiers[i] = uint8_t(shenyuan::kOptions[i].tiers);
            Check(all.Level() > 20 && all.Strength() == 20, "full board strength not 深渊 20");
        }
        //  第二天和夜晚的头目战 on an empty board (深渊 0 = the 深夜 3 rows): from day 2 every enemy attack ×1.05, damage
        // taken ×0.9; 夜晚头目 ×1.05 / ×0.9 and 夜王 ×1.1 / ×0.8 on any day; never HP; the cut takes the ailment damage rates
        // too, and 百毒不侵 takes them down for everyone. 7705 / 7745 / 7755 / 7765 read the same x5 rows.
        {
            struct Sample { float hp, cut, atk; int blood, frost; };
            auto at = [&](int group, bool later, int immune = 0) {
                abyss_curse::Spec spec{}; spec.on = true; spec.tiers[abyss_curse::Immune] = uint8_t(immune);
                patch.SetCurse(spec);
                Check(patch.Apply({}, later), "stage sample: " + patch.Report());
                const uint8_t* r = Row(sp, target(group, 0));
                const Sample s{Get<float>(r, cf::maxHpRate), Get<float>(r, cf::slashDamageCutRate), AtkRate(r),
                    int(r[cf::bloodDamageRate.offset]), int(r[cf::freezeDamageRate.offset])};
                patch.Restore();
                return s;
            };
            auto about = [](float x, float y) { return std::abs(x - y) <= 1e-4f * std::max(1.f, std::abs(y)); };
            const float hp3 = Get<float>(Row(sp, target(7700, 2)), cf::maxHpRate);   // vanilla 深夜 3 row of the group
            Check(at(7700, false).hp == hp3, "深渊 0 is not 深夜 3");
            for (bool later : {false, true}) {
                const Sample rat = at(7705, later), field = at(7745, later), night = at(7755, later), lord = at(7765, later);
                Check(field.hp == rat.hp && night.hp == rat.hp && lord.hp == rat.hp, "a stage factor added HP");
                Check(about(field.cut, rat.cut) && about(field.atk, rat.atk) && field.blood == rat.blood, "野外头目 took a stage factor");
                Check(about(night.cut, rat.cut * .9f) && about(night.atk, rat.atk * 1.05f), "夜晚头目 factor wrong");
                Check(about(lord.cut, rat.cut * .8f) && about(lord.atk, rat.atk * 1.1f), "夜王 factor wrong");
                Check(rat.blood == (later ? 90 : 100) && night.blood == (later ? 81 : 90) && lord.blood == (later ? 72 : 80) && lord.frost == lord.blood,
                    "the cut missed the ailment damage");
            }
            for (int g : {7700, 7745, 7755, 7765}) {
                const Sample d1 = at(g, false), d2 = at(g, true);
                Check(d2.hp == d1.hp && about(d2.cut, d1.cut * .9f) && about(d2.atk, d1.atk * 1.05f), "day 2 factor wrong on group " + std::to_string(g));
            }
            {   // 百毒不侵 1 / 3: ailment damage only, on every class
                const Sample a = at(7700, false), b = at(7700, false, 1), c = at(7765, false, 3);
                Check(b.blood == 90 && b.frost == 90 && b.cut == a.cut && b.atk == a.atk && b.hp == a.hp, "百毒不侵 on 普通 wrong");
                Check(c.blood == 56 && c.frost == 56, "百毒不侵 with 夜王 wrong");   // 100 × 0.8 × 0.7
            }
        }
        // past the 深渊 20 cap a full board's trash row takes 深夜 5's toughness cut over the full level's poise bonus
        {
            const float t5 = Get<float>(Row(sp, target(7700, 4)), cf::toughnessDamageCutRate);
            abyss_curse::Spec spec{}; spec.on = true;
            for (int i = 0; i < shenyuan::kOptionCount; ++i) spec.tiers[i] = uint8_t(shenyuan::kOptions[i].tiers);
            patch.SetCurse(spec);
            Check(patch.Apply(abyss_curse::DerivedLayers(spec.tiers), false), "full board poise: " + patch.Report());
            const double t = Get<float>(Row(sp, target(7700, 0)), cf::toughnessDamageCutRate), want = t5 / (1.0 + shenyuan::PoiseBonus(spec.Level()) / 100.0);
            Check(spec.Level() > 20 && shenyuan::PoiseBonus(spec.Level()) > shenyuan::PoiseBonus(20) && std::abs(t - want) <= 1e-4 * std::max(1.0, want),
                "poise not on the full level past 深渊 20");
            patch.Restore();
        }
        //  圣甲虫 (group 7708): rows of their own in 深渊, the same as 普通 to the byte except the HP past 深渊 20's strength,
        // where they take a fifth of what 手动强度 adds; without 深渊 (永夜, 深夜) the group reads 普通's rows
        {
            auto about = [](double x, double y) { return std::abs(x - y) <= 1e-4 * std::max(1.0, std::abs(y)); };
            const double cap = shenyuan::kDepth[4].hp * std::pow(1.05, 16);
            uint32_t seed = 11;
            auto next = [&](int k) { seed = seed * 1103515245u + 12345u; return int((seed >> 8) % uint32_t(k)); };
            auto one = [&](const abyss_curse::Spec& spec, bool later, const std::string& name) {
                patch.SetCurse(spec);
                Check(patch.Apply(abyss_curse::DerivedLayers(spec.tiers), later), name + ": " + patch.Report());
                Check(patch.CurseSplits() == 10, name + ": class splits " + std::to_string(patch.CurseSplits()));
                double hp = 0;
                for (int d = 0; d < 5; ++d) {
                    const int rat = target(7700, d), beetle = target(7708, d);
                    Check(rat == 877001 + d && beetle != rat, name + ": scarabs still share the row");
                    const uint8_t *a = Row(sp, rat), *b = Row(sp, beetle);
                    const double x = Get<float>(a, cf::maxHpRate), y = Get<float>(b, cf::maxHpRate);
                    Check(spec.Strength() <= 20 ? x == y : x > cap && about(y, cap + .2 * (x - cap)), name + ": scarab HP " + std::to_string(y) + " of " + std::to_string(x));
                    const size_t size = size_t(Row(sp, 877002) - Row(sp, 877001));
                    for (size_t i = 0; i < size; ++i)
                        Check(a[i] == b[i] || (i >= cf::maxHpRate.offset && i < cf::maxHpRate.offset + 4), name + ": scarab row differs at " + std::to_string(i));
                    hp = y;
                }
                patch.Restore();
                for (int d = 0; d < 5; ++d) Check(target(7708, d) == 877001 + d, name + ": scarab group not restored");
                return hp;
            };
            abyss_curse::Spec none{}, full{}, at20{};
            none.on = full.on = at20.on = true;
            for (int i = 0; i < shenyuan::kOptionCount; ++i) full.tiers[i] = uint8_t(shenyuan::kOptions[i].tiers);
            at20.tiers = shenyuan::BraveDraw(20, true, next);
            for (bool later : {false, true}) {
                one(none, later, "scarab 深渊 0");
                for (int push : {0, 1, 5, 7, 10, 20, 30}) {
                    full.push = at20.push = push;
                    const double hi = one(full, later, "scarab full board push " + std::to_string(push)), lo = one(at20, later, "scarab 深渊 20 push " + std::to_string(push));
                    if (push == 0) Check(about(hi, cap) && about(lo, cap), "scarab HP at 深渊 20");
                    if (push == 30) Check(std::lround(154 * lo) == 1178 && std::lround(213 * lo) == 1630 && std::lround(271 * lo) == 2074, "scarab HP at 深渊 50");
                }
            }
            abyss_curse::Spec off{};
            patch.SetCurse(off);
            abyss::Layers layers{}; layers[0] = 50;
            Check(patch.Apply(layers, false), "scarab 永夜: " + patch.Report());
            for (int d = 0; d < 5; ++d) Check(target(7708, d) == target(7700, d), "永夜 moved the scarab group");
            patch.Restore();
        }
        //  手动强度: from a board at 深渊 20 the player adds levels by hand, to 深渊 50's strength, 100 points each; never
        // in 勇敢举动 or below 深渊 20; the rows' HP / attack follow, poise takes the full level; the packet and the receipt
        // carry it (a run without one keeps its old hash) and a bad one is refused
        {
            auto about = [](double x, double y) { return std::abs(x - y) <= 1e-4 * std::max(1.0, std::abs(y)); };
            abyss_curse::Spec spec{}; spec.on = true;
            for (int i = 0; i < shenyuan::kOptionCount; ++i) spec.tiers[i] = uint8_t(shenyuan::kOptions[i].tiers);
            const int lv = spec.Level(), cursed = shenyuan::Total(spec.tiers);
            spec.push = 30;
            Check(spec.Push() == 30 && spec.Strength() == 50 && spec.Level() == lv + 30 && spec.Total() == cursed + 3000, "push 30 on a full board");
            spec.push = 99;
            Check(spec.Push() == 30 && spec.Strength() == 50, "push past 30 not clamped");
            abyss_curse::Spec brave = spec; brave.brave = true;
            Check(brave.Push() == 0 && brave.Strength() == 20 && brave.Total() == cursed, "push in 勇敢举动");
            abyss_curse::Spec low{}; low.on = true; low.tiers = shenyuan::PresetTiers(shenyuan::kPresets[2]); low.push = 5;
            Check(low.Level() < 20 && low.Push() == 0 && low.Strength() == low.Level(), "push below 深渊 20");
            uint32_t seed = 3;
            auto next = [&](int k) { seed = seed * 1103515245u + 12345u; return int((seed >> 8) % uint32_t(k)); };
            abyss_curse::Spec at20{}; at20.on = true; at20.tiers = shenyuan::BraveDraw(20, true, next); at20.push = 7;
            abyss_curse::Spec at19 = at20; at19.tiers = shenyuan::BraveDraw(19, true, next);
            Check(shenyuan::Level(shenyuan::Total(at20.tiers)) == 20 && at20.Push() == 7 && at20.Strength() == 27 && at19.Push() == 0, "push opens at 深渊 20");
            const auto m50 = shenyuan::Strength(50);
            Check(about(m50.hp, shenyuan::kDepth[4].hp * std::pow(1.05, 46)) && about(m50.atk, shenyuan::kDepth[4].atk * std::pow(1.02, 46)) &&
                about(shenyuan::Strength(99).hp, m50.hp), "深渊 50 strength");
            Check(shenyuan::PoiseBonus(spec.Level()) == shenyuan::PoiseBonus(lv + 30), "poise on the full level with push");
            // 深渊 levels past 50 raise the enemies ×1.04 / ×1.015; 50 and below as before
            {
                abyss_curse::Spec s = spec; s.push = 30;
                const int e = s.Level() - 50;
                Check(e > 0 && s.Eased() == e && shenyuan::EasedOf(50, 50) == 0 && shenyuan::EasedOf(50, 51) == 1 && shenyuan::EasedOf(27, 60) == 7 &&
                    shenyuan::EasedOf(20, 60) == 0 && brave.Eased() == 0 && low.Eased() == 0, "eased levels");
                const auto me = shenyuan::Strength(50, e);
                Check(about(me.hp, shenyuan::kDepth[4].hp * std::pow(1.05, 46 - e) * std::pow(1.04, e)) &&
                    about(me.atk, shenyuan::kDepth[4].atk * std::pow(1.02, 46 - e) * std::pow(1.015, e)), "深渊 50+ eased strength");
                abyss_curse::Spec at50 = at20; at50.push = 30;
                Check(at50.Level() == 50 && at50.Eased() == 0 && at50.Strength() == 50, "深渊 50 not eased");
                uint32_t s51 = 5;   // its own seed, so the draws after this block stay as they were
                auto next51 = [&](int k) { s51 = s51 * 1103515245u + 12345u; return int((s51 >> 8) % uint32_t(k)); };
                abyss_curse::Spec at51{}; at51.on = true; at51.tiers = shenyuan::BraveDraw(21, true, next51); at51.push = 30;
                Check(at51.Level() == 51 && at51.Eased() == 1 && at51.Strength() == 50, "深渊 51 eased once");
            }
            struct Got { double hp, atk, tough; };
            auto rows = [&](int push) {
                abyss_curse::Spec s = spec; s.push = push;
                patch.SetCurse(s);
                Check(patch.Apply(abyss_curse::DerivedLayers(s.tiers), false), "push rows: " + patch.Report());
                const uint8_t* r = Row(sp, target(7700, 0));
                const Got g{Get<float>(r, cf::maxHpRate), AtkRate(r), Get<float>(r, cf::toughnessDamageCutRate)};
                patch.Restore();
                return g;
            };
            const Got g0 = rows(0), g30 = rows(30);
            {
                abyss_curse::Spec s = spec; s.push = 30;
                const int e = s.Eased();   // the full board + 30 is past 深渊 50
                Check(about(g30.hp / g0.hp, std::pow(1.05, 30 - e) * std::pow(1.04, e)) && about(g30.atk / g0.atk, std::pow(1.02, 30 - e) * std::pow(1.015, e)),
                    "push 30 not on the trash row's HP / attack");
            }
            Check(about(g30.tough * (1.0 + shenyuan::PoiseBonus(lv + 30) / 100.0), g0.tough * (1.0 + shenyuan::PoiseBonus(lv) / 100.0)), "push poise");
            abyss_coop::Packet p;
            p.lobby = 11; p.owner = 22; p.sequence = 1; p.curse = spec; p.curse.push = 30; p.layers = abyss_curse::DerivedLayers(spec.tiers);
            abyss_coop::Packet back;
            Check(abyss_coop::Decode(abyss_coop::Encode(p), back) && back.curse == p.curse && back.curse.push == 30, "co-op packet lost 手动强度");
            abyss_curse::Spec none = p.curse; none.push = 0;
            Check(!(none == p.curse) && abyss_coop::ConfigHash(p.layers, p.curse) != abyss_coop::ConfigHash(p.layers, none), "手动强度 not in the receipt");
            {   // the hash of a run without 手动强度 is the one before
                std::array<uint8_t, abyss::kOptionCount + 1 + abyss_curse::kPackedBytes> b{};
                memcpy(b.data(), p.layers.data(), p.layers.size()); b[p.layers.size()] = 1;
                const auto packed = abyss_curse::Pack(none.tiers); memcpy(b.data() + p.layers.size() + 1, packed.data(), packed.size());
                Check(abyss_coop::ConfigHash(p.layers, none) == abyss_coop::Hash(b.data(), b.size()), "a run without 手动强度 changed its receipt");
            }
            auto forged = [&](const abyss_coop::Packet& from, uint8_t push) {   // byte 218 rewritten, the hash made good
                const std::string text = abyss_coop::Encode(from);
                std::array<uint8_t, 232> b{};
                Check(abyss_coop::Unhex(text, b.data(), b.size()), "unhex");
                b[218] = push;
                abyss_coop::Put(b.data() + 224, abyss_coop::Hash(b.data(), 224), 8);
                abyss_coop::Packet out;
                return abyss_coop::Decode(abyss_coop::Hex(b.data(), b.size()), out);
            };
            Check(forged(p, 30) && !forged(p, 31), "a push past 30 accepted");
            abyss_coop::Packet pb = p; pb.curse.brave = true; pb.curse.push = 0;
            pb.curse.tiers = shenyuan::BraveDraw(25, true, next); pb.layers = abyss_curse::DerivedLayers(pb.curse.tiers);
            Check(forged(pb, 0) && !forged(pb, 5), "a push in 勇敢举动 accepted");
            abyss_coop::Packet pl = p; pl.curse = low; pl.curse.push = 0; pl.layers = abyss_curse::DerivedLayers(low.tiers);
            Check(forged(pl, 0) && !forged(pl, 5), "a push below 深渊 20 accepted");
            std::cout << "push: full board 深渊 " << lv << " -> " << lv + 30 << ", hp x" << m50.hp << " atk x" << m50.atk << "\n";
        }
        //  骤死 retired: never shown or drawn, and a packet or save that still carries it is refused / clamped
        {
            Check(!shenyuan::Shown(abyss_curse::Death) && !shenyuan::Drawable(abyss_curse::Death, true) && !shenyuan::Drawable(abyss_curse::Death, false) &&
                  all[abyss_curse::Death] == 0 && shenyuan::OptionPoints(abyss_curse::Death, 3) == 0, "骤死 still live");
            auto old = abyss_curse::Pack(shenyuan::Tiers{});
            old[abyss_curse::Death / 4] |= uint8_t(2 << (2 * (abyss_curse::Death % 4)));
            shenyuan::Tiers t{};
            Check(!abyss_curse::Unpack(old.data(), t), "a packet with 骤死 was accepted");
        }
        const size_t full = run(all, "full board");
        Check(full > 1, "full board wrote no player curse rows");
        // 48 options in the co-op packet (12 packed bytes) survive the round trip
        {
            abyss_coop::Packet p;
            p.lobby = 11; p.owner = 22; p.sequence = 1; p.curse.on = true; p.curse.tiers = all;
            p.layers = abyss_curse::DerivedLayers(all);
            abyss_coop::Packet back;
            Check(abyss_coop::Decode(abyss_coop::Encode(p), back) && back.curse == p.curse, "co-op packet lost the 48 tiers");
            shenyuan::Tiers t{};
            Check(abyss_curse::Unpack(abyss_curse::Pack(all).data(), t) && t == all, "tier packing lost options");
        }
        //  勇敢举动: the flag rides the packet and the receipt hash; 永夜 Lv2 rewards and 积分 ×1.2; a draw stays
        // inside its level, keeps every prerequisite and takes only what that room may draw.
        {
            uint32_t seed = 7;
            auto next = [&](int k) { seed = seed * 1103515245u + 12345u; return int((seed >> 8) % uint32_t(k)); };
            abyss_coop::Packet p;
            p.lobby = 11; p.owner = 22; p.sequence = 1; p.curse.on = true; p.curse.brave = true;
            p.curse.tiers = shenyuan::BraveDraw(5, true, next);
            p.layers = abyss_curse::DerivedLayers(p.curse.tiers);
            abyss_coop::Packet back;
            Check(abyss_coop::Decode(abyss_coop::Encode(p), back) && back.curse == p.curse && back.curse.brave, "co-op packet lost 勇敢举动");
            abyss_curse::Spec plain = p.curse;
            plain.brave = false;
            Check(!(plain == p.curse) && abyss_coop::ConfigHash(p.layers, p.curse) != abyss_coop::ConfigHash(p.layers, plain), "勇敢举动 not in the receipt");
            Check(abyss_curse::Tier(p.layers, p.curse) == abyss::kSeedTier && abyss_curse::Tier(p.layers, plain) == 0, "勇敢举动 reward tier");
            Check(p.curse.Points() == (p.curse.Total() * 135 + 50) / 100 && plain.Points() == plain.Total(), "勇敢举动 points");   // ×1.35
            Check(abyss_curse::Score(p.layers, p.curse) == p.curse.Points() && abyss_curse::WinPoints(p.layers, p.curse) == uint64_t(p.curse.Points()), "勇敢举动 score");
            int draws = 0;
            for (int solo = 0; solo < 2; ++solo)
                for (int L = 1; L <= shenyuan::BraveTop(solo != 0); ++L)
                    for (int s = 0; s < 12; ++s, ++draws) {
                        seed = uint32_t(L * 977 + s * 131 + solo);
                        const auto t = shenyuan::BraveDraw(L, solo != 0, next);
                        Check(shenyuan::Level(shenyuan::Total(t)) == L, "a draw left its level");
                        auto settled = t;
                        shenyuan::DropLocked(settled);
                        Check(settled == t, "a draw broke a prerequisite");
                        for (int i = 0; i < shenyuan::kOptionCount; ++i) Check(!t[i] || shenyuan::Drawable(i, solo != 0), "a draw took a curse it may not");
                    }
            std::cout << "brave draws=" << draws << " soloTop=" << shenyuan::BraveTop(true) << " coopTop=" << shenyuan::BraveTop(false) << "\n";
            //  禁用: a banned curse and what needs it never come up; each ban that counts takes 5 off the ×1.2; the
            // count rides the packet and the receipt.: six bans, ×1.35, 连夜追杀 banned alone keeps 仇家上门 in the draw
            using shenyuan::Bans;
            const auto ban = [](std::initializer_list<int> v) { Bans b = shenyuan::kNoBans; int k = 0; for (int x : v) b[k++] = int8_t(x); return b; };
            const Bans feud = ban({48}), three = ban({0, 27, 48}), behind = ban({49, 48}), team = ban({41}), night = ban({57}),
                       six = ban({0, 1, 2, 27, 57, 41}), nightBehind = ban({48, 57});
            Check(shenyuan::kNoBans.size() == 6 && shenyuan::BanSlots(shenyuan::kNoBans) == 0 && shenyuan::BanSlots(six) == 6, "six empty ban slots");
            Check(shenyuan::BanCount(night, true) == 1 && shenyuan::BanCount(nightBehind, true) == 1 && shenyuan::BanCount(six, true) == 5 &&
                  shenyuan::BanCount(six, false) == 6, "连夜追杀 / six bans count");   // 连夜追杀 counts in co-op too
            Check(shenyuan::BraveTop(true, night) <= shenyuan::BraveTop(true) && shenyuan::BraveTop(true, night) > shenyuan::BraveTop(true, feud), "连夜追杀 ban top");
            Check(shenyuan::BanCount(feud, true) == 1 && shenyuan::BanCount(feud, false) == 1, "a 罪人 ban counts in co-op");   // co-op draws 罪人
            Check(shenyuan::BanCount(behind, true) == 1 && shenyuan::BanCount(three, true) == 3, "a ban behind another ban counts");
            Check(shenyuan::BanCount(team, true) == 0 && shenyuan::BanCount(team, false) == 1, "a 队伍 ban counts in solo");
            Check(shenyuan::BravePoints(1000, 0) == 1350 && shenyuan::BravePoints(1000, 1) == 1300 && shenyuan::BravePoints(1000, 3) == 1200 &&
                  shenyuan::BravePoints(1000, 6) == 1050 && shenyuan::BravePoints(1000, 9) == 1050, "ban points");
            Check(shenyuan::BraveTop(true, feud) < shenyuan::BraveTop(true) && shenyuan::BraveTop(false, feud) < shenyuan::BraveTop(false), "ban top");
            int banDraws = 0;
            for (const Bans& bans : {feud, three, behind, team, night, six, nightBehind})
                for (int solo = 0; solo < 2; ++solo)
                    for (int L = 1; L <= shenyuan::BraveTop(solo != 0, bans); L += 3)
                        for (int s = 0; s < 6; ++s, ++banDraws) {
                            seed = uint32_t(L * 389 + s * 71 + solo);
                            const auto t = shenyuan::BraveDraw(L, solo != 0, next, bans);
                            Check(shenyuan::Level(shenyuan::Total(t)) == L, "a draw with bans left its level");
                            for (int i = 0; i < shenyuan::kOptionCount; ++i) Check(!t[i] || !shenyuan::BanBlocked(bans, i, solo != 0), "a draw took a banned curse");
                            if (bans == night) Check(!t[57], "a draw took 连夜追杀 while banned");
                        }
            const int clean[] = {48, 48, 10, 99, -4, 0, 27};   // a repeat, a retired option, out of range: dropped
            const Bans cleaned = shenyuan::CleanBans(clean, 7);
            Check(cleaned[0] == 48 && cleaned[1] == 0 && cleaned[2] == 27, "ban list cleaning");
            abyss_coop::Packet q = p;
            q.curse.bans = 2;
            Check(abyss_coop::Decode(abyss_coop::Encode(q), back) && back.curse == q.curse && back.curse.bans == 2, "co-op packet lost the bans");
            Check(abyss_coop::ConfigHash(q.layers, q.curse) != abyss_coop::ConfigHash(p.layers, p.curse), "bans not in the receipt");
            Check(q.curse.Points() == (q.curse.Total() * 125 + 50) / 100, "bans points");
            q.curse.bans = 6;
            Check(abyss_coop::Decode(abyss_coop::Encode(q), back) && back.curse.bans == 6 && q.curse.Points() == (q.curse.Total() * 105 + 50) / 100, "six bans");
            q.curse.bans = 7;
            Check(abyss_coop::Encode(q).empty(), "seven bans encoded");
            std::cout << "ban draws=" << banDraws << " soloTopNoFeud=" << shenyuan::BraveTop(true, feud) << "\n";
        }
        {   // 逐级解锁: best level + 3 (no clear = 深渊 3); past it a run earns no more; 初探 fits a first run
            Check(shenyuan::UnlockedLevel(-1) == 3 && shenyuan::UnlockedLevel(0) == 3 && shenyuan::UnlockedLevel(99) == 3, "unlock: none / 深渊 0");
            Check(shenyuan::UnlockedLevel(100) == 4 && shenyuan::UnlockedLevel(199) == 4 && shenyuan::UnlockedLevel(250) == 5, "unlock: N + 3");
            Check(shenyuan::RewardTop(-1) == 399 && shenyuan::RewardTop(250) == 599, "reward top");
            Check(shenyuan::RecordedBest(-1, 315) == 315 && shenyuan::RecordedBest(-1, 1099) == 1099 && shenyuan::RecordedBest(-1, 4465) == 1000, "record: +10 from none");
            Check(shenyuan::RecordedBest(250, 1299) == 1299 && shenyuan::RecordedBest(250, 1300) == 1200 && shenyuan::RecordedBest(900, 400) == 900, "record: +10, never down");
            Check(shenyuan::Level(shenyuan::Total(shenyuan::PresetTiers(shenyuan::kPresets[0]))) <= shenyuan::UnlockedLevel(-1), "初探 is open to a first run");
            abyss_curse::Spec all{};
            all.on = true; all.tiers = shenyuan::PresetTiers(shenyuan::kPresets[std::size(shenyuan::kPresets) - 1]);
            abyss_curse::Spec capped = all;
            capped.rewardTop = shenyuan::RewardTop(-1);
            Check(capped == all && abyss_coop::ConfigHash({}, capped) == abyss_coop::ConfigHash({}, all), "the reward cap is local");
            Check(capped.Total() == all.Total() && capped.Level() == all.Level() && capped.Points() == 399, "capped points, same level");
            Check(abyss_curse::RewardMultiplier({}, capped) == 1.0 + 399 / 350.0 && abyss_curse::WinPoints({}, capped) == 399u, "capped murk / win");
            capped.brave = true; capped.bans = 1;
            Check(capped.Points() == shenyuan::BravePoints(399, 1), "capped brave points");
            all.rewardTop = 1 << 20;
            Check(all.Points() == all.Total(), "under the cap: the whole total");
        }
        // Enemy strength rises with the level: an empty board vs the full one on the 7760 (夜王) group's rows.
        patch.SetCurse({});
        Check(patch.Apply({}, false), patch.Report()); patch.Restore();
        std::cout << "{\"status\":\"PASS\",\"checks\":" << checks << ",\"fullBoardRows\":" << full << ",\"gameLaunched\":false}\n";
        return 0;
    } catch (const std::exception& e) {
        std::cout << "CURSE_PARAM_TEST_FAILED: " << e.what() << "\n";
        return 1;
    }
}
