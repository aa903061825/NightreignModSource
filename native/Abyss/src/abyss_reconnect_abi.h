#pragma once
#include <cstdint>
// Read-only live A/B identity from the task-built WorldReady-Repair branch.
namespace abyss_reconnect {
struct Snapshot {
 std::uint32_t version=1,size=sizeof(Snapshot);
 std::uint64_t master{},savedMaster{},expedition{},owner{},self{},generation{},revision{};
 std::uint32_t nativeLive{},reserved{};
};
using Query=std::uint32_t(__cdecl*)(Snapshot*);
inline constexpr char ExportName[]="EldenNR_ReconnectAbyssTransportV1";
}
