#pragma once
#include <cstdint>
// Shared status and voting interface.
namespace eldennr::coop_guard_abi {
enum Stage : std::uint32_t {
    None = 0,
    Voting = 1,     // a vote is open (subject: this machine, or the teammate in `subject`)
    Passed = 2,     // 请离 passed: the subject's game closes
    Failed = 3,     // closed without enough votes: the subject stays
    Notice = 4,     // this machine only: found while not in co-op, or a join was refused
};
enum Reason : std::uint32_t { Reserved0 = 1u, Reserved1 = 2u, Reserved2 = 4u,
                              Reserved3 = 8u, Reserved4 = 16u, Kicked = 32u, Reserved6 = 64u };
struct StatusV1 {
    std::uint32_t version = 1, size = sizeof(StatusV1);
    std::uint32_t stage{};        // Stage
    std::uint32_t self{};         // 1 = this machine is the subject (or the notice)
    std::uint64_t subject{};      // Steam id of the subject
    std::uint32_t voteId{};
    std::uint32_t votes{}, need{};
    std::uint32_t voted{};        // this player has voted in voteId
    std::uint32_t leftMs{}, totalMs{};
    std::uint32_t serial{};       // changes with every new stage, notice or vote count
    std::uint32_t reasons{};      // Reason bits found on this machine
    std::uint32_t locked{};       // this game session may not co-op any more
    std::uint32_t subjectReasons{};
    char detail[64]{};            // optional UTF-8 message
};
static_assert(sizeof(StatusV1) == 128);
using StatusFn = std::uint32_t(__cdecl*)(StatusV1*);   // 1 = filled
using SwitchFn = std::uint32_t(__cdecl*)();
using TreeFn = std::uint32_t(__cdecl*)(std::uint64_t, std::uint32_t, std::uint32_t, std::uint32_t);
using SilentFn = std::uint32_t(__cdecl*)(std::uint64_t*, std::uint32_t*);
inline constexpr char SwitchExport[] = "EldenNR_CoopGuardSwitchV1", TreeExport[] = "EldenNR_CoopGuardTreeV1";
inline constexpr char SilentExport[] = "EldenNR_CoopGuardSilentV1";
using VoteFn = std::uint32_t(__cdecl*)(std::uint32_t voteId);   // 1 = sent to the party
inline constexpr char StatusExport[] = "EldenNR_CoopGuardStatusV1", VoteExport[] = "EldenNR_CoopGuardVoteV1";
}  // namespace eldennr::coop_guard_abi
