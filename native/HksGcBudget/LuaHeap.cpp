#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "LuaHeap.h"
#include <cstring>
namespace LuaHeap {
const char* Name(Result r){constexpr const char* n[]={"APPLIED","ALREADY_PATCHED","REFUSED_HASH","REFUSED_IMAGE","REFUSED_CODE","REFUSED_HEAP_NAME","REFUSED_LATE","REFUSED_BUDGET","REFUSED_PROTECT","PROTECTION_RESTORE_FAILED"};return n[static_cast<unsigned>(r)];}
// "??" matches any byte (used only for the one displacement byte that the guard changes).
static bool Hex(const unsigned char* data,const char* expected){
 auto digit=[](char c){return c<='9'?c-'0':c-'a'+10;};
 for(size_t i=0;expected[2*i];++i)if(expected[2*i]!='?'&&data[i]!=digit(expected[2*i])*16+digit(expected[2*i+1]))return false;
 return true;
}
static Result Identity(const unsigned char* b,size_t size,const char* hash){
 if(!hash||strcmp(hash,HavokCapacity::GameSha256))return Result::Hash;
 if(!b||size<HavokCapacity::ImageBytes)return Result::Image;
 auto* d=reinterpret_cast<const IMAGE_DOS_HEADER*>(b);
 if(d->e_magic!=IMAGE_DOS_SIGNATURE||d->e_lfanew<0||d->e_lfanew>0x1000)return Result::Image;
 auto* n=reinterpret_cast<const IMAGE_NT_HEADERS64*>(b+d->e_lfanew);
 if(n->Signature!=IMAGE_NT_SIGNATURE||n->FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64||n->FileHeader.TimeDateStamp!=1776344106||n->OptionalHeader.SizeOfImage!=HavokCapacity::ImageBytes)return Result::Image;
 return Result::Applied;
}
static uint64_t* Budget(unsigned char* b,size_t profile){return reinterpret_cast<uint64_t*>(b+BudgetTableRva+8*(profile*ProfileStride+LuaIndex));}
static bool HeapCreated(const unsigned char* b){
 auto* heap=reinterpret_cast<const uint64_t*>(b+HeapRva);return heap[1]||heap[2];
}

Result ApplyCapacity(unsigned char* b,size_t size,const char* hash){
 if(auto r=Identity(b,size,hash);r!=Result::Applied)return r;
 // f65450 name lookup + the LUA creation site that passes its result straight to VirtualAlloc/heap init.
 if(!Hex(b+0xf65450,"48895c240848897c2410488bc24c8d15ec46a702488bd9488d3dd247a7024533db4d8b0a488bd34c2bcb660f1f440000")||
  !Hex(b+0xf654b2,"8b056c8b4c03488b5c2408488b7c2410486bc81e4963c34803c8488d056d47a702488b04c8c3")||
  !Hex(b+CreateRva,"488d0d5372d601e8964c0000488bf041b90400000041b800101000488bd033c9ff1508ebe2ff488bf84c8d3da275a7024885c074534c8bc6488bd0488d0db875a702e83b862301"))return Result::Code;
 const auto image=reinterpret_cast<uintptr_t>(b);
 const auto name=*reinterpret_cast<const uintptr_t*>(b+NameTableRva+LuaIndex*8);
 if(name<image||name>image+size-8||memcmp(reinterpret_cast<const void*>(name),L"LUA",8))return Result::Name;
 // Loading after VirtualAlloc cannot resize the heap. Never touch its bookkeeping.
 if(HeapCreated(b))return Result::Late;
 bool all=true;
 for(size_t p=0;p<Profiles;++p){const auto v=*Budget(b,p);if(v!=OriginalBytes&&v!=ExpandedBytes)return Result::Budget;all=all&&v==ExpandedBytes;}
 if(all)return Result::AlreadyPatched;
 for(size_t p=0;p<Profiles;++p){
  auto* slot=reinterpret_cast<volatile LONG64*>(Budget(b,p));
  MEMORY_BASIC_INFORMATION m{};
  if(!VirtualQuery(const_cast<LONG64*>(slot),&m,sizeof(m))||m.State!=MEM_COMMIT||(m.Protect&(PAGE_GUARD|PAGE_NOACCESS))||
   !(m.Protect&(PAGE_READWRITE|PAGE_WRITECOPY|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY)))return Result::Protect;
  const auto prior=InterlockedCompareExchange64(slot,ExpandedBytes,OriginalBytes);
  if(prior!=static_cast<LONG64>(OriginalBytes)&&prior!=static_cast<LONG64>(ExpandedBytes))return Result::Budget;
 }
 return Result::Applied;
}

Result ApplyFreeGuard(unsigned char* b,size_t size,const char* hash){
 if(auto r=Identity(b,size,hash);r!=Result::Applied)return r;
 // Grow: alloc -> rdi; old array r12 non-null; null result jumped to the old-array free at 22d0781,
 // patched target 22d0793 is the existing null check that raises error 4.
 // Resize: stub 7081702 copies alloc to rsi and, with an old array, returns to 22d083e; null jumped to the
 // free at 22d0858, patched target 22d086a is the existing null check that raises error 4.
 if(!Hex(b+GrowRva,"488b8da0000000418bd7e83505f0ff488bf84d85e474304885c074??453bf7498bd4488bc80f43de0faf5c2468448bc3e8cf4c3c00488b8da0000000498bd4458bc6e89d05f0ff4885ff750b8d5704488bcde87df9feff")||
  !Hex(b+ResizeRva,"4885c074??413bee448bc5488bd7488bc8450f43c6e8f84b3c00488b8ba00000004c8bc5488bd7e8c604f0ff4885f6750b8d5604488bcbe8a6f8feff")||
  !Hex(b+ResizeStubRva,"488bf04885ff0f845cf124fbe92bf124fb"))return Result::Code;
 const unsigned char growNow=b[GrowBranchRva],resizeNow=b[ResizeBranchRva];
 if((growNow!=GrowOld&&growNow!=GrowNew)||(resizeNow!=ResizeOld&&resizeNow!=ResizeNew))return Result::Code;
 const bool growDone=growNow==GrowNew,resizeDone=resizeNow==ResizeNew;
 if(growDone&&resizeDone)return Result::AlreadyPatched;
 // One displacement byte each: a concurrent executor sees either the old or the new valid target.
 struct Site{size_t rva;unsigned char value;bool done;} sites[]={{GrowBranchRva,GrowNew,growDone},{ResizeBranchRva,ResizeNew,resizeDone}};
 for(auto& s:sites){
  if(s.done)continue;
  DWORD prior=0,ignored=0;
  if(!VirtualProtect(b+s.rva,1,PAGE_EXECUTE_READWRITE,&prior))return Result::Protect;
  *reinterpret_cast<volatile unsigned char*>(b+s.rva)=s.value;
  FlushInstructionCache(GetCurrentProcess(),b+s.rva,1);
  if(!VirtualProtect(b+s.rva,1,prior,&ignored))return Result::Restore;
 }
 return Result::Applied;
}

Sample Read(const unsigned char* b){
 // Layout from free 0x2199910 / init 0x2198e30: +0 free-bin bitmap (bin = floor(log2 size)),
 // +8 first, +0x10 end, +0x18 free bytes, +0x20 live blocks.
 Sample s;
 const auto* h=reinterpret_cast<const volatile uint64_t*>(b+HeapRva);
 const uint64_t bins=h[0],first=h[1],end=h[2],free=h[3],live=h[4];
 if(!first||end<=first||free>end-first)return s;
 s.valid=true;s.total=end-first;s.used=s.total-free;s.live=live;
 unsigned long bit=0;if(_BitScanReverse64(&bit,bins))s.largestFreeLog2=static_cast<int>(bit);
 return s;
}
}
