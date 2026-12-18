#pragma once
#include <cstdint>
#include <cstddef>

namespace WylderGrapple {
// Public DebugPanelApi rescue ABI v1/capability 3. This is an observation;
// publication and all rescue state remain owned by the paired test Core.
struct RescueSnapshot {
    std::uint32_t size{80},version{1},capability{3},state{};
    std::uint64_t player{},data{},tick{},targetHandle{};
    std::uint32_t map{},level{1},gaugeMilli{},maximumMilli{},failure{},exception{},serial{},reserved{};
};
static_assert(sizeof(RescueSnapshot)==80&&offsetof(RescueSnapshot,targetHandle)==0x28&&offsetof(RescueSnapshot,reserved)==0x4c);
inline bool RescueReady(const RescueSnapshot& s,std::uint64_t now) noexcept {
    if(s.size!=80||s.version!=1||s.capability!=3||!s.player||!s.data||!s.tick||now<s.tick||now-s.tick>=2000
       ||!s.targetHandle||(s.targetHandle&0xffffffffffULL)==0xffffffffffULL||!s.serial||s.level<1||s.level>3
       ||!s.map||s.map==0xffffffffu||s.failure||s.exception)return false;
    return s.state==3&&s.gaugeMilli>0&&(s.reserved&63)==63;
}
struct RescueBinding {
    std::uintptr_t world{};
    std::uint64_t handle{};
    std::uint32_t serial{};
    bool Same(const RescueBinding& other) const noexcept {return world==other.world&&handle==other.handle&&serial==other.serial;}
};
}
