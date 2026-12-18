#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace WylderGrapple {
struct alignas(16) V { float x{},y{},z{},w{}; };
struct Motion { V translation,rotation,other; };
struct State {
    V goal{},anchor{},normal{},landingGoal{};
    std::uintptr_t owner{};
    std::uint64_t handle{};
    float elapsed{};
    bool seen{}, wall{}, arrived{},announced{},crestPending{},cresting{};
    unsigned char padding[6]{};
};
inline bool Finite(V v) { return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z)&&std::isfinite(v.w); }
inline V Minus(V a,V b) { return {a.x-b.x,a.y-b.y,a.z-b.z,0}; }
inline float Length(V v) { return std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z); }
struct Input {
    V position{},anchor{},normal{};
    std::uintptr_t owner{};
    std::uint64_t handle{};
    float dt{};
    unsigned hitType{};
    bool local{}, pulling{}, targetValid{},surfaceValid{};
    unsigned char padding[4]{};
};
struct PullFrame {
    V direction{};
    float remaining{},dt{},speed{};
    bool arrived{};
    unsigned char padding[3]{};
};
inline float FlightSpeed(float elapsed,float remaining,float maximum) {
    const float progress=std::clamp(elapsed/.22f,0.0f,1.0f);
    const float ease=progress*progress*(3-2*progress);
    return std::min({maximum*(.18f+.82f*ease),std::sqrt(std::max(0.0f,2*48.0f*remaining)),remaining*7.0f});
}
inline bool WallNormal(V normal) {
    const float length=Length(normal);
    return Finite(normal)&&length>=0.75f&&length<=1.25f&&std::abs(normal.y)/length<=0.5f;
}
// Only an original selected raycast contact can authorize wall handling.
inline bool BeginFrame(State& state,const Input& in,PullFrame& frame) {
    if(!in.local) return false;
    if(!in.pulling || !in.targetValid || !in.surfaceValid || !WallNormal(in.normal)
       || (in.hitType!=1 && in.hitType!=11)) { state={};return false; }
    if(!std::isfinite(in.dt)||in.dt<=0||in.dt>0.10f||!Finite(in.position)||!Finite(in.anchor)) { state={};return false; }
    if(!state.seen || state.owner!=in.owner || state.handle!=in.handle || Length(Minus(state.anchor,in.anchor))>0.5f) {
        state={};state.seen=true;state.owner=in.owner;state.handle=in.handle;
        state.anchor=in.anchor;state.normal=in.normal;
        const V delta=Minus(in.anchor,in.position);
        state.wall=Length(delta)<=65.0f;
        state.goal=in.anchor;
        if(state.wall) {
            // Keep the capsule in front of the actual wall. Elevated anchors
            // retain feet clearance; collision still decides the reachable path.
            const float n=Length(in.normal);
            state.goal.x+=in.normal.x/n*0.65f;
            state.goal.z+=in.normal.z/n*0.65f;
            if(delta.y>=0.75f) {
                state.goal.y+=1.15f;state.crestPending=true;
                state.landingGoal=state.goal;
                state.landingGoal.x-=in.normal.x/n*1.30f;
                state.landingGoal.z-=in.normal.z/n*1.30f;
            }
        }
    }
    if(!state.wall) return false;
    state.elapsed+=in.dt;
    if(state.elapsed>5.0f) return false;
    if(state.crestPending&&Length(Minus(state.goal,in.position))<=.25f) {
        state.goal=state.landingGoal;state.crestPending=false;state.cresting=true;
    }
    V direction=Minus(state.goal,in.position);
    const float remaining=Length(direction);
    frame={};frame.dt=in.dt;frame.remaining=remaining;
    frame.speed=state.cresting?8.0f:FlightSpeed(state.elapsed,remaining,20.0f);
    if(remaining<=0.25f || state.arrived) {
        state.arrived=true;
        frame.arrived=true;
        return true;
    }
    frame.direction={direction.x/remaining,direction.y/remaining,direction.z/remaining,0};
    return Finite(frame.direction);
}
inline bool RedirectVelocity(const PullFrame& frame,V native,V& output,bool keepArrival=false) {
    if(!Finite(native)||!Finite(frame.direction)||!std::isfinite(frame.dt)||frame.dt<=0||frame.dt>0.1f
       ||!std::isfinite(frame.remaining)||frame.remaining<0||!std::isfinite(frame.speed)||frame.speed<0) return false;
    if(frame.arrived) {output=keepArrival?native:V{0,0,0,native.w};return true;}
    // A verified wall flight owns its speed; the old ground animation's wind-up
    // and falling gravity cannot supply enough travel before the native exit.
    const float rate=std::min(frame.speed,frame.remaining/frame.dt);
    output={frame.direction.x*rate,frame.direction.y*rate,frame.direction.z*rate,native.w};
    return Finite(output);
}
// Native ground adhesion runs AFTER Havok and adds this offset to the solved
// capsule position. Preserve the upward collision result only during wall pull.
inline bool ReleaseDownwardAdhesion(bool active,float requestedY,float solvedRise,float margin,float& offset,bool movingCrest=false) {
    if(!active||!std::isfinite(requestedY)||!std::isfinite(solvedRise)||!std::isfinite(offset)
       ||!std::isfinite(margin)||margin<0||offset>=-margin) return false;
    const bool ascending=requestedY>0.05f&&solvedRise>0.00001f;
    // After ascending, a collision-approved horizontal crest must retain its
    // solved height too. A stationary obstruction or descent cannot use this.
    const bool holding=movingCrest&&std::abs(requestedY)<=0.05f&&std::abs(solvedRise)<=0.0001f;
    if(!ascending&&!holding)return false;
    // The native airborne result is -margin (capsule center to feet), not zero.
    offset=-margin;return true;
}
}
