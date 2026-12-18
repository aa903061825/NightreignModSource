#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "Budget.h"
#include <cstring>
namespace HksGcBudget {
const char* Name(Result r){constexpr const char* n[]={"APPLIED","ALREADY_PATCHED","REFUSED_HASH","REFUSED_IMAGE","REFUSED_CODE","REFUSED_LATE","REFUSED_CAPACITY","REFUSED_PROTECT","PROTECTION_RESTORE_FAILED"};return n[static_cast<unsigned>(r)];}
Result Apply(unsigned char* b,size_t size,const char* hash){
 if(!hash||strcmp(hash,HavokCapacity::GameSha256))return Result::Hash;
 if(!b||size<HavokCapacity::ImageBytes)return Result::Image;
 auto* d=reinterpret_cast<const IMAGE_DOS_HEADER*>(b);
 if(d->e_magic!=IMAGE_DOS_SIGNATURE||d->e_lfanew<0||d->e_lfanew>0x1000)return Result::Image;
 auto* n=reinterpret_cast<const IMAGE_NT_HEADERS64*>(b+d->e_lfanew);
 if(n->Signature!=IMAGE_NT_SIGNATURE||n->FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64||n->FileHeader.TimeDateStamp!=1776344106||n->OptionalHeader.SizeOfImage!=HavokCapacity::ImageBytes)return Result::Image;
 // Full instruction sequence: only two immediate operands may change.
 const unsigned char old[]={0xb8,0xd0,0x07,0,0,0x41,0xb8,0xc8,0,0,0,0x40,0x84,0xf6,0xba,5,0,0,0,0x48,0x8b,0xcf,0x44,0x0f,0x45,0xc0,0xe8,0x89,0x57,0x8a,0};
 unsigned char replacement[sizeof(old)];memcpy(replacement,old,sizeof(old));
 const uint32_t large=NewLarge,small=NewSmall;memcpy(replacement+1,&large,4);memcpy(replacement+7,&small,4);
 const bool already=!memcmp(b+CodeRva,replacement,sizeof(old));
 if(!already&&memcmp(b+CodeRva,old,sizeof(old)))return Result::Code;
 const unsigned char budgetCalculation[]={0x8b,0xc6,0x0f,0xaf,0x47,0x3c,0x89,0x47,0x08};
 if(memcmp(b+0x1698604,budgetCalculation,sizeof(budgetCalculation)))return Result::Code;
 // Startup only. Never patch instructions underneath active script updates.
 if(*reinterpret_cast<const uintptr_t*>(b+HavokCapacity::HeapRva))return Result::Late;
 if(*reinterpret_cast<const uint64_t*>(b+HavokCapacity::BudgetRva)!=HavokCapacity::OriginalBytes)return Result::Capacity;
 if(already)return Result::AlreadyPatched;
 DWORD prior=0,ignored=0;
 if(!VirtualProtect(b+CodeRva,sizeof(old),PAGE_EXECUTE_READWRITE,&prior))return Result::Protect;
 memcpy(b+LargeRva,&large,4);memcpy(b+SmallRva,&small,4);
 FlushInstructionCache(GetCurrentProcess(),b+CodeRva,sizeof(old));
 if(!VirtualProtect(b+CodeRva,sizeof(old),prior,&ignored))return Result::Restore;
 return Result::Applied;
}
}
