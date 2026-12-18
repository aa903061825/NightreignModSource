#pragma once
#include "Policy.h"

namespace WylderGrapple {
using VelocitySubmit=void(__fastcall*)(void*,const V*);
struct VelocityRoute {
    PullFrame frame{};
    void* controllers[2]{};
    unsigned calls{};
    unsigned redirected{};
    void* lastController{};
    V native{},submitted{};
};
// The scope begins on every active pull frame, even when animation root motion
// is zero. Redirect the actual native world velocity at its final submission.
inline void RouteVelocity(VelocitySubmit original,VelocityRoute* route,void* controller,const V* requested) {
    if(!route || !controller || (route->controllers[0]!=controller && route->controllers[1]!=controller)) {
        original(controller,requested);return;
    }
    ++route->calls;route->lastController=controller;route->native=*requested;
    V adjusted{};
    if(RedirectVelocity(route->frame,*requested,adjusted)) {
        ++route->redirected;route->submitted=adjusted;
        original(controller,&adjusted);
    } else {
        route->submitted=*requested;
        original(controller,requested);
    }
}
}
