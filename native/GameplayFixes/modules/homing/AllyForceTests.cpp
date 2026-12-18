// Self-test of the pure part of AllyForce.h (built by gf-Build.ps1 as AllyForceTests).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#define ALLY_FORCE_LOGIC_ONLY
#include "AllyForce.h"

namespace {
int checks=0,failures=0;
void Check(bool ok,const char* what){++checks;if(!ok){++failures;std::printf("FAIL %s\n",what);}}
struct FakeChr {uint8_t bytes[0x40]{};};
void SetHandle(FakeChr& c,uint64_t h){memcpy(c.bytes+ally_force::kChrHandle,&h,sizeof h);}
}

int main() {
    using namespace ally_force;
    Check(Blocks(true,false,Local,Teammate),"teammate arrow in my wind: blocked");
    Check(Blocks(true,false,Teammate,Local),"my arrow in a teammate's wind: blocked");
    Check(Blocks(true,false,Teammate,Teammate),"teammate vs teammate: blocked");
    Check(Blocks(true,false,Local,Local),"own bullet in own wind: blocked");
    Check(!Blocks(true,false,Other,Local),"enemy bullet in my wind: still pushed");
    Check(!Blocks(true,false,Local,Other),"enemy wind on my arrow: still pushed");
    Check(!Blocks(true,true,Local,Local),"own-only field type 4: untouched");
    Check(!Blocks(false,false,Local,Teammate),"native no: stays no");

    uint8_t list[kPartyHandles+kPartyStride*4]{};
    const int two=2;memcpy(list+kPartyCount,&two,sizeof two);
    const uint64_t mateHandle=0x1000000100000005ull,otherMate=0x1000000100000007ull;
    memcpy(list+kPartyHandles,&otherMate,8);memcpy(list+kPartyHandles+kPartyStride,&mateHandle,8);
    FakeChr local,mate,invader,dead;
    SetHandle(local,0x1000000100000001ull);SetHandle(mate,mateHandle);SetHandle(invader,0x1000000100000009ull);SetHandle(dead,0xffffffffull);
    Check(SideOf(local.bytes,local.bytes,list)==Local,"local by pointer");
    Check(SideOf(mate.bytes,local.bytes,list)==Teammate,"teammate by list handle");
    Check(SideOf(invader.bytes,local.bytes,list)==Other,"invading PlayerIns not listed: other");
    Check(SideOf(dead.bytes,local.bytes,list)==Other,"invalid handle: other");
    Check(SideOf(nullptr,local.bytes,list)==Other,"null chr");
    Check(SideOf(mate.bytes,local.bytes,nullptr)==Other,"no list: other");
    const int bad=17;memcpy(list+kPartyCount,&bad,sizeof bad);
    Check(SideOf(mate.bytes,local.bytes,list)==Other,"count out of range: other");
    const int none=0;memcpy(list+kPartyCount,&none,sizeof none);
    Check(SideOf(mate.bytes,local.bytes,list)==Other,"empty list: other");
    std::printf("ALLY_FORCE_SELFTEST %s checks=%d failures=%d\n",failures?"FAIL":"PASS",checks,failures);
    return failures?1:0;
}
