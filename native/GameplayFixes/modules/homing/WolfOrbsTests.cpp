// The pure part of WolfOrbs.h: who gets which orb.
#include <cstdint>
#include <cstdio>
#include <cmath>
#define WOLF_ORBS_LOGIC_ONLY
#include "WolfOrbs.h"
using namespace wolf_orbs;
static int failed=0,checks=0;
static void Check(bool good,const char* what){++checks;if(!good){++failed;std::printf("FAIL %s\n",what);}}
int main(){
    Check(Rise(1267056)&&Rise(1267058)&&!Rise(1267057)&&Home(1267057)&&Home(1267059)&&!Home(1267056)&&!Home(1267050)&&!Rise(0)&&!Home(-1),"ids");
    Check(Rise(209831239)&&Rise(209831240)&&Home(209833208)&&Home(209833209)&&Echo(209831239)&&Echo(209833209)&&!Echo(1267056)&&!Echo(1267059)&&!Rise(209831238)&&!Home(209833207)&&!Echo(209831238),"the echo's");
    const float me[3]={10,5,10};List l;
    const float a[3]={14,5,10},b[3]={12,5,10},c[3]={10,5,39},d[3]={10,5,41},e[3]={10,18,10},f[3]={NAN,5,10};
    l.Add(1,a,me,30);l.Add(2,b,me,30);l.Add(3,c,me,30);l.Add(4,d,me,30);l.Add(5,e,me,30);l.Add(6,f,me,30);l.Add(2,b,me,30);
    Check(l.n==3&&l.at[0].handle==2&&l.at[1].handle==1&&l.at[2].handle==3,"nearest first, out of reach / too high / NaN / twice left out");
    List m;for(unsigned i=0;i<60;++i){const float p[3]={10.f+static_cast<float>((i*37)%60)*.4f+.1f,5,10};m.Add(100+(i*37)%60,p,me,30);}
    bool sorted=m.n==kMost;for(unsigned i=0;i<m.n;++i)sorted=sorted&&m.at[i].handle==100+i;Check(sorted,"60 enemies: the 24 nearest, in order");
    const uint64_t foes[3]={7,8,9};unsigned got[3]{};
    for(unsigned t=0;t<kOrbs;++t){const uint64_t h=Choose(0,false,foes,3,t);Check(h>=7&&h<=9,"always one of them");++got[h-7];}
    Check(got[0]==5&&got[1]==5&&got[2]==4,"three enemies share 14 orbs 5 / 5 / 4");
    for(unsigned t=0;t<kOrbs;++t)Check(Choose(0,false,foes,1,t)==7,"one enemy gets all");
    Check(Choose(8,true,foes,3,0)==0,"a living lock-on target keeps its orb");
    Check(Choose(8,false,foes,3,0)==7,"a dead one passes it on");
    Check(Choose(0,false,foes,0,5)==0&&Choose(8,false,foes,0,5)==0,"nobody there: left as it is");
    Check(Friend(1)&&Friend(47)&&Friend(0)&&!Friend(6)&&!Friend(7)&&!Friend(24),"teams");
    std::printf("WOLF_ORBS %d checks, %d failed\n",checks,failed);return failed!=0;
}
