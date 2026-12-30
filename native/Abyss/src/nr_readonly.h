// Read-only ABI consumers extracted from the existing prototype; no ApplyEffect or inventory writes.
#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <climits>
#include <array>
namespace nr_readonly {
using UP=std::uintptr_t;using U32=std::uint32_t;using U64=std::uint64_t;
inline UP gameBase{};
const unsigned char resolverBytes[]={0x48,0x89,0x5c,0x24,0x18,0x56,0x48,0x83,0xec,0x20,0x83,0x3a,0xff,0x48,0x8b,0xda,0x48,0x8b,0xf1,0x0f,0x84,0xce,0x00,0x00};
const unsigned char updateBytes[]={0x48,0x8b,0xc1,0x48,0x8b,0x49,0x18,0x48,0xff,0x60,0x20};
const unsigned char hasBytes[]={0x48,0x8b,0x49,0x08,0x48,0x85,0xc9,0x74,0x15,0x0f,0x1f,0x80,0,0,0,0,0x39,0x51,0x08,0x74,0x0c,0x48,0x8b,0x49,0x38,0x48,0x85,0xc9,0x75,0xf2,0x32,0xc0,0xc3,0xb0,0x01,0xc3};
const unsigned char authorityBytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x30,0x48,0x8b,0xf9,0x33,0xdb,0x89,0x5c,0x24,0x20};
const unsigned char applyTailBytes[]={0xbc,0xb7,0xf2,0x02,0x48,0x8d,0x48,0x88,0x0f,0x29,0x40,0xa8,0x41,0x0f,0xb6,0xd8,0x0f,0x29,0x48,0xb8,0x0f,0x57,0xc0,0x0f};
struct Target {UP world{},local{},actor{}; U64 handle{}; U32 hp{},maximum{}; bool valid{},authority{};};
bool Copy(UP address, void* out, size_t size) noexcept {
    if (!address || !out || !size) return false;
    __try { std::memcpy(out, reinterpret_cast<const void*>(address), size); return true; }
    __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
template<class T> bool Read(UP address, T& out) noexcept {return Copy(address, &out, sizeof(out));}
bool Pointer(UP p) noexcept {return p>=0x10000 && p<0x800000000000 && (p&7)==0;}
template<size_t N> bool Exact(UP rva, const unsigned char (&bytes)[N]) noexcept {
    unsigned char found[N]{};
    return Copy(gameBase+rva,found,N) && !std::memcmp(bytes,found,N);
}
bool GameGuard() noexcept {
    IMAGE_DOS_HEADER dos{}; IMAGE_NT_HEADERS64 nt{};
    return Read(gameBase,dos) && dos.e_magic==IMAGE_DOS_SIGNATURE && dos.e_lfanew>0 && dos.e_lfanew<0x100000 &&
        Read(gameBase+dos.e_lfanew,nt) && nt.Signature==IMAGE_NT_SIGNATURE &&
        nt.FileHeader.Machine==IMAGE_FILE_MACHINE_AMD64 && nt.FileHeader.TimeDateStamp==0x69E0DC2A &&
        nt.OptionalHeader.SizeOfImage==0x07C5D600 && Exact(0x518F30,resolverBytes) && Exact(0x509150,hasBytes) &&
        Exact(0x3D3FE0,authorityBytes) && Exact(0x7B4C80,updateBytes) && Exact(0x3C7FF0,applyTailBytes);
}
UP Resolve(UP world,U64 handle) noexcept {
    __try {return reinterpret_cast<UP(__fastcall*)(void*,const U64*)>(gameBase+0x518F30)(reinterpret_cast<void*>(world),&handle);}
    __except(EXCEPTION_EXECUTE_HANDLER) {return 0;}
}
Target ReadActor(UP world,UP local,U64 handle) noexcept {
    Target t{}; UP currentWorld{},vt{},actor{},registry{},data{},owner{}; U64 h{};
    if (!Pointer(world)||!Pointer(local)||!Read(gameBase+0x3C0F0A8,currentWorld)||world!=currentWorld||
        !Read(local,vt)||vt!=gameBase+0x2C307F8 || static_cast<U32>(handle)==0xffffffff || ((handle>>28)&15)!=1) return t;
    actor=Resolve(world,handle);
    if (!Pointer(actor)||actor==local||!Read(actor,vt)||vt!=gameBase+0x2C18120||!Read(actor+8,h)||static_cast<U32>(h)!=static_cast<U32>(handle)||
        !Read(actor+0x1B8,registry)||!Pointer(registry)||!Read(registry,data)||!Pointer(data)||
        !Read(data,vt)||vt!=gameBase+0x2C10B88||!Read(data+8,owner)||owner!=actor||
        !Read(data+0x140,t.hp)||!Read(data+0x144,t.maximum)||!t.maximum||t.maximum>INT32_MAX||t.hp>t.maximum) return {};
    bool authority{};
    __try {authority=reinterpret_cast<bool(__fastcall*)(void*)>(gameBase+0x3D3FE0)(reinterpret_cast<void*>(actor));}
    __except(EXCEPTION_EXECUTE_HANDLER) {return {};}
    UP primary{},over{}; (void)Read(world+0x174E8,primary);(void)Read(world+0x174F0,over);
    if (!Read(gameBase+0x3C0F0A8,currentWorld)||currentWorld!=world||(Pointer(over)?over:primary)!=local||!Read(actor+8,h)||static_cast<U32>(h)!=static_cast<U32>(handle)) return {};
    t.world=world;t.local=local;t.actor=actor;t.handle=handle;t.valid=true;t.authority=authority;return t;
}
Target LockedTarget() noexcept {
    UP world{},primary{},over{},local{}; U64 handle{},after{};
    if (!Read(gameBase+0x3C0F0A8,world)||!Pointer(world)) return {};
    (void)Read(world+0x174E8,primary);(void)Read(world+0x174F0,over);local=Pointer(over)?over:primary;
    if (!Pointer(local)||!Read(local+0x768,handle)) return {};
    auto t=ReadActor(world,local,handle);
    if (!Read(local+0x768,after)||after!=handle) return {};
    return t;
}
bool HasEffect(UP actor,int id) noexcept {
    UP state{},owner{};
    if (!Read(actor+0x190,state)||!Pointer(state)||!Read(state+0x10,owner)||owner!=actor) return false;
    __try {return reinterpret_cast<bool(__fastcall*)(void*,int)>(gameBase+0x509150)(reinterpret_cast<void*>(state),id);}
    __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}
// The list layout is read directly from the pinned HasEffect getter: head +8,
// effect ID +8 and next +0x38. No actor mutation or native calls are needed.
struct EffectList {
    bool valid=false;
    std::array<int,133> ids{};
    unsigned count=0;
};
EffectList ReadEffectRange(UP actor,int first,int last) noexcept {
    EffectList result{};UP state{},owner{},head{};
    if(!Pointer(actor)||first>last||!Read(actor+0x190,state)||!Pointer(state)||
       !Read(state+0x10,owner)||owner!=actor||!Read(state+8,head))return result;
    UP node=head;std::array<UP,512> visited{};unsigned nodes=0;
    while(node){
        if(!Pointer(node)||nodes==visited.size())return {};
        for(unsigned i=0;i<nodes;++i)if(visited[i]==node)return {};
        visited[nodes++]=node;
        int id=-1;UP next{};
        if(!Read(node+8,id)||!Read(node+0x38,next))return {};
        if(id>=first&&id<=last){
            bool duplicate=false;for(unsigned i=0;i<result.count;++i)duplicate=duplicate||result.ids[i]==id;
            if(!duplicate){if(result.count==result.ids.size())return {};result.ids[result.count++]=id;}
        }
        node=next;
    }
    UP againState{},againOwner{},againHead{};
    if(!Read(actor+0x190,againState)||againState!=state||!Read(state+0x10,againOwner)||againOwner!=owner||!Read(state+8,againHead)||againHead!=head)return {};
    result.valid=true;return result;
}
EffectList LocalEffectRange(int first,int last) noexcept {
    IMAGE_DOS_HEADER dos{};IMAGE_NT_HEADERS64 nt{};
    if(!Read(gameBase,dos)||dos.e_magic!=IMAGE_DOS_SIGNATURE||dos.e_lfanew<=0||dos.e_lfanew>4096||
       !Read(gameBase+dos.e_lfanew,nt)||nt.Signature!=IMAGE_NT_SIGNATURE||nt.FileHeader.TimeDateStamp!=0x69E0DC2A||
       nt.OptionalHeader.SizeOfImage!=0x07C5D600||!Exact(0x509150,hasBytes))return {};
    UP world{},primary{},over{},local{},vt{};
    if(!Read(gameBase+0x3C0F0A8,world)||!Pointer(world))return {};
    (void)Read(world+0x174E8,primary);(void)Read(world+0x174F0,over);local=Pointer(over)?over:primary;
    if(!Pointer(local)||!Read(local,vt)||vt!=gameBase+0x2C307F8)return {};
    auto result=ReadEffectRange(local,first,last);
    UP afterWorld{},afterPrimary{},afterOver{};
    if(!Read(gameBase+0x3C0F0A8,afterWorld)||afterWorld!=world)return {};
    (void)Read(world+0x174E8,afterPrimary);(void)Read(world+0x174F0,afterOver);
    if((Pointer(afterOver)?afterOver:afterPrimary)!=local)return {};
    return result;
}
// The played character's HP, or -1 when it can't be read.
int LocalHp() noexcept {
    UP world{},primary{},over{},local{},vt{},registry{},data{};U32 hp{};
    if(!Read(gameBase+0x3C0F0A8,world)||!Pointer(world))return -1;
    (void)Read(world+0x174E8,primary);(void)Read(world+0x174F0,over);local=Pointer(over)?over:primary;
    if(!Pointer(local)||!Read(local,vt)||vt!=gameBase+0x2C307F8||!Read(local+0x1B8,registry)||!Pointer(registry)||
       !Read(registry,data)||!Pointer(data)||!Read(data+0x140,hp)||hp>INT32_MAX)return -1;
    return int(hp);
}
EffectList LocalAbyssEffects() noexcept {return LocalEffectRange(12540034,12540166);}
}
