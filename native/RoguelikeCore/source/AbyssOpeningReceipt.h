#pragma once
#include "abyss_opening_abi.h"
namespace abyss_core_bridge {
#if defined(ABYSS_OPENING_RECEIPT_FIXTURE) || defined(NATIVE_SELFTEST)
inline bool (*openingReceiptFixture)(UP,UP,abyss_opening_abi::Receipt&)=nullptr;
#endif
inline bool ReadNativeOpening(UP data,UP player,abyss_opening_abi::Receipt& output,bool recoverFirst=true) noexcept {
    output={};
#if defined(ABYSS_OPENING_RECEIPT_FIXTURE) || defined(NATIVE_SELFTEST)
    if(openingReceiptFixture)return openingReceiptFixture(data,player,output);
#endif
    const auto module=GetModuleHandleW(L"EldenNR-Abyss.dll");
    if(!module)return false;
    // This helper runs only on the existing Core update thread, after its exact
    // local data/player checks. Recovery is idempotent and durably claimed by Abyss.
    using Recover=void(__cdecl*)(UP,UP);
    const auto recover=reinterpret_cast<Recover>(GetProcAddress(module,"EldenNR_AbyssOpeningRecoveryV1"));
    if(recoverFirst&&recover)recover(data,player);
    const auto query=reinterpret_cast<abyss_opening_abi::Query>(GetProcAddress(module,abyss_opening_abi::ExportName));
    if(!query||!query(data,player,&output))return false;
    return output.size==sizeof(output)&&output.version==abyss_opening_abi::Version&&output.serial&&
        output.data==data&&output.player==player&&
        (output.flags&abyss_opening_abi::NativeConsumed)&&(output.flags&abyss_opening_abi::AbyssMode);
}
}
