#pragma once

#include <cstddef>
#include <cstdint>

constexpr std::uint32_t kNrarSnapshotSchemaVersion = 1U;
constexpr std::size_t kNrarSnapshotMaximumMembers = 16U;

struct NrarRosterMemberV1 final {
    std::uint32_t present = 0;
    std::uint32_t sourceSlot = 0;
    std::uint32_t local = 0;
    std::uint32_t stableKind = 0;  // 1=SteamID, 2=handle candidate, 3=actor candidate.
    std::uint64_t stableId = 0;
    std::uint64_t actor = 0;
    std::uint64_t handle = 0;
    std::uint64_t steamId = 0;
    std::uint32_t steamValid = 0;
    std::uint32_t reserved = 0;
    char name[96]{};
};

struct NrarRosterSnapshotV1 final {
    std::uint32_t schemaVersion = kNrarSnapshotSchemaVersion;
    std::uint32_t structSize = 0;
    std::uint32_t valid = 0;
    std::uint32_t sourceFresh = 0;
    std::uint64_t sequence = 0;
    std::uint64_t observedAtMs = 0;
    std::uint64_t sourceHeader = 0;
    std::uint64_t sourceSlots = 0;
    std::uint32_t sourceCapacity = 0;
    std::uint32_t memberCount = 0;
    std::uint32_t sourceGeneration = 0;
    std::uint32_t generationMatches = 0;
    std::uint64_t world = 0;
    std::uint64_t controlledActor = 0;
    std::uint64_t controlledHandle = 0;
    char sourceRoute[48]{};
    NrarRosterMemberV1 members[kNrarSnapshotMaximumMembers]{};
};

using NrarCopyRosterSnapshotFn = int(__cdecl*)(
    NrarRosterSnapshotV1* output,
    std::size_t outputSize);
