#pragma once
#include "Policy.h"
namespace WylderGrapple {
struct Momentum {
    V velocity{};
    std::uintptr_t owner{};
    std::uint64_t generation{},started{};
    float elapsed{},limit{.85f};
    unsigned health{};
    bool active{},landed{};
    unsigned char padding[10]{};
    void Arm(std::uintptr_t actor,std::uint64_t token,V solved,std::uint64_t now,unsigned hp=1) {
        *this={};limit=.85f;
        const float horizontal=std::sqrt(solved.x*solved.x+solved.z*solved.z);
        if(!actor||!hp||!Finite(solved)||horizontal<.25f)return;
        const float scale=std::min(1.0f,20.0f/horizontal);
        velocity={solved.x*scale,0,solved.z*scale,0};owner=actor;generation=token;started=now;health=hp;active=true;
    }
    bool Fresh(std::uintptr_t actor,std::uint64_t now)const {
        return active&&owner==actor&&now>=started&&now-started<=1500;
    }
    bool Step(std::uintptr_t actor,float dt,std::uint64_t now,PullFrame& frame) {
        if(!Fresh(actor,now)||!std::isfinite(dt)||dt<=0||dt>.1f||(elapsed+=dt)>=limit){active=false;return false;}
        const float progress=std::clamp(elapsed/limit,0.0f,1.0f);
        frame={};frame.dt=dt;frame.direction=velocity;
        frame.speed=1-progress*progress*(3-2*progress);return true;
    }
    void CheckHealth(unsigned hp){if(!hp||hp<health)active=false;health=hp;}
    void Observe(bool grounded,V requested,V solved) {
        // Remove the component actually rejected by this collision solve.
        // The next frame must not add that component back into a wall.
        const V lost={requested.x-solved.x,0,requested.z-solved.z,0};
        const float squared=lost.x*lost.x+lost.z*lost.z;
        const float projection=velocity.x*lost.x+velocity.z*lost.z;
        if(Finite(lost)&&squared>.0001f&&projection>0){velocity.x-=lost.x*projection/squared;velocity.z-=lost.z*projection/squared;}
        if(Length(velocity)<.25f)active=false;
        if(grounded&&!landed){landed=true;limit=std::min(limit,elapsed+.14f);}
    }
};
inline bool CarryMomentum(const PullFrame& frame,V native,V& output) {
    if(!Finite(native)||!Finite(frame.direction)||!std::isfinite(frame.speed)||frame.speed<0||frame.speed>1)return false;
    const float blend=frame.speed;
    output={native.x+(frame.direction.x-native.x)*blend,native.y,
            native.z+(frame.direction.z-native.z)*blend,native.w};
    return Finite(output);
}
}
