#pragma once
// Same guarded three-argument quantity endpoint already used for stone/service
// successful debits. Only this reserved Goods ID and exactly -1 are accepted.
bool NativeAbyssSeedQuantity(UP data, int amount) noexcept {
    static_assert(abyss::kGoldenSeedGoods>0 && abyss::kGoldenSeedGoods<0x7fffffu, "ordinary Goods ID must survive native encoding");
    if (!data || data != LocalData() || readyData.load() != data || !ready.load() || amount != -1) return false;
    __try {
        Fn<void(__fastcall*)(int, int, int)>(abi::itemQuantityChangeRva)(
            static_cast<int>(selection_abi::goodsCategoryBits), static_cast<int>(abyss::kGoldenSeedGoods), amount);
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER) {
        Log("ABYSS_SEED_QUANTITY_EXCEPTION|amount=%d|seed_scope_disabled_no_replay", amount); return false;
    }
}
