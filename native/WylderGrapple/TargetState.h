#pragma once
#include <cstdint>

namespace WylderGrapple {
using DecodeTarget=void*(__fastcall*)(const void*,std::uint64_t*);
using ClassifyTarget=unsigned(__fastcall*)(void*,const std::uint64_t*);
inline unsigned LatchedHit(DecodeTarget decode,ClassifyTarget classify,void* hook) {
    std::uint64_t handle=~std::uint64_t{};
    decode(static_cast<unsigned char*>(hook)+0x78,&handle);
    return classify(hook,&handle);
}
}
