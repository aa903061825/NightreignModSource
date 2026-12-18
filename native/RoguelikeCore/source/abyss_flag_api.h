#pragma once
#include <array>
#include <cstdint>
#include <cstddef>

// Core remains the sole owner of the native flag getter/setter hooks.
// This ABI exposes only our reserved bank and a volatile, owner-bound lease.
namespace abyss_flag_abi {
inline constexpr char ExportName[]="EldenNR_AbyssFlagsV1";
inline constexpr std::uint32_t Version=1, BankFirst=7000, BankBits=1000, BankBytes=125;
inline constexpr int PacketBits=157, TokenFirst=109, TokenBits=32, SequenceFirst=141, SequenceBits=16;
constexpr int LocalFlag(int bit) noexcept {return bit<148?7152+bit:7352+bit-148;}
constexpr int NetworkFlag(int bit) noexcept {return 7813+bit;}
static_assert(SequenceFirst+SequenceBits==PacketBits);
enum class Action:std::uint32_t {Read=1,WriteLocal=2,Discovery=3,Lease=4,NetworkView=5,RunView=6};
struct Snapshot {
    std::uint32_t version=Version,size=sizeof(Snapshot);
    std::uintptr_t manager{},bank{},data{},player{};
    std::uint32_t role{},map{};
    std::uint64_t capturedAt{};
    std::array<std::uint8_t,BankBytes> bytes{};
};
struct LocalPacket {
    std::uint32_t version=Version,size=sizeof(LocalPacket);
    std::array<std::uint8_t,PacketBits> bits{};
};
struct Lease {
    std::uint32_t version=Version,size=sizeof(Lease),token{},local{},network{};
    std::uintptr_t manager{},data{},player{};
    std::uint32_t role{};
};
// Volatile, remote-owner-authenticated view. The caller validates the current
// Steam lobby owner and advancing heartbeat. No saved flag or actor slot grants it.
// enabled: 0 = deny remote mode, 1 = import, 2 = return to local (solo/host) view.
struct NetworkView {
    std::uint32_t version=Version,size=sizeof(NetworkView),enabled{};
    std::uintptr_t manager{},data{},player{};
    std::uint64_t lobby{},owner{},self{};
    std::uint32_t role{};
    std::array<std::uint8_t,PacketBits> bits{};
};
using Call=std::uint32_t(__cdecl*)(std::uint32_t,void*,std::uint32_t);
inline int Bit(const Snapshot& s,int flag) noexcept {
    if(flag<7000||flag>7999)return -1;
    const unsigned n=unsigned(flag-7000);return (s.bytes[n/8]>>(7-(n%8)))&1;
}
inline std::uint32_t Word(const Snapshot& s,bool network,int first,int count) noexcept {
    std::uint32_t value=0;
    for(int i=0;i<count;++i)value|=std::uint32_t(Bit(s,network?NetworkFlag(first+i):LocalFlag(first+i)))<<i;
    return value;
}
// Exact native group lookup, bounded to 64 tree nodes. No address-space scan.
// read(address,out) must fail without dereferencing an invalid allocation.
template<class Reader>
std::uintptr_t FindBank(std::uintptr_t manager,Reader read) noexcept {
    std::uint32_t divisor=0,stride=0;std::uintptr_t sentinel=0,node=0,candidate=0;
    if(!manager||!read(manager+0x1c,divisor)||divisor!=1000||
       !read(manager+0x20,stride)||stride<BankBytes||stride>65536||
       !read(manager+0x38,sentinel)||!sentinel||!read(sentinel+8,node))return 0;
    candidate=sentinel;bool ended=false;
    for(int depth=0;depth<64;++depth){
        std::uint8_t nil=1;std::uint32_t key=0;std::uintptr_t next=0;
        if(!node||!read(node+0x19,nil))return 0;
        if(nil){ended=true;break;}
        if(!read(node+0x20,key))return 0;
        if(key>=7){candidate=node;if(!read(node,next))return 0;}
        else if(!read(node+0x10,next))return 0;
        if(next==node)return 0;node=next;
    }
    if(!ended||candidate==sentinel)return 0;
    std::uint32_t key=0,kind=0;
    if(!read(candidate+0x20,key)||key!=7||!read(candidate+0x28,kind))return 0;
    std::uintptr_t bank=0;
    if(kind==2){if(!read(candidate+0x30,bank))return 0;}
    else if(kind==1){
        std::uint32_t index=0;std::uintptr_t arena=0;
        if(!read(candidate+0x30,index)||!read(manager+0x28,arena)||!arena)return 0;
        const auto offset=std::uint64_t(index)*stride;
        if(offset>0x7fffffffull||arena+offset<arena)return 0;bank=arena+std::uintptr_t(offset);
    }else return 0;
    return bank;
}
} // namespace abyss_flag_abi
