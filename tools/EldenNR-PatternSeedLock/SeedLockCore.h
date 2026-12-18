#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

namespace nrseed {
inline constexpr std::uint32_t selectionRva=0x6AEEAB, continuationRva=0x6AEEBA, boundsRva=0x6AF1DF;
inline constexpr std::uint32_t managerSlotRva=0x3C13258, gameDataSlotRva=0x3C078D0;
inline constexpr std::array<std::uint8_t,18> selectionBytes={0x8B,0xC8,0x48,0x3B,0xF9,0x0F,0x86,0x29,0x03,0x00,0x00,0x45,0x8B,0x24,0x8F,0x48,0x8B,0xCE};
inline bool pointer(std::uintptr_t p) noexcept {return p>=0x10000 && p<=0x00007FFFFFFFFFFFULL && !(p&7);}
template<class Reader,class T> bool get(Reader& read,std::uintptr_t address,T& value) noexcept {return read(address,&value,sizeof value);}
enum class Cache { Absent, Ready, Invalid };
template<class Reader> Cache tree(Reader& read,std::uintptr_t head,std::int32_t target) noexcept {
    if(!pointer(head))return Cache::Absent;
    std::uintptr_t node=0;
    if(!get(read,head+8,node))return Cache::Invalid;
    for(unsigned depth=0;depth<64;++depth) {
        if(node==head)return Cache::Absent;
        if(!pointer(node))return Cache::Invalid;
        std::uint8_t nil=0;
        std::int32_t key=0;
        if(!get(read,node+0x19,nil))return Cache::Invalid;
        if(nil)return nil==1?Cache::Absent:Cache::Invalid;
        if(!get(read,node+0x20,key))return Cache::Invalid;
        if(key==target) {
            const auto value=node+0x28;
            std::uint8_t count=0;
            if(!get(read,value+0x18,count) || count>20)return Cache::Invalid;
            unsigned night1=0,night2=0;
            for(unsigned i=0;i<count;++i) {
                std::int32_t flag=0;
                if(!get(read,value+0x24+i*8,flag))return Cache::Invalid;
                night1+=flag==7700;night2+=flag==7720;
            }
            return night1==1 && !night2?Cache::Ready:Cache::Invalid;
        }
        if(!get(read,node+(target<key?0:0x10),node))return Cache::Invalid;
    }
    return Cache::Invalid;
}
template<class Reader> Cache cached_pattern(Reader& read,std::uintptr_t manager,std::int32_t target) noexcept {
    for(const auto offset:{0xBE0u,0xBF8u}) {
        std::uintptr_t head=0;
        if(!get(read,manager+offset,head))return Cache::Invalid;
        const auto status=tree(read,head,target);
        if(status!=Cache::Absent)return status;
    }
    return Cache::Absent;
}
enum class Decision { Applied, InvalidOriginal, ManagerUnavailable, ModeUnavailable, SpecialMode, NativeOverride, TargetUnavailable };
struct Choice {std::int32_t selected;Decision decision;std::uintptr_t manager;};
template<class Reader> Choice choose(Reader& read,std::uintptr_t image,std::int32_t original,std::int32_t target,std::uint32_t count) noexcept {
    Choice result{original,Decision::InvalidOriginal,0};
    if(original<0 || static_cast<std::uint32_t>(original)>=count || target<0 || static_cast<std::uint32_t>(target)>=count)return result;
    if(!get(read,image+managerSlotRva,result.manager) || !pointer(result.manager)){result.decision=Decision::ManagerUnavailable;return result;}
    std::uintptr_t gameData=0;std::uint8_t mode=0;std::int32_t overrideId=-1;
    if(!get(read,image+gameDataSlotRva,gameData) || !pointer(gameData) || !get(read,gameData+0xD8,mode)){result.decision=Decision::ModeUnavailable;return result;}
    if(mode==1){result.decision=Decision::SpecialMode;return result;}
    if(!get(read,result.manager+0xBB4,overrideId) || overrideId!=-1){result.decision=Decision::NativeOverride;return result;}
    if(cached_pattern(read,result.manager,target)!=Cache::Ready){result.decision=Decision::TargetUnavailable;return result;}
    result.selected=target;result.decision=Decision::Applied;return result;
}

struct Code {
    std::vector<std::uint8_t> bytes;
    void add(std::initializer_list<std::uint8_t> values){bytes.insert(bytes.end(),values);}
    void qword(std::uintptr_t value){const auto p=reinterpret_cast<const std::uint8_t*>(&value);bytes.insert(bytes.end(),p,p+8);}
    void jump(std::uintptr_t target){add({0xFF,0x25,0,0,0,0});qword(target);}
};
// Only the first five native bytes are patched. Existing fallback jumps to BA
// stay valid. The original unsigned bounds branch and indexed load are retained.
inline Code relay(std::uintptr_t callback,std::uintptr_t continuation,std::uintptr_t bounds) {
    Code c;
    c.add({0x8B,0xC8,0x48,0x3B,0xF9,0x77,0x0E});c.jump(bounds);
    c.add({0x45,0x8B,0x24,0x8F});
    c.add({0x9C,0x50,0x51,0x52,0x41,0x50,0x41,0x51,0x41,0x52,0x41,0x53});
    c.add({0x49,0x89,0xE3,0x48,0x83,0xE4,0xF0,0x48,0x81,0xEC,0x90,0,0,0,0x4C,0x89,0x9C,0x24,0x80,0,0,0});
    for(std::uint8_t n=0;n<6;++n)c.add({0xF3,0x0F,0x7F,static_cast<std::uint8_t>(0x44+n*8),0x24,static_cast<std::uint8_t>(0x20+n*16)});
    c.add({0x44,0x89,0xE1,0x48,0xB8});c.qword(callback);c.add({0xFF,0xD0,0x41,0x89,0xC4});
    for(std::uint8_t n=0;n<6;++n)c.add({0xF3,0x0F,0x6F,static_cast<std::uint8_t>(0x44+n*8),0x24,static_cast<std::uint8_t>(0x20+n*16)});
    c.add({0x48,0x8B,0xA4,0x24,0x80,0,0,0,0x41,0x5B,0x41,0x5A,0x41,0x59,0x41,0x58,0x5A,0x59,0x58,0x9D});
    c.jump(continuation);return c;
}
}
