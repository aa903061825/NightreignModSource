#include "yongye_model.h"
#include <cstdio>
#include <cstring>
using namespace yongye;
int main() {
    int checks=0, failures=0, heroes=0, cases=0;
    for (int h=0; h<kHeroCount; ++h) {
        int grease=-1, pot=-1, other=-1;
        for (int j=HeroFrom(h); j<HeroTo(h); ++j) {
            if (std::strcmp(kDefs[j].name, "油脂")==0) grease=j;
            if (std::strcmp(kDefs[j].name, "壶")==0) pot=j;
            if (std::strcmp(kDefs[j].name, "其它道具")==0) other=j;
        }
        if (grease<0 || pot<0 || other<0) return 2;
        ++heroes;
        for (int k=0; k<kChoices[kDefs[grease].choice].count; ++k) for (int bags : {0,3}) {
            Progress p{};
            p.best=100; p.embers=10000000; p.achDone=0xffffffffu;
            auto& b=p.build[h];
            auto check=[&](bool ok, const char* what) {
                ++checks;
                if (!ok && ++failures<=5) std::printf("FAIL hero=%d oil=%d bags=%d %s\n",h,k,bags,what);
            };
            b.v[other]=Rank(bags)<<kCountBits;
            check(CarryRoom(b)==3+bags,"pouch count");
            for (int n=1;n<=3;++n) {
                check(CanChoose(p,h,grease,k)==Why::Ok,"fits");
                Choose(p,h,grease,k);
                check(CarryUsed(b)==n,"one slot per stack");
            }
            b.v[grease]=0;
            b.v[pot]=Rank(3)|(Rank(bags)<<kCountBits);
            check(CarryUsed(b)==CarryRoom(b),"full setup");
            check(CanChoose(p,h,grease,k)==Why::NoRoom,"last slot reserved");
            b.v[grease]=Rank(1)<<(kCountBits*k);
            check(!ValidShape(b,h),"reject shared overflow");
            FitCarryLevel(b,h,p.Level());
            check(ValidShape(b,h),"valid after trim");
            check(!b.v[grease] && CarryUsed(b)==CarryRoom(b) && CarryRoom(b)==3+bags,"trim old overfull preset");
            ++cases;
        }
    }
    std::printf("carry-grease heroes=%d cases=%d checks=%d failures=%d\n",heroes,cases,checks,failures);
    return failures?1:0;
}
