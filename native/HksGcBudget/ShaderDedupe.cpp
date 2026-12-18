#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "ShaderDedupe.h"
#include <atomic>
#include <cstring>
#include <new>
#include <unordered_map>
#include <vector>
namespace ShaderDedupe {
const char* Name(Result r){constexpr const char* n[]={"APPLIED","ALREADY_PATCHED","REFUSED_HASH","REFUSED_IMAGE","REFUSED_CODE","REFUSED_STUB","REFUSED_PROTECT"};return n[static_cast<unsigned>(r)];}

static SRWLOCK lock=SRWLOCK_INIT;
using Table=std::unordered_map<uint64_t,std::vector<unsigned char*>>;
static Table* table; // never freed: game threads may still be inside Create at process exit
static CreateFn original;
static unsigned char* stub;
static std::atomic<uint64_t> calls,passthrough;
static uint64_t shared,sharedBytes; // under the lock

static uint64_t Rotl(uint64_t v,int r){return (v<<r)|(v>>(64-r));}
static uint64_t Load(const unsigned char* p){uint64_t v;memcpy(&v,p,8);return v;}
uint64_t Hash(const unsigned char* p,size_t n){
 constexpr uint64_t P1=0x9E3779B185EBCA87ull,P2=0xC2B2AE3D27D4EB4Full,P3=0x165667B19E3779F9ull,P4=0x85EBCA77C2B2AE63ull;
 uint64_t a=P1+P2,b=P2,c=0,d=0-P1,h;size_t i=0;
 for(;i+32<=n;i+=32){
  a=Rotl(a+Load(p+i)*P2,31)*P1;b=Rotl(b+Load(p+i+8)*P2,31)*P1;
  c=Rotl(c+Load(p+i+16)*P2,31)*P1;d=Rotl(d+Load(p+i+24)*P2,31)*P1;
 }
 h=Rotl(a,1)+Rotl(b,7)+Rotl(c,12)+Rotl(d,18)+n;
 for(;i+8<=n;i+=8)h=Rotl(h^(Rotl(Load(p+i)*P2,31)*P1),27)*P1+P4;
 for(;i<n;++i)h=Rotl(h^(p[i]*P3),11)*P1;
 h^=h>>33;h*=P2;h^=h>>29;h*=P3;h^=h>>32;
 return h;
}
static size_t BlobSize(const unsigned char* blob){return *reinterpret_cast<const size_t*>(blob+SizeOffset);}
static const void* BlobData(const unsigned char* blob){return *reinterpret_cast<void* const*>(blob+DataOffset);}
static volatile LONG* BlobRef(unsigned char* blob){return reinterpret_cast<volatile LONG*>(blob+RefOffset);}
static unsigned char* Find(const std::vector<unsigned char*>& bucket,const void* data,size_t size){
 for(auto* blob:bucket)if(BlobSize(blob)==size&&!memcmp(BlobData(blob),data,size))return blob;
 return nullptr;
}

uint8_t Create(void** out,const void* data,size_t size,void* allocator,void* extra){
 calls.fetch_add(1,std::memory_order_relaxed);
 // Only the shader path's own form (default allocator, no extra) with real bytes; everything else is the game's.
 if(!out||!data||!size||allocator||extra||!table){passthrough.fetch_add(1,std::memory_order_relaxed);return original(out,data,size,allocator,extra);}
 const uint64_t key=Hash(static_cast<const unsigned char*>(data),size);
 AcquireSRWLockExclusive(&lock);
 auto it=table->find(key);
 if(it!=table->end())if(auto* blob=Find(it->second,data,size)){
  InterlockedIncrement(BlobRef(blob));
  ++shared;sharedBytes+=size;
  ReleaseSRWLockExclusive(&lock);
  *out=blob;return 0;
 }
 ReleaseSRWLockExclusive(&lock);
 const uint8_t r=original(out,data,size,allocator,extra);
 auto* blob=static_cast<unsigned char*>(r==0?*out:nullptr);
 if(!blob||BlobSize(blob)!=size||!BlobData(blob))return r;
 AcquireSRWLockExclusive(&lock);
 try{
  auto& bucket=(*table)[key];
  // Another thread may have listed the same bytes meanwhile: keep this blob private then.
  if(!Find(bucket,data,size)){bucket.push_back(blob);InterlockedIncrement(BlobRef(blob));}
 }catch(const std::bad_alloc&){}
 ReleaseSRWLockExclusive(&lock);
 return r;
}

Stats Read(){
 Stats s;
 s.calls=calls.load(std::memory_order_relaxed);s.passthrough=passthrough.load(std::memory_order_relaxed);
 AcquireSRWLockShared(&lock);
 s.shared=shared;s.sharedBytes=sharedBytes;
 if(table)for(auto& entry:*table)for(auto* blob:entry.second){
  const size_t size=BlobSize(blob);
  ++s.blobs;s.blobBytes+=size;
  if(*BlobRef(blob)==1){++s.orphans;s.orphanBytes+=size;}
  if(!s.allocator)s.allocator=*reinterpret_cast<const uintptr_t*>(blob+AllocatorOffset);
 }
 ReleaseSRWLockShared(&lock);
 return s;
}

void TestReset(CreateFn fn){
 AcquireSRWLockExclusive(&lock);
 table=new Table();original=fn;shared=sharedBytes=0;calls=0;passthrough=0;
 ReleaseSRWLockExclusive(&lock);
}

static bool Hex(const unsigned char* data,const char* expected){
 auto digit=[](char c){return c<='9'?c-'0':c-'a'+10;};
 for(size_t i=0;expected[2*i];++i)if(data[i]!=digit(expected[2*i])*16+digit(expected[2*i+1]))return false;
 return true;
}
// First free allocation-granularity slot within +-1.75 GiB of `from`, searching down then up.
static unsigned char* AllocNear(uintptr_t from){
 SYSTEM_INFO si{};GetSystemInfo(&si);
 const uintptr_t g=si.dwAllocationGranularity,span=0x70000000,minA=reinterpret_cast<uintptr_t>(si.lpMinimumApplicationAddress),maxA=reinterpret_cast<uintptr_t>(si.lpMaximumApplicationAddress);
 const uintptr_t lo=from>minA+span?from-span:minA,hi=from<maxA-span?from+span:maxA;
 MEMORY_BASIC_INFORMATION m{};
 for(uintptr_t a=from;a>lo&&VirtualQuery(reinterpret_cast<void*>(a),&m,sizeof(m));){
  const uintptr_t base=reinterpret_cast<uintptr_t>(m.BaseAddress),top=base+m.RegionSize;
  if(m.State==MEM_FREE&&top>=g){
   const uintptr_t at=(top-g)&~(g-1);
   if(at>=base&&at>=lo)if(void* p=VirtualAlloc(reinterpret_cast<void*>(at),si.dwPageSize,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE))return static_cast<unsigned char*>(p);
  }
  if(base<=g)break;
  a=base-1;
 }
 for(uintptr_t a=from;a<hi&&VirtualQuery(reinterpret_cast<void*>(a),&m,sizeof(m));){
  const uintptr_t base=reinterpret_cast<uintptr_t>(m.BaseAddress),top=base+m.RegionSize;
  if(m.State==MEM_FREE){
   const uintptr_t at=(base+g-1)&~(g-1);
   if(at+si.dwPageSize<=top&&at<hi)if(void* p=VirtualAlloc(reinterpret_cast<void*>(at),si.dwPageSize,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE))return static_cast<unsigned char*>(p);
  }
  a=top;
 }
 return nullptr;
}

Result Install(unsigned char* b,size_t size,const char* hash){
 if(!hash||strcmp(hash,HavokCapacity::GameSha256))return Result::Hash;
 if(!b||size<HavokCapacity::ImageBytes)return Result::Image;
 auto* d=reinterpret_cast<const IMAGE_DOS_HEADER*>(b);
 if(d->e_magic!=IMAGE_DOS_SIGNATURE||d->e_lfanew<0||d->e_lfanew>0x1000)return Result::Image;
 auto* n=reinterpret_cast<const IMAGE_NT_HEADERS64*>(b+d->e_lfanew);
 if(n->Signature!=IMAGE_NT_SIGNATURE||n->FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64||n->FileHeader.TimeDateStamp!=1776344106||n->OptionalHeader.SizeOfImage!=HavokCapacity::ImageBytes)return Result::Image;
 unsigned char* const call=b+CallRva;
 auto target=[&]{int32_t rel;memcpy(&rel,call+1,4);return call+5+rel;};
 if(stub&&call[0]==0xe8&&target()==stub)return Result::AlreadyPatched;
 // Shader ctor around the call (args: &obj->+0x18, bytes, size, null, null), blob create, blob init (+0x20 = 1),
 // release (+0x20 lock dec, free at 1 -> 0) and the two atomics.
 if(!Hex(b+0x1cba249,"48895c24204533c94c8bc7488b9c24a0000000488bd3498d4e18e8f803460048895c2430")||
  !Hex(b+CreateRva,"48895c240848896c241048897424184c894c242057415641574883ec50498be84c8bf2488bf132db488b15b9d7580249")||
  !Hex(b+InitRva,"0f1002488bc10f1101f20f104a10f20f1149104c894118c7412001000000c3")||
  !Hex(b+ReleaseRva,"48895c2408574883ec20488bf94883c120e8ea23020083f8017519488b5f18488bcfe85959000090488b03488bd7488bcbff5068")||
  !Hex(b+AddRefRva,"b801000000f00fc101c3")||!Hex(b+DecRva,"b8fffffffff00fc101c3"))return Result::Code;
 if(!table){table=new(std::nothrow)Table();if(!table)return Result::Stub;try{table->reserve(1<<17);}catch(const std::bad_alloc&){}}
 original=reinterpret_cast<CreateFn>(b+CreateRva);
 unsigned char* s=AllocNear(reinterpret_cast<uintptr_t>(call+5));
 if(!s)return Result::Stub;
 const int64_t rel=reinterpret_cast<intptr_t>(s)-reinterpret_cast<intptr_t>(call+5);
 if(rel<INT32_MIN||rel>INT32_MAX){VirtualFree(s,0,MEM_RELEASE);return Result::Stub;}
 // jmp qword [rip+0] -> Create
 const unsigned char jump[6]={0xff,0x25,0,0,0,0};memcpy(s,jump,6);
 const auto fn=reinterpret_cast<uintptr_t>(&Create);memcpy(s+6,&fn,8);
 DWORD prior=0;
 if(!VirtualProtect(s,16,PAGE_EXECUTE_READ,&prior)){VirtualFree(s,0,MEM_RELEASE);return Result::Protect;}
 FlushInstructionCache(GetCurrentProcess(),s,16);
 if(!VirtualProtect(call+1,4,PAGE_EXECUTE_READWRITE,&prior)){VirtualFree(s,0,MEM_RELEASE);return Result::Protect;}
 stub=s;
 const int32_t rel32=static_cast<int32_t>(rel);
 memcpy(call+1,&rel32,4);
 DWORD ignored=0;VirtualProtect(call+1,4,prior,&ignored);
 FlushInstructionCache(GetCurrentProcess(),call,5);
 return Result::Applied;
}
}
