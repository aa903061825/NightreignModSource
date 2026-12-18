#pragma once
// Optional feature-local additions. Existing generated rules and virtual IDs
// remain byte-for-byte source-owned; normal builds enable no extension.
namespace reward_eligibility_extensions {
struct ExclusivePair { U32 flag, item, ownedA, ownedB; };
// Relic-only by design. These roots are not
// run-reward abilities. Legacy build flags must not re-enable reward entries.
inline constexpr std::array<ExclusivePair,0> pairs={};
static_assert(pairs.empty());
constexpr const ExclusivePair* Find(U32 flag) noexcept {
 for(const auto& pair:pairs)if(pair.flag==flag)return &pair;
 return nullptr;
}
template<class HasEffect> bool Allows(const ExclusivePair& pair,bool valid,HasEffect has) {
 // No borrowing of the local player's state for an unresolved recipient.
 return valid && !has(pair.ownedA) && !has(pair.ownedB);
}
#ifdef NATIVE_SELFTEST
extern "C" __declspec(dllexport) U32 RewardExclusivePairPolicyProbe(U32 flag,U32 valid,U32 ownedMask) {
 const auto* pair=Find(flag);if(!pair)return 2u; // caller must keep its original path
 return Allows(*pair,valid!=0,[&](U32 id){return id==pair->ownedA?(ownedMask&1u)!=0:(ownedMask&2u)!=0;})?1u:0u;
}
#endif
}
