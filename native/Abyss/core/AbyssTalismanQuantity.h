#pragma once
#include "abyss_talisman.h"

static int CountAbyssTalisman(UP data) noexcept {
    if (!data || data != LocalData()) return -1;
    __try {
        const auto list = Fn<UP(__fastcall*)(void*)>(abi::inventoryListRva)(reinterpret_cast<void*>(data + 0x1D8));
        const U32 packed = abyss::kAccessoryCategoryBits | abyss::kOpeningTalisman;
        return list ? Fn<int(__fastcall*)(void*, const U32*)>(abi::inventoryCountRva)(reinterpret_cast<void*>(list), &packed) : -1;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
// intentionally read-only. The deprecated positive quantity grant was removed.
