#pragma once
#include <cstdint>
#include <cstring>
#include <vector>

namespace relic {
constexpr size_t Capacity = 0x3000;
inline uint16_t U16(const std::vector<uint8_t>& b,size_t p){uint16_t v;std::memcpy(&v,b.data()+p,2);return v;}
inline bool OuterSize(uint16_t version,size_t n){
    return (version==1 && n==0xC00)||(version==2 && n==0x1000)||
           (version==3 && (n==0x2C00 || n==Capacity));
}
struct Layout {size_t heroes{},universal{},shared{},presets{},vesselStride{},presetStride{},presetStart{},end{};};
inline bool Inspect(const std::vector<uint8_t>& b,uint32_t slot,Layout& l){
    if(b.size()<12 || U16(b,0)<1 || U16(b,0)>3)return false;
    l.heroes=U16(b,2);l.universal=U16(b,4);l.shared=U16(b,6);l.presets=U16(b,8);
    const size_t limit=slot<201?152:(slot<207?118:127);
    if(l.heroes>10 || l.presets>100 || l.universal>limit || l.shared>limit || l.heroes*l.universal+l.shared>limit)return false;
    l.vesselStride=slot<201?16:28;l.presetStride=slot<201?32:(slot<207?40:80);
    l.presetStart=(12+l.heroes*(8+l.universal*l.vesselStride)+l.shared*l.vesselStride+7)&~size_t(7);
    l.end=l.presetStart+l.presets*l.presetStride;
    return true;
}
// All native reads are preflighted: the native decoder dereferences a null
// bounds-check result. Only the independently observed old five-vessel tail
// truncation is recoverable. No inventory or unrelated save section is changed.
inline bool PrepareRead(std::vector<uint8_t>& b,uint16_t outer,uint32_t slot,bool* repaired=nullptr){
    if(repaired)*repaired=false;
    if(!OuterSize(outer,b.size()))return false;
    Layout l;if(!Inspect(b,slot,l))return false;
    if(l.end>b.size()){
        if(!(outer==3 && b.size()==0x2C00 && slot>=207 && U16(b,0)==3 && l.heroes==10 && l.universal==5 && l.shared==70 && l.presets==100))return false;
        const size_t complete=(b.size()-l.presetStart)/l.presetStride;
        if(complete!=97 || l.end>Capacity)return false;
        b.resize(Capacity,0);
        for(size_t i=complete;i<100;++i){
            const size_t p=l.presetStart+i*80;
            std::memset(b.data()+p,0,80);const int32_t none=-1;std::memcpy(b.data()+p+44,&none,4);
        }
        for(size_t i=0;i<l.heroes;++i){const size_t p=12+i*(8+l.universal*l.vesselStride);if(b[p+1]>=complete && b[p+1]<100)b[p+1]=255;}
        if(repaired)*repaired=true;
    }
    bool seen[11]{};
    for(size_t i=0;i<l.heroes;++i){
        const size_t p=12+i*(8+l.universal*l.vesselStride);const auto h=b[p];
        if(h<1 || h>10 || seen[h])return false;seen[h]=true;
        if(slot>=307 && b[p+1]!=255 && b[p+1]>=100)return false;
    }
    // Older preset representations are converted by the original decoder.
    if(slot>=207)for(size_t i=0;i<l.presets;++i)if(b[l.presetStart+i*80+1]>10)return false;
    return true;
}
inline bool ValidateWrite(const std::vector<uint8_t>& b){
    Layout l;
    if(b.size()!=Capacity || !Inspect(b,308,l) || U16(b,0)!=3 || l.presets!=100 || l.end>b.size())return false;
    auto copy=b;return PrepareRead(copy,3,308);
}
}
