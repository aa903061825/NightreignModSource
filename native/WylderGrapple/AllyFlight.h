#pragma once
#include "Policy.h"

namespace WylderGrapple {
// The receiving client moves only its own player after the native hook message.
// No HP, rescue progress, downed state, remote position or packet is written.
struct AllyFlight {
    V goal{},offset{};
    std::uintptr_t owner{},source{},hook{};
    std::uint64_t sourceHandle{},generation{},started{};
    float elapsed{},lastDistance{},blockedTime{};
    bool active{},firstOutput{};
    unsigned char padding[2]{};
    bool Arm(std::uintptr_t local,std::uintptr_t shooter,std::uintptr_t module,std::uint64_t handle,
             V position,V sourcePosition,std::uint64_t now,std::uint64_t token) {
        if(!local||!shooter||local==shooter||!module||!Finite(position)||!Finite(sourcePosition))return false;
        V delta=Minus(position,sourcePosition);const float range=Length(delta);
        if(range<=2.2f||range>65)return false;
        const float horizontal=std::sqrt(delta.x*delta.x+delta.z*delta.z);
        *this={};owner=local;source=shooter;hook=module;sourceHandle=handle;generation=token;started=now;active=true;
        offset=horizontal>.001f?V{delta.x/horizontal*2.2f,.10f,delta.z/horizontal*2.2f,0}:V{0,.10f,2.2f,0};
        goal={sourcePosition.x+offset.x,sourcePosition.y+offset.y,sourcePosition.z+offset.z,1};return true;
    }
    bool Step(V position,V sourcePosition,float dt,std::uint64_t now,PullFrame& frame) {
        if(!active||!Finite(position)||!Finite(sourcePosition)||!std::isfinite(dt)||dt<=0||dt>.1f
           ||now<started||now-started>5000||(elapsed+=dt)>5.0f) {active=false;return false;}
        goal={sourcePosition.x+offset.x,sourcePosition.y+offset.y,sourcePosition.z+offset.z,1};
        V delta=Minus(goal,position);const float remaining=Length(delta);
        if(remaining>70) {active=false;return false;}
        frame={};frame.dt=dt;frame.remaining=remaining;frame.arrived=remaining<=.25f;
        frame.speed=FlightSpeed(elapsed,remaining,18.0f);
        if(!frame.arrived)frame.direction={delta.x/remaining,delta.y/remaining,delta.z/remaining,0};
        return true;
    }
    bool Observe(V position,float dt) {
        const float remaining=Length(Minus(goal,position));
        if(firstOutput&&elapsed>.15f&&remaining>=lastDistance-.002f)blockedTime+=dt;
        else blockedTime=0;
        lastDistance=remaining;firstOutput=true;
        if(remaining<=.25f||blockedTime>=.35f){active=false;return true;}
        return false;
    }
};
}
