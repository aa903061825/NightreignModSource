#pragma once
#include "Policy.h"
#include <cstddef>

namespace WylderGrapple {
// Original hookshot helper's in/out record. The engine produces every result
// field, including bone coordinates and its target identity.
struct alignas(16) AimQuery {
    V from{},delta{},hit{};
    unsigned char valid{},reserved0[3]{};float fraction{};
    std::uint64_t target{~std::uint64_t{}};
    int bone{-1};unsigned reserved1[3]{};
    V bonePoint{};unsigned char aimMatch{},reserved2[15]{};V aimPoint{};
};
static_assert(sizeof(AimQuery)==0x80&&offsetof(AimQuery,valid)==0x30&&offsetof(AimQuery,target)==0x38&&offsetof(AimQuery,bonePoint)==0x50);
struct AimChoice {
    V point{},delta{};std::uintptr_t actor{};float score{2},distance{};
    bool Consider(std::uintptr_t candidate,V target,const AimQuery& query) noexcept {
        if(!candidate||!Finite(target)||!Finite(query.from)||!Finite(query.delta))return false;
        const float length=Length(query.delta);const V to=Minus(target,query.from);const float range=Length(to);
        if(length<.1f||range<.25f||range>length)return false;
        const float cosine=(to.x*query.delta.x+to.y*query.delta.y+to.z*query.delta.z)/(range*length);
        constexpr float coneCosine=.9781476f; // 12 degrees; the native ray length is retained.
        if(!std::isfinite(cosine)||cosine<coneCosine)return false;
        const float next=1.0f-cosine;
        if(actor&&(next>score+.00001f||(std::abs(next-score)<=.00001f&&range>=distance)))return false;
        actor=candidate;point=target;score=next;distance=range;
        delta={to.x/range*length,to.y/range*length,to.z/range*length,query.delta.w};return true;
    }
};
}
