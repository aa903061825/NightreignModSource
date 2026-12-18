// Read-only receipt ABI between the native opening callback and Core.
#pragma once
#include <cstdint>
namespace abyss_opening_abi {
inline constexpr std::uint32_t Version=1;
inline constexpr char ExportName[]="EldenNR_AbyssOpeningReceiptV1";
inline constexpr std::uint32_t SeedPacked=0x40000000u|7500100u;
inline constexpr std::uint32_t TalismanPacked=0x20000000u|1040u;
enum Flags:std::uint32_t { NativeConsumed=1, AbyssMode=2, SeedAttempted=4,
    SeedDelivered=8, TalismanAttempted=16, TalismanDelivered=32, CleanupVerified=64 };
struct Receipt {
    std::uint32_t size=sizeof(Receipt),version=Version;
    std::uint64_t serial=0,data=0,player=0;
    std::uint32_t flags=0,tier=0;
    std::int32_t seedIndex=-1,seedSlot=-1,seedCount=0;
    std::int32_t talismanIndex=-1,talismanSlot=-1,talismanCount=0;
};
static_assert(sizeof(Receipt)==64);
using Query=std::uint32_t(__cdecl*)(std::uintptr_t data,std::uintptr_t player,Receipt* output);
} // namespace abyss_opening_abi
