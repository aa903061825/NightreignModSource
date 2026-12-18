#pragma once
// Nightreign packets 0x2b and 0x72: preserve the original valid-entity path,
// but do not dereference the nullable entity-lookup result (0x519140).
// Both consumers are byte-identical after the lookup. Startup-only mod.
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <limits>

namespace entity_guard {
constexpr std::uint32_t kImageTimestamp = 1776344106;
constexpr std::uint32_t kImageSize = 130405888;
constexpr std::uint8_t kOriginal[] = {0x48,0x8b,0xd8,0x48,0x8b,0x10,0x48,0x8b,0xc8};
constexpr std::uint8_t kContinuation[] = {0xff,0x92,0x20,0x01,0x00,0x00,0x84,0xc0,0x0f,0x84,0x2d,0xff,0xff,0xff};
struct Site {
    std::uint32_t siteRva, continueRva, nextPacketRva, lookupRva;
    std::uint8_t lookupContext[10];
    std::uint8_t frameAlloc; // consumer frame: sub rsp,frameAlloc after push rbx
    std::uint8_t packet;
};
// 0x41c8bc: FUN_14041c7c0 (four-player crash).
// 0x4473bc: FUN_1404472a0 (and co-op client crashes).
constexpr Site kSites[] = {
    {0x41c8bc,0x41c8c5,0x41c800,0x41c8b2,{0x48,0x8d,0x54,0x24,0x28,0xe8,0x84,0xc8,0x0f,0x00},0x50,0x2b},
    {0x4473bc,0x4473c5,0x447300,0x4473b2,{0x48,0x8d,0x54,0x24,0x20,0xe8,0x84,0x1d,0x0d,0x00},0x70,0x72},
};
constexpr std::size_t kSiteCount = sizeof(kSites)/sizeof(kSites[0]);
constexpr std::size_t kCodeStride = 0x80;
constexpr std::size_t kUnwindOffset = 0x200;
constexpr std::size_t kUnwindStride = 0x10;
struct Counters { volatile long long missing; volatile long long present; };
// The thunk has no prolog; it describes the frame it inherits from the
// consumer: UWOP_ALLOC_SMALL(frameAlloc) then UWOP_PUSH_NONVOL(RBX).
inline bool BuildUnwind(std::uint8_t frameAlloc, std::uint8_t (&out)[8]) {
    if(frameAlloc<8 || frameAlloc>128 || frameAlloc%8) return false;
    const std::uint8_t info[8]={0x01,0x00,0x02,0x00,0x00,static_cast<std::uint8_t>(((frameAlloc/8-1)<<4)|0x02),0x00,0x30};
    std::memcpy(out,info,sizeof(out)); return true;
}
struct Code { std::uint8_t bytes[128]{}; std::size_t size{}; std::size_t presentOffset{}; };
inline bool Relative32(std::uintptr_t next, std::uintptr_t target, std::int32_t& value) {
    const auto diff = static_cast<std::int64_t>(target) - static_cast<std::int64_t>(next);
    if(diff < (std::numeric_limits<std::int32_t>::min)() || diff > (std::numeric_limits<std::int32_t>::max)()) return false;
    value = static_cast<std::int32_t>(diff); return true;
}
inline bool BuildCode(std::uintptr_t address, std::uintptr_t nextPacket,
                      std::uintptr_t continuation, std::uintptr_t counters, Code& out) {
    // No calls, stack changes, or unrelated register writes. The downstream
    // virtual call owns flags; the original consumer tests AL after that call.
    out = {};
    auto emit = [&](const std::uint8_t* bytes,std::size_t size) {std::memcpy(out.bytes+out.size,bytes,size);out.size+=size;};
    auto branch = [&](std::uint8_t opcode,std::uintptr_t target)->bool {
        out.bytes[out.size++] = opcode; std::int32_t displacement{};
        if(!Relative32(address+out.size+4,target,displacement)) return false;
        std::memcpy(out.bytes+out.size,&displacement,4);out.size+=4;return true;
    };
    auto increment = [&](std::uintptr_t target)->bool {
        constexpr std::uint8_t op[]={0xf0,0x48,0xff,0x05};emit(op,sizeof(op));
        std::int32_t displacement{};if(!Relative32(address+out.size+4,target,displacement))return false;
        std::memcpy(out.bytes+out.size,&displacement,4);out.size+=4;return true;
    };
    constexpr std::uint8_t test[]={0x48,0x85,0xc0,0x0f,0x85};emit(test,sizeof(test));
    const auto conditionOffset=out.size;out.size+=4;
    if(!increment(counters) || !branch(0xe9,nextPacket))return false;
    out.presentOffset=out.size;
    std::int32_t condition{};if(!Relative32(address+conditionOffset+4,address+out.presentOffset,condition))return false;
    std::memcpy(out.bytes+conditionOffset,&condition,4);
    if(!increment(counters+sizeof(long long)))return false;
    emit(kOriginal,sizeof(kOriginal));return branch(0xe9,continuation);
}
inline bool BuildPatch(std::uintptr_t site,std::uintptr_t target,std::uint8_t (&out)[sizeof(kOriginal)]) {
    std::memset(out,0x90,sizeof(out));out[0]=0xe9;std::int32_t displacement{};
    if(!Relative32(site+5,target,displacement))return false;
    std::memcpy(out+1,&displacement,4);return true;
}
}
