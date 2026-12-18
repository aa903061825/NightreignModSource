#pragma once
#include <cstdint>
// Co-op routing for the enemy poison/rot lifecycle.
//
// 0x3C80A0 (ChrIns apply entry) resolves the requested SpEffect ID through
// 0x5077A0 before anything else; the resolved ID (r15d) then drives the PARAM
// row lookup, the ailment hit record, the local admission 0x3DB410 and the
// multiplayer broadcast (packet 0x24 via 0x51B8D0). 0x5077A0 has exactly one
// caller (0x3C8108). Routing the enemy copy there makes every machine receive
// the copy instead of the icon-less native buildup row.
//
// Remote machines admit broadcast effects through 0x3CE4E0 (chr, id, seq, rate)
// -> 0x5058A0 -> 0x50D060: no 0x3DB410, so neither the thread context used by
// the conflict hook nor the per-layer settlement ran there. Callers: 0x24
// receiver 0xDDB120, list receiver 0xDDBFC0, full list sync 0x4E6E90, 0x672700.
//
// Both entries are optional: a guard or creation failure leaves the three
// original lifecycle entries active (the pre-behaviour).
namespace coop_sync {
inline constexpr std::uintptr_t kSubstituteRva=0x5077a0;
inline constexpr unsigned char kSubstituteBytes[]={0x40,0x55,0x57,0x41,0x56,0x48,0x83,0xec,0x40,0x48,0x8b,0xf9,0x41,0x89,0x10,0x40};
inline constexpr std::uintptr_t kPacketAddRva=0x3ce4e0;
inline constexpr unsigned char kPacketAddBytes[]={0x40,0x53,0x55,0x56,0x48,0x83,0xec,0x40,0x8b,0xf2,0x0f,0x29,0x74,0x24,0x30,0x0f};
// SpEffect manager (ChrIns+0x190) keeps its owner at +0x10: the update loop
// 0x50ACD0 passes [manager+0x10] to 0x3C7FD0 for replace/cycle successors.
inline constexpr std::size_t kActorManagerOffset=0x190;
inline constexpr std::size_t kManagerOwnerOffset=0x10;
}
