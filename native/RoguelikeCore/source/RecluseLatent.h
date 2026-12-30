#pragma once
//  Recluse-derived in-run latent abilities:
//   8972240 血星的盟誓           (Gold, all heroes, stackable; Core syncs stack markers 8973271..8973275)
//   8972241 卡利亚的盟誓         (Purple, all heroes, once-only flag 19530170; Core melee FP +6 8973214, GF spell-element enchant upgrade 8973210..8973213)
// 8972242 百智的盟誓 (Gold, all heroes carrying both a Staff and a Seal, once-only flag 19530171; Core syncs R/L catalyst markers 8973260..8973263)
// 8972243 【隐士】元素超载 (Gold, Recluse only, once-only flag 19530172; GF casts the partner cocktail with the cast and
//                                 rings the Affinity Breath; Core only applies the breath guard 8973230 on GF's call)
//   8972244 【隐士】强化混合魔法 (Purple, Recluse only, once-only flag 19530173; Plan 7A: Core +30% cocktail damage, GF 1.35x bullets)
//   8972245 【隐士】任务：魔女之路 (Purple, Recluse only, once-only flag 19530174; 0-buff stack counter 0..200, +0.3%/stack additive on Sorcery/Incantation/Cocktail was 0..500 at +0.1%), Quest board slot 15)
#include <cmath>
namespace training_ground { bool Inside() noexcept; }
namespace recluse_latent {

inline constexpr U32 kCardBloodStar  = repeat_choice::bloodRoot;
inline constexpr U32 kCardCarian     = 8972241u;
inline constexpr U32 kCardAllKnowing = 8972242u;
inline constexpr U32 kCardOverload   = 8972243u;
inline constexpr U32 kCardCocktailUp = 8972244u;
inline constexpr U32 kCardWitchPath  = 8972245u;

inline constexpr U32 kFlagCarian     = 19530170u;
inline constexpr U32 kFlagAllKnowing = 19530171u;
inline constexpr U32 kFlagOverload   = 19530172u;
inline constexpr U32 kFlagCocktailUp = 19530173u;
inline constexpr U32 kFlagWitchPath  = 19530174u;

inline constexpr U32 kBloodStackBase = 8973270u;   // +1..+5 -> 8973271..8973275
inline constexpr U32 kCarianEnchantBase = 8973210u; // +0 Magic, +1 Fire, +2 Lightning, +3 Holy
inline constexpr U32 kCarianFpRestore = 8973214u;
inline constexpr U32 kHandRStaff = 8973260u, kHandLStaff = 8973261u, kHandRSeal = 8973262u, kHandLSeal = 8973263u;
// damage x0.2 + no poise damage while the ring breath lasts.
inline constexpr U32 kOverloadGuard = 8973230u;

inline constexpr std::array<U32, 4> kResidueEffects = {706000u, 706001u, 706002u, 706003u};
inline constexpr U32 kWitchQuestSlot = 10u;        // quest::Relic k=10 -> board quest 15
inline constexpr U32 kWitchMaxStacks = 200u;
inline constexpr U32 kWitchPermillePerStack = 3u;  // +0.3% per stack (was 1 = +0.1%)
inline constexpr std::array<U32, 5> kWitchGoals = {40u, 80u, 120u, 160u, 200u};   //  (was 100..500)

inline constexpr std::uint64_t kCarianFpIcdMs = 400;
// the exact element waits a little so it lands after the HKS cast fallback (8973210 / 8973213) of the same cast.
inline constexpr std::uint64_t kCarianExactDelayMs = 80, kCarianExactTtlMs = 1500;
inline constexpr std::uint64_t kMarkerSyncMs = 150;
inline constexpr std::uint64_t kResiduePollMs = 50;

// Equipment & weapon-type native RVAs (exact same proven RVAs as WeaponSell.h & GF WeaponMaster.h).
inline constexpr UP kEquipOffset = 0x670, kEquipLeftSlot = 0x04, kEquipRightSlot = 0x08, kEquipIds = 0x9C;
inline constexpr UP kWepTypeOffset = 0x1A6;
inline constexpr std::uint16_t kWepTypeStaff = 57u, kWepTypeSeal = 61u;
inline constexpr UP kWeaponWrapRva = 0xEA9A60, kWeaponRowRva = 0xEA7FC0;
inline constexpr UP kRemoveEffectRva = 0x504E80, kChrPositionRva = 0x3D0E60;
inline constexpr U32 kNodeInactive = 0x800C0003u;

inline constexpr std::array<U8, 7>  kEquipGuard    = {0x48,0x8B,0x89,0x70,0x06,0x00,0x00};
inline constexpr std::array<U8, 4>  kSlotGuard     = {0x8B,0x44,0x99,0x04};
inline constexpr std::array<U8, 7>  kIdGuard       = {0x8B,0x84,0x93,0x9C,0x00,0x00,0x00};
inline constexpr std::array<U8, 16> kRowGuard      = {0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x6C,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48};
inline constexpr std::array<U8, 16> kWrapGuard     = {0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x6C,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57};
inline constexpr std::array<U8, 16> kRemoveGuard   = {0x48,0x83,0xEC,0x28,0x8B,0xC2,0x48,0x8B,0x51,0x08,0x48,0x85,0xD2,0x74,0x0F,0x90};
inline constexpr std::array<U8, 16> kPositionGuard = {0x40,0x53,0x48,0x83,0xEC,0x20,0x48,0x8B,0x49,0x60,0x48,0x8B,0xDA,0xE8,0xDE,0xAE};

inline std::atomic<int> equipAbi{-1}, removeAbi{-1}, posAbi{-1};
inline std::atomic<unsigned> logs{};
inline bool LogBudget(unsigned cap = 256) noexcept { return logs.fetch_add(1, std::memory_order_relaxed) < cap; }

inline bool EquipAbiOk() noexcept {
    int v = equipAbi.load(std::memory_order_relaxed);
    if (v < 0) {
        v = (ExactGuard(0x66CDB8, kEquipGuard.data(), kEquipGuard.size()) &&
             ExactGuard(0x4CD79E, kSlotGuard.data(), kSlotGuard.size()) &&
             ExactGuard(0x3818D1, kIdGuard.data(), kIdGuard.size()) &&
             ExactGuard(kWeaponRowRva, kRowGuard.data(), kRowGuard.size()) &&
             ExactGuard(kWeaponWrapRva, kWrapGuard.data(), kWrapGuard.size())) ? 1 : 0;
        equipAbi.store(v, std::memory_order_relaxed);
        Log("RECLUSE_LATENT_EQUIP_ABI|ok=%d", v);
    }
    return v == 1;
}
inline bool RemoveAbiOk() noexcept {
    int v = removeAbi.load(std::memory_order_relaxed);
    if (v < 0) {
        v = ExactGuard(kRemoveEffectRva, kRemoveGuard.data(), kRemoveGuard.size()) ? 1 : 0;
        removeAbi.store(v, std::memory_order_relaxed);
    }
    return v == 1;
}
inline bool PositionAbiOk() noexcept {
    int v = posAbi.load(std::memory_order_relaxed);
    if (v < 0) {
        v = ExactGuard(kChrPositionRva, kPositionGuard.data(), kPositionGuard.size()) ? 1 : 0;
        posAbi.store(v, std::memory_order_relaxed);
    }
    return v == 1;
}

// ---- Classification helpers (pure, unit-testable) ----
constexpr bool IsVirtualFlag(U32 flag) noexcept { return flag >= kFlagCarian && flag <= kFlagWitchPath; }
constexpr U32 CardForFlag(U32 flag) noexcept {
    switch (flag) {
    case kFlagCarian:     return kCardCarian;
    case kFlagAllKnowing: return kCardAllKnowing;
    case kFlagOverload:   return kCardOverload;
    case kFlagCocktailUp: return kCardCocktailUp;
    case kFlagWitchPath:  return kCardWitchPath;
    default:              return 0u;
    }
}
constexpr bool IsOverloadAtk(U32 attack) noexcept {
    return (attack >= 9795060u && attack <= 9795068u) || (attack >= 9795200u && attack <= 9795212u);
}
constexpr bool IsCocktailAtk(U32 attack) noexcept {
    return (attack >= 80000u && attack <= 82311u) || IsOverloadAtk(attack);
}
constexpr bool IsLatentExtraAtk(U32 attack) noexcept {
    return attack >= 9795000u && attack <= 9795099u;
}
constexpr bool IsSpellCopyAtk(U32 attack) noexcept {
    return attack >= 209808000u && attack <= 209809999u;
}
template<class HasFn, class PendingFn, class StaffSealFn>
constexpr bool FlagAllowsPure(U32 flag, bool valid, HasFn has, PendingFn pending, StaffSealFn hasCatalyst) noexcept {
    const U32 card = CardForFlag(flag);
    if (!card) return true;
    if (valid && (has(card) || pending(card))) return false;
    if (flag == kFlagAllKnowing) return valid && hasCatalyst();
    return true;
}
constexpr bool ComputeDamageScale(bool hasCocktailUp, bool hasWitch, U32 witchStacks, bool isCocktail, bool isSpell, U32& num, U32& den) noexcept {
    num = 1000u; den = 1000u;
    bool changed = false;
    if (hasCocktailUp && isCocktail) {
        num = (num * 130u) / 100u; // 1300 / 1000 = 1.30x
        changed = true;
    }
    const U32 clamped = witchStacks > kWitchMaxStacks ? kWitchMaxStacks : witchStacks;
    if (hasWitch && clamped > 0u && (isSpell || isCocktail)) {
        num *= (1000u + kWitchPermillePerStack * clamped);
        den *= 1000u;
        changed = true;
    }
    return changed;
}

// ---- Low-level SEH-safe game reads / writes (POD locals only) ----
inline int WeaponTypeOf(int weaponId) noexcept {
    if (weaponId < 0 || !EquipAbiOk()) return -1;
    __try {
        alignas(8) U8 w[0x40]{};
        *reinterpret_cast<int*>(w) = -1;
        *reinterpret_cast<int*>(w + 0x10) = -1;
        *reinterpret_cast<int*>(w + 0x18) = -1;
        Fn<void(__fastcall*)(void*, int)>(kWeaponWrapRva)(w + 0x18, -1);
        Fn<void(__fastcall*)(void*, int)>(kWeaponRowRva)(w, static_cast<int>(static_cast<U32>(weaponId) & 0x0FFFFFFFu));
        const UP row = *reinterpret_cast<UP*>(w + 8);
        return row ? static_cast<int>(Read<std::uint16_t>(row + kWepTypeOffset, 0xFFFFu)) : -1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
inline bool IsCatalystType(int wt) noexcept { return wt == static_cast<int>(kWepTypeStaff) || wt == static_cast<int>(kWepTypeSeal); }
// 百智的盟誓: both a Staff (57) and a Sacred Seal (61) among the types.
constexpr bool CarriesStaffAndSeal(const int* types, int n) noexcept {
    bool staff = false, seal = false;
    for (int i = 0; i < n; ++i) {
        staff = staff || types[i] == static_cast<int>(kWepTypeStaff);
        seal = seal || types[i] == static_cast<int>(kWepTypeSeal);
    }
    return staff && seal;
}

// Checks all 6 carried weapon slots (left 0..2, right 0..2) for a Staff (57) and a Sacred Seal (61).
inline bool HasStaffAndSeal(UP actor) noexcept {
    if (!actor || !EquipAbiOk()) return false;
    const UP equip = Read<UP>(actor + kEquipOffset);
    if (!equip) return false;
    int types[6]{-1, -1, -1, -1, -1, -1};
    for (int i = 0; i < 6; ++i) {
        const int id = Read<int>(equip + kEquipIds + UP(i) * 4u, -1);
        if (id > 0) types[i] = WeaponTypeOf(id);
    }
    return CarriesStaffAndSeal(types, 6);
}
inline int ActiveHandWeaponType(UP actor, bool rightHand) noexcept {
    if (!actor || !EquipAbiOk()) return -1;
    const UP equip = Read<UP>(actor + kEquipOffset);
    if (!equip) return -1;
    const int slot = Read<int>(equip + (rightHand ? kEquipRightSlot : kEquipLeftSlot), -1);
    if (slot < 0 || slot > 2) return -1;
    const int id = Read<int>(equip + kEquipIds + UP(2 * slot + (rightHand ? 1 : 0)) * 4u, -1);
    return id > 0 ? WeaponTypeOf(id) : -1;
}
inline U32 BloodLevel(UP actor) noexcept {
    if (!actor) return 0;
    __try {
        const UP state = Read<UP>(actor + 0x190);
        if (!state || Read<UP>(state + 0x10) != actor) return 0;
        repeat_choice::BloodProgress held{};
        unsigned guard = 0;
        for (UP node = Read<UP>(state + 8); node && guard++ < 4096u;) {
            if (!(Read<U32>(node + 0x68) & kNodeInactive)) held.See(Read<U32>(node + 8));
            const UP next = Read<UP>(node + 0x38);
            if (next == node) break;
            node = next;
        }
        return held.Level();
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
inline U32 CountActiveEffect(UP actor, U32 effectId) noexcept {
    if (!actor) return 0u;
    __try {
        const UP state = Read<UP>(actor + 0x190);
        if (!state || Read<UP>(state + 0x10) != actor) return 0u;
        U32 count = 0u, guard = 0u;
        for (UP node = Read<UP>(state + 8); node && guard < 4096u; ++guard) {
            if (Read<U32>(node + 8) == effectId && !(Read<U32>(node + 0x68) & kNodeInactive)) ++count;
            const UP next = Read<UP>(node + 0x38);
            if (next == node) break;
            node = next;
        }
        return count;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0u; }
}
inline bool ApplyEffect(UP actor, U32 effectId) noexcept {
    if (!actor) return false;
    __try {
        Fn<UP(__fastcall*)(void*, int, bool)>(selection_abi::effectApplyRva)(reinterpret_cast<void*>(actor), static_cast<int>(effectId), false);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool RemoveOneEffect(UP actor, U32 effectId) noexcept {
    if (!actor || !RemoveAbiOk()) return false;
    __try {
        const UP state = Read<UP>(actor + 0x190);
        return state && Read<UP>(state + 0x10) == actor &&
               Fn<bool(__fastcall*)(void*, int)>(kRemoveEffectRva)(reinterpret_cast<void*>(state), static_cast<int>(effectId));
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline void SetMarker(UP actor, U32 markerId, bool want) noexcept {
    const bool has = CountActiveEffect(actor, markerId) > 0u;
    if (want && !has) (void)ApplyEffect(actor, markerId);
    else if (!want && has) { for (U32 i = 0; i < 8u && RemoveOneEffect(actor, markerId); ++i) {} }
}
// ---- Runtime state ----
inline std::atomic<U32> pendingGuard{0u};             // set by GF EldenNR_OverloadGuardV1 (ring breath cast)
inline std::atomic<U32> pendingFpRestore{0u};
inline std::atomic<std::uint64_t> lastFpAt{0u};
inline std::atomic<U32> pendingEnchantElem{0u};         // 1=Magic, 2=Fire, 3=Lightning, 4=Holy (reported by GF)
inline std::atomic<std::uint64_t> pendingEnchantAt{0u};

using quest::witchStacks;
static_assert(kWitchMaxStacks == quest::kWitchCap && kWitchMaxStacks <= 255u);
inline std::atomic<bool> witchShown{false};
inline std::atomic<bool> witchTrainingHeld{false};

struct TickState {
    UP data{};
    std::uint64_t lastMarkerSync{};
    std::uint64_t lastResiduePoll{};
    bool prevTraining{};
    U8 prevResidueMask{};
};
inline TickState tick{};

inline void ResetWitch(const char* why) noexcept {
    const U32 prev = witchStacks.exchange(0u, std::memory_order_relaxed);
    quest::witchNoted = 0u;
    const bool wasShown = witchShown.exchange(false, std::memory_order_relaxed);
    witchTrainingHeld.store(false, std::memory_order_relaxed);
    tick.prevResidueMask = 0u;
    quest::Relic(kWitchQuestSlot, false, 0u, 0u, nullptr, 0u);
    if (prev || wasShown) Log("RECLUSE_LATENT_WITCH_RESET|why=%s|prev_stacks=%u", why, prev);
}

// Called on every tick; resets only at the Roundtable Hold.: it used to reset on every tick of a run as well (only the training
// ground was skipped), so 魔女之路 never got past 1 stack outside the training ground.
inline void HubReset() noexcept {
    if (training_ground::Inside()) return;
    if (!quest::atHub.load(std::memory_order_relaxed)) return;
    if (witchStacks.load(std::memory_order_relaxed) || witchShown.load(std::memory_order_relaxed)) {
        ResetWitch("roundtable");
    }
}

// Called from ResolveHitObserver::Complete on an eligible hit by the local player on an enemy.
inline void ObserveHit(UP player, UP victimActor, std::uint64_t victimHandle, U32 attack, U32 domain, std::uint64_t now) noexcept {
    if (!player || player != LocalPlayer() || domain != 1u) return;

    // 1. 卡利亚的盟誓 (8972241): melee hit restores +6 FP (400ms ICD)
    if (!IsLatentExtraAtk(attack) && !IsCocktailAtk(attack) && !IsSpellCopyAtk(attack) &&
        !quest::SpellAttack(attack) && !quest::ArrowAttack(attack) && HasAbility(player, kCardCarian)) {
        std::uint64_t prev = lastFpAt.load(std::memory_order_relaxed);
        if (now >= prev && now - prev >= kCarianFpIcdMs) {
            if (lastFpAt.compare_exchange_strong(prev, now, std::memory_order_relaxed)) {
                pendingFpRestore.store(1u, std::memory_order_release);
            }
        }
    }

    (void)victimActor; (void)victimHandle; (void)now;   // Element Overload no longer reacts to hits
}

// Called from IroneyeTripleDamage::Settlement on the local player's hit before native damage settlement.
inline bool DamageScale(UP player, U32 attack, U32 domain, U32& num, U32& den) noexcept {
    if (domain != 1u || !player || player != LocalPlayer()) return false;
    const bool isCocktail = IsCocktailAtk(attack);
    const bool isSpell = quest::SpellAttack(attack) || IsSpellCopyAtk(attack);
    if (!isCocktail && !isSpell) return false;
    const bool hasUp = isCocktail && HasAbility(player, kCardCocktailUp);
    const U32 stacks = witchStacks.load(std::memory_order_relaxed);
    const bool hasWitch = stacks > 0u && HasAbility(player, kCardWitchPath);
    return ComputeDamageScale(hasUp, hasWitch, stacks, isCocktail, isSpell, num, den);
}

// Called from LocalRewardForge::TickImpl BEFORE quest::Tick on the game update thread.
inline void Tick(UP data, UP player, std::uint64_t now) noexcept {
    if (!data || !player || player != LocalPlayer()) return;
    if (data != tick.data) {
        ResetWitch("world_changed");
        tick.data = data;
        tick.lastMarkerSync = 0u;
        tick.lastResiduePoll = 0u;
    }

    // 1. Apply queued Carian melee +6 FP restore
    if (pendingFpRestore.exchange(0u, std::memory_order_acq_rel) != 0u) {
        if (HasAbility(player, kCardCarian)) {
            const bool ok = ApplyEffect(player, kCarianFpRestore);
            if (LogBudget()) Log("RECLUSE_LATENT_CARIAN_FP|applied=%u", ok ? 1u : 0u);
        }
    }

    // 2. Apply GF-reported exact spell element upgrade for Carian Oath (8973210..8973213), kCarianExactDelayMs after the first report
    const U32 peek = pendingEnchantElem.load(std::memory_order_acquire);
    const std::uint64_t at = pendingEnchantAt.load(std::memory_order_relaxed);
    const U32 elem = (peek != 0u && (now < at || now - at >= kCarianExactDelayMs))
        ? pendingEnchantElem.exchange(0u, std::memory_order_acq_rel) : 0u;
    if (elem >= 1u && elem <= 4u) {
        if (now >= at && now - at <= kCarianExactTtlMs && HasAbility(player, kCardCarian)) {
            const U32 enchId = kCarianEnchantBase + (elem - 1u);
            const bool ok = ApplyEffect(player, enchId);
            if (LogBudget()) Log("RECLUSE_LATENT_CARIAN_ENCHANT|elem=%u|effect=%u|applied=%u", elem, enchId, ok ? 1u : 0u);
        }
    }

    // 3. 【隐士】元素超载: guard while the ring breath lasts (GF reports the cast)
    if (pendingGuard.exchange(0u, std::memory_order_acq_rel) != 0u && HasAbility(player, kCardOverload)) {
        const bool ok = ApplyEffect(player, kOverloadGuard);
        if (LogBudget()) Log("RECLUSE_LATENT_OVERLOAD_GUARD|applied=%u", ok ? 1u : 0u);
    }

    // 4. Periodic marker sync (150ms): Blood Star stack markers (8973271..8973275) + R/L catalyst markers (8973260..8973263)
    if (now - tick.lastMarkerSync >= kMarkerSyncMs) {
        tick.lastMarkerSync = now;
        const U32 bloodCopies = BloodLevel(player);
        for (U32 tier = 1u; tier <= 5u; ++tier) {
            SetMarker(player, kBloodStackBase + tier, bloodCopies == tier);
        }
        const bool needHands = HasAbility(player, kCardCarian) || HasAbility(player, kCardAllKnowing);
        const int rType = needHands ? ActiveHandWeaponType(player, true) : -1;
        const int lType = needHands ? ActiveHandWeaponType(player, false) : -1;
        SetMarker(player, kHandRStaff, needHands && rType == static_cast<int>(kWepTypeStaff));
        SetMarker(player, kHandLStaff, needHands && lType == static_cast<int>(kWepTypeStaff));
        SetMarker(player, kHandRSeal,  needHands && rType == static_cast<int>(kWepTypeSeal));
        SetMarker(player, kHandLSeal,  needHands && lType == static_cast<int>(kWepTypeSeal));
    }

    // 5. 【隐士】任务：魔女之路 (8972245) — 0-buff stack tracker (50ms poll for rising edges of 706000..706003)
    const bool inTraining = training_ground::Inside();
    const bool atHub = quest::atHub.load(std::memory_order_relaxed);
    if (tick.prevTraining && !inTraining) {
        ResetWitch("left_training_ground");
    }
    tick.prevTraining = inTraining;

    if (now - tick.lastResiduePoll >= kResiduePollMs) {
        tick.lastResiduePoll = now;
        const bool held = HasAbility(player, kCardWitchPath);
        if (inTraining && !held && (witchStacks.load(std::memory_order_relaxed) || witchTrainingHeld.load(std::memory_order_relaxed))) {
            ResetWitch("training_cleared");
        }
        const bool activeEnv = !atHub || inTraining;
        if (!activeEnv) {
            tick.prevResidueMask = 0u;
            witchTrainingHeld.store(false, std::memory_order_relaxed);
            return;
        }
        if (held) {
            if (!witchShown.exchange(true, std::memory_order_relaxed)) {
                Log("RECLUSE_LATENT_WITCH_HELD|training=%u", inTraining ? 1u : 0u);
            }
            if (inTraining) witchTrainingHeld.store(true, std::memory_order_relaxed);
        }
        U8 mask = 0u;
        for (U32 i = 0u; i < kResidueEffects.size(); ++i) {
            if (HasAbility(player, kResidueEffects[i])) mask |= static_cast<U8>(1u << i);
        }
        const U8 rising = static_cast<U8>(mask & static_cast<U8>(~tick.prevResidueMask));
        tick.prevResidueMask = mask;
        if (held && rising != 0u) {
            U32 added = 0u;
            for (U32 i = 0u; i < 4u; ++i) if ((rising >> i) & 1u) ++added;
            U32 cur = witchStacks.load(std::memory_order_relaxed);
            const U32 next = cur + added > kWitchMaxStacks ? kWitchMaxStacks : cur + added;
            if (next != cur) {
                witchStacks.store(next, std::memory_order_relaxed);
                if (next <= 20u || next % 10u == 0u || next == kWitchMaxStacks) {
                    Log("RECLUSE_LATENT_WITCH_STACK|stacks=%u|pct=+%.1f%%|training=%u", next, double(next) * 0.1 * double(kWitchPermillePerStack), inTraining ? 1u : 0u);
                }
            }
        }
        if (!atHub) {
            const U32 stacks = witchStacks.load(std::memory_order_relaxed);
            quest::Relic(kWitchQuestSlot, witchShown.load(std::memory_order_relaxed), stacks, stacks, kWitchGoals.data(), static_cast<U32>(kWitchGoals.size()));
        }
    }
}

// Training-ground quest overlay helper called by quest::Fill so Witch Path shows live on the board in Training Ground too.
inline void OverlayTrainingWitch(U32& held, U32* count, U32* done, U32* goalRow, U32 maxTiers, U32 viewCount) noexcept {
    constexpr U32 q = quest_policy::QuestCount + kWitchQuestSlot;
    if (q >= viewCount) return;
    if (!training_ground::Inside() || !witchTrainingHeld.load(std::memory_order_relaxed)) return;
    const U32 stacks = witchStacks.load(std::memory_order_relaxed);
    held |= (1u << q);
    count[q] = stacks;
    U32 d = 0u;
    for (U32 t = 0u; t < kWitchGoals.size() && t < maxTiers; ++t) {
        goalRow[t] = kWitchGoals[t];
        if (stacks >= kWitchGoals[t]) ++d;
    }
    done[q] = d;
}

#ifdef NATIVE_SELFTEST
inline int Fixtures() noexcept {
    if (!IsVirtualFlag(kFlagCarian) || !IsVirtualFlag(kFlagAllKnowing) || !IsVirtualFlag(kFlagWitchPath) || IsVirtualFlag(19530169u) || IsVirtualFlag(19530175u)) return 1;
    // Once-only + Staff/Seal gate for 百智的盟誓
    const bool okFlag =
        FlagAllowsPure(kFlagCarian, true, [](U32){ return false; }, [](U32){ return false; }, []{ return false; }) &&
        !FlagAllowsPure(kFlagCarian, true, [](U32 id){ return id == kCardCarian; }, [](U32){ return false; }, []{ return false; }) &&
        !FlagAllowsPure(kFlagCarian, true, [](U32){ return false; }, [](U32 id){ return id == kCardCarian; }, []{ return false; }) &&
        !FlagAllowsPure(kFlagAllKnowing, true, [](U32){ return false; }, [](U32){ return false; }, []{ return false; }) &&
        FlagAllowsPure(kFlagAllKnowing, true, [](U32){ return false; }, [](U32){ return false; }, []{ return true; }) &&
        !FlagAllowsPure(kFlagAllKnowing, true, [](U32 id){ return id == kCardAllKnowing; }, [](U32){ return false; }, []{ return true; }) &&
        !FlagAllowsPure(kFlagAllKnowing, false, [](U32){ return false; }, [](U32){ return false; }, []{ return true; });
    if (!okFlag) return 2;
    {
        constexpr int both[6]{-1, 57, -1, 61, -1, -1}, staffs[6]{57, 57, -1, -1, -1, -1}, seal[6]{-1, -1, 61, -1, -1, -1}, none[6]{-1, -1, -1, -1, -1, -1};
        static_assert(CarriesStaffAndSeal(both, 6) && !CarriesStaffAndSeal(staffs, 6) && !CarriesStaffAndSeal(seal, 6) && !CarriesStaffAndSeal(none, 6));
        if (!CarriesStaffAndSeal(both, 6) || CarriesStaffAndSeal(staffs, 6) || CarriesStaffAndSeal(seal, 6)) return 2;
    }
    if (!IsCocktailAtk(82311u) || IsCocktailAtk(9795030u)) return 3;
    if (!IsCocktailAtk(9795060u) || !IsCocktailAtk(9795068u) || !IsCocktailAtk(9795200u) || !IsCocktailAtk(9795212u)) return 3;
    if (IsCocktailAtk(9795059u) || IsCocktailAtk(9795069u) || IsCocktailAtk(9795199u) || IsCocktailAtk(9795213u) || IsCocktailAtk(9795022u)) return 3;
    // Damage scale: 7A (+30%), Witch Path (0..200 -> +0.3%..+60%), combined (1.30 * 1.60 = 2.08x)
    U32 num = 0u, den = 1u;
    if (!ComputeDamageScale(true, false, 0u, true, false, num, den) || num != 1300u || den != 1000u) return 4;
    if (!ComputeDamageScale(false, true, 1u, false, true, num, den) || num != 1003000u || den != 1000000u) return 5;
    if (!ComputeDamageScale(false, true, 999u, false, true, num, den) || num != 1600000u || den != 1000000u) return 6;
    if (!ComputeDamageScale(true, true, 500u, true, false, num, den) || num != 2080000u || den != 1000000u) return 7;
    if (ComputeDamageScale(true, true, 500u, false, false, num, den)) return 8;
    // HubReset keeps the stacks during a run and clears them at the Roundtable Hold only
    {
        const bool hubWas = quest::atHub.load();
        quest::atHub.store(false);
        witchStacks.store(7u); witchShown.store(true);
        HubReset();
        const bool keptInRun = witchStacks.load() == 7u && witchShown.load();
        quest::atHub.store(true);
        HubReset();
        const bool clearedAtHub = witchStacks.load() == 0u && !witchShown.load();
        quest::atHub.store(hubWas);
        if (!keptInRun || !clearedAtHub) return 9;
    }
    // Quest View v11, v10 and v9 ABI sizes
    static_assert(sizeof(quest::View) == 2464u && sizeof(quest::ViewV10) == 2320u && sizeof(quest::ViewV9) == 2176u);
    return 0;
}
#endif

} // namespace recluse_latent

// GameplayFixes interop: the local Recluse cast a ring Affinity Breath with Element Overload -> apply the guard next tick.
extern "C" __declspec(dllexport) void __cdecl EldenNR_OverloadGuardV1() noexcept {
    recluse_latent::pendingGuard.store(1u, std::memory_order_release);
}

// GameplayFixes interop: report the exact spell element (1=Magic, 2=Fire, 3=Lightning, 4=Holy) read from Bullet->AtkParam_Pc.
extern "C" __declspec(dllexport) void __cdecl EldenNR_ReportSpellElementV1(U32 element) noexcept {
    if (element < 1u || element > 4u) return;
    // Keep the first report's time so a stream of child bullets cannot keep pushing the apply back.
    if (recluse_latent::pendingEnchantElem.load(std::memory_order_acquire) == 0u)
        recluse_latent::pendingEnchantAt.store(GetTickCount64(), std::memory_order_relaxed);
    recluse_latent::pendingEnchantElem.store(element, std::memory_order_release);
}
