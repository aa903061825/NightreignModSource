#pragma once
#include <algorithm>
#include <cmath>
namespace resolve_policy {
struct Payment { bool allowed{}; int hpCost{}; int fpGain{}; };
inline bool ValidHp(int hp,int maxHp) noexcept { return maxHp>0 && hp>0 && hp<=maxHp; }
inline bool Affordable(int hp,int maxHp,int cost) noexcept {
    return ValidHp(hp,maxHp) && cost>0 && hp-cost>=static_cast<int>(std::ceil(maxHp*.20));
}
inline Payment SkillPayment(int hp,int maxHp,double remaining,double total) noexcept {
    if(!ValidHp(hp,maxHp)||!std::isfinite(remaining)||!std::isfinite(total)||total<=0||remaining<=0||remaining>total)return {};
    const double exact=maxHp*.03*remaining;
    if(exact>hp)return {};
    const int cost=static_cast<int>(std::ceil(exact));
    return Affordable(hp,maxHp,cost)?Payment{true,cost,0}:Payment{};
}
inline Payment BloodTrade(int hp,int maxHp,int fp,int maxFp,int allowance=2) noexcept {
    if(!ValidHp(hp,maxHp)||maxFp<=0||fp<0||fp>=maxFp)return {};
    const int spare=hp-static_cast<int>(std::ceil(maxHp*.20));
    const int gain=std::min({maxFp-fp,allowance,spare/3});
    if(gain<=0)return {};
    const int cost=gain*3;
    return {true,cost,gain};
}
//  送葬者 血祭咏唱 (during the trance): BloodTrade with twice the FP per HP (3 HP -> 2 FP) and a 5% floor.
inline Payment BloodRite(int hp,int maxHp,int fp,int maxFp,int allowance=4) noexcept {
    if(!ValidHp(hp,maxHp)||maxFp<=0||fp<0||fp>=maxFp)return {};
    const int spare=hp-static_cast<int>(std::ceil(maxHp*.05));
    const int gain=std::min({maxFp-fp,allowance,spare*2/3});
    if(gain<=0)return {};
    const int cost=(gain*3+1)/2;
    return {true,cost,gain};
}
}
