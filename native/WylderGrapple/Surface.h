#pragma once
#include "Policy.h"
#include <array>

namespace WylderGrapple {
struct Contact { V point{},normal{};std::uint64_t handle{}; };
struct ScanContacts {
    std::array<Contact,64> hits{};
    unsigned count{};
    bool overflow{};
    void Add(Contact hit) {
        if(count==hits.size()) {overflow=true;return;}
        hits[count++]=hit;
    }
    bool Selected(std::uint64_t handle,V point,V& normal) const {
        if(overflow||!Finite(point)) return false;
        bool found=false;
        for(unsigned i=0;i<count;++i) {
            const auto& hit=hits[i];
            if(hit.handle!=handle||!Finite(hit.point)||Length(Minus(hit.point,point))>0.015f) continue;
            if(!Finite(hit.normal)) return false;
            if(found&&Length(Minus(normal,hit.normal))>0.02f) return false;
            normal=hit.normal;found=true;
        }
        return found;
    }
};
struct SurfaceCache {
    struct Entry { std::uintptr_t module{};Contact hit{};std::uint64_t tick{}; };
    std::array<Entry,16> entries{};
    unsigned cursor{};
    void Store(std::uintptr_t module,Contact hit,std::uint64_t tick) {
        entries[cursor++%entries.size()]={module,hit,tick};
    }
    bool Find(std::uintptr_t module,std::uint64_t handle,V point,std::uint64_t tick,V& normal) const {
        bool found=false;std::uint64_t latest{};
        for(const auto& entry:entries) {
            if(entry.module!=module||entry.hit.handle!=handle||tick<entry.tick||tick-entry.tick>6000
               ||Length(Minus(entry.hit.point,point))>0.015f) continue;
            if(!found||entry.tick>=latest) {normal=entry.hit.normal;latest=entry.tick;found=true;}
        }
        return found;
    }
};
}
