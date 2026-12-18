#pragma once
#include "Policy.h"

namespace WylderGrapple {
// Called only under the native flight lock; time is explicit for replay.
struct Flight {
    Input target{};
    State plan{};
    std::uintptr_t hook{};
    std::uint64_t generation{},heartbeat{};
    float lastDistance{},blockedTime{};
    bool active{},finished{},firstOutput{};
    unsigned char padding[13]{};
    bool Fresh(std::uintptr_t actor,std::uint64_t now) const {
        return active&&target.owner==actor&&now>=heartbeat&&now-heartbeat<=150;
    }
    bool Pulse(const Input& candidate,std::uintptr_t module,std::uint64_t now,std::uint64_t next) {
        const bool sameWindow=target.owner==candidate.owner&&now>=heartbeat&&now-heartbeat<=150;
        if(sameWindow) {
            heartbeat=now;
            return active;
        }
        if(!candidate.local||!candidate.targetValid||!candidate.surfaceValid||!WallNormal(candidate.normal)
           ||(candidate.hitType!=1&&candidate.hitType!=11)||!Finite(candidate.anchor)||!Finite(candidate.position)
           ||Length(Minus(candidate.anchor,candidate.position))>65) return false;
        *this={};target=candidate;target.pulling=true;hook=module;generation=next;heartbeat=now;active=true;
        return true;
    }
    bool Cancel(std::uintptr_t actor,std::uint64_t token) {
        if(!active||target.owner!=actor||generation!=token) return false;
        active=false;finished=true;return true;
    }
    bool Step(std::uintptr_t actor,V position,float dt,std::uint64_t now,PullFrame& frame) {
        if(!Fresh(actor,now)) {active=false;finished=true;return false;}
        Input input=target;input.position=position;input.dt=dt;input.pulling=true;
        if(!BeginFrame(plan,input,frame)) {active=false;finished=true;return false;}
        target.position=position;
        return true;
    }
    bool Observe(V position,float dt) {
        const float remaining=Length(Minus(plan.goal,position));
        if(firstOutput&&plan.elapsed>.1f&&remaining>=lastDistance-.002f) blockedTime+=dt;
        else blockedTime=0;
        lastDistance=remaining;firstOutput=true;
        if((plan.arrived||remaining<=.25f)&&plan.crestPending) {blockedTime=0;return false;}
        if(plan.arrived||remaining<=.25f||blockedTime>=.30f) {active=false;finished=true;return true;}
        return false;
    }
};
}
