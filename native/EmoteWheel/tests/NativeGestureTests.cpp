#include <Windows.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include "../source/NativeContract.generated.h"
namespace {
unsigned checks=0;
void Check(bool ok,const char* label){++checks;if(!ok){std::printf("FAIL %s\n",label);ExitProcess(1);}}
template<std::size_t N>bool At(const unsigned char (&bytes)[N],std::size_t offset,std::initializer_list<unsigned char> expected){
    if(offset+expected.size()>N)return false;std::size_t i=0;for(auto b:expected)if(bytes[offset+i++]!=b)return false;return true;
}
template<std::size_t N>std::uint32_t CallTarget(const unsigned char (&bytes)[N],std::uint32_t base,std::size_t offset){
    std::int32_t rel=0;std::memcpy(&rel,bytes+offset+1,4);return static_cast<std::uint32_t>(base+offset+5+rel);
}
}
int main(){
    using namespace ew_abi;
    // 1) The menu command reads exactly the GestureParam row at this+0x10 and
    //    hands it to the setter, after the world/player/pad-manipulator checks.
    Check(At(MenuGestureCommandBytes,0x00,{0x40,0x57}),"menu command prologue push rdi");
    Check(At(MenuGestureCommandBytes,0x0D,{0x48,0x8B,0xF9}),"rdi = command object");
    Check(At(MenuGestureCommandBytes,0x43,{0x48,0x8B,0x88,0xE8,0x74,0x01,0x00}),"world+0x174E8 local PlayerIns");
    Check(At(MenuGestureCommandBytes,0x54,{0xE8})&&CallTarget(MenuGestureCommandBytes,MenuGestureCommandRva,0x54)==0x3D0100,"player -> manipulator getter");
    Check(At(MenuGestureCommandBytes,0x67,{0xFF,0x52,0x10,0x83,0xF8,0x01}),"manipulator type == pad");
    Check(At(MenuGestureCommandBytes,0x6F,{0x8B,0x57,0x10}),"edx = command+0x10 (GestureParam row)");
    Check(At(MenuGestureCommandBytes,0x75,{0xE8})&&CallTarget(MenuGestureCommandBytes,MenuGestureCommandRva,0x75)==GestureSetterRva,"call original gesture setter");
    {   // world RIP slot resolves to the WorldChrMan global used by the roster.
        std::int32_t rel=0;std::memcpy(&rel,MenuGestureCommandBytes+0x09,4);
        Check(MenuGestureCommandRva+0x0D+rel==0x3C0F0A8,"menu command world global == 0x3C0F0A8");
    }
    // 2) Execute the original setter against a fake manipulator.
    auto* code=static_cast<unsigned char*>(VirtualAlloc(nullptr,4096,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));Check(code!=nullptr,"allocate isolated code");
    std::memcpy(code,GestureSetterBytes,sizeof(GestureSetterBytes));
    DWORD old{};Check(VirtualProtect(code,4096,PAGE_EXECUTE_READ,&old)!=0,"make fixture executable");FlushInstructionCache(GetCurrentProcess(),code,4096);
    using Setter=void(__fastcall*)(void*,int);const auto setter=reinterpret_cast<Setter>(code);
    std::array<unsigned char,0x300> manipulator{};
    for(int gesture:{0,2,7,23,60,70}){
        manipulator.fill(0x5A);auto expected=manipulator;std::memcpy(expected.data()+0x1BC,&gesture,4);
        setter(manipulator.data(),gesture);Check(manipulator==expected,"setter writes only manipulator+0x1BC");
    }
    Check(VirtualFree(code,0,MEM_RELEASE)!=0,"release fixture");
    // 3) The per-frame consumer reads +0x1BC and arms ARM_GESTURE with the row as request number.
    Check(At(GestureConsumeReadBytes,0,{0x8B,0x97,0xBC,0x01,0x00,0x00,0x85,0xD2,0x0F,0x88}),"consumer reads +0x1BC, skips when negative");
    Check(At(GestureConsumeArmBytes,0x15,{0x41,0xB0,0x01,0xBA,0x17,0x00,0x00,0x00}),"consumer requests bit 0x17 (ARM_GESTURE)");
    Check(At(GestureConsumeArmBytes,0x34,{0x44,0x89,0xB3,0x18,0x01,0x00,0x00}),"consumer stores request number at module+0x118");
    std::printf("NATIVE_GESTURE_PASS checks=%u path=player_menu_command original_machine_code=1 game_started=0\n",checks);return 0;
}
