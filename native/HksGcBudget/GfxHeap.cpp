#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "GfxHeap.h"
#include <cstring>
namespace GfxHeap {
const char* Name(Result r){constexpr const char* n[]={"APPLIED","ALREADY_PATCHED","REFUSED_HASH","REFUSED_IMAGE","REFUSED_CODE","REFUSED_HEAP_NAME","REFUSED_LATE","REFUSED_BUDGET","REFUSED_PROTECT"};return n[static_cast<unsigned>(r)];}
static bool Hex(const unsigned char* data,const char* expected){
 auto digit=[](char c){return c<='9'?c-'0':c-'a'+10;};
 for(size_t i=0;expected[2*i];++i)if(data[i]!=digit(expected[2*i])*16+digit(expected[2*i+1]))return false;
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
static uint64_t* Budget(unsigned char* b){return reinterpret_cast<uint64_t*>(b+BudgetTableRva+8*GfxIndex);}

Result ApplyCapacity(unsigned char* b,size_t size,const char* hash,uint64_t target){
 if(auto r=Identity(b,size,hash);r!=Result::Applied)return r;
 if(target!=MidBytes&&target!=HighBytes)return Result::Budget;
 // f65450 name lookup + the GFX creation site that passes its result straight to VirtualAlloc/heap init.
 if(!Hex(b+0xf65450,"48895c240848897c2410488bc24c8d15ec46a702488bd9488d3dd247a7024533db4d8b0a488bd34c2bcb660f1f440000")||
  !Hex(b+0xf654b2,"8b056c8b4c03488b5c2408488b7c2410486bc81e4963c34803c8488d056d47a702488b04c8c3")||
  !Hex(b+CreateRva,"488d0d16cbd201e899570000488bf041b90400000041b800101000488bd033c9ff150bf6e2ff488bf84c8d3dc587a5024885c074534c8bc6488bd0488d0ddb87a502e8"))return Result::Code;
 const auto image=reinterpret_cast<uintptr_t>(b);
 const auto name=*reinterpret_cast<const uintptr_t*>(b+NameTableRva+GfxIndex*8);
 if(name<image||name>image+size-8||memcmp(reinterpret_cast<const void*>(name),L"GFX",8))return Result::Name;
 // Loading after VirtualAlloc cannot resize the heap. Never touch its bookkeeping.
 if(reinterpret_cast<const uint64_t*>(b+OwnerRva)[2])return Result::Late;
 auto* slot=reinterpret_cast<volatile LONG64*>(Budget(b));
 const auto now=static_cast<uint64_t>(*slot);
 if(now==target)return Result::AlreadyPatched;
 if(now!=OriginalBytes)return Result::Budget;
 MEMORY_BASIC_INFORMATION m{};
 if(!VirtualQuery(const_cast<LONG64*>(slot),&m,sizeof(m))||m.State!=MEM_COMMIT||(m.Protect&(PAGE_GUARD|PAGE_NOACCESS))||
  !(m.Protect&(PAGE_READWRITE|PAGE_WRITECOPY|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY)))return Result::Protect;
 const auto prior=InterlockedCompareExchange64(slot,static_cast<LONG64>(target),static_cast<LONG64>(OriginalBytes));
 return prior==static_cast<LONG64>(OriginalBytes)||prior==static_cast<LONG64>(target)?Result::Applied:Result::Budget;
}

uint64_t PagefileGrowth(const unsigned char* info,size_t bytes,uint64_t pageBytes,uint64_t(*freeBytes)(wchar_t drive)){
 if(!info||!freeBytes||!pageBytes)return 0;
 uint64_t want[26]{};
 for(size_t at=0;at<=bytes&&bytes-at>=sizeof(PagefileEntry);){
  const auto* e=reinterpret_cast<const PagefileEntry*>(info+at);
  const auto name=reinterpret_cast<uintptr_t>(e->name),begin=reinterpret_cast<uintptr_t>(info);
  const size_t chars=e->nameBytes/sizeof(wchar_t);
  if(e->maximumPages>e->totalPages&&chars&&name>=begin&&name-begin<=bytes&&chars<=(bytes-(name-begin))/sizeof(wchar_t))
   for(size_t i=0;i+1<chars;++i){
    const auto c=static_cast<wchar_t>(e->name[i]&~0x20);
    if(e->name[i+1]==L':'&&c>=L'A'&&c<=L'Z'){want[c-L'A']+=static_cast<uint64_t>(e->maximumPages-e->totalPages)*pageBytes;break;}
   }
  if(!e->next||e->next%alignof(PagefileEntry))break;
  at+=e->next;
 }
 uint64_t grow=0;
 for(int d=0;d<26;++d){
  if(!want[d])continue;
  const uint64_t free=freeBytes(static_cast<wchar_t>(L'A'+d));
  if(free>FreeDiskReserveBytes)grow+=want[d]<free-FreeDiskReserveBytes?want[d]:free-FreeDiskReserveBytes;
 }
 return grow;
}

static uint64_t VolumeFreeBytes(wchar_t drive){
 const wchar_t root[]={drive,L':',L'\\',0};ULARGE_INTEGER free{};
 return GetDiskFreeSpaceExW(root,nullptr,nullptr,&free)?free.QuadPart:0;
}
uint64_t LivePagefileGrowth(){
 using Query=LONG(NTAPI*)(ULONG,PVOID,ULONG,PULONG);
 const HMODULE ntdll=GetModuleHandleW(L"ntdll.dll");
 const auto query=ntdll?reinterpret_cast<Query>(GetProcAddress(ntdll,"NtQuerySystemInformation")):nullptr;
 if(!query)return 0;
 alignas(8) static unsigned char info[8192];ULONG got=0;
 if(query(PagefileInfoClass,info,sizeof(info),&got)!=0||got>sizeof(info))return 0;
 SYSTEM_INFO system{};GetSystemInfo(&system);
 return PagefileGrowth(info,got,system.dwPageSize,VolumeFreeBytes);
}

Sample Read(const unsigned char* b){
 Sample s;
 const auto* o=reinterpret_cast<const volatile uint64_t*>(b+OwnerRva);
 if(!o[2]||o[3]!=reinterpret_cast<uintptr_t>(b+WrapperVtableRva))return s;
 const uint64_t total=o[5],free=o[6],live=o[7];
 if(!total||free>total)return s;
 s.valid=true;s.total=total;s.used=total-free;s.live=live;
 return s;
}
}
