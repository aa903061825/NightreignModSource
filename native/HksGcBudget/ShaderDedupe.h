#pragma once
#include "../common/havok-capacity/Capacity.h"
// Shader bytecode in the GFX heap. Every shader object (ctor 1cba170, vtable 3000ab0) copies its program into a
// refcounted blob through 211a660 at 1cba263 (allocator null -> default = GFX allocator exe+39b84b8). Blob layout
// (init 212c730): +0 data, +8 data allocator, +0x10 size, +0x18 blob allocator, +0x20 refcount (lock xadd, 214eaf0 /
// 214eb90); the shader dtor (1cba32e) releases it through 212c790, which frees data and header at zero.
// Example footprint: 1470.9 MiB of programs (vanilla 931.1 + 266 added families 539.8), 381.2 MiB of the added ones are
// byte-identical to another program. The heap starts a session at ~2434 / 2560 MiB.
// Fix: the 1cba263 call goes through Create, which hands out an existing blob (AddRef) when size and bytes match.
// The table keeps one reference per blob, so a listed blob can never be freed while it is listed.
namespace ShaderDedupe {
constexpr size_t CallRva=0x1cba263,CreateRva=0x211a660,InitRva=0x212c730,ReleaseRva=0x212c790,AddRefRva=0x214eaf0,DecRva=0x214eb90;
constexpr size_t DataOffset=0,SizeOffset=0x10,AllocatorOffset=0x18,RefOffset=0x20;
using CreateFn=uint8_t(*)(void** out,const void* data,size_t size,void* allocator,void* extra);
enum class Result {Applied,AlreadyPatched,Hash,Image,Code,Stub,Protect};
const char* Name(Result result);
// Patches the rel32 of the call at CallRva to a jump stub allocated within 2 GiB.
Result Install(unsigned char* base,size_t size,const char* hash);
uint8_t Create(void** out,const void* data,size_t size,void* allocator,void* extra);
uint64_t Hash(const unsigned char* data,size_t size);
struct Stats {uint64_t calls=0,passthrough=0,shared=0,sharedBytes=0,blobs=0,blobBytes=0,orphans=0,orphanBytes=0;uintptr_t allocator=0;};
Stats Read(); // walks the table under the lock; orphans = blobs only the table still holds
// Offline tests only: replace the game's 211a660 and clear the table (leaks the old one).
void TestReset(CreateFn original);
}
