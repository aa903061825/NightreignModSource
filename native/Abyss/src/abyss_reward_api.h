#pragma once
#include <cstdint>

// Production ABI: exactly two uint32_t arguments, as specified by PHASE2A.
// The return value acknowledges queue admission, never an in-game pickup.
namespace abyss_reward_abi {
inline constexpr const char* ExportName = "EldenNR_AbyssRewardV1";
enum class Reason : std::uint32_t { FirstDay = 1, SecondDay = 2, ThirdDay = 3, LevelUp = 4, GoldenSeedUse = 5 };
enum class Result : std::uint32_t { NotReady = 0, Queued = 1, Invalid = 2, QueueFull = 3 };
using Call = std::uint32_t(__cdecl*)(std::uint32_t lot, std::uint32_t reason);
inline constexpr const char* SeedExportName = "EldenNR_AbyssSeedV1";
enum class SeedAction : std::uint32_t { PrepareRun = 1, GrantOpening = 2, EndRun = 3, Query = 4 };
enum SeedStatus : std::uint32_t { Prepared = 1, OpeningGranted = 2, SeedFailed = 4, Ended = 8 };
// Mutations acknowledge scheduling; Query reports actual inventory readback.
using SeedCall = std::uint32_t(__cdecl*)(std::uint32_t action, std::uint32_t runToken);
inline constexpr const char* TalismanExportName = "EldenNR_AbyssTalismanV1";
enum class TalismanAction : std::uint32_t { GrantOpening = 1, Query = 2 };
enum TalismanStatus : std::uint32_t { TalismanPending = 1, TalismanGranted = 2, TalismanFailed = 4, TalismanCancelled = 8, TalismanPickupReady = 16 };
using TalismanCall = std::uint32_t(__cdecl*)(std::uint32_t action, std::uint32_t runToken);
inline constexpr const char* ContextExportName = "EldenNR_AbyssRunContextV1";
enum class ContextAction : std::uint32_t { ConfirmActive = 1, Suspend = 2, ConfirmRedTestActive = 3 };
// The confirmed stable N packet is authoritative when the native map getter
// returns its unavailable sentinel. Caller supplies no inventory/native pointer.
using ContextCall = std::uint32_t(__cdecl*)(std::uint32_t action, std::uint32_t runToken, std::uint32_t tier);
inline constexpr const char* HealthExportName = "EldenNR_AbyssRewardHealthV1";
enum HealthStatus : std::uint32_t { Installing = 1, Installed = 2, Ready = 4, InstallRejected = 8, Faulted = 16 };
// Read only. Resolving an export alone does not prove installation succeeded.
using HealthCall = std::uint32_t(__cdecl*)();
} // namespace abyss_reward_abi
