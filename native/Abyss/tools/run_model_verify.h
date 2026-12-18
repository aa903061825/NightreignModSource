// Offline assertions against the two-way (18 option) contract, not a production rate table.
// Rates come from the compiled final abyss_tuning.h; pin structure and formulas.
#pragma once
#include "abyss_model.h"
#include "abyss_protocol.h"
#include <cmath>
#include <stdexcept>
inline int VerifyRunModel() {
    using namespace abyss;
    int checks = 0;
    auto check = [&](bool ok, const char* message) { ++checks; if (!ok) throw std::runtime_error(message); };
    auto close = [&](double actual, double expected) { check(std::abs(actual-expected)<1e-10,"ScaleRun differs from contract"); };
    check(kOptionCount==19 && kFieldOptionCount==18 && kProtocolPayloadBits==109 && kProtocolReservedBits==157 && kProtocolSpareBits==48,"append-only capacity changed");
    const Effect order[] = {Effect::Health,Effect::Attack,Effect::Health,Effect::Attack,Effect::Toughness,Effect::Resistance,
        Effect::Mutation,Effect::SkyThunder,Effect::PlayerAttack,Effect::PlayerHealth,Effect::PlayerDamageTaken,Effect::Stamina,
        Effect::Flask,Effect::Ultimate,Effect::Heal,Effect::Rune,Effect::StatusResist,Effect::Erosion,Effect::NightlordChain};
    for (size_t i=0; i<kOptionCount; ++i) {
        const auto& o=kOptions[i];
        check(o.effect==order[i],"wrong option order");
        check(o.category==(i<8||i==18?Category::Enemy:Category::Player),"wrong category");
        check(o.summary && *o.summary,"missing option summary");
        check((o.boostCap>0)==(i>=8 && i<17),"two-way set changed");
        check(MaxLayer(i)-MinLayer(i)<=StoredCapacity(i),"stored value exceeds assigned bits");
        for (int n=MinLayer(i); n<=MaxLayer(i); ++n) {
            Layers layers{}; layers[i]=int8_t(n);
            const double f=OptionFactor(i,n);
            const auto r=ScaleRun(layers);
            const double one[] = {r.attack,r.health,r.damageTaken,r.stamina,r.flask,r.ultimate,r.heal,r.rune};
            const Effect scaled[] = {Effect::PlayerAttack,Effect::PlayerHealth,Effect::PlayerDamageTaken,Effect::Stamina,
                Effect::Flask,Effect::Ultimate,Effect::Heal,Effect::Rune};
            for (size_t k=0; k<std::size(scaled); ++k) close(one[k], o.effect==scaled[k]?f:1.0);
            close(r.mutation, o.effect==Effect::Mutation?f:1.0);
            check(r.skyThunder==(o.effect==Effect::SkyThunder&&n>0) && r.erosion==(o.effect==Effect::Erosion&&n>0),"incorrect run toggle");
            const int resist=o.effect!=Effect::StatusResist?0:int(std::lround(n>=0?o.perLayer*n:o.boostPerLayer*-n));
            check(r.statusResist==resist,"incorrect status resistance");
            check(r.boostLayers==(o.category==Category::Player&&n<0?-n:0) && r.weakenLayers==(o.category==Category::Player&&n>0?n:0),"slider side totals");
            check(n>=0 || f>0,"boost side produced a non-positive factor");
            for (bool enabled: {false,true}) {
                Layers decoded{}; bool mode=!enabled;
                const auto packet=EncodeLayers(enabled,layers);
                check(DecodeLayers(packet,mode,decoded) && decoded==layers && mode==enabled,"individual option packet failed");
                for (int bit=kProtocolPayloadBits; bit<kProtocolReservedBits; ++bit)
                    check(packet[bit]==0,"encoding consumed future reserved tail");
            }
        }
        if (i>=kFieldOptionCount) continue;   // switches are one bit; covered by the flag tests
        Layers out{}; bool mode=false; LayerPacket bad{};
        const int maximum = MaxLayer(i)-MinLayer(i);
        const int stored = maximum < StoredCapacity(i) ? maximum+1 : maximum;
        for (int bit=0; bit<kProtocolBitsPerOption; ++bit) bad[1+i*kProtocolBitsPerOption+bit]=uint8_t((stored>>bit)&1);
        if (LayerHighBit(i)>=0) bad[LayerHighBit(i)]=uint8_t((stored>>6)&1);
        if (maximum<StoredCapacity(i))
            check(!DecodeLayers(bad,mode,out),"out-of-range stored value accepted");
        else
            check(DecodeLayers(bad,mode,out) && out[i]==MaxLayer(i),"full stored cap rejected");
    }
    // Enemy rows keep the phase-1 encoding and flag positions (boostCap 0 stores v unchanged).
    Layers prefix{};
    for(size_t i=0;i<6;++i) prefix[i]=5;
    const auto packet=EncodeLayers(true,prefix);
    for(size_t i=0;i<6;++i) for(int bit=0;bit<6;++bit) {
        const int position=1+int(i)*6+bit;
        check(LocalFlag(position)==7153+int(i)*6+bit,"original local option bit moved");
        check(NetworkFlag(position)==7814+int(i)*6+bit,"original network option bit moved");
        check(packet[position]==((5>>bit)&1),"original option encoding changed");
    }
    check(kVersionFlag==7970,"version publication flag moved");
    Layers weakest{},strongest{};
    for(size_t i=0;i<kOptionCount;++i){weakest[i]=int8_t(MaxLayer(i));strongest[i]=int8_t(MinLayer(i));}
    double reward=1; int points=0;
    for(size_t i=0;i<kOptionCount;++i){reward+=kOptions[i].reward;points+=MaxLayer(i)*kOptions[i].difficultyWeight;}
    close(RewardMultiplier(weakest),reward);
    check(DifficultyPoints(weakest)==points,"max difficulty changed");
    close(RewardMultiplier(strongest),kRewardFloor);
    check(DifficultyPoints(strongest)==0,"boosting produced difficulty");
    check(WinPoints(Layers{})==100,"neutral victory points changed");
    check(WinPoints(weakest)==uint64_t(std::llround(100*reward)),"max reward rounding changed");
    return checks;
}
