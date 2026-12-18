#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdint>
static std::uint32_t beforeCount{},afterCount{},failedCount{};
using Native=std::uint8_t(__fastcall*)(void*,std::uint32_t,std::uint8_t);
static Native native{};
extern "C" __declspec(dllexport) std::uint32_t __cdecl Before(void*,std::uint32_t,std::uint8_t){return ++beforeCount;}
extern "C" __declspec(dllexport) void __cdecl After(void*,std::uint32_t,std::uint8_t,std::uint32_t,std::uint8_t completed){++afterCount;if(!completed)++failedCount;}
extern "C" __declspec(dllexport) void __cdecl Reset(Native next){beforeCount=afterCount=failedCount=0;native=next;}
extern "C" __declspec(dllexport) std::uint32_t __cdecl Count(std::uint32_t n){return n==0?beforeCount:n==1?afterCount:failedCount;}
extern "C" __declspec(dllexport) std::uint8_t __fastcall Inline(void* actor,std::uint32_t effect,std::uint8_t mode){
 const auto token=Before(actor,effect,mode);const auto value=native(actor,effect,mode);After(actor,effect,mode,token,1);return value;
}
