#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <bcrypt.h>
#include <array>
#include <atomic>
#include <cstdio>
#include <string>
#include "../common/minhook/include/MinHook.h"
#include "CodecPolicy.h"

namespace {
uintptr_t base{};HMODULE self{};
std::atomic<int> active{0};
bool Ready(){int state;while((state=active.load(std::memory_order_acquire))==0)Sleep(0);return state==1;}
using Reader=bool(*)(void*,void*,uint32_t);
using Writer=bool(*)(void*,void*);
using Transfer=uint64_t(*)(void*,void*,uint64_t);
void Log(const char* message){
    wchar_t path[32768]{};if(!GetModuleFileNameW(self,path,32768))return;
    auto p=wcsrchr(path,L'\\');if(!p)return;wcscpy_s(p+1,32768-size_t(p+1-path),L"RelicLoadoutCapacity.log");
    HANDLE f=CreateFileW(path,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(f!=INVALID_HANDLE_VALUE){DWORD n;WriteFile(f,message,DWORD(strlen(message)),&n,nullptr);WriteFile(f,"\r\n",2,&n,nullptr);CloseHandle(f);}
}
struct NativeStream {
    alignas(8) std::array<uint8_t,0x30> data{};
    NativeStream(bool read,std::vector<uint8_t>& b){reinterpret_cast<void*(*)(void*,bool,void*,size_t)>(base+0x186410)(data.data(),read,b.data(),b.size());}
    ~NativeStream(){reinterpret_cast<void(*)(void*)>(base+0x186490)(data.data());}
    size_t Used()const {uintptr_t p{},start{};std::memcpy(&p,data.data()+0x10,8);std::memcpy(&start,data.data()+0x20,8);return p-start;}
};
uint64_t Move(void* stream,void* data,size_t size){auto table=*reinterpret_cast<uintptr_t**>(stream);return reinterpret_cast<Transfer>(table[3])(stream,data,size);}
bool Read(void* owner,void* input,uint32_t slot){
    if(!Ready())return false;
    try {
        struct Header{uint16_t magic,version;uint32_t size;} h{};
        if(Move(input,&h,8)!=8 || h.magic!=0xC2 || !relic::OuterSize(h.version,h.size)){Log("read rejected: invalid or short outer header");return false;}
        std::vector<uint8_t> b(h.size);
        if(Move(input,b.data(),b.size())!=b.size()){Log("read rejected: short payload");return false;}
        bool repaired=false;if(!relic::PrepareRead(b,h.version,slot,&repaired)){Log("read rejected: invalid inner layout");return false;}
        NativeStream stream(true,b);
        bool ok=reinterpret_cast<Reader>(base+0x1E0D50)(owner,stream.data.data(),slot);
        if(!ok)Log("read failed: original inner codec returned false");
        else if(repaired)Log("read recovered: old five-vessel payload; 97 presets retained, missing 3 initialized empty");
        return ok;
    }catch(...){Log("read failed: allocation or C++ exception");return false;}
}
bool Write(void* owner,void* output){
    if(!Ready())return false;
    try {
        // Bounds are checked before the native serializer touches its source
        // array; it uses the owner's dynamic preset count as an end pointer.
        uint64_t heroes{},presets{};uint16_t shared{},universal{};
        auto p=static_cast<uint8_t*>(owner);std::memcpy(&heroes,p+0x28,8);std::memcpy(&presets,p+0x1F78,8);
        std::memcpy(&shared,p+0x1F80,2);std::memcpy(&universal,p+0x1F82,2);
        if(heroes>10 || presets>100 || universal>127 || shared>127 || heroes*universal+shared>127){Log("write rejected: unsupported owner counts");return false;}
        std::vector<uint8_t> b(relic::Capacity,0);NativeStream stream(false,b);
        if(!reinterpret_cast<Writer>(base+0x1E14A0)(owner,stream.data.data()) || !relic::ValidateWrite(b)){
            Log("write rejected: incomplete native serialization");return false;
        }
        relic::Layout l;relic::Inspect(b,308,l);
        if(stream.Used()!=l.end){Log("write rejected: serialized extent mismatch");return false;}
        struct Header{uint16_t magic,version;uint32_t size;} h{0xC2,3,uint32_t(relic::Capacity)};
        if(Move(output,&h,8)!=8 || Move(output,b.data(),b.size())!=b.size()){Log("write failed: outer stream short write");return false;}
        return true;
    }catch(...){Log("write failed: allocation or C++ exception");return false;}
}
bool FileIdentity(){
    wchar_t path[32768]{};if(!GetModuleFileNameW(nullptr,path,32768))return false;
    HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE)return false;
    BCRYPT_ALG_HANDLE alg{};BCRYPT_HASH_HANDLE hash{};std::array<uint8_t,32> digest{};bool ok=false;
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0 && BCryptCreateHash(alg,&hash,nullptr,0,nullptr,0,0)>=0){
        std::array<uint8_t,65536> chunk{};DWORD n{};ok=true;
        while(true){if(!ReadFile(file,chunk.data(),DWORD(chunk.size()),&n,nullptr)){ok=false;break;}if(!n)break;if(BCryptHashData(hash,chunk.data(),n,0)<0){ok=false;break;}}
        if(ok)ok=BCryptFinishHash(hash,digest.data(),DWORD(digest.size()),0)>=0;
    }
    if(hash)BCryptDestroyHash(hash);if(alg)BCryptCloseAlgorithmProvider(alg,0);CloseHandle(file);
    const char* text="9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a";
    char actual[65]{};for(size_t i=0;i<32;++i)sprintf_s(actual+2*i,3,"%02x",digest[i]);return ok && strcmp(actual,text)==0;
}
bool Bytes(size_t rva,const std::initializer_list<uint8_t>& b){return memcmp(reinterpret_cast<void*>(base+rva),b.begin(),b.size())==0;}
bool Limit(uint8_t value){auto p=reinterpret_cast<uint8_t*>(base+0x27BF96A);DWORD old{};if(!VirtualProtect(p,1,PAGE_EXECUTE_READWRITE,&old))return false;*p=value;FlushInstructionCache(GetCurrentProcess(),p,1);DWORD unused{};return VirtualProtect(p,1,old,&unused)!=0;}
bool Install(){
    if(!Bytes(0x1DFB90,{0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x18}) ||
       !Bytes(0x1DFCA0,{0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x18}) ||
       !Bytes(0x27BF968,{0x83,0xf9,0x75}) || !Bytes(0x1E14A0,{0x48,0x89,0x6c,0x24,0x20,0x56}) ||
       !Bytes(0x1E0D50,{0xe9,0xf6,0x35,0x93,0x06}) ||
       !Bytes(0x186410,{0x40,0x53,0x48,0x83,0xec,0x20}))return false;
    auto init=MH_Initialize();if(init!=MH_OK && init!=MH_ERROR_ALREADY_INITIALIZED)return false;
    auto read=reinterpret_cast<void*>(base+0x1DFB90);auto write=reinterpret_cast<void*>(base+0x1DFCA0);
    if(MH_CreateHook(read,reinterpret_cast<void*>(&Read),nullptr)!=MH_OK)return false;
    if(MH_CreateHook(write,reinterpret_cast<void*>(&Write),nullptr)!=MH_OK){MH_RemoveHook(read);return false;}
    if(MH_QueueEnableHook(read)!=MH_OK || MH_QueueEnableHook(write)!=MH_OK || MH_ApplyQueued()!=MH_OK){
        active.store(-1,std::memory_order_release);MH_DisableHook(read);MH_DisableHook(write);MH_RemoveHook(read);MH_RemoveHook(write);return false;
    }
    // The original reader must never observe the raised bound with its old
    // buffer. Both guarded wrappers are installed before changing the limit.
    if(!Limit(127)){
        active.store(-1,std::memory_order_release);
        if(Limit(117)){MH_DisableHook(read);MH_DisableHook(write);MH_RemoveHook(read);MH_RemoveHook(write);}
        return false;
    }
    active.store(1,std::memory_order_release);
    return true;
}
DWORD WINAPI Start(void*){base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if(!FileIdentity()){Log("DISABLED: executable identity mismatch");return 0;}
    const bool ok=Install();if(!ok)active.store(-1,std::memory_order_release);
    Log(ok?"ACTIVE: read limit127, payload0x3000, old save compatibility enabled":"DISABLED: patch ownership or hook installation failed");return 0;
}
}
// Test harness binds a private mapped image; it never changes a game process.
#ifdef RELIC_CODEC_FIXTURE
extern "C" __declspec(dllexport) void RelicFixtureBind(void* image){base=reinterpret_cast<uintptr_t>(image);active.store(1);}
extern "C" __declspec(dllexport) bool RelicFixtureInstall(void* image){base=reinterpret_cast<uintptr_t>(image);active.store(0);const bool ok=Install();if(!ok)active.store(-1);return ok;}
extern "C" __declspec(dllexport) bool RelicFixtureRead(void* owner,void* stream,uint32_t slot){return Read(owner,stream,slot);}
extern "C" __declspec(dllexport) bool RelicFixtureWrite(void* owner,void* stream){return Write(owner,stream);}
#endif
BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID){if(reason==DLL_PROCESS_ATTACH){self=module;DisableThreadLibraryCalls(module);
#ifndef RELIC_CODEC_FIXTURE
    HANDLE thread=CreateThread(nullptr,0,Start,nullptr,0,nullptr);if(thread)CloseHandle(thread);
#endif
}return TRUE;}
