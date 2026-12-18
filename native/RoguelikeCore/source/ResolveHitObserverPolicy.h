#pragma once
#include <cstdint>

// Pure settlement/ownership decision. No game reads, writes, hooks or telemetry.
namespace resolve_observer_policy {
using Address=std::uintptr_t;
using Word=std::uint32_t;
struct Victim {
    Address actor{},handle{},data{};
    Word hp{},maximum{};
    bool valid{},enemy{};
};
struct Owner {
    Address player{},playerHandle{},body{},bodyHandle{};
    bool valid{};
};
struct Evidence {
    Victim before{},after{};
    Owner ownerBefore{},ownerAfter{};
    Address attacker{},hitData{};
    Word attack{},domain{},sourceFlags{};
    bool hitReadable{},returnedNormally{};
};
struct Decision {bool eligible{};Address player{};Word flags{};};
inline bool StableVictim(const Victim& a,const Victim& b) noexcept {
    return a.valid&&b.valid&&a.enemy&&b.enemy&&a.actor&&a.handle&&a.data&&
        a.actor==b.actor&&a.handle==b.handle&&a.data==b.data&&
        a.maximum&&a.maximum<100000000&&a.maximum==b.maximum&&
        a.hp>0&&a.hp<=a.maximum&&b.hp<=a.hp;
}
inline Decision Decide(const Evidence& e) noexcept {
    if(!e.returnedNormally||!e.hitReadable||!e.hitData||!e.attack||e.domain>=2||
       (e.sourceFlags&5u)||!StableVictim(e.before,e.after))return {};
    const auto& a=e.ownerBefore;const auto& b=e.ownerAfter;
    if(!a.valid||!b.valid||!a.player||!a.playerHandle||a.player!=b.player||
       a.playerHandle!=b.playerHandle)return {};
    // A possessed enemy body is never a healing target, before OR after a swap.
    if(e.before.actor==a.player||e.before.actor==a.body||
       e.after.actor==b.player||e.after.actor==b.body)return {};
    if(e.attacker==a.player)return {true,a.player,0};
    if(e.attacker&&e.attacker==a.body&&a.body!=a.player&&a.bodyHandle&&
       a.body==b.body&&a.bodyHandle==b.bodyHandle)return {true,a.player,2};
    // Party members, summoned allies and unresolved ownership never qualify.
    return {};
}
// The exported compatibility callback must have exactly one owner at a time.
inline bool ForwardLegacy(bool observerFullyActive) noexcept {
    return !observerFullyActive;
}
}
